#pragma once
// ゲーム内 UI の対話状態 (M70c)。「押されたか」をエンジンが持ち、スクリプトは結果を読むだけ。
// 背景: docs/history/audio-acoustic-ui-script.md「UI/UIInteraction.h」
//
// ★状態は Scene が持つ sim 状態で WorldHash 対象。UIElement は kComponentNoHash なので、ここを
//   ハッシュから外すと UI の配線が壊れても replay_verify が緑のままになる。
// 評価はキャンバス座標で行い、描画とヒットテストは uilayout の同じ関数を通る。マウス位置は
// InputSnapshot のゲーム面 px を uilayout::CanvasOfInput で換算する (窓の大きさに依らない)。
#include <cstdint>
#include <string>
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

namespace uilayout {
struct UIWorldContext;
class LayoutScratch;
}
class World;
struct InputSnapshot;
class InputActions;

// エンジンが持つ UI 対話状態。EntityID 4 本だけの POD (Scene が所有)。
struct UIInteractionState {
    EntityID hovered = kNullEntity; // カーソルの下にある最前面の要素
    // 左ボタンを押した瞬間に掴んだ要素。離すまで保持する (押したまま外へ出て戻るとまだ押されている)
    EntityID pressed = kNullEntity;
    EntityID clicked = kNullEntity; // 「掴んだ要素の上で離した」tick だけ立つ (次の tick の頭で消える)
    EntityID focused = kNullEntity; // パッド/キーのフォーカス。UIElement.focused へ書き戻す
    // シーンが書いた UIElement.focused を一度だけ拾ったか ("First Selected" 相当)。
    // ★ハッシュにもスナップショットにも載せる (巻き戻しで戻らないと再シムが割れる)
    uint32_t adoptedAuthored = 0;

    // ---- ウィジェット (M75f〜h) のための状態 (M75b)。★欄を足すと SimSnapshot / .rep の版が動く ----
    // 値が変わった要素 (Toggle / Slider / InputField ...)。立った tick だけ持ち、Evaluate の頭で落とす
    EntityID changed = kNullEntity;
    // ドラッグ。座標はゲーム面 px (InputSnapshot.mouseSurfX/Y と同じ系。受け手が自分のキャンバスの scale で割る)
    float pressSurfX = 0.0f; // pressed を掴んだ tick のポインタ位置
    float pressSurfY = 0.0f;
    // 直前の Evaluate が見たポインタ位置。1 tick のドラッグ量 = 今 - これ。
    // ★Evaluate の最後で今 tick の値へ進む (ウィジェットの更新はその手前に置く)
    float prevSurfX = 0.0f;
    float prevSurfY = 0.0f;
    // 掴んでから kDragThresholdSurfPx を超えて動いたか。離すまで保持する (元の位置へ戻っても 0 に
    // 戻らない)。ABI v18 の kDragging ビットの正本
    uint32_t dragging = 0;

    void Clear()
    {
        hovered = kNullEntity;
        pressed = kNullEntity;
        clicked = kNullEntity;
        focused = kNullEntity;
        adoptedAuthored = 0; // 新しいシーンの authored focus をまた拾う
        changed = kNullEntity;
        pressSurfX = 0.0f;
        pressSurfY = 0.0f;
        prevSurfX = 0.0f;
        prevSurfY = 0.0f;
        dragging = 0;
    }
};

namespace uiinteract {

// フォーカス移動のアクション名 (assets\input\actions.json)。この 6 本が正本。
// ★名前を変えるときは actions.json と同時に直す (未定義名は常に false = 綴り違いは静かに壊れる)
inline constexpr const char* kActionNavUp = "UINavUp";
inline constexpr const char* kActionNavDown = "UINavDown";
inline constexpr const char* kActionNavLeft = "UINavLeft";
inline constexpr const char* kActionNavRight = "UINavRight";
inline constexpr const char* kActionSubmit = "UINavSubmit";
// M75b: 取り消し (Escape / パッド B)。Dropdown を閉じる (M75g)・InputField の編集を捨てる (M75h) が読む
inline constexpr const char* kActionNavCancel = "UINavCancel";

// ドラッグ開始の閾値 (M75b、ゲーム面 px)。Unity の EventSystem.pixelDragThreshold の既定値と同じ 10。
// 比較は 2 乗距離 (sqrt を通さない)
inline constexpr float kDragThresholdSurfPx = 10.0f;

// キャンバス座標の点 (x,y) を含む最前面の active UIElement。無ヒットは kNullEntity。
// 最前面 = order 最大、同値は entity.index 最大 (UIRenderer の描画順で上のもの)。
// 祖先クリップで見えない部分には当たらない。
// M75c: canvasW/H と点は既定キャンバスのもの。明示 Canvas の下の要素は点をその Canvas の単位へ
// 直して判定し、最前面のキーの先頭に Canvas の sortOrder が入る (既定キャンバスは 0)。
// ABI の UIHitTest もこの関数を呼ぶ (ヒットテストの規則は 1 本)
EntityID HitTest(World& world, int canvasW, int canvasH, float x, float y);

// 点に当たる全 active UIElement を手前から順に out へ入れる (out は先に空にする)。
// 候補の述語と順序キーは HitTest と同じ 1 本 (worldCtx が null なら out[0] == HitTest の結果)。
// エディタ専用 (sim から呼ばない)。worldCtx = 描いた絵と同じワールド追従 UI の射影 (null = sim 用の構築)
void HitTestAll(World& world, int canvasW, int canvasH, float x, float y, std::vector<EntityID>& out,
                const uilayout::UIWorldContext* worldCtx = nullptr);

// e が FindNextFocus の候補集合に入るか (Active・フォーカス候補・hidden でない・モーダル範囲内・可視矩形が正)。
// FindNextFocus の候補の述語そのもので、エディタのナビ可視化も呼ぶ (条件の写しを持たせない)。
// wc / scratch は FindNextFocus と同じく BuildSimWorldContext の結果と走査 1 回ぶんのメモ (null 可)
bool IsNavMember(World& world, int canvasW, int canvasH, const uilayout::UIWorldContext* wc,
                 uilayout::LayoutScratch* scratch, EntityID e);

// current から dir (uinav::NavDir) 方向の次のフォーカス候補。候補が無ければ current。
// current が候補に無ければ「最初の候補」へ吸着する (フォーカス不在からの入りぐち)
EntityID FindNextFocus(World& world, int canvasW, int canvasH, EntityID current, int dir);

// Evaluate が確定した「この tick の出来事」のうち、uiwidgets::Update (M75f) が読むもの。
// tick の中だけの一時値 (Evaluate と Update は同じ RunOneTick の中で続けて呼ぶ) なので、
// スナップショットにもハッシュにも載せない
struct TickEvents {
    EntityID pressBegan = kNullEntity;    // この tick に掴んだ要素 (泡立ち後)。Slider が「押した点へ飛ぶか」を決める
    EntityID navStepTarget = kNullEntity; // 向きの軸の UINav* を値の変更として受けた Slider / Scrollbar
    int navStepDir = -1;                  // そのときの uinav::NavDir (-1 = 無し)
    bool cancel = false;                  // M75g: UINavCancel を押した (開いている Dropdown を閉じる)
    // M75g: この tick にドラッグ閾値を越え、ドラッグを ScrollRect が引き取った (pressed がその ScrollRect に
    // 移っている)。ドラッグの起点はこの tick のポインタ位置 (Unity の OnBeginDrag と同じ)
    EntityID scrollDragBegan = kNullEntity;
    // ---- M111k: InputField ----
    // この tick に新しく押されたキー (VK のビット列。今 tick で押されていて前 tick で押されていない)。編集のキーのエッジ
    uint8_t keyEdges[32] = {};
    bool pointerPressEdge = false;     // マウスの左ボタンがこの tick に押された (空き地を押しても立つ = 編集を終える条件)
    EntityID submitTarget = kNullEntity; // UINavSubmit を受けたフォーカス中の要素 (編集中は止めるので立たない)。編集の開始
    // uiwidgets::Update (uiinput::Update) が書く。sub-14 の OnSubmit / OnEndEdit が読む
    EntityID submitted = kNullEntity;  // Enter で確定した InputField
    EntityID endEdited = kNullEntity;  // 編集が終わった InputField (確定・Escape・フォーカス移動・他を押した)
    // M111l: Ctrl+C / Ctrl+X でコピーされた選択範囲 (UTF-8)。空 = この tick は無い。クリップボードへ書くのは
    // sim の外 (TickRunner が EngineContext::uiClipboardOut へ渡し、EngineLoop がフレーム末に書く)
    std::string clipboardOut;
};

// 1 tick 分の評価。スクリプト層より前に 1 回だけ呼ぶ (TickRunner)。
//   1. clicked / changed を落とす (1 tick だけ立つ値)
//   2. hovered / pressed / clicked とドラッグ状態 (M75b) をマウスから更新。
//      M75f: ヒットした要素から最寄りのウィジェットへ泡立ち、操作できない Selectable は掴まず、
//      押したウィジェットがフォーカスを取る
//   3. UINav* アクションで focused を動かし、UIElement.focused へ書き戻す。
//      M75f: Selectable の Navigation (なし / 左右 / 上下 / 自動 / 明示) に従い、フォーカス中の Slider は
//      向きの軸の入力を値の変更として受ける (events へ)
//   4. prevSurfX/Y を今 tick のポインタ位置へ進める (M75b)
// in はレーン 0 の入力 (ゲーム面のマウスを持つ唯一のレーン)。prevIn は前 tick のレーン 0
// (InputField がキーのエッジを取るための配線)。
// actions は評価済みのアクションマップ (null 可 = フォーカス移動なし)。
// events は uiwidgets::Update へ渡す出来事の書き先 (null 可 = ウィジェットの値を動かさない呼び出し)
void Evaluate(World& world, const InputSnapshot& in, const InputSnapshot& prevIn,
              const InputActions* actions, UIInteractionState& state,
              TickEvents* events = nullptr);

// UIButtonState (ABI v16) のビット。★ScriptAPI.h の MyeUIButton* と同じ値
enum StateBits : uint32_t {
    kHovered = 1u << 0,
    kPressed = 1u << 1,
    kClicked = 1u << 2,
    kFocused = 1u << 3,
};
uint32_t BitsFor(const UIInteractionState& state, EntityID e);

} // namespace uiinteract
} // namespace mye
