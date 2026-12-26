# Animation — ブレンドツリーとポーズプログラムの書き込み

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AnimatorController.cpp`](../../../../../src/Engine/Engine/Animation/AnimatorController.cpp) の `ComputeBlend1DWeights`、`ComputeBlend2DWeights`、`QuantizeWeights`、`BlendPhaseDelta`、`AdvanceBlendPhase`、`BuildSkeletalSources`、`WriteSkeletalProgram`。公開宣言は [`AnimatorController.h`](../../../../../src/Engine/Engine/Animation/AnimatorController.h) |
| 層 | Engine |
| 関連する仕様 | [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md) 決定 5、6、7、8、[engine_spec.md](../../../../../engine_spec.md) §12.2（M89d / M89e / M89f の記述） |
| 確認したコミット | `2863e97` |

## 1. 役割

コントローラのステートが骨クリップを持つとき、`AnimatorControllerSystem::Update` は駆動する各 `SkinnedMeshComponent` に「ポーズプログラム」を書く。
プログラムは最大 8 層の `{clip, timeQ, weightQ}` の列である。このページは、層の列をどう作るか（ブレンドツリーの重み、位相、遷移中の重み）を説明する。
層を実際にポーズへ畳む処理は [SkinningAndPose.md](SkinningAndPose.md)。

## 2. 全体図

```mermaid
flowchart TD
    P["params の値"] --> W["ComputeBlendWeights<br>子の重み wQ (Q16)"]
    W --> D["BlendPhaseDelta<br>1 Tick の位相の進み"]
    D --> A["AdvanceBlendPhase<br>statePhase を更新"]
    A --> C["StateClock<br>prevPhase, phase, phaseStep"]
    W --> S["BuildSkeletalSources<br>SkeletalSource の列"]
    C --> S
    S --> R["WriteSkeletalProgram<br>メッシュごと"]
    R --> L["SkinnedMeshComponent.poseLayers"]
```

## 3. 重みの計算 `ComputeBlendWeights`

```cpp
int32_t ComputeBlendWeights(const ControllerState& state, float x, float y,
                            BlendChildWeight (&out)[kMaxBlendLayers]);
```

入力はステートと、パラメータの値 `(x, y)`。出力は `out` の件数（0〜`kMaxBlendLayers = 4`）。
`BlendChildWeight` は `child`（`ControllerState::blendChildren` の index）と `weightQ`（Q16。`SkinnedMeshComponent::kPoseWeightOne = 65536` が満杯）を持つ。純関数で、エディタのプレビュー窓と共有する。

共通の規則は次のとおり。

- `out` は子の index の昇順に並ぶ。
- 重み 0 の子は出さない。
- 子が無ければ 0 件。
- 重みの和はちょうど 65536 になる。

`x` と `y` は `StateBlendWeights` が `ControllerParamAsFloat(ctrl, st.blendParam, params)` で `params` から取る。`y` は `Blend2D` のときだけ読み、それ以外は 0。

### 3.1 Q16 化 `QuantizeWeights`

float の重み `w[i]`（和は約 1）を、次の手順で整数にする。

```text
q[i] = int32( clamp(w[i], 0, 1) * 65536 )      （0 方向へ切り捨て、1 回だけ）
sum  = Σ q[i]
largest = w[i] が最大の i（同値なら先の i）
q[largest] += 65536 - sum
```

切り捨てで失った端数を、最大重みの要素に足して和を 65536 に揃える。float の累積を持たず、重みを `int32` で保存・比較できる。
ADR-027 決定 6 は、float を 1 回だけ計算して Q16 に切り捨て、端数を最大重みの子（同値なら index の小さい子）に足すと書いている。

### 3.2 1D（`ComputeBlend1DWeights`）

パラメータ 1 個の値 `x` で、閾値（`threshold`）の隣り合う 2 本を区分線形に混ぜる。

1. `lo` = `threshold <= x` を満たす子のうち閾値が最大のもの。`hi` = `threshold > x` を満たす子のうち閾値が最小のもの。同じ閾値なら先の子（`>` と `<` の厳密比較なので、先に見た子が残る）。NaN はどの比較も偽なので `hi` 側に入る。
2. `lo` と `hi` のどちらかが無ければ（`x` が両端の外）、ある方の子が満杯（`weightQ = 65536` の 1 件）。
3. 両方あれば `t = (x - threshold(lo)) / (threshold(hi) - threshold(lo))` を求める。`threshold(lo) <= x < threshold(hi)` なので分母は正で、`t` は `[0, 1)` に入る。
4. `lo` に `1 - t`、`hi` に `t` を割り当て、index の小さい順に並べて `QuantizeWeights` に渡す。Q16 が 0 になった子は出力しない。

例: 閾値 0（Idle）と 1（Walk）の 2 本で `x = 0.25` なら `t = 0.25`、重みは Idle 49152、Walk 16384（和 65536）。
計算量は子の数 `n` に対して O(n)。子の並びは閾値の昇順でなくてよい（ヘッダのコメント）。

### 3.3 2D（`ComputeBlend2DWeights`）

Freeform Cartesian（gradient band）。ソースのコメントは Johansen 2009 と Unity の 2D Freeform Cartesian と同じ式と書いている。

子 `i` の位置 `p_i = (posX, posY)`、入力 `p = (x, y)` に対して、子 `i` の影響を次の式で求める。

```text
h_i = min_{j != i} ( 1 - dot(p - p_i, p_j - p_i) / |p_j - p_i|^2 )
```

`h_i` を 0 以上に切り、`h` の大きい上位 `kMaxBlendLayers = 4` 本を、`h` の比で混ぜる。位置ちょうどではその子が満杯になる（`h_i = 1`、他は 0 以下）。

実装上の規則は次のとおり。

- `x` と `y` のどちらかが有限でなければ、index 0 の子が満杯。
- `|p_j - p_i|^2 == 0`（同じ位置の子）は、`j < i` のときだけ `i` を捨てる（先の子だけを使う）。
- `h` が `!(h > 0)` なら（NaN を含む）捨てる。
- 上位 4 本は挿入法で保つ。`h` の降順で、同値なら先に見た（index の小さい）子が前に来る。作業領域は 4 本ぶんで固定され、子の数によらず Tick ごとの確保が無い。
- 全体の `Σh` で正規化してから上位を選び直しても、上位 4 本の `h` の比を取っても同じ値になる（ソースのコメント）。後者を採った。
- 出力前に index の昇順へ並べ直し（挿入ソート）、`w[k] = topH[k] / Σ topH` を `QuantizeWeights` に渡す。
- 上位が 0 本になった場合は index 0 が満杯（有限の入力では来ない保険）。

計算量は `n` 本の子に対して O(n²)（各子について他の全部との距離を見る）。子の数は少ない前提で、ADR-027 決定 7 は作業領域の固定を理由に挙げる。

ADR-027 決定 7 が却下した案は、Simple Directional / Freeform Directional（角度の `atan2` が要り、子の配置の制約が増える）と、混ぜる本数を 8 本まで許す案（遷移の元と先が両方 2D だと 16 層になり、ポーズプログラムに収まらない）である。

## 4. 位相（phase）

ブレンドツリーのステートの再生位置は、時刻（Tick）ではなく `uint32_t` の位相である。`AnimatorControllerComponent::statePhase` / `transitionToPhase` に置く。1 周 = 2^32（`kPhaseCycle`）。
子のクリップは長さが違っても、同じ位相で進む。ADR-027 決定 6 は、歩き 60 Tick と走り 30 Tick が同じ周期でそろい、足の接地がずれないと説明している。

### 4.1 1 Tick の進み `BlendPhaseDelta`

```text
Δ = speed * 2^48 / Σ( wQ_i * L_i )       （int64、0 方向へ切り捨て）
```

`L_i` は主 `SkinnedMeshComponent` のモデルでの子 `i` のクリップの長さ（Tick。`BlendChildTicks` が `SkeletalClipTicks` で引く。モデルが無い、またはクリップが見つからなければ 0）。
`wQ` が Q16 なので、`Σ(wQ_i * L_i) / 65536` が「混ぜた 1 周の長さ（Tick）」になる。したがって `Δ = speed * 2^32 / (混ぜた周期)`。
`speed` は `[-32767, 32767]` に丸める（`kMaxBlendSpeed`。`speed * 2^48` が `int64` に収まる上限で、1 Tick に 3 万周を超える再生は意味を持たないとソースのコメントにある）。
`Σ(wQ_i * L_i) <= 0`（長さが引けない）なら `Δ = 0`。

例: 歩き 60 Tick と走り 30 Tick を重み 0.5 ずつ（`wQ = 32768`）で混ぜ、`speed = 1` のとき `Σ = 32768 × 90`、`Δ = 2^33 / 90 = 95,443,717`（切り捨て）。1 周は約 45 Tick（2^32 / 95,443,717 ≒ 45.0）で、2 本の長さの平均になる。
混ぜた周期に反比例するので、パラメータが動いても位相は飛ばない。

### 4.2 位相の更新 `AdvanceBlendPhase`

- ループ: `static_cast<uint32_t>(phase + delta)`（`uint64_t` の加算を `uint32_t` へ切り詰める = 2^32 を法とする折り返し。逆再生も同じ式）。
- 非ループ: `delta` を `[-2^32, 2^32]` に丸めてから、`phase + delta` を `[0, UINT32_MAX]` にクランプする。1 周より大きい進みは結果を変えないので、丸めて `int64` のあふれを防ぐ。張り付いた位相 `UINT32_MAX` は、各子の末尾ちょうどを表す。

`clock.phaseStep` は、ループなら `delta`、非ループなら実際に動いた量（`int64(phase) - prevPhase`）。

### 4.3 `hasExitTime`: `BlendExitReached`

`delta > 0 && uint64(phase) + uint64(delta) >= 2^32`。次の進みで位相が 1 周に達する Tick（周の最後の Tick）を表す。単一クリップの `time >= len - 1` に当たる。
逆再生（`delta <= 0`）と、長さ 0 の場合（`delta = 0`）は遷移を抜けない。

### 4.4 位相から時刻へ `BlendPhaseToTimeQ`

```text
span  = min(lengthTicks, INT32_MAX / 256) * 256        （BlendSpanQ）
timeQ = (uint64(phase) * uint64(span)) >> 32           （1/256 Tick）
```

非ループで `phase == UINT32_MAX` のときは `timeQ = span`（クリップの長さちょうど）。`lengthTicks <= 0` なら 0。
各 `SkinnedMeshComponent` は自分のモデルでの子の長さ `lengthTicks` でこれを計算する。長さの違うモデルでも周がそろう。

## 5. プログラムを作る

### 5.1 `BuildSkeletalSources`

入力はコントローラアセット、コンポーネント、`fromClock`（`currentState` の時計）、`toClock`（`transitionTo` の時計）。出力は `SkeletalSource` の配列（`out`）で、返り値が層数（0〜`kMaxSkeletalSources = 8`）。
`kMaxSkeletalSources = 2 * kMaxBlendLayers` で、遷移の元と先が両方ブレンドツリーでも収まる（`static_assert` で `SkinnedMeshComponent::kMaxPoseLayers` 以下を保証している）。

`SkeletalSource`

| メンバー | 型 | 意味 |
|---|---|---|
| `clipHash` | `uint64_t` | 骨クリップの名前の `HashStr` |
| `usesPhase` | `bool` | true = ブレンドツリーの子（位相を時刻にする） |
| `clock` | `StateClock` | 単一クリップは `time` 系、ブレンドの子は `phase` 系を使う |
| `loop` | `int32_t` | ステートの `loop` |
| `weightQ` | `int32_t` | この層の重み（Q16） |
| `rootMotionY` | `int32_t` | ステートの `rootMotionY` |

ステートの重みの決め方は次のとおり。

| 状況 | 出す層 |
|---|---|
| 遷移していない | 今のステートが満杯（骨を駆動しないなら 0 層） |
| 遷移中、どちらも骨を駆動しない | 0 層（書かない = 旧経路に戻る） |
| 遷移中、片側だけが骨を駆動する | そちらを満杯で出す |
| 遷移中、両方が骨を駆動する | 先の重み `toWeight = tick * 65536 / duration`（切り捨て）、元は `65536 - toWeight` |

ここで `tick = clamp(transitionTick, 0, duration)`、`duration = transitionDuration > 0 ? transitionDuration : 1`。元の層を先、先の層を後に並べる（層は先頭から順に畳むので、順序も入力の一部）。
ブレンドツリーのステート（`AppendStateSources`）は、ステートの重みを子の重みで割り振る。`weightQ = int64(stateWeightQ) * 子のwQ / 65536`（切り捨て）。
最後に、全層の和が 65536 になるよう、切り捨ての端数を最大重みの層（同値なら先の層）に足す。

### 5.2 `WriteSkeletalProgram`

メッシュごとに呼ぶ。`sm.poseLayerCount = count` にし、各層について次を書く。

| 欄 | 値 |
|---|---|
| `clip` | `model->FindClipByHash(src.clipHash)`。モデルが未登録、または名前のクリップが無ければ -1（バインドポーズ。層の数と重みは他のメッシュと揃える） |
| `rootMotionY` | `src.rootMotionY` |
| `timeQ` | 単一クリップ: `clock.time * 256`。ブレンドの子: `BlendPhaseToTimeQ(clock.phase, ticks, loop)`（`ticks` はこのメッシュのモデルでの長さ） |
| `prevTimeQ` | 同様に `clock.prevTime` / `clock.prevPhase` から |
| `stepQ` | 単一クリップ: `clock.timeStep * 256`。ブレンドの子: `timeQ - prevTimeQ` を基本とし、ループの折り返しだけ位相の進む向きで 1 周ぶん（`BlendSpanQ`）足し戻す。`phaseStep == 0` なら 0 |
| `weightQ` | `src.weightQ` |

使っていない層は `{}` に戻し、最後に `poseClaim = 1` を立てる。
未使用層を既定値に戻すのは、スナップショットの生バイトを入力だけで決まる形にするためである（ソースのコメント）。`SkinnedMeshComponent` は NoHash だが、生バイトはスナップショットに載る。
`stepQ` は描画補間（M89f）専用で、sim は読まない。1 Tick で 1 周以上進む速さは描画の補間でも追わない（ソースのコメント）。

## 6. 前提と落とし穴

- **決定論。** 重みは `float` で 1 回だけ計算して Q16 に切り捨てる。位相は `int64` の除算と `uint32` の加算だけで進む。`float` の累積は位相にも重みにも入らない。
- **主 `SkinnedMeshComponent` が長さを決める。** `Δ` と `stateLength` は、駆動対象のうち entity index が最小のメッシュのモデルで測る。走査順ではなく index で選ぶのは、兄弟の並べ替えでステートの長さが変わらないようにするため（ADR-027 決定 5）。
- **メッシュごとにクリップの index が違ってよい。** クリップは名前（`HashStr`）で持ち、メッシュごとに `FindClipByHash` で引く。見つからないメッシュの層は `clip = -1`。
- **遷移中のブレンドツリーは最大 8 層。** 2D で 4 本ずつ、元と先で計 8 本。2D の上位 4 本の制限は、この上限から来ている。
- **スプライト列のステートにはブレンドツリーが無い。** 読み込みが `sprite` を採り、骨の指定を捨てる（engine_spec.md §10.13）。
- `ControllerStateLengthTicks` は、ブレンドツリーでは `params` の今の値の重みを使う。パラメータが変わると `stateLength` も変わりうる。

## 7. テスト

`AnimatorControllerSelfTest.cpp` の「(M89d) 1D ブレンドツリー: 重み / JSON / 位相同期 / 遷移 / hasExitTime / 非ループ / 再開」と「(M89e) 2D ブレンドツリー: 重み / 上位 4 本 / 異常値 / JSON / paramY の配線」が対応する。一覧は [README.md](README.md) §9。

## 8. 関連

- [AnimatorController.md](AnimatorController.md)
- [ClipEvents.md](ClipEvents.md)、[RootMotion.md](RootMotion.md)
- [SkinningAndPose.md](SkinningAndPose.md)
- [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md) 決定 5〜8
