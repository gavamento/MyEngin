# Physics/Rigid — 剛体物理

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Physics/Rigid/`](../../../../../../src/Engine/Engine/Physics/Rigid/)（24 ファイル、約 20,400 行。うち SelfTest が約 9,500 行） |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) §10.3（物理マテリアル）、§10.4（物理環境・空力・浮力・CCD・地形）、§11.2（規則 7・8）、[ADR-028](../../../../../adr/ADR-028-sim-parallelism.md)、[ADR-034](../../../../../adr/ADR-034-character-contacts.md)、[ADR-021](../../../../../adr/ADR-021-fracture-destruction.md) |
| 背景資料 | [docs/history/physics-replay.md](../../../../../history/physics-replay.md)（定数の由来と実測、採らなかった案） |
| 確認したコミット | `2863e97` |

## 1. 役割

このフォルダは、固定 60 Hz の Tick ごとに剛体を動かすソルバと、その周辺の純関数群を持つ。

- 受け持つもの: 剛体の収集、外力、ブロードフェーズ、接触の生成、速度ソルバと位置補正、関節、CCD、スリープ、`CharacterController` の押し出し、衝突イベントの差分、空間クエリ、物理マテリアルの解決。
- 受け持たないもの。
  - 形状ごとの資産（メッシュ、地形、凸包、2D 形状）の読み込みとキャッシュ: [Physics/Collider](../Collider/README.md)
  - 破壊（接着の破断、塊の分離）: [Physics/Fracture](../Fracture/README.md)
  - ラグドール: [Physics/Ragdoll](../Ragdoll/README.md)
  - ロープ・布など変形体の粒子ソルバ（XPBD）: [Physics/Xpbd](../Xpbd/README.md)。このフォルダの `PhysicsSystem::Update` は、XPBD 池の `Sync` / `Predict` / `Solve` を呼ぶ側である。
  - フォルダ全体の位置づけ: [Physics](../README.md)

`PhysicsSystem` はステートレスである。状態はすべて ECS のコンポーネント（`RigidbodyComponent`、`LocalTransform`、`JointComponent` など）にあり、`Update` は tick ごとに収集して解き、書き戻す。

## 2. 構成ファイル

ページの分け方は次のとおり。

| ページ | 内容 |
|---|---|
| [PhysicsSystem.md](PhysicsSystem.md) | `PhysicsSystem::Update` の全体、作業用 `Body`、収集、サブステップの段の順序、書き戻し |
| [ブロードフェーズ.md](ブロードフェーズ.md) | 1 軸 sort & sweep、AABB の膨張、フィルタ、静的形状の供給口 |
| [接触生成.md](接触生成.md) | `Shapes.cpp` の形状判定、SAT、マニフォールド、メッシュ・地形・凸包の扱い |
| [接触ソルバ.md](接触ソルバ.md) | 接触制約、中央法線・点毎 Jacobi・摩擦・転がり抵抗、位置補正、サブステップ |
| [ジョイント.md](ジョイント.md) | 拘束ブロック、型ごとの行、リミット、モータ、破断 |
| [CCD.md](CCD.md) | 連続衝突判定 |
| [スリープ.md](スリープ.md) | 入眠判定、島、起床 |
| [質量と慣性.md](質量と慣性.md) | 質量、慣性テンソル、質量中心、複合コライダー、凸包、ジャイロ項 |
| [外力.md](外力.md) | 重力、`ConstantForce`、空力、浮力、`SpringJoint`、`Effector2D`、車輪 |
| [物理マテリアル.md](物理マテリアル.md) | `PhysMat`、解決関数、結合則、サニタイズ |
| [CharacterController.md](CharacterController.md) | キャラクターの押し出し、段差登り、CC 同士の押し出し |
| [衝突イベント.md](衝突イベント.md) | `CollisionSystem` のトリガーとソリッド接触の差分配信 |
| [空間クエリ.md](空間クエリ.md) | レイ・Overlap・Cast、ABI の 1 発適用、デバッグ描画 |
| [決定論.md](決定論.md) | 走査順、並列化しない理由、ビット同一を守るための書き方 |
| [テスト.md](テスト.md) | `PhysicsSelfTest` と `PhysMatSelfTest` の節ごとの固定内容 |

ソースファイルの一覧（ソースへのリンクは [`Rigid/`](../../../../../../src/Engine/Engine/Physics/Rigid/) 以下）。

| ファイル | 行数 | 役割 | 詳細 |
|---|---|---|---|
| [`PhysicsSystem.h`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsSystem.h) | 204 | `PhysicsSystem`、`SolidContact`、`ShapeImpulse`、解決関数と空間クエリの宣言 | [PhysicsSystem.md](PhysicsSystem.md) |
| [`PhysicsSystem.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsSystem.cpp) | 4,872 | `PhysicsSystem::Update` 本体、拘束ブロック、CCD の掃引 | [PhysicsSystem.md](PhysicsSystem.md) ほか |
| [`PhysicsSystemInternal.h`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsSystemInternal.h) | 259 | 作業用 `Body` / `CharBody`、scalar の四元数・慣性ヘルパー | [PhysicsSystem.md](PhysicsSystem.md)、[質量と慣性.md](質量と慣性.md) |
| [`Broadphase.h`](../../../../../../src/Engine/Engine/Physics/Rigid/Broadphase.h) / [`Broadphase.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/Broadphase.cpp) | 25 / 47 | 1 軸 sort & sweep | [ブロードフェーズ.md](ブロードフェーズ.md) |
| [`Shapes.h`](../../../../../../src/Engine/Engine/Physics/Rigid/Shapes.h) / [`Shapes.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/Shapes.cpp) | 116 / 2,619 | `ShapePose`、形状判定、マニフォールド、レイ、AABB | [接触生成.md](接触生成.md) |
| [`StaticShapeSource.h`](../../../../../../src/Engine/Engine/Physics/Rigid/StaticShapeSource.h) | 71 | 静的形状の供給口 | [ブロードフェーズ.md](ブロードフェーズ.md)、[空間クエリ.md](空間クエリ.md) |
| [`CollisionSystem.h`](../../../../../../src/Engine/Engine/Physics/Rigid/CollisionSystem.h) / [`CollisionSystem.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/CollisionSystem.cpp) | 57 / 178 | トリガーとソリッド接触のイベント差分 | [衝突イベント.md](衝突イベント.md) |
| [`PhysicsCharacters.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsCharacters.cpp) | 576 | `SolveCharacters` | [CharacterController.md](CharacterController.md) |
| [`PhysicsQueries.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsQueries.cpp) | 407 | Raycast / Overlap / SphereCast / BoxCast | [空間クエリ.md](空間クエリ.md) |
| [`PhysicsBodyOps.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsBodyOps.cpp) | 175 | `ApplyTorqueWorld`、`ApplyForceAtWorldPoint`、`SampleTerrainHeightWorld` | [空間クエリ.md](空間クエリ.md) |
| [`PhysicsMaterials.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsMaterials.cpp) | 279 | `Select*`、`Resolve*`、体積・面積・没水割合 | [物理マテリアル.md](物理マテリアル.md) |
| [`PhysMatLibrary.h`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysMatLibrary.h) / [`PhysMatLibrary.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysMatLibrary.cpp) | 92 / 227 | `.physmat.json` の読み書きと登録 | [物理マテリアル.md](物理マテリアル.md) |
| [`AeroSampling.h`](../../../../../../src/Engine/Engine/Physics/Rigid/AeroSampling.h) / [`AeroSampling.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/AeroSampling.cpp) | 58 / 174 | 面サンプリング空力カーネル | [外力.md](外力.md) |
| [`PhysicsDebugDraw.h`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsDebugDraw.h) / [`PhysicsDebugDraw.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsDebugDraw.cpp) | 38 / 365 | 接触・速度・関節・変形体の可視化 | [空間クエリ.md](空間クエリ.md) |
| [`PhysicsSelfTest.h`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsSelfTest.h) / [`PhysicsSelfTest.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysicsSelfTest.cpp) | 10 / 9,309 | 剛体物理の回帰テスト | [テスト.md](テスト.md) |
| [`PhysMatSelfTest.h`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysMatSelfTest.h) / [`PhysMatSelfTest.cpp`](../../../../../../src/Engine/Engine/Physics/Rigid/PhysMatSelfTest.cpp) | 17 / 237 | 物理マテリアルの回帰テスト | [テスト.md](テスト.md) |

## 3. 全体図

### 3.1 モジュールの関係

```mermaid
flowchart LR
    TR["TickRunner<br>(Loop)"] -->|"Update(world, dt, ...)"| PS["PhysicsSystem<br>PhysicsSystem.cpp"]
    PS --> BP["Broadphase.cpp"]
    PS --> SH["Shapes.cpp"]
    PS --> CH["PhysicsCharacters.cpp"]
    PS --> MAT["PhysicsMaterials.cpp<br>PhysMatLibrary.cpp"]
    PS --> AERO["AeroSampling.cpp"]
    PS -->|"Sync / Predict / Solve"| XP["Xpbd"]
    SH --> COL["Collider<br>メッシュ・地形・凸包"]
    PS -->|"SolidContact 列"| CS["CollisionSystem"]
    CS -->|"OnCollision / OnTrigger"| SCR["ScriptHost / ManagedHost"]
    Q["PhysicsQueries.cpp<br>空間クエリ"] --> SH
```

### 3.2 1 Tick の中での位置

`TickRunner` は「スクリプト・アニメ」の後、`TransformSystem` の前に `PhysicsSystem::Update` を呼ぶ。`CollisionSystem::Update` は `TransformSystem` の後に呼ぶ。

```mermaid
flowchart LR
    A["スクリプト・アニメ・部位追従"] --> B["PhysicsSystem::Update<br>LocalTransform を書く"]
    B --> C["TransformSystem<br>WorldMatrix を確定"]
    C --> D["CollisionSystem::Update<br>イベント配信"]
    B -.->|"solidContacts<br>key 昇順"| D
```

物理は `WorldMatrix` を読めない（1 Tick 古い）ので、親チェーンを `LocalTransform` から自分で合成する。`CollisionSystem` は逆に `WorldMatrix` を読む。呼び出し元は `TickRunner.cpp`（`physicsSystem.Update(scene.GetWorld(), ctx.fixedDt, &solidContacts, ts.xpbd, ...)`）。

## 4. 主要な型

| 型 | 所属 | 役割 |
|---|---|---|
| `PhysicsSystem` | `PhysicsSystem.h` | 物理の入口。`Update`、静的形状の供給口の登録 |
| `Body` | `PhysicsSystemInternal.h` | 1 Tick の間だけ生きる作業用の剛体（静的コライダーも同じ型） |
| `ShapePose` | `Shapes.h` | ワールド空間の形状ポーズ（位置、基底 3 本、寸法） |
| `SolidContact` / `ShapeImpulse` | `PhysicsSystem.h` | 接触ペアと法線インパルスの出力 |
| `ConstraintBlock` / `JointLink` | `PhysicsSystem.cpp`（無名名前空間） | 関節の拘束 |
| `CollisionSystem` | `CollisionSystem.h` | 接触・トリガーのイベント差分 |
| `PhysMat` | `PhysMatLibrary.h` | 物理マテリアル |

## 5. 前提と落とし穴

- 全体を通して scalar の `float` 演算だけを使い、反復回数は固定、走査順は `entity.index` 昇順に揃える。詳細は [決定論.md](決定論.md)。
- 「Rigidbody が 1 つも無いシーンは no-op」「`PhysicsEnvironment` が無いシーンは従来経路」のように、**存在ゲート**（コンポーネントや設定が無ければ、その段の浮動小数点演算を 1 回も実行しない）で、既存シーンのワールドハッシュを保つ。値ゲート（0 を掛ける）にしないのは、`-0.0f` が `+0.0f` に化けてハッシュが動くため。
- `Update` の呼び出しは `TransformSystem` の前。`WorldMatrix` が 1 Tick 古い点が、レイ・CCD・車輪が自前ループを持つ理由になっている。
- 構造変更（コンポーネントの追加・削除）を物理の中から起こさない。関節の破断は `JointComponent::broken` のフラグを立てるだけ。

## 6. ソース内の不整合メモ

- `PhysicsSystem.h` の冒頭コメントは「収集 (entity.index 昇順)」と書くが、実装はアーキタイプ走査で `bodies` を集めた後に `std::stable_sort` で `entity.index` 昇順に並べ替えている。結果は一致する。
- 履歴資料 [physics-replay.md](../../../../../history/physics-replay.md) は `PhysicsSystem.cpp` を「5,553 行」と書くが、現在は 4,872 行（その後 `Update` から切り出しが進んだ）。
- 面サンプリング空力（`AeroSampling.h`）は「三角関数を呼ばない（CRT 依存でビットが動きうる）」と明記して方位の `(cos, sin)` を表で持つ。一方、`PhysicsSystem.cpp` は関節リミット（Tick 頭）、車輪のステア角、翼の失速角に、`PhysicsCharacters.cpp` は坂の限界 `cos(slopeLimitDeg)` に `std::sin` / `std::cos` を使う。Debug / Release / WARP でのビット一致への影響は未確認（[決定論.md](決定論.md)）。
- [ADR-034](../../../../../adr/ADR-034-character-contacts.md) は CC が運動量を交換しない（押し出しと通知だけ）とするが、2D モードは `pushPower` で押した剛体の `velocity.x` を加算する（[CharacterController.md](CharacterController.md)）。
- `PhysicsSystem.cpp` のブロードフェーズ段は `sDisableBroadphaseForTest` で総当たりへ切り替わるテスト用分岐を持つ（結果は一致する設計で、`PhysicsSelfTest` が照合する）。

## 7. 関連

- [Physics](../README.md)、[Collider](../Collider/README.md)、[Fracture](../Fracture/README.md)、[Ragdoll](../Ragdoll/README.md)、[Xpbd](../Xpbd/README.md)
- [Core/Ecs](../../../Core/Ecs/README.md)（`World`、`ForEachArchetype`）
- [ADR-028](../../../../../adr/ADR-028-sim-parallelism.md)、[ADR-034](../../../../../adr/ADR-034-character-contacts.md)
