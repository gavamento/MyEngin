# 組み込みコンポーネント — AI とナビゲーション

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h)、[`Components.cpp`](../../../../../src/Engine/Core/Ecs/Components.cpp) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4（Object Model）、§11.2 |
| 確認したコミット | `2863e97` |

## 1. 役割

NavMesh、知覚、ビヘイビアツリー、巡回路。索引と登録順の説明は [Components.md](Components.md) にある。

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
| [`NavMeshSurfaceComponent`](#navmeshsurfacecomponent) | `NavMeshSurface` | 71 | 26 |
| [`NavMeshAgentComponent`](#navmeshagentcomponent) | `NavMeshAgent` | 72 | 26 |
| [`NavMeshObstacleComponent`](#navmeshobstaclecomponent) | `NavMeshObstacle` | 73 | 6 |
| [`NavMeshModifierComponent`](#navmeshmodifiercomponent) | `NavMeshModifier` | 74 | 3 |
| [`NavMeshLinkComponent`](#navmeshlinkcomponent) | `NavMeshLink` | 75 | 8 |
| [`AIPercept`](#aipercept) | — | — | 8 |
| [`AIPerceptionComponent`](#aiperceptioncomponent) | `AIPerception` | 76 | 32 |
| [`AIStimulusSourceComponent`](#aistimulussourcecomponent) | `AIStimulusSource` | 77 | 5 |
| [`BehaviorTreeComponent`](#behaviortreecomponent) | `BehaviorTree` | 78 | 8 |
| [`PatrolRouteComponent`](#patrolroutecomponent) | `PatrolRoute` | 79 | 4 |

## 4. 各コンポーネント

### `NavMeshSurfaceComponent`

- 登録名 `NavMeshSurface`、TypeId 71、フラグ なし
- 参照するファイル（Grep）: `NavBake`、`NavBakeInput`、`NavDebugDraw`、`NavSystem`、`SimSnapshot`。Editor の 7 ファイル

> ナビメッシュのベイク範囲と設定。ベイク結果 (.mnav) は navAsset が GUID で指す。 hash 対象 = 設定値と navAsset。表示フラグだけ kFieldNoHash (描画専用)。 ベイク寸法 (agentRadius 等) はベイク時の定数で、実行時の CharacterController とは別物 (M82 spec 2. #6)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `agentTypeId` | `int32_t` | `0` | `Int32` | エージェント種別。Agent と Surface の対応キー |
| `center` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 範囲の中心。ベイク範囲 (エンティティのローカル空間) |
| `size` | `DirectX::XMFLOAT3` | `{ 20.0f, 10.0f, 20.0f }` | `Float3` | 範囲の大きさ |
| `agentRadius` | `float` | `0.3f` | `Float` 範囲 0.05〜5.0 | エージェント半径 |
| `agentHeight` | `float` | `1.8f` | `Float` 範囲 0.2〜10.0 | エージェント高さ |
| `maxClimb` | `float` | `0.3f` | `Float` 範囲 0.0〜5.0 | 登れる段差。登れる段差 (m)。CC.stepOffset の既定と揃える。Agent の CC は stepOffset がこれ以上必要 |
| `maxSlopeDeg` | `float` | `45.0f` | `Float` 範囲 0.0〜89.0 | 登れる傾斜 (度)。設定値。実効の上限は atan(maxClimb / (2 * cellSize)) にも縛られる (autoCellSize が揃える) |
| `cellSize` | `float` | `0.3f` | `Float` 範囲 0.05〜2.0 | セルの大きさ。autoCellSize が false のときだけ使う |
| `cellHeight` | `float` | `0.1f` | `Float` 範囲 0.02〜1.0 | セルの高さ |
| `tileSize` | `int32_t` | `48` | `Int32` 範囲 16.0〜128.0 | タイルの大きさ (セル)。1 タイルの一辺 (セル数)。既定のセル 0.15 m で 20 x 20 m が 3 x 3 枚 (旧 32 は 5 x 5 枚で遅く大きい) |
| `collectLayerMask` | `uint32_t` | `0xFFFFFFFFu` | `UInt32` | 入力レイヤー。入力にするコライダーのレイヤー集合 |
| `areaCosts` | `float[kNavAreaCount]` | `{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f }` | 要素ごとに補助関数・マクロで登録 |  |
| `navAsset` | `AssetID` | `{}` | `AssetRef` | ナビメッシュ資産。.mnav (null = 未ベイク) |
| `drawNavMesh` | `bool` | `true` | `Bool` NoHash | ナビメッシュを描く。輪郭の描画 (kFieldNoHash) |
| `drawTileBounds` | `bool` | `false` | `Bool` NoHash | タイル境界を描く。タイル境界の描画 (kFieldNoHash) |
| `drawAgentPaths` | `bool` | `true` | `Bool` NoHash | エージェントの経路を描く。この Surface の Agent の経路 (コリドーの角) の描画 (kFieldNoHash、M82c) |
| `autoCellSize` | `bool` | `true` | `Bool` | セルの大きさを自動で決める。true: セルを agentRadius / maxClimb / maxSlopeDeg から決める (NavResolveCellSize) |
| `drawNavMeshFill` | `bool` | `true` | `Bool` NoHash | ナビメッシュの塗りを描く。半透明の塗りの描画 (kFieldNoHash、M82e) |
| `drawObstacles` | `bool` | `true` | `Bool` NoHash | 障害物を描く。実行時に NavMesh を切り抜いている障害物の枠線の描画 (kFieldNoHash、M82f) |
| `drawLinks` | `bool` | `true` | `Bool` NoHash | リンクを描く。NavMeshLink の線 (入口 -> 出口と矢印) の描画 (kFieldNoHash、M82h) |
| `generateLinks` | `bool` | `false` | `Bool` | リンクを自動生成。Link の自動生成 (M84e、Unity の Generate Links)  ベイクの最後にナビメッシュの外周を調べ、飛び降り・飛び越えの Link を .mnav に焼く。グループ (M84b) では leader の値を使う |
| `dropHeight` | `float` | `2.0f` | `Float` 範囲 0.0〜20.0 | 飛び降りの高さ。飛び降りられる高さ (m)。Agent Type の写し |
| `jumpDistance` | `float` | `1.0f` | `Float` 範囲 0.0〜20.0 | 飛び越えの距離。飛び越えられる隙間の幅 (m、縁から縁)。Agent Type の写し |
| `generatedLinkTraversal` | `int32_t` | `navlinktraversal::kJump` | `Int32` | 生成リンクの渡り方。生成した Link の渡り方。ベイクには入らず、渡り始めに読む (変えても再ベイクは要らない) |
| `generatedLinkSpeed` | `float` | `3.5f` | `Float` 範囲 0.1〜50.0 | 生成リンクを渡る速さ |
| `generatedLinkJumpHeight` | `float` | `0.5f` | `Float` 範囲 0.0〜20.0 |  |

### `NavMeshAgentComponent`

- 登録名 `NavMeshAgent`、TypeId 72、フラグ なし
- 参照するファイル（Grep）: `AnimatorController`、`BehaviorTreeSystem`、`NavSystem`、`SimSnapshot`。Editor の 1 ファイル
- 登録箇所のコメント: M82c: NavMesh Agent (TypeId=72、末尾 append)。実行状態 3 本は NavSystem が毎 tick 書く (読み取り専用)

> ナビメッシュ上を目的地へ歩くエージェント (M82c)。**CharacterController 必須**: NavSystem が dtCrowd で求めた速度を CharacterController.moveInput へ書き、重力・接地・衝突は CC が担う。 同じエンティティに AgentBrain があれば、後に走る NavSystem の moveInput が勝つ。 hash 対象 (実行状態の status / remainingDistance / pathPartial は NavSystem が毎 tick 書く sim 状態)。 destination は ABI の Get/SetComponentField で書ける

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `agentTypeId` | `int32_t` | `0` | `Int32` | エージェント種別。同じ値の Surface に乗る |
| `speed` | `float` | `3.5f` | `Float` 範囲 0.0〜50.0 | 最高速度。最高速度 (m/s) |
| `acceleration` | `float` | `8.0f` | `Float` 範囲 0.1〜200.0 | 加速度。最大加速度 (m/s^2) |
| `angularSpeedDeg` | `float` | `360.0f` | `Float` | 旋回速度 (度/秒)。進行方向への旋回速度 (度/秒)。0 なら回転しない |
| `stoppingDistance` | `float` | `0.1f` | `Float` | 停止距離。目的地までこの距離以内で Arrived |
| `radius` | `float` | `0.3f` | `Float` 範囲 0.05〜5.0 | 回避の半径。回避用の半径 |
| `height` | `float` | `1.8f` | `Float` 範囲 0.2〜10.0 | 回避の高さ |
| `avoidanceQuality` | `int32_t` | `2` | `Int32` | 回避の品質。0 = 回避なし (すり抜ける) / 1..3 = 回避の品質 (大きいほど重い) |
| `destination` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 目的地 |
| `hasDestination` | `bool` | `false` | `Bool` | 目的地あり |
| `status` | `int32_t` | `navagentstatus::kIdle` | `Int32` ReadOnly | 状態。実行状態 (kFieldReadOnly) |
| `remainingDistance` | `float` | `0.0f` | `Float` ReadOnly | 残り距離。経路に沿った残りの距離の見積り |
| `pathPartial` | `bool` | `false` | `Bool` ReadOnly | 部分経路。目的地まで届かず、届く限りの最寄りへ向かっている |
| `areaMask` | `uint32_t` | `0xFFFFFFFFu` | `UInt32` | 歩けるエリア。歩いてよいエリアの集合 (ビット i = エリア i、M82g)。0 = どこも歩けない |
| `linkComplete` | `bool` | `false` | `Bool` | リンク完了。Link の渡り (M82h)  Manual の Link で止まっている間に true を書くと、出口へ移って渡り終える (NavSystem が false に戻す) |
| `linkStart` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` ReadOnly | リンクの入口。渡っている Link の入口 (ワールド。kFieldReadOnly、渡っていない間は前回の値) |
| `linkEnd` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` ReadOnly | リンクの出口。同じく出口 |
| `navFilter` | `AssetID` | `{}` | `AssetRef` | エリアのフィルタ。エリアのフィルタ (M84c)  .navfilter.json。Surface の areaCosts を上書きし、通れないエリアを足す (null = Surface のまま) |
| `isStopped` | `bool` | `false` | `Bool` | 停止中。細かい制御 (M84d、Unity の NavMeshAgent と同じ意味)  目的地と経路を保ったまま、加速度に従って減速して止まる (Stuck にはならない) |
| `autoBraking` | `bool` | `true` | `Bool` | 自動ブレーキ。経路の終点の手前 (半径の 2 倍) で減速する。false なら最高速度のまま着く |
| `avoidancePriority` | `int32_t` | `50` | `Int32` 範囲 0.0〜99.0 | 回避の優先度。0..99。小さいほど優先: 近傍との組で避ける量を (自分+1) : (相手+1) で分ける |
| `separationWeight` | `float` | `2.0f` | `Float` 範囲 0.0〜20.0 | 分離の強さ。近傍の Agent から離れようとする強さ (回避の品質 1 以上で効く) |
| `updatePosition` | `bool` | `true` | `Bool` | 位置を更新。false: moveInput を書かない (ルートモーション・スクリプトが desiredVelocity を見て動かす) |
| `updateRotation` | `bool` | `true` | `Bool` | 回転を更新。false: 進行方向へ回さない |
| `desiredVelocity` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` ReadOnly | 望む速度。回避後の望む速度 (kFieldReadOnly) |
| `nextPosition` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` ReadOnly | 次の位置。Nav がこの tick に進めた足元の位置 (ワールド。kFieldReadOnly) |

### `NavMeshObstacleComponent`

- 登録名 `NavMeshObstacle`、TypeId 73、フラグ なし
- 参照するファイル（Grep）: `NavSystem`、`SimSnapshot`。Editor の 3 ファイル
- 登録箇所のコメント: M82f: NavMesh Obstacle (TypeId=73、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変

> ナビメッシュを動的に切り抜く障害物 (M82f)。carve が立っていると NavSystem が tick 頭に TileCache へ 追加・移動・撤去し、その tick の Agent の経路から新しいタイルを使う。carve が倒れていると何もしない (Unity の carve=false は回避専用だが、dtCrowd には動く障害物の回避が無いので対象外)。 形はエンティティのワールド変換に従う: Box は y 軸まわりの回転だけなら回転した箱のまま、傾いていれば回転後の AABB で切り抜く、 Cylinder は y 軸まわりの回転を無視し、radius は max(|sx|, |sz|)・height は |sy| 倍する。 hash 対象 (全フィールド)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `shape` | `int32_t` | `navobstacleshape::kBox` | `Int32` | 形 |
| `center` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 中心。ローカル中心 |
| `size` | `DirectX::XMFLOAT3` | `{ 1.0f, 1.0f, 1.0f }` | `Float3` | 大きさ (Box)。Box の寸法 |
| `radius` | `float` | `0.5f` | `Float` 範囲 0.01〜50.0 | 半径 (Cylinder)。Cylinder |
| `height` | `float` | `1.0f` | `Float` 範囲 0.01〜50.0 | 高さ (Cylinder)。Cylinder (中心から上下に半分ずつ) |
| `carve` | `bool` | `true` | `Bool` | ナビメッシュを切り抜く |

### `NavMeshModifierComponent`

- 登録名 `NavMeshModifier`、TypeId 74、フラグ なし
- 参照するファイル（Grep）: `NavSystem`、`SimSnapshot`。Editor の 3 ファイル
- 登録箇所のコメント: M82g: NavMesh Modifier (TypeId=74、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変

> ナビメッシュの範囲内のエリアを書き換える箱 (M82g)。ベイクには焼き込まず、NavSystem が毎 tick の状態を TileCache の層の上へ塗る (Obstacle と同じ tick 境界の同期確定)。動かす・外す・増やすがそのまま効き、 同じセルに重なれば entity キーの大きい方が勝つ。形はワールド変換に従う (y 回転だけなら実形、傾けると外接 AABB)。 area 0 = 歩行可 / 1 = 歩行不可 (その範囲は歩けなくなる) / 2 = Jump / 3..15 = ユーザー定義。 hash 対象 (全フィールド)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `center` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 中心。ローカル中心 |
| `size` | `DirectX::XMFLOAT3` | `{ 2.0f, 2.0f, 2.0f }` | `Float3` | 大きさ |
| `area` | `int32_t` | `3` | `Int32` 範囲 0.0〜15.0 | エリア。0..15 |

### `NavMeshLinkComponent`

- 登録名 `NavMeshLink`、TypeId 75、フラグ なし
- 参照するファイル（Grep）: `NavSystem`、`SimSnapshot`。Editor の 3 ファイル
- 登録箇所のコメント: M82h: NavMesh Link (TypeId=75、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変

> 離れた 2 点の歩行面をつなぐ Off-Mesh Link (M82h)。start / end はローカル座標 (エンティティの変換に従う)。 ベイクには入れず、NavSystem が毎 tick の状態を TileCache のタイルへ差し込む (Obstacle / Modifier と同じ tick 境界の同期確定)。 片方向 (bidirectional = false) の Link は end から start へは使われない。area は 2 = Jump が既定 (Agent の areaMask と Surface の areaCosts がそのまま効く)。hash 対象 (全フィールド)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `start` | `DirectX::XMFLOAT3` | `{ -1.0f, 0.0f, 0.0f }` | `Float3` | 入口 |
| `end` | `DirectX::XMFLOAT3` | `{ 1.0f, 0.0f, 0.0f }` | `Float3` | 出口 |
| `width` | `float` | `1.0f` | `Float` 範囲 0.1〜20.0 | 幅。両端が歩行面から外れていてもよい幅 (m)。半分が吸着半径 |
| `bidirectional` | `bool` | `true` | `Bool` | 双方向 |
| `area` | `int32_t` | `2` | `Int32` 範囲 0.0〜15.0 | エリア。0..15 |
| `traversal` | `int32_t` | `navlinktraversal::kJump` | `Int32` | 渡り方 |
| `traversalSpeed` | `float` | `3.5f` | `Float` 範囲 0.1〜50.0 | 渡る速さ。Linear / Jump で渡る速さ (m/s) |
| `jumpHeight` | `float` | `1.0f` | `Float` 範囲 0.0〜20.0 | ジャンプの高さ。Jump の弧の高さ (m。両端の高い方からではなく、直線からの持ち上げ) |

### `AIPercept`

- 単独では登録しない要素型
- 参照するファイル（Grep）: `BehaviorTreeSystem`、`EngineAPI`、`PerceptionSystem`。Editor の 1 ファイル

> 知覚している相手 1 件。PerceptionSystem だけが書く。パディングが出ないよう 8 バイト境界で並べてある (64 バイト)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `target` | `EntityID` | `kNullEntity` | `percepts` の要素として登録 | 相手。名乗らない音 (instigator 無し) は kNullEntity の 1 件にまとめる |
| `lastSensedTick` | `uint64_t` | `0` | `percepts` の要素として登録 | 最後に知覚した tick (有効なのは先頭 perceivedCount 件だけ) |
| `currentSenses` | `uint32_t` | `0` | `percepts` の要素として登録 | この tick に知覚した感覚 (perceptionsense のビット) |
| `lastSenses` | `uint32_t` | `0` | `percepts` の要素として登録 | 最後に知覚した tick の感覚 |
| `lastSensedPos` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `percepts` の要素として登録 | 最後に知覚した位置 (視覚 = 見られる点、聴覚 = 音の位置) |
| `strength` | `float` | `0.0f` | `percepts` の要素として登録 | 最後に知覚した強さ (視覚 1 - 距離/半径、聴覚 減衰後の音量、ダメージ 量、接触 1) |
| `velocity` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `percepts` の要素として登録 | 視覚で続けて見た位置から求めた速度 (予測用) |
| `predictedPos` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `percepts` の要素として登録 | 見失った後の予測位置 (見えている間は lastSensedPos) |

### `AIPerceptionComponent`

- 登録名 `AIPerception`、TypeId 76、フラグ なし
- 参照するファイル（Grep）: `BehaviorTreeSystem`、`PerceptionSystem`、`SimSnapshot`。Editor の 2 ファイル

> 見る・聞く側 (M83)。PerceptionSystem が毎 tick 結果 (percepts) を書く。 前方 = エンティティのワールド行列の +Z、目 = ワールド位置 + (0, eyeHeight, 0)。 見えるのは AIStimulusSource を持つ相手だけで、陣営 (faction) と hostileMask で敵・味方・中立を分ける。 結果と保留欄は sim 状態 (hash 対象・スナップショットは World 節)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `sightEnabled` | `bool` | `true` | `Bool` | 視覚。視覚 |
| `hearingEnabled` | `bool` | `true` | `Bool` | 聴覚 |
| `damageEnabled` | `bool` | `true` | `Bool` | ダメージ |
| `touchEnabled` | `bool` | `true` | `Bool` | 接触 |
| `sightRadius` | `float` | `15.0f` | `Float` 範囲 0.0〜500.0 | 見える距離。見つける距離 |
| `loseSightRadius` | `float` | `18.0f` | `Float` | 見失う距離。見えている相手を見失う距離 (sightRadius 未満なら sightRadius として扱う) |
| `fovDeg` | `float` | `90.0f` | `Float` 範囲 0.0〜360.0 | 視野角 (度)。視野角 (全角) |
| `eyeHeight` | `float` | `1.6f` | `Float` 範囲 -10.0〜20.0 | 目の高さ。目の高さ (ワールド m、scale を掛けない) |
| `autoSuccessRange` | `float` | `0.5f` | `Float` | 必ず気付く距離。この距離以内は角度と遮蔽に関係なく見える |
| `losLayerMask` | `uint32_t` | `0xFFFFFFFFu` | `UInt32` | 視線を遮るレイヤー。視線を遮るコライダーのレイヤー |
| `hearingMode` | `int32_t` | `hearingmode::kDistance` | `Int32` | 聴覚の方式。聴覚 |
| `hearingRange` | `float` | `20.0f` | `Float` 範囲 0.0〜500.0 | 聞こえる距離。この距離より遠い音は聞こえない |
| `hearingThreshold` | `float` | `0.05f` | `Float` | 聞こえる音量。減衰後の音量がこれ未満なら聞こえない |
| `faction` | `int32_t` | `1` | `Int32` 範囲 0.0〜static_cast<loat>(kMaxFactions - 1 | 陣営。陣営  自分の陣営 (0..31)。既定はプレイヤー (AIStimulusSource の既定 0) の敵 |
| `hostileMask` | `uint32_t` | `0xFFFFFFFFu` | `UInt32` | 敵の陣営。bit i = 陣営 i は敵。自分の陣営は常に味方 |
| `detectEnemies` | `bool` | `true` | `Bool` | 敵に気付く |
| `detectNeutrals` | `bool` | `false` | `Bool` | 中立に気付く |
| `detectFriendlies` | `bool` | `false` | `Bool` | 味方に気付く |
| `hearUnaffiliated` | `bool` | `true` | `Bool` | 所属の無い音も聞く。AIStimulusSource を持たない音源 (投げた石など) の音も聞く |
| `forgetTicks` | `int32_t` | `600` | `Int32` 範囲 0.0〜36000.0 | 忘れるまで (tick)。記憶と予測  最後に知覚してからこの tick が過ぎた相手を忘れる |
| `predictionTicks` | `int32_t` | `60` | `Int32` 範囲 0.0〜3600.0 | 予測する長さ (tick)。見失った後、最後の速度で何 tick 先まで予測するか |
| `drawDebug` | `bool` | `true` | `Bool` NoHash | デバッグ表示。Play 中に視線・最後の位置・予測位置の線を描く (kFieldNoHash) |
| `perceivedCount` | `int32_t` | `0` | `Int32` ReadOnly | 知覚している数。結果 (PerceptionSystem が書く、読み取り専用)  percepts の先頭から有効な件数 |
| `seenCount` | `int32_t` | `0` | `Int32` ReadOnly | 見えている数。この tick に見えている相手の数 |
| `percepts` | `AIPercept[kMaxPercepts]` | `{}` | 要素ごとに補助関数・マクロで登録 |  |
| `pendingNoiseSource` | `EntityID` | `kNullEntity` | `EntityRef` Hidden、ReadOnly | 保留欄 (ReportNoise / ReportDamage が書き、次の Update が消費する)  1 tick に届く音・ダメージは強い 1 件だけ残す (同じ強さなら先に届いた方)。スクリプトの LateUpdate や OnCollision から報告しても取りこぼさないよう、報告はコンポーネントに溜めて次の Update… |
| `pendingNoisePos` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` Hidden、ReadOnly |  |
| `pendingNoiseStrength` | `float` | `0.0f` | `Float` Hidden、ReadOnly | 0 = 保留なし |
| `pendingDamageSource` | `EntityID` | `kNullEntity` | `EntityRef` Hidden、ReadOnly |  |
| `pendingDamagePos` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` Hidden、ReadOnly |  |
| `pendingDamageAmount` | `float` | `0.0f` | `Float` Hidden、ReadOnly | 0 = 保留なし |
| `forwardAxis` | `int32_t` | `perceptionforward::kZ` | `Int32` | 前方の軸。視野の前方 (M94u、末尾 append)  perceptionforward。2D は kX |

### `AIStimulusSourceComponent`

- 登録名 `AIStimulusSource`、TypeId 77、フラグ なし
- 参照するファイル（Grep）: `BehaviorTreeSystem`、`PerceptionSystem`、`SimSnapshot`
- 登録箇所のコメント: M83a: AI Stimulus Source (末尾 append)。知覚される側

> 知覚される側 (M83、UE の AIPerceptionStimuliSource)。付いていないエンティティは見えない。 プレイヤーにも付ける。陣営は AIPerception.faction と同じ番号空間

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `faction` | `int32_t` | `0` | `Int32` 範囲 0.0〜static_cast<loat>(kMaxFactions - 1 | 陣営。0..31。既定 0 = プレイヤー |
| `targetHeight` | `float` | `1.0f` | `Float` 範囲 -10.0〜20.0 | 見られる点の高さ。見られる点の高さ (ワールド m、エンティティ位置から上へ) |
| `sightEnabled` | `bool` | `true` | `Bool` | 見られる。見られる |
| `hearingEnabled` | `bool` | `true` | `Bool` | 音を聞かれる。自分が出した音が聞かれる |
| `touchEnabled` | `bool` | `true` | `Bool` | 触れて気付かれる。触れたら気付かれる |

### `BehaviorTreeComponent`

- 登録名 `BehaviorTree`、TypeId 78、フラグ なし
- 参照するファイル（Grep）: `BehaviorTreeSystem`、`BlackboardLibrary`、`BtDemoDriver`、`EngineAPI`、`ScriptTypes`、`SimSnapshot`、`TickRunner`。Editor の 5 ファイル

> ビヘイビアツリーで動くエンティティ (M85、UE の BehaviorTreeComponent + Blackboard)。 木と実行状態 (ブラックボード・実行中のノード) は BehaviorTreeSystem が表で持ち、BT 節に入る。 ここにあるのは設定と、システムが毎 tick 写す表示用の値 (読み取り専用だが sim 状態なので hash 対象)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `tree` | `AssetID` | `{}` | `AssetRef` | ビヘイビアツリー。.bt.json |
| `enabled` | `bool` | `true` | `Bool` | 有効。false の間は止まる (実行中なら Abort。ブラックボードは保つ) |
| `drawDebug` | `bool` | `false` | `Bool` NoHash | デバッグ表示。SceneView に実行中のタスク名などを出す (描画専用、NoHash) |
| `status` | `int32_t` | `btstatus::kIdle` | `Int32` ReadOnly | 状態 |
| `activeNodeId` | `int32_t` | `-1` | `Int32` ReadOnly | 実行中のノード。実行中の一番深いノードの id。-1 = 無し |
| `lastAbortTick` | `int32_t` | `-1` | `Int32` ReadOnly | 最後の Abort の tick。最後にノードを Abort した tick。-1 = まだ無い |
| `bbEntityKey` | `char[kBtEntityInitialCount][kBtEntityKeyBytes]` | `{}` | 要素ごとに補助関数・マクロで登録 | Entity キーの初期値 (木を始める / やり直すときにブラックボードへ書く)。キー名が BB に無い・Entity 型でない組、 値が null の組は書かない (.bb.json の初期値はアセットなのでシーンのエンティティを指せない代わり) |
| `bbEntityValue` | `EntityID[kBtEntityInitialCount]` | `{}` | 要素ごとに補助関数・マクロで登録 |  |

### `PatrolRouteComponent`

- 登録名 `PatrolRoute`、TypeId 79、フラグ なし
- 参照するファイル（Grep）: `BehaviorTreeLibrary`、`BehaviorTreeSystem`、`SimSnapshot`。Editor の 4 ファイル

> 巡回ルート (M85、BT の Patrol タスクが読む)。点はこのエンティティのローカル座標で、ワールド位置は エンティティのワールド行列 x 点。「次の点」は巡回する側 (Patrol ノード) の状態で、ここには持たない

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `mode` | `int32_t` | `patrolmode::kLoop` | `Int32` | モード |
| `pointCount` | `int32_t` | `0` | `Int32` Hidden | points / waitTicks の先頭から有効な件数 (0..kMaxPatrolPoints) |
| `points` | `DirectX::XMFLOAT3[kMaxPatrolPoints]` | `{}` | 要素ごとに補助関数・マクロで登録 |  |
| `waitTicks` | `int32_t[kMaxPatrolPoints]` | `{}` | 要素ごとに補助関数・マクロで登録 | 点に着いてから次へ向かうまでの待ち (tick) |

## 5. 前提と落とし穴

- `AIPercept` は単独で登録しない要素型で、`AIPerceptionComponent::percepts` の各要素を補助マクロ `MYE_PERCEPT_SLOT` で 1 欄ずつ登録する。
- 固定長配列（巡回点、Blackboard の初期値、エリアのコスト）は配列型のフィールドが無いため、要素ごとに名前を付けて登録する。

## 6. 関連

- [Components.md](Components.md) — 索引、登録順、フラグ
- [README.md](README.md) — ECS 全体
- [Engine/Engine/Navigation](../../Engine/Navigation/README.md)、[Engine/Engine/AI](../../Engine/AI/README.md)、[Engine/Engine/Perception](../../Engine/Perception/README.md)
