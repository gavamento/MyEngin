# Physics/Ragdoll — ラグドール（骨の駆動方向の反転と生成器）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Physics/Ragdoll/`](../../../../../../src/Engine/Engine/Physics/Ragdoll/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) 「Ragdolls (M60g)」 |
| 確認したコミット | `2863e97` |

## 1. 役割

ラグドールは新しい骨の表現を持ち込まない。M48g の「ボーン追従部位」（`PartComponent` + コライダー + 剛体 + 関節）の**駆動方向を反転させる**だけの層で、この反転を 1 か所に閉じ込めている。

| ファイル群 | 受け持つこと |
|---|---|
| `Ragdoll.h` / `Ragdoll.cpp` | 反転の判定（`AnyRagdoll` / `IsSourceDriven` / `IsPartHeld`）と、作動中のボーンパレットの組み立て |
| `RagdollBuilder.h` / `RagdollBuilder.cpp` | スケルトンから、部位・カプセル・Cone 関節の階層を 1 回だけ生成する |

受け持たないこと。

- 剛体の積分と関節の拘束。部位を kinematic として扱う分岐と書き戻しは `PhysicsSystem` にある → `docs/wiki/Engine/Engine/Physics/Rigid/README.md`
- 部位をアニメの骨へ追従させる `PartFollowSystem`、`Parts::ResolvePartSource` → `docs/wiki/Engine/Engine/Animation/README.md`
- スキニングと描画（`RenderSystem`）。パレットを使う側
- 物理とアニメのブレンド。v1 では約束しない（`Components.h` と仕様のコメント）

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`Ragdoll.h`](../../../../../../src/Engine/Engine/Physics/Ragdoll/Ragdoll.h) | `ragdoll::` 名前空間の宣言と、駆動方向の規約のコメント |
| [`Ragdoll.cpp`](../../../../../../src/Engine/Engine/Physics/Ragdoll/Ragdoll.cpp) | 判定関数と `BuildBonePalette` / `BuildBonePaletteFromLocals` |
| [`RagdollBuilder.h`](../../../../../../src/Engine/Engine/Physics/Ragdoll/RagdollBuilder.h) | `ragdoll_build::Options`、`Build`、`CountParts` |
| [`RagdollBuilder.cpp`](../../../../../../src/Engine/Engine/Physics/Ragdoll/RagdollBuilder.cpp) | 骨ごとの設計図 `PlanRagdoll` と、エンティティの生成 |
| [`RagdollSelfTest.h`](../../../../../../src/Engine/Engine/Physics/Ragdoll/RagdollSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Ragdoll/RagdollSelfTest.cpp) | 駆動方向の反転の回帰テスト `RunRagdollSelfTest` |

## 3. 全体図

`RagdollComponent.active` が、骨を駆動する側を決める唯一のスイッチ。

```mermaid
flowchart LR
    subgraph held["active = false (休止)"]
        A1["アニメ"] --> B1["骨"] --> C1["部位<br>PartFollowSystem が LocalTransform を書く"]
        C1 -.->|"kinematic 扱い"| P1["物理"]
    end
    subgraph driven["active = true (作動)"]
        P2["物理"] --> C2["部位<br>LocalTransform に書き戻す"]
        C2 --> B2["骨<br>BuildBonePaletteFromLocals"]
    end
```

判定は `ragdoll::` の関数 1 組に集約してあり、3 者が同じ答えを見る。

```mermaid
flowchart TD
    R["RagdollComponent.active"] --> IS["IsSourceDriven"]
    R --> IH["IsPartHeld"]
    IS --> PF["PartFollowSystem<br>作動中なら skip"]
    IS --> RS["RenderSystem<br>EvaluateSkinPalette が<br>BuildBonePaletteFromLocals で組む"]
    IH --> PH["PhysicsSystem 収集<br>休止中の部位を kinematic 扱い"]
    AR["AnyRagdoll"] -->|"存在ゲート"| PH
```

## 4. 主要な型

### 4.1 `RagdollComponent`（`Core/Ecs/Components.h`）

| メンバー | 型 | 意味 |
|---|---|---|
| `active` | `bool` | `false`（既定）= アニメが骨を駆動。`true` = 物理が骨を駆動 |

`SkinnedMesh` を持つエンティティに付く札。**ハッシュ対象**（sim 状態）で、`active` が物理の収集を分岐させるため、snapshot と `.rep` が運ぶ必要がある。骨のポーズ自体は描画専用のまま（`SkinnedMesh` は `kComponentNoHash`）で、ハッシュに載るのは、もともとハッシュ対象の部位の `LocalTransform` だけ。

### 4.2 `ragdoll_build::Options`（`RagdollBuilder.h`）

| メンバー | 既定値 | 意味 |
|---|---|---|
| `radiusRatio` | 0.22 | カプセル半径 = 骨長 × これ |
| `lengthRatio` | 0.8 | カプセル全高 = 骨長 × これ。1.0 にしない（隣り合う骨が食い込み、永久に眠らない） |
| `disableCollision` | `true` | 生成した Cone 関節で、直接つながった 1 ペアの接触を切る。立てても `substeps` の要求は下がらない |
| `minBoneLength` | 1.0e-4 [m] | これ未満の長さの骨は部位にしない |
| `minBoneRatio` | 0.25 | その rig の最長骨に対しこの比より短い骨は部位にしない |
| `density` | 1000 [kg/m³] | 質量 = カプセル体積 × これ |
| `minRadiusRatio` | 0.10 | 半径の下限 = 最長骨 × これ |
| `swingLimitDeg` | 45 [度] | Cone の円錐半頂角 |
| `twistLimitDeg` | 30 [度] | Cone のツイスト範囲（±） |
| `linearDamping` | 0.02 | 生成する剛体の減衰（既定の剛体より強い） |
| `angularDamping` | 0.20 | 同上 |

`minBoneRatio` と `minRadiusRatio` は見た目のためではない。極端に細く軽い骨は永久に微振動し、島が眠らなくなる（`RagdollBuilder.h` のコメント、仕様の同節）。

### 4.3 内部の `BonePlan`（`RagdollBuilder.cpp`）

1 本の骨から作る部位の設計図。ECS に触る前に全部確定させる。

| メンバー | 型 | 意味 |
|---|---|---|
| `joint` | `int32_t` | 対象ジョイント index |
| `parentPart` | `int32_t` | 部位を持つ最も近い祖先ジョイント。-1 はルート部位（関節なし） |
| `len`, `radius` | `float` | 骨長 [m]、カプセル半径 [m] |
| `dir` | `XMFLOAT3` | 骨方向（ジョイントのローカル、単位） |
| `t`, `r`, `s` | `XMFLOAT3` / `XMFLOAT4` / `XMFLOAT3` | 部位の `LocalTransform`（バインドの `jointGlobal`） |
| `connAnchor` | `XMFLOAT3` | 親部位のローカルでの自分の原点 |
| `restRot` | `XMFLOAT4` | `conj(自分) ⊗ 親`（ソルバの規約） |

## 5. 主要な関数

### 5.1 判定（`Ragdoll.cpp`）

| 関数 | 入力 → 出力 | 呼び出し元 |
|---|---|---|
| `AnyRagdoll(world)` | `RagdollComponent` を持つアーキタイプに行が 1 つでもあるか。存在ゲート専用 | `PhysicsSystem::Update` の動的収集の前 |
| `IsSourceDriven(world, source)` | `source`（`SkinnedMesh` 側）が `RagdollComponent` を持ち `active` か | `PartFollowSystem`（作動中は skip） |
| `IsPartHeld(world, part)` | `part` が「休止中のラグドールに属する骨追従部位」か。`PartComponent` がない・`joint` が空・供給元にラグドールがない場合は `false`。ラグドールが**有る**ことまで要求する | `PhysicsSystem::Update` の動的収集（kinematic 扱い） |

`IsPartHeld` がラグドールの有無まで見るのは、ラグドールを持たない通常の骨追従部位に剛体が載っているシーン（M48g 以来ありうる）の挙動を変えないため。

### 5.2 パレット（`Ragdoll.cpp`）

```cpp
void BuildBonePalette(World&, EntityID skinnedMesh, const SkinnedModel&, int clip,
                      float timeSec, std::vector<XMFLOAT4X4>& out);
void BuildBonePaletteFromLocals(World&, EntityID skinnedMesh, const SkinnedModel&,
                                const std::vector<XMMATRIX>& locals,
                                std::vector<XMFLOAT4X4>& out);
```

- `BuildBonePalette` は `ComputeJointLocals(model, clip, timeSec, locals)` を作って `BuildBonePaletteFromLocals` に渡すだけ。経路は 1 本。
- `BuildBonePaletteFromLocals` の処理:
  1. `skinnedMesh` の**直子**を `HierarchyComponent` の `firstChild` / `nextSibling` で辿る。`PartComponent`（`joint` が空でない）と `LocalTransform` を持つ子について、`FindJointByName` で骨を引く。
  2. 同じ骨に部位が 2 つ付いていたら先勝ち。兄弟順はハッシュに載らないため、後勝ちにすると「ハッシュは同じなのに絵が違う」ことが起きうる。
  3. 上書き行列を `S * R * T`（`ComputeJointLocals` と同じ積列）で作る。M48g の規約 `partLocal == jointGlobal` を逆に読んでいるので、`jointGlobal` がそのまま得られる。
  4. `ComputeBonePaletteWithOverrides(model, locals, hasOverride, overrides, out)` に渡す。部位を持たない骨は、`locals`（アニメのポーズ）から親を辿って合成して埋まる。
- 呼び出し元: `Rendering/RenderSystem.cpp` の `EvaluateSkinPalette`。`RagdollComponent::active` なら `SampleSkinnedLocals` で作った `locals`（クロスフェード中も含む）を渡す。

### 5.3 `ragdoll_build::Build(scene, skin, model, opt)`

- 入力: `Scene`、`SkinnedMeshComponent` を持つ `skin`、`SkinnedModel`、`Options`。出力: 作った部位の本数。0 は何も作らなかった（骨なし、名前が空または 64 バイト以上、長さが取れない）。
- 呼び出し元: `Editor/Widgets/CreateMenu.cpp`（`CountParts` で項目の有効判定をしてから `Build`）、`Demo/DemoContentPhysics.cpp`。
- 既に `RagdollComponent` があっても部位は重ねて足す。消すのは呼び側（Undo）の仕事。
- `CountParts` は `Build` と同じ `PlanRagdoll` を通すので、「押せたのに何も出ない」が起きない。

## 6. 処理の流れ

### 6.1 生成（`Build`）

```mermaid
sequenceDiagram
    participant Ed as "CreateMenu / Demo"
    participant B as "ragdoll_build"
    participant S as "Scene / World"
    Ed->>B: CountParts(model)
    Ed->>B: Build(scene, skin, model)
    B->>B: PlanRagdoll(model, opt)
    loop 骨ごと (plan の順)
        B->>S: CreateGameObjectTracked(部位)
        B->>S: SetParent(部位, skin)
        B->>S: Part / PartBounds / Rigidbody を追加
        B->>S: CreateGameObjectTracked(_Shape)
        B->>S: Collider(capsule) を追加
        B->>S: ApplyStructuralChanges
    end
    loop 骨ごと (parentPart が有るもの)
        B->>S: Joint(Cone) を追加
    end
    B->>S: skin に RagdollComponent(active=false)
    B->>S: ApplyStructuralChanges
```

生成する階層（`RagdollBuilder.h` のコメント）。

```text
Skin (SkinnedMesh + Ragdoll(active=false))
 ├ <骨名>            Part(joint) / PartBounds / Rigidbody(compoundColliders) / Joint(Cone)
 │  └ <骨名>_Shape   Collider(capsule)
 └ ...
```

カプセルが 2 段なのは、`ColliderComponent` が中心も回転も持たず、部位自身の `LocalTransform` は `PartFollowSystem` のものだから。「骨の中点へ平行移動 + Y を骨方向へ回す」は子（`_Shape`）の `LocalTransform` が持ち、部位の `Rigidbody` は `compoundColliders = true` で子のコライダーを自分の形状として吸う（M60e）。

### 6.2 作動中の 1 Tick

`RagdollComponent::active = true` のとき。

1. `PartFollowSystem::Update`（フェーズ 3.5）が、`IsSourceDriven` を見て該当部位を skip する。
2. `PhysicsSystem::Update`（フェーズ 3.6）が、部位を通常の動的剛体として積分し、`LocalTransform` に書き戻す。
3. 描画時、`EvaluateSkinPalette` が部位の `LocalTransform` から骨パレットを組む。

休止中（`active = false`）は、1. で `PartFollowSystem` がアニメの骨姿勢を部位の `LocalTransform` に書き、2. で `IsPartHeld` が真の部位を kinematic 扱いにして速度を 0 に落とす。

## 7. アルゴリズム解説

### 7.1 駆動方向の反転と、逆行列を使わない理由

M48g の v1 規約は「部位は `SkinnedMesh` の直子で、`partLocal == jointGlobal`」。これを逆に読むと、部位の `LocalTransform` が骨のグローバル行列になる。逆行列も `XMMatrixDecompose` も使わない（`Ragdoll.h` のコメント）。どちらも構成間でビットが割れうるため。生成器が `DecomposeRowMajorTRS`（`PartFollowSystem` と共有）を使う理由も同じ。

切り替えの連続性もこの規約から得られる。`false → true` の瞬間、部位の `LocalTransform` にはアニメが置いた骨姿勢が入っているので、剛体の初期姿勢が飛ばない。初期化コードは要らない。

### 7.2 骨ごとの設計図（`PlanRagdoll`）

1. **バインドポーズの局所行列** を `ComputeJointLocals(model, -1, 0.0f, locals)` で得る。アニメの現在時刻は使わない（押した時刻で結果が変わらないように）。
2. **骨が伸びる先の子** `boneChild`: `index` 昇順で、局所位置の長さが `minBoneLength` 以上の最初の子。単に index 最小の子にすると、長さ 0 の補助ジョイントが先頭にあるとき、親の骨ごと消える。
3. **向きと長さ。** 子があれば、骨の先端 = 子ジョイントの原点（行ベクトル規約なので平行移動は第 4 行）。末端骨は、親からの距離を流用し、向きは「親 → 自分」を自分のローカルへ移したもの（`conj(回転)` だけを掛ける。非一様スケールの骨では厳密でない、とコメントにある）。`len < minBoneLength` の骨は部位にしない。
4. **足切り。** rig の最長骨 `maxLen` を基準に、`maxLen × minBoneRatio` 未満の骨は落とす。人体なら手・足・指が落ち、落ちた骨は描画では親の骨に固定されて付いてくる。
5. **半径。** `len × radiusRatio` を、下限 `maxLen × minRadiusRatio`、上限 `len × lengthRatio × 0.5`（これを超えると球になる）で挟む。
6. **親子。** 部位を持つ最も近い祖先 `parentPart` を探す。`connAnchor` は、`j` から祖先の直子までの局所行列を掛け合わせた平行移動。`restRot = conj(qOwner) ⊗ qConnected`（`JointComponent` の規約）。

骨の走査は `joints` の index 昇順なので、同じスケルトンからは毎回ビット同一の階層が出る。

### 7.3 関節

生成する関節は `jointtype::kCone`（swing + twist）。

| `JointComponent` | 値 |
|---|---|
| `connectedEntity` | 親部位 |
| `anchor` | `(0, 0, 0)`（部位の原点 = 骨の根元 = 関節ピボット） |
| `connectedAnchor` | `connAnchor` |
| `axis` | `dir`（円錐の中心軸 = 骨が伸びる向き） |
| `useLimit`, `limitMin`, `limitMax` | `true`、`-twistLimitDeg`、`+twistLimitDeg` |
| `swingLimitDeg` | `swingLimitDeg` |
| `restRotation` | `restRot` |
| `disableCollision` | `opt.disableCollision` |

## 8. 前提と落とし穴

- **3 者が同じ答えを見ること。** 物理の収集、`PartFollowSystem`、描画のパレットが、`ragdoll::` の同じ関数を通る。片方だけが駆動を諦めると、部位が固まる（`Ragdoll.h`）。`Parts::ResolvePartSource` と同じ考え方。
- **二重駆動の禁止。** 作動中に `PartFollowSystem` が書くと、同じ Tick に「骨 → 部位」と「物理 → 部位」が両方 `LocalTransform` を書く。物理が直後に走るので、アニメが勝ったり負けたりする（`PartFollowSystem.cpp` のコメント）。
- **`Rigidbody.isKinematic` は書き換えない。** 休止中の部位は、収集時に `kinematic = rb->isKinematic || held` と分岐して扱う。同時に、速度を 0 に落とし、`rb` 側にも書く。休止中は書き戻しが走らず、古い速度が残ると、固定中の骨が相手を突き飛ばし、`active` 復帰の瞬間に弾け飛ぶため（`PhysicsSystem.cpp` のコメント）。
- **分岐ゲートで書く。** 「係数 0 を掛ける」形にすると `-0.0f` 化けでワールドハッシュが動く。
- **存在ゲート。** `RagdollComponent` が 1 つもなければ、部位の探索ごと通らず、既存シーンとビット同一（`RagdollSelfTest.cpp` の g1-2 が固定）。
- **パレット関数は純関数。** `RenderSystem::Render()` はビューごと（SceneView / GameView / AssetPreview / ProbeBaker など）に呼ばれる。キャッシュや前フレームの値を混ぜると、同じ Tick でビューごとに絵が割れる。入力は ECS の状態だけ。
- **部位は直子であること。** 緩めるとワールド行列（前 Tick の値）を読む必要が出て、決定論が脆くなる。
- **`substeps` の要求。** 仕様の同節によれば、生成した rig では `substeps` 4 と 8 では、関節で吊られたまま床に触れる部位が落ち着かない。16（環境の最大値）を使う。`disableCollision` を立てても要求は下がらない。
- **生成物の固定。** 生成したラグドールをプレハブにすると、`Parts::IsStructureLocked` が部位の改名・削除・付け替えを止める（仕様の同節）。
- **名前。** `PartComponent::joint` は `char[64]`。空名と 64 バイト以上の骨名は部位にできない。エンティティ名は `SanitizeEntityName` を通すが、`Part.joint` には元の骨名を入れる（`FindJointByName` で引くため）。

## 9. テスト

### 9.1 `RunRagdollSelfTest`（`RagdollSelfTest.cpp`、スイート名 `ragdoll`、Fast 層）

D3D もウィンドウも作らない。スケルトンは実アセットではなく、3 骨の直鎖（`root` → `mid` → `tip`、各段 -1 m）を試験内で組み、`SkinnedModelLibrary` に登録する。

| 節 | 固定している性質 |
|---|---|
| g1-1 | `active = false`: アニメが骨を駆動し、物理は部位をまったく動かさない。速度は 0、眠らない（`sleepTicks == 0`） |
| g1-2 | 存在ゲート: 剛体ごと消したアニメ専用シーンと、骨ポーズがビット一致 |
| g1-3 | `active = true`: 物理が骨を駆動し、`PartFollowSystem` は手を引く（部位が落下する） |
| g1-4 | Cone 関節で繋いだラグドールが崩れて静止し、全部位が同じ Tick に揃って眠る（関節ペアが島に配線されている） |
| g1-5 / g1-6 | パレットは純関数。部位が骨の位置にあるとき `ComputeBonePalette` と一致。部位を持たない骨は階層合成で埋まり、親の部位に追従する |
| g1-7 | 切り替えの連続性: `false → true` の瞬間に骨が 0.005 未満しか飛ばない |
| g1-8 | `Ragdoll.active` がワールドハッシュに載る（`false` と `true` でハッシュが違い、戻すと一致） |
| g1-9 | 同一シーン 2 個の Tick ごとのハッシュが一致 |

### 9.2 生成器のテスト

`RagdollBuilder` を直接検証するのは `Editor/SelfTest/RagdollBuildSelfTest.cpp`（スイート名 `ragdollbuild`、Fast 層）で、このフォルダの外にある。`Build` / `CountParts` を、短い骨を残す `Options` と既定の `Options` の両方で呼ぶ。個々のチェックの内容は未確認。

## 10. 関連

- [../README.md](../README.md) — Physics の入口
- [../Rigid/README.md](../Rigid/README.md) — 剛体ソルバ、関節（Cone）、島と入眠
- [../Collider/README.md](../Collider/README.md) — 複合コライダーで使うカプセルなどの形状
- `docs/wiki/Engine/Engine/Animation/README.md` — `PartFollowSystem`、`Parts`
- `docs/history/engine-core.md` — 生成器の設計の背景（ソースのコメントが参照している）
- [engine_spec.md](../../../../../../engine_spec.md) 「Ragdolls (M60g)」
