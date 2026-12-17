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

// Retail Fable (TLC) Screen-Space Glow / Bloom Post-Process
// Matches engine_screen_effect_glow_renderer.cpp:
//   Pass 1: Scene -> 256x256 (quartic threshold + optional temporal GlowMotionBlur blend)
//   Pass 2: 256x256 -> 64x64 (4-tap box downsample)
//   Pass 3-4: 64x64 <-> 64x64 Alt (expanding ping-pong blur)
//   Pass 5: 64x64 -> Scene RTV (ONE+ONE additive bloom, or REV_SUBTRACT dark-bloom when GlowThresholdScale < 0)
class PostProcessRenderer {
public:
    ~PostProcessRenderer() { Shutdown(); }

    void Shutdown() {
        auto rel = [](auto*& p) { if (p) { p->Release(); p = nullptr; } };
        rel(vs_); rel(psThresh_); rel(psBlur_); rel(psApply_);
        rel(cb_); rel(sampler_); rel(rs_); rel(dsOff_);
        rel(blendAlpha_); rel(blendAdd_); rel(blendSub_);
        rel(tex256_); rel(rtv256_); rel(srv256_);
        rel(tex64A_); rel(rtv64A_); rel(srv64A_);
        rel(tex64B_); rel(rtv64B_); rel(srv64B_);
        initialized_ = false;
    }

    bool EnsureInitialized() {
        if (initialized_) return true;
        if (!g_pd3dDevice) return false;

        static const char* kGlowHLSL = R"(
            cbuffer GlowCB : register(b0) {
                float4 ThresholdParams; // rgb = GlowThresholdColor, w = GlowThresholdScale
                float4 BloomParams;     // rgb = GlowBloomColor * GlowBloomScale, w = 1.0 - GlowMotionBlur
                float4 TexelOffset;     // xy = texel size * radius, zw = unused
            };
            Texture2D SrcTex : register(t0);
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

            float4 PSThreshold(VSOut i) : SV_TARGET {
                float3 rgb = SrcTex.Sample(LinearSamp, i.uv).rgb;
                float scale = abs(ThresholdParams.w);
                // Retail Fable quartic luminance threshold (64_PSHADER_SCREEN_FX_GLOW)
                float lum = saturate(dot(rgb, ThresholdParams.rgb) * scale);
                lum = saturate(lum * lum * 2.0f);
                lum = lum * lum;
                return float4(rgb * lum, saturate(BloomParams.w));
            }

            float4 PSBlur(VSOut i) : SV_TARGET {
                float2 d = TexelOffset.xy;
                float4 c = SrcTex.Sample(LinearSamp, i.uv + float2(-d.x, -d.y));
                c += SrcTex.Sample(LinearSamp, i.uv + float2( d.x, -d.y));
                c += SrcTex.Sample(LinearSamp, i.uv + float2(-d.x,  d.y));
                c += SrcTex.Sample(LinearSamp, i.uv + float2( d.x,  d.y));
                return c * 0.25f;
            }

            float4 PSApply(VSOut i) : SV_TARGET {
                float3 glow = SrcTex.Sample(LinearSamp, i.uv).rgb;
                return float4(glow * BloomParams.rgb, 1.0f);
            }
        )";

        auto compile = [](const char* entry, const char* target, ID3DBlob** out) -> bool {
            ID3DBlob* err = nullptr;
            HRESULT hr = D3DCompile(kGlowHLSL, strlen(kGlowHLSL), nullptr, nullptr, nullptr, entry, target, 0, 0, out, &err);
            if (err) err->Release();
            return SUCCEEDED(hr);
        };

        ID3DBlob* bVS = nullptr, *bT = nullptr, *bB = nullptr, *bA = nullptr;
        if (!compile("VSMain", "vs_4_0", &bVS) ||
            !compile("PSThreshold", "ps_4_0", &bT) ||
            !compile("PSBlur", "ps_4_0", &bB) ||
            !compile("PSApply", "ps_4_0", &bA)) {
            if (bVS) bVS->Release(); if (bT) bT->Release(); if (bB) bB->Release(); if (bA) bA->Release();
            return false;
        }
        g_pd3dDevice->CreateVertexShader(bVS->GetBufferPointer(), bVS->GetBufferSize(), nullptr, &vs_);
        g_pd3dDevice->CreatePixelShader(bT->GetBufferPointer(), bT->GetBufferSize(), nullptr, &psThresh_);
        g_pd3dDevice->CreatePixelShader(bB->GetBufferPointer(), bB->GetBufferSize(), nullptr, &psBlur_);
        g_pd3dDevice->CreatePixelShader(bA->GetBufferPointer(), bA->GetBufferSize(), nullptr, &psApply_);
        bVS->Release(); bT->Release(); bB->Release(); bA->Release();

        D3D11_BUFFER_DESC cbd = {};
        cbd.ByteWidth = 48;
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
            bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
            bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
            bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
            bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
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

        initialized_ = (vs_ && psThresh_ && psBlur_ && psApply_ && rtv256_ && rtv64A_ && rtv64B_);
        return initialized_;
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

        auto* ctx = g_pd3dDeviceContext;
        struct GlowCB {
            float thresh[4];
            float bloom[4];
            float offset[4];
        };
        auto updateCB = [&](float ox, float oy) {
            D3D11_MAPPED_SUBRESOURCE m = {};
            if (SUCCEEDED(ctx->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
                auto* cb = reinterpret_cast<GlowCB*>(m.pData);
                cb->thresh[0] = env.glowThresholdColor.x;
                cb->thresh[1] = env.glowThresholdColor.y;
                cb->thresh[2] = env.glowThresholdColor.z;
                cb->thresh[3] = env.glowThresholdScale;
                float boost = std::fabs(env.glowBloomScale) * 2.4f;
                cb->bloom[0] = env.glowBloomColor.x * boost;
                cb->bloom[1] = env.glowBloomColor.y * boost;
                cb->bloom[2] = env.glowBloomColor.z * boost;
                cb->bloom[3] = std::clamp(1.0f - env.glowMotionBlur, 0.05f, 1.0f);
                cb->offset[0] = ox;
                cb->offset[1] = oy;
                cb->offset[2] = 0.0f;
                cb->offset[3] = 0.0f;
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

        // Pass 1: Scene -> 256x256 threshold (+ temporal GlowMotionBlur)
        ctx->OMSetRenderTargets(1, &rtv256_, nullptr);
        setVP(256.0f, 256.0f);
        updateCB(0.0f, 0.0f);
        ctx->PSSetShader(psThresh_, nullptr, 0);
        ctx->PSSetShaderResources(0, 1, &sceneSRV);
        float bf[4] = { 0, 0, 0, 0 };
        ctx->OMSetBlendState((env.glowMotionBlur > 0.01f) ? blendAlpha_ : nullptr, bf, 0xFFFFFFFF);
        ctx->Draw(3, 0);
        ctx->PSSetShaderResources(0, 1, &nullSRV);

        // Pass 2: 256x256 -> 64x64A downsample
        ctx->OMSetRenderTargets(1, &rtv64A_, nullptr);
        setVP(64.0f, 64.0f);
        updateCB(1.0f / 256.0f, 1.0f / 256.0f);
        ctx->PSSetShader(psBlur_, nullptr, 0);
        ctx->PSSetShaderResources(0, 1, &srv256_);
        ctx->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
        ctx->Draw(3, 0);
        ctx->PSSetShaderResources(0, 1, &nullSRV);

        // Pass 3: 64x64A -> 64x64B blur (1.5 texels)
        ctx->OMSetRenderTargets(1, &rtv64B_, nullptr);
        updateCB(1.5f / 64.0f, 1.5f / 64.0f);
        ctx->PSSetShaderResources(0, 1, &srv64A_);
        ctx->Draw(3, 0);
        ctx->PSSetShaderResources(0, 1, &nullSRV);

        // Pass 4: 64x64B -> 64x64A blur (2.5 texels)
        ctx->OMSetRenderTargets(1, &rtv64A_, nullptr);
        updateCB(2.5f / 64.0f, 2.5f / 64.0f);
        ctx->PSSetShaderResources(0, 1, &srv64B_);
        ctx->Draw(3, 0);
        ctx->PSSetShaderResources(0, 1, &nullSRV);

        // Pass 5: Composite 64x64A onto Scene RTV (additive or dark-bloom subtractive)
        ctx->OMSetRenderTargets(1, &sceneRTV, nullptr);
        setVP(static_cast<float>(sceneW), static_cast<float>(sceneH));
        updateCB(0.0f, 0.0f);
        ctx->PSSetShader(psApply_, nullptr, 0);
        ctx->PSSetShaderResources(0, 1, &srv64A_);
        ctx->OMSetBlendState((env.glowThresholdScale < 0.0f) ? blendSub_ : blendAdd_, bf, 0xFFFFFFFF);
        ctx->Draw(3, 0);
        ctx->PSSetShaderResources(0, 1, &nullSRV);
        ctx->OMSetBlendState(nullptr, bf, 0xFFFFFFFF);
    }

private:
    bool initialized_ = false;
    ID3D11VertexShader* vs_ = nullptr;
    ID3D11PixelShader* psThresh_ = nullptr;
    ID3D11PixelShader* psBlur_ = nullptr;
    ID3D11PixelShader* psApply_ = nullptr;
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
};

} // namespace WorldEditor
