// グループマスクの可視判定 (M109 sub-03)。専用深度とシーン深度を線形な視深度で比べ、
// 他の物に隠れた画素のマスクを 0 にする (UE の Custom Depth と同じ考え方)。
// 比べる相手: ジッタ無しのビューは同じ画素のシーン深度。TAA のジッタがあるビュー (gJitter = 1) だけ、
// シーン深度が半画素ずれて描かれ専用深度 (非ジッタ) と縁・急な斜面で食い違うので 3x3 近傍の最大にする
// (隠れた物の縁から最大 1 画素しみ出す代わりに、ジッタで縁が揺れない)。
// 第 3 の出力 (zlimit) は膨張が使う: R = 専用深度の視深度、G = 比べる相手の視深度 + 許容幅 (= 見える上限)。
// 膨張で広げた画素も、運んだ専用深度が G 以下のときだけ残す (group_mask_dilate.hlsl)
// 許容幅 = gTolRel * 視深度 + gTolAbs (D24 の量子化と浮動小数点の誤差。値は C++ 側が正本)
#include "group_mask_fullscreen.hlsli"

Texture2D gMaskLow    : register(t0);
Texture2D gMaskHigh   : register(t1);
Texture2D gMaskDepth  : register(t2);
Texture2D gSceneDepth : register(t3); // 無いとき (gHasSceneDepth = 0) は深度比較なし

cbuffer GroupMaskResolveCB : register(b0)
{
    float gProj33;       // 射影の _33 (m[2][2])
    float gProj43;       // 射影の _43 (m[3][2])
    float gOrtho;        // 1 = 正射影
    float gHasSceneDepth;
    float gTolRel;
    float gTolAbs;
    float gJitter;       // 1 = シーン深度がジッタ付き (TAA)。3x3 近傍の最大で比べる
    float gPad;
};

// 深度 [0,1] (標準 Z、LH) → 視深度。透視: z = _43 / (d - _33)、正射影: z = (d - _43) / _33
float ViewDepth(float d)
{
    return (gOrtho > 0.5f) ? (d - gProj43) / gProj33 : gProj43 / (d - gProj33);
}

struct GroupMaskResolveOut
{
    float4 visibleLow  : SV_Target0;
    float4 visibleHigh : SV_Target1;
    float2 zLimit      : SV_Target2; // (専用深度の視深度, 見える上限の視深度)
};

GroupMaskResolveOut PSMain(GroupMaskVSOut i)
{
    const int3 p = int3(int2(i.pos.xy), 0);
    const float maskZ = ViewDepth(gMaskDepth.Load(p).r);
    float limitZ = 1.0e30f; // シーン深度が無いビューは隠れない
    if (gHasSceneDepth > 0.5f) {
        float sceneD = gSceneDepth.Load(p).r;
        if (gJitter > 0.5f) {
            [unroll]
            for (int dy = -1; dy <= 1; ++dy) {
                [unroll]
                for (int dx = -1; dx <= 1; ++dx) {
                    sceneD = max(sceneD, gSceneDepth.Load(int3(p.xy + int2(dx, dy), 0)).r); // 範囲外の Load は 0
                }
            }
        }
        const float sceneZ = ViewDepth(sceneD);
        limitZ = sceneZ + gTolRel * sceneZ + gTolAbs;
    }
    const float visible = (maskZ <= limitZ) ? 1.0f : 0.0f;
    GroupMaskResolveOut o;
    o.visibleLow  = gMaskLow.Load(p) * visible;
    o.visibleHigh = gMaskHigh.Load(p) * visible;
    o.zLimit      = float2(maskZ, limitZ);
    return o;
}
