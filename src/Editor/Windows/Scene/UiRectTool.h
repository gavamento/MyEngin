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
    // 毎フレームの入力。imgPos / size = シーンビューの画像の左上と大きさ (px)
    struct View {
        ImVec2 imgPos;
        ImVec2 size;
        DirectX::XMFLOAT4X4 viewMatrix;
        DirectX::XMFLOAT4X4 projMatrix;
        int canvasW = 0; // 板のキャンバス寸法 (= ワールド寸法)
        int canvasH = 0;
        const uilayout::UIWorldContext* worldCtx = nullptr;
        bool windowHovered = false;
    };

    // 主選択の板上の見た目 (画面 px)。Update が毎フレーム求め、Draw が使う
    struct Geometry {
        bool valid = false;
        uilayout::UIResolved res;    // 主選択の解決結果
        uilayout::UIResolved parent; // 親フレーム (Canvas 要素は無し)
        float canvasScale = 1.0f;    // 主選択のキャンバス単位 → 既定キャンバス単位
        bool locked = false;         // Canvas / 位置が駆動 → ハンドル無し、点線の枠
        bool canResize[2] = { false, false };
        bool sizeDriven[2] = { false, false };
        ImVec2 corner[4];            // 左上・右上・右下・左下
        ImVec2 edgeMid[4];           // 上・右・下・左
        ImVec2 pivot;
        ImVec2 center;
        bool edgeShown[4] = { false, false, false, false }; // 辺が短い (画面で小さい) ときは中点のハンドルを出さない
        DirectX::XMFLOAT4X4 viewProj;
    };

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
    Geometry geo_;
    int geoFrame_ = -1;                                      // geo_ を求めた ImGui のフレーム (古ければ Draw しない)
    uirectedit::Handle hover_ = uirectedit::Handle::None;    // 直近の Update でカーソルが乗っているハンドル
};

} // namespace mye
