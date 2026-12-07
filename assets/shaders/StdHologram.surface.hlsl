// StdHologram.surface.hlsl  標準表面: ホログラム (半透明・走査線・フレネル・ちらつき)
// 用途: 縁ほど濃く光り、世界の高さ方向に走査線が流れ、ときどきちらつく半透明の青い像。
//       ライブラリから追加すると「半透明にする」が既定で ON (元の物が不透明でも半透明で描く)。
// 注意: 半透明でないマテリアルで使うと alpha は無視され、不透明な発光体になる。半透明は深度を書かないので、
//       自己の裏側が透けて見える (「両面」を ON にするとより立体的)。時間は gTime (描画通番 / 60)。
//       引き継ぎ対象 (_BaseColor / _MainTex) は持たない = 元の色は使わず _Color で決める。
//       Deferred では光パスの後に描かれ、この物に SSAO / SSR / デカールが掛からない。
/*@MyEngineProperties
[HDR] _Color ("Color", Color) = (0.2, 0.85, 1.2, 1)
[Range(1, 64)] _ScanlineDensity ("Scanline Density (lines / m)", Float) = 14
[Range(-4, 4)] _ScanlineSpeed ("Scanline Speed (cycles / sec)", Float) = 0.5
[Range(0.5, 8)] _FresnelPower ("Fresnel Power", Float) = 2.5
[Range(0, 1)] _Flicker ("Flicker", Float) = 0.35
@*/
#include "MyEngineSurface.hlsli"

cbuffer MyEnginePerMaterial
{
    float4 _Color;
    float _ScanlineDensity;
    float _ScanlineSpeed;
    float _FresnelPower;
    float _Flicker;
};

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
};

VSOut VSMain(VSIn v)
{
    VSOut o;
    const float4 worldPos = mul(float4(v.pos, 1.0f), gWorld);
    o.pos = mul(worldPos, gViewProj);
    o.posW = worldPos.xyz;
    o.normalW = normalize(mul(v.normal, (float3x3)gWorld));
    return o;
}

float Hash11(float x)
{
    x = frac(x * 0.1031f);
    x *= x + 33.33f;
    x *= x + x;
    return frac(x);
}

float4 PSMain(VSOut i) : SV_Target
{
    const float3 n = normalize(i.normalW);
    const float3 v = normalize(gCameraPos - i.posW);
    const float fresnel = pow(1.0f - saturate(abs(dot(n, v))), _FresnelPower);

    // 走査線: 世界の高さに沿った縞が上へ流れる
    const float phase = (i.posW.y * _ScanlineDensity - gTime * _ScanlineSpeed) * 6.2831853f;
    const float scan = smoothstep(0.35f, 0.9f, 0.5f + 0.5f * sin(phase));

    // ちらつき: 1/30 秒ごとの乱数で明るさを揺らし、まれに大きく落ちる
    const float tick = floor(gTime * 30.0f);
    const float jitter = Hash11(tick);
    const float dropout = step(0.96f, Hash11(floor(gTime * 10.0f) + 17.0f));
    const float flicker = 1.0f - _Flicker * (0.5f * jitter * jitter + 0.5f * dropout);

    const float glow = (0.3f + 1.4f * fresnel + 0.6f * scan) * flicker;
    const float alpha = saturate(_Color.a * (0.14f + 0.8f * fresnel + 0.3f * scan) * flicker);
    return float4(MyeApplyFog(_Color.rgb * glow, i.posW), alpha);
}
