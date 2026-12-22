# AiChangesWindow

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/Windows/Project/AiChangesWindow.h` / `.cpp` |
| 層 | Editor |
| 関連する仕様 | `engine_spec.md` §9.2、ADR-039、`docs/ai-change-tracking/` |
| 確認したコミット | `2863e97` |

## 1. 役割

追跡サービス `mye_track.exe` が記録した変更を見る窓。セッション、変更の一覧、詳細と差分の 3 列を持つ。承認などのレビューを送り、復元と 3D 比較を始める。
この窓は作業ツリーのファイルを書かない。レビューは `ReviewManager` がサービスへ送る。復元の書き込みは `ChangeTrackingSession` の `RestoreRunner` が行う。

## 2. 構成ファイル

| ファイル | 内容 |
|---|---|
| `AiChangesWindow.h` | `AiChangesHost`、`SceneChangeActivation`、`AiChangesWindow`、自由関数 `ToDiffHunks` / `ApplyReviewBadges` / `BuildRestoreBlocks` |
| `AiChangesWindow.cpp` | 実装 |

[親ページ](README.md)

## 3. 全体図

```mermaid
flowchart LR
    W["AiChangesWindow"]
    H["AiChangesHost<br>EditorApp が毎フレーム作る"]
    S["ChangeTrackingSession"]
    M["ChangeModel<br>一覧と詳細"]
    R["ReviewManager"]
    RR["RestoreRunner"]
    SVC["mye_track.exe"]
    D["SceneRestoreDialog<br>ScenePreviewWindow"]
    W --> S
    W --> H
    S --> M
    S --> R
    S --> RR
    S --> SVC
    H -->|"open 系の関数"| D
```

## 4. 主要な型

### `AiChangesHost`

| メンバー | 型 | 意味 |
|---|---|---|
| `allowTracking` / `enabled` | `bool` | 自動実行でないか / 設定の現在値 |
| `setEnabled` | `function<void(bool)>` | 設定を保存し追跡を開始し直す |
| `projectRoot` | `wstring` | プロジェクトの絶対パス |
| `openFile` / `showInExplorer` / `selectEntity` | `function` | 外部エディタ / エクスプローラー / エンティティの選択 |
| `externalChangePending` | `bool` | 開いているシーンに未反映の外部変更がある |
| `gateInputs` / `editedDocuments` / `restoreJournalPending` / `stagedState` | `function` | 復元を止める条件を調べる読み取り専用の口 |
| `openRestoreRecovery` / `openRestoreHistory` | `function` | `RestoreRunWindow` を開く |
| `sceneRestoreEnv` / `openSceneRestore` / `openScenePreview` | `function` | シーンの復元と 3D 比較 |

### `AiChangesWindow` の主な状態

| 名前 | 型 | 意味 |
|---|---|---|
| `scope_` / `sessionId_` | `Scope` / `string` | 左の列の選択（`All` / `Session` / `Uncertain`） |
| `mixUncertain_` / `showEditor_` | `bool` | 不明・推定を混ぜて出すか / Editor 自身の変更の節を出すか |
| `multi_` / `anchor_` | `set<int64_t>` / `int64_t` | 複数選択と shift 範囲の起点 |
| `selectedHunkId_` / `shownHunksSerial_` | `int64_t` / `uint64_t` | 詳細を取り直しても Hunk の選択を保つ |
| `selectedSceneId_` / `sceneScope_` | `int64_t` / `int` | 選んだ構造の変更と、レビュー・復元の範囲 |
| `bulkPending_` / `bulkAction_` | `bool` / `ReviewAction` | まとめてレビューの確認待ち |
| `restore_` / `restoreScreen_` | `RestorePreview` / `RestoreScreen` | 復元プレビューと、最後に描いた内容 |
| `removedView_` / `restorePending_` | `RemovedBeforeView` / `bool` | 削除されたエンティティの Before 表示と、復元を開く予約 |
| `items_` | `vector<int>` | 一覧の仮想行。負数は節の見出し、0 以上は `Changes` の添字 |

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `OnImGui` | `SyncInterest` → overlay の状態を反映 → 閉じていれば終了 → 描画 | `EditorApp::OnImGui` |
| `SyncInterest` | 開いていて接続状態が `Ready` / `DbDegraded` / `Disconnected` のときだけ `kTrackAllParts` を、他は 0 を `ChangeModel` に伝える | `OnImGui` |
| `ClickChange` | ctrl は複数選択の付け外し、shift は表示順の範囲、どちらも無ければ詳細に出す | 一覧の行、試験 |
| `ReviewRevision` / `ReviewSelectedHunk` / `ReviewSelectedScene` | 詳細がレビュー可能か確かめ、対象を `ReviewManager::Submit` へ渡す | ボタン、試験 |
| `RequestBulkSelected` / `RequestBulkSession` / `RequestBulkOperation` | 対象を集め、件数つきの確認を 1 回出す | ボタン |
| `OpenRestore` / `ApplyRestore` | 復元の計画を作る / 条件に通れば `RestoreRunner` を始める | ボタン、試験 |
| `BuildRestoreBlocks` | ゲートと追跡固有の条件から、止める理由の列を返す | プレビュー、実行直前、回復の巻き戻し |

## 6. 処理の流れ

### 毎フレーム

`SyncInterest` のあと、`restore_.Tick`（1 フレームに 1 区切り）と削除エンティティの復元予約の処理を行う。データがあれば、シーンの帯、削除エンティティの表示、レビューの状態、3 列の表を描く。

### 詳細の表示

```mermaid
flowchart TD
    A["一覧の行をクリック"] --> B{"ctrl / shift か"}
    B -->|"はい"| C["multi_ を更新"]
    B -->|"いいえ"| D["ChangeModel::SelectRevision"]
    D --> E["サービスから詳細を取得"]
    E --> F["帰属と根拠・候補を表示"]
    F --> G{"Hunk の連番が変わったか"}
    G -->|"はい"| H["差分ビューの入力を作り直し<br>hunkId で選び直す"]
    G -->|"いいえ"| I["そのまま描く"]
```

### まとめてレビュー

```mermaid
sequenceDiagram
    participant U as ユーザー
    participant W as AiChangesWindow
    participant R as ReviewManager
    participant S as サービス
    U->>W: まとめて承認などを押す
    W->>R: 対象を集める
    R->>S: 問い合わせ
    W->>U: 件数つきの確認
    U->>W: 確定
    W->>R: CommitPrepared
    R->>S: 送信
    S-->>W: 応答のあと一覧を取り直す
```

## 7. アルゴリズム解説

**追跡の有効化。** 有効にする操作は確認モーダルを 1 回出す。最初の基準の走査がファイルの内容を `.mye` 配下へ写すためである。無効にすると接続を閉じるだけで、サービスは止めない。

**一覧。** `PartitionChanges` が行を「主」「不明・推定」「Editor / 復元」に分ける。`ImGuiListClipper` で見える行だけを作る。行の高さは全行同じ（2 行分 + 4 px）。末尾に近づくと `LoadMore` で続きを取る。
左で `Uncertain` を選ぶと、サービス側の絞り込みに `unknown` と `inferred` を指定する。

**レビューの範囲。** シーンの変更は、フィールド → コンポーネント → エンティティ → Revision の順に広い範囲を選べる。画面の状態は、送信した時点ではなくサービスの応答のあとに変わる。メモは `Done` のときだけ消し、失敗では残す。

**削除されたエンティティ。** 実体が無いので `Selection` には入れず、Before の値を読み取り専用の表で出す。「復元」を押すと削除した変更を選び、シーンの変更を取り終えるまで毎フレーム待ってから `SceneRestoreDialog` を開く。

**シーンの帯。** ハイライトの有無、追加・変更・削除の件数、「ここまで確認した」印、4 色の設定を持つ。色はドラッグ中は仮の値で描き、マウスを離した時点で保存する。

## 8. 前提と落とし穴

- `AiChangesHost` の `function` は 1 フレームの間だけ有効な値を返すものがある（`sceneRestoreEnv`）。保存して後で使わない。`ApplyRestore` が `RestoreRunner` に渡す判定の関数は、host のコピーを持つ。
- 行為者が `editor_user` または `restore` の変更は、レビューも復元もできない。
- 復元の条件は、プレビュー中は毎フレーム判定し直し、実行の直前にも判定し直す。
- 3D 比較は、パスが `.scene.json` で終わる文書だけで開ける。
- `.cpp` の「Before / After の 3D 比較」の区切りの直前に、復元の説明のコメントが残っている。位置がずれているだけで動作には影響しない。

## 9. テスト

`ChangeTracking/` の `ChangeTrackingSelfTest.cpp`、`ReviewSelfTest.cpp`、`SceneChangeOverlaySelfTest.cpp`、`RestoreSelfTest.cpp`、`RestoreApplySelfTest.cpp` が `AiChangesWindow` を使う。`RestoreApplySelfTest.cpp` は、再生中は `ApplyRestore` が拒否されること、実行後にファイルが戻ること、結果画面が出ることを確かめる。
`SetRestoreFileIo`、`LastRestoreScreen`、`LastBeforeLines`、`DrawnItemCount` は試験用の口である。

## 10. 関連

- [復元と 3D 比較の画面](Restore.md)
- [ChangeTracking](../../ChangeTracking/README.md)
