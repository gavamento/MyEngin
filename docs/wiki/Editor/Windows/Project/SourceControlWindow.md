# SourceControlWindow

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/Windows/Project/SourceControlWindow.h` / `.cpp` |
| 層 | Editor |
| 関連する仕様 | `engine_spec.md` §9、§14、ADR-015 |
| 確認したコミット | `2863e97` |

## 1. 役割

プロジェクトのリポジトリを操作する窓。Changes / Branches / History の 3 タブと、別の Diff 窓、初期設定の画面を持つ。
状態は `EditorApp` の `SourceControlSession` が持つ。作業ツリーを書き換える操作（破棄、切替、pull、マージなど）は窓が直接行わず、host 経由で `GitTransaction` に頼む。

## 2. 構成ファイル

`SourceControlWindow.h`（`SourceControlHost`、窓、自由関数）と `SourceControlWindow.cpp`。[親ページ](README.md)

## 3. 全体図

```mermaid
flowchart LR
    W["SourceControlWindow"]
    S["SourceControlSession<br>状態と要求"]
    H["SourceControlHost"]
    T["GitTransaction<br>確認とゲート"]
    R["MyeCollab.dll"]
    AB["AssetBrowserWindow<br>右クリックの Git"]
    W --> S
    W --> H
    H -->|"requestAction など"| T
    S --> R
    T --> S
    AB -->|"DrawScmFileMenu"| S
```

## 4. 主要な型

### `SourceControlHost`

| メンバー | 意味 |
|---|---|
| `sceneDirty` / `saveDocument` | 今の文書が未保存か / 保存してパスを返す（失敗は空） |
| `writeBlockers` | 書き込み操作を今できない理由（空なら可） |
| `requestAction` / `requestRevert` / `requestCheckout` / `requestPull` | `GitTransaction` への依頼 |
| `requestMergeAbort` / `requestMergeContinue` / `openMergeTool` | 競合の中止・継続・外部ツール |
| `requestDiff` | 差分の要求 |
| `autoFetch` / `fetchIntervalMin` / `applyFetchSettings` | 背景 fetch の設定 |
| `gitignoreMissing` / `applyGitignore` | 推奨 `.gitignore` の不足行の確認と追記 |
| `openExternalUrl` | `EditorApp` 側は `https://github.com/` で始まる URL だけを開く |

### 窓の状態

| 名前 | 意味 |
|---|---|
| `open` / `diffOpen` | 本体の窓 / Diff 窓。Diff は本体を閉じても描く |
| `selected_` | 選択中のパス（昇順を保つ） |
| `commitMessage_[1024]` | コミット本文 |
| `diffRequestedPath_` / `diffStaged_` | 最後に要求した差分と、ステージ側を見るか |
| `historyRequested_` / `branchesRequested_` / `remoteRequested_` | タブや帯の初回の要求を 1 回にする |
| `createdBranch_` / `pushedTo_` / `adoptRequested_` | `Take` 関数で 1 回だけ渡す結果 |

定数 `kHistoryCount` は 100。fetch の間隔は 1〜1440 分に制限する。

## 5. 主要な関数

| 関数 | 内容 |
|---|---|
| `OnImGui` | Diff 窓 → 本体（初期設定 / 使えない理由 / ヘッダと 3 タブ） |
| `DrawScmFileMenu` | ファイル単位の stage / unstage / discard / untrack / ignore / 差分 / パスのコピー。`AssetBrowserWindow` の右クリックでも使う |
| `SaveThenCommit` | 保存 → stage → commit。保存に失敗したら何もしない |
| `ShouldClearCommitMessage` | 成功し、かつ本文が送った内容のままなら入力欄を消す |
| `CollectSubtreePaths` / `ApplySubtreeSelection` | フォルダ行の選択。Ctrl では「全部入っていれば外す、欠けていれば足す」 |

## 6. 処理の流れ

```mermaid
flowchart TD
    A{"利用できるか"} -->|"いいえ"| B["理由を 1 つ表示<br>NoProject, NoGit など"]
    A -->|"はい"| C["ヘッダ: ブランチと上流の差"]
    C --> D{"マージ / rebase / 競合中か"}
    D -->|"はい"| E["Changes タブは競合の一覧"]
    D -->|"いいえ"| F["帯: fetch / pull / push"]
    F --> G["変更の一覧と<br>stage / unstage / discard"]
    G --> H["コミット欄"]
```

### 保存してコミット

```mermaid
sequenceDiagram
    participant W as SourceControlWindow
    participant H as SourceControlHost
    participant S as SourceControlSession
    W->>H: saveDocument
    H-->>W: 保存した絶対パス または 空
    W->>S: StageSavedPath
    W->>S: commit
    S-->>W: 応答
    W->>W: ShouldClearCommitMessage
```

### 競合の解決

競合の見出しを赤で出す。行ごとに ours / theirs を選ぶと `SourceControlSession::Resolve` が呼ばれる。片側に版が無い競合では、その選択でファイルが消えることをツールチップで伝える。
`Continue` は残りの競合が 0 のときだけ押せる。中止と継続のゲートは `BlockersForConflictOps` を使い、「マージ中」の理由を除く。除かないと、競合中に競合を解決できなくなる。競合しなかった変更は適用済みで、件数だけを表示する。

## 7. アルゴリズム解説

- **Diff 窓。** 1 件だけ選んでいるとき `SyncDiffRequest` が差分を要求する。横スクロールは本文があるときだけ有効にする。大きい差分で毎フレーム長さを調べないよう、`TextUnformatted` に始端と終端を渡す。切り詰められた差分は警告を出す。
- **Branches。** 切替は `requestCheckout` に任せる。作成・改名・削除は `requestAction` の `branch_create` / `branch_rename` / `branch_delete` を使う。
- **History。** 右クリックで SHA のコピー、差分、ブランチ作成、soft / mixed reset、revert、cherry-pick ができる。書き換える操作は作業ツリーが clean でブランチ上のときに限る。revert と cherry-pick は親が 1 つ以下の commit に限る。
- **初期設定。** リポジトリ作成、GitHub ログイン、identity の保存、リモート接続を行う。再生中、通信中、ビルド中、マージ中は止める。

## 8. 前提と落とし穴

- 窓でゲートの条件を作らない。`host.writeBlockers` を使う。
- ヘッダの ahead / behind は、モデルが `valid` になるまで描かない。
- `DrawChanges` のコメントは stage / unstage がゲートを通らないと書いているが、実装は `writeBlockers` が空でないとボタンを無効にする。
- `SourceControlHost` の説明コメントは「保存と破棄の要求だけ」と書いているが、今はほかの要求も持つ。
- identity が無いと commit できない。

## 9. テスト

`src/Editor/SourceControl/SourceControlSelfTest.cpp`（`--selftest` のスイート名 `sourcecontrol`）が、`SaveThenCommit`、`ShouldClearCommitMessage`、`CollectSubtreePaths`、`ApplySubtreeSelection` を確かめる。画面の描画を直接調べるテストは確認していない。

## 10. 関連

[SourceControl](../../SourceControl/README.md) / [AssetBrowserWindow](../Asset/README.md)
