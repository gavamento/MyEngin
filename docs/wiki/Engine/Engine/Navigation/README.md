# Engine/Navigation — ナビメッシュと 2D グリッド経路探索

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Navigation/`](../../../../../src/Engine/Engine/Navigation/)（26 ファイル、約 13,500 行） |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md)（NavMesh の節）、[ADR-023](../../../../adr/ADR-023-navmesh.md) |
| 外部ライブラリ | Recast Navigation v1.6.0（[`external/recastnavigation/`](../../../../../external/recastnavigation/)、パッチ一覧は [`PATCHES.md`](../../../../../external/recastnavigation/PATCHES.md)） |
| 確認したコミット | `2863e97` |

## 1. 役割

このフォルダは 2 つの経路探索を持つ。

- **ナビメッシュ**（3D）。静的コライダーの三角形から歩行面を焼き（ベイク）、実行時に `NavMeshAgent` を歩かせる。ベイクと実行時の保持は Recast Navigation（Recast = ベイク、Detour = 経路クエリ、DetourTileCache = 動的な障害物、DetourCrowd = 群衆）を使う。このフォルダはそれを呼び出す側であり、ボクセル化・領域分割・輪郭・ポリゴン生成のアルゴリズム本体は外部ライブラリにある。
- **2D グリッド A\***（`GridNav2D`）。`Tilemap` の衝突セルの上を歩く `GridAgent2D` 用。ナビメッシュとは独立した自前の A\*。

このフォルダがやること。

- World（`NavMeshSurface`、`NavMeshObstacle`、`NavMeshModifier`、`NavMeshLink`、`NavMeshAgent`）から、ベイク入力と実行時のオーバーレイ（障害物・塗り替え・Link）を集める。
- ベイク結果を `.mnav` に保存し、実行時に `dtNavMesh` へ組み立てる。
- tick ごとに障害物などを同期し、`dtCrowd` で Agent を動かし、結果を `CharacterController.moveInput` へ書く。
- ナビメッシュの状態を `SimSnapshot` に保存・復元し、ワールドハッシュへ畳む。

このフォルダがやらないこと。

| 受け持たないこと | 担当 |
|---|---|
| `NavMeshAgent` などのコンポーネント定義 | [Core/Ecs](../../Core/Ecs/README.md)（`Components.h`） |
| 重力・接地・衝突、段差を登る処理 | [Physics](../Physics/README.md)（`CharacterController`） |
| 行動の判断（目的地の決定） | [AI](../AI/README.md)（BehaviorTree）、[Perception](../Perception/README.md) |
| スナップショット全体の書式とワールドハッシュの合成 | [Replay](../Replay/README.md) |
| 描画（半透明の塗りのパス） | [Rendering](../Rendering/README.md)（このフォルダは頂点列を作るだけ） |
| スクリプト API の ABI スロット | [Script](../Script/README.md) |

## 2. 構成ファイル

| ファイル | 役割 | 解説ページ |
|---|---|---|
| [`NavBakeInput.h`](../../../../../src/Engine/Engine/Navigation/NavBakeInput.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/NavBakeInput.cpp) | World から三角形を集める。セルサイズの自動決定。Surface のグループ化 | [ベイク入力と資産](ベイク入力と資産.md) |
| [`NavBake.h`](../../../../../src/Engine/Engine/Navigation/NavBake.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/NavBake.cpp) | 入力の準備、入力ハッシュ、全タイルのベイクと `dtNavMeshParams` の決定 | [ベイク入力と資産](ベイク入力と資産.md) |
| [`NavMeshAsset.h`](../../../../../src/Engine/Engine/Navigation/NavMeshAsset.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/NavMeshAsset.cpp) | `.mnav` の直列化・読み書き、`NavTileStore` の組み立て | [ベイク入力と資産](ベイク入力と資産.md) |
| [`NavTileCacheSupport.h`](../../../../../src/Engine/Engine/Navigation/NavTileCacheSupport.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/NavTileCacheSupport.cpp) | タイル 1 枚のベイク（`NavBakeTileLayers`）、`NavTileStore`、`NavMeshProcess`、`dtCrowd` の保存・復元 | [ボクセル化と層](ボクセル化と層.md)、[タイルメッシュ生成](タイルメッシュ生成.md)、[NavTileStore](NavTileStore.md) |
| [`NavLinkGen.h`](../../../../../src/Engine/Engine/Navigation/NavLinkGen.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/NavLinkGen.cpp) | ベイク時の Off-Mesh Link（飛び降り・飛び越え）の自動生成 | [障害物とModifierとLink](障害物とModifierとLink.md) |
| [`NavFilterLibrary.h`](../../../../../src/Engine/Engine/Navigation/NavFilterLibrary.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/NavFilterLibrary.cpp) | エリアのフィルタ資産（`.navfilter.json`） | [障害物とModifierとLink](障害物とModifierとLink.md) |
| [`NavSystem.h`](../../../../../src/Engine/Engine/Navigation/NavSystem.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/NavSystem.cpp) | 実行時の持ち主。Surface の読み込み、同期、Agent の移動、クエリ、スナップショット | [エージェント移動](エージェント移動.md)、[経路探索とクエリ](経路探索とクエリ.md) |
| [`NavDebugDraw.h`](../../../../../src/Engine/Engine/Navigation/NavDebugDraw.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/NavDebugDraw.cpp) | 半透明の塗り・輪郭・タイル境界の頂点列 | [デバッグ表示](デバッグ表示.md) |
| [`GridNav2D.h`](../../../../../src/Engine/Engine/Navigation/GridNav2D.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/GridNav2D.cpp) | 2D グリッド A\*（`GridNavSystem`） | [2Dグリッド経路探索](2Dグリッド経路探索.md) |
| [`NavDeterminismSelfTest.h`](../../../../../src/Engine/Engine/Navigation/NavDeterminismSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/NavDeterminismSelfTest.cpp) | Recast の決定性と復元の試験 | 9 節 |
| [`NavSurfaceSelfTest.h`](../../../../../src/Engine/Engine/Navigation/NavSurfaceSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/NavSurfaceSelfTest.cpp) | 入力収集・ベイク・`.mnav`・Surface の試験 | 9 節 |
| [`NavAgentSelfTest.h`](../../../../../src/Engine/Engine/Navigation/NavAgentSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/NavAgentSelfTest.cpp) | Agent・障害物・Modifier・Link・スクリプト API・スナップショットの試験 | 9 節 |
| [`GridNav2DSelfTest.h`](../../../../../src/Engine/Engine/Navigation/GridNav2DSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Navigation/GridNav2DSelfTest.cpp) | 2D グリッド A\* の試験 | 9 節 |

## 3. ページ一覧

| ページ | 内容 |
|---|---|
| [ベイク入力と資産](ベイク入力と資産.md) | 三角形の収集、セルサイズの式、入力ハッシュ、全タイルのベイク、`.mnav` の書式 |
| [ボクセル化と層](ボクセル化と層.md) | `NavBakeTileLayers` が呼ぶ Recast の段階（ボクセル化、フィルタ、コンパクト化、浸食、層分割） |
| [タイルメッシュ生成](タイルメッシュ生成.md) | `dtTileCache::buildNavMeshTile` の段階（領域分割、輪郭、ポリゴン生成）と `NavMeshProcess` |
| [NavTileStore](NavTileStore.md) | 層の所有、`Commit` と正規化、状態の保存・復元、歩行面の高さ |
| [障害物とModifierとLink](障害物とModifierとLink.md) | 障害物・塗り替え・Off-Mesh Link の仕様化と差分同期、Link の自動生成、フィルタ資産 |
| [経路探索とクエリ](経路探索とクエリ.md) | A\*、直線化、エリアコスト、スクリプト API のクエリ、歩行面への高さ補正 |
| [エージェント移動](エージェント移動.md) | `NavSystem::Update` の流れ、`dtCrowd` との同期、到着・詰まり判定、Link の渡り、スナップショットとハッシュ |
| [2Dグリッド経路探索](2Dグリッド経路探索.md) | `GridNavSystem` の A\* と追従 |
| [デバッグ表示](デバッグ表示.md) | `NavDebugView` の塗りと適応分割 |

## 4. 全体図

```mermaid
flowchart TD
    subgraph Bake["ベイク（エディタのワーカー or 試験）"]
        W1["World<br>Collider と Surface"] --> BI["NavPrepareBakeInputs<br>三角形スープ + 設定"]
        BI --> BT["NavBakeTile × タイル数<br>NavBakeTileLayers"]
        BT --> LG["NavGenerateLinks<br>（generateLinks のとき）"]
        LG --> MN["NavMeshAsset::Data<br>.mnav"]
    end
    subgraph Run["実行時（tick ごと）"]
        MN --> BS["NavMeshAsset::BuildStore<br>NavTileStore"]
        W2["World<br>Obstacle / Modifier / Link"] --> SO["NavSystem::SyncObstacles<br>差分 + Commit"]
        BS --> SO
        SO --> UP["NavSystem::UpdateSurface<br>dtCrowd::update"]
        W3["World<br>NavMeshAgent + CC"] --> UP
        UP --> CC["CharacterController.moveInput"]
    end
    BS --> DV["NavDebugView<br>描画フレーム"]
    UP --> SS["SimSnapshot Nav 節<br>WorldHasher"]
```

## 5. Tick の中の位置

`NavSystem` は [`TickRunner.cpp`](../../../../../src/Engine/Engine/Loop/TickRunner.cpp) が呼ぶ（呼び出し位置は [Loop](../Loop/README.md) を参照）。`stepSim` が真の tick だけで走る。

```mermaid
sequenceDiagram
    participant T as "TickRunner"
    participant B as "BehaviorTree"
    participant N as "NavSystem"
    participant G as "GridNavSystem"
    participant P as "PhysicsSystem"
    T->>B: "Update（目的地を書く）"
    T->>N: "Update（フェーズ 3.4b）"
    Note over N: "同期 → crowd 更新 → moveInput"
    T->>G: "Update（直後）"
    T->>P: "Update（フェーズ 3.6）"
    T->>N: "PostPhysics（Link の渡りで位置を上書き）"
```

- `BehaviorTree` の `Update` は `NavSystem*` を受け取る（`ts.navSystem` を渡している）。ナビメッシュの前に走り、同じ tick に歩き出せる。
- `GridNavSystem::Update` は `NavSystem::Update` の直後、物理の前。書いた `moveInput.x` / `jumpSpeed` を物理が同じ tick で読む。
- `PostPhysics` は物理の後、`TransformSystem` の前。

## 6. 共通の定数と規約

エリアは 16 種（`kNavAreaCount = 16`、[`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h)）。`NavTileCacheSupport.h` の定義は次のとおり。

| 定数 | 値 | 意味 |
|---|---|---|
| `kNavAreaWalkable` | 0 | 歩行可。TileCache の層では 63（`DT_TILECACHE_WALKABLE_AREA`）で表され、`NavMeshProcess` が 0 に写す |
| `kNavAreaNotWalkable` | 1 | 歩行不可。層では 0（`DT_TILECACHE_NULL_AREA`）。ポリゴンのフラグが 0 になる |
| `kNavAreaCountMax` | 16 | エリア数の上限 |
| `kNavFlagWalk` | `0x01` | エリア 0 のポリゴンフラグ |
| `kNavFlagAllAreas` | `0xFFFF` | 全エリア |
| `kNavNoPaint` | `0xFF` | `NavObstacleSpec.area` がこの値なら塗り替えではなく切り抜き |
| `kNavFnvSeed` | `14695981039346656037` | FNV-1a 64 bit の初期値。ハッシュはすべてこれで畳む |
| `kLinkMoveThreshold` | 0.05 m | Link の入口・出口がこれ以下の動きなら作り直さない |
| `kNavGeneratedLinkKeyBit` | `1 << 63` | 自動生成 Link の `key` の印 |
| `kNavGeneratedLinkUserIdBit` | `1 << 31` | 自動生成 Link の `userId` の印 |
| `kNavGeneratedLinkArea` | 2 | 自動生成 Link のエリア（Jump） |
| `kNavMaxObstacles` | 128 | Surface ごとの障害物の最大数（`dtTileCacheParams::maxObstacles`） |
| `kNavMaxGeneratedLinks` | 4096 | 1 回のベイクで作る Link の上限 |
| `kCrowdCapacity`（`NavSystem.cpp`） | 128 | `dtCrowd` の容量（Surface ごと） |

ポリゴンのフラグは「エリア `i` なら `1 << i`」で、歩行不可（エリア 1）だけ 0 にする。`dtQueryFilter` の include フラグへ Agent の `areaMask` を入れると、通れるエリアの集合になる。

決定性の取り決め（[AGENTS.md](../../../../../AGENTS.md) 4.2 に対応）。

- 同じ種類のものを処理する順序は、エンティティキー `(index, generation)` の昇順にそろえる（Agent、障害物、Modifier、Link、Surface のグループ）。アーキタイプの走査順は使わない。
- 時間はすべて tick。`NavAgentSlot` の `noProgressTicks`、`linkTick` などが tick 数を持つ。
- 乱数は `NavSystem::QueryRandomPoint` が呼び出し側の `Pcg32` を使う。Recast の `findRandomPoint` 系は使わない（`frand` が引数なしの関数ポインタでコンテキストを渡せないため。[`PATCHES.md`](../../../../../external/recastnavigation/PATCHES.md) の末尾）。
- `std::chrono` は `NavSystemStats` の計測だけに使う。sim の状態にもハッシュにも入らない。

## 7. 前提と落とし穴

- **履歴依存の除去が決定性の要**。`dtNavMesh` のリンク順は `addTile` / `removeTile` の履歴で変わり、A\* の同点の選び方が変わる。`NavTileStore::Commit` が全タイルをスロット番号順に入れ直して履歴を消す。詳細は [NavTileStore](NavTileStore.md)。
- **Recast のパッチ 6 件**が前提。状態の保存のため `MAX_ITERS_PER_UPDATE` を実質無制限にし（経路要求を同じ update で完走させる）、`dtLocalBoundary` に `friend` を足している。Recast を更新するときは [`PATCHES.md`](../../../../../external/recastnavigation/PATCHES.md) を引き継ぐ。
- **ベイクは sim の外**。ベイクの `NavBakeTileLayers`、`NavGenerateLinks` はワーカースレッドから呼べる（World に触れない）。`NavPrepareBakeInputs` と `NavCollectTriangles` は `MeshColliderLibrary` などの資産を引くのでメインスレッド専用。
- **`.mnav` の読み込みはメインスレッド専用**（ファイル I/O とログ）。`NavSystem::Update` が `SyncSurfaces` で読む。
- **ベイクの結果が変わる変更**（入力収集、Recast 設定、球の分割数）をしたら `NavMeshAsset::kNavBakeVersion` を上げる。入力ハッシュに混ざるので、版が違えば別のファイルになる。
- **ビット一致の根拠は実測**。ADR-023 決定 2 によれば、Debug / Release の Editor と Server.exe で `NavDeterminismSelfTest` のハッシュ 16 個が一致した。`/fp:precise` と `/arch` が前提で、`Common.props` を変えた構成では再確認が要る。
- **三角関数の使用箇所**。`NavBakeInput.cpp` は球の三角形化で三角関数を使わない（コメントに「CRT の sin / cos は構成ごとの定数畳み込みで最後の桁が変わりうる」とある）。一方、sim の中の `NavSystem.cpp` の `TurnToward` と `QueryRandomPoint` は `std::sin` / `std::cos` / `std::atan2` を使っている。ソースにその理由の説明は見つからなかった（未確認）。
- **ABI**。`NavAgentPath`（`kNavPathMaxPolys = 256`、`kNavPathMaxCorners = 256`）は ABI の `MyeNavPath` と並びを合わせる（`EngineApiTable.cpp` の `static_assert`）。

## 8. ADR・仕様書と実装の食い違い

- ADR-023 決定 4 は `NavCollectTriangles(world, タイルのAABB, collectLayerMask, soup)` と書くが、現在の関数は `NavCollectTriangles(World&, const std::vector<NavCollectRange>&, NavTriangleSoup&)` で、範囲ごとの `collectLayerMask` は `NavCollectRange` に入っている。
- ADR-023 決定 11 は「Link は `.mnav` に入れない」とする。これは手置きの `NavMeshLink` の話で、M84e（ADR 決定 14 の E）の自動生成 Link は `NavMeshAsset::Data::links` として `.mnav`（形式 2）に入る。ADR 側にも注記がある。
- ADR-023 決定 12 の見出しは「ABI v24 = 139 スロット」だが、現在の版は決定 12 末尾のとおり v26 以降へ進んでいる。この文書は ABI の数値を扱わない。

## 9. テスト

| ファイル | 呼び出し関数 | 固定している性質 |
|---|---|---|
| [`NavDeterminismSelfTest.cpp`](../../../../../src/Engine/Engine/Navigation/NavDeterminismSelfTest.cpp) | `RunNavDeterminismSelfTest` | 固定ジオメトリ（床・段差・登れない壁・坂・足場・柱）のベイク、`dtNavMesh`、経路クエリのハッシュ。障害物の追加と削除、履歴依存の実証（正規化を切るとリンク順が割れる）、`dtCrowd` 100 tick と保存→復元の一致、保存の所要時間 |
| [`NavSurfaceSelfTest.cpp`](../../../../../src/Engine/Engine/Navigation/NavSurfaceSelfTest.cpp) | `RunNavSurfaceSelfTest` | 入力収集（1）、ベイク（2）、セルサイズの自動決定と入力ハッシュ（2b）、`.mnav` の読み書き（3）、形状ごとの三角形化（4a: mesh / convex / terrain）、コンポーネントの保存とハッシュ（4b）、`NavSystem` の読み込み（5）、Surface のグループ化（6） |
| [`NavAgentSelfTest.cpp`](../../../../../src/Engine/Engine/Navigation/NavAgentSelfTest.cpp) | `RunNavAgentSelfTest` | 庭（段差・坂・孤島・NoPath・Inactive・Idle）、傾斜設定、段差の量子化、すれ違い、スナップショットの Nav 節（空の `NavSystem` へ復元して連続実行と一致）、Presence gate、容量 128、障害物、表示、高さ、形状、TileCache の更新時間、詰まり検出、Modifier とフィルタ、Link（3 種、実行時の編集、渡りの途中の復元、削除・移動、警告、親付き）、スクリプト API（12、12b、12c）、細かい制御（13a〜13g）、Link の自動生成（14） |
| [`GridNav2DSelfTest.cpp`](../../../../../src/Engine/Engine/Navigation/GridNav2DSelfTest.cpp) | `RunGridNav2DSelfTest` | 穴・段差のジャンプ、到達不能、展開上限、Inactive、2 ワールド並走のハッシュ一致、スナップショット往復 |

`NavAgentSelfTest` の項目番号はソースの `// ---- N.` コメントのとおり。登録は [`SelfTestSuites.cpp`](../../../../../src/Editor/SelfTest/SelfTestSuites.cpp) で、層は `navdeterminism`・`navsurface`・`gridnav2d` が Fast、`navagent` が Full。`naveditor`（`RunNavEditorSelfTest`）もあるがこのフォルダの外にあり、本書の対象外。ADR-023 によると `tools\replay_verify.bat` の `nav` ジョブ（`--nav-demo`）も Debug・Release・Server.exe で PASS している（M82j、M84 の時点）。

## 10. 関連

- [ADR-023](../../../../adr/ADR-023-navmesh.md) — 方式、決定論、状態の復元、既知の限界
- [`PATCHES.md`](../../../../../external/recastnavigation/PATCHES.md) — Recast へのパッチ 6 件
- [AI](../AI/README.md) — BehaviorTree。目的地を書く側
- [Perception](../Perception/README.md) — 知覚
- [Replay](../Replay/README.md) — `SimSnapshot` と `WorldHasher`
- [Loop](../Loop/README.md) — `TickRunner` のフェーズ
- [Core/Ecs](../../Core/Ecs/README.md) — コンポーネントの定義
