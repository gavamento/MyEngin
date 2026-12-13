//====================================================================================
//                          UIInputField.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          InputField の編集規則（sim）と表示の配置の実装
//====================================================================================
#include "Engine/Engine/UI/UIInputField.h"

#include <algorithm>
#include <cstring>

#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/UI/UIInteraction.h"
#include "Engine/Engine/UI/UITextLayout.h"
#include "Engine/Engine/UI/UIWidgets.h"
#include "Engine/Platform/Input.h"
#include "Engine/Renderer/Text/FontGeometry.h"

namespace mye {
namespace uiinput {
namespace {

// 組版の番兵 (BuildDisplayText)。幅 0 の制御文字
constexpr char kSentinel = '\x01';
constexpr uint32_t kMaxCharsPerTick = 8; // InputSnapshot::chars の長さ
constexpr int32_t kBlinkCycleTicks = kCaretBlinkTicks * 2;

bool Edge(const uint8_t edges[32], uint8_t vk)
{
    return ((edges[vk >> 3] >> (vk & 7)) & 1) != 0;
}

// コードポイント cp の UTF-8 (1〜4 バイト)。書いたバイト数を返す
size_t EncodeUtf8(uint32_t cp, char out[4])
{
    if (cp < 0x80u) {
        out[0] = static_cast<char>(cp);
        return 1;
    }
    if (cp < 0x800u) {
        out[0] = static_cast<char>(0xC0u | (cp >> 6));
        out[1] = static_cast<char>(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp < 0x10000u) {
        out[0] = static_cast<char>(0xE0u | (cp >> 12));
        out[1] = static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = static_cast<char>(0x80u | (cp & 0x3Fu));
        return 3;
    }
    out[0] = static_cast<char>(0xF0u | (cp >> 18));
    out[1] = static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu));
    out[2] = static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
    out[3] = static_cast<char>(0x80u | (cp & 0x3Fu));
    return 4;
}

size_t TextLength(const char (&text)[kInputFieldTextBytes])
{
    return strnlen(text, sizeof(text));
}

// caret / selectionAnchor を [0, 文字数] へ収め、text の終端より後ろを 0 にする (Inspector・JSON・スクリプトが
// 範囲外の値や残骸を書いても、編集は壊れた状態から始まらない)。文字数を返す
int32_t Normalize(UIInputFieldComponent& f)
{
    const size_t len = TextLength(f.text);
    std::memset(f.text + len, 0, sizeof(f.text) - len);
    const size_t origLen = TextLength(f.originalText);
    std::memset(f.originalText + origLen, 0, sizeof(f.originalText) - origLen);
    f.text[sizeof(f.text) - 1] = '\0';
    const int32_t n = CodePointCount(f.text);
    f.caret = std::clamp(f.caret, 0, n);
    f.selectionAnchor = std::clamp(f.selectionAnchor, 0, n);
    return n;
}

bool IsDigit(uint32_t cp)
{
    return cp >= '0' && cp <= '9';
}

// text のバイト範囲 [b0, b1) を ins (insLen バイト) へ置き換える。収まらなければ false (何も書かない)。
// 終端より後ろは 0 に保つ
bool Splice(char (&text)[kInputFieldTextBytes], size_t b0, size_t b1, const char* ins, size_t insLen)
{
    const size_t len = TextLength(text);
    if (b0 > b1 || b1 > len) {
        return false;
    }
    const size_t newLen = len - (b1 - b0) + insLen;
    if (newLen > kMaxTextBytes) {
        return false;
    }
    std::memmove(text + b0 + insLen, text + b1, len - b1);
    if (insLen > 0) {
        std::memcpy(text + b0, ins, insLen);
    }
    std::memset(text + newLen, 0, sizeof(text) - newLen);
    return true;
}

// 選択範囲 [a, b) (コードポイント位置、a <= b)。選択なしは a == b
void SelectionRange(const UIInputFieldComponent& f, int32_t& a, int32_t& b)
{
    a = std::min(f.caret, f.selectionAnchor);
    b = std::max(f.caret, f.selectionAnchor);
}

// 選択を消し、キャレットを選択の先頭へ。消したら true。収まる (常に収まる) 前提の削除
bool DeleteSelection(UIInputFieldComponent& f)
{
    int32_t a = 0;
    int32_t b = 0;
    SelectionRange(f, a, b);
    if (a == b) {
        return false;
    }
    Splice(f.text, ByteOffsetOf(f.text, a), ByteOffsetOf(f.text, b), nullptr, 0);
    f.caret = a;
    f.selectionAnchor = a;
    return true;
}

// cp を挿入位置 at (選択を消した後の位置) に受け付けるか。after = 選択を消した後の text
bool Accepts(const UIInputFieldComponent& f, uint32_t cp, int32_t at, const char* after)
{
    if (cp == '\n') {
        // Enter から来る改行だけ (文字キューは制御文字を落とす)。複数行・Enter で改行の標準 / パスワードだけ
        return f.lineType == kInputLineMultiNewline
            && (f.contentType == kInputContentStandard || f.contentType == kInputContentPassword);
    }
    if (cp < 0x20u || cp == 0x7Fu || cp > 0x10FFFFu) {
        return false;
    }
    switch (f.contentType) {
    case kInputContentInteger:
        return IsDigit(cp) || (cp == '-' && at == 0 && after[0] != '-');
    case kInputContentDecimal:
        return IsDigit(cp) || (cp == '-' && at == 0 && after[0] != '-')
            || (cp == '.' && std::strchr(after, '.') == nullptr);
    case kInputContentAlphanumeric:
        return IsDigit(cp) || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z');
    default:
        return true; // 標準・パスワード
    }
}

// キー 1 つ分の編集 (Backspace / Delete / ← / → / Home / End)。何か変えたら true
bool ApplyKey(UIInputFieldComponent& f, uint8_t vk)
{
    const int32_t n = CodePointCount(f.text);
    int32_t a = 0;
    int32_t b = 0;
    SelectionRange(f, a, b);
    const bool hasSelection = a != b;
    switch (vk) {
    case kVkBack:
    case kVkDelete: {
        if (f.readOnly) {
            return false;
        }
        if (hasSelection) {
            return DeleteSelection(f);
        }
        const int32_t at = (vk == kVkBack) ? f.caret - 1 : f.caret;
        if (at < 0 || at >= n) {
            return false;
        }
        Splice(f.text, ByteOffsetOf(f.text, at), ByteOffsetOf(f.text, at + 1), nullptr, 0);
        f.caret = at;
        f.selectionAnchor = at;
        return true;
    }
    case kVkLeft:
        f.caret = hasSelection ? a : std::max(0, f.caret - 1);
        f.selectionAnchor = f.caret;
        return true;
    case kVkRight:
        f.caret = hasSelection ? b : std::min(n, f.caret + 1);
        f.selectionAnchor = f.caret;
        return true;
    case kVkHome:
    case kVkEnd: {
        // 行の先頭 / 末尾 ('\n' で区切った論理行。1 行の InputField は全体)
        const char* p = f.text;
        int32_t idx = 0;
        int32_t lineStart = 0;
        int32_t lineEnd = n;
        bool found = false;
        for (;;) {
            const char* q = p;
            const uint32_t cp = fontgeom::Utf8Next(q);
            if (cp == 0) {
                break;
            }
            if (cp == '\n') {
                if (idx < f.caret) {
                    lineStart = idx + 1;
                } else if (!found) {
                    lineEnd = idx;
                    found = true;
                }
            }
            p = q;
            ++idx;
        }
        f.caret = (vk == kVkHome) ? lineStart : lineEnd;
        f.selectionAnchor = f.caret;
        return true;
    }
    default:
        return false;
    }
}

bool IsRepeatable(uint8_t vk)
{
    return vk == kVkBack || vk == kVkDelete || vk == kVkLeft || vk == kVkRight;
}

} // namespace

int32_t CodePointCount(const char* utf8)
{
    if (utf8 == nullptr) {
        return 0;
    }
    int32_t n = 0;
    const char* p = utf8;
    while (fontgeom::Utf8Next(p) != 0) {
        ++n;
    }
    return n;
}

size_t ByteOffsetOf(const char* utf8, int32_t cpIndex)
{
    if (utf8 == nullptr) {
        return 0;
    }
    const char* p = utf8;
    for (int32_t i = 0; i < cpIndex; ++i) {
        const char* q = p;
        if (fontgeom::Utf8Next(q) == 0) {
            break;
        }
        p = q;
    }
    return static_cast<size_t>(p - utf8);
}

size_t AssignText(char (&dst)[kInputFieldTextBytes], const char* utf8)
{
    size_t keep = 0;
    if (utf8 != nullptr) {
        // 1 文字 (1〜4 バイト) ずつ進め、255 バイトに収まる最後の境界まで取る = 多バイトの途中で切らない
        const char* p = utf8;
        for (;;) {
            const char* q = p;
            if (fontgeom::Utf8Next(q) == 0 || static_cast<size_t>(q - utf8) > kMaxTextBytes) {
                break;
            }
            p = q;
        }
        keep = static_cast<size_t>(p - utf8);
        std::memmove(dst, utf8, keep);
    }
    std::memset(dst + keep, 0, sizeof(dst) - keep);
    return keep;
}

void BeginEdit(UIInputFieldComponent& f)
{
    const int32_t n = Normalize(f);
    AssignText(f.originalText, f.text);
    f.caret = n;
    f.selectionAnchor = n;
    f.editing = true;
    f.repeatKey = 0;
    f.repeatTicks = 0;
    f.idleTicks = 0;
}

void EndEdit(UIInputFieldComponent& f)
{
    f.editing = false;
    f.selectionAnchor = f.caret;
    f.repeatKey = 0;
    f.repeatTicks = 0;
    f.idleTicks = 0;
}

bool InsertCodePoint(UIInputFieldComponent& f, uint32_t cp)
{
    Normalize(f);
    int32_t a = 0;
    int32_t b = 0;
    SelectionRange(f, a, b);
    const size_t b0 = ByteOffsetOf(f.text, a);
    const size_t b1 = ByteOffsetOf(f.text, b);
    // 選択を消した後の text。受け付ける規則と上限は、これに対して判定する
    char after[kInputFieldTextBytes];
    const size_t len = TextLength(f.text);
    std::memcpy(after, f.text, b0);
    std::memcpy(after + b0, f.text + b1, len - b1);
    std::memset(after + b0 + (len - b1), 0, sizeof(after) - b0 - (len - b1));
    if (!Accepts(f, cp, a, after)) {
        return false;
    }
    if (f.characterLimit > 0 && CodePointCount(after) + 1 > f.characterLimit) {
        return false;
    }
    char enc[4];
    const size_t encLen = EncodeUtf8(cp, enc);
    if (!Splice(f.text, b0, b1, enc, encLen)) {
        return false; // 255 バイトを超える (多バイトの途中までは書かない)
    }
    f.caret = a + 1;
    f.selectionAnchor = a + 1;
    return true;
}

TickOutcome ApplyEditTick(UIInputFieldComponent& f, const InputSnapshot& in, const uint8_t keyEdges[32],
                          bool cancelPressed)
{
    TickOutcome out;
    Normalize(f);
    char before[kInputFieldTextBytes];
    std::memcpy(before, f.text, sizeof(before));
    const int32_t caretBefore = f.caret;
    const int32_t anchorBefore = f.selectionAnchor;
    bool acted = false;

    // 1. 文字 (読み取り専用は受けない)
    const uint32_t count = std::min<uint32_t>(in.charCount, kMaxCharsPerTick);
    if (!f.readOnly) {
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t cp = in.chars[i];
            if (cp >= 0xD800u && cp <= 0xDFFFu) {
                continue; // 片割れのサロゲート (Input が落とすが、置き換えた入力でも壊れた UTF-8 を作らない)
            }
            acted = InsertCodePoint(f, cp) || acted;
        }
    }

    // 2. 移動と削除: キーのエッジ + リピート。押した tick に 1 回、押し続けて kKeyRepeatDelayTicks 後から
    //    kKeyRepeatIntervalTicks ごと。リピート中のキーは最後に押したもの (リピートできないキーを押すと止まる)
    constexpr uint8_t kEditKeys[] = { kVkBack, kVkDelete, kVkLeft, kVkRight, kVkHome, kVkEnd };
    bool newRepeat = false;
    for (const uint8_t vk : kEditKeys) {
        if (!Edge(keyEdges, vk)) {
            continue;
        }
        acted = ApplyKey(f, vk) || acted;
        f.repeatKey = IsRepeatable(vk) ? vk : 0;
        f.repeatTicks = 0;
        newRepeat = true;
    }
    if (f.repeatKey != 0 && !newRepeat) {
        const uint8_t vk = static_cast<uint8_t>(f.repeatKey);
        if (!in.KeyDown(vk)) {
            f.repeatKey = 0;
            f.repeatTicks = 0;
        } else {
            ++f.repeatTicks;
            if (f.repeatTicks >= kKeyRepeatDelayTicks) {
                if ((f.repeatTicks - kKeyRepeatDelayTicks) % kKeyRepeatIntervalTicks == 0) {
                    acted = ApplyKey(f, vk) || acted;
                }
                if (f.repeatTicks >= kKeyRepeatDelayTicks + kKeyRepeatIntervalTicks) {
                    f.repeatTicks -= kKeyRepeatIntervalTicks; // 位相を保ったまま有界にする
                }
            }
        }
    }

    // 3. Escape: 取り消し (restoreOnEscape なら編集開始時の値へ戻す) → 編集を終える
    if (cancelPressed || Edge(keyEdges, kVkEscape)) {
        if (f.restoreOnEscape) {
            AssignText(f.text, f.originalText);
            const int32_t n = CodePointCount(f.text);
            f.caret = n;
            f.selectionAnchor = n;
        }
        EndEdit(f);
        out.ended = true;
        out.textChanged = std::memcmp(before, f.text, sizeof(before)) != 0;
        return out;
    }

    // 4. Enter: 「Enter で改行」は改行を挿入、それ以外は確定
    if (Edge(keyEdges, kVkReturn)) {
        if (f.lineType == kInputLineMultiNewline) {
            if (!f.readOnly) {
                acted = InsertCodePoint(f, '\n') || acted;
            }
        } else {
            EndEdit(f);
            out.submitted = true;
            out.ended = true;
            out.textChanged = std::memcmp(before, f.text, sizeof(before)) != 0;
            return out;
        }
    }

    out.textChanged = std::memcmp(before, f.text, sizeof(before)) != 0;
    const bool moved = f.caret != caretBefore || f.selectionAnchor != anchorBefore;
    // 点滅の位相: 編集 / キャレットの移動で 0 へ戻り (見える側から始まる)、あとは 1 tick ずつ進む
    f.idleTicks = (acted || out.textChanged || moved) ? 0 : (f.idleTicks + 1) % kBlinkCycleTicks;
    return out;
}

EntityID EditingField(World& world, EntityID focused)
{
    if (focused.IsNull() || !world.IsAlive(focused)) {
        return kNullEntity;
    }
    const auto* f = world.GetComponent<UIInputFieldComponent>(focused);
    if (f == nullptr || !f->editing || !IsEntityActive(world, focused) || uiwidgets::IsUiHidden(world, focused)) {
        return kNullEntity;
    }
    return focused;
}

void Update(World& world, const InputSnapshot& in, uiinteract::TickEvents& events, UIInteractionState& state)
{
    std::vector<EntityID> fields;
    {
        const ComponentTypeId req[] = { UIInputFieldComponent::sTypeId };
        world.ForEachArchetype(req, [&](Archetype& arch) {
            for (uint32_t row = 0; row < arch.Count(); ++row) {
                fields.push_back(arch.EntityAt(row));
            }
        });
    }
    if (fields.empty()) {
        return;
    }
    // 走査順 (アーキタイプの並び) に依らない明示的なキー
    std::sort(fields.begin(), fields.end(), [](EntityID a, EntityID b) { return a.index < b.index; });

    for (const EntityID e : fields) {
        auto* f = world.GetComponent<UIInputFieldComponent>(e);
        const bool usable = IsEntityActive(world, e) && !uiwidgets::IsUiHidden(world, e)
            && uiwidgets::IsInteractable(world, e);
        if (f->editing) {
            // 続けられない: 使えなくなった / フォーカスが移った / 他を押した (空き地も)
            const bool pressedElsewhere = events.pointerPressEdge && events.pressBegan != e;
            if (!usable || state.focused != e || pressedElsewhere) {
                EndEdit(*f);
                events.endEdited = e;
                continue;
            }
        } else if (usable && (events.pressBegan == e || events.submitTarget == e)) {
            // 開始した tick は何も読まない (Submit を押した Enter / Space や、押下と同時の文字を編集に流さない)
            BeginEdit(*f);
            state.focused = e;
            continue;
        } else {
            continue;
        }
        const TickOutcome r = ApplyEditTick(*f, in, events.keyEdges, events.cancel);
        if (r.textChanged) {
            state.changed = e;
        }
        if (r.submitted) {
            events.submitted = e;
        }
        if (r.ended) {
            events.endEdited = e;
            events.cancel = false; // Escape / Cancel は InputField が受けた (開いた Dropdown を巻き添えにしない)
        }
    }
}

void BuildDisplayText(const UIInputFieldComponent& f, std::string& out)
{
    out.clear();
    if (f.contentType == kInputContentPassword) {
        out.assign(static_cast<size_t>(CodePointCount(f.text)), '*');
    } else {
        out.assign(f.text, TextLength(f.text));
    }
    out.push_back(kSentinel);
}

bool CaretVisible(const UIInputFieldComponent& f)
{
    return f.editing && ((std::max(f.idleTicks, 0) / kCaretBlinkTicks) % 2) == 0;
}

UITextStyleComponent DisplayStyle(const UITextStyleComponent* authored)
{
    UITextStyleComponent style = authored != nullptr ? *authored : UITextStyleComponent{};
    style.richText = false;
    style.autoSize = false;
    style.overflow = 0;
    return style;
}

void LayoutView(const UIInputFieldComponent& f, const std::string& display, const UITextStyleComponent& style,
                float fontScale, float rectW, float rectH, int32_t align, const uitext::AdvanceSource& advance,
                uitext::ShapedText& scratch, View& out)
{
    out = View{};
    const bool multi = f.lineType != kInputLineSingle;
    align = std::clamp(align, 0, 8);
    uitext::ShapeStyled(display.c_str(), fontScale, style, multi, rectW, rectH, align, advance, scratch);
    // 矩形より長い (高い) 文字を中央 / 右 (下) 寄せにすると、はみ出した側の頭が矩形の外へ出る。頭を揃えて組み直す
    const bool tooWide = !multi && rectW > 0.0f && scratch.size.w > rectW && align % 3 != 0;
    const bool tooTall = multi && rectH > 0.0f && scratch.size.h > rectH && (align / 3) % 3 != 0;
    if (tooWide || tooTall) {
        const int32_t col = tooWide ? 0 : align % 3;
        const int32_t row = tooTall ? 0 : (align / 3) % 3;
        align = row * 3 + col;
        uitext::ShapeStyled(display.c_str(), fontScale, style, multi, rectW, rectH, align, advance, scratch);
    }
    out.align = align;
    const std::vector<uitext::ShapedLine>& lines = scratch.lines;
    const std::vector<uitext::ShapedGlyph>& glyphs = scratch.glyphs;
    out.lineH = uitext::kLineH * scratch.fontScale;
    if (lines.empty()) {
        return; // 番兵で必ず 1 行はある。壊れた入力でも落とさない
    }
    const int32_t lineCount = static_cast<int32_t>(lines.size());
    const auto lineIndex = [&](int32_t li) { return std::clamp(li, 0, lineCount - 1); };
    const auto lineEndX = [&](int32_t li) {
        const uitext::ShapedLine& ln = lines[static_cast<size_t>(lineIndex(li))];
        return ln.x + ln.width;
    };

    // 文字ごとの位置。glyphs は制御文字を含まないので、本文のコードポイントと順に突き合わせる
    struct Point {
        float x = 0.0f;    // この文字の左端
        float xEnd = 0.0f; // この文字の右端 (次の文字の左端 / 行末)
        int32_t line = 0;
    };
    const int32_t n = CodePointCount(f.text);
    std::vector<Point> pts;
    pts.reserve(static_cast<size_t>(n) + 1);
    const char* p = display.c_str();
    size_t gi = 0;
    int32_t curLine = 0;
    float lastEnd = lines[0].x;
    bool lastWasNewline = false;
    for (int32_t i = 0; i < n; ++i) {
        const uint32_t cp = fontgeom::Utf8Next(p);
        Point pt;
        lastWasNewline = false;
        if (cp == '\n') {
            pt.line = lineIndex(curLine);
            pt.x = lineEndX(pt.line);
            pt.xEnd = pt.x;
            ++curLine;
            lastWasNewline = true;
        } else if (cp < 0x20u || gi >= glyphs.size()) {
            pt.line = lineIndex(curLine);
            pt.x = lastEnd;
            pt.xEnd = lastEnd;
        } else {
            const uitext::ShapedGlyph& g = glyphs[gi++];
            curLine = g.line;
            pt.line = lineIndex(g.line);
            pt.x = g.x;
            pt.xEnd = (gi < glyphs.size() && glyphs[gi].line == g.line) ? glyphs[gi].x : lineEndX(g.line);
        }
        lastEnd = pt.xEnd;
        pts.push_back(pt);
    }
    // 末尾の位置: 本文が改行で終わるなら次の行の頭 (番兵がその行を作っている)、そうでなければ最後の文字の右
    Point endPt;
    if (n == 0 || lastWasNewline) {
        endPt.line = lineIndex(curLine);
        endPt.x = lines[static_cast<size_t>(endPt.line)].x;
    } else {
        endPt.line = pts.back().line;
        endPt.x = pts.back().xEnd;
    }
    endPt.xEnd = endPt.x;
    pts.push_back(endPt);

    const int32_t caret = std::clamp(f.caret, 0, n);
    const Point& caretPt = pts[static_cast<size_t>(caret)];
    out.caretX = caretPt.x;
    out.caretY = lines[static_cast<size_t>(caretPt.line)].y;

    if (!f.editing) {
        return; // 編集中でなければ選択もスクロールもない
    }
    const int32_t anchor = std::clamp(f.selectionAnchor, 0, n);
    const int32_t selA = std::min(caret, anchor);
    const int32_t selB = std::max(caret, anchor);
    for (int32_t i = selA; i < selB; ++i) {
        const Point& pt = pts[static_cast<size_t>(i)];
        if (!out.selection.empty() && out.selection.back().y == lines[static_cast<size_t>(pt.line)].y) {
            ViewRect& r = out.selection.back();
            r.w = std::max(r.w, pt.xEnd - r.x); // 同じ行は 1 枚に繋ぐ
        } else {
            out.selection.push_back({ pt.x, lines[static_cast<size_t>(pt.line)].y, pt.xEnd - pt.x, out.lineH });
        }
    }
    if (multi) {
        out.scrollY = std::max(0.0f, out.caretY + out.lineH - rectH);
    } else if (rectW > 0.0f) {
        out.scrollX = std::max(0.0f, out.caretX + std::max(f.caretWidth, 0.0f) - rectW);
    }
}

} // namespace uiinput
} // namespace mye
