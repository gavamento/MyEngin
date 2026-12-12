//====================================================================================
//                          UITextShape.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          sim の計測と描画が共有する 1 本の組版関数の実装
//====================================================================================
#include "Engine/Engine/UI/UITextShape.h"

#include <algorithm>

#include "Engine/Engine/UI/UITextLayout.h"
#include "Engine/Renderer/Text/FontGeometry.h"

namespace mye {
namespace uitext {

AdvanceSource SimAdvanceSource(AssetID font)
{
    if (const FontFace* face = Fonts().Get(font)) {
        return { nullptr, face };
    }
    return { &ActiveFontMetrics(), nullptr };
}

AdvanceSource RenderAdvanceSource(AssetID font, const FontFace* defaultFace)
{
    if (const FontFace* face = Fonts().Get(font)) {
        return { nullptr, face };
    }
    const FontMetrics& table = ActiveFontMetrics();
    if (!table.Empty() || defaultFace == nullptr) {
        return { &table, nullptr };
    }
    return { nullptr, defaultFace };
}

void Shape(const ShapeInput& in, const AdvanceSource& advance, ShapedText& out)
{
    out.Clear();
    if (!in.utf8) {
        return;
    }
    const TextRun defaultRun;
    const TextRun* runs = (in.runs != nullptr && in.runCount > 0) ? in.runs : &defaultRun;
    const int32_t runCount = (in.runs != nullptr && in.runCount > 0) ? in.runCount : 1;

    const float lineScale = kLineH * in.fontScale;
    // 累積は (送り幅 × 倍率) の整数。float へ落とすのは幅を使う 1 回だけ (1000 × 1000 の分母)
    const auto toWidth = [&](uint64_t acc) {
        return static_cast<float>(acc) * lineScale / 1000000.0f;
    };
    const bool doWrap = in.wrap && in.rectW > 0.0f;

    uint64_t cur = 0;
    uint64_t widest = 0;
    bool lineHasGlyph = false;
    int32_t runIdx = 0;
    int32_t lineFirstGlyph = 0;
    const char* lineBegin = in.utf8;
    const char* p = in.utf8;

    const auto closeLine = [&]() {
        ShapedLine ln;
        ln.firstGlyph = lineFirstGlyph;
        ln.glyphCount = static_cast<int32_t>(out.glyphs.size()) - lineFirstGlyph;
        ln.width = toWidth(cur);
        out.lines.push_back(ln);
        widest = std::max(widest, cur);
        cur = 0;
        lineHasGlyph = false;
        lineFirstGlyph = static_cast<int32_t>(out.glyphs.size());
    };

    for (;;) {
        const char* cpStart = p;
        const uint32_t cp = fontgeom::Utf8Next(p);
        if (cp == 0) {
            // 末尾の空行は数えない (制御文字だけの行は数える。Measure と同じ)
            if (lineBegin != cpStart) {
                closeLine();
            }
            break;
        }
        if (cp == '\n') {
            closeLine(); // 空行も 1 行
            lineBegin = p;
            continue;
        }
        if (cp < 0x20) {
            continue; // 制御文字は幅 0
        }
        const uint32_t offset = static_cast<uint32_t>(cpStart - in.utf8);
        while (runIdx + 1 < runCount && runs[runIdx + 1].byteBegin <= offset) {
            ++runIdx;
        }
        const uint64_t adv = static_cast<uint64_t>(advance.Advance(cp)) * runs[runIdx].scaleMilli;
        if (doWrap && lineHasGlyph && toWidth(cur + adv) > in.rectW) {
            closeLine(); // この文字の直前で折る
            lineBegin = cpStart;
        }
        ShapedGlyph g;
        g.cp = cp;
        g.x = toWidth(cur); // 行内の位置。整列オフセットは下で足す
        g.line = static_cast<int32_t>(out.lines.size());
        g.run = runIdx;
        out.glyphs.push_back(g);
        cur += adv;
        lineHasGlyph = true;
    }

    const int32_t lineCount = static_cast<int32_t>(out.lines.size());
    out.size.lines = lineCount;
    out.size.w = toWidth(widest);
    out.size.h = static_cast<float>(lineCount) * lineScale;

    // 整列 (9-grid)。行の上端は先頭行から lineScale ずつ
    const float top = textlayout::AlignY(in.align, out.size.h, in.rectH);
    for (int32_t i = 0; i < lineCount; ++i) {
        ShapedLine& ln = out.lines[static_cast<size_t>(i)];
        ln.x = textlayout::AlignX(in.align, ln.width, in.rectW);
        ln.y = top + static_cast<float>(i) * lineScale;
        for (int32_t k = 0; k < ln.glyphCount; ++k) {
            ShapedGlyph& g = out.glyphs[static_cast<size_t>(ln.firstGlyph + k)];
            g.x += ln.x;
            g.y = ln.y;
        }
    }
}

TextSize Measure(const char* utf8, float fontScale, const UITextStyleComponent& style, bool wrap, float maxW)
{
    // 呼ぶたびに確保しない (レイアウトは 1 フレームに何度も測る)。スレッドごとの作業領域
    thread_local ShapedText scratch;
    ShapeStyled(utf8, fontScale, style, wrap, maxW, 0.0f, 0, SimAdvanceSource(style.font), scratch);
    return scratch.size;
}

void ShapeStyled(const char* utf8, float fontScale, const UITextStyleComponent& style, bool wrap,
                 float rectW, float rectH, int32_t align, const AdvanceSource& advance, ShapedText& out)
{
    (void)style; // 太字・字間・行間・Auto Size・Overflow・リッチテキストは後のサブがここで runs / 入力へ畳む
    ShapeInput in;
    in.utf8 = utf8;
    in.fontScale = fontScale;
    in.wrap = wrap;
    in.rectW = rectW;
    in.rectH = rectH;
    in.align = align;
    Shape(in, advance, out);
}

void ShapeForRender(const char* utf8, float fontScale, const UITextStyleComponent& style, bool wrap,
                    float rectW, float rectH, int32_t align, const FontFace* defaultFace, ShapedText& out)
{
    ShapeStyled(utf8, fontScale, style, wrap, rectW, rectH, align,
                RenderAdvanceSource(style.font, defaultFace), out);
}

} // namespace uitext
} // namespace mye
