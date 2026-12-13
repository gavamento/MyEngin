#pragma once
#include <functional>

#include <DirectXMath.h>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Engine/Scene/GameObject.h"

namespace mye {

struct EngineContext;
struct Selection;
class UndoStack;

// 組み込みプリミティブ / オブジェクトのファクトリ。生成した GameObject を返す
// (Undo・選択・親子付けは呼び出し側 or DrawCreateMenuItems が行う)。
GameObject CreateEmpty(EngineContext& ctx, const char* name);
GameObject CreateCube(EngineContext& ctx, const char* name);
GameObject CreateSphere(EngineContext& ctx, const char* name);
GameObject CreatePlane(EngineContext& ctx, const char* name);
GameObject CreateQuad(EngineContext& ctx, const char* name);
GameObject CreateCylinder(EngineContext& ctx, const char* name);
GameObject CreateCapsule(EngineContext& ctx, const char* name);
GameObject CreateNavMeshSurface(EngineContext& ctx, const char* name);   // M82b
GameObject CreateNavMeshObstacle(EngineContext& ctx, const char* name);  // M82f
GameObject CreateNavMeshModifier(EngineContext& ctx, const char* name);  // M82g
GameObject CreateNavMeshLink(EngineContext& ctx, const char* name);      // M82h
GameObject CreateDirectionalLight(EngineContext& ctx, const char* name);
GameObject CreatePointLight(EngineContext& ctx, const char* name);
GameObject CreateSpotLight(EngineContext& ctx, const char* name);
GameObject CreateCamera(EngineContext& ctx, const char* name);
GameObject CreateAudioSource(EngineContext& ctx, const char* name);   // M45e
GameObject CreateAudioListener(EngineContext& ctx, const char* name); // M45e
GameObject CreateSprite2D(EngineContext& ctx, const char* name);      // M94
GameObject CreateUIPanel(EngineContext& ctx, const char* name);       // M51f
GameObject CreateUIImage(EngineContext& ctx, const char* name);       // M51f
GameObject CreateUIButton(EngineContext& ctx, const char* name);      // M51f
GameObject CreateUIText(EngineContext& ctx, const char* name);        // M51f
GameObject CreateUICanvas(EngineContext& ctx, const char* name);      // M75c
GameObject CreateUIHorizontalLayout(EngineContext& ctx, const char* name); // M75e
GameObject CreateUIVerticalLayout(EngineContext& ctx, const char* name);   // M75e
GameObject CreateUIGridLayout(EngineContext& ctx, const char* name);       // M75e
GameObject CreateUIToggle(EngineContext& ctx, const char* name);           // M75f (子構成込み)
GameObject CreateUISlider(EngineContext& ctx, const char* name);           // M75f (子構成込み)
GameObject CreateUIScrollbar(EngineContext& ctx, const char* name);        // M75g (子構成込み)
GameObject CreateUIScrollView(EngineContext& ctx, const char* name);       // M75g (子構成込み)
GameObject CreateUIDropdown(EngineContext& ctx, const char* name);         // M75g (子構成込み)
GameObject CreateUIInputField(EngineContext& ctx, const char* name);       // M111k (子構成込み)

// 生成操作を 1 つの Undo エントリとして記録し、生成物を選択する。
GameObject RecordCreate(EngineContext& ctx, Selection& selection, UndoStack& undo, const char* label,
                        const std::function<GameObject()>& make);

// Unity 風の生成メニュー項目一式を発行する (呼び出し側の BeginPopup / BeginMenu 内で呼ぶ)。
// parent が非 null なら生成物をその子にする。spawnPos が非 null なら生成物をその位置に置く
// (SceneView 右クリック = クリック地点の地面。省略時は既定位置 = 原点)。
void DrawCreateMenuItems(EngineContext& ctx, Selection& selection, UndoStack& undo,
                         EntityID parent = kNullEntity,
                         const DirectX::XMFLOAT3* spawnPos = nullptr);

} // namespace mye
