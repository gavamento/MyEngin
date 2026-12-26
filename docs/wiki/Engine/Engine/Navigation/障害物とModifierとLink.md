# 障害物・Modifier・Link・フィルタ

> 確認したコミット: `2863e97`

ナビメッシュを実行時に変える4つの仕組みを説明する。

| 仕組み | コンポーネント | 効果 | store のキー |
|---|---|---|---|
| 障害物（carve） | `NavMeshObstacleComponent` | 範囲を歩行不可に切り抜く | `NavObstacleKey` |
| Modifier（paint） | `NavMeshModifierComponent` | 範囲のエリアを塗り替える | `NavModifierKey` |
| Off-Mesh Link | `NavMeshLinkComponent` / 自動生成 | 離れた2点をつなぐ | `NavLinkKey` / 生成キー |
| エリアのフィルタ | `.navfilter.json` | エリアごとのコストと通行可否 | GUID |

どれも「World から欲しい状態を作り、`NavTileStore` の現状との差分を取って適用し、`Commit` で確定する」流れで動く。この差分適用は `NavSystem::SyncObstacles` が毎 tick の最初に行う（[エージェント移動](エージェント移動.md)）。

## 1. キー

差分は「キー昇順の2本の列」のマージで取る。キーはエンティティから決定的に作る。

| キー | 式 | 備考 |
|---|---|---|
| `NavObstacleKey(e)` | `(index << 32) \| generation` | キー順は (index, generation) 順 |
| `NavModifierKey(e)` | 上の値 `\| (1 << 63)` | 障害物と同じ一覧に入るので、最上位ビットで区別する。index は 2^31 未満 |
| `NavLinkKey(e)` | `(index << 32) \| generation` | Link だけの一覧なので障害物のキーと衝突しない |
| 自動生成 Link | `kNavGeneratedLinkKeyBit (1<<63) \| 通し番号` | 手置きの後ろに並ぶ |

ポインタやハッシュコンテナの走査順をキーに使わない（AGENTS.md 4.2）。

## 2. 障害物の形（NavMakeObstacleSpec）

入力は `NavMeshObstacleComponent`、ワールド行列 `m`（行ベクトル規約、行3が平行移動）、キー。出力は `NavObstacleSpec`。寸法が非有限か 0 以下なら false を返し、その障害物は無いものとして扱う。

| 形 | 条件 | store の型 | 値 |
|---|---|---|---|
| Box | y 軸まわりの回転だけ | `DT_OBSTACLE_ORIENTED_BOX` | 中心、半寸法 `(hx*len0, hy*len1, hz*len2)`、`yaw = atan2(-m[0][2], m[0][0])` |
| Box | 傾きあり | `DT_OBSTACLE_BOX`（回転後の AABB） | min と max |
| Cylinder | 常に | `DT_OBSTACLE_CYLINDER` | 底面中心、`radius * max(sx, sz)`、`height * sy`。y 回転は無視 |

「y 軸まわりだけ」の判定は、行列の傾き成分が `kObstacleTiltEpsilon = 1e-3` 以下かどうか。`len0..2` は行列の各行の長さ（スケール）。

Cylinder は `v[1] = center.y - height/2` として、底面中心を渡す。

## 3. 差分と適用

```mermaid
flowchart TD
    A["World を走査<br>carve が有効な Obstacle"] --> B["NavMakeObstacleSpec<br>キー昇順にソート"]
    A2["NavMeshModifier"] --> B2["NavCollectModifierSpecs<br>キー昇順"]
    A3["NavMeshLink"] --> B3["NavCollectLinkSpecs<br>キー昇順"]
    B --> C["Surface ごとに<br>NavFilterSpecsToSurface"]
    B2 --> C
    B3 --> D["NavFilterLinksToSurface<br>+ 自動生成 Link"]
    C --> E["DiffSpecs<br>store と突き合わせ"]
    E --> F["撤去 carve → 撤去 paint<br>→ 追加 carve → 追加 paint"]
    D --> G["ReplaceLinks"]
    F --> G
    G --> H["Commit"]
```

### 3.1 DiffSpecs

`DiffSpecs(store, wanted, paint, diff)` は、store の障害物（`paint` が false なら carve だけ、true なら paint だけ）と `wanted` を、キー昇順のマージで突き合わせる。

| 場合 | 結果 |
|---|---|
| store にだけある | `removeKeys` へ |
| wanted にだけある | `addIndices` へ |
| 両方にあり、形が同じ（`SameObstacleShape`） | 何もしない |
| 両方にあり、形が違う | 撤去してから追加 |

計算量は O(S + W)（S は store の障害物数、W は欲しい数）。`NavSystem` は前回の記録を持たず、毎 tick store と突き合わせる。そのため、スナップショットの復元直後でも二重に足さず、消し忘れない。

### 3.2 適用順

`SyncObstacles` は次の順で store へ積み、最後に1回 `Commit` する。

1. carve の撤去
2. paint の撤去
3. carve の追加
4. paint の追加
5. `ReplaceLinks`
6. 何か変わっていれば `Commit`

撤去を追加より先にするのは、`maxObstacles` の容量を先に空けるため。失敗（容量超過など）は毎 tick 再試行され、失敗数が変わったときだけ警告する。

### 3.3 Surface への絞り込み

`NavFilterSpecsToSurface` は、Surface のベイク範囲（ワールド AABB、`GroupWorldBounds`）と重なる障害物だけを渡す。範囲外のものは容量を食うだけなので入れない。範囲が取れない Surface は全部を渡す。重なりは AABB 同士の3軸判定（境界を含む）。

### 3.4 NavApplyModifiers

`NavApplyModifiers(store, wanted, failures)` は paint だけを同じ手順で適用し、変えたら `Commit` まで済ませる。エディタ表示（`NavDebugView`）と `NavSystem` が同じ関数を使い、見た目と実行が食い違わないようにしている。戻り値は変えた数。

## 4. Modifier（エリアの塗り替え）

`NavMakeModifierSpec` は Modifier の箱を、Box と同じ規則で `NavObstacleSpec` にし、`area` を 0..15 に丸めて入れる。

層への適用は `dtTileCache::buildNavMeshTile`（パッチ3）で行う。

- 塗りは `priority`（= store のキー）の昇順。大きいキーが後から塗るので勝つ。スロット番号には依らない。
- 塗りは切り抜きより先。切り抜きは常に勝つ。
- `dtMarkBoxArea` は、塗るエリアが 0（NULL）でなければ、すでに NULL のセルを塗り替えない。塗りで通行不可のセルが復活することはない。

エリア 0 は層の値では 63（既定の歩行可）に写る（[タイルメッシュ生成](タイルメッシュ生成.md)）。

## 5. Off-Mesh Link

### 5.1 NavLinkSpec

| フィールド | 内容 |
|---|---|
| `key` | 決定的なキー |
| `start`, `end` | ワールド座標 |
| `radius` | 両端を歩行面へ吸着させる半径（`dtOffMeshConnection::rad`） |
| `bidirectional` | 0 なら start → end の一方通行 |
| `area` | 0..15。手置きの既定は 2（Jump） |
| `userId` | 渡るとき Link を引く鍵。手置きはエンティティの index、生成は `kNavGeneratedLinkUserIdBit (1<<31) \| 通し番号` |

`NavMakeLinkSpec` は `radius = max(0.5 * |width| * max(sx, sz), kLinkMinRadius 0.05)` とする。座標が非有限、または入口と出口が同じ点なら false。

### 5.2 置き方の検査

`NavCheckLinkPlacement` は Inspector と SelfTest が使う静的な検査。

| 結果 | 意味 |
|---|---|
| `Ok` | 問題なし |
| `NoSurface` | 入口がどの Surface の範囲にも入らない |
| `ExitTooFar` | 出口が入口のタイルから2枚以上離れている。Detour は同じタイルか隣のタイルまでしかつなげない |

`dtNavMesh` に実際につながった数は `ConnectedLinkCount()`。`SyncObstacles` は `LinkCount() - ConnectedLinkCount()` が変わったときに1回だけ警告する。

### 5.3 ReplaceLinks

`NavTileStore::ReplaceLinks(wanted)` の処理は次のとおり。

1. 各 `wanted` について、同じキーの旧 Link と比べる。入口・出口の動きが `kLinkMoveThreshold = 0.05 m` 以内で他が同じなら、旧い値を残す。毎 tick の小さな揺れで、保存した状態とずれたりタイルを作り直したりしないため。
2. 外れた Link の数を加えた、変更数を数える。0 なら何もしない。
3. 変わった Link の入口のあるタイル列だけを `buildNavMeshTilesAt` で作り直す。`dtCreateNavMeshData` は入口の側のタイルにだけ Link を持たせるため。

## 6. 自動生成 Link（NavLinkGen）

`NavGenerateLinks(config, soup, nav, cancel, out)` は、ベイクの後に層から組んだナビメッシュ（Off-Mesh Link を含まない）の外周の辺を調べ、飛び降りと飛び越えの Link を作る。`World` に触れないので、ワーカースレッドから呼べる。`cancel` が立てば false を返し、出力を空にする。

生成する条件は `generateLinks != 0` かつ `linkDropHeight > agentMaxClimb` または `linkJumpDistance > 0`。それ以外は何も作らず true を返す。クエリを初期化できないときも Link なしで true を返す（ナビメッシュ自体は使えるため）。

### 6.1 候補の列挙

```mermaid
flowchart TD
    A["タイルをスロット順に走査"] --> B["ポリゴンを格納順に走査"]
    B --> C["外周の辺 IsBoundaryEdge"]
    C --> D["辺を step ごとに標本化<br>外向き法線を計算"]
    D --> E["TryDrop"]
    D --> F["TryJump"]
    E --> G["棄却条件を検査"]
    F --> G
    G --> H["近い候補をまとめる"]
    H --> I["キー昇順で出力"]
```

- 標本の間隔は `step = max(2*cs, kMinSampleStep 0.5)` m。辺ごとに `samples = max(1, int(length / step))` 個、辺の `(i + 0.5)/samples` の位置に置く。
- 外向き法線は辺の2D法線で、ポリゴンの重心から離れる向きに揃える。
- タイルとポリゴンの走査順は格納順。スロット番号は層のキー順で決まる（ADR-023）ので、同じ入力から同じ列になる。

### 6.2 TryDrop と TryJump

| 種類 | 探索 | 受理条件 | 向き |
|---|---|---|---|
| 飛び降り | 辺の外側の下を `queryPolygons` | 落差 `drop > agentMaxClimb` かつ `drop <= linkDropHeight`、水平方向の外向き距離 `outward >= radius` | 一方通行 |
| 飛び越え | 外向きに `cs` 刻みで進む。上限 `jumpDistance + 2*radius + cs` | 高さの差 `|dy| <= agentMaxClimb` の歩行面に着く | 双方向 |

### 6.3 棄却とまとめ

- 経路の途中が soup の三角形にぶつかる候補は捨てる。`SoupGrid`（`kGridCell = 2 m`、セル数の上限 `kMaxGridCells = 1<<20`）に三角形を登録し、線分と三角形の交差を Möller-Trumbore 法（`kRayEpsilon = 1e-6`）で判定する。
- ナビメッシュ上を歩いた距離が Link の長さの2倍（`kShortcutRatio = 2.0`）以内の候補は捨てる。歩けば近い所に Link は要らない。歩行距離の探索は `kQueryNodes = 2048`、`kMaxPathPolys = 128` の範囲。
- 既存の Link との間隔が `max(kMinLinkSpacing 1.0, 4*radius)` 未満の候補はまとめる。
- 総数の上限は `kNavMaxGeneratedLinks = 4096`。超えた分は作らない。タイルのポリゴン数と `.mnav` の大きさの歯止め。

生成した Link は `.mnav`（形式2）に保存される（[ベイク入力と資産](ベイク入力と資産.md)）。実行時は `NavSurfaceRuntime::generatedLinks` から `SyncObstacles` が追加する。キーの最上位ビットが立つので、手置きの後ろに足してもキー昇順のまま。

## 7. エリアのフィルタ（NavFilterLibrary）

### 7.1 資産

`.navfilter.json`（キー `navfilter`、`name`、`areaCosts`、`excludedAreas`）を `NavAreaFilter` として持つ。

| フィールド | 意味 |
|---|---|
| `areaCosts[16]` | 0 = Surface のコストのまま。1 以上 = 上書き |
| `excludedAreas` | ビット i = エリア i を通らない |

`Sanitize` は、非有限や範囲外の値を直す。コストは 0 か 1..1000 に丸め、`excludedAreas` は16ビットに切る。`Enumerate()` は名前昇順で返し、ハッシュの反復順を表に出さない。

ライブラリは EngineLoop が所有し、`navfilter::Install` で注入する。`Resolve(guid)` は未接続・未登録・null ID なら `nullptr`。読み書きはメインスレッドのみ。値はワールドハッシュに入れない（物理マテリアルと同じく、再生時に同じ資産がある前提。内容は provenance の contentHash が守る）。

### 7.2 NavConfigureQueryFilter

`NavConfigureQueryFilter(filter, surface, areaMask, navFilter)` は、Agent の `dtCrowd` とクエリで同じ規則を使うための関数。

- 通れるエリア = `areaMask` から `navFilter` の `excludedAreas` を除いたもの。これがポリゴンのフラグ（`1 << area`）との AND に使われる。
- コスト = `navFilter` の上書き（> 0）、なければ Surface の `areaCosts`。Surface が null なら 1。
- `navFilter` が 0 か、ライブラリに無ければフィルタ無しと同じ。

## 8. 注意点

| 項目 | 内容 |
|---|---|
| 容量 | 障害物の数は `maxObstacles` が上限。超えた分は追加に失敗する（失敗数が変わると警告） |
| 8件ごとの処理 | `QueueObstacle` は8件ごとに `FlushUpdates` する（[NavTileStore](NavTileStore.md)） |
| Cylinder の傾き | 傾きは無視する。回転を反映したい形は Box を使う |
| Link の吸着 | 入口が歩行面の外だと `dtNavMesh` につながらず、使われない（`ConnectedLinkCount` で分かる） |
| フィルタの決定性 | 値は World ハッシュの外。リプレイでは同じ資産が必要 |
| sim 外の呼び出し | `NavGenerateLinks` はワーカーで動くが、結果を sim へ反映する時点は `.mnav` 読み込み後に固定される |

## 9. テスト

| テスト | 内容 |
|---|---|
| `NavAgentSelfTest` 節6 | 障害物を経路上に置くと迂回し、外すと元の経路へ戻る |
| `NavAgentSelfTest` 節6c | y 回転した箱は実形のまま切る。Surface の範囲外の障害物は付けない |
| `NavAgentSelfTest` 節7 | 障害物の追加・移動・撤去の途中で SimSnapshot を撮って復元 |
| `NavAgentSelfTest` 節10、10b | Modifier のコスト、重なる Modifier はキーの大きい方が勝つ |
| `NavAgentSelfTest` 節10d | Modifier の SimSnapshot |
| `NavAgentSelfTest` 節10f | `.navfilter.json` がコストを上書きし、通れないエリアを足す |
| `NavAgentSelfTest` 節11、11b、11e | Link の渡り、実行時の編集、つながらない Link の警告 |
| `NavAgentSelfTest` 節14 | Link の自動生成（飛び降り、飛び越え） |

## 関連

- [Navigation README](README.md)
- [NavTileStore](NavTileStore.md)
- [タイルメッシュ生成](タイルメッシュ生成.md)
- [エージェント移動](エージェント移動.md)
- [経路探索とクエリ](経路探索とクエリ.md)
- [ベイク入力と資産](ベイク入力と資産.md)
- [ADR-023](../../../../../docs/adr/ADR-023-navmesh.md)
- [NavSystem.cpp](../../../../../src/Engine/Engine/Navigation/NavSystem.cpp)
- [NavLinkGen.cpp](../../../../../src/Engine/Engine/Navigation/NavLinkGen.cpp)
- [NavFilterLibrary.cpp](../../../../../src/Engine/Engine/Navigation/NavFilterLibrary.cpp)
