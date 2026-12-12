//====================================================================================
//                          UiRectToolGeometry.cpp
//  MyEngin/ 秋田蓮音                                                       12/13/2026
//                                          Rect Tool の画面上の幾何・当たり判定・描画の補助の実装
//====================================================================================
#include "Editor/Windows/Scene/UiRectToolGeometry.h"

#include <algorithm>
#include <cmath>

#include "Engine/Engine/UI/UIBoard.h"

using namespace DirectX;

namespace mye {
namespace uirecttool {
namespace {

using uirectedit::Handle;

constexpr float kNearW = 0.1f;               // これ以下のクリップ w (カメラの背面・直近) は投影しない
constexpr float kDashOnPx = 5.0f;            // 駆動される要素の点線 (画面 px で固定の周期。辺の長さに依らない)
constexpr float kDashOffPx = 4.0f;
constexpr float kAnchorLengthPx = 13.0f;     // アンカーの三角の長さ (アンカー点から外向き)
constexpr float kAnchorTipRatio = 0.3f;      // 三角の細さ (もう一方の頂点の振り幅 / 長さ)
constexpr float kAnchorApexHitPx = 5.0f;     // 三角の先端の当たり (三角の内側に加えて)
constexpr float kAnchorCenterHitPx = 4.0f;    // 集まったアンカーの中心の当たり (三角の外)

} // namespace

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
bool RectPointToScreen(const UiRectView& v, const XMFLOAT4X4& viewProj, const uilayout::UIResolved& res, float k,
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
bool MouseToBoardCanvas(const UiRectView& v, const ImVec2& mouse, float& outCx, float& outCy)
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
bool MouseToParentFrame(const UiRectView& v, const uilayout::UIResolved& parentFrame, float k, const ImVec2& mouse,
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

bool InsideImage(const UiRectView& v, const ImVec2& p)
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

// 四角形の周を、画面 px で固定の周期の点線で描く。周期は辺をまたいで続ける (短い辺でも描く / 空けるが交互に出る)
void DrawDashedQuad(ImDrawList* dl, const ImVec2 q[4], ImU32 color, float thickness)
{
    float along = 0.0f; // 周に沿った道のり
    for (int i = 0; i < 4; ++i) {
        const ImVec2& a = q[i];
        const ImVec2& b = q[(i + 1) % 4];
        const float len = Dist(a, b);
        if (len < 1e-3f) {
            continue;
        }
        const ImVec2 dir((b.x - a.x) / len, (b.y - a.y) / len);
        float t = 0.0f;
        while (t < len) {
            const float phase = std::fmod(along + t, kDashOnPx + kDashOffPx);
            if (phase < kDashOnPx) {
                const float t1 = std::min(len, t + (kDashOnPx - phase));
                dl->AddLine(ImVec2(a.x + dir.x * t, a.y + dir.y * t), ImVec2(a.x + dir.x * t1, a.y + dir.y * t1), color, thickness);
                t = t1;
            } else {
                t += (kDashOnPx + kDashOffPx) - phase;
            }
        }
        along += len;
    }
}

// リサイズのハンドルの画面位置 (角は corner、辺は edgeMid)
ImVec2 ResizeHandleScreenPos(const UiRectGeometry& g, Handle handle)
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

// アンカーの三角 i の 3 頂点 (先端 = アンカー点。残り 2 点は親フレームの横・縦の外向きへ開く)
void AnchorTriangle(const UiRectGeometry& g, int i, ImVec2 out[3])
{
    const ImVec2& a = g.anchorApex[i];
    const ImVec2& ox = g.anchorOutX[i];
    const ImVec2& oy = g.anchorOutY[i];
    out[0] = a;
    out[1] = ImVec2(a.x + (ox.x + oy.x * kAnchorTipRatio) * kAnchorLengthPx, a.y + (ox.y + oy.y * kAnchorTipRatio) * kAnchorLengthPx);
    out[2] = ImVec2(a.x + (oy.x + ox.x * kAnchorTipRatio) * kAnchorLengthPx, a.y + (oy.y + ox.y * kAnchorTipRatio) * kAnchorLengthPx);
}

// 三角形 (画面 px) の内側か
bool InsideTriangle(const ImVec2 t[3], const ImVec2& p)
{
    const ImVec2 quad[4] = { t[0], t[1], t[2], t[2] };
    return InsideQuad(quad, p);
}

// カーソルが乗っているアンカーの三角。三角は 1 点に集まっていても個別に掴める (重なれば中心が近い方)。
// 4 点が 1 点に集まっているとき、三角の外で中心から kAnchorCenterHitPx 以内は AnchorAll (4 値をまとめて動かす)。
// 割れているときは、三角の内側か先端 kAnchorApexHitPx 以内で最寄りの三角。無ければ None
Handle HitAnchor(const UiRectGeometry& g, const ImVec2& mouse)
{
    constexpr Handle kAnchorHandles[4] = { Handle::AnchorTL, Handle::AnchorTR, Handle::AnchorBR, Handle::AnchorBL };
    constexpr float kCollapsedPx = 1.0f; // 4 つの先端がこれ以内なら「集まっている」
    bool collapsed = true;
    for (int i = 1; i < 4; ++i) {
        collapsed = collapsed && Dist(g.anchorApex[0], g.anchorApex[i]) <= kCollapsedPx;
    }
    Handle best = Handle::None;
    float bestDist = 1e9f;
    for (int i = 0; i < 4; ++i) {
        ImVec2 t[3];
        AnchorTriangle(g, i, t);
        if (!InsideTriangle(t, mouse) && (collapsed || Dist(mouse, g.anchorApex[i]) > kAnchorApexHitPx)) {
            continue;
        }
        const ImVec2 centroid((t[0].x + t[1].x + t[2].x) / 3.0f, (t[0].y + t[1].y + t[2].y) / 3.0f);
        const float d = Dist(mouse, centroid);
        if (d < bestDist) {
            bestDist = d;
            best = kAnchorHandles[i];
        }
    }
    if (best == Handle::None && collapsed && Dist(mouse, g.anchorApex[0]) <= kAnchorCenterHitPx) {
        best = Handle::AnchorAll;
    }
    return best;
}

int AnchorIndex(Handle h)
{
    return (h == Handle::AnchorAll) ? 0 : static_cast<int>(h) - static_cast<int>(Handle::AnchorTL);
}


} // namespace uirecttool
} // namespace mye
