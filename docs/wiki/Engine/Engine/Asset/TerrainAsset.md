# TerrainAsset — 地形のクック、手続き生成、ブラシ編集

| 項目 | 内容 |
|---|---|
| 対象ソース | [`TerrainAsset.h`](../../../../../src/Engine/Engine/Asset/TerrainAsset.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/TerrainAsset.cpp)、[`TerrainEdit.h`](../../../../../src/Engine/Engine/Asset/TerrainEdit.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/TerrainEdit.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §10.4 の「Terrain asset source and editor brushes」「Terrain heightfield collider (M59i)」 |
| 確認したコミット | `2863e97` |

[README.md](README.md) から分けたページ。

## 1. 役割

- `.terrain.json`（地形の作り方のレシピ）を読み、ハイトマップ（R16）、スプラットマップ（RGBA8）、レイヤ定義からなる `TerrainData` を組む（M58a）
- その結果を `.mterr` としてクックキャッシュに保存し、次からはデコードを省く
- ブラシ編集、Undo 用の矩形パッチ、編集結果のサイドカー `.terrain.edit`（M58f）

ソースのコメントは仕様の章を「spec §6.5」と書いているが、現在の engine_spec.md の §6.5 は描画ロードマップの非目標の節で、地形の記述は §10.4 の中にある。

GPU、D3D、`World`、ImGui には依存しない純データの層である。そのため、クック、往復、境界検査を全部 SelfTest で回せる（ヘッダのコメント）。描画（`TerrainSystem`）と sim の地形コリジョン（`TerrainColliderLibrary`、M59i）の両方がこのデータを読む。

## 2. 全体図

```mermaid
flowchart TD
    J[".terrain.json<br>寸法・レイヤ・ノイズ"] --> CF["CookFromSource"]
    HI["ハイトマップ画像<br>PNG 16bit / .r16 / .raw"] --> CF
    SI["スプラット画像 RGBA"] --> CF
    ED[".terrain.edit<br>ブラシの結果"] -->|"ApplyEditSidecar<br>最後に被せる"| CF
    CF --> TD["TerrainData"]
    TD -->|"WriteCache"| CC["CookedCache<br>.mterr"]
    CC -->|"Load がヒット"| TD
    TD --> TS["TerrainSystem 描画"]
    TD --> TC["TerrainColliderLibrary<br>sim のコリジョン"]
    BR["TerrainEdit::ApplyBrush"] --> TD
    TD -->|"SaveEdits"| ED
```

## 3. 主要な型

### 3.1 `TerrainData`

| メンバー | 型 | 意味 |
|---|---|---|
| `heightW` / `heightH` | `uint32_t` | ハイトマップの頂点数。既定 129 × 129 |
| `splatW` / `splatH` | `uint32_t` | スプラットの解像度。既定 128 × 128 |
| `worldSizeX` / `worldSizeZ` | `float` | ワールド寸法（m）。既定 256 × 256 |
| `heightBase` | `float` | 正規化高さ 0 に対応するワールド Y（m）。既定 0 |
| `heightScale` | `float` | 正規化高さ 1 との差（m）。既定 32 |
| `heightSrc` / `splatSrc` / `editSrc` | `TerrainSourceImage` | 焼き込んだ画像とサイドカーの同一性（相対パス、バイト数、内容ハッシュ） |
| `proc` | `TerrainProcedural` | 手続き生成のパラメータ |
| `layers` | `std::vector<TerrainLayer>` | 地表マテリアル。最大 `kMaxLayers`（4） |
| `heights` | `std::vector<uint16_t>` | `heightW * heightH`、行優先（Z が外側） |
| `splat` | `std::vector<uint8_t>` | `splatW * splatH * 4`。1 テクセルの和は `kSplatWeightSum`（255） |

既定値は `CookFromSource` が JSON を読む前に入れる値である。`Valid()` は要素数、上限、寸法の整合を確かめ、`Deserialize` と `CookFromSource` の出口で必ず通す。`HeightAtTexel(x, z)` は頂点のワールド高さを返し、範囲外はクランプする。

`TerrainLayer` は `name`、`albedo`、`normal`（`.terrain.json` からの相対パス）、`tilingU` / `tilingV`（既定 8）、`tintR` / `tintG` / `tintB`（authored sRGB、既定 1）を持つ。パスを相対のまま保存するのは、絶対パスを焼くと配布物を移設した瞬間に全部空振りするためである（M51j の封印クックで踏んだのと同じ穴）。

`TerrainProcedural` は `seed`（1）、`octaves`（4）、`frequency`（3）、`lacunarity`（2）、`gain`（0.5）。

### 3.2 定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kTerrainExt` | `L".mterr"` | クックファイルの拡張子 |
| `kSourceSuffix` | `L".terrain.json"` | ソースの拡張子 |
| `kBlobVersion` | 3 | `.mterr` の中身の版。v2 = レイヤに tint（M58d）、v3 = 編集サイドカーの刻印（M58f） |
| `kMaxLayers` | 4 | RGBA8 の 4 チャンネルが構造的な上限 |
| `kMaxResolution` | 4097 | 解像度の上限（4096 タイル + 継ぎ目の 1 列）。壊れた blob の巨大な要素数で `bad_alloc` しないため |
| `kSplatWeightSum` | 255 | 1 テクセルの重み合計 |

`kBlobVersion` と `CookedCache::kCookVersion` は独立している。版が違う `.mterr` は `Deserialize` が弾き、`Load` が黙って再クックする。旧版を読む互換コードは持たない（`.mterr` は `cache\` の生成物なので、焼き直すのが最も安い）。

## 4. 主要な関数（`TerrainAsset`）

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `CookFromSource(srcPath, out)` | JSON を読む → 既定値に `heightRes`、`splatRes`、`worldSize`、`heightBase`、`heightScale`、`procedural`、`layers` を上書き → 高さを決める（`heightmap` があれば画像、`flatHeight` があれば平坦、なければ fBm）→ スプラットを決める（`splatmap` があれば画像、平坦なら全部レイヤ 0、なければ高さ帯）→ `ApplyEditSidecar` → `Valid()` → `true` |
| `Load(srcPath, out)` | 下の 6 節 |
| `WriteCache(srcPath, d)` | `Serialize` → 画像とサイドカーの絶対パスを deps にして `CookedCache::Write` |
| `Serialize` / `Deserialize` | blob ⇄ 構造体。payload の先頭は `kMagic`（`0x52525450`、`"PTRR"`）。`Deserialize` は境界検査つき |
| `QuantizeSplatWeights(weights, out)` | 7.2 節 |
| `ResolveLayerPath(srcPath, rel)` | レイヤの相対パスを絶対パスへ。空は空のまま |
| `IsSourcePath(path)` | `.terrain.json` か（大文字小文字は無視） |

`.r16` / `.raw` のハイトマップは解像度をファイルに持たないので、JSON の `heightRes` を正としてファイルサイズ（`w * h * 2` バイト）で検算する。PNG などは stb で 16 ビットとして読む。スプラット画像は読んだ直後に全テクセルを `QuantizeSplatWeights` で正規化する。素材の RGBA の和が 255 とは限らないためである。

## 5. 主要な関数（`TerrainEdit`）

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `ApplyBrush(d, b)` | `d.Valid()` と `b` の数値を確かめ、`b.mode` で 7 種類に振り分ける。1 バイトでも変われば `true` |
| `MakeDiffPatch(before, after, out)` | 変わったテクセルのバウンディングボックスを、高さとスプラットで別々に矩形パッチにする |
| `ApplyPatch(d, p, redo)` | 矩形と要素数を**全部検算してから**書く。`redo` なら after、偽なら before を書く |
| `SerializePatch` / `DeserializePatch` | パッチ ⇄ バイト列（`UndoFileOp::bytes`）。先頭は `"TPAT"` |
| `EditPathFor(srcPath)` | `<x>.terrain.json` → `<x>.terrain.edit`。ソースでなければ空 |
| `SaveEdits(srcPath, d)` | サイドカーを書く → `d.editSrc` に今書いたバイト列の大きさとハッシュを刻む → `TerrainAsset::WriteCache` |
| `SampleHeightLocal(d, lx, lz)` | 地形ローカル XZ の高さ（双一次補間）。エディタ専用 |
| `RaycastLocal(d, origin, dir, maxDist, outHit)` | 高さ場とレイの交点。エディタ専用 |

`Brush` のメンバー: `mode`（`BrushMode`）、`centerX` / `centerZ`（地形ローカル XZ、m）、`radius`（m、既定 8）、`strength`、`layer`、`targetHeight`、`terraceStep`（既定 2 m）、`noiseScale`（既定 0.5 m）、`noiseSeed`。

`BrushMode` は `Raise`（0）、`Smooth`（1）、`Paint`（2）、`Lower`（3）、`Flatten`（4）、`Noise`（5）、`Terrace`（6）。

ブラシも Undo / Redo も `SaveEdits` の 1 本を通る。2 経路に分けると「塗ったときだけ、または戻したときだけキャッシュが腐る」バグになる（ヘッダのコメント）。`SampleHeightLocal` と `RaycastLocal` は sim から呼んではいけない（★ コメント）。sim の地形コリジョンは `TerrainColliderLibrary` が自分で読み込んだデータで行う。

パッチを矩形にしたのは、地形全体のスナップショットを 2 枚持つと 1 ストロークで数十 MB になるためである（4097² の R16 だけで 33 MB）。

## 6. 処理の流れ: `Load`

```mermaid
flowchart TD
    A["Load(srcPath)"] --> B{"CookedCache::ReadValidated<br>.mterr"}
    B -->|"ヒット"| C{"Deserialize と<br>画像・サイドカーの照合"}
    C -->|"一致"| OK["キャッシュの TerrainData"]
    C -->|"不一致"| D["CookFromSource"]
    B -->|"ミス"| D
    D -->|"失敗"| NG["false"]
    D --> W["WriteCache"]
    W --> OK2["新しい TerrainData"]
```

`CookedCache` の deps は存在しか見ないが、地形は画像の**中身**を blob に焼き込む。そのため「`.terrain.json` を触らずに PNG だけ差し替えた」を取りこぼさないよう、`TerrainSourceImage` のバイト数と内容ハッシュを `Load` で照合する（`SourceImageStillMatches`）。封印キャッシュ中は元画像がないので照合しない。

サイドカーは `EditSidecarStillMatches` で別に照合する。相対パスが空だと `SourceImageStillMatches` は素通りするので、「なかったサイドカーが増えた」（初めてブラシを当てた地形を別のプロセスが開く）をキャッシュが隠してしまう。ディスク上の有無と blob の主張が食い違えばミスにする（★ コメント）。

呼び出し元は `TerrainColliderLibrary.cpp`、`SceneViewWindow.cpp`、`AssetOps.cpp`、`BuildSettingsWindow.cpp`。

## 7. アルゴリズム解説

### 7.1 値ノイズと fBm（手続き生成）

画像を 1 枚も同梱せずにデモ地形を置くための経路である。

- 格子値 `LatticeValue(x, y, seed)` は `HashCombine` で seed と整数座標を混ぜ、上位 24 ビットを [0, 1) にする。2^24 までは float が整数を厳密に表せるので丸めが入らない。
- `ValueNoise` は 4 つの格子値を smoothstep `t² (3 − 2t)` で双一次補間する。
- `Fbm` はオクターブ o ごとに `seed + o × 1013` のノイズを足す。周波数は `lacunarity` 倍、振幅は `gain` 倍ずつ変え、振幅の合計で割る。オクターブ数は 1〜8 にクランプする。

```
fbm(u, v) = Σ_o gain^o · noise(u · f · lacunarity^o, v · f · lacunarity^o) / Σ_o gain^o
```

`rand()` も実時間も使わず、`/fp:precise` 固定なので Debug / Release / WARP でビット一致する（ソースのコメント）。計算量はテクセル数 × オクターブ数に比例する。

手続きスプラット（`GenerateSplat`）は、同じ fBm の値 h を高さ帯に分ける。レイヤ数 n のとき、レイヤ i の中心を `(i + 0.5) / n`、幅を `1 / n` とし、重みを三角形の窓 `max(0, 1 − |h − center| / band)` にする。隣接する帯だけが混ざる。

### 7.2 スプラットの量子化（最大剰余法）

`QuantizeSplatWeights` は任意のスケールの 4 つの重みを、合計がちょうど 255 の 4 バイトにする。

1. 負、NaN、無限大は 0 にする。合計が 0 ならレイヤ 0 を 255 にする（合計 0 のテクセルを許すと、シェーダが 0 除算するか黒く抜ける）。
2. 各重みを `w / sum × 255` に拡大し、切り捨てた整数部と小数部に分ける。
3. 足りない分を、小数部の大きい順に 1 ずつ配る。同じレイヤに 2 回は配らない。同点はレイヤ番号の若い順。

同点の扱いを番号順に固定するのは、浮動小数の比較順に結果を依存させず決定的にするためである（ソースのコメント）。

### 7.3 ブラシの減衰

ブラシの重みは中心 1、縁 0 の smoothstep である。

```
t = clamp(dist / radius, 0, 1)
falloff = 1 − t² (3 − 2t)
```

`Raise` は正規化高さに `strength / heightScale × falloff` を足し、[0, 1] にクランプして `round(v × 65535)` で 16 ビットに戻す。`Smooth` は近傍平均を**書き込む前の高さ**から取る。書きながら読むと走査順が結果に効いてしまうためである（★ コメント）。`Paint` は量子化正規化を通し、テクセルの合計 255 を崩さない。

## 8. 前提と落とし穴

- **クックはバイト決定論。** 同じソースを 2 回焼いたら payload がビット一致する。地形コリジョンがこのデータを sim のワールドハッシュに持ち込むためである。サイドカーの直列化も同じ（`TerrainEdit.h` の ★ コメント）。
- **サイドカーは解像度が一致する限りレシピに勝つ。** `ApplyEditSidecar` はレシピを解いた後に被せる。レシピを変えてもブラシの結果は残る。
- **`ApplyPatch` は全部検算してから書く。** 途中で弾くと半分だけ巻き戻った地形が残り、その状態から次の Undo を当てると元に戻せなくなる（★ コメント）。
- **`SaveEdits` の刻印は書いたバイト列から作る。** 読み直すと、書いた直後に別の誰かが触った場合に「キャッシュだけが未来を指す」状態になる。
- **`SaveEdits` のサイドカー書き出しは `std::ofstream` で直接行う。** `WriteFileReplacing` は使っていない。

## 9. テスト

- [`CookedCacheSelfTest.cpp`](../../../../../src/Engine/Engine/Asset/CookedCacheSelfTest.cpp) の (6) 節が、地形クック（`.mterr`）の決定性と往復を検査する（[CookedCache.md](CookedCache.md) の 8 節）。
- `src/Editor/SelfTest/TerrainSelfTest.cpp` が、ブラシとパッチ（Undo / Redo の往復でハイトマップがバイト一致すること）をヘッドレスで検査する（`TerrainEdit.h` のコメント）。

## 10. 関連

- [README.md](README.md)、[CookedCache.md](CookedCache.md)
- [Physics](../Physics/README.md) — `TerrainColliderLibrary`
- [engine_spec.md](../../../../../engine_spec.md) §10.4
