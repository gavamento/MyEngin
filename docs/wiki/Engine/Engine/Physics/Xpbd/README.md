# Physics/Xpbd — XPBD 変形体（ロープ）の粒子池とソルバ

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Physics/Xpbd/`](../../../../../../src/Engine/Engine/Physics/Xpbd/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) §5.4（XPBD は並列化しない対象）、§12.3（M60′ の進捗）、「Deliberate non-goals of the joint track (M60)」（compliance の経緯） |
| 確認したコミット | `2863e97` |

## 1. 役割

XPBD（Extended Position-Based Dynamics）で動く変形体の状態と、その拘束射影を受け持つ。現状の実体は**ロープ**（`RopeComponent`）だけで、`PoolKind` に `Cloth` / `SoftBody` の値はあるが、それらの池を組む処理はこのフォルダに無い。

- `XpbdBackend`: 粒子の池。ECS の外に置く sim 状態。`Sync` がコンポーネントの有無から池を作り、破棄する。
- `xpbd::Predict` / `xpbd::Solve` / `xpbd::CollectContacts`: 位置予測、拘束の射影、粒子と世界の接触。
- ロープの終端と剛体の双方向連成（`AttachContext`）。

受け持たないこと。

- サブステップのループ、剛体の積分、剛体の側への補正の適用、眠った剛体の起床判定 → `PhysicsSystem::Update`（`docs/wiki/Engine/Engine/Physics/Rigid/README.md`）。`Predict` と `Solve` はそこから呼ばれる。
- 粒子と形状の判定そのもの。`shapes::Collide`（球 vs 全形状）を使う → [../Collider/README.md](../Collider/README.md)
- 状態のハッシュ化と snapshot への書き込み。`WorldHasher.cpp` の `HashXpbdPools` と `SimSnapshot.cpp` の `WriteXpbd` / `ReadXpbd` が持つ → `docs/wiki/Engine/Engine/Replay/README.md`

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`XpbdBackend.h`](../../../../../../src/Engine/Engine/Physics/Xpbd/XpbdBackend.h) | `XpbdBackend`、`Pool`、`PoolKind` |
| [`XpbdBackend.cpp`](../../../../../../src/Engine/Engine/Physics/Xpbd/XpbdBackend.cpp) | `Sync`（池の生成・破棄・組み直し、始端ピンの追従）、`BuildRopePool` |
| [`XpbdSolver.h`](../../../../../../src/Engine/Engine/Physics/Xpbd/XpbdSolver.h) | `xpbd::` の宣言、`AttachContext`、`WorldShape`、`ParticleContact`、定数 |
| [`XpbdSolver.cpp`](../../../../../../src/Engine/Engine/Physics/Xpbd/XpbdSolver.cpp) | `Predict`、`CollectContacts`、`Solve` |
| [`XpbdSelfTest.h`](../../../../../../src/Engine/Engine/Physics/Xpbd/XpbdSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Xpbd/XpbdSelfTest.cpp) | 3 点セット契約・ソルバ・連成・接触の回帰テスト `RunXpbdSelfTest` |

## 3. 全体図

```mermaid
flowchart TD
    RC["RopeComponent<br>(ECS)"] -->|"毎 Tick"| Sync["XpbdBackend::Sync"]
    Sync --> Pool["Pool (SoA)<br>px py pz / vx vy vz / prev / invMass<br>ca cb rest / attach*"]
    subgraph sub["PhysicsSystem のサブステップ (h = dt / substeps)"]
        Pred["xpbd::Predict"] --> Rigid["剛体ソルバ / 位置補正"]
        Rigid --> Col["xpbd::CollectContacts"]
        Col --> Solve["xpbd::Solve<br>距離 → アタッチ → 接触 → 摩擦 → 速度確定"]
    end
    Pool --> Pred
    Solve --> Pool
    Solve -->|"outD / outT を速度へ"| RB["剛体の速度"]
    Pool --> Hash["HashXpbdPools"]
    Pool --> Snap["SimSnapshot<br>WriteXpbd / ReadXpbd"]
```

## 4. 主要な型

### 4.1 `XpbdBackend::Pool`（`XpbdBackend.h`）

1 コンポーネント = 1 池。粒子は SoA で、**全メンバーがハッシュと snapshot の対象**。

| メンバー | 型 | 意味 |
|---|---|---|
| `owner` | `EntityID` | 持ち主（`RopeComponent` を持つエンティティ） |
| `kind` | `uint32_t` | `PoolKind`（`Rope` = 0、`Cloth` = 1、`SoftBody` = 2）。blob に生バイトで書くので enum にしない。値の変更・並べ替えは不可（追加は末尾） |
| `px`, `py`, `pz` | `std::vector<float>` | 粒子位置（ワールド） |
| `vx`, `vy`, `vz` | `std::vector<float>` | 粒子速度 |
| `prevX`, `prevY`, `prevZ` | `std::vector<float>` | サブステップ冒頭の位置（速度更新用） |
| `invMass` | `std::vector<float>` | 逆質量。0 はピン留め |
| `ca`, `cb` | `std::vector<uint32_t>` | 距離拘束が結ぶ粒子 index のペア |
| `rest` | `std::vector<float>` | 自然長。塑性（M60'l）が書き換える設計なので、導出値ではなく状態 |
| `attachValid` | `uint32_t` | 終端アタッチの焼き込み済みフラグ（0 / 1） |
| `attachLx`, `attachLy`, `attachLz` | `float` | 接続先剛体の質量中心系で表した、末尾粒子の位置（COM → アンカー） |

`XpbdBackend` 自身は `std::vector<Pool> pools_` だけを持つ。`owner.index` 昇順を常に保つ。

### 4.2 `xpbd::AttachContext`（`XpbdSolver.h`）

「末尾粒子 ↔ 剛体のアンカー点」の距離 0 拘束を、距離拘束と同じ反復ループへ混ぜるための、剛体側の見え方。

| メンバー | 型 | 意味 |
|---|---|---|
| `particle` | `uint32_t` | 池内の粒子 index（ロープは末尾） |
| `ax`, `ay`, `az` | `float` | アンカーの予測ワールド位置 |
| `rx`, `ry`, `rz` | `float` | COM（予測）→ アンカー（予測）のワールド腕 |
| `invMass` | `float` | 剛体の線形逆質量 |
| `invI` | `float[3][3]` | 剛体のワールド逆慣性。`freezeRot` なら零行列 |
| `outDx`, `outDy`, `outDz` | `float` | 蓄積した COM 並進補正 |
| `outTx`, `outTy`, `outTz` | `float` | 蓄積した回転ベクトル |
| `outAbsCorr` | `float` | アタッチ行が粒子側へ適用した補正量の総和 `Σ(w_p·|dλ|)` [m]。眠った剛体の起床判定用 |

### 4.3 `xpbd::WorldShape` / `xpbd::ParticleContact`

| 型 | メンバー | 意味 |
|---|---|---|
| `WorldShape` | `pose` | `ShapePose`。サブステップごとに剛体から組む |
| | `minX..maxZ` | `shapes::ComputeAabb`。候補の絞り込み用 |
| | `muS`, `muK` | 静止・動摩擦係数（矯正済み） |
| | `entity` | 持ち主の剛体。池ごとの除外判定に使う |
| `ParticleContact` | `particle` | 粒子 index |
| | `nx, ny, nz` | 形状 → 粒子（粒子を押し出す向き） |
| | `planeD` | 拘束 `C = n·x - planeD >= 0` |
| | `muS`, `muK` | 摩擦係数 |
| | `pushed` | 反復中に法線方向へ押した総量 [m]。摩擦の上限 `μ·pushed` に使う |

`ParticleContact` はサブステップ内のスクラッチで、sim 状態ではない（毎サブステップ、位置から純関数で作り直す）。

### 4.4 定数

| 定数 | 値 | 意味 |
|---|---|---|
| `xpbd::kIterations` | 8 | 拘束射影の固定反復回数。収束判定で早期終了しない |
| `xpbd::kContactMargin` | 0.02 [m] | 予測位置で `r + これ` 以内なら接触平面を作る先読み距離 |
| `kXpbdAttachWakeSlop`（`PhysicsSystem.cpp`） | 0.005 [m] | `outAbsCorr` がこれを超えたら眠った剛体を起こす。吊り下げ静止でも毎サブステップ `g·h²`（約 2.7 mm）の補正が入るので、それより小さくしない |

### 4.5 `RopeComponent`（`Core/Ecs/Components.h`、TypeId 44）

オーサリングだけを持つ。状態は池にある。

| メンバー | 既定 | 意味 |
|---|---|---|
| `segmentCount` | 16 | 距離拘束の本数。粒子は +1 個。**変更すると池が組み直される** |
| `length` | 4.0 [m] | 全長。生成時に均等割りして `rest` へ焼く |
| `radius` | 0.05 [m] | 粒子の衝突半径 |
| `mass` | 1.0 [kg] | 全質量。粒子へ均等割り（生成時） |
| `compliance` | 0.0 | XPBD の compliance = 1/k [m/N]。0 は伸びない |
| `damping` | 0.0 | 毎 Tick の速度減衰率（`Rigidbody.linearDamping` と同じ規約） |
| `attachStart` | `true` | 先頭粒子をエンティティの位置へピンし、毎 Tick 追従させる |
| `attachEnd` | `false` | 末尾粒子を生成時のワールド位置へピンする |
| `connectedEntity` | null | 末尾の接続先の剛体 |

生成時に焼き込まれるのは `length`、`mass`、ピン。ライブ編集が効くのは `compliance`、`damping`、`radius`、`connectedEntity` のように、ソルバが毎 Tick コンポーネントから読むもの。

## 5. 主要な関数

### 5.1 `XpbdBackend::Sync(world)`

- 入力: `World`。処理: `RopeComponent` と `LocalTransform` を持つ有効なエンティティを集め、`index` 昇順に整列する。既存の池（これも昇順）と 2 ポインタで突き合わせる。
  - 対応する池があり、`owner` の `index` と `generation` が一致し、粒子数が `segmentCount + 1`（`SanitizedSegments` で 1〜256 に矯正）と同じなら、池を引き継ぐ。
  - それ以外は `BuildRopePool` で組み直す。コンポーネントが消えた池は捨てる。
  - `attachStart` で `invMass[0] == 0` の池は、先頭粒子の位置をエンティティのワールド位置へ上書きする。ここが始端ピンの唯一の駆動点。
- 組み直しの条件は「粒子数の不一致」（と `owner` の不一致）だけ。値の一致まで見ると、snapshot の復元直後の `Sync` が復元された池を壊すため。
- 呼び出し元: `PhysicsSystem::Update` の先頭。剛体の存在ゲートより前に置く。布だけのシーン（剛体ゼロ）でも池が同期される必要があるため。

### 5.2 `BuildRopePool`（`XpbdBackend.cpp`、内部）

エンティティのワールド姿勢のローカル `-Y` へ、`length` を均等割りした直線に粒子を並べる。粒子質量は `mass / n`（`n = segCount + 1`）、`invMass = n / mass`。`length` は 0.001 以上、`mass` は 0.0001 以上に矯正する。`attachStart` / `attachEnd` の粒子は `invMass = 0`。拘束 `i` は粒子 `i` と `i + 1` を結び、`rest = length / segCount`。

### 5.3 `xpbd::Predict(pool, g, h, applyDamping, damping)`

重力 → （最初のサブステップだけ）減衰 → `prev` の退避 → 位置予測。

- `invMass > 0` の粒子だけ、`v += g·h`、減衰 `v *= max(1 - damping, 0)` を適用する。`damping > 0` の判定は NaN の堰も兼ねる。
- `prev` はピンも含めて退避する。ピンは `v = 0` で `x` が動かないので、`Solve` の `v = (x - prev)/h` が自然に 0 を返す。
- 位置 `x += v·h`。

減衰は毎 Tick の率なので、`applyDamping` は `sub == 0` のときだけ真。サブステップごとに掛けると N 乗になる。

### 5.4 `xpbd::CollectContacts(pool, radius, shapes, exclude0, exclude1, out)`

粒子を半径 `r` の球として、世界の形状との接触平面を集める。

1. `radius` の NaN と負を 0 に矯正し、`reach = r + kContactMargin`。
2. 池全体の AABB に掛からない形状を先に間引く。`exclude0`（池の持ち主）と `exclude1`（アタッチ先）の剛体は除く。ロープがぶら下がっている箱そのものに押し出されて暴れるのを防ぐ（関節の `disableCollision` と同じ理屈）。
3. `invMass > 0` の粒子ごとに、残った形状へ、半径 `reach` の球として `shapes::Collide` を当てる。法線は b→a = 形状 → 粒子。
4. `planeD = n·x + (depth - kContactMargin)`。膨らませた球の貫通 `depth` から先読み分を引くと、真の貫通 = `r - 表面距離` になる。

順序は（粒子 index、形状 index）の昇順で固定。

### 5.5 `xpbd::Solve(pool, compliance, h, lambdaScratch, attach, contacts)`

`kIterations` 回、次の順で射影する。最後に摩擦を掛け、速度を確定する（詳細は [7. アルゴリズム解説](#7-アルゴリズム解説)）。

1. 距離拘束を拘束 index 昇順に射影する。
2. `attach` があれば、アタッチ行を射影する（鎖の全行の後）。
3. `contacts` があれば、接触平面を射影する（反復の出口で貫通が残らない側を優先）。

全部 `nullptr` / 空で、`m == 0` なら即 return。`attach` と `contacts` が空のときは、従来（距離拘束だけ）とビット同一。

### 5.6 `PhysicsSystem::Update` 側の配線

呼び出し順（`PhysicsSystem.cpp`）。

1. Tick の頭: `xpbd->Sync(world)`、池ごとの `RopeComponent*`（`xpbdParams`）を引く。
2. アタッチの解決: `connectedEntity` が生きていて剛体なら、`bodies` の添字を引く。`attachValid == 0` なら、末尾粒子の現在位置を COM 系ローカルへ焼く（`L = R⁻¹·(p_end - com)`）。相手が消えるか剛体でなくなれば `attachValid = 0` に戻す。
3. サブステップごと（`h = dt / substeps`。環境がなければ `substeps = 1`）:
   1. 剛体の速度積分の直後に `xpbd::Predict`。
   2. 剛体ソルバと位置補正の後に、世界の形状（`b.solid` かつレイヤー判定を通る剛体の形状。粒子はレイヤー 0・全マスク扱い）を並べ、池ごとに `CollectContacts` → `Solve`。アタッチがあれば `AttachContext` を組んで渡す。
   3. 剛体側へは、`outDx / h` を並進速度へ、`outTx / h` を角速度へ足して返す（位置へは書かない）。眠った剛体は `outAbsCorr > kXpbdAttachWakeSlop` で `wakeBody`。
4. その後に CCD と位置積分が続く。

## 6. 処理の流れ

サブステップ 1 回分（池 1 つ、アタッチあり）。

```mermaid
sequenceDiagram
    participant P as "PhysicsSystem"
    participant X as "xpbd"
    participant B as "剛体 Body"
    P->>X: Predict(pool, g, h, sub == 0, damping)
    P->>B: 剛体の速度積分 / 接触解決 / 位置補正
    P->>P: 世界の形状 xpbdShapes を並べる
    P->>X: CollectContacts(pool, radius, shapes, owner, attachBody)
    P->>P: AttachContext を組む<br>(予測 COM / 予測姿勢 / 腕 r / invMass / invI)
    P->>X: Solve(pool, compliance, h, λ, ctx, contacts)
    X-->>P: ctx.outD / outT / outAbsCorr
    P->>B: v += outD / h、ω += outT / h
    P->>B: 眠っていて outAbsCorr が大きければ wakeBody
```

## 7. アルゴリズム解説

### 7.1 XPBD の距離拘束

拘束は `C = |x_a - x_b| - rest`。`α̃ = compliance / h²`（`compliance > 0` でなければ 0）。各反復で、法線 `n = (x_a - x_b) / len` に対し、

```text
Δλ = (-C - α̃·λ) / (w_a + w_b + α̃)
λ += Δλ
x_a += n · w_a · Δλ
x_b -= n · w_b · Δλ
```

`λ`（`lambdaScratch`）はサブステップ内でだけ蓄積し、サブステップをまたいで持ち越さない（XPBD の標準形）。`lambdaScratch` は呼び出し側が使い回すスクラッチで、sim 状態ではない。両端がピンの拘束（`w_a + w_b <= 0`）と、完全に重なった粒子（`len < 1e-9`）は飛ばす。

最後に `v = (x - prev) / h` で速度を確定する。

計算量は、1 サブステップあたり `kIterations × (拘束数 + 接触数)`。拘束はチェーン順に逐次（Gauss-Seidel）で解く。

### 7.2 終端アタッチ（粒子 ↔ 剛体の連成）

距離 0 の拘束（`rest = 0`、`α̃ = 0` の剛結合）として、距離拘束の後に同じ反復ループで解く。

- 剛体側の逆質量は `w_b = invM + (r×n)·I⁻¹(r×n)`。反復ごとにその場で組む。
- 腕 `r` は反復中は固定。アンカー位置は、蓄積補正 `outD + outT × r` で追従させる（しないと補正を重ね掛けする）。
- `Δλ = -len / (w_p + w_b)`。粒子は `n · w_p · Δλ` だけ動く。剛体側は適用せず、`outD -= n · invM · Δλ`、`outT -= I⁻¹(r×n) · Δλ` と蓄積する。適用は呼び側が `v += outD / h`、`ω += outT / h` として速度へ返す。**位置へも書くと二重適用になる。**
- `ax, ay, az` は、そのサブステップの位置積分後を先取りした予測位置で渡す。現在位置だと連成が 1 サブステップ遅れる。眠り・静的・kinematic は `invMass = 0` と零の `invI` で、不動のピンになる。`invI` は眠り中に古い値が残りうるので、`invMass` でゲートする。
- アンカーと粒子が一致していれば `len < 1e-9` で何もしない。ここでは完全重合は収束そのものなので、距離拘束の重合スキップとは意味が違う。

### 7.3 粒子 vs 世界の接触と摩擦

- **接触平面。** サブステップごとに、`Solve` の直前に 1 回だけ集め、反復中は平面 `n·x >= planeD` として射影する（PBD の標準形）。`XpbdSolver.h` のコメントは「サブステップ冒頭（位置予測の直後）」と書くが、`PhysicsSystem.cpp` では、粒子の予測位置と、剛体の接触解決・位置補正の後の剛体 pose を使って集めている。反復中に形状判定を引き直さないので、コストが粒子数 × 反復に比例せず、反復ごとに法線が飛ばない。予測位置で離れていても、反復中に距離拘束が押し込む分は `kContactMargin` の先読みで拾う。
- **射影。** `C = n·x - planeD`。`C >= 0`（不等式拘束なので離れていれば）何もしない。`C < 0` なら `x -= n·C`、`pushed -= C`。相手は不動（重み 0）として扱うので、`Δλ = -C/w` で、粒子の移動は `w` に依らず `-C·n`。剛体へ力を返さない（片方向。計画では M60'f）。
- **摩擦。** 反復の後・速度確定の前に、Macklin 2014（Unified Particle Physics）の式を、履歴を持たない位置ベースで適用する。接線変位 `Δx_t` を、`tLen < μs · pushed` なら全部、そうでなければ `μk · pushed / tLen`（上限 1）の割合で打ち消す。押していない接触（`pushed == 0`）は何もしない。アンカーの履歴を持たないので、sim 状態は増えない。

形状判定は `shapes::Collide` をそのまま使う。球 vs メッシュ・地形・凸包を既に解く（メッシュ・地形は最深の三角形 1 枚）ので、`Shapes.cpp` 内部の関数の公開は不要だった（`XpbdSolver.h` のコメント）。

## 8. 前提と落とし穴

- **sim 状態は 3 点セットで運ぶ。** 池（`XpbdBackend`）、ハッシュ節（`WorldHasher.cpp` の `HashXpbdPools`）、snapshot 節（`SimSnapshot.cpp` の `WriteXpbd` / `ReadXpbd`）。片方だけ足すと、リプレイは通るのに巻き戻しで割れる。`Pool` のメンバーを足したら、3 か所を同時に直し、`kSimSnapshotVersion`（現在 82）も上げる。
- **ECS の外に置く理由。** 粒子数がオーサリング依存で可変で、コンポーネントに置けない（`XpbdBackend.h`）。
- **導出値と状態の区別。** `compliance` と `damping` は毎 Tick コンポーネントから読む導出値で、池に置かない。`rest` と `attach*` は状態。アタッチの焼き込みを毎 Tick 引き直すとドリフトし、snapshot 復元後の再シムも割れる。
- **決定論。** 全て scalar `float`、固定反復、固定順（拘束 index 昇順、接触は粒子・形状の昇順）。早期終了しない。`Sync` は `owner.index` 昇順を維持する（ハッシュと blob の畳み込み順）。
- **値の堰。** `compliance`、`damping`、`radius` は JSON 経由で何でも入りうるので、`> 0` 判定で NaN と負を使う直前に堰き止める。
- **空の池は無害。** 池が空の構成は、ハッシュを 1 ビットも動かさず、snapshot の blob も、`refs` に池がない構成と同一になる（テストで固定）。
- **Tick とシーン遷移。** シーン遷移では `TickRunner.cpp` の `ResetSimCarryState` が `XpbdBackend::Reset` を呼び、旧シーンの池を捨てる。
- **`segmentCount` の編集は池を捨てる。** 粒子の状態は初期配置へ戻る。`length` / `mass` / ピンの編集は反映されない。
- **終端ピン。** `attachEnd` は生成時のワールド位置に留まる。`connectedEntity` を剛体に解決できた場合は、剛体のアタッチが連成として働く。
- **剛体側の補正は速度へだけ。** `Solve` が返す `outD` / `outT` を位置へも適用してはならない。
- **塑性は未実装。** `Pool::rest` のコメントは「塑性（M60'l）が書き換える」と書くが、`src/` で `塑性` を含むのは `XpbdBackend.h` と `WorldHasher.cpp` だけで、`rest` を書き換えるコードは見つからなかった。
- **仕様書との食い違い。** `engine_spec.md` §12.3 は「M60′ e-n は停止中。粒子と世界の衝突などは未着手」と書くが、実装には粒子と世界の接触と摩擦（`CollectContacts`、`Solve` の接触・摩擦、M60'e）があり、テストもある。仕様書の記述が古いと思われる。

## 9. テスト

`RunXpbdSelfTest`（`XpbdSelfTest.cpp`）。D3D もウィンドウも作らない。スイート名は `xpbd`（`SelfTestSuites.cpp`、Fast 層）。

| 節 | 固定している性質 |
|---|---|
| 3 点セット（M60'b） | 空の池を配線しても既存ハッシュが 1 ビットも動かない。池の全フィールドが被覆に入る（変異で必ず割れる）。snapshot の往復がビット同一で、池の形が復元される。blob のレイアウトが `refs` の構成に依らない。`refs` に池がない構成は節を読み捨てる |
| ソルバ（M60'c） | 吊り下げの静的伸びが `compliance × m × g`（減衰込み）に 10% 以内で一致。`compliance = 0` は伸びない。snapshot 復元 → 再シムが同じハッシュに着地。振り子がエネルギーを湧かせない。始端ピンの追従。`Sync` の生成・`segmentCount` 変更での組み直し・コンポーネント削除での破棄 |
| 終端アタッチ（M60'd） | 末端が解決して焼き込まれる。静的張力が吊った剛体の重さに一致。接続先を外すと焼き込みが消え、剛体が自由落下する（1 秒で `dv = -g`）。解析周期の振り子。オフセットしたアンカーの真下に落ち着き、箱が回転する（トルク連成）。吊り下げ静止で剛体が眠り、ロープを引くと起きて引き上げられる。生きたアタッチの snapshot 往復と再シム |
| 粒子 vs 世界（M60'e） | 箱の床・球・カプセルに沈まない。メッシュ（`shape=3`）・地形（`shape=4`）・凸包（`shape=5`）の上で静止する。30 度の斜面で、低摩擦は `g(sin - μ cos)` 程度で滑り、高摩擦は止まる。持ち主自身のコライダーは押し出さない。マスクが粒子（レイヤー 0）を除く床はすり抜ける。滑走中の snapshot 往復と再シム |

## 10. 関連

- [../README.md](../README.md) — Physics の入口
- [../Rigid/README.md](../Rigid/README.md) — `PhysicsSystem::Update`、サブステップ、剛体、眠りと起床
- [../Collider/README.md](../Collider/README.md) — 粒子との判定に使う形状（`shapes::Collide` が使う凸包・メッシュなど）
- `docs/wiki/Engine/Engine/Replay/README.md` — `HashXpbdPools`、`SimSnapshot`
- `docs/history/physics-replay.md` — 設計の背景（ソースのコメントが参照している）
