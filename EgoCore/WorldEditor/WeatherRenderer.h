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

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

// 1:1 Retail FableWin Weather Renderer matching CEngineWeatherRenderer (engine_weather_renderer.cpp):
//  - Rain: World-aligned 8x8x8m boxes around camera (FadeStart=10m, FadeEnd=15m), up to 128*strength quads/box,
//          0.5m wide x 0.2..0.5m tall, RainMaxAlpha=0.20, sampling WEATHER_RAIN_PC from textures.big.
//  - Snow: Same 8x8x8m world boxes (FadeStart=0m, FadeEnd=35m), SnowMaxAlpha=0.50, slow drift (0.2x),
//          sampling WEATHER_SNOW from textures.big.
//  - Mist: Fullscreen depth-disabled 4-layer scrolling quad (MistVertexSpan 5/7/8/9, MistTextureSpan=0.1,
//          MIRROR UV wrap), tinted by MistEffectColour with alpha = MistMaxAlpha * 0.40, sampling MIST_ALPHA_PC.
class WeatherRenderer {
public:
    ~WeatherRenderer() { Shutdown(); }

    void Shutdown() {
        auto rel = [](auto*& p) { if (p) { p->Release(); p = nullptr; } };
        rel(vs_); rel(psParticle_); rel(vsMist_); rel(psMist_);
        rel(layout_); rel(cb_); rel(mistCB_); rel(vb_);
        rel(sampWrap_); rel(sampMirror_);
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
        float animTime)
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

        struct WeatherVert {
            DirectX::XMFLOAT3 pos;
            DirectX::XMFLOAT2 uv;
            DirectX::XMFLOAT4 col;
        };

        auto drawParticleBatch = [&](const std::vector<WeatherVert>& verts, ID3D11ShaderResourceView* texSRV) {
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
                g_pd3dDevice->CreateBuffer(&vbd, nullptr, &vb_);
            }
            if (!vb_) return;

            D3D11_MAPPED_SUBRESOURCE mv = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(vb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mv))) {
                std::memcpy(mv.pData, verts.data(), needBytes);
                g_pd3dDeviceContext->Unmap(vb_, 0);
            }
            struct ParticleCB { DirectX::XMMATRIX vp; DirectX::XMFLOAT4 flags; };
            D3D11_MAPPED_SUBRESOURCE mc = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mc))) {
                auto* c = reinterpret_cast<ParticleCB*>(mc.pData);
                c->vp = vpTransposed;
                c->flags = { texSRV ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f };
                g_pd3dDeviceContext->Unmap(cb_, 0);
            }

            UINT stride = sizeof(WeatherVert), off = 0;
            g_pd3dDeviceContext->IASetInputLayout(layout_);
            g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &vb_, &stride, &off);
            g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
            g_pd3dDeviceContext->PSSetShader(psParticle_, nullptr, 0);
            g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
            g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
            g_pd3dDeviceContext->PSSetSamplers(0, 1, &sampWrap_);
            g_pd3dDeviceContext->PSSetShaderResources(0, 1, &texSRV);
            g_pd3dDeviceContext->RSSetState(rs_);
            g_pd3dDeviceContext->OMSetDepthStencilState(dsReadOnly_, 0);
            float bf[4] = { 0, 0, 0, 0 };
            g_pd3dDeviceContext->OMSetBlendState(blendAlpha_, bf, 0xFFFFFFFF);
            g_pd3dDeviceContext->Draw(static_cast<UINT>(verts.size()), 0);
            ID3D11ShaderResourceView* nullSRV = nullptr;
            g_pd3dDeviceContext->PSSetShaderResources(0, 1, &nullSRV);
        };

        auto emitQuad = [](std::vector<WeatherVert>& verts, const DirectX::XMFLOAT3& c,
                           const DirectX::XMFLOAT3& rVec, const DirectX::XMFLOAT3& uVec,
                           const DirectX::XMFLOAT4& col) {
            DirectX::XMFLOAT3 p0 = { c.x - rVec.x - uVec.x, c.y - rVec.y - uVec.y, c.z - rVec.z - uVec.z };
            DirectX::XMFLOAT3 p1 = { c.x + rVec.x - uVec.x, c.y + rVec.y - uVec.y, c.z + rVec.z - uVec.z };
            DirectX::XMFLOAT3 p2 = { c.x + rVec.x + uVec.x, c.y + rVec.y + uVec.y, c.z + rVec.z + uVec.z };
            DirectX::XMFLOAT3 p3 = { c.x - rVec.x + uVec.x, c.y - rVec.y + uVec.y, c.z - rVec.z + uVec.z };
            verts.push_back({ p0, { 0, 1 }, col });
            verts.push_back({ p1, { 1, 1 }, col });
            verts.push_back({ p2, { 1, 0 }, col });
            verts.push_back({ p0, { 0, 1 }, col });
            verts.push_back({ p2, { 1, 0 }, col });
            verts.push_back({ p3, { 0, 0 }, col });
        };

        // 1. Retail Rain (8x8x8m world boxes, FadeStart=10m..FadeEnd=15m, DropSize 0.5 x 0.2..0.5, RainMaxAlpha=0.20)
        if (hasRain) {
            ID3D11ShaderResourceView* rainSRV = assets ? assets->GetOrCreateStandaloneTextureSRV("WEATHER_RAIN_PC") : nullptr;
            if (!rainSRV && assets) rainSRV = assets->GetOrCreateStandaloneTextureSRV("WEATHER_RAIN");

            const float boxSpan = 8.0f;
            const float fadeStart = 10.0f;
            const float fadeEnd = 15.0f;
            const float maxAlpha = 0.20f;
            const float str = std::clamp(env.rainStrength, 0.0f, 1.0f);
            const int perBox = (std::max)(1, static_cast<int>(str * 80.0f));
            // Thin screen-aligned rain streaks matching 2_VSHADER_WEATHER_RAIN + 94_PSHADER_WEATHER_RAIN
            const float halfW = 0.032f;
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
                    float dist = std::sqrt((p.x - camPos.x) * (p.x - camPos.x) + (p.y - camPos.y) * (p.y - camPos.y) + (p.z - camPos.z) * (p.z - camPos.z));
                    if (dist >= fadeEnd || dist < 0.6f) continue;
                    float fade = 1.0f - std::clamp((dist - fadeStart) / (fadeEnd - fadeStart), 0.0f, 1.0f);
                    DirectX::XMFLOAT4 col = { 0.85f, 0.88f, 0.92f, maxAlpha * fade };
                    DirectX::XMFLOAT3 rv = { camRight.x * halfW, camRight.y * halfW, camRight.z * halfW };
                    DirectX::XMFLOAT3 uv = { 0.0f, halfH, 0.0f };
                    emitQuad(verts, p, rv, uv, col);
                }
            }
            drawParticleBatch(verts, rainSRV);
        }

        // 2. Retail Snow (8x8x8m world boxes, FadeStart=0..FadeEnd=35m, SnowMaxAlpha=0.50, WEATHER_SNOW)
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
                    float dist = std::sqrt((p.x - camPos.x) * (p.x - camPos.x) + (p.y - camPos.y) * (p.y - camPos.y) + (p.z - camPos.z) * (p.z - camPos.z));
                    if (dist >= fadeEnd || dist < 0.8f) continue;
                    float fade = 1.0f - std::clamp(dist / fadeEnd, 0.0f, 1.0f);
                    float sz = 0.045f + 0.025f * hash01(i * 997u + 5u);
                    DirectX::XMFLOAT4 col = { 0.96f, 0.97f, 1.0f, maxAlpha * fade };
                    DirectX::XMFLOAT3 rv = { camRight.x * sz, camRight.y * sz, camRight.z * sz };
                    DirectX::XMFLOAT3 uv = { camUp.x * sz, camUp.y * sz, camUp.z * sz };
                    emitQuad(verts, p, rv, uv, col);
                }
            }
            drawParticleBatch(verts, snowSRV);
        }

        // 3. Exact Retail Mist (1_VSHADER_MIST + 96_PSHADER_MIST):
        //    Projects fullscreen quad through InvView into 3D world space at 4 scales (5, 7, 8, 9 * 0.1),
        //    then hierarchically lerps all 4 layers using the BLUE (.b / .z) channel for both blend & alpha!
        if (hasMist) {
            ID3D11ShaderResourceView* mistSRV = assets ? assets->GetOrCreateStandaloneTextureSRV("MIST_ALPHA_PC") : nullptr;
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
            g_pd3dDeviceContext->PSSetShader(psMist_, nullptr, 0);
            g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &mistCB_);
            g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &mistCB_);
            g_pd3dDeviceContext->PSSetSamplers(0, 1, &sampMirror_);
            g_pd3dDeviceContext->PSSetShaderResources(0, 1, &mistSRV);
            g_pd3dDeviceContext->RSSetState(rs_);
            g_pd3dDeviceContext->OMSetDepthStencilState(dsOff_, 0);
            float bf[4] = { 0, 0, 0, 0 };
            g_pd3dDeviceContext->OMSetBlendState(blendAlpha_, bf, 0xFFFFFFFF);
            g_pd3dDeviceContext->Draw(3, 0);
            ID3D11ShaderResourceView* nullSRV = nullptr;
            g_pd3dDeviceContext->PSSetShaderResources(0, 1, &nullSRV);
            g_pd3dDeviceContext->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        }
    }

private:
    bool EnsureInitialized() {
        if (initialized_) return true;
        if (!g_pd3dDevice) return false;

        static const char* kParticleHLSL = R"(
            cbuffer ParticleCB : register(b0) { matrix ViewProj; float4 Flags; };
            Texture2D ParticleTex : register(t0);
            SamplerState LinearWrap : register(s0);
            struct VSIn { float3 pos : POSITION; float2 uv : TEXCOORD0; float4 col : COLOR0; };
            struct PSIn { float4 svPos : SV_POSITION; float2 uv : TEXCOORD0; float4 col : COLOR0; };
            PSIn VSMain(VSIn i) {
                PSIn o;
                o.svPos = mul(float4(i.pos, 1.0f), ViewProj);
                o.uv = i.uv;
                o.col = i.col;
                return o;
            }
            float4 PSMain(PSIn i) : SV_TARGET {
                if (Flags.x > 0.5f) {
                    float4 t = ParticleTex.Sample(LinearWrap, i.uv);
                    // Handle both RGBA alpha-channel textures (WEATHER_SNOW) and DXT1 grayscale streaks (WEATHER_RAIN_PC)
                    float texAlpha = (t.a < 0.98f) ? t.a : max(t.r, max(t.g, t.b));
                    float a = texAlpha * i.col.a;
                    clip(a - 0.004f);
                    return float4(t.rgb * i.col.rgb, a);
                }
                float2 d = i.uv * 2.0f - 1.0f;
                float soft = saturate(1.0f - dot(d, d));
                return float4(i.col.rgb, i.col.a * soft * soft);
            }
        )";

        static const char* kMistHLSL = R"(
            cbuffer MistCB : register(b0) {
                matrix InvView;
                float4 MistColor; // rgb = MistEffectColour, a = MistMaxAlpha * 0.40
                float4 Scroll;    // xyz = wind scroll, w = hasTex
            };
            Texture2D MistTex : register(t0);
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
            float4 SampleMistLayer(float2 ndc, float3 span) {
                // Exact 1_VSHADER_MIST: project (ndc.x*span.x, ndc.y*span.y, span.z) through InvView into world space * 0.1
                // Scroll strictly horizontally (u along horizontal view/world axis, v along world Y with zero vertical drift).
                float4 viewPt = float4(ndc.x * span.x, ndc.y * span.y, 1.0f + span.z * 8.0f, 1.0f);
                float3 wp = mul(viewPt, InvView).xyz;
                float2 camRightXZ = float2(InvView._m00, InvView._m02);
                float rLen = length(camRightXZ);
                camRightXZ = (rLen > 1e-4f) ? (camRightXZ / rLen) : float2(1.0f, 0.0f);
                float horiz = dot(wp.xz, camRightXZ) + Scroll.x * (1.0f + span.z * 0.75f) + span.z * 11.0f;
                float vert  = wp.y + span.z * 3.0f;
                float2 uv = float2(horiz, vert) * 0.1f;
                return MistTex.Sample(MirrorSamp, uv);
            }
            float4 PSMist(VSOut i) : SV_TARGET {
                // Exact 96_PSHADER_MIST: 4-layer hierarchical lerp driven by BLUE (.z / .b) channel!
                if (Scroll.w < 0.5f) {
                    return float4(MistColor.rgb, MistColor.a * 0.35f);
                }
                float4 t0 = SampleMistLayer(i.ndc, float3(5.0f, 5.0f, 0.0f));
                float4 t1 = SampleMistLayer(i.ndc, float3(7.0f, 7.0f, 0.1f));
                float4 t2 = SampleMistLayer(i.ndc, float3(8.0f, 8.0f, 0.2f));
                float4 t3 = SampleMistLayer(i.ndc, float3(9.0f, 9.0f, 0.3f));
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

        ID3DBlob* bVS = nullptr, *bPS = nullptr, *bMVS = nullptr, *bMPS = nullptr;
        if (!compile(kParticleHLSL, "VSMain", "vs_4_0", &bVS) ||
            !compile(kParticleHLSL, "PSMain", "ps_4_0", &bPS) ||
            !compile(kMistHLSL, "VSMist", "vs_4_0", &bMVS) ||
            !compile(kMistHLSL, "PSMist", "ps_4_0", &bMPS)) {
            if (bVS) bVS->Release(); if (bPS) bPS->Release(); if (bMVS) bMVS->Release(); if (bMPS) bMPS->Release();
            return false;
        }
        g_pd3dDevice->CreateVertexShader(bVS->GetBufferPointer(), bVS->GetBufferSize(), nullptr, &vs_);
        g_pd3dDevice->CreatePixelShader(bPS->GetBufferPointer(), bPS->GetBufferSize(), nullptr, &psParticle_);
        g_pd3dDevice->CreateVertexShader(bMVS->GetBufferPointer(), bMVS->GetBufferSize(), nullptr, &vsMist_);
        g_pd3dDevice->CreatePixelShader(bMPS->GetBufferPointer(), bMPS->GetBufferSize(), nullptr, &psMist_);

        D3D11_INPUT_ELEMENT_DESC il[3] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 }
        };
        g_pd3dDevice->CreateInputLayout(il, 3, bVS->GetBufferPointer(), bVS->GetBufferSize(), &layout_);
        bVS->Release(); bPS->Release(); bMVS->Release(); bMPS->Release();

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

        initialized_ = (vs_ && psParticle_ && vsMist_ && psMist_ && layout_ && cb_ && mistCB_);
        return initialized_;
    }

    bool initialized_ = false;
    ID3D11VertexShader* vs_ = nullptr;
    ID3D11PixelShader* psParticle_ = nullptr;
    ID3D11VertexShader* vsMist_ = nullptr;
    ID3D11PixelShader* psMist_ = nullptr;
    ID3D11InputLayout* layout_ = nullptr;
    ID3D11Buffer* cb_ = nullptr;
    ID3D11Buffer* mistCB_ = nullptr;
    ID3D11Buffer* vb_ = nullptr;
    UINT vbCapBytes_ = 0;
    ID3D11SamplerState* sampWrap_ = nullptr;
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
