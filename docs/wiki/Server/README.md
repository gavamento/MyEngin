# Server — ヘッドレス専用サーバ

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Server/`](../../../src/Server/) |
| 層 | 実行ファイル（`Server.exe`） |
| 関連する仕様 | engine_spec.md §11.5、[ADR-022](../../adr/ADR-022-dedicated-server.md)、[docs/gamelift-anywhere.md](../../gamelift-anywhere.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

窓、GPU、音声出力を作らずにシミュレーションを回す、入力確定型の専用サーバである。
Tick ごとの全レーン入力をサーバが確定してから配り、自分も同じ Tick を実行する。ワールドの状態は配らない。

このフォルダが受け持つのは次である。

- コマンドラインの解析と終了コード
- UDP の受信と送信、実時間 60 Hz のペース、`.rep` の記録、セッションの開始と終了
- ホスティング先の差し替え（[Hosting](Hosting/README.md)）
- Ctrl+C と名前付きイベントによる停止要求

次は受け持たない。

- 入力の確定、締め切り、途中参加のプロトコル → `ServerSession`（[Engine/Net](../Engine/Engine/Net/README.md)、[サーバ構成](../Engine/Engine/Net/サーバ構成.md)）
- 窓なしでシミュレーションを組み立てて 1 Tick 回すこと → `HeadlessSim`（[Engine/Loop](../Engine/Engine/Loop/HeadlessSimとSimInit.md)）
- `.rep` の形式 → [Engine/Replay](../Engine/Engine/Replay/README.md)

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`ServerMain.cpp`](../../../src/Server/ServerMain.cpp) | `wmain`。引数解析、ホスティングの生成、起動モードの分岐、ヘッドレスの自己検査 |
| [`ServerLoop.h`](../../../src/Server/ServerLoop.h) / [`.cpp`](../../../src/Server/ServerLoop.cpp) | 実運用ループ `RunServerLoop`、宛先の表 `PeerTable`、セッションの幕引き |
| [`StopRequest.h`](../../../src/Server/StopRequest.h) / [`.cpp`](../../../src/Server/StopRequest.cpp) | 停止要求の受け口 |
| [`ServerSelfTest.h`](../../../src/Server/ServerSelfTest.h) / [`.cpp`](../../../src/Server/ServerSelfTest.cpp) | `Server.exe --selftest` |
| [`Hosting/`](../../../src/Server/Hosting/) | ローカルと GameLift のホスティング。[別ページ](Hosting/README.md) |

## 3. 全体図

```mermaid
flowchart LR
    Client["クライアント"] -->|"UDP 入力"| Sock["UdpSocket"]
    Sock --> Peers["PeerTable<br>宛先とキーの表"]
    Peers --> Session["ServerSession<br>入力の確定"]
    Host["IHostingProvider"] -->|"Poll の出来事"| Loop["RunServerLoop"]
    Stop["StopRequest"] -->|"Terminate"| Loop
    Session -->|"確定した入力"| Loop
    Loop --> Sim["HeadlessSim の RunTick"]
    Loop --> Rep["ReplayRecorder<br>.rep"]
    Session -->|"UDP 確定入力とスナップショット"| Client
```

## 4. 起動モードと引数（`ServerMain.cpp`）

```mermaid
flowchart TD
    A["wmain"] --> B{"--selftest があるか"}
    B -->|"はい"| ST["RunServerSelfTest"]
    B -->|"いいえ"| C["引数を解析<br>共通分は ParseEngineCliFlag"]
    C --> D{"差分ツールの指定か"}
    D -->|"はい"| E["--hash-diff / --rep-diff<br>--write-content-manifest"]
    D -->|"いいえ"| F{"--replay-verify があるか"}
    F -->|"はい"| V["HeadlessSim の VerifyReplay"]
    F -->|"いいえ"| L["RunLiveServer"]
```

`--selftest` は他の引数の解析より前に判定する。`--replay-ticks` を指定したかどうかもここで記録する。
指定していないときの既定値 600 は記録用の値なので、サーバの打ち切りには使わない。

GPU 系の共通フラグ（`--warp` など）は受け取って読み捨てる。CI が全 exe に同じ `MYE_EXTRA_ARGS` を付けるためである。

### 4.1 サーバ固有の引数（`ServerOptions`）

| 引数 | メンバー | 既定値 | 意味 |
|---|---|---|---|
| `--port N` | `port` | 7777 | UDP ポート（1〜65535） |
| `--hosting NAME` | `hosting` | `local` | `local` / `gamelift` / `gamelift-managed` |
| `--max-players N` | `maxPlayers` | `kMaxPlayers` | レーン数（1〜`kMaxPlayers`） |
| `--net-deadline N` | `deadlineTicks` | `kServerDefaultDeadlineTicks` | 入力の締め切り（Tick） |
| `--net-rejoin-timeout N` | `rejoinTimeoutTicks` | `kServerDefaultRejoinTimeoutTicks` | 切断したレーンを予約しておく期間（Tick） |
| `--exit-when-empty` | `exitWhenEmpty` | false | 参加者が全員いなくなったら終了 |
| `--loopback` | `loopback` | false | `127.0.0.1` だけに bind する |
| `--server-timeout SEC` | `timeoutSec` | 0 | 実時間の上限。0 は無効 |
| `--stop-event NAME` | `stopEvent` | 空 | 既存の名前付きイベント。立つと停止する |
| `--log-dir DIR` | `logDir` | 空 | stdout と stderr を `DIR\server-<pid>.log` へ向ける |
| `--gamelift-*` | `gameLiftWsUrl` ほか | 空 | GameLift Anywhere の接続情報 |

`--net-delay`（0〜30）と `--net-loss`（0〜100）は共通 CLI の値で、範囲外は起動前に拒否する。
矛盾した値は黙って直さず、終了コード 1 にする。

### 4.2 終了コード

| コード | 意味 |
|---|---|
| 0 | 正常終了。`--replay-verify` では全 Tick 一致 |
| 1 | 失敗、引数の誤り、検証の不一致 |
| 2 | 読み込まれてはならない DLL があった、シャドウコピー先が分離されていない、ダンプが読めない |
| 5（`kServerExitTimeout`） | `--server-timeout` で打ち切った |

### 4.3 ヘッドレスであることの自己検査

`Server.exe` は `Engine.lib` をリンクするので D3D などの import を持つ。ただし、すべて `/DELAYLOAD` なので、関数を呼ばなければ DLL はロードされない（`build/Server.vcxproj`）。
`CheckForbiddenModules` は終了前に `GetModuleHandleW` で次を調べ、ロードされていれば終了コード 2 にする。

`d3d11.dll`、`dxgi.dll`、`d3dcompiler_47.dll`、`xaudio2_9.dll`、`xinput9_1_0.dll`、`nethost.dll`

`ShadowCopyIsIsolated` は、DLL のシャドウコピー先が Editor / Runtime の `cache\hot` と別であることを確かめる。

## 5. 主要な型

### 5.1 `ServerLoopConfig`（`ServerLoop.h`）

| メンバー | 型 | 意味 |
|---|---|---|
| `port` / `loopbackOnly` | `uint16_t` / `bool` | 待受先 |
| `session` | `SessionConfig` | 人数、入力遅延、締め切り、予約期間、`configBits` など |
| `lossPercent` | `uint32_t` | 送信パケットを故意に捨てる割合。sim には入らない |
| `replayRecordPath` | `std::wstring` | 空でなければ確定 Tick を `.rep` に記録する |
| `tickLimit` | `int64_t` | 0 より大きければ、この Tick 数で終了 |
| `exitWhenEmpty` / `emptyGraceMs` | `bool` / `uint32_t` | 無人終了と、その猶予（既定 2000 ms） |
| `timeoutSec` | `uint32_t` | 実時間の上限（秒） |
| `statsIntervalSec` | `uint32_t` | 統計ログの間隔（既定 5 秒） |
| `crashTestKind` / `crashAtTick` | `uint8_t` / `int64_t` | 検証用の意図的なクラッシュ |
| `stop` | `const StopRequest*` | 停止要求 |
| `extraLogPaths` | `std::vector<std::wstring>` | ホスティングに回収を頼むログ |

### 5.2 `PeerTable`

宛先（IPv4 とポート）を、`ServerSession` が使う不透明なキーに対応させる表である。

| メンバー | 型 | 意味 |
|---|---|---|
| `entries_` | `std::vector<Entry>` | `NetAddress` とキーの組 |
| `nextKey_` | `uint32_t` | 次に払い出すキー。1 から始まり、再利用しない |
| `fullReported_` | `bool` | 満杯のエラーを出したか |
| `ignoredWhileFull_` | `uint64_t` | 満杯で無視した回数 |

- キーを再利用しないのは、`ServerSession` がレーンの持ち主をキーで覚えているためである。古い持ち主と新しい宛先が同じキーになると取り違える。
- 上限は `kMaxAddrs`（1024）。再接続は新しいエフェメラルポートから来るので、`Sweep` で回収しないと表が埋まる。
- 探索は線形で O(n)。

### 5.3 `StopRequest`

| メンバー | 型 | 意味 |
|---|---|---|
| `event_` | `HANDLE` | `OpenEventW` で開いた名前付きイベント（`SYNCHRONIZE` のみ） |
| `handlerInstalled_` | `bool` | コンソールハンドラを入れたか |
| `latched_` | `bool` | 一度立ったら保持する。メインスレッドだけが触る |

コンソールハンドラは別スレッドから呼ばれる。ハンドラはファイル内の `std::atomic<bool> g_consoleStop` を立てるだけで、処理はメインスレッドが `Requested` で行う。
`OpenEvent` はイベントを作らない。開けないのは呼び出し側の誤りとして扱い、sim の起動前に終了コード 1 にする。

## 6. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `MakeHosting` | `ServerOptions` → ホスティングを生成。`gamelift` は不足している接続情報をまとめて表示する → `unique_ptr`（失敗は null） | `RunLiveServer` |
| `RedirectLogToFile` | ディレクトリ → ファイルを共有読み取り可で開き、`_dup2` で fd 1 と 2 を差し替える → ファイルの絶対パス | `wmain` |
| `RunLiveServer` | 起動設定 → ホスティング生成、sim 初期化、`ServerLoopConfig` の組み立て、ループ実行 → 終了コード | `wmain` |
| `RunServerLoop(sim, hosting, cfg)` | 初期化済みの sim → 6.1 の処理 → `kServerExit*`。sim の状態と `.rep` を書く | `RunLiveServer`、`ServerSelfTest.cpp` |
| `InterpretHostingEvents` | 出来事の列 → `HostingDecision`（開始するか、上書き値、終了するか） | `RunServerLoop` |
| `CloseSession` | `recorder` → `.rep` を閉じてから `NotifySessionEnded` → 閉じられたか | `RunServerLoop` |

`MakeHosting` は sim の起動より先に呼ぶ。接続情報の不足を、数秒かかる起動の前に知らせるためである。

`CrashHandlerScope` は `HeadlessSim` より後に宣言する。デストラクタが逆順に走るので、ハンドラが破棄済みの sim を指さない。

## 7. 処理の流れ

### 7.1 起動からセッション開始まで

```mermaid
sequenceDiagram
    participant M as RunLiveServer
    participant H as IHostingProvider
    participant S as HeadlessSim
    participant L as RunServerLoop
    M->>H: MakeHosting で生成
    M->>S: Init
    M->>H: Init（GameLift は InitSDK）
    M->>M: stop.InstallConsoleHandler
    M->>L: sim と hosting と cfg
    L->>L: UDP ソケットを開く
    L->>H: NotifyReady（ポートとログのパス）
    loop StartSession か Terminate まで 5 ms 間隔
        L->>H: Poll と停止要求の確認
    end
    L->>S: 開始スナップショットを撮る
    L->>L: ReplayRecorder を開始し ServerSession を初期化
```

コンソールハンドラは `hosting.Init` の後で入れる。`InitSDK` は最大 30 秒かかるので、その間の Ctrl+C は既定どおり即時終了にする。

`hosting.Init` が失敗した場合は `TerminateProcess` で終了する。切り離した SDK のスレッドが動いたまま終了処理に入るのを避けるためである。

### 7.2 主ループの 1 周

順序は固定である。コメントは engine_spec の 4.1.4 を参照している。

```mermaid
flowchart TD
    R["1. 受信<br>最大 512 データグラム"] --> H["2. ホスティングの出来事<br>停止要求を Terminate として足す"]
    H --> C["3. TryConfirm で確定<br>RunTick して .rep へ記録<br>最大 8 Tick"]
    C --> P["4. session.Pump で送信<br>peers.Sweep で宛先を回収"]
    P --> E["5. 終了条件<br>無人か時間切れ"]
    E --> ST["6. 統計ログ"]
    ST --> W["7. 仕事がなければ Sleep 1 ms"]
    W --> R
```

- 知らない宛先は、Hello パケットだけを `PeerTable` に登録する。
- `.rep` への記録は送信より先に行う。記録していない結果を外へ出さない。
- 1 周で確定する Tick は `kMaxConfirmsPerIteration`（8）までにする。受信と送信が止まらないようにするためである。
- 受信か確定があった周は眠らない。追いつき中に Tick を遅らせないためである。
- ループ中は `timeBeginPeriod(1)` でスリープの精度を 1 ms にする。`TimerResolutionScope` が終了時に必ず戻す。

### 7.3 幕引き

`Terminate`、全員退出、Tick 上限、時間切れのどれで終わる場合も `CloseSession` を通る。
`.rep` を閉じてから `NotifySessionEnded` を呼ぶ。知らせた直後にプロセスが片付けられても、`.rep` は完成している。
その後、平均と最大の Tick 時間、参加・再接続・代替入力・再同期の回数、レーンごとの代替入力の割合をログに出す。
4 人のときの平均 Tick 時間が 4.0 ms を超えると警告する（停止はしない）。

## 8. アルゴリズム解説

### 8.1 非決定な出来事を確定入力に変換する

到着順、到着時刻、ロス、SDK のスレッド、実時間は非決定である。
サーバは、それらを `ServerSession::TryConfirm` が返す値（レーン入力 4 本と `SystemInputTick`）に 1 回だけ変換する。sim はその値だけを見る。

このため、サーバが記録した `.rep` は、どの PC で再生しても同じハッシュ列になる。状態配信型を採らなかった理由の 1 つがこれである（ADR-022 決定 1）。

### 8.2 `.rep` の逐次書き出し

`recorder.Start` に `kServerReplayFlushTicks`（60）を渡す。60 Tick（1 秒）ごとに flush する。
異常終了しても、flush 済みの Tick までは読める。失う記録は最大 1 秒ぶんである。

### 8.3 ループ内の実時間の扱い

`SteadyClock` の時刻は、締め切り判定、無人の猶予、時間切れ、統計にだけ使う。
セッション ID は実時間とポートのハッシュで作る。ハンドシェイク用の値で、sim には入らない。
故意のロスに使う `Pcg32` は、ワールドの RNG とは別のインスタンスである。

## 9. 前提と落とし穴

- **sim へ入る経路は確定入力だけにする。** ホスティングの出来事や受信の内容を、直接ワールドに書かない。
- **ホスティングの出来事は `Poll` で受ける。** 別スレッドのコールバックは、実装側がキューに積む。
- **`IHostingProvider` の呼び出しはメインスレッドで行う。** `ValidatePlayer` などは同期呼び出しになりうる。GameLift への通信が詰まると Tick が遅れる（結果は変わらない）。
- **レーン数は sim の構築時に決まる。** `cfg.session.playerCount` が `sim.PlayerCount()` と違うと、ループは開始せず失敗する。
- **stdout は行ごとに届ける。** 出力先がファイルやパイプだと CRT は全バッファにするので、`_IONBF` にしている。
- **`server` の層。** `check_rules` の規則 13 により、sim 側は `Server/` を include できない（engine_spec.md §11.2）。
- **名前空間。** `ServerLoop` などは `mye` 名前空間にある。`ServerMain.cpp` 内の補助は無名名前空間に閉じる。

## 10. テスト

`Server.exe --selftest` が [`ServerSelfTest.cpp`](../../../src/Server/ServerSelfTest.cpp) の `RunServerSelfTest` を回す。起動シーンを読むので、リポジトリのルートから実行する。

| テスト | 固定している性質 |
|---|---|
| `TestPeerTable` | キーは 1 始まりで再利用しない。`Sweep` で回収すると、上限の 5 倍の再接続も受けられる |
| `TestGameLiftHosting` | SDK のコールバックは `Poll` でだけ処理される。ほかは [Hosting](Hosting/README.md) |
| `TestManagedHosting` | マネージド EC2 は引数なしの `InitSDK` を 1 回呼ぶ |
| `TestStopRequest` | 存在しないイベントは開けない。立った要求は保持される |
| `TestSessionFunnel` | 記録中の `.rep` のヘッダは `tickCount` が 0。閉じると全 Tick が読める |
| `TestLoopTerminate` | 実ループで `Terminate` を受けると、`.rep` を閉じて `ProcessEnding` を 1 回送り、終了コード 0 |
| `TestLoopStopRequest` | セッション開始前の停止要求でも、`ProcessEnding` と `Destroy` を 1 回ずつ送る |
| `TestRealStopEventAndLog` | 子プロセスの `Server.exe` が `--stop-event` で止まる。ログが動作中に行ごとに読める |
| `TestRealConsoleTerminate` | Ctrl+Break で `.rep` が閉じ、終了コード 0 |

続けて、`RunNavDeterminismSelfTest`、`RunNavSurfaceSelfTest`、`RunNavAgentSelfTest`、`RunPerceptionSelfTest`、`RunBehaviorTreeSelfTest` を回す。
`Server.exe` でも Recast 系のハッシュが Editor と一致することを確かめる。

ほかに `tools\server_verify.bat`（実プロセスの通信）と、`tools\replay_verify.bat`（Release の `Server.exe --replay-verify`）がある。

## 11. 関連

- [Hosting](Hosting/README.md)
- [サーバ構成（Engine/Net）](../Engine/Engine/Net/サーバ構成.md)
- [HeadlessSim と SimInit](../Engine/Engine/Loop/HeadlessSimとSimInit.md)
- [ADR-022](../../adr/ADR-022-dedicated-server.md)、[docs/gamelift-anywhere.md](../../gamelift-anywhere.md)
