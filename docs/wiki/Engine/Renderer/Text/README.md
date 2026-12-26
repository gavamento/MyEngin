# Renderer/Text — フォントアトラス（ビットマップと SDF）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Renderer/Text/`](../../../../../src/Engine/Renderer/Text/) |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6（Renderer Specification） |
| 確認したコミット | `2863e97` |

## 1. 役割

ゲーム内 UI と VFX の文字を描くための、グリフのテクスチャ（アトラス）を作るフォルダ。次を受け持つ。

- TTF / TTC を `stb_truetype` で必要な文字だけ焼き、成長するアトラスへ載せる `FontAtlas`（M34。RGBA8 のカバレッジ）
- 同じく符号付き距離場（SDF）で焼く `SdfFontAtlas`（M111g。R8）
- UTF-8 の解読、棚（シェルフ）パッキングなど、D3D に依存しない純関数（`FontGeometry.h`）
- プロジェクトのフォントファイルを選ぶ唯一の規則 `fontfiles::ListProjectFontFiles`

次は受け持たない。

- 文字列のレイアウト（折り返し、揃え）とクアッドの構築、描画 → [Engine/UI](../../Engine/UI/README.md)（`UIRenderer`）、[Engine/Vfx](../../Engine/Vfx/README.md)（`VfxRenderer` の TextMesh）
- sim が使うフォント計測表（M75d）→ [Engine/UI](../../Engine/UI/README.md)（`UITextMetrics`、`UIFontMetricsCook`）
- エディタの ImGui のフォント → [Renderer/ImGui](../ImGui/README.md)

テキストは描画専用で、sim とリプレイの決定性には関わらない（`FontGeometry.h` のコメント）。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`FontFiles.h`](../../../../../src/Engine/Renderer/Text/FontFiles.h) / [`.cpp`](../../../../../src/Engine/Renderer/Text/FontFiles.cpp) | `<assetsRoot>\fonts\` 直下の `.ttf` / `.ttc` をフルパスの名前順で返す |
| [`FontGeometry.h`](../../../../../src/Engine/Renderer/Text/FontGeometry.h) | `FontGlyphInfo`、`FontGlyphMap`、`fontgeom::Utf8Next`、`fontgeom::FontShelfPacker`（ヘッダのみ） |
| [`FontAtlas.h`](../../../../../src/Engine/Renderer/Text/FontAtlas.h) / [`.cpp`](../../../../../src/Engine/Renderer/Text/FontAtlas.cpp) | ビットマップの動的グリフキャッシュ。TTF が無ければ内蔵 8x8（ASCII のみ） |
| [`SdfFontAtlas.h`](../../../../../src/Engine/Renderer/Text/SdfFontAtlas.h) / [`.cpp`](../../../../../src/Engine/Renderer/Text/SdfFontAtlas.cpp) | フォント 1 本ごとの SDF グリフキャッシュ。焼く字数に予算がある |

## 3. 全体図

```mermaid
classDiagram
    class FontAtlas {
        fontData_ : TTF の全バイト
        pixels_ : RGBA8 の CPU ミラー
        packer_ : FontShelfPacker
        glyphs_ : FontGlyphMap
        version_
        Init()
        EnsureText()
        Find()
        Grow()
    }
    class SdfFontAtlas {
        pixels_ : R8 の CPU ミラー
        packer_ : FontShelfPacker
        entries_ : コードポイントから Entry
        version_
        Init()
        EnsureText(utf8, budget)
        Find()
        Grow()
    }
    class FontShelfPacker {
        width
        height
        cursorX
        cursorY
        rowH
        Reset()
        Alloc()
    }
    class FontGlyphInfo {
        u0 v0 u1 v1
        w h
        xoff yoff
        advance
        valid
    }
    FontAtlas *-- FontShelfPacker
    SdfFontAtlas *-- FontShelfPacker
    FontAtlas *-- FontGlyphInfo
    SdfFontAtlas ..> FontAtlas : TtfData を共有して読む
```

## 4. 主要な型

### 4.1 `FontGlyphInfo`

焼いたグリフ 1 個の計測。単位はベイク px。

| メンバー | 型 | 意味 |
|---|---|---|
| `u0`, `v0`, `u1`, `v1` | `float` | アトラス上の正規化 UV |
| `w`, `h` | `float` | ビットマップの寸法 |
| `xoff`, `yoff` | `float` | ベースライン原点からビットマップ左上まで（`yoff` は上が負。`stbtt_GetGlyphBitmapBox` 準拠） |
| `advance` | `float` | 送り幅 |
| `valid` | `bool` | `false` は焼成失敗。呼び出し側は `'?'` を使う |

`FontGlyphMap` は `std::unordered_map<uint32_t, FontGlyphInfo>`。

### 4.2 `fontgeom::FontShelfPacker`

| メンバー | 型 | 意味 |
|---|---|---|
| `width` / `height` | `int` | アトラスの寸法 |
| `cursorX` / `cursorY` | `int` | 次に置く位置。初期値 1（1 px の境界パディング） |
| `rowH` | `int` | 今の棚の高さ |

### 4.3 `FontAtlas`

| メンバー | 型 | 意味 |
|---|---|---|
| `ready_` / `ttfMode_` | `bool` | 準備済みか / TTF を使っているか（偽なら内蔵 8x8） |
| `device_` | `GraphicsDevice*` | 借りているデバイス |
| `fontData_` | `std::vector<uint8_t>` | TTF の全バイト。`stbtt` がポインタを持つので寿命をこれが担う |
| `info_` | `std::unique_ptr<stbtt_fontinfo>` | フォント情報 |
| `scale_` | `float` | `stbtt_ScaleForPixelHeight(kBasePx)` |
| `ascentPx_` / `baseLineHPx_` | `float` | ベイク px の ascent と行高 |
| `pixels_` | `std::vector<uint8_t>` | RGBA8 の CPU ミラー |
| `atlasSize_` | `int` | 一辺の画素数 |
| `packer_` | `FontShelfPacker` | 配置 |
| `tex_` / `srv_` | `ComPtr` | GPU テクスチャと SRV |
| `glyphs_` | `FontGlyphMap` | 焼いたグリフ |
| `version_` | `uint32_t` | 成長の世代。UV をフレームをまたいで覚える側の無効化キー |

| 定数 | 値 | 意味 |
|---|---|---|
| `kUILineH` | 10 px | `fontScale = 1` の行高（8x8 時代からの互換値） |
| `kBasePx` | 32 px | TTF を焼く基準の高さ |
| `kAtlasStart` | 512 | 開始のアトラス寸法 |
| `kAtlasMax` | 2048 | 上限（RGBA8 で 16 MB） |

### 4.4 `SdfFontAtlas` と `SdfGlyphInfo`

`SdfGlyphInfo` はアトラス上の画素矩形（`x`、`y`、`w`、`h`。`w == 0` は空グリフで描かない）と `xoff` / `yoff`。

`SdfFontAtlas` のメンバーは `FontAtlas` とほぼ同じ形（`info_`、`scale_`、`ascentPx_`、`lineHPx_`、`pixels_`（R8）、`size_`、`packer_`、`tex_`、`srv_`、`version_`）で、加えて次を持つ。

| メンバー | 型 | 意味 |
|---|---|---|
| `entries_` | `unordered_map<uint32_t, Entry>` | コードポイント → グリフ。`Entry::substitute` が真なら `'?'` で描く。引くだけで走査しない |
| `warnedFull_` | `bool` | 満杯の警告を 1 回だけ出す |
| `bakedCount_` / `bakeSeconds_` | `uint32_t` / `double` | 計測用。描画結果には使わない |

| 定数 | 値 | 意味 |
|---|---|---|
| `kBakePx` | 48 | 行高（ascent − descent）を何 px で焼くか |
| `kSpreadPx` | 6 | 縁から何 px で 0 / 255 に飽和させるか |
| `kStartSize` / `kMaxSize` | 1024 / 4096 | アトラスの開始と上限 |
| `kOnEdge` | 128 | 縁の値（シェーダと stb の `onedge_value` で揃える） |
| `kEdgeValue` | 128/255 | 正規化した縁の値 |
| `kValuePerPx` | (128/6)/255 | 焼き px 1 つぶんの値の変化 |

48 と 6 は画質と焼き時間の釣り合いで選んだ（ヘッダのコメント）。

## 5. 主要な関数

### 5.1 `bool FontAtlas::Init(GraphicsDevice& device, const std::wstring& assetsRoot, bool forceEmbedded)`

- 処理: フォントの候補を次の順に並べ、最初に `InitTtf` が成功したものを使う。
  1. `fontfiles::ListProjectFontFiles(assetsRoot)` の結果（名前順）
  2. `%WINDIR%\Fonts\` の `YuGothM.ttc` → `meiryo.ttc` → `msgothic.ttc`（`ImGuiTheme` と同じ優先順）
  3. どれも使えなければ内蔵 8x8（`InitEmbedded8x8`、ASCII のみ。警告を出す）
- `forceEmbedded = true` は TTF の探索を丸ごと飛ばして 8x8 に固定する。スクリーンショット回帰の golden を「そのマシンに入っているフォント」から切り離すため。英語版 Windows Server の CI ランナーには日本語 TTF が無い（M52c、コメント）。
- 最後に `EnsureText("?")` で代用グリフを常に焼いておく。
- `stb_truetype` は CFF ベースの `.otf` に対応しない（ヘッダのコメント）。

### 5.2 `void FontAtlas::EnsureText(const char* utf8)` / `Find` / `Glyphs`

`EnsureText` は文字列の全コードポイントのうち未焼成のものを焼く。`BakeInto` が満杯で `false` を返すと `Grow` し、もう一度焼く（`EnsureCodepoint`）。
フォントに無い文字は `valid = false` の `FontGlyphInfo` を記録し、呼び出し側が `'?'` で描く。

使い方は「パス内 2 フェーズ」と決まっている（ヘッダのコメント）。描画パスの先頭で全文字列について `EnsureText` を呼び（焼成と成長はここだけで起きる）、その後に `Find` / `Glyphs` で計測してクアッドを組む。クアッドは毎フレーム作り直すので、成長で UV が変わっても自然に追従する。

### 5.3 `void SdfFontAtlas::EnsureText(const char* utf8, int& budget)`

- 入力: 文字列と、このフレームに焼いてよい字数 `budget`。
- 処理: 未登録の文字（0x20 未満は除く）を先頭から `Bake` する。実際に SDF を焼いた字だけ `budget` を 1 減らす（フォントに無い文字の代用登録は数えない）。`budget` が 0 以下になったら残りを次のフレームへ送る。
- 出力: `budget` を書き換える。まだ焼いていない文字は `Find` が `nullptr` を返し、その文字は描かれない。
- 字数で区切るので、結果は経過時間に依らない（ヘッダのコメント）。SDF の焼成は漢字 1 字で数 ms かかる。

`Find` は、未焼成なら `nullptr`、フォントに無い・BMP 外・満杯なら `'?'` のグリフ、それ以外は焼いたグリフを返す。

### 5.4 `GlyphScale`

`FontAtlas::GlyphScale(fontScale) = kUILineH * fontScale / baseLineHPx_`、`SdfFontAtlas::GlyphScale(fontScale) = 10 * fontScale / lineHPx_`。
どちらも `fontScale = 1` で行高 10 px になる係数で、ベイク px の計測値に掛けて最終 px にする。

### 5.5 呼び出し元

`FontAtlas` / `SdfFontAtlas` を使うのは `UIRenderer.cpp`、`UIFontLibrary.cpp`、`VfxRenderer.cpp`、`UIFontMetricsCook.cpp`（Grep で確認）。
`ListProjectFontFiles` は `FontAtlas::Init` のほか、`UITextMetrics.cpp`、`UIFontMetricsCook.cpp`、`ProjectSettingsWindow.cpp` が呼ぶ。

## 6. 処理の流れ

```mermaid
flowchart TD
    A["EnsureText(utf8)"] --> B["Utf8Next で 1 文字"]
    B --> C{"0 (終端)?"}
    C -->|"はい"| Z["戻る"]
    C -->|"いいえ"| D{"焼成済み?"}
    D -->|"はい"| B
    D -->|"いいえ"| E["BakeInto(cp)<br>stbtt_MakeGlyphBitmap"]
    E --> F{"packer_.Alloc 成功?"}
    F -->|"はい"| G["pixels_ へ書き<br>UploadRegion"]
    G --> B
    F -->|"いいえ"| H["Grow<br>寸法を 2 倍"]
    H --> I{"kAtlasMax 以内?"}
    I -->|"はい"| J["焼いた cp を昇順に並べ<br>全部焼き直す, version_ += 1"]
    J --> E
    I -->|"いいえ"| K["WARN<br>以後 '?' で描く"]
    K --> B
```

## 7. アルゴリズム解説

### 7.1 UTF-8 の解読（`fontgeom::Utf8Next`）

先頭バイトの上位ビットから長さ（1〜4）を決め、継続バイトの下位 6 bit をつなぐ。
不正な列（孤立した継続バイト、途中で切れた列）は 1 バイトだけ進めて `kReplacementChar`（U+FFFD）を返す。過長エンコード、サロゲート（U+D800〜U+DFFF）、U+10FFFF 超も置換する。
1 バイトだけ進めるのは、`SetUIText` が 255 バイトで切り詰めた文字列の末尾が途中で切れていても安全に読むため（コメント）。

### 7.2 棚（シェルフ）パッキング

左から右へ詰め、横にはみ出したら次の棚へ移る（`cursorY += rowH + 1`）。グリフ同士の間は 1 px 空ける。
縦にはみ出したら満杯（`false`）。1 グリフがアトラスより大きいときも `false`。1 回の配置は O(1)。

### 7.3 成長の 2 方式

| 型 | 成長のしかた | 理由 |
|---|---|---|
| `FontAtlas` | 寸法を 2 倍にし、焼いたコードポイントを昇順に並べて全部焼き直す | 2 倍にすれば旧総面積は新アトラスの 1/4 未満なので必ず入る（コメント）。昇順にするので配置が実行ごとに揃う |
| `SdfFontAtlas` | 寸法を 2 倍にし、CPU ミラーを左上へそのまま写す。棚の画素座標は変えない | SDF の焼き直しは高いので焼き直さない（コメント）。UV は `Size()` で割って求めるので、`Version()` の変化で作り直す |

### 7.4 SDF の焼成

`stbtt_GetGlyphSDF(info, scale, glyph, kSpreadPx, kOnEdge, kOnEdge / kSpreadPx, ...)` で R8 の距離場を得る。
縁の値が 128、縁から 1 px 離れるごとに 128/6 ずつ変わり、6 px で 0 または 255 に飽和する。
シェーダ（`ui_sdf.hlsl`）は縁をスクリーン空間の微分で滑らかにするので、画面上でどれだけ拡大縮小しても縁がにじまない（ヘッダのコメント）。

## 8. 前提と落とし穴

- **フォントの選択規則は 1 本。** `ListProjectFontFiles` を通さずにフォントを選ぶと、「絵のフォント」と sim が読む「計測表のフォント」が黙ってずれる（M75d、コメント）。
- **`SdfFontAtlas` はフォントのバイト列を持たない。** 呼び出し側（`FontFace` / `FontAtlas::TtfData`）のバイト列が、このクラスより長く生きること。
- **`FontAtlas::TtfData` の寿命は `Shutdown` / 再 `Init` まで。**
- **メインスレッド専用**（`SdfFontAtlas.h` のコメント）。
- 焼成と成長は `EnsureText` の中だけで起きる。計測（`Find`）の途中で成長させない。
- `SdfFontAtlas` の焼けていない文字はそのフレームでは描かれない。予算が小さいと長い文章が数フレームかけて現れる。

## 9. テスト

このフォルダに SelfTest は無い。`FontGeometry.h` の純関数は `src/Engine/Engine/UI/FontSelfTest.cpp`（スイート `font`、Fast）がヘッドレスで検証する（`FontGeometry.h` のコメントと `SelfTestSuites.cpp` で確認）。検査項目は [Engine/UI](../../Engine/UI/README.md) を参照。

## 10. 関連

- [Engine/UI](../../Engine/UI/README.md) — `UIRenderer`、フォント計測表
- [Engine/Vfx](../../Engine/Vfx/README.md) — TextMesh
- [Renderer/Texture](../Texture/README.md) — `stb_truetype` の実装を置く `StbImpl.cpp`
- [Renderer/ImGui](../ImGui/README.md) — エディタのフォント
