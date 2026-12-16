# Engine/Replay — リプレイ、ワールドハッシュ、スナップショット、タイムトラベル

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Replay/`](../../../../../src/Engine/Engine/Replay/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §11（Debug/Release Consistency Policy）、特に §11.3。[ADR-004](../../../../adr/ADR-004-replay-consistency.md)、[ADR-018](../../../../adr/ADR-018-whatif-branches.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

同じ初期状態と同じ入力から同じ結果が出ることを、機械的に確かめるための部品をまとめたフォルダ。次を受け持つ。

- ワールド状態を 1 つの 64 bit 値に畳むこと（`HashWorld`）と、フィールド単位のダンプと差分（`HashWorldDump` / `DiffHashDumps`）
- 入力列と Tick ごとのハッシュを `.rep` ファイルへ記録し、再生して照合すること（`ReplayRecorder` / `ReplayPlayer`）
- ある Tick の sim 状態を丸ごと保存し、ビット同一に戻すこと（`CaptureSimSnapshot` / `RestoreSimSnapshot`）
- クラッシュした瞬間に `.rep` を書き出せるよう、常に `.rep` の形のバイト列を持っておくこと（`CrashRing`）
- エディタのタイムトラベル（過去の Tick へ戻る）と What-if 分岐（`TimeTravel`、`GhostTrack`、`InputOverride`）

次は受け持たない。

- Tick を実際に回すこと（`RunOneTick`）、記録・照合・シーク・再シムの呼び出し → `src/Engine/Engine/Loop/`（[Loop](../Loop/README.md)）。このフォルダは器と方針だけを持ち、エンジンの参照を持たない。
- `World` 自体のバイト列化（`World::SnapshotWrite` / `World::SnapshotRead`）→ [Core/Ecs/World.md](../../Core/Ecs/World.md)
- ネット対戦の予測ロールバックの駆動 → [Net](../Net/README.md)。スナップショットはこのフォルダの部品を使う。
- `SessionConfig` や `SystemInputTick` などのセッション型 → [Session](../Session/README.md)

## 2. 構成ファイル

| ファイル | 役割 | 解説 |
|---|---|---|
| [`WorldHasher.h`](../../../../../src/Engine/Engine/Replay/WorldHasher.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/WorldHasher.cpp) | ワールドハッシュの 3 出口、ダンプの書き出し・読み込み・差分 | [WorldHasher.md](WorldHasher.md) |
| [`WorldHasherSelfTest.h`](../../../../../src/Engine/Engine/Replay/WorldHasherSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/WorldHasherSelfTest.cpp) | 3 出口の一致とダンプ差分の回帰テスト | [WorldHasher.md](WorldHasher.md) |
| [`Replay.h`](../../../../../src/Engine/Engine/Replay/Replay.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/Replay.cpp) | `.rep` の形式、記録、読み込み、合否判定、2 本の `.rep` の突き合わせ | [リプレイファイル.md](リプレイファイル.md) |
| [`SimSnapshot.h`](../../../../../src/Engine/Engine/Replay/SimSnapshot.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/SimSnapshot.cpp) | sim スナップショット blob の撮影と復元、ハッシュ源の束 `SimSourcesOf` | [SimSnapshot.md](SimSnapshot.md) |
| [`SimSnapshotSelfTest.h`](../../../../../src/Engine/Engine/Replay/SimSnapshotSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/SimSnapshotSelfTest.cpp) | 撮って壊して戻す回帰テスト | [SimSnapshot.md](SimSnapshot.md) |
| [`CrashRing.h`](../../../../../src/Engine/Engine/Replay/CrashRing.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/CrashRing.cpp) | クラッシュ時に書き出す `.rep` のリング | [CrashRing.md](CrashRing.md) |
| [`CrashRingSelfTest.h`](../../../../../src/Engine/Engine/Replay/CrashRingSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/CrashRingSelfTest.cpp) | リングと、ハンドラ内で使う固定バッファ書式化の回帰テスト | [CrashRing.md](CrashRing.md) |
| [`TimeTravel.h`](../../../../../src/Engine/Engine/Replay/TimeTravel.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/TimeTravel.cpp) | タイムトラベルのリングと分岐のツリー | [TimeTravel.md](TimeTravel.md) |
| [`TimeTravelSelfTest.h`](../../../../../src/Engine/Engine/Replay/TimeTravelSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/TimeTravelSelfTest.cpp) | リングの方針（分岐、追い出し、ホールド）の回帰テスト | [TimeTravel.md](TimeTravel.md) |
| [`GhostTrack.h`](../../../../../src/Engine/Engine/Replay/GhostTrack.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/GhostTrack.cpp) | 分岐の未来を描くための、Tick ごとのワールド行列の列 | [TimeTravel.md](TimeTravel.md) |
| [`InputOverride.h`](../../../../../src/Engine/Engine/Replay/InputOverride.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/InputOverride.cpp) | What-if の「入力を変えて分岐する」ための入力の上書き | [TimeTravel.md](TimeTravel.md) |

## 3. 全体図

```mermaid
flowchart TB
    subgraph loop["Loop（呼び出し側）"]
        TR["TickRunner / EngineLoop<br>RunOneTick"]
    end
    subgraph replay["Replay"]
        SS["SimSourcesOf<br>SimRefs::HashSources"]
        WH["HashWorld<br>HashWorldDetailed<br>HashWorldDump"]
        SN["CaptureSimSnapshot<br>RestoreSimSnapshot"]
        RR["ReplayRecorder"]
        RP["ReplayPlayer"]
        CR["CrashRing"]
        TT["TimeTravel"]
    end
    NET["Net の NetRollback"]
    TR -->|"Tick 末"| WH
    SS --> WH
    WH -->|"worldHash"| RR
    WH -->|"実測値"| RP
    TR -->|"入力"| RR
    RP -->|"記録入力"| TR
    SN --> CR
    SN --> TT
    SN --> NET
    SN -->|"開始状態の blob"| RR
    CR -->|".rep イメージ"| RP
```

ハッシュとスナップショットは同じ範囲（sim レーン）を対象にする。engine_spec.md §11.3 はこれを「3 点セットの契約」と呼ぶ。ECS の外にある sim 状態（パーティクルの池など）は、(1) 池そのもの、(2) `SimSources` 経由の `WorldHasher` の節、(3) `SimRefs` 経由の `SimSnapshot` の節、の 3 つを揃えて配線する。片方だけ配線すると、リプレイの照合は通るのに巻き戻し（タイムトラベルやロールバック）だけが食い違う。

## 4. 主要な型

詳細は各ページに書いた。ここでは一覧だけを示す。

| 型 | 置き場所 | 役割 |
|---|---|---|
| `SimSources` | `WorldHasher.h` | ハッシュに畳む ECS 外の sim 状態へのポインタの束 |
| `HashDump` / `HashDumpDiff` | `WorldHasher.h` | フィールド単位のダンプと、その差分の集計 |
| `MyeReplayHeader` | `Replay.h` | `.rep` のヘッダ（v9）。`MyeReplayHeaderV8` は v8 の読み込み専用 |
| `ReplayRecorder` / `ReplayPlayer` | `Replay.h` | 記録と再生 |
| `SimRefs` | `SimSnapshot.h` | スナップショットの撮影と復元に使う参照の束 |
| `CrashRing` / `CrashRingConfig` / `CrashPayload` | `CrashRing.h` | クラッシュ時の `.rep` リング |
| `TimeTravel` / `TimeTravelBranch` / `TimeTravelEntry` / `TimeTravelSnap` | `TimeTravel.h` | タイムトラベルのリングと分岐 |
| `GhostTrack` / `GhostKey` | `GhostTrack.h` | 分岐の未来の行列列 |
| `InputOverride` / `InputOverrideSet` | `InputOverride.h` | 入力の上書き |

版の定数:

| 定数 | 値 | 意味 |
|---|---|---|
| `kReplayFileVersion` | 9 | `.rep` の形式版。`InputSnapshot` のレイアウトか `WorldHasher` の意味が変わったら上げる |
| `kReplayOldestReadableVersion` | 8 | 読み込める最古の `.rep` の版 |
| `kSimSnapshotVersion` | 82 | スナップショット blob の形式版。`.rep` の版とは独立 |

## 5. 主要な関数

各ページを参照。入口になる関数と呼び出し元（Grep で確認したもの）:

| 関数 | 呼び出し元 |
|---|---|
| `HashWorld` | `TickRunner.cpp`（記録と照合）、`TimeTravel::HashOf`、Net の各所 |
| `HashWorldDump` | `TickRunner.cpp`（`--hash-dump`）、`EngineLoop.cpp`、`ClientSimRunner.cpp`（desync バンドル） |
| `DiffHashDumps` | `EditorMain.cpp`、`RuntimeMain.cpp`、`ServerMain.cpp`（`--hash-diff`）、`EngineLoop.cpp` |
| `ReplayRecorder::RecordTick` | `TickRunner.cpp`、`EngineLoop.cpp`（ネットの確定時）、`ServerLoop.cpp` |
| `JudgeReplayVerification` | `EngineLoop.cpp`、`HeadlessSim.cpp` |
| `DiffReplayFiles` | `EditorMain.cpp`、`RuntimeMain.cpp`、`ServerMain.cpp`（`--rep-diff`） |
| `CaptureSimSnapshot` | `CrashRing.cpp`、`TimeTravel.cpp`、`NetRollback.cpp`、`EngineLoop.cpp`、`ServerLoop.cpp`、`PerfBenchmark.cpp` |
| `RestoreSimSnapshot` | `EngineLoop.cpp`、`HeadlessSim.cpp`、`ClientSimRunner.cpp` |

## 6. 処理の流れ

### 6.1 記録と照合（`--replay-verify`）

engine_spec.md §11.3 の検証の仕組み。同じ `.rep` を Debug と Release で再生し、Tick ごとのハッシュが 1 つでも食い違えば失敗にする。

```mermaid
sequenceDiagram
    participant TR as "TickRunner"
    participant W as "WorldHasher"
    participant RR as "ReplayRecorder"
    participant RP as "ReplayPlayer"
    Note over TR,RR: 記録（Debug などで 1 回）
    loop Tick ごと
        TR->>TR: RunOneTick（入力レーンを消費）
        TR->>W: HashWorld(world, hashSources)
        W-->>TR: worldHash
        TR->>RR: RecordTick(inputs, playerCount, worldHash, systemInput)
    end
    TR->>RR: Finish()（.rep を書き出す）
    Note over TR,RP: 照合（Debug と Release の両方で）
    TR->>RP: Load(path)
    loop HasTick(ctx.tickIndex) の間
        RP-->>TR: InputForTick(tick) で入力を差し替える
        TR->>TR: RunOneTick
        TR->>W: HashWorld
        TR->>RP: ExpectedHash(tick) と比べる
        alt 期待値が 0
            TR->>RP: unverifiedTicks を 1 増やす
        else 不一致
            TR->>RP: failed と firstMismatchTick を立てる
            TR->>W: HashWorldDetailed でエンティティ別に報告
        end
    end
    TR->>RP: JudgeReplayVerification で合否
```

照合の本体は `TickRunner.cpp` にある。期待値 0 は「期待値なし」の予約値で、クラッシュ `.rep` の走り切らなかった Tick と、ハッシュの checkpoint 外の Tick がこれを使う（[CrashRing.md](CrashRing.md)）。

### 6.2 不一致の原因を絞る

```mermaid
flowchart LR
    A["--rep-diff A B<br>DiffReplayFiles"] -->|"割れた tick と<br>レーンのフィールド"| B["その tick で<br>--hash-dump-tick"]
    B --> C["HashWorldDump<br>2 本のダンプ"]
    C --> D["--hash-diff<br>DiffHashDumps"]
    D -->|"割れた<br>コンポーネント.フィールド"| E["原因の特定"]
```

`DiffReplayFiles` は 2 本の `.rep` のヘッダ、埋め込みスナップショット、Tick 列の順に比べ、最初の違いを 1 行で返す。`DiffHashDumps` は、1 つのフィールドの変異を必ず `valueDiffs == 1` として報告する（[WorldHasher.md](WorldHasher.md)）。

## 7. アルゴリズム解説

各ページを参照。

| 話題 | ページ |
|---|---|
| FNV-1a の畳み込み、走査順、内容ゲート、8 バイト語の 4 レーン混合 | [WorldHasher.md](WorldHasher.md) |
| `.rep` の Tick レコード、逐次記録と未完了ファイルの救出 | [リプレイファイル.md](リプレイファイル.md) |
| 節ごとの magic と、検証してから一括で差し替える復元 | [SimSnapshot.md](SimSnapshot.md) |
| 確保もロックもしないクラッシュ時の書き出し | [CrashRing.md](CrashRing.md) |
| 分岐のツリー、親への委譲、追い出しの順序 | [TimeTravel.md](TimeTravel.md) |

## 8. 前提と落とし穴

- **ハッシュの実装を変えると、過去の `.rep` が検証できなくなる。** 変えたら `kReplayFileVersion` を上げる（`WorldHasher.h` の★）。新しい節を足すときは、その機能を使わないシーンのハッシュ列が 1 bit も動かないよう、内容ゲートで包むのがこのフォルダの慣例である。
- **スナップショットの blob のレイアウトを変えたら `kSimSnapshotVersion` を上げる。** NoHash のコンポーネントでも、生のカラムが World 節に載るので版は上がる。例外は末尾に足した新しい型で、持つエンティティが居なければ World 節は 1 バイトも変わらない（`SimSnapshot.h` のコメント）。
- **撮れるのは構造変更が空の Tick 末だけ。** `World::SnapshotWrite` が `MYE_CHECK` で確かめる。
- **C# スクリプト（ManagedHost）のレーン、GPU パーティクル、VFX トレイル、オーディオはスナップショットの対象外。** 戻した後のリセットは呼び出し側の責務（`SimSnapshot.h`）。
- **ハッシュ源は必ず `SimSourcesOf` で組む。** 記録、照合、`--hash-dump`、タイムトラベルの自己検証、ネットの開始ハッシュが全部これを通る。呼び出し側で手書きすると、項目を足したときに 1 か所だけ古いまま残る。
- **Tick と Frame を混同しない。** `.rep` の 1 レコードは 1 Tick（固定 60 Hz）であり、描画 Frame とは無関係。`MyeReplayHeader::fixedDt` は既定 `1.0f / 60.0f` 秒。
- **Debug/Release の一致が前提。** `_DEBUG` でハッシュ対象の状態を変える分岐を作らない（engine_spec.md §11.2）。

## 9. テスト

| テスト | 固定している性質 | 詳細 |
|---|---|---|
| `RunWorldHasherSelfTest` | 3 出口の total 一致、1 フィールドの変異が 1 行だけ報告されること、ダンプのファイル往復 | [WorldHasher.md](WorldHasher.md) |
| `RunSimSnapshotSelfTest` | 撮って壊して戻すとハッシュと構造が戻ること、撮り直しのバイト同一、壊れた blob で何も変わらないこと | [SimSnapshot.md](SimSnapshot.md) |
| `RunCrashRingSelfTest` | `.rep` イメージを本物の `ReplayPlayer` で読み直せること、走行中の Tick の扱い | [CrashRing.md](CrashRing.md) |
| `RunTimeTravelSelfTest` | 分岐、追い出しと範囲の縮小、ホールドとステップ | [TimeTravel.md](TimeTravel.md) |

`.rep` の読み書き（`ReplayRecorder` / `ReplayPlayer`）は、上の `RunCrashRingSelfTest` と、`SessionSelfTest.cpp`、`ServerNetSelfTest.cpp` が通しで使っている。Debug と Release の照合そのものは `tools\replay_verify.bat` が行う。

## 10. 関連

- [WorldHasher.md](WorldHasher.md)、[リプレイファイル.md](リプレイファイル.md)、[SimSnapshot.md](SimSnapshot.md)、[CrashRing.md](CrashRing.md)、[TimeTravel.md](TimeTravel.md)
- [Core/Ecs/World.md](../../Core/Ecs/World.md) — `World::SnapshotWrite` / `World::SnapshotRead`
- [Loop](../Loop/README.md) — `RunOneTick`、`TickRunner`、`EngineLoop`
- [Net](../Net/README.md) — 予測ロールバックとスナップショットの利用
- [Session](../Session/README.md) — `SessionConfig`、`SystemInputTick`、`SessionLanes`
- [engine_spec.md](../../../../../engine_spec.md) §11.2、§11.3
- [ADR-004 リプレイの一貫性](../../../../adr/ADR-004-replay-consistency.md)、[ADR-018 What-if 分岐](../../../../adr/ADR-018-whatif-branches.md)
