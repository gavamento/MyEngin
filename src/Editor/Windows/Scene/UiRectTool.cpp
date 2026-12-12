//====================================================================================
//                          UiRectTool.cpp
//  MyEngin/ 秋田蓮音                                                       12/13/2026
//                                          シーンビューの UI 板の上の Rect Tool (移動・リサイズ・回転・pivot)
//====================================================================================
#include "Editor/Windows/Scene/UiRectTool.h"

#include <algorithm>
#include <cmath>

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

constexpr float kNearW = 0.1f;               // これ以下のクリップ w (カメラの背面・直近) は投影しない
constexpr float kHandleSizePx = 8.0f;        // ハンドルの四角 (一辺、画面 px。ズームに依らない)
constexpr float kHandleHitHalfPx = 7.0f;     // ハンドルの当たり (中心からの Chebyshev 距離)
constexpr float kPivotRadiusPx = 6.0f;       // pivot の輪の半径
constexpr float kPivotHitPx = 9.0f;
constexpr float kRotateInnerPx = 8.0f;       // 回転の帯 = 角から画面上 8〜20 px の外側
constexpr float kRotateOuterPx = 20.0f;
constexpr float kMoveStartPx = 4.0f;         // 矩形の中を押してから、これだけ動いたら移動を始める (それまではクリック)
constexpr float kShortEdgePx = 24.0f;        // これより短い辺の中点にはハンドルを出さない
constexpr float kDashOnPx = 6.0f;
constexpr float kDashOffPx = 4.0f;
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

// ワールド → 画面 px。カメラの背面は false
bool Project(const XMFLOAT4X4& viewProj, const ImVec2& imgPos, const ImVec2& size, const XMFLOAT3& p, ImVec2& out)
{
    const XMVECTOR clip = XMVector4Transform(XMVectorSet(p.x, p.y, p.z, 1.0f), XMLoadFloat4x4(&viewProj));
    const float w = XMVectorGetW(clip);
    if (!(w > kNearW)) {
        return false;
    }
    out = ImVec2(imgPos.x + (XMVectorGetX(clip) / w * 0.5f + 0.5f) * size.x,
                 imgPos.y + (0.5f - XMVectorGetY(clip) / w * 0.5f) * size.y);
    return true;
}

// 主選択の矩形フレームの点 (要素のキャンバス単位) → 画面 px
bool RectPointToScreen(const UiRectTool::View& v, const XMFLOAT4X4& viewProj, const uilayout::UIResolved& res, float k,
                       float x, float y, ImVec2& out)
{
    float cx = x;
    float cy = y;
    if (res.hasXform) {
        uilayout::XformPoint(res.xform, x, y, cx, cy);
    }
    const XMFLOAT3 world = uiboard::CanvasToWorld(cx * k, cy * k, v.canvasH);
    return Project(viewProj, v.imgPos, v.size, world, out);
}

// マウス (画面 px) → 板 (z = 0) の上の既定キャンバス座標。レイが板と平行 / 背後なら false
bool MouseToBoardCanvas(const UiRectTool::View& v, const ImVec2& mouse, float& outCx, float& outCy)
{
    if (v.size.x <= 0.0f || v.size.y <= 0.0f) {
        return false;
    }
    const float ndcX = ((mouse.x - v.imgPos.x) / v.size.x) * 2.0f - 1.0f;
    const float ndcY = 1.0f - ((mouse.y - v.imgPos.y) / v.size.y) * 2.0f;
    const XMMATRIX viewProj = XMMatrixMultiply(XMLoadFloat4x4(&v.viewMatrix), XMLoadFloat4x4(&v.projMatrix));
    XMVECTOR det;
    const XMMATRIX inv = XMMatrixInverse(&det, viewProj);
    if (XMVectorGetX(det) == 0.0f) {
        return false;
    }
    XMFLOAT3 ro;
    XMFLOAT3 rd;
    const XMVECTOR nearP = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), inv);
    const XMVECTOR farP = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), inv);
    XMStoreFloat3(&ro, nearP);
    XMStoreFloat3(&rd, XMVector3Normalize(XMVectorSubtract(farP, nearP)));
    if (std::fabs(rd.z) < 1e-6f) {
        return false;
    }
    const float t = -ro.z / rd.z;
    if (!(t > 0.0f)) {
        return false;
    }
    uiboard::WorldToCanvas(ro.x + rd.x * t, ro.y + rd.y * t, v.canvasH, outCx, outCy);
    return true;
}

// マウス → 要素の親フレーム (要素のキャンバス単位、親の回転を戻した座標)
bool MouseToParentFrame(const UiRectTool::View& v, const uilayout::UIResolved& parentFrame, float k, const ImVec2& mouse,
                        XMFLOAT2& out)
{
    float cx = 0.0f;
    float cy = 0.0f;
    if (!MouseToBoardCanvas(v, mouse, cx, cy) || !(k > 0.0f)) {
        return false;
    }
    cx /= k;
    cy /= k;
    if (parentFrame.hasXform) {
        uilayout::UIXform inv;
        if (!uilayout::InvertXform(parentFrame.xform, inv)) {
            return false;
        }
        uilayout::XformPoint(inv, cx, cy, cx, cy);
    }
    out = { cx, cy };
    return true;
}

// 凸四角形 (画面 px) の内側か
bool InsideQuad(const ImVec2 q[4], const ImVec2& p)
{
    bool pos = false;
    bool neg = false;
    for (int i = 0; i < 4; ++i) {
        const ImVec2& a = q[i];
        const ImVec2& b = q[(i + 1) % 4];
        const float cross = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
        pos = pos || cross > 0.0f;
        neg = neg || cross < 0.0f;
    }
    return !(pos && neg);
}

float Dist(const ImVec2& a, const ImVec2& b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

bool InsideImage(const UiRectTool::View& v, const ImVec2& p)
{
    return p.x >= v.imgPos.x && p.y >= v.imgPos.y && p.x < v.imgPos.x + v.size.x && p.y < v.imgPos.y + v.size.y;
}

// リサイズのハンドルに対応するカーソル。中心から見た向きで決める (回転した矩形でも向きが合う)
ImGuiMouseCursor ResizeCursor(const ImVec2& center, const ImVec2& at)
{
    const float dx = std::fabs(at.x - center.x);
    const float dy = std::fabs(at.y - center.y);
    if (dx > 2.0f * dy) {
        return ImGuiMouseCursor_ResizeEW;
    }
    if (dy > 2.0f * dx) {
        return ImGuiMouseCursor_ResizeNS;
    }
    return ((at.x - center.x) * (at.y - center.y) > 0.0f) ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW;
}

void DrawDashedLine(ImDrawList* dl, const ImVec2& a, const ImVec2& b, ImU32 color, float thickness)
{
    const float len = Dist(a, b);
    if (len < 1e-3f) {
        return;
    }
    const ImVec2 dir((b.x - a.x) / len, (b.y - a.y) / len);
    for (float t = 0.0f; t < len; t += kDashOnPx + kDashOffPx) {
        const float t1 = std::min(len, t + kDashOnPx);
        dl->AddLine(ImVec2(a.x + dir.x * t, a.y + dir.y * t), ImVec2(a.x + dir.x * t1, a.y + dir.y * t1), color, thickness);
    }
}

// 8 つのハンドルの並び (Geometry の corner[i] / edgeMid[i] の添字と対応)。左上から時計回り
constexpr Handle kCornerHandles[4] = { Handle::TL, Handle::TR, Handle::BR, Handle::BL };
constexpr Handle kEdgeHandles[4] = { Handle::T, Handle::R, Handle::B, Handle::L };

// リサイズのハンドルの画面位置 (角は corner、辺は edgeMid)
ImVec2 ResizeHandleScreenPos(const UiRectTool::Geometry& g, Handle handle)
{
    for (int i = 0; i < 4; ++i) {
        if (kCornerHandles[i] == handle) {
            return g.corner[i];
        }
        if (kEdgeHandles[i] == handle) {
            return g.edgeMid[i];
        }
    }
    return g.center;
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
    geo_ = g;
    geoFrame_ = ImGui::GetFrameCount();
    dottedPrimary_ = g.locked;

    // ---- 進行中の操作 ----
    const auto applyDrag = [&](Handle handle) {
        XMFLOAT2 m;
        if (!MouseToParentFrame(view, parentFrame_, canvasScale_, mouse, m)) {
            return;
        }
        uirectedit::Modifiers mods;
        mods.shift = io.KeyShift;
        mods.alt = io.KeyAlt;
        mods.ctrl = io.KeyCtrl;
        mods.moveSnap = settings.snapTranslate > 0.0f ? settings.snapTranslate : 1.0f;
        mods.rotateSnap = settings.snapRotateDeg > 0.0f ? settings.snapRotateDeg : 15.0f;
        WriteRect(ctx, uirectedit::DragApply(start_, handle, m, mods));
    };
    const auto cursorFor = [&](Handle handle) {
        if (uirectedit::IsResizeHandle(handle)) {
            ImGui::SetMouseCursor(ResizeCursor(g.center, ResizeHandleScreenPos(g, handle)));
        } else if (handle == Handle::Move) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        } else if (handle == Handle::Rotate || handle == Handle::Pivot) {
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
    // pivot (最優先) → ハンドル (角 → 辺) → 回転の帯 → 矩形の中 (移動)
    if (Dist(mouse, g.pivot) <= kPivotHitPx) {
        hit = Handle::Pivot;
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
    if (hit == Handle::None || io.KeyAlt || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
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
    const XMFLOAT2 hp = uirectedit::HandlePosition(start_, handle);
    start_.grab = { hp.x - m.x, hp.y - m.y };
    return true;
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
    if (g.locked) {
        // 駆動されている / Canvas: ハンドルは出さず、枠を点線にして理由をツールチップで伝える
        for (int i = 0; i < 4; ++i) {
            DrawDashedLine(dl, g.corner[i], g.corner[(i + 1) % 4], kFrameColor, 2.0f);
        }
        if (view.windowHovered && mode_ == Mode::Idle && InsideImage(view, ImGui::GetIO().MousePos)
            && InsideQuad(g.corner, ImGui::GetIO().MousePos)) {
            ImGui::SetTooltip("%s", Tr(StrId::SceneView_UiRectDriven));
        }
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
