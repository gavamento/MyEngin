// ゲーム内 UI の SDF 文字 (M111g): UITextStyle を持つ文字だけがこのシェーダを通る。
// テクスチャは R8 の距離場 (SdfFontAtlas)。1 回の描画で 影 → 縁取り → 本体 を合成する (M111h)。
//   値 = 縁で kEdge (128/255)、内側へ 1 焼き px 進むごとに増え、外側は減る (飽和は縁から 6 焼き px)。
// 縁のアンチエイリアス幅は画面空間の微分で決める = 何倍に拡大縮小しても縁が約 1 画素で滑らか。

cbuffer UICB : register(b0)
{
    float2 gInvScreen; // (1/width, 1/height)
    float2 gPad;
};

// 頂点は UIRenderer::SdfVertex と同じ並び。書式 (太字・縁取り・影) は CPU で距離場の単位へ換算済みで頂点に載る。
//   edges = (本体の縁, 縁取りの外縁 (<= 0 で無し), 影の UV ずれ x, y)
//   blur  = (影のぼかし, 影の有無 0/1, -, -)
//   rect  = このグリフの UV 範囲 (umin, vmin, umax, vmax)。外は距離 0 (隣のグリフを読まない。影のために四角形を広げている)
struct VSIn
{
    float2 pos : POSITION;   // ピクセル座標 (左上原点)
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    float4 outlineColor : COLOR1;
    float4 shadowColor : COLOR2;
    float4 rect : TEXCOORD1;
    float4 edges : TEXCOORD2;
    float4 blur : TEXCOORD3;
};

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    float4 outlineColor : COLOR1;
    float4 shadowColor : COLOR2;
    nointerpolation float4 rect : TEXCOORD1;
    nointerpolation float4 edges : TEXCOORD2;
    nointerpolation float4 blur : TEXCOORD3;
};

VSOut VSMain(VSIn i)
{
    VSOut o;
    float2 ndc = float2(i.pos.x * gInvScreen.x * 2.0 - 1.0, 1.0 - i.pos.y * gInvScreen.y * 2.0);
    o.pos = float4(ndc, 0.0, 1.0);
    o.uv = i.uv;
    o.color = i.color;
    o.outlineColor = i.outlineColor;
    o.shadowColor = i.shadowColor;
    o.rect = i.rect;
    o.edges = i.edges;
    o.blur = i.blur;
    return o;
}

Texture2D gTex : register(t0);
SamplerState gSamp : register(s0);

// 範囲の外は距離 0 として読む。導関数が飛ばないよう、サンプルは常に範囲内へ丸めたもので行う
float SampleGlyph(float2 uv, float4 rect, out float inside)
{
    float2 c = clamp(uv, rect.xy, rect.zw);
    inside = (all(uv >= rect.xy) && all(uv <= rect.zw)) ? 1.0 : 0.0;
    return gTex.Sample(gSamp, c).r * inside;
}

// 手前の層 (src, 事前乗算済み) を奥の層 (dst) の上に重ねる
void Over(inout float3 dstRgb, inout float dstA, float3 srcColor, float srcA)
{
    dstRgb = srcColor * srcA + dstRgb * (1.0 - srcA);
    dstA = srcA + dstA * (1.0 - srcA);
}

float4 PSMain(VSOut i) : SV_TARGET
{
    float inside, insideS;
    float d = SampleGlyph(i.uv, i.rect, inside);
    // 影の位置の距離場。有無に関わらず同じ命令で読む (導関数を分岐の中で使わない)
    float dS = SampleGlyph(i.uv - i.edges.zw, i.rect, insideS);
    // 画面 1 画素ぶんの d の変化。縁をその幅で smoothstep する (総幅 約 1 画素)
    float2 g = float2(ddx(d), ddy(d));
    float w = max(length(g), 1e-4) * 0.5;

    float bodyEdge = i.edges.x;
    float outlineEdge = i.edges.y;

    float3 rgb = float3(0.0, 0.0, 0.0);
    float a = 0.0;
    // 影 → 縁取り → 本体の順に重ねる。影は縁取りまで含めた輪郭から落とす
    if (i.blur.y > 0.5) {
        float shadowEdge = outlineEdge > 0.0 ? outlineEdge : bodyEdge;
        float ws = w + i.blur.x;
        float cov = smoothstep(max(shadowEdge - ws, 0.0), shadowEdge + ws, dS);
        Over(rgb, a, i.shadowColor.rgb, i.shadowColor.a * cov);
    }
    if (outlineEdge > 0.0) {
        Over(rgb, a, i.outlineColor.rgb, i.outlineColor.a * smoothstep(outlineEdge - w, outlineEdge + w, d));
    }
    Over(rgb, a, i.color.rgb, i.color.a * smoothstep(bodyEdge - w, bodyEdge + w, d));

    // 事前乗算 → 通常の (SrcAlpha, InvSrcAlpha) ブレンドに合う非事前乗算へ戻す
    return float4(a > 1e-5 ? rgb / a : i.color.rgb, a);
}
