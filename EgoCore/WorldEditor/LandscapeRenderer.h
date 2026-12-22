#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <vector>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <cmath>
#include <algorithm>
#include <functional>
#include <cstdint>
#include "egostb/lev_reader.hpp"
#include "egostb/heightmap.hpp"
#ifdef min
#pragma push_macro("min")
#pragma push_macro("max")
#undef min
#undef max
#include "egostb/water_utils.hpp"
#pragma pop_macro("max")
#pragma pop_macro("min")
#else
#include "egostb/water_utils.hpp"
#endif
#include "WldParser.h"
#include "TerrainAssets.h"
#include "EnvironmentSystem.h"
#include "SkyRenderer.h"
#include "FloraRenderer.h"
#include "../Utilities/InputManager.h"
#include "WaterRenderer.h"
#include "ObjectRenderer.h"
#include "WorldParticleRenderer.h"
#include "StbWorldRenderer.h"
#include "ShadowRenderer.h"
#include "PostProcessRenderer.h"
#include "WeatherRenderer.h"
#include "OverlayData.h"
#include "FrustumCuller.h"
#include "FableShaderCommon.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

struct TerrainVertex {
    DirectX::XMFLOAT3 pos;
    DirectX::XMFLOAT3 normal;
    DirectX::XMFLOAT4 color;
    DirectX::XMFLOAT2 gridUV;
    DirectX::XMFLOAT2 worldUV;
    DirectX::XMFLOAT3 cliffNormal;
};

struct TerrainPatch {
    DirectX::XMFLOAT3 bmin = { 0, 0, 0 };
    DirectX::XMFLOAT3 bmax = { 0, 0, 0 };
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    uint32_t startIdx[3] = { 0, 0, 0 };
    uint32_t countIdx[3] = { 0, 0, 0 };
};

struct LoadedTerrainChunk {
    std::string name;
    std::string levPath;
    bool heightsDirty = false;
    bool themesDirty = false;
    std::vector<uint8_t> floraMask; // Per-cell local detail density (255=full, 0=erased, 1..254=thinned)
    bool surveyDirty = false;
    bool navDirty = false;
    bool isSeaMap = false;
    int mapX = 0;
    int mapY = 0;
    int width = 0;
    int height = 0;
    float baseX = 0.0f;
    float baseZ = 0.0f;
    float stepX = 1.0f;
    float stepZ = 1.0f;
    DirectX::XMFLOAT3 bmin = { 0, 0, 0 };
    DirectX::XMFLOAT3 bmax = { 0, 0, 0 };
    uint32_t vertexCount = 0;
    uint32_t gridVertCount = 0;
    uint32_t indexCount = 0;
    uint32_t skirtIndexStart[3] = { 0, 0, 0 };
    uint32_t skirtIndexCount[3] = { 0, 0, 0 };
    std::vector<TerrainVertex> verts;
    std::vector<uint32_t> skirtSrcIdx; // source grid vertex index for each appended skirt vertex
    ID3D11Buffer* vb = nullptr;
    ID3D11Buffer* ibLOD[3] = { nullptr, nullptr, nullptr };
    std::vector<TerrainPatch> patches;

    ID3D11Texture2D* cellThemeTex = nullptr;
    ID3D11ShaderResourceView* cellThemeSRV = nullptr;
    ID3D11Texture2D* cellBlendTex = nullptr;
    ID3D11ShaderResourceView* cellBlendSRV = nullptr;
    ID3D11Buffer* paletteCB = nullptr;
    ID3D11Texture2D* overlayTex = nullptr;
    ID3D11ShaderResourceView* overlaySRV = nullptr;
    std::shared_ptr<egostb::LevData> lev; // kept for editor viewing-mode overlays

    void ReleaseOverlay() {
        if (overlaySRV) { overlaySRV->Release(); overlaySRV = nullptr; }
        if (overlayTex) { overlayTex->Release(); overlayTex = nullptr; }
    }

    void Release() {
        ReleaseOverlay();
        if (vb) { vb->Release(); vb = nullptr; }
        for (int l = 0; l < 3; ++l) {
            if (ibLOD[l]) { ibLOD[l]->Release(); ibLOD[l] = nullptr; }
        }
        patches.clear();
        if (cellThemeSRV) { cellThemeSRV->Release(); cellThemeSRV = nullptr; }
        if (cellThemeTex) { cellThemeTex->Release(); cellThemeTex = nullptr; }
        if (cellBlendSRV) { cellBlendSRV->Release(); cellBlendSRV = nullptr; }
        if (cellBlendTex) { cellBlendTex->Release(); cellBlendTex = nullptr; }
        if (paletteCB) { paletteCB->Release(); paletteCB = nullptr; }
        verts.clear();
        skirtSrcIdx.clear();
        vertexCount = 0;
        gridVertCount = 0;
        indexCount = 0;
        heightsDirty = false;
        themesDirty = false;
        surveyDirty = false;
        navDirty = false;
    }
};

struct TerrainCB {
    DirectX::XMMATRIX viewProj;
    DirectX::XMMATRIX lightViewProj;  // Shadow map projection
    DirectX::XMFLOAT4 lightDir;       // xyz = normalized dir to light, w = animTime
    DirectX::XMFLOAT4 camPos;         // xyz = camera world pos, w = receivesLights
    DirectX::XMFLOAT4 camForward;     // xyz = normalized camForward (View-Z fog), w = unused
    DirectX::XMFLOAT4 fogColor;       // rgb = fog/sky color, w = modeFlag (0=tex, 1=vcol, 2=clay, 3=wire)
    DirectX::XMFLOAT4 params;         // x = gridW, y = gridH, z = uvTileScale, w = fogStartZ
    DirectX::XMFLOAT4 diffuseColor;   // rgb = env diffuse, w = fogEndZ
    DirectX::XMFLOAT4 ambientColor;   // rgb = env ambient, w = retailFogFlag (1.0 = exact retail fog, 0.0 = extended editor fog)
    DirectX::XMFLOAT4 backlightColor; // rgb = env backlight, w = fogAlpha
    DirectX::XMFLOAT4 waterColor;     // rgb = env water color, w = waterAlphaFactor
    DirectX::XMFLOAT4 seaColor;       // rgb = env sea color, w = waterSpecFactor
    DirectX::XMFLOAT4 skyGradTop;     // rgb = env sky top, w = shadowsEnabled (1.0 or 0.0)
    DirectX::XMFLOAT4 skyGradBottom;  // rgb = env sky bottom, w = overlayIntensity
    DirectX::XMFLOAT4 shadowParams;   // x = shadowFactor, y = fadedShadowFactor, z = shadowFadeStart, w = shadowFadeEnd
    DirectX::XMFLOAT4 terrainParams;  // x = bgFadeStart, y = bgFadeSpan, z = 0, w = 0
};

struct PaletteCBData {
    PaletteGPUEntry entries[256];
};

class LandscapeRenderer {
public:
    // Fly/orbit camera (Y-up: X = Fable X, Y = Fable Height, Z = Fable Y)
    DirectX::XMFLOAT3 camPos = { 128.0f, 90.0f, -60.0f };
    float camYaw = 0.0f;
    float camPitch = -0.45f;
    float camFovDeg = 45.0f;
    float camRollRad = 0.0f;
    float moveSpeed = 60.0f;

    int shadingMode = 0;      // 0 = Textured (Fable), 1 = Theme Colors, 2 = Height Strata, 3 = Clay (Normals)
    bool showWater = true;
    float waterBumpStrength = 1.0f;
    bool showFlora = true;
    bool floraWindEnabled = true;
    struct UncompiledMapQuad {
        float x0 = 0, z0 = 0, x1 = 0, z1 = 0, y = 2.0f;
        bool selected = false;
    };
    std::vector<UncompiledMapQuad> uncompiledMapQuads; // Populated ONLY in World Mode (#16)

    float floraDistanceScale = 1.5f;
    float particleRadius = 250.0f; // max camera distance (m) at which particle emitters simulate/draw
    bool showObjects = true;
    bool showCreatures = true;
    bool showMarkers = true;
    bool showLights = true;
    bool showParticles = true;
    bool showShadows = true;
    bool showBloom = true;
    bool showScreenDisplacement = true;
    ScreenColourFilterSettings screenColourFilter;
    bool showWeather = true;
    bool showFog = true;
    bool showSunFlare = true;
    float terrainBgFadeStart = 48.0f; // Configurable distance (m) where 8m foreground terrain fades to 64m background (#9)
    int shadowResolution = 1024;
    float shadowDistanceMult = 1.0f;
    bool showStbBackdrop = true;
    bool suppressRightDragLook = false;
    bool enableFrustumCulling = true;
    bool enableMeshLOD = true;
    bool enableTerrainLOD = true;
    float lodDistanceScale = 1.0f;
    EOverlayMode overlayMode = EOverlayMode::None;
    float overlayIntensity = 1.8f; // Default 1.8x survey overlay opacity (#16)
    int activeNavLayer = 0;        // 0 = Ground, 1..8 = Upper nav layers (#16)
    OverlayDefs overlayDefs;
    std::vector<OverlayLegendEntry> overlayLegend;

    void SetOverlayMode(EOverlayMode m, const std::string& gameRoot) {
        overlayMode = m;
        overlayDefs.Load(gameRoot);
        RebuildOverlays();
    }

    void SetActiveNavLayer(int layer) {
        int clamped = std::clamp(layer, 0, egostb::LevData::kMaxNavLayers - 1);
        if (clamped != activeNavLayer) {
            activeNavLayer = clamped;
            if (overlayMode == EOverlayMode::Navigability) RebuildOverlays();
        }
    }

    void RebuildOverlays() {
        overlayLegend.clear();
        std::vector<uint8_t> px;
        for (auto& c : chunks_) {
            c.ReleaseOverlay();
            if (overlayMode == EOverlayMode::None || !c.lev || !g_pd3dDevice) continue;
            BuildOverlayPixels(*c.lev, overlayMode, overlayDefs, px, &overlayLegend, activeNavLayer);
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = c.lev->gridWidth;
            td.Height = c.lev->gridHeight;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA init = { px.data(), static_cast<UINT>(td.Width * 4), 0 };
            if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&td, &init, &c.overlayTex)))
                g_pd3dDevice->CreateShaderResourceView(c.overlayTex, nullptr, &c.overlaySRV);
        }
    }

    void RefreshChunkOverlay(int chunkIdx) {
        if (overlayMode == EOverlayMode::None || chunkIdx < 0 || chunkIdx >= static_cast<int>(chunks_.size())) return;
        auto& c = chunks_[chunkIdx];
        if (!c.lev || !g_pd3dDeviceContext) return;
        if (!c.overlayTex) {
            RebuildOverlays();
            return;
        }
        std::vector<uint8_t> px;
        BuildOverlayPixels(*c.lev, overlayMode, overlayDefs, px, &overlayLegend, activeNavLayer);
        g_pd3dDeviceContext->UpdateSubresource(c.overlayTex, 0, nullptr, px.data(), static_cast<UINT>(c.lev->gridWidth * 4), 0);
    }

    struct PlacementGhostState {
        bool active = false;
        std::string defName;
        DirectX::XMFLOAT3 worldPos = { 0, 0, 0 };
        float yawRad = 0.0f;
        DirectX::XMFLOAT3 upFable = { 0.0f, 0.0f, 1.0f };
    };
    PlacementGhostState placementGhost;

    struct SplineGhostEntry {
        DirectX::XMFLOAT3 worldPos = { 0, 0, 0 };
        float yawRad = 0.0f;
        DirectX::XMFLOAT3 upFable = { 0.0f, 0.0f, 1.0f };
    };
    std::string splineGhostDefName;
    std::vector<SplineGhostEntry> splineGhosts;

    int msaaSamples = 4; // 1 = Off, 2 = 2x MSAA, 4 = 4x MSAA
    bool showWireframe = false;
    bool wireframeOnly = false; // Kept false (Wireframe Only option removed)
    float uvTileScale = 0.125f;
    float animTime = 0.0f;

    // 3D Camera Navigation options (synced with egocore_config.ini)
    int navMode = 0;              // 0 = Standard (Free-Fly), 1 = Unreal (RMB Fly), 2 = Orbit (Blender/Maya)
    bool flatMovement = false;    // Horizontal XZ plane forward/back
    bool invertMouseY = false;
    bool rmbWheelSpeed = true;    // Scroll wheel adjusts fly speed while holding RMB
    float mouseSensitivity = 1.0f;

    std::string loadedLabel;
    std::string lastError;
    uint32_t totalTriangles = 0;
    uint32_t totalWaterTriangles = 0;
    float boundsMinX = 0, boundsMaxX = 256;
    float boundsMinY = 0, boundsMaxY = 64;
    float boundsMinZ = 0, boundsMaxZ = 256;

    ~LandscapeRenderer() {
        Shutdown();
    }

    void Shutdown() {
        ClearChunks();
        flora_.Shutdown();
        water_.Shutdown();
        objects_.Shutdown();
        particles_.Shutdown();
        stbWorld_.Shutdown();
        shadows_.Shutdown();
        postProcess_.Shutdown();
        weather_.Shutdown();
        ReleaseRenderTarget();
        ReleaseEnvironmentMap();
        if (vs_) { vs_->Release(); vs_ = nullptr; }
        if (ps_) { ps_->Release(); ps_ = nullptr; }
        if (layout_) { layout_->Release(); layout_ = nullptr; }
        if (uncompiledQuadVB_) { uncompiledQuadVB_->Release(); uncompiledQuadVB_ = nullptr; uncompiledQuadCap_ = 0; }
        if (cb_) { cb_->Release(); cb_ = nullptr; }
        if (lightCB_) { lightCB_->Release(); lightCB_ = nullptr; }
        if (sceneLightsSRV_) { sceneLightsSRV_->Release(); sceneLightsSRV_ = nullptr; }
        if (sceneLightsBuf_) { sceneLightsBuf_->Release(); sceneLightsBuf_ = nullptr; }
        if (lightGridSRV_) { lightGridSRV_->Release(); lightGridSRV_ = nullptr; }
        if (lightGridBuf_) { lightGridBuf_->Release(); lightGridBuf_ = nullptr; }
        if (sampler_) { sampler_->Release(); sampler_ = nullptr; }
        if (rsSolid_) { rsSolid_->Release(); rsSolid_ = nullptr; }
        if (rsWire_) { rsWire_->Release(); rsWire_ = nullptr; }
        if (dsState_) { dsState_->Release(); dsState_ = nullptr; }
        initialized_ = false;
    }

    void ClearChunks() {
        for (auto& c : chunks_) c.Release();
        chunks_.clear();
        flora_.ClearInstances();
        water_.ClearGeometry();
        objects_.ClearInstances();
        particles_.ClearInstances();
        syncedParticleSpawnsVersion_ = 0;
        totalTriangles = 0;
        totalWaterTriangles = 0;
        loadedLabel.clear();
    }

    uint32_t GetFloraInstanceCount() const { return flora_.GetTotalInstanceCount(); }
    uint32_t GetVisibleFloraCount() const { return flora_.GetVisibleInstanceCount(); }
    uint32_t GetCulledFloraCount() const { return flora_.GetCulledInstanceCount(); }
    uint32_t GetFloraMeshCount() const { return flora_.GetUniqueMeshCount(); }
    uint32_t GetFloraDrawGroupCount() const { return flora_.GetDrawGroupCount(); }
    uint32_t GetObjectInstanceCount() const { return objects_.GetObjectInstanceCount(); }
    uint32_t GetObjectMeshCount() const { return objects_.GetObjectMeshCount(); }
    uint32_t GetCreatureInstanceCount() const { return objects_.GetCreatureInstanceCount(); }
    uint32_t GetCreatureMeshCount() const { return objects_.GetCreatureMeshCount(); }
    uint32_t GetMarkerInstanceCount() const { return objects_.GetMarkerInstanceCount(); }
    uint32_t GetMarkerMeshCount() const { return objects_.GetMarkerMeshCount(); }
    uint32_t GetGeneratedInstanceCount() const { return objects_.GetGeneratedInstanceCount(); }
    uint32_t GetActiveLightCount() const { return objects_.GetActiveLightCount(); }
    uint32_t GetParticleEmitterCount() const { return particles_.GetTotalEmitterCount(); }
    uint32_t GetVisibleParticleEmitterCount() const { return particles_.GetVisibleEmitterCount(); }
    uint32_t GetActiveParticleCount() const { return particles_.GetActiveParticleCount(); }
    uint32_t GetParticleQuadCount() const { return particles_.GetDrawnQuadCount(); }
    uint32_t GetVisibleObjectCount() const { return objects_.GetVisibleInstanceCount(); }
    uint32_t GetCulledObjectCount() const { return objects_.GetCulledInstanceCount(); }
    uint32_t GetLOD0ObjectCount() const { return objects_.GetLOD0InstanceCount(); }
    uint32_t GetLODReducedObjectCount() const { return objects_.GetLODReducedInstanceCount(); }
    uint32_t GetMultiLODMeshCount() const { return objects_.GetLoadedMultiLODMeshCount(); }
    uint32_t GetTerrainPatchesDrawn() const { return terrainPatchesDrawn_; }
    uint32_t GetTerrainPatchesCulled() const { return terrainPatchesCulled_; }
    uint32_t GetTerrainTrisDrawn() const { return terrainTrisDrawn_; }
    uint32_t GetObjectParsedCount() const { return objects_.GetParsedThingCount(); }
    ObjectRenderer& GetObjects() { return objects_; }
    const ObjectRenderer& GetObjects() const { return objects_; }
    WorldParticleRenderer& GetParticles() { return particles_; }
    const WorldParticleRenderer& GetParticles() const { return particles_; }
    std::vector<LoadedTerrainChunk>& GetChunks() { return chunks_; }
    const std::vector<LoadedTerrainChunk>& GetChunks() const { return chunks_; }
    // Terrain/visual edits that require STB recompilation
    bool HasDirtyTerrain() const {
        for (const auto& c : chunks_) if (c.heightsDirty || c.themesDirty) return true;
        return false;
    }
    // Survey/nav edits that save cleanly into .lev WITHOUT requiring STB recompilation
    bool HasDirtySurveyOrNav() const {
        for (const auto& c : chunks_) if (c.surveyDirty || c.navDirty) return true;
        return false;
    }
    bool HasAnyDirtyLev() const {
        return HasDirtyTerrain() || HasDirtySurveyOrNav();
    }
    TerrainAssets* GetAssets() const { return assets_; }

    uint8_t EnsureAtmosThemeInChunkPalette(int chunkIdx, const std::string& themeName) {
        if (chunkIdx < 0 || chunkIdx >= static_cast<int>(chunks_.size()) || themeName.empty()) return 0;
        auto& c = chunks_[chunkIdx];
        if (!c.lev) return 0;
        if (c.lev->atmosThemePalette.size() < 256) c.lev->atmosThemePalette.resize(256);

        std::string targetLow = detail::ToLowerCopy(themeName);
        for (size_t i = 1; i < 256; ++i) {
            if (!c.lev->atmosThemePalette[i].name.empty() &&
                detail::ToLowerCopy(c.lev->atmosThemePalette[i].name) == targetLow) {
                c.lev->atmosThemePalette[i].used = 1;
                return static_cast<uint8_t>(i);
            }
        }
        int freeSlot = -1;
        for (int i = 1; i < 256; ++i) {
            if (c.lev->atmosThemePalette[i].name.empty() || c.lev->atmosThemePalette[i].used == 0) {
                freeSlot = i;
                break;
            }
        }
        if (freeSlot < 0) {
            bool inUse[256] = {};
            for (const auto& gc : c.lev->gameCells) {
                inUse[gc.atmosThemes[0]] = true;
                inUse[gc.atmosThemes[1]] = true;
                inUse[gc.atmosThemes[2]] = true;
            }
            for (int i = 1; i < 256; ++i) {
                if (!inUse[i]) {
                    c.lev->atmosThemePalette[i].name.clear();
                    c.lev->atmosThemePalette[i].used = 0;
                    if (freeSlot < 0) freeSlot = i;
                }
            }
        }
        if (freeSlot < 0) return 0;
        c.lev->atmosThemePalette[freeSlot].name = themeName;
        c.lev->atmosThemePalette[freeSlot].used = 1;
        c.surveyDirty = true;
        return static_cast<uint8_t>(freeSlot);
    }

    int8_t EnsureSoundThemeInChunk(int chunkIdx, const std::string& soundName) {
        if (chunkIdx < 0 || chunkIdx >= static_cast<int>(chunks_.size()) || soundName.empty()) return 0;
        auto& c = chunks_[chunkIdx];
        if (!c.lev) return 0;
        std::string low = detail::ToLowerCopy(soundName);
        for (size_t i = 0; i < c.lev->soundThemes.size() && i < 126; ++i) {
            if (detail::ToLowerCopy(c.lev->soundThemes[i]) == low) {
                return static_cast<int8_t>(i + 1);
            }
        }
        if (c.lev->soundThemes.size() >= 126) return 0;
        c.lev->soundThemes.push_back(soundName);
        c.surveyDirty = true;
        return static_cast<int8_t>(c.lev->soundThemes.size());
    }

    void RebuildChunkPaletteCB(int chunkIdx) {
        if (chunkIdx < 0 || chunkIdx >= static_cast<int>(chunks_.size()) || !g_pd3dDeviceContext) return;
        auto& c = chunks_[chunkIdx];
        if (!c.lev || !c.paletteCB) return;
        auto& tm = egostb::ThemeManager::instance();
        PaletteCBData palData = {};
        for (size_t i = 0; i < (std::min)(c.lev->themePalette.size(), size_t(256)); ++i) {
            palData.entries[i].bgBaseSlice = -1;
            palData.entries[i].bgCliffSlice = -1;
            palData.entries[i].baseBumpSlice = -1;
            palData.entries[i].cliffBumpSlice = -1;
            const auto& slotName = c.lev->themePalette[i].name;
            if (assets_ && assets_->themesLoaded && !slotName.empty()) {
                if (const auto* def = tm.getTheme(slotName)) {
                    const std::string& bTex = !def->baseTexture.empty() ? def->baseTexture : def->backgroundTexture;
                    const std::string& cTex = !def->cliffBaseTexture.empty() ? def->cliffBaseTexture : def->cliffBackgroundTexture;
                    palData.entries[i].baseSlice = assets_->GetTextureSlice(bTex);
                    palData.entries[i].cliffSlice = cTex.empty() ? palData.entries[i].baseSlice : assets_->GetTextureSlice(cTex);
                    palData.entries[i].baseSelfIllum = def->baseSelfIllumination;
                    palData.entries[i].cliffSelfIllum = def->cliffSelfIllumination;
                    if (!def->backgroundTexture.empty()) palData.entries[i].bgBaseSlice = assets_->GetTextureSlice(def->backgroundTexture);
                    if (!def->cliffBackgroundTexture.empty()) palData.entries[i].bgCliffSlice = assets_->GetTextureSlice(def->cliffBackgroundTexture);
                    if (!def->baseBumpMap.empty()) palData.entries[i].baseBumpSlice = assets_->GetTextureSlice(def->baseBumpMap);
                    if (!def->cliffBumpMap.empty()) palData.entries[i].cliffBumpSlice = assets_->GetTextureSlice(def->cliffBumpMap);
                }
            }
        }
        g_pd3dDeviceContext->UpdateSubresource(c.paletteCB, 0, nullptr, &palData, 0, 0);
    }

    // Finds existing theme palette slot (1..255) or allocates a free slot (reclaiming unused slots first, matching FableWin)
    uint8_t EnsureThemeInChunkPalette(int chunkIdx, const std::string& themeName) {
        if (chunkIdx < 0 || chunkIdx >= static_cast<int>(chunks_.size()) || themeName.empty()) return 0;
        auto& c = chunks_[chunkIdx];
        if (!c.lev) return 0;
        if (c.lev->themePalette.size() < 256) c.lev->themePalette.resize(256);

        std::string targetLow = detail::ToLowerCopy(themeName);
        for (size_t i = 1; i < 256; ++i) {
            if (!c.lev->themePalette[i].name.empty() &&
                detail::ToLowerCopy(c.lev->themePalette[i].name) == targetLow) {
                c.lev->themePalette[i].used = 1;
                return static_cast<uint8_t>(i);
            }
        }

        // Find first unused slot
        int freeSlot = -1;
        for (int i = 1; i < 256; ++i) {
            if (c.lev->themePalette[i].name.empty() || c.lev->themePalette[i].used == 0) {
                freeSlot = i;
                break;
            }
        }
        // If full, reclaim slots not actually referenced by any cell (FableWin ZeroAllUnusedThemePaletteEntries)
        if (freeSlot < 0) {
            bool inUse[256] = {};
            for (const auto& cell : c.lev->cells) {
                inUse[cell.themes[0]] = true;
                inUse[cell.themes[1]] = true;
                inUse[cell.themes[2]] = true;
            }
            for (int i = 1; i < 256; ++i) {
                if (!inUse[i]) {
                    c.lev->themePalette[i].name.clear();
                    c.lev->themePalette[i].used = 0;
                    if (freeSlot < 0) freeSlot = i;
                }
            }
        }
        if (freeSlot < 0) return 0;

        c.lev->themePalette[freeSlot].name = themeName;
        c.lev->themePalette[freeSlot].used = 1;

        bool rebuiltTexArray = false;
        if (assets_ && assets_->themesLoaded) {
            if (const auto* def = egostb::ThemeManager::instance().getTheme(themeName)) {
                std::vector<std::string> extra;
                const std::string& bTex = !def->baseTexture.empty() ? def->baseTexture : def->backgroundTexture;
                const std::string& cTex = !def->cliffBaseTexture.empty() ? def->cliffBaseTexture : def->cliffBackgroundTexture;
                if (!bTex.empty()) extra.push_back(bTex);
                if (!cTex.empty()) extra.push_back(cTex);
                if (!def->backgroundTexture.empty()) extra.push_back(def->backgroundTexture);
                if (!def->cliffBackgroundTexture.empty()) extra.push_back(def->cliffBackgroundTexture);
                if (!def->baseBumpMap.empty()) extra.push_back(def->baseBumpMap);
                if (!def->cliffBumpMap.empty()) extra.push_back(def->cliffBumpMap);
                if (!extra.empty()) {
                    rebuiltTexArray = assets_->EnsureTextureNamesInArray(extra);
                }
            }
        }

        if (rebuiltTexArray) {
            for (int ci = 0; ci < static_cast<int>(chunks_.size()); ++ci) {
                RebuildChunkPaletteCB(ci);
            }
        }
        else {
            RebuildChunkPaletteCB(chunkIdx);
        }
        c.themesDirty = true;
        return static_cast<uint8_t>(freeSlot);
    }

    // Re-uploads cellThemeTex, cellBlendTex & paletteCB to GPU after engine theme painting/smearing/replacing
    void RefreshChunkThemes(int chunkIdx) {
        if (chunkIdx < 0 || chunkIdx >= static_cast<int>(chunks_.size()) || !g_pd3dDeviceContext) return;
        auto& c = chunks_[chunkIdx];
        if (!c.lev || !c.cellThemeTex || !c.cellBlendTex) return;

        size_t cellCount = static_cast<size_t>(c.lev->gridWidth) * c.lev->gridHeight;
        if (c.lev->cells.size() < cellCount) return;

        std::vector<uint8_t> themeRGBA(cellCount * 4);
        std::vector<uint8_t> blendRG(cellCount * 2);
        for (size_t i = 0; i < cellCount; ++i) {
            const auto& cell = c.lev->cells[i];
            themeRGBA[i * 4 + 0] = cell.themes[0];
            themeRGBA[i * 4 + 1] = cell.themes[1];
            themeRGBA[i * 4 + 2] = cell.themes[2];
            themeRGBA[i * 4 + 3] = cell.flags;
            blendRG[i * 2 + 0] = cell.blends[0];
            blendRG[i * 2 + 1] = cell.blends[1];
        }
        g_pd3dDeviceContext->UpdateSubresource(c.cellThemeTex, 0, nullptr, themeRGBA.data(), static_cast<UINT>(c.lev->gridWidth * 4), 0);
        g_pd3dDeviceContext->UpdateSubresource(c.cellBlendTex, 0, nullptr, blendRG.data(), static_cast<UINT>(c.lev->gridWidth * 2), 0);
        RebuildChunkPaletteCB(chunkIdx);

        // Also update vertex theme colors if user views shadingMode == 1 (Theme Colors)
        if (shadingMode == 1 && c.vb && c.verts.size() >= cellCount) {
            std::vector<DirectX::XMFLOAT3> palColors(c.lev->themePalette.size(), { 0.35f, 0.45f, 0.28f });
            for (size_t i = 0; i < c.lev->themePalette.size(); ++i) {
                palColors[i] = ThemeSlotColor(c.lev->themePalette[i].name, static_cast<int>(i));
            }
            for (size_t i = 0; i < cellCount; ++i) {
                const auto& cell = c.lev->cells[i];
                float w0 = cell.blends[0] / 255.0f;
                float w1 = cell.blends[1] / 255.0f;
                float w2 = (std::max)(0.0f, 1.0f - w0 - w1);
                float sum = w0 + w1 + w2;
                if (sum < 1e-4f) { w0 = 1.0f; w1 = w2 = 0.0f; sum = 1.0f; }
                w0 /= sum; w1 /= sum; w2 /= sum;
                auto getP = [&](uint8_t idx) -> DirectX::XMFLOAT3 {
                    return (idx < palColors.size()) ? palColors[idx] : DirectX::XMFLOAT3{ 0.35f, 0.45f, 0.28f };
                };
                auto c0 = getP(cell.themes[0]), c1 = getP(cell.themes[1]), c2 = getP(cell.themes[2]);
                c.verts[i].color = { c0.x * w0 + c1.x * w1 + c2.x * w2,
                                     c0.y * w0 + c1.y * w1 + c2.y * w2,
                                     c0.z * w0 + c1.z * w1 + c2.z * w2, 1.0f };
            }
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(c.vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                std::memcpy(mapped.pData, c.verts.data(), c.verts.size() * sizeof(TerrainVertex));
                g_pd3dDeviceContext->Unmap(c.vb, 0);
            }
        }
        c.themesDirty = true;
    }

    // Rebuilds GPU-instanced Local Detail (Flora) across all live chunks after theme painting or height sculpting
    void RebuildFlora() {
        if (!assets_ || chunks_.empty()) {
            flora_.ClearInstances();
            return;
        }
        std::vector<FloraMapInput> floraInputs;
        floraInputs.reserve(chunks_.size());
        for (const auto& c : chunks_) {
            if (!c.lev) continue;
            FloraMapInput fi;
            fi.lev = c.lev.get();
            fi.floraDensityMask = c.floraMask.empty() ? nullptr : &c.floraMask;
            fi.maskWidth = c.width;
            fi.worldX = c.mapX;
            fi.worldY = c.mapY;
            fi.baseX = c.baseX;
            fi.baseZ = c.baseZ;
            fi.stepX = c.stepX;
            fi.stepZ = c.stepZ;
            floraInputs.push_back(fi);
        }
        flora_.BuildForMaps(floraInputs, assets_);
    }

    // Rebuilds GPU foreground water/sea/ice geometry across all live chunks after Water Mode or height edits
    void RebuildWater() {
        if (chunks_.empty()) {
            water_.ClearGeometry();
            totalWaterTriangles = 0;
            return;
        }
        std::vector<egostb::PrecomputedWaterGrid> grids;
        grids.reserve(chunks_.size());
        std::vector<WaterMapInput> waterInputs;
        waterInputs.reserve(chunks_.size());
        for (const auto& c : chunks_) {
            if (!c.lev) continue;
            grids.push_back(egostb::buildWaterGrid(*c.lev));
            WaterMapInput wi;
            wi.lev = c.lev.get();
            wi.waterGrid = &grids.back();
            wi.baseX = c.baseX;
            wi.baseZ = c.baseZ;
            wi.stepX = c.stepX;
            wi.stepZ = c.stepZ;
            wi.isSeaMap = c.isSeaMap;
            waterInputs.push_back(wi);
        }
        water_.BuildFromMaps(waterInputs);
        totalWaterTriangles = water_.GetForegroundTriangleCount();
    }

    // Recomputes heights, smooth normals, cliff normals, skirt vertices, patch AABBs & dynamic GPU VB after heightmap sculpting
    void RefreshChunkArea(int chunkIdx, int minGX, int minGY, int maxGX, int maxGY) {
        if (chunkIdx < 0 || chunkIdx >= static_cast<int>(chunks_.size())) return;
        auto& c = chunks_[chunkIdx];
        if (!c.lev || c.verts.size() < c.gridVertCount || !c.vb || !g_pd3dDeviceContext) return;

        int x0 = std::clamp(minGX - 2, 0, c.width - 1);
        int y0 = std::clamp(minGY - 2, 0, c.height - 1);
        int x1 = std::clamp(maxGX + 2, 0, c.width - 1);
        int y1 = std::clamp(maxGY + 2, 0, c.height - 1);

        auto cellH = [&](int gx, int gy) -> float {
            int cx = std::clamp(gx, 0, c.width - 1);
            int cy = std::clamp(gy, 0, c.height - 1);
            float raw = c.lev->getCell(cx, cy).height;
            return static_cast<float>(static_cast<int>(raw * 128.0f)) * 0.0078125f;
        };

        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                size_t idx = static_cast<size_t>(y) * c.width + x;
                float wy = cellH(x, y);
                c.verts[idx].pos.y = wy;
                c.verts[idx].normal = ComputeFableMapNormal(*c.lev, x, y);
                c.verts[idx].cliffNormal = ComputeFableCliffNormal(*c.lev, x, y);
            }
        }

        // Update appended border skirt vertices
        for (size_t si = 0; si < c.skirtSrcIdx.size(); ++si) {
            uint32_t src = c.skirtSrcIdx[si];
            if (src < c.gridVertCount && c.gridVertCount + si < c.verts.size()) {
                c.verts[c.gridVertCount + si] = c.verts[src];
                c.verts[c.gridVertCount + si].pos.y -= 3.5f;
            }
        }

        // Recompute affected patch AABBs and chunk AABB
        c.bmin = {  1e9f,  1e9f,  1e9f };
        c.bmax = { -1e9f, -1e9f, -1e9f };
        for (auto& tp : c.patches) {
            if (tp.x1 >= x0 && tp.x0 <= x1 && tp.y1 >= y0 && tp.y0 <= y1) {
                tp.bmin = {  1e9f,  1e9f,  1e9f };
                tp.bmax = { -1e9f, -1e9f, -1e9f };
                for (int y = tp.y0; y <= tp.y1; ++y) {
                    for (int x = tp.x0; x <= tp.x1; ++x) {
                        const auto& p = c.verts[static_cast<size_t>(y) * c.width + x].pos;
                        tp.bmin.x = (std::min)(tp.bmin.x, p.x); tp.bmin.y = (std::min)(tp.bmin.y, p.y); tp.bmin.z = (std::min)(tp.bmin.z, p.z);
                        tp.bmax.x = (std::max)(tp.bmax.x, p.x); tp.bmax.y = (std::max)(tp.bmax.y, p.y); tp.bmax.z = (std::max)(tp.bmax.z, p.z);
                    }
                }
            }
            c.bmin.x = (std::min)(c.bmin.x, tp.bmin.x); c.bmin.y = (std::min)(c.bmin.y, tp.bmin.y); c.bmin.z = (std::min)(c.bmin.z, tp.bmin.z);
            c.bmax.x = (std::max)(c.bmax.x, tp.bmax.x); c.bmax.y = (std::max)(c.bmax.y, tp.bmax.y); c.bmax.z = (std::max)(c.bmax.z, tp.bmax.z);
        }

        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED(g_pd3dDeviceContext->Map(c.vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            std::memcpy(mapped.pData, c.verts.data(), c.verts.size() * sizeof(TerrainVertex));
            g_pd3dDeviceContext->Unmap(c.vb, 0);
        }
        c.heightsDirty = true;

        // Bind/stitch shared borders with any adjacent loaded chunks so sculpting never tears seams (#11)
        if (chunks_.size() > 1 && (x0 == 0 || y0 == 0 || x1 == c.width - 1 || y1 == c.height - 1)) {
            SyncAdjacentChunkBorders(chunkIdx, x0, y0, x1, y1);
        }
    }

    // Binds shared border vertices & normals between chunkIdx and any adjacent loaded chunks (#11)
    void SyncAdjacentChunkBorders(int chunkIdx, int x0, int y0, int x1, int y1) {
        if (chunkIdx < 0 || chunkIdx >= static_cast<int>(chunks_.size()) || !g_pd3dDeviceContext) return;
        auto& c = chunks_[chunkIdx];
        if (!c.lev) return;

        bool srcNormModified = false;
        for (int oci = 0; oci < static_cast<int>(chunks_.size()); ++oci) {
            if (oci == chunkIdx) continue;
            auto& oc = chunks_[oci];
            if (!oc.lev || oc.verts.size() < oc.gridVertCount || !oc.vb) continue;

            // Quick AABB overlap check (with 1m margin)
            float cMaxX = c.baseX + (c.width - 1) * c.stepX;
            float cMaxZ = c.baseZ + (c.height - 1) * c.stepZ;
            float ocMaxX = oc.baseX + (oc.width - 1) * oc.stepX;
            float ocMaxZ = oc.baseZ + (oc.height - 1) * oc.stepZ;
            if (cMaxX < oc.baseX - 1.0f || c.baseX > ocMaxX + 1.0f ||
                cMaxZ < oc.baseZ - 1.0f || c.baseZ > ocMaxZ + 1.0f) continue;

            bool adjDirty = false;
            auto syncBorderVert = [&](int x, int y) {
                float wx = c.baseX + x * c.stepX;
                float wz = c.baseZ + y * c.stepZ;
                float fx = (wx - oc.baseX) / ((std::fabs(oc.stepX) > 1e-5f) ? oc.stepX : 1.0f);
                float fz = (wz - oc.baseZ) / ((std::fabs(oc.stepZ) > 1e-5f) ? oc.stepZ : 1.0f);
                int ox = static_cast<int>(std::llround(fx));
                int oz = static_cast<int>(std::llround(fz));
                if (ox < 0 || oz < 0 || ox >= oc.width || oz >= oc.height) return;
                if (std::fabs(fx - static_cast<float>(ox)) > 0.05f || std::fabs(fz - static_cast<float>(oz)) > 0.05f) return;

                size_t sIdx = static_cast<size_t>(y) * c.width + x;
                size_t oIdx = static_cast<size_t>(oz) * oc.width + ox;
                float h = c.lev->getCell(x, y).height;
                if (std::fabs(oc.lev->getCell(ox, oz).height - h) > 1e-5f) {
                    oc.lev->getCell(ox, oz).height = h;
                    oc.verts[oIdx].pos.y = c.verts[sIdx].pos.y;
                    adjDirty = true;
                }
                // Average normals & cliff normals seamlessly across both chunks
                DirectX::XMFLOAT3 nA = ComputeFableMapNormal(*c.lev, x, y);
                DirectX::XMFLOAT3 nB = ComputeFableMapNormal(*oc.lev, ox, oz);
                float nx = nA.x + nB.x, ny = nA.y + nB.y, nz = nA.z + nB.z;
                float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
                if (nl > 1e-5f) {
                    DirectX::XMFLOAT3 avgN = { nx / nl, ny / nl, nz / nl };
                    c.verts[sIdx].normal = avgN;
                    oc.verts[oIdx].normal = avgN;
                    srcNormModified = true;
                    adjDirty = true;
                }
                DirectX::XMFLOAT3 cnA = ComputeFableCliffNormal(*c.lev, x, y);
                DirectX::XMFLOAT3 cnB = ComputeFableCliffNormal(*oc.lev, ox, oz);
                float cnx = cnA.x + cnB.x, cny = cnA.y + cnB.y, cnz = cnA.z + cnB.z;
                float cnl = std::sqrt(cnx * cnx + cny * cny + cnz * cnz);
                if (cnl > 1e-5f) {
                    DirectX::XMFLOAT3 avgCN = { cnx / cnl, cny / cnl, cnz / cnl };
                    c.verts[sIdx].cliffNormal = avgCN;
                    oc.verts[oIdx].cliffNormal = avgCN;
                }
            };

            if (x0 == 0)           { for (int y = y0; y <= y1; ++y) syncBorderVert(0, y); }
            if (x1 == c.width - 1) { for (int y = y0; y <= y1; ++y) syncBorderVert(c.width - 1, y); }
            if (y0 == 0)           { for (int x = x0; x <= x1; ++x) syncBorderVert(x, 0); }
            if (y1 == c.height - 1){ for (int x = x0; x <= x1; ++x) syncBorderVert(x, c.height - 1); }

            if (adjDirty) {
                for (size_t si = 0; si < oc.skirtSrcIdx.size(); ++si) {
                    uint32_t src = oc.skirtSrcIdx[si];
                    if (src < oc.gridVertCount && oc.gridVertCount + si < oc.verts.size()) {
                        oc.verts[oc.gridVertCount + si] = oc.verts[src];
                        oc.verts[oc.gridVertCount + si].pos.y -= 3.5f;
                    }
                }
                D3D11_MAPPED_SUBRESOURCE om = {};
                if (SUCCEEDED(g_pd3dDeviceContext->Map(oc.vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &om))) {
                    std::memcpy(om.pData, oc.verts.data(), oc.verts.size() * sizeof(TerrainVertex));
                    g_pd3dDeviceContext->Unmap(oc.vb, 0);
                }
                oc.heightsDirty = true;
            }
        }
        if (srcNormModified && c.vb) {
            for (size_t si = 0; si < c.skirtSrcIdx.size(); ++si) {
                uint32_t src = c.skirtSrcIdx[si];
                if (src < c.gridVertCount && c.gridVertCount + si < c.verts.size()) {
                    c.verts[c.gridVertCount + si] = c.verts[src];
                    c.verts[c.gridVertCount + si].pos.y -= 3.5f;
                }
            }
            D3D11_MAPPED_SUBRESOURCE sm = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(c.vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &sm))) {
                std::memcpy(sm.pData, c.verts.data(), c.verts.size() * sizeof(TerrainVertex));
                g_pd3dDeviceContext->Unmap(c.vb, 0);
            }
        }
    }

    // Serializes a binary-valid Fable CNavQuadTree (version 8, END_QUAD_TREE_SYMBOL = 0xacbdef12)
    // across all active navigation layers (Layer 0 = terrain, Layers 1..8 = upper floors/bridges)
    static std::vector<uint8_t> BuildFableNavQuadTreeBlob(const egostb::LevData& lev, uint32_t startOffsetInFile) {
        struct QNode {
            bool isBlocked = false;
            bool isLeaf = true;
            uint8_t level = 0; // 0=32m, 1=16m, 2=8m, 3=4m, 4=2m, 5=1m
            uint8_t navLayer = 0;
            float cx = 0.0f, cy = 0.0f;
            int x0 = 0, y0 = 0, sz = 1;
            int32_t region = 0;
            uint8_t cost = 128;
            int32_t fileIndex = 0;
            int child[4] = { -1, -1, -1, -1 }; // TL(x0,y0), TR(x0+h,y0), BL(x0,y0+h), BR(x0+h,y0+h)
            std::vector<int32_t> neighbours;
        };

        const int W = (std::max)(32, (lev.width / 32) * 32);
        const int H = (std::max)(32, (lev.height / 32) * 32);
        const int topW = W / 32;
        const int topH = H / 32;

        // Determine highest layer that actually contains navigable cells (minimum 1 = Layer 0)
        int numLayers = (std::max)(1, std::clamp(lev.navLayerCount, 1, egostb::LevData::kMaxNavLayers));
        for (int l = egostb::LevData::kMaxNavLayers - 1; l >= 1; --l) {
            const auto& g = lev.getNavLayer(l);
            bool hasAny = false;
            for (uint8_t v : g) { if (v == 1 || v == 2 || v == 3) { hasAny = true; break; } }
            if (hasAny) { numLayers = (std::max)(numLayers, l + 1); break; }
        }

        std::vector<QNode> nodes;
        nodes.reserve(4096 * numLayers);
        std::vector<int> topRoots;
        topRoots.reserve(static_cast<size_t>(topW) * topH * numLayers);
        std::vector<std::vector<int>> layerCellToLeaf(numLayers);
        int32_t numRegions = 0;

        for (int layer = 0; layer < numLayers; ++layer) {
            const auto& srcGrid = lev.getNavLayer(layer);
            // Classify each 1m cell: 0=blocked, 1=villager preferred (cost 0 on L0 / 64 on upper), 2=standard navigable (cost 128)
            std::vector<uint8_t> cellClass(static_cast<size_t>(W) * H, 0);
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    uint8_t s = 4;
                    if (x < lev.width && y < lev.height && static_cast<size_t>(y) * lev.width + x < srcGrid.size()) {
                        s = srcGrid[static_cast<size_t>(y) * lev.width + x];
                    }
                    if (s == 1 || s == 3) cellClass[static_cast<size_t>(y) * W + x] = 1;
                    else if (s == 2) cellClass[static_cast<size_t>(y) * W + x] = 2;
                    else cellClass[static_cast<size_t>(y) * W + x] = 0;
                }
            }

            // Connected component region IDs across navigable cells in this layer
            std::vector<int32_t> cellRegion(static_cast<size_t>(W) * H, 0);
            std::vector<std::pair<int, int>> bfs;
            bfs.reserve(1024);
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    size_t idx = static_cast<size_t>(y) * W + x;
                    if (cellClass[idx] == 0 || cellRegion[idx] != 0) continue;
                    ++numRegions;
                    cellRegion[idx] = numRegions;
                    bfs.clear();
                    bfs.push_back({ x, y });
                    size_t head = 0;
                    while (head < bfs.size()) {
                        auto [cx, cy] = bfs[head++];
                        static const int dx[4] = { -1, 1, 0, 0 };
                        static const int dy[4] = { 0, 0, -1, 1 };
                        for (int d = 0; d < 4; ++d) {
                            int nx = cx + dx[d], ny = cy + dy[d];
                            if (nx < 0 || nx >= W || ny < 0 || ny >= H) continue;
                            size_t ni = static_cast<size_t>(ny) * W + nx;
                            if (cellClass[ni] != 0 && cellRegion[ni] == 0) {
                                cellRegion[ni] = numRegions;
                                bfs.push_back({ nx, ny });
                            }
                        }
                    }
                }
            }

            auto& cellToLeaf = layerCellToLeaf[layer];
            cellToLeaf.assign(static_cast<size_t>(W) * H, -1);

            std::function<int(int, int, int, uint8_t)> buildRec = [&](int x0, int y0, int sz, uint8_t lvl) -> int {
                uint8_t firstCls = cellClass[static_cast<size_t>(y0) * W + x0];
                int32_t firstReg = cellRegion[static_cast<size_t>(y0) * W + x0];
                bool uniform = true;
                for (int y = y0; y < y0 + sz && uniform; ++y) {
                    for (int x = x0; x < x0 + sz; ++x) {
                        size_t i = static_cast<size_t>(y) * W + x;
                        if (cellClass[i] != firstCls || cellRegion[i] != firstReg) { uniform = false; break; }
                    }
                }
                if (uniform || sz <= 1) {
                    int id = static_cast<int>(nodes.size());
                    QNode n;
                    n.isBlocked = (firstCls == 0);
                    n.isLeaf = true;
                    n.level = lvl;
                    n.navLayer = static_cast<uint8_t>(layer);
                    n.x0 = x0; n.y0 = y0; n.sz = sz;
                    n.cx = static_cast<float>(x0) + sz * 0.5f;
                    n.cy = static_cast<float>(y0) + sz * 0.5f;
                    n.region = firstReg;
                    // Exact FableWin TopologyWeights: Preferred=0 (or 64 on upper layers), Standard Navigable=128
                    n.cost = (firstCls == 2) ? 128 : (layer == 0 ? 0 : 64);
                    nodes.push_back(n);
                    if (!n.isBlocked) {
                        for (int y = y0; y < y0 + sz; ++y)
                            for (int x = x0; x < x0 + sz; ++x)
                                cellToLeaf[static_cast<size_t>(y) * W + x] = id;
                    }
                    return id;
                }
                int half = sz / 2;
                int id = static_cast<int>(nodes.size());
                nodes.push_back(QNode{});
                nodes[id].isBlocked = false;
                nodes[id].isLeaf = false;
                nodes[id].level = lvl;
                nodes[id].navLayer = static_cast<uint8_t>(layer);
                nodes[id].x0 = x0; nodes[id].y0 = y0; nodes[id].sz = sz;
                nodes[id].cx = static_cast<float>(x0) + sz * 0.5f;
                nodes[id].cy = static_cast<float>(y0) + sz * 0.5f;
                int c0 = buildRec(x0,        y0,        half, static_cast<uint8_t>(lvl + 1));
                int c1 = buildRec(x0 + half, y0,        half, static_cast<uint8_t>(lvl + 1));
                int c2 = buildRec(x0,        y0 + half, half, static_cast<uint8_t>(lvl + 1));
                int c3 = buildRec(x0 + half, y0 + half, half, static_cast<uint8_t>(lvl + 1));
                nodes[id].child[0] = c0;
                nodes[id].child[1] = c1;
                nodes[id].child[2] = c2;
                nodes[id].child[3] = c3;
                return id;
            };

            for (int ty = 0; ty < topH; ++ty) {
                for (int tx = 0; tx < topW; ++tx) {
                    topRoots.push_back(buildRec(tx * 32, ty * 32, 32, 0));
                }
            }
        }

        // Assign 1-based fileIndex matching CNavQuadTree::AddToIndexTable (index 0 = shared BlockedNode)
        int32_t nextIdx = 1;
        std::function<void(int, bool)> assignIdx = [&](int id, bool top) {
            auto& n = nodes[id];
            if (n.isBlocked) {
                n.fileIndex = 0;
                if (top) ++nextIdx;
                return;
            }
            if (!n.isLeaf) {
                for (int k = 0; k < 4; ++k) {
                    if (!nodes[n.child[k]].isBlocked) assignIdx(n.child[k], false);
                }
            }
            n.fileIndex = nextIdx++;
        };
        for (int rootId : topRoots) assignIdx(rootId, true);
        int32_t totalWrittenNodes = nextIdx - 1;

        // Build 4-edge leaf neighbour lists per layer (symmetric deduplicated)
        for (size_t id = 0; id < nodes.size(); ++id) {
            auto& n = nodes[id];
            if (n.isBlocked || !n.isLeaf) continue;
            const auto& cellToLeaf = layerCellToLeaf[n.navLayer];
            auto tryAddEdgeCell = [&](int ex, int ey) {
                if (ex < 0 || ex >= W || ey < 0 || ey >= H) return;
                int other = cellToLeaf[static_cast<size_t>(ey) * W + ex];
                if (other < 0 || other == static_cast<int>(id)) return;
                int32_t oIdx = nodes[other].fileIndex;
                if (std::find(n.neighbours.begin(), n.neighbours.end(), oIdx) == n.neighbours.end()) {
                    n.neighbours.push_back(oIdx);
                }
            };
            for (int i = 0; i < n.sz; ++i) {
                tryAddEdgeCell(n.x0 + i, n.y0 - 1);
                tryAddEdgeCell(n.x0 + i, n.y0 + n.sz);
                tryAddEdgeCell(n.x0 - 1, n.y0 + i);
                tryAddEdgeCell(n.x0 + n.sz, n.y0 + i);
            }
        }

        std::vector<uint8_t> out;
        out.reserve(nodes.size() * 28 + 64);
        auto pushU8  = [&](uint8_t v)  { out.push_back(v); };
        auto pushI32 = [&](int32_t v)  { const uint8_t* p = reinterpret_cast<const uint8_t*>(&v); out.insert(out.end(), p, p + 4); };
        auto pushU32 = [&](uint32_t v) { const uint8_t* p = reinterpret_cast<const uint8_t*>(&v); out.insert(out.end(), p, p + 4); };
        auto pushF32 = [&](float v)    { const uint8_t* p = reinterpret_cast<const uint8_t*>(&v); out.insert(out.end(), p, p + 4); };

        pushI32(0); // end_of_data placeholder (patched at end)
        pushI32(8); // QUAD_TREE_VERSION_NUMBER = 8
        pushF32(static_cast<float>(W));
        pushF32(static_cast<float>(H));
        pushU32(static_cast<uint32_t>(numRegions));
        pushU32(0); // ActionPoints count
        pushU32(static_cast<uint32_t>(numLayers)); // NavigationLayers count (1..9)
        pushI32(totalWrittenNodes);

        std::function<void(int, bool)> writeNode = [&](int id, bool top) {
            const auto& n = nodes[id];
            if (n.isBlocked) {
                if (top) {
                    pushU8(0); // switchable
                    pushU8(1); // top_level
                    pushU8(1); // blocked
                }
                return;
            }
            pushU8(0); // switchable
            pushU8(top ? 1 : 0);
            pushU8(0); // blocked
            pushU8(n.isLeaf ? 1 : 0);
            pushU8(n.level);
            pushU8(n.navLayer);
            pushF32(n.cx);
            pushF32(n.cy);
            pushI32(n.fileIndex);
            if (n.isLeaf) {
                pushI32(n.region);
                pushU8(n.cost);
                pushU32(static_cast<uint32_t>(n.neighbours.size()));
                for (int32_t nb : n.neighbours) pushI32(nb);
            }
            else {
                for (int k = 0; k < 4; ++k) pushI32(nodes[n.child[k]].fileIndex);
                for (int k = 0; k < 4; ++k) writeNode(n.child[k], false);
            }
        };
        for (int rootId : topRoots) writeNode(rootId, true);
        pushU32(0xacbdef12u); // END_QUAD_TREE_SYMBOL

        int32_t endPos = static_cast<int32_t>(startOffsetInFile + out.size());
        std::memcpy(out.data(), &endPos, 4);
        return out;
    }

    // Saves modified heights, themes, survey layers (passability/cam/sound/minimap/reflection/pref/atmos) and navigability into .lev
    bool SaveDirtyLevFiles(int& outSavedCount, std::string& outError) {
        outSavedCount = 0;
        outError.clear();
        for (auto& c : chunks_) {
            if ((!c.heightsDirty && !c.themesDirty && !c.surveyDirty && !c.navDirty) || !c.lev || c.levPath.empty()) continue;

            std::ifstream in(c.levPath, std::ios::binary);
            if (!in.is_open()) {
                outError = "Failed to open for reading: " + c.levPath;
                return false;
            }
            in.seekg(0, std::ios::end);
            std::streamoff fsz = in.tellg();
            in.seekg(0, std::ios::beg);
            if (fsz < 67643) {
                outError = "Invalid .lev size: " + c.levPath;
                return false;
            }
            std::vector<uint8_t> buf(static_cast<size_t>(fsz));
            in.read(reinterpret_cast<char*>(buf.data()), fsz);
            in.close();

            // 0. Auto-heal CFileFormatMapHeader SerialiseVersionNumber if created with older EgoCore (5 -> 9)
            if (buf.size() >= 30) {
                uint32_t mhLen = 0;
                std::memcpy(&mhLen, buf.data() + 25, 4);
                if (mhLen == 67618 && buf[29] == 5) {
                    buf[29] = 9;
                }
            }

            // 1. Patch LargeThemePalette at offset 47
            if (c.themesDirty && buf.size() >= 47 + 256 * 132) {
                for (size_t i = 0; i < 256 && i < c.lev->themePalette.size(); ++i) {
                    size_t off = 47 + i * 132;
                    std::memset(buf.data() + off, 0, 128);
                    const std::string& nm = c.lev->themePalette[i].name;
                    size_t copyLen = (std::min)(nm.size(), size_t(127));
                    if (copyLen > 0) std::memcpy(buf.data() + off, nm.data(), copyLen);
                    uint32_t usedVal = c.lev->themePalette[i].used;
                    std::memcpy(buf.data() + off + 128, &usedVal, 4);
                }
            }

            // 2. Patch AtmosThemePalette at offset 33847
            if (c.surveyDirty && buf.size() >= 33847 + 256 * 132) {
                for (size_t i = 0; i < 256 && i < c.lev->atmosThemePalette.size(); ++i) {
                    size_t off = 33847 + i * 132;
                    std::memset(buf.data() + off, 0, 128);
                    const std::string& nm = c.lev->atmosThemePalette[i].name;
                    size_t copyLen = (std::min)(nm.size(), size_t(127));
                    if (copyLen > 0) std::memcpy(buf.data() + off, nm.data(), copyLen);
                    uint32_t usedVal = c.lev->atmosThemePalette[i].used;
                    std::memcpy(buf.data() + off + 128, &usedVal, 4);
                }
            }

            // 3. Locate existing sound theme string block [67643 .. cellsStart)
            size_t oldCellsStart = 67643;
            while (oldCellsStart + 4 < buf.size()) {
                uint32_t strLen = 0;
                std::memcpy(&strLen, buf.data() + oldCellsStart, 4);
                if (strLen == 0 || strLen > 256 || oldCellsStart + 4 + strLen > buf.size()) break;
                bool isAscii = true;
                for (uint32_t k = 0; k < strLen; ++k) {
                    uint8_t ch = buf[oldCellsStart + 4 + k];
                    if (ch < 32 || ch >= 127) { isAscii = false; break; }
                }
                if (!isAscii) break;
                oldCellsStart += 4 + strLen;
            }

            // Build new sound theme string block if surveyDirty
            std::vector<uint8_t> newSoundBlock;
            if (c.surveyDirty) {
                for (const auto& s : c.lev->soundThemes) {
                    uint32_t len = static_cast<uint32_t>(s.size());
                    const uint8_t* lp = reinterpret_cast<const uint8_t*>(&len);
                    newSoundBlock.insert(newSoundBlock.end(), lp, lp + 4);
                    newSoundBlock.insert(newSoundBlock.end(), s.begin(), s.end());
                }
            }
            else {
                newSoundBlock.assign(buf.begin() + 67643, buf.begin() + oldCellsStart);
            }

            size_t oldSoundLen = oldCellsStart - 67643;
            int64_t soundDelta = static_cast<int64_t>(newSoundBlock.size()) - static_cast<int64_t>(oldSoundLen);
            if (soundDelta != 0 || c.surveyDirty) {
                uint32_t noSoundEntries = static_cast<uint32_t>(1 + c.lev->soundThemes.size());
                std::memcpy(buf.data() + 33843, &noSoundEntries, 4);
            }
            if (soundDelta != 0) {
                std::vector<uint8_t> rebuilt;
                rebuilt.reserve(static_cast<size_t>(static_cast<int64_t>(buf.size()) + soundDelta));
                rebuilt.insert(rebuilt.end(), buf.begin(), buf.begin() + 67643);
                rebuilt.insert(rebuilt.end(), newSoundBlock.begin(), newSoundBlock.end());
                rebuilt.insert(rebuilt.end(), buf.begin() + oldCellsStart, buf.end());
                buf.swap(rebuilt);

                // Shift CFileFormatLevel tail offsets (+9 Thing, +13 Brush, +17 NavData, +21 NavSections)
                for (size_t offPos : { size_t(9), size_t(13), size_t(17), size_t(21) }) {
                    if (offPos + 4 <= buf.size()) {
                        int32_t v = 0;
                        std::memcpy(&v, buf.data() + offPos, 4);
                        if (v >= static_cast<int32_t>(oldCellsStart)) {
                            v = static_cast<int32_t>(v + soundDelta);
                            std::memcpy(buf.data() + offPos, &v, 4);
                        }
                    }
                }
            }
            else if (c.surveyDirty && !newSoundBlock.empty()) {
                std::memcpy(buf.data() + 67643, newSoundBlock.data(), newSoundBlock.size());
            }

            // 4. Patch HeightMap cells
            size_t curr = 67643 + newSoundBlock.size();
            size_t totalCells = static_cast<size_t>(c.lev->gridWidth) * c.lev->gridHeight;
            for (size_t idx = 0; idx < totalCells && idx < c.lev->cells.size(); ++idx) {
                if (curr + 4 > buf.size()) break;
                uint32_t cellLen = 0;
                std::memcpy(&cellLen, buf.data() + curr, 4);
                if (cellLen < 15 || curr + cellLen > buf.size()) break;
                if (c.heightsDirty) {
                    float normH = std::clamp(c.lev->cells[idx].height / 2048.0f, 0.0f, 1.0f);
                    std::memcpy(buf.data() + curr + 5, &normH, 4);
                }
                if (c.themesDirty) {
                    buf[curr + 10] = c.lev->cells[idx].themes[0];
                    buf[curr + 11] = c.lev->cells[idx].themes[1];
                    buf[curr + 12] = c.lev->cells[idx].themes[2];
                    buf[curr + 13] = c.lev->cells[idx].blends[0];
                    buf[curr + 14] = c.lev->cells[idx].blends[1];
                }
                if (c.surveyDirty && cellLen >= 21) {
                    buf[curr + 15] = c.lev->cells[idx].passable;
                    buf[curr + 16] = c.lev->cells[idx].cameraPassable;
                    buf[curr + 17] = static_cast<uint8_t>(c.lev->cells[idx].soundLayer);
                    buf[curr + 18] = static_cast<uint8_t>(c.lev->cells[idx].minimapZone);
                    buf[curr + 19] = c.lev->cells[idx].shorePoint;
                    buf[curr + 20] = c.lev->cells[idx].navPreferred;
                }
                curr += cellLen;
            }

            // 5. Patch GameMap cells (4x4m atmos themes, blends, soundThemeIndex)
            uint32_t mapVer = 0;
            std::memcpy(&mapVer, buf.data() + 33839, 4);
            if (mapVer >= 2) {
                size_t gCount = static_cast<size_t>(c.lev->gameMapWidth) * c.lev->gameMapHeight;
                for (size_t i = 0; i < gCount && i < c.lev->gameCells.size(); ++i) {
                    if (curr + 4 > buf.size()) break;
                    uint32_t cl = 0;
                    std::memcpy(&cl, buf.data() + curr, 4);
                    if (cl < 10 || curr + cl > buf.size()) break;
                    // Auto-heal CFileFormatGameMapCell SerialiseVersionNumber if created with older EgoCore (3 -> 1)
                    if (cl == 11 && buf[curr + 4] == 3) {
                        buf[curr + 4] = 1;
                    }
                    if (c.surveyDirty) {
                        const auto& gc = c.lev->gameCells[i];
                        buf[curr + 5] = gc.atmosThemes[0];
                        buf[curr + 6] = gc.atmosThemes[1];
                        buf[curr + 7] = gc.atmosThemes[2];
                        buf[curr + 8] = gc.atmosBlends[0];
                        buf[curr + 9] = gc.atmosBlends[1];
                        if (mapVer >= 3 && cl >= 11) {
                            buf[curr + 10] = static_cast<uint8_t>(gc.soundThemeIndex);
                        }
                    }
                    curr += cl;
                }
            }

            // 6. If navDirty, append fresh binary CNavQuadTree v8 + NavigationSections ("NULL")
            if (c.navDirty && buf.size() >= 25) {
                // Truncate any old nav data if it sits at the end of the file so files don't bloat on repeated saves
                int32_t oldNavData = 0, oldNavSec = 0, thingOff = 0, brushOff = 0;
                std::memcpy(&thingOff, buf.data() + 9, 4);
                std::memcpy(&brushOff, buf.data() + 13, 4);
                std::memcpy(&oldNavData, buf.data() + 17, 4);
                std::memcpy(&oldNavSec, buf.data() + 21, 4);
                int32_t minNav = (oldNavData > 0 && oldNavSec > 0) ? (std::min)(oldNavData, oldNavSec)
                               : (oldNavData > 0 ? oldNavData : oldNavSec);
                if (minNav >= static_cast<int32_t>(curr) && minNav > thingOff && minNav > brushOff &&
                    static_cast<size_t>(minNav) <= buf.size()) {
                    buf.resize(static_cast<size_t>(minNav));
                }

                uint32_t newNavDataOff = static_cast<uint32_t>(buf.size());
                auto navBlob = BuildFableNavQuadTreeBlob(*c.lev, newNavDataOff);
                buf.insert(buf.end(), navBlob.begin(), navBlob.end());

                uint32_t newNavSecOff = static_cast<uint32_t>(buf.size());
                // NavigationSections: int32 endSec, int32 count=1, int32 nameLen=4, "NULL", int32 offset=newNavDataOff
                int32_t secCount = 1;
                int32_t nameLen = 4;
                int32_t endSec = static_cast<int32_t>(newNavSecOff + 4 + 4 + 4 + 4 + 4);
                auto appendRaw = [&](const void* p, size_t n) {
                    const uint8_t* b = reinterpret_cast<const uint8_t*>(p);
                    buf.insert(buf.end(), b, b + n);
                };
                appendRaw(&endSec, 4);
                appendRaw(&secCount, 4);
                appendRaw(&nameLen, 4);
                appendRaw("NULL", 4);
                appendRaw(&newNavDataOff, 4);

                int32_t nd = static_cast<int32_t>(newNavDataOff);
                int32_t ns = static_cast<int32_t>(newNavSecOff);
                std::memcpy(buf.data() + 17, &nd, 4);
                std::memcpy(buf.data() + 21, &ns, 4);
            }

            std::ofstream out(c.levPath, std::ios::binary | std::ios::trunc);
            if (!out.is_open()) {
                outError = "Failed to open for writing: " + c.levPath;
                return false;
            }
            out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
            out.close();
            c.heightsDirty = false;
            c.themesDirty = false;
            c.surveyDirty = false;
            c.navDirty = false;
            outSavedCount++;
        }
        return true;
    }
    DirectX::XMMATRIX GetLastView() const { return DirectX::XMLoadFloat4x4(&lastView_); }
    DirectX::XMMATRIX GetLastProj() const { return DirectX::XMLoadFloat4x4(&lastProj_); }
    std::vector<ObjectRenderer::SectionInfo>& GetQuestSections() { return objects_.GetSections(); }
    void SetAllQuestSectionsEnabled(bool enabled) { objects_.SetAllSectionsEnabled(enabled); }
    void SetBaseQuestSectionOnly() { objects_.SetBaseSectionOnly(); }

    bool SampleTerrainHeight(float wx, float wz, float& outY) const {
        for (const auto& c : chunks_) {
            if (!c.lev || c.width < 2 || c.height < 2) continue;
            float gx = (wx - c.baseX) / c.stepX;
            float gz = (wz - c.baseZ) / c.stepZ;
            if (gx >= 0.0f && gz >= 0.0f && gx <= static_cast<float>(c.width - 1) && gz <= static_cast<float>(c.height - 1)) {
                int x0 = std::clamp(static_cast<int>(std::floor(gx)), 0, c.width - 2);
                int z0 = std::clamp(static_cast<int>(std::floor(gz)), 0, c.height - 2);
                float fx = std::clamp(gx - static_cast<float>(x0), 0.0f, 1.0f);
                float fz = std::clamp(gz - static_cast<float>(z0), 0.0f, 1.0f);
                float h00 = c.lev->getCell(x0, z0).height;
                float h10 = c.lev->getCell(x0 + 1, z0).height;
                float h01 = c.lev->getCell(x0, z0 + 1).height;
                float h11 = c.lev->getCell(x0 + 1, z0 + 1).height;
                float h0 = h00 + (h10 - h00) * fx;
                float h1 = h01 + (h11 - h01) * fx;
                outY = h0 + (h1 - h0) * fz;
                return true;
            }
        }
        return false;
    }

    // Fast 2-level terrain raycast (chunk AABB -> 16x16 patch AABB -> exact terrain quad triangles)
    bool RayIntersectTerrain(const DirectX::XMFLOAT3& ro, const DirectX::XMFLOAT3& rd, float& outT) const {
        auto rayAABB = [](const DirectX::XMFLOAT3& o, const DirectX::XMFLOAT3& d,
                          const DirectX::XMFLOAT3& mn, const DirectX::XMFLOAT3& mx, float& tMinOut) -> bool {
            float tmin = 0.0f, tmax = 1e9f;
            const float ov[3] = { o.x, o.y, o.z };
            const float dv[3] = { d.x, d.y, d.z };
            const float b0[3] = { mn.x, mn.y, mn.z };
            const float b1[3] = { mx.x, mx.y, mx.z };
            for (int a = 0; a < 3; ++a) {
                if (std::fabs(dv[a]) < 1e-7f) {
                    if (ov[a] < b0[a] || ov[a] > b1[a]) return false;
                }
                else {
                    float inv = 1.0f / dv[a];
                    float t0 = (b0[a] - ov[a]) * inv;
                    float t1 = (b1[a] - ov[a]) * inv;
                    if (t0 > t1) std::swap(t0, t1);
                    tmin = (std::max)(tmin, t0);
                    tmax = (std::min)(tmax, t1);
                    if (tmax < tmin) return false;
                }
            }
            tMinOut = tmin;
            return true;
        };

        auto rayTri = [&](const DirectX::XMFLOAT3& v0, const DirectX::XMFLOAT3& v1, const DirectX::XMFLOAT3& v2, float& bestT) {
            float e1x = v1.x - v0.x, e1y = v1.y - v0.y, e1z = v1.z - v0.z;
            float e2x = v2.x - v0.x, e2y = v2.y - v0.y, e2z = v2.z - v0.z;
            float px = rd.y * e2z - rd.z * e2y;
            float py = rd.z * e2x - rd.x * e2z;
            float pz = rd.x * e2y - rd.y * e2x;
            float det = e1x * px + e1y * py + e1z * pz;
            if (std::fabs(det) < 1e-8f) return;
            float inv = 1.0f / det;
            float tx = ro.x - v0.x, ty = ro.y - v0.y, tz = ro.z - v0.z;
            float u = (tx * px + ty * py + tz * pz) * inv;
            if (u < 0.0f || u > 1.0f) return;
            float qx = ty * e1z - tz * e1y;
            float qy = tz * e1x - tx * e1z;
            float qz = tx * e1y - ty * e1x;
            float v = (rd.x * qx + rd.y * qy + rd.z * qz) * inv;
            if (v < 0.0f || u + v > 1.0f) return;
            float t = (e2x * qx + e2y * qy + e2z * qz) * inv;
            if (t > 0.001f && t < bestT) bestT = t;
        };

        float bestT = 1e9f;
        bool hit = false;
        for (const auto& c : chunks_) {
            if (!c.lev || c.width < 2 || c.height < 2) continue;
            float chunkT = 0.0f;
            if (!rayAABB(ro, rd, c.bmin, c.bmax, chunkT) || chunkT >= bestT) continue;

            for (const auto& p : c.patches) {
                float patchT = 0.0f;
                if (!rayAABB(ro, rd, p.bmin, p.bmax, patchT) || patchT >= bestT) continue;

                for (int y = p.y0; y < p.y1; ++y) {
                    float z0 = c.baseZ + y * c.stepZ;
                    float z1 = c.baseZ + (y + 1) * c.stepZ;
                    for (int x = p.x0; x < p.x1; ++x) {
                        float x0 = c.baseX + x * c.stepX;
                        float x1 = c.baseX + (x + 1) * c.stepX;
                        DirectX::XMFLOAT3 v00 = { x0, c.lev->getCell(x,     y).height,     z0 };
                        DirectX::XMFLOAT3 v10 = { x1, c.lev->getCell(x + 1, y).height,     z0 };
                        DirectX::XMFLOAT3 v01 = { x0, c.lev->getCell(x,     y + 1).height, z1 };
                        DirectX::XMFLOAT3 v11 = { x1, c.lev->getCell(x + 1, y + 1).height, z1 };
                        float prevT = bestT;
                        rayTri(v00, v01, v10, bestT);
                        rayTri(v10, v01, v11, bestT);
                        if (bestT < prevT) hit = true;
                    }
                }
            }
        }
        if (hit) outT = bestT;
        return hit;
    }
    int GetActiveMsaaSamples() const { return activeMsaaSamples_; }

    bool HasGeometry() const { return !chunks_.empty(); }
    ID3D11ShaderResourceView* GetSRV() const { return srv_; }

    bool EnsureInitialized() {
        if (initialized_) return true;
        if (!g_pd3dDevice) {
            lastError = "DX11 device not available.";
            return false;
        }

        static const std::string kTerrainShaderSrc = std::string(R"(
            cbuffer TerrainCB : register(b0) {
                matrix ViewProj;
                matrix LightViewProj;
                float4 LightDir;       // xyz = light dir, w = animTime
                float4 CamPos;         // xyz = cam pos, w = receivesLights
                float4 CamForward;     // xyz = normalized camForward (View-Z fog), w = unused
                float4 FogColor;       // rgb = fog color, w = mode (0=tex, 1=vcol, 2=clay, 3=wire)
                float4 Params;         // x = gridW, y = gridH, z = uvTileScale, w = fogStartZ
                float4 DiffuseColor;   // rgb = env diffuse, w = fogEndZ
                float4 AmbientColor;   // rgb = env ambient, w = shadowTexelSize
                float4 BacklightColor; // rgb = env backlight, w = fogAlpha
                float4 WaterColor;     // rgb = env water color, w = waterAlphaFactor
                float4 SeaColor;       // rgb = env sea color, w = waterSpecFactor
                float4 SkyGradTop;     // rgb = env sky top, w = shadowsEnabled
                float4 SkyGradBottom;  // rgb = env sky bottom, w = overlayIntensity
                float4 ShadowParams;   // x = shadowFactor, y = fadedShadowFactor, z = fadeStart, w = fadeEnd
                float4 TerrainParams;  // x = bgFadeStart, y = bgFadeSpan, z = unused, w = unused
            };

            struct PaletteEntry {
                int baseSlice;
                int cliffSlice;
                float baseSelfIllum;
                float cliffSelfIllum;
                int bgBaseSlice;
                int bgCliffSlice;
                int baseBumpSlice;
                int cliffBumpSlice;
            };

            cbuffer PaletteCB : register(b1) {
                PaletteEntry Palette[256];
            };

            struct GPUPointLight {
                float4 posInvAtten; // xyz = posDX, w = invAttenDistSq
                float4 colAttenC;   // rgb = color, w = attenConst
            };

            struct LightGridCell {
                uint idx[5];
                uint count;
                uint pad0;
                uint pad1;
            };

            cbuffer LightCB : register(b2) {
                float4 LightHeader; // x = sceneLightCount, y = spotShadowMode, z = primarySpotActive, w = spotAttenSq
                float4 SpotPos;     // xyz = spotPosDX, w = invOuterR
                float4 SpotCol;     // rgb = spotCol, w = boundR^2
                float4 SpotDir;     // xyz = spotDirDX, w = invConeR
                float4 GridOrigin;  // xy = originXZ, z = gridDim, w = invCellSize
            };

            Texture2DArray TexArray : register(t0);
            Texture2D<uint4> CellThemeTex : register(t1);
            Texture2D<float2> CellBlendTex : register(t2);
            Texture2D<float4> OverlayTex : register(t3);
            StructuredBuffer<GPUPointLight> SceneLights : register(t9);
            Texture2D ShadowMapTex : register(t10);
            StructuredBuffer<LightGridCell> LightGrid : register(t11);
            SamplerState LinearSampler : register(s0);
            SamplerComparisonState ShadowSampler : register(s10);
        )") + GetFableShadowPCF19HLSL() + R"(

            struct VSIn {
                float3 pos         : POSITION;
                float3 normal      : NORMAL;
                float4 color       : COLOR0;
                float2 gridUV      : TEXCOORD0;
                float2 worldUV     : TEXCOORD1;
                float3 cliffNormal : TEXCOORD2;
            };

            struct PSIn {
                float4 svPos       : SV_POSITION;
                float3 worldPos    : TEXCOORD0;
                float3 normal      : TEXCOORD1;
                float4 color       : COLOR0;
                float2 gridUV      : TEXCOORD2;
                float2 worldUV     : TEXCOORD3;
                float3 cliffNormal : TEXCOORD4;
            };

            PSIn VSMain(VSIn i) {
                PSIn o;
                o.worldPos = i.pos;
                o.svPos = mul(float4(i.pos, 1.0f), ViewProj);
                o.normal = i.normal;
                o.color = i.color;
                o.gridUV = i.gridUV;
                o.worldUV = i.worldUV;
                o.cliffNormal = i.cliffNormal;
                return o;
            }

            float4 SampleThemeCell(
                int cx, int cy,
                float2 uvTop, float2 ddxTop, float2 ddyTop,
                float2 uvFB,  float2 ddxFB,  float2 ddyFB,
                float2 uvLR,  float2 ddxLR,  float2 ddyLR,
                float topness, float wFB, float wLR,
                float bgBlend, float bumpFade,
                out float outIllum,
                out float3 outBumpOffset)
            {
                int maxX = max(0, (int)Params.x - 1);
                int maxY = max(0, (int)Params.y - 1);
                int2 coord = int2(clamp(cx, 0, maxX), clamp(cy, 0, maxY));

                uint4 th = CellThemeTex.Load(int3(coord, 0));
                float2 bl = CellBlendTex.Load(int3(coord, 0));

                float w0 = bl.x;
                float w1 = bl.y;
                float w2 = max(0.0f, 1.0f - w0 - w1);
                float wSum = w0 + w1 + w2;
                if (wSum < 0.001f) { w0 = 1.0f; w1 = 0.0f; w2 = 0.0f; wSum = 1.0f; }
                w0 /= wSum; w1 /= wSum; w2 /= wSum;

                float3 accum = float3(0.0f, 0.0f, 0.0f);
                float illum = 0.0f;
                float3 bumpAcc = float3(0.0f, 0.0f, 0.0f);

                // 64m background UV scale = 1/8 of 8m foreground UV (0.015625 vs 0.125)
                float2 bgUvTop = uvTop * 0.125f, bgDdxTop = ddxTop * 0.125f, bgDdyTop = ddyTop * 0.125f;
                float2 bgUvFB  = uvFB  * 0.125f, bgDdxFB  = ddxFB  * 0.125f, bgDdyFB  = ddyFB  * 0.125f;
                float2 bgUvLR  = uvLR  * 0.125f, bgDdxLR  = ddxLR  * 0.125f, bgDdyLR  = ddyLR  * 0.125f;

                uint indices[3] = { th.x & 255u, th.y & 255u, th.z & 255u };
                float weights[3] = { w0, w1, w2 };

                [unroll]
                for (int k = 0; k < 3; ++k) {
                    float w = weights[k];
                    if (w > 0.01f) {
                        PaletteEntry pe = Palette[indices[k]];
                        float3 baseC = float3(0.0f, 0.0f, 0.0f);
                        if (topness > 0.001f) {
                            float3 fgB = (bgBlend < 0.999f || pe.bgBaseSlice < 0)
                                ? TexArray.SampleGrad(LinearSampler, float3(uvTop, (float)pe.baseSlice), ddxTop, ddyTop).rgb
                                : float3(0.0f, 0.0f, 0.0f);
                            if (bgBlend > 0.001f && pe.bgBaseSlice >= 0) {
                                float3 bgB = TexArray.SampleGrad(LinearSampler, float3(bgUvTop, (float)pe.bgBaseSlice), bgDdxTop, bgDdyTop).rgb;
                                baseC = lerp(fgB, bgB, bgBlend);
                            } else {
                                baseC = fgB;
                            }
                            if (bumpFade > 0.01f && pe.baseBumpSlice >= 0) {
                                float2 bm = TexArray.SampleGrad(LinearSampler, float3(uvTop, (float)pe.baseBumpSlice), ddxTop, ddyTop).rg * 2.0f - 1.0f;
                                bumpAcc += float3(bm.x, 0.0f, bm.y) * (topness * w * bumpFade * 0.45f);
                            }
                        }
                        float3 cliffC = baseC;
                        if (topness < 0.999f) {
                            float3 fgC = float3(0.0f, 0.0f, 0.0f);
                            if (bgBlend < 0.999f || pe.bgCliffSlice < 0) {
                                float3 cFB = (wFB > 0.001f) ? TexArray.SampleGrad(LinearSampler, float3(uvFB, (float)pe.cliffSlice), ddxFB, ddyFB).rgb : float3(0.0f, 0.0f, 0.0f);
                                float3 cLR = (wLR > 0.001f) ? TexArray.SampleGrad(LinearSampler, float3(uvLR, (float)pe.cliffSlice), ddxLR, ddyLR).rgb : float3(0.0f, 0.0f, 0.0f);
                                fgC = cFB * wFB + cLR * wLR;
                            }
                            if (bgBlend > 0.001f && pe.bgCliffSlice >= 0) {
                                float3 bgFB = (wFB > 0.001f) ? TexArray.SampleGrad(LinearSampler, float3(bgUvFB, (float)pe.bgCliffSlice), bgDdxFB, bgDdyFB).rgb : float3(0.0f, 0.0f, 0.0f);
                                float3 bgLR = (wLR > 0.001f) ? TexArray.SampleGrad(LinearSampler, float3(bgUvLR, (float)pe.bgCliffSlice), bgDdxLR, bgDdyLR).rgb : float3(0.0f, 0.0f, 0.0f);
                                cliffC = lerp(fgC, bgFB * wFB + bgLR * wLR, bgBlend);
                            } else {
                                cliffC = fgC;
                            }
                            if (bumpFade > 0.01f && pe.cliffBumpSlice >= 0) {
                                float2 bmFB = (wFB > 0.001f) ? (TexArray.SampleGrad(LinearSampler, float3(uvFB, (float)pe.cliffBumpSlice), ddxFB, ddyFB).rg * 2.0f - 1.0f) : float2(0.0f, 0.0f);
                                float2 bmLR = (wLR > 0.001f) ? (TexArray.SampleGrad(LinearSampler, float3(uvLR, (float)pe.cliffBumpSlice), ddxLR, ddyLR).rg * 2.0f - 1.0f) : float2(0.0f, 0.0f);
                                float3 cBump = float3(bmFB.x * wFB, -(bmFB.y * wFB + bmLR.y * wLR), bmLR.x * wLR);
                                bumpAcc += cBump * ((1.0f - topness) * w * bumpFade * 0.55f);
                            }
                        }
                        accum += lerp(cliffC, baseC, topness) * w;
                        illum += lerp(pe.cliffSelfIllum, pe.baseSelfIllum, topness) * w;
                    }
                }
                outIllum = illum;
                outBumpOffset = bumpAcc;
                return float4(accum, 1.0f);
            }
        )" + R"(

            float4 PSMain(PSIn i) : SV_TARGET {
                if (FogColor.w > 2.5f) {
                    return float4(0.95f, 0.80f, 0.35f, 1.0f);
                }

                float3 n = normalize(i.normal);
                float3 l = normalize(LightDir.xyz);

                float3 baseCol = i.color.rgb;
                float selfIllum = 0.0f;
                float3 bumpOffset = float3(0.0f, 0.0f, 0.0f);
                float dist = length(i.worldPos - CamPos.xyz);
                // Configurable foreground (8m) -> background (64m) transition distance (default vanilla 48m..64m #9)
                float bgStart = max(8.0f, TerrainParams.x);
                float bgSpan  = max(8.0f, TerrainParams.y);
                float bgBlend = saturate((dist - bgStart) / bgSpan);
                float bumpFade = saturate((bgStart - dist) / max(12.0f, bgStart * 0.5f));

                if (FogColor.w < 0.5f) {
                    // Exact Fable CEngineLandscapeMeshBuilder::GetMappingDirectionBlend triplanar weights
                    const float HALF_PI = 1.57079637f;
                    float3 cn = normalize(i.cliffNormal);
                    float topness = saturate((asin(clamp(cn.y, -1.0f, 1.0f)) / HALF_PI - 0.5f) * 4.0f);

                    float2 hDir = cn.xz;
                    float hLen = length(hDir);
                    float wFB = 1.0f;
                    float wLR = 0.0f;
                    if (hLen > 1e-5f) {
                        hDir /= hLen;
                        wFB = saturate(1.0f - 2.0f * (acos(clamp(abs(hDir.y), 0.0f, 1.0f)) / HALF_PI - 0.25f));
                        wLR = saturate(1.0f - 2.0f * (acos(clamp(abs(hDir.x), 0.0f, 1.0f)) / HALF_PI - 0.25f));
                        float wSum = wFB + wLR;
                        if (wSum > 1e-5f) {
                            wFB /= wSum;
                            wLR /= wSum;
                        } else {
                            wFB = 1.0f;
                            wLR = 0.0f;
                        }
                    }

                    // Exact PositionToTextureUVTransformU/V[5] with smooth unflipped derivatives
                    float2 uvTop = i.worldUV * Params.z;
                    float2 ddxTop = ddx(uvTop);
                    float2 ddyTop = ddy(uvTop);

                    float2 uvFB_base = float2(i.worldUV.x, -i.worldPos.y) * Params.z;
                    float2 ddxFB = ddx(uvFB_base);
                    float2 ddyFB = ddy(uvFB_base);
                    float2 uvFB = uvFB_base;
                    if (cn.z < 0.0f) { uvFB.x = -uvFB.x; ddxFB.x = -ddxFB.x; ddyFB.x = -ddyFB.x; }

                    float2 uvLR_base = float2(i.worldUV.y, -i.worldPos.y) * Params.z;
                    float2 ddxLR = ddx(uvLR_base);
                    float2 ddyLR = ddy(uvLR_base);
                    float2 uvLR = uvLR_base;
                    if (cn.x >= 0.0f) { uvLR.x = -uvLR.x; ddxLR.x = -ddxLR.x; ddyLR.x = -ddyLR.x; }

                    float2 gc = i.gridUV;
                    if (dist > 140.0f) {
                        // Fast distant terrain LOD path: single-cell theme lookup (4x fewer texture fetches)
                        int cx = (int)floor(gc.x + 0.5f);
                        int cy = (int)floor(gc.y + 0.5f);
                        baseCol = SampleThemeCell(cx, cy, uvTop, ddxTop, ddyTop, uvFB, ddxFB, ddyFB, uvLR, ddxLR, ddyLR, topness, wFB, wLR, bgBlend, 0.0f, selfIllum, bumpOffset).rgb;
                    }
                    else {
                        int x0 = (int)floor(gc.x);
                        int y0 = (int)floor(gc.y);
                        float fx = saturate(gc.x - (float)x0);
                        float fy = saturate(gc.y - (float)y0);

                        float il00, il10, il01, il11;
                        float3 bm00, bm10, bm01, bm11;
                        float3 c00 = SampleThemeCell(x0,     y0,     uvTop, ddxTop, ddyTop, uvFB, ddxFB, ddyFB, uvLR, ddxLR, ddyLR, topness, wFB, wLR, bgBlend, bumpFade, il00, bm00).rgb;
                        float3 c10 = SampleThemeCell(x0 + 1, y0,     uvTop, ddxTop, ddyTop, uvFB, ddxFB, ddyFB, uvLR, ddxLR, ddyLR, topness, wFB, wLR, bgBlend, bumpFade, il10, bm10).rgb;
                        float3 c01 = SampleThemeCell(x0,     y0 + 1, uvTop, ddxTop, ddyTop, uvFB, ddxFB, ddyFB, uvLR, ddxLR, ddyLR, topness, wFB, wLR, bgBlend, bumpFade, il01, bm01).rgb;
                        float3 c11 = SampleThemeCell(x0 + 1, y0 + 1, uvTop, ddxTop, ddyTop, uvFB, ddxFB, ddyFB, uvLR, ddxLR, ddyLR, topness, wFB, wLR, bgBlend, bumpFade, il11, bm11).rgb;

                        float3 c0 = lerp(c00, c10, fx);
                        float3 c1 = lerp(c01, c11, fx);
                        baseCol = lerp(c0, c1, fy);

                        float i0 = lerp(il00, il10, fx);
                        float i1 = lerp(il01, il11, fx);
                        selfIllum = lerp(i0, i1, fy);

                        float3 b0 = lerp(bm00, bm10, fx);
                        float3 b1 = lerp(bm01, bm11, fx);
                        bumpOffset = lerp(b0, b1, fy);
                    }
                }
                else if (FogColor.w > 1.5f) {
                    baseCol = float3(0.72f, 0.70f, 0.66f);
                }

                // Phase 3: Exact Fable 32_PSHADER_LANDSCAPE_FOREGROUND_BUMP_SHADOWED lighting split:
                // Base vertex normal drives ambient, backlight & point lights; DP3 bumped normal drives directional sun/moon diffuse!
                float3 nBump = normalize(n + bumpOffset);
                float dBase = dot(n, l);
                float backNdl = max(0.0f, -dBase);
                float ndl = max(0.0f, dot(nBump, l));
                ndl = ndl * ndl; // Fable VSHADER/PSHADER squared Lambertian

                // Exact Fable quadratic self-illumination ambient boost (engine_lighting.cpp:1597)
                float si = saturate(selfIllum);
                float3 effAmb = saturate(sqrt(AmbientColor.rgb * AmbientColor.rgb + si * si));

                float shadowFade = saturate((ShadowParams.w - dist) / max(0.001f, ShadowParams.w - ShadowParams.z));
                bool spotShadowMode = (LightHeader.y > 0.5f);
                bool dirShadowOn = (SkyGradTop.w > 0.5f) && !spotShadowMode;
                bool spotShadowOn = (SkyGradTop.w > 0.5f) && spotShadowMode;
                float3 lightTerm;
                if (dirShadowOn) {
                    float pcf = (shadowFade > 0.001f && ndl > 0.001f) ? SampleFableShadowPCF19(i.worldPos, LightViewProj, AmbientColor.w, 0.0005f) : 1.0f;
                    float sf = 1.0f - ShadowParams.x;
                    float stdFactor = 1.0f - ShadowParams.y - sf;
                    float baseDiff = shadowFade * stdFactor + ShadowParams.y;
                    float shadDiff = shadowFade * sf;
                    lightTerm = effAmb + BacklightColor.rgb * backNdl + DiffuseColor.rgb * ndl * (baseDiff + shadDiff * pcf);
                } else {
                    lightTerm = effAmb + DiffuseColor.rgb * ndl + BacklightColor.rgb * backNdl;
                }

                // Exact retail Fable max 5 point lights per 16x16m landscape patch + 1 dedicated primary spotlight
                if (CamPos.w > 0.5f) {
                    if (LightHeader.z > 0.5f) {
                        lightTerm += EvalFablePrimarySpotLight(
                            i.worldPos, n, LightHeader, SpotPos, SpotCol, SpotDir,
                            spotShadowOn, shadowFade, LightViewProj, AmbientColor.w, 0.0005f);
                    }
                    int2 gcell = (int2)floor((i.worldPos.xz - GridOrigin.xy) * GridOrigin.w);
                    int gdim = (int)GridOrigin.z;
                    if (gcell.x >= 0 && gcell.y >= 0 && gcell.x < gdim && gcell.y < gdim) {
                        LightGridCell cell = LightGrid[gcell.y * gdim + gcell.x];
                        uint lCount = min(cell.count, 5u);
                        [loop]
                        for (uint k = 0u; k < lCount; ++k) {
                            GPUPointLight L = SceneLights[cell.idx[k]];
                            lightTerm += EvalFablePointLight(i.worldPos, n, L.posInvAtten, L.colAttenC);
                        }
                    }
                }
                // Exact Fable 9_PSHADER_TEXTURE_DIFFUSE_FOG_SHADOW add_sat before *2.0 overbright
                lightTerm = saturate(lightTerm);

                float3 lit = saturate(baseCol * lightTerm * 2.0f);

                // Exact retail Fable view-space Z linear fog (engine_lighting.cpp:752)
                float viewZ = dot(i.worldPos - CamPos.xyz, CamForward.xyz);
                float fogSpan = max(1.0f, DiffuseColor.w - Params.w);
                float fogFactor = saturate((viewZ - Params.w) / fogSpan) * BacklightColor.w;
                // Vanilla editor viewing-mode overlay (SkyGradBottom.w = intensity, 0 = off)
                if (SkyGradBottom.w > 0.0f) {
                    int2 oc = int2(clamp((int)floor(i.gridUV.x), 0, (int)Params.x - 1),
                                   clamp((int)floor(i.gridUV.y), 0, (int)Params.y - 1));
                    float4 ov = OverlayTex.Load(int3(oc, 0));
                    lit = lerp(lit, ov.rgb, saturate(ov.a * SkyGradBottom.w));
                }
                float3 finalCol = lerp(lit, FogColor.rgb, fogFactor);
                return float4(finalCol, 1.0f);
            }
        )";

        auto compileShader = [&](const char* src, const char* entry, const char* target, ID3DBlob** outBlob) -> bool {
            ID3DBlob* errBlob = nullptr;
            HRESULT hr = D3DCompile(src, strlen(src), nullptr, nullptr, nullptr, entry, target, 0, 0, outBlob, &errBlob);
            if (FAILED(hr)) {
                lastError = errBlob ? std::string((char*)errBlob->GetBufferPointer(), errBlob->GetBufferSize()) : (std::string(entry) + " compile failed");
                if (errBlob) errBlob->Release();
                return false;
            }
            if (errBlob) errBlob->Release();
            return true;
        };

        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        if (!compileShader(kTerrainShaderSrc.c_str(), "VSMain", "vs_4_0", &vsBlob)) return false;
        if (!compileShader(kTerrainShaderSrc.c_str(), "PSMain", "ps_4_0", &psBlob)) { vsBlob->Release(); return false; }

        g_pd3dDevice->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs_);
        g_pd3dDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps_);

        D3D11_INPUT_ELEMENT_DESC desc[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT,       0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32_FLOAT,    0, 56, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        g_pd3dDevice->CreateInputLayout(desc, 6, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout_);
        vsBlob->Release();
        psBlob->Release();

        D3D11_BUFFER_DESC cbd = {};
        cbd.ByteWidth = sizeof(TerrainCB);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_pd3dDevice->CreateBuffer(&cbd, nullptr, &cb_);

        D3D11_BUFFER_DESC lcbd = {};
        lcbd.ByteWidth = sizeof(LightCBData);
        lcbd.Usage = D3D11_USAGE_DYNAMIC;
        lcbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        lcbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_pd3dDevice->CreateBuffer(&lcbd, nullptr, &lightCB_);

        // Dynamic StructuredBuffers for 256 scene point lights (t9) and 32x32 16x16m 5-light spatial grid (t11)
        {
            D3D11_BUFFER_DESC sbd = {};
            sbd.ByteWidth = static_cast<UINT>(sizeof(GPUPointLight) * kMaxSceneLights);
            sbd.Usage = D3D11_USAGE_DYNAMIC;
            sbd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            sbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            sbd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
            sbd.StructureByteStride = sizeof(GPUPointLight);
            if (SUCCEEDED(g_pd3dDevice->CreateBuffer(&sbd, nullptr, &sceneLightsBuf_))) {
                D3D11_SHADER_RESOURCE_VIEW_DESC srvd = {};
                srvd.Format = DXGI_FORMAT_UNKNOWN;
                srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
                srvd.Buffer.FirstElement = 0;
                srvd.Buffer.NumElements = kMaxSceneLights;
                g_pd3dDevice->CreateShaderResourceView(sceneLightsBuf_, &srvd, &sceneLightsSRV_);
            }

            D3D11_BUFFER_DESC gbd = {};
            gbd.ByteWidth = static_cast<UINT>(sizeof(LightGridCellGPU) * kLightGridDim * kLightGridDim);
            gbd.Usage = D3D11_USAGE_DYNAMIC;
            gbd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            gbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            gbd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
            gbd.StructureByteStride = sizeof(LightGridCellGPU);
            if (SUCCEEDED(g_pd3dDevice->CreateBuffer(&gbd, nullptr, &lightGridBuf_))) {
                D3D11_SHADER_RESOURCE_VIEW_DESC srvd = {};
                srvd.Format = DXGI_FORMAT_UNKNOWN;
                srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
                srvd.Buffer.FirstElement = 0;
                srvd.Buffer.NumElements = kLightGridDim * kLightGridDim;
                g_pd3dDevice->CreateShaderResourceView(lightGridBuf_, &srvd, &lightGridSRV_);
            }
        }

        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_ANISOTROPIC;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.MaxAnisotropy = 8;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        g_pd3dDevice->CreateSamplerState(&sd, &sampler_);

        D3D11_RASTERIZER_DESC rsd = {};
        rsd.FillMode = D3D11_FILL_SOLID;
        rsd.CullMode = D3D11_CULL_NONE;
        rsd.FrontCounterClockwise = FALSE;
        rsd.DepthClipEnable = TRUE;
        g_pd3dDevice->CreateRasterizerState(&rsd, &rsSolid_);

        rsd.FillMode = D3D11_FILL_WIREFRAME;
        rsd.DepthBias = -50;
        g_pd3dDevice->CreateRasterizerState(&rsd, &rsWire_);

        D3D11_DEPTH_STENCIL_DESC dsd = {};
        dsd.DepthEnable = TRUE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        dsd.DepthFunc = D3D11_COMPARISON_LESS;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &dsState_);

        initialized_ = true;
        return true;
    }

    static DirectX::XMFLOAT3 ThemeSlotColor(const std::string& name, int slotIdx) {
        std::string low = detail::ToLowerCopy(name);
        if (low.find("water") != std::string::npos || low.find("sea") != std::string::npos || low.find("river") != std::string::npos)
            return { 0.16f, 0.36f, 0.56f };
        if (low.find("grass") != std::string::npos || low.find("meadow") != std::string::npos || low.find("moss") != std::string::npos)
            return { 0.28f, 0.48f, 0.22f };
        if (low.find("forest") != std::string::npos || low.find("wood") != std::string::npos || low.find("leaf") != std::string::npos)
            return { 0.24f, 0.38f, 0.18f };
        if (low.find("snow") != std::string::npos || low.find("ice") != std::string::npos)
            return { 0.82f, 0.86f, 0.90f };
        if (low.find("sand") != std::string::npos || low.find("beach") != std::string::npos)
            return { 0.72f, 0.64f, 0.44f };
        if (low.find("road") != std::string::npos || low.find("path") != std::string::npos || low.find("cobble") != std::string::npos || low.find("pave") != std::string::npos)
            return { 0.54f, 0.50f, 0.44f };
        if (low.find("rock") != std::string::npos || low.find("cliff") != std::string::npos || low.find("stone") != std::string::npos)
            return { 0.44f, 0.43f, 0.42f };
        if (low.find("mud") != std::string::npos || low.find("dirt") != std::string::npos || low.find("earth") != std::string::npos || low.find("soil") != std::string::npos)
            return { 0.42f, 0.33f, 0.22f };
        if (low.find("dark") != std::string::npos || low.find("swamp") != std::string::npos || low.find("marsh") != std::string::npos)
            return { 0.26f, 0.30f, 0.22f };

        float h = std::fmod(slotIdx * 0.61803398875f, 1.0f);
        float r = 0, g = 0, b = 0;
        ImGui::ColorConvertHSVtoRGB(h, 0.35f, 0.55f, r, g, b);
        return { r, g, b };
    }

    static DirectX::XMFLOAT3 HeightStrataColor(float h, float minH, float maxH) {
        float range = (std::max)(1.0f, maxH - minH);
        float t = std::clamp((h - minH) / range, 0.0f, 1.0f);
        if (t < 0.25f) {
            float u = t / 0.25f;
            return { 0.14f + 0.14f * u, 0.32f + 0.22f * u, 0.48f - 0.22f * u };
        }
        else if (t < 0.55f) {
            float u = (t - 0.25f) / 0.30f;
            return { 0.28f + 0.30f * u, 0.54f - 0.04f * u, 0.26f - 0.06f * u };
        }
        else if (t < 0.82f) {
            float u = (t - 0.55f) / 0.27f;
            return { 0.58f - 0.06f * u, 0.50f - 0.02f * u, 0.20f + 0.28f * u };
        }
        else {
            float u = (t - 0.82f) / 0.18f;
            return { 0.52f + 0.36f * u, 0.48f + 0.40f * u, 0.48f + 0.42f * u };
        }
    }

    // Exact Fable CEngineMap::PeekMapNormal (4-neighbor cross normal, converted Z-up -> Y-up)
    static DirectX::XMFLOAT3 ComputeFableMapNormal(const egostb::LevData& lev, int xp, int yp) {
        auto peekH = [&](int gx, int gy) -> float {
            int cx = std::clamp(gx, 0, lev.gridWidth - 1);
            int cy = std::clamp(gy, 0, lev.gridHeight - 1);
            float raw = lev.getCell(cx, cy).height;
            return static_cast<float>(static_cast<int>(raw * 128.0f)) * 0.0078125f;
        };
        float hx = peekH(xp - 1, yp) - peekH(xp + 1, yp);
        float hy = 2.0f;
        float hLen = std::sqrt(hx * hx + hy * hy);
        if (hLen > 1e-6f) { hx /= hLen; hy /= hLen; }

        float vx = peekH(xp, yp - 1) - peekH(xp, yp + 1);
        float vy = 2.0f;
        float vLen = std::sqrt(vx * vx + vy * vy);
        if (vLen > 1e-6f) { vx /= vLen; vy /= vLen; }

        float fx = hx;
        float fy = vx;
        float fz = hy * vy;
        float nLen = std::sqrt(fx * fx + fy * fy + fz * fz);
        if (nLen > 1e-6f) {
            // Convert Fable Z-up (fx, fy, fz) -> DX11 Y-up (fx, fz, fy)
            return { fx / nLen, fz / nLen, fy / nLen };
        }
        return { 0.0f, 1.0f, 0.0f };
    }

    // Exact Fable CEngineLandscapeMeshBuilder::BuildMapDirMask weighted cliff normal (converted Z-up -> Y-up)
    static DirectX::XMFLOAT3 ComputeFableCliffNormal(const egostb::LevData& lev, int mapx, int mapy) {
        auto peekH = [&](int gx, int gy) -> float {
            int cx = std::clamp(gx, 0, lev.gridWidth - 1);
            int cy = std::clamp(gy, 0, lev.gridHeight - 1);
            float raw = lev.getCell(cx, cy).height;
            return static_cast<float>(static_cast<int>(raw * 128.0f)) * 0.0078125f;
        };
        auto cross3 = [](const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) -> DirectX::XMFLOAT3 {
            return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
        };

        const float wfunc_mult = 0.5f;
        const float wfunc_xofs = wfunc_mult / 8.0f;
        const float wfunc_yofs = 1.0f - wfunc_mult / (1.0f + wfunc_xofs);
        const float h = peekH(mapx, mapy);

        DirectX::XMFLOAT3 vec_l = { -1.0f, 0.0f, peekH(mapx - 1, mapy) - h };
        DirectX::XMFLOAT3 vec_r = {  1.0f, 0.0f, peekH(mapx + 1, mapy) - h };
        DirectX::XMFLOAT3 vec_t = {  0.0f,-1.0f, peekH(mapx, mapy - 1) - h };
        DirectX::XMFLOAT3 vec_b = {  0.0f, 1.0f, peekH(mapx, mapy + 1) - h };

        DirectX::XMFLOAT3 normals[8];
        int count = 0;
        if ((mapx & 1) == (mapy & 1)) {
            DirectX::XMFLOAT3 vec_tl = { -1.0f, -1.0f, peekH(mapx - 1, mapy - 1) - h };
            DirectX::XMFLOAT3 vec_tr = {  1.0f, -1.0f, peekH(mapx + 1, mapy - 1) - h };
            DirectX::XMFLOAT3 vec_bl = { -1.0f,  1.0f, peekH(mapx - 1, mapy + 1) - h };
            DirectX::XMFLOAT3 vec_br = {  1.0f,  1.0f, peekH(mapx + 1, mapy + 1) - h };
            normals[0] = cross3(vec_t,  vec_tr);
            normals[1] = cross3(vec_tr, vec_r);
            normals[2] = cross3(vec_r,  vec_br);
            normals[3] = cross3(vec_br, vec_b);
            normals[4] = cross3(vec_b,  vec_bl);
            normals[5] = cross3(vec_bl, vec_l);
            normals[6] = cross3(vec_l,  vec_tl);
            normals[7] = cross3(vec_tl, vec_t);
            count = 8;
        }
        else {
            normals[0] = cross3(vec_t, vec_r);
            normals[1] = cross3(vec_r, vec_b);
            normals[2] = cross3(vec_b, vec_l);
            normals[3] = cross3(vec_l, vec_t);
            count = 4;
        }

        float sx = 0.0f, sy = 0.0f, sz = 0.0f;
        for (int n = 0; n < count; ++n) {
            float l = std::sqrt(normals[n].x * normals[n].x + normals[n].y * normals[n].y + normals[n].z * normals[n].z);
            if (l > 1e-6f) {
                normals[n].x /= l; normals[n].y /= l; normals[n].z /= l;
            }
            float weight = (wfunc_mult / (std::abs(normals[n].x) + wfunc_xofs) + wfunc_yofs)
                         * (wfunc_mult / (std::abs(normals[n].y) + wfunc_xofs) + wfunc_yofs)
                         * (wfunc_mult / (std::abs(normals[n].z) + wfunc_xofs) + wfunc_yofs);
            sx += normals[n].x * weight;
            sy += normals[n].y * weight;
            sz += normals[n].z * weight;
        }
        float sl = std::sqrt(sx * sx + sy * sy + sz * sz);
        if (sl > 1e-6f) {
            // Convert Fable Z-up (sx, sy, sz) -> Y-up (sx, sz, sy)
            return { sx / sl, sz / sl, sy / sl };
        }
        return { 0.0f, 1.0f, 0.0f };
    }

    bool LoadSingleMap(const WldMapEntry& mapEntry, TerrainAssets* assets = nullptr, bool preserveCamera = false) {
        std::vector<const WldMapEntry*> list = { &mapEntry };
        return LoadMaps(list, mapEntry.shortName, assets, preserveCamera);
    }

    bool LoadMaps(const std::vector<const WldMapEntry*>& mapEntries, const std::string& label, TerrainAssets* assets = nullptr, bool preserveCamera = false) {
        if (!EnsureInitialized()) return false;

        auto toLowerPath = [](std::string s) {
            for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        };

        // Preserve unsaved in-memory terrain/theme/water/survey/nav/flora & .tng edits across session reloads
        struct PreservedChunkData {
            std::shared_ptr<egostb::LevData> lev;
            bool heightsDirty = false;
            bool themesDirty = false;
            bool surveyDirty = false;
            bool navDirty = false;
            std::vector<uint8_t> floraMask;
            int mapSizeX = 0;
            int mapSizeY = 0;
        };
        std::unordered_map<std::string, PreservedChunkData> preservedChunks;
        for (auto& c : chunks_) {
            bool anyDirty = c.heightsDirty || c.themesDirty || c.surveyDirty || c.navDirty || !c.floraMask.empty();
            if (!anyDirty || !c.lev || c.lev->cells.empty() || c.levPath.empty()) continue;
            PreservedChunkData pc;
            pc.lev = c.lev;
            pc.heightsDirty = c.heightsDirty;
            pc.themesDirty = c.themesDirty;
            pc.surveyDirty = c.surveyDirty;
            pc.navDirty = c.navDirty;
            pc.floraMask = std::move(c.floraMask);
            pc.mapSizeX = static_cast<int>(std::lround((c.width - 1) * c.stepX));
            pc.mapSizeY = static_cast<int>(std::lround((c.height - 1) * c.stepZ));
            preservedChunks[toLowerPath(c.levPath)] = std::move(pc);
        }
        auto preservedTngs = objects_.ExtractDirtyTngSnapshots();

        ClearChunks();
        lastError.clear();
        assets_ = assets;

        if (mapEntries.empty()) {
            lastError = "No maps to load.";
            return false;
        }

        // Always use true Fable world coordinates (origin 0,0) so 3D (X, Z) matches 2D (X, Y) 1:1
        const int originX = 0;
        const int originY = 0;

        struct PreparedMap {
            const WldMapEntry* entry = nullptr;
            egostb::LevData lev;
            egostb::Heightmap hm;
            egostb::PrecomputedWaterGrid waterGrid;
            float baseX = 0.0f;
            float baseZ = 0.0f;
            float stepX = 1.0f;
            float stepZ = 1.0f;
            std::vector<TerrainVertex> verts;
            bool heightsDirty = false;
            bool themesDirty = false;
            bool surveyDirty = false;
            bool navDirty = false;
            std::vector<uint8_t> floraMask;
        };

        std::vector<PreparedMap> prepared;
        std::vector<std::string> uniqueTexNames;
        std::unordered_set<std::string> seenTexNames;
        auto& tm = egostb::ThemeManager::instance();

        auto pushTexName = [&](const std::string& n) {
            if (!n.empty() && seenTexNames.insert(n).second) {
                uniqueTexNames.push_back(n);
            }
        };

        bool firstBounds = true;

        for (const auto* m : mapEntries) {
            if (!m->levExistsOnDisk || m->resolvedLevPath.empty()) continue;
            try {
                egostb::LevData lev;
                bool restoredHeightsDirty = false;
                bool restoredThemesDirty = false;
                bool restoredSurveyDirty = false;
                bool restoredNavDirty = false;
                std::vector<uint8_t> restoredFloraMask;

                auto pit = preservedChunks.find(toLowerPath(m->resolvedLevPath));
                if (pit != preservedChunks.end() &&
                    pit->second.lev &&
                    pit->second.mapSizeX == m->sizeX &&
                    pit->second.mapSizeY == m->sizeY)
                {
                    lev = *pit->second.lev;
                    restoredHeightsDirty = pit->second.heightsDirty;
                    restoredThemesDirty = pit->second.themesDirty;
                    restoredSurveyDirty = pit->second.surveyDirty;
                    restoredNavDirty = pit->second.navDirty;
                    restoredFloraMask = std::move(pit->second.floraMask);
                }
                else {
                    lev = egostb::LevReader::loadFromFile(m->resolvedLevPath);
                }
                if (lev.cells.empty() || lev.gridWidth < 2 || lev.gridHeight < 2) continue;

                PreparedMap pm;
                pm.entry = m;
                pm.lev = std::move(lev);
                pm.hm = egostb::Heightmap(pm.lev);
                pm.waterGrid = egostb::buildWaterGrid(pm.lev);
                pm.heightsDirty = restoredHeightsDirty;
                pm.themesDirty = restoredThemesDirty;
                pm.surveyDirty = restoredSurveyDirty;
                pm.navDirty = restoredNavDirty;
                pm.floraMask = std::move(restoredFloraMask);

                pm.baseX = static_cast<float>(m->mapX - originX);
                pm.baseZ = static_cast<float>(m->mapY - originY);
                pm.stepX = (pm.lev.gridWidth > 1) ? static_cast<float>(m->sizeX) / static_cast<float>(pm.lev.gridWidth - 1) : 1.0f;
                pm.stepZ = (pm.lev.gridHeight > 1) ? static_cast<float>(m->sizeY) / static_cast<float>(pm.lev.gridHeight - 1) : 1.0f;

                float minH = 1e9f, maxH = -1e9f;
                for (const auto& c : pm.lev.cells) {
                    minH = (std::min)(minH, c.height);
                    maxH = (std::max)(maxH, c.height);
                }

                std::vector<DirectX::XMFLOAT3> palColors(pm.lev.themePalette.size(), { 0.35f, 0.45f, 0.28f });
                for (size_t i = 0; i < pm.lev.themePalette.size(); ++i) {
                    const auto& slotName = pm.lev.themePalette[i].name;
                    palColors[i] = ThemeSlotColor(slotName, static_cast<int>(i));
                    if (assets_ && assets_->themesLoaded && !slotName.empty()) {
                        if (const auto* def = tm.getTheme(slotName)) {
                            pushTexName(!def->baseTexture.empty() ? def->baseTexture : def->backgroundTexture);
                            pushTexName(!def->cliffBaseTexture.empty() ? def->cliffBaseTexture : def->cliffBackgroundTexture);
                            if (!def->backgroundTexture.empty()) pushTexName(def->backgroundTexture);
                            if (!def->cliffBackgroundTexture.empty()) pushTexName(def->cliffBackgroundTexture);
                            if (!def->baseBumpMap.empty()) pushTexName(def->baseBumpMap);
                            if (!def->cliffBumpMap.empty()) pushTexName(def->cliffBumpMap);
                        }
                    }
                }

                pm.verts.resize(static_cast<size_t>(pm.lev.gridWidth) * pm.lev.gridHeight);
                for (int y = 0; y < pm.lev.gridHeight; ++y) {
                    for (int x = 0; x < pm.lev.gridWidth; ++x) {
                        const auto& cell = pm.lev.getCell(x, y);
                        float wx = pm.baseX + x * pm.stepX;
                        float wy = static_cast<float>(static_cast<int>(cell.height * 128.0f)) * 0.0078125f;
                        float wz = pm.baseZ + y * pm.stepZ;

                        if (firstBounds) {
                            boundsMinX = boundsMaxX = wx;
                            boundsMinY = boundsMaxY = wy;
                            boundsMinZ = boundsMaxZ = wz;
                            firstBounds = false;
                        }
                        else {
                            boundsMinX = (std::min)(boundsMinX, wx);
                            boundsMaxX = (std::max)(boundsMaxX, wx);
                            boundsMinY = (std::min)(boundsMinY, wy);
                            boundsMaxY = (std::max)(boundsMaxY, wy);
                            boundsMinZ = (std::min)(boundsMinZ, wz);
                            boundsMaxZ = (std::max)(boundsMaxZ, wz);
                        }

                        DirectX::XMFLOAT3 norm = ComputeFableMapNormal(pm.lev, x, y);

                        DirectX::XMFLOAT3 col = { 0.4f, 0.5f, 0.35f };
                        if (shadingMode == 2) {
                            col = HeightStrataColor(wy, minH, maxH);
                        }
                        else {
                            auto getPal = [&](uint8_t idx) -> DirectX::XMFLOAT3 {
                                if (idx < palColors.size()) return palColors[idx];
                                return { 0.35f, 0.45f, 0.28f };
                            };
                            float w0 = cell.blends[0] / 255.0f;
                            float w1 = cell.blends[1] / 255.0f;
                            float w2 = (std::max)(0.0f, 1.0f - w0 - w1);
                            float sum = w0 + w1 + w2;
                            if (sum < 1e-4f) { w0 = 1.0f; w1 = w2 = 0.0f; sum = 1.0f; }
                            w0 /= sum; w1 /= sum; w2 /= sum;

                            auto c0 = getPal(cell.themes[0]);
                            auto c1 = getPal(cell.themes[1]);
                            auto c2 = getPal(cell.themes[2]);
                            col.x = c0.x * w0 + c1.x * w1 + c2.x * w2;
                            col.y = c0.y * w0 + c1.y * w1 + c2.y * w2;
                            col.z = c0.z * w0 + c1.z * w1 + c2.z * w2;
                        }

                        DirectX::XMFLOAT3 cliffN = ComputeFableCliffNormal(pm.lev, x, y);
                        pm.verts[static_cast<size_t>(y) * pm.lev.gridWidth + x] = {
                            { wx, wy, wz },
                            norm,
                            { col.x, col.y, col.z, 1.0f },
                            { static_cast<float>(x), static_cast<float>(y) },
                            { static_cast<float>(m->mapX) + x * pm.stepX, static_cast<float>(m->mapY) + y * pm.stepZ },
                            cliffN
                        };
                    }
                }
                prepared.push_back(std::move(pm));
            }
            catch (const std::exception& ex) {
                lastError = std::string("Failed to load ") + m->shortName + ": " + ex.what();
            }
        }

        if (prepared.empty()) {
            if (lastError.empty()) lastError = "No .lev files found on disk for the selection.";
            return false;
        }

        if (prepared.size() > 1) {
            struct AccumSeam { float x = 0, y = 0, z = 0; float cx = 0, cy = 0, cz = 0; float minH = 1e9f, maxH = -1e9f, sumH = 0; int count = 0; };
            std::unordered_map<uint64_t, AccumSeam> seamNormals;
            auto makeKey = [](float wx, float wz) -> uint64_t {
                int64_t ix = static_cast<int64_t>(std::llround(wx * 4.0));
                int64_t iz = static_cast<int64_t>(std::llround(wz * 4.0));
                return (static_cast<uint64_t>(ix & 0xFFFFFFFFLL) << 32) | static_cast<uint64_t>(iz & 0xFFFFFFFFLL);
            };

            for (const auto& pm : prepared) {
                for (int y = 0; y < pm.lev.gridHeight; ++y) {
                    for (int x = 0; x < pm.lev.gridWidth; ++x) {
                        if (x == 0 || y == 0 || x == pm.lev.gridWidth - 1 || y == pm.lev.gridHeight - 1) {
                            const auto& v = pm.verts[static_cast<size_t>(y) * pm.lev.gridWidth + x];
                            auto& acc = seamNormals[makeKey(v.pos.x, v.pos.z)];
                            acc.x += v.normal.x; acc.y += v.normal.y; acc.z += v.normal.z;
                            acc.cx += v.cliffNormal.x; acc.cy += v.cliffNormal.y; acc.cz += v.cliffNormal.z;
                            acc.minH = (std::min)(acc.minH, v.pos.y);
                            acc.maxH = (std::max)(acc.maxH, v.pos.y);
                            acc.sumH += v.pos.y;
                            acc.count++;
                        }
                    }
                }
            }

            for (auto& pm : prepared) {
                for (int y = 0; y < pm.lev.gridHeight; ++y) {
                    for (int x = 0; x < pm.lev.gridWidth; ++x) {
                        if (x == 0 || y == 0 || x == pm.lev.gridWidth - 1 || y == pm.lev.gridHeight - 1) {
                            auto& v = pm.verts[static_cast<size_t>(y) * pm.lev.gridWidth + x];
                            auto it = seamNormals.find(makeKey(v.pos.x, v.pos.z));
                            if (it != seamNormals.end() && it->second.count > 1) {
                                // Bind/stitch inter-map border heights unconditionally when within 8m and sync back to lev (#11)
                                if (it->second.maxH - it->second.minH < 8.0f) {
                                    float stitchedH = it->second.sumH / static_cast<float>(it->second.count);
                                    v.pos.y = stitchedH;
                                    pm.lev.getCell(x, y).height = stitchedH;
                                }
                                float nx = it->second.x, ny = it->second.y, nz = it->second.z;
                                float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                                if (len > 1e-5f) {
                                    v.normal = { nx / len, ny / len, nz / len };
                                }
                                float cnx = it->second.cx, cny = it->second.cy, cnz = it->second.cz;
                                float clen = std::sqrt(cnx * cnx + cny * cny + cnz * cnz);
                                if (clen > 1e-5f) {
                                    v.cliffNormal = { cnx / clen, cny / clen, cnz / clen };
                                }
                            }
                        }
                    }
                }
            }
        }

        if (assets_) {
            assets_->BuildTextureArrayForNames(uniqueTexNames);
        }

        int loadedCount = 0;
        for (auto& pm : prepared) {
            LoadedTerrainChunk chunk;
            chunk.name = pm.entry->shortName;
            chunk.levPath = pm.entry->resolvedLevPath;
            chunk.lev = std::make_shared<egostb::LevData>(pm.lev);
            chunk.heightsDirty = pm.heightsDirty;
            chunk.themesDirty = pm.themesDirty;
            chunk.surveyDirty = pm.surveyDirty;
            chunk.navDirty = pm.navDirty;
            chunk.floraMask = pm.floraMask;
            chunk.isSeaMap = pm.entry ? pm.entry->isSea : false;
            chunk.mapX = pm.entry->mapX;
            chunk.mapY = pm.entry->mapY;
            chunk.width = pm.lev.gridWidth;
            chunk.height = pm.lev.gridHeight;
            chunk.baseX = pm.baseX;
            chunk.baseZ = pm.baseZ;
            chunk.stepX = pm.stepX;
            chunk.stepZ = pm.stepZ;
            chunk.gridVertCount = static_cast<uint32_t>(pm.verts.size());

            // Build 16x16m terrain patches (matching Fable's CEngineLandscapePatch) + 3 LOD index buffers (step 1, 2, 4)
            constexpr int kPatchSize = 16;
            const int quadsX = pm.lev.gridWidth - 1;
            const int quadsY = pm.lev.gridHeight - 1;
            std::vector<uint32_t> indsLOD[3];
            indsLOD[0].reserve(static_cast<size_t>(quadsX) * quadsY * 6);
            indsLOD[1].reserve(static_cast<size_t>(quadsX) * quadsY * 6 / 4 + 64);
            indsLOD[2].reserve(static_cast<size_t>(quadsX) * quadsY * 6 / 16 + 64);

            chunk.bmin = {  1e9f,  1e9f,  1e9f };
            chunk.bmax = { -1e9f, -1e9f, -1e9f };

            const int lodSteps[3] = { 1, 2, 4 };
            for (int py = 0; py < quadsY; py += kPatchSize) {
                int yEnd = (std::min)(py + kPatchSize, quadsY);
                for (int px = 0; px < quadsX; px += kPatchSize) {
                    int xEnd = (std::min)(px + kPatchSize, quadsX);
                    TerrainPatch tp;
                    tp.x0 = px; tp.y0 = py; tp.x1 = xEnd; tp.y1 = yEnd;
                    tp.bmin = {  1e9f,  1e9f,  1e9f };
                    tp.bmax = { -1e9f, -1e9f, -1e9f };
                    for (int y = py; y <= yEnd; ++y) {
                        for (int x = px; x <= xEnd; ++x) {
                            const auto& v = pm.verts[static_cast<size_t>(y) * pm.lev.gridWidth + x];
                            tp.bmin.x = (std::min)(tp.bmin.x, v.pos.x);
                            tp.bmin.y = (std::min)(tp.bmin.y, v.pos.y);
                            tp.bmin.z = (std::min)(tp.bmin.z, v.pos.z);
                            tp.bmax.x = (std::max)(tp.bmax.x, v.pos.x);
                            tp.bmax.y = (std::max)(tp.bmax.y, v.pos.y);
                            tp.bmax.z = (std::max)(tp.bmax.z, v.pos.z);
                        }
                    }
                    chunk.bmin.x = (std::min)(chunk.bmin.x, tp.bmin.x);
                    chunk.bmin.y = (std::min)(chunk.bmin.y, tp.bmin.y);
                    chunk.bmin.z = (std::min)(chunk.bmin.z, tp.bmin.z);
                    chunk.bmax.x = (std::max)(chunk.bmax.x, tp.bmax.x);
                    chunk.bmax.y = (std::max)(chunk.bmax.y, tp.bmax.y);
                    chunk.bmax.z = (std::max)(chunk.bmax.z, tp.bmax.z);

                    for (int l = 0; l < 3; ++l) {
                        int st = lodSteps[l];
                        tp.startIdx[l] = static_cast<uint32_t>(indsLOD[l].size());
                        for (int y = py; y < yEnd; y += st) {
                            int yNext = (std::min)(y + st, yEnd);
                            for (int x = px; x < xEnd; x += st) {
                                int xNext = (std::min)(x + st, xEnd);
                                uint32_t i00 = static_cast<uint32_t>(y * pm.lev.gridWidth + x);
                                uint32_t i10 = static_cast<uint32_t>(y * pm.lev.gridWidth + xNext);
                                uint32_t i01 = static_cast<uint32_t>(yNext * pm.lev.gridWidth + x);
                                uint32_t i11 = static_cast<uint32_t>(yNext * pm.lev.gridWidth + xNext);
                                indsLOD[l].push_back(i00); indsLOD[l].push_back(i01); indsLOD[l].push_back(i10);
                                indsLOD[l].push_back(i10); indsLOD[l].push_back(i01); indsLOD[l].push_back(i11);
                            }
                        }
                        tp.countIdx[l] = static_cast<uint32_t>(indsLOD[l].size()) - tp.startIdx[l];
                    }
                    chunk.patches.push_back(tp);
                }
            }
            // Append 4-edge downward skirt vertices & skirt quads to eliminate any LOD / seam cracks
            auto appendSkirtEdge = [&](const std::vector<uint32_t>& edgeGridVerts) {
                uint32_t skirtBase = static_cast<uint32_t>(pm.verts.size());
                for (uint32_t gv : edgeGridVerts) {
                    TerrainVertex sv = pm.verts[gv];
                    sv.pos.y -= 3.5f;
                    pm.verts.push_back(sv);
                    chunk.skirtSrcIdx.push_back(gv);
                }
                for (int l = 0; l < 3; ++l) {
                    int st = lodSteps[l];
                    size_t n = edgeGridVerts.size();
                    for (size_t i = 0; i + 1 < n; i += static_cast<size_t>(st)) {
                        size_t j = (std::min)(i + static_cast<size_t>(st), n - 1);
                        uint32_t t0 = edgeGridVerts[i];
                        uint32_t t1 = edgeGridVerts[j];
                        uint32_t b0 = skirtBase + static_cast<uint32_t>(i);
                        uint32_t b1 = skirtBase + static_cast<uint32_t>(j);
                        indsLOD[l].push_back(t0); indsLOD[l].push_back(b0); indsLOD[l].push_back(t1);
                        indsLOD[l].push_back(t1); indsLOD[l].push_back(b0); indsLOD[l].push_back(b1);
                    }
                }
            };
            for (int l = 0; l < 3; ++l) chunk.skirtIndexStart[l] = static_cast<uint32_t>(indsLOD[l].size());
            {
                std::vector<uint32_t> edge;
                edge.reserve((std::max)(pm.lev.gridWidth, pm.lev.gridHeight));
                // South (y=0)
                edge.clear(); for (int x = 0; x < pm.lev.gridWidth; ++x) edge.push_back(static_cast<uint32_t>(x)); appendSkirtEdge(edge);
                // North (y=gridHeight-1)
                edge.clear(); for (int x = 0; x < pm.lev.gridWidth; ++x) edge.push_back(static_cast<uint32_t>((pm.lev.gridHeight - 1) * pm.lev.gridWidth + x)); appendSkirtEdge(edge);
                // West (x=0)
                edge.clear(); for (int y = 0; y < pm.lev.gridHeight; ++y) edge.push_back(static_cast<uint32_t>(y * pm.lev.gridWidth)); appendSkirtEdge(edge);
                // East (x=gridWidth-1)
                edge.clear(); for (int y = 0; y < pm.lev.gridHeight; ++y) edge.push_back(static_cast<uint32_t>(y * pm.lev.gridWidth + (pm.lev.gridWidth - 1))); appendSkirtEdge(edge);
            }
            for (int l = 0; l < 3; ++l) chunk.skirtIndexCount[l] = static_cast<uint32_t>(indsLOD[l].size()) - chunk.skirtIndexStart[l];

            chunk.vertexCount = static_cast<uint32_t>(pm.verts.size());
            chunk.indexCount = static_cast<uint32_t>(indsLOD[0].size());
            chunk.verts = pm.verts;

            D3D11_BUFFER_DESC vbd = {};
            vbd.ByteWidth = static_cast<UINT>(pm.verts.size() * sizeof(TerrainVertex));
            vbd.Usage = D3D11_USAGE_DYNAMIC;
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            D3D11_SUBRESOURCE_DATA vinit = { pm.verts.data(), 0, 0 };
            if (FAILED(g_pd3dDevice->CreateBuffer(&vbd, &vinit, &chunk.vb))) continue;

            bool ibOk = true;
            for (int l = 0; l < 3; ++l) {
                D3D11_BUFFER_DESC ibd = {};
                ibd.ByteWidth = static_cast<UINT>(indsLOD[l].size() * sizeof(uint32_t));
                ibd.Usage = D3D11_USAGE_IMMUTABLE;
                ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
                D3D11_SUBRESOURCE_DATA iinit = { indsLOD[l].data(), 0, 0 };
                if (FAILED(g_pd3dDevice->CreateBuffer(&ibd, &iinit, &chunk.ibLOD[l]))) {
                    ibOk = false;
                    break;
                }
            }
            if (!ibOk) {
                chunk.Release();
                continue;
            }

            size_t cellCount = static_cast<size_t>(pm.lev.gridWidth) * pm.lev.gridHeight;
            std::vector<uint8_t> themeRGBA(cellCount * 4);
            std::vector<uint8_t> blendRG(cellCount * 2);
            for (size_t i = 0; i < cellCount; ++i) {
                const auto& c = pm.lev.cells[i];
                themeRGBA[i * 4 + 0] = c.themes[0];
                themeRGBA[i * 4 + 1] = c.themes[1];
                themeRGBA[i * 4 + 2] = c.themes[2];
                themeRGBA[i * 4 + 3] = c.flags;
                blendRG[i * 2 + 0] = c.blends[0];
                blendRG[i * 2 + 1] = c.blends[1];
            }

            D3D11_TEXTURE2D_DESC ctd = {};
            ctd.Width = pm.lev.gridWidth;
            ctd.Height = pm.lev.gridHeight;
            ctd.MipLevels = 1;
            ctd.ArraySize = 1;
            ctd.Format = DXGI_FORMAT_R8G8B8A8_UINT;
            ctd.SampleDesc.Count = 1;
            ctd.Usage = D3D11_USAGE_DEFAULT;
            ctd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA ctInit = { themeRGBA.data(), static_cast<UINT>(pm.lev.gridWidth * 4), 0 };
            if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&ctd, &ctInit, &chunk.cellThemeTex))) {
                g_pd3dDevice->CreateShaderResourceView(chunk.cellThemeTex, nullptr, &chunk.cellThemeSRV);
            }

            ctd.Format = DXGI_FORMAT_R8G8_UNORM;
            D3D11_SUBRESOURCE_DATA cbInit = { blendRG.data(), static_cast<UINT>(pm.lev.gridWidth * 2), 0 };
            if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&ctd, &cbInit, &chunk.cellBlendTex))) {
                g_pd3dDevice->CreateShaderResourceView(chunk.cellBlendTex, nullptr, &chunk.cellBlendSRV);
            }

            PaletteCBData palData = {};
            for (size_t i = 0; i < (std::min)(pm.lev.themePalette.size(), size_t(256)); ++i) {
                palData.entries[i].bgBaseSlice = -1;
                palData.entries[i].bgCliffSlice = -1;
                palData.entries[i].baseBumpSlice = -1;
                palData.entries[i].cliffBumpSlice = -1;
                const auto& slotName = pm.lev.themePalette[i].name;
                if (assets_ && assets_->themesLoaded && !slotName.empty()) {
                    if (const auto* def = tm.getTheme(slotName)) {
                        const std::string& bTex = !def->baseTexture.empty() ? def->baseTexture : def->backgroundTexture;
                        const std::string& cTex = !def->cliffBaseTexture.empty() ? def->cliffBaseTexture : def->cliffBackgroundTexture;
                        palData.entries[i].baseSlice = assets_->GetTextureSlice(bTex);
                        palData.entries[i].cliffSlice = cTex.empty() ? palData.entries[i].baseSlice : assets_->GetTextureSlice(cTex);
                        palData.entries[i].baseSelfIllum = def->baseSelfIllumination;
                        palData.entries[i].cliffSelfIllum = def->cliffSelfIllumination;
                        if (!def->backgroundTexture.empty()) palData.entries[i].bgBaseSlice = assets_->GetTextureSlice(def->backgroundTexture);
                        if (!def->cliffBackgroundTexture.empty()) palData.entries[i].bgCliffSlice = assets_->GetTextureSlice(def->cliffBackgroundTexture);
                        if (!def->baseBumpMap.empty()) palData.entries[i].baseBumpSlice = assets_->GetTextureSlice(def->baseBumpMap);
                        if (!def->cliffBumpMap.empty()) palData.entries[i].cliffBumpSlice = assets_->GetTextureSlice(def->cliffBumpMap);
                    }
                }
            }
            D3D11_BUFFER_DESC pbd = {};
            pbd.ByteWidth = sizeof(PaletteCBData);
            pbd.Usage = D3D11_USAGE_DEFAULT;
            pbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            D3D11_SUBRESOURCE_DATA pInit = { &palData, 0, 0 };
            g_pd3dDevice->CreateBuffer(&pbd, &pInit, &chunk.paletteCB);

            totalTriangles += chunk.indexCount / 3;
            chunks_.push_back(chunk);
            loadedCount++;
        }

        if (loadedCount == 0) {
            if (lastError.empty()) lastError = "No .lev files found on disk for the selection.";
            return false;
        }

        if (overlayMode != EOverlayMode::None) RebuildOverlays();

        // Build vanilla-faithful foreground water/sea/ice
        {
            std::vector<WaterMapInput> waterInputs;
            waterInputs.reserve(prepared.size());
            for (const auto& pm : prepared) {
                WaterMapInput wi;
                wi.lev = &pm.lev;
                wi.waterGrid = &pm.waterGrid;
                wi.baseX = pm.baseX;
                wi.baseZ = pm.baseZ;
                wi.stepX = pm.stepX;
                wi.stepZ = pm.stepZ;
                wi.isSeaMap = pm.entry ? pm.entry->isSea : false;
                waterInputs.push_back(wi);
            }
            water_.BuildFromMaps(waterInputs);
            totalWaterTriangles = water_.GetForegroundTriangleCount();
            if (!water_.lastError.empty()) {
                lastError = water_.lastError;
            }
        }

        // Populate GPU-instanced flora across all loaded maps
        if (assets_) {
            std::vector<FloraMapInput> floraInputs;
            floraInputs.reserve(prepared.size());
            for (const auto& pm : prepared) {
                FloraMapInput fi;
                fi.lev = &pm.lev;
                fi.worldX = pm.entry->mapX;
                fi.worldY = pm.entry->mapY;
                fi.baseX = pm.baseX;
                fi.baseZ = pm.baseZ;
                fi.stepX = pm.stepX;
                fi.stepZ = pm.stepZ;
                fi.floraDensityMask = pm.floraMask.empty() ? nullptr : &pm.floraMask;
                floraInputs.push_back(fi);
            }
            flora_.BuildForMaps(floraInputs, assets_);

            // Populate .tng objects/buildings across all loaded maps
            std::vector<ObjectMapInput> objInputs;
            objInputs.reserve(prepared.size());
            for (const auto& pm : prepared) {
                if (!pm.entry || !pm.entry->tngExistsOnDisk || pm.entry->resolvedTngPath.empty()) continue;
                ObjectMapInput oi;
                oi.tngPath = pm.entry->resolvedTngPath;
                oi.mapUID = static_cast<uint32_t>(pm.entry->mapUID);
                oi.baseX = pm.baseX;
                oi.baseZ = pm.baseZ;
                oi.stepX = pm.stepX;
                oi.stepZ = pm.stepZ;
                objInputs.push_back(std::move(oi));
            }
            objects_.BuildForMaps(objInputs, assets_, &assets_->objectDefs, &preservedTngs);
            if (!objects_.lastError.empty() && lastError.empty()) {
                lastError = objects_.lastError;
            }

            // Load effects.big and instantiate particle emitters (.tng markers, CREATEPARTICLE dummies, .def attachers & chimneys)
            particles_.LoadEffectsBank(assets_->GetGameRoot());
            particles_.BuildForSpawns(objects_.GetParticleSpawns(), assets_);
            syncedParticleSpawnsVersion_ = objects_.GetParticleSpawnsVersion();
            if (!particles_.lastError.empty() && lastError.empty()) {
                lastError = particles_.lastError;
            }
        }

        loadedLabel = label;
        if (!preserveCamera) {
            FrameBounds();
        }
        return true;
    }

    // Builds a compact 32x32 synthetic preview map (mostly flat + a small hill/cliff) for Flora Builder Mode (#10)
    bool LoadSyntheticPreviewMap(const std::string& themeName, float hillHeight, TerrainAssets* assets, bool resetCamera = false) {
        if (!EnsureInitialized() || !g_pd3dDevice || !assets) return false;
        assets_ = assets;
        ClearChunks();
        showStbBackdrop = false;

        constexpr int kSize = 32;
        constexpr int kGrid = kSize + 1;
        auto lev = std::make_shared<egostb::LevData>();
        lev->width = kSize;
        lev->height = kSize;
        lev->gridWidth = kGrid;
        lev->gridHeight = kGrid;
        lev->themePalette.resize(256);
        lev->themePalette[0].name = "";
        lev->themePalette[0].used = 0;
        lev->themePalette[1].name = themeName;
        lev->themePalette[1].used = 1;
        lev->cells.resize(static_cast<size_t>(kGrid) * kGrid);

        for (int y = 0; y < kGrid; ++y) {
            for (int x = 0; x < kGrid; ++x) {
                float dx = static_cast<float>(x) - 22.0f;
                float dy = static_cast<float>(y) - 21.0f;
                float d = std::sqrt(dx * dx + dy * dy);
                float h = 4.0f;
                if (hillHeight > 0.05f && d < 9.5f) {
                    float t = std::clamp(1.0f - d / 9.5f, 0.0f, 1.0f);
                    // Smooth hill with a steeper flank on the +X side to showcase cliff textures & slope fade
                    float smoothT = t * t * (3.0f - 2.0f * t);
                    float steepBoost = (dx > 0.0f) ? (1.0f + 0.25f * std::clamp(dx / 6.0f, 0.0f, 1.0f)) : 1.0f;
                    h += hillHeight * smoothT * steepBoost;
                }
                auto& cell = lev->cells[static_cast<size_t>(y) * kGrid + x];
                cell.height = h;
                // Clean 100% theme fill with zero invalid-texture stripe (#10)
                cell.themes[0] = 1; cell.themes[1] = 0; cell.themes[2] = 0;
                cell.blends[0] = 255; cell.blends[1] = 0;
            }
        }

        // Ensure all textures referenced by this theme are loaded into the shared texture array
        if (const auto* def = egostb::ThemeManager::instance().getTheme(themeName)) {
            std::vector<std::string> texNames;
            auto push = [&](const std::string& n) { if (!n.empty()) texNames.push_back(n); };
            push(def->baseTexture);
            push(def->backgroundTexture);
            push(def->baseBumpMap);
            push(def->cliffBaseTexture);
            push(def->cliffBackgroundTexture);
            push(def->cliffBumpMap);
            if (!texNames.empty()) {
                if (assets_->GetTextureArraySRV() == nullptr) {
                    assets_->BuildTextureArrayForNames(texNames);
                }
                else {
                    assets_->EnsureTextureNamesInArray(texNames);
                }
            }
        }

        LoadedTerrainChunk chunk;
        chunk.name = "FloraPreview";
        chunk.lev = lev;
        chunk.mapX = 0;
        chunk.mapY = 0;
        chunk.width = kGrid;
        chunk.height = kGrid;
        chunk.baseX = -16.0f;
        chunk.baseZ = -16.0f;
        chunk.stepX = 1.0f;
        chunk.stepZ = 1.0f;
        chunk.gridVertCount = static_cast<uint32_t>(kGrid * kGrid);
        chunk.verts.resize(chunk.gridVertCount);
        chunk.bmin = {  1e9f,  1e9f,  1e9f };
        chunk.bmax = { -1e9f, -1e9f, -1e9f };

        for (int y = 0; y < kGrid; ++y) {
            for (int x = 0; x < kGrid; ++x) {
                float wx = chunk.baseX + x * chunk.stepX;
                float wz = chunk.baseZ + y * chunk.stepZ;
                float wy = lev->getCell(x, y).height;
                auto& v = chunk.verts[static_cast<size_t>(y) * kGrid + x];
                v.pos = { wx, wy, wz };
                v.normal = ComputeFableMapNormal(*lev, x, y);
                v.cliffNormal = ComputeFableCliffNormal(*lev, x, y);
                v.color = { 0.45f, 0.55f, 0.35f, 1.0f };
                v.gridUV = { static_cast<float>(x), static_cast<float>(y) };
                v.worldUV = { static_cast<float>(x), static_cast<float>(y) };
                chunk.bmin.x = (std::min)(chunk.bmin.x, wx); chunk.bmin.y = (std::min)(chunk.bmin.y, wy); chunk.bmin.z = (std::min)(chunk.bmin.z, wz);
                chunk.bmax.x = (std::max)(chunk.bmax.x, wx); chunk.bmax.y = (std::max)(chunk.bmax.y, wy); chunk.bmax.z = (std::max)(chunk.bmax.z, wz);
            }
        }

        std::vector<uint32_t> inds;
        inds.reserve(kSize * kSize * 6);
        for (int y = 0; y < kSize; ++y) {
            for (int x = 0; x < kSize; ++x) {
                uint32_t i00 = static_cast<uint32_t>(y * kGrid + x);
                uint32_t i10 = i00 + 1;
                uint32_t i01 = i00 + kGrid;
                uint32_t i11 = i01 + 1;
                inds.push_back(i00); inds.push_back(i01); inds.push_back(i10);
                inds.push_back(i10); inds.push_back(i01); inds.push_back(i11);
            }
        }
        TerrainPatch tp;
        tp.x0 = 0; tp.y0 = 0; tp.x1 = kSize; tp.y1 = kSize;
        tp.bmin = chunk.bmin; tp.bmax = chunk.bmax;
        for (int l = 0; l < 3; ++l) {
            tp.startIdx[l] = 0;
            tp.countIdx[l] = static_cast<uint32_t>(inds.size());
        }
        chunk.patches.push_back(tp);
        chunk.indexCount = static_cast<uint32_t>(inds.size());

        D3D11_BUFFER_DESC vbd = {};
        vbd.ByteWidth = static_cast<UINT>(chunk.verts.size() * sizeof(TerrainVertex));
        vbd.Usage = D3D11_USAGE_DYNAMIC;
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        D3D11_SUBRESOURCE_DATA vinit = { chunk.verts.data(), 0, 0 };
        g_pd3dDevice->CreateBuffer(&vbd, &vinit, &chunk.vb);

        for (int l = 0; l < 3; ++l) {
            D3D11_BUFFER_DESC ibd = {};
            ibd.ByteWidth = static_cast<UINT>(inds.size() * sizeof(uint32_t));
            ibd.Usage = D3D11_USAGE_IMMUTABLE;
            ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA iinit = { inds.data(), 0, 0 };
            g_pd3dDevice->CreateBuffer(&ibd, &iinit, &chunk.ibLOD[l]);
        }

        std::vector<uint8_t> themeRGBA(static_cast<size_t>(kGrid) * kGrid * 4, 0);
        std::vector<uint8_t> blendRG(static_cast<size_t>(kGrid) * kGrid * 2, 0);
        for (size_t i = 0; i < static_cast<size_t>(kGrid) * kGrid; ++i) {
            themeRGBA[i * 4 + 0] = lev->cells[i].themes[0];
            themeRGBA[i * 4 + 1] = lev->cells[i].themes[1];
            themeRGBA[i * 4 + 2] = lev->cells[i].themes[2];
            blendRG[i * 2 + 0] = lev->cells[i].blends[0];
            blendRG[i * 2 + 1] = lev->cells[i].blends[1];
        }
        D3D11_TEXTURE2D_DESC ctd = {};
        ctd.Width = static_cast<UINT>(kGrid);
        ctd.Height = static_cast<UINT>(kGrid);
        ctd.MipLevels = 1;
        ctd.ArraySize = 1;
        ctd.SampleDesc.Count = 1;
        ctd.Usage = D3D11_USAGE_DEFAULT;
        ctd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        ctd.Format = DXGI_FORMAT_R8G8B8A8_UINT;
        D3D11_SUBRESOURCE_DATA ctInit = { themeRGBA.data(), static_cast<UINT>(kGrid * 4), 0 };
        if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&ctd, &ctInit, &chunk.cellThemeTex))) {
            g_pd3dDevice->CreateShaderResourceView(chunk.cellThemeTex, nullptr, &chunk.cellThemeSRV);
        }
        ctd.Format = DXGI_FORMAT_R8G8_UNORM;
        D3D11_SUBRESOURCE_DATA cbInit = { blendRG.data(), static_cast<UINT>(kGrid * 2), 0 };
        if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&ctd, &cbInit, &chunk.cellBlendTex))) {
            g_pd3dDevice->CreateShaderResourceView(chunk.cellBlendTex, nullptr, &chunk.cellBlendSRV);
        }

        PaletteCBData palData = {};
        D3D11_BUFFER_DESC pbd = {};
        pbd.ByteWidth = sizeof(PaletteCBData);
        pbd.Usage = D3D11_USAGE_DEFAULT;
        pbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA pInit = { &palData, 0, 0 };
        g_pd3dDevice->CreateBuffer(&pbd, &pInit, &chunk.paletteCB);

        chunks_.push_back(chunk);
        RebuildChunkPaletteCB(0);
        RebuildWater();
        RebuildFlora();

        boundsMinX = chunk.bmin.x; boundsMinY = chunk.bmin.y; boundsMinZ = chunk.bmin.z;
        boundsMaxX = chunk.bmax.x; boundsMaxY = chunk.bmax.y; boundsMaxZ = chunk.bmax.z;
        totalTriangles = chunk.indexCount / 3;
        loadedLabel = "Flora Preview: " + themeName;

        if (resetCamera) {
            camPos = { -12.0f, 12.5f, -15.0f };
            camYaw = 0.68f;
            camPitch = -0.34f;
        }
        return true;
    }

    void FrameBox(float minX, float minY, float minZ, float maxX, float maxY, float maxZ) {
        float cx = (minX + maxX) * 0.5f;
        float cy = (minY + maxY) * 0.5f;
        float cz = (minZ + maxZ) * 0.5f;
        float span = (std::max)(maxX - minX, maxZ - minZ);
        if (span < 32.0f) span = 128.0f;
        if (span > 1600.0f) span = 1600.0f;

        camPos = { cx, cy + span * 0.55f, cz - span * 0.72f };
        camYaw = 0.0f;
        camPitch = -0.58f;
    }

    bool OpenStbForWld(const std::string& wldPath, const WldWorld& wld) {
        EnsureInitialized();
        return stbWorld_.OpenForWld(wldPath, wld);
    }
    bool BuildPickRay(float localX, float localY, float vpW, float vpH,
                      DirectX::XMFLOAT3& outOrig, DirectX::XMFLOAT3& outDir) const {
        if (vpW < 1.0f || vpH < 1.0f) return false;
        float ndcX = (2.0f * localX / vpW) - 1.0f;
        float ndcY = 1.0f - (2.0f * localY / vpH);
        DirectX::XMMATRIX view = DirectX::XMLoadFloat4x4(&lastView_);
        DirectX::XMMATRIX proj = DirectX::XMLoadFloat4x4(&lastProj_);
        DirectX::XMMATRIX invVP = DirectX::XMMatrixInverse(nullptr, DirectX::XMMatrixMultiply(view, proj));
        DirectX::XMVECTOR pNear = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), invVP);
        DirectX::XMVECTOR pFar  = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), invVP);
        DirectX::XMVECTOR dir = DirectX::XMVector3Normalize(DirectX::XMVectorSubtract(pFar, pNear));
        DirectX::XMStoreFloat3(&outOrig, pNear);
        DirectX::XMStoreFloat3(&outDir, dir);
        return true;
    }
    bool ProjectWorldToScreen(const DirectX::XMFLOAT3& wp, float canvasX, float canvasY, float vpW, float vpH,
                              float& outSX, float& outSY) const {
        if (vpW < 1.0f || vpH < 1.0f) return false;
        DirectX::XMMATRIX view = DirectX::XMLoadFloat4x4(&lastView_);
        DirectX::XMMATRIX proj = DirectX::XMLoadFloat4x4(&lastProj_);
        DirectX::XMMATRIX vp = DirectX::XMMatrixMultiply(view, proj);
        DirectX::XMVECTOR clip = DirectX::XMVector4Transform(DirectX::XMVectorSet(wp.x, wp.y, wp.z, 1.0f), vp);
        float w = DirectX::XMVectorGetW(clip);
        if (w <= 0.05f) return false;
        float ndcX = DirectX::XMVectorGetX(clip) / w;
        float ndcY = DirectX::XMVectorGetY(clip) / w;
        outSX = canvasX + (ndcX * 0.5f + 0.5f) * vpW;
        outSY = canvasY + (0.5f - ndcY * 0.5f) * vpH;
        return true;
    }
    void CloseStb() { stbWorld_.Close(); }
    bool HasStbWorld() const { return stbWorld_.IsOpen(); }
    StbWorldRenderer& GetStbWorld() { return stbWorld_; }
    const StbWorldRenderer& GetStbWorld() const { return stbWorld_; }
    bool IsMapDirty(int mapX, int mapY) const {
        for (const auto& c : chunks_) {
            if (c.mapX == mapX && c.mapY == mapY && (c.heightsDirty || c.themesDirty || c.surveyDirty || c.navDirty || !c.floraMask.empty())) return true;
        }
        if (objects_.IsMapDirty(static_cast<float>(mapX), static_cast<float>(mapY))) return true;
        return false;
    }

    void FrameBounds() {
        if (chunks_.empty() && stbWorld_.IsOpen()) {
            DirectX::XMFLOAT3 bmin, bmax;
            if (stbWorld_.GetWorldBounds(bmin, bmax)) {
                FrameBox(bmin.x, bmin.y, bmin.z, bmax.x, bmax.y, bmax.z);
                return;
            }
        }
        FrameBox(boundsMinX, boundsMinY, boundsMinZ, boundsMaxX, boundsMaxY, boundsMaxZ);
    }

    void UpdateCameraFromInput(bool isHovered, float dt, float canvasX = 0.0f, float canvasY = 0.0f, float canvasW = 0.0f, float canvasH = 0.0f) {
        ImGuiIO& io = ImGui::GetIO();

        if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
            orbitActive_ = false;
            mmbPanActive_ = false;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            shiftPanActive_ = false;
            altZoomActive_ = false;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            altOrbitActive_ = false;
        }

        const bool anyDragActive = orbitActive_ || altOrbitActive_ || shiftPanActive_ || mmbPanActive_ || altZoomActive_;
        if (!isHovered && !anyDragActive) return;

        const float ySign = invertMouseY ? -1.0f : 1.0f;
        const float sens = std::clamp(mouseSensitivity, 0.25f, 3.0f);

        auto pickWorldPoint = [&](float mx, float my, DirectX::XMFLOAT3& outPt) -> bool {
            if (canvasW < 4.0f || canvasH < 4.0f) return false;
            DirectX::XMFLOAT3 ro, rd;
            if (!BuildPickRay(mx - canvasX, my - canvasY, canvasW, canvasH, ro, rd)) return false;
            float bestT = 1e30f;
            bool hit = false;
            float liveT = 0.0f;
            if (RayIntersectTerrain(ro, rd, liveT) && liveT > 0.01f && liveT < bestT) {
                bestT = liveT;
                hit = true;
            }
            float stbT = 0.0f;
            DirectX::XMFLOAT3 stbHit = {};
            if (stbWorld_.IsOpen() && stbWorld_.RayPickStbMap(ro, rd, stbT, stbHit) >= 0 && stbT > 0.01f && stbT < bestT) {
                bestT = stbT;
                hit = true;
            }
            if (hit) {
                outPt = { ro.x + rd.x * bestT, ro.y + rd.y * bestT, ro.z + rd.z * bestT };
                return true;
            }
            // Fallback horizontal ground plane
            float planeY = (camPos.y > 40.0f) ? 20.0f : 0.0f;
            if (std::fabs(rd.y) > 1e-4f) {
                float t = (planeY - ro.y) / rd.y;
                if (t > 0.5f && t < 3000.0f) {
                    outPt = { ro.x + rd.x * t, planeY, ro.z + rd.z * t };
                    return true;
                }
            }
            return false;
        };

        auto beginOrbitAtCursor = [&]() {
            DirectX::XMFLOAT3 anchor = {};
            if (pickWorldPoint(io.MousePos.x, io.MousePos.y, anchor)) {
                orbitAnchor_ = anchor;
            }
            else {
                DirectX::XMFLOAT3 fwd0 = {
                    std::sin(camYaw) * std::cos(camPitch),
                    std::sin(camPitch),
                    std::cos(camYaw) * std::cos(camPitch)
                };
                orbitAnchor_ = { camPos.x + fwd0.x * 60.0f, camPos.y + fwd0.y * 60.0f, camPos.z + fwd0.z * 60.0f };
            }
        };

        auto applyOrbitDelta = [&](float dx, float dy) {
            if (std::fabs(dx) <= 0.0001f && std::fabs(dy) <= 0.0001f) return;
            float offX = camPos.x - orbitAnchor_.x;
            float offY = camPos.y - orbitAnchor_.y;
            float offZ = camPos.z - orbitAnchor_.z;
            float dist = std::sqrt(offX * offX + offY * offY + offZ * offZ);
            if (dist < 1.0f) dist = 1.0f;

            float dYaw = dx * 0.0055f * sens;
            float dPitch = -dy * 0.0055f * sens * ySign;
            float newPitch = std::clamp(camPitch + dPitch, -1.50f, 1.50f);
            float appliedDPitch = newPitch - camPitch;
            camYaw += dYaw;
            camPitch = newPitch;

            DirectX::XMVECTOR offset = DirectX::XMVectorSet(offX, offY, offZ, 0.0f);
            DirectX::XMMATRIX rotY = DirectX::XMMatrixRotationY(dYaw);
            offset = DirectX::XMVector3TransformNormal(offset, rotY);

            DirectX::XMVECTOR fwdCur = DirectX::XMVectorSet(
                std::sin(camYaw) * std::cos(camPitch),
                std::sin(camPitch),
                std::cos(camYaw) * std::cos(camPitch), 0.0f);
            DirectX::XMVECTOR rightCur = DirectX::XMVector3Normalize(
                DirectX::XMVector3Cross(DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f), fwdCur));
            if (std::fabs(appliedDPitch) > 1e-6f) {
                DirectX::XMMATRIX rotP = DirectX::XMMatrixRotationAxis(rightCur, -appliedDPitch);
                offset = DirectX::XMVector3TransformNormal(offset, rotP);
            }
            DirectX::XMFLOAT3 oF;
            DirectX::XMStoreFloat3(&oF, offset);
            camPos = { orbitAnchor_.x + oF.x, orbitAnchor_.y + oF.y, orbitAnchor_.z + oF.z };
        };

        // Rebindable Flora toggle (default Space) & Fly Speed hotkeys (default PageUp/PageDown)
        if (isHovered && !io.WantTextInput) {
            if (g_WEKeybinds.ToggleFlora.IsPressed()) {
                showFlora = !showFlora;
            }
            if (g_WEKeybinds.SpeedUp.IsPressed()) {
                moveSpeed = std::clamp(moveSpeed * 1.25f, 10.0f, 300.0f);
            }
            if (g_WEKeybinds.SpeedDown.IsPressed()) {
                moveSpeed = std::clamp(moveSpeed / 1.25f, 10.0f, 300.0f);
            }
        }

        // Alt + LMB Orbit (supported across all navigation modes for Maya/Unity/Blender familiarity)
        if (isHovered && io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            beginOrbitAtCursor();
            altOrbitActive_ = true;
        }
        if (altOrbitActive_ && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            applyOrbitDelta(io.MouseDelta.x, io.MouseDelta.y);
        }

        // Middle Mouse Button:
        // - Standard (0) & Orbit (2): MMB = Orbit, Shift+MMB (or Alt+MMB) = Screen-space Pan
        // - Unreal (1): MMB = Screen-space Pan, Shift+MMB = Orbit
        if (isHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
            bool wantPan = (navMode == 1) ? !io.KeyShift : (io.KeyShift || io.KeyAlt);
            if (wantPan) {
                mmbPanActive_ = true;
            }
            else {
                beginOrbitAtCursor();
                orbitActive_ = true;
            }
        }
        if (orbitActive_ && ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
            applyOrbitDelta(io.MouseDelta.x, io.MouseDelta.y);
        }
        if (mmbPanActive_ && ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
            if (std::fabs(io.MouseDelta.x) > 0.0001f || std::fabs(io.MouseDelta.y) > 0.0001f) {
                DirectX::XMVECTOR fwdCur = DirectX::XMVectorSet(
                    std::sin(camYaw) * std::cos(camPitch),
                    std::sin(camPitch),
                    std::cos(camYaw) * std::cos(camPitch), 0.0f);
                DirectX::XMVECTOR worldUpCur = DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
                DirectX::XMVECTOR rightCur = DirectX::XMVector3Normalize(DirectX::XMVector3Cross(worldUpCur, fwdCur));
                DirectX::XMVECTOR upCur = DirectX::XMVector3Normalize(DirectX::XMVector3Cross(fwdCur, rightCur));
                float panScale = moveSpeed * 0.0035f * sens;
                DirectX::XMVECTOR posCur = DirectX::XMLoadFloat3(&camPos);
                posCur = DirectX::XMVectorAdd(posCur, DirectX::XMVectorScale(rightCur, -io.MouseDelta.x * panScale));
                posCur = DirectX::XMVectorAdd(posCur, DirectX::XMVectorScale(upCur, io.MouseDelta.y * panScale));
                DirectX::XMStoreFloat3(&camPos, posCur);
            }
        }

        // Alt + RMB Drag: Smooth Dolly Zoom (Maya / Unreal / Blender style)
        if (!suppressRightDragLook && isHovered && io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            altZoomActive_ = true;
        }
        if (altZoomActive_ && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            float dz = (io.MouseDelta.x - io.MouseDelta.y) * moveSpeed * 0.008f * sens;
            if (std::fabs(dz) > 0.0001f) {
                DirectX::XMVECTOR fwdCur = DirectX::XMVectorSet(
                    std::sin(camYaw) * std::cos(camPitch),
                    std::sin(camPitch),
                    std::cos(camYaw) * std::cos(camPitch), 0.0f);
                DirectX::XMVECTOR posCur = DirectX::XMLoadFloat3(&camPos);
                posCur = DirectX::XMVectorAdd(posCur, DirectX::XMVectorScale(fwdCur, dz));
                DirectX::XMStoreFloat3(&camPos, posCur);
            }
        }
        // Shift + RMB: Drag/pan across the map keeping the grabbed ground point under cursor
        else if (!suppressRightDragLook && isHovered && io.KeyShift && !io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            DirectX::XMFLOAT3 pt = {};
            if (pickWorldPoint(io.MousePos.x, io.MousePos.y, pt)) {
                panPlaneY_ = pt.y;
                shiftPanAnchor_ = pt;
            }
            else {
                panPlaneY_ = (camPos.y > 40.0f) ? 20.0f : 0.0f;
                shiftPanAnchor_ = { camPos.x, panPlaneY_, camPos.z };
            }
            shiftPanActive_ = true;
        }
        if (shiftPanActive_ && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            if (canvasW >= 4.0f && canvasH >= 4.0f && (std::fabs(io.MouseDelta.x) > 0.0001f || std::fabs(io.MouseDelta.y) > 0.0001f)) {
                DirectX::XMFLOAT3 ro, rd;
                if (BuildPickRay(io.MousePos.x - canvasX, io.MousePos.y - canvasY, canvasW, canvasH, ro, rd) && std::fabs(rd.y) > 1e-4f) {
                    float t = (panPlaneY_ - ro.y) / rd.y;
                    if (t > 0.5f && t < 3000.0f) {
                        float curX = ro.x + rd.x * t;
                        float curZ = ro.z + rd.z * t;
                        float deltaX = shiftPanAnchor_.x - curX;
                        float deltaZ = shiftPanAnchor_.z - curZ;
                        deltaX = std::clamp(deltaX, -120.0f, 120.0f);
                        deltaZ = std::clamp(deltaZ, -120.0f, 120.0f);
                        camPos.x += deltaX;
                        camPos.z += deltaZ;
                    }
                    else {
                        float hPan = (std::max)(20.0f, std::fabs(camPos.y - panPlaneY_)) * 0.003f;
                        float rX = std::cos(camYaw), rZ = -std::sin(camYaw);
                        float fX = std::sin(camYaw), fZ =  std::cos(camYaw);
                        camPos.x += (-io.MouseDelta.x * rX + io.MouseDelta.y * fX) * hPan;
                        camPos.z += (-io.MouseDelta.x * rZ + io.MouseDelta.y * fZ) * hPan;
                    }
                }
            }
        }
        else if (!suppressRightDragLook && !altZoomActive_ && !io.KeyShift && !io.KeyAlt && isHovered && ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f)) {
            camYaw += io.MouseDelta.x * 0.005f * sens;
            camPitch = std::clamp(camPitch - io.MouseDelta.y * 0.005f * sens * ySign, -1.52f, 1.52f);
        }

        if (isHovered && !io.WantTextInput) {
            float rotScale = io.KeyShift ? 2.6f : (io.KeyCtrl ? 0.35f : 1.0f);
            float rotSpd = 1.5f * rotScale * sens * dt;
            if (ImGui::IsKeyDown(ImGuiKey_LeftArrow))  camYaw -= rotSpd;
            if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) camYaw += rotSpd;
            if (ImGui::IsKeyDown(ImGuiKey_UpArrow))    camPitch = std::clamp(camPitch + rotSpd * ySign, -1.52f, 1.52f);
            if (ImGui::IsKeyDown(ImGuiKey_DownArrow))  camPitch = std::clamp(camPitch - rotSpd * ySign, -1.52f, 1.52f);
        }

        DirectX::XMVECTOR forward = DirectX::XMVectorSet(
            std::sin(camYaw) * std::cos(camPitch),
            std::sin(camPitch),
            std::cos(camYaw) * std::cos(camPitch),
            0.0f);
        DirectX::XMVECTOR flatForward = DirectX::XMVectorSet(
            std::sin(camYaw),
            0.0f,
            std::cos(camYaw),
            0.0f);
        DirectX::XMVECTOR moveFwd = flatMovement ? flatForward : forward;
        DirectX::XMVECTOR worldUp = DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
        DirectX::XMVECTOR right = DirectX::XMVector3Normalize(DirectX::XMVector3Cross(worldUp, forward));

        DirectX::XMVECTOR pos = DirectX::XMLoadFloat3(&camPos);

        // Mouse wheel: if RMB is held and rmbWheelSpeed is enabled (or in Unreal mode with RMB), adjust fly speed; otherwise dolly forward
        if (isHovered && io.MouseWheel != 0.0f) {
            bool adjustSpeed = (rmbWheelSpeed || navMode == 1) && ImGui::IsMouseDown(ImGuiMouseButton_Right);
            if (adjustSpeed) {
                moveSpeed = std::clamp(moveSpeed * std::pow(1.18f, io.MouseWheel), 10.0f, 300.0f);
            }
            else {
                float wheelScale = io.KeyShift ? 2.5f : (io.KeyCtrl ? 0.25f : 1.0f);
                pos = DirectX::XMVectorAdd(pos, DirectX::XMVectorScale(forward, io.MouseWheel * moveSpeed * 0.25f * wheelScale));
            }
        }

        // Keyboard movement (rebindable via g_WEKeybinds):
        // In Unreal mode (navMode == 1), keyboard flight activates while holding RMB so keys stay free for editing tools.
        bool allowKeyFlight = (navMode != 1) || ImGui::IsMouseDown(ImGuiMouseButton_Right);
        bool suppressForCtrlChord = io.KeyCtrl && (g_WEKeybinds.Save.IsPressed() || g_WEKeybinds.Undo.IsPressed() || g_WEKeybinds.Redo.IsPressed() || g_WEKeybinds.Toggle2D3D.IsPressed());
        if (isHovered && !io.WantTextInput && allowKeyFlight && !suppressForCtrlChord) {
            float speedMul = io.KeyShift ? 3.0f : (io.KeyCtrl ? 0.25f : 1.0f); // Shift = faster, Ctrl = slower (#13)
            float spd = moveSpeed * speedMul * dt;
            if (g_WEKeybinds.MoveForward.IsMoveKeyDown())  pos = DirectX::XMVectorAdd(pos, DirectX::XMVectorScale(moveFwd, spd));
            if (g_WEKeybinds.MoveBackward.IsMoveKeyDown()) pos = DirectX::XMVectorAdd(pos, DirectX::XMVectorScale(moveFwd, -spd));
            if (g_WEKeybinds.StrafeRight.IsMoveKeyDown())  pos = DirectX::XMVectorAdd(pos, DirectX::XMVectorScale(right, spd));
            if (g_WEKeybinds.StrafeLeft.IsMoveKeyDown())   pos = DirectX::XMVectorAdd(pos, DirectX::XMVectorScale(right, -spd));
            if (g_WEKeybinds.MoveUp.IsMoveKeyDown())       pos = DirectX::XMVectorAdd(pos, DirectX::XMVectorScale(worldUp, spd));
            if (g_WEKeybinds.MoveDown.IsMoveKeyDown())     pos = DirectX::XMVectorAdd(pos, DirectX::XMVectorScale(worldUp, -spd));
        }

        DirectX::XMStoreFloat3(&camPos, pos);
    }

    void Render(
        int width,
        int height,
        float dt,
        const EvaluatedEnvironment& env,
        SkyRenderer* sky,
        bool showSkybox = true,
        int selectedThingIdx = -1,
        const EvaluatedEnvironment* lightningEnv = nullptr)
    {
        if (!EnsureInitialized() || !g_pd3dDeviceContext) return;
        animTime += dt;
        width = (std::max)(16, width);
        height = (std::max)(16, height);
        EnsureRenderTarget(width, height);
        if (!rtv_ || !dsv_) return;

        // Save DX11 state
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

        // 0a. Render live mipmapped 256x256 sky reflection map for water/sea (GetEnvironmentMap parity)
        bool hasEnvMap = false;
        const bool needEnvMap = (showWater && !wireframeOnly && (water_.GetForegroundTriangleCount() > 0 || (showStbBackdrop && stbWorld_.IsOpen())));
        if (needEnvMap && sky && EnsureEnvironmentMap()) {
            sky->RenderEnvironmentMap(envMapRTV_, 256, env, assets_, animTime);
            g_pd3dDeviceContext->GenerateMips(envMapSRV_);
            hasEnvMap = true;
        }

        // Clear main RT to black when skybox is enabled so OuterSky's ONE+ONE additive blend is exact!
        const bool drawSky = (showSkybox && sky && !wireframeOnly);
        const float clearCol[4] = {
            drawSky ? 0.0f : env.fogColor.x,
            drawSky ? 0.0f : env.fogColor.y,
            drawSky ? 0.0f : env.fogColor.z,
            1.0f
        };
        ID3D11RenderTargetView* activeRTV = (activeMsaaSamples_ > 1 && msaaRtv_) ? msaaRtv_ : rtv_;
        g_pd3dDeviceContext->OMSetRenderTargets(1, &activeRTV, dsv_);
        g_pd3dDeviceContext->ClearRenderTargetView(activeRTV, clearCol);
        g_pd3dDeviceContext->ClearDepthStencilView(dsv_, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);

        D3D11_VIEWPORT vp = {};
        vp.Width = static_cast<float>(width);
        vp.Height = static_cast<float>(height);
        vp.MinDepth = 0.0f;
        vp.MaxDepth = 1.0f;
        g_pd3dDeviceContext->RSSetViewports(1, &vp);

        float aspect = static_cast<float>(width) / static_cast<float>(height);
        DirectX::XMFLOAT3 camForward = {
            std::sin(camYaw) * std::cos(camPitch),
            std::sin(camPitch),
            std::cos(camYaw) * std::cos(camPitch)
        };
        float fovRad = DirectX::XMConvertToRadians(std::clamp(camFovDeg, 10.0f, 120.0f));
        float halfFovTan = std::tan(fovRad * 0.5f);
        float horizonNDCY = -std::tan(camPitch) / halfFovTan;
        float horizonUVY = 0.5f - horizonNDCY * 0.5f;

        DirectX::XMVECTOR eye = DirectX::XMLoadFloat3(&camPos);
        DirectX::XMVECTOR fwd = DirectX::XMVectorSet(camForward.x, camForward.y, camForward.z, 0.0f);
        DirectX::XMVECTOR up = DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
        if (std::fabs(camRollRad) > 1e-4f) {
            DirectX::XMMATRIX rollM = DirectX::XMMatrixRotationAxis(fwd, camRollRad);
            up = DirectX::XMVector3TransformNormal(up, rollM);
        }

        DirectX::XMMATRIX view = DirectX::XMMatrixLookAtLH(eye, DirectX::XMVectorAdd(eye, fwd), up);
        DirectX::XMMATRIX viewNoTrans = DirectX::XMMatrixLookAtLH(DirectX::XMVectorZero(), fwd, up);
        DirectX::XMMATRIX proj = DirectX::XMMatrixPerspectiveFovLH(fovRad, aspect, 0.5f, 8000.0f);
        DirectX::XMMATRIX projSky = DirectX::XMMatrixPerspectiveFovLH(fovRad, aspect, 100.0f, 15000.0f);
        DirectX::XMStoreFloat4x4(&lastView_, view);
        DirectX::XMStoreFloat4x4(&lastProj_, proj);

        // Extract 6 frustum planes once for terrain, objects, flora & water culling
        DirectX::XMMATRIX vpNonTransposed = DirectX::XMMatrixMultiply(view, proj);
        FrustumCuller frustum;
        frustum.Extract(vpNonTransposed);

        // Sync particle emitters if an object with attached particles was moved/rotated via Gizmo
        if (syncedParticleSpawnsVersion_ != objects_.GetParticleSpawnsVersion()) {
            particles_.BuildForSpawns(objects_.GetParticleSpawns(), assets_);
            syncedParticleSpawnsVersion_ = objects_.GetParticleSpawnsVersion();
        }

        // Step 15 Hz FableWin particle simulation (frustum + distance culled) & collect CPSCLight dynamic lights
        const bool drawParticles = (showParticles && !wireframeOnly && shadingMode != 3 && particles_.GetTotalEmitterCount() > 0);
        if (drawParticles) {
            auto terrainH = [this](float fx, float fy) -> float {
                float y = 0.0f;
                return SampleTerrainHeight(fx, fy, y) ? y : -1000.0f;
            };
            particles_.maxRadius = particleRadius;
            particles_.Update(dt, frustum, camPos, view, objects_.GetSections(), terrainH, enableFrustumCulling, lodDistanceScale);
        }

        // Sync shadow settings first so spotlight shadow distance links cleanly to Shadow Distance * 0.5x
        shadows_.shadowResolution = shadowResolution;
        shadows_.shadowDistanceMult = shadowDistanceMult;
        const float spotShadowDist = shadows_.GetFadeEnd() * 0.5f;

        // Collect active dynamic point/spot lights (up to 256 scene lights -> 16x16m spatial grid with retail 5-light cap)
        LightCBData ldata = {};
        ActiveSpotShadowInfo spotShadow;
        lightGrid_.Clear();
        if (showLights) {
            float maxLightDist = 200.0f * (std::max)(0.5f, lodDistanceScale);
            objects_.BuildLightCB(camPos, env, animTime, ldata, lightGrid_, &spotShadow, enableFrustumCulling ? &frustum : nullptr, maxLightDist, spotShadowDist);
            if (drawParticles) {
                particles_.AppendDynamicLights(camPos, ldata, lightGrid_, maxLightDist);
            }
            lightGrid_.Build(camPos);
            ldata.gridOrigin = { lightGrid_.originX, lightGrid_.originZ, static_cast<float>(kLightGridDim), kLightGridInvCellSize };
        }

        // Prepare frustum-culled + native-LOD-bucketed objects (with exact per-object 5-light selection!)
        objects_.PrepareFrame(
            frustum, camPos,
            showObjects && !wireframeOnly && shadingMode != 3,
            showCreatures && !wireframeOnly && shadingMode != 3,
            showMarkers && !wireframeOnly && shadingMode != 3,
            selectedThingIdx, lodDistanceScale, enableMeshLOD, enableFrustumCulling,
            showLights ? &lightGrid_ : nullptr);

        // 0a2. Retail Fable Shadow Pass (linked to single Show Shadows toggle):
        //  - Outdoor regions (EnableSpotlightShadowMode == FALSE): Directional sun/moon shadow map
        //  - Interior/Spotlight regions (EnableSpotlightShadowMode == TRUE): Sun shadows auto-disabled; nearest spotlight shadow map at 0.5x Shadow Distance
        const bool spotMode = env.spotlightShadowMode;
        bool dirShadowsActive = !spotMode && showShadows && !wireframeOnly && shadingMode != 3 && !chunks_.empty();
        bool spotShadowActive = spotMode && showLights && showShadows && spotShadow.active && !wireframeOnly && shadingMode != 3 && !chunks_.empty();
        bool shadowsActive = false;
        DirectX::XMMATRIX lightVP = DirectX::XMMatrixIdentity();
        if (dirShadowsActive && shadows_.EnsureInitialized()) {
            lightVP = shadows_.BeginShadowPass(camPos, camForward, env.activeLightDir);
            objects_.RenderShadowDepth(lightVP, camPos, shadows_.GetFadeEnd() * 1.4f, showObjects, showCreatures);
            if (showFlora) {
                flora_.RenderShadowDepth(lightVP, camPos, animTime, shadows_.GetFadeEnd() * 1.4f);
            }
            g_pd3dDeviceContext->OMSetRenderTargets(1, &activeRTV, dsv_);
            g_pd3dDeviceContext->RSSetViewports(1, &vp);
            float shadowTexel = 1.0f / static_cast<float>((std::max)(512, shadows_.GetActiveResolution()));
            objects_.SetShadowContext(true, lightVP, shadowTexel, shadows_.GetFadeStart(), shadows_.GetFadeEnd());
            flora_.SetShadowContext(true, lightVP, shadowTexel, shadows_.GetFadeStart(), shadows_.GetFadeEnd());
            water_.SetShadowContext(true, lightVP, shadowTexel, shadows_.GetFadeStart(), shadows_.GetFadeEnd());
            shadowsActive = true;
        }
        else if (spotShadowActive && shadows_.EnsureInitialized()) {
            lightVP = shadows_.BeginSpotShadowPass(spotShadow.posDX, spotShadow.dirDX, spotShadow.outerRadius, spotShadow.coneWidth);
            float spotCullDist = (std::max)(spotShadow.outerRadius * 1.25f, spotShadowDist);
            objects_.RenderShadowDepth(lightVP, spotShadow.posDX, spotCullDist, showObjects, showCreatures);
            if (showFlora) {
                flora_.RenderShadowDepth(lightVP, spotShadow.posDX, animTime, spotCullDist);
            }
            g_pd3dDeviceContext->OMSetRenderTargets(1, &activeRTV, dsv_);
            g_pd3dDeviceContext->RSSetViewports(1, &vp);
            float shadowTexel = 1.0f / static_cast<float>((std::max)(512, shadows_.GetActiveResolution()));
            float spotFadeStart = spotShadowDist * 0.5f;
            float spotFadeEnd = spotShadowDist;
            objects_.SetShadowContext(true, lightVP, shadowTexel, spotFadeStart, spotFadeEnd);
            flora_.SetShadowContext(true, lightVP, shadowTexel, spotFadeStart, spotFadeEnd);
            water_.SetShadowContext(false, DirectX::XMMatrixIdentity(), shadowTexel, 8.0f, 32.0f);
            shadowsActive = true;
        }
        else {
            dirShadowsActive = false;
            spotShadowActive = false;
            shadowsActive = false;
            objects_.SetShadowContext(false, DirectX::XMMatrixIdentity(), 1.0f / 1024.0f, 8.0f, 32.0f);
            flora_.SetShadowContext(false, DirectX::XMMatrixIdentity(), 1.0f / 1024.0f, 8.0f, 32.0f);
            water_.SetShadowContext(false, DirectX::XMMatrixIdentity(), 1.0f / 1024.0f, 8.0f, 32.0f);
        }

        // Upload LightCB (b2) + SceneLights StructuredBuffer (t9) + 16x16m LightGrid StructuredBuffer (t11)
        ldata.lightHeader.y = spotMode ? 1.0f : 0.0f;
        if (lightCB_) {
            D3D11_MAPPED_SUBRESOURCE lm = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(lightCB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &lm))) {
                std::memcpy(lm.pData, &ldata, sizeof(LightCBData));
                g_pd3dDeviceContext->Unmap(lightCB_, 0);
            }
        }
        if (sceneLightsBuf_ && showLights && !lightGrid_.lights.empty()) {
            D3D11_MAPPED_SUBRESOURCE sm = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(sceneLightsBuf_, 0, D3D11_MAP_WRITE_DISCARD, 0, &sm))) {
                auto* dst = reinterpret_cast<GPUPointLight*>(sm.pData);
                size_t n = (std::min)(lightGrid_.lights.size(), static_cast<size_t>(kMaxSceneLights));
                for (size_t i = 0; i < n; ++i) dst[i] = lightGrid_.lights[i].gpu;
                g_pd3dDeviceContext->Unmap(sceneLightsBuf_, 0);
            }
        }
        if (lightGridBuf_ && showLights) {
            D3D11_MAPPED_SUBRESOURCE gm = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(lightGridBuf_, 0, D3D11_MAP_WRITE_DISCARD, 0, &gm))) {
                std::memcpy(gm.pData, lightGrid_.gpuCells.data(), sizeof(LightGridCellGPU) * lightGrid_.gpuCells.size());
                g_pd3dDeviceContext->Unmap(lightGridBuf_, 0);
            }
        }

        // Step Lightning flash using retail Lightning Environment Theme (#4)
        EvaluatedEnvironment renderEnv = env;
        if (!showFog) {
            renderEnv.fogAlpha = 0.0f;
        }
        if (showWeather) {
            float flash = weather_.StepLightning(dt, env.lightningFrequency);
            if (flash > 0.01f) {
                if (lightningEnv) {
                    renderEnv = LerpEnvironment(renderEnv, *lightningEnv, flash);
                    if (!showFog) renderEnv.fogAlpha = 0.0f;
                }
                else {
                    renderEnv.ambientColor.x = (std::min)(1.0f, renderEnv.ambientColor.x + flash * 0.65f);
                    renderEnv.ambientColor.y = (std::min)(1.0f, renderEnv.ambientColor.y + flash * 0.70f);
                    renderEnv.ambientColor.z = (std::min)(1.0f, renderEnv.ambientColor.z + flash * 0.85f);
                    renderEnv.fogColor.x     = (std::min)(1.0f, renderEnv.fogColor.x + flash * 0.55f);
                    renderEnv.fogColor.y     = (std::min)(1.0f, renderEnv.fogColor.y + flash * 0.60f);
                    renderEnv.fogColor.z     = (std::min)(1.0f, renderEnv.fogColor.z + flash * 0.75f);
                }
            }
        }

        // 0b. Render Fable Skybox (centered at camera, depth disabled)
        if (drawSky) {
            sky->Render(camPos, viewNoTrans, projSky, renderEnv, assets_, animTime);
        }

        terrainPatchesDrawn_ = 0;
        terrainPatchesCulled_ = 0;
        terrainTrisDrawn_ = 0;

        DirectX::XMMATRIX vpMat = DirectX::XMMatrixTranspose(vpNonTransposed);

        // 0c. Full-world .stb Backdrop Terrain Pass (all non-locked maps, frustum-culled + streaming LOD)
        stbWorld_.enabled = showStbBackdrop;
        if (showStbBackdrop && stbWorld_.IsOpen()) {
            stbWorld_.RenderTerrain(vpMat, camPos, camForward, renderEnv, frustum, enableFrustumCulling,
                lodDistanceScale, shadingMode, showWireframe, wireframeOnly, animTime, dirShadowsActive);
        }

        if (!chunks_.empty()) {
            ID3D11ShaderResourceView* texArrSRV = assets_ ? assets_->GetTextureArraySRV() : nullptr;

            bool overlayActive = false;
            bool chunkReceivesLights = false;
            auto writeCB = [&](float modeFlag, int gw, int gh) {
                D3D11_MAPPED_SUBRESOURCE mapped = {};
                if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                    auto* cb = reinterpret_cast<TerrainCB*>(mapped.pData);
                    cb->viewProj = vpMat;
                    cb->lightViewProj = lightVP;
                    cb->lightDir = { renderEnv.activeLightDir.x, renderEnv.activeLightDir.y, renderEnv.activeLightDir.z, animTime };
                    cb->camPos = { camPos.x, camPos.y, camPos.z, chunkReceivesLights ? 1.0f : 0.0f };
                    cb->camForward = { camForward.x, camForward.y, camForward.z, 0.0f };
                    cb->fogColor = { renderEnv.fogColor.x, renderEnv.fogColor.y, renderEnv.fogColor.z, modeFlag };
                    cb->params = { static_cast<float>(gw), static_cast<float>(gh), uvTileScale, renderEnv.fogStartZ };
                    cb->diffuseColor = { renderEnv.diffuseColor.x, renderEnv.diffuseColor.y, renderEnv.diffuseColor.z, renderEnv.fogEndZ };
                    cb->ambientColor = { renderEnv.ambientColor.x, renderEnv.ambientColor.y, renderEnv.ambientColor.z, 1.0f / static_cast<float>((std::max)(512, shadows_.GetActiveResolution())) };
                    cb->backlightColor = { renderEnv.backlightColor.x, renderEnv.backlightColor.y, renderEnv.backlightColor.z, renderEnv.fogAlpha };
                    cb->waterColor = { renderEnv.waterColor.x, renderEnv.waterColor.y, renderEnv.waterColor.z, renderEnv.waterAlphaFactor };
                    cb->seaColor = { renderEnv.seaColor.x, renderEnv.seaColor.y, renderEnv.seaColor.z, renderEnv.waterSpecFactor };
                    cb->skyGradTop = { renderEnv.skyGradTop.x, renderEnv.skyGradTop.y, renderEnv.skyGradTop.z, shadowsActive ? 1.0f : 0.0f };
                    cb->skyGradBottom = { renderEnv.skyGradBottom.x, renderEnv.skyGradBottom.y, renderEnv.skyGradBottom.z, overlayActive ? overlayIntensity : 0.0f };
                    cb->shadowParams = {
                        renderEnv.shadowFactor,
                        renderEnv.fadedShadowFactor,
                        spotShadowActive ? (spotShadowDist * 0.5f) : shadows_.GetFadeStart(),
                        spotShadowActive ? spotShadowDist : shadows_.GetFadeEnd()
                    };
                    cb->terrainParams = { terrainBgFadeStart, (std::max)(16.0f, terrainBgFadeStart * 0.33f), 0.0f, 0.0f };
                    g_pd3dDeviceContext->Unmap(cb_, 0);
                }
            };

            // 1. Solid & Wireframe Terrain Pass (16x16 patch frustum culling + chunk LOD + light skip)
            g_pd3dDeviceContext->IASetInputLayout(layout_);
            g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
            g_pd3dDeviceContext->PSSetShader(ps_, nullptr, 0);
            g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
            g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
            if (lightCB_) g_pd3dDeviceContext->PSSetConstantBuffers(2, 1, &lightCB_);
            if (showLights) {
                g_pd3dDeviceContext->PSSetShaderResources(9, 1, &sceneLightsSRV_);
                g_pd3dDeviceContext->PSSetShaderResources(11, 1, &lightGridSRV_);
            }
            g_pd3dDeviceContext->PSSetSamplers(0, 1, &sampler_);
            if (shadowsActive) {
                ID3D11ShaderResourceView* sSRV = shadows_.GetSRV();
                ID3D11SamplerState* sSamp = shadows_.GetCmpSampler();
                g_pd3dDeviceContext->PSSetShaderResources(10, 1, &sSRV);
                g_pd3dDeviceContext->PSSetSamplers(10, 1, &sSamp);
            }
            g_pd3dDeviceContext->OMSetDepthStencilState(dsState_, 0);
            g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);

            const bool hasAnySceneLights = showLights && (!lightGrid_.lights.empty() || lightGrid_.HasPrimarySpot());
            auto boxHasLights = [&](const DirectX::XMFLOAT3& bmin, const DirectX::XMFLOAT3& bmax) -> bool {
                return hasAnySceneLights && lightGrid_.HasAnyLightInAABB(bmin, bmax);
            };

            auto drawTerrainPass = [&](float modeFlag, bool countStats) {
                UINT stride = sizeof(TerrainVertex);
                UINT offset = 0;
                float lodScale = (std::max)(0.25f, lodDistanceScale);
                for (const auto& c : chunks_) {
                    if (enableFrustumCulling && !frustum.TestAABB(c.bmin, c.bmax)) {
                        if (countStats) terrainPatchesCulled_ += static_cast<uint32_t>(c.patches.size());
                        continue;
                    }

                    // Choose per-chunk terrain LOD (crack-free inside each map, massive savings on distant SeesMap chunks)
                    int lod = 0;
                    if (enableTerrainLOD && modeFlag < 2.5f && !c.overlaySRV) {
                        float cx = std::clamp(camPos.x, c.bmin.x, c.bmax.x);
                        float cy = std::clamp(camPos.y, c.bmin.y, c.bmax.y);
                        float cz = std::clamp(camPos.z, c.bmin.z, c.bmax.z);
                        float d = std::sqrt((camPos.x - cx) * (camPos.x - cx) + (camPos.y - cy) * (camPos.y - cy) + (camPos.z - cz) * (camPos.z - cz));
                        if (d > 420.0f * lodScale) lod = 2;
                        else if (d > 200.0f * lodScale) lod = 1;
                    }

                    overlayActive = (c.overlaySRV != nullptr) && modeFlag < 2.5f;
                    chunkReceivesLights = (modeFlag < 2.5f) && boxHasLights(c.bmin, c.bmax);
                    writeCB(modeFlag, c.width, c.height);
                    ID3D11ShaderResourceView* srvs[4] = { texArrSRV, c.cellThemeSRV, c.cellBlendSRV, c.overlaySRV };
                    g_pd3dDeviceContext->PSSetShaderResources(0, 4, srvs);
                    g_pd3dDeviceContext->PSSetConstantBuffers(1, 1, &c.paletteCB);
                    g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &c.vb, &stride, &offset);
                    g_pd3dDeviceContext->IASetIndexBuffer(c.ibLOD[lod], DXGI_FORMAT_R32_UINT, 0);

                    for (const auto& p : c.patches) {
                        if (enableFrustumCulling && !frustum.TestAABB(p.bmin, p.bmax)) {
                            if (countStats) terrainPatchesCulled_++;
                            continue;
                        }
                        uint32_t cnt = p.countIdx[lod];
                        if (cnt == 0) continue;
                        g_pd3dDeviceContext->DrawIndexed(cnt, p.startIdx[lod], 0);
                        if (countStats) {
                            terrainPatchesDrawn_++;
                            terrainTrisDrawn_ += cnt / 3;
                        }
                    }
                    // Draw crack-sealing border skirts on all LODs (seals live .lev <-> .stb & inter-map seams)
                    if (modeFlag < 2.5f && c.skirtIndexCount[lod] > 0) {
                        g_pd3dDeviceContext->DrawIndexed(c.skirtIndexCount[lod], c.skirtIndexStart[lod], 0);
                    }
                }
            };

            if (!wireframeOnly) {
                float solidMode = 0.0f;
                if (shadingMode == 0 && texArrSRV != nullptr) solidMode = 0.0f;
                else if (shadingMode == 3) solidMode = 2.0f;
                else solidMode = 1.0f;

                g_pd3dDeviceContext->RSSetState(rsSolid_);
                drawTerrainPass(solidMode, true);
            }
            if (showWireframe || wireframeOnly) {
                g_pd3dDeviceContext->RSSetState(rsWire_);
                drawTerrainPass(3.0f, wireframeOnly);
            }

            // 1b. GPU-Instanced Flora Pass (32x32m CPU frustum + distance + per-tile 5-light grid)
            if (showFlora && !wireframeOnly && shadingMode != 3 && flora_.GetTotalInstanceCount() > 0) {
                flora_.windEnabled = floraWindEnabled;
                flora_.Render(vpMat, camPos, camForward, renderEnv, animTime, floraDistanceScale, frustum, enableFrustumCulling,
                    showLights ? lightCB_ : nullptr, showLights ? &lightGrid_ : nullptr,
                    showLights ? sceneLightsSRV_ : nullptr, showLights ? lightGridSRV_ : nullptr);
            }

            // 1c. GPU-Instanced .tng World Objects, Buildings & Creatures — Opaque Pass (before translucent water)
            if ((showObjects || showCreatures) && !wireframeOnly && shadingMode != 3 &&
                objects_.GetVisibleInstanceCount() > 0) {
                objects_.Render(vpMat, camPos, camForward, renderEnv, showObjects, showCreatures, false, false,
                    lightCB_, showLights ? sceneLightsSRV_ : nullptr);
            }

            // 1d. Pre-Water Particles Pass (FableWin PreWaterEffect == true)
            if (drawParticles) {
                particles_.Render(vpMat, camPos, camForward, renderEnv, true);
            }

            // 1e. Full-world .stb Background Water Pass (before foreground water/particles/markers so they layer cleanly!)
            if (showStbBackdrop && showWater && !wireframeOnly && shadingMode != 3 && stbWorld_.IsOpen()) {
                stbWorld_.RenderWater(vpMat, camPos, camForward, renderEnv, assets_, hasEnvMap ? envMapSRV_ : nullptr, waterBumpStrength, animTime, dirShadowsActive);
            }

            // 2. Vanilla Water / Sea / Ice Pass (skip MSAA resolve + scene copy when no water is in frustum!)
            if (showWater && !wireframeOnly && water_.HasVisibleWater(frustum, enableFrustumCulling)) {
                if (activeMsaaSamples_ > 1 && msaaRtTex_ && rtTex_) {
                    g_pd3dDeviceContext->ResolveSubresource(rtTex_, 0, msaaRtTex_, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
                }
                water_.bumpStrength = waterBumpStrength;
                water_.Render(vpMat, camPos, camForward, horizonUVY, renderEnv, assets_, rtTex_, hasEnvMap ? envMapSRV_ : nullptr, width, height, animTime);
            }

            // 2b. Semi-Transparent Objects/Windows Pass (alpha-blended glass after water)
            if ((showObjects || showCreatures) && !wireframeOnly && shadingMode != 3 &&
                objects_.GetVisibleInstanceCount() > 0) {
                objects_.Render(vpMat, camPos, camForward, renderEnv, showObjects, showCreatures, false, true,
                    lightCB_, showLights ? sceneLightsSRV_ : nullptr);
            }

            // 2c. Post-Water Particles Pass (campfires, smoke, sunbeams, lamp glows, butterflies, mesh particles)
            if (drawParticles) {
                particles_.Render(vpMat, camPos, camForward, renderEnv, false);
            }

            // 3. Editor Markers & Helpers Pass (after water so markers don't pollute water reflections and stay visible over water)
            if (showMarkers && !wireframeOnly && shadingMode != 3 && objects_.GetVisibleInstanceCount() > 0) {
                objects_.Render(vpMat, camPos, camForward, renderEnv, false, false, true, false, lightCB_, showLights ? sceneLightsSRV_ : nullptr);
                objects_.Render(vpMat, camPos, camForward, renderEnv, false, false, true, true, lightCB_, showLights ? sceneLightsSRV_ : nullptr);
            }

            // 4. Selected Object Stencil Gold Outline Pass
            if (selectedThingIdx >= 0 && !wireframeOnly) {
                objects_.RenderSelectedOutline(vpMat, selectedThingIdx, width, height);
            }

            // 4b. Translucent Ground-Attached Placement Ghost (Shift+Hover in Thing Mode)
            if (placementGhost.active && !wireframeOnly) {
                objects_.RenderPlacementGhost(vpMat, placementGhost.defName, placementGhost.worldPos, placementGhost.yawRad, placementGhost.upFable);
            }
            // 4c. Live 3D Object Previews along Thing Spline
            if (!splineGhostDefName.empty() && !splineGhosts.empty() && !wireframeOnly) {
                for (const auto& sg : splineGhosts) {
                    objects_.RenderPlacementGhost(vpMat, splineGhostDefName, sg.worldPos, sg.yawRad, sg.upFable);
                }
            }

            ID3D11ShaderResourceView* nullSRVs[4] = { nullptr, nullptr, nullptr, nullptr };
            g_pd3dDeviceContext->PSSetShaderResources(0, 4, nullSRVs);
        }
        else {
            // No live .lev chunks loaded: still render full-world .stb Background Water Pass
            if (showStbBackdrop && showWater && !wireframeOnly && shadingMode != 3 && stbWorld_.IsOpen()) {
                stbWorld_.RenderWater(vpMat, camPos, camForward, renderEnv, assets_, hasEnvMap ? envMapSRV_ : nullptr, waterBumpStrength, animTime, dirShadowsActive);
            }
        }

        // 2e. Depth-tested Uncompiled .lev Placeholder Planes (World Mode only, properly occluded by 3D terrain/objects #16)
        if (!uncompiledMapQuads.empty() && vs_ && ps_ && cb_) {
            std::vector<TerrainVertex> qv;
            qv.reserve(uncompiledMapQuads.size() * 6);
            for (const auto& q : uncompiledMapQuads) {
                DirectX::XMFLOAT4 col = q.selected
                    ? DirectX::XMFLOAT4(0.68f, 0.58f, 0.24f, 1.0f)
                    : DirectX::XMFLOAT4(0.42f, 0.47f, 0.56f, 1.0f);
                DirectX::XMFLOAT3 nrm = { 0.0f, 1.0f, 0.0f };
                TerrainVertex v0 = { { q.x0, q.y, q.z0 }, nrm, col, {0,0}, {0,0}, {0,0,0} };
                TerrainVertex v1 = { { q.x1, q.y, q.z0 }, nrm, col, {1,0}, {0,0}, {0,0,0} };
                TerrainVertex v2 = { { q.x1, q.y, q.z1 }, nrm, col, {1,1}, {0,0}, {0,0,0} };
                TerrainVertex v3 = { { q.x0, q.y, q.z1 }, nrm, col, {0,1}, {0,0}, {0,0,0} };
                qv.push_back(v0); qv.push_back(v3); qv.push_back(v1);
                qv.push_back(v1); qv.push_back(v3); qv.push_back(v2);
            }
            UINT needVerts = static_cast<UINT>(qv.size());
            if (!uncompiledQuadVB_ || uncompiledQuadCap_ < needVerts) {
                if (uncompiledQuadVB_) { uncompiledQuadVB_->Release(); uncompiledQuadVB_ = nullptr; }
                uncompiledQuadCap_ = (std::max)(needVerts, 64u);
                D3D11_BUFFER_DESC vbd = {};
                vbd.ByteWidth = uncompiledQuadCap_ * sizeof(TerrainVertex);
                vbd.Usage = D3D11_USAGE_DYNAMIC;
                vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
                g_pd3dDevice->CreateBuffer(&vbd, nullptr, &uncompiledQuadVB_);
            }
            if (uncompiledQuadVB_) {
                D3D11_MAPPED_SUBRESOURCE mv = {};
                if (SUCCEEDED(g_pd3dDeviceContext->Map(uncompiledQuadVB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mv))) {
                    std::memcpy(mv.pData, qv.data(), qv.size() * sizeof(TerrainVertex));
                    g_pd3dDeviceContext->Unmap(uncompiledQuadVB_, 0);
                }
                D3D11_MAPPED_SUBRESOURCE mc = {};
                if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mc))) {
                    auto* cb = reinterpret_cast<TerrainCB*>(mc.pData);
                    cb->viewProj = vpMat;
                    cb->lightDir = { env.activeLightDir.x, env.activeLightDir.y, env.activeLightDir.z, animTime };
                    cb->camPos = { camPos.x, camPos.y, camPos.z, 0.0f };
                    cb->camForward = { camForward.x, camForward.y, camForward.z, 0.0f };
                    cb->fogColor = { env.fogColor.x, env.fogColor.y, env.fogColor.z, 1.0f }; // modeFlag=1: vertex color
                    cb->params = { 1.0f, 1.0f, 1.0f, env.fogStartZ };
                    cb->diffuseColor = { env.diffuseColor.x, env.diffuseColor.y, env.diffuseColor.z, env.fogEndZ };
                    cb->ambientColor = { env.ambientColor.x, env.ambientColor.y, env.ambientColor.z, 0.0f };
                    cb->backlightColor = { renderEnv.backlightColor.x, renderEnv.backlightColor.y, renderEnv.backlightColor.z, renderEnv.fogAlpha };
                    cb->skyGradBottom = { 0, 0, 0, 0 };
                    g_pd3dDeviceContext->Unmap(cb_, 0);
                }
                UINT stride = sizeof(TerrainVertex), offset = 0;
                g_pd3dDeviceContext->IASetInputLayout(layout_);
                g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &uncompiledQuadVB_, &stride, &offset);
                g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
                g_pd3dDeviceContext->PSSetShader(ps_, nullptr, 0);
                g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
                g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
                g_pd3dDeviceContext->OMSetDepthStencilState(dsState_, 0);
                g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
                g_pd3dDeviceContext->RSSetState(rsSolid_);
                g_pd3dDeviceContext->Draw(needVerts, 0);
            }
        }

        // 4d. Weather Effects Pass (Rain, Snow, Ground Mist #6)
        if (showWeather && !wireframeOnly && shadingMode != 3) {
            DirectX::XMFLOAT3 camRight = { std::cos(camYaw), 0.0f, -std::sin(camYaw) };
            DirectX::XMFLOAT3 camUpV = { 0.0f, 1.0f, 0.0f };
            DirectX::XMMATRIX invView = DirectX::XMMatrixInverse(nullptr, view);
            weather_.Render(vpMat, invView, camPos, camRight, camUpV, renderEnv, assets_, animTime, &objects_.GetWeatherMasks());
        }

        // 4e. Sun Flare & Lens Flare Pass (with hardware D3D11_QUERY_OCCLUSION #13)
        if (showSunFlare && drawSky && sky && !wireframeOnly && shadingMode != 3) {
            sky->RenderSunFlare(camPos, view, proj, renderEnv, assets_, width, height);
        }

        if (activeMsaaSamples_ > 1 && msaaRtTex_ && rtTex_) {
            g_pd3dDeviceContext->ResolveSubresource(rtTex_, 0, msaaRtTex_, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
        }

        // 5a. Phase 5: Exact Retail Screen Colour Filter (engine.cpp:343, 70_PSHADER_SCREEN_FX_COLOUR_FILTER)
        if (!wireframeOnly && shadingMode != 3 && rtTex_ && rtv_ && screenColourFilter.alpha > 0.001f) {
            postProcess_.ApplyColourFilter(rtTex_, rtv_, width, height, screenColourFilter);
        }

        // 5b. Phase 5: Exact Retail Screen-Space Displacement / Heat-Haze Refraction (engine.cpp:344-346, 63_PSHADER_SCREEN_FX_DISPLACEMENT)
        if (showScreenDisplacement && drawParticles && !wireframeOnly && shadingMode != 3 &&
            rtTex_ && rtv_ && particles_.HasDisplacementParticles()) {
            if (postProcess_.BeginDisplacementPass(width, height, activeMsaaSamples_, dsv_)) {
                particles_.RenderDisplacement(vpMat, camPos, camForward, renderEnv);
                postProcess_.ApplyDisplacement(rtTex_, rtv_, width, height, 0.055f);
            }
        }

        // 5c. Retail Fable Screen-Space Glow / Bloom Post-Process (pass renderEnv so lightning flashes bloom!)
        if (showBloom && !wireframeOnly && shadingMode != 3 && srv_ && rtv_) {
            postProcess_.ApplyBloom(srv_, rtv_, width, height, renderEnv);
        }

        // Unbind lighting & shadow SRVs (t9, t10, t11)
        {
            ID3D11ShaderResourceView* nullS[3] = { nullptr, nullptr, nullptr };
            g_pd3dDeviceContext->PSSetShaderResources(9, 3, nullS);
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
    }

private:
    void ReleaseEnvironmentMap() {
        if (envMapSRV_) { envMapSRV_->Release(); envMapSRV_ = nullptr; }
        if (envMapRTV_) { envMapRTV_->Release(); envMapRTV_ = nullptr; }
        if (envMapTex_) { envMapTex_->Release(); envMapTex_ = nullptr; }
    }

    bool EnsureEnvironmentMap() {
        if (envMapRTV_ && envMapSRV_) return true;
        if (!g_pd3dDevice) return false;
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = 256;
        td.Height = 256;
        td.MipLevels = 0;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        if (FAILED(g_pd3dDevice->CreateTexture2D(&td, nullptr, &envMapTex_))) return false;

        D3D11_RENDER_TARGET_VIEW_DESC rtvd = {};
        rtvd.Format = td.Format;
        rtvd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        rtvd.Texture2D.MipSlice = 0;
        if (FAILED(g_pd3dDevice->CreateRenderTargetView(envMapTex_, &rtvd, &envMapRTV_))) {
            ReleaseEnvironmentMap();
            return false;
        }
        if (FAILED(g_pd3dDevice->CreateShaderResourceView(envMapTex_, nullptr, &envMapSRV_))) {
            ReleaseEnvironmentMap();
            return false;
        }
        return true;
    }

    void ReleaseRenderTarget() {
        if (srv_) { srv_->Release(); srv_ = nullptr; }
        if (rtv_) { rtv_->Release(); rtv_ = nullptr; }
        if (rtTex_) { rtTex_->Release(); rtTex_ = nullptr; }
        if (msaaRtv_) { msaaRtv_->Release(); msaaRtv_ = nullptr; }
        if (msaaRtTex_) { msaaRtTex_->Release(); msaaRtTex_ = nullptr; }
        if (dsv_) { dsv_->Release(); dsv_ = nullptr; }
        if (depthTex_) { depthTex_->Release(); depthTex_ = nullptr; }
        rtW_ = 0; rtH_ = 0;
        activeMsaaSamples_ = 1;
    }

    int ResolveSupportedMsaa(int requested) const {
        if (!g_pd3dDevice || requested <= 1) return 1;
        static const int kCands[] = { 4, 2, 1 };
        for (int c : kCands) {
            if (c > requested) continue;
            if (c == 1) return 1;
            UINT qual = 0;
            if (SUCCEEDED(g_pd3dDevice->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8B8A8_UNORM, c, &qual)) && qual > 0) {
                return c;
            }
        }
        return 1;
    }

    void EnsureRenderTarget(int w, int h) {
        int resolvedSamples = ResolveSupportedMsaa(msaaSamples);
        if (rtW_ == w && rtH_ == h && activeMsaaSamples_ == resolvedSamples && rtv_ && dsv_ && srv_) return;
        ReleaseRenderTarget();

        D3D11_TEXTURE2D_DESC td = {};
        td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(g_pd3dDevice->CreateTexture2D(&td, nullptr, &rtTex_))) return;
        g_pd3dDevice->CreateRenderTargetView(rtTex_, nullptr, &rtv_);
        g_pd3dDevice->CreateShaderResourceView(rtTex_, nullptr, &srv_);

        if (resolvedSamples > 1) {
            D3D11_TEXTURE2D_DESC mtd = {};
            mtd.Width = w; mtd.Height = h; mtd.MipLevels = 1; mtd.ArraySize = 1;
            mtd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            mtd.SampleDesc.Count = static_cast<UINT>(resolvedSamples);
            mtd.SampleDesc.Quality = 0;
            mtd.Usage = D3D11_USAGE_DEFAULT;
            mtd.BindFlags = D3D11_BIND_RENDER_TARGET;
            if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&mtd, nullptr, &msaaRtTex_)) &&
                SUCCEEDED(g_pd3dDevice->CreateRenderTargetView(msaaRtTex_, nullptr, &msaaRtv_))) {
                activeMsaaSamples_ = resolvedSamples;
            }
            else {
                if (msaaRtv_) { msaaRtv_->Release(); msaaRtv_ = nullptr; }
                if (msaaRtTex_) { msaaRtTex_->Release(); msaaRtTex_ = nullptr; }
                activeMsaaSamples_ = 1;
            }
        }
        else {
            activeMsaaSamples_ = 1;
        }

        D3D11_TEXTURE2D_DESC dd = {};
        dd.Width = w; dd.Height = h; dd.MipLevels = 1; dd.ArraySize = 1;
        dd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        dd.SampleDesc.Count = static_cast<UINT>(activeMsaaSamples_);
        dd.SampleDesc.Quality = 0;
        dd.Usage = D3D11_USAGE_DEFAULT;
        dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        if (FAILED(g_pd3dDevice->CreateTexture2D(&dd, nullptr, &depthTex_))) {
            ReleaseRenderTarget();
            return;
        }
        if (activeMsaaSamples_ > 1) {
            D3D11_DEPTH_STENCIL_VIEW_DESC dsvd = {};
            dsvd.Format = dd.Format;
            dsvd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DMS;
            g_pd3dDevice->CreateDepthStencilView(depthTex_, &dsvd, &dsv_);
        }
        else {
            g_pd3dDevice->CreateDepthStencilView(depthTex_, nullptr, &dsv_);
        }

        rtW_ = w; rtH_ = h;
    }

    bool initialized_ = false;
    TerrainAssets* assets_ = nullptr;

    ID3D11VertexShader* vs_ = nullptr;
    ID3D11PixelShader* ps_ = nullptr;
    ID3D11InputLayout* layout_ = nullptr;

    ID3D11Buffer* cb_ = nullptr;
    ID3D11Buffer* uncompiledQuadVB_ = nullptr;
    UINT uncompiledQuadCap_ = 0;
    ID3D11Buffer* lightCB_ = nullptr;
    ID3D11Buffer* sceneLightsBuf_ = nullptr;
    ID3D11ShaderResourceView* sceneLightsSRV_ = nullptr;
    ID3D11Buffer* lightGridBuf_ = nullptr;
    ID3D11ShaderResourceView* lightGridSRV_ = nullptr;
    FableLightSpatialGrid lightGrid_;
    DirectX::XMFLOAT4X4 lastView_ = {};
    DirectX::XMFLOAT4X4 lastProj_ = {};
    uint32_t terrainPatchesDrawn_ = 0;
    uint32_t terrainPatchesCulled_ = 0;
    uint32_t terrainTrisDrawn_ = 0;
    ID3D11SamplerState* sampler_ = nullptr;
    ID3D11RasterizerState* rsSolid_ = nullptr;
    ID3D11RasterizerState* rsWire_ = nullptr;
    ID3D11DepthStencilState* dsState_ = nullptr;

    ID3D11Texture2D* rtTex_ = nullptr;
    ID3D11RenderTargetView* rtv_ = nullptr;
    ID3D11ShaderResourceView* srv_ = nullptr;
    ID3D11Texture2D* msaaRtTex_ = nullptr;
    ID3D11RenderTargetView* msaaRtv_ = nullptr;
    ID3D11Texture2D* depthTex_ = nullptr;
    ID3D11DepthStencilView* dsv_ = nullptr;
    int rtW_ = 0, rtH_ = 0;
    int activeMsaaSamples_ = 1;

    ID3D11Texture2D* envMapTex_ = nullptr;
    ID3D11RenderTargetView* envMapRTV_ = nullptr;
    ID3D11ShaderResourceView* envMapSRV_ = nullptr;

    std::vector<LoadedTerrainChunk> chunks_;
    FloraRenderer flora_;
    WaterRenderer water_;
    ObjectRenderer objects_;
    WorldParticleRenderer particles_;
    StbWorldRenderer stbWorld_;
    ShadowRenderer shadows_;
    PostProcessRenderer postProcess_;
    WeatherRenderer weather_;
    uint64_t syncedParticleSpawnsVersion_ = 0;
    bool orbitActive_ = false;
    bool altOrbitActive_ = false;
    bool mmbPanActive_ = false;
    bool altZoomActive_ = false;
    DirectX::XMFLOAT3 orbitAnchor_ = { 0.0f, 0.0f, 0.0f };
    bool shiftPanActive_ = false;
    float panPlaneY_ = 0.0f;
    DirectX::XMFLOAT3 shiftPanAnchor_ = { 0.0f, 0.0f, 0.0f };
};

} // namespace WorldEditor
