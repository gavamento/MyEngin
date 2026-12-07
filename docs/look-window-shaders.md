# ルック窓の標準シェーダーと、自作シェーダーの規約 (M109)

ルック窓 (メニュー「ウィンドウ > ルック」) が使うシェーダーの一覧と、自作の `*.surface.hlsl` / `*.post.hlsl` をルックの上書きで使うときの規約。
設計の理由は [ADR-043](adr/ADR-043-look-window.md)、仕様は `engine_spec.md` 6.16。
Properties の 2D テクスチャの既定名は [project-shaders-tex2d-defaults.md](project-shaders-tex2d-defaults.md)、サーフェスの Deferred での制限は [surface-shaders-deferred-limits.md](surface-shaders-deferred-limits.md) を参照。

## 標準シェーダーの置き場所と扱い

- エンジンの `assets\shaders` 直下に `Std*.surface.hlsl` (表面 9 本) と `Std*.post.hlsl` (ポスト 12 本) がある。プロジェクトのシェーダールートはエンジン側を名前で引けるので、新規プロジェクトにも写さずに使える。
- ルック窓では読み取り専用。改造したいときはライブラリのカードの「複製して自作にする」を押す。プロジェクトの `assets\shaders\<名前>.surface.hlsl` (または `.post`) へ一意な名前で写り、選んでいた行のシェーダーが写しに替わる (Properties の値は保たれる)。
- 数値は Properties DSL のスライダー。表示名は英語 (DSL に翻訳の仕組みが無い)。シェーダーの名前と説明は日英で出る。
- 既存の見本 (`ToonFlat` / `MyTint` / `CrtScanline` / `SpriteFx` / `GrassField` / `WaterGerstner`) は変えていない。
- 各ファイルの先頭コメントに用途と注意を書いてある。

### 表面 (`*.surface.hlsl`)

全体 / タグ / グループへの上書きで使う。`_BaseColor` / `_MainTex` を持つものは元マテリアルから色・テクスチャを引き継ぐ。

| 短名 | 内容 | 主な Properties |
|---|---|---|
| StdToon | トゥーン (段数・影色・境界のぼかし・リム・スペキュラの段)。段は N・L と影で切り、主ライトの色・強さを掛けて環境光を足す (暗いシーンは暗いまま) | `_BaseColor` `_MainTex` `_ShadowColor` (影側で元の色に**掛ける**色味) `_Steps` `_Smooth` `_RimColor` `_RimPower` `_SpecSize` |
| StdRim | リム発光 (縁が光る。本体は通常の太陽光 + 影) | `_BaseColor` `_MainTex` `_RimColor` (HDR) `_RimPower` `_RimIntensity` |
| StdDissolve | ディゾルブ (ノイズで欠けていく + 縁の発光、clip)。欠けた部分も CSM の影は落ちる | `_BaseColor` `_MainTex` `_Amount` `_EdgeColor` (HDR) `_EdgeWidth` `_NoiseScale` |
| StdUvScroll | UV スクロール (+ 縞) | `_BaseColor` `_MainTex` `_Speed` (Vector) `_StripeStrength` `_StripeCount` |
| StdPulse | 発光の脈動 | `_BaseColor` `_MainTex` `_EmissionColor` (HDR) `_Frequency` `_MinIntensity` `_MaxIntensity` |
| StdWobble | 頂点の揺れ (変位。影・速度にも反映)。振幅に合わせて `boundsPadding` を窓が提案する | `_BaseColor` `_MainTex` `_Amplitude` `_Frequency` `_WaveLength` |
| StdTriplanar | トライプラナー (UV なしで 3 方向投影) | `_BaseColor` `_MainTex` `_Tiling` `_Sharpness` `_CheckerStrength` |
| StdMatcap | マットキャップ (テクスチャ無しでも手続きの既定 matcap で見える) | `_BaseColor` `_MainTex` `_MatcapTex` `_UseMatcapTex` `_Intensity` |
| StdHologram | ホログラム (半透明・走査線・フレネル・ちらつき)。ライブラリ既定で「半透明にする」が ON | `_Color` (HDR) `_ScanlineDensity` `_ScanlineSpeed` `_FresnelPower` `_Flicker` |

### ポスト (`*.post.hlsl`)

| 短名 | 既定の挿入点 | 主な Properties |
|---|---|---|
| StdPixelate | トーンマップ後 | `_PixelSize` |
| StdPosterize | トーンマップ後 | `_Levels` |
| StdDither | トーンマップ後 | `_Levels` `_Scale` (Bayer 8×8) |
| StdGrayscale | トーンマップ後 | `_Amount` `_Sepia` (0 = グレー、1 = セピア) |
| StdOutline | トーンマップ後 | `_Color` `_Thickness` `_DepthThreshold` (深度だけで線を引く。`gNearZ` / `gFarZ` / `gOrtho` で線形化) |
| StdSharpen | トーンマップ後 | `_Amount` |
| StdHalftone | トーンマップ後 | `_DotSize` `_Angle` `_Monochrome`。既定は白い紙に色版 + 黒版 (K) の 2 版 (暗さと色相が残る)。`_Monochrome` = 1 は輝度だけの黒版 1 枚 |
| StdKuwahara | トーンマップ後 | `_Radius` (油絵風) |
| StdLensDistortion | トーンマップ前 | `_Strength` `_Scale` |
| StdRadialBlur | トーンマップ前 | `_Center` (Vector) `_Strength` `_Samples` |
| StdHueShift | トーンマップ後 | `_Hue` `_Invert` |
| StdFilmGrain | トーンマップ後 | `_Intensity` `_Size` (`gTime` で毎フレーム変わる。決定的撮影では再現する) |

トーンマップ前 (BeforeTonemap) は HDR のリニア値、後 (AfterTonemap) は LDR を受け取る。

## 自作の表面シェーダーをルックの上書きで使う

窓の「+ 追加」の「自作」タブにプロジェクトの `*.surface.hlsl` が並ぶ。書き方の基本は既存の `ToonFlat.surface.hlsl` / `GrassField.surface.hlsl` と `MyEngineSurface.hlsli` のコメント (M79) のとおり。上書きで使うときに知っておくこと。

- **引き継ぎの名前**: 上書きのシェーダーが同名の Properties を持っていれば、元マテリアルの `baseColor` → `_BaseColor`、`texture` → `_MainTex`、`normalMap` → `_NormalMap` が入る。行の「元の色・テクスチャを使う」(既定 ON) を OFF にすると上書き側の値を使う。`_BaseColor` へ入る値は sRGB の `baseColor` をリニアにしたものを 1 回だけ変換した値 (Properties の Color は生値のまま CB に詰められるので、二重に変換されない)。
- **自作サーフェスの物は既定で除外**: 元のマテリアルがすでに `*.surface` の物 (草・水面など、頂点変位込みの専用シェーダー) には掛からない。掛けたいときは行の「自作シェーダーの物にもかける」を ON にする。除外数は窓に出る。
- **Deferred で効かないもの**: 上書きした物は GBuffer の外 (光パス後のフォワード段) で描かれるので、SSAO / SSR / デカール / RT の受光が掛からない。上書き中はシェーディングモデル (ADR-042) も効かない (自分のシェーダーが光の式を持つ)。
- **時間**: `gTime` は描画通番由来 (`viewFrameIndex / 60`)。編集中も進み、決定的撮影では再現する。シミュレーションには入らない。
- **頂点変位**: 変位するシェーダーは `boundsPadding` を変位量に合わせる (窓が提案する)。足りないと視錐台カリングで欠ける。変位は CSM の影と速度には反映されるが、局所ライトの影 (シャドウアトラス) には反映されない。
- 上書きのシェーダーがコンパイルに失敗すると、その物はマゼンタで描かれ、Console に ERROR が 1 回出る (窓の行に赤帯)。

## スキンメッシュで使う規約 (M109)

`*.surface` のマテリアルは、スキンメッシュ (`SkinnedMeshComponent`) でも使える。個別に `.mat.json` の `shader` を `*.surface` にしても、ルックの上書きでも同じ。

- エンジンがスキン版のエントリを生成し、作者の `VSMain` を呼ぶ前に static の `gWorld` へ `mul(skin, World)` を入れる。`skin` は 4 ボーンの重み付き和。作者のシェーダーは変えなくてよい。
- **`gWorld` を「物のワールド行列」として使うこと** (`mul(pos, gWorld)`)。`gMyeWorld` など予約名を直接読むとスキンが効かない。
- **`VSIn` に `BLENDINDICES` / `BLENDWEIGHT` を宣言しない** (エンジン予約)。宣言するとコンパイルエラー (文頭は「サーフェス規約: BLENDINDICES / BLENDWEIGHT はエンジン予約」)。
- ボーンパレットは予約 CB `MyEngineBones` (配列長 `MYE_MAX_BONES` = 128 = `kMaxBones`)。
- スキン版は、そのシェーダーを最初にスキンメッシュで使うときにコンパイルされる (スキンを使わないプロジェクトの起動は遅くならない)。失敗したらその物だけマゼンタ。
- 制限 (既存のスキンと同じ): 速度 (TAA / モーションブラー) の前フレームの位置は今のボーンパレットで計算する。局所ライトの影は変位を反映しない従来のスキン深度で描く。

## 自作のポストシェーダーを使う

エンジン共通の CB `MyEnginePostFrame` (b0) に M109 で値が増えた。既存の `*.post.hlsl` は書き換えなくてよい (末尾への追加)。

| オフセット | 名前 | 値 |
|---|---|---|
| 0 | `gScreenW` `gScreenH` `gInvScreenW` `gInvScreenH` | 従来どおり (画面サイズ) |
| 16 | `gTime` | `viewFrameIndex / 60` [秒] (描画通番由来。サーフェスと同じ時計) |
| 20 | `gFrameIndex` | `viewFrameIndex` (float) |
| 24 | `gNearZ` `gFarZ` | カメラの near / far (`gSceneDepth` の線形化用) |
| 32 | `gOrtho` | 1 = 正射影、0 = 透視 |
| 36 | (padding ×3) | |

- `ProjectPostCommon.hlsli` を include していれば宣言は済んでいる。C++ 側の `EnginePostCB` が正本。
- **物単位のポスト**: ポストの行に描画グループ (G1〜G8) を指定すると、そのグループの画素だけに効く。シェーダー側の対応は要らない (エンジンが効果を一時バッファへ描き、マスクで合成する)。マスクを広げる px (0〜8) は行の設定。半透明の物は対象外。
- 深度を読むポスト (`StdOutline` が見本) は `gSceneDepth` を `gNearZ` / `gFarZ` / `gOrtho` で線形化する。深度が無いビュー (`depthSRV` なし) では深度の値を当てにしない。

## 描画グループ

- `RenderGroupComponent` (Inspector の「描画グループ」、または窓の「選択中の物をグループ N に入れる / 外す」) で、物を 1〜8 のグループへ入れる。親に付ければ子のメッシュ全部に効く (自分と祖先の OR)。
- 見た目専用で、ハッシュ・リプレイには入らない (ゲームロジックの `TagComponent` とは別)。シーンには保存される。
- 表面の範囲は「全体 / タグ / グループ」。タグは読むだけ (窓はタグを付け外ししない)。
