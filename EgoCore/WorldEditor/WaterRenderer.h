#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include "egostb/lev_reader.hpp"
#include "egostb/water_utils.hpp"
#include "TerrainAssets.h"
#include "EnvironmentSystem.h"
#include "FrustumCuller.h"
#include "FableShaderCommon.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

struct WaterMapInput {
    const egostb::LevData* lev = nullptr;
    const egostb::PrecomputedWaterGrid* waterGrid = nullptr;
    float baseX = 0.0f;
    float baseZ = 0.0f;
    float stepX = 1.0f;
    float stepZ = 1.0f;
    bool isSeaMap = false;
};

struct WaterSurfaceVertex {
    DirectX::XMFLOAT3 pos;
    DirectX::XMFLOAT3 normal;
    float depth;
    float waterType;
    float shoreDist;
};

struct WaterCB {
    DirectX::XMMATRIX viewProj;
    DirectX::XMMATRIX lightViewProj;
    DirectX::XMFLOAT4 lightDir;       // xyz = dir to light, w = animTime
    DirectX::XMFLOAT4 camPos;         // xyz = cam pos, w = bumpStrength
    DirectX::XMFLOAT4 camForward;     // xyz = cam forward, w = horizonUVY
    DirectX::XMFLOAT4 fogColor;       // rgb = fog color, w = fogAlpha
    DirectX::XMFLOAT4 diffuseColor;   // rgb = env diffuse, w = fogStartZ
    DirectX::XMFLOAT4 ambientColor;   // rgb = env ambient, w = fogEndZ
    DirectX::XMFLOAT4 backlightColor; // rgb = env backlight, w = waterReflectionBlend
    DirectX::XMFLOAT4 waterColor;     // rgb = env water color, w = waterAlphaFactor
    DirectX::XMFLOAT4 seaColor;       // rgb = env sea color, w = waterSpecFactor
    DirectX::XMFLOAT4 skyGradTop;     // rgb = env sky top, w = hasSkyEnvMap
    DirectX::XMFLOAT4 skyGradBottom;  // rgb = env sky bottom, w = hasSceneCopy
    DirectX::XMFLOAT4 texFlags;       // x = hasBumpBig, y = hasBumpSmall, z = hasEdgeAlpha, w = hasSurf
    DirectX::XMFLOAT4 extraFlags;     // x = hasIceTex, y = hasIceBump, z = viewportW, w = viewportH
    DirectX::XMFLOAT4 waterEnv1;      // x = refractStart, y = refractEnd, z = flowSpeedFactor, w = oscilationSpeed
    DirectX::XMFLOAT4 waterEnv2;      // x = swellFactor, y = shoreSwellFactor, z = reflectionOffset, w = shadowsEnabled
    DirectX::XMFLOAT4 shadowParams;   // x = shadowFactor, y = fadedShadowFactor, z = fadeStart, w = fadeEnd
    DirectX::XMFLOAT4 shadowInfo;     // x = shadowTexelSize, y/z/w = unused
};

class WaterRenderer {
public:
    float bumpStrength = 1.0f;
    std::string lastError;

    ~WaterRenderer() {
        Shutdown();
    }

    void Shutdown() {
        ClearGeometry();
        ReleaseSceneCopyTarget();
        if (fgVS_) { fgVS_->Release(); fgVS_ = nullptr; }
        if (fgPS_) { fgPS_->Release(); fgPS_ = nullptr; }
        if (fgLayout_) { fgLayout_->Release(); fgLayout_ = nullptr; }
        if (cb_) { cb_->Release(); cb_ = nullptr; }
        if (wrapSampler_) { wrapSampler_->Release(); wrapSampler_ = nullptr; }
        if (clampSampler_) { clampSampler_->Release(); clampSampler_ = nullptr; }
        if (edgeSampler_) { edgeSampler_->Release(); edgeSampler_ = nullptr; }
        if (rs_) { rs_->Release(); rs_ = nullptr; }
        if (fgDepth_) { fgDepth_->Release(); fgDepth_ = nullptr; }
        if (blendState_) { blendState_->Release(); blendState_ = nullptr; }
        initialized_ = false;
    }

    void ClearGeometry() {
        if (fgVB_) { fgVB_->Release(); fgVB_ = nullptr; }
        if (fgIB_) { fgIB_->Release(); fgIB_ = nullptr; }
        fgIndexCount_ = 0;
    }

    uint32_t GetForegroundTriangleCount() const { return fgIndexCount_ / 3; }

    void BuildFromMaps(const std::vector<WaterMapInput>& maps) {
        ClearGeometry();
        if (maps.empty() || !g_pd3dDevice) return;
        EnsureInitialized();

        std::vector<WaterSurfaceVertex> fgVerts;
        std::vector<uint32_t> fgInds;

        // Precompute which maps contain any water so completely dry isolated maps skip extra work
        std::vector<bool> mapHasWater(maps.size(), false);
        for (size_t mi = 0; mi < maps.size(); ++mi) {
            const auto& m = maps[mi];
            if (!m.lev || !m.waterGrid) continue;
            for (const auto& c : m.waterGrid->cells) {
                if (c.hasWater || c.hasWaterFast || c.waterDepth > 0.001f) {
                    mapHasWater[mi] = true;
                    break;
                }
            }
        }

        for (size_t mi = 0; mi < maps.size(); ++mi) {
            const auto& m = maps[mi];
            if (!m.lev || !m.waterGrid) continue;
            const auto& lev = *m.lev;
            const auto& wg = *m.waterGrid;
            if (lev.gridWidth < 2 || lev.gridHeight < 2) continue;

            const int gw = lev.gridWidth;
            const int gh = lev.gridHeight;
            const float mapMinX = m.baseX;
            const float mapMinZ = m.baseZ;
            const float mapMaxX = m.baseX + (gw - 1) * m.stepX;
            const float mapMaxZ = m.baseZ + (gh - 1) * m.stepZ;

            // Skip completely dry maps whose neighboring maps also have no water within 4m
            bool relevantWater = mapHasWater[mi];
            if (!relevantWater) {
                const float padX = m.stepX * 4.5f;
                const float padZ = m.stepZ * 4.5f;
                for (size_t mj = 0; mj < maps.size(); ++mj) {
                    if (mj == mi || !mapHasWater[mj] || !maps[mj].lev) continue;
                    const auto& o = maps[mj];
                    float oMaxX = o.baseX + (o.lev->gridWidth - 1) * o.stepX;
                    float oMaxZ = o.baseZ + (o.lev->gridHeight - 1) * o.stepZ;
                    if (oMaxX >= mapMinX - padX && o.baseX <= mapMaxX + padX &&
                        oMaxZ >= mapMinZ - padZ && o.baseZ <= mapMaxZ + padZ) {
                        relevantWater = true;
                        break;
                    }
                }
            }
            if (!relevantWater) continue;

            // Cross-map WaterCell sampler (matches retail CEngineWorldMap::PeekWaterCell at map seams)
            auto sampleWaterCell = [&](int lx, int ly) -> const egostb::WaterCell& {
                if (lx >= 0 && lx < gw && ly >= 0 && ly < gh) {
                    return wg.cells[static_cast<size_t>(ly) * wg.width + lx];
                }
                float wx = m.baseX + lx * m.stepX;
                float wz = m.baseZ + ly * m.stepZ;
                for (size_t mj = 0; mj < maps.size(); ++mj) {
                    if (mj == mi) continue;
                    const auto& o = maps[mj];
                    if (!o.lev || !o.waterGrid || o.stepX <= 0.0f || o.stepZ <= 0.0f) continue;
                    int ox = static_cast<int>(std::lround((wx - o.baseX) / o.stepX));
                    int oz = static_cast<int>(std::lround((wz - o.baseZ) / o.stepZ));
                    if (ox >= 0 && ox < o.lev->gridWidth && oz >= 0 && oz < o.lev->gridHeight) {
                        return o.waterGrid->cells[static_cast<size_t>(oz) * o.waterGrid->width + ox];
                    }
                }
                return wg.get(lx, ly);
            };

            const size_t gridCount = static_cast<size_t>(gw) * gh;

            // Precompute quantized terrain height at every corner
            std::vector<float> terrainY(gridCount, 0.0f);
            for (int y = 0; y < gh; ++y) {
                for (int x = 0; x < gw; ++x) {
                    float rawH = lev.getCell(x, y).height;
                    terrainY[static_cast<size_t>(y) * gw + x] =
                        static_cast<float>(static_cast<int>(rawH * 128.0f)) * 0.0078125f;
                }
            }

            // Pass 1: Retail Fable CEngineMap::PeekInterpolatedWaterHeight(x, y, 2) (engine_world_map.cpp:477-518)
            // Extends water surface cleanly 2 cells beyond painted water themes into dry shore slopes.
            std::vector<float> pass1H(gridCount, 0.0f);
            std::vector<uint8_t> pass1T(gridCount, 0);
            std::vector<uint8_t> cellIsWet(gridCount, 0);
            for (int y = 0; y < gh; ++y) {
                for (int x = 0; x < gw; ++x) {
                    const auto& wc = wg.get(x, y);
                    if (wc.hasWater || wc.waterDepth > 0.001f) {
                        cellIsWet[static_cast<size_t>(y) * gw + x] = 1;
                    }
                }
            }

            for (int y = 0; y < gh; ++y) {
                for (int x = 0; x < gw; ++x) {
                    size_t idx = static_cast<size_t>(y) * gw + x;
                    int x0 = x - 2, x1 = x + 2;
                    int y0 = y - 2, y1 = y + 2;

                    const auto& selfWc = sampleWaterCell(x, y);
                    if (!selfWc.hasWater) {
                        bool found = false;
                        int bestDistSq = 999;
                        int bestI = x, bestJ = y;
                        for (int iy = y - 2; iy <= y + 2; ++iy) {
                            for (int ix = x - 2; ix <= x + 2; ++ix) {
                                const auto& nc = sampleWaterCell(ix, iy);
                                if (nc.hasWaterFast || nc.waterDepth > 0.001f) {
                                    int d2 = (ix - x) * (ix - x) + (iy - y) * (iy - y);
                                    if (!found || d2 < bestDistSq) {
                                        found = true;
                                        bestDistSq = d2;
                                        bestI = ix;
                                        bestJ = iy;
                                    }
                                }
                            }
                        }
                        if (!found) continue;
                        x0 = bestI - 2; x1 = bestI + 2;
                        y0 = bestJ - 2; y1 = bestJ + 2;
                    }

                    double totalH = 0.0;
                    double totalW = 0.0;
                    int typeCounts[9] = {};
                    for (int iy = y0; iy <= y1; ++iy) {
                        for (int ix = x0; ix <= x1; ++ix) {
                            const auto& wc = sampleWaterCell(ix, iy);
                            if (wc.waterDepth > 0.001f) {
                                totalH += static_cast<double>(wc.waterHeight);
                                totalW += 1.0;
                            }
                            uint8_t wt = (wc.dominantType != 0 && wc.dominantType != 7) ? wc.dominantType : wc.waterType;
                            if (wt > 0 && wt < 9 && wt != 7) typeCounts[wt]++;
                        }
                    }

                    if (totalW > 0.0) {
                        pass1H[idx] = static_cast<float>(totalH / totalW);
                        uint8_t bestT = selfWc.dominantType;
                        if (bestT == 0 || bestT == 7) {
                            int bestCnt = 0;
                            for (uint8_t t = 1; t < 9; ++t) {
                                if (t != 7 && typeCounts[t] > bestCnt) {
                                    bestCnt = typeCounts[t];
                                    bestT = t;
                                }
                            }
                        }
                        pass1T[idx] = (bestT > 0 && bestT != 7) ? bestT : 1;
                    }
                }
            }

            // Pass 2: Retail Fable CWaterPatchMesh::FindCorrectWaterLevel (engine_water_patch.cpp:224-249)
            // Extends water surface an additional 2 cells into gentle shoreline slopes (e.g. Oakvale beaches)
            // so the water plane always slices cleanly into the terrain bank with zero shoreline holes.
            std::vector<float> interpWaterH = pass1H;
            std::vector<uint8_t> interpWaterT = pass1T;
            for (int y = 0; y < gh; ++y) {
                for (int x = 0; x < gw; ++x) {
                    size_t idx = static_cast<size_t>(y) * gw + x;
                    if (pass1H[idx] > 0.001f) continue;

                    double totalH = 0.0;
                    double totalW = 0.0;
                    int typeCounts[9] = {};
                    int cx0 = (std::max)(0, x - 2), cx1 = (std::min)(gw - 1, x + 2);
                    int cy0 = (std::max)(0, y - 2), cy1 = (std::min)(gh - 1, y + 2);
                    for (int iy = cy0; iy <= cy1; ++iy) {
                        for (int ix = cx0; ix <= cx1; ++ix) {
                            size_t nIdx = static_cast<size_t>(iy) * gw + ix;
                            if (pass1H[nIdx] > 0.001f) {
                                totalH += static_cast<double>(pass1H[nIdx]);
                                totalW += 1.0;
                                uint8_t wt = pass1T[nIdx];
                                if (wt > 0 && wt < 9 && wt != 7) typeCounts[wt]++;
                            }
                        }
                    }
                    if (totalW > 0.0) {
                        interpWaterH[idx] = static_cast<float>(totalH / totalW);
                        uint8_t bestT = 1;
                        int bestCnt = 0;
                        for (uint8_t t = 1; t < 9; ++t) {
                            if (t != 7 && typeCounts[t] > bestCnt) {
                                bestCnt = typeCounts[t];
                                bestT = t;
                            }
                        }
                        interpWaterT[idx] = bestT;
                    }
                }
            }

            // Precompute approximate distance to nearest dry/above-water corner for each submerged corner
            std::vector<float> shoreDists(gridCount, 0.0f);
            for (int y = 0; y < gh; ++y) {
                for (int x = 0; x < gw; ++x) {
                    size_t idx = static_cast<size_t>(y) * gw + x;
                    if (interpWaterH[idx] <= 0.001f || interpWaterH[idx] <= terrainY[idx]) continue;

                    float minDistSq = 64.0f; // cap search at 8m
                    constexpr int kSearchR = 5;
                    for (int dy = -kSearchR; dy <= kSearchR; ++dy) {
                        int ny = y + dy;
                        if (ny < 0 || ny >= gh) continue;
                        for (int dx = -kSearchR; dx <= kSearchR; ++dx) {
                            int nx = x + dx;
                            if (nx < 0 || nx >= gw) continue;
                            size_t nIdx = static_cast<size_t>(ny) * gw + nx;
                            if (interpWaterH[nIdx] <= 0.001f || interpWaterH[nIdx] <= terrainY[nIdx]) {
                                float fx = dx * m.stepX;
                                float fz = dy * m.stepZ;
                                float dSq = fx * fx + fz * fz;
                                if (dSq < minDistSq) minDistSq = dSq;
                            }
                        }
                    }
                    shoreDists[idx] = std::sqrt(minDistSq);
                }
            }

            std::vector<uint32_t> vertRemap(gridCount, UINT32_MAX);
            std::vector<uint8_t> vertType(gridCount, 0);

            for (int y = 0; y < gh - 1; ++y) {
                for (int x = 0; x < gw - 1; ++x) {
                    size_t c00 = static_cast<size_t>(y) * gw + x;
                    size_t c10 = c00 + 1;
                    size_t c01 = static_cast<size_t>(y + 1) * gw + x;
                    size_t c11 = c01 + 1;

                    float h00 = interpWaterH[c00];
                    float h10 = interpWaterH[c10];
                    float h01 = interpWaterH[c01];
                    float h11 = interpWaterH[c11];

                    if (h00 <= 0.001f && h10 <= 0.001f && h01 <= 0.001f && h11 <= 0.001f) continue;

                    // Emit any quad that either touches a wet theme corner OR has extrapolated water above (or within 5cm of)
                    // the terrain surface — matches retail CWaterPatchMesh shoreline slicing with zero underwater shore holes.
                    bool anyWetCorner = cellIsWet[c00] || cellIsWet[c10] || cellIsWet[c01] || cellIsWet[c11];
                    bool anyAboveGround =
                        (h00 > 0.001f && h00 > terrainY[c00] - 0.05f) ||
                        (h10 > 0.001f && h10 > terrainY[c10] - 0.05f) ||
                        (h01 > 0.001f && h01 > terrainY[c01] - 0.05f) ||
                        (h11 > 0.001f && h11 > terrainY[c11] - 0.05f);
                    if (!anyWetCorner && !anyAboveGround) continue;

                    float wetSum = 0.0f;
                    int wetCnt = 0;
                    uint8_t quadType = 1;
                    auto accumWet = [&](float h, uint8_t t) {
                        if (h > 0.001f) {
                            wetSum += h;
                            wetCnt++;
                            if (t > 0 && t != 7) quadType = t;
                        }
                    };
                    accumWet(h00, interpWaterT[c00]);
                    accumWet(h10, interpWaterT[c10]);
                    accumWet(h01, interpWaterT[c01]);
                    accumWet(h11, interpWaterT[c11]);
                    float fallbackH = (wetCnt > 0) ? (wetSum / wetCnt) : 0.0f;

                    auto emitCorner = [&](int cx, int cy, size_t cellIdx) -> uint32_t {
                        bool hasInterp = (interpWaterH[cellIdx] > 0.001f);
                        uint8_t wtByte = (hasInterp && interpWaterT[cellIdx] > 0) ? interpWaterT[cellIdx] : quadType;
                        if (hasInterp && vertRemap[cellIdx] != UINT32_MAX && vertType[cellIdx] == wtByte) {
                            return vertRemap[cellIdx];
                        }

                        float wx = m.baseX + cx * m.stepX;
                        float wz = m.baseZ + cy * m.stepZ;
                        float wy = hasInterp ? interpWaterH[cellIdx] : fallbackH;
                        // Signed depth: crosses 0.0 at exact waterline intersection so dry bank edges never get a bright skirt (#14)
                        float depth = wy - terrainY[cellIdx];
                        float sd = hasInterp ? shoreDists[cellIdx] : 0.0f;

                        uint32_t vIdx = static_cast<uint32_t>(fgVerts.size());
                        fgVerts.push_back({ { wx, wy, wz }, { 0.0f, 1.0f, 0.0f }, depth, static_cast<float>(wtByte), sd });
                        if (hasInterp && vertRemap[cellIdx] == UINT32_MAX) {
                            vertRemap[cellIdx] = vIdx;
                            vertType[cellIdx] = wtByte;
                        }
                        return vIdx;
                    };

                    uint32_t i00 = emitCorner(x, y, c00);
                    uint32_t i10 = emitCorner(x + 1, y, c10);
                    uint32_t i01 = emitCorner(x, y + 1, c01);
                    uint32_t i11 = emitCorner(x + 1, y + 1, c11);

                    // Match terrain mesh diagonal (i00, i01, i10), (i10, i01, i11) so shallow streams never Z-poke
                    fgInds.push_back(i00); fgInds.push_back(i01); fgInds.push_back(i10);
                    fgInds.push_back(i10); fgInds.push_back(i01); fgInds.push_back(i11);
                }
            }
        }

        if (!fgVerts.empty() && !fgInds.empty()) {
            fgMin_ = {  1e9f,  1e9f,  1e9f };
            fgMax_ = { -1e9f, -1e9f, -1e9f };
            for (const auto& v : fgVerts) {
                fgMin_.x = (std::min)(fgMin_.x, v.pos.x);
                fgMin_.y = (std::min)(fgMin_.y, v.pos.y - 1.5f);
                fgMin_.z = (std::min)(fgMin_.z, v.pos.z);
                fgMax_.x = (std::max)(fgMax_.x, v.pos.x);
                fgMax_.y = (std::max)(fgMax_.y, v.pos.y + 1.5f);
                fgMax_.z = (std::max)(fgMax_.z, v.pos.z);
            }
            D3D11_BUFFER_DESC vbd = {};
            vbd.ByteWidth = static_cast<UINT>(fgVerts.size() * sizeof(WaterSurfaceVertex));
            vbd.Usage = D3D11_USAGE_IMMUTABLE;
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA vinit = { fgVerts.data(), 0, 0 };

            D3D11_BUFFER_DESC ibd = {};
            ibd.ByteWidth = static_cast<UINT>(fgInds.size() * sizeof(uint32_t));
            ibd.Usage = D3D11_USAGE_IMMUTABLE;
            ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA iinit = { fgInds.data(), 0, 0 };

            if (SUCCEEDED(g_pd3dDevice->CreateBuffer(&vbd, &vinit, &fgVB_)) &&
                SUCCEEDED(g_pd3dDevice->CreateBuffer(&ibd, &iinit, &fgIB_))) {
                fgIndexCount_ = static_cast<uint32_t>(fgInds.size());
            }
            else {
                if (fgVB_) { fgVB_->Release(); fgVB_ = nullptr; }
                if (fgIB_) { fgIB_->Release(); fgIB_ = nullptr; }
            }
        }
    }

    bool HasVisibleWater(const FrustumCuller& frustum, bool enableCull = true) const {
        if (fgIndexCount_ == 0 || !fgVB_ || !fgIB_) return false;
        if (!enableCull) return true;
        return frustum.TestAABB(fgMin_, fgMax_);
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
        float horizonUVY,
        const EvaluatedEnvironment& env,
        TerrainAssets* assets,
        ID3D11Texture2D* mainRtTex,
        ID3D11ShaderResourceView* skyEnvMapSRV,
        int rtW,
        int rtH,
        float animTime)
    {
        if (!g_pd3dDeviceContext || !EnsureInitialized()) return;
        if (fgIndexCount_ == 0 || !fgVB_ || !fgIB_) return;

        ID3D11ShaderResourceView* bumpBigSRV = assets ? assets->GetOrCreateStandaloneTextureSRV(env.waterBumpBigTex) : nullptr;
        ID3D11ShaderResourceView* bumpSmallSRV = assets ? assets->GetOrCreateStandaloneTextureSRV(env.waterBumpSmallTex) : nullptr;
        if (!bumpBigSRV && assets) bumpBigSRV = assets->GetOrCreateStandaloneTextureSRV(env.waterBumpTex);
        if (!bumpSmallSRV) bumpSmallSRV = bumpBigSRV;
        ID3D11ShaderResourceView* edgeAlphaSRV = assets ? assets->GetOrCreateStandaloneTextureSRV(env.waterEdgeAlphaTex) : nullptr;
        ID3D11ShaderResourceView* surfSRV = assets ? assets->GetOrCreateStandaloneTextureSRV(env.waterSurfTex) : nullptr;
        ID3D11ShaderResourceView* iceSRV = assets ? assets->GetOrCreateStandaloneTextureSRV(env.iceTex) : nullptr;
        ID3D11ShaderResourceView* iceBumpSRV = assets ? assets->GetOrCreateStandaloneTextureSRV(env.iceBumpTex) : nullptr;
        ID3D11ShaderResourceView* waterEnvOverlaySRV = assets ? assets->GetOrCreateStandaloneTextureSRV(env.waterEnvMapOverlayTex) : nullptr;

        // Capture current RT into sceneCopySRV_ before drawing foreground water
        bool hasSceneCopy = false;
        if (mainRtTex && EnsureSceneCopyTarget(rtW, rtH)) {
            g_pd3dDeviceContext->CopyResource(sceneCopyTex_, mainRtTex);
            hasSceneCopy = (sceneCopySRV_ != nullptr);
        }

        // Upload WaterCB
        {
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                auto* cb = reinterpret_cast<WaterCB*>(mapped.pData);
                cb->viewProj = vpMatTransposed;
                cb->lightViewProj = shadowLightVP_;
                cb->lightDir = { env.activeLightDir.x, env.activeLightDir.y, env.activeLightDir.z, animTime };
                cb->camPos = { camPos.x, camPos.y, camPos.z, bumpStrength };
                cb->camForward = { camForward.x, camForward.y, camForward.z, horizonUVY };
                cb->fogColor = { env.fogColor.x, env.fogColor.y, env.fogColor.z, env.fogAlpha };
                cb->diffuseColor = { env.diffuseColor.x, env.diffuseColor.y, env.diffuseColor.z, env.fogStartZ };
                cb->ambientColor = { env.ambientColor.x, env.ambientColor.y, env.ambientColor.z, env.fogEndZ };
                cb->backlightColor = { env.backlightColor.x, env.backlightColor.y, env.backlightColor.z, env.waterReflectionBlend };
                cb->waterColor = { env.waterColor.x, env.waterColor.y, env.waterColor.z, env.waterAlphaFactor };
                // Retail Fable WATER_MAX_SPECULAR_HIGHTLIGHT_FACTOR = 4.0f (engine_water_renderer.cpp:143)
                cb->seaColor = { env.seaColor.x, env.seaColor.y, env.seaColor.z, std::clamp(env.waterSpecFactor, 0.0f, 4.0f) };
                cb->skyGradTop = { env.skyGradTop.x, env.skyGradTop.y, env.skyGradTop.z, skyEnvMapSRV ? 1.0f : 0.0f };
                cb->skyGradBottom = { env.skyGradBottom.x, env.skyGradBottom.y, env.skyGradBottom.z, hasSceneCopy ? 1.0f : 0.0f };
                cb->texFlags = {
                    bumpBigSRV ? 1.0f : 0.0f,
                    bumpSmallSRV ? 1.0f : 0.0f,
                    edgeAlphaSRV ? 1.0f : 0.0f,
                    surfSRV ? 1.0f : 0.0f
                };
                cb->extraFlags = {
                    iceSRV ? 1.0f : 0.0f,
                    iceBumpSRV ? 1.0f : 0.0f,
                    static_cast<float>(rtW),
                    static_cast<float>(rtH)
                };
                cb->waterEnv1 = {
                    env.waterRefractionBlendStart,
                    env.waterRefractionBlendEnd,
                    env.waterFlowSpeedFactor,
                    env.waterOscilationSpeed
                };
                cb->waterEnv2 = {
                    env.waterSwellFactor,
                    env.waterShoreSwellFactor,
                    env.waterReflectionOffset,
                    shadowsEnabled_ ? 1.0f : 0.0f
                };
                cb->shadowParams = { env.shadowFactor, env.fadedShadowFactor, shadowFadeStart_, shadowFadeEnd_ };
                cb->shadowInfo = { shadowTexelSize_, env.rainStrength, waterEnvOverlaySRV ? 1.0f : 0.0f, 0.0f };
                g_pd3dDeviceContext->Unmap(cb_, 0);
            }
        }

        ID3D11SamplerState* samplers[3] = { wrapSampler_, clampSampler_, edgeSampler_ };
        g_pd3dDeviceContext->PSSetSamplers(0, 3, samplers);
        g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->RSSetState(rs_);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        ID3D11ShaderResourceView* srvs[9] = {
            bumpBigSRV,
            bumpSmallSRV,
            skyEnvMapSRV,
            hasSceneCopy ? sceneCopySRV_ : nullptr,
            edgeAlphaSRV,
            surfSRV,
            iceSRV,
            iceBumpSRV,
            waterEnvOverlaySRV
        };
        g_pd3dDeviceContext->PSSetShaderResources(0, 9, srvs);
        g_pd3dDeviceContext->IASetInputLayout(fgLayout_);
        g_pd3dDeviceContext->VSSetShader(fgVS_, nullptr, 0);
        g_pd3dDeviceContext->PSSetShader(fgPS_, nullptr, 0);
        g_pd3dDeviceContext->OMSetDepthStencilState(fgDepth_, 0);
        g_pd3dDeviceContext->OMSetBlendState(blendState_, nullptr, 0xFFFFFFFF);

        UINT stride = sizeof(WaterSurfaceVertex);
        UINT offset = 0;
        g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &fgVB_, &stride, &offset);
        g_pd3dDeviceContext->IASetIndexBuffer(fgIB_, DXGI_FORMAT_R32_UINT, 0);
        g_pd3dDeviceContext->DrawIndexed(fgIndexCount_, 0, 0);

        ID3D11ShaderResourceView* nullSRVs[9] = {};
        g_pd3dDeviceContext->PSSetShaderResources(0, 9, nullSRVs);
    }

private:
    void ReleaseSceneCopyTarget() {
        if (sceneCopySRV_) { sceneCopySRV_->Release(); sceneCopySRV_ = nullptr; }
        if (sceneCopyTex_) { sceneCopyTex_->Release(); sceneCopyTex_ = nullptr; }
        copyW_ = 0;
        copyH_ = 0;
    }

    bool EnsureSceneCopyTarget(int w, int h) {
        if (copyW_ == w && copyH_ == h && sceneCopyTex_ && sceneCopySRV_) return true;
        ReleaseSceneCopyTarget();
        if (!g_pd3dDevice || w <= 0 || h <= 0) return false;

        D3D11_TEXTURE2D_DESC td = {};
        td.Width = static_cast<UINT>(w);
        td.Height = static_cast<UINT>(h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        if (FAILED(g_pd3dDevice->CreateTexture2D(&td, nullptr, &sceneCopyTex_))) return false;
        if (FAILED(g_pd3dDevice->CreateShaderResourceView(sceneCopyTex_, nullptr, &sceneCopySRV_))) {
            ReleaseSceneCopyTarget();
            return false;
        }
        copyW_ = w;
        copyH_ = h;
        return true;
    }

    bool EnsureInitialized() {
        if (initialized_) return true;
        if (!g_pd3dDevice) return false;

        static const std::string kWaterShaderSrcStr = std::string(R"(
            cbuffer WaterCB : register(b0) {
                matrix ViewProj;
                matrix LightViewProj;
                float4 LightDir;       // xyz = dir to light, w = animTime
                float4 CamPos;         // xyz = cam pos, w = bumpStrength
                float4 CamForward;     // xyz = cam forward, w = horizonUVY
                float4 FogColor;       // rgb = fog color, w = fogAlpha
                float4 DiffuseColor;   // rgb = env diffuse, w = fogStartZ
                float4 AmbientColor;   // rgb = env ambient, w = fogEndZ
                float4 BacklightColor; // rgb = env backlight, w = waterReflectionBlend
                float4 WaterColor;     // rgb = env water color, w = waterAlphaFactor
                float4 SeaColor;       // rgb = env sea color, w = waterSpecFactor
                float4 SkyGradTop;     // rgb = env sky top, w = hasSkyEnvMap
                float4 SkyGradBottom;  // rgb = env sky bottom, w = hasSceneCopy
                float4 TexFlags;       // x = bumpBig, y = bumpSmall, z = edgeAlpha, w = surf
                float4 ExtraFlags;     // x = iceTex, y = iceBump, z = vpW, w = vpH
                float4 WaterEnv1;      // x = refractStart, y = refractEnd, z = flowSpeedFactor, w = oscilationSpeed
                float4 WaterEnv2;      // x = swellFactor, y = shoreSwellFactor, z = reflectionOffset, w = shadowsEnabled
                float4 ShadowParams;   // x = shadowFactor, y = fadedShadowFactor, z = fadeStart, w = fadeEnd
                float4 ShadowInfo;     // x = shadowTexelSize, y = rainStrength, z = hasEnvOverlay, w = unused
            };

            Texture2D BumpBigTex         : register(t0);
            Texture2D BumpSmallTex       : register(t1);
            Texture2D SkyEnvMap          : register(t2);
            Texture2D SceneCopyTex       : register(t3);
            Texture2D EdgeAlphaTex       : register(t4);
            Texture2D SurfTex            : register(t5);
            Texture2D IceTex             : register(t6);
            Texture2D IceBumpTex         : register(t7);
            Texture2D WaterEnvOverlayTex : register(t8);
            Texture2D ShadowMapTex       : register(t10);

            SamplerState WrapSampler  : register(s0);
            SamplerState ClampSampler : register(s1);
            SamplerState EdgeSampler  : register(s2); // U=Clamp, V=Wrap (CEngineWaterRenderer stage 3)
            SamplerComparisonState ShadowSampler : register(s10);
        )") + GetFableShadowPCF19HLSL() + R"(

            struct FgVSIn {
                float3 pos       : POSITION;
                float3 normal    : NORMAL;
                float  depth     : TEXCOORD0;
                float  waterType : TEXCOORD1;
                float  shoreDist : TEXCOORD2;
            };

            struct FgPSIn {
                float4 svPos     : SV_POSITION;
                float4 clipPos   : TEXCOORD0;
                float3 worldPos  : TEXCOORD1;
                float3 normal    : TEXCOORD2;
                float  depth     : TEXCOORD3;
                float  waterType : TEXCOORD4;
                float  shoreDist : TEXCOORD5;
            };

            // Matches SkyRenderer::RenderEnvironmentMap (XMMatrixLookAtLH(0, +Y, +Z), FOV 120 deg)
            // View basis: xAxis = (-1, 0, 0), yAxis = (0, 0, 1), zAxis = (0, 1, 0)
            float2 EnvDirToUV(float3 refl) {
                float upY = max(0.08f, refl.y);
                float projScale = 0.57735027f; // 1 / tan(60 deg)
                float2 ndc = float2(-refl.x, refl.z) * (projScale / upY);
                return float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f);
            }

            float2 SampleDualBump(float2 worldXZ, float span, float t) {
                if (TexFlags.x > 0.5f) {
                    // CEngineWaterSettings: BumpMapSpeed0=0.10, BumpMapSpeed1=0.05, driven by WaterFlowSpeedFactor
                    float flow = WaterEnv1.z;
                    float2 uv0 = worldXZ * span + float2(t * 0.10f * flow, t * 0.068f * flow);
                    float2 uv1 = worldXZ * (span * 1.45f) + float2(-t * 0.05f * flow, t * 0.084f * flow);
                    float2 b0 = BumpBigTex.Sample(WrapSampler, uv0).rg;
                    float2 b1 = (TexFlags.y > 0.5f) ? BumpSmallTex.Sample(WrapSampler, uv1).rg : b0;
                    return (b0 + b1) - 1.0f;
                }
                float rx = sin(worldXZ.x * 0.85f + t * 2.1f) * cos(worldXZ.y * 0.70f - t * 1.4f);
                float rz = cos(worldXZ.x * 0.65f - t * 1.6f) * sin(worldXZ.y * 0.90f + t * 1.9f);
                return float2(rx, rz) * 0.35f;
            }

            // Multi-cell expanding rain ripples on water surface (PSHADER_WATER_BUMPMAP_RAIN)
            float2 EvalRainRippleLayer(float2 p, float t, float seed) {
                float2 cell = floor(p);
                float2 f = frac(p);
                float h1 = frac(sin(dot(cell + seed, float2(127.1f, 311.7f))) * 43758.5453f);
                float h2 = frac(sin(dot(cell + seed, float2(269.5f, 183.3f))) * 43758.5453f);
                float h3 = frac(sin(dot(cell + seed, float2(419.2f, 371.9f))) * 43758.5453f);
                float2 center = float2(0.22f + 0.56f * h1, 0.22f + 0.56f * h2);
                float phase = frac(t * (0.85f + 0.45f * h3) + h1 * 3.17f);
                float2 diff = f - center;
                float dist = length(diff);
                float radius = phase * 0.44f;
                float band = abs(dist - radius);
                float wave = sin((dist - radius) * 34.0f) * exp(-band * 16.0f) * (1.0f - phase) * smoothstep(0.0f, 0.08f, phase);
                return (dist > 0.001f) ? (diff / dist) * wave : float2(0.0f, 0.0f);
            }

            float2 ComputeRainRipples(float2 worldXZ, float t, float rainStr, float camDist) {
                float distFade = saturate(1.0f - camDist / 45.0f);
                if (rainStr <= 0.01f || distFade <= 0.001f) return float2(0.0f, 0.0f);
                float2 r0 = EvalRainRippleLayer(worldXZ * 0.72f, t, 1.3f);
                float2 r1 = EvalRainRippleLayer(worldXZ * 1.08f + float2(3.7f, 1.9f), t * 1.15f + 0.37f, 7.1f);
                float2 r2 = EvalRainRippleLayer(worldXZ * 1.45f + float2(-2.1f, 5.3f), t * 1.30f + 0.71f, 13.7f);
                return (r0 + r1 * 0.85f + r2 * 0.65f) * (0.14f * saturate(rainStr) * distFade);
            }

            float3 SampleSkyReflect(float3 refl, float2 bumpOffset) {
                float3 grad = lerp(SkyGradBottom.rgb, SkyGradTop.rgb, saturate(refl.y * 0.85f + 0.15f));
                float3 res = grad;
                float2 uv = EnvDirToUV(refl) + bumpOffset;
                if (SkyGradTop.w > 0.5f) {
                    float3 envSample = SkyEnvMap.Sample(ClampSampler, clamp(uv, 0.01f, 0.99f)).rgb;
                    float edge = max(abs(uv.x - 0.5f), abs(uv.y - 0.5f)) * 2.0f;
                    float coneMask = 1.0f - smoothstep(0.82f, 1.02f, edge);
                    res = lerp(grad, envSample, coneMask);
                }
                // Retail WaterEnvMapOverlayTexture blend onto reflection map
                if (ShadowInfo.z > 0.5f) {
                    float4 ov = WaterEnvOverlayTex.Sample(WrapSampler, uv);
                    float ovAlpha = (ov.a < 0.98f) ? ov.a : 0.25f;
                    res = lerp(res, ov.rgb, saturate(ovAlpha * 0.45f));
                }
                return res;
            }

            float3 ApplyWaterFog(float3 col, float3 worldPos) {
                // Exact Fable view-space Z linear fog (engine_lighting.cpp:752)
                float viewZ = dot(worldPos - CamPos.xyz, CamForward.xyz);
                float fogSpan = max(1.0f, AmbientColor.w - DiffuseColor.w);
                float fogFactor = saturate((viewZ - DiffuseColor.w) / fogSpan) * FogColor.w;
                return lerp(col, FogColor.rgb, fogFactor);
            }

            FgPSIn WaterVS(FgVSIn i) {
                FgPSIn o;
                float3 p = i.pos;

                // Retail Fable vertex swell driven by WaterOscilationSpeed, WaterSwellFactor, WaterShoreSwellFactor (#11)
                if (i.waterType < 7.5f && i.depth > 0.15f) {
                    float dist = length(p - CamPos.xyz);
                    float distFade = saturate(1.0f - dist / 220.0f);
                    float depthFade = saturate((i.depth - 0.15f) * 1.5f);
                    float oscSpeed = max(0.0f, WaterEnv1.w) * 37.0f;
                    float wavePhase = LightDir.w * oscSpeed + p.x * 0.35f + p.z * 0.28f;
                    float amp = lerp(WaterEnv2.y, WaterEnv2.x, saturate(i.shoreDist * 0.35f)) * CamPos.w;
                    p.y += sin(wavePhase) * amp * distFade * depthFade;
                }

                o.worldPos = p;
                o.svPos = mul(float4(p, 1.0f), ViewProj);
                o.clipPos = o.svPos;
                o.normal = i.normal;
                o.depth = i.depth;
                o.waterType = i.waterType;
                o.shoreDist = i.shoreDist;
                return o;
            }
        )" + R"(
            float4 WaterPS(FgPSIn i) : SV_TARGET {
                float t = LightDir.w;
                float wt = i.waterType;
                float3 v = normalize(CamPos.xyz - i.worldPos);
                float3 l = normalize(LightDir.xyz);

                // 1. Ice pass (matches 79/80_PSHADER_ICE_FOREGROUND[_SHADOWED])
                if (wt > 7.5f) {
                    float3 n = normalize(i.normal);
                    if (ExtraFlags.y > 0.5f) {
                        float2 ib = IceBumpTex.Sample(WrapSampler, i.worldPos.xz * 0.125f).rg * 2.0f - 1.0f;
                        n = normalize(n + float3(ib.x, 0.0f, ib.y) * (0.18f * CamPos.w));
                    }
                    float ndl = max(0.0f, dot(n, l));
                    ndl = ndl * ndl;
                    float backNdl = max(0.0f, -dot(n, l));
                    float3 iceTex = (ExtraFlags.x > 0.5f)
                        ? IceTex.Sample(WrapSampler, i.worldPos.xz * 0.125f).rgb
                        : float3(0.70f, 0.84f, 0.94f);
                    float3 iceLight;
                    if (WaterEnv2.w > 0.5f) {
                        float distCam = length(i.worldPos - CamPos.xyz);
                        float shadowFade = saturate((ShadowParams.w - distCam) / max(0.001f, ShadowParams.w - ShadowParams.z));
                        float pcf = (shadowFade > 0.001f && ndl > 0.001f) ? SampleFableShadowPCF19(i.worldPos, LightViewProj, ShadowInfo.x, 0.0006f) : 1.0f;
                        float sf = 1.0f - ShadowParams.x;
                        float stdFactor = 1.0f - ShadowParams.y - sf;
                        float baseDiff = shadowFade * stdFactor + ShadowParams.y;
                        float shadDiff = shadowFade * sf;
                        iceLight = AmbientColor.rgb + BacklightColor.rgb * backNdl + DiffuseColor.rgb * ndl * (baseDiff + shadDiff * pcf);
                    } else {
                        iceLight = AmbientColor.rgb + DiffuseColor.rgb * ndl + BacklightColor.rgb * backNdl;
                    }
                    float3 litIce = saturate(iceTex * saturate(iceLight) * 2.0f);

                    float3 refl = reflect(-v, n);
                    float3 skyRefl = SampleSkyReflect(refl, float2(0.0f, 0.0f));
                    float fresnel = saturate(0.15f + pow(1.0f - saturate(dot(n, v)), 3.0f) * 0.55f);
                    float3 col = lerp(litIce, skyRefl, fresnel * 0.5f);
                    col = ApplyWaterFog(col, i.worldPos);
                    clip(i.depth + 0.01f);
                    float edge = saturate(max(0.0f, i.depth) * 3.0f);
                    return float4(col, clamp(0.88f * edge, 0.05f, 0.96f));
                }

                bool isSea = (wt > 2.5f && wt < 5.5f);
                bool isNonReflectiveSea = (wt > 4.5f && wt < 5.5f);
                float bumpSpan = isSea ? 0.10f : 0.15f; // SeaBumpmapSpan=0.10, BumpmapSpan=0.15
                float camDistWater = length(i.worldPos - CamPos.xyz);
                float2 bumpXY = SampleDualBump(i.worldPos.xz, bumpSpan, t) * ((isSea ? 0.14f : 0.16f) * CamPos.w);
                if (ShadowInfo.y > 0.01f) {
                    bumpXY += ComputeRainRipples(i.worldPos.xz, t, ShadowInfo.y, camDistWater) * CamPos.w;
                }
                float3 n = normalize(float3(bumpXY.x, 1.0f, bumpXY.y));

                float3 refl = reflect(-v, n);
                float reflOffScale = max(0.0f, WaterEnv2.z) * 55.0f;
                float3 skyRefl = SampleSkyReflect(refl, bumpXY * reflOffScale);

                float2 screenUV = float2(
                    (i.clipPos.x / max(0.0001f, i.clipPos.w)) * 0.5f + 0.5f,
                    -(i.clipPos.y / max(0.0001f, i.clipPos.w)) * 0.5f + 0.5f
                );

                // Fable LUT water/sea colors (rows 17/18) already carry time-of-day brightness
                float tintBlend = saturate(BacklightColor.w * 0.7f);

                // 2. Seas (matches 82_PSHADER_SEA_FOREGROUND_REFLECTIVE & 83_PSHADER_SEA_FOREGROUND_NON_REFLECTIVE)
                if (isSea) {
                    float3 reflCol = skyRefl;
                    if (!isNonReflectiveSea && SkyGradBottom.w > 0.5f) {
                        float horizonY = CamForward.w;
                        float reflDistort = max(0.0f, WaterEnv2.z) * 5.0f;
                        float reflX = screenUV.x + bumpXY.x * reflDistort;
                        float reflY = 2.0f * horizonY - screenUV.y + bumpXY.y * (reflDistort * 1.4f);
                        float pitchFadeDown = smoothstep(-0.55f, -0.12f, CamForward.y);
                        float pitchFadeUp   = smoothstep( 0.42f,  0.12f, CamForward.y);
                        float aboveHorizon  = smoothstep(horizonY, horizonY - 0.06f, reflY);
                        float edgeMaskX = smoothstep(0.0f, 0.10f, reflX) * smoothstep(1.0f, 0.90f, reflX);
                        float edgeMaskY = smoothstep(0.0f, 0.12f, reflY) * smoothstep(1.0f, 0.88f, reflY);
                        float grazingFade = smoothstep(0.78f, 0.25f, saturate(dot(n, v)));
                        float sceneReflWeight = edgeMaskX * edgeMaskY * aboveHorizon * pitchFadeDown * pitchFadeUp * grazingFade * 0.32f;
                        float3 sceneRefl = SceneCopyTex.Sample(ClampSampler, clamp(float2(reflX, reflY), 0.004f, 0.996f)).rgb;
                        reflCol = lerp(skyRefl, sceneRefl, sceneReflWeight);
                    }

                    // Vanilla 83_PSHADER_SEA / 91_PSHADER_WATER_SKY_MAP: lerp(env, seaColor, tintBlend)
                    float3 col = lerp(reflCol, SeaColor.rgb, tintBlend);

                    // Subtle sun specular highlight on waves
                    float3 h = normalize(l + v);
                    float spec = pow(saturate(dot(n, h)), 64.0f) * 0.45f * SeaColor.w;
                    col += DiffuseColor.rgb * spec;

                    // Coastal Surf Wake Foam on reflective sea (82_PSHADER_SEA_FOREGROUND_REFLECTIVE)
                    if (!isNonReflectiveSea && TexFlags.w > 0.5f && i.depth < 2.2f) {
                        float2 surfUV = float2(
                            (i.worldPos.x + i.worldPos.z) * 0.05f,
                            i.depth * 0.15f - t * 0.12f
                        );
                        float4 surf = SurfTex.Sample(WrapSampler, surfUV);
                        float wakeMask = saturate((2.0f - i.depth) * 0.5f) * saturate(i.depth * 4.0f) * surf.a;
                        col = lerp(col, surf.rgb, wakeMask);
                    }

                    col = ApplyWaterFog(col, i.worldPos);
                    clip(i.depth + 0.01f);
                    float seaEdge = saturate(max(0.0f, i.depth) * 3.5f);
                    return float4(col, seaEdge);
                }

                // 3. Lakes & Rivers (matches 76_PSHADER_WATER_FOREGROUND + 77_PSHADER_WATER_REFRACTION_FOREGROUND)
                float3 rawRefl = skyRefl;
                if (SkyGradBottom.w > 0.5f) {
                    float horizonY = CamForward.w;
                    float reflDistort = max(0.0f, WaterEnv2.z) * 5.0f;
                    float reflX = screenUV.x + bumpXY.x * reflDistort;
                    float reflY = 2.0f * horizonY - screenUV.y + bumpXY.y * (reflDistort * 1.4f);
                    float pitchFadeDown = smoothstep(-0.55f, -0.12f, CamForward.y);
                    float pitchFadeUp   = smoothstep( 0.42f,  0.12f, CamForward.y);
                    float aboveHorizon  = smoothstep(horizonY, horizonY - 0.06f, reflY);
                    float edgeMaskX = smoothstep(0.0f, 0.10f, reflX) * smoothstep(1.0f, 0.90f, reflX);
                    float edgeMaskY = smoothstep(0.0f, 0.12f, reflY) * smoothstep(1.0f, 0.88f, reflY);
                    float grazingFade = smoothstep(0.78f, 0.25f, saturate(dot(n, v)));
                    float sceneReflWeight = edgeMaskX * edgeMaskY * aboveHorizon * pitchFadeDown * pitchFadeUp * grazingFade * 0.42f;
                    float3 sceneRefl = SceneCopyTex.Sample(ClampSampler, clamp(float2(reflX, reflY), 0.004f, 0.996f)).rgb;
                    rawRefl = lerp(skyRefl, sceneRefl, sceneReflWeight);
                }
                float3 reflCol = lerp(rawRefl, WaterColor.rgb, tintBlend);

                float3 refractCol = WaterColor.rgb;
                if (SkyGradBottom.w > 0.5f) {
                    float2 refrUV = clamp(screenUV + bumpXY * (0.04f * saturate(i.depth)), 0.003f, 0.997f);
                    float3 underCol = SceneCopyTex.Sample(ClampSampler, refrUV).rgb;
                    float absorb = exp(-i.depth * 1.15f);
                    refractCol = lerp(
                        WaterColor.rgb,
                        underCol * lerp(float3(0.85f, 0.92f, 0.95f), WaterColor.rgb * 1.35f, saturate(i.depth * 0.5f)),
                        absorb
                    );
                }

                // Retail Fable WaterRefractionBlendStart .. WaterRefractionBlendEnd + Fresnel (#11)
                float camDist = length(i.worldPos - CamPos.xyz);
                float refrSpan = max(0.01f, WaterEnv1.y - WaterEnv1.x);
                float distReflect = saturate((camDist - WaterEnv1.x) / refrSpan);
                float fresnel = saturate(0.28f + pow(1.0f - saturate(dot(n, v)), 3.0f) * 0.68f);
                float reflWeight = saturate(max(fresnel * saturate(distReflect + 0.35f), distReflect * 0.92f));
                float3 col = lerp(refractCol, reflCol, reflWeight);

                float3 h = normalize(l + v);
                float spec = pow(saturate(dot(n, h)), 72.0f) * 0.55f * SeaColor.w;
                col += DiffuseColor.rgb * spec;

                col = ApplyWaterFog(col, i.worldPos);

                // Shoreline alpha feathering matching 76_PSHADER_WATER_FOREGROUND (SoftEdgeMultFactor=3.0, t3.b)
                clip(i.depth + 0.01f);
                float depthPos = max(0.0f, i.depth);
                float depthEdge = saturate(depthPos * 3.0f);
                float edgeAlpha = depthEdge;
                if (TexFlags.z > 0.5f) {
                    float eaTex = EdgeAlphaTex.Sample(EdgeSampler, float2(depthEdge, (i.worldPos.x + i.worldPos.z) * 0.25f)).b;
                    edgeAlpha = saturate(max(eaTex * smoothstep(0.0f, 0.08f, depthPos), saturate(depthPos * 1.8f)));
                }
                float finalAlpha = clamp(lerp(0.75f, 0.96f, reflWeight) * edgeAlpha * clamp(WaterColor.w, 0.55f, 1.0f), 0.0f, 0.97f);
                return float4(col, finalAlpha);
            }
        )";
        const char* kWaterShaderSrc = kWaterShaderSrcStr.c_str();

        auto compile = [&](const char* entry, const char* target, ID3DBlob** outBlob) -> bool {
            ID3DBlob* errBlob = nullptr;
            HRESULT hr = D3DCompile(kWaterShaderSrc, strlen(kWaterShaderSrc), nullptr, nullptr, nullptr, entry, target, 0, 0, outBlob, &errBlob);
            if (FAILED(hr)) {
                if (errBlob) {
                    lastError = std::string("Water shader (") + entry + "): " +
                        std::string(static_cast<const char*>(errBlob->GetBufferPointer()), errBlob->GetBufferSize());
                    errBlob->Release();
                }
                else {
                    lastError = std::string("Water shader compile failed: ") + entry;
                }
                return false;
            }
            if (errBlob) errBlob->Release();
            return true;
        };

        ID3DBlob* fgVsB = nullptr;
        ID3DBlob* fgPsB = nullptr;
        if (!compile("WaterVS", "vs_4_0", &fgVsB)) return false;
        if (!compile("WaterPS", "ps_4_0", &fgPsB)) { fgVsB->Release(); return false; }

        g_pd3dDevice->CreateVertexShader(fgVsB->GetBufferPointer(), fgVsB->GetBufferSize(), nullptr, &fgVS_);
        g_pd3dDevice->CreatePixelShader(fgPsB->GetBufferPointer(), fgPsB->GetBufferSize(), nullptr, &fgPS_);

        D3D11_INPUT_ELEMENT_DESC fgDesc[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32_FLOAT,       0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R32_FLOAT,       0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 2, DXGI_FORMAT_R32_FLOAT,       0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        g_pd3dDevice->CreateInputLayout(fgDesc, 5, fgVsB->GetBufferPointer(), fgVsB->GetBufferSize(), &fgLayout_);

        fgVsB->Release();
        fgPsB->Release();

        D3D11_BUFFER_DESC cbd = {};
        cbd.ByteWidth = sizeof(WaterCB);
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
        g_pd3dDevice->CreateSamplerState(&sd, &wrapSampler_);

        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        g_pd3dDevice->CreateSamplerState(&sd, &clampSampler_);

        sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        g_pd3dDevice->CreateSamplerState(&sd, &edgeSampler_);

        D3D11_RASTERIZER_DESC rsd = {};
        rsd.FillMode = D3D11_FILL_SOLID;
        rsd.CullMode = D3D11_CULL_NONE;
        rsd.DepthClipEnable = TRUE;
        g_pd3dDevice->CreateRasterizerState(&rsd, &rs_);

        D3D11_DEPTH_STENCIL_DESC dsd = {};
        dsd.DepthEnable = TRUE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        dsd.DepthFunc = D3D11_COMPARISON_LESS;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &fgDepth_);

        D3D11_BLEND_DESC bld = {};
        bld.RenderTarget[0].BlendEnable = TRUE;
        bld.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bld.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bld.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bld.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
        bld.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        bld.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bld.RenderTarget[0].RenderTargetWriteMask =
            D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
        g_pd3dDevice->CreateBlendState(&bld, &blendState_);

        initialized_ = true;
        return true;
    }

    bool initialized_ = false;

    ID3D11VertexShader* fgVS_ = nullptr;
    ID3D11PixelShader* fgPS_ = nullptr;
    ID3D11InputLayout* fgLayout_ = nullptr;

    ID3D11Buffer* cb_ = nullptr;
    ID3D11SamplerState* wrapSampler_ = nullptr;
    ID3D11SamplerState* clampSampler_ = nullptr;
    ID3D11SamplerState* edgeSampler_ = nullptr;
    ID3D11RasterizerState* rs_ = nullptr;
    ID3D11DepthStencilState* fgDepth_ = nullptr;
    ID3D11BlendState* blendState_ = nullptr;

    ID3D11Buffer* fgVB_ = nullptr;
    ID3D11Buffer* fgIB_ = nullptr;
    uint32_t fgIndexCount_ = 0;
    DirectX::XMFLOAT3 fgMin_ = { 0, 0, 0 };
    DirectX::XMFLOAT3 fgMax_ = { 0, 0, 0 };

    ID3D11Texture2D* sceneCopyTex_ = nullptr;
    ID3D11ShaderResourceView* sceneCopySRV_ = nullptr;
    int copyW_ = 0;
    int copyH_ = 0;

    bool shadowsEnabled_ = false;
    DirectX::XMMATRIX shadowLightVP_ = DirectX::XMMatrixIdentity();
    float shadowTexelSize_ = 1.0f / 1024.0f;
    float shadowFadeStart_ = 8.0f;
    float shadowFadeEnd_ = 32.0f;
};

} // namespace WorldEditor
