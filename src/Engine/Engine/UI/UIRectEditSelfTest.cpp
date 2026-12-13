//====================================================================================
//                          UIRectEditSelfTest.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          Rect Tool の逆算 (RectToTransform) とドラッグ計算 (M111c) のヘッドレス回帰テスト
//====================================================================================
#include "Engine/Engine/UI/UISelfTest.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/ComponentRegistry.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/UI/UILayout.h"
#include "Engine/Engine/UI/UIRectEdit.h"

namespace mye {
namespace {

using DirectX::XMFLOAT2;
using uilayout::UIRect;
using uilayout::UIResolved;
using uirectedit::DragStart;
using uirectedit::Handle;
using uirectedit::Modifiers;

constexpr int kScreenW = 1920;
constexpr int kScreenH = 1080;

bool Near(float a, float b, float tol = 1e-2f)
{
    return std::fabs(a - b) <= tol;
}
bool NearPt(XMFLOAT2 a, XMFLOAT2 b, float tol = 1e-2f)
{
    return Near(a.x, b.x, tol) && Near(a.y, b.y, tol);
}

// 矩形フレームの点 → キャンバス (Resolve の xform を通す)
XMFLOAT2 ToCanvas(const UIResolved& res, float x, float y)
{
    float ox = x;
    float oy = y;
    if (res.hasXform) {
        uilayout::XformPoint(res.xform, x, y, ox, oy);
    }
    return { ox, oy };
}
// 矩形の (u, v) 位置 (0..1) のキャンバス座標
XMFLOAT2 RectPointCanvas(const UIResolved& res, float u, float v)
{
    return ToCanvas(res, res.rect.x + u * res.rect.w, res.rect.y + v * res.rect.h);
}
// キャンバス座標 → 親フレーム (親の xform の逆)
XMFLOAT2 ToParentFrame(const UIResolved& parentFrame, XMFLOAT2 c)
{
    if (!parentFrame.hasXform) {
        return c;
    }
    uilayout::UIXform inv;
    if (!uilayout::InvertXform(parentFrame.xform, inv)) {
        return c;
    }
    float ox = 0.0f;
    float oy = 0.0f;
    uilayout::XformPoint(inv, c.x, c.y, ox, oy);
    return { ox, oy };
}

EntityID AddNode(World& w, const char* name, XMFLOAT2 amin, XMFLOAT2 amax, XMFLOAT2 pivot, XMFLOAT2 pos, XMFLOAT2 size,
                 float rotation = 0.0f)
{
    const EntityID e = w.CreateEntity(name);
    auto* rt = w.AddComponent<RectTransformComponent>(e);
    rt->anchorMin = amin;
    rt->anchorMax = amax;
    rt->pivot = pivot;
    rt->anchoredPosition = pos;
    rt->sizeDelta = size;
    rt->rotation = rotation;
    w.AddComponent<UIElementComponent>(e);
    return e;
}

// 押下時の状態を Resolve から作る。pressCanvas = 押したキャンバス座標、handle = 掴んだハンドル
bool MakeStart(World& w, EntityID e, Handle handle, XMFLOAT2 pressCanvas, DragStart& out, UIResolved& parentFrame)
{
    const UIResolved res = uilayout::Resolve(w, e, kScreenW, kScreenH, nullptr);
    if (!res.visible || !uilayout::ResolveParentFrame(w, e, kScreenW, kScreenH, nullptr, nullptr, parentFrame)) {
        return false;
    }
    out = DragStart{};
    out.rt = *w.GetComponent<RectTransformComponent>(e);
    out.rect = res.rect;
    out.parentRect = parentFrame.rect;
    out.distScale = parentFrame.scale;
    out.press = ToParentFrame(parentFrame, pressCanvas);
    const XMFLOAT2 hp = uirectedit::HandlePosition(out, handle);
    out.grab = { hp.x - out.press.x, hp.y - out.press.y };
    return true;
}

} // namespace

bool RunUIRectEditSelfTest()
{
    MYE_LOG_INFO("==== UI rect edit self test (M111c) ====");
    int failCount = 0;
    auto check = [&](bool cond, const char* what) {
        if (cond) {
            MYE_LOG_INFO("  PASS: %s", what);
        } else {
            MYE_LOG_ERROR("  FAIL: %s", what);
            ++failCount;
        }
    };
    RegisterBuiltinComponents();

    // (1) RectToTransform は RectFromTransform の逆: 9 アンカー + 伸縮 4 種 × pivot 5 × 距離スケール 2 種
    {
        struct Anchor {
            XMFLOAT2 mn, mx;
        };
        std::vector<Anchor> anchors;
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                float ax = 0.0f;
                float ay = 0.0f;
                uilayout::AnchorPreset(row * 3 + col, ax, ay);
                anchors.push_back({ { ax, ay }, { ax, ay } });
            }
        }
        anchors.push_back({ { 0.0f, 0.5f }, { 1.0f, 0.5f } });     // 横伸縮
        anchors.push_back({ { 0.5f, 0.0f }, { 0.5f, 1.0f } });     // 縦伸縮
        anchors.push_back({ { 0.0f, 0.0f }, { 1.0f, 1.0f } });     // 全面
        anchors.push_back({ { 0.25f, 0.1f }, { 0.75f, 0.6f } });   // 中途半端な伸縮
        const XMFLOAT2 pivots[5] = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f }, { 0.25f, 0.75f }, { 1.0f, 0.0f } };
        const float scales[2] = { 1.0f, 0.5f };
        const UIRect parent = { 100.0f, 50.0f, 800.0f, 600.0f };
        bool roundTrip = true;
        float worst = 0.0f;
        for (const Anchor& a : anchors) {
            for (const XMFLOAT2& pv : pivots) {
                for (const float s : scales) {
                    RectTransformComponent rt;
                    rt.anchorMin = a.mn;
                    rt.anchorMax = a.mx;
                    rt.pivot = pv;
                    rt.anchoredPosition = { 37.3f, -12.7f };
                    rt.sizeDelta = { 121.3f, 63.9f };
                    const UIRect r = uilayout::RectFromTransform(rt, parent, s);
                    const uilayout::RectSolve back = uilayout::RectToTransform(r, parent, a.mn, a.mx, pv, s);
                    const float err = std::max({ std::fabs(back.anchoredPosition.x - rt.anchoredPosition.x),
                                                 std::fabs(back.anchoredPosition.y - rt.anchoredPosition.y),
                                                 std::fabs(back.sizeDelta.x - rt.sizeDelta.x),
                                                 std::fabs(back.sizeDelta.y - rt.sizeDelta.y) });
                    worst = std::max(worst, err);
                    roundTrip = roundTrip && err < 1e-3f;
                }
            }
        }
        check(roundTrip, "rect edit: RectToTransform inverts RectFromTransform (13 anchors x 5 pivots x 2 scales, 1e-3)");
        MYE_LOG_INFO("    worst round-trip error = %g", worst);
        // 距離スケール <= 0 は 1 扱い (0 割りしない)
        const uilayout::RectSolve zeroScale = uilayout::RectToTransform({ 10, 20, 30, 40 }, parent, { 0, 0 }, { 0, 0 }, { 0, 0 }, 0.0f);
        check(std::isfinite(zeroScale.sizeDelta.x) && Near(zeroScale.sizeDelta.x, 30.0f) && Near(zeroScale.anchoredPosition.x, -90.0f),
              "rect edit: a non-positive distance scale is treated as 1");
    }

    // 親 (回転 20 度の 1000x700 パネル) の下に子を置く世界。子は中央アンカー・pivot 0.5・回転なし
    World w;
    const EntityID panel = AddNode(w, "panel", { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.0f, 0.0f }, { 1000.0f, 700.0f }, 20.0f);
    const EntityID child = AddNode(w, "child", { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 30.0f, -10.0f }, { 300.0f, 120.0f });
    const EntityID spun = AddNode(w, "spun", { 0.0f, 0.0f }, { 0.0f, 0.0f }, { 0.25f, 0.75f }, { 200.0f, 300.0f }, { 400.0f, 160.0f }, 30.0f);
    const EntityID flat = AddNode(w, "flat", { 0.0f, 0.0f }, { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 500.0f, 400.0f }, { 300.0f, 120.0f });
    w.SetParent(child, panel);
    w.ApplyStructuralChanges();
    const Modifiers none;

    // (2) 親フレームの基準: 親の下 = 親の未回転矩形 + 親の xform。親の無い要素 = 画面
    {
        UIResolved pf;
        const bool gotChild = uilayout::ResolveParentFrame(w, child, kScreenW, kScreenH, nullptr, nullptr, pf);
        const UIResolved panelRes = uilayout::Resolve(w, panel, kScreenW, kScreenH, nullptr);
        const bool childOk = gotChild && Near(pf.rect.w, 1000.0f) && Near(pf.rect.h, 700.0f) && pf.hasXform
            && Near(pf.xform.a, panelRes.xform.a) && Near(pf.xform.tx, panelRes.xform.tx);
        UIResolved pf2;
        const bool gotFlat = uilayout::ResolveParentFrame(w, flat, kScreenW, kScreenH, nullptr, nullptr, pf2);
        check(childOk && gotFlat && Near(pf2.rect.w, 1920.0f) && Near(pf2.rect.h, 1080.0f) && !pf2.hasXform,
              "rect edit: the parent frame is the parent's rect + xform (or the screen for a root node)");
    }

    // (3) 移動: 親が回転していても、マウスの移動量が親フレームの差分になる (Resolve した矩形が画面上でマウスの分だけ動く)
    {
        DragStart s;
        UIResolved pf;
        const UIResolved before = uilayout::Resolve(w, child, kScreenW, kScreenH, nullptr);
        const XMFLOAT2 press = RectPointCanvas(before, 0.5f, 0.5f);
        const XMFLOAT2 mouse = { press.x + 40.0f, press.y - 25.0f };
        const bool ok = MakeStart(w, child, Handle::Move, press, s, pf);
        const RectTransformComponent moved = uirectedit::DragMove(s, ToParentFrame(pf, mouse), none);
        const RectTransformComponent saved = *w.GetComponent<RectTransformComponent>(child);
        *w.GetComponent<RectTransformComponent>(child) = moved;
        const UIResolved after = uilayout::Resolve(w, child, kScreenW, kScreenH, nullptr);
        *w.GetComponent<RectTransformComponent>(child) = saved;
        check(ok && NearPt(RectPointCanvas(after, 0.5f, 0.5f), mouse),
              "rect edit: move under a rotated parent puts the node center under the mouse");
        Modifiers snap;
        snap.ctrl = true;
        snap.moveSnap = 8.0f;
        const RectTransformComponent snapped = uirectedit::DragMove(s, ToParentFrame(pf, mouse), snap);
        check(std::fmod(snapped.anchoredPosition.x, 8.0f) == 0.0f && std::fmod(snapped.anchoredPosition.y, 8.0f) == 0.0f,
              "rect edit: Ctrl snaps the moved anchoredPosition to the step");
    }

    // (4) リサイズ (回転 0): 角・辺で動かす辺だけ変わり、反対側は動かない
    {
        DragStart s;
        UIResolved pf;
        const UIResolved before = uilayout::Resolve(w, flat, kScreenW, kScreenH, nullptr);
        // 右下の角 (BR) を (+60, +30) 引く
        const XMFLOAT2 br = RectPointCanvas(before, 1.0f, 1.0f);
        MakeStart(w, flat, Handle::BR, br, s, pf);
        const RectTransformComponent r = uirectedit::DragResize(s, Handle::BR, { br.x + 60.0f, br.y + 30.0f }, none);
        check(Near(r.sizeDelta.x, 360.0f) && Near(r.sizeDelta.y, 150.0f),
              "rect edit: dragging the bottom-right corner grows width and height by the mouse delta");
        // 左辺 (L) を左へ 50: 右辺は動かず幅だけ +50、高さは不変
        const XMFLOAT2 lm = RectPointCanvas(before, 0.0f, 0.5f);
        MakeStart(w, flat, Handle::L, lm, s, pf);
        const RectTransformComponent l = uirectedit::DragResize(s, Handle::L, { lm.x - 50.0f, lm.y + 77.0f }, none);
        const RectTransformComponent savedFlat = *w.GetComponent<RectTransformComponent>(flat);
        *w.GetComponent<RectTransformComponent>(flat) = l;
        const UIResolved afterL = uilayout::Resolve(w, flat, kScreenW, kScreenH, nullptr);
        *w.GetComponent<RectTransformComponent>(flat) = savedFlat;
        check(Near(l.sizeDelta.x, 350.0f) && l.sizeDelta.y == 120.0f && NearPt(RectPointCanvas(afterL, 1.0f, 0.5f), RectPointCanvas(before, 1.0f, 0.5f)),
              "rect edit: dragging the left edge moves only that edge (the right edge and the height stay)");
        // 幅は 0 で止まる (反対側へ越えても負にならない)
        const RectTransformComponent crushed = uirectedit::DragResize(s, Handle::L, { lm.x + 900.0f, lm.y }, none);
        check(crushed.sizeDelta.x == 0.0f, "rect edit: the width stops at 0 when the edge is dragged past the opposite side");
        // 駆動される軸は sizeDelta を書かない
        DragStart driven = s;
        driven.sizeDriven[0] = true;
        const RectTransformComponent kept = uirectedit::DragResize(driven, Handle::L, { lm.x - 50.0f, lm.y }, none);
        check(kept.sizeDelta.x == driven.rt.sizeDelta.x, "rect edit: a driven axis keeps the stored sizeDelta");
    }

    // (5) Shift (縦横比) と Alt (pivot 固定・両側対称)
    {
        DragStart s;
        UIResolved pf;
        const UIResolved before = uilayout::Resolve(w, flat, kScreenW, kScreenH, nullptr);
        const XMFLOAT2 br = RectPointCanvas(before, 1.0f, 1.0f);
        MakeStart(w, flat, Handle::BR, br, s, pf);
        Modifiers shift;
        shift.shift = true;
        const RectTransformComponent r = uirectedit::DragResize(s, Handle::BR, { br.x + 150.0f, br.y + 10.0f }, shift);
        check(Near(r.sizeDelta.x / r.sizeDelta.y, 300.0f / 120.0f, 1e-3f) && Near(r.sizeDelta.x, 450.0f),
              "rect edit: Shift on a corner keeps the pressed aspect ratio (follows the larger change)");
        Modifiers alt;
        alt.alt = true;
        const XMFLOAT2 rm = RectPointCanvas(before, 1.0f, 0.5f);
        MakeStart(w, flat, Handle::R, rm, s, pf);
        const RectTransformComponent a = uirectedit::DragResize(s, Handle::R, { rm.x + 40.0f, rm.y }, alt);
        const RectTransformComponent savedFlat = *w.GetComponent<RectTransformComponent>(flat);
        *w.GetComponent<RectTransformComponent>(flat) = a;
        const UIResolved afterA = uilayout::Resolve(w, flat, kScreenW, kScreenH, nullptr);
        *w.GetComponent<RectTransformComponent>(flat) = savedFlat;
        check(Near(a.sizeDelta.x, 380.0f) && NearPt(RectPointCanvas(afterA, 0.5f, 0.5f), RectPointCanvas(before, 0.5f, 0.5f)),
              "rect edit: Alt resizes symmetrically around the pivot (center stays, width +2x)");
    }

    // (6) 回転している要素 (30 度、pivot が中心でない) のリサイズ: 反対側の辺は画面上で動かず、掴んだ辺はマウスの
    //     回転軸方向の成分だけ動く。垂直成分は無視される
    {
        DragStart s;
        UIResolved pf;
        const UIResolved before = uilayout::Resolve(w, spun, kScreenW, kScreenH, nullptr);
        const float c30 = std::cos(30.0f * 3.14159265f / 180.0f);
        const float s30 = std::sin(30.0f * 3.14159265f / 180.0f);
        const XMFLOAT2 axis = { c30, s30 };
        const XMFLOAT2 perp = { -s30, c30 };
        const XMFLOAT2 rm = RectPointCanvas(before, 1.0f, 0.5f);
        MakeStart(w, spun, Handle::R, rm, s, pf);
        const XMFLOAT2 mouse = { rm.x + 40.0f * axis.x + 25.0f * perp.x, rm.y + 40.0f * axis.y + 25.0f * perp.y };
        const RectTransformComponent r = uirectedit::DragResize(s, Handle::R, mouse, none);
        const RectTransformComponent saved = *w.GetComponent<RectTransformComponent>(spun);
        *w.GetComponent<RectTransformComponent>(spun) = r;
        const UIResolved after = uilayout::Resolve(w, spun, kScreenW, kScreenH, nullptr);
        *w.GetComponent<RectTransformComponent>(spun) = saved;
        const XMFLOAT2 wantRight = { rm.x + 40.0f * axis.x, rm.y + 40.0f * axis.y };
        check(Near(r.sizeDelta.x, 440.0f) && r.sizeDelta.y == 160.0f
                  && NearPt(RectPointCanvas(after, 0.0f, 0.5f), RectPointCanvas(before, 0.0f, 0.5f))
                  && NearPt(RectPointCanvas(after, 1.0f, 0.5f), wantRight),
              "rect edit: resizing a rotated node with an off-center pivot keeps the opposite edge fixed on screen");
        // 角 (TL) を回転軸に沿って引いても、反対の角 (BR) は動かない
        const XMFLOAT2 tl = RectPointCanvas(before, 0.0f, 0.0f);
        MakeStart(w, spun, Handle::TL, tl, s, pf);
        const XMFLOAT2 mouse2 = { tl.x - 30.0f * axis.x - 20.0f * perp.x, tl.y - 30.0f * axis.y - 20.0f * perp.y };
        const RectTransformComponent r2 = uirectedit::DragResize(s, Handle::TL, mouse2, none);
        *w.GetComponent<RectTransformComponent>(spun) = r2;
        const UIResolved after2 = uilayout::Resolve(w, spun, kScreenW, kScreenH, nullptr);
        *w.GetComponent<RectTransformComponent>(spun) = saved;
        check(Near(r2.sizeDelta.x, 430.0f) && Near(r2.sizeDelta.y, 180.0f)
                  && NearPt(RectPointCanvas(after2, 1.0f, 1.0f), RectPointCanvas(before, 1.0f, 1.0f))
                  && NearPt(RectPointCanvas(after2, 0.0f, 0.0f), mouse2),
              "rect edit: a rotated node's corner drag keeps the opposite corner and lands on the mouse");
    }

    // (7) 回転: pivot 中心の角度差が rotation に足される (時計回りが正)。Ctrl で刻み
    {
        DragStart s;
        UIResolved pf;
        const UIResolved before = uilayout::Resolve(w, flat, kScreenW, kScreenH, nullptr);
        const XMFLOAT2 center = RectPointCanvas(before, 0.5f, 0.5f);
        const XMFLOAT2 press = { center.x + 200.0f, center.y };          // 真右
        MakeStart(w, flat, Handle::Rotate, press, s, pf);
        const RectTransformComponent down = uirectedit::DragRotate(s, { center.x, center.y + 200.0f }, none); // 真下 = +90 (時計回り)
        check(Near(down.rotation, 90.0f, 1e-2f), "rect edit: dragging from right to below rotates +90 degrees (clockwise)");
        Modifiers snap;
        snap.ctrl = true;
        snap.rotateSnap = 15.0f;
        const float a = 37.0f * 3.14159265f / 180.0f;
        const RectTransformComponent snapped = uirectedit::DragRotate(s, { center.x + 200.0f * std::cos(a), center.y + 200.0f * std::sin(a) }, snap);
        check(Near(snapped.rotation, 30.0f, 1e-2f), "rect edit: Ctrl snaps the rotation to 15 degrees (37 -> 30)");
        // pivot 点が動かない = 矩形 (位置・サイズ) は不変
        check(down.anchoredPosition.x == s.rt.anchoredPosition.x && down.sizeDelta.x == s.rt.sizeDelta.x,
              "rect edit: rotating does not touch the position or size");
    }

    // (8) pivot: 回転・スケール付きでも、4 隅の画面位置は変わらず、pivot の点がマウスの移動量だけ動く
    {
        const EntityID skew = AddNode(w, "skew", { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { -100.0f, 80.0f }, { 360.0f, 140.0f }, 25.0f);
        w.GetComponent<RectTransformComponent>(skew)->scale = { 1.5f, 0.75f };
        DragStart s;
        UIResolved pf;
        const UIResolved before = uilayout::Resolve(w, skew, kScreenW, kScreenH, nullptr);
        const XMFLOAT2 pivotPt = RectPointCanvas(before, 0.5f, 0.5f);
        MakeStart(w, skew, Handle::Pivot, pivotPt, s, pf);
        const XMFLOAT2 mouse = { pivotPt.x + 45.0f, pivotPt.y - 30.0f };
        const RectTransformComponent r = uirectedit::DragPivot(s, mouse);
        const RectTransformComponent saved = *w.GetComponent<RectTransformComponent>(skew);
        *w.GetComponent<RectTransformComponent>(skew) = r;
        const UIResolved after = uilayout::Resolve(w, skew, kScreenW, kScreenH, nullptr);
        *w.GetComponent<RectTransformComponent>(skew) = saved;
        bool cornersHold = true;
        for (int i = 0; i < 4; ++i) {
            const float u = (i == 1 || i == 2) ? 1.0f : 0.0f;
            const float v = (i >= 2) ? 1.0f : 0.0f;
            // 矩形は (A - I) Δ だけずれるので、同じ (u, v) の隅は変換前後で画面上の同じ位置になる
            cornersHold = cornersHold && NearPt(RectPointCanvas(after, u, v), RectPointCanvas(before, u, v), 5e-2f);
        }
        const XMFLOAT2 pivotAfter = RectPointCanvas(after, r.pivot.x, r.pivot.y);
        check(cornersHold, "rect edit: moving the pivot of a rotated, scaled node keeps the four corners on screen");
        check(NearPt(pivotAfter, mouse, 5e-2f) && !Near(r.pivot.x, 0.5f, 1e-3f),
              "rect edit: the new pivot sits under the mouse");
    }

    const EntityID stretch = AddNode(w, "stretch", { 0.25f, 0.1f }, { 0.75f, 0.6f }, { 0.3f, 0.6f }, { 12.0f, -7.0f }, { -40.0f, 25.0f });

    // (9) アンカープリセット 16 種 × 修飾 4 通り × 要素 3 種 (一致アンカー / 伸縮 / 回転)
    {
        const EntityID subjects[3] = { flat, stretch, spun };
        const char* const subjectNames[3] = { "matched", "stretched", "rotated" };
        const UIRect parentRect = { 0.0f, 0.0f, static_cast<float>(kScreenW), static_cast<float>(kScreenH) };
        bool rectHolds = true;
        bool pivotOk = true;
        bool positionOk = true;
        bool untouched = true;
        float worst = 0.0f;
        for (int s = 0; s < 3; ++s) {
            const RectTransformComponent original = *w.GetComponent<RectTransformComponent>(subjects[s]);
            const UIRect before = uilayout::RectFromTransform(original, parentRect, 1.0f);
            for (int row = 0; row < 4; ++row) {
                for (int col = 0; col < 4; ++col) {
                    for (int mods = 0; mods < 4; ++mods) {
                        const bool setPivot = (mods & 1) != 0;
                        const bool setPosition = (mods & 2) != 0;
                        RectTransformComponent rt = original;
                        uilayout::ApplyAnchorPreset(rt, col, row, setPivot, setPosition, before, parentRect, 1.0f);
                        const UIRect after = uilayout::RectFromTransform(rt, parentRect, 1.0f);
                        const float axisMin[4] = { 0.0f, 0.5f, 1.0f, 0.0f };
                        const float axisMax[4] = { 0.0f, 0.5f, 1.0f, 1.0f };
                        const float axisPivot[4] = { 0.0f, 0.5f, 1.0f, 0.5f };
                        untouched = untouched && rt.rotation == original.rotation && rt.scale.x == original.scale.x
                            && rt.scale.y == original.scale.y && rt.basis == original.basis;
                        if (setPosition) {
                            // 固定軸は anchoredPosition 0 (大きさはそのまま)、伸縮軸は端の余白 0
                            const bool xOk = (col == 3) ? (rt.sizeDelta.x == 0.0f && rt.anchoredPosition.x == 0.0f)
                                                        : (rt.anchoredPosition.x == 0.0f && Near(after.w, before.w, 1e-3f));
                            const bool yOk = (row == 3) ? (rt.sizeDelta.y == 0.0f && rt.anchoredPosition.y == 0.0f)
                                                        : (rt.anchoredPosition.y == 0.0f && Near(after.h, before.h, 1e-3f));
                            positionOk = positionOk && xOk && yOk;
                        } else {
                            const float err = std::max({ std::fabs(after.x - before.x), std::fabs(after.y - before.y),
                                                         std::fabs(after.w - before.w), std::fabs(after.h - before.h) });
                            worst = std::max(worst, err);
                            rectHolds = rectHolds && err < 1e-3f;
                        }
                        if (setPivot) {
                            pivotOk = pivotOk && rt.pivot.x == axisPivot[col] && rt.pivot.y == axisPivot[row];
                        } else {
                            pivotOk = pivotOk && rt.pivot.x == original.pivot.x && rt.pivot.y == original.pivot.y;
                        }
                        pivotOk = pivotOk && rt.anchorMin.x == axisMin[col] && rt.anchorMax.x == axisMax[col]
                            && rt.anchorMin.y == axisMin[row] && rt.anchorMax.y == axisMax[row];
                    }
                }
            }
            MYE_LOG_INFO("    preset subject %s: checked 64 combinations", subjectNames[s]);
        }
        check(rectHolds, "anchor preset: without Alt the resolved rect is unchanged (16 presets x Shift x 3 subjects, 1e-3)");
        check(pivotOk, "anchor preset: Shift sets the pivot to the preset point (0.5 on a stretched axis); otherwise it is kept");
        check(positionOk, "anchor preset: Alt puts a fixed axis at anchoredPosition 0 and a stretched axis at zero margins");
        check(untouched, "anchor preset: rotation, scale and basis are never touched");
        MYE_LOG_INFO("    worst preset rect error = %g", worst);
    }

    // (9b) プリセットが保つ矩形は、作者が見ているキャンバス (板。GameView が 16:9 でないと 2069x1080 など) で解く。
    //   その板のキャンバスで解いた矩形を渡せば、板の上の矩形は押す前後で変わらない (基準解像度で解くと伸縮要素が跳ぶ)
    {
        const int boardW = 2069;
        const int boardH = 1080;
        bool boardHolds = true;
        float worstBoard = 0.0f;
        const EntityID subjects[3] = { flat, stretch, spun };
        for (int s = 0; s < 3; ++s) {
            const RectTransformComponent original = *w.GetComponent<RectTransformComponent>(subjects[s]);
            const uilayout::UIResolved res = uilayout::Resolve(w, subjects[s], boardW, boardH, nullptr);
            uilayout::UIResolved parent;
            if (!res.visible || !uilayout::ResolveParentFrame(w, subjects[s], boardW, boardH, nullptr, nullptr, parent)) {
                boardHolds = false;
                continue;
            }
            for (int row = 0; row < 4; ++row) {
                for (int col = 0; col < 4; ++col) {
                    RectTransformComponent rt = original;
                    uilayout::ApplyAnchorPreset(rt, col, row, false, false, res.rect, parent.rect, res.scale);
                    *w.GetComponent<RectTransformComponent>(subjects[s]) = rt;
                    const uilayout::UIResolved after = uilayout::Resolve(w, subjects[s], boardW, boardH, nullptr);
                    const float err = std::max({ std::fabs(after.rect.x - res.rect.x), std::fabs(after.rect.y - res.rect.y),
                                                 std::fabs(after.rect.w - res.rect.w), std::fabs(after.rect.h - res.rect.h) });
                    worstBoard = std::max(worstBoard, err);
                    boardHolds = boardHolds && err < 1e-3f;
                }
            }
            *w.GetComponent<RectTransformComponent>(subjects[s]) = original;
        }
        check(boardHolds, "anchor preset: solved on the board canvas (2069x1080), the resolved rect on that canvas is unchanged");
        MYE_LOG_INFO("    worst preset rect error on the 2069x1080 board = %g", worstBoard);
    }

    // (10) アンカーの三角のドラッグ
    {
        const UIRect parentRect = { 0.0f, 0.0f, static_cast<float>(kScreenW), static_cast<float>(kScreenH) };
        const auto start = [&](EntityID e, Handle h, DragStart& s) {
            UIResolved pf;
            MakeStart(w, e, Handle::Move, { 0.0f, 0.0f }, s, pf);
            s.grab = { 0.0f, 0.0f };
            const XMFLOAT2 at = uirectedit::AnchorPosition(s, h);
            s.press = at;
        };
        const auto mouseAt = [&](float fx, float fy) { return XMFLOAT2{ parentRect.w * fx, parentRect.h * fy }; };
        DragStart s;
        start(stretch, Handle::AnchorTL, s);
        const UIRect before = uilayout::RectFromTransform(s.rt, parentRect, 1.0f);
        // 矩形を保つ: TL を (0.30, 0.20) へ
        const uirectedit::AnchorDrag keep = uirectedit::DragAnchor(s, Handle::AnchorTL, mouseAt(0.30f, 0.20f), false, nullptr);
        const UIRect keepRect = uilayout::RectFromTransform(keep.rt, parentRect, 1.0f);
        check(Near(keep.rt.anchorMin.x, 0.30f, 1e-5f) && Near(keep.rt.anchorMin.y, 0.20f, 1e-5f) && keep.rt.anchorMax.x == 0.75f
                  && keep.rt.anchorMax.y == 0.6f && Near(keepRect.x, before.x, 1e-3f) && Near(keepRect.y, before.y, 1e-3f)
                  && Near(keepRect.w, before.w, 1e-3f) && Near(keepRect.h, before.h, 1e-3f),
              "anchor drag: the top-left triangle moves anchorMin only and keeps the resolved rect");
        check(Near(keep.shown.x, 0.30f, 1e-5f) && Near(keep.shown.y, 0.20f, 1e-5f), "anchor drag: the shown value is the grabbed anchor");
        // Shift: 左辺 / 上辺が anchor と同じ距離だけ動き、右辺 / 下辺は動かない
        const uirectedit::AnchorDrag shifted = uirectedit::DragAnchor(s, Handle::AnchorTL, mouseAt(0.30f, 0.20f), true, nullptr);
        const UIRect shiftedRect = uilayout::RectFromTransform(shifted.rt, parentRect, 1.0f);
        check(Near(shiftedRect.x, before.x + 0.05f * parentRect.w, 1e-2f) && Near(shiftedRect.y, before.y + 0.10f * parentRect.h, 1e-2f)
                  && Near(shiftedRect.x + shiftedRect.w, before.x + before.w, 1e-2f)
                  && Near(shiftedRect.y + shiftedRect.h, before.y + before.h, 1e-2f)
                  && Near(shifted.rt.sizeDelta.x, s.rt.sizeDelta.x, 1e-2f) && Near(shifted.rt.sizeDelta.y, s.rt.sizeDelta.y, 1e-2f),
              "anchor drag: Shift moves the rect's left / top edges with the anchor (margins kept, opposite edges fixed)");
        // 範囲外・反対側を越える: 0..1 に収め、min は max を越えない
        const uirectedit::AnchorDrag past = uirectedit::DragAnchor(s, Handle::AnchorTL, mouseAt(0.95f, -0.5f), false, nullptr);
        check(past.rt.anchorMin.x == 0.75f && past.rt.anchorMin.y == 0.0f,
              "anchor drag: the anchor stays in 0..1 and anchorMin never passes anchorMax");
        // BR は max 側
        DragStart sBr;
        start(stretch, Handle::AnchorBR, sBr);
        const uirectedit::AnchorDrag br = uirectedit::DragAnchor(sBr, Handle::AnchorBR, mouseAt(0.9f, 0.8f), false, nullptr);
        check(br.rt.anchorMax.x == 0.9f && br.rt.anchorMax.y == 0.8f && br.rt.anchorMin.x == 0.25f && br.rt.anchorMin.y == 0.1f,
              "anchor drag: the bottom-right triangle moves anchorMax only");
        // スナップ: 0 / 0.5 / 1 の近く、Ctrl (nullptr) では吸着しない
        uirectedit::AnchorSnap snap;
        snap.xs = { 0.0f, 0.5f, 1.0f };
        snap.ys = { 0.0f, 0.5f, 1.0f };
        snap.tolX = 0.01f;
        snap.tolY = 0.01f;
        const uirectedit::AnchorDrag snapped = uirectedit::DragAnchor(sBr, Handle::AnchorBR, mouseAt(0.505f, 0.993f), false, &snap);
        const uirectedit::AnchorDrag free = uirectedit::DragAnchor(sBr, Handle::AnchorBR, mouseAt(0.505f, 0.993f), false, nullptr);
        check(snapped.rt.anchorMax.x == 0.5f && snapped.rt.anchorMax.y == 1.0f && Near(free.rt.anchorMax.x, 0.505f, 1e-5f)
                  && Near(free.rt.anchorMax.y, 0.993f, 1e-5f),
              "anchor drag: snaps to 0 / 0.5 / 1 within the tolerance, no snap without candidates (Ctrl)");
        // 1 点に集まったアンカー (一致): 三角は個別に掴め、掴んだ成分だけが動いてアンカーが割れる。矩形は保つ
        DragStart sFlat;
        start(flat, Handle::AnchorBR, sFlat);
        const UIRect flatBefore = uilayout::RectFromTransform(sFlat.rt, parentRect, 1.0f);
        const uirectedit::AnchorDrag split = uirectedit::DragAnchor(sFlat, Handle::AnchorBR, mouseAt(0.5f, 0.5f), false, nullptr);
        const UIRect splitRect = uilayout::RectFromTransform(split.rt, parentRect, 1.0f);
        check(split.rt.anchorMin.x == sFlat.rt.anchorMin.x && split.rt.anchorMin.y == sFlat.rt.anchorMin.y && split.rt.anchorMax.x == 0.5f
                  && split.rt.anchorMax.y == 0.5f && Near(splitRect.x, flatBefore.x, 1e-3f) && Near(splitRect.y, flatBefore.y, 1e-3f)
                  && Near(splitRect.w, flatBefore.w, 1e-3f) && Near(splitRect.h, flatBefore.h, 1e-3f),
              "anchor drag: a collapsed anchor splits when one triangle is pulled (only that triangle's components move, rect kept)");
        // 反対側へ引いても min は動かない (max が min を下回らない)
        const uirectedit::AnchorDrag backwards = uirectedit::DragAnchor(sFlat, Handle::AnchorBR, mouseAt(0.0f, 0.0f), false, nullptr);
        check(backwards.rt.anchorMax.x == sFlat.rt.anchorMin.x && backwards.rt.anchorMax.y == sFlat.rt.anchorMin.y,
              "anchor drag: pulling a collapsed triangle back past the point leaves it collapsed");
        // 中心 (AnchorAll): 4 値をまとめて動かす。矩形は保つ。Shift で矩形ごと動く
        start(flat, Handle::AnchorAll, sFlat);
        const uirectedit::AnchorDrag together = uirectedit::DragAnchor(sFlat, Handle::AnchorAll, mouseAt(0.5f, 0.5f), false, nullptr);
        const UIRect togetherRect = uilayout::RectFromTransform(together.rt, parentRect, 1.0f);
        check(together.rt.anchorMin.x == 0.5f && together.rt.anchorMax.x == 0.5f && together.rt.anchorMin.y == 0.5f
                  && together.rt.anchorMax.y == 0.5f && Near(togetherRect.x, flatBefore.x, 1e-3f) && Near(togetherRect.y, flatBefore.y, 1e-3f)
                  && Near(togetherRect.w, flatBefore.w, 1e-3f),
              "anchor drag: the center of collapsed anchors moves all four values together and keeps the rect");
        const uirectedit::AnchorDrag together2 = uirectedit::DragAnchor(sFlat, Handle::AnchorAll, mouseAt(0.5f, 0.5f), true, nullptr);
        const UIRect together2Rect = uilayout::RectFromTransform(together2.rt, parentRect, 1.0f);
        check(Near(together2Rect.x, flatBefore.x + 0.5f * parentRect.w, 1e-2f) && Near(together2Rect.y, flatBefore.y + 0.5f * parentRect.h, 1e-2f)
                  && Near(together2Rect.w, flatBefore.w, 1e-2f) && Near(together2.rt.anchoredPosition.x, sFlat.rt.anchoredPosition.x, 1e-2f),
              "anchor drag: Shift with the center carries the whole rect along (anchoredPosition kept)");
    }

    // (11) Set Native Size
    {
        RectTransformComponent fixedRt;
        fixedRt.anchorMin = { 0.5f, 0.5f };
        fixedRt.anchorMax = { 0.5f, 0.5f };
        fixedRt.anchoredPosition = { 10.0f, 20.0f };
        fixedRt.pivot = { 0.5f, 0.5f };
        uilayout::ApplyNativeSize(fixedRt, 256.0f, 128.0f);
        check(fixedRt.sizeDelta.x == 256.0f && fixedRt.sizeDelta.y == 128.0f && fixedRt.anchoredPosition.x == 10.0f
                  && fixedRt.pivot.x == 0.5f,
              "native size: sizeDelta becomes the texture size, position and pivot stay");
        RectTransformComponent stretchRt;
        stretchRt.anchorMin = { 0.0f, 0.1f };
        stretchRt.anchorMax = { 1.0f, 0.9f };
        stretchRt.sizeDelta = { -20.0f, -30.0f };
        stretchRt.anchoredPosition = { 5.0f, 6.0f };
        uilayout::ApplyNativeSize(stretchRt, 256.0f, 128.0f);
        check(stretchRt.anchorMax.x == 0.0f && stretchRt.anchorMax.y == 0.1f && stretchRt.anchorMin.x == 0.0f
                  && stretchRt.sizeDelta.x == 256.0f && stretchRt.sizeDelta.y == 128.0f && stretchRt.anchoredPosition.y == 6.0f,
              "native size: stretched anchors collapse to anchorMin");
        const UIRect parentRect = { 0.0f, 0.0f, 1920.0f, 1080.0f };
        const UIRect r = uilayout::RectFromTransform(stretchRt, parentRect, 1.0f);
        check(Near(r.w, 256.0f, 1e-3f) && Near(r.h, 128.0f, 1e-3f), "native size: the resolved rect is exactly the texture size");
    }

    if (failCount == 0) {
        MYE_LOG_INFO("==== UI rect edit self test: ALL PASS ====");
        return true;
    }
    MYE_LOG_ERROR("==== UI rect edit self test: %d FAILURE(S) ====", failCount);
    return false;
}

} // namespace mye
