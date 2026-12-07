//====================================================================================
//                          GroupMaskComposite.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          グループ付きポストの合成 (マスクの膨張と lerp) の実装
//====================================================================================
#include "Engine/Renderer/PostFx/GroupMaskComposite.h"

#include <algorithm>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Renderer/Device/GpuBufferUtil.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Shader/ShaderManager.h"

namespace mye {
namespace {

// group_mask_dilate.hlsl の GroupMaskDilateCB (b0) と一致させる
struct GroupMaskDilateCB {
    int32_t axis[2];
    int32_t size[2];
    int32_t radius;
    int32_t channel;
    int32_t final; // 0 = 横 (マスク + 深度を運ぶ)、1 = 縦 (深度判定して出力)
    int32_t pad;
};
static_assert(sizeof(GroupMaskDilateCB) == 32, "GroupMaskDilateCB (HLSL) と一致させること");

// group_mask_composite.hlsl の GroupMaskCompositeCB (b0) と一致させる
struct GroupMaskCompositeCB {
    int32_t channel;
    int32_t pad[3];
};
static_assert(sizeof(GroupMaskCompositeCB) == 16, "GroupMaskCompositeCB (HLSL) と一致させること");

constexpr int kMaxDilatePx = 8; // fxstack の maskDilatePx の上限 (kFxStackMaxMaskDilate) と同じ
constexpr int kGroupCount = 8;

} // namespace

bool GroupMaskComposite::EnsureReady(GraphicsDevice& device, ShaderManager& shaders)
{
    if (ready_) {
        return true;
    }
    if (initTried_) {
        return false;
    }
    initTried_ = true;
    shaderDilate_ = shaders.Load("group_mask_dilate");
    shaderComposite_ = shaders.Load("group_mask_composite");
    if (!gpubuf::CreateConstant(device.Device(), sizeof(GroupMaskDilateCB), dilateCB_)
        || !gpubuf::CreateConstant(device.Device(), sizeof(GroupMaskCompositeCB), compositeCB_)) {
        MYE_LOG_ERROR("GroupMaskComposite: CB creation failed");
        return false;
    }
    ready_ = true;
    return true;
}

RenderTexture& GroupMaskComposite::EffectTarget(GraphicsDevice& device, int width, int height, bool hdr)
{
    RenderTexture& rt = hdr ? effectHdr_ : effectLdr_;
    rt.Resize(device, width, height, hdr ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM, false);
    return rt;
}

void GroupMaskComposite::DrawTriangle(ID3D11DeviceContext* dc, AssetID shader, ID3D11ShaderResourceView* const* srvs,
                                      int srvCount, ID3D11Buffer* cb, ID3D11RenderTargetView* rtv, int width,
                                      int height, const States& states, ShaderManager& shaders)
{
    ShaderProgram* prog = shaders.Get(shader);
    if (!prog || !prog->valid) {
        return;
    }
    // SRV と RTV が同じテクスチャにならないよう、先に RTV を外してから SRV を張る
    dc->OMSetRenderTargets(0, nullptr, nullptr);
    dc->IASetInputLayout(nullptr);
    dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    dc->OMSetDepthStencilState(states.depthDisabled, 0);
    dc->OMSetBlendState(states.blendOff, nullptr, 0xFFFFFFFFu);
    dc->RSSetState(states.rasterizer);
    D3D11_VIEWPORT vp = {};
    vp.Width = static_cast<float>(width);
    vp.Height = static_cast<float>(height);
    vp.MaxDepth = 1.0f;
    dc->RSSetViewports(1, &vp);
    dc->PSSetConstantBuffers(0, 1, &cb);
    dc->PSSetShaderResources(0, static_cast<UINT>(srvCount), srvs);
    dc->OMSetRenderTargets(1, &rtv, nullptr);
    dc->VSSetShader(prog->vs.Get(), nullptr, 0);
    dc->PSSetShader(prog->ps.Get(), nullptr, 0);
    dc->Draw(3, 0);
    ID3D11ShaderResourceView* nullSrv[3] = {};
    dc->PSSetShaderResources(0, static_cast<UINT>(srvCount), nullSrv);
    dc->OMSetRenderTargets(0, nullptr, nullptr);
}

void GroupMaskComposite::Apply(GraphicsDevice& device, ShaderManager& shaders, ID3D11ShaderResourceView* inputSRV,
                               ID3D11ShaderResourceView* effectSRV, ID3D11ShaderResourceView* const* visibleSRV,
                               int group, int dilatePx, ID3D11RenderTargetView* dstRTV, int width, int height,
                               const States& states)
{
    if (!EnsureReady(device, shaders)) {
        return;
    }
    ID3D11DeviceContext* dc = device.Context();
    ++applyCount_;

    // マスクを使えるか。使えなければ channel = -1 (合成シェーダーが入力をそのまま写す)
    const bool useMask = visibleSRV != nullptr && group >= 1 && group <= kGroupCount
        && visibleSRV[(group - 1) / 4] != nullptr && effectSRV != nullptr;
    ID3D11ShaderResourceView* maskSRV = nullptr;
    int maskChannel = -1;
    if (useMask) {
        ID3D11ShaderResourceView* visible = visibleSRV[(group - 1) / 4];
        const int channel = (group - 1) % 4;
        const int radius = std::clamp(dilatePx, 0, kMaxDilatePx);
        if (radius == 0) {
            maskSRV = visible;
            maskChannel = channel;
        } else {
            dilateH_.Resize(device, width, height, DXGI_FORMAT_R32G32_FLOAT, false);
            dilateV_.Resize(device, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, false);
            ID3D11ShaderResourceView* zLimit = visibleSRV[2];
            if (dilateH_.IsValid() && dilateV_.IsValid() && zLimit != nullptr) {
                GroupMaskDilateCB dcb = {};
                dcb.size[0] = width;
                dcb.size[1] = height;
                dcb.radius = radius;
                // 横: 可視マスクの該当チャンネルと専用深度 → dilateH_ (R = マスク、G = 近傍で一番近い専用深度)
                dcb.axis[0] = 1;
                dcb.axis[1] = 0;
                dcb.channel = channel;
                dcb.final = 0;
                gpubuf::UploadCB(dc, dilateCB_.Get(), dcb);
                ID3D11ShaderResourceView* horizontalIn[2] = { visible, zLimit };
                DrawTriangle(dc, shaderDilate_, horizontalIn, 2, dilateCB_.Get(), dilateH_.RTV(), width, height,
                             states, shaders);
                // 縦: 広げた画素の深度を自画素のシーン側の上限と比べて、手前の物の上は落とす
                dcb.axis[0] = 0;
                dcb.axis[1] = 1;
                dcb.channel = 0;
                dcb.final = 1;
                gpubuf::UploadCB(dc, dilateCB_.Get(), dcb);
                ID3D11ShaderResourceView* verticalIn[2] = { dilateH_.SRV(), zLimit };
                DrawTriangle(dc, shaderDilate_, verticalIn, 2, dilateCB_.Get(), dilateV_.RTV(), width, height,
                             states, shaders);
                maskSRV = dilateV_.SRV();
                maskChannel = 0;
            }
        }
    }

    GroupMaskCompositeCB ccb = {};
    ccb.channel = (maskSRV != nullptr) ? maskChannel : -1;
    gpubuf::UploadCB(dc, compositeCB_.Get(), ccb);
    ID3D11ShaderResourceView* srvs[3] = { inputSRV, effectSRV, maskSRV };
    DrawTriangle(dc, shaderComposite_, srvs, 3, compositeCB_.Get(), dstRTV, width, height, states, shaders);
}

} // namespace mye
