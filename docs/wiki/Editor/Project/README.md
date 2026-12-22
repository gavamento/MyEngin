# Editor/Project — プロジェクト管理と共有設定の名前表

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Project/`](../../../../src/Editor/Project/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §14（`.gitignore`、`canonicalRoot`） |
| 確認したコミット | `2863e97` |

## 1. 役割

次の 3 つを受け持つ。

- 起動時のプロジェクト選択画面（Hub）と、そのプロジェクトを指定したエディタの再起動。
- 新規プロジェクトの作成と、マシンローカルのプロジェクト履歴。
- `assets\project_settings.json` に保存する名前表（物理レイヤー、部位タグ、NavMesh のエリアと Agent Type）。

次は受け持たない。

- マニフェスト `project.mye.json` の型と読み書き → `src/Engine/Engine/App/Project.h`
- `project_settings.json` の読み書きの共通処理 → `src/Engine/Engine/App/ProjectSettingsFile.h`
- Project Settings 窓の描画 → `src/Editor/Windows/Project/`

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`ProjectManager.h`](../../../../src/Editor/Project/ProjectManager.h) / [`.cpp`](../../../../src/Editor/Project/ProjectManager.cpp) | Hub 画面と `RelaunchSelfWithProject` |
| [`ProjectRegistry.h`](../../../../src/Editor/Project/ProjectRegistry.h) / [`.cpp`](../../../../src/Editor/Project/ProjectRegistry.cpp) | 開いたプロジェクトの履歴（`projects.json`） |
| [`ProjectTemplates.h`](../../../../src/Editor/Project/ProjectTemplates.h) / [`.cpp`](../../../../src/Editor/Project/ProjectTemplates.cpp) | `CreateProject` と推奨 `.gitignore` |
| [`ProjectTemplatesSelfTest.h`](../../../../src/Editor/Project/ProjectTemplatesSelfTest.h) / [`.cpp`](../../../../src/Editor/Project/ProjectTemplatesSelfTest.cpp) | テンプレートと開始内容の回帰テスト |
| [`PhysicsLayerNames.h`](../../../../src/Editor/Project/PhysicsLayerNames.h) / [`.cpp`](../../../../src/Editor/Project/PhysicsLayerNames.cpp) | 物理レイヤー名 |
| [`PartTagNames.h`](../../../../src/Editor/Project/PartTagNames.h) / [`.cpp`](../../../../src/Editor/Project/PartTagNames.cpp) | 部位タグ名 |
| [`NavAreaNames.h`](../../../../src/Editor/Project/NavAreaNames.h) / [`.cpp`](../../../../src/Editor/Project/NavAreaNames.cpp) | NavMesh のエリア名 |
| [`NavAgentTypes.h`](../../../../src/Editor/Project/NavAgentTypes.h) / [`.cpp`](../../../../src/Editor/Project/NavAgentTypes.cpp) | NavMesh の Agent Type の表 |

## 3. 全体図

```mermaid
flowchart TD
    M["EditorMain"] -->|"裸起動"| H["RunProjectManager<br>Hub"]
    M -->|"--create-project"| C["CreateProject"]
    M -->|"--project"| R["ProjectRegistry::Touch"]
    H --> C
    H --> R
    H -->|"OpenProject"| L["RelaunchSelfWithProject"]
    L --> M
    C --> F["project.mye.json<br>assets<br>.gitignore"]
    R --> J["projects.json"]
    W["ProjectSettingsWindow<br>InspectorWindow"] --> T["名前表 4 種"]
    T --> S["project_settings.json"]
```

## 4. Hub（`ProjectManager`）

`RunProjectManager(testFrames, shotPath)` は、`EngineLoop` を使わずに、`Win32Window`、`GraphicsDevice`、`SwapChain`、`ImGuiRenderer` だけの独立したループを回す。プロジェクトの assets ルートが決まってから、再起動したプロセスでエンジンを初期化するためである。

| 引数 | 意味 |
|---|---|
| `testFrames` | 0 より大きいと、そのフレーム数で終了する（CI 用） |
| `shotPath` | 非空なら終了直前のフレームを PNG に保存する |

戻り値 `ProjectManagerOutcome` は `action`（`Exit` / `OpenProject`）と `projectRoot` を持つ。`EditorMain` は `OpenProject` なら `RelaunchSelfWithProject` を呼んで終了する。

画面（`DrawHubUi`）でできる操作は次のとおりである。

| 操作 | 内部の動き |
|---|---|
| 一覧の行をダブルクリック | `OpenProject` にする |
| ピン留め | `ProjectRegistry::SetPinned` |
| 名前の変更 | マニフェストを読み、`name` だけを変えて保存し、`SetName` する |
| 一覧から外す | `Remove`。ファイルは残る |
| プロジェクトの削除 | 確認後、`MoveToRecycleBin`（`FOF_ALLOWUNDO`）でごみ箱へ移し、`Remove` |
| 新規作成 | `CreateProject` の成功後、`Touch` して開く。場所の初期値は `Documents\MyEngineProjects` |
| 既存を開く | `IsProjectRoot` と `LoadProjectManifest` が通れば `Touch` して開く |

一覧は `entries` のコピーを回す。ループ中に `Remove` や `SetPinned` が並びを変えるためである。マニフェストの `engineVersion` が `kEngineVersion` と違う行は警告を出す。版は `HubState::versionCache` に覚え、毎フレームのファイル読み込みを避ける。

`RelaunchSelfWithProject(projectRoot)` は、自分の exe を `--project "<dir>"` 付きで `ShellExecuteW` し、戻り値が 32 より大きければ `true` を返す。呼び出し元は `EditorMain` と、`GitTransaction` の段階 C のフック（`EditorApp`）である。

## 5. 履歴（`ProjectRegistry`）

`MachineLocalDir()\projects.json`（`%LOCALAPPDATA%\MyEngine`）に保存する。`ProjectRegistryEntry` は `path`、`name`、`lastOpenedIso`（UTC）、`pinned`、`missing`（読み込み時に決める。保存しない）を持つ。

| 関数 | 内容 |
|---|---|
| `Load()` | JSON を読み、`project.mye.json` が無い行に `missing` を付ける。壊れていれば空にする |
| `Save()` | `formatVersion` 1 と `projects` を書き出す |
| `Touch(root, name)` | 追加するか `lastOpenedIso` を更新して、並べ替えて保存 |
| `SetPinned` / `SetName` / `Remove` | 変更して保存。`SetName` は並び順を変えない |

並びはピン留めが先、次に `lastOpenedIso` の降順である（`std::stable_sort`）。同じプロジェクトかは `NormalizePathKey` で比べる。

`lastOpenedIso` は実時刻を使う。表示と並び順にだけ使い、シミュレーションには入らない。

## 6. 新規作成（`ProjectTemplates`）

`CreateProject(dir, name, tmpl, engineAssetsRoot, outError)`:

1. `dir` が存在して空でなければ失敗する。
2. `ProjectTemplate` に応じて `assets` を作る。
3. マニフェストに `name`、`engineVersion`、`startContent`、`canonicalRoot`（作成時の絶対パス）を書く。
4. `.mye\` と `.gitignore` を作る。

| テンプレート | `assets` の中身 | `startContent` |
|---|---|---|
| `Empty` | `audio\beep.wav`、`audio\default.mixer.json`、空の作業フォルダ | `Empty` |
| `Demo3D` | エンジンの `assets` 一式（`shaders` と `.meta` と `editor_settings.json` を除く） | `Demo` |

シェーダはコピーしない。実行時にエンジン側を解決する。`assets\shaders` は上書き用の空フォルダとして作る。

`--create-project` は `EditorMain` がウィンドウなしで `CreateProject` を呼ぶ。

### 6.1 推奨 `.gitignore`

`kRecommendedGitignore` の 7 行が正本である: `/.mye/` `/cache/` `/dist/` `/crash/` `/save/` `/assets/scripts/Generated/` `*.log`。順序は変えず、追加は末尾にする。

| 関数 | 内容 |
|---|---|
| `RecommendedGitignoreText()` | 全行を `\n` で連結する |
| `MissingGitignoreLines(text)` | 行の前後の空白と CR を除いた完全一致で、足りない行を返す |
| `GitignoreWithRecommended(text)` | 既存部分を変えずに足りない行を追記する |

同じ意味の別の書き方は認識しない。既存の行を壊さないほうを選んでいる。Source Control の「推奨 `.gitignore` を適用」は `EditorApp` のフックがこの 2 関数を使う。

## 7. 共有設定の名前表

4 つのクラスはどれもエディタ内のシングルトン（`Get()`）で、`assets\project_settings.json` の 1 キーを持つ。

| クラス | キー | 件数 | シミュレーションが見るもの |
|---|---|---|---|
| `PhysicsLayerNames` | `physicsLayers` | `kCount` = 32 | レイヤーの番号 |
| `PartTagNames` | `partTags` | 最大 `kMaxTags` = 64 | 名前のハッシュ（`PartComponent::tag`） |
| `NavAreaNames` | `navAreas` | `kCount` = 16（先頭 `kFixedCount` = 3 は固定名） | エリア番号 |
| `NavAgentTypes` | `navAgentTypes` | 最大 `kMaxTypes` = 16 | Surface に写した寸法 |

共通の関数は次のとおりである。

| 関数 | 内容 |
|---|---|
| `Load(assetsRoot, force)` | 同じ `assetsRoot` なら何もしない。`force` で読み直す。無ければ既定値 |
| `Save(assetsRoot)` | `UpdateProjectSettingsFile` で自分のキーだけを置き換える。壊れたファイルは上書きしない |
| `DiffersFromDisk()` | 読み直した表と比べる。`Load` していなければ `false` |

`DiffersFromDisk` は `ProjectSettingsWindow::HasUnsavedChanges` が使い、Source Control の書き込みゲート（`ProjectSettingsDirty`）につながる。保存する JSON ではなく「読み直した表」と比べる。キーが無いプロジェクトで既定名が未保存に見えないようにするためである。

### 7.1 クラスごとの注意

- **`PartTagNames`**: 名前がそのまま ID になる（`Parts::TagOf`）。改名すると、既存シーンの参照が切れる。キーが無いと `Head`、`HandL`、`HandR`、`FootL`、`FootR`、`Weapon`、`WeakPoint` を入れる。`Save` は空欄を落とすので、`DiffersFromDisk` は空欄を飛ばして比べる。
- **`NavAreaNames`**: 0〜2 は `Walkable`、`Not Walkable`、`Jump` の固定名で、ファイルの値を無視する。
- **`NavAgentTypes`**: id 0（`Humanoid`）は常にあり、消せない。`Add` の id は最大値 + 1 なので、改名しても Surface との対応は変わらない。読み込み時に寸法を Inspector の範囲へクランプし、負や重複の id は捨てる。

`NavApplyAgentType(surface, type)` は型の 6 つの寸法を `NavMeshSurfaceComponent` へ写し、`NavSurfaceMatchesAgentType` は一致を調べる。

```mermaid
sequenceDiagram
    participant U as "利用者"
    participant I as "Inspector / NavBakeCommit"
    participant T as "NavAgentTypes"
    participant C as "NavMeshSurfaceComponent"
    U->>I: 型を選ぶ、または Bake
    I->>T: Find(id)
    I->>C: NavApplyAgentType
    Note over C: sim は Surface の値だけを見る
```

## 8. 前提と落とし穴

- 名前表は表示専用で、リプレイの外にある。シミュレーションが使う値は番号、ハッシュ、Surface の寸法としてシーン側にある。
- `GitTransaction::ApplyStageB` は `project_settings.json` が変わったとき、`PhysicsLayerNames` と `PartTagNames` だけを読み直す。`NavAreaNames` と `NavAgentTypes` は読み直さない。`Load` は同じルートなら何もしないので、読み込み済みなら古い値が残り、`DiffersFromDisk` が `true` になりうる（コードを読んだ推定。実機では未確認）。
- `SaveProjectManifest` は構造体から全部書き出す。名前だけを変えるときも、先に `LoadProjectManifest` する。

## 9. テスト

[`ProjectTemplatesSelfTest.cpp`](../../../../src/Editor/Project/ProjectTemplatesSelfTest.cpp) の `RunProjectTemplatesSelfTest()`。

| 区分 | 固定している性質 |
|---|---|
| (1) | `startContent` の保存往復。`Unspecified` はキーを書かない。未知の値は `Unspecified` |
| (2) | テンプレートごとの `startContent` と、`Empty` がデモ資産をコピーしないこと |
| (3)(4) | デモ内容を使うかの判定（`UsesDemoContent`、`ProjectUsesDemoContent`） |
| (5) | 空の開始シーンはカメラとライトの 2 つだけ |
| (6) | スクリプトが無いプロジェクトで `GameLogic.dll` が無いのは正常 |

推奨 `.gitignore` は [`SourceControlSelfTest.cpp`](../../../../src/Editor/SourceControl/SourceControlSelfTest.cpp) の (g) が確かめる。名前表の一部は `NavEditorSelfTest` と `PartSelfTest` が使う。

## 10. 関連

- [../SourceControl/README.md](../SourceControl/README.md)
- [../Update/README.md](../Update/README.md)
