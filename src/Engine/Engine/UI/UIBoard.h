//====================================================================================
//                          UIBoard.h
//  MyEngin/ 秋田蓮音                                                       12/13/2026
//                                          シーンビューの UI 板 (寸法・座標変換・far) の純関数
//====================================================================================
#pragma once
#include <algorithm>
#include <cmath>

#include <DirectXMath.h>

#include "Engine/Engine/UI/UILayout.h"

namespace mye {
namespace uiboard {

// 板用 RT の長辺の上限 (画素)。D3D11 の 2D テクスチャ上限 (16384) より控えめに取る。2069x1080 の 2 倍 (4138x2160) を通す
inline constexpr int kMaxRtSide = 8192;
// 板 1 キャンバス単位が画面で何画素を超えたら RT を 2 倍にするか
inline constexpr float kUpscalePixelsPerUnit = 1.5f;
// 2 倍にした後、1 倍へ戻すのはこの値を下回ったとき (境目での 1×/2× の往復を避けるヒステリシス)
inline constexpr float kDownscalePixelsPerUnit = 1.3f;
// far の余裕 (板の最遠の角までの距離に掛ける)
inline constexpr float kFarMargin = 1.05f;

// 板のキャンバス寸法。gw/gh = GameView が最後に描いた RT の寸法 (0 以下 = 未描画 → 基準解像度)。
// 板用 RT の長辺が上限を超える極端な縦横比は基準解像度へ倒す (RT を作れない)
inline uilayout::CanvasInfo BoardCanvas(int gw, int gh)
{
    uilayout::CanvasInfo c = uilayout::CanvasSize(gw, gh);
    if (std::max(c.w, c.h) > kMaxRtSide) {
        const uilayout::CanvasDesc& d = uilayout::DefaultCanvasDesc();
        c = uilayout::CanvasSize(d.referenceW, d.referenceH);
    }
    return c;
}

// 板用 RT の寸法。CanvasSize(w, h) がちょうど板のキャンバス寸法になる (Expand は限界の軸が基準解像度と
// 一致するので、キャンバス寸法の整数倍の RT は同じキャンバスへ解ける)。upscale = 2 倍にする (上限を超えるなら等倍)
inline void BoardRtSize(const uilayout::CanvasInfo& canvas, bool upscale, int& outW, int& outH)
{
    int k = upscale ? 2 : 1;
    if (std::max(canvas.w, canvas.h) * k > kMaxRtSide) {
        k = 1;
    }
    outW = canvas.w * k;
    outH = canvas.h * k;
}

// UI 座標 (左上原点・y 下向き) ⇔ ワールド (左下原点・XY 平面・z = 0)。1 キャンバス単位 = 1 ワールド単位。
// 板の関係 (ピック・枠・ハンドル) はこの 2 本だけを通す
inline DirectX::XMFLOAT3 CanvasToWorld(float cx, float cy, int canvasH)
{
    return { cx, static_cast<float>(canvasH) - cy, 0.0f };
}
inline void WorldToCanvas(float wx, float wy, int canvasH, float& outCx, float& outCy)
{
    outCx = wx;
    outCy = static_cast<float>(canvasH) - wy;
}

// UI ノード (UIElement / RectTransform) の矩形の 4 隅 (左上・右上・右下・左下) を、既定キャンバス単位の
// 座標 (左上原点) で返す。回転・スケール (xform) は 4 隅へ掛け、要素のキャンバス単位は CanvasOf().scale で
// 既定キャンバス単位へ直す (GameView の選択枠と同じ手順)。解決できない / 面積ゼロは false。
// canvasW/H = 板のキャンバス寸法、wc = 描いたワールド追従 UI の射影 (null 可)
inline bool NodeCornersCanvas(World& world, EntityID e, int canvasW, int canvasH,
                              const uilayout::UIWorldContext* wc, uilayout::LayoutScratch* scratch, float outXY[8])
{
    const uilayout::UIResolved res = uilayout::Resolve(world, e, canvasW, canvasH, wc, scratch);
    if (!res.visible || res.rect.w <= 0.0f || res.rect.h <= 0.0f) {
        return false;
    }
    const float k = uilayout::CanvasOf(world, e, canvasW, canvasH).scale;
    const uilayout::UIRect& r = res.rect;
    const float local[4][2] = { { r.x, r.y }, { r.x + r.w, r.y }, { r.x + r.w, r.y + r.h }, { r.x, r.y + r.h } };
    for (int i = 0; i < 4; ++i) {
        float x = local[i][0];
        float y = local[i][1];
        if (res.hasXform) {
            uilayout::XformPoint(res.xform, local[i][0], local[i][1], x, y);
        }
        outXY[i * 2] = x * k;
        outXY[i * 2 + 1] = y * k;
    }
    return true;
}

// 上の 4 隅をワールド (板の XY 平面、z = 0) で返す
inline bool NodeCornersWorld(World& world, EntityID e, int canvasW, int canvasH,
                             const uilayout::UIWorldContext* wc, uilayout::LayoutScratch* scratch,
                             DirectX::XMFLOAT3 out[4])
{
    float xy[8];
    if (!NodeCornersCanvas(world, e, canvasW, canvasH, wc, scratch, xy)) {
        return false;
    }
    for (int i = 0; i < 4; ++i) {
        out[i] = CanvasToWorld(xy[i * 2], xy[i * 2 + 1], canvasH);
    }
    return true;
}

// 板を描くフレームの far。カメラから板の 4 隅までの最遠 × kFarMargin と baseFar の大きい方。
// 正射影は視線方向の奥行き (2D モードのカメラは z = -50 から +Z を見る = 板は 50 先で今の far に収まる)、
// 透視は直線距離。板を描かないフレームは呼ばず baseFar をそのまま使う (= 今と同じ投影)
inline float BoardFarZ(const DirectX::XMFLOAT3& camPos, const DirectX::XMFLOAT3& camForward, bool ortho,
                       int canvasW, int canvasH, float baseFar)
{
    const float cw = static_cast<float>(canvasW);
    const float ch = static_cast<float>(canvasH);
    const DirectX::XMFLOAT3 corners[4] = { { 0.0f, 0.0f, 0.0f }, { cw, 0.0f, 0.0f }, { cw, ch, 0.0f }, { 0.0f, ch, 0.0f } };
    float farthest = 0.0f;
    for (const DirectX::XMFLOAT3& p : corners) {
        const float dx = p.x - camPos.x;
        const float dy = p.y - camPos.y;
        const float dz = p.z - camPos.z;
        const float d = ortho ? (dx * camForward.x + dy * camForward.y + dz * camForward.z)
                              : std::sqrt(dx * dx + dy * dy + dz * dz);
        farthest = std::max(farthest, d);
    }
    return std::max(baseFar, farthest * kFarMargin);
}

} // namespace uiboard
} // namespace mye
