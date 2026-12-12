//====================================================================================
//                          UIRectEdit.h
//  MyEngin/ 秋田蓮音                                                       12/13/2026
//                                          Rect Tool のドラッグ計算 (移動・リサイズ・回転・pivot) の純関数
//====================================================================================
#pragma once
#include <algorithm>
#include <cmath>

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

enum class Handle : uint8_t { None, Move, Pivot, Rotate, TL, T, TR, R, BR, B, BL, L };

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
