# Online — ロビー、P2P 中継、ホストのサーバ起動

| 項目 | 内容 |
|---|---|
| 対象フォルダ | [`src/Engine/Engine/Online/`](../../../../../src/Engine/Engine/Online/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §11、[ADR-031](../../../../adr/ADR-031-online-eos.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

ログイン、ロビー（参加コードで入る）、P2P データグラム、ボイスを抽象化し（`IOnlineService`）、ロビーの出来事をゲームのセッションへの接続に変える（`OnlineSession`）。トポロジはホスト兼サーバ（ADR-031）で、ホストの PC が `Server.exe` を子プロセスとして起こし、参加者のパケットはホストの Runtime がオンラインの P2P から受けて中継する。

★この層は sim を知らない。ゲームの通信は [サーバ構成](../Net/サーバ構成.md) の `ServerSession` / `ClientSession` の既存プロトコルを `SendPacket` / `ReceivePacket` で運ぶだけで、パケットの中身は見ない（`IOnlineService.h`）。

★ここにある値（ロビーの人数、発話中、表示名）はすべて機種依存・実時間依存で sim の外にある。ゲームの状態へ書き戻すと `.rep` が別 PC で再生できなくなる。sim に入るのは、ホストの `Server.exe` が確定入力（Join / Leave の `SystemInputTick`）へ変換した後だけである（`OnlineTypes.h`）。

★呼び出しはすべてメインスレッドから。SDK のコールバックは `Tick()` の中で処理し、返す値はフレームの途中で変わらない。

`IOnlineService` の実装は 3 つある。

| 実装 | 場所 | 用途 |
|---|---|---|
| `EosOnlineService` | [Eos/](Eos/README.md) | Epic Online Services。SDK を入れてビルドしたときだけ存在する |
| `LocalOnlineService` | このフォルダ | 同じ PC のプロセス同士を UDP で繋ぐ開発用の代役。製品には使わない |
| 無効 | — | `CreateOnlineService` が `nullptr` を返す |

## 2. 構成ファイル

| ファイル | 内容 |
|---|---|
| [`IOnlineService.h`](../../../../../src/Engine/Engine/Online/IOnlineService.h) | サービスのインターフェイスと `CreateOnlineService` の宣言 |
| [`OnlineTypes.h`](../../../../../src/Engine/Engine/Online/OnlineTypes.h) | 表示用の POD（`OnlineState`、`LobbyState`、`OnlineMember`、`OnlineLobbyView`）と上限値 |
| [`OnlineSettings.h`](../../../../../src/Engine/Engine/Online/OnlineSettings.h) / [`.cpp`](../../../../../src/Engine/Engine/Online/OnlineSettings.cpp) | `project_settings.json` の `"online"` 節の読み込み |
| [`OnlineSession.h`](../../../../../src/Engine/Engine/Online/OnlineSession.h) / [`.cpp`](../../../../../src/Engine/Engine/Online/OnlineSession.cpp) | ロビーとゲームのセッションの橋渡し。参加コード、分割と組み立て、中継 |
| [`HostServerProcess.h`](../../../../../src/Engine/Engine/Online/HostServerProcess.h) / [`.cpp`](../../../../../src/Engine/Engine/Online/HostServerProcess.cpp) | ホストが動かす `Server.exe`（子プロセス）の起動と停止 |
| [`LocalOnlineService.h`](../../../../../src/Engine/Engine/Online/LocalOnlineService.h) / [`.cpp`](../../../../../src/Engine/Engine/Online/LocalOnlineService.cpp) | 開発用の代役の実装 |
| [`OnlineFactory.cpp`](../../../../../src/Engine/Engine/Online/OnlineFactory.cpp) | `CreateOnlineService(backend)` |
| [`OnlineRedist.h`](../../../../../src/Engine/Engine/Online/OnlineRedist.h) / [`.cpp`](../../../../../src/Engine/Engine/Online/OnlineRedist.cpp) | ゲームの配布物に同梱する実行時ファイルの一覧 |
| [`OnlineSelfTest.h`](../../../../../src/Engine/Engine/Online/OnlineSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Online/OnlineSelfTest.cpp) | 自己テスト（M93） |
| [`Eos/`](Eos/README.md) | EOS の実装（`EosOnlineService.h` / `.cpp`、`EosRedist.h`） |

## 3. 全体図

```mermaid
flowchart LR
    subgraph HOST["ホストの PC"]
        HR["ホストの Runtime<br>ClientSession"]
        OS["OnlineSession<br>PumpHost"]
        SV["Server.exe<br>127.0.0.1:P"]
        HP["参加者ごとの<br>中継ソケット"]
    end
    subgraph JOIN["参加側の PC"]
        JR["参加側の Runtime<br>ClientSession"]
        BR["OnlineSession<br>中継 127.0.0.1:B"]
    end
    P2P["IOnlineService<br>P2P データグラム"]
    HR -->|"UDP"| SV
    JR -->|"UDP"| BR
    BR -->|"分割して送る"| P2P
    P2P -->|"組み立て"| OS
    OS --> HP
    HP -->|"UDP"| SV
```

★ホストのサーバは参加者ごとに別の UDP ソケットから受ける。サーバから見ると普通の 4 クライアントと区別が付かず、`Server.exe` の PeerTable がそのまま効く（`OnlineSession.h`）。

## 4. 主要な型

### 4.1 上限値（`OnlineTypes.h`）

| 定数 | 値 | 意味 |
|---|---|---|
| `kOnlineMaxMembers` | 4 | ロビーの上限。`kMaxPlayers` と同じ |
| `kOnlineIdChars` | 64 | ユーザー ID の文字数上限（EOS の Product User ID は 32 桁の hex） |
| `kOnlineNameChars` | 64 | 表示名（UTF-8） |
| `kOnlineJoinCodeChars` | 6 | 参加コードの文字数 |
| `kOnlineMaxPacket` | 1170 | P2P の 1 パケットの上限（`EOS_P2P_MAX_PACKET_SIZE` と同じ値） |

### 4.2 状態

| 列挙 | 値 |
|---|---|
| `OnlineState` | `Disabled`（設定が空、SDK 無しのビルド）、`LoggingIn`、`Ready`、`Failed` |
| `LobbyState` | `None`、`Creating`、`Searching`（参加コードで探している）、`Joining`、`InLobby`、`Failed`（次の操作で `None` へ） |
| `OnlinePhase` | `Offline`、`CreatingLobby`、`JoiningLobby`、`InSession`（中継が回っている）、`Error`（`Leave()` で `Offline` へ） |
| `OnlineBackend` | `None`（既定）、`Eos`、`Local` |

### 4.3 `OnlineSettings`

`project_settings.json` の `"online"` 節。

| メンバー | 既定値 | JSON |
|---|---|---|
| `backend` | `None` | `"backend": "eos" / "local" / "none"` |
| `displayName` | 空（Windows のユーザー名） | `"displayName"` |
| `productId`、`sandboxId`、`deploymentId`、`clientId`、`clientSecret` | 空 | `"eos": { ... }` |
| `voiceEnabled` | `true` | `"voice.enabled"` |
| `pushToTalk` | `false`（常時送信） | `"voice.pushToTalk"` |
| `pushToTalkKey` | `'T'` | `"voice.pushToTalkKey"`（英字 1 文字） |

★EOS の 5 つの値は Peer2Peer クライアントポリシーでは実行ファイルに同梱される前提の値で、秘密鍵ではない。ただし公開リポジトリには空で置き、配布ビルドの直前に埋める運用にする（`docs\eos-setup.md`）。`LoadOnlineSettings` は節が無いか壊れていれば既定値で `false` を返し、値の欠けは咎めない（サービスの `Init` が理由付きで失敗する）。

### 4.4 `HostServerLaunch`

| メンバー | 既定値 | 意味 |
|---|---|---|
| `serverExe` | 空 | 既定は実行ファイルと同じフォルダの `Server.exe`（`DefaultServerExePath`） |
| `projectRoot` / `sceneArgs` / `logPath` | 空 | プロジェクト、起動シーン、ログの行き先 |
| `port` | 0 | `FindFreeLoopbackPort` で起動時に選ぶ |
| `maxPlayers` / `inputDelay` | 4 / 3 | |
| `synthInput`、`useJobs`、`useSimCache`、`useCookCache`、`computeForceCpu` | | 決定論に効くオプション。ホスト自身の `EngineConfig` と一致させる（サーバが `Hello` の `configBits` を照合する） |

### 4.5 `OnlineConnectRequest`

`EngineLoop` へ渡す「ここへ `ClientSession` で繋げ」という要求。`target` は常に `127.0.0.1:<port>`（ホストは自分の `Server.exe`、参加側は中継のポート）。`playerSessionId` はオンラインのユーザー ID。

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `CreateOnlineService(backend)` | `None` → `nullptr`、`Local` → `LocalOnlineService`、`Eos` → SDK 付きのビルドなら `CreateEosOnlineService()`、無ければ WARN して `nullptr` |
| `OnlineSession::Attach(service, launch, settings)` | サービスを受け取る。`service` が null なら Phase は常に `Offline` |
| `OnlineSession::Host(codeOverride)` | 参加コードを作り（`--online-code` で固定可）、`CreateLobby(code, 4)` |
| `OnlineSession::Join(code)` | `JoinLobbyByCode` |
| `OnlineSession::Update()` | `service->Tick()` の後、1 フレームに 1 回（下の 6.1） |
| `OnlineSession::TakeConnectRequest(out)` | 接続の要求を 1 つ取り出す |
| `OnlineSession::NotifySessionEnded(reason, worldEnded)` | ゲームのセッションが終わったことを知らせる |
| `OnlineSession::RequestLeave` / `TakeLeaveRequest` | 窓の「退出」。自分のクライアントに `Bye` を送らせてから中継を畳む順序があるので、`EngineLoop` がフレーム境界で見て `Leave()` を呼ぶ |
| `OnlineSession::UpdatePushToTalk(keyDown)` | ★`InputSnapshot` には載せない。載せると `.rep` の中身がボイスの操作で変わる |
| `HostServerProcess::Start` / `Exited` / `Stop` | 子プロセスの起動、終了確認、強制終了 |
| `FindFreeLoopbackPort()` | 一度開いて閉じ、空いているポートを返す。失敗で 0 |
| `OnlineRedistFiles(backend)` | `Eos` なら `EosRedistFiles()`、それ以外は空。SDK の関数を参照しない |
| `LoadOnlineSettings` / `ParseOnlineBackend` / `OnlineBackendName` | 設定の読み込みと綴りの変換 |

`CreateOnlineService` を設定しているのは Runtime の main（`RuntimeMain.cpp` の `config.createOnlineService`）である。Engine.lib の中から呼ばないのは、`Server.exe`（Engine.lib をリンクする）に EOS SDK の import を持ち込まないためである（`IOnlineService.h`）。

## 6. 処理の流れ

### 6.1 ホストと参加

```mermaid
sequenceDiagram
    participant H as "ホスト OnlineSession"
    participant SV as "IOnlineService"
    participant J as "参加側 OnlineSession"
    participant EL as "EngineLoop"
    H->>SV: CreateLobby(code, 4)
    SV-->>H: InLobby（オーナー）
    H->>H: FindFreeLoopbackPort<br>HostServerProcess::Start
    H->>EL: 接続要求 127.0.0.1:P（30000 ミリ秒）
    J->>SV: JoinLobbyByCode(code)
    SV-->>J: InLobby
    J->>J: 中継ソケットを開く 127.0.0.1:B
    J->>EL: 接続要求 127.0.0.1:B（20000 ミリ秒）
    Note over H,J: InSession。以後 PumpHost / PumpJoin が中継
```

`Update()` のフェーズごとの処理:

| フェーズ | 処理 |
|---|---|
| `CreatingLobby` | ロビー作成が `Failed` なら `Fail`。`InLobby` でオーナーなら、空きポートで `Server.exe` を起こし、接続要求を作って `InSession` へ |
| `JoiningLobby` | 参加が `Failed` なら `Fail`。`InLobby` なら中継ソケット（任意ポート、ループバック）を開き、接続要求を作って `InSession` へ |
| `InSession`（ホスト） | `PumpHost`: サーバが終了していれば `Fail`。P2P で受けた断片を参加者ごとに組み立て、参加者専用ソケットからサーバへ送る。サーバからの返信は分割して参加者へ。ロビーを抜けた参加者の中継を畳む |
| `InSession`（参加側） | `PumpJoin`: ロビーから外れていれば `Fail`。自分のクライアントからの UDP をホストへ分割送信し、ホスト（`ownerId`）からの断片だけを組み立てて自分のクライアントへ |

ロビーを抜けた参加者の中継は畳むが、サーバ側はタイムアウトでレーンを予約にし、同じ ID で戻れば Rejoin になる（`PumpHost` のコメント）。

### 6.2 `HostServerProcess::Start`

コマンドラインに ` --hosting local --loopback --exit-when-empty` を付けて起動する。

- ★子はジョブオブジェクト（`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`）に入れる。ホストの Runtime が落ちても `Server.exe` が残らない。
- `CREATE_SUSPENDED` で作り、ジョブへ入れてから走らせる。入れる前に子が孫を作ると、孫がジョブの外に出るためである。
- ★サーバは `--loopback` で 127.0.0.1 にだけ bind する。外の参加者のパケットはホストの Runtime が中継するので、サーバのポートを外へ開ける必要がない。
- 全員が抜けた後は `--exit-when-empty` で自分から終わる。`Stop()` は残っていた場合の後始末である。

## 7. アルゴリズム解説

### 7.1 参加コード（`MakeJoinCode`）

`entropy`（時刻やプロセス ID など sim の外の値）を `HashBytes` で 64 ビットにし、下位 5 ビットずつ取って 32 文字の表 `"ABCDEFGHJKLMNPQRSTUVWXYZ23456789"` を引くことを 6 回繰り返す。紛らわしい I、O、0、1 は表に無い。

### 7.2 分割と組み立て

```mermaid
flowchart LR
    G["ゲームパケット"] --> F["Fragment<br>1167B ずつ"]
    F --> A["断片 0<br>seq / 0 / n"]
    F --> B["断片 1<br>seq / 1 / n"]
    A --> R["Reassembler::Push<br>got のビットを立てる"]
    B --> R
    R --> W["全ビットが揃えば<br>連結して返す"]
```

- 断片の先頭 3 バイトが `seq`（送り手ごとの通し番号）、`index`、`count`。本体は `kOnlineMaxPacket - 3` = 1167 バイトまで。
- 断片は最大 4 個（`kMaxFragments`）。これを超えるゲームパケットは ERROR ログを出して送らない。分割が要るのは `Confirmed`（最大 1.3 KB 程度）などだけである。
- 組み立て中は 1 パケット分だけ持つ。別の `seq` が来たら古いほうは欠けたものとして捨てる（UDP の欠落と同じ扱い）。

### 7.3 `LocalOnlineService`

- ロビーの場所は `47100 + HashBytes(参加コード) % 800` の 127.0.0.1 のポート。ホストがそこへ bind する。衝突したら作成が失敗する。
- ユーザー ID は `"local-<自分のポート>"`。P2P の宛先はその番号から引く。
- 制御フレームの先頭 1 バイトが種類: `kJoinRequest`=1、`kMemberList`=2、`kLeave`=3、`kData`=4、`kFull`=5、`kClosed`=6。
- 参加要求は 250 ミリ秒ごとに再送し、5000 ミリ秒でタイムアウト。
- ボイスは無い（`VoiceAvailable()` は常に `false`。送信とミュートの状態だけ持つ）。
- ★プロセス間の生存確認はしない。ホストが落ちたことはゲームのセッション（`ClientSession` のタイムアウト）が知らせる。

## 8. 前提と落とし穴

- オンラインの値をゲームの状態へ書かない（1 章）。ボイスのキー状態も `InputSnapshot` に載せない。
- `Init` は失敗しても `false` を返すだけで落ちない。オフラインで遊べるようにするためで、理由は `LastError()`。
- `SendPacket` の宛先はロビーのメンバーだけ、`size` は `kOnlineMaxPacket` 以下。順序と到達の保証は無く、再送はゲームのプロトコル側が持つ。
- `FindFreeLoopbackPort` はポートを閉じてからサーバが開くまでの間に他に取られる可能性がある。そのときはサーバの起動失敗として見える。
- 接続のタイムアウトは、ホストが 30000 ミリ秒（`kHostConnectTimeoutMs`）、参加側が 20000 ミリ秒（`kJoinConnectTimeoutMs`）。

## 9. テスト

[`OnlineSelfTest.cpp`](../../../../../src/Engine/Engine/Online/OnlineSelfTest.cpp) の `RunOnlineSelfTest()`（M93）。

| 区分 | 確かめること |
|---|---|
| 参加コード | 字と長さ |
| 同梱する実行時ファイル | `OnlineRedistFiles` の中身 |
| 中継の分割と組み立て | 欠けた断片、割り込み |
| local 実装のロビー | 1 プロセス内のループバック UDP で、作成 → 参加 → 双方向のデータ → 退出 |
| ABI v30 の `Online*` | `NetRuntimeInfo` の写しから、人数、名前（切り詰めと NUL 終端）、フラグ、参加コードを返し、範囲外は 0。ネット情報が無い（サーバ / ヘッドレス）ときは空のロビーを返す |

## 10. 関連

- [Eos](Eos/README.md) — EOS の実装
- [Net/サーバ構成.md](../Net/サーバ構成.md) — 中継で運ぶプロトコル
- [Net の入口](../Net/README.md)
- [Platform/Net](../../Platform/Net/README.md) — `UdpSocket`
- [ADR-031](../../../../adr/ADR-031-online-eos.md)、[engine_spec.md](../../../../../engine_spec.md) §11
