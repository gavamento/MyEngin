# NavTileStore（層の所有・正規化・状態の保存）

> 確認したコミット: `2863e97`

`NavTileStore` は、ベイク結果の層（TileCache layer）、`dtTileCache`、`dtNavMesh` を1つの Surface ぶん所有するクラス。実装は `NavTileCacheSupport.h/.cpp`。状態の保存・復元、`dtNavMesh` の正規化、歩行面の高さの取得を担う。

## 1. 役割と所有関係

| 持ち物 | 所有者 | 破棄 |
|---|---|---|
| 層 blob（`LayerEntry::blob`） | `NavTileStore`（コピーして持つ） | `EraseGroup` / デストラクタ |
| `dtNavMesh* nav_`、`dtTileCache* cache_` | `NavTileStore` | デストラクタ（`dtFreeTileCache`、`dtFreeNavMesh`） |
| `NavRawCompressor`、`NavFixedAllocator` | メンバー値 | 同上 |
| `NavMeshProcess` | メンバー値。`links` は `links_` を指す | 同上 |

コピーは禁止（コピーコンストラクタと代入を delete）。層は呼び出し側のバッファを借りない。アセット由来の層も、実行時に再ベイクした層も、同じ寿命で持つ。

## 2. メンバー

| メンバー | 型 | 内容 |
|---|---|---|
| `config_` | `NavTileStoreConfig` | `dtTileCacheParams` と `dtNavMeshParams` |
| `entries_` | `vector<LayerEntry>` | 現在の層。キー `(ty, tx, layer)` の昇順 |
| `baseBlobs_` | `vector<BaseBlob>` | アセット由来の層の原本とハッシュ。状態の保存で、アセット層のバイト列を省くための参照元 |
| `obstacles_` | `vector<ObstacleEntry>` | 障害物。キー昇順。`ref` は `dtObstacleRef` |
| `links_` | `vector<NavLinkSpec>` | Off-Mesh Link。キー昇順 |
| `slotSalt_` | `vector<uint32_t>` | スロットごとの salt。初期値は全て 1 |
| `saltBits_` | `uint32_t` | `min(31, 32 - tileBits - polyBits)` |
| `canonicalize_` | `bool` | 試験用。false なら `Commit` が履歴を消さない |
| `generation_` | `uint64_t` | `dtNavMesh` を組み直すたびに変わる表示用の値 |
| `queuedRequests_` | `int` | `FlushUpdates` 後に積んだ障害物の要求の数 |

`LayerEntry` は `tx, ty, layer`、`isBase`（アセット由来か）、`navSlot`（`dtNavMesh` のタイル番号）、`navPresent`（`dtNavMesh` に存在するか）、`cacheRef`、`hash`（FNV-1a 64bit）、`blob` を持つ。

## 3. 定数

| 定数 | 値 | 理由 |
|---|---|---|
| `kMaxQueuedRequests` | 8 | `dtTileCache::update` が1回に積める更新は64件（`MAX_UPDATE`）。1つの障害物が触れる層は8枚まで（`DT_MAX_TOUCHED_TILES`）。8件を超えて積むと更新が黙って落ちるので、8件ごとに処理する |
| `kUpdateGuard` | 4096 | `FlushUpdates` の暴走防止。超えると false |
| `kMaxLayersPerTile` | 32 | 1列の層の上限 |
| `kMaxSavedLinks` | 4096 | 壊れた blob が巨大な確保をさせないための歯止め |
| `kStateMagic` / `kStateVersion` | `"NVS1"` / 4 | v2: 障害物に yaw、v3: エリア、v4: Off-Mesh Link |
| `kLinkMoveThreshold` | 0.05 m | これ以内の Link の動きは作り直さない |
| `NavFixedAllocator` 容量 | 256 KB | 1タイルの構築ごとにリセット |

## 4. 変更と確定の流れ

```mermaid
flowchart TD
    A["Add / Remove Obstacle<br>ReplaceLinks<br>ReplaceTileLayers"] --> B["要求を dtTileCache に積む"]
    B --> C["Commit"]
    C --> D["FlushUpdates<br>update を upToDate まで"]
    D --> E{"ConsumeRebuilt<br>変化あり"}
    E -->|いいえ| F["そのまま返す"]
    E -->|はい| G["salt を進める"]
    G --> H["Canonicalize<br>全タイルを入れ直す"]
```

- 障害物の追加と撤去、`ReplaceLinks`、`ReplaceTileLayers` は `dtTileCache` に要求を積むだけで、`dtNavMesh` には反映しない。
- `Commit()` が tick 境界で同期的に確定する。`NavSystem::SyncObstacles` が毎 tick の最後に呼ぶ。
- `FlushUpdates` は `dtTileCache::update(0, nav, &upToDate)` を `upToDate` になるまで繰り返す。PATCHES.md のパッチ1（`MAX_ITERS_PER_UPDATE` を巨大にする）と同じ考えで、1回の呼び出しで終わらせ、完了順序を状態へ持ち込まない。

### 4.1 主な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Init(config)` | 設定 → `dtNavMesh` と `dtTileCache` を確保して初期化、`saltBits_` を計算 → 成功なら true。`mesh.maxTiles < cache.maxTiles` なら false |
| `AddBaseLayer(data, size)` | 層 blob → `InsertEntry`、`baseBlobs_` へも複製 → true / false |
| `BuildAll()` | 全層 → 列ごとに `buildNavMeshTilesAt` → `Canonicalize` |
| `InsertEntry` | blob → ヘッダーの magic と version を検査、重複キーを拒否、最小の空きスロットを割当て、キー順に挿入、`addTile` |
| `EraseGroup(tx, ty)` | 列の層を全部 `removeTile`、スロットの salt を進めて削除 |
| `ReplaceGroup` | 重なる障害物を外す → 層を差し替え → 列を再構築 → 障害物を積み直す |
| `ReplaceLinks(wanted)` | 動きが閾値以内なら旧値を残す → 変わった Link の入口の列だけ作り直す → 変えた本数（失敗は -1） |
| `Commit()` | `FlushUpdates` → `ConsumeRebuilt(true)` → 変化があれば `Canonicalize` |

障害物の追加（`AddBoxObstacle` など）は、同じキーが既にあれば false を返して何もしない（置き換えない）。`area != kNavNoPaint` なら `setObstaclePaint` で塗り替えに切り替える。それに失敗したら、切り抜きになってしまうので追加ごと取り消す。

## 5. 正規化（Canonicalize）と salt

### 5.1 なぜ必要か

`dtNavMesh` のポリゴンのリンク順は、`addTile` と `removeTile` を呼んだ履歴に依存する。同じ最終状態でも、履歴が違うと経路探索の結果が変わりうる。ADR-023 の決定3は、同一状態でも履歴によりハッシュが `0x270640B3D9D88ECA` と `0xE2BAE9CBE3175BDA` に分かれることを測定している。

### 5.2 手順

`Canonicalize()` は次を行う。

1. `entries_` の各層について、`dtNavMesh` 上のタイルを探し、データを複製する。
2. `dtNavMesh` の全タイルを `removeTile` する。
3. 複製を `navSlot` の昇順に並べ、`encodePolyId(salt, slot, 0)` を指定して `addTile(..., DT_TILE_FREE_DATA, lastRef, ...)` で入れ直す。
4. `generation_` を新しい値にする。

履歴が違っても、スロット表と層のバイト列が同じなら、入れ直した後の `dtNavMesh` は同じになる。`SaveState` → `LoadState` が連続実行と一致するのは、この正規化があるため。

### 5.3 salt のビット数

`dtNavMesh` の参照（`dtPolyRef`）は salt・タイル番号・ポリゴン番号を32ビットに詰める。

```
saltBits = min(31, 32 - tileBits - polyBits)
```

| maxTiles / maxPolys | tileBits + polyBits | saltBits |
|---|---|---|
| 64 / 1024 | 6 + 10 | 16 |
| 1024 / 1024 | 10 + 10 | 12 |
| 4096 / 1024 | 12 + 10 | 10 |

ベイク側（`NavBakeAsset`）は `saltBits >= 10`（`kMinSaltBits`）を要求する。salt は `BumpSalt` で `(s+1) & mask` と進め、0 になったら 1 にする。salt が 0 の参照は無効値と区別がつかないため。

salt を進める契機は、タイルを作り直したとき、`dtNavMesh` 上の有無が変わったとき、`EraseGroup` で層を撤去したとき。古い `dtPolyRef`（エージェントの経路など）が新しいタイルを指さないようにする。

## 6. SampleSurfaceHeight

ポリゴンは頂点の高さの平面しか持たない（詳細メッシュを作らない）。段差の上や坂で、見た目の歩行面とずれる。層のセルの高さを使って補う。

`SampleSurfaceHeight(x, z, yHint, outY)` は層のバイト列だけから計算する純関数で、sim の状態を読まず書かない。

1. `(x, z)` が属するタイル列を、`tileSpan = width * cs` で求める。
2. 列の各層について、`header.bmin` からセル `(cx, cz)` を求める。
3. 真上のセル（ring 0）を使う。高さがない（`0xFF`）か、歩けない（エリア 0）なら、隣の8セル（ring 1）から借りる。
4. セルの勾配 `gx, gz` を中央差分で求める。両隣が使え、段差が `kMaxSlopeGradient = 1.2`（高さ / 水平距離）以内なら中央差分。片側だけなら片側差分。使えなければ 0。
5. 高さを次の式で出す。

```
y = bmin.y + v*ch - 0.5*ch - 0.5*cs*(|gx| + |gz|) + gx*(x - centerX) + gz*(z - centerZ)
```

セルの値 `v` は「セルの範囲の面の最大高さを切り上げた量子化値」。切り上げの平均（半セル）と、斜面で範囲の隅が中心より高い分を引き、斜面に沿ってセル内の位置へ寄せている。

6. 層が複数ある柱では、`yHint` に最も近い層の値を採る。層もセルも見つからなければ false を返し、`outY` は変えない。

計算量は層数 L に対して O(L × 9)。呼び出し側は `NavSystem::SnapToSurface` と `NavDebugView`。

## 7. SaveState と LoadState

### 7.1 保存の形

```
magic "NVS1" | version 4 | slotCount | slotSalt[slotCount]
layerCount | 各層 { tx ty layer isBase navSlot navPresent hash withBytes [size blob] }
obstacleCount | 各障害物 { key type v[6] yaw area }
linkCount | 各 Link { key start end radius bidirectional area userId }
```

`includeBaseLayers = false` なら、アセット由来の層は `withBytes = 0` でバイト列を省く（`hash` だけ残す）。復元時は `baseBlobs_` からバイト列を引き、ハッシュが一致するか確かめる。

### 7.2 復元

`LoadState` は、現在の状態と保存状態を比べて、違う部分だけ作り直す。

1. magic、version、`slotCount`、各サイズの上限（障害物は `maxObstacles`、Link は `kMaxSavedLinks`）を検査する。Link のキーが昇順・重複なしであることも検査する。
2. Link を先に差し替える（層を作る `ReplaceGroup` が新しい Link を使うため）。
3. `(ty, tx)` の列を、現在と保存の和集合でキー順に処理する。層のキー・`isBase`・ハッシュが全て同じ列は触らない。違えば `ReplaceGroup` で差し替える。
4. 障害物が同じなら触らない。違えば全部外し、`FlushUpdates` し、保存のものを積み直す。
5. Link が変わっていれば、入口の列を作り直す（`RebuildColumnsOfLinks`）。
6. スロット表と salt を保存のものに合わせ、`Canonicalize` し、`navPresent` が保存と一致するか確かめる。

途中で失敗したら false を返す。状態は部分的に変わりうるので、呼び出し側（`NavSystem::ApplySnapshot`）は失敗を扱う。毎 tick の復元（リプレイの巻き戻し）を安く保つため、同じものは触らない作りにしている。

## 8. ハッシュ

| 関数 | 畳むもの |
|---|---|
| `HashNavMesh(includeRefs)` | 各タイルのポリゴン・頂点・リンク。`includeRefs = false` なら salt とスロット番号を除く。同じ列の `getTilesAt` の連鎖順も含める |
| `HashLayers()` | `tx, ty, layer` と登録時に計算済みの層ハッシュ。毎 tick 全バイトを畳まない |
| `HashObstacles()` | キー、型、`v`、`yaw`、`area` |
| `HashLinks()` | `links_` の内容 |

ハッシュは FNV-1a 64bit（`NavFnv1a`、シード `14695981039346656037`）。ビット列をそのまま畳むので、`-0.0` と `0.0` は区別される。

## 9. バイト列ユーティリティ

| 型 | 内容 |
|---|---|
| `NavByteWriter` | `vector<uint8_t>` に `Pod` / `Bytes` で追記する |
| `NavByteReader` | 範囲検査つき。`Bytes` が範囲外なら false を返し、`Ok()` が false になる |

## 10. dtCrowd の保存

`NavSaveCrowd`、`NavLoadCrowd`、`NavHashCrowd` もこのファイルにある。エージェントの移動側で使うので、詳しくは [エージェント移動](エージェント移動.md) の節で説明する。ここでは前提だけ書く。

- 経路要求が途中（`WAITING_FOR_PATH`）のエージェントがいると `NavSaveCrowd` は false を返す。PATCHES.md のパッチ1で、要求が1 update 内で完了する前提。
- 復元では、保存と同じエージェント番号になるよう、欠けた番号を一時エージェントで埋めてから外す。

## 11. 注意点

| 項目 | 内容 |
|---|---|
| 決定性 | 層・障害物・Link は全てキー順で持つ。スロットは最小の空き番号を使う。ハッシュコンテナの走査順を使わない |
| 寿命 | `LayerEntry::blob` の中身（ヒープ）は `entries_` の挿入で動かない前提で、`addTile` に渡している |
| 失敗の局所化 | 1列の構築失敗はその列のタイルが無いだけで、他の列は動く。`ConnectedLinkCount` が `LinkCount` より少なければ、入口が歩行面の外にある Link がある |
| 要求の溜めすぎ | 8件ごとの `FlushUpdates` を外すと、タイル更新が黙って落ちる |
| `generation_` | 表示用。ハッシュにもスナップショットにも入れない。プロセス全体のアトミック連番 |
| スレッド | 全メソッドは sim スレッドから呼ぶ前提。内部に排他はない（未確認: 他スレッドからの呼び出しは読んだ範囲に無い） |

## 12. テスト

| テスト | 内容 |
|---|---|
| `NavDeterminismSelfTest` 節3 | 障害物を加えたナビメッシュの再現 |
| `NavDeterminismSelfTest` 節4 | `SetCanonicalize(false)` で履歴依存を実証する（正規化なしでは一致しない） |
| `NavDeterminismSelfTest` 節5 | crowd 100 tick と、保存・復元後の一致 |
| `NavDeterminismSelfTest` 節6 | 保存の所要時間 |
| `NavSurfaceSelfTest` | Surface 単位の高さ取得、層の差し替え |

## 関連

- [Navigation README](README.md)
- [タイルメッシュ生成](タイルメッシュ生成.md)
- [障害物とModifierとLink](障害物とModifierとLink.md)
- [エージェント移動](エージェント移動.md)
- [ベイク入力と資産](ベイク入力と資産.md)
- [ADR-023](../../../../../docs/adr/ADR-023-navmesh.md)
- [NavTileCacheSupport.h](../../../../../src/Engine/Engine/Navigation/NavTileCacheSupport.h)
- [NavTileCacheSupport.cpp](../../../../../src/Engine/Engine/Navigation/NavTileCacheSupport.cpp)
