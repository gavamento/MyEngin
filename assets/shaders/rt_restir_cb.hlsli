// M67d: ReSTIR 反射の配管側の共有部品 — 定数バッファ (b3) の唯一の宣言と、それを読む小さなヘルパ。
// rt_refl.cs.hlsl と rt_refl_restir_spatial.cs.hlsl が共有する (宣言を写経すると CB が丸ごとずれる)。
// 数式は rt_restir_common.hlsli 側 (RtMath.h の 1:1 ミラーなので、CB を知っている関数を混ぜない)。
// C++ ミラー: RtPasses.cpp の `struct RtRestirCB` (static_assert でサイズを固定)。
// 配列長 gRsClass[MYE_RT_REFL_CLASS_COUNT] は規則 9 が C++ の kRtReflClassCount と照合する

#ifndef MYE_RT_RESTIR_CB_INCLUDED
#define MYE_RT_RESTIR_CB_INCLUDED

#ifndef MYE_RT_RESTIR_COMMON_INCLUDED
#error "rt_restir_cb.hlsli は rt_common.hlsli → rt_restir_common.hlsli の後に include すること"
#endif

cbuffer RtRestirCB : register(b3)
{
    float4x4 gRsPrevViewProj; // 前フレームの viewProj (転置済み、mul(row, M) 規約)
    float3 gRsPrevCameraPos;
    int gRsOn;             // 0 = ReSTIR を使わない (rt_refl は 1spp 反射だけを書いて抜ける)
    float3 gRsCameraPos;   // 今フレームのカメラ位置 (V の出所)
    int gRsSpatialOn;      // 空間再利用 (M67f)
    float2 gRsOutSize;     // reservoir の解像度 (= 反射バッファの内部解像度)
    float2 gRsGbSize;      // G-Buffer の解像度 (フル)
    int gRsVisRay;         // 候補の可視レイ (M67f)
    int gRsHistValid;      // 0 = 前フレームの reservoir が無い (初回 / リサイズ / 不連続)
    int gRsUseVelocity;    // 1 = 履歴 UV を GBuffer RT4 (画面速度) から作る (M67e)
    int gRsClassOverride;  // -1 = off (M67f)
    // 未使用の枠 (旧 gRsFrameIndex)。フレーム番号は ReSTIR に混ぜない。
    // 枠を残しているのは C++ の 240 B / gRsClass の offsetof 160 を動かさないため
    uint gRsPad1;
    float gRsDepthThreshold;  // 再投影の妥当性 (kRtTemporal* の流用)
    float gRsNormalThreshold;
    float gRsJacobianMax;  // これと逆数の外の J は候補ごと棄却 (kRtRestirJacobianMax)
    float gRsRadiusAlphaRef; // 半径を α で縮める基準 (M67f。kRtRestirRadiusAlphaRef)
    // ★明示パディング。float4 配列は 16 バイト境界からしか始まらない (省くと C++ と 12 バイトずれる)
    float3 gRsPad0;
    // クラス別の再利用パラメータ (x = 半径 px / y = タップ数 / z = M 上限 / w = 予備)。
    // ★C++ の offsetof(RtRestirCB, classTable) == 160 と一致 (RtPasses.cpp の static_assert が門番)。
    //   前に float を足すときは両方直す
    float4 gRsClass[MYE_RT_REFL_CLASS_COUNT];
};

// M67f: クラス上書き (--rt-class-override / チューニング UI) を適用したクラス。
// 上書きの本体は CPU 側 (RtScene::Update)。ここが効くのは切り替えた瞬間に残っている古い reservoir。
// ★空 reservoir の -1 は上書きしない (デバッグ 14 のセンチネルを潰さない)
int RtRestirEffectiveClass(int cls)
{
    return (gRsClassOverride >= 0 && cls >= 0) ? gRsClassOverride : cls;
}

// クラス表の安全な引き方。範囲外 (空 reservoir の cls = -1 を含む) は中立クラス (Default) を返す
// (spec §4.1。Hero へ丸めない)。クラス上書きはここに畳んである = 表を引く全経路が上書きに従う
float4 RtRestirClassParams(int cls)
{
    const int e = RtRestirEffectiveClass(cls);
    const int c = (e >= 0 && e < MYE_RT_REFL_CLASS_COUNT) ? e : (MYE_RT_REFL_CLASS_COUNT - 1);
    return gRsClass[c];
}

// reservoir のサンプル方向を受け側 P から復元する。スカイ (ns = 0) は xs が方向ベクトルそのもの。
// ★rt_refl (初期 reservoir の p̂ 評価) と spatial (統合時の p̂ 評価) が同一式でなければならない —
//   ずれると再利用ゼロ (M = 1) でも絵が 1spp からずれる (受け入れ条件 A5)
float3 RtRestirSampleDir(RtReservoir r, float3 P)
{
    return (dot(r.ns, r.ns) > 0.0f) ? normalize(r.xs - P) : r.xs;
}

#endif // MYE_RT_RESTIR_CB_INCLUDED
