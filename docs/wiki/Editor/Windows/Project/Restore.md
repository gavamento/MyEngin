# 復元と 3D 比較の画面

| 項目 | 内容 |
|---|---|
| 対象ソース | `RestoreRunWindow`、`SceneRestoreWindow`（型は `SceneRestoreDialog`）、`ScenePreviewWindow`、`AiChangesWindow` の復元プレビュー部分 |
| 層 | Editor |
| 関連する仕様 | `engine_spec.md` §9.2、ADR-039 |
| 確認したコミット | `2863e97` |

## 1. 役割

AI などが変えた内容を元に戻すための画面と、戻す前に見比べる画面。復元は 2 種類ある。

| 種類 | 対象 | 書き込み先 |
|---|---|---|
| ファイルの復元 | Revision のファイル全体、または選んだ Hunk | 作業ツリーのファイル |
| シーンの復元 | 開いているシーンのフィールド・コンポーネント・エンティティなど | メモリ上の World（Undo 1 回分）。ファイルは書かない |

## 2. 構成ファイル

`RestoreRunWindow.h` / `.cpp`、`SceneRestoreWindow.h` / `.cpp`、`ScenePreviewWindow.h` / `.cpp`。[親ページ](README.md)

## 3. 全体図

```mermaid
flowchart LR
    AI["AiChangesWindow"]
    P["復元プレビュー<br>モーダル"]
    RUN["RestoreRunner"]
    RW["RestoreRunWindow<br>進行・結果・回復・履歴"]
    SD["SceneRestoreDialog"]
    W["World と Undo"]
    PV["ScenePreviewWindow<br>専用の Scene と RT"]
    AI --> P
    P -->|"復元する"| RUN
    RUN --> RW
    AI --> SD
    SD --> W
    AI --> PV
```

## 4. 主要な型

| 型 | 主な状態 |
|---|---|
| `RestoreRunWindow` | `runView_`（進行・結果の表示内容）、`inspected_` と `inspectedDirty_`（回復対象の調査結果のキャッシュ）、`recoveryOpen_`、`historyOpen_` |
| `SceneRestoreDialog` | `rows_`（範囲に入る変更の行）、`plan_`（`SceneRestorePlan`）、`screen_`、`result_`、`notOpen_`（開いていないシーンの変更） |
| `ScenePreviewWindow` | `session_`（`ScenePreviewSession`）、`io_`、`render_[2]`（側ごとの `RenderSystem`）、`rt_[2]`、`imageCount_` |

## 5. 主要な関数

| 関数 | 内容 |
|---|---|
| `AiChangesWindow::OpenRestore` | 取り終えた詳細と、選んだ Hunk から `restore_.Open` を呼ぶ。作業ツリーは書かない |
| `AiChangesWindow::ApplyRestore` | 計画が `Ready` で止める理由が無いとき、`RestoreRunner` の開始要求を作る |
| `RestoreRunWindow::OnImGui` | `BuildRestoreRunView` で表示内容を作り、進行・回復・履歴を描く |
| `RestoreRunWindow::RestoreOriginal` / `KeepCurrent` / `Dismiss` | 回復の 3 つの選択 |
| `SceneRestoreDialog::Open` | 範囲の行を `SelectSceneRows` で選び、`OpenWith` へ渡す |
| `SceneRestoreDialog::Apply` | 条件に通れば `ApplySceneRestore` を呼び、結果を記録する |
| `ScenePreviewWindow::OnRenderViews` | 専用 RT へ描く。D3D の描画はここだけ |

## 6. 処理の流れ

### ファイルの復元

```mermaid
flowchart TD
    A["復元ボタン"] --> B["プレビュー: 必要な内容を集めて計画"]
    B --> C{"verdict と止める理由"}
    C -->|"Ready で理由なし"| D["復元する"]
    C -->|"Conflict など"| E["理由を表示し実行できない"]
    D --> F["RestoreRunner が毎フレーム進める"]
    F --> G["進行のモーダル<br>取消は可能な間だけ"]
    G --> H["結果のモーダル<br>Committed / RolledBack など"]
```

`verdict` は `Ready`、`AlreadyRestored`、`Conflict`、`NotRestorable` を持つ。止める理由には、ゲート（再生中・未保存・ビルド中など）のほか、回復待ちの復元がある。

### 起動時の回復

```mermaid
flowchart LR
    S["起動時に未完のジャーナルを発見"] --> O["回復の画面<br>適用前・予定・今の内容を表示"]
    O --> R["元に戻す"]
    O --> K["今のままにする"]
    O --> I["壊れた記録を無視"]
```

画面を閉じても何も戻さない。「元に戻す」は、今の内容が復元で書いた内容のままのファイルだけを戻し、実行の直前にゲートを判定し直す。「無視」は保存しておいた写しを消さない。
`EditorApp::OnStart` が `restoreRun_.OpenRecovery()` を呼ぶ。

### 3D 比較

```mermaid
sequenceDiagram
    participant AI as AiChangesWindow
    participant PV as ScenePreviewWindow
    participant S as ScenePreviewSession
    participant APP as EditorApp
    AI->>APP: openScenePreview
    APP->>PV: Open
    PV->>S: Before と After を別の Scene へ読む
    APP->>PV: OnImGui で大きさと側を決める
    APP->>PV: OnRenderViews で RT へ描く
```

## 7. アルゴリズム解説

**シーンの復元の計画。** ライブのシーンが開いていれば、`LiveSceneReadView` と `BuildSceneRestorePlan` で今の値と照合する。画面の内容は毎フレーム作り直すが、計画は作り直さない。実行が `Committed` なら `committed`、検証で失敗したら `rolled_back`（理由 `verify_failed ...`）を履歴の送信待ちに積む。それ以外の結果は記録しない。

**3D 比較の表示。** モードは Before、After、重ね、左右の 4 つ。カメラは共有する（左ドラッグで回転、右または中ドラッグで移動、ホイールで拡大縮小）。After の内容は、Revision の内容か今のディスクのファイルを選べる。重ねは After（無ければ Before）を土台にし、変わったエンティティの位置に画面座標の印を描く。削除の印には斜線が入る。

| 定数 | 値 | 意味 |
|---|---|---|
| `kMinImageSize` | 64 | 画像の最小の大きさ |
| `kMarkerHalfSize` / `kMarkerThickness` | 7 / 2 | 印の大きさと線の太さ |

描画は `R8G8B8A8_UNORM_SRGB` の RT で、ポストエフェクトと影を切る。

## 8. 前提と落とし穴

- 復元の進行は `ChangeTrackingSession` 側にある。`RestoreRunWindow` を閉じても止まらない。
- シーンの復元はファイルを書かない。適用後のシーンは未保存になる。
- `ScenePreviewWindow` は本番の `Scene`、Undo、Selection、`ReloadHub`、プロジェクトのファイルに触れない。
- `ScenePreviewWindow` は `io_` を `session_` より先に宣言している。`session_` が `io_` の生ポインタを持つので、宣言順を変えてはならない。`SetFileIo` は先に閉じる。
- `render_[2]` をヒープに置くのは、`RenderSystem` が大きく、`EditorApp` がスタックに置かれるためである。側ごとに分けるのは、`RenderSystem` が描いた Scene の履歴を持つためである。
- デバイス消失では `ReleaseGpu` だけを呼ぶ。CPU 側の Scene は残り、次の描画で GPU 資源を作り直す。
- ファイルの書き換えは `ChangeTracking/RestoreWriteIo.cpp` に集めている。`RestoreApplySelfTest.cpp` が、このフォルダの `RestoreRunWindow.cpp` を含むソースに書き込み API が無いことを調べる。

## 9. テスト

| テスト | 確かめていること |
|---|---|
| `RestoreApplySelfTest.cpp` | 画面からの復元、進行と結果の表示、失敗時の表示、回復の 3 つの選択、書き込み中の終了 |
| `SceneRestoreSelfTest.cpp` | `SceneRestoreDialog` からの適用、ファイルを書かないこと、Undo で戻ること |
| `ScenePreviewSelfTest.cpp` | 開く・切替・閉じるの前後で、ライブのシーン、Undo、プロジェクトのファイルが変わらないこと |

いずれも `src/Editor/ChangeTracking/` にある。

## 10. 関連

[AiChangesWindow](AiChangesWindow.md) / [ChangeTracking](../../ChangeTracking/README.md)
