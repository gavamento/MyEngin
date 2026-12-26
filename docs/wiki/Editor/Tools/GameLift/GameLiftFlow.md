# GameLiftFlow — 手順の状態機械

| 項目 | 内容 |
|---|---|
| 対象ソース | [`GameLiftFlow.h`](../../../../../src/Editor/Tools/GameLift/GameLiftFlow.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/GameLiftFlow.cpp)、[`GameLiftHost.h`](../../../../../src/Editor/Tools/GameLift/GameLiftHost.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/GameLiftHost.cpp) |
| 層 | Editor |
| 確認したコミット | `2863e97` |

[README.md](README.md) に戻る。

## 1. 役割

窓のボタン 1 つを 1 つの操作として実行する。ImGui から切り離してあり、テストは偽の CLI と偽のホストを差し込んで回す。

## 2. 主要な型

```mermaid
classDiagram
    class GameLiftFlow {
        +Tick(nowMs)
        +Query(action) ActionState
        +Request(action) bool
        +Confirm() bool
        +Cancel()
        +Shutdown()
    }
    class IAwsCliRunner {
        +Locate(path) bool
        +Start(call, timeout) bool
        +Poll() CliRunState
    }
    class ILocalProcessHost {
        +StartServer(spec) bool
        +PollServer()
        +RequestServerStop(grace)
        +LaunchClient(spec) bool
    }
    GameLiftFlow --> IAwsCliRunner
    GameLiftFlow --> ILocalProcessHost
    IAwsCliRunner <|.. ProcessAwsCliRunner
    ILocalProcessHost <|.. LocalProcessHost
```

`GameLiftFlow` は `runner_`、`host_`、`settings_` を参照で持つ。所有者は `GameLiftWindow` である（設定の実体は `EditorApp` の `settings_`）。

| メンバー | 型 | 意味 |
|---|---|---|
| `op_` | `FlowOp` | 実行中の操作。`None` / `Check` / `Prepare` / `StartServer` / `Join` / `Cleanup` |
| `stage_` | `Stage` | 操作の中の現在位置。どの応答を待っているかを表す |
| `calling_` | `bool` | CLI を実行中か |
| `waitKind_` / `waitUntil_` | `WaitKind` / `uint64_t` | 再試行やポーリングの待ちの種類と期限（ミリ秒） |
| `attempt_` / `maxAttempts_` | `int` | 現在の回数と上限 |
| `status_` | `FlowStatus` | CLI の場所と版、ログイン状態、アカウント |
| `server_` | `ServerView` | 直近に読んだサーバの状態 |
| `lastError_` | `std::optional<FlowError>` | 直近の失敗（種類、AWS のエラー分類、コード、詳細） |
| `pending_` | `std::optional<FlowAction>` | 確認待ちの操作 |
| `outcome_` | `Outcome[5]` | 操作ごとの直近の結末 |
| `sdkEndpoint_` / `gameSessionId_` | `std::string` | 手順の途中で次の呼び出しに渡す値 |
| `clientsLaunched_` | `int` | このサーバに対して起動したクライアント数。サーバが終了したら 0 に戻す |
| `playerIdPrefix_` / `playerSeq_` | `std::string` / `int` | player ID は `mye-<UTC 日時>-<連番>` |
| `stopEventSeq_` | `int` | 停止イベント名の連番 |

`ServerView` を含め、状態はこのオブジェクトと `GameLiftSettings` だけにある。

### 待ちの間隔と上限 `FlowTimings`

| メンバー | 既定値 | 意味 |
|---|---|---|
| `cliTimeoutMs` | 60,000 ms | CLI 1 本のタイムアウト |
| `capacityRetryIntervalMs` / `capacityRetryMax` | 3,000 ms / 20 回 | `create-game-session` の容量不足の再試行 |
| `sessionPollIntervalMs` / `sessionWaitMaxMs` | 2,000 ms / 60,000 ms | セッションが `ACTIVE` になるのを待つ |
| `fleetGonePollIntervalMs` / `fleetGoneWaitMaxMs` | 15,000 ms / 15 分 | フリートが消えるのを待つ |
| `serverStopGraceMs` | 10,000 ms | stop イベントから強制終了までの猶予 |

## 3. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `Tick` | 時刻 → サーバを `PollServer`、CLI 完了なら `OnCallFinished`、待ちの期限なら `OnTimer` | `GameLiftWindow::Pump` |
| `RefreshStatus` | `status_` を初期化し、状態確認を始める。実行中は何もしない | 窓（初回表示と「再確認」） |
| `Query` | 操作 → `ActionState{enabled, reason}`。副作用なし | 窓、`Request`、`Confirm` |
| `Step` | 操作 → 未 / 実行中 / 済 / 失敗 | 窓 |
| `Request` | 有効なら開始する。`Prepare` / `Cleanup` は確認待ちにするだけ | 窓 |
| `Confirm` | 確認待ちの操作を、`Query` を再確認してから開始する | 確認ダイアログ |
| `Cancel` | CLI 実行中なら `runner_.Cancel`（確定は次の `Tick`）。待ち中なら直ちに終える | 窓 |
| `Shutdown` | CLI を止め、`StopServerBlocking` でサーバを止める | `GameLiftWindow::Shutdown` |
| `Issue` | `AwsCall` を開始し `stage_` を進める。組めなければ `InvalidInput` で失敗 | 各手順 |
| `FailWith` | `lastError_` を記録し操作を終える。資格情報エラーならログイン状態を `NotLoggedIn` にする | 各手順 |

### ボタンが無効になる順序

`Query` は次の順に調べ、最初に当たった `BlockReason` を返す。

1. 実行中の操作がある（`Busy`）
2. 状態確認が終わっていない（`StatusUnknown`）
3. CLI が無い、版が読めない（`CliMissing`）、v1（`CliTooOld`）
4. 未ログイン（`NotLoggedIn`）
5. 入力値の不正（`ValidateInputs`。操作が使う項目だけを調べる）
6. プロジェクト未オープン、`<project>\cache\GameLogic.dll` が無い、`Server.exe` / `Runtime.exe` が無い、未準備、サーバの状態が合わない、人数の上限

`StopServer` だけは別扱いで、サーバが `Starting` か `Ready` なら CLI の実行中でも押せる。`Cleanup` の実行中は押せない。

## 4. 処理の流れ

### 毎フレームの進行

```mermaid
flowchart TD
    T["Tick(nowMs)"] --> P["host.PollServer / UpdateServerView"]
    P --> C{"calling_"}
    C -->|"yes"| R{"Poll が Running"}
    R -->|"yes"| X["何もしない"]
    R -->|"no"| F["OnCallFinished"]
    F --> H["Handle 関数が次の Issue / WaitFor / FinishOp"]
    C -->|"no"| W{"待ちがある"}
    W -->|"ServerStop"| S["サーバが止まれば CleanupAfterServer"]
    W -->|"時間待ち"| U["期限なら OnTimer"]
```

`OnCallFinished` は終了コードと stderr を `ClassifyAwsFailure` で分類し、`op_` に応じた `HandleCheck` などへ渡す。秘密の呼び出しは、出力を読んだ直後に `ClearOutput` し、写した文字列も使用後にゼロで埋める。

### 状態確認

`Locate` → `--version` → （`region` が空なら）`configure get region` → `sts get-caller-identity` の順に実行する。v2 は版を stdout に、v1 は stderr に出すので、両方をつないで解析する。CLI が見つからない、v1 である、といった結果も「確認は成功」として終える。

### 準備（`Prepare`）

無いものだけを作る。2 回押しても同じ状態になる。

```mermaid
flowchart TD
    A["list-locations"] --> B{"custom-接尾辞がある"}
    B -->|"no"| B1["create-location"]
    B -->|"yes"| C
    B1 --> C{"保存済みの fleet ID"}
    C -->|"無い"| D["create-fleet (ANYWHERE)"]
    C -->|"ある"| E["describe-fleet-attributes"]
    E -->|"無い または DELETING"| D
    E -->|"ある"| F["describe-compute"]
    D --> F
    F -->|"NotFound"| G["register-compute"]
    F -->|"ある"| Z["完了"]
    G --> Z
```

- `create-location` と `register-compute` の `Conflict`（既にある）は成功として扱う。
- `create-fleet` に成功したら、ID をすぐ設定へ書いて保存する（`ChangedSettings`）。

### サーバ起動（`StartServer`）

1. `describe-compute` で `GameLiftServiceSdkEndpoint` を得る。空なら `NoSdkEndpoint`。
2. `get-compute-auth-token`（`secret` の呼び出し）。失敗時は stderr を詳細に入れない。
3. `BuildAnywhereServerLaunch` で起動内容を作る。引数は `--project`、`--hosting gamelift`、`--gamelift-ws-url`、`--gamelift-fleet-id`、`--gamelift-host-id`、`--port`、`--max-players`、`--stop-event`。トークンは環境変数 `MYE_GAMELIFT_AUTH_TOKEN`（`kServerTokenEnvName`）だけに入れる。
4. `host_.StartServer` の後、`spec.WipeSecrets` を呼ぶ。

停止イベント名は `mye_gamelift_stop_<エディタの PID>_<連番>`、ログは `<project>\cache\gamelift\server-<ローカル日時>.log` である。

起動が成功した時点で操作は終わる。`ProcessReady` まで来たかは `ServerView` の `phase` で分かる。

### セッションを作って参加（`Join`）

```mermaid
sequenceDiagram
    participant F as "GameLiftFlow"
    participant A as "aws CLI"
    participant H as "ILocalProcessHost"
    F->>A: describe-game-sessions (ACTIVE のみ)
    alt ACTIVE なセッションが無い
        F->>A: create-game-session
        Note over F: 容量不足なら 3 秒後に再試行 (最大 20 回)
        loop ACTIVATING の間
            F->>A: describe-game-sessions (ID 指定)
        end
    end
    F->>A: create-player-session
    F->>H: LaunchClient (Runtime.exe)
```

- 容量不足の再試行があるのは、`ProcessReady` の直後はサーバがまだ割り当て先に見えないことがあるためである。
- player session は作成から 60 秒以内に受理されないと失効する。そのため作成と同じ流れでクライアントを起動する。
- 接続先は応答の `IpAddress` / `Port` を使い、空なら設定値を使う。
- クライアントの引数は `--project`、`--net-connect <host>:<port>`、`--player-session-id` である。
- クライアントは Job に入れず切り離して起動する。エディタが終了してもクライアントは残る。

### 片付け（`Cleanup`）

1. サーバが動いていれば停止を要求し、終了を待つ（`CleanStopServer`）。
2. `deregister-compute` → `delete-fleet`
3. `describe-fleet-attributes` を、空配列か `NotFound` が返るまで繰り返す。消えたら保存済み ID を消す。
4. `delete-location`

`NotFound` は「既に消えている」として先へ進む。保存済み ID が無ければ 4 だけを実行する。

## 5. 失敗の扱い

失敗は `FlowFailure`（`Aws`、`CliStartFailed`、`CliTimedOut`、`BadResponse`、`NoSdkEndpoint`、`ServerStartFailed`、`ClientStartFailed`、`CapacityRetriesExhausted`、`SessionNotActive`、`SessionWaitTimedOut`、`FleetDeleteTimedOut` など）で表す。窓が `Tr()` で文にし、`detail`（stderr の先頭 3 行など）を続ける。次の操作を始めると `lastError_` は消える。`StopServer` は消さない。

## 6. 前提と落とし穴

- **取消は AWS の操作を取り消さない。** `create-fleet` の実行中に取消やタイムアウトになると、応答を読まないので ID が保存されない。AWS 側にフリートができていた場合、次の「準備」は保存済み ID が無いので別のフリートを作る。名前でフリートを探す処理は無い。残ったフリートは AWS 側で確認して消す必要がある。
- **`Shutdown` は片付けをしない。** サーバを止めるだけで、フリートやロケーションは残る。
- **秘密の消去は完全ではない。** `LaunchServerWithToken` はトークンを持つ文字列をゼロで埋める。ただし JSON パーサや `BuildEnvironmentBlock` の内部の作業用コピー（`merged`）は明示的には消していない。
- **ファイルの有無は `Query` のたびに調べる。** `Query` は `fs::is_regular_file` を呼ぶ。
- **スレッド**: UI スレッドから使う。`GameLiftFlow` 自身は排他を持たない。

## 7. テスト

[`GameLiftFlowSelfTest.cpp`](../../../../../src/Editor/Tools/GameLift/GameLiftFlowSelfTest.cpp) は、[`GameLiftFlowTestDoubles.h`](../../../../../src/Editor/Tools/GameLift/GameLiftFlowTestDoubles.h) の `FakeAwsCli`、`FakeHost`、`FakeAwsWorld` を使う。`FakeAwsWorld` は状態を持ち、argv に応じて公式の応答例の形の JSON か型付きエラーを返す。作成系の呼び出し回数を数えて、冪等性を確かめる。時間は短い `FlowTimings` と偽の時計で進める。

`GameLiftWindow::UseBackends` は偽の実装を差し込む口で、ヘッダのコメントは自己テストとスクショ検証用と書く。`src/` 内に呼び出しは無い。

## 8. 関連

- [AwsCli.md](AwsCli.md)、[子プロセス.md](子プロセス.md)
- [docs/gamelift-anywhere.md](../../../../gamelift-anywhere.md) §2〜§9 — 同じ手順を CLI で行う場合
