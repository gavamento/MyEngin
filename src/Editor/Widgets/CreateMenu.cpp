#include "Editor/Widgets/CreateMenu.h"

#include <cstdio>
#include <filesystem>
#include <iterator>
#include <string>
#include <system_error>

#include "Editor/Asset/AssetOps.h"
#include "Editor/Scene/Selection.h"
#include "Editor/Undo/UndoStack.h"
#include "Engine/Core/Localization/Localization.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Localization/Localization.h"
#include "Engine/Engine/Asset/AssetDatabase.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Engine/Engine/Rendering/RenderSystem.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Engine/Scene/EntityNaming.h"
#include "Engine/Engine/Physics/Ragdoll/RagdollBuilder.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Engine/UI/UILayoutGroup.h" // M75e: kLayoutHorizontal 等
#include "Engine/Engine/UI/UIWidgetFactory.h" // M75f: Toggle / Slider の子構成 (正本は Engine 層)
#include "Engine/Engine/UI/UIWidgets.h"       // M75f: kSliderLeftToRight
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Mesh/Skeleton.h"

#include "imgui.h"

namespace mye {

namespace {

// メッシュ + 既定マテリアルを付けた GameObject を生成する共通処理 (CreateCube 相当)
GameObject CreateMeshObject(EngineContext& ctx, const char* name, AssetID mesh)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    auto* mr = obj.AddComponent<MeshRendererComponent>();
    mr->mesh = mesh;
    mr->material = ctx.resources->materials.Default(*ctx.shaders, ctx.resources->textures);
    return obj;
}

} // namespace

GameObject CreateEmpty(EngineContext& ctx, const char* name)
{
    return ctx.scene->CreateGameObjectTracked(name);
}
GameObject CreateCube(EngineContext& ctx, const char* name)
{
    return CreateMeshObject(ctx, name, ctx.resources->meshes.Cube());
}
GameObject CreateSphere(EngineContext& ctx, const char* name)
{
    return CreateMeshObject(ctx, name, ctx.resources->meshes.Sphere());
}
GameObject CreatePlane(EngineContext& ctx, const char* name)
{
    return CreateMeshObject(ctx, name, ctx.resources->meshes.Plane());
}
GameObject CreateQuad(EngineContext& ctx, const char* name)
{
    return CreateMeshObject(ctx, name, ctx.resources->meshes.Quad());
}
GameObject CreateCylinder(EngineContext& ctx, const char* name)
{
    return CreateMeshObject(ctx, name, ctx.resources->meshes.Cylinder());
}
GameObject CreateCapsule(EngineContext& ctx, const char* name)
{
    return CreateMeshObject(ctx, name, ctx.resources->meshes.Capsule());
}

namespace {

std::string TerrainSourceRelUtf8(const std::wstring& absPath, const std::wstring& assetsRoot)
{
    std::error_code ec;
    std::wstring rel = std::filesystem::relative(absPath, assetsRoot, ec).wstring();
    for (wchar_t& c : rel) {
        if (c == L'\\') {
            c = L'/';
        }
    }
    return WideToUtf8(rel);
}

} // namespace

GameObject CreateTerrainEntity(EngineContext& ctx, const char* name, const std::wstring& terrainJsonAbs)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    const std::string relUtf8 = TerrainSourceRelUtf8(terrainJsonAbs, ctx.assetsRoot);
    auto* terrain = obj.AddComponent<TerrainComponent>();
    std::snprintf(terrain->source, sizeof(terrain->source), "%s", relUtf8.c_str());
    terrain->chunkTiles = 32;
    auto* col = obj.AddComponent<ColliderComponent>();
    col->shape = collidershape::kTerrain;
    const uint64_t guid = ctx.assetDb != nullptr ? ctx.assetDb->GuidForPath(terrainJsonAbs, true)
                                                 : AssetDatabase::EnsureMeta(terrainJsonAbs);
    col->meshAsset = AssetID{ guid };
    InvalidateTerrainCaches(ctx.renderSystem);
    return obj;
}

GameObject CreateNavMeshSurface(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    obj.AddComponent<NavMeshSurfaceComponent>(); // 既定は 20 x 10 x 20 の範囲 (Components.h)
    return obj;
}

GameObject CreateNavMeshObstacle(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    obj.AddComponent<NavMeshObstacleComponent>(); // 既定は 1 m の箱で carve あり (Components.h)
    return obj;
}

GameObject CreateNavMeshModifier(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    obj.AddComponent<NavMeshModifierComponent>(); // 既定は 2 m の箱でエリア 3 (Components.h)
    return obj;
}

GameObject CreateNavMeshLink(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    obj.AddComponent<NavMeshLinkComponent>(); // 既定は x 方向に 2 m の双方向 Jump (Components.h)
    return obj;
}

GameObject CreateDirectionalLight(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    obj.AddComponent<LightComponent>(); // 既定 type=0 (平行光)。向き = エンティティ +Z
    return obj;
}

GameObject CreatePointLight(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    auto* l = obj.AddComponent<LightComponent>();
    l->type = 1; // Point。位置はエンティティのワールド座標、range で減衰
    return obj;
}

GameObject CreateSpotLight(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    auto* l = obj.AddComponent<LightComponent>();
    l->type = 2; // Spot。向き = エンティティ +Z、spotInner/Outer でコーン
    return obj;
}

GameObject CreateCamera(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    auto* cam = obj.AddComponent<CameraComponent>();
    cam->isPrimary = 0; // 既存のメインカメラを奪わない
    return obj;
}

GameObject CreateAudioSource(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    obj.AddComponent<AudioSourceComponent>(); // sound は未割当 (Inspector か D&D で割り当てる)
    return obj;
}

GameObject CreateAudioListener(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    obj.AddComponent<AudioListenerComponent>();
    return obj;
}

// M94: 2D スプライト (Sprite2D + LocalTransform)。sprite は空 = 内蔵マゼンタ。Inspector か D&D で割り当てる
GameObject CreateSprite2D(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    obj.AddComponent<Sprite2DComponent>();
    return obj;
}

// M94j: 2D タイルマップ (Tilemap + LocalTransform)。タイルマップアセットは Inspector か D&D で割り当てる
GameObject CreateTilemap(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    obj.AddComponent<TilemapComponent>();
    return obj;
}

// M94o: 2D ライト。既定は Global (画面全体を一様に照らす)。種類は Inspector で切り替える
GameObject CreateLight2D(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    obj.AddComponent<Light2DComponent>();
    return obj;
}

// M94r: 2D 折れ線 (Line2D + LocalTransform)。既定は (-1, 0) から (1, 0) の 2 点の線
GameObject CreateLine2D(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    obj.AddComponent<Line2DComponent>();
    return obj;
}

// M94s: 2D スプライトシェイプ (SpriteShape2D + LocalTransform)。既定は閉じた滑らかな小山 (6 点)。
// profile は Inspector か D&D で割り当てる (空のままだと何も描かれない)
GameObject CreateSpriteShape2D(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    SpriteShape2DComponent* shape = obj.AddComponent<SpriteShape2DComponent>();
    const DirectX::XMFLOAT2 mound[] = { { -3.0f, 0.0f }, { -2.0f, 1.2f }, { 0.0f, 1.8f },
                                        { 2.0f, 1.2f },  { 3.0f, 0.0f }, { 0.0f, -1.0f } };
    shape->pointCount = static_cast<int32_t>(std::size(mound));
    for (size_t i = 0; i < std::size(mound); ++i) {
        shape->points[i] = mound[i];
    }
    shape->closed = true;
    shape->smooth = true;
    return obj;
}

// M94t: 2D エフェクター (Effector2D + トリガー Box)。領域は幅 4 x 高さ 2 (z は plane2D の物体が入る厚み)
GameObject CreateEffector2D(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    ColliderComponent* col = obj.AddComponent<ColliderComponent>();
    col->shape = collidershape::kBox;
    col->isTrigger = true;
    col->halfExtents = { 2.0f, 1.0f, 0.5f };
    obj.AddComponent<Effector2DComponent>();
    return obj;
}

// M94v: 2D カメラ (正射影 Camera + Camera2DFollow + PixelPerfectCamera2D)。既存のメインカメラを奪わない。
// 追従対象は Inspector で割り当てる。z = -10 から +Z を向く (スプライトは z = 0 付近)
GameObject CreateCamera2D(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    auto* cam = obj.AddComponent<CameraComponent>();
    cam->isPrimary = false;
    cam->orthographic = true;
    // 半高は PixelPerfect の既定 (基準解像度の高さ / PPU) から。ピクセルパーフェクトを外しても同じ視野になる
    const PixelPerfectCamera2DComponent pixelPerfectDefaults;
    cam->orthoSize = static_cast<float>(pixelPerfectDefaults.refResolutionY)
                     / (2.0f * static_cast<float>(pixelPerfectDefaults.assetsPPU));
    obj.AddComponent<Camera2DFollowComponent>();
    obj.AddComponent<PixelPerfectCamera2DComponent>();
    obj.SetLocalPosition(0.0f, 0.0f, -10.0f);
    return obj;
}

// M94u: 2D グリッドエージェント (plane2D の CharacterController + GridAgent2D)。
// Tilemap は Inspector で割り当てる (空のままだと status は Inactive)
GameObject CreateGridAgent2D(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    CharacterControllerComponent* cc = obj.AddComponent<CharacterControllerComponent>();
    cc->plane2D = true;
    obj.AddComponent<GridAgent2DComponent>();
    return obj;
}

// ---- UI (M51f) ----
// text はシーンに保存されるデータなのでエディタ言語に依存しない英語固定 (メニュー表示とは別物)

namespace {

// M75a: 生成メニューの UI は Unity と同じ既定 (中央アンカー・中央 pivot) で置く。
// RectTransform 構造体の既定 (左上・pivot 0) は旧スクリプト互換用なのでここで上書きする。
// **UIElement より先に**足す — AddComponent はアーキタイプを移すので、後から足すと
// 呼び出し側が握った UIElement のポインタが無効になる
void AddUnityStyleRect(GameObject& obj, float w, float h)
{
    auto* rt = obj.AddComponent<RectTransformComponent>();
    rt->anchorMin = { 0.5f, 0.5f };
    rt->anchorMax = { 0.5f, 0.5f };
    rt->pivot = { 0.5f, 0.5f };
    rt->sizeDelta = { w, h };
}

} // namespace

GameObject CreateUIPanel(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    AddUnityStyleRect(obj, 240.0f, 160.0f);
    auto* el = obj.AddComponent<UIElementComponent>();
    el->kind = 0;
    el->color = { 0.10f, 0.10f, 0.12f, 0.85f }; // 半透明ダーク = メニュー背景の定番
    return obj;
}

GameObject CreateUIImage(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    AddUnityStyleRect(obj, 100.0f, 100.0f);
    auto* el = obj.AddComponent<UIElementComponent>();
    el->kind = 0; // 画像 = kind0 + texture (未割当の間は白い矩形。Inspector か D&D で割り当てる)
    return obj;
}

GameObject CreateUIButton(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    AddUnityStyleRect(obj, 160.0f, 40.0f);
    auto* el = obj.AddComponent<UIElementComponent>();
    el->kind = 2;
    // ラベルは UIRenderer が白固定で描く — 既定色 (白) のままだと白背景に白文字で潰れる
    el->color = { 0.22f, 0.27f, 0.38f, 1.0f };
    el->focusable = 1; // 生成したボタンは既定でパッドナビ候補
    std::snprintf(el->text, sizeof(el->text), "Button");
    // M111g: 文字の書式 (SDF の共通組版)。UIElement のポインタを使い終えてから足す (アーキタイプ移動で無効になる)
    obj.AddComponent<UITextStyleComponent>();
    return obj;
}

GameObject CreateUIText(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    AddUnityStyleRect(obj, 160.0f, 40.0f);
    auto* el = obj.AddComponent<UIElementComponent>();
    el->kind = 1;
    std::snprintf(el->text, sizeof(el->text), "Text");
    obj.AddComponent<UITextStyleComponent>(); // M111g: 上と同じ (フォントは既定 = 空)
    return obj;
}

GameObject CreateUICanvas(EngineContext& ctx, const char* name)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    // 全面ストレッチ。Canvas の矩形は RectTransform に依らず常にキャンバス全面だが (UILayout)、
    // 子を Create したときの親判定と Inspector の解決済み矩形の表示を実体と揃えておく
    auto* rt = obj.AddComponent<RectTransformComponent>();
    rt->anchorMin = { 0.0f, 0.0f };
    rt->anchorMax = { 1.0f, 1.0f };
    rt->pivot = { 0.5f, 0.5f };
    rt->sizeDelta = { 0.0f, 0.0f };
    obj.AddComponent<UICanvasComponent>(); // 基準解像度 0 = project_settings に従う = 既定キャンバスと同じ絵
    return obj;
}

namespace {

// M75e: Layout Group の器 = RectTransform + UILayoutGroup だけ (Unity で空の GameObject に Layout Group を
// 足した形)。背景を持たないので Game ビューでは選択枠 (GameViewWindow) だけが見える。
// 設定は構造体の既定 = Unity で Add Component したときと同じ (Control Child Size off / Force Expand on)
GameObject CreateUILayoutContainer(EngineContext& ctx, const char* name, int kind, float w, float h)
{
    GameObject obj = ctx.scene->CreateGameObjectTracked(name);
    AddUnityStyleRect(obj, w, h);
    obj.AddComponent<UILayoutGroupComponent>()->kind = kind;
    return obj;
}

} // namespace

GameObject CreateUIHorizontalLayout(EngineContext& ctx, const char* name)
{
    return CreateUILayoutContainer(ctx, name, uilayout::kLayoutHorizontal, 400.0f, 100.0f);
}

GameObject CreateUIVerticalLayout(EngineContext& ctx, const char* name)
{
    return CreateUILayoutContainer(ctx, name, uilayout::kLayoutVertical, 160.0f, 300.0f);
}

GameObject CreateUIGridLayout(EngineContext& ctx, const char* name)
{
    return CreateUILayoutContainer(ctx, name, uilayout::kLayoutGrid, 320.0f, 320.0f);
}

// M75f: 子構成込みのウィジェット。構成の正本は Engine 層の uiwidgets::CreateToggle / CreateSlider
// (--ui-demo と UISelfTest のプレハブ往復も同じ関数を通る = EntityRef の張り方が 1 か所で決まる)。
// 子の名前 (Background / Checkmark / Label …) は新しい根の下なので一意化しない
GameObject CreateUIToggle(EngineContext& ctx, const char* name)
{
    return uiwidgets::CreateToggle(*ctx.scene, name, "Toggle");
}

GameObject CreateUISlider(EngineContext& ctx, const char* name)
{
    return uiwidgets::CreateSlider(*ctx.scene, name, uiwidgets::kSliderLeftToRight);
}

// M75g: スクロールとドロップダウン (構成の正本は uiwidgets::CreateScrollbar / CreateScrollView / CreateDropdown)
GameObject CreateUIScrollbar(EngineContext& ctx, const char* name)
{
    return uiwidgets::CreateScrollbar(*ctx.scene, name, uiwidgets::kSliderLeftToRight);
}

GameObject CreateUIScrollView(EngineContext& ctx, const char* name)
{
    return uiwidgets::CreateScrollView(*ctx.scene, name);
}

GameObject CreateUIDropdown(EngineContext& ctx, const char* name)
{
    return uiwidgets::CreateDropdown(*ctx.scene, name);
}

// M111k: 入力欄 (構成の正本は uiwidgets::CreateInputField)。
// 文字のフォントは、プロジェクトのフォントアセットのうち正規化パスの昇順で先頭 (無ければ 0 = 既定フォント)。
// 既定フォントに表が無い構成でも、キャレット位置が描画された字と一致するようにするため (spec D28)
GameObject CreateUIInputField(EngineContext& ctx, const char* name)
{
    AssetID font;
    if (ctx.assetDb != nullptr) {
        font.value = ctx.assetDb->FirstGuidOfType(AssetType::Font);
    }
    return uiwidgets::CreateInputField(*ctx.scene, name, 1.0f, font);
}

GameObject RecordCreate(EngineContext& ctx, Selection& selection, UndoStack& undo, const char* label,
                        const std::function<GameObject()>& make)
{
    undo.BeginRecord(label, selection);
    GameObject obj = make();
    ctx.scene->GetWorld().ApplyStructuralChanges();
    const uint64_t fid = ctx.scene->EnsureFileId(obj.Id());
    selection.SelectOnly(fid);
    undo.CaptureAfter(*ctx.scene, fid);
    undo.EndRecord(selection);
    return obj;
}

namespace {

using Factory = GameObject (*)(EngineContext&, const char*);

// 生成メニュー項目 1 つ。クリックで factory の結果を (parent があれば子として、
// spawnPos があればその位置に) 生成する。
void CreateItem(EngineContext& ctx, Selection& selection, UndoStack& undo, EntityID parent,
                const DirectX::XMFLOAT3* spawnPos, const char* menuLabel, const char* objName,
                Factory factory)
{
    if (ImGui::MenuItem(menuLabel)) {
        const std::string undoLabel = std::string("Create ") + objName;
        RecordCreate(ctx, selection, undo, undoLabel.c_str(), [&] {
            // 兄弟名の一意化 (M48b)。**生成前**に決めるので exclude は不要 (対象はまだ存在しない)。
            // SetParent は遅延なので world.GetParent(obj) はまだ使えず、引数 parent が権威
            const std::string unique = MakeUniqueSiblingName(ctx.scene->GetWorld(), parent, objName,
                                                             /*exclude=*/kNullEntity);
            GameObject obj = factory(ctx, unique.c_str());
            if (!parent.IsNull()) {
                ctx.scene->GetWorld().SetParent(obj.Id(), parent);
            }
            if (spawnPos) {
                obj.SetLocalPosition(spawnPos->x, spawnPos->y, spawnPos->z);
            }
            return obj;
        });
    }
}

// UI 要素の生成項目 (M51f)。汎用 CreateItem と違い spawnPos は使わない (UI の位置は
// LocalTransform ではなく RectTransform)。親指定が無いときは選択中 (primary) が UI ノードなら
// その子にする — Unity で選択中の Canvas の下に UI が生成されるのと同じ感覚。
// M75a: 生成物の RectTransform は basis=0 (親基準) が既定なので、親矩形基準の指定は要らない
void CreateUIItem(EngineContext& ctx, Selection& selection, UndoStack& undo, EntityID parent,
                  const char* menuLabel, const char* objName, Factory factory)
{
    if (!ImGui::MenuItem(menuLabel)) {
        return;
    }
    const std::string undoLabel = std::string("Create ") + objName;
    RecordCreate(ctx, selection, undo, undoLabel.c_str(), [&] {
        World& world = ctx.scene->GetWorld();
        EntityID effParent = parent;
        if (effParent.IsNull()) {
            GameObject sel = ctx.scene->FindByFileId(selection.primary);
            if (sel
                && (world.GetComponent<UIElementComponent>(sel.Id()) != nullptr
                    || world.GetComponent<RectTransformComponent>(sel.Id()) != nullptr
                    || world.GetComponent<UICanvasComponent>(sel.Id()) != nullptr)) {
                effParent = sel.Id();
            }
        }
        const std::string unique =
            MakeUniqueSiblingName(world, effParent, objName, /*exclude=*/kNullEntity);
        GameObject obj = factory(ctx, unique.c_str());
        if (!effParent.IsNull()) {
            world.SetParent(obj.Id(), effParent);
        }
        return obj;
    });
}

} // namespace

void DrawCreateMenuItems(EngineContext& ctx, Selection& selection, UndoStack& undo, EntityID parent,
                         const DirectX::XMFLOAT3* spawnPos)
{
    CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Empty), "GameObject", &CreateEmpty);
    if (ImGui::BeginMenu(Tr(StrId::Create_3DObject))) {
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Cube), "Cube", &CreateCube);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Sphere), "Sphere", &CreateSphere);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Plane), "Plane", &CreatePlane);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Quad), "Quad", &CreateQuad);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Cylinder), "Cylinder", &CreateCylinder);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Capsule), "Capsule", &CreateCapsule);
        if (ImGui::MenuItem(Tr(StrId::Create_Terrain))) {
            if (ctx.assetsRoot.empty()) {
                MYE_LOG_ERROR("[terrain] assets root is empty; cannot create terrain asset");
            } else {
                std::error_code ec;
                const std::wstring terrainDir = ctx.assetsRoot + L"\\terrain";
                std::filesystem::create_directories(terrainDir, ec);
                const std::wstring assetPath = CreateTerrainAsset(ctx, terrainDir, "Terrain");
                if (assetPath.empty()) {
                    MYE_LOG_ERROR("[terrain] failed to create terrain asset under %s",
                                  WideToUtf8(terrainDir).c_str());
                } else {
                    const std::string relUtf8 = TerrainSourceRelUtf8(assetPath, ctx.assetsRoot);
                    if (relUtf8.size() > 63) {
                        MYE_LOG_ERROR(Tr(StrId::Log_TerrainSourceTooLong), relUtf8.c_str());
                    } else {
                        RecordCreate(ctx, selection, undo, "Create Terrain", [&] {
                            World& world = ctx.scene->GetWorld();
                            const std::string unique =
                                MakeUniqueSiblingName(world, parent, "Terrain", kNullEntity);
                            GameObject obj = CreateTerrainEntity(ctx, unique.c_str(), assetPath);
                            if (!parent.IsNull()) {
                                world.SetParent(obj.Id(), parent);
                            }
                            if (spawnPos != nullptr) {
                                obj.SetLocalPosition(spawnPos->x, spawnPos->y, spawnPos->z);
                            }
                            return obj;
                        });
                    }
                }
            }
        }
        ImGui::Separator();
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_NavMeshSurface), "NavMesh Surface",
                   &CreateNavMeshSurface); // M82b
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_NavMeshObstacle), "NavMesh Obstacle",
                   &CreateNavMeshObstacle); // M82f
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_NavMeshModifier), "NavMesh Modifier",
                   &CreateNavMeshModifier); // M82g
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_NavMeshLink), "NavMesh Link",
                   &CreateNavMeshLink); // M82h
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(Tr(StrId::Create_Light))) {
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_DirLight), "Directional Light",
                   &CreateDirectionalLight);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_PointLight), "Point Light",
                   &CreatePointLight);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_SpotLight), "Spot Light",
                   &CreateSpotLight);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(Tr(StrId::Create_UI))) { // M51f
        // M75c: Canvas は選択中の UI の子にしない (入れ子の Canvas は非対応) ので汎用 CreateItem で作る
        CreateItem(ctx, selection, undo, parent, nullptr, Tr(StrId::Create_UICanvas), "Canvas",
                   &CreateUICanvas);
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UIPanel), "Panel", &CreateUIPanel);
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UIImage), "Image", &CreateUIImage);
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UIButton), "Button", &CreateUIButton);
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UIText), "Text", &CreateUIText);
        // M75f: ウィジェット (子構成込み。Undo は根のサブツリーを丸ごと撮る)
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UIToggle), "Toggle",
                     &CreateUIToggle);
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UISlider), "Slider",
                     &CreateUISlider);
        // M75g
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UIScrollbar), "Scrollbar",
                     &CreateUIScrollbar);
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UIScrollView), "Scroll View",
                     &CreateUIScrollView);
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UIDropdown), "Dropdown",
                     &CreateUIDropdown);
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UIInputField), "Input Field",
                     &CreateUIInputField); // M111k
        ImGui::Separator(); // M75e: 自動レイアウトの器
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UIHLayout),
                     "Horizontal Layout Group", &CreateUIHorizontalLayout);
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UIVLayout),
                     "Vertical Layout Group", &CreateUIVerticalLayout);
        CreateUIItem(ctx, selection, undo, parent, Tr(StrId::Create_UIGridLayout),
                     "Grid Layout Group", &CreateUIGridLayout);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(Tr(StrId::Create_Audio))) {
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_AudioSource), "Audio Source",
                   &CreateAudioSource);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_AudioListener), "Audio Listener",
                   &CreateAudioListener);
        ImGui::EndMenu();
    }
    CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Camera), "Camera", &CreateCamera);
    if (ImGui::BeginMenu(Tr(StrId::Create_2D))) { // M94
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Sprite2D), "Sprite", &CreateSprite2D);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Tilemap), "Tilemap", &CreateTilemap);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Light2D), "Light 2D", &CreateLight2D);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Line2D), "Line", &CreateLine2D);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_SpriteShape), "Sprite Shape",
                   &CreateSpriteShape2D);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Effector2D), "Effector 2D",
                   &CreateEffector2D);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_GridAgent2D), "Grid Agent 2D",
                   &CreateGridAgent2D);
        CreateItem(ctx, selection, undo, parent, spawnPos, Tr(StrId::Create_Camera2D), "Camera 2D", &CreateCamera2D);
        ImGui::EndMenu();
    }

    // 部位 (範囲付き、M49)。汎用 CreateItem を使わないのは、右クリック対象 (parent) の
    // メッシュ AABB へ範囲をフィットさせる親依存の初期化があるため
    if (ImGui::MenuItem(Tr(StrId::Create_Part))) {
        RecordCreate(ctx, selection, undo, "Create Part", [&] {
            const std::string unique =
                MakeUniqueSiblingName(ctx.scene->GetWorld(), parent, "Part", /*exclude=*/kNullEntity);
            GameObject obj = ctx.scene->CreateGameObjectTracked(unique.c_str());
            obj.AddComponent<PartComponent>(); // tag = 0 (未分類)。Inspector の combo で選ぶ
            auto* pb = obj.AddComponent<PartBoundsComponent>();
            if (!parent.IsNull()) {
                ctx.scene->GetWorld().SetParent(obj.Id(), parent);
                // 親のメッシュ AABB に箱をフィット。子の変換は恒等のまま作られるので、
                // 親ローカルの AABB 寸法をそのまま center/halfExtents に写せる
                if (const auto* mr =
                        ctx.scene->GetWorld().GetComponent<MeshRendererComponent>(parent)) {
                    if (const Mesh* mesh = ctx.resources->meshes.Get(mr->mesh)) {
                        const DirectX::XMFLOAT3& lo = mesh->aabbMin;
                        const DirectX::XMFLOAT3& hi = mesh->aabbMax;
                        pb->center = { (lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f,
                                       (lo.z + hi.z) * 0.5f };
                        pb->halfExtents = { (hi.x - lo.x) * 0.5f, (hi.y - lo.y) * 0.5f,
                                            (hi.z - lo.z) * 0.5f };
                    }
                }
            }
            if (spawnPos) {
                obj.SetLocalPosition(spawnPos->x, spawnPos->y, spawnPos->z);
            }
            return obj;
        });
    }

    // ラグドール (M60g2)。右クリック対象の SkinnedMesh のスケルトンから階層を組む。
    // 汎用 CreateItem に載せていない理由は 2 つ:
    //   ① 生成物が **1 ルートに収まらない** (SkinnedMesh の直子が骨の数だけ横並びになる)
    //      ので、RecordCreate の「1 ルートを CaptureAfter」では Undo に撮れない。
    //      親のサブツリー差分 (CaptureBefore + CaptureAfter) で 1 回にまとめる
    //   ② 親のスケルトンが解決できないなら項目自体を無効にする (部位の Inspector が
    //      モデル未解決で自由入力へ落ちるのと同じ配慮 — 押せるのに何も出ないのが最悪)
    {
        World& world = ctx.scene->GetWorld();
        const auto* sm =
            parent.IsNull() ? nullptr : world.GetComponent<SkinnedMeshComponent>(parent);
        const SkinnedModel* model =
            (sm && ctx.resources) ? ctx.resources->skinnedModels.Get(sm->model) : nullptr;
        const int bones = model ? ragdoll_build::CountParts(*model) : 0;
        if (ImGui::MenuItem(Tr(StrId::Create_Ragdoll), nullptr, false, bones > 0) && model) {
            const uint64_t fid = ctx.scene->EnsureFileId(parent);
            undo.BeginRecord("Create Ragdoll", selection);
            undo.CaptureBefore(*ctx.scene, fid);
            ragdoll_build::Build(*ctx.scene, parent, *model);
            // 生成物ではなく **SkinnedMesh 自身**を選ぶ。骨は横並びで「代表」が無いし、
            // 直後に触りたいのは Ragdoll.active (= SkinnedMesh 側の札) だから
            selection.SelectOnly(fid);
            undo.CaptureAfter(*ctx.scene, fid);
            undo.EndRecord(selection);
        }
        if (bones <= 0) {
            ImGui::TextDisabled("%s", Tr(StrId::Create_RagdollNoSkin));
        }
    }
}

} // namespace mye
