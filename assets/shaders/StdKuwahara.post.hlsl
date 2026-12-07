// StdKuwahara.post.hlsl  標準ポスト: 油絵風 (Kuwahara フィルタ)。AfterTonemap (LDR) 前提
// 注目画素の 4 象限 (各 (R+1)^2 画素) のうち輝度の分散が最小の象限の平均色を採る。輪郭を保ったまま塗りつぶす。
// 重い: 1 画素あたり約 4 * (R+1)^2 回サンプルする。_Radius は 1〜6。
/*@MyEngineProperties
[Range(1.0, 6.0)] _Radius ("Radius (px)", Float) = 3
@*/
#include "ProjectPostCommon.hlsli"

cbuffer MyEnginePerEffect : register(b1)
{
    float _Radius;
};

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const int    radius = (int)clamp(round(_Radius), 1.0f, 6.0f);
    const float2 px = float2(gInvScreenW, gInvScreenH);
    const float  count = (float)((radius + 1) * (radius + 1));
    float3 bestMean = SampleSceneColor(i.uv).rgb;
    float  bestVariance = 1e9f;
    [unroll]
    for (int q = 0; q < 4; ++q)
    {
        const float2 dir = float2((q & 1) ? 1.0f : -1.0f, (q & 2) ? 1.0f : -1.0f);
        float3 sum = 0.0f;
        float  lumSum = 0.0f;
        float  lumSq = 0.0f;
        [loop]
        for (int y = 0; y <= radius; ++y)
        {
            [loop]
            for (int x = 0; x <= radius; ++x)
            {
                const float3 s = SampleSceneColor(i.uv + dir * float2(x, y) * px).rgb;
                const float  l = dot(s, float3(0.2126f, 0.7152f, 0.0722f));
                sum += s;
                lumSum += l;
                lumSq += l * l;
            }
        }
        const float mean = lumSum / count;
        const float variance = lumSq / count - mean * mean;
        if (variance < bestVariance)
        {
            bestVariance = variance;
            bestMean = sum / count;
        }
    }
    return float4(bestMean, SampleSceneColor(i.uv).a);
}
