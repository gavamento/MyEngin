// グループマスクの最大値フィルタ (1 軸、M109 sub-03)。横 → 縦の 2 回で (2r+1)^2 の矩形になる。
// マスクと一緒に「近傍で一番近い専用深度」を運ぶ (専用深度は描いていない画素で far なので、深度を持たない
// 縁の外の画素はそのままでは深度比較できない)。
//   横 (gFinal = 0): t0 = 可視マスク (gChannel 番目)、t1 = zlimit。出力 = (マスクの最大, マスクのある画素の専用深度の最小)
//   縦 (gFinal = 1): t0 = 横の出力。出力 = マスクの最大 (全チャンネル)。ただし運んだ深度が自画素のシーン側の上限
//                    (zlimit.g) を超えるなら 0 (手前の物の上へは広がらない)
#include "group_mask_fullscreen.hlsli"

Texture2D gSrc    : register(t0);
Texture2D gZLimit : register(t1); // (専用深度の視深度, 見える上限の視深度)

cbuffer GroupMaskDilateCB : register(b0)
{
    int2 gAxis;    // (1,0) = 横、(0,1) = 縦
    int2 gSize;    // 画面の幅・高さ (px)
    int  gRadius;  // 0..8
    int  gChannel; // 横のとき入力の何番目か (0..3)。縦は無視
    int  gFinal;   // 1 = 縦 (深度判定をして出力する)
    int  gPad;
};

static const float kFar = 1.0e30f;

float4 PSMain(GroupMaskVSOut i) : SV_Target
{
    const int2 p = int2(i.pos.xy);
    float m = 0.0f;
    float z = kFar;
    [loop]
    for (int k = -gRadius; k <= gRadius; ++k) {
        const int2 q = clamp(p + gAxis * k, int2(0, 0), gSize - 1);
        if (gFinal == 0) {
            if (gSrc.Load(int3(q, 0))[gChannel] > 0.5f) {
                m = 1.0f;
                z = min(z, gZLimit.Load(int3(q, 0)).r);
            }
        } else {
            const float2 s = gSrc.Load(int3(q, 0)).rg;
            if (s.r > 0.5f) {
                m = 1.0f;
                z = min(z, s.g);
            }
        }
    }
    if (gFinal == 0) {
        return float4(m, z, 0.0f, 0.0f);
    }
    const float v = (m > 0.5f && z <= gZLimit.Load(int3(p, 0)).g) ? 1.0f : 0.0f;
    return float4(v, v, v, v);
}
