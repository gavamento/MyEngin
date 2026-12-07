#include "Engine/Renderer/Device/RenderTexture.h"

#include <cstdio>
#include <cstring>

#include "Engine/Renderer/Device/GpuMemoryTracker.h"

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"

namespace mye {

bool RenderTexture::Create(GraphicsDevice& device, int width, int height, DXGI_FORMAT format,
                           bool withDepth, bool withUav)
{
    if (width <= 0 || height <= 0) {
        return false;
    }
    Release();

    ID3D11Device* dev = device.Device();

    D3D11_TEXTURE2D_DESC cd = {};
    cd.Width = static_cast<UINT>(width);
    cd.Height = static_cast<UINT>(height);
    cd.MipLevels = 1;
    cd.ArraySize = 1;
    cd.Format = format;
    cd.SampleDesc = { 1, 0 };
    cd.Usage = D3D11_USAGE_DEFAULT;
    cd.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (withUav) {
        cd.BindFlags |= D3D11_BIND_UNORDERED_ACCESS; // M46a
    }
    if (FAILED(dev->CreateTexture2D(&cd, nullptr, color_.GetAddressOf()))
        || FAILED(dev->CreateRenderTargetView(color_.Get(), nullptr, rtv_.GetAddressOf()))
        || FAILED(dev->CreateShaderResourceView(color_.Get(), nullptr, srv_.GetAddressOf()))) {
        MYE_LOG_ERROR("RenderTexture: color creation failed (%dx%d)", width, height);
        Release();
        return false;
    }

    if (withUav) {
        // M46a: typed UAV (フォーマットはカラーと同一)。CS から RWTexture2D として書く
        D3D11_UNORDERED_ACCESS_VIEW_DESC ud = {};
        ud.Format = format;
        ud.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
        if (FAILED(dev->CreateUnorderedAccessView(color_.Get(), &ud, uav_.GetAddressOf()))) {
            MYE_LOG_ERROR("RenderTexture: UAV creation failed (format %d は typed UAV 非対応か)",
                          static_cast<int>(format));
            Release();
            return false;
        }
    }

    if (withDepth) {
        // M42a: TYPELESS 化して DSV (D24S8) と SRV (R24X8) を同一テクスチャから作る。
        // 深度のビット素性は従来の D24S8 のまま (ShadowPass.cpp の R32_TYPELESS と同型パターン)
        D3D11_TEXTURE2D_DESC dd = cd;
        dd.Format = DXGI_FORMAT_R24G8_TYPELESS;
        dd.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;

        D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
        dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT; // TYPELESS なので明示必須
        dsvDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;

        // read-only DSV: 深度テストは効くが書込み不可 -> 深度 SRV との同時バインドが合法
        D3D11_DEPTH_STENCIL_VIEW_DESC roDesc = dsvDesc;
        roDesc.Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL;

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
        srvDesc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS; // .r = 深度 [0,1]
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;

        if (FAILED(dev->CreateTexture2D(&dd, nullptr, depth_.GetAddressOf()))
            || FAILED(dev->CreateDepthStencilView(depth_.Get(), &dsvDesc, dsv_.GetAddressOf()))
            || FAILED(dev->CreateDepthStencilView(depth_.Get(), &roDesc,
                                                  dsvReadOnly_.GetAddressOf()))
            || FAILED(dev->CreateShaderResourceView(depth_.Get(), &srvDesc,
                                                    depthSrv_.GetAddressOf()))) {
            MYE_LOG_ERROR("RenderTexture: depth creation failed (%dx%d)", width, height);
            Release();
            return false;
        }
    }

    char trackedName[gpumem::kNameLength];
    std::snprintf(trackedName, sizeof(trackedName), "render target %dx%d", width, height);
    gpumem::TrackTexture2D(color_.Get(), gpumem::Kind::RenderTarget, trackedName);
    if (withDepth) {
        std::snprintf(trackedName, sizeof(trackedName), "depth %dx%d", width, height);
        gpumem::TrackTexture2D(depth_.Get(), gpumem::Kind::RenderTarget, trackedName);
    }

    width_ = width;
    height_ = height;
    format_ = format;
    withDepth_ = withDepth;
    withUav_ = withUav;
    return true;
}

void RenderTexture::Resize(GraphicsDevice& device, int width, int height, DXGI_FORMAT format,
                           bool withDepth, bool withUav)
{
    if (width == width_ && height == height_ && format == format_ && withDepth == withDepth_
        && withUav == withUav_) {
        return;
    }
    Create(device, width, height, format, withDepth, withUav);
}

bool RenderTexture::ReadbackRgba8(GraphicsDevice& device, std::vector<uint8_t>& out) const
{
    if (color_ == nullptr || format_ != DXGI_FORMAT_R8G8B8A8_UNORM) {
        return false;
    }
    D3D11_TEXTURE2D_DESC desc = {};
    color_->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.MiscFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device.Device()->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) {
        return false;
    }
    ID3D11DeviceContext* context = device.Context();
    context->CopyResource(staging.Get(), color_.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return false;
    }
    const size_t rowBytes = static_cast<size_t>(width_) * 4;
    out.assign(rowBytes * static_cast<size_t>(height_), 0);
    for (int y = 0; y < height_; ++y) {
        std::memcpy(out.data() + static_cast<size_t>(y) * rowBytes,
                    static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch, rowBytes);
    }
    context->Unmap(staging.Get(), 0);
    return true;
}

void RenderTexture::Release()
{
    uav_.Reset(); // M46a
    depthSrv_.Reset();
    srv_.Reset();
    dsvReadOnly_.Reset();
    dsv_.Reset();
    rtv_.Reset();
    depth_.Reset();
    color_.Reset();
    width_ = 0;
    height_ = 0;
    format_ = DXGI_FORMAT_R8G8B8A8_UNORM;
    withDepth_ = true;
    withUav_ = false; // M46a
}

} // namespace mye
