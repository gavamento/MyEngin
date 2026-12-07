// StdMatcap.surface.hlsl  標準表面: マットキャップ
// 用途: 法線を視線基準の座標 (右・上・手前) に直し、その x, y で球の絵 (matcap) を引いて色にする。
//       光源や影に依らず、立体感と質感が 1 枚の絵で決まる (ライトの無い暗いシーンでも立体に見える)。
//       _UseMatcapTex 0 = 手続きの matcap (左上からの明暗 + 縁の光 + ハイライト。色は元の色に掛け、ハイライトは足す)、1 = _MatcapTex を使う。
// 注意: 視線基準の軸は画素ごとの視線ベクトルと世界の上方向から作る近似で、カメラのロールには追従しない。
//       ライティング・影・フォグは使わない (見た目はカメラ向きだけで決まる)。Deferred でも GBuffer の外で描かれる。
//       _BaseColor / _MainTex は全体上書きで元マテリアルから引き継がれる。
/*@MyEngineProperties
_BaseColor ("Base Color", Color) = (1, 1, 1, 1)
_MainTex ("Main Tex", 2D) = "white" {}
_MatcapTex ("Matcap Tex", 2D) = "white" {}
[Range(0, 1)] _UseMatcapTex ("Use Matcap Tex (0 = procedural)", Float) = 0
[Range(0, 4)] _Intensity ("Intensity", Float) = 1
@*/
#include "MyEngineSurface.hlsli"

cbuffer MyEnginePerMaterial
{
    float4 _BaseColor;
    float _UseMatcapTex;
    float _Intensity;
};

Texture2D _MainTex;
Texture2D _MatcapTex;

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

// 視線基準の法線 m (x = 右、y = 上、z = 手前) から手続きの陰影を作る。
// shade は元の色に掛ける明暗 (1 超えで元より明るくなる)、glow は色を問わず足すハイライトと縁。
// 乗算だけだと暗い元の色では何も見えないため、明暗の幅を広げ、ハイライトは加算にしている
void ProceduralMatcap(float3 m, out float3 shade, out float3 glow)
{
    const float3 lightDir = normalize(float3(-0.45f, 0.65f, 0.6f));
    const float diffuse = saturate(dot(m, lightDir));
    const float rim = pow(1.0f - saturate(m.z), 3.0f);
    const float spec = pow(saturate(dot(m, normalize(lightDir + float3(0, 0, 1)))), 48.0f);
    shade = lerp(0.3f, 1.7f, diffuse * 0.85f + 0.15f * m.z);
    glow = float3(0.12f, 0.16f, 0.24f) * rim * 0.9f + spec * 0.7f; // 縁に冷たい色を少し
}

float4 PSMain(VSOut i) : SV_Target
{
    const float3 n = normalize(i.normalW);
    const float3 v = normalize(gCameraPos - i.posW);
    // 視線基準の右・上 (視線が真上・真下に近いときは世界の X を右にして退避)
    float3 right = cross(float3(0, 1, 0), v);
    right = dot(right, right) > 1e-6f ? normalize(right) : float3(1, 0, 0);
    const float3 up = cross(v, right);
    const float3 m = float3(dot(n, right), dot(n, up), dot(n, v));

    const float4 tex = _MainTex.Sample(gSampler, i.uv);
    const float3 albedo = _BaseColor.rgb * tex.rgb;
    float3 color;
    if (_UseMatcapTex > 0.5f) {
        const float3 matcap = _MatcapTex.Sample(gSampler, float2(m.x * 0.5f + 0.5f, 0.5f - m.y * 0.5f)).rgb;
        color = albedo * matcap * _Intensity;
    } else {
        float3 shade;
        float3 glow;
        ProceduralMatcap(m, shade, glow);
        color = albedo * shade * _Intensity + glow * _Intensity;
    }
    return float4(color, _BaseColor.a * tex.a);
}
