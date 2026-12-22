#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <directxmath.h>
#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include "EnvironmentSystem.h"
#include "TerrainAssets.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

namespace WorldEditor {

struct SkyVertex {
    DirectX::XMFLOAT3 pos;
    DirectX::XMFLOAT4 color; // .a used as gradient/fade factor
    DirectX::XMFLOAT2 uv;
};

struct SkyCB {
    DirectX::XMMATRIX viewProj;
    DirectX::XMFLOAT4 color0;   // outer: skyGradTop+alpha, clouds: cloudColor, baseBand: fogColor, sprite: spriteColor
    DirectX::XMFLOAT4 color1;   // outer: skyGradBottom+alpha
    DirectX::XMFLOAT4 params;   // outer: x=skyTex1Blend, y=hasSkyTex0; clouds: xy=scrollLower, zw=scrollUpper
    DirectX::XMFLOAT4 flags;    // clouds: x=lowerBlend, y=upperBlend, z=hasLower, w=hasUpper
};

class SkyRenderer {
public:
    ~SkyRenderer() {
        Shutdown();
    }

    void Shutdown() {
        if (vb_) { vb_->Release(); vb_ = nullptr; }
        if (ib_) { ib_->Release(); ib_ = nullptr; }
        if (spriteVB_) { spriteVB_->Release(); spriteVB_ = nullptr; }
        if (spriteIB_) { spriteIB_->Release(); spriteIB_ = nullptr; }
        if (cb_) { cb_->Release(); cb_ = nullptr; }
        if (vs_) { vs_->Release(); vs_ = nullptr; }
        if (outerPS_) { outerPS_->Release(); outerPS_ = nullptr; }
        if (cloudPS_) { cloudPS_->Release(); cloudPS_ = nullptr; }
        if (baseBandPS_) { baseBandPS_->Release(); baseBandPS_ = nullptr; }
        if (spritePS_) { spritePS_->Release(); spritePS_ = nullptr; }
        if (layout_) { layout_->Release(); layout_ = nullptr; }
        if (sampler_) { sampler_->Release(); sampler_ = nullptr; }
        if (samplerClampV_) { samplerClampV_->Release(); samplerClampV_ = nullptr; }
        if (samplerClampUV_) { samplerClampUV_->Release(); samplerClampUV_ = nullptr; }
        if (rs_) { rs_->Release(); rs_ = nullptr; }
        if (dss_) { dss_->Release(); dss_ = nullptr; }
        if (alphaBlend_) { alphaBlend_->Release(); alphaBlend_ = nullptr; }
        if (addBlend_) { addBlend_->Release(); addBlend_ = nullptr; }
        if (premulBlend_) { premulBlend_->Release(); premulBlend_ = nullptr; }
        if (screenBlend_) { screenBlend_->Release(); screenBlend_ = nullptr; }
        if (noColorBlend_) { noColorBlend_->Release(); noColorBlend_ = nullptr; }
        if (dssDepthTestOnly_) { dssDepthTestOnly_->Release(); dssDepthTestOnly_ = nullptr; }
        if (starVB_) { starVB_->Release(); starVB_ = nullptr; }
        if (occlusionQuery_[0]) { occlusionQuery_[0]->Release(); occlusionQuery_[0] = nullptr; }
        if (occlusionQuery_[1]) { occlusionQuery_[1]->Release(); occlusionQuery_[1] = nullptr; }
        starsLoaded_ = false;
        stars_.clear();
        starVBCapVerts_ = 0;
        lastFlareAlpha_ = 0.0f;
        occQueryInFlight_[0] = occQueryInFlight_[1] = false;
        initialized_ = false;
    }

    // Renders the sky into the currently bound RT (caller must clear RT to black (0,0,0,1) first).
    void Render(
        const DirectX::XMFLOAT3& camPos,
        const DirectX::XMMATRIX& viewNoTrans,
        const DirectX::XMMATRIX& projSky,
        const EvaluatedEnvironment& env,
        TerrainAssets* assets,
        float animTime)
    {
        if (!EnsureInitialized(env)) return;
        RenderSkyPasses(viewNoTrans, projSky, env, assets, animTime);
        (void)camPos;
    }

    // Matches CEngineSkyRenderer::GetEnvironmentMap: renders live sky + sun/moon + clouds
    // looking straight up with 120-deg FOV into a 256x256 reflection target for water.
    void RenderEnvironmentMap(
        ID3D11RenderTargetView* envRTV,
        int envSize,
        const EvaluatedEnvironment& env,
        TerrainAssets* assets,
        float animTime)
    {
        if (!envRTV || !g_pd3dDeviceContext || !EnsureInitialized(env)) return;

        ID3D11RenderTargetView* prevRTV = nullptr;
        ID3D11DepthStencilView* prevDSV = nullptr;
        g_pd3dDeviceContext->OMGetRenderTargets(1, &prevRTV, &prevDSV);
        D3D11_VIEWPORT prevVP = {};
        UINT numVP = 1;
        g_pd3dDeviceContext->RSGetViewports(&numVP, &prevVP);
        ID3D11RasterizerState* prevRS = nullptr;
        g_pd3dDeviceContext->RSGetState(&prevRS);
        ID3D11DepthStencilState* prevDSS = nullptr;
        UINT prevStencilRef = 0;
        g_pd3dDeviceContext->OMGetDepthStencilState(&prevDSS, &prevStencilRef);
        ID3D11BlendState* prevBS = nullptr;
        float prevBlendFactor[4] = {};
        UINT prevSampleMask = 0xFFFFFFFF;
        g_pd3dDeviceContext->OMGetBlendState(&prevBS, prevBlendFactor, &prevSampleMask);

        const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &envRTV, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(envRTV, black);

        D3D11_VIEWPORT vp = {};
        vp.Width = static_cast<float>(envSize);
        vp.Height = static_cast<float>(envSize);
        vp.MinDepth = 0.0f;
        vp.MaxDepth = 1.0f;
        g_pd3dDeviceContext->RSSetViewports(1, &vp);

        DirectX::XMMATRIX viewUp = DirectX::XMMatrixLookAtLH(
            DirectX::XMVectorSet(0.0f, 0.0f, 0.0f, 0.0f),
            DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f),
            DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f));
        DirectX::XMMATRIX projUp = DirectX::XMMatrixPerspectiveFovLH(2.0943952f, 1.0f, 100.0f, 15000.0f);

        RenderSkyPasses(viewUp, projUp, env, assets, animTime);

        g_pd3dDeviceContext->OMSetRenderTargets(1, &prevRTV, prevDSV);
        if (numVP > 0) g_pd3dDeviceContext->RSSetViewports(1, &prevVP);
        g_pd3dDeviceContext->RSSetState(prevRS);
        g_pd3dDeviceContext->OMSetDepthStencilState(prevDSS, prevStencilRef);
        g_pd3dDeviceContext->OMSetBlendState(prevBS, prevBlendFactor, prevSampleMask);
        if (prevRTV) prevRTV->Release();
        if (prevDSV) prevDSV->Release();
        if (prevRS) prevRS->Release();
        if (prevDSS) prevDSS->Release();
        if (prevBS) prevBS->Release();
    }

private:
    void RenderSkyPasses(
        const DirectX::XMMATRIX& viewNoTrans,
        const DirectX::XMMATRIX& projSky,
        const EvaluatedEnvironment& env,
        TerrainAssets* assets,
        float animTime)
    {
        DirectX::XMMATRIX vpMat = DirectX::XMMatrixTranspose(DirectX::XMMatrixMultiply(viewNoTrans, projSky));

        g_pd3dDeviceContext->IASetInputLayout(layout_);
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
        g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &samplerClampUV_);
        g_pd3dDeviceContext->RSSetState(rs_);
        g_pd3dDeviceContext->OMSetDepthStencilState(dss_, 0);

        auto uploadCB = [&](const DirectX::XMFLOAT4& c0, const DirectX::XMFLOAT4& c1,
                            const DirectX::XMFLOAT4& p, const DirectX::XMFLOAT4& fl) {
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                auto* cb = reinterpret_cast<SkyCB*>(mapped.pData);
                cb->viewProj = vpMat;
                cb->color0 = c0;
                cb->color1 = c1;
                cb->params = p;
                cb->flags = fl;
                g_pd3dDeviceContext->Unmap(cb_, 0);
            }
        };

        UINT stride = sizeof(SkyVertex);
        UINT offset = 0;

        // 1. Sun & Moon Billboards (matches CEngineSkyRenderer::RenderSky lines 592-593, 72_PSHADER_SKY_SPRITE)
        auto drawCelestial = [&](const DirectX::XMFLOAT3& dir, float radius, const std::string& texName, const DirectX::XMFLOAT3& col) {
            if (dir.y < -0.15f) return;
            ID3D11ShaderResourceView* tex = assets ? assets->GetOrCreateStandaloneTextureSRV(texName) : nullptr;
            if (!tex) return;

            DirectX::XMVECTOR vDir = DirectX::XMVector3Normalize(DirectX::XMLoadFloat3(&dir));
            DirectX::XMVECTOR vUpRef = DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
            DirectX::XMVECTOR vRight = DirectX::XMVector3Cross(vDir, vUpRef);
            if (DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(vRight)) < 1e-4f) {
                vRight = DirectX::XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f);
            }
            else {
                vRight = DirectX::XMVector3Normalize(vRight);
            }
            DirectX::XMVECTOR vUp = DirectX::XMVector3Normalize(DirectX::XMVector3Cross(vRight, vDir));

            float scale = radius * 2.0f; // PSkyDef->Radius * 0.001f * 2000.0f
            DirectX::XMVECTOR center = DirectX::XMVectorScale(vDir, 2000.0f);
            DirectX::XMVECTOR rVec = DirectX::XMVectorScale(vRight, scale);
            DirectX::XMVECTOR uVec = DirectX::XMVectorScale(vUp, scale);

            SkyVertex q[4];
            DirectX::XMStoreFloat3(&q[0].pos, DirectX::XMVectorAdd(DirectX::XMVectorSubtract(center, rVec), uVec));
            q[0].uv = { 0.0f, 0.0f }; q[0].color = { col.x, col.y, col.z, 1.0f };
            DirectX::XMStoreFloat3(&q[1].pos, DirectX::XMVectorAdd(DirectX::XMVectorAdd(center, rVec), uVec));
            q[1].uv = { 1.0f, 0.0f }; q[1].color = { col.x, col.y, col.z, 1.0f };
            DirectX::XMStoreFloat3(&q[2].pos, DirectX::XMVectorSubtract(DirectX::XMVectorAdd(center, rVec), uVec));
            q[2].uv = { 1.0f, 1.0f }; q[2].color = { col.x, col.y, col.z, 1.0f };
            DirectX::XMStoreFloat3(&q[3].pos, DirectX::XMVectorSubtract(DirectX::XMVectorSubtract(center, rVec), uVec));
            q[3].uv = { 0.0f, 1.0f }; q[3].color = { col.x, col.y, col.z, 1.0f };

            D3D11_MAPPED_SUBRESOURCE mvb = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(spriteVB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mvb))) {
                memcpy(mvb.pData, q, sizeof(q));
                g_pd3dDeviceContext->Unmap(spriteVB_, 0);
            }

            g_pd3dDeviceContext->OMSetBlendState(alphaBlend_, nullptr, 0xFFFFFFFF);
            g_pd3dDeviceContext->PSSetShader(spritePS_, nullptr, 0);
            g_pd3dDeviceContext->PSSetShaderResources(0, 1, &tex);
            uploadCB({ col.x, col.y, col.z, 1.0f }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 });

            g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &spriteVB_, &stride, &offset);
            g_pd3dDeviceContext->IASetIndexBuffer(spriteIB_, DXGI_FORMAT_R16_UINT, 0);
            g_pd3dDeviceContext->DrawIndexed(6, 0, 0);
        };

        // 0. Starfield Pass (matches RenderStarField / CEngineSkyRenderer::RenderStarField: additive before Sun/Moon #13)
        RenderStarField(viewNoTrans, projSky, env, assets, animTime);

        drawCelestial(env.sunDir, env.sunRadius, env.sunTex, env.sunColor);
        drawCelestial(env.moonDir, env.moonRadius, env.moonTex, env.moonColor);

        g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &vb_, &stride, &offset);
        g_pd3dDeviceContext->IASetIndexBuffer(ib_, DXGI_FORMAT_R16_UINT, 0);

        // 2. Outer Sky Dome (matches CEngineSkyRenderer::RenderOuterSky: ONE + ONE ADDITIVE on black!)
        {
            ID3D11ShaderResourceView* s0 = assets ? assets->GetOrCreateStandaloneTextureSRV(env.skyTex0) : nullptr;
            ID3D11ShaderResourceView* s1 = (assets && !env.skyTex1.empty()) ? assets->GetOrCreateStandaloneTextureSRV(env.skyTex1) : s0;
            if (!s1) s1 = s0;

            ID3D11ShaderResourceView* srvs[2] = { s0, s1 };
            g_pd3dDeviceContext->PSSetSamplers(0, 1, &samplerClampV_);
            g_pd3dDeviceContext->PSSetShaderResources(0, 2, srvs);
            g_pd3dDeviceContext->PSSetShader(outerPS_, nullptr, 0);
            g_pd3dDeviceContext->OMSetBlendState(addBlend_, nullptr, 0xFFFFFFFF);

            uploadCB(
                { env.skyGradTop.x, env.skyGradTop.y, env.skyGradTop.z, env.skyGradTopAlpha },
                { env.skyGradBottom.x, env.skyGradBottom.y, env.skyGradBottom.z, env.skyGradBottomAlpha },
                { env.skyTex1Blend, s0 ? 1.0f : 0.0f, 0.0f, 0.0f },
                { 0, 0, animTime, 0 });
            g_pd3dDeviceContext->DrawIndexed(outerSkyIndexCount_, outerSkyIndexOffset_, 0);
        }

        // 3. Base Band (below horizon, opaque fogColor, matches RenderBaseBand)
        {
            g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
            g_pd3dDeviceContext->PSSetShader(baseBandPS_, nullptr, 0);
            uploadCB(
                { env.fogColor.x, env.fogColor.y, env.fogColor.z, 1.0f },
                { env.skyGradBottom.x, env.skyGradBottom.y, env.skyGradBottom.z, 1.0f },
                { 0, 0, 0, 0 }, { 0, 0, 0, 0 });
            g_pd3dDeviceContext->DrawIndexed(baseBandIndexCount_, baseBandIndexOffset_, 0);
        }

        // 4. Dual Cloud Layer Dome (matches 73_PSHADER_INNER_SKY + premultiplied ONE/INV_SRC_ALPHA)
        {
            ID3D11ShaderResourceView* cL0 = assets ? assets->GetOrCreateStandaloneTextureSRV(env.cloudLowerTex) : nullptr;
            ID3D11ShaderResourceView* cL1 = (assets && !env.cloudLowerTex1.empty()) ? assets->GetOrCreateStandaloneTextureSRV(env.cloudLowerTex1) : cL0;
            ID3D11ShaderResourceView* cU0 = assets ? assets->GetOrCreateStandaloneTextureSRV(env.cloudUpperTex) : nullptr;
            ID3D11ShaderResourceView* cU1 = (assets && !env.cloudUpperTex1.empty()) ? assets->GetOrCreateStandaloneTextureSRV(env.cloudUpperTex1) : cU0;

            if (cL0 || cU0) {
                g_pd3dDeviceContext->OMSetBlendState(premulBlend_, nullptr, 0xFFFFFFFF);
                g_pd3dDeviceContext->PSSetShader(cloudPS_, nullptr, 0);
                g_pd3dDeviceContext->PSSetSamplers(0, 1, &sampler_);

                ID3D11ShaderResourceView* csrvs[4] = { cL0, cL1, cU0, cU1 };
                g_pd3dDeviceContext->PSSetShaderResources(0, 4, csrvs);

                float speedScale = env.cloudSpeedMultiplier * 0.04f;
                float u0 = std::fmod(animTime * env.cloudLowerSpeed * speedScale, 1.0f);
                float v0 = std::fmod(animTime * env.cloudLowerSpeed * speedScale * 0.35f, 1.0f);
                float u1 = std::fmod(animTime * env.cloudUpperSpeed * speedScale * 0.7f, 1.0f);
                float v1 = std::fmod(animTime * env.cloudUpperSpeed * speedScale * 0.25f, 1.0f);

                uploadCB(
                    { env.cloudColor.x, env.cloudColor.y, env.cloudColor.z, 1.0f },
                    { 0, 0, 0, 0 },
                    { u0, v0, u1, v1 },
                    { env.cloudLowerBlend, env.cloudUpperBlend, cL0 ? 1.0f : 0.0f, cU0 ? 1.0f : 0.0f });
                g_pd3dDeviceContext->DrawIndexed(cloudIndexCount_, cloudIndexOffset_, 0);
            }
        }

        ID3D11ShaderResourceView* nullSRVs[4] = { nullptr, nullptr, nullptr, nullptr };
        g_pd3dDeviceContext->PSSetShaderResources(0, 4, nullSRVs);
        g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    }

    bool EnsureInitialized(const EvaluatedEnvironment& env) {
        if (initialized_) return true;
        if (!g_pd3dDevice) return false;

        static const char* kSkyShaderSrc = R"(
            cbuffer SkyCB : register(b0) {
                matrix ViewProj;
                float4 Color0;
                float4 Color1;
                float4 Params;
                float4 Flags;
            };

            Texture2D Tex0 : register(t0);
            Texture2D Tex1 : register(t1);
            Texture2D Tex2 : register(t2);
            Texture2D Tex3 : register(t3);
            SamplerState LinearSampler : register(s0);

            struct VSIn {
                float3 pos   : POSITION;
                float4 color : COLOR0;
                float2 uv    : TEXCOORD0;
            };

            struct PSIn {
                float4 svPos : SV_POSITION;
                float4 color : COLOR0;
                float2 uv    : TEXCOORD0;
            };

            PSIn SkyVS(VSIn i) {
                PSIn o;
                o.svPos = mul(float4(i.pos, 1.0f), ViewProj);
                o.color = i.color;
                o.uv = i.uv;
                return o;
            }

            float4 BaseBandPS(PSIn i) : SV_TARGET {
                return float4(Color0.rgb, 1.0f);
            }

            // Matches 71_PSHADER_OUTER_SKY + 2_VSHADER_OUTER_SKY
            float4 OuterSkyPS(PSIn i) : SV_TARGET {
                float4 v0 = saturate(lerp(Color0, Color1, saturate(i.color.a)));
                if (Params.y > 0.5f) {
                    float4 t0 = Tex0.Sample(LinearSampler, i.uv);
                    float4 t1 = Tex1.Sample(LinearSampler, i.uv);
                    float4 r0 = lerp(t0, t1, saturate(Params.x));
                    float4 outCol = lerp(r0, v0, saturate(v0.a));
                    return float4(outCol.rgb, 1.0f);
                }
                return float4(v0.rgb, 1.0f);
            }

            // Matches 73_PSHADER_INNER_SKY: 4-texture crossfade + premultiplied layer composite
            float4 CloudPS(PSIn i) : SV_TARGET {
                float4 t0 = (Flags.z > 0.5f) ? Tex0.Sample(LinearSampler, i.uv + Params.xy) : float4(0, 0, 0, 0);
                float4 t1 = (Flags.z > 0.5f) ? Tex1.Sample(LinearSampler, i.uv + Params.xy) : float4(0, 0, 0, 0);
                float4 t2 = (Flags.w > 0.5f) ? Tex2.Sample(LinearSampler, i.uv + Params.zw) : float4(0, 0, 0, 0);
                float4 t3 = (Flags.w > 0.5f) ? Tex3.Sample(LinearSampler, i.uv + Params.zw) : float4(0, 0, 0, 0);

                float4 r1 = saturate(lerp(t0, t1, saturate(Flags.x)));
                float4 r0 = saturate(lerp(t2, t3, saturate(Flags.y)));

                r0.rgb = saturate(r0.rgb * r0.a);
                r0.rgb = lerp(r0.rgb, r1.rgb, r1.a);
                r0.a   = saturate(r1.a + r0.a);
                r0     = saturate(r0 * saturate(i.color.a));
                r0.rgb = saturate(r0.rgb * Color0.rgb * 2.0f);
                return r0;
            }

            // Matches 72_PSHADER_SKY_SPRITE: mul r0, t0, v0
            float4 SpritePS(PSIn i) : SV_TARGET {
                return Tex0.Sample(LinearSampler, i.uv) * Color0;
            }
        )";

        auto compile = [&](const char* entry, const char* target, ID3DBlob** outBlob) -> bool {
            ID3DBlob* err = nullptr;
            HRESULT hr = D3DCompile(kSkyShaderSrc, strlen(kSkyShaderSrc), nullptr, nullptr, nullptr, entry, target, 0, 0, outBlob, &err);
            if (err) err->Release();
            return SUCCEEDED(hr);
        };

        ID3DBlob* vsBlob = nullptr;
        ID3DBlob* bbBlob = nullptr;
        ID3DBlob* osBlob = nullptr;
        ID3DBlob* clBlob = nullptr;
        ID3DBlob* spBlob = nullptr;
        if (!compile("SkyVS", "vs_4_0", &vsBlob)) return false;
        if (!compile("BaseBandPS", "ps_4_0", &bbBlob)) { vsBlob->Release(); return false; }
        if (!compile("OuterSkyPS", "ps_4_0", &osBlob)) { vsBlob->Release(); bbBlob->Release(); return false; }
        if (!compile("CloudPS", "ps_4_0", &clBlob)) { vsBlob->Release(); bbBlob->Release(); osBlob->Release(); return false; }
        if (!compile("SpritePS", "ps_4_0", &spBlob)) { vsBlob->Release(); bbBlob->Release(); osBlob->Release(); clBlob->Release(); return false; }

        g_pd3dDevice->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs_);
        g_pd3dDevice->CreatePixelShader(bbBlob->GetBufferPointer(), bbBlob->GetBufferSize(), nullptr, &baseBandPS_);
        g_pd3dDevice->CreatePixelShader(osBlob->GetBufferPointer(), osBlob->GetBufferSize(), nullptr, &outerPS_);
        g_pd3dDevice->CreatePixelShader(clBlob->GetBufferPointer(), clBlob->GetBufferSize(), nullptr, &cloudPS_);
        g_pd3dDevice->CreatePixelShader(spBlob->GetBufferPointer(), spBlob->GetBufferSize(), nullptr, &spritePS_);

        D3D11_INPUT_ELEMENT_DESC desc[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        g_pd3dDevice->CreateInputLayout(desc, 3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout_);
        vsBlob->Release(); bbBlob->Release(); osBlob->Release(); clBlob->Release(); spBlob->Release();

        std::vector<SkyVertex> verts(443);
        std::vector<uint16_t> indices(4320, 0);

        // 1. Outer Sky Mesh (verts 0..72, indices 0..323)
        {
            verts[0] = { { 0.0f, 7000.0f, 0.0f }, { 1, 1, 1, 0.0f }, { 0.0f, -0.0001f } };
            const float angleStep = 6.28318548f / 35.0f;
            const float texStep = 1.0f / 35.0f;
            float angle = 0.0f;
            float texU = 0.0f;
            int cv = 1;
            for (int step = 0; step < 36; ++step) {
                if (step == 35) angle = 0.0f;
                float c = std::cos(angle);
                float s = std::sin(angle);
                verts[cv++] = { { c * 6500.0f, -500.0f, s * 6500.0f }, { 1, 1, 1, 1.0f }, { texU, 1.0f } };
                verts[cv++] = { { c * 6500.0f, 7000.0f, s * 6500.0f }, { 1, 1, 1, 0.0f }, { texU, 0.0f } };
                texU += texStep;
                angle += angleStep;
            }
            int idx = 0;
            uint16_t v = 2;
            for (int c = 0; c < 35; ++c) {
                indices[idx++] = 0;
                indices[idx++] = v;
                v += 2;
                indices[idx++] = v;
            }
            indices[idx++] = 0;
            indices[idx++] = v;
            indices[idx++] = 2;

            v = 1;
            for (int c = 0; c < 35; ++c) {
                indices[idx++] = v;     indices[idx++] = v + 2; indices[idx++] = v + 1;
                indices[idx++] = v + 2; indices[idx++] = v + 3; indices[idx++] = v + 1;
                v += 2;
            }
            indices[idx++] = v; indices[idx++] = 1; indices[idx++] = v + 1;
            indices[idx++] = 1; indices[idx++] = 2; indices[idx++] = v + 1;

            outerSkyIndexOffset_ = 0;
            outerSkyIndexCount_ = static_cast<UINT>(idx);
        }

        // 2. Cloud Mesh (verts 73..405, indices 324..2051)
        {
            const float kCloudLowAngle = 0.47123894f;
            const float kCloudHighAngle = 1.5707964f;
            const float kCloudVFactor = (kCloudLowAngle - kCloudHighAngle) / 8.0f;
            const float kCloudMaxDiam = std::cos(kCloudLowAngle) * 13000.0f;
            const float kCloudAlphaFactor = 1.105f;
            const float kSkyInvStepsH = 1.0f / 36.0f;

            const uint16_t vOffset = 73;
            int v = 0;
            for (int cv = 0; cv < 9; ++cv) {
                float vangle = cv * kCloudVFactor + kCloudHighAngle;
                float cosV = std::cos(vangle);
                float sinV = std::sin(vangle);
                float ypos = sinV * 3250.0f + env.cloudHeightOffset;
                float xzrad = cosV * 6500.0f;
                float texMul = (env.cloudTexCoordOffset - sinV) * env.cloudTexCoordMultiplier;
                float alpha = std::clamp(1.0f - cosV * kCloudAlphaFactor, 0.0f, 1.0f);

                for (int ch = 0; ch < 37; ++ch) {
                    int ch2 = (ch >= 36) ? 0 : ch;
                    float theta = ch2 * kSkyInvStepsH * 6.2831853f;
                    float xpos = xzrad * std::sin(theta);
                    float zpos = xzrad * std::cos(theta);
                    float u = (xpos / kCloudMaxDiam) * texMul;
                    float vv = (zpos / kCloudMaxDiam) * texMul;
                    verts[vOffset + v++] = { { xpos, ypos, zpos }, { 1, 1, 1, alpha }, { u, vv } };
                }
            }

            cloudIndexOffset_ = 324;
            int idx = 0;
            for (int cv = 0; cv < 8; ++cv) {
                for (int ch = 0; ch < 36; ++ch) {
                    uint16_t v0 = static_cast<uint16_t>(vOffset + cv * 37 + ch);
                    uint16_t v1 = static_cast<uint16_t>(vOffset + (cv + 1) * 37 + ch);
                    uint16_t v2 = static_cast<uint16_t>(vOffset + (cv + 1) * 37 + ch + 1);
                    uint16_t v3 = static_cast<uint16_t>(vOffset + cv * 37 + ch + 1);
                    indices[cloudIndexOffset_ + idx++] = v0;
                    indices[cloudIndexOffset_ + idx++] = v2;
                    indices[cloudIndexOffset_ + idx++] = v1;
                    indices[cloudIndexOffset_ + idx++] = v2;
                    indices[cloudIndexOffset_ + idx++] = v0;
                    indices[cloudIndexOffset_ + idx++] = v3;
                }
            }
            cloudIndexCount_ = static_cast<UINT>(idx);
        }

        // 3. Base Band Mesh (verts 406..442, indices 2052..2159)
        {
            const uint16_t vOffset = 406;
            verts[vOffset] = { { 0.0f, -10000.0f, 0.0f }, { 1, 1, 1, 0.0f }, { 0.0f, 0.0f } };
            const float angleStep = 6.28318548f / 35.0f;
            float angle = 0.0f;
            for (int step = 0; step < 36; ++step) {
                if (step == 35) angle = 0.0f;
                float c = std::cos(angle);
                float s = std::sin(angle);
                verts[vOffset + 1 + step] = { { c * 6500.0f, -500.0f, s * 6500.0f }, { 1, 1, 1, 1.0f }, { 0.0f, 0.0f } };
                angle += angleStep;
            }

            baseBandIndexOffset_ = 2052;
            int idx = 0;
            for (int c = 0; c < 35; ++c) {
                indices[baseBandIndexOffset_ + idx++] = vOffset;
                indices[baseBandIndexOffset_ + idx++] = static_cast<uint16_t>(vOffset + 1 + c);
                indices[baseBandIndexOffset_ + idx++] = static_cast<uint16_t>(vOffset + 2 + c);
            }
            indices[baseBandIndexOffset_ + idx++] = vOffset;
            indices[baseBandIndexOffset_ + idx++] = static_cast<uint16_t>(vOffset + 36);
            indices[baseBandIndexOffset_ + idx++] = static_cast<uint16_t>(vOffset + 1);
            baseBandIndexCount_ = static_cast<UINT>(idx);
        }

        D3D11_BUFFER_DESC vbd = {};
        vbd.ByteWidth = static_cast<UINT>(verts.size() * sizeof(SkyVertex));
        vbd.Usage = D3D11_USAGE_IMMUTABLE;
        vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vinit = { verts.data(), 0, 0 };
        g_pd3dDevice->CreateBuffer(&vbd, &vinit, &vb_);

        D3D11_BUFFER_DESC ibd = {};
        ibd.ByteWidth = static_cast<UINT>(indices.size() * sizeof(uint16_t));
        ibd.Usage = D3D11_USAGE_IMMUTABLE;
        ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA iinit = { indices.data(), 0, 0 };
        g_pd3dDevice->CreateBuffer(&ibd, &iinit, &ib_);

        D3D11_BUFFER_DESC svbd = {};
        svbd.ByteWidth = sizeof(SkyVertex) * 4;
        svbd.Usage = D3D11_USAGE_DYNAMIC;
        svbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        svbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_pd3dDevice->CreateBuffer(&svbd, nullptr, &spriteVB_);

        uint16_t sInds[6] = { 0, 1, 2, 0, 2, 3 };
        D3D11_BUFFER_DESC sibd = {};
        sibd.ByteWidth = sizeof(sInds);
        sibd.Usage = D3D11_USAGE_IMMUTABLE;
        sibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA sInit = { sInds, 0, 0 };
        g_pd3dDevice->CreateBuffer(&sibd, &sInit, &spriteIB_);

        D3D11_BUFFER_DESC cbd = {};
        cbd.ByteWidth = sizeof(SkyCB);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        g_pd3dDevice->CreateBuffer(&cbd, nullptr, &cb_);

        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        g_pd3dDevice->CreateSamplerState(&sd, &sampler_);

        sd.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        g_pd3dDevice->CreateSamplerState(&sd, &samplerClampV_);

        sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        g_pd3dDevice->CreateSamplerState(&sd, &samplerClampUV_);

        D3D11_RASTERIZER_DESC rsd = {};
        rsd.FillMode = D3D11_FILL_SOLID;
        rsd.CullMode = D3D11_CULL_NONE;
        rsd.DepthClipEnable = TRUE;
        g_pd3dDevice->CreateRasterizerState(&rsd, &rs_);

        D3D11_DEPTH_STENCIL_DESC dsd = {};
        dsd.DepthEnable = FALSE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        g_pd3dDevice->CreateDepthStencilState(&dsd, &dss_);

        // Preserve destination alpha = 1.0 in offscreen RT so ImGui::Image never punches holes!
        const UINT8 rgbWriteOnly =
            D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;

        D3D11_BLEND_DESC abd = {};
        abd.RenderTarget[0].BlendEnable = TRUE;
        abd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        abd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        abd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        abd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
        abd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        abd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        abd.RenderTarget[0].RenderTargetWriteMask = rgbWriteOnly;
        g_pd3dDevice->CreateBlendState(&abd, &alphaBlend_);

        // Additive (ONE, ONE) for OuterSky dome (matches CEngineSkyRenderer::RenderOuterSky)
        D3D11_BLEND_DESC addbd = abd;
        addbd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
        addbd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
        g_pd3dDevice->CreateBlendState(&addbd, &addBlend_);

        // Premultiplied alpha (ONE, INV_SRC_ALPHA) for Clouds (matches CEngineSkyRenderer::RenderClouds)
        D3D11_BLEND_DESC pbd = abd;
        pbd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
        pbd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        g_pd3dDevice->CreateBlendState(&pbd, &premulBlend_);

        // Screen blend (ONE, INV_SRC_COLOR) for Sun Flare & Lens Flare (matches SunFlareRestoration / RenderSunFlare #13)
        D3D11_BLEND_DESC sbd = abd;
        sbd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
        sbd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_COLOR;
        g_pd3dDevice->CreateBlendState(&sbd, &screenBlend_);

        // Color-write disabled blend state for Sun hardware occlusion billboard query (#13)
        D3D11_BLEND_DESC ncbd = {};
        ncbd.RenderTarget[0].BlendEnable = FALSE;
        ncbd.RenderTarget[0].RenderTargetWriteMask = 0;
        g_pd3dDevice->CreateBlendState(&ncbd, &noColorBlend_);

        // Depth test LESS_EQUAL, depth write OFF for occlusion query
        D3D11_DEPTH_STENCIL_DESC dsdOcc = {};
        dsdOcc.DepthEnable = TRUE;
        dsdOcc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dsdOcc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        g_pd3dDevice->CreateDepthStencilState(&dsdOcc, &dssDepthTestOnly_);

        D3D11_QUERY_DESC qd = {};
        qd.Query = D3D11_QUERY_OCCLUSION;
        g_pd3dDevice->CreateQuery(&qd, &occlusionQuery_[0]);
        g_pd3dDevice->CreateQuery(&qd, &occlusionQuery_[1]);

        initialized_ = true;
        return true;
    }

    struct StarData {
        DirectX::XMFLOAT3 pos;   // DX11 Y-up hemisphere (R = 6500)
        DirectX::XMFLOAT3 col;
        float twinklePhase = 0.0f;
        float twinkleMin = 0.3f;
    };

    void EnsureStarsLoaded(const std::string& gameRoot, const EvaluatedEnvironment& env) {
        if (starsLoaded_) return;
        starsLoaded_ = true;
        stars_.clear();

        namespace fs = std::filesystem;
        // 1. Try prebuilt retail Data/Misc/stars.dat (24-byte CTVertexColTex1 records)
        if (!gameRoot.empty()) {
            for (const auto& cand : {
                fs::path(gameRoot) / "Data" / "Misc" / "stars.dat",
                fs::path(gameRoot) / "Resources" / "Data" / "Misc" / "stars.dat" }) {
                std::ifstream in(cand, std::ios::binary);
                if (!in.is_open()) continue;
                uint32_t count = 0;
                in.read(reinterpret_cast<char*>(&count), 4);
                if (count > 0 && count < 100000) {
                    stars_.reserve(count);
                    for (uint32_t i = 0; i < count; ++i) {
                        float fx = 0, fy = 0, fz = 0, u1 = 0, v1 = 0;
                        uint32_t argb = 0;
                        in.read(reinterpret_cast<char*>(&fx), 4);
                        in.read(reinterpret_cast<char*>(&fy), 4);
                        in.read(reinterpret_cast<char*>(&fz), 4);
                        in.read(reinterpret_cast<char*>(&argb), 4);
                        in.read(reinterpret_cast<char*>(&u1), 4);
                        in.read(reinterpret_cast<char*>(&v1), 4);
                        if (!in.good()) break;
                        StarData s;
                        // Fable Z-up -> DX11 Y-up
                        s.pos = { fx, fz, fy };
                        s.col = {
                            static_cast<float>((argb >> 16) & 0xFFu) / 255.0f,
                            static_cast<float>((argb >> 8)  & 0xFFu) / 255.0f,
                            static_cast<float>( argb        & 0xFFu) / 255.0f
                        };
                        s.twinklePhase = u1;
                        s.twinkleMin = std::clamp(v1, 0.1f, 1.0f);
                        stars_.push_back(s);
                    }
                    if (!stars_.empty()) return;
                }
            }

            // 2. Fallback: build from Data/Misc/star_chart.tga with exact RenderStarField seed=42 projection
            for (const auto& cand : {
                fs::path(gameRoot) / "Data" / "Misc" / "star_chart.tga",
                fs::path(gameRoot) / "Resources" / "Data" / "Misc" / "star_chart.tga" }) {
                if (!fs::exists(cand)) continue;
                int w = 0, h = 0, ch = 0;
                unsigned char* px = stbi_load(cand.string().c_str(), &w, &h, &ch, 4);
                if (px && w > 0 && h > 0) {
                    uint32_t rng = 42u;
                    auto rand01 = [&]() -> float {
                        rng = rng * 214013u + 2531011u;
                        return static_cast<float>((rng >> 16) & 0x7FFFu) / 32767.0f;
                    };
                    float halfN = static_cast<float>(w) * 0.5f;
                    for (int y = 0; y < h; ++y) {
                        for (int x = 0; x < w; ++x) {
                            size_t idx = (static_cast<size_t>(y) * w + x) * 4;
                            uint8_t r = px[idx + 0], g = px[idx + 1], b = px[idx + 2];
                            if (r < 6 && g < 6 && b < 6) continue;
                            float cx = (static_cast<float>(x) + rand01() - halfN) / halfN;
                            float cy = (static_cast<float>(y) + rand01() - halfN) / halfN;
                            float mag = std::sqrt(cx * cx + cy * cy);
                            if (mag > 1.0f || mag < 1e-5f) continue;
                            float ang = mag * 1.57079633f;
                            float sA = std::sin(ang) * 6500.0f;
                            float cA = std::cos(ang) * 6500.0f;
                            StarData s;
                            s.pos = { (cx / mag) * sA, cA, (cy / mag) * sA };
                            s.col = { r / 255.0f, g / 255.0f, b / 255.0f };
                            s.twinklePhase = rand01() * env.twinkleInterval;
                            s.twinkleMin = env.twinkleMin + rand01() * (std::max)(0.0f, env.twinkleMax - env.twinkleMin);
                            stars_.push_back(s);
                        }
                    }
                    stbi_image_free(px);
                    if (!stars_.empty()) return;
                }
                else if (px) {
                    stbi_image_free(px);
                }
            }
        }

        // 3. Deterministic procedural hemisphere fallback if neither file exists
        uint32_t rng = 42u;
        auto rand01 = [&]() -> float {
            rng = rng * 214013u + 2531011u;
            return static_cast<float>((rng >> 16) & 0x7FFFu) / 32767.0f;
        };
        stars_.reserve(900);
        for (int i = 0; i < 900; ++i) {
            float u = rand01();
            float v = rand01();
            float theta = u * 6.2831853f;
            float cosPhi = 0.08f + v * 0.92f;
            float sinPhi = std::sqrt((std::max)(0.0f, 1.0f - cosPhi * cosPhi));
            StarData s;
            s.pos = { sinPhi * std::cos(theta) * 6500.0f, cosPhi * 6500.0f, sinPhi * std::sin(theta) * 6500.0f };
            float br = 0.55f + 0.45f * rand01();
            s.col = { br, br * (0.94f + 0.06f * rand01()), br * (0.88f + 0.12f * rand01()) };
            s.twinklePhase = rand01() * env.twinkleInterval;
            s.twinkleMin = 0.30f + 0.55f * rand01();
            stars_.push_back(s);
        }
    }

    void RenderStarField(
        const DirectX::XMMATRIX& viewNoTrans,
        const DirectX::XMMATRIX& projSky,
        const EvaluatedEnvironment& env,
        TerrainAssets* assets,
        float animTime)
    {
        float maxC = (std::max)(env.starsColor.x, (std::max)(env.starsColor.y, env.starsColor.z));
        if (maxC <= 0.004f || !g_pd3dDeviceContext || !g_pd3dDevice) return;

        EnsureStarsLoaded(assets ? assets->GetGameRoot() : "", env);
        if (stars_.empty()) return;

        ID3D11ShaderResourceView* starSRV = assets ? assets->GetOrCreateStandaloneTextureSRV(env.starTex) : nullptr;
        if (!starSRV && assets) starSRV = assets->GetOrCreateStandaloneTextureSRV("GRAPHIC_ATMOSPHERIC_STAR");

        // Extract camera right/up from viewNoTrans for camera-facing star quads
        DirectX::XMFLOAT4X4 vm;
        DirectX::XMStoreFloat4x4(&vm, viewNoTrans);
        DirectX::XMFLOAT3 camR = { vm._11, vm._21, vm._31 };
        DirectX::XMFLOAT3 camU = { vm._12, vm._22, vm._32 };

        float halfSz = std::clamp(env.starSize, 4.0f, 48.0f) * 1.8f;
        float twSpeed = (env.twinkleSpeed > 0.01f) ? env.twinkleSpeed : 2.0f;

        std::vector<SkyVertex> verts;
        verts.reserve(stars_.size() * 6);
        for (const auto& s : stars_) {
            float tw = 0.5f + 0.5f * std::sin(animTime * twSpeed + s.twinklePhase * 2.5f);
            float brightness = s.twinkleMin + (1.0f - s.twinkleMin) * tw;
            DirectX::XMFLOAT4 col = {
                s.col.x * env.starsColor.x * brightness,
                s.col.y * env.starsColor.y * brightness,
                s.col.z * env.starsColor.z * brightness,
                1.0f
            };
            if (col.x < 0.003f && col.y < 0.003f && col.z < 0.003f) continue;

            DirectX::XMFLOAT3 rV = { camR.x * halfSz, camR.y * halfSz, camR.z * halfSz };
            DirectX::XMFLOAT3 uV = { camU.x * halfSz, camU.y * halfSz, camU.z * halfSz };
            DirectX::XMFLOAT3 p0 = { s.pos.x - rV.x + uV.x, s.pos.y - rV.y + uV.y, s.pos.z - rV.z + uV.z };
            DirectX::XMFLOAT3 p1 = { s.pos.x + rV.x + uV.x, s.pos.y + rV.y + uV.y, s.pos.z + rV.z + uV.z };
            DirectX::XMFLOAT3 p2 = { s.pos.x + rV.x - uV.x, s.pos.y + rV.y - uV.y, s.pos.z + rV.z - uV.z };
            DirectX::XMFLOAT3 p3 = { s.pos.x - rV.x - uV.x, s.pos.y - rV.y - uV.y, s.pos.z - rV.z - uV.z };
            verts.push_back({ p0, col, { 0.0f, 0.0f } });
            verts.push_back({ p1, col, { 1.0f, 0.0f } });
            verts.push_back({ p2, col, { 1.0f, 1.0f } });
            verts.push_back({ p0, col, { 0.0f, 0.0f } });
            verts.push_back({ p2, col, { 1.0f, 1.0f } });
            verts.push_back({ p3, col, { 0.0f, 1.0f } });
        }
        if (verts.empty()) return;

        if (!starVB_ || starVBCapVerts_ < verts.size()) {
            if (starVB_) { starVB_->Release(); starVB_ = nullptr; }
            starVBCapVerts_ = verts.size() + 256;
            D3D11_BUFFER_DESC vbd = {};
            vbd.ByteWidth = static_cast<UINT>(starVBCapVerts_ * sizeof(SkyVertex));
            vbd.Usage = D3D11_USAGE_DYNAMIC;
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            g_pd3dDevice->CreateBuffer(&vbd, nullptr, &starVB_);
        }
        if (!starVB_) return;

        D3D11_MAPPED_SUBRESOURCE mv = {};
        if (SUCCEEDED(g_pd3dDeviceContext->Map(starVB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mv))) {
            std::memcpy(mv.pData, verts.data(), verts.size() * sizeof(SkyVertex));
            g_pd3dDeviceContext->Unmap(starVB_, 0);
        }

        DirectX::XMMATRIX vpT = DirectX::XMMatrixTranspose(DirectX::XMMatrixMultiply(viewNoTrans, projSky));
        D3D11_MAPPED_SUBRESOURCE mc = {};
        if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mc))) {
            auto* cb = reinterpret_cast<SkyCB*>(mc.pData);
            cb->viewProj = vpT;
            cb->color0 = { 1.0f, 1.0f, 1.0f, 1.0f };
            cb->color1 = { 0, 0, 0, 0 };
            cb->params = { 0, 0, 0, 0 };
            cb->flags = { 0, 0, 0, 0 };
            g_pd3dDeviceContext->Unmap(cb_, 0);
        }

        UINT stride = sizeof(SkyVertex), offset = 0;
        g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &starVB_, &stride, &offset);
        g_pd3dDeviceContext->OMSetBlendState(addBlend_, nullptr, 0xFFFFFFFF);
        g_pd3dDeviceContext->PSSetShader(spritePS_, nullptr, 0);
        g_pd3dDeviceContext->PSSetSamplers(0, 1, &samplerClampUV_);
        g_pd3dDeviceContext->PSSetShaderResources(0, 1, &starSRV);
        g_pd3dDeviceContext->Draw(static_cast<UINT>(verts.size()), 0);
    }

public:
    // Post-scene Sun Flare & Lens Flare with hardware D3D11_QUERY_OCCLUSION (matches SunFlareRestoration + RenderSunFlare #13)
    void RenderSunFlare(
        const DirectX::XMFLOAT3& camPos,
        const DirectX::XMMATRIX& view,
        const DirectX::XMMATRIX& proj,
        const EvaluatedEnvironment& env,
        TerrainAssets* assets,
        int vpW,
        int vpH)
    {
        if (!g_pd3dDeviceContext || !EnsureInitialized(env) || vpW <= 16 || vpH <= 16) return;
        if (env.sunDir.y < -0.12f) { lastFlareAlpha_ = 0.0f; return; }

        // Check if sun is in front of camera
        DirectX::XMVECTOR sunFarW = DirectX::XMVectorSet(
            camPos.x + env.sunDir.x * 2000.0f,
            camPos.y + env.sunDir.y * 2000.0f,
            camPos.z + env.sunDir.z * 2000.0f, 1.0f);
        DirectX::XMVECTOR sunView = DirectX::XMVector4Transform(sunFarW, view);
        if (DirectX::XMVectorGetZ(sunView) <= 0.01f) { lastFlareAlpha_ = 0.0f; return; }

        DirectX::XMMATRIX vp = DirectX::XMMatrixMultiply(view, proj);
        DirectX::XMVECTOR sunClip = DirectX::XMVector4Transform(sunFarW, vp);
        float w = DirectX::XMVectorGetW(sunClip);
        if (w <= 0.01f) { lastFlareAlpha_ = 0.0f; return; }
        float sunNdcX = DirectX::XMVectorGetX(sunClip) / w;
        float sunNdcY = DirectX::XMVectorGetY(sunClip) / w;
        float sunScrX = (sunNdcX * 0.5f + 0.5f) * static_cast<float>(vpW);
        float sunScrY = (-sunNdcY * 0.5f + 0.5f) * static_cast<float>(vpH);

        // 1. Hardware Occlusion Query (SunFlareRestoration: dist = farZ*0.099, radius = dist*0.15)
        float occDist = 792.0f;
        float occRad = occDist * 0.15f;
        DirectX::XMFLOAT3 occCenter = {
            camPos.x + env.sunDir.x * occDist,
            camPos.y + env.sunDir.y * occDist,
            camPos.z + env.sunDir.z * occDist
        };
        DirectX::XMFLOAT4X4 vm;
        DirectX::XMStoreFloat4x4(&vm, view);
        DirectX::XMFLOAT3 camR = { vm._11, vm._21, vm._31 };
        DirectX::XMFLOAT3 camU = { vm._12, vm._22, vm._32 };

        // Project disc edge to compute expected maxPixels
        DirectX::XMVECTOR edgeW = DirectX::XMVectorSet(
            occCenter.x + camR.x * occRad, occCenter.y + camR.y * occRad, occCenter.z + camR.z * occRad, 1.0f);
        DirectX::XMVECTOR edgeClip = DirectX::XMVector4Transform(edgeW, vp);
        float ew = (std::max)(0.01f, DirectX::XMVectorGetW(edgeClip));
        float edgeScrX = (DirectX::XMVectorGetX(edgeClip) / ew * 0.5f + 0.5f) * static_cast<float>(vpW);
        float edgeScrY = (-DirectX::XMVectorGetY(edgeClip) / ew * 0.5f + 0.5f) * static_cast<float>(vpH);
        float radPx = std::sqrt((edgeScrX - sunScrX) * (edgeScrX - sunScrX) + (edgeScrY - sunScrY) * (edgeScrY - sunScrY));
        float maxPixels = (std::max)(1.0f, 3.14159265f * radPx * radPx);

        int readSlot = occFrameIdx_ & 1;
        int writeSlot = (occFrameIdx_ + 1) & 1;
        occFrameIdx_++;

        if (occQueryInFlight_[readSlot] && occlusionQuery_[readSlot]) {
            UINT64 visPixels = 0;
            if (g_pd3dDeviceContext->GetData(occlusionQuery_[readSlot], &visPixels, sizeof(visPixels), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK) {
                lastFlareAlpha_ = std::clamp(static_cast<float>(visPixels) / maxPixels, 0.0f, 1.0f);
                occQueryInFlight_[readSlot] = false;
            }
        }

        // Issue new occlusion query against live scene depth buffer (color write OFF)
        if (!occQueryInFlight_[writeSlot] && occlusionQuery_[writeSlot] && spriteVB_ && spriteIB_) {
            SkyVertex oq[4];
            DirectX::XMFLOAT3 rV = { camR.x * occRad, camR.y * occRad, camR.z * occRad };
            DirectX::XMFLOAT3 uV = { camU.x * occRad, camU.y * occRad, camU.z * occRad };
            oq[0] = { { occCenter.x - rV.x + uV.x, occCenter.y - rV.y + uV.y, occCenter.z - rV.z + uV.z }, {1,1,1,1}, {0,0} };
            oq[1] = { { occCenter.x + rV.x + uV.x, occCenter.y + rV.y + uV.y, occCenter.z + rV.z + uV.z }, {1,1,1,1}, {1,0} };
            oq[2] = { { occCenter.x + rV.x - uV.x, occCenter.y + rV.y - uV.y, occCenter.z + rV.z - uV.z }, {1,1,1,1}, {1,1} };
            oq[3] = { { occCenter.x - rV.x - uV.x, occCenter.y - rV.y - uV.y, occCenter.z - rV.z - uV.z }, {1,1,1,1}, {0,1} };

            D3D11_MAPPED_SUBRESOURCE mv = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(spriteVB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mv))) {
                std::memcpy(mv.pData, oq, sizeof(oq));
                g_pd3dDeviceContext->Unmap(spriteVB_, 0);
            }
            D3D11_MAPPED_SUBRESOURCE mc = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mc))) {
                auto* cb = reinterpret_cast<SkyCB*>(mc.pData);
                cb->viewProj = DirectX::XMMatrixTranspose(vp);
                cb->color0 = { 1, 1, 1, 1 };
                g_pd3dDeviceContext->Unmap(cb_, 0);
            }
            UINT stride = sizeof(SkyVertex), off = 0;
            g_pd3dDeviceContext->IASetInputLayout(layout_);
            g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &spriteVB_, &stride, &off);
            g_pd3dDeviceContext->IASetIndexBuffer(spriteIB_, DXGI_FORMAT_R16_UINT, 0);
            g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
            g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
            g_pd3dDeviceContext->PSSetShader(nullptr, nullptr, 0);
            g_pd3dDeviceContext->RSSetState(rs_);
            g_pd3dDeviceContext->OMSetDepthStencilState(dssDepthTestOnly_, 0);
            g_pd3dDeviceContext->OMSetBlendState(noColorBlend_, nullptr, 0xFFFFFFFF);
            g_pd3dDeviceContext->Begin(occlusionQuery_[writeSlot]);
            g_pd3dDeviceContext->DrawIndexed(6, 0, 0);
            g_pd3dDeviceContext->End(occlusionQuery_[writeSlot]);
            occQueryInFlight_[writeSlot] = true;
        }

        if (lastFlareAlpha_ < 0.004f) return;

        // 2. Screen-Space Lens Flare Elements + Main Sun Flare (Screen blend: ONE, INV_SRC_COLOR, depth OFF)
        float midX = static_cast<float>(vpW) * 0.5f;
        float midY = static_cast<float>(vpH) * 0.5f;
        float dxSun = sunScrX - midX;
        float dySun = sunScrY - midY;
        float halfDiag = std::sqrt(midX * midX + midY * midY);
        float distScale = std::clamp(std::sqrt(dxSun * dxSun + dySun * dySun) / (std::max)(1.0f, halfDiag), 0.0f, 1.0f);

        auto drawScreenQuad = [&](float cx, float cy, float rPx, const DirectX::XMFLOAT3& col, ID3D11ShaderResourceView* tex) {
            if (!tex || rPx < 1.0f || (col.x < 0.003f && col.y < 0.003f && col.z < 0.003f)) return;
            float x0 = ((cx - rPx) / static_cast<float>(vpW)) * 2.0f - 1.0f;
            float x1 = ((cx + rPx) / static_cast<float>(vpW)) * 2.0f - 1.0f;
            float y0 = 1.0f - ((cy - rPx) / static_cast<float>(vpH)) * 2.0f;
            float y1 = 1.0f - ((cy + rPx) / static_cast<float>(vpH)) * 2.0f;

            SkyVertex q[4] = {
                { { x0, y0, 0.5f }, { col.x, col.y, col.z, 1.0f }, { 0.0f, 0.0f } },
                { { x1, y0, 0.5f }, { col.x, col.y, col.z, 1.0f }, { 1.0f, 0.0f } },
                { { x1, y1, 0.5f }, { col.x, col.y, col.z, 1.0f }, { 1.0f, 1.0f } },
                { { x0, y1, 0.5f }, { col.x, col.y, col.z, 1.0f }, { 0.0f, 1.0f } }
            };
            D3D11_MAPPED_SUBRESOURCE mv = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(spriteVB_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mv))) {
                std::memcpy(mv.pData, q, sizeof(q));
                g_pd3dDeviceContext->Unmap(spriteVB_, 0);
            }
            D3D11_MAPPED_SUBRESOURCE mc = {};
            if (SUCCEEDED(g_pd3dDeviceContext->Map(cb_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mc))) {
                auto* cb = reinterpret_cast<SkyCB*>(mc.pData);
                cb->viewProj = DirectX::XMMatrixIdentity();
                cb->color0 = { col.x, col.y, col.z, 1.0f };
                g_pd3dDeviceContext->Unmap(cb_, 0);
            }
            UINT stride = sizeof(SkyVertex), off = 0;
            g_pd3dDeviceContext->IASetInputLayout(layout_);
            g_pd3dDeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            g_pd3dDeviceContext->IASetVertexBuffers(0, 1, &spriteVB_, &stride, &off);
            g_pd3dDeviceContext->IASetIndexBuffer(spriteIB_, DXGI_FORMAT_R16_UINT, 0);
            g_pd3dDeviceContext->VSSetShader(vs_, nullptr, 0);
            g_pd3dDeviceContext->PSSetShader(spritePS_, nullptr, 0);
            g_pd3dDeviceContext->VSSetConstantBuffers(0, 1, &cb_);
            g_pd3dDeviceContext->PSSetConstantBuffers(0, 1, &cb_);
            g_pd3dDeviceContext->PSSetSamplers(0, 1, &samplerClampUV_);
            g_pd3dDeviceContext->PSSetShaderResources(0, 1, &tex);
            g_pd3dDeviceContext->RSSetState(rs_);
            g_pd3dDeviceContext->OMSetDepthStencilState(dss_, 0);
            g_pd3dDeviceContext->OMSetBlendState(screenBlend_, nullptr, 0xFFFFFFFF);
            g_pd3dDeviceContext->DrawIndexed(6, 0, 0);
        };

        // Lens Flare Elements along sun-to-center axis
        for (const auto& elem : env.flareElements) {
            if (elem.texture.empty() || elem.radius <= 0.0f) continue;
            ID3D11ShaderResourceView* tex = assets ? assets->GetOrCreateStandaloneTextureSRV(elem.texture) : nullptr;
            float rPx = static_cast<float>(vpW) * (elem.radius / 65536.0f);
            float cx = midX + dxSun * elem.position;
            float cy = midY + dySun * elem.position;
            DirectX::XMFLOAT3 c = {
                elem.color.x * env.lensFlareColor.x * lastFlareAlpha_ * distScale,
                elem.color.y * env.lensFlareColor.y * lastFlareAlpha_ * distScale,
                elem.color.z * env.lensFlareColor.z * lastFlareAlpha_ * distScale
            };
            drawScreenQuad(cx, cy, rPx, c, tex);
        }

        // Main Sun Flare
        if (!env.sunFlareTex.empty() && env.sunFlareRadius > 0.0f) {
            ID3D11ShaderResourceView* sfTex = assets ? assets->GetOrCreateStandaloneTextureSRV(env.sunFlareTex) : nullptr;
            float rPx = static_cast<float>(vpW) * (env.sunFlareRadius / 65536.0f);
            DirectX::XMFLOAT3 c = {
                env.sunFlareColor.x * lastFlareAlpha_,
                env.sunFlareColor.y * lastFlareAlpha_,
                env.sunFlareColor.z * lastFlareAlpha_
            };
            drawScreenQuad(sunScrX, sunScrY, rPx, c, sfTex);
        }

        ID3D11ShaderResourceView* nullSRV = nullptr;
        g_pd3dDeviceContext->PSSetShaderResources(0, 1, &nullSRV);
        g_pd3dDeviceContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    }

private:

    bool initialized_ = false;
    ID3D11Buffer* vb_ = nullptr;
    ID3D11Buffer* ib_ = nullptr;
    ID3D11Buffer* spriteVB_ = nullptr;
    ID3D11Buffer* spriteIB_ = nullptr;
    ID3D11Buffer* starVB_ = nullptr;
    size_t starVBCapVerts_ = 0;
    ID3D11Buffer* cb_ = nullptr;

    ID3D11VertexShader* vs_ = nullptr;
    ID3D11PixelShader* outerPS_ = nullptr;
    ID3D11PixelShader* cloudPS_ = nullptr;
    ID3D11PixelShader* baseBandPS_ = nullptr;
    ID3D11PixelShader* spritePS_ = nullptr;
    ID3D11InputLayout* layout_ = nullptr;

    ID3D11SamplerState* sampler_ = nullptr;
    ID3D11SamplerState* samplerClampV_ = nullptr;
    ID3D11SamplerState* samplerClampUV_ = nullptr;
    ID3D11RasterizerState* rs_ = nullptr;
    ID3D11DepthStencilState* dss_ = nullptr;
    ID3D11DepthStencilState* dssDepthTestOnly_ = nullptr;
    ID3D11BlendState* alphaBlend_ = nullptr;
    ID3D11BlendState* addBlend_ = nullptr;
    ID3D11BlendState* premulBlend_ = nullptr;
    ID3D11BlendState* screenBlend_ = nullptr;
    ID3D11BlendState* noColorBlend_ = nullptr;

    bool starsLoaded_ = false;
    std::vector<StarData> stars_;
    ID3D11Query* occlusionQuery_[2] = { nullptr, nullptr };
    bool occQueryInFlight_[2] = { false, false };
    int occFrameIdx_ = 0;
    float lastFlareAlpha_ = 0.0f;

    UINT outerSkyIndexOffset_ = 0;
    UINT outerSkyIndexCount_ = 0;
    UINT cloudIndexOffset_ = 0;
    UINT cloudIndexCount_ = 0;
    UINT baseBandIndexOffset_ = 0;
    UINT baseBandIndexCount_ = 0;
};

} // namespace WorldEditor
