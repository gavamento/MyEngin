# Editor/SourceControl — Rust サービスとの境界（`CollabClient` と `MyeCollab.dll`）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`CollabClient.h`](../../../../src/Editor/SourceControl/CollabClient.h)、[`CollabClient.cpp`](../../../../src/Editor/SourceControl/CollabClient.cpp)、[`CollabProtocol.h`](../../../../src/Editor/SourceControl/CollabProtocol.h)、[`tools/collab/`](../../../../tools/collab/) |
| 層 | Editor（Rust 側はエンジンのソリューション外の crate） |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §14.1、§14.2、[ADR-015](../../../adr/ADR-015-in-process-rust-collab.md) |
| 確認したコミット | `2863e97` |

[README.md](README.md) に戻る。

## 1. 全体図

```mermaid
flowchart LR
    W["SourceControlWindow<br>EditorApp"] --> S["SourceControlSession"]
    S -->|"Request"| C["CollabClient"]
    C -->|"C ABI 6 関数<br>UTF-8 JSON"| D["MyeCollab.dll<br>lib.rs"]
    D --> K["worker スレッド<br>ops::dispatch"]
    N["監視スレッド<br>watch.rs"] -->|"Refresh"| K
    K --> G["git.exe"]
    K --> Q["出力キュー"]
    Q -->|"poll"| C
```

## 2. C ABI

`tools/collab/src/lib.rs` の export は 6 個である。すべて `catch_unwind` で囲まれる（`mye_collab_proto_version` は定数を返すだけなので囲まない）。

| export | C++ 側のメンバー | 内容 |
|---|---|---|
| `mye_collab_proto_version()` | `protoVersionFn_` | `protocol::PROTO_VERSION`（現在 2） |
| `mye_collab_create(rootUtf8)` | `createFn_` | `Service::with_watch(root)` を `Box` にして生ポインタで返す。失敗は NULL |
| `mye_collab_request(h, json)` | `requestFn_` | 要求 JSON をコピーして `Service::request` へ渡す。非同期 |
| `mye_collab_poll(h)` | `pollFn_` | 応答か通知を 1 件返す。無ければ NULL |
| `mye_collab_free(s)` | `freeFn_` | `poll` が返した文字列を解放する |
| `mye_collab_destroy(h)` | `destroyFn_` | `Service` を drop する。監視を止め、worker を join する |

`poll` の戻り値は Rust のアロケータで確保される。C++ の `free` / `delete` で解放してはならない。

### 2.1 メッセージの形

| 向き | 形 |
|---|---|
| 要求 | `{"id": n, "op": "...", "args": {...}}` |
| 応答（成功） | `{"id": n, "ok": true, "result": {...}}` |
| 応答（失敗） | `{"id": n, "ok": false, "error": {"code", "detail", "paths"}}`。`paths` は省略できる |
| 通知 | `{"event": "...", ...}`。`id` を持たない |

通知の名前は `status_changed`、`remote_changed`、`repo_changed`、`service_error` の 4 つである（`protocol::event`）。
`error.code` の一覧は `protocol::code` にある。C++ が分岐に使う値は `CollabProtocol.h` の `collaberr` に集めてある。`collaberr::kTimeout`（`"timeout"`）は C++ 側が合成する。セットアップ系の op は、このほかに `cancelled` と `timeout` を Rust 側から返す（`git::run_setup`）。

版の照合は 2 段ある。実行時は `CollabClient::Load` が `proto` を比較する。ソースの段階では `tools/check_rules.ps1` の規則 9 が `kCollabProtoVersion` と `PROTO_VERSION` を比較する。

## 3. `CollabClient`

DLL のハンドルと、応答待ちの要求の表を持つ。C++ 側はスレッドを作らない。

| メンバー | 型 | 意味 |
|---|---|---|
| `dll_` | `void*` | `HMODULE` |
| `handle_` | `void*` | `mye_collab_create` の戻り値 |
| `state_` | `Unavailable` | 利用できない理由。初期値は `NoService` |
| `nextId_` | `uint64_t` | 次の要求 id。1 から増える |
| `pending_` | `std::map<uint64_t, Pending>` | 応答待ちの要求。`map` なので走査順は送信順になる |
| `onEvent_` | `EventFn` | 通知の受け口 |
| `protoVersionFn_` ほか 6 個 | 関数ポインタ | DLL の export |

`Pending` はコールバック `fn`、送信時刻 `sentAt`、期限 `timeoutMs`（0 は無期限）、`op`、`kind` を持つ。

コピーは禁止されている。ハンドルを複製すると二重に destroy するためである。

### 3.1 主な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Load(exeDir)` | `exeDir\MyeCollab.dll` をフルパスで `LoadLibraryW` し、6 関数を `GetProcAddress` する。版が違うか export が足りないと `ProtoMismatch`。ファイルが無いと `NoService`（ログは INFO） |
| `Create(rootUtf8)` | `createFn_` を呼ぶ。NULL なら `ServiceDied` |
| `Request(op, args, onDone)` | `Ready()` でなければ 0 を返す。id を採番し、`onDone` があれば `pending_` に積み、JSON を送る |
| `Poll()` | `pollFn_` が NULL を返すまで読み、`freeFn_` で解放して `DispatchLine` へ渡す。最後に `ExpireTimedOut` |
| `DispatchLine(line)` | `event` があれば `onEvent_`。`service_error` は `state_ = ServiceDied` にする。`id` があれば対応するコールバックを 1 回呼んで消す。壊れた行はログだけ |
| `ExpireTimedOut()` | 期限切れの id を先に集め、`ok: false` / `code: "timeout"` の応答を合成して呼ぶ |
| `SetUnavailable(reason)` | 状態を落とす。`None` への復帰は無視する |
| `OpInFlight()` | `kind == Write` の要求が残っていれば `true` |
| `Shutdown()` | `destroyFn_` を呼ぶ。`FreeLibrary` は呼ばない（§5） |

呼び出し元は `SourceControlSession` である。SelfTest は `friend` の `AddPendingForTest` で、DLL なしに配線を検査する。

### 3.2 タイムアウトの分類

`CollabOpKindOf(op)` が op 名から分類する。表にない名前は `Write` になる。打ち切ると git は走り続け、後から index が変わるためである。

| 分類 | 期限 | op |
|---|---|---|
| `Handshake` | `kCollabHelloTimeoutMs` = 5000 ms | `hello` |
| `Read` | `kCollabReadTimeoutMs` = 30000 ms | `action_targets` `action_preview` `commit_diff` `repo_check` `status` `log` `diff` `diff_names` `branches` `conflicts` `remote_state` `identity_check` `hint_changed` |
| `Write` | なし | 上記以外 |

`setup_state` は読み取りだけの op だが `kReadOps` に無いので `Write` になる。応答を待つ間は `OpInFlight()` が `true` になり、書き込みのゲートが閉じる。

## 4. Rust 側

### 4.1 ファイル

| ファイル | 役割 |
|---|---|
| [`lib.rs`](../../../../tools/collab/src/lib.rs) | C ABI |
| [`main.rs`](../../../../tools/collab/src/main.rs) | 同じ処理を NDJSON で叩く CLI（`MyeCollabCli.exe`） |
| [`worker.rs`](../../../../tools/collab/src/worker.rs) | `Service`。worker スレッド 1 本と出力キュー |
| [`watch.rs`](../../../../tools/collab/src/watch.rs) | ファイル監視（`notify`） |
| [`protocol.rs`](../../../../tools/collab/src/protocol.rs) | メッセージの型と `code` / `event` |
| [`ops.rs`](../../../../tools/collab/src/ops.rs) | op の振り分けと実装 |
| [`ops/actions.rs`](../../../../tools/collab/src/ops/actions.rs) | 右クリックの操作（確認 → 実行） |
| [`ops/setup.rs`](../../../../tools/collab/src/ops/setup.rs) | リポジトリの初期化、作者情報、GitHub 接続 |
| [`git.rs`](../../../../tools/collab/src/git.rs) | git の起動はここだけで行う |
| [`porcelain.rs`](../../../../tools/collab/src/porcelain.rs) | git の `-z` 出力のパーサ |

### 4.2 worker と監視

`Service::request` はチャネルに要求を積むだけである。worker は要求を順に 1 件ずつ処理するので、git の実行は直列になり、自分同士の `index.lock` 衝突が起きない。

`background` が有効なとき（DLL 経路と `with_timer`）は、worker は `recv_timeout(TICK)`（`TICK` = 1 秒）で待ち、周回のたびに待つ前に `handle_tick` を呼ぶ。定期 fetch は `State::next_fetch_at` が来たら worker 自身が実行する。専用のタイマースレッドは作らない。次の予定は fetch の終了後に決める。

例外は `setup_cancel` である。`Service::request` がその場で `cancel_setup` を更新して応答する。worker がブラウザ認証の完了を待っている間でも中止できる。

監視は `watch::run` が行う。`.git` の中は `HEAD`、`index`、`refs/`、マージやリベースの目印だけを拾う。`.mye/`、`cache/`、`dist/`、`target/` は無視する（`is_interesting`）。最後のイベントから `DEBOUNCE` = 300 ms 静かになるか、最初のイベントから `MAX_HOLD` = 2 秒が過ぎると `Refresh` を送る。worker は `refresh_status` で取り直し、前回の `last_status` と違うときだけ `status_changed` を出す。`head` が変わっていれば `repo_changed` も出す。

CLI は `Service::new` を使うので、監視もタイマーも動かない。期待出力との比較を決定的にするためである。

### 4.3 git の起動

`git.rs` の `build` が全経路の共通引数を決める。

- `-c core.quotepath=false -c color.ui=false --no-pager`
- 環境変数 `LC_ALL=C`、`GIT_TERMINAL_PROMPT=0`。stdin は NUL
- Windows では `CREATE_NO_WINDOW`

`run_background`（定期 fetch）はさらに `GCM_INTERACTIVE=never` を付ける。これが無いと Git Credential Manager の GUI が出る（`git.rs` のコメントに実測がある）。ユーザーが押した fetch / pull / push は `run` を使い、GUI を許す。

`commit` はメッセージを `run_with_stdin` で `git commit -F -` に渡す。必要な git は 2.11 以上である（`MIN_MAJOR` / `MIN_MINOR`、`status --porcelain=v2`）。

失敗は `git::classify_error` が stderr の文言から `error.code` に分類する。分類できないものは `git_failed` になり、stderr 全文が `detail` に入る。

### 4.4 パスの検証

`arg_paths` は、空配列、`/` 始まり、`\` `:` NUL を含む値、`..` を含む値を拒否する。空配列を通すと `git add -A --` がリポジトリ全体を対象にするためである。git へは `:(literal)` を付けて渡し、`path_chunks` が 64 件（`MAX_PATHS_PER_CALL`）と約 24,000 UTF-16 単位で分割する。

`ops/actions.rs` の `validate_path` は、加えてシンボリックリンクと、`canonicalize` でリポジトリの外に出るパスを拒否する。

### 4.5 op の一覧

| op | 主な git コマンド | 応答の主な内容 |
|---|---|---|
| `hello` | `git version` | `gitVersion`。設定を読み、次の fetch を「今」にする |
| `repo_check` | `rev-parse --show-toplevel` ほか | `isRepo`、`toplevel`、`head`、`mergeInProgress`、`rebaseInProgress`、`operation` |
| `status` / `hint_changed` | `status --porcelain=v2 -z --branch --untracked-files=all` | `branch`、`upstream`、`ahead`、`behind`、`head`、`entries` |
| `stage` / `unstage` | `add -A` / `reset -q` | `status` |
| `commit` | `commit -F -` | `head`、`status` |
| `log` | `log` と `rev-list --parents` | `commits`（件数は 1〜`MAX_LOG` = 200） |
| `diff` / `commit_diff` | `diff` | `text`（`MAX_DIFF_BYTES` = 256 KiB で切る）、`truncated` |
| `revert` | `checkout` と `clean -q -f` | `reverted`、`deleted`、`status` |
| `diff_names` | `diff --name-status` | `names` |
| `branches` / `branch_create` | `for-each-ref` / `branch` | `current`、`locals`、`remotes` |
| `checkout` | `checkout`（リモート追跡だけなら `-t`） | `branch`、`head`、`names`、`status` |
| `pull` | `pull --ff-only` か `--no-rebase` | `head`、`names`、`status`、`remote` |
| `push` | `push`（追跡が無ければ `-u origin <branch>`） | `remote`、`status` |
| `fetch` / `remote_state` | `fetch` / `rev-list` ほか | `remote` |
| `conflicts` / `resolve` | 未マージ一覧 / `checkout --ours・--theirs` と `add`、または `rm` | `conflicts`、`merged` |
| `merge_abort` / `continue` | `merge --abort`・`rebase --abort` / `commit --no-edit` | `head`、`names`、`status`、`remote` |
| `action_targets` / `action_preview` / `action_execute` | 操作ごと | §4.6 |
| `setup_state` ほか | `init`、`config --local`、`ls-remote` など | §4.7 |

### 4.6 確認してから実行する操作

`action_preview` は対象と現状を `State::action_preview` に保存し、`token` を返す。扱う `action` は `stage`、`unstage`、`discard`、`untrack`、`untrack_ignore`、`ignore`、`soft`、`mixed`、`commit_revert`、`cherry_pick`、`branch_create`、`branch_rename`、`branch_delete` である。

`action_execute` は `token` を照合する。さらに status、index のバイト列、対象ファイルの内容（`stamp` が `hash-object` で取る）が確認時と同じかを調べる。違えば実行しない。失敗や部分的な成功は、`ok: true` の応答の中の `success`、`completed`、`remaining` で返す。

履歴を書き換える 4 操作（`soft`、`mixed`、`commit_revert`、`cherry_pick`）は、未追跡ファイルを含めて作業ツリーが空であること（`clean_history`）を要求する。

### 4.7 セットアップ系

`git::run_setup` は子プロセスに期限と中止を付ける。Windows では Job Object に入れ、中止や期限切れでプロセスツリーごと終了する。`github_login` の期限は 300 秒で、git の出力は秘密情報を含みうるので返さない。`remote_connect` は `https://github.com/owner/repository` の形だけを受け付け、`ls-remote` が成功してから `origin` を設定する。

## 5. 前提と落とし穴

- **`FreeLibrary` を呼ばない。** `notify` の監視スレッドは drop しても join されないので、アンロードすると解放済みのコードを実行して落ちる（`Shutdown` のコメントに再現率がある）。同じ理由で、join できないスレッドを DLL に増やさない。
- `tools/collab/src/lib.rs` の冒頭コメントと `Service::drop` のコメントは「destroy → `FreeLibrary` の順」と書いているが、C++ の実装は `FreeLibrary` を呼ばない。
- **`panic = "unwind"` を変えない。** `abort` にすると `catch_unwind` が効かず、Rust の panic でエディタが落ちる。worker が panic すると `service_error` を 1 回出し、以後の要求には `service_dead` を返す。
- コールバックは `Poll()` を呼んだスレッド（エディタのメインスレッド）で実行される。`Poll` の中で新しい `Request` を呼んでもよい。
- 送れなかった `Request` はコールバックを呼ばずに 0 を返す。応答を必ず待つ呼び出し側は、先に `Ready()` を見て自分で失敗を返す（`SourceControlSession` がそうしている）。
- `ADR-015` は「スレッドは DLL 側に worker 1 本」「`unsafe` は FFI 境界の 6 関数だけ」と書いている。実装には監視スレッドと、`git.rs` の Job Object の `unsafe` がある。engine_spec.md §14.1 は監視スレッドを記載している。

## 6. ビルドと配置

`tools/build_collab.bat` が `cargo build --release` を 1 回実行し、`MyeCollab.dll` と `MyeCollabCli.exe` を `bin\x64\Debug\` と `bin\x64\Release\` の両方へコピーする。`MyEngine.sln` には含まれない。DLL が無くてもエディタは動き、Source Control だけが `NoService` になる。

## 7. テスト

- `cargo test`（`tools/collab/tests/` の `actions.rs`、`porcelain.rs`、`service.rs`、`watch.rs`）。
- `tools/collab_verify.bat` は CLI を一時リポジトリに対して実行する（engine_spec.md §14.5）。
- [`SourceControlSelfTest.cpp`](../../../../src/Editor/SourceControl/SourceControlSelfTest.cpp) の (a)(b)(b2)。内容は [README.md](README.md) を参照。
