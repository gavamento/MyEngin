//====================================================================================
//                          UITextShape.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          sim の計測と描画が共有する 1 本の組版関数の実装
//====================================================================================
#include "Engine/Engine/UI/UITextShape.h"

#include <algorithm>
#include <cmath>

#include "Engine/Engine/UI/UITextLayout.h"
#include "Engine/Renderer/Text/FontGeometry.h"

namespace mye {
namespace uitext {

namespace {

// 字間・行間 (行高の 1/100 単位の float) → 行高の 1000 分率の整数。
// float → 整数はここの 1 回だけで、以後の累積は整数。非有限は 0、±100 行ぶんで頭打ち
int32_t SpacingToMilli(float hundredths)
{
    if (!std::isfinite(hundredths)) {
        return 0;
    }
    const float milli = std::floor(std::clamp(hundredths, -10000.0f, 10000.0f) * 10.0f + 0.5f);
    return static_cast<int32_t>(milli);
}

// Auto Size の倍率は 0.01 刻みの整数 (100 = 1.0)。探索範囲の上限 (= 1000 倍) と、二分探索の反復の上限
constexpr int32_t kAutoSizeMaxMilli = 100000;
constexpr int32_t kAutoSizeIterations = 17; // 2^17 > kAutoSizeMaxMilli

// fontScaleMin / Max → 0.01 刻みの整数の範囲 [lo, hi] (1 <= lo <= hi <= kAutoSizeMaxMilli)。
// 非有限は 1.0 扱い、max < min なら min に揃える
void AutoSizeRange(const UITextStyleComponent& style, int32_t& lo, int32_t& hi)
{
    const auto toCenti = [](float v) {
        if (!std::isfinite(v)) {
            return 100;
        }
        const float c = std::floor(std::clamp(v, 0.0f, static_cast<float>(kAutoSizeMaxMilli) / 100.0f) * 100.0f + 0.5f);
        return std::clamp(static_cast<int32_t>(c), 1, kAutoSizeMaxMilli);
    };
    lo = toCenti(style.fontScaleMin);
    hi = std::max(lo, toCenti(style.fontScaleMax));
}

// 組版の大きさが矩形に収まるか。折り返さないときだけ幅も見る (折り返すなら幅は箱で決まる)
bool AutoSizeFits(const TextSize& size, bool wrap, float rectW, float rectH)
{
    if (size.h > rectH) {
        return false;
    }
    return wrap || size.w <= rectW;
}

ShapeInput MakeInput(const char* utf8, float fontScale, const UITextStyleComponent& style, bool wrap,
                     float rectW, float rectH, int32_t align)
{
    ShapeInput in;
    in.spacingMilli = SpacingToMilli(style.characterSpacing);
    in.lineSpacingMilli = SpacingToMilli(style.lineSpacing);
    in.utf8 = utf8;
    in.fontScale = fontScale;
    in.wrap = wrap;
    in.rectW = rectW;
    in.rectH = rectH;
    in.align = align;
    in.overflow = std::clamp(style.overflow, 0, 2);
    return in;
}

} // namespace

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
    // 累積は (送り幅 × 倍率) の整数。float へ落とすのは位置・幅を使う 1 回だけ (1000 × 1000 の分母)。
    // 字間が負でも累積できるよう符号付き
    const auto toPos = [&](int64_t acc) {
        return static_cast<float>(acc) * lineScale / 1000000.0f;
    };
    const auto toWidth = [&](int64_t acc) {
        return toPos(std::max<int64_t>(acc, 0));
    };
    const bool doWrap = in.wrap && in.rectW > 0.0f;

    // 切り詰めが使う、文字ごとの行内位置 (整数)。overflow が無いときは記録しない
    struct GlyphPen {
        int64_t end;      // この文字を置いた後のペン位置 (字間を含む)
        int64_t widthEnd; // この文字までの行幅 (最後の字間を引く)
    };
    thread_local std::vector<GlyphPen> pens;
    pens.clear();
    const bool wantPens = in.overflow != 0;

    int64_t cur = 0;     // 次の文字のペン位置 (最後の文字の字間を含む)
    int64_t trail = 0;   // 最後に置いた文字が足した字間 (行幅からは引く)
    int64_t widest = 0;
    bool lineHasGlyph = false;
    int32_t runIdx = 0;
    int32_t lineFirstGlyph = 0;
    const char* lineBegin = in.utf8;
    const char* p = in.utf8;

    const auto closeLine = [&]() {
        ShapedLine ln;
        ln.firstGlyph = lineFirstGlyph;
        ln.glyphCount = static_cast<int32_t>(out.glyphs.size()) - lineFirstGlyph;
        const int64_t w = std::max<int64_t>(cur - trail, 0);
        ln.width = toWidth(w);
        out.lines.push_back(ln);
        widest = std::max(widest, w);
        cur = 0;
        trail = 0;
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
        const TextRun& run = runs[runIdx];
        const int64_t scale = run.scaleMilli;
        const int64_t gap = static_cast<int64_t>(in.spacingMilli) * scale;
        const int64_t adv = (static_cast<int64_t>(advance.Advance(cp)) + (run.bold ? kBoldAdvanceMilli : 0)) * scale
            + gap;
        // この文字を置いたときの行幅 (行末の字間は引く) が箱を超えるなら、直前で折る
        if (doWrap && lineHasGlyph && toWidth(cur + adv - gap) > in.rectW) {
            closeLine();
            lineBegin = cpStart;
        }
        ShapedGlyph g;
        g.cp = cp;
        g.x = toPos(cur); // 行内の位置。整列オフセットは下で足す
        g.line = static_cast<int32_t>(out.lines.size());
        g.run = runIdx;
        out.glyphs.push_back(g);
        cur += adv;
        trail = gap;
        lineHasGlyph = true;
        if (wantPens) {
            pens.push_back({ cur, cur - gap });
        }
    }

    int32_t lineCount = static_cast<int32_t>(out.lines.size());
    // 行送りは行高 + 行間。0 未満にはしない (行が逆順に重ならない)。行間 0 のときは追加分が厳密に 0 で、
    // 高さ・位置は従来の「行数 × 行高」と同じビットになる
    const float lineExtra = std::max(-lineScale, static_cast<float>(in.lineSpacingMilli) * lineScale / 1000.0f);
    const auto heightOf = [&](int32_t n) {
        return n > 0 ? static_cast<float>(n) * lineScale + static_cast<float>(n - 1) * lineExtra : 0.0f;
    };
    out.fontScale = in.fontScale;
    out.size.lines = lineCount;
    out.size.w = toWidth(widest);
    out.size.h = heightOf(lineCount);
    out.visible = out.size;

    if (in.overflow != 0 && lineCount > 0) {
        // ---- はみ出し: 矩形の高さに入る行まで / 折り返さないときは幅を超える文字から描かない ----
        // 高さが 1 行にも満たない箱でも先頭行は残す (文字が丸ごと消えると、描き始めの小さな箱で何も見えない)
        const float stride = lineScale + lineExtra; // >= 0 (lineExtra は -lineScale で頭打ち)
        int32_t visLines = lineCount;
        if (in.rectH > 0.0f) {
            int32_t fit = 0;
            while (fit < lineCount && static_cast<float>(fit) * stride + lineScale <= in.rectH) {
                ++fit;
            }
            visLines = std::max(fit, 1);
        }
        const bool limitW = in.rectW > 0.0f;
        const bool cutWidth = limitW && !doWrap;

        // 各行の残す文字数
        std::vector<int32_t> keep(static_cast<size_t>(visLines));
        bool lastCutByWidth = false;
        bool anyCutByWidth = false;
        for (int32_t i = 0; i < visLines; ++i) {
            const ShapedLine& ln = out.lines[static_cast<size_t>(i)];
            int32_t k = ln.glyphCount;
            if (cutWidth) {
                k = 0;
                while (k < ln.glyphCount
                       && toWidth(pens[static_cast<size_t>(ln.firstGlyph + k)].widthEnd) <= in.rectW) {
                    ++k;
                }
            }
            keep[static_cast<size_t>(i)] = k;
            anyCutByWidth = anyCutByWidth || k < ln.glyphCount;
            if (i == visLines - 1) {
                lastCutByWidth = k < ln.glyphCount;
            }
        }

        // 末尾「…」: 最後に見える行が切られた / 下の行を描かないとき、「…」が入るまで文字を削って付ける
        const bool hiddenLines = visLines < lineCount;
        bool addEllipsis = false;
        int64_t ellipsisStart = 0;
        int32_t ellipsisRun = 0;
        uint32_t ellipsisCp[3] = {};
        int32_t ellipsisCount = 0;
        if (in.overflow == 2 && (hiddenLines || lastCutByWidth)) {
            const ShapedLine& last = out.lines[static_cast<size_t>(visLines - 1)];
            if (last.glyphCount > 0) {
                ellipsisRun = out.glyphs[static_cast<size_t>(last.firstGlyph + last.glyphCount - 1)].run;
            }
            if (advance.Has(0x2026)) {
                ellipsisCp[0] = 0x2026;
                ellipsisCount = 1;
            } else {
                ellipsisCp[0] = ellipsisCp[1] = ellipsisCp[2] = '.';
                ellipsisCount = 3;
            }
            const TextRun& er = runs[ellipsisRun];
            const int64_t eScale = er.scaleMilli;
            const int64_t eGap = static_cast<int64_t>(in.spacingMilli) * eScale;
            int64_t eWidth = 0; // 「…」の幅 (最後の字間を引く)
            for (int32_t c = 0; c < ellipsisCount; ++c) {
                eWidth += (static_cast<int64_t>(advance.Advance(ellipsisCp[c])) + (er.bold ? kBoldAdvanceMilli : 0)) * eScale
                    + eGap;
            }
            eWidth -= eGap;
            int32_t& k = keep[static_cast<size_t>(visLines - 1)];
            for (;;) {
                const int64_t start = k > 0 ? pens[static_cast<size_t>(last.firstGlyph + k - 1)].end : 0;
                if (!limitW || toWidth(start + eWidth) <= in.rectW) {
                    addEllipsis = true;
                    ellipsisStart = start;
                    break;
                }
                if (k == 0) {
                    break; // 「…」だけでも入らない箱は何も付けない
                }
                --k;
            }
        }

        // 詰め直す (書き込み位置は常に読み位置以下なので、その場で動かせる)
        int32_t w = 0;
        int64_t widestKept = 0;
        for (int32_t i = 0; i < visLines; ++i) {
            ShapedLine& ln = out.lines[static_cast<size_t>(i)];
            const int32_t k = keep[static_cast<size_t>(i)];
            const int32_t first = ln.firstGlyph;
            ln.firstGlyph = w;
            for (int32_t j = 0; j < k; ++j) {
                out.glyphs[static_cast<size_t>(w++)] = out.glyphs[static_cast<size_t>(first + j)];
            }
            int64_t lineW = k > 0 ? pens[static_cast<size_t>(first + k - 1)].widthEnd : 0;
            if (i == visLines - 1 && addEllipsis) {
                const TextRun& er = runs[ellipsisRun];
                const int64_t eScale = er.scaleMilli;
                const int64_t eGap = static_cast<int64_t>(in.spacingMilli) * eScale;
                int64_t pen = ellipsisStart;
                for (int32_t c = 0; c < ellipsisCount; ++c) {
                    ShapedGlyph g;
                    g.cp = ellipsisCp[c];
                    g.x = toPos(pen);
                    g.line = i;
                    g.run = ellipsisRun;
                    out.glyphs.resize(static_cast<size_t>(w));
                    out.glyphs.push_back(g);
                    ++w;
                    pen += (static_cast<int64_t>(advance.Advance(ellipsisCp[c])) + (er.bold ? kBoldAdvanceMilli : 0)) * eScale
                        + eGap;
                }
                lineW = pen - eGap;
            }
            ln.glyphCount = w - ln.firstGlyph;
            ln.width = toWidth(lineW);
            widestKept = std::max(widestKept, lineW);
        }
        out.glyphs.resize(static_cast<size_t>(w));
        out.lines.resize(static_cast<size_t>(visLines));
        out.visible.lines = visLines;
        out.visible.w = toWidth(widestKept);
        out.visible.h = heightOf(visLines);
        out.truncated = hiddenLines || anyCutByWidth || addEllipsis;
        lineCount = visLines;
    }

    // 整列 (9-grid)。行の上端は先頭行から 行高 + 行間 ずつ (切り詰め後は描く範囲に対して整列する)
    const float top = textlayout::AlignY(in.align, out.visible.h, in.rectH);
    for (int32_t i = 0; i < lineCount; ++i) {
        ShapedLine& ln = out.lines[static_cast<size_t>(i)];
        ln.x = textlayout::AlignX(in.align, ln.width, in.rectW);
        ln.y = top + static_cast<float>(i) * lineScale + static_cast<float>(i) * lineExtra;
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
    // preferred は切り詰め前。Auto Size の要素は上限の倍率で測る (箱が決まる前なので最大が望みの大きさ)
    float scale = fontScale;
    if (style.autoSize) {
        int32_t lo = 0;
        int32_t hi = 0;
        AutoSizeRange(style, lo, hi);
        scale = static_cast<float>(hi) / 100.0f;
    }
    ShapeInput in = MakeInput(utf8, scale, style, wrap, maxW, 0.0f, 0);
    TextRun run;
    run.bold = style.bold;
    in.runs = &run;
    in.runCount = 1;
    in.overflow = 0;
    Shape(in, SimAdvanceSource(style.font), scratch);
    return scratch.size;
}

void ShapeStyled(const char* utf8, float fontScale, const UITextStyleComponent& style, bool wrap,
                 float rectW, float rectH, int32_t align, const AdvanceSource& advance, ShapedText& out)
{
    // 太字は区間 (run) へ、字間・行間は整数へ畳む。リッチテキストは後のサブが区間を足す
    TextRun run;
    run.bold = style.bold;
    ShapeInput in = MakeInput(utf8, fontScale, style, wrap, rectW, rectH, align);
    in.runs = &run;
    in.runCount = 1;

    if (style.autoSize) {
        // Auto Size: 0.01 刻みの整数の倍率を二分探索し、矩形に収まる最大を選ぶ。どれも収まらなければ最小。
        // 反復回数は固定の上限 (範囲は <= kAutoSizeMaxMilli) で、探索中は切り詰めず Shape だけを使う
        int32_t lo = 0;
        int32_t hi = 0;
        AutoSizeRange(style, lo, hi);
        if (rectW > 0.0f && rectH > 0.0f) {
            thread_local ShapedText probe;
            ShapeInput probeIn = in;
            probeIn.overflow = 0;
            for (int32_t i = 0; i < kAutoSizeIterations && lo < hi; ++i) {
                const int32_t mid = lo + (hi - lo + 1) / 2;
                probeIn.fontScale = static_cast<float>(mid) / 100.0f;
                Shape(probeIn, advance, probe);
                if (AutoSizeFits(probe.size, wrap, rectW, rectH)) {
                    lo = mid;
                } else {
                    hi = mid - 1;
                }
            }
        }
        in.fontScale = static_cast<float>(lo) / 100.0f;
    }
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
