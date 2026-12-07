// StdHalftone.post.hlsl  標準ポスト: ハーフトーン (網点)。AfterTonemap (LDR) 前提
// 回した格子のマス中心の色を 1 版で読み、紙 (白) の上に「その色のインク」の点を描く。暗いほど点が大きい。
// 色相は保つが、暗いシーンでもインクが沈まないよう、インクは最大成分を 0.85 に正規化した色にする。
// _Monochrome = 1 は輝度だけの白地に黒点。_DotSize = 1 マスの px、_Angle = 格子の角度 (度)。
/*@MyEngineProperties
[Range(2.0, 32.0)] _DotSize ("Dot Size (px)", Float) = 8
[Range(0.0, 90.0)] _Angle ("Angle (deg)", Float) = 45
[Range(0.0, 1.0)] _Monochrome ("Monochrome", Float) = 0
@*/
#include "ProjectPostCommon.hlsli"

cbuffer MyEnginePerEffect : register(b1)
{
    float _DotSize;
    float _Angle;
    float _Monochrome;
};

// 角度 angleRad の格子での、点の「抜け」(0 = 点の内側、1 = 紙)。darkness = 0..1 の暗さ
float HalftoneDot(float2 pixel, float angleRad, float size, float darkness)
{
    const float s = sin(angleRad);
    const float c = cos(angleRad);
    const float2 q = float2(c * pixel.x + s * pixel.y, -s * pixel.x + c * pixel.y) / size;
    const float2 local = frac(q) - 0.5f;
    const float radius = sqrt(saturate(darkness)) * 0.7071f;
    const float aa = 0.75f / size;
    return smoothstep(radius - aa, radius + aa, length(local));
}

// 格子のマス中心の画素座標 (回転を戻したもの)
float2 CellCenter(float2 pixel, float angleRad, float size)
{
    const float s = sin(angleRad);
    const float c = cos(angleRad);
    const float2 q = float2(c * pixel.x + s * pixel.y, -s * pixel.x + c * pixel.y) / size;
    const float2 center = (floor(q) + 0.5f) * size;
    return float2(c * center.x - s * center.y, s * center.x + c * center.y);
}

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const float2 screen = float2(gScreenW, gScreenH);
    const float2 pixel = i.uv * screen;
    const float  size = max(_DotSize, 2.0f);
    const float  angle = radians(_Angle);
    const float4 here = SampleSceneColor(i.uv);
    const float3 cell = saturate(SampleSceneColor(CellCenter(pixel, angle, size) / screen).rgb);
    const float  lum = dot(cell, float3(0.2126f, 0.7152f, 0.0722f));
    // 暗部が全面ベタにならないよう明るさを持ち上げて暗さにする
    const float  paper = HalftoneDot(pixel, angle, size, 1.0f - sqrt(lum));
    if (_Monochrome > 0.5f)
    {
        return float4(paper, paper, paper, here.a);
    }
    const float3 ink = cell * (0.85f / max(max(cell.r, max(cell.g, cell.b)), 0.05f));
    return float4(lerp(saturate(ink), float3(0.95f, 0.95f, 0.95f), paper), here.a);
}
