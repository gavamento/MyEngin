# Animation — ルートモーション（移動・ヨー・縦）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AnimatorController.cpp`](../../../../../src/Engine/Engine/Animation/AnimatorController.cpp) の `RootMotionDelta`、`RootLayerDelta`、`RepeatCycle`、`ApplyRootMotion`、`ApplyRootYaw`、`ComposeChain`、`WorldUpInEntitySpace`。ポーズ側は [`SkinningSystem.cpp`](../../../../../src/Engine/Engine/Animation/SkinningSystem.cpp) の `StripRootMotion`。ジョイント側は [`Skeleton.cpp`](../../../../../src/Engine/Renderer/Mesh/Skeleton.cpp) の `SampleJointTranslation`、`SampleJointYaw`、`FindRootJoint` |
| 層 | Engine（`Skeleton.cpp` は Renderer） |
| 関連する仕様 | [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md) 決定 11、12、[engine_spec.md](../../../../../engine_spec.md) §12.2（M89j / M89k）、§10.14 E（縦のルートモーション） |
| 確認したコミット | `2863e97` |

## 1. 役割

骨クリップのルートジョイントの動きを、エンティティの移動と回転に変える。同時に、その動きをポーズから抜いて、体が二重に動かないようにする。

- **sim 側（Animator）。** 毎 Tick、ポーズプログラムと同じ層・時計・重みで、ルートジョイントのこの Tick の移動とヨー（上まわりのひねり）を測り、`AnimatorControllerComponent::rootMotionVelocity` と `rootMotionDeltaRotation` に書く。`applyRootMotion` なら、エンティティも動かす。
- **ポーズ側（Skinning）。** 駆動する各メッシュのプログラムに `poseRootJoint`、`poseRootUp`、`poseRootYaw` を書く。`SampleSkinnedLocals` が `StripRootMotion` で、同じ量をポーズから抜く。

測るジョイントは、主 `SkinnedMeshComponent` のモデルで「親を持たない最初のジョイント」（`FindRootJoint`）。名前の指定は持たない。
FBX は非ジョイントの祖先もジョイントに含める（M48a）ので、動かない祖先が選ばれて速度が 0 になる既知の制約がある（ADR-027 決定 11）。

## 2. 全体図

```mermaid
flowchart TD
    S["SkeletalSource の列<br>(ポーズと同じ層・時計・重み)"] --> R["RootMotionDelta"]
    R --> L["RootLayerDelta<br>層ごとの移動とヨー"]
    L --> J["SampleJointTranslation<br>SampleJointYaw"]
    R --> V["rootMotionVelocity<br>rootMotionDeltaRotation"]
    V --> A{"applyRootMotion?"}
    A -->|"真"| M["ApplyRootMotion<br>ApplyRootYaw"]
    A -->|"真"| P["poseRootJoint, poseRootUp,<br>poseRootYaw を各メッシュへ"]
    P --> K["StripRootMotion<br>(SampleSkinnedLocals の中)"]
```

## 3. 測る: `RootMotionDelta`

入力は主メッシュのモデル、ルートジョイント、`up`（ルートの親空間での上）、`followYaw`、`SkeletalSource` の列。出力は、ルートの親空間での移動 `out[3]`、ヨー `outYaw`、縦の有無 `outHasUp`、縦の量 `outUpDelta`。

層ごとに、次の手順を行う。`weightQ <= 0`、クリップが引けない、長さ 0 の層は飛ばす。

1. 単一クリップなら `prevTime * 256` から `time * 256`（1/256 Tick）まで。ブレンドの子なら `BlendPhaseToTimeQ` で位相から時刻にした区間。
2. ループの折り返し回数 `wraps` を求める。
   - 単一クリップ: `FloorDiv(prevTime + timeStep, ticks)`
   - ブレンドの子: `FloorDiv(prevPhase + phaseStep, 2^32)`
   - 非ループは常に 0（端に張り付くので折り返さない）。`FloorDiv` は負の無限大方向への丸めで、逆再生の折り返しを数える。
3. `RootLayerDelta` で、その層の移動とヨーを求める。
4. 重み `w = weightQ / 65536` で移動を混ぜる: `out += w * m.delta`。
5. 縦: `src.rootMotionY != 0` の層は、`outUpDelta += w * dot(m.delta, up)`。サンプル区間が空でない層が 1 つでもあれば `outHasUp = true`（非ループの終端に張り付いた層は駆動していないと見なす）。
6. ヨー: `(c, s)` を `c >= 0` の向きに揃えて（`sign` を掛けて）`w` で足す。同じ回転の `(c, s)` と `(-c, -s)` を混ぜると打ち消し合うため。

最後に、ヨーは `yawS != 0` のときだけ `(yawC, yawS) / sqrt(yawC^2 + yawS^2)` に正規化する（nlerp）。`yawS == 0` なら恒等 `(1, 0)`。

### 3.1 `RootLayerDelta`

```text
a = SampleJointTranslation(start),  b = SampleJointTranslation(end)
za = Yaw(start),  zb = Yaw(end)
wraps == 0:  d = b - a,   cycles = 1
wraps != 0:
    head = T(0),  tail = T(クリップの長さ),  C = tail - head,  cycleYaw = Yaw(tail)
    cycleYaw.s == 0:   d = (b - a) + wraps * C             （向きが変わらない周）
    それ以外:           d = Σ_{k<n} z^k·C + z^n·(b - head) - (a - head)    （z = cycleYaw, n = wraps）
                        n < 0 のとき Σ は -z^n · Σ_{k<|n|} z^k·C
m.yaw = cycles * zb * conj(za)
followYaw のとき:  m.delta = RotateByYaw(conj(za), d)
```

`Yaw` は半角の `(cos(θ/2), sin(θ/2))`（`c`、`s`）。同じ軸まわりの回転なので、積は複素数の積で可換になる（`YawMul`: `(a.c*b.c - a.s*b.s, a.c*b.s + a.s*b.c)`、`YawConj`: `(c, -s)`）。
`SampleJointYaw` は、`R(t)·R(0)⁻¹`（クリップの先頭からの回転の変化）のうち `up` まわりのひねり（swing-twist の twist）を、`sqrt` と四則だけで求める。回らなければ `(1, 0)` ちょうどになる。

`wraps` の和は `RepeatCycle` が倍々で求める。`S(a+b) = S(a) + z^a · S(b)` を使い、`n` の下位ビットから 2 進法で和 `sum` とべき `power` を更新する。1 Tick で何周しても反復は高々 64 回。
ADR-027 決定 12 は、`followYaw` のときクリップの座標での移動を「区間の頭までに回ったぶん」戻して、今のエンティティの向きで表すと説明している。エンティティの向きは「周の頭の向き · Z(t)」なので、1 周の中のワールドの通り道がクリップのルートの通り道に一致し、曲がりながら歩くクリップで移動が二重に回らない。
`followYaw` でないとき（Nav が向きを握っている、`applyRootMotion` が切れている）は、ポーズがひねりを残すので、移動もクリップの座標のまま出す。

ADR-027 決定 11、12 が却下した案は次のとおり。

- 前 Tick のポーズからの差分で測る案。前 Tick のポーズに依存する処理は入れない原則に反し、スナップショットから戻した直後に 1 Tick 狂う。
- 抜く基準をバインドポーズにする案。先頭でルートがずれているクリップ（攻撃の踏み込みなど）が入った瞬間に飛ぶ。
- 角度（ラジアン）で持って重みで混ぜる案。角度にするには `atan2` が要り、CRT の超越関数は CPU の機能で経路が変わりうる。
- ブレンド後の回転（slerp の連鎖）からひねりを取る案。sim 側は層ごとに測っているので、ポーズ側も層ごとに混ぜてそろえる。

## 4. ワールドへ: `Update` の手順 8

`sourceCount > 0` かつ主モデルのルートジョイントがあるときだけ測る。

1. `mainEntity` = 駆動するメッシュのうち entity index 最小のもの。`WorldUpInEntitySpace(world, mainEntity, up)` で `up` を求める。
2. `RootMotionDelta` で `deltaLocal`、`yawLocal`、`hasUp`、`upDelta` を得る。
3. `ComposeChain(world, mainEntity)` で、そのメッシュの `LocalTransform` の連鎖の回転 `q` と拡大 `s` を合成する。拡大は軸ごとの積で、回転との順序を無視する（物理の `ComposeParentFrame` と同じ近似。シアーは扱わない）。
4. `deltaWorld = RotateByQuat(q, deltaLocal * s)`、`deltaWorld[1] = 0`（水平だけ）。
5. `hasUp` なら、`up * upDelta * s` を同じ連鎖で回した `y` を `deltaWorld[1]` に入れ、`verticalDriven = true`。
6. `yawWorld = yawLocal`。拡大の積 `s.x * s.y * s.z` が負（鏡映）なら `yawWorld.s` の符号を反転する。
7. `rootMotionVelocity = deltaWorld * 60`（m/s。`kTicksPerSecond = 60`）、`rootMotionDeltaRotation = (0, yawWorld.s, 0, yawWorld.c)` を毎 Tick 書く。`applyRootMotion` に関わらず書く（スクリプトが自分で動かすときに読める）。骨を駆動しない Tick は 0 / 恒等。
8. `applyRootMotion` なら `ApplyRootMotion(world, e, deltaWorld, velocity, verticalDriven)`、`RootYawFollows` が真なら `ApplyRootYaw`。

`WorldMatrix` は前 Tick の値なので、ここでは使わない。連鎖の回転から求める（回転の共役で逆行列を使わない）。
`WorldUpInEntitySpace` は、ワールドの上 `(0, 1, 0)` を連鎖の回転の共役で回して正規化する。Z-up の glTF では、非ジョイントの祖先（Z_UP ノード）がエンティティ側に載るので、ここで初めて上が分かる。

### 4.1 適用先 `ApplyRootMotion`

適用先は、最初に当たった 1 つだけ。

```mermaid
flowchart TD
    A["NavMeshAgent<br>updatePosition が真"] -->|"はい"| X["何もしない<br>Nav が moveInput を書く"]
    A -->|"いいえ"| B["Rigidbody がある"]
    B -->|"非 kinematic"| C["velocity.x, z を書く<br>縦は verticalDriven のとき<br>useVerticalInput"]
    B -->|"kinematic"| E["LocalTransform.position"]
    B -->|"Rigidbody なし"| D["CharacterController<br>がある"]
    D -->|"はい"| F["moveInput.x, z<br>縦は useVerticalInput"]
    D -->|"いいえ"| E
```

- `LocalTransform` へ書くときは、親があればワールドの移動を親空間へ戻す（連鎖の回転の共役で回し、拡大で割る。拡大 0 の軸は動かさない）。
- kinematic の `Rigidbody` は物理が積分しないので、Transform へ書く。`CharacterController` も `Rigidbody` が居ると無効なので同じ。
- 縦（`verticalDriven`）は `CharacterControllerComponent::useVerticalInput` / `verticalInput`、`RigidbodyComponent::useVerticalInput` / `verticalInput` に入れる。物理がその Tick の重力積分の代わりに使い、使ったら `false` に戻る。`Rigidbody` は `isSleeping = false` にする。
- 適用中は骨を駆動しない Tick にも 0 を書く。`moveInput` は保持される値なので、書かない Tick があると最後の速度で滑り続けるため。
- 物理（フェーズ 3.6）より前に書くので、同じ Tick の物理が使う。

### 4.2 ヨー `ApplyRootYaw` と `RootYawFollows`

`RootYawFollows` は `applyRootMotion` が真で、`NavMeshAgent` が無いか `updateRotation` が偽のときだけ真。両方で回すと Nav の旋回と取り合うため。
`ApplyRootYaw` は、親があれば `WorldUpInEntitySpace` で求めた軸（親空間での上）で、`q' = q_yaw · q` として `LocalTransform::rotation` を回し、正規化する。親の拡大の積が負なら `s` を反転する。
`Rigidbody` も角速度ではなく回転を直接回す（角速度にするには `atan2` が要るため。ADR-027 決定 12）。

## 5. ポーズから抜く: `StripRootMotion`

`SampleAnimatedLocals` が、`poseRootJoint >= 0` のとき `ComputeJointLocalsLayered` の直後に呼ぶ。

```text
ratio_i = weight_i / Σ weight
d       = Σ ratio_i * (T_i(今の時刻) - T_i(0))             （層ごとの移動の、クリップ先頭からの量）
水平分   = d - dot(d, up) * up
local の平行移動の行 -= 水平分
rootMotionY の層だけ:  upStrip = Σ ratio_i * dot(T_i(今) - T_i(0), up) を、up 方向にも引く
poseRootYaw が真:       局所行列の回転にひねりの逆を右から掛け、平行移動の行は元に戻す
```

基準はバインドポーズではなく「クリップの先頭」なので、時刻 0 の姿勢は変わらず、1 周の間にルートが水平へずれていかない。縦の動き（上下の弾み）は残す。ただし `rootMotionY` の層だけは up 方向の移動も抜く。その分をコントローラが `rootMotionVelocity.y` で物理へ渡す。
描画補間の時刻でも同じ式で抜く。前進中に体が前後に震えないため。部位追従のポーズキャッシュのキー（`SamePoseInputs`）にも `poseRootJoint`、`poseRootYaw`、`poseRootUp` が入る。

`up` はメッシュごとに `WorldUpInEntitySpace` で求めて `poseRootUp` に書く。`poseRootJoint < 0` のときは `(0, 1, 0)` に戻す。

## 6. 前提と落とし穴

- **水平だけがエンティティへ渡る（既定）。** `deltaWorld[1]` は 0 で、重力と接地は物理と `CharacterController` の担当。縦を渡すのは `rootMotionY` のステートだけで、このとき重力は働かない。engine_spec.md §10.14 E は、y = 0 のクリップは浮くので、突進や後ろ跳びなど高さをクリップが決めるステートにだけ使い、歩きと待機には使わないと書く。
- **`rootMotionY` の最初の Tick は 1 Tick 遅れる。** 一方向プラットフォームの通過判定は前 Tick の `velocity.y` を見る（engine_spec.md §10.14 E）。
- **前進中の描画補間。** 描画補間の時刻でも抜くので、体が震えない（ADR-027 決定 12）。部位追従とラグドールは補間しない。
- **`applyRootMotion` を `false` に戻しても、最後に書いた `moveInput` と速度は残る**（`AnimatorControllerComponent` のコメントの ★）。
- **ヒットストップ中**は速度 0 を書き、縦は `rootMotionY` の層が残る間だけ高さを保つ（[AnimatorController.md](AnimatorController.md) §6）。
- **数値の経路。** sim 側のベクトルの回転は `RotateByQuat`（物理の `QuatRotate` と同じ式。DirectXMath の SIMD 経路を通さないとソースのコメントにある）で行い、ヨーは `acos` / `atan2` を使わず半角の `(cos, sin)` と `sqrt`・四則だけで扱う（ADR-027 決定 12。CRT の超越関数は CPU の機能で経路が変わりうるという理由）。

## 7. テスト

`AnimatorControllerSelfTest.cpp` の「(M89j) ルートモーション: 600 tick の移動量 / 折り返し / ポーズからの除去 / Z-up / 適用先」と「M95: ルートモーションの縦」が対応する。ポーズ側の基礎は `SkeletonSelfTest.cpp`。一覧は [README.md](README.md) §9。

## 8. 関連

- [AnimatorController.md](AnimatorController.md)、[BlendTree.md](BlendTree.md)
- [SkinningAndPose.md](SkinningAndPose.md)
- [Physics/Rigid](../Physics/Rigid/README.md)（`CharacterController` と `Rigidbody` の縦入力の消費側）
- [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md) 決定 11、12
