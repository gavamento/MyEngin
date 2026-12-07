// フルスクリーン三角形 VS (グループマスクの全画面パス共通、M109 sub-03)。SV_VertexID だけで頂点バッファ不要

struct GroupMaskVSOut
{
    float4 pos : SV_Position;
};

GroupMaskVSOut VSMain(uint vid : SV_VertexID)
{
    const float2 corners[3] = { float2(-1, -1), float2(-1, 3), float2(3, -1) };
    GroupMaskVSOut o;
    o.pos = float4(corners[vid], 0.0f, 1.0f);
    return o;
}
