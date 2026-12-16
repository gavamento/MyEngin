# Collider/ConvexCollision — 凸体の衝突判定（SAT）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ConvexCollision.h`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexCollision.h) / [`ConvexCollision.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexCollision.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) 「Compound colliders and convex hulls (M60e, M60f)」 |
| 確認したコミット | `2863e97` |

名前空間は `mye::convex`。凸包・箱・三角形を同じ形 `convex::Body` にそろえ、1 本の分離軸定理（SAT）に通す。フォルダ全体の入口は [README.md](README.md)。

## 1. 役割

- 凸包（`shape=5`）・箱（`shape=1`）・ワールド三角形を、ワールド空間の頂点と面の支持平面を持つ `convex::Body` に変換する。
- 凸 × 凸の貫通判定（`Collide`）と、接触点を最大 4 点出すマニフォールド（`CollideManifold`）。
- 凸 × 球、凸 × カプセル、点までの符号付き距離、レイ交差。

凸包が絡むペアだけがここへ来る。箱どうしの既存経路には触らない（ヘッダのコメント）。呼び出し元は `Rigid/Shapes.cpp` の `shapes::Collide` / `shapes::CollideManifold` / `shapes::Raycast` / `shapes::DistanceToShape` / `shapes::ClosestPointOnShape` で、ペアごとの振り分けもそこにある。

受け持たないこと。

- 凸包の生成 → [ConvexHull.md](ConvexHull.md)
- 球・箱・カプセルどうしの判定、メッシュ・地形との判定 → `docs/wiki/Engine/Engine/Physics/Rigid/README.md`

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`ConvexCollision.h`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexCollision.h) | `convex::Body` と公開関数の宣言 |
| [`ConvexCollision.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexCollision.cpp) | 位相テーブル、`SatQuery`、`ClipFaceManifold`、符号付き距離、カプセルの黄金分割、レイ |

## 3. 全体図

```mermaid
flowchart TD
    Pose["ShapePose<br>(凸包 / 箱 / 球 / カプセル)"] --> BP["BuildFromPose / BuildFromBox"]
    Tri["ワールド三角形"] --> BT["BuildFromTriangle"]
    BP --> Body["convex::Body<br>ワールド頂点 + 面の支持平面"]
    BT --> Body
    Body --> Sat["SatQuery<br>面軸 a / 面軸 b / 稜線ペア"]
    Sat --> Cd["Collide<br>normal, depth"]
    Sat --> Cm["CollideManifold<br>ClipFaceManifold または稜線 1 点"]
    Body --> Sd["SignedDistance"]
    Sd --> Sph["SphereContact"]
    Sd --> Cap["CapsuleContact / CapsuleManifold<br>(GoldenSegParam)"]
    Body --> Ray["Raycast<br>スラブクリップ"]
```

## 4. 主要な型

### 4.1 `convex::Body`（`ConvexCollision.h`）

SAT 1 回分の入力。毎回スタック上でワールド空間へ展開する（配列は固定長）。

| メンバー | 型 | 意味 |
|---|---|---|
| `topo` | `const ConvexHullData*` | 面と稜線の index 表だけを借りる。頂点座標は使わない。箱と三角形は専用の位相テーブル（`BoxTopology` / `TriangleTopology`）を指す |
| `vertCount` | `int32_t` | 頂点数（`kConvexMaxVerts` 以下） |
| `vx` / `vy` / `vz` | `float[kConvexMaxVerts]` | ワールド頂点 |
| `faceCount` | `int32_t` | 面数（`kConvexMaxFaces` 以下） |
| `fnx` / `fny` / `fnz` | `float[kConvexMaxFaces]` | 面の外向き単位法線（ワールド）。縮退面は零ベクトル |
| `fd` | `float[kConvexMaxFaces]` | 面の支持平面 `n·x = fd` |

面の支持平面は、保存された法線ではなく、ワールド頂点から Newell 法で組み直す（`ComputeFacePlanes`）。非一様スケールでは法線が保存量でないため。縮退した面（Newell のベクトルの二乗長が 1e-20 未満）は法線を零にし、以降の軸テストが法線の二乗長 0.5 未満として自動で飛ばす。

### 4.2 位相テーブル

- `BoxTopology()`: 8 頂点・6 面（`-Z` `+Z` `-Y` `+Y` `-X` `+X`）・12 稜線。単位箱の符号表 `kBoxSign` と対で、巻き順は外から見て CCW。
- `TriangleTopology()`: 3 頂点。三角形は「表裏 2 面の潰れた凸体」で、3 本の稜線はどれも同じ 2 面を共有する。

### 4.3 内部の `Axis`

`SatQuery` の途中結果。`nx, ny, nz`（b→a の法線）、`sep`（分離距離。正は離れている）、`type`（0 = a の面、1 = b の面、2 = 稜線ペア）、`ia` / `ib`（面または稜線の index）。

## 5. 主要な関数

| 関数 | 入力 → 出力 |
|---|---|
| `BuildFromPose(p, out)` | `ShapePose`（`shape=5`）→ `Body`。`p.meshData` を `ConvexHullData*` として読み、頂点に `p.sx/sy/sz` を掛けて基底 `bx/by/bz` で回し `px/py/pz` を足す。凸包が無い・`Valid()` でないとき `false`（呼び出し側は衝突なしに落とす） |
| `BuildFromBox(p, out)` | `ShapePose`（箱）→ 8 頂点の `Body` |
| `BuildFromTriangle(...)` | 3 頂点 → `Body`。スープ（`shape=3/4`）との衝突に使う |
| `Collide(a, b, nx, ny, nz, depth)` | `SatQuery` を呼ぶ。法線は b→a（a を `+normal` へ押し出す）で `shapes::Collide` と同じ規約。`depth = -sep` |
| `CollideManifold(a, b, out)` | `SatQuery` の最良軸の種類で分岐。面軸なら `ClipFaceManifold`、稜線なら 1 点 |
| `SignedDistance(b, p, q, on)` | 点 → 表面までの符号付き距離（内部は負）、表面最近点 `q`、そこでの外向き方向 `on` |
| `SphereContact(b, s, r, ...)` | 凸 × 球。法線は凸→球。`d >= r` なら `false`、`depth = r - d` |
| `CapsuleContact` / `CapsuleManifold` | 凸 × カプセル。法線は凸→カプセル |
| `Raycast(b, o, d, maxDist, ...)` | 全面の平面でスラブクリップ。`dir` は正規化済みであること |

## 6. 処理の流れ

`shapes::CollideManifold` から凸 × 箱が呼ばれたときの流れ。

```mermaid
sequenceDiagram
    participant S as "Shapes.cpp"
    participant C as "convex"
    S->>C: BuildFromPose(凸包)
    S->>C: BuildFromBox(相手)
    S->>C: CollideManifold(a, b, out)
    C->>C: SatQuery(a, b)
    alt 分離している
        C-->>S: false
    else 面軸が最良
        C->>C: ClipFaceManifold(参照面, 入射体)
        C-->>S: out (最大 4 点)
    else 稜線軸が最良
        C->>C: ClosestSegSegLocal
        C-->>S: out (1 点)
    end
```

`shapes::CollideManifold` の `normal` は b→a。`Rigid/Shapes.cpp` は、凸が a 側なら `convex::CollideManifold` の結果をそのまま、凸が b 側なら向きを反転して返す（`Shapes.cpp` のコメント）。

## 7. アルゴリズム解説

### 7.1 分離軸探索（`SatQuery`）

候補の軸は、a の面法線、b の面法線、稜線ペアの外積の順に列挙する。最良軸の更新は strict `>`（同値は先着）で、**面軸が稜線軸に勝つ**。軸の列挙順と更新規則が固定なので、結果は走査順に依らない。

- **面軸。** 面 `f` の外向き法線 `n` に対し、相手の最も深い頂点 `s = Support(b, -n)` を求め、`sep = n·s - d` を測る。`sep > 0` なら分離しているので即 `false`。
- **稜線ペア。** a の稜線と b の稜線のペアごとに、まず Gauss map の枝刈り（`IsMinkowskiFace`、Gregorius）で、2 本の稜線がミンコフスキー差の面を作るときだけ軸候補にする。`bxa` や `dxc` が縮退する潰れた凸体（三角形）では枝刈りせず、通す（通すほうが安全）。
  - 軸 = `d1 × d2`（稜線方向の外積）を正規化する。外積の二乗長が 1e-12 未満（平行な稜線）なら飛ばす。面軸が拾うため。
  - **分離量は投影区間で測る。** a と b の全頂点を軸へ射影し、`sepPlus = minB - maxA` と `sepMinus = minA - maxB` の大きいほうを `sep` にする。定番の `dot(axis, p2 - p1)` は、軸がミンコフスキー差の面法線であることが前提で、枝刈りを外した三角形では誤答して床が消えるため採らない（コメント）。
- 法線の向きは b→a にそろえる。a の面なら `-n`、b の面なら `n`、稜線なら `sepPlus >= sepMinus` のとき `-axis`。
- 軸が 1 本も立たなければ（`out.type < 0`）`false`。

計算量は、面軸が `O((Fa + Fb) × V)`、稜線ペアが `O(Ea × Eb)` のペア判定と、枝刈りを通ったペアごとの `O(Va + Vb)` の射影。頂点数の上限 64 は、この稜線ペアの数を抑えるため（`ConvexHull.h` のコメント）。

### 7.2 接触点の生成（`ClipFaceManifold`）

面軸が最良のとき、その面を参照面、相手を入射体として、Sutherland-Hodgman 法で入射面を切る。`Rigid/Shapes.cpp` の `BoxBoxFaceManifold` と同じ手順・同じ 4 点選択（コメント）。

1. 入射面 = 入射体の面のうち、参照面の法線との内積が最も小さいもの（strict `<`）。
2. 入射面の頂点列を、参照面の各辺が作る側面平面（外向き = `cross(辺方向, 参照面法線)`）で順に切る。多角形の上限は `kMaxPoly`（64）。
3. 参照面より内側（`rd - n·p >= 0`）の点だけを接触点候補にする。深さは `rd - n·p`。
4. 深さの降順で上位 4 点を採る（同値は元の順で先勝ち）。候補が 0 なら、数値縮退として、入射体の `Support(inc, -nx, -ny, -nz)`（引数は SAT の法線）の 1 点に SAT の深さを付けて返す。

稜線が最良のときは、2 本の稜線の最近点（`ClosestSegSegLocal`。`Shapes.cpp` の `ClosestSegSeg` と同じ式）の中点を 1 点だけ返す。

### 7.3 符号付き距離（`SignedDistance`）

- 全面の `n·p - d` の最大 `maxDist` を求める（`MaxPlaneDist`）。
- `maxDist <= 0`（内部）: 最も浅い面（`maxDist` を出した面）へ射影する。向きはその面の外向き法線。
- 外部: 全面の多角形上の最近点（`ClosestOnFace`）のうち最短を採る。凸体なので、表面最近点は必ずどれかの面上にある。面の外へ出た射影は辺へクランプし、全辺を固定順に舐めて最短を採る。距離が 1e-8 以下のときは向きが決まらないので、面法線を使う。

`ClosestOnFace` は面ごとに全辺を見る総当たりで、面数 × 辺数に比例する。

### 7.4 球とカプセル

球とカプセルは SAT に載せず、最近点で解く（ヘッダのコメント）。

- `SphereContact`: `SignedDistance` の距離 `d` が `r` 未満なら接触。`nx, ny, nz` は表面側の外向き方向、`depth = r - d`、接触点は表面最近点 `q`。
- カプセル: 芯の線分上で凸体へ最も食い込む点を、固定 32 回の黄金分割探索（`GoldenSegParam`）で求める。目的関数は「その点の全面平面距離の最大値」で、線分パラメータ `t` について凸。区間 `[0, 1]` を `kInvPhi`（0.6180339887）で分割し、32 回反復した後の `(lo + hi) / 2` を使う。**反復回数は固定** で、収束判定を入れない（決定論を壊すため。コメントの `GoldenSegParamToLocalAabb` と同じ方針）。その点を中心とする球として `SphereContact` を解く。
- `CapsuleManifold` は、さらに線分の両端（`t = 0` と `t = 1`）も球として解き、法線が最初の接触とそろう（内積 > 0.99）ときだけ点を足す。側面接触（芯が面に平行）で 2〜3 点を出す。上限は 4 点、探索点との差が 1e-3 未満の端は飛ばす。判定は `CapsuleBoxManifold` と同じ。

### 7.5 レイ（`Raycast`）

全面の平面でスラブクリップする。各面で `denom = n·dir`、`num = fd - n·o`。

- `|denom| < 1e-8`（平行）: `num < 0`（外側）なら交わらない。
- `denom < 0`（入る側）: `tmin = max(tmin, t)`、その面を `hitFace` に覚える。
- `denom > 0`（出る側）: `tmax = min(tmax, t)`。
- `tmin > tmax` なら `false`。

始点が内部のとき（面を 1 枚も `hitFace` にしない）はヒットとして扱わず `false`。`tmin < 0` または `tmin > maxDist` も `false`。

## 8. 前提と落とし穴

- **決定論。** 軸の列挙順は「a の面 → b の面 → 稜線ペア（a 昇順 × b 昇順）」で固定。最良軸の更新は strict `>`、反復はすべて固定回数。
- **面軸と稜線軸のバイアスは無い。** 稜線軸が面軸を上回るのは、`sep` が厳密に大きいときだけ。
- **容量の上限。** `Body` の配列は `kConvexMaxVerts` / `kConvexMaxFaces` / `kConvexMaxEdges` で固定。`BuildFromPose` は頂点を `kConvexMaxVerts` までで切り、`ComputeFacePlanes` は面を `kConvexMaxFaces` までで切る。上限を超える `ConvexHullData`（`DeserializeConvexHull` が拒否する）は想定していない。
- **`edges` の index。** `SatQuery` は稜線の `f0` / `f1` が `faceCount` 以上のものを飛ばすが、`v0` / `v1` は検査しない。`ConvexHullData` が `BuildConvexHull` かクック blob から来る前提。
- **潰れた凸体（三角形）。** 枝刈りを外すこと、分離量を投影区間で測ること、縮退面の法線を零にすることは、すべて三角形を扱うための処置。
- **非一様スケール。** `BuildFromPose` は頂点へ `sx/sy/sz` を先に掛けてから基底で回す。面の支持平面はそのワールド頂点から組み直すので、スケール後の形と法線が食い違わない。
- **数値縮退の 1 点フォールバック（`candN == 0`）の向き（コードの読み）。** この経路は `Support(inc, -nx, -ny, -nz)` を使う。`nx, ny, nz` は b→a の法線なので、参照面が b 側（`type == 1`）なら入射体 a の最も深い頂点になる。参照面が a 側（`type == 0`）のときは、入射体 b の面に対して反対側の頂点を指すように読める。実際に通るかと挙動は未検証。

## 9. テスト

このフォルダに `ConvexCollision` 専用のテストは無い。`convex::` を直接呼ぶのは `Rigid/Shapes.cpp` だけで、検証は `Rigid/PhysicsSelfTest.cpp` の `convex:` で始まるチェックが担う。

| 固定している性質（`PhysicsSelfTest.cpp` のチェック名より） | 内容 |
|---|---|
| `convex: a hull cube rests on the ground at y~=0.5` | 凸包の立方体が地面に静止する |
| `convex: and settles at the same height as the equivalent box collider` | 同じ形の箱コライダーと同じ高さに落ち着く |
| `convex: the tetrahedron-integrated inertia matches the analytic box` | 四面体積分の慣性が解析値と一致（質量特性は [ConvexHull.md](ConvexHull.md)） |
| `convex: hull rests on a hull floor at y~=0.5` / `convex: the pair reports exactly one contact entry` | 凸 × 凸が静止し、接触エントリが 1 つ |
| `convex: a sphere rests on the hull floor at y~=0.5` / `convex: a capsule rests on the hull floor at y~=1.0` | 凸 × 球、凸 × カプセル |
| `convex: a hull lands on a static triangle mesh` | 凸 × 三角形（`BuildFromTriangle` 経由） |
| `convex: two identical scenes stay bit-identical per tick` | 決定論（同一シーン 2 個が毎 Tick ビット一致） |
| `convex: RaycastWorld hits the hull surface with the right distance/normal` | `convex::Raycast` の距離と法線 |
| `convex: an unresolved hull collides with nothing (falls through)` | 凸包が解決できない（`BuildFromPose` が `false`）とき衝突なし |

これらはチェック名の文言から読んだもので、各テストの手順の細部は確認していない。ほかに `ShapeVolumeWorld` が凸包の体積を行列式でスケールして返すチェックもある。

XPBD の粒子と凸包の接触は `Xpbd/XpbdSelfTest.cpp` の「a rope rests on a convex hull (shape=5)」も固定している。

## 10. 関連

- [README.md](README.md) — Collider フォルダの入口
- [ConvexHull.md](ConvexHull.md) — `ConvexHullData` の生成
- [ColliderLibraries.md](ColliderLibraries.md) — `convexcol::Resolve` による `meshData` の注入元
- Rigid（`shapes::Collide` 系の振り分け、剛体ソルバ）: `docs/wiki/Engine/Engine/Physics/Rigid/README.md`
- Xpbd（粒子 vs 世界の衝突が `shapes::Collide` 経由で凸包も解く）: [../Xpbd/README.md](../Xpbd/README.md)
