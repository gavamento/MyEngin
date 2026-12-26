# SimSnapshot — sim 状態のスナップショット

| 項目 | 内容 |
|---|---|
| 対象ソース | [`SimSnapshot.h`](../../../../../src/Engine/Engine/Replay/SimSnapshot.h)、[`SimSnapshot.cpp`](../../../../../src/Engine/Engine/Replay/SimSnapshot.cpp)、[`SimSnapshotSelfTest.cpp`](../../../../../src/Engine/Engine/Replay/SimSnapshotSelfTest.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §11.3（3 点セットの契約）、§11.4、[ADR-013](../../../../adr/ADR-013-predictive-rollback-netcode.md)、[ADR-018](../../../../adr/ADR-018-whatif-branches.md) |
| 確認したコミット | `2863e97` |

[Replay の入口](README.md) に戻る。

## 1. 役割

ある Tick の sim 状態を丸ごと 1 個のバイト列（blob）に保存し、後でビット同一に戻す共通部品。次の 5 者がこの 1 つに乗っている。

| 利用者 | 用途 |
|---|---|
| `TimeTravel`（[TimeTravel.md](TimeTravel.md)） | 過去の Tick へ戻る |
| `CrashRing`（[CrashRing.md](CrashRing.md)） | クラッシュ `.rep` の開始状態 |
| `NetRollback`（[Net](../Net/README.md)） | 予測が外れたときの巻き戻し |
| `ReplayRecorder` | `.rep` に埋め込む開始状態 |
| `ServerSession` の `captureSnapshot` フック | 途中参加と再同期のクライアントへ送る状態 |

撮る範囲は sim レーンだけで、記録と照合でハッシュを撮っている範囲と同じである（`SimSnapshot.h`）。`World` 自体のバイト列化は `World::SnapshotWrite` / `World::SnapshotRead` が受け持つ（[Core/Ecs/World.md](../../Core/Ecs/World.md)）。このページはその外側の節と、全体の並びを扱う。

同じファイルに、ハッシュの源の束を組む唯一の関数 `SimSourcesOf` と、`ComputeGameStoreOf` もある（[WorldHasher.md](WorldHasher.md) §3.1）。

## 2. 全体図

```mermaid
classDiagram
    class SimRefs {
        scene : Scene*
        particles : CpuParticleBackend*
        xpbd : XpbdBackend*
        acoustic : AcousticField*
        collision : CollisionSystem*
        scripts : ScriptHost*
        prevTickInput : InputSnapshot*
        audioHandleSeq : uint64_t*
        tickIndex : uint64_t*
        nav : NavSystem*
        behaviorTree : BehaviorTreeSystem*
        compute : ComputeService*
        tilemap : TilemapSystem*
        HashSources()
    }
    class SimSources {
        particles
        time
        persist
        xpbd
        acoustic
        ui
        sessionLanes
        nav
        behaviorTree
        computeState
        tilemap
        feel
        inputBuffer
        disturbance
    }
    class Blob {
        ヘッダ 24 バイト
        13 の節
        World 節が最後
    }
    SimRefs ..> SimSources : SimSourcesOf
    SimRefs ..> Blob : CaptureSimSnapshot
    Blob ..> SimRefs : RestoreSimSnapshot
```

## 3. 主要な型

### 3.1 `SimRefs`

撮影と復元に使う参照の束。`scene` 以外は null でもよい。null の節は「空の節」を書くので、blob のレイアウトは構成によらず同じになる。

| メンバー | 型 | 意味 |
|---|---|---|
| `scene` | `Scene*` | 必須。`World` の所有者。`TimeControl`、UI、PersistStore、`SessionLanes` などもここから引く |
| `particles` | `CpuParticleBackend*` | CPU パーティクルの池 |
| `xpbd` | `XpbdBackend*` | XPBD 変形体の池 |
| `acoustic` | `AcousticField*` | 音響の場。復元されるのは波スロット表だけ |
| `collision` | `CollisionSystem*` | 前 Tick の接触ペア（Enter/Exit の判定に効く） |
| `scripts` | `ScriptHost*` | Start 済みのスクリプトの記録 |
| `prevTickInput` | `InputSnapshot*` | `kMaxPlayers` 本のレーン配列の先頭。アクションの pressed/released 判定に効く |
| `audioHandleSeq` | `uint64_t*` | 再生ハンドルの採番カウンタ |
| `tickIndex` | `uint64_t*` | 撮影時に読み、復元時に書き戻す。null なら素通し |
| `nav` | `NavSystem*` | NavMesh の状態（store の差し替え分、dtCrowd、スロット表） |
| `behaviorTree` | `BehaviorTreeSystem*` | ビヘイビアツリーの実行状態 |
| `compute` | `compute::ComputeService*` | Compute.ForEach の State バッファ（C++ 用ストア） |
| `tilemap` | `TilemapSystem*` | タイルの書き換え表 |

`HashSources()` は、この束から `SimSourcesOf(*scene, particles, xpbd, acoustic, nav, behaviorTree, ComputeGameStoreOf(compute), tilemap)` を返す。ハッシュとスナップショットの範囲をそろえるための口である。

### 3.2 定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kSimSnapshotVersion` | 82 | blob の形式版。一致しか見ない |
| `kMagic` | `0x504E534D`（`'MSNP'`） | blob 全体の magic |
| `kHeaderBytes` | 24 | ヘッダのバイト数（`4 * sizeof(uint32_t) + sizeof(uint64_t)`） |

## 4. blob の形式

### 4.1 並び

```mermaid
flowchart TB
    H["ヘッダ<br>magic MSNP / version / sizeof InputSnapshot / 予約 0 / tick"] --> S1["SCN1 Scene"]
    S1 --> S2["PTC1 CPU パーティクル"]
    S2 --> S3["COL1 前 Tick の接触ペア"]
    S3 --> S4["SCR1 Start 済みスクリプト"]
    S4 --> S5["LOP1 前 Tick 入力と音ハンドル採番"]
    S5 --> S6["XPB1 XPBD"]
    S6 --> S7["ACU1 音響の波"]
    S7 --> S8["SES1 SessionLanes"]
    S8 --> S9["NAV1 NavMesh"]
    S9 --> S10["BT01 ビヘイビアツリー"]
    S10 --> S11["CMP1 Compute State"]
    S11 --> S12["TM2D タイル書き換え"]
    S12 --> S13["DFLD かき乱しフィールド"]
    S13 --> W["World 節<br>World::SnapshotWrite<br>末尾 16 バイトが RNG"]
```

各節は 4 バイトの magic で始まる。壊れた blob や別形式の blob を、途中まで復元してしまう前に止めるためである。

### 4.2 節の中身

| 節（magic） | 書く関数 | 中身 |
|---|---|---|
| `SCN1` | `WriteScene` | `TimeControl`（`paused`、`scalePercent`、`accum`、ヒットストップと時限スローの 6 語は既定値でも常に書く）、PersistStore（キー昇順）、UI 対話状態（`EntityID` は index と generation の 2 語）、`FeelState`（空きも含め固定件数）、`InputBufferState::pressAge`、`nextFileId`、シーン名、元ファイルのパス、override 表（fileId 昇順に整列） |
| `PTC1` | `WriteParticles` | `sizeof(ParticleEmitterComponent)`、池ごとに owner、`alive`、`emitAccum`、`ageTicks`、池の RNG、`prevOrigin` 等、`descCache` の生バイト、SoA 配列 |
| `COL1` | `WriteCollision` | `PrevPairsForSnapshot()` と `PrevSolidPairsForSnapshot()` |
| `SCR1` | `WriteScripts` | (エンティティ, スクリプト型) を交互に詰めた列。`std::set` なので昇順 |
| `LOP1` | `WriteLoop` | `kMaxPlayers` と、その本数ぶんの前 Tick 入力、`audioHandleSeq` |
| `XPB1` | `WriteXpbd` | 池ごとの粒子と拘束の SoA |
| `ACU1` | `WriteAcoustic` | 波スロット表。表は常に固定本数 |
| `SES1` | `WriteSession` | `SessionLanes` を項目ごとに書く |
| `NAV1` | `WriteNav` | `NavSystem::SaveSnapshot` のバイト列。経路要求が保留中なら撮影は失敗する |
| `BT01` | `WriteBt` | ビヘイビアツリーの表 |
| `CMP1` | `WriteCompute` | C++ 用ストアの State の表 |
| `TM2D` | `WriteTilemap` | タイルの書き換え表 |
| `DFLD` | `WriteDisturbance` | かき乱しフィールドのスロットと配送待ちのインパルス |
| World | `World::SnapshotWrite` | 全アーキタイプのカラムの生バイト、レコード表、`freeIndices`、ルート、RNG |

対象外: C#（ManagedHost）レーン、GPU パーティクル、VfxRenderer のトレイル、オーディオ、`TransformSystem` の側テーブル（`World::SnapshotRead` が `hierarchyDirty_` を立てるので全件再計算になる）。

## 5. 主要な関数

### 5.1 `CaptureSimSnapshot(refs, out)`

- 入力: `SimRefs`。`refs.scene` が null なら失敗。
- 処理: `out` を clear し、ヘッダと 13 の節を書き、最後に `refs.scene->GetWorld().SnapshotWrite(w)` を呼ぶ。
- 出力: 成功で `true`。`WriteNav` が失敗（経路要求が保留中）すると `false`。
- 状態への書き込み: なし。
- 呼び出し元: `CrashRing::TakeSnapshot`、`TimeTravel::TakeSnapshot`、`NetRollback::TakeSnapshot`、`EngineLoop.cpp`、`ServerLoop.cpp`、`PerfBenchmark.cpp`。

### 5.2 `RestoreSimSnapshot(refs, data, size)`

2 段階で復元する。

```mermaid
sequenceDiagram
    participant C as "呼び出し側"
    participant R as "RestoreSimSnapshot"
    participant W as "World"
    participant X as "外部の系"
    C->>R: blob
    R->>R: magic / 版 / inputSize を確認
    R->>R: 13 の節を一時変数へ読み切る<br>magic と件数を節ごとに検査
    alt どこかで失敗
        R-->>C: false（現世界には触れていない）
    end
    R->>W: SnapshotRead（全読み後の一括差し替え）
    R->>R: Scene の各状態、SessionLanes、Persist、<br>nextFileId、名前、パス、override 表
    R->>X: NavSystem::ApplySnapshot
    R->>X: BehaviorTree / Compute / Tilemap の ApplySnapshot
    R->>X: パーティクル / XPBD / 音響の波<br>AcousticField::Invalidate
    R->>X: 接触ペア / Start 済み / 前 Tick 入力 / 採番 / tick
    R-->>C: Nav の適用結果
```

- 前段では現世界に一切触れない。World 節を最後に置いたのはこのためで、小さい節を全部一時領域へ読み切ってから `World::SnapshotRead` を呼ぶ（`CaptureSimSnapshot` の★）。
- 唯一の例外は、World を差し替えた後の Nav 節の適用である。`.mnav` の読み込みは事前に検証できない。失敗しても World は戻せないので、残りの外部状態は当て切り、最後に `false` を返す。失敗した Surface だけがナビゲーション無効になる。
- ★呼び出し側は `false` を「巻き戻し失敗」として扱い、続けて再シムしてはいけない（`SimSnapshot.h`）。
- `refs` 側に無い節は読み捨てる。撮影時より少ない構成へも戻せる。
- `Disturbance` は `InheritRenderSerial` で描画の通番だけを引き継ぐ。通番は状態ではないため。
- 呼び出し元: `EngineLoop.cpp`、`HeadlessSim.cpp`、`ClientSimRunner.cpp`。

### 5.3 `PeekSimSnapshotTick` / `PeekSimSnapshotWorldRng`

| 関数 | 読むもの | 失敗条件 |
|---|---|---|
| `PeekSimSnapshotTick(data, size, outTick)` | ヘッダの tick | 長さ不足、magic か版が現行でない |
| `PeekSimSnapshotWorldRng(data, size, outState, outInc)` | blob の末尾 16 バイト | 長さ不足、magic か版が現行でない |

`PeekSimSnapshotWorldRng` は「World 節が blob の最後で、その末尾 16 バイトが RNG」という並びに依存している（★）。`ReplayPlayer::Load` が、`.rep` ヘッダの RNG と突き合わせるのに使う。

## 6. アルゴリズム解説

### 6.1 「同じ状態なら同じ blob」という不変条件

撮り直しがバイト同一になることを、desync 診断とロールバック比較の足場にしている（テストで固定）。そのために次を守っている。

- ハッシュコンテナは整列してから書く。override 表は `unordered_map` なので fileId 昇順に並べ替える（★、規則 7）。
- 構造体のメモリをそのまま書かず、項目ごとに書く。パディングの中身に依存しない（`WriteSession` のコメント）。
- 固定長の表（Feel のスロット、前 Tick 入力の `kMaxPlayers` 本、音響の波）は、空きも含めて常に同じ本数を書く。前 Tick 入力を常に上限本数で書くのは、blob のレイアウトを起動オプション（`--local-players`）から独立させるためである。

### 6.2 検証してから一括で差し替える

壊れた blob を読んでも、ワールドは 1 バイトも変わらない。途中まで復元した世界は、元の世界とも目的の世界とも違う「第 3 の世界」になり、その後のハッシュ照合を無意味にするためである。

## 7. 前提と落とし穴

- **撮れるのは構造変更が空の Tick 末だけ。** `World::SnapshotWrite` の `MYE_CHECK` が確かめる。`NetRollback` も `TimeTravel` も Tick 末に「次の Tick が走る前」の状態として撮る。
- **3 点セットの契約。** ECS 外の sim 状態を足すときは、池、`SimSources` の節、`SimRefs` の節を必ず揃える（engine_spec.md §11.3）。片方だけだと、リプレイは通るのに巻き戻しだけが割れる。
- **`AcousticField::Invalidate()` を忘れない。** 「戻した波」と「戻す前の距離場」が組み合わさり、再シムのときだけ結果が変わる（★）。
- **`audioHandleSeq` はハッシュに入らないが巻き戻す。** 戻り値がスクリプト経由で sim 状態へ入りうるので、複数 Tick の再シムで採番がずれると世界が割れる（`SimRefs` のコメント）。
- **NavMesh は World を差し替えた後に当てる。** Surface の `.mnav` を先に読み込んでから状態を当てる。空の `NavSystem` へ復元しても、次の Update が読み直さないようにするためである。
- **C#、GPU パーティクル、トレイルのリセットは呼び出し側の責務。** 戻した後の見せ方は利用者ごとに違う。例えば P2P のロールバックはトレイルと GPU パーティクルをあえて落とさない（`EngineLoop.cpp` の `NetResimFrom` の★）。
- **版は一致しか見ない。** 番号は飛ばしてよいが、同じ番号で別レイアウトの blob を作らない（v17 は欠番）。v22 以降の変更履歴は `SimSnapshot.h` のコメントに、v21 までは `docs/history/physics-replay.md` にある。

## 8. テスト

[`SimSnapshotSelfTest.cpp`](../../../../../src/Engine/Engine/Replay/SimSnapshotSelfTest.cpp) の `RunSimSnapshotSelfTest()`。

| 項目 | 固定している性質 |
|---|---|
| 撮影 | 撮影が成功し、`PeekSimSnapshotTick` が撮影時の tick（4242）を返す |
| 壊してから戻す | 世界を徹底的に壊した後に復元すると、ハッシュ、アーキタイプの生成順と行数、RNG、`nextFileId`、パス、名前、Persist、`TimeControl` の全欄、Feel、InputBuffer、override 表、前 Tick 入力（全レーン）、tick、UI 対話状態が戻る |
| NoHash の型 | `RenderCulling`（NoHash、v82）と `RenderGroup`（NoHash、TypeId 102）の値が生カラムとして戻る |
| ハッシュに出ない状態 | 復元後に次に採番される `EntityID` が、撮影時の期待値（`freeIndices` の LIFO 順と世代）と一致する |
| 撮り直し | 復元してから撮り直した blob がバイト同一 |
| 壊れた blob | 途中で切れた blob、magic が違う blob、古い版の blob を拒否し、ハッシュが変わらない。古い版は `PeekSimSnapshotTick` も拒否する |

## 9. 関連

- [Replay の入口](README.md)、[WorldHasher.md](WorldHasher.md)、[TimeTravel.md](TimeTravel.md)、[CrashRing.md](CrashRing.md)
- [Core/Ecs/World.md](../../Core/Ecs/World.md) — `World::SnapshotWrite` / `World::SnapshotRead`
- [Net](../Net/README.md) — `NetRollback` と `ClientSimRunner`
- [engine_spec.md](../../../../../engine_spec.md) §11.3
