# Server/Hosting — ホスティング抽象

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Server/Hosting/`](../../../../src/Server/Hosting/) |
| 層 | 実行ファイル（`Server.exe` 内） |
| 関連する仕様 | engine_spec.md §11.5、[ADR-022](../../../adr/ADR-022-dedicated-server.md) 決定 3、[docs/gamelift-anywhere.md](../../../gamelift-anywhere.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

サーバをどこで動かすかの違いを吸収する。`RunServerLoop` は `IHostingProvider` だけを知り、具体的なホスティング先を知らない。
プロセスの準備完了の通知、セッション開始と終了の指示、参加者の認証を受け持つ。

停止要求（Ctrl+C、`--stop-event`）はここではなく [`StopRequest`](../README.md) が受ける。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`IHostingProvider.h`](../../../../src/Server/Hosting/IHostingProvider.h) | 抽象インターフェイスと出来事の型 |
| [`LocalHosting.h`](../../../../src/Server/Hosting/LocalHosting.h) / [`.cpp`](../../../../src/Server/Hosting/LocalHosting.cpp) | 開発と CI 用。即開始、認証なし |
| [`GameLiftHosting.h`](../../../../src/Server/Hosting/GameLiftHosting.h) / [`.cpp`](../../../../src/Server/Hosting/GameLiftHosting.cpp) | GameLift の手順と状態 |
| [`GameLiftSdk.h`](../../../../src/Server/Hosting/GameLiftSdk.h) | SDK 呼び出しの差し替え口。SDK の型を含まない |
| [`GameLiftSdkAws.cpp`](../../../../src/Server/Hosting/GameLiftSdkAws.cpp) | Server SDK 5.x を包む実装。`aws/gamelift` を include するのはここだけ |

## 3. 全体図

```mermaid
classDiagram
    class IHostingProvider {
        <<interface>>
        Init()
        NotifyReady()
        Poll()
        ValidatePlayer()
        PlayerLeft()
        PlayerReleased()
        NotifySessionEnded()
        Shutdown()
    }
    class LocalHosting
    class GameLiftHosting {
        shared_ : 共有状態
        accepted_ : 承認済み ID
    }
    class IGameLiftSdk {
        <<interface>>
        InitSdk()
        ProcessReady()
        AcceptPlayerSession()
    }
    class AwsGameLiftSdk
    class FakeGameLiftSdk
    IHostingProvider <|.. LocalHosting
    IHostingProvider <|.. GameLiftHosting
    GameLiftHosting --> IGameLiftSdk
    IGameLiftSdk <|.. AwsGameLiftSdk
    IGameLiftSdk <|.. FakeGameLiftSdk
```

`FakeGameLiftSdk` は [`ServerSelfTest.cpp`](../../../../src/Server/ServerSelfTest.cpp) にある。

## 4. 主要な型

### 4.1 `IHostingProvider`

| 関数 | 意味 |
|---|---|
| `Name` | ログに出す名前（`local` / `gamelift`） |
| `Init` | 初期化。失敗は false |
| `NotifyReady(port, logPaths)` | 待受を始めたと知らせる。回収してほしいログのパスを渡す |
| `Poll(out)` | 前回以降の出来事を発生順に追記する。ブロックしない |
| `ValidatePlayer(id)` | player session ID の認証。false なら Hello を拒否 |
| `PlayerLeft(id)` | 接続が切れた。レーンは予約されたまま |
| `PlayerReleased(id)` | 予約の猶予が切れた。既定は何もしない |
| `NotifySessionEnded` | セッションの終わりを知らせる |
| `Shutdown` | 後始末 |

出来事は `HostingEvent`（`kind` と `session`）で、`kind` は `StartSession`、`Terminate`、`HealthCheck` の 3 種類。
`HostingSessionRequest` は `deadlineTicks` と `rejoinTimeoutTicks` を持つ。0 は上書きしないことを表す。人数は上書きできない。

### 4.2 `LocalHosting`

`NotifyReady` で `ready_` を立て、次の `Poll` で `StartSession` を 1 回だけ返す（`startSent_`）。
`ValidatePlayer` は常に true。それ以外の関数は何もしない。

### 4.3 `GameLiftHostingOptions`

| メンバー | 型 | 既定値 | 意味 |
|---|---|---|---|
| `connection` | `GameLiftConnection` | 空 | Anywhere の接続情報（URL、トークン、fleet、host、process） |
| `managedEc2` | `bool` | false | 引数なしの `InitSDK` を使う |
| `laneCount` | `uint32_t` | 4 | sim のレーン数 |
| `healthStaleMs` | `uint32_t` | 30000 | これより長く `Poll` が止まると不健康と答える |
| `nowMs` | `std::function<uint64_t()>` | null | 時計。null は `steady_clock`。テストが差し替える |

認証トークンはコマンドライン履歴に残さないため、環境変数 `MYE_GAMELIFT_AUTH_TOKEN` から読む。約 15 分で失効する。

### 4.4 `GameLiftHosting` の状態

| メンバー | 意味 |
|---|---|
| `shared_` | SDK スレッドと共有するキュー、最終周回時刻。`shared_ptr` |
| `initialised_` / `readySent_` / `endingSent_` / `destroyed_` | 各通知を 1 回だけにするための状態 |
| `sessionStarted_` | ゲームセッションを 1 つ開始したか |
| `terminateEmitted_` | `Terminate` を 1 回だけ返すための状態 |
| `admissionLimit_` | 承認できる player session の数 |
| `accepted_` | 承認済みで未解放の ID。メインスレッドだけが触る |

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `GameLiftHosting::Init` | オプション → `InitSdk` か `InitSdkManaged` → 失敗は `lastError_` |
| `NotifyReady` | ポートとログ → コールバックを組み立てて `ProcessReady` |
| `Poll` | 時刻を記録し、キューを `swap` で取り出して処理する → `HostingEvent` を追記 |
| `ValidatePlayer` | ID → 空は拒否。承認済みは SDK を呼ばず true。満員は拒否。ほかは `AcceptPlayerSession` |
| `PlayerLeft` | ログを出すだけ。GameLift へは何もしない |
| `PlayerReleased` | 承認済みなら `RemovePlayerSession` |
| `NotifySessionEnded` | `ProcessEnding` を 1 回だけ送る。`ProcessReady` 前は何もしない |
| `Shutdown` | 未送信なら `ProcessEnding`、次に `Destroy`。何度呼んでもよい。デストラクタも呼ぶ |

`PlayerLeft` で `RemovePlayerSession` を呼ばないのは、呼ぶと GameLift が再接続を拒否するためである（ADR-022 決定 3）。

## 6. 処理の流れ

### 6.1 SDK のスレッドから Tick 境界へ

```mermaid
sequenceDiagram
    participant A as SDK のスレッド
    participant Q as 共有キュー
    participant L as ServerLoop
    participant G as GameLiftHosting
    A->>Q: onStartGameSession（mutex の下で積む）
    A->>Q: onProcessTerminate（積むだけ）
    L->>G: Poll
    G->>Q: swap で取り出す
    G->>A: ActivateGameSession（開始の場合）
    G-->>L: StartSession か Terminate
    A->>Q: onHealthCheck は lastPollMs だけを読む
```

ヘルスチェックはメインスレッドを待たずに、`Poll` の最終時刻を見て即答する。

### 6.2 ゲームセッションの受け付け

```mermaid
flowchart TD
    A["キューの 1 件"] --> B{"terminate か"}
    B -->|"はい"| T["初回だけ Terminate を返す"]
    B -->|"いいえ"| C{"sessionStarted_ か"}
    C -->|"はい"| W["警告して無視"]
    C -->|"いいえ"| D["上限 = min of 最大人数とレーン数"]
    D --> E["GameProperties を読む"]
    E --> F["ActivateGameSession"]
    F -->|"失敗"| T
    F -->|"成功"| S["StartSession を返す"]
```

ゲームプロパティは `myeDeadlineTicks`（1〜600）と `myeRejoinTimeoutTicks`（1〜216000）。
`ParseTicks` は数字だけの文字列を受ける。範囲外や不正な値は警告して無視する。
キーにピリオドを使わないのは、`SearchGameSessions` で検索できなくなるためである。

`ActivateGameSession` に失敗したセッションは使えないので、`Terminate` を返してプロセスを終わらせ、GameLift に別のプロセスを割り当てさせる。

### 6.3 `InitSDK` の時間切れ

`InitSDK` は同期呼び出しで、接続できないと 3 分近く戻らない。
`AwsGameLiftSdk::RunInit` は別スレッドで実行し、`std::future` を `kInitTimeout`（30 秒）だけ待つ。
時間切れのスレッドは回収できないので `detach` する。呼び出し側はプロセスを終了する必要がある。

SDK のログは `InitCustomLogger` でエンジンのログへ流す。`SdkLogSink` は文字列が UTF-8 でなければ ANSI から変換する。
メッセージは書式文字列にせず、`%s` の引数として渡す。

## 7. 前提と落とし穴

- **コールバックはメンバーを直接触らない。** 触ってよいのは `shared_` だけである。SDK は `Destroy` 後もコールバックを呼びうる。
- **`SdkLogSink` はグローバルだけに触る。** 同じ理由で `userData` を持たない。
- **`GameLiftSdk.h` に SDK の型を出さない。** `check_rules` 規則 13 は、GameLift の名前を `src/Server` と `build/Server.vcxproj` に限る。
- **SDK の呼び出しは 60 Hz ループの中で同期実行される。** 通信が詰まると Tick が遅れる（ADR-022 の既知の制限 R-11）。
- **静的ライブラリの CRT。** SDK は Debug が `/MTd`、Release が `/MT` で事前ビルドしてあり、`external\gamelift-server-sdk\` にある。

ADR-022 はホスティングの実装を「`LocalHosting` と `GameLiftHosting` の 2 実装」と説明し、マネージド EC2（`gamelift-managed`）には触れていない。
現在の実装は、`GameLiftHosting` を `managedEc2 = true` で使う起動形式を持つ。このとき `--gamelift-*` の引数を併記すると、`InitSDK` の前に拒否する。

## 8. テスト

`Server.exe --selftest` の `TestGameLiftHosting` と `TestManagedHosting` が、偽の SDK で次を固定する。

| 性質 |
|---|
| コールバックを受けただけでは SDK を呼ばない。`Poll` で処理する |
| 2 つ目のゲームセッションは無視する |
| 終了通知が何度来ても `Terminate` は 1 回 |
| 承認していない ID の解放は何もしない。拒否された ID は承認済みにしない |
| `Poll` が `healthStaleMs` を超えて止まると不健康、再開すると健康に戻る |
| `ProcessEnding` はプロセスの終了時に必ず 1 回送る |

## 9. 関連

- [Server](../README.md)
- [ADR-022](../../../adr/ADR-022-dedicated-server.md)
- [docs/gamelift-anywhere.md](../../../gamelift-anywhere.md)
