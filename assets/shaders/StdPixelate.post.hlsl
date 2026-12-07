// StdPixelate.post.hlsl  標準ポスト: ピクセル化。AfterTonemap (LDR) 前提
// 画面を _PixelSize px の正方ブロックに区切り、各ブロックの中心の色で塗る。
// ブロックの大きさは画面 px 基準 (解像度が変わると見た目の粗さも変わる)。
/*@MyEngineProperties
[Range(1.0, 64.0)] _PixelSize ("Pixel Size (px)", Float) = 6
@*/
#include "ProjectPostCommon.hlsli"

cbuffer MyEnginePerEffect : register(b1)
{
    float _PixelSize;
};

float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    const float2 screen = float2(gScreenW, gScreenH);
    const float  size   = max(_PixelSize, 1.0f);
    const float2 block  = floor(i.uv * screen / size);
    const float2 uv     = (block + 0.5f) * size / screen;
    return SampleSceneColor(uv);
}
