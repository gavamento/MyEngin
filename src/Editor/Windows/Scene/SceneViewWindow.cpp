#include "Editor/Windows/Scene/SceneViewWindow.h"

#include <algorithm>
#include <cmath>

#include "Editor/Asset/AssetOps.h"
#include "Editor/Scene/CameraPilot.h"
#include "Editor/Widgets/CreateMenu.h"
#include "Editor/App/EditorSettings.h"
#include "Editor/ChangeTracking/SceneChangeOverlay.h"
#include "Editor/ChangeTracking/SceneChangeWireBoxes.h"
#include "Editor/Widgets/EditorWidgets.h"
#include "Editor/Scene/Selection.h"
#include "Editor/Tools/PatrolRouteEdit.h"
#include "Editor/Windows/Scene/Shape2DEditor.h"
#include "Editor/Windows/Scene/UiNavVisualizer.h"
#include "Editor/Windows/Tilemap/TilePaletteWindow.h"
#include "Editor/Windows/AI/BtDisplayNames.h"
#include "Editor/Undo/UndoStack.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Engine/AI/BehaviorTreeLibrary.h" // M85j: 実行中のタスク名
#include "Engine/Engine/AI/BehaviorTreeSystem.h"
#include "Engine/Core/Localization/Localization.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/Asset/TerrainAsset.h" // M58f: 地形ブラシ
#include "Engine/Engine/Asset/TerrainEdit.h"
#include "Engine/Engine/Asset/AssetDatabase.h"
#include "Engine/Engine/Audio/Playback/AudioSourceSystem.h"
#include "Engine/Engine/Audio/Playback/SoundAsset.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/UI/UIBoard.h" // M111: UI 板の寸法・far
#include "Engine/Engine/UI/UIInteraction.h" // M111: HitTestAll
#include "Engine/Engine/UI/UILayout.h"
#include "Engine/Engine/UI/UILayoutGroup.h" // M111: LayoutScratch
#include "Engine/Engine/UI/UIRenderer.h"
#include "Engine/Engine/Animation/Parts.h"
#include "Engine/Engine/Animation/SkinningSystem.h" // 選択枠・Focus: スキンの今の姿勢 (SampleSkinnedLocals)
#include "Engine/Renderer/Mesh/SkinBounds.h"        // 同上 (ComputeSkinnedPoseAabb)
#include "Engine/Engine/Navigation/NavBakeInput.h" // M82e: Surface の範囲箱 (NavMakeBakeConfig)
#include "Engine/Engine/Navigation/NavSystem.h"    // M82f: Obstacle の形 (NavMakeObstacleSpec)
#include "Engine/Engine/Physics/Collider/ConvexHull.h" // M60f: shape=5 のワイヤ表示
#include "Engine/Engine/Physics/Collider/Shape2DLibrary.h" // M94h: 2D 形状の点列
#include "Engine/Engine/Acoustic/AcousticDebugDraw.h"
#include "Engine/Engine/Physics/Rigid/PhysicsDebugDraw.h"
#include "Engine/Engine/Physics/Rigid/Shapes.h"
#include "Engine/Engine/Rendering/LookOverride.h"
#include "Engine/Engine/Rendering/RenderSystem.h"
#include "Engine/Engine/Rendering/Sprite2D/SpriteLibrary.h" // M94: Sprite2D のギズモ寸法
#include "Engine/Engine/Rendering/Sprite2D/SpriteShape.h"   // M94s: SpriteShape2D の輪郭ギズモ
#include "Engine/Engine/Tilemap/TilemapSystem.h" // M94j: Tilemap のギズモ
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Renderer/Pipeline/FrustumCull.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/ImGui/ImGuiTheme.h" // themeColor (操縦バナーの PlayAccent)
#include "Engine/Renderer/Pipeline/RenderPath.h"

#include "fontawesome/IconsFontAwesome6.h"

using namespace DirectX;

namespace mye {
namespace {

constexpr float kDeg2Rad = 3.14159265358979323846f / 180.0f;
constexpr float kEditorFovDeg = 60.0f;
constexpr float kNearZ = 0.1f;
constexpr float kFarZ = 1000.0f;
constexpr float kMinOrthoSize2d = 0.1f;   // 2D ズームの下限 (半高、ワールド単位)
constexpr float kMaxOrthoSize2d = 1000.0f;
constexpr float kZoomStep2d = 1.1f;       // ホイール 1 ノッチの倍率
constexpr float kCamZ2d = -50.0f;         // 2D モードのカメラ z (+Z を見るので負側)

// カメラプレビュー窓の RT。★視錐台ワイヤもこのアスペクトで描く — 「線の内側に写る」が
// 成り立たないとワイヤが嘘になるので、両者は必ず同じ 1 つの値から引く。
// CameraComponent は aspect を持たない (描画時にターゲット実寸で決まる) ため固定値
constexpr int kCamPreviewW = 320;
constexpr int kCamPreviewH = 180;
constexpr float kCamPreviewAspect = static_cast<float>(kCamPreviewW) / kCamPreviewH;

// --scene-view-ui が Scene タブを前面へ要求するフレーム数。ドッキングの初期配置 (Game が前面) が
// 最初の数フレームで確定するので、1 回の要求では上書きされうる
constexpr int kFrontTabFrames = 8;

// 板の枠線 (白 α 0.35 程度)。0xRRGGBBAA
constexpr uint32_t kUiBoardFrameRgba = 0xFFFFFF59u;

// 板の上の選択枠 (橙。GameView の M51f の枠と同じ色)
constexpr ImU32 kUiSelectionFrameColor = IM_COL32(255, 160, 40, 255);
constexpr float kUiPrimaryFrameThickness = 2.0f;
constexpr float kUiOtherFrameThickness = 1.0f;
// 同じ位置の連続クリックとみなす距離 (画面 px)。重なりを奥へ巡回する
constexpr float kUiClickCycleRadiusPx = 4.0f;
// メッシュの深度が板の深度よりこれ以上小さい (= 手前) ときだけメッシュが勝つ。同深度は UI
constexpr float kBoardDepthEpsilon = 1e-6f;

// UI ノード (UIElement / RectTransform を持つ) か
bool IsUiNode(World& world, EntityID e)
{
    return world.GetComponent<UIElementComponent>(e) != nullptr || world.GetComponent<RectTransformComponent>(e) != nullptr;
}

// 画面 UI のノードか。ImGuizmo を出さない対象。3D オブジェクトに付いたワールド追従の UIElement は
// 物体として動かせるよう含めない (IsUiOnlyEntity が偽)
bool IsScreenUiNode(World& world, EntityID e)
{
    return IsUiNode(world, e) && uilayout::IsUiOnlyEntity(world, e);
}

// World に UIElement が 1 つでもあるか (板を描く条件)
bool HasUiElements(World& world)
{
    bool any = false;
    const ComponentTypeId req[] = { UIElementComponent::sTypeId };
    world.ForEachArchetype(req, [&](Archetype& arch) {
        if (arch.Count() > 0) {
            any = true;
        }
    });
    return any;
}

// 板の 1 キャンバス単位が画面で何画素か (板の 4 隅と中心のうち最大。カメラの背面の点は数えない)。
// 板が全く見えなければ 0。RT を 2 倍にするかの判定だけに使うので、遠近の大小は最大で近似する
float BoardPixelsPerUnit(const XMFLOAT4X4& view, const XMFLOAT4X4& proj, int rtW, int rtH, int canvasW,
                         int canvasH)
{
    const XMMATRIX viewProj = XMLoadFloat4x4(&view) * XMLoadFloat4x4(&proj);
    const auto toScreen = [&](float x, float y, XMFLOAT2& out) {
        const XMVECTOR c = XMVector4Transform(XMVectorSet(x, y, 0.0f, 1.0f), viewProj);
        const float w = XMVectorGetW(c);
        if (!(w > kNearZ)) {
            return false;
        }
        out.x = (XMVectorGetX(c) / w * 0.5f + 0.5f) * static_cast<float>(rtW);
        out.y = (0.5f - XMVectorGetY(c) / w * 0.5f) * static_cast<float>(rtH);
        return true;
    };
    const float cw = static_cast<float>(canvasW);
    const float ch = static_cast<float>(canvasH);
    const XMFLOAT2 samples[5] = { { 0.0f, 0.0f }, { cw, 0.0f }, { cw, ch }, { 0.0f, ch }, { cw * 0.5f, ch * 0.5f } };
    float best = 0.0f;
    for (const XMFLOAT2& s : samples) {
        XMFLOAT2 p0, px, py;
        if (!toScreen(s.x, s.y, p0) || !toScreen(s.x + 1.0f, s.y, px) || !toScreen(s.x, s.y + 1.0f, py)) {
            continue;
        }
        best = std::max(best, std::max(std::hypot(px.x - p0.x, px.y - p0.y), std::hypot(py.x - p0.x, py.y - p0.y)));
    }
    return best;
}

void CamBasis(float pitchDeg, float yawDeg, XMVECTOR& fwd, XMVECTOR& right, XMVECTOR& up)
{
    const XMVECTOR q = XMQuaternionRotationRollPitchYaw(pitchDeg * kDeg2Rad, yawDeg * kDeg2Rad, 0.0f);
    fwd = XMVector3Rotate(XMVectorSet(0, 0, 1, 0), q);
    right = XMVector3Rotate(XMVectorSet(1, 0, 0, 0), q);
    up = XMVector3Rotate(XMVectorSet(0, 1, 0, 0), q);
}

// レイがワールド AABB を**抜ける** t (スラブ法の tmax)。ミス (かすらない) は false。
// 部位ボリューム選択 (M49) の遮蔽近似に使う — GPU ピックは深度を返さないので、
// 「ピックしたメッシュの AABB を抜ける前にボリュームへ入るか」で手前/奥を判定する
bool RayAabbExit(const XMFLOAT3& o, const XMFLOAT3& d, const XMFLOAT3& lo, const XMFLOAT3& hi,
                 float& outExitT)
{
    float tmin = 0.0f, tmax = kFarZ;
    const float* op = &o.x;
    const float* dp = &d.x;
    const float* lp = &lo.x;
    const float* hp = &hi.x;
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(dp[i]) < 1e-8f) {
            if (op[i] < lp[i] || op[i] > hp[i]) {
                return false;
            }
            continue;
        }
        const float inv = 1.0f / dp[i];
        float t0 = (lp[i] - op[i]) * inv;
        float t1 = (hp[i] - op[i]) * inv;
        if (t0 > t1) {
            std::swap(t0, t1);
        }
        tmin = std::max(tmin, t0);
        tmax = std::min(tmax, t1);
        if (tmin > tmax) {
            return false;
        }
    }
    outExitT = tmax;
    return true;
}

// ---- 地形ブラシ (M58f) ----

// ブラシの対象になる地形 1 枚。
// ★選択中のエンティティを優先し、無ければ**最初に見つかった 1 枚**に落とす。
//   「選択しないと塗れない」は地形を選ぶ手段 (地形はアイコンを持たない = クリック選択も
//   ブラシモード中は止めている) が無いので詰む。逆に「常に最初の 1 枚」だと地形が
//   2 枚あるシーンで切り替えられない
struct TerrainTarget {
    EntityID entity = kNullEntity;
    XMFLOAT4X4 world = {};
    const char* source = nullptr;
};

bool FindTerrainTarget(EngineContext& ctx, const Selection& sel, TerrainTarget& out)
{
    if (ctx.scene == nullptr) {
        return false;
    }
    World& world = ctx.scene->GetWorld();
    EntityID preferred = kNullEntity;
    if (sel.primary != 0) {
        GameObject g = ctx.scene->FindByFileId(sel.primary);
        if (g) {
            preferred = g.Id();
        }
    }
    bool found = false;
    const ComponentTypeId req[] = { TerrainComponent::sTypeId, WorldMatrixComponent::sTypeId };
    world.ForEachArchetype(req, [&](Archetype& arch) {
        const int ti = arch.FindTypeIndex(TerrainComponent::sTypeId);
        const int wi = arch.FindTypeIndex(WorldMatrixComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const auto* tc = static_cast<const TerrainComponent*>(arch.GetPtr(ti, row));
            if (tc->source[0] == '\0') {
                continue;
            }
            const EntityID e = arch.EntityAt(row);
            if (found && !(preferred == e)) {
                continue; // 既に候補がある — 選択中のものだけが上書きできる
            }
            out.entity = e;
            out.world = static_cast<const WorldMatrixComponent*>(arch.GetPtr(wi, row))->value;
            out.source = tc->source;
            found = true;
        }
    });
    return found;
}

// ワールド行列を「親を考慮したローカル TRS」へ落として書き戻す。
// ギズモのドラッグとカメラ操縦が共有する — 親付きのカメラを操縦したときに
// 親のワールド変換を掛け戻し忘れると、動かした瞬間に飛ぶ。
// 分解できない (退化した) 行列では何も書かない (NaN を撒かない)
void WriteWorldToLocal(World& world, EntityID e, LocalTransform& lt, const XMFLOAT4X4& worldM)
{
    XMMATRIX localMat = XMLoadFloat4x4(&worldM);
    const EntityID parent = world.GetParent(e);
    if (!parent.IsNull()) {
        if (auto* pwm = world.GetComponent<WorldMatrixComponent>(parent)) {
            const XMMATRIX pw = XMLoadFloat4x4(&pwm->value);
            localMat = XMMatrixMultiply(localMat, XMMatrixInverse(nullptr, pw));
        }
    }
    XMVECTOR s, r, t;
    if (XMMatrixDecompose(&s, &r, &t, localMat)) {
        XMStoreFloat3(&lt.position, t);
        XMStoreFloat4(&lt.rotation, r);
        XMStoreFloat3(&lt.scale, s);
    }
}

// ワールド行列から各軸のスケール量を取り出す
XMFLOAT3 MatrixScale(const XMFLOAT4X4& m)
{
    return { XMVectorGetX(XMVector3Length(XMVectorSet(m._11, m._12, m._13, 0))),
             XMVectorGetX(XMVector3Length(XMVectorSet(m._21, m._22, m._23, 0))),
             XMVectorGetX(XMVector3Length(XMVectorSet(m._31, m._32, m._33, 0))) };
}

} // namespace

void SceneViewWindow::ReleaseGpu()
{
    rt_.Release();
    previewRt_.Release();
    previewValid_ = false;
    picking_.Shutdown();
    lines_.Shutdown();
    gridLines_.Shutdown();
    ghostMesh_.Shutdown();
    uiBoard_.Shutdown();
}

void SceneViewWindow::ShowUiBoardView()
{
    mode2d = true;
    uiBoardFit_ = true;
    frontTabFrames_ = kFrontTabFrames;
}

// 板用 RT に UI を GameView と同じ引数で描き、シーンビューの RT へ世界の四角形として貼る。
// RT の寸法は板のキャンバスの 1 倍、画面で 1 キャンバス単位が kUpscalePixelsPerUnit 画素を超えたら 2 倍 (kDownscalePixelsPerUnit 未満で戻す)
void SceneViewWindow::RenderUiBoard(EngineContext& ctx)
{
    if (!uiBoard_.IsReady()) {
        uiBoard_.Init(*ctx.device, *ctx.shaders);
    }
    if (!uiBoard_.IsReady()) {
        return;
    }
    uilayout::CanvasInfo canvas;
    canvas.w = uiBoardCanvasW_;
    canvas.h = uiBoardCanvasH_;
    // 2 倍へは 1.5 超で上げ、1 倍へは 1.3 未満で戻す (間では前回の状態を保つ)
    const float pxPerUnit = BoardPixelsPerUnit(lastView_, lastProj_, rt_.Width(), rt_.Height(), canvas.w, canvas.h);
    if (pxPerUnit > uiboard::kUpscalePixelsPerUnit) {
        uiBoardUpscaled_ = true;
    } else if (pxPerUnit < uiboard::kDownscalePixelsPerUnit) {
        uiBoardUpscaled_ = false;
    }
    const bool upscale = uiBoardUpscaled_;
    int boardW = 0;
    int boardH = 0;
    uiboard::BoardRtSize(canvas, upscale, boardW, boardH);
    auto* const boardRtv = uiBoard_.BeginBoard(*ctx.device, boardW, boardH);
    if (boardRtv == nullptr) {
        return;
    }
    ctx.uiRenderer->Render(ctx.scene->GetWorld(), *ctx.device, *ctx.shaders, *ctx.resources, boardRtv, boardW,
                           boardH, &ctx.scene->UI(), uiBoardIn_.worldCtx, /*imeTarget=*/false);
    uiBoard_.EndBoard(*ctx.device);
    uiBoard_.Composite(*ctx.device, *ctx.shaders, rt_.RTV(), rt_.DSV(), rt_.Width(), rt_.Height(), lastView_,
                       lastProj_, canvas.w, canvas.h);
}

void SceneViewWindow::OnRenderViews(EngineContext& ctx, Selection& selection)
{
    // 視錐台ワイヤ / プレビュー窓の対象を先に決める (BuildOverlays が読む)。
    // 死んだ操縦対象をここで畳むので、ワイヤ・プレビュー・バナー・入力の 4 者が
    // 常に同じ 1 台を指す
    camTargetFid_ = ResolveCameraFid(ctx, selection);
    prepared_ = false; // 下で行列まで決めたときだけ立てる (RenderLate はこれが無いと描かない)

    // 見えていないビュー (閉じた / タブの裏) は描かない。プレビュー窓もこのビューの中に
    // 重ねて出すものなので一緒に止まる。再び見えた最初のフレームだけ前の絵が残る
    if (!shownLastFrame_ || desiredW_ <= 0 || desiredH_ <= 0) {
        return;
    }
    // ★RT の作り直しは ImGui より前のここだけで行う。OnImGui の ImGui::Image が渡したテクスチャを
    //   同じフレームの RenderLate で作り直すと、ImGui の描画が解放済みの SRV を引く
    rt_.Resize(*ctx.device, desiredW_, desiredH_);
    if (!rt_.IsValid()) {
        return;
    }

    SyncMode2d();

    // ---- M111: UI 板を描くか。描くフレームだけ far を延ばす (板は 1 キャンバス単位 = 1 ワールド単位で
    //   1920 単位あり、kFarZ のままでは斜めから見ると切れる)。描かないフレームは今と同じ定数 ----
    uiBoardDrawn_ = false;
    uilayout::CanvasInfo boardCanvas;
    if (uiBoardIn_.show && ctx.uiRenderer != nullptr && ctx.uiRenderer->IsReady() && HasUiElements(ctx.scene->GetWorld())) {
        boardCanvas = uiboard::BoardCanvas(uiBoardIn_.gameW, uiBoardIn_.gameH);
        uiBoardDrawn_ = true; // 実際に貼れたかは RenderUiBoard (失敗しても far は延ばしたまま = 害はない)
        uiBoardCanvasW_ = boardCanvas.w;
        uiBoardCanvasH_ = boardCanvas.h;
    }
    const float aspect =
        (rt_.Height() > 0) ? static_cast<float>(rt_.Width()) / static_cast<float>(rt_.Height()) : 1.0f;
    if (!mode2d) {
        uiBoardFit_ = false;
    }
    if (uiBoardDrawn_ && uiBoardFit_) {
        // 板全体が余白つきで収まる半高と中心 (ShowUiBoardView)。ドックの配置が落ち着くまで画面の縦横比が
        // 変わるので、人がカメラを触るまで毎フレーム合わせ直す。上端はツールバーが重なるので少し下げる
        constexpr float kFitMargin = 1.2f;
        constexpr float kToolbarShift = 0.04f; // 画面の高さに対する、板を下へずらす割合
        const float halfH = 0.5f * static_cast<float>(boardCanvas.h);
        const float halfW = 0.5f * static_cast<float>(boardCanvas.w);
        orthoSize2d_ = std::clamp(kFitMargin * std::max(halfH, halfW / aspect), kMinOrthoSize2d, kMaxOrthoSize2d);
        camPos_.x = halfW;
        camPos_.y = halfH + kToolbarShift * 2.0f * orthoSize2d_;
    }
    const XMMATRIX camWorld =
        XMMatrixRotationRollPitchYaw(camPitch_ * kDeg2Rad, camYaw_ * kDeg2Rad, 0.0f)
        * XMMatrixTranslation(camPos_.x, camPos_.y, camPos_.z);
    float farZ = kFarZ;
    if (uiBoardDrawn_) {
        XMVECTOR fwdV, rightV, upV;
        CamBasis(camPitch_, camYaw_, fwdV, rightV, upV);
        XMFLOAT3 fwd;
        XMStoreFloat3(&fwd, fwdV);
        farZ = uiboard::BoardFarZ(camPos_, fwd, ViewIsOrtho(), boardCanvas.w, boardCanvas.h, kFarZ);
    }

    // ギズモがレンダ画像とピクセル一致するよう、描画と同じ view/proj を保存する。
    // ★カメラはここ (ImGui より前) で決め、OnImGui のギズモ・枠と RenderLate の描画が同じ行列を使う。
    //   OnImGui の HandleCamera で動いたカメラは次のフレームのここで載る (絵と枠は常に同じフレームのカメラ)
    XMStoreFloat4x4(&lastView_, XMMatrixInverse(nullptr, camWorld));
    preparedCamPos_ = camPos_;
    preparedFarZ_ = farZ;
    const XMMATRIX proj = mode2d
        ? XMMatrixOrthographicLH(2.0f * orthoSize2d_ * aspect, 2.0f * orthoSize2d_, kNearZ, farZ)
        : orthographic_
        ? XMMatrixOrthographicLH(static_cast<float>(rt_.Width()) * 0.02f,
                                 static_cast<float>(rt_.Height()) * 0.02f, kNearZ, farZ)
        : XMMatrixPerspectiveFovLH(XMConvertToRadians(kEditorFovDeg), aspect, kNearZ, farZ);
    XMStoreFloat4x4(&lastProj_, proj);
    prepared_ = true;
}

bool SceneViewWindow::WantsLateRender() const
{
    // 準備したあと、このフレームの OnImGui でも見えていた (閉じた / タブの裏に回ったなら描かない)
    return prepared_ && shownLastFrame_ && rt_.IsValid();
}

void SceneViewWindow::CancelLateRender()
{
    prepared_ = false;
    previewValid_ = false;
}

void SceneViewWindow::RenderLate(EngineContext& ctx, Selection& selection)
{
    previewValid_ = false; // 下の RenderCameraPreview が描けたときだけ立てる (次の OnImGui が読む)
    if (!WantsLateRender()) {
        prepared_ = false;
        return;
    }
    prepared_ = false;

    CameraOverride cam;
    cam.view = lastView_;
    cam.position = preparedCamPos_;
    cam.fovYDeg = kEditorFovDeg;
    cam.nearZ = kNearZ; // lastProj_ と同じ定数から引く (既定値への暗黙依存を切る)
    cam.farZ = preparedFarZ_;
    cam.debugViewMode = viewMode_; // M40b: Lit/Unlit/Wireframe (SceneView のみ)
    // M55b: 射影の組み立ては OnRenderViews の 1 箇所で行い、描画側 (RenderSystem) には組み直させない。
    // 描画側が fovYDeg から透視を組み直すと、Ortho トグルがオーバーレイ/ギズモ/ピッキングに
    // しか効かず絵だけ透視のまま = 3 者が食い違う。
    // ジッタ (M55b) はこの行列を **元** に RenderSystem 側で載せる — lastProj_ は
    // 非ジッタのまま = ギズモとピッキングは揺れない
    cam.hasProj = true;
    cam.proj = lastProj_;

    FrameTarget target;
    target.rtv = rt_.RTV();
    target.dsv = rt_.DSV();
    target.width = rt_.Width();
    target.height = rt_.Height();
    target.depthSRV = rt_.DepthSRV();       // M42a
    target.dsvReadOnly = rt_.DSVReadOnly();
    target.viewKey = 2; // SceneView
    // M109: 「ルックを表示」。Lit 以外では渡さない (描画側も無視するが、渡さない方が明快)
    target.look = (viewMode_ == 0) ? look_ : nullptr;
    ctx.renderSystem->Render(ctx.scene->GetWorld(), *ctx.device, *ctx.renderPath, *ctx.shaders,
                             *ctx.resources, target, &cam, ctx.particles, ctx.vfx);

    // エディタ補助線 (グリッド/ワイヤ/アウトライン) を SceneView RT の上に重ねる。
    // backbuffer/リプレイ経路には出さない (sim 非影響)
    if (!lines_.IsReady()) {
        lines_.Init(*ctx.device, *ctx.shaders);
    }
    if (!gridLines_.IsReady()) {
        gridLines_.Init(*ctx.device, *ctx.shaders);
    }
    if (!ghostMesh_.IsReady()) {
        ghostMesh_.Init(*ctx.device, *ctx.shaders);
    }
    lines_.Begin();
    gridLines_.Begin();
    ghostMesh_.Begin();
    BuildOverlays(ctx, selection);
    // M72i: ゴーストのメッシュは線より先 (半透明の上にワイヤとトレイルが乗る)
    ghostMesh_.Render(*ctx.device, *ctx.shaders, rt_.RTV(), rt_.DSV(), rt_.Width(), rt_.Height(),
                      lastView_, lastProj_);
    // M111: グリッドは板より先 (板の不透明な部分でグリッドが透けないように)。
    gridLines_.Render(*ctx.device, *ctx.shaders, rt_.RTV(), rt_.DSV(), rt_.Width(), rt_.Height(),
                      lastView_, lastProj_);
    // M111: UI 板は線より先。深度を書かないので、板の奥の物の線も深度テストを通る。
    // 選択アウトライン・ギズモ (最前面の線) と板の外枠は、板の上に乗るよう後から描く
    if (uiBoardDrawn_) {
        RenderUiBoard(ctx);
    }
    lines_.Render(*ctx.device, *ctx.shaders, rt_.RTV(), rt_.DSV(), rt_.Width(), rt_.Height(),
                  lastView_, lastProj_);

    // カメラプレビュー窓 (SceneView の絵とは独立した 2 枚目の RT)。
    // ★SceneView の描画と補助線を**全部済ませてから**描く — RTV を握り替えるので
    //   途中に挟むと補助線がプレビュー面へ流れ込む (M56e のプローブ焼きと同じ罠)
    RenderCameraPreview(ctx);
}

// 操縦対象のエンティティ。対象が消えていたら操縦自体を畳んで kNullEntity を返す
EntityID SceneViewWindow::PilotTarget(EngineContext& ctx)
{
    CameraPilotState& pilot = GetCameraPilot();
    if (!pilot.Active() || ctx.scene == nullptr) {
        return kNullEntity;
    }
    World& world = ctx.scene->GetWorld();
    GameObject obj = ctx.scene->FindByFileId(pilot.fileId);
    // ★fileId はシーンを跨いで使い回されるので「生きている」だけでは足りない。
    //   Camera を持っているかまで見て初めて、シーンを読み直したあとに無関係な
    //   オブジェクトを操縦し始める事故が消える
    if (obj && world.GetComponent<CameraComponent>(obj.Id()) != nullptr
        && world.GetComponent<WorldMatrixComponent>(obj.Id()) != nullptr
        && world.GetComponent<LocalTransform>(obj.Id()) != nullptr) {
        return obj.Id();
    }
    pilot.Stop();
    return kNullEntity;
}

uint64_t SceneViewWindow::ResolveCameraFid(EngineContext& ctx, const Selection& selection)
{
    previewLabel_.clear();
    if (ctx.scene == nullptr) {
        return 0;
    }
    World& world = ctx.scene->GetWorld();
    uint64_t fid = 0;
    if (!PilotTarget(ctx).IsNull()) {
        fid = GetCameraPilot().fileId;
    } else if (selection.primary != 0) {
        GameObject obj = ctx.scene->FindByFileId(selection.primary);
        if (obj && world.GetComponent<CameraComponent>(obj.Id()) != nullptr
            && world.GetComponent<WorldMatrixComponent>(obj.Id()) != nullptr) {
            fid = selection.primary;
        }
    }
    if (fid != 0) {
        if (GameObject obj = ctx.scene->FindByFileId(fid)) {
            previewLabel_ = world.GetName(obj.Id());
        }
    }
    return fid;
}

void SceneViewWindow::AddFrustumWire(const XMFLOAT4X4& world, const CameraComponent& cam)
{
    constexpr uint32_t kFrustum = 0x60E0FFFFu;
    constexpr uint32_t kFrustumCut = 0x2E5F78FFu; // 打ち切った far 面 (暗くする)

    // 表示上の far。既定 farZ=1000 を素直に描くと視錐台が画面を埋めて何も見えないので
    // ツールバーのスライダで打ち切る。★実 farZ の方が小さければそちらが勝つ
    // (打ち切りは「見やすさのための嘘」なので、本物より遠くを主張してはいけない)
    const float shownFar = std::max(cam.nearZ + 0.01f, std::min(cam.farZ, frustumFar_));
    const bool cut = shownFar < cam.farZ;

    XMFLOAT3 c[8];
    ComputeFrustumCorners(world, cam.fovYDeg, kCamPreviewAspect, cam.nearZ, shownFar, c);
    const uint32_t farColor = cut ? kFrustumCut : kFrustum;
    for (int i = 0; i < 4; ++i) {
        const int n = (i + 1) & 3; // 隣の隅 (面内の順が 左下→右下→右上→左上 なので辺になる)
        lines_.AddLine(c[i], c[n], kFrustum);         // near 面
        lines_.AddLine(c[4 + i], c[4 + n], farColor); // far 面
        lines_.AddLine(c[i], c[4 + i], farColor);     // 側面の稜線
    }
    // 頂点 (カメラ位置) から near 四隅へ。「どこから見ているか」が一目で分かる
    const XMFLOAT3 apex = { world._41, world._42, world._43 };
    for (int i = 0; i < 4; ++i) {
        lines_.AddLine(apex, c[i], kFrustum);
    }
    // 上方向マーカー (near 面の上辺に載せる三角)。ロールが付いていると一緒に傾くので、
    // 「このカメラは傾いている」が絵で分かる = 操縦モードがロールを保つ理由が見える
    const XMVECTOR topMid =
        XMVectorScale(XMVectorAdd(XMLoadFloat3(&c[2]), XMLoadFloat3(&c[3])), 0.5f);
    const XMVECTOR bottomMid =
        XMVectorScale(XMVectorAdd(XMLoadFloat3(&c[0]), XMLoadFloat3(&c[1])), 0.5f);
    XMFLOAT3 tip;
    XMStoreFloat3(&tip, XMVectorAdd(topMid, XMVectorScale(XMVectorSubtract(topMid, bottomMid),
                                                          0.35f)));
    lines_.AddLine(c[2], tip, kFrustum);
    lines_.AddLine(c[3], tip, kFrustum);
}

void SceneViewWindow::RenderCameraPreview(EngineContext& ctx)
{
    if (camTargetFid_ == 0 || ctx.scene == nullptr) {
        return;
    }
    World& world = ctx.scene->GetWorld();
    GameObject obj = ctx.scene->FindByFileId(camTargetFid_);
    if (!obj) {
        return;
    }
    const auto* cam = world.GetComponent<CameraComponent>(obj.Id());
    const auto* wmc = world.GetComponent<WorldMatrixComponent>(obj.Id());
    if (cam == nullptr || wmc == nullptr) {
        return;
    }
    previewRt_.Resize(*ctx.device, kCamPreviewW, kCamPreviewH);
    if (!previewRt_.IsValid()) {
        return;
    }

    // view = inverse(world) — RenderSystem がシーンカメラに使う式そのまま。
    // 射影は渡さない (hasProj=false) ので RenderSystem が fov/near/far と
    // **この RT の実寸**から組む = プレビューのアスペクトは常に kCamPreviewAspect
    CameraOverride pv;
    XMStoreFloat4x4(&pv.view, XMMatrixInverse(nullptr, XMLoadFloat4x4(&wmc->value)));
    pv.position = { wmc->value._41, wmc->value._42, wmc->value._43 };
    pv.fovYDeg = cam->fovYDeg;
    pv.nearZ = cam->nearZ;
    pv.farZ = cam->farZ;

    FrameTarget target;
    target.rtv = previewRt_.RTV();
    target.dsv = previewRt_.DSV();
    target.width = previewRt_.Width();
    target.height = previewRt_.Height();
    target.depthSRV = previewRt_.DepthSRV();
    target.dsvReadOnly = previewRt_.DSVReadOnly();
    // ★viewKey = 0 (= 履歴を持たないビュー)。1..3 を借りると SceneView / GameView の
    //   TAA 履歴・前フレーム world 行列・前フレーム viewProj を上書きして、本編の絵が
    //   毎フレーム壊れる。ProbeBaker が 0 を選んでいるのと同じ理由
    target.viewKey = 0;
    ctx.renderSystem->Render(world, *ctx.device, *ctx.renderPath, *ctx.shaders, *ctx.resources,
                             target, &pv, ctx.particles, ctx.vfx);
    previewValid_ = true;
}

namespace {

// ---- シーンビューのギズモの色と大きさ (Draw*Gizmos が使う) ----
namespace gizmo {
constexpr uint32_t kCollider = 0x40D040FFu;
constexpr uint32_t kLight = 0xF0E040FFu;
constexpr uint32_t kCamera = 0x40C0F0FFu;
constexpr uint32_t kEmitter = 0xF08020FFu;
constexpr uint32_t kSpring = 0xE060E0FFu;
constexpr uint32_t kJointA = 0x40FF90FFu;     // 関節のアンカー (owner)
constexpr uint32_t kJointB = 0xFFD040FFu;     // 関節のアンカー (相手)
constexpr uint32_t kJointErr = 0xFF3030FFu;   // 2 点を結ぶ「ずれ」の線
constexpr uint32_t kForce = 0xF0A040FFu;
constexpr uint32_t kCharCtrl = 0x30E0B0FFu;
constexpr uint32_t kVfx = 0xC080F0FFu;        // スプライト / 3D テキスト
constexpr uint32_t kSprite2DRect = 0xFFFFFFFFu;  // 選択中 Sprite2D の矩形 (白)
constexpr uint32_t kSprite2DPivot = 0xFFE020FFu; // 同 pivot の十字 (黄)
constexpr uint32_t kSpriteMask2D = 0xB050F0FFu;  // SpriteMask2D の矩形 (紫。マスクは描かれないので全部に引く)
constexpr uint32_t kLight2D = 0xFFD840FFu;         // Light2D の輪郭 (黄)
constexpr uint32_t kShadowCaster2D = 0xA040E0FFu;  // ShadowCaster2D の多角形 (紫。SpriteMask2D より濃い)
constexpr uint32_t kLine2D = 0xFFFFFFFFu;          // Line2D の点列 (白)
constexpr uint32_t kEffector2D = 0xFF9020FFu;      // Effector2D の矢印 (橙)
constexpr uint32_t kCamera2DFollow = 0x4080FFFFu;  // Camera2DFollow の deadZone と bounds (青)
constexpr float kCamera2DBoundsThickness = 0.004f; // bounds の太線: 矩形の長辺に対する平行線のずらし幅の比
constexpr int kLight2DArcSegments = 48;            // Spot の円弧の分割数 (全周あたり)
constexpr uint32_t kTilemapBounds = 0x909098FFu;   // Tilemap の使用チャンクの範囲 (灰)
constexpr uint32_t kTilemapCell = 0x585860FFu;     // 2D モードのセルの格子 (薄い灰)
constexpr int kTilemapCellLineLimit = 256;         // 1 方向の格子線の上限 (これを超える密度では引かない)
constexpr uint32_t kShape2D = 0x40E060FFu;         // kPolygon2D / kEdge2D の点列 (緑)
constexpr uint32_t kShape2DPointSelected = 0xFFFF60FFu; // 編集で選んでいる点 (黄)
constexpr float kShape2DPickRadiusPx = 10.0f;      // 点・辺のクリック判定半径
constexpr float kShape2DHandleHalfPx = 4.0f;       // 点のハンドルの半径
constexpr float kSprite2DPivotCrossPx = 8.0f;   // pivot の十字の半長 (画面の画素。ワールド寸法に直して引く)
constexpr uint32_t kAudio = 0x40E0C0FFu;      // 音源マーカー / リスナー
constexpr uint32_t kAudioMin = 0x40FFA0FFu;   // minDistance (ここまでは減衰しない)
constexpr uint32_t kAudioMax = 0x2080A0FFu;   // maxDistance (ここから先は無音)
constexpr uint32_t kPartBone = 0xF060C0FFu;   // 部位: ボーン追従あり (マゼンタ)
constexpr uint32_t kPartStatic = 0x8080A0FFu; // 部位: 静的ソケット (くすんだ青灰)
constexpr uint32_t kProbeBox = 0x60C0FFFFu;   // 反射プローブ (水色)
constexpr uint32_t kNavSurface = 0x30D8C0FFu; // NavMeshSurface のベイク範囲 (青緑)
constexpr uint32_t kNavObstacle = 0xFF9030FFu;    // NavMeshObstacle の切り抜く形 (橙。NavSystem の実行時の枠線と同じ)
constexpr uint32_t kNavObstacleOff = 0x808080FFu; // carve が無効な Obstacle (灰)
constexpr int kNavObstacleSegments = 16;
constexpr uint32_t kNavModifier = 0xC070FFFFu;    // NavMeshModifier の塗る箱 (紫)
constexpr uint32_t kNavLink = 0x40FFC0FFu;        // NavMeshLink の入口・出口と矢印 (緑。NavSystem の実行時の線と同じ)
constexpr float kNavLinkEndRadius = 0.15f;
constexpr float kNavLinkArrowLength = 0.35f;
constexpr float kNavLinkArrowSpread = 0.4f;
constexpr float kBtLabelHeight = 2.2f;                // 実行中のタスク名を出す、足元からの高さ (m)
constexpr uint32_t kPatrolRoute = 0xF0A030FFu;         // PatrolRoute の点と線 (橙)
constexpr uint32_t kPatrolPointSelected = 0xFFFF60FFu; // ドラッグ対象に選んでいる点 (黄)
constexpr float kPatrolPointRadius = 0.25f;
constexpr float kPatrolPointSelectedRadius = 0.35f;
constexpr float kPatrolArrowLength = 0.45f;
constexpr float kPatrolArrowSpread = 0.4f;
constexpr float kPatrolPickRadiusPx = 14.0f;           // 点のクリック判定半径
constexpr uint32_t kSightNear = 0xF0F060FFu;     // AIPerception の見える距離 (黄)
constexpr uint32_t kSightLose = 0x908040FFu;     // 見失う距離 (くすんだ黄)
constexpr uint32_t kHearing = 0x60B0FFFFu;       // 聞こえる距離 (水色)
constexpr int kPerceptionArcSegments = 32;       // 全周を描くときの分割数 (扇形は角度に比例して減らす)
constexpr float kEyeMarkerRadius = 0.12f;
constexpr uint32_t kSelection = 0xFFA030FFu;  // 選択アウトライン

constexpr float kLightMarkerRadius = 0.3f;
constexpr float kLightDirLength = 2.0f;
const XMFLOAT3 kCameraBoxHalf = { 0.3f, 0.3f, 0.45f };
constexpr float kEmitterCross = 0.4f;
constexpr float kSpringEndRadius = 0.08f;
constexpr float kJointAnchorRadius = 0.10f;
constexpr float kForceArrowLength = 1.2f; // 長さは正規化 + 固定 (大きさは Inspector で読む)
constexpr float kForceHeadBack = 0.25f;
constexpr float kForceHeadSide = 0.12f;
constexpr float kAudioMarkerRadius = 0.18f;
constexpr float kListenerMarkerRadius = 0.3f;
constexpr float kListenerDirLength = 1.2f;
constexpr float kTextGlyph = 0.25f;
constexpr float kPartSocketRadius = 0.09f;
constexpr float kPartTickLength = 0.22f;
constexpr float kProbePointRadius = 0.2f;
} // namespace gizmo

// T と WorldMatrix を両方持つ行を回す
template <typename T, typename Fn>
void ForEachWithWorldMatrix(World& world, Fn&& fn)
{
    const ComponentTypeId req[] = { T::sTypeId, WorldMatrixComponent::sTypeId };
    world.ForEachArchetype(req, [&](Archetype& arch) {
        const int ti = arch.FindTypeIndex(T::sTypeId);
        const int wi = arch.FindTypeIndex(WorldMatrixComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const auto* comp = static_cast<const T*>(arch.GetPtr(ti, row));
            const XMFLOAT4X4& wm = static_cast<const WorldMatrixComponent*>(arch.GetPtr(wi, row))->value;
            fn(*comp, wm, arch.EntityAt(row));
        }
    });
}

} // namespace

void SceneViewWindow::BuildOverlays(EngineContext& ctx, Selection& selection)
{
    World& world = ctx.scene->GetWorld();

    if (showGrid_ && mode2d) {
        // 画面に入る範囲だけ XY 平面に引く。間隔は半高の 1/5 以下の 10 の冪 (どのズームでも線が 10〜50 本)
        const float spacing = std::pow(10.0f, std::floor(std::log10(orthoSize2d_ * 0.2f)));
        const float aspect = (desiredH_ > 0) ? static_cast<float>(desiredW_) / static_cast<float>(desiredH_) : 1.0f;
        const float halfW = orthoSize2d_ * aspect;
        gridLines_.AddGridXY(camPos_.x - halfW, camPos_.x + halfW, camPos_.y - orthoSize2d_,
                         camPos_.y + orthoSize2d_, spacing, 0x5A5A64FFu, 0xC04848FFu, 0x48C048FFu);
    } else if (showGrid_) {
        gridLines_.AddGrid(20, 1.0f, 0x5A5A64FFu, 0xC04848FFu, 0x4868C0FFu);
    }

    if (uiBoardDrawn_) {
        // UI 板の外枠 (既定キャンバスの 4 辺)。Canvas を持つ要素の矩形は全部この板に重なるので描かない
        const float w = static_cast<float>(uiBoardCanvasW_);
        const float h = static_cast<float>(uiBoardCanvasH_);
        const XMFLOAT3 c[4] = { uiboard::CanvasToWorld(0.0f, 0.0f, uiBoardCanvasH_), uiboard::CanvasToWorld(w, 0.0f, uiBoardCanvasH_),
                                uiboard::CanvasToWorld(w, h, uiBoardCanvasH_), uiboard::CanvasToWorld(0.0f, h, uiBoardCanvasH_) };
        for (int i = 0; i < 4; ++i) {
            lines_.AddLine(c[i], c[(i + 1) % 4], kUiBoardFrameRgba);
        }
    }

    if (showGizmos_) {
        // 呼ぶ順 = 線を積む順
        DrawColliderGizmos(world);
        DrawLightGizmos(world);
        DrawCameraGizmos(ctx, world);
        DrawEmitterGizmos(world);
        DrawSpringJointGizmos(world);
        DrawJointGizmos(world);
        DrawConstantForceGizmos(world);
        DrawCharacterControllerGizmos(world);
        DrawSpriteGizmos(world);
        DrawSprite2DGizmos(ctx, world, selection);
        DrawTilemapGizmos(ctx, world, selection);
        DrawLight2DGizmos(ctx, world);
        DrawShadowCaster2DGizmos(world);
        DrawLine2DGizmos(world);
        DrawSpriteShape2DGizmos(world);
        DrawEffector2DGizmos(world);
        DrawGridAgent2DGizmos(world);
        DrawCamera2DFollowGizmos(world);
        DrawAudioGizmos(ctx, world, selection);
        DrawTextMeshGizmos(world);
        DrawPartSocketGizmos(world);
        DrawPartBoundsGizmos(world);
        DrawReflectionProbeGizmos(world);
        DrawNavSurfaceGizmos(world);
        DrawNavObstacleGizmos(world);
        DrawNavModifierGizmos(world);
        DrawNavLinkGizmos(world);
        DrawPatrolRouteGizmos(ctx, world, selection);
        DrawPerceptionGizmos(ctx, world, selection);
    } else if (selection.colliderEditFileId != 0 && selection.colliderEditFileId == selection.primary) {
        const GameObject selected = ctx.scene->FindByFileId(selection.primary);
        if (selected) {
            DrawColliderGizmos(world, selected.Id());
        }
    }

    AppendChangeBoxes(ctx, lastView_, lastProj_); // M104m2
    AppendRemovedGhosts(ctx, lastView_, lastProj_); // M104r
    DrawSelectionOutline(ctx, world, selection);
    BuildGhostOverlay(ctx); // M72e
}

// コライダー (球 / OBB / カプセル、M28a)。寸法・基底は物理と同じ
// shapes::MakePoseFromMatrix から取る = ギズモと判定のズレを構造的に防ぐ
void SceneViewWindow::DrawColliderGizmos(World& world, EntityID only)
{
    ForEachWithWorldMatrix<ColliderComponent>(world, [&](const ColliderComponent& col, const XMFLOAT4X4& wm, EntityID entity) {
        if (!only.IsNull() && entity != only) {
            return;
        }
        const ShapePose pose = shapes::MakePoseFromMatrix(col, wm);
        const XMFLOAT3 pos = { pose.px, pose.py, pose.pz };
        if (col.shape == collidershape::kSphere) {
            lines_.AddWireSphere(pos, pose.radius, gizmo::kCollider);
        } else if (col.shape == collidershape::kCapsule) {
            lines_.AddWireCapsule(pos, { pose.bx[0], pose.bx[1], pose.bx[2] },
                                  { pose.by[0], pose.by[1], pose.by[2] },
                                  { pose.bz[0], pose.bz[1], pose.bz[2] }, pose.radius,
                                  pose.halfSeg, gizmo::kCollider);
        } else if (col.shape == collidershape::kConvex) {
            // M60f: 凸包は**実際の稜線**を描く。箱で代用すると「どこまでが当たり
            // 判定なのか」が分からず、凸包コライダーのデバッグが成立しない。
            // 実体は MakePoseFromMatrix が convexcol 経由で解決済み (未生成は null)
            const auto* hull = static_cast<const ConvexHullData*>(pose.meshData);
            if (hull != nullptr) {
                auto toWorld = [&](const XMFLOAT3& v) {
                    const float lx = v.x * pose.sx, ly = v.y * pose.sy, lz = v.z * pose.sz;
                    return XMFLOAT3{
                        pose.px + pose.bx[0] * lx + pose.by[0] * ly + pose.bz[0] * lz,
                        pose.py + pose.bx[1] * lx + pose.by[1] * ly + pose.bz[1] * lz,
                        pose.pz + pose.bx[2] * lx + pose.by[2] * ly + pose.bz[2] * lz
                    };
                };
                for (const ConvexEdge& e : hull->edges) {
                    lines_.AddLine(toWorld(hull->verts[static_cast<size_t>(e.v0)]),
                                   toWorld(hull->verts[static_cast<size_t>(e.v1)]),
                                   gizmo::kCollider);
                }
            }
        } else if (col.shape == collidershape::kPolygon2D || col.shape == collidershape::kEdge2D) {
            AddShape2DWire(col, wm);
        } else {
            // OBB: 基底 × スケール適用済み half extents を行列に組んで描画
            XMFLOAT4X4 boxWorld = {
                pose.bx[0], pose.bx[1], pose.bx[2], 0,
                pose.by[0], pose.by[1], pose.by[2], 0,
                pose.bz[0], pose.bz[1], pose.bz[2], 0,
                pose.px,    pose.py,    pose.pz,    1,
            };
            lines_.AddWireBox(boxWorld, { pose.hx, pose.hy, pose.hz }, gizmo::kCollider);
        }
    });
}

// 2D 形状の点列 (緑)。前後面 (z = ±depth/2) の輪郭と、点ごとの支柱を引く。
// 多角形は閉じ、辺の列は closed に従う
void SceneViewWindow::AddShape2DWire(const ColliderComponent& col, const XMFLOAT4X4& wm)
{
    const Shape2D* shape = shape2d::Resolve(col.meshAsset);
    if (shape == nullptr || shape->points.size() < 2) {
        return;
    }
    const float halfDepth = shape->depth * 0.5f;
    auto toWorld = [&wm](const XMFLOAT2& p, float z) {
        return XMFLOAT3{ p.x * wm._11 + p.y * wm._21 + z * wm._31 + wm._41,
                         p.x * wm._12 + p.y * wm._22 + z * wm._32 + wm._42,
                         p.x * wm._13 + p.y * wm._23 + z * wm._33 + wm._43 };
    };
    for (const XMFLOAT2& p : shape->points) {
        lines_.AddLine(toWorld(p, halfDepth), toWorld(p, -halfDepth), gizmo::kShape2D);
    }
    const int32_t segments = (col.shape == collidershape::kPolygon2D)
        ? static_cast<int32_t>(shape->points.size() >= 3 ? shape->points.size() : shape->points.size() - 1)
        : shape->SegmentCount();
    for (int32_t i = 0; i < segments; ++i) {
        const XMFLOAT2& a = shape->points[static_cast<size_t>(i)];
        const XMFLOAT2& b = shape->points[(static_cast<size_t>(i) + 1) % shape->points.size()];
        lines_.AddLine(toWorld(a, halfDepth), toWorld(b, halfDepth), gizmo::kShape2D);
        lines_.AddLine(toWorld(a, -halfDepth), toWorld(b, -halfDepth), gizmo::kShape2D);
    }
}

// ライト (位置マーカー + 前方向)
void SceneViewWindow::DrawLightGizmos(World& world)
{
    ForEachWithWorldMatrix<LightComponent>(world, [&](const LightComponent&, const XMFLOAT4X4& wm, EntityID) {
        const XMFLOAT3 pos = { wm._41, wm._42, wm._43 };
        lines_.AddWireSphere(pos, gizmo::kLightMarkerRadius, gizmo::kLight);
        const XMVECTOR fwd = XMVector3Normalize(XMVectorSet(wm._31, wm._32, wm._33, 0));
        XMFLOAT3 tip;
        XMStoreFloat3(&tip, XMVectorAdd(XMLoadFloat3(&pos), XMVectorScale(fwd, gizmo::kLightDirLength)));
        lines_.AddLine(pos, tip, gizmo::kLight);
    });
}

// カメラ (ボックス glyph) と、選択中 (= 操縦中) の 1 台だけの視錐台ワイヤ。
// 全カメラに視錐台を出すと、カメラが数台あるだけで画面が線だらけになって何も読めなくなる
void SceneViewWindow::DrawCameraGizmos(EngineContext& ctx, World& world)
{
    ForEachWithWorldMatrix<CameraComponent>(world, [&](const CameraComponent&, const XMFLOAT4X4& wm, EntityID) {
        lines_.AddWireBox(wm, gizmo::kCameraBoxHalf, gizmo::kCamera);
    });
    if (camTargetFid_ != 0) {
        if (GameObject obj = ctx.scene->FindByFileId(camTargetFid_)) {
            const auto* cam = world.GetComponent<CameraComponent>(obj.Id());
            const auto* wmc = world.GetComponent<WorldMatrixComponent>(obj.Id());
            if (cam != nullptr && wmc != nullptr) {
                AddFrustumWire(wmc->value, *cam);
            }
        }
    }
}

// パーティクルエミッタ (クロス glyph)
void SceneViewWindow::DrawEmitterGizmos(World& world)
{
    ForEachWithWorldMatrix<ParticleEmitterComponent>(
        world, [&](const ParticleEmitterComponent&, const XMFLOAT4X4& wm, EntityID) {
            const XMFLOAT3 p = { wm._41, wm._42, wm._43 };
            const float r = gizmo::kEmitterCross;
            lines_.AddLine({ p.x - r, p.y, p.z }, { p.x + r, p.y, p.z }, gizmo::kEmitter);
            lines_.AddLine({ p.x, p.y - r, p.z }, { p.x, p.y + r, p.z }, gizmo::kEmitter);
            lines_.AddLine({ p.x, p.y, p.z - r }, { p.x, p.y, p.z + r }, gizmo::kEmitter);
        });
}

// ばねジョイント (owner↔connected を結ぶ線 + 両端マーカー、M29a)
void SceneViewWindow::DrawSpringJointGizmos(World& world)
{
    ForEachWithWorldMatrix<SpringJointComponent>(
        world, [&](const SpringJointComponent& sj, const XMFLOAT4X4& wm, EntityID) {
            if (sj.connectedEntity.IsNull() || !world.IsAlive(sj.connectedEntity)) {
                return;
            }
            const auto* owm = world.GetComponent<WorldMatrixComponent>(sj.connectedEntity);
            if (!owm) {
                return;
            }
            const XMFLOAT3 a = { wm._41, wm._42, wm._43 };
            const XMFLOAT3 b = { owm->value._41, owm->value._42, owm->value._43 };
            lines_.AddLine(a, b, gizmo::kSpring);
            lines_.AddWireSphere(a, gizmo::kSpringEndRadius, gizmo::kSpring);
            lines_.AddWireSphere(b, gizmo::kSpringEndRadius, gizmo::kSpring);
        });
}

// 関節 (M60a)。アンカー 2 点 (owner=緑 / 相手=黄) と、それを結ぶ「ずれ」の線。
// ★**編集中に見えること**がこのギズモの存在理由 — 走らせる前にアンカーの位置が
//   意図どおりかを確かめられないと関節の authoring は成立しない。Play 中の
//   ライブ表示は PhysicsDebugFlags.joints (両ビューに出る) が別に持っている
void SceneViewWindow::DrawJointGizmos(World& world)
{
    auto xform = [](const XMFLOAT4X4& m, const XMFLOAT3& v) {
        return XMFLOAT3{ v.x * m._11 + v.y * m._21 + v.z * m._31 + m._41,
                         v.x * m._12 + v.y * m._22 + v.z * m._32 + m._42,
                         v.x * m._13 + v.y * m._23 + v.z * m._33 + m._43 };
    };
    ForEachWithWorldMatrix<JointComponent>(world, [&](const JointComponent& jc, const XMFLOAT4X4& wm, EntityID) {
        const XMFLOAT3 a = xform(wm, jc.anchor);
        XMFLOAT3 b;
        if (jc.connectedEntity.IsNull()) {
            b = jc.connectedAnchor; // 相手が居ないときだけワールド座標 (ソルバと同規約)
        } else {
            const auto* owm = world.GetComponent<WorldMatrixComponent>(jc.connectedEntity);
            if (!owm) {
                return;
            }
            b = xform(owm->value, jc.connectedAnchor);
        }
        lines_.AddWireSphere(a, gizmo::kJointAnchorRadius, gizmo::kJointA);
        lines_.AddWireSphere(b, gizmo::kJointAnchorRadius, gizmo::kJointB);
        lines_.AddLine(a, b, gizmo::kJointErr);
    });
}

// 定常力 (力方向の矢印、M29a)
void SceneViewWindow::DrawConstantForceGizmos(World& world)
{
    ForEachWithWorldMatrix<ConstantForceComponent>(
        world, [&](const ConstantForceComponent& cf, const XMFLOAT4X4& wm, EntityID) {
            XMVECTOR dir = XMVectorSet(cf.force.x, cf.force.y, cf.force.z, 0);
            if (cf.relative != 0) {
                // ローカル指定はワールド行列の回転成分で向きを変換 (表示のみ)
                XMFLOAT4X4 rot = wm;
                rot._41 = rot._42 = rot._43 = 0;
                dir = XMVector3TransformNormal(dir, XMLoadFloat4x4(&rot));
            }
            if (XMVectorGetX(XMVector3LengthSq(dir)) < 1e-8f) {
                return;
            }
            dir = XMVector3Normalize(dir);
            const XMFLOAT3 p = { wm._41, wm._42, wm._43 };
            XMFLOAT3 tip;
            XMStoreFloat3(&tip, XMVectorAdd(XMLoadFloat3(&p), XMVectorScale(dir, gizmo::kForceArrowLength)));
            lines_.AddLine(p, tip, gizmo::kForce);
            // 矢先 (tip から根本方向へ小さな八の字)
            XMVECTOR back = XMVectorScale(dir, -gizmo::kForceHeadBack);
            XMVECTOR up = XMVectorSet(0, 1, 0, 0);
            XMVECTOR side = XMVector3Cross(dir, up);
            if (XMVectorGetX(XMVector3LengthSq(side)) < 1e-6f) {
                side = XMVectorSet(1, 0, 0, 0);
            } else {
                side = XMVector3Normalize(side);
            }
            XMFLOAT3 w1, w2;
            XMStoreFloat3(&w1, XMVectorAdd(XMLoadFloat3(&tip),
                                           XMVectorAdd(back, XMVectorScale(side, gizmo::kForceHeadSide))));
            XMStoreFloat3(&w2, XMVectorAdd(XMLoadFloat3(&tip),
                                           XMVectorSubtract(back, XMVectorScale(side, gizmo::kForceHeadSide))));
            lines_.AddLine(tip, w1, gizmo::kForce);
            lines_.AddLine(tip, w2, gizmo::kForce);
        });
}

// キャラクターコントローラ (カプセルワイヤ、M29b)。寸法規約は物理とミラー
// (radius×max(sx,sz)、halfSeg = height/2×sy − radius、常にワールド Y 軸)
void SceneViewWindow::DrawCharacterControllerGizmos(World& world)
{
    ForEachWithWorldMatrix<CharacterControllerComponent>(
        world, [&](const CharacterControllerComponent& cc, const XMFLOAT4X4& wm, EntityID) {
            const XMFLOAT3 sc = MatrixScale(wm);
            const float wr = cc.radius * std::max(std::fabs(sc.x), std::fabs(sc.z));
            const float wh = cc.height * 0.5f * std::fabs(sc.y);
            const float halfSeg = (wh > wr) ? (wh - wr) : 0.0f;
            lines_.AddWireCapsule({ wm._41, wm._42, wm._43 }, { 1, 0, 0 }, { 0, 1, 0 },
                                  { 0, 0, 1 }, wr, halfSeg, gizmo::kCharCtrl);
        });
}

// スプライト (サイズ枠、M29c)。ビルボードは常時回るのでワイヤは XY 平面固定のヒント表示
void SceneViewWindow::DrawSpriteGizmos(World& world)
{
    ForEachWithWorldMatrix<SpriteRendererComponent>(
        world, [&](const SpriteRendererComponent& sp, const XMFLOAT4X4& wm, EntityID) {
            const XMFLOAT3 p = { wm._41, wm._42, wm._43 };
            const float hx = sp.size.x * 0.5f;
            const float hy = sp.size.y * 0.5f;
            lines_.AddLine({ p.x - hx, p.y - hy, p.z }, { p.x + hx, p.y - hy, p.z }, gizmo::kVfx);
            lines_.AddLine({ p.x + hx, p.y - hy, p.z }, { p.x + hx, p.y + hy, p.z }, gizmo::kVfx);
            lines_.AddLine({ p.x + hx, p.y + hy, p.z }, { p.x - hx, p.y + hy, p.z }, gizmo::kVfx);
            lines_.AddLine({ p.x - hx, p.y + hy, p.z }, { p.x - hx, p.y - hy, p.z }, gizmo::kVfx);
        });
}

// 選択中の Sprite2D の矩形 (白) と pivot (黄の十字)、全 SpriteMask2D の矩形 (紫、M94)。2D モードでなくても描く。
// 矩形は描画と同じ寸法 (Sprite2DRenderer::LocalRect。Sliced / Tiled は size) に flip を掛けて、ワールド行列で運ぶ
void SceneViewWindow::DrawSprite2DGizmos(EngineContext& ctx, World& world, const Selection& selection)
{
    // 寸法が決まらない間 (未解決 / テクスチャ未ロード) は描画側のマゼンタと同じ 1 単位角
    auto localRect = [&ctx](AssetID sprite, const Sprite2DComponent* sizedBy, float rect[4]) {
        rect[0] = -0.5f;
        rect[1] = -0.5f;
        rect[2] = 0.5f;
        rect[3] = 0.5f;
        SpriteLibrary* lib = spritelib::Library();
        const SpriteDef* def = (lib != nullptr) ? lib->Get(sprite) : nullptr;
        const Texture* tex = (def != nullptr) ? ctx.resources->textures.Get(def->texture) : nullptr;
        if (tex == nullptr) {
            return;
        }
        if (sizedBy != nullptr && (sizedBy->drawMode == 1 || sizedBy->drawMode == 2)) {
            rect[0] = -def->pivot[0] * sizedBy->size.x;
            rect[1] = -def->pivot[1] * sizedBy->size.y;
            rect[2] = rect[0] + sizedBy->size.x;
            rect[3] = rect[1] + sizedBy->size.y;
        } else {
            Sprite2DRenderer::LocalRect(*def, tex->width, tex->height, rect);
        }
    };

    ForEachWithWorldMatrix<SpriteMask2DComponent>(
        world, [&](const SpriteMask2DComponent& mk, const XMFLOAT4X4& m, EntityID) {
            float rect[4];
            localRect(mk.sprite, nullptr, rect);
            auto toWorld = [&m](float x, float y) {
                return XMFLOAT3{ x * m._11 + y * m._21 + m._41, x * m._12 + y * m._22 + m._42,
                                 x * m._13 + y * m._23 + m._43 };
            };
            const XMFLOAT3 c0 = toWorld(rect[0], rect[1]);
            const XMFLOAT3 c1 = toWorld(rect[2], rect[1]);
            const XMFLOAT3 c2 = toWorld(rect[2], rect[3]);
            const XMFLOAT3 c3 = toWorld(rect[0], rect[3]);
            lines_.AddLine(c0, c1, gizmo::kSpriteMask2D);
            lines_.AddLine(c1, c2, gizmo::kSpriteMask2D);
            lines_.AddLine(c2, c3, gizmo::kSpriteMask2D);
            lines_.AddLine(c3, c0, gizmo::kSpriteMask2D);
        });

    const GameObject selected = ctx.scene->FindByFileId(selection.primary);
    if (!selected) {
        return;
    }
    const auto* sp = world.GetComponent<Sprite2DComponent>(selected.Id());
    const auto* wmc = world.GetComponent<WorldMatrixComponent>(selected.Id());
    if (sp == nullptr || wmc == nullptr) {
        return;
    }
    float rect[4];
    localRect(sp->sprite, sp, rect);
    const float sx = sp->flipX ? -1.0f : 1.0f;
    const float sy = sp->flipY ? -1.0f : 1.0f;
    const XMFLOAT4X4& m = wmc->value;
    auto toWorld = [&m](float x, float y) {
        return XMFLOAT3{ x * m._11 + y * m._21 + m._41, x * m._12 + y * m._22 + m._42,
                         x * m._13 + y * m._23 + m._43 };
    };
    const XMFLOAT3 c0 = toWorld(rect[0] * sx, rect[1] * sy);
    const XMFLOAT3 c1 = toWorld(rect[2] * sx, rect[1] * sy);
    const XMFLOAT3 c2 = toWorld(rect[2] * sx, rect[3] * sy);
    const XMFLOAT3 c3 = toWorld(rect[0] * sx, rect[3] * sy);
    lines_.AddLine(c0, c1, gizmo::kSprite2DRect);
    lines_.AddLine(c1, c2, gizmo::kSprite2DRect);
    lines_.AddLine(c2, c3, gizmo::kSprite2DRect);
    lines_.AddLine(c3, c0, gizmo::kSprite2DRect);

    // pivot = エンティティの原点。十字は画面上で一定の大きさにする (2D は半高から、3D は固定)
    const float half = mode2d ? orthoSize2d_ * (gizmo::kSprite2DPivotCrossPx / std::max(1, desiredH_) * 2.0f) : 0.1f;
    const XMFLOAT3 xa = toWorld(half, 0.0f);
    const XMFLOAT3 xb = toWorld(-half, 0.0f);
    const XMFLOAT3 ya = toWorld(0.0f, half);
    const XMFLOAT3 yb = toWorld(0.0f, -half);
    lines_.AddLine(xb, xa, gizmo::kSprite2DPivot);
    lines_.AddLine(yb, ya, gizmo::kSprite2DPivot);
}

// 全 Light2D の輪郭 (黄)。Spot = 内外半径の円弧 (扇形なら両端の半径線も)、Freeform = 多角形、
// Sprite = 矩形、Global = 小さい太陽マーク (画面上で一定の大きさ)
void SceneViewWindow::DrawLight2DGizmos(EngineContext& ctx, World& world)
{
    const float sunRadius = mode2d ? orthoSize2d_ * (24.0f / std::max(1, desiredH_)) : 0.3f;
    ForEachWithWorldMatrix<Light2DComponent>(
        world, [&](const Light2DComponent& lc, const XMFLOAT4X4& m, EntityID) {
            const XMFLOAT3 c = { m._41, m._42, m._43 };
            const auto toWorld = [&m](float x, float y) {
                return XMFLOAT3{ x * m._11 + y * m._21 + m._41, x * m._12 + y * m._22 + m._42,
                                 x * m._13 + y * m._23 + m._43 };
            };
            if (lc.type == light2dtype::kSpot) {
                // 向きは +X をエンティティの回転で運んだ方向。扇の全角は outerAngleDeg
                const float dirLen = std::sqrt(m._11 * m._11 + m._12 * m._12);
                const float baseAngle = (dirLen > 1.0e-6f) ? std::atan2(m._12, m._11) : 0.0f;
                const float outerDeg = std::clamp(lc.outerAngleDeg, 0.0f, 360.0f);
                const bool cone = outerDeg < 360.0f;
                const float span = outerDeg * XM_PI / 180.0f;
                const float start = cone ? baseAngle - span * 0.5f : 0.0f;
                const float sweep = cone ? span : 2.0f * XM_PI;
                const float radii[2] = { std::max(lc.innerRadius, 0.0f), std::max(lc.outerRadius, 0.0f) };
                for (float r : radii) {
                    if (r <= 0.0f) {
                        continue;
                    }
                    const int seg = std::max(2, static_cast<int>(gizmo::kLight2DArcSegments * sweep / (2.0f * XM_PI)));
                    XMFLOAT3 prev = { c.x + r * std::cos(start), c.y + r * std::sin(start), c.z };
                    for (int i = 1; i <= seg; ++i) {
                        const float a = start + sweep * static_cast<float>(i) / static_cast<float>(seg);
                        const XMFLOAT3 cur = { c.x + r * std::cos(a), c.y + r * std::sin(a), c.z };
                        lines_.AddLine(prev, cur, gizmo::kLight2D);
                        prev = cur;
                    }
                }
                if (cone && radii[1] > 0.0f) {
                    lines_.AddLine(c, { c.x + radii[1] * std::cos(start), c.y + radii[1] * std::sin(start), c.z },
                                   gizmo::kLight2D);
                    const float end = start + sweep;
                    lines_.AddLine(c, { c.x + radii[1] * std::cos(end), c.y + radii[1] * std::sin(end), c.z },
                                   gizmo::kLight2D);
                }
            } else if (lc.type == light2dtype::kFreeform) {
                const int n = std::clamp(lc.pointCount, 0, kLight2DMaxPoints);
                for (int i = 0; i < n && n >= 2; ++i) {
                    const XMFLOAT2& a = lc.points[i];
                    const XMFLOAT2& b = lc.points[(i + 1) % n];
                    lines_.AddLine(toWorld(a.x, a.y), toWorld(b.x, b.y), gizmo::kLight2D);
                }
            } else if (lc.type == light2dtype::kSprite) {
                // 寸法が決まらない間 (未解決 / テクスチャ未ロード) は描画側と同じ 1 単位角
                float rect[4] = { -0.5f, -0.5f, 0.5f, 0.5f };
                SpriteLibrary* lib = spritelib::Library();
                const SpriteDef* def = (lib != nullptr) ? lib->Get(lc.sprite) : nullptr;
                const Texture* tex = (def != nullptr) ? ctx.resources->textures.Get(def->texture) : nullptr;
                if (tex != nullptr) {
                    Sprite2DRenderer::LocalRect(*def, tex->width, tex->height, rect);
                }
                const XMFLOAT3 c0 = toWorld(rect[0], rect[1]);
                const XMFLOAT3 c1 = toWorld(rect[2], rect[1]);
                const XMFLOAT3 c2 = toWorld(rect[2], rect[3]);
                const XMFLOAT3 c3 = toWorld(rect[0], rect[3]);
                lines_.AddLine(c0, c1, gizmo::kLight2D);
                lines_.AddLine(c1, c2, gizmo::kLight2D);
                lines_.AddLine(c2, c3, gizmo::kLight2D);
                lines_.AddLine(c3, c0, gizmo::kLight2D);
            } else {
                // Global: 円 + 8 本の光線
                constexpr int kRays = 8;
                constexpr int kCircleSegments = 16;
                const float inner = sunRadius * 0.5f;
                XMFLOAT3 prev = { c.x + inner, c.y, c.z };
                for (int i = 1; i <= kCircleSegments; ++i) {
                    const float a = 2.0f * XM_PI * static_cast<float>(i) / static_cast<float>(kCircleSegments);
                    const XMFLOAT3 cur = { c.x + inner * std::cos(a), c.y + inner * std::sin(a), c.z };
                    lines_.AddLine(prev, cur, gizmo::kLight2D);
                    prev = cur;
                }
                for (int i = 0; i < kRays; ++i) {
                    const float a = 2.0f * XM_PI * static_cast<float>(i) / static_cast<float>(kRays);
                    lines_.AddLine({ c.x + inner * 1.3f * std::cos(a), c.y + inner * 1.3f * std::sin(a), c.z },
                                   { c.x + sunRadius * std::cos(a), c.y + sunRadius * std::sin(a), c.z },
                                   gizmo::kLight2D);
                }
            }
        });
}

// 全 ShadowCaster2D の多角形 (紫)。影になる形そのもの (Sprite2DRenderer::BuildShadowPolygon と同じ)
void SceneViewWindow::DrawShadowCaster2DGizmos(World& world)
{
    std::vector<XMFLOAT2> polygon;
    ForEachWithWorldMatrix<ShadowCaster2DComponent>(
        world, [&](const ShadowCaster2DComponent& sc, const XMFLOAT4X4& m, EntityID entity) {
            if (!Sprite2DRenderer::BuildShadowPolygon(world, entity, sc, m, polygon)) {
                return;
            }
            for (size_t i = 0; i < polygon.size(); ++i) {
                const XMFLOAT2& a = polygon[i];
                const XMFLOAT2& b = polygon[(i + 1) % polygon.size()];
                lines_.AddLine({ a.x, a.y, m._43 }, { b.x, b.y, m._43 }, gizmo::kShadowCaster2D);
            }
        });
}

// 全 Line2D の点列 (白)。loop か fill の線は最後の点から最初の点へも引く (帯・塗りの実際の形ではなく点列そのもの)
void SceneViewWindow::DrawLine2DGizmos(World& world)
{
    ForEachWithWorldMatrix<Line2DComponent>(
        world, [&](const Line2DComponent& ln, const XMFLOAT4X4& m, EntityID) {
            const int count = std::clamp(ln.pointCount, 0, kLine2DMaxPoints);
            if (count < 2) {
                return;
            }
            const auto toWorld = [&](const XMFLOAT2& p) {
                return XMFLOAT3(p.x * m._11 + p.y * m._21 + m._41, p.x * m._12 + p.y * m._22 + m._42,
                                p.x * m._13 + p.y * m._23 + m._43);
            };
            const int segments = ((ln.loop || ln.fill) && count >= 3) ? count : count - 1;
            for (int i = 0; i < segments; ++i) {
                lines_.AddLine(toWorld(ln.points[i]), toWorld(ln.points[(i + 1) % count]), gizmo::kLine2D);
            }
        });
}

// 全 SpriteShape2D の輪郭 (白。collider が立っていれば緑)。smooth ならスプライン評価後の折れ線を引く
void SceneViewWindow::DrawSpriteShape2DGizmos(World& world)
{
    std::vector<XMFLOAT2> polyline;
    ForEachWithWorldMatrix<SpriteShape2DComponent>(
        world, [&](const SpriteShape2DComponent& sh, const XMFLOAT4X4& m, EntityID) {
            const int count = std::clamp(sh.pointCount, 0, kSpriteShape2DMaxPoints);
            spriteshape::EvaluateSpline(sh.points, count, sh.closed, sh.smooth, polyline);
            if (polyline.size() < 2) {
                return;
            }
            const auto toWorld = [&](const XMFLOAT2& p) {
                return XMFLOAT3(p.x * m._11 + p.y * m._21 + m._41, p.x * m._12 + p.y * m._22 + m._42,
                                p.x * m._13 + p.y * m._23 + m._43);
            };
            const uint32_t color = sh.collider ? gizmo::kShape2D : gizmo::kLine2D;
            const size_t n = polyline.size();
            const size_t segments = spriteshape::IsClosedOutline(count, sh.closed) ? n : n - 1;
            for (size_t i = 0; i < segments; ++i) {
                lines_.AddLine(toWorld(polyline[i]), toWorld(polyline[(i + 1) % n]), color);
            }
        });
}

// 全 GridAgent2D の経路 (橙): 足元から次のセルの中心への線と、次のセル・目的地セルの枠。
// 経路全体は持たない (1 つ先のセルだけ覚える) ので、描くのは今向かっている区間だけ
void SceneViewWindow::DrawGridAgent2DGizmos(World& world)
{
    ForEachWithWorldMatrix<GridAgent2DComponent>(
        world, [&](const GridAgent2DComponent& ga, const XMFLOAT4X4& m, EntityID) {
            if (!ga.hasDestination || !ga.hasPlan || ga.tilemap.IsNull() || !world.IsAlive(ga.tilemap)) {
                return;
            }
            const TilemapAsset* map = TilemapSystem::AssetOf(world, ga.tilemap);
            if (map == nullptr) {
                return;
            }
            const XMFLOAT3 origin = TilemapSystem::OriginOf(world, ga.tilemap);
            const float cw = map->cellSize[0];
            const float ch = map->cellSize[1];
            const auto box = [&](int32_t cx, int32_t cy) {
                const float x0 = origin.x + static_cast<float>(cx) * cw;
                const float y0 = origin.y + static_cast<float>(cy) * ch;
                const float z = origin.z;
                lines_.AddLine({ x0, y0, z }, { x0 + cw, y0, z }, gizmo::kEffector2D);
                lines_.AddLine({ x0 + cw, y0, z }, { x0 + cw, y0 + ch, z }, gizmo::kEffector2D);
                lines_.AddLine({ x0 + cw, y0 + ch, z }, { x0, y0 + ch, z }, gizmo::kEffector2D);
                lines_.AddLine({ x0, y0 + ch, z }, { x0, y0, z }, gizmo::kEffector2D);
            };
            box(ga.goalCellX, ga.goalCellY);
            if (ga.status == navagentstatus::kMoving || ga.status == navagentstatus::kStuck) {
                box(ga.nextCellX, ga.nextCellY);
                lines_.AddLine({ m._41, m._42, m._43 },
                               { origin.x + (static_cast<float>(ga.nextCellX) + 0.5f) * cw,
                                 origin.y + (static_cast<float>(ga.nextCellY) + 0.5f) * ch, m._43 },
                               gizmo::kEffector2D);
            }
        });
}

// 全 Camera2DFollow の deadZone (青の矩形、カメラ位置中心) と bounds (青の太線)。
// boundsFromTilemap はアセットの衝突レイヤーの外接矩形で描く (実行中のセル書き換えは反映しない近似)
void SceneViewWindow::DrawCamera2DFollowGizmos(World& world)
{
    const auto rect = [&](float x0, float y0, float x1, float y1, float z, float thick, int passes) {
        for (int i = -(passes - 1) / 2; i <= passes / 2; ++i) {
            const float d = static_cast<float>(i) * thick;
            const float ax = x0 - d, ay = y0 - d, bx = x1 + d, by = y1 + d;
            lines_.AddLine({ ax, ay, z }, { bx, ay, z }, gizmo::kCamera2DFollow);
            lines_.AddLine({ bx, ay, z }, { bx, by, z }, gizmo::kCamera2DFollow);
            lines_.AddLine({ bx, by, z }, { ax, by, z }, gizmo::kCamera2DFollow);
            lines_.AddLine({ ax, by, z }, { ax, ay, z }, gizmo::kCamera2DFollow);
        }
    };
    ForEachWithWorldMatrix<Camera2DFollowComponent>(
        world, [&](const Camera2DFollowComponent& f, const XMFLOAT4X4& m, EntityID) {
            if (f.deadZone.x > 0.0f || f.deadZone.y > 0.0f) {
                rect(m._41 - f.deadZone.x, m._42 - f.deadZone.y, m._41 + f.deadZone.x, m._42 + f.deadZone.y, m._43, 0.0f, 1);
            }
            if (!f.useBounds) {
                return;
            }
            float x0 = f.boundsMin.x, y0 = f.boundsMin.y, x1 = f.boundsMax.x, y1 = f.boundsMax.y;
            if (!f.boundsFromTilemap.IsNull() && world.IsAlive(f.boundsFromTilemap)) {
                const TilemapAsset* map = TilemapSystem::AssetOf(world, f.boundsFromTilemap);
                bool found = false;
                int32_t minX = 0, minY = 0, maxX = 0, maxY = 0;
                if (map != nullptr) {
                    for (const TilemapLayer& layer : map->layers) {
                        if (!layer.collision) {
                            continue;
                        }
                        for (const auto& [key, chunk] : layer.chunks) {
                            for (size_t i = 0; i < kTilemapChunkCells; ++i) {
                                if (tilecell::TileId(chunk.cells[i]) == 0u) {
                                    continue;
                                }
                                const int32_t local = static_cast<int32_t>(i);
                                const int32_t cx = key.cx * kTilemapChunkSize + local % kTilemapChunkSize;
                                const int32_t cy = key.cy * kTilemapChunkSize + local / kTilemapChunkSize;
                                minX = found ? std::min(minX, cx) : cx;
                                minY = found ? std::min(minY, cy) : cy;
                                maxX = found ? std::max(maxX, cx) : cx;
                                maxY = found ? std::max(maxY, cy) : cy;
                                found = true;
                            }
                        }
                    }
                }
                if (found) {
                    const XMFLOAT3 origin = TilemapSystem::OriginOf(world, f.boundsFromTilemap);
                    x0 = origin.x + static_cast<float>(minX) * map->cellSize[0];
                    y0 = origin.y + static_cast<float>(minY) * map->cellSize[1];
                    x1 = origin.x + static_cast<float>(maxX + 1) * map->cellSize[0];
                    y1 = origin.y + static_cast<float>(maxY + 1) * map->cellSize[1];
                }
            }
            const float thick = gizmo::kCamera2DBoundsThickness * std::max(std::fabs(x1 - x0), std::fabs(y1 - y0));
            rect(x0, y0, x1, y1, m._43, thick, 3);
        });
}

// 全 Effector2D の作用の向き (橙の矢印、XY 平面)。Area は力の向き、Surface は面の動く向き、Buoyancy は上、
// Point は領域中心へ (反発なら外へ) の 4 本。領域そのものはトリガー Collider のギズモが引く
void SceneViewWindow::DrawEffector2DGizmos(World& world)
{
    ForEachWithWorldMatrix<Effector2DComponent>(
        world, [&](const Effector2DComponent& eff, const XMFLOAT4X4& m, EntityID) {
            const auto arrow = [&](float px, float py, float pz, float dx, float dy) {
                const float len = std::sqrt(dx * dx + dy * dy);
                if (len < 1e-6f) {
                    return;
                }
                dx /= len;
                dy /= len;
                const float tipX = px + dx * gizmo::kForceArrowLength;
                const float tipY = py + dy * gizmo::kForceArrowLength;
                lines_.AddLine({ px, py, pz }, { tipX, tipY, pz }, gizmo::kEffector2D);
                // 矢先: 根本方向へ戻り、XY 平面の法線方向へ開く
                const float backX = tipX - dx * gizmo::kForceHeadBack;
                const float backY = tipY - dy * gizmo::kForceHeadBack;
                lines_.AddLine({ tipX, tipY, pz }, { backX - dy * gizmo::kForceHeadSide, backY + dx * gizmo::kForceHeadSide, pz },
                               gizmo::kEffector2D);
                lines_.AddLine({ tipX, tipY, pz }, { backX + dy * gizmo::kForceHeadSide, backY - dx * gizmo::kForceHeadSide, pz },
                               gizmo::kEffector2D);
            };
            const float ox = m._41, oy = m._42, oz = m._43;
            switch (eff.type) {
            case effector2dtype::kArea:
                arrow(ox, oy, oz, eff.force.x, eff.force.y);
                break;
            case effector2dtype::kSurface:
                arrow(ox, oy, oz, m._11 * (eff.surfaceSpeed < 0.0f ? -1.0f : 1.0f),
                      m._12 * (eff.surfaceSpeed < 0.0f ? -1.0f : 1.0f));
                break;
            case effector2dtype::kBuoyancy:
                arrow(ox, oy, oz, 0.0f, 1.0f);
                break;
            case effector2dtype::kPoint: {
                // 中心から 2 本分離れた 4 方向の点から中心へ (反発なら中心から外へ向けて)
                const float sign = eff.magnitude < 0.0f ? -1.0f : 1.0f;
                const float r = gizmo::kForceArrowLength * 2.0f;
                const float dirs[4][2] = { { 1.0f, 0.0f }, { -1.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, -1.0f } };
                for (const auto& d : dirs) {
                    if (sign > 0.0f) {
                        arrow(ox + d[0] * r, oy + d[1] * r, oz, -d[0], -d[1]);
                    } else {
                        arrow(ox + d[0] * (r - gizmo::kForceArrowLength), oy + d[1] * (r - gizmo::kForceArrowLength), oz,
                              d[0], d[1]);
                    }
                }
                break;
            }
            default:
                break;
            }
        });
}

// Tilemap の使用チャンクの範囲 (灰、全 Tilemap) と、2D モードで選択中の Tilemap のセル格子 (薄い灰、画面内だけ)
void SceneViewWindow::DrawTilemapGizmos(EngineContext& ctx, World& world, const Selection& selection)
{
    const EntityID selected = [&] {
        const GameObject go = ctx.scene->FindByFileId(selection.primary);
        return go ? go.Id() : kNullEntity;
    }();
    ForEachWithWorldMatrix<TilemapComponent>(
        world, [&](const TilemapComponent& tm, const XMFLOAT4X4& m, EntityID e) {
            const TilemapAsset* map = tilemap::Resolve(tm.tilemap);
            if (map == nullptr) {
                return;
            }
            const float sx = map->cellSize[0];
            const float sy = map->cellSize[1];
            const XMFLOAT3 origin = { m._41, m._42, m._43 };
            int32_t minCx = 0;
            int32_t minCy = 0;
            int32_t maxCx = 0;
            int32_t maxCy = 0;
            if (map->ChunkBounds(minCx, minCy, maxCx, maxCy)) {
                const float chunkW = static_cast<float>(kTilemapChunkSize) * sx;
                const float chunkH = static_cast<float>(kTilemapChunkSize) * sy;
                const float x0 = origin.x + static_cast<float>(minCx) * chunkW;
                const float y0 = origin.y + static_cast<float>(minCy) * chunkH;
                const float x1 = origin.x + static_cast<float>(maxCx + 1) * chunkW;
                const float y1 = origin.y + static_cast<float>(maxCy + 1) * chunkH;
                lines_.AddLine({ x0, y0, origin.z }, { x1, y0, origin.z }, gizmo::kTilemapBounds);
                lines_.AddLine({ x1, y0, origin.z }, { x1, y1, origin.z }, gizmo::kTilemapBounds);
                lines_.AddLine({ x1, y1, origin.z }, { x0, y1, origin.z }, gizmo::kTilemapBounds);
                lines_.AddLine({ x0, y1, origin.z }, { x0, y0, origin.z }, gizmo::kTilemapBounds);
            }
            // 衝突の箱 (緑)。絞り込まない全箱で、Play 中は書き換え済みのセルが反映される
            if (tm.showCollision) {
                if (TilemapSystem* sim = tilemap::System()) {
                    std::vector<StaticShape> boxes;
                    sim->AppendCollisionShapes(world, e, boxes);
                    for (const StaticShape& b : boxes) {
                        const XMFLOAT3 lo = { b.pose.px - b.pose.hx, b.pose.py - b.pose.hy, b.pose.pz };
                        const XMFLOAT3 hi = { b.pose.px + b.pose.hx, b.pose.py + b.pose.hy, b.pose.pz };
                        lines_.AddLine({ lo.x, lo.y, lo.z }, { hi.x, lo.y, lo.z }, gizmo::kCollider);
                        lines_.AddLine({ hi.x, lo.y, lo.z }, { hi.x, hi.y, lo.z }, gizmo::kCollider);
                        lines_.AddLine({ hi.x, hi.y, lo.z }, { lo.x, hi.y, lo.z }, gizmo::kCollider);
                        lines_.AddLine({ lo.x, hi.y, lo.z }, { lo.x, lo.y, lo.z }, gizmo::kCollider);
                    }
                }
            }
            if (!mode2d || e != selected) {
                return;
            }
            // 画面に入るセルの範囲 (camPos_ を中心に半高 orthoSize2d_)
            const float aspect = (desiredH_ > 0) ? static_cast<float>(desiredW_) / static_cast<float>(desiredH_) : 1.0f;
            const float halfW = orthoSize2d_ * aspect;
            const int ix0 = static_cast<int>(std::floor((camPos_.x - halfW - origin.x) / sx));
            const int ix1 = static_cast<int>(std::ceil((camPos_.x + halfW - origin.x) / sx));
            const int iy0 = static_cast<int>(std::floor((camPos_.y - orthoSize2d_ - origin.y) / sy));
            const int iy1 = static_cast<int>(std::ceil((camPos_.y + orthoSize2d_ - origin.y) / sy));
            if (ix1 - ix0 > gizmo::kTilemapCellLineLimit || iy1 - iy0 > gizmo::kTilemapCellLineLimit) {
                return;
            }
            const float left = origin.x + static_cast<float>(ix0) * sx;
            const float right = origin.x + static_cast<float>(ix1) * sx;
            const float bottom = origin.y + static_cast<float>(iy0) * sy;
            const float top = origin.y + static_cast<float>(iy1) * sy;
            for (int ix = ix0; ix <= ix1; ++ix) {
                const float x = origin.x + static_cast<float>(ix) * sx;
                lines_.AddLine({ x, bottom, origin.z }, { x, top, origin.z }, gizmo::kTilemapCell);
            }
            for (int iy = iy0; iy <= iy1; ++iy) {
                const float y = origin.y + static_cast<float>(iy) * sy;
                lines_.AddLine({ left, y, origin.z }, { right, y, origin.z }, gizmo::kTilemapCell);
            }
        });
}

// オーディオ (M45e)。音源はマーカー球、リスナーは向きが要るので前方向線も引く。
// **減衰球 (min/max) は選択中の 1 個だけ** — 全音源に描くとシーンが球だらけになる
void SceneViewWindow::DrawAudioGizmos(EngineContext& ctx, World& world, const Selection& selection)
{
    const GameObject selForAudio = ctx.scene->FindByFileId(selection.primary);
    const EntityID selAudioEntity = selForAudio ? selForAudio.Id() : kNullEntity;

    ForEachWithWorldMatrix<AudioSourceComponent>(
        world, [&](const AudioSourceComponent& src, const XMFLOAT4X4& wm, EntityID e) {
            const XMFLOAT3 p = { wm._41, wm._42, wm._43 };
            lines_.AddWireSphere(p, gizmo::kAudioMarkerRadius, gizmo::kAudio);
            if (!(e == selAudioEntity)) {
                return;
            }
            // ★実効値は再生時とまったく同じ 1 本の規則 (MakeSourcePlay) から取る。
            //   ここで overrideAttenuation の分岐を書き直すと、ギズモと実際の鳴り方が
            //   静かにズレる (コライダーのギズモを shapes:: 経由にしてあるのと同じ理由)
            const SoundAsset* asset = ctx.sounds != nullptr ? ctx.sounds->Get(src.sound.value) : nullptr;
            if (asset == nullptr || ctx.audio == nullptr) {
                return;
            }
            PlayDesc desc;
            AudioSpatial sp;
            MakeSourcePlay(*asset, src, *ctx.audio, -1, 0.0f, 0.0f, desc, sp);
            if (sp.spatialBlend <= 0.0f) {
                return; // 2D 音源に距離球を描くと嘘になる
            }
            lines_.AddWireSphere(p, sp.minDistance, gizmo::kAudioMin);
            lines_.AddWireSphere(p, sp.maxDistance, gizmo::kAudioMax);
        });

    ForEachWithWorldMatrix<AudioListenerComponent>(
        world, [&](const AudioListenerComponent&, const XMFLOAT4X4& wm, EntityID) {
            const XMFLOAT3 pos = { wm._41, wm._42, wm._43 };
            lines_.AddWireSphere(pos, gizmo::kListenerMarkerRadius, gizmo::kAudio);
            const XMVECTOR fwd = XMVector3Normalize(XMVectorSet(wm._31, wm._32, wm._33, 0));
            XMFLOAT3 tip;
            XMStoreFloat3(&tip, XMVectorAdd(XMLoadFloat3(&pos), XMVectorScale(fwd, gizmo::kListenerDirLength)));
            lines_.AddLine(pos, tip, gizmo::kAudio);
        });
}

// 3D テキスト (T 字 glyph、M29c)
void SceneViewWindow::DrawTextMeshGizmos(World& world)
{
    ForEachWithWorldMatrix<TextMeshComponent>(world, [&](const TextMeshComponent&, const XMFLOAT4X4& wm, EntityID) {
        const XMFLOAT3 p = { wm._41, wm._42, wm._43 };
        const float r = gizmo::kTextGlyph;
        lines_.AddLine({ p.x - r, p.y + r, p.z }, { p.x + r, p.y + r, p.z }, gizmo::kVfx);
        lines_.AddLine({ p.x, p.y + r, p.z }, { p.x, p.y - r, p.z }, gizmo::kVfx);
    });
}

// 部位ソケット (八面体 glyph + 前方ティック、M48i)。
// ボーン追従 (joint 指定あり) と静的ソケットで色を分ける — 実行時に動くかどうかが
// 一目で分かることが、この glyph の主目的
void SceneViewWindow::DrawPartSocketGizmos(World& world)
{
    ForEachWithWorldMatrix<PartComponent>(world, [&](const PartComponent& pc, const XMFLOAT4X4& wm, EntityID) {
        const XMFLOAT3 p = { wm._41, wm._42, wm._43 };
        const uint32_t c = (pc.joint[0] != '\0') ? gizmo::kPartBone : gizmo::kPartStatic;
        // 八面体のワイヤ (= 3 平面の菱形)。ワールド軸に揃えるので向きに関係なく読める
        const float r = gizmo::kPartSocketRadius;
        const XMFLOAT3 px = { p.x + r, p.y, p.z }, nx = { p.x - r, p.y, p.z };
        const XMFLOAT3 py = { p.x, p.y + r, p.z }, ny = { p.x, p.y - r, p.z };
        const XMFLOAT3 pz = { p.x, p.y, p.z + r }, nz = { p.x, p.y, p.z - r };
        const XMFLOAT3* ring[3][4] = { { &px, &py, &nx, &ny },
                                       { &py, &pz, &ny, &nz },
                                       { &pz, &px, &nz, &nx } };
        for (const XMFLOAT3** rg : ring) {
            for (int i = 0; i < 4; ++i) {
                lines_.AddLine(*rg[i], *rg[(i + 1) & 3], c);
            }
        }
        // 取り付け向き (+Z) を短いティックで示す — ソケットは向きが本体なので
        const XMVECTOR fwd = XMVector3Normalize(XMVectorSet(wm._31, wm._32, wm._33, 0));
        XMFLOAT3 tip;
        XMStoreFloat3(&tip, XMVectorAdd(XMLoadFloat3(&p), XMVectorScale(fwd, gizmo::kPartTickLength)));
        lines_.AddLine(p, tip, c);
    });
}

// 部位の範囲 (M49): 箱/球ボリュームのワイヤ。ポーズはクリック選択・RaycastParts と
// 同じ Parts::MakePartBoundsPose から取る = 表示と判定のズレを構造的に防ぐ。
// ★Part と PartBounds の両方が要るので ForEachWithWorldMatrix は使わない
void SceneViewWindow::DrawPartBoundsGizmos(World& world)
{
    const ComponentTypeId pbReq[] = { PartComponent::sTypeId, PartBoundsComponent::sTypeId,
                                      WorldMatrixComponent::sTypeId };
    world.ForEachArchetype(pbReq, [&](Archetype& arch) {
        const int pi = arch.FindTypeIndex(PartComponent::sTypeId);
        const int bi = arch.FindTypeIndex(PartBoundsComponent::sTypeId);
        const int wi = arch.FindTypeIndex(WorldMatrixComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const auto* pc = static_cast<const PartComponent*>(arch.GetPtr(pi, row));
            const auto* pb = static_cast<const PartBoundsComponent*>(arch.GetPtr(bi, row));
            const XMFLOAT4X4& wm =
                static_cast<const WorldMatrixComponent*>(arch.GetPtr(wi, row))->value;
            const uint32_t c = (pc->joint[0] != '\0') ? gizmo::kPartBone : gizmo::kPartStatic;
            const ShapePose pose = Parts::MakePartBoundsPose(*pb, wm);
            const XMFLOAT3 pos = { pose.px, pose.py, pose.pz };
            if (pose.shape == collidershape::kSphere) {
                lines_.AddWireSphere(pos, pose.radius, c);
            } else {
                XMFLOAT4X4 boxWorld = {
                    pose.bx[0], pose.bx[1], pose.bx[2], 0,
                    pose.by[0], pose.by[1], pose.by[2], 0,
                    pose.bz[0], pose.bz[1], pose.bz[2], 0,
                    pose.px,    pose.py,    pose.pz,    1,
                };
                lines_.AddWireBox(boxWorld, { pose.hx, pose.hy, pose.hz }, c);
            }
        }
    });
}

// 反射プローブの影響ボックス (M56f)。**箱は軸平行**なのでワールド行列は平行移動だけ
// (エンティティの回転もスケールも見ない = ここで拾わないのが仕様どおり)。
// ★これが無いとプローブは画面に一切現れない — メッシュを持たず、焼くまでは絵にも
//   寄与しないので、置いた箱の大きさを確かめる手段が他に無い
void SceneViewWindow::DrawReflectionProbeGizmos(World& world)
{
    ForEachWithWorldMatrix<ReflectionProbeComponent>(
        world, [&](const ReflectionProbeComponent& rp, const XMFLOAT4X4& wm, EntityID) {
            const XMFLOAT4X4 boxWorld = {
                1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, wm._41, wm._42, wm._43, 1,
            };
            lines_.AddWireBox(boxWorld,
                              { std::fabs(rp.extents.x), std::fabs(rp.extents.y),
                                std::fabs(rp.extents.z) },
                              gizmo::kProbeBox);
            lines_.AddWireSphere({ wm._41, wm._42, wm._43 }, gizmo::kProbePointRadius, gizmo::kProbeBox); // 撮影点
        });
}

// NavMeshSurface のベイク範囲 (M82e)。ベイクが実際に使うのはローカル箱をワールドへ送った AABB なので、
// 箱ではなくその AABB を描く (NavMakeBakeConfig と同じ計算 = 描いた範囲と焼く範囲がずれない)
void SceneViewWindow::DrawNavSurfaceGizmos(World& world)
{
    ForEachWithWorldMatrix<NavMeshSurfaceComponent>(
        world, [&](const NavMeshSurfaceComponent& surface, const XMFLOAT4X4& wm, EntityID) {
            const NavBakeConfig bake = NavMakeBakeConfig(surface, wm);
            lines_.AddAABB({ bake.boundsMin[0], bake.boundsMin[1], bake.boundsMin[2] },
                           { bake.boundsMax[0], bake.boundsMax[1], bake.boundsMax[2] }, gizmo::kNavSurface);
        });
}

// NavMeshObstacle の切り抜く形 (M82f)。NavSystem が実際に切る形 (NavMakeObstacleSpec) をそのまま描く =
// 回転した Box は外接 AABB になる。ギズモと切り抜きがずれない
void SceneViewWindow::DrawNavObstacleGizmos(World& world)
{
    ForEachWithWorldMatrix<NavMeshObstacleComponent>(
        world, [&](const NavMeshObstacleComponent& obstacle, const XMFLOAT4X4& wm, EntityID) {
            NavObstacleSpec spec;
            if (!NavMakeObstacleSpec(obstacle, wm.m, 0, spec)) {
                return;
            }
            const uint32_t color = obstacle.carve ? gizmo::kNavObstacle : gizmo::kNavObstacleOff;
            if (spec.type == DT_OBSTACLE_BOX) {
                lines_.AddAABB({ spec.v[0], spec.v[1], spec.v[2] }, { spec.v[3], spec.v[4], spec.v[5] }, color);
                return;
            }
            if (spec.type == DT_OBSTACLE_ORIENTED_BOX) {
                XMFLOAT4X4 boxWorld;
                XMStoreFloat4x4(&boxWorld, XMMatrixRotationY(spec.yaw) * XMMatrixTranslation(spec.v[0], spec.v[1], spec.v[2]));
                lines_.AddWireBox(boxWorld, { spec.v[3], spec.v[4], spec.v[5] }, color);
                return;
            }
            const float y0 = spec.v[1];
            const float y1 = spec.v[1] + spec.v[4];
            for (int k = 0; k < gizmo::kNavObstacleSegments; ++k) {
                const float a0 = 6.2831853f * static_cast<float>(k) / static_cast<float>(gizmo::kNavObstacleSegments);
                const float a1 = 6.2831853f * static_cast<float>(k + 1) / static_cast<float>(gizmo::kNavObstacleSegments);
                const XMFLOAT3 p0 = { spec.v[0] + spec.v[3] * std::cos(a0), y0, spec.v[2] + spec.v[3] * std::sin(a0) };
                const XMFLOAT3 p1 = { spec.v[0] + spec.v[3] * std::cos(a1), y0, spec.v[2] + spec.v[3] * std::sin(a1) };
                lines_.AddLine(p0, p1, color);
                lines_.AddLine({ p0.x, y1, p0.z }, { p1.x, y1, p1.z }, color);
                if (k % 4 == 0) {
                    lines_.AddLine(p0, { p0.x, y1, p0.z }, color);
                }
            }
        });
}

// NavMeshModifier の箱 (M82g)。NavSystem が実際に塗る形 (NavMakeModifierSpec) をそのまま描く
void SceneViewWindow::DrawNavModifierGizmos(World& world)
{
    ForEachWithWorldMatrix<NavMeshModifierComponent>(
        world, [&](const NavMeshModifierComponent& modifier, const XMFLOAT4X4& wm, EntityID) {
            NavObstacleSpec spec;
            if (!NavMakeModifierSpec(modifier, wm.m, 0, spec)) {
                return;
            }
            if (spec.type == DT_OBSTACLE_ORIENTED_BOX) {
                XMFLOAT4X4 boxWorld;
                XMStoreFloat4x4(&boxWorld, XMMatrixRotationY(spec.yaw) * XMMatrixTranslation(spec.v[0], spec.v[1], spec.v[2]));
                lines_.AddWireBox(boxWorld, { spec.v[3], spec.v[4], spec.v[5] }, gizmo::kNavModifier);
            } else {
                lines_.AddAABB({ spec.v[0], spec.v[1], spec.v[2] }, { spec.v[3], spec.v[4], spec.v[5] }, gizmo::kNavModifier);
            }
        });
}

// NavMeshLink の入口と出口 (球) と、その間の線・矢印 (M82h)。NavSystem が実際に使う座標 (NavMakeLinkSpec) をそのまま描く =
// 無効な Link (入口と出口が同じ点など) は描かない。矢尻は向き (片方向は出口だけ、双方向は両端)
void SceneViewWindow::DrawNavLinkGizmos(World& world)
{
    ForEachWithWorldMatrix<NavMeshLinkComponent>(
        world, [&](const NavMeshLinkComponent& link, const XMFLOAT4X4& wm, EntityID e) {
            NavLinkSpec spec;
            if (!NavMakeLinkSpec(link, wm.m, e, spec)) {
                return;
            }
            const XMFLOAT3 a = { spec.start[0], spec.start[1], spec.start[2] };
            const XMFLOAT3 b = { spec.end[0], spec.end[1], spec.end[2] };
            lines_.AddWireSphere(a, gizmo::kNavLinkEndRadius, gizmo::kNavLink);
            lines_.AddWireSphere(b, gizmo::kNavLinkEndRadius, gizmo::kNavLink);
            lines_.AddLine(a, b, gizmo::kNavLink);
            const float dx = b.x - a.x;
            const float dz = b.z - a.z;
            const float length = std::sqrt(dx * dx + dz * dz);
            if (length < 1.0e-4f) {
                return;
            }
            const auto arrowAt = [&](const XMFLOAT3& tip, float dirX, float dirZ) {
                const float backX = -dirX * gizmo::kNavLinkArrowLength;
                const float backZ = -dirZ * gizmo::kNavLinkArrowLength;
                const float side = gizmo::kNavLinkArrowLength * gizmo::kNavLinkArrowSpread;
                lines_.AddLine(tip, { tip.x + backX - dirZ * side, tip.y, tip.z + backZ + dirX * side }, gizmo::kNavLink);
                lines_.AddLine(tip, { tip.x + backX + dirZ * side, tip.y, tip.z + backZ - dirX * side }, gizmo::kNavLink);
            };
            arrowAt(b, dx / length, dz / length);
            if (spec.bidirectional != 0) {
                arrowAt(a, -dx / length, -dz / length);
            }
        });
}

// PatrolRoute (M85g)。選択中のルートだけ。点は球、点の間は線、各区間の中ほどに進む向きの矢印。
// Loop は最後の点から最初の点へ戻る線も引き、PingPong は戻る向きの矢印も付ける (Once は戻らない)
void SceneViewWindow::DrawPatrolRouteGizmos(EngineContext& ctx, World& world, const Selection& selection)
{
    for (const uint64_t fid : selection.ids) {
        const GameObject sel = ctx.scene->FindByFileId(fid);
        if (!sel) {
            continue;
        }
        const auto* route = world.GetComponent<PatrolRouteComponent>(sel.Id());
        const auto* wmc = world.GetComponent<WorldMatrixComponent>(sel.Id());
        if (route == nullptr || wmc == nullptr) {
            continue;
        }
        const int count = std::clamp(route->pointCount, 0, kMaxPatrolPoints);
        XMFLOAT3 points[kMaxPatrolPoints];
        for (int i = 0; i < count; ++i) {
            points[i] = PatrolPointLocalToWorld(wmc->value, route->points[i]);
            const bool picked = fid == patrolFileId_ && i == patrolPoint_;
            lines_.AddWireSphere(points[i], picked ? gizmo::kPatrolPointSelectedRadius : gizmo::kPatrolPointRadius,
                                 picked ? gizmo::kPatrolPointSelected : gizmo::kPatrolRoute);
        }
        const auto segment = [&](const XMFLOAT3& from, const XMFLOAT3& to, bool backward) {
            lines_.AddLine(from, to, gizmo::kPatrolRoute);
            const float dx = to.x - from.x;
            const float dz = to.z - from.z;
            const float length = std::sqrt(dx * dx + dz * dz);
            if (length < 1.0e-4f) {
                return; // 真上・真下への線は水平の向きが定まらない
            }
            const auto arrowAt = [&](float t, float dirX, float dirZ) {
                const XMFLOAT3 tip = { from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, from.z + (to.z - from.z) * t };
                const float backX = -dirX * gizmo::kPatrolArrowLength;
                const float backZ = -dirZ * gizmo::kPatrolArrowLength;
                const float side = gizmo::kPatrolArrowLength * gizmo::kPatrolArrowSpread;
                lines_.AddLine(tip, { tip.x + backX - dirZ * side, tip.y, tip.z + backZ + dirX * side }, gizmo::kPatrolRoute);
                lines_.AddLine(tip, { tip.x + backX + dirZ * side, tip.y, tip.z + backZ - dirX * side }, gizmo::kPatrolRoute);
            };
            arrowAt(backward ? 0.65f : 0.6f, dx / length, dz / length);
            if (backward) {
                arrowAt(0.35f, -dx / length, -dz / length);
            }
        };
        const bool pingPong = route->mode == patrolmode::kPingPong;
        for (int i = 0; i + 1 < count; ++i) {
            segment(points[i], points[i + 1], pingPong);
        }
        if (route->mode == patrolmode::kLoop && count >= 3) {
            segment(points[count - 1], points[0], false);
        }
    }
}

// AIPerception の視野と聴覚 (M83)。**選択中の 1 体だけ** (全員に描くと扇形で埋まる)。
// 目と前方は PerceptionSystem と同じ規則 (位置 + (0, eyeHeight, 0)、ワールド行列の +Z。forwardAxis = 1 は +X) で、
// 視野は目の高さの水平面 (forwardAxis = 1 は XY 平面) に描く (上下の視野角も同じ全角だが、平面の扇形で読めれば足りる)
void SceneViewWindow::DrawPerceptionGizmos(EngineContext& ctx, World& world, const Selection& selection)
{
    const GameObject sel = ctx.scene->FindByFileId(selection.primary);
    if (!sel) {
        return;
    }
    const auto* perc = world.GetComponent<AIPerceptionComponent>(sel.Id());
    const auto* wmc = world.GetComponent<WorldMatrixComponent>(sel.Id());
    if (perc == nullptr || wmc == nullptr) {
        return;
    }
    const XMFLOAT4X4& wm = wmc->value;
    const XMFLOAT3 eye = { wm._41, wm._42 + perc->eyeHeight, wm._43 };
    lines_.AddWireSphere(eye, gizmo::kEyeMarkerRadius, gizmo::kSightNear);

    // 前方 (forwardAxis): +Z (3D) は XZ 平面、+X (2D) は XY 平面に描く。
    // 前方の面内成分の角度 (面に直交して向いていたら既定の向きとみなす)
    const bool planar2D = (perc->forwardAxis == perceptionforward::kX);
    float fx = planar2D ? wm._11 : wm._31;
    float fz = planar2D ? wm._12 : wm._33; // 2D は面内の第 2 軸が Y
    const float fl = std::sqrt(fx * fx + fz * fz);
    if (fl < 1.0e-6f) {
        fx = planar2D ? 1.0f : 0.0f;
        fz = planar2D ? 0.0f : 1.0f;
    } else {
        fx /= fl;
        fz /= fl;
    }
    // 3D は +Z = 0・+X = 90 度 (sin が X)。2D は +X = 0・+Y = 90 度 (cos が X)
    const float heading = planar2D ? std::atan2(fz, fx) : std::atan2(fx, fz);
    const float fov = std::clamp(perc->fovDeg, 0.0f, 360.0f) * 0.017453292f;
    const bool fullCircle = perc->fovDeg >= 360.0f;
    const auto pointAt = [&](float radius, float angle) {
        if (planar2D) {
            return XMFLOAT3{ eye.x + std::cos(angle) * radius, eye.y + std::sin(angle) * radius, eye.z };
        }
        return XMFLOAT3{ eye.x + std::sin(angle) * radius, eye.y, eye.z + std::cos(angle) * radius };
    };
    const auto arc = [&](float radius, float from, float span, uint32_t color) {
        const int segments =
            std::max(2, static_cast<int>(std::ceil(gizmo::kPerceptionArcSegments * span / 6.2831853f)));
        for (int k = 0; k < segments; ++k) {
            const float a0 = from + span * static_cast<float>(k) / static_cast<float>(segments);
            const float a1 = from + span * static_cast<float>(k + 1) / static_cast<float>(segments);
            lines_.AddLine(pointAt(radius, a0), pointAt(radius, a1), color);
        }
    };

    if (perc->sightEnabled) {
        const float sightR = std::max(perc->sightRadius, 0.0f);
        const float loseR = std::max(perc->loseSightRadius, sightR);
        if (fullCircle) {
            arc(sightR, 0.0f, 6.2831853f, gizmo::kSightNear);
            if (loseR > sightR) {
                arc(loseR, 0.0f, 6.2831853f, gizmo::kSightLose);
            }
        } else if (fov > 0.0f) {
            const float from = heading - fov * 0.5f;
            arc(sightR, from, fov, gizmo::kSightNear);
            lines_.AddLine(eye, pointAt(sightR, from), gizmo::kSightNear);
            lines_.AddLine(eye, pointAt(sightR, from + fov), gizmo::kSightNear);
            if (loseR > sightR) {
                arc(loseR, from, fov, gizmo::kSightLose);
                lines_.AddLine(pointAt(sightR, from), pointAt(loseR, from), gizmo::kSightLose);
                lines_.AddLine(pointAt(sightR, from + fov), pointAt(loseR, from + fov), gizmo::kSightLose);
            }
        }
        if (perc->autoSuccessRange > 0.0f) {
            arc(perc->autoSuccessRange, 0.0f, 6.2831853f, gizmo::kSightNear);
        }
    }
    // 聞こえる距離。Acoustic モードは壁の回り込みで決まるので、上限としての円を同じ色で描く
    if (perc->hearingEnabled && perc->hearingRange > 0.0f) {
        arc(perc->hearingRange, 0.0f, 6.2831853f, gizmo::kHearing);
    }
}

// 選択中のメッシュの箱 (エンティティの空間 = WorldMatrix を掛ける前)。メッシュが無ければ false。
// スキン付きは今の姿勢の箱 (描画・IK と同じ SampleSkinnedLocals)。バインドポーズの頂点の箱 Mesh::aabbMin/Max は
// パレットを掛ける前の値で、FBX (cm 単位) のスキンではエンティティが恒等・0.01 がパレット側なので 100 倍に見える
static bool SelectedMeshLocalBounds(EngineContext& ctx, World& world, EntityID e, XMFLOAT3& lo, XMFLOAT3& hi)
{
    const auto* mr = world.GetComponent<MeshRendererComponent>(e);
    const Mesh* mesh = mr ? ctx.resources->meshes.Get(mr->mesh) : nullptr;
    if (mesh == nullptr) {
        return false;
    }
    lo = mesh->aabbMin;
    hi = mesh->aabbMax;
    const auto* sm = world.GetComponent<SkinnedMeshComponent>(e);
    const SkinnedModel* model = sm ? ctx.resources->skinnedModels.Get(sm->model) : nullptr;
    if (model != nullptr) {
        std::vector<XMMATRIX> locals;
        SampleSkinnedLocals(*model, *sm, locals);
        SkinnedLocalAabb pose;
        // 求められない (属性の不整合) ときはバインドの箱のまま
        if (ComputeSkinnedPoseAabb(*model, mesh->positions, mesh->skin, locals, pose)) {
            lo = pose.min;
            hi = pose.max;
        }
    }
    return true;
}

// 選択アウトライン (常時最前面)。メッシュがあればその AABB、無ければ単位箱
void SceneViewWindow::DrawSelectionOutline(EngineContext& ctx, World& world, const Selection& selection)
{
    GameObject sel = ctx.scene->FindByFileId(selection.primary);
    if (!sel) {
        return;
    }
    // M111: 板に出ている UI ノードは、板の上の矩形の 4 隅が収まるように (外接円の半径で 3D / 2D 共通)
    if (uiBoardDrawn_ && IsScreenUiNode(world, sel.Id())) {
        XMFLOAT3 corners[4];
        if (uiboard::NodeCornersWorld(world, sel.Id(), uiBoardCanvasW_, uiBoardCanvasH_, uiBoardIn_.worldCtx, nullptr,
                                      corners)) {
            XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
            for (const XMFLOAT3& c : corners) {
                center.x += c.x * 0.25f;
                center.y += c.y * 0.25f;
            }
            float uiRadius = 0.0f;
            for (const XMFLOAT3& c : corners) {
                uiRadius = std::max(uiRadius, std::hypot(c.x - center.x, c.y - center.y));
            }
            uiRadius = std::max(0.5f, uiRadius);
            if (mode2d) {
                camPos_.x = center.x;
                camPos_.y = center.y;
                orthoSize2d_ = std::clamp(uiRadius * 1.2f, kMinOrthoSize2d, kMaxOrthoSize2d);
            } else {
                const float dist = uiRadius / std::sin(XMConvertToRadians(kEditorFovDeg) * 0.5f) + uiRadius;
                XMVECTOR fwd, right, up;
                CamBasis(camPitch_, camYaw_, fwd, right, up);
                XMStoreFloat3(&camPos_, XMVectorSubtract(XMLoadFloat3(&center), XMVectorScale(fwd, dist)));
            }
            return;
        }
    }
    auto* wm = world.GetComponent<WorldMatrixComponent>(sel.Id());
    if (!wm) {
        return;
    }
    XMFLOAT3 lo = { -0.5f, -0.5f, -0.5f };
    XMFLOAT3 hi = { 0.5f, 0.5f, 0.5f };
    SelectedMeshLocalBounds(ctx, world, sel.Id(), lo, hi);
    const XMFLOAT3 center = { (lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f,
                             (lo.z + hi.z) * 0.5f };
    const XMFLOAT3 half = { (hi.x - lo.x) * 0.5f, (hi.y - lo.y) * 0.5f,
                            (hi.z - lo.z) * 0.5f };
    const XMMATRIX boxWorld =
        XMMatrixTranslation(center.x, center.y, center.z) * XMLoadFloat4x4(&wm->value);
    XMFLOAT4X4 bw;
    XMStoreFloat4x4(&bw, boxWorld);
    lines_.AddWireBox(bw, half, gizmo::kSelection, /*onTop*/ true);
}

// AI の変更の強調 (M104m2)。メッシュがあれば AABB のワイヤ箱、無ければ位置に小さい球。輪郭を出すポストプロセスは無いので箱で代用する。
// 深度テストあり (選択アウトラインと違い、手前の物に隠れてよい)。上限を超えた分は省き、数を overlay へ伝える (AI Changes 窓の帯が出す)
void SceneViewWindow::AppendChangeBoxes(EngineContext& ctx, const XMFLOAT4X4& view, const XMFLOAT4X4& proj)
{
    changeBoxesDrawn_ = 0;
    changeBoxesOmitted_ = 0;
    uncertainBoxMarks_.clear();
    if (changeOverlay_ == nullptr || ctx.scene == nullptr) {
        return;
    }
    constexpr float kChangeMarkerRadius = 0.25f;
    std::vector<ChangeBoxCandidate> candidates;
    CollectChangeBoxCandidates(*ctx.scene, *changeOverlay_, view, proj, candidates);
    const ChangeBoxSelection selection = SelectChangeBoxes(std::move(candidates), kMaxChangeWireBoxes);
    World& world = ctx.scene->GetWorld();
    const OverlayPalette& palette = changeOverlay_->Palette();
    for (const ChangeBoxCandidate& c : selection.chosen) {
        const uint32_t rgba = PackOverlayRgba(palette.Get(c.color));
        const auto* worldMatrix = world.GetComponent<WorldMatrixComponent>(c.entity);
        XMFLOAT3 lo = {};
        XMFLOAT3 hi = {};
        if (worldMatrix != nullptr && ctx.resources != nullptr && SelectedMeshLocalBounds(ctx, world, c.entity, lo, hi)) {
            const XMFLOAT3 center = { (lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f };
            const XMFLOAT3 half = { (hi.x - lo.x) * 0.5f, (hi.y - lo.y) * 0.5f, (hi.z - lo.z) * 0.5f };
            XMFLOAT4X4 boxWorld;
            XMStoreFloat4x4(&boxWorld, XMMatrixTranslation(center.x, center.y, center.z) * XMLoadFloat4x4(&worldMatrix->value));
            lines_.AddWireBox(boxWorld, half, rgba);
        } else {
            lines_.AddWireSphere(c.position, kChangeMarkerRadius, rgba);
        }
        ++changeBoxesDrawn_;
        if (c.uncertain) {
            uncertainBoxMarks_.push_back(c.position);
        }
    }
    changeBoxesOmitted_ = selection.omitted;
    changeOverlay_->NoteWireBoxes(changeBoxesDrawn_, changeBoxesOmitted_);
}

// 削除されたエンティティのゴースト (M104r)。Before から合成した行列で、今読み込まれているメッシュの半透明 (無ければワイヤ箱、描画の無いものは位置の球) を積む。
// World・アセットは読むだけ: エンティティを作らず、fileId を採番せず、メッシュを新しく読み込まない
void SceneViewWindow::AppendRemovedGhosts(EngineContext& ctx, const XMFLOAT4X4& view, const XMFLOAT4X4& proj)
{
    drawnGhosts_.clear();
    ghostsOmitted_ = 0;
    ghostsUndrawable_ = 0;
    if (changeOverlay_ == nullptr || ctx.scene == nullptr) {
        return;
    }
    constexpr float kGhostMarkerRadius = 0.25f;
    const XMFLOAT3 kGhostBoxHalf = { 0.5f, 0.5f, 0.5f };
    const MeshAvailable meshAvailable = [&ctx](uint64_t meshAsset) {
        return ctx.resources != nullptr && ctx.resources->meshes.GetDrawable(AssetID{ meshAsset }) != nullptr;
    };
    RemovedGhostScan scan;
    CollectRemovedGhostCandidates(*ctx.scene, *changeOverlay_, view, proj, meshAvailable, scan);
    RemovedGhostSelection selection = SelectRemovedGhosts(std::move(scan.candidates), kMaxRemovedGhosts);
    const uint32_t lineRgba = PackOverlayRgba(changeOverlay_->Palette().Get(OverlayColorId::Removed));
    const uint32_t meshRgba = (lineRgba & 0xFFFFFF00u) | kGhostMeshAlpha;
    for (const RemovedGhostCandidate& c : selection.chosen) {
        const Mesh* mesh = (c.shape == GhostShape::Mesh && ctx.resources != nullptr) ? ctx.resources->meshes.GetDrawable(AssetID{ c.meshAsset }) : nullptr;
        if (mesh != nullptr) {
            ghostMesh_.Add(mesh, c.world, meshRgba);
        } else if (c.shape != GhostShape::Marker) {
            lines_.AddWireBox(c.world, kGhostBoxHalf, lineRgba);
        } else {
            lines_.AddWireSphere(c.position, kGhostMarkerRadius, lineRgba);
        }
    }
    drawnGhosts_ = std::move(selection.chosen);
    ghostsOmitted_ = selection.omitted;
    ghostsUndrawable_ = scan.undrawable;
    std::unordered_map<int64_t, uint32_t> notes;
    for (const RemovedGhostCandidate& c : drawnGhosts_) {
        notes[static_cast<int64_t>(c.fileId)] = c.notes;
    }
    changeOverlay_->NoteGhosts(static_cast<int>(drawnGhosts_.size()), ghostsOmitted_, ghostsUndrawable_, std::move(notes));
}

int SceneViewWindow::UncertainMarkCount() const
{
    int count = static_cast<int>(uncertainBoxMarks_.size());
    for (const RemovedGhostCandidate& c : drawnGhosts_) {
        count += c.uncertain ? 1 : 0;
    }
    return count;
}

uint64_t SceneViewWindow::GhostAt(float mouseX, float mouseY, float width, float height) const
{
    std::vector<GhostPickTarget> targets;
    targets.reserve(drawnGhosts_.size());
    for (const RemovedGhostCandidate& c : drawnGhosts_) {
        targets.push_back({ c.fileId, c.position });
    }
    return HitTestRemovedGhosts(targets, lastView_, lastProj_, width, height, mouseX, mouseY, kGhostPickRadiusPx);
}

// 変更の強調に添える ImGui の印: 帰属が未確認のものに小さい「?」、ゴーストに名前。world → screen の投影だけで、GPU パスは使わない
void SceneViewWindow::DrawChangeMarks(const ImVec2& imgPos, const ImVec2& size)
{
    if (changeOverlay_ == nullptr || (uncertainBoxMarks_.empty() && drawnGhosts_.empty())) {
        return;
    }
    const XMMATRIX viewProj = XMMatrixMultiply(XMLoadFloat4x4(&lastView_), XMLoadFloat4x4(&lastProj_));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const OverlayColor& removed = changeOverlay_->Palette().Get(OverlayColorId::Removed);
    const ImU32 nameColor = ImGui::ColorConvertFloat4ToU32(ImVec4(removed.r, removed.g, removed.b, 1.0f));
    const auto project = [&](const XMFLOAT3& p, ImVec2& out) {
        const XMVECTOR clip = XMVector4Transform(XMVectorSet(p.x, p.y, p.z, 1.0f), viewProj);
        const float w = XMVectorGetW(clip);
        if (w <= 0.01f) {
            return false;
        }
        out = ImVec2(imgPos.x + (XMVectorGetX(clip) / w * 0.5f + 0.5f) * size.x, imgPos.y + (0.5f - XMVectorGetY(clip) / w * 0.5f) * size.y);
        return true;
    };
    const auto drawQuestion = [&](const ImVec2& at) {
        const ImVec2 ts = ImGui::CalcTextSize(ICON_FA_CIRCLE_QUESTION);
        const ImVec2 pos(at.x + 6.0f, at.y - 6.0f - ts.y);
        dl->AddText(ImVec2(pos.x + 1.0f, pos.y + 1.0f), IM_COL32(0, 0, 0, 180), ICON_FA_CIRCLE_QUESTION); // 視認性のための影
        dl->AddText(pos, IM_COL32(0xF0, 0xD0, 0x50, 0xFF), ICON_FA_CIRCLE_QUESTION);
    };
    ImVec2 sp;
    for (const XMFLOAT3& p : uncertainBoxMarks_) {
        if (project(p, sp)) {
            drawQuestion(sp);
        }
    }
    for (const RemovedGhostCandidate& c : drawnGhosts_) {
        if (!project(c.position, sp)) {
            continue;
        }
        if (c.uncertain) {
            drawQuestion(sp);
        }
        if (!c.name.empty()) {
            const ImVec2 ts = ImGui::CalcTextSize(c.name.c_str());
            dl->AddText(ImVec2(sp.x - ts.x * 0.5f + 1.0f, sp.y + 7.0f), IM_COL32(0, 0, 0, 180), c.name.c_str());
            dl->AddText(ImVec2(sp.x - ts.x * 0.5f, sp.y + 6.0f), nameColor, c.name.c_str());
        }
    }
}

void SceneViewWindow::DrawToolbar(EditorSettings& settings)
{
    // ビューポート左上のオーバーレイツールバー (ギズモ操作 / 座標系 / 投影 / カメラ速度)。
    // 面・余白・区切り・トグル ON 色は EditorWidgets の統一規格。サイズは規格側 (フレーム高) から
    // 導出する — 固定高さにするとテーマの余白変更で中身が縦にはみ出す
    const ImVec2 p = ImGui::GetItemRectMin();
    const float panelWidth = ImGui::GetItemRectMax().x - p.x; // ビューポート画像の幅
    ImGui::SetCursorScreenPos(ImVec2(p.x + 8.0f, p.y + 8.0f));
    // M47b: 幅は中身から自動決定する (訳文が長いと固定幅ではボタンが見切れる)。
    // パネルが器より狭いと右端が親にクリップされて操作不能になるので、区切り単位で
    // 折り返して全項目を届く位置に保つ (M47b追補)。
    // 限界 = パネル幅 − 左オフセット 8px − 器の左右 padding 16px
    const int toolbarRows = toolbarFlow_.BeginFrame(panelWidth - 24.0f);
    BeginToolbarOverlay("##sv_toolbar", ToolbarFlow::OverlayHeight(toolbarRows));
    toolbarFlow_.FirstGroup();
    auto opBtn = [&](StrId id, ImGuizmo::OPERATION op) {
        if (ToolbarToggle(Tr(id), gizmoOp_ == op)) {
            gizmoOp_ = op;
        }
        ImGui::SameLine();
    };
    opBtn(StrId::SceneView_Move, ImGuizmo::TRANSLATE);
    opBtn(StrId::SceneView_Rotate, ImGuizmo::ROTATE);
    opBtn(StrId::SceneView_Scale, ImGuizmo::SCALE);
    toolbarFlow_.Separator();
    if (ImGui::Button(Tr(gizmoMode_ == ImGuizmo::LOCAL ? StrId::Tool_SpaceLocal : StrId::Tool_SpaceWorld))) {
        gizmoMode_ = (gizmoMode_ == ImGuizmo::LOCAL) ? ImGuizmo::WORLD : ImGuizmo::LOCAL;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(mode2d); // 2D モードは常に正射影
    ImGui::Checkbox(Tr(StrId::SceneView_Ortho), &orthographic_);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::Checkbox(Tr(StrId::SceneView_Mode2D), &mode2d);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", Tr(StrId::SceneView_Mode2DTip));
    }
    toolbarFlow_.Separator();
    ImGui::Checkbox(Tr(StrId::SceneView_Grid), &showGrid_);
    ImGui::SameLine();
    ImGui::Checkbox(Tr(StrId::SceneView_Gizmos), &showGizmos_);
    ImGui::SameLine();
    ImGui::Checkbox(Tr(StrId::SceneView_Ghosts), &showGhosts_); // M72e
    ImGui::SameLine();
    // M111: UI 板の表示。個人の見え方の好みなので保存する (シーンには書かない)
    if (ImGui::Checkbox(Tr(StrId::SceneView_Ui), &settings.sceneViewShowUi)) {
        settings.Save();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", Tr(StrId::SceneView_UiTip));
    }
    ImGui::SameLine();
    // UI のフォーカス移動の矢印 (Inspector の UISelectable の切替と同じ値)
    if (ImGui::Checkbox(Tr(StrId::SceneView_UiNav), &settings.uiNavVisualize)) {
        settings.Save();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", Tr(StrId::SceneView_UiNavTip));
    }
    ImGui::SameLine();
    // 物理デバッグ可視化 (M59e)。**Play 中しか線は出ない** — 積むのは tick 側なので
    // (編集中は物理が走らず接触も速度も無い)。有効中はトグル色で気付けるようにする
    {
        PhysicsDebugFlags& pd = GetPhysicsDebugFlags();
        const bool anyOn = pd.contacts || pd.velocities || pd.joints || pd.deform;
        if (ToolbarToggle(Tr(StrId::SceneView_PhysDebug), anyOn)) {
            ImGui::OpenPopup("##sv_physdbg_popup");
        }
        // ★popup の描画本体はツールバー末尾 (EndFrame の後) にある — BeginPopup が
        //   開いている間は「最後のアイテム」が popup 側を指し、ToolbarFlow の
        //   グループ幅測定が化けるため。OpenPopup と Begin は同一ウィンドウ内なら
        //   離れていてよい (挙動は不変)
    }
    ImGui::SameLine();
    // 音響デバッグ可視化 (M65b)。物理と全く同じ扱い (Play 中しか線は出ない)
    {
        const AcousticDebugFlags& ad = GetAcousticDebugFlags();
        if (ToolbarToggle(Tr(StrId::SceneView_AcDebug), ad.Any())) {
            ImGui::OpenPopup("##sv_acdbg_popup");
        }
    }
    toolbarFlow_.Separator();
    // 表示モード (M40b): Lit / Unlit / Wireframe。GameView は常に Lit
    auto modeBtn = [&](StrId id, int mode) {
        if (ToolbarToggle(Tr(id), viewMode_ == mode)) {
            viewMode_ = mode;
        }
        ImGui::SameLine();
    };
    modeBtn(StrId::SceneView_Lit, 0);
    modeBtn(StrId::SceneView_Unlit, 1);
    modeBtn(StrId::SceneView_Wire, 2);
    // ルックを表示 (M109)。ルック窓の [Scene ビューにも出す] と同じ設定。Lit 以外では効かない
    if (ToolbarToggle(Tr(StrId::Look_ShowInScene), settings.lookInSceneView, Tr(StrId::Look_ShowInSceneTip))) {
        settings.lookInSceneView = !settings.lookInSceneView;
        settings.Save();
    }
    toolbarFlow_.Separator();
    // カメラ速度 (M27d)。RMB ホールド中のホイールでも変わる (HandleCamera)
    ImGui::SetNextItemWidth(110.0f);
    if (ImGui::SliderFloat("##camspeed", &settings.camMoveSpeed, 0.5f, 60.0f, Tr(StrId::SceneView_CamSpeed),
                           ImGuiSliderFlags_Logarithmic)) {
        camSpeedDirty_ = true; // 永続化は操作終了時 (HandleCamera 側の Save に相乗り)
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        camSpeedDirty_ = false;
        settings.Save();
    }
    toolbarFlow_.Separator();
    // 視錐台ワイヤの表示上の打ち切り距離。既定 farZ=1000 のカメラを素直に描くと
    // 視錐台が画面を埋めるので、ここで「どこまで描くか」を手元で決められるようにする。
    // ★シーンにも設定ファイルにも保存しない — 地形ブラシと同じで「いまの見え方」であって
    //   カメラの属性ではない (保存すると別プロジェクトへ持ち出したときに意味が変わる)
    ImGui::SetNextItemWidth(120.0f);
    ImGui::SliderFloat("##frustumfar", &frustumFar_, 2.0f, 500.0f,
                       Tr(StrId::SceneView_FrustumFar), ImGuiSliderFlags_Logarithmic);
    toolbarFlow_.Separator();
    // 地形ブラシ (M58f)。on の間はピッキングもギズモも止まる = 「別のツール」なので
    // mode 系のトグル色 (PlayAccent) で見せる
    if (ToolbarToggle(Tr(StrId::Terrain_Brush), terrainBrush_, nullptr, /*mode=*/true)) {
        terrainBrush_ = !terrainBrush_;
        terrainStroking_ = false;
    }
    toolbarFlow_.EndFrame();
    // 物理デバッグ popup の本体 (トグル側のコメント参照 — 幅測定の外に置く)
    {
        PhysicsDebugFlags& pd = GetPhysicsDebugFlags();
        if (ImGui::BeginPopup("##sv_physdbg_popup")) {
            ImGui::Checkbox(Tr(StrId::SceneView_PhysContact), &pd.contacts);
            ImGui::Checkbox(Tr(StrId::SceneView_PhysImpulse), &pd.impulses);
            ImGui::Checkbox(Tr(StrId::SceneView_PhysVel), &pd.velocities);
            ImGui::Checkbox(Tr(StrId::SceneView_PhysJoint), &pd.joints); // M60a
            ImGui::Checkbox(Tr(StrId::SceneView_PhysDeform), &pd.deform); // M60'c
            ImGui::EndPopup();
        }
    }
    // 音響デバッグ popup の本体 (M65b。物理と同じ理由でツールバーの幅測定の外)
    {
        AcousticDebugFlags& ad = GetAcousticDebugFlags();
        if (ImGui::BeginPopup("##sv_acdbg_popup")) {
            ImGui::Checkbox(Tr(StrId::SceneView_AcFrontier), &ad.frontier);
            ImGui::Checkbox(Tr(StrId::SceneView_AcOccupancy), &ad.occupancy);
            ImGui::Checkbox(Tr(StrId::SceneView_AcOrigin), &ad.waveOrigin);
            ImGui::Checkbox(Tr(StrId::SceneView_AcListener), &ad.listener);
            ImGui::Checkbox(Tr(StrId::SceneView_AcBounds), &ad.bounds); // M65h
            ImGui::EndPopup();
        }
    }
    EndToolbarOverlay();
}

void SceneViewWindow::DrawLookBadge()
{
    // 試しを出しているときだけ。Lit 以外は描画へ渡さないので出さない。drawlist のみ (直前のアイテム矩形を汚さない)
    if (look_ == nullptr || !look_->isTrial || viewMode_ != 0) {
        return;
    }
    float top = ImGui::GetItemRectMax().y + 6.0f;
    if (GetCameraPilot().Active()) {
        // 操縦バナー (DrawPilotBanner) の高さぶん下げる
        top += ImGui::GetFrameHeight() + ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y + 12.0f + 6.0f;
    }
    const char* label = Tr(StrId::Look_TrialBadge);
    const ImVec2 textSize = ImGui::CalcTextSize(label);
    const ImVec2 pad(8.0f, 3.0f);
    const ImVec2 p0(ImGui::GetItemRectMin().x, top);
    const ImVec2 p1(p0.x + textSize.x + pad.x * 2.0f, p0.y + textSize.y + pad.y * 2.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec4 face = themeColor::Warning;
    face.w = 0.85f;
    dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(face), 4.0f);
    dl->AddText(ImVec2(p0.x + pad.x, p0.y + pad.y), ImGui::ColorConvertFloat4ToU32(themeColor::BgApp), label);
}

void SceneViewWindow::DrawPilotBanner()
{
    CameraPilotState& pilot = GetCameraPilot();
    if (!pilot.Active()) {
        return;
    }
    // ツールバー (直前に描いた子ウィンドウ) の真下に貼る。★「今どのカメラを動かして
    // いるのか」と「どうやって抜けるのか」が画面に出ていないと、操縦中なのに気づかず
    // ギズモのつもりでカメラを飛ばす事故になる
    const ImVec2 tl = ImGui::GetItemRectMin();
    const float top = ImGui::GetItemRectMax().y;
    ImGui::SetCursorScreenPos(ImVec2(tl.x, top + 6.0f));
    // 器はツールバーと同じ統一オーバーレイ。「別モード」なので PlayAccent を面へ混ぜる
    const float h = ImGui::GetFrameHeight() + ImGui::GetTextLineHeightWithSpacing()
        + ImGui::GetStyle().ItemSpacing.y + 12.0f;
    BeginToolbarOverlay("##sv_pilot", h, &themeColor::PlayAccent);
    ImGui::AlignTextToFramePadding(); // 隣がボタンの行 — 文字だけ上に浮かないように
    ImGui::Text(Tr(StrId::SceneView_PilotOn),
                previewLabel_.empty() ? "?" : previewLabel_.c_str());
    ImGui::SameLine();
    if (ImGui::Button(Tr(StrId::SceneView_PilotStop))) {
        pilot.Stop();
    }
    ImGui::TextUnformatted(Tr(StrId::SceneView_PilotKeys));
    EndToolbarOverlay();
}

void SceneViewWindow::DrawCameraPreview(const ImVec2& imgPos, const ImVec2& size)
{
    if (!previewValid_ || !previewRt_.IsValid()) {
        return;
    }
    // ★ImGui のアイテムを作らず drawlist だけで描く — ツールバー/地形パネルが
    //   「直前のアイテム矩形」で位置を決めているので、ここで矩形を動かすと全部ずれる
    const float w = 256.0f;
    const float h = w * static_cast<float>(kCamPreviewH) / static_cast<float>(kCamPreviewW);
    const float pad = 12.0f;
    const float titleH = ImGui::GetTextLineHeight() + 4.0f;
    if (size.x < w + pad * 2.0f || size.y < h + titleH + pad * 2.0f) {
        return; // ビューが小さすぎる — 出すと本編を覆ってしまう
    }
    const ImVec2 tl(imgPos.x + size.x - w - pad, imgPos.y + size.y - h - pad);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(tl.x - 4.0f, tl.y - titleH - 2.0f),
                      ImVec2(tl.x + w + 4.0f, tl.y + h + 4.0f), IM_COL32(26, 28, 33, 220), 4.0f);
    dl->AddImage(reinterpret_cast<ImTextureID>(previewRt_.SRV()), tl, ImVec2(tl.x + w, tl.y + h));
    dl->AddRect(tl, ImVec2(tl.x + w, tl.y + h), IM_COL32(0x40, 0xC0, 0xF0, 0xFF));
    const std::string title = previewLabel_.empty()
        ? std::string(Tr(StrId::SceneView_CamPreview))
        : std::string(Tr(StrId::SceneView_CamPreview)) + " - " + previewLabel_;
    dl->AddText(ImVec2(tl.x, tl.y - titleH), IM_COL32(0xD8, 0xE0, 0xE8, 0xFF), title.c_str());
}

void SceneViewWindow::DrawBehaviorTreeLabels(EngineContext& ctx, World& world, float rectX, float rectY, float rectW, float rectH)
{
    if (ctx.behaviorTree == nullptr) {
        return;
    }
    const XMMATRIX vp = XMMatrixMultiply(XMLoadFloat4x4(&lastView_), XMLoadFloat4x4(&lastProj_));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ComponentTypeId req[] = { BehaviorTreeComponent::sTypeId, WorldMatrixComponent::sTypeId };
    world.ForEachArchetype(req, [&](Archetype& arch) {
        const int bi = arch.FindTypeIndex(BehaviorTreeComponent::sTypeId);
        const int wi = arch.FindTypeIndex(WorldMatrixComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const auto* comp = static_cast<const BehaviorTreeComponent*>(arch.GetPtr(bi, row));
            if (!comp->drawDebug || comp->activeNodeId < 0) {
                continue;
            }
            const BtInstance* inst = ctx.behaviorTree->FindInstance(arch.EntityAt(row));
            const int nodeIndex = inst != nullptr && inst->tree ? inst->tree->FindNode(comp->activeNodeId) : -1;
            if (nodeIndex < 0) {
                continue;
            }
            const XMFLOAT4X4& wm = static_cast<const WorldMatrixComponent*>(arch.GetPtr(wi, row))->value;
            const XMVECTOR clip = XMVector4Transform(XMVectorSet(wm._41, wm._42 + gizmo::kBtLabelHeight, wm._43, 1.0f), vp);
            const float w = XMVectorGetW(clip);
            if (w <= 0.01f) {
                continue; // カメラ後方
            }
            const ImVec2 sp(rectX + (XMVectorGetX(clip) / w * 0.5f + 0.5f) * rectW, rectY + (0.5f - XMVectorGetY(clip) / w * 0.5f) * rectH);
            const char* name = BtDisplayName(BtNodeTypeOf(inst->tree->nodes[static_cast<size_t>(nodeIndex)].kind).name);
            const ImVec2 size = ImGui::CalcTextSize(name);
            const ImVec2 pos(sp.x - size.x * 0.5f, sp.y - size.y);
            dl->AddRectFilled(ImVec2(pos.x - 3.0f, pos.y - 1.0f), ImVec2(pos.x + size.x + 3.0f, pos.y + size.y + 1.0f), IM_COL32(20, 24, 28, 190), 3.0f);
            dl->AddText(pos, IM_COL32(0x60, 0xFF, 0x80, 0xFF), name);
        }
    });
}

bool SceneViewWindow::HandlePatrolRoute(EngineContext& ctx, Selection& selection, UndoStack& undo, const EditorSettings& settings,
                                        float rectX, float rectY, float rectW, float rectH, bool& clickConsumed)
{
    clickConsumed = false;
    World& world = ctx.scene->GetWorld();
    const auto closeRecord = [&] {
        if (gizmoActive_) {
            undo.CaptureAfter(*ctx.scene, gizmoFileId_);
            undo.EndRecord(selection);
            gizmoActive_ = false;
            gizmoFileId_ = 0;
            gizmoBlockedUntilRelease_ = true;
        }
    };
    const GameObject sel = selection.ids.size() == 1 && showGizmos_ && rt_.IsValid() ? ctx.scene->FindByFileId(selection.primary) : GameObject{};
    PatrolRouteComponent* route = sel ? world.GetComponent<PatrolRouteComponent>(sel.Id()) : nullptr;
    const WorldMatrixComponent* wm = sel ? world.GetComponent<WorldMatrixComponent>(sel.Id()) : nullptr;
    const int count = route != nullptr ? std::clamp(route->pointCount, 0, kMaxPatrolPoints) : 0;
    if (route == nullptr || wm == nullptr || count == 0) {
        patrolPoint_ = -1;
        if (gizmoPatrol_) {
            closeRecord();
        }
        return false;
    }
    if (patrolFileId_ != selection.primary) {
        patrolFileId_ = selection.primary;
        patrolPoint_ = -1;
    }
    if (patrolPoint_ >= count) {
        patrolPoint_ = -1; // Inspector で点が減った
    }

    // 番号と、クリックに最も近い点
    const ImGuiIO& io = ImGui::GetIO();
    const XMMATRIX vp = XMMatrixMultiply(XMLoadFloat4x4(&lastView_), XMLoadFloat4x4(&lastProj_));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    int nearest = -1;
    float nearestDist2 = gizmo::kPatrolPickRadiusPx * gizmo::kPatrolPickRadiusPx;
    for (int i = 0; i < count; ++i) {
        const XMFLOAT3 at = PatrolPointLocalToWorld(wm->value, route->points[i]);
        const XMVECTOR clip = XMVector4Transform(XMVectorSet(at.x, at.y, at.z, 1.0f), vp);
        const float w = XMVectorGetW(clip);
        if (w <= 0.01f) {
            continue; // カメラ後方
        }
        const ImVec2 sp(rectX + (XMVectorGetX(clip) / w * 0.5f + 0.5f) * rectW, rectY + (0.5f - XMVectorGetY(clip) / w * 0.5f) * rectH);
        char label[16];
        std::snprintf(label, sizeof(label), "%d", i);
        const ImVec2 labelPos(sp.x + 8.0f, sp.y - 20.0f);
        dl->AddText(ImVec2(labelPos.x + 1.0f, labelPos.y + 1.0f), IM_COL32(0, 0, 0, 200), label);
        dl->AddText(labelPos, i == patrolPoint_ ? IM_COL32(0xFF, 0xFF, 0x60, 0xFF) : IM_COL32(0xF0, 0xA0, 0x30, 0xFF), label);
        const float dx = io.MousePos.x - sp.x;
        const float dy = io.MousePos.y - sp.y;
        if (dx * dx + dy * dy < nearestDist2) {
            nearestDist2 = dx * dx + dy * dy;
            nearest = i;
        }
    }
    // 変形ギズモの上でも点が優先 (最初の点がエンティティの原点と重なりがちで、先に ImGuizmo の判定を見ると掴めない)
    if (nearest >= 0 && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGuizmo::IsUsing() && !io.KeyAlt
        && !terrainBrush_) {
        closeRecord();
        patrolPoint_ = nearest;
        clickConsumed = true;
    }
    if (patrolPoint_ >= 0 && ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        closeRecord();
        patrolPoint_ = -1;
    }
    if (patrolPoint_ < 0) {
        if (gizmoPatrol_) {
            closeRecord();
        }
        return false;
    }

    // 選んだ点を ImGuizmo の移動ギズモで動かす。ドラッグ開始で before、終了で after = 1 ドラッグ 1 Undo (DrawGizmo と同じ流儀)
    if (gizmoActive_ && !gizmoPatrol_) {
        closeRecord();
    }
    ImGuizmo::SetOrthographic(ViewIsOrtho());
    ImGuizmo::SetDrawlist();
    ImGuizmo::SetRect(rectX, rectY, rectW, rectH);
    const XMFLOAT3 pointWorld = PatrolPointLocalToWorld(wm->value, route->points[patrolPoint_]);
    XMFLOAT4X4 gizmoMatrix;
    XMStoreFloat4x4(&gizmoMatrix, XMMatrixTranslation(pointWorld.x, pointWorld.y, pointWorld.z));
    const bool snap = io.KeyCtrl;
    const float snapValues[3] = { settings.snapTranslate, settings.snapTranslate, settings.snapTranslate };
    const bool used = ImGuizmo::Manipulate(&lastView_.m[0][0], &lastProj_.m[0][0], ImGuizmo::TRANSLATE, ImGuizmo::WORLD,
                                           &gizmoMatrix.m[0][0], nullptr, snap ? snapValues : nullptr);
    const bool using_ = ImGuizmo::IsUsing();
    if (!ImGui::IsMouseDown(0)) {
        gizmoBlockedUntilRelease_ = false;
    }
    if (using_ && !gizmoActive_ && !gizmoBlockedUntilRelease_) {
        gizmoActive_ = true;
        gizmoFileId_ = selection.primary;
        gizmoCollider_ = false;
        gizmoPatrol_ = true;
        undo.BeginRecord("Patrol Point Gizmo", selection);
        undo.CaptureBefore(*ctx.scene, selection.primary);
    }
    if (used && gizmoActive_) {
        XMFLOAT3 local = {};
        if (PatrolPointWorldToLocal(wm->value, { gizmoMatrix._41, gizmoMatrix._42, gizmoMatrix._43 }, local)) {
            route->points[patrolPoint_] = local;
        }
    }
    if (!using_ && gizmoActive_) {
        gizmoActive_ = false;
        undo.CaptureAfter(*ctx.scene, gizmoFileId_);
        undo.EndRecord(selection);
        gizmoFileId_ = 0;
    }
    ImGui::GetWindowDrawList()->AddText(ImVec2(rectX + 12, rectY + rectH - 28), IM_COL32(0xFF, 0xFF, 0x60, 0xFF),
                                        Tr(StrId::SceneView_EditingPatrolPoint));
    return true;
}

// ---- 点列ハンドル編集の共通部 (HandleShape2DEdit / HandleLine2DEdit / HandleSpriteShape2DEdit) ----

// 点 (持ち主のローカル XY) → 画面。カメラ後方は false
bool SceneViewWindow::PointToScreen(const PointHandleFrame& f, const XMFLOAT2& p, ImVec2& out) const
{
    const XMMATRIX vp = XMMatrixMultiply(XMLoadFloat4x4(&lastView_), XMLoadFloat4x4(&lastProj_));
    const XMVECTOR world4 = XMVector3Transform(XMVectorSet(p.x, p.y, 0.0f, 1.0f), XMLoadFloat4x4(f.world));
    const XMVECTOR clip = XMVector4Transform(XMVectorSetW(world4, 1.0f), vp);
    const float w = XMVectorGetW(clip);
    if (w <= 0.01f) {
        return false;
    }
    out = ImVec2(f.rectX + (XMVectorGetX(clip) / w * 0.5f + 0.5f) * f.rectW,
                 f.rectY + (0.5f - XMVectorGetY(clip) / w * 0.5f) * f.rectH);
    return true;
}

// マウスのレイを持ち主の XY 平面 (原点を通り、ローカル Z 軸が法線) と交差させ、ローカル座標へ戻す
bool SceneViewWindow::MouseToLocal(const PointHandleFrame& f, XMFLOAT2& out) const
{
    const XMFLOAT4X4& wm = *f.world;
    XMFLOAT3 ro;
    XMFLOAT3 rd;
    if (!MouseRay(ImVec2(f.rectX, f.rectY), ImVec2(f.rectW, f.rectH), ro, rd)) {
        return false;
    }
    const XMVECTOR planeOrigin = XMVectorSet(wm._41, wm._42, wm._43, 0.0f);
    const XMVECTOR planeNormal = XMVector3Normalize(XMVectorSet(wm._31, wm._32, wm._33, 0.0f));
    const XMVECTOR dirV = XMLoadFloat3(&rd);
    const float denom = XMVectorGetX(XMVector3Dot(planeNormal, dirV));
    constexpr float kParallelEpsilon = 1e-6f;
    if (std::fabs(denom) < kParallelEpsilon) {
        return false;
    }
    const XMVECTOR originV = XMLoadFloat3(&ro);
    const float t = XMVectorGetX(XMVector3Dot(planeNormal, XMVectorSubtract(planeOrigin, originV))) / denom;
    const XMVECTOR hit = XMVectorAdd(originV, XMVectorScale(dirV, t));
    XMVECTOR det;
    const XMMATRIX inv = XMMatrixInverse(&det, XMLoadFloat4x4(&wm));
    if (XMVectorGetX(det) == 0.0f) {
        return false;
    }
    XMFLOAT3 local;
    XMStoreFloat3(&local, XMVector3TransformCoord(hit, inv));
    out = { local.x, local.y };
    return true;
}

// 点の四角いハンドルと番号を描き、マウスに最も近い点 (ピック半径内) を scan.nearest に求める。選んでいる点は黄
void SceneViewWindow::ScanPointHandles(const PointHandleFrame& f, const XMFLOAT2* pts, int count, int chosen,
                                       ImU32 normalColor, PointHandleScan& scan) const
{
    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    scan.nearest = -1;
    scan.screen.assign(static_cast<size_t>(count), ImVec2());
    scan.visible.assign(static_cast<size_t>(count), 0);
    float nearestDist2 = gizmo::kShape2DPickRadiusPx * gizmo::kShape2DPickRadiusPx;
    for (int i = 0; i < count; ++i) {
        const size_t ui = static_cast<size_t>(i);
        scan.visible[ui] = PointToScreen(f, pts[ui], scan.screen[ui]) ? 1 : 0;
        if (!scan.visible[ui]) {
            continue;
        }
        const ImVec2 sp = scan.screen[ui];
        const ImU32 color = (i == chosen) ? IM_COL32(0xFF, 0xFF, 0x60, 0xFF) : normalColor;
        dl->AddRectFilled(ImVec2(sp.x - gizmo::kShape2DHandleHalfPx, sp.y - gizmo::kShape2DHandleHalfPx),
                          ImVec2(sp.x + gizmo::kShape2DHandleHalfPx, sp.y + gizmo::kShape2DHandleHalfPx), color);
        char label[16];
        std::snprintf(label, sizeof(label), "%d", i);
        dl->AddText(ImVec2(sp.x + 7.0f, sp.y - 18.0f), color, label);
        const float dx = io.MousePos.x - sp.x;
        const float dy = io.MousePos.y - sp.y;
        if (dx * dx + dy * dy < nearestDist2) {
            nearestDist2 = dx * dx + dy * dy;
            scan.nearest = i;
        }
    }
}

// マウスに最も近い辺 (添字 i = 点 i から点 i + 1 へ。segments 本、末尾は先頭へ戻る) をピック半径内で探す。無ければ -1
int SceneViewWindow::PickSegmentUnderMouse(const PointHandleScan& scan, int count, int segments) const
{
    const ImGuiIO& io = ImGui::GetIO();
    int bestSegment = -1;
    float bestDist2 = gizmo::kShape2DPickRadiusPx * gizmo::kShape2DPickRadiusPx;
    for (int i = 0; i < segments; ++i) {
        const size_t a = static_cast<size_t>(i);
        const size_t b = (a + 1) % static_cast<size_t>(count);
        if (!scan.visible[a] || !scan.visible[b]) {
            continue;
        }
        const float ex = scan.screen[b].x - scan.screen[a].x;
        const float ey = scan.screen[b].y - scan.screen[a].y;
        const float len2 = ex * ex + ey * ey;
        float u = len2 > 0.0f
            ? ((io.MousePos.x - scan.screen[a].x) * ex + (io.MousePos.y - scan.screen[a].y) * ey) / len2
            : 0.0f;
        u = std::clamp(u, 0.0f, 1.0f);
        const float px = scan.screen[a].x + ex * u - io.MousePos.x;
        const float py = scan.screen[a].y + ey * u - io.MousePos.y;
        if (px * px + py * py < bestDist2) {
            bestDist2 = px * px + py * py;
            bestSegment = i;
        }
    }
    return bestSegment;
}

// ドラッグ中の Undo 記録を閉じる (選択が変わった / Esc / 離した / 対象を失った)
void SceneViewWindow::ClosePointListDrag(EngineContext& ctx, Selection& selection, UndoStack& undo,
                                         PointListEditState& st)
{
    if (st.dragging) {
        undo.CaptureAfter(*ctx.scene, st.fileId);
        undo.EndRecord(selection);
        st.dragging = false;
    }
}

// コンポーネントのフィールドへ直接書く点リスト (Line2D / SpriteShape2D) の点編集。点を選ぶまでは false
// (変形ギズモのまま)、選んでいる間は true。ドラッグ 1 回 = 追加 1 回 = 削除 1 回 = 1 Undo
bool SceneViewWindow::EditPointList(EngineContext& ctx, Selection& selection, UndoStack& undo,
                                    const EditorSettings& settings, const PointHandleFrame& frame,
                                    const PointListTarget& target, PointListEditState& st,
                                    const PointListEditLabels& labels, bool& clickConsumed)
{
    if (st.fileId != selection.primary) {
        ClosePointListDrag(ctx, selection, undo, st);
        st.fileId = selection.primary;
        st.point = -1;
    }
    const int count = std::clamp(*target.pointCount, 0, target.maxCount);
    if (st.point >= count) {
        st.point = -1; // Inspector で点が減った
    }
    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // 点のハンドルと、クリックに最も近い点
    PointHandleScan scan;
    ScanPointHandles(frame, target.points, count, st.point, IM_COL32(0xFF, 0xFF, 0xFF, 0xFF), scan);
    const int nearestPoint = scan.nearest;

    const bool hovered = ImGui::IsWindowHovered();
    const bool canClick = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt && !ImGuizmo::IsUsing()
        && !terrainBrush_ && !st.dragging;
    if (canClick && nearestPoint >= 0) {
        // 点を選んでドラッグ開始。変形ギズモの上でも点が優先 (HandlePatrolRoute と同じ)
        st.point = nearestPoint;
        st.dragging = true;
        undo.BeginRecord(labels.edit, selection);
        undo.CaptureBefore(*ctx.scene, selection.primary);
        clickConsumed = true;
    } else if (canClick && st.point >= 0 && count < target.maxCount) {
        // 点を選んでいる間だけ、辺のクリックでその辺に点を足す (選んでいないときの辺クリックは他の選択に譲る)
        const int segments = (target.closedLoop && count >= 3) ? count : count - 1;
        const int bestSegment = PickSegmentUnderMouse(scan, count, segments);
        XMFLOAT2 at = {};
        if (bestSegment >= 0 && MouseToLocal(frame, at)) {
            undo.Record(labels.add, *ctx.scene, selection, selection.primary, UndoStack::StructuralChanges::None, [&] {
                for (int i = *target.pointCount; i > bestSegment + 1; --i) {
                    target.points[i] = target.points[i - 1];
                }
                target.points[bestSegment + 1] = at;
                ++*target.pointCount;
            });
            st.point = bestSegment + 1;
            clickConsumed = true;
        }
    }
    if (st.dragging) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            XMFLOAT2 at = {};
            if (st.point >= 0 && MouseToLocal(frame, at)) {
                if (io.KeyCtrl && settings.snapTranslate > 0.0f) {
                    at.x = std::round(at.x / settings.snapTranslate) * settings.snapTranslate;
                    at.y = std::round(at.y / settings.snapTranslate) * settings.snapTranslate;
                }
                target.points[st.point] = at;
            }
            clickConsumed = true;
        } else {
            ClosePointListDrag(ctx, selection, undo, st);
        }
    }
    if (hovered && st.point >= 0 && !st.dragging && ImGui::IsKeyPressed(ImGuiKey_Delete, false)
        && count > target.minCount) {
        const int removed = st.point;
        undo.Record(labels.remove, *ctx.scene, selection, selection.primary, UndoStack::StructuralChanges::None, [&] {
            for (int i = removed; i + 1 < *target.pointCount; ++i) {
                target.points[i] = target.points[i + 1];
            }
            --*target.pointCount;
        });
        st.point = -1;
    }
    if (st.point >= 0 && ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ClosePointListDrag(ctx, selection, undo, st);
        st.point = -1;
    }
    if (st.point < 0) {
        return false;
    }
    dl->AddText(ImVec2(frame.rectX + 12, frame.rectY + frame.rectH - 28), IM_COL32(0xFF, 0xFF, 0xFF, 0xFF), labels.banner);
    return true;
}

bool SceneViewWindow::HandleShape2DEdit(EngineContext& ctx, Selection& selection, const EditorSettings& settings,
                                        float rectX, float rectY, float rectW, float rectH, bool& clickConsumed)
{
    clickConsumed = false;
    World& world = ctx.scene->GetWorld();
    ShapeLibrary2D* lib = shape2d::Library();
    const bool requested = selection.colliderEditFileId != 0 && selection.colliderEditFileId == selection.primary
        && selection.ids.size() == 1 && showGizmos_;
    const GameObject sel = requested ? ctx.scene->FindByFileId(selection.primary) : GameObject{};
    const ColliderComponent* col = sel ? world.GetComponent<ColliderComponent>(sel.Id()) : nullptr;
    const WorldMatrixComponent* wmc = sel ? world.GetComponent<WorldMatrixComponent>(sel.Id()) : nullptr;
    const bool is2DShape = col != nullptr
        && (col->shape == collidershape::kPolygon2D || col->shape == collidershape::kEdge2D);
    const Shape2D* shape = (lib != nullptr && is2DShape) ? lib->Get(col->meshAsset.value) : nullptr;
    if (shape == nullptr || wmc == nullptr) {
        shape2dPoint_ = -1;
        shape2dDragging_ = false;
        return false;
    }
    if (shape2dFileId_ != selection.primary) {
        shape2dFileId_ = selection.primary;
        shape2dPoint_ = -1;
        shape2dDragging_ = false;
    }
    const size_t minPoints = (col->shape == collidershape::kPolygon2D) ? 3 : 2;
    const XMFLOAT4X4& wm = wmc->value;
    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // 作業中の点列 (ドラッグ中は作業用、それ以外はアセットそのもの)
    const std::vector<XMFLOAT2>& pts = shape2dDragging_ ? shape2dDragPoints_ : shape->points;
    const int count = static_cast<int>(pts.size());
    if (shape2dPoint_ >= count) {
        shape2dPoint_ = -1;
    }

    const PointHandleFrame frame{ &wm, rectX, rectY, rectW, rectH };
    // 編集結果をアセットへ。save=false はライブラリの項目だけ差し替え (ドラッグ中の見た目)、true はファイルまで書く
    auto commit = [&](const std::vector<XMFLOAT2>& newPoints, bool save) {
        Shape2D work = *shape;
        work.points = newPoints;
        if (save) {
            SaveShape2D(work.path, work);
        } else {
            ShapeLibrary2D::Sanitize(work);
            lib->Register(work.path, work);
        }
    };

    // 点のハンドルと番号、クリック対象の判定
    PointHandleScan scan;
    ScanPointHandles(frame, pts.data(), count, shape2dPoint_, IM_COL32(0x40, 0xE0, 0x60, 0xFF), scan);
    const int nearestPoint = scan.nearest;

    const bool hovered = ImGui::IsWindowHovered();
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt && !shape2dDragging_) {
        if (nearestPoint >= 0) {
            shape2dPoint_ = nearestPoint;
            shape2dDragging_ = true;
            shape2dDragPoints_ = shape->points;
            clickConsumed = true;
        } else {
            // 辺をクリックしたら、その辺に点を足す (点の判定が先なので、重なる点は点が勝つ)
            const int segments = (col->shape == collidershape::kPolygon2D)
                ? (count >= 3 ? count : count - 1)
                : shape->SegmentCount();
            const int bestSegment = PickSegmentUnderMouse(scan, count, segments);
            XMFLOAT2 at = {};
            if (bestSegment >= 0 && static_cast<size_t>(count) < kMaxShape2DPoints && MouseToLocal(frame, at)) {
                std::vector<XMFLOAT2> next = shape->points;
                next.insert(next.begin() + bestSegment + 1, at);
                commit(next, true);
                shape2dPoint_ = bestSegment + 1;
                clickConsumed = true;
            }
        }
    }
    if (shape2dDragging_) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            XMFLOAT2 at = {};
            if (shape2dPoint_ >= 0 && MouseToLocal(frame, at)) {
                if (io.KeyCtrl && settings.snapTranslate > 0.0f) {
                    at.x = std::round(at.x / settings.snapTranslate) * settings.snapTranslate;
                    at.y = std::round(at.y / settings.snapTranslate) * settings.snapTranslate;
                }
                shape2dDragPoints_[static_cast<size_t>(shape2dPoint_)] = at;
                commit(shape2dDragPoints_, false);
            }
            clickConsumed = true;
        } else {
            commit(shape2dDragPoints_, true); // 離したら 1 回だけ保存
            shape2dDragging_ = false;
        }
    }
    if (hovered && shape2dPoint_ >= 0 && !shape2dDragging_ && ImGui::IsKeyPressed(ImGuiKey_Delete, false)
        && static_cast<size_t>(count) > minPoints) {
        std::vector<XMFLOAT2> next = shape->points;
        next.erase(next.begin() + shape2dPoint_);
        shape2dPoint_ = -1;
        commit(next, true);
    }
    if (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        selection.colliderEditFileId = 0;
        shape2dPoint_ = -1;
        shape2dDragging_ = false;
        return false;
    }
    dl->AddText(ImVec2(rectX + 12, rectY + rectH - 28), IM_COL32(0x60, 0xE0, 0x80, 0xFF),
                Tr(StrId::SceneView_EditingShape2D));
    return true;
}

bool SceneViewWindow::HandleLine2DEdit(EngineContext& ctx, Selection& selection, UndoStack& undo,
                                       const EditorSettings& settings, float rectX, float rectY, float rectW,
                                       float rectH, bool& clickConsumed)
{
    clickConsumed = false;
    World& world = ctx.scene->GetWorld();
    const GameObject sel = (selection.ids.size() == 1 && showGizmos_ && rt_.IsValid())
        ? ctx.scene->FindByFileId(selection.primary)
        : GameObject{};
    Line2DComponent* ln = sel ? world.GetComponent<Line2DComponent>(sel.Id()) : nullptr;
    const WorldMatrixComponent* wmc = sel ? world.GetComponent<WorldMatrixComponent>(sel.Id()) : nullptr;
    if (ln == nullptr || wmc == nullptr || ln->pointCount <= 0) {
        ClosePointListDrag(ctx, selection, undo, line2dEdit_);
        line2dEdit_.point = -1;
        return false;
    }
    const PointHandleFrame frame{ &wmc->value, rectX, rectY, rectW, rectH };
    PointListTarget target;
    target.points = ln->points;
    target.pointCount = &ln->pointCount;
    target.maxCount = kLine2DMaxPoints;
    target.minCount = 2; // 2 点を下回る削除はしない (線が消えて選び直せなくなる)
    target.closedLoop = ln->loop || ln->fill;
    const PointListEditLabels labels{ "Edit Line 2D Point", "Add Line 2D Point", "Delete Line 2D Point",
                                      Tr(StrId::SceneView_EditingLine2D) };
    return EditPointList(ctx, selection, undo, settings, frame, target, line2dEdit_, labels, clickConsumed);
}

// 選択中の SpriteShape2D の点編集。Line2D と同じ点リストの扱い (コンポーネントへ直接書く + UndoStack)
bool SceneViewWindow::HandleSpriteShape2DEdit(EngineContext& ctx, Selection& selection, UndoStack& undo,
                                              const EditorSettings& settings, float rectX, float rectY, float rectW,
                                              float rectH, bool& clickConsumed)
{
    clickConsumed = false;
    World& world = ctx.scene->GetWorld();
    const GameObject sel = (selection.ids.size() == 1 && showGizmos_ && rt_.IsValid())
        ? ctx.scene->FindByFileId(selection.primary)
        : GameObject{};
    SpriteShape2DComponent* shape = sel ? world.GetComponent<SpriteShape2DComponent>(sel.Id()) : nullptr;
    const WorldMatrixComponent* wmc = sel ? world.GetComponent<WorldMatrixComponent>(sel.Id()) : nullptr;
    if (shape == nullptr || wmc == nullptr || shape->pointCount <= 0) {
        ClosePointListDrag(ctx, selection, undo, spriteShapeEdit_);
        spriteShapeEdit_.point = -1;
        return false;
    }
    const PointHandleFrame frame{ &wmc->value, rectX, rectY, rectW, rectH };
    PointListTarget target;
    target.points = shape->points;
    target.pointCount = &shape->pointCount;
    target.maxCount = kSpriteShape2DMaxPoints;
    // 閉じた輪郭は 3 点、開いた線は 2 点を下回る削除をしない
    target.minCount = spriteshape::IsClosedOutline(shape->pointCount, shape->closed) ? 3 : 2;
    target.closedLoop = shape->closed;
    const PointListEditLabels labels{ "Edit Sprite Shape Point", "Add Sprite Shape Point", "Delete Sprite Shape Point",
                                      Tr(StrId::SceneView_EditingSpriteShape) };
    return EditPointList(ctx, selection, undo, settings, frame, target, spriteShapeEdit_, labels, clickConsumed);
}

void SceneViewWindow::DrawGizmo(EngineContext& ctx, Selection& selection, UndoStack& undo,
                                const EditorSettings& settings, float rectX, float rectY,
                                float rectW, float rectH)
{
    World& world = ctx.scene->GetWorld();
    const bool colliderRequested = selection.colliderEditFileId != 0
        && selection.colliderEditFileId == selection.primary && selection.ids.size() == 1;
    if (gizmoActive_ && (selection.primary != gizmoFileId_ || gizmoCollider_ != colliderRequested || gizmoPatrol_)) {
        undo.CaptureAfter(*ctx.scene, gizmoFileId_);
        undo.EndRecord(selection);
        gizmoActive_ = false;
        gizmoFileId_ = 0;
        gizmoBlockedUntilRelease_ = true;
    }
    GameObject sel = ctx.scene->FindByFileId(selection.primary);
    if (!sel) {
        if (gizmoActive_) {
            undo.CaptureAfter(*ctx.scene, gizmoFileId_);
            undo.EndRecord(selection);
            gizmoActive_ = false;
            gizmoFileId_ = 0;
            gizmoBlockedUntilRelease_ = true;
        }
        return;
    }
    const EntityID e = sel.Id();
    auto* wm = world.GetComponent<WorldMatrixComponent>(e);
    auto* lt = world.GetComponent<LocalTransform>(e);
    if (!wm || !lt) {
        if (gizmoActive_) {
            undo.CaptureAfter(*ctx.scene, gizmoFileId_);
            undo.EndRecord(selection);
            gizmoActive_ = false;
            gizmoFileId_ = 0;
            gizmoBlockedUntilRelease_ = true;
        }
        return;
    }

    ImGuizmo::SetOrthographic(ViewIsOrtho());
    ImGuizmo::SetDrawlist();
    ImGuizmo::SetRect(rectX, rectY, rectW, rectH);

    XMFLOAT4X4 worldM = wm->value; // 現在のワールド行列 (前フレームの transform 更新結果)
    auto* collider = world.GetComponent<ColliderComponent>(e);
    const bool colliderEditing = colliderRequested && collider
        && collider->shape >= collidershape::kSphere && collider->shape <= collidershape::kCapsule;
    if (colliderRequested && !colliderEditing) {
        selection.colliderEditFileId = 0;
        if (gizmoActive_) {
            undo.CaptureAfter(*ctx.scene, gizmoFileId_);
            undo.EndRecord(selection);
            gizmoActive_ = false;
            gizmoFileId_ = 0;
            gizmoBlockedUntilRelease_ = true;
        }
        return;
    }
    XMFLOAT3 shapeSize = { 1, 1, 1 };
    if (colliderEditing) {
        ImGui::GetWindowDrawList()->AddText(ImVec2(rectX + 12, rectY + rectH - 28),
            IM_COL32(64, 208, 64, 255), Tr(StrId::SceneView_EditingCollider));
        if (collider->shape == collidershape::kSphere && gizmoOp_ == ImGuizmo::ROTATE) {
            if (gizmoActive_) {
                undo.CaptureAfter(*ctx.scene, gizmoFileId_);
                undo.EndRecord(selection);
                gizmoActive_ = false;
                gizmoFileId_ = 0;
                gizmoBlockedUntilRelease_ = true;
            }
            ImGui::GetWindowDrawList()->AddText(ImVec2(rectX + 12, rectY + rectH - 48),
                IM_COL32(220, 220, 220, 255), Tr(StrId::SceneView_SphereRotation));
            return;
        }
        const ShapePose pose = shapes::MakePoseFromMatrix(*collider, wm->value);
        constexpr float kMinSize = 0.0001f;
        shapeSize = collider->shape == collidershape::kBox
            ? XMFLOAT3{ std::max(pose.hx, kMinSize), std::max(pose.hy, kMinSize), std::max(pose.hz, kMinSize) }
            : XMFLOAT3{ std::max(pose.radius, kMinSize),
                std::max(pose.radius + pose.halfSeg, kMinSize), std::max(pose.radius, kMinSize) };
        worldM = { pose.bx[0] * shapeSize.x, pose.bx[1] * shapeSize.x, pose.bx[2] * shapeSize.x, 0,
                   pose.by[0] * shapeSize.y, pose.by[1] * shapeSize.y, pose.by[2] * shapeSize.y, 0,
                   pose.bz[0] * shapeSize.z, pose.bz[1] * shapeSize.z, pose.bz[2] * shapeSize.z, 0,
                   pose.px, pose.py, pose.pz, 1 };
    }

    // スナップ (Ctrl 押下時。量は editor_settings)
    const bool snap = ImGui::GetIO().KeyCtrl;
    float snapVals[3] = { settings.snapTranslate, settings.snapTranslate, settings.snapTranslate };
    if (gizmoOp_ == ImGuizmo::ROTATE) {
        snapVals[0] = snapVals[1] = snapVals[2] = settings.snapRotateDeg;
    } else if (gizmoOp_ == ImGuizmo::SCALE) {
        snapVals[0] = snapVals[1] = snapVals[2] = settings.snapScale;
    }

    // 2D モードは XY 平面で動かす: 並進 XY / 回転 Z / 拡縮 XY だけ出す
    ImGuizmo::OPERATION manipulateOp = gizmoOp_;
    if (mode2d) {
        manipulateOp = gizmoOp_ == ImGuizmo::TRANSLATE ? (ImGuizmo::TRANSLATE_X | ImGuizmo::TRANSLATE_Y)
            : gizmoOp_ == ImGuizmo::ROTATE ? ImGuizmo::ROTATE_Z
            : gizmoOp_ == ImGuizmo::SCALE ? (ImGuizmo::SCALE_X | ImGuizmo::SCALE_Y) : gizmoOp_;
    }
    const bool used = ImGuizmo::Manipulate(&lastView_.m[0][0], &lastProj_.m[0][0], manipulateOp,
                                           colliderEditing && gizmoOp_ == ImGuizmo::SCALE ? ImGuizmo::LOCAL : gizmoMode_, &worldM.m[0][0], nullptr,
                                           snap ? snapVals : nullptr);
    const bool using_ = ImGuizmo::IsUsing();
    if (!ImGui::IsMouseDown(0)) {
        gizmoBlockedUntilRelease_ = false;
    }

    // ドラッグ開始 (rising edge): この時点で LocalTransform はまだ変更前 → before を撮る
    if (using_ && !gizmoActive_ && !gizmoBlockedUntilRelease_) {
        gizmoActive_ = true;
        gizmoFileId_ = selection.primary;
        gizmoCollider_ = colliderEditing;
        gizmoPatrol_ = false;
        undo.BeginRecord(colliderEditing ? "Collider Gizmo" : "Gizmo", selection);
        undo.CaptureBefore(*ctx.scene, selection.primary);
    }

    if (used && gizmoActive_) {
        // ワールド行列 → ローカル行列 (親があれば親ワールドの逆行列を掛ける)
        if (!colliderEditing) {
            WriteWorldToLocal(world, e, *lt, worldM);
        } else {
            XMVECTOR size{}, rotation{}, position{};
            if (XMMatrixDecompose(&size, &rotation, &position, XMLoadFloat4x4(&worldM))) {
                if (gizmoOp_ == ImGuizmo::TRANSLATE) {
                    XMVECTOR determinant{};
                    const XMMATRIX inverse = XMMatrixInverse(&determinant, XMLoadFloat4x4(&wm->value));
                    if (std::fabs(XMVectorGetX(determinant)) > 1e-12f) {
                        XMStoreFloat3(&collider->center, XMVector3TransformCoord(position, inverse));
                    }
                } else if (gizmoOp_ == ImGuizmo::ROTATE) {
                    XMVECTOR ownerSize{}, ownerRotation{}, ownerPosition{};
                    if (XMMatrixDecompose(&ownerSize, &ownerRotation, &ownerPosition, XMLoadFloat4x4(&wm->value))) {
                        XMStoreFloat4(&collider->rotation, XMQuaternionNormalize(
                            XMQuaternionMultiply(rotation, XMQuaternionInverse(ownerRotation))));
                    }
                } else if (gizmoOp_ == ImGuizmo::SCALE) {
                    constexpr float kMinSize = 0.0001f;
                    XMFLOAT3 editedSize{};
                    XMStoreFloat3(&editedSize, size);
                    const float rx = std::fabs(editedSize.x) / shapeSize.x;
                    const float ry = std::fabs(editedSize.y) / shapeSize.y;
                    const float rz = std::fabs(editedSize.z) / shapeSize.z;
                    auto strongest = [](float a, float b) {
                        return std::fabs(a - 1) >= std::fabs(b - 1) ? a : b;
                    };
                    if (collider->shape == collidershape::kBox) {
                        collider->halfExtents = { std::max(kMinSize, collider->halfExtents.x * rx),
                            std::max(kMinSize, collider->halfExtents.y * ry), std::max(kMinSize, collider->halfExtents.z * rz) };
                    } else {
                        const float radial = collider->shape == collidershape::kSphere
                            ? strongest(strongest(rx, ry), rz) : strongest(rx, rz);
                        collider->radius = std::max(kMinSize, collider->radius * radial);
                        if (collider->shape == collidershape::kCapsule) {
                            collider->height = std::max(2 * collider->radius, collider->height * ry);
                        }
                    }
                }
            }
        }
    }

    // ドラッグ終了 (falling edge): after を撮って 1 エントリ確定
    if (!using_ && gizmoActive_) {
        gizmoActive_ = false;
        undo.CaptureAfter(*ctx.scene, gizmoFileId_);
        undo.EndRecord(selection);
        gizmoFileId_ = 0;
    }
}

void SceneViewWindow::FocusOnSelection(EngineContext& ctx, Selection& selection)
{
    World& world = ctx.scene->GetWorld();
    GameObject sel = ctx.scene->FindByFileId(selection.primary);
    if (!sel) {
        return;
    }
    auto* wm = world.GetComponent<WorldMatrixComponent>(sel.Id());
    if (!wm) {
        return;
    }
    const XMFLOAT3 target = { wm->value._41, wm->value._42, wm->value._43 };

    // メッシュ AABB (M8) があれば半径を推定してフレーミング距離を決める。
    // 拡大は WorldMatrix の各軸の長さで掛ける (親のスケール = FBX の cm→m の 0.01 も入る)。
    // ワールドの AABB で測らないのは、回転しただけで箱が最大 √3 倍に膨らみ、寄る距離が向きで変わるため
    float radius = 1.5f;
    XMFLOAT3 lo;
    XMFLOAT3 hi;
    if (SelectedMeshLocalBounds(ctx, world, sel.Id(), lo, hi)) {
        const XMMATRIX m = XMLoadFloat4x4(&wm->value);
        const XMVECTOR axisScale = XMVectorSet(XMVectorGetX(XMVector3Length(m.r[0])), XMVectorGetX(XMVector3Length(m.r[1])),
                                               XMVectorGetX(XMVector3Length(m.r[2])), 0.0f);
        const XMVECTOR ext = XMVectorMultiply(XMVectorSubtract(XMLoadFloat3(&hi), XMLoadFloat3(&lo)), axisScale);
        radius = std::max(0.5f, XMVectorGetX(XMVector3Length(ext)) * 0.5f);
    }
    if (mode2d) {
        // 正面固定なので位置の x/y だけ合わせ、半高で大きさを収める
        camPos_.x = target.x;
        camPos_.y = target.y;
        orthoSize2d_ = std::clamp(radius * 1.2f, kMinOrthoSize2d, kMaxOrthoSize2d);
        return;
    }
    const float dist = radius / std::sin(XMConvertToRadians(kEditorFovDeg) * 0.5f) + radius;

    XMVECTOR fwd, right, up;
    CamBasis(camPitch_, camYaw_, fwd, right, up);
    const XMVECTOR pos = XMVectorSubtract(XMLoadFloat3(&target), XMVectorScale(fwd, dist));
    XMStoreFloat3(&camPos_, pos);
}

void SceneViewWindow::SyncMode2d()
{
    if (mode2d == applied2d_) {
        return;
    }
    applied2d_ = mode2d;
    if (mode2d) {
        saved3dPos_ = camPos_;
        saved3dYaw_ = camYaw_;
        saved3dPitch_ = camPitch_;
        saved3dOrtho_ = orthographic_;
        // 3D 視点の光軸が z = 0 と交わる点を画面中心にする (交わらなければ x/y をそのまま使う)
        XMVECTOR fwd, right, up;
        CamBasis(camPitch_, camYaw_, fwd, right, up);
        const float fz = XMVectorGetZ(fwd);
        if (fz > 1e-3f) {
            const float t = -camPos_.z / fz;
            if (t > 0.0f) {
                camPos_.x += XMVectorGetX(fwd) * t;
                camPos_.y += XMVectorGetY(fwd) * t;
            }
        }
        camYaw_ = 0.0f;
        camPitch_ = 0.0f;
        camPos_.z = kCamZ2d;
    } else {
        camPos_ = saved3dPos_;
        camYaw_ = saved3dYaw_;
        camPitch_ = saved3dPitch_;
        orthographic_ = saved3dOrtho_;
    }
}

void SceneViewWindow::HandleCamera(EngineContext& ctx, Selection& selection, UndoStack& undo,
                                   EditorSettings& settings)
{
    const ImGuiIO& io = ImGui::GetIO();

    // --scene-view-ui の板に合わせた位置どりは、人がカメラを触ったら手放す
    if (uiBoardFit_ && (io.MouseWheel != 0.0f || ImGui::IsMouseDown(ImGuiMouseButton_Right)
                        || ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsKeyPressed(ImGuiKey_F, false))) {
        uiBoardFit_ = false;
    }

    // F: 選択をフレーミング
    if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
        FocusOnSelection(ctx, selection);
    }
    // W/E/R: ギズモ操作切替 (Unity/Unreal 風)
    if (ImGui::IsKeyPressed(ImGuiKey_W, false)) { gizmoOp_ = ImGuizmo::TRANSLATE; }
    if (ImGui::IsKeyPressed(ImGuiKey_E, false)) { gizmoOp_ = ImGuizmo::ROTATE; }
    if (ImGui::IsKeyPressed(ImGuiKey_R, false)) { gizmoOp_ = ImGuizmo::SCALE; }

    XMVECTOR fwd, right, up;
    CamBasis(camPitch_, camYaw_, fwd, right, up);

    // 操縦モード: RMB / MMB / ホイールの**書き込み先**をエディタカメラからカメラ本体へ
    // 振り替える。操作そのものは同じ (右ドラッグでルック + WASDQE / 中ドラッグでパン /
    // ホイールで前後) — 「いつものカメラ操作でカメラを動かす」がこの機能の要件そのもの
    const EntityID pilotCam = PilotTarget(ctx);
    bool consumed = false;
    if (!pilotCam.IsNull()) {
        HandlePilotCamera(ctx, selection, undo, settings, pilotCam);
        consumed = ImGui::IsMouseDown(ImGuiMouseButton_Right)
            || ImGui::IsMouseDown(ImGuiMouseButton_Middle);
    } else if (mode2d) {
        // 2D: ホイールで半高をズーム、中 / 右ドラッグでパン (1 px = 2·orthoSize / ビュー高 ワールド単位)
        if (io.MouseWheel != 0.0f) {
            orthoSize2d_ = std::clamp(orthoSize2d_ * std::pow(kZoomStep2d, -io.MouseWheel),
                                      kMinOrthoSize2d, kMaxOrthoSize2d);
        }
        if (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
            const float worldPerPixel = (desiredH_ > 0) ? 2.0f * orthoSize2d_ / static_cast<float>(desiredH_) : 0.0f;
            camPos_.x -= io.MouseDelta.x * worldPerPixel;
            camPos_.y += io.MouseDelta.y * worldPerPixel;
            consumed = true;
        }
    } else {
        // ホイール: RMB ホールド中は移動速度調整 (M27d、Unity/UE 風)、それ以外は前後ズーム
        if (io.MouseWheel != 0.0f) {
            if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
                settings.camMoveSpeed = std::clamp(
                    settings.camMoveSpeed * std::pow(1.15f, io.MouseWheel), 0.5f, 60.0f);
                camSpeedDirty_ = true;
            } else {
                const XMVECTOR pos =
                    XMVectorAdd(XMLoadFloat3(&camPos_), XMVectorScale(fwd, io.MouseWheel * 1.5f));
                XMStoreFloat3(&camPos_, pos);
            }
        }
        // 速度変更はドラッグ終了時にまとめて永続化 (ホイール毎のファイル IO を避ける)
        if (camSpeedDirty_ && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            camSpeedDirty_ = false;
            settings.Save();
        }

        // RMB ドラッグ: FPS ルック + WASDQE 移動 (RMB 中のみ W/E/R は移動として扱う)
        if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            camYaw_ += io.MouseDelta.x * 0.25f;
            camPitch_ = std::clamp(camPitch_ + io.MouseDelta.y * 0.25f, -89.0f, 89.0f);
            CamBasis(camPitch_, camYaw_, fwd, right, up);
            XMVECTOR move = XMVectorZero();
            if (ImGui::IsKeyDown(ImGuiKey_W)) { move = XMVectorAdd(move, fwd); }
            if (ImGui::IsKeyDown(ImGuiKey_S)) { move = XMVectorSubtract(move, fwd); }
            if (ImGui::IsKeyDown(ImGuiKey_D)) { move = XMVectorAdd(move, right); }
            if (ImGui::IsKeyDown(ImGuiKey_A)) { move = XMVectorSubtract(move, right); }
            if (ImGui::IsKeyDown(ImGuiKey_E)) { move = XMVectorAdd(move, XMVectorSet(0, 1, 0, 0)); }
            if (ImGui::IsKeyDown(ImGuiKey_Q)) { move = XMVectorSubtract(move, XMVectorSet(0, 1, 0, 0)); }
            if (XMVectorGetX(XMVector3LengthSq(move)) > 0.0001f) {
                const float speed =
                    settings.camMoveSpeed * (ImGui::IsKeyDown(ImGuiKey_LeftShift) ? 3.0f : 1.0f);
                move = XMVectorScale(XMVector3Normalize(move), speed * io.DeltaTime);
                XMStoreFloat3(&camPos_, XMVectorAdd(XMLoadFloat3(&camPos_), move));
            }
            consumed = true;
        }
        // MMB ドラッグ: パン (画面平面移動)
        else if (ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
            const float k = 0.02f;
            XMVECTOR pos = XMLoadFloat3(&camPos_);
            pos = XMVectorSubtract(pos, XMVectorScale(right, io.MouseDelta.x * k));
            pos = XMVectorAdd(pos, XMVectorScale(up, io.MouseDelta.y * k));
            XMStoreFloat3(&camPos_, pos);
            consumed = true;
        }
    }

    // Alt+LMB ドラッグ: 選択を中心にオービット。
    // ★操縦中も**エディタ視点**に効かせる (F のフレーミングも同じ) — 操縦中に視点を
    //   動かす手段が無いと、カメラを遠くへ飛ばした瞬間に何も見えなくなって詰む。
    //   オービットとフレーミングは「見る位置」しか変えないので対象を取り違えようが無い
    // ★Rect Tool がハンドルを掴んでいる間は回さない (Alt + ハンドルは対称リサイズ。ハンドルの外は今どおり回る)
    if (!consumed && !mode2d && io.KeyAlt && ImGui::IsMouseDown(ImGuiMouseButton_Left) && !rectToolHoldsMouse_) {
        const float orbitDist = 12.0f;
        const XMVECTOR pivot = XMVectorAdd(XMLoadFloat3(&camPos_), XMVectorScale(fwd, orbitDist));
        camYaw_ += io.MouseDelta.x * 0.3f;
        camPitch_ = std::clamp(camPitch_ + io.MouseDelta.y * 0.3f, -89.0f, 89.0f);
        CamBasis(camPitch_, camYaw_, fwd, right, up);
        const XMVECTOR pos = XMVectorSubtract(pivot, XMVectorScale(fwd, orbitDist));
        XMStoreFloat3(&camPos_, pos);
    }
}

void SceneViewWindow::HandlePilotCamera(EngineContext& ctx, Selection& selection, UndoStack& undo,
                                        EditorSettings& settings, EntityID cam)
{
    const ImGuiIO& io = ImGui::GetIO();
    World& world = ctx.scene->GetWorld();
    auto* wmc = world.GetComponent<WorldMatrixComponent>(cam);
    auto* lt = world.GetComponent<LocalTransform>(cam);
    if (wmc == nullptr || lt == nullptr) {
        return;
    }

    const bool rmb = ImGui::IsMouseDown(ImGuiMouseButton_Right);
    const bool mmb = ImGui::IsMouseDown(ImGuiMouseButton_Middle);
    float wheel = io.MouseWheel;

    // RMB ホールド中のホイールは移動速度の調整 (エディタカメラと同じ約束)。
    // カメラ本体は動かないので Undo エントリも作らない
    if (rmb && wheel != 0.0f) {
        settings.camMoveSpeed =
            std::clamp(settings.camMoveSpeed * std::pow(1.15f, wheel), 0.5f, 60.0f);
        camSpeedDirty_ = true;
        wheel = 0.0f;
    }
    if (camSpeedDirty_ && !rmb) {
        camSpeedDirty_ = false;
        settings.Save();
    }

    // ★姿勢は四元数のまま差分回転で回す。yaw/pitch へ分解して組み直すとロール
    //   (視線軸まわりの傾き) の受け皿が無く、操縦した瞬間に水平へ戻ってしまう —
    //   ギズモで付けた傾きが黙って消える = 静かなデータ損失になる。
    //   スケールも分解した値をそのまま戻すので、親のスケールごと保たれる
    XMVECTOR scale, rot, pos;
    if (!XMMatrixDecompose(&scale, &rot, &pos, XMLoadFloat4x4(&wmc->value))) {
        return; // 退化した行列 (スケール 0 等) — 触ると NaN を撒く
    }
    bool mutated = false;

    if (rmb && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
        // 姿勢の更新は純関数へ切り出してある (CameraPilotSelfTest が唯一の機械検査 —
        // 操縦は ImGui のマウス入力で駆動されるのでリプレイにもスクショにも載らない)
        const XMVECTOR next = PilotApplyLook(rot, io.MouseDelta.x, io.MouseDelta.y);
        if (!XMVector4Equal(next, rot)) {
            rot = next;
            mutated = true;
        }
    }

    // 基底は**カメラの現在の姿勢**から取る (ロールが乗っていれば右も上も一緒に傾く =
    // 傾けたカメラの平行移動が画面と一致する)
    const XMVECTOR fwd = XMVector3Rotate(XMVectorSet(0, 0, 1, 0), rot);
    const XMVECTOR right = XMVector3Rotate(XMVectorSet(1, 0, 0, 0), rot);
    const XMVECTOR up = XMVector3Rotate(XMVectorSet(0, 1, 0, 0), rot);

    if (rmb) {
        XMVECTOR move = XMVectorZero();
        if (ImGui::IsKeyDown(ImGuiKey_W)) { move = XMVectorAdd(move, fwd); }
        if (ImGui::IsKeyDown(ImGuiKey_S)) { move = XMVectorSubtract(move, fwd); }
        if (ImGui::IsKeyDown(ImGuiKey_D)) { move = XMVectorAdd(move, right); }
        if (ImGui::IsKeyDown(ImGuiKey_A)) { move = XMVectorSubtract(move, right); }
        if (ImGui::IsKeyDown(ImGuiKey_E)) { move = XMVectorAdd(move, XMVectorSet(0, 1, 0, 0)); }
        if (ImGui::IsKeyDown(ImGuiKey_Q)) { move = XMVectorSubtract(move, XMVectorSet(0, 1, 0, 0)); }
        if (XMVectorGetX(XMVector3LengthSq(move)) > 0.0001f) {
            const float speed =
                settings.camMoveSpeed * (ImGui::IsKeyDown(ImGuiKey_LeftShift) ? 3.0f : 1.0f);
            pos = XMVectorAdd(pos, XMVectorScale(XMVector3Normalize(move), speed * io.DeltaTime));
            mutated = true;
        }
    } else if (mmb) {
        // MMB ドラッグ: パン (画面平面移動)
        const float k = 0.02f;
        if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) {
            pos = XMVectorSubtract(pos, XMVectorScale(right, io.MouseDelta.x * k));
            pos = XMVectorAdd(pos, XMVectorScale(up, io.MouseDelta.y * k));
            mutated = true;
        }
    }
    if (wheel != 0.0f) {
        pos = XMVectorAdd(pos, XMVectorScale(fwd, wheel * 1.5f));
        mutated = true;
    }

    if (mutated) {
        // Undo はギズモと同じ流儀 — ドラッグの立ち上がりで before を撮り、ボタンを
        // 離した時点 (ClosePilotRecord) で 1 エントリに閉じる。まだ書き戻していない
        // ここで撮るので before は「動かす前」のまま
        if (!pilotRecording_) {
            pilotRecording_ = true;
            pilotRecordFid_ = ctx.scene->EnsureFileId(cam);
            undo.BeginRecord("Pilot Camera", selection);
            undo.CaptureBefore(*ctx.scene, pilotRecordFid_);
        }
        XMFLOAT4X4 worldM;
        XMStoreFloat4x4(&worldM, XMMatrixScalingFromVector(scale)
                                     * XMMatrixRotationQuaternion(rot)
                                     * XMMatrixTranslationFromVector(pos));
        WriteWorldToLocal(world, cam, *lt, worldM);
    }
}

void SceneViewWindow::ClosePilotRecord(EngineContext& ctx, Selection& selection, UndoStack& undo)
{
    if (!pilotRecording_) {
        return;
    }
    // ★ボタンを離す場所は SceneView の外かもしれない (ドラッグしたままウィンドウを出る)。
    //   HandleCamera はホバー中しか呼ばれないので、閉じ判定は OnImGui から**無条件で**
    //   回す。開きっぱなしにすると次の編集が全部このエントリに巻き込まれる
    if (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        return;
    }
    pilotRecording_ = false;
    undo.CaptureAfter(*ctx.scene, pilotRecordFid_);
    undo.EndRecord(selection);
    pilotRecordFid_ = 0;
}

bool SceneViewWindow::HandleTerrainBrush(EngineContext& ctx, Selection& selection, UndoStack& undo,
                                         const ImVec2& imgPos, const ImVec2& size)
{
    terrainHasTarget_ = false;
    TerrainTarget target;
    if (!terrainBrush_ || ctx.assetsRoot.empty() || !FindTerrainTarget(ctx, selection, target)) {
        terrainStroking_ = false;
        return false;
    }
    std::wstring abs = ctx.assetsRoot;
    if (!abs.empty() && abs.back() != L'\\' && abs.back() != L'/') {
        abs += L'\\';
    }
    abs += Utf8ToWide(target.source);
    terrainHasTarget_ = true;

    // 作業コピー。ストロークの外でも必要 (ブラシリングを地表に貼るのに高さが要る)。
    // ★ストロークの開始時には**必ず読み直す** — Undo/Redo はサイドカーを直接書き換えるので、
    //   ここのコピーを使い回すと「取り消した結果」を握り潰して塗り戻してしまう
    if (terrainStrokeSrc_ != abs && !terrainStroking_) {
        if (!TerrainAsset::Load(abs, terrainStrokeWork_)) {
            terrainStrokeSrc_.clear();
            return false;
        }
        terrainStrokeSrc_ = abs;
    }
    if (!terrainStrokeWork_.Valid()) {
        return false;
    }

    // カーソル下の地表 (地形ローカル空間)
    XMFLOAT3 hitLocal = { 0.0f, 0.0f, 0.0f };
    bool haveHit = false;
    XMFLOAT3 ro, rd;
    if (MouseRay(imgPos, size, ro, rd)) {
        XMVECTOR det;
        const XMMATRIX inv = XMMatrixInverse(&det, XMLoadFloat4x4(&target.world));
        if (XMVectorGetX(det) != 0.0f) {
            XMFLOAT3 lo, ld;
            XMStoreFloat3(&lo, XMVector3TransformCoord(XMLoadFloat3(&ro), inv));
            XMStoreFloat3(&ld, XMVector3TransformNormal(XMLoadFloat3(&rd), inv));
            haveHit = TerrainEdit::RaycastLocal(terrainStrokeWork_, lo, ld, kFarZ, hitLocal);
        }
    }

    // ブラシリング (ImGui drawlist に world→screen 投影。GPU パスを増やさない)
    if (haveHit) {
        const XMMATRIX wvp = XMMatrixMultiply(
            XMLoadFloat4x4(&target.world),
            XMMatrixMultiply(XMLoadFloat4x4(&lastView_), XMLoadFloat4x4(&lastProj_)));
        constexpr int kRingSegments = 48;
        ImVec2 pts[kRingSegments];
        int n = 0;
        for (int i = 0; i < kRingSegments; ++i) {
            const float a = 6.28318530718f * static_cast<float>(i) / kRingSegments;
            const float lx = hitLocal.x + terrainRadius_ * std::cos(a);
            const float lz = hitLocal.z + terrainRadius_ * std::sin(a);
            // 地表から少し浮かせる (Z ファイトではなく、リングが尾根に隠れて途切れないよう)
            const float ly = TerrainEdit::SampleHeightLocal(terrainStrokeWork_, lx, lz) + 0.05f;
            const XMVECTOR clip = XMVector4Transform(XMVectorSet(lx, ly, lz, 1.0f), wvp);
            const float w = XMVectorGetW(clip);
            if (w <= 0.01f) {
                continue; // カメラ後方の点は落とす (残りだけで輪を描く)
            }
            pts[n++] = ImVec2(imgPos.x + (XMVectorGetX(clip) / w * 0.5f + 0.5f) * size.x,
                              imgPos.y + (0.5f - XMVectorGetY(clip) / w * 0.5f) * size.y);
        }
        if (n >= 3) {
            // ★imgui 1.92.8 で thickness と flags の順序が入れ替わっている
            //   (旧順序のオーバーロードは = delete。M51f の AddRect と同じ罠)
            ImGui::GetWindowDrawList()->AddPolyline(pts, n, IM_COL32(0xFF, 0xC0, 0x40, 0xE0), 2.0f,
                                                    ImDrawFlags_Closed);
        }
    }

    const ImGuiIO& io = ImGui::GetIO();
    const bool hovered = ImGui::IsWindowHovered();
    bool consumed = false;

    if (hovered && haveHit && !io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (TerrainAsset::Load(abs, terrainStrokeWork_)) {
            terrainStrokeSrc_ = abs;
            terrainStrokeBase_ = terrainStrokeWork_; // 差分の基準 (ストローク全体で 1 エントリ)
            terrainStroking_ = true;
            terrainHasDab_ = false;
            if (terrainBrushMode_ == static_cast<int>(TerrainEdit::BrushMode::Flatten) && haveHit) {
                terrainFlattenTarget_ = hitLocal.y;
            }
        }
    }

    if (terrainStroking_ && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        consumed = true;
        // ダブの間隔。★カーソルが止まっている間も塗り続けると、押しっぱなしで穴が
        //   底まで抜ける (しかも 1 ダブ = 1 回のサイドカー書き出しなのでディスクも回り続ける)。
        //   実際のブラシと同じ「一定距離ごとに 1 ダブ」にしてある
        const float spacing = std::max(0.05f, terrainRadius_ * 0.25f);
        const float dx = hitLocal.x - terrainLastDab_.x;
        const float dz = hitLocal.z - terrainLastDab_.z;
        if (haveHit && (!terrainHasDab_ || dx * dx + dz * dz >= spacing * spacing)) {
            TerrainEdit::Brush b;
            b.mode = static_cast<TerrainEdit::BrushMode>(terrainBrushMode_);
            if (io.KeyShift) {
                b.mode = TerrainEdit::BrushMode::Smooth; // Shift = 一時的に平滑化
            }
            if (io.KeyCtrl) {
                if (b.mode == TerrainEdit::BrushMode::Raise) {
                    b.mode = TerrainEdit::BrushMode::Lower;
                } else if (b.mode == TerrainEdit::BrushMode::Lower) {
                    b.mode = TerrainEdit::BrushMode::Raise;
                }
            }
            b.centerX = hitLocal.x;
            b.centerZ = hitLocal.z;
            b.radius = terrainRadius_;
            b.strength = terrainStrength_;
            b.layer = static_cast<uint32_t>(std::clamp(terrainLayer_, 0, 3));
            b.targetHeight = terrainFlattenTarget_;
            b.noiseScale = terrainNoiseScale_;
            b.terraceStep = terrainTerraceStep_;
            b.noiseSeed = 20260822u;
            if (TerrainEdit::ApplyBrush(terrainStrokeWork_, b)) {
                if (TerrainEdit::SaveEdits(abs, terrainStrokeWork_)) {
                    InvalidateTerrainCaches(ctx.renderSystem);
                } else {
                    MYE_LOG_ERROR(Tr(StrId::Terrain_SaveFail), WideToUtf8(abs).c_str());
                }
            }
            terrainLastDab_ = hitLocal;
            terrainHasDab_ = true;
        }
    }

    if (terrainStroking_ && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        terrainStroking_ = false;
        consumed = true;
        // ★Undo エントリは**ストローク全体で 1 個**。ダブごとに積むと 1 撫でで数十回の
        //   Ctrl+Z が必要になる (ギズモのドラッグを 1 エントリにまとめているのと同じ流儀)
        TerrainEdit::TerrainPatch patch;
        if (TerrainEdit::MakeDiffPatch(terrainStrokeBase_, terrainStrokeWork_, patch)
            && !patch.Empty()) {
            UndoFileOp op;
            op.kind = UndoFileOp::Kind::TerrainPaint;
            op.pathA = abs;
            TerrainEdit::SerializePatch(patch, op.bytes);
            undo.PushFileOp("Terrain Brush", std::move(op));
        }
        terrainStrokeBase_ = TerrainAsset::TerrainData{}; // 基準コピーを手放す
    }
    return consumed;
}

bool SceneViewWindow::HandleTilePaint(EngineContext& ctx, const ImVec2& imgPos, const ImVec2& size)
{
    if (!mode2d || tilePalette_ == nullptr || !tilePalette_->SceneEditActive() || !rt_.IsValid()) {
        return false;
    }
    World& world = ctx.scene->GetWorld();
    const GameObject target = ctx.scene->FindByFileId(tilePalette_->TargetFileId());
    const TilemapAsset* asset = tilePalette_->TargetAsset();
    if (!target || asset == nullptr || world.GetComponent<TilemapComponent>(target.Id()) == nullptr) {
        return false;
    }
    const EntityID e = target.Id();
    const ImGuiIO& io = ImGui::GetIO();
    const XMFLOAT3 origin = TilemapSystem::OriginOf(world, e);

    // カーソルのレイと Tilemap の z 平面の交点 → セル
    constexpr float kMinRayZ = 1e-6f;
    TileSceneInput in;
    XMFLOAT3 ro;
    XMFLOAT3 rd;
    if (MouseRay(imgPos, size, ro, rd) && std::fabs(rd.z) > kMinRayZ) {
        const float t = (origin.z - ro.z) / rd.z;
        const XMFLOAT3 hit = { ro.x + rd.x * t, ro.y + rd.y * t, origin.z };
        // セル座標の範囲外は int32 への変換が未定義になるので、先に double で範囲を見る
        const double fx = std::floor((static_cast<double>(hit.x) - origin.x) / asset->cellSize[0]);
        const double fy = std::floor((static_cast<double>(hit.y) - origin.y) / asset->cellSize[1]);
        if (fx >= TilemapSystem::kCellCoordMin && fx <= TilemapSystem::kCellCoordMax && fy >= TilemapSystem::kCellCoordMin
            && fy <= TilemapSystem::kCellCoordMax) {
            TilemapSystem::WorldToCell(world, e, hit, in.cellX, in.cellY);
            in.hasCell = true;
        }
    }
    in.hovered = ImGui::IsWindowHovered() && !io.KeyAlt;
    in.pressed = in.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    in.down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    in.released = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
    tilePalette_->OnSceneInput(in);

    // 枠の描画: セル矩形 (両端を含む) の 4 隅をワールドから画面へ
    const TileSceneOverlay overlay = tilePalette_->SceneOverlay();
    const XMMATRIX vp = XMMatrixMultiply(XMLoadFloat4x4(&lastView_), XMLoadFloat4x4(&lastProj_));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto drawCells = [&](const tileedit::CellRect& r, ImU32 line, ImU32 fill) {
        const float xs[2] = { origin.x + static_cast<float>(r.x0) * asset->cellSize[0],
                              origin.x + static_cast<float>(r.x1 + 1) * asset->cellSize[0] };
        const float ys[2] = { origin.y + static_cast<float>(r.y0) * asset->cellSize[1],
                              origin.y + static_cast<float>(r.y1 + 1) * asset->cellSize[1] };
        const int order[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
        ImVec2 pts[4];
        for (int i = 0; i < 4; ++i) {
            const XMVECTOR clip = XMVector4Transform(
                XMVectorSet(xs[order[i][0]], ys[order[i][1]], origin.z, 1.0f), vp);
            const float w = XMVectorGetW(clip);
            if (w <= 0.0f) {
                return;
            }
            pts[i] = ImVec2(imgPos.x + (XMVectorGetX(clip) / w * 0.5f + 0.5f) * size.x,
                            imgPos.y + (0.5f - XMVectorGetY(clip) / w * 0.5f) * size.y);
        }
        dl->AddConvexPolyFilled(pts, 4, fill);
        dl->AddPolyline(pts, 4, line, 2.0f, ImDrawFlags_Closed);
    };
    constexpr ImU32 kCursorLine = IM_COL32(255, 220, 64, 255);
    constexpr ImU32 kCursorFill = IM_COL32(255, 220, 64, 48);
    constexpr ImU32 kSelectionLine = IM_COL32(64, 200, 255, 255);
    constexpr ImU32 kSelectionFill = IM_COL32(64, 200, 255, 40);
    if (overlay.hasSelection) {
        drawCells(overlay.selection, kSelectionLine, kSelectionFill);
    }
    if (overlay.hasDragRect) {
        drawCells(overlay.dragRect, kCursorLine, kCursorFill);
    }
    if (overlay.hasCursor) {
        drawCells(tileedit::CellRect{ overlay.cursorX, overlay.cursorY, overlay.cursorX, overlay.cursorY },
                  kCursorLine, kCursorFill);
    }
    return true;
}

void SceneViewWindow::DrawTerrainBrushPanel(EngineContext& ctx)
{
    if (!terrainBrush_) {
        return;
    }
    (void)ctx;
    // ツールバー (直前に描いた子ウィンドウ) の真下に貼る
    const ImVec2 tl = ImGui::GetItemRectMin();
    const float top = ImGui::GetItemRectMax().y;
    ImGui::SetCursorScreenPos(ImVec2(tl.x, top + 6.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.10f, 0.11f, 0.13f, 0.85f));
    ImGui::BeginChild("##sv_terrain_brush", ImVec2(0.0f, 112.0f), ImGuiChildFlags_AutoResizeX,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (!terrainHasTarget_) {
        ImGui::TextUnformatted(Tr(StrId::Terrain_NoTarget));
    } else {
        auto modeBtn = [&](StrId id, int mode) {
            const bool on = (terrainBrushMode_ == mode);
            if (on) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.26f, 0.45f, 0.78f, 1.0f));
            }
            if (ImGui::Button(Tr(id))) {
                terrainBrushMode_ = mode;
            }
            if (on) {
                ImGui::PopStyleColor();
            }
            ImGui::SameLine();
        };
        modeBtn(StrId::Terrain_ModeRaise, 0);
        modeBtn(StrId::Terrain_ModeLower, 3);
        modeBtn(StrId::Terrain_ModeSmooth, 1);
        modeBtn(StrId::Terrain_ModeFlatten, 4);
        modeBtn(StrId::Terrain_ModeNoise, 5);
        modeBtn(StrId::Terrain_ModeTerrace, 6);
        modeBtn(StrId::Terrain_ModePaint, 2);
        if (terrainBrushMode_ == 2) {
            ImGui::SetNextItemWidth(90.0f);
            ImGui::Combo(Tr(StrId::Terrain_Layer), &terrainLayer_, "0\0" "1\0" "2\0" "3\0");
        } else if (terrainBrushMode_ == 5) {
            ImGui::SetNextItemWidth(140.0f);
            ImGui::SliderFloat(Tr(StrId::Terrain_NoiseScale), &terrainNoiseScale_, 0.05f, 8.0f, "%.2f m");
        } else if (terrainBrushMode_ == 6) {
            ImGui::SetNextItemWidth(140.0f);
            ImGui::SliderFloat(Tr(StrId::Terrain_TerraceStep), &terrainTerraceStep_, 0.25f, 16.0f,
                                "%.2f m");
        } else {
            ImGui::NewLine();
        }
        ImGui::SetNextItemWidth(180.0f);
        ImGui::SliderFloat(Tr(StrId::Terrain_Radius), &terrainRadius_, 1.0f, 64.0f, "%.1f m");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(180.0f);
        // Raise/Lower は m/ダブ、他は 0..1 (ApplyBrush 側で clamp)
        ImGui::SliderFloat(Tr(StrId::Terrain_Strength), &terrainStrength_, 0.05f, 4.0f, "%.2f");
        ImGui::TextUnformatted(Tr(StrId::Terrain_Hint));
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void SceneViewWindow::OnImGui(EngineContext& ctx, Selection& selection, UndoStack& undo,
                              EditorSettings& settings)
{
    // 開きっぱなしの操縦 Undo をまず閉じる。★ここは `open` チェックより**前**でなければ
    // ならない — ドラッグしたままビューの外でボタンを離す / タブを閉じる経路があり、
    // 記録が開いたままだと以降の編集が全部そのエントリに巻き込まれる
    ClosePilotRecord(ctx, selection, undo);
    auto closeGizmo = [&] {
        if (gizmoActive_) {
            undo.CaptureAfter(*ctx.scene, gizmoFileId_);
            undo.EndRecord(selection);
            gizmoActive_ = false;
            gizmoFileId_ = 0;
            gizmoBlockedUntilRelease_ = true;
        }
    };
    if (gizmoActive_ && (!ImGui::IsMouseDown(0) || selection.primary != gizmoFileId_
        || (gizmoCollider_ && selection.colliderEditFileId != gizmoFileId_))) {
        closeGizmo();
    }

    shownLastFrame_ = false; // 下で Begin が「見えている」を返したときだけ立てる
    if (!open) {
        closeGizmo();
        rectTool_.Finish(ctx, selection, undo);
        return;
    }
    if (frontTabFrames_ > 0) {
        --frontTabFrames_;
        ImGui::SetNextWindowFocus(); // --scene-view-ui: Game が既定で前面のドック束から Scene タブを選ぶ
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const bool visible = ImGui::Begin(Tr(StrId::Win_Scene), &open);
    ImGui::PopStyleVar();
    if (!visible) {
        closeGizmo();
        rectTool_.Finish(ctx, selection, undo);
        ImGui::End();
        return;
    }
    shownLastFrame_ = true;

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    desiredW_ = static_cast<int>(std::max(avail.x, 16.0f));
    desiredH_ = static_cast<int>(std::max(avail.y, 16.0f));

    const ImVec2 imgPos = ImGui::GetCursorScreenPos();
    if (rt_.IsValid()) {
        ImGui::Image(reinterpret_cast<ImTextureID>(rt_.SRV()), avail);
        // AssetBrowser からのドロップ: .cs はカーソル下の 3D オブジェクトにアタッチ、
        // .mat.json はカーソル下のオブジェクトの材質に割当 (どちらもピッキング)、
        // その他 (プレハブ/モデル/画像) はカーソル下の地面 (y=0) に配置
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* pa = ImGui::AcceptDragDropPayload(kAssetDragPayload)) {
                const std::wstring path = Utf8ToWide(static_cast<const char*>(pa->Data));
                const AssetType dropType = AssetDatabase::ClassifyPath(path);
                if (dropType == AssetType::Script || dropType == AssetType::Material) {
                    const ImGuiIO& dio = ImGui::GetIO();
                    const int px = static_cast<int>(dio.MousePos.x - imgPos.x);
                    const int py = static_cast<int>(dio.MousePos.y - imgPos.y);
                    if (px >= 0 && py >= 0 && px < rt_.Width() && py < rt_.Height()) {
                        if (!picking_.IsReady()) {
                            picking_.Init(*ctx.device, *ctx.shaders);
                        }
                        const EntityID hit =
                            picking_.Pick(*ctx.device, ctx.scene->GetWorld(), *ctx.shaders,
                                          *ctx.resources, lastView_, lastProj_, rt_.Width(),
                                          rt_.Height(), px, py);
                        if (!hit.IsNull()) {
                            if (dropType == AssetType::Script) {
                                AttachScriptToEntity(ctx, selection, undo, path, hit);
                            } else {
                                AssignMaterialToEntity(ctx, selection, undo, path, hit);
                            }
                        } else if (dropType == AssetType::Script) {
                            MYE_LOG_WARN("no entity under cursor — drop the script onto an object "
                                         "(or an entity row in Hierarchy)");
                        } else {
                            MYE_LOG_WARN("no entity under cursor — drop the material onto a mesh "
                                         "object");
                        }
                    }
                } else {
                    XMFLOAT3 gp = { 0, 0, 0 };
                    const XMFLOAT3* pp = GroundPointUnderCursor(imgPos, avail, gp) ? &gp : nullptr;
                    InstantiateAssetAtPath(ctx, selection, undo, path, pp, 0);
                }
            }
            ImGui::EndDragDropTarget();
        }
    }

    // 地形ブラシ (M58f)。★ギズモ**より前**に置く — 塗っている最中にギズモが左ボタンを
    // 掴むと、地形を撫でたつもりで選択オブジェクトが飛んでいく
    const bool brushConsumed = HandleTerrainBrush(ctx, selection, undo, imgPos, avail);
    const bool tilePaintConsumed = HandleTilePaint(ctx, imgPos, avail);

    // ギズモ (ImGui 描画レイヤ — シーン RT/backbuffer には焼き込まれない)
    bool patrolClicked = false;
    bool shape2dClicked = false;
    bool line2dClicked = false;
    bool spriteShapeClicked = false;
    bool rectToolConsumed = false;
    bool rectToolRan = false;
    rectToolHoldsMouse_ = false;
    const UiRectTool::View rectView = MakeRectToolView(imgPos, avail);
    {
        const GameObject uiPrimary = selection.primary != 0 ? ctx.scene->FindByFileId(selection.primary) : GameObject{};
        const bool rectToolWanted = uiPrimary && uiBoardDrawn_ && rt_.IsValid() && !terrainBrush_ && !tilePaintConsumed
            && IsScreenUiNode(ctx.scene->GetWorld(), uiPrimary.Id());
        if (rectToolWanted) {
            // M111c: 板の上の UI ノードは ImGuizmo の代わりに Rect Tool で動かす
            rectToolConsumed = rectTool_.Update(ctx, selection, undo, settings, rectView);
            rectToolRan = true;
            rectToolHoldsMouse_ = rectToolConsumed || rectTool_.Dragging();
        } else {
            rectTool_.Finish(ctx, selection, undo);
        }
    }
    if (selection.primary != 0 && !terrainBrush_ && !tilePaintConsumed) {
        const GameObject primaryObj = ctx.scene->FindByFileId(selection.primary);
        if (primaryObj && IsScreenUiNode(ctx.scene->GetWorld(), primaryObj.Id())) {
            // M111: UI ノードは ImGuizmo を出さない (板の上の操作は Rect Tool が担う)
        } else if (HandleShape2DEdit(ctx, selection, settings, imgPos.x, imgPos.y, avail.x, avail.y, shape2dClicked)) {
            // M94h: 2D 形状の点を編集している間は変形ギズモを出さない
        } else if (HandleLine2DEdit(ctx, selection, undo, settings, imgPos.x, imgPos.y, avail.x, avail.y, line2dClicked)) {
            // M94r: Line2D の点を選んでいる間も変形ギズモを出さない
        } else if (HandleSpriteShape2DEdit(ctx, selection, undo, settings, imgPos.x, imgPos.y, avail.x, avail.y,
                                           spriteShapeClicked)) {
            // M94s: SpriteShape2D の点を選んでいる間も変形ギズモを出さない
        } else if (!HandlePatrolRoute(ctx, selection, undo, settings, imgPos.x, imgPos.y, avail.x, avail.y, patrolClicked)) {
            DrawGizmo(ctx, selection, undo, settings, imgPos.x, imgPos.y, avail.x, avail.y);
        }
    } else if (gizmoActive_) {
        undo.CaptureAfter(*ctx.scene, gizmoFileId_);
        undo.EndRecord(selection);
        gizmoActive_ = false;
        gizmoFileId_ = 0;
        gizmoBlockedUntilRelease_ = true;
    }

    // ---- ビルボードアイコン (M40b): カメラ/ライト/エミッタ位置に FA アイコンを重ねる。
    //      GPU パス不要 (ImGui drawlist に world→screen 投影) + クリックで選択 ----
    const ImGuiIO& io = ImGui::GetIO();
    bool iconClicked = brushConsumed || tilePaintConsumed || patrolClicked || shape2dClicked || line2dClicked || spriteShapeClicked || rectToolConsumed; // ブラシが左ボタンを掴んでいる間・巡回点をクリックした間は選択させない
    if (showGizmos_ && rt_.IsValid()) {
        World& world = ctx.scene->GetWorld();
        const XMMATRIX vp =
            XMMatrixMultiply(XMLoadFloat4x4(&lastView_), XMLoadFloat4x4(&lastProj_));
        DrawBehaviorTreeLabels(ctx, world, imgPos.x, imgPos.y, avail.x, avail.y);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        struct IconHit {
            float dist2;
            EntityID entity;
        };
        IconHit best = { 14.0f * 14.0f, kNullEntity }; // クリック判定半径 14px

        auto drawIcons = [&](ComponentTypeId type, const char* icon, ImU32 color) {
            const ComponentTypeId req[] = { type, WorldMatrixComponent::sTypeId };
            world.ForEachArchetype(req, [&](Archetype& arch) {
                const int wi = arch.FindTypeIndex(WorldMatrixComponent::sTypeId);
                for (uint32_t row = 0; row < arch.Count(); ++row) {
                    const XMFLOAT4X4& wm =
                        static_cast<const WorldMatrixComponent*>(arch.GetPtr(wi, row))->value;
                    const XMVECTOR clip =
                        XMVector4Transform(XMVectorSet(wm._41, wm._42, wm._43, 1.0f), vp);
                    const float w = XMVectorGetW(clip);
                    if (w <= 0.01f) {
                        continue; // カメラ後方
                    }
                    const float ndcX = XMVectorGetX(clip) / w;
                    const float ndcY = XMVectorGetY(clip) / w;
                    if (ndcX < -1.1f || ndcX > 1.1f || ndcY < -1.1f || ndcY > 1.1f) {
                        continue;
                    }
                    const ImVec2 sp(imgPos.x + (ndcX * 0.5f + 0.5f) * avail.x,
                                    imgPos.y + (0.5f - ndcY * 0.5f) * avail.y);
                    const ImVec2 ts = ImGui::CalcTextSize(icon);
                    dl->AddText(ImVec2(sp.x - ts.x * 0.5f + 1.0f, sp.y - ts.y * 0.5f + 1.0f),
                                IM_COL32(0, 0, 0, 160), icon); // 視認性のための影
                    dl->AddText(ImVec2(sp.x - ts.x * 0.5f, sp.y - ts.y * 0.5f), color, icon);
                    const float dx = io.MousePos.x - sp.x;
                    const float dy = io.MousePos.y - sp.y;
                    const float d2 = dx * dx + dy * dy;
                    if (d2 < best.dist2) {
                        best = { d2, arch.EntityAt(row) };
                    }
                }
            });
        };
        drawIcons(CameraComponent::sTypeId, ICON_FA_VIDEO, IM_COL32(0x40, 0xC0, 0xF0, 0xFF));
        drawIcons(LightComponent::sTypeId, ICON_FA_LIGHTBULB, IM_COL32(0xF0, 0xE0, 0x40, 0xFF));
        drawIcons(ParticleEmitterComponent::sTypeId, ICON_FA_FIRE,
                  IM_COL32(0xF0, 0x80, 0x20, 0xFF));
        // 部位ソケット (M48i): メッシュを持たないので通常のピッキングでは掴めない。
        // アイコン経路に載せて初めてクリック選択できるようになる
        drawIcons(PartComponent::sTypeId, ICON_FA_ANCHOR, IM_COL32(0xF0, 0x60, 0xC0, 0xFF));

        // アイコンクリックで選択 (ピッキングより優先。Ctrl はトグル = ピッキングと同じ流儀)
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)
            && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing() && !io.KeyAlt && !terrainBrush_
            && !best.entity.IsNull()) {
            const uint64_t iconFid = ctx.scene->EnsureFileId(best.entity);
            if (io.KeyCtrl) {
                selection.Toggle(iconFid);
            } else {
                selection.SelectOnly(iconFid);
            }
            iconClicked = true;
        }
    }

    if (rt_.IsValid()) {
        DrawChangeMarks(imgPos, avail); // M104r: 未確認の印・ゴーストの名前
        DrawUiSelectionFrames(ctx, selection, imgPos, avail, rectToolRan && rectTool_.PrimaryFrameDotted());
        // ナビの矢印は Rect Tool より先 (ハンドルや三角が矢印の下に埋まらない)
        if (settings.uiNavVisualize && uiBoardDrawn_) {
            World& navWorld = ctx.scene->GetWorld();
            std::vector<uinavview::NavLink> navLinks;
            uinavview::CollectLinks(navWorld, uiBoardCanvasW_, uiBoardCanvasH_, navLinks);
            uinavview::Draw(navWorld, rectView, navLinks);
        }
        if (rectToolRan) {
            rectTool_.Draw(rectView);
        }
    }

    // クリックでピッキング選択 (ギズモ上・オービット操作中・アイコンヒット時は除外)。
    // Rect Tool が矩形の中の押下を保留したあと動かさずに離した場合は、その離した瞬間をクリックとして扱う
    const bool deferredClick = rectTool_.TakeDeferredClick();
    const bool overGizmo = ImGuizmo::IsOver() || ImGuizmo::IsUsing();
    if (ImGui::IsWindowHovered() && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || deferredClick) && !overGizmo
        && !io.KeyAlt && !iconClicked && rt_.IsValid()) {
        const int px = static_cast<int>(io.MousePos.x - imgPos.x);
        const int py = static_cast<int>(io.MousePos.y - imgPos.y);
        if (px >= 0 && py >= 0 && px < rt_.Width() && py < rt_.Height()) {
            if (!picking_.IsReady()) {
                picking_.Init(*ctx.device, *ctx.shaders);
            }
            // M111: 板の UI を手前から全部引き、メッシュのピックと手前比較する (同深度は UI)
            std::vector<EntityID> uiCands;
            float boardDepth = 1.0f;
            const bool uiUnderCursor = PickUiBoard(ctx, imgPos, avail, uiCands, boardDepth);
            float meshDepth = 1.0f;
            const EntityID hit = picking_.Pick(*ctx.device, ctx.scene->GetWorld(), *ctx.shaders,
                                               *ctx.resources, lastView_, lastProj_, rt_.Width(),
                                               rt_.Height(), px, py, &meshDepth);
            EntityID uiPick = kNullEntity;
            if (uiUnderCursor && (hit.IsNull() || !(meshDepth < boardDepth - kBoardDepthEpsilon))) {
                uiPick = uiCands[0];
                // 直前のクリックから 4 px 以内なら、今の主選択の次 (奥) へ。Ctrl は巡回せず最前面を加減する
                const float cdx = io.MousePos.x - lastPickClick_.x;
                const float cdy = io.MousePos.y - lastPickClick_.y;
                if (!io.KeyCtrl && lastPickClickValid_
                    && cdx * cdx + cdy * cdy <= kUiClickCycleRadiusPx * kUiClickCycleRadiusPx) {
                    const GameObject cur = ctx.scene->FindByFileId(selection.primary);
                    const auto it = cur ? std::find(uiCands.begin(), uiCands.end(), cur.Id()) : uiCands.end();
                    if (it != uiCands.end()) {
                        const size_t next = (static_cast<size_t>(it - uiCands.begin()) + 1) % uiCands.size();
                        uiPick = uiCands[next];
                    }
                }
            }
            lastPickClick_ = io.MousePos;
            lastPickClickValid_ = true;

            // 部位ボリューム (M49): CPU レイで部位の範囲を判定し、GPU ピックと付き合わせる。
            // 判定・ポーズはワイヤ表示/sim と同じ Parts::RaycastParts の 1 本。
            // 優先規則: ボリュームは「メッシュ表面を包むクリック領域」なので、ピックした
            // メッシュの AABB を**抜ける前**にボリュームへ入るなら部位が勝つ (ボリュームは
            // メッシュ AABB の内側にあるのが普通で、入口 t 同士の比較だと常にメッシュが
            // 勝ってしまう)。手前の別メッシュに遮られている部位は AABB の出口より遠いので
            // 選ばれない。深度バッファは読まない近似
            EntityID chosen = hit;
            XMFLOAT3 ro, rd;
            Parts::PartRayHit partHit;
            if (MouseRay(imgPos, avail, ro, rd)
                && Parts::RaycastParts(ctx.scene->GetWorld(), kNullEntity, 0, ro, rd, kFarZ,
                                       partHit)) {
                float exitT = kFarZ; // ピック無し / AABB 不明 (スキンメッシュ等) は部位が勝つ
                if (!hit.IsNull()) {
                    World& w = ctx.scene->GetWorld();
                    const auto* mr = w.GetComponent<MeshRendererComponent>(hit);
                    const auto* wmc = w.GetComponent<WorldMatrixComponent>(hit);
                    const Mesh* mesh = mr ? ctx.resources->meshes.Get(mr->mesh) : nullptr;
                    if (mesh && wmc) {
                        XMFLOAT3 lo, hi;
                        WorldAabb(wmc->value, mesh->aabbMin, mesh->aabbMax, lo, hi);
                        float t;
                        if (RayAabbExit(ro, rd, lo, hi, t)) {
                            exitT = t;
                        }
                    }
                }
                if (partHit.distance <= exitT) {
                    chosen = partHit.entity;
                }
            }

            if (!uiPick.IsNull()) {
                chosen = uiPick; // 板の UI が手前 (部位ボリュームより優先)
            }
            if (!chosen.IsNull()) {
                const uint64_t fid = ctx.scene->EnsureFileId(chosen);
                if (io.KeyCtrl) {
                    selection.Toggle(fid);
                } else {
                    selection.SelectOnly(fid);
                }
            } else {
                // M104r: ライブのエンティティに当たらなかったときだけ、削除されたエンティティのゴーストを調べる。
                // ゴーストは実体が無いので Selection には入れない (Before の読み取り専用の表示を AI Changes 窓で開く)
                const uint64_t ghostFid = changeOverlay_ != nullptr ? GhostAt(static_cast<float>(px), static_cast<float>(py), avail.x, avail.y) : 0;
                if (ghostFid != 0) {
                    changeOverlay_->RequestInspectRemoved(static_cast<int64_t>(ghostFid));
                }
                if (!io.KeyCtrl) {
                    selection.Clear();
                }
            }
        }
    }

    // 右クリック (ドラッグなし・ギズモ外) → 生成メニュー (Hierarchy 右クリックと同じ項目)。
    // RMB ドラッグは FPS ルック (HandleCamera) なので、移動量 4px 未満のリリースのみクリック扱い。
    // 地面点はメニュー操作中にカーソルが動くため、開いた瞬間に固定する
    if (ImGui::IsWindowHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right)
        && !ImGuizmo::IsOver() && !ImGuizmo::IsUsing()
        && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 4.0f * 4.0f) {
        ctxSpawnValid_ = GroundPointUnderCursor(imgPos, avail, ctxSpawnPos_);
        ImGui::OpenPopup("##scene_create");
    }
    if (ImGui::BeginPopup("##scene_create")) {
        DrawCreateMenuItems(ctx, selection, undo, kNullEntity,
                            ctxSpawnValid_ ? &ctxSpawnPos_ : nullptr);
        ImGui::EndPopup();
    }

    // カメラ操作: ウィンドウ上 & ギズモ操作中でない時のみ
    if (ImGui::IsWindowHovered() && !ImGuizmo::IsUsing()) {
        HandleCamera(ctx, selection, undo, settings);
    }
    // Esc で操縦を抜ける (ホバーでも フォーカスでも効かせる — 操縦を止めたいときに
    // カーソルがビューの上にあるとは限らない)
    if (GetCameraPilot().Active() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)
        && (ImGui::IsWindowHovered() || ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))) {
        GetCameraPilot().Stop();
    }
    DrawCameraPreview(imgPos, avail); // drawlist のみ = 下の GetItemRect* を汚さない
    DrawToolbar(settings);
    DrawLookBadge();            // ツールバー直下 (操縦バナーがあればその下)
    DrawPilotBanner();          // ツールバー直下
    DrawTerrainBrushPanel(ctx); // ツールバー直下 (GetItemRect* が上の子ウィンドウを指す)
    ImGui::End();
}

bool SceneViewWindow::PickUiBoard(EngineContext& ctx, const ImVec2& imgPos, const ImVec2& size,
                                  std::vector<EntityID>& cands, float& outBoardDepth) const
{
    cands.clear();
    if (!uiBoardDrawn_) {
        return false;
    }
    XMFLOAT3 ro, rd;
    if (!MouseRay(imgPos, size, ro, rd) || std::fabs(rd.z) < 1e-6f) {
        return false;
    }
    const float t = -ro.z / rd.z;
    if (!(t > 0.0f)) {
        return false;
    }
    const XMFLOAT3 p = { ro.x + rd.x * t, ro.y + rd.y * t, 0.0f };
    float cx = 0.0f;
    float cy = 0.0f;
    uiboard::WorldToCanvas(p.x, p.y, uiBoardCanvasH_, cx, cy);
    if (cx < 0.0f || cy < 0.0f || cx >= static_cast<float>(uiBoardCanvasW_) || cy >= static_cast<float>(uiBoardCanvasH_)) {
        return false;
    }
    World& world = ctx.scene->GetWorld();
    uiinteract::HitTestAll(world, uiBoardCanvasW_, uiBoardCanvasH_, cx, cy, cands, uiBoardIn_.worldCtx);
    if (uiBoardIn_.worldCtx == nullptr) {
        // 射影の文脈が無いと板にはワールド追従 UI が出ない。HitTestAll は sim 用の文脈で拾うので、見えないものは外す
        cands.erase(std::remove_if(cands.begin(), cands.end(),
                                   [&](EntityID e) { return !uilayout::IsUiOnlyEntity(world, e); }),
                    cands.end());
    }
    if (cands.empty()) {
        return false;
    }
    const XMMATRIX vp = XMMatrixMultiply(XMLoadFloat4x4(&lastView_), XMLoadFloat4x4(&lastProj_));
    const XMVECTOR clip = XMVector4Transform(XMVectorSet(p.x, p.y, p.z, 1.0f), vp);
    const float w = XMVectorGetW(clip);
    outBoardDepth = (w > 0.0f) ? XMVectorGetZ(clip) / w : 1.0f;
    return true;
}

UiRectTool::View SceneViewWindow::MakeRectToolView(const ImVec2& imgPos, const ImVec2& size) const
{
    UiRectTool::View v;
    v.imgPos = imgPos;
    v.size = size;
    v.viewMatrix = lastView_;
    v.projMatrix = lastProj_;
    v.canvasW = uiBoardCanvasW_;
    v.canvasH = uiBoardCanvasH_;
    v.worldCtx = uiBoardIn_.worldCtx;
    v.windowHovered = ImGui::IsWindowHovered();
    return v;
}

void SceneViewWindow::DrawUiSelectionFrames(EngineContext& ctx, const Selection& selection, const ImVec2& imgPos,
                                            const ImVec2& size, bool skipPrimaryFrame)
{
    if (!uiBoardDrawn_ || selection.ids.empty() || size.x <= 0.0f || size.y <= 0.0f) {
        return;
    }
    World& world = ctx.scene->GetWorld();
    const XMMATRIX vp = XMMatrixMultiply(XMLoadFloat4x4(&lastView_), XMLoadFloat4x4(&lastProj_));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    uilayout::LayoutScratch scratch;
    // 主選択を最後に描いて他の枠の上に出す
    for (int pass = 0; pass < 2; ++pass) {
        for (const uint64_t fid : selection.ids) {
            const bool isPrimary = (fid == selection.primary);
            if (isPrimary != (pass == 1) || (isPrimary && skipPrimaryFrame)) {
                continue;
            }
            const GameObject go = ctx.scene->FindByFileId(fid);
            XMFLOAT3 corners[4];
            if (!go || !uiboard::NodeCornersWorld(world, go.Id(), uiBoardCanvasW_, uiBoardCanvasH_, uiBoardIn_.worldCtx,
                                                  &scratch, corners)) {
                continue;
            }
            ImVec2 pts[4];
            bool inFront = true;
            for (int i = 0; i < 4 && inFront; ++i) {
                const XMVECTOR clip = XMVector4Transform(XMVectorSet(corners[i].x, corners[i].y, corners[i].z, 1.0f), vp);
                const float w = XMVectorGetW(clip);
                if (!(w > kNearZ)) {
                    inFront = false; // カメラの背面にかかる枠は描かない
                    break;
                }
                pts[i] = ImVec2(imgPos.x + (XMVectorGetX(clip) / w * 0.5f + 0.5f) * size.x,
                                imgPos.y + (0.5f - XMVectorGetY(clip) / w * 0.5f) * size.y);
            }
            if (inFront) {
                dl->AddPolyline(pts, 4, kUiSelectionFrameColor, isPrimary ? kUiPrimaryFrameThickness : kUiOtherFrameThickness,
                                ImDrawFlags_Closed);
            }
        }
    }
}

bool SceneViewWindow::MouseRay(const ImVec2& imgPos, const ImVec2& size, XMFLOAT3& origin,
                               XMFLOAT3& dir) const
{
    if (size.x <= 0.0f || size.y <= 0.0f) {
        return false;
    }
    const ImGuiIO& io = ImGui::GetIO();
    const float ndcX = ((io.MousePos.x - imgPos.x) / size.x) * 2.0f - 1.0f;
    const float ndcY = 1.0f - ((io.MousePos.y - imgPos.y) / size.y) * 2.0f;
    const XMMATRIX viewProj =
        XMMatrixMultiply(XMLoadFloat4x4(&lastView_), XMLoadFloat4x4(&lastProj_));
    XMVECTOR det;
    const XMMATRIX inv = XMMatrixInverse(&det, viewProj);
    if (XMVectorGetX(det) == 0.0f) {
        return false;
    }
    // クリップ空間の near/far をワールドへ逆射影しレイを作る (DX: NDC z は [0,1])
    const XMVECTOR nearP = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), inv);
    const XMVECTOR farP = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), inv);
    XMStoreFloat3(&origin, nearP);
    XMStoreFloat3(&dir, XMVector3Normalize(XMVectorSubtract(farP, nearP)));
    return true;
}

bool SceneViewWindow::GroundPointUnderCursor(const ImVec2& imgPos, const ImVec2& size,
                                             XMFLOAT3& out) const
{
    XMFLOAT3 ro, rd;
    if (!MouseRay(imgPos, size, ro, rd)) {
        return false;
    }
    if (std::fabs(rd.y) < 1e-6f) {
        return false; // 視線が地面と平行
    }
    const float t = -ro.y / rd.y;
    const XMVECTOR hit = XMVectorAdd(XMLoadFloat3(&ro),
                                     XMVectorScale(XMLoadFloat3(&rd), (t < 0.0f) ? 0.0f : t));
    XMStoreFloat3(&out, hit);
    return true;
}

bool SceneViewWindow::PickAtCenter(EngineContext& ctx, Selection& selection)
{
    if (!rt_.IsValid()) {
        return false;
    }
    if (!picking_.IsReady()) {
        picking_.Init(*ctx.device, *ctx.shaders);
    }
    const EntityID hit = picking_.Pick(*ctx.device, ctx.scene->GetWorld(), *ctx.shaders,
                                       *ctx.resources, lastView_, lastProj_, rt_.Width(),
                                       rt_.Height(), rt_.Width() / 2, rt_.Height() / 2);
    if (hit.IsNull()) {
        return false;
    }
    selection.SelectOnly(ctx.scene->EnsureFileId(hit));
    return true;
}

} // namespace mye
