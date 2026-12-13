//====================================================================================
//                          UITextShape.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          sim の計測と描画が共有する 1 本の組版関数の実装
//====================================================================================
#include "Engine/Engine/UI/UITextShape.h"

#include <algorithm>
#include <cmath>
#include <cstring>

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

// 組版の大きさが矩形に収まるか。折り返すときも幅を見る: Shape は行頭の 1 文字を必ず置くので、1 文字が
// 箱より広いと折り返しても収まらない (それ以外の行は、折る判定と同じ式の行幅なので箱の幅を超えない)
bool AutoSizeFits(const TextSize& size, float rectW, float rectH)
{
    return size.h <= rectH && size.w <= rectW;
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

// 行の寸法の換算。Shape の入口で決まり、組版・切り詰め・整列が共有する
struct ShapeMetrics {
    float lineScale = 0.0f; // 倍率 1.0 の行高 = kLineH × fontScale
    float lineExtra = 0.0f; // 行送りへ足す行間 (下限は Shape が決める)

    // 位置・幅の整数 (送り幅 × 倍率) → float。float へ落とすのはここの 1 回だけ (1000 × 1000 の分母)
    float ToPos(int64_t acc) const
    {
        return static_cast<float>(acc) * lineScale / 1000000.0f;
    }
    float ToWidth(int64_t acc) const
    {
        return ToPos(std::max<int64_t>(acc, 0));
    }
    // 倍率 scaleMilli の文字だけの行の高さ。1000 は lineScale そのもの (リッチテキストが無いときのビットを保つ)
    float LineHeight(int32_t scaleMilli) const
    {
        return scaleMilli == 1000 ? lineScale : lineScale * (static_cast<float>(scaleMilli) / 1000.0f);
    }
    // 先頭の n 行の行高の合計 (行間は含まない)。sumMilli = その n 行の倍率の和。
    // 全部 1000 のときは従来の n × lineScale と同じ式
    float StackHeight(int64_t sumMilli, int32_t n) const
    {
        if (sumMilli == static_cast<int64_t>(n) * 1000) {
            return static_cast<float>(n) * lineScale;
        }
        return static_cast<float>(sumMilli) * lineScale / 1000.0f;
    }
    // 先頭の n 行の高さ (行高の合計 + 行間)
    float HeightOf(const std::vector<ShapedLine>& lines, int32_t n) const
    {
        if (n <= 0) {
            return 0.0f;
        }
        int64_t sum = 0;
        for (int32_t i = 0; i < n; ++i) {
            sum += lines[static_cast<size_t>(i)].scaleMilli;
        }
        return StackHeight(sum, n) + static_cast<float>(n - 1) * lineExtra;
    }
};

// 切り詰めが使う、文字ごとの行内位置 (整数)。glyphs と同じ添字で並ぶ
struct GlyphPen {
    int64_t end;      // この文字を置いた後のペン位置 (字間を含む)
    int64_t widthEnd; // この文字までの行幅 (最後の字間を引く)
};

// 1 文字ぶんの送り (字間を含む)。ペンは (送り幅 × 倍率) の整数
int64_t RunAdvance(const AdvanceSource& advance, const TextRun& run, uint32_t cp, int32_t spacingMilli)
{
    const int64_t scale = run.scaleMilli;
    return (static_cast<int64_t>(advance.Advance(cp)) + (run.bold ? kBoldAdvanceMilli : 0)) * scale
        + static_cast<int64_t>(spacingMilli) * scale;
}

// はみ出し (in.overflow != 0) の処理: 矩形の高さに入る行まで / 折り返さないときは幅を超える文字から描かない。
// 末尾「…」は最後に見える行を削って付ける。out の glyphs / lines / visible / truncated を書き換える。
// 呼ぶ前に out.size・line の scaleMilli・pens が揃っていること
void ApplyOverflow(const ShapeInput& in, const AdvanceSource& advance, const TextRun* runs, const ShapeMetrics& m,
                   bool doWrap, const std::vector<GlyphPen>& pens, ShapedText& out)
{
    const int32_t lineCount = static_cast<int32_t>(out.lines.size());
    // 高さが 1 行にも満たない箱でも先頭行は残す (文字が丸ごと消えると、描き始めの小さな箱で何も見えない)
    int32_t visLines = lineCount;
    if (in.rectH > 0.0f) {
        int32_t fit = 0;
        int64_t sum = 0;
        while (fit < lineCount) {
            const int32_t scale = out.lines[static_cast<size_t>(fit)].scaleMilli;
            const float top = m.StackHeight(sum, fit) + static_cast<float>(fit) * m.lineExtra;
            if (top + m.LineHeight(scale) > in.rectH) {
                break;
            }
            sum += scale;
            ++fit;
        }
        visLines = std::max(fit, 1);
    }
    const bool limitW = in.rectW > 0.0f;
    const bool cutWidth = limitW && !doWrap;

    // 各行の残す文字数。毎フレーム確保しないようスレッドごとの作業領域 (pens と同じ扱い)
    thread_local std::vector<int32_t> keep;
    keep.assign(static_cast<size_t>(visLines), 0);
    bool lastCutByWidth = false;
    bool anyCutByWidth = false;
    for (int32_t i = 0; i < visLines; ++i) {
        const ShapedLine& ln = out.lines[static_cast<size_t>(i)];
        int32_t k = ln.glyphCount;
        if (cutWidth) {
            k = 0;
            while (k < ln.glyphCount
                   && m.ToWidth(pens[static_cast<size_t>(ln.firstGlyph + k)].widthEnd) <= in.rectW) {
                ++k;
            }
        }
        keep[static_cast<size_t>(i)] = k;
        anyCutByWidth = anyCutByWidth || k < ln.glyphCount;
        if (i == visLines - 1) {
            lastCutByWidth = k < ln.glyphCount;
        }
    }

    // 末尾「…」: 最後に見える行が切られた / 下の行を描かないとき、「…」が入るまで文字を削って付ける。
    // 「…」の書式 (倍率・太字・色) は、その行の最後の文字と同じ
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
        int64_t eWidth = 0; // 「…」の幅 (最後の字間を引く)
        for (int32_t c = 0; c < ellipsisCount; ++c) {
            eWidth += RunAdvance(advance, er, ellipsisCp[c], in.spacingMilli);
        }
        eWidth -= static_cast<int64_t>(in.spacingMilli) * er.scaleMilli;
        int32_t& k = keep[static_cast<size_t>(visLines - 1)];
        for (;;) {
            const int64_t start = k > 0 ? pens[static_cast<size_t>(last.firstGlyph + k - 1)].end : 0;
            if (!limitW || m.ToWidth(start + eWidth) <= in.rectW) {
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
            int64_t pen = ellipsisStart;
            for (int32_t c = 0; c < ellipsisCount; ++c) {
                ShapedGlyph g;
                g.cp = ellipsisCp[c];
                g.x = m.ToPos(pen);
                g.line = i;
                g.run = ellipsisRun;
                out.glyphs.resize(static_cast<size_t>(w));
                out.glyphs.push_back(g);
                ++w;
                pen += RunAdvance(advance, er, ellipsisCp[c], in.spacingMilli);
            }
            lineW = pen - static_cast<int64_t>(in.spacingMilli) * er.scaleMilli;
        }
        ln.glyphCount = w - ln.firstGlyph;
        ln.width = m.ToWidth(lineW);
        widestKept = std::max(widestKept, lineW);
    }
    out.glyphs.resize(static_cast<size_t>(w));
    out.lines.resize(static_cast<size_t>(visLines));
    out.visible.lines = visLines;
    out.visible.w = m.ToWidth(widestKept);
    out.visible.h = m.HeightOf(out.lines, visLines);
    out.truncated = hiddenLines || anyCutByWidth || addEllipsis;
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

bool InputFieldAdvanceMismatch(AssetID font, bool defaultTableEmpty, bool defaultFaceAvailable)
{
    return font.value == 0 && defaultTableEmpty && defaultFaceAvailable;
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
    out.runs.assign(runs, runs + runCount);

    ShapeMetrics m;
    m.lineScale = kLineH * in.fontScale;
    const bool doWrap = in.wrap && in.rectW > 0.0f;

    // 切り詰めが使う文字ごとの行内位置。overflow が無いときは記録しない
    thread_local std::vector<GlyphPen> pens;
    pens.clear();
    const bool wantPens = in.overflow != 0;

    int64_t cur = 0;     // 次の文字のペン位置 (最後の文字の字間を含む)
    int64_t trail = 0;   // 最後に置いた文字が足した字間 (行幅からは引く)
    int64_t widest = 0;
    bool lineHasGlyph = false;
    int32_t lineScaleMilli = 0; // この行の文字の倍率の最大 (行高はこれで決まる)。0 = まだ無い
    int32_t runIdx = 0;
    int32_t lineFirstGlyph = 0;
    const char* lineBegin = in.utf8;
    const char* p = in.utf8;

    const auto closeLine = [&]() {
        ShapedLine ln;
        ln.firstGlyph = lineFirstGlyph;
        ln.glyphCount = static_cast<int32_t>(out.glyphs.size()) - lineFirstGlyph;
        const int64_t w = std::max<int64_t>(cur - trail, 0);
        ln.width = m.ToWidth(w);
        // 文字の無い行 (空行) は、いまの区間の倍率で高さを決める
        ln.scaleMilli = lineScaleMilli > 0 ? lineScaleMilli : static_cast<int32_t>(runs[runIdx].scaleMilli);
        out.lines.push_back(ln);
        widest = std::max(widest, w);
        cur = 0;
        trail = 0;
        lineHasGlyph = false;
        lineScaleMilli = 0;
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
        const uint32_t offset = static_cast<uint32_t>(cpStart - in.utf8);
        while (runIdx + 1 < runCount && runs[runIdx + 1].byteBegin <= offset) {
            ++runIdx;
        }
        if (cp == '\n') {
            closeLine(); // 空行も 1 行
            lineBegin = p;
            continue;
        }
        if (cp < 0x20) {
            continue; // 制御文字は幅 0
        }
        const TextRun& run = runs[runIdx];
        const int64_t gap = static_cast<int64_t>(in.spacingMilli) * run.scaleMilli;
        const int64_t adv = RunAdvance(advance, run, cp, in.spacingMilli);
        // この文字を置いたときの行幅 (行末の字間は引く) が箱を超えるなら、直前で折る
        if (doWrap && lineHasGlyph && m.ToWidth(cur + adv - gap) > in.rectW) {
            closeLine();
            lineBegin = cpStart;
        }
        ShapedGlyph g;
        g.cp = cp;
        g.x = m.ToPos(cur); // 行内の位置。整列オフセットは下で足す
        g.line = static_cast<int32_t>(out.lines.size());
        g.run = runIdx;
        out.glyphs.push_back(g);
        cur += adv;
        trail = gap;
        lineHasGlyph = true;
        lineScaleMilli = std::max(lineScaleMilli, static_cast<int32_t>(run.scaleMilli));
        if (wantPens) {
            pens.push_back({ cur, cur - gap });
        }
    }

    int32_t lineCount = static_cast<int32_t>(out.lines.size());
    // 行送りは行高 + 行間。0 未満にはしない (行が逆順に重ならない)。行間 0 のときは追加分が厳密に 0 で、
    // 高さ・位置は従来の「行数 × 行高」と同じビットになる
    int32_t minScaleMilli = 1000;
    for (size_t i = 0; i < out.lines.size(); ++i) {
        minScaleMilli = i == 0 ? out.lines[i].scaleMilli : std::min(minScaleMilli, out.lines[i].scaleMilli);
    }
    m.lineExtra = std::max(-m.LineHeight(minScaleMilli),
                           static_cast<float>(in.lineSpacingMilli) * m.lineScale / 1000.0f);
    out.fontScale = in.fontScale;
    out.size.lines = lineCount;
    out.size.w = m.ToWidth(widest);
    out.size.h = m.HeightOf(out.lines, lineCount);
    out.visible = out.size;

    if (in.overflow != 0 && lineCount > 0) {
        ApplyOverflow(in, advance, runs, m, doWrap, pens, out);
        lineCount = static_cast<int32_t>(out.lines.size());
    }

    // 整列 (9-grid)。行の上端は先頭行から 行高 + 行間 ずつ (切り詰め後は描く範囲に対して整列する)
    const float top = textlayout::AlignY(in.align, out.visible.h, in.rectH);
    int64_t stackedMilli = 0; // 先頭から i 行ぶんの倍率の和
    for (int32_t i = 0; i < lineCount; ++i) {
        ShapedLine& ln = out.lines[static_cast<size_t>(i)];
        ln.x = textlayout::AlignX(in.align, ln.width, in.rectW);
        ln.y = top + m.StackHeight(stackedMilli, i) + static_cast<float>(i) * m.lineExtra;
        stackedMilli += ln.scaleMilli;
        for (int32_t k = 0; k < ln.glyphCount; ++k) {
            ShapedGlyph& g = out.glyphs[static_cast<size_t>(ln.firstGlyph + k)];
            g.x += ln.x;
            g.y = ln.y;
        }
    }
}

namespace {

constexpr int32_t kRichMaxDepth = 16;       // 種類ごとの入れ子の深さの上限
constexpr size_t kRichMaxTagBytes = 48;     // '<' から '>' までの長さの上限 (これを超えたら文字)
constexpr int64_t kRichMinScaleMilli = 1;   // size タグの倍率の範囲 (0.001 倍〜100 倍)
constexpr int64_t kRichMaxScaleMilli = 100000;

char LowerAscii(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

// [b, e) が lit (小文字) と ASCII の大小無視で等しい
bool EqualsNoCase(const char* b, const char* e, const char* lit)
{
    for (; b != e; ++b, ++lit) {
        if (*lit == '\0' || LowerAscii(*b) != *lit) {
            return false;
        }
    }
    return *lit == '\0';
}

int HexValue(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// 色名。値は Unity uGUI の Rich Text の表に合わせる。0xRRGGBBAA
// 出典: https://docs.unity3d.com/Packages/com.unity.ugui@1.0/manual/StyledText.html
struct NamedColor {
    const char* name;
    uint32_t rgba;
};
constexpr NamedColor kNamedColors[] = {
    { "red", 0xFF0000FFu },    { "green", 0x008000FFu }, { "blue", 0x0000FFFFu },
    { "white", 0xFFFFFFFFu },  { "black", 0x000000FFu }, { "yellow", 0xFFFF00FFu },
    { "orange", 0xFFA500FFu }, { "purple", 0x800080FFu }, { "grey", 0x808080FFu },
};

// #RGB / #RRGGBB / #RRGGBBAA / 色名 → 0xRRGGBBAA
bool ParseColorValue(const char* b, const char* e, uint32_t& rgba)
{
    if (b == e) {
        return false;
    }
    if (*b == '#') {
        const size_t n = static_cast<size_t>(e - b - 1);
        if (n != 3 && n != 6 && n != 8) {
            return false;
        }
        uint32_t digits[8] = {};
        for (size_t i = 0; i < n; ++i) {
            const int v = HexValue(b[1 + i]);
            if (v < 0) {
                return false;
            }
            digits[i] = static_cast<uint32_t>(v);
        }
        if (n == 3) {
            rgba = ((digits[0] * 17u) << 24) | ((digits[1] * 17u) << 16) | ((digits[2] * 17u) << 8) | 0xFFu;
        } else {
            uint32_t v = 0;
            for (size_t i = 0; i < n; ++i) {
                v = (v << 4) | digits[i];
            }
            rgba = n == 6 ? ((v << 8) | 0xFFu) : v;
        }
        return true;
    }
    for (const NamedColor& c : kNamedColors) {
        if (EqualsNoCase(b, e, c.name)) {
            rgba = c.rgba;
            return true;
        }
    }
    return false;
}

// 10 進の数 (小数は 3 桁まで読む) → 1000 倍の整数。符号なし。1 桁も無い・数字以外が混じるは false。
// 整数部は 6 桁まで (これを超えたら false)
bool ParseFixed3(const char* b, const char* e, int64_t& milli)
{
    int64_t whole = 0;
    int digits = 0;
    while (b != e && *b >= '0' && *b <= '9') {
        whole = whole * 10 + (*b - '0');
        ++b;
        if (++digits > 6) {
            return false;
        }
    }
    int64_t frac = 0;
    int fracDigits = 0;
    if (b != e && *b == '.') {
        ++b;
        int fracSeen = 0;
        while (b != e && *b >= '0' && *b <= '9') {
            if (fracDigits < 3) {
                frac = frac * 10 + (*b - '0');
                ++fracDigits;
            }
            ++fracSeen;
            ++b;
        }
        if (fracSeen == 0) {
            return false;
        }
        digits += fracSeen;
    }
    if (digits == 0 || b != e) {
        return false;
    }
    for (; fracDigits < 3; ++fracDigits) {
        frac *= 10;
    }
    milli = whole * 1000 + frac;
    return true;
}

int64_t ClampScaleMilli(int64_t v)
{
    return std::clamp(v, kRichMinScaleMilli, kRichMaxScaleMilli);
}

// size の値 → 新しい倍率 (1000 = 基準)。N / Npx = 行高 N 単位 / N% = 今の倍率の N% / +N -N = 基準の行高 ± N 単位。
// lineBase = kLineH × fontScale (基準の行高、> 0)
bool ParseSizeValue(const char* b, const char* e, int64_t curScaleMilli, float lineBase, int64_t& out)
{
    if (b == e) {
        return false;
    }
    const auto ratio = [&](float units) {
        // units / lineBase × 1000 を四捨五入。float 1 回の割り算 (整数の入力から、順序の固定した式)
        return ClampScaleMilli(static_cast<int64_t>(std::floor(units * 1000.0f / lineBase + 0.5f)));
    };
    int64_t n = 0;
    if (e[-1] == '%') {
        if (!ParseFixed3(b, e - 1, n)) {
            return false;
        }
        out = ClampScaleMilli((curScaleMilli * n + 50000) / 100000);
        return true;
    }
    const bool hasPx = (e - b) >= 2 && e[-2] == 'p' && e[-1] == 'x';
    const char* numEnd = hasPx ? e - 2 : e;
    if (*b == '+' || *b == '-') {
        if (!ParseFixed3(b + 1, numEnd, n)) {
            return false;
        }
        const float delta = static_cast<float>(n) / 1000.0f;
        out = ratio(*b == '+' ? lineBase + delta : lineBase - delta);
        return true;
    }
    if (!ParseFixed3(b, numEnd, n)) {
        return false;
    }
    out = ratio(static_cast<float>(n) / 1000.0f);
    return true;
}

} // namespace

void ParseRichText(const char* src, const TextRun& base, float fontScale, RichText& out)
{
    out.text.clear();
    out.runs.clear();
    TextRun cur = base;
    cur.byteBegin = 0;
    out.runs.push_back(cur);
    if (src == nullptr) {
        return;
    }
    const float lineBase = kLineH * ((std::isfinite(fontScale) && fontScale > 0.0f) ? fontScale : 1.0f);

    // 閉じタグで戻す値 (種類ごとのスタック)
    struct ColorSave {
        bool has;
        uint32_t rgba;
    };
    ColorSave colorStack[kRichMaxDepth];
    bool boldStack[kRichMaxDepth];
    uint32_t sizeStack[kRichMaxDepth];
    int32_t colorDepth = 0;
    int32_t boldDepth = 0;
    int32_t sizeDepth = 0;

    // cur を、これから出す文字の位置からの新しい区間として確定する (同じ位置の区間は上書き)
    const auto commit = [&]() {
        cur.byteBegin = static_cast<uint32_t>(out.text.size());
        if (out.runs.back().byteBegin == cur.byteBegin) {
            out.runs.back() = cur;
        } else {
            out.runs.push_back(cur);
        }
    };

    const char* p = src;
    while (*p != '\0') {
        if (*p != '<') {
            out.text.push_back(*p++);
            continue;
        }
        // タグの終わり ('>') を探す。途中に '<' / 改行 / 文字列の終わりが来る・長すぎる、は文字
        const char* close = nullptr;
        for (const char* q = p + 1; *q != '\0' && *q != '<' && *q != '\n' && static_cast<size_t>(q - p) <= kRichMaxTagBytes;
             ++q) {
            if (*q == '>') {
                close = q;
                break;
            }
        }
        bool ok = false;
        if (close != nullptr) {
            const char* b = p + 1;
            const char* e = close;
            const char* eq = b;
            while (eq != e && *eq != '=') {
                ++eq;
            }
            const char* valB = eq == e ? e : eq + 1;
            if (EqualsNoCase(b, e, "b")) {
                if (boldDepth < kRichMaxDepth) {
                    boldStack[boldDepth++] = cur.bold;
                    cur.bold = true;
                    ok = true;
                }
            } else if (EqualsNoCase(b, e, "/b")) {
                if (boldDepth > 0) {
                    cur.bold = boldStack[--boldDepth];
                    ok = true;
                }
            } else if (EqualsNoCase(b, e, "/color")) {
                if (colorDepth > 0) {
                    cur.hasColor = colorStack[--colorDepth].has;
                    cur.colorRgba = colorStack[colorDepth].rgba;
                    ok = true;
                }
            } else if (EqualsNoCase(b, eq, "color") && eq != e) {
                uint32_t rgba = 0;
                if (colorDepth < kRichMaxDepth && ParseColorValue(valB, e, rgba)) {
                    colorStack[colorDepth++] = { cur.hasColor, cur.colorRgba };
                    cur.hasColor = true;
                    cur.colorRgba = rgba;
                    ok = true;
                }
            } else if (EqualsNoCase(b, e, "/size")) {
                if (sizeDepth > 0) {
                    cur.scaleMilli = sizeStack[--sizeDepth];
                    ok = true;
                }
            } else if (EqualsNoCase(b, eq, "size") && eq != e) {
                int64_t scale = 0;
                if (sizeDepth < kRichMaxDepth && ParseSizeValue(valB, e, cur.scaleMilli, lineBase, scale)) {
                    sizeStack[sizeDepth++] = cur.scaleMilli;
                    cur.scaleMilli = static_cast<uint32_t>(scale);
                    ok = true;
                }
            }
        }
        if (ok) {
            commit();
            p = close + 1;
        } else {
            out.text.push_back(*p++); // '<' を文字として出し、続きはふつうに読む
        }
    }
}

namespace {

// style.richText が true で '<' を含むときだけタグを解釈する。解釈しないときは utf8 をそのまま返し、
// 区間は style.bold の 1 つ (runs / runCount は呼び出し側の base を指す)
const char* PrepareText(const char* utf8, float fontScale, const UITextStyleComponent& style, const TextRun& base,
                        RichText& scratch, const TextRun*& runs, int32_t& runCount)
{
    runs = &base;
    runCount = 1;
    if (utf8 == nullptr || !style.richText || std::strchr(utf8, '<') == nullptr) {
        return utf8;
    }
    ParseRichText(utf8, base, fontScale, scratch);
    runs = scratch.runs.data();
    runCount = static_cast<int32_t>(scratch.runs.size());
    return scratch.text.c_str();
}

} // namespace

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
    thread_local RichText rich;
    TextRun base;
    base.bold = style.bold;
    const TextRun* runs = nullptr;
    int32_t runCount = 0;
    const char* text = PrepareText(utf8, fontScale, style, base, rich, runs, runCount);
    ShapeInput in = MakeInput(text, scale, style, wrap, maxW, 0.0f, 0);
    in.runs = runs;
    in.runCount = runCount;
    in.overflow = 0;
    Shape(in, SimAdvanceSource(style.font), scratch);
    return scratch.size;
}

void ShapeStyled(const char* utf8, float fontScale, const UITextStyleComponent& style, bool wrap,
                 float rectW, float rectH, int32_t align, const AdvanceSource& advance, ShapedText& out)
{
    // 太字・リッチテキストは区間 (run) へ、字間・行間は整数へ畳む。size タグは fontScale (Auto Size の前) に対する比
    thread_local RichText rich;
    TextRun base;
    base.bold = style.bold;
    const TextRun* runs = nullptr;
    int32_t runCount = 0;
    const char* text = PrepareText(utf8, fontScale, style, base, rich, runs, runCount);
    ShapeInput in = MakeInput(text, fontScale, style, wrap, rectW, rectH, align);
    in.runs = runs;
    in.runCount = runCount;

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
                if (AutoSizeFits(probe.size, rectW, rectH)) {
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
