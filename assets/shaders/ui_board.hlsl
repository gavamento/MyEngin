// M111: シーンビューの UI 板。別 RT に描いた UI (事前乗算済みの色 + 被覆率 α) を、
// ワールドの XY 平面 (z = 0) の四角形として貼る。ブレンドは One / InvSrcAlpha (C++ 側)。
// 頂点バッファなし: SV_VertexID から 4 隅を作る。板の左下がワールド原点。

cbuffer PerBoard : register(b0)
{
    float4x4 gViewProj; // 転置して送る (EditorLinePass と同じ)
    float2 gBoardSize;  // キャンバス寸法 = ワールド寸法 (1 キャンバス単位 = 1 ワールド単位)
    float2 _pad;
};

Texture2D gBoard : register(t0);
SamplerState gTrilinear : register(s0); // LINEAR + ミップ / CLAMP

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
};

VSOut VSMain(uint vid : SV_VertexID)
{
    // 三角形 2 枚 (0,1,2) (2,1,3)。(0,0) = 左下、(1,1) = 右上
    const float2 corner[6] = {
        float2(0, 0), float2(0, 1), float2(1, 0),
        float2(1, 0), float2(0, 1), float2(1, 1),
    };
    const float2 c = corner[vid];
    VSOut o;
    o.pos = mul(float4(c * gBoardSize, 0.0, 1.0), gViewProj);
    o.uv = float2(c.x, 1.0 - c.y); // テクスチャは左上原点
    return o;
}

float4 PSMain(VSOut i) : SV_TARGET
{
    return gBoard.Sample(gTrilinear, i.uv);
}
