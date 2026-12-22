# 接続と IPC — 追跡サービスとのやり取り

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ChangeTrackingSession.cpp`](../../../../src/Editor/ChangeTracking/ChangeTrackingSession.cpp)、[`TrackClient.cpp`](../../../../src/Editor/ChangeTracking/TrackClient.cpp)、[`TrackIo.cpp`](../../../../src/Editor/ChangeTracking/TrackIo.cpp)、[`TrackLaunch.cpp`](../../../../src/Editor/ChangeTracking/TrackLaunch.cpp)、[`TrackProjectId.cpp`](../../../../src/Editor/ChangeTracking/TrackProjectId.cpp) |
| 層 | Editor |
| 関連する仕様 | [ipc-contract.md](../../../ai-change-tracking/ipc-contract.md)、[ADR-039](../../../adr/ADR-039-ai-change-tracking.md) |
| 確認したコミット | `2863e97` |

[← ChangeTracking の入口](README.md)

## 1. 役割

エディタと `mye_track.exe` を名前付き pipe でつなぐ。**スレッドを作らず、毎フレームの呼び出しは待たない。**

## 2. サービスとの境界

サービス側(Rust)で確かめた範囲だけを書く。

| 項目 | 内容 | 根拠 |
|---|---|---|
| 版 | `kTrackProtoVersion` = 1。サービスの `PROTO_VERSION`、MCP の定数と一致させる | `check_rules.ps1` 規則 9 |
| 形式 | 1 行 1 JSON。要求 `{id, op, args}`、応答 `{id, ok, result \| error}`、通知は `event` を持ち `id` が無い | [`protocol.rs`](../../../../tools/track/src/protocol.rs) |
| 1 行の上限 | 1 MiB(`kTrackMaxLineBytes`、`MAX_LINE_BYTES`) | 同上 |
| 役割 | 接続ごとに `mcp` / `editor` / `hook`。`hunks`、`scene_diff`、`blob_get`、`review_set`、`restore_record`、`editor_saved` などは `editor` だけ | `role_allows` |
| 書き手 | サービスは `.mye\ai_changes\` の DB と Blob を持つ。`recovery\` は Editor が持つ | `store.rs`、`RestoreJournal.h` |
| 寿命 | 接続が 0 のまま 10 分(`DEFAULT_IDLE_TIMEOUT`)、`shutdown` 要求、コンソールの合図で終わる | `server.rs`、`main.rs` |

Editor がサービスへ `shutdown` を送ることはない。`ChangeTrackingSession::Shutdown` は接続を閉じるだけなので、エディタを閉じても記録は続く。

`role` は事故を防ぐ区分けで、認証ではない(`protocol.rs` のコメント)。接続の認証には、`.mye\ai_changes\service.json` の `token` を使う。

### Editor が使う op

| op(`trackop`) | 送る型 | 用途 |
|---|---|---|
| `hello` | `TrackClient` | 版・トークン・projectRoot・pid の確認 |
| `subscribe` | `ChangeTrackingSession` | 通知の購読 |
| `status` / `sessions` / `list` / `describe` / `hunks` / `scene_diff` | `ChangeModel` | 表示 |
| `list` | `ReviewManager`、`PreviewAssetProbe` | まとめての対象集め、アセットの変更の確認 |
| `review_set` | `ReviewManager` | レビューの記録 |
| `document_for_path` / `scene_overlay` | `SceneChangeOverlay` | 強調 |
| `blob_get` | `RestorePreview`、`RestoreRunner`、`BlobHeadView`、`PreviewContentFetch` | 記録した内容の取得 |
| `editor_saved` | `ChangeTrackingSession` | 保存の知らせ |
| `restore_record` / `restore_expect` / `restore_list` | `RestoreRunner` | 復元の記録・予告・履歴 |

`kShutdown` は定数だけがあり、このフォルダの本番コードは送らない。

## 3. `TrackClient`

| メンバー | 型 | 意味 |
|---|---|---|
| `io_` | `std::unique_ptr<TrackIo>` | 外部とのやり取り。null なら何もしない |
| `state_` | `TrackState` | 接続の状態 |
| `connected_` / `helloOk_` / `peerClosed_` | `bool` | pipe が開いている / hello が通った / 相手が閉じた |
| `launchRequested_` | `bool` | サービスの起動を 1 回頼んだ |
| `badTokenRetried_` | `bool` | `bad_token` の読み直しを 1 回した |
| `busyCount_` | `int` | `ERROR_PIPE_BUSY` の連続回数 |
| `nextAttemptMs_` / `launchedAtMs_` | `int64_t` | 次に接続を試す時刻 / 起動した時刻 |
| `nextId_` / `helloId_` | `uint64_t` | 要求の id |
| `pending_` | `std::map<uint64_t, Pending>` | 応答待ち。`map` なので、同時に期限切れになったときの順序が id 順に決まる |
| `rx_` / `rxPos_` | `std::string` / `size_t` | 受信バッファと処理済みの位置 |

`CanRequest()` は `helloOk_` を返す。`DbDegraded` でも要求は送れる。`Ready()` は `state_ == Ready` のときだけ真である。

### 3.1 状態遷移

```mermaid
stateDiagram-v2
    [*] --> Connecting : Start
    Connecting --> Ready : hello 成功
    Connecting --> NoService : exe が無い
    Connecting --> ProtoMismatch : 版が違う
    Connecting --> WrongProject : projectId が違う
    Connecting --> DbDegraded : db_degraded
    Ready --> DbDegraded : status が劣化を報告
    DbDegraded --> Ready : status が回復を報告
    Ready --> Disconnected : 切断
    Disconnected --> Ready : 再接続
```

`Disabled`(設定で無効・自動実行)と `NoProject` は `SetIdle` で入る。この 2 つと `NoService`、`ProtoMismatch`、`WrongProject` の間は、`Poll` が I/O を一切しない。抜けるには `Start` し直す。

### 3.2 定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kTrackReadTimeoutMs` | 30000 ms | 読み取りの op の時間切れ |
| `kTrackRecordTimeoutMs` | 5000 ms | その他の op の時間切れ。AI の編集を待たせないための値 |
| `kTrackReconnectIntervalMs` | 3000 ms | 再接続の間隔 |
| `kTrackAfterLaunchRetryMs` / `kTrackLaunchGraceMs` | 500 / 10000 ms | 起動直後の確認間隔と猶予 |
| `kTrackBusyRetryLimit` | 5 | BUSY を次のフレームで開き直す回数 |
| `kTrackMaxLinesPerPoll` | 256 行 | 1 回の `Poll` が配る行数の上限 |
| `kTrackPollBudget` | 2000 µs | 行を配る時間の上限 |
| `kTrackMaxPumpsPerPoll` | 4 | 読み取りの回数の上限 |
| `kTrackRxHighWater` | 4 MiB | 未処理がこれを超えたら pipe から読まない |

`TrackOpTimeoutMs` は、`status`、`list`、`describe`、`sessions`、`hunks`、`scene_diff`、`scene_overlay`、`document_for_path`、`blob_get` を読み取りとして扱う。

### 3.3 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `Start(io, projectRoot, pid)` | 前の接続を `Stop` し、projectId と pipe 名を作って `Connecting` へ。pipe 名が作れなければ `Disabled` | `ChangeTrackingSession::StartWithIo` |
| `Poll()` | 未接続なら時刻を見て `TryConnect`。接続中なら読み取り → 行に分けて `DispatchLine` → `ExpireTimedOut` → 相手が閉じていれば `Disconnect` | `ChangeTrackingSession::Poll` |
| `Request(op, args, onDone)` | 1 行にして `io_->Write`。`onDone` は必ず 1 回呼ぶ。送れないときは合成した失敗で即時に呼び、0 を返す | 各モデル |
| `DispatchLine(line)` | JSON を解析。数値の `id` があれば `pending_` のコールバックへ、`event` があれば通知ハンドラへ | `Poll`、テスト |
| `Stop()` | 保留中の要求を失敗で返して pipe を閉じる | 持ち主 |
| `SetDbDegraded(bool)` | 接続を保ったまま `Ready` と `DbDegraded` を行き来する | `ChangeModel` の `status` の応答 |

`CloseConnection` は、`pending_` を手元へ `swap` してから失敗を配る。コールバックの中で `Request` を呼んでも走査が壊れない。

通知 `shutting_down` を受けると `launchRequested_` を真にする。利用者が止めたサービスを、直後の切断で起動し直さないためである。

### 3.4 接続の手順

```mermaid
sequenceDiagram
    participant C as "TrackClient"
    participant I as "TrackIo"
    participant S as "mye_track.exe"
    C->>I: OpenPipe
    I-->>C: NotFound
    C->>I: LaunchService(1 回だけ)
    C->>I: OpenPipe(500 ms 間隔)
    I-->>C: Opened
    C->>I: ReadServiceToken
    C->>S: hello(proto, role=editor, token, projectRoot, pid)
    S-->>C: ok, projectId
    C->>C: projectId を照合して Ready
```

`service.json` はサービスが pipe を張った後に書く。そのため、トークンが読めないときは pipe を閉じて 500 ms 後にやり直す。
`bad_token` はサービスの再起動でトークンが変わった場合に起きるので、1 回だけすぐに読み直す。

## 4. `TrackIo` と Win32 実装

`TrackIo` は `TrackClient` が外部に触る口をまとめたインターフェースである。テストは `tracktest::FakeIo` に差し替え、呼び出し回数、応答の分割、時計を決める。

| 関数 | 内容 |
|---|---|
| `ReadServiceToken` | `.mye\ai_changes\service.json` の `token` を読む |
| `OpenPipe` / `ClosePipe` | `CreateFileW` + `FILE_FLAG_OVERLAPPED`。`ERROR_FILE_NOT_FOUND` は `NotFound`、`ERROR_PIPE_BUSY` は `Busy` |
| `Write` | 送信待ち `outbound_` に積むだけ。上限 4 MiB(`kMaxOutboundBytes`) |
| `Pump` | `AdvanceWrite` で書き込みを進め、`AdvanceRead` で 1 回読む(最大 64 KiB) |
| `LaunchService` | `FindTrackExe` → `LaunchTrackService` |
| `NowMs` / `NowMicros` | `steady_clock` |

`ClosePipe` は `CancelIoEx` の後、`GetOverlappedResult` で完了を待ってからバッファを手放す。OS が解放済みのバッファへ書くのを防ぐためである。

## 5. サービスの起動と pipe 名

`FindTrackExe` は、環境変数 `MYE_TRACK_EXE` があればそのファイルだけを使う。無ければ Editor の exe の隣の `mye_track.exe` を使う。

`LaunchTrackService` は `serve --project <root>` を付けて起動する。

- `bInheritHandles = FALSE`。`StartChildProcess` は使わない。常駐するサービスがログのハンドルを掴むと、ログを消せなくなるためである(★コメント)。
- まず `CREATE_BREAKAWAY_FROM_JOB` 付きで起動する。`ERROR_ACCESS_DENIED` ならフラグなしでやり直す。
- 引数は `QuoteCommandLineArg` で MSVC の規則に合わせて引用する。末尾が `\` のルートでも閉じの引用符が壊れない。この関数は統合ターミナル(`TerminalConPtyHost.cpp`)も使う。

pipe 名の計算は次のとおり。

```
source    = NormalizePathKey(root) から末尾の \ を落とす(ドライブのルートは落とさない)
projectId = SHA-256(source の UTF-8) の先頭 16 桁の 16 進
pipe      = \\.\pipe\mye-track-<projectId>
```

サービス側の `project.rs` と同じ規則である。固定表 [`project_id_cases.tsv`](../../../../tools/track/tests/project_id_cases.tsv) で両側の一致を確かめる。

## 6. `ChangeTrackingSession`

### 6.1 配線(`Wire`)

`StartWithIo` は `Shutdown` → `restore_.Configure` → `Wire` → 状態に応じた `SetIdle` か `client_.Start` の順に進む。`Wire` は次を登録する。

- 通知ハンドラ: `model_.OnNotification` と `overlay_.OnNotification`
- `restore_` の記録完了: `model_.Refresh` と `overlay_.Refresh`(記録は通知を出さないため)
- 状態ハンドラ: `Ready` で接続回数が増えていたら `OnConnected` と `subscribe`。`CanRequest()` が偽なら `OnDisconnected`

`DbDegraded` から `Ready` に戻っただけでは接続回数が増えないので、購読と取り直しをしない。
購読する通知は `change_recorded`、`attribution_updated`、`coverage_gap`、`session_changed`、`review_changed`、`shutting_down` である。`resync` は購読しなくても届く。

### 6.2 保存の知らせ

エディタの保存をサービスが「利用者の保存」と判定するための根拠を送る。呼び元は `EditorApp::NoteFileSaved` の 1 か所である。

```mermaid
flowchart TD
    N["NoteSaved(absPath)"] --> C{"Ready で<br>プロジェクト内で<br>.mye の外か"}
    C -->|"いいえ"| X["何もしない"]
    C -->|"はい"| Q["大きさと更新時刻を控えて<br>pendingSaved_ に積む"]
    Q --> D["DrainSaved<br>1 回の Poll で最大 2 件"]
    D --> S1{"控えた値と同じか"}
    S1 -->|"違う"| X
    S1 -->|"同じ"| H["SHA-256 を計算"]
    H --> S2{"計算後も同じか"}
    S2 -->|"違う"| X
    S2 -->|"同じ"| SEND["editor_saved(path, hash)"]
```

| 定数 | 値 | 意味 |
|---|---|---|
| `kTrackSavedHashMaxBytes` | 8 MiB | これを超えるファイルは知らせない |
| `kTrackSavedPerPoll` | 2 | 1 回の `Poll` で扱う件数 |
| `kTrackSavedMaxPending` | 256 | 順番待ちの上限。超えた分は捨てる |

- 保存の関数の中ではハッシュを計算しない。保存を遅らせず、失敗させないためである。
- 同じファイルの保存は、正規化したキーで 1 件にまとまる。
- 控えた値と違う場合は送らない。外の書き込みを利用者の保存として確定しないためである。
- 切断中の保存は捨てる。後から知らせても照合できない。

限界は [attribution-rules.md](../../../ai-change-tracking/attribution-rules.md) §3 にある。Editor が保存した内容と同じ内容を AI が前後 10 秒以内に同じパスへ書くと、利用者の保存と判定される。

## 7. 前提と落とし穴

- `Request` のコールバックは、`Poll` か `Request` の中から同じスレッドで呼ばれる。送れないときは `Request` が戻る前に呼ばれる。
- コールバックが `this` を捕まえる型は、`client_` より後に壊れる必要がある。寿命が短い型は世代番号(`generation_`)か `std::weak_ptr` で古い応答を捨てる。
- 1 行が 1 MiB を超えると切断する(`line_too_long`)。

## 8. テスト

[`ChangeTrackingSelfTest.cpp`](../../../../src/Editor/ChangeTracking/ChangeTrackingSelfTest.cpp) が固定する主な性質。

- projectId の固定表の全行と、引数の引用
- 分割して届く行の組み立て、ちょうど 1 MiB の行は受け、超える行は切断すること
- `proto_mismatch` / `wrong_project` の後は I/O をしないこと。`bad_token` の 2 回目は間隔を置くこと
- 時間切れ(5 秒 / 30 秒)、遅れて届いた応答を数えて無視すること
- 応答しないサービスでも 1 回の `Poll` の I/O 回数が上限内であること
- 保存の知らせ: 保存の中ではハッシュも送信もしないこと、書き換えられたら送らないこと

## 9. 関連

- [モデルとレビュー.md](モデルとレビュー.md) / [復元の実行.md](復元の実行.md)
- [ipc-contract.md](../../../ai-change-tracking/ipc-contract.md) / [editor-save-routes.md](../../../ai-change-tracking/editor-save-routes.md) / [hooks-setup.md](../../../ai-change-tracking/hooks-setup.md)
