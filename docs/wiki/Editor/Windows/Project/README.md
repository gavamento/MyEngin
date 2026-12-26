# Editor/Windows/Project

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/Windows/Project/` |
| 層 | Editor |
| 関連する仕様 | `engine_spec.md` §9（Source Control / Build Settings の表、§9.2 AI Changes、§9.3 Browser、§9.4 Terminal）、§11.5（専用サーバ）、§14（ソース管理）、ADR-039 / 040 / 041 |
| 確認したコミット | `2863e97` |

## 1. 役割

プロジェクト全体を扱うエディタの窓を置くフォルダ。AI の変更の確認と復元、Git、ターミナル、外部ブラウザの埋め込み、ビルド（パッケージ化）、プロジェクト設定、GameLift と通信の状態を担当する。

どの窓も `EditorApp` がメンバーとして持ち、毎フレーム `OnImGui` を呼ぶ。処理の本体は別の層にある。

| 窓 | 本体の置き場所 |
|---|---|
| AI Changes と復元の画面 | [ChangeTracking](../../ChangeTracking/README.md) |
| Source Control | [SourceControl](../../SourceControl/README.md) |
| Terminal / Browser / GameLift | [Tools](../../Tools/README.md) |

## 2. 構成ファイル

| ファイル | 主な型 / 関数 | 役割 | 説明 |
|---|---|---|---|
| `AiChangesWindow.h` / `.cpp` | `AiChangesWindow`, `AiChangesHost`, `BuildRestoreBlocks` | 追跡した変更の一覧・詳細・差分・レビュー | [AiChangesWindow.md](AiChangesWindow.md) |
| `RestoreRunWindow.h` / `.cpp` | `RestoreRunWindow` | 復元の進行・結果・回復・履歴 | [Restore.md](Restore.md) |
| `SceneRestoreWindow.h` / `.cpp` | `SceneRestoreDialog` | 開いているシーンの項目単位の復元 | [Restore.md](Restore.md) |
| `ScenePreviewWindow.h` / `.cpp` | `ScenePreviewWindow` | Before / After の 3D 比較 | [Restore.md](Restore.md) |
| `SourceControlWindow.h` / `.cpp` | `SourceControlWindow`, `SourceControlHost`, `DrawScmFileMenu` | Git の操作 | [SourceControlWindow.md](SourceControlWindow.md) |
| `TerminalWindow.h` / `.cpp` | `TerminalWindow` | 統合ターミナル | [TerminalAndBrowser.md](TerminalAndBrowser.md) |
| `BrowserWindow.h` / `.cpp` | `BrowserWindow` | 外部ブラウザの埋め込みパネル | [TerminalAndBrowser.md](TerminalAndBrowser.md) |
| `BuildSettingsWindow.h` / `.cpp` | `BuildSettingsWindow` | パッケージの作成 | [BuildAndProjectSettings.md](BuildAndProjectSettings.md) |
| `ProjectSettingsWindow.h` / `.cpp` | `ProjectSettingsWindow`, `InputActionsDifferFromDisk` | プロジェクト設定 | [BuildAndProjectSettings.md](BuildAndProjectSettings.md) |
| `GameLiftWindow.h` / `.cpp` | `GameLiftWindow`, `SyncTextBuffer` | GameLift Anywhere の操作 | [GameLiftAndNet.md](GameLiftAndNet.md) |
| `NetWindow.h` / `.cpp` | `NetWindow` | 通信の状態と接続クライアントの起動 | [GameLiftAndNet.md](GameLiftAndNet.md) |

## 3. 全体図

```mermaid
flowchart LR
    APP["EditorApp<br>窓を所有し毎フレーム呼ぶ"]
    AI["AiChangesWindow<br>復元の 3 画面"]
    SCM["SourceControlWindow"]
    TB["TerminalWindow<br>BrowserWindow"]
    SET["ProjectSettingsWindow<br>BuildSettingsWindow"]
    NET["GameLiftWindow<br>NetWindow"]
    TRACK["ChangeTrackingSession"]
    GIT["SourceControlSession<br>GitTransaction"]
    TOOLS["Editor/Tools"]
    APP --> AI
    APP --> SCM
    APP --> TB
    APP --> SET
    APP --> NET
    AI --> TRACK
    SCM --> GIT
    TB --> TOOLS
    NET --> TOOLS
```

## 4. 主要な型

型は分割ページで説明する。共通するのは次の 2 つの受け渡しの形。

| 形 | 例 | 意味 |
|---|---|---|
| Host 構造体 | `AiChangesHost`, `SourceControlHost`, `BrowserWindowHost`, `TerminalWindowHost` | 窓が `EditorApp` に頼むことを `std::function` と値で渡す。`EditorApp` が毎フレーム組み立てる |
| Take 関数 | `TakeSettingsChanged`, `TakeAdoptCanonicalRoot`, `TakePushed`, `TakeCreatedBranch` | 窓で起きた結果を `EditorApp` が 1 回だけ取り出す |

`AiChangesHost` と `SourceControlHost` は `EngineContext` を持たない。ヘッダのコメントは、窓がシーンを開き直すような越境を書けないようにするためと説明している。
一方、`ProjectSettingsWindow`・`BuildSettingsWindow`・`NetWindow`・`ScenePreviewWindow::OnRenderViews` は `EngineContext` を直接受け取る。

## 5. 主要な関数

| 関数 | 呼び出し元 | 内容 |
|---|---|---|
| 各窓の `OnImGui` | `EditorApp::OnImGui` | 描画と操作の受付 |
| `ScenePreviewWindow::OnRenderViews` / `ReleaseGpu` | `EditorApp::OnRenderViews` / `OnDeviceLost` | 専用 RT への描画と GPU 資源の解放 |
| `TerminalWindow::Pump` / `GameLiftWindow::Pump` | `EditorApp::OnImGui` | 窓が閉じていても進める処理 |
| `BrowserWindow::ApplyToHost` | `EditorApp::OnImGui` の末尾 | 全窓の描画後に子窓の表示を決める |
| `TerminalWindow` / `BrowserWindow` / `GameLiftWindow` の `Shutdown` | `EditorApp::OnShutdown` | 子プロセスと子窓の後始末 |

## 6. 処理の流れ

`EditorApp::OnImGui` は、窓をおおむね次の順で呼ぶ。`AssetBrowserWindow` はこのフォルダの外にある（[Asset](../Asset/README.md)）。

```mermaid
flowchart TD
    A["NetWindow"] --> B["GameLiftWindow<br>Pump と OnImGui"]
    B --> C["SourceControlWindow"]
    C --> D["AiChangesWindow"]
    D --> E["Browser / Terminal"]
    E --> F["RestoreRunWindow<br>SceneRestoreDialog<br>ScenePreviewWindow"]
    F --> G["Take 関数で結果を受け取る"]
    G --> H["Asset Browser, Search,<br>Project Settings, Build Settings"]
    H --> I["browser_.ApplyToHost"]
```

## 7. アルゴリズム解説

窓ごとの処理は各分割ページで説明する。

## 8. 前提と落とし穴

- このフォルダは Editor 層にある。シミュレーションの Tick ではなく描画の Frame で動く。
- 書き込みを伴う Git 操作と復元は、ゲート（`GateInputs` / `GateBlocker`）を通す。ゲートの入力は `EditorApp::BuildGateInputs` が作る。窓側で同じ条件表を作らない。
- ゲートの入力には `buildSettings_.IsPipelineRunning()`、`IsScriptBuildRunning()`、`projectSettings_.HasUnsavedChanges()` が含まれる。新しい「未保存」や「ビルド中」を持つ窓を足すときは、ここにも足す。
- 窓の開閉と処理の進行は別である。復元、ビルドのパイプライン、ターミナルの出力読み取りは、窓を閉じても進む。
- UI 文字列は `Tr()` を使う規則（`AGENTS.md` §4.3）だが、このフォルダには直書きの英語がある（`ProjectSettingsWindow.cpp` のショートカット名など）。

## 9. テスト

このフォルダ内に SelfTest ファイルは無い。窓を直接使うテストは次の場所にある。

| テスト | 使う対象 | 確かめていること（例） |
|---|---|---|
| `ChangeTracking/ChangeTrackingSelfTest.cpp` / `ReviewSelfTest.cpp` / `SceneChangeOverlaySelfTest.cpp` | `AiChangesWindow` | 一覧、レビュー、シーンの変更の表示 |
| `ChangeTracking/RestoreSelfTest.cpp` / `RestoreApplySelfTest.cpp` | `AiChangesWindow`, `RestoreRunWindow` | 復元のプレビューと実行、回復の画面 |
| `ChangeTracking/SceneRestoreSelfTest.cpp` | `SceneRestoreDialog` | シーンの復元と Undo |
| `ChangeTracking/ScenePreviewSelfTest.cpp` | `ScenePreviewWindow` | ライブのシーンとファイルを変えないこと |
| `SourceControl/SourceControlSelfTest.cpp` | `SaveThenCommit`, `ShouldClearCommitMessage`, `CollectSubtreePaths`, `ApplySubtreeSelection`, `InputActionsDifferFromDisk` | 純粋関数の条件 |
| `Tools/GameLift/GameLiftFlowSelfTest.cpp` | `SyncTextBuffer` | 入力欄の同期 |

`BuildSettingsWindow` は SelfTest ではなく、CI の `.github/workflows/ci.yml` が `Editor.exe --package` で通している。

## 10. 関連

- 親: [Editor/Windows](../README.md)
- [ChangeTracking](../../ChangeTracking/README.md) / [SourceControl](../../SourceControl/README.md) / [Tools](../../Tools/README.md) / [App](../../App/README.md)
