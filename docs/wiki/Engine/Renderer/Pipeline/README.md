# Renderer/Pipeline — レンダーパイプライン (Forward / Deferred)

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Renderer/Pipeline/`](../../../../../src/Engine/Renderer/Pipeline/) |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6.1（Scope）、§6.6〜§6.8、§6.14、[ADR-007](../../../../adr/ADR-007-dual-render-path.md)、[ADR-029](../../../../adr/ADR-029-render-optimization.md)、[ADR-038](../../../../adr/ADR-038-culling.md)、[ADR-042](../../../../adr/ADR-042-shading-models-and-clustered-forward.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

1 Frame の「主描画」を組み立てる。次を受け持つ。

- 描画経路の差し替え口 `IRenderPath` と、その 2 実装 `ForwardPath` / `DeferredPath`
- 経路へ渡す入力の型（`RenderItem`、`RenderQueue`、`RenderView`、`SceneLightData`、`GpuLight`）と、C++ と HLSL で共有する定数
- 描画順の決定的なソート `RenderQueue::Sort`
- 視錐台カリングとカスケード分割の純関数（`FrustumCull.h`）
- ピクセルパーフェクト 2D の倍率計算（`PixelPerfect2D.h`）
- 描画提出の CPU ベンチマーク（`PerfDrawBenchmark`）

次は受け持たない。

- 描画物の収集、ライトの収集、影・IBL・フロクセルの準備、ポストエフェクトの順序 → `RenderSystem`（[Engine/Engine/Rendering](../../Engine/Rendering/README.md)）
- 個々の描画パスの実体（影、スカイ、SSR、HZB、地形、水面など）→ [Renderer/Passes](../Passes/README.md)
- デバイス、シェーダの読み込み、テクスチャ、メッシュ → [Device](../Device/README.md)、[Shader](../Shader/README.md)、[Texture](../Texture/README.md)、[Mesh](../Mesh/README.md)
- ポストエフェクト（トーンマップ、DoF、TAA の呼び出しなど）→ [PostFx](../PostFx/README.md)
- レイトレーシング（RT GI / 影 / 反射）→ [RayTracing](../RayTracing/README.md)
- HLSL の中身の解説 → [Shaders](../../../Shaders/README.md)

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`RenderPath.h`](../../../../../src/Engine/Renderer/Pipeline/RenderPath.h) | 経路の抽象 `IRenderPath`。`Render` と計測用の問い合わせ口 |
| [`DeferredPath.h`](../../../../../src/Engine/Renderer/Pipeline/DeferredPath.h) / [`.cpp`](../../../../../src/Engine/Renderer/Pipeline/DeferredPath.cpp) | Deferred 経路。GBuffer 5 本、SSAO、光パス、透明後段。詳細は [DeferredPath.md](DeferredPath.md) |
| [`ForwardPath.h`](../../../../../src/Engine/Renderer/Pipeline/ForwardPath.h) / [`.cpp`](../../../../../src/Engine/Renderer/Pipeline/ForwardPath.cpp) | Forward 経路。不透明 → 地形 → 空 → 水面 → 透明の 1 パス描画。詳細は [ForwardPath.md](ForwardPath.md) |
| [`RenderTypes.h`](../../../../../src/Engine/Renderer/Pipeline/RenderTypes.h) | 経路の入力型と共有定数、フロクセル・音響・粒子ライトの純関数。詳細は [RenderTypes.md](RenderTypes.md) |
| [`RenderQueue.cpp`](../../../../../src/Engine/Renderer/Pipeline/RenderQueue.cpp) | `RenderQueue::Sort` の実装 |
| [`FrustumCull.h`](../../../../../src/Engine/Renderer/Pipeline/FrustumCull.h) | 視錐台 6 平面、AABB 判定、CSM の分割 `ComputeCascadeSplits` |
| [`PixelPerfect2D.h`](../../../../../src/Engine/Renderer/Pipeline/PixelPerfect2D.h) / [`.cpp`](../../../../../src/Engine/Renderer/Pipeline/PixelPerfect2D.cpp) | `pixelperfect2d::Compute`（整数倍率、低解像度 RT の寸法、`orthoSize`） |
| [`PerfDrawBenchmark.h`](../../../../../src/Engine/Renderer/Pipeline/PerfDrawBenchmark.h) / [`.cpp`](../../../../../src/Engine/Renderer/Pipeline/PerfDrawBenchmark.cpp) | `RunDrawSubmissionBenchmark`。WARP で 1000 回の描画提出にかかる CPU 時間 |
| [`RenderSelfTest.h`](../../../../../src/Engine/Renderer/Pipeline/RenderSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Pipeline/RenderSelfTest.cpp) | 描画数式の CPU ミラーの回帰テスト |
| [`PixelPerfect2DSelfTest.h`](../../../../../src/Engine/Renderer/Pipeline/PixelPerfect2DSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Pipeline/PixelPerfect2DSelfTest.cpp) | `pixelperfect2d::Compute` の回帰テスト |

分割ページ:

| ページ | 内容 |
|---|---|
| [DeferredPath.md](DeferredPath.md) | Deferred の段の順序、GBuffer のレイアウト、各段の入力・出力・シェーダ・定数バッファ |
| [ForwardPath.md](ForwardPath.md) | Forward の描画順、`DrawUnit` の計画と描画、固定バインド |
| [RenderTypes.md](RenderTypes.md) | `RenderItem` / `RenderView` / `GpuLight` などの型、C++ と HLSL の共有定数の対応表 |

## 3. 全体図

`RenderSystem`（Engine 層）が描画物を集めて `RenderQueue` と `RenderView` を作り、`IRenderPath::Render` を 1 Frame に 1 回呼ぶ。

```mermaid
classDiagram
    class IRenderPath {
        Name()
        Init()
        Render(device, view, queue, lights, resources, shaders)
        WritesVelocity()
        VelocitySRV()
        AppliesFroxel()
        HzbGpuMs()
        SsrGpuMs()
        GbufferGpuMs()
        OcclusionGpuMs()
    }
    class ForwardPath {
        skybox_ : SkyboxPass
        terrain_ : TerrainPass
        water_ : WaterPass
        occlusion_ : OcclusionCuller
    }
    class DeferredPath {
        gbAlbedo_ gbNormal_ gbPosition_
        gbMaterial_ gbVelocity_
        hzb_ : HzbPass
        ssr_ : SsrPass
        occlusion_ : OcclusionCuller
    }
    class RenderQueue {
        opaque : RenderItem の配列
        transparent : RenderItem の配列
        Sort()
    }
    class RenderView {
        view proj cameraPos
        rtv dsv width height
        shadowSRV iblIrradiance froxelSRV
    }
    IRenderPath <|-- ForwardPath
    IRenderPath <|-- DeferredPath
    IRenderPath ..> RenderQueue : 読む
    IRenderPath ..> RenderView : 読む
```

## 4. 主要な型

### `IRenderPath`

経路の抽象。Engine 層はこのインターフェースだけに依存する（`RenderPath.h` の冒頭コメント）。経路は「ソート済みキューを受け取って提出するだけ」で、収集は `RenderSystem` の仕事とされている。

| 関数 | 既定値 | 意味 |
|---|---|---|
| `Render` | 純粋仮想 | `view.rtv` / `view.dsv` へクリア込みで描く。`queue` はソート済みであること |
| `WritesVelocity` | `false` | 画面速度を書くか。`Render` の**前**に知る必要がある。TAA を有効にする（＝カメラジッタを載せる）かの判定に使うため。Deferred だけ `true` |
| `VelocitySRV` | `nullptr` | 直近の `Render` が書いた画面速度の SRV |
| `AppliesFroxel` | `false` | フロクセルの積分結果を合成するか。Deferred（光パス t15）も Forward（t7）も `true` |
| `HzbGpuMs` / `SsrGpuMs` / `GbufferGpuMs` / `ForwardOpaqueGpuMs` / `GbufferCpuMs` / `OcclusionGpuMs` | `0` | ProfilerWindow 用の計測口。絵にもシミュレーションにも影響しない |
| `OcclusionDebugBoxes` | 空 | GPU オクルージョンが隠れていると判定した物の AABB（デバッグ表示が有効なときだけ集める） |

`AppliesFroxel` に `true` を返す経路では、`RenderSystem` がゴッドレイを自動で降ろす（フォグの三重計上の解消）。`ForwardPath.h` には「合成を外すなら `false` に戻すこと。`true` のまま合成が無いと霧が減るだけになる」という★コメントがある。

### `RenderQueue`

| メンバー | 型 | 意味 |
|---|---|---|
| `opaque` | `std::vector<RenderItem>` | 不透明物 |
| `transparent` | `std::vector<RenderItem>` | 半透明物 |

`RenderItem` と `RenderView` のメンバーは [RenderTypes.md](RenderTypes.md) にまとめた。

## 5. 主要な関数

### `void RenderQueue::Sort()`

- 入力: `opaque` と `transparent`。
- 処理: `std::sort` で 2 本を並べ替える。キーは次のとおり。

| キュー | 比較の順 |
|---|---|
| `opaque` | `material.value` 昇順 → `mesh.value` 昇順 → `lod` 昇順 → `viewZ` 昇順（近い順）→ `EntityID`（index → generation） |
| `transparent` | `viewZ` 降順（遠い順）→ `material.value` → `mesh.value` → `EntityID` |

- 出力: 並べ替えた 2 本（その場で書き換える）。
- 呼び出し元: `RenderSystem::Render`（`path.Render` の直前）、`RenderSystem::RenderCascadeShadows`（カスケードごとのキュー）。

`viewZ` が NaN の項目は、`ViewZLess` / `ViewZGreater` が有限値の後ろへ隔離する。最後のキーに `EntityID` を使うことで、ポインタや収集順に依存しない全順序になる（`RenderTypes.h` のコメント「spec 11.2 規則 7: 明示キー + タイブレーク。ポインタ比較は禁止」）。`opaque` で `lod` を `mesh` の次に置くのは、同じメッシュの同じ LOD 段を連続させてインスタンシングの run にするためである。

### `void ComputeCascadeSplits(float nearZ, float farZ, int count, float lambda, float* out)`

CSM のカスケードの far 境界（ビュー深度）を返す純関数。式は practical split で、λ = 0.5 が対数と線形の折衷になる。

```
s_i = λ · n · (f/n)^(i/N) + (1 − λ) · (n + (f − n) · i/N)     i = 1..N
```

`nearZ <= 1e-3` は `1e-3` に、`farZ <= nearZ` は `nearZ + 1e-3` に丸める（M93c の防波堤）。呼び出し元は `RenderSystem.cpp` の `ComputeCascadeVPs` で、`farZ` を `kShadowMaxDist = 60.0f` [m] で頭打ちにしてから `lambda = 0.5f` で呼ぶ。カスケードの行列の作り方は [Passes/影.md](../Passes/影.md) に書いた。

### 視錐台カリング（`FrustumCull.h`）

| 関数 | 入力 → 出力 |
|---|---|
| `BuildFrustum(m)` | ビュー射影行列から 6 平面を抽出する（Gribb-Hartmann、行ベクトル規約）。正規化しない（内外は符号だけで決まる） |
| `AabbInFrustum(f, m, lmin, lmax, worldPaddingM)` | ローカル AABB をワールド行列で変換した箱の p-vertex 保守判定。完全に外側のときだけ `false`。`worldPaddingM` はサーフェスマテリアルの頂点変位用の余白 [m] |
| `RenderableInFrustum` | スキン付きは全姿勢を包む保守的 AABB を受ける。箱を持てない物は `alwaysVisible = true` で常に可視 |
| `WorldAabbInFrustum` / `WorldAabbInFrustumNoNear` | ワールド AABB の判定。`NoNear` は近平面（`planes[4]`）を除く 5 面。CSM のキャスター用 |
| `CascadeCasterMask` | キャスター 1 件が入るカスケードの集合（bit c = カスケード c） |

この判定は描画専用で、`RenderQueue` はシミュレーション状態ではないため、カリングの有無で決定性は変わらない（`FrustumCull.h` 冒頭のコメント）。

### `pixelperfect2d::Result pixelperfect2d::Compute(int32_t screenW, int32_t screenH, const Settings& settings)`

- 入力: 画面の寸法と `Settings`（`assetsPPU = 100`、`refResolutionX = 320`、`refResolutionY = 180`、`upscaleRT = true` が既定）。
- 処理: `zoom = max(1, min(H / refY, W / refX))`。`upscale` のときは画面を覆う最小の偶数サイズの RT を取り、`orthoSize = rtH / 2 / PPU`。それ以外は画面解像度で `orthoSize = H / 2 / (zoom * PPU)`。
- 出力: `Result`（`zoom`、`upscale`、`rtW` / `rtH`、`orthoSize`、`viewOrthoSize`）。
- 呼び出し元: `RenderSystem::Render` の冒頭（`PlanPixelPerfect` 経由）。低解像度 RT へ描いたあと、`PixelPerfectBlitPass::Blit` が整数倍で画面へ貼る。

### `double RunDrawSubmissionBenchmark(int warmups, int samples)`

WARP デバイスで実際の D3D11 描画 1000 回の提出にかかる CPU 時間を測る。準備に失敗したら `-1` を返す。呼び出し元は `src/Engine/Engine/App/PerfBenchmark.cpp`。

## 6. 処理の流れ

### 1 Frame の全体（`RenderSystem::Render` の呼び出し順）

下図は `RenderSystem::Render` 本体の呼び出し順をそのまま並べたものである。経路の中身は [DeferredPath.md](DeferredPath.md) と [ForwardPath.md](ForwardPath.md) に分けた。

```mermaid
flowchart TD
    A0["PlanPixelPerfect<br>（エディタ視界以外）"] --> A1["BeginView / ResolveCamera"]
    A1 --> A2["ResolveFxStack"]
    A2 --> A3["DecideTaaAndFroxel<br>（path.WritesVelocity / AppliesFroxel を読む）"]
    A3 --> A4["CollectLights"]
    A4 --> A5["UpdateDisturbanceField<br>UpdateDisturbanceVolumes"]
    A5 --> A6["CollectDrawables"]
    A6 --> A7["RenderCascadeShadows<br>（ShadowPass）"]
    A7 --> A8["AllocateShadowAtlas<br>（ShadowAtlas）"]
    A8 --> A9["PrepareEnvironment<br>（EnvMapBaker：IBL）"]
    A9 --> A10["UpdateRtScene"]
    A10 --> A11["UpdateFroxel<br>（FroxelPass）"]
    A11 --> A12["UpdateAcousticVolume"]
    A12 --> A13["queue_.Sort()"]
    A13 --> A14["path.Render<br>（Forward または Deferred）"]
    A14 --> A15["DrawParticlesAndVfx<br>（Sprite2D → VFX → パーティクル）"]
    A15 --> A16["ResolvePost<br>（GroupMask → PostProcess、TAA を含む）"]
    A16 --> A17["DrawDebugOverlay<br>（NavFill / EditorLine）"]
    A17 --> A18["PixelPerfectBlit<br>（低解像度 RT のときだけ）"]
```

`RenderSystem::Render` のコメントには「★後の段は前の段が view / lights に書いた値を読む」とある。影・アトラス・IBL・フロクセルの SRV は、経路の `Render` より前に `RenderView` へ詰められる。経路は `RenderView` を読むだけで、これらのパスを自分では呼ばない。

### 経路が 1 Frame に使う SRV スロット

両経路の後段は `forward_lit.hlsl` を共有するので、t1〜t9 の並びが共通になっている。

| スロット | Forward / Deferred 透明後段（`forward_lit`） | Deferred 光パス（`deferred_light`） |
|---|---|---|
| t0 | マテリアルの albedo | GBuffer albedo |
| t1 | CSM（`view.shadowSRV`） | GBuffer 法線 |
| t2 | マテリアルの法線マップ（`kForwardNormalSlot`） | GBuffer ワールド座標 |
| t3〜t5 | IBL irradiance / prefiltered / BRDF LUT | t3 = GBuffer material、t4 = CSM、t5 = irradiance |
| t6 | 局所ライトのシャドウアトラス | IBL prefiltered |
| t7 | フロクセル積分結果（`froxel::kForwardSrvSlot`） | BRDF LUT |
| t8 | 音響の残光（`acoustic::kGlowForwardSrvSlot`） | SSAO |
| t9 | 見通しビット（`acoustic::kFrontForwardSrvSlot`） | RT GI |
| t10〜t16 | — | RT 影、RT 反射、アトラス、残光（t13）、プローブ（t14）、フロクセル（t15）、見通しビット（t16） |

スロット番号は `static_assert` で `froxel::kSrvSlot == 15`、`froxel::kForwardSrvSlot == 7` などと固定されている。

## 7. アルゴリズム解説

### 二本立ての経路（ADR-007）

Forward と Deferred を同じ `IRenderPath` の背後に置き、実行時に切り替える。ライティング関数を `common.hlsli` に置いて両経路から呼ぶことで、切り替えても見た目が一致する（ADR-007、engine_spec.md §6.1）。Deferred の半透明は `forward_lit` で後段描画するので、2 経路のライティングがずれない。

採用しなかった案は ADR-007 のトレードオフ欄に書かれている。パスごとの状態とシェーダの管理が二重になるので、共有は CB のレイアウトと `common.hlsli` に限定している。

### クラスタードライティング

ADR-042 の段階 2（`StructuredBuffer<Light>` 上限 256、16x9x24 のクラスタ、Compute でのカリング）は**設計のみで未実装**である（ADR-042 冒頭の状態欄）。現在の実装では、全画素が `cbuffer` の `lights[kMaxLights]`（`kMaxLights = 16`）を全数ループする。`src/Engine/Renderer/` と `assets/shaders/` に `cluster` を含む実装は無い。

## 8. 前提と落とし穴

- **決定性。** 描画はシミュレーションの状態を変えない。ADR-007 は「M6 のリプレイハッシュが Deferred でも PASS」を回帰の証拠としている。`RenderQueue::Sort` の最終キーは `EntityID` で、ポインタ比較を使わない。
- **時間の単位。** サーフェスシェーダの `gTime` は `viewFrameIndex * (1/60)` で作る（`ForwardPath::Render`、`DeferredPath::RenderSurfaceForward`、`ShadowPass::Render`）。これは描画通番であり Tick 数ではない。
- **呼ぶ順 = 命令を積む順。** `DeferredPath::Render` には「★呼ぶ順 = D3D へ命令を積む順。後の段は前の段が張った RTV / サンプラ / SRV を前提にしている所があるので入れ替えない」とある。
- **SRV の剥がし忘れ。** 両経路とも最後に t1〜t8 を null にする。t7（フロクセル）を残すと、次の Frame の積分パスが同じテクスチャを UAV に取った瞬間に D3D が片方を黙って外す。
- **`IRenderPath` の口は `Render` の前に読まれる。** `WritesVelocity` と `AppliesFroxel` は `RenderSystem::DecideTaaAndFroxel` が読む。実装と返り値を食い違わせると、TAA なしでジッタだけ載る（画面が半ピクセル揺れる）、または霧が減る。
- **Debug / Release。** 本モジュールに `_DEBUG` で分岐する描画状態は無い（Grep で確認）。

## 9. テスト

| テスト | 固定している性質 |
|---|---|
| `RunRenderSelfTest`（[`RenderSelfTest.cpp`](../../../../../src/Engine/Renderer/Pipeline/RenderSelfTest.cpp)） | 次の関数群 |
| `TestCascadeSplits` | `ComputeCascadeSplits` の境界 |
| `TestFrustumCulling` / `TestFrustumCorners` | 視錐台の内外判定と 8 隅 |
| `TestInstanceRuns` | インスタンス run の検出 |
| `TestRenderQueueOrder` | `RenderQueue::Sort` の順序 |
| `TestEmissiveEncoding` | `EncodeEmissive` / `DecodeEmissive` の往復と飽和 |
| `TestCameraJitter` / `TestVelocityUv` / `TestPrevRenderWorldStore` / `TestTaaResolve` | ジッタ列、画面速度、前 Frame の world の保存、TAA の解決式 |
| `TestFroxelGrid` / `TestFroxelScattering` / `TestFroxelIntegration` / `TestFroxelComposite` / `TestFroxelSurfaces` | フロクセルの幾何、位相関数の正規化、積分、合成 |
| `TestHeightFogInscatter`、`TestSunScreenPos`、`TestLutStripUv`、`TestAutoExposureBins`、`TestSignedCoC`、`TestLinearizeDepth`、`TestReprojectUv`、`TestMotionBlurVelocity`、`TestPostFxMerge` | ポストエフェクトとフォグの CPU ミラー |
| `RunPixelPerfect2DSelfTest`（[`PixelPerfect2DSelfTest.cpp`](../../../../../src/Engine/Renderer/Pipeline/PixelPerfect2DSelfTest.cpp)） | 画面 × 基準解像度の表（960x540 → zoom 3 など）と、RT が画面を覆う最小の偶数であることの総当たり |

経路そのものの画素検査は、別フォルダのテスト（`src/Engine/Renderer/Shader/SurfaceDeferredSelfTest.cpp`、`SurfaceMaterialSelfTest.cpp`）と、[Passes](../Passes/README.md) の `OcclusionSelfTest`・`WaterSurfaceSelfTest` が WARP で `ForwardPath::Render` / `DeferredPath::Render` を実際に呼んで行う。

## 10. 関連

- [engine_spec.md](../../../../../engine_spec.md) §6.1、§6.6（デカール）、§6.7（HZB）、§6.8（SSR）、§6.14（描画の軽量化）
- [ADR-007](../../../../adr/ADR-007-dual-render-path.md)、[ADR-029](../../../../adr/ADR-029-render-optimization.md)、[ADR-038](../../../../adr/ADR-038-culling.md)、[ADR-042](../../../../adr/ADR-042-shading-models-and-clustered-forward.md)
- [Renderer/Passes](../Passes/README.md)、[Engine/Engine/Rendering](../../Engine/Rendering/README.md)
- [Device](../Device/README.md)、[Shader](../Shader/README.md)、[Texture](../Texture/README.md)、[Mesh](../Mesh/README.md)、[PostFx](../PostFx/README.md)、[RayTracing](../RayTracing/README.md)、[Shaders](../../../Shaders/README.md)
