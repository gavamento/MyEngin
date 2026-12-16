# Animation — スキニングシステムとポーズプログラム

| 項目 | 内容 |
|---|---|
| 対象ソース | [`SkinningSystem.h`](../../../../../src/Engine/Engine/Animation/SkinningSystem.h) / [`SkinningSystem.cpp`](../../../../../src/Engine/Engine/Animation/SkinningSystem.cpp)。ポーズの純関数は [`Skeleton.h`](../../../../../src/Engine/Renderer/Mesh/Skeleton.h) / [`Skeleton.cpp`](../../../../../src/Engine/Renderer/Mesh/Skeleton.cpp)。コンポーネントは [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h) の `SkinnedMeshComponent` |
| 層 | Engine（`Skeleton.*` は Renderer） |
| 関連する仕様 | [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md) 決定 1〜4、8、[engine_spec.md](../../../../../engine_spec.md) §12.2（M18 / M89 の行） |
| 確認したコミット | `2863e97` |

## 1. 役割

スケルタルアニメ（`SkinnedMeshComponent`）の時計を進め、「今のポーズ」を 1 つの関数に集約する。

- `SkinningSystem::Update`: 旧経路（`clip` / `timeTicks` / クロスフェード）の時計を進める。コントローラがポーズプログラムを書いた Tick は進めない。
- `SampleSkinnedLocals`: 描画、ラグドール、部位追従の 3 者が必ず通る、ポーズの局所行列の評価関数。
- `ComputeJointLocals*`（Renderer の `Skeleton.cpp`）: クリップをサンプルして局所行列を作る純関数。

ポーズ（ボーン行列）自体は描画専用で、`SkinnedMeshComponent` は `kComponentNoHash`（ハッシュしない）。ポーズは入力（層の列、時刻、重み、IK 目標）だけで決まる純関数の出力で、前 Tick のポーズを持たない（ADR-027 決定 1）。

受け持たないこと。

- 層の列を書く側（コントローラ） → [AnimatorController.md](AnimatorController.md)、[BlendTree.md](BlendTree.md)
- IK の目標の解決 → [TwoBoneIk.md](TwoBoneIk.md)
- GPU スキニングとボーンパレット → Renderer（`ComputeBonePalette` の先は本書の範囲外）

## 2. 全体図

```mermaid
flowchart TD
    CT["AnimatorControllerSystem<br>(poseLayers を書く)"] -->|"poseClaim = 1"| SK["SkinningSystem::Update"]
    SK -->|"claim なし: 旧経路の時計を進める"| SM["SkinnedMeshComponent"]
    CT --> SM
    IK["TwoBoneIkSystem<br>(poseIk を書く)"] --> SM
    SM --> SL["SampleSkinnedLocals<br>SampleSkinnedLocalsInterpolated"]
    SL --> A["SampleAnimatedLocals"]
    A --> LY["ComputeJointLocalsLayered"]
    A --> BL["ComputeJointLocalsBlended"]
    A --> JL["ComputeJointLocals"]
    SL --> PI["ApplyPoseIk<br>SolveTwoBoneIk"]
    SL --> R["描画"]
    SL --> RG["ラグドール"]
    SL --> PF["PartFollowSystem"]
```

## 3. `SkinnedMeshComponent` のポーズ関連メンバー

| メンバー | 型 | 意味 |
|---|---|---|
| `model` | `AssetID` | `SkinnedModelLibrary` のキー |
| `clip` | `int32_t` | 旧経路のクリップ index |
| `timeTicks` | `int32_t` | 旧経路の再生位置（Tick。秒 = `timeTicks / 60`） |
| `playing` / `loop` | `bool` | 再生中か、ループか |
| `fadeTicks` | `int32_t` | `clip` 切り替え時のクロスフェード長（Tick）。0 = 即時 |
| `observedClip` | `int32_t` | 前 Tick までに観測した `clip`。`kClipUnobserved`（`INT32_MIN`）= まだ見ていない |
| `fromClip` / `fromTimeTicks` | `int32_t` | フェード元のクリップと位置。フェード中は進めない（凍らせて溶かす） |
| `fadeElapsed` / `fadeTotal` | `int32_t` | 経過 Tick と開始時に確定した長さ。重み = `fadeElapsed / fadeTotal` |
| `poseLayerCount` | `int32_t` | 0 = 旧経路。1〜`kMaxPoseLayers`（8） = `poseLayers` の先頭から有効 |
| `poseClaim` | `int32_t` | その Tick にコントローラがプログラムを書いた印 |
| `poseLayers[8]` | `PoseLayer` | `clip`、`timeQ`（1/256 Tick）、`weightQ`（Q16）、`prevTimeQ`、`stepQ`、`rootMotionY` |
| `poseRootJoint` / `poseRootUp[3]` / `poseRootYaw` | | ルートモーション（[RootMotion.md](RootMotion.md) §5） |
| `poseIkCount` / `poseIk[4]` / `poseIkPelvisJoint` / `poseIkPelvisOffset[3]` | | IK（[TwoBoneIk.md](TwoBoneIk.md)） |

定数は `kPoseTimeQPerTick = 256`、`kPoseWeightOne = 65536`、`kMaxPoseLayers = 8`、`kMaxPoseIkChains = 4`。
プログラム以降のメンバーはフィールド登録されていない。シーンに保存せず、Inspector にも出ない。毎 Tick 書き直される値なので、保存すると古い値が残るため（ADR-027 決定 1）。生バイトはスナップショットに載る。

## 4. `SkinningSystem::Update`

`SkinnedMeshComponent` を持つ全エンティティを `ForEachArchetype` で走査し、次を行う。呼び出し元は `TickRunner` のフェーズ 3.5（`controllerSystem.Update` の後、`twoBoneIkSystem.Update` の前）。

1. **claim 判定。** `poseClaim != 0` なら、`poseClaim = 0`、`observedClip = clip` にして `continue`。旧経路の時計を進めない。`observedClip` を `clip` に揃えるので、駆動中の `clip` の直書きは無視され、駆動を外した後に遅れて切り替えとして効かない（ADR-027 決定 2）。
2. claim が無ければ `poseLayerCount = 0`、`poseRootJoint = -1`、`poseRootYaw = 0` に戻す。書き手が居なくなった次の Tick で自動的に旧経路へ戻る。
3. **`clip` の書き換え = 切り替え。** `observedClip != clip` のとき、`observedClip != kClipUnobserved` なら切り替えとして扱う。
   - `fadeTicks > 0`: `fromClip = observedClip`、`fromTimeTicks = timeTicks`、`fadeTotal = fadeTicks`、`fadeElapsed = 0`。フェード中にさらに切り替えると、元は「直前の目標クリップ」になる（混ざりかけの姿勢は持たない = 状態が整数数個で閉じる）。
   - `fadeTicks == 0`: `fadeTotal = fadeElapsed = 0`。
   - どちらも `timeTicks = 0`。最後に `observedClip = clip`。
   ★`playing` の判定より先に見る（止めたまま `clip` を変えて再開したとき、新しいクリップを途中から再生しない）。初めて見る `clip`（ロード / 生成直後）は切り替えとして扱わない（保存された `timeTicks` を潰さない）。
4. `playing == false` なら終わり。そうでなければ `fadeElapsed < fadeTotal` のとき `++fadeElapsed`。
5. モデルが無い、または `clip` が範囲外なら終わり。
6. `durTicks = SkeletalClipTicks(clip)`。`++timeTicks`。`durTicks > 0 && timeTicks >= durTicks` のとき、`timeTicks = (loop != 0) ? 0 : durTicks`。非ループは `durTicks` ちょうどで止まり、サンプラが末尾キー以降をクランプするので最後のコマの姿勢になる。

`SkeletalClipTicks(clip) = (duration > 0) ? int32(duration * 60 + 0.5) : 0`。秒を一度だけ四捨五入する。旧経路のループ、コントローラのステート長、BT の `waitForEnd` が同じ値を使う。1 Tick でもずれるとループの折り返しと終端の判定が食い違う（ヘッダの ★）。

## 5. ポーズの評価

### 5.1 サンプラ（`Skeleton.cpp`）

`FindSpan(times, t, i0, i1, f)` は昇順の時刻配列で `t` を挟む区間 `[i0, i1]` と補間係数 `f` を求める。範囲外は端にクランプし、`f = 0`。区間内は線形探索で、`f = (t - times[i0]) / (times[i1] - times[i0])`（区間が 1e-8 以下なら 0）。
`SampleVec3` は `XMVectorLerp`、`SampleQuat` は `XMQuaternionSlerp`（内積が負なら片側を反転して短い弧を通る）。トラックが無いチャネルは、ジョイントのバインド値（`bindT` / `bindR` / `bindS`）を使う。

glTF の `STEP` と `CUBICSPLINE` は、読み込み時に線形のキー列へ展開する（M89p、`ExpandToLinearKeys`）。`STEP` は同時刻の 2 キーの組、`CUBICSPLINE` は 60 Hz 以下の刻みでエルミート補間を再標本化する。式は次のとおり（`s` は区間内の 0〜1 の位置、`dt` は区間の長さ）。

```text
h00 = 2s^3 - 3s^2 + 1     h10 = s^3 - 2s^2 + s
h01 = -2s^3 + 3s^2        h11 = s^3 - s^2
p = h00*v0 + h10*dt*b0 + h01*v1 + h11*dt*a1
```

### 5.2 局所行列

3 つの関数がある。どれも行ベクトル規約で `local = S * R * T`。

| 関数 | 使う場面 | 備考 |
|---|---|---|
| `ComputeJointLocals(model, clip, timeSec, out)` | 旧経路の単独クリップ。プログラムの有効な層が 1 枚のとき | M18 の `ComputeBonePalette` 前半ループそのまま。ビット不変が SelfTest の対象 |
| `ComputeJointLocalsBlended(model, A, tA, B, tB, wB, out)` | 旧経路のクロスフェード | `wB` を `[0, 1]` にクランプ。T と S は `XMVectorLerp`、R は `XMQuaternionSlerp` |
| `ComputeJointLocalsLayered(model, layers, n, out)` | ポーズプログラム | 下記 |

`ComputeJointLocals` とは別関数にしてあるのは、フェードしていない経路を 1 命令も変えないためである（ヘッダの ★）。行列同士を線形に混ぜると回転成分が縮んで皮膚が痩せるので、T / S / R を別々に混ぜる。

### 5.3 層の畳み込み `ComputeJointLocalsLayered`

入力は `SkeletalLayer`（`clip`、`timeSec`、`weight` は整数）の配列。

1. `weight > 0` の層だけを先頭から最大 `kMaxSkeletalLayers = 8` 枚まで残す（`live`）。
2. 0 枚ならバインドポーズ（`ComputeJointLocals(model, -1, 0, ...)`）。1 枚なら `ComputeJointLocals(model, clip, timeSec, ...)` をそのまま呼ぶ。
3. 2 枚以上なら、層 `i` の混ぜる比を次で求める。和は `int64` で持ち、`float` へは 1 回だけ変換する。

```text
accumulated_i = w_0 + w_1 + ... + w_i
ratio_i       = float( double(w_i) / double(accumulated_i) )
```

4. ジョイントごとに、層 0 を初期値とし、`i = 1..` について次を繰り返す。

```text
T = lerp(T, T_i, ratio_i)
R = slerp(R, R_i, ratio_i)
S = lerp(S, S_i, ratio_i)
local = S * R * T
```

選んだ理由と却下案は ADR-027 決定 3 にある。1 層は旧関数へ委ねる設計で、`timeQ` が 256 の倍数なら `timeQ / (60 * 256)` が旧経路の `timeTicks / 60.0f` とビット一致する（分子と分母に同じ 2 の冪を掛けた商は丸めが変わらない。`|timeQ| < 2^24` の範囲）。単一クリップのステートが旧経路と同じ絵になる。
2 層なら `ComputeJointLocalsBlended` と同じ演算列になる。却下された案は、全層の四元数を重み付きで足して正規化する nlerp 和である。順序に依らない利点はあるが、2 層で既存のクロスフェードと一致しなくなる。
層の並びは書き手（コントローラ）が決定的に決めるので、畳み込みの順序依存は問題にならない。計算量は `O(ジョイント数 × 有効な層数)`。

### 5.4 `SampleAnimatedLocals`（アニメだけのポーズ）

- `poseLayerCount > 0`（`ActivePoseLayers` は `[0, 8]` にクランプする）ならプログラム。`timeSec = timeQ / kTimeQPerSecond`（`60 * 256`）。描画補間（§5.6）のときは `(prevTimeQ + stepQ * alpha) / kTimeQPerSecond`。`weight = weightQ`。`ComputeJointLocalsLayered` の後、`poseRootJoint >= 0` なら `StripRootMotion`。
- 旧経路でフェードしていなければ `timeSec = timeTicks / 60.0f` で `ComputeJointLocals`。
- フェード中は `weight = float(fadeElapsed) / float(fadeTotal)`（整数の比。float の累積を持たない = スナップショットから戻しても同じ重み）で `ComputeJointLocalsBlended(fromClip, fromTimeTicks / 60, clip, timeTicks / 60, weight)`。

### 5.5 IK を最後に重ねる `ApplyPoseIk`

`SampleSkinnedLocalsInterpolated` は `SampleAnimatedLocals` の後に `ApplyPoseIk` を呼ぶ。どの経路の結果にも IK が最後に乗る。
骨盤のずらし（`poseIkPelvisJoint >= 0`）が先で、`OffsetJointGlobal` が効く。下げた骨盤から脚を伸ばすため。続いて `poseIk` の鎖を書かれた順に `SolveTwoBoneIk` で解く。後の鎖は前の鎖の結果の上で解く。式は [TwoBoneIk.md](TwoBoneIk.md)。

### 5.6 描画補間 `SampleSkinnedLocalsInterpolated`

`SampleSkinnedLocals(model, sm, out)` は `SampleSkinnedLocalsInterpolated(model, sm, 1.0f, out)` そのもの。

`interpAlpha < 1.0f`（NaN は補間しない側へ倒す）のときだけ、`stepQ != 0` の層の時刻を `prevTimeQ + stepQ * alpha` で引く。`alpha >= 1` は `timeQ` そのもの。
決定的撮影、編集中、記録 / 再生中は `EngineLoop` が alpha = 1 にするので、golden とリプレイは変わらない（ADR-027 決定 8）。補間するのは時刻だけで、重みと旧経路は補間しない。部位追従とラグドールは補間を使わない（sim の Tick 境界の姿勢に付く）。
ループの折り返しでは `prevTimeQ + stepQ` がクリップの末尾を越えるが、サンプラが末尾でクランプするので、ループのクリップ（末尾と先頭が同じ姿勢）では滑らかに繋がる。

## 6. 「同じポーズか」の判定

| 関数 | 用途 |
|---|---|
| `UsesLocalsPath(sm)` | 局所行列の経路が必要か。層がある、フェード中、IK の鎖がある、骨盤のずらしがある、のどれか。偽なら描画はパレット直作りの経路（`ComputeBonePalette`）を通してよい |
| `SamePoseInputs(a, b)` | `a` と `b` が同じモデルなら同じポーズになるか。部位追従のポーズキャッシュのキー |
| `SameRenderPoseInputs(a, b)` | `SamePoseInputs` に描画補間の入力（層の `prevTimeQ` / `stepQ`）を足したもの。描画パレットのキャッシュのキー |
| `IsPoseBlending(sm)` | フェード中、または層が 2 枚以上。描画側のアニメ間引き（URO）はこの間は間引かない |
| `IsSkinFading(sm)` | `fadeTotal > 0 && fadeElapsed < fadeTotal` |

`SamePoseInputs` は IK（本数、骨盤、各鎖の全欄）を先に比べ、次に層（本数、ルートモーション、各層の `clip` / `timeQ` / `weightQ` / `rootMotionY`）、層が無ければ旧経路（`clip`、`timeTicks`、フェード中ならフェード元と進み）を比べる。
終わったフェードの残骸（`fromClip` など）や、使っていない層の中身の違いでは割れない。
★ポーズの入力を足したら、`SampleSkinnedLocals` と `SamePoseInputs` を一緒に直す（ヘッダの ★）。キー側が古いまま残ると別のポーズを使い回す（ADR-027 決定 4）。

## 7. 前提と落とし穴

- **コントローラは `SkinningSystem` より前に走ること。** 後に走ると claim が 1 Tick ずれ、旧経路の時計が 1 Tick 進む（ヘッダの ★）。`TickRunner` は `controllerSystem.Update` → `skinningSystem.Update` の順。
- **`poseLayerCount = 0` の旧経路は 1 命令も変えない。** 既存シーンのリプレイとゴールデンを保つため。
- **描画・ラグドール・部位追従は同じ関数を通す。** どれか 1 つだけ混ぜ方を知らないと、切り替えの瞬間に骨に付けた部位やラグドールだけが飛ぶ（ADR-027 背景）。
- **ステートの長さがモデルの読み込みに依存する。** モデルを読まない構成ではステートの時刻が進まない（ADR-027 決定 5）。
- **`SkinnedMeshComponent` は NoHash。** 書いた値はハッシュに入らない。ポーズが LocalTransform に出るのは、部位追従を通したときだけ。
- 却下案: ブレンド済みのポーズ（行列）を状態として持つ案。状態が大きく、スナップショットとハッシュの対象が `float` の塊になる（ADR-027 決定 1）。

## 8. テスト

`SkeletonSelfTest.cpp` の `RunSkeletonSelfTest`。

| ブロック | 固定する性質 |
|---|---|
| (1) | ジョイント名の保持と `FindJointByName` |
| (2) | `ComputeJointGlobal` の再評価がビット一致（隠れ状態、初期化漏れの検出） |
| (3) | パレットとの合成一致（評価が 2 経路に割れていない） |
| (4) | 構成間チェックサム（Debug / Release で同一のコード埋め込み期待値） |
| (5)〜(7) | 部位ワールド = `jointGlobal * entityWorld` の規約（FBX と glTF の両ローダ）、既知ポーズ（skinned_beam）、人型を正しく立たせるか |
| (8)〜(9) | クロスフェードの評価、`SkinningSystem` の再生規則（ループ、一度きり、切り替え、フェードの進行） |
| (10) | ポーズプログラムの多層サンプラ。M89f の描画補間（alpha = 1 は補間なしとビット一致） |
| (M89b) | 生成素材 `anim_test.glb` / `anim_test_zup.glb` |
| (M89p) | glTF の STEP / CUBICSPLINE の線形キー列への展開 |
| (M89l) / (M89m) / (M89q) | IK、足の接地、足首の傾き（[TwoBoneIk.md](TwoBoneIk.md) §8） |

## 9. 関連

- [README.md](README.md)
- [AnimatorController.md](AnimatorController.md)、[BlendTree.md](BlendTree.md)、[RootMotion.md](RootMotion.md)、[TwoBoneIk.md](TwoBoneIk.md)、[Parts.md](Parts.md)
- [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md)
- [Renderer/Mesh](../../Renderer/Mesh/README.md)（`SkinnedModel`、`Skeleton.cpp`）
