#pragma once
#include <vector>
#include <cmath>
#include <algorithm>
#include <string>
#include <directxmath.h>
#include "../Utilities/ImGUI/imgui.h"
#include "LandscapeRenderer.h"

namespace WorldEditor {

// Shared brush shape for Height Mode, Theme Mode, and Survey Mode
enum class EBrushShape : int {
    Circle = 0,
    Square = 1,
    Diamond = 2,
    Semicircle = 3,
    Triangle = 4,
    Ellipse = 5,
    NoiseScatter = 6,
    NoiseSponge = 7,   // Noisy pattern with Swiss-cheese holes
    NoiseCracks = 8    // Organic cellular/veined noise pattern
};

static inline float BrushHash2D(int ix, int iz) {
    uint32_t h = static_cast<uint32_t>(ix) * 374761393u + static_cast<uint32_t>(iz) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= (h >> 16);
    return static_cast<float>(h & 0xFFFFu) / 65535.0f;
}

static inline float BrushSmoothNoise(float x, float z) {
    int ix = static_cast<int>(std::floor(x));
    int iz = static_cast<int>(std::floor(z));
    float fx = x - static_cast<float>(ix);
    float fz = z - static_cast<float>(iz);
    fx = fx * fx * (3.0f - 2.0f * fx);
    fz = fz * fz * (3.0f - 2.0f * fz);
    float a = BrushHash2D(ix, iz);
    float b = BrushHash2D(ix + 1, iz);
    float c = BrushHash2D(ix, iz + 1);
    float d = BrushHash2D(ix + 1, iz + 1);
    return (a * (1.0f - fx) + b * fx) * (1.0f - fz) + (c * (1.0f - fx) + d * fx) * fz;
}

inline const char* BrushShapeName(EBrushShape s) {
    switch (s) {
    case EBrushShape::Circle:       return "Circle";
    case EBrushShape::Square:       return "Square";
    case EBrushShape::Diamond:      return "Diamond";
    case EBrushShape::Semicircle:   return "Semicircle";
    case EBrushShape::Triangle:     return "Triangle";
    case EBrushShape::Ellipse:      return "Ellipse";
    case EBrushShape::NoiseScatter: return "Noise (Scatter)";
    case EBrushShape::NoiseSponge:  return "Noise (Holes)";
    case EBrushShape::NoiseCracks:  return "Noise (Veins)";
    default:                        return "Circle";
    }
}

// Returns normalized radial distance [0..1] inside brush, or > 1.0f if outside
inline float ComputeBrushNormDist(float dx, float dz, float radius, EBrushShape shape) {
    if (radius <= 1e-5f) return 2.0f;
    float nx = dx / radius;
    float nz = dz / radius;
    float ax = std::fabs(nx);
    float az = std::fabs(nz);
    switch (shape) {
    case EBrushShape::Square:
        return (std::max)(ax, az);
    case EBrushShape::Diamond:
        return ax + az;
    case EBrushShape::Semicircle:
        if (nz < 0.0f) return 2.0f;
        return std::sqrt(nx * nx + nz * nz);
    case EBrushShape::Triangle: {
        if (nz < -0.65f || nz > 1.0f) return 2.0f;
        float halfW = (1.0f - nz) * (1.0f / 1.65f) * 1.12f;
        if (halfW <= 1e-4f || ax > halfW) return 2.0f;
        float edgeDist = (std::max)(ax / halfW, (nz < 0.0f) ? (-nz / 0.65f) : nz);
        return std::clamp(edgeDist, 0.0f, 1.0f);
    }
    case EBrushShape::Ellipse: {
        float ex = nx;
        float ez = nz / 0.55f;
        return std::sqrt(ex * ex + ez * ez);
    }
    case EBrushShape::NoiseScatter: {
        float r = std::sqrt(nx * nx + nz * nz);
        if (r > 1.0f) return 2.0f;
        float n = BrushSmoothNoise(nx * 4.5f + 13.7f, nz * 4.5f + 7.3f);
        if (n < 0.42f + r * 0.28f) return 2.0f;
        return r;
    }
    case EBrushShape::NoiseSponge: {
        float r = std::sqrt(nx * nx + nz * nz);
        if (r > 1.0f) return 2.0f;
        float holes = BrushSmoothNoise(nx * 3.8f + 3.1f, nz * 3.8f + 19.4f);
        float fine  = BrushSmoothNoise(nx * 8.0f + 11.2f, nz * 8.0f + 5.7f);
        if (holes > 0.62f || (holes < 0.26f && fine > 0.55f)) return 2.0f;
        return r;
    }
    case EBrushShape::NoiseCracks: {
        float r = std::sqrt(nx * nx + nz * nz);
        if (r > 1.0f) return 2.0f;
        float n = BrushSmoothNoise(nx * 4.2f + 21.0f, nz * 4.2f + 31.0f);
        float ridge = 1.0f - std::fabs(n * 2.0f - 1.0f);
        if (ridge < 0.52f + r * 0.18f) return 2.0f;
        return r;
    }
    case EBrushShape::Circle:
    default:
        return std::sqrt(nx * nx + nz * nz);
    }
}

// Draws a terrain-conformed Circle, Square, or Diamond brush outline in 3D
inline void DrawBrushShapeOnTerrain(
    const LandscapeRenderer& renderer,
    ImDrawList* dl,
    const ImVec2& canvasPos,
    const ImVec2& canvasSize,
    const DirectX::XMFLOAT3& center,
    float radius,
    EBrushShape shape,
    ImU32 col,
    float thick = 2.0f)
{
    auto project = [&](const DirectX::XMFLOAT3& p, ImVec2& out) -> bool {
        return renderer.ProjectWorldToScreen(p, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, out.x, out.y);
    };
    auto drawPoly = [&](const std::vector<DirectX::XMFLOAT2>& pts2D) {
        if (pts2D.size() < 2) return;
        ImVec2 prev = {}, first = {};
        bool hasPrev = false, hasFirst = false;
        for (size_t i = 0; i < pts2D.size(); ++i) {
            float wx = pts2D[i].x;
            float wz = pts2D[i].y;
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

    std::vector<DirectX::XMFLOAT2> pts;
    if (shape == EBrushShape::Circle || shape == EBrushShape::NoiseScatter ||
        shape == EBrushShape::NoiseSponge || shape == EBrushShape::NoiseCracks) {
        const int segs = 40;
        pts.reserve(segs);
        for (int i = 0; i < segs; ++i) {
            float a = (static_cast<float>(i) / static_cast<float>(segs)) * 6.2831853f;
            float rMod = 1.0f;
            if (shape == EBrushShape::NoiseScatter) rMod = 0.88f + 0.16f * std::sin(a * 7.0f);
            else if (shape == EBrushShape::NoiseCracks) rMod = 0.90f + 0.14f * std::cos(a * 5.0f);
            pts.push_back({ center.x + std::cos(a) * radius * rMod, center.z + std::sin(a) * radius * rMod });
        }
        drawPoly(pts);
        if (shape == EBrushShape::NoiseSponge && radius > 1.0f) {
            static const float kHoles[3][3] = { { 0.35f, 0.20f, 0.22f }, { -0.32f, -0.18f, 0.20f }, { 0.05f, -0.42f, 0.16f } };
            for (int hi = 0; hi < 3; ++hi) {
                std::vector<DirectX::XMFLOAT2> hpts;
                for (int i = 0; i < 16; ++i) {
                    float a = (static_cast<float>(i) / 16.0f) * 6.2831853f;
                    hpts.push_back({
                        center.x + (kHoles[hi][0] + std::cos(a) * kHoles[hi][2]) * radius,
                        center.z + (kHoles[hi][1] + std::sin(a) * kHoles[hi][2]) * radius
                    });
                }
                drawPoly(hpts);
            }
        }
        return;
    }
    else if (shape == EBrushShape::Ellipse) {
        const int segs = 40;
        pts.reserve(segs);
        for (int i = 0; i < segs; ++i) {
            float a = (static_cast<float>(i) / static_cast<float>(segs)) * 6.2831853f;
            pts.push_back({ center.x + std::cos(a) * radius, center.z + std::sin(a) * radius * 0.55f });
        }
    }
    else if (shape == EBrushShape::Semicircle) {
        const int segs = 24;
        for (int i = 0; i <= segs; ++i) {
            float a = (static_cast<float>(i) / static_cast<float>(segs)) * 3.14159265f;
            pts.push_back({ center.x + std::cos(a) * radius, center.z + std::sin(a) * radius });
        }
        for (int i = 1; i < 8; ++i) {
            float t = static_cast<float>(i) / 8.0f;
            pts.push_back({ center.x - radius + 2.0f * radius * t, center.z });
        }
    }
    else if (shape == EBrushShape::Triangle) {
        DirectX::XMFLOAT2 tri[3] = {
            { center.x, center.z + radius },
            { center.x + radius * 1.12f, center.z - radius * 0.65f },
            { center.x - radius * 1.12f, center.z - radius * 0.65f }
        };
        const int sub = 10;
        for (int e = 0; e < 3; ++e) {
            const auto& a = tri[e];
            const auto& b = tri[(e + 1) % 3];
            for (int k = 0; k < sub; ++k) {
                float t = static_cast<float>(k) / static_cast<float>(sub);
                pts.push_back({ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t });
            }
        }
    }
    else {
        DirectX::XMFLOAT2 corners[4];
        if (shape == EBrushShape::Square) {
            corners[0] = { center.x - radius, center.z - radius };
            corners[1] = { center.x + radius, center.z - radius };
            corners[2] = { center.x + radius, center.z + radius };
            corners[3] = { center.x - radius, center.z + radius };
        }
        else { // Diamond
            corners[0] = { center.x, center.z - radius };
            corners[1] = { center.x + radius, center.z };
            corners[2] = { center.x, center.z + radius };
            corners[3] = { center.x - radius, center.z };
        }
        const int sub = 8;
        pts.reserve(4 * sub);
        for (int e = 0; e < 4; ++e) {
            const auto& a = corners[e];
            const auto& b = corners[(e + 1) & 3];
            for (int k = 0; k < sub; ++k) {
                float t = static_cast<float>(k) / static_cast<float>(sub);
                pts.push_back({ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t });
            }
        }
    }
    drawPoly(pts);
}

// Unified 3D Terrain Spline (shared by Height Mode, Theme Mode, and Thing Mode)
struct SplineSamplePoint {
    DirectX::XMFLOAT3 pos = { 0, 0, 0 };
    DirectX::XMFLOAT3 tangent = { 0, 0, 1 };
    float yawRad = 0.0f;
    float distAlong = 0.0f;
};
using SplineSample = SplineSamplePoint;

class WorldSplinePath {
public:
    std::vector<DirectX::XMFLOAT3> points;
    bool closedLoop = false;
    int draggingIdx = -1;
    int hoveredIdx = -1;
    ImVec2 rmbDownPos = { 0, 0 };

    int Count() const { return static_cast<int>(points.size()); }

    void Clear() {
        points.clear();
        draggingIdx = -1;
        hoveredIdx = -1;
    }

    static DirectX::XMFLOAT3 EvalCatmullRom(
        const DirectX::XMFLOAT3& p0, const DirectX::XMFLOAT3& p1,
        const DirectX::XMFLOAT3& p2, const DirectX::XMFLOAT3& p3, float u)
    {
        float u2 = u * u;
        float u3 = u2 * u;
        auto cr = [&](float a, float b, float c, float d) -> float {
            return 0.5f * ((2.0f * b) +
                           (-a + c) * u +
                           (2.0f * a - 5.0f * b + 4.0f * c - d) * u2 +
                           (-a + 3.0f * b - 3.0f * c + d) * u3);
        };
        return { cr(p0.x, p1.x, p2.x, p3.x), cr(p0.y, p1.y, p2.y, p3.y), cr(p0.z, p1.z, p2.z, p3.z) };
    }

    // Evaluates dense polyline along the Catmull-Rom curve
    void BuildDenseCurve(std::vector<DirectX::XMFLOAT3>& outPts, int subPerSeg = 14) const {
        outPts.clear();
        int n = static_cast<int>(points.size());
        if (n < 2) {
            if (n == 1) outPts.push_back(points[0]);
            return;
        }
        int segCount = closedLoop ? n : (n - 1);
        outPts.reserve(static_cast<size_t>(segCount * subPerSeg + 1));
        for (int s = 0; s < segCount; ++s) {
            int i0 = closedLoop ? ((s - 1 + n) % n) : (std::max)(0, s - 1);
            int i1 = s % n;
            int i2 = (s + 1) % n;
            int i3 = closedLoop ? ((s + 2) % n) : (std::min)(n - 1, s + 2);
            int steps = (s + 1 == segCount && !closedLoop) ? (subPerSeg + 1) : subPerSeg;
            for (int k = 0; k < steps; ++k) {
                float u = static_cast<float>(k) / static_cast<float>(subPerSeg);
                outPts.push_back(EvalCatmullRom(points[i0], points[i1], points[i2], points[i3], u));
            }
        }
        if (closedLoop && !outPts.empty()) outPts.push_back(outPts.front());
    }

    // Arc-length uniform sampling along the curve (for object placement & theme/height ribbons)
    float SampleUniform(float spacingMeters, std::vector<SplineSamplePoint>& outSamples) const {
        outSamples.clear();
        std::vector<DirectX::XMFLOAT3> dense;
        BuildDenseCurve(dense, 20);
        if (dense.size() < 2) return 0.0f;

        std::vector<float> cumDist(dense.size(), 0.0f);
        for (size_t i = 1; i < dense.size(); ++i) {
            float dx = dense[i].x - dense[i - 1].x;
            float dy = dense[i].y - dense[i - 1].y;
            float dz = dense[i].z - dense[i - 1].z;
            cumDist[i] = cumDist[i - 1] + std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        float totalLen = cumDist.back();
        if (totalLen < 1e-4f) return 0.0f;

        float step = (std::max)(0.25f, spacingMeters);
        int count = static_cast<int>(std::floor(totalLen / step)) + 1;
        if (count > 2000) count = 2000;

        size_t seg = 0;
        for (int k = 0; k < count; ++k) {
            float targetD = static_cast<float>(k) * step;
            if (targetD > totalLen) targetD = totalLen;
            while (seg + 1 < dense.size() - 1 && cumDist[seg + 1] < targetD) ++seg;
            float segLen = cumDist[seg + 1] - cumDist[seg];
            float u = (segLen > 1e-5f) ? std::clamp((targetD - cumDist[seg]) / segLen, 0.0f, 1.0f) : 0.0f;

            DirectX::XMFLOAT3 p = {
                dense[seg].x + (dense[seg + 1].x - dense[seg].x) * u,
                dense[seg].y + (dense[seg + 1].y - dense[seg].y) * u,
                dense[seg].z + (dense[seg + 1].z - dense[seg].z) * u
            };
            float tx = dense[seg + 1].x - dense[seg].x;
            float ty = dense[seg + 1].y - dense[seg].y;
            float tz = dense[seg + 1].z - dense[seg].z;
            float tl = std::sqrt(tx * tx + ty * ty + tz * tz);
            if (tl > 1e-5f) { tx /= tl; ty /= tl; tz /= tl; }
            else { tx = 0.0f; ty = 0.0f; tz = 1.0f; }

            SplineSamplePoint sp;
            sp.pos = p;
            sp.tangent = { tx, ty, tz };
            sp.yawRad = std::atan2(tx, tz);
            sp.distAlong = targetD;
            outSamples.push_back(sp);
        }
        return totalLen;
    }

    // Interactive 3D waypoint placement, dragging, and terrain-conformed curve rendering
    void UpdateAndDraw(
        LandscapeRenderer& renderer,
        ImDrawList* dl,
        const ImVec2& canvasPos,
        const ImVec2& canvasSize,
        bool isHovered,
        ImU32 curveCol,
        float previewWidth = 0.0f,
        float previewObjectSpacing = 0.0f,
        float angleOffsetDeg = 0.0f,
        float snapStepMeters = 0.0f)
    {
        ImGuiIO& io = ImGui::GetIO();
        auto project = [&](const DirectX::XMFLOAT3& p, ImVec2& out) -> bool {
            return renderer.ProjectWorldToScreen(p, canvasPos.x, canvasPos.y, canvasSize.x, canvasSize.y, out.x, out.y);
        };
        auto rayTerrain = [&](DirectX::XMFLOAT3& outHit) -> bool {
            DirectX::XMFLOAT3 ro, rd;
            if (!renderer.BuildPickRay(io.MousePos.x - canvasPos.x, io.MousePos.y - canvasPos.y, canvasSize.x, canvasSize.y, ro, rd)) return false;
            float hitT = 1e9f;
            if (renderer.RayIntersectTerrain(ro, rd, hitT)) {
                outHit = { ro.x + rd.x * hitT, ro.y + rd.y * hitT, ro.z + rd.z * hitT };
                return true;
            }
            return false;
        };

        auto applyDistanceSnap = [&](const DirectX::XMFLOAT3& anchor, DirectX::XMFLOAT3& pt) {
            if (snapStepMeters <= 0.05f) return;
            float dx = pt.x - anchor.x;
            float dz = pt.z - anchor.z;
            float d = std::sqrt(dx * dx + dz * dz);
            if (d < 1e-4f) { dx = 1.0f; dz = 0.0f; d = 1.0f; }
            pt.x = anchor.x + (dx / d) * snapStepMeters;
            pt.z = anchor.z + (dz / d) * snapStepMeters;
            float gh = pt.y;
            if (renderer.SampleTerrainHeight(pt.x, pt.z, gh)) pt.y = gh;
        };

        // Find hovered control point
        hoveredIdx = -1;
        if (isHovered) {
            float bestD2 = 18.0f * 18.0f;
            for (int i = 0; i < static_cast<int>(points.size()); ++i) {
                ImVec2 s;
                if (project({ points[i].x, points[i].y + 0.25f, points[i].z }, s)) {
                    float dx = s.x - io.MousePos.x, dy = s.y - io.MousePos.y;
                    float d2 = dx * dx + dy * dy;
                    if (d2 < bestD2) { bestD2 = d2; hoveredIdx = i; }
                }
            }
        }

        if (isHovered && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                if (hoveredIdx >= 0) {
                    draggingIdx = hoveredIdx;
                }
                else {
                    DirectX::XMFLOAT3 hit;
                    if (rayTerrain(hit)) {
                        if (snapStepMeters > 0.05f && !points.empty()) {
                            applyDistanceSnap(points.back(), hit);
                        }
                        points.push_back(hit);
                    }
                }
            }
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                rmbDownPos = io.MousePos;
            }
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
                float dx = io.MousePos.x - rmbDownPos.x;
                float dy = io.MousePos.y - rmbDownPos.y;
                if (dx * dx + dy * dy < 16.0f) {
                    if (hoveredIdx >= 0 && hoveredIdx < static_cast<int>(points.size())) {
                        points.erase(points.begin() + hoveredIdx);
                        draggingIdx = -1;
                    }
                    else if (!points.empty()) {
                        points.pop_back();
                        draggingIdx = -1;
                    }
                }
            }
        }

        if (draggingIdx >= 0) {
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && draggingIdx < static_cast<int>(points.size())) {
                DirectX::XMFLOAT3 hit;
                if (rayTerrain(hit)) {
                    if (snapStepMeters > 0.05f && draggingIdx > 0) {
                        applyDistanceSnap(points[draggingIdx - 1], hit);
                    }
                    points[draggingIdx] = hit;
                }
            }
            else {
                draggingIdx = -1;
            }
        }

        if (isHovered && snapStepMeters > 0.05f && !points.empty() && draggingIdx < 0) {
            DrawBrushShapeOnTerrain(renderer, dl, canvasPos, canvasSize, points.back(), snapStepMeters,
                EBrushShape::Circle, IM_COL32(95, 235, 255, 165), 1.6f);
            DirectX::XMFLOAT3 previewHit;
            if (hoveredIdx < 0 && rayTerrain(previewHit)) {
                applyDistanceSnap(points.back(), previewHit);
                ImVec2 sA, sB;
                if (project({ points.back().x, points.back().y + 0.25f, points.back().z }, sA) &&
                    project({ previewHit.x, previewHit.y + 0.25f, previewHit.z }, sB)) {
                    dl->AddLine(sA, sB, IM_COL32(95, 235, 255, 210), 2.0f);
                    dl->AddCircleFilled(sB, 5.5f, IM_COL32(95, 235, 255, 240));
                }
            }
        }

        // Draw smooth curve conformed to terrain
        std::vector<DirectX::XMFLOAT3> dense;
        BuildDenseCurve(dense, 16);
        if (dense.size() >= 2) {
            ImVec2 prev;
            bool prevOk = false;
            for (size_t i = 0; i < dense.size(); ++i) {
                float wy = dense[i].y;
                renderer.SampleTerrainHeight(dense[i].x, dense[i].z, wy);
                ImVec2 s;
                bool ok = project({ dense[i].x, wy + 0.22f, dense[i].z }, s);
                if (ok && prevOk) dl->AddLine(prev, s, curveCol, 2.8f);
                prev = s;
                prevOk = ok;
            }

            // Optional ribbon edge preview (for Theme/Height width)
            if (previewWidth > 0.2f) {
                ImU32 edgeCol = (curveCol & 0x00FFFFFFu) | 0x88000000u;
                for (int side = -1; side <= 1; side += 2) {
                    ImVec2 ep;
                    bool epOk = false;
                    for (size_t i = 0; i < dense.size(); ++i) {
                        size_t j = (i + 1 < dense.size()) ? (i + 1) : i;
                        size_t k = (i > 0) ? (i - 1) : i;
                        float tx = dense[j].x - dense[k].x;
                        float tz = dense[j].z - dense[k].z;
                        float tl = std::sqrt(tx * tx + tz * tz);
                        if (tl < 1e-5f) continue;
                        float nx = -tz / tl, nz = tx / tl;
                        float wx = dense[i].x + nx * (previewWidth * 0.5f * static_cast<float>(side));
                        float wz = dense[i].z + nz * (previewWidth * 0.5f * static_cast<float>(side));
                        float wy = dense[i].y;
                        renderer.SampleTerrainHeight(wx, wz, wy);
                        ImVec2 s;
                        bool ok = project({ wx, wy + 0.18f, wz }, s);
                        if (ok && epOk) dl->AddLine(ep, s, edgeCol, 1.5f);
                        ep = s;
                        epOk = ok;
                    }
                }
            }

            // Optional object spacing preview dots + orientation ticks (for Thing Mode Spline)
            if (previewObjectSpacing >= 0.25f) {
                std::vector<SplineSamplePoint> samples;
                SampleUniform(previewObjectSpacing, samples);
                float offRad = angleOffsetDeg * (3.14159265f / 180.0f);
                for (const auto& sp : samples) {
                    float wy = sp.pos.y;
                    renderer.SampleTerrainHeight(sp.pos.x, sp.pos.z, wy);
                    DirectX::XMFLOAT3 p3 = { sp.pos.x, wy + 0.25f, sp.pos.z };
                    float ang = sp.yawRad + offRad;
                    DirectX::XMFLOAT3 tip3 = { sp.pos.x + std::sin(ang) * 1.1f, wy + 0.25f, sp.pos.z + std::cos(ang) * 1.1f };
                    ImVec2 s0, s1;
                    if (project(p3, s0)) {
                        dl->AddCircleFilled(s0, 4.0f, IM_COL32(110, 245, 165, 240));
                        if (project(tip3, s1)) dl->AddLine(s0, s1, IM_COL32(255, 230, 90, 220), 1.8f);
                    }
                }
            }
        }

        // Draw numbered waypoint handles (river-waypoint style)
        for (int i = 0; i < static_cast<int>(points.size()); ++i) {
            float wy = points[i].y;
            renderer.SampleTerrainHeight(points[i].x, points[i].z, wy);
            ImVec2 s;
            if (project({ points[i].x, wy + 0.28f, points[i].z }, s)) {
                bool hi = (i == hoveredIdx || i == draggingIdx);
                ImU32 fill = hi ? IM_COL32(255, 240, 120, 255) : curveCol;
                dl->AddCircleFilled(s, hi ? 7.5f : 5.8f, IM_COL32(18, 22, 28, 230));
                dl->AddCircle(s, hi ? 7.5f : 5.8f, fill, 16, 2.4f);
                char num[16];
                snprintf(num, sizeof(num), "%d", i + 1);
                dl->AddText(ImVec2(s.x + 8.0f, s.y - 7.0f), fill, num);
            }
        }
    }
};

} // namespace WorldEditor
