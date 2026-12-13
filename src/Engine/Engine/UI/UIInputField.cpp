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
        // 改行は Enter (複数行・Enter で改行) と貼り付けの文字キューから来る (WM_CHAR の制御文字は落ちている)。
        // 1 行の欄は捨てる。内容の種類は標準 / パスワードだけ
        return f.lineType != kInputLineSingle
            && (f.contentType == kInputContentStandard || f.contentType == kInputContentPassword);
    }
    if (cp < 0x20u || cp == 0x7Fu || cp > 0x10FFFFu) {
        return false;
    }
    switch (f.contentType) {
    case kInputContentInteger:
    case kInputContentDecimal:
        // '-' は先頭にだけ置ける。既にある '-' の前へは何も入れない (入れると '-' が途中へ押し出される:
        // "-1" の先頭へ '2' で "2-1"、'.' で ".-1")
        if (at == 0 && after[0] == '-') {
            return false;
        }
        if (cp == '-') {
            return at == 0;
        }
        return IsDigit(cp)
            || (f.contentType == kInputContentDecimal && cp == '.' && std::strchr(after, '.') == nullptr);
    case kInputContentAlphanumeric:
        return IsDigit(cp) || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z');
    default:
        return true; // 標準・パスワード
    }
}

// キー 1 つ分の編集 (Backspace / Delete / ← / → / ↑ / ↓ / Home / End)。何か変えたら true。
// shift = 選択を伸ばす (caret だけ動かし anchor は残す)。frame = 上下キーの配置 (null なら上下は何もしない)
bool ApplyKey(UIInputFieldComponent& f, uint8_t vk, bool shift, const TextFrame* frame)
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
        // 選択があって Shift なしなら、選択を畳んで先頭へ (Unity と同じ)
        f.caret = (hasSelection && !shift) ? a : std::max(0, f.caret - 1);
        if (!shift) {
            f.selectionAnchor = f.caret;
        }
        return true;
    case kVkRight:
        f.caret = (hasSelection && !shift) ? b : std::min(n, f.caret + 1);
        if (!shift) {
            f.selectionAnchor = f.caret;
        }
        return true;
    case kVkUp:
    case kVkDown:
        if (frame == nullptr || f.lineType == kInputLineSingle) {
            return false;
        }
        f.caret = IndexVertical(f, *frame, vk == kVkUp ? -1 : 1);
        if (!shift) {
            f.selectionAnchor = f.caret;
        }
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
        if (!shift) {
            f.selectionAnchor = f.caret;
        }
        return true;
    }
    default:
        return false;
    }
}

bool IsRepeatable(uint8_t vk)
{
    return vk == kVkBack || vk == kVkDelete || vk == kVkLeft || vk == kVkRight || vk == kVkUp || vk == kVkDown;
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
                          bool cancelPressed, const EditContext& ctx)
{
    TickOutcome out;
    Normalize(f);
    char before[kInputFieldTextBytes];
    std::memcpy(before, f.text, sizeof(before));
    const int32_t caretBefore = f.caret;
    const int32_t anchorBefore = f.selectionAnchor;
    bool acted = false;

    // 0. マウス: 指した文字境界へキャレットを置く。ドラッグ・Shift + クリックは anchor を残す (= 選択)
    if (ctx.pointerIndex >= 0) {
        f.caret = std::clamp(ctx.pointerIndex, 0, CodePointCount(f.text));
        if (!ctx.pointerKeepAnchor) {
            f.selectionAnchor = f.caret;
        }
        acted = true;
    }

    // 0'. Ctrl + A / C / X (Alt も押していれば AltGr の文字入力なので読まない)。
    //     コピー・切り取りはクリップボードへ書く値を copyOut へ渡すだけ (書くのは EngineLoop。sim は外へ触れない)。
    //     パスワードはコピーも切り取りもしない。切り取りの copyOut は削除より前に取る
    const bool shift = in.KeyDown(kVkShift);
    if (in.KeyDown(kVkControl) && !in.KeyDown(kVkMenu)) {
        if (Edge(keyEdges, 'A')) {
            f.selectionAnchor = 0;
            f.caret = CodePointCount(f.text);
            acted = true;
        }
        const bool wantCopy = Edge(keyEdges, 'C');
        const bool wantCut = Edge(keyEdges, 'X');
        int32_t a = 0;
        int32_t b = 0;
        SelectionRange(f, a, b);
        if ((wantCopy || wantCut) && a != b && f.contentType != kInputContentPassword) {
            if (ctx.copyOut != nullptr) {
                const size_t b0 = ByteOffsetOf(f.text, a);
                ctx.copyOut->assign(f.text + b0, ByteOffsetOf(f.text, b) - b0);
                out.copied = true;
            }
            if (wantCut && !f.readOnly) {
                acted = DeleteSelection(f) || acted;
            }
        }
    }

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
    constexpr uint8_t kEditKeys[] = { kVkBack, kVkDelete, kVkLeft, kVkRight, kVkUp, kVkDown, kVkHome, kVkEnd };
    bool newRepeat = false;
    for (const uint8_t vk : kEditKeys) {
        if (!Edge(keyEdges, vk)) {
            continue;
        }
        acted = ApplyKey(f, vk, shift, ctx.frame) || acted;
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
                    acted = ApplyKey(f, vk, shift, ctx.frame) || acted;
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

namespace {

// 文字の要素 (textGraphic) の配置とポインタ位置 (矩形の左上が原点)。描画 (UIRenderer) が文字を置くときと同じ値
// (矩形 = Resolve の結果、倍率 = el.fontScale * 距離スケール、整列 = el.align) を sim 側で引く。
// 文字の要素が無い / 解けない (非表示・カメラ背面) ときは false
bool BuildTextFrame(World& world, const InputSnapshot& in, const UIInputFieldComponent& f,
                    uitext::ShapedText& scratch, TextFrame& frame, float& pointerX, float& pointerY)
{
    if (f.textGraphic.IsNull() || !world.IsAlive(f.textGraphic)) {
        return false;
    }
    const auto* el = world.GetComponent<UIElementComponent>(f.textGraphic);
    uiwidgets::PointerInRect p;
    if (el == nullptr || !uiwidgets::PointerInElement(world, in, f.textGraphic, p)) {
        return false;
    }
    frame.style = DisplayStyle(world.GetComponent<UITextStyleComponent>(f.textGraphic));
    frame.fontScale = el->fontScale * p.scale;
    frame.rectW = p.w;
    frame.rectH = p.h;
    frame.align = el->align;
    frame.advance = uitext::SimAdvanceSource(frame.style.font);
    frame.scratch = &scratch;
    pointerX = p.x;
    pointerY = p.y;
    return true;
}

} // namespace

bool AnyEditing(World& world)
{
    bool found = false;
    const ComponentTypeId req[] = { UIInputFieldComponent::sTypeId };
    world.ForEachArchetype(req, [&](Archetype& arch) {
        const int fi = arch.FindTypeIndex(UIInputFieldComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count() && !found; ++row) {
            const auto* f = static_cast<const UIInputFieldComponent*>(arch.GetPtr(fi, row));
            const EntityID e = arch.EntityAt(row);
            found = f->editing && IsEntityActive(world, e) && !uiwidgets::IsUiHidden(world, e);
        }
    });
    return found;
}

EntityID FirstEditing(World& world)
{
    EntityID first = kNullEntity;
    const ComponentTypeId req[] = { UIInputFieldComponent::sTypeId };
    world.ForEachArchetype(req, [&](Archetype& arch) {
        const int fi = arch.FindTypeIndex(UIInputFieldComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const auto* f = static_cast<const UIInputFieldComponent*>(arch.GetPtr(fi, row));
            const EntityID e = arch.EntityAt(row);
            // アーキタイプの並びに依らず、index が最小のものを選ぶ
            if (f->editing && (first.IsNull() || e.index < first.index) && IsEntityActive(world, e)
                && !uiwidgets::IsUiHidden(world, e)) {
                first = e;
            }
        }
    });
    return first;
}

bool SetText(World& world, EntityID e, const char* utf8)
{
    auto* f = world.IsAlive(e) ? world.GetComponent<UIInputFieldComponent>(e) : nullptr;
    if (f == nullptr) {
        return false;
    }
    if (utf8 == nullptr) {
        utf8 = "";
    }
    // 文字数の上限 (コードポイント) で先に切る。255 バイトの上限は AssignText が持つ
    size_t keep = std::strlen(utf8);
    if (f->characterLimit > 0) {
        keep = (std::min)(keep, ByteOffsetOf(utf8, f->characterLimit));
    }
    const std::string clipped(utf8, keep);
    AssignText(f->text, clipped.c_str());
    const int32_t n = CodePointCount(f->text);
    f->caret = n;
    f->selectionAnchor = n;
    f->idleTicks = 0; // キャレットは見える側の位相から (編集と同じ)
    return true;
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

    uitext::ShapedText scratch; // 組版の作業領域 (欄ごとに使い回す)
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
            // マウスで始めたときは、押した位置へキャレットを置く (編集の前のスクロール 0 の見た目で換算する)。
            // Submit で始めたときは BeginEdit のまま (末尾)
            TextFrame frame;
            float px = 0.0f;
            float py = 0.0f;
            if (events.pressBegan == e && BuildTextFrame(world, in, *f, scratch, frame, px, py)) {
                UIInputFieldComponent idle = *f;
                idle.editing = false;
                f->caret = IndexAtPoint(idle, frame, px, py);
                f->selectionAnchor = f->caret;
            }
            continue;
        } else {
            continue;
        }
        // マウス: 押した tick はそこへキャレットを置く (Shift ならそこまで選択を伸ばす)。押したまま動かすと
        // キャレットだけ追う (= ドラッグ選択)。欄の外へ出ても追い続け、はみ出した分だけスクロールが進む
        // 配置 (レイアウトの解決 + 組版) が要るのは、ポインタで動かす tick と上下キーを読む tick だけ
        EditContext ctx;
        TextFrame frame;
        float px = 0.0f;
        float py = 0.0f;
        const bool began = events.pressBegan == e;
        const bool dragging = !began && state.pressed == e && in.MouseDown(0);
        const bool vertical = Edge(events.keyEdges, kVkUp) || Edge(events.keyEdges, kVkDown)
            || f->repeatKey == kVkUp || f->repeatKey == kVkDown;
        if ((began || dragging || vertical) && BuildTextFrame(world, in, *f, scratch, frame, px, py)) {
            ctx.frame = &frame;
            if (began || dragging) {
                ctx.pointerIndex = IndexAtPoint(*f, frame, px, py);
                ctx.pointerKeepAnchor = dragging || in.KeyDown(kVkShift);
            }
        }
        std::string copyText;
        ctx.copyOut = &copyText;
        const TickOutcome r = ApplyEditTick(*f, in, events.keyEdges, events.cancel, ctx);
        if (r.copied) {
            events.clipboardOut = copyText;
        }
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

bool BuildComposedField(const UIInputFieldComponent& f, const char* compUtf8, int32_t compCursorCp, ComposedField& out)
{
    if (compUtf8 == nullptr || compUtf8[0] == '\0') {
        return false;
    }
    out.field = f;
    UIInputFieldComponent& g = out.field;
    const int32_t n = Normalize(g);
    const int32_t a = std::min(g.caret, g.selectionAnchor);
    const int32_t b = std::max(g.caret, g.selectionAnchor);
    const size_t b0 = ByteOffsetOf(g.text, a);
    const size_t b1 = ByteOffsetOf(g.text, b);
    const size_t len = TextLength(g.text);
    // 選択を消した後の本文に入る分だけ取る (1 コードポイントずつ、バイト数と文字数の上限を見る)
    const size_t roomBytes = kMaxTextBytes - (len - (b1 - b0));
    const int32_t roomCps = g.characterLimit > 0 ? std::max(g.characterLimit - (n - (b - a)), 0) : INT32_MAX;
    size_t takeBytes = 0;
    int32_t takeCps = 0;
    const char* p = compUtf8;
    while (takeCps < roomCps) {
        const char* q = p;
        if (fontgeom::Utf8Next(q) == 0 || takeBytes + static_cast<size_t>(q - p) > roomBytes) {
            break;
        }
        takeBytes += static_cast<size_t>(q - p);
        ++takeCps;
        p = q;
    }
    if (takeCps == 0) {
        return false;
    }
    char text[kInputFieldTextBytes] = {};
    std::memcpy(text, g.text, b0);
    std::memcpy(text + b0, compUtf8, takeBytes);
    std::memcpy(text + b0 + takeBytes, g.text + b1, len - b1);
    std::memcpy(g.text, text, sizeof(text));
    const int32_t cursor = a + std::clamp(compCursorCp, 0, takeCps);
    g.caret = cursor;
    g.selectionAnchor = cursor;
    out.start = a;
    out.end = a + takeCps;
    return true;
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

namespace {

// 組版の結果: 文字境界ごとの位置 (pts は n + 1 個。最後は末尾の位置) と行の上端、View
struct Placement {
    struct Point {
        float x = 0.0f;    // この文字の左端
        float xEnd = 0.0f; // この文字の右端 (次の文字の左端 / 行末)
        int32_t line = 0;
        bool newline = false; // この文字が '\n' (行末にあり、幅 0)
    };
    std::vector<Point> pts;
    std::vector<float> lineY;
    View view;
};

// 文字境界の表を作る。glyphs は制御文字を含まないので、本文のコードポイントと順に突き合わせる
void BuildPoints(const UIInputFieldComponent& f, const std::string& display, const uitext::ShapedText& shaped,
                 Placement& out)
{
    const std::vector<uitext::ShapedLine>& lines = shaped.lines;
    const std::vector<uitext::ShapedGlyph>& glyphs = shaped.glyphs;
    const int32_t lineCount = static_cast<int32_t>(lines.size());
    const auto lineIndex = [&](int32_t li) { return std::clamp(li, 0, lineCount - 1); };
    const auto lineEndX = [&](int32_t li) {
        const uitext::ShapedLine& ln = lines[static_cast<size_t>(lineIndex(li))];
        return ln.x + ln.width;
    };

    const int32_t n = CodePointCount(f.text);
    out.pts.reserve(static_cast<size_t>(n) + 1);
    const char* p = display.c_str();
    size_t gi = 0;
    int32_t curLine = 0;
    float lastEnd = lines[0].x;
    bool lastWasNewline = false;
    for (int32_t i = 0; i < n; ++i) {
        const uint32_t cp = fontgeom::Utf8Next(p);
        Placement::Point pt;
        lastWasNewline = false;
        if (cp == '\n') {
            pt.line = lineIndex(curLine);
            pt.x = lineEndX(pt.line);
            pt.xEnd = pt.x;
            pt.newline = true;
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
        out.pts.push_back(pt);
    }
    // 末尾の位置: 本文が改行で終わるなら次の行の頭 (番兵がその行を作っている)、そうでなければ最後の文字の右
    Placement::Point endPt;
    if (n == 0 || lastWasNewline) {
        endPt.line = lineIndex(curLine);
        endPt.x = lines[static_cast<size_t>(endPt.line)].x;
    } else {
        endPt.line = out.pts.back().line;
        endPt.x = out.pts.back().xEnd;
    }
    endPt.xEnd = endPt.x;
    out.pts.push_back(endPt);
}

// 配置の全部 (View と文字境界の表)。LayoutView と IndexAtPoint / IndexVertical が共有する
void Place(const UIInputFieldComponent& f, const std::string& display, const UITextStyleComponent& style,
           float fontScale, float rectW, float rectH, int32_t align, const uitext::AdvanceSource& advance,
           uitext::ShapedText& scratch, Placement& out)
{
    View& view = out.view;
    view = View{};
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
    view.align = align;
    const std::vector<uitext::ShapedLine>& lines = scratch.lines;
    view.lineH = uitext::kLineH * scratch.fontScale;
    if (lines.empty()) {
        return; // 番兵で必ず 1 行はある。壊れた入力でも落とさない
    }
    for (const uitext::ShapedLine& ln : lines) {
        out.lineY.push_back(ln.y);
    }
    BuildPoints(f, display, scratch, out);
    const std::vector<Placement::Point>& pts = out.pts;

    const int32_t n = CodePointCount(f.text);
    const int32_t caret = std::clamp(f.caret, 0, n);
    const Placement::Point& caretPt = pts[static_cast<size_t>(caret)];
    view.caretX = caretPt.x;
    view.caretY = lines[static_cast<size_t>(caretPt.line)].y;

    if (!f.editing) {
        return; // 編集中でなければ選択もスクロールもない
    }
    const int32_t anchor = std::clamp(f.selectionAnchor, 0, n);
    const int32_t selA = std::min(caret, anchor);
    const int32_t selB = std::max(caret, anchor);
    for (int32_t i = selA; i < selB; ++i) {
        const Placement::Point& pt = pts[static_cast<size_t>(i)];
        if (!view.selection.empty() && view.selection.back().y == lines[static_cast<size_t>(pt.line)].y) {
            ViewRect& r = view.selection.back();
            r.w = std::max(r.w, pt.xEnd - r.x); // 同じ行は 1 枚に繋ぐ
        } else {
            view.selection.push_back({ pt.x, lines[static_cast<size_t>(pt.line)].y, pt.xEnd - pt.x, view.lineH });
        }
    }
    if (multi) {
        view.scrollY = std::max(0.0f, view.caretY + view.lineH - rectH);
    } else if (rectW > 0.0f) {
        view.scrollX = std::max(0.0f, view.caretX + std::max(f.caretWidth, 0.0f) - rectW);
    }
}

// 行 line の中で x に最も近い文字境界の添字。同じ距離なら小さい添字
int32_t NearestBoundary(const Placement& pl, int32_t line, float x)
{
    const std::vector<Placement::Point>& pts = pl.pts;
    const int32_t count = static_cast<int32_t>(pts.size());
    int32_t best = -1;
    float bestDist = 0.0f;
    const auto consider = [&](int32_t index, float bx) {
        const float diff = bx - x;
        const float d = diff < 0.0f ? -diff : diff;
        if (best < 0 || d < bestDist) {
            best = index;
            bestDist = d;
        }
    };
    int32_t last = -1;
    for (int32_t i = 0; i < count; ++i) {
        if (pts[static_cast<size_t>(i)].line == line) {
            consider(i, pts[static_cast<size_t>(i)].x);
            last = i;
        }
    }
    // 折り返しで終わる行の末尾の境界 (= 次の行の先頭の添字) は、最後の文字の右端。改行で終わる行は
    // 改行の文字自身の左端 (= 行末) がすでに候補に入っている
    if (last >= 0 && last + 1 < count && !pts[static_cast<size_t>(last)].newline
        && pts[static_cast<size_t>(last + 1)].line != line) {
        consider(last + 1, pts[static_cast<size_t>(last)].xEnd);
    }
    return best < 0 ? 0 : best;
}

} // namespace

void LayoutView(const UIInputFieldComponent& f, const std::string& display, const UITextStyleComponent& style,
                float fontScale, float rectW, float rectH, int32_t align, const uitext::AdvanceSource& advance,
                uitext::ShapedText& scratch, View& out)
{
    Placement pl;
    Place(f, display, style, fontScale, rectW, rectH, align, advance, scratch, pl);
    out = std::move(pl.view);
}

int32_t IndexAtPoint(const UIInputFieldComponent& f, const TextFrame& frame, float x, float y)
{
    if (frame.scratch == nullptr) {
        return 0;
    }
    std::string display;
    BuildDisplayText(f, display);
    Placement pl;
    Place(f, display, frame.style, frame.fontScale, frame.rectW, frame.rectH, frame.align, frame.advance,
          *frame.scratch, pl);
    if (pl.pts.empty()) {
        return 0;
    }
    const float px = x + pl.view.scrollX;
    const float py = y + pl.view.scrollY;
    int32_t line = 0; // 上端が py 以下の最後の行 (py が最初の行より上なら最初の行)
    for (int32_t i = 1; i < static_cast<int32_t>(pl.lineY.size()); ++i) {
        if (pl.lineY[static_cast<size_t>(i)] <= py) {
            line = i;
        }
    }
    return NearestBoundary(pl, line, px);
}

int32_t IndexVertical(const UIInputFieldComponent& f, const TextFrame& frame, int32_t dir)
{
    const int32_t n = CodePointCount(f.text);
    if (frame.scratch == nullptr) {
        return std::clamp(f.caret, 0, n);
    }
    std::string display;
    BuildDisplayText(f, display);
    Placement pl;
    Place(f, display, frame.style, frame.fontScale, frame.rectW, frame.rectH, frame.align, frame.advance,
          *frame.scratch, pl);
    if (pl.pts.empty()) {
        return std::clamp(f.caret, 0, n);
    }
    const Placement::Point& at = pl.pts[static_cast<size_t>(std::clamp(f.caret, 0, n))];
    const int32_t target = at.line + (dir < 0 ? -1 : 1);
    if (target < 0) {
        return 0;
    }
    if (target >= static_cast<int32_t>(pl.lineY.size())) {
        return n;
    }
    return NearestBoundary(pl, target, at.x);
}

} // namespace uiinput
} // namespace mye
