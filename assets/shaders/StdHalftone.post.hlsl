// StdHalftone.post.hlsl  標準ポスト: ハーフトーン (網点)。AfterTonemap (LDR) 前提
// 白い紙に「色版」と「黒版 (K)」の 2 版の網点を重ねる (減法混色)。RGB → CMYK の K と同じ考え方で、
// K = 1 - max(r,g,b) を黒版の点の面積に、K を除いた色 (色 / max) を色版のインクに、彩度 (1 - min/max) を色版の点の面積にする。
// 暗さは黒版、色相は色版が受け持つので、暗いシーンでも暗いまま色相が読める。一般的な印刷の変換式 (記憶による) で、ICC 変換ではない。
// 色版は _Angle、黒版は _Angle + 30 度の格子。各版は自分の格子のマス中心の色を 1 回読むので、1 つの点は 1 色。
// _Monochrome = 1 は輝度だけの白地に黒点 1 版 (格子は _Angle)。_DotSize = 1 マスの px。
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

// 紙の明るさ (純白にしない = 印刷物の地)
static const float kPaperLevel = 0.95f;
// 黒版の格子を色版からずらす角度。同じ角度だと両版の点が重なってモアレの代わりに潰れる
static const float kBlackPlateAngleOffsetDeg = 30.0f;

// 円 (半径 r) と単位正方形 (中心が同じ) の共通部分の面積。r は 0.7071 (= 対角の半分) まで
float CircleCellArea(float r)
{
    const float r2 = r * r;
    if (r <= 0.5f)
    {
        return 3.14159265f * r2;
    }
    // 円が 4 辺から飛び出す扇形 (弓形) を引く
    return 3.14159265f * r2 - 4.0f * (r2 * acos(0.5f / r) - 0.5f * sqrt(r2 - 0.25f));
}

// 共通部分の面積が coverage (0..1) になる半径。面積は r に単調なので、0.5 以下は逆関数、それ以上は二分法
float DotRadius(float coverage)
{
    if (coverage <= 0.7853982f) // = π/4 = 半径 0.5 の円の面積
    {
        return sqrt(coverage / 3.14159265f);
    }
    float lo = 0.5f;
    float hi = 0.70710678f;
    [unroll]
    for (int k = 0; k < 10; ++k)
    {
        const float mid = 0.5f * (lo + hi);
        if (CircleCellArea(mid) < coverage)
        {
            lo = mid;
        }
        else
        {
            hi = mid;
        }
    }
    return 0.5f * (lo + hi);
}

// 角度 angleRad の格子での、点の「抜け」(0 = 点の内側、1 = 紙)。coverage = 0..1 の点の面積率 (マスに対する実面積)
float HalftoneDot(float2 pixel, float angleRad, float size, float coverage)
{
    if (coverage <= 0.0f)
    {
        return 1.0f;
    }
    const float s = sin(angleRad);
    const float c = cos(angleRad);
    const float2 q = float2(c * pixel.x + s * pixel.y, -s * pixel.x + c * pixel.y) / size;
    const float2 local = frac(q) - 0.5f;
    const float radius = DotRadius(saturate(coverage));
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

// 角度 angleRad の格子のマス中心の色
float3 CellColor(float2 pixel, float2 screen, float angleRad, float size)
{
    return saturate(SampleSceneColor(CellCenter(pixel, angleRad, size) / screen).rgb);
}

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const float2 screen = float2(gScreenW, gScreenH);
    const float2 pixel = i.uv * screen;
    const float  size = max(_DotSize, 2.0f);
    const float  angle = radians(_Angle);
    const float4 here = SampleSceneColor(i.uv);
    if (_Monochrome > 0.5f)
    {
        const float3 cell = CellColor(pixel, screen, angle, size);
        const float  lum = dot(cell, float3(0.2126f, 0.7152f, 0.0722f));
        const float  gray = HalftoneDot(pixel, angle, size, 1.0f - lum);
        return float4(gray, gray, gray, here.a);
    }

    // 色版: K を除いた色のインク、点の面積 = 彩度 (灰色は点が出ない)
    const float3 colorCell = CellColor(pixel, screen, angle, size);
    const float  colorMax = max(colorCell.r, max(colorCell.g, colorCell.b));
    const float  colorMin = min(colorCell.r, min(colorCell.g, colorCell.b));
    const float  saturation = colorMax > 1.0e-4f ? 1.0f - colorMin / colorMax : 0.0f;
    const float3 ink = colorMax > 1.0e-4f ? colorCell / colorMax : float3(1.0f, 1.0f, 1.0f);
    const float  colorPaper = HalftoneDot(pixel, angle, size, saturation);

    // 黒版: 点の面積 = K。別の角度の格子の、自分のマス中心の色で決める
    const float  blackAngle = angle + radians(kBlackPlateAngleOffsetDeg);
    const float3 blackCell = CellColor(pixel, screen, blackAngle, size);
    const float  blackK = 1.0f - max(blackCell.r, max(blackCell.g, blackCell.b));
    const float  blackPaper = HalftoneDot(pixel, blackAngle, size, blackK);

    // 紙 → 色版を乗算 → 黒版を乗算
    const float3 rgb = kPaperLevel * lerp(ink, float3(1.0f, 1.0f, 1.0f), colorPaper) * blackPaper;
    return float4(rgb, here.a);
}
