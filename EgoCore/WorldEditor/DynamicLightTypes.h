#pragma once
#include <directxmath.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace WorldEditor {

static constexpr int kMaxSceneLights = 256;
static constexpr int kMaxLightsPerSurface = 5; // Exact retail Fable GetMaximumLights() - 1 = 5
static constexpr int kLightGridDim = 32;       // 32x32 cells of 16m = 512x512m around camera
static constexpr float kLightGridCellSize = 16.0f;
static constexpr float kLightGridInvCellSize = 1.0f / kLightGridCellSize;

// Parse retail Fable CRGBColour(r,g,b,a) or legacy ARGB integer string into [0..1] RGB
inline bool ParseFableRGBColour(const std::string& val, float outRGB[3]) {
    if (val.empty()) return false;
    size_t lp = val.find('(');
    if (lp != std::string::npos) {
        int r = 255, g = 255, b = 255, a = 255;
        if (sscanf_s(val.c_str() + lp + 1, " %d , %d , %d , %d", &r, &g, &b, &a) >= 3) {
            outRGB[0] = std::clamp(r / 255.0f, 0.0f, 1.0f);
            outRGB[1] = std::clamp(g / 255.0f, 0.0f, 1.0f);
            outRGB[2] = std::clamp(b / 255.0f, 0.0f, 1.0f);
            return true;
        }
    }
    try {
        uint32_t argb = static_cast<uint32_t>(std::stoul(val, nullptr, 0));
        outRGB[0] = ((argb >> 16) & 0xFF) / 255.0f;
        outRGB[1] = ((argb >> 8) & 0xFF) / 255.0f;
        outRGB[2] = (argb & 0xFF) / 255.0f;
        return true;
    } catch (...) {}
    return false;
}

// Serialize [0..1] RGB in exact retail Fable CPersistTraits<CRGBColour>::TransferOut format
inline std::string FormatFableRGBColour(const float rgb[3]) {
    int r = static_cast<int>(std::clamp(std::round(rgb[0] * 255.0f), 0.0f, 255.0f));
    int g = static_cast<int>(std::clamp(std::round(rgb[1] * 255.0f), 0.0f, 255.0f));
    int b = static_cast<int>(std::clamp(std::round(rgb[2] * 255.0f), 0.0f, 255.0f));
    char buf[64];
    snprintf(buf, sizeof(buf), "CRGBColour(%d,%d,%d,255)", r, g, b);
    return std::string(buf);
}

// Exact Fable CEngineLocalLightElement inverse-square attenuation parameters
// (matches engine_lighting.cpp:505-506 & 15_VSHADER_STATIC_DIRLIGHT_2POINTLIGHTS_FOG.txt):
//   AttenuationDistSquared = 1 / innerR^2 - 1 / outerR^2
//   invAttenDistSq         = 1 / AttenuationDistSquared
//   attenConst             = (-1 / outerR^2) * invAttenDistSq
//   Shader: atten = saturate((1 / distSq) * invAttenDistSq + attenConst) * saturate(N.L)
inline void ComputeFablePointLightAtten(
    float innerRadius,
    float outerRadius,
    float& outInvAttenDistSq,
    float& outAttenConst)
{
    float outR = (std::max)(0.05f, outerRadius);
    float inR  = std::clamp(innerRadius, 0.02f, outR * 0.98f);
    float invInSq  = 1.0f / (inR * inR);
    float invOutSq = 1.0f / (outR * outR);
    float attenDistSq = (std::max)(1e-6f, invInSq - invOutSq);
    outInvAttenDistSq = 1.0f / attenDistSq;
    outAttenConst     = -invOutSq * outInvAttenDistSq;
}

// Exact Fable CEngineLightingManager::SetupShaderSpotLight attenuation (engine_lighting.cpp:1685-1686):
//   spotAttenSq = 1 / (1 / (SpotRadius / Radius)^2 - 1)
//   spotAttenConst = -spotAttenSq
inline float ComputeFableSpotAtten(float innerRadius, float outerRadius) {
    float outR = (std::max)(0.05f, outerRadius);
    float ratio = std::clamp(innerRadius / outR, 0.02f, 0.98f);
    float denom = (1.0f / (ratio * ratio)) - 1.0f;
    return 1.0f / (std::max)(1e-5f, denom);
}

// Exact Fable CTCLight::DrawLight DaylightAttenuator (tc_light.cpp:407-448)
// Handles wrap-around midnight (e.g. FadeInStart=18, FadeInEnd=20, FadeOutStart=5, FadeOutEnd=7).
inline float ComputeFableDaylightAttenuation(
    float timeOfDayHours,
    float fadeInStart,
    float fadeInEnd,
    float fadeOutStart,
    float fadeOutEnd)
{
    float tod = std::fmod(timeOfDayHours, 24.0f);
    if (tod < 0.0f) tod += 24.0f;
    const float time_of_day = tod / 24.0f;

    float markers[4] = {
        fadeInStart / 24.0f,
        fadeInEnd / 24.0f,
        fadeOutStart / 24.0f,
        fadeOutEnd / 24.0f
    };
    float interpolant = 0.0f;
    int region = 0;
    for (region = 0; region < 3; ++region) {
        float rs = markers[region];
        float re = markers[region + 1];
        if (rs > re) {
            float span = (std::max)(1e-5f, 1.0f - rs + re);
            if (time_of_day >= rs) {
                interpolant = (time_of_day - rs) / span;
                break;
            }
            else if (time_of_day <= re) {
                interpolant = (1.0f - rs + time_of_day) / span;
                break;
            }
        }
        else if (time_of_day >= rs && time_of_day <= re) {
            float span = re - rs;
            interpolant = (span > 1e-5f) ? ((time_of_day - rs) / span) : 1.0f;
            break;
        }
    }
    if (region == 0) return std::clamp(interpolant, 0.0f, 1.0f);
    if (region == 1) return 1.0f;
    if (region == 2) return std::clamp(1.0f - interpolant, 0.0f, 1.0f);
    return 0.0f;
}

// Exact Fable CTCLight::DrawLight SunlightAttenuator (tc_light.cpp:449-467)
// thingFwdFable: Fable Z-up facing vector; sunDirDX: DX Y-up vector toward sun.
inline float ComputeFableSunlightAttenuation(
    const DirectX::XMFLOAT3& thingFwdFable,
    const DirectX::XMFLOAT3& sunDirDX,
    float fadeStart,
    float fadeEnd)
{
    // Fable horizontal XY: sunDirDX (x, y-up, z) -> Fable (x, z, y). -SunVector horizontal = (-sunDirDX.x, -sunDirDX.z)
    float sx = -sunDirDX.x, sy = -sunDirDX.z;
    float sl = std::sqrt(sx * sx + sy * sy);
    if (sl > 1e-5f) { sx /= sl; sy /= sl; } else { sx = 0.0f; sy = 1.0f; }

    float fx = thingFwdFable.x, fy = thingFwdFable.y;
    float fl = std::sqrt(fx * fx + fy * fy);
    if (fl > 1e-5f) { fx /= fl; fy /= fl; } else { fx = 0.0f; fy = 1.0f; }

    float dot = sx * fx + sy * fy;
    float span = (std::max)(1e-5f, fadeEnd - fadeStart);
    return std::clamp((dot - fadeStart) / span, 0.0f, 1.0f);
}

// Exact Fable CTCSpotLight::GetDirection (tc_spot_light.cpp:196-205) converted to DX Y-up
// Angle is in turns (0 = straight down, 0.25 = horizontal forward, -0.25 = horizontal back)
inline DirectX::XMFLOAT3 ComputeFableSpotDirectionDX(const DirectX::XMFLOAT3& fwdFable, float angleTurns) {
    float fx = fwdFable.x, fy = fwdFable.y;
    float fl = std::sqrt(fx * fx + fy * fy);
    if (fl > 1e-5f) { fx /= fl; fy /= fl; } else { fx = 0.0f; fy = 1.0f; }

    const float theta = (0.25f - angleTurns) * 6.28318530718f;
    const float c = std::cos(theta);
    const float s = std::sin(theta);
    // Fable Z-up: (fx * c, fy * c, -s) -> DX Y-up: (fx * c, -s, fy * c)
    return { fx * c, -s, fy * c };
}

// Info for the nearest active CTCSpotLight when EnableSpotlightShadowMode is active
struct ActiveSpotShadowInfo {
    bool active = false;
    DirectX::XMFLOAT3 posDX = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 dirDX = { 0.0f, -1.0f, 0.0f };
    float outerRadius = 10.0f;
    float coneWidth = 4.0f; // Full diameter in meters at outerRadius
};

// Compact 32-byte GPU point light stored in StructuredBuffer<GPUPointLight> at t9 (up to 256 active lights)
struct GPUPointLight {
    DirectX::XMFLOAT4 posInvAtten; // xyz = posDX, w = invAttenDistSq
    DirectX::XMFLOAT4 colAttenC;   // rgb = color, w = attenConst
};

// 32-byte GPU 16x16m light grid cell stored in StructuredBuffer<LightGridCellGPU> at t11
// Each cell holds the exact retail Fable top 5 point lights (sorted by ClippingScore = 1 / max(1, dist2DSq))
struct LightGridCellGPU {
    uint32_t idx[5]; // top 0..5 point light indices into SceneLights (t9)
    uint32_t count;  // 0..5
    uint32_t pad0;
    uint32_t pad1;
};

// Compact 80-byte constant buffer (b2): dedicated primary shadowed spotlight + light grid header
struct LightCBData {
    DirectX::XMFLOAT4 lightHeader; // x = sceneLightCount, y = spotlightShadowMode (0/1), z = primarySpotActive (0/1), w = spotAttenSq
    DirectX::XMFLOAT4 spotPos;     // xyz = primarySpot posDX, w = invOuterRadius
    DirectX::XMFLOAT4 spotCol;     // rgb = primarySpot color, w = boundRadius^2
    DirectX::XMFLOAT4 spotDir;     // xyz = primarySpot dirDX, w = invConeRadius
    DirectX::XMFLOAT4 gridOrigin;  // x = originX, y = originZ, z = kLightGridDim (32), w = kLightGridInvCellSize (1/16)
};

struct ScenePointLightCPU {
    DirectX::XMFLOAT3 posDX = { 0.0f, 0.0f, 0.0f };
    float outerR = 1.0f;
    float outerRSq = 1.0f;
    GPUPointLight gpu = {};
};

// Exact retail Fable CEngineLightingManager spatial light grid & 5-light ClippingScore selector
// (matches engine_lighting.cpp:625-656 & 1358-1540: GetLightsInSphere / GetLightsInArea / ClipLightCountAndBuildLightArray)
class FableLightSpatialGrid {
public:
    float originX = 0.0f;
    float originZ = 0.0f;
    std::vector<ScenePointLightCPU> lights;
    std::array<LightGridCellGPU, kLightGridDim * kLightGridDim> gpuCells = {};

    void Clear() {
        lights.clear();
        gpuCells.fill(LightGridCellGPU{});
        for (auto& c : rawCells_) c.clear();
        hasPrimarySpot_ = false;
    }

    void SetPrimarySpot(bool active, const DirectX::XMFLOAT3& posDX, float boundR) {
        hasPrimarySpot_ = active;
        spotPosDX_ = posDX;
        spotBoundR_ = boundR;
    }

    bool HasPrimarySpot() const { return hasPrimarySpot_; }

    // Builds both the CPU acceleration grid and the 32x32 16x16m GPU light grid (each cell capped at exact top 5 lights)
    void Build(const DirectX::XMFLOAT3& camPos) {
        const float halfSpan = kLightGridDim * kLightGridCellSize * 0.5f;
        originX = std::floor((camPos.x - halfSpan) * kLightGridInvCellSize) * kLightGridCellSize;
        originZ = std::floor((camPos.z - halfSpan) * kLightGridInvCellSize) * kLightGridCellSize;

        for (auto& c : rawCells_) c.clear();
        gpuCells.fill(LightGridCellGPU{});

        const uint32_t numLights = static_cast<uint32_t>((std::min)(lights.size(), static_cast<size_t>(kMaxSceneLights)));
        for (uint32_t li = 0; li < numLights; ++li) {
            const auto& L = lights[li];
            int gx0 = static_cast<int>(std::floor((L.posDX.x - originX - L.outerR) * kLightGridInvCellSize));
            int gz0 = static_cast<int>(std::floor((L.posDX.z - originZ - L.outerR) * kLightGridInvCellSize));
            int gx1 = static_cast<int>(std::floor((L.posDX.x - originX + L.outerR) * kLightGridInvCellSize));
            int gz1 = static_cast<int>(std::floor((L.posDX.z - originZ + L.outerR) * kLightGridInvCellSize));
            if (gx1 < 0 || gz1 < 0 || gx0 >= kLightGridDim || gz0 >= kLightGridDim) continue;
            gx0 = (std::max)(0, gx0);
            gz0 = (std::max)(0, gz0);
            gx1 = (std::min)(kLightGridDim - 1, gx1);
            gz1 = (std::min)(kLightGridDim - 1, gz1);
            for (int gz = gz0; gz <= gz1; ++gz) {
                for (int gx = gx0; gx <= gx1; ++gx) {
                    rawCells_[gz * kLightGridDim + gx].push_back(li);
                }
            }
        }

        // Fill each 16x16m GPU cell with exact retail Fable top-5 lights (ClippingScore = 1 / max(1, dist2DSq))
        for (int gz = 0; gz < kLightGridDim; ++gz) {
            const float minZ = originZ + gz * kLightGridCellSize;
            const float maxZ = minZ + kLightGridCellSize;
            const float cenZ = minZ + kLightGridCellSize * 0.5f;
            for (int gx = 0; gx < kLightGridDim; ++gx) {
                const int cellIdx = gz * kLightGridDim + gx;
                const auto& bucket = rawCells_[cellIdx];
                if (bucket.empty()) continue;

                const float minX = originX + gx * kLightGridCellSize;
                const float maxX = minX + kLightGridCellSize;
                const float cenX = minX + kLightGridCellSize * 0.5f;

                struct Scored { uint32_t idx; float score; };
                Scored best[kMaxLightsPerSurface];
                int bestCount = 0;

                for (uint32_t li : bucket) {
                    const auto& L = lights[li];
                    // Exact 2D AABB-circle test for the 16x16m cell
                    float cx = std::clamp(L.posDX.x, minX, maxX) - L.posDX.x;
                    float cz = std::clamp(L.posDX.z, minZ, maxZ) - L.posDX.z;
                    if (cx * cx + cz * cz > L.outerRSq) continue;

                    float dx = L.posDX.x - cenX;
                    float dz = L.posDX.z - cenZ;
                    float d2 = dx * dx + dz * dz;
                    float score = 1.0f / (d2 < 1.0f ? 1.0f : d2);
                    InsertTop5(best, bestCount, li, score);
                }
                auto& dst = gpuCells[cellIdx];
                dst.count = static_cast<uint32_t>(bestCount);
                for (int k = 0; k < bestCount; ++k) dst.idx[k] = best[k].idx;
            }
        }
        seenStamp_.assign(numLights, 0);
        curStamp_ = 0;
    }

    // Exact retail CEngineLightingManager::GetLightsInSphere (engine_lighting.cpp:1358-1401 & 1479-1540)
    // Selects up to 5 point lights intersecting sphere, prioritized by ClippingScore = 1 / max(1, dist2DSq).
    uint32_t QueryTop5ForSphere(
        const DirectX::XMFLOAT3& center,
        float radius,
        uint32_t outIdx[kMaxLightsPerSurface]) const
    {
        if (lights.empty()) return 0;

        int gx0 = static_cast<int>(std::floor((center.x - radius - originX) * kLightGridInvCellSize));
        int gz0 = static_cast<int>(std::floor((center.z - radius - originZ) * kLightGridInvCellSize));
        int gx1 = static_cast<int>(std::floor((center.x + radius - originX) * kLightGridInvCellSize));
        int gz1 = static_cast<int>(std::floor((center.z + radius - originZ) * kLightGridInvCellSize));
        if (gx1 < 0 || gz1 < 0 || gx0 >= kLightGridDim || gz0 >= kLightGridDim) return 0;
        gx0 = (std::max)(0, gx0);
        gz0 = (std::max)(0, gz0);
        gx1 = (std::min)(kLightGridDim - 1, gx1);
        gz1 = (std::min)(kLightGridDim - 1, gz1);

        if (++curStamp_ == 0) {
            std::fill(seenStamp_.begin(), seenStamp_.end(), 0);
            curStamp_ = 1;
        }

        struct Scored { uint32_t idx; float score; };
        Scored best[kMaxLightsPerSurface];
        int bestCount = 0;

        for (int gz = gz0; gz <= gz1; ++gz) {
            for (int gx = gx0; gx <= gx1; ++gx) {
                for (uint32_t li : rawCells_[gz * kLightGridDim + gx]) {
                    if (seenStamp_[li] == curStamp_) continue;
                    seenStamp_[li] = curStamp_;

                    const auto& L = lights[li];
                    float dx = L.posDX.x - center.x;
                    float dy = L.posDX.y - center.y;
                    float dz = L.posDX.z - center.z;
                    float sumR = L.outerR + radius;
                    if (dx * dx + dy * dy + dz * dz >= sumR * sumR) continue;

                    // Exact engine_lighting.cpp:1499 ClippingScore = 1 / max(1, dist2DSq)
                    float d2 = dx * dx + dz * dz;
                    float score = 1.0f / (d2 < 1.0f ? 1.0f : d2);
                    InsertTop5(best, bestCount, li, score);
                }
            }
        }
        for (int k = 0; k < bestCount; ++k) outIdx[k] = best[k].idx;
        return static_cast<uint32_t>(bestCount);
    }

    // Fast AABB light presence test (used to skip dynamic light passes on completely unlit terrain/flora chunks)
    bool HasAnyLightInAABB(const DirectX::XMFLOAT3& bmin, const DirectX::XMFLOAT3& bmax) const {
        if (hasPrimarySpot_) {
            float sx = std::clamp(spotPosDX_.x, bmin.x, bmax.x) - spotPosDX_.x;
            float sy = std::clamp(spotPosDX_.y, bmin.y, bmax.y) - spotPosDX_.y;
            float sz = std::clamp(spotPosDX_.z, bmin.z, bmax.z) - spotPosDX_.z;
            if (sx * sx + sy * sy + sz * sz <= spotBoundR_ * spotBoundR_) return true;
        }
        if (lights.empty()) return false;
        int gx0 = static_cast<int>(std::floor((bmin.x - originX) * kLightGridInvCellSize));
        int gz0 = static_cast<int>(std::floor((bmin.z - originZ) * kLightGridInvCellSize));
        int gx1 = static_cast<int>(std::floor((bmax.x - originX) * kLightGridInvCellSize));
        int gz1 = static_cast<int>(std::floor((bmax.z - originZ) * kLightGridInvCellSize));
        if (gx1 < 0 || gz1 < 0 || gx0 >= kLightGridDim || gz0 >= kLightGridDim) return false;
        gx0 = (std::max)(0, gx0);
        gz0 = (std::max)(0, gz0);
        gx1 = (std::min)(kLightGridDim - 1, gx1);
        gz1 = (std::min)(kLightGridDim - 1, gz1);

        for (int gz = gz0; gz <= gz1; ++gz) {
            for (int gx = gx0; gx <= gx1; ++gx) {
                for (uint32_t li : rawCells_[gz * kLightGridDim + gx]) {
                    const auto& L = lights[li];
                    float lx = std::clamp(L.posDX.x, bmin.x, bmax.x) - L.posDX.x;
                    float ly = std::clamp(L.posDX.y, bmin.y, bmax.y) - L.posDX.y;
                    float lz = std::clamp(L.posDX.z, bmin.z, bmax.z) - L.posDX.z;
                    if (lx * lx + ly * ly + lz * lz <= L.outerRSq) return true;
                }
            }
        }
        return false;
    }

    bool TouchesPrimarySpotSphere(const DirectX::XMFLOAT3& center, float radius) const {
        if (!hasPrimarySpot_) return false;
        float dx = spotPosDX_.x - center.x;
        float dy = spotPosDX_.y - center.y;
        float dz = spotPosDX_.z - center.z;
        float sumR = spotBoundR_ + radius;
        return (dx * dx + dy * dy + dz * dz) < (sumR * sumR);
    }

private:
    template <typename ScoredT>
    static inline void InsertTop5(ScoredT best[kMaxLightsPerSurface], int& count, uint32_t idx, float score) {
        if (count < kMaxLightsPerSurface) {
            int pos = count++;
            while (pos > 0 && best[pos - 1].score < score) {
                best[pos] = best[pos - 1];
                --pos;
            }
            best[pos] = { idx, score };
        }
        else if (score > best[kMaxLightsPerSurface - 1].score) {
            int pos = kMaxLightsPerSurface - 1;
            while (pos > 0 && best[pos - 1].score < score) {
                best[pos] = best[pos - 1];
                --pos;
            }
            best[pos] = { idx, score };
        }
    }

    std::array<std::vector<uint32_t>, kLightGridDim * kLightGridDim> rawCells_;
    mutable std::vector<uint32_t> seenStamp_;
    mutable uint32_t curStamp_ = 0;
    bool hasPrimarySpot_ = false;
    DirectX::XMFLOAT3 spotPosDX_ = { 0.0f, 0.0f, 0.0f };
    float spotBoundR_ = 0.0f;
};

} // namespace WorldEditor
