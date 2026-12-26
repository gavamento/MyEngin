# Rendering — RenderSystem

| 項目 | 内容 |
|---|---|
| 対象ソース | [`RenderSystem.h`](../../../../../src/Engine/Engine/Rendering/RenderSystem.h) / [`RenderSystem.cpp`](../../../../../src/Engine/Engine/Rendering/RenderSystem.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §5.1（システム層）、§6.3、§6.14、[ADR-029](../../../../adr/ADR-029-render-optimization.md)、[ADR-038](../../../../adr/ADR-038-culling.md) |
| 確認したコミット | `2863e97` |

`RenderSystem` は、`World`（ECS）から 1 回の描画の指示（`RenderView`）と描画リスト（`RenderQueue`）を作り、Renderer 層のパス（`IRenderPath`）へ渡し、ポストプロセスとデバッグ表示までを統括するクラスである。このページは `Render` の段構成、`FrameContext`、設定メンバー、ビュー別の履歴を説明する。収集とカリングの詳細は [収集とカリング.md](収集とカリング.md)、影は [影とライト.md](影とライト.md)、スキンは [スキンとURO.md](スキンとURO.md) にある。

## 1. 役割

- カメラ（シーンの `CameraComponent`、またはエディタの `CameraOverride`）を決め、`view` / `proj` / ジッタ付き射影を作る。
- ライト・メッシュ・地形・デカール・水面・環境（Skybox / Fog）を ECS から集め、`RenderView` と `RenderQueue` に詰める。
- 影（CSM と局所影アトラス）、レイトレ用シーン、フロクセル、音響の残光ボリューム、かき乱しフィールドを用意する。
- `path.Render(...)` を呼んで本描画させ、Sprite2D → VFX → パーティクルを重ね、ポストプロセスの解決とデバッグ線を描く。
- ビューごとの前フレームの状態（前 `viewProj`、前フレームの描画行列、LOD の段、描画通番）を持つ。

受け持たないもの:

- パスの内部（G-Buffer、ライティング、ポスト）→ [Renderer/Pipeline](../../Renderer/Pipeline/README.md)
- 描画 API の抽象とデバイス → `src/Engine/Renderer/`
- Sprite2D の収集とソート → [Sprite2D/README.md](Sprite2D/README.md)
- パーティクルと VFX の描画 → [Particles](../Particles/README.md)（`ParticleSystem` と `VfxRenderer` は呼び出し側が渡す）

## 2. 全体図

シーン（`World`）から Renderer 層のパスへ渡るまでの経路を示す。

```mermaid
flowchart TD
    W["World<br>ECS のコンポーネント"] --> CAM["ResolveCamera<br>view proj cameraPos"]
    CAM --> FX["ResolveFxStack<br>ルックと fxstack 文書"]
    FX --> TAA["DecideTaaAndFroxel<br>projNoJitter とジッタ"]
    TAA --> LT["CollectLights<br>視錐台 ライト選別"]
    LT --> DST["UpdateDisturbanceField<br>UpdateDisturbanceVolumes"]
    DST --> CD["CollectDrawables<br>地形 デカール 水面 メッシュ"]
    CD --> SH["RenderCascadeShadows<br>AllocateShadowAtlas"]
    SH --> ENV["PrepareEnvironment<br>UpdateRtScene UpdateFroxel<br>UpdateAcousticVolume"]
    ENV --> SORT["queue_.Sort"]
    SORT --> PATH["IRenderPath::Render<br>Deferred or Forward"]
    PATH --> OVL["DrawParticlesAndVfx<br>Sprite2D VFX パーティクル"]
    OVL --> POST["ResolvePost<br>トーンマップ ユーザーポスト"]
    POST --> DBG["DrawDebugOverlay<br>ナビ 線 カリング枠"]
```

`Render` が呼ぶ順序は上の図のとおりで、各段は `FrameContext`（3.2 節）を介して値を受け渡す。

## 3. 主要な型

### 3.1 `FrameTarget`（`RenderSystem.h`）

このフレームの描画先。

| メンバー | 型 | 意味 |
|---|---|---|
| `rtv` / `dsv` | `ID3D11RenderTargetView*` / `ID3D11DepthStencilView*` | 描画先の色と深度 |
| `width` / `height` | `int` | 解像度 [ピクセル] |
| `clearColor[4]` | `float` | 背景のクリア色（authored の sRGB。HDR 経路ではリニアへ変換して使う） |
| `depthSRV` / `dsvReadOnly` | `ID3D11ShaderResourceView*` / `ID3D11DepthStencilView*` | `dsv` と同じテクスチャの SRV と読み取り専用ビュー。null = 深度を読む効果は無効（AssetPreview など） |
| `viewKey` | `uint32_t` | ビュー別の状態のキー。0 = 保存なし、1 = Runtime のバックバッファ、2 = Scene View、3 = Game View |
| `look` | `const LookOverride*` | 非 null = このビューだけ `CameraPostFx` と fxstack 文書の代わりに使うルック。null なら従来と同一 |
| `clockViewKey` | `uint32_t` | このビューの時計（`viewFrameIndex`）を別の `viewKey` の描画通番に揃える。既定は `kNoClockView`（`0xFFFFFFFF`）。左右比較で左（viewKey 1）を右（viewKey 3）に揃えるのに使う |

`viewKey` 1 を比較に使えるのは `renderSceneToBackbuffer == false` のエディタだけである（Runtime は viewKey 1 をバックバッファに使う）。揃え先の通番はその `viewKey` の描画後に進むので、揃え先より先に描く必要がある（`FrameTarget` のコメント）。

### 3.2 `RenderSystem::FrameContext`（`RenderSystem.cpp`）

段をまたぐ 1 フレームぶんの値。`Render` のローカル変数 `f` として作り、各段の関数が上から順に埋める。主なメンバーは次のとおり。カリング関連は [収集とカリング.md](収集とカリング.md) 3.2 節を参照。

| メンバー | 型 | 意味 |
|---|---|---|
| `view` | `RenderView` | この 1 回の描画の指示（パスへ渡す） |
| `hdr` | `PostProcess::Target*` | HDR 中間。null = 直描き |
| `aspectRatio` | `float` | 幅 / 高さ |
| `cameraFound` | `bool` | カメラが見つかった（または override があった） |
| `camEntity` | `EntityID` | シーンカメラのエンティティ（`CameraPostFx` 参照用） |
| `froxelOn` / `effectiveFroxel` | `bool` / `FroxelSettings` | フロクセルを回すか、グローバル設定とカメラ設定を合成した値 |
| `lights` | `SceneLightData` | 選別後のライト。`view.lights` が指す実体 |
| `sceneMin` / `sceneMax` / `hasScene` | `XMFLOAT3` / `XMFLOAT3` / `bool` | 不透明キャスターのワールド AABB（影のフィット用） |
| `distortionActive` | `bool` | このフレーム歪みバッファを使ったか |
| `occlusionBoxes` | `const std::vector<OcclusionDebugBox>*` | パスが集めたオクルージョンの枠（パスの寿命内だけ有効） |
| `orthoSizeOverride` / `pixelPerfect` / `pixelSnapUnit` | `float` / `bool` / `float` | ピクセルパーフェクトカメラ（M94v）の描画専用値 |
| `fxDoc` / `fxId` / `fxDocIdentity` | `const FxStackAsset*` / `AssetID` / `uint64_t` | このビューの fxstack 文書と鍵 |
| `surfaceOverrideView` | `bool` | 表面の上書きを掛けるビューか |
| `look` / `fxSourceCamera` / `postFxComp` | `const LookOverride*` / `EntityID` / `const CameraPostFxComponent*` | このビューが使うルックと、TAA・フロクセル・SSAO・SSR の元にする `CameraPostFx` |
| `fxActive` / `fxMayErase` | `bool` | ユーザーポスト / コンピュートのランナーへ文書を流すビューか、見なかったパスのスクリプト上書きを消してよいか |

### 3.3 `CameraOverride`

エディタカメラなどでシーンカメラを上書きするビュー指定。

| メンバー | 型 | 意味 |
|---|---|---|
| `view` / `position` | `XMFLOAT4X4` / `XMFLOAT3` | ビュー行列とカメラ位置 |
| `fovYDeg` / `nearZ` / `farZ` | `float` | 縦画角 [度]、近・遠平面 [m] |
| `debugViewMode` | `int32_t` | Scene View の表示モード。0 = Lit、1 = Unlit、2 = Wireframe |
| `hasProj` / `proj` | `bool` / `XMFLOAT4X4` | true = 呼び出し側が組んだ射影をそのまま使う |

### 3.4 `PrevWorldStore`

前 tick 末のワールド行列のスナップショット（描画補間用、M36b）。`EngineLoop` が tick の頭に採取し、`Render` が `interpAlpha`（`accumulator / fixedDt`）で現在値と成分ごとに lerp する。`Get(e)` は、`entity.index` が範囲外か世代が違う（未採取、または破棄後に index が再利用された）とき `nullptr` を返し、その場合は補間せず現在値を使う。描画専用でシミュレーションに干渉しない。

### 3.5 `RenderSystem` の主なメンバー

設定（public）:

| メンバー | 型 | 既定 | 意味 |
|---|---|---|---|
| `postFxSettings` / `enablePostFx` | `PostProcess::Settings` / `bool` | – / true | ポストプロセス設定。false で HDR 配管を丸ごとバイパス |
| `enableShadows` / `enableLocalShadows` | `bool` | true / true | 影の親スイッチと局所影だけのスイッチ |
| `enableSsao` / `enableInstancing` | `bool` | true / true | SSAO（Deferred のみ）と GPU インスタンシング |
| `enableOcclusionCulling` | `bool` | true | GPU オクルージョン（Deferred / Forward の不透明のみ。viewKey 0 は常に off） |
| `enableFrustumCulling` | `bool` | true | 視錐台で落とすか。false でも判定は計算する |
| `enableDistanceCulling` / `enableSizeCulling` | `bool` | true / false | 距離・画面サイズのカリング |
| `cullMinScreenSize` / `cullDefaultMaxDrawDistance` / `cullTagDistance[64]` | `float` | `kDefaultMinScreenSize` / 0 / 0 | 画面サイズの閾値、既定の最大描画距離 [m]、タグ別の距離 [m] |
| `cullSceneView` / `freezeCullCamera` / `cullDebug` | `bool` | false | Scene View にも距離・サイズを掛ける、カリング用カメラの固定、落とした物の枠の表示（いずれも保存しない） |
| `lodBias` / `lodForcedStage` | `float` / `int` | 1.0 / -1 | LOD のバイアスと強制段 |
| `enableAnimUro` | `bool` | true | URO（アニメの距離間引き） |
| `simTick` | `uint64_t` | 0 | 描画が見る sim の tick 番号。`EngineLoop` が毎フレーム設定する |
| `interpAlpha` / `prevWorld` | `float` / `const PrevWorldStore*` | 1.0 / null | 描画補間。1.0 = 補間なし |
| `feel` | `FeelFrameOutput` | – | 手触りの描画専用の出力（M94c）。シーンカメラ経路だけに掛ける |
| `waterPreviewSeconds` | `float` | 0 | エディタの水面プレビューの経過秒。Runtime と Play 中は常に 0 |
| `assetsRoot` | `std::wstring` | 空 | 地形アセットの解決に使う `assets\` の絶対パス。空 = 地形を集めない |
| `jitterAmplitude` | `float` | 1.0 | TAA 用カメラジッタの振幅（サブピクセル単位。1.0 = ±0.5 ピクセル） |
| `lightSelection` | `LightSelection` | – | 直近の選別結果 |
| `reflectionProbes` / `acousticField` / `disturbance` / `disturbanceWorld` | 非所有ポインタ | null | 所有者（`EditorApp` / `EngineLoop`）が埋める。実体を壊す前に必ず null に戻す |
| `rtDebugMode` ほか `rt*` / `enableRt*` | – | 0 / false | レイトレのデバッグ表示と 3 レーン（GI、影、反射）、ReSTIR |
| `enableSsr` / `enableFroxel` / `froxelSettings` | – | false | SSR とフロクセル。シーンカメラの `CameraPostFx` が勝つ |

`RenderSystem` は、使われるまで確保しない遅延初期化のパス（`postFx_`、`shadowPass_`、`shadowAtlas_`、`froxelPass_` など）を持つ。AssetPreview 用の別インスタンスに 64 MB のアトラスなどを払わせないためである。

ビュー別の履歴（private、添字は `viewKey` 0..3）:

| メンバー | 型 | 意味 |
|---|---|---|
| `prevVP_[4]` | `PrevViewProj` | 前フレームの非ジッタ `viewProj`、カメラ位置、解像度、有効旗（モーションブラーと RT の再投影の出所） |
| `viewSerial_[4]` | `uint32_t` | 描画通番。`ResolvePost` の末尾で `Render` 1 回ごとに 1 進む。テンポラル蓄積が「前フレームも同じビューを描いたか」を見るのに使う |
| `prevRender_[4]` | `PrevRenderWorldStore` | 前フレームに実際に描いたワールド行列（速度の出所）。viewKey 0 は持たない |
| `lodHistory_[4]` / `sizeCullHistory_[4]` | `LodHistory` | LOD の段と画面サイズカリングの履歴（ヒステリシスの出所） |
| `cullFreeze_[4]` | `CullFreezeSlot` | カリング用カメラの固定の控え |
| `projectEffectRunner_[4]` / `projectComputeRunner_[4]` | – | fxstack 駆動のユーザーポスト / コンピュートのランナー。共有すると Scene View と Game View の同時表示で毎フレーム作り直しになる |
| `fxDoc_[4]` ほか | – | fxstack 文書の写しと、その出所の識別値・版 |

## 4. 主要な関数

### 4.1 `Render(world, device, path, shaders, resources, screenTarget, cameraOverride, particles, vfx)`

- 入力: ECS、デバイス、描画パス、描画先、カメラの上書き（任意）、`ParticleSystem` と `VfxRenderer`（任意）。
- 出力: 戻り値はカメラが見つかった（または override があった）か。副作用として `screenTarget` へ描く。
- 処理順: 次の順に呼ぶ。

| 段 | 関数 | 概要 |
|---|---|---|
| 0 | `PlanPixelPerfect`（匿名名前空間） | override が無いときだけ主カメラの `PixelPerfectCamera2D` から低解像度 RT の計画を作る |
| 1 | `BeginView` | `RenderView` に `dsv`・解像度・クリア色を設定。HDR 中間を `postFx_.Acquire` で確保し、`view.rtv` を決める。HDR のときクリア色をリニアへ変換する |
| 2 | `ResolveCamera` | カメラ選択と `view` / `proj` の構築 |
| 3 | `ResolveFxStack` | ルックと fxstack 文書の解決（アイテム収集より前に 1 回だけ） |
| 4 | `DecideTaaAndFroxel` | `projNoJitter`、TAA 有効判定、フロクセル有効判定、ジッタの適用 |
| 5 | `CollectLights` | 視錐台とライト選別 |
| 6 | `UpdateDisturbanceField` / `UpdateDisturbanceVolumes` | かき乱しフィールド（草がカスケード影でも同じ場を読むので、影より前に束縛する） |
| 7 | `CollectDrawables` | 描画リストの収集 |
| 8 | `RenderCascadeShadows` / `AllocateShadowAtlas` | 影 |
| 9 | `PrepareEnvironment` | SSAO / SSR / プローブの旗、Skybox / Fog、太陽、IBL、前フレームの `viewProj` |
| 10 | `UpdateRtScene` / `UpdateFroxel` / `UpdateAcousticVolume` | レイトレ、フロクセル、音響残光 |
| 11 | `queue_.Sort()` → `path.Render(device, f.view, queue_, f.lights, resources, shaders)` | 本描画 |
| 12 | `DrawParticlesAndVfx` | Sprite2D → VFX → パーティクル |
| 13 | `ResolvePost` | HDR → LDR の解決 |
| 14 | `DrawDebugOverlay` | ナビメッシュの塗りと線 |
| 15 | 低解像度 RT なら `pixelPerfectBlit_.Blit` | 整数倍で `screenTarget.rtv` へ拡大 |

`path.Render` の後に、`path.VelocitySRV()` を `f.view.velocitySRV` へ、各 GPU 時間（HZB、SSR、GBuffer、Forward 不透明、オクルージョン）を `hzbGpuMs_` などへ写す。呼び出し元は `EngineLoop`（シーンの描画）、`SceneViewWindow` / `GameViewWindow`（エディタ）、`AssetPreviewCache` などのプレビュー、`ProbeBaker`（専用インスタンス）である。

`Render` は再入不可である。`queue_`、`skinPaletteCache_`、`viewSerial_`、`prevVP_` をインスタンスで持つためで、`ProbeBaker` と `AssetPreviewCache` が専用の `RenderSystem` を持つ理由でもある（[地形とプローブ.md](地形とプローブ.md)）。

### 4.2 `ResolveCamera`

- override があれば `view`、`proj`（`hasProj` なら呼び出し側の行列、なければ `fovYDeg` / `nearZ` / `farZ` から作る）、`cameraPos`、`debugViewMode`、`nearZ` / `farZ` をそのまま使う。
- なければ `camselect::ForEachCameraPick(world, viewLane_, ...)` で選ぶ。`CameraComponent` と `WorldMatrixComponent` を持つエンティティを走査順に見て、最初のものを仮に選び、`isPrimary` のものが出たらそれに替える。アーキタイプ内の `return` はそのアーキタイプの走査だけを打ち切るので、後のアーキタイプの `isPrimary` がさらに上書きする。`CameraOwnerComponent` を持つカメラは `owner.lane == viewLane` のときだけ候補になる。
- 選んだカメラのワールド行列は、`prevWorld` があり `interpAlpha < 1` なら補間する。次に手触り（`feel.cameraActive`）の回転・平行移動を局所に掛け、FOV を 5〜170 度に収める（`kFeelMinFovDeg` / `kFeelMaxFovDeg`）。ピクセルスナップ中は XY を `1 / PPU` の格子へ丸める。
- `PixelPerfectCamera2D` があれば `orthoSize` はそちらの有効値を使う。
- カメラが無ければ `view` と `proj` は単位行列になる。

### 4.3 `ResolveFxStack`

ビューが使うルックと fxstack 文書（`FxStackAsset`）を決める。文書の出所は 3 通りである。(1) `look` が文書を持つ（試し）、(2) `FxStackLibrary` のカメラの適用中の文書、(3) なし。台帳の文書は ID が変わったか版が進んだときだけ `fxDoc_[viewKey]` へ取り込み直す。エディタで保存した値は更新時刻で台帳が拾うので、同期読み込みを毎フレーム走らせない。Scene View のエディタ視界（`CameraOverride`）は、`look` を受けたとき以外は「文書なし」である。

### 4.4 `DecideTaaAndFroxel`

- `view.projNoJitter = view.proj`。ジッタを載せるのはこの関数 1 か所だけである。再投影、カスケードのフィット、視錐台カリング、太陽の画面位置は `projNoJitter` を読む。混ぜると履歴が毎回外れる。
- `lastCamValid` / `lastViewProjNoJitter` を更新する（ワールド追従 UI が `Render` 直後に読む）。
- `view.viewKey = target.viewKey`、`view.viewFrameIndex = viewSerial_[clockKey]`。
- `view.taaEnabled` は `taaOn && cameraFound && hdr != nullptr && path.WritesVelocity() && viewKey が 1..3 && !pixelPerfect` のとき 1。ジッタと TAA は必ず同じ条件で on/off する。`taaOn` の出所はグローバル設定で、`postFxComp` があればそちらが勝つ。
- `taaEnabled != 0 && jitterAmplitude > 0` のとき、`camerajitter::Sample(viewFrameIndex, px, py)` にジッタ振幅を掛け、`PixelsToNdc` で NDC へ換算して `camerajitter::ApplyToProj` で `view.proj` に適用する。ジッタ列は `viewFrameIndex`（`viewKey` 別の描画通番）から引くので、実時間に依存しない。

### 4.5 `PrepareEnvironment`

SSAO・インスタンシング・オクルージョン（`viewKey` が 1..3 のときだけ）・速度デバッグ・HZB デバッグ・SSR の旗を `view` へ写す。`CollectEnvironment`（最初の、`entity.index` が最小の有効な Skybox と Fog を `view` へ写す純パススルー）を呼び、色をリニアへ変換する。太陽は最初の平行光で、強度込みのリニア色を `view.sunColor` へ入れる。平行光が無いシーンでは `fogInscatterIntensity` を 0 にする（黒い太陽へ lerp して暗転しないため）。Skybox が cubemap なら `LoadTextureRememberingFailure` で遅延ロードし（失敗は覚えて毎フレーム読み直さない）、IBL を `envBaker_` で初回のみベイクしてキャッシュから引く。最後に前フレームの `viewProj` を、解像度が同じなら `view.prevViewProj` へ入れる。

### 4.6 `DrawParticlesAndVfx`

1. Sprite2D: `sprite2dRenderer_.Collect(world, resources, &view.view, &view.proj, simTick)` で描画リストを作る。空ならパスを初期化もしない。カリング用カメラの固定中は表示範囲の判定だけ控えのカメラで行う。
2. VFX: `vfx->Render(world, device, shaders, resources, view)`（Sprite / Trail / TextMesh）。
3. `view.lights = &lights`（パーティクルへライトを渡す。ポインタは非所有で、`lights` はこの `Render` の間だけ有効）。
4. パーティクル: 常に Forward 後段で描く（どのパスでも共通）。`blendMode == 2`（distortion）のエミッタがあるときだけ歪みバッファをクリアして配線する。パーティクルは深度を書かないので read-only DSV に差し替える。`!cameraOverride` のとき、GPU 深度衝突のためのシーン深度と、かき乱しフィールドのテクスチャを GPU パーティクルへ供給する。

### 4.7 `ResolvePost`

HDR 中間があるとき、`MergeCameraPostFx` で `postFxSettings` にシーンカメラの `CameraPostFx` を上書きマージし、実効設定を作る。実効設定への補正は次のとおり（ユーザー設定は書き換えない）。

- ピクセルパーフェクト中は FXAA を切る。
- 手触りの画面効果のパルスを加算する（シーンカメラのみ）。
- `cameraOverride` のビュー（Scene View など）はモーションブラーを 0 にする。
- フロクセルが実際に絵へ出たフレーム（`view.froxelSRV != nullptr && path.AppliesFroxel() && !view.froxelFieldOnly`）はゴッドレイを 0 にする（散乱の二重計上を避ける）。

ユーザーポスト / コンピュートのランナーは、`fxRunnerStale_[viewKey]` が立っているときだけ文書から `SetPasses` で流し直す。`BeforePost` のコンピュートを解決の前に走らせ、`postFx_.Resolve` を呼ぶ。最後に、`viewKey` が 1..3 のとき `prevVP_[viewKey]` に非ジッタの `viewProj`、カメラ位置、解像度を保存し、`viewSerial_[viewKey]` を 1 進める。ここに保存するのは非ジッタ側でなければならない。ジッタ付きを入れると、RT のテンポラル再投影とモーションブラーが同時に壊れる（ソースのコメント）。

### 4.8 履歴とデバイス復旧

| 関数 | 動作 |
|---|---|
| `ResetRenderHistory()` | `lodHistory_`、`sizeCullHistory_`、`skinPaletteCache_` を捨てる。シーン切り替え・巻き戻し・デバイス消失の後に呼ぶ |
| `ResetViewHistory(viewKey)` | 1 つの `viewKey`（1..3）の LOD・サイズ・`prevRender_`・`prevVP_` だけを捨てる。範囲外は何もしない |
| `ReleaseGpu()` | 遅延初期化のパス群・RT・フロクセル・IBL・ユーザーポストのランナー・地形キャッシュを既定構築の実体へ差し替えて解放し、最後に `ResetRenderHistory()`。公開設定と `prevVP_` などの CPU 側の履歴は触らない。次の `Render` で必要なものから作り直される（M88） |
| `ApplyCullingSettings(settings)` | `CullingSettings` を `enable*` と `cull*` へ反映する（[設定と統計とルック.md](設定と統計とルック.md)） |
| `SetViewLane(lane)` | このマシンのレーン。`CameraOwner` 付きのカメラはこのレーンのものだけ描く。オフラインとリプレイは 0 |

## 5. 前提と落とし穴

- **Tick と Frame**: `Render` は Frame（描画 1 回）の処理で、シミュレーションの状態を書かない。水面の時刻は `WaterWave.timeTicks`（Tick）から作り、描画フレーム数では進めない。URO も `simTick` で決める。
- **ハッシュ非対象**: 描画専用のコンポーネント（`SkinnedMeshComponent`、`DecalComponent`、`TerrainComponent`、`RenderCullingComponent` など）は `kComponentNoHash` である。
- **ジッタの一元化**: `projNoJitter` が「ジッタ前」の正本である。カリングの視錐台、カスケードのフィット、前フレーム `viewProj`、`lastViewProjNoJitter` は、どれもこちらを使う。
- **非所有ポインタの寿命**: `reflectionProbes`、`acousticField`、`disturbance`、`disturbanceWorld`、`prevWorld`、`debugLines`、`navView` は、実体を壊す前に `nullptr` へ戻す。
- **AssetPreview は別インスタンス**: `assetsRoot` を空のままにすると地形を集めない。`disturbance` なども埋めないので、サムネイルに場の霧は出ない。
- **履歴の連続性**: TAA・自動露出などの履歴は描画通番の連続で判定され、`ResetViewHistory` は触らない。
- **スレッド**: 並列化されるのは `CollectDrawables` のステージ 2、パレット評価、キャスターのカスケード判定、アトラスのタイル判定だけで、いずれも `jobs::System().ParallelRanges` を使う。D3D の呼び出しは直列である。
- **ABI**: このクラスは Engine 層の内部で、`src/Shared/` の C ABI は通らない。

## 6. テスト

| テスト | 固定している性質 |
|---|---|
| [`SurfaceOverrideSelfTest.cpp`](../../../../../src/Engine/Engine/Rendering/SurfaceOverrideSelfTest.cpp) | `RenderSystem::Render` を通した表面の上書き（[設定と統計とルック.md](設定と統計とルック.md)） |
| [`GroupMaskSelfTest.cpp`](../../../../../src/Engine/Engine/Rendering/GroupMaskSelfTest.cpp) | `RenderSystem::Render` を通したグループマスク |
| [`StandardSurfaceSelfTest.cpp`](../../../../../src/Engine/Engine/Rendering/StandardSurfaceSelfTest.cpp) | 標準表面シェーダー 9 本 |
| [`RenderStatsSelfTest.cpp`](../../../../../src/Engine/Engine/Rendering/RenderStatsSelfTest.cpp) | 統計の集計と JSON |

Renderer 層の `RenderSelfTest` は、上位層を include できないので `RenderSystem` を通さない（`RenderSystem.h` のコメント）。

## 7. 関連

- [収集とカリング.md](収集とカリング.md)、[影とライト.md](影とライト.md)、[スキンとURO.md](スキンとURO.md)、[地形とプローブ.md](地形とプローブ.md)、[設定と統計とルック.md](設定と統計とルック.md)
- [Renderer/Pipeline](../../Renderer/Pipeline/README.md)（`IRenderPath`、`RenderView`、`RenderQueue`）
- [Scene](../Scene/README.md)（`World` の上位 API、`TransformSystem`）
- [ADR-029](../../../../adr/ADR-029-render-optimization.md)、[ADR-038](../../../../adr/ADR-038-culling.md)
