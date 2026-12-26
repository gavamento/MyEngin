# 組み込みコンポーネント — 基本と描画

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h)、[`Components.cpp`](../../../../../src/Engine/Core/Ecs/Components.cpp) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4（Object Model）、§11.2 |
| 確認したコミット | `2863e97` |

## 1. 役割

エンティティの名前・変換・階層、メッシュ・カメラ・ライト、環境と描画設定、タグと入力の結び付け。索引と登録順の説明は [Components.md](Components.md) にある。

## 2. 表の読み方

- 「登録」列は `RegisterBuiltinComponents` での `FieldType` と、付いている `FieldFlags`（接頭辞 kField を省いて書く）。`MYE_FIELD_RANGE` の範囲は「範囲 下限〜上限」と書く。
- 「未登録」はリフレクションに載らない欄。保存されず、ワールドハッシュにも Inspector にも出ない（明示パディングや実行時の値）。
- 「要素ごとに補助関数・マクロで登録」は、配列の各要素に `point0`、`param0` のような名前を付けて別々の `FieldDesc` にしている欄。
- 「意味」列は、Inspector の日本語表示名（`MYE_JP`）と、ヘッダのコメントを写したもの。長いコメントは途中で切っている（末尾が「…」）。
- 引用（`>`）は、型の直前に書かれたヘッダのコメント。
- 「参照するファイル」は、型名を Grep して見つかったファイル（拡張子を除く）。SelfTest、デモ（`Demo/`）、シリアライザ、`Prefab`、`WorldHasher`、`EngineApiTable` のような全型を扱う汎用の処理は除いた。読み書きの区別はしていない。

## 3. 一覧

| 型 | 登録名 | TypeId | 欄の数 |
|---|---|---|---|
| [`NameComponent`](#namecomponent) | `Name` | 0 | 1 |
| [`LocalTransform`](#localtransform) | `LocalTransform` | 1 | 3 |
| [`WorldMatrixComponent`](#worldmatrixcomponent) | `WorldMatrix` | 2 | 1 |
| [`HierarchyComponent`](#hierarchycomponent) | `Hierarchy` | 3 | 5 |
| [`FileIdComponent`](#fileidcomponent) | `FileId` | 7 | 1 |
| [`ActiveComponent`](#activecomponent) | `Active` | 10 | 1 |
| [`PrefabInstanceComponent`](#prefabinstancecomponent) | `PrefabInstance` | 11 | 2 |
| [`PrefabLinkComponent`](#prefablinkcomponent) | `PrefabLink` | 12 | 1 |
| [`TagComponent`](#tagcomponent) | `Tag` | 62 | 1 |
| [`PlayerInputComponent`](#playerinputcomponent) | `PlayerInput` | 32 | 6 |
| [`CharacterInputComponent`](#characterinputcomponent) | `CharacterInput` | 99 | 15 |
| [`MeshRendererComponent`](#meshrenderercomponent) | `MeshRenderer` | 4 | 2 |
| [`CameraComponent`](#cameracomponent) | `Camera` | 5 | 6 |
| [`LightComponent`](#lightcomponent) | `Light` | 6 | 9 |
| [`SpriteRendererComponent`](#spriterenderercomponent) | `SpriteRenderer` | 21 | 4 |
| [`TrailRendererComponent`](#trailrenderercomponent) | `TrailRenderer` | 22 | 6 |
| [`TextMeshComponent`](#textmeshcomponent) | `TextMesh` | 23 | 4 |
| [`SkyboxComponent`](#skyboxcomponent) | `Skybox` | 24 | 10 |
| [`FogComponent`](#fogcomponent) | `Fog` | 25 | 9 |
| [`CameraPostFxComponent`](#camerapostfxcomponent) | `CameraPostFx` | 26 | 36 |
| [`TerrainComponent`](#terraincomponent) | `Terrain` | 33 | 7 |
| [`DecalComponent`](#decalcomponent) | `Decal` | 34 | 10 |
| [`ReflectionProbeComponent`](#reflectionprobecomponent) | `ReflectionProbe` | 35 | 6 |
| [`WaterWaveComponent`](#waterwavecomponent) | `WaterWave` | 63 | 34 |
| [`RayTracingComponent`](#raytracingcomponent) | `RayTracing` | 66 | 2 |
| [`RenderCullingComponent`](#rendercullingcomponent) | `RenderCulling` | 100 | 3 |
| [`CameraOwnerComponent`](#cameraownercomponent) | `CameraOwner` | 101 | 1 |
| [`RenderGroupComponent`](#rendergroupcomponent) | `RenderGroup` | 102 | 1 |

## 4. 各コンポーネント

### `NameComponent`

- 登録名 `Name`、TypeId 0、フラグ なし
- 参照するファイル（Grep）: `AudioSourceSystem`、`EntityNaming`、`Scene`、`UILayout`、`World`。Editor の 8 ファイル

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `value` | `char[64]` | `{}` | `String64` | 値 |

### `LocalTransform`

- 登録名 `LocalTransform`、TypeId 1、フラグ なし
- 参照するファイル（Grep）: `AnimatorController`、`BehaviorTreeSystem`、`Camera2DFollow`、`CharacterInputSystem`、`ComputeDemoSwarm`、`EngineAPI`、`EngineLoop`、`FbxLoader`、`FootIkSystem`、`FractureBuilder` ほか 25 件。Editor の 15 ファイル

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `position` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 位置 |
| `rotation` | `DirectX::XMFLOAT4` | `{ 0.0f, 0.0f, 0.0f, 1.0f }` | `Quat` | 回転。クォータニオン (x,y,z,w) |
| `scale` | `DirectX::XMFLOAT3` | `{ 1.0f, 1.0f, 1.0f }` | `Float3` | サイズ |

### `WorldMatrixComponent`

- 登録名 `WorldMatrix`、TypeId 2、フラグ kComponentNoSerialize、kComponentHidden
- 参照するファイル（Grep）: `AcousticDebugDraw`、`AcousticField`、`AgentSystem`、`AnimatorController`、`AudioSourceSystem`、`BehaviorTreeSystem`、`CameraSelect`、`CollisionSystem`、`CpuParticleBackend`、`DisturbanceParams` ほか 24 件。Editor の 8 ファイル

> TransformSystem が毎 tick 再計算する派生値 (シリアライズ対象外)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `value` | `DirectX::XMFLOAT4X4` | `{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }` | `Float4x4` ReadOnly、NoSerialize | 値 |

### `HierarchyComponent`

- 登録名 `Hierarchy`、TypeId 3、フラグ kComponentNoSerialize、kComponentHidden
- 参照するファイル（Grep）: `CharacterInputSystem`、`EntityNaming`、`FractureBuilder`、`HierarchyWalk`、`Parts`、`PerceptionSystem`、`Ragdoll`、`RenderSystem`、`SpringFollowSystem`、`TransformSystem` ほか 3 件。Editor の 3 ファイル

> 親子関係 (engine_spec.md 4.4)。書き換えは World::SetParent 経由のみ (直接編集すると子リスト/深度の整合が壊れる)。depth は TransformSystem の再構築で更新される

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `parent` | `EntityID` | `kNullEntity` | `EntityRef` ReadOnly、NoSerialize | 親 |
| `firstChild` | `EntityID` | `kNullEntity` | `EntityRef` Hidden、NoSerialize | 最初の子 |
| `nextSibling` | `EntityID` | `kNullEntity` | `EntityRef` Hidden、NoSerialize | 次の兄弟 |
| `depth` | `uint32_t` | `0` | `UInt32` ReadOnly、NoSerialize | 階層の深さ |
| `pad` | `uint32_t` | `0` | 未登録 | 明示パディング (ハッシュ対象になるため未初期化バイトを残さない) |

### `FileIdComponent`

- 登録名 `FileId`、TypeId 7、フラグ kComponentNoSerialize、kComponentHidden
- 参照するファイル（Grep）: `Scene`、`UILayout`。Editor の 6 ファイル

> シーンファイル上の永続 ID (engine_spec.md 8.3 の差分適用で使用)。 保存時に未割り当てなら Scene の nextFileId から採番される

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `value` | `uint64_t` | `0` | `UInt64` ReadOnly、NoSerialize | 値 |

### `ActiveComponent`

- 登録名 `Active`、TypeId 10、フラグ なし
- 参照するファイル（Grep）: `ModalAudio`、`UILayout`。Editor の 1 ファイル
- 登録箇所のコメント: M10: 無ければ有効扱い

> 有効/無効フラグ (M10)。**このコンポーネントが無ければ有効**。 enabled==false で自身**と子孫すべて**を sim (スクリプト/衝突/物理/パーティクル) と描画から外す。 ★**階層に伝播する** (M64b)。判定の実体と、自エンティティだけを見てはいけない理由は IsEntityActive (Components.cpp)。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `enabled` | `bool` | `true` | `Bool` | 有効 |

### `PrefabInstanceComponent`

- 登録名 `PrefabInstance`、TypeId 11、フラグ kComponentHidden
- 参照するファイル（Grep）: `UILayout`。Editor の 2 ファイル
- 登録箇所のコメント: M13: プレハブタグ。純データ (どのシステムにも参加しない = sim 非影響)。 kComponentHidden で Inspector の Add/一覧から隠すが、シリアライズ+ハッシュはされる。

> インスタンスの **ルートのみ** に付く。元 .prefab.json をパスハッシュで指す (PrefabLibrary のキー = PrefabInstanceComponent.prefabHash)。 **無ければプレハブインスタンスでない**。 シリアライズ+ハッシュ対象だが、どのシステムにも参加しない純データタグ (sim 非影響)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `prefabHash` | `uint64_t` | `0` | `UInt64` ReadOnly | プレハブハッシュ |
| `outerLocalId` | `uint64_t` | `0` | `UInt64` ReadOnly | 外側ローカル ID。M48c: 入れ子インスタンスのルートが「外側ベースのどのエントリか」を指す localId。 0 = 入れ子でない (シーンに直接配置)。**PrefabLink.localId とはドメインが違う** — 入れ子ルートの PrefabLink は内側ベースのドメイン (常に 1) なので、外側での位置を 記録する場… |

### `PrefabLinkComponent`

- 登録名 `PrefabLink`、TypeId 12、フラグ kComponentHidden
- 参照するファイル（Grep）: `Parts`、`UILayout`。Editor の 1 ファイル

> インスタンス内の **全エンティティ** に付く。プレハブ内ローカル fileId (localId) を保持し、 ベースとのオーバーライド diff / 伝播に使う。所属インスタンスのルートは親を上に辿り、 最初に PrefabInstanceComponent を持つ祖先 (= 自身含む)。rootFileId を持たないため、 複製 (CloneSubtree) しても壊れない (localId はそのまま流用でよい)。 **入れ子 (M48c): localId は「自分が直接所属するインスタンスのベース」のドメインの値**。 内側インスタンスのメンバは内側ベースの番号を持ち、外側の連番では上書きされない

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `localId` | `uint64_t` | `0` | `UInt64` ReadOnly | ローカル ID |

### `TagComponent`

- 登録名 `Tag`、TypeId 62、フラグ kComponentNoSerialize、kComponentHidden
- 参照するファイル（Grep）: `BehaviorTreeLibrary`、`EngineAPI`、`FxStackAsset`、`SurfaceOverride`、`Tags`、`UILayout`。Editor の 2 ファイル
- 登録箇所のコメント: 汎用タグ (TypeId=62、**末尾 append**)。M60′ の Cloth/SoftBody の見込みはこれで 63/64 へ下がる。 ★NoSerialize + Hidden = 「ECS のコンポーネントとしては保存も表示もしない」。FileId / Hierarchy と同じく**シリアライザが特別扱いする**型で、エンティティ直下キー "tagMask" と して読み書きする (SceneSerializer の WriteEntity / ApplyTagMask)。この扱いにしないと 「mask=0 のコンポーネント」と「コンポーネント無し」が別物になり (JSON に空箱が残り、 存在自体が #nameHash として畳まれる)、Inspector の常時表示のタグ欄を触って戻しただけで シーンとハッシュに差分が出る。 ★hash 対象であることは変わらない — スクリプトが HasTag / FindEntitiesWithTag で分岐する sim 入力なので、WorldHasher がエンティティ単位で明示的に畳む (mask != 0 のときだけ)。 汎用ループ任せにできないぶん、TagSelfTest の「タグ変更でハッシュが変わる」検査が砦。 ★Inspector は名前欄の直下のタグ欄で出す (InspectorWindow::DrawTagRow) — コンポーネント 一覧と Add Component からは Hidden で自動的に外れる

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `mask` | `uint64_t` | `0` | `UInt64` | タグ。bit i = タグ i を持つ |

### `PlayerInputComponent`

- 登録名 `PlayerInput`、TypeId 32、フラグ なし
- 参照するファイル（Grep）: `Input`、`InputActions`、`LocalPlayerDemo`、`PlayerInputSystem`、`TickRunner`
- 登録箇所のコメント: M52g: 入力レーンの結び付け。**hash 対象** — レーンごとのアクション評価結果を ワールドハッシュに載せること自体が目的 (Components.h の理由 1)。  ★ミラー 5 本に kFieldNoSerialize を**付けてはいけない**: WorldHasher は NoSerialize フィールドをハッシュから除外する (WorldHasher.cpp) ので、 付けた瞬間に「毎 tick 書いているのにハッシュに 1 ビットも出ない」= 被覆ゼロになる。 代償としてシーン JSON に tick 限りの入力値が載るが、次の tick で上書きされる 派生値なので実害は無い (ReadOnly で編集は塞いである)

> 「このエンティティはどのプレイヤーの入力で動くか」。`playerIndex` 以外は **エンジン (PlayerInputSystem) が毎 tick 上書きする読み取り専用ミラー**で、 アクションマップ (assets\input\actions.json) をそのレーンの入力で評価した結果を写す。  なぜミラーを ECS に置くのか (2 つとも効いている): 1. **ハッシュ被覆**。アクション状態は ECS の外にある tick 限りの一時値なので、入力を レーン化しただけではワールドハッシュに 1 ビットも現れない = replay_verify が レーンの配線を検査できない (記録側と検証側で対称に壊れて一致してしまう)。 ミラーを登録フィールドにすると「レーン 1 がレーン 0 を読んでいる」類の配線ミスが その tick のハッシュ差として必ず出る。 2. **ABI を増やさずにスクリプトから読める**。v11 の GetComponentField (名前ハッシュで 任意コンポーネントの登録フィールドを引く汎用スロット) がそのまま使える。 レーン別の専用スロット (GetActionForPlayer 等) は M52i の ABI v13 へ束ねる (M48h / M51h と同じ「bump は 1 マイルストーン 1 回」運用)。  参照は**アクション名ではなく index** で行う: 名前で持つと固定長文字列表が要るうえ、 actions.json を並べ替えるたびにシーンが壊れる。index は actions.json の定義順 (= ProjectSettings の表示順) そのもの。定義が無い index は 0 / false になる。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `playerIndex` | `int32_t` | `0` | `Int32` | プレイヤー番号。読むレーン (0..kMaxPlayers-1)。作者が設定する唯一の値 |
| `connected` | `bool` | `false` | `Bool` ReadOnly | 接続。以下はエンジンが毎 tick 書く (Inspector では読み取り専用)  そのレーンに入力源があるか。レーン 0 はキーボード/マウスがあるので常に true、 レーン n>0 は XInput スロット n の接続状態そのもの |
| `axes` | `DirectX::XMFLOAT4` | `{ 0.0f, 0.0f, 0.0f, 0.0f }` | `Float4` ReadOnly | 軸 0-3。軸 index 0..3 の値 [-1,+1] |
| `heldBits` | `uint32_t` | `0` | `UInt32` ReadOnly | 押下中ビット。アクション index 0..31 の held (bit i = actions[i]) |
| `pressedBits` | `uint32_t` | `0` | `UInt32` ReadOnly | 押した瞬間ビット。同 pressed (この tick で押された) |
| `releasedBits` | `uint32_t` | `0` | `UInt32` ReadOnly | 離した瞬間ビット。同 released |

### `CharacterInputComponent`

- 登録名 `CharacterInput`、TypeId 99、フラグ なし
- 参照するファイル（Grep）: `CharacterInputSystem`、`SimSnapshot`

> スクリプトを書かずにプレイヤーを動かす口: 入力レーン playerIndex のキーと actions.json の軸 / アクションを読み、 同じエンティティの CharacterController の moveInput / jumpSpeed へ毎 tick 書く (CharacterInputSystem)。 CharacterController が無ければ何もしない。 入力は 2 系統の合成: 直接キー (key*。このコンポーネントが持つ) と、名前で引く actions.json の軸 / アクション (パッドと先行入力はこちら)。**両方が既定で有効**なので、キーを完全に別のものへ移すときは軸名も空にする (空の名前 = その系統を使わない)。 スクリプト層より前に書くので、同じ tick にスクリプトが CharacterMove / CharacterJump を呼べばそちらが勝つ。 NavMeshAgent / GridAgent2D / Agent / ルートモーションも後段で moveInput を書くので、併用するとそちらが勝つ。 hash 対象 (jumpKeyWasDown はエンジンが書く sim 状態)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `mode` | `int32_t` | `charinputmode::kWorldAxes3D` | `Int32` | 移動方式 |
| `playerIndex` | `int32_t` | `0` | `Int32` | プレイヤー番号。入力レーン。範囲外 (負 / playerCount 以上) は無入力 |
| `moveSpeed` | `float` | `4.0f` | `Float` 範囲 0.0〜50.0 | 移動速度 (m/s)。[m/s] |
| `jumpSpeed` | `float` | `5.0f` | `Float` 範囲 0.0〜50.0 | ジャンプ初速 (m/s)。[m/s] ジャンプの初速。0 以下 = ジャンプしない |
| `turnSpeedDeg` | `float` | `720.0f` | `Float` | 旋回速度 (度/秒)。[度/秒] kCameraRelative3D だけ: 進む方へ向く速さ。0 以下 = 向きを変えない |
| `cameraEntity` | `EntityID` | `kNullEntity` | `EntityRef` | 基準カメラ。kCameraRelative3D の基準。無効ならシーンの主カメラ |
| `keyForward` | `int32_t` | `charinputkey::kDefaultForward` | `Int32` | 前進キー。仮想キーコード [1,255]。それ以外 = 割り当てなし |
| `keyBack` | `int32_t` | `charinputkey::kDefaultBack` | `Int32` | 後退キー |
| `keyLeft` | `int32_t` | `charinputkey::kDefaultLeft` | `Int32` | 左キー |
| `keyRight` | `int32_t` | `charinputkey::kDefaultRight` | `Int32` | 右キー |
| `keyJump` | `int32_t` | `charinputkey::kDefaultJump` | `Int32` | ジャンプキー |
| `moveXAxis` | `char[64]` | `"MoveX"` | `String64` | 左右の軸名。actions.json の軸の名前 (左右) |
| `moveYAxis` | `char[64]` | `"MoveY"` | `String64` | 前後の軸名。同上 (前後) |
| `jumpAction` | `char[64]` | `"Jump"` | `String64` | ジャンプのアクション名。actions.json のアクションの名前 |
| `jumpKeyWasDown` | `uint32_t` | `0` | `UInt32` ReadOnly、Hidden | ジャンプキーの前回の状態。前回の評価で keyJump が押されていたか (エンジンが書く。押した瞬間の検出用) |

### `MeshRendererComponent`

- 登録名 `MeshRenderer`、TypeId 4、フラグ なし
- 参照するファイル（Grep）: `FbxLoader`、`FractureBuilder`、`GhostTrack`、`ModalAudio`、`ModelLoader`、`PickingPass`、`RenderSystem`。Editor の 7 ファイル

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `mesh` | `AssetID` | `{}` | `AssetRef` | メッシュ |
| `material` | `AssetID` | `{}` | `AssetRef` | マテリアル |

### `CameraComponent`

- 登録名 `Camera`、TypeId 5、フラグ なし
- 参照するファイル（Grep）: `AudioSourceSystem`、`Camera2DFollow`、`CameraSelect`、`CharacterInputSystem`、`FrustumCull`、`PixelPerfect2D`、`RenderSystem`、`SimSnapshot`、`UILayout`。Editor の 7 ファイル

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `fovYDeg` | `float` | `60.0f` | `Float` | 視野角 (度) |
| `nearZ` | `float` | `0.1f` | `Float` | ニアクリップ |
| `farZ` | `float` | `1000.0f` | `Float` | ファークリップ |
| `isPrimary` | `bool` | `true` | `Bool` | メインカメラ |
| `orthographic` | `bool` | `false` | `Bool` | 正射影。true: 正射影 (視野角は無視)。2D 横スクロール用 |
| `orthoSize` | `float` | `5.0f` | `Float` | 正射影の半高。正射影の半高 (ワールド単位)。半幅は orthoSize × アスペクト比 |

### `LightComponent`

- 登録名 `Light`、TypeId 6、フラグ なし
- 参照するファイル（Grep）: `AgentSystem`、`LightSelection`、`RenderSystem`、`RenderTypes`、`WatcherLightTool`。Editor の 4 ファイル

> ライト (spec 6.2)。向きはエンティティの前方 (+Z)、位置はワールド行列から取る。 type は lighttype:: の番号

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `color` | `DirectX::XMFLOAT3` | `{ 1.0f, 1.0f, 1.0f }` | `Float3` | 色 |
| `intensity` | `float` | `1.0f` | `Float` | 強度 |
| `ambient` | `DirectX::XMFLOAT3` | `{ 0.15f, 0.16f, 0.18f }` | `Float3` | 環境光 |
| `type` | `int32_t` | `lighttype::kDirectional` | `Int32` | 種類 |
| `range` | `float` | `15.0f` | `Float` | 範囲。Point/Spot: 減衰半径 |
| `spotInnerDeg` | `float` | `25.0f` | `Float` | スポット内角 (度)。Spot: フル強度の内角 (度) |
| `spotOuterDeg` | `float` | `35.0f` | `Float` | スポット外角 (度)。Spot: 減衰端の外角 (度) |
| `castShadow` | `bool` | `false` | `Bool` | 影を落とす。M54b: 影を落とすか。 対象は**局所ライト (点/スポット)** — 平行光の影は既存の CSM が常に担当する。 |
| `safeRadius` | `float` | `0.0f` | `Float` | 安全半径。完成したゲーム用光の水平安全半径。0 は通常照明 (敵に影響しない)。 |

### `SpriteRendererComponent`

- 登録名 `SpriteRenderer`、TypeId 21、フラグ kComponentNoHash
- 参照するファイル（Grep）: `VfxRenderer`。Editor の 2 ファイル
- 登録箇所のコメント: M29c: スプライト/トレイル/3D テキスト。描画専用なので **kComponentNoHash**。 serialize はされる

> ワールド空間のテクスチャ付き板。**無ければ何も描かない** (opt-in)。描画専用なので **kComponentNoHash**。VfxRenderer が 透明メッシュの後・パーティクルの前に描く (透明メッシュとの相互ソートはしない)。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `texture` | `AssetID` | `{}` | `AssetRef` | テクスチャ。空 = 白 (単色板) |
| `color` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 1.0f }` | `Color` | 色 |
| `size` | `DirectX::XMFLOAT2` | `{ 1.0f, 1.0f }` | `Float2` | サイズ。ワールド単位 (幅, 高さ) |
| `billboardMode` | `int32_t` | `0` | `Int32` | ビルボード。0=Billboard(常にカメラ正対) 1=BillboardY(ヨーのみ) 2=World(姿勢基底) |

### `TrailRendererComponent`

- 登録名 `TrailRenderer`、TypeId 22、フラグ kComponentNoHash
- 参照するファイル（Grep）: `EffectSystem`、`VfxRenderer`

> 移動軌跡のリボン。**無ければ何も描かない** (opt-in)。描画専用 = **kComponentNoHash**。 点列はコンポーネント外 (VfxRenderer の TrailStore) に常駐し、tick 側で蓄積される (Render 側で蓄積すると SceneView/GameView の多重描画で多重サンプルされるため)。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `duration` | `float` | `0.5f` | `Float` 範囲 0.02〜30.0 | 継続時間。点の寿命 (秒) |
| `width` | `float` | `0.2f` | `Float` 範囲 0.001〜10.0 | 幅。リボン幅 (新しい端。古い端へ 0 にテーパ) |
| `colorBegin` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 1.0f }` | `Color` | 開始色。新しい端 |
| `colorEnd` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 0.0f }` | `Color` | 終了色。古い端 |
| `minVertexDistance` | `float` | `0.05f` | `Float` 範囲 0.001〜10.0 | 頂点の最小間隔。この距離以上動いたら点を追加 |
| `emitting` | `bool` | `true` | `Bool` | 放出中。false = 新規点の追加停止 (既存点は寿命で消える) |

### `TextMeshComponent`

- 登録名 `TextMesh`、TypeId 23、フラグ kComponentNoHash
- 参照するファイル（Grep）: `VfxRenderer`。Editor の 1 ファイル

> ワールド空間の中央揃え単一行テキスト。**無ければ何も描かない** (opt-in)。描画専用 = **kComponentNoHash**。フォントは UIRenderer の埋め込み 8x8 アトラスを共有。 スクリプトからは ABI SetTextMeshText で文字列を設定できる (非 hash なので sim 安全)。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `text` | `char[256]` | `"Text"` | `String256` | テキスト。UTF-8 (M34 で日本語対応 + 256B 化) |
| `fontScale` | `float` | `1.0f` | `Float` 範囲 0.05〜50.0 | 文字サイズ。1.0 で行高 ≈ 0.3 ワールド単位 |
| `color` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 1.0f }` | `Color` | 色 |
| `billboardMode` | `int32_t` | `0` | `Int32` | ビルボード。SpriteRenderer と同じ enum |

### `SkyboxComponent`

- 登録名 `Skybox`、TypeId 24、フラグ kComponentNoHash
- 参照するファイル（Grep）: `RenderSystem`、`RenderTypes`
- 登録箇所のコメント: M29d: スカイボックス/フォグ。描画専用なので **kComponentNoHash** (末尾にフィールドを 足してもハッシュは変わらない)

> 背景の空。シーン内の **最初の active な 1 個** (entity.index 最小) を使用 (isPrimary カメラ前例)。 **無ければ clearColor 背景** (opt-in)。描画専用 = **kComponentNoHash**。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `mode` | `int32_t` | `0` | `Int32` | モード。0=Gradient 1=Cubemap 2=Panoramic (M38b / M76: SkyboxPass の skybox_cubemap / skybox_panoramic + DDS cubemap / 2D パノラマ画像 + RtPasses/EnvMapBaker の環境サンプル)。 テクスチャ形式 (Cube… |
| `topColor` | `DirectX::XMFLOAT4` | `{ 0.24f, 0.42f, 0.83f, 1.0f }` | `Color` | 上の色。天頂 |
| `horizonColor` | `DirectX::XMFLOAT4` | `{ 0.74f, 0.81f, 0.90f, 1.0f }` | `Color` | 地平線の色。地平線 |
| `bottomColor` | `DirectX::XMFLOAT4` | `{ 0.28f, 0.25f, 0.22f, 1.0f }` | `Color` | 下の色。地面方向 |
| `cubemapTexture` | `AssetID` | `{}` | `AssetRef` | テクスチャ。mode=1,2 用のテクスチャ (DDS cubemap または PNG/JPG/DDS 2D パノラマ) |
| `starDensity` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | 星の密度。2026-09-14: 手続きの星空 + 環境光の切り離し (末尾 append。既定 = 星なし + 空で環境光)  星は gradient モードだけに描く (テクスチャは絵そのものが空なので足さない)。 starDensity が 0 ならシェーダは星の分岐に入らない 星のあるセルの割合 (0..1) |
| `starBrightness` | `float` | `1.0f` | `Float` 範囲 0.0〜20.0 | 星の明るさ。星の明るさ (リニア HDR。1 を超えるとブルームで滲む) |
| `starTwinkle` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | 星の瞬き。瞬きの深さ (0 = 静止 / 1 = 暗い瞬間に 0 まで落ちる) |
| `starCells` | `int32_t` | `180` | `Int32` 範囲 1.0〜1024.0 | 星の細かさ。キューブ 1 面あたりの分割数 (多いほど星が小さく細かい。1..1024 に丸める) |
| `lighting` | `bool` | `true` | `Bool` | 環境光に使う。true = 空の色から IBL を焼いて環境光に使う (既定、M38c)。 false = 背景に描くだけで、ライトの ambient (定数アンビエント) を残す。 ★暗いゲームでほぼ黒の空を置くと、true のままでは環境光まで黒い空に置き換わって世界の下地が消える |

### `FogComponent`

- 登録名 `Fog`、TypeId 25、フラグ kComponentNoHash
- 参照するファイル（Grep）: `RenderSystem`

> 距離フォグ。シーン内の **最初の active な 1 個** を使用。**無ければフォグ無し** (opt-in)。 描画専用 = **kComponentNoHash**。不透明+透明メッシュ (forward/deferred 両パス) と、 パーティクル / VFX (スプライト・トレイル・3D テキスト) の各シェーダが同じ式で掛ける。 スカイボックスには掛からない (空に ApplyFog を掛けない規約。skybox.hlsl)。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `mode` | `int32_t` | `0` | `Int32` | モード。0=Linear (start..end) 1=Exp (1-e^-ρd) 2=Exp2 (1-e^-(ρd)²) |
| `color` | `DirectX::XMFLOAT4` | `{ 0.65f, 0.70f, 0.75f, 1.0f }` | `Color` | 色 |
| `density` | `float` | `0.02f` | `Float` 範囲 0.0〜1.0 | 濃度。Exp/Exp2 用 |
| `start` | `float` | `10.0f` | `Float` | 開始。Linear 用 |
| `end` | `float` | `80.0f` | `Float` | 終了。Linear 用 |
| `heightFalloff` | `float` | `0.0f` | `Float` 範囲 0.0〜4.0 | 高度減衰。M43a: ハイトフォグ + 太陽インスキャッタ (末尾 append。既定 = 恒等)  高度による密度の指数減衰係数 (0 = 高さ一様) |
| `baseHeight` | `float` | `0.0f` | `Float` | 基準高度。密度基準の高さ (これより上で薄くなる) |
| `inscatterIntensity` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | インスキャッタ強度。太陽方向へのフォグ色寄せ (0 = 無効) |
| `inscatterPower` | `float` | `8.0f` | `Float` 範囲 1.0〜64.0 | インスキャッタ指数。寄せの鋭さ (大きいほど太陽周辺に集中) |

### `CameraPostFxComponent`

- 登録名 `CameraPostFx`、TypeId 26、フラグ kComponentNoHash
- 参照するファイル（Grep）: `FroxelPass`、`LookOverride`、`PostProcess`、`RenderSystem`。Editor の 3 ファイル
- 登録箇所のコメント: M29e: カメラ別ポストプロセス。描画専用なので **kComponentNoHash** (末尾にフィールドを 足してもハッシュは変わらない)

> シーンカメラに付けて既存 PostProcess::Settings をシーンオーサリングする。 **無ければグローバル設定 (renderSystem.postFxSettings) のまま** (opt-in)。 描画専用 = **kComponentNoHash** (末尾にフィールドを足してもハッシュは変わらない)。 SceneView のエディタカメラ (CameraOverride) には 適用されない (エディタ操作視界は不変)。enablePostFx=false 時は無視される。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `exposure` | `float` | `1.0f` | `Float` 範囲 0.0〜16.0 | 露出。トーンマップ前の露出倍率 |
| `tonemapMode` | `int32_t` | `1` | `Int32` | トーンマップ。0=Passthrough 1=ACES 2=Reinhard |
| `bloomOn` | `bool` | `true` | `Bool` | ブルーム |
| `bloomThreshold` | `float` | `1.0f` | `Float` | ブルームしきい値。bright-pass しきい値 (輝度) |
| `bloomIntensity` | `float` | `0.6f` | `Float` | ブルーム強度。合成強度 |
| `fxaaOn` | `bool` | `true` | `Bool` | FXAA |
| `chromAberration` | `float` | `0.0f` | `Float` 範囲 0.0〜0.05 | 色収差。M32d: 追加ポスト効果 (末尾 append。既定 = 無効)  色収差 (UV スケール、0=off) |
| `vignetteIntensity` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | ビネット強度。周辺減光 (0=off) |
| `vignetteRadius` | `float` | `0.75f` | `Float` 範囲 0.0〜1.0 | ビネット半径。減光開始半径 (0..1) |
| `saturation` | `float` | `1.0f` | `Float` 範囲 0.0〜4.0 | 彩度。彩度 (1=変化なし) |
| `contrast` | `float` | `1.0f` | `Float` 範囲 0.0〜4.0 | コントラスト。コントラスト (1=変化なし) |
| `colorFilter` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 1.0f }` | `Color` | カラーフィルタ。乗算カラーフィルタ |
| `ssaoRadius` | `float` | `0.8f` | `Float` 範囲 0.05〜4.0 | SSAO 半径。M40d: SSAO パラメータ (Deferred のみ。末尾 append)  サンプル半球の半径 (ワールド単位) |
| `ssaoIntensity` | `float` | `1.0f` | `Float` 範囲 0.0〜4.0 | SSAO 強度。遮蔽の効き (0=off 相当) |
| `godrayIntensity` | `float` | `0.0f` | `Float` 範囲 0.0〜4.0 | ゴッドレイ強度。M43b: スクリーンスペースゴッドレイ (末尾 append)  空マスクの明るさ倍率 (0=off) |
| `godrayDecay` | `float` | `0.95f` | `Float` 範囲 0.5〜0.999 | ゴッドレイ減衰。放射ブラーのタップ毎減衰 |
| `lutTexture` | `AssetID` | `{}` | `AssetRef` | LUT テクスチャ。M44a: カラーグレーディング LUT (末尾 append)  256x16 ストリップ (sRGB off でロードされる) |
| `lutIntensity` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | LUT 強度。0=off / 1=LUT 全適用 |
| `autoExposure` | `bool` | `false` | `Bool` | 自動露出。M44b: 自動露出 (末尾 append)  輝度ヒストグラム → 露出適応 |
| `aeSpeed` | `float` | `3.0f` | `Float` 範囲 0.1〜20.0 | 自動露出の追従速度。適応速度 (1/s) |
| `aeMin` | `float` | `0.25f` | `Float` 範囲 0.01〜1.0 | 自動露出の下限。露出倍率の下限 |
| `aeMax` | `float` | `4.0f` | `Float` 範囲 1.0〜16.0 | 自動露出の上限。上限 |
| `dofFocusDistance` | `float` | `10.0f` | `Float` 範囲 0.1〜500.0 | 被写界深度: 合焦距離。M44c: 被写界深度 (末尾 append)  焦点距離 (ビュー空間 z) |
| `dofFocusRange` | `float` | `5.0f` | `Float` 範囲 0.1〜100.0 | 被写界深度: 合焦幅。焦点面からボケが最大に達するまでの距離 |
| `dofMaxRadius` | `float` | `0.0f` | `Float` 範囲 0.0〜32.0 | 被写界深度: 最大ボケ半径。最大ボケ半径 (px、0=off) |
| `motionBlurIntensity` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | モーションブラー強度。M44d: カメラモーションブラー (末尾 append)  0=off (SceneView は常に強制 0) |
| `mbMaxPixels` | `float` | `16.0f` | `Float` 範囲 1.0〜64.0 | モーションブラー最大画素。速度クランプ (px) |
| `taaOn` | `bool` | `false` | `Bool` | TAA。M55d: TAA (末尾 append)  **Deferred 専用** — 画面速度が GBuffer RT4 にしか無いため。Forward では カメラジッタごと無効化する (TAA 無しでジッタだけ載ると画面が揺れるだけになる) |
| `taaFeedback` | `float` | `0.9f` | `Float` 範囲 0.0〜0.95 | TAA 履歴の残し率。履歴の残し率 [0,0.95]。大きいほど滑らかで残像も増える |
| `ssrOn` | `bool` | `false` | `Bool` | SSR。M56d: SSR (末尾 append)  **Deferred 専用** — GBuffer と HZB (min-Z ピラミッド) が前提。 ssrMaxRoughness 以上の粗さの面には厳密に 0 を足す (= その面は IBL のまま) |
| `ssrMaxRoughness` | `float` | `0.6f` | `Float` 範囲 0.0〜1.0 | SSR 最大粗さ。これを超える粗さの面は反射しない (RT 反射と同じ既定値) |
| `ssrIntensity` | `float` | `1.0f` | `Float` 範囲 0.0〜2.0 | SSR 強度。1 = IBL スペキュラをちょうど反射で置き換える |
| `froxelOn` | `bool` | `false` | `Bool` | ボリュメトリック霧。M57c: フロクセル・ボリュメトリック (末尾 append)  ★既定 0 = 恒等。1 にすると不透明 / 透明 / 地形 / スカイ / パーティクルの全部に 合成され、同時に **ゴッドレイが自動 off** になる (フォグの三重計上の解消。M57d) |
| `froxelDensity` | `float` | `0.02f` | `Float` 範囲 0.0〜0.5 | 霧の密度。基準の消散係数 σ_t [1/m] (高度スケール前) |
| `froxelAnisotropy` | `float` | `0.3f` | `Float` 範囲 -0.9〜0.9 | 霧の異方性。HG 位相関数の g (>0 = 前方散乱 = 光源側が明るい) |
| `fxStack` | `AssetID` | `{}` | `AssetRef` | エフェクトスタック。M78c: プロジェクトポスト／コンピュートスタック (末尾 append)  *.fxstack.json の AssetRef。null = ユーザーパスなし (既存シーン互換)。 描画専用 (kComponentNoHash と同じコンポーネント内) なので WorldHash は変わらない |

### `TerrainComponent`

- 登録名 `Terrain`、TypeId 33、フラグ kComponentNoHash
- 参照するファイル（Grep）: `EngineLoop`、`RenderSystem`、`SimSnapshot`、`TerrainPass`、`TerrainSystem`。Editor の 2 ファイル
- 登録箇所のコメント: M58b: 地形。**kComponentNoHash** — 地形は描画専用レーン。ハイトフィールドを sim に入れる地形コリジョンは Collider (shape=4) 側が持つ

> **描画専用 (kComponentNoHash)** — 地形は sim / ワールドハッシュに 1 バイトも触らない。 地形コリジョン (ハイトフィールド = sim レーン入り) は Collider (shape=4、M59i) 側が持つ。  アセットを AssetID ではなく**相対パス文字列**で持つ理由が 2 つある: 1. AssetRef の Inspector ピッカーはフィールド名から Mesh/Material/Texture 等の ランタイムライブラリを推定する (InspectorWindow::DrawAssetRef) が、地形は そのライブラリを持たない — TerrainSystem がパスをキーに直接キャッシュする。 2. 相対パスならシーン JSON がチェックアウト先に依存しない。絶対パス由来の ID は clone 先が 違うと参照が切れる (AssetKeyResolver.h の★。ADR-019)。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `source` | `char[64]` | `{}` | `String64` | 地形アセット。assets\ からの相対パス (例 "terrain/demo.terrain.json")。空 = 無効 |
| `chunkTiles` | `int32_t` | `32` | `Int32` 範囲 2.0〜256.0 | チャンク 1 辺のタイル数。**範囲外の値は TerrainSystem::ClampChunkTiles が丸める**ので ここでは検査しない (Core 層は Engine 層のヘッダを読めないため定数を共有できない — 既定 32 / 範囲 2..256 の正本は Engine\Engine\Rendering\TerrainSys… |
| `lodDistance` | `float` | `0.0f` | `Float` | LOD (M58e)  LOD 1 へ落とす**カメラ空間深度** (m)。0 = LOD 無効 (既定)。 LOD n の切替は lodDistance * 2^n で、段が上がるほど遠い。段数の正本は Engine\Engine\Rendering\TerrainSystem.h の kTerrainLodCount (Core 層は… |
| `skirtDepth` | `float` | `0.0f` | `Float` | LOD 境界の隙間を塞ぐスカートの深さ (m)。**0 = 自動**が既定で、「LOD 対がこの地形の縁に 作りうる最大段差」を測って使う (TerrainSystem の ComputeMaxLodEdgeGap)。 > 0 で明示指定、**< 0 でスカート無し** (クラックの A/B 用)。 lodDistance == 0 のと… |
| `trailColor` | `DirectX::XMFLOAT4` | `{ 0.35f, 0.42f, 0.55f, 1.0f }` | `Color` | 跡の色。跡の見た目 (M96 sub-13、末尾 append)  かき乱しフィールドの 2D 層の跡チャネルを、この地面がどう見せるか (雪か砂か)。描画専用で sim は読まない。 強さ 0 (既定) = 跡を描かない = 既存の地形と同じ絵。跡の元は同じ高さ・範囲にある 2D 層 (場の側は変えない) authored sRGB (… |
| `trailStrength` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | 跡の強さ。跡の色へ寄せる強さ [0,1]。0 = 跡を描かない |
| `trailBendDepth` | `float` | `0.1f` | `Float` | 跡の凹みの深さ。跡の凹みの深さ [m]。法線を曲げるだけで、高さ・当たり判定・影は変えない |

### `DecalComponent`

- 登録名 `Decal`、TypeId 34、フラグ kComponentNoHash
- 参照するファイル（Grep）: `RenderSystem`
- 登録箇所のコメント: M56a/M56b: デカール (投影ボックス)。**kComponentNoHash** — GBuffer の albedo と 法線 / roughness を上描きするだけの描画レーンで、sim には 1 バイトも触らない。

> **描画専用 (kComponentNoHash)** — 弾痕 / 汚れ / 路面標示のような「既に描かれた面の albedo (M56a) と法線 / roughness (M56b) を後から上描きする」投影ボックス。 sim / ワールドハッシュには 1 バイトも触らない。  箱の形はエンティティのワールド行列そのもの (単位立方体 [-0.5,0.5]^3 をスケール/回転/移動 したもの) で、**投影方向はローカル +Z**。ライトの向きと同じ規約 (RenderSystem が ワールド行列の第 3 行を使う) に揃えてあるので、「ライトを置くのと同じ感覚で向ける」で通る。  ★**Deferred 専用 (v1)**。Forward には GBuffer が無く、「もう描かれた面の albedo」という 上描き先が存在しない。engine_spec.md §6.6 に制限として明記してある。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `texture` | `AssetID` | `{}` | `AssetRef` | テクスチャ。貼る画像 (null = 白 = color がそのまま出る) |
| `color` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 1.0f }` | `Color` | 色と不透明度。authored な sRGB 色 (RenderSystem がリニアへ)。**a = 不透明度** — 色と濃さを 1 つの ColorEdit で扱えるようにするための相乗り (a<=0 は描かない) |
| `uvScale` | `DirectX::XMFLOAT2` | `{ 1.0f, 1.0f }` | `Float2` | UV スケール。UV の切り出し (アトラスから 1 枚選ぶ用)。**v1 のサンプラは LINEAR/CLAMP 固定** (デカールの縁で反対側の画素がにじむのを防ぐため) なので、 uvScale > 1 は「繰り返す」ではなく「端で伸びる」になる。この 2 本は [0,1] の 内側に収まる部分矩形を選ぶためのもの |
| `uvOffset` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` | UV オフセット |
| `angleFadeDeg` | `float` | `90.0f` | `Float` 範囲 0.0〜180.0 | 角度フェード。受け面の法線が投影方向からどれだけ傾いたら消えるか [度]。既定 90 = cos フェード (正対で 1、直角で 0)。小さくするほど「正面を向いた面にしか乗らない」 |
| `sortOrder` | `int32_t` | `0` | `Int32` | 描画順。同じ画素に複数枚乗るときの順序 (小さいほど先 = 下)。同値は EntityID で決定論に割る |
| `normalTex` | `AssetID` | `{}` | `AssetRef` | 法線マップ。M56b: 受け面の法線 / roughness も上描きする (末尾 append)  ★**強度がそのままハードウェアのブレンド係数になる**設計。既定 0 は 「src*0 + dst*1」= GBuffer を 1 ビットも変えない = 恒等が式として保証される (シェーダ側で「書かない」分岐を持つのではなく、係数 0… |
| `normalStrength` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | 法線の強さ。受け面の法線をデカールの法線へどれだけ寄せるか [0,1]。0 = 法線を書かない |
| `roughness` | `float` | `0.5f` | `Float` 範囲 0.0〜1.0 | 粗さ。上書きする roughness (GBuffer RT3 の g)。metallic / emissive は書込マスクで守る |
| `roughnessStrength` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | 0 = roughness を書かない |

### `ReflectionProbeComponent`

- 登録名 `ReflectionProbe`、TypeId 35、フラグ kComponentNoHash
- 参照するファイル（Grep）: `EngineCli`、`EngineLoop`、`ProbeBaker`。Editor の 2 ファイル
- 登録箇所のコメント: M56f: ローカル反射プローブ。**kComponentNoHash** — 焼いた cubemap をスペキュラ 環境項へ差し込むだけの描画レーンで、sim には 1 バイトも触らない。 置いただけでは何も起きない (ベイクは常に明示指示) ので、既存シーンへ足しても 絵は 1 ビットも変わらない

> ローカル反射プローブ (M56f)。**kComponentNoHash** — 「この場所から見た景色」を焼いた cubemap をスペキュラ環境項へ差し込むだけの描画レーンで、sim には 1 バイトも触らない。  ★**ベイクは明示指示のときだけ** (`View > Rendering` のボタン / `--probe-bake-all`)。 置いただけでは 1 命令も走らず絵は 1 ビットも変わらない — 「見えたら焼く」にすると 撮影ごとに焼き上がりが変わって決定的撮影 (M52c) が根元から壊れる。 ★**箱は軸平行** (v1)。エンティティの回転もスケールも見ない — 影響範囲も視差補正で ぶつける内壁も下の extents だけで決まる (engine_spec §6.10 に制限として明記)。 ★**Deferred 専用 (v1)**。Forward には差し替える環境項の受け皿 (GBuffer) が無い。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `extents` | `DirectX::XMFLOAT3` | `{ 8.0f, 4.0f, 8.0f }` | `Float3` | 影響ボックスの半径 (エンティティのワールド位置が中心)。この箱が「どこに効くか」と 「視差補正でぶつける内壁」の**両方**を兼ねる — 部屋なら部屋の寸法に合わせる |
| `blendDistance` | `float` | `1.0f` | `Float` 範囲 0.0〜32.0 | 箱の内側どれだけで重みが 0 → 1 へ立ち上がるか [world]。0 = 境界でいきなり切り替わる |
| `intensity` | `float` | `1.0f` | `Float` 範囲 0.0〜4.0 | 強度。焼いた放射輝度に掛ける倍率 (1 = そのまま) |
| `boxProjection` | `bool` | `true` | `Bool` | false = 無限遠キューブ (視差補正なし) |
| `nearZ` | `float` | `0.1f` | `Float` 範囲 0.001〜10.0 | キャプチャの near/far。far がシーンの奥行きに届かないと遠景が抜ける |
| `farZ` | `float` | `500.0f` | `Float` 範囲 1.0〜5000.0 |  |

### `WaterWaveComponent`

- 登録名 `WaterWave`、TypeId 63、フラグ なし
- 参照するファイル（Grep）: `PhysicsMaterials`、`PhysicsSystem`、`RenderSystem`、`SimSnapshot`、`SurfaceShaderTypes`、`WaterPass`
- 登録箇所のコメント: 水面波 (TypeId=63、末尾 append)。 三角関数 (Gerstner 波) によるリアルな水面シミュレーションと浮力連動。

> 三角関数 (Gerstner 波) によるリアルな水面波パラメータ。 頂点シェーダーでの水面変位と法線計算、および物理浮力 (Buoyancy) との動的波高連動を担当する。 水面の高さ = 持ち主エンティティのワールド y + baseHeight + 波 (描画と浮力で共通)。 波はワールド xz で評価するので、エンティティの x/z 移動と Y 軸回転は平面の置き場所だけに効く。 X/Z 軸回りに傾けた水面は非対応 (描画は傾くが、浮力は水平面・+Y 向きのまま)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `enabled` | `bool` | `true` | `Bool` | 有効 |
| `baseHeight` | `float` | `0.0f` | `Float` | 基準高さ。エンティティのワールド y からの基準水面の高さ [m] |
| `overallScale` | `float` | `1.0f` | `Float` 範囲 0.0〜10.0 | 波高倍率。全体波高スケール |
| `timeScale` | `float` | `1.0f` | `Float` 範囲 0.0〜10.0 | 時間倍率。時間倍率 |
| `waveCount` | `int32_t` | `4` | `Int32` 範囲 1.0〜4.0 | 有効波本数。有効な波の本数 (1〜4) |
| `affectBuoyancy` | `bool` | `true` | `Bool` | 浮力連動。浮力 (Buoyancy) と連動するか |
| `wave0Amplitude` | `float` | `0.18f` | `Float` 範囲 0.0〜10.0 | 波0 振幅。波 0 (主うねり: ゆったりとした大きなうねり) |
| `wave0Wavelength` | `float` | `24.0f` | `Float` 範囲 0.1〜200.0 | 波0 波長 |
| `wave0Speed` | `float` | `0.8f` | `Float` | 波0 速度 |
| `wave0DirAngle` | `float` | `20.0f` | `Float` 範囲 -180.0〜180.0 | 波0 方向角 (度) |
| `wave0Steepness` | `float` | `0.20f` | `Float` 範囲 0.0〜1.0 | 波0 急峻度 |
| `wave1Amplitude` | `float` | `0.10f` | `Float` 範囲 0.0〜10.0 | 波1 振幅。波 1 (風波: なだらかな中波) |
| `wave1Wavelength` | `float` | `14.0f` | `Float` 範囲 0.1〜200.0 | 波1 波長 |
| `wave1Speed` | `float` | `1.0f` | `Float` | 波1 速度 |
| `wave1DirAngle` | `float` | `55.0f` | `Float` 範囲 -180.0〜180.0 | 波1 方向角 (度) |
| `wave1Steepness` | `float` | `0.18f` | `Float` 範囲 0.0〜1.0 | 波1 急峻度 |
| `wave2Amplitude` | `float` | `0.05f` | `Float` 範囲 0.0〜10.0 | 波2 振幅。波 2 (細波: 穏やかな補助波) |
| `wave2Wavelength` | `float` | `8.0f` | `Float` 範囲 0.1〜200.0 | 波2 波長 |
| `wave2Speed` | `float` | `1.2f` | `Float` | 波2 速度 |
| `wave2DirAngle` | `float` | `-35.0f` | `Float` 範囲 -180.0〜180.0 | 波2 方向角 (度) |
| `wave2Steepness` | `float` | `0.15f` | `Float` 範囲 0.0〜1.0 | 波2 急峻度 |
| `wave3Amplitude` | `float` | `0.02f` | `Float` 範囲 0.0〜10.0 | 波3 振幅。波 3 (小波: ごくわずかな水面の揺らぎ) |
| `wave3Wavelength` | `float` | `4.0f` | `Float` 範囲 0.1〜200.0 | 波3 波長 |
| `wave3Speed` | `float` | `1.4f` | `Float` | 波3 速度 |
| `wave3DirAngle` | `float` | `110.0f` | `Float` 範囲 -180.0〜180.0 | 波3 方向角 (度) |
| `wave3Steepness` | `float` | `0.12f` | `Float` 範囲 0.0〜1.0 | 波3 急峻度 |
| `deepColor` | `DirectX::XMFLOAT4` | `{ 0.02f, 0.08f, 0.18f, 0.85f }` | `Color` | 深水色。水面レンダリング用マテリアル・光学設定 深水色 |
| `shallowColor` | `DirectX::XMFLOAT4` | `{ 0.10f, 0.35f, 0.45f, 0.60f }` | `Color` | 浅水色。浅水色 |
| `foamStrength` | `float` | `0.15f` | `Float` 範囲 0.0〜2.0 | 白波強度。波頭の白波強度 (穏やかな水面) |
| `fresnelPower` | `float` | `4.0f` | `Float` 範囲 1.0〜10.0 | フレネル指数。フレネル反射係数 |
| `smoothness` | `float` | `0.95f` | `Float` 範囲 0.0〜1.0 | 滑らかさ。滑らかさ (スペキュラ) |
| `pad` | `float` | `0.0f` | 未登録 |  |
| `surfaceMaterial` | `AssetID` | `{}` | `AssetRef` NoHash | M79 sub-05: 水面をサーフェスシェーダ (*.surface.hlsl の .mat.json) で描く差し替え口。 描画専用 — 浮力 (Buoyancy) の式・時計には一切関与せず、WorldHash にも畳まない (kFieldNoHash、Components.cpp)。null = 従来どおり組込み WaterPas… |
| `timeTicks` | `int32_t` | `0` | `Int32` ReadOnly | 波の時刻 (tick)。波の時計 = 物理が進めたシミュレーション tick 数 (60Hz 固定、PhysicsSystem が tick ごとに +1)。 浮力も水面の描画も「timeTicks / 60 秒」を使う (描画フレーム数や実時間では進めない)。 コンポーネントに置くので WorldHash・SimSnapshot・シーン… |

### `RayTracingComponent`

- 登録名 `RayTracing`、TypeId 66、フラグ kComponentNoHash
- 参照するファイル（Grep）: `RtScope`。Editor の 1 ファイル
- 登録箇所のコメント: レイトレ適用 (TypeId=66、末尾 append)。**kComponentNoHash** — 決めるのは RT の描画 範囲だけで sim には触らない。新規 opt-in 型なので既存シーンのハッシュも不変

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `inScene` | `int32_t` | `kRtScopeInherit` | `Int32` | BVH に入る。BVH に入る (反射に映る / RT の影を落とす) |
| `receiver` | `int32_t` | `kRtScopeInherit` | `Int32` | RT を受ける。RT の GI / 影 / 反射を受ける面 |

### `RenderCullingComponent`

- 登録名 `RenderCulling`、TypeId 100、フラグ kComponentNoHash
- 参照するファイル（Grep）: `DistanceCull`、`RenderSystem`、`SimSnapshot`

> メッシュの距離カリング・画面サイズカリングを物ごとに調整する。描画専用なので **kComponentNoHash**。 maxDrawDistance: カメラからこの物の AABB までの最大描画距離 [m]。0 = 物ごとの指定なし (タグ別・プロジェクト既定の距離は別に効く。実効距離はそのうち 0 より大きい最小)。 exemptFromSizeCulling: 画面サイズカリングで落とさない。距離カリングには効かない。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `maxDrawDistance` | `float` | `0.0f` | 要素ごとに補助関数・マクロで登録 |  |
| `exemptFromSizeCulling` | `bool` | `false` | `Bool` | 画面サイズカリングの対象外 |
| `reserved` | `uint8_t[3]` | `{}` | 未登録 |  |

### `CameraOwnerComponent`

- 登録名 `CameraOwner`、TypeId 101、フラグ kComponentNoHash
- 参照するファイル（Grep）: `CameraSelect`
- 登録箇所のコメント: M101: カメラの持ち主 (TypeId=101、末尾 append)。描画専用の **kComponentNoHash**

> 付けたカメラは lane のマシンでだけ描画の候補になる (オンラインで各自が自分のカメラを見る)。 選び方は Rendering/CameraSelect.h。付いていないカメラは全レーンの候補 (従来どおり)。 描画専用なので **kComponentNoHash** (各マシンで見るカメラが違っても sim は分かれない)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `lane` | `int32_t` | `0` | `Int32` | レーン。入力レーン (= NetLocalPlayer)。負なら誰にも出さない |

### `RenderGroupComponent`

- 登録名 `RenderGroup`、TypeId 102、フラグ kComponentNoHash
- 参照するファイル（Grep）: `FxStackAsset`、`RenderGroups`。Editor の 1 ファイル

> 見た目専用の印。表面の上書きとポストの物単位の「範囲」に使う (ルック窓)。bit i = グループ i+1 (1〜8)。 描画専用なので **kComponentNoHash** (付け外しで WorldHash・リプレイは変わらない)。 実効値は自分 + 祖先の OR (Engine/Scene/RenderGroups.h)。 mask は 4 バイトで持つが意味があるのは下位 8 ビットだけ (Inspector / 判定側が上位を無視する)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `mask` | `uint32_t` | `0` | 要素ごとに補助関数・マクロで登録 |  |

## 5. 前提と落とし穴

- `HierarchyComponent` は `World::SetParent` 経由でだけ書き換える。直接書くと子リストと深さの整合が壊れる（ヘッダのコメント）。
- `HierarchyComponent::pad` のような明示パディングは、ハッシュ対象の生バイトに未初期化のバイトを残さないためにある。
- `WorldMatrixComponent` は `TransformSystem` が毎 Tick 計算する派生値で、保存しない。
- 有効・無効の判定は `IsEntityActive` を使う。自分だけでなく祖先すべての `ActiveComponent` を見る（[Components.md](Components.md) §5）。
- `LightComponent::type` は `lighttype::` の整数。シーン JSON と `.rep` に整数で載るので、番号を変えない。

## 6. 関連

- [Components.md](Components.md) — 索引、登録順、フラグ
- [README.md](README.md) — ECS 全体
- [Engine/Engine/Scene](../../Engine/Scene/README.md)、[Engine/Engine/Rendering](../../Engine/Rendering/README.md)
