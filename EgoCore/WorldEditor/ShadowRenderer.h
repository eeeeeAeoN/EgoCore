#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <algorithm>
#include <cmath>
#include <cstring>

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

// Directional Projected Shadow Map with configurable resolution (512..4096) & distance multiplier
// Matches FableWin's ShadowFactor / FadedShadowFactor + ShadowFadeStart..ShadowFadeEnd lighting split.
class ShadowRenderer {
public:
    int shadowResolution = 1024;   // 512, 1024, 2048, 4096 (Shadow Quality / Sharpness)
    float shadowDistanceMult = 1.0f; // 0.5x .. 4.0x (scales 8m..32m retail shadow fade & ortho coverage)

    ~ShadowRenderer() { Shutdown(); }

    void Shutdown() {
        auto rel = [](auto*& p) { if (p) { p->Release(); p = nullptr; } };
        rel(depthTex_); rel(dsv_); rel(srv_);
        rel(cmpSampler_); rel(rsShadow_); rel(dsShadow_);
        allocatedSize_ = 0;
        initialized_ = false;
    }

    int GetActiveResolution() const { return (allocatedSize_ > 0) ? allocatedSize_ : shadowResolution; }
    float GetFadeStart() const { return 8.0f * std::clamp(shadowDistanceMult, 0.5f, 4.0f); }
    float GetFadeEnd() const { return 32.0f * std::clamp(shadowDistanceMult, 0.5f, 4.0f); }

    bool EnsureInitialized() {
        int wantSize = std::clamp(shadowResolution, 512, 4096);
        if (initialized_ && allocatedSize_ == wantSize) return true;
        if (!g_pd3dDevice) return false;

        // Reallocate depth texture if resolution changed
        if (depthTex_) { depthTex_->Release(); depthTex_ = nullptr; }
        if (dsv_) { dsv_->Release(); dsv_ = nullptr; }
        if (srv_) { srv_->Release(); srv_ = nullptr; }

        D3D11_TEXTURE2D_DESC td = {};
        td.Width = wantSize;
        td.Height = wantSize;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R32_TYPELESS;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(g_pd3dDevice->CreateTexture2D(&td, nullptr, &depthTex_))) return false;

        D3D11_DEPTH_STENCIL_VIEW_DESC dsvd = {};
        dsvd.Format = DXGI_FORMAT_D32_FLOAT;
        dsvd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        if (FAILED(g_pd3dDevice->CreateDepthStencilView(depthTex_, &dsvd, &dsv_))) return false;

        D3D11_SHADER_RESOURCE_VIEW_DESC srvd = {};
        srvd.Format = DXGI_FORMAT_R32_FLOAT;
        srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvd.Texture2D.MipLevels = 1;
        if (FAILED(g_pd3dDevice->CreateShaderResourceView(depthTex_, &srvd, &srv_))) return false;

        if (!cmpSampler_) {
            D3D11_SAMPLER_DESC sd = {};
            sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
            sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
            sd.BorderColor[0] = sd.BorderColor[1] = sd.BorderColor[2] = sd.BorderColor[3] = 1.0f;
            sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
            g_pd3dDevice->CreateSamplerState(&sd, &cmpSampler_);
        }
        if (!rsShadow_) {
            D3D11_RASTERIZER_DESC rd = {};
            rd.FillMode = D3D11_FILL_SOLID;
            rd.CullMode = D3D11_CULL_NONE;
            rd.DepthBias = 1200;
            rd.SlopeScaledDepthBias = 1.75f;
            rd.DepthClipEnable = TRUE;
            g_pd3dDevice->CreateRasterizerState(&rd, &rsShadow_);
        }
        if (!dsShadow_) {
            D3D11_DEPTH_STENCIL_DESC dsd = {};
            dsd.DepthEnable = TRUE;
            dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
            dsd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
            g_pd3dDevice->CreateDepthStencilState(&dsd, &dsShadow_);
        }

        allocatedSize_ = wantSize;
        initialized_ = (dsv_ && srv_ && cmpSampler_ && rsShadow_ && dsShadow_);
        return initialized_;
    }

    // Computes texel-snapped orthographic light view-projection around camera focus
    DirectX::XMMATRIX BeginShadowPass(
        const DirectX::XMFLOAT3& camPos,
        const DirectX::XMFLOAT3& camFwd,
        const DirectX::XMFLOAT3& lightDirToLight)
    {
        if (!EnsureInitialized()) return DirectX::XMMatrixIdentity();

        float dMult = std::clamp(shadowDistanceMult, 0.5f, 4.0f);
        float ext = 36.0f * dMult;
        float lead = 14.0f * dMult;

        DirectX::XMFLOAT3 focus = {
            camPos.x + camFwd.x * lead,
            camPos.y + camFwd.y * (lead * 0.45f),
            camPos.z + camFwd.z * lead
        };
        DirectX::XMVECTOR lDir = DirectX::XMVector3Normalize(DirectX::XMVectorSet(
            lightDirToLight.x, (std::max)(0.16f, lightDirToLight.y), lightDirToLight.z, 0.0f));
        DirectX::XMVECTOR target = DirectX::XMVectorSet(focus.x, focus.y, focus.z, 1.0f);
        DirectX::XMVECTOR eye = DirectX::XMVectorAdd(target, DirectX::XMVectorScale(lDir, 120.0f * dMult));
        DirectX::XMVECTOR up = DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
        if (std::fabs(DirectX::XMVectorGetY(lDir)) > 0.98f) up = DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f);

        DirectX::XMMATRIX lView = DirectX::XMMatrixLookAtLH(eye, target, up);
        DirectX::XMMATRIX lProj = DirectX::XMMatrixOrthographicLH(ext * 2.0f, ext * 2.0f, 1.0f, 280.0f * dMult);

        // Texel-snap to eliminate shadow shimmering during camera pan
        DirectX::XMMATRIX vp = DirectX::XMMatrixMultiply(lView, lProj);
        DirectX::XMVECTOR origin = DirectX::XMVector3TransformCoord(DirectX::XMVectorZero(), vp);
        float halfTex = static_cast<float>(allocatedSize_) * 0.5f;
        float sx = DirectX::XMVectorGetX(origin) * halfTex;
        float sy = DirectX::XMVectorGetY(origin) * halfTex;
        float dx = (std::round(sx) - sx) / halfTex;
        float dy = (std::round(sy) - sy) / halfTex;
        lProj.r[3] = DirectX::XMVectorAdd(lProj.r[3], DirectX::XMVectorSet(dx, dy, 0.0f, 0.0f));

        lastLightVP_ = DirectX::XMMatrixTranspose(DirectX::XMMatrixMultiply(lView, lProj));

        auto* ctx = g_pd3dDeviceContext;
        ID3D11ShaderResourceView* nullSRV = nullptr;
        ctx->PSSetShaderResources(10, 1, &nullSRV);
        ctx->OMSetRenderTargets(0, nullptr, dsv_);
        ctx->ClearDepthStencilView(dsv_, D3D11_CLEAR_DEPTH, 1.0f, 0);

        D3D11_VIEWPORT svp = { 0.0f, 0.0f, static_cast<float>(allocatedSize_), static_cast<float>(allocatedSize_), 0.0f, 1.0f };
        ctx->RSSetViewports(1, &svp);
        ctx->RSSetState(rsShadow_);
        ctx->OMSetDepthStencilState(dsShadow_, 0);
        ctx->PSSetShader(nullptr, nullptr, 0);
        return lastLightVP_;
    }

    // Exact Fable perspective spotlight shadow pass (engine_shadow_renderer2.cpp:535-555)
    DirectX::XMMATRIX BeginSpotShadowPass(
        const DirectX::XMFLOAT3& spotPosDX,
        const DirectX::XMFLOAT3& spotDirDX,
        float outerRadius,
        float coneWidth)
    {
        if (!EnsureInitialized()) return DirectX::XMMatrixIdentity();

        float outR = (std::max)(0.5f, outerRadius);
        float coneR = (std::max)(0.1f, coneWidth * 0.5f);
        DirectX::XMVECTOR dir = DirectX::XMVector3Normalize(DirectX::XMVectorSet(spotDirDX.x, spotDirDX.y, spotDirDX.z, 0.0f));
        DirectX::XMVECTOR eye = DirectX::XMVectorSet(spotPosDX.x, spotPosDX.y, spotPosDX.z, 1.0f);
        DirectX::XMVECTOR target = DirectX::XMVectorAdd(eye, DirectX::XMVectorScale(dir, outR));
        DirectX::XMVECTOR up = DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
        if (std::fabs(DirectX::XMVectorGetY(dir)) > 0.98f) up = DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f);

        float fovY = std::clamp(2.0f * std::atan(coneR / outR), 0.1f, 2.8f);
        float nearZ = (std::max)(0.1f, outR * 0.05f);
        DirectX::XMMATRIX lView = DirectX::XMMatrixLookAtLH(eye, target, up);
        DirectX::XMMATRIX lProj = DirectX::XMMatrixPerspectiveFovLH(fovY, 1.0f, nearZ, outR);
        lastLightVP_ = DirectX::XMMatrixTranspose(DirectX::XMMatrixMultiply(lView, lProj));

        auto* ctx = g_pd3dDeviceContext;
        ID3D11ShaderResourceView* nullSRV = nullptr;
        ctx->PSSetShaderResources(10, 1, &nullSRV);
        ctx->OMSetRenderTargets(0, nullptr, dsv_);
        ctx->ClearDepthStencilView(dsv_, D3D11_CLEAR_DEPTH, 1.0f, 0);

        D3D11_VIEWPORT svp = { 0.0f, 0.0f, static_cast<float>(allocatedSize_), static_cast<float>(allocatedSize_), 0.0f, 1.0f };
        ctx->RSSetViewports(1, &svp);
        ctx->RSSetState(rsShadow_);
        ctx->OMSetDepthStencilState(dsShadow_, 0);
        ctx->PSSetShader(nullptr, nullptr, 0);
        return lastLightVP_;
    }

    ID3D11ShaderResourceView* GetSRV() const { return srv_; }
    ID3D11SamplerState* GetCmpSampler() const { return cmpSampler_; }
    const DirectX::XMMATRIX& GetLastLightVP() const { return lastLightVP_; }

private:
    bool initialized_ = false;
    int allocatedSize_ = 0;
    ID3D11Texture2D* depthTex_ = nullptr;
    ID3D11DepthStencilView* dsv_ = nullptr;
    ID3D11ShaderResourceView* srv_ = nullptr;
    ID3D11SamplerState* cmpSampler_ = nullptr;
    ID3D11RasterizerState* rsShadow_ = nullptr;
    ID3D11DepthStencilState* dsShadow_ = nullptr;
    DirectX::XMMATRIX lastLightVP_ = DirectX::XMMatrixIdentity();
};

} // namespace WorldEditor
