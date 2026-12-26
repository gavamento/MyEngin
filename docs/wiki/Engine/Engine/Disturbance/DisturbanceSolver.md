# DisturbanceSolver — 1 Tick の計算

| 項目 | 内容 |
|---|---|
| 対象ソース | [`DisturbanceStep.cpp`](../../../../../src/Engine/Engine/Disturbance/DisturbanceStep.cpp)（約 1,900 行）、[`DisturbanceParams.cpp`](../../../../../src/Engine/Engine/Disturbance/DisturbanceParams.cpp) |
| 層 | Engine |
| 関連する仕様 | [ADR-036](../../../../adr/ADR-036-disturbance-field.md) D3〜D7、D15、D19 |
| 確認したコミット | `2863e97` |

[README](README.md) の分割ページ。`DisturbanceStep` の各段の式と性質を書く。関数はすべて `DisturbanceStep.cpp` の無名名前空間にあり、外へ出ているのは `DisturbanceStep` と `DisturbanceSampleAt` だけ。

## 1. 役割

固定 60 Hz の 1 Tick で、場（`DisturbanceSlot`）を更新する。計算方式は Stam の安定流体の簡約である（ADR-036 D4）。

```
源の注入 → 速度の半ラグランジュ移流 → 目標速度への減衰 → 圧力投影 (Jacobi)
        → 濃さの移流 → 静止状態への復元
波紋は別の減衰つき波動方程式。嵩は保存形の移流 + 重力の拡散
```

UE Niagara Fluids の考え方（ADR が公式資料として挙げる）に沿うが、Niagara は GPU で回し、ここは sim 状態なので CPU で回す。

## 2. 全体図

```mermaid
flowchart LR
    subgraph IN["入力 (直列)"]
        SRC["源 EvaluateSource<br>InjectSource"]
        IMP["インパルス InjectImpulse"]
    end
    subgraph FLOW["流れ (行並列)"]
        ADV["AdvectVelocity<br>移流・減衰・上限"]
        PRJ["ProjectVelocity<br>発散 → Jacobi → 勾配"]
    end
    subgraph SCAL["スカラー (行並列)"]
        DEN["AdvectDensity"]
        MASS["BuildSolidMask → DisplaceMass<br>→ AdvectMass → SlumpMass"]
        RLX["RelaxScalars"]
        RIP["StepRipple"]
    end
    SRC --> ADV
    IMP --> ADV
    IMP -.->|"Radial の差分 = 発散源"| PRJ
    ADV --> PRJ --> DEN --> MASS --> RLX --> RIP
```

Volume（3D）は `AdvectVelocity3D` → `ProjectVelocity3D` → `AdvectDensity3D` → `RelaxScalars`。跡、波紋、嵩は持たない。

## 3. 主要な型

`SolverScratch`（`DisturbanceState::solver_`）が作業領域である。状態ではなく、ハッシュにもスナップショットにも入らない。`flowX` / `flowZ` / `flowY`（移流の書き込み先）、`pressureA` / `pressureB`（Jacobi のピンポン）、`divergence`、`zeroRow`（格子外の圧力 0 の行）、`targetRowZ` / `targetRowY`（格子外の目標速度の行）、`density`、`mass`、`massLimit`、`massSolid`、`massPushX` / `massPushZ`、`massKeep`、場ごとの `radialX/Y/Z[4]` と `radialActive[4]`を持つ。

内部の型。

| 型 | 内容 |
|---|---|
| `SourceRow` | 源 1 つ分の ECS 行（`DisturbanceSourceComponent` の値、`WorldMatrix` 16 要素、CharacterController と非 kinematic Rigidbody の速度）。`CollectSources` が entity index 昇順で集める |
| `SourceNow` | 今 Tick の源の位置、速度、`Constant` の流れ、`valid` |
| `Injection` | 源とインパルスに共通の注入 1 件。`FlowKind`（`Uniform` / `Radial` / `Cone`）、`mix`、`speedFactor`、`densityDelta`、`trailDepth`、`ripple` |
| `Obstacle` | 嵩を押しのけるコライダー 1 個（物理と同じ `ShapePose`） |

## 4. 主要な関数

| 関数 | 内容 |
|---|---|
| `MakeRestSlot(world, p)` | 静止状態の新しいスロット。`followTerrain` なら全列の `columnBaseY` を `SampleTerrainHeightWorld` で焼く |
| `EvaluateSource(row)` | 源の位置 = `offset` を `WorldMatrix` で変換、速度 = CharacterController → 非 kinematic Rigidbody → 位置の差分（`prevValid` のとき `(pos - prevPos) * 60`）の順。非有限なら `valid = false` |
| `InjectSource` / `InjectImpulse` | `Injection` を組んで `Inject`（2D）または `Inject3D`（Volume）へ |
| `Inject(s, thickness, in, radialDx, radialDz)` | 範囲内の各マスへ注入。§5.1 |
| `AdvectVelocity` / `AdvectVelocity3D` | §5.2 |
| `ProjectVelocity` / `ProjectVelocity3D` | §5.3 |
| `AdvectDensity` / `AdvectDensity3D` | 投影後の流れで濃さを移流。格子外は `restDensity` |
| `RelaxScalars` | 濃さと跡の復元と範囲の強制。非有限は静止状態へ戻して `true` |
| `BuildSolidMask` / `DisplaceMass` / `AdvectMass` / `SlumpMass` / `ClampMass` | §5.5 |
| `StepRipple` | §5.6 |
| `FollowShift` | §5.7 |
| `WindTarget` / `WindTarget3D` | `PhysicsEnvironment` の風（`windVelocity`）に `windScale` を掛け、長さを `cellSize * 60` で切る。環境が無ければ 0 |

## 5. アルゴリズム解説

### 5.1 注入

範囲 `CellRange` は、影響半径内にセル中心が入りうる添字を格子の内側へ切って返す。各マスについて、距離 `d`（板からの縦のはみ出し `dy` を含む 3D 距離。地形に沿う層は列ごとの基準高さで測る）が半径未満なら、`t = 1 - d / radius`、`w = t²` を重みとする。

```
flow  += a * (u - flow)       a = saturate(w * mix)         // 目標速度 u へ寄せる
ρ     += delta*(1-ρ) (delta>=0) or  delta*ρ (delta<0)       delta = w * speedFactor * densityDelta
τ     += w * trailDepth * (1 - τ)
h, hPrev += pull * (ripple - h)   pull = saturate(w * speedFactor)   // 波紋は目標の高さへ寄せる
```

注入で足し込まず「寄せる」のは、同じ場所への注入が 2 乗で伸びるのを避けるため。`hPrev` も同じだけ寄せるのは、`h` だけ動かすと毎 Tick 速度を与えて目標の何倍にも行き過ぎるため（ソースのコメント）。

`FlowKind`。

- `Uniform`: 目標速度は `flowX, flowZ`（Volume は `flowY` も）。
- `Radial`: 点から外向き。中心（水平距離 < 1e-6）は 0。注入した流れの差分を `radialDx` / `radialDz`（Volume は `radialDy` も）へ加算する。これが投影の発散源になる。
- `Cone`: 軸と `coneCos` から `factor = saturate((cosθ - coneCos) / (1 - coneCos))` を重みへ掛ける。軸の長さが 0 なら何も起きない。

入力の安全策: `LimitInjectionSpeed` が目標速度を `cellSize * 60` に切り（非有限は 0）、半径が非正または位置が非有限なら何も書かない。`QueueImpulse` の段階でも非有限は拒否する。

源（`mode`）: 0 = Moving（速度 = 実測。`speedFactor = min(speed / fullSpeed, 1)`、`fullSpeed <= 0` なら 1）、1 = Constant（`constantVelocity` をエンティティの向きで回して使う。`speedFactor = 1`）。2D の速さは水平成分だけ、Volume は 3D の速さ。

### 5.2 速度の移流（半ラグランジュ）

```
toCells = 1 / (cellSize * 60)             // 速度 [m/s] → 1 Tick に戻るマス数
(fx, fz) = (x - flowX[i] * toCells, z - flowZ[i] * toCells)
v  = Bilinear(flow, fx, fz, 格子外 = 目標速度)
v  = target + (v - target) * velocityKeep      // 目標速度への減衰
|v| > cellSize*60 のとき v を縮めて上限に収める
```

各マスから `-v/60` 戻った点を双線形で引く逆追跡。無条件安定で、大きな時間刻みでも発散しない（半ラグランジュ法の一般的な性質。ソースに記述はない）。非有限の値は 0 に戻して `repaired` を立て、Step の最後に WARN を 1 回出す。`velocityKeep` は音響の `glowKeepPerTick` と同じ「残し率」の流儀で、`exp` を使わない。

3D 版（`AdvectVelocity3D`）は 3 軸の `TriSample` で引き、浮力 `vy += (buoyancy / 60) * (density - restDensity)` を加える（濃さのチャネルがあるとき）。浮力は静止濃度より濃い分だけ上へ加速する。

### 5.3 圧力投影

非圧縮にするため、発散を除く。

1. 発散（中心差分、単位は速度）: `div = ((uE - uW) + (wN - wS)) * 0.5`。格子外の流れは目標速度。
2. Radial の差分があれば、その発散を右辺から引く（`dv -= div(radial差分)`）。爆発の外向きの流れがその Tick の投影で消えないようにする。
3. Jacobi を `pressureIterations` 回（既定 20、上限 64）。圧力は `q = p / cellSize` で持ち（単位は速度で、マスの大きさが式から消える）、毎 Tick 0 から始める。更新式は `q' = ((q[x+2] + q[x-2]) + (q[z+2] + q[z-2])) * 0.25 - div`（幅 2 の 5 点）。格子外の圧力は 0（ディリクレ）。
4. 勾配を引く: `flow -= 中心差分(q) * 0.5`。

幅 2 の 5 点にしたのは、発散と勾配が中心差分なので合成した作用素が 2 マス離れた隣を使うため。隣接 5 点の Jacobi を組むと 64 反復でも発散が 19% 残り、前進 / 後退差分の組は 20 反復で 22% 残ったので、この形を採った（ADR-036 D4、R14）。副作用は、格子が 4 つの部分格子に分かれ、市松模様の圧力成分が減衰しないこと（制限として明記）。

3D は幅 2 の 7 点で `q = (Σ6 近傍 - 4 * div) / 6`。

`pressureIterations == 0` は投影しない。計算量は 1 場あたり O(cells × iterations)。計測は ADR-036 の「計測」に最良の窓で 128×128・全チャネル・20 反復の Step + ハッシュが約 1.2 ms（jobs なし）とある。

### 5.4 濃さ・跡・復元

濃さは投影後の流れで半ラグランジュ移流する（格子外は `restDensity`）。跡は移流しない（復元だけ）。`RelaxScalars` は次の式で、値を `[0,1]` へ強制する。

```
ρ = rest + (ρ - rest) * densityKeep
τ = τ * trailKeep
```

### 5.5 霧の嵩（嵩チャネル、ADR-036 D19）

押しのけた分が縁に盛り上がり、重力で埋まる、を出すためのチャネル。濃さでは出せない理由は、濃さが [0,1] で頭打ち、移流が非保存の半ラグランジュ、戻りが指数回復だから（押しのけた分が消え、縁が盛り上がらない）。濃さの式を変えると既存の場面のハッシュと絵が全部動くので、別チャネルにした。

- **`AdvectMass`**（donor-cell、保存形）: 面の速度 = 両側の流れの平均（格子外は目標速度）、固体のマスに接する面は 0。面を越える量 = クーラン数 × 風上の嵩 × 風上のマスの縮め率。同じ面の量は両側のマスが同じ式から求めるのでビット一致し、総量は面ごとに打ち消し合う。1 マスから出るクーラン数の和が 1 を超えるマスは `massLimit = 1 / 和` で縮める（嵩が負にならない）。格子外は嵩 1 の開いた境界。
- **`SlumpMass`**（重力の広がり）: 多孔質媒体型の拡散。面の量 `G(a, b) = k * (a + b) * (a - b)`、`k = massGravity * 0.5`。`G(a,b) = -G(b,a)` がビットで成り立つので総量を保つ。薄い所ほど流れにくい。`massGravity * 嵩の上限 <= 0.25`（`kMaxMassGravity`）で陽解法が単調になる。戻す項は持たないので、重力 0 なら穴は開いたまま。
- **コライダーの押しのけ**: `CollectObstacles` が `ColliderComponent`（トリガー以外、閉じた体積を持つ基本形と凸包。メッシュ、地形、2D 形状は床や地面になるので除く）と CharacterController のカプセルを entity index 昇順で集める。`BuildSolidMask` が各マスの列の 3 点（層の厚さの 0.25 / 0.5 / 0.75、`kSolidProbe`）を物理の `shapes::DistanceToShape` で調べ、固体のマスと押し出す向き（形の中心から外向き、水平）、残す嵩 `massKeep` を作る。`DisplaceMass` は固体のマスの嵩のうち `massKeep` を超えた分を、1 マス/Tick で外へ押し出す（donor-cell）。固体に接する面は空気の流れと重力の流束を閉じるので、霧は固体へ入らず、重力で固体の中へ埋め戻されない。
- 呼び出し順は `BuildSolidMask` → `DisplaceMass` → `AdvectMass` → `SlumpMass` → `ClampMass`。`ignoreColliders` の場は押しのけをしない。`ClampMass` は `[0, kMaxFogMass]` に切り、非有限は 1 に戻す。
- 1 Tick で嵩が動けるのは 1 マスまで。蹴りを出すには `MyeFieldRadial` を数 Tick 続けて呼ぶ（ADR-036）。

### 5.6 波紋

`h` と `hPrev` の減衰つき 2D 波動方程式の陽解法。

```
courant = min(rippleSpeed / (cellSize * 60), kMaxRippleCourant)
lap     = (hE + hW) + (hN + hS) - 4 * h
next    = (2 * h - hPrev + courant^2 * lap) * rippleKeep
```

格子外の `h` は 0。結果を `[-2, 2]` m に切る。非有限は 0。`hPrev ← h`、`h ← next`、作業領域 ← 古い `hPrev` とポインタを回し、コピーしない。クーラン数の上限 0.7 は 2D の安定条件 `1/√2 ≈ 0.707` 未満という理由（`DisturbanceState.h`）。

### 5.7 追従と地形

`FollowShift` は `followTarget` が生きていれば、その `WorldMatrix` の位置から欲しい原点セルを `OriginCellOf` で求める。差がどれかの軸で `followMargin` 以上のとき、整数セル単位で配列をずらす（`ShiftArray`）。重なる部分は写し、入ってきたマスは静止状態（流れは風の目標速度、濃さは `restDensity`、跡と波紋は 0、嵩は 1）にする。源・インパルスの注入より前に行う。`followTerrain` の列では、入ってきた列だけ `BakeColumnBaseY` で焼き直し、残った列はビット不変。

`BakeColumnBaseY` は列の中心で `SampleTerrainHeightWorld` を呼ぶ。地形が無い列は `baseY`。128×128 全列の焼き込みは作り直しの Step で 1 回、6〜10 ms（ADR-036 の計測）。

### 5.8 読み取り `DisturbanceSampleAt`

`field` が null なら `slots_` を順（entity index 昇順）に見て、`pos` を含む最初の場で返す。2D は、層の帯（`base - thickness` から `base + 2 * max(thickness, columnThickness)`）の中だけ有効。`columnThickness = max(thickness * 嵩, kMinColumnThickness)`（嵩のある層）。密度には高さの形 `p(y)`（板の下端より下は 1、上へ `columnThickness` かけて 0）を掛ける。これは描画の `DfldLayerSigma` と同じ式。Volume は 3 軸とも格子の内側のときだけ、三線形で返す。格子外のマスの値は、流れは風、濃さは `restDensity`、跡と波紋は 0。

## 6. 前提と落とし穴

- **注入は直列、流れ以降は行並列**: 並列段の関数は自分の行のマスだけを書く。作業領域へ書いてから `swap` する形が多い。新しい段を足すときも、「前の配列を読み、自分のマスだけを書く」を守る。
- **スロットの参照**: 個数が同じなら要素を入れ替えるだけで確保先を動かさない。スロットへのポインタや参照を Step の外へ持ち出さない。
- **Radial の発散源は場ごと**: `radialActive[f]` が偽の場は配列を触らない。キューに Radial が無い Tick は発散源の計算も走らない。
- **Volume の追加は 2D の関数を変えない**: 3D のソルバは別関数で、2D の 1 ビットも変えないために 2D の関数に手を入れていない（ソースのコメント）。
- **嵩チャネルは GroundLayer だけ**: `SanitizeField` が Volume では濃さ以外のビットを落とし、`Read` も不正な組み合わせを拒否する。
- **`DisturbanceSampleAt` はコンポーネントを引く**: 静止時の濃さと層の厚さはコンポーネントから引くので `world` が要る。粒子の CPU ワーカーから呼ぶため、World を書き換えない。

## 7. テスト

[README §9](README.md#9-テスト)。ソルバの断言は `SolverChecks`（投影後の発散、渦の符号、風）、嵩は `RunDisturbanceMassTests`、追従は `RunDisturbanceFollowTests`、地形は `RunDisturbanceTerrainTests`。

## 8. 関連

- [README](README.md)、[ADR-036](../../../../adr/ADR-036-disturbance-field.md)
- [Particles](../Particles/README.md): `AddFieldPull`
