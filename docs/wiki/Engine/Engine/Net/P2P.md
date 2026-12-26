# P2P — 遅延ロックステップと予測ロールバック（2 人）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`NetSession.h`](../../../../../src/Engine/Engine/Net/NetSession.h) / [`.cpp`](../../../../../src/Engine/Engine/Net/NetSession.cpp)、[`NetRollback.h`](../../../../../src/Engine/Engine/Net/NetRollback.h) / [`.cpp`](../../../../../src/Engine/Engine/Net/NetRollback.cpp)、[`NetSelfTest.cpp`](../../../../../src/Engine/Engine/Net/NetSelfTest.cpp)。駆動は [`EngineLoop.cpp`](../../../../../src/Engine/Engine/Loop/EngineLoop.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §11.4、[ADR-013](../../../../adr/ADR-013-predictive-rollback-netcode.md) |
| 確認したコミット | `2863e97` |

[Net の入口](README.md) に戻る。

## 1. 役割

2 台の peer を UDP で直接つなぎ、同じ Tick 列を回す（M52h / M52i）。メッシュ、中継、NAT 越えは対象外（engine_spec.md §11.4）。

| 部品 | 受け持つこと |
|---|---|
| `NetSession` | ソケット、ハンドシェイク、入力リング、冗長送信、相手の確定ハッシュの受信 |
| `NetRollback` | 投機記録、Tick ごとのスナップショット、確定ハッシュの保持。ここが「確定」と「予測」の区別を持つ唯一の場所 |
| `EngineLoop` の lambda 群 | `BuildNetInputs`、`NetReady`、`NetReconcile`、`NetResimFrom`、`NetCommitConfirmed`、`NetCheckDesync` |

`NetRollback` も `NetSession` も純粋な器と方針で、復元と再シム（通常 Tick と同じ `RunOneTick`）は `EngineLoop` が回す。

## 2. 全体図

```mermaid
classDiagram
    class NetSession {
        socket_ : UdpSocket
        ring_ : InputSnapshot の配列
        stamp_ : tick 番号の配列
        nextNeededTick_
        peerNextNeededTick_
        localConfirmTick_ / Hash_
        peerHashTick_ / Value_
        Start()
        WaitUntilReady()
        Poll()
        SubmitLocalInput()
        LaneInput()
        PredictLane()
        SetLocalConfirmed()
        PeerHashFor()
    }
    class NetRollback {
        snaps_ : Slot の配列
        spec_ : NetSpecTick の配列
        confirmed_
        hashTick_ / hashValue_
        Begin()
        OnTickEnd()
        InputsMatch()
        MarkConfirmed()
        SnapshotBefore()
        NoteCommitted()
        CommittedHash()
    }
    class NetSpecTick {
        inputs
        hashAfter
        predicted
        sys / hasSys
        simulated
    }
    NetRollback "1" *-- "多" NetSpecTick
```

## 3. 主要な型

### 3.1 `NetConfig`

| メンバー | 既定値 | 意味 |
|---|---|---|
| `role` | `NetRole::None` | `Host` / `Join` |
| `port` | 7777 | ホストの待受ポート（`--net-host PORT`） |
| `joinTarget` | 空 | `--net-join HOST:PORT` |
| `playerCount` | 2 | M52 は 2 人固定 |
| `inputDelay` | 3 Tick | `--net-delay N` |
| `lossPercent` | 0 | `--net-loss N`。入力パケットを故意に捨てる割合 |
| `connectTimeoutMs` | 30000 ミリ秒 | 接続のタイムアウト |
| `stallTimeoutMs` | 20000 ミリ秒 | この間 1 パケットも来なければ切断とみなす |

### 3.2 `NetSession` の主なメンバー変数

| メンバー | 型 | 意味 |
|---|---|---|
| `state_` | `NetState` | `Idle` → `Connecting` → `Running`、または `Failed` / `Closed` |
| `sessionId_` | `uint64_t` | ホストが採番。参加側は `Accept` で確定する |
| `localIndex_` | `uint32_t` | 自分のレーン。ホストは 0、参加側は `Accept` の `assignedIndex`（1） |
| `ring_` / `stamp_` | `std::vector` | `[tick % kNetRingTicks][player]` の入力と、そこに入っている Tick 番号 |
| `nextNeededTick_` | `uint64_t` | これ未満の Tick は受け取っても捨てる（リング保護） |
| `peerNextNeededTick_` | `uint64_t` | 相手が未確認の最古の Tick。再送の起点 |
| `lastSubmitted_` / `hasSubmitted_` | | 最後に確定させた自レーンの Tick |
| `localConfirmTick_` / `localConfirmHash_` | `uint64_t` | 自分が主張する確定 checkpoint（送信ヘッダに載る） |
| `peerConfirmTick_` / `peerConfirmHash_` | `uint64_t` | 相手が最後に主張した確定点。後退させない |
| `peerHashTick_` / `peerHashValue_` | `uint64_t[kNetPeerHashRing]` | 受け取った checkpoint のリング。添字は `(tick / kNetHashCheckpoint) % kNetPeerHashRing` |
| `lossRng_` | `Pcg32` | ロス注入用の乱数。sim の RNG とは別のストリームで、ハッシュにも `.rep` にも影響しない |
| `pingMs_` | `float` | RTT の指数移動平均（`pingMs_ * 0.9 + rtt * 0.1`） |

### 3.3 `NetRollback` の定数とメンバー

| 定数 | 値 | 意味 |
|---|---|---|
| `kNetMaxSpeculation` | 8 Tick（133 ミリ秒） | P2P の予測上限。超えたら stall（ロックステップへ縮退） |
| `kNetMaxSpeculationClient` | 12 Tick（200 ミリ秒） | サーバ構成のクライアントの予測上限 |
| `kNetMaxSpeculationLimit` | 16 Tick | 実行時に選べる上限の最大値。配列の確保に使う |
| `kNetSpecRing` | `kNetMaxSpeculation + 4` = 12 | P2P のリング長 |
| `kNetSpecRingMax` | `kNetMaxSpeculationLimit + 4` = 20 | 配列の実長 |
| `kNetHashRing` | 256 | 確定ハッシュの保持長。相手の確定点はネットワーク遅延ぶん遅れて届く |

| メンバー | 型 | 意味 |
|---|---|---|
| `active_` | `bool` | 有効。スナップショットに失敗すると `false` |
| `maxSpec_` / `ringSize_` | `uint32_t` | 予測上限と、リングの剰余の法（`maxSpec_ + 4`） |
| `confirmed_` | `uint64_t` | 確定フロンティア。これ未満の Tick は覆らない |
| `snaps_` | `Slot[kNetSpecRingMax]` | 「tick が走る前」の blob。添字は `tick % ringSize_` |
| `spec_` / `specTick_` / `specValid_` | 配列 | 投機記録と、その Tick 番号と有効フラグ |
| `hashTick_` / `hashValue_` | `uint64_t[kNetHashRing]` | 確定ハッシュ。値 0 は空き |
| `rollbacks_`、`rollbackTicks_`、`maxDepth_`、`predictedTicks_`、`snapBytes_` | | 統計 |

`NetSpecTick`（1 Tick ぶんの投機記録）:

| メンバー | 意味 |
|---|---|
| `inputs[kMaxPlayers]` | その Tick が実際に消費した入力 |
| `hashAfter` | Tick 末のワールドハッシュ |
| `predicted` | 未確定のレーンを予測で埋めて走った |
| `sys` / `hasSys` | サーバ構成のシステム入力。再シムではこの記録値へ `ctx.systemInput` を差し替える |
| `simulated` | その Tick で sim を進めたか |

## 4. 主要な関数

### 4.1 `NetSession`

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Start(cfg, localId, startTick)` | 人数を検査し、リングを確保し、ソケットを開く（ホストは指定ポート、参加側は任意ポート）。ホストは `sessionId_` を作る。`Connecting` へ |
| `WaitUntilReady(pump)` | `Running` になるまで `Poll` を回す。参加側は 100 ミリ秒（`kJoinRetryMs`）ごとに `Join` を撃つ。`pump` が `false` を返すか `connectTimeoutMs` を過ぎたら `Failed` |
| `Poll()` | 1 回に最大 256 パケットを受けて `HandlePacket` へ。`Running` なら 50 ミリ秒ごとに `SendInputPacket(lastSubmitted_)` を送り直す。`stallTimeoutMs` を過ぎたら `Failed` |
| `SubmitLocalInput(tick, in)` | 自レーンの入力をリングに入れ、`SendInputPacket(tick)` で送る |
| `HasInputs(tick)` / `InputsFor(tick)` | 全レーンが揃っているか / `kMaxPlayers` 本の連続領域 |
| `LaneInput(tick, player)` | そのレーンの確定入力。未着なら `nullptr` |
| `PredictLane(tick, player)` | 予測値（下の 7.2） |
| `WaitForInputs(tick, maxWaitMs)` | 揃うまで最大 `maxWaitMs` だけ受信を回して待つ。sim には影響しない |
| `OnTickConsumed(tick)` | `nextNeededTick_` を `tick + 1` へ進める |
| `SetLocalConfirmed(tick, hash)` | 自分の確定 checkpoint を登録する。`hash == 0` は無視 |
| `PeerConfirmed` / `PeerHashFor` | 相手が最後に主張した確定点 / 指定 Tick の checkpoint |
| `Finish()` / `Close()` | 終了時に最後の入力を冗長送信して `Bye` / ソケットを閉じる |

`HandlePacket` の要点:

- magic か `proto` が違うパケットは静かに捨てる（待受ポートには何でも飛んでくる）。
- `Join`（ホスト側）: `Running` 中に同じ相手から来たら `Accept` を撃ち返す。参加側は `Accept` が落ちると `Join` を撃ち続けるので、無視すると参加側だけが待ち続けて固まる（★）。別の相手なら `Reject(Busy)`。`Connecting` 中なら `CompareNetIdentity` で照合し、合えば `Accept`（`assignedIndex = 1`）を返して `Running` へ。
- `Accept`（参加側）: 参加側からも `CompareNetIdentity` で照合する。片側だけの検査にしない。
- 確立後は、`sessionId` と送信元が一致しないパケットを捨てる。`lastAckTick` で再送起点を進め、`confirmHash != 0` なら checkpoint のリングに入れ、`echoTimeMs` から RTT を測る。
- `Input`: 自分のレーンを他人に書かせない。`count > kNetRedundancy` などの壊れたパケットは捨てる。各入力を `StoreInput` でリングに入れる。

`StoreInput` は、`[nextNeededTick_, nextNeededTick_ + kNetRingTicks)` の外の Tick を捨てる。素通しにすると、512 Tick 前の残党パケットが同じスロットへ書き込み、「今まさに要る Tick」を静かに壊す（★）。

### 4.2 `SendInputPacket(upToTick)`

```cpp
const uint64_t first = std::max(startTick_, peerNextNeededTick_);
...
sendWindow(first);            // 相手の未確認 tick から最大 8 本
const uint64_t recent = upToTick >= kNetRedundancy - 1
    ? std::max(startTick_, upToTick - (kNetRedundancy - 1)) : startTick_;
if (recent > first) {
    sendWindow(recent);       // 直近 8 本 (予測材料)
}
```

相手の未確認の Tick を必ず再送の窓に含める。直近だけを送ると、1 パケットの欠落が冗長数を超えた後、相手が永久に進めなくなる（★）。予測側は古い Tick の消費を待たずに先へ進むので、新しい入力も同時に送らないと相手の予測材料が届かず、相互に進捗が止まる（コメント）。再送元が入力リングから溢れていたら `Failed` にする。

### 4.3 `NetRollback`

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Begin(refs, startTick, maxSpeculation)` | 上限を 1..16 に丸め、`ringSize_ = maxSpec_ + 4`。`startTick` の前のスナップショットを撮る。失敗ならロックステップへ縮退 |
| `OnTickEnd(refs, ranTick, inputs, playerCount, hashAfter, predicted, simulated, sys)` | 投機記録を `spec_[ranTick % ringSize_]` に書き、Tick `ranTick + 1` の前のスナップショットを撮る（ここが唯一の撮影点）。撮れなければ無効化 |
| `Entry(tick)` | 投機記録。Tick 番号が一致しなければ `nullptr` |
| `MarkConfirmed(tick)` | 予測フラグを下ろす（予測が当たった） |
| `InputsMatch(tick, lanes, playerCount)` | 記録した入力と `memcmp` で比べる。`InputSnapshot` は明示パディング済みの POD なので `memcmp` でよい |
| `SystemMatch(tick, sys)` | 正規化済みのシステム入力同士をバイト比較 |
| `SnapshotBefore(tick)` | 「tick が走る前」の blob |
| `NoteCommitted(tick, hash)` / `CommittedHash(tick, out)` | 確定ハッシュの登録と参照 |

スナップショットのバッファはスロットごとに使い回す。毎 Tick の再確保を避けるためである（`TakeSnapshot` のコメント）。

### 4.4 `WriteNetDesyncBundle(crashRoot, rep, ring, dump, outDir)`

`<crashRoot>\crash\desync_<tick>_p<lane>\` に次を書く。フォルダ名にレーン番号を入れるのは、同じマシンの 2 プロセスが同じフォルダを上書きし合わないためである（★）。

| ファイル | 中身 |
|---|---|
| `local.rep` | `CrashRing` が常に持っている `.rep` イメージ（埋め込みスナップショット付き） |
| `local.dump` | 検出時点のフィールド単位ダンプ（`WriteHashDump`） |
| `desync.txt` | 割れた Tick、検出した Tick、役、レーン、双方のハッシュ、次に打つコマンド（`--rep-diff` → `--replay-verify --hash-dump-tick` → `--hash-diff`） |

## 5. 処理の流れ

### 5.1 ハンドシェイク

```mermaid
sequenceDiagram
    participant J as "参加側 NetSession"
    participant H as "ホスト NetSession"
    J->>H: Join（NetHandshakePayload: NetIdentity）
    Note over J: 100 ミリ秒ごとに再送
    H->>H: CompareNetIdentity
    alt 一致
        H-->>J: Accept（assignedIndex = 1、sessionId）
        J->>J: 自分側でも CompareNetIdentity
        Note over J,H: 両方 Running
    else 不一致
        H-->>J: Reject（reason = NetReject）
        Note over J: Failed、理由をログ
    end
```

ハンドシェイクは、プロトコル版、`MYE_API_VERSION`、`.rep` の版、スナップショットの版、レーン数、入力遅延、決定論に効く起動オプション、開始ワールドハッシュを比べ、最初の不一致で拒否する。desync の最大の原因を、後で追うのではなく入口で止める（engine_spec.md §11.4）。

### 5.2 1 Tick の流れ（`EngineLoop` 側）

```mermaid
sequenceDiagram
    participant EL as "EngineLoop"
    participant NS as "NetSession"
    participant RB as "NetRollback"
    participant P as "相手"
    EL->>EL: NetReconcile（Tick ループの直前）
    EL->>EL: NetReady(T)
    EL->>EL: BuildNetInputs(T)<br>確定値、無ければ PredictLane
    EL->>NS: SubmitLocalInput(T + inputDelay)
    NS->>P: Input（未確認分と直近 8 本）
    EL->>EL: RunOneTick
    EL->>RB: OnTickEnd(T, 入力, hash, predicted)
    P->>NS: Input（相手レーン、confirmTick / confirmHash）
    Note over EL: 次のフレーム
    EL->>RB: NetReconcile: 予測した Tick を確定値と照合
    alt 外れた Tick B がある
        EL->>RB: SnapshotBefore(B) を復元
        EL->>EL: B から現在まで RunOneTick で再シム
    end
    EL->>EL: NetCommitConfirmed<br>.rep へ記録、checkpoint を主張
    EL->>EL: NetCheckDesync
```

`NetReady(tick)` の判断:

| 条件 | 結果 |
|---|---|
| 予測が有効で、`tick - ConfirmedTick() >= MaxSpeculation()` | 確定フロンティアの Tick を `kNetStallWaitMs` だけ待ち、この Tick は走らせない（stall） |
| `HasInputs(tick)` | 走らせる |
| 予測が有効で上限内 | 待たずに走らせる |
| それ以外（予測なし） | 入力が揃うまで待つ（遅延ロックステップ） |

### 5.3 確定と desync の検出

`NetCommitConfirmed` は、`ConfirmedTick()` から現在の Tick まで、全レーンが確定していて投機記録の `predicted` が下りている Tick を順に確定させる。

1. 記録中なら `ReplayRecorder::RecordTick` で `.rep` へ書く。
2. `NoteCommitted` で確定ハッシュを登録する。
3. `OnTickConsumed` で入力リングの保護下限を進める。★投機 Tick で進めると、後から届いた本物の入力が「消費済み」として捨てられ、予測が永久に直らないまま走り続ける。
4. `tick % kNetHashCheckpoint == 0` の Tick を、最後に `SetLocalConfirmed` で主張する。

`NetCheckDesync` は、確定済みの checkpoint を古い順に相手の主張と突き合わせる（`netDesyncScan`）。相手の主張そのものがロスで落ちていて、相手の最新の主張が 4 checkpoint（32 Tick）より先へ進んでいたら、その checkpoint は諦めて次へ進む。不一致を見つけたら、`HashWorldDump` を撮って `WriteNetDesyncBundle` を書く。`config.netHaltOnDesync` なら終了コード 4 で止める（既定。`--net-no-halt-on-desync` で続行）。

## 6. アルゴリズム解説

### 6.1 遅延ロックステップ（M52h）

各 peer は、Tick T を走らせる直前に、自分のレーンの Tick `T + inputDelay` の入力を確定させて送る。1 Tick につきちょうど 1 回、構造的に送る。フレームの頭で送ると、Tick が走らないフレームで同じ目標 Tick へ違う値を送り直し、先に消費した相手が即 desync する（engine_spec.md §11.4、`EngineLoop.cpp` の★）。入力遅延のぶんだけ、相手の入力が届くまでの猶予ができる。

### 6.2 冗長送信による欠落の吸収

再送も順序制御もしない。毎パケットに相手の未確認の Tick から最大 8 本（`kNetRedundancy`）を載せる。同じ確定値の冗長送信なので、順序の入れ替わりと重複は結果を変えない。50 ミリ秒のキープアライブは装飾ではない。stall 中は入力を送らないので、相手が待っている落ちたパケットを誰も送り直さず、両者がデッドロックするためである（engine_spec.md §11.4、`Poll` の★）。

### 6.3 予測（`PredictLane`）

予測値は「`tick` より前で最も新しい確定値の繰り返し」である。「1 つ前の Tick の入力」ではない（`NetSession.h`）。遡る上限は `kNetRedundancy * 2` = 16 Tick で、手掛かりが無ければ `nullptr` を返し、呼び出し側がゼロ入力で埋める。

### 6.4 ロールバックと再シム（M52i）

```mermaid
flowchart TB
    A["NetReconcile<br>t = ConfirmedTick() から現在まで"] --> B{"HasInputs(t)"}
    B -->|"まだ"| Z["打ち切り"]
    B -->|"揃った"| C{"記録は predicted"}
    C -->|"いいえ"| N["次の t"]
    C -->|"はい"| D{"InputsMatch"}
    D -->|"一致"| E["MarkConfirmed"] --> N
    D -->|"不一致"| F["bad = t"]
    F --> G["NetResimFrom(bad)<br>CrashRing::Rewind<br>RestoreSimSnapshot<br>bad から現在まで RunOneTick"]
    G --> H["NoteRollback(depth)"]
    N --> B
    H --> I["NetCommitConfirmed"]
    Z --> I
```

`NetResimFrom` の要点（`EngineLoop.cpp`）:

- 先に `ApplyStructuralChanges` と `crashRing.Rewind(from)` を呼ぶ。
- 再シム中はエディタ更新（`tickServices.app`）と描画補間の採取（`prevWorld`）を止め、`tickServices.resim = true` にし、オーディオを止める（捨てた未来の音を断つ）。
- Tick ごとに `BuildNetInputs` で入力を組み直す。システム入力を持つ構成では、記録値へ `ctx.systemInput` を差し替える。ポーズ Tick も忠実になぞる（`ctx.simulateScripts = e->simulated`）。
- トレイルと GPU パーティクルはあえて落とさない。巻き戻しは最大 8 Tick で、毎回全部消すほうがちらつくためである。タイムトラベルとはここだけ方針が違う（★）。

計算量: 1 回の巻き戻しは深さ（最大 `maxSpec_` Tick）ぶんの `RunOneTick`。毎 Tick 1 回のスナップショット撮影がかかる。

### 6.5 checkpoint による desync 検出

8 確定 Tick ごとに `(tick, ハッシュ)` を主張し、入力パケットのヘッダに相乗りさせる。毎 Tick の主張にせず固定の刻みにするのは、「最後に届いた主張」と比べると比較する Tick が到着のタイミングで決まり、2 台が別々の Tick を desync として報告するからである（`kNetHashCheckpoint` の★、engine_spec.md §11.4）。厳密な最初の Tick は、2 本の `.rep` の `--rep-diff` で出す。

## 7. 前提と落とし穴

- **スナップショットは Tick 頭ではなく Tick 末に撮る。** 構造変更が空と保証されるのは `RunOneTick` の直後だけ（`NetRollback.h` の★）。
- **`NetReconcile` は Tick ループに入る直前に呼ぶ。** フレームの頭だと、前フレームのエディタ操作が積んだ構造変更を巻き込んで世界を差し替える（`EngineLoop.cpp` の★）。
- **予測 Tick のハッシュを相手へ出さない。** 確定 Tick のハッシュだけを `SetLocalConfirmed` へ渡す。`confirmHash == 0` は「まだ確定 Tick が無い」の予約値。
- **`--net-poke-tick N` は意図的に sim 状態を 1 フィールド壊す。** `net_verify.bat` のケース E が使う（engine_spec.md §11.4）。
- **`NetRuntimeInfo` の値（ping、ロールバック回数など）は機種依存。** スクリプトが表示に使うのはよいが、ハッシュ対象の状態へ書くと 8 Tick 以内に desync として検出される。

## 8. テスト

[`NetSelfTest.cpp`](../../../../../src/Engine/Engine/Net/NetSelfTest.cpp) の `RunNetSelfTest()`。1 プロセス内でホストと参加側をループバック UDP で実際に繋ぐ（待受ポートは任意）。

| 項目 | 固定している性質 |
|---|---|
| ワイヤ形式 | `NetPacketHeader` 64 バイト、`NetIdentity` 96 バイト、`NetHandshakePayload` 104 バイト、`InputSnapshot` 112 バイト、`kNetMaxPacket` = 64 + 8 × 112、`kNetProtoVersion == 6` |
| 指紋の照合 | 同じ指紋は一致し、各項目が自分の拒否理由を返す。`kNetCfgAllowGameMismatch` でゲーム DLL の違いだけが許され、コンテンツの違いは拒否のまま |
| ハンドシェイク | ループバックで接続でき、ホストがレーン 0、参加側がレーン 1。開始ワールドハッシュの違う相手は `NetReject::WorldHash` で拒否され、ホストは未接続のまま |
| 入力交換 | ロスありでもレーンが揃い、`--net-loss` 相当のロスが実際に捨てられている |
| 予測 | 相手レーンがリング経由で届き、未着の Tick は `LaneInput` が `nullptr`、`PredictLane` が直近の確定値を返す。Tick 0 には予測が無い。確定点がヘッダに相乗りして届く |
| `NetRollback` | `Begin` でスナップショット、`OnTickEnd` の投機記録、`InputsMatch`、`MarkConfirmed`、`SnapshotBefore` の復元で tick とハッシュが戻る、`CommittedHash` の 0 は空き、リングの剰余で古い記録が消える |

プロセス間の検証は `tools\net_verify.bat`。2 台の `.rep` がバイト一致し、1 プロセスの `--local-players 2 --synth-input` の参照とも一致することを要求する（engine_spec.md §11.4）。

## 9. 関連

- [Net の入口](README.md)、[サーバ構成.md](サーバ構成.md)
- [Replay/SimSnapshot.md](../Replay/SimSnapshot.md)、[Replay/CrashRing.md](../Replay/CrashRing.md)、[Replay/リプレイファイル.md](../Replay/リプレイファイル.md)
- [Loop](../Loop/README.md) — `EngineLoop` の P2P 駆動
- [ADR-013](../../../../adr/ADR-013-predictive-rollback-netcode.md)、[engine_spec.md](../../../../../engine_spec.md) §11.4
