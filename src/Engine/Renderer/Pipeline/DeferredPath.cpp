#include "Engine/Renderer/Pipeline/DeferredPath.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Diagnostics/Profiler.h"
#include "Engine/Renderer/Device/GpuBufferUtil.h" // M46a: バッファ生成ヘルパ (共通化)
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Device/ShadingModel.h" // IsForwardOnlyShadingModel
#include "Engine/Renderer/Mesh/MeshBind.h"
#include "Engine/Renderer/RayTracing/RtPasses.h" // M46b: RT デバッグ表示
#include "Engine/Renderer/RayTracing/RtTypes.h"  // M46h: 反射の roughness しきい値
#include "Engine/Renderer/Passes/SkyResolve.h"          // RT の空入力 (パノラマは IBL キューブで代用)
#include "Engine/Renderer/Shader/ShaderManager.h"
#include "Engine/Renderer/Shader/SurfaceDrawBind.h" // M79 sub-03
#include "Engine/Renderer/Shader/SurfaceProgram.h"
#include "Engine/Renderer/Shader/SurfaceShaderTypes.h"

using namespace DirectX;

namespace mye {
namespace {

// ForwardPath と同一レイアウト (forward_lit.hlsl を透明後段でそのまま使うため)
struct PerFrameCB {
    XMFLOAT4X4 viewProj;
    XMFLOAT3 cameraPos;
    int32_t lightCount;
    XMFLOAT3 ambient;
    float pad0;
    GpuLight lights[kMaxLights];
    XMFLOAT4X4 shadowVP;
    float shadowTexel;
    int32_t shadowEnabled;
    float pad1[2];
    // ---- フォグ (M29d、末尾 append)。透明後段の forward_lit が参照 ----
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
    XMFLOAT4X4 shadowVP12[2];
    float cascadeInfo[4]; // xyz = split far 境界 / w = カスケード数
    // ---- M43a: ハイトフォグ + 太陽インスキャッタ (末尾 append。既定 = 恒等) ----
    float fogHeightFalloff;
    float fogBaseHeight;
    float fogInscatterIntensity;
    float fogInscatterPower;
    XMFLOAT3 sunDirection;
    float fogPad2;
    XMFLOAT3 sunColor;
    float fogPad3;
    // ---- M54e: 局所ライトのシャドウアトラス (末尾 append)。透明後段の forward_lit が参照。
    //      ★ForwardPath.cpp の PerFrameCB と**同一の末尾**でなければならない ----
    int32_t shadowAtlasEnabled;
    float shadowAtlasTexel;
    float atlasPad[2];
    ShadowTileCB shadowTiles[kMaxShadowTiles];
    // ---- M57e: フロクセル (末尾 append)。透明後段の forward_lit が参照。
    //      形は RenderTypes.h の FroxelForwardCB 1 本きりで ForwardPath.cpp と共有する ----
    FroxelForwardCB froxel;
    // ---- M65e: 音響の残光 (末尾 append)。同上 — 形は AcousticCB 1 本きりで
    //      ForwardPath.cpp と共有する ----
    AcousticCB acoustic;
};

// PerObjectCB / MaterialCB は MeshBind.h (ForwardPath と共有する 1 本)

// deferred_light.hlsl の LightPass と同一レイアウト
struct LightPassCB {
    XMFLOAT3 ambient;
    int32_t lightCount;
    XMFLOAT4 clearColor;
    GpuLight lights[kMaxLights];
    XMFLOAT4X4 shadowVP;
    float shadowTexel;
    int32_t shadowEnabled;
    float pad1[2];
    XMFLOAT3 cameraPos;
    float pad2;
    // ---- フォグ (M29d、末尾 append) ----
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
    // ---- CSM (M38d、末尾 append) ----
    XMFLOAT4X4 shadowVP12[2];
    float cascadeInfo[4]; // xyz = split far 境界 / w = カスケード数
    // ---- SSAO (M38e、末尾 append) ----
    float screenSize[2];
    int32_t ssaoEnabled;
    float ssaoPad;
    // ---- M43a: ハイトフォグ + 太陽インスキャッタ (末尾 append。既定 = 恒等) ----
    float fogHeightFalloff;
    float fogBaseHeight;
    float fogInscatterIntensity;
    float fogInscatterPower;
    XMFLOAT3 sunDirection;
    float fogPad2;
    XMFLOAT3 sunColor;
    float fogPad3;
    // ---- M46f: RT GI 合成 (末尾 append。0 = 従来と完全に同一の式) ----
    int32_t rtGiEnabled;
    // ---- M46g: RT 影 (末尾 append。0 = 従来どおり CSM をサンプルする) ----
    int32_t rtShadowEnabled;
    // ---- M46h: RT 反射 (末尾 append。0 = スペキュラ環境項は従来どおり IBL のみ) ----
    int32_t rtReflEnabled;
    float rtReflFadeStart;
    float rtReflMaxRough;
    float rtPad[3];
    // ---- M54c: 局所ライトのシャドウアトラス (末尾 append。0 = 従来と完全に同一の式) ----
    int32_t shadowAtlasEnabled;
    float shadowAtlasTexel;
    float atlasPad[2];
    ShadowTileCB shadowTiles[kMaxShadowTiles];
    // ---- M56f: ローカル反射プローブ (末尾 append。count 0 = 従来と完全に同一の式) ----
    int32_t probeCount;
    float probeSpecMips;
    float probePad[2];
    ReflectionProbeGpu probes[kMaxReflectionProbes];
    // ---- M57d: フロクセル (末尾 append。0 = 従来と完全に同一の式) ----
    int32_t froxelEnabled;
    float froxelNearZ;
    float froxelFarZ;
    float froxelSlices;
    XMFLOAT4 froxelViewZRow; // dot(float4(posW,1), これ) = view 深度
    // ---- M65e: 音響の残光 (末尾 append。params.w = 0 で従来と完全に同一の式) ----
    AcousticCB acoustic;
};

// ssao.hlsl の SsaoCB と同一レイアウト
struct SsaoCB {
    XMFLOAT4X4 viewProj; // transpose(view*proj)
    XMFLOAT3 cameraPos;
    float radius;
    float noiseScale[2];
    float intensity;
    float bias;
};

// ssao_blur.hlsl の BlurCB と同一レイアウト
struct SsaoBlurCB {
    float texel[2];
    float pad[2];
};

// M55c: deferred_gbuffer{,_instanced,_skinned}.hlsl の VelocityParams (b4) と同一レイアウト。
// **b4 は GBuffer パス専用** — Forward 系の CB (b0-b3) を 1 バイトも触らずに済ませるための
// 割り切りで、代償は「非インスタンス描画 1 回につき CB 更新が 1 本増える」こと
struct VelocityCB {
    XMFLOAT4X4 prevViewProj; // transpose(前フレームの **非ジッタ** view*proj)
    XMFLOAT4X4 prevWorld;    // transpose(前フレームに実際に描いた world)
    float jitterNdc[2];
    int32_t valid; // 0 = 履歴なし → シェーダは velocity 0 を書く
    float pad;
};

// M56a: decal_project.hlsl の DecalParams (b0) と同一レイアウト。
// ★b0 を使えるのは、デカールパスの前後で b0 が必ず張り替わるから (前 = ジオメトリパスの
//   PerFrame、後 = SSAO / 光パス / 透明後段がそれぞれ自分の CB を張る)。
//   地形パス (M58c) が b4 へ逃げているのは「地形の後に透明後段が来る」ため
struct DecalCB {
    XMFLOAT4X4 viewProj;      // transpose(view*proj)。ジッタ込み
    XMFLOAT4X4 decalWorld;    // transpose(ローカル → ワールド)
    XMFLOAT4X4 decalInvWorld; // transpose(ワールド → ローカル)
    XMFLOAT4 color;           // rgb = リニア tint / a = 不透明度
    XMFLOAT4 uv;              // xy = スケール / zw = オフセット
    XMFLOAT4 proj;            // xyz = 投影方向 / w = 角度フェードの cos
    // ---- M56b (末尾 append)。既定 0 = 法線も roughness も書かない = 恒等 ----
    XMFLOAT4 axisX; // xyz = ローカル +X のワールド向き (正規化) / w = 法線の強さ
    XMFLOAT4 axisY; // xyz = ローカル +Y のワールド向き (正規化) / w = 上書き roughness
    XMFLOAT4 surf;  // x = 粗さの強さ / y = 法線マップ有無 (0/1) / zw = 予約
};

// debug_velocity.hlsl の VelocityDebugCB と同一レイアウト
struct VelocityDebugCB {
    float dstSize[2];
    float pxRange;
    float pad;
};

// M55c: velocity 可視化が色を振り切る速度 [px/frame]。
// 1.0 は「--render-demo の Spinner (30deg/s、半径 ~4、カメラ距離 ~18.6) の刃先が
// ちょうど 1 px/frame 動く」という実測から採った値 — つまりこのデモで刃だけが色付き、
// 静止した床/柱/背景は灰のまま、という絵になる。デバッグ表示専用 (絵には影響しない)
constexpr float kVelocityDebugPxRange = 1.0f;

// 定数バッファ生成 / CB 更新は GpuBufferUtil.h (M46a)
using namespace gpubuf;

} // namespace

bool DeferredPath::Init(GraphicsDevice& device, ShaderManager& shaders)
{
    ID3D11Device* dev = device.Device();

    gbufferShader_ = shaders.Load("deferred_gbuffer");
    lightShader_ = shaders.Load("deferred_light");
    // スキンメッシュ用の GBuffer シェーダをプリロード (BLENDINDICES 入力レイアウトもここで構築)
    gbufferSkinnedShader_ = shaders.Load("deferred_gbuffer_skinned");
    // インスタンシング (M38f)
    gbufferInstancedShader_ = shaders.Load("deferred_gbuffer_instanced");
    // スカイボックス (M29d)。失敗しても続行 (空が clearColor になるだけ)
    skybox_.Init(device, shaders);
    // 地形 (M58c)。失敗しても続行 (地形が描かれないだけ = 従来の絵)
    terrain_.Init(device, shaders);
    // 水面。失敗しても続行 (水面が描かれないだけ = 従来の絵)
    water_.Init(device, shaders);

    // M55c: velocity の可視化 (デバッグ表示。既定 off なので失敗しても描画は続く)
    velocityDebugShader_ = shaders.Load("debug_velocity");
    // M56a: デカール。失敗しても続行 (デカールが描かれないだけ = 従来の絵)
    decalShader_ = shaders.Load("decal_project");
    // M56c: HZB。CS も可視化シェーダも既定 off の経路では 1 度も使われないので、
    // 失敗しても続行する (HzbPass::Build が false を返して消費者が自然に無効化される)
    hzb_.Init(device, shaders);
    // GPU オクルージョン。失敗しても続行する (従来の描画に落ちるだけ)
    if (!occlusion_.Init(device, shaders)) {
        MYE_LOG_WARN("[occlusion] init failed - GPU occlusion culling is off");
    }
    gbufferTimer_.Init(device); // M90a: 失敗しても計測が 0 になるだけ
    hzbDebug_.Init(device, shaders); // 既定 off の可視化。失敗しても描画は続く
    // M56d: SSR。同じく既定 off なので失敗しても続行 (SsrPass::Render が false を返すだけ)
    ssr_.Init(device, shaders);
    // M79 sub-03: サーフェス失敗時のマゼンタ代替。ForwardPath と同じ LoadSurface 経路
    surfaceErrorId_ = shaders.LoadSurface("surface_error");

    if (!CreateConstant(dev, sizeof(PerFrameCB), perFrameCB_)
        || !CreateConstant(dev, sizeof(PerObjectCB), perObjectCB_)
        || !CreateConstant(dev, sizeof(MaterialCB), materialCB_)
        || !CreateConstant(dev, sizeof(LightPassCB), lightCB_)
        || !CreateConstant(dev, sizeof(VelocityCB), velocityCB_)           // M55c (b4)
        || !CreateConstant(dev, sizeof(VelocityDebugCB), velocityDebugCB_) // M55c
        || !CreateConstant(dev, sizeof(DecalCB), decalCB_)                 // M56a
        || !CreateConstant(dev, sizeof(XMFLOAT4X4) * kMaxBones, boneCB_)
        // M79 sub-03: サーフェスシェーダーの予約 CB (GBuffer の perFrameCB_ とは別バッファ)
        || !CreateConstant(dev, sizeof(MyEnginePerFrameCB), surfacePerFrameCB_)
        || !CreateConstant(dev, sizeof(MyEngineSurfaceFrameCB), surfaceFrameCB_)
        || !CreateConstant(dev, sizeof(MyEnginePerObjectCB), surfacePerObjectCB_)
        || !CreateConstant(dev, sizeof(MyEngineWaterCB), surfaceWaterCB_)) {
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

    // IBL 用の LINEAR/CLAMP サンプラ (光パス s0 / 透明後段 s2、M38c)
    D3D11_SAMPLER_DESC is = {};
    is.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    is.AddressU = is.AddressV = is.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    is.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(dev->CreateSamplerState(&is, iblSampler_.GetAddressOf()))) {
        return false;
    }

    // ---- SSAO (M38e) ----
    ssaoShader_ = shaders.Load("ssao");
    ssaoBlurShader_ = shaders.Load("ssao_blur");
    if (!CreateConstant(dev, sizeof(SsaoCB), ssaoCB_) || !CreateConstant(dev, sizeof(SsaoBlurCB), ssaoBlurCB_)) {
        return false;
    }
    D3D11_SAMPLER_DESC ps = {};
    ps.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    ps.AddressU = ps.AddressV = ps.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    ps.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(dev->CreateSamplerState(&ps, pointClamp_.GetAddressOf()))) {
        return false;
    }
    ps.AddressU = ps.AddressV = ps.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    if (FAILED(dev->CreateSamplerState(&ps, pointWrap_.GetAddressOf()))) {
        return false;
    }
    {
        // 4x4 ランダム回転ノイズ (固定テーブル = 再現的。xy に単位ベクトル、z=0)
        constexpr float kAngles[16] = { 0.13f, 2.71f, 5.02f, 1.37f, 3.88f, 0.94f, 5.71f, 2.15f,
                                        4.42f, 1.83f, 0.55f, 3.27f, 5.44f, 2.93f, 1.11f, 4.05f };
        uint8_t pixels[16 * 4];
        for (int i = 0; i < 16; ++i) {
            const float x = std::cos(kAngles[i]) * 0.5f + 0.5f;
            const float y = std::sin(kAngles[i]) * 0.5f + 0.5f;
            pixels[i * 4 + 0] = static_cast<uint8_t>(x * 255.0f);
            pixels[i * 4 + 1] = static_cast<uint8_t>(y * 255.0f);
            pixels[i * 4 + 2] = 128; // z=0
            pixels[i * 4 + 3] = 255;
        }
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = 4;
        td.Height = 4;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc = { 1, 0 };
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA sd2 = {};
        sd2.pSysMem = pixels;
        sd2.SysMemPitch = 16;
        if (FAILED(dev->CreateTexture2D(&td, &sd2, noiseTex_.GetAddressOf()))
            || FAILED(dev->CreateShaderResourceView(noiseTex_.Get(), nullptr,
                                                    noiseSrv_.GetAddressOf()))) {
            return false;
        }
    }

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_BACK;
    rd.DepthClipEnable = TRUE;
    if (FAILED(dev->CreateRasterizerState(&rd, rasterizer_.GetAddressOf()))) {
        return false;
    }
    // M79 sub-06: doubleSided なサーフェス用 (Solid のまま Cull だけ外す)
    rd.CullMode = D3D11_CULL_NONE;
    if (FAILED(dev->CreateRasterizerState(&rd, rasterizerCullNone_.GetAddressOf()))) {
        return false;
    }
    // SceneView Wireframe (M40b)。CULL_NONE = 裏面の線も見せる (GBuffer パスのみ使用 —
    // フルスクリーン解決系は常に solid)
    rd.FillMode = D3D11_FILL_WIREFRAME;
    rd.CullMode = D3D11_CULL_NONE;
    if (FAILED(dev->CreateRasterizerState(&rd, rasterizerWire_.GetAddressOf()))) {
        return false;
    }
    // M56a: デカールの投影ボックス。**表面ではなく裏面を描く** — 表面 (CULL_BACK) だと
    // カメラが箱の中に入った瞬間にデカールが丸ごと消える。深度テストは切ってあるので
    // 「箱が壁の裏に完全に隠れている」場合もラスタライズはされるが、受け面のワールド座標が
    // 箱の外に出るので PS 側の OBB 判定で必ず捨てられる。
    // DepthClipEnable=FALSE は「箱が near/far を跨いだときに面が欠ける」対策
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_FRONT;
    rd.DepthClipEnable = FALSE;
    if (FAILED(dev->CreateRasterizerState(&rd, rasterizerDecal_.GetAddressOf()))) {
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
    dd.DepthEnable = FALSE;
    if (FAILED(dev->CreateDepthStencilState(&dd, depthDisabled_.GetAddressOf()))) {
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

    // ---- M56b: デカール専用ブレンド (MRT ごとに別設定) ----
    // ★**IndependentBlendEnable がこのブレンドの肝**。3 枚を 1 draw で書くのに、
    //   ・RT1 (法線) は「デカールの法線へどれだけ寄せるか」= SV_Target1.a
    //   ・RT3 (material) は「roughness をどれだけ上書きするか」= SV_Target3.a
    //   と **別々の係数**が要る。D3D11 は独立ブレンドのとき RT n の SRC_ALPHA を
    //   「RT n 向けの PS 出力のアルファ」から取るので、強度をそのままそこへ載せれば
    //   「強度 0 → src*0 + dst*1 = dst を厳密に維持」がハードウェア側の性質になる。
    //   シェーダに「書かない」分岐を持たせるより強い (分岐は書き忘れると壊れる)。
    // ★**RT3 の書込マスクは GREEN だけ**。metallic (r) / emissive (b) をデカールが
    //   触ると「色を貼っただけなのに金属になる」が静かに起きる。
    // ★RT1 は RGB のみ (R10G10B10A2 の 2bit アルファは誰も読まない。
    //   ここを書くと 2bit へ丸められた値が入るだけで害しかない)。
    // ★RT2 (ワールド座標) と RT4 (画面速度 = TAA の入力) は BlendEnable=FALSE +
    //   マスク 0。そもそも RTV も張らないし PS も SV_Target2/4 を持たないが、
    //   3 重に塞いでおく (ここが緩むと TAA の履歴 UV が壊れる = 気付きにくい)
    D3D11_BLEND_DESC dbd = {};
    dbd.IndependentBlendEnable = TRUE;
    for (int rt = 0; rt < 5; ++rt) {
        dbd.RenderTarget[rt].BlendEnable = FALSE;
        dbd.RenderTarget[rt].RenderTargetWriteMask = 0;
    }
    auto setAlphaBlend = [&](int rt, UINT8 mask) {
        dbd.RenderTarget[rt].BlendEnable = TRUE;
        dbd.RenderTarget[rt].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        dbd.RenderTarget[rt].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        dbd.RenderTarget[rt].BlendOp = D3D11_BLEND_OP_ADD;
        dbd.RenderTarget[rt].SrcBlendAlpha = D3D11_BLEND_ONE;
        dbd.RenderTarget[rt].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        dbd.RenderTarget[rt].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        dbd.RenderTarget[rt].RenderTargetWriteMask = mask;
    };
    setAlphaBlend(0, D3D11_COLOR_WRITE_ENABLE_ALL); // albedo (a = ジオメトリ有りマークを維持)
    setAlphaBlend(1, D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN
                         | D3D11_COLOR_WRITE_ENABLE_BLUE); // 法線
    setAlphaBlend(3, D3D11_COLOR_WRITE_ENABLE_GREEN);       // roughness だけ
    if (FAILED(dev->CreateBlendState(&dbd, blendDecal_.GetAddressOf()))) {
        return false;
    }
    return true;
}

void DeferredPath::Shutdown()
{
    gbAlbedo_.Release();
    gbNormal_.Release();
    gbPosition_.Release();
    gbMaterial_.Release();
    gbVelocity_.Release(); // M55c
    perFrameCB_.Reset();
    perObjectCB_.Reset();
    materialCB_.Reset();
    lightCB_.Reset();
    boneCB_.Reset();
    sampler_.Reset();
    shadowSampler_.Reset();
    iblSampler_.Reset();
    rasterizer_.Reset();
    rasterizerWire_.Reset();
    rasterizerCullNone_.Reset();
    depthOpaque_.Reset();
    depthDisabled_.Reset();
    depthTransparent_.Reset();
    blendOpaque_.Reset();
    blendAlpha_.Reset();
    // SSAO (M38e)
    ssaoRaw_.Release();
    ssaoBlur_.Release();
    ssaoCB_.Reset();
    ssaoBlurCB_.Reset();
    pointClamp_.Reset();
    pointWrap_.Reset();
    noiseTex_.Reset();
    noiseSrv_.Reset();
    // インスタンシング (M38f)
    instanceBuf_.Reset();
    // M55c: velocity
    prevInstanceBuf_.Reset();
    velocityCB_.Reset();
    velocityDebugCB_.Reset();
    // M56a: デカール
    decalCB_.Reset();
    rasterizerDecal_.Reset();
    // M56b
    blendDecal_.Reset();
    gbNormalCopy_.Reset();
    gbNormalCopySrv_.Reset();
    normalCopyW_ = 0;
    normalCopyH_ = 0;
    // M56c: HZB
    hzb_.Shutdown();
    occlusion_.Shutdown();
    gbufferTimer_.Release();
    hzbDebug_.Shutdown();
    ssr_.Shutdown(); // M56d
    skybox_.Shutdown();
    terrain_.Shutdown(); // M58c
    water_.Shutdown();
    // M79 sub-03
    surfacePerFrameCB_.Reset();
    surfaceFrameCB_.Reset();
    surfacePerObjectCB_.Reset();
    surfaceWaterCB_.Reset();
    skinnedSurfaceWarned_.clear();
}

// M56b: 受け面の法線 (RT1) を読みながら RT1 へ書くための読み取り用コピー。
// **フォーマットとサイズは gbNormal_ から取る** — CopyResource は寸法・フォーマットが
// 完全一致でないと黙って何もしないので、ここで数値を二重管理しない
bool DeferredPath::EnsureNormalCopy(GraphicsDevice& device)
{
    if (gbNormal_.SRV() == nullptr) {
        return false;
    }
    Microsoft::WRL::ComPtr<ID3D11Resource> res;
    gbNormal_.SRV()->GetResource(res.GetAddressOf());
    Microsoft::WRL::ComPtr<ID3D11Texture2D> srcTex;
    if (FAILED(res.As(&srcTex))) {
        return false;
    }
    D3D11_TEXTURE2D_DESC td = {};
    srcTex->GetDesc(&td);
    if (td.Width == 0 || td.Height == 0) {
        return false;
    }
    if (gbNormalCopySrv_ && normalCopyW_ == static_cast<int>(td.Width)
        && normalCopyH_ == static_cast<int>(td.Height)) {
        return true;
    }
    gbNormalCopy_.Reset();
    gbNormalCopySrv_.Reset();
    normalCopyW_ = 0;
    normalCopyH_ = 0;
    td.MipLevels = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE; // RTV は要らない (読むだけ)
    td.CPUAccessFlags = 0;
    td.MiscFlags = 0;
    ID3D11Device* dev = device.Device();
    if (FAILED(dev->CreateTexture2D(&td, nullptr, gbNormalCopy_.GetAddressOf()))
        || FAILED(dev->CreateShaderResourceView(gbNormalCopy_.Get(), nullptr,
                                                gbNormalCopySrv_.GetAddressOf()))) {
        gbNormalCopy_.Reset();
        gbNormalCopySrv_.Reset();
        return false;
    }
    normalCopyW_ = static_cast<int>(td.Width);
    normalCopyH_ = static_cast<int>(td.Height);
    return true;
}

// ---- M56a/M56b: デカール (投影ボックス。albedo + 法線 + roughness) ----
void DeferredPath::RenderDecals(GraphicsDevice& device, ShaderManager& shaders,
                                const RenderView& view, RenderResources& resources,
                                const XMFLOAT4X4& viewProjT)
{
    // デカール 0 個なら 1 命令も発行しない。**これが「デカールを置いていない golden は
    // 1 バイトも動かない」という受け入れ基準の根拠**なので、この早期 return より前に
    // 状態を触る行を足さないこと
    if (view.decals == nullptr || view.decals->items.empty()) {
        return;
    }
    ShaderProgram* prog = shaders.Get(decalShader_);
    if (!prog || !prog->valid) {
        return;
    }
    ID3D11DeviceContext* dc = device.Context();

    // M56b: このフレームに 1 枚でも法線 / roughness を書くデカールが居るか。
    // 居なければ M56a と 1 命令も違わない経路 (RT0 だけ / コピー無し) に落ちる
    bool writesSurface = false;
    for (const DecalRenderItem& d : view.decals->items) {
        writesSurface = writesSurface || DecalWritesSurface(d);
    }

    // ★**GBuffer の RT は「書くものだけ」張り直す。** 張るのは RT0 (albedo) と、
    //   法線 / roughness を書くフレームだけ RT1 (法線) と RT3 (material)。
    //     ・ワールド座標 (RT2) は**この場で SRV として読む**ので、そもそも RTV に
    //       残したままには出来ない (同一リソースの読み書き二重バインド)。
    //     ・書かない RT は書込マスク 0 で塞ぐより **bind しない方が強い**。
    //     **RT2 (SSAO / RT / SSR の入力) と RT4 (TAA の入力) は nullptr のまま据え置き**
    //     (RT4 を 1 バイトでも書くと TAA の履歴 UV が壊れる)。
    // ★法線 (RT1) は角度フェードのために**読みながら書く**ので、RTV に張る前に
    //   コピーを取って SRV 側はコピーを見る。順序が命 — RTV を外してからでないと
    //   CopyResource は「まだ RTV に bind されているリソース」に当たる
    dc->OMSetRenderTargets(0, nullptr, nullptr);
    ID3D11ShaderResourceView* normalSrv = gbNormal_.SRV();
    if (writesSurface && EnsureNormalCopy(device)) {
        Microsoft::WRL::ComPtr<ID3D11Resource> src;
        gbNormal_.SRV()->GetResource(src.GetAddressOf());
        dc->CopyResource(gbNormalCopy_.Get(), src.Get());
        normalSrv = gbNormalCopySrv_.Get();
    } else {
        writesSurface = false; // コピーが作れなかった = 法線を読めない → albedo だけに縮退
    }
    ID3D11RenderTargetView* rtv[4] = { gbAlbedo_.RTV(), nullptr, nullptr, nullptr };
    if (writesSurface) {
        rtv[1] = gbNormal_.RTV();
        rtv[3] = gbMaterial_.RTV();
    }
    // 深度は外す (深度テストは使わない)
    dc->OMSetRenderTargets(writesSurface ? 4 : 1, rtv, nullptr);

    ID3D11Buffer* cb[1] = { decalCB_.Get() };
    dc->VSSetConstantBuffers(0, 1, cb);
    dc->PSSetConstantBuffers(0, 1, cb);
    // s0 = LINEAR/CLAMP (光パスの IBL 用サンプラを流用 = サンプラは 1 つも増やさない)。
    // CLAMP なのはデカールの縁で反対側の画素がにじまないようにするため
    ID3D11SamplerState* samp[1] = { iblSampler_.Get() };
    dc->PSSetSamplers(0, 1, samp);
    dc->IASetInputLayout(nullptr); // 頂点は SV_VertexID から組む (VB / IB を持たない)
    dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    dc->VSSetShader(prog->vs.Get(), nullptr, 0);
    dc->PSSetShader(prog->ps.Get(), nullptr, 0);
    dc->RSSetState(rasterizerDecal_.Get());
    dc->OMSetDepthStencilState(depthDisabled_.Get(), 0);
    // M56b: MRT ごとに書込マスクとブレンド係数が違う専用ステート (Init のコメント参照)。
    // RT1 / RT3 を張らないフレームでも RT0 の設定は blendAlpha_ と同一なので絵は変わらない
    dc->OMSetBlendState(blendDecal_.Get(), nullptr, 0xFFFFFFFFu);

    uint64_t boundTexture = 0;
    uint64_t boundNormalTex = 0;
    for (const DecalRenderItem& d : view.decals->items) {
        const AssetID texId = d.texture.IsNull() ? resources.textures.White() : d.texture;
        // 法線マップ非対応 / 未指定は白 1x1 を張っておく (シェーダは gDecalSurf.y で
        // サンプルするかを決めるので、中身は読まれない。null SRV を残さないためだけ)
        const bool hasNormalTex = writesSurface && !d.normalTexture.IsNull();
        const AssetID nrmId = hasNormalTex ? d.normalTexture : resources.textures.White();
        if (texId.value != boundTexture || nrmId.value != boundNormalTex) {
            Texture* tex = resources.textures.Get(texId);
            Texture* nrm = resources.textures.Get(nrmId);
            // t0 = ワールド座標 / t1 = 受け面の法線 (コピー) / t2 = デカール画像 /
            // t3 = デカールの法線マップ。t0/t1 は毎回同じだが、テクスチャが変わるたびに
            // 4 本まとめて張り直す方が「後から t2 だけ張って t0/t1 を張り忘れる」事故が起きない
            ID3D11ShaderResourceView* srvs[4] = { gbPosition_.SRV(), normalSrv,
                                                  tex ? tex->srv.Get() : nullptr,
                                                  nrm ? nrm->srv.Get() : nullptr };
            dc->PSSetShaderResources(0, 4, srvs);
            boundTexture = texId.value;
            boundNormalTex = nrmId.value;
        }
        DecalCB dc0 = {};
        dc0.viewProj = viewProjT;
        XMStoreFloat4x4(&dc0.decalWorld, XMMatrixTranspose(XMLoadFloat4x4(&d.world)));
        XMStoreFloat4x4(&dc0.decalInvWorld, XMMatrixTranspose(XMLoadFloat4x4(&d.invWorld)));
        dc0.color = { d.color.x, d.color.y, d.color.z, d.opacity };
        dc0.uv = { d.uvScale[0], d.uvScale[1], d.uvOffset[0], d.uvOffset[1] };
        dc0.proj = { d.projDir.x, d.projDir.y, d.projDir.z, d.angleFadeCos };
        // M56b: RT1 / RT3 を張っていないフレームは強度を 0 に潰す。
        // **張っていない RT へ書いても捨てられるだけ**だが、CB を見たときに
        // 「効いていない値が入っている」状態を残さない (デバッグの誤読を減らす)
        dc0.axisX = { d.axisX.x, d.axisX.y, d.axisX.z, writesSurface ? d.normalStrength : 0.0f };
        dc0.axisY = { d.axisY.x, d.axisY.y, d.axisY.z, d.roughness };
        dc0.surf = { writesSurface ? d.roughnessStrength : 0.0f, hasNormalTex ? 1.0f : 0.0f,
                     0.0f, 0.0f };
        UploadCB(dc, decalCB_.Get(), dc0);
        dc->Draw(36, 0); // 立方体 12 三角形
        prof::AddDraw(12);
    }

    // GBuffer を SRV で読んだまま残さない。加えて **ラスタライザを必ず戻す** —
    // rasterizerDecal_ は CULL_FRONT なので、後段のフルスクリーン三角形が
    // 丸ごと裏面として消える (SSAO を off にした経路で最初に踏む)
    ID3D11ShaderResourceView* nullSrvs[4] = {};
    dc->PSSetShaderResources(0, 4, nullSrvs);
    // ★M56b: **RTV も明示的に外す**。RT1 (法線) / RT3 (material) を RTV に残したまま
    //   後段 (SSAO / 光パス) が同じリソースを SRV で読むと、ドライバが暗黙に片方を
    //   外して「AO だけが真っ黒」のような読みにくい壊れ方をする
    dc->OMSetRenderTargets(0, nullptr, nullptr);
    dc->RSSetState(rasterizer_.Get());
    dc->OMSetBlendState(blendOpaque_.Get(), nullptr, 0xFFFFFFFFu);
}

// Render の段をまたぐ 1 フレームぶんの値。段の関数が上から順に埋め、後の段が読む
struct DeferredPath::DeferredFrame {
    ID3D11DeviceContext* dc = nullptr;
    D3D11_VIEWPORT vp = {};
    ShaderProgram* gbProg = nullptr;
    ShaderProgram* gbSkinnedProg = nullptr; // スキンメッシュ用 (M18)
    ShaderProgram* lightProg = nullptr;
    const SceneLightData* lights = nullptr; // Render に渡されたライト (RT が読む)
    // ---- 1) ジオメトリパスで決まる ----
    bool unlit = false;                     // SceneView 表示モード (M40b)
    bool wire = false;
    SceneLightData unlitLights;             // Unlit のときの白定数ライト
    const SceneLightData* L = nullptr;      // 光パスと透明後段が使うライト (Unlit なら unlitLights)
    PerFrameCB pf = {};                     // b0。透明後段の forward_lit も読む
    VelocityCB vel = {};                    // b4 (M55c)
    bool froxelBound = false;               // M57e: 光パスと透明後段で**同じ変数**を使う
    bool acousticBound = false;             // M65e: 同上
    // M79 sub-03: GBuffer から除外した不透明サーフェスの queue.opaque 添字。
    // RenderGeometry が集め、RenderSurfaceForward (2.65) がここから読んで描く
    std::vector<size_t> surfaceOpaqueIdx;
    // Forward 専用シェーディングモデル (ShadingModel.h) の不透明アイテムの queue.opaque 添字。
    // RenderGeometry が集め、RenderForwardOnlyOpaque (2.66) が forward_lit で描く
    std::vector<size_t> forwardOnlyOpaqueIdx;
    // ---- 1.5) - 1.7) で決まる ----
    bool ssaoOn = false;
    bool ssrWanted = false;
    bool hzbBuilt = false;
    bool occlusionRan = false; // このフレームの max-Z ピラミッドが新しい (--hzb-debug-max の前提)
    bool rtAvailable = false;
    RtFrameInputs rtIn;
    RtGiResult rtGi;
    RtReflResult rtRefl;
    ID3D11ShaderResourceView* rtShadowSrv = nullptr;
    bool rtGiBound = false;
    bool rtShadowBound = false;
    bool rtReflBound = false;
    // ---- 2) ライティングパスで決まる ----
    const ReflectionProbeSet* probeSet = nullptr; // M56f: 光パスと SSR が同じ束を使う
};

void DeferredPath::Render(GraphicsDevice& device, const RenderView& view, const RenderQueue& queue,
                          const SceneLightData& lights, RenderResources& resources,
                          ShaderManager& shaders)
{
    DeferredFrame f;
    f.gbProg = shaders.Get(gbufferShader_);
    f.lightProg = shaders.Get(lightShader_);
    if (!f.gbProg || !f.gbProg->valid || !f.lightProg || !f.lightProg->valid) {
        return;
    }
    f.gbSkinnedProg = shaders.Get(gbufferSkinnedShader_); // スキンメッシュ用 (M18)
    f.dc = device.Context();
    f.lights = &lights;

    // GBuffer をビューサイズに追従 (パス所有 RT のみ再生成 — spec 7.4 と同じ精神)
    gbAlbedo_.Resize(device, view.width, view.height, DXGI_FORMAT_R8G8B8A8_UNORM, false);
    gbNormal_.Resize(device, view.width, view.height, DXGI_FORMAT_R10G10B10A2_UNORM, false);
    gbPosition_.Resize(device, view.width, view.height, DXGI_FORMAT_R16G16B16A16_FLOAT, false);
    gbMaterial_.Resize(device, view.width, view.height, DXGI_FORMAT_R8G8B8A8_UNORM, false);
    // M55c: 画面速度 (RT4)。UV 変位は ±1 に収まる小さな符号付き量なので R16G16_FLOAT で足りる
    gbVelocity_.Resize(device, view.width, view.height, DXGI_FORMAT_R16G16_FLOAT, false);
    if (!gbAlbedo_.IsValid() || !gbNormal_.IsValid() || !gbPosition_.IsValid()
        || !gbMaterial_.IsValid() || !gbVelocity_.IsValid()) {
        return;
    }

    f.vp.Width = static_cast<float>(view.width);
    f.vp.Height = static_cast<float>(view.height);
    f.vp.MaxDepth = 1.0f;

    // ★呼ぶ順 = D3D へ命令を積む順。後の段は前の段が張った RTV / サンプラ / SRV を前提にしている所があるので入れ替えない
    gbufferTimer_.Begin(device);
    const auto geometryCpuStart = std::chrono::steady_clock::now();
    RenderGeometry(device, view, queue, resources, shaders, f); // 1) + 1.1)
    gbufferCpu_.Add(std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - geometryCpuStart).count());
    gbufferTimer_.End(device);
    if (view.occlusionEnabled != 0) {
        // GPU が数えた値 (2 フレーム遅れ)。統計専用で、描画の判断には使わない
        occlusion_.PollStats(device, view.viewKey, view.occlusionStatsWait != 0);
        occlusion_.PublishStats(view.viewKey);
    }

    // ---- 1.2) デカール (M56a/M56b): ジオメトリパス (地形込み) の直後・SSAO の前。
    //      「もう GBuffer に書かれた面」の albedo / 法線 / roughness を投影ボックスで
    //      上描きするので、
    //      **地形の後**でなければ地形に貼れない。SSAO / RT / 光パスの**前**でなければ
    //      デカールの色がライティングにも AO にも乗らない。
    //      Wireframe (M40b) では線の画素しか GBuffer に無く投影しても意味が無いので飛ばす ----
    if (!f.wire) {
        RenderDecals(device, shaders, view, resources, f.pf.viewProj);
    }

    RenderSsao(device, view, shaders, f);                   // 1.5)
    BuildHzb(device, view, shaders, f);                     // 1.6)
    RenderRayTracing(device, view, shaders, f);             // 1.7)
    RenderLighting(view, f);                                // 2)
    RenderSky(device, view, shaders, f);                    // 2.5)
    RenderSsr(device, view, shaders, f);                    // 2.6)
    RenderSurfaceForward(device, view, queue, resources, shaders, f); // 2.65) M79 sub-03
    // 2.66) Forward 専用シェーディングモデルの不透明。**水面より前** — 水面は深度を書かないので、
    //       後に描くと水面の下にある物体が水面の上へ上描きされる
    RenderForwardOnlyOpaque(view, queue, resources, shaders, f);
    water_.Render(device, shaders, view, resources, perFrameCB_.Get(),
                  f.rtReflBound ? f.rtRefl.filtered : nullptr); // 2.7) 水面 (perFrameCB と RT反射テクスチャを渡す)
    RenderTransparent(device, view, queue, resources, shaders, f);  // 3)
    RenderDebugViews(device, view, shaders, f);             // 4) - 6)

    // ---- M57e: t1-t8 を剥がす。**t7 (フロクセル積分結果) を残してはいけない** ----
    // 光パスの nullSrvs[17] より後にスカイ (t7) と透明後段 (t1-t9) が張り直しているので、
    // ここで剥がさないと次フレームの積分パスが同じテクスチャを UAV に取った瞬間に
    // D3D が片方を黙って外す (光パスの t15 と同じ罠)。
    // ★t8 (残光) も剥がす本数に入れること。本数を減らすと t8 が張られたまま次フレームへ
    //   生き残る = 張り忘れではなく剥がし忘れが実害を出す。
    //   t9 (見通しビット) はここでは剥がしていない — SRV 専用のテクスチャで UAV と衝突しないため
    ID3D11ShaderResourceView* fwdNull[8] = {};
    f.dc->PSSetShaderResources(1, 8, fwdNull);
}

// 1) + 1.1) ジオメトリパス: GBuffer 5 本と深度へ不透明 (インスタンス run / スキン) と地形を書く。
// 透明後段の forward_lit も読むフレーム定数 (pf) と、velocity 用 CB (b4) はここで組んで張る
void DeferredPath::RenderGeometry(GraphicsDevice& device, const RenderView& view, const RenderQueue& queue,
                                  RenderResources& resources, ShaderManager& shaders, DeferredFrame& f)
{
    ID3D11DeviceContext* dc = f.dc;
    ShaderProgram* gbProg = f.gbProg;
    ShaderProgram* gbSkinnedProg = f.gbSkinnedProg;
    const D3D11_VIEWPORT& vp = f.vp;

    // M55c: MRT は 5 本 (RT4 = velocity)。blendOpaque_ は IndependentBlendEnable=FALSE なので
    // RT0 の設定 (ブレンド無効・全チャンネル書込) がそのまま 5 本すべてに適用される
    ID3D11RenderTargetView* gbufs[5] = { gbAlbedo_.RTV(), gbNormal_.RTV(), gbPosition_.RTV(),
                                         gbMaterial_.RTV(), gbVelocity_.RTV() };
    dc->OMSetRenderTargets(5, gbufs, view.dsv);
    dc->RSSetViewports(1, &vp);
    const float zero[4] = { 0, 0, 0, 0 };
    dc->ClearRenderTargetView(gbAlbedo_.RTV(), zero);
    dc->ClearRenderTargetView(gbNormal_.RTV(), zero);
    dc->ClearRenderTargetView(gbPosition_.RTV(), zero);
    dc->ClearRenderTargetView(gbMaterial_.RTV(), zero);
    dc->ClearRenderTargetView(gbVelocity_.RTV(), zero); // 背景 = 速度 0
    if (view.dsv) {
        dc->ClearDepthStencilView(view.dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
    }

    // SceneView 表示モード (M40b): Unlit/Wireframe はライト白差替 + 影/IBL/SSAO/フォグ無効
    f.unlit = view.debugViewMode != 0;
    f.wire = view.debugViewMode == 2;
    f.unlitLights.ambient = { 1.0f, 1.0f, 1.0f };
    f.unlitLights.count = 0;
    f.L = f.unlit ? &f.unlitLights : f.lights;
    const bool unlit = f.unlit;
    const bool wire = f.wire;
    const SceneLightData& L = *f.L;

    PerFrameCB& pf = f.pf;
    const XMMATRIX v = XMLoadFloat4x4(&view.view);
    const XMMATRIX p = XMLoadFloat4x4(&view.proj);
    XMStoreFloat4x4(&pf.viewProj, XMMatrixTranspose(XMMatrixMultiply(v, p)));
    pf.cameraPos = view.cameraPos;
    pf.lightCount = L.count;
    pf.ambient = L.ambient;
    memcpy(pf.lights, L.lights, sizeof(pf.lights));
    pf.shadowVP = view.lightViewProj[0]; // 透明後段の forward_lit 用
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
    // IBL (M38c): 透明後段の forward_lit / 光パスの deferred_light が参照
    const bool ibl = !unlit && view.iblIrradiance != nullptr && view.iblPrefiltered != nullptr
        && view.iblBrdfLut != nullptr;
    pf.iblEnabled = ibl ? 1 : 0;
    pf.iblSpecMips = view.iblSpecMips;
    // M54e: 透明後段 (forward_lit) 用の局所シャドウアトラス。判定式は光パスの
    // lp.shadowAtlasEnabled と同一 — 不透明と透明で影の有無が食い違わないようにする
    pf.shadowAtlasEnabled =
        (!unlit && view.shadowAtlasSRV != nullptr && view.shadowTileCount > 0) ? 1 : 0;
    pf.shadowAtlasTexel = view.shadowAtlasTexel;
    FillShadowTilesCB(view, pf.shadowTiles);
    // M57e: 透明後段 (forward_lit) のフロクセル。判定は光パスと**同じ FroxelIsBound** —
    // 不透明と透明で霧の有無が食い違うと、ガラス越しの絵だけ霧が抜ける
    f.froxelBound = FroxelIsBound(view);
    pf.froxel = MakeFroxelForwardCB(view, f.froxelBound);
    // M65e: 残光も同じ理屈で、判定は光パスと**同じ AcousticIsBound**。
    // 不透明と透明で残光の有無が食い違うと、ガラス越しの壁だけ音の光が消える
    f.acousticBound = AcousticIsBound(view);
    pf.acoustic = MakeAcousticCB(view, f.acousticBound);
    UploadCB(dc, perFrameCB_.Get(), pf);

    ID3D11Buffer* cbs[2] = { perFrameCB_.Get(), perObjectCB_.Get() };
    dc->VSSetConstantBuffers(0, 2, cbs);
    dc->PSSetConstantBuffers(0, 2, cbs);
    ID3D11Buffer* matCbs[1] = { materialCB_.Get() };
    dc->PSSetConstantBuffers(2, 1, matCbs);
    // ---- M55c: velocity 用 CB (b4)。VS が prevWorld/prevViewProj を、PS が jitter/valid を読む ----
    // prevViewProj は **非ジッタ** (RenderSystem が projNoJitter で保存している)。
    // 履歴が無いフレームは valid=0 → シェーダは velocity 0 を書く (行列は使われないが、
    // 未初期化を渡さないよう今フレームの非ジッタ VP で埋めておく)
    VelocityCB& vel = f.vel;
    if (view.prevViewProjValid != 0) {
        XMStoreFloat4x4(&vel.prevViewProj, XMMatrixTranspose(XMLoadFloat4x4(&view.prevViewProj)));
        vel.valid = 1;
    } else {
        const XMMATRIX nj = v * XMLoadFloat4x4(&view.projNoJitter);
        XMStoreFloat4x4(&vel.prevViewProj, XMMatrixTranspose(nj));
        vel.valid = 0;
    }
    XMStoreFloat4x4(&vel.prevWorld, XMMatrixIdentity()); // 非インスタンス描画が毎回上書きする
    vel.jitterNdc[0] = view.jitterNdc[0];
    vel.jitterNdc[1] = view.jitterNdc[1];
    UploadCB(dc, velocityCB_.Get(), vel);
    ID3D11Buffer* velCbs[1] = { velocityCB_.Get() };
    dc->VSSetConstantBuffers(4, 1, velCbs);
    dc->PSSetConstantBuffers(4, 1, velCbs);
    ID3D11SamplerState* samplers[3] = { sampler_.Get(), shadowSampler_.Get(), iblSampler_.Get() };
    dc->PSSetSamplers(0, 3, samplers);
    dc->RSSetState(wire ? rasterizerWire_.Get() : rasterizer_.Get()); // M40b
    dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    dc->OMSetDepthStencilState(depthOpaque_.Get(), 0);
    dc->OMSetBlendState(blendOpaque_.Get(), nullptr, 0xFFFFFFFFu);

    dc->IASetInputLayout(gbProg->inputLayout.Get());
    dc->VSSetShader(gbProg->vs.Get(), nullptr, 0);
    dc->PSSetShader(gbProg->ps.Get(), nullptr, 0);

    // インスタンス run 検出 (M38f): 非スキン opaque の同一 (material,mesh) 連続 run。
    // GBuffer は全マテリアルが同一シェーダなので Forward と違いシェーダ一致判定は不要
    runs_.clear();
    worlds_.clear();
    ShaderProgram* gbInstProg = shaders.Get(gbufferInstancedShader_);
    if (view.instancingEnabled != 0 && gbInstProg && gbInstProg->valid) {
        canInstance_.resize(queue.opaque.size());
        for (size_t i = 0; i < queue.opaque.size(); ++i) {
            const RenderItem& it = queue.opaque[i];
            canInstance_[i] = (it.bones == nullptr && resources.materials.Get(it.material)
                               && resources.meshes.GetDrawable(it.mesh))
                ? 1
                : 0;
            // M79 sub-03: サーフェスマテリアルは GBuffer 不参加 (下のループで除外) なので
            // インスタンス run にも入れない
            if (canInstance_[i]) {
                SurfaceMaterialState* s = resources.materials.GetOrBuildSurfaceState(
                    it.material, shaders, resources.textures, device);
                if (s && s->isSurfaceShader) {
                    canInstance_[i] = 0;
                }
            }
        }
        BuildInstanceRuns(queue.opaque, canInstance_, runs_, worlds_);
        // M55c: 前フレーム world を worlds_ と同じ並びで積む。BuildInstanceRuns は
        // Forward/Shadow も呼ぶ共有関数なので触らず、runs_ から組み直す (並びは定義上一致)
        prevWorlds_.clear();
        prevWorlds_.reserve(worlds_.size());
        for (const MeshInstanceRun& r : runs_) {
            for (uint32_t k = 0; k < r.count; ++k) {
                prevWorlds_.push_back(queue.opaque[r.first + k].prevWorld);
            }
        }
        if (!worlds_.empty() && instanceBuf_.Upload(device, worlds_)
            && prevInstanceBuf_.Upload(device, prevWorlds_)) {
            ID3D11ShaderResourceView* isrvs[2] = { instanceBuf_.SRV(), prevInstanceBuf_.SRV() };
            dc->VSSetShaderResources(0, 2, isrvs);
        } else {
            runs_.clear();
        }
    }

    // ---- 描画コマンドの計画 ----
    // queue.opaque を上から見て、実際に描く単位 (インスタンス run か単発) に畳む。
    // 従来の描画と GPU オクルージョンの 2 フェーズが同じ列を使うので、スキップ規則はここ 1 箇所
    gbCmds_.clear();
    {
        size_t nextRun = 0;
        for (size_t idx = 0; idx < queue.opaque.size(); ++idx) {
            const RenderItem& item = queue.opaque[idx];
            Material* mat = resources.materials.Get(item.material);
            Mesh* mesh = resources.meshes.GetDrawable(item.mesh);
            if (!mat || !mesh) {
                continue;
            }
            // M79 sub-03: shader が "*.surface" のマテリアルは GBuffer に描かず、
            // 光パス後の専用段 (RenderSurfaceForward) が速度エントリで深度・色・velocity を描く。
            // スキン+サーフェスは初版未対応 (spec §2) — WARN 1 回だけ出し、下の通常スキン経路へ落ちる
            {
                SurfaceMaterialState* surf = resources.materials.GetOrBuildSurfaceState(
                    item.material, shaders, resources.textures, device);
                const bool isSurfaceSkinned =
                    surf && surf->isSurfaceShader && item.bones != nullptr && item.boneCount > 0;
                if (surf && surf->isSurfaceShader && !isSurfaceSkinned) {
                    f.surfaceOpaqueIdx.push_back(idx);
                    continue;
                }
                if (isSurfaceSkinned && skinnedSurfaceWarned_.insert(item.material.value).second) {
                    MYE_LOG_WARN("surface material on skinned mesh is not supported yet - using "
                                 "skinned GBuffer shader (material=0x%llx)",
                                 static_cast<unsigned long long>(item.material.value));
                }
            }
            // Forward 専用シェーディングモデルは GBuffer に書かず、光パス後に forward_lit で描く。
            // ★スキンは forward_lit にスキニングが無いので GBuffer に残す — 光パスも同じ BRDF
            //   (common.hlsli の ApplyLightingModel) を持つので、追加パラメータの要らないモデルは
            //   そのまま正しく塗れる。インスタンス run の先頭なら run ごと移す (run は同じ material)
            if (IsForwardOnlyShadingModel(mat->shadingModel) && !(item.bones != nullptr && item.boneCount > 0)) {
                size_t count = 1;
                if (nextRun < runs_.size() && runs_[nextRun].first == idx) {
                    count = runs_[nextRun].count;
                    ++nextRun;
                }
                for (size_t k = 0; k < count; ++k) {
                    f.forwardOnlyOpaqueIdx.push_back(idx + k);
                }
                idx += count - 1;
                continue;
            }
            GbufferCmd cmd;
            cmd.first = idx;
            cmd.mat = mat;
            cmd.mesh = mesh;
            // インスタンス run の先頭なら一括描画 (M38f)
            if (nextRun < runs_.size() && runs_[nextRun].first == idx) {
                cmd.run = &runs_[nextRun];
                cmd.count = runs_[nextRun].count;
                ++nextRun;
                idx += cmd.count - 1; // for の ++idx と合わせて run 全体を飛ばす
            }
            gbCmds_.push_back(cmd);
        }
    }

    // ---- GPU オクルージョンの準備 (viewKey 0 = 履歴の無いビュー、ワイヤーフレーム、失敗後は従来の描画) ----
    bool occlusion = false;
    occDebugBoxes_.clear();
    if (view.occlusionEnabled != 0 && !wire && view.depthSRV != nullptr && !gbCmds_.empty()) {
        occItems_.clear();
        occCmds_.clear();
        for (const GbufferCmd& cmd : gbCmds_) {
            OcclusionCmdIn oc;
            oc.firstItem = static_cast<uint32_t>(occItems_.size());
            oc.itemCount = cmd.count;
            oc.instanceBase = cmd.run ? cmd.run->base : 0u;
            oc.isInstanced = (cmd.run != nullptr);
            // run 内の項目は同じ段 (BuildInstanceRuns が保証)
            const MeshLodLevel lodRange = cmd.mesh->LodRange(queue.opaque[cmd.first].lod);
            oc.indexCount = lodRange.indexCount;
            oc.startIndex = lodRange.indexStart;
            occCmds_.push_back(oc);
            for (uint32_t k = 0; k < cmd.count; ++k) {
                const RenderItem& it = queue.opaque[cmd.first + k];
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
        od.viewProjT = pf.viewProj; // 転置済み (上で積んだ GBuffer と同じジッタ込み)
        od.worldCount = static_cast<uint32_t>(worlds_.size());
        occlusion = occlusion_.Begin(device, shaders, od, occItems_, occCmds_);
    }

    ID3D11Buffer* velCbsDraw[1] = { velocityCB_.Get() };
    // phase: -1 = 従来 (CPU が数を決めて直接描く) / 0 = フェーズ 1 / 1 = フェーズ 2 (どちらも間接描画)
    const auto drawGbufferCmds = [&](int phase) {
        MeshBindState bound;
        // フェーズ 1 の頭は gbProg を bind 済み。フェーズ 2 は地形が IA/VS/PS を替えた後なので全部張り直す
        uint64_t boundGbShader = (phase <= 0) ? gbufferShader_.value : 0;
        if (phase >= 1) {
            // 地形 (b4 に自前の CB を張る) の後。velocity 用 CB を張り直す
            dc->VSSetConstantBuffers(4, 1, velCbsDraw);
            dc->PSSetConstantBuffers(4, 1, velCbsDraw);
        }
        for (uint32_t cmdIdx = 0; cmdIdx < static_cast<uint32_t>(gbCmds_.size()); ++cmdIdx) {
            const GbufferCmd& cmd = gbCmds_[cmdIdx];
            const RenderItem& item = queue.opaque[cmd.first];
            Material* mat = cmd.mat;
            Mesh* mesh = cmd.mesh;
            const MeshLodLevel lodRange = mesh->LodRange(item.lod);
            if (cmd.run != nullptr) {
                const MeshInstanceRun& run = *cmd.run;
                if (gbufferInstancedShader_.value != boundGbShader) {
                    dc->IASetInputLayout(gbInstProg->inputLayout.Get());
                    dc->VSSetShader(gbInstProg->vs.Get(), nullptr, 0);
                    dc->PSSetShader(gbInstProg->ps.Get(), nullptr, 0);
                    boundGbShader = gbufferInstancedShader_.value;
                }
                BindMaterialTextures(dc, resources.textures, *mat, kGBufferNormalSlot, bound);
                BindMeshBuffers(dc, *mesh, item.mesh, bound);
                PerObjectCB po = {};
                po.world = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; // 未使用
                po.baseColor = SrgbToLinear(mat->baseColor);
                po.instanceBase = static_cast<int32_t>(run.base);
                po.rtReceiver = item.rtReceiver; // run 内は同値 (BuildInstanceRuns が保証)
                po.remapPlus1 = (phase >= 0)
                    ? static_cast<int32_t>(occlusion_.RemapRegion(phase) + run.base + 1u)
                    : 0;
                UploadCB(dc, perObjectCB_.Get(), po);
                UploadCB(dc, materialCB_.Get(), MakeMaterialCB(*mat));
                if (phase >= 0) {
                    dc->DrawIndexedInstancedIndirect(occlusion_.ArgsBuffer(),
                                                     occlusion_.ArgsByteOffset(phase, cmdIdx));
                } else {
                    dc->DrawIndexedInstanced(lodRange.indexCount, run.count, lodRange.indexStart, 0, 0);
                }
                if (phase <= 0) {
                    prof::AddDraw(static_cast<int>(lodRange.indexCount / 3 * run.count), item.lod,
                                  static_cast<int>(run.count));
                }
                continue;
            }
            // スキンメッシュは GBuffer シェーダをスキニング版に差し替え + ボーン CB を b3 に (M18)
            const bool skinned =
                (item.bones != nullptr && item.boneCount > 0 && gbSkinnedProg && gbSkinnedProg->valid);
            const AssetID gbShaderId = skinned ? gbufferSkinnedShader_ : gbufferShader_;
            if (gbShaderId.value != boundGbShader) {
                ShaderProgram* gp = skinned ? gbSkinnedProg : gbProg;
                dc->IASetInputLayout(gp->inputLayout.Get());
                dc->VSSetShader(gp->vs.Get(), nullptr, 0);
                dc->PSSetShader(gp->ps.Get(), nullptr, 0);
                boundGbShader = gbShaderId.value;
            }
            if (skinned) {
                D3D11_MAPPED_SUBRESOURCE bm = {};
                if (SUCCEEDED(dc->Map(boneCB_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &bm))) {
                    memcpy(bm.pData, item.bones,
                           sizeof(XMFLOAT4X4) * static_cast<size_t>(item.boneCount));
                    dc->Unmap(boneCB_.Get(), 0);
                }
                ID3D11Buffer* bcb = boneCB_.Get();
                dc->VSSetConstantBuffers(3, 1, &bcb);
            }
            BindMaterialTextures(dc, resources.textures, *mat, kGBufferNormalSlot, bound);
            BindMeshBuffers(dc, *mesh, item.mesh, bound);
            PerObjectCB po = {};
            XMStoreFloat4x4(&po.world, XMMatrixTranspose(XMLoadFloat4x4(&item.world)));
            po.baseColor = SrgbToLinear(mat->baseColor); // M38a: authored 色をリニアへ
            po.rtReceiver = item.rtReceiver;
            UploadCB(dc, perObjectCB_.Get(), po);
            // M55c: この描画の「前フレームに実際に描いた world」。b4 の他のフィールドは
            // フレーム頭で埋めた値をそのまま持ち回る
            XMStoreFloat4x4(&vel.prevWorld, XMMatrixTranspose(XMLoadFloat4x4(&item.prevWorld)));
            UploadCB(dc, velocityCB_.Get(), vel);
            UploadCB(dc, materialCB_.Get(), MakeMaterialCB(*mat));
            if (phase >= 0) {
                dc->DrawIndexedInstancedIndirect(occlusion_.ArgsBuffer(),
                                                 occlusion_.ArgsByteOffset(phase, cmdIdx));
            } else {
                dc->DrawIndexed(lodRange.indexCount, lodRange.indexStart, 0);
            }
            if (phase <= 0) {
                prof::AddDraw(static_cast<int>(lodRange.indexCount / 3), item.lod);
            }
        }
    };

    // 1.1) 地形 (M58c): 同じ GBuffer + 同じ深度へ専用シェーダで書く。
    //      RT / ビューポート / ラスタライザ (Wireframe 込み) / 深度 / ブレンドは
    //      上の設定をそのまま使う。CB は b4 なので b0-b3 は張り替わらない =
    //      この後の透明後段 (forward_lit) は何も張り直さなくてよい。
    //      地形が無いフレームは TerrainPass が即 return する = 従来とビット一致
    if (!occlusion) {
        drawGbufferCmds(-1);
        // インスタンス SRV を外す (次フレームの Map と競合させない、M38f。M55c で 2 本に)
        ID3D11ShaderResourceView* nullVsSrvs[2] = {};
        dc->VSSetShaderResources(0, 2, nullVsSrvs);
        terrain_.RenderGBuffer(device, shaders, view, resources);
    } else {
        // ---- 2 フェーズ ----
        // 1) 前フレームに可視だった項目を描く → 2) 地形も描いてから、その深度で max-Z ピラミッドを作る →
        // 3) 全項目を判定して、フェーズ 1 で描いていない可視の項目を描く
        occlusion_.SelectPhase1(device, shaders);
        ID3D11ShaderResourceView* vsSrvs[3] = { instanceBuf_.SRV(), prevInstanceBuf_.SRV(),
                                                occlusion_.RemapSRV() };
        dc->VSSetShaderResources(0, 3, vsSrvs);
        drawGbufferCmds(0);
        terrain_.RenderGBuffer(device, shaders, view, resources);

        // CS が深度を SRV で読み、remap を UAV で書くので、RTV/DSV と VS の SRV を先に外す
        ID3D11ShaderResourceView* nullVsSrvs[3] = {};
        dc->VSSetShaderResources(0, 3, nullVsSrvs);
        dc->OMSetRenderTargets(0, nullptr, nullptr);
        occlusion_.TestPhase2(device, shaders, view.depthSRV);
        f.occlusionRan = true;
        if (view.hzbDebugMax != 0 || view.occlusionBoxCollect != 0) {
            occlusion_.CollectOccludedBoxes(device, occItems_, occDebugBoxes_);
        }
        dc->OMSetRenderTargets(5, gbufs, view.dsv);
        dc->VSSetShaderResources(0, 3, vsSrvs);
        drawGbufferCmds(1);
        dc->VSSetShaderResources(0, 3, nullVsSrvs);
    }

    // Wireframe (M40b) は GBuffer パスのみ — フルスクリーン解決系は solid に戻す
    if (wire) {
        dc->RSSetState(rasterizer_.Get());
    }
}

// 1.5) SSAO (M38e): worldpos + normal → 半解像度 AO → 4x4 ブラー
void DeferredPath::RenderSsao(GraphicsDevice& device, const RenderView& view, ShaderManager& shaders,
                              DeferredFrame& f)
{
    ID3D11DeviceContext* dc = f.dc;
    const bool unlit = f.unlit;
    const PerFrameCB& pf = f.pf;
    // (Unlit/Wireframe では環境項が定数 1 のためスキップ、M40b)
    ShaderProgram* ssaoProg = shaders.Get(ssaoShader_);
    ShaderProgram* ssaoBlurProg = shaders.Get(ssaoBlurShader_);
    const bool ssaoOn = view.ssaoEnabled != 0 && !unlit && ssaoProg && ssaoProg->valid
        && ssaoBlurProg && ssaoBlurProg->valid;
    f.ssaoOn = ssaoOn;
    if (ssaoOn) {
        const int hw = (view.width > 1) ? view.width / 2 : 1;
        const int hh = (view.height > 1) ? view.height / 2 : 1;
        ssaoRaw_.Resize(device, hw, hh, DXGI_FORMAT_R8_UNORM, /*withDepth=*/false);
        ssaoBlur_.Resize(device, hw, hh, DXGI_FORMAT_R8_UNORM, /*withDepth=*/false);

        SsaoCB sc = {};
        sc.viewProj = pf.viewProj; // 既に transpose 済み
        sc.cameraPos = view.cameraPos;
        sc.radius = (view.ssaoRadius > 0.01f) ? view.ssaoRadius : 0.8f; // M40d: CameraPostFx
        sc.noiseScale[0] = static_cast<float>(hw) / 4.0f;
        sc.noiseScale[1] = static_cast<float>(hh) / 4.0f;
        sc.intensity = view.ssaoIntensity;
        sc.bias = 0.03f;
        UploadCB(dc, ssaoCB_.Get(), sc);

        D3D11_VIEWPORT hvp = {};
        hvp.Width = static_cast<float>(hw);
        hvp.Height = static_cast<float>(hh);
        hvp.MaxDepth = 1.0f;
        dc->RSSetViewports(1, &hvp);
        dc->IASetInputLayout(nullptr);
        dc->OMSetDepthStencilState(depthDisabled_.Get(), 0);
        dc->OMSetBlendState(blendOpaque_.Get(), nullptr, 0xFFFFFFFFu);

        // AO 生成 (t0=position t1=normal t2=noise / s0=point clamp s1=point wrap)
        ID3D11RenderTargetView* aoRtv[1] = { ssaoRaw_.RTV() };
        dc->OMSetRenderTargets(1, aoRtv, nullptr);
        ID3D11Buffer* aoCbs[1] = { ssaoCB_.Get() };
        dc->PSSetConstantBuffers(0, 1, aoCbs);
        ID3D11SamplerState* aoSamps[2] = { pointClamp_.Get(), pointWrap_.Get() };
        dc->PSSetSamplers(0, 2, aoSamps);
        ID3D11ShaderResourceView* aoSrvs[3] = { gbPosition_.SRV(), gbNormal_.SRV(),
                                                noiseSrv_.Get() };
        dc->PSSetShaderResources(0, 3, aoSrvs);
        dc->VSSetShader(ssaoProg->vs.Get(), nullptr, 0);
        dc->PSSetShader(ssaoProg->ps.Get(), nullptr, 0);
        dc->Draw(3, 0);

        // ブラー (raw → blur)
        SsaoBlurCB bc = {};
        bc.texel[0] = 1.0f / static_cast<float>(hw);
        bc.texel[1] = 1.0f / static_cast<float>(hh);
        UploadCB(dc, ssaoBlurCB_.Get(), bc);
        ID3D11RenderTargetView* blurRtv[1] = { ssaoBlur_.RTV() };
        dc->OMSetRenderTargets(1, blurRtv, nullptr);
        ID3D11Buffer* blurCbs[1] = { ssaoBlurCB_.Get() };
        dc->PSSetConstantBuffers(0, 1, blurCbs);
        ID3D11SamplerState* blurSamps[1] = { iblSampler_.Get() }; // linear clamp
        dc->PSSetSamplers(0, 1, blurSamps);
        ID3D11ShaderResourceView* rawSrv[1] = { ssaoRaw_.SRV() };
        dc->PSSetShaderResources(0, 1, rawSrv);
        dc->VSSetShader(ssaoBlurProg->vs.Get(), nullptr, 0);
        dc->PSSetShader(ssaoBlurProg->ps.Get(), nullptr, 0);
        dc->Draw(3, 0);

        ID3D11ShaderResourceView* aoNull[3] = {};
        dc->PSSetShaderResources(0, 3, aoNull); // 光パスで再バインドする前に解除
    }
}

// 1.6) HZB (M56c): 可視化か SSR が要求したときだけ min-Z ピラミッドを組む
void DeferredPath::BuildHzb(GraphicsDevice& device, const RenderView& view, ShaderManager& shaders,
                            DeferredFrame& f)
{
    ID3D11DeviceContext* dc = f.dc;
    const bool unlit = f.unlit;
    const bool wire = f.wire;
    // 深度が書き終わった後、SSR より前に置く
    const bool ssrWanted = view.ssrEnabled != 0 && !unlit && !wire;
    // max-Z 表示 (hzbDebugMax) は GPU オクルージョンのピラミッドを見るので min-Z は要らない
    const bool minDebug = view.hzbDebug != 0 && view.hzbDebugMax == 0;
    const bool hzbOn = (minDebug || ssrWanted) && view.depthSRV != nullptr;
    bool hzbBuilt = false;
    if (hzbOn) {
        // ★CS が深度を SRV で読む前に RTV / DSV を明示的に外す。SSAO が off の経路では
        //   GBuffer + view.dsv がまだ OM に載ったままで、深度を SRV と DSV に同時に
        //   張ることになる (M44b / RT パスと同じ罠)
        dc->OMSetRenderTargets(0, nullptr, nullptr);
        hzbBuilt = hzb_.Build(device, shaders, view.depthSRV, view.width, view.height);
    }
    f.ssrWanted = ssrWanted;
    f.hzbBuilt = hzbBuilt;
}

// 1.7) レイトレ (RT GI / RT 影 / RT 反射)。光パスとデバッグ表示がこの結果を使い回す
void DeferredPath::RenderRayTracing(GraphicsDevice& device, const RenderView& view, ShaderManager& shaders,
                                    DeferredFrame& f)
{
    ID3D11DeviceContext* dc = f.dc;
    const bool unlit = f.unlit;
    // デバッグ表示 (mode 4-8 = GI / 9 = 影 / 10-11 = 反射) も**この結果を使い回す** —
    // 1 フレームに 2 回撃つとテンポラル履歴が二重に進んで蓄積が壊れるため。
    // Unlit/Wireframe は環境項が定数・影も無効なので撃たない (SSAO/IBL と同じ扱い)
    const bool rtAvailable = view.rtPasses != nullptr && view.rtScene != nullptr;
    const bool rtGiOn = rtAvailable && !unlit && view.rtGiEnabled != 0;
    const bool rtShadowOn = rtAvailable && !unlit && view.rtShadowEnabled != 0;
    const bool rtReflOn = rtAvailable && !unlit && view.rtReflEnabled != 0;
    RtFrameInputs& rtIn = f.rtIn;
    RtGiResult& rtGi = f.rtGi;
    RtReflResult& rtRefl = f.rtRefl;
    ID3D11ShaderResourceView* rtShadowSrv = nullptr;
    if (rtAvailable) {
        rtIn.scene = view.rtScene;
        rtIn.lights = f.lights;
        rtIn.gbNormal = gbNormal_.SRV();
        rtIn.gbPosition = gbPosition_.SRV();
        rtIn.gbAlbedo = gbAlbedo_.SRV();
        rtIn.gbMaterial = gbMaterial_.SRV(); // M46h: metallic / roughness
        // M55f: 画面速度 (RT4)。テンポラル蓄積が履歴 UV に使う。velocity を書けなかった
        // フレーム (vel.valid==0 = 履歴なし) は渡さない — 全画素 0 の RT4 を「動いていない」と
        // 読むと、カメラが動いた初回フレームの履歴を取り違える
        rtIn.gbVelocity = (f.vel.valid != 0) ? gbVelocity_.SRV() : nullptr;
        // RT シェーダの空は TextureCube (t6) だけ。パノラマの 2D SRV を張ると次元不一致になるので、
        // パノラマから焼いた IBL の prefiltered キューブで代用する (ResolveRtSky)
        {
            const RtSkyChoice sky = ResolveRtSky(view.skyMode, view.skyCubemap != nullptr,
                                                 view.iblPrefiltered != nullptr);
            rtIn.skyCube = (sky.source == RtSkySource::SkyCubemap)   ? view.skyCubemap
                           : (sky.source == RtSkySource::IblCubemap) ? view.iblPrefiltered
                                                                     : nullptr;
            rtIn.skyMode = sky.envSkyMode;
        }
        // デバッグ表示がそのパスの結果を映すなら、合成が off でも撃つ
        const bool needGi = rtGiOn || rtdebug::NeedsGi(view.rtDebugMode);
        const bool needShadow = rtShadowOn || rtdebug::NeedsShadow(view.rtDebugMode);
        const bool needRefl = rtReflOn || rtdebug::NeedsReflection(view.rtDebugMode);
        if (needGi || needShadow || needRefl) {
            // GBuffer を CS の SRV で読むので RTV を先に外す
            // (SSAO off の経路では GBuffer が RTV に残ったままなので必須。M44b と同じ罠)
            dc->OMSetRenderTargets(0, nullptr, nullptr);
            if (needGi) {
                rtGi = view.rtPasses->RenderGi(device, shaders, view, rtIn);
            }
            if (needShadow) {
                rtShadowSrv = view.rtPasses->RenderShadow(device, shaders, view, rtIn);
            }
            if (needRefl) {
                rtRefl = view.rtPasses->RenderReflection(device, shaders, view, rtIn);
            }
        }
    }
    const bool rtGiBound = rtGiOn && rtGi.filtered != nullptr;
    const bool rtShadowBound = rtShadowOn && rtShadowSrv != nullptr;
    const bool rtReflBound = rtReflOn && rtRefl.filtered != nullptr;
    f.rtAvailable = rtAvailable;
    f.rtShadowSrv = rtShadowSrv;
    f.rtGiBound = rtGiBound;
    f.rtShadowBound = rtShadowBound;
    f.rtReflBound = rtReflBound;
}

// 2) ライティングパス (フルスクリーン解決)。GBuffer / 影 / IBL / SSAO / RT / アトラス / プローブ /
// フロクセル / 残光を t0-t16 に張って 1 枚描き、描き終えたら t0-t16 を剥がす
void DeferredPath::RenderLighting(const RenderView& view, DeferredFrame& f)
{
    ID3D11DeviceContext* dc = f.dc;
    const D3D11_VIEWPORT& vp = f.vp;
    const bool unlit = f.unlit;
    const bool wire = f.wire;
    const SceneLightData& L = *f.L;
    const PerFrameCB& pf = f.pf;
    const bool ssaoOn = f.ssaoOn;
    const bool froxelBound = f.froxelBound;
    const bool acousticBound = f.acousticBound;
    const bool rtGiBound = f.rtGiBound;
    const bool rtShadowBound = f.rtShadowBound;
    const bool rtReflBound = f.rtReflBound;
    const RtGiResult& rtGi = f.rtGi;
    const RtReflResult& rtRefl = f.rtRefl;
    ID3D11ShaderResourceView* rtShadowSrv = f.rtShadowSrv;
    ShaderProgram* lightProg = f.lightProg;
    dc->OMSetRenderTargets(1, &view.rtv, nullptr); // GBuffer を SRV で読むため depth も外す
    dc->RSSetViewports(1, &vp);
    LightPassCB lp = {};
    lp.ambient = L.ambient; // M40b: Unlit は白定数
    lp.lightCount = L.count;
    lp.clearColor = { view.clearColor[0], view.clearColor[1], view.clearColor[2],
                      view.clearColor[3] };
    memcpy(lp.lights, L.lights, sizeof(lp.lights));
    lp.shadowVP = view.lightViewProj[0];
    lp.shadowTexel = view.shadowTexelSize;
    lp.shadowEnabled = (!unlit && view.shadowSRV != nullptr) ? 1 : 0;
    lp.shadowVP12[0] = view.lightViewProj[1]; // M38d CSM
    lp.shadowVP12[1] = view.lightViewProj[2];
    lp.cascadeInfo[0] = view.cascadeSplits[0];
    lp.cascadeInfo[1] = view.cascadeSplits[1];
    lp.cascadeInfo[2] = view.cascadeSplits[2];
    lp.cascadeInfo[3] = static_cast<float>(view.cascadeCount);
    lp.cameraPos = view.cameraPos;
    lp.fogColor = view.fogColor;
    lp.fogMode = unlit ? -1 : view.fogMode;
    lp.fogDensity = view.fogDensity;
    lp.fogStart = view.fogStart;
    lp.fogEnd = view.fogEnd;
    lp.iblEnabled = pf.iblEnabled; // M38c (透明後段と同判定)
    lp.iblSpecMips = view.iblSpecMips;
    lp.screenSize[0] = static_cast<float>(view.width); // M38e
    lp.screenSize[1] = static_cast<float>(view.height);
    lp.ssaoEnabled = ssaoOn ? 1 : 0;
    lp.fogHeightFalloff = view.fogHeightFalloff; // M43a
    lp.fogBaseHeight = view.fogBaseHeight;
    lp.fogInscatterIntensity = view.fogInscatterIntensity;
    lp.fogInscatterPower = view.fogInscatterPower;
    lp.sunDirection = view.sunDirection;
    lp.sunColor = view.sunColor;
    lp.rtGiEnabled = rtGiBound ? 1 : 0;         // M46f
    lp.rtShadowEnabled = rtShadowBound ? 1 : 0; // M46g
    lp.rtReflEnabled = rtReflBound ? 1 : 0;     // M46h
    lp.rtReflFadeStart = kRtReflFadeStart;      // しきい値の出所は RtTypes.h
    lp.rtReflMaxRough = kRtReflMaxRoughness;
    // M54c: 局所ライトのシャドウアトラス。SRV が null (Forward / AssetPreview / 影を投げる
    // 局所ライトが 1 本も無いシーン) なら 0 = 従来と 1 ビットも変わらない経路へ落ちる
    lp.shadowAtlasEnabled =
        (!unlit && view.shadowAtlasSRV != nullptr && view.shadowTileCount > 0) ? 1 : 0;
    lp.shadowAtlasTexel = view.shadowAtlasTexel;
    FillShadowTilesCB(view, lp.shadowTiles);
    // M56f: ローカル反射プローブ。**焼いた束が無ければ count 0 = 1 命令も増えない**。
    // ★環境 BRDF LUT (t7) が無いと差分の係数が 0 になって「プローブを置いたのに絵が
    //   1 画素も変わらない」になる (M56d が --render-demo で踏んだのと同じ穴) ので、
    //   LUT が揃っていることも条件に入れる — RenderSystem 側が先に焼いてくれている。
    // ★Unlit / Wireframe では合成しない (SSAO / IBL / SSR と同じ扱い)
    const ReflectionProbeSet* probeSet =
        (!unlit && !wire && view.probes != nullptr && view.probes->count > 0
         && view.probes->cubeArray != nullptr && view.iblBrdfLut != nullptr)
        ? view.probes
        : nullptr;
    if (probeSet != nullptr) {
        lp.probeCount = (probeSet->count < kMaxReflectionProbes) ? probeSet->count
                                                                 : kMaxReflectionProbes;
        lp.probeSpecMips = probeSet->specMips;
        memcpy(lp.probes, probeSet->probes, sizeof(lp.probes));
    }
    // M57d: フロクセルの積分結果。**SRV が null なら 0** = ApplyFog をそのまま呼ぶ
    // 従来経路へ落ちる (AssetPreviewCache / froxel off / 正射影の 3 経路がここを通る)。
    // Unlit / Wireframe も外す — 大気散乱はライティングの一部で、既に fogMode を -1 に
    // 潰してある表示モードに霧だけ載せると「Unlit なのに霧がある」になる。
    // ★M57e: 判定式は透明後段 (pf.froxel) と**同じ変数**にした。式を 2 つ書くと
    //   「不透明にだけ霧がある」形で静かに食い違う
    lp.froxelEnabled = FroxelModeValue(view, froxelBound);
    lp.froxelNearZ = view.froxelNearZ;
    lp.froxelFarZ = view.froxelFarZ;
    lp.froxelSlices = static_cast<float>(view.froxelSlices);
    // view 行列の第 3 列 = 「ワールド点 → view 深度」の線形形式そのもの。
    // カメラ前方ベクトルの内積で書くと非一様スケールのビューで静かにずれる
    lp.froxelViewZRow = { view.view._13, view.view._23, view.view._33, view.view._43 };
    // M65e: 音響の残光。**SRV が null なら params が全部 0 = w も 0** でシェーダは
    // 分岐に一度も入らない (ボリュームの無いシーン / 一度も音が鳴っていない /
    // AssetPreviewCache の別 RenderSystem の 3 経路がここを通る)。
    // ★判定式は透明後段 (pf.acoustic) と**同じ変数**にしてある
    lp.acoustic = MakeAcousticCB(view, acousticBound);
    UploadCB(dc, lightCB_.Get(), lp);
    ID3D11Buffer* lightCbs[1] = { lightCB_.Get() };
    dc->PSSetConstantBuffers(0, 1, lightCbs);
    dc->VSSetConstantBuffers(0, 1, lightCbs);
    // 光パスの s0 = IBL 用 LINEAR/CLAMP (LUT を wrap で引くと roughness=1.0 が v=0 に
    // 巻き戻るため clamp 必須)、s1 = シャドウ比較サンプラ。**SSAO パス (M38e) が s1 を
    // point-wrap で上書きするため両方を明示的に張り直す** (張り忘れると影が全消えする)
    ID3D11SamplerState* lightSamplers[2] = { iblSampler_.Get(), shadowSampler_.Get() };
    dc->PSSetSamplers(0, 2, lightSamplers);
    // GBuffer t0-3 + シャドウ t4 + IBL t5-7 (M38c) + SSAO t8 (M38e) + RT GI t9 (M46f)
    // + RT 影 t10 (M46g) + RT 反射 t11 (M46h) + シャドウアトラス t12 (M54c)
    // + 音響の残光 t13 (M65e、acoustic::kGlowSrvSlot) + 反射プローブ t14 (M56f)
    // + フロクセル積分結果 t15 (M57d) + 見通しビットの 3D テクスチャ t16
    //   (acoustic::kFrontSrvSlot) の 17 本。下の nullSrvs も同じ 17 本。
    // ★並びは deferred_light.hlsl のレジスタ番号と一致させる — 食い違ってもコンパイルも
    //   実行も通ってしまう。
    // s0=IBL サンプラ / s1=比較サンプラ bind 済み (アトラスも s1 を共有する = サンプラ増やさず。
    // froxel も s0 を流用する)
    ID3D11ShaderResourceView* gbSrvs[17] = { gbAlbedo_.SRV(),     gbNormal_.SRV(),
                                             gbPosition_.SRV(),   gbMaterial_.SRV(),
                                             view.shadowSRV,      view.iblIrradiance,
                                             view.iblPrefiltered, view.iblBrdfLut,
                                             ssaoOn ? ssaoBlur_.SRV() : nullptr,
                                             rtGiBound ? rtGi.filtered : nullptr,
                                             rtShadowBound ? rtShadowSrv : nullptr,
                                             rtReflBound ? rtRefl.filtered : nullptr,
                                             view.shadowAtlasSRV,
                                             // t13: 音響の残光 (M65e)
                                             acousticBound ? view.acousticSRV : nullptr,
                                             (probeSet != nullptr) ? probeSet->cubeArray
                                                                   : nullptr, // t14: M56f
                                             froxelBound ? view.froxelSRV : nullptr,
                                             acousticBound ? view.acousticFrontSRV : nullptr };
    static_assert(froxel::kSrvSlot == 15, "froxel の SRV スロットは統合契約 予約 2 の t15");
    static_assert(acoustic::kGlowSrvSlot == 13, "音響の SRV スロットは統合契約 予約 2 の t13");
    static_assert(acoustic::kFrontSrvSlot == 16, "解析的な波面の SRV は t16 (16 -> 17 本)");
    dc->PSSetShaderResources(0, 17, gbSrvs);
    dc->IASetInputLayout(nullptr);
    dc->OMSetBlendState(blendOpaque_.Get(), nullptr, 0xFFFFFFFFu);
    dc->VSSetShader(lightProg->vs.Get(), nullptr, 0);
    dc->PSSetShader(lightProg->ps.Get(), nullptr, 0);
    dc->OMSetDepthStencilState(depthDisabled_.Get(), 0);
    dc->Draw(3, 0);
    // ★本数は gbSrvs と同じ 17 にすること。足りないと t15 のフロクセル SRV が張られたまま残り、
    //   **次フレームの積分パスが同じテクスチャを UAV に取った瞬間に D3D が片方を黙って外す**
    ID3D11ShaderResourceView* nullSrvs[17] = {};
    dc->PSSetShaderResources(0, 17, nullSrvs); // 次フレームで RT に戻すため解除 (t16 まで)
    f.probeSet = probeSet;
}

// 2.5) スカイボックス (M29d): clearColor ピクセルを深度 1.0 判定で上書き
void DeferredPath::RenderSky(GraphicsDevice& device, const RenderView& view, ShaderManager& shaders,
                             DeferredFrame& f)
{
    ID3D11DeviceContext* dc = f.dc;
    const bool wire = f.wire;
    const bool froxelBound = f.froxelBound;
    // (Wireframe はフルスクリーン三角形が線になるためスキップ、M40b)
    if (!wire) {
        // M57e: スカイもフロクセルを載せる (載せないと地平線に段が残る)。
        // ★SkyboxPass は SRV を自分で張らない — Forward ではスカイの直後に半透明が
        //   来るので、あちらで張ると t1 (CSM) を潰す。Deferred は直前に t0-t16 を
        //   剥がしたので、**呼ぶ側のここで** t7 を張り直すのが役割分担
        ID3D11ShaderResourceView* skyFroxel[1] = { froxelBound ? view.froxelSRV : nullptr };
        dc->PSSetShaderResources(froxel::kForwardSrvSlot, 1, skyFroxel);
        skybox_.Render(device, shaders, view);
    }
}

// 2.6) SSR (M56d): 反射の差分を加算する。スカイの後・透明後段の前
void DeferredPath::RenderSsr(GraphicsDevice& device, const RenderView& view, ShaderManager& shaders,
                             DeferredFrame& f)
{
    ID3D11DeviceContext* dc = f.dc;
    const D3D11_VIEWPORT& vp = f.vp;
    const bool ssrWanted = f.ssrWanted;
    const bool hzbBuilt = f.hzbBuilt;
    const bool ssaoOn = f.ssaoOn;
    const ReflectionProbeSet* probeSet = f.probeSet;
    // ★**スカイボックスの後**に置いている。SSR はシーン色を読むので、空がまだ
    //   clearColor の平板なままだと、地平線際の反射に「本当の空ではない色」が写る。
    // ★**透明後段より前**。半透明は深度も GBuffer も書かないので反射に写せない
    //   (v1 の制限。engine_spec §6.8) — 先に描くと二重に映って崩れる
    if (ssrWanted && hzbBuilt && hzb_.SRV() != nullptr) {
        dc->OMSetRenderTargets(0, nullptr, nullptr); // シーン色を CopyResource するため外す
        dc->RSSetViewports(1, &vp);
        dc->OMSetDepthStencilState(depthDisabled_.Get(), 0);
        SsrPass::Inputs si;
        si.hzb = hzb_.SRV();
        si.hzbMipCount = hzb_.MipCount();
        si.gbAlbedo = gbAlbedo_.SRV();
        si.gbNormal = gbNormal_.SRV();
        si.gbMaterial = gbMaterial_.SRV();
        si.ssao = ssaoOn ? ssaoBlur_.SRV() : nullptr;
        si.linearClamp = iblSampler_.Get(); // サンプラは新設しない (統合契約 予約 2)
        si.probes = probeSet;               // M56f: SSR が「引く基準値」に使う (光パスと同じ束)
        ssr_.Render(device, shaders, view, si);
        // 後始末は velocity / HZB の可視化と同じ (透明後段とパーティクルが続く)
        dc->OMSetRenderTargets(1, &view.rtv, view.dsv);
        dc->OMSetDepthStencilState(nullptr, 0);
        dc->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
    }
}

// 2.65) M79 sub-03: 不透明サーフェスの「フォワード段」(HDRP の forward-only マテリアルと同じ位置付け)。
// SSR の後・水面の前に置く — RenderGeometry が GBuffer 不参加として集めたサーフェスアイテムを、
// サーフェスプログラムの**速度エントリ**(前後 2 回評価) で描く: 色は SV_Target0 (HDR シーン,
// view.rtv) へ、速度は SV_Target1 (gbVelocity_、GBuffer と同じ RT を使い回す) へ、深度は
// view.dsv へ (色の描画そのもので書く。プリパスは足さない、spec §4.1)。
// f.surfaceOpaqueIdx が空でも RT / ステートには一切触れない —
// これが「サーフェスマテリアルを持たないシーンは絵が不変」の根拠 (spec §4.4)。
// ただし予約 CB (surfacePerFrameCB_/surfaceFrameCB_/surfaceWaterCB_) だけは
// **アイテムが 0 件でも毎フレーム埋める** — 透明後段 (RenderTransparent) の
// サーフェス色エントリが同じバッファを読むため (M79 sub-05 round 2)。CB の再アップロードは
// 何にも読まれなければ無害 (ForwardPath も既に無条件で毎フレームアップロードしている)
void DeferredPath::RenderSurfaceForward(GraphicsDevice& device, const RenderView& view,
                                        const RenderQueue& queue, RenderResources& resources,
                                        ShaderManager& shaders, DeferredFrame& f)
{
    ID3D11DeviceContext* dc = f.dc;

    // ---- 予約 CB (1 フレームに 1 回)。内容は ForwardPath::Render の spf/sf/water と同じ式 ----
    MyEnginePerFrameCB spf = {};
    spf.cameraPos = f.pf.cameraPos;
    spf.lightCount = f.pf.lightCount;
    spf.ambient = f.pf.ambient;
    memcpy(spf.lights, f.pf.lights, sizeof(spf.lights));
    spf.shadowVP = f.pf.shadowVP;
    spf.shadowTexel = f.pf.shadowTexel;
    spf.shadowEnabled = f.pf.shadowEnabled;
    spf.fogColor = f.pf.fogColor;
    spf.fogMode = f.pf.fogMode;
    spf.fogDensity = f.pf.fogDensity;
    spf.fogStart = f.pf.fogStart;
    spf.fogEnd = f.pf.fogEnd;
    spf.iblEnabled = f.pf.iblEnabled;
    spf.iblSpecMips = f.pf.iblSpecMips;
    spf.shadowVP12[0] = f.pf.shadowVP12[0];
    spf.shadowVP12[1] = f.pf.shadowVP12[1];
    memcpy(spf.cascadeInfo, f.pf.cascadeInfo, sizeof(spf.cascadeInfo));
    spf.fogHeightFalloff = f.pf.fogHeightFalloff;
    spf.fogBaseHeight = f.pf.fogBaseHeight;
    spf.fogInscatterIntensity = f.pf.fogInscatterIntensity;
    spf.fogInscatterPower = f.pf.fogInscatterPower;
    spf.sunDirection = f.pf.sunDirection;
    spf.sunColor = f.pf.sunColor;
    spf.shadowAtlasEnabled = f.pf.shadowAtlasEnabled;
    spf.shadowAtlasTexel = f.pf.shadowAtlasTexel;
    memcpy(spf.shadowTiles, f.pf.shadowTiles, sizeof(spf.shadowTiles));
    spf.froxel = f.pf.froxel;
    spf.acoustic = f.pf.acoustic;
    UploadCB(dc, surfacePerFrameCB_.Get(), spf);

    // MyEngineSurfaceFrame: 今/前の ViewProj は RenderGeometry が既に組んだ f.pf.viewProj / f.vel と
    // **同じ値**を使う (velocity の CB (b4) と二重に式を書かない — 食い違うと GBuffer の velocity
    // と このフォワード段の velocity が別の前フレームを見る事故になる)
    MyEngineSurfaceFrameCB sf = {};
    sf.curViewProj = f.pf.viewProj;
    sf.prevViewProj = f.vel.prevViewProj;
    sf.shadowViewProj = f.pf.shadowVP; // 色/速度エントリは未使用 (影は ShadowPass 側の別 CB)
    sf.curTime = static_cast<float>(view.viewFrameIndex) * (1.0f / 60.0f); // spec §2 の時計
    sf.prevTime = (view.viewFrameIndex > 0)
        ? static_cast<float>(view.viewFrameIndex - 1) * (1.0f / 60.0f)
        : 0.0f;
    // M79 sub-05: 水面が有効なフレームだけ実値を渡す (無効 = 0、spec §4.1)
    const bool waterActive = view.water != nullptr && view.water->active;
    sf.curWaterTime = waterActive ? view.water->curWaterTime : 0.0f;
    sf.prevWaterTime = waterActive ? view.water->prevWaterTime : 0.0f;
    sf.jitterNdc = { view.jitterNdc[0], view.jitterNdc[1] };
    sf.screenSize = { static_cast<float>(view.width), static_cast<float>(view.height) };
    sf.historyValid = f.vel.valid;
    UploadCB(dc, surfaceFrameCB_.Get(), sf);

    // MyEngineWater: 水面が有効なフレームだけ波パラメータを渡す (無効 = 全 0 + enabled=0)
    const MyEngineWaterCB water = waterActive ? view.water->surfaceCb : MyEngineWaterCB{};
    UploadCB(dc, surfaceWaterCB_.Get(), water);

    if (f.surfaceOpaqueIdx.empty()) {
        return; // 不透明サーフェスは 0 件 — ここから先の RT/ステート/SRV には一切触れない
    }

    // ---- RT: HDR シーン (RT0) + 画面速度 (RT1、GBuffer と同じ gbVelocity_ を使い回す)。
    //      IndependentBlendEnable=FALSE の blendOpaque_ は RT0 の設定が RT1 にもそのまま
    //      適用される (ブレンド無効・全チャンネル書込) ので専用のブレンドステートは要らない ----
    ID3D11RenderTargetView* rtvs[2] = { view.rtv, gbVelocity_.RTV() };
    dc->OMSetRenderTargets(2, rtvs, view.dsv);
    dc->RSSetViewports(1, &f.vp);
    dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    dc->OMSetDepthStencilState(depthOpaque_.Get(), 0); // テスト+書き込み (深度はこの描画そのもので書く)
    dc->OMSetBlendState(blendOpaque_.Get(), nullptr, 0xFFFFFFFFu);
    dc->RSSetState(f.wire ? rasterizerWire_.Get() : rasterizer_.Get());

    const bool froxelBound = f.froxelBound;
    uint64_t boundProgram = 0;
    for (const size_t idx : f.surfaceOpaqueIdx) {
        const RenderItem& item = queue.opaque[idx];
        Material* mat = resources.materials.Get(item.material);
        Mesh* mesh = resources.meshes.GetDrawable(item.mesh);
        if (!mat || !mesh) {
            continue;
        }
        SurfaceMaterialState* surf = resources.materials.GetOrBuildSurfaceState(
            item.material, shaders, resources.textures, device);
        if (!surf) {
            continue; // RenderGeometry が拾った時点から対象外になった (通常は起きない)
        }
        const AssetID programId = surf->useErrorFallback ? surfaceErrorId_ : surf->surfaceProgramId;
        SurfaceProgram* prog = shaders.GetSurface(programId);
        if (!prog || !prog->valid) {
            continue; // surface_error 自体が壊れている異常系。描画せず諦める (クラッシュしない)
        }

        if (programId.value != boundProgram) {
            dc->IASetInputLayout(prog->velocityInputLayout.Get());
            dc->VSSetShader(prog->velocityVS.Get(), nullptr, 0);
            dc->PSSetShader(prog->velocityPS.Get(), nullptr, 0);
            boundProgram = programId.value;
        }
        const SurfaceEntryReflection& vsRefl = prog->velocityVSReflect;
        const SurfaceEntryReflection& psRefl = prog->velocityPSReflect;

        BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kPerFrameCB, surfacePerFrameCB_.Get());
        BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kSurfaceFrameCB, surfaceFrameCB_.Get());
        BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kWaterCB, surfaceWaterCB_.Get());
        BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kPerMaterialCB, surf->perMaterialGpuCB.Get());

        MyEnginePerObjectCB po = {};
        XMStoreFloat4x4(&po.world, XMMatrixTranspose(XMLoadFloat4x4(&item.world)));
        XMStoreFloat4x4(&po.prevWorld, XMMatrixTranspose(XMLoadFloat4x4(&item.prevWorld)));
        po.baseColor = SrgbToLinear(mat->baseColor);
        UploadCB(dc, surfacePerObjectCB_.Get(), po);
        BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kPerObjectCB, surfacePerObjectCB_.Get());

        // 予約テクスチャ / サンプラ (Forward の DrawSurfaceItem と同じ SRV を名前で引く)
        BindSurfaceNamedSRV(dc, vsRefl, psRefl, "gShadowMap", view.shadowSRV);
        BindSurfaceNamedSRV(dc, vsRefl, psRefl, "gIblIrradiance", view.iblIrradiance);
        BindSurfaceNamedSRV(dc, vsRefl, psRefl, "gIblPrefiltered", view.iblPrefiltered);
        BindSurfaceNamedSRV(dc, vsRefl, psRefl, "gIblBrdfLut", view.iblBrdfLut);
        BindSurfaceNamedSRV(dc, vsRefl, psRefl, "gFroxelVolume", froxelBound ? view.froxelSRV : nullptr);
        BindSurfaceNamedSampler(dc, vsRefl, psRefl, "gSampler", sampler_.Get());
        BindSurfaceNamedSampler(dc, vsRefl, psRefl, "gShadowSampler", shadowSampler_.Get());
        BindSurfaceNamedSampler(dc, vsRefl, psRefl, "gIblSampler", iblSampler_.Get());

        // 作者 Texture2D プロパティ (失敗時は surf->textures が空なので何もバインドしない)
        for (const auto& [texName, texId] : surf->textures) {
            Texture* tex = resources.textures.Get(texId);
            ID3D11ShaderResourceView* srv = tex ? tex->srv.Get() : nullptr;
            BindSurfaceNamedSRV(dc, vsRefl, psRefl, texName.c_str(), srv);
        }

        const UINT stride = sizeof(MeshVertex);
        const UINT offset = 0;
        ID3D11Buffer* vb = mesh->vb.Get();
        dc->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
        dc->IASetIndexBuffer(mesh->ib.Get(), DXGI_FORMAT_R32_UINT, 0);
        // M79 sub-06: doubleSided は速度エントリも Cull None で描く。次のアイテム (このループも
        // 含め、続く水面/透明後段) のために毎回既定ラスタライザへ戻す
        if (resources.materials.GetSurfaceDoubleSided(item.material)) {
            dc->RSSetState(rasterizerCullNone_.Get());
        }
        const MeshLodLevel lodRange = mesh->LodRange(item.lod);
        dc->DrawIndexed(lodRange.indexCount, lodRange.indexStart, 0);
        dc->RSSetState(f.wire ? rasterizerWire_.Get() : rasterizer_.Get());
        prof::AddDraw(static_cast<int>(lodRange.indexCount / 3), item.lod);
    }

    // 続く水面 (2.7) / 透明後段 (3) は単一 RT (view.rtv) + view.dsv を前提にしている
    dc->OMSetRenderTargets(1, &view.rtv, view.dsv);
}

// 3) 透明後段 (Forward — マテリアルのシェーダで上描き)。無ければパーティクル後段のために RTV + DSV だけ戻す。
// M79 sub-05 round 2: shader が "*.surface" の透明アイテムはサーフェスの色エントリで描く
// (速度は書かない — この段は単一 RT (view.rtv) のみで gbVelocity_ を束ねていないので、
// 自然に「速度を書かない」が成立する。spec §4.1 Deferred 透明列)
void DeferredPath::RenderTransparent(GraphicsDevice& device, const RenderView& view, const RenderQueue& queue,
                                     RenderResources& resources, ShaderManager& shaders, DeferredFrame& f)
{
    ID3D11DeviceContext* dc = f.dc;
    const bool wire = f.wire;
    if (!queue.transparent.empty()) {
        dc->OMSetRenderTargets(1, &view.rtv, view.dsv);
        // 直前の水面 (WaterPass) が Cull None を残すので、ワイヤ表示でなくても必ず張り直す
        // (M40b: 透明メッシュもワイヤ表示)
        dc->RSSetState(wire ? rasterizerWire_.Get() : rasterizer_.Get());
        BindForwardLitTail(view, f);
        dc->OMSetDepthStencilState(depthTransparent_.Get(), 0);
        dc->OMSetBlendState(blendAlpha_.Get(), nullptr, 0xFFFFFFFFu);

        uint64_t boundShader = 0;
        MeshBindState bound; // 不透明パスとはシェーダもスロットも違うので、張ったものの記憶は持ち越さない
        for (const RenderItem& item : queue.transparent) {
            Material* mat = resources.materials.Get(item.material);
            Mesh* mesh = resources.meshes.GetDrawable(item.mesh);
            if (!mat || !mesh) {
                continue;
            }

            // shader が "*.surface" の透明アイテムはサーフェスの色エントリで描く (M79 sub-05 round 2)
            SurfaceMaterialState* surf = resources.materials.GetOrBuildSurfaceState(
                item.material, shaders, resources.textures, device);
            if (surf && surf->isSurfaceShader) {
                DrawSurfaceTransparentItem(device, item, *mat, *mesh, *surf, shaders, resources, view);
                // M79 sub-06: doubleSided (Cull None) は描画直後に既定ラスタライザへ戻す
                dc->RSSetState(wire ? rasterizerWire_.Get() : rasterizer_.Get());
                BindForwardLitTail(view, f); // 次の forward_lit 透明アイテムのためにバインドを戻す (M79 sub-05 round 2)
                boundShader = 0;       // 次のアイテムで確実に IA/VS/PS を再バインドさせる
                bound = MeshBindState{};
                continue;
            }

            DrawForwardLitItem(dc, item, *mat, *mesh, shaders, resources, boundShader, bound);
        }
    } else {
        // パーティクル後段のために RTV+DSV を戻しておく
        // (M42a: パーティクル直前に RenderSystem が read-only DSV へ差し替える)
        dc->OMSetRenderTargets(1, &view.rtv, view.dsv);
    }
    dc->OMSetDepthStencilState(nullptr, 0);
    dc->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
    // Wireframe (M40b) はメッシュ描画のみ — 後段 (パーティクル/ポスプロ) は solid に戻す
    if (wire) {
        dc->RSSetState(rasterizer_.Get());
    }
}

// forward_lit で描く後段 (Forward 専用不透明 2.66 / 透明 3) の固定バインド一式を張る。
// 水面・サーフェス・光パスが同じスロットを差し替えるので、後段の頭と各サーフェス描画の後に呼ぶ
// (ForwardPath::DrawUnits の restoreForwardLitBindings と同じ役目)。
// forward_lit はシャドウ t1 / IBL t3-5 / 局所シャドウアトラス t6 /
// フロクセル積分結果 t7 / 音響の残光 t8 / 見通しビット t9 を参照 (M38c + M54e + M57e + M65e)。
// s0 は光パスで IBL 用に差し替えたのでマテリアル用 (異方性) に戻す。
// ★スロットを足したら**本数も増やすこと** (増やし忘れると後段のメッシュだけが
//   前段の光パスが残したもの、または null を読む = 影が出ない/霧が抜ける)
void DeferredPath::BindForwardLitTail(const RenderView& view, const DeferredFrame& f)
{
    ID3D11DeviceContext* dc = f.dc;
    const bool froxelBound = f.froxelBound;
    const bool acousticBound = f.acousticBound;
    ID3D11Buffer* cbs[2] = { perFrameCB_.Get(), perObjectCB_.Get() };
    ID3D11Buffer* matCbs[1] = { materialCB_.Get() };
    ID3D11ShaderResourceView* fwdSrvs[9] = { view.shadowSRV,      nullptr,
                                             view.iblIrradiance,  view.iblPrefiltered,
                                             view.iblBrdfLut,     view.shadowAtlasSRV,
                                             froxelBound ? view.froxelSRV : nullptr,
                                             acousticBound ? view.acousticSRV : nullptr,
                                             acousticBound ? view.acousticFrontSRV : nullptr };
    static_assert(froxel::kForwardSrvSlot == 7, "froxel の Forward SRV は統合契約 予約 2 の t7");
    static_assert(acoustic::kGlowForwardSrvSlot == 8, "音響の Forward SRV は t8 (M65e で 7->8)");
    static_assert(acoustic::kFrontForwardSrvSlot == 9, "解析的な波面の Forward SRV は t9 (8->9)");
    dc->PSSetShaderResources(1, 9, fwdSrvs);
    // s1/s2 も戻す: 水面 (WaterPass) が同じスロットに自前のサンプラを張る
    ID3D11SamplerState* matSamplers[3] = { sampler_.Get(), shadowSampler_.Get(), iblSampler_.Get() };
    dc->PSSetSamplers(0, 3, matSamplers);
    dc->VSSetConstantBuffers(0, 2, cbs);
    dc->PSSetConstantBuffers(0, 2, cbs);
    dc->PSSetConstantBuffers(2, 1, matCbs); // forward_lit の MaterialParams
}

// forward_lit 系のアイテム 1 個を描く (Forward 専用不透明と透明後段で共有)。
// boundShader / bound は呼び出し側のループが持ち回る「直前に張ったもの」
void DeferredPath::DrawForwardLitItem(ID3D11DeviceContext* dc, const RenderItem& item, const Material& mat,
                                      const Mesh& mesh, ShaderManager& shaders, RenderResources& resources,
                                      uint64_t& boundShader, MeshBindState& bound)
{
    ShaderProgram* prog = shaders.Get(mat.shader);
    if (!prog || !prog->valid) {
        return;
    }
    if (mat.shader.value != boundShader) {
        dc->IASetInputLayout(prog->inputLayout.Get());
        dc->VSSetShader(prog->vs.Get(), nullptr, 0);
        dc->PSSetShader(prog->ps.Get(), nullptr, 0);
        boundShader = mat.shader.value;
    }
    // 後段は forward_lit をそのまま使う = ノーマルマップは Forward と同じ t2
    BindMaterialTextures(dc, resources.textures, mat, kForwardNormalSlot, bound);
    BindMeshBuffers(dc, mesh, item.mesh, bound);
    PerObjectCB po = {};
    XMStoreFloat4x4(&po.world, XMMatrixTranspose(XMLoadFloat4x4(&item.world)));
    po.baseColor = SrgbToLinear(mat.baseColor); // M38a: authored 色をリニアへ
    UploadCB(dc, perObjectCB_.Get(), po);
    UploadCB(dc, materialCB_.Get(), MakeMaterialCB(mat));
    const MeshLodLevel lodRange = mesh.LodRange(item.lod);
    dc->DrawIndexed(lodRange.indexCount, lodRange.indexStart, 0);
    prof::AddDraw(static_cast<int>(lodRange.indexCount / 3), item.lod);
}

// 2.66) Forward 専用シェーディングモデルの不透明 (RenderGeometry が f.forwardOnlyOpaqueIdx に集めたもの)。
// 光パス・スカイ・SSR の後なので SSAO / SSR / デカール / 画面速度 (TAA の再投影) は乗らない —
// spec §6.1 に記載の制限。0 件なら何も触らない (既定シーンのビット一致)
void DeferredPath::RenderForwardOnlyOpaque(const RenderView& view, const RenderQueue& queue,
                                           RenderResources& resources, ShaderManager& shaders, DeferredFrame& f)
{
    if (f.forwardOnlyOpaqueIdx.empty()) {
        return;
    }
    ID3D11DeviceContext* dc = f.dc;
    dc->OMSetRenderTargets(1, &view.rtv, view.dsv);
    dc->RSSetState(f.wire ? rasterizerWire_.Get() : rasterizer_.Get());
    dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    BindForwardLitTail(view, f);
    dc->OMSetDepthStencilState(depthOpaque_.Get(), 0);
    dc->OMSetBlendState(blendOpaque_.Get(), nullptr, 0xFFFFFFFFu);
    uint64_t boundShader = 0;
    MeshBindState bound;
    for (size_t idx : f.forwardOnlyOpaqueIdx) {
        const RenderItem& item = queue.opaque[idx];
        Material* mat = resources.materials.Get(item.material);
        Mesh* mesh = resources.meshes.GetDrawable(item.mesh);
        if (!mat || !mesh) {
            continue;
        }
        DrawForwardLitItem(dc, item, *mat, *mesh, shaders, resources, boundShader, bound);
    }
    dc->OMSetDepthStencilState(nullptr, 0);
    if (f.wire) {
        dc->RSSetState(rasterizer_.Get());
    }
}

// M79 sub-05 round 2: shader が "*.surface" の透明アイテムを 1 個描く (色エントリのみ)。
// 予約 CB (surfacePerFrameCB_/surfaceFrameCB_/surfaceWaterCB_) は RenderSurfaceForward が
// 同じ Render() 呼び出しの中で既に埋めている (M79 sub-05 round 2 でアイテム 0 件でも埋めるよう
// 変更済み) ので、ここでは MyEnginePerObject だけを詰め直せばよい。
// ForwardPath::DrawSurfaceItem と同じ名前解決バインドをそのまま使う (速度エントリは使わない)
void DeferredPath::DrawSurfaceTransparentItem(GraphicsDevice& device, const RenderItem& item,
                                              const Material& mat, const Mesh& mesh,
                                              SurfaceMaterialState& surf, ShaderManager& shaders,
                                              RenderResources& resources, const RenderView& view)
{
    ID3D11DeviceContext* dc = device.Context();
    const AssetID programId = surf.useErrorFallback ? surfaceErrorId_ : surf.surfaceProgramId;
    SurfaceProgram* prog = shaders.GetSurface(programId);
    if (!prog || !prog->valid) {
        return; // surface_error 自体が壊れている異常系。描画せず諦める (クラッシュしない)
    }

    dc->IASetInputLayout(prog->colorInputLayout.Get());
    dc->VSSetShader(prog->colorVS.Get(), nullptr, 0);
    dc->PSSetShader(prog->colorPS.Get(), nullptr, 0);
    // M79 sub-06: doubleSided は色エントリを Cull None で描く (呼び出し側が描画直後に戻す)
    if (resources.materials.GetSurfaceDoubleSided(item.material)) {
        dc->RSSetState(rasterizerCullNone_.Get());
    }

    const SurfaceEntryReflection& vsRefl = prog->colorVSReflect;
    const SurfaceEntryReflection& psRefl = prog->colorPSReflect;

    BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kPerFrameCB, surfacePerFrameCB_.Get());
    BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kSurfaceFrameCB, surfaceFrameCB_.Get());
    BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kWaterCB, surfaceWaterCB_.Get());
    BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kPerMaterialCB, surf.perMaterialGpuCB.Get());

    MyEnginePerObjectCB po = {};
    XMStoreFloat4x4(&po.world, XMMatrixTranspose(XMLoadFloat4x4(&item.world)));
    XMStoreFloat4x4(&po.prevWorld, XMMatrixTranspose(XMLoadFloat4x4(&item.prevWorld)));
    po.baseColor = SrgbToLinear(mat.baseColor);
    UploadCB(dc, surfacePerObjectCB_.Get(), po);
    BindSurfaceNamedCB(dc, vsRefl, psRefl, surface::kPerObjectCB, surfacePerObjectCB_.Get());

    // 予約テクスチャ / サンプラ (ForwardPath::DrawSurfaceItem と同じ SRV を名前で引く)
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

// 4) - 6) デバッグ表示 (RT / velocity / HZB)。既定ではどれも 1 命令も走らない
void DeferredPath::RenderDebugViews(GraphicsDevice& device, const RenderView& view, ShaderManager& shaders,
                                    DeferredFrame& f)
{
    ID3D11DeviceContext* dc = f.dc;
    const D3D11_VIEWPORT& vp = f.vp;
    const bool rtAvailable = f.rtAvailable;
    RtFrameInputs& rtIn = f.rtIn;
    RtGiResult& rtGi = f.rtGi;
    RtReflResult& rtRefl = f.rtRefl;
    ID3D11ShaderResourceView* rtShadowSrv = f.rtShadowSrv;
    const bool hzbBuilt = f.hzbBuilt;
    // ---- 4) RT デバッグ表示 (M46b): BVH の検証用に画面を丸ごと差し替える。
    //      既定 (rtDebugMode==kOff / rtScene==null) では何も起きない ----
    if (view.rtDebugMode != rtdebug::kOff && rtAvailable) {
        // GI 系・影・反射の表示の入力は 1.7 で撃った結果。
        // ここで撃ち直すと同じフレームで履歴が 2 回進むので絶対に呼ばない
        view.rtPasses->RenderDebug(device, shaders, view, rtIn, rtGi, rtShadowSrv, rtRefl);
        // パーティクル後段のために RTV+DSV を戻す (ブリットが RTV のみに差し替えたため)
        dc->OMSetRenderTargets(1, &view.rtv, view.dsv);
        dc->OMSetDepthStencilState(nullptr, 0);
        dc->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
    }

    // ---- 5) velocity の可視化 (M55c)。既定 (velocityDebug==0) では 1 命令も走らない ----
    if (view.velocityDebug != 0) {
        ShaderProgram* velDbg = shaders.Get(velocityDebugShader_);
        if (velDbg && velDbg->valid) {
            VelocityDebugCB vd = {};
            vd.dstSize[0] = static_cast<float>(view.width);
            vd.dstSize[1] = static_cast<float>(view.height);
            vd.pxRange = kVelocityDebugPxRange;
            UploadCB(dc, velocityDebugCB_.Get(), vd);
            // GBuffer を SRV で読むので深度は外す (光パスと同じ作法)
            dc->OMSetRenderTargets(1, &view.rtv, nullptr);
            dc->RSSetViewports(1, &vp);
            ID3D11Buffer* vdCbs[1] = { velocityDebugCB_.Get() };
            dc->PSSetConstantBuffers(0, 1, vdCbs);
            ID3D11ShaderResourceView* velSrv[1] = { gbVelocity_.SRV() };
            dc->PSSetShaderResources(0, 1, velSrv);
            dc->IASetInputLayout(nullptr);
            dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            dc->OMSetDepthStencilState(depthDisabled_.Get(), 0);
            dc->OMSetBlendState(blendOpaque_.Get(), nullptr, 0xFFFFFFFFu);
            dc->VSSetShader(velDbg->vs.Get(), nullptr, 0);
            dc->PSSetShader(velDbg->ps.Get(), nullptr, 0);
            dc->Draw(3, 0);
            ID3D11ShaderResourceView* velNull[1] = {};
            dc->PSSetShaderResources(0, 1, velNull); // 次フレームで RTV に戻すため解除
            // パーティクル後段のために RTV+DSV と状態を戻す (RT デバッグ表示と同じ後始末)
            dc->OMSetRenderTargets(1, &view.rtv, view.dsv);
            dc->OMSetDepthStencilState(nullptr, 0);
            dc->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
        }
    }

    // ---- 6) HZB の可視化 (M56c)。既定 (hzbDebug==0) では 1 命令も走らない。
    //      ★条件は **hzbDebug** であって hzbOn ではない。hzbOn は SSR の要求も or で
    //        含むので、hzbOn で判定すると **--ssr を付けただけで画面が
    //        HZB の可視化に置き換わる** (実際に踏んだ) ----
    //      hzbDebugMax != 0 のときは min-Z ではなくオクルージョンの max-Z ピラミッドを出す
    //      (落とした物の AABB は RenderSystem が線パスで重ねる) ----
    if (view.hzbDebug != 0) {
        if (view.hzbDebugMax != 0) {
            const HzbPass* maxPyramid = f.occlusionRan ? occlusion_.DebugPyramid(view.viewKey) : nullptr;
            if (maxPyramid != nullptr) {
                hzbDebug_.Render(device, shaders, view, *maxPyramid, view.hzbDebug);
            }
        } else if (hzbBuilt && hzb_.SRV() != nullptr) {
            hzbDebug_.Render(device, shaders, view, hzb_, view.hzbDebug);
        }
    }
}

} // namespace mye
