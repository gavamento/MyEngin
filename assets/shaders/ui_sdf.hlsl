// ゲーム内 UI の SDF 文字 (M111g): UITextStyle を持つ文字だけがこのシェーダを通る。
// 頂点は ui.hlsl と同じ (ピクセル座標 + uv + 色)。テクスチャは R8 の距離場 (SdfFontAtlas)。
//   値 = 縁で kEdge (128/255)、内側へ 1 焼き px 進むごとに増え、外側は減る (飽和は縁から 6 焼き px)。
// 縁のアンチエイリアス幅は画面空間の微分で決める = 何倍に拡大縮小しても縁が約 1 画素で滑らか。

cbuffer UICB : register(b0)
{
    float2 gInvScreen; // (1/width, 1/height)
    float2 gPad;
};

struct VSIn
{
    float2 pos : POSITION;   // ピクセル座標 (左上原点)
    float2 uv : TEXCOORD;
    float4 color : COLOR;
};

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD;
    float4 color : COLOR;
};

VSOut VSMain(VSIn i)
{
    VSOut o;
    float2 ndc = float2(i.pos.x * gInvScreen.x * 2.0 - 1.0, 1.0 - i.pos.y * gInvScreen.y * 2.0);
    o.pos = float4(ndc, 0.0, 1.0);
    o.uv = i.uv;
    o.color = i.color;
    return o;
}

Texture2D gTex : register(t0);
SamplerState gSamp : register(s0);

static const float kEdge = 128.0 / 255.0; // SdfFontAtlas::kOnEdge

float4 PSMain(VSOut i) : SV_TARGET
{
    float d = gTex.Sample(gSamp, i.uv).r;
    // 画面 1 画素ぶんの d の変化。縁をその幅で smoothstep する (総幅 約 1 画素)
    float2 g = float2(ddx(d), ddy(d));
    float w = max(length(g), 1e-4) * 0.5;
    float coverage = smoothstep(kEdge - w, kEdge + w, d);
    return float4(i.color.rgb, i.color.a * coverage);
}
