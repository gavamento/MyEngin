#pragma once
// UI 矩形解決の共有実装 (M51e)。D3D 非依存 (UISelfTest がヘッドレスで検証する)。
// 背景: docs/history/audio-acoustic-ui-script.md「UI/UILayout.h」
// UIRenderer (描画) / UIFocusNav / UIHitTest の 3 者が同じ関数で矩形を解く = 描画とヒットテストが
// ズレない。sim レーンからも呼ばれるので、World の状態と引数だけに依存する純関数群
// (ウィンドウ実寸などは読まない)。
//
// ワールド追従はエンティティ構成による自動判定: 「UI 専用オブジェクト」に付いた UIElement は画面 UI、
// それ以外 (メッシュ / コライダー等を持つ) に付いた UIElement はそのオブジェクトの射影点が基準。
// 判定の正本は UILayout.cpp の IsUiOnlyEntity。
#include <DirectXMath.h>

#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

class World;
struct InputSnapshot;
struct UIElementComponent;
struct RectTransformComponent;
struct PrevWorldStore; // RenderSystem.h (描画補間 M36b)。sim レーンは使わない

namespace uilayout {

class LayoutScratch; // UILayoutGroup.h (M75e: 自動レイアウトの呼び出し単位のメモ)

// 解決済みキャンバス矩形 (左上原点)。単位は px ではなくキャンバス単位 (実 px へは CanvasSize().scale を掛ける)
struct UIRect {
    float x = 0, y = 0, w = 0, h = 0;
};

// ---- キャンバス (M70b) ----
// 基準解像度の既定値 (設定が無いときの値)。実効値は project_settings.json の ui.referenceW/H
// (DefaultCanvasDesc)。UI の数値 (x/y/w/h/fontScale/sliceBorder) は基準解像度でのオーサリング値
inline constexpr int kCanvasRefW = 1920;
inline constexpr int kCanvasRefH = 1080;

// Canvas Scaler の Screen Match Mode (M75c)。UICanvasComponent.scaleMode と同じ値
inline constexpr int kScaleExpand = 0; // s = min(sx, sy)。キャンバスは基準より広がる側へ伸びる
inline constexpr int kScaleShrink = 1; // s = max(sx, sy)。キャンバスは基準より狭まる側へ縮む
inline constexpr int kScaleMatch = 2;  // s = sx^(1-m) * sy^m (Unity の対数空間 lerp と同値)

// キャンバスの解き方 (M75c)。3 モードとも「一様スケール + アスペクトで伸びる矩形」で s の決め方だけ違う。
// ★ConstantPixelSize は足さない — キャンバス寸法が画素数の関数になり、sim のヒットテストが画素数に依存する
struct CanvasDesc {
    int referenceW = kCanvasRefW;
    int referenceH = kCanvasRefH;
    int scaleMode = kScaleExpand;
    float match = 0.0f; // kScaleMatch のとき 0 = 幅に合わせる / 1 = 高さに合わせる
};

// キャンバス寸法と、キャンバス → 実 px の一様倍率。
struct CanvasInfo {
    float scale = 1.0f;   // キャンバス単位 → 実 px。縦横で同じ値 (歪ませない)
    int w = kCanvasRefW;  // キャンバス幅 (キャンバス単位)
    int h = kCanvasRefH;  // キャンバス高さ
};

// 基準解像度からは一様スケールだけを取り出し、キャンバス矩形は画面のアスペクトへ伸ばす
// (レターボックス無し。Unity の Canvas Scaler / Scale With Screen Size と同じモデル)。
//   Expand: s = min(w / refW, h / refH)    canvasW = w / s    canvasH = h / s  (int に丸める)
// ★キャンバス寸法はアスペクト比だけの関数 (画素数に依らない)。Expand の式には golden 4 枚の
//   不変が掛かっているので 1 ビットも変えない。
// ★Match の pow / log は CRT を呼ばず UILayout.cpp の double の級数で解く (UCRT は CPU で経路が
//   変わり、2 台のヒットテストが割れうる)。m <= 0 / m >= 1 / sx == sy はべき乗を通さない。
// 正本は desc を取る版。引数無し版は既定キャンバス (DefaultCanvasDesc)
CanvasInfo CanvasSize(int screenW, int screenH, const CanvasDesc& desc);
CanvasInfo CanvasSize(int screenW, int screenH);

// 既定キャンバスの基準解像度 (M75c)。起動時に 1 回だけ EngineLoop が project_settings.json から書く。
// ★sim 中は変えない (.rep に載らないので、途中で変えると再生が割れる)。<= 0 は kCanvasRefW/H
void SetDefaultCanvasReference(int referenceW, int referenceH);
const CanvasDesc& DefaultCanvasDesc();

// 決定論の base^exponent (base > 0)。Canvas Scaler の Match と同じ double の級数 (UILayout.cpp の
// DetLn / DetExp) で解く。M75g: ScrollRect の慣性の減速 (decelerationRate^dt) が使う
double DetPow(double base, double exponent);

// ---- 複数キャンバス (M75c) ----
// e が属するキャンバス = 自分を含む最寄りの UICanvas 祖先。無ければ kNullEntity (= 既定キャンバス)。
// 入れ子は非対応: 最寄りが勝ち、その上の階層とは座標系もクリップも切れる
EntityID FindCanvas(World& world, EntityID e);

// キャンバスエンティティ (FindCanvas の戻り値) の寸法と、そのキャンバス単位 → 既定キャンバス単位の
// 倍率 (scale)。defaultW/H は既定キャンバスの寸法 (Resolve* に渡している値)。
// 明示キャンバスは既定キャンバスを仮想の画面として解く = sim 側の共通語は既定キャンバス座標だけ。
// canvas == kNullEntity、または既定と同じ解き方 (基準解像度が既定 + Expand) の Canvas は
// {1.0f, defaultW, defaultH} を返す = Canvas の無い UI と同ビット
CanvasInfo CanvasOfEntity(World& world, EntityID canvas, int defaultW, int defaultH);
inline CanvasInfo CanvasOf(World& world, EntityID e, int defaultW, int defaultH)
{
    return CanvasOfEntity(world, FindCanvas(world, e), defaultW, defaultH);
}
// 描画/ヒットの第 1 キー。既定キャンバスは 0
int32_t CanvasSortOrder(World& world, EntityID canvas);

// ---- ゲーム面 → キャンバス (M75b) ----
// レーン 0 の入力に記録されたゲーム面 (surfW/H) から既定キャンバスを解く。
// ★sim レーンの UI (HitTest / FocusNav / ABI の GetUIRect・UIHitTest・MouseCanvasPos) は必ずここを通す。
// surfW/H <= 0 (ヘッドレス / 未確定) は基準解像度 + scale 1
CanvasInfo CanvasOfInput(const InputSnapshot& in);

// ゲーム面 px → キャンバス座標。`float(px) / scale` の 1 回の除算 (UISelfTest が memcmp で固定)
inline float SurfaceToCanvas(float surfPx, const CanvasInfo& canvas)
{
    return surfPx / canvas.scale;
}

// ---- RectTransform (M75a) ----
// 9-grid anchor (0..8、UIElement.anchor) を anchorMin/anchorMax の 0..1 へ写す。
// ★値は 0 / 0.5f / 1 のまま (旧 AnchorOrigin と同じ float になる = 旧シーンの矩形が動かない)
inline void AnchorPreset(int anchor, float& outAx, float& outAy)
{
    const int col = anchor % 3; // 0=左 1=中 2=右
    const int row = anchor / 3; // 0=上 1=中 2=下
    outAx = (col == 0) ? 0.0f : (col == 1) ? 0.5f : 1.0f;
    outAy = (row == 0) ? 0.0f : (row == 1) ? 0.5f : 1.0f;
}

// 旧 UIElement (anchor / x / y / w / h / space) → RectTransform。変換の正本はこの 1 本
// (SceneSerializer のロード時変換 / ABI の SetUIRect・SetUILayout / DemoContent が全部ここを通る)。
// pivot は (0,0) = 旧意味論 (矩形の左上をアンカー点 + オフセットに置く)。
// hasUiAncestor: space==0 の要素に UI 祖先がいれば basis=1 (キャンバス) で旧挙動を保ち、いなければ basis=0
RectTransformComponent FromLegacyRect(int anchor, float x, float y, float w, float h, int space,
                                      bool hasUiAncestor);

// RectTransform を base 矩形 (親の未回転矩形 or キャンバス) の上で解く純関数。scale は
// 距離スケールの伝播係数 (オフセットとサイズに掛かる。screen UI は 1.0f)。
//   w = base.w * (anchorMax.x - anchorMin.x) + sizeDelta.x * scale
//   x = (base.x + base.w * anchorMin.x) + anchoredPosition.x * scale - pivot.x * (sizeDelta.x * scale)
// ★加算順を変えない — 一致アンカー・pivot 0 では旧式 (AnchorOrigin + オフセット) と恒等演算しか
//   違わず、golden 4 枚の不変はこの順序に掛かっている
UIRect RectFromTransform(const RectTransformComponent& rt, const UIRect& base, float scale);

// RectFromTransform の逆 (Rect Tool / アンカー編集)。解決済みの矩形 rect (未回転・e が属するキャンバスの単位)
// を保つ anchoredPosition / sizeDelta を、アンカー・pivot・基準矩形から逆算する。
// scale <= 0 は 1 扱い (RectFromTransform の scale は距離スケール。要素の RectTransform.scale ではない)
struct RectSolve {
    DirectX::XMFLOAT2 anchoredPosition = { 0.0f, 0.0f };
    DirectX::XMFLOAT2 sizeDelta = { 0.0f, 0.0f };
};
RectSolve RectToTransform(const UIRect& rect, const UIRect& parentRect, DirectX::XMFLOAT2 anchorMin,
                          DirectX::XMFLOAT2 anchorMax, DirectX::XMFLOAT2 pivot, float scale);

// アンカープリセット (Inspector の 4x4) を rt へ書く。col / row = 0:左・上 1:中央 2:右・下 3:伸縮。
// 修飾なし = アンカーだけ変えて解決済み矩形 resolvedRect を保つ。setPivot = pivot もプリセットの点 (伸縮軸は 0.5)
// にする (矩形は保つ)。setPosition = 位置もプリセットへ: 固定軸は anchoredPosition 0 (pivot がアンカー点)、
// 伸縮軸は端の余白 0 (sizeDelta 0・anchoredPosition 0)。rotation / scale は触らない。
// resolvedRect / parentRect は rt の持ち主の属するキャンバスの単位、scale は RectFromTransform と同じ距離スケール
void ApplyAnchorPreset(RectTransformComponent& rt, int presetCol, int presetRow, bool setPivot, bool setPosition,
                       const UIRect& resolvedRect, const UIRect& parentRect, float scale);

// Set Native Size: anchorMax = anchorMin にして sizeDelta を画像の寸法 (1 px = 1 キャンバス単位) にする。
// anchoredPosition と pivot はそのまま
void ApplyNativeSize(RectTransformComponent& rt, float width, float height);

// 2x3 アフィン (M75a: rotation / scale)。p' = (a*x + c*y + tx, b*x + d*y + ty)。
// 描画は 4 頂点に掛け、ヒットテストは点を逆変換してローカル軸平行矩形で判定する。
// ★rotation == 0 && scale == (1,1) の要素 (と祖先) は hasXform=false で通さない (恒等ゲート)
struct UIXform {
    float a = 1.0f, b = 0.0f, c = 0.0f, d = 1.0f, tx = 0.0f, ty = 0.0f;
};
inline void XformPoint(const UIXform& m, float x, float y, float& ox, float& oy)
{
    ox = m.a * x + m.c * y + m.tx;
    oy = m.b * x + m.d * y + m.ty;
}
// 逆行列。退化 (scale 0) は false で out は恒等
bool InvertXform(const UIXform& m, UIXform& out);
// 矩形の 4 隅を変換した AABB (回転要素のシザー / アウトライン / ナビ用の近似)
UIRect XformAabb(const UIXform& m, const UIRect& r);

// a ∩ b (交差なしは w/h<=0 の退化矩形)
inline UIRect Intersect(const UIRect& a, const UIRect& b)
{
    UIRect r;
    r.x = (a.x > b.x) ? a.x : b.x;
    r.y = (a.y > b.y) ? a.y : b.y;
    const float ax1 = a.x + a.w, bx1 = b.x + b.w;
    const float ay1 = a.y + a.h, by1 = b.y + b.h;
    r.w = ((ax1 < bx1) ? ax1 : bx1) - r.x;
    r.h = ((ay1 < by1) ? ay1 : by1) - r.y;
    return r;
}

// ワールド追従 UI の射影入力。null = world 追従要素は非表示扱い (screen UI は無関係)。
// render 側: RenderSystem が解決した補間済みカメラの view*projNoJitter + PrevWorldStore。
// sim 側 (UIHitTest / FocusNav): BuildSimWorldContext (scalar 決定論構築、補間なし)。
struct UIWorldContext {
    DirectX::XMFLOAT4X4 viewProj = {};         // ジッタ無しの view*proj
    const PrevWorldStore* prevWorld = nullptr; // 位置補間元 (render のみ)。sim は nullptr
    float alpha = 1.0f;                        // 補間係数 (interpAlpha)
};

// 解決結果。scale は距離スケール (UIElement.distanceScale) の伝播係数 — space=1 の子は親の scale を
// 継承しオフセットとサイズに掛かる。screen UI は常に 1.0f (x*1.0f = x はビット恒等)
struct UIResolved {
    UIRect rect;         // 未回転の矩形 (親の未回転フレーム上)。回転/スケールは xform が持つ
    float scale = 1.0f;
    bool visible = true; // false = カメラ背面 (クランプ OFF) / コンテキスト無しの world 要素
    bool hasXform = false; // M75a: 自分か祖先に回転/スケールがある (恒等ゲート)
    UIXform xform;         // rect のフレーム → キャンバス座標 (hasXform のときだけ意味を持つ)
};

// e の RectTransform (無ければ UIElement 用の既定値) を矩形に解決する (正本)。
// basis=0 は最寄りの UI 祖先 (RectTransform / UIElement / UICanvas 持ち) の解決済み矩形が基準。
// 祖先が無い / basis=1 はワールド追従判定 (冒頭コメント) → 該当しなければ screen 基準。
// ★戻る矩形は e が属するキャンバスの単位 (screenW/H は既定キャンバスの寸法のまま)。既定キャンバス単位へは
//   CanvasOf(...).scale を掛ける。UICanvas を持つ要素自身は常に (0,0,cw,ch)、basis=1 はキャンバス全面が基準。
// 親が UILayoutGroup / 自分に UIContentSizeFitter があればその結果で解く (UILayoutGroup.h)。
// 壊れ親 / 循環は深度上限で打ち切る。UIElement も RectTransform も無ければ visible=false。
// scratch は結果を変えないメモ (描画 1 フレーム / HitTest 1 回の単位で 1 つ作って渡す)。nullptr なら内部で作る
UIResolved Resolve(World& world, EntityID e, int screenW, int screenH,
                   const UIWorldContext* wc, LayoutScratch* scratch = nullptr);

// sim レーン用の決定論カメラ構築。RenderSystem と同じ選択規則 (走査順の先頭、isPrimary 優先)。
// ★scalar 演算のみ (SIMD 禁止 = Debug/Release ビット一致)。カメラ不在は false。
// ★screenW/H にはキャンバス寸法を渡す (実画面と同じアスペクト = sim と描画の射影が一致する)
bool BuildSimWorldContext(World& world, int screenW, int screenH, UIWorldContext& out);

// e の矩形を解くときの基準 (親フレーム) を out へ返す。out.rect = 基準矩形 (親の未回転矩形 / キャンバス全面)、
// out.scale = 距離スケール、out.hasXform / xform = 親から継承する変換 (e 自身の回転は含まない)。
// Rect Tool が「マウス → 親フレーム」へ戻すのに使う。Canvas 要素・ワールド追従の要素・親が隠れているときは false
bool ResolveParentFrame(World& world, EntityID e, int screenW, int screenH, const UIWorldContext* wc,
                        LayoutScratch* scratch, UIResolved& out);

// 互換ラッパ: Resolve().rect (visible=false は {0,0,0,0} = 「隠れている」表現に合流)。
// 回転/スケールのある要素は変換後の AABB (ナビ / クリップ / GameView / ABI GetUIRect が読む)
UIRect ResolveRect(World& world, EntityID e, int screenW, int screenH,
                   const UIWorldContext* wc = nullptr, LayoutScratch* scratch = nullptr);

// e に UI ノード (RectTransform / UIElement 持ち) の祖先がいるか。SceneSerializer が旧形式の
// 変換で basis を確定するときと、Inspector の表示に使う
bool HasUiAncestor(World& world, EntityID e);

// 「UI 専用オブジェクト」か (ワールド追従の自動判定。UILayout.cpp 冒頭)。
// 許容 = 基本 4 種 + 帳簿 (FileId/Active/Prefab*) + kComponentScriptState + kComponentUiAux
bool IsUiOnlyEntity(World& world, EntityID e);

// e の祖先の clipChildren 矩形をすべて交差した「見えてよい範囲」。クリップ祖先が
// 無ければ screen 全域。e 自身の clipChildren は含まない (自分は切らない)。
// M75c: 単位は e のキャンバス。祖先を辿るのは属するキャンバスまで (その上は別の座標系)
UIRect ResolveClipRect(World& world, EntityID e, int screenW, int screenH,
                       const UIWorldContext* wc = nullptr, LayoutScratch* scratch = nullptr);

// 便利形: 要素の可視矩形 = ResolveRect ∩ ResolveClipRect (完全に隠れていれば w/h<=0)
UIRect ResolveVisibleRect(World& world, EntityID e, int screenW, int screenH,
                          const UIWorldContext* wc = nullptr, LayoutScratch* scratch = nullptr);

} // namespace uilayout
} // namespace mye
