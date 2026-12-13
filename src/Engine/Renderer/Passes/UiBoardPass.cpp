//====================================================================================
//                          UiBoardPass.cpp
//  MyEngin/ 秋田蓮音                                                       12/13/2026
//                                          シーンビューの UI 板の合成パスの実装
//====================================================================================
#include "Engine/Renderer/Passes/UiBoardPass.h"

#include <cstdio>
#include <cstring>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Renderer/Device/GpuMemoryTracker.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Shader/ShaderManager.h"

using namespace DirectX;
using Microsoft::WRL::ComPtr;

namespace mye {

namespace {

// ui_board.hlsl の cbuffer と同じ並び
struct BoardConstants {
    XMFLOAT4X4 viewProj; // 転置済み
    XMFLOAT2 boardSize;
    XMFLOAT2 pad;
};

} // namespace

bool UiBoardPass::Init(GraphicsDevice& device, ShaderManager& shaders)
{
    ID3D11Device* dev = device.Device();
    shader_ = shaders.Load("ui_board");

    D3D11_BUFFER_DESC cbd = {};
    cbd.ByteWidth = sizeof(BoardConstants);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(dev->CreateBuffer(&cbd, nullptr, cb_.GetAddressOf()))) {
        return false;
    }

    D3D11_SAMPLER_DESC smp = {};
    smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; // 三線形 (縮小時はミップを引く)
    smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    smp.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(dev->CreateSamplerState(&smp, sampler_.GetAddressOf()))) {
        return false;
    }

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE; // 裏からも見える (板は 3D 空間に置く)
    rd.DepthClipEnable = TRUE;
    if (FAILED(dev->CreateRasterizerState(&rd, raster_.GetAddressOf()))) {
        return false;
    }

    // シーン深度と比べるだけ。書くと板の奥にギズモ線などが入らなくなる
    D3D11_DEPTH_STENCIL_DESC dd = {};
    dd.DepthEnable = TRUE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (FAILED(dev->CreateDepthStencilState(&dd, depthTest_.GetAddressOf()))) {
        return false;
    }

    // 事前乗算の over。UIRenderer の RGB は SrcAlpha で掛け済み、α は被覆率
    D3D11_BLEND_DESC bld = {};
    bld.RenderTarget[0].BlendEnable = TRUE;
    bld.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bld.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bld.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bld.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bld.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bld.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bld.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(dev->CreateBlendState(&bld, blend_.GetAddressOf()))) {
        return false;
    }

    ready_ = true;
    return true;
}

void UiBoardPass::ReleaseBoard()
{
    boardRtv_.Reset();
    boardSrv_.Reset();
    board_.Reset();
    boardW_ = 0;
    boardH_ = 0;
}

void UiBoardPass::Shutdown()
{
    ReleaseBoard();
    cb_.Reset();
    sampler_.Reset();
    raster_.Reset();
    depthTest_.Reset();
    blend_.Reset();
    shader_ = {};
    ready_ = false;
}

ID3D11RenderTargetView* UiBoardPass::BeginBoard(GraphicsDevice& device, int width, int height)
{
    if (!ready_ || width <= 0 || height <= 0) {
        return nullptr;
    }
    if (board_ == nullptr || width != boardW_ || height != boardH_) {
        ReleaseBoard();
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = static_cast<UINT>(width);
        td.Height = static_cast<UINT>(height);
        td.MipLevels = 0; // 全段のミップチェーン
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; // GameView の RT と同じ形式 (色を一致させる)
        td.SampleDesc = { 1, 0 };
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        ID3D11Device* dev = device.Device();
        if (FAILED(dev->CreateTexture2D(&td, nullptr, board_.GetAddressOf()))
            || FAILED(dev->CreateRenderTargetView(board_.Get(), nullptr, boardRtv_.GetAddressOf()))
            || FAILED(dev->CreateShaderResourceView(board_.Get(), nullptr, boardSrv_.GetAddressOf()))) {
            MYE_LOG_ERROR("UiBoardPass: board creation failed (%dx%d)", width, height);
            ReleaseBoard();
            return nullptr;
        }
        char trackedName[gpumem::kNameLength];
        std::snprintf(trackedName, sizeof(trackedName), "ui board %dx%d", width, height);
        gpumem::TrackTexture2D(board_.Get(), gpumem::Kind::RenderTarget, trackedName);
        boardW_ = width;
        boardH_ = height;
    }
    const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    device.Context()->ClearRenderTargetView(boardRtv_.Get(), clear);
    return boardRtv_.Get();
}

void UiBoardPass::EndBoard(GraphicsDevice& device)
{
    if (boardSrv_ != nullptr) {
        // UIRenderer が RTV を握ったままなので外してから (RTV と SRV の同時バインドを避ける)
        device.Context()->OMSetRenderTargets(0, nullptr, nullptr);
        device.Context()->GenerateMips(boardSrv_.Get());
    }
}

void UiBoardPass::Composite(GraphicsDevice& device, ShaderManager& shaders, ID3D11RenderTargetView* rtv,
                            ID3D11DepthStencilView* dsv, int width, int height, const XMFLOAT4X4& view,
                            const XMFLOAT4X4& proj, int canvasW, int canvasH)
{
    if (!ready_ || boardSrv_ == nullptr || rtv == nullptr || canvasW <= 0 || canvasH <= 0) {
        return;
    }
    ShaderProgram* prog = shaders.Get(shader_);
    if (prog == nullptr || !prog->valid) {
        return;
    }
    ID3D11DeviceContext* dc = device.Context();

    BoardConstants constants = {};
    XMStoreFloat4x4(&constants.viewProj,
                    XMMatrixTranspose(XMLoadFloat4x4(&view) * XMLoadFloat4x4(&proj)));
    constants.boardSize = { static_cast<float>(canvasW), static_cast<float>(canvasH) };
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(dc->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return;
    }
    memcpy(mapped.pData, &constants, sizeof(constants));
    dc->Unmap(cb_.Get(), 0);

    dc->OMSetRenderTargets(1, &rtv, dsv);
    D3D11_VIEWPORT vp = {};
    vp.Width = static_cast<float>(width);
    vp.Height = static_cast<float>(height);
    vp.MaxDepth = 1.0f;
    dc->RSSetViewports(1, &vp);
    dc->RSSetState(raster_.Get());
    dc->OMSetDepthStencilState(depthTest_.Get(), 0);
    dc->OMSetBlendState(blend_.Get(), nullptr, 0xFFFFFFFFu);
    dc->IASetInputLayout(nullptr);
    dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11Buffer* cbs[1] = { cb_.Get() };
    dc->VSSetConstantBuffers(0, 1, cbs);
    dc->VSSetShader(prog->vs.Get(), nullptr, 0);
    dc->PSSetShader(prog->ps.Get(), nullptr, 0);
    ID3D11ShaderResourceView* srv = boardSrv_.Get();
    dc->PSSetShaderResources(0, 1, &srv);
    ID3D11SamplerState* samp = sampler_.Get();
    dc->PSSetSamplers(0, 1, &samp);
    dc->Draw(6, 0);

    ID3D11ShaderResourceView* nullSrv[1] = { nullptr };
    dc->PSSetShaderResources(0, 1, nullSrv);
}

} // namespace mye
