// StdSharpen.post.hlsl  標準ポスト: シャープ (アンシャープマスク)。AfterTonemap (LDR) 前提
// 元の色 + _Amount * (元の色 - 上下左右 4 近傍の平均)。強くすると輪郭に白い縁が出る。
/*@MyEngineProperties
[Range(0.0, 3.0)] _Amount ("Amount", Float) = 0.8
@*/
#include "ProjectPostCommon.hlsli"

cbuffer MyEnginePerEffect : register(b1)
{
    float _Amount;
};

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const float2 px = float2(gInvScreenW, gInvScreenH);
    const float4 c = SampleSceneColor(i.uv);
    const float3 blur = 0.25f * (SampleSceneColor(i.uv + float2(px.x, 0)).rgb + SampleSceneColor(i.uv - float2(px.x, 0)).rgb
                               + SampleSceneColor(i.uv + float2(0, px.y)).rgb + SampleSceneColor(i.uv - float2(0, px.y)).rgb);
    return float4(saturate(c.rgb + _Amount * (c.rgb - blur)), c.a);
}
