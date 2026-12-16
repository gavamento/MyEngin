# Engine/Net — 予測ロールバック型のネットコード

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Net/`](../../../../../src/Engine/Engine/Net/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §11.4（Networked Determinism）、§11.5（Dedicated server）、[ADR-013](../../../../adr/ADR-013-predictive-rollback-netcode.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

複数のプロセスで同じシミュレーションを回すための通信層。engine_spec.md §11.4 は、この層の約束を次の 1 文で表す。

> **いつ** Tick が走るかは、実時間、パケットの到着、フレームレートに依存してよい。Tick が **何を** 消費するかは、確定した入力だけで決まる。

ネット層は sim 状態を 1 バイトも書かない（`NetSession.h` の★）。仕事は、Tick T が消費する入力レーンを全員ぶん揃えることだけである。

構成は 2 種類ある。

| 構成 | 役割（`NetRole`） | 確定の出どころ | 主な型 | 解説 |
|---|---|---|---|---|
| P2P（2 人） | `Host` / `Join` | 各レーンはそのレーンを持つ peer が決める | `NetSession`、`NetRollback` | [P2P.md](P2P.md) |
| 入力確定型の専用サーバ | `Server` / `Client` | サーバ 1 本が全レーンとシステム入力を決める | `ServerSession`、`ClientSession`、`ClientSimRunner` | [サーバ構成.md](サーバ構成.md) |

どちらも、遅れているレーンを予測で埋めて先へ進み、予測が外れたらスナップショットへ戻して再シムする（予測ロールバック）。

次は受け持たない。

- Tick を回すこと、記録すること → [Loop](../Loop/README.md)（`EngineLoop` が P2P の `NetReconcile` などを持つ）、`src/Server/`（専用サーバの `ServerLoop`）
- スナップショットとワールドハッシュ → [Replay](../Replay/README.md)
- システム入力の適用（`ApplySystemInput`）とレーン状態 → [Session](../Session/README.md)
- UDP ソケット → `src/Engine/Platform/Net/`（[Platform/Net](../../Platform/Net/README.md)）
- ロビーと P2P 中継 → [Online](../Online/README.md)

## 2. 構成ファイル

| ファイル | 役割 | 解説 |
|---|---|---|
| [`NetSession.h`](../../../../../src/Engine/Engine/Net/NetSession.h) / [`.cpp`](../../../../../src/Engine/Engine/Net/NetSession.cpp) | P2P のセッション（UDP、ハンドシェイク、入力リング、冗長送信、desync 用の確定ハッシュ）。共通のパケットヘッダと `kNetProtoVersion` もここ | [P2P.md](P2P.md) |
| [`NetRollback.h`](../../../../../src/Engine/Engine/Net/NetRollback.h) / [`.cpp`](../../../../../src/Engine/Engine/Net/NetRollback.cpp) | 予測ロールバックのリング（投機記録、スナップショット、確定ハッシュ）と desync バンドル | [P2P.md](P2P.md) |
| [`NetRuntime.h`](../../../../../src/Engine/Engine/Net/NetRuntime.h) | 上位へ見せる表示用の状態 `NetRuntimeInfo` | このページ §4 |
| [`NetSelfTest.h`](../../../../../src/Engine/Engine/Net/NetSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Net/NetSelfTest.cpp) | P2P のループバック通しテスト | [P2P.md](P2P.md) |
| [`NetProtocol.h`](../../../../../src/Engine/Engine/Net/NetProtocol.h) / [`.cpp`](../../../../../src/Engine/Engine/Net/NetProtocol.cpp) | サーバ構成のパケット本体、確定 Tick のワイヤ表現 | [サーバ構成.md](サーバ構成.md) |
| [`ServerSession.h`](../../../../../src/Engine/Engine/Net/ServerSession.h) / [`.cpp`](../../../../../src/Engine/Engine/Net/ServerSession.cpp) | サーバ側。確定入力の決定と配信、途中参加、再接続 | [サーバ構成.md](サーバ構成.md) |
| [`ClientSession.h`](../../../../../src/Engine/Engine/Net/ClientSession.h) / [`.cpp`](../../../../../src/Engine/Engine/Net/ClientSession.cpp) | クライアント側の通信。スナップショット受信、確定 Tick の受信、時刻同期 | [サーバ構成.md](サーバ構成.md) |
| [`ClientSimRunner.h`](../../../../../src/Engine/Engine/Net/ClientSimRunner.h) / [`.cpp`](../../../../../src/Engine/Engine/Net/ClientSimRunner.cpp) | クライアントの予測、ロールバック、再同期の駆動 | [サーバ構成.md](サーバ構成.md) |
| [`ServerNetSelfTest.h`](../../../../../src/Engine/Engine/Net/ServerNetSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Net/ServerNetSelfTest.cpp) | サーバ 1 + クライアント 3 を 1 プロセスで回す通しテスト | [サーバ構成.md](サーバ構成.md) |

## 3. 全体図

```mermaid
flowchart TB
    subgraph p2p["P2P（M52h / M52i）"]
        EL["EngineLoop<br>NetReconcile / NetResimFrom<br>NetCommitConfirmed / NetCheckDesync"]
        NS["NetSession"]
        RB1["NetRollback"]
        EL --> NS
        EL --> RB1
    end
    subgraph srv["専用サーバ構成（M81）"]
        SL["ServerLoop（src/Server）"] --> SS["ServerSession"]
        CSR["ClientSimRunner"] --> CS["ClientSession"]
        CSR --> RB2["NetRollback"]
        CS --> NP["NetProtocol<br>tick レコード"]
        SS --> NP
    end
    RB1 --> SN["Replay の<br>CaptureSimSnapshot<br>RestoreSimSnapshot"]
    RB2 --> SN
    NS --> UDP["UdpSocket"]
    SS -->|"NetSendFn"| T["トランスポート<br>実 UDP または偽物"]
    CS -->|"ClientSendFn"| T
```

`ServerSession` と `ClientSession` は、時計もソケットも内部で読まない。時刻は呼び出し側が `nowMs` で渡し、送信は関数オブジェクトで受け、受信は `OnPacket` へ押し込む。そのため、同じコードが実 UDP でも、1 プロセス内の偽のトランスポート（テスト）でも動く。

## 4. 主要な型

各ページに書いた。ここでは両構成に共通するものを示す。

### 4.1 プロトコルの定数（`NetSession.h`）

| 定数 | 値 | 意味 |
|---|---|---|
| `kNetProtoVersion` | 6 | プロトコル版。パケットのレイアウト（ヘッダ、`InputSnapshot`）かハンドシェイクの項目（`NetIdentity`）が変わったら上げる。v6（M81c）で `NetIdentity` が 64 → 96 バイトになった |
| `kNetMagic` | `0x4E45594D`（`'MYEN'`） | パケットの識別子 |
| `kNetRedundancy` | 8 Tick | P2P の 1 パケットに載せる入力の Tick 数 |
| `kNetRingTicks` | 512 Tick | P2P の入力リングの深さ |
| `kNetKeepAliveMs` | 50 ミリ秒 | キープアライブ兼再送の間隔 |
| `kNetHashCheckpoint` | 8 Tick | desync 照合の刻み。この倍数の Tick だけ確定ハッシュを主張する |
| `kNetPeerHashRing` | 64 | 受け取った checkpoint ハッシュの保持数（8 × 64 = 512 Tick ぶん） |

### 4.2 `NetMsg`（パケットの種類）

| 値 | 名前 | 向き | 構成 |
|---|---|---|---|
| 1 | `Join` | 参加側 → ホスト | P2P |
| 2 | `Accept` | ホスト → 参加側 | P2P |
| 3 | `Reject` | 拒否する側 → 相手 | P2P / サーバ |
| 4 | `Input` | 双方向 | P2P |
| 5 | `Bye` | 双方向 | P2P / サーバ |
| 6 | `Hello` | クライアント → サーバ | サーバ |
| 7 | `Welcome` | サーバ → クライアント | サーバ |
| 8 | `ClientInput` | クライアント → サーバ | サーバ |
| 9 | `Confirmed` | サーバ → クライアント | サーバ |
| 10 | `SnapshotChunk` | サーバ → クライアント | サーバ |
| 11 | `SnapshotAck` | クライアント → サーバ | サーバ |
| 12 | `ResyncRequest` | クライアント → サーバ | サーバ |

既存の値は動かさない（`NetMsg` のコメント）。

### 4.3 `NetPacketHeader`（64 バイト、両構成で共通）

| メンバー | 型 | P2P での意味 | サーバ構成での意味 |
|---|---|---|---|
| `magic` | `uint32_t` | `kNetMagic` | 同じ |
| `proto` | `uint16_t` | `kNetProtoVersion` | 同じ |
| `type` | `uint16_t` | `NetMsg` | 同じ |
| `sessionId` | `uint64_t` | ホストが採番。前回実行の残党パケットを弾く | サーバが採番。`Hello` だけ 0 |
| `playerIndex` | `uint32_t` | 送信者のレーン | `ClientInput` の送信者のレーン |
| `count` | `uint32_t` | 後続の `InputSnapshot` の本数 | 後続の入力か確定 Tick レコードの本数 |
| `baseTick` | `uint64_t` | 後続の先頭の Tick | 同じ |
| `lastAckTick` | `uint64_t` | 送信者が次に消費する Tick（相手の再送起点） | クライアントが次に必要な確定 Tick / サーバの確定フロンティア |
| `sendTimeMs` | `uint32_t` | 送信者のセッション内経過ミリ秒 | 同じ |
| `echoTimeMs` | `uint32_t` | 直前に受けた相手の `sendTimeMs`（RTT 計測） | 同じ |
| `confirmTick` | `uint64_t` | 送信者の最後の確定 checkpoint | クライアントの確定 checkpoint（サーバのログ用） |
| `confirmHash` | `uint64_t` | その Tick 末のハッシュ。0 は「まだ無い」 | 同じ |

リトルエンディアン固定で無変換（同一アーキテクチャ前提）。`static_assert` で 64 バイトを固定している。

### 4.4 `NetIdentity` と `NetReject`

接続前に照合する「同じものを走らせているか」の指紋（96 バイト）。P2P はハンドシェイクで、サーバ構成は `Hello` の本体で照合する。

| メンバー | 意味 |
|---|---|
| `prov` | `SimProvenance`。プロトコル、API、`.rep`、スキーマ、エンジン、ゲーム DLL、コンテンツの版とハッシュ。照合は `CompareProvenance` 1 本に任せる |
| `playerCount` / `inputDelay` | 人数と入力遅延（Tick） |
| `configBits` | 決定論に効く起動オプション（`NetConfigBits`。値の正本は `SessionConfigBits`） |
| `canvasW` / `canvasH` | UI キャンバス（M70b）。アスペクト比の違う 2 台を弾く |
| `referenceW` / `referenceH` | UI の基準解像度（M75c） |
| `fontMetricsHash` | フォント計測表のハッシュ（M75d）。Layout が sim の中でテキスト幅を読むため |
| `startWorldHash` | 開始時点のワールドハッシュ（同じシーンか） |

`CompareNetIdentity(a, b)` は最初に食い違った項目を `NetReject` で返す。順序は、出自（`CompareProvenance`）→ `PlayerCount` → `InputDelay` → `ConfigBits` → `Canvas` → `ReferenceSize` → `FontMetrics` → `WorldHash`。ワールドハッシュはほぼ何が違っても割れるので最後に言う（コメント）。`kNetCfgAllowGameMismatch` は照合の方針なので、`configBits` の比較から外す。立っていれば、GameLogic.dll の食い違いだけ WARN に落とす。`NetReject` の値はパケットに載るので、新しい理由は末尾に足す（★）。

### 4.5 `NetRuntimeInfo`（`NetRuntime.h`）

ネットセッションの状態を上位へ見せる POD。`EngineLoop` が毎フレーム 1 回だけ書き、エディタの NetWindow、ABI v13 の `NetXxx` スロット、ログが読む。専用サーバ（`HeadlessSim`）は起動時に固定値を 1 回だけ書く。

| グループ | 主なメンバー |
|---|---|
| 基本 | `active`、`connected`、`rollbackEnabled`、`role`、`localPlayer`、`playerCount`、`inputDelay`、`pingMs` |
| 予測ロールバック | `speculation`、`predictedTicks`、`rollbacks`、`rollbackTicks`、`maxRollbackDepth` |
| 確定点と desync | `confirmedTick`、`localHash`、`peerTick`、`peerHash`、`desync`、`desyncTick` |
| トランスポート統計 | `packetsSent`、`packetsRecv`、`packetsDropped`、`stalls`、`stallMs` |
| サーバ構成のクライアント | `playerId`、`laneState`、`lanePlayerId`、`arrivalMarginMs`、`resyncs`、`desyncs` |
| オンラインのロビー | `onlineMemberCount`、`onlineJoinCode`、`onlineMemberNames`、`onlineMemberFlags`（大きさは `kOnlineMembers` = 4、`kOnlineNameBytes` = 64） |

★載る値はすべて機種依存である。読んだ値を sim 状態へ書き戻さない。2 台のワールドハッシュが割れ、防波堤は desync 検出だけになる。用途は表示、カメラ、UI に限る。このヘッダは sim 側（`EngineApiTable.cpp`）から読まれるので、`Online\` を include しない（規則 13-a）。

## 5. 主要な関数

各ページを参照。

## 6. 処理の流れ

両構成に共通する 1 Tick の扱い:

```mermaid
flowchart LR
    A["自レーンの未来入力<br>T + inputDelay を<br>1 回だけ確定して送る"] --> B["Tick T の入力を組む<br>確定値、無ければ予測"]
    B --> C["RunOneTick"]
    C --> D["NetRollback::OnTickEnd<br>投機記録と<br>次 Tick 前のスナップショット"]
    D --> E["届いた確定値と照合<br>外れたら巻き戻して再シム"]
    E --> F["確定した Tick だけ<br>.rep に記録<br>checkpoint ハッシュを主張"]
    F --> G["相手の checkpoint と照合<br>desync ならバンドル"]
```

## 7. アルゴリズム解説

| 話題 | ページ |
|---|---|
| 遅延ロックステップ、冗長送信、予測（直近の確定値の繰り返し）、ロールバック、checkpoint による desync 検出 | [P2P.md](P2P.md) |
| 締め切りと代替入力、確定 Tick の差分なし配信、スナップショットの分割転送、時刻同期（到着余裕） | [サーバ構成.md](サーバ構成.md) |

## 8. 前提と落とし穴

- **ネット層は sim 状態を書かない。** sim へ入るのは確定入力（とサーバ構成のスナップショット）だけである。
- **自レーンの値は Tick ごとに 1 回だけ確定させる。** 同じ Tick へ違う値を 2 回送ると即 desync する。再シムで送り直してもいけない（`EngineLoop.cpp` の `NetResimFrom` の★）。
- **予測で走った Tick は記録せず、そのハッシュも外へ出さない。** 正常なロールバックが desync に化ける（`NetRollback.h` の★）。
- **`NetRuntimeInfo` と ABI の `NetPingMs` などは sim へ書き戻さない。** engine_spec.md §11.4 の「決定的でないもの」。
- **ネット中は C# レーンを止め、`LoadGame` を拒否する。** どちらもスナップショットに入らず、再シムできないため（engine_spec.md §11.4）。
- **同じアーキテクチャ（x64、リトルエンディアン）が前提。** パケットは構造体のバイト列を無変換で送る。

## 9. テスト

| テスト | 内容 | 詳細 |
|---|---|---|
| `RunNetSelfTest` | P2P をループバック UDP で実際に繋ぐ。レイアウトの大きさ、指紋の照合、ハンドシェイク、ロス下の入力交換、予測、`NetRollback` のリング | [P2P.md](P2P.md) |
| `RunServerNetSelfTest` | サーバ 1 + クライアント 3 を 1 プロセスの仮想時刻と偽トランスポートで回す。途中参加、締め切り超過、順序独立、欠番、desync、予測上限、時刻同期 | [サーバ構成.md](サーバ構成.md) |

プロセスをまたぐ通し検証は `tools\net_verify.bat`（P2P）と `tools\server_verify.bat`（サーバ構成、M81e）が行う。

## 10. 関連

- [P2P.md](P2P.md)、[サーバ構成.md](サーバ構成.md)
- [Replay](../Replay/README.md) — スナップショット、ワールドハッシュ、`.rep`、`CrashRing`
- [Session](../Session/README.md) — `SessionConfig`、`SystemInputTick`、`ApplySystemInput`
- [Online](../Online/README.md) — ロビーと P2P 中継（サーバ構成のパケットを運ぶ）
- [Loop](../Loop/README.md) — `EngineLoop`、`HeadlessSim`
- [engine_spec.md](../../../../../engine_spec.md) §11.4、§11.5
- [ADR-013 予測ロールバックのネットコード](../../../../adr/ADR-013-predictive-rollback-netcode.md)
