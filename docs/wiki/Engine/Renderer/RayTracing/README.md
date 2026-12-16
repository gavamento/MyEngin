# Renderer/RayTracing — ハイブリッド・パストレーシングの GPU パス

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Renderer/RayTracing/`](../../../../../src/Engine/Renderer/RayTracing/) |
| 層 | Renderer |
| 関連する仕様 | [ADR-009](../../../../adr/ADR-009-hybrid-path-tracing.md)（ハイブリッド・パストレーシング）、[ADR-016](../../../../adr/ADR-016-restir-reflection.md)（ReSTIR 反射）、[ADR-008](../../../../adr/ADR-008-particle-determinism.md)（GPU 乱数を決定論の対象外に置く扱い） |
| 確認したコミット | `2863e97` |

## 1. 役割

一次光線はラスタライズのまま、二次光線（拡散 GI、太陽の影、鏡面反射）だけをコンピュートシェーダ（cs_5_0）上の自前 BVH トラバーサルで撃つ。DXR は使わない（`GraphicsDevice` が Feature Level 11_0 を前提とするため。ADR-009）。

このモジュールが受け持つこと。

- RT の GPU データレイアウト（`RtBvhNode`、`RtTri`、`RtInstance` など）と、C++ と HLSL で共有する定数
- GI・影・反射の各コンピュートパスの発行（`RtPasses`）
- テンポラル蓄積と SVGF（分散推定 + A-Trous）によるデノイズ
- ReSTIR 反射の 2 パス目（空間再利用と resolve）と reservoir の寿命管理
- HLSL と同一式の CPU ミラー（`RtMath.h`）。回帰テストが固定する

受け持たないこと。

- BVH の構築、TLAS、インスタンスとマテリアルの GPU アップロード → [Engine/RayTracing](../../Engine/RayTracing/README.md)（`RtScene`）
- G-Buffer を作る遅延パスと、RT 結果を使うライティング合成 → [Pipeline](../Pipeline/README.md)
- HLSL 本体 → `assets/shaders/rt_*.hlsl`（ここでは構造だけ参照する）

Renderer 層は `RtSceneBindings`（SRV の束）越しにシーンを受け取るので、Engine 層の `RtScene` も ECS も知らない。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`RtTypes.h`](../../../../../src/Engine/Renderer/RayTracing/RtTypes.h) | GPU 構造体（HLSL とバイト一致）、デバッグ表示番号 `rtdebug::*`、デノイズ・影・反射・ReSTIR の定数、クラス表 `kRtReflClassTable` |
| [`RtPasses.h`](../../../../../src/Engine/Renderer/RayTracing/RtPasses.h) | `RtPasses`、`RtSceneBindings`、`RtFrameInputs`、`RtGiResult`、`RtReflResult` |
| [`RtPasses.cpp`](../../../../../src/Engine/Renderer/RayTracing/RtPasses.cpp) | 各パスのディスパッチ、定数バッファ構造体、履歴の ping-pong |
| [`RtMath.h`](../../../../../src/Engine/Renderer/RayTracing/RtMath.h) | HLSL と同一式の純関数（スラブテスト、Möller-Trumbore、サンプリング、再投影判定、SVGF、ReSTIR） |

HLSL 側の対応ファイル（このページのアルゴリズム解説が参照する）。

| シェーダ | 役割 |
|---|---|
| [`rt_common.hlsli`](../../../../../assets/shaders/rt_common.hlsli) | トラバーサル、サンプリング、`RtTraceRadiance` |
| [`rt_gi.cs.hlsl`](../../../../../assets/shaders/rt_gi.cs.hlsl) | 拡散 GI 1spp |
| [`rt_shadow.cs.hlsl`](../../../../../assets/shaders/rt_shadow.cs.hlsl) / [`rt_shadow_filter.cs.hlsl`](../../../../../assets/shaders/rt_shadow_filter.cs.hlsl) | 太陽の影とその空間フィルタ |
| [`rt_refl.cs.hlsl`](../../../../../assets/shaders/rt_refl.cs.hlsl) | 反射 1spp と ReSTIR の初期 reservoir・temporal 統合 |
| [`rt_refl_restir_spatial.cs.hlsl`](../../../../../assets/shaders/rt_refl_restir_spatial.cs.hlsl) | ReSTIR の空間統合と resolve |
| [`rt_temporal.cs.hlsl`](../../../../../assets/shaders/rt_temporal.cs.hlsl)、[`rt_variance.cs.hlsl`](../../../../../assets/shaders/rt_variance.cs.hlsl)、[`rt_atrous.cs.hlsl`](../../../../../assets/shaders/rt_atrous.cs.hlsl) | テンポラル蓄積、分散推定、A-Trous |
| [`rt_debug.cs.hlsl`](../../../../../assets/shaders/rt_debug.cs.hlsl)、[`rt_blit.hlsl`](../../../../../assets/shaders/rt_blit.hlsl) | デバッグ表示 |

## 3. 全体図

```mermaid
flowchart LR
    RS["RenderSystem<br>RtScene.Update"] -->|"RtSceneBindings"| DP["DeferredPath<br>RenderRayTracing"]
    GB["G-Buffer<br>法線 座標 アルベド マテリアル 速度"] --> DP
    DP --> GI["RenderGi"]
    DP --> SH["RenderShadow"]
    DP --> RF["RenderReflection"]
    GI --> ACC["Accumulate<br>テンポラル蓄積"]
    RF --> RST["RenderRestirSpatial<br>ReSTIR 2 パス目"]
    RST --> ACC
    RF --> ACC
    ACC --> DN["Denoise<br>分散推定 + A-Trous"]
    DN --> LT["ライティングパス<br>ApplyLightingHybrid"]
    SH --> LT
    GI --> DBG["RenderDebug"]
```

`DeferredPath::RenderRayTracing`（G-Buffer 生成の後、ライティングの前）が `RenderGi`、`RenderShadow`、`RenderReflection` をこの順に呼ぶ。デバッグ表示が結果を映すモードなら、合成が off でもそのパスを撃つ（`rtdebug::NeedsGi` など）。1 フレームに 2 回撃つとテンポラル履歴が二重に進むため、デバッグ表示は同じ結果を使い回す。

## 4. 主要な型

### 4.1 GPU 構造体（`RtTypes.h`）

HLSL の `rt_common.hlsli` と同名・同レイアウト。`static_assert(sizeof)` で C++ 側のサイズを固定している。

| 型 | サイズ | 内容 |
|---|---|---|
| `RtBvhNode` | 32 B | `aabbMin` / `left` / `aabbMax` / `right`。内部ノードは子の絶対 index（どちらも 0 以上）。葉は `left = -(start + 1)`（負）、`right = 個数`。BLAS の葉は三角形、TLAS の葉はインスタンスの連続範囲を指す |
| `RtTri` | 48 B | `p0` と辺 `e1 = p1 - p0`、`e2 = p2 - p0`（Möller-Trumbore 用に前計算） |
| `RtTriAttr` | 64 B | 頂点法線 3 本と UV 3 組。最近ヒットが確定してから読むので `RtTri` と別バッファ |
| `RtInstance` | 80 B | `worldToLocal` の 4x3（`invRow0..3`）、`blasRoot`、`materialIndex`、`reflectionClass`、`pad1` |
| `RtMaterial` | 32 B | `baseColor`（リニア）、`metallic`、`emissive`、`roughness` |
| `RtReflClassParams` | 16 B | クラス別の ReSTIR パラメータ（`radiusPx`、`taps`、`mCap`、`pad`）。CB の float4 配列にそのまま載る |

`RtInstance` は方向ベクトルを正規化せずローカル空間へ移す。求まる `t` がワールド距離のままなので、TLAS と BLAS をまたいで直接比較できる（ADR-009）。

`reflectionClass` は旧 `pad0` の改名で、`sizeof == 80` は変わらない（ADR-016）。

### 4.2 `RtPasses`（`RtPasses.h`）

Renderer 層で生の D3D11 を持つクラス。所有者は `RenderSystem` の `rtPasses_`、生成は初回の RT 使用時（`rtPasses_.Init`）。

| メンバー | 型 | 意味 |
|---|---|---|
| `kHistorySlots` | `static constexpr int` = 4 | 履歴をビュー別に分ける数。viewKey 0 = AssetPreview、1 = runtime、2 = SceneView、3 = GameView |
| `giHist_` / `reflHist_` | `RtHistory[4]` | GI と反射の独立したテンポラル履歴 |
| `reservoirs_` | `RtReservoirSlot[4]` | ReSTIR の reservoir。遅延確保 |
| `debugRt_` | `RenderTexture` | デバッグ CS の出力（フル解像度） |
| `giRt_` | `RenderTexture` | GI の 1spp 出力（内部解像度） |
| `svgfRt_[2]` | `RenderTexture` | GI の分散推定 + A-Trous の ping-pong |
| `shadowRt_[2]` | `RenderTexture` | 影の可視率（フル解像度 `R8_UNORM`）と空間フィルタの ping-pong |
| `reflRt_` | `RenderTexture` | 反射の生 1spp（内部解像度） |
| `reflSvgfRt_[2]` | `RenderTexture` | 反射用の A-Trous ping-pong。GI と共有しない（GI の結果がライトパスまで生きているため） |
| `reflRestirRt_` | `RenderTexture` | ReSTIR の resolve 結果。`reflRt_` は生 1spp としてデバッグ表示に使うので別に持つ |
| `debugCS_` ほか `AssetID` 群 | `AssetID` | コンピュートシェーダ。初回使用時に `Program()` が読む |
| `*CB_` | `ComPtr<ID3D11Buffer>` | パスごとの定数バッファ。`Init` で作る |
| `*Timer_` | `GpuTimer` | パスごとの GPU 時間。`GiGpuMs()` などで ProfilerWindow が読む |

`RtHistory`（テンポラル履歴）。

| メンバー | 型 | 意味 |
|---|---|---|
| `color[2]` | `RenderTexture` | rgb = 蓄積値、a = 履歴長 |
| `geom[2]` | `RenderTexture` | xyz = ワールド法線、w = カメラ距離（再投影の妥当性判定用） |
| `moments[2]` | `RenderTexture` | x = 輝度 μ、y = μ²（SVGF の分散推定用） |
| `write` | `int` | 今フレームの書き込み先 index。読みは `1 - write` |
| `w`, `h` | `int` | 確保した内部解像度 |
| `lastSerial` | `uint32_t` | 最後に書いたフレームのビュー通番 |
| `hasLast` | `bool` | 履歴があるか |

`RtReservoirSet`（ReSTIR の reservoir 1 組。5 枚）。

| テクスチャ | 形式 | 内容 |
|---|---|---|
| `pos` | `R32G32B32A32_FLOAT` | xyz = ヒット点 `xs`、w = `W`。半精度だと遠景で Jacobian の d² が狂うため fp32 |
| `rad` | `R16G16B16A16_FLOAT` | xyz = 放射輝度 `Ls`、w = `M`。`M` は 32 までなので半精度で厳密 |
| `nrm` | `R16G16B16A16_FLOAT` | xyz = ヒット点の法線 `ns`（0 = スカイ）、w = クラス |
| `geom` | `R16G16B16A16_FLOAT` | xyz = 受け側の法線、w = 受け側のカメラ距離 |
| `rpos` | `R32G32B32A32_FLOAT` | xyz = 受け側のワールド座標 `P`。temporal の厳密 Jacobian が使う |

`RtReservoirSlot` は `set[2]`、`write`、`w`、`h`、`lastSerial`、`hasLast` を持つ。`RtHistory` と同じ ping-pong で、`rt_refl` は `set[1 - write]` を読んで `set[write]` へ書く。

### 4.3 入出力の POD

| 型 | 内容 |
|---|---|
| `RtSceneBindings` | `nodes`、`tris`、`attrs`、`tlas`、`instances`、`materials` の SRV と `instanceCount`。`IsValid()` は全部が非 null かつ `instanceCount > 0` |
| `RtFrameInputs` | シーン、ライト、G-Buffer の SRV（`gbNormal`、`gbPosition`、`gbAlbedo`、`gbMaterial`、`gbVelocity`）、空のキューブと `skyMode`。`gbVelocity` が null のときは前フレーム VP への射影へ縮退する |
| `RtGiResult` | `raw`（1spp）、`accumulated`（蓄積後）、`filtered`（SVGF 後）。off の段は前段と同じ SRV を返す |
| `RtReflResult` | `raw`、`filtered`、`reservoirM`、`reservoirCls`。ReSTIR が off なら後ろ 2 つは null |
| `RtReflRestirParams` | ReSTIR の実行時パラメータ（`classTable`、`svgfHistory`、`atrousIterations`、`radiusAlphaRef`、`spatial`、`visRay`、`classOverride`）。プロジェクトへは保存しない |

## 5. 主要な関数

### `RtPasses::RenderGi`

`RtGiResult RenderGi(device, shaders, view, in)`

- 入力: G-Buffer 4 枚（t7〜t10）、`RtSceneBindings`、`view.rtResolutionScale`（0.25〜1.0 にクランプ）、`view.rtBounces`、`view.rtFrameIndex`
- 処理: 内部解像度 `gw x gh` の `giRt_`（`R16G16B16A16_FLOAT`）へ `rt_gi.cs` を `(gw+7)/8` x `(gh+7)/8` グループで Dispatch。続けて `view.rtTemporal != 0` なら `Accumulate`、`view.rtSvgf != 0` なら `Denoise`
- 出力: `RtGiResult`。コンパイル失敗や入力欠落では空の結果を返し、合成側は IBL のまま進む
- 書き込み: `giRt_`、`giHist_[HistorySlot(viewKey)]`。テンポラルを切ったフレームは `hasLast = false` にして、再び入れたときに 1spp から積み直す
- 呼び出し元: `DeferredPath::RenderRayTracing`

GI の出力は albedo を掛けない入射放射輝度で、IBL の irradiance と同次元。合成側が `gi * albedo * kD` として使う。

### `RtPasses::Accumulate`

`AccumResult Accumulate(device, shaders, view, in, gw, gh, src, hist, maxHistory, timer)`

- 入力: 1spp の `src`、履歴 `hist`、履歴長の上限 `maxHistory`
- 処理: リサイズなら 3 種 x 2 枚を作り直し `hasLast = false`。`histValid = hasLast && lastSerial + 1 == view.rtViewSerial && prevViewProjValid != 0` を CB（`RtTemporalCB`）へ渡して `rt_temporal.cs` を Dispatch。`useVelocity` は `gbVelocity != nullptr && histValid`
- 出力: 今フレームの `color`、`geom`、`moments` の SRV（`AccumResult`）
- 書き込み: `lastSerial`、`hasLast = true`、`write` の反転
- 呼び出し元: `RenderGi`、`RenderReflection`

履歴の連続性は通番で見る（`RtPasses.cpp` のコメント）。RT を途中で on/off しても履歴は混ざらない。

### `RtPasses::Denoise`

`ID3D11ShaderResourceView* Denoise(device, shaders, view, acc, gw, gh, pp, iterations, sigmaLuma, timer)`

- 処理: `rt_variance.cs` を 1 回（`pp[0]` へ。rgb = 色、a = 分散）。続けて `rt_atrous.cs` を `iterations` 回、刻み幅 `step = 1 << i` で ping-pong
- 出力: 最後に書いた `pp` の SRV。シェーダ未コンパイルなら null（蓄積結果のまま進む）
- `forceSpatial` は `view.rtFreezeSeed != 0` のとき 1。シード凍結中は毎フレーム同じ 1 サンプルを積むので、テンポラルのモーメントから分散が出ない
- 幾何バッファ（法線とカメラ距離）は蓄積パスの副産物なので、テンポラルが off なら動かない

### `RtPasses::RenderShadow`

`ID3D11ShaderResourceView* RenderShadow(device, shaders, view, in)`

- 処理: フル解像度 `R8_UNORM` の `shadowRt_[0]` へ `rt_shadow.cs`（1spp、太陽コーン）。続けて `rt_shadow_filter.cs` を `kRtShadowFilterIterations * 2`（= 2）回。偶数回目が水平、奇数回目が垂直の分離型で、刻み幅は `1 << (i / 2)`
- 出力: 可視率の SRV（1 = 照らされる）。null は走らせられなかったことを示し、ライトパスは CSM のまま進む
- 履歴は持たない

### `RtPasses::RenderReflection`

`RtReflResult RenderReflection(device, shaders, view, in)`

- 処理: (1) `rt_refl.cs` を Dispatch。ReSTIR が on なら reservoir の前フレーム面を t11〜t15 へ、今フレーム面を u1〜u5 へ張る。(2) ReSTIR が on で `rt_refl_restir_spatial.cs` が走れば `RenderRestirSpatial` の出力 `reflRestirRt_` を以降の入力にする。(3) `view.rtTemporal != 0` なら `Accumulate` と `Denoise`
- ReSTIR 履歴の有効条件は `restirOn && slot.hasLast && lastSerial + 1 == rtViewSerial && prevViewProjValid != 0`
- ReSTIR を切ったフレーム、または spatial が走らなかったフレームは `slot.hasLast = false`。on/off を跨いで履歴が混ざらない
- spatial まで通ったときだけ `slot.lastSerial` を更新し、`slot.write` を反転する
- デノイズの設定は ReSTIR が走ったか否かで分かれる。走らなければ履歴長 `kRtReflMaxHistory`（8）、A-Trous `kRtReflAtrousIterations`（2）。走れば `rtReflRestirParams` の値を、それぞれ `[1, 32]`、`[0, 4]` にクランプして使う
- ReSTIR が off のとき、CB `b3` は `on = 0` のまま必ず上げて張る。外すと前フレームの `gRsOn = 1` が残り、トグルを切った次のフレームが ReSTIR 経路を走る（コメントの★）

### `RtPasses::RenderRestirSpatial`

`bool RenderRestirSpatial(device, shaders, view, in, slot, gw, gh)`

- 入力: `rt_refl` が今フレームに書いた reservoir 5 枚（t11〜t15）
- 出力: `reflRestirRt_`（u0 のみ）へ resolve した反射放射輝度
- reservoir を書き戻さない（UAV は u0 の 1 本だけ）。書き戻すと近傍の候補が伝播し、Prop クラスが 40 フレームで画面の 94% を占拠した（ADR-016 の M67f 実測）

### `RtPasses::RenderDebug` / `Blit`

`rtdebug::kGiRaw` から `kReflClass` までは、各パスの結果バッファを `Blit` で `view.rtv` へ貼る。`kBvhHeat`、`kHitNormal`、`kInstanceId`、`kPrimaryClass` だけが `rt_debug.cs` で一次レイを撃つ。一次レイは非ジッタの `projNoJitter` で撃つ（テンポラルが使う `prevViewProj` と出所を揃えるため）。

### その他

| 関数 | 内容 |
|---|---|
| `Init` / `Shutdown` | 定数バッファとサンプラ、ステートを作る。シェーダは読まない（影だけ on でも GI・反射・ReSTIR のコンパイル、fxc 実測で計 6.6 秒を払わないため） |
| `Program` | `AssetID` が空なら `shaders` から読んで埋める。各パスはこれを通す |
| `BindCommon` | `RtSceneCB` と `RtEnvCB`（ライト、空、`rayEps = 0.01`）を b0〜b1 に、シーン SRV 6 本と空キューブを t0〜t6 に張る |
| `UnbindCompute` | t0〜t16、u0〜u5 と CS を外す。ReSTIR の t16 / u5 まで外すこと。伸ばし忘れると SRV と UAV の同時バインドで D3D が片方を黙って外す |
| `EnsureReservoirs` | reservoir を必要時に確保。サイズが変わったら `hasLast = false`、`write = 0` |
| `HistorySlot`（無名名前空間） | `viewKey` からスロット番号を決める |

## 6. 処理の流れ

1 フレームの RT 全体。実装は `DeferredPath::RenderRayTracing`。

```mermaid
sequenceDiagram
    participant D as "DeferredPath"
    participant P as "RtPasses"
    participant G as "GPU"
    D->>D: "RTV を外す (G-Buffer を SRV で読むため)"
    D->>P: "RenderGi"
    P->>G: "rt_gi 1spp"
    P->>G: "rt_temporal 蓄積"
    P->>G: "rt_variance 分散推定"
    P->>G: "rt_atrous x 3"
    D->>P: "RenderShadow"
    P->>G: "rt_shadow 1spp"
    P->>G: "rt_shadow_filter 水平 垂直"
    D->>P: "RenderReflection"
    P->>G: "rt_refl 1spp + 初期 reservoir + temporal 統合"
    P->>G: "rt_refl_restir_spatial (ReSTIR on のみ)"
    P->>G: "rt_temporal / rt_variance / rt_atrous x 2"
    D->>D: "RenderLighting で合成"
```

## 7. アルゴリズム解説

### 7.1 BVH トラバーサル（`RtTraceBlasCpu` と HLSL の `RtTraceBlas`）

TLAS をスタックで下り、インスタンスの葉に着いたらレイを `worldToLocal` でローカルへ移して BLAS を同様に走査する。スタックは固定長 `kRtStackDepth = 32`。1 レイの訪問ノード数は `kRtMaxVisit = 512` で打ち切り、超えたら miss 扱いにする（TDR の保険）。

- スラブテスト（`RtSlabTest`）は `[0, tMax]` で判定する。逆数は `RtSafeInv` で 0 除算を避ける
- 三角形は両面の Möller-Trumbore（`RtRayTri`）
- 子の積み順は `right` を先、`left` を後にする。`left` 先行の DFS で、走査順は固定
- `tMax` を最近ヒットの `t` へ縮めながら進むので、後のノードほど枝刈りされる

BLAS は物理のメッシュコライダー用 BVH（決定論的な median-split、葉あたり 8 三角形）を流用する。新規に書いたのは TLAS だけ（ADR-009）。

### 7.2 拡散 GI

1. G-Buffer の可視点 `P`、法線 `N` から、コサイン重点サンプリング（`RtCosineHemisphere`、pdf = cosθ / π）でレイを 1 本撃つ
2. `RtTraceRadiance` が `rtBounces` 回までバウンスし、ヒット点のマテリアル定数でシェーディングする
3. 出力は入射放射輝度（albedo を掛けない）

乱数は `RtPcg3d` の状態レスハッシュで、シードは `(x, y, frameIndex * 16)`。`rtFreezeSeed` が立つと `rtFrameIndex = 0` 固定になり、同じ条件の 2 回の実行で PNG がバイト一致する。GPU 内で完結しリードバックしないので、ワールドハッシュにもリプレイにも関与しない（ADR-009、ADR-008）。

アルベドを掛けない理由は ADR-009 に書かれている。cosine 重点サンプリングの pdf と、このエンジンが拡散項で 1/π を省く規約が相殺し、throughput がアルベドの積になる。結果として GI は IBL の irradiance と同次元になり、IBL 拡散項を GI で差し替えても明るさに段差が出ない（実測 -0.8%）。

ジオメトリの無い画素（`gbAlbedo.a < 0.5`）と RT を受けない面（`gbMaterial.a < 0.5`）はレイを撃たず 0 を書く。

### 7.3 テンポラル蓄積

履歴 UV は、速度バッファがあれば `prevUv = uv - velocity`（`RtHistoryUv`）、なければ現在の可視点を前フレームの `prevViewProj` で射影する（`RtClipToPrevUv`）。画面外・背面は履歴なし。

再投影が有効かの判定（`RtReprojectValid`）。

- 深度: `|expectedDepth - storedDepth| <= kRtTemporalDepthThreshold * max(expectedDepth, 1e-3)`（0.05）
- 法線: `dot(n, prevN) >= kRtTemporalNormalThreshold`（0.9）

履歴長と混合の重み。

```
len'   = min((valid ? len : 0) + 1, maxLen)      // RtAdvanceHistory
alpha  = 1 / max(len', 1)                         // RtTemporalAlpha
out    = lerp(history, current, alpha)
```

GI の `maxLen` は `kRtTemporalMaxHistory = 32`（下限の重みが約 3%）、反射は `kRtReflMaxHistory = 8`。反射が短いのは、鏡面ほど反射像がカメラ運動で大きく動き、長く積むとラグとして見えるため（`RtTypes.h` のコメント）。

### 7.4 SVGF（分散推定と A-Trous）

分散はテンポラルのモーメントから取る。

```
varSample = max(m2 - m1^2, 0)                  // RtVarianceFromMoments
varEst    = varSample / max(len, 1)            // RtVarianceEstimate (forceSpatial なら割らない)
```

履歴長が `kRtVarianceHistoryMin = 4` 未満の画素は 5x5 の空間推定に落とす。`RtVarianceEstimate` が履歴長で割るのは、N 個の平均の分散が 1/N になるため。SVGF 原論文はサンプル分散をそのまま使うが、それだと収束後もぼけ続けて GI のコンタクト陰影が溶ける（コメント）。

A-Trous は 5x5 の B3 スプライン `(1, 4, 6, 4, 1) / 16`（`RtAtrousKernel`、`kRtAtrousRadius = 2`）を、刻み幅 1、2、4 と倍化しながら `kRtAtrousIterations = 3` 回掛ける。タップの重みは 3 つのエッジ停止関数の積。

| 重み | 式 | パラメータ |
|---|---|---|
| 深度 | `exp(-abs(zc - zq) / tol)`、`tol = sigma * max(zc, 1e-3) * max(tapDist, 1)` | `kRtAtrousSigmaDepth = 0.02` |
| 法線 | `max(dot(nc, nq), 0)^power` | `kRtAtrousSigmaNormal = 64` |
| 輝度 | `exp(-abs(lc - lq) / (sigma * sqrt(var) + 1e-4))` | GI は `kRtAtrousSigmaLuma = 4`、反射は `kRtReflSigmaLuma = 1` |

輝度は Rec.709 係数 `(0.2126, 0.7152, 0.0722)`（`RtLuminance`）。分散でスケールするので、ノイズが乗っている間は緩く均し、収束するとエッジを残す。深度は真の勾配を持たないため、タップが遠いほど許容を広げる相対差で近似する。

反射の反復が GI の 3 回より少ない 2 回なのは、反射像が本物のディテールを持ち、広く均すと像が溶けるため。

### 7.5 RT 影

太陽（最初の平行光）に向けて、見かけ半径 `kRtShadowSunAngleDeg = 0.265` 度の円錐内を立体角に一様にサンプルし（`RtSampleCone`、`RtConeCosMax`）、any-hit で可視率を決める。実測の視直径 0.53 度の半分を使っている（コメント）。

原点オフセットは `RtSurfaceRayEps`、すなわち `max(kRtSurfaceEpsMin, kRtSurfaceEpsRel * 距離)`（既定は 1e-3 と 1e-3）。G-Buffer のワールド座標が半精度（相対誤差 約 5e-4）で、定数だけでは遠景でシャドウアクネが出るため。影と反射で共有する。

テンポラル履歴は持たない。影は動く物体に貼り付くのでゴーストが致命的に見える。太陽コーンが狭く 1spp のノイズが半影の数画素に限られるので、分離型の空間フィルタだけにしている（ADR-009）。

### 7.6 RT 反射

GGX の可視法線分布サンプリング（VNDF、Heitz 2018 JCGT。`RtGgxVndf`）でハーフベクトルを 1 本選び、反射方向へ 1 本撃つ。`alpha = roughness^2`。`alpha = 0` では法線そのものへ退化する。

IBL との混色の重み（`RtReflWeight`）。

```
t      = clamp((roughness - 0.4) / (0.6 - 0.4), 0, 1)
weight = 1 - t^2 (3 - 2t)           // 1 - smoothstep。1 = 反射 100%、0 = IBL 100%
```

`kRtReflFadeStart = 0.4`、`kRtReflMaxRoughness = 0.6`。0.6 を超える roughness ではレイを撃たない。GGX ローブが広がるほど 1spp の分散が増える一方、プリフィルタ IBL との見た目の差は縮むため。反射も demodulated で、IBL と同次元の放射輝度なので混色して段差が出ない。

### 7.7 ReSTIR 反射（ADR-016）

RT 反射へ時空間のサンプル再利用を足す。レイ数は据え置きで、実効サンプル数を上げる。既定は off。off の絵は現行（M46h）とビット一致とされ、golden（`demo_render_rtrefl`、`demo_render_rtgi`）で機械的に確認する運用（ADR-016。ここでは golden の中身は未確認）。

```mermaid
flowchart TD
    A["rt_refl: 自画素の初期サンプルを 1 本撃つ<br>RtReservoirUpdate (M=1)"] --> B["前フレームの reservoir を再投影で取得"]
    B --> C{"再投影は有効か<br>RtReprojectValid"}
    C -->|"無効"| E["初期サンプルのみ"]
    C -->|"有効"| D["RtReservoirMerge<br>w = p̂ * W' * min(M', mCap) * J"]
    D --> F["RtRestirClampM<br>M を mCap へ切り詰め"]
    E --> F
    F --> G["set[write] へ書き出し<br>履歴はこれだけ"]
    G --> H["rt_refl_restir_spatial<br>近傍タップを統合 (既定 off)"]
    H --> I["RtRestirResolve<br>Ls * wSum / (M * lum(Ls))"]
    I --> J["Accumulate と Denoise"]
```

保存するもの。方向ではなくヒット点 `xs` を保存する reconnection 方式。受け側の画素は `L = normalize(xs - P)` を作り直し、自分の V・N・α で target function を評価し直す。方向の再利用だと、借りた瞬間に幾何が嘘になる（ADR-016）。

主要な式（`RtMath.h`）。

| 名前 | 式 |
|---|---|
| target function `RtRestirTargetPdf` | `p̂(y) = lum(Ls) * (VNDF pdf)(L)` |
| VNDF の pdf `RtGgxVndfPdf` | `G1(v) D(h) / (4 (n·v))`（立体角に対する密度）。`alpha` は `kRtRestirAlphaMin = 1e-3` で下から留める |
| 重みの保存 `RtRestirWeight` | `W = wSum / (M * p̂)`。`wSum` ではなく `W` を保存する（統合式が教科書形 `p̂ * W * M * J` のまま書ける） |
| streaming RIS `RtReservoirUpdate` | `wSum += w`、確率 `w / wSum` で採用、`M += mInc` |
| 統合 `RtReservoirMerge` | `w = p̂_q(y') * W' * min(M', mCap) * J`。`J` が `[1/jMax, jMax]`（`kRtRestirJacobianMax = 10`）の外、`w` が 0 か非有限、空 reservoir の候補は棄却し、`M` にも数えない |
| Jacobian `RtRestirJacobian` | `J = (cosθ_to / cosθ_from) * (d_from^2 / d_to^2)`。スカイ（`ns = 0`）は 1 |
| resolve `RtRestirResolve` | `out = Ls * wSum / (M * lum(Ls))`。`scale` を先に求めてから `Ls` に掛ける。`M = 1` では `wSum = lum` で `scale` が厳密に 1.0 になり、`Ls` がビット一致で出る |
| M の切り詰め `RtRestirClampM` | `wSum *= mCap / M`、`M = mCap`。`W` は変わらない（絵は変わらず、次フレームが重く扱う度合いだけが変わる） |
| 半径の縮小 `RtRestirRadiusScale` | `min(1, alpha / ref)`。`ref = kRtRestirRadiusAlphaRef`（= `kRtReflMaxRoughness^2` = 0.36） |
| タップ位置 `RtRestirVogelTap` | `r = radius * sqrt((i + 0.5) / count)`、`θ = i * 2.39996323 + rotation`（黄金角） |

M を数える規則（`RtReservoirMerge` のコメント）。教科書の biased 変種は p̂ = 0 の候補でも M を足すが、それだと W が縮んで暗化する。粗さ 0.10 の鏡面（α = 0.01、ローブ幅 約 1 度）では、半径 8 px の候補の大半が p̂ ≈ 0 になる。このため候補から外したものは M にも数えない。自画素の初期サンプルだけは `RtReservoirUpdate` を直接呼ぶので、w = 0 でも M = 1。

ReflectionClass（反射に映る側の品質クラス）。値の出所は `Material::reflectionClass` で、`RtScene::Update` が `RtInstance.reflectionClass` へ写す。クラスは受け側ではなくヒット側に付く（制御したいのは反射に映る物体だから。ADR-016）。クラス別の既定値（`kRtReflClassTable`）。

| クラス | 番号 | `radiusPx` | `taps` | `mCap` |
|---|---|---|---|---|
| `kRtReflClassHero` | 0 | 2 | 2 | 16 |
| `kRtReflClassCharacter` | 1 | 4 | 4 | 16 |
| `kRtReflClassVehicle` | 2 | 6 | 6 | 24 |
| `kRtReflClassProp` | 3 | 12 | 8 | 32 |
| `kRtReflClassDefault` | 4 | 8 | 4 | 16 |

Hero ほど保守的（主役を遠くの画素から借りると輪郭がにじみ、動くと残像になる）。欠損・範囲外はクランプせず `kRtReflClassDefault` へ落とす。-1 を 0（Hero）に丸めると、打ち間違いが最も保守的で重いクラスに化けるため。`RtSelfTest` が `hero.mCap <= 他 4 クラスの最小` を固定している。

空間再利用（spatial）は既定 off（`RtReflRestirParams::spatial = 0`）。計測では temporal 単独が最良で、spatial を足すとフリッカーが戻った（`RtTypes.h` のコメント。数値は ADR-016）。

## 8. 前提と落とし穴

- **HLSL と C++ の二重定義。** `RtTypes.h` の構造体、定数、`RtMath.h` の式は HLSL と同一でなければならない。サイズは `static_assert`、一部の定数は `tools/check_rules.ps1` の規則 9 が照合する（`kRtStackDepth`、`kRtMaxVisit`、`kRtTemporalMaxHistory`、`kRtAtrousRadius`、`kRtRestirMaxTaps`、`kRtRestirTapSeed`、`kRtReflClassCount` など）。規則 9 は整数しか比べられないので、`kRtRestirAlphaMin` だけは目視で同期する（コメント）。
- **決定論との関係。** RT は描画専用レーンで、sim、ワールドハッシュ、リプレイに関与しない。乱数は GPU 内のハッシュで、スクリーンショットとリプレイ実行では `rtFreezeSeed` で凍結する（ADR-009）。
- **履歴はビュー別。** `kHistorySlots = 4` を `viewKey` で分ける。分けないと SceneView と GameView が履歴を食い合う。連続性は `lastSerial + 1 == rtViewSerial` で判定する。
- **ping-pong の読み書き分離。** 履歴と reservoir は、読む面と書く面が常に別テクスチャ。`R16G16B16A16` / `R32G32B32A32` の typed UAV load は Feature Level 11_0 で保証されないので、読み書きを同じテクスチャで行わない設計にしている（ADR-016）。
- **SRV と UAV の衝突。** `UnbindCompute` を各パスの後に必ず呼ぶ。バインド範囲を伸ばしたら（ReSTIR で t16 / u5 まで）ここも伸ばす。
- **GI と反射のデノイズ用バッファは別。** GI の結果はライトパスまで生きているため、`svgfRt_` と `reflSvgfRt_` を分ける。
- **遅延確保。** reservoir は ReSTIR を一度も使わなければ 1 バイトも取らない。シェーダも初回使用まで読まない。
- **v1 の制限（ADR-009）。** スキンメッシュと半透明は BVH に載らない。二次ヒットはマテリアル定数のみでテクスチャを引けない。ローカルライトの RT 影は無い。鏡の中に鏡は映らない。ADR-009 は「オブジェクトのモーションベクタが無い」と書くが、M55f で `gbVelocity`（G-Buffer RT4）が入り、`RtFrameInputs::gbVelocity` が渡されれば画面速度で履歴 UV を作る。ADR 本文は更新されていない。
- **ReSTIR は biased。** 候補ごとの可視レイは既定 off（光漏れ許容）で、MIS 重みも持たない。

## 9. テスト

CPU ミラーの検証は [`RtSelfTest.cpp`](../../../../../src/Engine/Engine/RayTracing/RtSelfTest.cpp)（Engine 側に置かれている）が行う。スイート名 `rt`、`SelfTestTier::Fast`。内容は [Engine/RayTracing](../../Engine/RayTracing/README.md) を参照。GPU は使わない。

## 10. 関連

- [ADR-009](../../../../adr/ADR-009-hybrid-path-tracing.md)、[ADR-016](../../../../adr/ADR-016-restir-reflection.md)
- [Engine/RayTracing](../../Engine/RayTracing/README.md): `RtScene`（BVH 構築、TLAS、GPU アップロード）と適用範囲の判定
- [Pipeline](../Pipeline/README.md) の [DeferredPath](../Pipeline/DeferredPath.md): `RenderRayTracing` と RT 結果の合成
- [Passes](../Passes/README.md): その他の描画パス
- [PostFx](../PostFx/README.md): RT の後段の画面全体効果
