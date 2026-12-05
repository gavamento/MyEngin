// VFX (M29c): Sprite / Trail / TextMesh のワールド空間クアッド描画。
// 頂点は CPU 構築済みのワールド座標。色 * テクスチャを出力 (アルファブレンド、深度書き込み無し)。
// Sprite は画像 or 白、Trail は白、TextMesh はフォントアトラス (rgb=1, a=カバレッジ) をバインド。
// フォグ (M32c / M57追補): VFX クアッドは透明メッシュと同じ「深度を持つ alpha 合成のサーフェス」なので、
// forward_lit.hlsl と同じ共有の ApplyFog とフロクセルを通す (式を別に持たない)

#include "common.hlsli"        // M57追補: ApplyFog (register 宣言ゼロなので衝突しない)
#include "froxel_common.hlsli" // M57追補: 受け持ちの分け方と合成 (同上)
#include "ground_fog.hlsli" // M96: 地面の霧 (b6 / b7 / t32 / t33 / s8 を宣言する)

cbuffer VfxCB : register(b0)
{
    float4x4 gViewProj; // transpose(view*proj) — 既存の「転置してアップロード」規約
    float3   gCameraPos;
    int      gFogMode;    // -1=off / 0=linear 1=exp 2=exp2
    float3   gFogColor;
    float    gFogDensity;
    float    gFogStart;
    float    gFogEnd;
    float2   _pad;
    // ---- M57追補: M43a のハイトフォグ + 太陽インスキャッタ (末尾 append) ----
    // 0/0 なら ApplyFog は距離フォグだけの式 (M29d) に潰れる
    float    gFogHeightFalloff;
    float    gFogBaseHeight;
    float    gFogInscatterIntensity;
    float    gFogInscatterPower;
    float3   gSunDirection; // 光の進行方向 (正規化)
    float    _pad1;
    float3   gSunColor;     // リニア・強度込み
    float    _pad2;
    // ---- M57追補: フロクセル (0 = ApplyFog だけの経路へ厳密に落ちる分岐を持つ) ----
    int      gFroxelEnabled;
    float    gFroxelNearZ;
    float    gFroxelFarZ;
    float    gFroxelSlices;
    float2   gFroxelScreenSize; // SV_Position → uv
    float2   _pad3;
};

struct VSIn
{
    float3 pos : POSITION; // ワールド座標
    float2 uv : TEXCOORD;
    float4 color : COLOR;
};

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR;
    // M57追補: フォグ用の補間子は posW + viewZ。
    //   ・posW  … ApplyFog / FroxelFogOrigin 用。距離は PS で毎ピクセル計算する (forward_lit と同じ)
    //   ・viewZ … フロクセルのスライス座標 (= clip.w)。★PS の SV_Position.w は 1/w なので別の補間子で運ぶ
    float3 posW  : TEXCOORD1;
    float  viewZ : TEXCOORD2;
};

VSOut VSMain(VSIn i)
{
    VSOut o;
    o.pos = mul(float4(i.pos, 1.0), gViewProj);
    o.uv = i.uv;
    o.color = i.color;
    o.posW = i.pos; // VSIn::pos は既にワールド座標 (CPU 側でビルボード展開済み)
    o.viewZ = o.pos.w;
    return o;
}

Texture2D    gTex           : register(t0);
Texture3D    gFroxelVolume  : register(t1); // M57追補 (rgb=積算内向き散乱 / a=透過率)
SamplerState gSamp          : register(s0); // バッチごとに LINEAR / POINT が入れ替わる
// ★フロクセル専用に s1 を取る。s0 を流用しない (内蔵ビットマップフォントの TextMesh バッチでは s0 が POINT に
//   化け、ボリュームが最近傍サンプルになる)。オブジェクトは増やしていない (samplerLinear_ の相乗り)
SamplerState gFroxelSampler : register(s1);

float4 PSMain(VSOut i) : SV_TARGET
{
    float4 col = i.color * gTex.Sample(gSamp, i.uv);
    // M96: 地面の霧。外側の大気 (下の解析フォグ / フロクセル) より先に掛ける
    col.rgb = GroundFogComposite(col.rgb, i.posW, i.pos.xy);
    // ---- 大気散乱 (M29d + M43a、M57追補 でフロクセルと分担)。forward_lit.hlsl と同じ形 ----
    if (gFroxelEnabled != 0)
    {
        // 解析フォグの起点を「視線がグリッドを出る点」まで押し出す (グリッド内なら ApplyFog が恒等)
        col.rgb = ApplyFog(col.rgb, gFogColor, gFogMode, gFogDensity, gFogStart, gFogEnd,
                           FroxelFogOriginFor((float)gFroxelEnabled, gCameraPos, i.posW, i.viewZ, gFroxelFarZ), i.posW,
                           gFogHeightFalloff, gFogBaseHeight, gSunDirection, gSunColor,
                           gFogInscatterIntensity, gFogInscatterPower);
        // 加算経路が無い (ブレンドは SRC_ALPHA/INV_SRC_ALPHA の 1 種だけ) ので alpha 版 (scene·T + inscatter)
        col.rgb = FroxelComposite(gFroxelVolume, gFroxelSampler, i.pos.xy, gFroxelScreenSize,
                                  i.viewZ, gFroxelSlices, gFroxelNearZ, gFroxelFarZ, col.rgb);
    }
    else
    {
        col.rgb = ApplyFog(col.rgb, gFogColor, gFogMode, gFogDensity, gFogStart, gFogEnd,
                           gCameraPos, i.posW, gFogHeightFalloff, gFogBaseHeight, gSunDirection,
                           gSunColor, gFogInscatterIntensity, gFogInscatterPower);
    }
    return col;
}
