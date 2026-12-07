// StdHueShift.post.hlsl  標準ポスト: 色相シフト / 反転。AfterTonemap (LDR) 前提
// RGB を灰色軸 (1,1,1) まわりに _Hue 度回す (輝度はほぼ保つ)。_Invert = 1 で最後に 1 - x (ネガ)。
// _Hue = 0 かつ _Invert = 0 は無変化。
/*@MyEngineProperties
[Range(0.0, 360.0)] _Hue ("Hue Shift (deg)", Float) = 60
[Range(0.0, 1.0)] _Invert ("Invert", Float) = 0
@*/
#include "ProjectPostCommon.hlsli"

cbuffer MyEnginePerEffect : register(b1)
{
    float _Hue;
    float _Invert;
};

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const float4 c = SampleSceneColor(i.uv);
    const float3 axis = float3(0.57735027f, 0.57735027f, 0.57735027f);
    const float  a = radians(_Hue);
    const float  cosA = cos(a);
    const float  sinA = sin(a);
    const float3 rotated = c.rgb * cosA + cross(axis, c.rgb) * sinA + axis * dot(axis, c.rgb) * (1.0f - cosA);
    const float3 shifted = saturate(rotated);
    return float4(lerp(shifted, 1.0f - shifted, saturate(_Invert)), c.a);
}
