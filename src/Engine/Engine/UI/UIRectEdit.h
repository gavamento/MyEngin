//====================================================================================
//                          UIRectEdit.h
//  MyEngin/ 秋田蓮音                                                       12/13/2026
//                                          Rect Tool のドラッグ計算 (移動・リサイズ・回転・pivot) の純関数
//====================================================================================
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

#include <DirectXMath.h>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Engine/UI/UILayout.h"

// シーンビューの Rect Tool (Editor) が使う計算の正本。ImGui・D3D 非依存 (UISelfTest がヘッドレスで検証する)。
// 座標はすべて「親フレーム」= 要素の矩形が属する未回転の座標系 (要素のキャンバス単位、左上原点・y 下向き)。
// 要素自身の回転 / スケールは pivot を中心とする線形部 A (RectTransform.rotation / scale) で、
//   親フレームの点 = pivot 点 + A * (矩形フレームの点 - pivot 点)
// ドラッグは押下時の状態 (DragStart) + 今のマウスから毎回計算し直す = 累積誤差を作らない。
namespace mye {
namespace uirectedit {

using DirectX::XMFLOAT2;
using uilayout::UIRect;

enum class Handle : uint8_t { None, Move, Pivot, Rotate, TL, T, TR, R, BR, B, BL, L, AnchorTL, AnchorTR, AnchorBR, AnchorBL, AnchorAll };

// 矩形の中の位置 (0..1)。角・辺の中点のハンドルの置き場
inline XMFLOAT2 HandleUv(Handle h)
{
    switch (h) {
    case Handle::TL: return { 0.0f, 0.0f };
    case Handle::T: return { 0.5f, 0.0f };
    case Handle::TR: return { 1.0f, 0.0f };
    case Handle::R: return { 1.0f, 0.5f };
    case Handle::BR: return { 1.0f, 1.0f };
    case Handle::B: return { 0.5f, 1.0f };
    case Handle::BL: return { 0.0f, 1.0f };
    case Handle::L: return { 0.0f, 0.5f };
    default: return { 0.5f, 0.5f };
    }
}
inline bool IsResizeHandle(Handle h)
{
    return h >= Handle::TL && h <= Handle::L;
}
// アンカーの三角。TL = anchorMin.x / anchorMin.y、BR = anchorMax.x / anchorMax.y、TR = max.x / min.y、BL = min.x / max.y。
// AnchorAll = 1 点に集まったアンカーの中心 (4 値をまとめて動かす)
inline bool IsAnchorHandle(Handle h)
{
    return h >= Handle::AnchorTL && h <= Handle::AnchorAll;
}

// 2x2 の線形部 (UIXform の a b c d と同じ並び: x' = a*x + c*y, y' = b*x + d*y)
struct Lin {
    float a = 1.0f, b = 0.0f, c = 0.0f, d = 1.0f;
};
inline XMFLOAT2 Apply(const Lin& m, XMFLOAT2 v)
{
    return { m.a * v.x + m.c * v.y, m.b * v.x + m.d * v.y };
}
inline bool Invert(const Lin& m, Lin& out)
{
    const float det = m.a * m.d - m.b * m.c;
    if (std::fabs(det) < 1e-12f) {
        out = Lin{};
        return false;
    }
    const float id = 1.0f / det;
    out = { m.d * id, -m.b * id, -m.c * id, m.a * id };
    return true;
}
// UILayout.cpp の ResolveImpl のローカル変換と同じ式 (S → R、y 下向きで正 = 時計回り)
inline Lin LocalLinear(const RectTransformComponent& rt)
{
    const float rad = rt.rotation * (3.14159265358979323846f / 180.0f);
    const float cs = std::cos(rad);
    const float sn = std::sin(rad);
    return { cs * rt.scale.x, sn * rt.scale.x, -sn * rt.scale.y, cs * rt.scale.y };
}

// 押下時に固定する状態。ドラッグ中は書き換えない
struct DragStart {
    RectTransformComponent rt;  // 押下時の値 (RectTransform 無しは既定値)
    UIRect rect;                // 押下時の解決済み矩形 (親フレーム)
    UIRect parentRect;          // 基準矩形
    float distScale = 1.0f;     // 距離スケール (画面 UI は 1)
    bool sizeDriven[2] = { false, false }; // 軸ごとに、レイアウト等が sizeDelta を決めている
    XMFLOAT2 press = { 0.0f, 0.0f };       // 押下時のマウス (親フレーム)
    XMFLOAT2 grab = { 0.0f, 0.0f };        // 押下時の (ハンドルの位置 - マウス)。ハンドルを少し外して掴んでも飛ばない
};

struct Modifiers {
    bool shift = false;
    bool alt = false;
    bool ctrl = false;
    float moveSnap = 1.0f;   // Ctrl 時の移動の刻み (キャンバス単位)
    float rotateSnap = 15.0f; // Ctrl 時の回転の刻み (度)
};

// 変更とみなさない差 (float の往復で出る桁落ち)。これ以下の差は元の値を保つ
inline constexpr float kKeepEpsilon = 1e-3f;

inline XMFLOAT2 PivotPoint(const DragStart& s)
{
    return { s.rect.x + s.rt.pivot.x * s.rect.w, s.rect.y + s.rt.pivot.y * s.rect.h };
}
// 矩形フレームの点 → 親フレーム (押下時の状態で)
inline XMFLOAT2 LocalToParent(const DragStart& s, XMFLOAT2 x)
{
    const XMFLOAT2 p = PivotPoint(s);
    const XMFLOAT2 v = Apply(LocalLinear(s.rt), { x.x - p.x, x.y - p.y });
    return { p.x + v.x, p.y + v.y };
}
inline XMFLOAT2 ParentToLocal(const DragStart& s, XMFLOAT2 m)
{
    const XMFLOAT2 p = PivotPoint(s);
    Lin inv;
    if (!Invert(LocalLinear(s.rt), inv)) {
        return m;
    }
    const XMFLOAT2 v = Apply(inv, { m.x - p.x, m.y - p.y });
    return { p.x + v.x, p.y + v.y };
}
// ハンドルの押下時の位置 (親フレーム)。DragStart::grab を作るのに使う
inline XMFLOAT2 HandlePosition(const DragStart& s, Handle h)
{
    if (h == Handle::Pivot) {
        return PivotPoint(s);
    }
    const XMFLOAT2 uv = HandleUv(h);
    return LocalToParent(s, { s.rect.x + uv.x * s.rect.w, s.rect.y + uv.y * s.rect.h });
}

namespace detail {

inline float Keep(float original, float computed)
{
    return (std::fabs(computed - original) < kKeepEpsilon) ? original : computed;
}
inline float Snap(float v, float step)
{
    return (step > 0.0f) ? std::round(v / step) * step : v;
}
// (-180, 180] へ畳む
inline float WrapDegrees(float deg)
{
    deg = std::fmod(deg, 360.0f);
    if (deg > 180.0f) {
        deg -= 360.0f;
    } else if (deg <= -180.0f) {
        deg += 360.0f;
    }
    return deg;
}
// 新しい矩形 → RectTransform (保つ値は Keep で元のまま)。sizeDelta は writeSize の軸だけ書く
inline RectTransformComponent WriteBack(const DragStart& s, const UIRect& rect, const XMFLOAT2& pivot, bool writeSizeX,
                                        bool writeSizeY)
{
    const uilayout::RectSolve solve = uilayout::RectToTransform(rect, s.parentRect, s.rt.anchorMin, s.rt.anchorMax,
                                                                pivot, s.distScale);
    RectTransformComponent out = s.rt;
    out.pivot = pivot;
    out.anchoredPosition = { Keep(s.rt.anchoredPosition.x, solve.anchoredPosition.x),
                             Keep(s.rt.anchoredPosition.y, solve.anchoredPosition.y) };
    if (writeSizeX && !s.sizeDriven[0]) {
        out.sizeDelta.x = Keep(s.rt.sizeDelta.x, solve.sizeDelta.x);
    }
    if (writeSizeY && !s.sizeDriven[1]) {
        out.sizeDelta.y = Keep(s.rt.sizeDelta.y, solve.sizeDelta.y);
    }
    return out;
}

} // namespace detail

// 移動: anchoredPosition に親フレームでの差分を足す (距離スケールで割る)。Ctrl = moveSnap の倍数へ丸める
inline RectTransformComponent DragMove(const DragStart& s, XMFLOAT2 mouse, const Modifiers& mod)
{
    const float k = (s.distScale > 0.0f) ? s.distScale : 1.0f;
    RectTransformComponent out = s.rt;
    out.anchoredPosition.x = s.rt.anchoredPosition.x + (mouse.x - s.press.x) / k;
    out.anchoredPosition.y = s.rt.anchoredPosition.y + (mouse.y - s.press.y) / k;
    if (mod.ctrl) {
        out.anchoredPosition.x = detail::Snap(out.anchoredPosition.x, mod.moveSnap);
        out.anchoredPosition.y = detail::Snap(out.anchoredPosition.y, mod.moveSnap);
    }
    return out;
}

// リサイズ。動かすのは掴んだハンドルの辺だけ。
// 固定点 F (反対側の辺 / 角。Alt は pivot) の親フレームでの位置は変えず、掴んだ点の目標位置との差から新しい
// 幅・高さを A の逆で求める: target - F = A * ((uv - uf) ∘ (w', h'))。矩形の位置に依らないので閉じた式で解ける。
// 求めた幅・高さのもとで F が動かないよう矩形の位置を置き直す (回転・スケール・pivot が任意でも成り立つ)
inline RectTransformComponent DragResize(const DragStart& s, Handle h, XMFLOAT2 mouse, const Modifiers& mod)
{
    const XMFLOAT2 uv = HandleUv(h);
    const bool moveX = uv.x != 0.5f;
    const bool moveY = uv.y != 0.5f;
    const XMFLOAT2 pivot = s.rt.pivot;
    const XMFLOAT2 uf = { mod.alt ? pivot.x : (moveX ? 1.0f - uv.x : uv.x), mod.alt ? pivot.y : (moveY ? 1.0f - uv.y : uv.y) };
    const Lin A = LocalLinear(s.rt);
    Lin Ainv;
    if (!Invert(A, Ainv)) {
        return s.rt;
    }
    const XMFLOAT2 fixedLocal = { s.rect.x + uf.x * s.rect.w, s.rect.y + uf.y * s.rect.h };
    const XMFLOAT2 F = LocalToParent(s, fixedLocal);
    const XMFLOAT2 target = { mouse.x + s.grab.x, mouse.y + s.grab.y };
    const XMFLOAT2 v = Apply(Ainv, { target.x - F.x, target.y - F.y });
    const float denX = uv.x - uf.x;
    const float denY = uv.y - uf.y;
    constexpr float kMinDen = 1e-4f; // Alt で pivot がその辺の上にあるとき、その軸は動かせない
    float w = (moveX && std::fabs(denX) > kMinDen) ? v.x / denX : s.rect.w;
    float hgt = (moveY && std::fabs(denY) > kMinDen) ? v.y / denY : s.rect.h;
    w = std::max(0.0f, w);
    hgt = std::max(0.0f, hgt);
    if (mod.shift && moveX && moveY && s.rect.w > 0.0f && s.rect.h > 0.0f) {
        // 縦横比を保つ: 押下時の比のまま、大きく動いた側に合わせる
        const float scale = std::max(w / s.rect.w, hgt / s.rect.h);
        w = s.rect.w * scale;
        hgt = s.rect.h * scale;
    }
    // F が動かない矩形の左上: F = (r.xy + pivot ∘ wh) + A((uf - pivot) ∘ wh)
    const XMFLOAT2 pivotOff = { pivot.x * w, pivot.y * hgt };
    const XMFLOAT2 a = Apply(A, { (uf.x - pivot.x) * w, (uf.y - pivot.y) * hgt });
    const UIRect r = { F.x - a.x - pivotOff.x, F.y - a.y - pivotOff.y, w, hgt };
    return detail::WriteBack(s, r, pivot, moveX, moveY);
}

// 回転: pivot 点まわりの、押下時のマウスと今のマウスの角度差を rotation (度、正 = 時計回り) へ足す
inline RectTransformComponent DragRotate(const DragStart& s, XMFLOAT2 mouse, const Modifiers& mod)
{
    constexpr float kRadToDeg = 180.0f / 3.14159265358979323846f;
    const XMFLOAT2 p = PivotPoint(s); // 回転しても pivot 点は動かない
    const float a0 = std::atan2(s.press.y - p.y, s.press.x - p.x);
    const float a1 = std::atan2(mouse.y - p.y, mouse.x - p.x);
    float rot = s.rt.rotation + (a1 - a0) * kRadToDeg;
    if (mod.ctrl) {
        rot = detail::Snap(rot, mod.rotateSnap);
    }
    RectTransformComponent out = s.rt;
    out.rotation = detail::WrapDegrees(rot);
    return out;
}

// pivot の移動: 見た目 (矩形の位置・回転・スケール) を保ったまま pivot と anchoredPosition を書き換える。
// pivot 点が画面で mouse - press だけ動くには矩形フレームで Δ = A^-1 (mouse - press) 動かす。
// pivot の分数が変わると回転・スケールの中心が動くので、矩形を (A - I) Δ だけずらして全点の見た目を保つ
inline RectTransformComponent DragPivot(const DragStart& s, XMFLOAT2 mouse)
{
    Lin Ainv;
    const Lin A = LocalLinear(s.rt);
    if (!Invert(A, Ainv) || s.rect.w <= 0.0f || s.rect.h <= 0.0f) {
        return s.rt;
    }
    const XMFLOAT2 delta = Apply(Ainv, { mouse.x - s.press.x, mouse.y - s.press.y });
    const XMFLOAT2 newPivot = { s.rt.pivot.x + delta.x / s.rect.w, s.rt.pivot.y + delta.y / s.rect.h };
    const XMFLOAT2 shift = Apply({ A.a - 1.0f, A.b, A.c, A.d - 1.0f }, delta);
    const UIRect r = { s.rect.x + shift.x, s.rect.y + shift.y, s.rect.w, s.rect.h };
    return detail::WriteBack(s, r, newPivot, false, false);
}

// アンカーのドラッグのスナップ候補 (親矩形に対する 0..1 の比) と、吸着する幅 (同じ比の単位)
struct AnchorSnap {
    std::vector<float> xs;
    std::vector<float> ys;
    float tolX = 0.0f;
    float tolY = 0.0f;
};

struct AnchorDrag {
    RectTransformComponent rt; // 書き込む値
    XMFLOAT2 shown = { 0.0f, 0.0f }; // 掴んでいる三角のアンカー値 (x, y)。ドラッグ中の表示用
};

// アンカーの三角の押下時の位置 (親フレーム)。DragStart::grab を作るのに使う
inline XMFLOAT2 AnchorPosition(const DragStart& s, Handle h)
{
    const bool maxX = (h == Handle::AnchorTR || h == Handle::AnchorBR);
    const bool maxY = (h == Handle::AnchorBR || h == Handle::AnchorBL);
    const float fx = maxX ? s.rt.anchorMax.x : s.rt.anchorMin.x;
    const float fy = maxY ? s.rt.anchorMax.y : s.rt.anchorMin.y;
    return { s.parentRect.x + s.parentRect.w * fx, s.parentRect.y + s.parentRect.h * fy };
}

namespace detail {

// v に最も近い候補が tol 以内ならそこへ吸着する
inline float SnapToCandidates(float v, const std::vector<float>& candidates, float tol)
{
    float best = v;
    float bestDist = tol;
    for (const float c : candidates) {
        const float d = std::fabs(c - v);
        if (d <= bestDist) {
            bestDist = d;
            best = c;
        }
    }
    return best;
}

} // namespace detail

// アンカーの三角のドラッグ。掴んだ三角が担う成分 (min / max) を 0..1 で動かし、矩形を保つよう
// anchoredPosition / sizeDelta を逆算する。1 点に集まっていても三角は個別に掴め、掴んだ成分だけが動いて
// アンカーが割れる。AnchorAll は 4 値 (min と max の両方) をまとめて動かす。shift = 矩形の対応する辺も同じ距離だけ一緒に動かす (アンカーとの余白を保つ)。
// snap == nullptr は吸着しない (Ctrl)
inline AnchorDrag DragAnchor(const DragStart& s, Handle h, XMFLOAT2 mouse, bool shift, const AnchorSnap* snap)
{
    AnchorDrag out;
    out.rt = s.rt;
    const UIRect& P = s.parentRect;
    if (!IsAnchorHandle(h) || !(P.w > 0.0f) || !(P.h > 0.0f)) {
        return out;
    }
    const bool ownsMaxX = (h == Handle::AnchorTR || h == Handle::AnchorBR);
    const bool ownsMaxY = (h == Handle::AnchorBR || h == Handle::AnchorBL);
    float fx = std::clamp((mouse.x + s.grab.x - P.x) / P.w, 0.0f, 1.0f);
    float fy = std::clamp((mouse.y + s.grab.y - P.y) / P.h, 0.0f, 1.0f);
    if (snap != nullptr) {
        fx = detail::SnapToCandidates(fx, snap->xs, snap->tolX);
        fy = detail::SnapToCandidates(fy, snap->ys, snap->tolY);
    }

    // 軸ごとの新しい min / max と、矩形の辺の移動量 (親フレームの距離)
    const bool together = (h == Handle::AnchorAll);
    const auto solveAxis = [&](float curMin, float curMax, bool ownsMax, float f, float& newMin, float& newMax) {
        newMin = curMin;
        newMax = curMax;
        if (together) {
            newMin = f;
            newMax = f;
        } else if (ownsMax) {
            newMax = std::max(f, curMin);
        } else {
            newMin = std::min(f, curMax);
        }
    };
    XMFLOAT2 newMin;
    XMFLOAT2 newMax;
    solveAxis(s.rt.anchorMin.x, s.rt.anchorMax.x, ownsMaxX, fx, newMin.x, newMax.x);
    solveAxis(s.rt.anchorMin.y, s.rt.anchorMax.y, ownsMaxY, fy, newMin.y, newMax.y);

    UIRect rect = s.rect;
    if (shift) {
        const float dLeft = (newMin.x - s.rt.anchorMin.x) * P.w;
        const float dRight = (newMax.x - s.rt.anchorMax.x) * P.w;
        const float dTop = (newMin.y - s.rt.anchorMin.y) * P.h;
        const float dBottom = (newMax.y - s.rt.anchorMax.y) * P.h;
        rect.x += dLeft;
        rect.w = std::max(0.0f, rect.w - dLeft + dRight);
        rect.y += dTop;
        rect.h = std::max(0.0f, rect.h - dTop + dBottom);
    }
    const uilayout::RectSolve solve = uilayout::RectToTransform(rect, P, newMin, newMax, s.rt.pivot, s.distScale);
    out.rt.anchorMin = newMin;
    out.rt.anchorMax = newMax;
    out.rt.anchoredPosition = { detail::Keep(s.rt.anchoredPosition.x, solve.anchoredPosition.x),
                                detail::Keep(s.rt.anchoredPosition.y, solve.anchoredPosition.y) };
    out.rt.sizeDelta = { detail::Keep(s.rt.sizeDelta.x, solve.sizeDelta.x), detail::Keep(s.rt.sizeDelta.y, solve.sizeDelta.y) };
    out.shown = { ownsMaxX ? newMax.x : newMin.x, ownsMaxY ? newMax.y : newMin.y };
    return out;
}

inline RectTransformComponent DragApply(const DragStart& s, Handle h, XMFLOAT2 mouse, const Modifiers& mod)
{
    switch (h) {
    case Handle::Move: return DragMove(s, mouse, mod);
    case Handle::Rotate: return DragRotate(s, mouse, mod);
    case Handle::Pivot: return DragPivot(s, mouse);
    default:
        return IsResizeHandle(h) ? DragResize(s, h, mouse, mod) : s.rt;
    }
}

} // namespace uirectedit
} // namespace mye
