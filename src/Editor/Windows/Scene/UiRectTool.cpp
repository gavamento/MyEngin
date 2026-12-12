//====================================================================================
//                          UiRectTool.cpp
//  MyEngin/ 秋田蓮音                                                       12/13/2026
//                                          シーンビューの UI 板の上の Rect Tool (移動・リサイズ・回転・pivot)
//====================================================================================
#include "Editor/Windows/Scene/UiRectTool.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "Editor/App/EditorSettings.h"
#include "Editor/Scene/Selection.h"
#include "Editor/Undo/UndoStack.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Core/Localization/Localization.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Engine/UI/UIBoard.h"
#include "Engine/Engine/UI/UILayoutGroup.h"

using namespace DirectX;

namespace mye {
namespace {

using uirectedit::Handle;
using namespace uirecttool;

constexpr float kHandleSizePx = 8.0f;        // ハンドルの四角 (一辺、画面 px。ズームに依らない)
constexpr float kHandleHitHalfPx = 7.0f;     // ハンドルの当たり (中心からの Chebyshev 距離)
constexpr float kPivotRadiusPx = 6.0f;       // pivot の輪の半径
constexpr float kPivotHitPx = 9.0f;
constexpr float kRotateInnerPx = 8.0f;       // 回転の帯 = 角から画面上 8〜20 px の外側
constexpr float kRotateOuterPx = 20.0f;
constexpr float kMoveStartPx = 4.0f;         // 矩形の中を押してから、これだけ動いたら移動を始める (それまではクリック)
constexpr float kShortEdgePx = 24.0f;        // これより短い辺の中点にはハンドルを出さない
constexpr float kDashThicknessPx = 1.5f;
constexpr float kAnchorSnapPx = 6.0f;        // アンカーのスナップが吸着する画面上の距離
constexpr ImU32 kAnchorFill = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kAnchorEdge = IM_COL32(25, 25, 30, 255);
constexpr ImU32 kHandleFill = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kHandleFillHot = IM_COL32(255, 200, 90, 255);
constexpr ImU32 kHandleEdge = IM_COL32(40, 110, 255, 255);
constexpr ImU32 kFrameColor = IM_COL32(255, 160, 40, 255); // 選択枠と同じ橙 (SceneViewWindow.cpp の kUiSelectionFrameColor)

bool SameRect(const RectTransformComponent& a, const RectTransformComponent& b)
{
    return a.anchorMin.x == b.anchorMin.x && a.anchorMin.y == b.anchorMin.y && a.anchorMax.x == b.anchorMax.x
        && a.anchorMax.y == b.anchorMax.y && a.pivot.x == b.pivot.x && a.pivot.y == b.pivot.y
        && a.anchoredPosition.x == b.anchoredPosition.x && a.anchoredPosition.y == b.anchoredPosition.y
        && a.sizeDelta.x == b.sizeDelta.x && a.sizeDelta.y == b.sizeDelta.y && a.rotation == b.rotation
        && a.scale.x == b.scale.x && a.scale.y == b.scale.y && a.basis == b.basis;
}

} // namespace

bool UiRectTool::TakeDeferredClick()
{
    const bool v = deferredClick_;
    deferredClick_ = false;
    return v;
}

bool UiRectTool::Update(EngineContext& ctx, Selection& selection, UndoStack& undo, const EditorSettings& settings,
                        const View& view)
{
    dottedPrimary_ = false;
    hover_ = Handle::None;
    geo_.valid = false;
    World& world = ctx.scene->GetWorld();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mouse = io.MousePos;

    if (mode_ != Mode::Idle && selection.primary != fileId_) {
        Finish(ctx, selection, undo);
    }
    const GameObject sel = ctx.scene->FindByFileId(selection.primary);
    if (!sel) {
        Finish(ctx, selection, undo);
        return false;
    }
    const EntityID e = sel.Id();

    // ---- 見た目 (画面 px) を求める ----
    Geometry g;
    g.res = uilayout::Resolve(world, e, view.canvasW, view.canvasH, view.worldCtx);
    const bool isCanvas = world.GetComponent<UICanvasComponent>(e) != nullptr;
    if (!g.res.visible) {
        Finish(ctx, selection, undo);
        return false;
    }
    g.canvasScale = uilayout::CanvasOf(world, e, view.canvasW, view.canvasH).scale;
    const bool hasParent = !isCanvas
        && uilayout::ResolveParentFrame(world, e, view.canvasW, view.canvasH, view.worldCtx, nullptr, g.parent);
    if (!isCanvas && !hasParent) {
        Finish(ctx, selection, undo);
        return false;
    }
    const bool dragging = mode_ == Mode::Dragging;
    const uilayout::UIRect& r = g.res.rect;
    if (!dragging && (r.w <= 0.0f || r.h <= 0.0f)) {
        Finish(ctx, selection, undo);
        return false;
    }
    const uint32_t bits = uilayout::LayoutDrivenBits(world, e);
    const bool posDriven =
        (bits & (uilayout::kDrivenByGroup | uilayout::kDrivenBySlider | uilayout::kDrivenByScrollbar | uilayout::kDrivenByScrollRect)) != 0;
    g.sizeDriven[0] = (bits & (uilayout::kDrivenWidth | uilayout::kDrivenBySlider | uilayout::kDrivenByScrollbar)) != 0;
    g.sizeDriven[1] = (bits & (uilayout::kDrivenHeight | uilayout::kDrivenBySlider | uilayout::kDrivenByScrollbar
                               | uilayout::kDrivenByDropdown)) != 0;
    g.locked = isCanvas || posDriven;
    g.canResize[0] = !g.locked && !g.sizeDriven[0];
    g.canResize[1] = !g.locked && !g.sizeDriven[1];
    XMStoreFloat4x4(&g.viewProj, XMMatrixMultiply(XMLoadFloat4x4(&view.viewMatrix), XMLoadFloat4x4(&view.projMatrix)));

    const auto* rtc = world.GetComponent<RectTransformComponent>(e);
    const XMFLOAT2 pivotFrac = rtc ? rtc->pivot : XMFLOAT2{ 0.0f, 0.0f };
    bool projected = true;
    const float uv[4][2] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
    const float mid[4][2] = { { 0.5f, 0.0f }, { 1.0f, 0.5f }, { 0.5f, 1.0f }, { 0.0f, 0.5f } };
    for (int i = 0; i < 4; ++i) {
        projected = projected
            && RectPointToScreen(view, g.viewProj, g.res, g.canvasScale, r.x + uv[i][0] * r.w, r.y + uv[i][1] * r.h, g.corner[i])
            && RectPointToScreen(view, g.viewProj, g.res, g.canvasScale, r.x + mid[i][0] * r.w, r.y + mid[i][1] * r.h, g.edgeMid[i]);
    }
    projected = projected
        && RectPointToScreen(view, g.viewProj, g.res, g.canvasScale, r.x + pivotFrac.x * r.w, r.y + pivotFrac.y * r.h, g.pivot)
        && RectPointToScreen(view, g.viewProj, g.res, g.canvasScale, r.x + 0.5f * r.w, r.y + 0.5f * r.h, g.center);
    if (!projected) {
        if (!dragging) {
            return false; // カメラの背面にかかる (ドラッグ中は計算だけ続ける)
        }
    }
    for (int i = 0; i < 4; ++i) {
        g.edgeShown[i] = Dist(g.corner[i], g.corner[(i + 1) % 4]) >= kShortEdgePx;
    }
    g.valid = projected;
    // アンカーの三角: 親矩形の上のアンカー点。外向き = 親フレームの軸 (画面へ写した向き) で決める
    const uilayout::UIRect& pr = g.parent.rect;
    if (projected && hasParent && pr.w > 0.0f && pr.h > 0.0f) {
        const XMFLOAT2 amin = rtc ? rtc->anchorMin : XMFLOAT2{ 0.0f, 0.0f };
        const XMFLOAT2 amax = rtc ? rtc->anchorMax : XMFLOAT2{ 0.0f, 0.0f };
        const float fx[4] = { amin.x, amax.x, amax.x, amin.x };
        const float fy[4] = { amin.y, amin.y, amax.y, amax.y };
        ImVec2 origin;
        ImVec2 axisX;
        ImVec2 axisY;
        bool ok = RectPointToScreen(view, g.viewProj, g.parent, g.canvasScale, pr.x, pr.y, origin)
            && RectPointToScreen(view, g.viewProj, g.parent, g.canvasScale, pr.x + pr.w, pr.y, axisX)
            && RectPointToScreen(view, g.viewProj, g.parent, g.canvasScale, pr.x, pr.y + pr.h, axisY);
        const float lenX = ok ? Dist(origin, axisX) : 0.0f;
        const float lenY = ok ? Dist(origin, axisY) : 0.0f;
        ok = ok && lenX > 1e-3f && lenY > 1e-3f;
        for (int i = 0; ok && i < 4; ++i) {
            ok = RectPointToScreen(view, g.viewProj, g.parent, g.canvasScale, pr.x + fx[i] * pr.w, pr.y + fy[i] * pr.h,
                                   g.anchorApex[i]);
            const float sx = (i == 0 || i == 3) ? -1.0f : 1.0f;
            const float sy = (i < 2) ? -1.0f : 1.0f;
            g.anchorOutX[i] = ImVec2((axisX.x - origin.x) / lenX * sx, (axisX.y - origin.y) / lenX * sx);
            g.anchorOutY[i] = ImVec2((axisY.x - origin.x) / lenY * sy, (axisY.y - origin.y) / lenY * sy);
        }
        g.anchorShown = ok;
        g.anchorDraggable = ok && !g.locked && !g.sizeDriven[0] && !g.sizeDriven[1];
    }
    geo_ = g;
    geoFrame_ = ImGui::GetFrameCount();
    dottedPrimary_ = g.locked;


    // ---- 進行中の操作 ----
    const auto applyDrag = [&](Handle handle) {
        XMFLOAT2 m;
        if (!MouseToParentFrame(view, parentFrame_, canvasScale_, mouse, m)) {
            return;
        }
        if (uirectedit::IsAnchorHandle(handle)) {
            // Ctrl = スナップしない。Shift = 矩形の対応する辺も一緒に動かす
            const uirectedit::AnchorDrag d =
                uirectedit::DragAnchor(start_, handle, m, io.KeyShift, io.KeyCtrl ? nullptr : &anchorSnap_);
            anchorShown_ = d.shown;
            WriteRect(ctx, d.rt);
            return;
        }
        uirectedit::Modifiers mods;
        mods.shift = io.KeyShift;
        mods.alt = io.KeyAlt;
        mods.ctrl = io.KeyCtrl;
        mods.moveSnap = 1.0f; // 1 キャンバス単位 (ワールド用の snapTranslate は m 単位なので使わない)
        mods.rotateSnap = settings.snapRotateDeg > 0.0f ? settings.snapRotateDeg : 15.0f;
        WriteRect(ctx, uirectedit::DragApply(start_, handle, m, mods));
    };
    const auto cursorFor = [&](Handle handle) {
        if (uirectedit::IsResizeHandle(handle)) {
            ImGui::SetMouseCursor(ResizeCursor(g.center, ResizeHandleScreenPos(g, handle)));
        } else if (handle == Handle::Move) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        } else if (handle == Handle::Rotate || handle == Handle::Pivot || uirectedit::IsAnchorHandle(handle)) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
    };

    if (mode_ == Mode::Dragging) {
        hover_ = handle_;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            Commit(ctx, selection, undo);
            return false;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            Cancel(ctx, undo);
            return true;
        }
        applyDrag(handle_);
        cursorFor(handle_);
        return true;
    }
    if (mode_ == Mode::PendingMove) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            deferredClick_ = true; // 動かさずに離した = クリック。選択の処理に任せる
            mode_ = Mode::Idle;
            return false;
        }
        if (Dist(mouse, pressPx_) < kMoveStartPx) {
            return true;
        }
        BeginRecord(ctx, selection, undo);
        mode_ = Mode::Dragging;
        applyDrag(handle_);
        cursorFor(handle_);
        return true;
    }

    // ---- 何も掴んでいない: ハンドルへのホバーと押下 ----
    if (g.locked || !g.valid) {
        return false;
    }
    const bool inside = view.windowHovered && InsideImage(view, mouse);
    if (!inside) {
        return false;
    }
    Handle hit = Handle::None;
    // pivot (最優先) → アンカーの三角 → ハンドル (角 → 辺) → 回転の帯 → 矩形の中 (移動)
    if (Dist(mouse, g.pivot) <= kPivotHitPx) {
        hit = Handle::Pivot;
    }
    if (hit == Handle::None && g.anchorShown && g.anchorDraggable) {
        hit = HitAnchor(g, mouse); // 三角はハンドルの上に描くので、重なったときは三角を取る (見えている方が掴める)
    }
    const auto inSquare = [&](const ImVec2& c) {
        return std::fabs(mouse.x - c.x) <= kHandleHitHalfPx && std::fabs(mouse.y - c.y) <= kHandleHitHalfPx;
    };
    const bool cornerOk = g.canResize[0] && g.canResize[1];
    for (int i = 0; i < 4 && hit == Handle::None; ++i) {
        if (cornerOk && inSquare(g.corner[i])) {
            hit = kCornerHandles[i];
        }
    }
    for (int i = 0; i < 4 && hit == Handle::None; ++i) {
        const bool horizontalEdge = (i == 0 || i == 2); // 上・下の辺は縦に動かす
        if (g.edgeShown[i] && g.canResize[horizontalEdge ? 1 : 0] && inSquare(g.edgeMid[i])) {
            hit = kEdgeHandles[i];
        }
    }
    const bool insideQuad = InsideQuad(g.corner, mouse);
    if (hit == Handle::None && !insideQuad) {
        for (int i = 0; i < 4; ++i) {
            const float d = Dist(mouse, g.corner[i]);
            if (d >= kRotateInnerPx && d <= kRotateOuterPx) {
                hit = Handle::Rotate;
                break;
            }
        }
    }
    if (hit == Handle::None && insideQuad) {
        hit = Handle::Move;
    }
    hover_ = hit;
    if (hit != Handle::None) {
        cursorFor(hit);
    }
    // Alt + 押下: ハンドル (角・辺・pivot・回転の帯・アンカー) の上なら Rect Tool が掴む (Alt = 対称リサイズ)。
    // 矩形の中 (移動) は Alt オービットのまま
    if (hit == Handle::None || (io.KeyAlt && hit == Handle::Move) || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        return false;
    }
    if (hit == Handle::Move && io.KeyCtrl) {
        return false; // Ctrl + クリックは選択の加減
    }
    if (!PrepareStart(ctx, view, hit, selection.primary)) {
        return false;
    }
    fileId_ = selection.primary;
    handle_ = hit;
    pressPx_ = mouse;
    addedRectTransform_ = false;
    if (uirectedit::IsAnchorHandle(hit)) {
        BuildAnchorSnap(ctx, view, selection.primary);
    }
    if (hit == Handle::Move) {
        mode_ = Mode::PendingMove;
    } else {
        BeginRecord(ctx, selection, undo);
        mode_ = Mode::Dragging;
    }
    return true;
}

// 押下時の状態を geo_ (Update が直前に求めた見た目) とマウスから固める。以後のドラッグはこの snapshot から計算し直す
bool UiRectTool::PrepareStart(EngineContext& ctx, const View& view, Handle handle, uint64_t fileId)
{
    World& world = ctx.scene->GetWorld();
    const GameObject go = ctx.scene->FindByFileId(fileId);
    if (!go) {
        return false;
    }
    const auto* rtc = world.GetComponent<RectTransformComponent>(go.Id());
    start_ = uirectedit::DragStart{};
    start_.rt = rtc ? *rtc : RectTransformComponent{}; // RectTransform 無しは Resolve と同じ既定値
    start_.rect = geo_.res.rect;
    start_.parentRect = geo_.parent.rect;
    start_.distScale = (geo_.res.scale > 0.0f) ? geo_.res.scale : 1.0f;
    start_.sizeDriven[0] = geo_.sizeDriven[0];
    start_.sizeDriven[1] = geo_.sizeDriven[1];
    parentFrame_ = geo_.parent;
    canvasScale_ = geo_.canvasScale;
    XMFLOAT2 m;
    if (!MouseToParentFrame(view, parentFrame_, canvasScale_, ImGui::GetIO().MousePos, m)) {
        return false;
    }
    start_.press = m;
    const XMFLOAT2 hp = uirectedit::IsAnchorHandle(handle) ? uirectedit::AnchorPosition(start_, handle)
                                                             : uirectedit::HandlePosition(start_, handle);
    start_.grab = { hp.x - m.x, hp.y - m.y };
    return true;
}

void UiRectTool::BuildAnchorSnap(EngineContext& ctx, const View& view, uint64_t fileId)
{
    anchorSnap_ = uirectedit::AnchorSnap{};
    anchorSnap_.xs = { 0.0f, 0.5f, 1.0f };
    anchorSnap_.ys = { 0.0f, 0.5f, 1.0f };
    const uilayout::UIRect& P = start_.parentRect;
    const uilayout::UIRect& r = start_.rect;
    if (!(P.w > 0.0f) || !(P.h > 0.0f)) {
        return;
    }
    // 自分の矩形の辺 (に相当するアンカー値)
    anchorSnap_.xs.push_back((r.x - P.x) / P.w);
    anchorSnap_.xs.push_back((r.x + r.w - P.x) / P.w);
    anchorSnap_.ys.push_back((r.y - P.y) / P.h);
    anchorSnap_.ys.push_back((r.y + r.h - P.y) / P.h);
    // 兄弟 (同じ親の RectTransform) のアンカー値
    World& world = ctx.scene->GetWorld();
    const GameObject self = ctx.scene->FindByFileId(fileId);
    if (self) {
        const EntityID parent = world.GetParent(self.Id());
        const ComponentTypeId req[] = { RectTransformComponent::sTypeId };
        world.ForEachArchetype(req, [&](Archetype& arch) {
            for (uint32_t row = 0; row < arch.Count(); ++row) {
                const EntityID other = arch.EntityAt(row);
                if (other == self.Id() || world.GetParent(other) != parent) {
                    continue;
                }
                const auto* rt = world.GetComponent<RectTransformComponent>(other);
                if (rt == nullptr) {
                    continue;
                }
                anchorSnap_.xs.push_back(rt->anchorMin.x);
                anchorSnap_.xs.push_back(rt->anchorMax.x);
                anchorSnap_.ys.push_back(rt->anchorMin.y);
                anchorSnap_.ys.push_back(rt->anchorMax.y);
            }
        });
    }
    // 画面 px の吸着距離を、親矩形に対する比へ直す (親矩形の画面上の幅・高さで割る)
    ImVec2 origin;
    ImVec2 right;
    ImVec2 down;
    if (RectPointToScreen(view, geo_.viewProj, geo_.parent, canvasScale_, P.x, P.y, origin)
        && RectPointToScreen(view, geo_.viewProj, geo_.parent, canvasScale_, P.x + P.w, P.y, right)
        && RectPointToScreen(view, geo_.viewProj, geo_.parent, canvasScale_, P.x, P.y + P.h, down)) {
        anchorSnap_.tolX = kAnchorSnapPx / std::max(1.0f, Dist(origin, right));
        anchorSnap_.tolY = kAnchorSnapPx / std::max(1.0f, Dist(origin, down));
    }
}

void UiRectTool::BeginRecord(EngineContext& ctx, Selection& selection, UndoStack& undo)
{
    undo.BeginRecord("Rect Tool", selection);
    undo.CaptureBefore(*ctx.scene, fileId_);
}

void UiRectTool::WriteRect(EngineContext& ctx, const RectTransformComponent& value)
{
    World& world = ctx.scene->GetWorld();
    const GameObject go = ctx.scene->FindByFileId(fileId_);
    if (!go) {
        return;
    }
    auto* rt = world.GetComponent<RectTransformComponent>(go.Id());
    if (rt == nullptr) {
        if (SameRect(value, start_.rt)) {
            return; // まだ何も変わっていない (RectTransform 無しの要素は最初の変化で足す)
        }
        world.AddComponent<RectTransformComponent>(go.Id());
        world.ApplyStructuralChanges();
        rt = world.GetComponent<RectTransformComponent>(go.Id());
        addedRectTransform_ = true;
        if (rt == nullptr) {
            return;
        }
    }
    *rt = value;
}

void UiRectTool::Commit(EngineContext& ctx, Selection& selection, UndoStack& undo)
{
    undo.CaptureAfter(*ctx.scene, fileId_);
    undo.EndRecord(selection);
    mode_ = Mode::Idle;
    handle_ = Handle::None;
    fileId_ = 0;
}

void UiRectTool::Cancel(EngineContext& ctx, UndoStack& undo)
{
    World& world = ctx.scene->GetWorld();
    if (const GameObject go = ctx.scene->FindByFileId(fileId_)) {
        if (addedRectTransform_) {
            world.RemoveComponent<RectTransformComponent>(go.Id());
            world.ApplyStructuralChanges();
        } else if (auto* rt = world.GetComponent<RectTransformComponent>(go.Id())) {
            *rt = start_.rt;
        }
    }
    undo.CancelRecord();
    mode_ = Mode::Idle;
    handle_ = Handle::None;
    fileId_ = 0;
    addedRectTransform_ = false;
}

void UiRectTool::Finish(EngineContext& ctx, Selection& selection, UndoStack& undo)
{
    if (mode_ == Mode::Dragging) {
        Commit(ctx, selection, undo);
    }
    mode_ = Mode::Idle;
}

void UiRectTool::Draw(const View& view)
{
    if (geoFrame_ != ImGui::GetFrameCount() || !geo_.valid) {
        return;
    }
    const Geometry& g = geo_;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // アンカーの三角 (白塗り・暗い縁)。駆動される要素は薄く描くだけ。ドラッグ中はアンカー値を三角の近くへ出す
    const auto drawAnchors = [&]() {
        if (!g.anchorShown) {
            return;
        }
        const uint8_t alpha = g.anchorDraggable ? 255 : 110;
        const auto withAlpha = [&](ImU32 c) { return (c & 0x00FFFFFFu) | (static_cast<ImU32>(alpha) << IM_COL32_A_SHIFT); };
        const int grabbed = uirectedit::IsAnchorHandle(hover_) ? AnchorIndex(hover_) : -1;
        for (int i = 0; i < 4; ++i) {
            ImVec2 t[3];
            AnchorTriangle(g, i, t);
            const bool hot = (grabbed == i) || hover_ == Handle::AnchorAll; // 中心を掴めるときは 4 つとも強調
            dl->AddTriangleFilled(t[0], t[1], t[2], hot ? withAlpha(kHandleFillHot) : withAlpha(kAnchorFill));
            dl->AddTriangle(t[0], t[1], t[2], withAlpha(kAnchorEdge), 1.5f);
        }
        if (mode_ == Mode::Dragging && uirectedit::IsAnchorHandle(handle_)) {
            char label[48];
            std::snprintf(label, sizeof(label), "x %.2f / y %.2f", anchorShown_.x, anchorShown_.y);
            const ImVec2 at(g.anchorApex[AnchorIndex(handle_)].x + 16.0f, g.anchorApex[AnchorIndex(handle_)].y + 16.0f);
            const ImVec2 size = ImGui::CalcTextSize(label);
            dl->AddRectFilled(ImVec2(at.x - 4.0f, at.y - 2.0f), ImVec2(at.x + size.x + 4.0f, at.y + size.y + 2.0f),
                              IM_COL32(20, 20, 24, 220), 3.0f);
            dl->AddText(at, IM_COL32(255, 255, 255, 255), label);
        }
    };
    if (g.locked) {
        // 駆動されている / Canvas: ハンドルは出さず、枠を点線にして理由をツールチップで伝える
        DrawDashedQuad(dl, g.corner, kFrameColor, kDashThicknessPx);
        if (view.windowHovered && mode_ == Mode::Idle && InsideImage(view, ImGui::GetIO().MousePos)
            && InsideQuad(g.corner, ImGui::GetIO().MousePos)) {
            ImGui::SetTooltip("%s", Tr(StrId::SceneView_UiRectDriven));
        }
        drawAnchors();
        return;
    }
    const auto drawSquare = [&](const ImVec2& c, bool hot) {
        const float h = kHandleSizePx * 0.5f;
        const ImVec2 lo(c.x - h, c.y - h);
        const ImVec2 hi(c.x + h, c.y + h);
        dl->AddRectFilled(lo, hi, hot ? kHandleFillHot : kHandleFill);
        dl->AddRect(lo, hi, kHandleEdge, 0.0f, 1.5f);
    };
    if (g.canResize[0] && g.canResize[1]) {
        for (int i = 0; i < 4; ++i) {
            drawSquare(g.corner[i], hover_ == kCornerHandles[i]);
        }
    }
    for (int i = 0; i < 4; ++i) {
        const bool horizontalEdge = (i == 0 || i == 2);
        if (g.edgeShown[i] && g.canResize[horizontalEdge ? 1 : 0]) {
            drawSquare(g.edgeMid[i], hover_ == kEdgeHandles[i]);
        }
    }
    // pivot: 白の縁取りの上に青い輪 (どの背景でも見える)
    dl->AddCircle(g.pivot, kPivotRadiusPx, IM_COL32(255, 255, 255, 255), 24, 4.0f);
    dl->AddCircle(g.pivot, kPivotRadiusPx, hover_ == Handle::Pivot ? kHandleFillHot : kHandleEdge, 24, 2.0f);
    drawAnchors();
    // 回転の帯の上 / 回転中: カーソルの横に弧を出す (ImGui に回転用のカーソルが無いので代わりの目印)
    if (hover_ == Handle::Rotate) {
        const ImVec2 m = ImGui::GetIO().MousePos;
        const ImVec2 at(m.x + 14.0f, m.y + 14.0f);
        dl->PathArcTo(at, 7.0f, -0.4f, 4.2f, 16);
        dl->PathStroke(IM_COL32(0, 0, 0, 255), 4.0f);
        dl->PathArcTo(at, 7.0f, -0.4f, 4.2f, 16);
        dl->PathStroke(IM_COL32(255, 255, 255, 255), 2.0f);
    }
}

} // namespace mye
