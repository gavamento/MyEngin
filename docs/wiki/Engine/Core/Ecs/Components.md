# Core/Ecs/Components — 組み込みコンポーネントの索引

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h)、[`Components.cpp`](../../../../../src/Engine/Core/Ecs/Components.cpp) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4（Object Model）、§11.2（規則 3：宣言時初期化）、§11.3（ワールド状態ハッシュ） |
| 確認したコミット | `2863e97` |

## 1. 役割

エンジンに最初から入っているコンポーネント 106 種の定義（`Components.h`）と、その登録（`Components.cpp` の `RegisterBuiltinComponents`）を持つ。登録によって各型の TypeId、名前、既定値の書き込み関数、フィールドのメタデータ（リフレクション）が `ComponentRegistry` に入る。シリアライザ、ワールドハッシュ、Inspector、スクリプトの汎用フィールド API は、このメタデータを通してコンポーネントを読む。

次は受け持たない。

- コンポーネントの保管とクエリ → `World`、`Archetype`（[README.md](README.md)、[World.md](World.md)）
- コンポーネントを動かすシステム → Engine 層の各モジュール（各ページの「参照するファイル」）
- GameLogic.dll のスクリプト状態の型。こちらは実行時に動的に登録する（`kComponentScriptState`）

このページは索引である。各コンポーネントのフィールドは、分野別のページにある。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h) | 107 個の構造体（登録する 106 種と、要素型 `AIPercept`）、番号の名前空間（`lighttype::`、`collidershape::` など）、`IsEntityActive` と `RegisterBuiltinComponents` の宣言 |
| [`Components.cpp`](../../../../../src/Engine/Core/Ecs/Components.cpp) | `IsEntityActive` の実装と、`RegisterBuiltinComponents` の中の 106 回の `RegisterComponent<T>` 呼び出し。配列の要素を登録する補助関数（`AnimatorParamField`、`Light2DPointField` など）と補助マクロ（`MYE_PERCEPT_SLOT`、`MYE_PATROL_POINT` など） |

### 分野別のページ

| ページ | 型の数 | 内容 |
|---|---|---|
| [基本と描画](Components-基本と描画.md) | 28 | エンティティの名前・変換・階層、メッシュ・カメラ・ライト、環境と描画設定、タグと入力の結び付け。 |
| [パーティクルとエフェクト](Components-パーティクルとエフェクト.md) | 7 | パーティクル、合成エフェクト、手触り（Feel）、かき乱しフィールド。 |
| [物理](Components-物理.md) | 16 | コライダー、剛体、関節、車両、ロープ、空力・浮力、破壊。 |
| [アニメーション](Components-アニメーション.md) | 6 | アニメーター、スキニング、部位（ソケット）、2 ボーン IK。 |
| [UI](Components-UI.md) | 17 | ゲーム内 UI の要素、RectTransform、レイアウト、ウィジェット、イベント配線。 |
| [オーディオと音響](Components-オーディオと音響.md) | 10 | 音の再生、音響伝播、音で動くエージェント、合成音。 |
| [AI とナビゲーション](Components-AIとナビゲーション.md) | 10 | NavMesh、知覚、ビヘイビアツリー、巡回路。 |
| [2D](Components-2D.md) | 13 | 2D スプライト、タイルマップ、2D ライト、2D 物理の補助、2D カメラ。 |

## 3. 全体図

```mermaid
flowchart LR
    W["World::World()"]
    EID["EngineIndexDump.cpp<br>(Editor)"]
    RB["RegisterBuiltinComponents()"]
    RC["RegisterComponent (型ごと)"]
    CR["ComponentRegistry::Register"]
    ST["T::sTypeId"]
    DESC["ComponentDesc<br>name / flags / fields"]
    SER["SceneSerializer"]
    WH["WorldHasher"]
    INS["InspectorWindow"]
    W --> RB
    EID --> RB
    RB -->|"106 回、固定順"| RC
    RC --> CR
    CR --> DESC
    RC --> ST
    DESC --> SER
    DESC --> WH
    DESC --> INS
```

## 4. 主要な型

### 4.1 コンポーネントの規約

`Components.h` 冒頭のコメントと `RegisterComponent` の `static_assert` が次を課す。

- trivially copyable な POD であること。ECS の列は `memcpy` で移動するため。
- 全メンバーを宣言時に初期化すること（§11.2 規則 3）。
- `XMMATRIX` や `XMVECTOR` のようなアライン付きの型を入れない。`XMFLOAT*` を使う。
- `alignof(T) <= 16`。
- 各型は `static inline ComponentTypeId sTypeId = kInvalidComponentType;` を持ち、登録時に TypeId が書き込まれる。

### 4.2 コンポーネントのフラグ（`ComponentFlags`、`ComponentRegistry.h`）

| フラグ | 値 | 意味 | 使う側（Grep で確認） |
|---|---|---|---|
| `kComponentNoSerialize` | 1 << 0 | シーンに保存しない派生値 | シリアライザ、`WorldHasher`（ハッシュからも外す） |
| `kComponentScriptState` | 1 << 1 | GameLogic.dll のスクリプト状態。組み込み型では使わない | スクリプトホスト |
| `kComponentHidden` | 1 << 2 | Inspector の Add Component 一覧に出さない | `InspectorWindow.cpp`、`EditorComponentCatalog.cpp` |
| `kComponentNoHash` | 1 << 3 | ワールドハッシュに入れない | `WorldHasher.cpp` |
| `kComponentUiAux` | 1 << 4 | ゲーム内 UI の脇役。`uilayout::IsUiOnlyEntity` の判定に使う | UI レイアウト |

### 4.3 フィールドのフラグ（`FieldFlags`、`Reflection.h`）

| フラグ | 値 | 意味 |
|---|---|---|
| `kFieldReadOnly` | 1 << 0 | Inspector で編集できない |
| `kFieldNoSerialize` | 1 << 1 | 保存しない。ハッシュからも外れる |
| `kFieldHidden` | 1 << 2 | Inspector に出さない |
| `kFieldNoHash` | 1 << 3 | 保存するがハッシュに入れない（M79 sub-05） |

`WorldHasher.cpp` は、`kComponentNoSerialize` か `kComponentNoHash` の付いた型を丸ごと飛ばし、`kFieldNoSerialize` か `kFieldNoHash` の付いたフィールドを飛ばす。

### 4.4 登録の書き方

```cpp
RegisterComponent<LocalTransform>("LocalTransform", {
    MYE_JP("位置", MYE_FIELD(LocalTransform, position, Float3)),
    MYE_JP("回転", MYE_FIELD(LocalTransform, rotation, Quat)),
    MYE_JP("サイズ", MYE_FIELD(LocalTransform, scale, Float3)),
});
```

| マクロ | 用途 |
|---|---|
| `MYE_FIELD(T, member, ftype)` | フラグなし |
| `MYE_FIELD_FLAGS(T, member, ftype, fflags)` | フィールドのフラグ付き |
| `MYE_FIELD_RANGE(T, member, ftype, lo, hi)` | Inspector のスライダとクランプの範囲付き |
| `MYE_FIELD_TIP(T, member, ftype, tip)` | ツールチップ付き |
| `MYE_JP(jp, ...)` | Inspector の日本語表示名を後から付ける（M47c） |

フィールドの `name`（メンバー名の文字列）はシーン JSON のキーであり、DLL リロード時の移行のキーでもある。表示名は別の欄 `displayName` に入れる。

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元（Grep で確認） |
|---|---|---|
| `RegisterBuiltinComponents()` | 関数内 static の `registered` で 2 回目以降は何もしない → 106 型を固定順に登録 | `World::World()`、`EngineIndexDump.cpp`、多数の SelfTest |
| `RegisterComponent<T>(name, fields, flags)` | `ComponentDesc` を作る（`nameHash = HashStr(name)`、`size`、`align`、placement new で既定値を書く `construct`）→ `Register` → `T::sTypeId` に書く | `RegisterBuiltinComponents` |
| `IsEntityActive(world, e)` | 自分から親へ辿り、`ActiveComponent::enabled == false` が 1 つでもあれば `false` | Engine 層と Editor の 41 ファイル（`.cpp`） |

`ComponentRegistry::Register` は、同じ名前ハッシュが登録済みならその TypeId を返す。新しい型なら `descs_` の末尾に足し、その添字を TypeId にする（[README.md](README.md)）。

## 6. 処理の流れ

```mermaid
sequenceDiagram
    participant W as "World"
    participant RB as "RegisterBuiltinComponents"
    participant CR as "ComponentRegistry"
    W->>RB: コンストラクタで呼ぶ
    alt 2 回目以降
        RB-->>W: 何もしない
    else 初回
        loop 106 型（登録順）
            RB->>CR: Register(desc)
            CR-->>RB: TypeId = descs_ の添字
            RB->>RB: T::sTypeId = TypeId
        end
    end
    W->>W: baseTypes_ = Name, LocalTransform,<br>WorldMatrix, Hierarchy
```

`World` は登録の直後に、`NameComponent`、`LocalTransform`、`WorldMatrixComponent`、`HierarchyComponent` からなる基本アーキタイプを作る。すべてのエンティティはこの 4 つを必ず持つ。

## 7. アルゴリズム解説

### 7.1 登録順と TypeId

TypeId は登録順に 0 から振られる。`RegisterBuiltinComponents` 冒頭のコメントが規則を定めている。

```cpp
// 登録順 = TypeId。順序を変えるとシーン互換とリプレイ互換が壊れるため、
// 追加は必ず末尾に行うこと。
```

順序を固定するために、登録は static 初期化子ではなくこの関数の中で行う（`ComponentRegistry.h` のコメント）。static 初期化の順序は翻訳単位をまたぐと決まらないためである。

型やフィールドを足したときの版の扱いも、同じコメントにある。

| 変更 | ワールドハッシュ | 対応 |
|---|---|---|
| 末尾に opt-in の型を足す（無ければ何もしない） | 既存シーンでは変わらない。持つエンティティがいないため | `ReplayFile` の版は上げない |
| 既存の型の末尾にフィールドを足す | ハッシュ対象の型なら変わる | `.rep` は毎回録り直す使い捨てなので版は上げない。生バイトが伸びるので `kSimSnapshotVersion` を上げる |

`kSimSnapshotVersion` は確認時点で 82（[`SimSnapshot.h`](../../../../../src/Engine/Engine/Replay/SimSnapshot.h)）。

### 7.2 `IsEntityActive` の祖先走査

```cpp
for (EntityID cur = e; !cur.IsNull(); cur = world.GetParent(cur)) {
    const auto* a = world.GetComponent<ActiveComponent>(cur);
    if (a != nullptr && !a->enabled) {
        return false;
    }
}
return true;
```

計算量は階層の深さに比例する。ソースのコメントによると次の理由がある。

- 自分しか見ないと、親を無効にしたときシミュレーション（スクリプト、衝突、物理、パーティクル）は止まるのに、子の `MeshRendererComponent` だけ描かれ続ける。
- 親子の循環は `World::ApplySetParent` が拒否するので、走査は必ず終わる。
- 全エンティティが `HierarchyComponent` を持つので、親を引く処理は常にヒットする。ルート直下なら `Active` を 1 回、`Hierarchy` を 1 回引くだけで済む。

## 8. 全 TypeId の一覧

フラグは接頭辞 kComponent を省いて書く。「欄」はヘッダで宣言したメンバーの数（登録しない欄を含む）。

| TypeId | 登録名 | 型 | フラグ | 欄 |
|---|---|---|---|---|
| 0 | `Name` | [`NameComponent`](Components-基本と描画.md#namecomponent) | — | 1 |
| 1 | `LocalTransform` | [`LocalTransform`](Components-基本と描画.md#localtransform) | — | 3 |
| 2 | `WorldMatrix` | [`WorldMatrixComponent`](Components-基本と描画.md#worldmatrixcomponent) | NoSerialize、Hidden | 1 |
| 3 | `Hierarchy` | [`HierarchyComponent`](Components-基本と描画.md#hierarchycomponent) | NoSerialize、Hidden | 5 |
| 4 | `MeshRenderer` | [`MeshRendererComponent`](Components-基本と描画.md#meshrenderercomponent) | — | 2 |
| 5 | `Camera` | [`CameraComponent`](Components-基本と描画.md#cameracomponent) | — | 6 |
| 6 | `Light` | [`LightComponent`](Components-基本と描画.md#lightcomponent) | — | 9 |
| 7 | `FileId` | [`FileIdComponent`](Components-基本と描画.md#fileidcomponent) | NoSerialize、Hidden | 1 |
| 8 | `ParticleEmitter` | [`ParticleEmitterComponent`](Components-パーティクルとエフェクト.md#particleemittercomponent) | — | 65 |
| 9 | `Collider` | [`ColliderComponent`](Components-物理.md#collidercomponent) | — | 14 |
| 10 | `Active` | [`ActiveComponent`](Components-基本と描画.md#activecomponent) | — | 1 |
| 11 | `PrefabInstance` | [`PrefabInstanceComponent`](Components-基本と描画.md#prefabinstancecomponent) | Hidden | 2 |
| 12 | `PrefabLink` | [`PrefabLinkComponent`](Components-基本と描画.md#prefablinkcomponent) | Hidden | 1 |
| 13 | `Animator` | [`AnimatorComponent`](Components-アニメーション.md#animatorcomponent) | — | 5 |
| 14 | `SkinnedMesh` | [`SkinnedMeshComponent`](Components-アニメーション.md#skinnedmeshcomponent) | NoHash | 21 |
| 15 | `Rigidbody` | [`RigidbodyComponent`](Components-物理.md#rigidbodycomponent) | — | 19 |
| 16 | `UIElement` | [`UIElementComponent`](Components-UI.md#uielementcomponent) | NoHash、UiAux | 18 |
| 17 | `AnimatorController` | [`AnimatorControllerComponent`](Components-アニメーション.md#animatorcontrollercomponent) | — | 15 |
| 18 | `ConstantForce` | [`ConstantForceComponent`](Components-物理.md#constantforcecomponent) | — | 3 |
| 19 | `SpringJoint` | [`SpringJointComponent`](Components-物理.md#springjointcomponent) | — | 4 |
| 20 | `CharacterController` | [`CharacterControllerComponent`](Components-物理.md#charactercontrollercomponent) | — | 22 |
| 21 | `SpriteRenderer` | [`SpriteRendererComponent`](Components-基本と描画.md#spriterenderercomponent) | NoHash | 4 |
| 22 | `TrailRenderer` | [`TrailRendererComponent`](Components-基本と描画.md#trailrenderercomponent) | NoHash | 6 |
| 23 | `TextMesh` | [`TextMeshComponent`](Components-基本と描画.md#textmeshcomponent) | NoHash | 4 |
| 24 | `Skybox` | [`SkyboxComponent`](Components-基本と描画.md#skyboxcomponent) | NoHash | 10 |
| 25 | `Fog` | [`FogComponent`](Components-基本と描画.md#fogcomponent) | NoHash | 9 |
| 26 | `CameraPostFx` | [`CameraPostFxComponent`](Components-基本と描画.md#camerapostfxcomponent) | NoHash | 36 |
| 27 | `Effect` | [`EffectComponent`](Components-パーティクルとエフェクト.md#effectcomponent) | — | 6 |
| 28 | `AudioListener` | [`AudioListenerComponent`](Components-オーディオと音響.md#audiolistenercomponent) | NoHash | 1 |
| 29 | `AudioSource` | [`AudioSourceComponent`](Components-オーディオと音響.md#audiosourcecomponent) | NoHash | 15 |
| 30 | `Part` | [`PartComponent`](Components-アニメーション.md#partcomponent) | — | 3 |
| 31 | `PartBounds` | [`PartBoundsComponent`](Components-アニメーション.md#partboundscomponent) | — | 3 |
| 32 | `PlayerInput` | [`PlayerInputComponent`](Components-基本と描画.md#playerinputcomponent) | — | 6 |
| 33 | `Terrain` | [`TerrainComponent`](Components-基本と描画.md#terraincomponent) | NoHash | 7 |
| 34 | `Decal` | [`DecalComponent`](Components-基本と描画.md#decalcomponent) | NoHash | 10 |
| 35 | `ReflectionProbe` | [`ReflectionProbeComponent`](Components-基本と描画.md#reflectionprobecomponent) | NoHash | 6 |
| 36 | `PhysicsEnvironment` | [`PhysicsEnvironmentComponent`](Components-物理.md#physicsenvironmentcomponent) | — | 9 |
| 37 | `Aero` | [`AeroComponent`](Components-物理.md#aerocomponent) | — | 9 |
| 38 | `Buoyancy` | [`BuoyancyComponent`](Components-物理.md#buoyancycomponent) | — | 3 |
| 39 | `AeroSurface` | [`AeroSurfaceComponent`](Components-物理.md#aerosurfacecomponent) | — | 7 |
| 40 | `Joint` | [`JointComponent`](Components-物理.md#jointcomponent) | — | 16 |
| 41 | `Ragdoll` | [`RagdollComponent`](Components-物理.md#ragdollcomponent) | — | 1 |
| 42 | `Wheel` | [`WheelComponent`](Components-物理.md#wheelcomponent) | — | 15 |
| 43 | `Vehicle` | [`VehicleComponent`](Components-物理.md#vehiclecomponent) | — | 6 |
| 44 | `Rope` | [`RopeComponent`](Components-物理.md#ropecomponent) | — | 9 |
| 45 | `AcousticVolume` | [`AcousticVolumeComponent`](Components-オーディオと音響.md#acousticvolumecomponent) | — | 9 |
| 46 | `AcousticEmitter` | [`AcousticEmitterComponent`](Components-オーディオと音響.md#acousticemittercomponent) | — | 10 |
| 47 | `AcousticListener` | [`AcousticListenerComponent`](Components-オーディオと音響.md#acousticlistenercomponent) | — | 8 |
| 48 | `LightSeeker` | [`LightSeekerComponent`](Components-オーディオと音響.md#lightseekercomponent) | — | 5 |
| 49 | `AgentBrain` | [`AgentBrainComponent`](Components-オーディオと音響.md#agentbraincomponent) | — | 13 |
| 50 | `AcousticAudio` | [`AcousticAudioComponent`](Components-オーディオと音響.md#acousticaudiocomponent) | NoHash | 23 |
| 51 | `WaveSound` | [`WaveSoundComponent`](Components-オーディオと音響.md#wavesoundcomponent) | NoHash | 1 |
| 52 | `RectTransform` | [`RectTransformComponent`](Components-UI.md#recttransformcomponent) | NoHash、UiAux | 8 |
| 53 | `UICanvas` | [`UICanvasComponent`](Components-UI.md#uicanvascomponent) | NoHash、UiAux | 5 |
| 54 | `UILayoutGroup` | [`UILayoutGroupComponent`](Components-UI.md#uilayoutgroupcomponent) | NoHash、UiAux | 14 |
| 55 | `UILayoutElement` | [`UILayoutElementComponent`](Components-UI.md#uilayoutelementcomponent) | NoHash、UiAux | 8 |
| 56 | `UIContentSizeFitter` | [`UIContentSizeFitterComponent`](Components-UI.md#uicontentsizefittercomponent) | NoHash、UiAux | 2 |
| 57 | `UISelectable` | [`UISelectableComponent`](Components-UI.md#uiselectablecomponent) | NoHash、UiAux | 18 |
| 58 | `UIToggle` | [`UIToggleComponent`](Components-UI.md#uitogglecomponent) | UiAux | 3 |
| 59 | `UISlider` | [`UISliderComponent`](Components-UI.md#uislidercomponent) | UiAux | 8 |
| 60 | `UIToggleGroup` | [`UIToggleGroupComponent`](Components-UI.md#uitogglegroupcomponent) | NoHash、UiAux | 1 |
| 61 | `ModalSound` | [`ModalSoundComponent`](Components-オーディオと音響.md#modalsoundcomponent) | NoHash | 7 |
| 62 | `Tag` | [`TagComponent`](Components-基本と描画.md#tagcomponent) | NoSerialize、Hidden | 1 |
| 63 | `WaterWave` | [`WaterWaveComponent`](Components-基本と描画.md#waterwavecomponent) | — | 34 |
| 64 | `Destructible` | [`DestructibleComponent`](Components-物理.md#destructiblecomponent) | — | 13 |
| 65 | `FracturePiece` | [`FracturePieceComponent`](Components-物理.md#fracturepiececomponent) | — | 6 |
| 66 | `RayTracing` | [`RayTracingComponent`](Components-基本と描画.md#raytracingcomponent) | NoHash | 2 |
| 67 | `UIScrollbar` | [`UIScrollbarComponent`](Components-UI.md#uiscrollbarcomponent) | UiAux | 6 |
| 68 | `UIScrollRect` | [`UIScrollRectComponent`](Components-UI.md#uiscrollrectcomponent) | UiAux | 16 |
| 69 | `UIDropdown` | [`UIDropdownComponent`](Components-UI.md#uidropdowncomponent) | UiAux | 13 |
| 70 | `UIDropdownItem` | [`UIDropdownItemComponent`](Components-UI.md#uidropdownitemcomponent) | NoHash、UiAux | 3 |
| 71 | `NavMeshSurface` | [`NavMeshSurfaceComponent`](Components-AIとナビゲーション.md#navmeshsurfacecomponent) | — | 26 |
| 72 | `NavMeshAgent` | [`NavMeshAgentComponent`](Components-AIとナビゲーション.md#navmeshagentcomponent) | — | 26 |
| 73 | `NavMeshObstacle` | [`NavMeshObstacleComponent`](Components-AIとナビゲーション.md#navmeshobstaclecomponent) | — | 6 |
| 74 | `NavMeshModifier` | [`NavMeshModifierComponent`](Components-AIとナビゲーション.md#navmeshmodifiercomponent) | — | 3 |
| 75 | `NavMeshLink` | [`NavMeshLinkComponent`](Components-AIとナビゲーション.md#navmeshlinkcomponent) | — | 8 |
| 76 | `AIPerception` | [`AIPerceptionComponent`](Components-AIとナビゲーション.md#aiperceptioncomponent) | — | 32 |
| 77 | `AIStimulusSource` | [`AIStimulusSourceComponent`](Components-AIとナビゲーション.md#aistimulussourcecomponent) | — | 5 |
| 78 | `BehaviorTree` | [`BehaviorTreeComponent`](Components-AIとナビゲーション.md#behaviortreecomponent) | — | 8 |
| 79 | `PatrolRoute` | [`PatrolRouteComponent`](Components-AIとナビゲーション.md#patrolroutecomponent) | — | 4 |
| 80 | `TwoBoneIK` | [`TwoBoneIKComponent`](Components-アニメーション.md#twoboneikcomponent) | — | 6 |
| 81 | `Sprite2D` | [`Sprite2DComponent`](Components-2D.md#sprite2dcomponent) | NoHash | 12 |
| 82 | `SortingGroup2D` | [`SortingGroup2DComponent`](Components-2D.md#sortinggroup2dcomponent) | NoHash | 2 |
| 83 | `SpriteMask2D` | [`SpriteMask2DComponent`](Components-2D.md#spritemask2dcomponent) | NoHash | 6 |
| 84 | `Tilemap` | [`TilemapComponent`](Components-2D.md#tilemapcomponent) | — | 6 |
| 85 | `Light2D` | [`Light2DComponent`](Components-2D.md#light2dcomponent) | NoHash | 16 |
| 86 | `ShadowCaster2D` | [`ShadowCaster2DComponent`](Components-2D.md#shadowcaster2dcomponent) | NoHash | 5 |
| 87 | `Parallax2D` | [`Parallax2DComponent`](Components-2D.md#parallax2dcomponent) | NoHash | 4 |
| 88 | `Line2D` | [`Line2DComponent`](Components-2D.md#line2dcomponent) | NoHash | 9 |
| 89 | `SpriteShape2D` | [`SpriteShape2DComponent`](Components-2D.md#spriteshape2dcomponent) | — | 9 |
| 90 | `Effector2D` | [`Effector2DComponent`](Components-2D.md#effector2dcomponent) | — | 8 |
| 91 | `GridAgent2D` | [`GridAgent2DComponent`](Components-2D.md#gridagent2dcomponent) | — | 17 |
| 92 | `Camera2DFollow` | [`Camera2DFollowComponent`](Components-2D.md#camera2dfollowcomponent) | — | 10 |
| 93 | `PixelPerfectCamera2D` | [`PixelPerfectCamera2DComponent`](Components-2D.md#pixelperfectcamera2dcomponent) | NoHash | 5 |
| 94 | `FeelTrigger` | [`FeelTriggerComponent`](Components-パーティクルとエフェクト.md#feeltriggercomponent) | — | 7 |
| 95 | `SpringFollow` | [`SpringFollowComponent`](Components-パーティクルとエフェクト.md#springfollowcomponent) | — | 7 |
| 96 | `DisturbanceField` | [`DisturbanceFieldComponent`](Components-パーティクルとエフェクト.md#disturbancefieldcomponent) | — | 40 |
| 97 | `DisturbanceSource` | [`DisturbanceSourceComponent`](Components-パーティクルとエフェクト.md#disturbancesourcecomponent) | — | 11 |
| 98 | `DisturbancePusher` | [`DisturbancePusherComponent`](Components-パーティクルとエフェクト.md#disturbancepushercomponent) | — | 2 |
| 99 | `CharacterInput` | [`CharacterInputComponent`](Components-基本と描画.md#characterinputcomponent) | — | 15 |
| 100 | `RenderCulling` | [`RenderCullingComponent`](Components-基本と描画.md#rendercullingcomponent) | NoHash | 3 |
| 101 | `CameraOwner` | [`CameraOwnerComponent`](Components-基本と描画.md#cameraownercomponent) | NoHash | 1 |
| 102 | `RenderGroup` | [`RenderGroupComponent`](Components-基本と描画.md#rendergroupcomponent) | NoHash | 1 |
| 103 | `UITextStyle` | [`UITextStyleComponent`](Components-UI.md#uitextstylecomponent) | NoHash、UiAux | 17 |
| 104 | `UIInputField` | [`UIInputFieldComponent`](Components-UI.md#uiinputfieldcomponent) | UiAux | 19 |
| 105 | `UIEvents` | [`UIEventsComponent`](Components-UI.md#uieventscomponent) | NoHash、UiAux | 1 |

## 9. 前提と落とし穴

- **登録順を変えない。新しい型は末尾に足す。** TypeId がずれると、シーンとリプレイの互換が壊れる。
- **既存の型にフィールドを足すときは末尾に足す。** `.rep` とスナップショットが生バイトの並びに依存する。足したら `kSimSnapshotVersion` を上げる。
- **ハッシュ対象かどうかは「シミュレーションの状態を動かすか」で決める。** 速度や `LocalTransform` を動かす型はハッシュ対象、描画専用や出力専用（オーディオなど）は `kComponentNoHash`。各登録の直前のコメントに理由が書いてある。
- **★入力のミラー欄に `kFieldNoSerialize` を付けてはいけない。** `WorldHasher` は NoSerialize のフィールドをハッシュから外すので、入力がハッシュに入らなくなる（`PlayerInputComponent` の登録コメント）。
- **明示パディングを残す。** `pad`、`reserved` などの欄は、ハッシュやスナップショットの生バイトに未初期化のバイトを残さないためにある。
- **`RegisterBuiltinComponents` は何度呼んでもよい。** 2 回目以降は何もしない。SelfTest は `sTypeId` を解決するために呼ぶ。
- **ヘッダの宣言順と TypeId は一致しない。** たとえば `AnimatorControllerComponent` はヘッダでは UI 群の後にあるが、TypeId は登録順で決まる。
- **`FeelTriggerComponent` と `SpringFollowComponent` のヘッダのコメントに「GitHub 側では 81 / 82」とある。** 確認したコミットでの TypeId は 94 / 95 で、81 / 82 は `Sprite2D` / `SortingGroup2D` である。別系統の履歴との違いを書き残したものと読めるが、詳細は未確認。

## 10. テスト

TypeId の値そのものを固定している検査がある（Grep で確認）。

| テスト | 固定している TypeId |
|---|---|
| [`AcousticAudioSelfTest.cpp`](../../../../../src/Engine/Engine/Audio/Spatial/AcousticAudioSelfTest.cpp) | `AcousticAudio` = 50 |
| [`Sprite2DAssetSelfTest.cpp`](../../../../../src/Engine/Engine/Rendering/Sprite2D/Sprite2DAssetSelfTest.cpp) | `Sprite2D` = 81、`SortingGroup2D` = 82、`SpriteMask2D` = 83、`Light2D` = 85、`ShadowCaster2D` = 86、`Parallax2D` = 87 |
| [`TilemapSelfTest.cpp`](../../../../../src/Engine/Engine/Tilemap/TilemapSelfTest.cpp) | `Tilemap` = 84 |
| [`Line2DSelfTest.cpp`](../../../../../src/Engine/Engine/Rendering/Sprite2D/Line2DSelfTest.cpp) | `Line2D` = 88 |
| [`SpriteShapeSelfTest.cpp`](../../../../../src/Engine/Engine/Rendering/Sprite2D/SpriteShapeSelfTest.cpp) | `SpriteShape2D` = 89 |
| [`PhysicsSelfTest.cpp`](../../../../../src/Engine/Engine/Physics/Rigid/PhysicsSelfTest.cpp) | `Effector2D` = 90 |
| [`GridNav2DSelfTest.cpp`](../../../../../src/Engine/Engine/Navigation/GridNav2DSelfTest.cpp) | `GridAgent2D` = 91 |
| [`Camera2DFollowSelfTest.cpp`](../../../../../src/Engine/Engine/Rendering/Camera2DFollowSelfTest.cpp) | `Camera2DFollow` = 92、`PixelPerfectCamera2D` = 93 |
| [`CharacterInputSelfTest.cpp`](../../../../../src/Engine/Engine/Loop/CharacterInputSelfTest.cpp) | `CharacterInput` = 99 |

コンポーネントの追加・削除・アーキタイプ移動は [`EcsSelfTest.cpp`](../../../../../src/Engine/Core/Ecs/EcsSelfTest.cpp) が `LocalTransform`、`MeshRendererComponent`、`CameraComponent` などを使って確かめる（[README.md](README.md)）。

## 11. 関連

- [README.md](README.md) — ECS 全体、`ComponentRegistry`、リフレクション
- [World.md](World.md) — 保管とスナップショット
- [Engine/Engine/Replay](../../Engine/Replay/README.md) — `WorldHasher`、`SimSnapshot`
- [Engine/Engine/Scene](../../Engine/Scene/README.md) — シリアライザ
- [Core/Util](../Util/README.md) — `HashStr`、`FieldToJson`
