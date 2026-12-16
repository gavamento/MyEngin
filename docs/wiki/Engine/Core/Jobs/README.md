# Core/Jobs — 決定論的なレンジ並列

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Core/Jobs/`](../../../../../src/Engine/Core/Jobs/) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §11（Debug/Release Consistency Policy。`JobSystem.h` が参照する章）、[ADR-028](../../../../adr/ADR-028-sim-parallelism.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

`[0, total)` の添字範囲を連続したレンジに分け、ワーカースレッドと呼び出しスレッドで同時に処理する。戻った時点で全レンジが終わっている（バリア）。用途は `TransformSystem`（深さごと）、カリング、CPU 粒子、Perception など、要素ごとに独立した「出力次元だけを割れる」処理である。

決定性の担保は `JobSystem.h` 冒頭のコメントが正本である。

- どのワーカーがどのレンジを取っても結果は変わらない（取得順に依存しない）。
- レンジ間に依存が無いことは呼び出し側が保証する。縮約は呼び出し側が添字順に結合する。
- 無効化時、`total` が小さいとき、ワーカー 0 個のときは呼び出しスレッドで直列に実行し、挙動は同じ。

次は受け持たない。

- 非同期の I/O や、フレームをまたぐタスク。`ParallelRanges` は同期呼び出しだけを扱う。
- どの系を並列化してよいかの判断 → [ADR-028](../../../../adr/ADR-028-sim-parallelism.md)
- C# から使うカーネル実行の入口 → `ComputeService`（[Engine/Engine/Compute](../../Engine/Compute/README.md)）

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`JobSystem.h`](../../../../../src/Engine/Core/Jobs/JobSystem.h) / [`.cpp`](../../../../../src/Engine/Core/Jobs/JobSystem.cpp) | `JobSystem` 本体と、共有インスタンス `jobs::System()` |
| [`JobSystemSelfTest.h`](../../../../../src/Engine/Core/Jobs/JobSystemSelfTest.h) / [`.cpp`](../../../../../src/Engine/Core/Jobs/JobSystemSelfTest.cpp) | 被覆、並列と直列のビット一致、連投バッチの回帰テスト |

## 3. 全体図

```mermaid
classDiagram
    class JobSystem {
        workers_ : thread の配列
        mutex_
        cvWake_
        cvDone_
        batch_ : Batch
        cursor_ : atomic uint64
        doneChunks_ : atomic size_t
        batchGen_ : uint64
        Init()
        Shutdown()
        ParallelRanges()
        ParallelFor()
        GetStats()
        GetTimingStats()
        InJob()
    }
    class Batch {
        fn : 関数へのポインタ
        total
        chunkSize
        chunkCount
        base
    }
    class Stats {
        parallelBatches
        workerChunks
    }
    class TimingStats {
        workerCount
        workerBusyNs
        callerBusyNs
        callerWaitNs
    }
    JobSystem *-- Batch
    JobSystem ..> Stats
    JobSystem ..> TimingStats
```

## 4. 主要な型

### 4.1 `jobs::JobSystem`

| メンバー | 型 | 意味 |
|---|---|---|
| `workers_` | `std::vector<std::thread>` | ワーカースレッド |
| `mutex_` | `std::mutex` | `batch_`、`batchGen_`、`stop_` を守る |
| `cvWake_` | `std::condition_variable` | 新しいバッチでワーカーを起こす |
| `cvDone_` | `std::condition_variable` | 呼び出しスレッドへの完了通知 |
| `batch_` | `Batch` | 現在のバッチ。同期呼び出しなので常に高々 1 つ |
| `cursor_` | `std::atomic<uint64_t>` | chunk 取得カーソル。バッチ間でリセットせず単調に増える |
| `doneChunks_` | `std::atomic<size_t>` | 現在のバッチで終わった chunk 数 |
| `batchGen_` | `uint64_t` | バッチの世代。ワーカーはこの変化で起きる |
| `stop_` | `bool` | 停止要求 |
| `enabled_` | `std::atomic<bool>` | 並列実行の有効・無効。既定 `true` |
| `parallelBatches_`, `workerChunks_` | `std::atomic<uint64_t>` | 観測用の回数 |
| `workerBusyNs_[kMaxWorkers]`, `callerBusyNs_`, `callerWaitNs_` | `std::atomic<uint64_t>` | 観測用の累計時間（ナノ秒） |

定数 `kMaxWorkers` = 16。`Init` の上限と同じ値である。

### 4.2 `JobSystem::Batch`

1 バッチ分の不変な記述。ワーカーは `mutex_` の下でコピーしてから処理するので、処理中に呼び出しスレッドが次のバッチを書いても、手元の値は動かない。

| 名前 | 型 | 意味 |
|---|---|---|
| `fn` | `const std::function<void(size_t, size_t)>*` | レンジ関数。呼び出し側のスタック上にある |
| `total` | `size_t` | 要素数 |
| `chunkSize` | `size_t` | 1 chunk の要素数 = ceil(`total` / `chunkCount`) |
| `chunkCount` | `size_t` | chunk 数 |
| `base` | `uint64_t` | `cursor_` 上でこのバッチが占める区間の先頭 |

### 4.3 統計

`Stats` と `TimingStats` は観測用で、結果には効かない。プロファイラ（`ProfilerWindow.cpp`、`ProfilerWindowTabs.cpp`）がフレームごとの差を取り、ワーカーの稼働時間と呼び出しスレッドの待ち時間を表示する。計測は chunk 単位（1 バッチで高々 ワーカー数 + 1 回）なので、常時測っても負荷にならないとコメントにある。

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元（Grep で確認） |
|---|---|---|
| `Init()` | ワーカー数 = min(16, `hardware_concurrency()` − 2)、負なら 0。2 コアはメインと OS 用に残す。既に起動済みなら何もしない | `EngineLoop.cpp`、`HeadlessSim.cpp` |
| `Shutdown()` | `stop_ = true` と `++batchGen_` → 全員を起こして join | `EngineLoop.cpp`（スコープ終了時と終了処理）、`HeadlessSim.cpp` |
| `SetEnabled(e)` / `Enabled()` | `Enabled()` は `enabled_` かつワーカーが 1 つ以上 | `EngineLoop.cpp`、`HeadlessSim.cpp`（`config.useJobs`） |
| `ParallelRanges(total, grain, fn)` | 下記 | `TransformSystem.cpp`、`RenderSystem.cpp`、`CpuParticleBackend.cpp`、`PerceptionSystem.cpp`、`PartFollowSystem.cpp`、`TwoBoneIkSystem.cpp`、`DisturbanceStep.cpp`、`ComputeService.cpp` |
| `ParallelFor(total, grain, fn)` | `ParallelRanges` の要素版。各レンジで `fn(i)` を順に呼ぶ | SelfTest |
| `InJob()` | `thread_local` の `t_rangeDepth > 0`。直列実行でも `true` | `ComputeService.cpp`（ジョブの中から別のジョブを起こす呼び出しを弾く） |

### `ParallelRanges` の手順

1. `total == 0` なら戻る。`grain == 0` なら 1 にする。
2. `chunks = min(ワーカー数 + 1, ceil(total / grain))`。
3. 無効、ワーカー 0、`chunks <= 1` のどれかなら、`RangeScope` の中で `fn(0, total)` を 1 回呼んで戻る。
4. `mutex_` の下で `batch_` を埋める。`base` は現在の `cursor_`。`doneChunks_` を 0 にし、`++batchGen_`。
5. `cvWake_.notify_all()` で起こし、呼び出しスレッド自身も `DrainChunks(b, -1)` で chunk を処理する。
6. `cvDone_` で `doneChunks_ >= chunkCount` を待つ。待ち終えたら `batch_.fn = nullptr` にして、破棄される `fn` への参照を残さない。

## 6. 処理の流れ

```mermaid
sequenceDiagram
    participant C as "呼び出しスレッド"
    participant J as "JobSystem"
    participant W as "ワーカー"
    C->>J: ParallelRanges(total, grain, fn)
    J->>J: mutex_ 下で batch_ 設定、++batchGen_
    J-->>W: cvWake_.notify_all
    W->>J: mutex_ 下で batch_ をコピー
    par
        C->>J: DrainChunks(b, -1)
    and
        W->>J: DrainChunks(b, i)
    end
    W-->>C: mutex_ を一度取り cvDone_.notify_all
    C->>J: cvDone_ で全 chunk 完了を待つ
    J-->>C: 戻る（バリア）
```

ワーカーは完了通知の前に `mutex_` を一度取る。lost-wakeup（待つ側が述語を見てから眠るまでの間に通知が来て失われること）を防ぐためとコメントにある。

## 7. アルゴリズム解説

### 単調カーソルと CAS による chunk 取得

`DrainChunks` は `cursor_` を `compare_exchange_weak` で 1 つ進めた者がその chunk を処理する。バッチ b が使える値は `[b.base, b.base + b.chunkCount)` だけで、カーソルがその終端以上なら抜ける。

```cpp
uint64_t cur = cursor_.load(std::memory_order_relaxed);
if (cur >= last) {
    break; // このバッチの chunk は尽きた (or 既に次バッチへ移っている)
}
if (!cursor_.compare_exchange_weak(cur, cur + 1, std::memory_order_relaxed,
                                   std::memory_order_relaxed)) {
    continue;
}
```

カーソルをバッチごとに 0 へ戻さない理由は、前のバッチに取り残されたワーカー（バリア通過後もまだこのループにいるスレッド）が次のバッチの chunk を掴み、破棄済みの `fn` を呼ぶ事故を構造的に防ぐためである。`fetch_add` ではなく CAS を使うのは、掴めないときにカーソルを進めず、次のバッチの chunk を「食い逃げ」しないためである。どちらもソースのコメントに書かれている。

chunk c の範囲は `begin = c * chunkSize`、`end = min(begin + chunkSize, total)`。1 バッチの計算量は chunk 数に比例する CAS と、レンジ関数の総量である。

## 8. 前提と落とし穴

- **レンジ間に依存を作らない。** シミュレーションの状態を書くレンジは、互いに素な出力（別エンティティ）であること。並列化してよい系の 3 条件（他エンティティの今 Tick の書き込みを読まない、共有 RNG `world.Rng()` を使わない、共有コンテナやログは並列段の後に直列で添字順に適用する）は [ADR-028](../../../../adr/ADR-028-sim-parallelism.md) にある。
- **縮約はレンジ単位でなく仕事の単位ごとに配列へ置き、直列に添字順で足す。** 結果がワーカー数に依存しないようにするため（ADR-028）。
- **ネスト呼び出しは非対応。** `InJob()` で検出できる。
- **`chunkCount` はワーカー数で変わる。** よってレンジの切り方は機械ごとに違う。レンジの境界に結果が依存する処理は決定性を壊す。
- **`fn` は呼び出し側のスタックにある。** `ParallelRanges` が戻るまで生きている必要があり、戻るときに `batch_.fn` を `nullptr` に戻す。
- **共有インスタンス。** `jobs::System()` は関数内 static。`EngineLoop` が `Init`、`Shutdown`、`SetEnabled` を呼ぶ。

## 9. テスト

[`JobSystemSelfTest.cpp`](../../../../../src/Engine/Core/Jobs/JobSystemSelfTest.cpp) の `RunJobSystemSelfTest` が次を確かめる。

| 項目 | 固定している性質 |
|---|---|
| coverage | `total` = 0, 1, 10, 1000, 100003 で、各添字がちょうど 1 回処理される |
| parallel == serial | `total` = 1, 999, 100003 で、並列と直列の出力が `memcmp` で一致する |
| ParallelRanges | 50000 要素で、レンジが重なりなく全体を覆う |
| 反復安定性 | 同じ計算を 8 回並列実行しても毎回同一 |
| 連投バッチ | 64 要素・`grain` 1 のバッチを 20000 回続けて投げ、被覆が正確。取り残されたワーカーの事故の回帰テスト（コメントによると実際に落ちたことがある） |
| 時間の統計 | `workerCount` が一致、並列時に稼働時間が増える、未使用スロットは 0、直列実行は時間に数えない |

並列化した系全体の jobs あり・なしのハッシュ一致は、Engine 層の `SimParallelSelfTest.cpp` と `tools/replay_verify.bat` が受け持つ（ADR-028）。

## 10. 関連

- [ADR-028 sim の並列化](../../../../adr/ADR-028-sim-parallelism.md)
- [Core/Diagnostics](../Diagnostics/README.md) — プロファイラ
- [Engine/Engine/Scene](../../Engine/Scene/README.md) — `TransformSystem`
- [Engine/Engine/Loop](../../Engine/Loop/README.md) — `EngineLoop` での起動と停止
- [Core](../README.md)
