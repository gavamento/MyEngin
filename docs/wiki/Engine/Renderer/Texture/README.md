# Renderer/Texture — 画像のクック・比較・書き出し

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Renderer/Texture/`](../../../../../src/Engine/Renderer/Texture/) |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6（Renderer Specification） |
| 確認したコミット | `2863e97` |

## 1. 役割

GPU を使わない、CPU だけの画像処理をまとめたフォルダ。次を受け持つ。

- PNG / JPG / TGA を、ミップ付きの DDS（BC1 / BC3 か RGBA8）へ変換するオフラインクック（`TextureCook::CookImageToDds`）
- PNG 2 枚の画素比較と差分ヒートマップの書き出し（`CompareImageFiles`。スクリーンショット回帰テスト用）
- RGBA8 の画素列を PNG へ保存すること（`WritePngRGBA`）
- stb 系ライブラリ（`stb_image`、`stb_image_write`、`stb_dxt`、`stb_truetype`）の実装を 1 つの翻訳単位に置くこと（`StbImpl.cpp`）

次は受け持たない。

- テクスチャの GPU への読み込み、非同期デコード、デバイス消失からの作り直し → `TextureLibrary`（[Device/テクスチャとメッシュのライブラリ](../Device/GpuResources.md)）
- 取り込み設定（`.meta` の sRGB・ミップ・圧縮）の解決 → Engine 層のアセット取り込み（[Engine/Asset](../../Engine/Asset/README.md)）
- フォントアトラスのグリフ焼成 → [Renderer/Text](../Text/README.md)（`stb_truetype` の実装だけはここにある）

名前は Texture だが、テクスチャの実体（`Texture`、`TextureLibrary`）は `Device/GpuResources.h` にある点に注意する。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`TextureCook.h`](../../../../../src/Engine/Renderer/Texture/TextureCook.h) / [`.cpp`](../../../../../src/Engine/Renderer/Texture/TextureCook.cpp) | 画像 → DDS のクック。ボックスフィルタでミップを作り、`stb_dxt` で BCn 圧縮する |
| [`ImageDiff.h`](../../../../../src/Engine/Renderer/Texture/ImageDiff.h) / [`.cpp`](../../../../../src/Engine/Renderer/Texture/ImageDiff.cpp) | PNG 2 枚の画素比較と差分ヒートマップ |
| [`ImageWrite.h`](../../../../../src/Engine/Renderer/Texture/ImageWrite.h) / [`.cpp`](../../../../../src/Engine/Renderer/Texture/ImageWrite.cpp) | `WritePngRGBA`。`_wfopen_s` で開き `stbi_write_png_to_func` で書く（ワイド文字のパスを通すため） |
| [`StbImpl.cpp`](../../../../../src/Engine/Renderer/Texture/StbImpl.cpp) | `STB_*_IMPLEMENTATION` を定義する唯一のファイル。`STBI_WINDOWS_UTF8` も定義する |
| [`TextureCookSelfTest.h`](../../../../../src/Engine/Renderer/Texture/TextureCookSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Texture/TextureCookSelfTest.cpp) | クックの回帰テスト |
| [`ImageDiffSelfTest.h`](../../../../../src/Engine/Renderer/Texture/ImageDiffSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Texture/ImageDiffSelfTest.cpp) | 画像比較の回帰テスト |

## 3. 全体図

```mermaid
flowchart LR
    src["PNG / JPG / TGA"] -->|"stbi_load"| rgba["RGBA8 mip0"]
    rgba --> loop["ミップ生成ループ<br>Downsample 2x2"]
    loop -->|"compress=true"| bc["CompressMip<br>stb_compress_dxt_block"]
    loop -->|"compress=false"| raw["RGBA8 のまま"]
    bc --> dds["DDS 書き出し<br>DdsHeader + ブロック列"]
    raw --> dds
    dds -.->|"読み込みは別モジュール"| lib["TextureLibrary::LoadDdsInto<br>(Device/GpuResources)"]
    shotA["撮影 PNG"] --> diff["CompareImageFiles"]
    shotB["golden PNG"] --> diff
    diff --> res["ImageDiffResult"]
    diff -->|"diffOutPath 指定時"| heat["ヒートマップ PNG<br>WritePngRGBA"]
```

## 4. 主要な型

### 4.1 `TextureCook::CookOptions`

`.meta` の Import Settings から渡すクックの設定（M39b）。既定値は従来の挙動に合わせてある。

| メンバー | 型 | 意味 |
|---|---|---|
| `generateMips` | `bool` | `true` でミップチェーンを作る。`false` は mip0 だけ |
| `compress` | `bool` | `true` で BCn（アルファ有りは BC3、無しは BC1）。`false` は RGBA8 非圧縮 |

### 4.2 `ImageDiffResult`

| メンバー | 型 | 意味 |
|---|---|---|
| `valid` | `bool` | 両方読めて寸法が一致した |
| `width` / `height` | `int` | 画像の寸法 |
| `maxChannelDiff` | `int` | 全画素・全チャンネルの絶対差の最大値（0〜255）。`tolerance` に関係しない |
| `diffPixels` | `int64_t` | `tolerance` を超えるチャンネルを 1 つでも持つ画素の数 |
| `diffPixelsAny` | `int64_t` | 差が 1 でもある画素の数（ノイズ量の把握用） |
| `totalPixels` | `int64_t` | 総画素数 |
| `worstX` / `worstY` | `int` | `maxChannelDiff` を出した画素（走査順で最初の 1 つ）。一致なら -1 |
| `error` | `std::string` | `valid=false` の理由（英字） |

寸法の不一致とファイル欠落は「差 0」ではなくエラー（`valid=false`）として返す。テストがこれを固定している。

### 4.3 DDS ヘッダ（`TextureCook.cpp` の無名名前空間）

`DdsPixelFormat`（32 バイト）と `DdsHeader`（124 バイト）を `#pragma pack(push, 1)` で定義する。
コメントに「読込側 GpuResources.cpp と同レイアウト」とあり、書き出しと読み込みで同じ形を別々に宣言している。

| 定数 | 値 | 意味 |
|---|---|---|
| `kDdsMagic` | `0x20534444` | ファイル先頭の `"DDS "` |
| `kDdsdMipMapCount` | `0x20000` | ミップ数が有効 |
| `kDdsdLinearSize` | `0x80000` | 圧縮形式で `pitchOrLinearSize` がトップ mip のバイト数 |
| `kDdsdPitch` | `0x8` | 非圧縮で `pitchOrLinearSize` が行ピッチ |
| `kDdpfFourCC` / `kDdpfRgb` / `kDdpfAlphaPixels` | `0x4` / `0x40` / `0x1` | ピクセル形式の種別 |
| `kDdsCapsMipMap` / `kDdsCapsComplex` / `kDdsCapsTexture` | `0x400000` / `0x8` / `0x1000` | caps フラグ |

## 5. 主要な関数

### 5.1 `bool TextureCook::CookImageToDds(const std::wstring& srcImagePath, const std::wstring& dstDdsPath, const CookOptions& opts)`

- 入力: 元画像のパス、出力 DDS のパス、`CookOptions`。
- 処理:
  1. `stbi_load` で RGBA8（4 チャンネル強制）に読む。元のチャンネル数 `comp == 4` ならアルファ有りとみなす。
  2. ミップごとに、`compress` なら `CompressMip`、そうでなければ RGBA8 のままブロック列へ追記する。
  3. `generateMips` が偽か、1x1 に達したら止める。次の段は `Downsample` で幅・高さを半分（最小 1）にする。
  4. `DdsHeader` を埋める。圧縮時は FourCC を `DXT5`（アルファ有り）か `DXT1` にし、`pitchOrLinearSize` をトップ mip のブロック数 × ブロックバイト数にする。非圧縮時は 32 bit の RGBA マスク（`rMask = 0x000000FF` など）を書く。
  5. マジック、ヘッダ、ブロック列の順に書き出す。
- 出力: 成功で `true`。ログに寸法・形式・ミップ数・KB を出す。
- 呼び出し元: エディタのアセットブラウザ（`AssetBrowserWindow.cpp`）とビルド設定画面（`BuildSettingsWindow.cpp`）。テストでは `TextureLoadBatchSelfTest.cpp` も呼ぶ。
- GPU を使わない。コメントは「決定論には無関係（アセット生成）」としている。

### 5.2 `ImageDiffResult CompareImageFiles(const std::wstring& aPath, const std::wstring& bPath, int tolerance, const std::wstring& diffOutPath)`

- 入力: 比較する PNG 2 枚、許容差 `tolerance`（既定 0）、差分画像の出力先（空なら書かない）。
- 処理: 両方を `stb_image` で CPU デコードし、全画素・全チャンネルの絶対差を数える。
- 出力: `ImageDiffResult`。`diffOutPath` が空でなければヒートマップ PNG を書く。一致部は元画像を暗いグレーで敷き、差のある画素は赤のチャンネルを 255、緑を `255 - d * 8`（0〜255 に丸める）にして、差が大きいほど黄 → 赤へ寄せる。
- D3D を使わないので、selftest と CLI の `--img-diff`（`EditorMain.cpp`）が同じ本体を通る（ヘッダのコメント）。

### 5.3 `bool WritePngRGBA(const std::wstring& path, const uint8_t* pixels, int width, int height, int rowPitch)`

`rowPitch` はバイト単位。`SwapChain::SaveBackbufferPng` がマップしたステージングテクスチャの `RowPitch` をそのまま渡す（[Device](../Device/README.md)）。

## 6. 処理の流れ

```mermaid
flowchart TD
    A["CookImageToDds"] --> B{"stbi_load 成功?"}
    B -->|"いいえ"| E1["ERROR ログ<br>false"]
    B -->|"はい"| C["cur = mip0, mipCount = 0"]
    C --> D{"compress?"}
    D -->|"はい"| F["CompressMip<br>4x4 ブロック, 端はクランプ"]
    D -->|"いいえ"| G["RGBA8 をそのまま追記"]
    F --> H["mipCount += 1"]
    G --> H
    H --> I{"generateMips=false<br>または 1x1?"}
    I -->|"いいえ"| J["Downsample<br>(cw/2, ch/2)"]
    J --> D
    I -->|"はい"| K["DdsHeader を埋めて書き出し"]
```

## 7. アルゴリズム解説

### 7.1 ミップ生成: 2x2 ボックスフィルタ

`Downsample` は、出力画素 (x, y) を入力の (2x, 2y)〜(2x+1, 2y+1) の 4 画素の平均にする。
奇数幅で右端・下端の相方が無いときは、同じ画素を 2 回使う（`sx1 = sx0`）。丸めは `(a + b + c + d + 2) / 4` の四捨五入。
1 段あたり O(画素数)、チェーン全体でも元画像の 4/3 倍程度の画素を 1 回ずつ読む。
sRGB のまま平均を取っている（リニアへの変換をしない）。これは実装の現状で、理由のコメントは無い。

### 7.2 BCn 圧縮

`CompressMip` は画像を 4x4 ブロックに切り、各ブロックを `stb_compress_dxt_block(dst, block, alpha, STB_DXT_HIGHQUAL)` に渡す。
ブロック数は `((w + 3) / 4) * ((h + 3) / 4)`、1 ブロックは BC1 で 8 バイト、BC3 で 16 バイト。
幅・高さが 4 の倍数でないときは、はみ出す画素を端の画素でクランプして埋める。

## 8. 前提と落とし穴

- **stb の実装は `StbImpl.cpp` だけに置く。** 他のファイルで `STB_IMAGE_IMPLEMENTATION` などを定義すると重複定義になる。`stb_dxt` と `stb_truetype` は `/W4` の警告を `#pragma warning(push, 0)` で抑えている。
- `STBI_WINDOWS_UTF8` を定義しているので、`stbi_load` へ渡すパスは UTF-8（`WideToUtf8` で変換）にする。
- アルファの判定は「元画像が 4 チャンネルか」だけで、全画素が不透明でも RGBA の PNG なら BC3 になる。
- DDS ヘッダのレイアウトは読み込み側（`GpuResources.cpp`）と別に宣言されている。片方だけを変えると読めなくなる。

## 9. テスト

| テスト | スイート名 | 固定している性質 |
|---|---|---|
| [`TextureCookSelfTest.cpp`](../../../../../src/Engine/Renderer/Texture/TextureCookSelfTest.cpp) | `texturecook`（Fast） | RGBA の PNG が DXT5（BC3）、RGB が DXT1（BC1）になる。16x16 でミップ数 5。ブロック列の長さがミップチェーンと一致する。非圧縮は FourCC 無しで 32 bit マスク。`generateMips=false` でミップ 1 段 |
| [`ImageDiffSelfTest.cpp`](../../../../../src/Engine/Renderer/Texture/ImageDiffSelfTest.cpp) | `imagediff`（Fast） | 同一画像は差 0 で `worstX` が無い。1 画素だけ違うと `diffPixels == 1`、`maxChannelDiff` が注入した差、最悪画素の位置が一致。許容差 3 は差 3 を飲み込み、許容差 2 は報告する。ヒートマップが書ける。寸法違い・ファイル欠落はエラー |

## 10. 関連

- [Renderer/Device](../Device/README.md) — `TextureLibrary`（GPU 読み込み・非同期デコード・復旧）と `SwapChain::SaveBackbufferPng`
- [Renderer/Text](../Text/README.md) — `stb_truetype` を使うフォントアトラス
- [Engine/Asset](../../Engine/Asset/README.md) — 取り込み設定とクックの呼び出し
- [engine_spec.md](../../../../../engine_spec.md) §6
