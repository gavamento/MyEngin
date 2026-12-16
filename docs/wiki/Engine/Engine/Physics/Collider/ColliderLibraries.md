# Collider/ColliderLibraries — 形状データの供給元（メッシュ・地形・凸包・2D・スプライト）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`MeshColliderLibrary`](../../../../../../src/Engine/Engine/Physics/Collider/MeshColliderLibrary.h) / [`TerrainColliderLibrary`](../../../../../../src/Engine/Engine/Physics/Collider/TerrainColliderLibrary.h) / [`ConvexColliderLibrary`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexColliderLibrary.h) / [`Shape2DLibrary`](../../../../../../src/Engine/Engine/Physics/Collider/Shape2DLibrary.h) / [`SpriteShapeCollider`](../../../../../../src/Engine/Engine/Physics/Collider/SpriteShapeCollider.h) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) 「Compound colliders and convex hulls (M60e, M60f)」、§10.13（2D assets）、[ADR-033](../../../../../../docs/adr/ADR-033-2d-lane.md)、[ADR-019](../../../../../../docs/adr/ADR-019-guid-subasset-keys.md)（`guid://` のサブアセットキー） |
| 確認したコミット | `2863e97` |

`Collider.shape` が 3（メッシュ）、4（地形）、5（凸包）、6（2D 多角形）、7（2D 辺）のときに、`ColliderComponent::meshAsset` の `AssetID` を衝突用データへ引く層。フォルダ全体の入口は [README.md](README.md)。

## 1. 役割

- `AssetID` から、衝突用の形状データを遅延生成して持つ（キャッシュ）。
- 形状の導出は純関数にし、決定論を保つ。
- 物理側（`Rigid/Shapes.cpp`）へ、`meshcol::Resolve` などの名前空間関数で注入する。未接続・未登録は `nullptr` を返し、呼び出し側が「衝突なし」に落とす。

受け持たないこと。

- 形状どうしの衝突判定 → `docs/wiki/Engine/Engine/Physics/Rigid/README.md`、凸体は [ConvexCollision.md](ConvexCollision.md)
- 凸包そのものの生成 → [ConvexHull.md](ConvexHull.md)
- 描画側の地形キャッシュ（`TerrainSystem`）。物理は描画のキャッシュを読まない（後述）

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`MeshColliderLibrary.h`](../../../../../../src/Engine/Engine/Physics/Collider/MeshColliderLibrary.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/MeshColliderLibrary.cpp) | 静的メッシュコライダーの BVH 構築、AABB 照会、キャッシュ |
| [`TerrainColliderLibrary.h`](../../../../../../src/Engine/Engine/Physics/Collider/TerrainColliderLibrary.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/TerrainColliderLibrary.cpp) | sim 専用の地形データのロードとキャッシュ |
| [`ConvexColliderLibrary.h`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexColliderLibrary.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexColliderLibrary.cpp) | 凸包の遅延生成、キャッシュ、`.mcvx` クック |
| [`Shape2DLibrary.h`](../../../../../../src/Engine/Engine/Physics/Collider/Shape2DLibrary.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/Shape2DLibrary.cpp) | `.shape2d.json` の読み書き、耳刈り、プリズムのスープと凸包 |
| [`SpriteShapeCollider.h`](../../../../../../src/Engine/Engine/Physics/Collider/SpriteShapeCollider.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/SpriteShapeCollider.cpp) | `SpriteShape2D` の輪郭を静的な辺の箱として物理へ渡す供給口 |
| [`MeshShapeSelfTest.h`](../../../../../../src/Engine/Engine/Physics/Collider/MeshShapeSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/MeshShapeSelfTest.cpp) | スキン付きメッシュの形の回帰テスト |

## 3. 全体図

```mermaid
flowchart LR
    Loop["SimInit.cpp<br>InstallSimLibraries"] -->|"Install"| Mesh["MeshColliderLibrary<br>meshcol::Resolve"]
    Loop -->|"Install"| Conv["ConvexColliderLibrary<br>convexcol::Resolve"]
    Loop -->|"Install"| Terr["TerrainColliderLibrary<br>terraincol::Resolve"]
    Loop -->|"Install"| S2D["ShapeLibrary2D<br>shape2d::Resolve*"]
    Res["RenderResources<br>meshes / skinnedModels"] --> Mesh
    Res --> Conv
    Conv <-->|"読み書き"| Cook[".mcvx<br>CookedCache"]
    S2D -->|"soup / hull"| Mesh
    Shapes["Rigid/Shapes.cpp<br>MakePose"] -->|"meshData"| Mesh
    Shapes --> Conv
    Shapes --> Terr
    Shapes --> S2D
    Sprite["SpriteShapeColliders"] -->|"StaticShape"| Phys["PhysicsSystem<br>StaticShapeSource"]
```

注入は `SimInit.cpp` の `InstallSimLibraries` が行う（起動時）。破棄前に `UninstallSimLibraries` が `nullptr` を入れて外す。持ち主は `EngineLoop` と `HeadlessSim`。

## 4. 主要な型

### 4.1 `MeshColliderData` と `MeshBvhNode`（`MeshColliderLibrary.h`）

| 型 | メンバー | 意味 |
|---|---|---|
| `MeshBvhNode` | `minX..maxZ` | ローカル AABB |
| | `left`, `right` | 内部ノードは子の index。葉は `left == -1` |
| | `triStart`, `triCount` | 葉のみ。`triOrder` の範囲 |
| `MeshColliderData` | `positions` | ローカル頂点 |
| | `indices` | `3 * triCount`。メッシュの元の index 順のまま |
| | `triOrder` | BVH の葉が参照する三角形番号列。構築時に並べ替える |
| | `nodes` | `[0]` が root。三角形 0 枚なら空 |

### 4.2 `MeshColliderLibrary`

| メンバー | 型 | 意味 |
|---|---|---|
| `resources_` | `RenderResources*` | `Init` で受ける。`meshes` と `skinnedModels` を引く |
| `cache_` | `unordered_map<uint64_t, unique_ptr<MeshColliderData>>` | `AssetID.value` をキーに持つ。`unique_ptr` なので、返したポインタは後の `Get`（再ハッシュ）で無効にならない |

### 4.3 `TerrainCollisionData` と `TerrainColliderLibrary`

| 型 | メンバー | 意味 |
|---|---|---|
| `TerrainCollisionData` | `data` | `TerrainAsset::TerrainData`（高さ配列など） |
| | `minHeight`, `maxHeight` | ワールド Y（`heightBase` 込み）。ロード時に 1 回だけ測る。毎回測ると O(W×H) |
| `TerrainColliderLibrary` | `cache_` | 成功したロードのキャッシュ（`unique_ptr`） |
| | `failed_` | 解決に失敗した ID。毎 Tick のロード試行を止める負のキャッシュ |

### 4.4 `ConvexColliderLibrary`

| メンバー | 型 | 意味 |
|---|---|---|
| `resources_` | `RenderResources*` | `Init` で受ける |
| `cache_` | `unordered_map<uint64_t, unique_ptr<ConvexHullData>>` | `AssetID.value` → 凸包 |
| `tables_` | `unordered_map<wstring, CookTable>` | ソースパスごとの `.mcvx` の表。`CookTable` は `vector<pair<string, ConvexHullData>>` で、key（メッシュ登録名）の昇順 |

### 4.5 `Shape2D` と `ShapeLibrary2D`（`Shape2DLibrary.h`）

| メンバー | 型 | 意味 |
|---|---|---|
| `hash` | `uint64_t` | `ShapeLibrary2D` のキー（GUID）。`ColliderComponent::meshAsset` が持つ値 |
| `name`, `path` | `string`, `wstring` | 表示名と元ファイル |
| `points` | `vector<XMFLOAT2>` | 形状のローカル XY 平面の点列。z は `depth` の厚みで中心 0 |
| `closed` | `bool` | `kEdge2D` だけが見る。多角形は常に閉じる |
| `edgeRadius` | `float` | `kEdge2D` の線分の半厚。既定 `kDefaultShape2DEdgeRadius`（0.02） |
| `depth` | `float` | z 方向の全厚。既定 `kDefaultShape2DDepth`（1.0） |
| `soup` | `MeshColliderData` | 静的多角形用のプリズム三角形スープ。点が 3 未満なら空 |
| `hull` | `ConvexHullData` | 動的多角形用のプリズムの凸包。点が 3 未満なら空 |

`ShapeLibrary2D` は `std::map<uint64_t, Shape2D> shapes_` を持つ。`std::map` にしてあるのは、列挙順がハッシュの反復順に依らないようにするため。

### 4.6 `SpriteShapeColliders`

`StaticShapeSource`（`Rigid/StaticShapeSource.h`）の実装。持ち主は `EngineLoop` / `HeadlessSim`。

| メンバー | 型 | 意味 |
|---|---|---|
| `cache_` | `std::map<EntityKey, EntityCache>` | 持ち主（`index` + `generation`）ごとのキャッシュ |
| `lastBoxCount_` | `size_t` | 直近の `Collect` が返した箱の数（計測用） |
| `EntityCache::contentHash` | `uint64_t` | 点列・閉じる・滑らかの内容ハッシュ（FNV-1a） |
| `EntityCache::polyline` | `vector<XMFLOAT2>` | `spriteshape::EvaluateSpline` で評価した折れ線 |
| `EntityCache::closed` | `bool` | `spriteshape::IsClosedOutline` の結果 |
| `EntityCache::col` | `ColliderComponent` | 箱の `StaticShape::col` が指す先。`std::map` の要素なのでアドレスが動かない |

sim 状態は持たない（キャッシュは導出値）ので、snapshot とハッシュの配線は要らない（ヘッダのコメント）。

## 5. 主要な関数

| 関数 | 入力 → 出力 |
|---|---|
| `BuildMeshColliderData(positions, indices, out)` | 頂点と index → BVH 付きデータ。範囲外 index を持つ三角形は落とす。純関数 |
| `MeshGatherTris(m, min, max, out, maxOut)` | ローカル AABB と重なる三角形番号を昇順で `out` へ。戻り値は書いた数。呼び出し元は `Rigid/Shapes.cpp` と `Navigation/NavBakeInput.cpp` |
| `MeshColliderLibrary::Get(id)` | `AssetID` → `const MeshColliderData*`。未登録・CPU 頂点なし・スキン未登録は `nullptr`（キャッシュしない） |
| `ConvexColliderLibrary::Get(id)` | `AssetID` → `const ConvexHullData*`。`.mcvx` にあれば読み、なければ `BuildConvexHull` して表へ足す |
| `TerrainColliderLibrary::Get(id)` | `AssetID` → `const TerrainCollisionData*`。`assetguid::ResolvePath` でパスを引き、`TerrainAsset::Load` する |
| `Register(id, data)` | 任意データを直接登録（セルフテスト・手続き生成メッシュ用）。同 ID は差し替え |
| `Clear()` | `ConvexColliderLibrary` は `cache_` と `tables_` の両方を捨てる。`MeshColliderLibrary` / `TerrainColliderLibrary` は `cache_` のみ |
| `TriangulatePolygon2D(points, outTris)` | 多角形 → 三角形の添字列。耳刈り |
| `Shape2D::RebuildDerived()` | `points` / `depth` から `soup` と `hull` を作り直す |
| `ShapeLibrary2D::LoadFromFile(path)` / `Register(path, shape)` | `.shape2d.json` を読み、キー `HashForPath` で登録。失敗時は 0 |
| `shape2d::Resolve` / `ResolveSoup` / `ResolveHull` | `AssetID` → `Shape2D` / スープ / 凸包。未接続・未登録・点が 3 未満は `nullptr` |
| `SpriteShapeColliders::Collect` / `CollectWithin` | 持ち主 index 昇順で、輪郭の線分ごとの薄い箱 `StaticShape` を `out` へ足す |

## 6. 処理の流れ

### 6.1 凸包の取得（`ConvexColliderLibrary::Get`）

```mermaid
flowchart TD
    A["Get(meshAsset)"] --> B{"cache_ にある?"}
    B -->|"はい"| Z["返す"]
    B -->|"いいえ"| C{"メッシュ登録あり<br>CPU 頂点あり<br>スキン解決済み?"}
    C -->|"いいえ"| N["nullptr<br>(キャッシュしない)"]
    C -->|"はい"| D["ConvexCookSourcePath(name)<br>= guid:// から元ファイルのパス"]
    D --> E{"パスあり?"}
    E -->|"なし (手続き生成)"| F["BuildConvexHull"]
    E -->|"あり"| G["LoadTable(.mcvx)"]
    G --> H{"表に key あり?"}
    H -->|"あり"| I["表の凸包をコピー"]
    H -->|"なし"| J["BuildConvexHull<br>表へ昇順挿入<br>SaveTable"]
    F --> K["cache_ へ"]
    I --> K
    J --> K
    K --> Z
```

- スキン付きメッシュ（FBX）の頂点は、`MeshShapePositions`（`Renderer/Mesh/MeshShape.h`）が、描画のバインドポーズのパレットを掛けて返す。FBX のスキンはエンティティが恒等で、cm→m の 0.01 をパレットが持つため、`Mesh::positions` のままだと描画より 100 倍大きい形になる。スキンが未登録（後から登録されうる）なら `nullptr` を返し、`Get` は何もキャッシュしない。
- 形はアニメーションに追従しない。ポーズは描画専用でハッシュに載らない。追従すると描画の状態をシミュレーションに持ち込むことになる（`engine_spec.md` の同節）。
- `.mcvx` の読み書きは `CookedCache` に任せる。`CookedCache::Enabled()` でなければ読まない。`Sealed()`（配布ビルドの封印キャッシュ）または表が空のときは書かない。

### 6.2 `.mcvx` ファイル

| 項目 | 内容 |
|---|---|
| 拡張子 | `.mcvx`（`kConvexExt`）。`.mmdl` / `.mpcm` に続く第 3 の種 |
| 表の構造 | `kTableVersion`（1）、件数、`(keyLen, key, ConvexHull blob)` の並び。件数の上限 `kTableSanityCap`（4096） |
| key | メッシュ登録名 `"guid://<16hex>#mesh0#prim0"` |
| クック元の引き方 | `ConvexCookSourcePath` → `assetkey::SourcePathForSubAssetKey`（`.msfm` と共用）。GUID が解決できない・接頭辞が無い（手続き生成）は空 |
| 書き足し | 要求された分だけを遅延で足す。表の key 昇順を保つ（blob を決定的にするため） |
| 壊れた blob | `LoadTable` が警告を出して表を空にする。次の `SaveTable` で作り直される |

`SerializeConvexTable` / `DeserializeConvexTable` は、セルフテストから直接呼べるように公開してある。

## 7. アルゴリズム解説

### 7.1 静的メッシュの BVH（`BuildMeshColliderData`）

- **構造。** AABB ツリー。葉の三角形数は最大 `kLeafTris`（8）、深さは最大 `kMaxDepth`（32）で打ち切る（縮退データ対策）。
- **分割。** 範囲内の重心の AABB で最長の軸を選び（同長は X → Y → Z の順）、`(重心, 三角形番号)` でソートして中央で二分する（`mid = count / 2`）。タイブレークが三角形番号なので、入力メッシュだけで結果が決まる。
- **ノードの AABB。** 範囲内の三角形の全頂点から取る。
- **照会（`MeshGatherTris`）。** 固定長 64 の明示スタックで反復する。`right` を先に積み `left` を後に積むので、left 先行の深さ優先になる。葉に着いたら `maxOut` まで三角形番号を書く。最後に `std::sort` で昇順に整列する。**走査順に依らない昇順**にすることで、判定の順序を決定的にする。
- **計算量。** 構築は各階層でソートするので `O(N log² N)`。照会は AABB の重なりに比例する。

呼び出し側（`Shapes.cpp`）は、他形状のワールド AABB（マージン込み）をメッシュのローカル AABB に変換してから `MeshGatherTris` を呼び、候補の上限 `kMeshMaxCandidates`（256）で受ける。

### 7.2 耳刈り（`TriangulatePolygon2D`）

- 残っている頂点の添字を反時計回りに並べる（符号付き面積が負なら逆順）。
- 各頂点について、外積（`Cross2`）が `kCollinearCross`（1e-9）を超える凸頂点で、三角形の内側（辺上を含む）に他の頂点がなければ、その頂点を「耳」として切る。
- 外積が ±`kCollinearCross` 以内の共線頂点は、面積 0 の三角形を出さずに頂点だけ落とす。
- 耳が見つからない入力（自己交差など）でも、先頭を強制的に切って必ず終わる。
- 計算量は最悪 `O(n³)`。`kMaxShape2DPoints`（512）で点数を抑える。編集中の毎フレーム再構築でも固まらないようにするため（ヘッダのコメント）。

### 7.3 2D 形状の導出（`Shape2D::RebuildDerived`）

点列を `depth` の厚みのプリズムにする。頂点は前面（`+z`、`[0, n)`）と背面（`-z`、`[n, 2n)`）の 2 組。

- 前後面: 耳刈りの三角形。背面は `(n + a, n + c, n + b)` と順を反転する。
- 側面: 反時計回りの辺 `u→v` ごとに外向きの四角形（三角形 2 枚）。
- `soup` は `BuildMeshColliderData`（静的）、`hull` は `BuildConvexHull`（動的）で作る。点が 3 未満なら両方とも空。
- 動的多角形は凸包になるので、凹みは埋まる（`Shapes.h` の `UseHullForDynamicPolygon2D`）。

### 7.4 スプライトシェイプの辺の箱（`SpriteShapeColliders`）

1. `SpriteShape2DComponent`（`collider` が真）と `LocalTransform` を持つ有効なエンティティを集め、`entity.index` 昇順に整列する。アーキタイプの走査順に依存しない。
2. 生きていない・`collider` を外した持ち主のキャッシュを捨てる。
3. 持ち主ごとに内容ハッシュ（`FnvMix` による FNV-1a。浮動小数はビット列で混ぜる）を作る。変わっていれば `EvaluateSpline` で折れ線を作り直す。
4. 折れ線の線分ごとに `shapes::MakeSegmentBox2D` で薄い箱を作る。半厚は `kSpriteShapeColliderHalfThickness`（0.1）× XY のうち大きいほうのスケール絶対値、z の半厚は `kSpriteShapeColliderDepth`（1.0）の半分 × `|sz|` 。スケールは符号つきで点に掛ける（鏡映を失わない）。
5. `CollectWithin` では、箱の AABB が動かす物体の範囲（`MotionRegions`）のどれにも届かなければ、その持ち主の箱を返さない。結果は絞らない `Collect` と同じ接触になる。

## 8. 前提と落とし穴

- **メインスレッド専用。** `meshcol` / `convexcol` / `terraincol` / `shape2d` の注入先は、ファイルスコープのポインタ 1 本。`EngineLoop` が起動時に `Install` し、ライブラリの破棄前に `nullptr` を入れて外す。
- **キャッシュしない条件。** メッシュ未登録、CPU 頂点なし、スキン未登録は、後からロードされうるのでキャッシュしない。
- **地形は描画側のキャッシュを読まない。** 物理が描画のキャッシュを読むと、「絵を出したかどうか」でシミュレーションが変わる（ヘッドレスや `--warp`）。そのため `TerrainColliderLibrary` は独立にロードする（`TerrainColliderLibrary.h` のコメント）。
- **`ConvexColliderLibrary::Clear` と破片。** 本番経路で呼ぶなら `fracturelib::Library()->ReregisterAll()` を対で呼ぶこと。さもないと破片の凸包（`shape=5`）が黙って無視され、すり抜ける（M80、ADR-021。`Clear` のコメント）。`FractureLibrary` は凸包を `ConvexColliderLibrary` へ登録している。
- **クックと生成のビット同一。** `.mcvx` から読んだ凸包とフレッシュ生成した凸包はビット同一でなければならない。崩れるとキャッシュの有無でワールドハッシュが変わる。
- **`ShapeLibrary2D` のキー。** `HashForPath` は `assetkey::Resolve(NormalizePathKey(path))`。移動・改名済みのアセットは `.meta` の GUID がキーで、未移動なら path-hash と同値。
- **`Shape2D` はワールドハッシュ対象外。** 「再生時に同じ資産がある」前提（ヘッダのコメント）。
- **`Sanitize`。** JSON から読んだ値は、非有限の点を落とし、点数を `kMaxShape2DPoints` に、`edgeRadius` を [1e-4, 100]、`depth` を [1e-3, 1000] に丸めてから導出データを作る。
- **`MeshGatherTris` のスタック。** 深さ上限 32 に対しスタックは 64 要素で、`top + 2 <= 64` を満たさないときは子を積まず黙って捨てる。通常の入力では起きない設計。

## 9. テスト

### 9.1 `RunMeshShapeSelfTest`（スイート名 `meshshape`、Fast 層）

FBX の cm 単位のスキンで、凸包・メッシュコライダー・ModalSound の形が描画のバインドポーズと同じ大きさ（100 倍にならない）になることを確かめる。

| 節 | 固定している性質 |
|---|---|
| 頂点の変換 | cm の rig では重みつき頂点が 1/100 になる。重みのない頂点はそのまま。スキン配列が頂点数と合わなければ拒否 |
| 凸包（`shape=5`） | cm スキンの凸包が 1 m の立方体（100 m ではない）。スキンのないメッシュは頂点をそのまま使う。別のライブラリで 2 回作ってもビット一致 |
| スキンが後から登録される | スキン未登録の間は形を作らずキャッシュもしない。登録後に描画の大きさで作る |
| メッシュコライダー（`shape=3`） | cm スキンの三角形が描画の大きさ |
| ModalSound | 焼く形（ボクセル化の枠）が描画の大きさ。同じ立方体を m で作った場合と同じフレームで焼ける |
| モデルクックの往復 | `ModelCook` の blob を往復しても、メッシュとスキンの結びつき（`skinKey`）が残る。`Replay` でもフレッシュロードと同じく結ばれる（`.mcvx` ではなく `.mmdl` 側） |
| 実アセット（FBX） | `Player_Researcher_FP.fbx` のスキン付き部品がすべて自分のスキンに結ばれ、凸包が描画の箱に収まる |
| 実アセット（glTF） | スキン付きメッシュは結ばない（形は従来どおり） |

### 9.2 ほかのテストでの検証

- 耳刈りと 2D 形状: `Rigid/PhysicsSelfTest.cpp` が `TriangulatePolygon2D` を L 字・時計回り・共線頂点・蝶ネクタイ（自己交差）で呼ぶ。
- 地形コライダー: `Rigid/PhysicsSelfTest.cpp` が `TerrainColliderLibrary` に直接登録して解く。`Editor/SelfTest/TerrainSelfTest.cpp` にも参照がある。
- `SpriteShapeColliders`: `Rendering/Sprite2D/SpriteShapeSelfTest.cpp` が参照している。内容の細部は未確認。
- クック元パスの引き方 `ConvexCookSourcePath`: `Asset/SubAssetKeySelfTest.cpp` が、`guid://` キーの解決・接頭辞なし・GUID 未解決の空返しを固定する。`Modal/ModalSelfTest.cpp` は `assetkey::SourcePathForSubAssetKey` と一致することを固定する。
- `.mcvx` の表そのもの（`SerializeConvexTable` / `DeserializeConvexTable`）を呼ぶテストは、`src/` の検索では見つからなかった（ヘッダは「selftest から直接叩けるように公開」と書く）。`.mcvx` 1 件ぶんの blob（`SerializeConvexHull`）は [ConvexHull.md](ConvexHull.md) の `RunConvexSelfTest` が往復を固定する。
- メッシュコライダーの BVH（`BuildMeshColliderData`）は `Rigid/PhysicsSelfTest.cpp` と `Xpbd/XpbdSelfTest.cpp` が、自作の板を登録して使う。BVH 自体を単体で検証するテストは、このフォルダには無い。

## 10. 関連

- [README.md](README.md) — Collider フォルダの入口
- [ConvexHull.md](ConvexHull.md) / [ConvexCollision.md](ConvexCollision.md)
- Rigid（`MakePose` が `meshData` へ注入、`StaticShapeSource` の受け手）: `docs/wiki/Engine/Engine/Physics/Rigid/README.md`
- Fracture（`ConvexColliderLibrary` へ破片の凸包を登録）: `docs/wiki/Engine/Engine/Physics/Fracture/README.md`
- Asset（`CookedCache`、`TerrainAsset`）: `docs/wiki/Engine/Engine/Asset/README.md`
- Loop（`SimInit.cpp` が `Install` する）: `docs/wiki/Engine/Engine/Loop/README.md`
