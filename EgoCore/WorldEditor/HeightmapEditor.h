#pragma once
#include <directxmath.h>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include "imgui.h"
#include "LandscapeRenderer.h"
#include "FractalAndHeightIO.h"
#include "SplineTool.h"

namespace WorldEditor {

enum class EHeightTool : int {
    PaintHeight = 0,  // Move vertices toward target altitude (EditPlacePenUndoable)
    ChangeHeight = 1, // Raise/lower by fixed delta once per stroke (EditChangeHeightPenUndoable)
    Smooth = 2,       // Slope-aware 8-neighbor smear/smooth (EditSmoothPenUndoable)
    DrawPaths = 3,    // Drag Start->End linear ramp corridor (EditDrawPathPenUndoable)
    Noise = 4,        // Paired zero-sum terrain noise (EditGenerateNoisePenUndoable)
    Erosion = 5,      // Modern Thermal + Hydraulic erosion brush
    Terrace = 6,      // Step-terrace ledges brush
    Flatten = 7,      // Level terrain to altitude sampled on click
    Pinch = 8,        // Sharpen ridges / deepen creases
    Spline = 9        // Curved spline road / ramp grading
};

class HeightmapEditor {
public:
    // Exact FableWin CPaintMapDialog Land-tab parameters
    EHeightTool tool = EHeightTool::PaintHeight;
    EBrushShape brushShape = EBrushShape::Circle;
    float brushSizeExp = 2.0f;         // -2.0 .. 6.0 => radius = 2^exp (0.25m .. 64.0m)
    float speedSlider = 0.5f;          // 0.0 .. 1.0 (slow-start-fast-end curve)
    bool sprayCan = true;              // Continuous while LMB held vs single click
    float paintHeight = 20.0f;         // Target altitude in meters (0..2048)
    float changeHeight = 1.0f;         // Delta in meters (-2048..+2048)
    float smearSlopeThreshold = 0.25f; // "Smear: Spikyness Allowed" (0..1)
    float smearSmoothness = 0.5f;      // "Smear: Smoothness %" (0..1)
    float noiseMagnifier = 10.0f;      // 1.0 .. 50.0

    // Modern Height Tools parameters
    float erosionTalus = 0.65f;        // Min slope (m per cell) before thermal talus slips
    float erosionStrength = 0.45f;     // Erosion rate per tick
    float erosionHydraulic = 0.5f;     // Mix between thermal (0) and hydraulic gully (1)
    float terraceStepHeight = 2.0f;    // Terrace step height in meters
    float terraceSharpness = 0.65f;    // Terrace step hardness (0..1)
    float pinchStrength = 0.5f;        // Ridge sharpening strength
    bool pinchInvert = false;          // false = sharpen ridges, true = inflate plateaus
    float flattenTargetH = 0.0f;       // Captured on mouse down for Flatten tool

    // Height Spline (curved roads/ramps)
    WorldSplinePath heightSpline;
    float splineWidth = 3.5f;          // Flat road half-width in meters
    float splineFalloff = 3.0f;        // Outer smooth bank transition in meters
    bool splineSmoothGrades = true;    // Interpolate altitude linearly along spline arc length

    // Fractal Mode (vanilla CEditFractal + CFractalDialog)
    FableFractalGenerator fractal;
    int fractalTargetChunk = -1; // -1 = all loaded maps
    std::string fractalStatusMsg;

    // 16-bit Heightmap Import / Export
    int exportTargetChunk = -1;  // -1 = all loaded maps stitched
    bool exportAutoFit = true;
    float exportMinH = 0.0f;
    float exportMaxH = 256.0f;
    bool exportFlipY = true;     // North-up image orientation

    int importTargetChunk = -1;
    std::string importPath;
    int importW = 0;
    int importH = 0;
    bool importWas16Bit = false;
    std::vector<uint16_t> importPixels;
    float importMinH = 0.0f;
    float importMaxH = 128.0f;
    bool importFlipY = true;
    EHeightApplyMode importApplyMode = EHeightApplyMode::Replace;
    float importBlend = 0.5f;
    int importSmoothPasses = 0;
    std::string ioStatusMsg;

    ~HeightmapEditor() {
        ReleaseImportPreview();
    }

    void ReleaseImportPreview() {
        if (importPreviewSRV_) { importPreviewSRV_->Release(); importPreviewSRV_ = nullptr; }
        if (importPreviewTex_) { importPreviewTex_->Release(); importPreviewTex_ = nullptr; }
    }

    ID3D11ShaderResourceView* GetImportPreviewSRV() const { return importPreviewSRV_; }

    void UpdateFractalPreview(const LandscapeRenderer& renderer) {
        const auto& chunks = renderer.GetChunks();
        float minX = 0.0f, minZ = 0.0f, maxX = 512.0f, maxZ = 512.0f;
        if (!chunks.empty()) {
            minX = 1e9f; minZ = 1e9f; maxX = -1e9f; maxZ = -1e9f;
            for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
                if (fractalTargetChunk >= 0 && ci != fractalTargetChunk) continue;
                const auto& c = chunks[ci];
                if (!c.lev) continue;
                minX = (std::min)(minX, c.baseX);
                minZ = (std::min)(minZ, c.baseZ);
                maxX = (std::max)(maxX, c.baseX + (c.width - 1) * c.stepX);
                maxZ = (std::max)(maxZ, c.baseZ + (c.height - 1) * c.stepZ);
            }
            if (minX > maxX) { minX = 0.0f; minZ = 0.0f; maxX = 512.0f; maxZ = 512.0f; }
        }
        float span = (std::max)(maxX - minX, maxZ - minZ);
        fractal.RegeneratePreviewTexture(minX, minZ, (std::max)(span, 64.0f));
    }

    // Applies vanilla CEditFractal across loaded maps (full Undo/Redo)
    int ApplyFractalToLoadedMaps(LandscapeRenderer& renderer) {
        auto& chunks = renderer.GetChunks();
        if (chunks.empty()) {
            fractalStatusMsg = "No live map loaded.";
            return 0;
        }
        fractal.PrepareForSampling();

        // Compute loaded bounds center if falloffAroundLoadedMaps is enabled
        float minX = 1e9f, minZ = 1e9f, maxX = -1e9f, maxZ = -1e9f;
        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            if (fractalTargetChunk >= 0 && ci != fractalTargetChunk) continue;
            const auto& c = chunks[ci];
            if (!c.lev) continue;
            minX = (std::min)(minX, c.baseX);
            minZ = (std::min)(minZ, c.baseZ);
            maxX = (std::max)(maxX, c.baseX + (c.width - 1) * c.stepX);
            maxZ = (std::max)(maxZ, c.baseZ + (c.height - 1) * c.stepZ);
        }
        float centerX = fractal.falloffAroundLoadedMaps ? ((minX + maxX) * 0.5f) : 0.0f;
        float centerZ = fractal.falloffAroundLoadedMaps ? ((minZ + maxZ) * 0.5f) : 0.0f;

        BeginStroke();
        std::vector<DirtyBox> dirty(chunks.size());
        int changed = 0;

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            if (fractalTargetChunk >= 0 && ci != fractalTargetChunk) continue;
            auto& c = chunks[ci];
            if (!c.lev) continue;

            for (int gy = 0; gy < c.height; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = 0; gx < c.width; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    float fracH = fractal.baseAltitude + fractal.GetFractalHeightAt(wx, wz, centerX, centerZ) * fractal.heightScale;
                    float curH = c.lev->getCell(gx, gy).height;
                    float newH = curH;
                    switch (fractal.applyMode) {
                        case EHeightApplyMode::Replace: newH = fracH; break;
                        case EHeightApplyMode::Add:     newH = curH + fracH; break;
                        case EHeightApplyMode::Blend:   newH = curH + (fracH - curH) * std::clamp(fractal.blendStrength, 0.0f, 1.0f); break;
                        case EHeightApplyMode::MaxOnly: newH = (std::max)(curH, fracH); break;
                        case EHeightApplyMode::MinOnly: newH = (std::min)(curH, fracH); break;
                    }
                    RecordAndSetCell(renderer, ci, gx, gy, newH, dirty);
                    ++changed;
                }
            }
        }

        FlushDirtyBoxes(renderer, dirty);
        EndStroke(renderer);

        char buf[128];
        std::snprintf(buf, sizeof(buf), "Applied fractal to %d vertices (scale %.1f m).", changed, fractal.heightScale);
        fractalStatusMsg = buf;
        return changed;
    }

    // Exports loaded map(s) to 16-bit grayscale PNG or 16-bit RAW (.r16/.raw)
    bool ExportHeightmap(const LandscapeRenderer& renderer, const std::string& path,
                         float& outMinUsed, float& outMaxUsed, int& outW, int& outH, std::string& outErr) {
        const auto& chunks = renderer.GetChunks();
        if (chunks.empty()) { outErr = "No live map loaded."; return false; }

        int target = exportTargetChunk;
        if (target >= static_cast<int>(chunks.size())) target = -1;

        float minX = 1e9f, minZ = 1e9f, maxX = -1e9f, maxZ = -1e9f;
        float stepX = 1.0f, stepZ = 1.0f;
        float dataMinH = 1e9f, dataMaxH = -1e9f;
        bool anyChunk = false;

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            if (target >= 0 && ci != target) continue;
            const auto& c = chunks[ci];
            if (!c.lev) continue;
            if (!anyChunk) { stepX = (std::max)(0.01f, c.stepX); stepZ = (std::max)(0.01f, c.stepZ); }
            anyChunk = true;
            minX = (std::min)(minX, c.baseX);
            minZ = (std::min)(minZ, c.baseZ);
            maxX = (std::max)(maxX, c.baseX + (c.width - 1) * c.stepX);
            maxZ = (std::max)(maxZ, c.baseZ + (c.height - 1) * c.stepZ);
            for (const auto& cell : c.lev->cells) {
                dataMinH = (std::min)(dataMinH, cell.height);
                dataMaxH = (std::max)(dataMaxH, cell.height);
            }
        }
        if (!anyChunk) { outErr = "No valid chunk to export."; return false; }

        outMinUsed = exportAutoFit ? dataMinH : exportMinH;
        outMaxUsed = exportAutoFit ? dataMaxH : exportMaxH;
        if (outMaxUsed <= outMinUsed + 1e-4f) outMaxUsed = outMinUsed + 1.0f;

        if (target >= 0) {
            outW = chunks[target].width;
            outH = chunks[target].height;
        }
        else {
            outW = static_cast<int>(std::lround((maxX - minX) / stepX)) + 1;
            outH = static_cast<int>(std::lround((maxZ - minZ) / stepZ)) + 1;
        }
        if (outW <= 0 || outH <= 0 || outW > 8192 || outH > 8192) {
            outErr = "Export dimensions out of bounds (max 8192x8192).";
            return false;
        }

        std::vector<uint16_t> pixels(static_cast<size_t>(outW) * outH, 0);
        float invSpan = 1.0f / (outMaxUsed - outMinUsed);

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            if (target >= 0 && ci != target) continue;
            const auto& c = chunks[ci];
            if (!c.lev) continue;
            int ox = (target >= 0) ? 0 : static_cast<int>(std::lround((c.baseX - minX) / stepX));
            int oy = (target >= 0) ? 0 : static_cast<int>(std::lround((c.baseZ - minZ) / stepZ));
            for (int gy = 0; gy < c.height; ++gy) {
                int iy = oy + gy;
                if (iy < 0 || iy >= outH) continue;
                int dstY = exportFlipY ? (outH - 1 - iy) : iy;
                for (int gx = 0; gx < c.width; ++gx) {
                    int ix = ox + gx;
                    if (ix < 0 || ix >= outW) continue;
                    float h = c.lev->getCell(gx, gy).height;
                    float norm = std::clamp((h - outMinUsed) * invSpan, 0.0f, 1.0f);
                    pixels[static_cast<size_t>(dstY) * outW + ix] = static_cast<uint16_t>(std::lround(norm * 65535.0f));
                }
            }
        }

        std::string ext = std::filesystem::path(path).extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        bool ok = false;
        if (ext == ".r16" || ext == ".raw") {
            ok = HeightmapFileIO::WriteGray16RAW(path, pixels, outErr);
        }
        else {
            ok = HeightmapFileIO::WriteGray16PNG(path, outW, outH, pixels, outErr);
        }
        if (ok) {
            // Convenience: sync import min/max to exported range for seamless round-tripping
            importMinH = outMinUsed;
            importMaxH = outMaxUsed;
            char buf[220];
            std::snprintf(buf, sizeof(buf), "Exported %dx%d 16-bit (%s) | Range: %.2f .. %.2f m",
                outW, outH, (ext == ".r16" || ext == ".raw") ? "RAW" : "PNG", outMinUsed, outMaxUsed);
            ioStatusMsg = buf;
        }
        else {
            ioStatusMsg = "Export failed: " + outErr;
        }
        return ok;
    }

    // Loads an image / .r16 / .raw file into memory and builds a DX11 preview thumbnail
    bool LoadImportPreview(const std::string& path, std::string& outErr) {
        if (!HeightmapFileIO::LoadHeightmap16(path, importW, importH, importWas16Bit, importPixels, outErr)) {
            ioStatusMsg = "Load failed: " + outErr;
            return false;
        }
        importPath = path;

        // Build 192x192 grayscale DX11 preview texture
        if (g_pd3dDevice && g_pd3dDeviceContext) {
            constexpr int kSz = 192;
            std::vector<uint8_t> rgba(static_cast<size_t>(kSz) * kSz * 4);
            for (int py = 0; py < kSz; ++py) {
                float v = static_cast<float>(py) / static_cast<float>(kSz - 1);
                for (int px = 0; px < kSz; ++px) {
                    float u = static_cast<float>(px) / static_cast<float>(kSz - 1);
                    float s = HeightmapFileIO::SampleHeightmapBilinear(importPixels, importW, importH, u, v);
                    uint8_t b = static_cast<uint8_t>(std::clamp(s * 255.0f, 0.0f, 255.0f));
                    size_t idx = (static_cast<size_t>(py) * kSz + px) * 4;
                    rgba[idx + 0] = b;
                    rgba[idx + 1] = b;
                    rgba[idx + 2] = b;
                    rgba[idx + 3] = 255;
                }
            }
            if (!importPreviewTex_) {
                D3D11_TEXTURE2D_DESC td = {};
                td.Width = kSz;
                td.Height = kSz;
                td.MipLevels = 1;
                td.ArraySize = 1;
                td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                td.SampleDesc.Count = 1;
                td.Usage = D3D11_USAGE_DEFAULT;
                td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                D3D11_SUBRESOURCE_DATA init = { rgba.data(), static_cast<UINT>(kSz * 4), 0 };
                if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&td, &init, &importPreviewTex_))) {
                    g_pd3dDevice->CreateShaderResourceView(importPreviewTex_, nullptr, &importPreviewSRV_);
                }
            }
            else {
                g_pd3dDeviceContext->UpdateSubresource(importPreviewTex_, 0, nullptr, rgba.data(), static_cast<UINT>(kSz * 4), 0);
            }
        }

        char buf[160];
        std::snprintf(buf, sizeof(buf), "Loaded %dx%d (%s) — click Apply Heightmap.",
            importW, importH, importWas16Bit ? "16-bit" : "8-bit");
        ioStatusMsg = buf;
        return true;
    }

    // Applies loaded heightmap to target chunk (or stitched across all loaded maps) with Undo/Redo
    int ApplyImportedHeightmap(LandscapeRenderer& renderer) {
        if (importPixels.empty() || importW <= 0 || importH <= 0) {
            ioStatusMsg = "Load a heightmap image first.";
            return 0;
        }
        auto& chunks = renderer.GetChunks();
        if (chunks.empty()) {
            ioStatusMsg = "No live map loaded.";
            return 0;
        }

        int target = importTargetChunk;
        if (target >= static_cast<int>(chunks.size())) target = -1;

        float minX = 1e9f, minZ = 1e9f, maxX = -1e9f, maxZ = -1e9f;
        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            if (target >= 0 && ci != target) continue;
            const auto& c = chunks[ci];
            if (!c.lev) continue;
            minX = (std::min)(minX, c.baseX);
            minZ = (std::min)(minZ, c.baseZ);
            maxX = (std::max)(maxX, c.baseX + (c.width - 1) * c.stepX);
            maxZ = (std::max)(maxZ, c.baseZ + (c.height - 1) * c.stepZ);
        }
        float spanX = (std::max)(1.0f, maxX - minX);
        float spanZ = (std::max)(1.0f, maxZ - minZ);
        float hSpan = importMaxH - importMinH;

        BeginStroke();
        std::vector<DirtyBox> dirty(chunks.size());
        int changed = 0;

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            if (target >= 0 && ci != target) continue;
            auto& c = chunks[ci];
            if (!c.lev) continue;

            std::vector<float> targetHeights(static_cast<size_t>(c.width) * c.height);
            for (int gy = 0; gy < c.height; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                float vNorm = (target >= 0)
                    ? (static_cast<float>(gy) / static_cast<float>((std::max)(1, c.height - 1)))
                    : ((wz - minZ) / spanZ);
                float v = importFlipY ? (1.0f - vNorm) : vNorm;
                for (int gx = 0; gx < c.width; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    float u = (target >= 0)
                        ? (static_cast<float>(gx) / static_cast<float>((std::max)(1, c.width - 1)))
                        : ((wx - minX) / spanX);
                    float sample = HeightmapFileIO::SampleHeightmapBilinear(importPixels, importW, importH, u, v);
                    float impH = importMinH + sample * hSpan;
                    float curH = c.lev->getCell(gx, gy).height;
                    float outH = curH;
                    switch (importApplyMode) {
                        case EHeightApplyMode::Replace: outH = impH; break;
                        case EHeightApplyMode::Add:     outH = curH + impH; break;
                        case EHeightApplyMode::Blend:   outH = curH + (impH - curH) * std::clamp(importBlend, 0.0f, 1.0f); break;
                        case EHeightApplyMode::MaxOnly: outH = (std::max)(curH, impH); break;
                        case EHeightApplyMode::MinOnly: outH = (std::min)(curH, impH); break;
                    }
                    targetHeights[static_cast<size_t>(gy) * c.width + gx] = outH;
                }
            }

            // Optional post-import 3x3 smoothing passes
            int passes = std::clamp(importSmoothPasses, 0, 4);
            if (passes > 0) {
                std::vector<float> tmp(targetHeights.size());
                for (int p = 0; p < passes; ++p) {
                    for (int gy = 0; gy < c.height; ++gy) {
                        for (int gx = 0; gx < c.width; ++gx) {
                            float sum = 0.0f;
                            int cnt = 0;
                            for (int oy = -1; oy <= 1; ++oy) {
                                int ny = gy + oy;
                                if (ny < 0 || ny >= c.height) continue;
                                for (int ox = -1; ox <= 1; ++ox) {
                                    int nx = gx + ox;
                                    if (nx < 0 || nx >= c.width) continue;
                                    sum += targetHeights[static_cast<size_t>(ny) * c.width + nx];
                                    ++cnt;
                                }
                            }
                            tmp[static_cast<size_t>(gy) * c.width + gx] = sum / static_cast<float>((std::max)(1, cnt));
                        }
                    }
                    targetHeights.swap(tmp);
                }
            }

            for (int gy = 0; gy < c.height; ++gy) {
                for (int gx = 0; gx < c.width; ++gx) {
                    RecordAndSetCell(renderer, ci, gx, gy, targetHeights[static_cast<size_t>(gy) * c.width + gx], dirty);
                    ++changed;
                }
            }
        }

        FlushDirtyBoxes(renderer, dirty);
        EndStroke(renderer);

        char buf[160];
        std::snprintf(buf, sizeof(buf), "Imported heightmap onto %d vertices (%.1f .. %.1f m).",
            changed, importMinH, importMaxH);
        ioStatusMsg = buf;
        return changed;
    }

    // Hover & drag state
    bool hasHoverHit = false;
    DirectX::XMFLOAT3 hoverPos = { 0.0f, 0.0f, 0.0f };
    bool isDrawingPath = false;
    DirectX::XMFLOAT3 pathStart = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 pathEnd = { 0.0f, 0.0f, 0.0f };
    bool isPainting = false;
    bool showOnScreenTooltips = true;
    bool stickToLastPoint = false;
    DirectX::XMFLOAT3 stuckPos = { 0.0f, 0.0f, 0.0f };

    float GetBrushRadius() const {
        return std::pow(2.0f, std::clamp(brushSizeExp, -2.0f, 6.0f));
    }

    // Matches FableWin GFGetWeightedFractionSlowStartFastEnd
    float GetWeightedOpacity() const {
        float t = std::clamp(speedSlider, 0.0f, 1.0f);
        return t * t;
    }

    void ClearHistory() {
        undoStack_.clear();
        redoStack_.clear();
        activeStroke_.clear();
        alteredInStroke_.clear();
        isDrawingPath = false;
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

    // Processes 3D viewport mouse/keyboard input & draws brush ring / path preview when Terrain tool is active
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

        // Brush size hotkeys [ and ]
        if (isHovered && !io.WantTextInput) {
            if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket))  brushSizeExp = std::clamp(brushSizeExp - 0.25f, -2.0f, 6.0f);
            if (ImGui::IsKeyPressed(ImGuiKey_RightBracket)) brushSizeExp = std::clamp(brushSizeExp + 0.25f, -2.0f, 6.0f);
        }

        // Raycast mouse onto terrain
        hasHoverHit = false;
        if (isHovered || isPainting || isDrawingPath) {
            DirectX::XMFLOAT3 ro, rd;
            BuildPickRay(io.MousePos, canvasPos, canvasSize, view, proj, ro, rd);
            float hitT = 1e9f;
            if (renderer.RayIntersectTerrain(ro, rd, hitT)) {
                DirectX::XMFLOAT3 hit = { ro.x + rd.x * hitT, ro.y + rd.y * hitT, ro.z + rd.z * hitT };
                hasHoverHit = true;
                if (io.KeyShift && !stickToLastPoint) {
                    stickToLastPoint = true;
                    stuckPos = hit;
                }
                else if (!io.KeyShift) {
                    stickToLastPoint = false;
                }
                hoverPos = stickToLastPoint ? stuckPos : hit;
            }
        }

        // Ctrl+Z / Ctrl+Y undo/redo
        if (isHovered && !io.WantTextInput && io.KeyCtrl) {
            if (ImGui::IsKeyPressed(ImGuiKey_Z)) Undo(renderer);
            if (ImGui::IsKeyPressed(ImGuiKey_Y)) Redo(renderer);
        }

        // + / - keys: FableWin PaintInputPaintMapHeightAddition (raise/lower under cursor)
        if (isHovered && hasHoverHit && !io.WantTextInput && !io.KeyCtrl) {
            bool plusDown = ImGui::IsKeyDown(ImGuiKey_Equal) || ImGui::IsKeyDown(ImGuiKey_KeypadAdd);
            bool minusDown = ImGui::IsKeyDown(ImGuiKey_Minus) || ImGui::IsKeyDown(ImGuiKey_KeypadSubtract);
            bool plusRel = ImGui::IsKeyReleased(ImGuiKey_Equal) || ImGui::IsKeyReleased(ImGuiKey_KeypadAdd);
            bool minusRel = ImGui::IsKeyReleased(ImGuiKey_Minus) || ImGui::IsKeyReleased(ImGuiKey_KeypadSubtract);
            if (plusDown || minusDown) {
                if (!keyAltering_) {
                    BeginStroke();
                    keyAltering_ = true;
                }
                ApplyHeightAlteration(renderer, hoverPos, plusDown);
            }
            else if (keyAltering_ || plusRel || minusRel) {
                EndStroke(renderer);
                keyAltering_ = false;
            }
        }
        else if (keyAltering_) {
            EndStroke(renderer);
            keyAltering_ = false;
        }

        // Spline tool delegates interaction & preview directly to WorldSplinePath
        if (tool == EHeightTool::Spline) {
            heightSpline.UpdateAndDraw(renderer, dl, canvasPos, canvasSize, isHovered,
                IM_COL32(255, 195, 75, 240), splineWidth + splineFalloff, 0.0f, 0.0f);
            return;
        }

        // Left-mouse painting & Ctrl+Click height eyedropper
        bool lClicked = isHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        bool lDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
        bool lReleased = ImGui::IsMouseReleased(ImGuiMouseButton_Left);

        if (io.KeyCtrl) {
            // Ctrl + Left Click = Height Eyedropper (PaintInputPickupHeight)
            if ((lClicked || (lDown && isHovered)) && hasHoverHit) {
                paintHeight = std::clamp(hoverPos.y, 0.0f, 2048.0f);
            }
        }
        else if (tool == EHeightTool::DrawPaths) {
            if (lClicked && hasHoverHit) {
                isDrawingPath = true;
                pathStart = hoverPos;
                pathEnd = hoverPos;
            }
            else if (isDrawingPath && lDown && hasHoverHit) {
                pathEnd = hoverPos;
            }
            else if (isDrawingPath && (lReleased || !lDown)) {
                isDrawingPath = false;
                if (hasHoverHit) pathEnd = hoverPos;
                BeginStroke();
                ApplyDrawPath(renderer, pathStart, pathEnd);
                EndStroke(renderer);
            }
        }
        else {
            if (lClicked && hasHoverHit) {
                BeginStroke();
                isPainting = true;
                if (tool == EHeightTool::Flatten) {
                    flattenTargetH = hoverPos.y;
                }
                ApplyCurrentBrush(renderer, hoverPos);
            }
            else if (isPainting && lDown && sprayCan && hasHoverHit) {
                ApplyCurrentBrush(renderer, hoverPos);
            }
            else if (isPainting && (lReleased || !lDown)) {
                EndStroke(renderer);
                isPainting = false;
            }
        }

        // --- DRAW 3D BRUSH RING & PATH PREVIEW ---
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
            DrawBrushShapeOnTerrain(renderer, dl, canvasPos, canvasSize, center, radius, brushShape, col, thick);
        };

        float rad = GetBrushRadius();
        if (hasHoverHit) {
            bool drewPaintAltTooltip = false;
            // Paint Altitude vertical stem preview (square plane removed)
            if (tool == EHeightTool::PaintHeight && !io.KeyCtrl) {
                ImVec2 gScr, tScr;
                if (project({ hoverPos.x, hoverPos.y + 0.15f, hoverPos.z }, gScr) &&
                    project({ hoverPos.x, paintHeight, hoverPos.z }, tScr)) {
                    dl->AddLine(gScr, tScr, IM_COL32(95, 235, 255, 220), 2.0f);
                    dl->AddCircleFilled(tScr, 4.0f, IM_COL32(95, 235, 255, 250));
                    if (showOnScreenTooltips) {
                        char tbuf[96];
                        snprintf(tbuf, sizeof(tbuf), "H: %.2f m -> Target: %.2f m (R: %.1f m)", hoverPos.y, paintHeight, rad);
                        dl->AddText(ImVec2(tScr.x + 9.0f, tScr.y - 16.0f), IM_COL32(12, 16, 20, 220), tbuf);
                        dl->AddText(ImVec2(tScr.x + 8.0f, tScr.y - 17.0f), IM_COL32(95, 235, 255, 255), tbuf);
                    }
                    drewPaintAltTooltip = true;
                }
            }

            ImU32 ringCol = io.KeyCtrl
                ? IM_COL32(80, 225, 255, 235)
                : (tool == EHeightTool::Smooth ? IM_COL32(120, 230, 140, 235)
                : (tool == EHeightTool::Noise ? IM_COL32(225, 145, 255, 235)
                : IM_COL32(245, 200, 70, 240)));

            drawGroundRing(hoverPos, rad, ringCol, 2.2f);
            ImVec2 cScr;
            if (project({ hoverPos.x, hoverPos.y + 0.15f, hoverPos.z }, cScr)) {
                dl->AddCircleFilled(cScr, 3.5f, ringCol);
                if (!drewPaintAltTooltip && showOnScreenTooltips) {
                    char hbuf[64];
                    snprintf(hbuf, sizeof(hbuf), io.KeyCtrl ? "Pick H: %.2f m" : "H: %.2f m (R: %.1f m)", hoverPos.y, rad);
                    dl->AddText(ImVec2(cScr.x + 10.0f, cScr.y - 16.0f), IM_COL32(15, 15, 18, 220), hbuf);
                    dl->AddText(ImVec2(cScr.x + 9.0f,  cScr.y - 17.0f), ringCol, hbuf);
                }
            }
        }

        if (isDrawingPath) {
            drawGroundRing(pathStart, rad, IM_COL32(120, 245, 140, 230), 2.0f);
            drawGroundRing(pathEnd, rad, IM_COL32(245, 195, 70, 240), 2.0f);

            float dx = pathEnd.x - pathStart.x;
            float dz = pathEnd.z - pathStart.z;
            float len = std::sqrt(dx * dx + dz * dz);
            if (len > 0.1f) {
                float px = -dz / len * rad;
                float pz =  dx / len * rad;
                auto drawLine3D = [&](const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b, ImU32 c, float th) {
                    constexpr int kSteps = 24;
                    ImVec2 prev = {};
                    bool hasP = false;
                    for (int s = 0; s <= kSteps; ++s) {
                        float u = static_cast<float>(s) / static_cast<float>(kSteps);
                        float wx = a.x + (b.x - a.x) * u;
                        float wz = a.z + (b.z - a.z) * u;
                        float wy = a.y + (b.y - a.y) * u + 0.2f;
                        ImVec2 scr;
                        if (project({ wx, wy, wz }, scr)) {
                            if (hasP) dl->AddLine(prev, scr, c, th);
                            prev = scr;
                            hasP = true;
                        }
                        else hasP = false;
                    }
                };
                drawLine3D(pathStart, pathEnd, IM_COL32(255, 225, 90, 250), 2.5f);
                drawLine3D({ pathStart.x + px, pathStart.y, pathStart.z + pz }, { pathEnd.x + px, pathEnd.y, pathEnd.z + pz }, IM_COL32(245, 195, 70, 180), 1.8f);
                drawLine3D({ pathStart.x - px, pathStart.y, pathStart.z - pz }, { pathEnd.x - px, pathEnd.y, pathEnd.z - pz }, IM_COL32(245, 195, 70, 180), 1.8f);
            }
        }
    }

private:
    struct CellDelta {
        int chunkIdx = 0;
        int gx = 0;
        int gy = 0;
        float oldH = 0.0f;
        float newH = 0.0f;
        bool themesChanged = false;
        uint8_t oldThemes[3] = { 0, 0, 0 };
        uint8_t oldBlends[2] = { 0, 0 };
        uint8_t newThemes[3] = { 0, 0, 0 };
        uint8_t newBlends[2] = { 0, 0 };
        bool hasOrigWater = false;
        float origWaterAbs = 0.0f;
        std::string origWaterGroup;
    };
    using StrokeRecord = std::vector<CellDelta>;

    static uint64_t CellKey(int chunkIdx, int gx, int gy) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(chunkIdx)) << 32) |
               (static_cast<uint64_t>(static_cast<uint32_t>(gy)) << 16) |
               static_cast<uint64_t>(static_cast<uint32_t>(gx));
    }

    static float QuantizeFableHeight(float h) {
        h = std::clamp(h, 0.0f, 2048.0f - 0.0078125f);
        return std::floor(h * 128.0f + 0.5f) * 0.0078125f;
    }

    static float DecodeCellRelWater(const egostb::LevData& lev, int gx, int gy, std::string* outWaterThemeName = nullptr) {
        if (gx < 0 || gy < 0 || gx >= lev.gridWidth || gy >= lev.gridHeight) return 0.0f;
        const auto& cell = lev.getCell(gx, gy);
        auto& tm = egostb::ThemeManager::instance();
        int b0 = cell.blends[0];
        int b1 = cell.blends[1];
        int b2 = (std::max)(0, 255 - b0 - b1);
        int bl[3] = { b0, b1, b2 };
        float relH = 0.0f;
        for (int k = 0; k < 3; ++k) {
            if (bl[k] <= 0) continue;
            uint8_t slot = cell.themes[k];
            if (slot > 0 && slot < lev.themePalette.size()) {
                const auto& nm = lev.themePalette[slot].name;
                if (const auto* def = tm.getTheme(nm)) {
                    if (def->waterType > 0 && def->waterHeight > 0.0f) {
                        relH += (static_cast<float>(bl[k]) / 255.0f) * def->waterHeight;
                        if (outWaterThemeName && outWaterThemeName->empty()) *outWaterThemeName = nm;
                    }
                }
            }
        }
        return relH;
    }

    static std::string DecodeCellWaterGroup(const egostb::LevData& lev, const TerrainAssets& assets, int gx, int gy) {
        std::string nm;
        if (DecodeCellRelWater(lev, gx, gy, &nm) <= 0.001f || nm.empty()) return "";
        auto it = assets.engineThemeToGroup.find(nm);
        return (it != assets.engineThemeToGroup.end()) ? it->second : "";
    }

    void EnsureDeltaForCell(int chunkIdx, int gx, int gy, const egostb::HeightMapCell& cellBefore) {
        uint64_t key = CellKey(chunkIdx, gx, gy);
        auto it = activeStrokeIndex_.find(key);
        if (it == activeStrokeIndex_.end()) {
            CellDelta d;
            d.chunkIdx = chunkIdx;
            d.gx = gx;
            d.gy = gy;
            d.oldH = cellBefore.height;
            d.newH = cellBefore.height;
            std::memcpy(d.oldThemes, cellBefore.themes, 3);
            std::memcpy(d.oldBlends, cellBefore.blends, 2);
            std::memcpy(d.newThemes, cellBefore.themes, 3);
            std::memcpy(d.newBlends, cellBefore.blends, 2);
            activeStrokeIndex_[key] = activeStroke_.size();
            activeStroke_.push_back(d);
        }
    }

    bool EncodeCellRelWater(LandscapeRenderer& renderer, const TerrainAssets& assets,
                            int ci, int gx, int gy, float relWaterH, const std::string& waterGroup) {
        auto itGrp = assets.waterThemeGroups.find(waterGroup);
        if (itGrp == assets.waterThemeGroups.end() || itGrp->second.empty()) return false;
        auto& c = renderer.GetChunks()[ci];
        auto& cell = c.lev->getCell(gx, gy);
        relWaterH = std::clamp(relWaterH, 0.01f, 16.0f);

        const auto& tiers = itGrp->second;
        const std::pair<float, std::string>* chosen = &tiers.back();
        for (const auto& tier : tiers) {
            if (tier.first >= relWaterH) { chosen = &tier; break; }
        }
        float tierH = (std::max)(chosen->first, 0.01f);
        uint8_t waterSlot = renderer.EnsureThemeInChunkPalette(ci, chosen->second);
        if (waterSlot == 0) return false;

        uint8_t noWaterSlot = 0;
        auto itNW = assets.themeNoWaterDef.find(chosen->second);
        if (itNW != assets.themeNoWaterDef.end() && !itNW->second.empty()) {
            noWaterSlot = renderer.EnsureThemeInChunkPalette(ci, itNW->second);
        }
        else {
            for (int k = 0; k < 3; ++k) {
                uint8_t s = cell.themes[k];
                if (s > 0 && s < c.lev->themePalette.size()) {
                    const auto* d = egostb::ThemeManager::instance().getTheme(c.lev->themePalette[s].name);
                    if (!d || d->waterType == 0) { noWaterSlot = s; break; }
                }
            }
        }

        // Nearest quantization step to preserve exact flat water plane; clear if below half-step
        int b0 = static_cast<int>(std::lround(relWaterH * 255.0f / tierH));
        if (b0 <= 0) {
            return ClearCellWaterTheme(renderer, assets, ci, gx, gy);
        }
        b0 = std::clamp(b0, 1, 255);
        int b1 = 255 - b0;

        EnsureDeltaForCell(ci, gx, gy, cell);
        uint8_t newTh[3] = { waterSlot, noWaterSlot, 0 };
        uint8_t newBl[2] = { static_cast<uint8_t>(b0), static_cast<uint8_t>(b1) };
        if (std::memcmp(cell.themes, newTh, 3) == 0 && std::memcmp(cell.blends, newBl, 2) == 0) return false;

        std::memcpy(cell.themes, newTh, 3);
        std::memcpy(cell.blends, newBl, 2);
        auto& d = activeStroke_[activeStrokeIndex_[CellKey(ci, gx, gy)]];
        d.themesChanged = true;
        std::memcpy(d.newThemes, newTh, 3);
        std::memcpy(d.newBlends, newBl, 2);
        return true;
    }

    bool ClearCellWaterTheme(LandscapeRenderer& renderer, const TerrainAssets& assets, int ci, int gx, int gy) {
        auto& c = renderer.GetChunks()[ci];
        auto& cell = c.lev->getCell(gx, gy);
        std::string resetTheme = "INVALID_THEME_STANDIN";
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
        uint8_t dstSlot = renderer.EnsureThemeInChunkPalette(ci, resetTheme);
        if (dstSlot == 0) dstSlot = renderer.EnsureThemeInChunkPalette(ci, "INVALID_THEME_STANDIN");

        EnsureDeltaForCell(ci, gx, gy, cell);
        uint8_t newTh[3] = { dstSlot, 0, 0 };
        uint8_t newBl[2] = { 255, 0 };
        if (std::memcmp(cell.themes, newTh, 3) == 0 && std::memcmp(cell.blends, newBl, 2) == 0) return false;

        std::memcpy(cell.themes, newTh, 3);
        std::memcpy(cell.blends, newBl, 2);
        auto& d = activeStroke_[activeStrokeIndex_[CellKey(ci, gx, gy)]];
        d.themesChanged = true;
        std::memcpy(d.newThemes, newTh, 3);
        std::memcpy(d.newBlends, newBl, 2);
        return true;
    }

    void BeginStroke() {
        activeStroke_.clear();
        activeStrokeIndex_.clear();
        alteredInStroke_.clear();
    }

    void EndStroke(LandscapeRenderer& renderer) {
        if (!activeStroke_.empty()) {
            undoStack_.push_back(std::move(activeStroke_));
            if (undoStack_.size() > 64) undoStack_.erase(undoStack_.begin());
            redoStack_.clear();
            renderer.RebuildWater();
            renderer.RebuildFlora();
        }
        activeStroke_.clear();
        activeStrokeIndex_.clear();
        alteredInStroke_.clear();
    }

    struct DirtyBox {
        bool any = false;
        bool themesDirty = false;
        int minX = 100000, minY = 100000, maxX = -100000, maxY = -100000;
        void Add(int x, int y) {
            any = true;
            minX = (std::min)(minX, x); minY = (std::min)(minY, y);
            maxX = (std::max)(maxX, x); maxY = (std::max)(maxY, y);
        }
    };

    void RecordAndSetCell(
        LandscapeRenderer& renderer,
        int chunkIdx, int gx, int gy,
        float newHeight,
        std::vector<DirtyBox>& dirtyBoxes,
        bool syncWater = true,
        bool syncAdjacentBorders = true)
    {
        auto& chunks = renderer.GetChunks();
        auto& c = chunks[chunkIdx];
        if (!c.lev || gx < 0 || gy < 0 || gx >= c.width || gy >= c.height) return;

        float qNew = QuantizeFableHeight(newHeight);
        size_t idx = static_cast<size_t>(gy) * c.width + gx;
        auto& cell = c.lev->cells[idx];
        float oldH = cell.height;
        if (std::fabs(qNew - oldH) < 1e-5f) return;

        // Capture old height & theme state before modifying anything
        EnsureDeltaForCell(chunkIdx, gx, gy, cell);

        // Exact FableWin flat lake/sea preservation: anchor to the cell's exact pre-stroke absolute water plane (#10)
        // so multi-frame smoothing/sculpting NEVER drifts, warps, or slopes the water surface!
        const TerrainAssets* assets = renderer.GetAssets();
        auto& deltaRef = activeStroke_[activeStrokeIndex_[CellKey(chunkIdx, gx, gy)]];
        if (syncWater && assets && !deltaRef.hasOrigWater) {
            float curRel = DecodeCellRelWater(*c.lev, gx, gy);
            if (curRel > 0.001f) {
                deltaRef.hasOrigWater = true;
                deltaRef.origWaterAbs = oldH + curRel;
                deltaRef.origWaterGroup = DecodeCellWaterGroup(*c.lev, *assets, gx, gy);
            }
        }

        cell.height = qNew;
        deltaRef.newH = qNew;
        dirtyBoxes[chunkIdx].Add(gx, gy);

        if (syncWater && assets && deltaRef.hasOrigWater) {
            float newRel = deltaRef.origWaterAbs - qNew;
            if (newRel > 0.008f && !deltaRef.origWaterGroup.empty()) {
                if (EncodeCellRelWater(renderer, *assets, chunkIdx, gx, gy, newRel, deltaRef.origWaterGroup)) {
                    dirtyBoxes[chunkIdx].themesDirty = true;
                }
            }
            else {
                if (ClearCellWaterTheme(renderer, *assets, chunkIdx, gx, gy)) {
                    dirtyBoxes[chunkIdx].themesDirty = true;
                }
            }
        }

        // Keep shared border cells on adjacent loaded chunks in sync (preserving their water elevation too #2)
        if (syncAdjacentBorders && chunks.size() > 1 &&
            (gx == 0 || gy == 0 || gx == c.width - 1 || gy == c.height - 1)) {
            float wx = c.baseX + gx * c.stepX;
            float wz = c.baseZ + gy * c.stepZ;
            for (int oci = 0; oci < static_cast<int>(chunks.size()); ++oci) {
                if (oci == chunkIdx || !chunks[oci].lev) continue;
                const auto& oc = chunks[oci];
                float sx = (std::fabs(oc.stepX) > 1e-5f) ? oc.stepX : 1.0f;
                float sz = (std::fabs(oc.stepZ) > 1e-5f) ? oc.stepZ : 1.0f;
                float fx = (wx - oc.baseX) / sx;
                float fz = (wz - oc.baseZ) / sz;
                int ox = static_cast<int>(std::llround(fx));
                int oz = static_cast<int>(std::llround(fz));
                if (ox >= 0 && oz >= 0 && ox < oc.width && oz < oc.height &&
                    std::fabs(fx - static_cast<float>(ox)) <= 0.05f &&
                    std::fabs(fz - static_cast<float>(oz)) <= 0.05f) {
                    RecordAndSetCell(renderer, oci, ox, oz, qNew, dirtyBoxes, syncWater, false);
                }
            }
        }
    }

    // FableWin MapAround8 water spillage into lowered dry cells inside dirtyBoxes (#8):
    // Expanding a lake edge when terrain adjacent to a lake/river is lowered below the water plane.
    void PropagateWaterSpillInDirtyBoxes(LandscapeRenderer& renderer, std::vector<DirtyBox>& dirtyBoxes) {
        const TerrainAssets* assets = renderer.GetAssets();
        if (!assets) return;
        auto& chunks = renderer.GetChunks();
        static const int kOff8[8][2] = { {-1,-1},{0,-1},{1,-1},{-1,0},{1,0},{-1,1},{0,1},{1,1} };

        for (int ci = 0; ci < static_cast<int>(dirtyBoxes.size()); ++ci) {
            auto& db = dirtyBoxes[ci];
            if (!db.any || ci >= static_cast<int>(chunks.size()) || !chunks[ci].lev) continue;
            auto& c = chunks[ci];
            auto& lev = *c.lev;

            // Flood-spill from wet cells bordering the dirty box into any lowered dry cells inside it
            int x0 = (std::max)(0, db.minX);
            int y0 = (std::max)(0, db.minY);
            int x1 = (std::min)(c.width - 1, db.maxX);
            int y1 = (std::min)(c.height - 1, db.maxY);

            // Seed queue with all dry cells inside dirty box that have at least one higher wet neighbor
            std::vector<std::pair<int, int>> queue;
            queue.reserve(static_cast<size_t>((x1 - x0 + 1) * (y1 - y0 + 1)));
            std::unordered_set<uint64_t> inQ;

            auto tryEnqueue = [&](int gx, int gy) {
                if (gx < x0 || gx > x1 || gy < y0 || gy > y1) return;
                uint64_t k = (static_cast<uint64_t>(static_cast<uint32_t>(gy)) << 16) | static_cast<uint32_t>(gx);
                if (inQ.insert(k).second) queue.push_back({ gx, gy });
            };

            for (int gy = y0; gy <= y1; ++gy) {
                for (int gx = x0; gx <= x1; ++gx) {
                    if (DecodeCellRelWater(lev, gx, gy) <= 0.001f) {
                        tryEnqueue(gx, gy);
                    }
                }
            }

            // Up to a few relaxation passes so digging a basin outward fills smoothly without runaway flood
            size_t head = 0;
            int safetyLimit = (x1 - x0 + 1) * (y1 - y0 + 1) * 2 + 64;
            while (head < queue.size() && safetyLimit-- > 0) {
                auto [gx, gy] = queue[head++];
                if (DecodeCellRelWater(lev, gx, gy) > 0.001f) continue;
                float gh = lev.getCell(gx, gy).height;

                float spillSum = 0.0f;
                int spillCount = 0;
                std::string spillGrp;

                auto sampleWetNeighbor = [&](int ciTarget, int nx, int ny) {
                    const auto& nc = chunks[ciTarget];
                    if (!nc.lev || nx < 0 || ny < 0 || nx >= nc.width || ny >= nc.height) return;
                    float nRel = DecodeCellRelWater(*nc.lev, nx, ny);
                    if (nRel <= 0.001f) return;
                    float nAbs = nc.lev->getCell(nx, ny).height + nRel;
                    if (nAbs > gh + 0.001f) {
                        spillSum += nAbs;
                        ++spillCount;
                        if (spillGrp.empty()) {
                            spillGrp = DecodeCellWaterGroup(*nc.lev, *assets, nx, ny);
                        }
                    }
                };

                for (int k = 0; k < 8; ++k) {
                    int nx = gx + kOff8[k][0];
                    int ny = gy + kOff8[k][1];
                    if (nx >= 0 && ny >= 0 && nx < c.width && ny < c.height) {
                        sampleWetNeighbor(ci, nx, ny);
                    }
                    else if (chunks.size() > 1) {
                        // Cross-map water spillage: sample adjacent loaded chunk across map boundary (#3)
                        float wx = c.baseX + nx * c.stepX;
                        float wz = c.baseZ + ny * c.stepZ;
                        for (int oci = 0; oci < static_cast<int>(chunks.size()); ++oci) {
                            if (oci == ci || !chunks[oci].lev) continue;
                            const auto& oc = chunks[oci];
                            float sx = (std::fabs(oc.stepX) > 1e-5f) ? oc.stepX : 1.0f;
                            float sz = (std::fabs(oc.stepZ) > 1e-5f) ? oc.stepZ : 1.0f;
                            int ox = static_cast<int>(std::llround((wx - oc.baseX) / sx));
                            int oz = static_cast<int>(std::llround((wz - oc.baseZ) / sz));
                            if (ox >= 0 && oz >= 0 && ox < oc.width && oz < oc.height) {
                                sampleWetNeighbor(oci, ox, oz);
                                break;
                            }
                        }
                    }
                }
                // If this cell sits on a map border, also check the coincident border cell on any adjacent loaded map (#3)
                if (spillCount == 0 && chunks.size() > 1 &&
                    (gx == 0 || gy == 0 || gx == c.width - 1 || gy == c.height - 1)) {
                    float wx = c.baseX + gx * c.stepX;
                    float wz = c.baseZ + gy * c.stepZ;
                    for (int oci = 0; oci < static_cast<int>(chunks.size()); ++oci) {
                        if (oci == ci || !chunks[oci].lev) continue;
                        const auto& oc = chunks[oci];
                        float sx = (std::fabs(oc.stepX) > 1e-5f) ? oc.stepX : 1.0f;
                        float sz = (std::fabs(oc.stepZ) > 1e-5f) ? oc.stepZ : 1.0f;
                        float fx = (wx - oc.baseX) / sx;
                        float fz = (wz - oc.baseZ) / sz;
                        int ox = static_cast<int>(std::llround(fx));
                        int oz = static_cast<int>(std::llround(fz));
                        if (ox >= 0 && oz >= 0 && ox < oc.width && oz < oc.height &&
                            std::fabs(fx - static_cast<float>(ox)) <= 0.05f &&
                            std::fabs(fz - static_cast<float>(oz)) <= 0.05f) {
                            sampleWetNeighbor(oci, ox, oz);
                        }
                    }
                }

                if (spillCount > 0 && !spillGrp.empty()) {
                    float avgAbs = spillSum / static_cast<float>(spillCount);
                    float newRel = avgAbs - gh;
                    // Only spill into dry cells that were genuinely lowered below the water plane (at least 2cm depth)
                    bool wasLowered = false;
                    auto itD = activeStrokeIndex_.find(CellKey(ci, gx, gy));
                    if (itD != activeStrokeIndex_.end() && itD->second < activeStroke_.size()) {
                        wasLowered = (gh < activeStroke_[itD->second].oldH - 0.005f);
                    }
                    if (wasLowered && newRel >= 0.02f) {
                        if (EncodeCellRelWater(renderer, *assets, ci, gx, gy, newRel, spillGrp)) {
                            db.themesDirty = true;
                            for (int k = 0; k < 8; ++k) {
                                int nx = gx + kOff8[k][0];
                                int ny = gy + kOff8[k][1];
                                if (nx >= x0 && nx <= x1 && ny >= y0 && ny <= y1 && DecodeCellRelWater(lev, nx, ny) <= 0.001f) {
                                    queue.push_back({ nx, ny });
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    void FlushDirtyBoxes(LandscapeRenderer& renderer, std::vector<DirtyBox>& dirtyBoxes, bool propagateWaterSpill = true) {
        if (propagateWaterSpill) {
            PropagateWaterSpillInDirtyBoxes(renderer, dirtyBoxes);
        }
        for (int ci = 0; ci < static_cast<int>(dirtyBoxes.size()); ++ci) {
            if (dirtyBoxes[ci].any) {
                renderer.RefreshChunkArea(ci, dirtyBoxes[ci].minX, dirtyBoxes[ci].minY, dirtyBoxes[ci].maxX, dirtyBoxes[ci].maxY);
                if (dirtyBoxes[ci].themesDirty) {
                    renderer.RefreshChunkThemes(ci);
                }
            }
        }
    }

    void ApplyStrokeDeltas(LandscapeRenderer& renderer, const StrokeRecord& stroke, bool useNew) {
        auto& chunks = renderer.GetChunks();
        std::vector<DirtyBox> dirty(chunks.size());
        for (const auto& d : stroke) {
            if (d.chunkIdx < 0 || d.chunkIdx >= static_cast<int>(chunks.size())) continue;
            auto& c = chunks[d.chunkIdx];
            if (!c.lev || d.gx < 0 || d.gy < 0 || d.gx >= c.width || d.gy >= c.height) continue;
            size_t idx = static_cast<size_t>(d.gy) * c.width + d.gx;
            auto& cell = c.lev->cells[idx];
            cell.height = useNew ? d.newH : d.oldH;
            if (d.themesChanged) {
                std::memcpy(cell.themes, useNew ? d.newThemes : d.oldThemes, 3);
                std::memcpy(cell.blends, useNew ? d.newBlends : d.oldBlends, 2);
                dirty[d.chunkIdx].themesDirty = true;
            }
            dirty[d.chunkIdx].Add(d.gx, d.gy);
        }
        FlushDirtyBoxes(renderer, dirty, false);
        renderer.RebuildWater();
        renderer.RebuildFlora();
    }

    void ApplyCurrentBrush(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& pos) {
        switch (tool) {
        case EHeightTool::PaintHeight:  ApplyPaintHeight(renderer, pos); break;
        case EHeightTool::ChangeHeight: ApplyChangeHeight(renderer, pos); break;
        case EHeightTool::Smooth:       ApplySmooth(renderer, pos); break;
        case EHeightTool::Noise:        ApplyNoise(renderer, pos); break;
        case EHeightTool::Erosion:      ApplyErosion(renderer, pos); break;
        case EHeightTool::Terrace:      ApplyTerrace(renderer, pos); break;
        case EHeightTool::Flatten:      ApplyFlatten(renderer, pos); break;
        case EHeightTool::Pinch:        ApplyPinch(renderer, pos); break;
        default: break;
        }
    }

public:
    // 7. Curved Height Spline Road / Ramp Grading (Full Undo/Redo)
    int ApplyHeightSpline(LandscapeRenderer& renderer) {
        if (heightSpline.Count() < 2) return 0;
        std::vector<SplineSample> samples;
        heightSpline.SampleUniform(0.5f, samples);
        if (samples.size() < 2) return 0;

        float totalRad = (std::max)(0.5f, splineWidth + splineFalloff);
        float minWX = 1e9f, maxWX = -1e9f, minWZ = 1e9f, maxWZ = -1e9f;
        for (const auto& s : samples) {
            minWX = (std::min)(minWX, s.pos.x - totalRad - 1.0f);
            maxWX = (std::max)(maxWX, s.pos.x + totalRad + 1.0f);
            minWZ = (std::min)(minWZ, s.pos.z - totalRad - 1.0f);
            maxWZ = (std::max)(maxWZ, s.pos.z + totalRad + 1.0f);
        }

        // Compute linear start->end grade if splineSmoothGrades is enabled
        float startY = samples.front().pos.y;
        float endY   = samples.back().pos.y;
        float totalLen = (std::max)(samples.back().distAlong, 1e-4f);

        BeginStroke();
        auto& chunks = renderer.GetChunks();
        std::vector<DirtyBox> dirty(chunks.size());
        int changed = 0;

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev) continue;
            int gx0 = std::clamp(static_cast<int>(std::floor((minWX - c.baseX) / c.stepX)), 0, c.width - 1);
            int gx1 = std::clamp(static_cast<int>(std::ceil((maxWX - c.baseX) / c.stepX)),  0, c.width - 1);
            int gy0 = std::clamp(static_cast<int>(std::floor((minWZ - c.baseZ) / c.stepZ)), 0, c.height - 1);
            int gy1 = std::clamp(static_cast<int>(std::ceil((maxWZ - c.baseZ) / c.stepZ)),  0, c.height - 1);

            for (int gy = gy0; gy <= gy1; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    float bestDistSq = totalRad * totalRad;
                    int bestIdx = -1;
                    for (int si = 0; si < static_cast<int>(samples.size()); ++si) {
                        float dx = wx - samples[si].pos.x;
                        float dz = wz - samples[si].pos.z;
                        float d2 = dx * dx + dz * dz;
                        if (d2 < bestDistSq) {
                            bestDistSq = d2;
                            bestIdx = si;
                        }
                    }
                    if (bestIdx < 0) continue;
                    float d = std::sqrt(bestDistSq);
                    float t = 1.0f;
                    if (d > splineWidth && splineFalloff > 1e-4f) {
                        float u = std::clamp((d - splineWidth) / splineFalloff, 0.0f, 1.0f);
                        t = 1.0f - (u * u * (3.0f - 2.0f * u));
                    }
                    float targetH = splineSmoothGrades
                        ? (startY + (endY - startY) * (samples[bestIdx].distAlong / totalLen))
                        : samples[bestIdx].pos.y;
                    float curH = c.lev->getCell(gx, gy).height;
                    float newH = curH + (targetH - curH) * t;
                    RecordAndSetCell(renderer, ci, gx, gy, newH, dirty);
                    ++changed;
                }
            }
        }
        FlushDirtyBoxes(renderer, dirty);
        EndStroke(renderer);
        return changed;
    }

private:

    // 8. Thermal + Hydraulic Erosion Brush
    void ApplyErosion(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& pos) {
        auto& chunks = renderer.GetChunks();
        std::vector<DirtyBox> dirty(chunks.size());
        float rad = (std::max)(1.0f, GetBrushRadius());
        float cx = std::round(pos.x);
        float cz = std::round(pos.z);
        static const int kOff8[8][2] = { {-1,-1},{0,-1},{1,-1},{-1,0},{1,0},{-1,1},{0,1},{1,1} };
        static const float kDist8[8] = { 1.4142f, 1.0f, 1.4142f, 1.0f, 1.0f, 1.4142f, 1.0f, 1.4142f };

        struct PendingDelta { int ci, gx, gy; float dh; };
        std::vector<PendingDelta> deltas;

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            const auto& c = chunks[ci];
            if (!c.lev) continue;
            int gx0 = std::clamp(static_cast<int>(std::floor((cx - rad - c.baseX) / c.stepX)), 0, c.width - 1);
            int gx1 = std::clamp(static_cast<int>(std::ceil((cx + rad - c.baseX) / c.stepX)),  0, c.width - 1);
            int gy0 = std::clamp(static_cast<int>(std::floor((cz - rad - c.baseZ) / c.stepZ)), 0, c.height - 1);
            int gy1 = std::clamp(static_cast<int>(std::ceil((cz + rad - c.baseZ) / c.stepZ)),  0, c.height - 1);

            for (int gy = gy0; gy <= gy1; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    float nd = ComputeBrushNormDist(wx - cx, wz - cz, rad, brushShape);
                    if (nd > 1.0f) continue;
                    float falloff = 1.0f - nd * nd;
                    float h = c.lev->getCell(gx, gy).height;

                    // Thermal talus slippage + hydraulic steepest-descent gully carving
                    float maxDiff = 0.0f;
                    int steepK = -1;
                    float totalExcess = 0.0f;
                    float excess[8] = {};
                    for (int k = 0; k < 8; ++k) {
                        int nx = gx + kOff8[k][0], ny = gy + kOff8[k][1];
                        if (nx < 0 || ny < 0 || nx >= c.width || ny >= c.height) continue;
                        float nh = c.lev->getCell(nx, ny).height;
                        float diff = (h - nh) / kDist8[k];
                        if (diff > maxDiff) { maxDiff = diff; steepK = k; }
                        if (diff > erosionTalus) {
                            excess[k] = diff - erosionTalus;
                            totalExcess += excess[k];
                        }
                    }

                    float rate = erosionStrength * falloff * (0.15f + 0.55f * GetWeightedOpacity());
                    if (totalExcess > 1e-4f) {
                        float moveAmt = (std::min)(maxDiff * 0.5f, totalExcess * 0.25f) * rate * (1.0f - erosionHydraulic * 0.5f);
                        deltas.push_back({ ci, gx, gy, -moveAmt });
                        for (int k = 0; k < 8; ++k) {
                            if (excess[k] > 0.0f) {
                                deltas.push_back({ ci, gx + kOff8[k][0], gy + kOff8[k][1], moveAmt * (excess[k] / totalExcess) });
                            }
                        }
                    }
                    if (erosionHydraulic > 0.01f && steepK >= 0 && maxDiff > 0.08f) {
                        // Hydraulic channel cut: carve slightly more along steepest path, deposit less downslope
                        float carve = maxDiff * 0.22f * erosionHydraulic * rate;
                        deltas.push_back({ ci, gx, gy, -carve });
                        deltas.push_back({ ci, gx + kOff8[steepK][0], gy + kOff8[steepK][1], carve * 0.55f });
                    }
                }
            }
        }

        // Accumulate per-cell deltas before writing
        std::unordered_map<uint64_t, float> acc;
        for (const auto& d : deltas) {
            acc[CellKey(d.ci, d.gx, d.gy)] += d.dh;
        }
        for (const auto& kv : acc) {
            int ci = static_cast<int>(kv.first >> 32);
            int gy = static_cast<int>((kv.first >> 16) & 0xFFFFu);
            int gx = static_cast<int>(kv.first & 0xFFFFu);
            if (ci < 0 || ci >= static_cast<int>(chunks.size()) || !chunks[ci].lev) continue;
            auto& c = chunks[ci];
            if (gx < 0 || gy < 0 || gx >= c.width || gy >= c.height) continue;
            float newH = (std::max)(0.0f, c.lev->getCell(gx, gy).height + kv.second);
            RecordAndSetCell(renderer, ci, gx, gy, newH, dirty);
        }
        FlushDirtyBoxes(renderer, dirty);
        bool anyWater = false;
        for (const auto& d : dirty) if (d.themesDirty) { anyWater = true; break; }
        if (anyWater) renderer.RebuildWater();
    }

    // 9. Terrace (Step-Ledge) Brush
    void ApplyTerrace(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& pos) {
        auto& chunks = renderer.GetChunks();
        std::vector<DirtyBox> dirty(chunks.size());
        float rad = GetBrushRadius();
        float cx = std::round(pos.x);
        float cz = std::round(pos.z);
        float stepH = (std::max)(0.25f, terraceStepHeight);
        float strength = (0.1f + 0.85f * GetWeightedOpacity()) * std::clamp(terraceSharpness, 0.05f, 1.0f);

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev) continue;
            int gx0 = std::clamp(static_cast<int>(std::floor((cx - rad - 1.0f - c.baseX) / c.stepX)), 0, c.width - 1);
            int gx1 = std::clamp(static_cast<int>(std::ceil((cx + rad + 1.0f - c.baseX) / c.stepX)),  0, c.width - 1);
            int gy0 = std::clamp(static_cast<int>(std::floor((cz - rad - 1.0f - c.baseZ) / c.stepZ)), 0, c.height - 1);
            int gy1 = std::clamp(static_cast<int>(std::ceil((cz + rad + 1.0f - c.baseZ) / c.stepZ)),  0, c.height - 1);
            for (int gy = gy0; gy <= gy1; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    float nd = ComputeBrushNormDist(wx - cx, wz - cz, rad, brushShape);
                    if (nd > 1.0f) continue;
                    float falloff = 1.0f - nd * nd;
                    float curH = c.lev->getCell(gx, gy).height;
                    float snappedH = std::round(curH / stepH) * stepH;
                    float newH = curH + (snappedH - curH) * strength * falloff;
                    RecordAndSetCell(renderer, ci, gx, gy, newH, dirty);
                }
            }
        }
        FlushDirtyBoxes(renderer, dirty);
        bool anyWater = false;
        for (const auto& d : dirty) if (d.themesDirty) { anyWater = true; break; }
        if (anyWater) renderer.RebuildWater();
    }

    // 10. Flatten (Level to altitude sampled on mouse-down)
    void ApplyFlatten(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& pos) {
        auto& chunks = renderer.GetChunks();
        std::vector<DirtyBox> dirty(chunks.size());
        float rad = GetBrushRadius();
        float op = (std::max)(0.05f, GetWeightedOpacity());
        float cx = std::round(pos.x);
        float cz = std::round(pos.z);

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev) continue;
            int gx0 = std::clamp(static_cast<int>(std::floor((cx - rad - 1.0f - c.baseX) / c.stepX)), 0, c.width - 1);
            int gx1 = std::clamp(static_cast<int>(std::ceil((cx + rad + 1.0f - c.baseX) / c.stepX)),  0, c.width - 1);
            int gy0 = std::clamp(static_cast<int>(std::floor((cz - rad - 1.0f - c.baseZ) / c.stepZ)), 0, c.height - 1);
            int gy1 = std::clamp(static_cast<int>(std::ceil((cz + rad + 1.0f - c.baseZ) / c.stepZ)),  0, c.height - 1);
            for (int gy = gy0; gy <= gy1; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    float nd = ComputeBrushNormDist(wx - cx, wz - cz, rad, brushShape);
                    if (nd > 1.0f) continue;
                    float falloff = 1.0f - nd * nd;
                    float curH = c.lev->getCell(gx, gy).height;
                    float newH = curH + (flattenTargetH - curH) * op * falloff;
                    RecordAndSetCell(renderer, ci, gx, gy, newH, dirty);
                }
            }
        }
        FlushDirtyBoxes(renderer, dirty);
        bool anyWater = false;
        for (const auto& d : dirty) if (d.themesDirty) { anyWater = true; break; }
        if (anyWater) renderer.RebuildWater();
    }

    // 11. Pinch / Ridge Sharpener Brush
    void ApplyPinch(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& pos) {
        auto& chunks = renderer.GetChunks();
        std::vector<DirtyBox> dirty(chunks.size());
        float rad = (std::max)(1.0f, GetBrushRadius());
        float cx = std::round(pos.x);
        float cz = std::round(pos.z);
        float strength = pinchStrength * (0.12f + 0.55f * GetWeightedOpacity()) * (pinchInvert ? -1.0f : 1.0f);
        static const int kOff4[4][2] = { {-1,0},{1,0},{0,-1},{0,1} };

        struct PendingVal { int ci, gx, gy; float h; };
        std::vector<PendingVal> out;

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            const auto& c = chunks[ci];
            if (!c.lev) continue;
            int gx0 = std::clamp(static_cast<int>(std::floor((cx - rad - c.baseX) / c.stepX)), 0, c.width - 1);
            int gx1 = std::clamp(static_cast<int>(std::ceil((cx + rad - c.baseX) / c.stepX)),  0, c.width - 1);
            int gy0 = std::clamp(static_cast<int>(std::floor((cz - rad - c.baseZ) / c.stepZ)), 0, c.height - 1);
            int gy1 = std::clamp(static_cast<int>(std::ceil((cz + rad - c.baseZ) / c.stepZ)),  0, c.height - 1);
            for (int gy = gy0; gy <= gy1; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    float nd = ComputeBrushNormDist(wx - cx, wz - cz, rad, brushShape);
                    if (nd > 1.0f) continue;
                    float falloff = 1.0f - nd * nd;
                    float curH = c.lev->getCell(gx, gy).height;
                    float sum = 0.0f; int cnt = 0;
                    for (int k = 0; k < 4; ++k) {
                        int nx = gx + kOff4[k][0], ny = gy + kOff4[k][1];
                        if (nx >= 0 && ny >= 0 && nx < c.width && ny < c.height) {
                            sum += c.lev->getCell(nx, ny).height;
                            ++cnt;
                        }
                    }
                    if (cnt == 0) continue;
                    float avg = sum / static_cast<float>(cnt);
                    // Amplify deviation from local average to sharpen ridges & creases
                    float newH = (std::max)(0.0f, curH + (curH - avg) * strength * falloff);
                    out.push_back({ ci, gx, gy, newH });
                }
            }
        }
        for (const auto& pv : out) {
            RecordAndSetCell(renderer, pv.ci, pv.gx, pv.gy, pv.h, dirty);
        }
        FlushDirtyBoxes(renderer, dirty);
        bool anyWater = false;
        for (const auto& d : dirty) if (d.themesDirty) { anyWater = true; break; }
        if (anyWater) renderer.RebuildWater();
    }

    // 1. Paint Height (exact FableWin EditPlacePenUndoable)
    void ApplyPaintHeight(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& pos) {
        auto& chunks = renderer.GetChunks();
        std::vector<DirtyBox> dirty(chunks.size());
        float rad = GetBrushRadius();
        float op = (std::max)(0.01f, GetWeightedOpacity());
        float cx = std::round(pos.x);
        float cz = std::round(pos.z);

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev) continue;
            int gx0 = std::clamp(static_cast<int>(std::floor((cx - rad - 1.0f - c.baseX) / c.stepX)), 0, c.width - 1);
            int gx1 = std::clamp(static_cast<int>(std::ceil((cx + rad + 1.0f - c.baseX) / c.stepX)),  0, c.width - 1);
            int gy0 = std::clamp(static_cast<int>(std::floor((cz - rad - 1.0f - c.baseZ) / c.stepZ)), 0, c.height - 1);
            int gy1 = std::clamp(static_cast<int>(std::ceil((cz + rad + 1.0f - c.baseZ) / c.stepZ)),  0, c.height - 1);
            for (int gy = gy0; gy <= gy1; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    if (ComputeBrushNormDist(wx - cx, wz - cz, rad + 0.5f, brushShape) < 1.0f) {
                        float curH = c.lev->getCell(gx, gy).height;
                        float newH = curH + (paintHeight - curH) * op;
                        if (curH < paintHeight) newH = (std::min)(newH, paintHeight);
                        else newH = (std::max)(newH, paintHeight);
                        RecordAndSetCell(renderer, ci, gx, gy, newH, dirty);
                    }
                }
            }
        }
        FlushDirtyBoxes(renderer, dirty);
        bool anyWater = false;
        for (const auto& d : dirty) if (d.themesDirty) { anyWater = true; break; }
        if (anyWater) renderer.RebuildWater();
    }

    // 2. Change Height (exact FableWin EditChangeHeightPenUndoable: once per vertex per stroke!)
    void ApplyChangeHeight(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& pos) {
        auto& chunks = renderer.GetChunks();
        std::vector<DirtyBox> dirty(chunks.size());
        float rad = GetBrushRadius();
        float cx = std::round(pos.x);
        float cz = std::round(pos.z);

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev) continue;
            int gx0 = std::clamp(static_cast<int>(std::floor((cx - rad - 1.0f - c.baseX) / c.stepX)), 0, c.width - 1);
            int gx1 = std::clamp(static_cast<int>(std::ceil((cx + rad + 1.0f - c.baseX) / c.stepX)),  0, c.width - 1);
            int gy0 = std::clamp(static_cast<int>(std::floor((cz - rad - 1.0f - c.baseZ) / c.stepZ)), 0, c.height - 1);
            int gy1 = std::clamp(static_cast<int>(std::ceil((cz + rad + 1.0f - c.baseZ) / c.stepZ)),  0, c.height - 1);
            for (int gy = gy0; gy <= gy1; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    if (ComputeBrushNormDist(wx - cx, wz - cz, rad + 0.5f, brushShape) < 1.0f) {
                        uint64_t key = CellKey(ci, gx, gy);
                        if (alteredInStroke_.insert(key).second) {
                            float curH = c.lev->getCell(gx, gy).height;
                            RecordAndSetCell(renderer, ci, gx, gy, curH + changeHeight, dirty);
                        }
                    }
                }
            }
        }
        FlushDirtyBoxes(renderer, dirty);
        bool anyWater = false;
        for (const auto& d : dirty) if (d.themesDirty) { anyWater = true; break; }
        if (anyWater) renderer.RebuildWater();
    }

    // 3. Smooth / Smear (exact FableWin EditSmoothPenUndoable + GetFilteredHeight)
    void ApplySmooth(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& pos) {
        auto& chunks = renderer.GetChunks();
        std::vector<DirtyBox> dirty(chunks.size());
        float rad = (std::max)(1.0f, GetBrushRadius());
        float cx = std::round(pos.x);
        float cz = std::round(pos.z);
        float threshSq = smearSlopeThreshold * smearSlopeThreshold;
        float smoothPct = std::clamp(smearSmoothness, 0.0f, 1.0f);

        struct PendingVal { int ci, gx, gy; float h; };
        std::vector<PendingVal> filtered;

        static const int kOff8[8][2] = { {-1,-1},{0,-1},{1,-1},{-1,0},{1,0},{-1,1},{0,1},{1,1} };

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            const auto& c = chunks[ci];
            if (!c.lev) continue;
            int gx0 = std::clamp(static_cast<int>(std::floor((cx - rad - c.baseX) / c.stepX)), 0, c.width - 1);
            int gx1 = std::clamp(static_cast<int>(std::ceil((cx + rad - c.baseX) / c.stepX)),  0, c.width - 1);
            int gy0 = std::clamp(static_cast<int>(std::floor((cz - rad - c.baseZ) / c.stepZ)), 0, c.height - 1);
            int gy1 = std::clamp(static_cast<int>(std::ceil((cz + rad - c.baseZ) / c.stepZ)),  0, c.height - 1);

            for (int gy = gy0; gy <= gy1; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    if (ComputeBrushNormDist(wx - cx, wz - cz, rad, brushShape) >= 1.0f) continue;

                    float centreH = c.lev->getCell(gx, gy).height;
                    float sum = 0.0f, minH = 1e30f, maxH = -1e30f;
                    int cnt = 0;
                    for (int k = 0; k < 8; ++k) {
                        int nx = gx + kOff8[k][0];
                        int ny = gy + kOff8[k][1];
                        float nh = 0.0f;
                        if (nx >= 0 && ny >= 0 && nx < c.width && ny < c.height) {
                            nh = c.lev->getCell(nx, ny).height;
                        }
                        else if (!renderer.SampleTerrainHeight(c.baseX + nx * c.stepX, c.baseZ + ny * c.stepZ, nh)) {
                            continue;
                        }
                        sum += nh;
                        minH = (std::min)(minH, nh);
                        maxH = (std::max)(maxH, nh);
                        cnt++;
                    }
                    if (cnt == 0) continue;
                    float avg = sum / static_cast<float>(cnt);
                    float span = maxH - minH;
                    float err = (span > 1e-5f) ? (std::fabs(centreH - avg) / span) : 0.0f;
                    if (err > threshSq) {
                        float newH = centreH * (1.0f - smoothPct) + avg * smoothPct;
                        filtered.push_back({ ci, gx, gy, newH });
                    }
                }
            }
        }

        for (const auto& pv : filtered) {
            RecordAndSetCell(renderer, pv.ci, pv.gx, pv.gy, pv.h, dirty);
        }
        FlushDirtyBoxes(renderer, dirty);
        bool anyWater = false;
        for (const auto& d : dirty) if (d.themesDirty) { anyWater = true; break; }
        if (anyWater) renderer.RebuildWater();
    }

    // 4. Draw Paths (exact FableWin EditDrawPathPenUndoable)
    void ApplyDrawPath(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& startP, const DirectX::XMFLOAT3& endP) {
        auto& chunks = renderer.GetChunks();
        std::vector<DirtyBox> dirty(chunks.size());
        float rad = GetBrushRadius();
        float radSq = rad * rad;

        float segX = endP.x - startP.x;
        float segZ = endP.z - startP.z;
        float segLenSq = segX * segX + segZ * segZ;
        if (segLenSq < 1e-4f) return;
        float hDiff = endP.y - startP.y;

        float minWX = (std::min)(startP.x, endP.x) - rad - 1.0f;
        float maxWX = (std::max)(startP.x, endP.x) + rad + 1.0f;
        float minWZ = (std::min)(startP.z, endP.z) - rad - 1.0f;
        float maxWZ = (std::max)(startP.z, endP.z) + rad + 1.0f;

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev) continue;
            int gx0 = std::clamp(static_cast<int>(std::floor((minWX - c.baseX) / c.stepX)), 0, c.width - 1);
            int gx1 = std::clamp(static_cast<int>(std::ceil((maxWX - c.baseX) / c.stepX)),  0, c.width - 1);
            int gy0 = std::clamp(static_cast<int>(std::floor((minWZ - c.baseZ) / c.stepZ)), 0, c.height - 1);
            int gy1 = std::clamp(static_cast<int>(std::ceil((maxWZ - c.baseZ) / c.stepZ)),  0, c.height - 1);
            for (int gy = gy0; gy <= gy1; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    float t = ((wx - startP.x) * segX + (wz - startP.z) * segZ) / segLenSq;
                    if (t < 0.0f || t > 1.0f) continue;
                    float projX = startP.x + segX * t;
                    float projZ = startP.z + segZ * t;
                    float dSq = (wx - projX) * (wx - projX) + (wz - projZ) * (wz - projZ);
                    if (dSq <= radSq) {
                        float newH = startP.y + t * hDiff;
                        RecordAndSetCell(renderer, ci, gx, gy, newH, dirty);
                    }
                }
            }
        }
        FlushDirtyBoxes(renderer, dirty);
        bool anyWater = false;
        for (const auto& d : dirty) if (d.themesDirty) { anyWater = true; break; }
        if (anyWater) renderer.RebuildWater();
    }

    // 5. Noise (exact FableWin EditGenerateNoisePenUndoable: zero-sum paired height noise)
    void ApplyNoise(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& pos) {
        auto& chunks = renderer.GetChunks();
        std::vector<DirtyBox> dirty(chunks.size());
        float rad = (std::max)(1.0f, GetBrushRadius());
        float radSq = rad * rad;
        float cx = std::round(pos.x);
        float cz = std::round(pos.z);

        struct Cand { int ci, gx, gy; };
        std::vector<Cand> cands;
        float totalH = 0.0f;
        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            const auto& c = chunks[ci];
            if (!c.lev) continue;
            int gx0 = std::clamp(static_cast<int>(std::floor((cx - rad - c.baseX) / c.stepX)), 0, c.width - 1);
            int gx1 = std::clamp(static_cast<int>(std::ceil((cx + rad - c.baseX) / c.stepX)),  0, c.width - 1);
            int gy0 = std::clamp(static_cast<int>(std::floor((cz - rad - c.baseZ) / c.stepZ)), 0, c.height - 1);
            int gy1 = std::clamp(static_cast<int>(std::ceil((cz + rad - c.baseZ) / c.stepZ)),  0, c.height - 1);
            for (int gy = gy0; gy <= gy1; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    if (ComputeBrushNormDist(wx - cx, wz - cz, rad, brushShape) <= 1.0f) {
                        totalH += c.lev->getCell(gx, gy).height;
                        cands.push_back({ ci, gx, gy });
                    }
                }
            }
        }
        if (cands.empty() || totalH / static_cast<float>(cands.size()) <= 0.01f) return;

        auto nextRng = [&]() -> uint32_t {
            rngState_ = rngState_ * 1664525u + 1013904223u;
            return rngState_;
        };
        auto rand01 = [&]() -> float {
            return static_cast<float>((nextRng() >> 8) & 0xFFFFFFu) / 16777216.0f;
        };

        size_t numPts = (nextRng() % (cands.size() + 1)) + 1;
        if (numPts & 1u) numPts++;
        float delta = rand01() * (noiseMagnifier * 0.05f) + 0.01f;
        for (size_t k = 0; k < numPts; ++k) {
            const auto& cd = cands[nextRng() % cands.size()];
            float oldH = chunks[cd.ci].lev->getCell(cd.gx, cd.gy).height;
            float newH = oldH + delta;
            if (newH < 0.0f) {
                delta = -newH;
                newH = 0.0f;
            }
            RecordAndSetCell(renderer, cd.ci, cd.gx, cd.gy, newH, dirty);
            delta = -delta;
        }
        FlushDirtyBoxes(renderer, dirty);
        bool anyWater = false;
        for (const auto& d : dirty) if (d.themesDirty) { anyWater = true; break; }
        if (anyWater) renderer.RebuildWater();
    }

    // 6. +/- Key Height Alteration (exact FableWin EditPlaceHeightAlterationUndoable)
    void ApplyHeightAlteration(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& pos, bool addition) {
        auto& chunks = renderer.GetChunks();
        std::vector<DirtyBox> dirty(chunks.size());
        float rad = GetBrushRadius();
        float step = (std::max)(0.02f, GetWeightedOpacity()) * (addition ? 1.0f : -1.0f);
        float cx = std::round(pos.x);
        float cz = std::round(pos.z);

        for (int ci = 0; ci < static_cast<int>(chunks.size()); ++ci) {
            auto& c = chunks[ci];
            if (!c.lev) continue;
            int gx0 = std::clamp(static_cast<int>(std::floor((cx - rad - c.baseX) / c.stepX)), 0, c.width - 1);
            int gx1 = std::clamp(static_cast<int>(std::ceil((cx + rad - c.baseX) / c.stepX)),  0, c.width - 1);
            int gy0 = std::clamp(static_cast<int>(std::floor((cz - rad - c.baseZ) / c.stepZ)), 0, c.height - 1);
            int gy1 = std::clamp(static_cast<int>(std::ceil((cz + rad - c.baseZ) / c.stepZ)),  0, c.height - 1);
            for (int gy = gy0; gy <= gy1; ++gy) {
                float wz = c.baseZ + gy * c.stepZ;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    float wx = c.baseX + gx * c.stepX;
                    if (std::hypot(wx - cx, wz - cz) <= rad + 0.001f) {
                        float curH = c.lev->getCell(gx, gy).height;
                        RecordAndSetCell(renderer, ci, gx, gy, curH + step, dirty);
                    }
                }
            }
        }
        FlushDirtyBoxes(renderer, dirty);
        bool anyWater = false;
        for (const auto& d : dirty) if (d.themesDirty) { anyWater = true; break; }
        if (anyWater) renderer.RebuildWater();
    }

    static void BuildPickRay(
        const ImVec2& mousePos,
        const ImVec2& canvasPos,
        const ImVec2& canvasSize,
        const DirectX::XMMATRIX& view,
        const DirectX::XMMATRIX& proj,
        DirectX::XMFLOAT3& outOrigin,
        DirectX::XMFLOAT3& outDir)
    {
        float nx = ((mousePos.x - canvasPos.x) / canvasSize.x) * 2.0f - 1.0f;
        float ny = 1.0f - ((mousePos.y - canvasPos.y) / canvasSize.y) * 2.0f;
        DirectX::XMMATRIX invVP = DirectX::XMMatrixInverse(nullptr, DirectX::XMMatrixMultiply(view, proj));
        DirectX::XMVECTOR pNear = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(nx, ny, 0.0f, 1.0f), invVP);
        DirectX::XMVECTOR pFar  = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(nx, ny, 1.0f, 1.0f), invVP);
        DirectX::XMVECTOR dir = DirectX::XMVector3Normalize(DirectX::XMVectorSubtract(pFar, pNear));
        DirectX::XMStoreFloat3(&outOrigin, pNear);
        DirectX::XMStoreFloat3(&outDir, dir);
    }

    std::vector<StrokeRecord> undoStack_;
    std::vector<StrokeRecord> redoStack_;
    StrokeRecord activeStroke_;
    std::unordered_map<uint64_t, size_t> activeStrokeIndex_;
    std::unordered_set<uint64_t> alteredInStroke_;
    bool keyAltering_ = false;
    uint32_t rngState_ = 0x5EED1234u;
    ID3D11Texture2D* importPreviewTex_ = nullptr;
    ID3D11ShaderResourceView* importPreviewSRV_ = nullptr;
};

} // namespace WorldEditor
