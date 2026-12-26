# Physics/Collider — コライダー形状のデータと凸体の衝突

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Physics/Collider/`](../../../../../../src/Engine/Engine/Physics/Collider/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) 「Compound colliders and convex hulls (M60e, M60f)」、§10.13（2D assets）、[ADR-033](../../../../../../docs/adr/ADR-033-2d-lane.md)、[ADR-021](../../../../../../docs/adr/ADR-021-fracture-destruction.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

`ColliderComponent` の `shape` が箱・球・カプセル以外のときに必要な、形状データを受け持つ。

- 凸包（`shape=5`）の生成、質量特性、`.mcvx` クック。
- 凸体（凸包・箱・三角形）の SAT による貫通判定、接触点、符号付き距離、レイ。
- 静的メッシュ（`shape=3`）の BVH、地形（`shape=4`）のコリジョンデータ。
- 2D 形状（`shape=6, 7`）の登録表と、`SpriteShape2D` の輪郭から作る辺の箱。

受け持たないこと。

- 球・箱・カプセルどうしの判定、形状ペアの振り分け、剛体ソルバ → `docs/wiki/Engine/Engine/Physics/Rigid/README.md`
- 破片（`Fracture`）の分割と焼き込み。凸包の生成は `BuildConvexHull` を呼ぶ → `docs/wiki/Engine/Engine/Physics/Fracture/README.md`
- 描画側の地形（`TerrainSystem`）。物理は別にロードする。

## 2. 構成ファイル

| ファイル | 役割 | 詳細 |
|---|---|---|
| [`ConvexHull.h`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexHull.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexHull.cpp) | `ConvexHullData`、凸包の生成、質量特性、blob | [ConvexHull.md](ConvexHull.md) |
| [`ConvexCollision.h`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexCollision.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexCollision.cpp) | 凸体の SAT、マニフォールド、符号付き距離、レイ | [ConvexCollision.md](ConvexCollision.md) |
| [`ConvexColliderLibrary.h`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexColliderLibrary.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexColliderLibrary.cpp) | 凸包の遅延生成、キャッシュ、`.mcvx` クック | [ColliderLibraries.md](ColliderLibraries.md) |
| [`MeshColliderLibrary.h`](../../../../../../src/Engine/Engine/Physics/Collider/MeshColliderLibrary.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/MeshColliderLibrary.cpp) | 静的メッシュの BVH とキャッシュ | [ColliderLibraries.md](ColliderLibraries.md) |
| [`TerrainColliderLibrary.h`](../../../../../../src/Engine/Engine/Physics/Collider/TerrainColliderLibrary.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/TerrainColliderLibrary.cpp) | sim 専用の地形データ | [ColliderLibraries.md](ColliderLibraries.md) |
| [`Shape2DLibrary.h`](../../../../../../src/Engine/Engine/Physics/Collider/Shape2DLibrary.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/Shape2DLibrary.cpp) | `.shape2d.json`、耳刈り、プリズムのスープと凸包 | [ColliderLibraries.md](ColliderLibraries.md) |
| [`SpriteShapeCollider.h`](../../../../../../src/Engine/Engine/Physics/Collider/SpriteShapeCollider.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/SpriteShapeCollider.cpp) | `SpriteShape2D` の輪郭を静的な辺の箱として供給 | [ColliderLibraries.md](ColliderLibraries.md) |
| [`ConvexSelfTest.h`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexSelfTest.cpp) | 凸包の回帰テスト `RunConvexSelfTest` | [ConvexHull.md](ConvexHull.md) |
| [`MeshShapeSelfTest.h`](../../../../../../src/Engine/Engine/Physics/Collider/MeshShapeSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/MeshShapeSelfTest.cpp) | スキン付きメッシュの形の回帰テスト `RunMeshShapeSelfTest` | [ColliderLibraries.md](ColliderLibraries.md) |

## 3. 全体図

```mermaid
flowchart TD
    CC["ColliderComponent<br>shape / meshAsset"] --> MP["Rigid/Shapes.cpp<br>MakePose"]
    MP -->|"shape=3"| ML["MeshColliderLibrary<br>BVH"]
    MP -->|"shape=4"| TL["TerrainColliderLibrary"]
    MP -->|"shape=5"| CL["ConvexColliderLibrary"]
    MP -->|"shape=6,7"| SL["ShapeLibrary2D"]
    CL --> CH["ConvexHull<br>BuildConvexHull"]
    SL --> CH
    SL --> ML
    CL <--> MC[".mcvx"]
    MP --> Pose["ShapePose<br>meshData"]
    Pose --> CV["ConvexCollision<br>convex::Collide ほか"]
    CH --> CV
    SS["SpriteShapeColliders"] -->|"StaticShape"| PS["PhysicsSystem"]
    CV --> PS
```

`MakePose` が `meshData` に各ライブラリの結果を入れた `ShapePose` を作り、`Shapes.cpp` の判定関数がそれを解く。ライブラリは `SimInit.cpp` の `InstallSimLibraries` で注入される。

## 4. 形状番号と実体の対応

`collidershape::` の番号（`Components.h`）と、`ShapePose::meshData` の実体。

| 番号 | 名前 | `meshData` の型と取得元 | 動的剛体 |
|---|---|---|---|
| 0 | `kSphere` | なし | 可 |
| 1 | `kBox` | なし | 可 |
| 2 | `kCapsule` | なし | 可 |
| 3 | `kMesh` | `MeshColliderData*`（`meshcol::Resolve`） | 不可（静的 / kinematic 専用） |
| 4 | `kTerrain` | `TerrainCollisionData*`（`terraincol::Resolve`） | 不可（静的 / kinematic 専用） |
| 5 | `kConvex` | `ConvexHullData*`（`convexcol::Resolve`） | 可 |
| 6 | `kPolygon2D` | 静的は `shape2d::ResolveSoup`、動的は `shape2d::ResolveHull` | 可（凸包に置き換わる。凹みは埋まる） |
| 7 | `kEdge2D` | 線分ごとの薄い箱へ展開（`shapes::ExpandEdge2D`） | 静的専用 |

`kMesh` と `kTerrain` は `meshAsset` を共有し、`kMesh` はメッシュ資産、`kTerrain` は `.terrain.json` を指す。`meshData` が `nullptr` のままなら、判定はすべて「衝突なし」に落ちる（`Shapes.h`）。

## 5. 処理の流れ

起動時と毎 Tick の流れ。

1. 起動時: `InstallSimLibraries` が `meshcol::Install`、`convexcol::Install`、`terraincol::Install`、`shape2d::Install` を呼ぶ。
2. 毎 Tick（フェーズ 3.6）: `PhysicsSystem::Update` が静的・動的コライダーを集める。そのたびに `MakePose` が `meshcol::Resolve` 等を呼び、ライブラリは初回だけ生成してキャッシュする。
3. 同じ `Update` の中で、`StaticShapeSource` の `Collect`（または `CollectWithin`）が呼ばれ、`SpriteShapeColliders` が輪郭の箱を追加する。
4. 接触の生成では、凸包が絡むペアが `convex::` に回される。

Tick の中での位置づけは [../README.md](../README.md) を参照。

## 6. 前提と落とし穴

- **決定論の根拠が各所にある。** 凸包の生成は入力順に依らない。BVH は `(重心, 三角形番号)` でソートして構築し、照会結果は昇順に整列する。SAT は軸の列挙順を固定し、同値は先着にする。いずれも反復回数は固定で、収束判定を使わない。
- **クックとフレッシュ生成はビット同一。** `.mcvx` を使うかどうかでワールドハッシュが変わってはいけない。
- **スキン付きメッシュはバインドポーズの形。** FBX の cm 単位のスキンは、描画と同じ大きさで形を作る。アニメーションには追従しない。
- **ライブラリはメインスレッド専用。** 注入先がファイルスコープのポインタなので、スレッドをまたいで使わない。
- **`Clear` と破片。** `ConvexColliderLibrary::Clear` を本番経路で呼ぶときは `fracturelib::Library()->ReregisterAll()` を対で呼ぶ。

詳細は各ページの「前提と落とし穴」を参照。

## 7. テスト

| テスト | スイート名 | 固定している性質 |
|---|---|---|
| `RunConvexSelfTest`（`ConvexSelfTest.cpp`） | `convex`（Fast 層） | 凸包の生成が入力順に依らない、体積・重心・慣性が解析値と一致、縮退入力は箱に落ちる、blob の往復、無限ループ回帰 |
| `RunMeshShapeSelfTest`（`MeshShapeSelfTest.cpp`） | `meshshape`（Fast 層） | スキン付きメッシュの凸包・メッシュコライダー・ModalSound が描画のバインドポーズと同じ大きさになる |

スイートの登録は `src/Editor/SelfTest/SelfTestSuites.cpp`。衝突判定（`convex::`）、BVH、耳刈り、地形コライダーの検証は `Rigid/PhysicsSelfTest.cpp` が受け持つ。詳しくは各ページの「テスト」を参照。

## 8. 関連

- 詳細ページ: [ConvexHull.md](ConvexHull.md) / [ConvexCollision.md](ConvexCollision.md) / [ColliderLibraries.md](ColliderLibraries.md)
- [../README.md](../README.md) — Physics の入口
- [../Rigid/README.md](../Rigid/README.md) — 形状を使う側（`MakePose`、`shapes::Collide`、剛体ソルバ）
- [../Fracture/README.md](../Fracture/README.md) — 破片の凸包
- 設計の背景: `docs/history/physics-replay.md`（ソースのコメントが参照している）
