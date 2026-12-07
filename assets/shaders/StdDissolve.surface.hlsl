// StdDissolve.surface.hlsl  標準表面: ディゾルブ (ノイズで欠けていく + 縁の発光)
// 用途: _Amount 0 = 全部残る、1 = 全部欠ける。欠ける境目を _EdgeColor (HDR) で光らせる。
//       ノイズはオブジェクト空間 (拡縮込み) の 3D 値ノイズで、物を動かしてもパターンは物に付いてくる。
// 注意: 欠けた部分も CSM の影は落ちる (アルファクリップ影は未対応。影エントリは PS を持たない)。
//       Deferred ではこの物に SSAO / SSR / デカールが掛からない。
//       _BaseColor / _MainTex は全体上書きで元マテリアルから引き継がれる。
/*@MyEngineProperties
_BaseColor ("Base Color", Color) = (1, 1, 1, 1)
_MainTex ("Main Tex", 2D) = "white" {}
[Range(0, 1)] _Amount ("Dissolve Amount", Float) = 0.3
[HDR] _EdgeColor ("Edge Color", Color) = (2.5, 0.9, 0.2, 1)
[Range(0, 0.5)] _EdgeWidth ("Edge Width", Float) = 0.08
[Range(0.5, 32)] _NoiseScale ("Noise Scale", Float) = 3
@*/
#include "MyEngineSurface.hlsli"

cbuffer MyEnginePerMaterial
{
    float4 _BaseColor;
    float4 _EdgeColor;
    float _Amount;
    float _EdgeWidth;
    float _NoiseScale;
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
    float3 noisePos : TEXCOORD2; // 物に付くノイズ座標 (オブジェクト空間 x 物の拡縮)
};

VSOut VSMain(VSIn v)
{
    VSOut o;
    const float4 worldPos = mul(float4(v.pos, 1.0f), gWorld);
    o.pos = mul(worldPos, gViewProj);
    o.posW = worldPos.xyz;
    o.normalW = normalize(mul(v.normal, (float3x3)gWorld));
    o.uv = v.uv;
    o.noisePos = v.pos * float3(length(gWorld[0].xyz), length(gWorld[1].xyz), length(gWorld[2].xyz));
    return o;
}

float Hash31(float3 p)
{
    p = frac(p * 0.1031f);
    p += dot(p, p.zyx + 31.32f);
    return frac((p.x + p.y) * p.z);
}

float ValueNoise(float3 x)
{
    const float3 cell = floor(x);
    float3 f = frac(x);
    f = f * f * (3.0f - 2.0f * f);
    const float n000 = Hash31(cell);
    const float n100 = Hash31(cell + float3(1, 0, 0));
    const float n010 = Hash31(cell + float3(0, 1, 0));
    const float n110 = Hash31(cell + float3(1, 1, 0));
    const float n001 = Hash31(cell + float3(0, 0, 1));
    const float n101 = Hash31(cell + float3(1, 0, 1));
    const float n011 = Hash31(cell + float3(0, 1, 1));
    const float n111 = Hash31(cell + float3(1, 1, 1));
    return lerp(lerp(lerp(n000, n100, f.x), lerp(n010, n110, f.x), f.y),
                lerp(lerp(n001, n101, f.x), lerp(n011, n111, f.x), f.y), f.z);
}

float4 PSMain(VSOut i) : SV_Target
{
    // 2 オクターブ。値ノイズの和は 0.5 付近に偏るので広げ、(0.05 .. 0.95) に収めて
    // _Amount 0 で何も欠けず、1 で全部欠けることを保証する
    const float raw = ValueNoise(i.noisePos * _NoiseScale) * 0.65f + ValueNoise(i.noisePos * (_NoiseScale * 2.3f)) * 0.35f;
    const float noise = lerp(0.05f, 0.95f, saturate((raw - 0.5f) * 2.2f + 0.5f));

    // 閾値は -_EdgeWidth .. 1 を動く。閾値より下を捨て、閾値 + _EdgeWidth までを縁として光らせる
    const float threshold = _Amount * (1.0f + _EdgeWidth) - _EdgeWidth;
    clip(noise - threshold);
    const float edge = 1.0f - saturate((noise - threshold) / max(_EdgeWidth, 1e-4f));

    const float3 n = normalize(i.normalW);
    const float lit = saturate(dot(n, -gSunDirection)) * MyeSunShadow(i.posW);
    const float4 tex = _MainTex.Sample(gSampler, i.uv);
    float3 color = _BaseColor.rgb * tex.rgb * (gAmbient + gSunColor * lit);
    color = MyeApplyFog(color, i.posW);
    color += _EdgeColor.rgb * edge * step(1e-4f, _Amount);
    return float4(color, _BaseColor.a * tex.a);
}
