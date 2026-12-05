// 地形の Deferred ジオメトリパス (M58c、spec §6.5)。GBuffer へ直接書く。
// 背景: docs/history/shaders-core-platform.md「deferred_terrain.hlsl — RT4 に 0 を書く」
// Deferred の不透明パスは material->shader を見ないので、TerrainPass が本ファイルを直接 bind する。
// b0 はホストパス (DeferredPath) が張った PerFrame の前半 (viewProj / cameraPos) だけを宣言して読む。
// ★地形固有の値は b4 (b1-b3 を張り替えると後段の透明描画が地形の CB を読む。正本は TerrainPass.h の
//   kTerrainObjectCbSlot)。b4 の中身とブレンド本体は terrain_common.hlsli (forward_terrain.hlsl と共有)。
// GBuffer は 5 枚 (RT4 = velocity、M55c)。地形は RT4 に常に 0 を書く (理由は PSOut の velocity)

#include "common.hlsli"         // EncodeEmissive (gbMaterial.b の符号化規約) / PerturbNormal
#include "terrain_common.hlsli" // M58d: b4 の TerrainObject + t20.. のレイヤ + ブレンド本体
#include "terrain_trail.hlsli"  // M96 sub-13: 跡 (地面の霧が全 PS に張る b6 / t32 / t33 / s8 を読む)

cbuffer PerFrame : register(b0)
{
    float4x4 gViewProj;
    float3   gCameraPos;
    float    _pad0;
};

// s0 = 異方性 WRAP (レイヤの繰り返し)、s2 = LINEAR CLAMP (スプラット)。どちらもホストが張ったものを借りる
SamplerState gLayerSampler : register(s0);
SamplerState gSplatSampler : register(s2);

struct VSIn
{
    float3 pos    : POSITION;
    float3 normal : NORMAL;
    float2 uv     : TEXCOORD0;
};

struct VSOut
{
    float4 pos     : SV_Position;
    float3 normalW : NORMAL;
    float2 uv      : TEXCOORD0;
    float3 posW    : TEXCOORD1;
};

VSOut VSMain(VSIn v)
{
    VSOut o;
    const float4 posW = mul(float4(v.pos, 1.0f), gTerrainWorld);
    o.pos = mul(posW, gViewProj);
    o.normalW = normalize(mul(v.normal, (float3x3)gTerrainWorld));
    o.uv = v.uv;
    o.posW = posW.xyz;
    return o;
}

struct PSOut
{
    float4 albedo   : SV_Target0; // rgb = albedo, a = 1 (ジオメトリ有り)
    float4 normal   : SV_Target1; // ワールド法線 *0.5+0.5 (R10G10B10A2)
    float4 position : SV_Target2; // ワールド座標 (R16G16B16A16_FLOAT)
    float4 material : SV_Target3; // r=metallic g=roughness b=emissive/MYE_EMISSIVE_MAX
    // M55c: GBuffer 5 枚目 = 画面速度。地形は動かないので常に 0。
    // ★書かずに済ませない (SV_Target4 を持たない PS だと RT4 に前の不透明の速度が残り、地形だけゴーストする)
    float2 velocity : SV_Target4;
};

PSOut PSMain(VSOut i)
{
    PSOut o;
    // 頂点法線は TerrainSystem が地形全体の texel 座標で中心差分を取ったもの (チャンク境界で食い違わない)。
    // ここへレイヤの法線マップを重ねる。TBN は PerturbNormal が画面微分から組む (基準 UV はタイリング前の i.uv)
    const float3 nGeom = normalize(i.normalW);
    TerrainSurfaceSample surf = SampleTerrainSurface(gLayerSampler, gSplatSampler, i.uv);
    float3 n = PerturbNormal(nGeom, i.posW, i.uv, normalize(surf.normalTS));
    // M96 sub-13: 跡 (強さ 0 = 何もしない)。Forward と同じ式
    ApplyTerrainTrail(i.posW, surf.albedo, n);

    o.albedo = float4(surf.albedo, 1.0f);
    o.normal = float4(n * 0.5f + 0.5f, 1.0f);
    o.position = float4(i.posW, 1.0f);
    // a = RT を受けるか (TerrainPass が surfaceParams.z に入れる。汎用タグ)
    o.material = float4(gTerrainSurface.x, gTerrainSurface.y, EncodeEmissive(0.0f), gTerrainSurface.z);
    o.velocity = float2(0.0f, 0.0f); // M55c: 静的地形の画面速度は 0
    return o;
}
