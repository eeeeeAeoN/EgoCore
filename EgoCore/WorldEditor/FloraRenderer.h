#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <vector>
#include <string>
#include <array>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <mutex>
#include <set>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <cstdint>
#include "egostb/lev_reader.hpp"
#include "egostb/theme_manager.hpp"
#include "egostb/local_detail_manager.hpp"
#include "egostb/bank_resolver.hpp"
#include "egostb/normal_lut.hpp"
#include "../Meshes/MeshParser.h"
#include "TerrainAssets.h"
#include "EnvironmentSystem.h"
#include "FrustumCuller.h"
#include "DynamicLightTypes.h"
#include "FableShaderCommon.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

struct FloraMapInput {
    const egostb::LevData* lev = nullptr;
    const std::vector<uint8_t>* floraDensityMask = nullptr; // 0=erased, 1..127=thinned, 128=normal(1x), 129..255=densified(up to 3x)
    int maskWidth = 0;
    int worldX = 0;
    int worldY = 0;
    float baseX = 0.0f;
    float baseZ = 0.0f;
    float stepX = 1.0f;
    float stepZ = 1.0f;
};

struct FloraVertex {
    DirectX::XMFLOAT3 pos;
    DirectX::XMFLOAT3 norm;
    DirectX::XMFLOAT2 uv;
};

struct FloraInstanceGPU {
    DirectX::XMFLOAT4 row0;        // (m00, m01, m02, worldPos.x)
    DirectX::XMFLOAT4 row1;        // (m10, m11, m12, worldPos.y)
    DirectX::XMFLOAT4 row2;        // (m20, m21, m22, worldPos.z)
    DirectX::XMFLOAT4 terrainNorm; // xyz = Y-up ground normal, w = useGroundNormal (0 or 1)
    DirectX::XMFLOAT4 fadeWind;    // x = fadeStart, y = fadeEnd, z = windAmp, w = windSpeed
};

struct FloraCB {
    DirectX::XMMATRIX viewProj;
    DirectX::XMMATRIX lightViewProj;
    DirectX::XMFLOAT4 lightDir;       // xyz = dir to light, w = animTime
    DirectX::XMFLOAT4 camPos;         // xyz = camPos, w = distanceScale
    DirectX::XMFLOAT4 camForward;     // xyz = normalized camForward (View-Z fog), w = shadowTexelSize
    DirectX::XMFLOAT4 fogColor;       // rgb = fogColor, w = alphaRef (0..1)
    DirectX::XMFLOAT4 diffuseColor;   // rgb = env diffuse, w = fogStartZ
    DirectX::XMFLOAT4 ambientColor;   // rgb = env ambient, w = fogEndZ
    DirectX::XMFLOAT4 backlightColor; // rgb = env backlight, w = fogAlpha
    DirectX::XMFLOAT4 matParams;      // x = selfIllum, y = hasTex, z = windEnabled, w = shadowsEnabled
    DirectX::XMFLOAT4 shadowParams;   // x = shadowFactor, y = fadedShadowFactor, z = fadeStart, w = fadeEnd
    DirectX::XMFLOAT4 extraFlags;     // x = receivesLights (1 or 0), y/z/w = unused
};

class FloraRenderer {
public:
    static void ClearPlacementGridCache(const std::string& genName = "") {
        std::lock_guard<std::mutex> lock(GetPlacementGridMutex());
        if (genName.empty()) GetPlacementGridCache().clear();
        else GetPlacementGridCache().erase(genName);
    }

    bool windEnabled = true;

    ~FloraRenderer() {
        Shutdown();
    }

    void Shutdown() {
        ClearInstances();
        ClearMeshCache();
        if (vs_) { vs_->Release(); vs_ = nullptr; }
        if (ps_) { ps_->Release(); ps_ = nullptr; }
        if (psShadowAlpha_) { psShadowAlpha_->Release(); psShadowAlpha_ = nullptr; }
        if (layout_) { layout_->Release(); layout_ = nullptr; }
        if (cb_) { cb_->Release(); cb_ = nullptr; }
        if (sampler_) { sampler_->Release(); sampler_ = nullptr; }
        if (rs_) { rs_->Release(); rs_ = nullptr; }
        if (ds_) { ds_->Release(); ds_ = nullptr; }
        initialized_ = false;
    }

    void ClearInstances() {
        for (auto& g : groups_) {
            if (g.instanceVB) {
                g.instanceVB->Release();
                g.instanceVB = nullptr;
            }
        }
        groups_.clear();
        totalInstances_ = 0;
        visibleInstances_ = 0;
        culledInstances_ = 0;
        activeMeshNames_.clear();
    }

    void ClearMeshCache() {
        for (auto& kv : meshCache_) {
            if (kv.second.vb) kv.second.vb->Release();
            if (kv.second.ib) kv.second.ib->Release();
        }
        meshCache_.clear();
    }

    uint32_t GetTotalInstanceCount() const { return totalInstances_; }
    uint32_t GetVisibleInstanceCount() const { return visibleInstances_; }
    uint32_t GetCulledInstanceCount() const { return culledInstances_; }
    uint32_t GetUniqueMeshCount() const { return static_cast<uint32_t>(activeMeshNames_.size()); }
    uint32_t GetDrawGroupCount() const { return static_cast<uint32_t>(groups_.size()); }

    bool BuildForMaps(const std::vector<FloraMapInput>& maps, TerrainAssets* assets) {
        ClearInstances();
        if (!assets || !assets->localDetailLoaded || !assets->meshesLoaded) return false;
        if (maps.empty() || !g_pd3dDevice) return false;
        if (!EnsureInitialized()) return false;

        struct GroupKey {
            std::string meshName;
            std::string shadowMeshName;
            float alphaRef = 0.5f;
            uint8_t useGroundNormal = 1;
            uint8_t castShadows = 0;

            bool operator==(const GroupKey& o) const {
                return meshName == o.meshName &&
                       shadowMeshName == o.shadowMeshName &&
                       std::abs(alphaRef - o.alphaRef) < 0.002f &&
                       useGroundNormal == o.useGroundNormal &&
                       castShadows == o.castShadows;
            }
        };
        struct GroupKeyHash {
            size_t operator()(const GroupKey& k) const {
                size_t h = std::hash<std::string>{}(k.meshName);
                h ^= std::hash<std::string>{}(k.shadowMeshName) * 16777619u;
                h ^= static_cast<size_t>(std::lround(k.alphaRef * 255.0f)) * 2654435761u;
                h ^= static_cast<size_t>(k.useGroundNormal) << 24;
                h ^= static_cast<size_t>(k.castShadows) << 25;
                return h;
            }
        };

        std::unordered_map<GroupKey, std::vector<FloraInstanceGPU>, GroupKeyHash> grouped;
        const auto& disp = GetDisplacementTable();

        for (const auto& m : maps) {
            if (!m.lev || m.lev->cells.empty() || m.lev->width <= 0 || m.lev->height <= 0) continue;
            const auto& lev = *m.lev;

            auto builtPal = egostb::LocalDetailManager::instance().buildPaletteForLevel(lev);
            if (builtPal.generatorRuntimes.empty()) continue;

            // Build or fetch cached Poisson placement grids per generator
            std::unordered_map<std::string, std::vector<std::shared_ptr<PlacementGrid>>> genGrids;
            for (auto& kv : builtPal.generatorRuntimes) {
                if (!kv.second.layers.empty()) {
                    genGrids[kv.first] = GetOrBuildGeneratorGrids(kv.first, kv.second);
                }
            }

            std::vector<const egostb::LocalDetailGeneratorRuntime*> slotGenerators(lev.themePalette.size(), nullptr);
            std::vector<const std::vector<std::shared_ptr<PlacementGrid>>*> slotGridPtrs(lev.themePalette.size(), nullptr);
            for (size_t s = 0; s < lev.themePalette.size(); ++s) {
                const auto* eth = egostb::ThemeManager::instance().getTheme(lev.themePalette[s].name);
                if (eth && !eth->localDetailGeneratorDef.empty()) {
                    auto git = builtPal.generatorRuntimes.find(eth->localDetailGeneratorDef);
                    if (git != builtPal.generatorRuntimes.end()) {
                        slotGenerators[s] = &git->second;
                        auto pit = genGrids.find(eth->localDetailGeneratorDef);
                        if (pit != genGrids.end()) {
                            slotGridPtrs[s] = &pit->second;
                        }
                    }
                }
            }

            const int slotCount = static_cast<int>(slotGenerators.size());
            const int loopW = (lev.gridWidth > 0) ? lev.gridWidth : lev.width;
            const int loopH = (lev.gridHeight > 0) ? lev.gridHeight : lev.height;
            for (int cy = 0; cy < loopH; ++cy) {
                for (int cx = 0; cx < loopW; ++cx) {
                    const auto& cell = lev.getCell(cx, cy);
                    uint8_t b0 = cell.blends[0];
                    uint8_t b1 = cell.blends[1];
                    int b2i = 255 - static_cast<int>(b0) - static_cast<int>(b1);
                    uint8_t b2 = static_cast<uint8_t>(std::clamp(b2i, 0, 255));
                    uint8_t blends[3] = { b0, b1, b2 };

                    const egostb::LocalDetailGeneratorRuntime* themes[3] = { nullptr, nullptr, nullptr };
                    const std::vector<std::shared_ptr<PlacementGrid>>* themeGrids[3] = { nullptr, nullptr, nullptr };
                    for (int id = 0; id < 3; ++id) {
                        int tSlot = cell.themes[id];
                        if (tSlot >= 0 && tSlot < slotCount) {
                            themes[id] = slotGenerators[tSlot];
                            themeGrids[id] = slotGridPtrs[tSlot];
                        }
                    }
                    if (!themes[0] && !themes[1] && !themes[2]) continue;

                    int v8 = cx + m.worldX;
                    int world_y = cy + m.worldY;
                    int randomSeedIndex = 0;
                    int layerId = 0;
                    bool searchLayers = false;

                    do {
                        searchLayers = false;
                        int elementIndex = 0;
                        bool searchElements = false;
                        do {
                            int v19 = randomSeedIndex++;
                            searchElements = false;
                            float v22 = disp.get(v8, world_y, v19) * 255.0f;
                            int v28 = static_cast<int>(v22 - 0.5f);
                            if (v22 == static_cast<float>(v28 + 1.0f)) v28++;
                            int v11 = 0;
                            if (v28 > blends[0]) {
                                v11 = (v28 > blends[0] + blends[1]) ? 2 : 1;
                            }

                            const auto* chosenGen = themes[v11];
                            const auto* chosenGrids = themeGrids[v11];
                            if (chosenGen && chosenGrids &&
                                layerId < static_cast<int>(chosenGen->layers.size()) &&
                                layerId < static_cast<int>(chosenGrids->size())) {
                                const auto& layer = chosenGen->layers[layerId];
                                const auto& grid = (*chosenGrids)[layerId];
                                const auto& bucket = grid->cellElements[v8 & 0x1F][world_y & 0x1F];
                                if (elementIndex < static_cast<int>(bucket.size())) {
                                    const auto& element = bucket[elementIndex];
                                    int vRandSlot = randomSeedIndex++;
                                    float rPick = disp.get(v8, world_y, vRandSlot) * 32.0f;
                                    int slot = static_cast<int>(rPick - 0.5f);
                                    if (rPick == static_cast<float>(slot + 1.0f)) slot++;
                                    slot = std::clamp(slot, 0, 31);
                                    int objIdx = layer.objectSelectionTable[slot];

                                    if (objIdx >= 0 && objIdx < static_cast<int>(layer.objects.size())) {
                                        const auto& objDef = layer.objects[objIdx];
                                        if (objDef.themeBlendThreshold <= static_cast<float>(blends[v11]) / 255.0f &&
                                            !objDef.mesh.empty()) {
                                            int vRandScale = randomSeedIndex++;
                                            float rScale = disp.get(v8, world_y, vRandScale);
                                            float scaleVal = (rScale * 2.0f - 1.0f) * objDef.scaleRandomElement + objDef.scale;
                                            float scale = scaleVal * 0.01f;

                                            float px = static_cast<float>(v8) + element.x;
                                            float py = static_cast<float>(world_y) + element.y;

                                            // Seamless world-space ownership [worldX, worldX + width): eliminates the 0.5m-1.0m dead strip at map edges (#6)
                                            if (px >= static_cast<float>(m.worldX) && py >= static_cast<float>(m.worldY) &&
                                                px < static_cast<float>(m.worldX + lev.width) && py < static_cast<float>(m.worldY + lev.height)) {
                                                int cell_world_x = static_cast<int>(std::floor(px));
                                                int cell_world_y = static_cast<int>(std::floor(py));
                                                float localX = px - static_cast<float>(m.worldX);
                                                float localY = py - static_cast<float>(m.worldY);
                                                Vec3 norm = PeekInterpolatedWorldNormal(maps, m, px, py);

                                                int vRandSlope = randomSeedIndex++;
                                                float slopeRand = disp.get(v8, world_y, vRandSlope);
                                                int vRandAngle = randomSeedIndex++;
                                                float angleDisp = disp.get(v8, world_y, vRandAngle);

                                                // Exact vanilla FableWin AddObjectsFromLayerElement slope filter (engine_local_detail_cache.cpp:1169-1182 #4)
                                                float slopeRef = 1.0f;
                                                if (objDef.slopeFadeEnd > objDef.slopeFadeStart) {
                                                    slopeRef = (norm.z - objDef.slopeFadeStart) / (objDef.slopeFadeEnd - objDef.slopeFadeStart);
                                                    slopeRef = std::clamp(slopeRef, 0.0f, 1.0f);
                                                }

                                                float densityMult = 1.0f;
                                                if (m.floraDensityMask && !m.floraDensityMask->empty()) {
                                                    int lx = std::clamp(cell_world_x - m.worldX, 0, lev.width - 1);
                                                    int ly = std::clamp(cell_world_y - m.worldY, 0, lev.height - 1);
                                                    int mw = (m.maskWidth > 0) ? m.maskWidth : lev.width;
                                                    size_t mi = static_cast<size_t>(ly) * mw + lx;
                                                    if (mi < m.floraDensityMask->size()) {
                                                        uint8_t mv = (*m.floraDensityMask)[mi];
                                                        if (mv <= 128) densityMult = static_cast<float>(mv) / 128.0f;
                                                        else densityMult = 1.0f + (static_cast<float>(mv - 128) / 127.0f) * 2.0f;
                                                    }
                                                }
                                                if (densityMult < 1.0f) {
                                                    slopeRef *= densityMult;
                                                }

                                                int spawnCopies = 0;
                                                if (slopeRand < slopeRef && scale > 1e-6f) {
                                                    spawnCopies = 1;
                                                    if (densityMult > 1.0f) {
                                                        float extra = densityMult - 1.0f;
                                                        int whole = static_cast<int>(std::floor(extra));
                                                        float frac = extra - static_cast<float>(whole);
                                                        spawnCopies += whole;
                                                        if (disp.get(cx + 17, cy + 29, vRandSlope + 5) < frac) spawnCopies += 1;
                                                    }
                                                }

                                                for (int copyIdx = 0; copyIdx < spawnCopies; ++copyIdx) {
                                                    float cLocalX = localX;
                                                    float cLocalY = localY;
                                                    float cAngleDisp = angleDisp;
                                                    float cScale = scale;
                                                    if (copyIdx > 0) {
                                                        float jx = (disp.get(cx + copyIdx * 13, cy + copyIdx * 7, vRandSlope + 1) - 0.5f) * 0.85f;
                                                        float jy = (disp.get(cx + copyIdx * 19, cy + copyIdx * 11, vRandAngle + 2) - 0.5f) * 0.85f;
                                                        cLocalX = std::clamp(localX + jx, 0.0f, static_cast<float>(lev.width) - 0.01f);
                                                        cLocalY = std::clamp(localY + jy, 0.0f, static_cast<float>(lev.height) - 0.01f);
                                                        cAngleDisp = disp.get(cx + copyIdx * 23, cy + copyIdx * 31, vRandAngle + 3);
                                                        cScale = scale * (0.85f + 0.30f * disp.get(cx + copyIdx * 5, cy + copyIdx * 17, vRandSlope + 4));
                                                    }
                                                    float angle = cAngleDisp * 6.28318530718f;
                                                    float cosA = std::cos(angle);
                                                    float sinA = std::sin(angle);
                                                    float m0 = cosA * cScale, m1 = sinA * cScale, m2 = 0.0f;
                                                    float m3 = -sinA * cScale, m4 = cosA * cScale, m5 = 0.0f;
                                                    float m6 = 0.0f, m7 = 0.0f, m8 = cScale;

                                                    if (objDef.tiltToSlope) {
                                                        Vec3 zv = norm;
                                                        Vec3 xv = { zv.z, 0.0f, -zv.x };
                                                        float xLen = std::sqrt(xv.x * xv.x + xv.y * xv.y + xv.z * xv.z);
                                                        if (xLen > 1e-6f) { xv.x /= xLen; xv.y /= xLen; xv.z /= xLen; }
                                                        Vec3 yv = {
                                                            xv.z * zv.y - xv.y * zv.z,
                                                            zv.z * xv.x - zv.x * zv.z,
                                                            zv.x * xv.y - xv.y * zv.x
                                                        };
                                                        float yLen = std::sqrt(yv.x * yv.x + yv.y * yv.y + yv.z * yv.z);
                                                        if (yLen > 1e-6f) { yv.x /= yLen; yv.y /= yLen; yv.z /= yLen; }

                                                        float o0 = m0, o1 = m1, o2 = m2;
                                                        float o3 = m3, o4 = m4, o5 = m5;
                                                        float o6 = m6, o7 = m7, o8 = m8;
                                                        m0 = o3 * yv.x + o0 * xv.x;
                                                        m1 = o0 * xv.y + yv.y * o3;
                                                        m2 = o0 * xv.z + yv.z * o3;
                                                        m3 = xv.x * o1 + yv.x * o4;
                                                        m4 = xv.y * o1 + yv.y * o4;
                                                        m5 = xv.z * o1 + yv.z * o4;
                                                        m6 = zv.x * o8 + yv.x * o5 + xv.x * o2;
                                                        m7 = zv.y * o8 + xv.y * o2 + yv.y * o5;
                                                        m8 = o8 * zv.z + o5 * yv.z + o2 * xv.z;
                                                    }

                                                    int sX = static_cast<int>(std::floor(cLocalX));
                                                    int sY = static_cast<int>(std::floor(cLocalY));

                                                    float fx = std::clamp(cLocalX - static_cast<float>(sX), 0.0f, 1.0f);
                                                    float fy = std::clamp(cLocalY - static_cast<float>(sY), 0.0f, 1.0f);
                                                    int wsX = m.worldX + sX;
                                                    int wsY = m.worldY + sY;
                                                    float h00 = PeekWorldLandscapeHeight(maps, m, wsX, wsY);
                                                    float h10 = PeekWorldLandscapeHeight(maps, m, wsX + 1, wsY);
                                                    float h01 = PeekWorldLandscapeHeight(maps, m, wsX, wsY + 1);
                                                    float h11 = PeekWorldLandscapeHeight(maps, m, wsX + 1, wsY + 1);
                                                    float wz = (1.0f - fx) * (1.0f - fy) * h00
                                                             + fx * (1.0f - fy) * h10
                                                             + (1.0f - fx) * fy * h01
                                                             + fx * fy * h11;

                                                    float outX = m.baseX + cLocalX * m.stepX;
                                                    float outY = wz;
                                                    float outZ = m.baseZ + cLocalY * m.stepZ;

                                                    // Map Fable Z-up transform matrix onto Y-up vertices (lx, lz, ly)
                                                    FloraInstanceGPU inst;
                                                    inst.row0 = { m0, m6, m3, outX };
                                                    inst.row1 = { m2, m8, m5, outY };
                                                    inst.row2 = { m1, m7, m4, outZ };

                                                    bool useGroundNorm = (objDef.isRepeatedMesh || objDef.hasLandscapeNormalLighting);
                                                    inst.terrainNorm = { norm.x, norm.z, norm.y, useGroundNorm ? 1.0f : 0.0f };

                                                    float fEnd = (objDef.fadeEnd > 1.0f) ? objDef.fadeEnd : 36.0f;
                                                    float fStart = (objDef.fadeStart > 0.0f && objDef.fadeStart < fEnd) ? objDef.fadeStart : (fEnd * 0.8f);
                                                    float wAmp = objDef.hasWindSkew ? (0.04f + objDef.windSkewConstantFactor * 0.08f) : 0.0f;
                                                    float wSpd = objDef.hasWindSkew ? (0.4f + objDef.windSkewSpeedFactor + (slopeRand - 0.5f) * objDef.windSkewRandomFactor * 0.5f) : 0.0f;
                                                    inst.fadeWind = { fStart, fEnd, wAmp, wSpd };

                                                    int alphaInt = (objDef.alphaRef >= 0) ? (std::min)(objDef.alphaRef, 255) : (objDef.alphaIsBoolean ? 128 : 130);
                                                    GroupKey gk;
                                                    gk.meshName = objDef.mesh;
                                                    // Exact FableWin engine_local_detail_theme.cpp:694-706:
                                                    // Only non-repeated meshes cast shadows; prefer ShadowMesh if specified.
                                                    bool casts = (!objDef.isRepeatedMesh && objDef.castShadows);
                                                    gk.castShadows = casts ? 1 : 0;
                                                    gk.shadowMeshName = (casts && !objDef.shadowMesh.empty()) ? objDef.shadowMesh : "";
                                                    gk.alphaRef = static_cast<float>(alphaInt) / 255.0f;
                                                    gk.useGroundNormal = useGroundNorm ? 1 : 0;

                                                    grouped[gk].push_back(inst);
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            for (int tid = 0; tid < 3; ++tid) {
                                const auto* t = themes[tid];
                                const auto* gs = themeGrids[tid];
                                if (t && gs && layerId < static_cast<int>(t->layers.size()) && layerId < static_cast<int>(gs->size())) {
                                    searchLayers = true;
                                    int cnt = static_cast<int>((*gs)[layerId]->cellElements[v8 & 0x1F][world_y & 0x1F].size());
                                    if (elementIndex < cnt) {
                                        searchElements = true;
                                    }
                                }
                            }
                            ++elementIndex;
                        } while (searchElements);
                        ++layerId;
                    } while (searchLayers);
                }
            }
        }

        // Partition each (mesh, alphaRef) group into 32x32m spatial tiles for CPU frustum & distance culling
        for (auto& kv : grouped) {
            if (kv.second.empty()) continue;
            const GPUMeshResource* meshRes = GetOrCreateMesh(kv.first.meshName, assets);
            if (!meshRes || !meshRes->vb || !meshRes->ib || meshRes->submeshes.empty()) continue;

            std::unordered_map<uint64_t, std::vector<FloraInstanceGPU>> tileMap;
            for (const auto& inst : kv.second) {
                int tx = static_cast<int>(std::floor(inst.row0.w / 32.0f));
                int tz = static_cast<int>(std::floor(inst.row2.w / 32.0f));
                uint64_t tkey = (static_cast<uint64_t>(static_cast<uint32_t>(tx)) << 32) | static_cast<uint32_t>(tz);
                tileMap[tkey].push_back(inst);
            }

            std::vector<FloraInstanceGPU> ordered;
            ordered.reserve(kv.second.size());
            std::vector<FloraTileRange> tiles;
            tiles.reserve(tileMap.size());

            for (auto& tkv : tileMap) {
                const auto& vec = tkv.second;
                if (vec.empty()) continue;
                FloraTileRange tr;
                tr.startInstance = static_cast<UINT>(ordered.size());
                tr.instanceCount = static_cast<UINT>(vec.size());
                tr.bmin = {  1e9f,  1e9f,  1e9f };
                tr.bmax = { -1e9f, -1e9f, -1e9f };
                tr.maxFadeEnd = 0.0f;
                float xs[2] = { meshRes->localMin.x, meshRes->localMax.x };
                float ys[2] = { meshRes->localMin.y, meshRes->localMax.y };
                float zs[2] = { meshRes->localMin.z, meshRes->localMax.z };
                for (const auto& inst : vec) {
                    float pad = 0.5f + inst.fadeWind.z * 2.0f; // small wind-sway safety margin
                    for (int ix = 0; ix < 2; ++ix) {
                        for (int iy = 0; iy < 2; ++iy) {
                            for (int iz = 0; iz < 2; ++iz) {
                                float wx = inst.row0.x * xs[ix] + inst.row0.y * ys[iy] + inst.row0.z * zs[iz] + inst.row0.w;
                                float wy = inst.row1.x * xs[ix] + inst.row1.y * ys[iy] + inst.row1.z * zs[iz] + inst.row1.w;
                                float wz = inst.row2.x * xs[ix] + inst.row2.y * ys[iy] + inst.row2.z * zs[iz] + inst.row2.w;
                                tr.bmin.x = (std::min)(tr.bmin.x, wx - pad);
                                tr.bmin.y = (std::min)(tr.bmin.y, wy - pad);
                                tr.bmin.z = (std::min)(tr.bmin.z, wz - pad);
                                tr.bmax.x = (std::max)(tr.bmax.x, wx + pad);
                                tr.bmax.y = (std::max)(tr.bmax.y, wy + pad);
                                tr.bmax.z = (std::max)(tr.bmax.z, wz + pad);
                            }
                        }
                    }
                    tr.maxFadeEnd = (std::max)(tr.maxFadeEnd, inst.fadeWind.y);
                    ordered.push_back(inst);
                }
                tiles.push_back(tr);
            }

            D3D11_BUFFER_DESC ibd = {};
            ibd.ByteWidth = static_cast<UINT>(ordered.size() * sizeof(FloraInstanceGPU));
            ibd.Usage = D3D11_USAGE_IMMUTABLE;
            ibd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA init = { ordered.data(), 0, 0 };

            ID3D11Buffer* instVB = nullptr;
            if (FAILED(g_pd3dDevice->CreateBuffer(&ibd, &init, &instVB))) continue;

            InstanceDrawGroup dg;
            dg.mesh = meshRes;
            dg.shadowMesh = (!kv.first.shadowMeshName.empty()) ? GetOrCreateMesh(kv.first.shadowMeshName, assets) : nullptr;
            dg.instanceVB = instVB;
            dg.instanceCount = static_cast<UINT>(ordered.size());
            dg.alphaRef = kv.first.alphaRef;
            dg.castShadows = (kv.first.castShadows != 0);
            dg.tiles = std::move(tiles);
            groups_.push_back(std::move(dg));

            totalInstances_ += static_cast<uint32_t>(ordered.size());
            activeMeshNames_.insert(kv.first.meshName);
        }

        return true;
    }

    // Renders shadow-casting Local Detail (CastShadows = TRUE, using dedicated ShadowMesh when defined + alpha-test) (#1)
    void RenderShadowDepth(
        const DirectX::XMMATRIX& lightVPTransposed,
        const DirectX::XMFLOAT3& camPos,
        float animTime,
        float maxDist)
    {
        if (groups_.empty() || !g_pd3dDeviceContext || !vs_ || !psShadowAlpha_ || !cb_ || !layout_) return;
        bool bound = false;
        float maxDistSq = maxDist * maxDist;

        for (const auto& dg : groups_) {
            if (!dg.castShadows || !dg.mesh || !dg.instanceVB || dg.instanceCount == 0) continue;
            const GPUMeshResource* casterMesh = (dg.shadowMesh && dg.shadowMesh->vb && dg.shadowMesh->ib && !dg.shadowMesh->submeshes.empty())
                ? dg.shadowMesh : dg.mesh;
            std::vector<const FloraTileRange*> nearTiles;
            for (const auto& tile : dg.tiles) {
                float cx = std::clamp(camPos.x, tile.bmin.x, tile.bmax.x);
                float cy = std::clamp(camPos.y, tile.bmin.y, tile.bmax.y);
                float cz = std::clamp(camPos.z, tile.bmin.z, tile.bmax.z);
                float dx = camPos.x - cx, dy = camPos.y - cy, dz = camPos.z - cz;
                if (dx * dx + dy * dy + dz * dz <= maxDistSq) nearTiles.push_back(&tile);
            }
            if (nearTiles.empty()) continue;

            if (!bound) {
                g_pd3dDeviceContext->IASetInputLayout(layout_);
                g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
                g_pd3dDeviceContext->PSSetShader(psShadowAlpha_, nullptr, 0);
                g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
                g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
                g_pd3dDeviceContext->PSSetSamplers(0, 1, &sampler_);
                bound = true;
            }

            ID3D11Buffer* vbs[2] = { casterMesh->vb, dg.instanceVB };
            UINT strides[2] = { sizeof(FloraVertex), sizeof(FloraInstanceGPU) };
            UINT offsets[2] = { 0, 0 };
            g_pd3dDeviceContext->IASetVertexBuffers(0, 2, vbs, strides, offsets);
            g_pd3dDeviceContext->IASetIndexBuffer(casterMesh->ib, DXGI_FORMAT_R32_UINT, 0);

            for (const auto& sub : casterMesh->submeshes) {
                if (sub.indexCount == 0) continue;
                D3D11_MAPPED_SUBRESOURCE mapped = {};
                if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                    auto* cb = reinterpret_cast<FloraCB*>(mapped.pData);
                    std::memset(cb, 0, sizeof(FloraCB));
                    cb->viewProj = lightVPTransposed;
                    cb->lightDir = { 0.0f, 1.0f, 0.0f, animTime };
                    cb->camPos = { camPos.x, camPos.y, camPos.z, 100.0f }; // Prevent FloraVS fade-cull during shadow pass
                    cb->fogColor = { 0.0f, 0.0f, 0.0f, dg.alphaRef };
                    cb->matParams = { 0.0f, sub.diffuseSRV ? 1.0f : 0.0f, windEnabled ? 1.0f : 0.0f, 0.0f };
                    g_pd3dDeviceContext->Unmap(cb_, 0);
                }
                g_pd3dDeviceContext->PSSetShaderResources(0, 1, &sub.diffuseSRV);
                for (const auto* tile : nearTiles) {
                    g_pd3dDeviceContext->DrawIndexedInstanced(sub.indexCount, tile->instanceCount, sub.indexStart, 0, tile->startInstance);
                }
            }
        }
        if (bound) {
            ID3D11ShaderResourceView* nullSRV = nullptr;
            g_pd3dDeviceContext->PSSetShaderResources(0, 1, &nullSRV);
            g_pd3dDeviceContext->PSSetShader(nullptr, nullptr, 0);
        }
    }

    void SetShadowContext(bool enabled, const DirectX::XMMATRIX& lightVP, float texelSize, float fadeStart, float fadeEnd) {
        shadowsEnabled_ = enabled;
        shadowLightVP_ = lightVP;
        shadowTexelSize_ = texelSize;
        shadowFadeStart_ = fadeStart;
        shadowFadeEnd_ = fadeEnd;
    }

    void Render(
        const DirectX::XMMATRIX& vpMatTransposed,
        const DirectX::XMFLOAT3& camPos,
        const DirectX::XMFLOAT3& camForward,
        const EvaluatedEnvironment& env,
        float animTime,
        float distanceScale,
        const FrustumCuller& frustum,
        bool enableCull = true,
        ID3D11Buffer* lightCB = nullptr,
        const FableLightSpatialGrid* lightGrid = nullptr,
        ID3D11ShaderResourceView* sceneLightsSRV = nullptr,
        ID3D11ShaderResourceView* lightGridSRV = nullptr)
    {
        visibleInstances_ = 0;
        culledInstances_ = 0;
        if (groups_.empty() || !g_pd3dDeviceContext || !EnsureInitialized()) return;

        float distScale = (std::max)(0.25f, distanceScale);
        bool pipelineBound = false;
        const bool hasSceneLights = (lightCB && lightGrid && (!lightGrid->lights.empty() || lightGrid->HasPrimarySpot()));
        std::vector<const FloraTileRange*> unlitTiles;
        std::vector<const FloraTileRange*> litTiles;
        unlitTiles.reserve(128);
        litTiles.reserve(32);

        for (const auto& dg : groups_) {
            if (!dg.mesh || !dg.instanceVB || dg.instanceCount == 0) continue;

            unlitTiles.clear();
            litTiles.clear();
            for (const auto& tile : dg.tiles) {
                if (enableCull) {
                    float cx = std::clamp(camPos.x, tile.bmin.x, tile.bmax.x);
                    float cy = std::clamp(camPos.y, tile.bmin.y, tile.bmax.y);
                    float cz = std::clamp(camPos.z, tile.bmin.z, tile.bmax.z);
                    float dx = camPos.x - cx, dy = camPos.y - cy, dz = camPos.z - cz;
                    float maxDist = tile.maxFadeEnd * distScale + 2.0f;
                    if (dx * dx + dy * dy + dz * dz > maxDist * maxDist || !frustum.TestAABB(tile.bmin, tile.bmax)) {
                        culledInstances_ += tile.instanceCount;
                        continue;
                    }
                }
                if (hasSceneLights && lightGrid->HasAnyLightInAABB(tile.bmin, tile.bmax)) litTiles.push_back(&tile);
                else unlitTiles.push_back(&tile);
                visibleInstances_ += tile.instanceCount;
            }

            if (unlitTiles.empty() && litTiles.empty()) continue;

            if (!pipelineBound) {
                g_pd3dDeviceContext->IASetInputLayout(layout_);
                g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
                g_pd3dDeviceContext->PSSetShader(ps_, nullptr, 0);
                g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
                g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
                if (lightCB) {
                    g_pd3dDeviceContext->PSSetConstantBuffers(2, 1, &lightCB);
                }
                g_pd3dDeviceContext->PSSetShaderResources(9, 1, &sceneLightsSRV);
                g_pd3dDeviceContext->PSSetShaderResources(11, 1, &lightGridSRV);
                ID3D11ShaderResourceView* stippleSRV = FableStippleTexture::Instance().GetSRV();
                ID3D11SamplerState* stippleSamp = FableStippleTexture::Instance().GetSampler();
                g_pd3dDeviceContext->PSSetSamplers(0, 1, &sampler_);
                g_pd3dDeviceContext->PSSetSamplers(1, 1, &stippleSamp);
                g_pd3dDeviceContext->PSSetShaderResources(1, 1, &stippleSRV);
                g_pd3dDeviceContext->RSSetState(rs_);
                g_pd3dDeviceContext->OMSetDepthStencilState(ds_, 0);
                g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
                pipelineBound = true;
            }

            ID3D11Buffer* vbs[2] = { dg.mesh->vb, dg.instanceVB };
            UINT strides[2] = { sizeof(FloraVertex), sizeof(FloraInstanceGPU) };
            UINT offsets[2] = { 0, 0 };
            g_pd3dDeviceContext->IASetVertexBuffers(0, 2, vbs, strides, offsets);
            g_pd3dDeviceContext->IASetIndexBuffer(dg.mesh->ib, DXGI_FORMAT_R32_UINT, 0);

            for (const auto& sub : dg.mesh->submeshes) {
                if (sub.indexCount == 0) continue;

                auto writeFloraCB = [&](bool withLights) {
                    D3D11_MAPPED_SUBRESOURCE mapped = {};
                    if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                        auto* cb = reinterpret_cast<FloraCB*>(mapped.pData);
                        cb->viewProj = vpMatTransposed;
                        cb->lightViewProj = shadowLightVP_;
                        cb->lightDir = { env.activeLightDir.x, env.activeLightDir.y, env.activeLightDir.z, animTime };
                        cb->camPos = { camPos.x, camPos.y, camPos.z, distScale };
                        cb->camForward = { camForward.x, camForward.y, camForward.z, shadowTexelSize_ };
                        cb->fogColor = { env.fogColor.x, env.fogColor.y, env.fogColor.z, dg.alphaRef };
                        cb->diffuseColor = { env.diffuseColor.x, env.diffuseColor.y, env.diffuseColor.z, env.fogStartZ };
                        cb->ambientColor = { env.ambientColor.x, env.ambientColor.y, env.ambientColor.z, env.fogEndZ };
                        cb->backlightColor = { env.backlightColor.x, env.backlightColor.y, env.backlightColor.z, env.fogAlpha };
                        cb->matParams = { sub.selfIllum, sub.diffuseSRV ? 1.0f : 0.0f, windEnabled ? 1.0f : 0.0f, shadowsEnabled_ ? 1.0f : 0.0f };
                        cb->shadowParams = { env.shadowFactor, env.fadedShadowFactor, shadowFadeStart_, shadowFadeEnd_ };
                        cb->extraFlags = { withLights ? 1.0f : 0.0f, env.spotlightShadowMode ? 1.0f : 0.0f, 0.0f, 0.0f };
                        g_pd3dDeviceContext->Unmap(cb_, 0);
                    }
                };

                g_pd3dDeviceContext->PSSetShaderResources(0, 1, &sub.diffuseSRV);
                if (!unlitTiles.empty()) {
                    writeFloraCB(false);
                    for (const auto* tile : unlitTiles) {
                        g_pd3dDeviceContext->DrawIndexedInstanced(sub.indexCount, tile->instanceCount, sub.indexStart, 0, tile->startInstance);
                    }
                }
                if (!litTiles.empty()) {
                    writeFloraCB(true);
                    for (const auto* tile : litTiles) {
                        g_pd3dDeviceContext->DrawIndexedInstanced(sub.indexCount, tile->instanceCount, sub.indexStart, 0, tile->startInstance);
                    }
                }
            }
        }

        if (pipelineBound) {
            ID3D11ShaderResourceView* nullSRVs[2] = { nullptr, nullptr };
            g_pd3dDeviceContext->PSSetShaderResources(0, 2, nullSRVs);
        }
    }

private:
    struct SubmeshDraw {
        uint32_t indexStart = 0;
        uint32_t indexCount = 0;
        ID3D11ShaderResourceView* diffuseSRV = nullptr;
        float selfIllum = 0.0f;
    };

    struct GPUMeshResource {
        ID3D11Buffer* vb = nullptr;
        ID3D11Buffer* ib = nullptr;
        std::vector<SubmeshDraw> submeshes;
        DirectX::XMFLOAT3 localMin = { -1.0f, -0.5f, -1.0f };
        DirectX::XMFLOAT3 localMax = {  1.0f,  2.0f,  1.0f };
        bool attempted = false;
    };

    struct FloraTileRange {
        UINT startInstance = 0;
        UINT instanceCount = 0;
        DirectX::XMFLOAT3 bmin = { 0, 0, 0 };
        DirectX::XMFLOAT3 bmax = { 0, 0, 0 };
        float maxFadeEnd = 36.0f;
    };

    struct InstanceDrawGroup {
        const GPUMeshResource* mesh = nullptr;
        const GPUMeshResource* shadowMesh = nullptr;
        ID3D11Buffer* instanceVB = nullptr;
        UINT instanceCount = 0;
        float alphaRef = 0.5f;
        bool castShadows = false;
        std::vector<FloraTileRange> tiles;
    };

    struct Vec3 { float x = 0, y = 0, z = 0; };

    static uint32_t GFROR13(uint32_t x) {
        return (x >> 13) | (x << 19);
    }

    struct DisplacementTable {
        float table[32][32][32]{};
        void init() {
            uint32_t v4 = 0;
            for (int i = 0; i < 4096; i += 128) {
                int base = i;
                for (int mid = 0; mid < 32; ++mid) {
                    int ptr = base;
                    for (int inner = 0; inner < 32; ++inner) {
                        v4 = GFROR13(9377u * v4 + 9439u);
                        float v59 = static_cast<float>(std::fmod(static_cast<double>(v4), 65536.0) * (1.0 / 65536.0));
                        reinterpret_cast<float*>(table)[ptr / 4] = v59;
                        ptr += 4;
                    }
                    base += 4096;
                }
            }
        }
        float get(int x, int y, int z) const {
            return table[x & 0x1F][y & 0x1F][z & 0x1F];
        }
    };

    static const DisplacementTable& GetDisplacementTable() {
        static const DisplacementTable s_table = []() {
            DisplacementTable t;
            t.init();
            return t;
        }();
        return s_table;
    }

    struct PlacementGrid {
        struct Element { float x = 0.0f, y = 0.0f; };
        struct Point { float x = 0.0f, y = 0.0f; };
        static constexpr int GRID_K = 128;
        static constexpr float GRID_INV_CELL = 4.0f;

        std::vector<Element> cellElements[32][32];
        std::vector<Point> quadTreePoints;
        std::array<int, GRID_K * GRID_K> gridHead;
        std::vector<int> pointNext;
        std::vector<float> layerSpacings;
        std::shared_ptr<PlacementGrid> baseLayer;

        PlacementGrid() { gridHead.fill(-1); }

        void insertPoint(float x, float y) {
            int idx = static_cast<int>(quadTreePoints.size());
            quadTreePoints.push_back({ x, y });
            int gx = static_cast<int>(x * GRID_INV_CELL) & (GRID_K - 1);
            int gy = static_cast<int>(y * GRID_INV_CELL) & (GRID_K - 1);
            int cell = gy * GRID_K + gx;
            pointNext.push_back(gridHead[cell]);
            gridHead[cell] = idx;
        }

        bool clipPoint(float x, float y, float r) const {
            if (quadTreePoints.empty()) return true;
            const float rSq = r * r;
            const int cr = static_cast<int>(std::floor(r * GRID_INV_CELL)) + 1;
            if (quadTreePoints.size() < 32 || (2 * cr + 1) >= GRID_K) {
                for (const auto& pt : quadTreePoints) {
                    float dx = std::abs(pt.x - x);
                    if (dx > 16.0f) dx = 32.0f - dx;
                    float dy = std::abs(pt.y - y);
                    if (dy > 16.0f) dy = 32.0f - dy;
                    if (dx * dx + dy * dy < rSq) return false;
                }
                return true;
            }
            const int cx = static_cast<int>(x * GRID_INV_CELL);
            const int cy = static_cast<int>(y * GRID_INV_CELL);
            const Point* pts = quadTreePoints.data();
            for (int dyCell = -cr; dyCell <= cr; ++dyCell) {
                const int rowBase = ((cy + dyCell) & (GRID_K - 1)) * GRID_K;
                for (int dxCell = -cr; dxCell <= cr; ++dxCell) {
                    int idx = gridHead[rowBase + ((cx + dxCell) & (GRID_K - 1))];
                    while (idx >= 0) {
                        const Point& pt = pts[idx];
                        float dx = std::abs(pt.x - x);
                        if (dx > 16.0f) dx = 32.0f - dx;
                        float dy = std::abs(pt.y - y);
                        if (dy > 16.0f) dy = 32.0f - dy;
                        if (dx * dx + dy * dy < rSq) return false;
                        idx = pointNext[idx];
                    }
                }
            }
            return true;
        }

        void build(const std::vector<float>& spacings, std::shared_ptr<PlacementGrid> base) {
            baseLayer = base;
            layerSpacings = spacings;
            uint32_t v58 = 0, v59 = 0;
            int fails = 256;
            while (fails > 0) {
                fails--;
                v58 = GFROR13(9377u * v59 + 9439u);
                float x = static_cast<float>(static_cast<double>(v58 & 0x1FFFFFu) * 0.0000152587890625);
                v58 = GFROR13(9377u * v58 + 9439u);
                v59 = v58;
                float y = static_cast<float>(static_cast<double>(v58 & 0x1FFFFFu) * 0.0000152587890625);

                const PlacementGrid* cur = this;
                int v8 = static_cast<int>(layerSpacings.size()) - 1;
                bool accepted = true;
                while (cur != nullptr && v8 >= 0) {
                    if (!cur->clipPoint(x, y, layerSpacings[v8])) {
                        accepted = false;
                        break;
                    }
                    cur = cur->baseLayer.get();
                    v8--;
                }
                if (accepted) {
                    fails = 256;
                    insertPoint(x, y);
                    int tx = static_cast<int>(x + 0.5f) & 0x1F;
                    int ty = static_cast<int>(y + 0.5f) & 0x1F;
                    float subX = x - static_cast<float>(tx);
                    if (subX > 16.0f) subX -= 32.0f; else if (subX < -16.0f) subX += 32.0f;
                    float subY = y - static_cast<float>(ty);
                    if (subY > 16.0f) subY -= 32.0f; else if (subY < -16.0f) subY += 32.0f;

                    float valX = (subX + 0.5f) * 255.0f;
                    int px = static_cast<int>(valX - 0.5f);
                    if (valX == static_cast<float>(px + 1.0f)) px++;
                    px = std::clamp(px, 0, 255);

                    float valY = (subY + 0.5f) * 255.0f;
                    int py = static_cast<int>(valY - 0.5f);
                    if (valY == static_cast<float>(py + 1.0f)) py++;
                    py = std::clamp(py, 0, 255);

                    Element el;
                    el.x = static_cast<float>(static_cast<double>(px) / 255.0 - 0.5);
                    el.y = static_cast<float>(static_cast<double>(py) / 255.0 - 0.5);
                    cellElements[tx][ty].push_back(el);
                }
            }
        }
    };

    static std::mutex& GetPlacementGridMutex() {
        static std::mutex s_mutex;
        return s_mutex;
    }
    static std::unordered_map<std::string, std::vector<std::shared_ptr<PlacementGrid>>>& GetPlacementGridCache() {
        static std::unordered_map<std::string, std::vector<std::shared_ptr<PlacementGrid>>> s_cache;
        return s_cache;
    }

    static std::vector<std::shared_ptr<PlacementGrid>> GetOrBuildGeneratorGrids(
        const std::string& genName,
        const egostb::LocalDetailGeneratorRuntime& runtime)
    {
        auto& s_mutex = GetPlacementGridMutex();
        auto& s_cache = GetPlacementGridCache();

        {
            std::lock_guard<std::mutex> lock(s_mutex);
            auto it = s_cache.find(genName);
            if (it != s_cache.end()) return it->second;
        }

        std::vector<std::shared_ptr<PlacementGrid>> built;
        built.reserve(runtime.layers.size());
        std::shared_ptr<PlacementGrid> prev;
        for (const auto& layer : runtime.layers) {
            auto g = std::make_shared<PlacementGrid>();
            std::vector<float> spacings = layer.spacingFromLayer;
            if (spacings.empty()) spacings.push_back(layer.spacing);
            g->build(spacings, prev);
            built.push_back(g);
            prev = g;
        }

        std::lock_guard<std::mutex> lock(s_mutex);
        auto& slot = s_cache[genName];
        if (slot.empty()) slot = built;
        return slot;
    }

    // Seamless cross-map landscape height lookup (eliminates flora height/normal seams across adjacent loaded maps #11)
    static float PeekWorldLandscapeHeight(const std::vector<FloraMapInput>& maps, const FloraMapInput& curMap, int worldX, int worldY) {
        auto sampleLev = [](const egostb::LevData& lev, int lx, int ly) -> float {
            float raw = lev.getCell(lx, ly).height;
            int quantized = static_cast<int>(static_cast<double>(raw) * 128.0);
            return static_cast<float>(static_cast<double>(quantized) * 0.0078125);
        };
        int lx = worldX - curMap.worldX;
        int ly = worldY - curMap.worldY;
        int gw = (curMap.lev->gridWidth > 0) ? curMap.lev->gridWidth : curMap.lev->width;
        int gh = (curMap.lev->gridHeight > 0) ? curMap.lev->gridHeight : curMap.lev->height;
        if (lx >= 0 && ly >= 0 && lx < gw && ly < gh) {
            return sampleLev(*curMap.lev, lx, ly);
        }
        for (const auto& om : maps) {
            if (!om.lev || om.lev->cells.empty()) continue;
            int olx = worldX - om.worldX;
            int oly = worldY - om.worldY;
            int ogw = (om.lev->gridWidth > 0) ? om.lev->gridWidth : om.lev->width;
            int ogh = (om.lev->gridHeight > 0) ? om.lev->gridHeight : om.lev->height;
            if (olx >= 0 && oly >= 0 && olx < ogw && oly < ogh) {
                return sampleLev(*om.lev, olx, oly);
            }
        }
        int cx = std::clamp(lx, 0, gw - 1);
        int cy = std::clamp(ly, 0, gh - 1);
        return sampleLev(*curMap.lev, cx, cy);
    }

    static Vec3 PeekWorldMapNormal(const std::vector<FloraMapInput>& maps, const FloraMapInput& curMap, int wx, int wy) {
        float hl = PeekWorldLandscapeHeight(maps, curMap, wx - 1, wy);
        float hr = PeekWorldLandscapeHeight(maps, curMap, wx + 1, wy);
        float ht = PeekWorldLandscapeHeight(maps, curMap, wx, wy - 1);
        float hb = PeekWorldLandscapeHeight(maps, curMap, wx, wy + 1);

        float horX = hl - hr;
        float horY = 2.0f;
        float hInv = egostb::fastInvSqrtEngine(horX * horX + horY * horY);
        horX *= hInv; horY *= hInv;

        float verX = ht - hb;
        float verY = 2.0f;
        float vInv = egostb::fastInvSqrtEngine(verX * verX + verY * verY);
        verX *= vInv; verY *= vInv;

        float normX = horX;
        float normY = verX;
        float normZ = verY * horY;
        float invLen = egostb::fastInvSqrtEngine(normX * normX + normY * normY + normZ * normZ);
        return { normX * invLen, normY * invLen, normZ * invLen };
    }

    static Vec3 PeekInterpolatedWorldNormal(const std::vector<FloraMapInput>& maps, const FloraMapInput& curMap, float wxp, float wyp) {
        int ix = static_cast<int>(std::floor(wxp));
        int iy = static_cast<int>(std::floor(wyp));

        float fx = std::clamp(wxp - static_cast<float>(ix), 0.0f, 1.0f);
        float fy = std::clamp(wyp - static_cast<float>(iy), 0.0f, 1.0f);

        Vec3 n00 = PeekWorldMapNormal(maps, curMap, ix, iy);
        Vec3 n10 = PeekWorldMapNormal(maps, curMap, ix + 1, iy);
        Vec3 n01 = PeekWorldMapNormal(maps, curMap, ix, iy + 1);
        Vec3 n11 = PeekWorldMapNormal(maps, curMap, ix + 1, iy + 1);

        float w00 = (1.0f - fx) * (1.0f - fy);
        float w10 = fx * (1.0f - fy);
        float w01 = (1.0f - fx) * fy;
        float w11 = fx * fy;

        Vec3 r = {
            n00.x * w00 + n10.x * w10 + n01.x * w01 + n11.x * w11,
            n00.y * w00 + n10.y * w10 + n01.y * w01 + n11.y * w11,
            n00.z * w00 + n10.z * w10 + n01.z * w01 + n11.z * w11
        };
        float invLen = egostb::fastInvSqrtEngine(r.x * r.x + r.y * r.y + r.z * r.z);
        return { r.x * invLen, r.y * invLen, r.z * invLen };
    }

    static float PeekLandscapeHeight(const egostb::LevData& lev, int x, int y) {
        int gw = (lev.gridWidth > 0) ? lev.gridWidth : lev.width;
        int gh = (lev.gridHeight > 0) ? lev.gridHeight : lev.height;
        int cx = std::clamp(x, 0, gw - 1);
        int cy = std::clamp(y, 0, gh - 1);
        float raw = lev.getCell(cx, cy).height;
        int quantized = static_cast<int>(static_cast<double>(raw) * 128.0);
        return static_cast<float>(static_cast<double>(quantized) * 0.0078125);
    }

    static Vec3 PeekMapNormal(const egostb::LevData& lev, int xp, int yp) {
        float hl = PeekLandscapeHeight(lev, xp - 1, yp);
        float hr = PeekLandscapeHeight(lev, xp + 1, yp);
        float ht = PeekLandscapeHeight(lev, xp, yp - 1);
        float hb = PeekLandscapeHeight(lev, xp, yp + 1);

        float horX = hl - hr;
        float horY = 2.0f;
        float hInv = egostb::fastInvSqrtEngine(horX * horX + horY * horY);
        horX *= hInv; horY *= hInv;

        float verX = ht - hb;
        float verY = 2.0f;
        float vInv = egostb::fastInvSqrtEngine(verX * verX + verY * verY);
        verX *= vInv; verY *= vInv;

        float normX = horX;
        float normY = verX;
        float normZ = verY * horY;
        float invLen = egostb::fastInvSqrtEngine(normX * normX + normY * normY + normZ * normZ);
        return { normX * invLen, normY * invLen, normZ * invLen };
    }

    static Vec3 PeekInterpolatedMapNormal(const egostb::LevData& lev, float xp, float yp) {
        int ix = static_cast<int>(std::floor(xp));
        int iy = static_cast<int>(std::floor(yp));

        float fx = std::clamp(xp - static_cast<float>(ix), 0.0f, 1.0f);
        float fy = std::clamp(yp - static_cast<float>(iy), 0.0f, 1.0f);

        Vec3 n00 = PeekMapNormal(lev, ix, iy);
        Vec3 n10 = PeekMapNormal(lev, ix + 1, iy);
        Vec3 n01 = PeekMapNormal(lev, ix, iy + 1);
        Vec3 n11 = PeekMapNormal(lev, ix + 1, iy + 1);

        float w00 = (1.0f - fx) * (1.0f - fy);
        float w10 = fx * (1.0f - fy);
        float w01 = (1.0f - fx) * fy;
        float w11 = fx * fy;

        Vec3 r = {
            n00.x * w00 + n10.x * w10 + n01.x * w01 + n11.x * w11,
            n00.y * w00 + n10.y * w10 + n01.y * w01 + n11.y * w11,
            n00.z * w00 + n10.z * w10 + n01.z * w01 + n11.z * w11
        };
        float invLen = egostb::fastInvSqrtEngine(r.x * r.x + r.y * r.y + r.z * r.z);
        return { r.x * invLen, r.y * invLen, r.z * invLen };
    }

    const GPUMeshResource* GetOrCreateMesh(const std::string& meshName, TerrainAssets* assets) {
        if (meshName.empty() || !g_pd3dDevice) return nullptr;
        auto it = meshCache_.find(meshName);
        if (it != meshCache_.end()) {
            return it->second.vb ? &it->second : nullptr;
        }

        GPUMeshResource res;
        res.attempted = true;

        std::vector<uint8_t> raw;
        uint32_t entryType = 0;
        if (!egostb::BankResolver::instance().getRawMeshData(meshName, raw, entryType) || raw.empty()) {
            meshCache_[meshName] = res;
            return nullptr;
        }

        C3DMeshContent parsed;
        if (!parsed.Parse(raw, static_cast<int>(entryType)) || parsed.Primitives.empty()) {
            meshCache_[meshName] = res;
            return nullptr;
        }

        std::vector<FloraVertex> verts;
        std::vector<uint32_t> inds;
        uint32_t vertexBase = 0;

        for (const auto& prim : parsed.Primitives) {
            if (prim.VertexCount == 0 || prim.VertexBuffer.empty()) continue;

            int reps = (prim.RepeatingMeshReps > 1) ? prim.RepeatingMeshReps : 1;
            uint32_t singleVerts = prim.VertexCount;

            bool hasBones = (prim.AnimatedBlockCount > 0);
            bool isPosComp = (prim.InitFlags & 4) != 0 && (prim.InitFlags & 0x10) == 0;
            bool isNormComp = (prim.InitFlags & 4) != 0;
            if (parsed.MeshType == 4 || (prim.VertexStride == 36 && !hasBones)) {
                isPosComp = false;
                isNormComp = false;
            }

            size_t iOff = isPosComp ? 4 : 12;
            size_t normOff = iOff + (hasBones ? 8 : 0);
            size_t uvOff = normOff + (isNormComp ? 4 : 12);
            bool hasNormals = true;

            if (reps > 1) {
                isPosComp = false;
                isNormComp = false;
                hasNormals = true;
                normOff = 12;
                uvOff = 24;
            }
            else if (!hasBones) {
                if (prim.VertexStride == 24 && !isPosComp && !isNormComp) {
                    hasNormals = false;
                    uvOff = 16;
                }
                else if (prim.VertexStride == 20 && isPosComp && !isNormComp) {
                    hasNormals = false;
                    uvOff = 12;
                }
            }

            for (uint32_t v = 0; v < singleVerts; ++v) {
                size_t offset = static_cast<size_t>(v) * prim.VertexStride;
                if (offset + 4 > prim.VertexBuffer.size()) break;

                float fx = 0.0f, fy = 0.0f, fz = 0.0f;
                if (isPosComp) {
                    uint32_t p = *reinterpret_cast<const uint32_t*>(prim.VertexBuffer.data() + offset);
                    UnpackPOSPACKED3(p, prim.Compression.Scale, prim.Compression.Offset, fx, fy, fz);
                }
                else if (offset + 12 <= prim.VertexBuffer.size()) {
                    const float* r = reinterpret_cast<const float*>(prim.VertexBuffer.data() + offset);
                    fx = r[0]; fy = r[1]; fz = r[2];
                }

                float fnx = 0.0f, fny = 0.0f, fnz = 1.0f;
                if (hasNormals && offset + normOff + 4 <= prim.VertexBuffer.size()) {
                    if (isNormComp) {
                        uint32_t p = *reinterpret_cast<const uint32_t*>(prim.VertexBuffer.data() + offset + normOff);
                        UnpackNORMPACKED3(p, fnx, fny, fnz);
                    }
                    else if (offset + normOff + 12 <= prim.VertexBuffer.size()) {
                        const float* r = reinterpret_cast<const float*>(prim.VertexBuffer.data() + offset + normOff);
                        fnx = r[0]; fny = r[1]; fnz = r[2];
                    }
                }
                float nlen = std::sqrt(fnx * fnx + fny * fny + fnz * fnz);
                if (nlen > 1e-5f) { fnx /= nlen; fny /= nlen; fnz /= nlen; }
                else { fnx = 0.0f; fny = 0.0f; fnz = 1.0f; }

                float u = 0.0f, vv = 0.0f;
                if (offset + uvOff + 4 <= prim.VertexBuffer.size()) {
                    if (isNormComp) {
                        if (parsed.MeshType == 4) {
                            const uint16_t* up = reinterpret_cast<const uint16_t*>(prim.VertexBuffer.data() + offset + uvOff);
                            u = static_cast<float>(up[0]) / 65535.0f;
                            vv = static_cast<float>(up[1]) / 65535.0f;
                        }
                        else {
                            const int16_t* up = reinterpret_cast<const int16_t*>(prim.VertexBuffer.data() + offset + uvOff);
                            u = DecompressUV(up[0]);
                            vv = DecompressUV(up[1]);
                        }
                    }
                    else if (offset + uvOff + 8 <= prim.VertexBuffer.size()) {
                        const float* r = reinterpret_cast<const float*>(prim.VertexBuffer.data() + offset + uvOff);
                        u = r[0]; vv = r[1];
                    }
                }

                // Swizzle Fable Z-up (fx, fy, fz) -> Y-up (fx, fz, fy)
                verts.push_back({ { fx, fz, fy }, { fnx, fnz, fny }, { u, vv } });
            }

            uint32_t singleIndexLimit = (reps > 1 && prim.IndexCount > 0)
                ? (std::min)(prim.IndexCount, static_cast<uint32_t>(prim.IndexBuffer.size()))
                : static_cast<uint32_t>(prim.IndexBuffer.size());

            auto processIndices = [&](uint32_t start, uint32_t primCount, bool isStrip, int32_t matIdx) {
                uint32_t blockStart = static_cast<uint32_t>(inds.size());
                if (isStrip) {
                    int parity = 0;
                    for (uint32_t k = 0; k < primCount; ++k) {
                        if (start + k + 2 >= singleIndexLimit) break;
                        uint16_t i0 = prim.IndexBuffer[start + k];
                        uint16_t i1 = prim.IndexBuffer[start + k + 1];
                        uint16_t i2 = prim.IndexBuffer[start + k + 2];
                        if (i0 == 0xFFFF || i1 == 0xFFFF || i2 == 0xFFFF) { parity = 0; continue; }
                        if (i0 == i1 || i1 == i2 || i0 == i2) { parity++; continue; }
                        if (i0 >= singleVerts || i1 >= singleVerts || i2 >= singleVerts) { parity++; continue; }
                        if (parity % 2 != 0) {
                            inds.push_back(i0 + vertexBase);
                            inds.push_back(i2 + vertexBase);
                            inds.push_back(i1 + vertexBase);
                        }
                        else {
                            inds.push_back(i0 + vertexBase);
                            inds.push_back(i1 + vertexBase);
                            inds.push_back(i2 + vertexBase);
                        }
                        parity++;
                    }
                }
                else {
                    for (uint32_t k = 0; k < primCount * 3; ++k) {
                        if (start + k >= singleIndexLimit) break;
                        uint16_t idx = prim.IndexBuffer[start + k];
                        if (idx != 0xFFFF && idx < singleVerts) {
                            inds.push_back(idx + vertexBase);
                        }
                    }
                }

                uint32_t count = static_cast<uint32_t>(inds.size()) - blockStart;
                // Trim incomplete trailing triangle if any
                count -= (count % 3);
                inds.resize(blockStart + count);
                if (count == 0) return;

                SubmeshDraw sm;
                sm.indexStart = blockStart;
                sm.indexCount = count;
                if (matIdx < 0 || matIdx >= static_cast<int32_t>(parsed.Materials.size())) {
                    matIdx = prim.MaterialIndex;
                }
                if (matIdx >= 0 && matIdx < static_cast<int32_t>(parsed.Materials.size()) && assets) {
                    const auto& mat = parsed.Materials[matIdx];
                    sm.selfIllum = std::clamp(static_cast<float>(mat.SelfIllumination) / 100.0f, 0.0f, 1.0f);
                    if (mat.DiffuseMapID > 0) {
                        sm.diffuseSRV = assets->GetOrCreateStandaloneTextureSRVById(static_cast<uint32_t>(mat.DiffuseMapID));
                    }
                    else if (mat.UseFilenames && !mat.TextureFileNames.empty()) {
                        sm.diffuseSRV = assets->GetOrCreateStandaloneTextureSRV(mat.TextureFileNames[0]);
                    }
                }
                res.submeshes.push_back(sm);
            };

            if (reps > 1) {
                bool processed = false;
                for (const auto& b : prim.StaticBlocks) {
                    if (b.StartIndex < singleIndexLimit) {
                        processIndices(b.StartIndex, b.PrimitiveCount, b.IsStrip, b.MaterialIndex);
                        processed = true;
                    }
                }
                if (!processed && singleIndexLimit >= 3) {
                    processIndices(0, singleIndexLimit / 3, false, prim.MaterialIndex);
                }
            }
            else {
                bool processed = false;
                for (const auto& b : prim.StaticBlocks) {
                    processIndices(b.StartIndex, b.PrimitiveCount, b.IsStrip, b.MaterialIndex);
                    processed = true;
                }
                for (const auto& b : prim.AnimatedBlocks) {
                    processIndices(b.StartIndex, b.PrimitiveCount, b.IsStrip, prim.MaterialIndex);
                    processed = true;
                }
                if (!processed && singleIndexLimit >= 3) {
                    processIndices(0, singleIndexLimit / 3, false, prim.MaterialIndex);
                }
            }

            vertexBase = static_cast<uint32_t>(verts.size());
        }

        if (!verts.empty() && !inds.empty() && !res.submeshes.empty()) {
            res.localMin = {  1e9f,  1e9f,  1e9f };
            res.localMax = { -1e9f, -1e9f, -1e9f };
            for (const auto& v : verts) {
                res.localMin.x = (std::min)(res.localMin.x, v.pos.x);
                res.localMin.y = (std::min)(res.localMin.y, v.pos.y);
                res.localMin.z = (std::min)(res.localMin.z, v.pos.z);
                res.localMax.x = (std::max)(res.localMax.x, v.pos.x);
                res.localMax.y = (std::max)(res.localMax.y, v.pos.y);
                res.localMax.z = (std::max)(res.localMax.z, v.pos.z);
            }

            D3D11_BUFFER_DESC vbd = {};
            vbd.ByteWidth = static_cast<UINT>(verts.size() * sizeof(FloraVertex));
            vbd.Usage = D3D11_USAGE_IMMUTABLE;
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA vinit = { verts.data(), 0, 0 };

            D3D11_BUFFER_DESC ibd = {};
            ibd.ByteWidth = static_cast<UINT>(inds.size() * sizeof(uint32_t));
            ibd.Usage = D3D11_USAGE_IMMUTABLE;
            ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA iinit = { inds.data(), 0, 0 };

            if (FAILED(g_pd3dDevice->CreateBuffer(&vbd, &vinit, &res.vb)) ||
                FAILED(g_pd3dDevice->CreateBuffer(&ibd, &iinit, &res.ib))) {
                if (res.vb) { res.vb->Release(); res.vb = nullptr; }
                if (res.ib) { res.ib->Release(); res.ib = nullptr; }
                res.submeshes.clear();
            }
        }

        meshCache_[meshName] = res;
        return meshCache_[meshName].vb ? &meshCache_[meshName] : nullptr;
    }

    bool EnsureInitialized() {
        if (initialized_) return true;
        if (!g_pd3dDevice) return false;

        static const std::string kFloraShaderSrcStr = std::string(R"(
            cbuffer FloraCB : register(b0) {
                matrix ViewProj;
                matrix LightViewProj;
                float4 LightDir;       // xyz = dir to light, w = animTime
                float4 CamPos;         // xyz = camPos, w = distScale
                float4 CamForward;     // xyz = normalized camForward (View-Z fog), w = shadowTexelSize
                float4 FogColor;       // rgb = fogColor, w = alphaRef
                float4 DiffuseColor;   // rgb = diffuse, w = fogStartZ
                float4 AmbientColor;   // rgb = ambient, w = fogEndZ
                float4 BacklightColor; // rgb = backlight, w = fogAlpha
                float4 MatParams;      // x = selfIllum, y = hasTex, z = windEnabled, w = shadowsEnabled
                float4 ShadowParams;   // x = shadowFactor, y = fadedShadowFactor, z = fadeStart, w = fadeEnd
                float4 ExtraFlags;     // x = receivesLights, y/z/w = unused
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

            Texture2D DiffuseTex : register(t0);
            Texture2D StippleTex : register(t1);
            StructuredBuffer<GPUPointLight> SceneLights : register(t9);
            Texture2D ShadowMapTex : register(t10);
            StructuredBuffer<LightGridCell> LightGrid : register(t11);
            SamplerState LinearWrap : register(s0);
            SamplerState StippleSamp : register(s1);
            SamplerComparisonState ShadowSampler : register(s10);
        )") + GetFableShadowPCF19HLSL() + R"(

            struct VSIn {
                float3 pos         : POSITION;
                float3 norm        : NORMAL;
                float2 uv          : TEXCOORD0;
                float4 row0        : TEXCOORD1;
                float4 row1        : TEXCOORD2;
                float4 row2        : TEXCOORD3;
                float4 terrainNorm : TEXCOORD4;
                float4 fadeWind    : TEXCOORD5;
            };

            struct PSIn {
                float4 svPos    : SV_POSITION;
                float3 worldPos : TEXCOORD0;
                float3 normal   : TEXCOORD1;
                float2 uv       : TEXCOORD2;
                float  fade     : TEXCOORD3;
            };

            PSIn FloraVS(VSIn i) {
                PSIn o;
                float3 instPos = float3(i.row0.w, i.row1.w, i.row2.w);
                float dist = length(instPos - CamPos.xyz);
                float fStart = i.fadeWind.x * CamPos.w;
                float fEnd = max(fStart + 2.0f, i.fadeWind.y * CamPos.w);
                float fade = 1.0f - saturate((dist - fStart) / (fEnd - fStart));

                if (fade <= 0.002f) {
                    o.svPos = float4(0.0f, 0.0f, 0.0f, 0.0f);
                    o.worldPos = instPos;
                    o.normal = float3(0.0f, 1.0f, 0.0f);
                    o.uv = i.uv;
                    o.fade = 0.0f;
                    return o;
                }

                float3 wp;
                wp.x = dot(i.row0.xyz, i.pos) + i.row0.w;
                wp.y = dot(i.row1.xyz, i.pos) + i.row1.w;
                wp.z = dot(i.row2.xyz, i.pos) + i.row2.w;

                if (MatParams.z > 0.5f && i.fadeWind.z > 0.0001f) {
                    float hAbove = max(0.0f, wp.y - i.row1.w);
                    float phase = LightDir.w * (1.8f + i.fadeWind.w * 2.5f) + instPos.x * 0.73f + instPos.z * 0.51f;
                    wp.x += sin(phase) * i.fadeWind.z * hAbove;
                    wp.z += cos(phase * 0.87f) * i.fadeWind.z * 0.65f * hAbove;
                }

                float3 wn;
                wn.x = dot(i.row0.xyz, i.norm);
                wn.y = dot(i.row1.xyz, i.norm);
                wn.z = dot(i.row2.xyz, i.norm);
                float nLen = length(wn);
                wn = (nLen > 1e-5f) ? (wn / nLen) : float3(0.0f, 1.0f, 0.0f);
                if (i.terrainNorm.w > 0.5f) {
                    wn = normalize(i.terrainNorm.xyz);
                }

                o.worldPos = wp;
                o.svPos = mul(float4(wp, 1.0f), ViewProj);
                o.normal = wn;
                o.uv = i.uv;
                o.fade = fade;
                return o;
            }

            void FloraShadowAlphaPS(PSIn i) {
                if (MatParams.y > 0.5f) {
                    float a = DiffuseTex.Sample(LinearWrap, i.uv).a;
                    clip(a - FogColor.w);
                }
            }

            float4 FloraPS(PSIn i) : SV_TARGET {
                // Exact Fable 32x32 screen-door stipple fade (22/24_PSHADER_REPEATED_MESH_*_STIPPLE_ALPHA)
                if (i.fade < 0.995f) {
                    if (i.fade <= 0.002f) discard;
                    float stip = StippleTex.Sample(StippleSamp, i.svPos.xy * (1.0f / 32.0f)).r;
                    clip(stip + i.fade - 1.0f);
                }

                float4 tex = (MatParams.y > 0.5f) ? DiffuseTex.Sample(LinearWrap, i.uv) : float4(0.35f, 0.48f, 0.25f, 1.0f);
                float baseRef = clamp(FogColor.w, 0.08f, 0.90f);
                clip(tex.a - baseRef);

                float3 n = normalize(i.normal);
                float3 l = normalize(LightDir.xyz);
                float d = dot(n, l);
                float ndl = max(0.0f, d);
                ndl = ndl * ndl;
                float backNdl = max(0.0f, -d);

                // Exact Fable quadratic self-illumination ambient boost
                float si = saturate(MatParams.x);
                float3 effAmb = saturate(sqrt(AmbientColor.rgb * AmbientColor.rgb + si * si));

                float distCam = length(i.worldPos - CamPos.xyz);
                float shadowFade = saturate((ShadowParams.w - distCam) / max(0.001f, ShadowParams.w - ShadowParams.z));
                bool spotShadowMode = (ExtraFlags.y > 0.5f);
                bool dirShadowOn = (MatParams.w > 0.5f) && !spotShadowMode;
                bool spotShadowOn = (MatParams.w > 0.5f) && spotShadowMode;
                float3 lightTerm;
                if (dirShadowOn) {
                    // Exact 23/24_PSHADER_REPEATED_MESH_SHADOWED (early-out 19-tap PCF outside fade/backface!)
                    float pcf = (shadowFade > 0.001f && ndl > 0.001f) ? SampleFableShadowPCF19(i.worldPos, LightViewProj, CamForward.w, 0.0008f) : 1.0f;
                    float sf = 1.0f - ShadowParams.x;
                    float stdFactor = 1.0f - ShadowParams.y - sf;
                    float baseDiff = shadowFade * stdFactor + ShadowParams.y;
                    float shadDiff = shadowFade * sf;
                    lightTerm = effAmb + BacklightColor.rgb * backNdl + DiffuseColor.rgb * ndl * (baseDiff + shadDiff * pcf);
                } else {
                    lightTerm = effAmb + DiffuseColor.rgb * ndl + BacklightColor.rgb * backNdl;
                }

                // Exact retail Fable max 5 point lights per 16x16m cell + 1 dedicated primary spotlight
                if (ExtraFlags.x > 0.5f) {
                    if (LightHeader.z > 0.5f) {
                        lightTerm += EvalFablePrimarySpotLight(
                            i.worldPos, n, LightHeader, SpotPos, SpotCol, SpotDir,
                            spotShadowOn, shadowFade, LightViewProj, CamForward.w, 0.0008f);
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
                // Exact Fable add_sat before *2.0 overbright
                lightTerm = saturate(lightTerm);

                float3 lit = saturate(tex.rgb * lightTerm * 2.0f);

                // Exact Fable view-space Z linear fog
                float viewZ = dot(i.worldPos - CamPos.xyz, CamForward.xyz);
                float fogSpan = max(1.0f, AmbientColor.w - DiffuseColor.w);
                float fogFactor = saturate((viewZ - DiffuseColor.w) / fogSpan) * BacklightColor.w;
                float3 finalCol = lerp(lit, FogColor.rgb, fogFactor);
                return float4(finalCol, 1.0f);
            }
        )";
        const char* kFloraShaderSrc = kFloraShaderSrcStr.c_str();

        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* psBlob = nullptr;
        ID3DBlob* errBlob = nullptr;
        if (FAILED(D3DCompile(kFloraShaderSrc, strlen(kFloraShaderSrc), nullptr, nullptr, nullptr, "FloraVS", "vs_4_0", 0, 0, &vsBlob, &errBlob))) {
            if (errBlob) errBlob->Release();
            return false;
        }
        if (errBlob) { errBlob->Release(); errBlob = nullptr; }

        if (FAILED(D3DCompile(kFloraShaderSrc, strlen(kFloraShaderSrc), nullptr, nullptr, nullptr, "FloraPS", "ps_4_0", 0, 0, &psBlob, &errBlob))) {
            vsBlob->Release();
            if (errBlob) errBlob->Release();
            return false;
        }
        if (errBlob) { errBlob->Release(); errBlob = nullptr; }

        g_pd3dDevice->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs_);
        g_pd3dDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps_);
        {
            ID3DBlob* shBlob = nullptr;
            if (SUCCEEDED(D3DCompile(kFloraShaderSrc, strlen(kFloraShaderSrc), nullptr, nullptr, nullptr, "FloraShadowAlphaPS", "ps_4_0", 0, 0, &shBlob, &errBlob))) {
                g_pd3dDevice->CreatePixelShader(shBlob->GetBufferPointer(), shBlob->GetBufferSize(), nullptr, &psShadowAlpha_);
                shBlob->Release();
            }
            if (errBlob) { errBlob->Release(); errBlob = nullptr; }
        }

        D3D11_INPUT_ELEMENT_DESC desc[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D11_INPUT_PER_VERTEX_DATA,   0 },
            { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA,   0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 24, D3D11_INPUT_PER_VERTEX_DATA,   0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1,  0, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
            { "TEXCOORD", 5, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        };
        g_pd3dDevice->CreateInputLayout(desc, 8, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout_);
        vsBlob->Release();
        psBlob->Release();

        D3D11_BUFFER_DESC cbd = {};
        cbd.ByteWidth = sizeof(FloraCB);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_pd3dDevice->CreateBuffer(&cbd, nullptr, &cb_);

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
        rsd.DepthClipEnable = TRUE;
        g_pd3dDevice->CreateRasterizerState(&rsd, &rs_);

        D3D11_DEPTH_STENCIL_DESC dsd = {};
        dsd.DepthEnable = TRUE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        dsd.DepthFunc = D3D11_COMPARISON_LESS;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &ds_);

        initialized_ = true;
        return true;
    }

    bool initialized_ = false;
    ID3D11VertexShader* vs_ = nullptr;
    ID3D11PixelShader* ps_ = nullptr;
    ID3D11PixelShader* psShadowAlpha_ = nullptr;
    ID3D11InputLayout* layout_ = nullptr;
    ID3D11Buffer* cb_ = nullptr;
    ID3D11SamplerState* sampler_ = nullptr;
    ID3D11RasterizerState* rs_ = nullptr;
    ID3D11DepthStencilState* ds_ = nullptr;

    std::unordered_map<std::string, GPUMeshResource> meshCache_;
    std::vector<InstanceDrawGroup> groups_;
    std::unordered_set<std::string> activeMeshNames_;
    uint32_t totalInstances_ = 0;
    uint32_t visibleInstances_ = 0;
    uint32_t culledInstances_ = 0;

    bool shadowsEnabled_ = false;
    DirectX::XMMATRIX shadowLightVP_ = DirectX::XMMatrixIdentity();
    float shadowTexelSize_ = 1.0f / 1024.0f;
    float shadowFadeStart_ = 8.0f;
    float shadowFadeEnd_ = 32.0f;
};

} // namespace WorldEditor
