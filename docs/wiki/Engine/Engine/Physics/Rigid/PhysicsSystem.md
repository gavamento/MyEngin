# Physics/Rigid — `PhysicsSystem::Update`

| 項目 | 内容 |
|---|---|
| 対象ソース | [`PhysicsSystem.h`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsSystem.h)、[`PhysicsSystem.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsSystem.cpp)、[`PhysicsSystemInternal.h`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsSystemInternal.h) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) §10.4、§11.2 |
| 確認したコミット | `2863e97` |

`Update` は約 3,700 行の 1 関数で、収集から書き戻しまでを通す。段ごとの詳細は各ページに分けてある。このページは全体の順序と、作業用の `Body` を扱う。入口は [README.md](README.md)。

## 1. 公開インターフェース

| 名前 | 内容 |
|---|---|
| `PhysicsSystem::Update(World&, float dt, std::vector<SolidContact>* outContacts, XpbdBackend* xpbd, std::vector<ShapeImpulse>* outShapeImpulses)` | 1 Tick 分の剛体物理。`dt` は固定 Tick（1/60 秒）。`outContacts` が非 null なら `clear` して接触ペアを `key` 昇順で書く（両方不動のペアは、眠っているペアを除いて出ない）。`outShapeImpulses` が非 null のときだけ形状単位の法線インパルスを作る |
| `AddStaticShapeSource` / `RemoveStaticShapeSource` | 静的形状の供給口の登録。同じ供給口の二重登録は無視。登録順が `Collect` の呼び出し順 |
| `sDisableBroadphaseForTest` | `static inline bool`。`true` でブロードフェーズを総当たりに切り替える（テストが結果のビット同一を確かめる） |
| `ComposeEntityWorldPose` / `ComposeEntityWorldScale` | 親チェーンを `LocalTransform` から合成したワールド姿勢・スケール。剛体収集と同じ式を通る公開口 |

`SolidContact` は `key = (小 index << 32) | 大 index`、`nx/ny/nz` は大 index 側から小 index 側への法線、`px/py/pz` は代表接触点（マニフォールド最大 4 点の重心）、`impulse` はその Tick にこのペアへ入った法線インパルスの合計 [N·s]。

`SolidContact::impulse` は最終反復だけではなく、全反復・全サブステップの総和である。静止した質量 `m` を支える接触では `m * g * dt` になる。最終反復だけにすると、静止接触は 1 回目の反復でほぼ解決するため、ほぼ 0 になる。

`ShapeImpulse` は複合コライダーの子形状ごとの法線インパルス（`entity` は `entity.index` 昇順で出力）。1 回の接触で両側の形状に同じ量が入る。

## 2. 全体の流れ

```mermaid
flowchart TD
    S0["0 波の時計を進める / XPBD Sync"] --> S1["1 収集<br>動的 → 静的 → 供給口 → CC"]
    S1 --> S2["2 stable_sort<br>entity.index 昇順"]
    S2 --> S3["3 Effector2D 収集<br>複合・凸包の質量特性"]
    S3 --> S4["4 env 解決 / 関節・車輪の配線"]
    S4 --> S5["5 サブステップ × substeps"]
    S5 --> S6["6 車輪出力 / 破断判定"]
    S6 --> S7["7 入眠判定"]
    S7 --> S8["8 書き戻し"]
    S8 --> S9["9 SolveCharacters"]
```

サブステップ内（5）の順序は次のとおり。各段は後続ページで詳しく扱う。

```mermaid
flowchart TD
    A["速度積分<br>重力・減衰"] --> B["XPBD Predict"]
    B --> C["pose と慣性の確定"]
    C --> D["外力<br>ConstantForce・空力・翼・浮力・Effector2D"]
    D --> E["ジャイロ項"]
    E --> F["SpringJoint"]
    F --> G["車輪サスペンション"]
    G --> H["ブロードフェーズ → フィルタ → 起床"]
    H --> I["関節ブロック組み<br>接触制約の生成"]
    I --> J["速度反復 x 8<br>関節 → 接触"]
    J --> K["位置補正 x 8<br>関節 → 接触"]
    K --> L["XPBD Solve"]
    L --> M["CCD 掃引"]
    M --> N["接触出力の合流"]
    N --> O["位置・姿勢積分"]
```

| 段 | 詳細 |
|---|---|
| 速度積分、外力、ジャイロ、`SpringJoint`、車輪 | [外力.md](外力.md)、[質量と慣性.md](質量と慣性.md) |
| ブロードフェーズ、フィルタ、起床 | [ブロードフェーズ.md](ブロードフェーズ.md)、[スリープ.md](スリープ.md) |
| 接触制約、速度反復、位置補正 | [接触ソルバ.md](接触ソルバ.md) |
| 関節 | [ジョイント.md](ジョイント.md) |
| CCD | [CCD.md](CCD.md) |

## 3. 定数

`PhysicsSystem.cpp` の無名名前空間と `PhysicsSystemInternal.h` の定数。

| 定数 | 値 | 意味 |
|---|---|---|
| `kSolverIterations` | 8 | 速度ソルバの反復数（1 サブステップあたり） |
| `kPositionIterations` | 8 | 位置補正のパス数。4 では 10 段スタックが床を抜けた（実測） |
| `kMaxSubsteps` | 16 | `PhysicsEnvironment.substeps` のクランプ上限。下限は 1 |
| `kGyroIterations` | 3 | ジャイロ項の Newton 反復数 |
| `kPenetrationSlop` | 0.0005 m | 位置補正で許す貫通量 |
| `kRestitutionVelThreshold` | 0.3 m/s | これ未満の接近速度は反発 0。サブステップに合わせて `h/dt` 倍する |
| `kBroadphaseMargin` | 0.1 m | ブロードフェーズ AABB の膨張量 |
| `kExplicitMaxDeltaV` | 100 m/s | 陽的な項の 1 サブステップあたり Δv 上限 |
| `kExplicitMaxDeltaOmega` | 100 rad/s | 面サンプリング空力のトルク側の上限 |
| `kCcdMotionRatio` | 0.5 | CCD の起動しきい値（外接球半径に対する移動量の比） |
| `kCcdAdvanceSteps` | 32 | CCD の保守的前進の固定反復数 |
| `kCcdTouchEps` | 1e-4 m | 保守的前進の停止距離 |
| `kCcdSkin` | 0.001 m | TOI で止めるときに残す隙間 |
| `kJointRowUnbounded` | 1e30 | 等式行のクランプ幅（∞を使わない） |
| `kXpbdAttachWakeSlop` | 0.005 m | XPBD の末尾アタッチが眠った剛体を起こすしきい値 |
| `kStaticRegionMargin` | 2.0 m | 供給口へ渡す「動かす物体が届く範囲」の余裕 |
| `kTireSlipRefSpeed` | 2.0 m/s | スリップ角計算で前進速度に噛ませる下限 |
| `kGravity` | -9.81 m/s² | `PhysicsEnvironment` が無いときの重力（-Y） |
| `kOneWaySlop` | 0.05 m | 一方通行の床で「上にいる」とみなす天面からのめり込み量 |
| `kOneWayLandingSpeed` | 0.5 m/s | これより速く降下している物は一方通行の床へ着地中とみなす |

## 4. 作業用 `Body`

`Body`（`PhysicsSystemInternal.h`）は、収集で作って Tick の終わりまで使う作業用の剛体である。動的剛体も静的コライダーも同じ型で、静的は `rb == nullptr`。

### 4.1 メンバー

| 名前 | 型 | 意味 |
|---|---|---|
| `entity` | `EntityID` | 持ち主 |
| `lt` | `LocalTransform*` | 書き戻し先 |
| `rb` | `RigidbodyComponent*` | `nullptr` なら静的コライダー |
| `col` | `const ColliderComponent*` | ソリッド形状。動的ボディにしか入らない |
| `shapeCol` | `const ColliderComponent*` | 質量・面積の導出に使う形状。トリガーも含む。動的剛体の mesh は除外済み |
| `solid` | `bool` | 衝突解決に参加するか（`isTrigger == 0`） |
| `freezeRot` | `bool` | 回転積分・角応答をしない（静的 / kinematic / `freezeRotation`） |
| `pose` | `ShapePose` | 形状と作業用ワールド位置。ソルバが `pose.px/py/pz` を更新する。**質量中心ではなく形状原点** |
| `colliderOffset` | `XMFLOAT3` | 剛体原点と形状中心の差（`col.center` がある球・箱・カプセル用） |
| `scale` | `XMFLOAT3` | ワールドスケール（pose 再構築用） |
| `qx, qy, qz, qw` | `float` | 作業用姿勢（ワールド） |
| `vx, vy, vz` / `wx, wy, wz` | `float` | 作業用の速度 [m/s] と角速度 [rad/s]（ワールド） |
| `invMass` | `float` | 0 なら不動（静的 / kinematic / 睡眠） |
| `invI[3][3]` | `float` | ワールド逆慣性テンソル。`freezeRot` は零行列 |
| `Ilx, Ily, Ilz` | `float` | 主軸ローカルの対角慣性（ジャイロ項用）。`freezeRot` / kinematic は 0 |
| `hasCom`, `comL*`, `com*` | `bool`, `float` | 質量中心。`comL*` はローカル、`com*` は形状原点からのワールドオフセット。`hasCom` が `false` のあいだ `com*` は必ず `+0.0f` |
| `gyro` | `bool` | ジャイロ項を使うか |
| `sleeping`, `awakeInvMass`, `awakeFreezeRot` | `bool`, `float`, `bool` | 睡眠中は `invMass` と `freezeRot` を「不動」へ倒し、起こすときの戻り値を `awake*` に控える |
| `ccdClamped`, `ccdDx, ccdDy, ccdDz` | `bool`, `float` | CCD が差し替えた「このサブステップの移動量」（係数ではなく移動量そのもの） |
| `restitution`, `friction`, `frictionS`, `roll`, `adhesion` | `float` | 材料から解決した値 |
| `ownShape`, `subFirst`, `subCount` | `bool`, `int32_t` | 自分の形状を持つか、複合の子形状の範囲。`subCount == 0` が非複合 |
| `fullInertia`, `invILocal[3][3]` | `bool`, `float` | 慣性を 3x3 フルで持つか（複合と凸包）。ローカルの I⁻¹ |
| `kinematic` | `bool` | `rb->isKinematic` または休止中のラグドール部位 |
| `plane2D`, `kinDrive`, `z0` | `bool`, `bool`, `float` | 2D 平面拘束。`kinDrive` は plane2D の kinematic で `velocity` により積分する。`z0` は Tick 開始時のワールド z |
| `skipGravityY` | `bool` | `useVerticalInput` の Tick（ルートモーションの縦速度を使うので重力の y を足さない） |
| `oneWay`, `startMinY`, `startVy`, `startPy` | `bool`, `float` | 一方通行コライダーと Tick 開始時の最下点・y 速度・y 位置 |
| `surface`, `surfaceVel[3]` | `bool`, `float` | `Effector2D(Surface)` の面と目標接線速度 |
| `effectorHold` | `bool` | 有効な `Effector2D` の領域に重なる plane2D 剛体。眠らせない |
| `layer`, `mask` | `int32_t`, `uint32_t` | 衝突レイヤーとマスク |
| `frame` | `WorldFrame` | 親チェーンの合成結果。`identity` なら書き戻しは直接代入 |

静的ボディは `col` を持たず（`col == nullptr`）、自分の形状を持つかどうかは `ownShape` が表す。これを `col` の有無で代用すると、静的コライダーが形状ゼロになって床が消える。

### 4.2 `WorldFrame` と親子階層

`ComposeParentFrame(world, e)` は、`e` の親から根まで `GetParent` で辿り、各親の `LocalTransform` を `f' = T_parent ∘ f` の形で合成する（位置は親の回転とスケールで変換し、回転は `QuatMul`、スケールは成分積）。結果は `WorldFrame` で、親が無ければ `identity = true`。シアーは無視する近似である。

`ApplyFrame(frame, local, ...)` が `frame ∘ local` のワールド位置・回転・スケールを返す。`identity` ならローカルをそのまま返す（従来経路とビット同一）。

親は運動学的フレームとして扱う。同じ Tick の親の積分結果は子へ伝播しない。書き戻しでは、収集時に固定した親フレームの逆変換でローカルへ戻す。

## 5. 収集

`Update` の最初に、次の順でエンティティを集める。いずれも `ForEachArchetype` で走査し、`IsEntityActive` が偽のものは除く。

1. 波の時計: `WaterWaveComponent::timeTicks` を全エンティティで 1 進める（時計を物理システムに持たない。スナップショットとハッシュに入る状態にするため）。
2. `xpbd->Sync(world)`: 剛体の存在ゲートより前に置く（布だけのシーンでも池は同期される）。
3. 動的: `RigidbodyComponent` + `LocalTransform`。次を行う。
   - `ragdoll::IsPartHeld` が真（休止中のラグドール部位）なら `kinematic` 扱い。速度は 0 に落として `rb` 側にも書く。`rb->isKinematic` は書き換えない。
   - 親フレームを合成し、ワールド姿勢・スケールを作る。
   - `useVerticalInput` なら `vy = rb->verticalInput`、`skipGravityY = true`。その場で `rb->useVerticalInput = false` に落とす（消費）。
   - `plane2D` なら `z0 = pose.pz`、`vz = 0`、`wx = wy = 0`。姿勢は Z 回転だけへ正規化。
   - コライダーが mesh（動的のとき）か `kEdge2D` なら無視（`kEdge2D` は 1 回だけ WARN）。
   - `ResolveBodyMass` で質量を決め、`invMass = kinematic ? 0 : 1/mass`。睡眠中（`rb->isSleeping` かつ非 kinematic）なら `invMass = 0`、`freezeRot = true` で「不動」として収集する。ブロードフェーズには残す。
4. 静的: `ColliderComponent` + `LocalTransform` で `RigidbodyComponent` を持たず、`isTrigger == 0` のもの。複合コライダーの子（最も近い `Rigidbody` 祖先が `compoundColliders` を立てている）は `CompoundShape` に回して静的ボディにしない。`kEdge2D` は線分ごとの薄い箱へ展開する。
5. 供給口: `staticSources_` の登録順に `CollectWithin`（範囲 `MotionRegions` を渡す）を呼び、返った形状を静的ボディにする。詳細は [ブロードフェーズ.md](ブロードフェーズ.md)。
6. `CharBody`: `CharacterControllerComponent` を持ち `Rigidbody` を持たないもの。`Rigidbody` が優先で、持つエンティティの CC は無効。

動的と静的を集め終えたら、`std::stable_sort` で `entity.index` 昇順に並べる。同じ持ち主の静的形状（辺の箱、供給口の形状）が複数並ぶので、安定ソートにする。`bodies` が空で `chars` も空、XPBD の池も無ければ、ここで `return` する。

## 6. 書き戻し

動的・非 kinematic のボディ（`invMass != 0`、または `kinDrive`）だけを書き戻す。

- ルート（`frame.identity`）: `lt->position` と `lt->rotation` へ直接代入。
- 親付き: `frame` の共役クォータニオンで `pose` を逆回転し、親スケールの逆数を掛けてローカル位置にする。回転は共役との積を正規化。
- `kinDrive` ならここで `continue`（kinematic の `velocity` は利用者の入力で、物理は書き換えない）。
- それ以外は `rb->velocity` と `rb->angularVelocity` へ書く。睡眠に入ったボディは `0.0f` が書かれる。

kinematic の剛体は何も書き戻さない（親付きの world→local 往復変換のドリフトも出ない）。

その後 `SolveCharacters(bodies, chars, dt, outContacts)` が、解き終えた最終 `pose` を障害物として CC を押し出す。詳細は [CharacterController.md](CharacterController.md)。

## 7. 接触出力の合流

`outContacts` が非 null のとき、サブステップごとに次を行う。

1. `constraints` を順に見て `SolidContact` を作る。`impulse = lambdaNc + Σ pts[k].lambdaN`。複合コライダーは同じボディペアに制約が並ぶので（同じ `key` は隣り合う）、1 件へ畳み、インパルスは足し、幾何は最も強く押した子形状を代表にする。
2. 眠っているペア（`sleepContacts`、最後のサブステップのみ）、CCD の接触（`ccdContacts`）を `MergeSubstepContacts` で合流させる。
3. サブステップの列を、Tick 全体の列 `*outContacts` へ `MergeSubstepContacts` で線形マージする。同じ `key` はインパルスを足し、幾何は後のサブステップを採る。

どちらも `key` 昇順なので、線形マージで昇順が保たれる。`CollisionSystem` の二分探索がこの昇順を前提にしている。

```cpp
// MergeSubstepContacts: 同じペアが複数のサブステップで出たとき
SolidContact c = sub[j];     // 幾何は後のサブステップを採る
c.impulse += acc[i].impulse; // インパルスは足す
```

`outShapeImpulses` も同様に `DedupeShapeImpulses`（同じエンティティを合算）と `MergeSubstepShapeImpulses`（`entity.index` 昇順の線形マージ）を通る。

## 8. 前提と落とし穴

- `Update` は `bodies` のインデックスを関節・接触・島でそのまま使う。**`bodies` の並びは `stable_sort` の後で固定**で、以降に `push_back` しない。
- `FindBodyIndex` は `entity.index` による二分探索で、`generation` も一致した対象だけを返す。
- 回転の中心は質量中心である。`hasCom` のときだけ「質量中心を前進 → 姿勢を積分 → 形状原点を逆算」の順にし、オフセット無しの経路と共通化しない（`pose.p + 0.0f` が `-0.0f` を `+0.0f` に化けさせる）。
- `IntegrateQuatNormalized` は、姿勢補正（`ApplyPoseRotation`）、位置積分、XPBD アタッチの先読みの 3 か所が共有する。式を変えるときはこの 1 本だけを変える（先読みは位置積分とビット一致の前提）。
- 計測: `profScope.emplace` で `phys.collect` / `phys.broad` / `phys.narrow` / `phys.solve` / `phys.writeback` を切り替える。車輪出力・破断・入眠・CC 解決は大まかな割り当てで、意味の厳密さより計測の安全性を優先している。
- `PhysicsEnvironment` が無く `Vehicle` がある場合、1 回だけ WARN を出す（`warnedVehicleWithoutEnvironment_`。ログだけで sim は変えない）。substeps 1 では車輪のばねが硬すぎ、柔らかい車になる。
- 履歴資料によると、`Update` 本体を切り出さないのは、収集 → ブロードフェーズ → 制約生成 → 反復 → 位置補正 → XPBD / CCD → 積分 → 書き戻しがローカル変数を共有していて、純粋なコード移動では分けられないため。

## 9. 関連

- [README.md](README.md)、[決定論.md](決定論.md)
- [docs/history/physics-replay.md](../../../../../history/physics-replay.md) の「翻訳単位の分割 (M93g)」
