// StdDither.post.hlsl  標準ポスト: ディザ (Bayer 8x8)。AfterTonemap (LDR) 前提
// 量子化の前に位置で決まるしきい値を足し、少ない段数でも階調が点の密度で出る。
// _Scale = ディザの 1 マスを何 px にするか。時間で変わらない (静止画で安定)。
/*@MyEngineProperties
[Range(2.0, 32.0)] _Levels ("Levels", Float) = 4
[Range(1.0, 8.0)] _Scale ("Dot Scale (px)", Float) = 1
@*/
#include "ProjectPostCommon.hlsli"

cbuffer MyEnginePerEffect : register(b1)
{
    float _Levels;
    float _Scale;
};

// Bayer 8x8 のしきい値 (0..1)。添字は (x ^ y) と y のビットを上位から交互に並べたもの
float Bayer8(uint2 p)
{
    const uint x = p.x & 7u;
    const uint y = p.y & 7u;
    const uint a = x ^ y;
    const uint index = ((a & 1u) << 5) | ((y & 1u) << 4) | ((a & 2u) << 2) | ((y & 2u) << 1) | ((a & 4u) >> 1) | ((y & 4u) >> 2);
    return (float(index) + 0.5f) / 64.0f;
}

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const float4 c = SampleSceneColor(i.uv);
    const float  steps = max(round(_Levels), 2.0f) - 1.0f;
    const uint2  cell = (uint2)floor(i.uv * float2(gScreenW, gScreenH) / max(_Scale, 1.0f));
    const float  threshold = Bayer8(cell);
    return float4(floor(saturate(c.rgb) * steps + threshold) / steps, c.a);
}
