//====================================================================================
//                          UiRectTool.h
//  MyEngin/ 秋田蓮音                                                       12/13/2026
//                                          シーンビューの UI 板の上の Rect Tool (移動・リサイズ・回転・pivot)
//====================================================================================
#pragma once
#include <cstdint>

#include <DirectXMath.h>

#include "imgui.h"

#include "Engine/Engine/UI/UILayout.h"
#include "Editor/Windows/Scene/UiRectToolGeometry.h"
#include "Engine/Engine/UI/UIRectEdit.h"

namespace mye {

struct Selection;
class UndoStack;
struct EditorSettings;
struct EngineContext;
class World;

// 主選択の画面 UI ノードのハンドルを板の上に ImGui の前景で描き、ドラッグを RectTransform へ書く。
// ドラッグ計算の正本は uirectedit (UIRectEdit.h)。ここは入力の取り方・描画・Undo の記録だけを持つ。
// 所有: SceneViewWindow。Update は OnImGui から毎フレーム、板を描いていて主選択が画面 UI ノードのときだけ呼ぶ。
class UiRectTool {
public:
    // 入力と画面上の幾何は UiRectToolGeometry.h (当たり判定・描画の補助と一緒に分離)
    using View = UiRectView;
    using Geometry = UiRectGeometry;

    // 戻り値 = 左ボタンをこのフレームに掴んだ (クリック選択・アイコンへ流さない)
    bool Update(EngineContext& ctx, Selection& selection, UndoStack& undo, const EditorSettings& settings,
                const View& view);
    // 直近の Update が求めた位置にハンドル・点線の枠・ツールチップを描く。選択の枠より後に呼ぶ (ハンドルを最前面に出す)
    void Draw(const View& view);
    // 進行中のドラッグを確定して閉じる。主選択が UI ノードでなくなった / 窓が隠れた / 閉じたとき
    void Finish(EngineContext& ctx, Selection& selection, UndoStack& undo);

    bool Dragging() const { return mode_ == Mode::Dragging; }
    // 主選択の枠を点線で描くか (駆動されている / Canvas)。直近の Update の結果。選択の実線の枠はこのとき描かない
    bool PrimaryFrameDotted() const { return dottedPrimary_; }
    // 押した位置から動かさず離した = ただのクリック。クリック選択がこのフレームに処理してよい (1 フレームだけ true)
    bool TakeDeferredClick();

private:
    enum class Mode : uint8_t { Idle, PendingMove, Dragging };

    bool PrepareStart(EngineContext& ctx, const View& view, uirectedit::Handle handle, uint64_t fileId);
    void BeginRecord(EngineContext& ctx, Selection& selection, UndoStack& undo);
    void Commit(EngineContext& ctx, Selection& selection, UndoStack& undo);
    void Cancel(EngineContext& ctx, UndoStack& undo);
    void WriteRect(EngineContext& ctx, const RectTransformComponent& value);
    // アンカーのスナップ候補を作る (押下時): 親の 0 / 0.5 / 1、兄弟のアンカー値、自分の矩形の辺
    void BuildAnchorSnap(EngineContext& ctx, const View& view, uint64_t fileId);

    Mode mode_ = Mode::Idle;
    uirectedit::Handle handle_ = uirectedit::Handle::None;
    uirectedit::DragStart start_;
    uilayout::UIResolved parentFrame_; // 押下時の親フレーム (マウス → 親フレームの逆変換に使う)
    float canvasScale_ = 1.0f;         // 押下時の e のキャンバス単位 → 既定キャンバス単位
    uint64_t fileId_ = 0;
    bool addedRectTransform_ = false; // ドラッグ中に RectTransform を足した (Escape で外す)
    ImVec2 pressPx_ = ImVec2(0.0f, 0.0f);
    bool deferredClick_ = false;
    bool dottedPrimary_ = false;
    uirectedit::AnchorSnap anchorSnap_;               // アンカーを掴んでいる間のスナップ候補 (押下時に固定)
    DirectX::XMFLOAT2 anchorShown_ = { 0.0f, 0.0f };  // 掴んでいる三角のアンカー値 (表示用)
    Geometry geo_;
    int geoFrame_ = -1;                                      // geo_ を求めた ImGui のフレーム (古ければ Draw しない)
    uirectedit::Handle hover_ = uirectedit::Handle::None;    // 直近の Update でカーソルが乗っているハンドル
};

} // namespace mye
