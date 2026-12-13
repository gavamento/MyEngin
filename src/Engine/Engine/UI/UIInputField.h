//====================================================================================
//                          UIInputField.h
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          InputField の編集規則（sim）と表示の配置（描画・クリック換算で共有）
//====================================================================================
#pragma once
// InputField (M111k)。Unity の InputField / TMP_InputField の意味論を「規則は純関数 / 状態はハッシュ対象の
// UIInputFieldComponent」の形で持つ。分担:
//   - uiinteract::Evaluate … 編集中は UINavSubmit / UINav* をフォーカス移動・クリックへ流さない (EditingField)。
//     キーのエッジ・押下のエッジ・Submit の対象を TickEvents へ載せる
//   - uiinput::Update (uiwidgets::Update から呼ぶ) … 編集の開始 / 終了と、編集中の 1 tick (ApplyEditTick)。
//     text が変わった tick は state.changed、確定・終了は TickEvents の submitted / endEdited
//   - uiwidgets::CollectVisualOverrides + UIRenderer … 文字は UIElement.text に書かず描画の上書きで描く。
//     キャレット・選択・スクロールの配置は LayoutView (描画とマウスのクリック位置の換算 = sub-12 が同じ関数を引く)
//
// ★sim から呼ぶ関数 (BuildDisplayText 以外の編集系と LayoutView の sim 側の呼び出し) は整数と四則だけ。
//   組版は uitext::Shape (sim の Measure と描画が共有する 1 本) を同じ送り幅の出どころで呼ぶ。
// ★UTF-8 の 256 バイト (UIInputFieldComponent.text) は終端より後ろも全部ハッシュに畳まれる。書き込みは必ず
//   AssignText か ApplyEditTick を通し、終端より後ろを 0 にする
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Engine/UI/UITextShape.h"

namespace mye {

class World;
struct InputSnapshot;
struct UIInteractionState;

namespace uiinteract {
struct TickEvents;
}

namespace uiinput {

// 内容の上限 (バイト)。終端の 0 を必ず残す
inline constexpr size_t kMaxTextBytes = kInputFieldTextBytes - 1;
// キャレットの点滅: この tick 数ごとに見える / 見えないを切り替える (0.5 秒)
inline constexpr int32_t kCaretBlinkTicks = 30;
// キーリピート: 押してから待つ tick 数と、その後の発火の間隔 (仮置き)
inline constexpr int32_t kKeyRepeatDelayTicks = 30;
inline constexpr int32_t kKeyRepeatIntervalTicks = 3;

// 編集で読むキー (Win32 の VK。windows.h を引かない)
inline constexpr uint8_t kVkBack = 0x08;
inline constexpr uint8_t kVkReturn = 0x0D;
inline constexpr uint8_t kVkShift = 0x10;
inline constexpr uint8_t kVkControl = 0x11;
inline constexpr uint8_t kVkMenu = 0x12; // Alt
inline constexpr uint8_t kVkEscape = 0x1B;
inline constexpr uint8_t kVkEnd = 0x23;
inline constexpr uint8_t kVkHome = 0x24;
inline constexpr uint8_t kVkLeft = 0x25;
inline constexpr uint8_t kVkUp = 0x26;
inline constexpr uint8_t kVkRight = 0x27;
inline constexpr uint8_t kVkDown = 0x28;
inline constexpr uint8_t kVkDelete = 0x2E;

// ---- 文字列 (UTF-8) ----
// コードポイント数 (壊れた並びは 1 バイトを U+FFFD 1 個と数える = 組版と同じ)
int32_t CodePointCount(const char* utf8);
// コードポイント位置 → バイト位置 (範囲外は終端)
size_t ByteOffsetOf(const char* utf8, int32_t cpIndex);
// utf8 を dst へ書く。255 バイトまで、多バイトの途中で切らない。終端より後ろは全部 0。書いたバイト数を返す
// (null は空。dst と utf8 が同じ場所でもよい)
size_t AssignText(char (&dst)[kInputFieldTextBytes], const char* utf8);

// ---- 編集 (sim) ----
// 編集を始める。originalText = text、キャレットは末尾、選択なし
void BeginEdit(UIInputFieldComponent& f);
// 編集を終える (text は触らない)。リピートの状態を落とす
void EndEdit(UIInputFieldComponent& f);
// 1 コードポイントをキャレットに挿入する (選択は置き換え)。内容の種類・文字数の上限・255 バイトで弾けば false で何も変えない
bool InsertCodePoint(UIInputFieldComponent& f, uint32_t cp);

// 文字の要素の配置の入力 (キャレットの上下移動とマウスの換算が、描画と同じ組版を引くための束)。
// 値は文字の要素 (textGraphic) から取る。advance は sim なら SimAdvanceSource、scratch は組版の作業領域
struct TextFrame {
    UITextStyleComponent style;     // DisplayStyle の結果
    float fontScale = 1.0f;
    float rectW = 0.0f;             // 文字の要素の矩形 (キャンバス単位)
    float rectH = 0.0f;
    int32_t align = 0;
    uitext::AdvanceSource advance;
    uitext::ShapedText* scratch = nullptr;
};

// 編集中の 1 tick の結果
struct TickOutcome {
    bool textChanged = false; // text のバイト列が変わった (OnValueChanged)
    bool submitted = false;   // Enter で確定した (OnSubmit)
    bool ended = false;       // 編集が終わった (確定 / Escape。OnEndEdit)
    bool copied = false;      // Ctrl+C / Ctrl+X を受けて EditContext::copyOut へ選択範囲を書いた
};
// ApplyEditTick へ渡す、フィールドの外から来る値 (すべて省略できる)
struct EditContext {
    // 上下キーで行を移るための配置。null なら上下キーは何もしない
    const TextFrame* frame = nullptr;
    // マウスで指した文字境界 (コードポイント位置)。負 = この tick はマウスで動かさない。
    // pointerKeepAnchor = true なら selectionAnchor を動かさず caret だけ動かす (ドラッグ・Shift + クリック)
    int32_t pointerIndex = -1;
    bool pointerKeepAnchor = false;
    // Ctrl+C / Ctrl+X の選択範囲の文字列 (UTF-8) の書き先。パスワードには書かない (コピーも切り取りもしない)
    std::string* copyOut = nullptr;
};
// 編集中の 1 tick: マウス → Ctrl+A / C / X → 文字 → 移動と削除 (キーのエッジ + リピート) → Escape → Enter の順に読む。
// keyEdges はこの tick に新しく押されたキー (TickEvents::keyEdges)。cancelPressed は UINavCancel のエッジ。
// Shift を押している間の ← → ↑ ↓ Home End は caret だけ動かして選択を伸ばす。
// ★切り取りの copyOut は削除より前の文字列 (sim がクリップボードへ書くのではなく、書く値を渡すだけ)
TickOutcome ApplyEditTick(UIInputFieldComponent& f, const InputSnapshot& in, const uint8_t keyEdges[32],
                          bool cancelPressed, const EditContext& ctx = EditContext{});

// フォーカス中の e が編集中の InputField ならそれ (Active で hidden でない)。無ければ kNullEntity。
// Evaluate が UINav* を止める条件
EntityID EditingField(World& world, EntityID focused);
// 編集中の InputField が 1 つでもあるか (Active で hidden でない)。EngineLoop が Platform の文字入力の信号を作るのに使う。読むだけ
bool AnyEditing(World& world);
// 編集中の InputField (Active で hidden でない) のうち entity.index が最小のもの。無ければ kNullEntity (ABI の UIEditingInput)
EntityID FirstEditing(World& world);
// スクリプトからの本文の差し替え (ABI の SetInputText)。characterLimit と 255 バイトで切り詰め (多バイトの途中で切らない)、
// 終端より後ろを 0 にし、キャレットと選択の起点は末尾へ。editing / originalText は触らない。OnValueChanged は出さない
// (state.changed を立てない = 書いたスクリプト自身が結果を知っている)。e が InputField でなければ false
bool SetText(World& world, EntityID e, const char* utf8);

// 全 InputField を entity.index 順に 1 tick 進める (uiwidgets::Update から呼ぶ)。
//   開始: pressBegan がこの根 / フォーカス中の Submit (開始した tick は何も読まない)
//   終了: フォーカスが移った / 他を押した / 無効になった (endEdited)。編集中は上の ApplyEditTick
// events の submitted / endEdited を書き、Escape を InputField が受けたら events.cancel を落とす
void Update(World& world, const InputSnapshot& in, uiinteract::TickEvents& events, UIInteractionState& state);

// ---- 表示 ----
// 表示用の文字列。パスワードは文字数ぶんの '*'。★末尾に組版の番兵 (U+0001、幅 0) を 1 つ足す =
// text が '\n' で終わるとき、最後の空行を組版が行として数える (キャレットの置き場になる)
void BuildDisplayText(const UIInputFieldComponent& f, std::string& out);
// IME の変換中 (未確定) の文字を見せるための表示専用のフィールド (M111m)。text は変えず、コピーに
// 未確定の文字を差し込む: 選択範囲があれば確定のときと同じく置き換え、キャレット位置 (選択の先頭) へ入れる。
// 255 バイトと characterLimit に収まらない分は後ろを切る。caret は未確定の中のカーソル (compCursorCp、
// 未確定の先頭からのコードポイント数)、selectionAnchor は同じ位置。
// start / end は未確定の範囲 (コードポイント位置、display の添字と同じ)。未確定が空 (切った結果も含む) なら false。
// ★描画専用。sim は呼ばない (text も IME の状態も sim には入らない)
struct ComposedField {
    UIInputFieldComponent field;
    int32_t start = 0;
    int32_t end = 0;
};
bool BuildComposedField(const UIInputFieldComponent& f, const char* compUtf8, int32_t compCursorCp, ComposedField& out);
// 点滅の位相。編集中で、idleTicks が見える側の半周期にあるとき true
bool CaretVisible(const UIInputFieldComponent& f);
// InputField の文字の書式。authored (textGraphic の UITextStyle、無ければ null) からリッチテキスト・Auto Size・
// はみ出しを切ったもの (キャレット位置が文字列と 1 対 1 でなくなるため)。太字・字間・行間・フォントはそのまま
UITextStyleComponent DisplayStyle(const UITextStyleComponent* authored);

struct ViewRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};
// 文字の矩形の中での配置 (キャンバス単位、矩形の左上が原点、スクロール前の位置)
struct View {
    float caretX = 0.0f;  // キャレットの左端
    float caretY = 0.0f;  // キャレットのある行の上端
    float lineH = 0.0f;   // 行高 (キャレットの縦の長さ)
    // 表示のスクロール量 (状態を持たない純関数): 1 行は「キャレットが見える最小の左ずらし」、複数行は
    // 「キャレットの行が見える最小の上ずらし」。編集中でなければ 0
    float scrollX = 0.0f;
    float scrollY = 0.0f;
    int32_t align = 0;    // 組版に使った整列 (1 行で矩形より長い文字は左、複数行で矩形より高い文字は上へ寄せる)
    std::vector<ViewRect> selection; // 編集中の選択範囲 (行ごと。空 = 選択なし)
};
// 配置を求める。display は BuildDisplayText の結果、style は DisplayStyle、fontScale と rect は文字の UIElement の値
// (キャンバス単位)。advance は sim なら SimAdvanceSource、描画なら RenderAdvanceSource。scratch は組版の作業領域
void LayoutView(const UIInputFieldComponent& f, const std::string& display, const UITextStyleComponent& style,
                float fontScale, float rectW, float rectH, int32_t align, const uitext::AdvanceSource& advance,
                uitext::ShapedText& scratch, View& out);
// 文字の要素の矩形の左上を原点としたポインタ位置 (x, y) に最も近い文字境界 (コードポイント位置)。
// 編集中はキャレットに追従した今のスクロール量を足して引く (見えているとおりの位置を指せる)。
// 同じ距離なら小さい添字。矩形の外でも最も近い境界を返す (ドラッグで欄の外へ出てもキャレットが追う)
int32_t IndexAtPoint(const UIInputFieldComponent& f, const TextFrame& frame, float x, float y);
// キャレットを 1 行上 (dir = -1) / 下 (+1) へ動かした先 (同じ x に最も近い境界)。先頭の行の上は先頭、
// 最後の行の下は末尾へ (Unity と同じ)
int32_t IndexVertical(const UIInputFieldComponent& f, const TextFrame& frame, int32_t dir);

} // namespace uiinput
} // namespace mye
