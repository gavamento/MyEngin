# Engine/Demo — ショーケースシーンと起動シーンの用意

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Demo/`](../../../../../src/Engine/Engine/Demo/)（20 ファイル、約 8,000 行） |
| 層 | Engine |
| 関連する資料 | 背景は `docs/history/engine-core.md` の「DemoContent.cpp / DemoContent.h — ショーケースの存在理由と配置」（ヘッダのコメントが参照。本稿では内容を未確認）、検証は [`AGENTS.md`](../../../../../AGENTS.md) 第 7 章、[`docs/test_checklists.md`](../../../../test_checklists.md) |
| 確認したコミット | `2863e97` |

本稿は個々のデモの中身ではなく、構造、デモの足し方、検証での使われ方を扱う。

## 1. 役割

「機能が画と決定論ハッシュに出る被写体」をコードから組むシーン群である。エンジンの機能ごとに 1 本ずつ用意し、次の 3 つの用途に使う。

| 用途 | 仕組み |
|---|---|
| リプレイ照合（決定論） | `tools/replay_verify.bat` が `--*-demo` で記録・再生し、Debug と Release、ジョブ数あり / なしでワールドハッシュを突き合わせる |
| 画像のゴールデン | `tools/shot_verify.bat` が `--*-demo` で撮影して基準画像と比べる |
| 目視確認と性能計測 | エディタで `--*-demo` を付けて開く。`--render-bench-demo` などは `--render-stats-dump` と組み合わせて数を比べる |

受け持たないこと。

- 各機能の実装。デモは機能を呼ぶだけ（例: [Feel](../Feel/README.md)、[Disturbance](../Disturbance/README.md)、[Particles](../Particles/README.md)、[Vfx](../Vfx/README.md)）。
- コマンドライン解釈の全体。`--*-demo` の行を `FindShowcase` で引くところだけを担当する（呼び出し元は §5）。

## 2. 構成ファイル

| ファイル | 行数 | 役割 |
|---|---|---|
| [`DemoContent.h`](../../../../../src/Engine/Engine/Demo/DemoContent.h) | 217 | 公開契約。`Register*Content` / `Build*Scene` の宣言と、ショーケース共通の規約のコメント |
| [`DemoContent.cpp`](../../../../../src/Engine/Engine/Demo/DemoContent.cpp) | 991 | 既定デモ（`BuildDemoScene`）、`RegisterDemoContent`、`RegisterAssetLibraries`、`DemoGroundTextureExists`、共有ヘルパーの定義、2D デモ（`BuildTwoDShowcaseScene`、`BuildCulling2DShowcaseScene`） |
| [`DemoContentInternal.h`](../../../../../src/Engine/Engine/Demo/DemoContentInternal.h) | 19 | `DemoContent*.cpp` だけが include する内部ヘッダ。`AttachScriptIfRegistered`、`FindPhysMat` |
| [`DemoContentAi.cpp`](../../../../../src/Engine/Engine/Demo/DemoContentAi.cpp) | 541 | `--nav-demo`、`--perception-demo`、`--bt-demo` |
| [`DemoContentAnimation.cpp`](../../../../../src/Engine/Engine/Demo/DemoContentAnimation.cpp) | 222 | `--parts-demo`、`--anim-demo` |
| [`DemoContentAudio.cpp`](../../../../../src/Engine/Engine/Demo/DemoContentAudio.cpp) | 547 | `--acoustic-demo`、`--modal-demo` |
| [`DemoContentCompute.cpp`](../../../../../src/Engine/Engine/Demo/DemoContentCompute.cpp) | 88 | `--compute-demo` |
| [`DemoContentFeel.cpp`](../../../../../src/Engine/Engine/Demo/DemoContentFeel.cpp) | 105 | `--feel-demo` |
| [`DemoContentField.cpp`](../../../../../src/Engine/Engine/Demo/DemoContentField.cpp) | 698 | `--field-demo`、`--fog-noise-demo`、`--fog-kick-demo` |
| [`DemoContentFlow.cpp`](../../../../../src/Engine/Engine/Demo/DemoContentFlow.cpp) | 406 | `--flow-demo`、`--local-demo`、`--net-demo` |
| [`DemoContentPhysics.cpp`](../../../../../src/Engine/Engine/Demo/DemoContentPhysics.cpp) | 1135 | `--physics-demo`、`--joint-demo`、`--fracture-demo` |
| [`DemoContentRender.cpp`](../../../../../src/Engine/Engine/Demo/DemoContentRender.cpp) | 1047 | `--rt-demo`、`--render-demo`、`--terrain-demo`、`--render-bench-demo`、`--render-bench-unique-demo`、`--culling-demo`、`--culling-distance-demo` |
| [`DemoContentUi.cpp`](../../../../../src/Engine/Engine/Demo/DemoContentUi.cpp) | 952 | `--ui-demo`、`--ui-text-demo`、`UiDemoScriptInput` |
| [`DemoContentVfx.cpp`](../../../../../src/Engine/Engine/Demo/DemoContentVfx.cpp) | 500 | `--fog-demo`、`--particle-demo` |
| [`ShowcaseScenes.h`](../../../../../src/Engine/Engine/Demo/ShowcaseScenes.h) / [`.cpp`](../../../../../src/Engine/Engine/Demo/ShowcaseScenes.cpp) | 39 / 135 | `--*-demo` フラグの表 `kShowcases` と引く関数 |
| [`StartScene.h`](../../../../../src/Engine/Engine/Demo/StartScene.h) / [`.cpp`](../../../../../src/Engine/Engine/Demo/StartScene.cpp) | 51 / 139 | 起動シーンの用意（Runtime とヘッドレス共通） |
| [`TwoDDemoSelfTest.h`](../../../../../src/Engine/Engine/Demo/TwoDDemoSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Demo/TwoDDemoSelfTest.cpp) | 16 / 236 | `--2d-demo` の不変量とハッシュの回帰テスト |

`DemoContent.cpp` を領域ごとの翻訳単位に分けたのが `DemoContent*.cpp` である（M93g、`DemoContentInternal.h` のコメント）。

## 3. 全体図

```mermaid
flowchart TD
    CLI["コマンドライン<br>--rt-demo など"] --> FIND["FindShowcase<br>kShowcases の行"]
    FIND --> PICK["PickShowcase<br>複数指定は表の上が勝つ"]
    PICK --> PSS["PrepareStartScene"]
    PSS --> REG["RegisterDemoContent<br>RegisterAssetLibraries<br>Register*ShowcaseContent"]
    REG --> EX{"保存先にシーンがある"}
    EX -->|"はい"| LOAD["LoadFromFile"]
    EX -->|"いいえ"| BLD["row.build<br>Build*ShowcaseScene"]
    LOAD --> NORM["Save と Load で<br>EntityID を正規化"]
    BLD --> NORM
    NORM --> USE["Editor / Runtime / HeadlessSim<br>→ replay_verify / shot_verify"]
```

## 4. 主要な型

### `ShowcaseDef`（`ShowcaseScenes.h`）

| 欄 | 意味 |
|---|---|
| `flag` | `L"--rt-demo"` など |
| `inAssets` | true なら `<assets>\` 相対、false なら作業ディレクトリ相対（`cache\`） |
| `scenePath` | 保存先。在ればロードする先でもある |
| `prepare` | ロードの前に呼ぶ（`nullptr` = 何もしない）。現状は `--flow-demo` の `EnsureFlowShowcaseScenes` だけ |
| `build` | ファイルが無いときに組む（`nullptr` = 組まない） |
| `editorOnly` | Runtime には無いフラグ（`--parts-demo`、`--flow-demo`） |

### `ShowcaseOptions`

`terrainLodDistance`（`--terrain-lod`）、`terrainSkirtDepth`（`--terrain-skirt`）、`twoDNight`（`--2d-night`）、`twoDStress`（`--2d-stress`）、`renderBenchScale`（`--render-bench-scale`、1..32）。値を取らない組み立て関数は `BuildPlain<&Build...>` テンプレートで表の型へ合わせる。

### `DemoContentQuery` / `StartSceneOptions`（`StartScene.h`）

`DemoContentQuery` は「デモ用の内容（デモ材質の登録とデモシーンの生成）を使うか」を決める入力: `hasProject`、`showcaseRequested`、`startContent`、`sceneExists`、`demoTextureExists`。`StartSceneOptions` は `scenePath`（`--scene`）、`showcase`（表の行）、`showcaseOptions`、`runShowcasePrepare`（Editor は真、Runtime は偽）。

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `FindShowcase(flag, editor)` | 表を線形に引く。`editor = false` なら `editorOnly` の行を飛ばす → 行または `nullptr` | `EditorMain.cpp`、`ServerMain.cpp`、一部の SelfTest |
| `PickShowcase(current, candidate)` | `--*-demo` を複数渡したとき、表の位置が小さい（上の）行を選ぶ。渡した順ではない | 同上 |
| `ShowcaseScenePath(def, assetsRoot)` | `inAssets` に応じて保存先の実パスを返す | `PrepareStartScene` |
| `ListShowcases()` | 表を表の順に返す。`--dump-index` が索引へ書く読み取り専用の列挙 | `EngineIndexDump.cpp` |
| `UsesDemoContent(query)` | `Demo` なら真、`Empty` なら偽、`Unspecified` は「開くシーンもデモの地面テクスチャも無い」ときだけ偽。保存済みシーンはデモ材質を名前で参照しうるため、シーンがあれば登録を続ける | `ProjectUsesDemoContent` |
| `PrepareStartScene(ctx, options)` | §6 | `RuntimeMain.cpp`、`HeadlessSim.cpp`（Editor は自前の `OnStart`） |
| `RegisterDemoContent(ctx)` | デモ用のメッシュ、マテリアル、モデルを登録（Editor と Runtime 共用）。AssetID の解決が目的で、エンティティは作らない | `EditorApp.cpp`、`PrepareStartScene` |
| `RegisterAssetLibraries(ctx)` | `assets\` 以下の資産（JSON 資産、音声、モデル）を各ライブラリへ登録。対象の拡張子は `DemoContent.cpp` の分岐が正本（ヘッダのコメント）。エンティティは作らない | `EditorApp.cpp`、`PrepareStartScene` |
| `BuildDemoScene(ctx, perfRate, perfMax)` | 既定デモ（spinner、パーティクル、スクリプト）。シーンファイルが無いときだけ。`perfRate > 0` でパーティクル放出数を上書き（性能計測） | `PrepareStartScene`、エディタ |
| `BuildEmptyStartScene(ctx)` | カメラ（高さ 7、後ろ 16、ピッチ 18 度）と太陽（ピッチ 50、ヨー -30 度）だけの開始シーン。デモを使わないプロジェクト用 | `PrepareStartScene` |
| `AttachScriptIfRegistered(w, e, name)` | `ComponentRegistry` に登録されていれば付ける。GameLogic.dll が焼けていなければ何もしない（シーンの組み立ては止まらない） | 各 `DemoContent*.cpp` |
| `FindPhysMat(name)` | 名前で `.physmat` を引く。未登録なら未割当の AssetID | 同上 |
| `UiDemoScriptInput(tick, lane0)` | `--ui-demo-input` の入力台本。tick だけの純関数で、マウス位置、左ボタン、キーを置き換える | 入力レーン |

## 6. 処理の流れ: `PrepareStartScene`

1. `forward_lit` を読み込む。
2. シーンのパスを決める。`--scene` が空でショーケースがあれば `ShowcaseScenePath`、無ければ `ResolveStartScenePath`（マニフェスト、`boot_scene.json`、`main.scene.json` の順、`Project.h`）。
3. `ProjectUsesDemoContent` が真なら `RegisterDemoContent`。続けて `RegisterAssetLibraries`（`.prefab` / `.anim`）。
4. デモを使うなら、全ショーケースの材質を**無条件で**登録する（`RegisterRtShowcaseContent`、`RegisterFogShowcaseContent` など 13 本）。`--scene` で保存済みショーケースを直接開く経路でも実体が揃うようにするため。フラグでゲートすると、使わない側の材質が常に欠落する（コメント M50a）。
5. `runShowcasePrepare` なら `prepare`。
6. 保存先にファイルがあれば `SceneSerializer::LoadFromFile`、`Prefab::RefreshNonOverridden`、`PreloadFractureAssets`。無ければ `build`、さらに無ければ（デモ使用時）`BuildDemoScene`、デモ不使用なら `BuildEmptyStartScene`。
7. `SaveToJson` → `LoadFromJson` を 1 回通して EntityID を正規化する。Editor の `PlayModeController::Play` と同じ手順で、Editor で録った `.rep` と初期状態を決定論的に一致させる（M8 規約）。

## 7. デモの足し方

下記は `DemoContent.h`、`ShowcaseScenes.cpp`、`StartScene.cpp` のコメントから読み取れる手順である。

1. 近い領域の `DemoContent*.cpp` に `Build〈名前〉ShowcaseScene` 関数（引数は `EngineContext&`） を書く。材質やテクスチャが要るなら `Register〈名前〉ShowcaseContent` 関数 も書く。接頭辞は衝突しない名前にする（既存: `rdemo_`、`tdemo_`、`pdemo_`、`jdemo_`、`fdemo_`、`vdemo_`、`adem_`、`mdemo_`、`mp_`、`duel_`、`flow_`）。
2. `DemoContent.h` に宣言を足す。
3. `ShowcaseScenes.cpp` の `kShowcases[]` に 1 行足す。保存先は原則 `cache\xxx_showcase.scene.json`、`inAssets = false`。引数を取るなら `BuildTerrain` のような薄いラッパーを書く。
4. 材質を使うなら、`PrepareStartScene` の登録列（`Register*ShowcaseContent`）へ追記する。**保存済みシーンをロードする経路でも AssetID を解決できるよう、シーンを組まない場合でも呼ぶ**（ヘッダの規約）。
5. 検証へ載せる。リプレイなら `tools\replay_verify.bat` の `:job_xxx` と `:diagnose` の行、画像なら `tools\shot_verify.bat` の `:shot`。どちらも `.bat` の中身はここでは未確認の部分が多いので、既存の行を倣う。
6. ファイルを足したら `tools\gen_project_files.ps1`（`AGENTS.md` 第 7 章）。

守る規約（`DemoContent.h` のコメント）。

- **既定デモ（`BuildDemoScene`）は `golden.rep` の入力そのもの**。エンティティを足すと per-tick のワールドハッシュが変わるので、新しい被写体は必ず別関数（別シーン）にする。既存の golden も動かさない。
- メッシュは builtin、マテリアルは名前キー、物理マテリアルは名前で引いた `.physmat` で組む（チェックアウト非依存。`.physmat` の AssetID を絶対パスから組まない）。
- 既存デモは「後続の検証は物を**末尾へ足す**」（生成順を変えない）と書いている（`--culling-demo` など）。CPU 粒子の乱数ストリームは生成順に依存するため（`--field-demo`）。
- `GameLogic.dll` のスクリプト（`Rotator`、`WavePinger`、`ZTwoDHero`、`NavDemoDriver` など）に頼るデモは、DLL が焼けていないと動かないか golden が静かに変わる。`AttachScriptIfRegistered` は型が無ければ黙って付けないだけなので、気づく仕掛けは別（ハッシュ被覆が消える）。

## 8. 前提と落とし穴

- **`cache\` の行はコードから毎回組む**。保存先が専用なのは、Ctrl+S されても既定デモシーン（`main.scene.json` = `golden.rep` の入力）を潰さないため。保存済みが残っていると `exists()` 側へ落ちるので、`shot_verify` / `replay_verify` は撮影・記録の前に消している（`ShowcaseScenes.cpp`、`StartScene.cpp` のコメント）。
- **`--flow-demo` の保存先は `assets\scenes\`**。遷移が `LoadScene("scenes/flow_*.scene.json")` の assets 相対解決なので `cache\` に置けない。`EnsureFlowShowcaseScenes` が無いときだけ書く（生成物は gitignore、正本はコード）。呼んだ後の `ctx.scene` は空。
- **座標と台本の対**: `UiDemoScriptInput` の押す点は `BuildUiShowcaseScene` の配置と対。ウィジェットを動かしたら台本も直す。押す点が外れても replay は緑のまま、被覆だけが黙って消える（ヘッダのコメント）。
- **決定論に載せない値**: `--net-demo` の HUD が読む `NetLocalPlayer` / `NetPingMs` / `NetRollbackCount` は機種依存の値で、`UIElement`（NoHash）にしか書かない。sim 状態へ書くと 2 台のワールドハッシュが割れる。
- **資産をメモリ上で焼くデモ**: `--fracture-demo`（`fracture://demo_*`）、`--nav-demo` / `--bt-demo`（`nav://demo`、`nav://bt-demo`）。Debug と Release が独立に焼いて replay が一致すること自体が、焼きの構成間一致の証明になる。
- **CPU / GPU 粒子の差**: `--particle-demo` の C5（深度衝突）は GPU 限定で、CPU と GPU の 2 枚の golden は意図的に食い違う（`DemoContent.h` のコメント、spec 7.5）。
- **`--rt-demo`** は WARP では重すぎるので golden にしない（ローカル任意、`shot_verify.bat` のコメント）。
- `Register*` と `Build*` の組は、デモを使わない保存済みシーンでも材質を名前で参照しうるため、`UsesDemoContent` が真のとき全登録される（§6 手順 4）。使わないデモの材質が常駐する副作用がある。

## 9. 検証での使われ方

### リプレイ（`tools\replay_verify.bat`）

`:diagnose` の行から読み取れる、`--*-demo` と対応する `.rep` は次のとおり。

| `.rep` | 引数 |
|---|---|
| `golden.rep` | 既定デモ（`:job_demo`、引数なし） |
| `golden_parts.rep` | `--parts-demo` |
| `golden_flow.rep` | `--flow-demo` |
| `golden_mp.rep` | `--local-demo`（`--local-players 2 --synth-input`） |
| `golden_physics.rep` | `--physics-demo` |
| `golden_joints.rep` | `--joint-demo` |
| `golden_acoustic.rep` | `--acoustic-demo`（`--synth-input`） |
| `golden_ui.rep` | `--ui-demo --ui-demo-input` |
| `golden_fracture.rep` | `--fracture-demo` |
| `golden_nav.rep` | `--nav-demo` |
| `golden_perception.rep` | `--perception-demo` |
| `golden_bt.rep` | `--bt-demo` |
| `golden_anim.rep` | `--anim-demo` |
| `golden_compute.rep` | `--compute-demo` |
| `golden_2d.rep` | `--2d-demo --synth-input` |
| `golden_feel.rep` | `--feel-demo` |
| `golden_field.rep` | `--field-demo` |
| `jobsab_*.rep` | `--particle-demo --particle-backend cpu --no-jobs`、`--perception-demo --no-jobs`、`--field-demo --no-jobs`、`--parts-demo --no-jobs`（ジョブ並列あり / なしの一致） |
| `computeab.rep` | `--compute-demo`（`--compute-force-cpu` との CPU / GPU 比較） |

`--no-jobs` は ADR-028 の並列化の同値性確認である。各ジョブの記録 / 再生の細部は `.bat` を読んでいない部分があり、**未確認**。

### 画像（`tools\shot_verify.bat`）

`:shot <名前> <引数>` の行で撮影する。確認できた例: `demo_forward`、`demo_deferred`、`demo_render_forward` / `demo_render_deferred`（`--render-demo`）、`demo_terrain_deferred`（`--terrain-demo --deferred`）。ほかに `--fog-demo`（15 枚目）、`--particle-demo`（16、17 枚目）、`--ui-demo`（25 枚目、`ui_widgets`）、`ui_text`（`--ui-text-demo`）が `DemoContent.h` のコメントから読める。全枚数としきい値は `.bat` の冒頭のコメントが正本で、ここでは網羅しない。

### SelfTest

`twoddemo`（`SelfTestSuites.cpp` 295 行目）は `Full` 層に登録され、`--selftest`（既定の fast 層）では回らない。`--selftest-full` で回る。`RunTwoDDemoSelfTest` の内容:

| 検査 | 内容 |
|---|---|
| 起動 | `HeadlessSim` が `--2d-demo` で起動する（リポジトリのルートから実行すること）。D3D もウィンドウも作らない |
| 構成 | シーンに `Hero` / `Enemy` / `Level` がある。plane2D の剛体は 4 個（箱 3 + 移動床） |
| 不変量 | 3000 tick（`kTicks`）、合成入力のまま、全 plane2D の剛体と CC で `z` / `vz` / `wx` / `wy` / `qx` / `qy` が初期値 / 0.0f のまま |
| 空間クエリ | 供給口つきの `Raycast` / `BoxCast` が床に当たる（200 回 × 2）。1 tick の sim 時間と、クエリ 1 本の時間をログに出す |
| 主人公 | 合成入力で主人公が動く（移動量 0.5 超） |
| ハッシュ | ワールドハッシュが焼き込み値 `0xAA05B80DD9C1E123`（Debug == Release）と一致 |

`GameLogic.dll` に `ZTwoDHero` が無い構成では、主人公の動きとハッシュの照合を飛ばす（WARN の SKIP を出す）。成功扱いではなく未実施として扱うこと。ほかに `ServerSelfTest.cpp`、`ScenePreviewSelfTest.cpp`、`SceneRestoreSelfTest.cpp` が `--local-demo` を引いてシーンを用意する。

## 10. 関連

- ショーケースを使う機能: [Feel](../Feel/README.md)（`--feel-demo`）、[Vfx](../Vfx/README.md)（`--fog-demo`）、[Particles](../Particles/README.md)（`--particle-demo`）、[Disturbance](../Disturbance/README.md)（`--field-demo`、`--fog-noise-demo`、`--fog-kick-demo`）
- 呼び出し元: `src/Editor/App/EditorMain.cpp`、`src/Editor/App/EditorApp.cpp`、`src/Runtime/RuntimeMain.cpp`、`src/Engine/Engine/Loop/HeadlessSim.cpp`、`src/Server/ServerMain.cpp`
- ルール: `tools/check_rules.ps1` の規則 15-a は `ShowcaseScenes.h` を `EngineIndexDump` が include してよい許可リストに入れている
