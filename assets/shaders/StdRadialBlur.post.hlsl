// StdRadialBlur.post.hlsl  標準ポスト: 放射ブラー。BeforeTonemap (HDR リニア) 前提
// _Center (xy = UV 0..1) に向かって _Samples 回サンプルして平均する。_Strength = 端での縮み率 (0.15 = 15%)。
// サンプル位置を画素ごとに決定的にずらす (interleaved gradient noise。乱数 API も時間も使わない) ので、
// 少ないサンプルでも複製の段が出ず細かい粒に変わる。重さ: 1 画素あたり _Samples 回の読み (既定 20)。
/*@MyEngineProperties
_Center ("Center (UV)", Vector) = (0.5, 0.5, 0, 0)
[Range(0.0, 1.0)] _Strength ("Strength", Float) = 0.15
[Range(4.0, 32.0)] _Samples ("Samples", Float) = 20
@*/
#include "ProjectPostCommon.hlsli"

cbuffer MyEnginePerEffect : register(b1)
{
    float4 _Center;
    float  _Strength;
    float  _Samples;
};

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const int    n = (int)clamp(round(_Samples), 4.0f, 32.0f);
    const float2 toPixel = i.uv - _Center.xy;
    const float jitter = frac(52.9829189f * frac(dot(i.pos.xy, float2(0.06711056f, 0.00583715f))));
    float4 sum = 0.0f;
    [loop]
    for (int k = 0; k < n; ++k)
    {
        const float t = ((float)k + jitter) / (float)n;
        sum += SampleSceneColor(_Center.xy + toPixel * (1.0f - _Strength * t));
    }
    return sum / (float)n;
}
