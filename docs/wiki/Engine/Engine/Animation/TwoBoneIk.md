# Animation — 2 ボーン IK と足の接地

| 項目 | 内容 |
|---|---|
| 対象ソース | [`TwoBoneIkSystem.h`](../../../../../src/Engine/Engine/Animation/TwoBoneIkSystem.h) / [`TwoBoneIkSystem.cpp`](../../../../../src/Engine/Engine/Animation/TwoBoneIkSystem.cpp)、[`FootIkSystem.h`](../../../../../src/Engine/Engine/Animation/FootIkSystem.h) / [`FootIkSystem.cpp`](../../../../../src/Engine/Engine/Animation/FootIkSystem.cpp)。ソルバ本体は [`Skeleton.cpp`](../../../../../src/Engine/Renderer/Mesh/Skeleton.cpp) の `SolveTwoBoneIk` / `ShortestArc` / `OffsetJointGlobal` |
| 層 | Engine（ソルバは Renderer/Mesh） |
| 関連する仕様 | [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md) 決定 13、14、17、[engine_spec.md](../../../../../engine_spec.md) §12.2（M89l / M89m / M89q） |
| 確認したコミット | `2863e97` |

## 1. 役割

腕や脚の先端（手首・足首）を目標位置へ届かせる。2 本の骨（根 = 肩 / 腿、中間 = 肘 / 膝）を回して先端を合わせる解析 IK である。反復はしない。
処理は 2 段に分かれる。

1. **解決段**（`TwoBoneIkSystem` / `FootIkSystem`、Tick フェーズ 3.5）: コンポーネント `TwoBoneIKComponent` の目標を「メッシュのエンティティ空間」へ直し、`SkinnedMeshComponent` のポーズ入力 `poseIk` と `poseIkPelvis*` に書く。
2. **ソルバ**（`SolveTwoBoneIk`、`SampleSkinnedLocals` の最後）: `poseIk` を読み、局所行列を書き換える。描画、ラグドール、部位追従が同じ姿勢を使う。

`TwoBoneIKComponent` は hash 対象（目標は sim の入力）。`poseIk` は `SkinnedMeshComponent` の NoHash 領域に毎 Tick 書き直す（[SkinningAndPose.md](SkinningAndPose.md) §3）。

## 2. 全体図

```mermaid
flowchart TD
    C["TwoBoneIKComponent<br>(chains x4, pelvis, probe)"] --> T["TwoBoneIkSystem::Update"]
    T -->|"mode 1/2"| P["poseIk (mesh space)"]
    T --> F["FootIkSystem::Update<br>(mode 3)"]
    F -->|"ray / pelvis drop"| P
    F --> PV["poseIkPelvis*"]
    P --> S["SampleSkinnedLocals"]
    PV --> S
    S --> O["OffsetJointGlobal<br>(pelvis)"]
    O --> SV["SolveTwoBoneIk<br>(chain 0..n)"]
    SV --> R["render / ragdoll / PartFollow"]
```

## 3. 主要な型

### 3.1 `TwoBoneIKComponent`（`Components.h`）

| メンバー | 型 | 既定 | 意味 |
|---|---|---|---|
| `chains[4]` | `Chain` | | 鎖（`kMaxTwoBoneIkChains = 4`。両手・両足） |
| `pelvisJoint` | `char[64]` | 空 | 下げる骨盤のジョイント名。空 = 親の無い最初のジョイント（`FindRootJoint`） |
| `pelvisMaxDrop` | `float` | 0.3 | 骨盤を下げる上限（m、ワールド） |
| `groundProbe` | `float` | 0.5 | 足元の面の上下この距離（m）で地面を探す |
| `groundLayerMask` | `uint32_t` | `0xFFFFFFFF` | 地面として当てるコライダーのレイヤー |
| `footMaxTilt` | `float` | 1.0 | 足首を地面に揃える勾配の上限（水平 1 に対する高さ。1 = 45 度）。0 以下で揃えない |

`Chain`: `endJoint`（名前、64 バイト固定）、`mode`、`target`（EntityID）、`targetPosition`、`targetRotation`、`poleHint`、`weight`（0〜1）。`mode` は `twoboneikmode::kOff = 0`、`kPosition = 1`（位置だけ）、`kPositionRotation = 2`（先端の回転も合わせる）、`kGround = 3`（接地）。

目標の意味: `target` が有効なエンティティなら、そのエンティティのローカル座標の点 `targetPosition`（と回転 `targetRotation`）。無効（null や死んでいる）ならワールドの点。`poleHint` は IK 対象エンティティのローカル座標で、`(0,0,0)` は「今のポーズの曲げ面のまま」。

### 3.2 `SkinnedMeshComponent::PoseIkChain`（解決段の出力）

`endJoint`（ジョイント index）、`target[3]`、`rotation[4]`、`pole[3]`、`weight`、`useRotation`、`hasPole`。座標はすべてメッシュのエンティティ空間。`poseIkCount` は `[0, kMaxPoseIkChains = 4]`。

### 3.3 `TwoBoneIkGoal`（ソルバの入力、`Skeleton.h`）

`endJoint`、`target`（XMFLOAT3）、`useRotation`、`targetRotation`、`hasPole`、`pole`、`weight`。`PoseIkChain` からそのまま写す（`ApplyPoseIk`）。

## 4. 主要な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `LocalChainWorldMatrix(world, e)` | エンティティ → `LocalTransform` を子から根へ `S·R·T` で掛ける → ワールド行列。`WorldMatrix` は物理と `TransformSystem` の後に書かれる前 Tick の値なので、IK の目標の解決には使わない（ヘッダ） |
| `TwoBoneIkSystem::Update(world, resources)` | 全 `SkinnedMesh` → 3 段（§5）で `poseIk` を書き直す → `FootIkSystem::Update` を最後に呼ぶ |
| `ResolveGoal(world, chain, worldToMesh, out)` | 鎖 → `T(targetPosition)` の前に `R(targetRotation)`、目標エンティティがあれば `LocalChainWorldMatrix` を掛け、`worldToMesh` を掛けて `XMMatrixDecompose` → `out.target` / `out.rotation`。分解に失敗（拡大 0 の軸）したら回転は恒等、位置だけ使う |
| `FootIkSystem::Update(world, resources)` | `mode == kGround` の鎖を持つ `SkinnedMesh` → §7 → `poseIk` に追記、`poseIkPelvis*` を書く |
| `SolveTwoBoneIk(model, goal, locals)` | 局所行列 → §6 → 根・中間（と先端）の局所行列を置き換える |
| `ShortestArc(u, v)` | 2 ベクトル → 最短弧の四元数 |
| `OffsetJointGlobal(model, joint, offset, locals)` | ジョイントのグローバル位置を `offset`（メッシュ空間）だけずらし、局所へ戻す |

## 5. `TwoBoneIkSystem::Update` の 3 段

1. **直列: 収集。** `ForEachArchetype` で全 `SkinnedMesh` を `items`（`sm` ポインタ、`EntityID`、見つからなかった鎖のマスク）へ集める。アーキタイプの走査は World の内部状態（反復の深さ、クエリキャッシュ）を触るので並列段へ持ち込まない。
2. **並列: `jobs::System().ParallelRanges(items.size(), kIkGrain = 64, ...)`。** 書くのは自分の `SkinnedMesh.poseIk` だけで、読むのは `LocalTransform` の連鎖と不変データ。各項目は先に `poseIkCount = 0`、`poseIk[]` を既定値、骨盤を `-1` / `0` に戻す（スナップショットの生バイトを入力だけで決まる形にする）。次の場合は 0 本のまま次へ行く。
   - `TwoBoneIKComponent` が無い
   - `RagdollComponent::active`（骨は物理が決めるので、IK で動かすと剛体と骨がずれる）
   - モデルが未登録
   書く鎖は `mode` が `kOff` / `kGround` でなく `weight > 0` で、先端ジョイント名（`strnlen` で 64 バイトに制限）が見つかるもの。見つからなければ `missingJointMask` のビットを立てる。`hasPole` は `poleHint` のどれかが 0 でないとき真。
3. **直列: WARN。** `missingJointMask` を収集順に見て、`(entity.index << 8) | 鎖番号` が `warned_` に無い場合だけ 1 回 `MYE_LOG_WARN` する。並列段でログと表を触らないため。

並列段が書くのは各エンティティの自分のコンポーネントだけで、結果は順序に依らない。`kIkGrain = 64` は「1 体ぶんは行列の逆と鎖数本で軽い」ためのソースコメント上の理由。

## 6. アルゴリズム: `SolveTwoBoneIk`

名前: 解析的 2 ボーン IK（余弦定理を角度ではなく長さのまま解く）。計算量は鎖 1 本あたり定数（ジョイントのグローバル行列を親へたどる分だけ階層の深さに比例）。反復しないので、同じ入力から同じ出力になる。

記号: 根 `a`、中間 `b`、先端 `c`（`b = parent(c)`、`a = parent(b)`。親が無ければ何もしない）。`pa, pb, pc` はそのグローバル位置、`u = |pb - pa|`、`l = |pc - pb|`、`w = min(weight, 1)`、`kIkEpsilon = 1e-6`。

**早期終了（何もしない）**: `weight` が NaN または 0 以下、`locals.size() != joints.size()`、`c` が範囲外、親が 2 つ無い、`u < ε` または `l < ε`、目標との距離 `dist < ε`。

手順。

1. **目標を weight で寄せる。** `target' = lerp(pc, target, w)`。`toTarget = target' - pa`、`dist = |toTarget|`、`dir = toTarget / dist`。
2. **届く範囲に切る。** `reach = clamp(dist, |u - l|, u + l)`。伸び切り・縮み切りで止める。
3. **余弦定理を長さで解く。** 根から中間へのベクトルの、目標方向成分とそれに垂直な成分。

```text
along  = (u^2 - l^2 + reach^2) / (2 * reach)
across = sqrt(max(u^2 - along^2, 0))
```

   三角形（`u`、`l`、`reach`）で、中間から目標軸への垂線の足までの距離が `along`、垂線の長さが `across`。角度を経由しないので `acos` が要らない（ADR-027 の方針、決定 13 / 17 と同じく角度関数を sim へ持ち込まない）。
4. **曲げる向き `bend`。** 今の中間の側 `PerpendicularTo(pb - pa, dir)`（`dir` に垂直な成分を正規化）。`hasPole` なら `poleSide = PerpendicularTo(pole - pa, dir)` を作り、`bend = normalize(lerp(bend, poleSide, w))`。`bend` が零ベクトル（腕が伸び切っていて pole も無い）なら、`(0,1,0)` に垂直な軸、それも零なら `(1,0,0)` に垂直な軸を選ぶ。
5. **目標位置。**

```text
midGoal = pa + dir * along + bend * across
endGoal = pa + dir * reach
```

6. **根を回す。** `gaNew = RotateAboutOwnOrigin(ga, ShortestArc(pb - pa, midGoal - pa))`。`RotateAboutOwnOrigin` は行列に回転を後ろから掛けて平行移動の行を元の位置に戻す。局所行列は `gaNew * inverse(parentGlobal(a))`。
7. **中間を回す。** 根を回した後の `gbMoved = locals[b] * gaNew`、`gcMoved = locals[c] * gbMoved`。`gbNew = RotateAboutOwnOrigin(gbMoved, ShortestArc(gcMoved.pos - gbMoved.pos, endGoal - gbMoved.pos))`。局所行列は `gbNew * inverse(gaNew)`。
8. **先端の回転（`useRotation` のとき）。** `gcNew = locals[c] * gbNew` を `XMMatrixDecompose` し、回転を `slerp(rotation, normalize(targetRotation), w)` に置き換え、拡大と平行移動はそのまま `S·R·T` で組み直す。局所行列は `gcWanted * inverse(gbNew)`。分解に失敗したら回転は触らない。先端の位置は中間が運ぶので、先端の位置を別に書かない。

`weight` は 2 か所に効く。目標位置への寄せ（手順 1）と、pole への寄せ・先端回転の slerp。`weight = 0` はソルバが何もしないので、IK が外れたとき姿勢が連続になる。

### `ShortestArc(u, v)`

`u`、`v` を正規化（長さが `ε` 以下なら零ベクトル）し、`d = u・v`。

```text
d >= -0.999999:  q = normalize( (u x v, 1 + d) )
d <  -0.999999:  axis = u x (1,0,0)（|axis|^2 < ε なら u x (0,1,0)）を正規化、q = (axis, 0)
```

半角の公式 `(u×v, 1+u・v)` を正規化すると `u` から `v` への最短の回転になる。ほぼ逆向きのときは `1+d` が 0 に近づくので、`u` に垂直な任意軸で 180 度回す。`acos`、`atan2` を使わない。

### `OffsetJointGlobal`

`g = JointGlobalFromLocals(joint)`、`g.r[3] += offset`、`locals[joint] = g * inverse(parentGlobal)`。子孫は局所行列のまま追従するので、骨盤を下げると足まで付いてくる。

## 7. 足の接地（`FootIkSystem`）

`mode == kGround` かつ `weight > 0` の鎖が 1 本以上ある `SkinnedMesh` だけ（`TwoBoneIKComponent` を持つもの）。ラグドール作動中とモデル未登録は飛ばす。

1. **アニメだけのポーズ。** `SkinnedMeshComponent animOnly = *sm`（`poseIkCount = 0`、`poseIkPelvisJoint = -1`）で `SampleSkinnedLocals` し、他の鎖・骨盤を入れる前のアニメの足首位置を引く。
2. **地面を探す。** 鎖ごとに、足首のワールド位置 `ankle` から `origin = (ankle.x, baseY + probe, ankle.z)`（`baseY` はメッシュエンティティのワールド Y、`probe = max(groundProbe, 0)`）で真下へレイ `RaycastWorld(origin, (0,-1,0), 2 * probe, groundLayerMask, SkipOwnBody)`。`probe <= 0` または当たらなければその足はアニメのまま。`SkipOwnBody` は、メッシュの祖先（CharacterController のカプセル等）と子孫（骨に付いた部位）を地面にしない。
3. **足元の面から見た地面の高さ。** `ground = hit.y - baseY`。足の目標は `ankle + (0, ground, 0)`（アニメの高さを保ったまま地面の高さの差だけ動かす）。`lowest = min(lowest, ground)`（初期値 0）。
4. **足首の向き（`footMaxTilt > 0` のとき、M89q）。** `FootGroundUp` で地面の上向き `groundUp` を求め、アニメの足首回転 `animRotation`（`XMMatrixDecompose`）に傾きを掛ける。

```text
tilt     = ShortestArc(worldToMesh(0,1,0), worldToMesh(groundUp))
rotation = normalize( animRotation * tilt )
```

   ソルバは先端の回転を置き換えるので、アニメの回転に傾きを掛けて渡す。つま先の振りはアニメのまま残る。
5. **骨盤。** `drop = min(-lowest, max(pelvisMaxDrop, 0))`。`drop > 0` なら骨盤ジョイント（名前、または `FindRootJoint`）へ、ワールドの `(0, -drop, 0)` をメッシュ空間へ直した `poseIkPelvisOffset` を書く。ジョイントが見つからなければ WARN（`(index << 8) | 0xFF` で 1 回）。地面が低い足があるとき骨盤を下げて届かせる。足元の面より高い地面は骨盤に効かない（`lowest` の初期値が 0 のため）。
6. **鎖を追記。** 置けた足を、`poseIkCount < 4` の間 `poseIk` に追加する。`weight` と `poleHint` は鎖の値、`useRotation` は向きを揃えたときだけ 1。目標は `XMVector3TransformCoord(target, worldToMesh)`。

### `FootGroundUp`

入力: かかと（足首の真下）の当たり `heelHit`。`heelHit.normal.y <= kMinGroundUpY (1e-4)`（壁・裏面）なら揃えない（false）。

- 足首の最初の子ジョイント（index 最小。つま先）があり、そのワールド位置の水平距離の 2 乗 `fx^2 + fz^2` が `kMinToeReach^2`（`kMinToeReach = 1e-3` m）より大きく、つま先の真下にも当たれば、2 点から向きを作る。

```text
forward = (fx, toeHit.y - heelHit.y, fz)
side    = (fz, -(n.x*fz - n.z*fx)/n.y, -fx)
up      = forward x side
```

  前後の傾きは 2 点の高さの差、左右は足首の下の面の法線から。段の縁をまたぐ足は、足首の下の面ではなく 2 点を結ぶ向きに寝る。`up.y` は `fx^2 + fz^2` で必ず正。
- つま先が無い、当たらない、足首のほぼ真下なら、足首の下の面の法線 `n` だけ。
- 勾配の上限: `tiltSq = (up.x^2 + up.z^2) / up.y^2`。`tiltSq > maxTilt^2` なら `keep = maxTilt / sqrt(tiltSq)` を `up.x` / `up.z` に掛ける。角度で上限を持つと `tan` / `acos` が要るので、勾配で持つ（`Components.h` のコメント、ADR-027 決定 17）。

## 8. 前提と落とし穴

- **呼び出し順は固定。** `TwoBoneIkSystem::Update` が通常の鎖を書いてから `foot_.Update` を呼ぶ。接地の鎖は `poseIk` の後ろに追記されるので、通常の鎖の後に解かれる（ヘッダ）。`kMaxPoseIkChains = 4` を超える分は黙って捨てる。
- **骨盤が先。** `ApplyPoseIk` は骨盤のずらし → 鎖の順。下げた骨盤から脚を伸ばすため。
- **WorldMatrix を読まない。** 目標、IK 対象、メッシュすべて `LocalChainWorldMatrix`（この Tick の `LocalTransform` から組む）を使う。
- **IK がラグドールを避ける。** 作動中は 0 本。解除すると IK が戻る。
- **接地の物理依存。** レイキャストは物理ワールドの現在の状態（前 Tick の剛体位置を含みうる）を読む。物理（フェーズ 3.6）はこの段の後なので、足場が動くときは 1 Tick 遅れた地面を見る可能性がある（未確認。コード上は物理の更新より前に呼ばれていることだけ確認した）。
- **角度関数を使わない。** `acos` / `atan2` を避ける設計（ADR-027 決定 12 / 17）。`ShortestArc` も半角の公式。ただし `XMQuaternionSlerp` / `XMMatrixDecompose`（DirectXMath の内部で三角関数を使いうる）は使っている。
- **ジョイント名の解決は線形探索**（`FindJointByName`）。Tick ごとに鎖数本ぶん走る。
- **IK 対象のモデルに 3 つ以上のジョイントが必要。** 先端に親が 2 つ無い場合は何もしない（黙って）。

## 9. テスト

`SkeletonSelfTest.cpp` の `RunSkeletonSelfTest`（[README.md](README.md) §9）。

| ブロック | 固定する性質 |
|---|---|
| (M89l) ソルバ | 届く目標にぴったり当たり根は動かず骨の長さが保たれる／届かない目標は目標方向へ伸び切る／pole の側へ膝が曲がる／pole 無しは今の曲げ面と側を保つ／weight 0 でビット同一／weight 0.5 で先端が半分寄る／mode 2 は先端の回転も合わせ子（つま先）が追従／親と祖父が無い先端は無視 |
| (M89l) 解決段 | 目標エンティティのワールド位置をメッシュの空間へ直してポーズが届く／未知のジョイントや weight 0 の鎖は書かれない／ラグドール作動中は IK が 0 本 |
| (M89m) | 平地で足も骨盤も動かない／段差で足ごとに着地し骨盤は低い方の段だけ下がる／骨盤の下げは `pelvisMaxDrop` で切れ脚は届く所まで伸びる／自分の体（メッシュの子）のコライダーは地面にしない／範囲内に地面が無い足はアニメのままで骨盤も下げない |
| (M89q) | 平地で足首がアニメの回転を保つ／足に沿った斜面で踵とつま先のレイから足裏が前後に傾く／つま先が無ければ足首の下の法線／傾きは `footMaxTilt` で切れる／0 なら揃えない／足に直交する斜面で足裏が横に傾く／つま先の下に地面が無ければ足首の下の法線へ戻る／段の縁では踵とつま先の高さの差で傾く |

## 10. 関連

- [README.md](README.md)、[SkinningAndPose.md](SkinningAndPose.md)（`ApplyPoseIk`）、[Parts.md](Parts.md)（IK 後の姿勢に追従）
- [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md) 決定 13、14、17
- [Physics/Rigid](../Physics/Rigid/README.md)（`RaycastWorld`、ラグドール）
