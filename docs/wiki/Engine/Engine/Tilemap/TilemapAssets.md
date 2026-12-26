# Tilemap/TilemapAssets — タイルパレットとタイルマップ資産

| 項目 | 内容 |
|---|---|
| 対象ソース | [`TilemapAssets.h`](../../../../../src/Engine/Engine/Tilemap/TilemapAssets.h) / [`.cpp`](../../../../../src/Engine/Engine/Tilemap/TilemapAssets.cpp) |
| 層 | Engine |
| 関連する仕様 | [ADR-033](../../../../adr/ADR-033-2d-lane.md)（2D レーン） |
| 確認したコミット | `2863e97` |

`.tilepalette.json`（タイルの種類）と `.tilemap.json`（セルの配置）の型、JSON の読み書き、登録表、セルのビット配置を扱う。実効セル・衝突・書き換えは [README.md](README.md)（`TilemapSystem`）。

## 1. セルの値（`tilecell`）

セル 1 個は `uint32_t`。

| ビット | 内容 | 定数 |
|---|---|---|
| 0〜15 | `tileId`。0 = 空 | `kIdMask = 0xFFFF` |
| 16 | `flipX` | `kFlipX` |
| 17 | `flipY` | `kFlipY` |
| 18〜19 | 回転（反時計回りに 0 / 90 / 180 / 270 度。値は 90 度の個数） | `kRotShift = 18`、`kRotMask` |
| 20〜23 | 予約。読み書きでそのまま保つ | |
| 24〜31 | `damage` | `kDamageShift = 24` |

`tilecell::Make(tileId, flipX, flipY, rotation, damage)` が組み立て、`TileId`、`Rotation`、`Damage` が取り出す。

## 2. 定数

| 名前 | 値 | 意味 |
|---|---|---|
| `kTilemapChunkSize` | 16 | チャンクの一辺（セル） |
| `kTilemapChunkCells` | 256 | 1 チャンクのセル数 |
| `kMaxTilemapLayers` | 8 | 1 マップのレイヤー数の上限 |
| `kTileIdMax` | 65535 | タイル id の上限 |
| `kTileNeighborCount` | 8 | ルールタイルの隣接指定の長さ（NW N NE W E SW S SE） |
| `kMinCellSize` / `kMaxCellSize`（.cpp 内） | 0.001 / 1000 | セル寸法の丸め範囲（ワールド単位） |
| `kMaxHp`（.cpp 内） | 255 | `hp` の上限 |
| `kMaxTicksPerFrame`（.cpp 内） | 3600 | アニメの 1 コマの Tick 数の上限 |

## 3. 主要な型

### `TileDef`（タイル 1 種）

| メンバー | 型 | 意味 |
|---|---|---|
| `id` | `uint32_t` | 1〜`kTileIdMax` |
| `name` | `std::string` | 表示名 |
| `sprite` | `AssetID` | 既定の絵 |
| `collider` | `int32_t` | 0 = None、1 = Grid |
| `oneWay` | `bool` | 一方通行 |
| `hp` | `int32_t` | 0 = 壊れない、1〜255 |
| `destroyedTile` | `uint32_t` | 壊れた後のタイル（0 = 空） |
| `destroyEffect` | `AssetID` | 壊れたときに生成するプレハブ（0 = 無し） |
| `hasRule` / `variants` | `bool` / `vector<TileVariant>` | ルールタイル。`TileVariant` は `neighbors`（8 文字）と `sprite` |
| `hasAnim` / `ticksPerFrame` / `animFrames` | `bool` / `int32_t`（既定 8）/ `vector<AssetID>` | アニメーションタイル |

絵の選び方の優先順位は anim（コマ）、rule（隣接）、sprite の順（`TileDef` のコメント）。

### `TilePalette`

`hash`（= GUID。`TilePaletteLibrary` のキー）、`name`、`path`、`tiles`（id 昇順）。`Find(id)`、`NextId()`（最大 + 1。使い切っていたら 0）、`Add(name, sprite)`（id が尽きていたら null）を持つ。

### `TilemapAsset` と周辺

| 型 | メンバー | 意味 |
|---|---|---|
| `ChunkKey` | `cy`、`cx` | チャンクの添字。比較は `(cy, cx)` の昇順（JSON と走査の順） |
| `TileChunk` | `cells` | 256 個の `uint32_t`。添字 = `ly * 16 + lx`、`ly = 0` が下 |
| `TilemapLayer` | `name`、`sortingLayerId`、`orderInLayer`、`collision`（既定 true）、`chunks`（`map<ChunkKey, TileChunk>`） | 空のチャンクは持たない |
| `TilemapAsset` | `hash`、`name`、`path`、`palette`（`TilePalette` の `AssetID`）、`cellSize[2]`（既定 1.0）、`layers` | 先頭のレイヤーが奥。描画順は `sortingLayerId` / `orderInLayer` が決める |

`TilemapLayer::SetCell` は 0 を書いてチャンクが空になったら、そのチャンクを消す。存在しないチャンクへ 0 を書いても何も作らない。`GetCell` はチャンクが無ければ 0。

## 4. 主要な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `TilemapFloorDiv` / `TilemapFloorMod` | 負の座標でも床除算になる除算と剰余。`TilemapFloorMod` の結果は常に 0〜15。セル座標からチャンクへの変換に使う |
| `ResolveRuleVariant(palette, tileId, neighbors)` | `def->hasRule` なら `variants` を先頭から見て、最初に `NeighborsMatch` する変種の `sprite` を返す。どれも合わない / ルール無しは `def->sprite`。id が未登録なら null |
| `NeighborsMatch`（.cpp 内） | 8 文字の `pattern` を各隣接と比べる。`x` = 隣が同じ `tileId` であること、`o` = 隣が空であること、`.` = 任意。隣のセルは `tilecell::TileId` で id だけを見るので、flip・回転・damage は同種判定に影響しない |
| `TileAnimFrameIndex(ticksPerFrame, frameCount, tick)` | `(tick / max(ticksPerFrame, 1)) % frameCount`。`frameCount == 0` なら -1。`tick` は sim の Tick で、描画フレーム数ではない |
| `ResolveTileSprite(palette, def, neighbors, tick)` | `hasAnim` でコマが引けるならそのコマ、なければ `ResolveRuleVariant` |
| `TilePaletteLibrary::Sanitize` | 範囲外 id（0 と `kTileIdMax` 超）と重複 id（最初のものを残す）を捨て、`collider` を 0〜1、`hp` を 0〜255、`ticksPerFrame` を 1〜3600 に丸め、不正な `neighbors` は全部 `.` にし、id 昇順に並べ直す |
| `TilemapLibrary::Sanitize` | `cellSize` を 0.001〜1000（非有限は 1.0）に丸め、レイヤーを 8 までに切り、空のチャンクを捨てる |
| `FromJson` / `ToJson` | パレットは `"tilepalette"` キーが無いと false。タイルマップは空のチャンクを書かず、`FromJson` → `ToJson` で同一の JSON になる（ヘッダのコメント） |
| `Register` / `LoadFromFile` | `HashForPath` で GUID（`assetkey::Resolve`。未移動なら path-hash と同値）を求め、`map` へ入れて `epoch_` を 1 増やす。失敗時の戻り値は 0 |

`Epoch()` は登録・再登録のたびに増える。`TilemapSystem::RefreshCacheEpochs` が衝突キャッシュの無効化に使う。

## 5. モジュール注入

`tilepalette::Install` / `Library` / `Resolve` と `tilemap::Install` / `Library` / `Resolve` は、`spriteanim::` と同じ流儀の注入口。`EngineLoop` と `HeadlessSim` が起動時に `Install` し、ライブラリ破棄前に外す。メインスレッド専用。`Resolve` は未接続・未登録・0 のとき null を返す。

## 6. 前提と落とし穴

- ライブラリの中身は sim 状態ではなく、「再生時に同じ資産がある」前提の資産（ヘッダのコメント）。リプレイ・スナップショットが保存するのは、セルの書き換え差分（`TileOverride`）だけ。
- `std::map` を使っているので、走査順は `ChunkKey` の昇順で決定的。ハッシュコンテナは使っていない。
- `Enumerate()` は名前昇順。
- `TileDef::operator==` は既定の比較で、編集 UI が変更検知に使う想定（未確認）。

## 7. テスト

[`TilemapSelfTest.cpp`](../../../../../src/Engine/Engine/Tilemap/TilemapSelfTest.cpp)。一覧は [README.md](README.md) の第 9 節。

## 8. 関連

- [README.md](README.md): `TilemapSystem`（実効セル、衝突、破壊）
