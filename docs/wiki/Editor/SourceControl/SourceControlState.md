# Editor/SourceControl — 表示モデルとセッション

| 項目 | 内容 |
|---|---|
| 対象ソース | [`SourceControlState.h`](../../../../src/Editor/SourceControl/SourceControlState.h)、[`SourceControlState.cpp`](../../../../src/Editor/SourceControl/SourceControlState.cpp)、[`PairRule.h`](../../../../src/Editor/SourceControl/PairRule.h)、[`PairRule.cpp`](../../../../src/Editor/SourceControl/PairRule.cpp)、[`ScmHint.h`](../../../../src/Editor/SourceControl/ScmHint.h)、[`ScmHint.cpp`](../../../../src/Editor/SourceControl/ScmHint.cpp) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §14 |
| 確認したコミット | `2863e97` |

[README.md](README.md) に戻る。

`SourceControlState.cpp` は ImGui と `Windows.h` に依存しない。応答 JSON からモデルを作る部分は純関数で、SelfTest が偽の応答を流して検査する。

## 1. 型

### 1.1 `ChangeState`

値の大小がそのまま重さになる。合成（`CombineState`）は大きいほうを採る。並び順を変えると合成の意味が変わる。

| 値（小さい順） | バッジ（`ChangeStateBadge`） | porcelain の文字（`StateFromStatusChar`） |
|---|---|---|
| `None` | 空 | `.` と未知の文字 |
| `Untracked` | `?` | `?` |
| `Modified` | `M` | `M` `T` |
| `Added` | `A` | `A` `C` |
| `Renamed` | `R` | `R` |
| `Deleted` | `D` | `D` |
| `Conflict` | `!` | `conflict` フラグから決まる |

### 1.2 `PairedEntry` と `ScmNode`

`PairedEntry` は一覧の 1 行で、本体とサイドカーをまとめる。

| メンバー | 型 | 意味 |
|---|---|---|
| `path` / `oldPath` | `std::string` | 本体の toplevel 相対パス（`/` 区切り）と、リネーム前のパス |
| `sidecars` | `std::vector<std::string>` | status に出ているサイドカー |
| `state` | `ChangeState` | 本体とサイドカーを合成した状態 |
| `indexState` / `worktreeState` | `ChangeState` | 本体の index 側と worktree 側 |
| `conflict` | `bool` | 束のどれかが競合中 |
| `primaryListed` | `bool` | 本体そのものが status に出ているか |

`ScmNode` はフォルダ木の 1 節点で、`name`、`path`、`folder`、`state`、`entry`（葉のとき `entries` の添字）、`children`（`nodes` の添字）を持つ。木は平坦な `std::vector<ScmNode>` と添字で表す。`push_back` の再確保でポインタが無効になるのを避けるためである。

### 1.3 `SourceControlModel`

| メンバー | 意味 |
|---|---|
| `branch` / `upstream` / `head` / `ahead` / `behind` | status の見出し情報 |
| `entries` | `PairedEntry` の一覧。path 昇順 |
| `nodes` | フォルダ木。`nodes[0]` がルート |
| `valid` | status を 1 度でも受けたか |
| `fileBadges` / `folderBadges` | Content Browser 用の引き表。キーは `ScmPathKey` を通したパス |

`StateFor(relKey)` は `PrimaryPathFor` でサイドカーを本体へ寄せて引く。

### 1.4 その他の型

| 型 | 内容 |
|---|---|
| `CommitInfo` | 履歴の 1 行（`parents`、`sha`、`author`、`date`、`subject`） |
| `DiffView` | 差分の表示内容。`commit` / `staged` / `loading` / `valid` / `truncated` を持つ |
| `BranchInfo` / `BranchList` | ブランチ一覧。ローカルとリモートを別の配列にする |
| `RemoteState` | `upstream`、`hasRemote`、`ahead`、`behind`、取り込み予定の `commits` |
| `ConflictFile` / `ConflictRow` / `ConflictList` | 競合ファイル、対でまとめた行、`merged`（競合せずマージされた分）を含む一覧 |

## 2. 純関数

| 関数 | 入力 → 出力 |
|---|---|
| `BuildModel(statusResult)` | status の `result` → `SourceControlModel` |
| `PrimaryPathFor(path)` | サイドカーのパス → 本体のパス |
| `ScmPathKey(rel)` | 相対パス → `/` 区切り・`towlower` 済みのキー |
| `EvaluateRepoCheck(result, projectRoot)` | `repo_check` の結果 → `Unavailable`（`NotRepo` / `ToplevelMismatch` / `None`） |
| `BuildBranchList` / `BuildRemoteState` / `BuildConflictList` | 応答 → モデル。欠けたキーは既定値にする |
| `BuildConflictRows(files)` | 競合ファイル → 対でまとめた行（path 昇順） |
| `ConflictMatchesPath(files, rel)` | 競合一覧にそのパスか、その本体を持つサイドカーがあるか |
| `ChangesFromNames(names)` | `name-status` の配列 → `StageChange` の配列。`A` `D` `R` 以外は `Modified` |

### 2.1 `BuildModel` の処理

```mermaid
flowchart TD
    A["entries の 1 件ずつ"] --> B["PrimaryPathFor で本体を求める"]
    B --> C["std::map の行に合成する"]
    C --> D["map を順に entries へ写す"]
    D --> E["パスの / で区切ってフォルダ節点を作る"]
    E --> F["SortChildren<br>フォルダが先、path 昇順"]
    F --> G["PropagateFolderState<br>子の最大の状態を親へ"]
    G --> H["fileBadges と folderBadges を作る"]
```

- `std::map` を使うので、並びは常にキー順になる。
- フォルダの状態は「子の中で最も重いもの」である。削除がフォルダの折りたたみに隠れない。
- ルート節点は `folder = true` にする。`false` のままだと集約が 1 段も走らない。
- バッジは `entries` と `nodes` から写すだけで、別に集約しない。status を受け直すと必ず作り直される。

### 2.2 `PrimaryPathFor`

末尾の `.meta` を外し、`.terrain.edit` は `.terrain.json` に置き換える。最大 4 回繰り返すので `x.terrain.edit.meta` も本体に届く。単に末尾を削るのではなく拡張子を差し替える点に注意する。

## 3. 対の規則（`pairrule`）

`BuildModel` が「どのサイドカーがどの行に属するか」を決め、`pairrule` はその逆を決める。行を stage するとき git に何を渡すかである。`.meta` を片方だけコミットすると、他の端末で GUID が作り直され、シーンの参照が壊れる。

| 関数 | 内容 |
|---|---|
| `SidecarCandidates(primary)` | `X.meta`。`x.terrain.json` なら `x.terrain.edit` と `x.terrain.edit.meta` も。昇順 |
| `IsAssetPath(path)` | `AssetDatabase::ClassifyPath` が `Unknown` でないか |
| `Collect(rows, exists)` | 行の集合 → `PairPlan`（`toStage` と `toEnsureMeta`、どちらも昇順・重複なし） |
| `ListedPaths(rows)` | unstage 用。status に出ているパスだけ |

`Collect` は、本体は「status に出ているか実在する」ときだけ、サイドカーは status に出ているか実在するときに入れる。存在しないパスを git に渡すと、同じ呼び出しのほかのパスも失敗するためである。資産なのに `.meta` が無いときは `toEnsureMeta` に入れ、`toStage` には `.meta` を先に含める。呼び出し側は git の前に `EnsureMeta` を実行する。

## 4. `SourceControlSession`

エディタ 1 プロセスに 1 つの状態で、`EditorApp::scm_` が持つ。窓が閉じていても status は更新される。コピーと move は禁止されている。`CollabClient` に渡すラムダが `this` を捕まえるためである。

### 4.1 主なメンバー

| メンバー | 意味 |
|---|---|
| `client_` | [`CollabClient`](CollabClient.md) |
| `model_` / `history_` / `diff_` / `branches_` / `remote_` / `conflicts_` | 各タブの表示データ |
| `projectRoot_` / `rootKey_` | プロジェクトルートと、バッジ引き用の `NormalizePathKey` 済みの値 |
| `repoState_` | リポジトリ側の利用不可理由 |
| `errorCode_` / `errorDetail_` | 直近の失敗 |
| `mergeInProgress_` / `rebaseInProgress_` / `operation_` | マージなどの途中かどうか |
| `statusInFlight_` ほか `*InFlight_` | 同じ読み取り要求を二重に出さないための印 |
| `hintPending_` / `hintInFlight_` | 保存ヒントをためる `std::set` と送信中の印 |
| `conflictsWaiters_` | `conflicts` の応答を待つコールバック |
| `contextGeneration_` / `setupGeneration_` | 古い応答を捨てるための世代番号 |
| `headMoved_` / `mergeWarned_` / `remoteChanged_` / `lastCommit_` / `fetchErrorCode_` | `Take*` で 1 回だけ取り出す通知 |

`State()` は、裸起動なら `NoProject`、DLL 側の理由があればそれ、最後に `repoState_` を返す。

### 4.2 起動

```mermaid
sequenceDiagram
    participant E as "EditorApp"
    participant S as "SourceControlSession"
    participant D as "MyeCollab.dll"
    E->>S: Start(exeDir, projectRoot, autoFetch, interval)
    S->>S: canonicalRoot を照合
    S->>D: Load と Create
    S->>D: hello
    D-->>S: gitVersion
    S->>D: repo_check
    D-->>S: toplevel とマージ状態
    S->>D: status
    S->>D: identity_check
```

- `projectRoot` が空（裸起動）なら DLL を読み込まない。
- 通知ハンドラは `Load` より先に登録する。
- `repo_check` の `toplevel` がプロジェクトルートと違うと `ToplevelMismatch` で停止する。相対パスがずれると別のファイルを操作するためである。
- DLL が無かった場合、`EditorApp` は `StartCollabBuild` でビルドを始め、成功したら `RetryAfterBuild` を呼ぶ。`RetryAfterBuild` は DLL が読み込み済みなら何もしない。

### 4.3 毎フレーム

`Poll()` は `client_.Poll()` の後に `FlushHints()` を呼ぶ。`EditorApp::OnImGui` が窓の描画より前に呼ぶので、描画の途中でモデルが入れ替わらない。

`ApplyStatusResult` は status を受けるたびに次を行う。

1. `model_ = BuildModel(result)`。
2. `mergeInProgress_`、`operation_`、`rebaseInProgress_` を更新する。
3. マージ中か競合があれば `RequestConflicts` する。窓が閉じていても取得する。保存の禁止がこの一覧を使うためである。終わっていれば `conflicts_` を捨てる。

### 4.4 要求の関数

| 関数 | 内容 | 呼び出し元 |
|---|---|---|
| `RequestStatus` | `status`。送信中なら何もしない | 窓、`EditorApp` |
| `HintSaved(absPath)` | 相対パスを `hintPending_` にためる。次の `Poll` で `hint_changed` にまとめる | `EditorApp::NoteFileSaved` |
| `BadgeForFile` / `BadgeForFolder` | 絶対パス → `ChangeState`。`NormalizePathKey` の文字列比較だけで、ファイルを開かない | `AssetBrowserWindow` |
| `StageRows` / `UnstageRows` | 対の規則で stage / unstage。`EnsureMeta` してから送る | `StageRows` は `StageSavedPath` が使う。`UnstageRows` の呼び出し元は無い |
| `StageSavedPath` | 保存した文書を対で stage | `SourceControlWindow` の「保存してコミット」 |
| `Commit(message, done)` | 成功時だけ `lastCommit_` を設定し、履歴を取り直す。失敗でも `done` を必ず呼ぶ | `SourceControlWindow` |
| `RequestLog` / `RequestDiff` / `RequestCommitDiff` | 履歴と差分。選択が変わった後に届いた応答は捨てる | `SourceControlWindow`、`EditorApp` |
| `PrepareContextTargets` | 右クリック対象の情報（`action_targets`） | `SourceControlWindow` |
| `RequestActionPreview` / `ExecuteAction` | 確認 → 実行。`stage` のときは先に `EnsureMeta` する | `GitTransaction` |
| `RequestSetup` / `RunSetup` / `CancelSetup` | 接続設定。世代番号を付ける | `SourceControlWindow` |
| `Push` / `RequestFetch` / `RequestRemoteState` | 作業ツリーを変えないのでゲートを通さない | `SourceControlWindow` |
| `Revert` / `Checkout` / `Pull` / `MergeAbort` / `MergeContinue` | 作業ツリーを変える。**`GitTransaction` 経由で呼ぶ** | `GitTransaction` |
| `Resolve(paths, side, done)` | 競合を `ours` / `theirs` で解決 | `SourceControlWindow` |
| `ApplyFetchSettings` | `hello` を再送して fetch の間隔を反映する | `EditorApp` |
| `AdoptCanonicalRoot` | マニフェストを読み、`canonicalRoot` だけを書き換えて保存する | `EditorApp` |
| `IsConflictedPath` | 保存を止める判定 | `EditorApp::SaveCurrentScene` 側の保存経路 |

`Checkout`、`Pull`、`MergeAbort`、`MergeContinue`、`ExecuteAction` は `SendTreeOp` を共有し、`TreeOpResult`（`ok`、`branch`、`changes`、`errorCode`、`errorDetail`、`errorPaths`）を返す。`action_execute` の応答は `success` を見て `ok` を決め直す。

呼び出し側が応答を待つ関数は、送れないときもコールバックを呼ぶ。`GitTransaction` は `ReloadHub` を一括モードにしてから呼ぶので、呼ばれないと戻れない。

`RequestConflicts` は送信中の要求に相乗りする。監視による status が先に `conflicts` を送っていても、後から呼んだ側のコールバックが呼ばれる。

## 5. 保存ヒント（`scmhint`）

保存処理は `AssetOps` の関数と複数の窓に分かれている。`scmhint::Changed(absPath)` は、登録された 1 個の関数ポインタ（`SinkFn`）へ絶対パスを渡すだけである。`EditorApp` が `SetSink` で `NoteFileSaved` につなぎ、終了時に `SetSink(nullptr, nullptr)` で外す。登録が無ければ何もしないので、SelfTest が実ファイルを作っても影響しない。`std::function` ではなく関数ポインタにしたのは、`this` を捕まえたラムダが `EditorApp` の破棄後に呼ばれる経路を作らないためである。

ヒントが無くても、監視（300 ms のデバウンス）で同じ結果になる。ヒントは反映を早めるためのものである。

## 6. 落とし穴

- パスのキーは `ScmPathKey`（wide に直して `towlower`）と `NormalizePathKey` をそろえる。ASCII だけの小文字化にすると、非 ASCII のパスでバッジが出なくなる。
- `RelativePathOf` は `std::filesystem::relative` を使い、実ファイルに触る。毎フレーム呼ぶ場面では `RelativeKeyOf` を使う。
- `..` で始まる相対パスは空にする。通すとプロジェクト外のファイルを stage する。
- 背景 fetch の失敗は `errorCode_` に入れず、`TakeFetchError` でトーストにする。
