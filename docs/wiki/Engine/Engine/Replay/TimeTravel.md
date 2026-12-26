# TimeTravel — タイムトラベルと What-if 分岐

| 項目 | 内容 |
|---|---|
| 対象ソース | [`TimeTravel.h`](../../../../../src/Engine/Engine/Replay/TimeTravel.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/TimeTravel.cpp)、[`GhostTrack.h`](../../../../../src/Engine/Engine/Replay/GhostTrack.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/GhostTrack.cpp)、[`InputOverride.h`](../../../../../src/Engine/Engine/Replay/InputOverride.h) / [`.cpp`](../../../../../src/Engine/Engine/Replay/InputOverride.cpp)、[`TimeTravelSelfTest.cpp`](../../../../../src/Engine/Engine/Replay/TimeTravelSelfTest.cpp) |
| 層 | Engine |
| 関連する仕様 | [ADR-018 What-if 分岐](../../../../adr/ADR-018-whatif-branches.md)（分岐の設計の正本）、[engine_spec.md](../../../../../engine_spec.md) §11.3 |
| 確認したコミット | `2863e97` |

[Replay の入口](README.md) に戻る。

## 1. 役割

エディタで過去の Tick へ戻るための記録を持つ。「N Tick ごとの sim スナップショット + 全 Tick の入力」をリングに貯め、目的の Tick 以下で最寄りのスナップショットへ復元してから、記録した入力で再シムする。再シムは通常の Tick と同じ `RunOneTick` を通る。

`TimeTravel` はリングの器と方針だけを持つ純粋なデータ構造で、エンジンへの参照を持たない。復元と再シム、ゴーストの採取は `EngineLoop` が回す（`TimeTravel.h`）。

What-if 分岐（M72）として、次の 3 つも受け持つ。

- 戻った後に走らせた Tick は、記録済みの未来を捨てずに分岐（Branch）として残す
- 分岐の未来を 1 回だけ再シムして、Tick ごとのワールド行列を `GhostTrack` に焼く。シーンビューはこれを描くだけで、2 つ目のワールドは回さない
- 入力を上書きして分岐を作る（`InputOverride`）

リングに載るのは sim レーンだけで、C# スクリプトの状態は巻き戻らない（★）。

## 2. 全体図

```mermaid
classDiagram
    class TimeTravel {
        config_ : TimeTravelConfig
        firstTick_
        startHash_
        entries_ : TimeTravelEntry の配列
        snapshots_ : TimeTravelSnap の配列
        branches_ : TimeTravelBranch の配列
        overrides_ : InputOverrideSet
        OnTickEnd()
        Fork()
        SwitchToBranch()
        RequestSeek()
        FirstDivergence()
    }
    class TimeTravelEntry {
        inputs : kMaxPlayers 本
        hashAfter
        simulated
    }
    class TimeTravelSnap {
        tick
        blob
        stateHash
        pinned
    }
    class TimeTravelBranch {
        id
        parent
        forkTick
        startHash
        entries
        snapshots
        ghost : GhostTrack
    }
    class GhostTrack {
        entities : GhostEntityTrack の配列
        Sample()
        KeyAt()
    }
    class InputOverrideSet {
        items : InputOverride の配列
        Apply()
    }
    TimeTravel "1" *-- "多" TimeTravelEntry
    TimeTravel "1" *-- "多" TimeTravelSnap
    TimeTravel "1" *-- "多" TimeTravelBranch
    TimeTravel "1" *-- "1" InputOverrideSet
    TimeTravelBranch "1" *-- "1" GhostTrack
```

レーンはツリーになっている。

```mermaid
flowchart LR
    L["live（id 0）<br>firstTick_ から EndTick まで"] --> B1["分岐 B1<br>forkTick 150 から<br>suffix だけを所有"]
    B1 --> B3["分岐 B3<br>B1 の途中から"]
    L --> B2["分岐 B2<br>forkTick 130 から"]
```

分岐は `forkTick` 以降の suffix だけを所有し、それより前は `parent` のレーンへ委譲する。

## 3. 主要な型

### 3.1 `TimeTravelEntry`（1 Tick ぶんの記録）

| メンバー | 型 | 意味 |
|---|---|---|
| `inputs` | `InputSnapshot[kMaxPlayers]` | その Tick が消費した入力。実効レーン数によらず `kMaxPlayers` 本（1 エントリの長さを固定する） |
| `hashAfter` | `uint64_t` | Tick 末のワールドハッシュ。シークの自己検証に使う |
| `simulated` | `bool` | その Tick で sim を進めたか。ポーズ中の Tick は `false` |

ポーズ中の Tick も `prevTickInput` を動かすので、記録から飛ばせない。再シムでも同じ値で再現する（★）。

### 3.2 `TimeTravelSnap`

| メンバー | 型 | 意味 |
|---|---|---|
| `tick` | `uint64_t` | この blob は「tick が走る前」の状態 |
| `blob` | `std::vector<std::byte>` | `CaptureSimSnapshot` の出力 |
| `stateHash` | `uint64_t` | blob の状態のハッシュ |
| `pinned` | `bool` | 分岐点で撮った編集後の 1 枚。予算の追い出しで落とさない |

### 3.3 `TimeTravelBranch`

| メンバー | 型 | 意味 |
|---|---|---|
| `id` | `uint32_t` | 0 はライブ |
| `parent` | `uint32_t` | `[firstTick_, forkTick)` を所有するレーン |
| `forkTick` | `uint64_t` | 分岐した Tick |
| `startHash` | `uint64_t` | `forkTick` が走る前の状態のハッシュ |
| `createdSeq` | `uint64_t` | 作成順。古い方から消すのに使う |
| `entries` | `std::vector<TimeTravelEntry>` | `entries[i]` は Tick `forkTick + i` |
| `snapshots` | `std::vector<TimeTravelSnap>` | Tick 昇順。すべて `forkTick` 以降 |
| `ghost` / `ghostBaked` | `GhostTrack` / `bool` | ゴーストと、焼いたかどうか |
| `ghostVisible` | `bool` | UI の目印。sim にもリングにも無関係 |

### 3.4 `TimeTravelConfig`

| メンバー | 既定値 | 意味 |
|---|---|---|
| `snapshotInterval` | 30 Tick | 何 sim Tick ごとに 1 枚撮るか。ポーズ Tick は数えない |
| `maxSnapshots` | 120 | 30 × 120 = 3600 Tick = 60 秒 |
| `maxBytes` | 64 MiB | 全レーン合計のスナップショットの予算 |
| `maxBranches` | 8 | 超えたら最古の葉を消す |
| `ghostMaxBytes` | 8 MiB | 分岐 1 本あたりのゴーストの予算 |
| `ghostMaxTicks` | 1800 Tick | ゴーストを採取する Tick 数 |

### 3.5 `TimeTravel` の主なメンバー変数

| メンバー | 型 | 意味 |
|---|---|---|
| `want_` / `enabled_` | `bool` | 有効化の要求と、実際に記録中か |
| `scrubbing_` | `bool` | スクラブ中。`EngineLoop` は Tick を進めない |
| `stepTicksLeft_` | `uint32_t` | エディタの Step で残っている Tick 数 |
| `seekPending_` / `seekTarget_` | `bool` / `uint64_t` | シークの要求 |
| `switchPending_` / `switchTarget_` | `bool` / `uint32_t` | レーン切り替えの要求 |
| `diffPending_` / `diffLaneA_` / `diffLaneB_` / `diffTick_` | | フィールド差分の要求 |
| `scrubbedSinceLastTick_` | `bool` | シークや切り替えの後、まだ Tick が走っていない |
| `firstTick_` / `startHash_` | `uint64_t` | ライブの先頭 Tick と、その Tick が走る前のハッシュ |
| `simSinceSnapshot_` | `uint64_t` | 最後の撮影からの sim Tick 数 |
| `bytes_` | `size_t` | 全レーンのスナップショット合計 |
| `entries_` / `snapshots_` | 配列 | ライブレーンの記録 |
| `branches_` | `std::vector<TimeTravelBranch>` | 作成順 |
| `overrides_` | `InputOverrideSet` | 入力の上書き |

### 3.6 結果の型

| 型 | 意味 |
|---|---|
| `SeekOutcome` | `None`、`Ok`（再シム後のハッシュが記録と一致）、`HashMismatch`、`Failed` |
| `SeekReport` | シークの結果。目標、使ったスナップショットの Tick、再シム Tick 数、時間、期待と実測のハッシュ |
| `DivergenceReport` | 2 レーンの共通範囲 `[commonBegin, commonEnd]` で、「Tick が走る前」のハッシュが最初に違う Tick |
| `DiffReport` | 2 レーンを同じ Tick まで再シムしてダンプし、`DiffHashDumps` に掛けた結果 |

## 4. 主要な関数

### 4.1 `Begin(refs, tick)` と `OnTickEnd(...)`

`Begin` はリングを空にし、`startHash_ = HashOf(refs)` を撮り、1 枚目のスナップショットを撮る。撮れなければ無効化する。`SetEnabled(true)` は要求するだけで、実際の `Begin` は `EngineLoop` が Tick 境界で呼ぶ（撮影点の制約）。

```cpp
void OnTickEnd(const SimRefs& refs, uint64_t ranTick, const InputSnapshot* inputs,
               uint32_t playerCount, bool simulated, uint64_t hashAfter);
```

1. `ranTick` がリングの範囲外なら、追跡不能として止める。
2. `ranTick` がリングの途中なら（`Fork` を通らずに走った）、縮退経路として未来を `SplitSuffix` で分岐へ移し、WARN を出す。
3. エントリを 1 つ積む。
4. sim Tick なら `simSinceSnapshot_` を増やし、`snapshotInterval` に達したら Tick `ranTick + 1`（次の Tick が走る前）のスナップショットを撮る。
5. `CollapseIdentical(ranTick)` で、ライブと同じ未来をなぞっただけの分岐を消す。

★`hashAfter` は呼び出し側が `HashOf` と同じ源で撮った Tick 末ハッシュを渡す。`HashOf` は `HashWorld(world, refs.HashSources())` で、記録と照合と同じ束を使う。源が欠けると、シークの自己検証が嘘をつく。

### 4.2 `NeedsBoundaryCheck(tick)` と `Fork(refs, tick)`

`Fork` は Tick を走らせる前の Tick 境界で呼ぶ（直前に `ApplyStructuralChanges` を済ませる）。呼び出し元は `EngineLoop.cpp` で、`NeedsBoundaryCheck` が真の Tick だけ呼ぶ。ハッシュを 1 回撮るためである。

`NeedsBoundaryCheck` が真になる条件:

- `tick < EndTick()`（記録済みの未来がある）
- `scrubbedSinceLastTick_`（シークの直後。編集されているかもしれない）
- 直前の Tick がポーズ Tick（そのあいだに Inspector が世界を触った可能性がある）

`Fork` の処理:

```mermaid
flowchart TB
    A["liveHash = HashOf(refs)<br>recordedHash = HashAtTick(tick)"] --> B{"未来がある<br>または編集された"}
    B -->|"どちらでもない"| Z["0 を返す"]
    B -->|"未来がある"| C["SplitSuffix で<br>未来を新しい分岐へ"]
    B -->|"編集だけ"| D["tick 以降の古い<br>スナップショットを捨てる"]
    C --> E["編集後の状態を<br>pinned で撮り直す"]
    D --> E
    E --> F["EnforceBranchLimit"]
```

★`tick == forkTick` のスナップショットはレーン固有である。ポーズ中の Inspector 編集で「Tick が走る前の状態」がレーンごとに別物になるからである。撮り直さないと、その Tick へ戻ったときに編集が黙って消え、その先は HASH MISMATCH になる（`TimeTravel.h`）。

### 4.3 レーン付きの参照

| 関数 | 処理 |
|---|---|
| `EntryOn(lane, t)` | `t >= forkTick` ならそのレーンの `entries`、前なら `parent` へ歩く |
| `HashAtTickOn(lane, t)` | その Tick のスナップショットがあればその `stateHash` を優先する。無ければ `t == forkTick` で `startHash`、それ以外は 1 つ前のエントリの `hashAfter` |
| `SnapshotAtOrBeforeOn(lane, target, outTick)` | `target` 以下で最寄りの blob。親を歩くときは、親の `forkTick` 未満の枚だけを候補にする |
| `FirstDivergence(laneA, laneB)` | 共通範囲の各 Tick で `HashAtTickOn` を比べる |

`HashAtTickOn` がスナップショットを優先するのは、編集点では `entry.hashAfter` と食い違うのが正しいからである。編集点以外では両者は一致する（selftest で固定、★）。`SnapshotAtOrBeforeOn` が親の枚を制限するのは、親が同じ Tick に持つ「編集後」の 1 枚を拾わないためである（★）。

### 4.4 `SwitchToBranch(branchId, currentTick, outSeekTarget)`

分岐 X をライブにする純粋なデータ操作。復元と再シムは呼び出し側がシークで行う。

1. X から根（ライブ）までの経路を集め、上から順に並べる。
2. いまのライブの suffix を `SplitSuffix` で分岐として残す。
3. 経路の各要素について、次の要素が枝分かれする点より先を分岐として切り離し、`Graft` でライブの末尾へ継ぎ足す。
4. `outSeekTarget = min(currentTick, EndTick())`。

### 4.5 シーク、ホールド、ステップ

| 関数 | 処理 |
|---|---|
| `RequestSeek(tick)` | 目標を `[firstTick_, EndTick()]` に丸め、スクラブ状態に入る。要求した時点で `EngineLoop` は Tick を進めなくなる |
| `Hold()` | 現在の Tick で止める。復元も再シムも要求しない。`scrubbedSinceLastTick_` を立てる |
| `RequestStep(ticks)` | `ticks` 本だけ Tick を通す。`EngineLoop` が Tick 末に `ConsumeStepBudget()` を呼び、真が返った Tick で `Hold()` する |
| `EndScrub()` | 再生を再開する。ステップの残りも捨てる |
| `HasEditPointBetween(after, upto)` | `(after, upto]` にライブの pinned スナップショットがあるか |

`RequestSeek` で Tick を進めると、シーク直後のポーズ Tick が未来を分岐へ追い出し、スクラブで行き来できなくなる（★）。`Hold` で `scrubbedSinceLastTick_` を立てないと、ホールド中の Inspector 編集を再開時の `Fork` が拾えず、編集が黙って消える（★）。前進シークが現在地からそのまま再シムしてよいのは、間に編集点が無いときだけである（`HasEditPointBetween` の★）。

### 4.6 `GhostTrack::Sample(world, tick, maxBytes)`

`WorldMatrixComponent` と `MeshRendererComponent` を持つ全エンティティを見て、変化したものだけキーを積む。

- 前のキーと行列（3×4 の 12 個の float）が 1 バイトも変わらなければ積まない。静的な物はキー 1 個で終わる。
- 今回見なかった（消えた）エンティティには `alive = 0` の墓標キーを 1 個だけ積む。最後の位置に居座らせないためである。
- `bytes + sizeof(GhostKey)` が予算を超えたら `truncated` を立てて `false`。

`GhostTrack` は sim 状態ではない。World を読むだけで書かず、RNG も引かないので、ハッシュに影響しない（★）。採取は `EngineLoop` の再シムループが `RunOneTick` の後に呼ぶ（`EngineLoop.cpp` で `b->ghost.Sample(...)`）。描画は `SceneViewGhost.cpp`（エディタ）が `KeyAt` で引く。

`GhostKey` のメンバー:

| メンバー | 型 | 意味 |
|---|---|---|
| `tick` | `uint32_t` | この行列が「tick が走る前」の状態 |
| `alive` | `uint8_t` | 0 なら、この Tick からエンティティは存在しない |
| `pad` | `uint8_t[3]` | パディング |
| `m` | `float[12]` | ワールド行列の 3×4。`[0..8]` が各軸（行優先）、`[9..11]` が平行移動 |

### 4.7 `InputOverride` と `InputOverrideSet::Apply`

ライブレーンの Tick `[fromTick, toTick)` が走るとき、入力レーン `lane` に次を適用する。

| 種類 | 対象 | 方法 |
|---|---|---|
| OR | `keys`、`mouseButtons`、`padButtons`、`padConnected` | `orBits` を OR |
| 置換 | `padLX`、`padLY`、`padRX`、`padRY`、左右トリガー、`mouseDeltaX` / `mouseDeltaY` | `setMask` の `kSet*` ビットが立っている軸を `setValues` で置き換える（軸は OR できないため） |

`HoldAction` はアクションを押し続ける上書きを作る。経路は `keys[0]` → `padMask` の最下位ビット → `mouseMask` の最下位ビットの順に 1 本だけ選ぶ。全部立てると「キーとパッドを同時に押した」記録になるためである。`HoldAxis` は値が正なら `posKey`、負なら `negKey`、キーが無ければ `padAxis` を `value × 32767`（トリガーは `|value| × 255`）に置き換える。

適用は `EngineLoop` の入力置換の連鎖（verify / net / 合成入力）の後ろで行う。その結果がリングのエントリに記録されるので、後からシークしても同じビットが再現する。

- ★verify とネットでは適用しない（`EngineLoop` 側の条件 `ttLive && !netEnabled`）。ハッシュ、`.rep`、スナップショットの版には影響しない。
- ★意味は「ライブレーンの to-do」である。レーンを切り替えて同じ Tick をもう一度走らせると、また効く。消すなら `Clear`。
- ★文字キュー（`chars` / `charCount`）とゲーム面（`mouseSurfX` / `mouseSurfY`、`surfW` / `surfH`）は上書きしない。文字は毎 Tick 積むと連打になり、面を変えると記録済みの当たり判定の土俵が別物になる。

## 5. 処理の流れ（シークと分岐）

```mermaid
sequenceDiagram
    participant UI as "Timeline UI"
    participant TT as "TimeTravel"
    participant EL as "EngineLoop"
    participant SN as "RestoreSimSnapshot"
    UI->>TT: RequestSeek(150)
    Note over TT: scrubbing_ = true
    EL->>TT: SnapshotAtOrBefore(150)
    TT-->>EL: Tick 130 の blob
    EL->>SN: 復元
    loop Tick 130 から 149
        EL->>TT: Entry(t) の入力
        EL->>EL: RunOneTick
    end
    EL->>TT: ReportSeek（HashAtTick(150) と比較）
    UI->>TT: EndScrub（再生）
    EL->>TT: NeedsBoundaryCheck(150)
    EL->>TT: Fork(refs, 150)
    Note over TT: 150 以降の未来を分岐 B へ<br>編集後の状態を pinned で撮る
    EL->>EL: RunOneTick（新しい未来）
    EL->>TT: OnTickEnd
```

シークの再シムと結果の報告は `EngineLoop.cpp` が行う。シーク結果のハッシュ照合で `HashMismatch` になるのは、C# レーンや非決定論が sim に混入したときである（`SeekOutcome` のコメント）。

## 6. アルゴリズム解説

### 6.1 リングの追い出し（`Evict`）

`TakeSnapshot` のたびに呼ぶ。

1. 予算（`maxBytes`）を超えていれば、まず分岐側の pinned でないスナップショットを、最も古い分岐から 1 枚ずつ落とす。エントリ列は残すので、分岐点から再シムして辿り着く能力は失わない。
2. それでも予算超過か、ライブの枚数が `maxSnapshots` を超えていれば、ライブの古い方から落とす（最低 1 枚は残す）。
3. ライブの最古のスナップショットより前のエントリを捨て、`firstTick_` をそこまで進める。新しい `startHash_` は捨てたエントリの最後の `hashAfter`。最古のスナップショットより前へは戻れないので、その入力を持っていても意味が無い（★）。
4. `PruneUnreachable` で、ライブの最古 Tick より前で分岐したものを部分木ごと消す。

### 6.2 分岐の本数上限（`EnforceBranchLimit`）

`maxBranches` を超えたら、最も古い葉から消す。親を先に消すと、子の prefix が宙に浮くからである。いま作ったばかりの分岐（捨てた未来そのもの）は候補から外す。★`SwitchToBranch` の途中では呼ばない。継ぎ足し待ちの要素が葉として消えるためである。

### 6.3 同一の分岐の畳み込み（`CollapseIdentical`）

ライブが分岐の終端に追いついた Tick で 1 回だけ、`parent` がライブの葉の分岐と `FirstDivergence` で比べる。差が無ければ消す。Step や再開を繰り返したときに量産される、同じ入力で同じ未来をなぞっただけの分岐は残す価値が無い（コメント）。

計算量: `FirstDivergence` は共通範囲の Tick 数に比例し、Tick ごとに `HashAtTickOn` が親をたどる（分岐の深さぶん）。

## 7. 前提と落とし穴

- **スナップショットは「Tick が走る前」の状態。** Tick 末に撮った blob は Tick `ranTick + 1` の前の状態として登録する。
- **`SplitSuffix` は `branches_` に要素を足すので、それまでに取った `LaneRef` の参照が無効になる。** 実装は追加の後に触らない（★）。
- **記録、照合、ネット中はリングが無い。** `Hold()` は何もせず、従来のポーズになる（`Hold` のコメント）。
- **C# スクリプトの状態は巻き戻らない。** シークで `HashMismatch` が出たときの第一の疑い先になる。
- **`GhostTrack` の `slotByIndex_` は `entity.index` → 添字 + 1。** `SlotFor` が `entities` を伸ばしうるので、参照は取り直す（`Sample` の★）。

## 8. テスト

[`TimeTravelSelfTest.cpp`](../../../../../src/Engine/Engine/Replay/TimeTravelSelfTest.cpp) の `RunTimeTravelSelfTest()`。リングの方針を検証する。「戻して再シムしたら元のハッシュに戻る」の実データ検証は `--timetravel-selftest` の担当である（`TimeTravelSelfTest.h`）。

| 項目 | 固定している性質 |
|---|---|
| 開始 | `SetEnabled(true)` は要求だけで、`Begin` でリングが始まる。空のリングは `[100, 100)` |
| 記録 | 90 Tick で `[100, 190)`、スナップショットは 100 / 130 / 160 / 190。`HashAtTick(t)` は 1 つ前のエントリの `hashAfter` |
| 最寄り探索 | `SnapshotAtOrBefore(175)` は 160、リングの前は無し |
| ポーズ | ポーズ Tick は撮影間隔に数えないが記録される。次の境界はチェックが要る |
| 分岐 | Tick 150 を走り直すと、未来が 1 本の分岐になり、分岐点より後のライブのスナップショットが移る。分岐の前半は親から引ける |
| 入れ子の分岐 | 130 で `Fork` すると B2 ができ、B1 の親が B2 に移る |
| 編集点 | 未来なしでも編集されていれば分岐は作らずに撮り直し、`HasEditPointBetween` と `FirstDivergence` が編集点を指す |
| 切り替え | `SwitchToBranch(B1)` でライブが B1 の続きになり、古い未来は分岐として残る |
| 同一の畳み込み | 同じ未来をなぞった分岐は消える |
| 追い出し | `maxSnapshots` を超えると範囲が最古のスナップショットまで縮み、届かなくなった分岐が消える |
| 本数上限 | `maxBranches` を超えると最古の葉から消える |
| ゴースト | 予算 1 バイトで即 truncated。動いたときだけキーが増え、`KeyAt` が直前のキーを返し、消えると墓標が積まれる |
| 入力の上書き | OR と置換、範囲の終端は含まない、`playerCount` 外のレーンは触らない、ラベルがアクション名を持つ |
| 差分の報告 | 1 フィールドの変化が 1 行（5 列）の報告になる |
| ホールドとステップ | `Begin` 前の `Hold` は何もしない。`RequestStep(1)` は 1 Tick で使い切り、`EndScrub` は残りを捨てる |

## 9. 関連

- [Replay の入口](README.md)、[SimSnapshot.md](SimSnapshot.md)、[WorldHasher.md](WorldHasher.md)（`DiffHashDumps`）
- [Loop](../Loop/README.md) — シーク、再シム、ゴーストの焼き込み
- [ADR-018 What-if 分岐](../../../../adr/ADR-018-whatif-branches.md)
