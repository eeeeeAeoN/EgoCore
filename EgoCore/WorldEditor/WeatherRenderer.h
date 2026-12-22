#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstring>
#include "EnvironmentSystem.h"
#include "TerrainAssets.h"
#include "ObjectRenderer.h"

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

// 1:1 Retail FableWin Volumetric Weather Renderer matching CEngineWeatherRenderer (engine_weather_renderer.cpp):
//  - Rain: World-aligned 8x8x8m boxes around camera (FadeStart=10m, FadeEnd=15m), RainMaxAlpha=0.20,
//          true 3D ID3D11Texture3D WEATHER_RAIN_PC volume texture with 2_VSHADER_WEATHER_RAIN depth selection
//          (w = rainSpeed * horizDot^2 * 0.6) + WeatherMask OBB/AABB clipping.
//  - Snow: Same 8x8x8m world boxes (FadeStart=0m, FadeEnd=35m), SnowMaxAlpha=0.50, slow drift (0.2x),
//          WEATHER_SNOW + WeatherMask clipping.
//  - Mist: Fullscreen depth-disabled 4-layer volumetric mist (1_VSHADER_MIST + 96_PSHADER_MIST) sampling
//          true 3D ID3D11Texture3D MIST_ALPHA_PC with MIRROR U/V/W, MistVertexSpan 5/7/8/9, MistTextureSpan=0.1.
class WeatherRenderer {
public:
    ~WeatherRenderer() { Shutdown(); }

    void Shutdown() {
        auto rel = [](auto*& p) { if (p) { p->Release(); p = nullptr; } };
        rel(vs_); rel(psParticle2D_); rel(psRain3D_);
        rel(vsMist_); rel(psMist3D_); rel(psMist2D_);
        rel(layout_); rel(cb_); rel(mistCB_); rel(vb_);
        rel(sampWrap_); rel(sampRain3D_); rel(sampMirror_);
        rel(rs_); rel(dsReadOnly_); rel(dsOff_); rel(blendAlpha_);
        initialized_ = false;
    }

    float StepLightning(float dt, float lightningFrequency) {
        if (lightningFrequency <= 0.001f) {
            flashTimer_ = 0.0f;
            return 0.0f;
        }
        if (flashTimer_ > 0.0f) {
            flashTimer_ = (std::max)(0.0f, flashTimer_ - dt);
            return std::clamp(flashTimer_ / 0.15f, 0.0f, 1.0f);
        }
        cooldown_ -= dt;
        if (cooldown_ <= 0.0f) {
            rng_ = rng_ * 1664525u + 1013904223u;
            float r = static_cast<float>((rng_ >> 8) & 0xFFFFu) / 65535.0f;
            if (r < lightningFrequency * 0.65f) {
                flashTimer_ = 0.15f;
                cooldown_ = 1.5f + (1.0f - std::clamp(lightningFrequency, 0.0f, 1.0f)) * 6.0f;
                return 1.0f;
            }
            cooldown_ = 0.5f;
        }
        return 0.0f;
    }

    void Render(
        const DirectX::XMMATRIX& vpTransposed,
        const DirectX::XMMATRIX& invView,
        const DirectX::XMFLOAT3& camPos,
        const DirectX::XMFLOAT3& camRight,
        const DirectX::XMFLOAT3& camUp,
        const EvaluatedEnvironment& env,
        TerrainAssets* assets,
        float animTime,
        const std::vector<WeatherMaskBox>* weatherMasks = nullptr)
    {
        bool hasRain = env.rainStrength > 0.01f;
        bool hasSnow = env.snowStrength > 0.01f;
        bool hasMist = env.mistMaxAlpha > 0.01f;
        if (!hasRain && !hasSnow && !hasMist) return;
        if (!EnsureInitialized() || !g_pd3dDeviceContext) return;

        auto hash01 = [](uint32_t s) -> float {
            s = (s ^ (s >> 13)) * 1274126177u;
            s ^= (s >> 16);
            return static_cast<float>(s & 0xFFFFu) / 65535.0f;
        };

        // Pre-filter weather masks near camera for fast O(k) rain/snow drop clipping
        std::vector<WeatherMaskBox> nearMasks;
        if (weatherMasks && !weatherMasks->empty() && (hasRain || hasSnow)) {
            const float maskRange = hasSnow ? 38.0f : 20.0f;
            for (const auto& m : *weatherMasks) {
                float cx = std::clamp(camPos.x, m.worldMin.x, m.worldMax.x) - camPos.x;
                float cy = std::clamp(camPos.y, m.worldMin.y, m.worldMax.y) - camPos.y;
                float cz = std::clamp(camPos.z, m.worldMin.z, m.worldMax.z) - camPos.z;
                if (cx * cx + cy * cy + cz * cz <= maskRange * maskRange) {
                    nearMasks.push_back(m);
                }
            }
        }
        auto isMasked = [&](const DirectX::XMFLOAT3& p) -> bool {
            for (const auto& m : nearMasks) {
                if (p.x >= m.worldMin.x && p.x <= m.worldMax.x &&
                    p.y >= m.worldMin.y && p.y <= m.worldMax.y &&
                    p.z >= m.worldMin.z && p.z <= m.worldMax.z) {
                    return true;
                }
            }
            return false;
        };

        struct WeatherVert {
            DirectX::XMFLOAT3 pos;
            DirectX::XMFLOAT3 uvw;
            DirectX::XMFLOAT4 col;
        };

        auto drawParticleBatch = [&](const std::vector<WeatherVert>& verts, ID3D11ShaderResourceView* texSRV, bool isVolume3D) {
            if (verts.empty()) return;
            UINT needBytes = static_cast<UINT>(verts.size() * sizeof(WeatherVert));
            if (!vb_ || vbCapBytes_ < needBytes) {
                if (vb_) { vb_->Release(); vb_ = nullptr; }
                vbCapBytes_ = (std::max)(needBytes, 131072u);
                D3D11_BUFFER_DESC vbd = {};
                vbd.ByteWidth = vbCapBytes_;
                vbd.Usage = D3D11_USAGE_DYNAMIC;
                vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
                vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
                if (FAILED(g_pd3dDevice->CreateBuffer(&vbd, nullptr, &vb_))) { vbCapBytes_ = 0; return; }
            }
            D3D11_MAPPED_SUBRESOURCE mv = {};
            if (FAILED(g_pd3dDeviceContext->Map(vb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mv))) return;
            std::memcpy(mv.pData, verts.data(), needBytes);
            g_pd3dDeviceContext->Unmap(vb_, 0);

            struct ParticleCB {
                DirectX::XMMATRIX vp;
                float flags[4]; // x = hasTex
            };
            D3D11_MAPPED_SUBRESOURCE mc = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mc))) {
                auto* c = reinterpret_cast<ParticleCB*>(mc.pData);
                c->vp = vpTransposed;
                c->flags[0] = texSRV ? 1.0f : 0.0f;
                c->flags[1] = c->flags[2] = c->flags[3] = 0.0f;
                g_pd3dDeviceContext->Unmap(cb_, 0);
            }

            UINT stride = sizeof(WeatherVert), offset = 0;
            g_pd3dDeviceContext->IASetInputLayout(layout_);
            g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &vb_, &stride, &offset);
            g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
            g_pd3dDeviceContext->PSSetShader((isVolume3D && texSRV) ? psRain3D_ : psParticle2D_, nullptr, 0);
            g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
            g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
            ID3D11SamplerState* samp = (isVolume3D && texSRV) ? sampRain3D_ : sampWrap_;
            g_pd3dDeviceContext->PSSetSamplers(0, 1, &samp);
            ID3D11ShaderResourceView* srvs[2] = {
                isVolume3D ? nullptr : texSRV,
                isVolume3D ? texSRV : nullptr
            };
            g_pd3dDeviceContext->PSSetShaderResources(0, 2, srvs);
            g_pd3dDeviceContext->RSSetState(rs_);
            g_pd3dDeviceContext->OMSetDepthStencilState(dsReadOnly_, 0);
            float bf[4] = { 0, 0, 0, 0 };
            g_pd3dDeviceContext->OMSetBlendState(blendAlpha_, bf, 0xFFFFFFFF);
            g_pd3dDeviceContext->Draw(static_cast<UINT>(verts.size()), 0);
            ID3D11ShaderResourceView* nullSRVs[2] = {};
            g_pd3dDeviceContext->PSSetShaderResources(0, 2, nullSRVs);
            g_pd3dDeviceContext->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        };

        auto emitQuad = [](std::vector<WeatherVert>& verts, const DirectX::XMFLOAT3& c,
                           const DirectX::XMFLOAT3& rightVec, const DirectX::XMFLOAT3& upVec,
                           float wCoord, const DirectX::XMFLOAT4& col) {
            DirectX::XMFLOAT3 p0 = { c.x - rightVec.x - upVec.x, c.y - rightVec.y - upVec.y, c.z - rightVec.z - upVec.z };
            DirectX::XMFLOAT3 p1 = { c.x + rightVec.x - upVec.x, c.y + rightVec.y - upVec.y, c.z + rightVec.z - upVec.z };
            DirectX::XMFLOAT3 p2 = { c.x + rightVec.x + upVec.x, c.y + rightVec.y + upVec.y, c.z + rightVec.z + upVec.z };
            DirectX::XMFLOAT3 p3 = { c.x - rightVec.x + upVec.x, c.y - rightVec.y + upVec.y, c.z - rightVec.z + upVec.z };
            verts.push_back({ p0, { 0, 1, wCoord }, col });
            verts.push_back({ p1, { 1, 1, wCoord }, col });
            verts.push_back({ p2, { 1, 0, wCoord }, col });
            verts.push_back({ p0, { 0, 1, wCoord }, col });
            verts.push_back({ p2, { 1, 0, wCoord }, col });
            verts.push_back({ p3, { 0, 0, wCoord }, col });
        };

        // 1. Retail 3D Volumetric Rain (2_VSHADER_WEATHER_RAIN + 94_PSHADER_WEATHER_RAIN)
        if (hasRain) {
            ID3D11ShaderResourceView* rainVolSRV = assets ? assets->GetOrCreateVolumeTextureSRV("WEATHER_RAIN_PC") : nullptr;
            ID3D11ShaderResourceView* rainSRV = rainVolSRV;
            bool isVol3D = (rainVolSRV != nullptr);
            if (!rainSRV && assets) rainSRV = assets->GetOrCreateStandaloneTextureSRV("WEATHER_RAIN_PC");
            if (!rainSRV && assets) rainSRV = assets->GetOrCreateStandaloneTextureSRV("WEATHER_RAIN");

            const float boxSpan = 8.0f;
            const float fadeStart = 10.0f;
            const float fadeEnd = 15.0f;
            const float maxAlpha = 0.20f;
            const float str = std::clamp(env.rainStrength, 0.0f, 1.0f);
            const int perBox = (std::max)(1, static_cast<int>(str * 96.0f));
            const float halfW = isVol3D ? 0.25f : 0.032f; // Retail RainDropSize.X = 0.5m (radius 0.25) when using 3D rain volume
            const float halfH = 0.35f + 0.45f * str;

            int bx0 = static_cast<int>(std::floor(camPos.x / boxSpan));
            int by0 = static_cast<int>(std::floor(camPos.y / boxSpan));
            int bz0 = static_cast<int>(std::floor(camPos.z / boxSpan));

            static const float kRainSpd[5] = { 1.15f, 1.42f, 1.65f, 1.85f, 1.28f };
            std::vector<WeatherVert> verts;
            verts.reserve(static_cast<size_t>(perBox * 27 * 6));

            for (int dz = -2; dz <= 2; ++dz)
            for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                float cx = (bx0 + dx + 0.5f) * boxSpan;
                float cy = (by0 + dy + 0.5f) * boxSpan;
                float cz = (bz0 + dz + 0.5f) * boxSpan;
                float dBox = std::sqrt((cx - camPos.x) * (cx - camPos.x) + (cy - camPos.y) * (cy - camPos.y) + (cz - camPos.z) * (cz - camPos.z));
                if (dBox > fadeEnd + boxSpan) continue;

                for (int i = 0; i < perBox; ++i) {
                    int bkt = i % 5;
                    float lx = (hash01(i * 1973u + 11u) - 0.5f) * boxSpan;
                    float lz = (hash01(i * 26699u + 73u) - 0.5f) * boxSpan;
                    float lyRaw = hash01(i * 9277u + 37u) * boxSpan - animTime * (12.0f * kRainSpd[bkt]);
                    float ly = std::fmod(lyRaw, boxSpan);
                    if (ly < 0.0f) ly += boxSpan;
                    ly -= boxSpan * 0.5f;

                    DirectX::XMFLOAT3 p = { cx + lx, cy + ly, cz + lz };
                    float vx = camPos.x - p.x;
                    float vy = camPos.y - p.y;
                    float vz = camPos.z - p.z;
                    float distSq = vx * vx + vy * vy + vz * vz;
                    if (distSq >= fadeEnd * fadeEnd || distSq < 0.36f) continue;
                    if (!nearMasks.empty() && isMasked(p)) continue;

                    float dist = std::sqrt(distSq);
                    float fade = 1.0f - std::clamp((dist - fadeStart) / (fadeEnd - fadeStart), 0.0f, 1.0f);

                    // Exact 2_VSHADER_WEATHER_RAIN.txt lines 56-71 volume depth selector:
                    // w = |vel| * (dot(viewDir, horizViewDir)^2) * RainVolumeDepthSelectMultiplier (0.6)
                    float horizLen = std::sqrt(vx * vx + vz * vz);
                    float horizDot = (dist > 1e-4f) ? (horizLen / dist) : 1.0f;
                    float wCoord = std::clamp(kRainSpd[bkt] * horizDot * horizDot * 0.6f, 0.0f, 1.0f);

                    DirectX::XMFLOAT4 col = { 0.88f, 0.91f, 0.95f, maxAlpha * fade };
                    DirectX::XMFLOAT3 rv = { camRight.x * halfW, camRight.y * halfW, camRight.z * halfW };
                    DirectX::XMFLOAT3 uv = { 0.0f, halfH, 0.0f };
                    emitQuad(verts, p, rv, uv, wCoord, col);
                }
            }
            drawParticleBatch(verts, rainSRV, isVol3D);
        }

        // 2. Retail Snow (8x8x8m world boxes, FadeStart=0..FadeEnd=35m, SnowMaxAlpha=0.50, WEATHER_SNOW + WeatherMasks)
        if (hasSnow) {
            ID3D11ShaderResourceView* snowSRV = assets ? assets->GetOrCreateStandaloneTextureSRV("WEATHER_SNOW") : nullptr;

            const float boxSpan = 8.0f;
            const float fadeEnd = 35.0f;
            const float maxAlpha = 0.50f;
            const float str = std::clamp(env.snowStrength, 0.0f, 1.0f);
            const int perBox = (std::max)(1, static_cast<int>(str * 96.0f));

            int bx0 = static_cast<int>(std::floor(camPos.x / boxSpan));
            int by0 = static_cast<int>(std::floor(camPos.y / boxSpan));
            int bz0 = static_cast<int>(std::floor(camPos.z / boxSpan));

            static const float kSnowSpd[5] = { 0.55f, 0.72f, 0.85f, 0.95f, 0.64f };
            std::vector<WeatherVert> verts;
            verts.reserve(static_cast<size_t>(perBox * 27 * 6));

            for (int dz = -2; dz <= 2; ++dz)
            for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                float cx = (bx0 + dx + 0.5f) * boxSpan;
                float cy = (by0 + dy + 0.5f) * boxSpan;
                float cz = (bz0 + dz + 0.5f) * boxSpan;
                for (int i = 0; i < perBox; ++i) {
                    int bkt = i % 5;
                    float phase = hash01(i * 4211u + 3u) * 6.28318f;
                    float lx = (hash01(i * 3571u + 17u) - 0.5f) * boxSpan + std::sin(animTime * 0.7f + phase) * 0.45f;
                    float lz = (hash01(i * 14741u + 89u) - 0.5f) * boxSpan + std::cos(animTime * 0.6f + phase) * 0.45f;
                    float lyRaw = hash01(i * 7919u + 53u) * boxSpan - animTime * (1.8f * kSnowSpd[bkt]);
                    float ly = std::fmod(lyRaw, boxSpan);
                    if (ly < 0.0f) ly += boxSpan;
                    ly -= boxSpan * 0.5f;

                    DirectX::XMFLOAT3 p = { cx + lx, cy + ly, cz + lz };
                    float distSq = (p.x - camPos.x) * (p.x - camPos.x) + (p.y - camPos.y) * (p.y - camPos.y) + (p.z - camPos.z) * (p.z - camPos.z);
                    if (distSq >= fadeEnd * fadeEnd || distSq < 0.64f) continue;
                    if (!nearMasks.empty() && isMasked(p)) continue;
                    float dist = std::sqrt(distSq);
                    float fade = 1.0f - std::clamp(dist / fadeEnd, 0.0f, 1.0f);
                    float sz = 0.045f + 0.025f * hash01(i * 997u + 5u);
                    DirectX::XMFLOAT4 col = { 0.96f, 0.97f, 1.0f, maxAlpha * fade };
                    DirectX::XMFLOAT3 rv = { camRight.x * sz, camRight.y * sz, camRight.z * sz };
                    DirectX::XMFLOAT3 uv = { camUp.x * sz, camUp.y * sz, camUp.z * sz };
                    emitQuad(verts, p, rv, uv, 0.0f, col);
                }
            }
            drawParticleBatch(verts, snowSRV, false);
        }

        // 3. Exact Retail 3D Volumetric Mist (1_VSHADER_MIST + 96_PSHADER_MIST):
        //    Samples true 3D ID3D11Texture3D MIST_ALPHA_PC at 4 depth-projected layers (5, 7, 8, 9 * 0.1),
        //    hierarchically lerping all 4 layers using the BLUE (.b / .z) channel!
        if (hasMist) {
            ID3D11ShaderResourceView* mistVolSRV = assets ? assets->GetOrCreateVolumeTextureSRV("MIST_ALPHA_PC") : nullptr;
            bool isVol3D = (mistVolSRV != nullptr);
            ID3D11ShaderResourceView* mistSRV = mistVolSRV;
            if (!mistSRV && assets) mistSRV = assets->GetOrCreateStandaloneTextureSRV("MIST_ALPHA_PC");
            if (!mistSRV && assets) mistSRV = assets->GetOrCreateStandaloneTextureSRV("MIST_ALPHA");

            struct MistCB {
                DirectX::XMMATRIX invViewT;
                float mistColor[4]; // rgb = MistEffectColour, a = MistMaxAlpha * 0.40
                float scroll[4];    // xyz = wind scroll, w = hasTex
            };
            D3D11_MAPPED_SUBRESOURCE mc = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(mistCB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mc))) {
                auto* c = reinterpret_cast<MistCB*>(mc.pData);
                c->invViewT = DirectX::XMMatrixTranspose(invView);
                c->mistColor[0] = env.mistColor.x;
                c->mistColor[1] = env.mistColor.y;
                c->mistColor[2] = env.mistColor.z;
                c->mistColor[3] = std::clamp(env.mistMaxAlpha * 0.40f, 0.0f, 0.65f);
                c->scroll[0] = animTime * 0.45f;
                c->scroll[1] = 0.0f;
                c->scroll[2] = animTime * 0.30f;
                c->scroll[3] = mistSRV ? 1.0f : 0.0f;
                g_pd3dDeviceContext->Unmap(mistCB_, 0);
            }
            g_pd3dDeviceContext->IASetInputLayout(nullptr);
            g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            g_pd3dDeviceContext->VSSetShader(vsMist_, nullptr, 0);
            g_pd3dDeviceContext->PSSetShader(isVol3D ? psMist3D_ : psMist2D_, nullptr, 0);
            g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &mistCB_);
            g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &mistCB_);
            g_pd3dDeviceContext->PSSetSamplers(0, 1, &sampMirror_);
            ID3D11ShaderResourceView* mistSrvs[2] = {
                isVol3D ? mistSRV : nullptr,
                isVol3D ? nullptr : mistSRV
            };
            g_pd3dDeviceContext->PSSetShaderResources(0, 2, mistSrvs);
            g_pd3dDeviceContext->RSSetState(rs_);
            g_pd3dDeviceContext->OMSetDepthStencilState(dsOff_, 0);
            float bf[4] = { 0, 0, 0, 0 };
            g_pd3dDeviceContext->OMSetBlendState(blendAlpha_, bf, 0xFFFFFFFF);
            g_pd3dDeviceContext->Draw(3, 0);
            ID3D11ShaderResourceView* nullMistSrvs[2] = {};
            g_pd3dDeviceContext->PSSetShaderResources(0, 2, nullMistSrvs);
            g_pd3dDeviceContext->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        }
    }

private:
    bool EnsureInitialized() {
        if (initialized_) return true;
        if (!g_pd3dDevice) return false;

        static const char* kParticleHLSL = R"(
            cbuffer ParticleCB : register(b0) { matrix ViewProj; float4 Flags; };
            Texture2D ParticleTex2D : register(t0);
            Texture3D RainVolTex3D  : register(t1);
            SamplerState LinearSamp : register(s0);
            struct VSIn { float3 pos : POSITION; float3 uvw : TEXCOORD0; float4 col : COLOR0; };
            struct PSIn { float4 svPos : SV_POSITION; float3 uvw : TEXCOORD0; float4 col : COLOR0; };
            PSIn VSMain(VSIn i) {
                PSIn o;
                o.svPos = mul(float4(i.pos, 1.0f), ViewProj);
                o.uvw = i.uvw;
                o.col = i.col;
                return o;
            }
            float4 PS2D(PSIn i) : SV_TARGET {
                if (Flags.x > 0.5f) {
                    float4 t = ParticleTex2D.Sample(LinearSamp, i.uvw.xy);
                    float texAlpha = (t.a < 0.98f) ? t.a : max(t.r, max(t.g, t.b));
                    float a = texAlpha * i.col.a;
                    clip(a - 0.004f);
                    return float4(t.rgb * i.col.rgb, a);
                }
                float2 d = i.uvw.xy * 2.0f - 1.0f;
                float soft = saturate(1.0f - dot(d, d));
                return float4(i.col.rgb, i.col.a * soft * soft);
            }
            // Exact 94_PSHADER_WEATHER_RAIN sampling true 3D WEATHER_RAIN_PC volume
            float4 PSRain3D(PSIn i) : SV_TARGET {
                float4 t = RainVolTex3D.Sample(LinearSamp, i.uvw);
                float texAlpha = (t.a < 0.98f) ? t.a : max(t.r, max(t.g, t.b));
                float a = texAlpha * i.col.a;
                clip(a - 0.004f);
                return float4(t.rgb * i.col.rgb, a);
            }
        )";

        static const char* kMistHLSL = R"(
            cbuffer MistCB : register(b0) {
                matrix InvView;
                float4 MistColor; // rgb = MistEffectColour, a = MistMaxAlpha * 0.40
                float4 Scroll;    // xyz = wind scroll, w = hasTex
            };
            Texture3D MistVolTex : register(t0);
            Texture2D MistTex2D  : register(t1);
            SamplerState MirrorSamp : register(s0);
            struct VSOut {
                float4 pos : SV_POSITION;
                float2 ndc : TEXCOORD0;
            };
            VSOut VSMist(uint id : SV_VertexID) {
                VSOut o;
                float2 uv = float2((id << 1) & 2, id & 2);
                o.ndc = uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f);
                o.pos = float4(o.ndc, 0.0f, 1.0f);
                return o;
            }
            // Exact 1_VSHADER_MIST projection into 3D world space * MistTextureSpan(0.1)
            float3 ComputeMistUVW(float2 ndc, float3 span) {
                float4 viewPt = float4(ndc.x * span.x, ndc.y * span.y, 1.0f + span.z * 8.0f, 1.0f);
                float3 wp = mul(viewPt, InvView).xyz;
                // Fable Z-up volume coords (X, Z_fable->Y_dx, Y_fable->Z_dx) + wind drift * 0.1
                return float3(wp.x + Scroll.x, wp.z + Scroll.z, wp.y + span.z * 3.0f) * 0.1f;
            }
            float4 PSMist3D(VSOut i) : SV_TARGET {
                if (Scroll.w < 0.5f) return float4(MistColor.rgb, MistColor.a * 0.35f);
                float4 t0 = MistVolTex.Sample(MirrorSamp, ComputeMistUVW(i.ndc, float3(5.0f, 5.0f, 0.0f)));
                float4 t1 = MistVolTex.Sample(MirrorSamp, ComputeMistUVW(i.ndc, float3(7.0f, 7.0f, 0.1f)));
                float4 t2 = MistVolTex.Sample(MirrorSamp, ComputeMistUVW(i.ndc, float3(8.0f, 8.0f, 0.2f)));
                float4 t3 = MistVolTex.Sample(MirrorSamp, ComputeMistUVW(i.ndc, float3(9.0f, 9.0f, 0.3f)));
                // Exact 96_PSHADER_MIST hierarchical lerp driven by .b (.z)
                float4 r0 = lerp(t1, t0, saturate(t0.b));
                r0 = lerp(t2, r0, saturate(r0.b));
                r0 = lerp(t3, r0, saturate(r0.b));
                return float4(MistColor.rgb * r0.rgb, saturate(MistColor.a * r0.b));
            }
            float4 SampleMist2D(float2 ndc, float3 span) {
                float3 uvw = ComputeMistUVW(ndc, span);
                return MistTex2D.Sample(MirrorSamp, float2(uvw.x + uvw.y * 0.35f, uvw.z));
            }
            float4 PSMist2D(VSOut i) : SV_TARGET {
                if (Scroll.w < 0.5f) return float4(MistColor.rgb, MistColor.a * 0.35f);
                float4 t0 = SampleMist2D(i.ndc, float3(5.0f, 5.0f, 0.0f));
                float4 t1 = SampleMist2D(i.ndc, float3(7.0f, 7.0f, 0.1f));
                float4 t2 = SampleMist2D(i.ndc, float3(8.0f, 8.0f, 0.2f));
                float4 t3 = SampleMist2D(i.ndc, float3(9.0f, 9.0f, 0.3f));
                float4 r0 = lerp(t1, t0, saturate(t0.b));
                r0 = lerp(t2, r0, saturate(r0.b));
                r0 = lerp(t3, r0, saturate(r0.b));
                return float4(MistColor.rgb * r0.rgb, saturate(MistColor.a * r0.b));
            }
        )";

        auto compile = [](const char* src, const char* entry, const char* target, ID3DBlob** out) -> bool {
            ID3DBlob* err = nullptr;
            HRESULT hr = D3DCompile(src, strlen(src), nullptr, nullptr, nullptr, entry, target, 0, 0, out, &err);
            if (err) err->Release();
            return SUCCEEDED(hr);
        };

        ID3DBlob* bVS = nullptr, *bPS2D = nullptr, *bPS3D = nullptr;
        ID3DBlob* bMVS = nullptr, *bMPS3D = nullptr, *bMPS2D = nullptr;
        if (!compile(kParticleHLSL, "VSMain", "vs_4_0", &bVS) ||
            !compile(kParticleHLSL, "PS2D", "ps_4_0", &bPS2D) ||
            !compile(kParticleHLSL, "PSRain3D", "ps_4_0", &bPS3D) ||
            !compile(kMistHLSL, "VSMist", "vs_4_0", &bMVS) ||
            !compile(kMistHLSL, "PSMist3D", "ps_4_0", &bMPS3D) ||
            !compile(kMistHLSL, "PSMist2D", "ps_4_0", &bMPS2D)) {
            if (bVS) bVS->Release(); if (bPS2D) bPS2D->Release(); if (bPS3D) bPS3D->Release();
            if (bMVS) bMVS->Release(); if (bMPS3D) bMPS3D->Release(); if (bMPS2D) bMPS2D->Release();
            return false;
        }
        g_pd3dDevice->CreateVertexShader(bVS->GetBufferPointer(), bVS->GetBufferSize(), nullptr, &vs_);
        g_pd3dDevice->CreatePixelShader(bPS2D->GetBufferPointer(), bPS2D->GetBufferSize(), nullptr, &psParticle2D_);
        g_pd3dDevice->CreatePixelShader(bPS3D->GetBufferPointer(), bPS3D->GetBufferSize(), nullptr, &psRain3D_);
        g_pd3dDevice->CreateVertexShader(bMVS->GetBufferPointer(), bMVS->GetBufferSize(), nullptr, &vsMist_);
        g_pd3dDevice->CreatePixelShader(bMPS3D->GetBufferPointer(), bMPS3D->GetBufferSize(), nullptr, &psMist3D_);
        g_pd3dDevice->CreatePixelShader(bMPS2D->GetBufferPointer(), bMPS2D->GetBufferSize(), nullptr, &psMist2D_);

        D3D11_INPUT_ELEMENT_DESC il[3] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 }
        };
        g_pd3dDevice->CreateInputLayout(il, 3, bVS->GetBufferPointer(), bVS->GetBufferSize(), &layout_);
        bVS->Release(); bPS2D->Release(); bPS3D->Release();
        bMVS->Release(); bMPS3D->Release(); bMPS2D->Release();

        D3D11_BUFFER_DESC cbd = {};
        cbd.ByteWidth = sizeof(DirectX::XMMATRIX) + 16;
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_pd3dDevice->CreateBuffer(&cbd, nullptr, &cb_);

        cbd.ByteWidth = sizeof(DirectX::XMMATRIX) + 32;
        g_pd3dDevice->CreateBuffer(&cbd, nullptr, &mistCB_);

        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        g_pd3dDevice->CreateSamplerState(&sd, &sampWrap_);

        // Retail rain volume sampler: WRAP on U/V, CLAMP on W (engine_weather_renderer.cpp:861-863)
        sd.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        g_pd3dDevice->CreateSamplerState(&sd, &sampRain3D_);

        // Retail mist volume sampler: MIRROR on U/V/W (engine_weather_renderer.cpp:881-883)
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_MIRROR;
        g_pd3dDevice->CreateSamplerState(&sd, &sampMirror_);

        D3D11_RASTERIZER_DESC rd = {};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        g_pd3dDevice->CreateRasterizerState(&rd, &rs_);

        D3D11_DEPTH_STENCIL_DESC dsd = {};
        dsd.DepthEnable = TRUE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dsd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &dsReadOnly_);

        dsd.DepthEnable = FALSE;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &dsOff_);

        D3D11_BLEND_DESC bd = {};
        bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        g_pd3dDevice->CreateBlendState(&bd, &blendAlpha_);

        initialized_ = (vs_ && psParticle2D_ && psRain3D_ && vsMist_ && psMist3D_ && psMist2D_ && layout_ && cb_ && mistCB_);
        return initialized_;
    }

    bool initialized_ = false;
    ID3D11VertexShader* vs_ = nullptr;
    ID3D11PixelShader* psParticle2D_ = nullptr;
    ID3D11PixelShader* psRain3D_ = nullptr;
    ID3D11VertexShader* vsMist_ = nullptr;
    ID3D11PixelShader* psMist3D_ = nullptr;
    ID3D11PixelShader* psMist2D_ = nullptr;
    ID3D11InputLayout* layout_ = nullptr;
    ID3D11Buffer* cb_ = nullptr;
    ID3D11Buffer* mistCB_ = nullptr;
    ID3D11Buffer* vb_ = nullptr;
    UINT vbCapBytes_ = 0;
    ID3D11SamplerState* sampWrap_ = nullptr;
    ID3D11SamplerState* sampRain3D_ = nullptr;
    ID3D11SamplerState* sampMirror_ = nullptr;
    ID3D11RasterizerState* rs_ = nullptr;
    ID3D11DepthStencilState* dsReadOnly_ = nullptr;
    ID3D11DepthStencilState* dsOff_ = nullptr;
    ID3D11BlendState* blendAlpha_ = nullptr;
    float flashTimer_ = 0.0f;
    float cooldown_ = 1.0f;
    uint32_t rng_ = 0x1234ABCDu;
};

} // namespace WorldEditor
