// StdTriplanar.surface.hlsl  標準表面: トライプラナー (UV なしの 3 方向投影)
// 用途: UV を使わず、物の XYZ 3 方向から _MainTex を投影して法線の向きで混ぜる。UV の無いメッシュ・
//       引き伸ばされた地形・拡大縮小した物でも模様が歪まない。投影座標はオブジェクト空間 x 物の拡縮
//       なので、物を動かしても模様は物に付き、物を大きくしても模様の大きさは変わらない。
//       テクスチャが白 (既定) のままでも模様が見えるよう、市松を _CheckerStrength で重ねる (0 で無効)。
// 注意: _Tiling は 1 m あたりの繰り返し数。_Sharpness が大きいほど 3 方向の継ぎ目が鋭くなる。
//       Deferred ではこの物に SSAO / SSR / デカールが掛からない。
//       _BaseColor / _MainTex は全体上書きで元マテリアルから引き継がれる。
/*@MyEngineProperties
_BaseColor ("Base Color", Color) = (1, 1, 1, 1)
_MainTex ("Main Tex", 2D) = "white" {}
[Range(0.1, 16)] _Tiling ("Tiling (per m)", Float) = 2
[Range(1, 16)] _Sharpness ("Blend Sharpness", Float) = 4
[Range(0, 1)] _CheckerStrength ("Checker Strength", Float) = 0.45
@*/
#include "MyEngineSurface.hlsli"

cbuffer MyEnginePerMaterial
{
    float4 _BaseColor;
    float _Tiling;
    float _Sharpness;
    float _CheckerStrength;
};

Texture2D _MainTex;

// UV (TEXCOORD) は宣言しない = UV の無いメッシュでも描ける
struct VSIn
{
    float3 pos : POSITION;
    float3 normal : NORMAL;
};

struct VSOut
{
    float4 pos : SV_Position;
    float3 normalW : NORMAL;
    float3 posW : TEXCOORD0;
    float3 projPos : TEXCOORD1;    // 投影座標 (オブジェクト空間 x 物の拡縮)
    float3 projNormal : TEXCOORD2; // 3 方向の重みを決める法線 (オブジェクト空間)
};

VSOut VSMain(VSIn v)
{
    VSOut o;
    const float4 worldPos = mul(float4(v.pos, 1.0f), gWorld);
    o.pos = mul(worldPos, gViewProj);
    o.posW = worldPos.xyz;
    o.normalW = normalize(mul(v.normal, (float3x3)gWorld));
    o.projPos = v.pos * float3(length(gWorld[0].xyz), length(gWorld[1].xyz), length(gWorld[2].xyz));
    o.projNormal = v.normal;
    return o;
}

// 平面上の市松 (縁をわずかにぼかす)。0 .. 1
float Checker(float2 p)
{
    const float2 s = sin(p * 3.14159265f);
    return smoothstep(-0.12f, 0.12f, s.x * s.y);
}

float4 PSMain(VSOut i) : SV_Target
{
    float3 w = pow(abs(normalize(i.projNormal)), _Sharpness);
    w /= max(w.x + w.y + w.z, 1e-5f);
    const float3 p = i.projPos * _Tiling;

    const float4 texX = _MainTex.Sample(gSampler, p.zy);
    const float4 texY = _MainTex.Sample(gSampler, p.xz);
    const float4 texZ = _MainTex.Sample(gSampler, p.xy);
    const float4 tex = texX * w.x + texY * w.y + texZ * w.z;
    const float checker = Checker(p.zy) * w.x + Checker(p.xz) * w.y + Checker(p.xy) * w.z;
    const float pattern = lerp(1.0f - _CheckerStrength, 1.0f, checker);

    const float3 n = normalize(i.normalW);
    const float lit = saturate(dot(n, -gSunDirection)) * MyeSunShadow(i.posW);
    const float3 color = _BaseColor.rgb * tex.rgb * pattern * (gAmbient + gSunColor * lit);
    return float4(MyeApplyFog(color, i.posW), _BaseColor.a * tex.a);
}
