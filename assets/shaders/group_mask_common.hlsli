// グループマスクの描画の共通部 (M109 sub-03)。静的 / スキンの VS が共有する CB と PS。
// 出力: グループ 1..4 を MRT0 の RGBA、グループ 5..8 を MRT1 の RGBA へ (1 = そのグループの物)。
// ブレンドは MAX (C++ の GroupMaskPass が設定)。

cbuffer GroupMaskObject : register(b0)
{
    float4x4 gMVP;  // transpose(world * view * projNoJitter) (CPU で合成済み)
    uint     gMask; // 物の実効グループマスク (bit i = グループ i+1)
    uint3    gPad;
};

struct GroupMaskPSOut
{
    float4 maskLow  : SV_Target0; // グループ 1..4
    float4 maskHigh : SV_Target1; // グループ 5..8
};

GroupMaskPSOut PSMain(float4 pos : SV_Position)
{
    GroupMaskPSOut o;
    o.maskLow  = float4((float)((gMask >> 0) & 1u), (float)((gMask >> 1) & 1u),
                        (float)((gMask >> 2) & 1u), (float)((gMask >> 3) & 1u));
    o.maskHigh = float4((float)((gMask >> 4) & 1u), (float)((gMask >> 5) & 1u),
                        (float)((gMask >> 6) & 1u), (float)((gMask >> 7) & 1u));
    return o;
}
