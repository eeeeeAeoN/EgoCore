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

namespace WorldEditor {

enum class EWaterTool : int {
    Lake = 0,        // EditFloodFillWaterUndoable with live preview plane
    Sea = 1,         // Flood fill at engine.def SeaHeight (editable with warning)
    River = 2,       // CEditRiver Bezier spline + EditGenerateRiverUndoable
    RemoveWater = 3, // EditFloodRemoveWaterUndoable (8-connected)
    SculptWater = 4  // Brush-based water surface sculpting (Raise/Lower, Level, Smooth)
};

enum class EWaterSculptOp : int {
    RaiseLower = 0,
    Level = 1,
    Smooth = 2
};

enum class EWaterRemoveFallback : int {
    ThemeNoWaterDef = 0, // Use each water theme's NoWaterThemeDef (fallback INVALID_THEME_STANDIN)
    InvalidStandin = 1   // Vanilla INVALID_THEME_STANDIN
};

struct RiverWaypoint {
    DirectX::XMFLOAT3 pos = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 cp1 = { 0.0f, 0.0f, 0.0f }; // incoming tangent handle (world pos)
    DirectX::XMFLOAT3 cp2 = { 0.0f, 0.0f, 0.0f }; // outgoing tangent handle (world pos)
    bool customHandles = false;
};

class WaterEditor {
public:
    EWaterTool tool = EWaterTool::Lake;
    EWaterSculptOp sculptOp = EWaterSculptOp::RaiseLower;
    EWaterRemoveFallback removeFallback = EWaterRemoveFallback::ThemeNoWaterDef;

    // Selected water theme groups
    std::string lakeWaterGroup;
    std::string seaWaterGroup;
    std::string riverWaterGroup;
    std::string sculptWaterGroup;

    // Lake / Sea parameters
    float lakeAbsHeight = 5.0f;
    float seaAbsHeight = 3.25f;
    bool seaHeightInitialized = false;
    bool showPreviewPlane = true;

    // River parameters (CEditRiver)
    std::vector<RiverWaypoint> riverWaypoints;
    float riverRelDepth = 1.5f;
    int riverMaxBankDist = 80; // FableWin insanity_check = 80
    int selectedRiverWp = -1;
    int draggingRiverPart = 0; // 0=none, 1=pos, 2=cp1, 3=cp2
    bool riverLikelyOverflow = false;
    int riverOverflowSamples = 0;

    // Sculpt Water parameters
    float brushSizeExp = 2.0f; // -2..6 => 0.25..64 m
    float sculptStrength = 1.5f; // m/sec for Raise/Lower, blend speed for Level/Smooth
    float sculptTargetHeight = 5.0f;
    bool sprayCan = true;
    bool sculptExpandDry = true;

    // Live hover & preview state
    bool hasHoverHit = false;
    DirectX::XMFLOAT3 hoverPos = { 0.0f, 0.0f, 0.0f };
    float hoveredGroundH = 0.0f;
    float hoveredWaterRelH = 0.0f;
    float hoveredWaterAbsH = 0.0f;
    bool hoveredIsWet = false;
    std::string hoveredWaterGroup;
    std::string lastStatusMsg;
    bool isSculpting = false;

    static constexpr float kMaxRelWaterHeight = 16.0f;

    float GetBrushRadius() const {
        return std::pow(2.0f, std::clamp(brushSizeExp, -2.0f, 6.0f));
    }

    void EnsureValidSelections(const TerrainAssets& assets) {
        if (!seaHeightInitialized) {
            seaAbsHeight = assets.defaultSeaHeight;
            seaHeightInitialized = true;
        }
        if (assets.waterThemeGroups.empty()) return;

        auto pickDefault = [&](std::string& target, int prefType1, int prefType2) {
            if (!target.empty() && assets.waterThemeGroups.count(target)) return;
            for (const auto& kv : assets.waterThemeGroups) {
                auto it = assets.waterGroupType.find(kv.first);
                int wt = (it != assets.waterGroupType.end()) ? it->second : 0;
                if (wt == prefType1 || wt == prefType2) {
                    target = kv.first;
                    return;
                }
            }
            target = assets.waterThemeGroups.begin()->first;
        };

        pickDefault(lakeWaterGroup, 1, 6);
        pickDefault(seaWaterGroup, 3, 4);
        pickDefault(riverWaterGroup, 2, 1);
        pickDefault(sculptWaterGroup, 1, 2);
    }

    const std::string& GetActiveWaterGroup() const {
        switch (tool) {
            case EWaterTool::Lake:        return lakeWaterGroup;
            case EWaterTool::Sea:         return seaWaterGroup;
            case EWaterTool::River:       return riverWaterGroup;
            case EWaterTool::SculptWater: return sculptWaterGroup;
            default:                      return lakeWaterGroup;
        }
    }

    void ClearHistory() {
        undoStack_.clear();
        redoStack_.clear();
        activeStroke_.clear();
        isSculpting = false;
        previewCells_.clear();
        previewDirty_ = true;
    }

    void ClearRiverPath() {
        riverWaypoints.clear();
        selectedRiverWp = -1;
        draggingRiverPart = 0;
        riverLikelyOverflow = false;
        riverOverflowSamples = 0;
    }

    bool CanUndo() const { return !undoStack_.empty(); }
    bool CanRedo() const { return !redoStack_.empty(); }

    void Undo(LandscapeRenderer& renderer) {
        if (undoStack_.empty()) return;
        StrokeRecord stroke = std::move(undoStack_.back());
        undoStack_.pop_back();
        ApplyStrokeDeltas(renderer, stroke, false);
        redoStack_.push_back(std::move(stroke));
        previewDirty_ = true;
    }

    void Redo(LandscapeRenderer& renderer) {
        if (redoStack_.empty()) return;
        StrokeRecord stroke = std::move(redoStack_.back());
        redoStack_.pop_back();
        ApplyStrokeDeltas(renderer, stroke, true);
        undoStack_.push_back(std::move(stroke));
        previewDirty_ = true;
    }

    // Whole-map Fill to Sea Level across all loaded live chunks
    int FillAllBelowSeaLevel(LandscapeRenderer& renderer, const TerrainAssets& assets) {
        if (seaWaterGroup.empty() || !assets.waterThemeGroups.count(seaWaterGroup)) return 0;
        BeginStroke();
        int changed = 0;
        auto& chunks = renderer.GetChunks();
        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev) continue;
            bool chunkMod = false;
            for (int y = 0; y < c.height; ++y) {
                for (int x = 0; x < c.width; ++x) {
                    float gh = GetQuantizedGroundH(*c.lev, x, y);
                    float rel = seaAbsHeight - gh;
                    if (rel > 0.001f) {
                        if (SetCellRelWaterHeight(renderer, assets, ci, x, y, (std::min)(rel, kMaxRelWaterHeight), seaWaterGroup)) {
                            chunkMod = true;
                            ++changed;
                        }
                    }
                }
            }
            if (chunkMod) renderer.RefreshChunkThemes(ci);
        }
        EndStroke(renderer);
        char buf[128];
        std::snprintf(buf, sizeof(buf), "Filled %d cells to sea height %.2f m", changed, seaAbsHeight);
        lastStatusMsg = buf;
        previewDirty_ = true;
        return changed;
    }

    // Whole-map Remove All Water across all loaded live chunks
    int RemoveAllWaterInLoadedMaps(LandscapeRenderer& renderer, const TerrainAssets& assets) {
        BeginStroke();
        int changed = 0;
        auto& chunks = renderer.GetChunks();
        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev) continue;
            bool chunkMod = false;
            for (int y = 0; y < c.height; ++y) {
                for (int x = 0; x < c.width; ++x) {
                    if (IsCellWet(*c.lev, x, y)) {
                        if (ClearCellWater(renderer, assets, ci, x, y)) {
                            chunkMod = true;
                            ++changed;
                        }
                    }
                }
            }
            if (chunkMod) renderer.RefreshChunkThemes(ci);
        }
        EndStroke(renderer);
        char buf[128];
        std::snprintf(buf, sizeof(buf), "Removed water from %d cells", changed);
        lastStatusMsg = buf;
        previewDirty_ = true;
        return changed;
    }

    // Generates river water along riverWaypoints (emulating FableWin EditGenerateRiverUndoable)
    int GenerateRiver(LandscapeRenderer& renderer, const TerrainAssets& assets) {
        if (riverWaypoints.size() < 2) {
            lastStatusMsg = "Add at least 2 waypoints to generate a river.";
            return 0;
        }
        if (riverWaterGroup.empty() || !assets.waterThemeGroups.count(riverWaterGroup)) {
            lastStatusMsg = "Select a valid River water theme group.";
            return 0;
        }

        std::vector<DirectX::XMFLOAT3> pts;
        SampleRiverSpline(pts, 0.75f);
        if (pts.size() < 2) return 0;

        BeginStroke();
        std::unordered_set<int> touchedChunks;
        int changed = 0;
        bool overflowed = false;

        for (size_t i = 1; i < pts.size(); ++i) {
            DirectX::XMFLOAT3 prev = pts[i - 1];
            DirectX::XMFLOAT3 cur = pts[i];
            float dx = cur.x - prev.x;
            float dz = cur.z - prev.z;
            float segLen = std::sqrt(dx * dx + dz * dz);
            if (segLen < 1e-4f) continue;

            float wfX = dx / segLen;
            float wfZ = dz / segLen;
            // Perpendicular vector across river
            float acX = -wfZ;
            float acZ = wfX;

            float targetWaterY = cur.y + riverRelDepth;

            // March right (+across) and left (-across) from cur to find banks
            auto findBank = [&](float dirSign, DirectX::XMFLOAT3& outBank) -> bool {
                float px = cur.x;
                float pz = cur.z;
                for (int step = 0; step < riverMaxBankDist; ++step) {
                    px += acX * dirSign;
                    pz += acZ * dirSign;
                    float gh = 0.0f;
                    int ci = -1, gx = 0, gy = 0;
                    if (!WorldToChunkCell(renderer, px, pz, ci, gx, gy, &gh)) {
                        outBank = { px, cur.y, pz };
                        return false;
                    }
                    if (gh >= targetWaterY) {
                        outBank = { px, gh, pz };
                        return true;
                    }
                }
                outBank = { px, cur.y, pz };
                return false;
            };

            DirectX::XMFLOAT3 rightBank = cur, leftBank = cur;
            bool hitR = findBank(1.0f, rightBank);
            bool hitL = findBank(-1.0f, leftBank);
            if (!hitR || !hitL) overflowed = true;

            float spanX = rightBank.x - leftBank.x;
            float spanZ = rightBank.z - leftBank.z;
            float spanLen = std::sqrt(spanX * spanX + spanZ * spanZ);
            int acrossSteps = (std::max)(1, static_cast<int>(std::ceil(spanLen * 1.25f)));

            // Scan across the cross-section and march backward along -wavefront (FableWin EditGenerateRiverUndoable)
            int maxBackSteps = (std::max)(2, static_cast<int>(std::ceil(segLen * 2.0f)) + 2);
            for (int a = 0; a <= acrossSteps; ++a) {
                float t = static_cast<float>(a) / static_cast<float>(acrossSteps);
                float sx = leftBank.x + spanX * t;
                float sz = leftBank.z + spanZ * t;

                for (int b = 0; b <= maxBackSteps; ++b) {
                    float px = sx - wfX * (static_cast<float>(b) * 0.65f);
                    float pz = sz - wfZ * (static_cast<float>(b) * 0.65f);
                    int ci = -1, gx = 0, gy = 0;
                    float gh = 0.0f;
                    if (!WorldToChunkCell(renderer, px, pz, ci, gx, gy, &gh)) break;
                    float rel = targetWaterY - gh;
                    if (rel <= 0.001f) {
                        if (b > 0) break;
                        continue;
                    }
                    if (SetCellRelWaterHeight(renderer, assets, ci, gx, gy, (std::min)(rel, kMaxRelWaterHeight), riverWaterGroup)) {
                        touchedChunks.insert(ci);
                        ++changed;
                    }
                }
            }
        }

        for (int ci : touchedChunks) renderer.RefreshChunkThemes(ci);
        EndStroke(renderer);

        char buf[160];
        std::snprintf(buf, sizeof(buf), "Generated river (%d cells)%s",
            changed, overflowed ? " [WARNING: bank overflow clamped]" : "");
        lastStatusMsg = buf;
        previewDirty_ = true;
        return changed;
    }

    void SnapRiverWaypointsToTerrain(const LandscapeRenderer& renderer) {
        for (auto& wp : riverWaypoints) {
            int ci = -1, gx = 0, gy = 0;
            float gh = wp.pos.y;
            if (WorldToChunkCell(renderer, wp.pos.x, wp.pos.z, ci, gx, gy, &gh)) {
                float dy = gh - wp.pos.y;
                wp.pos.y = gh;
                wp.cp1.y += dy;
                wp.cp2.y += dy;
            }
        }
        RecomputeAutoRiverHandles();
    }

    // Per-frame 3D viewport interaction & overlay drawing
    void UpdateAndDraw(
        LandscapeRenderer& renderer,
        const TerrainAssets& assets,
        ImDrawList* drawList,
        const ImVec2& canvasMin,
        const ImVec2& canvasSize,
        bool isHovered,
        float dt)
    {
        EnsureValidSelections(assets);

        hasHoverHit = false;
        hoveredIsWet = false;
        hoveredWaterRelH = 0.0f;
        hoveredWaterAbsH = 0.0f;
        hoveredWaterGroup.clear();

        ImGuiIO& io = ImGui::GetIO();
        bool mouseInCanvas = isHovered &&
            io.MousePos.x >= canvasMin.x && io.MousePos.x <= canvasMin.x + canvasSize.x &&
            io.MousePos.y >= canvasMin.y && io.MousePos.y <= canvasMin.y + canvasSize.y;

        bool cameraBusy = ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle);

        int hitChunk = -1, hitGX = 0, hitGY = 0;
        if (mouseInCanvas) {
            DirectX::XMFLOAT3 rayO, rayD;
            if (renderer.BuildPickRay(io.MousePos.x - canvasMin.x, io.MousePos.y - canvasMin.y, canvasSize.x, canvasSize.y, rayO, rayD)) {
                bool hitOk = false;
                // Rule #7: For Lake/Sea, intersect the target water plane first so cursor & basin preview are right where mouse points
                if ((tool == EWaterTool::Lake || tool == EWaterTool::Sea) && !io.KeyCtrl) {
                    float targetH = (tool == EWaterTool::Lake) ? lakeAbsHeight : seaAbsHeight;
                    if (std::fabs(rayD.y) > 1e-4f) {
                        float tPlane = (targetH - rayO.y) / rayD.y;
                        if (tPlane > 0.25f && tPlane < 2500.0f) {
                            float px = rayO.x + rayD.x * tPlane;
                            float pz = rayO.z + rayD.z * tPlane;
                            int pci = -1, pgx = 0, pgy = 0;
                            float pgh = 0.0f;
                            if (WorldToChunkCell(renderer, px, pz, pci, pgx, pgy, &pgh) && pgh < targetH - 0.001f) {
                                // Ensure no hill blocks the ray before reaching the water plane
                                float terrT = 1e9f;
                                if (!renderer.RayIntersectTerrain(rayO, rayD, terrT) || terrT >= tPlane - 0.25f) {
                                    hoverPos = { px, targetH, pz };
                                    hitChunk = pci; hitGX = pgx; hitGY = pgy;
                                    hitOk = true;
                                }
                            }
                        }
                    }
                }
                if (!hitOk) {
                    bool hitWaterSurf = (tool == EWaterTool::SculptWater || tool == EWaterTool::RemoveWater || io.KeyCtrl);
                    hitOk = RaycastSurface(renderer, rayO, rayD, hitWaterSurf, hoverPos, hitChunk, hitGX, hitGY);
                }
                if (hitOk) {
                    hasHoverHit = true;
                    const auto& c = renderer.GetChunks()[hitChunk];
                    if (c.lev) {
                        hoveredGroundH = GetQuantizedGroundH(*c.lev, hitGX, hitGY);
                        hoveredWaterRelH = GetCellRelWaterHeight(*c.lev, hitGX, hitGY, &hoveredWaterGroup);
                        hoveredIsWet = (hoveredWaterRelH > 0.001f);
                        hoveredWaterAbsH = hoveredGroundH + hoveredWaterRelH;
                    }
                }
            }
        }

        // Handle tool interactions
        if (tool == EWaterTool::Lake || tool == EWaterTool::Sea) {
            float targetH = (tool == EWaterTool::Lake) ? lakeAbsHeight : seaAbsHeight;
            const std::string& grp = (tool == EWaterTool::Lake) ? lakeWaterGroup : seaWaterGroup;

            // Update flood-fill preview when hovered cell or target height changes
            if (showPreviewPlane && hasHoverHit && !cameraBusy) {
                if (previewDirty_ || hitChunk != previewChunk_ || hitGX != previewGX_ || hitGY != previewGY_ ||
                    std::fabs(targetH - previewAbsH_) > 0.005f) {
                    BuildFloodPreview(renderer, hitChunk, hitGX, hitGY, targetH);
                }
                DrawFloodPreview3D(renderer, drawList, canvasMin, canvasSize, targetH);
            }
            else if (hasHoverHit) {
                DrawBrushRing3D(renderer, drawList, canvasMin, canvasSize, hoverPos, 1.5f, IM_COL32(80, 220, 255, 220));
            }

            if (mouseInCanvas && hasHoverHit && !cameraBusy && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                if (io.KeyCtrl) {
                    // Eyedropper: pick height (water surface if wet, else ground + 0.5m)
                    float picked = hoveredIsWet ? hoveredWaterAbsH : (hoveredGroundH + 0.5f);
                    if (tool == EWaterTool::Lake) lakeAbsHeight = picked;
                    else seaAbsHeight = picked;
                    previewDirty_ = true;
                }
                else {
                    int n = FloodFillWater(renderer, assets, hitChunk, hitGX, hitGY, targetH, grp);
                    char buf[128];
                    if (n > 0) {
                        std::snprintf(buf, sizeof(buf), "Filled %d cells at %.2f m (%s)", n, targetH, grp.c_str());
                    }
                    else {
                        std::snprintf(buf, sizeof(buf), "No cells filled (ground %.2f m >= water %.2f m)", hoveredGroundH, targetH);
                    }
                    lastStatusMsg = buf;
                    previewDirty_ = true;
                }
            }
        }
        else if (tool == EWaterTool::River) {
            UpdateAndDrawRiver3D(renderer, drawList, canvasMin, canvasSize, mouseInCanvas && !cameraBusy, hitChunk, hitGX, hitGY);
        }
        else if (tool == EWaterTool::RemoveWater) {
            if (hasHoverHit) {
                ImU32 col = hoveredIsWet ? IM_COL32(255, 95, 85, 235) : IM_COL32(160, 160, 160, 140);
                DrawBrushRing3D(renderer, drawList, canvasMin, canvasSize, hoverPos, 2.0f, col);
            }
            if (mouseInCanvas && hasHoverHit && !cameraBusy && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                int n = FloodRemoveWater(renderer, assets, hitChunk, hitGX, hitGY);
                char buf[128];
                if (n > 0) std::snprintf(buf, sizeof(buf), "Removed water body (%d cells)", n);
                else std::snprintf(buf, sizeof(buf), "Clicked cell has no water to remove.");
                lastStatusMsg = buf;
            }
        }
        else if (tool == EWaterTool::SculptWater) {
            float radius = GetBrushRadius();
            if (hasHoverHit) {
                ImU32 ringCol = (sculptOp == EWaterSculptOp::RaiseLower)
                    ? (io.KeyShift ? IM_COL32(255, 130, 90, 230) : IM_COL32(80, 220, 255, 230))
                    : (sculptOp == EWaterSculptOp::Level ? IM_COL32(230, 200, 90, 230) : IM_COL32(130, 255, 190, 230));
                DrawBrushRing3D(renderer, drawList, canvasMin, canvasSize, hoverPos, radius, ringCol);
            }

            if (mouseInCanvas && hasHoverHit && !cameraBusy) {
                if (io.KeyCtrl && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    sculptTargetHeight = hoveredIsWet ? hoveredWaterAbsH : (hoveredGroundH + 1.0f);
                    char buf[96];
                    std::snprintf(buf, sizeof(buf), "Picked sculpt target water height: %.2f m", sculptTargetHeight);
                    lastStatusMsg = buf;
                }
                else if (!io.KeyCtrl && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    BeginStroke();
                    isSculpting = true;
                    sculptRebuildTimer_ = 0.0f;
                    ApplySculptBrush(renderer, assets, hoverPos, radius, dt > 0.0f ? (std::max)(dt, 0.03f) : 0.03f, io.KeyShift);
                }
                else if (isSculpting && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    if (sprayCan || (std::hypot(hoverPos.x - lastSculptPos_.x, hoverPos.z - lastSculptPos_.z) > 0.5f)) {
                        ApplySculptBrush(renderer, assets, hoverPos, radius, (std::min)(dt, 0.08f), io.KeyShift);
                    }
                }
            }

            if (isSculpting) {
                sculptRebuildTimer_ += dt;
                if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    isSculpting = false;
                    EndStroke(renderer);
                }
                else if (sculptRebuildTimer_ >= 0.06f && sculptDirtyLive_) {
                    sculptRebuildTimer_ = 0.0f;
                    sculptDirtyLive_ = false;
                    renderer.RebuildWater();
                }
            }
        }
    }

    // Left Pane UI for Water Mode (EgoCore Gold/Dark theme)
    void DrawLeftPaneUI(LandscapeRenderer& renderer, const TerrainAssets& assets) {
        EnsureValidSelections(assets);

        const bool hasLive = !renderer.GetChunks().empty();
        if (!hasLive) {
            ImGui::TextColored(ImVec4(0.92f, 0.72f, 0.30f, 1.0f), "No live map loaded.");
            ImGui::TextWrapped("Double-click a map in World Mode (or load a region) to edit water.");
            return;
        }

        if (assets.waterThemeGroups.empty()) {
            ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.38f, 1.0f), "No water themes found in engine_theme.def.");
            return;
        }

        // Tool selector grid (5 tools: Lake, Sea, River, Remove, Sculpt)
        // Water tool radio buttons (title removed)
        auto toolBtn = [&](const char* label, EWaterTool t, float w) {
            bool active = (tool == t);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.68f, 0.53f, 0.22f, 0.95f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.78f, 0.62f, 0.28f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.08f, 0.08f, 0.10f, 1.0f));
            }
            if (ImGui::Button(label, ImVec2(w, 24.0f))) {
                tool = t;
                previewDirty_ = true;
            }
            if (active) ImGui::PopStyleColor(3);
        };

        float avail = ImGui::GetContentRegionAvail().x;
        float w3 = (avail - 8.0f) / 3.0f;
        float w2 = (avail - 4.0f) / 2.0f;
        toolBtn("Lake", EWaterTool::Lake, w3); ImGui::SameLine(0, 4);
        toolBtn("Sea", EWaterTool::Sea, w3); ImGui::SameLine(0, 4);
        toolBtn("River", EWaterTool::River, w3);
        toolBtn("Remove", EWaterTool::RemoveWater, w2); ImGui::SameLine(0, 4);
        toolBtn("Sculpt", EWaterTool::SculptWater, w2);

        ImGui::Separator();

        // Helper combo for water theme group selection
        auto drawWaterGroupCombo = [&](const char* label, std::string& selectedGroup) {
            ImGui::TextColored(ImVec4(0.82f, 0.78f, 0.68f, 1.0f), "%s", label);
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::BeginCombo("##WaterGrpCombo", selectedGroup.c_str())) {
                for (const auto& kv : assets.waterThemeGroups) {
                    auto itT = assets.waterGroupType.find(kv.first);
                    int wt = (itT != assets.waterGroupType.end()) ? itT->second : 0;
                    const char* typeTag = (wt == 1) ? "Lake" : (wt == 2) ? "River"
                        : (wt >= 3 && wt <= 5) ? "Sea" : (wt == 8) ? "Ice" : "Water";
                    float maxH = kv.second.empty() ? 0.0f : kv.second.back().first;
                    char itemLbl[192];
                    std::snprintf(itemLbl, sizeof(itemLbl), "%s  [%s, %zu tiers, <=%.0fm]",
                        kv.first.c_str(), typeTag, kv.second.size(), maxH);
                    bool sel = (kv.first == selectedGroup);
                    if (ImGui::Selectable(itemLbl, sel)) {
                        selectedGroup = kv.first;
                        previewDirty_ = true;
                    }
                    if (sel) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
        };

        // Tool-specific controls
        if (tool == EWaterTool::Lake) {
            drawWaterGroupCombo("Lake Water Theme Group", lakeWaterGroup);
            ImGui::Spacing();
            ImGui::Text("Water Height (Absolute m)");
            ImGui::SetNextItemWidth(avail - 64.0f);
            if (ImGui::DragFloat("##LakeH", &lakeAbsHeight, 0.1f, -100.0f, 500.0f, "%.2f m")) {
                previewDirty_ = true;
            }
            ImGui::SameLine(0, 4);
            if (ImGui::Button("-##LH", ImVec2(28, 0))) { lakeAbsHeight -= 0.5f; previewDirty_ = true; }
            ImGui::SameLine(0, 4);
            if (ImGui::Button("+##LH", ImVec2(28, 0))) { lakeAbsHeight += 0.5f; previewDirty_ = true; }

            ImGui::Checkbox("Show 3D Fill Preview Plane", &showPreviewPlane);
            if (showPreviewPlane && !previewCells_.empty()) {
                ImGui::TextColored(ImVec4(0.45f, 0.88f, 0.98f, 1.0f),
                    "Preview: %zu cells (max depth %.2f m)%s",
                    previewCells_.size(), previewMaxDepth_,
                    previewTruncated_ ? " [>cap]" : "");
            }
            ImGui::TextDisabled("LMB: Flood-fill basin | Ctrl+LMB: Pick height");
        }
        else if (tool == EWaterTool::Sea) {
            drawWaterGroupCombo("Sea Water Theme Group", seaWaterGroup);
            ImGui::Spacing();
            ImGui::Text("Sea Height (engine.def default: %.2f m)", assets.defaultSeaHeight);
            ImGui::SetNextItemWidth(avail - 64.0f);
            if (ImGui::DragFloat("##SeaH", &seaAbsHeight, 0.05f, -100.0f, 500.0f, "%.2f m")) {
                previewDirty_ = true;
            }
            ImGui::SameLine(0, 4);
            if (ImGui::Button("-##SH", ImVec2(28, 0))) { seaAbsHeight -= 0.25f; previewDirty_ = true; }
            ImGui::SameLine(0, 4);
            if (ImGui::Button("+##SH", ImVec2(28, 0))) { seaAbsHeight += 0.25f; previewDirty_ = true; }

            if (std::fabs(seaAbsHeight - assets.defaultSeaHeight) > 0.005f) {
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.32f, 0.22f, 0.06f, 0.85f));
                ImGui::BeginChild("##SeaWarn", ImVec2(0, 56.0f), true);
                ImGui::TextColored(ImVec4(1.0f, 0.80f, 0.28f, 1.0f), "Warning: Non-default Sea Height!");
                ImGui::TextWrapped("Retail sea expects %.2f m (engine.def). Changing this may cause horizon/sea seams.", assets.defaultSeaHeight);
                ImGui::EndChild();
                ImGui::PopStyleColor();
                if (ImGui::Button("Reset to Engine SeaHeight", ImVec2(-1, 22))) {
                    seaAbsHeight = assets.defaultSeaHeight;
                    previewDirty_ = true;
                }
            }

            ImGui::Checkbox("Show 3D Fill Preview Plane", &showPreviewPlane);
            if (ImGui::Button("Fill Entire Loaded Map(s) to Sea Level", ImVec2(-1, 26))) {
                FillAllBelowSeaLevel(renderer, assets);
            }
            ImGui::TextDisabled("LMB: Flood-fill sea basin | Ctrl+LMB: Pick height");
        }
        else if (tool == EWaterTool::River) {
            drawWaterGroupCombo("River Water Theme Group", riverWaterGroup);
            ImGui::Spacing();
            ImGui::Text("Relative River Depth");
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::SliderFloat("##RivDepth", &riverRelDepth, 0.25f, kMaxRelWaterHeight, "%.2f m");
            ImGui::Text("Max Bank Search Radius");
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::SliderInt("##RivBank", &riverMaxBankDist, 16, 128, "%d m");

            ImGui::Spacing();
            ImGui::Text("Waypoints: %zu", riverWaypoints.size());
            if (riverWaypoints.size() >= 2) {
                if (riverLikelyOverflow) {
                    ImGui::TextColored(ImVec4(1.0f, 0.48f, 0.32f, 1.0f),
                        "Overflow Warning! (%d cross-sections open)", riverOverflowSamples);
                }
                else {
                    ImGui::TextColored(ImVec4(0.45f, 0.90f, 0.55f, 1.0f), "Banks contained OK.");
                }
            }

            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.48f, 0.62f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.58f, 0.74f, 1.0f));
            if (ImGui::Button("Generate River", ImVec2(-1, 28))) {
                GenerateRiver(renderer, assets);
            }
            ImGui::PopStyleColor(2);

            if (ImGui::Button("Undo Point", ImVec2(w2, 22)) && !riverWaypoints.empty()) {
                riverWaypoints.pop_back();
                if (selectedRiverWp >= static_cast<int>(riverWaypoints.size())) selectedRiverWp = -1;
                RecomputeAutoRiverHandles();
            }
            ImGui::SameLine(0, 4);
            if (ImGui::Button("Clear Path", ImVec2(w2, 22))) {
                ClearRiverPath();
            }
            if (ImGui::Button("Snap Waypoints to Terrain", ImVec2(-1, 22)) && !riverWaypoints.empty()) {
                SnapRiverWaypointsToTerrain(renderer);
            }
            ImGui::TextDisabled("LMB terrain: Add waypoint\nDrag yellow/cyan dots: Move point/tangent\nDel: Delete selected waypoint");
        }
        else if (tool == EWaterTool::RemoveWater) {
            ImGui::Text("Dry Replacement Theme");
            int fb = static_cast<int>(removeFallback);
            ImGui::RadioButton("Theme's NoWaterThemeDef", &fb, 0);
            ImGui::RadioButton("INVALID_THEME_STANDIN (Vanilla)", &fb, 1);
            removeFallback = static_cast<EWaterRemoveFallback>(fb);

            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.18f, 0.16f, 0.92f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.68f, 0.24f, 0.20f, 1.0f));
            if (ImGui::Button("Remove All Water on Loaded Map(s)", ImVec2(-1, 26))) {
                RemoveAllWaterInLoadedMaps(renderer, assets);
            }
            ImGui::PopStyleColor(2);
            ImGui::TextDisabled("LMB any wet cell: Flood-remove connected water body");
        }
        else if (tool == EWaterTool::SculptWater) {
            drawWaterGroupCombo("Sculpt Water Theme Group", sculptWaterGroup);
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.88f, 0.74f, 0.38f, 1.0f), "Sculpt Operation");
            int op = static_cast<int>(sculptOp);
            ImGui::RadioButton("Raise / Lower (Shift = Lower)", &op, 0);
            ImGui::RadioButton("Level to Target Height", &op, 1);
            ImGui::RadioButton("Smooth Water Surface", &op, 2);
            sculptOp = static_cast<EWaterSculptOp>(op);

            ImGui::Spacing();
            ImGui::Text("Brush Radius: %.1f m", GetBrushRadius());
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::SliderFloat("##WBrushSz", &brushSizeExp, -2.0f, 6.0f, "");
            ImGui::Text("Strength");
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::SliderFloat("##WBrushStr", &sculptStrength, 0.2f, 8.0f, "%.2f");

            if (sculptOp == EWaterSculptOp::Level) {
                ImGui::Text("Target Surface Height (Ctrl+LMB picks)");
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::DragFloat("##WTargetH", &sculptTargetHeight, 0.1f, -100.0f, 500.0f, "%.2f m");
            }
            ImGui::Checkbox("Spray Can (Continuous)", &sprayCan);
            if (sculptOp != EWaterSculptOp::Smooth) {
                ImGui::Checkbox("Expand onto Dry Cells", &sculptExpandDry);
            }
            ImGui::TextDisabled("LMB drag: Mold water surface\nMax depth per cell: 16.0 m");
        }

        // Hover readout & status
        ImGui::Separator();
        if (hasHoverHit) {
            ImGui::Text("Ground: %.2f m", hoveredGroundH);
            if (hoveredIsWet) {
                ImGui::TextColored(ImVec4(0.45f, 0.88f, 0.98f, 1.0f),
                    "Water: %.2f m (depth %.2f m)", hoveredWaterAbsH, hoveredWaterRelH);
                if (!hoveredWaterGroup.empty()) {
                    ImGui::TextDisabled("Group: %s", hoveredWaterGroup.c_str());
                }
            }
            else {
                ImGui::TextDisabled("Water: Dry");
            }
        }
        if (!lastStatusMsg.empty()) {
            ImGui::TextWrapped("%s", lastStatusMsg.c_str());
        }
    }

private:
    struct CellDelta {
        int chunkIdx = 0;
        int gx = 0;
        int gy = 0;
        uint8_t oldThemes[3] = { 0, 0, 0 };
        uint8_t oldBlends[2] = { 0, 0 };
        uint8_t newThemes[3] = { 0, 0, 0 };
        uint8_t newBlends[2] = { 0, 0 };
    };
    struct StrokeRecord {
        std::vector<CellDelta> deltas;
    };

    std::vector<StrokeRecord> undoStack_;
    std::vector<StrokeRecord> redoStack_;
    std::unordered_map<uint64_t, CellDelta> activeStroke_;

    // Flood preview cache
    struct PreviewCell {
        int chunkIdx = 0;
        int gx = 0;
        int gy = 0;
        float wx = 0.0f;
        float wz = 0.0f;
        float depth = 0.0f;
    };
    struct PreviewQuad {
        float x0 = 0.0f, z0 = 0.0f, x1 = 0.0f, z1 = 0.0f;
        float depth = 0.0f;
    };
    std::vector<PreviewCell> previewCells_;
    std::vector<PreviewQuad> previewQuads_;
    int previewChunk_ = -1;
    int previewGX_ = -1;
    int previewGY_ = -1;
    float previewAbsH_ = -9999.0f;
    float previewMaxDepth_ = 0.0f;
    bool previewTruncated_ = false;
    bool previewDirty_ = true;

    DirectX::XMFLOAT3 lastSculptPos_ = { 0, 0, 0 };
    float sculptRebuildTimer_ = 0.0f;
    bool sculptDirtyLive_ = false;

    static uint64_t MakeCellKey(int ci, int gx, int gy) {
        return (static_cast<uint64_t>(ci & 0xFFFF) << 32) |
               (static_cast<uint64_t>(gx & 0xFFFF) << 16) |
               static_cast<uint64_t>(gy & 0xFFFF);
    }

    static float GetQuantizedGroundH(const egostb::LevData& lev, int gx, int gy) {
        int cx = std::clamp(gx, 0, lev.gridWidth - 1);
        int cy = std::clamp(gy, 0, lev.gridHeight - 1);
        float raw = lev.getCell(cx, cy).height;
        return static_cast<float>(static_cast<int>(raw * 128.0f)) * 0.0078125f;
    }

    static float GetCellRelWaterHeight(const egostb::LevData& lev, int gx, int gy, std::string* outGroup = nullptr) {
        if (gx < 0 || gy < 0 || gx >= lev.gridWidth || gy >= lev.gridHeight) return 0.0f;
        const auto& cell = lev.getCell(gx, gy);
        auto& tm = egostb::ThemeManager::instance();
        float w[3] = {
            cell.blends[0] / 255.0f,
            cell.blends[1] / 255.0f,
            (std::max)(0.0f, 1.0f - (cell.blends[0] + cell.blends[1]) / 255.0f)
        };
        float relH = 0.0f;
        for (int k = 0; k < 3; ++k) {
            uint8_t slot = cell.themes[k];
            if (slot > 0 && slot < lev.themePalette.size() && w[k] > 0.0001f) {
                const auto& name = lev.themePalette[slot].name;
                if (const auto* def = tm.getTheme(name)) {
                    if (def->waterType > 0 && def->waterHeight > 0.0f) {
                        relH += def->waterHeight * w[k];
                        if (outGroup && outGroup->empty()) {
                            *outGroup = name;
                        }
                    }
                }
            }
        }
        return relH;
    }

    static bool IsCellWet(const egostb::LevData& lev, int gx, int gy) {
        return GetCellRelWaterHeight(lev, gx, gy) > 0.001f;
    }

    static std::string GetCellWaterGroup(const egostb::LevData& lev, const TerrainAssets& assets, int gx, int gy) {
        if (gx < 0 || gy < 0 || gx >= lev.gridWidth || gy >= lev.gridHeight) return "";
        const auto& cell = lev.getCell(gx, gy);
        auto& tm = egostb::ThemeManager::instance();
        for (int k = 0; k < 3; ++k) {
            uint8_t slot = cell.themes[k];
            if (slot > 0 && slot < lev.themePalette.size()) {
                const auto& name = lev.themePalette[slot].name;
                if (const auto* def = tm.getTheme(name)) {
                    if (def->waterType > 0 && def->waterHeight > 0.0f) {
                        auto it = assets.engineThemeToGroup.find(name);
                        if (it != assets.engineThemeToGroup.end()) return it->second;
                    }
                }
            }
        }
        return "";
    }

    static bool WorldToChunkCell(const LandscapeRenderer& renderer, float wx, float wz,
                                 int& outCI, int& outGX, int& outGY, float* outGroundH = nullptr) {
        const auto& chunks = renderer.GetChunks();
        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            const auto& c = chunks[ci];
            if (!c.lev || c.stepX <= 0.0f || c.stepZ <= 0.0f) continue;
            float fx = (wx - c.baseX) / c.stepX;
            float fz = (wz - c.baseZ) / c.stepZ;
            int gx = static_cast<int>(std::lround(fx));
            int gy = static_cast<int>(std::lround(fz));
            if (gx >= 0 && gx < c.width && gy >= 0 && gy < c.height) {
                outCI = ci;
                outGX = gx;
                outGY = gy;
                if (outGroundH) *outGroundH = GetQuantizedGroundH(*c.lev, gx, gy);
                return true;
            }
        }
        return false;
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
        uint64_t key = MakeCellKey(ci, gx, gy);
        auto it = activeStroke_.find(key);
        if (it == activeStroke_.end()) {
            CellDelta d;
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
        if (!activeStroke_.empty()) {
            StrokeRecord rec;
            rec.deltas.reserve(activeStroke_.size());
            for (auto& kv : activeStroke_) rec.deltas.push_back(kv.second);
            undoStack_.push_back(std::move(rec));
            if (undoStack_.size() > 64) undoStack_.erase(undoStack_.begin());
            redoStack_.clear();
            activeStroke_.clear();
            renderer.RebuildWater();
            renderer.RebuildFlora();
        }
    }

    void ApplyStrokeDeltas(LandscapeRenderer& renderer, const StrokeRecord& stroke, bool redo) {
        auto& chunks = renderer.GetChunks();
        std::unordered_set<int> touched;
        for (const auto& d : stroke.deltas) {
            if (d.chunkIdx < 0 || d.chunkIdx >= static_cast<int>(chunks.size())) continue;
            auto& c = chunks[d.chunkIdx];
            if (!c.lev || d.gx < 0 || d.gy < 0 || d.gx >= c.width || d.gy >= c.height) continue;
            auto& cell = c.lev->getCell(d.gx, d.gy);
            const uint8_t* th = redo ? d.newThemes : d.oldThemes;
            const uint8_t* bl = redo ? d.newBlends : d.oldBlends;
            std::memcpy(cell.themes, th, 3);
            std::memcpy(cell.blends, bl, 2);
            touched.insert(d.chunkIdx);
        }
        for (int ci : touched) renderer.RefreshChunkThemes(ci);
        if (!touched.empty()) {
            renderer.RebuildWater();
            renderer.RebuildFlora();
        }
    }

    // Exact FableWin EditSetRelWaterHeightAtBlockUndoable encoding
    bool SetCellRelWaterHeight(
        LandscapeRenderer& renderer,
        const TerrainAssets& assets,
        int ci, int gx, int gy,
        float relWaterHeight,
        const std::string& waterGroup)
    {
        auto itGrp = assets.waterThemeGroups.find(waterGroup);
        if (itGrp == assets.waterThemeGroups.end() || itGrp->second.empty()) return false;
        auto& chunks = renderer.GetChunks();
        if (ci < 0 || ci >= static_cast<int>(chunks.size())) return false;
        auto& c = chunks[ci];
        if (!c.lev || gx < 0 || gy < 0 || gx >= c.width || gy >= c.height) return false;

        relWaterHeight = std::clamp(relWaterHeight, 0.01f, kMaxRelWaterHeight);

        // Pick smallest tier with WaterHeight >= relWaterHeight (lower_bound)
        const auto& tiers = itGrp->second;
        const std::pair<float, std::string>* chosen = &tiers.back();
        for (const auto& tier : tiers) {
            if (tier.first >= relWaterHeight) {
                chosen = &tier;
                break;
            }
        }

        float tierH = (std::max)(chosen->first, 0.01f);
        uint8_t waterSlot = renderer.EnsureThemeInChunkPalette(ci, chosen->second);
        if (waterSlot == 0) return false;

        // NoWaterThemeDef for themes[1]
        std::string noWaterName;
        auto itNW = assets.themeNoWaterDef.find(chosen->second);
        if (itNW != assets.themeNoWaterDef.end()) noWaterName = itNW->second;
        uint8_t noWaterSlot = 0;
        if (!noWaterName.empty()) {
            noWaterSlot = renderer.EnsureThemeInChunkPalette(ci, noWaterName);
        }
        else {
            // Preserve existing dry theme if present
            const auto& curCell = c.lev->getCell(gx, gy);
            for (int k = 0; k < 3; ++k) {
                uint8_t s = curCell.themes[k];
                if (s > 0 && s < c.lev->themePalette.size()) {
                    const auto* d = egostb::ThemeManager::instance().getTheme(c.lev->themePalette[s].name);
                    if (!d || d->waterType == 0) { noWaterSlot = s; break; }
                }
            }
        }

        int b0 = std::clamp(static_cast<int>(std::lround(relWaterHeight * 255.0f / tierH)), 1, 255);
        int b1 = 255 - b0;

        auto& cell = c.lev->getCell(gx, gy);
        uint8_t oldTh[3] = { cell.themes[0], cell.themes[1], cell.themes[2] };
        uint8_t oldBl[2] = { cell.blends[0], cell.blends[1] };

        cell.themes[0] = waterSlot;
        cell.themes[1] = noWaterSlot;
        cell.themes[2] = 0;
        cell.blends[0] = static_cast<uint8_t>(b0);
        cell.blends[1] = static_cast<uint8_t>(b1);

        if (oldTh[0] == cell.themes[0] && oldTh[1] == cell.themes[1] && oldTh[2] == cell.themes[2] &&
            oldBl[0] == cell.blends[0] && oldBl[1] == cell.blends[1]) {
            return false;
        }
        RecordCellChange(ci, gx, gy, oldTh, oldBl, cell.themes, cell.blends);
        return true;
    }

    // Clears water from a cell, replacing with NoWaterThemeDef or INVALID_THEME_STANDIN
    bool ClearCellWater(LandscapeRenderer& renderer, const TerrainAssets& assets, int ci, int gx, int gy) {
        auto& chunks = renderer.GetChunks();
        if (ci < 0 || ci >= static_cast<int>(chunks.size())) return false;
        auto& c = chunks[ci];
        if (!c.lev || gx < 0 || gy < 0 || gx >= c.width || gy >= c.height) return false;

        auto& cell = c.lev->getCell(gx, gy);
        std::string resetTheme = "INVALID_THEME_STANDIN";
        if (removeFallback == EWaterRemoveFallback::ThemeNoWaterDef) {
            auto& tm = egostb::ThemeManager::instance();
            for (int k = 0; k < 3; ++k) {
                uint8_t s = cell.themes[k];
                if (s > 0 && s < c.lev->themePalette.size()) {
                    const auto& nm = c.lev->themePalette[s].name;
                    if (const auto* def = tm.getTheme(nm)) {
                        if (def->waterType > 0) {
                            auto itNW = assets.themeNoWaterDef.find(nm);
                            if (itNW != assets.themeNoWaterDef.end() && !itNW->second.empty()) {
                                resetTheme = itNW->second;
                                break;
                            }
                        }
                    }
                }
            }
        }

        uint8_t dstSlot = renderer.EnsureThemeInChunkPalette(ci, resetTheme);
        if (dstSlot == 0) dstSlot = renderer.EnsureThemeInChunkPalette(ci, "INVALID_THEME_STANDIN");

        uint8_t oldTh[3] = { cell.themes[0], cell.themes[1], cell.themes[2] };
        uint8_t oldBl[2] = { cell.blends[0], cell.blends[1] };

        cell.themes[0] = dstSlot;
        cell.themes[1] = 0;
        cell.themes[2] = 0;
        cell.blends[0] = 255;
        cell.blends[1] = 0;

        if (oldTh[0] == cell.themes[0] && oldTh[1] == cell.themes[1] && oldTh[2] == cell.themes[2] &&
            oldBl[0] == cell.blends[0] && oldBl[1] == cell.blends[1]) {
            return false;
        }
        RecordCellChange(ci, gx, gy, oldTh, oldBl, cell.themes, cell.blends);
        return true;
    }

    // 8-connected Flood Fill Water (FableWin EditFloodFillWaterUndoable) across loaded chunks
    int FloodFillWater(LandscapeRenderer& renderer, const TerrainAssets& assets,
                       int startCI, int startGX, int startGY,
                       float absWaterHeight, const std::string& waterGroup) {
        auto& chunks = renderer.GetChunks();
        if (startCI < 0 || startCI >= static_cast<int>(chunks.size()) || !chunks[startCI].lev) return 0;

        float startGH = GetQuantizedGroundH(*chunks[startCI].lev, startGX, startGY);
        if (absWaterHeight - startGH <= 0.001f) return 0;

        BeginStroke();
        std::unordered_set<uint64_t> visited;
        std::unordered_set<int> touchedChunks;
        std::queue<std::tuple<int, int, int>> q;

        q.push({ startCI, startGX, startGY });
        visited.insert(MakeCellKey(startCI, startGX, startGY));

        int changed = 0;
        constexpr int kMaxCells = 131072;

        static const int kDX[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
        static const int kDY[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };

        while (!q.empty() && visited.size() < kMaxCells) {
            auto [ci, gx, gy] = q.front();
            q.pop();
            auto& c = chunks[ci];
            if (!c.lev) continue;

            float gh = GetQuantizedGroundH(*c.lev, gx, gy);
            float rel = absWaterHeight - gh;
            if (rel <= 0.001f) continue;

            if (SetCellRelWaterHeight(renderer, assets, ci, gx, gy, (std::min)(rel, kMaxRelWaterHeight), waterGroup)) {
                touchedChunks.insert(ci);
                ++changed;
            }

            for (int d = 0; d < 8; ++d) {
                int nx = gx + kDX[d];
                int ny = gy + kDY[d];
                int nci = ci;
                if (nx < 0 || ny < 0 || nx >= c.width || ny >= c.height) {
                    // Cross into neighbor loaded chunk if adjacent
                    float wx = c.baseX + nx * c.stepX;
                    float wz = c.baseZ + ny * c.stepZ;
                    if (!WorldToChunkCell(renderer, wx, wz, nci, nx, ny)) continue;
                }
                uint64_t k = MakeCellKey(nci, nx, ny);
                if (visited.count(k)) continue;
                visited.insert(k);

                const auto& nc = chunks[nci];
                if (!nc.lev) continue;
                float ngh = GetQuantizedGroundH(*nc.lev, nx, ny);
                if (absWaterHeight - ngh <= 0.001f) continue;

                // Vanilla check: skip if already exact same water group and height
                float curRel = GetCellRelWaterHeight(*nc.lev, nx, ny);
                std::string curGrp = GetCellWaterGroup(*nc.lev, assets, nx, ny);
                if (curGrp == waterGroup && std::fabs((ngh + curRel) - absWaterHeight) < 0.04f) continue;

                q.push({ nci, nx, ny });
            }
        }

        for (int ci : touchedChunks) renderer.RefreshChunkThemes(ci);
        EndStroke(renderer);
        return changed;
    }

    // 8-connected Flood Remove Water (FableWin EditFloodRemoveWaterUndoable)
    int FloodRemoveWater(LandscapeRenderer& renderer, const TerrainAssets& assets,
                         int startCI, int startGX, int startGY) {
        auto& chunks = renderer.GetChunks();
        if (startCI < 0 || startCI >= static_cast<int>(chunks.size()) || !chunks[startCI].lev) return 0;
        if (!IsCellWet(*chunks[startCI].lev, startGX, startGY)) return 0;

        BeginStroke();
        std::unordered_set<uint64_t> visited;
        std::unordered_set<int> touchedChunks;
        std::queue<std::tuple<int, int, int>> q;

        q.push({ startCI, startGX, startGY });
        visited.insert(MakeCellKey(startCI, startGX, startGY));
        int changed = 0;

        static const int kDX[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
        static const int kDY[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };

        while (!q.empty()) {
            auto [ci, gx, gy] = q.front();
            q.pop();
            auto& c = chunks[ci];
            if (!c.lev) continue;

            if (ClearCellWater(renderer, assets, ci, gx, gy)) {
                touchedChunks.insert(ci);
                ++changed;
            }

            for (int d = 0; d < 8; ++d) {
                int nx = gx + kDX[d];
                int ny = gy + kDY[d];
                int nci = ci;
                if (nx < 0 || ny < 0 || nx >= c.width || ny >= c.height) {
                    float wx = c.baseX + nx * c.stepX;
                    float wz = c.baseZ + ny * c.stepZ;
                    if (!WorldToChunkCell(renderer, wx, wz, nci, nx, ny)) continue;
                }
                uint64_t k = MakeCellKey(nci, nx, ny);
                if (visited.count(k)) continue;
                visited.insert(k);
                if (chunks[nci].lev && IsCellWet(*chunks[nci].lev, nx, ny)) {
                    q.push({ nci, nx, ny });
                }
            }
        }

        for (int ci : touchedChunks) renderer.RefreshChunkThemes(ci);
        EndStroke(renderer);
        return changed;
    }

    // Water Sculpting Brush (Raise/Lower, Level, Smooth)
    void ApplySculptBrush(LandscapeRenderer& renderer, const TerrainAssets& assets,
                          const DirectX::XMFLOAT3& center, float radius, float dt, bool invertShift) {
        lastSculptPos_ = center;
        auto& chunks = renderer.GetChunks();
        std::unordered_set<int> touchedChunks;

        struct PendingWrite {
            int ci, gx, gy;
            float newRelH;
            bool clearWater;
            std::string grp;
        };
        std::vector<PendingWrite> writes;

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev || c.stepX <= 0.0f || c.stepZ <= 0.0f) continue;

            int minGX = std::clamp(static_cast<int>(std::floor((center.x - radius - c.baseX) / c.stepX)), 0, c.width - 1);
            int maxGX = std::clamp(static_cast<int>(std::ceil((center.x + radius - c.baseX) / c.stepX)), 0, c.width - 1);
            int minGY = std::clamp(static_cast<int>(std::floor((center.z - radius - c.baseZ) / c.stepZ)), 0, c.height - 1);
            int maxGY = std::clamp(static_cast<int>(std::ceil((center.z + radius - c.baseZ) / c.stepZ)), 0, c.height - 1);

            for (int gy = minGY; gy <= maxGY; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = minGX; gx <= maxGX; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    float dist = std::hypot(wx - center.x, wz - center.z);
                    if (dist > radius) continue;

                    float falloff = std::cos((dist / (std::max)(radius, 0.01f)) * 1.5707963f);
                    falloff = (std::max)(0.0f, falloff);

                    float gh = GetQuantizedGroundH(*c.lev, gx, gy);
                    float curRel = GetCellRelWaterHeight(*c.lev, gx, gy);
                    bool wet = (curRel > 0.001f);
                    std::string cellGrp = wet ? GetCellWaterGroup(*c.lev, assets, gx, gy) : sculptWaterGroup;
                    if (cellGrp.empty() || !assets.waterThemeGroups.count(cellGrp)) cellGrp = sculptWaterGroup;

                    if (sculptOp == EWaterSculptOp::RaiseLower) {
                        if (!wet && (invertShift || !sculptExpandDry)) continue;
                        float delta = (invertShift ? -1.0f : 1.0f) * sculptStrength * dt * falloff;
                        float newRel = curRel + delta;
                        if (newRel <= 0.01f) {
                            if (wet) writes.push_back({ ci, gx, gy, 0.0f, true, cellGrp });
                        }
                        else {
                            writes.push_back({ ci, gx, gy, (std::min)(newRel, kMaxRelWaterHeight), false, cellGrp });
                        }
                    }
                    else if (sculptOp == EWaterSculptOp::Level) {
                        if (!wet && !sculptExpandDry) continue;
                        float curAbs = wet ? (gh + curRel) : gh;
                        float t = std::clamp(sculptStrength * dt * 2.5f * falloff, 0.0f, 1.0f);
                        float newAbs = curAbs + (sculptTargetHeight - curAbs) * t;
                        float newRel = newAbs - gh;
                        if (newRel <= 0.01f) {
                            if (wet) writes.push_back({ ci, gx, gy, 0.0f, true, cellGrp });
                        }
                        else {
                            writes.push_back({ ci, gx, gy, (std::min)(newRel, kMaxRelWaterHeight), false, cellGrp });
                        }
                    }
                    else if (sculptOp == EWaterSculptOp::Smooth) {
                        if (!wet) continue;
                        float sumAbs = 0.0f;
                        int count = 0;
                        for (int oy = -1; oy <= 1; ++oy) {
                            for (int ox = -1; ox <= 1; ++ox) {
                                int nx = gx + ox, ny = gy + oy;
                                if (nx < 0 || ny < 0 || nx >= c.width || ny >= c.height) continue;
                                float nRel = GetCellRelWaterHeight(*c.lev, nx, ny);
                                if (nRel > 0.001f) {
                                    sumAbs += GetQuantizedGroundH(*c.lev, nx, ny) + nRel;
                                    ++count;
                                }
                            }
                        }
                        if (count > 0) {
                            float avgAbs = sumAbs / static_cast<float>(count);
                            float curAbs = gh + curRel;
                            float t = std::clamp(sculptStrength * dt * 2.0f * falloff, 0.0f, 1.0f);
                            float newRel = (curAbs + (avgAbs - curAbs) * t) - gh;
                            if (newRel > 0.01f) {
                                writes.push_back({ ci, gx, gy, (std::min)(newRel, kMaxRelWaterHeight), false, cellGrp });
                            }
                        }
                    }
                }
            }
        }

        for (const auto& w : writes) {
            bool ok = w.clearWater
                ? ClearCellWater(renderer, assets, w.ci, w.gx, w.gy)
                : SetCellRelWaterHeight(renderer, assets, w.ci, w.gx, w.gy, w.newRelH, w.grp);
            if (ok) {
                touchedChunks.insert(w.ci);
                sculptDirtyLive_ = true;
            }
        }
        for (int ci : touchedChunks) renderer.RefreshChunkThemes(ci);
    }

    // Flood-fill preview BFS + aligned grid downsampling so huge basins stay clean and stable (#10)
    void BuildFloodPreview(const LandscapeRenderer& renderer, int startCI, int startGX, int startGY, float absWaterH) {
        previewCells_.clear();
        previewQuads_.clear();
        previewChunk_ = startCI;
        previewGX_ = startGX;
        previewGY_ = startGY;
        previewAbsH_ = absWaterH;
        previewMaxDepth_ = 0.0f;
        previewTruncated_ = false;
        previewDirty_ = false;

        const auto& chunks = renderer.GetChunks();
        if (startCI < 0 || startCI >= static_cast<int>(chunks.size()) || !chunks[startCI].lev) return;

        float startGH = GetQuantizedGroundH(*chunks[startCI].lev, startGX, startGY);
        if (absWaterH - startGH <= 0.001f) return;

        std::unordered_set<uint64_t> visited;
        std::queue<std::tuple<int, int, int>> q;
        q.push({ startCI, startGX, startGY });
        visited.insert(MakeCellKey(startCI, startGX, startGY));

        constexpr size_t kPreviewCap = 32768;
        static const int kDX[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
        static const int kDY[8] = { -1, -1, -1, 0, 0, 1, 1, 1 };

        while (!q.empty()) {
            if (previewCells_.size() >= kPreviewCap) {
                previewTruncated_ = true;
                break;
            }
            auto [ci, gx, gy] = q.front();
            q.pop();
            const auto& c = chunks[ci];
            if (!c.lev) continue;

            float gh = GetQuantizedGroundH(*c.lev, gx, gy);
            float depth = absWaterH - gh;
            if (depth <= 0.001f) continue;

            previewMaxDepth_ = (std::max)(previewMaxDepth_, (std::min)(depth, kMaxRelWaterHeight));
            previewCells_.push_back({ ci, gx, gy, c.baseX + gx * c.stepX, c.baseZ + gy * c.stepZ, depth });

            for (int d = 0; d < 8; ++d) {
                int nx = gx + kDX[d];
                int ny = gy + kDY[d];
                int nci = ci;
                if (nx < 0 || ny < 0 || nx >= c.width || ny >= c.height) {
                    float wx = c.baseX + nx * c.stepX;
                    float wz = c.baseZ + ny * c.stepZ;
                    if (!WorldToChunkCell(renderer, wx, wz, nci, nx, ny)) continue;
                }
                uint64_t k = MakeCellKey(nci, nx, ny);
                if (visited.count(k)) continue;
                visited.insert(k);
                if (chunks[nci].lev && absWaterH - GetQuantizedGroundH(*chunks[nci].lev, nx, ny) > 0.001f) {
                    q.push({ nci, nx, ny });
                }
            }
        }

        // Bin cells into clean non-overlapping world-aligned tiles so big basins never go crazy
        int tileStep = (previewCells_.size() > 16000) ? 8 : (previewCells_.size() > 4000 ? 4 : (previewCells_.size() > 1200 ? 2 : 1));
        std::unordered_map<uint64_t, std::pair<float, int>> buckets;
        buckets.reserve(previewCells_.size() / (tileStep * tileStep) + 16);
        for (const auto& pc : previewCells_) {
            int bx = static_cast<int>(std::floor(pc.wx / static_cast<float>(tileStep)));
            int bz = static_cast<int>(std::floor(pc.wz / static_cast<float>(tileStep)));
            uint64_t bk = (static_cast<uint64_t>(static_cast<uint32_t>(bx)) << 32) | static_cast<uint32_t>(bz);
            auto& b = buckets[bk];
            b.first += pc.depth;
            b.second += 1;
        }
        previewQuads_.reserve(buckets.size());
        for (const auto& kv : buckets) {
            int bx = static_cast<int>(static_cast<int32_t>(kv.first >> 32));
            int bz = static_cast<int>(static_cast<int32_t>(kv.first & 0xFFFFFFFFu));
            float x0 = static_cast<float>(bx * tileStep);
            float z0 = static_cast<float>(bz * tileStep);
            float avgD = kv.second.first / static_cast<float>((std::max)(1, kv.second.second));
            previewQuads_.push_back({ x0, z0, x0 + static_cast<float>(tileStep), z0 + static_cast<float>(tileStep), avgD });
        }
    }

    void DrawFloodPreview3D(const LandscapeRenderer& renderer, ImDrawList* dl,
                            const ImVec2& canvasMin, const ImVec2& canvasSize, float absWaterH) const {
        if (!dl) return;
        DirectX::XMFLOAT3 curAtWater = { hoverPos.x, absWaterH, hoverPos.z };
        DrawBrushRing3D(renderer, dl, canvasMin, canvasSize, curAtWater, 2.0f,
            previewQuads_.empty() ? IM_COL32(255, 110, 80, 200) : IM_COL32(90, 235, 255, 235), false);

        if (previewQuads_.empty()) return;

        // Strict screen-space bounds guard prevents near-plane projection blowups on huge basins (#10)
        float minSX = canvasMin.x - canvasSize.x * 0.75f;
        float maxSX = canvasMin.x + canvasSize.x * 1.75f;
        float minSY = canvasMin.y - canvasSize.y * 0.75f;
        float maxSY = canvasMin.y + canvasSize.y * 1.75f;
        auto inBounds = [&](const ImVec2& p) {
            return std::isfinite(p.x) && std::isfinite(p.y) &&
                   p.x >= minSX && p.x <= maxSX && p.y >= minSY && p.y <= maxSY;
        };

        for (const auto& q : previewQuads_) {
            ImVec2 p0, p1, p2, p3;
            bool ok =
                renderer.ProjectWorldToScreen({ q.x0, absWaterH, q.z0 }, canvasMin.x, canvasMin.y, canvasSize.x, canvasSize.y, p0.x, p0.y) &&
                renderer.ProjectWorldToScreen({ q.x1, absWaterH, q.z0 }, canvasMin.x, canvasMin.y, canvasSize.x, canvasSize.y, p1.x, p1.y) &&
                renderer.ProjectWorldToScreen({ q.x1, absWaterH, q.z1 }, canvasMin.x, canvasMin.y, canvasSize.x, canvasSize.y, p2.x, p2.y) &&
                renderer.ProjectWorldToScreen({ q.x0, absWaterH, q.z1 }, canvasMin.x, canvasMin.y, canvasSize.x, canvasSize.y, p3.x, p3.y);
            if (!ok || !inBounds(p0) || !inBounds(p1) || !inBounds(p2) || !inBounds(p3)) continue;
            float depthAlpha = std::clamp(0.18f + (q.depth / 8.0f) * 0.26f, 0.18f, 0.44f);
            ImU32 fillCol = IM_COL32(55, 205, 245, static_cast<int>(depthAlpha * 255.0f));
            dl->AddQuadFilled(p0, p1, p2, p3, fillCol);
        }
    }

    void RecomputeAutoRiverHandles() {
        size_t n = riverWaypoints.size();
        for (size_t i = 0; i < n; ++i) {
            auto& wp = riverWaypoints[i];
            if (wp.customHandles) continue;
            DirectX::XMFLOAT3 prev = (i > 0) ? riverWaypoints[i - 1].pos : wp.pos;
            DirectX::XMFLOAT3 next = (i + 1 < n) ? riverWaypoints[i + 1].pos : wp.pos;
            float tx = (next.x - prev.x) * 0.25f;
            float ty = (next.y - prev.y) * 0.25f;
            float tz = (next.z - prev.z) * 0.25f;
            wp.cp1 = { wp.pos.x - tx, wp.pos.y - ty, wp.pos.z - tz };
            wp.cp2 = { wp.pos.x + tx, wp.pos.y + ty, wp.pos.z + tz };
        }
    }

    void SampleRiverSpline(std::vector<DirectX::XMFLOAT3>& outPts, float spacing) const {
        outPts.clear();
        if (riverWaypoints.size() < 2) return;
        for (size_t i = 0; i + 1 < riverWaypoints.size(); ++i) {
            const auto& a = riverWaypoints[i];
            const auto& b = riverWaypoints[i + 1];
            float approxLen = std::hypot(b.pos.x - a.pos.x, b.pos.z - a.pos.z);
            int steps = (std::max)(4, static_cast<int>(std::ceil(approxLen / (std::max)(spacing, 0.25f))));
            for (int s = 0; s <= steps; ++s) {
                if (i > 0 && s == 0) continue;
                float t = static_cast<float>(s) / static_cast<float>(steps);
                float u = 1.0f - t;
                float b0 = u * u * u;
                float b1 = 3.0f * u * u * t;
                float b2 = 3.0f * u * t * t;
                float b3 = t * t * t;
                outPts.push_back({
                    b0 * a.pos.x + b1 * a.cp2.x + b2 * b.cp1.x + b3 * b.pos.x,
                    b0 * a.pos.y + b1 * a.cp2.y + b2 * b.cp1.y + b3 * b.pos.y,
                    b0 * a.pos.z + b1 * a.cp2.z + b2 * b.cp1.z + b3 * b.pos.z
                });
            }
        }
    }

    void UpdateAndDrawRiver3D(LandscapeRenderer& renderer, ImDrawList* dl,
                              const ImVec2& canvasMin, const ImVec2& canvasSize,
                              bool canInteract, int hitChunk, int hitGX, int hitGY) {
        ImGuiIO& io = ImGui::GetIO();

        // Delete selected waypoint with Delete key
        if (selectedRiverWp >= 0 && selectedRiverWp < static_cast<int>(riverWaypoints.size()) &&
            ImGui::IsKeyPressed(ImGuiKey_Delete) && !io.WantTextInput) {
            riverWaypoints.erase(riverWaypoints.begin() + selectedRiverWp);
            selectedRiverWp = -1;
            draggingRiverPart = 0;
            RecomputeAutoRiverHandles();
        }

        // Interaction: drag existing waypoint / tangent handle, or click terrain to add new waypoint
        if (canInteract) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                int hitWp = -1, hitPart = 0;
                float bestDist = 14.0f;
                for (int i = 0; i < static_cast<int>(riverWaypoints.size()); ++i) {
                    const auto& wp = riverWaypoints[i];
                    auto checkPt = [&](const DirectX::XMFLOAT3& p, int part) {
                        float sx = 0, sy = 0;
                        if (renderer.ProjectWorldToScreen(p, canvasMin.x, canvasMin.y, canvasSize.x, canvasSize.y, sx, sy)) {
                            float d = std::hypot(sx - io.MousePos.x, sy - io.MousePos.y);
                            if (d < bestDist) {
                                bestDist = d;
                                hitWp = i;
                                hitPart = part;
                            }
                        }
                    };
                    checkPt(wp.pos, 1);
                    if (i == selectedRiverWp) {
                        checkPt(wp.cp1, 2);
                        checkPt(wp.cp2, 3);
                    }
                }
                if (hitWp >= 0) {
                    selectedRiverWp = hitWp;
                    draggingRiverPart = hitPart;
                }
                else if (hasHoverHit) {
                    RiverWaypoint wp;
                    wp.pos = hoverPos;
                    wp.cp1 = hoverPos;
                    wp.cp2 = hoverPos;
                    riverWaypoints.push_back(wp);
                    selectedRiverWp = static_cast<int>(riverWaypoints.size()) - 1;
                    draggingRiverPart = 0;
                    RecomputeAutoRiverHandles();
                }
            }
            else if (draggingRiverPart != 0 && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                     selectedRiverWp >= 0 && selectedRiverWp < static_cast<int>(riverWaypoints.size()) && hasHoverHit) {
                auto& wp = riverWaypoints[selectedRiverWp];
                if (draggingRiverPart == 1) {
                    float dx = hoverPos.x - wp.pos.x;
                    float dy = hoverPos.y - wp.pos.y;
                    float dz = hoverPos.z - wp.pos.z;
                    wp.pos = hoverPos;
                    wp.cp1 = { wp.cp1.x + dx, wp.cp1.y + dy, wp.cp1.z + dz };
                    wp.cp2 = { wp.cp2.x + dx, wp.cp2.y + dy, wp.cp2.z + dz };
                    RecomputeAutoRiverHandles();
                }
                else if (draggingRiverPart == 2) {
                    wp.cp1 = hoverPos;
                    wp.customHandles = true;
                }
                else if (draggingRiverPart == 3) {
                    wp.cp2 = hoverPos;
                    wp.customHandles = true;
                }
            }
            else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                draggingRiverPart = 0;
            }
        }
        else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            draggingRiverPart = 0;
        }

        if (!dl) return;

        // Draw Bezier spline & bank cross-section preview + overflow check
        std::vector<DirectX::XMFLOAT3> pts;
        SampleRiverSpline(pts, 1.5f);
        riverLikelyOverflow = false;
        riverOverflowSamples = 0;

        for (size_t i = 1; i < pts.size(); ++i) {
            DirectX::XMFLOAT3 a = pts[i - 1];
            DirectX::XMFLOAT3 b = pts[i];
            a.y += riverRelDepth;
            b.y += riverRelDepth;
            float ax, ay, bx, by;
            if (renderer.ProjectWorldToScreen(a, canvasMin.x, canvasMin.y, canvasSize.x, canvasSize.y, ax, ay) &&
                renderer.ProjectWorldToScreen(b, canvasMin.x, canvasMin.y, canvasSize.x, canvasSize.y, bx, by)) {
                dl->AddLine(ImVec2(ax, ay), ImVec2(bx, by), IM_COL32(70, 225, 255, 240), 2.5f);
            }

            // Sample bank cross-section ribs every 3rd point
            if ((i % 3) == 0) {
                float dx = pts[i].x - pts[i - 1].x;
                float dz = pts[i].z - pts[i - 1].z;
                float len = std::hypot(dx, dz);
                if (len > 1e-4f) {
                    float acX = -dz / len;
                    float acZ = dx / len;
                    float targetY = pts[i].y + riverRelDepth;
                    auto march = [&](float sign, DirectX::XMFLOAT3& outP) -> bool {
                        float px = pts[i].x, pz = pts[i].z;
                        for (int s = 0; s < riverMaxBankDist; ++s) {
                            px += acX * sign;
                            pz += acZ * sign;
                            int ci = -1, gx = 0, gy = 0;
                            float gh = 0.0f;
                            if (!WorldToChunkCell(renderer, px, pz, ci, gx, gy, &gh)) { outP = { px, targetY, pz }; return false; }
                            if (gh >= targetY) { outP = { px, targetY, pz }; return true; }
                        }
                        outP = { px, targetY, pz };
                        return false;
                    };
                    DirectX::XMFLOAT3 pL, pR;
                    bool okL = march(-1.0f, pL);
                    bool okR = march(1.0f, pR);
                    if (!okL || !okR) {
                        riverLikelyOverflow = true;
                        ++riverOverflowSamples;
                    }
                    float lx, ly, rx, ry;
                    if (renderer.ProjectWorldToScreen(pL, canvasMin.x, canvasMin.y, canvasSize.x, canvasSize.y, lx, ly) &&
                        renderer.ProjectWorldToScreen(pR, canvasMin.x, canvasMin.y, canvasSize.x, canvasSize.y, rx, ry)) {
                        ImU32 ribCol = (okL && okR) ? IM_COL32(60, 210, 245, 130) : IM_COL32(255, 90, 70, 200);
                        dl->AddLine(ImVec2(lx, ly), ImVec2(rx, ry), ribCol, 1.5f);
                    }
                }
            }
        }

        // Draw waypoints & tangent handles
        for (int i = 0; i < static_cast<int>(riverWaypoints.size()); ++i) {
            const auto& wp = riverWaypoints[i];
            float sx, sy;
            if (!renderer.ProjectWorldToScreen(wp.pos, canvasMin.x, canvasMin.y, canvasSize.x, canvasSize.y, sx, sy)) continue;
            bool sel = (i == selectedRiverWp);
            dl->AddCircleFilled(ImVec2(sx, sy), sel ? 7.0f : 5.5f, sel ? IM_COL32(255, 215, 70, 255) : IM_COL32(90, 230, 255, 245));
            dl->AddCircle(ImVec2(sx, sy), sel ? 7.0f : 5.5f, IM_COL32(20, 25, 35, 255), 16, 1.5f);

            if (sel) {
                auto drawHandle = [&](const DirectX::XMFLOAT3& h) {
                    float hx, hy;
                    if (renderer.ProjectWorldToScreen(h, canvasMin.x, canvasMin.y, canvasSize.x, canvasSize.y, hx, hy)) {
                        dl->AddLine(ImVec2(sx, sy), ImVec2(hx, hy), IM_COL32(255, 215, 70, 180), 1.2f);
                        dl->AddCircleFilled(ImVec2(hx, hy), 4.5f, IM_COL32(100, 245, 220, 255));
                    }
                };
                drawHandle(wp.cp1);
                drawHandle(wp.cp2);
            }
        }
    }

    // Raycasts against terrain OR water surface (max(groundH, waterSurfaceH)) so sculpt radius matches water (#12)
    static bool RaycastSurface(const LandscapeRenderer& renderer,
                               const DirectX::XMFLOAT3& rayO,
                               const DirectX::XMFLOAT3& rayD,
                               bool includeWaterSurface,
                               DirectX::XMFLOAT3& outHit,
                               int& outChunkIdx, int& outGX, int& outGY) {
        const auto& chunks = renderer.GetChunks();
        if (chunks.empty()) return false;

        auto surfaceH = [&](const egostb::LevData& lev, int gx, int gy) -> float {
            float gh = GetQuantizedGroundH(lev, gx, gy);
            if (!includeWaterSurface) return gh;
            float rw = GetCellRelWaterHeight(lev, gx, gy);
            return (rw > 0.001f) ? (gh + rw) : gh;
        };

        float bestT = 1e9f;
        bool hit = false;
        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            const auto& c = chunks[ci];
            if (!c.lev || c.stepX <= 0.0f || c.stepZ <= 0.0f) continue;

            float tmin = 0.0f, tmax = 2500.0f;
            auto slab = [&](float ro, float rd, float b0, float b1) -> bool {
                if (std::fabs(rd) < 1e-6f) return (ro >= b0 && ro <= b1);
                float inv = 1.0f / rd;
                float t0 = (b0 - ro) * inv;
                float t1 = (b1 - ro) * inv;
                if (t0 > t1) std::swap(t0, t1);
                tmin = (std::max)(tmin, t0);
                tmax = (std::min)(tmax, t1);
                return tmin <= tmax;
            };
            if (!slab(rayO.x, rayD.x, c.bmin.x - 1.0f, c.bmax.x + 1.0f)) continue;
            if (!slab(rayO.y, rayD.y, c.bmin.y - 4.0f, c.bmax.y + 20.0f)) continue;
            if (!slab(rayO.z, rayD.z, c.bmin.z - 1.0f, c.bmax.z + 1.0f)) continue;

            float t = (std::max)(0.5f, tmin);
            float tEnd = (std::min)(tmax, bestT);
            float step = 1.0f;
            float prevDiff = 1e9f;
            float prevT = t;

            while (t <= tEnd) {
                float px = rayO.x + rayD.x * t;
                float py = rayO.y + rayD.y * t;
                float pz = rayO.z + rayD.z * t;
                float fx = (px - c.baseX) / c.stepX;
                float fz = (pz - c.baseZ) / c.stepZ;
                if (fx >= 0.0f && fx <= c.width - 1 && fz >= 0.0f && fz <= c.height - 1) {
                    int gx = static_cast<int>(fx);
                    int gy = static_cast<int>(fz);
                    float sh = surfaceH(*c.lev, gx, gy);
                    float diff = py - sh;
                    if (diff <= 0.0f) {
                        float lo = prevT, hi = t;
                        if (prevDiff < 1e8f) {
                            for (int b = 0; b < 6; ++b) {
                                float mid = 0.5f * (lo + hi);
                                float mx = rayO.x + rayD.x * mid;
                                float my = rayO.y + rayD.y * mid;
                                float mz = rayO.z + rayD.z * mid;
                                int mgx = std::clamp(static_cast<int>((mx - c.baseX) / c.stepX), 0, c.width - 1);
                                int mgy = std::clamp(static_cast<int>((mz - c.baseZ) / c.stepZ), 0, c.height - 1);
                                if (my <= surfaceH(*c.lev, mgx, mgy)) hi = mid;
                                else lo = mid;
                            }
                        }
                        if (hi < bestT) {
                            bestT = hi;
                            float hx = rayO.x + rayD.x * hi;
                            float hz = rayO.z + rayD.z * hi;
                            int hgx = std::clamp(static_cast<int>(std::lround((hx - c.baseX) / c.stepX)), 0, c.width - 1);
                            int hgy = std::clamp(static_cast<int>(std::lround((hz - c.baseZ) / c.stepZ)), 0, c.height - 1);
                            outHit = { hx, surfaceH(*c.lev, hgx, hgy), hz };
                            outChunkIdx = ci;
                            outGX = hgx;
                            outGY = hgy;
                            hit = true;
                        }
                        break;
                    }
                    prevDiff = diff;
                }
                prevT = t;
                t += step;
            }
        }
        return hit;
    }

    static void DrawBrushRing3D(const LandscapeRenderer& renderer, ImDrawList* dl,
                                const ImVec2& canvasMin, const ImVec2& canvasSize,
                                const DirectX::XMFLOAT3& center, float radius, ImU32 col,
                                bool conformToSurface = true) {
        if (!dl) return;
        constexpr int kSegs = 40;
        ImVec2 prev = {};
        bool hasPrev = false;
        for (int i = 0; i <= kSegs; ++i) {
            float ang = (static_cast<float>(i) / static_cast<float>(kSegs)) * 6.2831853f;
            float wx = center.x + std::cos(ang) * radius;
            float wz = center.z + std::sin(ang) * radius;
            float wy = center.y;
            if (conformToSurface) {
                int ci = -1, gx = 0, gy = 0;
                float gh = wy;
                if (WorldToChunkCell(renderer, wx, wz, ci, gx, gy, &gh)) {
                    float rw = GetCellRelWaterHeight(*renderer.GetChunks()[ci].lev, gx, gy);
                    wy = (rw > 0.001f) ? (gh + rw) : gh;
                }
            }
            DirectX::XMFLOAT3 p = { wx, wy + 0.15f, wz };
            float sx, sy;
            if (renderer.ProjectWorldToScreen(p, canvasMin.x, canvasMin.y, canvasSize.x, canvasSize.y, sx, sy)) {
                ImVec2 cur(sx, sy);
                if (hasPrev) dl->AddLine(prev, cur, col, 2.0f);
                prev = cur;
                hasPrev = true;
            }
            else {
                hasPrev = false;
            }
        }
    }
};

} // namespace WorldEditor
