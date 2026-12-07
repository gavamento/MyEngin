// StdFilmGrain.post.hlsl  標準ポスト: フィルムグレイン。AfterTonemap (LDR) 前提
// 位置と gTime のハッシュノイズを足す (乱数 API なし。同じ gTime なら同じ絵 = 決定的撮影で再現する)。
// 粒は 1 秒に 24 回入れ替わる。_Size = 粒の大きさ (px)。
/*@MyEngineProperties
[Range(0.0, 1.0)] _Intensity ("Intensity", Float) = 0.15
[Range(1.0, 8.0)] _Size ("Grain Size (px)", Float) = 1
@*/
#include "ProjectPostCommon.hlsli"

cbuffer MyEnginePerEffect : register(b1)
{
    float _Intensity;
    float _Size;
};

// PCG 系の整数ハッシュ。結果は 0..1
float Hash01(uint3 v)
{
    uint h = v.x * 1664525u + v.y * 22695477u + v.z * 747796405u + 2891336453u;
    h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
    h = (h >> 22u) ^ h;
    return (float)(h & 0xFFFFFFu) / 16777215.0f;
}

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const float4 c = SampleSceneColor(i.uv);
    const uint2  cell = (uint2)floor(i.uv * float2(gScreenW, gScreenH) / max(_Size, 1.0f));
    const uint   frameStep = (uint)floor(gTime * 24.0f);
    const float  noise = Hash01(uint3(cell, frameStep)) - 0.5f;
    return float4(saturate(c.rgb + noise * _Intensity), c.a);
}
