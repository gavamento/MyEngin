//====================================================================================
//                          UiNavVisualizer.cpp
//  MyEngin/ 秋田蓮音                                                       12/13/2026
//                                          UI のフォーカス移動の矢印の収集と描画の実装
//====================================================================================
#include "Editor/Windows/Scene/UiNavVisualizer.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>
#include <utility>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/UI/UIBoard.h"
#include "Engine/Engine/UI/UIInteraction.h"
#include "Engine/Engine/UI/UILayout.h"
#include "Engine/Engine/UI/UILayoutGroup.h"
#include "Engine/Engine/UI/UINav.h"

using namespace DirectX;

namespace mye {
namespace uinavview {
namespace {

constexpr int kDirCount = 4;
// kEdgeCorners の並びと Opposite (dir ^ 1) は uinav::NavDir の値に依存する
static_assert(uinav::kNavUp == 0 && uinav::kNavDown == 1 && uinav::kNavLeft == 2 && uinav::kNavRight == 3);
constexpr ImU32 kArrowColor = IM_COL32(255, 214, 51, 255); // 黄 (Unity のナビ可視化と同系)
constexpr ImU32 kArrowHaloColor = IM_COL32(0, 0, 0, 150);  // 暗い板の上でも明るい板の上でも線が消えない縁
constexpr float kArrowThicknessPx = 2.0f;
constexpr float kHaloThicknessPx = 4.5f;
constexpr float kBulgeRatio = 0.15f;      // 弧の膨らみ (線分の長さに対する比)
constexpr float kBulgeMaxPx = 40.0f;
constexpr float kPairShiftPx = 4.0f;      // A→B と B→A の組を左右へ離す量
constexpr float kHeadLengthPx = 10.0f;
constexpr float kHeadHalfWidthPx = 5.0f;
constexpr float kMinLengthPx = 2.0f;      // これより短い矢印 (端が重なる) は描かない

// 矩形の 4 隅 (左上・右上・右下・左下) のうち、向き dir の辺を作る 2 隅の添字
constexpr int kEdgeCorners[kDirCount][2] = {
    { 0, 1 }, // Up    = 上辺
    { 3, 2 }, // Down  = 下辺
    { 3, 0 }, // Left  = 左辺
    { 1, 2 }, // Right = 右辺
};

// 反対向き (Up↔Down / Left↔Right)。行き先へは「その向きの反対側の辺」から入る
int Opposite(int dir)
{
    return dir ^ 1;
}

// 向き dir の辺の中点を画面 px で返す (corners = NodeCornersWorld の 4 隅)
bool EdgeMidScreen(const UiRectView& view, const XMFLOAT4X4& viewProj, const XMFLOAT3 corners[4], int dir, ImVec2& out)
{
    const XMFLOAT3& a = corners[kEdgeCorners[dir][0]];
    const XMFLOAT3& b = corners[kEdgeCorners[dir][1]];
    const XMFLOAT3 mid = { (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f };
    return uirecttool::Project(viewProj, view.imgPos, view.size, mid, out);
}

} // namespace

void CollectLinks(World& world, int canvasW, int canvasH, std::vector<NavLink>& out)
{
    out.clear();
    // 候補の集め方は FindNextFocus と同じ (UIElement を持つもの + UIElement を持たないウィジェットの根)。
    // 重複は index 昇順に並べて除く
    std::vector<EntityID> all;
    const auto collect = [&](ComponentTypeId type) {
        const ComponentTypeId req[] = { type };
        world.ForEachArchetype(req, [&](Archetype& arch) {
            for (uint32_t row = 0; row < arch.Count(); ++row) {
                all.push_back(arch.EntityAt(row));
            }
        });
    };
    collect(UIElementComponent::sTypeId);
    collect(UISelectableComponent::sTypeId);
    collect(UIToggleComponent::sTypeId);
    collect(UISliderComponent::sTypeId);
    collect(UIScrollbarComponent::sTypeId);
    collect(UIDropdownComponent::sTypeId);
    collect(UIDropdownItemComponent::sTypeId);
    std::sort(all.begin(), all.end(), [](EntityID a, EntityID b) { return a.index < b.index; });
    all.erase(std::unique(all.begin(), all.end(), [](EntityID a, EntityID b) { return a.index == b.index; }), all.end());

    uilayout::UIWorldContext wcData;
    const uilayout::UIWorldContext* wc =
        uilayout::BuildSimWorldContext(world, canvasW, canvasH, wcData) ? &wcData : nullptr;
    uilayout::LayoutScratch scratch;
    for (const EntityID e : all) {
        if (!uiinteract::IsNavMember(world, canvasW, canvasH, wc, &scratch, e)) {
            continue;
        }
        for (int dir = 0; dir < kDirCount; ++dir) {
            const EntityID to = uiinteract::FindNextFocus(world, canvasW, canvasH, e, dir);
            if (to != kNullEntity && to != e) {
                out.push_back({ e, to, dir });
            }
        }
    }
}

void Draw(World& world, const UiRectView& view, const std::vector<NavLink>& links)
{
    if (links.empty() || view.size.x <= 0.0f || view.size.y <= 0.0f) {
        return;
    }
    XMFLOAT4X4 viewProj;
    XMStoreFloat4x4(&viewProj, XMMatrixMultiply(XMLoadFloat4x4(&view.viewMatrix), XMLoadFloat4x4(&view.projMatrix)));
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // 要素ごとの 4 隅 (板のワールド) は 1 回だけ解く。false = 解決できない (矢印は描かない)
    struct Corners {
        bool ok = false;
        XMFLOAT3 p[4];
    };
    std::unordered_map<uint32_t, Corners> cache;
    uilayout::LayoutScratch scratch;
    const auto cornersOf = [&](EntityID e) -> const Corners& {
        auto it = cache.find(e.index);
        if (it == cache.end()) {
            Corners c;
            c.ok = uiboard::NodeCornersWorld(world, e, view.canvasW, view.canvasH, view.worldCtx, &scratch, c.p);
            it = cache.emplace(e.index, c).first;
        }
        return it->second;
    };

    // A→B の逆 (B→A) がある組は端と弧をずらして重ならないようにする
    std::set<std::pair<uint32_t, uint32_t>> pairs;
    for (const NavLink& l : links) {
        pairs.insert({ l.from.index, l.to.index });
    }

    for (const NavLink& l : links) {
        const Corners& from = cornersOf(l.from);
        const Corners& to = cornersOf(l.to);
        ImVec2 s;
        ImVec2 t;
        if (!from.ok || !to.ok || !EdgeMidScreen(view, viewProj, from.p, l.dir, s)
            || !EdgeMidScreen(view, viewProj, to.p, Opposite(l.dir), t)) {
            continue;
        }
        const float dx = t.x - s.x;
        const float dy = t.y - s.y;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len < kMinLengthPx) {
            continue;
        }
        // 進行方向の右手側 (画面) の単位法線
        const ImVec2 n(-dy / len, dx / len);
        if (pairs.count({ l.to.index, l.from.index }) != 0) {
            s = ImVec2(s.x + n.x * kPairShiftPx, s.y + n.y * kPairShiftPx);
            t = ImVec2(t.x + n.x * kPairShiftPx, t.y + n.y * kPairShiftPx);
        }
        const float bulge = std::min(len * kBulgeRatio, kBulgeMaxPx);
        const ImVec2 ctrl((s.x + t.x) * 0.5f + n.x * bulge, (s.y + t.y) * 0.5f + n.y * bulge);

        dl->AddBezierQuadratic(s, ctrl, t, kArrowHaloColor, kHaloThicknessPx);
        dl->AddBezierQuadratic(s, ctrl, t, kArrowColor, kArrowThicknessPx);

        // 矢じり = 終点での接線方向 (制御点 → 終点)
        float tx = t.x - ctrl.x;
        float ty = t.y - ctrl.y;
        const float tl = std::sqrt(tx * tx + ty * ty);
        if (tl > 1e-3f) {
            tx /= tl;
            ty /= tl;
            const ImVec2 base(t.x - tx * kHeadLengthPx, t.y - ty * kHeadLengthPx);
            const ImVec2 left(base.x - ty * kHeadHalfWidthPx, base.y + tx * kHeadHalfWidthPx);
            const ImVec2 right(base.x + ty * kHeadHalfWidthPx, base.y - tx * kHeadHalfWidthPx);
            dl->AddTriangle(t, left, right, kArrowHaloColor, 2.5f);
            dl->AddTriangleFilled(t, left, right, kArrowColor);
        }
    }
}

} // namespace uinavview
} // namespace mye
