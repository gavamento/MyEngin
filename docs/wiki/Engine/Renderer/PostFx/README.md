# Renderer/PostFx — ポストエフェクトのチェーン

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Renderer/PostFx/`](../../../../../src/Engine/Renderer/PostFx/) |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) のポストプロセス（M16、M32d、M43b、M44、M55d）と M78 / M109 の節、[ADR-043](../../../../adr/ADR-043-look-window.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

HDR で描かれたシーンを、画面全体の効果を掛けながら LDR の最終出力へ解決する。次を受け持つ。

- 組み込みのエフェクトの実行と順序: TAA、DoF、モーションブラー、自動露出、ブルーム、ゴッドレイ、トーンマップ、カラーグレーディング、FXAA
- サイズ別の中間ターゲットの管理（`PostProcess::Target`）
- カメラ別の設定のマージ（`MergeCameraPostFx`）
- プロジェクト側のユーザーポストの挿入と、`*.fxstack.json` の文書の管理
- ポスト数式の CPU ミラー（`PostFxMath.h`）

次は受け持たない。

- G-Buffer の生成とライティング → [Pipeline](../Pipeline/README.md)
- RT の GI・影・反射のデノイズ → [RayTracing](../RayTracing/README.md)（別のテンポラル蓄積）
- `TaaPass` の本体、`GroupMaskPass` → [Passes](../Passes/README.md)。ここでは呼び出し順と式だけを書く
- ユーザーのコンピュートシェーダ（`ProjectComputeRunner`）→ [Compute](../Compute/README.md)

ポストプロセスは描画専用で、ワールドハッシュには一切関与しない（`PostProcess.h` のコメント）。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`PostProcess.h`](../../../../../src/Engine/Renderer/PostFx/PostProcess.h) / [`.cpp`](../../../../../src/Engine/Renderer/PostFx/PostProcess.cpp) | `PostProcess`。`Resolve` がチェーン全体を回す。`MergeCameraPostFx`、`CameraPostFxFromSettings` |
| [`PostFxMath.h`](../../../../../src/Engine/Renderer/PostFx/PostFxMath.h) | HLSL と同一式の純関数（深度線形化、フォグ、LUT、ヒストグラム bin、CoC、太陽の画面位置、再投影、カメラジッタ、速度、TAA） |
| [`ProjectEffectRunner.h`](../../../../../src/Engine/Renderer/PostFx/ProjectEffectRunner.h) / [`.cpp`](../../../../../src/Engine/Renderer/PostFx/ProjectEffectRunner.cpp) | ユーザーポストの登録と実行、`EnginePostCB`。詳細は [fxstackとユーザーポスト.md](fxstackとユーザーポスト.md) |
| [`GroupMaskComposite.h`](../../../../../src/Engine/Renderer/PostFx/GroupMaskComposite.h) / [`.cpp`](../../../../../src/Engine/Renderer/PostFx/GroupMaskComposite.cpp) | グループ付きポストのマスク膨張と合成 |
| [`FxStackAsset.h`](../../../../../src/Engine/Renderer/PostFx/FxStackAsset.h) / [`.cpp`](../../../../../src/Engine/Renderer/PostFx/FxStackAsset.cpp) | `*.fxstack.json` の型、読み書き、検証 |
| [`FxStackLibrary.h`](../../../../../src/Engine/Renderer/PostFx/FxStackLibrary.h) / [`.cpp`](../../../../../src/Engine/Renderer/PostFx/FxStackLibrary.cpp) | fxstack 文書の GUID 別台帳（未保存の文書を持つ） |
| [`ProjectFxStackPolicy.h`](../../../../../src/Engine/Renderer/PostFx/ProjectFxStackPolicy.h) | 注入の可否、実効 fxStack、再読み込みの判定 |
| [`CameraFxState.h`](../../../../../src/Engine/Renderer/PostFx/CameraFxState.h) | カメラ別の fxstack パスの上書き状態 |
| [`FxStackSelfTest.h`](../../../../../src/Engine/Renderer/PostFx/FxStackSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/PostFx/FxStackSelfTest.cpp) | fxstack のテスト |
| [`ProjectEffectRunnerSelfTest.h`](../../../../../src/Engine/Renderer/PostFx/ProjectEffectRunnerSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/PostFx/ProjectEffectRunnerSelfTest.cpp) | ランナーのテスト |
| [`StandardPostSelfTest.h`](../../../../../src/Engine/Renderer/PostFx/StandardPostSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/PostFx/StandardPostSelfTest.cpp) | 共通 CB と標準ポスト 12 本のテスト |

分割ページ。

| ページ | 内容 |
|---|---|
| [エフェクトのアルゴリズム.md](エフェクトのアルゴリズム.md) | TAA、DoF、モーションブラー、自動露出、ブルーム、ゴッドレイ、トーンマップ、FXAA の式 |
| [fxstackとユーザーポスト.md](fxstackとユーザーポスト.md) | fxstack 文書、台帳、ランナー、グループマスク、注入のポリシー、テスト |

## 3. 全体図（チェーンの順序）

`PostProcess::Resolve` が実行する順序。実線はデータの流れで、各段の条件が満たされないときはその段を飛ばす。

```mermaid
flowchart TD
    S["t.scene<br>HDR シーン"] --> TAA["1 TAA<br>履歴面へ出力"]
    TAA --> DOF["2 DoF<br>sceneB へ"]
    DOF --> MB["3 モーションブラー"]
    MB --> AE["4 自動露出<br>露出バッファ更新"]
    AE --> BL["5 ブルーム<br>bloomA"]
    BL --> GR["6 ゴッドレイ<br>godA"]
    GR --> CB["7 BeforeTonemap<br>コンピュート → ポスト"]
    CB --> TM["8 トーンマップ<br>+ブルーム +ゴッドレイ +グレーディング"]
    TM --> FX["9 FXAA"]
    FX --> CA["10 AfterTonemap<br>コンピュート → ポスト"]
    CA --> DST["dst (LDR)"]
```

順序の理由（`Resolve` のコメント）。

| 位置 | 理由 |
|---|---|
| TAA が先頭 | ボケや速度スミアを掛けた後の絵を積むと履歴が二重にぼやけるため、素の HDR に先に解決する。出力は `TaaPass` 内の履歴面で、`t.scene` へは書き戻さない（全画面コピーが 1 回要るのと、次フレームの読み元を汚さないため） |
| DoF がブルームの前 | ボケた高輝度が自然にブルームする |
| 自動露出がブルームの前 | bright-pass のしきい値判定が今フレームの露出を読む。後だと 1 フレーム遅れの露出を掴む |
| 露出がブルーム加算の後 | トーンマップが `(scene + bloom + godray) * exposure` と一括で掛ける。シーンだけに掛けるとブルームとゴッドレイが露出と連動しない |
| `BeforeTonemap` は AE / ブルーム / ゴッドレイの後 | spec §4.1 の挿入点。コンピュートを先に走らせて UAV を確保してから、ポストが SRV として参照する |
| `AfterTonemap` はトーンマップと FXAA の後 | LDR 空間に挿入する |

モーションブラーは DoF の出力と `t.scene` の間で ping-pong する。DoF が走れば出力先は `t.scene`、走らなければ `t.sceneB`。

## 4. 主要な型

### `PostProcess::Settings`

グローバルな設定。カメラ別の値は `MergeCameraPostFx` が上書きする。既定値は「無効 = 従来の見た目」になるよう揃えてある。

| メンバー | 型・既定 | 意味 |
|---|---|---|
| `tonemap` | `int` = 1 | 0 = passthrough、1 = ACES、2 = Reinhard |
| `exposure` | `float` = 1.0 | トーンマップ前の露出倍率 |
| `bloomThreshold` / `bloomIntensity` / `bloom` | 1.0 / 0.6 / true | ブルームのしきい値（露出後の輝度）、合成強度、有効 |
| `fxaa` | `bool` = true | FXAA |
| `applyGamma` | `bool` = true | linear から sRGB の OETF。カメラ別の上書きでも base のまま維持する |
| `chromAberration` / `vignetteIntensity` / `vignetteRadius` | 0 / 0 / 0.75 | 色収差（UV スケール）、周辺減光 |
| `saturation` / `contrast` / `colorFilter` | 1 / 1 / (1,1,1,1) | カラーグレーディング |
| `godrayIntensity` / `godrayDecay` | 0 / 0.95 | ゴッドレイ（0 = off）、タップ毎の減衰 |
| `lutTexture` / `lutIntensity` / `lutSRV` | | LUT。`lutSRV` は描画専用で、`RenderSystem` がマージ後に解決して埋める |
| `autoExposure` / `aeSpeed` / `aeMin` / `aeMax` | 0 / 3.0 [1/s] / 0.25 / 4.0 | 自動露出 |
| `aeInstant` | `bool` = false | Settings 専用。`Merge` は base を維持。`EngineLoop` が `--replay-verify` / `--replay-record` / `--screenshot` 時に true にして、1 フレーム収束で決定的なスクリーンショットを成立させる |
| `dofFocusDistance` / `dofFocusRange` / `dofMaxRadius` | 10 / 5 / 0 | DoF（ビュー空間 z、最大ボケ半径は px。0 = off） |
| `motionBlurIntensity` / `mbMaxPixels` | 0 / 16 | モーションブラー（0 = off。SceneView は強制 0）、速度クランプ（px） |
| `taaOn` / `taaFeedback` | 0 / 0.9 | TAA。Deferred のみ。履歴の残し率 [0, 0.95] |

### `PostProcess::Target`

解像度キーの中間ターゲット群。`Acquire(device, width, height)` がサイズ別に返す。キャッシュは `cache_`（先頭へ寄せる簡易 LRU、最大 `kMaxEntries = 4`。Scene View / Game View / バックバッファの想定）。キー `key = (width << 32) | height`。

| メンバー | 形式・解像度 | 用途 |
|---|---|---|
| `scene` | `R16G16B16A16_FLOAT`、フル | HDR シーン（color のみ。深度はシーン側の `target.dsv` を共有） |
| `bloomA` / `bloomB` | 同、半分 | ブルーム（bright / 最終、ping-pong） |
| `ldr` | `R8G8B8A8_UNORM`、フル | FXAA の入力（トーンマップ結果） |
| `distort` | `R16G16_FLOAT`、フル | 歪みバッファ（UV オフセット加算先） |
| `godA` / `godB` | 同半分 `R16G16B16A16_FLOAT` | ゴッドレイ（`bloomA/B` は bloom 結果の保持中なので流用不可） |
| `sceneB` | フル HDR | DoF（とモーションブラー）の書き先 |
| `dofA` / `dofB` | 半分 HDR | DoF のプリフィルタ結果とギャザー結果 |
| `userPostA` / `userPostB` | フル HDR | `BeforeTonemap` のユーザーポスト ping-pong |
| `userPostLdr` | フル `R8G8B8A8_UNORM` | `AfterTonemap` のための LDR 中間 |
| `histBuf` ほか | 構造化バッファ | 自動露出のヒストグラム（256 要素の `uint32`）。解像度別 |
| `exposureBuf` ほか | 構造化バッファ | 露出倍率 1 要素。`Resolve` が `viewKey` 別の履歴から差し込む（解像度キャッシュには所有させない） |

`Target` の生成に失敗した項目が 1 つでもあれば `Acquire` は null を返す。

### `PostProcess` のその他のメンバー

| メンバー | 意味 |
|---|---|
| `taa_` | `TaaPass`。`Init` で一緒に立ち上げる（遅延ではない） |
| `exposure_[4]` | 露出のバッファ履歴。`viewKey` 0 はプレビュー（持続しない）、1〜3 はビュー別。`ExposureHistory` は `buffer`、`uav`、`srv`、`lastSerial`、`hasLast` |
| `cb_`、`brightCB_` ほか | 各パスの定数バッファ。構造体は `PostProcess.cpp` の無名名前空間（`PostFxCB` = 80 B、`BrightCB`、`BlurCB`、`FxaaCB`、`GodrayMaskCB`、`GodrayBlurCB`、`HistCB`、`AeReduceCB`、`DofCB`、`MotionBlurCB` = 160 B）。HLSL の cbuffer と一致させる |
| `resolveTimer_` | `Resolve` 全体の GPU 時間（ProfilerWindow の "postfx" 行） |

## 5. 主要な関数

### `PostProcess::Resolve`

`void Resolve(device, shaders, Target& t, dst, width, height, const Settings& s, const RenderView& view, bool distortionActive, ProjectEffectRunner* runner, ProjectComputeRunner* computeRunner)`

- 入力: `t.scene` に描かれた HDR シーン、設定、`RenderView`（深度 SRV、太陽、`view` / `proj`、前フレーム行列、速度 SRV、`viewKey`、`viewFrameIndex`）、歪みが描かれたか、ユーザーポストとコンピュートのランナー（null で従来と同一）
- 処理: 第 3 節の順序。トーンマップ用の定数バッファ `PostFxCB` に設定を詰め、t0 = シーン、t1 = ブルーム、t2 = 歪み、t3 = ゴッドレイ、t4 = LUT、t5 = 露出 を張って `Draw(3)`
- 出力: `dst`（LDR の RTV）
- 書き込み: `t` の各中間ターゲット、`exposure_[viewSlot]`（露出の初期化と `lastSerial`）、TAA の履歴
- 呼び出し元: `RenderSystem`（`postFx_.Resolve`）。直前に `BeforePost` のコンピュートが走る
- 失敗時: トーンマップのシェーダが無効、または `dst` が null なら何もせず戻る（呼び出し側は既に HDR へ描画済み）

各エフェクトの無効条件はそのエフェクトの節（[エフェクトのアルゴリズム.md](エフェクトのアルゴリズム.md)）。無効なエフェクトは対応する SRV を null にし、トーンマップの定数（`bloomIntensity`、`godrayEnabled`、`autoExposure`、`lutIntensity`）を 0 にする。これで、無効時の絵は従来とビット同一になる（コメントの「null = 従来とビット同一」）。

露出の履歴: `viewSlot = viewKey < 4 ? viewKey : 0`。`viewSlot == 0`、履歴なし、`lastSerial + 1 != view.viewFrameIndex` のいずれかなら露出を 1.0 に初期化する。

### その他

| 関数 | 内容 |
|---|---|
| `Init(device, shaders)` | シェーダ、定数バッファ、ステート、`TaaPass` を作る |
| `Acquire` | サイズ別ターゲットの取得（上記） |
| `MergeCameraPostFx(base, comp)` | `base`（グローバル）に `CameraPostFxComponent` の値を上書きした `Settings` を返す純関数。`applyGamma` と `aeInstant` は base のまま。`tonemapMode` が 0〜2 の外なら 1（ACES）、`exposure` が負なら 0、`aeSpeed` が負・NaN なら 0（`hist_reduce` の `exp(-speed/60)` が発散しないため。M93c） |
| `CameraPostFxFromSettings(s)` | 逆向き。`MergeCameraPostFx(s, 戻り値)` が `s` と同じ値になる。ルック窓が、`CameraPostFx` の無いカメラの試しの初期値に使う。`Settings` に無い項目（SSAO / SSR / フロクセル / `fxStack`）は既定値のまま |

## 6. 処理の流れ

```mermaid
sequenceDiagram
    participant RS as "RenderSystem"
    participant PP as "PostProcess"
    participant TA as "TaaPass"
    participant ER as "ProjectEffectRunner"
    participant GPU as "GPU"
    RS->>RS: "MergeCameraPostFx で Settings 決定"
    RS->>PP: "Acquire(width, height)"
    RS->>GPU: "BeforePost コンピュート"
    RS->>PP: "Resolve"
    PP->>TA: "Run (taaOn のとき)"
    PP->>GPU: "DoF → モーションブラー → 自動露出 → ブルーム → ゴッドレイ"
    PP->>ER: "RunPasses BeforeTonemap"
    PP->>GPU: "トーンマップ (+ FXAA)"
    PP->>ER: "RunPasses AfterTonemap"
    ER->>GPU: "dst へ出力"
```

## 7. 前提と落とし穴

- **描画専用。** ポストはワールドハッシュにも sim にも関与しない。自動露出は GPU 内で完結しリードバックしない。`aeInstant` はスクリーンショットとリプレイの検証で収束を 1 フレームにするための設定。
- **履歴は `viewKey` 別。** TAA の履歴、自動露出のバッファ、RT の履歴は、いずれも SceneView と GameView が混線しないよう `viewKey`（0 = AssetPreview、1 = runtime、2 = SceneView、3 = GameView）で分ける。`PostProcess::Target` の LRU（解像度キー）には載せない。
- **SRV と RTV の衝突。** 入力 SRV を読むパスは先に RTV を外す。深度 SRV は直後に必ず外す（次フレームの DSV バインドとの衝突を避ける）。露出バッファは CS の UAV とトーンマップの SRV を兼ねるので、UAV の解除と SRV の解除を忘れると次フレームで衝突する。
- **ジッタと TAA は同時に on/off。** 片方だけだと画面が半ピクセル揺れるだけになる。ジッタの有無は `RenderSystem` が判定し、`RenderView::taaEnabled` に載る。
- **TAA は Deferred のみ。** 画面速度が GBuffer RT4 にしかないため（v1 の制限）。
- **`applyGamma = false` や `enablePostFx = false`。** 後者は HDR 配管をバイパスするため OETF も掛からず、ガンマ補正の無い見た目になる（`Settings` のコメント）。
- **OETF は指数 2.2 の近似**で、厳密な sRGB 曲線ではない（`postfx_tonemap.hlsl`）。
- **浮動小数点。** 全構成で `/fp:precise`（AGENTS.md 第 4 章）。HLSL の式との差は手で同期する（第 9 節の表は [エフェクトのアルゴリズム.md](エフェクトのアルゴリズム.md)）。
- **ユーザーポストの上限と失敗時の挙動。** 8 パス、失敗したシェーダはマゼンタで代替描画する。詳細は [fxstackとユーザーポスト.md](fxstackとユーザーポスト.md)。

## 8. 仕様書・ADR との関係

- ADR-043 は、エディタ視界の既定ではユーザーポストを注入しないという M78 §4.1 #5 の例外（ルックを要求したビュー）を定める。`ShouldInjectProjectFxStack` が実装。
- 他に、このフォルダの設計を直接定める ADR は確認できなかった。ポストの設計は engine_spec.md の各マイルストーンの節とソースのコメントが根拠。

## 9. テスト

3 つのスイートは [fxstackとユーザーポスト.md](fxstackとユーザーポスト.md) の第 9 節に一覧する。`PostFxMath.h` の式の CPU 側は、`RenderSelfTest`（`src/Engine/Renderer/` の別フォルダ。TAA、モーションブラー、ヒストグラムなど）が検証する（`PostFxMath.h` と `postfx_motionblur.hlsl` のコメントによる。この文書では `RenderSelfTest` の中身を確認していない）。

## 10. 関連

- [エフェクトのアルゴリズム.md](エフェクトのアルゴリズム.md)、[fxstackとユーザーポスト.md](fxstackとユーザーポスト.md)
- [Pipeline](../Pipeline/README.md): [DeferredPath](../Pipeline/DeferredPath.md)（G-Buffer と画面速度の生成）、[RenderTypes](../Pipeline/RenderTypes.md)（`RenderView`）
- [Passes](../Passes/README.md): [スクリーンスペース](../Passes/スクリーンスペース.md)、`TaaPass`、`GroupMaskPass`
- [RayTracing](../RayTracing/README.md)
- [Compute](../Compute/README.md)、[Shader](../Shader/README.md)
