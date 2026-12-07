// StdWobble.surface.hlsl  標準表面: 頂点の揺れ (ゼリーのように波打つ)
// 用途: ワールド位置から決まる 3 方向の波で頂点を動かす。変位はエンジンの生成エントリ経由で影 (CSM)・
//       速度 (TAA) にも反映される (VSMain の gWorld / gTime / gViewProj は static を読む規約)。
//       動かす向きは位置だけで決まり法線に依らない = 面ごとに頂点が分かれた箱でも継ぎ目が割れない。
// 注意: 頂点を外へ動かすので、視錐台カリングと影の境界が足りなくなる。ライブラリの既定の「境界の余白」
//       (既定の振幅 0.06 に対して 0.1 m) を、_Amplitude を上げたら 1.6 倍を目安に広げること (窓が提案する)。
//       法線は動かさない (揺れの陰影は付かない)。時間は gTime (描画通番 / 60)。シミュレーションには入らない。
//       Deferred ではこの物に SSAO / SSR / デカールが掛からない。
//       _BaseColor / _MainTex は全体上書きで元マテリアルから引き継がれる。
/*@MyEngineProperties
_BaseColor ("Base Color", Color) = (1, 1, 1, 1)
_MainTex ("Main Tex", 2D) = "white" {}
[Range(0, 1)] _Amplitude ("Amplitude (m)", Float) = 0.06
[Range(0, 8)] _Frequency ("Frequency (Hz)", Float) = 1.2
[Range(0.1, 10)] _WaveLength ("Wave Length (m)", Float) = 1.2
@*/
#include "MyEngineSurface.hlsli"

cbuffer MyEnginePerMaterial
{
    float4 _BaseColor;
    float _Amplitude;
    float _Frequency;
    float _WaveLength;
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
    float3 posW = mul(float4(v.pos, 1.0f), gWorld).xyz;
    const float k = 6.2831853f / max(_WaveLength, 1e-3f);
    const float t = gTime * _Frequency * 6.2831853f;
    const float phase = dot(posW, float3(1.0f, 1.3f, 0.7f)) * k;
    posW += _Amplitude * float3(sin(phase + t), 0.6f * sin(phase * 1.3f + t * 1.1f + 1.7f), cos(phase * 0.9f + t * 0.9f));
    o.pos = mul(float4(posW, 1.0f), gViewProj);
    o.posW = posW;
    o.normalW = normalize(mul(v.normal, (float3x3)gWorld));
    o.uv = v.uv;
    return o;
}

float4 PSMain(VSOut i) : SV_Target
{
    const float3 n = normalize(i.normalW);
    const float lit = saturate(dot(n, -gSunDirection)) * MyeSunShadow(i.posW);
    const float4 tex = _MainTex.Sample(gSampler, i.uv);
    const float3 color = _BaseColor.rgb * tex.rgb * (gAmbient + gSunColor * lit);
    return float4(MyeApplyFog(color, i.posW), _BaseColor.a * tex.a);
}
