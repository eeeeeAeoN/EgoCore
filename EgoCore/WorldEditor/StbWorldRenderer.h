#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <vector>
#include <string>
#include <fstream>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <cctype>

#ifdef min
#pragma push_macro("min")
#pragma push_macro("max")
#undef min
#undef max
#include "egostb/lzo1x.hpp"
#include "egostb/range_compressor.hpp"
#pragma pop_macro("max")
#pragma pop_macro("min")
#else
#include "egostb/lzo1x.hpp"
#include "egostb/range_compressor.hpp"
#endif

#include "WldParser.h"
#include "TerrainAssets.h"
#include "EnvironmentSystem.h"
#include "FrustumCuller.h"

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

struct StbTerrainVertex {
    DirectX::XMFLOAT3 pos;
    DirectX::XMFLOAT3 normal;
    DirectX::XMFLOAT2 uv;
};

struct StbWaterVertex {
    DirectX::XMFLOAT3 pos;
};

struct StbCB {
    DirectX::XMMATRIX viewProj;
    DirectX::XMFLOAT4 lightDir;       // xyz = normalized dir to light, w = modeFlag (0=tex, 1=clay, 2=wire)
    DirectX::XMFLOAT4 camPos;         // xyz = camera world pos, w = animTime
    DirectX::XMFLOAT4 camForward;     // xyz = normalized camForward (View-Z fog), w = fadedShadowMult
    DirectX::XMFLOAT4 fogColor;       // rgb = fog color, w = fogAlpha
    DirectX::XMFLOAT4 fogParams;      // x = fogStartZ, y = fogEndZ, z = waterAlpha, w = isSea
    DirectX::XMFLOAT4 diffuseColor;   // rgb = env diffuse, w = 0
    DirectX::XMFLOAT4 ambientColor;   // rgb = env ambient, w = 0
    DirectX::XMFLOAT4 backlightColor; // rgb = env backlight, w = 0
    DirectX::XMFLOAT4 waterColor;     // rgb = env water/sea color, w = 0
    DirectX::XMFLOAT4 skyGradBottom;  // rgb = env sky horizon color, w = 0
    DirectX::XMFLOAT4 skyGradTop;     // rgb = env sky top color, w = hasSkyEnvMap
    DirectX::XMFLOAT4 waterTexFlags;  // x = hasBumpBig, y = hasBumpSmall, z = hasIceTex, w = hasIceBump
    DirectX::XMFLOAT4 waterExtra;     // x = waterReflectionBlend, y = waterSpecFactor, z = bumpStrength, w = waterType
};

struct StbLodSlot {
    uint8_t optimizedBandRemap = 0;
    int32_t fileBlockPos = 0;
    int32_t fileBlockSize = 0;
    int32_t offsetIntoFileBlock = 0;
};

struct StbTreeNode {
    uint16_t mapX = 0;
    uint16_t mapY = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    uint8_t firstBand = 0;
    uint8_t firstNonSplitBand = 0;
    uint8_t lastBand = 0;
    int32_t childBlockPos = 0;
    int32_t childBlockSize = 0;
    int32_t childOffset = 0;
    DirectX::XMFLOAT3 bmin = { 0, 0, 0 }; // DX11 Y-up
    DirectX::XMFLOAT3 bmax = { 0, 0, 0 }; // DX11 Y-up
    std::vector<StbLodSlot> lods;

    bool childrenLoaded = false;
    std::unique_ptr<StbTreeNode> left;
    std::unique_ptr<StbTreeNode> right;
};

struct StbMapEntry {
    std::string canonicalName;
    int32_t bankFileIndex = -1;
    int32_t mapWidth = 0;
    int32_t mapHeight = 0;
    int32_t worldX = 0;
    int32_t worldY = 0;
    uint32_t entryOffset = 0;
    uint32_t entrySize = 0;
    int32_t patchTreePos = 0;
    int32_t patchTreeSize = 0;
    DirectX::XMFLOAT3 bmin = { 0, 0, 0 }; // DX11 Y-up
    DirectX::XMFLOAT3 bmax = { 0, 0, 0 }; // DX11 Y-up
    int wldMapIndex = -1;                 // Matched index in WldFile::maps (-1 if unmatched)

    bool rootLoaded = false;
    std::unique_ptr<StbTreeNode> root;
};

struct StbCachedPatch {
    uint64_t key = 0;
    uint64_t lastUsedFrame = 0;
    uint16_t patchW = 0;
    uint16_t patchH = 0;
    uint8_t lodBand = 0;
    bool valid = false;

    ID3D11Buffer* vb = nullptr;
    ID3D11Buffer* ib = nullptr; // nullptr if using sharedBand1IB
    bool usesSharedIB = false;
    uint32_t indexCount = 0;
    ID3D11Texture2D* tex = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;

    // Optional background water subpatch
    ID3D11Buffer* waterVB = nullptr;
    ID3D11Buffer* waterIB = nullptr;
    uint32_t waterIndexCount = 0;
    int32_t waterType = 0;

    void Release() {
        if (vb) { vb->Release(); vb = nullptr; }
        if (ib && !usesSharedIB) { ib->Release(); }
        ib = nullptr;
        usesSharedIB = false;
        indexCount = 0;
        if (srv) { srv->Release(); srv = nullptr; }
        if (tex) { tex->Release(); tex = nullptr; }
        if (waterVB) { waterVB->Release(); waterVB = nullptr; }
        if (waterIB) { waterIB->Release(); waterIB = nullptr; }
        waterIndexCount = 0;
        valid = false;
    }
};

class StbWorldRenderer {
public:
    bool enabled = true;
    int maxCachedPatches = 2400;
    int maxLoadsPerFrame = 24;

    ~StbWorldRenderer() {
        Shutdown();
    }

    bool IsOpen() const { return stbOpen_ && !maps_.empty(); }
    const std::string& GetStbPath() const { return stbPath_; }
    const std::string& GetLastError() const { return lastError_; }
    size_t GetMapCount() const { return maps_.size(); }
    uint32_t GetVisibleMapCount() const { return visibleMapsLastFrame_; }
    uint32_t GetDrawnPatchCount() const { return drawnPatchesLastFrame_; }
    uint32_t GetDrawnTriCount() const { return drawnTrisLastFrame_; }
    uint32_t GetCachedPatchCount() const { return static_cast<uint32_t>(patchCache_.size()); }

    bool GetWorldBounds(DirectX::XMFLOAT3& outMin, DirectX::XMFLOAT3& outMax) const {
        if (maps_.empty()) return false;
        outMin = worldMin_;
        outMax = worldMax_;
        return true;
    }

    const std::vector<StbMapEntry>& GetMaps() const { return maps_; }

    void Close() {
        ClearPatchCache();
        maps_.clear();
        suppressedWldMaps_.clear();
        suppressedCoordKeys_.clear();
        movedSuppressedCoordKeys_.clear();
        if (stbFile_.is_open()) stbFile_.close();
        stbOpen_ = false;
        stbPath_.clear();
        visibleMapsLastFrame_ = 0;
        drawnPatchesLastFrame_ = 0;
        drawnTrisLastFrame_ = 0;
        warmupFrames_ = 0;
    }

    void Shutdown() {
        Close();
        for (auto& kv : sharedGridIBs_) {
            if (kv.second.ib) kv.second.ib->Release();
        }
        sharedGridIBs_.clear();
        if (vs_) { vs_->Release(); vs_ = nullptr; }
        if (ps_) { ps_->Release(); ps_ = nullptr; }
        if (waterVS_) { waterVS_->Release(); waterVS_ = nullptr; }
        if (waterPS_) { waterPS_->Release(); waterPS_ = nullptr; }
        if (layout_) { layout_->Release(); layout_ = nullptr; }
        if (waterLayout_) { waterLayout_->Release(); waterLayout_ = nullptr; }
        if (cb_) { cb_->Release(); cb_ = nullptr; }
        if (sampler_) { sampler_->Release(); sampler_ = nullptr; }
        if (wrapSampler_) { wrapSampler_->Release(); wrapSampler_ = nullptr; }
        if (rsSolid_) { rsSolid_->Release(); rsSolid_ = nullptr; }
        if (rsWire_) { rsWire_->Release(); rsWire_ = nullptr; }
        if (dsSolid_) { dsSolid_->Release(); dsSolid_ = nullptr; }
        if (dsWater_) { dsWater_->Release(); dsWater_ = nullptr; }
        if (blendWater_) { blendWater_->Release(); blendWater_ = nullptr; }
        if (fallbackSRV_) { fallbackSRV_->Release(); fallbackSRV_ = nullptr; }
        if (fallbackTex_) { fallbackTex_->Release(); fallbackTex_ = nullptr; }
        shadersReady_ = false;
    }

    void ClearPatchCache() {
        for (auto& kv : patchCache_) {
            kv.second.Release();
        }
        patchCache_.clear();
    }

    static std::string FindStbForWld(const std::string& wldPath) {
        namespace fs = std::filesystem;
        if (wldPath.empty()) return {};
        try {
            fs::path wp(wldPath);
            fs::path dir = wp.parent_path();
            std::string stem = wp.stem().string();
            std::vector<fs::path> candidates = {
                dir / (stem + "_RT.stb"),
                dir / (stem + "_rt.stb"),
                dir / (stem + ".stb"),
                dir / (stem + "_RT.STB"),
                dir / (stem + ".STB")
            };
            for (const auto& c : candidates) {
                if (fs::exists(c) && fs::is_regular_file(c)) {
                    return c.string();
                }
            }
            // Case-insensitive directory scan fallback
            std::string wantRT = ToLower(stem + "_rt.stb");
            std::string wantBase = ToLower(stem + ".stb");
            std::string foundBase;
            if (fs::exists(dir) && fs::is_directory(dir)) {
                for (const auto& entry : fs::directory_iterator(dir)) {
                    if (!entry.is_regular_file()) continue;
                    std::string fn = ToLower(entry.path().filename().string());
                    if (fn == wantRT) return entry.path().string();
                    if (fn == wantBase) foundBase = entry.path().string();
                }
            }
            if (!foundBase.empty()) return foundBase;
        } catch (...) {}
        return {};
    }

    bool OpenForWld(const std::string& wldPath, const WldWorld& wld) {
        std::string stbPath = FindStbForWld(wldPath);
        if (stbPath.empty()) {
            Close();
            lastError_ = "No matching .stb file found next to .wld.";
            return false;
        }
        return Open(stbPath, wld);
    }

    bool Open(const std::string& stbPath, const WldWorld& wld) {
        Close();
        lastError_.clear();

        stbFile_.open(stbPath, std::ios::binary);
        if (!stbFile_.is_open()) {
            lastError_ = "Failed to open STB: " + stbPath;
            return false;
        }

        // 1. Parse BBBB archive header (32 bytes)
        uint32_t magic = 0, v1 = 0, v2 = 0, v3 = 0, alignment = 0, count1 = 0, entryCount = 0, tableOffset = 0;
        stbFile_.read(reinterpret_cast<char*>(&magic), 4);
        stbFile_.read(reinterpret_cast<char*>(&v1), 4);
        stbFile_.read(reinterpret_cast<char*>(&v2), 4);
        stbFile_.read(reinterpret_cast<char*>(&v3), 4);
        stbFile_.read(reinterpret_cast<char*>(&alignment), 4);
        stbFile_.read(reinterpret_cast<char*>(&count1), 4);
        stbFile_.read(reinterpret_cast<char*>(&entryCount), 4);
        stbFile_.read(reinterpret_cast<char*>(&tableOffset), 4);
        if (!stbFile_ || magic != 0x42424242u || entryCount == 0 || entryCount > 100000) {
            lastError_ = "Invalid BBBB archive header in " + stbPath;
            Close();
            return false;
        }

        struct BbbEntryMeta {
            uint32_t id = 0;
            uint32_t type = 0;
            uint32_t size = 0;
            uint32_t offset = 0;
            std::string name;
            std::vector<uint8_t> extra;
        };

        std::vector<BbbEntryMeta> bbbEntries;
        bbbEntries.reserve(entryCount);
        std::unordered_map<uint32_t, size_t> idToEntry;
        int commonHeaderIdx = -1;

        stbFile_.seekg(tableOffset, std::ios::beg);
        uint32_t devHdr[3] = { 0, 0, 0 };
        stbFile_.read(reinterpret_cast<char*>(devHdr), 12);

        for (uint32_t i = 0; i < entryCount; ++i) {
            uint32_t entryMagic = 0;
            stbFile_.read(reinterpret_cast<char*>(&entryMagic), 4);
            if (!stbFile_ || entryMagic != 42u) break;

            BbbEntryMeta e;
            uint32_t crc = 0, nameLen = 0, devId = 0, devType = 0, devNameLen = 0, extraSize = 0;
            stbFile_.read(reinterpret_cast<char*>(&e.id), 4);
            stbFile_.read(reinterpret_cast<char*>(&e.type), 4);
            stbFile_.read(reinterpret_cast<char*>(&e.size), 4);
            stbFile_.read(reinterpret_cast<char*>(&e.offset), 4);
            stbFile_.read(reinterpret_cast<char*>(&crc), 4);
            stbFile_.read(reinterpret_cast<char*>(&nameLen), 4);
            if (nameLen > 0 && nameLen < 4096) {
                e.name.resize(nameLen);
                stbFile_.read(&e.name[0], nameLen);
                while (!e.name.empty() && e.name.back() == '\0') e.name.pop_back();
            } else if (nameLen >= 4096) {
                break;
            }
            stbFile_.read(reinterpret_cast<char*>(&devId), 4);
            stbFile_.read(reinterpret_cast<char*>(&devType), 4);
            stbFile_.read(reinterpret_cast<char*>(&devNameLen), 4);
            if (devNameLen > 0 && devNameLen < 4096) {
                stbFile_.seekg(devNameLen, std::ios::cur);
            } else if (devNameLen >= 4096) {
                break;
            }
            stbFile_.read(reinterpret_cast<char*>(&extraSize), 4);
            if (extraSize > 0 && extraSize < 16 * 1024 * 1024) {
                e.extra.resize(extraSize);
                stbFile_.read(reinterpret_cast<char*>(e.extra.data()), extraSize);
            } else if (extraSize >= 16 * 1024 * 1024) {
                break;
            }

            if (e.name == "__STATIC_MAP_COMMON_HEADER__") {
                commonHeaderIdx = static_cast<int>(bbbEntries.size());
            }
            idToEntry[e.id] = bbbEntries.size();
            bbbEntries.push_back(std::move(e));
        }

        // Helper to parse StaticMapInfoBlock (92 bytes) + MapFileHeader (20 bytes)
        auto parseMapInfo = [&](const uint8_t* buf, size_t bufSize, size_t infoOff, const std::string& name, const BbbEntryMeta* fallbackEntry) {
            if (infoOff + 92 > bufSize) return;
            StbMapEntry m;
            m.canonicalName = name;
            std::memcpy(&m.bankFileIndex, buf + infoOff + 4, 4);
            std::memcpy(&m.mapWidth, buf + infoOff + 12, 4);
            std::memcpy(&m.mapHeight, buf + infoOff + 16, 4);
            std::memcpy(&m.worldX, buf + infoOff + 20, 4);
            std::memcpy(&m.worldY, buf + infoOff + 24, 4);
            int32_t landscapePtr = 0;
            std::memcpy(&landscapePtr, buf + infoOff + 32, 4);

            float fb[6] = {};
            std::memcpy(fb, buf + infoOff + 64, 24);
            // Fable Z-up (minX, minY, minZ, maxX, maxY, maxZ) -> DX11 Y-up
            m.bmin = { fb[0], fb[2], fb[1] };
            m.bmax = { fb[3], fb[5], fb[4] };
            if (m.bmax.x <= m.bmin.x || m.bmax.z <= m.bmin.z) {
                m.bmin = { static_cast<float>(m.worldX), -50.0f, static_cast<float>(m.worldY) };
                m.bmax = { static_cast<float>(m.worldX + m.mapWidth), 250.0f, static_cast<float>(m.worldY + m.mapHeight) };
            }

            if (landscapePtr >= 0 && static_cast<size_t>(landscapePtr) + 20 <= bufSize) {
                std::memcpy(&m.patchTreePos, buf + landscapePtr + 12, 4);
                std::memcpy(&m.patchTreeSize, buf + landscapePtr + 16, 4);
            }

            const BbbEntryMeta* targetEntry = fallbackEntry;
            if (!targetEntry) {
                auto it = idToEntry.find(static_cast<uint32_t>(m.bankFileIndex));
                if (it != idToEntry.end()) targetEntry = &bbbEntries[it->second];
            }
            if (!targetEntry || m.patchTreeSize <= 0) return;

            m.entryOffset = targetEntry->offset;
            m.entrySize = targetEntry->size;
            if (m.canonicalName.empty()) m.canonicalName = targetEntry->name;

            maps_.push_back(std::move(m));
        };

        // 2. Parse retail __STATIC_MAP_COMMON_HEADER__ or fallback to per-entry extra blocks
        if (commonHeaderIdx >= 0) {
            const auto& ch = bbbEntries[commonHeaderIdx];
            if (ch.size >= 4 && ch.size < 64 * 1024 * 1024) {
                std::vector<uint8_t> commonPayload(ch.size);
                stbFile_.seekg(ch.offset, std::ios::beg);
                stbFile_.read(reinterpret_cast<char*>(commonPayload.data()), ch.size);
                if (stbFile_) {
                    uint32_t numMaps = 0;
                    std::memcpy(&numMaps, commonPayload.data(), 4);
                    size_t cursor = 4;
                    for (uint32_t i = 0; i < numMaps && cursor < commonPayload.size(); ++i) {
                        size_t nameStart = cursor;
                        while (cursor < commonPayload.size() && commonPayload[cursor] != 0) ++cursor;
                        std::string cname(reinterpret_cast<const char*>(commonPayload.data() + nameStart), cursor - nameStart);
                        if (cursor < commonPayload.size()) ++cursor; // null terminator
                        if (cursor + 4 > commonPayload.size()) break;
                        int32_t subheaderPtr = 0;
                        std::memcpy(&subheaderPtr, commonPayload.data() + cursor, 4);
                        cursor += 4;
                        if (subheaderPtr >= 0) {
                            parseMapInfo(commonPayload.data(), commonPayload.size(), static_cast<size_t>(subheaderPtr), cname, nullptr);
                        }
                    }
                }
            }
        } else {
            for (const auto& e : bbbEntries) {
                if (e.extra.size() >= 112) {
                    parseMapInfo(e.extra.data(), e.extra.size(), 0, e.name, &e);
                }
            }
        }

        if (maps_.empty()) {
            lastError_ = "No static terrain maps found in " + stbPath;
            Close();
            return false;
        }

        // 3. Match STB maps to WldFile::maps & compute total world bounds
        worldMin_ = {  1e9f,  1e9f,  1e9f };
        worldMax_ = { -1e9f, -1e9f, -1e9f };

        std::unordered_map<uint64_t, int> coordToWld;
        std::unordered_map<std::string, int> nameToWld;
        for (size_t i = 0; i < wld.maps.size(); ++i) {
            const auto& wm = wld.maps[i];
            coordToWld[MakeCoordKey(wm.mapX, wm.mapY)] = static_cast<int>(i);
            nameToWld[ToLower(wm.shortName)] = static_cast<int>(i);
        }

        for (auto& m : maps_) {
            worldMin_.x = (std::min)(worldMin_.x, m.bmin.x);
            worldMin_.y = (std::min)(worldMin_.y, m.bmin.y);
            worldMin_.z = (std::min)(worldMin_.z, m.bmin.z);
            worldMax_.x = (std::max)(worldMax_.x, m.bmax.x);
            worldMax_.y = (std::max)(worldMax_.y, m.bmax.y);
            worldMax_.z = (std::max)(worldMax_.z, m.bmax.z);

            auto itC = coordToWld.find(MakeCoordKey(m.worldX, m.worldY));
            if (itC != coordToWld.end()) {
                m.wldMapIndex = itC->second;
            } else {
                // Fallback: match by basename of canonicalName
                std::string base = m.canonicalName;
                size_t slash = base.find_last_of("\\/");
                if (slash != std::string::npos) base = base.substr(slash + 1);
                size_t dot = base.find_last_of('.');
                if (dot != std::string::npos) base = base.substr(0, dot);
                auto itN = nameToWld.find(ToLower(base));
                if (itN != nameToWld.end()) m.wldMapIndex = itN->second;
            }
        }

        stbPath_ = stbPath;
        stbOpen_ = true;
        warmupFrames_ = 45; // Burst-load initial backdrop quickly on first frames
        return true;
    }

    void SetSuppressedMaps(const std::unordered_set<int>& wldMapIndices, const WldWorld& wld) {
        suppressedWldMaps_ = wldMapIndices;
        suppressedCoordKeys_.clear();
        for (int idx : wldMapIndices) {
            if (idx >= 0 && idx < static_cast<int>(wld.maps.size())) {
                suppressedCoordKeys_.insert(MakeCoordKey(wld.maps[idx].mapX, wld.maps[idx].mapY));
            }
        }
    }

    void SuppressStbCoordUntilRecompile(int x, int y) {
        movedSuppressedCoordKeys_.insert(MakeCoordKey(x, y));
    }

    void ClearMovedSuppressedCoords() {
        movedSuppressedCoordKeys_.clear();
    }

    void ClearSuppressedMaps() {
        suppressedWldMaps_.clear();
        suppressedCoordKeys_.clear();
    }

    void SetAllowedMapsFilter(bool restrictOnly, const std::unordered_set<int>& allowedWldMaps) {
        restrictToAllowedMaps_ = restrictOnly;
        allowedWldMaps_ = allowedWldMaps;
    }

    bool IsMapSuppressed(const StbMapEntry& m) const {
        if (m.wldMapIndex >= 0 && suppressedWldMaps_.count(m.wldMapIndex)) return true;
        uint64_t ck = MakeCoordKey(m.worldX, m.worldY);
        if (suppressedCoordKeys_.count(ck)) return true;
        if (movedSuppressedCoordKeys_.count(ck)) return true;
        if (restrictToAllowedMaps_) {
            if (m.wldMapIndex < 0 || !allowedWldMaps_.count(m.wldMapIndex)) return true;
        }
        return false;
    }

    // Raycast against non-suppressed STB map AABBs so user can click/select any backdrop map in 3D
    int RayPickStbMap(const DirectX::XMFLOAT3& rayOrigin, const DirectX::XMFLOAT3& rayDir,
                      float& outDist, DirectX::XMFLOAT3& outHitPos) const {
        if (!stbOpen_ || !enabled) return -1;
        int bestWldIdx = -1;
        float bestT = 1e30f;

        for (const auto& m : maps_) {
            if (m.wldMapIndex < 0 || IsMapSuppressed(m)) continue;
            float tNear = 0.0f;
            if (RayIntersectsAABB(rayOrigin, rayDir, m.bmin, m.bmax, tNear)) {
                if (tNear >= 0.0f && tNear < bestT) {
                    bestT = tNear;
                    bestWldIdx = m.wldMapIndex;
                }
            }
        }
        if (bestWldIdx >= 0) {
            outDist = bestT;
            outHitPos = {
                rayOrigin.x + rayDir.x * bestT,
                rayOrigin.y + rayDir.y * bestT,
                rayOrigin.z + rayDir.z * bestT
            };
        }
        return bestWldIdx;
    }

    // Traverse visible STB maps, stream needed LOD patches, and draw solid STB terrain
    void RenderTerrain(
        const DirectX::XMMATRIX& vpTransposed,
        const DirectX::XMFLOAT3& camPos,
        const DirectX::XMFLOAT3& camForward,
        const EvaluatedEnvironment& env,
        const FrustumCuller& frustum,
        bool enableFrustumCulling,
        float lodDistanceScale,
        int shadingMode,
        bool showWireframe,
        bool wireframeOnly,
        float animTime,
        bool shadowsActive = true
    ) {
        visibleMapsLastFrame_ = 0;
        drawnPatchesLastFrame_ = 0;
        drawnTrisLastFrame_ = 0;
        frameDrawList_.clear();

        if (!stbOpen_ || !enabled || maps_.empty()) return;
        if (!EnsureShaders()) return;

        ++frameCounter_;
        int budget = (warmupFrames_ > 0) ? 96 : maxLoadsPerFrame;
        if (warmupFrames_ > 0) --warmupFrames_;
        int loadsThisFrame = 0;
        float lodScale = (std::max)(0.25f, lodDistanceScale);

        for (size_t mi = 0; mi < maps_.size(); ++mi) {
            auto& m = maps_[mi];
            if (IsMapSuppressed(m)) continue;
            if (enableFrustumCulling && !frustum.TestAABB(m.bmin, m.bmax)) continue;

            if (!m.rootLoaded) {
                LoadMapRootNode(m);
            }
            if (!m.root) continue;

            ++visibleMapsLastFrame_;
            TraverseNode(static_cast<uint32_t>(mi), m, *m.root, camPos, frustum, enableFrustumCulling, lodScale, loadsThisFrame, budget);
        }

        if (patchCache_.size() > static_cast<size_t>(maxCachedPatches)) {
            EvictLRU();
        }

        if (frameDrawList_.empty()) return;

        auto uploadCB = [&](float modeFlag) {
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                auto* cb = reinterpret_cast<StbCB*>(mapped.pData);
                cb->viewProj = vpTransposed;
                cb->lightDir = { env.activeLightDir.x, env.activeLightDir.y, env.activeLightDir.z, modeFlag };
                cb->camPos = { camPos.x, camPos.y, camPos.z, animTime };
                // Match retail Fable CEngineLandscapePatch::SetEnableFadedShadowFactor(true) beyond shadow range
                float fadedMult = shadowsActive ? env.fadedShadowFactor : 1.0f;
                cb->camForward = { camForward.x, camForward.y, camForward.z, fadedMult };
                cb->fogColor = { env.fogColor.x, env.fogColor.y, env.fogColor.z, env.fogAlpha };
                cb->fogParams = { env.fogStartZ, env.fogEndZ, env.waterAlphaFactor, 0.0f };
                cb->diffuseColor = { env.diffuseColor.x, env.diffuseColor.y, env.diffuseColor.z, 0.0f };
                cb->ambientColor = { env.ambientColor.x, env.ambientColor.y, env.ambientColor.z, 0.0f };
                cb->backlightColor = { env.backlightColor.x, env.backlightColor.y, env.backlightColor.z, 0.0f };
                cb->waterColor = { env.waterColor.x, env.waterColor.y, env.waterColor.z, 0.0f };
                cb->skyGradBottom = { env.skyGradBottom.x, env.skyGradBottom.y, env.skyGradBottom.z, 0.0f };
                g_pd3dDeviceContext->Unmap(cb_, 0);
            }
        };

        g_pd3dDeviceContext->IASetInputLayout(layout_);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
        g_pd3dDeviceContext->PSSetShader(ps_, nullptr, 0);
        g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &sampler_);
        g_pd3dDeviceContext->OMSetDepthStencilState(dsSolid_, 0);
        g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);

        auto drawAll = [&](bool countStats) {
            UINT stride = sizeof(StbTerrainVertex);
            UINT offset = 0;
            for (const StbCachedPatch* p : frameDrawList_) {
                if (!p || !p->vb || !p->ib || p->indexCount == 0) continue;
                ID3D11ShaderResourceView* srv = p->srv ? p->srv : fallbackSRV_;
                g_pd3dDeviceContext->PSSetShaderResources(0, 1, &srv);
                g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &p->vb, &stride, &offset);
                g_pd3dDeviceContext->IASetIndexBuffer(p->ib, DXGI_FORMAT_R16_UINT, 0);
                g_pd3dDeviceContext->DrawIndexed(p->indexCount, 0, 0);
                if (countStats) {
                    ++drawnPatchesLastFrame_;
                    drawnTrisLastFrame_ += p->indexCount / 3;
                }
            }
        };

        if (!wireframeOnly) {
            float modeFlag = (shadingMode == 3) ? 1.0f : 0.0f;
            uploadCB(modeFlag);
            g_pd3dDeviceContext->RSSetState(rsSolid_);
            drawAll(true);
        }
        if (showWireframe || wireframeOnly) {
            uploadCB(2.0f);
            g_pd3dDeviceContext->RSSetState(rsWire_);
            drawAll(wireframeOnly);
        }

        ID3D11ShaderResourceView* nullSRV = nullptr;
        g_pd3dDeviceContext->PSSetShaderResources(0, 1, &nullSRV);
    }

    // Draw background water subpatches collected during RenderTerrain
    // Uses the exact same dual-bump waves, SkyEnvMap hemisphere reflection, tintBlend,
    // sun specular, ice shader, and fog formula as foreground WaterRenderer so seams disappear.
    void RenderWater(
        const DirectX::XMMATRIX& vpTransposed,
        const DirectX::XMFLOAT3& camPos,
        const DirectX::XMFLOAT3& camForward,
        const EvaluatedEnvironment& env,
        TerrainAssets* assets,
        ID3D11ShaderResourceView* skyEnvMapSRV,
        float bumpStrength,
        float animTime,
        bool shadowsActive = true
    ) {
        if (!stbOpen_ || !enabled || frameDrawList_.empty() || !shadersReady_) return;

        bool anyWater = false;
        for (const StbCachedPatch* p : frameDrawList_) {
            if (p && p->waterVB && p->waterIB && p->waterIndexCount > 0) {
                anyWater = true;
                break;
            }
        }
        if (!anyWater) return;

        ID3D11ShaderResourceView* bumpBigSRV = assets ? assets->GetOrCreateStandaloneTextureSRV(env.waterBumpBigTex) : nullptr;
        ID3D11ShaderResourceView* bumpSmallSRV = assets ? assets->GetOrCreateStandaloneTextureSRV(env.waterBumpSmallTex) : nullptr;
        if (!bumpBigSRV && assets) bumpBigSRV = assets->GetOrCreateStandaloneTextureSRV(env.waterBumpTex);
        if (!bumpSmallSRV) bumpSmallSRV = bumpBigSRV;
        ID3D11ShaderResourceView* iceSRV = assets ? assets->GetOrCreateStandaloneTextureSRV(env.iceTex) : nullptr;
        ID3D11ShaderResourceView* iceBumpSRV = assets ? assets->GetOrCreateStandaloneTextureSRV(env.iceBumpTex) : nullptr;

        g_pd3dDeviceContext->IASetInputLayout(waterLayout_);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->VSSetShader(waterVS_, nullptr, 0);
        g_pd3dDeviceContext->PSSetShader(waterPS_, nullptr, 0);
        g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
        ID3D11SamplerState* samplers[2] = { sampler_, wrapSampler_ };
        g_pd3dDeviceContext->PSSetSamplers(0, 2, samplers);
        ID3D11ShaderResourceView* srvs[5] = { bumpBigSRV, bumpSmallSRV, skyEnvMapSRV, iceSRV, iceBumpSRV };
        g_pd3dDeviceContext->PSSetShaderResources(1, 5, srvs);
        g_pd3dDeviceContext->RSSetState(rsSolid_);
        // Depth write ON prevents overlapping STB patch boundaries from double-blending and causing seams
        g_pd3dDeviceContext->OMSetDepthStencilState(dsSolid_, 0);
        float blendFactor[4] = { 0, 0, 0, 0 };
        g_pd3dDeviceContext->OMSetBlendState(blendWater_, blendFactor, 0xFFFFFFFF);

        int lastWaterType = -1;
        UINT stride = sizeof(StbWaterVertex);
        UINT offset = 0;

        for (const StbCachedPatch* p : frameDrawList_) {
            if (!p || !p->waterVB || !p->waterIB || p->waterIndexCount == 0) continue;
            int wType = p->waterType;
            int isSea = (wType == 3 || wType == 4 || wType == 5) ? 1 : 0;
            if (wType != lastWaterType) {
                lastWaterType = wType;
                D3D11_MAPPED_SUBRESOURCE mapped = {};
                if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                    auto* cb = reinterpret_cast<StbCB*>(mapped.pData);
                    cb->viewProj = vpTransposed;
                    cb->lightDir = { env.activeLightDir.x, env.activeLightDir.y, env.activeLightDir.z, 0.0f };
                    cb->camPos = { camPos.x, camPos.y, camPos.z, animTime };
                    cb->camForward = { camForward.x, camForward.y, camForward.z, shadowsActive ? env.fadedShadowFactor : 1.0f };
                    cb->fogColor = { env.fogColor.x, env.fogColor.y, env.fogColor.z, env.fogAlpha };
                    cb->fogParams = { env.fogStartZ, env.fogEndZ, env.waterAlphaFactor, static_cast<float>(isSea) };
                    cb->diffuseColor = { env.diffuseColor.x, env.diffuseColor.y, env.diffuseColor.z, 0.0f };
                    cb->ambientColor = { env.ambientColor.x, env.ambientColor.y, env.ambientColor.z, 0.0f };
                    cb->backlightColor = { env.backlightColor.x, env.backlightColor.y, env.backlightColor.z, 0.0f };
                    const auto& wc = isSea ? env.seaColor : env.waterColor;
                    cb->waterColor = { wc.x, wc.y, wc.z, 0.0f };
                    cb->skyGradBottom = { env.skyGradBottom.x, env.skyGradBottom.y, env.skyGradBottom.z, 0.0f };
                    cb->skyGradTop = { env.skyGradTop.x, env.skyGradTop.y, env.skyGradTop.z, skyEnvMapSRV ? 1.0f : 0.0f };
                    cb->waterTexFlags = {
                        bumpBigSRV ? 1.0f : 0.0f,
                        bumpSmallSRV ? 1.0f : 0.0f,
                        iceSRV ? 1.0f : 0.0f,
                        iceBumpSRV ? 1.0f : 0.0f
                    };
                    cb->waterExtra = {
                        env.waterReflectionBlend,
                        env.waterSpecFactor,
                        bumpStrength,
                        static_cast<float>(wType)
                    };
                    g_pd3dDeviceContext->Unmap(cb_, 0);
                }
            }
            g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &p->waterVB, &stride, &offset);
            g_pd3dDeviceContext->IASetIndexBuffer(p->waterIB, DXGI_FORMAT_R16_UINT, 0);
            g_pd3dDeviceContext->DrawIndexed(p->waterIndexCount, 0, 0);
        }

        ID3D11ShaderResourceView* nullSRVs[5] = {};
        g_pd3dDeviceContext->PSSetShaderResources(1, 5, nullSRVs);
        g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        g_pd3dDeviceContext->OMSetDepthStencilState(dsSolid_, 0);
    }

private:
    struct SharedGridIB {
        ID3D11Buffer* ib = nullptr;
        uint32_t indexCount = 0;
    };

    std::ifstream stbFile_;
    bool stbOpen_ = false;
    std::string stbPath_;
    std::string lastError_;
    std::vector<StbMapEntry> maps_;
    DirectX::XMFLOAT3 worldMin_ = { 0, 0, 0 };
    DirectX::XMFLOAT3 worldMax_ = { 256, 64, 256 };

    std::unordered_set<int> suppressedWldMaps_;
    std::unordered_set<uint64_t> suppressedCoordKeys_;
    std::unordered_set<uint64_t> movedSuppressedCoordKeys_;
    bool restrictToAllowedMaps_ = false;
    std::unordered_set<int> allowedWldMaps_;

    std::unordered_map<uint64_t, StbCachedPatch> patchCache_;
    std::unordered_map<uint32_t, SharedGridIB> sharedGridIBs_;
    std::vector<const StbCachedPatch*> frameDrawList_;

    uint64_t frameCounter_ = 0;
    int warmupFrames_ = 0;
    uint32_t visibleMapsLastFrame_ = 0;
    uint32_t drawnPatchesLastFrame_ = 0;
    uint32_t drawnTrisLastFrame_ = 0;

    bool shadersReady_ = false;
    ID3D11VertexShader* vs_ = nullptr;
    ID3D11PixelShader* ps_ = nullptr;
    ID3D11VertexShader* waterVS_ = nullptr;
    ID3D11PixelShader* waterPS_ = nullptr;
    ID3D11InputLayout* layout_ = nullptr;
    ID3D11InputLayout* waterLayout_ = nullptr;
    ID3D11Buffer* cb_ = nullptr;
    ID3D11SamplerState* sampler_ = nullptr;
    ID3D11SamplerState* wrapSampler_ = nullptr;
    ID3D11RasterizerState* rsSolid_ = nullptr;
    ID3D11RasterizerState* rsWire_ = nullptr;
    ID3D11DepthStencilState* dsSolid_ = nullptr;
    ID3D11DepthStencilState* dsWater_ = nullptr;
    ID3D11BlendState* blendWater_ = nullptr;
    ID3D11Texture2D* fallbackTex_ = nullptr;
    ID3D11ShaderResourceView* fallbackSRV_ = nullptr;

    static std::string ToLower(std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }

    static uint64_t MakeCoordKey(int x, int y) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint64_t>(static_cast<uint32_t>(y));
    }

    static bool RayIntersectsAABB(
        const DirectX::XMFLOAT3& orig, const DirectX::XMFLOAT3& dir,
        const DirectX::XMFLOAT3& bmin, const DirectX::XMFLOAT3& bmax,
        float& outTNear
    ) {
        float tmin = -1e30f;
        float tmax =  1e30f;
        auto slab = [&](float o, float d, float mn, float mx) -> bool {
            if (std::abs(d) < 1e-7f) return (o >= mn && o <= mx);
            float inv = 1.0f / d;
            float t0 = (mn - o) * inv;
            float t1 = (mx - o) * inv;
            if (t0 > t1) std::swap(t0, t1);
            if (t0 > tmin) tmin = t0;
            if (t1 < tmax) tmax = t1;
            return tmin <= tmax;
        };
        if (!slab(orig.x, dir.x, bmin.x, bmax.x)) return false;
        if (!slab(orig.y, dir.y, bmin.y, bmax.y)) return false;
        if (!slab(orig.z, dir.z, bmin.z, bmax.z)) return false;
        if (tmax < 0.0f) return false;
        outTNear = (tmin >= 0.0f) ? tmin : 0.0f;
        return true;
    }

    static bool ParseTreeNode(const uint8_t* data, size_t size, size_t& pos, StbTreeNode& out) {
        if (pos + 47 > size) return false;
        const uint8_t* p = data + pos;
        std::memcpy(&out.mapX, p + 0, 2);
        std::memcpy(&out.mapY, p + 2, 2);
        std::memcpy(&out.width, p + 4, 2);
        std::memcpy(&out.height, p + 6, 2);
        out.firstBand = p[8];
        out.firstNonSplitBand = p[9];
        out.lastBand = p[10];
        std::memcpy(&out.childBlockPos, p + 11, 4);
        std::memcpy(&out.childBlockSize, p + 15, 4);
        std::memcpy(&out.childOffset, p + 19, 4);

        float fb[6] = {};
        std::memcpy(fb, p + 23, 24);
        out.bmin = { fb[0], fb[2], fb[1] };
        out.bmax = { fb[3], fb[5], fb[4] };
        pos += 47;

        size_t count = (out.firstNonSplitBand < 8 && out.lastBand >= out.firstNonSplitBand)
                           ? static_cast<size_t>(out.lastBand - out.firstNonSplitBand + 1)
                           : 0;
        if (pos + count * 13 > size) return false;
        out.lods.resize(count);
        for (size_t i = 0; i < count; ++i) {
            const uint8_t* lp = data + pos;
            out.lods[i].optimizedBandRemap = lp[0];
            std::memcpy(&out.lods[i].fileBlockPos, lp + 1, 4);
            std::memcpy(&out.lods[i].fileBlockSize, lp + 5, 4);
            std::memcpy(&out.lods[i].offsetIntoFileBlock, lp + 9, 4);
            pos += 13;
        }
        return true;
    }

    void LoadMapRootNode(StbMapEntry& m) {
        m.rootLoaded = true;
        if (m.patchTreePos < 0 || m.patchTreeSize < 47 || m.patchTreeSize > 1024 * 1024) return;

        std::vector<uint8_t> buf(static_cast<size_t>(m.patchTreeSize));
        stbFile_.clear();
        stbFile_.seekg(static_cast<std::streamoff>(m.entryOffset) + m.patchTreePos, std::ios::beg);
        stbFile_.read(reinterpret_cast<char*>(buf.data()), m.patchTreeSize);
        if (!stbFile_) return;

        auto root = std::make_unique<StbTreeNode>();
        size_t pos = 0;
        if (ParseTreeNode(buf.data(), buf.size(), pos, *root)) {
            m.root = std::move(root);
        }
    }

    void LoadNodeChildren(const StbMapEntry& m, StbTreeNode& node) {
        node.childrenLoaded = true;
        if (node.childBlockPos < 0 || node.childBlockSize < 94 || node.childBlockSize > 1024 * 1024) return;
        if (node.childOffset < 0 || node.childOffset >= node.childBlockSize) return;

        std::vector<uint8_t> buf(static_cast<size_t>(node.childBlockSize));
        stbFile_.clear();
        stbFile_.seekg(static_cast<std::streamoff>(m.entryOffset) + node.childBlockPos, std::ios::beg);
        stbFile_.read(reinterpret_cast<char*>(buf.data()), node.childBlockSize);
        if (!stbFile_) return;

        size_t pos = static_cast<size_t>(node.childOffset);
        auto left = std::make_unique<StbTreeNode>();
        auto right = std::make_unique<StbTreeNode>();
        if (ParseTreeNode(buf.data(), buf.size(), pos, *left) &&
            ParseTreeNode(buf.data(), buf.size(), pos, *right)) {
            node.left = std::move(left);
            node.right = std::move(right);
        }
    }

    static uint8_t ChooseDesiredBand(const DirectX::XMFLOAT3& camPos, const DirectX::XMFLOAT3& bmin, const DirectX::XMFLOAT3& bmax, float lodScale) {
        float cx = std::clamp(camPos.x, bmin.x, bmax.x);
        float cy = std::clamp(camPos.y, bmin.y, bmax.y);
        float cz = std::clamp(camPos.z, bmin.z, bmax.z);
        float dx = camPos.x - cx;
        float dy = camPos.y - cy;
        float dz = camPos.z - cz;
        float d = std::sqrt(dx * dx + dy * dy + dz * dz) / lodScale;

        if (d < 85.0f)   return 1;
        if (d < 170.0f)  return 2;
        if (d < 340.0f)  return 3;
        if (d < 680.0f)  return 4;
        if (d < 1360.0f) return 5;
        if (d < 2720.0f) return 6;
        return 7;
    }

    void TraverseNode(
        uint32_t mapIdx,
        const StbMapEntry& m,
        StbTreeNode& node,
        const DirectX::XMFLOAT3& camPos,
        const FrustumCuller& frustum,
        bool enableFrustumCulling,
        float lodScale,
        int& loadsThisFrame,
        int maxLoads
    ) {
        if (enableFrustumCulling && !frustum.TestAABB(node.bmin, node.bmax)) return;

        uint8_t desired = ChooseDesiredBand(camPos, node.bmin, node.bmax, lodScale);

        // Non-power-of-two map roots have firstBand=8, firstNonSplitBand=8, lastBand=8 (lods empty)
        // and MUST always descend into their left/right child subtrees!
        if ((node.firstNonSplitBand >= 8 || node.lods.empty() || desired < node.firstNonSplitBand) &&
            node.childBlockSize > 0) {
            if (!node.childrenLoaded) {
                LoadNodeChildren(m, node);
            }
            if (node.left && node.right) {
                TraverseNode(mapIdx, m, *node.left, camPos, frustum, enableFrustumCulling, lodScale, loadsThisFrame, maxLoads);
                TraverseNode(mapIdx, m, *node.right, camPos, frustum, enableFrustumCulling, lodScale, loadsThisFrame, maxLoads);
                return;
            }
        }

        if (node.lods.empty()) return;
        if (desired < node.firstBand) desired = node.firstBand;
        if (desired > node.lastBand) desired = node.lastBand;

        int slotIdx = static_cast<int>(desired) - static_cast<int>(node.firstNonSplitBand);
        slotIdx = std::clamp(slotIdx, 0, static_cast<int>(node.lods.size()) - 1);

        // Resolve optimizedBandRemap if present and pointing to a valid slot
        const StbLodSlot* slot = &node.lods[slotIdx];
        if (slot->fileBlockSize <= 0 && slot->optimizedBandRemap >= node.firstNonSplitBand) {
            int remapped = static_cast<int>(slot->optimizedBandRemap) - static_cast<int>(node.firstNonSplitBand);
            if (remapped >= 0 && remapped < static_cast<int>(node.lods.size()) && node.lods[remapped].fileBlockSize > 0) {
                slot = &node.lods[remapped];
            }
        }
        if (slot->fileBlockSize <= 0) {
            // Fallback: pick nearest valid slot in this node
            for (const auto& s : node.lods) {
                if (s.fileBlockSize > 0) { slot = &s; break; }
            }
        }
        if (slot->fileBlockSize <= 0) return;

        uint64_t absPos = static_cast<uint64_t>(m.entryOffset) +
                          static_cast<uint64_t>(static_cast<uint32_t>(slot->fileBlockPos)) +
                          static_cast<uint64_t>(static_cast<uint32_t>(slot->offsetIntoFileBlock));
        uint64_t key = (static_cast<uint64_t>(mapIdx) << 44) ^ (absPos * 0x9E3779B97F4A7C15ULL);

        auto it = patchCache_.find(key);
        if (it != patchCache_.end()) {
            it->second.lastUsedFrame = frameCounter_;
            if (it->second.valid) {
                frameDrawList_.push_back(&it->second);
            }
            return;
        }

        if (loadsThisFrame < maxLoads) {
            ++loadsThisFrame;
            StbCachedPatch patch;
            patch.key = key;
            patch.lastUsedFrame = frameCounter_;
            LoadPatchFromStb(m, *slot, patch);
            auto res = patchCache_.emplace(key, std::move(patch));
            if (res.first->second.valid) {
                frameDrawList_.push_back(&res.first->second);
            }
        }
    }

    void EvictLRU() {
        size_t target = static_cast<size_t>((std::max)(64, maxCachedPatches * 3 / 4));
        if (patchCache_.size() <= target) return;

        std::vector<std::pair<uint64_t, uint64_t>> ages;
        ages.reserve(patchCache_.size());
        for (const auto& kv : patchCache_) {
            if (kv.second.lastUsedFrame < frameCounter_) {
                ages.push_back({ kv.second.lastUsedFrame, kv.first });
            }
        }
        std::sort(ages.begin(), ages.end());
        size_t toRemove = (patchCache_.size() > target) ? (patchCache_.size() - target) : 0;
        for (size_t i = 0; i < toRemove && i < ages.size(); ++i) {
            auto it = patchCache_.find(ages[i].second);
            if (it != patchCache_.end()) {
                it->second.Release();
                patchCache_.erase(it);
            }
        }
    }

    // Exact match to BuildSharedIndexBufferGenerationTables (0x123fd80) for lodBand == 1
    static void BuildBand1TriList(uint16_t width, uint16_t height, std::vector<uint16_t>& triList) {
        triList.clear();
        if (width == 0 || height == 0 || width > 16 || height > 16) return;

        static constexpr int ofs_table_x[2][2][3] = {
            {{0, 1, 1}, {0, 0, 1}},
            {{0, 1, 0}, {1, 0, 1}}
        };
        static constexpr int ofs_table_y[2][2][3] = {
            {{0, 0, 1}, {0, 1, 1}},
            {{0, 0, 1}, {0, 1, 1}}
        };

        std::vector<int> vertex_id(17 * 17, -1);
        triList.reserve(static_cast<size_t>(width) * height * 6);
        int vertex_count = 0;

        for (int x = 0; x < width; ++x) {
            for (int y = 0; y < height; ++y) {
                int odd_square = (x ^ y) & 1;
                for (int poly = 0; poly < 2; ++poly) {
                    int idx0 = 17 * (x + ofs_table_x[odd_square][poly][0]) + (y + ofs_table_y[odd_square][poly][0]);
                    int v16 = vertex_id[idx0];
                    if (v16 < 0) v16 = vertex_id[idx0] = vertex_count++;

                    int idx1 = 17 * (x + ofs_table_x[odd_square][poly][1]) + (y + ofs_table_y[odd_square][poly][1]);
                    int v18 = vertex_id[idx1];
                    if (v18 < 0) v18 = vertex_id[idx1] = vertex_count++;

                    int idx2 = 17 * (x + ofs_table_x[odd_square][poly][2]) + (y + ofs_table_y[odd_square][poly][2]);
                    int v22 = vertex_id[idx2];
                    if (v22 < 0) v22 = vertex_id[idx2] = vertex_count++;

                    if (poly == 1) {
                        triList.push_back(static_cast<uint16_t>(v16));
                        triList.push_back(static_cast<uint16_t>(v18));
                        triList.push_back(static_cast<uint16_t>(v22));
                    } else {
                        triList.push_back(static_cast<uint16_t>(v18));
                        triList.push_back(static_cast<uint16_t>(v16));
                        triList.push_back(static_cast<uint16_t>(v22));
                    }
                }
            }
        }
    }

    static DirectX::XMFLOAT3 UnpackNormal(uint32_t packed) {
        int32_t ix = static_cast<int32_t>(packed << 21) >> 21;
        int32_t iy = static_cast<int32_t>(packed << 10) >> 21;
        int32_t iz = static_cast<int32_t>(packed) >> 22;
        float fx = static_cast<float>(ix) / 1023.0f;
        float fy = static_cast<float>(iy) / 1023.0f;
        float fz = static_cast<float>(iz) / 511.0f;
        // Fable Z-up -> DX11 Y-up
        float len = std::sqrt(fx * fx + fy * fy + fz * fz);
        if (len > 1e-5f) return { fx / len, fz / len, fy / len };
        return { 0.0f, 1.0f, 0.0f };
    }

    void LoadPatchFromStb(const StbMapEntry& m, const StbLodSlot& slot, StbCachedPatch& out) {
        if (!g_pd3dDevice || slot.fileBlockPos < 0 || slot.fileBlockSize <= 8 || slot.offsetIntoFileBlock < 0) return;

        std::streamoff frameOffset = static_cast<std::streamoff>(m.entryOffset) +
                                     static_cast<std::streamoff>(slot.fileBlockPos) +
                                     static_cast<std::streamoff>(slot.offsetIntoFileBlock);
        stbFile_.clear();
        stbFile_.seekg(frameOffset, std::ios::beg);

        uint32_t uLen = 0, cLen = 0;
        stbFile_.read(reinterpret_cast<char*>(&uLen), 4);
        stbFile_.read(reinterpret_cast<char*>(&cLen), 4);
        if (!stbFile_ || uLen < 17 || uLen > 8 * 1024 * 1024 || cLen == 0 || cLen > 8 * 1024 * 1024) return;

        std::vector<uint8_t> comp(cLen);
        stbFile_.read(reinterpret_cast<char*>(comp.data()), cLen);
        if (!stbFile_) return;

        std::vector<uint8_t> payload(uLen);
        size_t outLen = uLen;
        if (albion::lzo1x::decompress(comp.data(), comp.size(), payload.data(), &outLen) != albion::lzo1x::Status::Ok) {
            return;
        }
        payload.resize(outLen);
        if (payload.size() < 10) return;

        size_t pos = 0;
        uint16_t patchW = 0, patchH = 0, mapX = 0, mapY = 0;
        std::memcpy(&patchW, payload.data() + 0, 2);
        std::memcpy(&patchH, payload.data() + 2, 2);
        std::memcpy(&mapX, payload.data() + 4, 2);
        std::memcpy(&mapY, payload.data() + 6, 2);
        uint8_t isWaterOnly = payload[8];
        uint8_t lodBand = payload[9];
        pos = 10;

        out.patchW = patchW;
        out.patchH = patchH;
        out.lodBand = lodBand;

        if (!isWaterOnly) {
            if (pos + 7 > payload.size()) return;
            uint16_t polyCount = 0, vertCount = 0;
            std::memcpy(&polyCount, payload.data() + pos + 0, 2);
            std::memcpy(&vertCount, payload.data() + pos + 2, 2);
            // uint8_t tw = payload[pos + 4];
            // uint8_t th = payload[pos + 5];
            uint8_t isCompressed = payload[pos + 6];
            pos += 7;

            // Parse 19-byte DXT1/uncompressed texture stream header
            if (pos + 19 > payload.size()) return;
            uint16_t texW = 0, texH = 0;
            std::memcpy(&texW, payload.data() + pos + 0, 2);
            std::memcpy(&texH, payload.data() + pos + 2, 2);
            uint8_t numMips = payload[pos + 4];
            if (numMips == 0) numMips = 1;
            pos += 19;

            if (texW > 0 && texH > 0 && texW <= 2048 && texH <= 2048) {
                std::vector<D3D11_SUBRESOURCE_DATA> subData;
                subData.reserve(numMips);
                int cw = texW, ch = texH;
                bool texOk = true;
                int actualMips = 0;

                for (int mip = 0; mip < numMips; ++mip) {
                    size_t pitch = 0, mipBytes = 0;
                    if (isCompressed) {
                        size_t bw = static_cast<size_t>((std::max)(1, (cw + 3) / 4));
                        size_t bh = static_cast<size_t>((std::max)(1, (ch + 3) / 4));
                        pitch = bw * 8;
                        mipBytes = bw * bh * 8;
                    } else {
                        pitch = static_cast<size_t>(cw) * 4;
                        mipBytes = static_cast<size_t>(cw) * static_cast<size_t>(ch) * 4;
                    }
                    if (pos + mipBytes > payload.size()) {
                        texOk = false;
                        break;
                    }
                    D3D11_SUBRESOURCE_DATA sd = {};
                    sd.pSysMem = payload.data() + pos;
                    sd.SysMemPitch = static_cast<UINT>(pitch);
                    subData.push_back(sd);
                    pos += mipBytes;
                    ++actualMips;
                    cw = (std::max)(1, cw / 2);
                    ch = (std::max)(1, ch / 2);
                }

                if (texOk && actualMips > 0) {
                    D3D11_TEXTURE2D_DESC td = {};
                    td.Width = texW;
                    td.Height = texH;
                    td.MipLevels = static_cast<UINT>(actualMips);
                    td.ArraySize = 1;
                    td.Format = isCompressed ? DXGI_FORMAT_BC1_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
                    td.SampleDesc.Count = 1;
                    td.Usage = D3D11_USAGE_IMMUTABLE;
                    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                    if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&td, subData.data(), &out.tex))) {
                        g_pd3dDevice->CreateShaderResourceView(out.tex, nullptr, &out.srv);
                    }
                } else {
                    return;
                }
            }

            // Vertex Buffer (16 bytes/vert, range-compressed)
            if (pos + 4 > payload.size()) return;
            int32_t vbLen = 0;
            std::memcpy(&vbLen, payload.data() + pos, 4);
            pos += 4;
            if (vbLen < 0 || pos + static_cast<size_t>(vbLen) > payload.size()) return;

            std::vector<uint8_t> rawVB(static_cast<size_t>(vertCount) * 16);
            if (!egostb::RangeCompressor::decompress(payload.data() + pos, static_cast<size_t>(vbLen), rawVB.data(), static_cast<int>(vertCount), 16)) {
                return;
            }
            pos += static_cast<size_t>(vbLen);

            std::vector<StbTerrainVertex> verts;
            if (rawVB.size() >= static_cast<size_t>(vertCount) * 16 && vertCount > 0) {
                verts.resize(vertCount);
                for (uint16_t i = 0; i < vertCount; ++i) {
                    const uint8_t* vp = rawVB.data() + static_cast<size_t>(i) * 16;
                    uint16_t vx = 0, vy = 0, vu = 0, vv = 0;
                    float vz = 0.0f;
                    uint32_t vnorm = 0;
                    std::memcpy(&vx, vp + 0, 2);
                    std::memcpy(&vy, vp + 2, 2);
                    std::memcpy(&vz, vp + 4, 4);
                    std::memcpy(&vnorm, vp + 8, 4);
                    std::memcpy(&vu, vp + 12, 2);
                    std::memcpy(&vv, vp + 14, 2);

                    verts[i].pos = { static_cast<float>(vx), vz, static_cast<float>(vy) };
                    verts[i].normal = UnpackNormal(vnorm);
                    verts[i].uv = { static_cast<float>(vu) / 255.0f, static_cast<float>(vv) / 255.0f };
                }
            }

            // Index Buffer + 4-edge downward border skirts to seal LOD T-junctions & inter-map seams
            std::vector<uint16_t> indices;
            if (lodBand == 1) {
                BuildBand1TriList(patchW, patchH, indices);
            } else if (polyCount > 0) {
                if (pos + 4 > payload.size()) return;
                int32_t ibLen = 0;
                std::memcpy(&ibLen, payload.data() + pos, 4);
                pos += 4;
                if (ibLen < 0 || pos + static_cast<size_t>(ibLen) > payload.size()) return;

                std::vector<uint8_t> rawIB(static_cast<size_t>(polyCount) * 6);
                if (!egostb::RangeCompressor::decompress(
                        payload.data() + pos, static_cast<size_t>(ibLen),
                        rawIB.data(), static_cast<int>(polyCount) * 3, 2)) {
                    return;
                }
                pos += static_cast<size_t>(ibLen);

                indices.resize(static_cast<size_t>(polyCount) * 3);
                std::memcpy(indices.data(), rawIB.data(), indices.size() * sizeof(uint16_t));
            }

            if (!verts.empty() && !indices.empty()) {
                // Append 4-edge downward skirts (-5m) along exact patch boundary edges
                const float minWX = static_cast<float>(m.worldX + mapX);
                const float maxWX = static_cast<float>(m.worldX + mapX + patchW);
                const float minWY = static_cast<float>(m.worldY + mapY);
                const float maxWY = static_cast<float>(m.worldY + mapY + patchH);

                std::vector<std::pair<float, uint16_t>> edges[4]; // 0:West, 1:East, 2:South, 3:North
                for (uint16_t vi = 0; vi < static_cast<uint16_t>(verts.size()); ++vi) {
                    float px = verts[vi].pos.x;
                    float pz = verts[vi].pos.z;
                    if (std::fabs(px - minWX) < 0.01f) edges[0].push_back({ pz, vi });
                    if (std::fabs(px - maxWX) < 0.01f) edges[1].push_back({ pz, vi });
                    if (std::fabs(pz - minWY) < 0.01f) edges[2].push_back({ px, vi });
                    if (std::fabs(pz - maxWY) < 0.01f) edges[3].push_back({ px, vi });
                }

                for (int e = 0; e < 4; ++e) {
                    auto& ev = edges[e];
                    if (ev.size() < 2) continue;
                    std::sort(ev.begin(), ev.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                    // Guard against uint16_t overflow
                    if (verts.size() + ev.size() >= 65500) continue;
                    uint16_t skirtBase = static_cast<uint16_t>(verts.size());
                    for (const auto& item : ev) {
                        StbTerrainVertex sv = verts[item.second];
                        sv.pos.y -= 5.0f;
                        verts.push_back(sv);
                    }
                    for (size_t k = 0; k + 1 < ev.size(); ++k) {
                        uint16_t t0 = ev[k].second;
                        uint16_t t1 = ev[k + 1].second;
                        uint16_t b0 = static_cast<uint16_t>(skirtBase + k);
                        uint16_t b1 = static_cast<uint16_t>(skirtBase + k + 1);
                        indices.push_back(t0); indices.push_back(b0); indices.push_back(t1);
                        indices.push_back(t1); indices.push_back(b0); indices.push_back(b1);
                    }
                }

                D3D11_BUFFER_DESC vbd = {};
                vbd.ByteWidth = static_cast<UINT>(verts.size() * sizeof(StbTerrainVertex));
                vbd.Usage = D3D11_USAGE_IMMUTABLE;
                vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                D3D11_SUBRESOURCE_DATA vinit = { verts.data(), 0, 0 };
                if (FAILED(g_pd3dDevice->CreateBuffer(&vbd, &vinit, &out.vb))) return;

                D3D11_BUFFER_DESC ibd = {};
                ibd.ByteWidth = static_cast<UINT>(indices.size() * sizeof(uint16_t));
                ibd.Usage = D3D11_USAGE_IMMUTABLE;
                ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
                D3D11_SUBRESOURCE_DATA iinit = { indices.data(), 0, 0 };
                if (SUCCEEDED(g_pd3dDevice->CreateBuffer(&ibd, &iinit, &out.ib))) {
                    out.indexCount = static_cast<uint32_t>(indices.size());
                    out.usesSharedIB = false;
                }
            }
        }

        // Skip 4 edge strips to reach optional background water subpatch
        bool stripsOk = true;
        for (int s = 0; s < 4 && stripsOk; ++s) {
            if (pos + 5 > payload.size()) { stripsOk = false; break; }
            pos += 5;
            for (int a = 0; a < 4; ++a) {
                if (pos + 4 > payload.size()) { stripsOk = false; break; }
                int32_t cnt = 0;
                std::memcpy(&cnt, payload.data() + pos, 4);
                pos += 4;
                if (cnt > 0) {
                    if (pos + 4 > payload.size()) { stripsOk = false; break; }
                    int32_t clen = 0;
                    std::memcpy(&clen, payload.data() + pos, 4);
                    pos += 4;
                    if (clen < 0 || pos + static_cast<size_t>(clen) > payload.size()) { stripsOk = false; break; }
                    pos += static_cast<size_t>(clen);
                }
            }
        }

        // Optional CEngineWaterBackgroundSubPatch
        if (stripsOk && pos < payload.size() && payload[pos] == 1) {
            ++pos;
            if (pos + 16 <= payload.size()) {
                uint16_t wVertCount = 0, wPolyCount = 0;
                int32_t wType = 0, wStride = 0, compVbLen = 0;
                std::memcpy(&wVertCount, payload.data() + pos + 0, 2);
                std::memcpy(&wPolyCount, payload.data() + pos + 2, 2);
                std::memcpy(&wType, payload.data() + pos + 4, 4);
                std::memcpy(&wStride, payload.data() + pos + 8, 4);
                std::memcpy(&compVbLen, payload.data() + pos + 12, 4);
                pos += 16;

                if (wVertCount > 0 && wPolyCount > 0 && (wStride == 12 || wStride == 56) &&
                    compVbLen > 0 && pos + static_cast<size_t>(compVbLen) <= payload.size()) {
                    std::vector<uint8_t> rawWVB(static_cast<size_t>(wVertCount) * static_cast<size_t>(wStride));
                    if (egostb::RangeCompressor::decompress(
                            payload.data() + pos, static_cast<size_t>(compVbLen),
                            rawWVB.data(), static_cast<int>(wVertCount), wStride)) {
                        pos += static_cast<size_t>(compVbLen);

                        if (pos + 4 <= payload.size()) {
                            int32_t compIbLen = 0;
                            std::memcpy(&compIbLen, payload.data() + pos, 4);
                            pos += 4;
                            if (compIbLen > 0 && pos + static_cast<size_t>(compIbLen) <= payload.size()) {
                                std::vector<uint8_t> rawWIB(static_cast<size_t>(wPolyCount) * 6);
                                if (egostb::RangeCompressor::decompress(
                                        payload.data() + pos, static_cast<size_t>(compIbLen),
                                        rawWIB.data(), static_cast<int>(wPolyCount) * 3, 2)) {
                                    std::vector<StbWaterVertex> wverts(wVertCount);
                                    for (uint16_t i = 0; i < wVertCount; ++i) {
                                        const uint8_t* wp = rawWVB.data() + static_cast<size_t>(i) * wStride;
                                        if (wStride == 12) {
                                            float x = 0, y = 0, z = 0;
                                            std::memcpy(&x, wp + 0, 4);
                                            std::memcpy(&y, wp + 4, 4);
                                            std::memcpy(&z, wp + 8, 4);
                                            wverts[i].pos = { x, z, y };
                                        } else {
                                            int16_t x = 0, y = 0;
                                            float z = 0;
                                            std::memcpy(&x, wp + 0, 2);
                                            std::memcpy(&y, wp + 2, 2);
                                            std::memcpy(&z, wp + 4, 4);
                                            wverts[i].pos = { static_cast<float>(x), z, static_cast<float>(y) };
                                        }
                                    }

                                    D3D11_BUFFER_DESC wvbd = {};
                                    wvbd.ByteWidth = static_cast<UINT>(wverts.size() * sizeof(StbWaterVertex));
                                    wvbd.Usage = D3D11_USAGE_IMMUTABLE;
                                    wvbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                                    D3D11_SUBRESOURCE_DATA wvinit = { wverts.data(), 0, 0 };

                                    D3D11_BUFFER_DESC wibd = {};
                                    wibd.ByteWidth = static_cast<UINT>(static_cast<size_t>(wPolyCount) * 6);
                                    wibd.Usage = D3D11_USAGE_IMMUTABLE;
                                    wibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
                                    D3D11_SUBRESOURCE_DATA wiinit = { rawWIB.data(), 0, 0 };

                                    if (SUCCEEDED(g_pd3dDevice->CreateBuffer(&wvbd, &wvinit, &out.waterVB)) &&
                                        SUCCEEDED(g_pd3dDevice->CreateBuffer(&wibd, &wiinit, &out.waterIB))) {
                                        out.waterIndexCount = static_cast<uint32_t>(wPolyCount) * 3;
                                        out.waterType = wType;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        out.valid = (out.vb != nullptr && out.ib != nullptr && out.indexCount > 0) ||
                    (out.waterVB != nullptr && out.waterIB != nullptr && out.waterIndexCount > 0);
    }

    bool EnsureShaders() {
        if (shadersReady_) return true;
        if (!g_pd3dDevice) return false;

        static const char* kStbShaderSrc = R"(
cbuffer StbCB : register(b0) {
    matrix viewProj;
    float4 lightDir;       // xyz = dir to light, w = modeFlag (0=tex, 1=clay, 2=wire)
    float4 camPos;         // xyz = cam pos, w = animTime
    float4 camForward;     // xyz = normalized camForward (View-Z fog), w = fadedShadowMult
    float4 fogColor;       // rgb = fog color, w = fogAlpha
    float4 fogParams;      // x = fogStartZ, y = fogEndZ, z = waterAlpha, w = isSea
    float4 diffuseColor;
    float4 ambientColor;
    float4 backlightColor;
    float4 waterColor;
    float4 skyGradBottom;
    float4 skyGradTop;     // rgb = sky top, w = hasSkyEnvMap
    float4 waterTexFlags;  // x = hasBumpBig, y = hasBumpSmall, z = hasIceTex, w = hasIceBump
    float4 waterExtra;     // x = waterReflectionBlend, y = waterSpecFactor, z = bumpStrength, w = waterType
};

Texture2D    patchTex     : register(t0);
Texture2D    bumpBigTex   : register(t1);
Texture2D    bumpSmallTex : register(t2);
Texture2D    skyEnvMap    : register(t3);
Texture2D    iceTex       : register(t4);
Texture2D    iceBumpTex   : register(t5);
SamplerState sampClamp    : register(s0);
SamplerState sampWrap     : register(s1);

struct VSIn {
    float3 pos    : POSITION;
    float3 normal : NORMAL;
    float2 uv     : TEXCOORD0;
};

struct PSIn {
    float4 pos    : SV_POSITION;
    float3 world  : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 uv     : TEXCOORD2;
};

PSIn VSMain(VSIn i) {
    PSIn o;
    o.pos    = mul(float4(i.pos, 1.0f), viewProj);
    o.world  = i.pos;
    o.normal = i.normal;
    o.uv     = i.uv;
    return o;
}

float4 PSMain(PSIn i) : SV_TARGET {
    if (lightDir.w > 1.5f) {
        return float4(0.85f, 0.72f, 0.30f, 1.0f);
    }

    float3 N = normalize(i.normal);
    float3 L = normalize(lightDir.xyz);
    float ndl = saturate(dot(N, L));
    float backNdl = saturate(dot(N, -L));
    float3 light = ambientColor.rgb + (diffuseColor.rgb * camForward.w) * (ndl * ndl) + backlightColor.rgb * backNdl;

    float3 albedo = (lightDir.w > 0.5f)
        ? float3(0.62f, 0.62f, 0.64f)
        : patchTex.Sample(sampClamp, i.uv).rgb;

    float3 lit = saturate(albedo * light * 2.0f);

    // Exact Fable view-space Z linear fog
    float viewZ = dot(i.world - camPos.xyz, camForward.xyz);
    float fogT = saturate((viewZ - fogParams.x) / max(1.0f, fogParams.y - fogParams.x)) * fogColor.w;
    lit = lerp(lit, fogColor.rgb, fogT);
    return float4(lit, 1.0f);
}

struct WaterVSIn {
    float3 pos : POSITION;
};

struct WaterPSIn {
    float4 pos   : SV_POSITION;
    float3 world : TEXCOORD0;
};

WaterPSIn WaterVSMain(WaterVSIn i) {
    WaterPSIn o;
    o.pos   = mul(float4(i.pos, 1.0f), viewProj);
    o.world = i.pos;
    return o;
}

float2 StbEnvDirToUV(float3 refl) {
    float upY = max(0.08f, refl.y);
    float projScale = 0.57735027f; // 1 / tan(60 deg)
    float2 ndc = float2(-refl.x, refl.z) * (projScale / upY);
    return float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f);
}

float2 StbSampleDualBump(float2 worldXZ, float span, float t) {
    if (waterTexFlags.x > 0.5f) {
        float2 uv0 = worldXZ * span + float2(t * 0.025f, t * 0.017f);
        float2 uv1 = worldXZ * (span * 1.45f) + float2(-t * 0.0125f, t * 0.021f);
        float2 b0 = bumpBigTex.Sample(sampWrap, uv0).rg;
        float2 b1 = (waterTexFlags.y > 0.5f) ? bumpSmallTex.Sample(sampWrap, uv1).rg : b0;
        return (b0 + b1) - 1.0f;
    }
    float rx = sin(worldXZ.x * 0.85f + t * 2.1f) * cos(worldXZ.y * 0.70f - t * 1.4f);
    float rz = cos(worldXZ.x * 0.65f - t * 1.6f) * sin(worldXZ.y * 0.90f + t * 1.9f);
    return float2(rx, rz) * 0.35f;
}

float3 StbSampleSkyReflect(float3 refl, float2 bumpOffset) {
    float3 grad = lerp(skyGradBottom.rgb, skyGradTop.rgb, saturate(refl.y * 0.85f + 0.15f));
    if (skyGradTop.w > 0.5f) {
        float2 uv = StbEnvDirToUV(refl) + bumpOffset;
        float3 envSample = skyEnvMap.Sample(sampClamp, clamp(uv, 0.01f, 0.99f)).rgb;
        float edge = max(abs(uv.x - 0.5f), abs(uv.y - 0.5f)) * 2.0f;
        float coneMask = 1.0f - smoothstep(0.82f, 1.02f, edge);
        return lerp(grad, envSample, coneMask);
    }
    return grad;
}

float3 StbApplyWaterFog(float3 col, float3 worldPos) {
    // Exact Fable view-space Z linear fog
    float viewZ = dot(worldPos - camPos.xyz, camForward.xyz);
    float fogSpan = max(1.0f, fogParams.y - fogParams.x);
    float fogT = saturate((viewZ - fogParams.x) / fogSpan) * fogColor.w;
    return lerp(col, fogColor.rgb, fogT);
}

float4 WaterPSMain(WaterPSIn i) : SV_TARGET {
    float t = camPos.w;
    float3 V = normalize(camPos.xyz - i.world);
    float3 L = normalize(lightDir.xyz);
    float wt = waterExtra.w;

    // Ice (waterType == 8)
    if (wt > 7.5f) {
        float3 N = float3(0.0f, 1.0f, 0.0f);
        if (waterTexFlags.w > 0.5f) {
            float2 ib = iceBumpTex.Sample(sampWrap, i.world.xz * 0.125f).rg * 2.0f - 1.0f;
            N = normalize(N + float3(ib.x, 0.0f, ib.y) * (0.18f * waterExtra.z));
        }
        float ndl = max(0.0f, dot(N, L));
        ndl = ndl * ndl;
        float backNdl = max(0.0f, -dot(N, L));
        float3 iceCol = (waterTexFlags.z > 0.5f)
            ? iceTex.Sample(sampWrap, i.world.xz * 0.125f).rgb
            : float3(0.70f, 0.84f, 0.94f);
        float3 litIce = saturate(iceCol * (ambientColor.rgb + (diffuseColor.rgb * camForward.w) * ndl + backlightColor.rgb * backNdl) * 2.0f);
        float3 refl = reflect(-V, N);
        float3 skyRefl = StbSampleSkyReflect(refl, float2(0.0f, 0.0f));
        float fresnel = saturate(0.15f + pow(1.0f - saturate(dot(N, V)), 3.0f) * 0.55f);
        float3 col = lerp(litIce, skyRefl, fresnel * 0.5f);
        col = StbApplyWaterFog(col, i.world);
        return float4(col, 0.92f);
    }

    bool isSea = (fogParams.w > 0.5f);
    float bumpSpan = isSea ? 0.10f : 0.15f;
    // Gently attenuate bump normal perturbation at extreme distances to prevent shimmering
    float dist = length(i.world - camPos.xyz);
    float distBumpScale = lerp(1.0f, 0.35f, saturate((dist - 120.0f) / 480.0f));
    float2 bumpXY = StbSampleDualBump(i.world.xz, bumpSpan, t) * ((isSea ? 0.14f : 0.16f) * waterExtra.z * distBumpScale);
    float3 N = normalize(float3(bumpXY.x, 1.0f, bumpXY.y));

    float3 refl = reflect(-V, N);
    float3 skyRefl = StbSampleSkyReflect(refl, bumpXY * 0.55f);

    // Exact match to foreground WaterRenderer tintBlend & reflection/color mix
    float tintBlend = saturate(waterExtra.x * 0.7f);
    float3 col = lerp(skyRefl, waterColor.rgb, tintBlend);

    // Sun specular highlight matching foreground water
    float3 H = normalize(L + V);
    float specPow = isSea ? 64.0f : 72.0f;
    float specAmt = isSea ? 0.45f : 0.55f;
    float spec = pow(saturate(dot(N, H)), specPow) * specAmt * waterExtra.y * distBumpScale;
    col += diffuseColor.rgb * spec;

    col = StbApplyWaterFog(col, i.world);
    float alpha = isSea ? 1.0f : clamp(0.94f * clamp(fogParams.z, 0.65f, 1.0f), 0.75f, 0.97f);
    return float4(col, alpha);
}
)";

        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        ID3DBlob* wvsBlob = nullptr;
        ID3DBlob* wpsBlob = nullptr;
        ID3DBlob* errBlob = nullptr;

        auto compile = [&](const char* entry, const char* target, ID3DBlob** out) -> bool {
            HRESULT hr = D3DCompile(kStbShaderSrc, std::strlen(kStbShaderSrc), nullptr, nullptr, nullptr,
                                    entry, target, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, out, &errBlob);
            if (FAILED(hr)) {
                if (errBlob) {
                    lastError_ = std::string(reinterpret_cast<const char*>(errBlob->GetBufferPointer()), errBlob->GetBufferSize());
                    errBlob->Release();
                    errBlob = nullptr;
                }
                return false;
            }
            if (errBlob) { errBlob->Release(); errBlob = nullptr; }
            return true;
        };

        if (!compile("VSMain", "vs_5_0", &vsBlob) ||
            !compile("PSMain", "ps_5_0", &psBlob) ||
            !compile("WaterVSMain", "vs_5_0", &wvsBlob) ||
            !compile("WaterPSMain", "ps_5_0", &wpsBlob)) {
            if (vsBlob) vsBlob->Release();
            if (psBlob) psBlob->Release();
            if (wvsBlob) wvsBlob->Release();
            if (wpsBlob) wpsBlob->Release();
            return false;
        }

        g_pd3dDevice->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs_);
        g_pd3dDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps_);
        g_pd3dDevice->CreateVertexShader(wvsBlob->GetBufferPointer(), wvsBlob->GetBufferSize(), nullptr, &waterVS_);
        g_pd3dDevice->CreatePixelShader(wpsBlob->GetBufferPointer(), wpsBlob->GetBufferSize(), nullptr, &waterPS_);

        D3D11_INPUT_ELEMENT_DESC ied[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        g_pd3dDevice->CreateInputLayout(ied, 3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout_);

        D3D11_INPUT_ELEMENT_DESC wied[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        g_pd3dDevice->CreateInputLayout(wied, 1, wvsBlob->GetBufferPointer(), wvsBlob->GetBufferSize(), &waterLayout_);

        vsBlob->Release();
        psBlob->Release();
        wvsBlob->Release();
        wpsBlob->Release();

        D3D11_BUFFER_DESC cbd = {};
        cbd.ByteWidth = sizeof(StbCB);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_pd3dDevice->CreateBuffer(&cbd, nullptr, &cb_);

        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_ANISOTROPIC;
        sd.MaxAnisotropy = 8;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        g_pd3dDevice->CreateSamplerState(&sd, &sampler_);

        sd.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        g_pd3dDevice->CreateSamplerState(&sd, &wrapSampler_);

        D3D11_RASTERIZER_DESC rsd = {};
        rsd.FillMode = D3D11_FILL_SOLID;
        rsd.CullMode = D3D11_CULL_NONE;
        rsd.DepthClipEnable = TRUE;
        g_pd3dDevice->CreateRasterizerState(&rsd, &rsSolid_);

        rsd.FillMode = D3D11_FILL_WIREFRAME;
        rsd.DepthBias = -10;
        rsd.SlopeScaledDepthBias = -1.0f;
        g_pd3dDevice->CreateRasterizerState(&rsd, &rsWire_);

        D3D11_DEPTH_STENCIL_DESC dsd = {};
        dsd.DepthEnable = TRUE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        dsd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &dsSolid_);

        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &dsWater_);

        D3D11_BLEND_DESC bd = {};
        bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        g_pd3dDevice->CreateBlendState(&bd, &blendWater_);

        // 1x1 neutral fallback texture
        uint32_t px = 0xFF5A6E4A;
        D3D11_TEXTURE2D_DESC ftd = {};
        ftd.Width = 1; ftd.Height = 1; ftd.MipLevels = 1; ftd.ArraySize = 1;
        ftd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        ftd.SampleDesc.Count = 1;
        ftd.Usage = D3D11_USAGE_IMMUTABLE;
        ftd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA finit = { &px, 4, 0 };
        if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&ftd, &finit, &fallbackTex_))) {
            g_pd3dDevice->CreateShaderResourceView(fallbackTex_, nullptr, &fallbackSRV_);
        }

        shadersReady_ = (vs_ && ps_ && waterVS_ && waterPS_ && layout_ && waterLayout_ && cb_);
        return shadersReady_;
    }
};

} // namespace WorldEditor
