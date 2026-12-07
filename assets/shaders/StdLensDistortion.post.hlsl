// StdLensDistortion.post.hlsl  標準ポスト: レンズ歪み。BeforeTonemap (HDR リニア) 前提
// 中心からの距離の 2 乗で UV を伸縮する。_Strength > 0 = 樽型 (中央が膨らむ)、< 0 = 糸巻き型。
// _Scale で全体を拡大縮小して端の引き伸ばしを隠せる。範囲外の UV は端の画素の延長 (クランプ)。
/*@MyEngineProperties
[Range(-1.0, 1.0)] _Strength ("Strength", Float) = 0.3
[Range(0.5, 2.0)] _Scale ("Scale", Float) = 1
@*/
#include "ProjectPostCommon.hlsli"

cbuffer MyEnginePerEffect : register(b1)
{
    float _Strength;
    float _Scale;
};

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const float2 centered = (i.uv - 0.5f) * 2.0f; // -1..1
    const float  r2 = dot(centered, centered);
    const float2 warped = centered * (1.0f + _Strength * r2) / max(_Scale, 0.01f);
    return SampleSceneColor(warped * 0.5f + 0.5f);
}
