# Animation — アニメーターコントローラ（ステートマシン）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AnimatorController.h`](../../../../../src/Engine/Engine/Animation/AnimatorController.h) / [`AnimatorController.cpp`](../../../../../src/Engine/Engine/Animation/AnimatorController.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §12.2（M22 / M89）、§10.14 C（遷移の割り込み）と A（ヒットストップ）、§10.13（スプライト列）、[ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md) 決定 5 |
| 確認したコミット | `2863e97` |

`AnimatorController.cpp` は 2170 行ある。このページはステートマシンの本体（アセット、パラメータ、遷移、`Update` の手順、`AnimatorPlay`、スプライト列の書き込み）を説明する。
ブレンドツリーとポーズプログラムの組み立ては [BlendTree.md](BlendTree.md)、アニメイベントは [ClipEvents.md](ClipEvents.md)、ルートモーションは [RootMotion.md](RootMotion.md) に分けた。

## 1. 役割

`AnimatorControllerComponent` を持つエンティティごとに、ステートの時計を進め、遷移を判定し、その Tick の姿を書く。書く先は 3 種類ある。

| 種類 | 書き先 | 経路 |
|---|---|---|
| プロパティクリップ | アニメータ配下のコンポーネントのフィールド（`LocalTransform` など） | `ApplyClipPose` / `ApplyClipPoseBlended`（[AnimationClip.md](AnimationClip.md)） |
| 骨クリップ | 配下の `SkinnedMeshComponent` の `poseLayers`（ポーズプログラム） | `WriteSkeletalProgram`（[BlendTree.md](BlendTree.md) §5） |
| スプライト列 | `Sprite2DComponent::sprite` | `WriteSpriteFrame`（本ページ §8） |

同じステートがプロパティクリップと骨クリップを同時に持ってもよい。スプライトは骨と排他で、プロパティクリップとは併用できる（`ControllerState::spriteHash` のコメント）。

受け持たないこと。

- 骨のポーズ評価（層の畳み込み、IK） → [SkinningAndPose.md](SkinningAndPose.md)
- イベントの配送先（BT、オーディオ、知覚、エフェクト） → `TickRunner`（`src/Engine/Engine/Loop/`）
- Behavior Tree からの強制遷移の呼び出し → `BehaviorTreeSystem`（`AnimatorPlay` を呼ぶ側）

## 2. 構成

```mermaid
classDiagram
    class ControllerLibrary {
        +LoadFromFile(path)
        +Register(path, asset)
        +Get(hash)
        +ToJson(asset)
        +FromJson(json, asset)
    }
    class ControllerAsset {
        parameters
        states
        transitions
        clipEvents
        defaultState
    }
    class ControllerState {
        clipHash
        skelClipHash
        blendType
        spriteHash
        speed
        loop
    }
    class ControllerTransition {
        from
        to
        duration
        hasExitTime
        canInterrupt
        conditions
    }
    class AnimatorControllerComponent {
        currentState
        stateTimeTicks
        transitionTo
        transitionTick
        params
    }
    class AnimatorControllerSystem {
        +Update(world, controllers, clips, models)
        +FiredEvents()
    }
    ControllerLibrary "1" o-- "*" ControllerAsset
    ControllerAsset "1" o-- "*" ControllerState
    ControllerAsset "1" o-- "*" ControllerTransition
    AnimatorControllerComponent ..> ControllerAsset : "controller の AssetID で引く"
    AnimatorControllerSystem ..> AnimatorControllerComponent : "更新"
    AnimatorControllerSystem ..> ControllerLibrary : "読む"
```

アセット（`ControllerAsset`）は不変の定義で、実行時の状態は全部 `AnimatorControllerComponent` に置く。システム自身が持つのは作業領域（`driven_`、`fired_`、`passed_`）だけで、sim 状態ではない。

## 3. 主要な型

### 3.1 `ControllerAsset`

| メンバー | 型 | 意味 |
|---|---|---|
| `hash` | `uint64_t` | `ControllerLibrary` のキー（GUID または path-hash） |
| `name` / `path` | `std::string` / `std::wstring` | 表示名と `.controller.json` のパス |
| `defaultState` | `int32_t` | 保存される既定ステート。`AnimatorControllerSystem::Update` は読まない（後述 §9） |
| `parameters` | `std::vector<ControllerParam>` | 宣言順 = `params` の index。上限 `kMaxParams = 16` |
| `states` | `std::vector<ControllerState>` | ステート |
| `transitions` | `std::vector<ControllerTransition>` | 遷移。宣言順がそのまま優先順位 |
| `clipEvents` | `std::vector<ControllerClipEvents>` | 骨クリップごとのイベント（[ClipEvents.md](ClipEvents.md)） |

### 3.2 `ControllerState`

| メンバー | 型 | 意味 |
|---|---|---|
| `name` | `std::string` | ステート名。`FindControllerState` が先頭一致で引く |
| `clipPath` | `std::string` | 旧形式（M39a 以前）の相対パス。読み込みの後方互換のためだけに残る |
| `clipHash` | `uint64_t` | プロパティクリップの GUID（`AnimationLibrary` のキー）。保存はこの数値参照 |
| `speed` | `int32_t` | 1 Tick に進める Tick 数（既定 1。負で逆再生） |
| `loop` | `int32_t` | 0 = 末尾で止める、1 = ループ |
| `skelClip` / `skelClipHash` | `std::string` / `uint64_t` | 骨クリップ名と `HashStr(skelClip)`。メッシュのモデルごとに名前で引く |
| `blendType` | `ControllerBlendType` | `None` / `Blend1D` / `Blend2D`。`None` 以外なら `skelClip` を使わない |
| `blendParam` / `blendParamY` | `int32_t` | ブレンドを決めるパラメータの index（`Blend2D` では x と y） |
| `blendChildren` | `std::vector<ControllerBlendChild>` | ブレンドツリーの子 |
| `spriteHash` | `uint64_t` | スプライト列の GUID。0 = 使わない |
| `rootMotionY` | `int32_t` | 1 = この状態の層はルートの縦の動きも担う（M95） |

`StateDrivesSkeleton(state)` は、`blendType != None` なら `!blendChildren.empty()`、そうでなければ `skelClipHash != 0` を返す。
`StateDrivesSprite(state)` は `spriteHash != 0`。

### 3.3 `ControllerParam` と `ControllerParamType`

パラメータは `AnimatorControllerComponent::params[16]` の `int32_t` に入る。型はアセット側が宣言する。

| `ControllerParamType` | 値 | `params` への入り方 | 条件での比べ方（`ConditionMet`） |
|---|---|---|---|
| `Int` | 0 | そのまま | `raw` と `value` を `op` で |
| `Float` | 1 | `float` のビット列（`std::bit_cast`） | ビット列を `float` に戻し、`floatValue` と `op` で |
| `Bool` | 2 | 0 / 1 | `(raw != 0)` と `(value != 0)` を `op` で |
| `Trigger` | 3 | 1 = 立っている | `raw != 0` なら真。`op` と値は見ない |

`float` をビット列のまま保存する理由は、`AnimatorControllerComponent` のコメントによる。保存・ハッシュ・スナップショットが整数のまま扱え、型を知らない経路でも値が変わらない。
宣言が無い index（`parameters` の範囲外）は `Int` として扱う（`ControllerParamTypeAt`）。
`ControllerParamType` の値は `EngineAPI.h` の `MyeAnimatorParamType` と同じでなければならない（ヘッダの ★ コメント）。

### 3.4 `ControllerTransition` と `ControllerCondition`

| メンバー | 型 | 意味 |
|---|---|---|
| `from` | `int32_t` | 元のステート。-1 = Any State |
| `to` | `int32_t` | 先のステート |
| `duration` | `int32_t` | ブレンド長（Tick）。0 以下は 1 に丸める |
| `hasExitTime` | `int32_t` | 1 = 元のステートが末尾に達したときだけ遷移できる |
| `canInterrupt` | `int32_t` | 1 = 遷移中でも評価する（`hasExitTime` が 1 のものは対象外） |
| `conditions` | `std::vector<ControllerCondition>` | 全部満たせば遷移（AND） |

`ControllerCondition` は `param`（index）、`op`（`CondOp`: `Gt` / `Ge` / `Lt` / `Le` / `Eq` / `Ne`）、`value`（整数）、`floatValue` を持つ。
`FromJson` は、参照先の宣言が `Float` なら `value` を小数で読んで `floatValue` に入れ、それ以外は整数で `value` に入れる。`parameters` を先に読み終えてから遷移を読むのはこのため。

### 3.5 `AnimatorControllerComponent`

| メンバー | 型 | 意味 |
|---|---|---|
| `controller` | `AssetID` | `ControllerLibrary` のキー |
| `currentState` | `int32_t` | 今のステートの index |
| `stateTimeTicks` | `int32_t` | 今のステートの再生位置（Tick） |
| `transitionTo` | `int32_t` | 遷移先のステート。-1 = 遷移していない |
| `transitionTick` / `transitionDuration` | `int32_t` | 遷移の経過と全長（Tick） |
| `transitionToTime` | `int32_t` | 遷移先ステートの再生位置（Tick） |
| `params` | `int32_t[16]` | パラメータの値（型は `ControllerAsset::parameters`） |
| `statePhase` / `transitionToPhase` | `uint32_t` | ブレンドツリーのステートの位相（1 周 = 2^32）。それ以外のステートでは 0 のまま |
| `stateEntered` | `int32_t` | 1 = 今のステートの時計をまだ 1 度も進めていない（イベントの入った Tick 用） |
| `rootMotionVelocity` | `XMFLOAT3` | この Tick のルートモーションの速度（m/s、ワールド） |
| `applyRootMotion` | `bool` | true = その速度でエンティティを動かす |
| `rootMotionDeltaRotation` | `XMFLOAT4` | この Tick のヨー（ワールドの Y 軸まわり） |
| `pauseTicks` | `int32_t` | > 0 の間、時刻・遷移・イベントを進めない（M95 ヒットストップ） |

このコンポーネントは `kComponentNoHash` を付けていない。`LocalTransform` を駆動するので、状態はワールドハッシュの対象である（`Components.h` のコメント）。

## 4. `ControllerLibrary` と JSON 形式

`ControllerLibrary` は `AnimationLibrary` と同じ構造で、`std::unordered_map<uint64_t, ControllerAsset>` を持つ。`HashForPath` は `assetkey::Resolve(NormalizePathKey(path))`。

- `LoadFromFile(path)`: JSON を読み、`FromJson` の結果の `name` をファイル名で上書きする。旧形式の `clipPath` は、コントローラファイルのあるディレクトリからの相対パスとして `AnimationLibrary::HashForPath` で `clipHash` に解決する。
- `ToJson` は `"controller": 3` を書く。v1 と v2 は読める。保存時は v3 になる（`ToJson` のコメント）。
- `Enumerate()` は整列しない（`unordered_map` の反復順のまま返る）。`AnimationLibrary::Enumerate` と `SpriteAnimLibrary::Enumerate` は名前で整列するので、ここだけ異なる。エディタの一覧にしか使われないが、順序が実行ごとに変わりうる。

JSON の主なキーは次のとおり（`FromJson` と `ToJson` から確認した）。

| 場所 | キー | 内容 |
|---|---|---|
| ルート | `defaultState`、`parameters[]`（`name`、`type`）、`states[]`、`transitions[]`、`clipEvents` | `type` は `int` / `float` / `bool` / `trigger`。無ければ `int` |
| `states[]` | `name`、`clip`、`speed`、`loop`、`skel`、`sprite` | `clip` は数値なら GUID、文字列なら旧パス |
| `skel` | `clip` / `blend1d` / `blend2d`、`rootMotionY` | `blend2d` が `blend1d` と `clip` より優先、`blend1d` が `clip` より優先 |
| `blend1d` | `param`、`children[]`（`clip`、`threshold`） | |
| `blend2d` | `paramX`、`paramY`、`children[]`（`clip`、`x`、`y`） | |
| `transitions[]` | `from`（既定 -1）、`to`、`duration`（既定 8）、`hasExitTime`、`canInterrupt`、`conditions[]`（`param`、`op`、`value`） | `op` の既定は `gt` |

`sprite` を読んだ場合は、骨の指定（`skelClip`、ブレンドツリー、`rootMotionY`）をすべて捨てる。骨の指定も同時にあった場合は `MYE_LOG_WARN` を出す。
パラメータの宣言が 16 個を超えると、先頭 16 個だけ残して警告を出す（値の置き場が無い宣言を黙って無視すると、条件が常に偽になるため）。

## 5. 主要な関数

| 関数 | 入力 → 出力 | 備考 |
|---|---|---|
| `FindControllerState(ctrl, name)` | 名前 → index または -1 | 同名が複数なら先頭 |
| `FindControllerParam(ctrl, nameHash)` | `HashStr(name)` → index または -1 | `kMaxParams` 以降の宣言は引かない |
| `ControllerParamAsFloat(ctrl, index, params)` | → `float` | `Int` は変換、`Float` はビット列を戻す、`Bool` / `Trigger` は 0 か 1。`params` が null か範囲外なら 0 |
| `AnimatorSetParam(world, entity, nameHash, type, bits, controllers)` | → `bool` | 宣言の型が `type` と違う、またはコンポーネント・アセット・名前が無ければ何も書かず `false`。`Bool` / `Trigger` は `bits != 0` を 1 に揃える |
| `ControllerStateLengthTicks(ctrl, state, params, clips, mainModel)` | → Tick | 下の §6 |
| `CollectDrivenSkinnedMeshes(world, e, out)` | 部分木の `SkinnedMeshComponent` を前順で `out` へ | 別の `AnimatorControllerComponent` を持つ子孫の部分木は `SkipChildren` で飛ばす |
| `MainSkinnedModel(world, e, models)` | → `const SkinnedModel*` | 駆動対象のうち entity index が最小のもののモデル |
| `AnimatorPlay(world, e, stateIndex, durationTicks, controllers)` | → `bool` | §7 |

`AnimatorSetParam` の呼び出し元は ABI の `AnimatorSet*`（スクリプト側）である。`AnimatorPlay` は `BehaviorTreeSystem.cpp`（BT の `PlayAnimation` ノード）が呼ぶ。

### 5.1 ステートの長さ `ControllerStateLengthTicks`

優先順位は次のとおり。

1. `spriteHash != 0`: スプライト列の `lengthTicks`（`spriteanim::Resolve` で引く。未登録または 0 なら下へ落ちる）。
2. `blendType != None`: `params` の今の値でのブレンド重みによる、子の長さの加重平均（切り上げ）。`(Σ(wQ_i · L_i) + 65535) / 65536`。子のクリップが 1 本も引けないと、下へ落ちる。
3. `skelClipHash != 0` かつ主モデルがある: そのモデルの骨クリップの長さ（`SkeletalClipTicks`）。
4. プロパティクリップの `lengthTicks`。無ければ 0（時刻が進まない）。

ヘッダの ★ コメントによれば、Animator と BT の `PlayAnimation` が同じこの関数を通す。片方だけ骨の長さを知らないと、遷移の終わりと `waitForEnd` の終わりが食い違うため。

## 6. `AnimatorControllerSystem::Update` の流れ

呼び出し元は `TickRunner.cpp` のフェーズ 3.5 で、`animationSystem.Update` の直後（[README.md](README.md) §3）。
`ForEachArchetype` で `AnimatorControllerComponent` を持つアーキタイプを走査し、行ごとに次を行う。

```mermaid
flowchart TD
    A["コントローラ解決<br>states が空なら skip"] --> B["骨ステートがあれば<br>driven_ を収集"]
    B --> C{"IsEntityActive?"}
    C -->|"偽"| F1["freezePose して continue"]
    C -->|"真"| D{"pauseTicks > 0?"}
    D -->|"真"| F2["freezePose<br>速度 0 を書く<br>pauseTicks を 1 減らす"]
    D -->|"偽"| E["1 遷移チェック"]
    E --> G["2 プロパティクリップ適用"]
    G --> H["3 時計を進める<br>advance"]
    H --> I["4 アニメイベント"]
    I --> J["5 遷移を終える"]
    J --> K["6 ポーズプログラム書き込み"]
    K --> L["6b スプライトのコマ"]
    L --> M["7 イベント位置の解決"]
    M --> N["8 ルートモーション"]
```

手順の要点（番号はソースのコメントと一致）。

**前処理。** `HasSkeletalStates` が真のときだけ `CollectDrivenSkinnedMeshes` で `driven_` を作る。骨ステートが無いコントローラは部分木を辿らない（M22 からの経路を変えないため。ソースのコメント）。
`mainModel = MainModelOf(...)` を求め、`stateLength`、`phaseDelta`、`isBlend` のラムダを用意する。`currentState` が範囲外なら 0 に直す。

**非アクティブ（`!IsEntityActive`）。** `freezePose` を呼んで `continue`。`freezePose` は、プログラムを持つメッシュの `poseClaim` を 1 にして保ち、各層の `prevTimeQ = timeQ`、`stepQ = 0` にする。
`stepQ` を 0 に落とすのは、残すと止まっている間も最後の Tick の動きを毎 Tick 描画補間で繰り返すため。

**ヒットストップ（`pauseTicks > 0`）。** `freezePose` を呼び、`rootMotionVelocity` と `rootMotionDeltaRotation` を恒等に書く。`applyRootMotion` なら、`rootMotionY` の層が残っている間は縦の入力を 0 で保つ（`ApplyRootMotion(world, e, zero, ..., holdVertical)`）。そのあと `--c->pauseTicks`。
非アクティブとヒットストップは別扱いで、非アクティブの間は `pauseTicks` を減らさない（engine_spec.md §10.14 A）。

### 手順 1: 遷移チェック

遷移していないとき（`transitionTo < 0`）は、`transitions` を宣言順に見て、最初に採用できた遷移を使う。次をすべて満たすもの。

1. `t.to` が範囲内で、`t.to != currentState`。
2. `t.from == -1`（Any State）または `t.from == currentState`。
3. `hasExitTime` が 1 なら、元のステートが末尾に達している。
   - ブレンドツリーなら `BlendExitReached(statePhase, phaseDelta)`（次の進みで位相が 1 周に達する）。
   - それ以外は `len > 0 && stateTimeTicks >= len - 1`（`len = stateLength(currentState)`）。
4. `AllConditionsMet`（全条件が真）。

採用したら `ConsumeTriggers`（その遷移の条件が参照する `Trigger` を 0 に戻す）を呼び、`transitionTo = t.to`、`transitionTick = 0`、`transitionDuration = max(t.duration, 1)`、`transitionToTime = 0`、`transitionToPhase = 0` を書く。
採用されなかった遷移の `Trigger` は消費しない。

遷移中のときは `canInterrupt != 0` かつ `hasExitTime == 0` の遷移だけを見る。

- `settledState`（今の遷移を近い側へ確定したときのステート）は `transitionTick * 2 >= transitionDuration ? transitionTo : currentState`。
- `t.to` が `transitionTo` または `settledState` と同じなら飛ばす。
- `t.from` は -1、`currentState`、`transitionTo` のいずれかなら可。
- 採用したら `ConsumeTriggers` → `SettleTransitionToNearest(*c)` → 新しい遷移を張る。

`SettleTransitionToNearest` は、`transitionTick * 2 >= transitionDuration` なら遷移先を現在のステートにし（`currentState`、`stateTimeTicks`、`statePhase` を遷移先の値で置き換える）、そうでなければ元を残す。どちらでも `stateEntered = 0` にし、遷移の欄を 0 に戻す。混合ポーズは保存しないので、飛びは最大でも重み 0.5 ぶんになる（ソースのコメント）。

### 手順 2: プロパティクリップの適用

`clips.Get(sa.clipHash)` で今のステートのクリップを引く。遷移中は、両方あれば `ApplyClipPoseBlended(world, e, *clipA, stateTimeTicks, *clipB, transitionToTime, w)`。`w = transitionTick / transitionDuration`（`float`、整数 2 つの比）。片方だけなら、ある方を適用する。遷移していなければ `ApplyClipPose`。
手順 2 は時計を進める前の時刻で書く。骨クリップは手順 6 で進めた後の時刻で書くので、この 2 つは 1 Tick ずれる。

### 手順 3: 時計を進める

ラムダ `advance(index, time, phase, clock)` が 1 ステートぶんを進める。

```text
length  = stateLength(index)
clock.prevTime, clock.prevPhase = 進める前の値
AdvanceStateTime(time, st.speed, st.loop, length)
clock.timeStep = (st.loop && length > 0) ? st.speed : time - clock.prevTime
ブレンドツリーなら:
    delta = phaseDelta(index)
    phase = AdvanceBlendPhase(phase, delta, st.loop)
    clock.phaseStep = st.loop ? delta : int64(phase) - clock.prevPhase
```

`AdvanceStateTime` は `AnimationSystem` の `AdvanceTime` と同じ規則で、`length <= 0` なら何もしない。`loop` なら `time % length`（負は `((time % length) + length) % length`）、非ループは `length` または 0 で止まる。
`clock` は `StateClock`（`time`、`prevTime`、`timeStep`、`phase`、`prevPhase`、`phaseStep`）で、描画補間（M89f）とイベント判定とルートモーションが「この Tick にどこからどこまで動いたか」を知るための値である。sim の結果には使わない。
`fromEntered = (stateEntered != 0)` と `toEntered = (transitionTo >= 0 && transitionTick == 0)` は進める前に取っておく。現在のステートを進めたあと `stateEntered = 0` にし、遷移中なら遷移先も進めて `++transitionTick`。

### 手順 4 以降

手順 4（イベント）は [ClipEvents.md](ClipEvents.md)、手順 6（プログラム）は [BlendTree.md](BlendTree.md)、手順 8 は [RootMotion.md](RootMotion.md)。

**手順 5: 遷移を終える。** `transitionTick >= transitionDuration` になったら、`fromClock = toClock` に置き換えて（遷移が終わる Tick のプログラムは先の時計を引き継ぐ。ADR-027 決定 8）、`currentState`、`stateTimeTicks`、`statePhase` を遷移先の値にし、遷移の欄を 0 に戻す。`stateEntered` は変えない（0 のまま）。

**手順 6b: スプライト。** `WriteSpriteFrame` を呼ぶ（§8）。

## 7. `AnimatorPlay`

```cpp
bool AnimatorPlay(World& world, EntityID entity, int32_t stateIndex,
                  int32_t durationTicks, const ControllerLibrary& controllers);
```

`AnimatorControllerComponent` が無い、アセットが未登録、`stateIndex` が範囲外のときは何も変えず `false`。

- `durationTicks > 0`: 遷移中なら先に `SettleTransitionToNearest` で近い側へ確定する。そのあと `transitionTo = stateIndex`、`transitionTick = 0`、`transitionDuration = durationTicks`、`transitionToTime = 0`、`transitionToPhase = 0` を書く。混ぜる元（`currentState`、`stateTimeTicks`）は触らない。
- それ以外: `currentState = stateIndex`、`stateTimeTicks = 0`、`statePhase = 0`、`stateEntered = 1` に書き、遷移を捨てる。次の `Update` の進みが「入った Tick」になる。

ヘッダのコメントは、遷移中の `durationTicks > 0` を「遷移先だけを差し替えて混ぜ直す」と説明している。実装は先に近い側へ確定してから新しい遷移を張るので、元のステートが変わる場合がある。engine_spec.md §10.14 C の記述（settle rule に従う）は実装と一致する。ヘッダのコメントのほうが古い。

## 8. スプライト列の書き込み

`WriteSpriteFrame(world, entity, ctrl, c)` は手順 6b で毎 Tick 呼ばれる。

1. `CurrentSpriteFrame` が今のコマの `sprite` を返す。遷移中は `transitionTick * 2 >= transitionDuration` なら遷移先のステートと `transitionToTime`、そうでなければ元のステートと `stateTimeTicks`（整数比較）。選んだステートがスプライトを駆動しない、列が未登録または空なら 0。
2. 0 なら何も書かない。
3. `FindSpriteTarget` が、自身の `Sprite2DComponent`、無ければ部分木で最初（前順）の `Sprite2DComponent` を探す。別の `AnimatorControllerComponent` を持つ子孫の部分木は辿らない。結果はキャッシュせず、毎 Tick 探す（構造変更に追随する代わりにコストは部分木の大きさに比例する。ソースのコメント）。
4. `target->sprite = AssetID{ sprite }` を書く。Animator が勝つので、スクリプトが書いても次の Tick で戻る。

プロパティクリップ（手順 2）や骨と違い、スプライトは進めた後の時刻で書く。時刻は `ControllerStateLengthTicks` の長さで折り返すステート時計（`stateTimeTicks`）をそのまま使う。

## 9. 前提と落とし穴

- **宣言順が優先順位。** 遷移は宣言順に見て、最初に条件を満たしたものを採用する。`Trigger` は採用された遷移の分だけ消費する。
- **`defaultState` は実行時に使われない。** `Update` は `currentState` を `defaultState` へ初期化しない（`currentState` の範囲外のときだけ 0 に直す）。`defaultState` を読むのはエディタの `AnimatorControllerWindow` の表示だけ。実行時の初期ステートは `AnimatorControllerComponent::currentState`（既定 0）で決まる。
- **`canInterrupt` で採用した Tick は `stateEntered = 0`。** `SettleTransitionToNearest` が `stateEntered = 0` にする。engine_spec.md §10.14 C が、直前の `AnimatorPlay(0)` の `stateEntered = 1` を上書きすると明記している。
- **非アクティブとヒットストップは別。** 非アクティブ中は `pauseTicks` を減らさない。グローバルのヒットストップ（`TimeControl` の凍結）は Tick ゲートを閉じるので、Animator の更新自体が走らず `pauseTicks` も減らない（engine_spec.md §10.14 A）。
- **骨クリップの長さはモデルの読み込みに依存する。** モデルを読まない構成ではステートの時刻が進まない。ADR-027 決定 5 の既知の制約で、`replay_verify` の `anim` ジョブで全構成が同じ長さを読めることを確かめている。
- **イベントの `def` は `ControllerLibrary` の中を指す。** `AnimEventFired::def` は同じ Tick のうちに読むこと。コントローラの差し替えや再読み込みの後は使えない（ヘッダのコメント）。
- **Debug / Release の一致。** 時刻は整数、ブレンド係数は整数の比、位相は `uint32_t`。遷移判定に `float` の累積は無い。`float` が入るのはパラメータの `Float` 型と、ブレンド重みの計算（[BlendTree.md](BlendTree.md)）である。

## 10. テスト

`AnimatorControllerSelfTest.cpp` の該当ブロックは [README.md](README.md) §9 の表にまとめた。このページの内容に対応するのは、(1) 決定論、(2) 遷移、(M39a)、(M85f) `AnimatorPlay`、(M89b)、(M89c) 型付きパラメータ、(M94)、M95 の 3 項目（ヒットストップ、遷移の割り込み、イベント時刻）である。

## 11. 関連

- [README.md](README.md)
- [BlendTree.md](BlendTree.md)、[ClipEvents.md](ClipEvents.md)、[RootMotion.md](RootMotion.md)
- [SkinningAndPose.md](SkinningAndPose.md)
- [AnimationClip.md](AnimationClip.md)
- [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md)
