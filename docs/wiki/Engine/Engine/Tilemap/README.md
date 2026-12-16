# Engine/Tilemap — タイルマップの実効セル・衝突・書き換え

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Tilemap/`](../../../../../src/Engine/Engine/Tilemap/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) の Tilemap の節（タイルの sim 状態、`WorldHash`、`SimSnapshot` の TM2D 節）、[ADR-033](../../../../adr/ADR-033-2d-lane.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

2D のタイルマップを sim から扱う。次を受け持つ。

- `.tilepalette.json` と `.tilemap.json` の型、読み書き、登録表（[TilemapAssets.md](TilemapAssets.md)）
- 実効セル（アセットの初期値に、書き換えの差分表を重ねた値）の取得（`TilemapSystem`）
- セルの書き換え（`SetCell`、`FillRect`、`DamageCell`）と、sim 状態としての保存・復元・ハッシュへの供給
- 衝突セルを行方向に結合した箱にして、物理の静的収集へ渡す（`StaticShapeSource`）

次は受け持たない。

- タイルの描画（チャンクの頂点焼き込み、UV）→ `Sprite2DRenderer`（[Rendering/Sprite2D](../Rendering/Sprite2D/README.md)）
- 剛体との接触の解決 → [Physics](../Physics/README.md)
- ワールドハッシュの計算本体 → [Replay](../Replay/README.md)（`WorldHasher`）。ここは差分表 `Overrides()` を供給するだけ
- 編集 UI → `src/Editor/Windows/Tilemap/`

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`TilemapAssets.h`](../../../../../src/Engine/Engine/Tilemap/TilemapAssets.h) / [`.cpp`](../../../../../src/Engine/Engine/Tilemap/TilemapAssets.cpp) | セルのビット配置 `tilecell`、`TileDef`、`TilePalette`、`TilemapAsset`、`TilePaletteLibrary`、`TilemapLibrary`、ルール・アニメの解決。詳細は [TilemapAssets.md](TilemapAssets.md) |
| [`TilemapSystem.h`](../../../../../src/Engine/Engine/Tilemap/TilemapSystem.h) / [`.cpp`](../../../../../src/Engine/Engine/Tilemap/TilemapSystem.cpp) | `TilemapSystem`。実効セル、書き換え、破壊、スナップショット、衝突箱の供給 |
| [`TilemapSelfTest.h`](../../../../../src/Engine/Engine/Tilemap/TilemapSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Tilemap/TilemapSelfTest.cpp) | 回帰テスト `RunTilemapSelfTest` |

## 3. 全体図

```mermaid
flowchart TD
    JSON[".tilemap.json<br>.tilepalette.json"] --> LIB["TilemapLibrary<br>TilePaletteLibrary"]
    LIB -->|"初期値"| TS["TilemapSystem"]
    SCR["スクリプト ABI"] -->|"SetCell FillRect DamageCell"| TS
    TS -->|"overrides_ 差分表"| WH["WorldHasher"]
    TS -->|"TM2D 節"| SS["SimSnapshot"]
    TS -->|"Collect CollectWithin"| PH["PhysicsSystem<br>静的収集"]
    TS -->|"DrainEffects"| TR["TickRunner<br>エフェクト生成"]
    TS -->|"実効セル"| R2["Sprite2DRenderer"]
```

`TilemapSystem` は `StaticShapeSource` を実装し、持ち主は `EngineLoop` と `HeadlessSim`。`SimRefs` / `TickServices` / `SimSources` から同じ実体を指す（3 点セット契約。ヘッダのコメント）。

## 4. 主要な型

### `TilemapSystem`

`StaticShapeSource` を継承する `final` クラス。コピー禁止。

| メンバー | 型 | 意味 |
|---|---|---|
| `overrides_` | `vector<TileOverride>` | 書き換え差分表。`(entityIndex, entityGeneration, layer, cellKey)` の昇順。**sim 状態** |
| `pendingEffects_` | `vector<TileEffectRequest>` | 壊れたタイルの `destroyEffect`。Tick 内だけで、Tick 末に空になる。sim 状態ではない |
| `collision_` | `map<EntityKey, EntityCollision>` | 持ち主ごとの衝突キャッシュ。導出値で、復元で作り直せる |
| `cachedMapEpoch_` / `cachedPaletteEpoch_` | `uint64_t` | キャッシュを作ったときのライブラリの `Epoch()` |
| `lastBoxCount_` | `size_t` | 直近の `Collect` が返した箱の数（計測用） |

`TileOverride`（差分表の 1 項）は `entityIndex`、`entityGeneration`、`layer`（0〜7）、`cellKey`、`value`（`tilecell` のビット）。アセットの初期値と違うセルだけが載り、差分が最小に保たれる。

`EntityCollision` は `assetId`、通常と一方通行の `ColliderComponent`、チャンク別の箱 `map<ChunkCacheKey, ChunkBoxes>`。`ColliderComponent` は `PhysicsSystem` が Tick の間ずっと指すので、`map` の要素として動かさない。箱 `LocalBox` は持ち主の原点基準（`cx`、`cy`、`hx`、`hy`）で、z は中心 0。

定数。

| 名前 | 値 | 意味 |
|---|---|---|
| `kCellCoordMin` / `kCellCoordMax` | -32768 / 32767 | セル座標の範囲。`cellKey` の 1 軸 16 bit に収める。範囲外の書き込みは拒否 |
| `kMaxFillCells` | `1 << 18`（262144） | `FillRect` が 1 回で書けるセル数の上限 |

`TileDamageResult` は `kNone`（空・壊れないタイル・`amount <= 0` など）、`kDamaged`、`kDestroyed`。

### 静的メンバー

| 関数 | 内容 |
|---|---|
| `AssetOf` / `OriginOf` | `TilemapComponent` が指すアセット。原点（セル (0, 0) の左下角）はエンティティのワールド位置で、回転とスケールは無視する |
| `AssetChunkCells` / `AssetEnumerateChunks` | 差分を重ねないアセット単体の値。描画側が `tilemap::System()` を持たないときの代わり |
| `WorldToCell` / `CellToWorld` | `floor((worldPos - origin) / cellSize)` と、セル中心への逆変換（z は原点の z） |
| `MakeCellKey` / `SplitCellKey` | `((y - kCellCoordMin) << 16) \| (x - kCellCoordMin)`。`(cy, cx)` 昇順と同じ並びになる |
| `MarkAllDirty` / `DirtyEpoch` | グローバルな `sDirtyEpoch` を増やす / 読む。`Sprite2DRenderer` が焼き込んだチャンクの鮮度比較に使う |

## 5. 主要な関数

### 実効セル

- `GetCell(world, e, layer, x, y)`: 差分表を `LowerBound`（二分探索）で引き、見つかればその値、なければアセットの `TilemapLayer::GetCell`。レイヤー範囲外・アセット無しは 0。
- `GetChunkCells`: アセットの 1 チャンクを `out` へ写し、差分表のうち、そのチャンクの行範囲に入る項を上書きする。差分表はキー昇順なので、チャンクの先頭行から走り、行を過ぎたら止める。差分だけで埋まるチャンクがアセットに無いことがあるため、チャンクが空でも 0 埋めして true を返す。
- `EnumerateChunks`: アセットのチャンクに、差分が載るチャンクを足して `(cy, cx)` 昇順で返す。
- `GetLayerBounds` / `GetCollisionBounds`: 空でない実効セルを囲む矩形。後者は `collision` が立ったレイヤーの和で、`Camera2DFollow` の `boundsFromTilemap` が使う。

### 書き換え

| 関数 | 内容 |
|---|---|
| `SetCell(world, e, layer, x, y, value)` | `WriteCell` で差分表へ書き、`MarkAllDirty`。`tileId` が変わったら `WakeBodiesNear`。アセット無し・レイヤー範囲外・座標範囲外は何もせず false |
| `FillRect` | 矩形（`x0 > x1` でも可）を `WriteCell` で埋める。`kMaxFillCells` 超は false。`tileId` が 1 つでも変われば `WakeBodiesNear` を 1 回 |
| `DamageCell(..., amount)` | `damage = min(255, 現在の damage + amount)`。`damage < hp` なら damage ビットだけ更新して `kDamaged`。`hp` に届いたら `destroyedTile` へ置き換える（flip・回転・予約ビットは残し、`damage` と絵を差し替える。`destroyedTile == 0` なら全ビット 0）。`destroyEffect` があれば `pendingEffects_` へ積んで `kDestroyed` |
| `WriteCell`（private） | 値がアセットの初期値と同じなら差分を消す。違えば挿入または更新。そのチャンクの衝突キャッシュを捨てる |
| `WakeBodiesNear`（private） | 眠っている剛体のうち、変えたセル矩形の近く（剛体の大きさ + 1 セル分の余裕）にあるものを起こす（`isSleeping = false`、`sleepTicks = 0`）。眠りは「覚醒中の剛体に触られたら起きる」だけなので、床のタイルを消しても自力では起きず宙に浮くため（ヘッダのコメント） |

`DrainEffects(out)` は積んだ順に `out` の末尾へ移して空にする。`TickRunner` が Tick 末のエフェクト生成の前に呼ぶ。`Sweep(world)` は持ち主が死んだ、または `TilemapComponent` を失った項を捨てる。`TickRunner` が構造変更の後、ハッシュを撮る前に呼ぶ。`Reset()` は差分表・エフェクト・衝突キャッシュを捨てる（シーン遷移時。EntityID が別シーンの別物になるため）。

### スナップショット

- `SaveSnapshot(ByteWriter&)`: 件数、続けて各項の 5 個の `uint32`（`entityIndex`、`entityGeneration`、`layer`、`cellKey`、`value`）。
- `ReadSnapshot(ByteReader&, TilemapSnapshot&)`: 検証つき。厳密な昇順（`OverrideLess`、重複なし）で、`layer < kMaxTilemapLayers` でなければ、`[snapshot] tilemap override table is corrupt` をログして false。壊れた blob を sim 状態へ入れない。
- `ApplySnapshot`: `World` を差し替えた後に呼ぶ。差分表を置き換え、エフェクトと衝突キャッシュを捨て、`Sweep` と `MarkAllDirty`。
- `HasLiveState()`: 差分表が空でなければ true。false のとき `WorldHasher` は Tilemap を何も畳まない。

### 衝突

- `Collect(world, out)` / `CollectWithin(world, regions, out)`: どちらも `CollectImpl`。後者は、動かす物体の範囲（`MotionRegions`）に届くチャンクの箱だけを返す。箱が数百になる広い面で、広域探索と並べ替えの量を減らすため。範囲外のチャンクは接触を作らないので、結果は絞らない `Collect` と同じ。
- `CollectImpl`: (1) `RefreshCacheEpochs`（ライブラリの `Epoch` が変わっていたら全キャッシュを捨てる）、(2) `TilemapComponent` と `LocalTransform` を持つ有効なエンティティを集め、`index` 昇順に並べる、(3) 生きていない持ち主のキャッシュを捨てる、(4) 持ち主ごとに `CollectEntity`。
- `CollectEntity`: アセットかパレットが引けなければキャッシュを捨てて戻る。`TilemapComponent` の `layer`、`mask`、`friction`、`physMaterial` を毎 Tick 写す（Inspector の変更が次の Tick から効く）。`collision` が立ったレイヤーごとに `EnumerateChunks`、必要なら `SelectChunksWithin`、チャンクごとに `BuildChunkBoxes`（キャッシュに無いとき）を呼び、箱を `StaticShape` にして追加する。箱の z 厚みは `zHalf = 0.5 * max(cellSize)`（plane2D の物体が z をずらしていても当たる余裕）。
- `AppendCollisionShapes`: 持ち主 1 体ぶんの全箱（絞り込まない）。Scene View の `showCollision` 用で、`Collect` と同じキャッシュを使う。

## 6. 処理の流れ

Tick 内のセル書き換えから、衝突とハッシュに届くまで。

```mermaid
sequenceDiagram
    participant S as "スクリプト"
    participant T as "TilemapSystem"
    participant P as "PhysicsSystem"
    participant R as "TickRunner"
    participant H as "WorldHasher"
    S->>T: "DamageCell"
    T->>T: "WriteCell: 差分表と衝突キャッシュ"
    T->>T: "MarkAllDirty / WakeBodiesNear"
    P->>T: "CollectWithin (Tick ごと)"
    T-->>P: "チャンク別の箱 (キャッシュ再利用)"
    R->>T: "DrainEffects"
    R->>T: "Sweep (構造変更の後)"
    R->>H: "ハッシュ (Overrides)"
```

呼び出し順は `TickRunner` で確認した範囲では、`DrainEffects` がエフェクト生成の前、`Sweep` が「ハッシュを撮る前」。

## 7. アルゴリズム解説

### 7.1 差分表（sorted vector）

アセットを初期値とし、書き換えだけを `overrides_` に保持する。キーは `(entityIndex, entityGeneration, layer, cellKey)` で、`std::lower_bound` による二分探索。`cellKey` は `(cy, cx)` 昇順と同じ並びになるよう、y を上位 16 bit に置く。これで 1 チャンクの行範囲を連続した区間として走査できる。

アセットの値と同じ値を書くと項を消す。差分は常に最小で、同じ実効状態は同じ差分表になる。ハッシュとスナップショットが、書き換えの経路に依存しない。

挿入と削除は `vector` の中間操作で O(n)、検索は O(log n)。`FillRect` は最大 `kMaxFillCells` 個を 1 個ずつ書くので、差分表が大きいと重い。この点は計測していない（未確認）。

### 7.2 行ランの結合（`BuildChunkBoxes`）

1 チャンクの衝突セルを、行ごとに連続した run にして 1 つの箱へまとめる。

1. `pass = 0` は通常、`pass = 1` は一方通行。通れるセルと通れないセルが 1 つの箱にならないよう、別の列にする
2. `ly` を 0〜15 で回し、`lx` を左から走査。`def->collider != 0` かつ `def->oneWay == wantOneWay` のセルが続く限り伸ばす
3. run の幅 `runW = (lx - start) * cellW` から、中心 `(x0 + runW/2, y0 + cellH/2)`、半寸法 `(runW/2, cellH/2)` の箱を 1 つ作る

最悪でも 1 チャンクあたり 16 行 x 8 run（互い違い）が上限。縦方向には結合しない。箱の順序は入力だけで決まる（持ち主 `index` 昇順、レイヤー、チャンク `(cy, cx)`、通常の箱、一方通行の箱）。アーキタイプの走査順やポインタには依存しない（`CollectImpl` のコメント）。

### 7.3 チャンク選択（`SelectChunksWithin`）

動かす物体の範囲ごとに、重なるチャンク添字の矩形 `span = (cx1 - cx0 + 1) * (cy1 - cy0 + 1)` を求める。`span` が全チャンク数より大きければ全チャンクを線形に検査し、そうでなければ矩形内のキーを `binary_search` で引く。どちらか小さい方だけ調べるので、巨大な範囲（約 1e30）でも `kChunkIndexLimit = 1e9` に丸めて `int64` に収める。最後に `sort` と `unique` で昇順・重複なしに戻す。

## 8. 前提と落とし穴

- **決定論。** 差分表は昇順の `vector`、チャンクは `std::map`、持ち主は `index` 昇順で処理する。ハッシュコンテナの走査順に依存しない。`pendingEffects_` は積んだ順（呼び出し順）に出る。
- **sim 状態と導出値の区別。** `overrides_` だけが sim 状態。`collision_` は復元・`ReloadHub` で作り直せる。
- **presence gate。** Tilemap を使わないシーンでは、`WorldHash` も `SimSnapshot` も 1 バイトも変わらない（engine_spec.md）。`HasLiveState()` が差分表の有無で判定し、`SimSnapshot` の TM2D 節は空になる。`RunBareScene`（自己テスト）がこれを固定している。
- **持ち主の寿命。** 差分は `EntityID`（index と世代）に紐づく。持ち主が死ぬ・コンポーネントを失うと `Sweep` が捨てる。`Sweep` を呼ぶ位置を変えると、死んだ持ち主の差分がハッシュに載る。
- **ワールドスケールは無視。** 原点はエンティティのワールド位置。回転とスケールは使わない（engine_spec.md、ヘッダ）。
- **範囲検査。** `CellInRange` は 16 bit を超える座標を拒否する。`SetCell` は false を返すだけで、ログは出さない。
- **スレッド。** `tilemap::System()` と `tilepalette::Library()` 等の注入口はメインスレッド専用。
- **仕様書との食い違い。** engine_spec.md は差分表を「OverrideStore」と書くが、現在のコードにその名前の型は無く、`TilemapSystem` の private メンバー `overrides_`（`vector<TileOverride>`）が実体。
- **ReloadHub。** 仕様書は `.tilemap.json` の再読み込みで全チャンクが dirty になり、差分は保たれると書く。`RefreshCacheEpochs` が衝突キャッシュを捨てる側の実装。ReloadHub の呼び出し側はこの文書では確認していない。

## 9. テスト

[`TilemapSelfTest.cpp`](../../../../../src/Engine/Engine/Tilemap/TilemapSelfTest.cpp)。スイート名 `tilemap`（`SelfTestSuites.cpp`、`SelfTestTier::Fast`）。`RunTilemapSelfTest` の節。

| 節 | 固定している性質 |
|---|---|
| 型の登録 | `TilemapComponent` の `TypeId` が 84 で、ハッシュ対象（`kComponentNoHash` が立っていない） |
| (a) `.tilemap.json` の往復 | 負のチャンクを含む 2 レイヤー・3 チャンク（空チャンク 1 つ）で `FromJson` → `ToJson` が一致し、空チャンクは書かれない |
| (b) `GetCell` と座標変換 | 負座標のセル (-1, -1) がチャンク (-1, -1) に属する、チャンク境界 (16, 0)、範囲外のレイヤーとチャンクは 0、`EnumerateChunks` が `(cy, cx)` 昇順、原点 (10, 5, 2) でのワールド座標との変換 |
| (c) パレットの id 割り当てと往復 | `NextId`、`Add`、`Sanitize`（rule / anim 付きの往復を含む）、ライブラリ経由の登録 |
| (d) flip / 回転の UV | `Sprite2DRenderer::TileCornerUv`。flip を先、90 度回転を後。範囲外の回転値と組み合わせの結果 |
| (e) 正射影の視錐台 AABB | チャンクを画面外で切るための範囲 |
| タイル衝突 / セル書き換え / 破壊（M94k） | plane2D の球が床に乗りチャンク境界を渡る。一方通行、`DamageCell` の `kDamaged` / `kDestroyed` / `kNone`、`Sweep`、スナップショットの往復と壊れた表（昇順違反、レイヤー超過）の拒否、`ignoreOneWay` の CC、`CollectWithin` が `Collect` と同じ結果になること（`TileSim` の `culled` あり / なしの 2 本を並走） |
| ルールタイルとアニメ（M94m） | (a) 縁 4 種、(b) チャンク境界をまたぐ隣接（対角を含む）、(c) `(tick / ticksPerFrame) % frames`。flip・回転・damage は同種判定に影響しない |
| Tilemap の無いシーン | `RunBareScene` の `HashWorld` とスナップショットの指紋が、Tilemap 無しで変わらない（TM2D 節が空で除かれる） |

## 10. 関連

- [TilemapAssets.md](TilemapAssets.md)
- [engine_spec.md](../../../../../engine_spec.md): Tilemap の節
- [ADR-033](../../../../adr/ADR-033-2d-lane.md)
- [Physics](../Physics/README.md): `StaticShapeSource`、`PhysicsSystem`
- [Replay](../Replay/README.md): `WorldHasher`、`SimSnapshot`
- [Rendering](../Rendering/README.md): `Sprite2DRenderer`、`Camera2DFollow`
- [Navigation](../Navigation/README.md): `GridNav2D`（Tilemap 上の経路探索）
