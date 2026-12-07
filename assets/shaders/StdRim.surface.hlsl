// StdRim.surface.hlsl  標準表面: リム発光
// 用途: 通常の太陽光 + 環境光 + CSM の影で塗り、視線に対して斜めの面 (縁) を _RimColor で光らせる。
//       暗いシーンでも輪郭が浮かぶ。_RimColor は HDR (1 を超えるとブルームに乗る)。
// 注意: 点光源・IBL は使わない (太陽 + 環境光のみ)。Deferred ではこの物に SSAO / SSR / デカールが掛からない。
//       _BaseColor / _MainTex は全体上書きで元マテリアルから引き継がれる。
/*@MyEngineProperties
_BaseColor ("Base Color", Color) = (1, 1, 1, 1)
_MainTex ("Main Tex", 2D) = "white" {}
[HDR] _RimColor ("Rim Color", Color) = (0.25, 0.7, 1.2, 1)
[Range(0.5, 8)] _RimPower ("Rim Power", Float) = 4
[Range(0, 8)] _RimIntensity ("Rim Intensity", Float) = 0.5
@*/
#include "MyEngineSurface.hlsli"

cbuffer MyEnginePerMaterial
{
    float4 _BaseColor;
    float4 _RimColor;
    float _RimPower;
    float _RimIntensity;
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
    const float3 n = normalize(i.normalW);
    const float3 v = normalize(gCameraPos - i.posW);
    const float lit = saturate(dot(n, -gSunDirection)) * MyeSunShadow(i.posW);
    const float4 tex = _MainTex.Sample(gSampler, i.uv);
    const float3 albedo = _BaseColor.rgb * tex.rgb;
    float3 color = albedo * (gAmbient + gSunColor * lit);
    color += _RimColor.rgb * (pow(1.0f - saturate(dot(n, v)), _RimPower) * _RimIntensity);
    return float4(MyeApplyFog(color, i.posW), _BaseColor.a * tex.a);
}
