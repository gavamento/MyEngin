// StdGrayscale.post.hlsl  標準ポスト: グレー / セピア。AfterTonemap (LDR) 前提
// _Sepia = 0 でグレー、1 でセピア。_Amount = 元の色との混ぜ具合 (0 = 無変化)。
/*@MyEngineProperties
[Range(0.0, 1.0)] _Amount ("Amount", Float) = 1
[Range(0.0, 1.0)] _Sepia ("Sepia (0 = Gray, 1 = Sepia)", Float) = 0
@*/
#include "ProjectPostCommon.hlsli"

cbuffer MyEnginePerEffect : register(b1)
{
    float _Amount;
    float _Sepia;
};

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const float4 c = SampleSceneColor(i.uv);
    const float  gray = dot(c.rgb, float3(0.2126f, 0.7152f, 0.0722f));
    const float3 sepia = gray * float3(1.2f, 1.0f, 0.8f);
    const float3 toned = lerp(float3(gray, gray, gray), sepia, saturate(_Sepia));
    return float4(lerp(c.rgb, toned, saturate(_Amount)), c.a);
}
