#pragma once
#include <d3d11.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

extern ID3D11Device* g_pd3dDevice;

namespace WorldEditor {

// Shared Fable (TLC) exact shader snippets & GPU resources:
//  - 19-tap Gaussian-weighted Vogel spiral PCF (9/10/13/23/31/32_PSHADER_*_SHADOW)
//  - 32x32 toroidal blue-noise Stipple Fade texture (CEngineResourceManager::BuildAlphaStippleTexture)
//  - Quadratic self-illumination ambient boost (CEngineLightingManager::UpdateGlobalLightingStates)
//  - Exact view-space Z fog (CEngineLightingManager::SetupDefaultFogStates)

// Exact Fable 19-tap Gaussian-weighted spiral PCF HLSL function.
// Requires ShadowMapTex (Texture2D), ShadowSampler (SamplerComparisonState), LightViewProj (matrix).
static inline const char* GetFableShadowPCF19HLSL() {
    return R"(
        float SampleFableShadowPCF19(float3 worldPos, matrix lightVP, float texelSize, float zBias) {
            float4 lp = mul(float4(worldPos, 1.0f), lightVP);
            float3 ndc = lp.xyz / max(lp.w, 1e-5f);
            float2 uv = float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f);
            if (uv.x <= 0.01f || uv.x >= 0.99f || uv.y <= 0.01f || uv.y >= 0.99f || ndc.z >= 1.0f || ndc.z <= 0.0f) {
                return 1.0f;
            }
            // Exact c11..c28 UV offsets from 9_PSHADER_TEXTURE_DIFFUSE_FOG_SHADOW (calibrated at 1024x1024),
            // scaled proportionally by (texelSize * 1024) so 1024 is bit-exact and 2048/4096 stay crisp.
            float scale = max(0.0002f, texelSize) * 1024.0f;
            float z = ndc.z - zBias;

            // Exact c6..c10 Gaussian weights (sum = 1.00000)
            float sum = ShadowMapTex.SampleCmpLevelZero(ShadowSampler, uv, z) * 0.108993709f;

            static const float3 kFableTaps[18] = {
                float3( 0.000153260f,  0.000000000f, 0.104843259f),
                float3(-0.000206790f,  0.000189440f, 0.095707238f),
                float3( 0.000032470f, -0.000369990f, 0.086771198f),
                float3( 0.000271920f,  0.000354680f, 0.078346781f),
                float3(-0.000505320f, -0.000089380f, 0.070528358f),
                float3( 0.000483510f, -0.000307570f, 0.063339137f),
                float3(-0.000163080f,  0.000606660f, 0.056770049f),
                float3(-0.000313250f, -0.000603140f, 0.050795618f),
                float3( 0.000683890f,  0.000249760f, 0.045381960f),
                float3(-0.000715440f,  0.000295320f, 0.040491119f),
                float3( 0.000346620f, -0.000740710f, 0.036083721f),
                float3( 0.000257310f,  0.000820350f, 0.032120571f),
                float3(-0.000778780f, -0.000451320f, 0.028563621f),
                float3( 0.000917120f, -0.000201630f, 0.025376599f),
                float3(-0.000561710f,  0.000798970f, 0.022525340f),
                float3(-0.000130200f, -0.001004750f, 0.019977950f),
                float3( 0.000801810f,  0.000675770f, 0.017704871f),
                float3(-0.001082160f,  0.000044750f, 0.015678899f)
            };

            [unroll]
            for (int k = 0; k < 18; ++k) {
                sum += ShadowMapTex.SampleCmpLevelZero(ShadowSampler, uv + kFableTaps[k].xy * scale, z) * kFableTaps[k].z;
            }
            return sum;
        }

        // Exact Fable point light inverse-square Lambertian (5_VSHADER_LANDSCAPE_FOREGROUND_5LIGHTS & 15_VSHADER_STATIC_DIRLIGHT_2POINTLIGHTS_FOG):
        // 7 pure ALU ops, ZERO branches, ZERO texture fetches!
        float3 EvalFablePointLight(
            float3 worldPos,
            float3 n,
            float4 posInvAtten, // xyz = posDX, w = invAttenDistSq
            float4 colAttenC)   // rgb = color, w = attenConst
        {
            float3 toL = posInvAtten.xyz - worldPos;
            float distSq = max(dot(toL, toL), 1e-6f);
            float invDist = rsqrt(distSq);
            float atten = saturate((invDist * invDist) * posInvAtten.w + colAttenC.w);
            float pNdl = saturate(dot(n, toL * invDist));
            return colAttenC.rgb * (atten * pNdl);
        }

        // Exact Fable primary shadowed spotlight (6_VSHADER_STATIC_DIRLIGHT_SPOT_LIGHT / 54_VSHADER_*_SPOT_SHADOW),
        // evaluated ONCE outside the 5-point-light loop (matches CEngineLightingManager::CurrentShadowedSpotLightParams).
        float3 EvalFablePrimarySpotLight(
            float3 worldPos,
            float3 n,
            float4 spotHeader, // w = spotAttenSq
            float4 spotPos,    // xyz = posDX, w = invOuterR
            float4 spotCol,    // rgb = color, w = boundR^2
            float4 spotDir,    // xyz = dirDX, w = invConeR
            bool spotShadowOn,
            float spotShadowFade,
            matrix lightVP,
            float shadowTexel,
            float spotBias)
        {
            float3 p = worldPos - spotPos.xyz;
            float distSq = dot(p, p);
            if (distSq >= spotCol.w) return float3(0.0f, 0.0f, 0.0f);

            float3 sDir = spotDir.xyz;
            float invConeR = spotDir.w;
            float invOuterR = spotPos.w;
            float pz = dot(p, sDir);
            float zs = pz * invOuterR;
            if (zs <= 0.001f || zs >= 1.0f) return float3(0.0f, 0.0f, 0.0f);

            float3 pPerp = p - sDir * pz;
            float xySq = dot(pPerp, pPerp) * (invConeR * invConeR);
            float r4Sq = (xySq / (zs * zs)) + (zs * zs);
            float r6 = max(0.0f, (1.0f / max(r4Sq, 1e-6f)) * spotHeader.w - spotHeader.w);
            if (r6 <= 0.0001f) return float3(0.0f, 0.0f, 0.0f);

            float nDotDir = dot(n, sDir);
            float nz = nDotDir * invOuterR;
            float3 nPerp = n - sDir * nDotDir;
            float nRawLen = sqrt(max(dot(nPerp, nPerp) * (invConeR * invConeR) + nz * nz, 1e-10f));
            float dotR4NegN = -(dot(pPerp, nPerp) * (invConeR * invConeR) / zs + zs * nz) / nRawLen;
            float r8 = saturate(max(0.0f, dotR4NegN) * r6);
            if (r8 <= 0.0001f) return float3(0.0f, 0.0f, 0.0f);

            if (spotShadowOn && spotShadowFade > 0.001f) {
                float spcf = SampleFableShadowPCF19(worldPos, lightVP, shadowTexel, spotBias);
                r8 *= lerp(1.0f, spcf, spotShadowFade);
            }
            return spotCol.rgb * r8;
        }
    )";
}

// Singleton GPU provider for Fable's exact 32x32 toroidal blue-noise stipple fade texture
// (matches CEngineResourceManager::BuildAlphaStippleTexture in engine_resource_manager.cpp).
class FableStippleTexture {
public:
    static FableStippleTexture& Instance() {
        static FableStippleTexture s_inst;
        return s_inst;
    }

    bool EnsureInitialized() {
        if (srv_ && sampler_) return true;
        if (!g_pd3dDevice) return false;

        constexpr int kSize = 32;
        constexpr int kCount = kSize * kSize;

        // Deterministic shuffle matching BuildAlphaStippleTexture (seed = 0)
        std::vector<int> pointOrder(kCount);
        for (int p = 0; p < kCount; ++p) pointOrder[p] = p;
        uint32_t seed = 0u;
        auto fableRand = [&](int maxVal) -> int {
            seed = seed * 214013u + 2531011u;
            return static_cast<int>(((seed >> 16) & 0x7FFFu) % static_cast<uint32_t>(maxVal));
        };
        for (int p = 0; p < kCount; ++p) {
            std::swap(pointOrder[p], pointOrder[fableRand(kCount)]);
        }

        // Precompute toroidal 1 / (dx^2 + dy^2)^2 lookup table for fast O(1) density queries
        float invDist4[kSize][kSize];
        float maxDensity = 0.0f;
        for (int dy = 0; dy < kSize; ++dy) {
            int tdy = (std::min)(dy, kSize - dy);
            for (int dx = 0; dx < kSize; ++dx) {
                int tdx = (std::min)(dx, kSize - dx);
                if (tdx == 0 && tdy == 0) {
                    invDist4[dy][dx] = 0.0f;
                } else {
                    float d2 = static_cast<float>(tdx * tdx + tdy * tdy);
                    float v = 1.0f / (d2 * d2);
                    invDist4[dy][dx] = v;
                    maxDensity += v;
                }
            }
        }

        std::vector<uint8_t> globalMask(kCount, 0);
        std::vector<int> pointList;
        pointList.reserve(kCount);
        const float densityStep = maxDensity / 8.0f;
        std::vector<int> activePts;
        activePts.reserve(kCount);

        for (float thresh = densityStep; thresh < maxDensity + densityStep * 2.0f && static_cast<int>(pointList.size()) < kCount; thresh += densityStep) {
            std::vector<uint8_t> sectionMask(kCount, 0);
            for (int rp = 0; rp < 8; ++rp) {
                // Rebuild compact active-point index list each pass for fast density sum
                activePts.clear();
                for (int p = 0; p < kCount; ++p) {
                    if (globalMask[p] || sectionMask[p]) activePts.push_back(p);
                }
                for (int n = 0; n < kCount; ++n) {
                    int src = pointOrder[n];
                    if (globalMask[src]) continue;
                    int x = src & 31;
                    int y = src >> 5;
                    float totalDensity = 0.0f;
                    for (int p : activePts) {
                        if (p == src) continue;
                        if (!globalMask[p] && !sectionMask[p]) continue;
                        int sx = p & 31;
                        int sy = p >> 5;
                        totalDensity += invDist4[(y - sy) & 31][(x - sx) & 31];
                        if (totalDensity > thresh) break;
                    }
                    bool want = (totalDensity < thresh);
                    if (want && !sectionMask[src]) {
                        sectionMask[src] = 1;
                        activePts.push_back(src);
                    } else if (!want && sectionMask[src]) {
                        sectionMask[src] = 0;
                    }
                }
            }
            for (int p = 0; p < kCount; ++p) {
                int pt = pointOrder[p];
                if (sectionMask[pt]) {
                    globalMask[pt] = 1;
                    pointList.push_back(pt);
                }
            }
        }
        // Safety fallback if any pixel remained unassigned
        for (int p = 0; p < kCount; ++p) {
            int pt = pointOrder[p];
            if (!globalMask[pt]) {
                globalMask[pt] = 1;
                pointList.push_back(pt);
            }
        }

        uint8_t pixels[kCount];
        const size_t total = pointList.size();
        for (size_t i = 0; i < total; ++i) {
            int pt = pointList[i];
            unsigned int val = static_cast<unsigned int>((i * 255) / total) + 1u;
            pixels[pt] = static_cast<uint8_t>(val < 255u ? val : 255u);
        }

        D3D11_TEXTURE2D_DESC td = {};
        td.Width = kSize;
        td.Height = kSize;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA init = {};
        init.pSysMem = pixels;
        init.SysMemPitch = kSize;

        ID3D11Texture2D* tex = nullptr;
        if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&td, &init, &tex))) {
            g_pd3dDevice->CreateShaderResourceView(tex, nullptr, &srv_);
            tex->Release();
        }

        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        g_pd3dDevice->CreateSamplerState(&sd, &sampler_);

        return (srv_ != nullptr && sampler_ != nullptr);
    }

    ID3D11ShaderResourceView* GetSRV() { EnsureInitialized(); return srv_; }
    ID3D11SamplerState* GetSampler() { EnsureInitialized(); return sampler_; }

    void Shutdown() {
        if (srv_) { srv_->Release(); srv_ = nullptr; }
        if (sampler_) { sampler_->Release(); sampler_ = nullptr; }
    }

    ~FableStippleTexture() { Shutdown(); }

private:
    ID3D11ShaderResourceView* srv_ = nullptr;
    ID3D11SamplerState* sampler_ = nullptr;
};

} // namespace WorldEditor
