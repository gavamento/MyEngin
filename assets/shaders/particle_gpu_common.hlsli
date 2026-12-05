// GPU パーティクルの共通定義 (emit / sim / render で共有)

// M55a: LinearizeDepth を共有するために include する (common.hlsli は register 宣言を持たない)。
// PerturbNormal (ddx/ddy) を含むが cs_5_0 でも通る (D3DCompile は未使用関数を検証前に落とす)
#include "common.hlsli"

struct GpuParticle
{
    float3 pos;
    float  life;     // 残り秒
    float3 vel;
    float  invLife;  // 1/寿命
    float  size0;
    // ---- M63a: 放出時に決まる不変データ (構造体は 48B = StructureByteStride)。sim CS は触らない ----
    float  rot0;   // 初期回転角 [rad]
    float  rotVel; // 角速度 [rad/s]
    float  flipU;  // フリップブック開始位相 [0,1) (M63c)
};

cbuffer GpuParticleCB : register(b0)
{
    float4 gGravityWind;   // xyz = gravity+wind, w = dt
    float4 gParams;        // x = emitCount, y = turbulence, z = sizeEndScale, w = capacity
    float4 gColorBegin;
    float4 gColorEnd;
    float4 gParams2;       // M42b: x = softFade (0=off), y = nearZ, z = farZ / w = 予約
    float4 gParams3;       // M42c: x = useTexture, y = flipTilesX, z = flipTilesY, w = flipCycles
    // ---- M42e: 深度バッファ衝突 (GPU バックエンド限定の見た目効果。sim CS のみ参照) ----
    float4x4 gCollViewProj;    // transpose 済み (mul(float4, M) 規約は gViewProj と同じ)
    float4x4 gCollInvViewProj; // transpose 済み
    float4 gCollParams;        // x = enabled, y = restitution, z = 追加 thickness, w = friction
    float4 gCollScreen;        // xy = 画面サイズ (px), z = nearZ, w = farZ
    // ---- M61d: カールノイズ乱流 (sim CS のみ参照。末尾 append。C++ 側 GpuParticleCB::params4 と一致) ----
    float4 gParams4;           // x = turbulenceMode, y = noiseFrequency, z = noiseSpeed,
                               // w = noiseTime (ageTicks * dt — 実時間ではない)
    // ---- M42追補: 多点グラデーション (末尾 append。C++ 側 GpuParticleCB と一致。描画 VS だけが読む) ----
    // colorMid* は alpha (w) も持つ
    float4 gColorMid1;
    float4 gColorMid2;
    float4 gParams5;           // x = colorMidT1, y = colorMidT2, z = sizeMidScale, w = sizeMidT
    // ---- M63c: フリップブック (末尾 append。C++ 側 GpuParticleCB と一致) ----
    // 描画 VS (x/y/z) と PS (x/w) が読む。
    // ★x が 0 のとき PS は VS の flip を読まず、その場で age から作る
    //   (VS の値はラスタライザ補間を通らない別物)。
    // ★w (2 コマ補間) は x が 0 のとき必ず 0 (C++ 側が useFlip でゲートしている)
    float4 gParams6;           // x = flipMode, y = flipFps, z = flipRandomStart, w = flipBlend
    // ---- M63d: ライティング (末尾 append。C++ 側 GpuParticleCB と一致) ----
    // 描画の VS (x が 1) と PS (x が 2) が読む。
    // ★x が 0 のとき VS も PS も ParticleLightAt を 1 度も呼ばない。
    // ★ライト配列はこの CB に入れない (エミッタごと tick ごとに上がる CB)。
    //   ライトは b2 の ParticleLightCB で 1 回だけ上げる
    float4 gParams7;           // x = lightingMode, y = lightWrap, z = lightIntensity,
                               // w = lightReceiveShadow
    // ---- M63e: 深度衝突の拡張 (末尾 append。C++ 側 GpuParticleCB と一致。sim CS だけが読む) ----
    // 反射の 4 引数は gCollParams、こちらは「反射しない側」= 寿命損失と解析床。
    // z (解析床) は gCollParams.x (深度衝突) と独立したゲート
    float4 gCollParams2;       // x = collisionLifeLoss, y = 予約,
                               // z = floorEnabled, w = floorY
};

// ---- M63e: sim CS の深度衝突が使う式 ----
// C++ ミラー: ParticleCurves.h の ParticleClipToUv / ReflectWithFriction (selftest 対象)。変更は必ず両方同時に

// クリップ座標 -> スクリーン UV。背面 (w<=0) は false = 衝突判定しない
bool ParticleClipToUv(float4 clip, out float2 uv)
{
    uv = float2(0.0f, 0.0f);
    if (clip.w <= 0.0f) {
        return false;
    }
    uv = float2((clip.x / clip.w) * 0.5f + 0.5f, 0.5f - (clip.y / clip.w) * 0.5f);
    return true;
}

// 反射 + 反発 + 接線摩擦。★friction=0 は早期 return で純反射へ落とす (代数的には同じでも演算列が違うので、
//   摩擦 0 のエミッタの絵をビット保存する条件)
float3 ReflectWithFriction(float3 vel, float3 n, float restitution, float friction)
{
    if (friction <= 0.0f) {
        return reflect(vel, n) * restitution;
    }
    const float3 vn = dot(vel, n) * n;               // 法線成分
    const float t = restitution * (1.0f - min(friction, 1.0f)); // 接線成分の係数
    return (vel - vn) * t - vn * restitution;
}
