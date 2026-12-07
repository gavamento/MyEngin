// StdUvScroll.surface.hlsl  標準表面: UV スクロール
// 用途: _MainTex の UV を _Speed (UV / 秒) で流す。流れる滝・ベルトコンベア・ネオンの流れなどに。
//       テクスチャが白 (既定) のままでも流れが見えるよう、斜めの縞を _StripeStrength で重ねる (0 で無効)。
// 注意: 時間は gTime (描画通番 / 60)。シミュレーションには入らない (描画だけの動き)。
//       Deferred ではこの物に SSAO / SSR / デカールが掛からない。
//       _BaseColor / _MainTex は全体上書きで元マテリアルから引き継がれる。
/*@MyEngineProperties
_BaseColor ("Base Color", Color) = (1, 1, 1, 1)
_MainTex ("Main Tex", 2D) = "white" {}
_Speed ("Speed (UV / sec)", Vector) = (0.25, 0.1, 0, 0)
[Range(0, 1)] _StripeStrength ("Stripe Strength", Float) = 0.4
[Range(1, 32)] _StripeCount ("Stripe Count", Float) = 6
@*/
#include "MyEngineSurface.hlsli"

cbuffer MyEnginePerMaterial
{
    float4 _BaseColor;
    float4 _Speed;
    float _StripeStrength;
    float _StripeCount;
};

Texture2D _MainTex;

struct VSIn
{
    float3 pos : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

struct VSOut
{
    float4 pos : SV_Position;
    float3 normalW : NORMAL;
    float3 posW : TEXCOORD0;
    float2 uv : TEXCOORD1;
};

VSOut VSMain(VSIn v)
{
    VSOut o;
    const float4 worldPos = mul(float4(v.pos, 1.0f), gWorld);
    o.pos = mul(worldPos, gViewProj);
    o.posW = worldPos.xyz;
    o.normalW = normalize(mul(v.normal, (float3x3)gWorld));
    o.uv = v.uv;
    return o;
}

float4 PSMain(VSOut i) : SV_Target
{
    const float2 uv = i.uv + _Speed.xy * gTime;
    const float4 tex = _MainTex.Sample(gSampler, uv);
    // 斜めの縞 (UV の対角方向)。smoothstep で縁をわずかにぼかす
    const float stripe = smoothstep(-0.2f, 0.2f, sin((uv.x + uv.y) * _StripeCount * 3.14159265f));
    const float pattern = lerp(1.0f - _StripeStrength, 1.0f, stripe);

    const float3 n = normalize(i.normalW);
    const float lit = saturate(dot(n, -gSunDirection)) * MyeSunShadow(i.posW);
    const float3 color = _BaseColor.rgb * tex.rgb * pattern * (gAmbient + gSunColor * lit);
    return float4(MyeApplyFog(color, i.posW), _BaseColor.a * tex.a);
}
