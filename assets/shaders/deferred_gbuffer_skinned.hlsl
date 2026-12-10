// Deferred ジオメトリパス スキニング版 (M18)。VS だけが deferred_gbuffer と異なる。
// PS / cbuffer / テクスチャは deferred_gbuffer.hlsl と同一 — 変更時は両方を更新すること。

#include "common.hlsli" // PerturbNormal (M17.3)

// RenderTypes.h の mye::kMaxBones と同値 (規則 9 が照合)
#define MYE_MAX_BONES 128

cbuffer PerFrame : register(b0)
{
    float4x4 gViewProj;
    float3   gCameraPos;
    float    _pad0;
};

cbuffer PerObject : register(b1)
{
    float4x4 gWorld;
    float4   gBaseColor;
    int      gInstanceBase; // 未使用 (レイアウト互換のための宣言)
    float    gRtReceiver;   // 汎用タグ: RT を受けるか (deferred_gbuffer.hlsl と同じ)
};

cbuffer MaterialParams : register(b2)
{
    float  gMetallic;
    float  gRoughness;
    int    gHasNormal; // 0=ノーマルマップ無し (幾何法線をそのまま使う)
    float  gEmissive; // M46i: 自己発光の強さ (0 = 発光なし)
    int    gShadingModel; // MYE_SHADING_* (MeshBind.h の MaterialCB 2 行目)
    int    gHasOrm;       // 0=金属度・粗さテクスチャ無し (MeshBind.h の MaterialCB.hasOrm)
    int2   _shadingPad;
};

// ボーンパレット (M18)。各行列 = transpose(inverseBind * jointWorld) (行ベクトル規約)。
cbuffer BonePalette : register(b3)
{
    float4x4 gBones[MYE_MAX_BONES];
};

// M55c: 画面速度 (GBuffer RT4) 用。詳細は deferred_gbuffer.hlsl と同じ。
// v1 制限: 前フレームのボーンパレットを持たないので、前フレーム位置は「今フレームのスキニング済み
// ローカル座標 × 前フレームの world」で作る = ボーン変形ぶんの速度は 0
cbuffer VelocityParams : register(b4)
{
    float4x4 gPrevViewProj;
    float4x4 gPrevWorld;
    float2   gJitterNdc;
    int      gVelocityValid;
    float    _velPad;
};

Texture2D    gAlbedoTex : register(t0);
Texture2D    gNormalTex : register(t1);
Texture2D    gOrmTex    : register(t2); // glTF metallicRoughness (G=粗さ、B=金属度、リニア)
SamplerState gSampler   : register(s0);

struct VSIn
{
    float3 pos     : POSITION;
    float3 normal  : NORMAL;
    float2 uv      : TEXCOORD0;
    uint4  bones   : BLENDINDICES;
    float4 weights : BLENDWEIGHT;
};

struct VSOut
{
    float4 pos     : SV_Position;
    float3 normalW : NORMAL;
    float2 uv      : TEXCOORD0;
    float3 posW    : TEXCOORD1;
    float4 curClip  : TEXCOORD2; // M55c
    float4 prevClip : TEXCOORD3;
};

VSOut VSMain(VSIn v)
{
    VSOut o;
    float3 localPos = v.pos;
    float3 localNrm = v.normal;
    const float wsum = v.weights.x + v.weights.y + v.weights.z + v.weights.w;
    if (wsum > 1e-4f) {
        const float4 p = float4(v.pos, 1.0f);
        float3 sp = mul(p, gBones[v.bones.x]).xyz * v.weights.x;
        sp += mul(p, gBones[v.bones.y]).xyz * v.weights.y;
        sp += mul(p, gBones[v.bones.z]).xyz * v.weights.z;
        sp += mul(p, gBones[v.bones.w]).xyz * v.weights.w;
        float3 sn = mul(v.normal, (float3x3)gBones[v.bones.x]) * v.weights.x;
        sn += mul(v.normal, (float3x3)gBones[v.bones.y]) * v.weights.y;
        sn += mul(v.normal, (float3x3)gBones[v.bones.z]) * v.weights.z;
        sn += mul(v.normal, (float3x3)gBones[v.bones.w]) * v.weights.w;
        localPos = sp;
        localNrm = sn;
    }
    const float4 posW = mul(float4(localPos, 1.0f), gWorld);
    o.pos = mul(posW, gViewProj);
    o.normalW = normalize(mul(localNrm, (float3x3)gWorld));
    o.uv = v.uv;
    o.posW = posW.xyz;
    o.curClip = o.pos;
    // localPos は「今フレームの」スキニング結果 (v1 制限。上の cbuffer コメント参照)
    o.prevClip = mul(mul(float4(localPos, 1.0f), gPrevWorld), gPrevViewProj);
    return o;
}

struct PSOut
{
    float4 albedo   : SV_Target0;
    float4 normal   : SV_Target1;
    float4 position : SV_Target2;
    float4 material : SV_Target3;
    float2 velocity : SV_Target4; // M55c
};

// --- 以下 PS は deferred_gbuffer.hlsl と同一 ---
PSOut PSMain(VSOut i)
{
    PSOut o;
    float3 n = normalize(i.normalW);
    if (gHasNormal != 0) {
        const float3 tsN = gNormalTex.Sample(gSampler, i.uv).xyz * 2.0f - 1.0f;
        n = PerturbNormal(n, i.posW, i.uv, tsN);
    }
    const float4 albedo = gAlbedoTex.Sample(gSampler, i.uv) * gBaseColor;
    o.albedo = float4(albedo.rgb, 1.0f);
    o.normal = float4(n * 0.5f + 0.5f, 1.0f);
    o.position = float4(i.posW, EncodeShadingModelW(gShadingModel)); // w: 1 + シェーディングモデル (>= 0.5 = ジオメトリ有り)
    // glTF の規定: 係数 × テクスチャ (G=粗さ、B=金属度)
    float metallic = gMetallic;
    float roughness = gRoughness;
    if (gHasOrm != 0) {
        const float2 mr = gOrmTex.Sample(gSampler, i.uv).bg;
        metallic *= mr.x;
        roughness *= mr.y;
    }
    if (gHasNormal != 0) {
        roughness = SpecularAARoughness(n, roughness); // 細かい法線マップのハイライトのちらつきを抑える (M110)
    }
    o.material = float4(metallic, roughness, EncodeEmissive(gEmissive), gRtReceiver);
    o.velocity = (gVelocityValid != 0) ? ComputeVelocityUv(i.curClip, i.prevClip, gJitterNdc)
                                       : float2(0.0f, 0.0f);
    return o;
}
