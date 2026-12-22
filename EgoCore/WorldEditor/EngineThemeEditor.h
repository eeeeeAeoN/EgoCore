#pragma once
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
#include "imgui.h"
#include "LandscapeRenderer.h"
#include "SplineTool.h"

namespace WorldEditor {

enum class EEngineThemeTool : int {
    Paint = 0,        // EditPlaceEngineThemeUndoable
    Smear = 1,        // EditPlaceEngineThemeBlendPenUndoable (exact 3x3 9-neighbor top-3 blend average)
    Replace = 2,      // EditReplaceEngineThemeUndoable
    FloodReplace = 3, // EditFloodReplaceEngineThemeUndoable (8-connected flood fill)
    Spline = 4,       // 3D Terrain Spline Theme Ribbon Painter
    EraseFlora = 5,   // Suppress local detail (flora) inside brush
    RestoreFlora = 6, // Restore local detail (flora) inside brush (1.0x)
    ThinFlora = 7,    // Thin local detail (flora) to target density %
    DensifyFlora = 8  // Densify local detail (flora) up to 3.0x density
};

class EngineThemeEditor {
public:
    EEngineThemeTool tool = EEngineThemeTool::Paint;
    EBrushShape brushShape = EBrushShape::Circle;
    float brushSizeExp = 2.0f; // -2.0 .. 6.0 => radius = 2^exp (0.25m .. 64m)
    bool sprayCan = true;

    // Blend & Environmental Filter parameters (#6)
    float blendStrength = 1.0f;     // 0.05..1.0 (blends into cell's top-3 theme slots instead of hard 255 overwrite!)
    bool useSlopeFilter = false;
    float minSlopeDeg = 0.0f;
    float maxSlopeDeg = 90.0f;
    bool useHeightFilter = false;
    float minHeightM = 0.0f;
    float maxHeightM = 500.0f;
    float noiseDither = 0.0f;       // 0.0..1.0 organic scatter dither

    // Local Detail (Flora) Thinning & Densifying parameters
    float floraThinDensity = 0.35f; // 0.0..1.0
    float floraDensifyMult = 2.0f;  // 1.2..3.0x

    // Theme Spline Painter (#1)
    WorldSplinePath themeSpline;
    float splineWidth = 5.0f;
    float splineSoftEdge = 1.5f;

    std::string paintGroup;
    std::string paintTheme;
    std::string replaceGroup;
    std::string replaceTheme;

    bool hasHoverHit = false;
    DirectX::XMFLOAT3 hoverPos = { 0.0f, 0.0f, 0.0f };
    std::string hoveredThemeName;
    bool isPainting = false;
    bool showOnScreenTooltips = true;

    float GetBrushRadius() const {
        return std::pow(2.0f, std::clamp(brushSizeExp, -2.0f, 6.0f));
    }

    void EnsureValidSelection(const TerrainAssets& assets) {
        if (assets.allEngineThemes.empty()) return;
        if (paintTheme.empty() || !assets.engineThemeToGroup.count(paintTheme)) {
            paintTheme = assets.allEngineThemes.front();
            auto it = assets.engineThemeToGroup.find(paintTheme);
            paintGroup = (it != assets.engineThemeToGroup.end()) ? it->second : "";
        }
        if (replaceTheme.empty() || !assets.engineThemeToGroup.count(replaceTheme)) {
            replaceTheme = assets.allEngineThemes.front();
            auto it = assets.engineThemeToGroup.find(replaceTheme);
            replaceGroup = (it != assets.engineThemeToGroup.end()) ? it->second : "";
        }
    }

    void ClearHistory() {
        undoStack_.clear();
        redoStack_.clear();
        activeStroke_.clear();
        isPainting = false;
    }

    bool CanUndo() const { return !undoStack_.empty(); }
    bool CanRedo() const { return !redoStack_.empty(); }

    void Undo(LandscapeRenderer& renderer) {
        if (undoStack_.empty()) return;
        StrokeRecord stroke = std::move(undoStack_.back());
        undoStack_.pop_back();
        ApplyStrokeDeltas(renderer, stroke, false);
        redoStack_.push_back(std::move(stroke));
    }

    void Redo(LandscapeRenderer& renderer) {
        if (redoStack_.empty()) return;
        StrokeRecord stroke = std::move(redoStack_.back());
        redoStack_.pop_back();
        ApplyStrokeDeltas(renderer, stroke, true);
        undoStack_.push_back(std::move(stroke));
    }

    // Whole-map Replace All across all loaded live chunks (undoable)
    int ReplaceAllInLoadedMaps(LandscapeRenderer& renderer) {
        if (paintTheme.empty() || replaceTheme.empty()) return 0;
        if (detail::ToLowerCopy(paintTheme) == detail::ToLowerCopy(replaceTheme)) return 0;

        BeginStroke();
        int changedCount = 0;
        auto& chunks = renderer.GetChunks();
        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev) continue;
            int srcSlot = FindThemeSlotInChunk(*c.lev, replaceTheme);
            if (srcSlot <= 0) continue;

            uint8_t dstSlot = renderer.EnsureThemeInChunkPalette(ci, paintTheme);
            if (dstSlot == 0 || dstSlot == srcSlot) continue;

            bool chunkChanged = false;
            for (int y = 0; y < c.height; ++y) {
                for (int x = 0; x < c.width; ++x) {
                    auto& cell = c.lev->getCell(x, y);
                    if (CellUsesThemeSlot(cell, static_cast<uint8_t>(srcSlot))) {
                        uint8_t oldTh[3] = { cell.themes[0], cell.themes[1], cell.themes[2] };
                        uint8_t oldBl[2] = { cell.blends[0], cell.blends[1] };
                        ReplaceSlotInCell(cell, static_cast<uint8_t>(srcSlot), dstSlot);
                        RecordCellChange(ci, x, y, oldTh, oldBl, cell.themes, cell.blends);
                        chunkChanged = true;
                        ++changedCount;
                    }
                }
            }
            if (chunkChanged) {
                renderer.RefreshChunkThemes(ci);
            }
        }
        EndStroke(renderer);
        return changedCount;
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
        hoveredThemeName.clear();
        if (isHovered || isPainting) {
            DirectX::XMFLOAT3 ro, rd;
            if (renderer.BuildPickRay(io.MousePos.x - canvasPos.x, io.MousePos.y - canvasPos.y, canvasSize.x, canvasSize.y, ro, rd)) {
                float hitT = 1e9f;
                if (renderer.RayIntersectTerrain(ro, rd, hitT)) {
                    hoverPos = { ro.x + rd.x * hitT, ro.y + rd.y * hitT, ro.z + rd.z * hitT };
                    hasHoverHit = true;
                    hoveredThemeName = SampleDominantThemeAt(renderer, hoverPos.x, hoverPos.z);
                }
            }
        }

        bool lClicked = isHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        bool lDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
        bool lReleased = ImGui::IsMouseReleased(ImGuiMouseButton_Left);

        if (tool == EEngineThemeTool::Spline) {
            themeSpline.UpdateAndDraw(renderer, dl, canvasPos, canvasSize, isHovered, IM_COL32(95, 225, 130, 245), splineWidth + splineSoftEdge * 2.0f, 0.0f, 0.0f);
            return;
        }

        if (io.KeyCtrl) {
            // Ctrl + Left-Click = Eyedropper (Ctrl+Shift picks Replace theme)
            if (lClicked && hasHoverHit && !hoveredThemeName.empty()) {
                const TerrainAssets* assets = renderer.GetAssets();
                std::string grp;
                if (assets) {
                    auto it = assets->engineThemeToGroup.find(hoveredThemeName);
                    if (it != assets->engineThemeToGroup.end()) grp = it->second;
                }
                if (io.KeyShift) {
                    replaceTheme = hoveredThemeName;
                    if (!grp.empty()) replaceGroup = grp;
                }
                else {
                    paintTheme = hoveredThemeName;
                    if (!grp.empty()) paintGroup = grp;
                }
            }
        }
        else if (tool == EEngineThemeTool::FloodReplace) {
            if (lClicked && hasHoverHit) {
                BeginStroke();
                ApplyFloodReplace(renderer, hoverPos);
                EndStroke(renderer);
            }
        }
        else {
            if (lClicked && hasHoverHit) {
                BeginStroke();
                isPainting = true;
                floraRebuildTimer_ = 0.0f;
                size_t prevCnt = activeStroke_.size();
                ApplyCurrentBrush(renderer, hoverPos);
                if (activeStroke_.size() != prevCnt) {
                    renderer.RebuildFlora();
                }
            }
            else if (isPainting && lDown && sprayCan && hasHoverHit) {
                size_t prevCnt = activeStroke_.size();
                ApplyCurrentBrush(renderer, hoverPos);
                if (activeStroke_.size() != prevCnt) floraDirtyLive_ = true;
                floraRebuildTimer_ += io.DeltaTime;
                if (floraDirtyLive_ && floraRebuildTimer_ >= 0.08f) {
                    floraRebuildTimer_ = 0.0f;
                    floraDirtyLive_ = false;
                    renderer.RebuildFlora();
                }
            }
            else if (isPainting && (lReleased || !lDown)) {
                EndStroke(renderer);
                isPainting = false;
                floraDirtyLive_ = false;
                floraRebuildTimer_ = 0.0f;
            }
        }

        // Draw terrain-conforming 3D brush ring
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
                if (project({ wx, wy + 0.16f, wz }, scr)) {
                    if (hasPrev) dl->AddLine(prev, scr, col, thick);
                    prev = scr;
                    hasPrev = true;
                    if (!hasFirst) { first = scr; hasFirst = true; }
                }
                else {
                    hasPrev = false;
                }
            }
            if (hasPrev && hasFirst) dl->AddLine(prev, first, col, thick);
        };

        if (hasHoverHit) {
            ImU32 ringCol = io.KeyCtrl
                ? IM_COL32(80, 225, 255, 240)
                : (tool == EEngineThemeTool::Smear ? IM_COL32(115, 235, 145, 240)
                : (tool == EEngineThemeTool::Replace ? IM_COL32(95, 195, 255, 240)
                : (tool == EEngineThemeTool::FloodReplace ? IM_COL32(255, 165, 70, 240)
                : IM_COL32(245, 200, 70, 240))));

            float rad = (tool == EEngineThemeTool::FloodReplace) ? 1.5f : GetBrushRadius();
            DrawBrushShapeOnTerrain(renderer, dl, canvasPos, canvasSize, hoverPos, rad, brushShape, ringCol, 2.2f);
            ImVec2 cScr;
            if (project({ hoverPos.x, hoverPos.y + 0.16f, hoverPos.z }, cScr)) {
                dl->AddCircleFilled(cScr, 3.5f, ringCol);
                char buf[192];
                if (io.KeyCtrl) {
                    snprintf(buf, sizeof(buf), "%s: %s",
                        io.KeyShift ? "Pick Replace" : "Pick Theme",
                        hoveredThemeName.empty() ? "(none)" : hoveredThemeName.c_str());
                }
                else if (tool == EEngineThemeTool::FloodReplace) {
                    snprintf(buf, sizeof(buf), "Flood Replace | Hover: %s",
                        hoveredThemeName.empty() ? "(none)" : hoveredThemeName.c_str());
                }
                else {
                    snprintf(buf, sizeof(buf), "R: %.2f m | %s",
                        rad, hoveredThemeName.empty() ? "(none)" : hoveredThemeName.c_str());
                }
                if (showOnScreenTooltips) {
                    dl->AddText(ImVec2(cScr.x + 11.0f, cScr.y - 16.0f), IM_COL32(12, 12, 16, 230), buf);
                    dl->AddText(ImVec2(cScr.x + 10.0f, cScr.y - 17.0f), ringCol, buf);
                }
            }
        }
    }

private:
    struct CellThemeDelta {
        int chunkIdx = 0;
        int gx = 0;
        int gy = 0;
        uint8_t oldThemes[3] = { 0, 0, 0 };
        uint8_t oldBlends[2] = { 255, 0 };
        uint8_t newThemes[3] = { 0, 0, 0 };
        uint8_t newBlends[2] = { 255, 0 };
    };
    using StrokeRecord = std::vector<CellThemeDelta>;

    std::vector<StrokeRecord> undoStack_;
    std::vector<StrokeRecord> redoStack_;
    std::unordered_map<uint64_t, CellThemeDelta> activeStroke_;
    float floraRebuildTimer_ = 0.0f;
    bool floraDirtyLive_ = false;

    static uint64_t MakeCellKey(int ci, int gx, int gy) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(ci)) << 32) |
               (static_cast<uint64_t>(static_cast<uint16_t>(gy)) << 16) |
               static_cast<uint64_t>(static_cast<uint16_t>(gx));
    }

    static int FindThemeSlotInChunk(const egostb::LevData& lev, const std::string& themeName) {
        if (themeName.empty()) return -1;
        std::string low = detail::ToLowerCopy(themeName);
        for (size_t i = 1; i < lev.themePalette.size() && i < 256; ++i) {
            if (!lev.themePalette[i].name.empty() &&
                detail::ToLowerCopy(lev.themePalette[i].name) == low) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    static bool CellUsesThemeSlot(const egostb::HeightMapCell& cell, uint8_t slot) {
        int w0 = cell.blends[0];
        int w1 = cell.blends[1];
        int w2 = (std::max)(0, 255 - w0 - w1);
        if (cell.themes[0] == slot && w0 > 0) return true;
        if (cell.themes[1] == slot && w1 > 0) return true;
        if (cell.themes[2] == slot && w2 > 0) return true;
        return false;
    }

    // Replaces srcSlot with dstSlot in a cell while preserving blend weights (and merging if dstSlot already exists)
    static void ReplaceSlotInCell(egostb::HeightMapCell& cell, uint8_t srcSlot, uint8_t dstSlot) {
        int w[3] = {
            cell.blends[0],
            cell.blends[1],
            (std::max)(0, 255 - static_cast<int>(cell.blends[0]) - static_cast<int>(cell.blends[1]))
        };
        uint8_t th[3] = { cell.themes[0], cell.themes[1], cell.themes[2] };
        for (int k = 0; k < 3; ++k) {
            if (th[k] == srcSlot && w[k] > 0) th[k] = dstSlot;
        }
        // Merge duplicate slots if dstSlot was already present on another layer
        uint8_t outTh[3] = { 0, 0, 0 };
        int outW[3] = { 0, 0, 0 };
        int count = 0;
        for (int k = 0; k < 3; ++k) {
            if (w[k] <= 0) continue;
            int found = -1;
            for (int j = 0; j < count; ++j) {
                if (outTh[j] == th[k]) { found = j; break; }
            }
            if (found >= 0) {
                outW[found] += w[k];
            }
            else if (count < 3) {
                outTh[count] = th[k];
                outW[count] = w[k];
                ++count;
            }
        }
        int total = outW[0] + outW[1] + outW[2];
        if (total <= 0) {
            cell.themes[0] = dstSlot; cell.themes[1] = 0; cell.themes[2] = 0;
            cell.blends[0] = 255; cell.blends[1] = 0;
            return;
        }
        // Sort descending by weight for clean storage
        for (int a = 0; a < 2; ++a) {
            for (int b = a + 1; b < 3; ++b) {
                if (outW[b] > outW[a]) {
                    std::swap(outW[a], outW[b]);
                    std::swap(outTh[a], outTh[b]);
                }
            }
        }
        cell.themes[0] = outTh[0];
        cell.themes[1] = (outW[1] > 0) ? outTh[1] : 0;
        cell.themes[2] = (outW[2] > 0) ? outTh[2] : 0;
        cell.blends[0] = static_cast<uint8_t>(std::clamp(outW[0], 0, 255));
        cell.blends[1] = static_cast<uint8_t>(std::clamp(outW[1], 0, 255 - static_cast<int>(cell.blends[0])));
    }

    static std::string SampleDominantThemeAt(const LandscapeRenderer& renderer, float wx, float wz) {
        const auto& chunks = renderer.GetChunks();
        for (const auto& c : chunks) {
            if (!c.lev || c.width < 2 || c.height < 2) continue;
            int gx = static_cast<int>(std::lround((wx - c.baseX) / c.stepX));
            int gy = static_cast<int>(std::lround((wz - c.baseZ) / c.stepZ));
            if (gx >= 0 && gx < c.width && gy >= 0 && gy < c.height) {
                const auto& cell = c.lev->getCell(gx, gy);
                int w0 = cell.blends[0];
                int w1 = cell.blends[1];
                int w2 = (std::max)(0, 255 - w0 - w1);
                uint8_t bestSlot = cell.themes[0];
                int bestW = w0;
                if (w1 > bestW) { bestW = w1; bestSlot = cell.themes[1]; }
                if (w2 > bestW) { bestW = w2; bestSlot = cell.themes[2]; }
                if (bestSlot < c.lev->themePalette.size()) {
                    return c.lev->themePalette[bestSlot].name;
                }
            }
        }
        return {};
    }

    void BeginStroke() {
        activeStroke_.clear();
    }

    void RecordCellChange(int ci, int gx, int gy,
                          const uint8_t oldTh[3], const uint8_t oldBl[2],
                          const uint8_t newTh[3], const uint8_t newBl[2]) {
        if (oldTh[0] == newTh[0] && oldTh[1] == newTh[1] && oldTh[2] == newTh[2] &&
            oldBl[0] == newBl[0] && oldBl[1] == newBl[1]) {
            return;
        }
        floraDirtyLive_ = true;
        uint64_t key = MakeCellKey(ci, gx, gy);
        auto it = activeStroke_.find(key);
        if (it == activeStroke_.end()) {
            CellThemeDelta d;
            d.chunkIdx = ci;
            d.gx = gx;
            d.gy = gy;
            std::memcpy(d.oldThemes, oldTh, 3);
            std::memcpy(d.oldBlends, oldBl, 2);
            std::memcpy(d.newThemes, newTh, 3);
            std::memcpy(d.newBlends, newBl, 2);
            activeStroke_.emplace(key, d);
        }
        else {
            std::memcpy(it->second.newThemes, newTh, 3);
            std::memcpy(it->second.newBlends, newBl, 2);
        }
    }

    void EndStroke(LandscapeRenderer& renderer) {
        if (activeStroke_.empty()) return;
        StrokeRecord rec;
        rec.reserve(activeStroke_.size());
        for (const auto& kv : activeStroke_) {
            const auto& d = kv.second;
            if (d.oldThemes[0] != d.newThemes[0] || d.oldThemes[1] != d.newThemes[1] || d.oldThemes[2] != d.newThemes[2] ||
                d.oldBlends[0] != d.newBlends[0] || d.oldBlends[1] != d.newBlends[1]) {
                rec.push_back(d);
            }
        }
        activeStroke_.clear();
        if (rec.empty()) return;
        undoStack_.push_back(std::move(rec));
        if (undoStack_.size() > 64) undoStack_.erase(undoStack_.begin());
        redoStack_.clear();
        renderer.RebuildFlora();
    }

    void ApplyStrokeDeltas(LandscapeRenderer& renderer, const StrokeRecord& stroke, bool useNew) {
        auto& chunks = renderer.GetChunks();
        std::unordered_set<int> touchedChunks;
        for (const auto& d : stroke) {
            if (d.chunkIdx < 0 || d.chunkIdx >= static_cast<int>(chunks.size())) continue;
            auto& c = chunks[d.chunkIdx];
            if (!c.lev || d.gx < 0 || d.gx >= c.width || d.gy < 0 || d.gy >= c.height) continue;
            auto& cell = c.lev->getCell(d.gx, d.gy);
            if (useNew) {
                std::memcpy(cell.themes, d.newThemes, 3);
                std::memcpy(cell.blends, d.newBlends, 2);
            }
            else {
                std::memcpy(cell.themes, d.oldThemes, 3);
                std::memcpy(cell.blends, d.oldBlends, 2);
            }
            touchedChunks.insert(d.chunkIdx);
        }
        for (int ci : touchedChunks) {
            renderer.RefreshChunkThemes(ci);
        }
        if (!touchedChunks.empty()) {
            renderer.RebuildFlora();
        }
    }

    static void BlendThemeIntoCell(egostb::HeightMapCell& cell, uint8_t palSlot, float alpha) {
        if (alpha >= 0.99f) {
            cell.themes[0] = palSlot; cell.themes[1] = 0; cell.themes[2] = 0;
            cell.blends[0] = 255; cell.blends[1] = 0;
            return;
        }
        int w0 = cell.blends[0];
        int w1 = cell.blends[1];
        int w2 = (std::max)(0, 255 - w0 - w1);
        std::unordered_map<uint8_t, float> acc;
        if (cell.themes[0] != 0 && w0 > 0) acc[cell.themes[0]] += static_cast<float>(w0) * (1.0f - alpha);
        if (cell.themes[1] != 0 && w1 > 0) acc[cell.themes[1]] += static_cast<float>(w1) * (1.0f - alpha);
        if (cell.themes[2] != 0 && w2 > 0) acc[cell.themes[2]] += static_cast<float>(w2) * (1.0f - alpha);
        acc[palSlot] += 255.0f * alpha;

        std::vector<std::pair<float, uint8_t>> sorted;
        for (const auto& kv : acc) if (kv.second > 0.5f) sorted.push_back({ kv.second, kv.first });
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        if (sorted.size() > 3) sorted.resize(3);
        float sum = 0.0f;
        for (const auto& p : sorted) sum += p.first;
        cell.themes[0] = sorted.size() > 0 ? sorted[0].second : palSlot;
        cell.themes[1] = sorted.size() > 1 ? sorted[1].second : 0;
        cell.themes[2] = sorted.size() > 2 ? sorted[2].second : 0;
        if (sum > 1e-4f) {
            int b0 = static_cast<int>(std::round(sorted[0].first * 255.0f / sum));
            int b1 = sorted.size() > 1 ? static_cast<int>(std::round(sorted[1].first * 255.0f / sum)) : 0;
            b0 = std::clamp(b0, 0, 255);
            b1 = std::clamp(b1, 0, 255 - b0);
            cell.blends[0] = static_cast<uint8_t>(b0);
            cell.blends[1] = static_cast<uint8_t>(b1);
        }
        else {
            cell.blends[0] = 255; cell.blends[1] = 0;
        }
    }

public:
    int ApplyThemeSpline(LandscapeRenderer& renderer) {
        if (paintTheme.empty() || themeSpline.points.size() < 2) return 0;
        std::vector<SplineSamplePoint> samples;
        themeSpline.SampleUniform(0.5f, samples);
        if (samples.empty()) return 0;

        BeginStroke();
        int changed = 0;
        float halfW = (std::max)(0.5f, splineWidth * 0.5f);
        float totalR = halfW + (std::max)(0.0f, splineSoftEdge);
        auto& chunks = renderer.GetChunks();

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev || c.width < 2 || c.height < 2) continue;
            uint8_t palSlot = 0;
            bool chunkChanged = false;

            for (int gy = 0; gy < c.height; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = 0; gx < c.width; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    float minDistSq = totalR * totalR + 1.0f;
                    for (const auto& sp : samples) {
                        float dx = wx - sp.pos.x;
                        float dz = wz - sp.pos.z;
                        float d2 = dx * dx + dz * dz;
                        if (d2 < minDistSq) minDistSq = d2;
                    }
                    if (minDistSq > totalR * totalR) continue;
                    float dist = std::sqrt(minDistSq);
                    float alpha = (dist <= halfW) ? blendStrength : blendStrength * (1.0f - (dist - halfW) / (std::max)(0.01f, splineSoftEdge));
                    if (alpha <= 0.01f) continue;

                    if (palSlot == 0) {
                        palSlot = renderer.EnsureThemeInChunkPalette(ci, paintTheme);
                        if (palSlot == 0) break;
                    }
                    auto& cell = c.lev->getCell(gx, gy);
                    uint8_t oldTh[3] = { cell.themes[0], cell.themes[1], cell.themes[2] };
                    uint8_t oldBl[2] = { cell.blends[0], cell.blends[1] };
                    BlendThemeIntoCell(cell, palSlot, alpha);
                    RecordCellChange(ci, gx, gy, oldTh, oldBl, cell.themes, cell.blends);
                    chunkChanged = true;
                    ++changed;
                }
            }
            if (chunkChanged) renderer.RefreshChunkThemes(ci);
        }
        EndStroke(renderer);
        return changed;
    }

    void ApplyCurrentBrush(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& center) {
        float rad = GetBrushRadius();
        float radSq = rad * rad;
        auto& chunks = renderer.GetChunks();
        bool floraMaskEdited = false;

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev || c.width < 2 || c.height < 2) continue;

            int minGX = (std::max)(0, static_cast<int>(std::floor((center.x - rad - c.baseX) / c.stepX)));
            int maxGX = (std::min)(c.width - 1, static_cast<int>(std::ceil((center.x + rad - c.baseX) / c.stepX)));
            int minGY = (std::max)(0, static_cast<int>(std::floor((center.z - rad - c.baseZ) / c.stepZ)));
            int maxGY = (std::min)(c.height - 1, static_cast<int>(std::ceil((center.z + rad - c.baseZ) / c.stepZ)));
            if (minGX > maxGX || minGY > maxGY) continue;

            if (tool == EEngineThemeTool::EraseFlora || tool == EEngineThemeTool::RestoreFlora ||
                tool == EEngineThemeTool::ThinFlora || tool == EEngineThemeTool::DensifyFlora) {
                if (c.floraMask.size() != static_cast<size_t>(c.width) * c.height) {
                    c.floraMask.assign(static_cast<size_t>(c.width) * c.height, 128); // 128 = 1.0x normal
                }
                uint8_t targetMask = 128;
                if (tool == EEngineThemeTool::EraseFlora) {
                    targetMask = 0;
                }
                else if (tool == EEngineThemeTool::RestoreFlora) {
                    targetMask = 128;
                }
                else if (tool == EEngineThemeTool::ThinFlora) {
                    targetMask = static_cast<uint8_t>(std::clamp(floraThinDensity * 128.0f, 1.0f, 127.0f));
                }
                else if (tool == EEngineThemeTool::DensifyFlora) {
                    float t = std::clamp((floraDensifyMult - 1.0f) * 0.5f, 0.05f, 1.0f);
                    targetMask = static_cast<uint8_t>(128 + static_cast<int>(t * 127.0f));
                }
                for (int gy = minGY; gy <= maxGY; ++gy) {
                    float dz = (c.baseZ + gy * c.stepZ) - center.z;
                    for (int gx = minGX; gx <= maxGX; ++gx) {
                        float dx = (c.baseX + gx * c.stepX) - center.x;
                        if (ComputeBrushNormDist(dx, dz, rad, brushShape) > 1.0f) continue;
                        size_t idx = static_cast<size_t>(gy) * c.width + gx;
                        if (c.floraMask[idx] != targetMask) {
                            c.floraMask[idx] = targetMask;
                            floraMaskEdited = true;
                        }
                    }
                }
                continue;
            }

            if (tool == EEngineThemeTool::Paint) {
                if (paintTheme.empty()) continue;
                uint8_t palSlot = 0;
                bool palFailed = false;
                bool chunkChanged = false;
                for (int gy = minGY; gy <= maxGY && !palFailed; ++gy) {
                    float wz = c.baseZ + gy * c.stepZ;
                    float dz = wz - center.z;
                    for (int gx = minGX; gx <= maxGX; ++gx) {
                        float wx = c.baseX + gx * c.stepX;
                        float dx = wx - center.x;
                        float nd = ComputeBrushNormDist(dx, dz, rad, brushShape);
                        if (nd > 1.0f) continue;

                        auto& cell = c.lev->getCell(gx, gy);
                        if (useHeightFilter && (cell.height < minHeightM || cell.height > maxHeightM)) continue;
                        if (useSlopeFilter) {
                            int gx0 = (std::max)(0, gx - 1), gx1 = (std::min)(c.width - 1, gx + 1);
                            int gy0 = (std::max)(0, gy - 1), gy1 = (std::min)(c.height - 1, gy + 1);
                            float dhx = (c.lev->getCell(gx1, gy).height - c.lev->getCell(gx0, gy).height) / (std::max)(1.0f, static_cast<float>(gx1 - gx0) * c.stepX);
                            float dhz = (c.lev->getCell(gx, gy1).height - c.lev->getCell(gx, gy0).height) / (std::max)(1.0f, static_cast<float>(gy1 - gy0) * c.stepZ);
                            float slopeDeg = std::atan(std::sqrt(dhx * dhx + dhz * dhz)) * (180.0f / 3.14159265f);
                            if (slopeDeg < minSlopeDeg || slopeDeg > maxSlopeDeg) continue;
                        }
                        if (noiseDither > 0.01f) {
                            uint32_t h = static_cast<uint32_t>(gx * 374761393u + gy * 668265263u + ci * 1442695041u);
                            h = (h ^ (h >> 13)) * 1274126177u;
                            float rn = static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
                            if (rn < noiseDither * nd) continue;
                        }

                        if (palSlot == 0) {
                            palSlot = renderer.EnsureThemeInChunkPalette(ci, paintTheme);
                            if (palSlot == 0) { palFailed = true; break; }
                        }
                        uint8_t oldTh[3] = { cell.themes[0], cell.themes[1], cell.themes[2] };
                        uint8_t oldBl[2] = { cell.blends[0], cell.blends[1] };
                        float effAlpha = (blendStrength >= 0.99f) ? 1.0f : std::clamp(blendStrength * (1.0f - nd * 0.65f), 0.05f, 1.0f);
                        BlendThemeIntoCell(cell, palSlot, effAlpha);
                        RecordCellChange(ci, gx, gy, oldTh, oldBl, cell.themes, cell.blends);
                        chunkChanged = true;
                    }
                }
                if (chunkChanged) renderer.RefreshChunkThemes(ci);
            }
            else if (tool == EEngineThemeTool::Replace) {
                if (paintTheme.empty() || replaceTheme.empty()) continue;
                if (detail::ToLowerCopy(paintTheme) == detail::ToLowerCopy(replaceTheme)) continue;
                int srcSlot = FindThemeSlotInChunk(*c.lev, replaceTheme);
                if (srcSlot <= 0) continue;

                uint8_t dstSlot = 0;
                bool dstFailed = false;
                bool chunkChanged = false;
                for (int gy = minGY; gy <= maxGY && !dstFailed; ++gy) {
                    float wz = c.baseZ + gy * c.stepZ;
                    float dz = wz - center.z;
                    for (int gx = minGX; gx <= maxGX; ++gx) {
                        float wx = c.baseX + gx * c.stepX;
                        float dx = wx - center.x;
                        if (ComputeBrushNormDist(dx, dz, rad, brushShape) > 1.0f) continue;
                        auto& cell = c.lev->getCell(gx, gy);
                        if (!CellUsesThemeSlot(cell, static_cast<uint8_t>(srcSlot))) continue;
                        if (dstSlot == 0) {
                            dstSlot = renderer.EnsureThemeInChunkPalette(ci, paintTheme);
                            if (dstSlot == 0) { dstFailed = true; break; }
                        }
                        uint8_t oldTh[3] = { cell.themes[0], cell.themes[1], cell.themes[2] };
                        uint8_t oldBl[2] = { cell.blends[0], cell.blends[1] };
                        ReplaceSlotInCell(cell, static_cast<uint8_t>(srcSlot), dstSlot);
                        RecordCellChange(ci, gx, gy, oldTh, oldBl, cell.themes, cell.blends);
                        chunkChanged = true;
                    }
                }
                if (chunkChanged) renderer.RefreshChunkThemes(ci);
            }
            else if (tool == EEngineThemeTool::Smear) {
                // Exact FableWin EditPlaceEngineThemeBlendPenUndoable:
                // 2-pass 3x3 9-neighbor theme weight average, dropping weights < 16, keeping top 3 normalized to 255.
                int snapX0 = (std::max)(0, minGX - 1);
                int snapY0 = (std::max)(0, minGY - 1);
                int snapX1 = (std::min)(c.width - 1, maxGX + 1);
                int snapY1 = (std::min)(c.height - 1, maxGY + 1);
                int sw = snapX1 - snapX0 + 1;
                int sh = snapY1 - snapY0 + 1;
                struct CellSnap { uint8_t th[3]; uint8_t bl[2]; };
                std::vector<CellSnap> snap(static_cast<size_t>(sw) * sh);
                for (int y = snapY0; y <= snapY1; ++y) {
                    for (int x = snapX0; x <= snapX1; ++x) {
                        const auto& cell = c.lev->getCell(x, y);
                        auto& s = snap[static_cast<size_t>(y - snapY0) * sw + (x - snapX0)];
                        std::memcpy(s.th, cell.themes, 3);
                        std::memcpy(s.bl, cell.blends, 2);
                    }
                }

                bool chunkChanged = false;
                for (int gy = minGY; gy <= maxGY; ++gy) {
                    float wz = c.baseZ + gy * c.stepZ;
                    float dz = wz - center.z;
                    for (int gx = minGX; gx <= maxGX; ++gx) {
                        float wx = c.baseX + gx * c.stepX;
                        float dx = wx - center.x;
                        if (ComputeBrushNormDist(dx, dz, rad, brushShape) > 1.0f) continue;

                        uint8_t slotIds[27];
                        int slotWeights[27];
                        int numUnique = 0;

                        for (int oy = -1; oy <= 1; ++oy) {
                            int ny = std::clamp(gy + oy, snapY0, snapY1);
                            for (int ox = -1; ox <= 1; ++ox) {
                                int nx = std::clamp(gx + ox, snapX0, snapX1);
                                const auto& s = snap[static_cast<size_t>(ny - snapY0) * sw + (nx - snapX0)];
                                int w0 = s.bl[0];
                                int w1 = s.bl[1];
                                int w2 = (std::max)(0, 255 - w0 - w1);
                                int ws[3] = { w0, w1, w2 };
                                for (int k = 0; k < 3; ++k) {
                                    if (ws[k] <= 0) continue;
                                    uint8_t sid = s.th[k];
                                    int found = -1;
                                    for (int u = 0; u < numUnique; ++u) {
                                        if (slotIds[u] == sid) { found = u; break; }
                                    }
                                    if (found >= 0) slotWeights[found] += ws[k];
                                    else if (numUnique < 27) {
                                        slotIds[numUnique] = sid;
                                        slotWeights[numUnique] = ws[k];
                                        ++numUnique;
                                    }
                                }
                            }
                        }

                        // Filter out negligible theme weights (< 16 across the 9-cell neighborhood)
                        int kept = 0;
                        for (int u = 0; u < numUnique; ++u) {
                            if (slotWeights[u] >= 16) {
                                slotIds[kept] = slotIds[u];
                                slotWeights[kept] = slotWeights[u];
                                ++kept;
                            }
                        }
                        if (kept == 0 && numUnique > 0) kept = numUnique;
                        if (kept == 0) continue;

                        // Pick top 3 themes descending by accumulated weight
                        for (int a = 0; a < kept && a < 3; ++a) {
                            int best = a;
                            for (int b = a + 1; b < kept; ++b) {
                                if (slotWeights[b] > slotWeights[best]) best = b;
                            }
                            if (best != a) {
                                std::swap(slotIds[a], slotIds[best]);
                                std::swap(slotWeights[a], slotWeights[best]);
                            }
                        }
                        int topN = (std::min)(kept, 3);
                        int sumW = 0;
                        for (int a = 0; a < topN; ++a) sumW += slotWeights[a];
                        if (sumW <= 0) continue;

                        uint8_t newTh[3] = { 0, 0, 0 };
                        int normW[3] = { 0, 0, 0 };
                        for (int a = 0; a < topN; ++a) {
                            newTh[a] = slotIds[a];
                            normW[a] = (slotWeights[a] * 255) / sumW;
                        }
                        int rem = 255 - (normW[0] + normW[1] + normW[2]);
                        normW[0] += rem;

                        auto& cell = c.lev->getCell(gx, gy);
                        uint8_t oldTh[3] = { cell.themes[0], cell.themes[1], cell.themes[2] };
                        uint8_t oldBl[2] = { cell.blends[0], cell.blends[1] };
                        cell.themes[0] = newTh[0];
                        cell.themes[1] = (normW[1] > 0) ? newTh[1] : 0;
                        cell.themes[2] = (normW[2] > 0) ? newTh[2] : 0;
                        cell.blends[0] = static_cast<uint8_t>(std::clamp(normW[0], 0, 255));
                        cell.blends[1] = static_cast<uint8_t>(std::clamp(normW[1], 0, 255 - static_cast<int>(cell.blends[0])));
                        RecordCellChange(ci, gx, gy, oldTh, oldBl, cell.themes, cell.blends);
                        chunkChanged = true;
                    }
                }
                if (chunkChanged) renderer.RefreshChunkThemes(ci);
            }
        }
        if (floraMaskEdited) {
            renderer.RebuildFlora();
        }
    }

    // 8-connected Flood Replace matching FableWin EditFloodReplaceEngineThemeUndoable
    void ApplyFloodReplace(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& hitPos) {
        if (paintTheme.empty()) return;
        auto& chunks = renderer.GetChunks();

        int targetChunk = -1;
        int startGX = -1, startGY = -1;
        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            const auto& c = chunks[ci];
            if (!c.lev || c.width < 2 || c.height < 2) continue;
            int gx = static_cast<int>(std::lround((hitPos.x - c.baseX) / c.stepX));
            int gy = static_cast<int>(std::lround((hitPos.z - c.baseZ) / c.stepZ));
            if (gx >= 0 && gx < c.width && gy >= 0 && gy < c.height) {
                targetChunk = ci;
                startGX = gx;
                startGY = gy;
                break;
            }
        }
        if (targetChunk < 0) return;

        auto& c = chunks[targetChunk];
        // Determine source theme slot: use configured replaceTheme if present on clicked cell, otherwise clicked cell's dominant theme
        int srcSlot = FindThemeSlotInChunk(*c.lev, replaceTheme);
        const auto& startCell = c.lev->getCell(startGX, startGY);
        if (srcSlot <= 0 || !CellUsesThemeSlot(startCell, static_cast<uint8_t>(srcSlot))) {
            int w0 = startCell.blends[0], w1 = startCell.blends[1], w2 = (std::max)(0, 255 - w0 - w1);
            uint8_t dom = startCell.themes[0]; int dw = w0;
            if (w1 > dw) { dw = w1; dom = startCell.themes[1]; }
            if (w2 > dw) { dw = w2; dom = startCell.themes[2]; }
            srcSlot = dom;
        }
        if (srcSlot <= 0) return;

        uint8_t dstSlot = renderer.EnsureThemeInChunkPalette(targetChunk, paintTheme);
        if (dstSlot == 0 || dstSlot == static_cast<uint8_t>(srcSlot)) return;

        std::vector<uint8_t> visited(static_cast<size_t>(c.width) * c.height, 0);
        std::queue<std::pair<int, int>> q;
        q.push({ startGX, startGY });
        visited[static_cast<size_t>(startGY) * c.width + startGX] = 1;

        static const int kDX[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
        static const int kDY[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };
        bool changed = false;

        while (!q.empty()) {
            auto [gx, gy] = q.front();
            q.pop();
            auto& cell = c.lev->getCell(gx, gy);
            if (!CellUsesThemeSlot(cell, static_cast<uint8_t>(srcSlot))) continue;

            uint8_t oldTh[3] = { cell.themes[0], cell.themes[1], cell.themes[2] };
            uint8_t oldBl[2] = { cell.blends[0], cell.blends[1] };
            ReplaceSlotInCell(cell, static_cast<uint8_t>(srcSlot), dstSlot);
            RecordCellChange(targetChunk, gx, gy, oldTh, oldBl, cell.themes, cell.blends);
            changed = true;

            for (int d = 0; d < 8; ++d) {
                int nx = gx + kDX[d];
                int ny = gy + kDY[d];
                if (nx < 0 || nx >= c.width || ny < 0 || ny >= c.height) continue;
                size_t nidx = static_cast<size_t>(ny) * c.width + nx;
                if (visited[nidx]) continue;
                visited[nidx] = 1;
                if (CellUsesThemeSlot(c.lev->getCell(nx, ny), static_cast<uint8_t>(srcSlot))) {
                    q.push({ nx, ny });
                }
            }
        }
        if (changed) {
            renderer.RefreshChunkThemes(targetChunk);
        }
    }
};

} // namespace WorldEditor
