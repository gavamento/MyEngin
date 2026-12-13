#include "Engine/Engine/UI/UIRenderer.h"

#include "Engine/Engine/UI/UIInteraction.h" // M70c: hover/press の正本

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <cstring>

#include "Engine/Core/Asset/AssetGuidResolver.h"
#include "Engine/Core/Asset/ImportMetaResolver.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/UI/UIGeometry.h"
#include "Engine/Engine/UI/UIInputField.h" // M111k: InputField の配置 (キャレット・選択・スクロール)
#include "Engine/Engine/UI/UILayout.h"
#include "Engine/Engine/UI/UILayoutGroup.h" // M75e: LayoutScratch
#include "Engine/Engine/UI/UITextLayout.h"
#include "Engine/Engine/UI/UITextMetrics.h" // M75d: 行高の一致を固定するだけ
#include "Engine/Engine/UI/UITextShape.h"   // M111g: UITextStyle 付きの文字の組版
#include "Engine/Engine/UI/UIWidgets.h"     // M75f: Selectable の色 / 画像と Toggle のチェックマーク
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Shader/ShaderManager.h"

using namespace DirectX;
using Microsoft::WRL::ComPtr;

namespace mye {

// sim 側の計測表 (uitext) は行高を自前で持つ。描画の行高とずれると Layout の箱と行送りが食い違うので機械照合する
static_assert(uitext::kLineH == FontAtlas::kUILineH,
              "uitext::kLineH must equal FontAtlas::kUILineH");
namespace {

// 解決済み矩形 (float px) → シザー矩形。RT 外へはみ出す分は D3D が切るので clamp 不要
D3D11_RECT ToScissor(const uilayout::UIRect& r)
{
    D3D11_RECT s;
    s.left = static_cast<LONG>(std::lroundf(r.x));
    s.top = static_cast<LONG>(std::lroundf(r.y));
    s.right = static_cast<LONG>(std::lroundf(r.x + r.w));
    s.bottom = static_cast<LONG>(std::lroundf(r.y + r.h));
    return s;
}

bool SameScissor(const D3D11_RECT& a, const D3D11_RECT& b)
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

// M111g: 1 回の Render で SDF を焼いてよい字数。焼きは漢字 1 字で数 ms かかるので、初出の多いフレームでも
// 引っかからないよう区切り、残りは次のフレームへ送る (その間その文字は描かない)
constexpr int kSdfBakePerFrame = 24;

// 末尾「…」(Overflow = 2) が使う文字。U+2026 がフォントに無いときの "..." の '.' も一緒に焼く
constexpr const char* kEllipsisBakeText = "\xE2\x80\xA6.";

// 焼く文字列。リッチテキストのタグ (<b> など) は描かないので焼かない (解釈できないタグは文字として残る)
const char* BakeSource(const char* text, const UITextStyleComponent& style, uitext::RichText& scratch)
{
    if (text == nullptr || !style.richText || std::strchr(text, '<') == nullptr) {
        return text;
    }
    uitext::ParseRichText(text, uitext::TextRun{}, 1.0f, scratch);
    return scratch.text.c_str();
}

// M111h: 太字は縁のしきい値を下げる量 (距離場の単位。spread の 15%。仮置き)
constexpr float kSdfBoldShift = 0.15f * SdfFontAtlas::kEdgeValue;
// 縁取りの外縁・影の縁がこれ未満になると、距離場が飽和して 0 の外側まで塗ってしまう
constexpr float kSdfMinOuterEdge = 0.03f;
// 影のぼかしの最大 (ぼかし 1.0 のとき、焼き px 3 個ぶん)
constexpr float kSdfMaxBlur = 3.0f * SdfFontAtlas::kValuePerPx;
// 縁取り幅の上限 (行高に対する割合) は UITextShape.h の kOutlineMaxLineFraction。距離場が表せる範囲に収まること
static_assert(uitext::kOutlineMaxLineFraction * SdfFontAtlas::kBakePx * SdfFontAtlas::kValuePerPx
                  < SdfFontAtlas::kEdgeValue - kSdfMinOuterEdge,
              "kOutlineMaxLineFraction exceeds what the SDF can represent");

} // namespace

bool UIRenderer::Init(GraphicsDevice& device, ShaderManager& shaders,
                      const std::wstring& assetsRoot, bool fontEmbedded)
{
    ID3D11Device* dev = device.Device();
    shader_ = shaders.Load("ui");
    shaderSdf_ = shaders.Load("ui_sdf"); // M111g: UITextStyle の SDF 文字

    D3D11_BUFFER_DESC cbd = {};
    cbd.ByteWidth = sizeof(XMFLOAT4); // (invW, invH, pad, pad)
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(dev->CreateBuffer(&cbd, nullptr, cb_.GetAddressOf()))) {
        return false;
    }

    D3D11_SAMPLER_DESC smp = {};
    // 画像/8x8 ビットマップフォントは POINT でにじまず crisp に
    smp.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    smp.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(dev->CreateSamplerState(&smp, sampler_.GetAddressOf()))) {
        return false;
    }
    // TTF フォントはベイク 32px → 表示 10px 級の縮小になるので LINEAR (M34)
    smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    if (FAILED(dev->CreateSamplerState(&smp, samplerLinear_.GetAddressOf()))) {
        return false;
    }

    D3D11_BLEND_DESC bld = {};
    bld.RenderTarget[0].BlendEnable = TRUE;
    bld.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bld.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bld.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bld.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bld.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bld.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bld.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(dev->CreateBlendState(&bld, blend_.GetAddressOf()))) {
        return false;
    }

    D3D11_DEPTH_STENCIL_DESC dd = {};
    dd.DepthEnable = FALSE; // UI は最前面 (深度テスト無し)
    if (FAILED(dev->CreateDepthStencilState(&dd, depthOff_.GetAddressOf()))) {
        return false;
    }

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    rd.ScissorEnable = TRUE; // M51e: clipChildren。クリップ無し要素は RT 全域シザー
    if (FAILED(dev->CreateRasterizerState(&rd, raster_.GetAddressOf()))) {
        return false;
    }

    font_.Init(device, assetsRoot, fontEmbedded); // 失敗しても UI 自体は動く (テキストが出ないだけ)

    ready_ = true;
    return true;
}

void UIRenderer::Shutdown()
{
    cb_.Reset();
    vb_.Reset();
    vbCapacity_ = 0; // 0 に戻さないと復旧後に vb_ 無しで Map する
    sdfVb_.Reset();
    sdfVbCapacity_ = 0;
    prebakedWorld_ = nullptr; // 復旧後は焼き直すので先焼きもやり直す
    prebakedClearCount_ = 0;
    sampler_.Reset();
    samplerLinear_.Reset();
    imageLinear_.clear();
    blend_.Reset();
    depthOff_.Reset();
    raster_.Reset();
    font_.Shutdown();
    defaultSdf_.Shutdown();
    defaultSdfTried_ = false;
    defaultFace_.Reset();
    defaultFaceTried_ = false;
    assetSdf_.clear();
    verts_.clear();
    sdfVerts_.clear();
    batches_.clear();
    ready_ = false;
}

bool UIRenderer::ImageUsesLinear(AssetID texture)
{
    const auto it = imageLinear_.find(texture.value);
    if (it != imageLinear_.end()) {
        return it->second;
    }
    // GUID から元のファイルを引いて .meta を読む。GUID を持たない画像 (.meta 無し) は従来どおり POINT
    bool linear = false;
    const std::wstring path = assetguid::ResolvePath(texture.value);
    if (!path.empty()) {
        importmeta::TextureImportSettings imp;
        importmeta::Resolve(path, imp);
        linear = imp.filter == 1;
    }
    imageLinear_.emplace(texture.value, linear);
    return linear;
}

namespace uirender {

bool ClipQuad(QuadPx& q, float cx, float cy, float cw, float ch)
{
    const float x0 = std::max(q.x, cx);
    const float y0 = std::max(q.y, cy);
    const float x1 = std::min(q.x + q.w, cx + cw);
    const float y1 = std::min(q.y + q.h, cy + ch);
    if (!(x1 > x0) || !(y1 > y0)) {
        return false; // 矩形の外 (NaN もここで落ちる)
    }
    if (x0 == q.x && y0 == q.y && x1 == q.x + q.w && y1 == q.y + q.h) {
        return true; // 収まっている: 値を作り直さない
    }
    // x1 > x0 は [q.x, q.x + q.w] の中なので q.w > 0 (q.h も同じ)
    const float du = (q.u1 - q.u0) / q.w;
    const float dv = (q.v1 - q.v0) / q.h;
    const float u0 = q.u0 + (x0 - q.x) * du;
    const float u1 = q.u0 + (x1 - q.x) * du;
    const float v0 = q.v0 + (y0 - q.y) * dv;
    const float v1 = q.v0 + (y1 - q.y) * dv;
    q.x = x0;
    q.y = y0;
    q.w = x1 - x0;
    q.h = y1 - y0;
    q.u0 = u0;
    q.u1 = u1;
    q.v0 = v0;
    q.v1 = v1;
    return true;
}

void XformRectBounds(const float xf[6], float& x, float& y, float& w, float& h)
{
    const float cornersX[4] = { x, x + w, x + w, x };
    const float cornersY[4] = { y, y, y + h, y + h };
    float minX = 0.0f;
    float minY = 0.0f;
    float maxX = 0.0f;
    float maxY = 0.0f;
    for (int i = 0; i < 4; ++i) {
        // PushQuad の頂点の変換と同じ式
        const float px = xf[0] * cornersX[i] + xf[2] * cornersY[i] + xf[4];
        const float py = xf[1] * cornersX[i] + xf[3] * cornersY[i] + xf[5];
        minX = i == 0 ? px : std::min(minX, px);
        minY = i == 0 ? py : std::min(minY, py);
        maxX = i == 0 ? px : std::max(maxX, px);
        maxY = i == 0 ? py : std::max(maxY, py);
    }
    x = minX;
    y = minY;
    w = maxX - minX;
    h = maxY - minY;
}

} // namespace uirender

void UIRenderer::PushQuad(ID3D11ShaderResourceView* srv, bool linear, float x, float y, float w,
                          float h, float u0, float v0, float u1, float v1, const XMFLOAT4& col)
{
    if (localClipOn_) {
        uirender::QuadPx c{ x, y, w, h, u0, v0, u1, v1 };
        if (!uirender::ClipQuad(c, localClip_[0], localClip_[1], localClip_[2], localClip_[3])) {
            return;
        }
        x = c.x;
        y = c.y;
        w = c.w;
        h = c.h;
        u0 = c.u0;
        v0 = c.v0;
        u1 = c.u1;
        v1 = c.v1;
    }
    if (batches_.empty() || batches_.back().srv != srv || batches_.back().linear != linear
        || batches_.back().sdf || !SameScissor(batches_.back().scissor, curScissor_)) {
        Batch b;
        b.srv = srv;
        b.linear = linear;
        b.sdf = false;
        b.scissor = curScissor_;
        b.start = static_cast<uint32_t>(verts_.size());
        b.count = 0;
        batches_.push_back(b);
    }
    UIVertex q[6] = {
        { { x, y }, { u0, v0 }, col },     { { x + w, y }, { u1, v0 }, col },
        { { x + w, y + h }, { u1, v1 }, col }, { { x, y }, { u0, v0 }, col },
        { { x + w, y + h }, { u1, v1 }, col }, { { x, y + h }, { u0, v1 }, col },
    };
    if (hasXform_) {
        // M75a: 回転/スケール要素だけ頂点を変換する (テキストのグリフも 1 枚ずつ回る)
        for (UIVertex& v : q) {
            const float px = v.pos.x;
            const float py = v.pos.y;
            v.pos.x = xf_[0] * px + xf_[2] * py + xf_[4];
            v.pos.y = xf_[1] * px + xf_[3] * py + xf_[5];
        }
    }
    for (const UIVertex& v : q) {
        verts_.push_back(v);
    }
    batches_.back().count += 6;
}

void UIRenderer::PushTextLine(const char* begin, const char* end, float x, float y, float scale,
                              const XMFLOAT4& col)
{
    if (!begin || !font_.IsReady() || !font_.SRV()) {
        return;
    }
    const float k = font_.GlyphScale(scale); // ベイク px → 画面 px
    const float ascent = font_.AscentPx();
    const bool linear = font_.IsTtf();
    const FontGlyphInfo* fallback = font_.Find(static_cast<uint32_t>('?'));
    float penX = x;
    const char* p = begin;
    while (p < end) {
        const uint32_t cp = fontgeom::Utf8Next(p);
        if (cp == 0) {
            break;
        }
        if (cp < 0x20) {
            continue; // 行分割は textlayout 済み — '\n' もここには来ない前提だが無害
        }
        const FontGlyphInfo* gp = font_.Find(cp);
        if (!gp) {
            gp = fallback;
        }
        if (!gp) {
            continue;
        }
        const FontGlyphInfo& g = *gp;
        // 可視グリフのみクアッド化 (空白は advance だけ)。ベースライン = topY + ascent
        if (g.w > 0.0f && g.h > 0.0f) {
            const float gx = penX + g.xoff * k;
            const float gy = y + (ascent + g.yoff) * k;
            PushQuad(font_.SRV(), linear, gx, gy, g.w * k, g.h * k, g.u0, g.v0, g.u1, g.v1, col);
        }
        penX += g.advance * k;
    }
}

void UIRenderer::PushTextInRect(const char* s, float rx, float ry, float rw, float rh, float scale,
                                const XMFLOAT4& col, int align, bool wrap)
{
    if (!s || !font_.IsReady() || !font_.SRV()) {
        return;
    }
    const float k = font_.GlyphScale(scale);
    const float lineH = LineHeight(scale);
    std::vector<textlayout::Line> lines;
    textlayout::LayoutText(font_.Glyphs(), s, k, wrap, rw, lines);
    if (lines.empty()) {
        return;
    }
    const float totalH = static_cast<float>(lines.size()) * lineH;
    float lineY = ry + textlayout::AlignY(align, totalH, rh);
    for (const textlayout::Line& ln : lines) {
        PushTextLine(ln.begin, ln.end, rx + textlayout::AlignX(align, ln.width, rw), lineY, scale,
                     col);
        lineY += lineH;
    }
}

const uitext::FontFace* UIRenderer::DefaultFace()
{
    if (!font_.IsTtf()) {
        return nullptr; // 内蔵 8x8。送り幅は表 / 固定メトリクス (固定 0.8 行 = 8x8 の 8 px と同じ)
    }
    if (!defaultFaceTried_) {
        defaultFaceTried_ = true;
        const std::vector<uint8_t>& bytes = font_.TtfData();
        defaultFace_.LoadBorrowed(bytes.data(), bytes.size());
    }
    return defaultFace_.Ready() ? &defaultFace_ : nullptr;
}

SdfFontAtlas* UIRenderer::SdfFor(GraphicsDevice& device, AssetID font)
{
    if (const uitext::FontFace* face = uitext::Fonts().Get(font)) {
        std::unique_ptr<SdfFontAtlas>& slot = assetSdf_[font.value];
        if (!slot) {
            slot = std::make_unique<SdfFontAtlas>();
            if (!slot->Init(device, face->Data(), face->Size())) {
                MYE_LOG_WARN("[sdf] font asset %llu: the SDF atlas could not be created - using the "
                             "default font", static_cast<unsigned long long>(font.value));
            }
        }
        if (slot->IsReady()) {
            return slot.get();
        }
        // 作れなかったフォントは既定へ倒す (下へ)
    }
    if (!font_.IsTtf()) {
        return nullptr;
    }
    if (!defaultSdfTried_) {
        defaultSdfTried_ = true;
        const std::vector<uint8_t>& bytes = font_.TtfData();
        if (!defaultSdf_.Init(device, bytes.data(), bytes.size())) {
            MYE_LOG_WARN("[sdf] the default font's SDF atlas could not be created");
        }
    }
    return defaultSdf_.IsReady() ? &defaultSdf_ : nullptr;
}

void UIRenderer::PushSdfQuad(ID3D11ShaderResourceView* srv, float x, float y, float w, float h, float u0,
                             float v0, float u1, float v1, const XMFLOAT4& rect, const SdfStyleBlock& block)
{
    if (localClipOn_) {
        // rect (グリフの UV 範囲) はそのまま。切るのは描く四角形と、それに合わせた UV だけ
        uirender::QuadPx c{ x, y, w, h, u0, v0, u1, v1 };
        if (!uirender::ClipQuad(c, localClip_[0], localClip_[1], localClip_[2], localClip_[3])) {
            return;
        }
        x = c.x;
        y = c.y;
        w = c.w;
        h = c.h;
        u0 = c.u0;
        v0 = c.v0;
        u1 = c.u1;
        v1 = c.v1;
    }
    if (batches_.empty() || batches_.back().srv != srv || !batches_.back().sdf
        || !SameScissor(batches_.back().scissor, curScissor_)) {
        Batch b;
        b.srv = srv;
        b.linear = true;
        b.sdf = true;
        b.scissor = curScissor_;
        b.start = static_cast<uint32_t>(sdfVerts_.size());
        b.count = 0;
        batches_.push_back(b);
    }
    const auto make = [&](float px, float py, float u, float v) {
        return SdfVertex{ { px, py },        { u, v },          block.color, block.outlineColor,
                          block.shadowColor, rect,              block.edges, block.blur };
    };
    SdfVertex q[6] = {
        make(x, y, u0, v0),         make(x + w, y, u1, v0),     make(x + w, y + h, u1, v1),
        make(x, y, u0, v0),         make(x + w, y + h, u1, v1), make(x, y + h, u0, v1),
    };
    if (hasXform_) {
        for (SdfVertex& v : q) {
            const float px = v.pos.x;
            const float py = v.pos.y;
            v.pos.x = xf_[0] * px + xf_[2] * py + xf_[4];
            v.pos.y = xf_[1] * px + xf_[3] * py + xf_[5];
        }
    }
    for (const SdfVertex& v : q) {
        sdfVerts_.push_back(v);
    }
    batches_.back().count += 6;
}

// 要素の色 col の上に、区間の色 (<color>) を載せる。RGB は区間の値、α は区間の α × 要素の α
// (フェードで区間の色も一緒に消える)
static XMFLOAT4 RunColor(const uitext::TextRun& run, const XMFLOAT4& col)
{
    if (!run.hasColor) {
        return col;
    }
    const auto channel = [&](int shift) {
        return static_cast<float>((run.colorRgba >> shift) & 0xFFu) / 255.0f;
    };
    return { channel(24), channel(16), channel(8), channel(0) * col.w };
}

// 区間の倍率 (1000 = 1.0) → float。1000 は 1.0f そのもの (リッチテキストが無い文字の寸法を変えない)
static float ScaleOfMilli(int32_t scaleMilli)
{
    return scaleMilli == 1000 ? 1.0f : static_cast<float>(scaleMilli) / 1000.0f;
}

// グリフの上端 (実 px)。行のベースラインは行の最大倍率の文字で決まり、小さい文字はベースラインを揃える。
// ascent / yoff は焼き px、kLine / kRun は行・区間の倍率を掛けた焼き px → 実 px
static float GlyphTopPx(float lineTop, float ascent, float yoff, float kLine, float kRun, bool sameScale)
{
    return sameScale ? lineTop + (ascent + yoff) * kRun : lineTop + ascent * kLine + yoff * kRun;
}

// 縁取り・影の共通の寸法 (キャンバス単位 → 実 px。色の α は要素の透明度に従う)
struct UIRenderer::StyledDecor {
    XMFLOAT4 outlineColor;
    XMFLOAT4 shadowColor;
    float outlinePx = 0.0f;
    float shadowDx = 0.0f;
    float shadowDy = 0.0f;
};

void UIRenderer::PushStyledText(GraphicsDevice& device, const char* text,
                                const UITextStyleComponent& style, float rectW, float rectH,
                                float originX, float originY, float fontScale, float canvasScale,
                                const XMFLOAT4& col, int align, bool wrap)
{
    if (!text) {
        return;
    }
    // 組版は sim の Measure と同じ関数・同じ数値 (キャンバス単位)。結果を実 px へ一様に拡大するだけ
    uitext::ShapeForRender(text, fontScale, style, wrap, rectW, rectH, align, DefaultFace(), shaped_);
    // 行高 = 10 × textScale px。Auto Size の要素は組版が選んだ倍率 (shaped_.fontScale) で描く
    const float textScale = shaped_.fontScale * canvasScale;
    // 縁取り・影の色の透明度は要素の透明度に従う (フェードで一緒に消える)
    StyledDecor decor;
    decor.outlineColor = style.outlineColor;
    decor.outlineColor.w *= col.w;
    decor.shadowColor = style.shadowColor;
    decor.shadowColor.w *= col.w;
    decor.outlinePx = std::max(0.0f, style.outlineWidth) * canvasScale;
    decor.shadowDx = style.shadowOffset.x * canvasScale;
    decor.shadowDy = style.shadowOffset.y * canvasScale;

    if (SdfFontAtlas* sdf = SdfFor(device, style.font)) {
        PushStyledSdf(*sdf, style, decor, originX, originY, textScale, canvasScale, col);
    } else {
        PushStyledBitmap(style, decor, originX, originY, textScale, canvasScale, col);
    }
}

// 内蔵 8x8: ビットマップ・点サンプリングのまま (旧経路の PushTextLine と同じ寸法の式)。
// 縁取り = 8 方向 (±幅) の複写を本体の下 / 影 = 1 枚の複写 / 太字 = 送り幅の増分だけずらした重ね描き。ぼかしは無視
void UIRenderer::PushStyledBitmap(const UITextStyleComponent& style, const StyledDecor& decor, float originX,
                                  float originY, float textScale, float canvasScale, const XMFLOAT4& col)
{
    if (!font_.IsReady() || !font_.SRV()) {
        return;
    }
    const float k = font_.GlyphScale(textScale);
    const float ascent = font_.AscentPx();
    const FontGlyphInfo* fallback = font_.Find(static_cast<uint32_t>('?'));
    const auto emit = [&](float dx, float dy, const XMFLOAT4* fixedColor) {
        for (const uitext::ShapedGlyph& g : shaped_.glyphs) {
            const FontGlyphInfo* gp = font_.Find(g.cp);
            if (!gp) {
                gp = fallback;
            }
            if (!gp || gp->w <= 0.0f || gp->h <= 0.0f) {
                continue;
            }
            const uitext::TextRun& run = shaped_.runs[static_cast<size_t>(g.run)];
            const uitext::ShapedLine& line = shaped_.lines[static_cast<size_t>(g.line)];
            const int32_t runMilli = static_cast<int32_t>(run.scaleMilli);
            const float kRun = k * ScaleOfMilli(runMilli);
            const float kLine = k * ScaleOfMilli(line.scaleMilli);
            const float boldShift = run.bold
                ? static_cast<float>(uitext::kBoldAdvanceMilli) * 0.001f * uitext::kLineH * textScale
                    * ScaleOfMilli(runMilli)
                : 0.0f;
            const XMFLOAT4 c = fixedColor != nullptr ? *fixedColor : RunColor(run, col);
            const float gx = originX + g.x * canvasScale + gp->xoff * kRun + dx;
            const float gy = GlyphTopPx(originY + g.y * canvasScale, ascent, gp->yoff, kLine, kRun,
                                        runMilli == line.scaleMilli) + dy;
            PushQuad(font_.SRV(), false, gx, gy, gp->w * kRun, gp->h * kRun, gp->u0, gp->v0, gp->u1, gp->v1, c);
            if (boldShift > 0.0f) {
                PushQuad(font_.SRV(), false, gx + boldShift, gy, gp->w * kRun, gp->h * kRun, gp->u0, gp->v0, gp->u1,
                         gp->v1, c);
            }
        }
    };
    if (style.shadow && decor.shadowColor.w > 0.0f) {
        emit(decor.shadowDx, decor.shadowDy, &decor.shadowColor);
    }
    if (style.outline && decor.outlinePx > 0.0f && decor.outlineColor.w > 0.0f) {
        for (int iy = -1; iy <= 1; ++iy) {
            for (int ix = -1; ix <= 1; ++ix) {
                if (ix != 0 || iy != 0) {
                    emit(static_cast<float>(ix) * decor.outlinePx, static_cast<float>(iy) * decor.outlinePx,
                         &decor.outlineColor);
                }
            }
        }
    }
    emit(0.0f, 0.0f, nullptr);
}

// SDF: 区間 (倍率・太字・色) ごとに距離場の単位への換算を作り直し、グリフごとに四角形を積む
void UIRenderer::PushStyledSdf(SdfFontAtlas& sdf, const UITextStyleComponent& style, const StyledDecor& decor,
                               float originX, float originY, float textScale, float canvasScale,
                               const XMFLOAT4& col)
{
    const float kBase = sdf.GlyphScale(textScale); // 焼き px → 実 px (倍率 1.0 の区間)
    const float ascent = sdf.AscentPx();
    const float inv = 1.0f / static_cast<float>(sdf.Size());
    const bool wantOutline = style.outline && decor.outlinePx > 0.0f && decor.outlineColor.w > 0.0f;
    const bool hasShadow = style.shadow && decor.shadowColor.w > 0.0f;

    // 区間 1 つぶんの塗り。距離場は縁 = kEdgeValue、内側へ焼き px 1 つあたり kValuePerPx 増える。
    // 縁取りの外縁は 0 の手前で止める (上限は fontScale × kOutlineMaxLineFraction × 行高)
    struct Paint {
        SdfStyleBlock block;
        float k = 1.0f;
        float expandPx = 0.0f; // 影のずれとぼかしの分だけ四角形を広げる (実 px)
        float expandUv = 0.0f;
    };
    const auto makePaint = [&](const uitext::TextRun& run) {
        Paint paint;
        paint.k = kBase * ScaleOfMilli(static_cast<int32_t>(run.scaleMilli));
        const float k = paint.k;
        SdfStyleBlock& block = paint.block;
        block.color = RunColor(run, col);
        block.outlineColor = decor.outlineColor;
        block.shadowColor = decor.shadowColor;
        const float bodyEdge = SdfFontAtlas::kEdgeValue - (run.bold ? kSdfBoldShift : 0.0f);
        float outlineEdge = -1.0f; // <= 0: 縁取り無し
        if (wantOutline) {
            const float widthValue = decor.outlinePx / k * SdfFontAtlas::kValuePerPx;
            outlineEdge = std::max(bodyEdge - widthValue, kSdfMinOuterEdge);
        }
        float shadowBlur = 0.0f;
        float shadowDu = 0.0f;
        float shadowDv = 0.0f;
        if (hasShadow) {
            const float shadowEdge = outlineEdge > 0.0f ? outlineEdge : bodyEdge;
            const float blurWanted = std::clamp(style.shadowSoftness, 0.0f, 1.0f) * kSdfMaxBlur;
            shadowBlur = std::clamp(shadowEdge - kSdfMinOuterEdge, 0.0f, blurWanted);
            shadowDu = decor.shadowDx / k * inv;
            shadowDv = decor.shadowDy / k * inv;
            paint.expandPx = std::max(std::fabs(decor.shadowDx), std::fabs(decor.shadowDy))
                + shadowBlur / SdfFontAtlas::kValuePerPx * k;
        }
        block.edges = { bodyEdge, outlineEdge, shadowDu, shadowDv };
        block.blur = { shadowBlur, hasShadow ? 1.0f : 0.0f, 0.0f, 0.0f };
        paint.expandUv = paint.expandPx / k * inv;
        return paint;
    };

    int32_t paintRun = -1;
    Paint paint;
    for (const uitext::ShapedGlyph& g : shaped_.glyphs) {
        const SdfGlyphInfo* gi = sdf.Find(g.cp); // 未焼成 (予算待ち) は描かない。フォントに無い文字は '?'
        if (!gi || gi->w <= 0 || gi->h <= 0) {
            continue;
        }
        if (g.run != paintRun) {
            paint = makePaint(shaped_.runs[static_cast<size_t>(g.run)]);
            paintRun = g.run;
        }
        const uitext::ShapedLine& line = shaped_.lines[static_cast<size_t>(g.line)];
        const int32_t runMilli = static_cast<int32_t>(shaped_.runs[static_cast<size_t>(g.run)].scaleMilli);
        const float kLine = kBase * ScaleOfMilli(line.scaleMilli);
        const float u0 = static_cast<float>(gi->x) * inv;
        const float v0 = static_cast<float>(gi->y) * inv;
        const float u1 = static_cast<float>(gi->x + gi->w) * inv;
        const float v1 = static_cast<float>(gi->y + gi->h) * inv;
        // 隣のグリフを読まないよう、このグリフの範囲の外は距離 0 とする (半画素内側までを有効にする)
        const float half = 0.5f * inv;
        const XMFLOAT4 rect = { u0 + half, v0 + half, u1 - half, v1 - half };
        const float k = paint.k;
        const float top = GlyphTopPx(originY + g.y * canvasScale, ascent, static_cast<float>(gi->yoff), kLine, k,
                                     runMilli == line.scaleMilli);
        PushSdfQuad(sdf.SRV(), originX + g.x * canvasScale + gi->xoff * k - paint.expandPx, top - paint.expandPx,
                    static_cast<float>(gi->w) * k + paint.expandPx * 2.0f,
                    static_cast<float>(gi->h) * k + paint.expandPx * 2.0f, u0 - paint.expandUv, v0 - paint.expandUv,
                    u1 + paint.expandUv, v1 + paint.expandUv, rect, paint.block);
    }
}

// M111k: InputField の文字の要素。組版は共通の 1 本 (uiinput::LayoutView と PushStyledText が同じ入力で Shape を呼ぶ)。
// 選択の矩形 → 文字 → キャレットの順 (選択は文字の下、キャレットは上)。矩形の外へはみ出す分 (横 / 縦のスクロール) は
// シザーで切る。回転 / スケールのある要素は矩形が実位置でないので、変換前の座標で四角形ごと切る (M111q)
void UIRenderer::PushInputFieldText(World& world, GraphicsDevice& device, EntityID owner,
                                    const UITextStyleComponent* authoredStyle, const std::string& display,
                                    float rectW, float rectH, const uilayout::UIRect& rectPx, float fontScale,
                                    int align, float canvasScale, const XMFLOAT4& color)
{
    const auto* field = (!owner.IsNull() && world.IsAlive(owner)) ? world.GetComponent<UIInputFieldComponent>(owner)
                                                                    : nullptr;
    if (field == nullptr) {
        return;
    }
    const UITextStyleComponent style = uiinput::DisplayStyle(authoredStyle);
    if (uitext::InputFieldAdvanceMismatch(style.font, uitext::ActiveFontMetrics().Empty(), DefaultFace() != nullptr)) {
        WarnInputFieldFontOnce(world, owner);
    }
    const uitext::AdvanceSource advance = uitext::RenderAdvanceSource(style.font, DefaultFace());
    // M111m: 変換中の文字は、本文のコピーのキャレット位置 (選択があれば置き換え) へ差し込んで同じ組版に通す。
    // text は変えない (sim には入らない)。差し込んだ範囲 = 下線、未確定の中のカーソル = キャレット
    uiinput::ComposedField composed;
    const bool composing = imeTarget_ && field->editing
        && uiinput::BuildComposedField(*field, imeText_.c_str(), imeCursorCp_, composed);
    const UIInputFieldComponent& shown = composing ? composed.field : *field;
    std::string composedDisplay;
    if (composing) {
        uiinput::BuildDisplayText(shown, composedDisplay);
    }
    const std::string& shownDisplay = composing ? composedDisplay : display;
    uiinput::View view;
    uiinput::LayoutView(shown, shownDisplay, style, fontScale, rectW, rectH, align, advance, shaped_, view);
    std::vector<uiinput::ViewRect> compRects; // 未確定の範囲 (行ごと、スクロール前)
    if (composing) {
        UIInputFieldComponent range = composed.field;
        range.selectionAnchor = composed.start;
        range.caret = composed.end;
        uiinput::View rangeView;
        uiinput::LayoutView(range, shownDisplay, style, fontScale, rectW, rectH, align, advance, shaped_, rangeView);
        compRects = std::move(rangeView.selection);
    }

    const D3D11_RECT savedScissor = curScissor_;
    if (!hasXform_) {
        const D3D11_RECT own = ToScissor(rectPx);
        curScissor_.left = std::max(curScissor_.left, own.left);
        curScissor_.top = std::max(curScissor_.top, own.top);
        curScissor_.right = std::max(curScissor_.left, std::min(curScissor_.right, own.right));
        curScissor_.bottom = std::max(curScissor_.top, std::min(curScissor_.bottom, own.bottom));
    } else {
        // M111q: 回転 / スケールのある欄は、変換後の画面で軸に沿わないのでシザーでは切れない。
        // 変換前の座標 (rectPx はその座標) で四角形ごと切る
        localClipOn_ = true;
        localClip_[0] = rectPx.x;
        localClip_[1] = rectPx.y;
        localClip_[2] = rectPx.w;
        localClip_[3] = rectPx.h;
    }
    const float originX = rectPx.x - view.scrollX * canvasScale;
    const float originY = rectPx.y - view.scrollY * canvasScale;
    const auto faded = [&](XMFLOAT4 c) {
        c.w *= color.w; // 要素のフェードで一緒に消える
        return c;
    };
    for (const uiinput::ViewRect& r : view.selection) {
        if (r.w > 0.0f) {
            PushQuad(whiteSrv_, false, originX + r.x * canvasScale, originY + r.y * canvasScale, r.w * canvasScale,
                     r.h * canvasScale, 0, 0, 1, 1, faded(field->selectionColor));
        }
    }
    PushStyledText(device, shownDisplay.c_str(), style, rectW, rectH, originX, originY, fontScale, canvasScale, color,
                   view.align, field->lineType != kInputLineSingle);
    // 未確定の下線 (行の下端、行高の 7% で最低 1 px)
    const float underlineH = std::max(1.0f, std::round(view.lineH * canvasScale * 0.07f));
    for (const uiinput::ViewRect& r : compRects) {
        if (r.w > 0.0f) {
            PushQuad(whiteSrv_, false, originX + r.x * canvasScale,
                     originY + (r.y + view.lineH) * canvasScale - underlineH, r.w * canvasScale, underlineH, 0, 0, 1, 1,
                     color);
        }
    }
    if (uiinput::CaretVisible(*field) && field->caretWidth > 0.0f) {
        PushQuad(whiteSrv_, false, originX + view.caretX * canvasScale, originY + view.caretY * canvasScale,
                 field->caretWidth * canvasScale, view.lineH * canvasScale, 0, 0, 1, 1, faded(field->caretColor));
    }
    // 候補窓の位置 (EngineLoop が次フレーム頭に IME へ渡す)。変換中は未確定の範囲のうちカーソルの行、そうでなければ
    // キャレット。矩形の外へスクロールで出ていても、見えている側へ収める必要はない (OS が画面内へ寄せる)
    if (imeTarget_ && field->editing) {
        float x0 = view.caretX;
        float x1 = view.caretX;
        for (const uiinput::ViewRect& r : compRects) {
            if (r.y == view.caretY) {
                x0 = r.x;
                x1 = r.x + r.w;
                break;
            }
        }
        imeAnchor_.valid = true;
        imeAnchor_.x = originX + x0 * canvasScale;
        imeAnchor_.y = originY + view.caretY * canvasScale;
        imeAnchor_.w = (x1 - x0) * canvasScale;
        imeAnchor_.h = view.lineH * canvasScale;
        if (hasXform_) {
            // M111q: 回転 / スケールのある欄は、描いたキャレットと同じ変換に通した位置へ候補窓を出す
            uirender::XformRectBounds(xf_, imeAnchor_.x, imeAnchor_.y, imeAnchor_.w, imeAnchor_.h);
        }
        imeAnchor_.rtW = renderW_;
        imeAnchor_.rtH = renderH_;
    }
    curScissor_ = savedScissor;
    localClipOn_ = false;
}

void UIRenderer::CollectComposingPlaceholders(World& world, std::vector<EntityID>& out) const
{
    out.clear();
    if (!imeTarget_ || imeText_.empty()) {
        return;
    }
    const ComponentTypeId req[] = { UIInputFieldComponent::sTypeId };
    world.ForEachArchetype(req, [&](Archetype& arch) {
        const int fi = arch.FindTypeIndex(UIInputFieldComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const auto* f = static_cast<const UIInputFieldComponent*>(arch.GetPtr(fi, row));
            uiinput::ComposedField composed;
            if (f->editing && !f->placeholder.IsNull()
                && uiinput::BuildComposedField(*f, imeText_.c_str(), imeCursorCp_, composed)) {
                out.push_back(f->placeholder);
            }
        }
    });
}

void UIRenderer::WarnInputFieldFontOnce(World& world, EntityID owner)
{
    const uint64_t key = (static_cast<uint64_t>(owner.index) << 32) | owner.generation;
    if (warnedInputFonts_.insert(key).second) {
        MYE_LOG_WARN("[ui] InputField '%s' uses the default font without a metrics table - clicks will not line up "
                     "with the glyphs. Assign a font asset to its UITextStyle.",
                     world.GetName(owner));
    }
}

// World が入れ替わった (シーンを読み込んだ) とき、書式付きの文字を上限なしで焼く。
// 読み込みの 1 回だけ時間を使い、以後の描画では 1 フレーム kSdfBakePerFrame 字の上限が効く
void UIRenderer::PrebakeStyledText(World& world, GraphicsDevice& device)
{
    const auto t0 = std::chrono::steady_clock::now();
    uint32_t baked = 0;
    const ComponentTypeId req[] = { UIElementComponent::sTypeId, UITextStyleComponent::sTypeId };
    uitext::RichText rich;
    world.ForEachArchetype(req, [&](Archetype& arch) {
        const int ei = arch.FindTypeIndex(UIElementComponent::sTypeId);
        const int si = arch.FindTypeIndex(UITextStyleComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const auto* el = static_cast<const UIElementComponent*>(arch.GetPtr(ei, row));
            const auto* style = static_cast<const UITextStyleComponent*>(arch.GetPtr(si, row));
            if (el->kind != 1 && el->kind != 2) {
                continue;
            }
            if (SdfFontAtlas* sdf = SdfFor(device, style->font)) {
                int unlimited = std::numeric_limits<int>::max();
                const uint32_t before = sdf->BakedCount();
                sdf->EnsureText(BakeSource(el->text, *style, rich), unlimited);
                if (style->overflow == 2) {
                    sdf->EnsureText(kEllipsisBakeText, unlimited);
                }
                baked += sdf->BakedCount() - before;
            } else {
                font_.EnsureText(BakeSource(el->text, *style, rich));
            }
        }
    });
    if (baked > 0) {
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        MYE_LOG_INFO("[sdf] scene text prebaked: %u glyphs in %.1f ms", baked, ms);
    }
}

void UIRenderer::Render(World& world, GraphicsDevice& device, ShaderManager& shaders,
                        RenderResources& resources, ID3D11RenderTargetView* rtv, int width,
                        int height, const UIInteractionState* ui,
                        const uilayout::UIWorldContext* worldCtx, bool imeTarget)
{
    if (!ready_ || width <= 0 || height <= 0) {
        return;
    }
    imeTarget_ = imeTarget;
    renderW_ = width;
    renderH_ = height;
    if (imeTarget) {
        imeAnchor_ = ImeAnchor{}; // 編集中の InputField を描いたときだけ PushInputFieldText が書く
    }
    ShaderProgram* prog = shaders.Get(shader_);
    if (!prog || !prog->valid) {
        return;
    }

    // ---- 収集 (canvas.sortOrder → order → entity.index の明示キーで安定ソート) ----
    // M75c: キーの先頭は属する Canvas の sortOrder (既定キャンバスは 0)。
    // HitTest の「最前面」と同じキーなので、手前に見えている要素が押せる
    struct Item {
        int32_t sortOrder;
        int32_t order;
        EntityID e;
        EntityID canvas; // 属する Canvas (kNullEntity = 既定キャンバス)
        const UIElementComponent* el;
        const UITextStyleComponent* style; // M111g: 文字の書式。null = 旧経路 (kind 1/2 だけ引く)
    };
    std::vector<Item> items;
    const ComponentTypeId req[] = { UIElementComponent::sTypeId };
    world.ForEachArchetype(req, [&](Archetype& arch) {
        const int ci = arch.FindTypeIndex(UIElementComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const EntityID e = arch.EntityAt(row);
            if (!IsEntityActive(world, e)) {
                continue;
            }
            // M75g: 閉じた Dropdown の一覧と使われていない項目は描かない。開いた一覧は order を底上げして
            // 手前に描く (HitTest と同じ規則 = 見えている一覧が押せる)
            const uiwidgets::UiScope scope = uiwidgets::ScopeOf(world, e);
            if (scope.hidden) {
                continue;
            }
            const auto* el = static_cast<const UIElementComponent*>(arch.GetPtr(ci, row));
            const EntityID canvasE = uilayout::FindCanvas(world, e);
            const UITextStyleComponent* style =
                (el->kind == 1 || el->kind == 2) ? world.GetComponent<UITextStyleComponent>(e) : nullptr;
            items.push_back({ uilayout::CanvasSortOrder(world, canvasE), el->order + scope.orderBump, e,
                              canvasE, el, style });
        }
    });
    if (items.empty()) {
        return;
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        if (a.sortOrder != b.sortOrder) {
            return a.sortOrder < b.sortOrder;
        }
        if (a.order != b.order) {
            return a.order < b.order;
        }
        return a.e.index < b.e.index;
    });

    // M75f: Selectable の遷移 (色 / 画像) と off の Toggle のチェックマーク。M75g: Dropdown の表題と項目の文字。
    // ウィジェットの無いシーンでは空で、下の color は el.color の複写のまま
    std::vector<uiwidgets::VisualOverride> overrides;
    uiwidgets::CollectVisualOverrides(world, ui, overrides);

    // ---- フェーズ 1: 全テキストのグリフを焼成 (アトラス成長はここだけで起きる) ----
    // シーンの読み込み (World::Clear) の後の最初の Render は、書式付きの文字を上限なしで先に焼く
    if (prebakedWorld_ != &world || prebakedClearCount_ != world.ClearCount()) {
        prebakedWorld_ = &world;
        prebakedClearCount_ = world.ClearCount();
        PrebakeStyledText(world, device);
    }
    bakeBudget_ = kSdfBakePerFrame;
    uitext::RichText bakeRich;
    for (const Item& it : items) {
        if (it.el->kind != 1 && it.el->kind != 2) {
            continue;
        }
        uiwidgets::VisualOverride visText;
        if (!overrides.empty()) {
            visText = uiwidgets::MergedOverrideFor(overrides, it.e);
        }
        // M111k: InputField の文字は書式の有無に依らず新しい経路 (キャレット位置が組版と 1 対 1 になる) で描く
        const bool inputText = it.el->kind == 1 && (visText.flags & uiwidgets::kVisInputText) != 0;
        if (it.style == nullptr && !inputText) {
            font_.EnsureText(it.el->text);
            continue;
        }
        // M111g: 書式付きは SDF (内蔵 8x8 のときは従来のアトラス)。Dropdown の差し替え文字も同じ文字列を使う
        const UITextStyleComponent bakeStyle = inputText ? uiinput::DisplayStyle(it.style) : *it.style;
        const char* text = it.el->text;
        if ((visText.flags & uiwidgets::kVisText) != 0) {
            text = visText.text.c_str();
        }
        text = BakeSource(text, bakeStyle, bakeRich);
        // M111m: 変換中の文字もこの欄の書体で焼く (編集中の欄に差し込んで描くので、全部の入力欄に対して焼いて構わない)
        const char* imeBake = (inputText && imeTarget && !imeText_.empty()) ? imeText_.c_str() : nullptr;
        if (SdfFontAtlas* sdf = SdfFor(device, bakeStyle.font)) {
            sdf->EnsureText(text, bakeBudget_);
            if (imeBake != nullptr) {
                sdf->EnsureText(imeBake, bakeBudget_);
            }
            if (bakeStyle.overflow == 2) {
                sdf->EnsureText(kEllipsisBakeText, bakeBudget_);
            }
        } else {
            font_.EnsureText(text);
            if (imeBake != nullptr) {
                font_.EnsureText(imeBake);
            }
            if (bakeStyle.overflow == 2) {
                font_.EnsureText(kEllipsisBakeText);
            }
        }
    }
    for (const uiwidgets::VisualOverride& v : overrides) {
        if ((v.flags & uiwidgets::kVisText) != 0) {
            font_.EnsureText(v.text.c_str()); // M75g: 差し替える文字もここで焼く
        }
    }

    // ---- フェーズ 2: クアッド構築 (SRV はもう安定) ----
    verts_.clear();
    sdfVerts_.clear();
    batches_.clear();
    Texture* whiteTex = resources.textures.Get(resources.textures.White());
    whiteSrv_ = whiteTex ? whiteTex->srv.Get() : nullptr;
    if (!whiteSrv_) {
        return;
    }

    // ---- キャンバス (M70b) ----
    // 矩形解決はキャンバス単位で行い、実 px へは最後に一様スケールを掛けるだけ
    // (ヒットテスト / フォーカスナビと同じ数値の上で解く)
    const uilayout::CanvasInfo canvas = uilayout::CanvasSize(width, height);
    const int canvasW = canvas.w;
    const int canvasH = canvas.h;
    const float defaultScale = canvas.scale;

    const D3D11_RECT fullScissor = { 0, 0, width, height };
    // M75e: 自動レイアウトのメモはこのフレームの描画 1 回ぶん (結果は変えない。描画中に World は動かない)
    uilayout::LayoutScratch layoutScratch;
    std::vector<EntityID> composingPlaceholders; // 変換中の欄のプレースホルダ (描かない)
    CollectComposingPlaceholders(world, composingPlaceholders);
    for (const Item& it : items) {
        const UIElementComponent& el = *it.el;
        if (!composingPlaceholders.empty()
            && std::find(composingPlaceholders.begin(), composingPlaceholders.end(), it.e) != composingPlaceholders.end()) {
            continue;
        }
        uiwidgets::VisualOverride vis;
        if (!overrides.empty()) {
            vis = uiwidgets::MergedOverrideFor(overrides, it.e);
            if ((vis.flags & uiwidgets::kVisHidden) != 0) {
                continue;
            }
        }
        XMFLOAT4 color = el.color;
        if ((vis.flags & uiwidgets::kVisTint) != 0) {
            // Unity の ColorBlock と同じく targetGraphic の色に掛ける (倍率で 1 を超えた分は切る)
            color.x = std::clamp(el.color.x * vis.tint.x, 0.0f, 1.0f);
            color.y = std::clamp(el.color.y * vis.tint.y, 0.0f, 1.0f);
            color.z = std::clamp(el.color.z * vis.tint.z, 0.0f, 1.0f);
            color.w = std::clamp(el.color.w * vis.tint.w, 0.0f, 1.0f);
        }
        // M75c: この要素のキャンバス単位 → 実 px。明示 Canvas は既定キャンバス単位への倍率を先に掛ける
        // (UILayout.h の CanvasOfEntity)。Canvas の無い要素は 1.0f * defaultScale = ビット恒等
        const float canvasScale =
            uilayout::CanvasOfEntity(world, it.canvas, canvasW, canvasH).scale * defaultScale;
        // 矩形解決 (親子/クリップは UILayout)。クリップ祖先が無い要素は RT 全域シザー = 同じバッチにまとまる。
        // ワールド追従要素はここで射影され、背面 (クランプ OFF) は visible=false で消える。
        // res.scale (距離スケール) は矩形に折り込み済み — テキストのグリフ倍率にだけ手で掛ける
        const uilayout::UIResolved res =
            uilayout::Resolve(world, it.e, canvasW, canvasH, worldCtx, &layoutScratch);
        if (!res.visible) {
            continue;
        }
        // キャンバス単位 → 実 px。★ここが唯一の変換点 (以降の PushQuad / PushText / シザーは実 px)
        const uilayout::UIRect rect = { res.rect.x * canvasScale, res.rect.y * canvasScale,
                                        res.rect.w * canvasScale, res.rect.h * canvasScale };
        const float rx = rect.x;
        const float ry = rect.y;
        // M75a: 回転/スケールはキャンバス単位の xform を px 系へ (線形部はそのまま、
        // 平行移動だけ canvasScale を掛ける: s*(A q + t) = A (s q) + s t)
        hasXform_ = res.hasXform;
        if (res.hasXform) {
            xf_[0] = res.xform.a;
            xf_[1] = res.xform.b;
            xf_[2] = res.xform.c;
            xf_[3] = res.xform.d;
            xf_[4] = res.xform.tx * canvasScale;
            xf_[5] = res.xform.ty * canvasScale;
        }
        const float textScale = el.fontScale * res.scale * canvasScale;
        curScissor_ = fullScissor;
        {
            const uilayout::UIRect c = uilayout::ResolveClipRect(world, it.e, canvasW, canvasH,
                                                                 worldCtx, &layoutScratch);
            if (c.w <= 0.0f || c.h <= 0.0f) {
                continue; // 祖先クリップで完全に隠れている
            }
            const uilayout::UIRect clip = { c.x * canvasScale, c.y * canvasScale,
                                            c.w * canvasScale, c.h * canvasScale };
            if (clip.x > 0.0f || clip.y > 0.0f || clip.x + clip.w < static_cast<float>(width)
                || clip.y + clip.h < static_cast<float>(height)) {
                curScissor_ = ToScissor(clip);
            }
        }

        // M75g: Dropdown の表題 / 項目は選択肢の文字に差し替える (UIElement.text には書かない)
        const char* text = ((vis.flags & uiwidgets::kVisText) != 0) ? vis.text.c_str() : el.text;
        // Auto Size の範囲は el.fontScale と同じ単位。距離スケール (ワールド UI) が掛かる要素は範囲にも掛ける
        UITextStyleComponent scaledStyle;
        const UITextStyleComponent* styleToDraw = it.style;
        if (it.style != nullptr && it.style->autoSize && res.scale != 1.0f) {
            scaledStyle = *it.style;
            scaledStyle.fontScaleMin *= res.scale;
            scaledStyle.fontScaleMax *= res.scale;
            styleToDraw = &scaledStyle;
        }
        if (el.kind == 1) {
            // テキスト (背景無し)。M51e: 矩形 (w,h) 内で整列 + 折返し (既定 0/0 = 左上)
            if ((vis.flags & uiwidgets::kVisInputText) != 0) {
                // M111k: InputField の文字。キャレット・選択・横 / 縦のスクロール・矩形でのクリップを足して描く
                PushInputFieldText(world, device, vis.inputOwner, it.style, vis.text, res.rect.w, res.rect.h, rect,
                                   el.fontScale * res.scale, el.align, canvasScale, color);
            } else if (it.style != nullptr) {
                PushStyledText(device, text, *styleToDraw, res.rect.w, res.rect.h, rx, ry,
                               el.fontScale * res.scale, canvasScale, color, el.align, el.wrap != 0);
            } else {
                PushTextInRect(text, rx, ry, rect.w, rect.h, textScale, color, el.align,
                               el.wrap != 0);
            }
        } else if (el.kind == 2) {
            // ボタン: 背景 + hover/press ハイライト + 中央ラベル。
            // ★判定は tick 中に確定した状態を読むだけ (自前で矩形とマウスを比べない)
            XMFLOAT4 bg = color;
            const uint32_t bits = ui ? uiinteract::BitsFor(*ui, it.e) : 0u;
            // M75f: Selectable を持つボタン / 遷移の対象になったボタンはハードコードのハイライトを当てない
            const bool legacyHighlight =
                (vis.flags & (uiwidgets::kVisTint | uiwidgets::kVisNoLegacyHighlight)) == 0;
            if (legacyHighlight && (bits & uiinteract::kHovered)) {
                // press で暗く、hover で明るく。pressed は「掴んだ要素」なので、
                // 押したまま外へ出ているあいだは hovered が落ちて暗くならない
                const float k = (bits & uiinteract::kPressed) ? 0.8f : 1.25f;
                bg.x = std::min(1.0f, bg.x * k);
                bg.y = std::min(1.0f, bg.y * k);
                bg.z = std::min(1.0f, bg.z * k);
            }
            PushQuad(whiteSrv_, false, rx, ry, rect.w, rect.h, 0, 0, 1, 1, bg);
            const XMFLOAT4 label = { 1, 1, 1, 1 };
            if (it.style != nullptr) {
                PushStyledText(device, text, *styleToDraw, res.rect.w, res.rect.h, rx, ry,
                               el.fontScale * res.scale, canvasScale, label, 4, false);
            } else {
                PushTextInRect(text, rx, ry, rect.w, rect.h, textScale, label, 4, false);
            }
        } else {
            // パネル / 画像 (M35: 9-slice / fillAmount 対応)
            ID3D11ShaderResourceView* srv = whiteSrv_;
            float texW = 0.0f, texH = 0.0f;
            bool linear = false; // .meta で linear を選んだ画像だけ補間する (ImageUsesLinear)
            // M75f: Sprite Swap はその状態の画像へ差し替える (無ければ元のテクスチャ)
            const AssetID texture =
                ((vis.flags & uiwidgets::kVisSprite) != 0) ? vis.sprite : el.texture;
            if (texture.value != 0) {
                Texture* t = resources.textures.Get(texture);
                if (t && t->srv) {
                    srv = t->srv.Get();
                    texW = static_cast<float>(t->width);
                    texH = static_cast<float>(t->height);
                    linear = ImageUsesLinear(texture);
                }
            }
            if (el.sliced != 0 && texW > 0.0f) {
                // 9-slice の境界は距離スケール対象外だが、キャンバススケールは掛ける
                // (sliceBorder もキャンバス単位のオーサリング値)
                uigeom::UIQuad quads[9];
                const int n = uigeom::Build9Slice(
                    rx, ry, rect.w, rect.h, el.sliceBorder.x * canvasScale,
                    el.sliceBorder.y * canvasScale, el.sliceBorder.z * canvasScale,
                    el.sliceBorder.w * canvasScale, texW, texH, quads, canvasScale);
                for (int i = 0; i < n; ++i) {
                    const uigeom::UIQuad& q = quads[i];
                    PushQuad(srv, linear, q.x, q.y, q.w, q.h, q.u0, q.v0, q.u1, q.v1, color);
                }
            } else if (el.fillMode != 0) {
                const uigeom::UIQuad q =
                    uigeom::BuildFillQuad(rx, ry, rect.w, rect.h, el.fillMode, el.fillAmount);
                if (q.w > 0.0f && q.h > 0.0f) {
                    PushQuad(srv, linear, q.x, q.y, q.w, q.h, q.u0, q.v0, q.u1, q.v1, color);
                }
            } else {
                PushQuad(srv, linear, rx, ry, rect.w, rect.h, 0, 0, 1, 1, color);
            }
        }

        // フォーカス枠 (M35): focusable かつ focused (スクリプトが書く表示専用状態) の要素に
        // 白枠を重ねる。kind 問わず矩形 (x,y,w,h) 基準
        if (el.focusable != 0 && el.focused != 0) {
            // M70b: リング幅もキャンバス単位 (基準解像度で 2 px)
            const float kRing = 2.0f * canvasScale;
            const XMFLOAT4 ring = { 1.0f, 1.0f, 1.0f, 0.9f };
            PushQuad(whiteSrv_, false, rx - kRing, ry - kRing, rect.w + kRing * 2, kRing, 0, 0, 1,
                     1, ring); // 上
            PushQuad(whiteSrv_, false, rx - kRing, ry + rect.h, rect.w + kRing * 2, kRing, 0, 0, 1,
                     1, ring); // 下
            PushQuad(whiteSrv_, false, rx - kRing, ry, kRing, rect.h, 0, 0, 1, 1, ring); // 左
            PushQuad(whiteSrv_, false, rx + rect.w, ry, kRing, rect.h, 0, 0, 1, 1, ring); // 右
        }
    }

    if (verts_.empty() && sdfVerts_.empty()) {
        return;
    }

    // ---- VB 確保 + アップロード (旧経路の UIVertex と SDF 文字の SdfVertex は別の VB) ----
    ID3D11Device* dev = device.Device();
    ID3D11DeviceContext* dc = device.Context();
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    const auto upload = [&](ComPtr<ID3D11Buffer>& buffer, uint32_t& capacity, const void* data, uint32_t count,
                            uint32_t stride) {
        if (count == 0) {
            return true;
        }
        if (count > capacity) {
            capacity = count + count / 2 + 512;
            D3D11_BUFFER_DESC vbd = {};
            vbd.ByteWidth = capacity * stride;
            vbd.Usage = D3D11_USAGE_DYNAMIC;
            vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            buffer.Reset();
            if (FAILED(dev->CreateBuffer(&vbd, nullptr, buffer.GetAddressOf()))) {
                capacity = 0;
                return false;
            }
        }
        if (SUCCEEDED(dc->Map(buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            memcpy(mapped.pData, data, static_cast<size_t>(count) * stride);
            dc->Unmap(buffer.Get(), 0);
        }
        return true;
    };
    if (!upload(vb_, vbCapacity_, verts_.data(), static_cast<uint32_t>(verts_.size()), sizeof(UIVertex))
        || !upload(sdfVb_, sdfVbCapacity_, sdfVerts_.data(), static_cast<uint32_t>(sdfVerts_.size()),
                   sizeof(SdfVertex))) {
        return;
    }

    // 定数バッファ (1/screen)
    const XMFLOAT4 inv(1.0f / width, 1.0f / height, 0.0f, 0.0f);
    if (SUCCEEDED(dc->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        memcpy(mapped.pData, &inv, sizeof(inv));
        dc->Unmap(cb_.Get(), 0);
    }

    // ---- 描画 ----
    dc->OMSetRenderTargets(1, &rtv, nullptr); // 深度なし
    D3D11_VIEWPORT vp = {};
    vp.Width = static_cast<float>(width);
    vp.Height = static_cast<float>(height);
    vp.MaxDepth = 1.0f;
    dc->RSSetViewports(1, &vp);

    dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ShaderProgram* progSdf = shaders.Get(shaderSdf_);
    if (progSdf && !progSdf->valid) {
        progSdf = nullptr; // ui_sdf が使えないときは SDF 文字を描かない (パネルと従来の文字は出る)
    }
    const ShaderProgram* bound = nullptr;
    ID3D11Buffer* cbs[1] = { cb_.Get() };
    dc->VSSetConstantBuffers(0, 1, cbs);
    dc->OMSetBlendState(blend_.Get(), nullptr, 0xFFFFFFFFu);
    dc->OMSetDepthStencilState(depthOff_.Get(), 0);
    dc->RSSetState(raster_.Get());

    for (const Batch& b : batches_) {
        const ShaderProgram* want = b.sdf ? progSdf : prog;
        if (want == nullptr) {
            continue;
        }
        if (want != bound) {
            // プログラムが変わるのは旧経路 <-> SDF 文字のときだけ。頂点バッファも切り替える
            const UINT stride = b.sdf ? sizeof(SdfVertex) : sizeof(UIVertex);
            const UINT offset = 0;
            ID3D11Buffer* vb = b.sdf ? sdfVb_.Get() : vb_.Get();
            dc->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
            dc->IASetInputLayout(want->inputLayout.Get());
            dc->VSSetShader(want->vs.Get(), nullptr, 0);
            dc->PSSetShader(want->ps.Get(), nullptr, 0);
            bound = want;
        }
        ID3D11SamplerState* samps[1] = { b.linear ? samplerLinear_.Get() : sampler_.Get() };
        dc->PSSetSamplers(0, 1, samps);
        ID3D11ShaderResourceView* srvs[1] = { b.srv };
        dc->PSSetShaderResources(0, 1, srvs);
        dc->RSSetScissorRects(1, &b.scissor); // ラスタライザは常時 ScissorEnable (M51e)
        dc->Draw(b.count, b.start);
    }
}

} // namespace mye
