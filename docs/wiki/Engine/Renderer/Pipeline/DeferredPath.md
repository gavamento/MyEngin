# DeferredPath — Deferred 経路

| 項目 | 内容 |
|---|---|
| 対象ソース | [`DeferredPath.h`](../../../../../src/Engine/Renderer/Pipeline/DeferredPath.h) / [`DeferredPath.cpp`](../../../../../src/Engine/Renderer/Pipeline/DeferredPath.cpp) |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6.1、§6.6、§6.7、§6.8、[ADR-007](../../../../adr/ADR-007-dual-render-path.md)、[ADR-042](../../../../adr/ADR-042-shading-models-and-clustered-forward.md) |
| 確認したコミット | `2863e97` |

[README](README.md) に戻る。

## 1. 役割

不透明物を GBuffer（5 枚の RT と共有深度）へ書き、全画面の光パスで照らし、その上に空・SSR・Forward 専用の不透明・水面・半透明を重ねる。画面速度（GBuffer RT4）を書けるのはこの経路だけなので、TAA・モーションブラー v2・RT の物体モーションは Deferred 限定である（`DeferredPath.h` のコメント）。

## 2. GBuffer のレイアウト

`DeferredPath::Render` の冒頭で、ビューの寸法に合わせて `RenderTexture::Resize` する（パス所有の RT だけ作り直す）。各チャンネルの意味は `deferred_gbuffer.hlsl` の `SV_Target` 宣言とコメントから写した。

| RT | メンバー | 形式 | R | G | B | A |
|---|---|---|---|---|---|---|
| RT0 | `gbAlbedo_` | `R8G8B8A8_UNORM` | albedo.r（リニア） | albedo.g | albedo.b | 1 = ジオメトリ有り（クリア値 0 = 背景） |
| RT1 | `gbNormal_` | `R10G10B10A2_UNORM` | ワールド法線 x * 0.5 + 0.5 | y | z | 1（デカールのブレンド係数として使われる、ADR-042） |
| RT2 | `gbPosition_` | `R16G16B16A16_FLOAT` | ワールド座標 x | y | z | `1 + シェーディングモデル番号`（`>= 0.5` = ジオメトリ有り） |
| RT3 | `gbMaterial_` | `R8G8B8A8_UNORM` | metallic | roughness | `EncodeEmissive(発光強度)` = 強度 / `kEmissiveMaxIntensity` | RT を受けるか（`RenderItem::rtReceiver`） |
| RT4 | `gbVelocity_` | `R16G16_FLOAT` | 画面速度 u（今の UV − 前の UV） | v | — | — |
| 深度 | `view.dsv` | 経路の外が所有 | 非線形のデバイス深度。1.0 = 最遠 | | | |

5 枚とも毎 Frame 0 でクリアする。RT4 のクリア値 0 は「背景 = 速度 0」を意味する。RT4 を `R16G16_FLOAT` にしたのは「UV 変位は ±1 に収まる小さな符号付き量なので足りる」から（`Render` のコメント）。

RT2 の w にシェーディングモデルを詰めた理由は ADR-042 にある。GBuffer を増やさずに済み、w を「ジオメトリ有り」として読む SSAO・デカール・RT 影フィルタの判定（`>= 0.5`）を壊さない。fp16 は小さい整数を正確に保持できる。

## 3. 全体図（1 Frame の段の順序）

`DeferredPath::Render` が上から呼ぶ順をそのまま並べた。番号はソースのコメント（`// 1.5)` など）に合わせてある。

```mermaid
flowchart TD
    R0["GBuffer 5 本を Resize"] --> G1["1) + 1.1) RenderGeometry<br>不透明 → GBuffer、地形"]
    G1 --> O1["occlusion_.PollStats / PublishStats<br>（occlusionEnabled のとき）"]
    O1 --> D1["1.2) RenderDecals<br>（Wireframe 以外）"]
    D1 --> S1["1.5) RenderSsao"]
    S1 --> H1["1.6) BuildHzb"]
    H1 --> T1["1.7) RenderRayTracing"]
    T1 --> L1["2) RenderLighting<br>deferred_light"]
    L1 --> K1["2.5) RenderSky"]
    K1 --> SR["2.6) RenderSsr"]
    SR --> SF["2.65) RenderSurfaceForward"]
    SF --> FO["2.66) RenderForwardOnlyOpaque"]
    FO --> W1["2.7) water_.Render"]
    W1 --> TR["3) RenderTransparent"]
    TR --> DV["4) - 6) RenderDebugViews"]
    DV --> UN["t1-t8 を null で剥がす"]
```

`RenderGeometry` の間は `gbufferTimer_`（GPU）と `std::chrono::steady_clock`（CPU、`gbufferCpu_` に直近 32 回）で計測する。

## 4. 主要な型

### `DeferredPath::DeferredFrame`

段をまたぐ 1 Frame ぶんの値。`.cpp` の中で定義され、段の関数が上から順に埋め、後の段が読む。

| メンバー | 型 | 意味 | 書く段 |
|---|---|---|---|
| `dc` / `vp` | `ID3D11DeviceContext*` / `D3D11_VIEWPORT` | コンテキストとフル解像度のビューポート | `Render` |
| `gbProg` / `gbSkinnedProg` / `lightProg` | `ShaderProgram*` | `deferred_gbuffer`、`deferred_gbuffer_skinned`、`deferred_light` | `Render` |
| `lights` | `const SceneLightData*` | 渡されたライト（RT が読む） | `Render` |
| `unlit` / `wire` | `bool` | SceneView の表示モード（`debugViewMode != 0` / `== 2`） | 1) |
| `unlitLights` / `L` | `SceneLightData` / ポインタ | Unlit のときは白の定数アンビエントに差し替える | 1) |
| `pf` | `PerFrameCB` | b0。透明後段の `forward_lit` も読む | 1) |
| `vel` | `VelocityCB` | b4（画面速度） | 1) |
| `froxelBound` / `acousticBound` | `bool` | 光パスと透明後段で同じ判定を使うための変数 | 1) |
| `surfaceOpaqueIdx` | `std::vector<size_t>` | GBuffer に描かないサーフェスマテリアルの `queue.opaque` 添字 | 1) |
| `forwardOnlyOpaqueIdx` | `std::vector<size_t>` | Forward 専用シェーディングモデルの添字 | 1) |
| `ssaoOn` / `ssrWanted` / `hzbBuilt` / `occlusionRan` | `bool` | 1.5〜1.7 の結果 | 1.5〜1.7 |
| `rtIn` / `rtGi` / `rtRefl` / `rtShadowSrv` | RT の入出力 | RT パスの結果（光パスとデバッグ表示が使い回す） | 1.7 |
| `rtGiBound` / `rtShadowBound` / `rtReflBound` | `bool` | 合成するか | 1.7 |
| `probeSet` | `const ReflectionProbeSet*` | 光パスと SSR が同じ束を使う | 2) |

### `DeferredPath::GbufferCmd`

GBuffer へ描く単位 1 個 = インスタンス run 1 本、または単発 1 個。従来の描画と GPU オクルージョンの 2 フェーズが同じ列 `gbCmds_` を使う。

| メンバー | 型 | 意味 |
|---|---|---|
| `first` | `size_t` | `queue.opaque` の先頭項目 |
| `count` | `uint32_t` | 項目数（run なら `run.count`） |
| `run` | `const MeshInstanceRun*` | null = 単発 |
| `mat` / `mesh` | `Material*` / `Mesh*` | 解決済みのマテリアルとメッシュ |

### 主なメンバー変数（`DeferredPath`）

| 名前 | 型 | 意味 |
|---|---|---|
| `gbAlbedo_` 〜 `gbVelocity_` | `RenderTexture` | GBuffer（§2） |
| `perFrameCB_` / `perObjectCB_` / `materialCB_` / `lightCB_` / `velocityCB_` / `boneCB_` | `ID3D11Buffer` | b0 / b1 / b2 / 光パス b0 / b4 / b3 |
| `sampler_` / `shadowSampler_` / `iblSampler_` | サンプラ | 異方性 4・WRAP / 比較 `LESS_EQUAL`（PCF） / LINEAR・CLAMP |
| `ssaoRaw_` / `ssaoBlur_` | `RenderTexture` | 半解像度の `R8_UNORM` |
| `noiseTex_` | `ID3D11Texture2D` | 4x4 のランダム回転（固定テーブル） |
| `gbNormalCopy_` | `ID3D11Texture2D` | RT1 の読み取り用コピー（デカールが法線を読みながら書くため。遅延生成） |
| `hzb_` / `ssr_` / `skybox_` / `terrain_` / `water_` / `hzbDebug_` | 各パス | [Passes](../Passes/README.md) |
| `occlusion_` | `OcclusionCuller` | GPU オクルージョン（viewKey ごとの履歴を持つ） |
| `surfacePerFrameCB_` / `surfaceFrameCB_` / `surfacePerObjectCB_` / `surfaceWaterCB_` | `ID3D11Buffer` | サーフェスシェーダの予約 CB（`MyEnginePerFrame` など） |

## 5. 各段の詳細

### 1) + 1.1) `RenderGeometry` — GBuffer への書き込み

| 項目 | 内容 |
|---|---|
| 入力 | `queue.opaque`、マテリアルのテクスチャ（t0 albedo、`kGBufferNormalSlot`、`kGBufferOrmSlot`）、VS t0/t1 = 今と前のインスタンス行列、t2 = オクルージョンの remap |
| 出力 | RT0〜RT4 と `view.dsv` |
| シェーダ | `deferred_gbuffer`、`deferred_gbuffer_instanced`、`deferred_gbuffer_skinned`、地形は `TerrainPass::RenderGBuffer`（`deferred_terrain`） |
| 定数バッファ | b0 `PerFrameCB`、b1 `PerObjectCB`、b2 `MaterialCB`、b3 ボーン（`kMaxBones` 個）、b4 `VelocityCB` |

処理の順序:

1. 5 枚の RTV と `view.dsv` を張ってクリアする。
2. `PerFrameCB` を組む。`viewProj = transpose(view * proj)`（ジッタ込み）、CSM 3 段（`shadowVP` と `shadowVP12[2]`、`cascadeInfo`）、フォグ、IBL、アトラス（`FillShadowTilesCB`）、フロクセル（`MakeFroxelForwardCB`）、音響（`MakeAcousticCB`）。
3. `VelocityCB` を組む。`prevViewProjValid` が 0 のフレームは `valid = 0` にし、行列には今の非ジッタ VP を入れる（未初期化を渡さないため）。
4. `view.instancingEnabled` なら、非スキンでサーフェスでない項目から `BuildInstanceRuns` で run を作る。前 Frame の world（`RenderItem::prevWorld`）を同じ並びで `prevInstanceBuf_` に積む。
5. `queue.opaque` を `gbCmds_` に畳む。サーフェスマテリアル（`isSurfaceShader`）は `surfaceOpaqueIdx` へ、Forward 専用シェーディングモデル（`IsForwardOnlyShadingModel`、スキン以外）は `forwardOnlyOpaqueIdx` へ移し、GBuffer には描かない。
6. GPU オクルージョンが使えれば 2 フェーズ、使えなければ従来の描画（下記）。

```cpp
if (!occlusion) {
    drawGbufferCmds(-1);
    ...
    terrain_.RenderGBuffer(device, shaders, view, resources);
} else {
    occlusion_.SelectPhase1(device, shaders);
    drawGbufferCmds(0);
    terrain_.RenderGBuffer(device, shaders, view, resources);
    dc->OMSetRenderTargets(0, nullptr, nullptr);
    occlusion_.TestPhase2(device, shaders, view.depthSRV);
    dc->OMSetRenderTargets(5, gbufs, view.dsv);
    drawGbufferCmds(1);
}
```

2 フェーズの中身は [Passes/深度ピラミッドとオクルージョン.md](../Passes/深度ピラミッドとオクルージョン.md) に書いた。GPU オクルージョンを使わない条件は、`view.occlusionEnabled == 0`、Wireframe、`view.depthSRV == nullptr`、`gbCmds_` が空、`OcclusionCuller::Begin` の失敗のいずれかである。

### 1.2) `RenderDecals` — 投影ボックスのデカール

| 項目 | 内容 |
|---|---|
| 入力 | t0 = `gbPosition_`、t1 = 受け面の法線（`gbNormalCopy_`）、t2 = デカール画像、t3 = デカールの法線マップ |
| 出力 | RT0（albedo）。法線・roughness を書くデカールがあれば RT1（RGB のみ）と RT3（G のみ） |
| シェーダ | `decal_project` |
| 定数バッファ | b0 `DecalCB`（`viewProj`、`decalWorld`、`decalInvWorld`、`color`、`uv`、`proj`、`axisX`、`axisY`、`surf`） |

頂点バッファを持たず、`SV_VertexID` から立方体を組んで `Draw(36, 0)` する。ラスタライザは `CULL_FRONT` かつ `DepthClipEnable = FALSE` で、裏面を描く（★`CULL_BACK` だとカメラが箱の中に入った瞬間に消える）。深度は張らない。ブレンドは `blendDecal_` で `IndependentBlendEnable = TRUE`。RT n の SRC_ALPHA は SV_Target n の a から取られるので、法線と roughness の強度をそれぞれの a に載せ、強度 0 で dst を厳密に保つ。RT3 の書き込みマスクを G だけにするのは、metallic や emissive を触ると「貼っただけで金属になる」ため（★コメント）。

デカールが 0 個なら 1 命令も発行しない（デカール無しの golden が動かない根拠）。

### 1.5) `RenderSsao` — スクリーンスペース環境遮蔽

| 項目 | 内容 |
|---|---|
| 入力 | t0 = `gbPosition_`、t1 = `gbNormal_`、t2 = 4x4 ノイズ |
| 出力 | `ssaoRaw_`（半解像度 `R8_UNORM`、1 = 遮蔽なし）→ `ssaoBlur_` |
| シェーダ | `ssao`、`ssao_blur` |
| 定数バッファ | `SsaoCB`（`viewProj`、`cameraPos`、`radius`、`noiseScale`、`intensity`、`bias`）、`SsaoBlurCB`（`texel`） |

条件は `view.ssaoEnabled != 0`、Unlit でない、シェーダが有効。半解像度は `max(width/2, 1)`。`radius` は `view.ssaoRadius > 0.01` ならその値、それ以外は 0.8 [m]。`bias = 0.03`。`noiseScale = (hw/4, hh/4)` で 4x4 ノイズを画素単位にタイルする。

アルゴリズム（`ssao.hlsl`）: 中心画素のワールド座標と法線から、ノイズで回転させた接空間（Gram-Schmidt）を作る。固定 16 点の半球カーネル `kKernel` を `radius` 倍してワールドに置き、`viewProj` で画面へ投影して GBuffer のワールド座標を読む。カメラからの距離が「サンプル点 − bias」より近ければ遮蔽とし、`rangeCheck = saturate(radius / |centerDist − sceneDist|)` で遠景の誤遮蔽を弱める。

```
ao = saturate(1 − intensity · (Σ occlusion_s · rangeCheck_s) / 16)
```

ブラーは 4x4 の box（`ssao_blur.hlsl`、16 サンプルの平均）。ノイズは固定テーブル `kAngles[16]` から作るので、実行ごとに同じ結果になる（`Init` のコメント「固定テーブル = 再現的」）。

### 1.6) `BuildHzb` と 1.7) `RenderRayTracing`

`BuildHzb` は、`view.ssrEnabled`（Unlit・Wireframe 以外）か min-Z の可視化（`hzbDebug != 0 && hzbDebugMax == 0`）が要求したときだけ、`hzb_.Build` で `view.depthSRV` から min-Z ピラミッドを組む。CS が深度を SRV で読むので、先に RTV / DSV を外す。

`RenderRayTracing` は `view.rtPasses` と `view.rtScene` があるときに `RenderGi` / `RenderShadow` / `RenderReflection` を呼ぶ。入力は GBuffer の 4 枚と、履歴があるフレームだけの `gbVelocity_`。★デバッグ表示（mode 4〜11）もこの結果を使い回し、1 Frame に 2 回撃たない（テンポラル履歴が二重に進むため）。RT の中身は [RayTracing](../RayTracing/README.md) の担当である。

### 2) `RenderLighting` — 全画面の光パス

| 項目 | 内容 |
|---|---|
| 入力 | t0〜t16 の 17 本（下表） |
| 出力 | `view.rtv`（HDR シーン）。深度は外す |
| シェーダ | `deferred_light`（全画面三角形 `Draw(3, 0)`） |
| 定数バッファ | b0 `LightPassCB`（VS と PS） |
| サンプラ | s0 = `iblSampler_`（LINEAR/CLAMP）、s1 = `shadowSampler_`（比較） |

| スロット | 中身 | null になる条件 |
|---|---|---|
| t0〜t3 | GBuffer albedo / 法線 / ワールド座標 / material | — |
| t4 | CSM（`Texture2DArray`） | 影なし |
| t5〜t7 | IBL irradiance / prefiltered / BRDF LUT | スカイなし |
| t8 | `ssaoBlur_` | SSAO off |
| t9〜t11 | RT GI / RT 影 / RT 反射 | 各 RT が off |
| t12 | 局所ライトのシャドウアトラス | 影を投げる局所ライトなし |
| t13 | 音響の残光 | `acousticBound == false` |
| t14 | 反射プローブ（`TextureCubeArray`） | プローブなし、BRDF LUT なし、Unlit / Wireframe |
| t15 | フロクセル積分結果 | `froxelBound == false` |
| t16 | 見通しビット | `acousticBound == false` |

`LightPassCB` は `deferred_light.hlsl` の `LightPass` と同一レイアウトで、`ambient`、`lightCount`、`clearColor`、`lights[kMaxLights]`、CSM、`cameraPos`、フォグ、IBL、`screenSize` と `ssaoEnabled`、ハイトフォグと太陽、RT の 3 フラグと `rtReflFadeStart` / `rtReflMaxRough`（`kRtReflFadeStart` / `kRtReflMaxRoughness`）、`shadowTiles[kMaxShadowTiles]`、`probes[kMaxReflectionProbes]`、フロクセル（`froxelViewZRow` = view 行列の第 3 列）、`acoustic` の順に末尾追加されてきた。各ブロックは「0 = 従来と完全に同一の式」になるよう作られている。

シェーダ側では、`albedo.a < 0.5` の画素を背景として扱い、それ以外は `DecodeShadingModelW(posG.w)` で得たモデル番号で `ApplyLightingModel`（RT 合成時は `ApplyLightingHybridModel`）を呼ぶ。

★並びは `deferred_light.hlsl` のレジスタ番号と一致させる（食い違ってもコンパイルも実行も通る）。描き終えたら 17 本すべてを null で剥がす。本数が足りないと t15 のフロクセルが残り、次の Frame の積分パスが UAV に取った瞬間に D3D が片方を黙って外す。

### 2.5) `RenderSky` と 2.6) `RenderSsr`

`RenderSky` は Wireframe 以外で `skybox_.Render` を呼ぶ。直前の光パスが t0〜t16 を剥がしたので、フロクセルを t7（`froxel::kForwardSrvSlot`）に張り直してから呼ぶ（★SkyboxPass は SRV を自分で張らない）。

`RenderSsr` は `ssrWanted && hzbBuilt` のときに `ssr_.Render` を呼ぶ。入力は HZB、GBuffer albedo / 法線 / material、SSAO、`iblSampler_`、光パスと同じ `probeSet`。★スカイの後に置く（SSR はシーン色を読むので、空が clearColor のままだと反射に写る）。透明後段より前に置く（半透明は深度も GBuffer も書かない）。SSR のアルゴリズムは [Passes/スクリーンスペース.md](../Passes/スクリーンスペース.md)。

### 2.65) `RenderSurfaceForward` と 2.66) `RenderForwardOnlyOpaque`

`RenderSurfaceForward` は、サーフェスシェーダの予約 CB（`MyEnginePerFrameCB`、`MyEngineSurfaceFrameCB`、`MyEngineWaterCB`）を**アイテムが 0 件でも毎 Frame** 埋める。透明後段のサーフェスが同じバッファを読むためである。アイテムがあれば、RT0 = `view.rtv`、RT1 = `gbVelocity_`、深度 = `view.dsv` を張り、サーフェスプログラムの速度エントリ（`velocityVS` / `velocityPS`）で描く。CB・SRV・サンプラは名前で引いて張る（`BindSurfaceNamedCB` / `BindSurfaceNamedSRV`）。`MyEngineSurfaceFrameCB` の今と前の VP は `f.pf.viewProj` と `f.vel.prevViewProj` を再利用し、式を二重に書かない。

`RenderForwardOnlyOpaque` は `forwardOnlyOpaqueIdx` を `forward_lit` で描く。光パス・空・SSR の後なので、SSAO・SSR・デカール・画面速度は乗らない（engine_spec.md §6.1、ADR-042 の制限）。水面より前に置く理由として、`Render` のコメントと ADR-042 は「水面は深度を書かないので、後に描くと水面の下の物体が水面の上へ上描きされる」と書いている。ただし現在の `WaterPass::Init` の深度ステートは `D3D11_DEPTH_WRITE_MASK_ALL`（深度を書く）であり、コメントと実装が食い違っている。

### 2.7) 水面 と 3) `RenderTransparent`

`water_.Render(device, shaders, view, resources, perFrameCB_.Get(), rtRefl)` を呼ぶ。光パスが b0 を `lightCB_` に替えているので、`perFrameCB_` を渡して張り直させる。

`RenderTransparent` は `queue.transparent` を奥から順に、`depthTransparent_`（書き込みなし）と `blendAlpha_`（SRC_ALPHA / INV_SRC_ALPHA）で描く。各アイテムは `forward_lit` 系（`DrawForwardLitItem`）か、サーフェスの色エントリ（`DrawSurfaceTransparentItem`）。サーフェスを描いた直後は `BindForwardLitTail` でバインドを戻す。この段は単一 RT なので、半透明は画面速度を書かない。

`BindForwardLitTail` は b0〜b2、PS t1〜t9、s0〜s2 を張り直す。★スロットを足したら本数も増やすこと（増やし忘れると後段のメッシュだけが前段の残り物か null を読む）。

### 4)〜6) `RenderDebugViews`

既定ではどれも 1 命令も走らない。RT デバッグ表示（`rtDebugMode`）、画面速度の可視化（`debug_velocity`、`kVelocityDebugPxRange = 1.0` [px/frame] で色が振り切る）、HZB の可視化（min-Z か、`hzbDebugMax` ならオクルージョンの max-Z）。

## 6. 前提と落とし穴

- **SRV と RTV の二重バインド。** GBuffer を SRV で読む段（光パス、HZB、RT、SSR）の前に、必ず RTV / DSV を外している。デカールは RT1 / RT3 を外し忘れると「AO が真っ黒になる」（★コメント）。
- **SSAO はサンプラ s1 を上書きする。** 光パスは s0 と s1 を両方張り直す（★忘れると影が全消えする）。
- **デカールはラスタライザを戻す。** `CULL_FRONT` のままだと後段の全画面三角形が裏面として消える。
- **判定式を 2 回書かない。** フロクセル・音響・アトラスの有効判定は `DeferredFrame` の 1 変数を光パスと透明後段で共有する。食い違うと「ガラス越しだけ霧が抜ける」形で壊れる。
- **スキンメッシュ。** Forward 専用モデルでもスキンは GBuffer に残す（`forward_lit` にスキニングが無い）。光パスも同じ BRDF を持つので、追加パラメータの要らないモデルは正しく塗れる。
- **画面速度の履歴。** 前 Frame の world は「前に実際に描いた world」で、前 Tick ではない（`RenderItem::prevWorld` のコメント）。スキンの骨変形は速度に入らない（engine_spec.md §6.1 の v1 制限）。
- **水面の深度。** §5 の 2.66) に書いたとおり、「水面は深度を書かない」というコメント・ADR-042 と、深度を書く `WaterPass` の実装が食い違っている。
- **仕様との差。** ADR-007 の実装メモは「GBuffer は albedo + 法線 + 共有深度、位置再構成は不要」と書いているが、現在の実装は 5 枚（ワールド座標と material と速度を含む）である。engine_spec.md §6.1 は 5 枚と書いており、実装と一致する。`DeferredPath.h` 冒頭のコメントも「albedo RGBA8 + 法線 R10G10B10A2 + 共有深度」のままである。

## 7. テスト

`DeferredPath` 自体の SelfTest ファイルはこのフォルダに無い。次のテストが WARP で `DeferredPath::Render` を呼ぶ。

| テスト | 固定している性質 |
|---|---|
| `SurfaceDeferredSelfTest.cpp`（`src/Engine/Renderer/Shader/`） | サーフェスの速度エントリ・透明段 |
| `OcclusionSelfTest.cpp` の `TestPathAB` | オクルージョンの ON / OFF で画素が一致する（履歴なし・定常・カメラカット） |
| `WaterSurfaceSelfTest.cpp` の `TestDeferredForwardStageReadsWaterCb` | フォワード段が `MyEngineWater` を読む |

## 8. 関連

- [README](README.md)、[ForwardPath.md](ForwardPath.md)、[RenderTypes.md](RenderTypes.md)
- [Passes/深度ピラミッドとオクルージョン.md](../Passes/深度ピラミッドとオクルージョン.md)、[Passes/スクリーンスペース.md](../Passes/スクリーンスペース.md)、[Passes/地形と水面.md](../Passes/地形と水面.md)
- [ADR-007](../../../../adr/ADR-007-dual-render-path.md)、[ADR-042](../../../../adr/ADR-042-shading-models-and-clustered-forward.md)、engine_spec.md §6.1、§6.6
