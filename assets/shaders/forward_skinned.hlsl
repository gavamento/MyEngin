// Forward パス スキニング版 (M18)。VS だけが forward_lit と異なる (GPU スキニング)。
// PS / cbuffer / テクスチャは forward_lit.hlsl と同一 — 変更時は両方を更新すること。
// エントリ: VSMain / PSMain (ShaderManager の規約)

#include "common.hlsli"
// M57e: フロクセルのサンプル座標と合成 (register 宣言を持たないヘッダなので衝突しない)
#include "froxel_common.hlsli"
#include "acoustic_common.hlsli" // M65e: 残光の式の正本
#include "ground_fog.hlsli"       // M96: 地面の霧 (b6 / b7 / t32 / t33 / s8 を宣言する)

// RenderTypes.h の mye::kMaxBones と必ず一致させること (check_rules.ps1 規則 9 が検査)
#define MYE_MAX_BONES 128

cbuffer PerFrame : register(b0)
{
    float4x4 gViewProj;
    float3   gCameraPos;
    int      gLightCount;
    float3   gAmbient;
    float    _pad0;
    Light    gLights[MAX_LIGHTS];
    float4x4 gShadowVP;      // transpose(lightView*lightProj)
    float    gShadowTexel;   // 1/解像度
    int      gShadowEnabled; // 0=影無効
    float2   _pad1;
    // ---- フォグ (M29d、末尾 append。forward_lit と同一レイアウト) ----
    float3   gFogColor;
    int      gFogMode; // -1=無効
    float    gFogDensity;
    float    gFogStart;
    float    gFogEnd;
    float    _fogPad;
    // ---- IBL (M38c、末尾 append) ----
    int      gIblEnabled;
    float    gIblSpecMips;
    float2   _iblPad;
    // ---- CSM (M38d、末尾 append)。gShadowVP はカスケード 0 ----
    float4x4 gShadowVP12[2];
    float4   gCascadeInfo; // xyz = split far 境界 / w = カスケード数
    // ---- M43a: ハイトフォグ + 太陽インスキャッタ (末尾 append。既定 = 恒等) ----
    float    gFogHeightFalloff;      // 0 = 高さ一様 (従来)
    float    gFogBaseHeight;
    float    gFogInscatterIntensity; // 0 = 無効
    float    gFogInscatterPower;
    float3   gSunDirection;          // 光の進行方向 (正規化)
    float    _fogPad2;
    float3   gSunColor;              // リニア・強度込み (平行光無し = 黒 + intensity 0)
    float    _fogPad3;
    // ---- M54e: 局所ライトのシャドウアトラス (末尾 append)。forward_lit.hlsl と同一 ----
    int      gShadowAtlasEnabled;
    float    gShadowAtlasTexel; // 1/アトラス解像度
    float2   _atlasPad;
    ShadowTile gShadowTiles[MYE_MAX_SHADOW_TILES];
    // ---- M57e: フロクセル・ボリュメトリック (末尾 append)。forward_lit.hlsl と同一 ----
    int      gFroxelEnabled;
    float    gFroxelNearZ;
    float    gFroxelFarZ;
    float    gFroxelSlices;
    float4   gFroxelViewZRow;
    float2   gFroxelScreenSize;
    float2   _froxelPad;
    // ---- M65e: 音響の残光ボリューム (末尾 append)。forward_lit.hlsl と同一 (形は AcousticCB) ----
    float4   gAcousticGridMin; // xyz = セル(0,0,0) の最小角のワールド座標
    float4   gAcousticInvSize; // xyz = 1/(dim*cellSize)
    float4   gAcousticParams;  // x=強さ y=法線押し出し[m] z=面の色の混ぜ具合 w=有効
    // ---- 「描画だけ円」(末尾 append)。forward_lit.hlsl と同一 ----
    float4   gAcousticFront;   // x=残光の残存率/tick y=cellSize z=有効 w=波の数
    float4   gAcousticWaves[MYE_ACOUSTIC_WAVE_SLOTS * 2]; // [2s]=(原点,半径) [2s+1]=(振幅,上限,tick/m,名残)
};

cbuffer PerObject : register(b1)
{
    float4x4 gWorld;
    float4   gBaseColor;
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

Texture2D                gAlbedo        : register(t0);
Texture2DArray           gShadowMap     : register(t1); // M38d: CSM カスケード配列
Texture2D                gNormalTex     : register(t2);
TextureCube              gIblIrradiance : register(t3); // M38c
TextureCube              gIblPrefiltered: register(t4);
Texture2D                gIblBrdfLut    : register(t5);
Texture2D                gShadowAtlas   : register(t6); // M54e (局所ライトの深度アトラス)
Texture3D                gFroxelVolume  : register(t7); // M57e (rgb=積算内向き散乱 / a=透過率)
Texture2D                gOrmTex        : register(t10); // glTF metallicRoughness (G=粗さ、B=金属度、リニア)。t8-9 は音響
// M65e: 残光ボリューム。番号の正本は acoustic_common.hlsli の MYE_ACOUSTIC_FWD_SRV_SLOT
// (Forward の SRV 本数と剥がし忘れの注意も同 hlsli)
Texture3D                gAcousticGlow  : MYE_ACOUSTIC_REG(MYE_ACOUSTIC_FWD_SRV_SLOT);
// 「描画だけ円」の見通しビット (Load で読む整数テクスチャ。番号の正本は同 hlsli)
Texture3D<uint> gAcousticFrontMask : MYE_ACOUSTIC_REG(MYE_ACOUSTIC_FRONT_FWD_SRV_SLOT);
SamplerState             gSampler       : register(s0);
SamplerComparisonState   gShadowSampler : register(s1);
SamplerState             gIblSampler    : register(s2); // LINEAR/CLAMP (M38c)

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
};

VSOut VSMain(VSIn v)
{
    VSOut o;
    float3 localPos = v.pos;
    float3 localNrm = v.normal;
    const float wsum = v.weights.x + v.weights.y + v.weights.z + v.weights.w;
    if (wsum > 1e-4f) {
        // 行ベクトル規約: skinnedPos = sum_i weight_i * (pos * gBones[idx_i])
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
    return o;
}

// --- 以下 PS は forward_lit.hlsl と同一 ---
float4 PSMain(VSOut i) : SV_Target
{
    float3 n = normalize(i.normalW);
    if (gHasNormal != 0) {
        const float3 tsN = gNormalTex.Sample(gSampler, i.uv).xyz * 2.0f - 1.0f;
        n = PerturbNormal(n, i.posW, i.uv, tsN);
    }
    const float4 albedo = gAlbedo.Sample(gSampler, i.uv) * gBaseColor;
    float dirShadow = 1.0f;
    if (gShadowEnabled != 0) {
        dirShadow = SampleShadowCSM(gShadowMap, gShadowSampler, gShadowVP, gShadowVP12[0],
                                    gShadowVP12[1], (int)gCascadeInfo.w, i.posW, gShadowTexel);
    }
    // M54e: 局所ライトの影 (Deferred と同一の関数 = 両経路の絵が一致する)
    float localShadow[MAX_LIGHTS];
    ResolveLocalShadows(gShadowAtlas, gShadowSampler, gShadowTiles, gLights, gLightCount,
                        gShadowAtlasEnabled, i.posW, gShadowAtlasTexel, localShadow);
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
    float3 color = ApplyLightingModel(gShadingModel, albedo.rgb, n, i.posW, gCameraPos, metallic, roughness,
                                 gAmbient, gLights, gLightCount, dirShadow, localShadow,
                                 gIblEnabled, gIblSpecMips, gIblIrradiance, gIblPrefiltered,
                                 gIblBrdfLut, gIblSampler, 1.0f); // SSAO は Deferred のみ
    // M46i: 自己発光 (フォグより前)。gEmissive=0 なら加算項がちょうど 0
    color += albedo.rgb * gEmissive;
    // ---- M65e: 音響の残光 (w == 0 で従来とビット恒等)。足す位置とサンプラの正本: acoustic_common.hlsli ----
    if (gAcousticParams.w != 0.0f) {
        const float glow = AcousticSample(gAcousticGlow, gIblSampler, i.posW, n,
                                          gAcousticGridMin.xyz, gAcousticInvSize.xyz,
                                          gAcousticParams.y);
        // 解析的な波面 (円) と max 合成。gAcousticFront.z = 0 なら従来とビット恒等
        const float front = (gAcousticFront.z != 0.0f)
            ? AcousticFront(gAcousticFrontMask, i.posW, n, gAcousticGridMin.xyz, gAcousticInvSize.xyz,
                            gAcousticParams.y, gAcousticFront, gAcousticWaves)
            : 0.0f;
        color += AcousticRadiance(max(glow, front), gAcousticParams.x, albedo.rgb, gAcousticParams.z);
    }
    // M96: 地面の霧。外側の大気 (下の解析フォグ / フロクセル) より先に掛ける
    color = GroundFogComposite(color, i.posW, i.pos.xy);
    // 大気散乱 (M29d + M43a、M57e でフロクセルと分担)。forward_lit.hlsl と同一の分岐
    if (gFroxelEnabled != 0) {
        const float fviewZ = dot(float4(i.posW, 1.0f), gFroxelViewZRow);
        color = ApplyFog(color, gFogColor, gFogMode, gFogDensity, gFogStart, gFogEnd,
                         FroxelFogOriginFor((float)gFroxelEnabled, gCameraPos, i.posW, fviewZ, gFroxelFarZ), i.posW,
                         gFogHeightFalloff, gFogBaseHeight, gSunDirection, gSunColor,
                         gFogInscatterIntensity, gFogInscatterPower);
        color = FroxelComposite(gFroxelVolume, gIblSampler, i.pos.xy, gFroxelScreenSize, fviewZ,
                                gFroxelSlices, gFroxelNearZ, gFroxelFarZ, color);
    } else {
        color = ApplyFog(color, gFogColor, gFogMode, gFogDensity, gFogStart, gFogEnd,
                         gCameraPos, i.posW, gFogHeightFalloff, gFogBaseHeight, gSunDirection,
                         gSunColor, gFogInscatterIntensity, gFogInscatterPower); // M29d+M43a
    }
    return float4(color, albedo.a);
}
