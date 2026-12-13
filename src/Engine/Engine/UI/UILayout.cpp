#include "Engine/Engine/UI/UILayout.h"

#include <cmath>

#include "Engine/Core/Ecs/ComponentRegistry.h" // kComponentScriptState (UI 専用判定)
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/Rendering/CameraSelect.h" // M101: カメラの選び方 (RenderSystem と共通)
#include "Engine/Engine/Rendering/RenderSystem.h" // PrevWorldStore (描画補間 M36b)
#include "Engine/Renderer/Pipeline/PixelPerfect2D.h" // M94v: ピクセルパーフェクトの orthoSize
#include "Engine/Engine/UI/UILayoutGroup.h" // M75e: 自動レイアウト
#include "Engine/Engine/UI/UIWidgets.h"     // M75f: Slider の fill / handle のアンカー
#include "Engine/Platform/Input.h" // InputSnapshot (M75b: CanvasOfInput)

namespace mye {
namespace uilayout {
namespace {

// 壊れたデータ (親循環など) でも必ず停止する上限。正常なシーンの UI 階層はこれより浅い
constexpr int kMaxDepth = 64;

// UI ノードか (RectTransform / UIElement / UICanvas のどれかを持つ)。RectTransform だけの空ノードも
// 階層の基準になる。★UICanvas だけのノードも含める (含めないと Canvas の子が既定キャンバスへ落ちる)
bool IsUiNode(World& world, EntityID e)
{
    return world.GetComponent<UIElementComponent>(e) != nullptr
        || world.GetComponent<RectTransformComponent>(e) != nullptr
        || world.GetComponent<UICanvasComponent>(e) != nullptr;
}

// ---- 決定論の ln / exp (M75c: Canvas Scaler の Match) ----
// UCRT の log / pow は CPU (FMA3 の有無) で経路が変わるので、四則演算と frexp / ldexp / floor だけで
// 組んだ double の級数で解く (キャンバス寸法と倍率は sim のヒットテストに入る)。
// ★加算順を変えない (順序が変わると ULP が動く)
constexpr double kLn2 = 0.69314718055994530942;

double DetLn(double x) // x > 0
{
    int e = 0;
    double m = std::frexp(x, &e); // x = m * 2^e、m は [0.5, 1)
    if (m < 0.70710678118654752440) {
        m *= 2.0; // [sqrt(0.5), sqrt(2)) へ寄せて級数を速くする (|z| <= 0.172)
        --e;
    }
    // ln(m) = 2 atanh(z)、z = (m-1)/(m+1)
    const double z = (m - 1.0) / (m + 1.0);
    const double z2 = z * z;
    double term = z;
    double sum = 0.0;
    for (int k = 1; k <= 41; k += 2) {
        sum += term / static_cast<double>(k);
        term *= z2;
    }
    return 2.0 * sum + static_cast<double>(e) * kLn2;
}

double DetExp(double y)
{
    // 画面/基準の比は実用上 1e-4〜1e4 = |y| < 10。壊れた入力でも ldexp が溢れないよう抑える
    y = (y < -600.0) ? -600.0 : (y > 600.0) ? 600.0 : y;
    const double kf = std::floor(y / kLn2 + 0.5);
    const double r = y - kf * kLn2; // |r| <= ln2/2
    double term = 1.0;
    double sum = 1.0;
    for (int n = 1; n <= 30; ++n) {
        term *= r / static_cast<double>(n);
        sum += term;
    }
    return std::ldexp(sum, static_cast<int>(kf));
}

// 既定キャンバスの解き方。起動時に SetDefaultCanvasReference が 1 回だけ書く (UILayout.h)
CanvasDesc g_defaultCanvasDesc = {};

// 最寄りの UI ノード祖先 (間の非 UI ノードは読み飛ばす)。無ければ kNullEntity
EntityID FindUIParent(World& world, EntityID e)
{
    EntityID p = world.GetParent(e);
    for (int guard = 0; guard < kMaxDepth && p != kNullEntity; ++guard) {
        if (IsUiNode(world, p)) {
            return p;
        }
        p = world.GetParent(p);
    }
    return kNullEntity;
}

} // namespace

double DetPow(double base, double exponent)
{
    return DetExp(exponent * DetLn(base));
}

// 「UI 専用オブジェクト」判定 (ワールド追従の基準)。
// 許容 = 基本 4 種 + エディタ帳簿 (FileId/Active/Prefab*) + スクリプト状態 (kComponentScriptState) +
// UI コンポーネント群 (kComponentUiAux)。それ以外の実体コンポーネント (メッシュ / コライダー / ライト等) を
// 1 つでも持てば「3D オブジェクト」= その上の UIElement はオブジェクトに追従する。
// ★UI コンポーネントを足したら kComponentUiAux を付ける (忘れると screen UI がワールド追従に落ちて消える)
bool IsUiOnlyEntity(World& world, EntityID e)
{
    const Archetype* arch = world.GetArchetype(e);
    if (!arch) {
        return true;
    }
    const ComponentRegistry& reg = ComponentRegistry::Get();
    for (const ComponentTypeId t : arch->Types()) {
        if (t == NameComponent::sTypeId || t == LocalTransform::sTypeId
            || t == WorldMatrixComponent::sTypeId || t == HierarchyComponent::sTypeId
            || t == FileIdComponent::sTypeId || t == ActiveComponent::sTypeId
            || t == PrefabInstanceComponent::sTypeId || t == PrefabLinkComponent::sTypeId
            // M76k: 汎用タグは「名前」と同じくオブジェクト固有の印であって実体ではない。
            // ここに足さないと、UI 要素にタグを 1 個付けただけで screen UI がワールド追従へ落ちる
            || t == TagComponent::sTypeId) {
            continue;
        }
        if (t < reg.Count()
            && (reg.Desc(t).flags & (kComponentScriptState | kComponentUiAux)) != 0) {
            continue; // C++/C# スクリプト状態と UI の脇役は UI ロジックの一部扱い
        }
        return false;
    }
    return true;
}

namespace {

// ワールド追従の基準点を解決して base (0 サイズ矩形 = 射影点) と out.scale を書く。
// 戻り値: 追従したか (false = screen 基準へ)。追従したが描けない
// (コンテキスト無し / カメラ背面でクランプ OFF) ときは out.visible=false。
// ★射影は scalar 演算のみ (sim レーンも通る。SIMD を混ぜると Debug/Release でビットが割れる)
// el は UIElement (無ければ nullptr = RectTransform だけのノード。クランプ/距離スケール無し)
bool ResolveWorldBase(World& world, EntityID e, const UIElementComponent* el, int screenW,
                      int screenH, const UIWorldContext* wc, UIRect& base, UIResolved& out)
{
    if (IsUiOnlyEntity(world, e)) {
        return false; // UI 専用オブジェクト = 画面 UI
    }
    const auto* wm = world.GetComponent<WorldMatrixComponent>(e);
    if (!wm) {
        return false;
    }
    if (!wc) {
        out.visible = false; // カメラ情報なし = world UI は描けない/押せない
        return true;
    }
    float px = wm->value._41;
    float py = wm->value._42;
    float pz = wm->value._43;
    // 描画補間 (M36b): メッシュと同じ prevWorld と alpha で位置だけ lerp する
    // (射影が食うのは平行移動のみ)。sim レーンは prevWorld=nullptr = 補間なし
    if (wc->prevWorld && wc->alpha < 1.0f) {
        if (const DirectX::XMFLOAT4X4* pm = wc->prevWorld->Get(e)) {
            px = pm->_41 + (px - pm->_41) * wc->alpha;
            py = pm->_42 + (py - pm->_42) * wc->alpha;
            pz = pm->_43 + (pz - pm->_43) * wc->alpha;
        }
    }
    const DirectX::XMFLOAT4X4& m = wc->viewProj;
    const float cx = px * m._11 + py * m._21 + pz * m._31 + m._41;
    const float cy = px * m._12 + py * m._22 + pz * m._32 + m._42;
    const float cw = px * m._14 + py * m._24 + pz * m._34 + m._44;
    const bool behind = cw <= 1e-4f; // ほぼカメラ面上もまとめて背面扱い (ゼロ除算防止)
    const bool clamp = el && el->clampToScreen;
    if (!std::isfinite(cw) || std::abs(cw) <= 1e-4f) {
        out.visible = false;
        return true;
    }
    if (behind && !clamp) {
        out.visible = false;
        return true;
    }
    // 背面は |w| で射影すると中心対称の裏側に出るので反転して「後ろ方向の画面端」へ向ける
    // (クランプ ON の背面はオフスクリーンインジケータ的に端へ貼り付く)
    const float aw = behind ? -cw : cw;
    float fx = cx / aw;
    float fy = cy / aw;
    if (behind) {
        fx = -fx;
        fy = -fy;
    }
    base.x = (fx * 0.5f + 0.5f) * static_cast<float>(screenW);
    base.y = (1.0f - (fy * 0.5f + 0.5f)) * static_cast<float>(screenH); // NDC は y 上向き
    base.w = 0.0f; // 0 サイズ矩形 = anchor 9-grid はどれも射影点そのもの
    base.h = 0.0f;
    if (el && el->distanceScale) {
        const float refD = (el->distanceRef > 0.0f) ? el->distanceRef : 1.0f;
        const float d = (cw > 1e-3f) ? cw : 1e-3f; // 透視射影の w = ビュー空間深度 ~ 距離
        out.scale = refD / d;
    }
    return true;
}

UIResolved ResolveImpl(World& world, EntityID e, int screenW, int screenH,
                       const UIWorldContext* wc, int depth, LayoutScratch& scratch)
{
    UIResolved out;
    // M75c: Canvas を持つ要素は RectTransform に依らず常にキャンバス全面。祖先は別のキャンバスなので辿らない
    if (world.GetComponent<UICanvasComponent>(e) != nullptr) {
        const CanvasInfo c = CanvasOfEntity(world, e, screenW, screenH);
        out.rect = { 0.0f, 0.0f, static_cast<float>(c.w), static_cast<float>(c.h) };
        return out;
    }
    const auto* el = world.GetComponent<UIElementComponent>(e);
    const auto* rtp = world.GetComponent<RectTransformComponent>(e);
    if (!el && !rtp) {
        out.visible = false;
        return out;
    }
    // RectTransform 無し (スクリプトが UIElement だけ AddComponent した等) は既定値で解く —
    // 既定は旧形式 UIElement の既定と同値 (左上・pivot 0・160x40)
    static const RectTransformComponent kDefaultRt = {};
    const RectTransformComponent& rt = rtp ? *rtp : kDefaultRt;
    UIRect base = { 0, 0, static_cast<float>(screenW), static_cast<float>(screenH) };
    bool worldRoot = false;
    bool parentResolved = false;
    UIResolved parent;
    EntityID parentE = kNullEntity;
    if (rt.basis == 0 && depth < kMaxDepth) {
        const EntityID p = FindUIParent(world, e);
        if (p != kNullEntity) {
            parentE = p;
            parent = ResolveImpl(world, p, screenW, screenH, wc, depth + 1, scratch);
            if (!parent.visible) {
                out.visible = false; // 親 (world 追従) が背面 → 子ごと消える
                return out;
            }
            base = parent.rect; // 親の未回転矩形。回転は親の xform が持つ
            out.scale = parent.scale; // 距離スケールは子のオフセット/サイズにも掛かる
            parentResolved = true;
        }
    }
    if (!parentResolved) {
        // basis=1 (キャンバス) で明示 Canvas の下にいるなら、その Canvas の全面が基準 (M75c)。
        // basis=0 で UI 祖先が無い要素は Canvas の下にいない (Canvas は UI ノード) ので探さない
        const EntityID canvasE = (rt.basis != 0) ? FindCanvas(world, e) : kNullEntity;
        if (canvasE != kNullEntity) {
            const CanvasInfo c = CanvasOfEntity(world, canvasE, screenW, screenH);
            base = { 0.0f, 0.0f, static_cast<float>(c.w), static_cast<float>(c.h) };
        } else {
            // basis=0 で UI 祖先なし、または basis=1 (既定キャンバス) —
            // 「UI 専用でないオブジェクト」に付いた UIElement はそのオブジェクトへ追従する
            worldRoot = ResolveWorldBase(world, e, el, screenW, screenH, wc, base, out);
            if (!out.visible) {
                return out;
            }
        }
    }
    // M75e: 親が Layout Group で自分が並べられる子なら、RectTransform の代わりに配置結果を使う。
    // そうでなければ RectTransform で解く (ContentSizeFitter があれば sizeDelta だけ中身に合わせる)。
    // ★Group も Fitter も無い要素は下の RectFromTransform(rt, ...) だけを通る
    UIRect r;
    if (!(parentResolved
          && ResolveLayoutChild(world, parentE, e, base, out.scale, scratch, r))) {
        // M75f: Slider の fillRect / handleRect はアンカーを value から導く (RectTransform へは書かない)。
        // M75g: Scrollbar のつまみ / ScrollRect の中身 / Dropdown の一覧の高さも同じ口で導く。
        // ウィジェットの無い要素は rt をそのまま使う
        RectTransformComponent slid;
        const RectTransformComponent& use =
            (rtp != nullptr && uiwidgets::WidgetDrivenTransform(world, e, rt, slid)) ? slid : rt;
        RectTransformComponent fitted;
        if (ApplyContentSizeFitter(world, e, use, base, out.scale, scratch, fitted)) {
            r = RectFromTransform(fitted, base, out.scale);
        } else {
            r = RectFromTransform(use, base, out.scale);
        }
    }
    if (worldRoot && el && el->clampToScreen) {
        // 矩形が画面内へ収まるよう平行移動 (画面より大きい軸は左/上端起点)。
        // 子 (basis=0) は親の解決済み矩形基準なので一緒に付いてくる
        const float sw = static_cast<float>(screenW);
        const float sh = static_cast<float>(screenH);
        if (r.x + r.w > sw) {
            r.x = sw - r.w;
        }
        if (r.y + r.h > sh) {
            r.y = sh - r.h;
        }
        if (r.x < 0.0f) {
            r.x = 0.0f;
        }
        if (r.y < 0.0f) {
            r.y = 0.0f;
        }
    }
    out.rect = r;

    // ---- 回転 / スケール (M75a)。恒等ゲート: 自分も祖先も恒等なら xform を一切作らない ----
    if (parentResolved && parent.hasXform) {
        out.hasXform = true;
        out.xform = parent.xform;
    }
    const bool identity = rt.rotation == 0.0f && rt.scale.x == 1.0f && rt.scale.y == 1.0f;
    if (!identity) {
        // ローカル: pivot を中心に S → R。y 下向きなので標準の回転行列が「画面上で時計回り」になる。
        // sin/cos は <cmath> の float 版 (BuildSimWorldContext の std::tan と同じ扱い)
        const float rad = rt.rotation * (3.14159265358979323846f / 180.0f);
        const float cs = std::cos(rad);
        const float sn = std::sin(rad);
        UIXform l;
        l.a = cs * rt.scale.x;
        l.b = sn * rt.scale.x;
        l.c = -sn * rt.scale.y;
        l.d = cs * rt.scale.y;
        const float px = r.x + rt.pivot.x * r.w;
        const float py = r.y + rt.pivot.y * r.h;
        l.tx = px - (l.a * px + l.c * py);
        l.ty = py - (l.b * px + l.d * py);
        if (out.hasXform) {
            // 合成 = 親 ∘ ローカル (ローカルを先に掛ける)
            const UIXform& pm = out.xform;
            UIXform m;
            m.a = pm.a * l.a + pm.c * l.b;
            m.b = pm.b * l.a + pm.d * l.b;
            m.c = pm.a * l.c + pm.c * l.d;
            m.d = pm.b * l.c + pm.d * l.d;
            m.tx = pm.a * l.tx + pm.c * l.ty + pm.tx;
            m.ty = pm.b * l.tx + pm.d * l.ty + pm.ty;
            out.xform = m;
        } else {
            out.xform = l;
            out.hasXform = true;
        }
    }
    return out;
}

} // namespace

bool HasUiAncestor(World& world, EntityID e)
{
    return FindUIParent(world, e) != kNullEntity;
}

RectTransformComponent FromLegacyRect(int anchor, float x, float y, float w, float h, int space,
                                      bool hasUiAncestor)
{
    RectTransformComponent rt;
    const int a = (anchor < 0) ? 0 : (anchor > 8) ? 8 : anchor;
    float ax = 0.0f, ay = 0.0f;
    AnchorPreset(a, ax, ay);
    rt.anchorMin = { ax, ay };
    rt.anchorMax = { ax, ay };
    rt.pivot = { 0.0f, 0.0f }; // 旧意味論: 左上をアンカー点 + オフセットへ
    rt.anchoredPosition = { x, y };
    rt.sizeDelta = { w, h };
    rt.rotation = 0.0f;
    rt.scale = { 1.0f, 1.0f };
    // space=1 (親矩形基準) → 親。space=0 (画面基準) → UI 祖先の下にいるなら basis=1 (キャンバス) を明示。
    // ルートは basis=0 (結果は同じキャンバス。後で親の下へ動かしたときに付いてくる)
    rt.basis = (space == 1) ? 0 : (hasUiAncestor ? 1 : 0);
    return rt;
}

UIRect RectFromTransform(const RectTransformComponent& rt, const UIRect& base, float scale)
{
    // ★加算順が正本 (UILayout.h の説明)。一致アンカー・pivot 0 では
    //   w = 0 + sizeDelta*scale、x = (base.x + base.w*a) + pos*scale - 0 で旧式と同ビット
    UIRect r;
    r.w = base.w * (rt.anchorMax.x - rt.anchorMin.x) + rt.sizeDelta.x * scale;
    r.h = base.h * (rt.anchorMax.y - rt.anchorMin.y) + rt.sizeDelta.y * scale;
    r.x = (base.x + base.w * rt.anchorMin.x) + rt.anchoredPosition.x * scale
        - rt.pivot.x * (rt.sizeDelta.x * scale);
    r.y = (base.y + base.h * rt.anchorMin.y) + rt.anchoredPosition.y * scale
        - rt.pivot.y * (rt.sizeDelta.y * scale);
    return r;
}

RectSolve RectToTransform(const UIRect& rect, const UIRect& parentRect, DirectX::XMFLOAT2 anchorMin,
                          DirectX::XMFLOAT2 anchorMax, DirectX::XMFLOAT2 pivot, float scale)
{
    const float s = (scale > 0.0f) ? scale : 1.0f;
    RectSolve out;
    // w = base.w * (max - min) + sd * s / x = (base.x + base.w * min) + ap * s - pivot * (sd * s) の逆
    out.sizeDelta.x = (rect.w - parentRect.w * (anchorMax.x - anchorMin.x)) / s;
    out.sizeDelta.y = (rect.h - parentRect.h * (anchorMax.y - anchorMin.y)) / s;
    out.anchoredPosition.x = (rect.x - (parentRect.x + parentRect.w * anchorMin.x)) / s + pivot.x * out.sizeDelta.x;
    out.anchoredPosition.y = (rect.y - (parentRect.y + parentRect.h * anchorMin.y)) / s + pivot.y * out.sizeDelta.y;
    return out;
}

void ApplyAnchorPreset(RectTransformComponent& rt, int presetCol, int presetRow, bool setPivot, bool setPosition,
                       const UIRect& resolvedRect, const UIRect& parentRect, float scale)
{
    // 列・行 → アンカーと pivot (y は下向き: 上 = 0)。伸縮 (3) はアンカーが 0..1、pivot は 0.5
    const auto axisValue = [](int index) { return (index == 1) ? 0.5f : (index == 2) ? 1.0f : 0.0f; };
    const float minX = axisValue(presetCol);
    const float minY = axisValue(presetRow);
    const DirectX::XMFLOAT2 anchorMin = { minX, minY };
    const DirectX::XMFLOAT2 anchorMax = { (presetCol == 3) ? 1.0f : minX, (presetRow == 3) ? 1.0f : minY };
    const DirectX::XMFLOAT2 pivot = setPivot
        ? DirectX::XMFLOAT2{ (presetCol == 3) ? 0.5f : minX, (presetRow == 3) ? 0.5f : minY }
        : rt.pivot;

    const RectSolve solve = RectToTransform(resolvedRect, parentRect, anchorMin, anchorMax, pivot, scale);
    // 逆算の桁落ちで値が揺れないよう、見た目に影響しない差 (1e-3 未満) は元の値を保つ
    constexpr float kKeepEpsilon = 1e-3f;
    const auto keep = [](float original, float computed) {
        return (std::fabs(computed - original) < kKeepEpsilon) ? original : computed;
    };
    DirectX::XMFLOAT2 position = { keep(rt.anchoredPosition.x, solve.anchoredPosition.x),
                                   keep(rt.anchoredPosition.y, solve.anchoredPosition.y) };
    DirectX::XMFLOAT2 size = { keep(rt.sizeDelta.x, solve.sizeDelta.x), keep(rt.sizeDelta.y, solve.sizeDelta.y) };
    if (setPosition) {
        // 固定軸: pivot をアンカー点へ (大きさは解決済みの矩形のまま)。伸縮軸: 親の端いっぱい (余白 0)
        position = { 0.0f, 0.0f };
        if (presetCol == 3) {
            size.x = 0.0f;
        }
        if (presetRow == 3) {
            size.y = 0.0f;
        }
    }
    rt.anchorMin = anchorMin;
    rt.anchorMax = anchorMax;
    rt.pivot = pivot;
    rt.anchoredPosition = position;
    rt.sizeDelta = size;
}

void ApplyNativeSize(RectTransformComponent& rt, float width, float height)
{
    rt.anchorMax = rt.anchorMin;
    rt.sizeDelta = { width, height };
}

bool ResolveParentFrame(World& world, EntityID e, int screenW, int screenH, const UIWorldContext* wc,
                        LayoutScratch* scratch, UIResolved& out)
{
    out = UIResolved{};
    if (world.GetComponent<UICanvasComponent>(e) != nullptr) {
        return false;
    }
    const auto* el = world.GetComponent<UIElementComponent>(e);
    const auto* rtp = world.GetComponent<RectTransformComponent>(e);
    if (el == nullptr && rtp == nullptr) {
        return false;
    }
    static const RectTransformComponent kDefaultRt = {};
    const RectTransformComponent& rt = rtp ? *rtp : kDefaultRt;
    LayoutScratch local;
    LayoutScratch& sc = scratch ? *scratch : local;
    // ★ResolveImpl の基準の決め方と同じ順 (親 → 明示キャンバス → 画面)
    if (rt.basis == 0) {
        const EntityID p = FindUIParent(world, e);
        if (p != kNullEntity) {
            out = ResolveImpl(world, p, screenW, screenH, wc, 1, sc);
            return out.visible;
        }
    }
    const EntityID canvasE = (rt.basis != 0) ? FindCanvas(world, e) : kNullEntity;
    if (canvasE != kNullEntity) {
        const CanvasInfo c = CanvasOfEntity(world, canvasE, screenW, screenH);
        out.rect = { 0.0f, 0.0f, static_cast<float>(c.w), static_cast<float>(c.h) };
        return true;
    }
    if (!IsUiOnlyEntity(world, e)) {
        return false; // ワールド追従の根は射影点が基準 (画面 UI の編集対象ではない)
    }
    out.rect = { 0.0f, 0.0f, static_cast<float>(screenW), static_cast<float>(screenH) };
    return true;
}

bool InvertXform(const UIXform& m, UIXform& out)
{
    const float det = m.a * m.d - m.b * m.c;
    if (std::fabs(det) < 1e-12f) {
        out = UIXform{};
        return false;
    }
    const float id = 1.0f / det;
    out.a = m.d * id;
    out.b = -m.b * id;
    out.c = -m.c * id;
    out.d = m.a * id;
    out.tx = -(out.a * m.tx + out.c * m.ty);
    out.ty = -(out.b * m.tx + out.d * m.ty);
    return true;
}

UIRect XformAabb(const UIXform& m, const UIRect& r)
{
    float xs[4], ys[4];
    XformPoint(m, r.x, r.y, xs[0], ys[0]);
    XformPoint(m, r.x + r.w, r.y, xs[1], ys[1]);
    XformPoint(m, r.x + r.w, r.y + r.h, xs[2], ys[2]);
    XformPoint(m, r.x, r.y + r.h, xs[3], ys[3]);
    float x0 = xs[0], x1 = xs[0], y0 = ys[0], y1 = ys[0];
    for (int i = 1; i < 4; ++i) {
        x0 = (xs[i] < x0) ? xs[i] : x0;
        x1 = (xs[i] > x1) ? xs[i] : x1;
        y0 = (ys[i] < y0) ? ys[i] : y0;
        y1 = (ys[i] > y1) ? ys[i] : y1;
    }
    return { x0, y0, x1 - x0, y1 - y0 };
}

CanvasInfo CanvasSize(int screenW, int screenH, const CanvasDesc& desc)
{
    const int refW = (desc.referenceW > 0) ? desc.referenceW : kCanvasRefW;
    const int refH = (desc.referenceH > 0) ? desc.referenceH : kCanvasRefH;
    CanvasInfo c;
    c.scale = 1.0f;
    c.w = refW;
    c.h = refH;
    if (screenW <= 0 || screenH <= 0) {
        return c; // 退化した画面 (最小化など) は基準解像度そのままに倒す
    }
    const float sx = static_cast<float>(screenW) / static_cast<float>(refW);
    const float sy = static_cast<float>(screenH) / static_cast<float>(refH);
    float s = (sx < sy) ? sx : sy; // Expand = min。★16:9 では sx と sy が同じ float になる
    if (desc.scaleMode == kScaleShrink) {
        s = (sx > sy) ? sx : sy;
    } else if (desc.scaleMode == kScaleMatch) {
        const float m = desc.match;
        if (sx == sy || !(m > 0.0f)) {
            s = sx; // 基準と同じアスペクト (3 モードが一致) / 幅に合わせる / NaN
        } else if (m >= 1.0f) {
            s = sy; // 高さに合わせる
        } else {
            // Unity: pow(2, lerp(log2 sx, log2 sy, m)) = exp((1-m) ln sx + m ln sy)
            const double md = static_cast<double>(m);
            s = static_cast<float>(DetExp((1.0 - md) * DetLn(static_cast<double>(sx))
                                          + md * DetLn(static_cast<double>(sy))));
        }
    }
    c.scale = s;
    c.w = static_cast<int>(std::lroundf(static_cast<float>(screenW) / c.scale));
    c.h = static_cast<int>(std::lroundf(static_cast<float>(screenH) / c.scale));
    return c;
}

CanvasInfo CanvasSize(int screenW, int screenH)
{
    return CanvasSize(screenW, screenH, g_defaultCanvasDesc);
}

void SetDefaultCanvasReference(int referenceW, int referenceH)
{
    g_defaultCanvasDesc.referenceW = (referenceW > 0) ? referenceW : kCanvasRefW;
    g_defaultCanvasDesc.referenceH = (referenceH > 0) ? referenceH : kCanvasRefH;
}

const CanvasDesc& DefaultCanvasDesc()
{
    return g_defaultCanvasDesc;
}

EntityID FindCanvas(World& world, EntityID e)
{
    EntityID p = e;
    for (int guard = 0; guard <= kMaxDepth && p != kNullEntity; ++guard) {
        if (world.GetComponent<UICanvasComponent>(p) != nullptr) {
            return p;
        }
        p = world.GetParent(p);
    }
    return kNullEntity;
}

CanvasInfo CanvasOfEntity(World& world, EntityID canvas, int defaultW, int defaultH)
{
    CanvasInfo same;
    same.scale = 1.0f;
    same.w = defaultW;
    same.h = defaultH;
    const auto* cv =
        (canvas != kNullEntity) ? world.GetComponent<UICanvasComponent>(canvas) : nullptr;
    if (cv == nullptr) {
        return same;
    }
    const CanvasDesc& def = g_defaultCanvasDesc;
    CanvasDesc d;
    d.referenceW = (cv->referenceW > 0) ? cv->referenceW : def.referenceW;
    d.referenceH = (cv->referenceH > 0) ? cv->referenceH : def.referenceH;
    d.scaleMode = (cv->scaleMode == kScaleShrink || cv->scaleMode == kScaleMatch) ? cv->scaleMode
                                                                                  : kScaleExpand;
    d.match = cv->match;
    // ★既定と同じ解き方の Canvas は既定キャンバスそのもの。数学的にも s' = 1 だが、defaultW/H に
    //   CanvasSize の出力でない値 (セルフテストの 1000x800 等) が来ても恒等になるよう明示する
    if (d.scaleMode == kScaleExpand && d.referenceW == def.referenceW
        && d.referenceH == def.referenceH) {
        return same;
    }
    return CanvasSize(defaultW, defaultH, d);
}

int32_t CanvasSortOrder(World& world, EntityID canvas)
{
    const auto* cv =
        (canvas != kNullEntity) ? world.GetComponent<UICanvasComponent>(canvas) : nullptr;
    return cv ? cv->sortOrder : 0;
}

CanvasInfo CanvasOfInput(const InputSnapshot& in)
{
    // 未確定 (0) は CanvasSize の退化経路へそのまま流す = 基準解像度 + scale 1
    return CanvasSize(in.surfW, in.surfH);
}

UIResolved Resolve(World& world, EntityID e, int screenW, int screenH, const UIWorldContext* wc,
                   LayoutScratch* scratch)
{
    if (scratch != nullptr) {
        return ResolveImpl(world, e, screenW, screenH, wc, 0, *scratch);
    }
    LayoutScratch local; // 空の vector 3 本 = Layout の無いシーンでは確保も起きない
    return ResolveImpl(world, e, screenW, screenH, wc, 0, local);
}

bool BuildSimWorldContext(World& world, int screenW, int screenH, UIWorldContext& out)
{
    // カメラ選択は RenderSystem と同一規則: 走査順で最初のカメラ、isPrimary が出たら確定
    // (アーキタイプ内 return は RenderSystem の実装と同じ = 同じ結果を選ぶ)
    // M101: sim 側なのでレーンは常に 0 (マシンごとに違う値を使うと sim が分かれる)
    CameraComponent cam = {};
    EntityID camEntity = kNullEntity;
    DirectX::XMFLOAT4X4 cw = {};
    const bool found = camselect::ForEachCameraPick(world, 0u, [&](Archetype& arch, uint32_t row) {
        cam = *static_cast<const CameraComponent*>(arch.GetPtr(arch.FindTypeIndex(CameraComponent::sTypeId), row));
        camEntity = arch.EntityAt(row);
        cw = static_cast<const WorldMatrixComponent*>(
                 arch.GetPtr(arch.FindTypeIndex(WorldMatrixComponent::sTypeId), row))->value;
    });
    if (!found) {
        return false;
    }
    // view = inverse(cameraWorld)。scalar の一般 3x3 逆行列 (スケール/シア込みで正しい) +
    // 平行移動は -t·inv3。SIMD (XMMatrixInverse) は使わない (sim レーンの決定論)
    const float a11 = cw._11, a12 = cw._12, a13 = cw._13;
    const float a21 = cw._21, a22 = cw._22, a23 = cw._23;
    const float a31 = cw._31, a32 = cw._32, a33 = cw._33;
    const float det = a11 * (a22 * a33 - a23 * a32) - a12 * (a21 * a33 - a23 * a31)
        + a13 * (a21 * a32 - a22 * a31);
    if (std::fabs(det) < 1e-12f) {
        return false; // 縮退カメラ行列
    }
    const float id = 1.0f / det;
    const float v11 = (a22 * a33 - a23 * a32) * id;
    const float v12 = (a13 * a32 - a12 * a33) * id;
    const float v13 = (a12 * a23 - a13 * a22) * id;
    const float v21 = (a23 * a31 - a21 * a33) * id;
    const float v22 = (a11 * a33 - a13 * a31) * id;
    const float v23 = (a13 * a21 - a11 * a23) * id;
    const float v31 = (a21 * a32 - a22 * a31) * id;
    const float v32 = (a12 * a31 - a11 * a32) * id;
    const float v33 = (a11 * a22 - a12 * a21) * id;
    const float tx = cw._41, ty = cw._42, tz = cw._43;
    const float vtx = -(tx * v11 + ty * v21 + tz * v31);
    const float vty = -(tx * v12 + ty * v22 + tz * v32);
    const float vtz = -(tx * v13 + ty * v23 + tz * v33);
    const float aspect = (screenH > 0)
        ? static_cast<float>(screenW) / static_cast<float>(screenH) : 1.0f;
    // viewProj = view * proj。proj の疎性を手展開する。
    // 透視 (XMMatrixPerspectiveFovLH と同式): 列 1=xs / 2=ys / 3=zs,+w / 4=z
    // 正射影 (XMMatrixOrthographicLH と同式、w 列は 0・o_44 = 1): xs = 1/(orthoSize*aspect), ys = 1/orthoSize
    const bool ortho = cam.orthographic;
    float xs = 0.0f, ys = 0.0f, zs = 0.0f;
    if (ortho) {
        // M94v: PixelPerfectCamera2D があれば画面に見える範囲の半高 (RenderSystem と同じ Compute)
        float orthoSize = cam.orthoSize;
        if (const auto* pp = world.GetComponent<PixelPerfectCamera2DComponent>(camEntity)) {
            pixelperfect2d::Settings s;
            s.assetsPPU = pp->assetsPPU;
            s.refResolutionX = pp->refResolutionX;
            s.refResolutionY = pp->refResolutionY;
            s.upscaleRT = pp->upscaleRT;
            orthoSize = pixelperfect2d::Compute(screenW, screenH, s).viewOrthoSize;
        }
        xs = 1.0f / (orthoSize * aspect);
        ys = 1.0f / orthoSize;
        zs = 1.0f / (cam.farZ - cam.nearZ);
    } else {
        const float fovY = cam.fovYDeg * (3.14159265358979323846f / 180.0f);
        ys = 1.0f / std::tan(fovY * 0.5f);
        xs = ys / aspect;
        zs = cam.farZ / (cam.farZ - cam.nearZ);
    }
    const float wv = ortho ? 0.0f : 1.0f; // 透視は w = view.z、正射影は w = 1 (最下行だけ)
    DirectX::XMFLOAT4X4& o = out.viewProj;
    o._11 = v11 * xs; o._12 = v12 * ys; o._13 = v13 * zs;                  o._14 = v13 * wv;
    o._21 = v21 * xs; o._22 = v22 * ys; o._23 = v23 * zs;                  o._24 = v23 * wv;
    o._31 = v31 * xs; o._32 = v32 * ys; o._33 = v33 * zs;                  o._34 = v33 * wv;
    o._41 = vtx * xs; o._42 = vty * ys; o._43 = vtz * zs - cam.nearZ * zs; o._44 = ortho ? 1.0f : vtz;
    out.prevWorld = nullptr; // sim レーンは補間しない (決定論)
    out.alpha = 1.0f;
    return true;
}

UIRect ResolveRect(World& world, EntityID e, int screenW, int screenH, const UIWorldContext* wc,
                   LayoutScratch* scratch)
{
    const UIResolved r = Resolve(world, e, screenW, screenH, wc, scratch);
    if (!r.visible) {
        return UIRect{}; // 非表示は {0,0,0,0} = 「隠れている」表現
    }
    return r.hasXform ? XformAabb(r.xform, r.rect) : r.rect;
}

UIRect ResolveClipRect(World& world, EntityID e, int screenW, int screenH,
                       const UIWorldContext* wc, LayoutScratch* scratch)
{
    // M75c: 全域 = e の属するキャンバス。Canvas の無い要素は {0,0,screenW,screenH} のまま
    const CanvasInfo canvas = CanvasOf(world, e, screenW, screenH);
    UIRect clip = { 0, 0, static_cast<float>(canvas.w), static_cast<float>(canvas.h) };
    if (world.GetComponent<UICanvasComponent>(e) != nullptr) {
        return clip; // Canvas 自身の祖先は別のキャンバス = そのクリップは効かない
    }
    EntityID p = FindUIParent(world, e);
    for (int guard = 0; guard < kMaxDepth && p != kNullEntity; ++guard) {
        const auto* el = world.GetComponent<UIElementComponent>(p);
        if (el && el->clipChildren) {
            clip = Intersect(clip, ResolveRect(world, p, screenW, screenH, wc, scratch));
        }
        if (world.GetComponent<UICanvasComponent>(p) != nullptr) {
            break; // 属するキャンバスより上は別の座標系 (入れ子の Canvas は外側のクリップを受けない)
        }
        if (uiwidgets::IsDropdownTemplate(world, p)) {
            // M75g: ドロップダウンの一覧は外側のクリップを受けない (Unity は一覧を最上位の Canvas へ
            // 作るので、スクロールビューの中のドロップダウンでも一覧が切れない)
            break;
        }
        p = FindUIParent(world, p);
    }
    return clip;
}

UIRect ResolveVisibleRect(World& world, EntityID e, int screenW, int screenH,
                          const UIWorldContext* wc, LayoutScratch* scratch)
{
    if (scratch == nullptr) {
        LayoutScratch local; // 2 回の解決で同じメモを共有する
        return Intersect(ResolveRect(world, e, screenW, screenH, wc, &local),
                         ResolveClipRect(world, e, screenW, screenH, wc, &local));
    }
    return Intersect(ResolveRect(world, e, screenW, screenH, wc, scratch),
                     ResolveClipRect(world, e, screenW, screenH, wc, scratch));
}

} // namespace uilayout
} // namespace mye
