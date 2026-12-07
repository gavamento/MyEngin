// StdToon.surface.hlsl  標準表面: トゥーン (ToonFlat の拡張。ToonFlat 自体は変えない)
// 用途: 太陽光の明るさ (N・L と CSM の影) を _Steps 段に量子化し、_BaseColor を影色 (影側に掛ける色味) → 1 の階調で塗り分ける。
//       リム (縁の光) とスペキュラ (ハイライト) も段の付いた形で足す。_SpecSize 0 / _RimColor 黒 で無効。
// 注意: 段を切ったあとで主ライトの色・強さを掛け、環境光を足す (暗いシーンは暗いまま)。点光源・IBL は使わない。
//       Deferred で使うとこの物は GBuffer の外で描かれ、SSAO / SSR / デカールが掛からない。
//       _BaseColor / _MainTex は全体上書きで元マテリアルから引き継がれる。
/*@MyEngineProperties
_BaseColor ("Base Color", Color) = (1, 1, 1, 1)
_MainTex ("Main Tex", 2D) = "white" {}
_ShadowColor ("Shadow Color", Color) = (0.3, 0.3, 0.42, 1)
[Range(1, 8)] _Steps ("Toon Steps", Float) = 3
[Range(0, 1)] _Smooth ("Edge Smoothness", Float) = 0.08
[HDR] _RimColor ("Rim Color", Color) = (0.3, 0.34, 0.5, 1)
[Range(0.5, 8)] _RimPower ("Rim Power", Float) = 3
[Range(0, 1)] _SpecSize ("Specular Size", Float) = 0.25
@*/
#include "MyEngineSurface.hlsli"

cbuffer MyEnginePerMaterial
{
    float4 _BaseColor;
    float4 _ShadowColor;
    float4 _RimColor;
    float _Steps;
    float _Smooth;
    float _RimPower;
    float _SpecSize;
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
    const float3 l = -gSunDirection;
    const float lit = saturate(dot(n, l)) * MyeSunShadow(i.posW);

    // steps 個の段 (0 .. steps-1)。段の終わりの _Smooth 分だけ次の段へなめらかにつなぐ
    const float steps = max(round(_Steps), 1.0f);
    const float x = lit * steps;
    const float band = min(floor(x), steps - 1.0f);
    const float blend = smoothstep(1.0f - max(_Smooth, 1e-3f), 1.0f, x - band);
    const float level = min(band + blend, steps - 1.0f);
    const float toon = steps > 1.5f ? level / (steps - 1.0f) : 1.0f;

    const float4 tex = _MainTex.Sample(gSampler, i.uv);
    // 段は N・L と影で切り、明るさは主ライトの色・強さと環境光に従わせる
    const float3 light = gAmbient + gSunColor * toon;
    // _ShadowColor は影側で元の色に掛ける色味 (元の色より明るくならない)
    float3 color = _BaseColor.rgb * lerp(_ShadowColor.rgb, float3(1, 1, 1), toon) * tex.rgb * light;

    // リム: 縁の帯を段の付いた形にし、暗い側と暗いシーンでは弱める
    const float rim = pow(1.0f - saturate(dot(n, v)), _RimPower);
    const float rimEdge = max(_Smooth, 1e-3f) * 0.5f;
    color += _RimColor.rgb * smoothstep(0.5f - rimEdge, 0.5f + rimEdge, rim) * lerp(0.5f, 1.0f, toon) * light;

    // スペキュラ: ハーフベクトルの閾値で丸いハイライトを作る
    const float nh = saturate(dot(n, normalize(l + v)));
    const float specThreshold = 1.0f - _SpecSize * 0.15f;
    const float spec = smoothstep(specThreshold, specThreshold + 0.01f + _Smooth * 0.05f, nh) * step(1e-3f, _SpecSize)
                       * step(1e-3f, lit);
    color += spec * 0.5f * gSunColor;

    return float4(MyeApplyFog(color, i.posW), _BaseColor.a * tex.a);
}
