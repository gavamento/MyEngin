# Animation — 部位（Parts）と骨への追従

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Parts.h`](../../../../../src/Engine/Engine/Animation/Parts.h) / [`Parts.cpp`](../../../../../src/Engine/Engine/Animation/Parts.cpp)、[`PartFollowSystem.h`](../../../../../src/Engine/Engine/Animation/PartFollowSystem.h) / [`PartFollowSystem.cpp`](../../../../../src/Engine/Engine/Animation/PartFollowSystem.cpp) |
| 層 | Engine（エディタと Runtime の両方が使うので Editor 層ではない。`Parts.h` のコメント） |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §12.2（M48 / M49 / M95 の行）。`PartComponent` / `PartBoundsComponent` は [Components.h](../../../../../src/Engine/Core/Ecs/Components.h) |
| 確認したコミット | `2863e97` |

## 1. 役割

「部位」（`PartComponent` を持つ子エンティティ）は、アセット側が決めた場所（敵の頭、武器の握り、弱点）へランタイムが物を付けるための API である。

- **検索**（`Parts::FindPart` / `FindPartsByTag`）: 名前パスまたはタグで引く。
- **骨への追従**（`PartFollowSystem`）: `PartComponent.joint` が非空の部位を、供給元 `SkinnedMesh` のジョイントへ毎 Tick 貼り付ける。`LocalTransform` を書くので sim 状態 = ハッシュ対象。
- **ヒット判定用の範囲**（`PartBoundsComponent`）への、レイ・重なり・球の掃引（`RaycastParts` / `OverlapSphereParts` / `OverlapCapsuleParts` / `SphereCastParts`）。
- **構造ロック**（`IsStructureLocked`）: プレハブメンバの部位のリネーム・削除・再親化の禁止の判定。

## 2. 全体図

```mermaid
flowchart TD
    subgraph Tick["Tick フェーズ 3.5"]
        SK["SkinningSystem"] --> IK["TwoBoneIkSystem"]
        IK --> PF["PartFollowSystem::Update"]
    end
    PF -->|"LocalTransform (hash 対象)"| TS["TransformSystem"]
    PF -.->|"同じポーズ関数"| SS["SampleSkinnedLocals"]
    G["ゲームコード / スクリプト"] --> FP["Parts::FindPart / FindPartsByTag"]
    G --> RQ["Parts::RaycastParts / Overlap / SphereCast"]
    ED["Editor (Inspector, wire, click select)"] --> RS["ResolvePartSource / MakePartBoundsPose"]
    RQ --> CC["CollectPartCandidates"]
    CC --> MP["MakePartBoundsPose"]
```

## 3. 主要な型・定数

| 名前 | 内容 |
|---|---|
| `Parts::TagOf(name)` | タグ名 → ID。空は 0、それ以外は `HashStr`（FNV-1a 64bit、`Hash.h`）。`PartComponent::tag` と同じ値を返す唯一の定義。C# 側も同じ定数で実装する（コメント） |
| `PartRayHit` | `entity`、`distance`、`point`、`normal` |
| `PartCandidate`（内部） | 収集済みの部位 `e` とそのワールド `ShapePose` |
| `PoseCache`（`PartFollowSystem.cpp` 内部） | `model`、`sm`（`SkinnedMeshComponent` へのポインタ）、`locals`。`SameKey` は `model` 一致かつ `SamePoseInputs` |
| `WarnKind` | `NotChild = 1`、`NoModel = 2`、`NoJoint = 3`、`NoSource = 4`。警告キー = `(entity.index << 8) \| kind`。ログ抑制専用 |
| `kPoseGrain = 2` | ポーズの評価の並列粒度（骨数 × クリップのサンプルで重いため） |
| `kFollowGrain = 64` | 追従の書き込みの並列粒度（1 部位ぶんが小さいため） |

## 4. 主要な関数（`Parts.cpp`）

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `FindPart(world, root, path)` | `root` が死んでいれば `kNullEntity`。`'/'` で区切り、空セグメントは読み飛ばす。各セグメントで `HierarchyComponent` の `firstChild` から `nextSibling` をたどり、名前が完全一致する最初の子へ降りる。見つからなければ `kNullEntity`。パスが空なら `root` 自身。`PartComponent` の有無は問わない（部位でない中間ノードを経由できるように） |
| `FindPartsByTag(world, root, tag, out)` | `ForEachInSubtree`（DFS、`root` 先頭）で `PartComponent.tag == tag` を `out` へ追記する。入れ子プレハブの境界で止めない |
| `ResolvePartSource(world, part, explicitSource)` | `explicitSource` が生きていて `SkinnedMesh` を持てばそれ。そうでなければ親をたどって最も近い `SkinnedMesh` 祖先。無ければ `kNullEntity`。`PartFollowSystem` と Inspector のジョイント一覧が同じ答えを見るための唯一の実装（M48i） |
| `MakePartBoundsPose(b, wm)` | 範囲 + ワールド行列 → `ShapePose`（§5.2） |
| `RaycastParts` | §5.3 |
| `OverlapSphereParts` / `OverlapCapsuleParts` | `out` を空にし、`radius <= 0` は 0 件。球は無回転の `ShapePose`、カプセルは 2 点から作った `ShapePose`（§5.3）と各候補を `shapes::Overlap` で判定して `entity.index` 昇順で積む |
| `SphereCastParts` | §5.3 |
| `IsStructureLocked(world, e)` | 生きていて `PartComponent` と `PrefabLinkComponent` の両方を持つとき真。部位はアセットが公開する API なので、インスタンス側で名前や場所を動かされると `FindPart("Hips/LegL")` が黙って壊れるため（ヘッダ）。値（tag / joint / Transform）の上書きは自由 |

## 5. アルゴリズム

### 5.1 骨への追従（`PartFollowSystem::Update`）

**追従の式。** 部位のワールドは `jointGlobal * sourceWorld`。ECS では `partLocal * parentWorld`。部位が source の**直子**なら `parentWorld = sourceWorld` なので、

```text
partLocal = jointGlobal
```

で閉じる。ワールド行列を一切読まないのが要点である。`WorldMatrixComponent` は前 Tick の `TransformSystem` が書いた値で、このシステムは `TransformSystem` より前に走るため、読むと 1 Tick 古い値への依存が生まれ、順序を動かすと結果が変わる（ヘッダ）。v1 は「直子に置く」規約でこれを避ける。

手順。

1. **収集（直列）。** `PartComponent` と `LocalTransform` を持つエンティティのうち `joint[0] != '\0'` のものを `Job { part, source, joint }` に集める。空なら静的ソケットとして何もしない。集めるものが 0 なら即 return（Part 非使用シーンは完全に no-op = 既存シーンのリプレイ不変）。
2. **解決（直列。警告・キャッシュ表・World 引きはここだけ）。** 各 `Job` について次を順に判定し、満たさなければ `continue` する。
   - `ResolvePartSource` が `kNullEntity` → `NoSource` を 1 回 WARN。
   - `ragdoll::IsSourceDriven(world, src)` → 何もしない。ラグドール作動中は骨を物理が駆動するので、ここで書くと同じ Tick に「骨 → 部位」と「物理 → 部位」の両方が `LocalTransform`（hash 対象）を書く二重駆動になる。
   - `world.GetParent(part) != src` → `NotChild` を WARN して skip（v1 規約）。
   - `skinnedModels.Get(sm->model)` が null → `NoModel`。前回値を保持して skip（勝手に恒等へ潰さない）。
   - `FindJointByName(joint) < 0` → `NoJoint`。
   通れば `PoseCache` の同じキーを線形探索し（`SameKey`）、無ければ追加して、`Follow { lt, poseIdx, jointIndex }` を積む。キャッシュは index で持つ（`push_back` で vector が再確保されるとポインタが失効するため）。
3. **ポーズの評価（並列、`kPoseGrain = 2`）。** キャッシュのポーズごとに `SampleSkinnedLocals(model, sm, locals)`。描画と同じ関数なので、同じ Tick で同じポーズになる（IK も含む。[SkinningAndPose.md](SkinningAndPose.md) §5）。描画補間は使わない（alpha = 1）。
4. **分解と書き込み（並列、`kFollowGrain = 64`）。** `DecomposeRowMajorTRS(JointGlobalFromLocals(model, locals, joint), lt->position, lt->rotation, lt->scale)`。書き込み先が部位ごとに別なので並列でよい。

計算量: ポーズ評価がポーズの種類数 × （ジョイント数 × クリップのサンプル）。部位ごとにポーズを評価すると `O(部位数 × ジョイント数)` になる（M48a の申し送り）ので、同じ入力のポーズを使い回す。ジョイントのグローバル行列は部位ごとに親をたどる。

★キー比較を `SamePoseInputs` に任せる理由はソースコメントの通り。欄を並べ直すと、ポーズの入力が増えたときにこのキーだけ古いまま残り、別のポーズを使い回す（M89a）。

### 5.2 `DecomposeRowMajorTRS`（TRS 分解）

行ベクトル規約の `M = S * R * T` を `position`、`rotation`、`scale` に分解する。**`XMMatrixDecompose` を使わない**。内部が反復（極分解）で、最適化とレジスタ割り当てに結果が左右されうる。ここは hash 対象の `LocalTransform` を作る場所なので、Debug / Release でビットが違うと即リプレイ不一致になる（ソースコメント）。四則と `sqrt` だけの固定手順なら `/fp:precise` でビット再現する。

1. 平行移動 = 第 4 行 `(_41, _42, _43)`。
2. スケール = 第 1〜3 行の長さ。0 のときの逆数は 1 とみなす（回転行列を作れなくなるため）。
3. 各行をスケールで割って回転行列 `r[行][列]` を得る。
4. 行列 → 四元数は Shepperd 法。最大の成分を選ぶことで 0 除算と桁落ちを避ける古典手法。分岐順は固定で、比較は厳密な `>` のみなので、構成間で分岐が割れない。

```text
trace > 0:                s = sqrt(trace + 1) * 2;  qw = s/4;  qx = (r12 - r21)/s;  qy = (r20 - r02)/s;  qz = (r01 - r10)/s
r00 最大:                 s = sqrt(1 + r00 - r11 - r22) * 2;  qx = s/4;  qw = (r12 - r21)/s;  qy = (r10 + r01)/s;  qz = (r20 + r02)/s
r11 最大 / それ以外:      同様に qy / qz を s/4 として解く
```

制限（コメント）: 鏡映（行列式 < 0）は扱わず、負のスケールのボーンではスケールの符号が落ちる。M60g2 のラグドール生成器がこの関数を共有する。生成器が置く部位の `LocalTransform` は、このシステムがバインドポーズで書く値とビット一致していなければならない（ずれていると生成直後に部位が飛ぶ）。

### 5.3 範囲判定

**`MakePartBoundsPose(b, wm)`**（`shapes::MakePoseFromMatrix` の写し）。ワイヤ表示とレイ判定が同じ答えを見るための唯一の実装。

- `shape` 番号は `PartBounds`（`partboundsshape::kBox = 0`、`kSphere = 1`）と `ShapePose`（`collidershape::kSphere = 0`、`kBox = 1`）で逆。変換はここだけ。
- スケール = 行ベクトル長 `sx, sy, sz`。基底 = 各行をスケールで割ったもの（長さが `1e-8` 以下の行は 0 のまま）。
- 位置 = `center` を行ベクトルとして `wm` でフル変換（`center.x * row1 + center.y * row2 + center.z * row3 + row4`）。`ColliderComponent` と違い center を持つため。
- `identityRot` = 基底が恒等のとき 1（`==` の完全一致）。
- 球の半径 = `halfExtents.x * max(sx, sy, sz)`。箱の半寸法 = `halfExtents.{x,y,z} * s{x,y,z}`。

**`CollectPartCandidates`**（`Raycast` / `Overlap` / `SphereCast` 共通）。

1. `root` が非 null で死んでいれば空。
2. `PartComponent`、`PartBoundsComponent`、`WorldMatrixComponent` を全部持つアーキタイプを走査し、`tag != 0` なら `tag` 一致だけ集める。
3. `entity.index` 昇順に整列（アーキタイプの順序に依存させない = 決定論の土台）。
4. 各候補について、`IsEntityActive` でなければ除外、`root` 配下でなければ除外（親をたどる）、縮退（球の `halfExtents.x <= 0`、箱の 3 辺の最大が 0 以下）なら除外して、`ShapePose` を作る。

**`RaycastParts`。** 候補ごとに `shapes::Raycast` し、`!found || t < out.distance` のときだけ更新する（厳密 `<`）。同じ `t` は低い index が勝つ（物理クエリと同じ流儀）。`dir` は正規化済みの前提。

**`SphereCastParts`。** `radius <= 0` は `RaycastParts`、`maxDist <= 0` は `1e9`。ヒット判定は `PhysicsQueries.cpp` の `SphereCastWorld` の対象 1 件分と同じ式・同じ定数（コメント）。

- 球の部位: 半径を `radius` だけ膨らませた球へのレイが掃引球の解析解。`point = 中心位置 - normal * radius`（元形状の表面点）、`normal` は膨張面の法線。
- 箱の部位: 保守的前進を固定 32 回。`ct`（進んだ距離）から `d = DistanceToShape(pose, p(ct)) - radius`、`d < 1e-4` で `found`、そうでなければ `ct += d`。ヒット後も回数は消化する（分岐を固定回数に保つため）。ヒット位置から `ClosestPointOnShape` で表面点 `q` を取り、`v = p - q`、`|v| < 1e-6`（始点が形状内で縮退）は報告しない。`point = q`、`normal = v / |v|`。
- `hit` は `foundT < bestT` のときだけ更新。昇順走査と厳密 `<` で、同じ `t` は低い index が残る。

**`MakeCapsulePose(p0, p1, r)`。** 軸 = `(p1 - p0) / len`（`by`）、中心 = 中点、`halfSeg = len / 2`。`len < 1e-6` なら球 pose。残りの 2 軸は、軸との直交に最も近い座標軸 `u`（|軸| の成分が最小の軸。同値なら x、y、z の順）から `bx = normalize(axis × u)`、`bz = bx × axis` と決定的に作る。軸は `Shapes.cpp` の `CapsuleSegment` に合わせて `by`。

## 6. 前提と落とし穴

- **部位は source の直子であること。** 直子でないと WARN して追従しない（v1 規約）。緩めるにはワールド行列（前 Tick 値）が必要になり、決定論が脆くなる。
- **`PartFollowSystem` は `LocalTransform`（hash 対象）を書く。** 書く値はポーズ関数の純関数で、前 Tick の WorldMatrix を読まない。`DecomposeRowMajorTRS` を `XMMatrixDecompose` に置き換えるとリプレイが構成間で割れうる。
- **呼び出し順。** `skinningSystem` → `twoBoneIkSystem` → `partFollowSystem` → 物理 → `TransformSystem`（`TickRunner` フェーズ 3.5〜3.6）。ヘッダの「skinningSystem.Update の直後」という記述は、IK 段（`twoBoneIkSystem.Update`）が間に入るので、現在の `TickRunner` の順序とは厳密には一致しない。IK 段は部位追従の入力（`poseIk`）を書く段なので、IK が先に走る現在の順が正しい。
- **編集中は動かさない。** `EngineLoop` の `simulateScripts` ゲートで、Animator と同じ扱い（ヘッダ）。
- **ラグドール作動中は追従しない。** `ragdoll::IsSourceDriven` で二重駆動を避ける。
- **範囲のクエリはワールド行列を読む。** `RaycastParts` などは `WorldMatrixComponent`（前 Tick の `TransformSystem` が書いた値）を使う。シミュレーション中のどの時点で呼ぶかで 1 Tick 古い姿勢になりうる（クエリ側の仕様。未確認）。
- **`FindPart` は兄弟の最初の一致を返す。** 兄弟名の一意化は M48b がエディタ操作時に保証する（ランタイムは保証しない）。
- **`FindPartsByTag` は入れ子プレハブを越える。** 境界で止めたい要求が出たらフラグを additive に足す方針（ヘッダ）。

## 7. テスト

`Parts` / `PartFollowSystem` を直接対象にする SelfTest はこのフォルダに無い。`SkeletonSelfTest.cpp` の (5)（部位ワールド = `jointGlobal * entityWorld` の規約）と (7)（部位の式が人型で正しく立つ）が追従の式を固定する。ラグドール生成器との TRS 分解の共有は、Physics/Ragdoll 側のテストで確認される（未確認）。他の SelfTest の所在は [README.md](README.md) §9。

## 8. 関連

- [README.md](README.md)、[SkinningAndPose.md](SkinningAndPose.md)、[TwoBoneIk.md](TwoBoneIk.md)
- [Physics/Rigid](../Physics/Rigid/README.md)（`shapes::Raycast` / `Overlap`、`ragdoll::IsSourceDriven`）
- [Core/Ecs](../../Core/Ecs/README.md)（`PartComponent`、`HierarchyComponent`、`ForEachInSubtree`）
