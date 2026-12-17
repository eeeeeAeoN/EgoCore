#pragma once
#include <directxmath.h>
#include <cstdint>

namespace WorldEditor {

static constexpr int kMaxDynamicLights = 64;

struct GPUDynamicLight {
    DirectX::XMFLOAT4 posInner;  // xyz = DX world pos (X, Y-up, Z), w = innerRadius
    DirectX::XMFLOAT4 colOuter;  // rgb = color * intensity (negative if inverted), w = outerRadius
    DirectX::XMFLOAT4 dirCosIn;  // xyz = spotlight normalized dir (DX Y-up), w = cos(innerCone)
    DirectX::XMFLOAT4 spotFlags; // x = isSpot (0/1), y = cos(outerCone), z = unused, w = unused
};

struct LightCBData {
    DirectX::XMFLOAT4 lightHeader; // x = activeLightCount, y/z/w = unused
    GPUDynamicLight lights[kMaxDynamicLights];
};

} // namespace WorldEditor
