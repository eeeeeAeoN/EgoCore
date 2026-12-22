#pragma once
#include <d3d11.h>
#include <directxmath.h>
#include <vector>
#include <string>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "imgui.h"
#include "../Utilities/stb_image_write.h"
#include "LandscapeRenderer.h"
#include "SplineTool.h"

namespace WorldEditor {

enum class ESurveyLayer : int {
    EnvironmentTheme = 0,
    SoundTheme = 1,
    Passability = 2,
    CameraPassability = 3,
    Navigability = 4,
    VillagerPreferability = 5,
    Reflections = 6,
    MinimapZones = 7
};

enum class ESurveyBrushTool : int {
    Paint = 0,
    Smear = 1,
    Clear = 2
};

inline EOverlayMode SurveyLayerToOverlay(ESurveyLayer layer) {
    switch (layer) {
    case ESurveyLayer::EnvironmentTheme:      return EOverlayMode::EnvironmentThemes;
    case ESurveyLayer::SoundTheme:            return EOverlayMode::SoundThemes;
    case ESurveyLayer::Passability:           return EOverlayMode::Passability;
    case ESurveyLayer::CameraPassability:     return EOverlayMode::CameraPassability;
    case ESurveyLayer::Navigability:          return EOverlayMode::Navigability;
    case ESurveyLayer::VillagerPreferability: return EOverlayMode::VillagerPreferability;
    case ESurveyLayer::Reflections:           return EOverlayMode::ShoreReflections;
    case ESurveyLayer::MinimapZones:          return EOverlayMode::MinimapZones;
    default:                                  return EOverlayMode::None;
    }
}

inline const char* SurveyLayerName(ESurveyLayer layer) {
    switch (layer) {
    case ESurveyLayer::EnvironmentTheme:      return "Environment Theme";
    case ESurveyLayer::SoundTheme:            return "Sound Theme";
    case ESurveyLayer::Passability:           return "Passability";
    case ESurveyLayer::CameraPassability:     return "Camera Passability";
    case ESurveyLayer::Navigability:          return "Navigability";
    case ESurveyLayer::VillagerPreferability: return "Villager Preferability";
    case ESurveyLayer::Reflections:           return "Reflections / Shore";
    case ESurveyLayer::MinimapZones:          return "Minimap Zones";
    default:                                  return "?";
    }
}

class SurveyEditor {
public:
    ESurveyLayer activeLayer = ESurveyLayer::Passability;
    ESurveyBrushTool brushTool = ESurveyBrushTool::Paint;
    EBrushShape brushShape = EBrushShape::Circle;
    float brushSizeExp = 2.0f; // -2..6 => 0.25m .. 64m
    bool sprayCan = true;

    // Layer-specific paint values
    std::string selectedAtmosTheme;
    std::string selectedSoundTheme;
    bool passablePaintVal = true;
    bool camPassablePaintVal = true;
    int navPaintState = 2; // 2 = Navigable (Yellow/cost 128), 1 = Villager Preferred (Green/cost 0), 4 = Blocked (Red)
    int activeNavLayer = 0; // 0 = Ground (Layer 0), 1..8 = Upper floor/bridge Nav Layers (NAV_LAYER_02..09)
    bool prefNavPaintVal = true;
    bool reflectionPaintVal = true;
    int minimapZoneVal = 1; // 1..12

    // One-Click Navigation Generator options (replaces .tng nav seed workflow, matching FableWin TopologyWeights)
    float navObjectPadding = 0.5f;
    bool navUseSeedFloodFill = false;
    bool navPickingSeed = false;
    bool navHasSeed = false;
    DirectX::XMFLOAT3 navSeedPos = { 0.0f, 0.0f, 0.0f };
    std::string navGenStatus;

    // Minimap Generator state
    bool minimapShowWater = true;
    bool minimapShowBuildings = true;
    bool minimapShowPaths = true;
    bool minimapShowZones = false;
    int minimapImgW = 0;
    int minimapImgH = 0;
    std::vector<uint8_t> minimapRGBA;
    std::string minimapStatus;

    // Hover state
    bool hasHoverHit = false;
    DirectX::XMFLOAT3 hoverPos = { 0.0f, 0.0f, 0.0f };
    std::string hoverInfoText;
    bool isPainting = false;
    bool showOnScreenTooltips = true;

    ~SurveyEditor() {
        ReleaseMinimapPreview();
    }

    void ReleaseMinimapPreview() {
        if (minimapSRV_) { minimapSRV_->Release(); minimapSRV_ = nullptr; }
        if (minimapTex_) { minimapTex_->Release(); minimapTex_ = nullptr; }
    }

    ID3D11ShaderResourceView* GetMinimapPreviewSRV() const { return minimapSRV_; }

    float GetBrushRadius() const {
        return std::pow(2.0f, std::clamp(brushSizeExp, -2.0f, 6.0f));
    }

    bool LayerSupportsSmear() const {
        return activeLayer == ESurveyLayer::EnvironmentTheme || activeLayer == ESurveyLayer::SoundTheme;
    }

    void EnsureValidSelections(const OverlayDefs& defs) {
        if (selectedAtmosTheme.empty() && !defs.allAtmosThemes.empty()) {
            selectedAtmosTheme = defs.allAtmosThemes.front();
        }
        if (selectedSoundTheme.empty() && !defs.allSoundThemes.empty()) {
            selectedSoundTheme = defs.allSoundThemes.front();
        }
        if (!LayerSupportsSmear() && brushTool == ESurveyBrushTool::Smear) {
            brushTool = ESurveyBrushTool::Paint;
        }
    }

    void ClearHistory() {
        undoStack_.clear();
        redoStack_.clear();
        activeHm_.clear();
        activeGm_.clear();
        activeNav_.clear();
        isPainting = false;
        navPickingSeed = false;
    }

    bool CanUndo() const { return !undoStack_.empty(); }
    bool CanRedo() const { return !redoStack_.empty(); }

    void Undo(LandscapeRenderer& renderer) {
        if (undoStack_.empty()) return;
        SurveyStroke stroke = std::move(undoStack_.back());
        undoStack_.pop_back();
        ApplyStroke(renderer, stroke, false);
        redoStack_.push_back(std::move(stroke));
    }

    void Redo(LandscapeRenderer& renderer) {
        if (redoStack_.empty()) return;
        SurveyStroke stroke = std::move(redoStack_.back());
        redoStack_.pop_back();
        ApplyStroke(renderer, stroke, true);
        undoStack_.push_back(std::move(stroke));
    }

    // Whole-chunk Fill / Clear action for current Survey layer (undoable)
    void FillActiveLayer(LandscapeRenderer& renderer, bool clearMode) {
        auto& chunks = renderer.GetChunks();
        if (chunks.empty()) return;
        BeginStroke();
        std::unordered_set<int> touched;

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev) continue;
            auto& lev = *c.lev;

            if (activeLayer == ESurveyLayer::EnvironmentTheme) {
                if (lev.gameCells.empty()) continue;
                uint8_t slot = clearMode ? 0 : renderer.EnsureAtmosThemeInChunkPalette(ci, selectedAtmosTheme);
                if (!clearMode && slot == 0) continue;
                for (int gy = 0; gy < lev.gameMapHeight; ++gy) {
                    for (int gx = 0; gx < lev.gameMapWidth; ++gx) {
                        auto& gc = lev.gameCells[static_cast<size_t>(gy) * lev.gameMapWidth + gx];
                        egostb::GameMapCell oldG = gc;
                        gc.atmosThemes[0] = slot; gc.atmosThemes[1] = 0; gc.atmosThemes[2] = 0;
                        gc.atmosBlends[0] = clearMode ? 0 : 255; gc.atmosBlends[1] = 0;
                        RecordGameCell(ci, gx, gy, oldG, gc);
                    }
                }
                c.surveyDirty = true;
                touched.insert(ci);
            }
            else if (activeLayer == ESurveyLayer::SoundTheme) {
                if (lev.gameCells.empty()) continue;
                int8_t sIdx = clearMode ? 0 : renderer.EnsureSoundThemeInChunk(ci, selectedSoundTheme);
                if (!clearMode && sIdx == 0) continue;
                for (int gy = 0; gy < lev.gameMapHeight; ++gy) {
                    for (int gx = 0; gx < lev.gameMapWidth; ++gx) {
                        auto& gc = lev.gameCells[static_cast<size_t>(gy) * lev.gameMapWidth + gx];
                        egostb::GameMapCell oldG = gc;
                        gc.soundThemeIndex = sIdx;
                        RecordGameCell(ci, gx, gy, oldG, gc);
                    }
                }
                c.surveyDirty = true;
                touched.insert(ci);
            }
            else if (activeLayer == ESurveyLayer::Navigability) {
                int layer = std::clamp(activeNavLayer, 0, egostb::LevData::kMaxNavLayers - 1);
                auto& dstGrid = lev.getNavLayer(layer);
                if (dstGrid.size() < static_cast<size_t>(lev.width) * lev.height) {
                    dstGrid.assign(static_cast<size_t>(lev.width) * lev.height, 4);
                }
                if (layer >= lev.navLayerCount && !clearMode) lev.navLayerCount = layer + 1;
                uint8_t val = clearMode ? 4 : static_cast<uint8_t>(navPaintState);
                for (int y = 0; y < lev.height; ++y) {
                    for (int x = 0; x < lev.width; ++x) {
                        size_t idx = static_cast<size_t>(y) * lev.width + x;
                        uint8_t oldV = dstGrid[idx];
                        dstGrid[idx] = val;
                        RecordNavCell(ci, layer, x, y, oldV, val);
                    }
                }
                c.navDirty = true;
                touched.insert(ci);
            }
            else {
                for (int y = 0; y < lev.gridHeight; ++y) {
                    for (int x = 0; x < lev.gridWidth; ++x) {
                        auto& cell = lev.getCell(x, y);
                        HmSurveySnap oldS = PackHm(cell);
                        ApplyHmValue(cell, clearMode);
                        HmSurveySnap newS = PackHm(cell);
                        RecordHmCell(ci, x, y, oldS, newS);
                    }
                }
                c.surveyDirty = true;
                touched.insert(ci);
            }
        }
        EndStroke();
        for (int ci : touched) renderer.RefreshChunkOverlay(ci);
    }

    // One-Click Navigability Generator (exact FableWin TopologyWeights + static obstacle subtraction):
    // Layer 0: Passable & !navPreferred => 2 (Yellow: Navigable, cost 128),
    //          Passable & navPreferred  => 1 (Green: Villager Preferred, cost 0),
    //          !Passable or blocked by static object => 4 (Red: Blocked).
    void GenerateNavigability(LandscapeRenderer& renderer) {
        auto& chunks = renderer.GetChunks();
        if (chunks.empty()) {
            navGenStatus = "No live map loaded.";
            return;
        }
        int layer = std::clamp(activeNavLayer, 0, egostb::LevData::kMaxNavLayers - 1);
        BeginStroke();
        int totalNavCells = 0;
        int totalPrefCells = 0;
        int totalBlockedByObj = 0;
        std::unordered_set<int> touched;

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev || c.lev->width <= 0 || c.lev->height <= 0) continue;
            auto& lev = *c.lev;
            const int W = lev.width;
            const int H = lev.height;
            auto& dstGrid = lev.getNavLayer(layer);
            if (dstGrid.size() != static_cast<size_t>(W) * H) {
                dstGrid.assign(static_cast<size_t>(W) * H, 4);
            }

            // 1. Collect static object/building mesh obstacles at 0.5m quarter-cell resolution (2W x 2H)
            // so 1..3 of 4 open quarters produce vanilla White "Partially navigable (<1m)" cells (#10)!
            std::vector<uint8_t> objBlockedHalf;
            const int W2 = W * 2;
            const int H2 = H * 2;
            auto hFnHalf = [&](int hcx, int hcz) -> float {
                return lev.getCell(hcx / 2, hcz / 2).height;
            };
            renderer.GetObjects().CollectStaticObstacleCells(
                c.baseX, c.baseZ, c.stepX * 0.5f, c.stepZ * 0.5f, W2, H2, hFnHalf, navObjectPadding, objBlockedHalf);

            // 2. Combine passability + villager preferability - 0.5m static obstacles (matching FableWin TopologyWeights + 0.5m leaves)
            std::vector<uint8_t> nextNav(static_cast<size_t>(W) * H, 4);
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    size_t i = static_cast<size_t>(y) * W + x;
                    const auto& cell = lev.getCell(x, y);
                    int openQuarters = 0;
                    int objBlockedQuarters = 0;
                    for (int qy = 0; qy < 2; ++qy) {
                        for (int qx = 0; qx < 2; ++qx) {
                            bool cornerPass = (lev.getCell(x + qx, y + qy).passable != 0);
                            bool qObjBlocked = (objBlockedHalf[static_cast<size_t>(y * 2 + qy) * W2 + (x * 2 + qx)] != 0);
                            if (qObjBlocked) ++objBlockedQuarters;
                            if (cornerPass && !qObjBlocked) ++openQuarters;
                        }
                    }
                    if (openQuarters == 0) {
                        nextNav[i] = 4;
                        if (objBlockedQuarters > 0 && cell.passable) ++totalBlockedByObj;
                    }
                    else if (openQuarters < 4) {
                        // 1..3 of 4 sub-meter quarters navigable => White (Partially navigable <1m) (#10)
                        nextNav[i] = 3;
                    }
                    else {
                        // FableWin: navPreferred==true -> cost 0 (Green=1), navPreferred==false -> cost 128 (Yellow=2)
                        nextNav[i] = cell.navPreferred ? 1 : 2;
                    }
                }
            }

            // 3. Optional 8-connected flood-fill from seed point (prunes unreachable pockets!)
            if (navUseSeedFloodFill && navHasSeed) {
                int sx = static_cast<int>(std::floor((navSeedPos.x - c.baseX) / c.stepX));
                int sy = static_cast<int>(std::floor((navSeedPos.z - c.baseZ) / c.stepZ));
                if (sx >= 0 && sx < W && sy >= 0 && sy < H) {
                    if (nextNav[static_cast<size_t>(sy) * W + sx] == 4) {
                        bool found = false;
                        for (int r = 1; r <= 4 && !found; ++r) {
                            for (int dy = -r; dy <= r && !found; ++dy) {
                                for (int dx = -r; dx <= r && !found; ++dx) {
                                    int nx = sx + dx, ny = sy + dy;
                                    if (nx >= 0 && nx < W && ny >= 0 && ny < H &&
                                        nextNav[static_cast<size_t>(ny) * W + nx] != 4) {
                                        sx = nx; sy = ny; found = true;
                                    }
                                }
                            }
                        }
                    }
                    if (nextNav[static_cast<size_t>(sy) * W + sx] != 4) {
                        std::vector<uint8_t> reachable(static_cast<size_t>(W) * H, 0);
                        std::queue<std::pair<int, int>> q;
                        q.push({ sx, sy });
                        reachable[static_cast<size_t>(sy) * W + sx] = 1;
                        static const int kDX[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
                        static const int kDY[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
                        while (!q.empty()) {
                            auto [x, y] = q.front();
                            q.pop();
                            for (int d = 0; d < 8; ++d) {
                                int nx = x + kDX[d], ny = y + kDY[d];
                                if (nx < 0 || nx >= W || ny < 0 || ny >= H) continue;
                                size_t ni = static_cast<size_t>(ny) * W + nx;
                                if (!reachable[ni] && nextNav[ni] != 4) {
                                    reachable[ni] = 1;
                                    q.push({ nx, ny });
                                }
                            }
                        }
                        for (size_t i = 0; i < nextNav.size(); ++i) {
                            if (!reachable[i]) nextNav[i] = 4;
                        }
                    }
                }
            }

            // 4. Commit with undo deltas
            for (int y = 0; y < H; ++y) {
                for (int x = 0; x < W; ++x) {
                    size_t i = static_cast<size_t>(y) * W + x;
                    uint8_t oldV = dstGrid[i];
                    uint8_t newV = nextNav[i];
                    if (newV == 2) ++totalNavCells;
                    else if (newV == 1) { ++totalNavCells; ++totalPrefCells; }
                    if (oldV != newV) {
                        dstGrid[i] = newV;
                        RecordNavCell(ci, layer, x, y, oldV, newV);
                    }
                }
            }
            if (layer >= lev.navLayerCount) lev.navLayerCount = layer + 1;
            c.navDirty = true;
            touched.insert(ci);
        }
        EndStroke();
        for (int ci : touched) renderer.RefreshChunkOverlay(ci);

        char buf[180];
        snprintf(buf, sizeof(buf), "Layer %d: %d navigable m^2 (%d preferred, %d blocked by objects).",
            layer, totalNavCells, totalPrefCells, totalBlockedByObj);
        navGenStatus = buf;
    }

    // Generates a clean top-down minimap across all loaded chunks and uploads a live DX11 preview texture
    bool GenerateMinimap(LandscapeRenderer& renderer) {
        const auto& chunks = renderer.GetChunks();
        if (chunks.empty()) {
            minimapStatus = "No live map loaded.";
            return false;
        }
        float minX = 1e9f, minZ = 1e9f, maxX = -1e9f, maxZ = -1e9f;
        float minH = 1e9f, maxH = -1e9f;
        for (const auto& c : chunks) {
            if (!c.lev) continue;
            minX = (std::min)(minX, c.baseX);
            minZ = (std::min)(minZ, c.baseZ);
            maxX = (std::max)(maxX, c.baseX + (c.width - 1) * c.stepX);
            maxZ = (std::max)(maxZ, c.baseZ + (c.height - 1) * c.stepZ);
            for (const auto& cell : c.lev->cells) {
                minH = (std::min)(minH, cell.height);
                maxH = (std::max)(maxH, cell.height);
            }
        }
        int spanX = (std::max)(32, static_cast<int>(std::ceil(maxX - minX)));
        int spanZ = (std::max)(32, static_cast<int>(std::ceil(maxZ - minZ)));
        int outW = std::clamp(spanX, 64, 1024);
        int outH = std::clamp(spanZ, 64, 1024);
        float scaleX = static_cast<float>(spanX) / static_cast<float>(outW);
        float scaleZ = static_cast<float>(spanZ) / static_cast<float>(outH);
        float hSpan = (std::max)(4.0f, maxH - minH);

        minimapImgW = outW;
        minimapImgH = outH;
        minimapRGBA.assign(static_cast<size_t>(outW) * outH * 4, 0);
        // Dark parchment background for areas outside loaded chunks
        for (size_t i = 0; i < static_cast<size_t>(outW) * outH; ++i) {
            minimapRGBA[i * 4 + 0] = 28;
            minimapRGBA[i * 4 + 1] = 26;
            minimapRGBA[i * 4 + 2] = 22;
            minimapRGBA[i * 4 + 3] = 255;
        }

        auto& tm = egostb::ThemeManager::instance();
        for (const auto& c : chunks) {
            if (!c.lev) continue;
            const auto& lev = *c.lev;
            std::vector<uint8_t> isWaterSlot(lev.themePalette.size(), 0);
            for (size_t s = 0; s < lev.themePalette.size(); ++s) {
                const auto* def = tm.getTheme(lev.themePalette[s].name);
                if (def && def->waterType > 0) isWaterSlot[s] = 1;
            }

            int px0 = std::clamp(static_cast<int>(std::floor((c.baseX - minX) / scaleX)), 0, outW - 1);
            int px1 = std::clamp(static_cast<int>(std::ceil((c.baseX + lev.width * c.stepX - minX) / scaleX)), 0, outW - 1);
            int pz0 = std::clamp(static_cast<int>(std::floor((c.baseZ - minZ) / scaleZ)), 0, outH - 1);
            int pz1 = std::clamp(static_cast<int>(std::ceil((c.baseZ + lev.height * c.stepZ - minZ) / scaleZ)), 0, outH - 1);

            for (int py = pz0; py <= pz1; ++py) {
                float wz = minZ + (py + 0.5f) * scaleZ;
                int gy = static_cast<int>(std::floor((wz - c.baseZ) / c.stepZ));
                if (gy < 0 || gy >= lev.height) continue;
                int imgY = (outH - 1) - py; // North up!
                for (int px = px0; px <= px1; ++px) {
                    float wx = minX + (px + 0.5f) * scaleX;
                    int gx = static_cast<int>(std::floor((wx - c.baseX) / c.stepX));
                    if (gx < 0 || gx >= lev.width) continue;

                    const auto& cell = lev.getCell(gx, gy);
                    float h = cell.height;
                    float hR = lev.getCell(gx + 1, gy).height;
                    float hU = lev.getCell(gx, gy + 1).height;
                    float slope = std::clamp(0.78f + ((h - hR) + (h - hU)) * 0.12f, 0.35f, 1.25f);
                    float t = std::clamp((h - minH) / hSpan, 0.0f, 1.0f);

                    // Warm Fable parchment-landscape base ramp
                    float r = (86.0f + 78.0f * t) * slope;
                    float g = (108.0f + 62.0f * t) * slope;
                    float b = (66.0f + 42.0f * t) * slope;

                    if (minimapShowPaths) {
                        if (!cell.passable) {
                            r *= 0.52f; g *= 0.52f; b *= 0.52f;
                        }
                        else if (cell.navPreferred) {
                            r = r * 0.40f + 215.0f * 0.60f;
                            g = g * 0.40f + 190.0f * 0.60f;
                            b = b * 0.40f + 135.0f * 0.60f;
                        }
                    }

                    if (minimapShowWater) {
                        bool hasWater = (cell.themes[0] < isWaterSlot.size() && isWaterSlot[cell.themes[0]] && cell.blends[0] > 64) ||
                                        (cell.themes[1] < isWaterSlot.size() && isWaterSlot[cell.themes[1]] && cell.blends[1] > 64);
                        if (hasWater) {
                            r = 46.0f * slope;
                            g = 96.0f * slope;
                            b = 148.0f * slope;
                        }
                    }

                    if (minimapShowZones && cell.minimapZone >= 1 && cell.minimapZone <= 12) {
                        float zr = 100.0f, zg = 30.0f, zb = static_cast<float>(220 - (cell.minimapZone - 1) * 16);
                        r = r * 0.65f + zr * 0.35f;
                        g = g * 0.65f + zg * 0.35f;
                        b = b * 0.65f + zb * 0.35f;
                    }

                    size_t oi = (static_cast<size_t>(imgY) * outW + px) * 4;
                    minimapRGBA[oi + 0] = static_cast<uint8_t>(std::clamp(static_cast<int>(r), 0, 255));
                    minimapRGBA[oi + 1] = static_cast<uint8_t>(std::clamp(static_cast<int>(g), 0, 255));
                    minimapRGBA[oi + 2] = static_cast<uint8_t>(std::clamp(static_cast<int>(b), 0, 255));
                    minimapRGBA[oi + 3] = 255;
                }
            }
        }

        // Overlay static building / structure footprints
        if (minimapShowBuildings) {
            std::vector<DirectX::XMFLOAT4> boxes;
            renderer.GetObjects().CollectStaticStructureBounds(boxes);
            for (const auto& b : boxes) {
                int x0 = std::clamp(static_cast<int>(std::floor((b.x - minX) / scaleX)), 0, outW - 1);
                int x1 = std::clamp(static_cast<int>(std::ceil((b.z - minX) / scaleX)), 0, outW - 1);
                int z0 = std::clamp(static_cast<int>(std::floor((b.y - minZ) / scaleZ)), 0, outH - 1);
                int z1 = std::clamp(static_cast<int>(std::ceil((b.w - minZ) / scaleZ)), 0, outH - 1);
                for (int py = z0; py <= z1; ++py) {
                    int imgY = (outH - 1) - py;
                    for (int px = x0; px <= x1; ++px) {
                        size_t oi = (static_cast<size_t>(imgY) * outW + px) * 4;
                        bool edge = (px == x0 || px == x1 || py == z0 || py == z1);
                        if (edge) {
                            minimapRGBA[oi + 0] = 52; minimapRGBA[oi + 1] = 38; minimapRGBA[oi + 2] = 26;
                        }
                        else {
                            minimapRGBA[oi + 0] = 120; minimapRGBA[oi + 1] = 88; minimapRGBA[oi + 2] = 62;
                        }
                    }
                }
            }
        }

        // Upload DX11 preview texture
        ReleaseMinimapPreview();
        if (g_pd3dDevice) {
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = static_cast<UINT>(outW);
            td.Height = static_cast<UINT>(outH);
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_IMMUTABLE;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA init = { minimapRGBA.data(), static_cast<UINT>(outW * 4), 0 };
            if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&td, &init, &minimapTex_))) {
                g_pd3dDevice->CreateShaderResourceView(minimapTex_, nullptr, &minimapSRV_);
            }
        }
        char buf[96];
        snprintf(buf, sizeof(buf), "Minimap generated (%dx%d).", outW, outH);
        minimapStatus = buf;
        return true;
    }

    bool ExportMinimapPNG(const std::string& path) {
        if (minimapRGBA.empty() || minimapImgW <= 0 || minimapImgH <= 0 || path.empty()) {
            minimapStatus = "Generate a minimap first.";
            return false;
        }
        std::string outPath = path;
        if (outPath.size() < 4 || detail::ToLowerCopy(outPath.substr(outPath.size() - 4)) != ".png") {
            outPath += ".png";
        }
        int ok = stbi_write_png(outPath.c_str(), minimapImgW, minimapImgH, 4, minimapRGBA.data(), minimapImgW * 4);
        minimapStatus = ok ? ("Exported: " + outPath) : ("Failed to write: " + outPath);
        return ok != 0;
    }

    void UpdateAndDraw(
        ImDrawList* dl,
        const ImVec2& canvasPos,
        const ImVec2& canvasSize,
        bool isHovered,
        LandscapeRenderer& renderer)
    {
        if (!renderer.HasGeometry() || canvasSize.x < 16.0f || canvasSize.y < 16.0f) return;

        ImGuiIO& io = ImGui::GetIO();
        DirectX::XMMATRIX view = renderer.GetLastView();
        DirectX::XMMATRIX proj = renderer.GetLastProj();
        DirectX::XMMATRIX vp = DirectX::XMMatrixMultiply(view, proj);

        if (isHovered && !io.WantTextInput) {
            if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket))  brushSizeExp = std::clamp(brushSizeExp - 0.25f, -2.0f, 6.0f);
            if (ImGui::IsKeyPressed(ImGuiKey_RightBracket)) brushSizeExp = std::clamp(brushSizeExp + 0.25f, -2.0f, 6.0f);
        }

        hasHoverHit = false;
        hoverInfoText.clear();
        if (isHovered || isPainting) {
            DirectX::XMFLOAT3 ro, rd;
            if (renderer.BuildPickRay(io.MousePos.x - canvasPos.x, io.MousePos.y - canvasPos.y, canvasSize.x, canvasSize.y, ro, rd)) {
                float hitT = 1e9f;
                if (renderer.RayIntersectTerrain(ro, rd, hitT)) {
                    hoverPos = { ro.x + rd.x * hitT, ro.y + rd.y * hitT, ro.z + rd.z * hitT };
                    hasHoverHit = true;
                    hoverInfoText = SampleHoverInfo(renderer, hoverPos.x, hoverPos.z);
                }
            }
        }

        bool lClicked = isHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        bool lDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
        bool lReleased = ImGui::IsMouseReleased(ImGuiMouseButton_Left);

        if (navPickingSeed && activeLayer == ESurveyLayer::Navigability) {
            if (lClicked && hasHoverHit) {
                navSeedPos = hoverPos;
                navHasSeed = true;
                navUseSeedFloodFill = true;
                navPickingSeed = false;
                navGenStatus = "Seed placed! Click Generate Navigability.";
            }
        }
        else if (io.KeyCtrl) {
            // Ctrl + Click eyedropper for Atmos / Sound / Minimap Zone
            if (lClicked && hasHoverHit) {
                EyedropAt(renderer, hoverPos.x, hoverPos.z);
            }
        }
        else {
            bool shiftInverse = io.KeyShift;
            if (lClicked && hasHoverHit) {
                BeginStroke();
                isPainting = true;
                ApplyBrush(renderer, hoverPos, shiftInverse);
            }
            else if (isPainting && lDown && sprayCan && hasHoverHit) {
                ApplyBrush(renderer, hoverPos, shiftInverse);
            }
            else if (isPainting && (lReleased || !lDown)) {
                EndStroke();
                isPainting = false;
            }
        }

        // Draw 3D brush ring + nav seed marker
        auto project = [&](const DirectX::XMFLOAT3& wp, ImVec2& outScr) -> bool {
            DirectX::XMVECTOR v = DirectX::XMVector4Transform(DirectX::XMVectorSet(wp.x, wp.y, wp.z, 1.0f), vp);
            float w = DirectX::XMVectorGetW(v);
            if (w <= 0.1f) return false;
            float nx = DirectX::XMVectorGetX(v) / w;
            float ny = DirectX::XMVectorGetY(v) / w;
            outScr.x = canvasPos.x + (nx * 0.5f + 0.5f) * canvasSize.x;
            outScr.y = canvasPos.y + (0.5f - ny * 0.5f) * canvasSize.y;
            return true;
        };

        auto drawGroundRing = [&](const DirectX::XMFLOAT3& center, float radius, ImU32 col, float thick) {
            constexpr int kSegs = 48;
            ImVec2 prev = {}, first = {};
            bool hasPrev = false, hasFirst = false;
            for (int i = 0; i <= kSegs; ++i) {
                float a = static_cast<float>(i) / static_cast<float>(kSegs) * 6.2831853f;
                float wx = center.x + std::cos(a) * radius;
                float wz = center.z + std::sin(a) * radius;
                float wy = center.y;
                renderer.SampleTerrainHeight(wx, wz, wy);
                ImVec2 scr;
                if (project({ wx, wy + 0.18f, wz }, scr)) {
                    if (hasPrev) dl->AddLine(prev, scr, col, thick);
                    prev = scr;
                    hasPrev = true;
                    if (!hasFirst) { first = scr; hasFirst = true; }
                }
                else hasPrev = false;
            }
            if (hasPrev && hasFirst) dl->AddLine(prev, first, col, thick);
        };

        if (activeLayer == ESurveyLayer::Navigability && navHasSeed && navUseSeedFloodFill) {
            drawGroundRing(navSeedPos, 1.8f, IM_COL32(90, 245, 160, 255), 2.6f);
            ImVec2 sScr;
            if (project({ navSeedPos.x, navSeedPos.y + 0.35f, navSeedPos.z }, sScr)) {
                dl->AddCircleFilled(sScr, 5.0f, IM_COL32(90, 245, 160, 255));
                dl->AddText(ImVec2(sScr.x + 8.0f, sScr.y - 8.0f), IM_COL32(90, 245, 160, 255), "Nav Seed");
            }
        }

        if (hasHoverHit) {
            ImU32 ringCol = navPickingSeed
                ? IM_COL32(90, 255, 165, 250)
                : (io.KeyCtrl ? IM_COL32(80, 225, 255, 240)
                : ((io.KeyShift || brushTool == ESurveyBrushTool::Clear) ? IM_COL32(255, 95, 95, 240)
                : (brushTool == ESurveyBrushTool::Smear ? IM_COL32(125, 235, 145, 240)
                : IM_COL32(185, 130, 250, 245))));
            float rad = navPickingSeed ? 1.5f : GetBrushRadius();
            DrawBrushShapeOnTerrain(renderer, dl, canvasPos, canvasSize, hoverPos, rad, navPickingSeed ? EBrushShape::Circle : brushShape, ringCol, 2.2f);
            ImVec2 cScr;
            if (project({ hoverPos.x, hoverPos.y + 0.18f, hoverPos.z }, cScr)) {
                dl->AddCircleFilled(cScr, 3.5f, ringCol);
                char buf[192];
                if (navPickingSeed) snprintf(buf, sizeof(buf), "Click to place Nav Flood Seed");
                else if (io.KeyCtrl) snprintf(buf, sizeof(buf), "Eyedrop: %s", hoverInfoText.c_str());
                else snprintf(buf, sizeof(buf), "R: %.1fm | %s", rad, hoverInfoText.c_str());
                if (showOnScreenTooltips) {
                    dl->AddText(ImVec2(cScr.x + 11.0f, cScr.y - 16.0f), IM_COL32(12, 12, 16, 230), buf);
                    dl->AddText(ImVec2(cScr.x + 10.0f, cScr.y - 17.0f), ringCol, buf);
                }
            }
        }
    }

private:
    struct HmSurveySnap {
        uint8_t passable = 1;
        uint8_t cameraPassable = 1;
        int8_t soundLayer = 0;
        int8_t minimapZone = 0;
        uint8_t shorePoint = 0;
        uint8_t navPreferred = 0;
        bool operator==(const HmSurveySnap& o) const {
            return passable == o.passable && cameraPassable == o.cameraPassable &&
                   soundLayer == o.soundLayer && minimapZone == o.minimapZone &&
                   shorePoint == o.shorePoint && navPreferred == o.navPreferred;
        }
    };
    struct HmDelta { int ci = 0, gx = 0, gy = 0; HmSurveySnap oldV, newV; };
    struct GmDelta { int ci = 0, gx = 0, gy = 0; egostb::GameMapCell oldV, newV; };
    struct NavDelta { int ci = 0, layer = 0, gx = 0, gy = 0; uint8_t oldV = 4, newV = 4; };
    struct SurveyStroke {
        std::vector<HmDelta> hm;
        std::vector<GmDelta> gm;
        std::vector<NavDelta> nav;
    };

    std::vector<SurveyStroke> undoStack_;
    std::vector<SurveyStroke> redoStack_;
    std::unordered_map<uint64_t, HmDelta> activeHm_;
    std::unordered_map<uint64_t, GmDelta> activeGm_;
    std::unordered_map<uint64_t, NavDelta> activeNav_;

    ID3D11Texture2D* minimapTex_ = nullptr;
    ID3D11ShaderResourceView* minimapSRV_ = nullptr;

    static uint64_t CellKey(int ci, int gx, int gy) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(ci)) << 32) |
               (static_cast<uint64_t>(static_cast<uint16_t>(gy)) << 16) |
               static_cast<uint64_t>(static_cast<uint16_t>(gx));
    }

    static HmSurveySnap PackHm(const egostb::HeightMapCell& c) {
        return { c.passable, c.cameraPassable, c.soundLayer, c.minimapZone, c.shorePoint, c.navPreferred };
    }
    static void UnpackHm(egostb::HeightMapCell& c, const HmSurveySnap& s) {
        c.passable = s.passable;
        c.cameraPassable = s.cameraPassable;
        c.soundLayer = s.soundLayer;
        c.minimapZone = s.minimapZone;
        c.shorePoint = s.shorePoint;
        c.navPreferred = s.navPreferred;
    }

    void ApplyHmValue(egostb::HeightMapCell& cell, bool inverseOrClear) const {
        bool clearTool = (brushTool == ESurveyBrushTool::Clear);
        switch (activeLayer) {
        case ESurveyLayer::Passability:
            cell.passable = (clearTool ? 0 : (inverseOrClear ? !passablePaintVal : passablePaintVal)) ? 1 : 0;
            break;
        case ESurveyLayer::CameraPassability:
            cell.cameraPassable = (clearTool ? 0 : (inverseOrClear ? !camPassablePaintVal : camPassablePaintVal)) ? 1 : 0;
            break;
        case ESurveyLayer::VillagerPreferability:
            cell.navPreferred = (clearTool ? 0 : (inverseOrClear ? !prefNavPaintVal : prefNavPaintVal)) ? 1 : 0;
            break;
        case ESurveyLayer::Reflections:
            cell.shorePoint = (clearTool ? 0 : (inverseOrClear ? !reflectionPaintVal : reflectionPaintVal)) ? 1 : 0;
            break;
        case ESurveyLayer::MinimapZones:
            cell.minimapZone = (clearTool || inverseOrClear) ? 0 : static_cast<int8_t>(std::clamp(minimapZoneVal, 0, 12));
            break;
        default: break;
        }
    }

    void BeginStroke() {
        activeHm_.clear();
        activeGm_.clear();
        activeNav_.clear();
    }

    void RecordHmCell(int ci, int gx, int gy, const HmSurveySnap& oldV, const HmSurveySnap& newV) {
        if (oldV == newV) return;
        uint64_t k = CellKey(ci, gx, gy);
        auto it = activeHm_.find(k);
        if (it == activeHm_.end()) activeHm_.emplace(k, HmDelta{ ci, gx, gy, oldV, newV });
        else it->second.newV = newV;
    }

    static bool SameGm(const egostb::GameMapCell& a, const egostb::GameMapCell& b) {
        return std::memcmp(a.atmosThemes, b.atmosThemes, 3) == 0 &&
               std::memcmp(a.atmosBlends, b.atmosBlends, 2) == 0 &&
               a.soundThemeIndex == b.soundThemeIndex;
    }

    void RecordGameCell(int ci, int gx, int gy, const egostb::GameMapCell& oldV, const egostb::GameMapCell& newV) {
        if (SameGm(oldV, newV)) return;
        uint64_t k = CellKey(ci, gx, gy);
        auto it = activeGm_.find(k);
        if (it == activeGm_.end()) activeGm_.emplace(k, GmDelta{ ci, gx, gy, oldV, newV });
        else it->second.newV = newV;
    }

    void RecordNavCell(int ci, int layer, int gx, int gy, uint8_t oldV, uint8_t newV) {
        if (oldV == newV) return;
        uint64_t k = CellKey((ci << 4) | (layer & 0xF), gx, gy);
        auto it = activeNav_.find(k);
        if (it == activeNav_.end()) activeNav_.emplace(k, NavDelta{ ci, layer, gx, gy, oldV, newV });
        else it->second.newV = newV;
    }

    void EndStroke() {
        SurveyStroke st;
        for (const auto& kv : activeHm_)  if (!(kv.second.oldV == kv.second.newV)) st.hm.push_back(kv.second);
        for (const auto& kv : activeGm_)  if (!SameGm(kv.second.oldV, kv.second.newV)) st.gm.push_back(kv.second);
        for (const auto& kv : activeNav_) if (kv.second.oldV != kv.second.newV) st.nav.push_back(kv.second);
        activeHm_.clear();
        activeGm_.clear();
        activeNav_.clear();
        if (st.hm.empty() && st.gm.empty() && st.nav.empty()) return;
        undoStack_.push_back(std::move(st));
        if (undoStack_.size() > 64) undoStack_.erase(undoStack_.begin());
        redoStack_.clear();
    }

    void ApplyStroke(LandscapeRenderer& renderer, const SurveyStroke& st, bool useNew) {
        auto& chunks = renderer.GetChunks();
        std::unordered_set<int> touched;
        for (const auto& d : st.hm) {
            if (d.ci < 0 || d.ci >= static_cast<int>(chunks.size())) continue;
            auto& c = chunks[d.ci];
            if (!c.lev || d.gx < 0 || d.gx >= c.width || d.gy < 0 || d.gy >= c.height) continue;
            UnpackHm(c.lev->getCell(d.gx, d.gy), useNew ? d.newV : d.oldV);
            c.surveyDirty = true;
            touched.insert(d.ci);
        }
        for (const auto& d : st.gm) {
            if (d.ci < 0 || d.ci >= static_cast<int>(chunks.size())) continue;
            auto& c = chunks[d.ci];
            if (!c.lev || d.gx < 0 || d.gx >= c.lev->gameMapWidth || d.gy < 0 || d.gy >= c.lev->gameMapHeight) continue;
            c.lev->gameCells[static_cast<size_t>(d.gy) * c.lev->gameMapWidth + d.gx] = useNew ? d.newV : d.oldV;
            c.surveyDirty = true;
            touched.insert(d.ci);
        }
        for (const auto& d : st.nav) {
            if (d.ci < 0 || d.ci >= static_cast<int>(chunks.size())) continue;
            auto& c = chunks[d.ci];
            if (!c.lev || d.gx < 0 || d.gx >= c.lev->width || d.gy < 0 || d.gy >= c.lev->height) continue;
            auto& dstGrid = c.lev->getNavLayer(d.layer);
            if (dstGrid.size() < static_cast<size_t>(c.lev->width) * c.lev->height) {
                dstGrid.assign(static_cast<size_t>(c.lev->width) * c.lev->height, 4);
            }
            dstGrid[static_cast<size_t>(d.gy) * c.lev->width + d.gx] = useNew ? d.newV : d.oldV;
            c.navDirty = true;
            touched.insert(d.ci);
        }
        for (int ci : touched) renderer.RefreshChunkOverlay(ci);
    }

    void EyedropAt(const LandscapeRenderer& renderer, float wx, float wz) {
        for (const auto& c : renderer.GetChunks()) {
            if (!c.lev) continue;
            int gx = static_cast<int>(std::floor((wx - c.baseX) / c.stepX));
            int gy = static_cast<int>(std::floor((wz - c.baseZ) / c.stepZ));
            if (gx < 0 || gx >= c.lev->width || gy < 0 || gy >= c.lev->height) continue;
            if (activeLayer == ESurveyLayer::EnvironmentTheme && !c.lev->gameCells.empty()) {
                int qx = std::clamp(gx / 4, 0, c.lev->gameMapWidth - 1);
                int qy = std::clamp(gy / 4, 0, c.lev->gameMapHeight - 1);
                const auto& gc = c.lev->gameCells[static_cast<size_t>(qy) * c.lev->gameMapWidth + qx];
                int w0 = gc.atmosBlends[0], w1 = gc.atmosBlends[1], w2 = (std::max)(0, 255 - w0 - w1);
                uint8_t dom = gc.atmosThemes[0]; int bw = w0;
                if (w1 > bw) { bw = w1; dom = gc.atmosThemes[1]; }
                if (w2 > bw) { bw = w2; dom = gc.atmosThemes[2]; }
                if (dom < c.lev->atmosThemePalette.size() && !c.lev->atmosThemePalette[dom].name.empty()) {
                    selectedAtmosTheme = c.lev->atmosThemePalette[dom].name;
                }
            }
            else if (activeLayer == ESurveyLayer::SoundTheme && !c.lev->gameCells.empty()) {
                int qx = std::clamp(gx / 4, 0, c.lev->gameMapWidth - 1);
                int qy = std::clamp(gy / 4, 0, c.lev->gameMapHeight - 1);
                int sIdx = c.lev->gameCells[static_cast<size_t>(qy) * c.lev->gameMapWidth + qx].soundThemeIndex;
                if (sIdx > 0 && sIdx <= static_cast<int>(c.lev->soundThemes.size())) {
                    selectedSoundTheme = c.lev->soundThemes[sIdx - 1];
                }
            }
            else if (activeLayer == ESurveyLayer::MinimapZones) {
                int z = c.lev->getCell(gx, gy).minimapZone;
                if (z >= 1 && z <= 12) minimapZoneVal = z;
            }
            return;
        }
    }

    std::string SampleHoverInfo(const LandscapeRenderer& renderer, float wx, float wz) const {
        for (const auto& c : renderer.GetChunks()) {
            if (!c.lev) continue;
            int gx = static_cast<int>(std::floor((wx - c.baseX) / c.stepX));
            int gy = static_cast<int>(std::floor((wz - c.baseZ) / c.stepZ));
            if (gx < 0 || gx >= c.lev->width || gy < 0 || gy >= c.lev->height) continue;
            const auto& cell = c.lev->getCell(gx, gy);
            switch (activeLayer) {
            case ESurveyLayer::EnvironmentTheme: {
                if (c.lev->gameCells.empty()) return "(none)";
                int qx = std::clamp(gx / 4, 0, c.lev->gameMapWidth - 1);
                int qy = std::clamp(gy / 4, 0, c.lev->gameMapHeight - 1);
                const auto& gc = c.lev->gameCells[static_cast<size_t>(qy) * c.lev->gameMapWidth + qx];
                uint8_t dom = gc.atmosThemes[0];
                if (gc.atmosBlends[1] > gc.atmosBlends[0]) dom = gc.atmosThemes[1];
                if (dom < c.lev->atmosThemePalette.size() && !c.lev->atmosThemePalette[dom].name.empty())
                    return c.lev->atmosThemePalette[dom].name;
                return "(none)";
            }
            case ESurveyLayer::SoundTheme: {
                if (c.lev->gameCells.empty()) return "(none)";
                int qx = std::clamp(gx / 4, 0, c.lev->gameMapWidth - 1);
                int qy = std::clamp(gy / 4, 0, c.lev->gameMapHeight - 1);
                int sIdx = c.lev->gameCells[static_cast<size_t>(qy) * c.lev->gameMapWidth + qx].soundThemeIndex;
                if (sIdx > 0 && sIdx <= static_cast<int>(c.lev->soundThemes.size())) return c.lev->soundThemes[sIdx - 1];
                return "(none)";
            }
            case ESurveyLayer::Passability:           return cell.passable ? "Passable" : "Impassable";
            case ESurveyLayer::CameraPassability:     return cell.cameraPassable ? "Camera Passable" : "Camera Blocked";
            case ESurveyLayer::VillagerPreferability: return cell.navPreferred ? "Preferred" : "Normal";
            case ESurveyLayer::Reflections:           return cell.shorePoint ? "Reflection ON" : "Reflection OFF";
            case ESurveyLayer::MinimapZones:          return cell.minimapZone > 0 ? ("Zone " + std::to_string(cell.minimapZone)) : "No Zone";
            case ESurveyLayer::Navigability: {
                const auto& g = c.lev->getNavLayer(activeNavLayer);
                size_t ni = static_cast<size_t>(gy) * c.lev->width + gx;
                uint8_t s = (ni < g.size()) ? g[ni] : 4;
                return s == 2 ? "Navigable" : (s == 1 ? "Villager Preferred" : (s == 3 ? "Partial (<1m)" : "Blocked"));
            }
            }
        }
        return "(outside)";
    }

    void ApplyBrush(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& center, bool shiftInverse) {
        float rad = GetBrushRadius();
        float radSq = rad * rad;
        auto& chunks = renderer.GetChunks();

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev || c.width < 2 || c.height < 2) continue;
            auto& lev = *c.lev;

            if (activeLayer == ESurveyLayer::EnvironmentTheme) {
                if (lev.gameCells.empty() || lev.gameMapWidth <= 0 || lev.gameMapHeight <= 0) continue;
                float cellStepX = c.stepX * 4.0f;
                float cellStepZ = c.stepZ * 4.0f;
                float effRad = (std::max)(rad, 2.2f);
                float effRadSq = effRad * effRad;
                int minX = (std::max)(0, static_cast<int>(std::floor((center.x - effRad - c.baseX) / cellStepX)));
                int maxX = (std::min)(lev.gameMapWidth - 1, static_cast<int>(std::ceil((center.x + effRad - c.baseX) / cellStepX)));
                int minY = (std::max)(0, static_cast<int>(std::floor((center.z - effRad - c.baseZ) / cellStepZ)));
                int maxY = (std::min)(lev.gameMapHeight - 1, static_cast<int>(std::ceil((center.z + effRad - c.baseZ) / cellStepZ)));
                if (minX > maxX || minY > maxY) continue;

                bool changed = false;
                if (brushTool == ESurveyBrushTool::Smear && !shiftInverse) {
                    // Exact FableWin 9-neighbor 2-pass Atmos blend smear!
                    int sx0 = (std::max)(0, minX - 1), sy0 = (std::max)(0, minY - 1);
                    int sx1 = (std::min)(lev.gameMapWidth - 1, maxX + 1), sy1 = (std::min)(lev.gameMapHeight - 1, maxY + 1);
                    int sw = sx1 - sx0 + 1, sh = sy1 - sy0 + 1;
                    std::vector<egostb::GameMapCell> snap(static_cast<size_t>(sw) * sh);
                    for (int y = sy0; y <= sy1; ++y)
                        for (int x = sx0; x <= sx1; ++x)
                            snap[static_cast<size_t>(y - sy0) * sw + (x - sx0)] = lev.gameCells[static_cast<size_t>(y) * lev.gameMapWidth + x];

                    for (int gy = minY; gy <= maxY; ++gy) {
                        float dz = (c.baseZ + (gy + 0.5f) * cellStepZ) - center.z;
                        for (int gx = minX; gx <= maxX; ++gx) {
                            float dx = (c.baseX + (gx + 0.5f) * cellStepX) - center.x;
                            if (ComputeBrushNormDist(dx, dz, effRad, brushShape) > 1.0f) continue;

                            // Include empty (no-environment) weight so smearing against empty cells fades smoothly toward 0 (#11)
                            uint8_t ids[28]; int wts[28]; int nu = 0;
                            int totalKernelWeight = 0;
                            for (int oy = -1; oy <= 1; ++oy) {
                                int ny = std::clamp(gy + oy, sy0, sy1);
                                for (int ox = -1; ox <= 1; ++ox) {
                                    int nx = std::clamp(gx + ox, sx0, sx1);
                                    const auto& s = snap[static_cast<size_t>(ny - sy0) * sw + (nx - sx0)];
                                    int ws[3] = { s.atmosBlends[0], s.atmosBlends[1], (std::max)(0, 255 - s.atmosBlends[0] - s.atmosBlends[1]) };
                                    totalKernelWeight += 255;
                                    for (int k = 0; k < 3; ++k) {
                                        if (ws[k] <= 0 || s.atmosThemes[k] == 0) continue;
                                        int f = -1;
                                        for (int u = 0; u < nu; ++u) if (ids[u] == s.atmosThemes[k]) { f = u; break; }
                                        if (f >= 0) wts[f] += ws[k];
                                        else if (nu < 27) { ids[nu] = s.atmosThemes[k]; wts[nu] = ws[k]; ++nu; }
                                    }
                                }
                            }
                            if (totalKernelWeight <= 0) continue;
                            for (int a = 0; a < nu && a < 3; ++a) {
                                int best = a;
                                for (int b = a + 1; b < nu; ++b) if (wts[b] > wts[best]) best = b;
                                if (best != a) { std::swap(ids[a], ids[best]); std::swap(wts[a], wts[best]); }
                            }
                            int topN = (std::min)(nu, 3);
                            int nw[3] = { 0, 0, 0 }; uint8_t nt[3] = { 0, 0, 0 };
                            for (int a = 0; a < topN; ++a) {
                                int wScaled = (wts[a] * 255) / totalKernelWeight;
                                if (wScaled > 0) { nt[a] = ids[a]; nw[a] = wScaled; }
                            }
                            // Clamp sum to 255 (remaining 255 - sum is slot 0 = no environment, smoothly fading to 0!)
                            int sumScaled = nw[0] + nw[1] + nw[2];
                            if (sumScaled > 255) {
                                nw[0] = (std::max)(0, nw[0] - (sumScaled - 255));
                            }

                            auto& gc = lev.gameCells[static_cast<size_t>(gy) * lev.gameMapWidth + gx];
                            egostb::GameMapCell oldG = gc;
                            gc.atmosThemes[0] = (nw[0] > 0) ? nt[0] : 0;
                            gc.atmosThemes[1] = (nw[1] > 0) ? nt[1] : 0;
                            gc.atmosThemes[2] = (nw[2] > 0) ? nt[2] : 0;
                            gc.atmosBlends[0] = static_cast<uint8_t>(std::clamp(nw[0], 0, 255));
                            gc.atmosBlends[1] = static_cast<uint8_t>(std::clamp(nw[1], 0, 255 - static_cast<int>(gc.atmosBlends[0])));
                            RecordGameCell(ci, gx, gy, oldG, gc);
                            changed = true;
                        }
                    }
                }
                else {
                    bool doClear = (brushTool == ESurveyBrushTool::Clear || shiftInverse);
                    uint8_t palSlot = 0;
                    bool palFailed = false;
                    for (int gy = minY; gy <= maxY && !palFailed; ++gy) {
                        float dz = (c.baseZ + (gy + 0.5f) * cellStepZ) - center.z;
                        for (int gx = minX; gx <= maxX; ++gx) {
                            float dx = (c.baseX + (gx + 0.5f) * cellStepX) - center.x;
                            if (ComputeBrushNormDist(dx, dz, effRad, brushShape) > 1.0f) continue;
                            if (!doClear && palSlot == 0) {
                                palSlot = renderer.EnsureAtmosThemeInChunkPalette(ci, selectedAtmosTheme);
                                if (palSlot == 0) { palFailed = true; break; }
                            }
                            auto& gc = lev.gameCells[static_cast<size_t>(gy) * lev.gameMapWidth + gx];
                            egostb::GameMapCell oldG = gc;
                            gc.atmosThemes[0] = doClear ? 0 : palSlot;
                            gc.atmosThemes[1] = 0; gc.atmosThemes[2] = 0;
                            gc.atmosBlends[0] = doClear ? 0 : 255; gc.atmosBlends[1] = 0;
                            RecordGameCell(ci, gx, gy, oldG, gc);
                            changed = true;
                        }
                    }
                }
                if (changed) { c.surveyDirty = true; renderer.RefreshChunkOverlay(ci); }
            }
            else if (activeLayer == ESurveyLayer::SoundTheme) {
                if (lev.gameCells.empty() || lev.gameMapWidth <= 0 || lev.gameMapHeight <= 0) continue;
                float cellStepX = c.stepX * 4.0f;
                float cellStepZ = c.stepZ * 4.0f;
                float effRad = (std::max)(rad, 2.2f);
                float effRadSq = effRad * effRad;
                int minX = (std::max)(0, static_cast<int>(std::floor((center.x - effRad - c.baseX) / cellStepX)));
                int maxX = (std::min)(lev.gameMapWidth - 1, static_cast<int>(std::ceil((center.x + effRad - c.baseX) / cellStepX)));
                int minY = (std::max)(0, static_cast<int>(std::floor((center.z - effRad - c.baseZ) / cellStepZ)));
                int maxY = (std::min)(lev.gameMapHeight - 1, static_cast<int>(std::ceil((center.z + effRad - c.baseZ) / cellStepZ)));
                if (minX > maxX || minY > maxY) continue;

                bool changed = false;
                if (brushTool == ESurveyBrushTool::Smear && !shiftInverse) {
                    // 3x3 modal neighborhood smear for sound theme
                    int sx0 = (std::max)(0, minX - 1), sy0 = (std::max)(0, minY - 1);
                    int sx1 = (std::min)(lev.gameMapWidth - 1, maxX + 1), sy1 = (std::min)(lev.gameMapHeight - 1, maxY + 1);
                    int sw = sx1 - sx0 + 1, sh = sy1 - sy0 + 1;
                    std::vector<int8_t> snap(static_cast<size_t>(sw) * sh);
                    for (int y = sy0; y <= sy1; ++y)
                        for (int x = sx0; x <= sx1; ++x)
                            snap[static_cast<size_t>(y - sy0) * sw + (x - sx0)] = lev.gameCells[static_cast<size_t>(y) * lev.gameMapWidth + x].soundThemeIndex;

                    for (int gy = minY; gy <= maxY; ++gy) {
                        float dz = (c.baseZ + (gy + 0.5f) * cellStepZ) - center.z;
                        for (int gx = minX; gx <= maxX; ++gx) {
                            float dx = (c.baseX + (gx + 0.5f) * cellStepX) - center.x;
                            if (ComputeBrushNormDist(dx, dz, effRad, brushShape) > 1.0f) continue;
                            int8_t vals[9]; int cnts[9]; int nu = 0;
                            for (int oy = -1; oy <= 1; ++oy) {
                                int ny = std::clamp(gy + oy, sy0, sy1);
                                for (int ox = -1; ox <= 1; ++ox) {
                                    int nx = std::clamp(gx + ox, sx0, sx1);
                                    int8_t v = snap[static_cast<size_t>(ny - sy0) * sw + (nx - sx0)];
                                    int f = -1;
                                    for (int u = 0; u < nu; ++u) if (vals[u] == v) { f = u; break; }
                                    if (f >= 0) cnts[f]++;
                                    else { vals[nu] = v; cnts[nu] = 1; ++nu; }
                                }
                            }
                            int best = 0;
                            for (int u = 1; u < nu; ++u) if (cnts[u] > cnts[best]) best = u;
                            auto& gc = lev.gameCells[static_cast<size_t>(gy) * lev.gameMapWidth + gx];
                            egostb::GameMapCell oldG = gc;
                            gc.soundThemeIndex = vals[best];
                            RecordGameCell(ci, gx, gy, oldG, gc);
                            changed = true;
                        }
                    }
                }
                else {
                    bool doClear = (brushTool == ESurveyBrushTool::Clear || shiftInverse);
                    int8_t sIdx = 0;
                    bool sFailed = false;
                    for (int gy = minY; gy <= maxY && !sFailed; ++gy) {
                        float dz = (c.baseZ + (gy + 0.5f) * cellStepZ) - center.z;
                        for (int gx = minX; gx <= maxX; ++gx) {
                            float dx = (c.baseX + (gx + 0.5f) * cellStepX) - center.x;
                            if (ComputeBrushNormDist(dx, dz, effRad, brushShape) > 1.0f) continue;
                            if (!doClear && sIdx == 0) {
                                sIdx = renderer.EnsureSoundThemeInChunk(ci, selectedSoundTheme);
                                if (sIdx == 0) { sFailed = true; break; }
                            }
                            auto& gc = lev.gameCells[static_cast<size_t>(gy) * lev.gameMapWidth + gx];
                            egostb::GameMapCell oldG = gc;
                            gc.soundThemeIndex = doClear ? 0 : sIdx;
                            RecordGameCell(ci, gx, gy, oldG, gc);
                            changed = true;
                        }
                    }
                }
                if (changed) { c.surveyDirty = true; renderer.RefreshChunkOverlay(ci); }
            }
            else if (activeLayer == ESurveyLayer::Navigability) {
                int layer = std::clamp(activeNavLayer, 0, egostb::LevData::kMaxNavLayers - 1);
                auto& dstGrid = lev.getNavLayer(layer);
                if (dstGrid.size() < static_cast<size_t>(lev.width) * lev.height) {
                    dstGrid.assign(static_cast<size_t>(lev.width) * lev.height, 4);
                }
                int minGX = (std::max)(0, static_cast<int>(std::floor((center.x - rad - c.baseX) / c.stepX)));
                int maxGX = (std::min)(lev.width - 1, static_cast<int>(std::ceil((center.x + rad - c.baseX) / c.stepX)));
                int minGY = (std::max)(0, static_cast<int>(std::floor((center.z - rad - c.baseZ) / c.stepZ)));
                int maxGY = (std::min)(lev.height - 1, static_cast<int>(std::ceil((center.z + rad - c.baseZ) / c.stepZ)));
                if (minGX > maxGX || minGY > maxGY) continue;

                uint8_t val = (brushTool == ESurveyBrushTool::Clear || shiftInverse) ? 4 : static_cast<uint8_t>(navPaintState);
                bool changed = false;
                for (int gy = minGY; gy <= maxGY; ++gy) {
                    float dz = (c.baseZ + (gy + 0.5f) * c.stepZ) - center.z;
                    for (int gx = minGX; gx <= maxGX; ++gx) {
                        float dx = (c.baseX + (gx + 0.5f) * c.stepX) - center.x;
                        if (ComputeBrushNormDist(dx, dz, rad, brushShape) > 1.0f) continue;
                        size_t ni = static_cast<size_t>(gy) * lev.width + gx;
                        uint8_t oldV = dstGrid[ni];
                        if (oldV != val) {
                            dstGrid[ni] = val;
                            RecordNavCell(ci, layer, gx, gy, oldV, val);
                            changed = true;
                        }
                    }
                }
                if (changed) {
                    if (layer >= lev.navLayerCount && val != 4) lev.navLayerCount = layer + 1;
                    c.navDirty = true;
                    renderer.RefreshChunkOverlay(ci);
                }
            }
            else {
                // 1m HeightMapCell survey layers (Passability, CameraPassability, VillagerPreferability, Reflections, MinimapZones)
                int minGX = (std::max)(0, static_cast<int>(std::floor((center.x - rad - c.baseX) / c.stepX)));
                int maxGX = (std::min)(c.width - 1, static_cast<int>(std::ceil((center.x + rad - c.baseX) / c.stepX)));
                int minGY = (std::max)(0, static_cast<int>(std::floor((center.z - rad - c.baseZ) / c.stepZ)));
                int maxGY = (std::min)(c.height - 1, static_cast<int>(std::ceil((center.z + rad - c.baseZ) / c.stepZ)));
                if (minGX > maxGX || minGY > maxGY) continue;

                bool changed = false;
                for (int gy = minGY; gy <= maxGY; ++gy) {
                    float dz = (c.baseZ + gy * c.stepZ) - center.z;
                    for (int gx = minGX; gx <= maxGX; ++gx) {
                        float dx = (c.baseX + gx * c.stepX) - center.x;
                        if (ComputeBrushNormDist(dx, dz, rad, brushShape) > 1.0f) continue;
                        auto& cell = lev.getCell(gx, gy);
                        HmSurveySnap oldS = PackHm(cell);
                        ApplyHmValue(cell, shiftInverse);
                        HmSurveySnap newS = PackHm(cell);
                        if (!(oldS == newS)) {
                            RecordHmCell(ci, gx, gy, oldS, newS);
                            changed = true;
                        }
                    }
                }
                if (changed) { c.surveyDirty = true; renderer.RefreshChunkOverlay(ci); }
            }
        }
    }
};

} // namespace WorldEditor
