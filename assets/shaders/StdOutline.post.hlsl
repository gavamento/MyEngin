// StdOutline.post.hlsl  標準ポスト: 輪郭線 (深度のみ)。AfterTonemap (LDR) 前提
// 深度の段差に線を引く。色は見ない (模様や影では線が出ない)。
// 線形深度 z の「1/z (透視) / z (正射影) の 2 階差分」を z で割った値を見るので、傾いた平面には線が出ず、
// しきい値 _DepthThreshold は距離に依らず相対的に効く。gSceneDepth が無い経路 (AssetPreview 等) では
// 深度が 0 のまま = 差が出ず入力をそのまま返す。透明物は深度を書かないので線が出ない。
// 物単位 (グループ) で使うと、マスクの外では合成で元の絵に戻る。
/*@MyEngineProperties
_Color ("Line Color", Color) = (0, 0, 0, 1)
[Range(1.0, 4.0)] _Thickness ("Thickness (px)", Float) = 1
[Range(0.001, 1.0)] _DepthThreshold ("Depth Threshold", Float) = 0.05
@*/
#include "ProjectPostCommon.hlsli"

cbuffer MyEnginePerEffect : register(b1)
{
    float4 _Color;
    float  _Thickness;
    float  _DepthThreshold;
};

// 深度バッファ値 → 線形のビュー深度
float LinearDepth(float d)
{
    if (gOrtho > 0.5f)
    {
        return gNearZ + d * (gFarZ - gNearZ);
    }
    return gNearZ * gFarZ / max(gFarZ - d * (gFarZ - gNearZ), 1e-6f);
}

float DepthAt(int2 p, int2 size)
{
    return LinearDepth(gSceneDepth.Load(int3(clamp(p, int2(0, 0), size - 1), 0)).r);
}

// 平面なら 0 になる量: 透視は z * (1/zl + 1/zr - 2/z)、正射影は (zl + zr - 2z) / z
float SecondDifference(float zl, float z, float zr)
{
    if (gOrtho > 0.5f)
    {
        return abs(zl + zr - 2.0f * z) / z;
    }
    return abs(z / zl + z / zr - 2.0f);
}

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const float4 c = SampleSceneColor(i.uv);
    uint w, h;
    gSceneDepth.GetDimensions(w, h);
    if (w == 0u)
    {
        return c;
    }
    const int2 size = int2(w, h);
    const int2 p = int2(i.pos.xy);
    const int  r = (int)max(round(_Thickness), 1.0f);
    const float z = DepthAt(p, size);
    const float ex = SecondDifference(DepthAt(p - int2(r, 0), size), z, DepthAt(p + int2(r, 0), size));
    const float ey = SecondDifference(DepthAt(p - int2(0, r), size), z, DepthAt(p + int2(0, r), size));
    const float edge = smoothstep(_DepthThreshold, _DepthThreshold * 2.0f, max(ex, ey));
    return float4(lerp(c.rgb, _Color.rgb, edge * _Color.a), c.a);
}
