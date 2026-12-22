# BuildSettingsWindow と ProjectSettingsWindow

| 項目 | 内容 |
|---|---|
| 対象ソース | `BuildSettingsWindow.h` / `.cpp`、`ProjectSettingsWindow.h` / `.cpp` |
| 層 | Editor |
| 関連する仕様 | `engine_spec.md` §9（Build Settings）、§10、§6 の Project Settings の記述 |
| 確認したコミット | `2863e97` |

## 1. 役割

`BuildSettingsWindow` は配布用パッケージを段階的に作る。`ProjectSettingsWindow` は描画、UI の基準解像度、物理レイヤー、NavMesh、タグ、ソートレイヤー、入力アクションなどを編集する。

## 2. 構成ファイル

上記の 4 ファイル。[親ページ](README.md)

## 3. 全体図

```mermaid
flowchart LR
    CLI["Editor.exe --package"] --> B["BuildSettingsWindow"]
    UI["ボタン"] --> B
    B --> P["子プロセス<br>ビルドと tar"]
    B --> OUT["出力フォルダと zip"]
    B -->|"実行中かを返す"| G["EditorApp のゲート"]
    PS["ProjectSettingsWindow"] --> FILE["プロジェクトの設定ファイル"]
    PS -->|"未保存かを返す"| G
```

## 4. 主要な型

### `BuildSettingsWindow`

| 名前 | 意味 |
|---|---|
| `stage_` | `Idle`, `Scripts`, `CompileCs`, `CookWarm`, `Copy`, `Dds`, `Zip`, `Publish`, `Done` |
| `results_` | 段ごとの `StageResult`（名前、成否、スキップ、詳細） |
| `outputDir_` / `stagingDir_` | 出力先（既定は assets の親の `dist`）/ 一時フォルダ |
| `bootScene_` | 起動シーン（既定 `main.scene.json`） |
| `bundleDotnet_` / `rebuildScripts_` / `ddsCook_` / `zipOutput_` | 既定は真 / 真 / 偽 / 偽 |
| `proc_` / `procLog_` | 実行中の子プロセスとログ |

### `ProjectSettingsWindow`

| 名前 | 意味 |
|---|---|
| `captureKind_` / `captureIndex_` | キー割り当ての待ち（1 はアクション、2 は軸の正、3 は軸の負） |
| `lastInput_` | 押した瞬間を検出するための前フレームの入力 |
| `uiEdit_` / `uiDisk_` / `uiLoaded_` | UI 基準解像度の編集値とディスクの値 |
| `inputActions_` / `assetsRoot_` | 未保存の判定に使う |
| `fontCookState_` / `fontCookText_` / `fontCookGlyphs_` | フォントのクックの結果表示 |

## 5. 主要な関数

| 関数 | 内容 | 呼び出し元 |
|---|---|---|
| `BuildSettingsWindow::OnImGui` | 最初に `AdvancePipeline` を呼ぶので、窓を閉じていても進む | `EditorApp` |
| `StartCliPackage` | CLI の引数でパイプラインを始める | `EditorApp::OnStart` |
| `IsPipelineRunning` / `IsScriptBuildRunning` | ゲートの入力 | `EditorApp::BuildGateInputs` |
| `PublishPackage` | 一時フォルダと出力先を入れ替える | `AdvancePipeline` |
| `ProjectSettingsWindow::UpdateKeyCapture` | 新しく押されたキーを割り当てる。Esc は取消 | `OnImGui` |
| `HasUnsavedChanges` / `InputActionsDifferFromDisk` | ディスクと違う設定があるか | ゲート、試験 |

## 6. 処理の流れ

### パッケージ化（1 フレームに 1 段ぶん進める）

```mermaid
flowchart TD
    A["Scripts: GameLogic.dll をビルド"] --> B["CompileCs: C# をコンパイル"]
    B --> C["CookWarm: アセットのクック"]
    C --> D["Copy: 一時フォルダへ集める"]
    D --> E["Dds: 任意のテクスチャ変換"]
    E --> F["Zip: 任意、tar.exe"]
    F --> G["Publish: 出力先と入れ替え"]
```

`Copy` は `Runtime.exe`、`GameLogic.dll`、C# のホスト、.NET ランタイム（任意）、オンライン用の DLL、assets、エンジンのシェーダー、クック済みキャッシュ、`boot_scene.json`、内容の一覧を置く。クック済みキャッシュには封をした印（`CookedCache::kSealedMarker`）を付ける。起動シーンは `main.scene.json` へ改名しない。
Zip は一時フォルダの直下の名前を並べて渡す。`.` を渡すと Explorer で空に見えるためである。
`Publish` は既存の出力を `.previous.<pid>.<n>` へ改名してから一時フォルダを移し、失敗したら戻す。

### 設定の保存

```mermaid
flowchart LR
    R["描画の切替"] -->|"すぐ保存"| F["設定ファイル"]
    T["タグや入力など"] -->|"Save ボタン"| F
    F --> H["scmhint::Changed<br>ソース管理へ通知"]
```

## 7. アルゴリズム解説

設定の節は Rendering、UI 基準解像度、Compute、エディタ設定、物理レイヤー、NavArea、NavAgent の型、パーツタグ、タグ、ソートレイヤー、入力アクション、ショートカット（表示のみ）である。

- タグは番号が ID、パーツタグは名前のハッシュが ID である。NavAgent の型の id 0 と既定のソートレイヤーは消せない。
- 描画パスとカリングの切替はすぐ保存する。パーティクルの切替は今回の実行だけで、保存ボタンで残る。
- フォントのメトリクスのクックは同期で実行し、次の起動から有効になる。
- UI 基準解像度を保存しても、実行中の Canvas は変えない。当たり判定がシミュレーションに入るためである。
- 入力アクションの改名は `nameHash` を作り直す。保存は `Save` のあと `Load` し直す。
- エディタ設定は個人のものなので、`scmhint::Changed` を呼ばない。

## 8. 前提と落とし穴

- パイプラインの失敗時、この `.cpp` に一時フォルダや `.previous.*` を削除する処理は確認できなかった。残る場合がある。
- `Publish` 段の結果は `Copy` 段と同じ名前で表示し、実行中の表示は `Zip` の名前になる。
- `.cpp` の `DefaultBootSceneName` の上に、アセットクックの段の説明コメントがある。位置がずれている。
- キー割り当ての待ちは、節を畳んでいても動く。
- ショートカット一覧の名前は直書きの英語で、`Tr()` を通らない。

## 9. テスト

- `InputActionsDifferFromDisk` は `SourceControl/SourceControlSelfTest.cpp` が確かめる。
- パッケージ化は CI の `.github/workflows/ci.yml` が `--package` で実行し、内容の有無と混入の禁止を調べる。

## 10. 関連

[Editor/App](../../App/README.md) / [SourceControl](../../SourceControl/README.md)
