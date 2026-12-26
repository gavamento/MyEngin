# Animation — アニメイベント

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AnimatorController.h`](../../../../../src/Engine/Engine/Animation/AnimatorController.h) の `ControllerClipEvent`、`ClipEventPassDistance`、`AnimEventFired`、[`AnimatorController.cpp`](../../../../../src/Engine/Engine/Animation/AnimatorController.cpp) の `FireClipEvents`、`FireStateEvents`、`ResolveEventPositions` |
| 層 | Engine（配送は `src/Engine/Engine/Loop/TickRunner.cpp`） |
| 関連する仕様 | [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md) 決定 9、10、[engine_spec.md](../../../../../engine_spec.md) §12.2（M89h / M89i）、§10.14 F（イベント時刻の秒・フレーム指定） |
| 確認したコミット | `2863e97` |

## 1. 役割

骨クリップ（またはスプライト列）の中の位置に名前を付け、時計がその位置を通った Tick に、1 件のイベントとして発火させる。
`AnimatorControllerSystem::Update` が `FiredEvents()` に積むところまでが Animation の仕事で、受け手への振り分けは `TickRunner` が行う。Animator は BT・オーディオ・知覚を知らない（ADR-027 決定 9）。

## 2. 全体図

```mermaid
flowchart LR
    CE["clipEvents<br>(ControllerAsset)"] --> FS["FireStateEvents"]
    CK["StateClock<br>prev と現在"] --> FS
    FS --> FC["FireClipEvents"]
    FC --> PD["ClipEventPassDistance"]
    FC --> F["fired_"]
    F --> RP["ResolveEventPositions<br>pos を埋める"]
    RP --> TR["TickRunner の振り分け"]
    TR --> BT["Script: BT SendEvent"]
    TR --> AU["Sound: audioQueue"]
    TR --> EF["Effect: effectQueue"]
    TR --> NZ["Noise: PerceptionReportNoise"]
    TR --> DS["Disturb: DisturbanceQueueImpulse"]
```

## 3. 型

### 3.1 `ControllerClipEvent`

`ControllerAsset::clipEvents`（`ControllerClipEvents`: `clip` 名、`clipHash = HashStr(clip)`、`events`）の要素。クリップは名前で持つので、モデルごとに index が違ってよい。同じクリップ名が複数あれば先頭だけを使う（`FindClipEvents` は最初に一致したものを返す）。

| メンバー | 型 | 意味 |
|---|---|---|
| `name` / `nameHash` | `std::string` / `uint64_t` | 名前と `HashStr(name)`（`BtEventNameHash` と同じ） |
| `tick` | `int32_t` | クリップ先頭からの位置（Tick）。範囲は 0..クリップの長さ。外は発火しない |
| `minWeight` | `float` | 層の重み（0..1）がこれ未満の Tick は発火しない |
| `value` / `intValue` | `float` / `int32_t` | `Script` の `BtEvent::value` / `intValue` へそのまま渡す |
| `kind` | `ClipEventKind` | 受け手。`Script` / `Sound` / `Effect` / `Noise` / `Disturb` |
| `joint` | `std::string` | 位置を取るジョイント名（主メッシュのモデルで引く）。空・見つからなければエンティティの位置 |
| `asset` / `assetHash` | `std::string` / `uint64_t` | `Sound` は音のキー（JSON の `sound`）、`Effect` はプレハブのキー（`prefab`）。`HashStr(asset)` |
| `volume` / `pitch` | `float` | `Sound` の乗算（既定 1） |
| `loudness` / `range` | `float` | `Noise` の大きさ（既定 1）と距離（m、既定 10） |
| `disturbRadius` ほか | | `Disturb`（M96f）。`disturbRadius`（m、既定 1）、`disturbSpeed`、`disturbShape`（0 point / 1 radial / 2 cone）、`disturbDir[3]`、`disturbConeDeg`（既定 45 度）、`disturbDensity`、`disturbTrail`、`disturbRipple` |

JSON の読み込み（`ControllerLibrary::FromJson`）の規則は次のとおり。

- `kind` が未知なら警告して、そのイベントを読まない。`Disturb` は `shape` が不正、または `radius <= 0` のとき、イベントごと捨てる。
- `clipEvents` の値は、配列（従来）か `{"fps": N, "events": [...]}`。`fps` は `frame` 指定の換算にだけ使う。`fps` が正の有限値でなければ警告して 60 を使う。
- 位置は `tick` > `time`（秒、× 60）> `frame`（× 60 / fps）の順に採用する（`ClipEventTickFromJson`）。換算は `std::llround`（半分は 0 から離れる向き）で、有限でなければ 0、`int32` の範囲にクランプする。保存時は常に `tick` の配列で書く。
- オブジェクトのキー順（nlohmann はキーの辞書順）で `clipEvents` の並びが決まる。

### 3.2 `AnimEventFired`

`fired_`（`AnimatorControllerSystem` の作業領域。sim 状態ではない）に積まれる 1 件。

| メンバー | 型 | 意味 |
|---|---|---|
| `entity` | `EntityID` | コントローラを持つエンティティ |
| `nameHash` / `value` / `intValue` / `kind` | | イベント定義のコピー |
| `pos[3]` | `float` | 発火位置（ワールド）。`ResolveEventPositions` が埋める |
| `def` | `const ControllerClipEvent*` | `ControllerLibrary` の中を指す。同じ Tick のうちに読むこと |

`Update` の冒頭で `fired_.clear()` されるので、`FiredEvents()` は直近の `Update` の分だけを返す。

## 4. 判定 `ClipEventPassDistance`

```cpp
int64_t ClipEventPassDistance(int64_t pos, int64_t old, int64_t step, int64_t cycle,
                              int32_t loop, bool entered);
```

時計が 1 Tick に `old` から `step` 進んだ（逆再生は `step < 0`）とき、位置 `pos` を通ったか。通っていれば `old` からの距離（発火順のキー、0 以上）、通っていなければ -1。純関数で、`cycle` は時計と同じ単位でのクリップ 1 周の長さ。

区間は、`old` を含まず `old + step` を含む。順再生は `(old, new]`、逆再生は `[new, old)`。`entered`（ステートに入った Tick）のときは `old` も含め、`[0, new]` になる。

| 条件 | 規則（`span = |step|`） |
|---|---|
| `cycle <= 0`、`pos < 0`、`pos > cycle` | -1 |
| 非ループ | `dist = step >= 0 ? pos - old : old - pos`。`dist == 0` は `entered` なら 0、でなければ -1。`0 < dist <= span` なら `dist`、それ以外は -1 |
| ループ | `p = pos % cycle`、`o = ((old % cycle) + cycle) % cycle`。`dist = (((step >= 0 ? p - o : o - p) % cycle) + cycle) % cycle` |
| ループで `dist == 0` | `entered` なら 0、`span >= cycle`（1 Tick で 1 周以上）なら `cycle`、それ以外は -1 |
| ループで `dist != 0` | `span >= cycle` または `dist <= span` なら `dist`、それ以外は -1 |

要点は次のとおり。

- ループでは `pos == cycle` は `pos == 0` と同じ位置になる（1 周に 1 回）。
- 非ループの時計は端に張り付くので、終端は着いた Tick に 1 回だけ入る。張り付いた後は `step = 0`（`timeStep = time - prevTime`）になり、`dist == 0` かつ `entered` でないので -1。
- ループで 0 へ折り返す例。`cycle = 60`、`old = 59`、`step = 1`、`pos = 0` は `p = 0`、`o = 59`、`dist = 1`。`span = 1 <= 1` なので 1 を返し、発火する。
- 入った Tick を別扱いにするのは、「ループが 0 へ折り返した次の Tick」と「入った Tick」が、どちらも 0 から進むのに扱いが違うため。時刻だけでは区別できないので、`AnimatorControllerComponent::stateEntered` を持つ（ADR-027 決定 9）。

ADR-027 決定 9 が却下した案は 2 つある。時刻 0 から進む Tick を常に「入った Tick」とみなす案は、ループが 0 ちょうどへ折り返す速さ（`speed` 1 なら毎周）で位置 0 のイベントが 2 回鳴る。区間を `[old, new)` にする案は、発火がポーズより 1 Tick 遅れ、非ループの終端を別扱いにする必要が出る。

## 5. `FireClipEvents` と `FireStateEvents`

`FireClipEvents(entity, ce, lengthTicks, usesPhase, clock, loop, entered, weightQ, passed, fired)` は、1 層（長さ `lengthTicks` のクリップを `clock` で回したもの）が通ったイベントを、通った順に `fired` へ足す。

1. `lengthTicks <= 0` または `weightQ <= 0` なら何もしない。
2. 各イベントについて、`weightQ < MinWeightQ(minWeight)` なら飛ばす。`MinWeightQ` は `minWeight`（0..1）を Q16 へ 1 回だけ切り捨てる。NaN と負は 0。
3. 単一クリップは `ClipEventPassDistance(ev.tick, clock.prevTime, clock.timeStep, lengthTicks, loop, entered)`。
4. ブレンドの子は位相で判定する。`pos = EventPhase(ev.tick, lengthTicks, loop)`、`old = clock.prevPhase`、`step = clock.phaseStep`。`cycle` はループなら `2^32`、非ループなら `UINT32_MAX`（位相が `0..UINT32_MAX` に張り付き、端を含む区間を 1 周と見るため）。`EventPhase` は `(int64(tick) << 32) / lengthTicks`。非ループの末尾（`tick == lengthTicks`）は `UINT32_MAX`。クリップの外は -1。
5. 通ったものを `(dist, index)` の組で `std::sort` し、`fired` へ積む。同じ位置はイベントの並び順になる。

`FireStateEvents(ctrl, st, params, clock, entered, stateWeightQ, mainModel, entity, passed, fired)` は、ステートの種類で層を選ぶ。

| ステート | 判定する層 | 長さの出所 |
|---|---|---|
| スプライト列 | `spriteanim::Resolve` の `nameHash` を `clipEvents` のキーにして 1 層 | `anim->lengthTicks`（モデル不要） |
| 骨クリップ 1 本 | `skelClipHash` の 1 層 | 主モデルの `SkeletalClipTicks` |
| ブレンドツリー | 重みが最大の子 1 本だけ（同値なら index の小さい子。`w` は index 昇順なので最初に見つけた最大） | `BlendChildTicks(&mainModel, child)`。重みは `stateWeightQ * 子の wQ / 65536` |

ブレンドツリーで 1 本だけ判定するのは、歩きと走りの足音が二重に鳴るのを防ぐため（ADR-027 決定 9）。
主モデルが無ければ骨のイベントは発火しない。非アクティブの間は時計と同じく止まる。

### 5.1 Update での呼び出し（手順 4）

`ctrl->clipEvents` が空でなければ、遷移していないときは今のステート（重み満杯）、遷移中は元と先の順に `FireStateEvents` を呼ぶ。

- 遷移中の重みは `BuildSkeletalSources` と同じ。片側だけが骨またはスプライトを駆動するならそちらが満杯。両方なら `toWeightQ = tick * 65536 / duration`、`fromWeightQ = 65536 - toWeightQ`。
- 重み 0 の層（遷移を終える Tick の元など）は発火しない。
- 入った Tick: 元は `fromEntered`（`stateEntered != 0`）、先は `toEntered`（`transitionTick == 0`、遷移を始めて最初の進み）。
- イベントの判定は、遷移を終える（手順 5）前の、終える前の元と先で行う。

## 6. 位置の解決 `ResolveEventPositions`

プログラムを書いた後（手順 7）に呼ぶ。`fired_[first..]`（その Tick に、そのコントローラが発火させた分）の `pos` を埋める。

1. 既定の位置は、コントローラのエンティティの `WorldMatrixComponent` の平行移動（`WorldTranslation`）。
2. イベントが `joint` を持ち、主 `SkinnedMeshComponent` のモデルにそのジョイントがあれば、主メッシュの今のポーズ（今 Tick に書いたプログラム）の `SampleSkinnedLocals` を 1 回だけ組み、`JointGlobalFromLocals(model, locals, joint) × 主メッシュの WorldMatrix` の平行移動（`_41`〜`_43`）を使う。部位ソケットと同じ式（M48a）。

`WorldMatrixComponent` は `TransformSystem` の前に読むので、前 Tick の確定値になる。エンティティの移動ぶん 1 Tick 遅れる。ADR-027 決定 10 は、足音や土煙の用途では許容すると書いている。
同決定が却下した案は、ポーズを `TransformSystem` の後で引き直す案である。発火（フェーズ 3.5）と配る場所を分けることになり、BT のイベントだけ別の Tick に積む順序の問題が出る。

## 7. 配送（`TickRunner`）

`TickRunner.cpp` のフェーズ 3.5 が、`controllerSystem.FiredEvents()` を発火順に `switch (ev.kind)` で振り分ける。

| `kind` | 処理 |
|---|---|
| `Script` | `ts.behaviorTree->SendEvent(tickIndex, entity, entity, nameHash, pos, value, intValue)`。自分宛ての BT イベントで、次の Tick の冒頭で配られる。BT が無い構成では配らない |
| `Sound` | `ScriptAudioEvent`（`PlayAtPoint`、`key = assetHash`、`a = volume`、`b = pitch`）を `audioQueue` へ。`ReserveAudioHandle` は使わない（スクリプトの再生ハンドルの採番列を変えないため）。handle 0 = タグ無し |
| `Effect` | `EffectSpawnRequest`（`prefabKey = asset`、親なし、ワールド位置）を `effectQueue` へ。Tick 末の生成で、sim 状態なのでハッシュに入る |
| `Noise` | `PerceptionReportNoise(world, pos, loudness, range, entity)`。聞き手の保留欄に書かれ、次の Tick の知覚で消費される |
| `Disturb` | `BuildClipEventImpulse` で `FieldImpulse` を組み、`DisturbanceQueueImpulse`。同じ Tick の場の step が消費する |

## 8. 前提と落とし穴

- **イベントは Tick 境界の時計から判定する。** 描画補間（`prevTimeQ` / `stepQ`）は使わない。
- **発火順は決定的。** エンティティの走査順（アーキタイプ内の行順）→ 層 → 通った順。同じ位置ならイベントの並び順。
- **`def` を Tick をまたいで保持しない。** コントローラの再読み込みで失効する。
- **`minWeight` は層の重みで判定する。** ブレンドツリーの子は「ステートの重み × 子の重み」。
- **発火位置の 1 Tick 遅れ。** `WorldMatrix` が前 Tick の値であることは仕様。
- 位置 `tick` がクリップの長さを超えるイベントは、骨クリップの長さがモデルごとに違うため、モデルによって発火したりしなかったりする。

## 9. テスト

`AnimatorControllerSelfTest.cpp` の「(M89h) アニメイベント: 発火規則の表 / JSON / システム（入った tick・折り返し・遷移・minWeight・ブレンド）」「(M89i) エンジンが直接処理するイベント: 種類別の欄の JSON / 発火位置」「M95: イベント時刻の秒・フレーム指定」が対応する。

## 10. 関連

- [AnimatorController.md](AnimatorController.md)、[BlendTree.md](BlendTree.md)
- [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md) 決定 9、10
- [Audio](../Audio/README.md)、[AI](../AI/README.md)（受け手）
