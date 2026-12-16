# 組み込みコンポーネント — 2D

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h)、[`Components.cpp`](../../../../../src/Engine/Core/Ecs/Components.cpp) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4（Object Model）、§11.2 |
| 確認したコミット | `2863e97` |

## 1. 役割

2D スプライト、タイルマップ、2D ライト、2D 物理の補助、2D カメラ。索引と登録順の説明は [Components.md](Components.md) にある。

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
| [`Sprite2DComponent`](#sprite2dcomponent) | `Sprite2D` | 81 | 12 |
| [`SortingGroup2DComponent`](#sortinggroup2dcomponent) | `SortingGroup2D` | 82 | 2 |
| [`SpriteMask2DComponent`](#spritemask2dcomponent) | `SpriteMask2D` | 83 | 6 |
| [`TilemapComponent`](#tilemapcomponent) | `Tilemap` | 84 | 6 |
| [`Light2DComponent`](#light2dcomponent) | `Light2D` | 85 | 16 |
| [`ShadowCaster2DComponent`](#shadowcaster2dcomponent) | `ShadowCaster2D` | 86 | 5 |
| [`Parallax2DComponent`](#parallax2dcomponent) | `Parallax2D` | 87 | 4 |
| [`Line2DComponent`](#line2dcomponent) | `Line2D` | 88 | 9 |
| [`SpriteShape2DComponent`](#spriteshape2dcomponent) | `SpriteShape2D` | 89 | 9 |
| [`Effector2DComponent`](#effector2dcomponent) | `Effector2D` | 90 | 8 |
| [`GridAgent2DComponent`](#gridagent2dcomponent) | `GridAgent2D` | 91 | 17 |
| [`Camera2DFollowComponent`](#camera2dfollowcomponent) | `Camera2DFollow` | 92 | 10 |
| [`PixelPerfectCamera2DComponent`](#pixelperfectcamera2dcomponent) | `PixelPerfectCamera2D` | 93 | 5 |

## 4. 各コンポーネント

### `Sprite2DComponent`

- 登録名 `Sprite2D`、TypeId 81、フラグ kComponentNoHash
- 参照するファイル（Grep）: `AnimatorController`、`SimSnapshot`、`Sprite2DRenderer`。Editor の 3 ファイル
- 登録箇所のコメント: M94: 2D スプライト (TypeId=81、末尾 append)。**kComponentNoHash** — 描画専用で sim に触れない。 新規 opt-in 型なので既存シーンのハッシュは不変。drawMode 以降は後続サブが使う欄

> 横スクロール 2D (XY 平面、+Z が奥) 用のスプライト。**無ければ何も描かない** (opt-in)。描画専用なので **kComponentNoHash**。SpriteRenderer (VFX 用ビルボード) とは別物で、Sprite2DRenderer / Sprite2DPass が ソート層 → orderInLayer → entity.index の整数キーで描く (viewZ は見ない)。 drawMode 以降の欄は後続サブ (Sliced / Tiled / マスク / ライト / マテリアル) が使う。生バイトを伸ばさないため先に置いてある

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `sprite` | `AssetID` | `{}` | `AssetRef` | スプライト。SpriteLibrary の AssetID (スライス or テクスチャ全面)。空 = マゼンタ |
| `color` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 1.0f }` | `Color` | 色 |
| `size` | `DirectX::XMFLOAT2` | `{ 1.0f, 1.0f }` | `Float2` | サイズ。Sliced / Tiled のワールド寸法 |
| `drawMode` | `int32_t` | `0` | `Int32` | 描画モード。0 Simple / 1 Sliced / 2 Tiled |
| `sortingLayerId` | `int32_t` | `0` | `Int32` | ソート層。SortingLayers の id |
| `orderInLayer` | `int32_t` | `0` | `Int32` | 層内の順序 |
| `maskInteraction` | `int32_t` | `0` | `Int32` | マスクとの関係。0 None / 1 VisibleInside / 2 VisibleOutside |
| `material` | `AssetID` | `{}` | `AssetRef` | マテリアル。空 = 内蔵 |
| `normalMap` | `AssetID` | `{}` | `AssetRef` | 法線マップ |
| `flipX` | `bool` | `false` | `Bool` | 左右反転。pivot まわりに左右反転 |
| `flipY` | `bool` | `false` | `Bool` | 上下反転 |
| `lit` | `bool` | `true` | `Bool` | ライトの対象。2D ライトの対象にする |

### `SortingGroup2DComponent`

- 登録名 `SortingGroup2D`、TypeId 82、フラグ kComponentNoHash
- 参照するファイル（Grep）: `Sprite2DRenderer`
- 登録箇所のコメント: M94: 2D ソートグループ / スプライトマスク (TypeId=82 / 83、末尾 append)。どちらも描画専用の **kComponentNoHash**

> 子孫の Sprite2D を 1 つの塊として、この層 / 順序の位置へ並べる (最も近い祖先が勝つ)。塊の内側は各スプライト自身のキー。 描画専用なので **kComponentNoHash**

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `sortingLayerId` | `int32_t` | `0` | `Int32` | ソート層 |
| `orderInLayer` | `int32_t` | `0` | `Int32` | 層内の順序 |

### `SpriteMask2DComponent`

- 登録名 `SpriteMask2D`、TypeId 83、フラグ kComponentNoHash
- 参照するファイル（Grep）: `Sprite2DRenderer`。Editor の 1 ファイル

> alpha >= alphaCutoff の画素にステンシル 1 を書く (色は書かない)。マスクは Sprite2D と一緒に整列し、自分の位置より後に描かれる maskInteraction != 0 のスプライトだけが効く。range は orderInLayer の範囲で、範囲外のスプライトはマスクされない。 描画専用なので **kComponentNoHash**

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `sprite` | `AssetID` | `{}` | `AssetRef` | スプライト |
| `alphaCutoff` | `float` | `0.5f` | `Float` 範囲 0.0〜1.0 | アルファ閾値 |
| `sortingLayerId` | `int32_t` | `0` | `Int32` | ソート層 |
| `orderInLayer` | `int32_t` | `0` | `Int32` | 層内の順序 |
| `rangeBack` | `int32_t` | `(std::numeric_limits<int32_t>::min)()` | `Int32` | 範囲の下限。この orderInLayer 以上のスプライトが対象 |
| `rangeFront` | `int32_t` | `(std::numeric_limits<int32_t>::max)()` | `Int32` | 範囲の上限。この orderInLayer 以下のスプライトが対象 |

### `TilemapComponent`

- 登録名 `Tilemap`、TypeId 84、フラグ なし
- 参照するファイル（Grep）: `SimSnapshot`、`Sprite2DRenderer`、`TilemapSystem`。Editor の 4 ファイル
- 登録箇所のコメント: M94: 2D タイルマップ (TypeId=84、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変。 hash 対象 (sim 入力)。showCollision だけ描画専用

> .tilemap.json (セル配列はアセットが初期値) をエンティティに置く。原点 = エンティティのワールド位置 (セル (0,0) の左下)、 ワールドの回転・スケールは無視する。hash 対象 (sim 入力。衝突 = sub-11 とセル書き換えが sim に効く)。 描画は Sprite2DRenderer がチャンクごとに頂点列を焼いて Sprite2D と同じ整列に混ぜる

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `tilemap` | `AssetID` | `{}` | `AssetRef` | タイルマップ。TilemapLibrary の AssetID |
| `layer` | `int32_t` | `0` | `Int32` | 衝突レイヤー。タイル衝突の所属レイヤー 0..31 (Collider.layer と同じ) |
| `mask` | `uint32_t` | `0xFFFFFFFFu` | `UInt32` | 衝突マスク。衝突相手レイヤーのビット集合 |
| `friction` | `float` | `0.5f` | `Float` | 摩擦。タイル衝突の摩擦係数 |
| `physMaterial` | `AssetID` | `{}` | `AssetRef` | 物理マテリアル。.physmat.json (空 = 未割当) |
| `showCollision` | `bool` | `false` | `Bool` NoHash | 衝突を描く。Scene View に衝突の箱を引く (kFieldNoHash、描画専用) |

### `Light2DComponent`

- 登録名 `Light2D`、TypeId 85、フラグ kComponentNoHash
- 参照するファイル（Grep）: `SimSnapshot`、`Sprite2DRenderer`。Editor の 2 ファイル
- 登録箇所のコメント: M94o: 2D ライト (TypeId=85、末尾 append)。描画専用の **kComponentNoHash**。 points[16] は配列なので各要素を Float2 で登録する (Animator の params[16] と同じ)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `type` | `int32_t` | `light2dtype::kGlobal` | `Int32` | 種類 |
| `color` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 1.0f }` | `Color` | 色。rgb だけ使う |
| `intensity` | `float` | `1.0f` | `Float` 範囲 0.0〜16.0 | 強さ |
| `targetLayerMask` | `uint32_t` | `0xFFFFFFFFu` | `UInt32` | 対象の層。bit = ソート層の安定 id。立っている層のスプライトだけ照らす |
| `innerRadius` | `float` | `0.0f` | `Float` | 内側の半径。Spot: この半径までは減衰しない |
| `outerRadius` | `float` | `3.0f` | `Float` | 外側の半径。Spot: この半径で 0 |
| `innerAngleDeg` | `float` | `360.0f` | `Float` | 内側の角度。Spot: 扇の全角。outer が 360 以上なら全周 |
| `outerAngleDeg` | `float` | `360.0f` | `Float` | 外側の角度 |
| `falloff` | `float` | `1.0f` | `Float` | 減衰の指数。Spot: 半径方向の減衰の指数 (1 = 線形) |
| `pointCount` | `int32_t` | `0` | `Int32` 範囲 0〜16 | 頂点数。Freeform |
| `points` | `DirectX::XMFLOAT2[kLight2DMaxPoints]` | `{}` | 要素ごとに補助関数・マクロで登録 | Freeform: ローカル座標 |
| `falloffWidth` | `float` | `0.5f` | `Float` | 外縁の幅。Freeform: 外縁のグラデーション幅 (ワールド単位) |
| `sprite` | `AssetID` | `{}` | `AssetRef` | スプライト。Sprite |
| `shadows` | `bool` | `false` | `Bool` | 影 |
| `shadowStrength` | `float` | `1.0f` | `Float` 範囲 0.0〜1.0 | 影の強さ |
| `normalMapDistance` | `float` | `1.0f` | `Float` | 法線マップの距離 |

### `ShadowCaster2DComponent`

- 登録名 `ShadowCaster2D`、TypeId 86、フラグ kComponentNoHash
- 参照するファイル（Grep）: `SimSnapshot`、`Sprite2DRenderer`。Editor の 1 ファイル
- 登録箇所のコメント: M94p: 2D シャドウキャスター (TypeId=86、末尾 append)。描画専用の **kComponentNoHash**

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `source` | `int32_t` | `shadowcaster2dsource::kCollider` | `Int32` | 形の出所 |
| `selfShadow` | `bool` | `false` | `Bool` | 自分も影にする。false = 自分の多角形の内側は影にしない (箔自身は明るいまま) |
| `castsShadows` | `bool` | `true` | `Bool` | 影を落とす |
| `pointCount` | `int32_t` | `0` | `Int32` 範囲 0〜16 | 頂点数。source 1 |
| `points` | `DirectX::XMFLOAT2[kShadowCaster2DMaxPoints]` | `{}` | 要素ごとに補助関数・マクロで登録 | source 1: ローカル座標 |

### `Parallax2DComponent`

- 登録名 `Parallax2D`、TypeId 87、フラグ kComponentNoHash
- 参照するファイル（Grep）: `SimSnapshot`、`Sprite2DRenderer`
- 登録箇所のコメント: M94q: 2D 視差 (TypeId=87、末尾 append)。描画専用の **kComponentNoHash**

> 同じエンティティの Sprite2D をカメラ位置に応じてずらす。描画位置 = pos + (cam.xy - pos.xy) * (1 - factor) (0 = カメラに固定、1 = 通常)。repeat は正射影の表示範囲を覆う枚数だけ複製する (透視カメラでは複製しない)。 描画専用なので **kComponentNoHash**

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `factor` | `DirectX::XMFLOAT2` | `{ 1.0f, 1.0f }` | `Float2` | 係数 |
| `repeatX` | `bool` | `false` | `Bool` | X を繰り返す |
| `repeatY` | `bool` | `false` | `Bool` | Y を繰り返す |
| `repeatSize` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` | 繰り返しの間隔。繰り返しの間隔 (ワールド単位)。0 = スプライト寸法 |

### `Line2DComponent`

- 登録名 `Line2D`、TypeId 88、フラグ kComponentNoHash
- 参照するファイル（Grep）: `SimSnapshot`、`Sprite2DRenderer`。Editor の 2 ファイル
- 登録箇所のコメント: M94r: 2D 折れ線 / 多角形 (TypeId=88、末尾 append)。描画専用の **kComponentNoHash**

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `pointCount` | `int32_t` | `2` | `Int32` 範囲 0〜32 | 頂点数 |
| `points` | `DirectX::XMFLOAT2[kLine2DMaxPoints]` | `{ { -1.0f, 0.0f }, { 1.0f, 0.0f } }` | 要素ごとに補助関数・マクロで登録 |  |
| `width` | `float` | `0.1f` | `Float` | 幅 |
| `color` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 1.0f }` | `Color` | 色 |
| `texture` | `AssetID` | `{}` | `AssetRef` | テクスチャ |
| `loop` | `bool` | `false` | `Bool` | 閉じる |
| `fill` | `bool` | `false` | `Bool` | 塗る |
| `sortingLayerId` | `int32_t` | `0` | `Int32` | ソート層 |
| `orderInLayer` | `int32_t` | `0` | `Int32` | 層内の順序 |

### `SpriteShape2DComponent`

- 登録名 `SpriteShape2D`、TypeId 89、フラグ なし
- 参照するファイル（Grep）: `SimSnapshot`、`Sprite2DRenderer`、`SpriteShapeCollider`。Editor の 3 ファイル
- 登録箇所のコメント: M94s: 2D スプライトシェイプ (TypeId=89、末尾 append)。点列が物理の入力になるので **hash 対象** (kComponentNoHash を付けない)。profile は描画だけが引くが、シーンが指す資産としてフィールドの一部

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `profile` | `AssetID` | `{}` | `AssetRef` | プロファイル |
| `pointCount` | `int32_t` | `2` | `Int32` 範囲 0〜24 | 頂点数 |
| `points` | `DirectX::XMFLOAT2[kSpriteShape2DMaxPoints]` | `{ { -2.0f, 0.0f }, { 2.0f, 0.0f } }` | 要素ごとに補助関数・マクロで登録 |  |
| `closed` | `bool` | `false` | `Bool` | 閉じる |
| `smooth` | `bool` | `false` | `Bool` | 滑らか |
| `collider` | `bool` | `false` | `Bool` | コライダー |
| `oneWay` | `bool` | `false` | `Bool` | 一方通行 |
| `sortingLayerId` | `int32_t` | `0` | `Int32` | ソート層 |
| `orderInLayer` | `int32_t` | `0` | `Int32` | 層内の順序 |

### `Effector2DComponent`

- 登録名 `Effector2D`、TypeId 90、フラグ なし
- 参照するファイル（Grep）: `PhysicsSystem`、`SimSnapshot`。Editor の 3 ファイル
- 登録箇所のコメント: M94t: 2D エフェクター (TypeId=90、末尾 append)。力が物理の入力になるので **hash 対象**

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `type` | `int32_t` | `effector2dtype::kArea` | `Int32` | 種類 |
| `force` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` | 力。Area: 一定の力 [N] (ワールド XY) |
| `surfaceSpeed` | `float` | `2.0f` | `Float` | 面の速度。Surface: 接触面の速度 [m/s]。+X をエンティティの Z 回転で回した向き |
| `density` | `float` | `1000.0f` | `Float` | 流体密度。Buoyancy: 流体密度 [kg/m^3] |
| `drag` | `float` | `1.0f` | `Float` | 水中抗力。Buoyancy: 水中抗力 (没水割合で按分する線形抗力係数 [1/s]) |
| `magnitude` | `float` | `10.0f` | `Float` | 引力。Point: 中心への力 [N]。負で反発 |
| `useMask` | `bool` | `false` | `Bool` | マスクを使う。true なら mask のレイヤーの剛体だけを対象にする |
| `mask` | `uint32_t` | `0xFFFFFFFFu` | `UInt32` | 対象レイヤー。対象レイヤー (Collider.layer のビット) |

### `GridAgent2DComponent`

- 登録名 `GridAgent2D`、TypeId 91、フラグ なし
- 参照するファイル（Grep）: `BehaviorTreeSystem`、`GridNav2D`、`SimSnapshot`。Editor の 2 ファイル
- 登録箇所のコメント: M94u: 2D グリッド A* エージェント (TypeId=91、末尾 append)。status と追従の状態が sim の出力なので **hash 対象**

> tilemap の collision レイヤーの歩行可能セルを A* で歩き、同じエンティティの plane2D な CharacterController の moveInput.x / jumpSpeed を書く (GridNavSystem、NavMeshAgent と同じ位相)。status は navagentstatus の値を流用する。 経路はコンポーネントに持たない (導出値。毎 tick 同じ入力から同じ経路が引ける)。sim の入力・出力なので **hash 対象**

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `tilemap` | `EntityID` | `kNullEntity` | `EntityRef` | Tilemap。経路を引く Tilemap を持つエンティティ |
| `destination` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 目的地 |
| `hasDestination` | `bool` | `false` | `Bool` | 目的地あり |
| `speed` | `float` | `3.0f` | `Float` 範囲 0.0〜50.0 | 速さ。歩く速さ (m/s) |
| `maxJumpHeight` | `int32_t` | `2` | `Int32` | ジャンプの高さ (セル)。登れる段差 (セル) |
| `maxJumpLength` | `int32_t` | `3` | `Int32` | ジャンプの距離 (セル)。越えられる水平距離 (セル) |
| `jumpSpeed` | `float` | `8.0f` | `Float` | ジャンプ速度。ジャンプ辺の始点で CC.jumpSpeed に書く値 (m/s) |
| `replanInterval` | `int32_t` | `30` | `Int32` | 再計画の間隔 (tick)。経路を引き直す間隔 (tick)。0 = 目的地が変わったときだけ |
| `status` | `int32_t` | `navagentstatus::kIdle` | `Int32` ReadOnly | 状態。実行状態 (kFieldReadOnly) |
| `nextCellX` | `int32_t` | `0` | `Int32` ReadOnly | 次のセル X。向かっている次のセル |
| `nextCellY` | `int32_t` | `0` | `Int32` ReadOnly | 次のセル Y |
| `hasPlan` | `bool` | `false` | `Bool` Hidden、ReadOnly | 経路の追従に要る状態 (kFieldHidden \| kFieldReadOnly)。経路そのものは持たず、1 つ先のセルだけ覚える  goalCell に対して計画済み (status が Arrived / NoPath でも立つ) |
| `planAge` | `int32_t` | `0` | `Int32` Hidden、ReadOnly | 計画してからの tick |
| `goalCellX` | `int32_t` | `0` | `Int32` Hidden、ReadOnly | 計画したときの目的地セル (置き換え前)。変わったら引き直す |
| `goalCellY` | `int32_t` | `0` | `Int32` Hidden、ReadOnly |  |
| `stuckTicks` | `int32_t` | `0` | `Int32` Hidden、ReadOnly | 次のセルへ近づけていない tick |
| `bestDistance` | `float` | `0.0f` | `Float` Hidden、ReadOnly | 次のセルへの距離の最良値 (進展の基準) |

### `Camera2DFollowComponent`

- 登録名 `Camera2DFollow`、TypeId 92、フラグ なし
- 参照するファイル（Grep）: `Camera2DFollow`、`SimSnapshot`。Editor の 2 ファイル
- 登録箇所のコメント: M94v: 2D カメラ追従 (TypeId=92、末尾 append)。カメラの位置 (LocalTransform) を決める sim の入力なので **hash 対象**

> 同じエンティティの Camera の LocalTransform.position.xy を、物理の後・Transform の前の tick 位相で書く (Camera2DFollowSystem)。カメラはルート前提 (親があっても親の逆変換はしない)。z は触らない。 画面寸法を sim に持ち込まないため、境界のクランプは Camera.orthoSize と boundsAspect で半幅半高を決める。 カメラ位置 (LocalTransform) を決める sim の入力なので **hash 対象**

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `target` | `EntityID` | `kNullEntity` | `EntityRef` | 追従対象 |
| `offset` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` | オフセット |
| `deadZone` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` | デッドゾーン。半幅・半高。0 = 無し |
| `damping` | `DirectX::XMFLOAT2` | `{ 0.15f, 0.15f }` | `Float2` | ダンピング。0..1。1 tick で desired へ詰める割合 |
| `lookAheadX` | `float` | `0.0f` | `Float` | 先読み X。対象の速度 x の符号 × この距離を desired に足す |
| `useBounds` | `bool` | `false` | `Bool` | 境界を使う |
| `boundsMin` | `DirectX::XMFLOAT2` | `{ -10.0f, -10.0f }` | `Float2` | 境界 最小 |
| `boundsMax` | `DirectX::XMFLOAT2` | `{ 10.0f, 10.0f }` | `Float2` | 境界 最大 |
| `boundsFromTilemap` | `EntityID` | `kNullEntity` | `EntityRef` | 境界の Tilemap。有効な Tilemap なら、その衝突レイヤーの外接矩形が boundsMin/Max の代わり |
| `boundsAspect` | `float` | `16.0f / 9.0f` | `Float` | 境界のアスペクト比。クランプに使う画面の縦横比 (半幅 = orthoSize × この値) |

### `PixelPerfectCamera2DComponent`

- 登録名 `PixelPerfectCamera2D`、TypeId 93、フラグ kComponentNoHash
- 参照するファイル（Grep）: `RenderSystem`、`SimSnapshot`、`UILayout`。Editor の 1 ファイル
- 登録箇所のコメント: M94v: ピクセルパーフェクトカメラ (TypeId=93、末尾 append)。描画専用の **kComponentNoHash**

> 主カメラ (正射影) のエンティティに付ける。画面に整数倍で収まる zoom を決め、orthoSize の有効値を上書きする (pixelperfect2d::Compute)。upscaleRT なら低解像度 RT に描いて整数倍に拡大し、TAA と FXAA は止める。 描画専用なので **kComponentNoHash**

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `assetsPPU` | `int32_t` | `100` | `Int32` | アセットの PPU。スプライトの 1 ワールド単位あたりのピクセル数 |
| `refResolutionX` | `int32_t` | `320` | `Int32` | 基準解像度 X。基準解像度 |
| `refResolutionY` | `int32_t` | `180` | `Int32` | 基準解像度 Y |
| `upscaleRT` | `bool` | `true` | `Bool` | 低解像度 RT に描く。true: 低解像度 RT に描いて整数倍拡大 / false: 解像度そのままで orthoSize だけ合わせる |
| `pixelSnapping` | `bool` | `false` | `Bool` | ピクセルスナップ。Sprite2D の頂点とカメラ位置を 1/assetsPPU の格子へ丸める (描画のみ) |

## 5. 前提と落とし穴

- 2D のコンポーネントは TypeId 81〜93 にまとまっている。複数の SelfTest が TypeId の値そのものを固定している（[Components.md](Components.md) §9）。
- 頂点の配列（`Light2DComponent::points`、`Line2DComponent::points` など）は要素ごとに補助関数で登録する。

## 6. 関連

- [Components.md](Components.md) — 索引、登録順、フラグ
- [README.md](README.md) — ECS 全体
- [Engine/Engine/Rendering](../../Engine/Rendering/README.md)
