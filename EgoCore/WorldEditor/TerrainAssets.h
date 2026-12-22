#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <vector>
#include <string>
#include <unordered_map>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "egostb/theme_manager.hpp"
#include "egostb/bank_resolver.hpp"
#include "egostb/lev_reader.hpp"
#include "egostb/local_detail_manager.hpp"
#include "WldParser.h"
#include "ObjectDefManager.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

namespace fs = std::filesystem;

struct PaletteGPUEntry {
    int32_t baseSlice = 0;
    int32_t cliffSlice = 0;
    float baseSelfIllum = 0.0f;
    float cliffSelfIllum = 0.0f;
    int32_t bgBaseSlice = -1;
    int32_t bgCliffSlice = -1;
    int32_t baseBumpSlice = -1;
    int32_t cliffBumpSlice = -1;
};

class TerrainAssets {
public:
    bool themesLoaded = false;
    bool texturesLoaded = false;
    bool localDetailLoaded = false;
    bool meshesLoaded = false;
    ObjectDefManager objectDefs;
    std::string statusLog;
    std::map<std::string, std::vector<std::string>> engineThemeGroups;
    std::vector<std::string> allEngineThemes;
    std::unordered_map<std::string, std::string> engineThemeToGroup;
    std::unordered_map<std::string, std::string> themeNoWaterDef;
    std::map<std::string, std::vector<std::pair<float, std::string>>> waterThemeGroups; // group -> sorted (WaterHeight, themeName)
    std::unordered_map<std::string, int> waterGroupType; // group -> representative WaterType (1=lake,2=river,3..5=sea,8=ice)
    float defaultSeaHeight = 3.25f;

    ~TerrainAssets() {
        Shutdown();
    }

    void Shutdown() {
        ReleaseTextureArray();
        ClearStandaloneTextures();
        Clear2DReliefCache();
        ReleaseBlitPipeline();
        objectDefs.Clear();
        attemptedRoot_.clear();
        themesLoaded = false;
        texturesLoaded = false;
        meshesLoaded = false;
        statusLog.clear();
        waterThemeGroups.clear();
        themeNoWaterDef.clear();
        engineThemeToGroup.clear();
    }

    void ReleaseTextureArray() {
        if (texArraySRV_) { texArraySRV_->Release(); texArraySRV_ = nullptr; }
        if (texArrayTex_) { texArrayTex_->Release(); texArrayTex_ = nullptr; }
        sliceByName_.clear();
    }

    void ClearStandaloneTextures() {
        for (auto& kv : standaloneCache_) {
            if (kv.second) kv.second->Release();
        }
        standaloneCache_.clear();
        for (auto& kv : standaloneByIdCache_) {
            if (kv.second) kv.second->Release();
        }
        standaloneByIdCache_.clear();
        for (auto& kv : volumeCache_) {
            if (kv.second) kv.second->Release();
        }
        volumeCache_.clear();
    }

    void Clear2DReliefCache() {
        for (auto& kv : relief2DCache_) {
            if (kv.second) kv.second->Release();
        }
        relief2DCache_.clear();
    }

    bool Has2DReliefCached(const std::string& levPath) const {
        return relief2DCache_.find(levPath) != relief2DCache_.end();
    }

    const std::string& GetGameRoot() const { return attemptedRoot_; }

    void EnsureGameAssetsLoaded(const std::string& gameRoot) {
        if (attemptedRoot_ == gameRoot && !gameRoot.empty()) return;
        attemptedRoot_ = gameRoot;
        statusLog.clear();

        if (gameRoot.empty()) {
            statusLog = "Game root not configured.";
            return;
        }

        fs::path root(gameRoot);

        // 1. Load engine_theme.def
        std::vector<fs::path> defCandidates = {
            root / "Data" / "Defs" / "engine_theme.def",
            root / "Resources" / "Data" / "Defs" / "engine_theme.def",
            root / "engine_theme.def"
        };
        for (const auto& c : defCandidates) {
            if (fs::exists(c)) {
                themesLoaded = egostb::ThemeManager::instance().loadFromDefFile(c.string());
                if (themesLoaded) {
                    ParseEngineThemeGroups(c.string());
                    break;
                }
            }
        }

        // 1b. Load engine_local_detail.def
        if (!localDetailLoaded) {
            std::vector<fs::path> ldCandidates = {
                root / "Data" / "Defs" / "engine_local_detail.def",
                root / "Resources" / "Data" / "Defs" / "engine_local_detail.def",
                root / "engine_local_detail.def"
            };
            for (const auto& c : ldCandidates) {
                if (fs::exists(c)) {
                    localDetailLoaded = egostb::LocalDetailManager::instance().loadFromDefFile(c.string());
                    if (localDetailLoaded) break;
                }
            }
        }

        // 1c. Parse SeaHeight from engine.def (vanilla default = 3.25)
        defaultSeaHeight = 3.25f;
        {
            std::vector<fs::path> engineDefCandidates = {
                root / "Data" / "Defs" / "engine.def",
                root / "Resources" / "Data" / "Defs" / "engine.def",
                root / "engine.def"
            };
            for (const auto& c : engineDefCandidates) {
                if (fs::exists(c)) {
                    ParseEngineDefSeaHeight(c.string());
                    break;
                }
            }
        }

        // 2. Load retail headers if available
        fs::path meshHeader = root / "Data" / "Defs" / "RetailHeaders" / "meshdata.h";
        fs::path texHeader = root / "Data" / "Defs" / "RetailHeaders" / "pc" / "textures.h";
        if (fs::exists(meshHeader) || fs::exists(texHeader)) {
            egostb::BankResolver::instance().loadRetailHeaders(
                fs::exists(meshHeader) ? meshHeader.string() : "",
                fs::exists(texHeader) ? texHeader.string() : "");
        }

        // 3. Always load textures.big if texture bank path is not yet loaded
        auto& resolver = egostb::BankResolver::instance();
        if (resolver.getTextureBankPath().empty()) {
            std::vector<fs::path> bankCandidates = {
                root / "Data" / "graphics" / "pc" / "textures.big",
                root / "Data" / "graphics" / "textures.big"
            };
            for (const auto& b : bankCandidates) {
                if (fs::exists(b)) {
                    resolver.loadTextureBank(b.string());
                    break;
                }
            }
        }
        texturesLoaded = !resolver.getTextureBankPath().empty();

        // 4. Load graphics.big if mesh bank path is not yet loaded
        if (resolver.getMeshBankPath().empty()) {
            std::vector<fs::path> meshBankCandidates = {
                root / "Data" / "graphics" / "pc" / "graphics.big",
                root / "Data" / "graphics" / "graphics.big"
            };
            for (const auto& b : meshBankCandidates) {
                if (fs::exists(b)) {
                    resolver.loadMeshBank(b.string());
                    break;
                }
            }
        }
        meshesLoaded = !resolver.getMeshBankPath().empty();

        // 5. Load object/building/creature definitions for .tng rendering
        objectDefs.LoadFromGameRoot(gameRoot);

        statusLog = std::string("Themes: ") + (themesLoaded ? "OK" : "missing") +
            " | Tex: " + (texturesLoaded ? "OK" : "missing") +
            " | Meshes: " + (meshesLoaded ? "OK" : "missing") +
            " | Defs: " + std::to_string(objectDefs.GetDefCount());
    }

    // Uploads raw compressed/uncompressed texture directly to GPU (BC1/BC2/BC3/BGRA8), preserving hardware alpha.
    static ID3D11ShaderResourceView* CreateNativeTextureSRV(
        uint16_t w,
        uint16_t h,
        egostb::TextureFormat fmt,
        const std::vector<uint8_t>& raw)
    {
        if (!g_pd3dDevice || w == 0 || h == 0 || raw.empty()) return nullptr;

        DXGI_FORMAT dxgiFmt = DXGI_FORMAT_UNKNOWN;
        UINT rowPitch = 0;
        size_t minBytes = 0;

        if (fmt == egostb::TextureFormat::ARGB8888) {
            dxgiFmt = DXGI_FORMAT_B8G8R8A8_UNORM;
            rowPitch = static_cast<UINT>(w) * 4;
            minBytes = static_cast<size_t>(rowPitch) * h;
        }
        else {
            if (w < 4 || h < 4 || (w & 3) != 0 || (h & 3) != 0) {
                return nullptr;
            }
            UINT blocksX = (w + 3) / 4;
            UINT blocksY = (h + 3) / 4;
            if (fmt == egostb::TextureFormat::DXT3) {
                dxgiFmt = DXGI_FORMAT_BC2_UNORM;
                rowPitch = blocksX * 16;
            }
            else if (fmt == egostb::TextureFormat::DXT5 || fmt == egostb::TextureFormat::NormalMap_DXT5) {
                dxgiFmt = DXGI_FORMAT_BC3_UNORM;
                rowPitch = blocksX * 16;
            }
            else {
                dxgiFmt = DXGI_FORMAT_BC1_UNORM;
                rowPitch = blocksX * 8;
            }
            minBytes = static_cast<size_t>(rowPitch) * blocksY;
        }

        if (raw.size() < minBytes) return nullptr;

        D3D11_TEXTURE2D_DESC td = {};
        td.Width = w;
        td.Height = h;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = dxgiFmt;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA init = { raw.data(), rowPitch, 0 };
        ID3D11Texture2D* tex = nullptr;
        ID3D11ShaderResourceView* srv = nullptr;
        if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&td, &init, &tex))) {
            g_pd3dDevice->CreateShaderResourceView(tex, nullptr, &srv);
            tex->Release();
        }
        return srv;
    }

    // Fallback RGBA upload only used when dimensions aren't BCn block-aligned
    static ID3D11ShaderResourceView* CreateFallbackDecodedSRV(const egostb::DecodedTexture& dec) {
        if (!g_pd3dDevice || dec.width <= 0 || dec.height <= 0 ||
            dec.rgb.size() < static_cast<size_t>(dec.width) * dec.height * 3) {
            return nullptr;
        }
        size_t px = static_cast<size_t>(dec.width) * dec.height;
        std::vector<uint8_t> rgba(px * 4);
        for (size_t i = 0; i < px; ++i) {
            rgba[i * 4 + 0] = dec.rgb[i * 3 + 0];
            rgba[i * 4 + 1] = dec.rgb[i * 3 + 1];
            rgba[i * 4 + 2] = dec.rgb[i * 3 + 2];
            rgba[i * 4 + 3] = 255;
        }
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = static_cast<UINT>(dec.width);
        td.Height = static_cast<UINT>(dec.height);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init = { rgba.data(), static_cast<UINT>(dec.width * 4), 0 };
        ID3D11Texture2D* tex = nullptr;
        ID3D11ShaderResourceView* srv = nullptr;
        if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&td, &init, &tex))) {
            g_pd3dDevice->CreateShaderResourceView(tex, nullptr, &srv);
            tex->Release();
        }
        return srv;
    }

    bool EnsureTextureNamesInArray(const std::vector<std::string>& extraNames) {
        bool anyNew = false;
        for (const auto& n : extraNames) {
            if (!n.empty() && !sliceByName_.count(n)) {
                anyNew = true;
                break;
            }
        }
        if (!anyNew && texArraySRV_) return false;
        std::vector<std::string> combined;
        combined.reserve(sliceByName_.size() + extraNames.size());
        for (const auto& kv : sliceByName_) combined.push_back(kv.first);
        for (const auto& n : extraNames) {
            if (!n.empty() && !sliceByName_.count(n)) combined.push_back(n);
        }
        BuildTextureArrayForNames(combined);
        return true;
    }

    ID3D11ShaderResourceView* GetThemePreviewSRV(const std::string& themeName) {
        if (themeName.empty() || !themesLoaded) return nullptr;
        const auto* def = egostb::ThemeManager::instance().getTheme(themeName);
        if (!def) return nullptr;
        const std::string& tex = !def->baseTexture.empty() ? def->baseTexture : def->backgroundTexture;
        if (tex.empty()) return nullptr;
        return GetOrCreateStandaloneTextureSRV(tex);
    }

    void ParseEngineDefSeaHeight(const std::string& defPath) {
        std::ifstream f(defPath);
        if (!f.is_open()) return;
        std::string line;
        while (std::getline(f, line)) {
            size_t cp = line.find("//");
            if (cp != std::string::npos) line.resize(cp);
            std::istringstream iss(line);
            std::string tok;
            iss >> tok;
            if (tok == "SeaHeight") {
                std::string valStr;
                iss >> valStr;
                while (!valStr.empty() && (valStr.back() == ';' || valStr.back() == 'f' || valStr.back() == 'F')) {
                    valStr.pop_back();
                }
                try {
                    if (!valStr.empty()) defaultSeaHeight = std::stof(valStr);
                } catch (...) {}
                break;
            }
        }
    }

    void ParseEngineThemeGroups(const std::string& defPath) {
        engineThemeGroups.clear();
        allEngineThemes.clear();
        engineThemeToGroup.clear();
        themeNoWaterDef.clear();
        waterThemeGroups.clear();
        waterGroupType.clear();
        std::ifstream f(defPath);
        if (!f.is_open()) return;
        std::string line, curTheme, curGroup, curNoWater;
        auto trim = [](std::string s) {
            size_t a = s.find_first_not_of(" \t\r\n");
            if (a == std::string::npos) return std::string();
            size_t b = s.find_last_not_of(" \t\r\n;");
            return s.substr(a, b - a + 1);
        };
        while (std::getline(f, line)) {
            size_t cp = line.find("//");
            if (cp != std::string::npos) line.resize(cp);
            std::string t = trim(line);
            if (t.empty()) continue;
            std::istringstream iss(t);
            std::string tok;
            iss >> tok;
            if (tok == "#definition") {
                std::string dtype, dname;
                iss >> dtype >> dname;
                if (dtype == "ENGINE_THEME" && !dname.empty()) {
                    curTheme = dname;
                    curGroup = "UNGROUPED";
                    curNoWater.clear();
                }
                else {
                    curTheme.clear();
                }
            }
            else if (tok == "#end_definition") {
                if (!curTheme.empty()) {
                    engineThemeGroups[curGroup].push_back(curTheme);
                    allEngineThemes.push_back(curTheme);
                    engineThemeToGroup[curTheme] = curGroup;
                    if (!curNoWater.empty()) themeNoWaterDef[curTheme] = curNoWater;
                    if (const auto* def = egostb::ThemeManager::instance().getTheme(curTheme)) {
                        if (def->waterType > 0 && def->waterHeight > 0.0f) {
                            waterThemeGroups[curGroup].push_back({ def->waterHeight, curTheme });
                            if (!waterGroupType.count(curGroup)) waterGroupType[curGroup] = def->waterType;
                        }
                    }
                    curTheme.clear();
                }
            }
            else if (!curTheme.empty() && tok == "GroupDef") {
                std::string grp;
                iss >> grp;
                grp = trim(grp);
                if (!grp.empty()) curGroup = grp;
            }
            else if (!curTheme.empty() && tok == "NoWaterThemeDef") {
                std::string nw;
                iss >> nw;
                nw = trim(nw);
                if (!nw.empty() && nw != "NULL") curNoWater = nw;
            }
        }
        std::sort(allEngineThemes.begin(), allEngineThemes.end());
        for (auto& kv : engineThemeGroups) {
            std::sort(kv.second.begin(), kv.second.end());
        }
        for (auto& kv : waterThemeGroups) {
            std::sort(kv.second.begin(), kv.second.end(),
                [](const auto& a, const auto& b) { return a.first < b.first; });
        }
    }

    // GPU-accelerated mipmapped Texture2DArray builder (256x256 RGBA8)
    bool BuildTextureArrayForNames(const std::vector<std::string>& uniqueNames) {
        ReleaseTextureArray();
        if (!g_pd3dDevice || !g_pd3dDeviceContext) return false;
        if (!EnsureBlitPipeline()) return false;

        constexpr int kSize = 256;

        std::vector<ID3D11ShaderResourceView*> srcSRVs;
        // Slice 0 = Fable's retail LANDSCAPE_INVALID_THEME_TEXTURE placeholder (or magenta/black fallback)
        ID3D11ShaderResourceView* invalidSRV = nullptr;
        auto& resolver = egostb::BankResolver::instance();
        if (texturesLoaded) {
            uint16_t w = 0, h = 0;
            egostb::TextureFormat fmt = egostb::TextureFormat::DXT1;
            std::vector<uint8_t> raw;
            if (resolver.getRawTextureData("LANDSCAPE_INVALID_THEME_TEXTURE", w, h, fmt, raw)) {
                invalidSRV = CreateNativeTextureSRV(w, h, fmt, raw);
            }
            if (!invalidSRV) {
                if (const auto* dec = resolver.getDecodedTexture("LANDSCAPE_INVALID_THEME_TEXTURE")) {
                    invalidSRV = CreateFallbackDecodedSRV(*dec);
                }
            }
        }
        srcSRVs.push_back(invalidSRV);

        for (const auto& name : uniqueNames) {
            if (name.empty() || sliceByName_.count(name) || !texturesLoaded) continue;

            ID3D11ShaderResourceView* srcSRV = nullptr;
            uint16_t w = 0, h = 0;
            egostb::TextureFormat fmt = egostb::TextureFormat::DXT1;
            std::vector<uint8_t> raw;
            if (resolver.getRawTextureData(name, w, h, fmt, raw)) {
                srcSRV = CreateNativeTextureSRV(w, h, fmt, raw);
            }
            if (!srcSRV) {
                if (const auto* dec = resolver.getDecodedTexture(name)) {
                    srcSRV = CreateFallbackDecodedSRV(*dec);
                }
            }
            if (!srcSRV) continue;

            int sliceIdx = static_cast<int>(srcSRVs.size());
            srcSRVs.push_back(srcSRV);
            sliceByName_[name] = sliceIdx;
        }

        UINT arraySize = static_cast<UINT>(srcSRVs.size());
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = kSize;
        td.Height = kSize;
        td.MipLevels = 0;
        td.ArraySize = arraySize;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;

        if (FAILED(g_pd3dDevice->CreateTexture2D(&td, nullptr, &texArrayTex_))) {
            for (auto* s : srcSRVs) if (s) s->Release();
            sliceByName_.clear();
            return false;
        }

        D3D11_TEXTURE2D_DESC createdDesc = {};
        texArrayTex_->GetDesc(&createdDesc);
        UINT mipLevels = createdDesc.MipLevels;

        // Upload fallback slice 0 (magenta/black placeholder checkerboard when retail invalid tex isn't loaded)
        if (!srcSRVs[0]) {
            std::vector<uint8_t> fb(kSize * kSize * 4);
            for (int y = 0; y < kSize; ++y) {
                for (int x = 0; x < kSize; ++x) {
                    bool chk = (((x / 32) + (y / 32)) & 1) != 0;
                    size_t idx = (static_cast<size_t>(y) * kSize + x) * 4;
                    fb[idx + 0] = chk ? 220 : 30;
                    fb[idx + 1] = chk ? 40  : 24;
                    fb[idx + 2] = chk ? 200 : 34;
                    fb[idx + 3] = 255;
                }
            }
            UINT subres = D3D11CalcSubresource(0, 0, mipLevels);
            g_pd3dDeviceContext->UpdateSubresource(texArrayTex_, subres, nullptr, fb.data(), kSize * 4, 0);
        }

        // Save DX11 state before GPU blits
        ID3D11RenderTargetView* prevRTV = nullptr;
        ID3D11DepthStencilView* prevDSV = nullptr;
        g_pd3dDeviceContext->OMGetRenderTargets(1, &prevRTV, &prevDSV);
        D3D11_VIEWPORT prevVP = {};
        UINT numVP = 1;
        g_pd3dDeviceContext->RSGetViewports(&numVP, &prevVP);
        ID3D11RasterizerState* prevRS = nullptr;
        g_pd3dDeviceContext->RSGetState(&prevRS);
        ID3D11DepthStencilState* prevDSS = nullptr;
        UINT prevStencilRef = 0;
        g_pd3dDeviceContext->OMGetDepthStencilState(&prevDSS, &prevStencilRef);
        ID3D11BlendState* prevBS = nullptr;
        float prevBlendFactor[4] = {};
        UINT prevSampleMask = 0xFFFFFFFF;
        g_pd3dDeviceContext->OMGetBlendState(&prevBS, prevBlendFactor, &prevSampleMask);

        D3D11_VIEWPORT vp = {};
        vp.Width = static_cast<float>(kSize);
        vp.Height = static_cast<float>(kSize);
        vp.MinDepth = 0.0f;
        vp.MaxDepth = 1.0f;
        g_pd3dDeviceContext->RSSetViewports(1, &vp);
        g_pd3dDeviceContext->RSSetState(blitRS_);
        g_pd3dDeviceContext->OMSetDepthStencilState(blitDSS_, 0);
        g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        g_pd3dDeviceContext->IASetInputLayout(nullptr);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->VSSetShader(blitVS_, nullptr, 0);
        g_pd3dDeviceContext->PSSetShader(blitPS_, nullptr, 0);
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &blitSampler_);

        for (UINT s = 1; s < arraySize; ++s) {
            D3D11_RENDER_TARGET_VIEW_DESC rtvd = {};
            rtvd.Format = td.Format;
            rtvd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
            rtvd.Texture2DArray.MipSlice = 0;
            rtvd.Texture2DArray.FirstArraySlice = s;
            rtvd.Texture2DArray.ArraySize = 1;

            ID3D11RenderTargetView* sliceRTV = nullptr;
            if (srcSRVs[s] && SUCCEEDED(g_pd3dDevice->CreateRenderTargetView(texArrayTex_, &rtvd, &sliceRTV))) {
                g_pd3dDeviceContext->OMSetRenderTargets(1, &sliceRTV, nullptr);
                g_pd3dDeviceContext->PSSetShaderResources(0, 1, &srcSRVs[s]);
                g_pd3dDeviceContext->Draw(3, 0);
                ID3D11ShaderResourceView* nullSRV = nullptr;
                g_pd3dDeviceContext->PSSetShaderResources(0, 1, &nullSRV);
                sliceRTV->Release();
            }
            if (srcSRVs[s]) srcSRVs[s]->Release();
        }

        // Restore DX11 state
        g_pd3dDeviceContext->OMSetRenderTargets(1, &prevRTV, prevDSV);
        if (numVP > 0) g_pd3dDeviceContext->RSSetViewports(1, &prevVP);
        g_pd3dDeviceContext->RSSetState(prevRS);
        g_pd3dDeviceContext->OMSetDepthStencilState(prevDSS, prevStencilRef);
        g_pd3dDeviceContext->OMSetBlendState(prevBS, prevBlendFactor, prevSampleMask);
        if (prevRTV) prevRTV->Release();
        if (prevDSV) prevDSV->Release();
        if (prevRS) prevRS->Release();
        if (prevDSS) prevDSS->Release();
        if (prevBS) prevBS->Release();

        D3D11_SHADER_RESOURCE_VIEW_DESC srvd = {};
        srvd.Format = td.Format;
        srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
        srvd.Texture2DArray.MostDetailedMip = 0;
        srvd.Texture2DArray.MipLevels = mipLevels;
        srvd.Texture2DArray.FirstArraySlice = 0;
        srvd.Texture2DArray.ArraySize = arraySize;

        if (FAILED(g_pd3dDevice->CreateShaderResourceView(texArrayTex_, &srvd, &texArraySRV_))) {
            ReleaseTextureArray();
            return false;
        }

        g_pd3dDeviceContext->GenerateMips(texArraySRV_);
        return true;
    }

    // Phase 4: True 3D volume texture upload (ID3D11Texture3D) for MIST_ALPHA_PC & WEATHER_RAIN_PC
    static ID3D11ShaderResourceView* CreateNativeVolumeTextureSRV(
        uint16_t w, uint16_t h, uint16_t d, egostb::TextureFormat fmt, const std::vector<uint8_t>& raw)
    {
        if (!g_pd3dDevice || w == 0 || h == 0 || d <= 1 || raw.empty()) return nullptr;
        DXGI_FORMAT dxgiFmt = DXGI_FORMAT_BC1_UNORM;
        UINT rowPitch = 0;
        UINT slicePitch = 0;
        if (fmt == egostb::TextureFormat::ARGB8888) {
            dxgiFmt = DXGI_FORMAT_B8G8R8A8_UNORM;
            rowPitch = static_cast<UINT>(w) * 4;
            slicePitch = rowPitch * static_cast<UINT>(h);
        }
        else {
            if (w < 4 || h < 4 || (w & 3) != 0 || (h & 3) != 0) return nullptr;
            UINT blocksX = (w + 3) / 4;
            UINT blocksY = (h + 3) / 4;
            if (fmt == egostb::TextureFormat::DXT3) {
                dxgiFmt = DXGI_FORMAT_BC2_UNORM;
                rowPitch = blocksX * 16;
            }
            else if (fmt == egostb::TextureFormat::DXT5 || fmt == egostb::TextureFormat::NormalMap_DXT5) {
                dxgiFmt = DXGI_FORMAT_BC3_UNORM;
                rowPitch = blocksX * 16;
            }
            else {
                dxgiFmt = DXGI_FORMAT_BC1_UNORM;
                rowPitch = blocksX * 8;
            }
            slicePitch = rowPitch * blocksY;
        }
        if (raw.size() < static_cast<size_t>(slicePitch) * d) return nullptr;

        D3D11_TEXTURE3D_DESC td = {};
        td.Width = w;
        td.Height = h;
        td.Depth = d;
        td.MipLevels = 1;
        td.Format = dxgiFmt;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA init = { raw.data(), rowPitch, slicePitch };
        ID3D11Texture3D* tex = nullptr;
        ID3D11ShaderResourceView* srv = nullptr;
        if (SUCCEEDED(g_pd3dDevice->CreateTexture3D(&td, &init, &tex))) {
            D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
            sd.Format = dxgiFmt;
            sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE3D;
            sd.Texture3D.MostDetailedMip = 0;
            sd.Texture3D.MipLevels = 1;
            g_pd3dDevice->CreateShaderResourceView(tex, &sd, &srv);
            tex->Release();
        }
        return srv;
    }

    ID3D11ShaderResourceView* GetOrCreateVolumeTextureSRV(const std::string& name) {
        if (name.empty() || !g_pd3dDevice) return nullptr;
        auto it = volumeCache_.find(name);
        if (it != volumeCache_.end()) return it->second;

        ID3D11ShaderResourceView* srv = nullptr;
        if (texturesLoaded) {
            auto& resolver = egostb::BankResolver::instance();
            uint16_t w = 0, h = 0, d = 0;
            egostb::TextureFormat fmt = egostb::TextureFormat::DXT1;
            std::vector<uint8_t> raw;
            if (resolver.getRawVolumeTextureData(name, w, h, d, fmt, raw)) {
                srv = CreateNativeVolumeTextureSRV(w, h, d, fmt, raw);
            }
        }
        volumeCache_[name] = srv;
        return srv;
    }

    // Resolves and caches an individual game texture directly as native GPU BC1/BC2/BC3/BGRA8 (preserves alpha!)
    ID3D11ShaderResourceView* GetOrCreateStandaloneTextureSRV(const std::string& name) {
        if (name.empty() || !g_pd3dDevice) return nullptr;
        auto it = standaloneCache_.find(name);
        if (it != standaloneCache_.end()) return it->second;

        ID3D11ShaderResourceView* srv = nullptr;
        UINT texW = 0, texH = 0;
        if (texturesLoaded) {
            auto& resolver = egostb::BankResolver::instance();
            uint16_t w = 0, h = 0;
            egostb::TextureFormat fmt = egostb::TextureFormat::DXT1;
            std::vector<uint8_t> raw;
            if (resolver.getRawTextureData(name, w, h, fmt, raw)) {
                srv = CreateNativeTextureSRV(w, h, fmt, raw);
                if (srv) { texW = w; texH = h; }
            }
            if (!srv) {
                if (const auto* dec = resolver.getDecodedTexture(name)) {
                    srv = CreateFallbackDecodedSRV(*dec);
                    if (srv) { texW = static_cast<UINT>(dec->width); texH = static_cast<UINT>(dec->height); }
                }
            }
            if (srv && texW > 1 && texH > 1) {
                srv = CreateMipmappedSRVFromSource(srv, texW, texH);
            }
        }

        standaloneCache_[name] = srv;
        return srv;
    }

    ID3D11ShaderResourceView* GetOrCreateStandaloneTextureSRVById(uint32_t texId) {
        if (texId == 0 || !g_pd3dDevice) return nullptr;
        auto it = standaloneByIdCache_.find(texId);
        if (it != standaloneByIdCache_.end()) return it->second;

        ID3D11ShaderResourceView* srv = nullptr;
        UINT texW = 0, texH = 0;
        if (texturesLoaded) {
            auto& resolver = egostb::BankResolver::instance();
            uint16_t w = 0, h = 0;
            egostb::TextureFormat fmt = egostb::TextureFormat::DXT1;
            std::vector<uint8_t> raw;
            if (resolver.getRawTextureData(texId, w, h, fmt, raw)) {
                srv = CreateNativeTextureSRV(w, h, fmt, raw);
                if (srv) { texW = w; texH = h; }
            }
            if (!srv) {
                if (const auto* dec = resolver.getDecodedTexture(texId)) {
                    srv = CreateFallbackDecodedSRV(*dec);
                    if (srv) { texW = static_cast<UINT>(dec->width); texH = static_cast<UINT>(dec->height); }
                }
            }
            if (srv && texW > 1 && texH > 1) {
                srv = CreateMipmappedSRVFromSource(srv, texW, texH);
            }
        }

        standaloneByIdCache_[texId] = srv;
        return srv;
    }

    int GetTextureSlice(const std::string& name) const {
        auto it = sliceByName_.find(name);
        return (it != sliceByName_.end()) ? it->second : 0;
    }

    ID3D11ShaderResourceView* GetTextureArraySRV() const { return texArraySRV_; }
    size_t LoadedTextureSliceCount() const { return sliceByName_.size(); }

    // Generates a 2D height-strata + slope-shaded relief texture matching FableWin's
    // CEditEngine2DWorldMap::MapAreaChanged (StrataColours[6], diagonal slope shade, cell grid).
    ID3D11ShaderResourceView* GetOrCreate2DReliefSRV(const std::string& levPath) {
        if (levPath.empty() || !g_pd3dDevice) return nullptr;
        auto it = relief2DCache_.find(levPath);
        if (it != relief2DCache_.end()) return it->second;

        ID3D11ShaderResourceView* srv = nullptr;
        try {
            egostb::LevData lev = egostb::LevReader::loadFromFile(levPath);
            if (lev.cells.empty() || lev.gridWidth < 2 || lev.gridHeight < 2) {
                relief2DCache_[levPath] = nullptr;
                return nullptr;
            }

            static const float kStrata[6][3] = {
                { 200.0f,   0.0f,   0.0f },
                { 160.0f, 100.0f,   0.0f },
                { 255.0f, 255.0f,   0.0f },
                {   0.0f, 255.0f,   0.0f },
                { 180.0f, 180.0f, 200.0f },
                { 255.0f, 255.0f, 255.0f }
            };

            float minH = 1e9f, maxH = -1e9f;
            for (const auto& c : lev.cells) {
                minH = (std::min)(minH, c.height);
                maxH = (std::max)(maxH, c.height);
            }
            float spanH = (std::max)(8.0f, maxH - minH);

            int w = lev.width;
            int h = lev.height;
            std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);

            for (int ty = 0; ty < h; ++ty) {
                int my = (h - 1) - ty;
                for (int tx = 0; tx < w; ++tx) {
                    int mx = tx;
                    float h1 = lev.getCell(mx, my).height;
                    float h2 = lev.getCell((std::min)(mx + 1, lev.gridWidth - 1), (std::min)(my + 1, lev.gridHeight - 1)).height;

                    float diff = (h2 - h1) * 0.14f + 0.65f;
                    diff = std::clamp(diff, 0.25f, 1.15f);

                    float normH = std::clamp((h1 - minH) / spanH, 0.0f, 0.9999f);
                    float sf = normH * 5.0f;
                    int s0 = std::clamp(static_cast<int>(sf), 0, 4);
                    float t = sf - s0;

                    float r = (kStrata[s0][0] + (kStrata[s0 + 1][0] - kStrata[s0][0]) * t) * diff;
                    float g = (kStrata[s0][1] + (kStrata[s0 + 1][1] - kStrata[s0][1]) * t) * diff;
                    float b = (kStrata[s0][2] + (kStrata[s0 + 1][2] - kStrata[s0][2]) * t) * diff;

                    if (((mx + my) & 1) == 1) {
                        r *= 0.93f; g *= 0.93f; b *= 0.93f;
                    }

                    size_t idx = (static_cast<size_t>(ty) * w + tx) * 4;
                    rgba[idx + 0] = static_cast<uint8_t>(std::clamp(static_cast<int>(r), 0, 255));
                    rgba[idx + 1] = static_cast<uint8_t>(std::clamp(static_cast<int>(g), 0, 255));
                    rgba[idx + 2] = static_cast<uint8_t>(std::clamp(static_cast<int>(b), 0, 255));
                    rgba[idx + 3] = 255;
                }
            }

            D3D11_TEXTURE2D_DESC td = {};
            td.Width = w;
            td.Height = h;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_IMMUTABLE;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            D3D11_SUBRESOURCE_DATA init = { rgba.data(), static_cast<UINT>(w * 4), 0 };
            ID3D11Texture2D* tex = nullptr;
            if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&td, &init, &tex))) {
                g_pd3dDevice->CreateShaderResourceView(tex, nullptr, &srv);
                tex->Release();
            }
        }
        catch (...) {
            srv = nullptr;
        }

        relief2DCache_[levPath] = srv;
        return srv;
    }

private:
    bool EnsureBlitPipeline() {
        if (blitVS_ && blitPS_ && blitSampler_ && blitRS_ && blitDSS_) return true;
        if (!g_pd3dDevice) return false;

        static const char* kBlitSrc = R"(
            Texture2D SrcTex : register(t0);
            SamplerState SrcSamp : register(s0);

            struct VSOut {
                float4 pos : SV_POSITION;
                float2 uv  : TEXCOORD0;
            };

            VSOut BlitVS(uint id : SV_VertexID) {
                VSOut o;
                o.uv = float2((id << 1) & 2, id & 2);
                o.pos = float4(o.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
                return o;
            }

            float4 BlitPS(VSOut i) : SV_TARGET {
                return SrcTex.Sample(SrcSamp, i.uv);
            }
        )";

        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        ID3DBlob* errBlob = nullptr;
        if (FAILED(D3DCompile(kBlitSrc, strlen(kBlitSrc), nullptr, nullptr, nullptr, "BlitVS", "vs_4_0", 0, 0, &vsBlob, &errBlob))) {
            if (errBlob) errBlob->Release();
            return false;
        }
        if (errBlob) { errBlob->Release(); errBlob = nullptr; }

        if (FAILED(D3DCompile(kBlitSrc, strlen(kBlitSrc), nullptr, nullptr, nullptr, "BlitPS", "ps_4_0", 0, 0, &psBlob, &errBlob))) {
            vsBlob->Release();
            if (errBlob) errBlob->Release();
            return false;
        }
        if (errBlob) { errBlob->Release(); errBlob = nullptr; }

        g_pd3dDevice->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &blitVS_);
        g_pd3dDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &blitPS_);
        vsBlob->Release();
        psBlob->Release();

        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        g_pd3dDevice->CreateSamplerState(&sd, &blitSampler_);

        D3D11_RASTERIZER_DESC rsd = {};
        rsd.FillMode = D3D11_FILL_SOLID;
        rsd.CullMode = D3D11_CULL_NONE;
        rsd.DepthClipEnable = TRUE;
        g_pd3dDevice->CreateRasterizerState(&rsd, &blitRS_);

        D3D11_DEPTH_STENCIL_DESC dsd = {};
        dsd.DepthEnable = FALSE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &blitDSS_);

        return blitVS_ && blitPS_ && blitSampler_ && blitRS_ && blitDSS_;
    }

    void ReleaseBlitPipeline() {
        if (blitVS_) { blitVS_->Release(); blitVS_ = nullptr; }
        if (blitPS_) { blitPS_->Release(); blitPS_ = nullptr; }
        if (blitSampler_) { blitSampler_->Release(); blitSampler_ = nullptr; }
        if (blitRS_) { blitRS_->Release(); blitRS_ = nullptr; }
        if (blitDSS_) { blitDSS_->Release(); blitDSS_ = nullptr; }
    }

    ID3D11ShaderResourceView* CreateMipmappedSRVFromSource(ID3D11ShaderResourceView* srcSRV, UINT w, UINT h) {
        if (!srcSRV || !g_pd3dDevice || !g_pd3dDeviceContext || w <= 1 || h <= 1) return srcSRV;
        if (!EnsureBlitPipeline()) return srcSRV;

        D3D11_TEXTURE2D_DESC td = {};
        td.Width = w;
        td.Height = h;
        td.MipLevels = 0;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;

        ID3D11Texture2D* mipTex = nullptr;
        if (FAILED(g_pd3dDevice->CreateTexture2D(&td, nullptr, &mipTex))) {
            return srcSRV;
        }

        D3D11_RENDER_TARGET_VIEW_DESC rtvd = {};
        rtvd.Format = td.Format;
        rtvd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        rtvd.Texture2D.MipSlice = 0;

        ID3D11RenderTargetView* mipRTV = nullptr;
        ID3D11ShaderResourceView* mipSRV = nullptr;
        if (FAILED(g_pd3dDevice->CreateRenderTargetView(mipTex, &rtvd, &mipRTV)) ||
            FAILED(g_pd3dDevice->CreateShaderResourceView(mipTex, nullptr, &mipSRV))) {
            if (mipRTV) mipRTV->Release();
            if (mipSRV) mipSRV->Release();
            mipTex->Release();
            return srcSRV;
        }

        // Save DX11 pipeline state so mid-frame calls are completely non-intrusive
        ID3D11RenderTargetView* prevRTV = nullptr;
        ID3D11DepthStencilView* prevDSV = nullptr;
        g_pd3dDeviceContext->OMGetRenderTargets(1, &prevRTV, &prevDSV);
        D3D11_VIEWPORT prevVP = {};
        UINT numVP = 1;
        g_pd3dDeviceContext->RSGetViewports(&numVP, &prevVP);
        ID3D11RasterizerState* prevRS = nullptr;
        g_pd3dDeviceContext->RSGetState(&prevRS);
        ID3D11DepthStencilState* prevDSS = nullptr;
        UINT prevStencilRef = 0;
        g_pd3dDeviceContext->OMGetDepthStencilState(&prevDSS, &prevStencilRef);
        ID3D11BlendState* prevBS = nullptr;
        float prevBlendFactor[4] = {};
        UINT prevSampleMask = 0xFFFFFFFF;
        g_pd3dDeviceContext->OMGetBlendState(&prevBS, prevBlendFactor, &prevSampleMask);
        ID3D11InputLayout* prevIL = nullptr;
        g_pd3dDeviceContext->IAGetInputLayout(&prevIL);
        D3D11_PRIMITIVE_TOPOLOGY prevTopo = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
        g_pd3dDeviceContext->IAGetPrimitiveTopology(&prevTopo);
        ID3D11VertexShader* prevVS = nullptr;
        ID3D11PixelShader* prevPS = nullptr;
        g_pd3dDeviceContext->VSGetShader(&prevVS, nullptr, nullptr);
        g_pd3dDeviceContext->PSGetShader(&prevPS, nullptr, nullptr);
        ID3D11SamplerState* prevSamp = nullptr;
        g_pd3dDeviceContext->PSGetSamplers(0, 1, &prevSamp);
        ID3D11ShaderResourceView* prevPS0 = nullptr;
        g_pd3dDeviceContext->PSGetShaderResources(0, 1, &prevPS0);

        D3D11_VIEWPORT vp = {};
        vp.Width = static_cast<float>(w);
        vp.Height = static_cast<float>(h);
        vp.MinDepth = 0.0f;
        vp.MaxDepth = 1.0f;
        g_pd3dDeviceContext->OMSetRenderTargets(1, &mipRTV, nullptr);
        g_pd3dDeviceContext->RSSetViewports(1, &vp);
        g_pd3dDeviceContext->RSSetState(blitRS_);
        g_pd3dDeviceContext->OMSetDepthStencilState(blitDSS_, 0);
        g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        g_pd3dDeviceContext->IASetInputLayout(nullptr);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->VSSetShader(blitVS_, nullptr, 0);
        g_pd3dDeviceContext->PSSetShader(blitPS_, nullptr, 0);
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &blitSampler_);
        g_pd3dDeviceContext->PSSetShaderResources(0, 1, &srcSRV);
        g_pd3dDeviceContext->Draw(3, 0);

        ID3D11ShaderResourceView* nullSRV = nullptr;
        g_pd3dDeviceContext->PSSetShaderResources(0, 1, &nullSRV);
        mipRTV->Release();

        // Restore DX11 pipeline state
        g_pd3dDeviceContext->OMSetRenderTargets(1, &prevRTV, prevDSV);
        if (numVP > 0) g_pd3dDeviceContext->RSSetViewports(1, &prevVP);
        g_pd3dDeviceContext->RSSetState(prevRS);
        g_pd3dDeviceContext->OMSetDepthStencilState(prevDSS, prevStencilRef);
        g_pd3dDeviceContext->OMSetBlendState(prevBS, prevBlendFactor, prevSampleMask);
        g_pd3dDeviceContext->IASetInputLayout(prevIL);
        if (prevTopo != D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED) {
            g_pd3dDeviceContext->IASetPrimitiveTopology(prevTopo);
        }
        g_pd3dDeviceContext->VSSetShader(prevVS, nullptr, 0);
        g_pd3dDeviceContext->PSSetShader(prevPS, nullptr, 0);
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &prevSamp);
        g_pd3dDeviceContext->PSSetShaderResources(0, 1, &prevPS0);
        if (prevRTV) prevRTV->Release();
        if (prevDSV) prevDSV->Release();
        if (prevRS) prevRS->Release();
        if (prevDSS) prevDSS->Release();
        if (prevBS) prevBS->Release();
        if (prevIL) prevIL->Release();
        if (prevVS) prevVS->Release();
        if (prevPS) prevPS->Release();
        if (prevSamp) prevSamp->Release();
        if (prevPS0) prevPS0->Release();

        g_pd3dDeviceContext->GenerateMips(mipSRV);
        mipTex->Release();
        srcSRV->Release();
        return mipSRV;
    }

    std::string attemptedRoot_;
    ID3D11Texture2D* texArrayTex_ = nullptr;
    ID3D11ShaderResourceView* texArraySRV_ = nullptr;
    std::unordered_map<std::string, int> sliceByName_;
    std::unordered_map<std::string, ID3D11ShaderResourceView*> standaloneCache_;
    std::unordered_map<uint32_t, ID3D11ShaderResourceView*> standaloneByIdCache_;
    std::unordered_map<std::string, ID3D11ShaderResourceView*> volumeCache_;
    std::unordered_map<std::string, ID3D11ShaderResourceView*> relief2DCache_;

    ID3D11VertexShader* blitVS_ = nullptr;
    ID3D11PixelShader* blitPS_ = nullptr;
    ID3D11SamplerState* blitSampler_ = nullptr;
    ID3D11RasterizerState* blitRS_ = nullptr;
    ID3D11DepthStencilState* blitDSS_ = nullptr;
};

} // namespace WorldEditor
