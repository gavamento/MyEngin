# Physics/Rigid — キャラクターコントローラ

| 項目 | 内容 |
|---|---|
| 対象ソース | [`PhysicsCharacters.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsCharacters.cpp)、`CharBody` と `SolveCharacters` の宣言は [`PhysicsSystemInternal.h`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsSystemInternal.h) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) §10.4、[ADR-034](../../../../../adr/ADR-034-character-contacts.md) |
| 確認したコミット | `2863e97` |

`CharacterControllerComponent`（M29b）のカプセルを、剛体ソルバが解き終えた最終姿勢を障害物にして押し出す。剛体ソルバ（`PhysicsSystem::Update`）の最後で `SolveCharacters` が呼ばれる。段差登り（M82d）、2D モード（M94i）、CC 同士の押し出し（M95）を含む。入口は [README.md](README.md)。

## 1. 方式: move-then-depenetrate

変位を一括適用してから、固定パスの押し出しで障害物から離す。スイープはしない。

```mermaid
flowchart TD
    A["CC (entity.index 昇順)"] --> B["変位を一括適用<br>水平 = moveInput·dt, 垂直 = 重力積分"]
    B --> C["押し出し x kCharPushPasses (4)<br>障害物 (bodies 順) -> CC 同士"]
    C --> D{"接地した"}
    D -->|"いいえ"| E["接地プローブ<br>skinWidth + 0.01 下げて探す"]
    D -->|"はい"| F["段差登り判定"]
    E --> F
    F --> G["ジャンプ -> 書き戻し"]
```

- 重力は **環境コンポーネントを見ず**、`kGravity`（−9.81）と `gravityScale` を直接使う（`vy = velocity.y + kGravity * gravityScale * dt`）。`useVerticalInput` が立っている Tick（ルートモーションの縦）は、重力積分の代わりに `verticalInput` を縦速度にする。
- 押し出しの法線は障害物 → CC。`applyPush` が位置を動かし、`ny >= cosSlope`（登れる斜面）なら接地、`vy < 0` なら 0 へ。`ny <= -cosSlope` は天井で `vy > 0` を 0 へ。壁・急斜面は押し出しだけ（滑り落ちは重力が担う）。
- スイープしないので、1 Tick で薄い壁を大きく越える速度（`v·dt > 壁厚`）では貫通しうる。60 Hz で `v = 30 m/s` でも 0.5 m/Tick、と関数コメントにある。
- 決定論: 固定パス数（収束早期終了なし）、障害物は `bodies` の `entity.index` 昇順、CC も `entity.index` 昇順。

`cosSlope` は `std::cos(slopeLimitDeg * π/180)` で CC ごと・Tick ごとに求める。`std::cos` は CRT 依存と `AeroSampling.h` が書いており、ソースの決定論契約（「scalar float のみ」）との整合は未確認（[決定論.md](決定論.md)）。

## 2. 定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kCharPushPasses` | 4 | 押し出しパス数 |
| `kStepSkin` | 0.002 | 段差探索用カプセルの半径の縮み。接地直後の 0 深度接触を重なりと誤判定しない |
| `kStepLandProbe` | 0.005 | 着地面の法線を測るための押し込み量 |
| `kStepHeightTol` | 0.005 | 段差上面が `stepOffset` ちょうどのときの浮動小数点誤差の余裕 |
| `kStepMinRise` | 0.02 | これ以下の凹凸は通常の押し出しに任せる |
| `kStepAdvanceTries` | 5 | 遮られた歩幅を超えて前へ出す試行回数（半径の 1/4 刻み） |
| `kStepBisectIters` | 12 | 着地高さの二分探索回数（固定） |
| `kCharSweepTol` | 1e-4 | CC 押し出しの掃引で「新たに食い込んでいない」とみなす余裕 |
| `kCharSweepScanSteps` / `kCharSweepMaxSteps` | 8 / 64 | 掃引の走査区間数の下限・上限 |
| `kCharWallNormalX` | 0.9 | 2D: `|nx|` がこれを超えたら壁接触 |
| `kCharPushNormalX` | 0.5 | 2D: 剛体を押す接触とみなす `|nx|` の下限（床に立つだけでは押さない） |
| `kCharMaxPushTargets` | 8 | 2D: 1 Tick に押せる剛体の数（固定長 = 確保なし） |

## 3. 段差登り（`TryCharStepUp`）

前 Tick に接地していて、水平移動が半分未満しか進めなかった（`progress < 0.5 len`）ときだけ試す。`stepOffset` 0、ジャンプ Tick、遮られていない Tick は上の経路の結果をそのまま使う。

1. カプセルを `stepHeight` だけ持ち上げる。ここが天井に塞がれていれば失敗。
2. 前へ出す量 `adv = len + k·radius/4`（`k = 0..4`）を増やしながら試す。持ち上げた高さでも壁があれば打ち切る（これ以上出すと薄い壁を抜けるため）。
3. その位置の真下へ、二分探索（12 回）で着地高さ `hi` を探す。下端は足元 −0.01 に置く（床があれば必ず重なる）。
4. 少し押し込んだ姿勢（本来の半径、`hi − kStepLandProbe`）で重なる障害物のうち、最も上向きの法線を着地面とする。法線の `ny >= cosSlope` でなければ失敗。
5. 着地面の最近点の高さ `riseOfSurface = qy − feetY` が `(kStepMinRise, stepHeight + kStepHeightTol]` に入れば成功。

足を載せるのに必要なぶんだけ前へ出るので、低速でも 1 Tick で登れる。成功したら `grounded = true`、`vy = 0`、水平速度は歩行速度（`stepSpeedCap`）を上限に縮め、登りのための前進が `velocity` に載らないようにする（足音の歩幅やアニメーションが読むため）。

## 4. CC 同士の押し出し（M95）

`collideCharacters` の CC は、他の CC の **Tick 頭のカプセル**（`CharBody` の `px,py,pz`）とも押し出す。全 CC が同じ姿勢を見るので、走査順に依らない。

- `pushPriority` が相手より大きい CC が「押される側」で、押す側（`other.cc->pushPriority < c.cc->pushPriority`）の分は相手が動ける量 `room` を引いた残りだけ自分が戻る。
- 押し出し量は `CharPushAllowance` で障害物への掃引で切る。「障害物への深さが動かす前の深さ + `kCharSweepTol` を超えない最大の t」を、区間走査（`kCharSweepScanSteps`..`kCharSweepMaxSteps`）で最初の破れを見つけ、その区間を `kStepBisectIters` 回二分探索する。固定回数で早期 break なし。
- 相手が動けない分は押す側が引き受けて止まる（`moveInput` は変えない）。

## 5. 2D モード（`plane2D`、M94i）

`plane2D` でなければ、以下の変数は一度も読まれない（既存 CC の演算は増えない）。

- Z は Tick 開始時の値に固定し、押し出しの Z 成分も捨てる。`moveInput.z` は無視する。
- 一方通行（`CharPassesThroughOneWay`）: 床になれるのは静的・kinematic の `oneWay` 形状。`ignoreOneWay` または上昇中（`velocity.y > 0`）は全部すり抜ける。通り抜けない床でも、上向きでない法線（横・下からの接触）は捨てる。判定の基準は Tick 開始時のカプセル最下点 `startFeetY`。
- 移動床: 前 Tick の床（`groundVelocity`）が運ぶ変位を加え、書き戻す `velocity.x` は「床に対する速度」にする（歩行アニメ・足音が床の速度で歩き出さない）。
- 壁接触: `|nx| > 0.9` の法線で `wallLeft` / `wallRight` を立て、`wallContact` を −1 / 1 / 2（両側）/ 0 にする。
- 剛体を押す: `pushPower > 0`、相手が非 kinematic の plane2D 剛体、`|nx| > 0.5`、かつ進行方向（`nx * moveInput.x < 0`）のとき、`target->velocity.x += pushPower * moveInput.x`、`isSleeping = false`、`sleepTicks = 0`。次 Tick の物理で動く（眠っていれば起こす）。
- 報告: `groundEntity`（接地プローブと同じ姿勢で最も上向きの面を持つ形状）、`groundVelocity`、`ticksSinceGrounded`（上限 `kMaxTicksSinceGrounded`）。

## 6. 接触の報告（ADR-034）

`reportContacts` の CC が触れた相手を、`impulse = 0` の `SolidContact` として `outContacts` へ合流させる。

- `RecordCharContact`: key と法線の向きは `SolidContact` の規約（小 index が上位 32 bit、法線は大 index → 小 index）。接触点は相手形状上の CC 中心への最近点。
- `MergeCharContacts`: 記録を key 昇順に安定整列し、同じ key は最初の記録だけ残す。`outContacts` に既にある key（剛体ソルバ側）は剛体側を優先する。結果は key 昇順のまま。
- `reportContacts` の CC が 1 体も無ければ記録の経路に入らない（確保なし）。

これにより `CollisionSystem` が `OnCollisionEnter/Stay/Exit` を CC にも出せる（[衝突イベント.md](衝突イベント.md)）。

## 7. ADR-034 との関係

ADR-034 は、CC が運動量を交換せず「押し出しと通知だけ」と定める。実装も、3D では剛体を動かさない（関数コメントに「CC が剛体を押す応答は無し」とある）。一方、2D モードは `pushPower` による押し出し（速度加算）を持つ。ADR の中心主張の範囲外の機能だが、ADR の文面と実装の差として注意が要る。

## 8. 前提と落とし穴

- CC は環境の重力設定に従わない（`kGravity` 固定）。環境で重力を変えても CC には効かない（spec §10.4 に記載）。
- 押し出し順は `bodies` 順 → CC 同士。同じパス内で後の障害物が前の押し出しを打ち消すことがあるので、固定 4 パスで収束しきれない配置では貫通が残りうる。
- 障害物は剛体ソルバの最終姿勢。動的剛体に押し込まれた CC は、次 Tick にその姿勢から押し出す。
- `moveInput` は直接駆動で、加速度モデルはない（`velocity.x/z` は結果として書き戻される）。

## 9. テスト

`PhysicsSelfTest.cpp` の CC 節（段差登り・斜面を含む）、M94i（2D CC）、M95（CC–CC 押し出し、ルートモーション縦）。一覧は [テスト.md](テスト.md)。

## 10. 関連

- [衝突イベント.md](衝突イベント.md)、[PhysicsSystem.md](PhysicsSystem.md)、[スリープ.md](スリープ.md)、[接触生成.md](接触生成.md)
