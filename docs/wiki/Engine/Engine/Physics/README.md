# Physics — 物理（剛体・形状・破壊・ラグドール・変形体）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Physics/`](../../../../../src/Engine/Engine/Physics/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §5.3（Frame と Tick の段階）、§5.4（並列化）、§10.4 以降の物理（M59 / M60 / M60′ / M80）、[ADR-021](../../../../adr/ADR-021-fracture-destruction.md)（破壊）、[ADR-034](../../../../adr/ADR-034-character-contacts.md)（キャラクターの接触）、[ADR-028](../../../../adr/ADR-028-sim-parallelism.md)（Tick の並列化） |
| 確認したコミット | `2863e97` |

`src/Engine/Engine/Physics/` の直下にファイルは無い。5 つの子フォルダだけがある。

## 1. 役割

物理は、固定 60 Hz の Tick の中で、`PhysicsSystem::Update` が 1 回呼ばれる形で動く。フォルダは次のように分かれる。

| 子フォルダ | 受け持つこと | ページ |
|---|---|---|
| `Rigid/` | 剛体ソルバ `PhysicsSystem`、形状の判定 `Shapes`、広域探索、接触通知 `CollisionSystem`、物理マテリアル、空間クエリ、キャラクターコントローラ、デバッグ描画 | [Rigid/README.md](Rigid/README.md) |
| `Collider/` | 凸包・静的メッシュ（BVH）・地形・2D 形状の形状データと、凸体の SAT | [Collider/README.md](Collider/README.md) |
| `Fracture/` | 事前に焼いた破片による破壊（ADR-021） | [Fracture/README.md](Fracture/README.md) |
| `Ragdoll/` | 骨の駆動方向の反転と、ラグドールの生成器 | [Ragdoll/README.md](Ragdoll/README.md) |
| `Xpbd/` | XPBD の変形体（ロープ）の粒子池とソルバ | [Xpbd/README.md](Xpbd/README.md) |

`Rigid/` と `Fracture/` の中身はこのページでは説明しない。各ページを参照すること。

## 2. 構成ファイル

直下にファイルは無い。子フォルダ別のファイル数と行数（`wc -l` の概数）は次のとおり。

| 子フォルダ | ファイル数 | 行数の概数 |
|---|---|---|
| `Rigid/` | 24 | 約 20,400（うち `PhysicsSelfTest.cpp` が約 9,300、`PhysicsSystem.cpp` が約 4,900、`Shapes.cpp` が約 2,600） |
| `Fracture/` | 20 | 約 10,300 |
| `Collider/` | 18 | 約 4,100 |
| `Xpbd/` | 6 | 約 1,600 |
| `Ragdoll/` | 6 | 約 1,000 |

## 3. 全体図

フォルダ同士の関係。矢印は「呼ぶ」「使う」の向き。

```mermaid
flowchart TD
    TR["Loop/TickRunner.cpp"] --> PS["Rigid/PhysicsSystem"]
    TR --> CS["Rigid/CollisionSystem"]
    TR --> FS["Fracture/FractureSystem"]
    PS --> SH["Rigid/Shapes"]
    SH --> CV["Collider/ConvexCollision"]
    SH --> LIB["Collider の各ライブラリ<br>meshcol / terraincol<br>convexcol / shape2d"]
    CV --> HULL["Collider/ConvexHull"]
    LIB --> HULL
    PS -->|"Sync / Predict / Solve"| XP["Xpbd"]
    XP --> SH
    PS -->|"AnyRagdoll / IsPartHeld"| RG["Ragdoll"]
    FS --> LIB
    SP["Collider/SpriteShapeColliders"] -->|"StaticShapeSource"| PS
```

- `Rigid/Shapes` が形状ペアの判定を振り分け、凸包が絡むペアを `Collider/ConvexCollision`（名前空間 `convex`）へ回す。`MakePose` が `meshData` に各ライブラリの結果を入れる。
- `Collider/` のヘッダは `Rigid/Shapes.h`（`ShapePose`、`shapes::Manifold`）と `Rigid/StaticShapeSource.h` を使う。つまり `Rigid/` と `Collider/` は互いのヘッダを参照している。
- `Xpbd/` は `Rigid/Shapes.h`（粒子との判定）と `Rigid/PhysicsSystem.h`（`ComposeEntityWorldPose`）を使い、`PhysicsSystem::Update` が `Xpbd` を呼ぶ。
- `Ragdoll/` は物理の収集時の分岐と、`PartFollowSystem` と描画のパレットから呼ばれる。物理そのものは持たない。
- `Fracture/` は凸包を `ConvexColliderLibrary` へ登録し（`SimInit.cpp` で `fractureAssets->Init(resources, convexColliders)`）、`BuildConvexHull` で破片の凸包を作る。

## 4. 物理の 1 Tick の中での呼び出し順

### 4.1 Tick 全体の中の位置

`Loop/TickRunner.cpp` の `RunOneTick` から、物理に関係する部分だけを抜く。フェーズ番号は `engine_spec.md` §5.3 と `TickRunner.cpp` のコメントに従う。

```mermaid
flowchart TD
    A["CharacterInput<br>moveInput / jumpSpeed"] --> B["フェーズ 3: スクリプト Start / Update"]
    B --> C["フェーズ 3.4: 音響 / 知覚 / BT / ナビ"]
    C --> D["フェーズ 3.5: アニメ → スキニング<br>→ PartFollowSystem"]
    D --> E["フェーズ 3.6: PhysicsSystem::Update"]
    E --> F["ナビの PostPhysics / Camera2DFollow<br>接触の公開 / FeelTrigger"]
    F --> G["フェーズ 4: SpringFollow → TransformSystem"]
    G --> H["CollisionSystem::Update<br>OnCollision 配信"]
    H --> I["FractureSystem::Update<br>形状単位インパルスを消費"]
    I --> J["かき乱し場 / パーティクル"]
    J --> K["フェーズ 5: LateUpdate"]
    K --> L["フェーズ 7: ApplyStructuralChanges"]
    L --> M["FractureSystem::ApplyDeferredLocals<br>→ Tick 末ハッシュ"]
```

ポイント。

- 物理は**スクリプトとアニメの後、`TransformSystem` の前**に走る。`LocalTransform` を書き換えるため（`TickRunner.cpp` のコメント）。
- ラグドールの部位を書くのは、休止中は 3.5 の `PartFollowSystem`、作動中は 3.6 の物理（書き戻し）。同じ Tick に両方が書かないよう、`PartFollowSystem` が作動中の部位を飛ばす（[Ragdoll/README.md](Ragdoll/README.md)）。
- `PhysicsSystem::Update` は、ソリッド接触（`solidContacts`）と、破壊物があるときだけ形状単位インパルス（`fractureShapeImpulses`）を出力する。`CollisionSystem` と `FractureSystem` は、フェーズ 4 でこれを読む。`anyDestructibles`（`AnyDestructibles`）が偽なら、インパルスの出力先は渡さず、`FractureSystem::Update` も呼ばない。
- `ts.xpbd`（`XpbdBackend`）は `PhysicsSystem::Update` の引数として渡る。シーン遷移（`ResetSimCarryState`）では `Reset` で池を捨てる。
- Tick のハッシュは `SimSourcesOf` が束ねた状態（`XpbdBackend` の池を含む）から取る。

### 4.2 `PhysicsSystem::Update` の内部の順序

`Rigid/PhysicsSystem.cpp` の節コメントから抜いた順序。各段の中身は [Rigid/README.md](Rigid/README.md) を参照。ここでは、他のフォルダが関わる位置だけを書く。

```mermaid
flowchart TD
    S0["Tick 頭: 波の時計 +1 / XpbdBackend::Sync"] --> S1["収集: 動的剛体<br>(ragdoll::AnyRagdoll / IsPartHeld)"]
    S1 --> S2["収集: 静的コライダー<br>StaticShapeSource::Collect"]
    S2 --> S3["収集: キャラクター / Effector2D"]
    S3 --> S4["複合コライダーの合成<br>凸包の重心と慣性"]
    S4 --> S5["環境 / CCD / 関節 / 車輪の準備<br>XPBD アタッチの解決"]
    S5 --> SUB["サブステップ × substeps"]
    SUB --> S6["出力: 車輪 / 破断 / 入眠判定"]
    S6 --> S7["書き戻し"]
    S7 --> S8["キャラクターコントローラの解決"]
```

サブステップ 1 回の中の順序（`h = dt / substeps`。環境がなければ `substeps = 1`）。

```mermaid
flowchart TD
    A["速度積分: 重力 / 減衰"] --> B["xpbd::Predict"]
    B --> C["pose と慣性の確定<br>外力: ConstantForce / 空力 / 翼 / 浮力 / Effector2D<br>ジャイロ / SpringJoint / 車輪"]
    C --> D["広域探索 → レイヤー / 関節ペアの除外 → 起床"]
    D --> E["関節の拘束ブロック<br>接触制約の生成"]
    E --> F["接触解決 (固定反復)"]
    F --> G["平面拘束 / 位置補正"]
    G --> H["xpbd::CollectContacts → xpbd::Solve"]
    H --> I["CCD"]
    I --> J["接触ペア / 形状単位インパルスの出力"]
    J --> K["位置・姿勢の積分"]
```

- `substeps` の既定値は `PhysicsEnvironmentComponent.substeps = 4`、上限は `kMaxSubsteps`（16）。環境コンポーネントが無ければ 1。
- XPBD の `Predict` は剛体の速度積分の直後、`Solve` は剛体ソルバと位置補正の後で、CCD と位置積分の前（[Xpbd/README.md](Xpbd/README.md)）。

## 5. 前提と落とし穴

- **決定論。** 物理は固定 60 Hz の Tick で動く。走査順は、`entity.index` 昇順などの明示キーで固定する。`Collider/` は凸包・BVH・SAT のいずれでも、同値のタイブレークを index の小さいほうに固定している。`Xpbd` は固定反復で早期終了しない。
- **存在ゲート。** `RagdollComponent`、XPBD の池、`StaticShapeSource`、破壊物は、無ければ該当の処理ごと通らない。既存シーンのハッシュを動かさないため。
- **sim 状態は 3 点セットで運ぶ。** ECS の外に状態を置く場合（`XpbdBackend` など）は、池・ハッシュ節・snapshot 節を同時に更新する（[Xpbd/README.md](Xpbd/README.md)）。
- **ライブラリ注入。** `meshcol` / `convexcol` / `terraincol` / `shape2d` は、`SimInit.cpp` の `InstallSimLibraries` が起動時に `Install` し、`UninstallSimLibraries` が外す。メインスレッド専用（[Collider/ColliderLibraries.md](Collider/ColliderLibraries.md)）。
- **並列化。** `engine_spec.md` §5.4 の表は、剛体ソルバと XPBD を「Serial on purpose」（意図的に逐次）の列に挙げている。

## 6. テスト

このフォルダ群のテストスイート（`src/Editor/SelfTest/SelfTestSuites.cpp`）。

| スイート名 | 層 | 対象 |
|---|---|---|
| `physics` | Full | `Rigid/PhysicsSelfTest.cpp`（`RunPhysicsSelfTest`）。凸体の衝突、BVH、耳刈り、地形コライダーなども、ここで検証される |
| `physmat` | Fast | `Rigid/PhysMatSelfTest.cpp` |
| `convex` | Fast | `Collider/ConvexSelfTest.cpp`（[ConvexHull.md](Collider/ConvexHull.md)） |
| `meshshape` | Fast | `Collider/MeshShapeSelfTest.cpp`（[ColliderLibraries.md](Collider/ColliderLibraries.md)） |
| `ragdoll` | Fast | `Ragdoll/RagdollSelfTest.cpp` |
| `ragdollbuild` | Fast | `Editor/SelfTest/RagdollBuildSelfTest.cpp`（生成器） |
| `xpbd` | Fast | `Xpbd/XpbdSelfTest.cpp` |
| `fracture` / `fractureeditor` / `fractureskin` | Full / Full / Fast | `Fracture/` 側のテスト。詳細は [Fracture/README.md](Fracture/README.md) |

## 7. 関連

- [Rigid/README.md](Rigid/README.md) / [Fracture/README.md](Fracture/README.md) — 別の担当者のページ
- [Collider/README.md](Collider/README.md) / [Ragdoll/README.md](Ragdoll/README.md) / [Xpbd/README.md](Xpbd/README.md)
- `docs/wiki/Engine/Engine/Loop/README.md` — `TickRunner.cpp`、`SimInit.cpp`
- `docs/wiki/Engine/Engine/Replay/README.md` — ワールドハッシュと snapshot
- `docs/history/physics-replay.md` — 物理の設計の背景（ソースのコメントが参照している）
