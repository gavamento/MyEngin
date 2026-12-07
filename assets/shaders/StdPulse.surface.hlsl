// StdPulse.surface.hlsl  標準表面: 発光の脈動
// 用途: 通常の太陽光 + 環境光で塗った上に、_EmissionColor (HDR) を _Frequency [回/秒] で
//       _MinIntensity .. _MaxIntensity の間を脈打たせて足す。警告灯・魔法の核・ネオンなどに。
// 注意: 時間は gTime (描画通番 / 60)。シミュレーションには入らない (描画だけの動き)。
//       発光は影やシーンの明るさに依らない。Deferred ではこの物に SSAO / SSR / デカールが掛からない。
//       _BaseColor / _MainTex は全体上書きで元マテリアルから引き継がれる。
/*@MyEngineProperties
_BaseColor ("Base Color", Color) = (1, 1, 1, 1)
_MainTex ("Main Tex", 2D) = "white" {}
[HDR] _EmissionColor ("Emission Color", Color) = (1.0, 0.4, 0.12, 1)
[Range(0.05, 8)] _Frequency ("Frequency (Hz)", Float) = 0.8
[Range(0, 4)] _MinIntensity ("Min Intensity", Float) = 0.0
[Range(0, 4)] _MaxIntensity ("Max Intensity", Float) = 0.06
@*/
#include "MyEngineSurface.hlsli"

cbuffer MyEnginePerMaterial
{
    float4 _BaseColor;
    float4 _EmissionColor;
    float _Frequency;
    float _MinIntensity;
    float _MaxIntensity;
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
    const float lit = saturate(dot(n, -gSunDirection)) * MyeSunShadow(i.posW);
    const float4 tex = _MainTex.Sample(gSampler, i.uv);
    const float3 albedo = _BaseColor.rgb * tex.rgb;
    const float wave = 0.5f + 0.5f * sin(gTime * _Frequency * 6.2831853f);
    const float pulse = lerp(_MinIntensity, _MaxIntensity, wave);
    const float3 color = albedo * (gAmbient + gSunColor * lit) + _EmissionColor.rgb * pulse;
    return float4(MyeApplyFog(color, i.posW), _BaseColor.a * tex.a);
}
