# CookedCache — クックキャッシュのヘッダ、無効化、封印、`kCookVersion`

| 項目 | 内容 |
|---|---|
| 対象ソース | [`CookedCache.h`](../../../../../src/Engine/Engine/Asset/CookedCache.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/CookedCache.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §10.2（Cooked asset cache） |
| 確認したコミット | `2863e97` |

[README.md](README.md) から分けたページ。

## 1. 役割

起動のたびに FBX / glTF を全部パースし、`.ogg` をデコードし直すのを避けるため、結果のバイト列を `<cache>\cooked\<guid 16hex><ext>` へ保存する（M51b）。このモジュールは、payload の中身を知らない「ヘッダつきの入れ物」である。payload の形式はクックする側が決める。

| 拡張子 | payload を作る側 |
|---|---|
| `.mmdl` | `ModelCook`（[ModelLoading.md](ModelLoading.md)） |
| `.mterr` | `TerrainAsset`（[TerrainAsset.md](TerrainAsset.md)） |
| `.mpcm` | `.ogg` のデコード結果（このフォルダの外、`LoadAudioFile`） |

`CookedCache.h` のコメントによれば、凸包の `.mcvx` と `.msfm` も同じ `kCookVersion` で無効になる。これらを作るコードはこのフォルダの外にある（未確認のため本ページでは扱わない）。

クックの blob は「パース結果の生バイト」であり、再生（Replay）した登録はフレッシュパースとビット同一であることが契約である（ヘッダのコメント）。

## 2. 状態

名前空間 `mye::CookedCache` の関数群で、状態は無名名前空間の 3 つのグローバルだけである。

| 変数 | 型 | 意味 |
|---|---|---|
| `g_dir` | `std::wstring` | クックファイルの置き場所 |
| `g_enabled` | `bool` | `Configure(dir, enabled)` で `enabled && !dir.empty()` |
| `g_sealed` | `bool` | 有効で、かつ `g_dir` に `kSealedMarker`（`L".sealed"`）があれば真 |

`Configure` は起動形態ごとに 1 回だけ呼ぶ（`SimInit.cpp` の `ConfigureSimCaches`）。プロジェクト起動なら `<project>\cache\cooked`、レガシー起動と配布物なら `<exeDir>\cache\cooked` である。`--no-cook-cache` で無効にできる。未設定（SelfTest など）のときは全 API が何もしない。

## 3. ファイル形式

| オフセット | 型 | 内容 |
|---|---|---|
| 0 | `uint32_t` | `kMagic` = `0x4B43594D`（`"MYCK"`、リトルエンディアン） |
| 4 | `uint32_t` | `kCookVersion` |
| 8 | `uint64_t` | ソースの GUID（`assetkey::Resolve(NormalizePathKey(src))`） |
| 16 | `uint64_t` | ソースのバイト数 |
| 24 | `int64_t` | ソースの更新時刻（`kOffMtime` = 24。自己修復で上書きする） |
| 32 | `uint64_t` | ソース全体の内容ハッシュ（`HashBytes`） |
| 40 | 文字列 | 正規化したソースパス（UTF-8。長さ `uint32_t` + 本体） |
| — | `uint32_t` + 文字列の列 | deps（クック時に解決した外部ファイルの絶対パス） |
| — | `uint64_t` + バイト列 | payload の長さと本体 |

固定部は 40 バイト（`kFixedHeaderSize`）。更新時刻は `file_time_type` の生のカウントで、時計の意味には立ち入らない。「前回見た値と同じか」だけが問題で、違っていても内容ハッシュが最終判定するからである（ソースのコメント）。

## 4. 無効化の判定（`ReadValidated`）

```cpp
bool ReadValidated(const std::wstring& srcPath, const wchar_t* ext,
                   std::vector<uint8_t>& payloadOut);
```

`false` は「キャッシュなし、または無効」を表し、呼び出し側はフレッシュパースする。

```mermaid
flowchart TD
    A["ReadValidated(src, ext)"] --> B{"ファイルがあり<br>ヘッダを読める"}
    B -->|"いいえ"| X["false"]
    B -->|"はい"| C{"magic・version・guid<br>が一致"}
    C -->|"いいえ"| X
    C -->|"はい"| S{"封印中か"}
    S -->|"はい"| DP["deps は読み飛ばす"]
    S -->|"いいえ"| D{"pathKey が一致"}
    D -->|"いいえ"| X
    D -->|"はい"| E{"size が一致"}
    E -->|"いいえ"| X
    E -->|"はい"| F{"mtime が一致"}
    F -->|"はい"| G["deps が全部存在するか"]
    F -->|"いいえ"| H{"内容ハッシュが一致"}
    H -->|"いいえ"| X
    H -->|"はい"| I["ヘッダの mtime を<br>その場で書き換える"]
    I --> G
    G -->|"欠けている"| X
    G -->|"揃っている"| P["payload 長を検算して返す"]
    DP --> P
```

各判定の理由（ヘッダとソースのコメント）:

- **pathKey の不一致（ファイルの移動）でも捨てる。** blob は外部テクスチャを解決済みの絶対パスで持っているので、移動後に古い blob を再生すると古いパスのテクスチャを読みに行く。サブアセットの `AssetID` は `.meta` の GUID 由来なので、再クックしてもキーは変わらない。
- **mtime だけが変わったとき（touch など）は自己修復する。** 内容ハッシュが一致すれば、ヘッダの mtime をオフセット 24 に書き直す。次回からハッシュの計算を省ける。
- **deps は存在だけを確かめる。** テクスチャの内容は Replay のときに実ファイルを読み直すので、編集は自動で反映される。消えたか動いたときだけ捨てる。
- **payload の長さを検算する。** `r.pos + payloadSize != file.size()` なら切れたファイルとして捨てる。

ヘッダの読み取りは境界検査つきの `Reader` で行い、壊れたファイルでも落ちない。

計算量: キャッシュが当たる通常の起動では、ファイル全体の読み込み O(クックファイルの大きさ) と stat 1 回で済む。mtime が食い違ったときだけ、ソース全体を読んでハッシュする O(ソースの大きさ) が加わる。

## 5. 書き出し（`Write`）

```cpp
bool Write(const std::wstring& srcPath, const wchar_t* ext, const void* payload,
           size_t payloadSize, const std::vector<std::wstring>& deps = {});
```

ソースを stat して全体を読み、ハッシュを計算してヘッダを作る。書き出しは `<cookPath>.<PID>.tmp` へ書いてから `std::filesystem::rename` で置き換える。

```cpp
// ★テンポラリ名には PID を混ぜる — replay_verify.bat の並列化で複数プロセスが同一
//   アセットを同時にクックしうる。固定名だと 2 者が同じ .tmp へ交互に書いて混線し、
//   rename に勝った側が壊れたファイルを残す
const std::wstring tmpPath = cookPath + L"." + std::to_wstring(_getpid()) + L".tmp";
```

書きかけのファイルを次の起動が有効なヘッダと誤認しないようにするため、直接書かない。

## 6. `kCookVersion` の履歴

`kCookVersion`（現在 8）は blob の形式の版で、**blob の形式やキーの意味を変えたら必ず上げる**。ヘッダの検証は blob の中身を見ないので、版でしか古い blob を弾けない。上げると全キャッシュが無効になる。

| 版 | 変更 | 上げないと起きること |
|---|---|---|
| 2 | M67: `Material` に `reflectionClass` を追加し、56 → 64 バイト。足りない 4 バイトを明示的に詰める | 旧キャッシュを短く読み、以降のフィールドが全部ずれる |
| 3 | M74a: サブアセットの登録名が `"<正規化絶対パス>#..."` から `"guid://<16hex>#..."` へ | 旧形式のキーが再生され、新形式のシーン参照が全部空振りする |
| 4 | FBX の継承モード補正（`inherit_mode_handling = COMPENSATE`） | スキン付き FBX の骨が Spine 以下で原点へ潰れたまま再生される |
| 5 | M89p: glTF の STEP / CUBICSPLINE のアニメを線形キーへ直して読む | CUBICSPLINE の接線を値として読んだクリップが残る |
| 6 | M90e: blob の先頭に LOD 設定、メッシュごとに LOD の index 列と段表 | 旧 blob をこの並びで読めない |
| 7 | FBX のスキン付きメッシュにスキンを結ぶ（`CookedMesh::skinKey`）。凸包などをバインドポーズから作る | 旧 `.mcvx` / `.msfm` が cm 単位（100 倍）の形を持ったまま |
| 8 | M110: glTF の法線と金属度粗さの画像。`Material` に `ormTex` が増えて 64 → 72 バイト | 旧 blob の `Material` が 64 バイトのまま |

版 2 の注意は ★ コメントになっている。`AssetID`（`uint64_t`）の 8 バイト境界のせいで 60 バイトが暗黙に 64 へ丸められると、詰め物の中身が不定になり、同じ入力でもクックファイルのバイト列が実行ごとに変わる。そうなると `CookedCacheSelfTest` の `memcmp` が不定になる。そのため詰め物を明示している。

`ModelCook.cpp` の先頭には、blob に `memcpy` で書く型の大きさを固定する `static_assert` が並ぶ。

| 型 | 大きさ |
|---|---|
| `MeshVertex` | 52 バイト |
| `Material` | 72 バイト |
| `importmeta::ModelLodSettings` | 28 バイト |
| `MeshLodLevel` | 12 バイト |

型の大きさが変わるとコンパイルエラーになり、版の上げ忘れを防ぐ。

LOD 設定の変更は版では扱わない。`.meta` はヘッダ検証の対象外なので、`ModelCook::TryReplayFromCache` が blob の中の設定と現在の `.meta` を比べて、違えば再クックする。

`TerrainAsset::kBlobVersion` と `FractureAsset::kVersion` は、それぞれのファイル形式の版で、`kCookVersion` とは独立である。`kCookVersion` は「キャッシュ全体の無効化」、`kBlobVersion` は「`.mterr` の中身の互換性」を表す（`TerrainAsset.h` のコメント）。

## 7. 封印キャッシュ（M51j）

配布ビルドの `cache\cooked` に `.sealed` マーカーがあると、`ReadValidated` は pathKey、stat、内容ハッシュ、deps の検証を飛ばす。magic、version、guid だけは見る。

配布物は移設で pathKey と mtime が必ずずれ、DDS の一括クックの後は元の画像そのものがない。封印キャッシュは「クック時の登録列」をそのまま再生して、移設先で全部外れて再パース（しかも元画像がなくて失敗）するのを避ける。マーカーは Build Settings のパッケージ段階が配布物の側にだけ書く。リポジトリやプロジェクトの `cooked` ディレクトリには置いてはいけない（ヘッダのコメント）。

封印中に外部テクスチャの絶対パスが存在しないとき、`ModelCook::Replay` は `"\assets\"` 以降を現在の assets ルートに付け替えて読む。

## 8. テスト

[`CookedCacheSelfTest.cpp`](../../../../../src/Engine/Engine/Asset/CookedCacheSelfTest.cpp) の `RunCookedCacheSelfTest()`（スイート名 `cookedcache`）:

| 節 | 固定している性質 |
|---|---|
| (0) | `Configure` 前は全 API が何もしない |
| (1) | 実アセット（glTF / FBX）のクックが決定的で、形式の往復と、キャッシュ経由の再生の内容がフレッシュパースと一致する |
| (1b) | glTF の法線・金属度粗さの画像（M110） |
| (2) | blob を書き換えると登録内容に現れる（キャッシュ経由の経路が本当に使われた証明） |
| (3) | 無効化の組み合わせ（size、mtime、内容、pathKey、deps、版） |
| (3b) | 封印キャッシュでソース検証が飛ぶ |
| (4) | NaN、-0.0、非正規化数の float のビットが往復で保たれる |
| (5) | `.ogg` PCM（`.mpcm`）の往復 |
| (6) | 地形クック（`.mterr`） |

## 9. 関連

- [README.md](README.md)、[ModelLoading.md](ModelLoading.md)、[TerrainAsset.md](TerrainAsset.md)、[AssetDatabase.md](AssetDatabase.md)
- [engine_spec.md](../../../../../engine_spec.md) §10.2
