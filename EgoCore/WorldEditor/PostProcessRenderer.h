#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include "EnvironmentSystem.h"

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

// Exact retail Fable CEngineColourFilterSettings (engine_screen_effect_colour_filter.cpp)
struct ScreenColourFilterSettings {
    float alpha = 0.0f;            // 0 = off, 1 = full effect
    float saturation = 1.0f;       // 0 = grayscale, 1 = full color
    float contrast = 0.0f;         // -1..1 (0 = neutral)
    float brightness = 0.0f;       // -0.5..0.5 (0 = neutral)
    float tint[3] = { 1.0f, 1.0f, 1.0f };
};

// 1:1 Retail Fable (TLC) Screen-Space Post-Process Suite:
//  - Colour Filter (70_PSHADER_SCREEN_FX_COLOUR_FILTER, engine_screen_effect_colour_filter.cpp)
//  - Screen Displacement / Heat Haze Refraction (63_PSHADER_SCREEN_FX_DISPLACEMENT, engine_screen_effect_displacement_renderer.cpp)
//  - Glow / Bloom (64/65/66/57_PSHADER_*, engine_screen_effect_glow_renderer.cpp)
class PostProcessRenderer {
public:
    ~PostProcessRenderer() { Shutdown(); }

    void Shutdown() {
        auto rel = [](auto*& p) { if (p) { p->Release(); p = nullptr; } };
        rel(vs_); rel(psThresh_); rel(psBlur_); rel(psApply_);
        rel(psColourFilter_); rel(psDisplacement_);
        rel(cb_); rel(sampler_); rel(rs_); rel(dsOff_);
        rel(blendAlpha_); rel(blendAdd_); rel(blendSub_);
        rel(tex256_); rel(rtv256_); rel(srv256_);
        rel(tex64A_); rel(rtv64A_); rel(srv64A_);
        rel(tex64B_); rel(rtv64B_); rel(srv64B_);
        ReleaseScreenTargets();
        initialized_ = false;
    }

    bool EnsureInitialized() {
        if (initialized_) return true;
        if (!g_pd3dDevice) return false;

        static const char* kGlowHLSL = R"(
            cbuffer GlowCB : register(b0) {
                float4 ThresholdParams; // rgb = effective c0 threshold dot weights, w = unused
                float4 BloomParams;     // rgb = GlowBloomColor * abs(GlowBloomScale) * 8.0, w = MotionBlur alpha (1 - glowMotionBlur)
                float4 Tap01;           // xy = tap 0 offset, zw = tap 1 offset
                float4 Tap23;           // xy = tap 2 offset, zw = tap 3 offset
            };
            Texture2D SrcTex : register(t0);
            Texture2D DispTex : register(t1);
            SamplerState LinearSamp : register(s0);

            struct VSOut {
                float4 pos : SV_POSITION;
                float2 uv  : TEXCOORD0;
            };

            VSOut VSMain(uint id : SV_VertexID) {
                VSOut o;
                o.uv = float2((id << 1) & 2, id & 2);
                o.pos = float4(o.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
                return o;
            }

            // Exact 64_PSHADER_SCREEN_FX_GLOW / 65_PSHADER_SCREEN_FX_GLOW_NEG:
            //   dp3_sat r0.xyz, t0, c0
            //   mul_x2_sat r0.xyz, r0, r0
            //   mul r0.xyz, r0, r0
            //   mul r0.xyz, t0, r0
            //   mov r0.w, c1.w
            float4 PSThreshold(VSOut i) : SV_TARGET {
                float3 rgb = SrcTex.Sample(LinearSamp, i.uv).rgb;
                float lum = saturate(dot(rgb, ThresholdParams.rgb));
                lum = saturate(lum * lum * 2.0f);
                lum = lum * lum;
                return float4(rgb * lum, saturate(BloomParams.w));
            }

            // Exact 66_PSHADER_SCREEN_FX_GLOW_BLUR:
            //   mul r0, t1, c0 (0.33)
            //   mad_sat r0, t2, c0, r0
            //   mad_sat r0, t3, c0, r0
            //   sub_d2 r1, t0, r0
            //   add_sat r0, r0, r1
            float4 PSBlur(VSOut i) : SV_TARGET {
                float4 t0 = SrcTex.Sample(LinearSamp, i.uv + Tap01.xy);
                float4 t1 = SrcTex.Sample(LinearSamp, i.uv + Tap01.zw);
                float4 t2 = SrcTex.Sample(LinearSamp, i.uv + Tap23.xy);
                float4 t3 = SrcTex.Sample(LinearSamp, i.uv + Tap23.zw);
                float4 r0 = saturate(t1 * 0.33f + t2 * 0.33f + t3 * 0.33f);
                float4 r1 = (t0 - r0) * 0.5f;
                return saturate(r0 + r1);
            }

            // Exact 57_PSHADER_TEXTURE_APPLY_GLOW: mul r0, t0, c0 (c0 = Intensity * 8.0f)
            float4 PSApply(VSOut i) : SV_TARGET {
                float3 glow = SrcTex.Sample(LinearSamp, i.uv).rgb;
                return float4(glow * BloomParams.rgb, 1.0f);
            }

            // Exact 70_PSHADER_SCREEN_FX_COLOUR_FILTER (engine_screen_effect_colour_filter.cpp:154-170)
            //   ThresholdParams = (GrayRGBWeights, saturation)
            //   BloomParams     = (tint * mult, 1 - saturation)
            //   Tap01           = (tint * (base + 0.5), alpha)
            float4 PSColourFilter(VSOut i) : SV_TARGET {
                float3 src = SrcTex.Sample(LinearSamp, i.uv).rgb;
                float gray = saturate(dot(src, ThresholdParams.rgb));
                float3 satCol = saturate(BloomParams.w * gray.xxx + ThresholdParams.w * src);
                float3 filtered = saturate((satCol * BloomParams.rgb + (Tap01.rgb - 0.5f)) * 2.0f);
                return float4(lerp(src, filtered, saturate(Tap01.w)), 1.0f);
            }

            // Exact 63_PSHADER_SCREEN_FX_DISPLACEMENT (engine_screen_effect_displacement_renderer.cpp:340-389)
            //   BloomParams.x = DisplaceAmount (UV distortion scale)
            float4 PSDisplacement(VSOut i) : SV_TARGET {
                float4 d = DispTex.Sample(LinearSamp, i.uv);
                clip(d.a - 0.004f);
                float2 ofs = (d.rg - 0.5f) * (BloomParams.x * d.a);
                float3 warped = SrcTex.Sample(LinearSamp, clamp(i.uv + ofs, 0.002f, 0.998f)).rgb;
                return float4(warped, saturate(d.a));
            }
        )";

        auto compile = [](const char* entry, const char* target, ID3DBlob** out) -> bool {
            ID3DBlob* err = nullptr;
            HRESULT hr = D3DCompile(kGlowHLSL, strlen(kGlowHLSL), nullptr, nullptr, nullptr, entry, target, 0, 0, out, &err);
            if (err) err->Release();
            return SUCCEEDED(hr);
        };

        ID3DBlob* bVS = nullptr, *bT = nullptr, *bB = nullptr, *bA = nullptr, *bCF = nullptr, *bDP = nullptr;
        if (!compile("VSMain", "vs_4_0", &bVS) ||
            !compile("PSThreshold", "ps_4_0", &bT) ||
            !compile("PSBlur", "ps_4_0", &bB) ||
            !compile("PSApply", "ps_4_0", &bA) ||
            !compile("PSColourFilter", "ps_4_0", &bCF) ||
            !compile("PSDisplacement", "ps_4_0", &bDP)) {
            if (bVS) bVS->Release(); if (bT) bT->Release(); if (bB) bB->Release();
            if (bA) bA->Release(); if (bCF) bCF->Release(); if (bDP) bDP->Release();
            return false;
        }
        g_pd3dDevice->CreateVertexShader(bVS->GetBufferPointer(), bVS->GetBufferSize(), nullptr, &vs_);
        g_pd3dDevice->CreatePixelShader(bT->GetBufferPointer(), bT->GetBufferSize(), nullptr, &psThresh_);
        g_pd3dDevice->CreatePixelShader(bB->GetBufferPointer(), bB->GetBufferSize(), nullptr, &psBlur_);
        g_pd3dDevice->CreatePixelShader(bA->GetBufferPointer(), bA->GetBufferSize(), nullptr, &psApply_);
        g_pd3dDevice->CreatePixelShader(bCF->GetBufferPointer(), bCF->GetBufferSize(), nullptr, &psColourFilter_);
        g_pd3dDevice->CreatePixelShader(bDP->GetBufferPointer(), bDP->GetBufferSize(), nullptr, &psDisplacement_);
        bVS->Release(); bT->Release(); bB->Release(); bA->Release(); bCF->Release(); bDP->Release();

        D3D11_BUFFER_DESC cbd = {};
        cbd.ByteWidth = 64;
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_pd3dDevice->CreateBuffer(&cbd, nullptr, &cb_);

        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        g_pd3dDevice->CreateSamplerState(&sd, &sampler_);

        D3D11_RASTERIZER_DESC rd = {};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        g_pd3dDevice->CreateRasterizerState(&rd, &rs_);

        D3D11_DEPTH_STENCIL_DESC dsd = {};
        dsd.DepthEnable = FALSE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &dsOff_);

        auto makeBlend = [&](D3D11_BLEND src, D3D11_BLEND dst, D3D11_BLEND_OP op, ID3D11BlendState** out) {
            D3D11_BLEND_DESC bd = {};
            bd.RenderTarget[0].BlendEnable = TRUE;
            bd.RenderTarget[0].SrcBlend = src;
            bd.RenderTarget[0].DestBlend = dst;
            bd.RenderTarget[0].BlendOp = op;
            bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
            bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
            bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
            bd.RenderTarget[0].RenderTargetWriteMask =
                D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
            g_pd3dDevice->CreateBlendState(&bd, out);
        };
        makeBlend(D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, &blendAlpha_);
        makeBlend(D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, &blendAdd_);
        makeBlend(D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_REV_SUBTRACT, &blendSub_);

        auto makeRT = [&](int sz, ID3D11Texture2D** tex, ID3D11RenderTargetView** rtv, ID3D11ShaderResourceView** srv) {
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = sz; td.Height = sz; td.MipLevels = 1; td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&td, nullptr, tex))) {
                g_pd3dDevice->CreateRenderTargetView(*tex, nullptr, rtv);
                g_pd3dDevice->CreateShaderResourceView(*tex, nullptr, srv);
            }
        };
        makeRT(256, &tex256_, &rtv256_, &srv256_);
        makeRT(64,  &tex64A_, &rtv64A_, &srv64A_);
        makeRT(64,  &tex64B_, &rtv64B_, &srv64B_);

        initialized_ = (vs_ && psThresh_ && psBlur_ && psApply_ && psColourFilter_ && psDisplacement_ && rtv256_ && rtv64A_ && rtv64B_);
        return initialized_;
    }

    // Retail Fable Screen Colour Filter pass (engine_screen_effect_colour_filter.cpp)
    void ApplyColourFilter(
        ID3D11Texture2D* sceneTex,
        ID3D11RenderTargetView* sceneRTV,
        int sceneW, int sceneH,
        const ScreenColourFilterSettings& settings)
    {
        if (!sceneTex || !sceneRTV || sceneW <= 0 || sceneH <= 0) return;
        if (settings.alpha <= 0.001f) return;
        if (!EnsureInitialized() || !EnsureSceneCopyTarget(sceneW, sceneH)) return;

        auto* ctx = g_pd3dDeviceContext;
        ctx->CopyResource(sceneCopyTex_, sceneTex);

        // Exact engine_screen_effect_colour_filter.cpp:123-164 math
        constexpr float kGrayR = 0.212671f;
        constexpr float kGrayG = 0.715160f;
        constexpr float kGrayB = 0.072169f;
        constexpr float kGrayLevel = 0.333f;

        float sat = std::clamp(settings.saturation, 0.0f, 1.0f);
        float mult = std::clamp(1.0f + settings.contrast, 0.0f, 2.0f) * 0.5f;
        float base = std::clamp(settings.brightness - (1.0f - kGrayLevel) * settings.contrast, -0.5f, 0.5f);
        float alpha = std::clamp(settings.alpha, 0.0f, 1.0f);

        struct PostCB {
            float p0[4];
            float p1[4];
            float p2[4];
            float p3[4];
        };
        D3D11_MAPPED_SUBRESOURCE m = {};
        if (SUCCEEDED(ctx->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
            auto* cb = reinterpret_cast<PostCB*>(m.pData);
            cb->p0[0] = kGrayR; cb->p0[1] = kGrayG; cb->p0[2] = kGrayB; cb->p0[3] = sat;
            cb->p1[0] = settings.tint[0] * mult;
            cb->p1[1] = settings.tint[1] * mult;
            cb->p1[2] = settings.tint[2] * mult;
            cb->p1[3] = 1.0f - sat;
            cb->p2[0] = settings.tint[0] * (base + 0.5f);
            cb->p2[1] = settings.tint[1] * (base + 0.5f);
            cb->p2[2] = settings.tint[2] * (base + 0.5f);
            cb->p2[3] = alpha;
            cb->p3[0] = cb->p3[1] = cb->p3[2] = cb->p3[3] = 0.0f;
            ctx->Unmap(cb_, 0);
        }

        D3D11_VIEWPORT vp = { 0.0f, 0.0f, static_cast<float>(sceneW), static_cast<float>(sceneH), 0.0f, 1.0f };
        ctx->OMSetRenderTargets(1, &sceneRTV, nullptr);
        ctx->RSSetViewports(1, &vp);
        ctx->IASetInputLayout(nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs_, nullptr, 0);
        ctx->PSSetShader(psColourFilter_, nullptr, 0);
        ctx->PSSetConstantBuffers(0, 1, &cb_);
        ctx->PSSetSamplers(0, 1, &sampler_);
        ctx->PSSetShaderResources(0, 1, &sceneCopySRV_);
        ctx->RSSetState(rs_);
        ctx->OMSetDepthStencilState(dsOff_, 0);
        float bf[4] = { 0, 0, 0, 0 };
        ctx->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        ctx->Draw(3, 0);
        ID3D11ShaderResourceView* nullSRV = nullptr;
        ctx->PSSetShaderResources(0, 1, &nullSRV);
    }

    // Begins depth-tested Screen-Space Displacement normal-map buffer pass (ClearX=128, ClearY=128)
    bool BeginDisplacementPass(int sceneW, int sceneH, int msaaSamples, ID3D11DepthStencilView* sceneDSV) {
        if (!EnsureInitialized() || !EnsureDisplacementTarget(sceneW, sceneH, msaaSamples)) return false;
        auto* ctx = g_pd3dDeviceContext;
        ID3D11RenderTargetView* targetRTV = (dispMsaaSamples_ > 1 && dispMsaaRTV_) ? dispMsaaRTV_ : dispRTV_;
        float clearCol[4] = { 0.5f, 0.5f, 0.0f, 0.0f }; // Neutral normal (128,128) + 0 mask alpha
        ctx->ClearRenderTargetView(targetRTV, clearCol);
        ctx->OMSetRenderTargets(1, &targetRTV, sceneDSV);
        D3D11_VIEWPORT vp = { 0.0f, 0.0f, static_cast<float>(sceneW), static_cast<float>(sceneH), 0.0f, 1.0f };
        ctx->RSSetViewports(1, &vp);
        return true;
    }

    // Composites Screen-Space Displacement refraction onto Scene RTV (63_PSHADER_SCREEN_FX_DISPLACEMENT)
    void ApplyDisplacement(
        ID3D11Texture2D* sceneTex,
        ID3D11RenderTargetView* sceneRTV,
        int sceneW, int sceneH,
        float displaceAmount = 0.055f)
    {
        if (!sceneTex || !sceneRTV || !dispSRV_ || !EnsureSceneCopyTarget(sceneW, sceneH)) return;
        auto* ctx = g_pd3dDeviceContext;
        if (dispMsaaSamples_ > 1 && dispMsaaTex_ && dispTex_) {
            ctx->ResolveSubresource(dispTex_, 0, dispMsaaTex_, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
        }
        ctx->CopyResource(sceneCopyTex_, sceneTex);

        struct PostCB {
            float p0[4];
            float p1[4];
            float p2[4];
            float p3[4];
        };
        D3D11_MAPPED_SUBRESOURCE m = {};
        if (SUCCEEDED(ctx->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
            auto* cb = reinterpret_cast<PostCB*>(m.pData);
            std::memset(cb, 0, sizeof(PostCB));
            cb->p1[0] = displaceAmount;
            ctx->Unmap(cb_, 0);
        }

        D3D11_VIEWPORT vp = { 0.0f, 0.0f, static_cast<float>(sceneW), static_cast<float>(sceneH), 0.0f, 1.0f };
        ctx->OMSetRenderTargets(1, &sceneRTV, nullptr);
        ctx->RSSetViewports(1, &vp);
        ctx->IASetInputLayout(nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs_, nullptr, 0);
        ctx->PSSetShader(psDisplacement_, nullptr, 0);
        ctx->PSSetConstantBuffers(0, 1, &cb_);
        ctx->PSSetSamplers(0, 1, &sampler_);
        ID3D11ShaderResourceView* srvs[2] = { sceneCopySRV_, dispSRV_ };
        ctx->PSSetShaderResources(0, 2, srvs);
        ctx->RSSetState(rs_);
        ctx->OMSetDepthStencilState(dsOff_, 0);
        float bf[4] = { 0, 0, 0, 0 };
        ctx->OMSetBlendState(blendAlpha_, bf, 0xFFFFFFFF);
        ctx->Draw(3, 0);
        ID3D11ShaderResourceView* nullSRVs[2] = { nullptr, nullptr };
        ctx->PSSetShaderResources(0, 2, nullSRVs);
        ctx->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
    }

    void ApplyBloom(
        ID3D11ShaderResourceView* sceneSRV,
        ID3D11RenderTargetView* sceneRTV,
        int sceneW, int sceneH,
        const EvaluatedEnvironment& env)
    {
        if (!sceneSRV || !sceneRTV || sceneW <= 0 || sceneH <= 0) return;
        if (std::fabs(env.glowBloomScale) < 0.005f) return;
        if (!EnsureInitialized()) return;

        // Exact CEngineScreenEffectGlowRenderer::SetValuesFromEnvironmentTheme (lines 393-409)
        const float motionBlur = std::clamp(1.0f - env.glowMotionBlur, 0.0f, 1.0f);
        float threshR, threshG, threshB;
        bool darkBloom = false;
        if (env.glowThresholdScale >= 0.0f) {
            // Threshold = rgb * scale + 1.0 -> shader c0 = Threshold - 1.0 = rgb * scale
            threshR = env.glowThresholdColor.x * env.glowThresholdScale;
            threshG = env.glowThresholdColor.y * env.glowThresholdScale;
            threshB = env.glowThresholdColor.z * env.glowThresholdScale;
        }
        else {
            // Negative threshold_scale -> Threshold = 1.0 - rgb * (-scale), c0 = Threshold, REV_SUBTRACT
            float ns = -env.glowThresholdScale;
            threshR = 1.0f - env.glowThresholdColor.x * ns;
            threshG = 1.0f - env.glowThresholdColor.y * ns;
            threshB = 1.0f - env.glowThresholdColor.z * ns;
            darkBloom = (threshR < 1.0f);
        }

        // Exact ApplyGlow() line 598: Intensity * 8.0f
        const float boost = std::fabs(env.glowBloomScale) * 8.0f;
        const float bloomR = env.glowBloomColor.x * boost;
        const float bloomG = env.glowBloomColor.y * boost;
        const float bloomB = env.glowBloomColor.z * boost;

        auto* ctx = g_pd3dDeviceContext;
        struct GlowCB {
            float thresh[4];
            float bloom[4];
            float tap01[4];
            float tap23[4];
        };
        auto updateCB = [&](float t0x, float t0y, float t1x, float t1y,
                            float t2x, float t2y, float t3x, float t3y) {
            D3D11_MAPPED_SUBRESOURCE m = {};
            if (SUCCEEDED(ctx->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
                auto* cb = reinterpret_cast<GlowCB*>(m.pData);
                cb->thresh[0] = threshR;
                cb->thresh[1] = threshG;
                cb->thresh[2] = threshB;
                cb->thresh[3] = 0.3f;
                cb->bloom[0]  = bloomR;
                cb->bloom[1]  = bloomG;
                cb->bloom[2]  = bloomB;
                cb->bloom[3]  = motionBlur;
                cb->tap01[0]  = t0x; cb->tap01[1] = t0y;
                cb->tap01[2]  = t1x; cb->tap01[3] = t1y;
                cb->tap23[0]  = t2x; cb->tap23[1] = t2y;
                cb->tap23[2]  = t3x; cb->tap23[3] = t3y;
                ctx->Unmap(cb_, 0);
            }
        };

        auto setVP = [&](float w, float h) {
            D3D11_VIEWPORT vp = { 0.0f, 0.0f, w, h, 0.0f, 1.0f };
            ctx->RSSetViewports(1, &vp);
        };

        ID3D11ShaderResourceView* nullSRV = nullptr;
        ctx->IASetInputLayout(nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs_, nullptr, 0);
        ctx->PSSetConstantBuffers(0, 1, &cb_);
        ctx->PSSetSamplers(0, 1, &sampler_);
        ctx->RSSetState(rs_);
        ctx->OMSetDepthStencilState(dsOff_, 0);

        // Pass 1: Scene -> 256x256 threshold (+ temporal GlowMotionBlur blend)
        ctx->OMSetRenderTargets(1, &rtv256_, nullptr);
        setVP(256.0f, 256.0f);
        updateCB(0, 0, 0, 0, 0, 0, 0, 0);
        ctx->PSSetShader(psThresh_, nullptr, 0);
        ctx->PSSetShaderResources(0, 1, &sceneSRV);
        float bf[4] = { 0, 0, 0, 0 };
        bool useTemporal = (motionBlur > 0.001f && motionBlur < 0.999f);
        ctx->OMSetBlendState(useTemporal ? blendAlpha_ : nullptr, bf, 0xFFFFFFFF);
        ctx->Draw(3, 0);
        ctx->PSSetShaderResources(0, 1, &nullSRV);

        // Pass 2: 256x256 -> 64x64A downsample (exact 0.0078125f = 2/256 texel step, centered for DX11)
        ctx->OMSetRenderTargets(1, &rtv64A_, nullptr);
        setVP(64.0f, 64.0f);
        constexpr float ds = 0.00390625f; // +/- 1/256 around pixel center (span = 0.0078125)
        updateCB(-ds, -ds, -ds, ds, ds, -ds, ds, ds);
        ctx->PSSetShader(psBlur_, nullptr, 0);
        ctx->PSSetShaderResources(0, 1, &srv256_);
        ctx->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        ctx->Draw(3, 0);
        ctx->PSSetShaderResources(0, 1, &nullSRV);

        // Passes 3-6: Exact Fable expanding alternating-triangle ping-pong blur (numiter = 2, dincr = 1.5f)
        float dx = 0.0078125f;
        float dy = 0.0078125f;
        constexpr float kDIncr = 1.5f;
        for (int iter = 0; iter < 2; ++iter) {
            // Half-pass A: 64x64A -> 64x64B (center + (-dx,-dy), (+dx,-dy), (0,+dy))
            ctx->OMSetRenderTargets(1, &rtv64B_, nullptr);
            updateCB(0.0f, 0.0f, -dx, -dy, dx, -dy, 0.0f, dy);
            ctx->PSSetShaderResources(0, 1, &srv64A_);
            ctx->Draw(3, 0);
            ctx->PSSetShaderResources(0, 1, &nullSRV);

            dx *= kDIncr;
            dy *= kDIncr;

            // Half-pass B: 64x64B -> 64x64A (center + (0,-dy), (-dx,+dy), (+dx,+dy))
            ctx->OMSetRenderTargets(1, &rtv64A_, nullptr);
            updateCB(0.0f, 0.0f, 0.0f, -dy, -dx, dy, dx, dy);
            ctx->PSSetShaderResources(0, 1, &srv64B_);
            ctx->Draw(3, 0);
            ctx->PSSetShaderResources(0, 1, &nullSRV);

            dx *= kDIncr;
            dy *= kDIncr;
        }

        // Pass 7: Composite 64x64A onto Scene RTV (additive or dark-bloom REV_SUBTRACT)
        ctx->OMSetRenderTargets(1, &sceneRTV, nullptr);
        setVP(static_cast<float>(sceneW), static_cast<float>(sceneH));
        updateCB(0, 0, 0, 0, 0, 0, 0, 0);
        ctx->PSSetShader(psApply_, nullptr, 0);
        ctx->PSSetShaderResources(0, 1, &srv64A_);
        ctx->OMSetBlendState(darkBloom ? blendSub_ : blendAdd_, bf, 0xFFFFFFFF);
        ctx->Draw(3, 0);
        ctx->PSSetShaderResources(0, 1, &nullSRV);
        ctx->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
    }

private:
    void ReleaseScreenTargets() {
        auto rel = [](auto*& p) { if (p) { p->Release(); p = nullptr; } };
        rel(sceneCopySRV_); rel(sceneCopyTex_);
        rel(dispSRV_); rel(dispRTV_); rel(dispTex_);
        rel(dispMsaaRTV_); rel(dispMsaaTex_);
        copyW_ = copyH_ = 0;
        dispW_ = dispH_ = 0;
        dispMsaaSamples_ = 1;
    }

    bool EnsureSceneCopyTarget(int w, int h) {
        if (copyW_ == w && copyH_ == h && sceneCopyTex_ && sceneCopySRV_) return true;
        if (sceneCopySRV_) { sceneCopySRV_->Release(); sceneCopySRV_ = nullptr; }
        if (sceneCopyTex_) { sceneCopyTex_->Release(); sceneCopyTex_ = nullptr; }
        copyW_ = copyH_ = 0;
        if (!g_pd3dDevice || w <= 0 || h <= 0) return false;
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = static_cast<UINT>(w);
        td.Height = static_cast<UINT>(h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(g_pd3dDevice->CreateTexture2D(&td, nullptr, &sceneCopyTex_))) return false;
        if (FAILED(g_pd3dDevice->CreateShaderResourceView(sceneCopyTex_, nullptr, &sceneCopySRV_))) {
            sceneCopyTex_->Release(); sceneCopyTex_ = nullptr;
            return false;
        }
        copyW_ = w; copyH_ = h;
        return true;
    }

    bool EnsureDisplacementTarget(int w, int h, int msaaSamples) {
        int wantMsaa = (msaaSamples > 1) ? msaaSamples : 1;
        if (dispW_ == w && dispH_ == h && dispMsaaSamples_ == wantMsaa && dispTex_ && dispSRV_) return true;
        auto rel = [](auto*& p) { if (p) { p->Release(); p = nullptr; } };
        rel(dispSRV_); rel(dispRTV_); rel(dispTex_);
        rel(dispMsaaRTV_); rel(dispMsaaTex_);
        dispW_ = dispH_ = 0;
        dispMsaaSamples_ = 1;
        if (!g_pd3dDevice || w <= 0 || h <= 0) return false;

        D3D11_TEXTURE2D_DESC td = {};
        td.Width = static_cast<UINT>(w);
        td.Height = static_cast<UINT>(h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(g_pd3dDevice->CreateTexture2D(&td, nullptr, &dispTex_))) return false;
        if (FAILED(g_pd3dDevice->CreateRenderTargetView(dispTex_, nullptr, &dispRTV_)) ||
            FAILED(g_pd3dDevice->CreateShaderResourceView(dispTex_, nullptr, &dispSRV_))) {
            rel(dispSRV_); rel(dispRTV_); rel(dispTex_);
            return false;
        }
        if (wantMsaa > 1) {
            D3D11_TEXTURE2D_DESC mtd = td;
            mtd.SampleDesc.Count = static_cast<UINT>(wantMsaa);
            mtd.BindFlags = D3D11_BIND_RENDER_TARGET;
            if (SUCCEEDED(g_pd3dDevice->CreateTexture2D(&mtd, nullptr, &dispMsaaTex_))) {
                g_pd3dDevice->CreateRenderTargetView(dispMsaaTex_, nullptr, &dispMsaaRTV_);
            }
        }
        dispW_ = w; dispH_ = h; dispMsaaSamples_ = (dispMsaaRTV_ ? wantMsaa : 1);
        return true;
    }

    bool initialized_ = false;
    ID3D11VertexShader* vs_ = nullptr;
    ID3D11PixelShader* psThresh_ = nullptr;
    ID3D11PixelShader* psBlur_ = nullptr;
    ID3D11PixelShader* psApply_ = nullptr;
    ID3D11PixelShader* psColourFilter_ = nullptr;
    ID3D11PixelShader* psDisplacement_ = nullptr;
    ID3D11Buffer* cb_ = nullptr;
    ID3D11SamplerState* sampler_ = nullptr;
    ID3D11RasterizerState* rs_ = nullptr;
    ID3D11DepthStencilState* dsOff_ = nullptr;
    ID3D11BlendState* blendAlpha_ = nullptr;
    ID3D11BlendState* blendAdd_ = nullptr;
    ID3D11BlendState* blendSub_ = nullptr;

    ID3D11Texture2D* tex256_ = nullptr;
    ID3D11RenderTargetView* rtv256_ = nullptr;
    ID3D11ShaderResourceView* srv256_ = nullptr;

    ID3D11Texture2D* tex64A_ = nullptr;
    ID3D11RenderTargetView* rtv64A_ = nullptr;
    ID3D11ShaderResourceView* srv64A_ = nullptr;

    ID3D11Texture2D* tex64B_ = nullptr;
    ID3D11RenderTargetView* rtv64B_ = nullptr;
    ID3D11ShaderResourceView* srv64B_ = nullptr;

    ID3D11Texture2D* sceneCopyTex_ = nullptr;
    ID3D11ShaderResourceView* sceneCopySRV_ = nullptr;
    int copyW_ = 0, copyH_ = 0;

    ID3D11Texture2D* dispTex_ = nullptr;
    ID3D11RenderTargetView* dispRTV_ = nullptr;
    ID3D11ShaderResourceView* dispSRV_ = nullptr;
    ID3D11Texture2D* dispMsaaTex_ = nullptr;
    ID3D11RenderTargetView* dispMsaaRTV_ = nullptr;
    int dispW_ = 0, dispH_ = 0, dispMsaaSamples_ = 1;
};

} // namespace WorldEditor
