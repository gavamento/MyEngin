#include "Engine/Renderer/Passes/ShadowPass.h"

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Diagnostics/Profiler.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Pipeline/RenderTypes.h"
#include "Engine/Renderer/Shader/ShaderManager.h"
#include "Engine/Renderer/Shader/SurfaceDrawBind.h" // M79 sub-03
#include "Engine/Renderer/Shader/SurfaceProgram.h"
#include "Engine/Renderer/Shader/SurfaceShaderTypes.h"
#include "Engine/Renderer/Passes/WaterPass.h" // M79 sub-05: WaterDrawData (MyEngineWater の出所)

using namespace DirectX;

namespace mye {
namespace {

struct ShadowObjectCB {
    XMFLOAT4X4 mvp; // transpose(world * lightViewProj)
    // ---- インスタンシング (M38f、末尾 append)。インスタンス版のみ参照
    //      (このとき mvp は transpose(lightViewProj) 単体 = world を含まない) ----
    int32_t instanceBase;
    float instPad[3];
};

template <typename T>
void UploadCB(ID3D11DeviceContext* dc, ID3D11Buffer* cb, const T& data)
{
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(dc->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        memcpy(mapped.pData, &data, sizeof(T));
        dc->Unmap(cb, 0);
    }
}

// M79 sub-03: 影エントリは VS のみ (PS を持たない)。BindSurfaceNamedCB/SRV は VS/PS 両方の
// リフレクション表を引数に取るので、PS 側には空表を渡す (何にも一致せず何も bind しない)
const SurfaceEntryReflection kNoPsReflect;

} // namespace

bool ShadowPass::Init(GraphicsDevice& device, ShaderManager& shaders, int resolution)
{
    resolution_ = resolution;
    ID3D11Device* dev = device.Device();

    depthShader_ = shaders.Load("shadow_depth");
    depthSkinnedShader_ = shaders.Load("shadow_depth_skinned");
    depthInstancedShader_ = shaders.Load("shadow_depth_instanced"); // M38f

    // 深度テクスチャ: TYPELESS の Texture2DArray (M38d カスケード) で作り、
    // DSV(D32_FLOAT) はスライス毎、SRV(R32_FLOAT) は配列全体で生成
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(resolution);
    td.Height = static_cast<UINT>(resolution);
    td.MipLevels = 1;
    td.ArraySize = kCascades;
    td.Format = DXGI_FORMAT_R32_TYPELESS;
    td.SampleDesc = { 1, 0 };
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(dev->CreateTexture2D(&td, nullptr, tex_.GetAddressOf()))) {
        MYE_LOG_ERROR("ShadowPass: depth texture creation failed");
        return false;
    }
    for (int c = 0; c < kCascades; ++c) {
        D3D11_DEPTH_STENCIL_VIEW_DESC dvd = {};
        dvd.Format = DXGI_FORMAT_D32_FLOAT;
        dvd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
        dvd.Texture2DArray.FirstArraySlice = static_cast<UINT>(c);
        dvd.Texture2DArray.ArraySize = 1;
        if (FAILED(dev->CreateDepthStencilView(tex_.Get(), &dvd, dsv_[c].GetAddressOf()))) {
            return false;
        }
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC svd = {};
    svd.Format = DXGI_FORMAT_R32_FLOAT;
    svd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    svd.Texture2DArray.MipLevels = 1;
    svd.Texture2DArray.ArraySize = kCascades;
    if (FAILED(dev->CreateShaderResourceView(tex_.Get(), &svd, srv_.GetAddressOf()))) {
        return false;
    }

    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = sizeof(ShadowObjectCB);
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(dev->CreateBuffer(&bd, nullptr, objectCB_.GetAddressOf()))) {
        return false;
    }
    // ボーンパレット (b3)。本描画 (ForwardPath / DeferredPath) と同じ大きさ・同じ中身を使う
    bd.ByteWidth = sizeof(XMFLOAT4X4) * kMaxBones;
    if (FAILED(dev->CreateBuffer(&bd, nullptr, boneCB_.GetAddressOf()))) {
        return false;
    }
    // M79 sub-03: サーフェスの影エントリ用予約 CB
    bd.ByteWidth = sizeof(MyEnginePerFrameCB);
    if (FAILED(dev->CreateBuffer(&bd, nullptr, surfacePerFrameCB_.GetAddressOf()))) {
        return false;
    }
    bd.ByteWidth = sizeof(MyEngineSurfaceFrameCB);
    if (FAILED(dev->CreateBuffer(&bd, nullptr, surfaceFrameCB_.GetAddressOf()))) {
        return false;
    }
    bd.ByteWidth = sizeof(MyEnginePerObjectCB);
    if (FAILED(dev->CreateBuffer(&bd, nullptr, surfacePerObjectCB_.GetAddressOf()))) {
        return false;
    }
    bd.ByteWidth = sizeof(MyEngineWaterCB);
    if (FAILED(dev->CreateBuffer(&bd, nullptr, surfaceWaterCB_.GetAddressOf()))) {
        return false;
    }

    D3D11_DEPTH_STENCIL_DESC dd = {};
    dd.DepthEnable = TRUE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (FAILED(dev->CreateDepthStencilState(&dd, depthState_.GetAddressOf()))) {
        return false;
    }

    // 深度バイアス (シャドウアクネ低減)。傾斜依存 + 定数。
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_BACK;
    // 深度クランプ (pancaking): 近平面より光源側の画面外キャスターも深度 0 に潰して書く。
    // クリップすると影が消える。CSM 専用 (局所影アトラスは別のラスタライザ)
    rd.DepthClipEnable = FALSE;
    rd.DepthBias = 800;
    rd.SlopeScaledDepthBias = 2.5f;
    rd.DepthBiasClamp = 0.0f;
    if (FAILED(dev->CreateRasterizerState(&rd, rasterizer_.GetAddressOf()))) {
        return false;
    }
    // M79 sub-06: doubleSided なサーフェスの影も両面で落とす (深度バイアスは同じ値を使う)
    rd.CullMode = D3D11_CULL_NONE;
    if (FAILED(dev->CreateRasterizerState(&rd, rasterizerCullNone_.GetAddressOf()))) {
        return false;
    }

    // review-2 #9: 影エントリ用の予約サンプラ。ForwardPath::Init の sampler_ / shadowSampler_ /
    // iblSampler_ と同じ設定にする (未バインドだと D3D 既定の CLAMP で評価され、WRAP 前提の
    // タイル状ノイズ変位で影の形だけが色・速度とずれる)
    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_ANISOTROPIC;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.MaxAnisotropy = 4;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(dev->CreateSamplerState(&sd, surfaceSampler_.GetAddressOf()))) {
        return false;
    }
    D3D11_SAMPLER_DESC cs = {};
    cs.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    cs.AddressU = cs.AddressV = cs.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    cs.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    cs.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(dev->CreateSamplerState(&cs, surfaceShadowSampler_.GetAddressOf()))) {
        return false;
    }
    D3D11_SAMPLER_DESC is = {};
    is.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    is.AddressU = is.AddressV = is.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    is.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(dev->CreateSamplerState(&is, surfaceIblSampler_.GetAddressOf()))) {
        return false;
    }

    timer_.Init(device); // M54d: 失敗しても計測が 0 になるだけなので戻り値は見ない

    ready_ = true;
    return true;
}

void ShadowPass::Render(GraphicsDevice& device, ShaderManager& shaders, const RenderQueue* const* cascadeQueues,
                        RenderResources& resources, const XMFLOAT4X4* lightViewProjs, int count,
                        uint32_t viewFrameIndex, bool instancing, const WaterDrawData* water)
{
    ShaderProgram* prog = shaders.Get(depthShader_);
    if (!ready_ || !prog || !prog->valid || cascadeQueues == nullptr || lightViewProjs == nullptr || count <= 0) {
        return;
    }
    if (count > kCascades) {
        count = kCascades;
    }
    ID3D11DeviceContext* dc = device.Context();

    // インスタンス run 検出 (M38f)。run はカスケードごと、ワールド行列は全カスケード分を 1 本のバッファへ積む。
    // 判定は本描画パスと同じ (material,mesh) の連続 run — シャドウは material 無関係だが
    // ソートキー由来の境界をそのまま使う (保守的だが正しく、run 構築関数を共有できる)
    for (std::vector<MeshInstanceRun>& r : runs_) {
        r.clear();
    }
    worlds_.clear();
    ShaderProgram* skinnedProg = shaders.Get(depthSkinnedShader_);
    ShaderProgram* instProg = shaders.Get(depthInstancedShader_);
    if (instancing && instProg && instProg->valid) {
        for (int c = 0; c < count; ++c) {
            const std::vector<RenderItem>& items = cascadeQueues[c]->opaque;
            canInstance_.resize(items.size());
            for (size_t i = 0; i < items.size(); ++i) {
                const RenderItem& it = items[i];
                canInstance_[i] = (it.bones == nullptr && resources.meshes.GetDrawable(it.mesh)) ? 1 : 0;
                // M79 sub-03: サーフェスマテリアルは影エントリ (下のループ) で個別に描くので、
                // 深度専用シェーダのインスタンス run には混ぜない
                if (canInstance_[i]) {
                    SurfaceMaterialState* s = resources.materials.GetOrBuildSurfaceState(
                        it.material, shaders, resources.textures, device);
                    if (s && s->isSurfaceShader) {
                        canInstance_[i] = 0;
                    }
                }
            }
            BuildInstanceRuns(items, canInstance_, runs_[c], cascadeWorlds_);
            const uint32_t base = static_cast<uint32_t>(worlds_.size());
            for (MeshInstanceRun& run : runs_[c]) {
                run.base += base;
            }
            worlds_.insert(worlds_.end(), cascadeWorlds_.begin(), cascadeWorlds_.end());
        }
        if (worlds_.empty() || !instanceBuf_.Upload(device, worlds_)) {
            for (std::vector<MeshInstanceRun>& r : runs_) {
                r.clear();
            }
        }
    }
    bool haveRuns = false;
    for (const std::vector<MeshInstanceRun>& r : runs_) {
        haveRuns = haveRuns || !r.empty();
    }

    // M79 sub-03/sub-05: サーフェスの影エントリ用予約 CB (カスケード間で共通。理由はヘッダのコメント参照)
    const bool waterActive = water != nullptr && water->active;
    {
        const MyEnginePerFrameCB spf = {}; // 全 0 (影エントリは PSMain を呼ばず光/霧/IBL を使わない)
        UploadCB(dc, surfacePerFrameCB_.Get(), spf);
        const MyEngineWaterCB waterCb = waterActive ? water->surfaceCb : MyEngineWaterCB{};
        UploadCB(dc, surfaceWaterCB_.Get(), waterCb);
    }
    const float surfaceCurTime = static_cast<float>(viewFrameIndex) * (1.0f / 60.0f); // spec §2 の時計
    // 影エントリは前フレームを使わない (VSMain には gMyeCurWaterTime だけを渡す規約)
    const float surfaceCurWaterTime = waterActive ? water->curWaterTime : 0.0f;

    timer_.Begin(device); // M54d

    // シャドウテクスチャが前フレームから SRV に残っていると DSV へ束ねられない → 先に解除
    ID3D11ShaderResourceView* nullSrvs[8] = {};
    dc->PSSetShaderResources(0, 8, nullSrvs);

    ID3D11RenderTargetView* noRtv[1] = { nullptr };
    D3D11_VIEWPORT vp = {};
    vp.Width = static_cast<float>(resolution_);
    vp.Height = static_cast<float>(resolution_);
    vp.MaxDepth = 1.0f;
    dc->RSSetViewports(1, &vp);
    dc->OMSetDepthStencilState(depthState_.Get(), 0);
    dc->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
    dc->RSSetState(rasterizer_.Get());
    dc->IASetInputLayout(prog->inputLayout.Get());
    dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    dc->VSSetShader(prog->vs.Get(), nullptr, 0);
    dc->PSSetShader(nullptr, nullptr, 0); // 深度のみ
    ID3D11Buffer* cbs[1] = { objectCB_.Get() };
    dc->VSSetConstantBuffers(0, 1, cbs);
    if (haveRuns) {
        ID3D11ShaderResourceView* isrv = instanceBuf_.SRV();
        dc->VSSetShaderResources(0, 1, &isrv);
    }

    // M79c-fix (review-1 #1): サーフェスの影エントリは名前解決で任意スロットへ CB/SRV を
    // 張るため、直後に描く非サーフェス (通常 / スキン / instanced / 失敗フォールバック) が
    // 期待する固定スロット (VS b0 = objectCB_、VS t0 = instance SRV) を戻す。
    // VS/IL は boundShader の不一致チェックで次アイテムが自然に張り直すので対象外
    // (ForwardPath::restoreForwardLitBindings と同じ考え方。ここは b0/t0 のみで足りる)
    auto restoreFixedShadowSlots = [&]() {
        ID3D11Buffer* restoreCb[1] = { objectCB_.Get() };
        dc->VSSetConstantBuffers(0, 1, restoreCb);
        ID3D11ShaderResourceView* restoreSrv = haveRuns ? instanceBuf_.SRV() : nullptr;
        dc->VSSetShaderResources(0, 1, &restoreSrv);
        // M79 sub-06: doubleSided (Cull None) はサーフェスの影エントリのときだけ張るので、
        // 次の非サーフェス (深度バイアス付き CULL_BACK 前提) へ必ず戻す
        dc->RSSetState(rasterizer_.Get());
    };

    // M38d: カスケード毎にスライス DSV へそのカスケードのキャスターを描く
    uint64_t boundShader = depthShader_.value; // 上で prog を bind 済み
    for (int c = 0; c < count; ++c) {
        const std::vector<RenderItem>& casters = cascadeQueues[c]->opaque;
        const std::vector<MeshInstanceRun>& cascadeRuns = runs_[c];
        dc->OMSetRenderTargets(1, noRtv, dsv_[c].Get());
        dc->ClearDepthStencilView(dsv_[c].Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        const XMMATRIX lvp = XMLoadFloat4x4(&lightViewProjs[c]);
        // M79 sub-03: このカスケードのライト VP (影エントリの gMyeShadowViewProj)。
        // world は色/速度エントリと同じく gWorld (MyEnginePerObject) 側で別に掛ける規約なので、
        // ここに積むのは lvp 単体 (world を含まない)
        {
            MyEngineSurfaceFrameCB sf = {};
            XMStoreFloat4x4(&sf.shadowViewProj, XMMatrixTranspose(lvp));
            sf.curTime = surfaceCurTime;
            sf.prevTime = surfaceCurTime; // 影エントリは前フレームを使わない (未使用フィールド)
            sf.curWaterTime = surfaceCurWaterTime;
            sf.prevWaterTime = surfaceCurWaterTime; // 同上 (MyeVSShadow は gMyeCurWaterTime だけ読む)
            UploadCB(dc, surfaceFrameCB_.Get(), sf);
        }
        uint64_t boundMesh = 0;
        size_t nextRun = 0;
        for (size_t idx = 0; idx < casters.size(); ++idx) {
            const RenderItem& item = casters[idx];
            Mesh* mesh = resources.meshes.GetDrawable(item.mesh);
            if (!mesh) {
                continue;
            }
            const MeshLodLevel lodRange = mesh->LodRange(item.lod); // カメラ基準の段 (影のためだけに別の段を選ばない)
            // M79 sub-03: サーフェスの不透明アイテムは影エントリ (ライト VP を gViewProj に入れて
            // VSMain、PS なし) で描く。スキンメッシュはスキン版の影 VS (遅延コンパイル) で描く。
            // 失敗時 (surf->ready==false、スキン版が作れない) は従来の shadow_depth / shadow_depth_skinned
            // (変位なし) へフォールスルーする
            {
                SurfaceMaterialState* surf = resources.materials.GetOrBuildSurfaceState(
                    item.material, shaders, resources.textures, device);
                const bool skinnedItem = item.bones != nullptr && item.boneCount > 0;
                if (surf && surf->isSurfaceShader && surf->ready) {
                    SurfaceProgram* sprog = shaders.GetSurface(surf->surfaceProgramId);
                    const SurfaceSkinEntries* skin =
                        (skinnedItem && sprog && sprog->valid) ? shaders.GetSurfaceSkin(surf->surfaceProgramId) : nullptr;
                    if (sprog && sprog->valid && (!skinnedItem || skin)) {
                        // 静的とスキンで VS・入力レイアウトが違うので、プログラムが同じでも種別が変われば張り直す
                        const uint64_t bindKey = surf->surfaceProgramId.value ^ (skin ? 0x9E3779B97F4A7C15ull : 0ull);
                        if (bindKey != boundShader) {
                            dc->IASetInputLayout(skin ? skin->shadowInputLayout.Get() : sprog->shadowInputLayout.Get());
                            dc->VSSetShader(skin ? skin->shadowVS.Get() : sprog->shadowVS.Get(), nullptr, 0);
                            boundShader = bindKey;
                        }
                        const SurfaceEntryReflection& vsRefl = skin ? skin->shadowVSReflect : sprog->shadowVSReflect;
                        BindSurfaceNamedCB(dc, vsRefl, kNoPsReflect, surface::kPerFrameCB,
                                          surfacePerFrameCB_.Get());
                        BindSurfaceNamedCB(dc, vsRefl, kNoPsReflect, surface::kSurfaceFrameCB,
                                          surfaceFrameCB_.Get());
                        BindSurfaceNamedCB(dc, vsRefl, kNoPsReflect, surface::kWaterCB,
                                          surfaceWaterCB_.Get());
                        BindSurfaceNamedCB(dc, vsRefl, kNoPsReflect, surface::kPerMaterialCB,
                                          surf->perMaterialGpuCB.Get());
                        if (skin) {
                            // パレットは RenderSystem が kMaxBones へ切り詰め済み
                            D3D11_MAPPED_SUBRESOURCE bm = {};
                            if (SUCCEEDED(dc->Map(boneCB_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &bm))) {
                                memcpy(bm.pData, item.bones,
                                       sizeof(XMFLOAT4X4) * static_cast<size_t>(item.boneCount));
                                dc->Unmap(boneCB_.Get(), 0);
                            }
                            BindSurfaceNamedCB(dc, vsRefl, kNoPsReflect, surface::kBonesCB, boneCB_.Get());
                        }
                        MyEnginePerObjectCB po = {};
                        XMStoreFloat4x4(&po.world, XMMatrixTranspose(XMLoadFloat4x4(&item.world)));
                        UploadCB(dc, surfacePerObjectCB_.Get(), po);
                        BindSurfaceNamedCB(dc, vsRefl, kNoPsReflect, surface::kPerObjectCB,
                                          surfacePerObjectCB_.Get());
                        for (const auto& [texName, texId] : surf->textures) {
                            Texture* tex = resources.textures.Get(texId);
                            ID3D11ShaderResourceView* srv = tex ? tex->srv.Get() : nullptr;
                            BindSurfaceNamedSRV(dc, vsRefl, kNoPsReflect, texName.c_str(), srv);
                        }
                        // review-2 #9: 非サーフェスの深度 VS はサンプラを使わないので復元は不要
                        BindSurfaceNamedSampler(dc, vsRefl, kNoPsReflect, "gSampler", surfaceSampler_.Get());
                        BindSurfaceNamedSampler(dc, vsRefl, kNoPsReflect, "gShadowSampler",
                                                surfaceShadowSampler_.Get());
                        BindSurfaceNamedSampler(dc, vsRefl, kNoPsReflect, "gIblSampler",
                                                surfaceIblSampler_.Get());
                        if (item.mesh.value != boundMesh) {
                            const UINT stride = sizeof(MeshVertex);
                            const UINT offset = 0;
                            ID3D11Buffer* vb = mesh->vb.Get();
                            dc->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
                            dc->IASetIndexBuffer(mesh->ib.Get(), DXGI_FORMAT_R32_UINT, 0);
                            boundMesh = item.mesh.value;
                        }
                        // M79 sub-06: doubleSided は影も両面で落とす
                        if (resources.materials.GetSurfaceDoubleSided(item.material)) {
                            dc->RSSetState(rasterizerCullNone_.Get());
                        }
                        dc->DrawIndexed(lodRange.indexCount, lodRange.indexStart, 0);
                        prof::AddShadowDraw(static_cast<int>(lodRange.indexCount / 3), c);
                        restoreFixedShadowSlots(); // review-1 #1: 次の非サーフェスへ b0/t0 を戻す
                        continue;
                    }
                    // sprog が壊れている異常系 (ready==true なら通常起きない) → 下へフォールスルー
                }
            }
            // インスタンス run の先頭なら一括描画 (M38f)
            if (nextRun < cascadeRuns.size() && cascadeRuns[nextRun].first == idx) {
                const MeshInstanceRun& run = cascadeRuns[nextRun];
                ++nextRun;
                if (depthInstancedShader_.value != boundShader) {
                    dc->IASetInputLayout(instProg->inputLayout.Get());
                    dc->VSSetShader(instProg->vs.Get(), nullptr, 0);
                    boundShader = depthInstancedShader_.value;
                }
                ShadowObjectCB cb = {};
                XMStoreFloat4x4(&cb.mvp, XMMatrixTranspose(lvp)); // world はインスタンス側
                cb.instanceBase = static_cast<int32_t>(run.base);
                UploadCB(dc, objectCB_.Get(), cb);
                if (item.mesh.value != boundMesh) {
                    const UINT stride = sizeof(MeshVertex);
                    const UINT offset = 0;
                    ID3D11Buffer* vb = mesh->vb.Get();
                    dc->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
                    dc->IASetIndexBuffer(mesh->ib.Get(), DXGI_FORMAT_R32_UINT, 0);
                    boundMesh = item.mesh.value;
                }
                dc->DrawIndexedInstanced(lodRange.indexCount, run.count, lodRange.indexStart, 0, 0);
                prof::AddShadowDraw(static_cast<int>(lodRange.indexCount / 3 * run.count), c);
                idx += run.count - 1; // for の ++idx と合わせて run 全体を飛ばす
                continue;
            }
            // スキンメッシュは専用 VS + ボーンパレットへ差し替える (判定は本描画と同じ)。
            // 差し替えずに描くとバインドポーズの生ジオメトリがそのまま焼かれる
            const bool skinned = (item.bones != nullptr && item.boneCount > 0);
            if (skinned && (!skinnedProg || !skinnedProg->valid)) {
                continue; // 影を落とさない方が、巨大な塊を焼くより症状が分かりやすい
            }
            ShaderProgram* itemProg = skinned ? skinnedProg : prog;
            const uint64_t itemShader = skinned ? depthSkinnedShader_.value : depthShader_.value;
            if (itemShader != boundShader) {
                dc->IASetInputLayout(itemProg->inputLayout.Get());
                dc->VSSetShader(itemProg->vs.Get(), nullptr, 0);
                boundShader = itemShader;
            }
            ShadowObjectCB cb = {};
            XMStoreFloat4x4(&cb.mvp,
                            XMMatrixTranspose(XMMatrixMultiply(XMLoadFloat4x4(&item.world), lvp)));
            UploadCB(dc, objectCB_.Get(), cb);
            if (skinned) {
                // パレットは RenderSystem が kMaxBones へ切り詰め済み (ForwardPath と同じ前提)
                D3D11_MAPPED_SUBRESOURCE bm = {};
                if (SUCCEEDED(dc->Map(boneCB_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &bm))) {
                    memcpy(bm.pData, item.bones,
                           sizeof(XMFLOAT4X4) * static_cast<size_t>(item.boneCount));
                    dc->Unmap(boneCB_.Get(), 0);
                }
                ID3D11Buffer* bcb = boneCB_.Get();
                dc->VSSetConstantBuffers(3, 1, &bcb);
            }
            if (item.mesh.value != boundMesh) {
                const UINT stride = sizeof(MeshVertex);
                const UINT offset = 0;
                ID3D11Buffer* vb = mesh->vb.Get();
                dc->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
                dc->IASetIndexBuffer(mesh->ib.Get(), DXGI_FORMAT_R32_UINT, 0);
                boundMesh = item.mesh.value;
            }
            dc->DrawIndexed(lodRange.indexCount, lodRange.indexStart, 0);
            prof::AddShadowDraw(static_cast<int>(lodRange.indexCount / 3), c);
        }
    }

    timer_.End(device); // M54d

    // インスタンス SRV を外す (次フレームの Map と競合させない、M38f)
    if (haveRuns) {
        ID3D11ShaderResourceView* nullVsSrv = nullptr;
        dc->VSSetShaderResources(0, 1, &nullVsSrv);
    }
    // SRV として使う前に DSV バインドを解除 (同一リソースの DSV と SRV 同時バインド禁止)
    dc->OMSetRenderTargets(1, noRtv, nullptr);
}

} // namespace mye
