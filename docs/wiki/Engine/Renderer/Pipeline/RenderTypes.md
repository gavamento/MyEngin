# RenderTypes — 経路の入力型と C++ / HLSL の共有定数

| 項目 | 内容 |
|---|---|
| 対象ソース | [`RenderTypes.h`](../../../../../src/Engine/Renderer/Pipeline/RenderTypes.h)（1,238 行） |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6.1、§6.6、§6.10、AGENTS.md §4.3（C++ と HLSL の共有定数） |
| 確認したコミット | `2863e97` |

[README](README.md) に戻る。

## 1. 役割

`RenderSystem` から経路へ渡すデータの型と、C++ と HLSL が同じ値・同じレイアウトを持たなければならない定数・構造体を集めたヘッダ。GPU を起こさずに検査できる描画数式の CPU ミラー（フロクセル、反射プローブ、発光の符号化など）も置いてある。

## 2. 全体図

```mermaid
flowchart LR
    RS["RenderSystem<br>（Engine 層）"] -->|"詰める"| RQ["RenderQueue<br>RenderItem の配列"]
    RS -->|"詰める"| RV["RenderView<br>カメラ、RT、SRV、設定"]
    RS -->|"詰める"| SL["SceneLightData<br>GpuLight x 16"]
    RQ --> P["IRenderPath::Render"]
    RV --> P
    SL --> P
    P -->|"FillShadowTilesCB<br>MakeFroxelForwardCB<br>MakeAcousticCB"| CB["定数バッファ<br>PerFrameCB / LightPassCB"]
    CB --> H["HLSL<br>common.hlsli ほか"]
```

## 3. 主要な型

### `RenderItem`

描画物 1 個。`RenderSystem::CollectDrawables` が作る。

| 名前 | 型 | 意味 |
|---|---|---|
| `mesh` / `material` | `AssetID` | 描くメッシュとマテリアル |
| `entity` | `EntityID` | ソートの最終キー（決定的なタイブレーク） |
| `world` | `XMFLOAT4X4` | ワールド行列（未転置、行ベクトル規約） |
| `viewZ` | `float` | カメラ空間の深度。`RenderQueue::Sort` が使う |
| `bones` / `boneCount` | `const XMFLOAT4X4*` / `int32_t` | 非 null = スキンメッシュ。指す先は `RenderSystem` のフレームアリーナ（転置済み、描画完了まで有効） |
| `prevWorld` | `XMFLOAT4X4` | 前 Frame に**実際に描いた** world。履歴なしは `world` と同値（速度 0） |
| `rtReceiver` | `float` | 1 = RT の反射 / GI / 影を受ける。GBuffer RT3 の a にそのまま書く |
| `worldAabbMin` / `worldAabbMax` / `hasWorldAabb` | `XMFLOAT3` / `uint8_t` | GPU オクルージョン用のワールド AABB。`hasWorldAabb = 0` は判定せず常に描く |
| `lod` | `uint8_t` | メッシュ LOD の段。描く範囲は `Mesh::LodRange(lod)` |

### `RenderView`

1 回の描画のカメラ・出力先・外部パスの結果・設定をまとめた構造体。メンバーが多いので群ごとに示す（すべて `RenderTypes.h` で確認）。

| 群 | 主なメンバー |
|---|---|
| カメラ | `view`、`proj`、`projNoJitter`、`cameraPos`、`nearZ`、`farZ`、`jitterPixels`、`jitterNdc`、`prevViewProj`、`prevViewProjValid`、`viewKey`、`viewFrameIndex` |
| 出力先 | `rtv`、`dsv`、`dsvReadOnly`、`depthSRV`、`width`、`height`、`clearColor`（既定 `{0.08, 0.09, 0.11, 1}`）、`distortionRTV` |
| CSM | `lightViewProj[3]`（転置済み）、`cascadeSplits[3]`、`cascadeCount`、`shadowSRV`、`shadowTexelSize` |
| 局所影 | `shadowAtlasSRV`、`shadowAtlasTexel`、`shadowTileCount`、`shadowTiles[kMaxShadowTiles]` |
| 空と IBL | `skyMode`（-1 / 0 / 1 / 2）、`skyCubemap`、`skyTop` / `skyHorizon` / `skyBottom`、星の設定、`iblIrradiance`、`iblPrefiltered`、`iblBrdfLut`、`iblSpecMips`、`probes` |
| フォグ | `fogMode`（-1 = 無効 / 0 linear / 1 exp / 2 exp2）、`fogColor`、`fogDensity`、`fogStart`、`fogEnd`、`fogHeightFalloff`、`fogBaseHeight`、`fogInscatterIntensity`、`fogInscatterPower`、`sunDirection`、`sunColor` |
| フロクセル | `froxelSRV`、`froxelNearZ`、`froxelFarZ`、`froxelSlices`、`froxelFieldOnly`、`disturbance`、`disturbanceVolumes` |
| 音響 | `acousticSRV`、`acousticFrontSRV`、`acousticGridMin`、`acousticInvSize`、`acousticIntensity`、`acousticWaves[kAcousticWaveSlots]`（32） |
| 画面効果 | `ssaoEnabled`、`ssaoRadius`、`ssaoIntensity`、`ssrEnabled`、`ssrMaxRoughness`（既定 0.6）、`ssrIntensity`、`taaEnabled`、`velocitySRV`、`velocityDebug`、`hzbDebug`、`hzbDebugMax` |
| RT | `rtPasses`、`rtScene`、`rtGiEnabled`、`rtShadowEnabled`、`rtReflEnabled`、`rtDebugMode`、`rtResolutionScale` など |
| 描画リスト | `terrain`、`decals`、`water` |
| カリング | `instancingEnabled`、`occlusionEnabled`、`occlusionStatsWait`、`occlusionBoxCollect`、`cullFrustum` |
| 表示モード | `debugViewMode`（0 = 通常 / 非 0 = Unlit / 2 = Wireframe） |

### `GpuLight` と `SceneLightData`

`GpuLight` は 64 バイト（`static_assert`）で、`common.hlsli` の `Light` と同じ並び。

| 名前 | 型 | 意味 |
|---|---|---|
| `position` / `range` | `XMFLOAT3` / `float` | 点・スポットの位置と減衰半径（既定 15） |
| `direction` / `intensity` | `XMFLOAT3` / `float` | 光の進行方向（正規化）と強さ |
| `color` / `type` | `XMFLOAT3` / `int32_t` | 色、0 = 平行光 / 1 = 点 / 2 = スポット |
| `cosInner` / `cosOuter` | `float` | スポットの内角と外角の cos |
| `shadowTile` / `shadowFaces` | `int32_t` | アトラスの先頭タイルと面数（0 = 影なし / 1 = スポット / 6 = 点光源） |

`SceneLightData` は `ambient`（既定 `{0.15, 0.16, 0.18}`）、`count`、`lights[kMaxLights]`。

### `ShadowTile` と `ShadowTileCB`

`ShadowTile` は描画側の生データ（`lightViewProj` は**非転置**、UV のスケールとオフセット、ピクセル矩形、`depthBias`）。`ShadowTileCB` は CB へ載せる形（`lightViewProj` 転置済み、`uvScaleBias`、`params.x` = NDC の定数深度バイアス）で 96 バイト。変換は `FillShadowTilesCB` 1 本に集めてある。★Deferred 光パス・Forward・Deferred 透明後段の 3 箇所が同じ変換を使い、転置を 1 箇所でも忘れると「その経路だけ影が明後日の方向に出る」。

### `PrevRenderWorldStore`

「前 Frame に実際に描いた world」を viewKey 別に記録する。`Begin(frameSerial, width, height)` は、描画通番がちょうど 1 つ違いで寸法が同じときだけ履歴を使える状態にする。`Lookup(e)` は世代と通番が合うときだけ行列を返し、`Record(e, m)` は `entity.index` をキーに書く。

★`RenderSystem.h` の Tick 頭のスナップショット（`PrevWorldStore`）では代用できない。実際に描かれるのは補間後の行列なので、Tick 頭の値を使うと速度が最大 1 Tick ぶん過大になる。決定的撮影では `interpAlpha == 1.0` になるので、この誤りは golden に現れない。だから検査は `TestPrevRenderWorldStore` 側にある（コメントより）。

### その他の型

| 型 | 役割 |
|---|---|
| `DecalRenderItem` / `DecalDrawList` | デカールの描画指示。`FillDecalTransform` が逆行列と投影方向・TBN を 1 箇所で作る。並びは `DecalDrawOrderLess`（`sortOrder` → `sortKey`） |
| `ReflectionProbeGpu` / `ReflectionProbeSet` | 反射プローブ 1 個（48 バイト）と、焼いた束の非所有ビュー |
| `FroxelForwardCB` | Forward 系 b0 の末尾に置くフロクセルのブロック。`viewZRow` は view 行列の第 3 列 |
| `AcousticCB` | 音響の残光と波面のブロック。3 つの C++ 構造体（`LightPassCB` と 2 つの `PerFrameCB`）が同じ型を埋め込む |
| `ParticleLightCB` | パーティクルのライティング用 CB（1264 バイト）。スロットは `particlelight` 名前空間 |
| `OcclusionDebugBox` | 隠れていると判定された AABB（デバッグ表示用） |

## 4. 主要な関数

| 関数 | 入力 → 出力 | 呼び出し元 |
|---|---|---|
| `SrgbToLinear(c)` | sRGB → リニア（float / XMFLOAT3 / XMFLOAT4） | 両経路の `PerObjectCB::baseColor` |
| `EncodeEmissive` / `DecodeEmissive` | 強度 ↔ `[0,1]`。`saturate(強度 / kEmissiveMaxIntensity)`。0 はちょうど 0 に落ちる | `TestEmissiveEncoding`（HLSL 側の `EncodeEmissive` の CPU ミラー） |
| `FroxelIsBound(view)` | `debugViewMode == 0 && froxelSRV && froxelSlices > 0 && froxelFarZ > 0` | Deferred 光パス・透明後段、Forward、Skybox、CPU パーティクル |
| `FroxelModeValue(view, bound)` | 0 / `kFroxelModeFull`（1）/ `kFroxelModeFieldOnly`（2） | `RenderLighting`、`MakeFroxelForwardCB` |
| `AcousticIsBound(view)` | `debugViewMode == 0 && acousticSRV && acousticIntensity > 0` | 両経路 |
| `ReflProbeWeight` / `ReflProbeDir` / `ReflProbeSelect` | プローブの重み（箱の外 0、ブレンド距離で 1）、ボックス投影、最も効くプローブ（同点は添字の小さい方） | `common.hlsli` の同名関数の CPU ミラー |

### フロクセルの幾何（`froxel` 名前空間）

フロクセルは視錐台に沿った 3D グリッドで、XY は画面タイル、Z は指数分布のスライスである。パスの実体は [Passes/ボリューム.md](../Passes/ボリューム.md)、ここに置いてあるのは幾何と数式の純関数で、`RenderSelfTest` が検査する。

| 関数 / 定数 | 式・値 |
|---|---|
| `kGridX` / `kGridY` / `kGridZ` | 160 / 90 / 64（960x540 に対して 6x6 画素タイル、921,600 セル、7.03 MB） |
| `kGroupSize` | 8（CS の XY スレッドグループ。Z は 1 スレッドが 1 列を手前から舐めるので割らない） |
| `SliceToViewDepth(s, N, n, f)` | `n · (f/n)^(s/N)`（手前を厚く割る） |
| `ViewDepthToSlice(d, N, n, f)` | `N · log(d/n) / log(f/n)` |
| `HenyeyGreenstein(cosθ, g)` | `(1 − g²) / (4π · (1 + g² − 2g·cosθ)^1.5)`。g は ±0.95 に丸める |
| `HeightDensityScale(y, base, k)` | `exp(−k · (y − base))` |
| `SliceJitter(i)` | 基数 2 の van der Corput、周期 `kJitterSequenceLength = 8`。`i = 0` は 0.5 |
| `SliceTransmittance(σ, d)` | `exp(−σ·d)`（Beer-Lambert） |
| `IntegratedSliceScatter(σ, d)` | `(1 − exp(−σ·d)) / σ`。σ → 0 で d（Hillaire 2015 の解析積分） |
| `IntegratedSampleW(s, N)` | `(s − 0.5) / N`。テクセル z は「スライス z の奥端まで」の積分を持つ |
| `TemporalBlend(cur, hist, fb, valid)` | `cur + (hist − cur) · min(fb, 0.95)`。履歴なしは厳密に `cur` |

`SliceJitter` を実時間ではなく viewKey 別の描画通番から引くのは、決定的撮影モードで同じ列を再現するためである。

## 5. C++ と HLSL で共有する定数・レイアウト

AGENTS.md §4.3 の「C++ と HLSL で共有する定数の値と対応するレイアウトを一致させる」の対象。多くは `tools\check_rules.ps1` の規則 9 が機械照合する（各定数のコメントより）。

| C++ | 値 | HLSL 側 | 照合 |
|---|---|---|---|
| `kMaxLights`（`RenderTypes.h`） | 16 | `MAX_LIGHTS`（`common.hlsli`）、`MYE_RT_MAX_LIGHTS`（`rt_common.hlsli`） | 規則 9 |
| `kMaxBones` | 128 | `MYE_MAX_BONES`（`forward_skinned.hlsl`、`deferred_gbuffer_skinned.hlsl`） | 規則 9 |
| `kEmissiveMaxIntensity` | 8 | `MYE_EMISSIVE_MAX`（`common.hlsli`） | 規則 9 |
| `kMaxShadowTiles` | 16 | `MYE_MAX_SHADOW_TILES`（`common.hlsli`） | 規則 9 |
| `kMaxReflectionProbes` | 8 | `MYE_MAX_REFLECTION_PROBES`（`common.hlsli`） | 規則 9 |
| `froxel::kGroupSize` | 8 | `MYE_FROXEL_GROUP`（`froxel_*.cs.hlsl`） | 規則 9 |
| `froxel::kSrvSlot` / `kForwardSrvSlot` | 15 / 7 | `deferred_light.hlsl` の `register(t15)`、`forward_lit` 系の t7 | `static_assert` |
| `acoustic::kGlowSrvSlot` / `kGlowForwardSrvSlot` | 13 / 8 | `MYE_ACOUSTIC_SRV_SLOT` / `MYE_ACOUSTIC_FWD_SRV_SLOT`（`acoustic_common.hlsli`） | 規則 9 |
| `acoustic::kFrontSrvSlot` / `kFrontForwardSrvSlot` | 16 / 9 | `MYE_ACOUSTIC_FRONT_SRV_SLOT` / `_FWD_` | 規則 9 |
| `ShadowPass::kCascades` | 3 | `SampleShadowCSM` の `vps[3]`（`common.hlsli`） | 規則 9 |

| C++ 構造体 | サイズ | HLSL 側 |
|---|---|---|
| `GpuLight` | 64 B | `common.hlsli` の `Light` |
| `ShadowTileCB` | 96 B | `common.hlsli` の `ShadowTile` |
| `ReflectionProbeGpu` | 48 B | `common.hlsli` の `ReflProbe` |
| `AcousticCB` | 48 + 16 + 16·2·32 B | float4 × 68 |
| `PerFrameCB`（`ForwardPath.cpp` と `DeferredPath.cpp` の 2 つ） | — | `forward_lit` 系の b0 |
| `LightPassCB`（`DeferredPath.cpp`） | — | `deferred_light.hlsl` の `LightPass` |
| `SsaoCB` / `SsaoBlurCB` / `VelocityCB` / `DecalCB` / `VelocityDebugCB` | — | `ssao.hlsl` / `ssao_blur.hlsl` / `deferred_gbuffer*.hlsl` の `VelocityParams`（b4）/ `decal_project.hlsl` / `debug_velocity.hlsl` |

構造体のレイアウトは `static_assert(sizeof(...))` で守られているもの（`GpuLight`、`ShadowTileCB`、`ReflectionProbeGpu`、`AcousticCB`、`ParticleLightCB`）と、コメントでの約束だけのもの（`PerFrameCB`、`LightPassCB` など）がある。後者は食い違ってもコンパイルが通る。

## 6. 前提と落とし穴

- **名前の衝突。** `acoustic` の定数を `kSrvSlot` / `kForwardSrvSlot` という名前にしないこと。`froxel` が同じヘッダに同名の定数を持ち、規則 9 は名前の正規表現で場所を特定するので、片方の値をもう片方の照合が拾う（★コメント、実際に踏んだと記録されている）。
- **張る本数と剥がす本数。** Deferred 光パスは t0〜t16 の 17 本、Forward 系は t1〜t9 の 9 本を張り、両経路の末尾は t1〜t8 の 8 本を剥がす。スロットを動かしたら両方の本数を揃える。
- **共有ブロックは型で 1 本にする。** `FroxelForwardCB` と `AcousticCB` は、C++ のミラーが複数あるので「片方だけ直す」を型で防いでいる。
- **反射プローブの箱は軸平行。** 回転は見ない（engine_spec.md §6.10 の制限）。

## 7. テスト

`RenderSelfTest.cpp` の `TestEmissiveEncoding`、`TestPrevRenderWorldStore`、`TestFroxelGrid`、`TestFroxelScattering`（位相関数を全立体角で数値積分して 1 になる）、`TestFroxelIntegration`、`TestFroxelComposite`、`TestFroxelSurfaces` がこのヘッダの純関数を固定する。反射プローブの CPU 関数は `ProbeBakerSelfTest`（Engine 層）が検査する。

## 8. 関連

- [README](README.md)、[DeferredPath.md](DeferredPath.md)、[ForwardPath.md](ForwardPath.md)
- [Passes/ボリューム.md](../Passes/ボリューム.md)、[Passes/影.md](../Passes/影.md)
- [Shaders](../../../Shaders/README.md)（`common.hlsli` の解説）
