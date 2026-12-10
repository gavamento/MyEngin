#include "Engine/Renderer/Pipeline/ForwardPath.h"

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Diagnostics/Profiler.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Mesh/MeshBind.h"
#include "Engine/Renderer/Shader/ShaderManager.h"
#include "Engine/Renderer/Shader/SurfaceDrawBind.h" // M79 sub-02
#include "Engine/Renderer/Shader/SurfaceProgram.h"
#include "Engine/Renderer/Shader/SurfaceShaderTypes.h"

using namespace DirectX;

namespace mye {
namespace {

// HLSL 側は既定の column_major packing のため、書き込み前に転置する。
// forward_lit.hlsl / deferred_gbuffer.hlsl の PerFrame と同一レイアウト。
struct PerFrameCB {
    XMFLOAT4X4 viewProj;
    XMFLOAT3 cameraPos;
    int32_t lightCount;
    XMFLOAT3 ambient;
    float pad0;
    GpuLight lights[kMaxLights];
    XMFLOAT4X4 shadowVP; // transpose(lightView*lightProj)
    float shadowTexel;
    int32_t shadowEnabled;
    float pad1[2];
    // ---- フォグ (M29d、末尾 append = 既存レイアウト不変) ----
    XMFLOAT3 fogColor;
    int32_t fogMode; // -1=無効
    float fogDensity;
    float fogStart;
    float fogEnd;
    float fogPad;
    // ---- IBL (M38c、末尾 append) ----
    int32_t iblEnabled;
    float iblSpecMips;
    float iblPad[2];
    // ---- CSM (M38d、末尾 append)。shadowVP はカスケード 0 として温存 ----
    XMFLOAT4X4 shadowVP12[2];  // カスケード 1,2
    float cascadeInfo[4];      // xyz = split far 境界 (デバッグ用) / w = カスケード数
    // ---- M43a: ハイトフォグ + 太陽インスキャッタ (末尾 append。既定 = 恒等) ----
    float fogHeightFalloff;
    float fogBaseHeight;
    float fogInscatterIntensity;
    float fogInscatterPower;
    XMFLOAT3 sunDirection;
    float fogPad2;
    XMFLOAT3 sunColor;
    float fogPad3;
    // ---- M54e: 局所ライトのシャドウアトラス (末尾 append。0 = 従来と完全に同一の式) ----
    // ★DeferredPath.cpp の PerFrameCB と**必ず同じ末尾**を持たせること — Deferred の
    //   透明後段は forward_lit.hlsl をそのまま使うので、片方だけ足すと透明メッシュだけが
    //   ゴミ (アトラス以外の CB 内容) をタイル行列として読む
    int32_t shadowAtlasEnabled;
    float shadowAtlasTexel;
    float atlasPad[2];
    ShadowTileCB shadowTiles[kMaxShadowTiles];
    // ---- M57e: フロクセル (末尾 append)。0 = 従来と完全に同一の式。
    //      形は RenderTypes.h の FroxelForwardCB 1 本きりで DeferredPath.cpp と共有する
    //      (型が 1 本なので「片方だけ足す」が起きない) ----
    FroxelForwardCB froxel;
    // ---- M65e: 音響の残光 (末尾 append)。同上 — 形は RenderTypes.h の AcousticCB
    //      1 本きりで DeferredPath.cpp と共有する ----
    AcousticCB acoustic;
};

// PerObjectCB / MaterialCB は MeshBind.h (DeferredPath と共有する 1 本)

bool CreateConstantBuffer(ID3D11Device* dev, UINT size, Microsoft::WRL::ComPtr<ID3D11Buffer>& out)
{
    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = size;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(dev->CreateBuffer(&bd, nullptr, out.GetAddressOf()));
}

template <typename T>
void UploadCB(ID3D11DeviceContext* dc, ID3D11Buffer* cb, const T& data)
{
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(dc->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        memcpy(mapped.pData, &data, sizeof(T));
        dc->Unmap(cb, 0);
    }
}

} // namespace

bool ForwardPath::Init(GraphicsDevice& device, ShaderManager& shaders)
{
    ID3D11Device* dev = device.Device();

    if (!CreateConstantBuffer(dev, sizeof(PerFrameCB), perFrameCB_)
        || !CreateConstantBuffer(dev, sizeof(PerObjectCB), perObjectCB_)
        || !CreateConstantBuffer(dev, sizeof(MaterialCB), materialCB_)
        || !CreateConstantBuffer(dev, sizeof(XMFLOAT4X4) * kMaxBones, boneCB_)
        // M79 sub-02: サーフェスシェーダーの予約 CB (forward_lit の b0-b2 とは別バッファ)
        || !CreateConstantBuffer(dev, sizeof(MyEnginePerFrameCB), surfacePerFrameCB_)
        || !CreateConstantBuffer(dev, sizeof(MyEngineSurfaceFrameCB), surfaceFrameCB_)
        || !CreateConstantBuffer(dev, sizeof(MyEnginePerObjectCB), surfacePerObjectCB_)
        || !CreateConstantBuffer(dev, sizeof(MyEngineWaterCB), surfaceWaterCB_)) {
        MYE_LOG_ERROR("ForwardPath: constant buffer creation failed");
        return false;
    }

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_ANISOTROPIC;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.MaxAnisotropy = 4;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(dev->CreateSamplerState(&sd, sampler_.GetAddressOf()))) {
        return false;
    }

    // シャドウ PCF 用の比較サンプラ (M17)
    D3D11_SAMPLER_DESC cs = {};
    cs.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    cs.AddressU = cs.AddressV = cs.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    cs.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    cs.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(dev->CreateSamplerState(&cs, shadowSampler_.GetAddressOf()))) {
        return false;
    }

    // IBL 用の LINEAR/CLAMP サンプラ (s2、M38c — LUT の端で wrap しないこと)
    D3D11_SAMPLER_DESC is = {};
    is.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    is.AddressU = is.AddressV = is.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    is.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(dev->CreateSamplerState(&is, iblSampler_.GetAddressOf()))) {
        return false;
    }

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_BACK;
    rd.FrontCounterClockwise = FALSE;
    rd.DepthClipEnable = TRUE;
    if (FAILED(dev->CreateRasterizerState(&rd, rasterizer_.GetAddressOf()))) {
        return false;
    }
    // M79 sub-06: doubleSided なサーフェス用 (Solid のまま Cull だけ外す)
    rd.CullMode = D3D11_CULL_NONE;
    if (FAILED(dev->CreateRasterizerState(&rd, rasterizerCullNone_.GetAddressOf()))) {
        return false;
    }
    // SceneView Wireframe (M40b)。CULL_NONE = 裏面の線も見せる
    rd.FillMode = D3D11_FILL_WIREFRAME;
    rd.CullMode = D3D11_CULL_NONE;
    if (FAILED(dev->CreateRasterizerState(&rd, rasterizerWire_.GetAddressOf()))) {
        return false;
    }

    D3D11_DEPTH_STENCIL_DESC dd = {};
    dd.DepthEnable = TRUE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (FAILED(dev->CreateDepthStencilState(&dd, depthOpaque_.GetAddressOf()))) {
        return false;
    }
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if (FAILED(dev->CreateDepthStencilState(&dd, depthTransparent_.GetAddressOf()))) {
        return false;
    }

    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].BlendEnable = FALSE;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(dev->CreateBlendState(&bd, blendOpaque_.GetAddressOf()))) {
        return false;
    }
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    if (FAILED(dev->CreateBlendState(&bd, blendAlpha_.GetAddressOf()))) {
        return false;
    }

    // M79 sub-02: サーフェス失敗時のマゼンタ代替。他の *.surface.hlsl と同じ LoadSurface 経路
    surfaceErrorId_ = shaders.LoadSurface("surface_error");
    // スキンメッシュ用のシェーダをプリロード (BLENDINDICES 入力レイアウトもここで構築される)
    skinnedShader_ = shaders.Load("forward_skinned");
    // インスタンシング (M38f)。litShader_ は run 判定用 (これ以外のシェーダは差し替え不可)
    litShader_ = shaders.Load("forward_lit");
    litInstancedShader_ = shaders.Load("forward_lit_instanced");
    // スカイボックス (M29d)。失敗しても続行 (空が clearColor になるだけ)
    skybox_.Init(device, shaders);
    // 地形 (M58c)。失敗しても続行 (地形が描かれないだけ = 従来の絵)
    terrain_.Init(device, shaders);
    opaqueTimer_.Init(device); // M90a: 失敗しても計測が 0 になるだけ
    // GPU オクルージョンと max-Z 表示。失敗しても続行する (従来の描画に落ちるだけ)
    if (!occlusion_.Init(device, shaders)) {
        MYE_LOG_WARN("[occlusion] init failed - GPU occlusion culling is off (Forward)");
    }
    hzbDebug_.Init(device, shaders);
    // 水面。失敗しても続行 (水面が描かれないだけ = 従来の絵)
    water_.Init(device, shaders);
    return true;
}

void ForwardPath::Shutdown()
{
    perFrameCB_.Reset();
    perObjectCB_.Reset();
    materialCB_.Reset();
    boneCB_.Reset();
    sampler_.Reset();
    shadowSampler_.Reset();
    iblSampler_.Reset();
    rasterizer_.Reset();
    rasterizerWire_.Reset();
    rasterizerCullNone_.Reset();
    depthOpaque_.Reset();
    depthTransparent_.Reset();
    blendOpaque_.Reset();
    blendAlpha_.Reset();
    instanceBuf_.Reset();
    surfacePerFrameCB_.Reset();
    surfaceFrameCB_.Reset();
    surfacePerObjectCB_.Reset();
    surfaceWaterCB_.Reset();
    skybox_.Shutdown();
    terrain_.Shutdown(); // M58c
    opaqueTimer_.Release();
    occlusion_.Shutdown();
    hzbDebug_.Shutdown();
    water_.Shutdown();
}

void ForwardPath::Render(GraphicsDevice& device, const RenderView& view, const RenderQueue& queue,
                         const SceneLightData& lights, RenderResources& resources,
                         ShaderManager& shaders)
{
    ID3D11DeviceContext* dc = device.Context();

    // RT はここでバインドしたまま VFX/パーティクル後段まで引き継ぐ
    // (M42a: パーティクル直前に RenderSystem が read-only DSV へ差し替える)
    dc->OMSetRenderTargets(1, &view.rtv, view.dsv);
    D3D11_VIEWPORT vp = {};
    vp.Width = static_cast<float>(view.width);
    vp.Height = static_cast<float>(view.height);
    vp.MaxDepth = 1.0f;
    dc->RSSetViewports(1, &vp);
    dc->ClearRenderTargetView(view.rtv, view.clearColor);
    if (view.dsv) {
        dc->ClearDepthStencilView(view.dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
    }

    // SceneView 表示モード (M40b): Unlit/Wireframe はライトを白定数に差し替え、
    // 影/IBL/フォグも切る (シェーダ追加なしで albedo 素通し)
    const bool unlit = view.debugViewMode != 0;
    const bool wire = view.debugViewMode == 2;
    SceneLightData unlitLights;
    unlitLights.ambient = { 1.0f, 1.0f, 1.0f };
    unlitLights.count = 0;
    const SceneLightData& L = unlit ? unlitLights : lights;

    // フレーム共通 CB
    PerFrameCB pf = {};
    const XMMATRIX v = XMLoadFloat4x4(&view.view);
    const XMMATRIX p = XMLoadFloat4x4(&view.proj);
    XMStoreFloat4x4(&pf.viewProj, XMMatrixTranspose(XMMatrixMultiply(v, p)));
    pf.cameraPos = view.cameraPos;
    pf.lightCount = L.count;
    pf.ambient = L.ambient;
    memcpy(pf.lights, L.lights, sizeof(pf.lights));
    pf.shadowVP = view.lightViewProj[0];
    pf.shadowTexel = view.shadowTexelSize;
    pf.shadowEnabled = (!unlit && view.shadowSRV != nullptr) ? 1 : 0;
    pf.shadowVP12[0] = view.lightViewProj[1]; // M38d CSM
    pf.shadowVP12[1] = view.lightViewProj[2];
    pf.cascadeInfo[0] = view.cascadeSplits[0];
    pf.cascadeInfo[1] = view.cascadeSplits[1];
    pf.cascadeInfo[2] = view.cascadeSplits[2];
    pf.cascadeInfo[3] = static_cast<float>(view.cascadeCount);
    pf.fogColor = view.fogColor;
    pf.fogMode = unlit ? -1 : view.fogMode;
    pf.fogDensity = view.fogDensity;
    pf.fogStart = view.fogStart;
    pf.fogEnd = view.fogEnd;
    pf.fogHeightFalloff = view.fogHeightFalloff; // M43a
    pf.fogBaseHeight = view.fogBaseHeight;
    pf.fogInscatterIntensity = view.fogInscatterIntensity;
    pf.fogInscatterPower = view.fogInscatterPower;
    pf.sunDirection = view.sunDirection;
    pf.sunColor = view.sunColor;
    // IBL (M38c): SRV 3 点が揃っている時のみ有効 (無ければ従来の定数アンビエント)
    const bool ibl = !unlit && view.iblIrradiance != nullptr && view.iblPrefiltered != nullptr
        && view.iblBrdfLut != nullptr;
    pf.iblEnabled = ibl ? 1 : 0;
    pf.iblSpecMips = view.iblSpecMips;
    // M54e: 局所ライトのシャドウアトラス。SRV が null (影を投げる局所ライトが 1 本も無い
    // シーン / AssetPreviewCache の enableShadows=false / Unlit・Wireframe) なら 0 =
    // 従来と 1 ビットも変わらない経路へ落ちる。**Deferred 光パスと同じ判定式**
    pf.shadowAtlasEnabled =
        (!unlit && view.shadowAtlasSRV != nullptr && view.shadowTileCount > 0) ? 1 : 0;
    pf.shadowAtlasTexel = view.shadowAtlasTexel;
    FillShadowTilesCB(view, pf.shadowTiles);
    // M57e: フロクセル。判定は FroxelIsBound 1 本 (Deferred / スカイ / パーティクルと共有)。
    // SRV が null なら 0 = 従来の ApplyFog へ落ちる = 1 ビットも変わらない
    const bool froxelBound = FroxelIsBound(view);
    pf.froxel = MakeFroxelForwardCB(view, froxelBound);
    // M65e: 音響の残光。**SRV が null なら params が全部 0 = w も 0** で
    // シェーダは分岐に一度も入らない (= 従来の絵とビット恒等)
    const bool acousticBound = AcousticIsBound(view);
    pf.acoustic = MakeAcousticCB(view, acousticBound);
    UploadCB(dc, perFrameCB_.Get(), pf);

    // ---- M79 sub-02: サーフェスシェーダーの予約 CB (forward_lit の b0-b2 とは別バッファ)。
    //      内容は pf/view から詰め、シェーダごとの実バインドは DrawSurfaceItem が
    //      D3DReflect の名前解決で行う (register 位置は作者ソースごとに変わりうる) ----
    MyEnginePerFrameCB spf = {};
    spf.cameraPos = pf.cameraPos;
    spf.lightCount = pf.lightCount;
    spf.ambient = pf.ambient;
    memcpy(spf.lights, pf.lights, sizeof(spf.lights));
    spf.shadowVP = pf.shadowVP;
    spf.shadowTexel = pf.shadowTexel;
    spf.shadowEnabled = pf.shadowEnabled;
    spf.fogColor = pf.fogColor;
    spf.fogMode = pf.fogMode;
    spf.fogDensity = pf.fogDensity;
    spf.fogStart = pf.fogStart;
    spf.fogEnd = pf.fogEnd;
    spf.iblEnabled = pf.iblEnabled;
    spf.iblSpecMips = pf.iblSpecMips;
    spf.shadowVP12[0] = pf.shadowVP12[0];
    spf.shadowVP12[1] = pf.shadowVP12[1];
    memcpy(spf.cascadeInfo, pf.cascadeInfo, sizeof(spf.cascadeInfo));
    spf.fogHeightFalloff = pf.fogHeightFalloff;
    spf.fogBaseHeight = pf.fogBaseHeight;
    spf.fogInscatterIntensity = pf.fogInscatterIntensity;
    spf.fogInscatterPower = pf.fogInscatterPower;
    spf.sunDirection = pf.sunDirection;
    spf.sunColor = pf.sunColor;
    spf.shadowAtlasEnabled = pf.shadowAtlasEnabled;
    spf.shadowAtlasTexel = pf.shadowAtlasTexel;
    memcpy(spf.shadowTiles, pf.shadowTiles, sizeof(spf.shadowTiles));
    spf.froxel = pf.froxel;
    spf.acoustic = pf.acoustic;
    UploadCB(dc, surfacePerFrameCB_.Get(), spf);

    // MyEngineSurfaceFrame: 今/前の ViewProj・時刻。速度/影エントリは Deferred (sub-03) 専用だが、
    // 予約 CB は 1 本を全パスで共有するので Forward でも正しい値を詰めておく
    MyEngineSurfaceFrameCB sf = {};
    XMStoreFloat4x4(&sf.curViewProj, XMMatrixTranspose(XMMatrixMultiply(v, p)));
    if (view.prevViewProjValid != 0) {
        XMStoreFloat4x4(&sf.prevViewProj, XMMatrixTranspose(XMLoadFloat4x4(&view.prevViewProj)));
        sf.historyValid = 1;
    } else {
        const XMMATRIX nj = XMMatrixMultiply(v, XMLoadFloat4x4(&view.projNoJitter));
        XMStoreFloat4x4(&sf.prevViewProj, XMMatrixTranspose(nj));
        sf.historyValid = 0;
    }
    sf.shadowViewProj = view.lightViewProj[0]; // 色エントリは未使用 (影エントリは sub-03)
    sf.curTime = static_cast<float>(view.viewFrameIndex) * (1.0f / 60.0f); // spec §2: 時計
    sf.prevTime = (view.viewFrameIndex > 0)
        ? static_cast<float>(view.viewFrameIndex - 1) * (1.0f / 60.0f)
        : 0.0f;
    // M79 sub-05: 水面が有効なフレームだけ実値を渡す (無効 = 0、spec §4.1)
    const bool waterActive = view.water != nullptr && view.water->active;
    sf.curWaterTime = waterActive ? view.water->curWaterTime : 0.0f;
    sf.prevWaterTime = waterActive ? view.water->prevWaterTime : 0.0f;
    sf.jitterNdc = { view.jitterNdc[0], view.jitterNdc[1] };
    sf.screenSize = { static_cast<float>(view.width), static_cast<float>(view.height) };
    UploadCB(dc, surfaceFrameCB_.Get(), sf);

    // MyEngineWater: 水面が有効なフレームだけ波パラメータを渡す (無効 = 全 0 + enabled=0)
    const MyEngineWaterCB water = waterActive ? view.water->surfaceCb : MyEngineWaterCB{};
    UploadCB(dc, surfaceWaterCB_.Get(), water);

    ID3D11Buffer* cbs[2] = { perFrameCB_.Get(), perObjectCB_.Get() };
    dc->VSSetConstantBuffers(0, 2, cbs);
    dc->PSSetConstantBuffers(0, 2, cbs);
    ID3D11Buffer* matCbs[1] = { materialCB_.Get() };
    dc->PSSetConstantBuffers(2, 1, matCbs);
    ID3D11SamplerState* samplers[3] = { sampler_.Get(), shadowSampler_.Get(), iblSampler_.Get() };
    dc->PSSetSamplers(0, 3, samplers);
    // シャドウマップを t1 に (マテリアルの albedo は t0)、IBL を t3-5 に (M38c)、
    // 局所ライトのアトラスを t6 に (M54e)、フロクセルの積分結果を t7 に (M57e)、
    // 音響の残光を t8 に (M65e)、見通しビットの 3D テクスチャを t9 に。本数は 9
    // (DeferredPath の透明後段も同じ 9 本)。
    // アトラス用のサンプラは増やさず s1 の比較サンプラを共有する (CSM と同じ設定でよい)。
    // froxel は s2 (IBL 用 LINEAR/CLAMP) を流用する = サンプラは 1 つも増えない
    ID3D11ShaderResourceView* frameSrvs[9] = { view.shadowSRV,      nullptr,
                                               view.iblIrradiance,  view.iblPrefiltered,
                                               view.iblBrdfLut,     view.shadowAtlasSRV,
                                               froxelBound ? view.froxelSRV : nullptr,
                                               acousticBound ? view.acousticSRV : nullptr,
                                               acousticBound ? view.acousticFrontSRV : nullptr };
    static_assert(froxel::kForwardSrvSlot == 7, "froxel の Forward SRV は統合契約 予約 2 の t7");
    static_assert(acoustic::kGlowForwardSrvSlot == 8, "音響の Forward SRV は t8 (M65e で 7->8)");
    static_assert(acoustic::kFrontForwardSrvSlot == 9, "解析的な波面の Forward SRV は t9 (8->9)");
    dc->PSSetShaderResources(1, 9, frameSrvs);
    dc->RSSetState(wire ? rasterizerWire_.Get() : rasterizer_.Get());
    dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    // インスタンス run 検出 (M38f): forward_lit マテリアルの非スキン opaque 連続 run のみ。
    // シェーダ未ロード時や無効化時は runs 空 = 全て従来の per-item 描画
    runs_.clear();
    worlds_.clear();
    ShaderProgram* instProg = shaders.Get(litInstancedShader_);
    if (view.instancingEnabled != 0 && instProg && instProg->valid) {
        canInstance_.resize(queue.opaque.size());
        for (size_t i = 0; i < queue.opaque.size(); ++i) {
            const RenderItem& it = queue.opaque[i];
            bool can = (it.bones == nullptr);
            if (can) {
                Material* m = resources.materials.Get(it.material);
                can = m && m->shader.value == litShader_.value
                    && resources.meshes.GetDrawable(it.mesh) != nullptr;
            }
            canInstance_[i] = can ? 1 : 0;
        }
        BuildInstanceRuns(queue.opaque, canInstance_, runs_, worlds_);
        if (!worlds_.empty() && instanceBuf_.Upload(device, worlds_)) {
            ID3D11ShaderResourceView* isrv = instanceBuf_.SRV();
            dc->VSSetShaderResources(0, 1, &isrv);
        } else {
            runs_.clear();
        }
    }

    // 不透明
    opaqueTimer_.Begin(device);
    dc->OMSetDepthStencilState(depthOpaque_.Get(), 0);
    dc->OMSetBlendState(blendOpaque_.Get(), nullptr, 0xFFFFFFFFu);
    PlanItems(device, queue.opaque, resources, shaders, runs_.empty() ? nullptr : &runs_, opaqueUnits_);

    // ---- GPU オクルージョンの準備 (viewKey 0 = 履歴の無いビュー、ワイヤーフレーム、失敗後は従来の描画) ----
    occDebugBoxes_.clear();
    bool occlusionRan = false;
    bool occlusion = false;
    if (view.occlusionEnabled != 0 && !wire && view.depthSRV != nullptr) {
        occItems_.clear();
        occCmds_.clear();
        for (const DrawUnit& u : opaqueUnits_) {
            if (u.cmdIndex < 0) {
                continue; // サーフェスは判定対象外 (フェーズ 1 で常に描く)
            }
            OcclusionCmdIn oc;
            oc.firstItem = static_cast<uint32_t>(occItems_.size());
            oc.itemCount = u.count;
            oc.instanceBase = u.run ? u.run->base : 0u;
            oc.isInstanced = (u.run != nullptr);
            // run 内の項目は同じ段 (BuildInstanceRuns が保証)
            const MeshLodLevel lodRange = u.mesh->LodRange(queue.opaque[u.first].lod);
            oc.indexCount = lodRange.indexCount;
            oc.startIndex = lodRange.indexStart;
            occCmds_.push_back(oc);
            for (uint32_t k = 0; k < u.count; ++k) {
                const RenderItem& it = queue.opaque[u.first + k];
                OcclusionItemIn oi;
                oi.entity = it.entity;
                oi.alwaysDraw = (it.hasWorldAabb == 0);
                if (!oi.alwaysDraw) {
                    oi.bmin[0] = it.worldAabbMin.x;
                    oi.bmin[1] = it.worldAabbMin.y;
                    oi.bmin[2] = it.worldAabbMin.z;
                    oi.bmax[0] = it.worldAabbMax.x;
                    oi.bmax[1] = it.worldAabbMax.y;
                    oi.bmax[2] = it.worldAabbMax.z;
                }
                occItems_.push_back(oi);
            }
        }
        OcclusionCuller::FrameDesc od;
        od.viewKey = view.viewKey;
        od.serial = view.viewFrameIndex;
        od.width = view.width;
        od.height = view.height;
        od.viewProjT = pf.viewProj; // 転置済み (上で積んだ描画と同じ行列)
        od.worldCount = static_cast<uint32_t>(worlds_.size());
        occlusion = occlusion_.Begin(device, shaders, od, occItems_, occCmds_);
    }

    ID3D11ShaderResourceView* const instSrv = runs_.empty() ? nullptr : instanceBuf_.SRV();
    ID3D11ShaderResourceView* nullVsSrvs[2] = {};
    if (!occlusion) {
        DrawUnits(device, opaqueUnits_, queue.opaque, view, resources, shaders, -1);
        // インスタンス SRV を外す (次フレームの Map と競合させない)
        dc->VSSetShaderResources(0, 1, nullVsSrvs);
        // 地形 (M58c): 不透明メッシュの直後・スカイボックスの前。深度を書くので
        // 「地形の向こうの空が塗られない」が成立する。CB は b4 なので b0-b2 は張り替わらず、
        // 透明段の DrawUnits はシェーダを張り直すだけでよい。
        // 地形が無いフレームは TerrainPass が即 return する = 従来とビット一致
        terrain_.RenderForward(device, shaders, view, resources);
    } else {
        // ---- 2 フェーズ ----
        // 1) 前フレームに可視だった項目を描く → 2) 地形も描いてから、その深度で max-Z ピラミッドを作る →
        // 3) 全項目を判定して、フェーズ 1 で描いていない可視の項目を描く
        occlusion_.SelectPhase1(device, shaders);
        ID3D11ShaderResourceView* vsSrvs[2] = { instSrv, occlusion_.RemapSRV() };
        dc->VSSetShaderResources(0, 2, vsSrvs);
        DrawUnits(device, opaqueUnits_, queue.opaque, view, resources, shaders, 0);
        terrain_.RenderForward(device, shaders, view, resources);

        // CS が深度を SRV で読み、remap を UAV で書くので、RTV/DSV と VS の SRV を先に外す
        dc->VSSetShaderResources(0, 2, nullVsSrvs);
        dc->OMSetRenderTargets(0, nullptr, nullptr);
        occlusion_.TestPhase2(device, shaders, view.depthSRV);
        occlusionRan = true;
        if (view.hzbDebugMax != 0 || view.occlusionBoxCollect != 0) {
            occlusion_.CollectOccludedBoxes(device, occItems_, occDebugBoxes_);
        }
        // 地形が IA/VS/PS/CB を替えたので、固定バインドと不透明のステートを張り直す
        dc->OMSetRenderTargets(1, &view.rtv, view.dsv);
        BindForwardLitFixed(dc, view, instSrv, occlusion_.RemapSRV());
        dc->OMSetDepthStencilState(depthOpaque_.Get(), 0);
        dc->OMSetBlendState(blendOpaque_.Get(), nullptr, 0xFFFFFFFFu);
        DrawUnits(device, opaqueUnits_, queue.opaque, view, resources, shaders, 1);
        dc->VSSetShaderResources(0, 2, nullVsSrvs);
    }
    opaqueTimer_.End(device);
    if (view.occlusionEnabled != 0) {
        // GPU が数えた値 (2 フレーム遅れ)。統計専用で、描画の判断には使わない
        occlusion_.PollStats(device, view.viewKey, view.occlusionStatsWait != 0);
        occlusion_.PublishStats(view.viewKey);
    }

    // スカイボックス (M29d): 不透明後・透明前。深度 1.0 のピクセルだけ塗る。
    // PS の b3 のみ使うので b0-b2 / トポロジは不変 (透明段は DrawUnits がシェーダ再バインド)。
    // Wireframe (M40b) はフルスクリーン三角形が線になってしまうためスキップ
    if (!wire) {
        skybox_.Render(device, shaders, view);
        // スカイ無しの背景: 地面の霧とフロクセルを掛ける (Deferred の背景分岐と同じ。条件が欠けたら何もしない)
        skybox_.RenderBackgroundFog(device, shaders, view);
    }

    // 水面 (スカイボックス後・透明メッシュ前)
    water_.Render(device, shaders, view, resources, perFrameCB_.Get());

    // 半透明 (インスタンシング対象外)
    if (!queue.transparent.empty()) {
        // 水面 (WaterPass) は VS/PS b1/b2 を自前の CB に替え、PS t0-t8 を null にし、Cull None を
        // 残す。スカイボックスの cubemap 経路も s0 を LINEAR/CLAMP へ差し替えたまま (M57e)。
        // 透明メッシュが水面の world 行列で描かれないよう、forward_lit の固定バインドを丸ごと戻す
        BindForwardLitFixed(dc, view, nullptr);
        dc->OMSetDepthStencilState(depthTransparent_.Get(), 0);
        dc->OMSetBlendState(blendAlpha_.Get(), nullptr, 0xFFFFFFFFu);
        PlanItems(device, queue.transparent, resources, shaders, nullptr, transparentUnits_);
        DrawUnits(device, transparentUnits_, queue.transparent, view, resources, shaders, -1);
    }

    // Wireframe (M40b) はメッシュ描画のみ — 後段 (パーティクル/ポスプロ) は solid に戻す
    if (wire) {
        dc->RSSetState(rasterizer_.Get());
    }

    // --hzb-debug-max: オクルージョンの max-Z ピラミッドを画面へ貼る (落とした物の AABB は RenderSystem が重ねる)
    if (view.hzbDebug != 0 && view.hzbDebugMax != 0 && occlusionRan) {
        if (const HzbPass* maxPyramid = occlusion_.DebugPyramid(view.viewKey)) {
            hzbDebug_.Render(device, shaders, view, *maxPyramid, view.hzbDebug);
        }
    }

    // ---- M57e: t1-t8 を剥がす。**t7 (フロクセル積分結果) を残してはいけない** ----
    // 残すと次フレームの積分パスが同じテクスチャを UAV に取った瞬間に D3D が
    // 片方を黙って外す (Deferred 光パスの t15 と同じ罠)
    // ★t8 (残光) も剥がす本数に入れること。剥がし忘れると次フレームまで生き残る。
    //   t9 (見通しビット) はここでは剥がしていない — SRV 専用のテクスチャで UAV と衝突しないため
    ID3D11ShaderResourceView* fwdNull[8] = {};
    dc->PSSetShaderResources(1, 8, fwdNull);
}

void ForwardPath::BindForwardLitFixed(ID3D11DeviceContext* dc, const RenderView& view,
                                      ID3D11ShaderResourceView* instSrv,
                                      ID3D11ShaderResourceView* remapSrv)
{
    ID3D11Buffer* cbs[2] = { perFrameCB_.Get(), perObjectCB_.Get() };
    dc->VSSetConstantBuffers(0, 2, cbs);
    dc->PSSetConstantBuffers(0, 2, cbs);
    ID3D11Buffer* matCbs[1] = { materialCB_.Get() };
    dc->PSSetConstantBuffers(2, 1, matCbs);
    ID3D11SamplerState* samplers[3] = { sampler_.Get(), shadowSampler_.Get(), iblSampler_.Get() };
    dc->PSSetSamplers(0, 3, samplers);
    const bool froxelBound = FroxelIsBound(view);
    const bool acousticBound = AcousticIsBound(view);
    ID3D11ShaderResourceView* frameSrvs[9] = { view.shadowSRV,      nullptr,
                                               view.iblIrradiance,  view.iblPrefiltered,
                                               view.iblBrdfLut,     view.shadowAtlasSRV,
                                               froxelBound ? view.froxelSRV : nullptr,
                                               acousticBound ? view.acousticSRV : nullptr,
                                               acousticBound ? view.acousticFrontSRV : nullptr };
    dc->PSSetShaderResources(1, 9, frameSrvs);
    // forward_lit_instanced.hlsl は VS 側 t0 に StructuredBuffer<MeshInstance> を持つ
    // (PS の t0 = アルベドとは独立のスロット空間)。サーフェスの VS が名前解決で VS t0 に
    // Texture2D 等を張ると、次の instanced run が型不一致で丸ごと消える (review-1 #2)。
    // t1 はオクルージョンの remap (StructuredBuffer<uint>)。同じ理由で毎回張り直す
    ID3D11ShaderResourceView* vsSrvs[2] = { instSrv, remapSrv };
    dc->VSSetShaderResources(0, 2, vsSrvs);
    dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    // doubleSided (Cull None) のサーフェスや水面 (Cull None) の後でも、通常描画の前提
    // (rasterizer_/rasterizerWire_) へ必ず戻す
    const bool wire = view.debugViewMode == 2;
    dc->RSSetState(wire ? rasterizerWire_.Get() : rasterizer_.Get());
}

void ForwardPath::PlanItems(GraphicsDevice& device, const std::vector<RenderItem>& items,
                            RenderResources& resources, ShaderManager& shaders,
                            const std::vector<MeshInstanceRun>* runs, std::vector<DrawUnit>& out)
{
    out.clear();
    size_t nextRun = 0;
    int32_t nextCmd = 0;
    for (size_t idx = 0; idx < items.size(); ++idx) {
        const RenderItem& item = items[idx];
        DrawUnit unit;
        unit.first = idx;

        // インスタンス run の先頭なら一括描画 (M38f)。run 判定時に mat/mesh/シェーダの
        // 有効性は確認済み (Render の canInstance_ 構築を参照)
        if (runs && nextRun < runs->size() && (*runs)[nextRun].first == idx) {
            const MeshInstanceRun& run = (*runs)[nextRun];
            ++nextRun;
            unit.kind = DrawUnit::Kind::Run;
            unit.run = &run;
            unit.count = run.count;
            unit.mat = resources.materials.Get(item.material);
            unit.mesh = resources.meshes.GetDrawable(item.mesh);
            unit.cmdIndex = nextCmd++;
            out.push_back(unit);
            idx += run.count - 1; // for の ++idx と合わせて run 全体を飛ばす
            continue;
        }

        unit.mat = resources.materials.Get(item.material);
        if (!unit.mat) {
            continue;
        }
        unit.mesh = resources.meshes.GetDrawable(item.mesh);
        if (!unit.mesh) {
            continue;
        }
        // スキンメッシュはマテリアルのシェーダではなくスキニング版に差し替える (M18)
        unit.skinned = (item.bones != nullptr && item.boneCount > 0);

        // M79 sub-02: shader が "*.surface" のマテリアルはサーフェスプログラムの色エントリで描く。
        // スキンメッシュも同じ (DrawSurfaceItem がスキン版の VS とボーンパレットを張る)
        SurfaceMaterialState* surf =
            resources.materials.GetOrBuildSurfaceState(item.material, shaders, resources.textures, device);
        if (surf && surf->isSurfaceShader) {
            unit.kind = DrawUnit::Kind::Surface;
            unit.surf = surf;
            out.push_back(unit);
            continue;
        }

        unit.shaderId = unit.skinned ? skinnedShader_ : unit.mat->shader;
        ShaderProgram* prog = shaders.Get(unit.shaderId);
        if (!prog || !prog->valid) {
            continue;
        }
        unit.kind = DrawUnit::Kind::Single;
        unit.cmdIndex = nextCmd++;
        out.push_back(unit);
    }
}

void ForwardPath::DrawUnits(GraphicsDevice& device, const std::vector<DrawUnit>& units,
                            const std::vector<RenderItem>& items, const RenderView& view,
                            RenderResources& resources, ShaderManager& shaders, int phase)
{
    ID3D11DeviceContext* dc = device.Context();

    uint64_t boundShader = 0;
    MeshBindState bound;

    // Run を 1 本でも含むのは不透明だけ。含むときだけ VS t0 にインスタンスバッファを張り直す
    bool anyRun = false;
    for (const DrawUnit& u : units) {
        anyRun = anyRun || (u.kind == DrawUnit::Kind::Run);
    }
    ID3D11ShaderResourceView* const remapSrv = (phase >= 0) ? occlusion_.RemapSRV() : nullptr;

    // M79 sub-02: DrawSurfaceItem は forward_lit の固定スロット (b0-b2 / VS t0 / PS t0-t9 / s0-s2) を
    // 名前解決で自由に張り替えるので、直後にこの一式へ戻す。「次のアイテムが forward_lit の
    // ときにバインド前提を壊さない」(sub-02.md 受け入れ条件 5) を、サーフェス→通常のどの
    // 境目でも成立させるための唯一の復元経路
    auto restoreForwardLitBindings = [&]() {
        BindForwardLitFixed(dc, view, anyRun ? instanceBuf_.SRV() : nullptr, remapSrv);
        boundShader = 0; // 次の通常アイテムに VS/PS/InputLayout を再バインドさせる
        bound = MeshBindState{}; // t0/normal/メッシュ VB・IB も再バインドさせる
    };

    for (const DrawUnit& unit : units) {
        const RenderItem& item = items[unit.first];
        Material* mat = unit.mat;
        Mesh* mesh = unit.mesh;

        if (unit.kind == DrawUnit::Kind::Surface) {
            if (phase == 1) {
                continue; // サーフェスはフェーズ 1 で描き済み (判定対象外)
            }
            DrawSurfaceItem(device, item, *mat, *mesh, *unit.surf, shaders, resources, view);
            restoreForwardLitBindings();
            continue;
        }

        const MeshLodLevel lodRange = mesh->LodRange(item.lod);
        if (unit.kind == DrawUnit::Kind::Run) {
            const MeshInstanceRun& run = *unit.run;
            ShaderProgram* prog = shaders.Get(litInstancedShader_);
            if (litInstancedShader_.value != boundShader) {
                dc->IASetInputLayout(prog->inputLayout.Get());
                dc->VSSetShader(prog->vs.Get(), nullptr, 0);
                dc->PSSetShader(prog->ps.Get(), nullptr, 0);
                boundShader = litInstancedShader_.value;
            }
            BindMaterialTextures(dc, resources.textures, *mat, kForwardNormalSlot, kForwardOrmSlot, bound);
            BindMeshBuffers(dc, *mesh, item.mesh, bound);
            PerObjectCB po = {};
            po.world = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; // 未使用
            po.baseColor = SrgbToLinear(mat->baseColor);
            po.instanceBase = static_cast<int32_t>(run.base);
            po.remapPlus1 = (phase >= 0)
                ? static_cast<int32_t>(occlusion_.RemapRegion(phase) + run.base + 1u)
                : 0;
            UploadCB(dc, perObjectCB_.Get(), po);
            UploadCB(dc, materialCB_.Get(), MakeMaterialCB(*mat));
            if (phase >= 0) {
                dc->DrawIndexedInstancedIndirect(occlusion_.ArgsBuffer(),
                                                 occlusion_.ArgsByteOffset(phase, static_cast<uint32_t>(unit.cmdIndex)));
            } else {
                dc->DrawIndexedInstanced(lodRange.indexCount, run.count, lodRange.indexStart, 0, 0);
            }
            if (phase <= 0) {
                prof::AddDraw(static_cast<int>(lodRange.indexCount / 3 * run.count), item.lod,
                              static_cast<int>(run.count));
            }
            continue;
        }

        ShaderProgram* prog = shaders.Get(unit.shaderId);
        if (unit.shaderId.value != boundShader) {
            dc->IASetInputLayout(prog->inputLayout.Get());
            dc->VSSetShader(prog->vs.Get(), nullptr, 0);
            dc->PSSetShader(prog->ps.Get(), nullptr, 0);
            boundShader = unit.shaderId.value;
        }
        if (unit.skinned) {
            // ボーンパレットを b3 (VS) にアップロード
            D3D11_MAPPED_SUBRESOURCE bm = {};
            if (SUCCEEDED(dc->Map(boneCB_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &bm))) {
                memcpy(bm.pData, item.bones,
                       sizeof(XMFLOAT4X4) * static_cast<size_t>(item.boneCount));
                dc->Unmap(boneCB_.Get(), 0);
            }
            ID3D11Buffer* bcb = boneCB_.Get();
            dc->VSSetConstantBuffers(3, 1, &bcb);
        }
        BindMaterialTextures(dc, resources.textures, *mat, kForwardNormalSlot, kForwardOrmSlot, bound);
        BindMeshBuffers(dc, *mesh, item.mesh, bound);

        PerObjectCB po = {};
        XMStoreFloat4x4(&po.world, XMMatrixTranspose(XMLoadFloat4x4(&item.world)));
        po.baseColor = SrgbToLinear(mat->baseColor); // M38a: authored 色をリニアへ
        UploadCB(dc, perObjectCB_.Get(), po);
        UploadCB(dc, materialCB_.Get(), MakeMaterialCB(*mat));

        if (phase >= 0) {
            dc->DrawIndexedInstancedIndirect(occlusion_.ArgsBuffer(),
                                             occlusion_.ArgsByteOffset(phase, static_cast<uint32_t>(unit.cmdIndex)));
        } else {
            dc->DrawIndexed(lodRange.indexCount, lodRange.indexStart, 0);
        }
        if (phase <= 0) {
            prof::AddDraw(static_cast<int>(lodRange.indexCount / 3), item.lod);
        }
    }
}

// M79 sub-02: shader が "*.surface" のアイテムをサーフェスプログラムの色エントリで描く。
// 予約 CB / 予約テクスチャ・サンプラ / MyEnginePerMaterial / 作者 Texture2D は
// すべて D3DReflect の名前解決でバインドする (register 位置は作者ソースごとに変わりうる)。
// surf->ready が false のときは surface_error (マゼンタ、変位なし) を代わりに使う
void ForwardPath::DrawSurfaceItem(GraphicsDevice& device, const RenderItem& item,
                                  const Material& mat, const Mesh& mesh, SurfaceMaterialState& surf,
                                  ShaderManager& shaders, RenderResources& resources,
                                  const RenderView& view)
{
    ID3D11DeviceContext* dc = device.Context();
    AssetID programId = surf.useErrorFallback ? surfaceErrorId_ : surf.surfaceProgramId;
    SurfaceProgram* prog = shaders.GetSurface(programId);
    if (!prog || !prog->valid) {
        return; // surface_error 自体が壊れている異常系。描画せず諦める (クラッシュしない)
    }

    // スキンメッシュはスキン版の VS (遅延コンパイル)。作れなければ surface_error (マゼンタ) で描く
    const SurfaceSkinEntries* skin = nullptr;
    if (item.bones != nullptr && item.boneCount > 0) {
        skin = shaders.GetSurfaceSkin(programId);
        if (!skin && programId.value != surfaceErrorId_.value) {
            programId = surfaceErrorId_;
            prog = shaders.GetSurface(programId);
            skin = shaders.GetSurfaceSkin(programId);
        }
        if (!prog || !prog->valid || !skin) {
            return;
        }
    }

    dc->IASetInputLayout(skin ? skin->colorInputLayout.Get() : prog->colorInputLayout.Get());
    dc->VSSetShader(skin ? skin->colorVS.Get() : prog->colorVS.Get(), nullptr, 0);
    dc->PSSetShader(prog->colorPS.Get(), nullptr, 0);
    // M79 sub-06: doubleSided (.mat.json) は色・速度・影の全エントリを Cull None で描く。
    // 呼び出し側 (DrawUnits::restoreForwardLitBindings) が描画直後に既定のラスタライザへ戻す
    if (resources.materials.GetSurfaceDoubleSided(item.material)) {
        dc->RSSetState(rasterizerCullNone_.Get());
    }

    const SurfaceEntryReflection& vsRefl = skin ? skin->colorVSReflect : prog->colorVSReflect;
    const SurfaceEntryReflection& psRefl = prog->colorPSReflect;

    BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kPerFrameCB, surfacePerFrameCB_.Get());
    BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kSurfaceFrameCB, surfaceFrameCB_.Get());
    BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kWaterCB, surfaceWaterCB_.Get());
    BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kPerMaterialCB, surf.perMaterialGpuCB.Get());
    if (skin) {
        D3D11_MAPPED_SUBRESOURCE bm = {};
        if (SUCCEEDED(dc->Map(boneCB_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &bm))) {
            memcpy(bm.pData, item.bones, sizeof(XMFLOAT4X4) * static_cast<size_t>(item.boneCount));
            dc->Unmap(boneCB_.Get(), 0);
        }
        BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kBonesCB, boneCB_.Get());
    }

    MyEnginePerObjectCB po = {};
    XMStoreFloat4x4(&po.world, XMMatrixTranspose(XMLoadFloat4x4(&item.world)));
    XMStoreFloat4x4(&po.prevWorld, XMMatrixTranspose(XMLoadFloat4x4(&item.prevWorld)));
    po.baseColor = SrgbToLinear(mat.baseColor);
    UploadCB(dc, surfacePerObjectCB_.Get(), po);
    BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kPerObjectCB, surfacePerObjectCB_.Get());

    // 予約テクスチャ / サンプラ (Forward の既存スロット構成と同じ SRV を名前で引く)
    const bool froxelBound = FroxelIsBound(view);
    BindSurfaceNamedSRV(dc, vsRefl, psRefl, "gShadowMap", view.shadowSRV);
    BindSurfaceNamedSRV(dc, vsRefl, psRefl, "gIblIrradiance", view.iblIrradiance);
    BindSurfaceNamedSRV(dc, vsRefl, psRefl, "gIblPrefiltered", view.iblPrefiltered);
    BindSurfaceNamedSRV(dc, vsRefl, psRefl, "gIblBrdfLut", view.iblBrdfLut);
    BindSurfaceNamedSRV(dc, vsRefl, psRefl, "gFroxelVolume", froxelBound ? view.froxelSRV : nullptr);
    BindSurfaceNamedSampler(dc, vsRefl, psRefl, "gSampler", sampler_.Get());
    BindSurfaceNamedSampler(dc, vsRefl, psRefl, "gShadowSampler", shadowSampler_.Get());
    BindSurfaceNamedSampler(dc, vsRefl, psRefl, "gIblSampler", iblSampler_.Get());

    // 作者 Texture2D プロパティ (失敗時は surf.textures が空なので何もバインドしない)
    for (const auto& [texName, texId] : surf.textures) {
        Texture* tex = resources.textures.Get(texId);
        ID3D11ShaderResourceView* srv = tex ? tex->srv.Get() : nullptr;
        BindSurfaceNamedSRV(dc, vsRefl, psRefl, texName.c_str(), srv);
    }

    const UINT stride = sizeof(MeshVertex);
    const UINT offset = 0;
    ID3D11Buffer* vb = mesh.vb.Get();
    dc->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
    dc->IASetIndexBuffer(mesh.ib.Get(), DXGI_FORMAT_R32_UINT, 0);

    const MeshLodLevel lodRange = mesh.LodRange(item.lod);
    dc->DrawIndexed(lodRange.indexCount, lodRange.indexStart, 0);
    prof::AddDraw(static_cast<int>(lodRange.indexCount / 3), item.lod);
}

} // namespace mye
