//====================================================================================
//                          UiNavVisualizer.h
//  MyEngin/ 秋田蓮音                                                       12/13/2026
//                                          UI のフォーカス移動 (上下左右の行き先) をシーンビューの板に矢印で描く
//====================================================================================
#pragma once
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"
#include "Editor/Windows/Scene/UiRectToolGeometry.h"

namespace mye {

class World;

namespace uinavview {

// 1 本の矢印 = 「from で dir (uinav::NavDir) を押すと to へフォーカスが移る」
struct NavLink {
    EntityID from;
    EntityID to;
    int dir = 0;
};

// 板の全フォーカス候補 (entity.index 昇順) について 4 方向の行き先を求める。
// 行き先は sim と同じ uiinteract::FindNextFocus の答えで、エディタ側ではナビを計算しない。動かない方向は含めない
void CollectLinks(World& world, int canvasW, int canvasH, std::vector<NavLink>& out);

// links を ImGui の前景 (現在のウィンドウの DrawList) へ描く。画面上の太さは一定。
// Rect Tool のハンドルより先に呼ぶこと (ハンドルが矢印の上に出る)
void Draw(World& world, const UiRectView& view, const std::vector<NavLink>& links);

} // namespace uinavview
} // namespace mye
