//====================================================================================
//                          UiRectToolGeometry.h
//  MyEngin/ 秋田蓮音                                                       12/13/2026
//                                          Rect Tool の画面上の幾何・当たり判定・描画の補助 (ImGui の状態を持たない)
//====================================================================================
#pragma once
#include <DirectXMath.h>

#include "imgui.h"

#include "Engine/Engine/UI/UILayout.h"
#include "Engine/Engine/UI/UIRectEdit.h"

namespace mye {

// 毎フレームの入力。imgPos / size = シーンビューの画像の左上と大きさ (px)
struct UiRectView {
    ImVec2 imgPos;
    ImVec2 size;
    DirectX::XMFLOAT4X4 viewMatrix;
    DirectX::XMFLOAT4X4 projMatrix;
    int canvasW = 0; // 板のキャンバス寸法 (= ワールド寸法)
    int canvasH = 0;
    const uilayout::UIWorldContext* worldCtx = nullptr;
    bool windowHovered = false;
};

// 主選択の板上の見た目 (画面 px)。UiRectTool::Update が毎フレーム求め、Draw と当たり判定が使う
struct UiRectGeometry {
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
    // アンカーの三角 (左上・右上・右下・左下 = anchorMin.xy / (max.x, min.y) / anchorMax.xy / (min.x, max.y))
    bool anchorShown = false;
    bool anchorDraggable = false; // 駆動される要素 (軸ごとの上書きを含む) は描くだけ
    ImVec2 anchorApex[4];         // アンカー点 (画面 px)
    ImVec2 anchorOutX[4];         // 三角が開く向き (親フレームの横・縦の外向きを画面へ写した単位ベクトル)
    ImVec2 anchorOutY[4];
    DirectX::XMFLOAT4X4 viewProj;
};

namespace uirecttool {

// 8 つのハンドルの並び (UiRectGeometry の corner[i] / edgeMid[i] の添字と対応)。左上から時計回り
inline constexpr uirectedit::Handle kCornerHandles[4] = { uirectedit::Handle::TL, uirectedit::Handle::TR,
                                                          uirectedit::Handle::BR, uirectedit::Handle::BL };
inline constexpr uirectedit::Handle kEdgeHandles[4] = { uirectedit::Handle::T, uirectedit::Handle::R,
                                                        uirectedit::Handle::B, uirectedit::Handle::L };

// ワールド → 画面 px。カメラの背面は false
bool Project(const DirectX::XMFLOAT4X4& viewProj, const ImVec2& imgPos, const ImVec2& size, const DirectX::XMFLOAT3& p,
             ImVec2& out);
// 矩形フレームの点 (その要素のキャンバス単位) → 画面 px
bool RectPointToScreen(const UiRectView& v, const DirectX::XMFLOAT4X4& viewProj, const uilayout::UIResolved& res, float k,
                       float x, float y, ImVec2& out);
// マウス (画面 px) → 板 (z = 0) の上の既定キャンバス座標。レイが板と平行 / 背後なら false
bool MouseToBoardCanvas(const UiRectView& v, const ImVec2& mouse, float& outCx, float& outCy);
// マウス → 要素の親フレーム (要素のキャンバス単位、親の回転を戻した座標)
bool MouseToParentFrame(const UiRectView& v, const uilayout::UIResolved& parentFrame, float k, const ImVec2& mouse,
                        DirectX::XMFLOAT2& out);

bool InsideQuad(const ImVec2 q[4], const ImVec2& p);
bool InsideTriangle(const ImVec2 t[3], const ImVec2& p);
float Dist(const ImVec2& a, const ImVec2& b);
bool InsideImage(const UiRectView& v, const ImVec2& p);

// リサイズのハンドルに対応するカーソル。中心から見た向きで決める (回転した矩形でも向きが合う)
ImGuiMouseCursor ResizeCursor(const ImVec2& center, const ImVec2& at);
ImVec2 ResizeHandleScreenPos(const UiRectGeometry& g, uirectedit::Handle handle);

// 四角形の周を、画面 px で固定の周期の点線で描く (周期は辺をまたいで続ける)
void DrawDashedQuad(ImDrawList* dl, const ImVec2 q[4], ImU32 color, float thickness);

// アンカーの三角 i の 3 頂点 (先端 = アンカー点)。当たり判定 (HitAnchor) と描画が同じ形を使う
void AnchorTriangle(const UiRectGeometry& g, int i, ImVec2 out[3]);
uirectedit::Handle HitAnchor(const UiRectGeometry& g, const ImVec2& mouse);
// 三角のハンドル → 添字 (AnchorAll は 0 = 集まった先端)
int AnchorIndex(uirectedit::Handle h);

} // namespace uirecttool
} // namespace mye
