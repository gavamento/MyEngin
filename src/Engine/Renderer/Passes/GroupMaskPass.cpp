//====================================================================================
//                          GroupMaskPass.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ポストの物単位 (描画グループ) のマスクを作るパスの実装
//====================================================================================
#include "Engine/Renderer/Passes/GroupMaskPass.h"

#include <cstring>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Renderer/Device/GpuBufferUtil.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Pipeline/RenderTypes.h"
#include "Engine/Renderer/Shader/ShaderManager.h"

using namespace DirectX;

namespace mye {
namespace {

// group_mask_common.hlsli の GroupMaskObject (b0) と一致させる
struct GroupMaskObjectCB {
    XMFLOAT4X4 mvp; // transpose(world * viewProj)
    uint32_t mask;
    uint32_t pad[3];
};
static_assert(sizeof(GroupMaskObjectCB) == 80, "GroupMaskObject (HLSL) と一致させること");

// group_mask_resolve.hlsl の GroupMaskResolveCB (b0) と一致させる
struct GroupMaskResolveCB {
    float proj33;
    float proj43;
    float ortho;
    float hasSceneDepth;
    float tolRel;
    float tolAbs;
    float jitter; // 1 = シーン深度がジッタ付き (TAA)
    float pad;
};
static_assert(sizeof(GroupMaskResolveCB) == 32, "GroupMaskResolveCB (HLSL) と一致させること");

constexpr DXGI_FORMAT kMaskFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr DXGI_FORMAT kZLimitFormat = DXGI_FORMAT_R32G32_FLOAT;

} // namespace

bool GroupMaskPass::EnsureReady(GraphicsDevice& device, ShaderManager& shaders)
{
    if (ready_) {
        return true;
    }
    if (initTried_) {
        return false; // 失敗は毎フレーム作り直さない (デバイス復旧は RenderSystem::ReleaseGpu が実体ごと作り直す)
    }
    initTried_ = true;
    ID3D11Device* dev = device.Device();

    shaderStatic_ = shaders.Load("group_mask");
    shaderSkinned_ = shaders.Load("group_mask_skinned");
    shaderResolve_ = shaders.Load("group_mask_resolve");

    if (!gpubuf::CreateConstant(dev, sizeof(GroupMaskObjectCB), objectCB_)
        || !gpubuf::CreateConstant(dev, sizeof(XMFLOAT4X4) * kMaxBones, boneCB_)
        || !gpubuf::CreateConstant(dev, sizeof(GroupMaskResolveCB), resolveCB_)) {
        MYE_LOG_ERROR("GroupMaskPass: CB creation failed");
        return false;
    }

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_BACK;
    rd.FrontCounterClockwise = FALSE;
    rd.DepthClipEnable = TRUE;
    if (FAILED(dev->CreateRasterizerState(&rd, rasterCullBack_.GetAddressOf()))) {
        return false;
    }
    rd.CullMode = D3D11_CULL_NONE;
    if (FAILED(dev->CreateRasterizerState(&rd, rasterCullNone_.GetAddressOf()))) {
        return false;
    }

    D3D11_DEPTH_STENCIL_DESC dd = {};
    dd.DepthEnable = TRUE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL; // 同じ深度は MAX ブレンドで合流する
    if (FAILED(dev->CreateDepthStencilState(&dd, depthOn_.GetAddressOf()))) {
        return false;
    }
    dd.DepthEnable = FALSE;
    if (FAILED(dev->CreateDepthStencilState(&dd, depthOff_.GetAddressOf()))) {
        return false;
    }

    // IndependentBlendEnable = FALSE なので RenderTarget[0] の設定が全 RT に効く
    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_MAX;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_MAX;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(dev->CreateBlendState(&bd, blendMax_.GetAddressOf()))) {
        return false;
    }
    bd.RenderTarget[0].BlendEnable = FALSE;
    if (FAILED(dev->CreateBlendState(&bd, blendOff_.GetAddressOf()))) {
        return false;
    }

    ready_ = true;
    return true;
}

bool GroupMaskPass::Render(GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources,
                           const RenderView& view, ID3D11ShaderResourceView* sceneDepthSRV,
                           const std::vector<GroupMaskItem>& items)
{
    lastDrawCount_ = 0;
    lastSkinnedDrawCount_ = 0;
    const int width = view.width;
    const int height = view.height;
    if (width <= 0 || height <= 0 || !EnsureReady(device, shaders)) {
        return false;
    }
    ShaderProgram* staticProg = shaders.Get(shaderStatic_);
    ShaderProgram* resolveProg = shaders.Get(shaderResolve_);
    if (!staticProg || !staticProg->valid || !resolveProg || !resolveProg->valid) {
        return false; // シェーダのコンパイル失敗 (ログは ShaderManager が出した)。マスクなし = 効果は出ない
    }
    ShaderProgram* skinnedProg = shaders.Get(shaderSkinned_); // 無効でもスキン以外は描ける

    maskLow_.Resize(device, width, height, kMaskFormat, true);
    maskHigh_.Resize(device, width, height, kMaskFormat, false);
    visibleLow_.Resize(device, width, height, kMaskFormat, false);
    visibleHigh_.Resize(device, width, height, kMaskFormat, false);
    zLimit_.Resize(device, width, height, kZLimitFormat, false);
    if (!maskLow_.IsValid() || !maskHigh_.IsValid() || !visibleLow_.IsValid() || !visibleHigh_.IsValid()
        || !zLimit_.IsValid()) {
        return false;
    }

    ID3D11DeviceContext* dc = device.Context();
    ++runCount_;

    // ---- マスクの描画 ----
    ID3D11RenderTargetView* maskRtvs[2] = { maskLow_.RTV(), maskHigh_.RTV() };
    dc->OMSetRenderTargets(2, maskRtvs, maskLow_.DSV());
    D3D11_VIEWPORT vp = {};
    vp.Width = static_cast<float>(width);
    vp.Height = static_cast<float>(height);
    vp.MaxDepth = 1.0f;
    dc->RSSetViewports(1, &vp);
    const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    dc->ClearRenderTargetView(maskRtvs[0], clear);
    dc->ClearRenderTargetView(maskRtvs[1], clear);
    dc->ClearDepthStencilView(maskLow_.DSV(), D3D11_CLEAR_DEPTH, 1.0f, 0);
    dc->OMSetDepthStencilState(depthOn_.Get(), 0);
    dc->OMSetBlendState(blendMax_.Get(), nullptr, 0xFFFFFFFFu);
    dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const XMMATRIX viewProj = XMLoadFloat4x4(&view.view) * XMLoadFloat4x4(&view.projNoJitter);
    ID3D11Buffer* objectCB = objectCB_.Get();
    dc->VSSetConstantBuffers(0, 1, &objectCB);
    dc->PSSetConstantBuffers(0, 1, &objectCB);
    ID3D11Buffer* boneCB = boneCB_.Get();
    dc->VSSetConstantBuffers(3, 1, &boneCB);

    ShaderProgram* boundProg = nullptr;
    ID3D11RasterizerState* boundRaster = nullptr;
    for (const GroupMaskItem& item : items) {
        Mesh* mesh = resources.meshes.GetDrawable(item.mesh);
        if (!mesh || item.groupMask == 0) {
            continue;
        }
        const bool skinned = item.bones != nullptr && item.boneCount > 0;
        ShaderProgram* prog = skinned ? skinnedProg : staticProg;
        if (!prog || !prog->valid) {
            continue; // スキンのシェーダが無効なら、その物だけマスクに入らない (静的な物は影響を受けない)
        }
        if (prog != boundProg) {
            dc->IASetInputLayout(prog->inputLayout.Get());
            dc->VSSetShader(prog->vs.Get(), nullptr, 0);
            dc->PSSetShader(prog->ps.Get(), nullptr, 0);
            boundProg = prog;
        }
        ID3D11RasterizerState* raster = item.doubleSided ? rasterCullNone_.Get() : rasterCullBack_.Get();
        if (raster != boundRaster) {
            dc->RSSetState(raster);
            boundRaster = raster;
        }

        GroupMaskObjectCB ocb = {};
        XMStoreFloat4x4(&ocb.mvp, XMMatrixTranspose(XMLoadFloat4x4(&item.world) * viewProj));
        ocb.mask = item.groupMask;
        gpubuf::UploadCB(dc, objectCB_.Get(), ocb);
        if (skinned) {
            // パレットは RenderSystem が kMaxBones へ切り詰め済み (ShadowPass と同じ前提)
            D3D11_MAPPED_SUBRESOURCE bm = {};
            if (SUCCEEDED(dc->Map(boneCB_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &bm))) {
                memcpy(bm.pData, item.bones, sizeof(XMFLOAT4X4) * static_cast<size_t>(item.boneCount));
                dc->Unmap(boneCB_.Get(), 0);
            }
            ++lastSkinnedDrawCount_;
        }
        const UINT stride = sizeof(MeshVertex);
        const UINT offset = 0;
        ID3D11Buffer* vb = mesh->vb.Get();
        dc->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        dc->IASetIndexBuffer(mesh->ib.Get(), DXGI_FORMAT_R32_UINT, 0);
        const MeshLodLevel lodRange = mesh->LodRange(item.lod);
        dc->DrawIndexed(lodRange.indexCount, lodRange.indexStart, 0);
        ++lastDrawCount_;
    }

    // ---- 可視判定 (専用深度とシーン深度の比較) ----
    // 専用深度を SRV にするので、先に DSV のバインドを外す (同一リソースの DSV と SRV の同時バインドは不可)
    ID3D11RenderTargetView* visibleRtvs[3] = { visibleLow_.RTV(), visibleHigh_.RTV(), zLimit_.RTV() };
    dc->OMSetRenderTargets(3, visibleRtvs, nullptr);
    dc->OMSetDepthStencilState(depthOff_.Get(), 0);
    dc->OMSetBlendState(blendOff_.Get(), nullptr, 0xFFFFFFFFu);
    dc->RSSetState(rasterCullNone_.Get());

    GroupMaskResolveCB rcb = {};
    rcb.proj33 = view.projNoJitter._33;
    rcb.proj43 = view.projNoJitter._43;
    rcb.ortho = (view.projNoJitter._44 != 0.0f) ? 1.0f : 0.0f; // 透視は _44 == 0
    rcb.hasSceneDepth = (sceneDepthSRV != nullptr) ? 1.0f : 0.0f;
    rcb.tolRel = kDepthToleranceRel;
    rcb.tolAbs = kDepthToleranceAbs;
    // ジッタが載っているのは TAA のビューだけ (RenderTypes.h)。Forward などジッタ無しは同じ画素の深度と比べる
    rcb.jitter = (view.taaEnabled != 0 && (view.jitterPixels[0] != 0.0f || view.jitterPixels[1] != 0.0f)) ? 1.0f : 0.0f;
    gpubuf::UploadCB(dc, resolveCB_.Get(), rcb);
    ID3D11Buffer* resolveCB = resolveCB_.Get();
    dc->VSSetConstantBuffers(0, 1, &resolveCB); // 前のドローの VS 定数と混ざらないよう明示する
    dc->PSSetConstantBuffers(0, 1, &resolveCB);
    ID3D11ShaderResourceView* srvs[4] = { maskLow_.SRV(), maskHigh_.SRV(), maskLow_.DepthSRV(), sceneDepthSRV };
    dc->PSSetShaderResources(0, 4, srvs);
    dc->IASetInputLayout(nullptr);
    dc->VSSetShader(resolveProg->vs.Get(), nullptr, 0);
    dc->PSSetShader(resolveProg->ps.Get(), nullptr, 0);
    dc->Draw(3, 0);

    // 後始末: マスクと深度は次のフレームで再び RT / DSV になるので SRV を外す
    ID3D11ShaderResourceView* nullSrv[4] = {};
    dc->PSSetShaderResources(0, 4, nullSrv);
    dc->OMSetRenderTargets(0, nullptr, nullptr);
    ID3D11Buffer* nullCb = nullptr;
    dc->VSSetConstantBuffers(3, 1, &nullCb);
    dc->OMSetDepthStencilState(nullptr, 0);
    dc->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
    return true;
}

} // namespace mye
