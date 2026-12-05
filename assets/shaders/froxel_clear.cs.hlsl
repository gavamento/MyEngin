// M57a: フロクセルグリッドのクリア CS。使うのは `Editor.exe --froxel-probe` (VolumeTexture.cpp) の計測だけ。
// 背景: docs/history/shaders-core-platform.md「froxel_clear.cs.hlsl — M57a で何を測ったか」
// FL11_0 の typed UAV ロードは R32 系限定だが、ここはストアしかしないので R16G16B16A16_FLOAT で通る

// MYE_FROXEL_GROUP の正本は froxel_common.hlsli (C++ の mye::froxel::kGroupSize とは規則 9 が照合)
#include "froxel_common.hlsli"

// C++ の FroxelClearCB (VolumeTexture.cpp) とレイアウト一致 (32 バイト)
cbuffer FroxelClearCB : register(b0)
{
    uint3 gFroxelGridSize; // グリッドの実寸 (セル数)。境界のはみ出しを弾くのに使う
    uint gFroxelPad;
    float4 gFroxelClearValue; // rgb = inscatter / a = 消散 (注入の出力と同じ意味)
};

RWTexture3D<float4> gFroxelOut : register(u0);

[numthreads(MYE_FROXEL_GROUP, MYE_FROXEL_GROUP, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    // グリッド寸法は kGroupSize の倍数とは限らない (160x90x64 の 90)。範囲外は明示的に落とす
    if (any(id >= gFroxelGridSize)) {
        return;
    }
    gFroxelOut[id] = gFroxelClearValue;
}
