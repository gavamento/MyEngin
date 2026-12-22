# EditorApp — エディタ本体

| 項目 | 内容 |
|---|---|
| 対象ソース | [`EditorApp.h`](../../../../src/Editor/App/EditorApp.h) / [`.cpp`](../../../../src/Editor/App/EditorApp.cpp) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) 9 章、[ADR-026](../../../adr/ADR-026-device-lost-recovery.md) |
| 確認したコミット | `2863e97` |

保存、シーン切り替え、ミニシーン編集は [文書の保存と切り替え.md](文書の保存と切り替え.md) に分けた。

## 1. 役割

`IEngineApp` を実装し、`EngineLoop` から呼ばれる。全ウィンドウを値メンバーとして所有し、描画順と、ウィンドウ間の要求の受け渡しを受け持つ。
ウィンドウは他のウィンドウを直接呼ばない。要求を内部に積み、`EditorApp` が `TakePending...` / `Take...Request` で取り出して別のウィンドウに渡す。

```mermaid
flowchart LR
    AB["AssetBrowserWindow"] -->|"TakePendingOpenScene"| App["EditorApp"]
    AB -->|"TakePendingOpenActor"| App
    AB -->|"TakePendingOpenBehaviorTree"| App
    IN["InspectorWindow"] -->|"TakePendingOpenSpriteEditor"| App
    CO["ConsoleWindow"] -->|"TakeOpenSourceRequest"| App
    SC["SourceControlWindow"] -->|"SourceControlHost の関数"| App
    App --> BT["BehaviorTreeWindow"]
    App --> SP["SpriteEditorWindow"]
    App --> VS["VisualStudioLauncher"]
    App --> Git["GitTransaction"]
```

## 2. 主なメンバー

### 2.1 起動オプション（公開。`wWinMain` が書く）

| メンバー | 意味 |
|---|---|
| `autoPlay` / `serverClient` / `openNet` | 起動直後に Play / 専用サーバのクライアント / Network 窓を開く |
| `showcase` / `showcaseOptions` | `--*-demo` |
| `sceneOverride` / `editActorPath` / `selectName` | `--scene` / `--edit-actor` / `--select` |
| `packageDir` / `packageDds` / `packageZip` / `packageBoot` / `packageExitCode` | `--package` の入力と結果 |
| `allowAutoUpdateCheck` / `allowChangeTracking` | 対話起動のときだけ true |
| `startupObserver` | 起動段階の通知先 |

### 2.2 状態

| 名前 | 型 | 意味 |
|---|---|---|
| `selection_` / `undo_` | `Selection` / `UndoStack` | 今開いている文書の選択と Undo |
| `savedStateSerial_` | `uint64_t` | 保存 / ロード時点の `UndoStack::StateSerial` |
| `scenePath_` | `std::wstring` | 開いているシーン |
| `actorEdit_` | `std::unique_ptr<ActorEdit>` | 非 null ならミニシーン編集中 |
| `playMode_` | `PlayModeController` | Editing / Playing / Paused |
| `settings_` / `shortcuts_` / `layouts_` | — | 個人設定、ショートカット、レイアウト |
| `scm_` / `changeTracking_` / `gitTx_` | — | git 連携、AI の変更の追跡、作業ツリーを書き換える操作の入口。`scm_` は窓が閉じていても生きる |
| `scriptBuildProc_` / `collabBuildProc_` | `void*` | 実行中の子プロセス |
| `clipboard_` | `nlohmann::json` | コピーしたサブツリー群 |
| `pendingAction_` / `openSaveConfirm_` | — | 未保存の確認の後に続ける操作 |
| `pendingFileDrops_` | `std::vector<PendingFileDrop>` | `WM_DROPFILES` で受けたパス |
| `toolbar_` / `statusBar_` / `toasts_` | — | [Editor/Widgets](../Widgets/README.md) |
| `probeBaker_` / `probeSet_` / `probePreview_` | — | 反射プローブのベイク結果 |

## 3. `IEngineApp` のフック

| 関数 | 処理 |
|---|---|
| `OnStart` | 設定の読み込み、アセット登録、シーンのロード、各サービスの起動、窓メッセージの受け口の登録 |
| `OnTick` | `ctx.simulateScripts = playMode_.ConsumeSimulateTick() \|\| serverClient` |
| `OnRenderViews` | SceneView / GameView / サムネイル / プレビュー / プローブのベイクの D3D 描画 |
| `OnImGui` | メニュー、ツールバー、全ウィンドウ、モーダル、トースト |
| `WantsRenderViewsLate` / `OnRenderViewsLate` | `OnImGui` の後の SceneView の描画 |
| `GameMouseArea` | Game ビューの画像の矩形を返す。外のクリックはゲームに渡らない |
| `GameOwnsKeyboard` | `ImGui::GetIO().WantTextInput` が false なら true |
| `OnDeviceLost` / `OnDeviceRestored` / `OnDeviceFatal` | デバイス消失への対応 |
| `OnShutdown` | GPU 資源とサービスの後始末 |

### 3.1 1 Frame の中の順序

```mermaid
sequenceDiagram
    participant L as "EngineLoop"
    participant A as "EditorApp"
    participant S as "SceneViewWindow"
    loop "この Frame の Tick"
        L->>A: OnTick
    end
    L->>A: OnRenderViews
    A->>S: OnRenderViews
    L->>A: OnImGui
    A->>S: OnImGui
    L->>A: WantsRenderViewsLate
    A-->>L: true のとき
    L->>A: OnRenderViewsLate
    A->>S: RenderLate
```

SceneView を後から描くのは、`OnImGui` の中でギズモを使って動かした物を同じ Frame の絵に載せるためである。`EngineLoop` は `OnRenderViewsLate` の前に `TransformSystem::Update` をもう一度回す。これは `LocalTransform` の純関数なので sim 状態を変えない。
`WantsRenderViewsLate` は、準備したシーン（`sceneViewPreparedScene_`）と今の文書が違えば `CancelLateRender` して false を返す。`OnImGui` の中でミニシーン編集が始まるか終わった Frame は、SceneView を描き直さない。

## 4. `OnStart`

順序に意味がある箇所を挙げる。

```mermaid
flowchart TB
    A["shaders Load と更新確認"] --> B["EditorSettings と LayoutManager"]
    B --> C["scenePath_ を決める"]
    C --> D["リソースとアセットの登録"]
    D --> E["シーンをロードか生成"]
    E --> F["選択や --edit-actor などの起動オプション"]
    F --> G["Source Control と Change Tracking"]
    G --> H["必要なら自動ビルド"]
    H --> I["窓メッセージの受け口を登録"]
```

- **シーンのパス**は `sceneOverride`、ショーケース専用の保存先、プロジェクトのブートシーン、`assets\scenes\main.scene.json` の順で決まる。ショーケースを専用の保存先にするのは、Ctrl+S で既定のデモシーンが置き換わって golden.rep の入力が変わらないようにするためである。
- **外部変更の適用ゲート**を `ReloadHub::SetSceneApplyGate` に登録する。Play 中でなく、ミニシーン編集中でなく、未保存でないときだけ、そのまま適用する。
- **リソースの登録**はシーンのロードより前に行う。シーンファイルは `AssetID` しか持たないからである。デモを使うプロジェクトでは、ショーケースの材質も常に登録する。
- **シーンのロード後**に `Prefab::RefreshNonOverridden` と `PreloadFractureAssets` を呼ぶ。
- **パーティクルの個人設定**を `ParticleSystem` に渡す。`--particle-compare` で起動したときは CLI を優先する。
- **復元のフック**（`RestoreRunHooks`）は `ReloadHub` の `BeginBatch` / `EndBatch` につなぐ。
- **C++ スクリプトの自動ビルド**: `<project>\cache\GameLogic.dll` はソリューションの外にあるので、ABI を上げた後に開くとロードに失敗する。`ShouldAutoRebuildScripts` が真なら 1 回だけビルドする。失敗しても繰り返さない。
- **窓メッセージ**: `WM_CLOSE` を横取りして `closeRequested_` を立てる。`WM_DROPFILES` のパスは `pendingFileDrops_` に積む。管理者権限で起動した場合も D&D が届くように、`ChangeWindowMessageFilterEx` で 3 つのメッセージを許可する。ブラウザ窓のフォーカス往復の受け口も登録する。

## 5. `OnImGui` の順序

この関数は順序への依存が多い。

1. `scm_.Poll()` と `changeTracking_.Poll()` を、どの窓の描画よりも先に呼ぶ。描画の途中でモデルが入れ替わらないようにするためである。HEAD の移動や fetch の結果はトーストにする。
2. ミニシーン編集中は `ctx.scene` をアセット側のシーンへ差し替える。
3. `undo_.SetFileOpContext(&ctx)`。
4. タイムトラベルのリングを Play 状態に合わせる（下の 5.1）。
5. `layouts_.ApplyPendingLoad()`、`ProcessPendingFileDrops`。
6. メニューバー（末尾で `HandleShortcuts`）、ツールバー、ステータスバー、`DockSpaceOverViewport`、`ImGuizmo::BeginFrame`。サイドバーを先に描いて作業領域を確保する。
7. 変更の強調表示（`SceneChangeOverlay`）を Hierarchy / Inspector / SceneView に渡す。
8. 各ウィンドウ。ルック窓は試しの描画を GameView / SceneView に渡す。
9. `ctx.scene = mainScene` で本シーンに戻す。
10. ミニシーンの「戻る」、`gitTx_.OnImGui`、確認モーダル、ホットリロードの通知、タイトル、トースト。
11. ブラウザの子窓を合わせる。全 ImGui 窓の提出後でないと重なりが分からないためである。窓の設定が変わっていれば保存する。

9 より後に置く処理は、シーンを入れ替えうるものである。差し替えたまま実行すると、アセット側の World を壊すか、破棄済みの World を読む。

窓を閉じていても毎 Frame 呼ぶ処理がある。`gameLift_.Pump`（CLI と Server.exe の監視）、`terminal_.Pump`（出力を読まないと子プロセスが止まる）、`vsLauncher_.Poll`、`PollScriptBuild`、`PollCollabBuild` である。

### 5.1 タイムトラベルとの同期

`ctx.timeTravel->SetEnabled(playMode_.InPlayMode())` により、リングは Play 中だけ動く。`playMode_.BindTimeTravel` で Pause / Step がリングに伝わる。
スクラブ中に Paused → Playing の遷移かステップ要求があれば `EndScrub` する。状態ではなく遷移を見るのは、`--autoplay` で最初から Playing の場合にシーク要求がすぐ取り消されないようにするためである。
Paused なのにホールドしていなければ `Hold` する。Play 直後の 1 Frame に Pause を押した場合を拾う。

## 6. 反射プローブのベイクとデバイス消失

メニューの項目は `probeBakeRequested_` / `probeBakeAllRequested_` を立てるだけである。`OnImGui` の中で焼くと、RTV を握り替えたまま UI の描画が始まるので、次の `OnRenderViews` で焼く。
`BakeAll` の前には `ctx.renderSystem->reflectionProbes = nullptr` にする。`BakeAll` が最初に古い束を破棄するからである。`DrawProbePreview` は 6 面を十字に並べる。

| 関数 | 処理 |
|---|---|
| `OnShutdown` | 参照を切ってからプローブを解放する。`EditorApp` の破棄はデバイスの終了より後なので、デストラクタに任せられない |
| `OnDeviceLost` | 束があったかを `rebakeProbesAfterRestore_` に控え、各ビューの `ReleaseGpu` を呼ぶ |
| `OnDeviceRestored` | 控えがあれば焼き直す。ビューの RT は次の描画で作り直される |
| `OnDeviceFatal` | シーンを退避保存して `ReportDeviceFatal` を呼ぶ |

`OnDeviceFatal` は、Play 中なら `playMode_.PrePlaySnapshot()`（Play 開始前の状態）を書く。動いている世界は書かない。ミニシーン編集中のアセットは退避せず、警告ログだけを出す。

`OnShutdown` の順序にも理由がある。`scmhint::SetSink(nullptr, nullptr)` を `scm_.Shutdown()` より先に呼ぶ。`changeTracking_.Restore().Shutdown()` は `ReloadHub` が生きているうちに呼ぶ。ブラウザの子窓はメイン窓の破棄より前に外へ戻す。

## 7. ショートカットと選択の操作

`HandleShortcuts` は、テキスト入力中と `gitTx_.Busy()` / `changeTracking_.Restore().Busy()` の間は何もしない。モーダルは ImGui の入力しか止めないので、ここで別に止める。
保存はいつでも受けるが、Undo / Redo / 複製 / コピー / 切り取り / 貼り付け / 削除は Editing のときだけである。Redo は Ctrl+Shift+Z でも受ける。

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `GatherSelectionSubtrees` | 選択の各 fileId → `SubtreeToJson` をつなぎ、fileId の重複を除く → JSON 配列 |
| `DuplicateSelection` / `PasteClipboard` | `CloneSubtree` → 構造変更を適用 → 新しいルートの名前を兄弟内で一意にする → 新しい物を選択し、1 件の Undo に記録 |
| `CopySelection` / `CutSelection` | `clipboard_` に控える / 控えてから削除 |
| `DeleteSelection` | `CaptureBefore` して `DestroyEntity` → 適用 |

名前の一意化（`UniquifyNewRoots`）は 1 つずつ改名してから次を計算する。先に全部の候補を作ると、同じ番号が付く。
タイルパレット窓が `ClaimsDeleteKey()` を返す間、Delete はエンティティを消さない。

## 8. 子プロセスとゲート

`PollScriptBuild` は終了していれば、成功はトースト、失敗は `ReportScriptBuildErrors` とトーストを出す。起動時の自動ビルド（`scriptBuildAuto_`）は失敗の文言を分ける。
`ReportScriptBuildErrors` はログを CP_ACP から UTF-8 に直し、`ParseBuildErrorLines` で抜き出した最大 20 件を `logging::WriteSrc` で出す。`MYE_LOG_ERROR` を使うと、Console のジャンプ先が `EditorApp.cpp` になってしまうからである。
`PollCollabBuild` は成功したら `scm_.RetryAfterBuild` を呼ぶ。失敗はログだけに出す。

`BuildGateInputs` は git の書き込みを止める条件を集める。未保存、ミニシーン編集、Play、ネット、ビルド中、書き込み中、マージ中などは毎回見る。各窓の未保存判定は直列化が必要なので、`gitTx_.CachedDirty` で 500 ms キャッシュする。

## 9. ドックの既定レイアウト

`SetupDockLayout` は `imgui.ini` がないときと、「リセット」を選んだときに `DockBuilder` で組む。左 18%、右 26%、下 28% に分け、中央は Scene と Game にする。Source Control は縦に長いので左の列に置く。
ドックの束の既定タブは `ImHashStr("#TAB", 0, ImHashStr(窓名))` で指定する。窓の ID をそのまま入れると一致せず、指定が無視される。

## 10. 前提と落とし穴

- ★`ctx.scene` の差し替えは `OnImGui` / `OnRenderViews` / `OnRenderViewsLate` の中だけで行う。`ScriptHost`、`ReloadHub`、`EngineLoop` が持つシーンには触れないので、Tick の経路は変わらない。
- ★差し替え中に `actorEdit_` を破棄する処理を呼ぶと use-after-free になる。`OpenActorEdit` の直後は `ctx.scene` を張り直している。
- ウィンドウを足すときは、描画呼び出し、Window メニュー、`layouts_.Init`、必要なら `SetupDockLayout`、GPU 資源があれば `OnDeviceLost`、未保存の状態があれば `BuildGateInputs` と `hooks.freshBlockers` を確認する。
- `hooks.freshBlockers` は 6 つの窓の未保存判定をその場で取り直すが、`tilePalette_` は取り直さない。`BuildGateInputs` の 500 ms キャッシュの値がそのまま使われる。

## 11. テスト

`EditorApp` を直接対象にする SelfTest は確認できなかった。部品のテストは [README](README.md) と [Editor/Scene](../Scene/README.md) を参照。`--pick-test` は指定した Frame（20）で画面中央のピッキングを確かめ、PASS / FAIL をログに出す。

## 12. 関連

- [文書の保存と切り替え.md](文書の保存と切り替え.md)、[起動.md](起動.md)
- [Engine/Loop のフレームループ](../../Engine/Engine/Loop/フレームループ.md)、[HotReload](../../Engine/Engine/HotReload/README.md)
