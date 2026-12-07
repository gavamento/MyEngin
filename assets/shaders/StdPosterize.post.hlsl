// StdPosterize.post.hlsl  標準ポスト: ポスタライズ。AfterTonemap (LDR) 前提
// 各チャンネルを _Levels 段に量子化する (段の値は k / (_Levels - 1))。アルファはそのまま。
/*@MyEngineProperties
[Range(2.0, 32.0)] _Levels ("Levels", Float) = 4
@*/
#include "ProjectPostCommon.hlsli"

cbuffer MyEnginePerEffect : register(b1)
{
    float _Levels;
};

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const float4 c = SampleSceneColor(i.uv);
    const float  steps = max(round(_Levels), 2.0f) - 1.0f;
    return float4(floor(saturate(c.rgb) * steps + 0.5f) / steps, c.a);
}
