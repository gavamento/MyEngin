# CpuParticleBackend — CPU パーティクル

| 項目 | 内容 |
|---|---|
| 対象ソース | [`CpuParticleBackend.h`](../../../../../src/Engine/Engine/Particles/CpuParticleBackend.h) / [`.cpp`](../../../../../src/Engine/Engine/Particles/CpuParticleBackend.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §7.3、[ADR-008](../../../../adr/ADR-008-particle-determinism.md) |
| 確認したコミット | `2863e97` |

[README](README.md) の分割ページ。

## 1. 役割

エミッタ（`ParticleEmitterComponent` と `WorldMatrixComponent` を持つエンティティ）ごとに 1 つのプール `EmitterPool` を持ち、1 Tick ごとに「放出 → 積分 → 消滅」を行う。プールの状態はワールドハッシュとスナップショットの対象である。描画では全エミッタ共有の動的 structured buffer へ粒子を詰めて、ビルボードとして描く。

## 2. 全体図

```mermaid
flowchart TD
    U["Update(world, dt)"] --> S["SyncEmitters<br>owner.index 昇順でプールを増減"]
    S --> P1["段1 直列<br>GetComponent と凍結判定"]
    P1 --> P2["段2 並列 ParallelRanges<br>StepPool をプールごとに実行"]
    P2 --> SUM["pools_ の順に aliveTotal を合算"]
    P2 --> ST["StepPool"]
    ST --> PW["プリウォーム<br>最大 600 Tick 分"]
    PW --> EM["EmitParticles"]
    EM --> SIM["Simulate / SimulateScalar"]
    SIM --> KD["KillDead swap-and-pop"]
    KD --> BD["バウンズ再計算と prevOrigin 更新"]
```

## 3. 主要な型

### `CpuParticleBackend::EmitterPool`

`Pools()` で読み取り、`PoolsForSnapshot()` で SimSnapshot だけが書き換える。

| メンバー | 型 | 意味 | ハッシュ / スナップショット |
|---|---|---|---|
| `owner` | `EntityID` | 持ち主のエミッタ | 対象 |
| `alive` | `uint32_t` | 生存数。SoA の先頭 `alive` 個が有効 | 対象 |
| `emitAccum` | `float` | rate 放出の端数の蓄積 | 対象 |
| `ageTicks` | `int32_t` | 放出ウィンドウ内の経過 Tick（burst / duration / loop 用） | 対象 |
| `rng` | `Pcg32` | エミッタ別の乱数ストリーム | 対象（`State()` / `Inc()`） |
| `prevOrigin` / `prevOriginValid` | `XMFLOAT3` / `uint32_t` | 前 Tick の原点。サブフレーム補間と速度継承の材料。0 = 履歴なし | 対象（スナップショット v5） |
| `prewarmed` | `uint32_t` | 初回 `Update` 済みか。プリウォームの一度きり判定 | 対象 |
| `px, py, pz` | `vector<float>` | 位置 | 対象 |
| `vx, vy, vz` | `vector<float>` | 速度 | 対象 |
| `life` / `invLife` | `vector<float>` | 残り寿命 [秒] / 寿命の逆数 | 対象 |
| `size0` | `vector<float>` | 初期サイズ | 対象 |
| `rot0` / `rotVel` / `flipU` | `vector<float>` | 初期回転角 [rad] / 角速度 [rad/s] / フリップブック開始位相 [0,1)。放出時に決まる不変データ（スナップショット v7） | 対象 |
| `descCache` | `ParticleEmitterComponent` | `Update` 時のコピー。`Render` が World を引かないため | 対象外 |
| `boundsMin/Max`, `maxSize0`, `boundsValid` | | 描画専用バウンズ。復元直後は invalid になり「カリングしない」側へ倒れる | 対象外 |
| `renderSkip` | `bool` | 凍結中は描かない | 対象外 |
| `renderWorld` | `XMFLOAT4X4` | エミッタのワールド行列。`simulationSpace=1` のとき `Render` が位置の変換に使う。復元直後は恒等 | 対象外 |

不変条件。

- `pools_` は `owner.index` 昇順（`SyncEmitters` が毎 Tick ソートする）。
- SoA の 12 本（`px`〜`flipU`）は同じ添字で 1 粒子を表す。本数を増やしたら `EmitParticles` の `resize`、`KillDead` の swap、`WorldHasher`、`SimSnapshot` を同時に直す。
- 描画専用フィールドは `WorldHasher` にもスナップショットにも載せない（両者がフィールドを明示列挙するため、追加してもハッシュ版は変わらない）。

### `CpuParticleBackend` の他のメンバー

| メンバー | 意味 |
|---|---|
| `simd_` | SSE 経路を使うか。既定 `true`。Editor の個人設定から `SetSimdEnabled` で流し込む |
| `fieldState_` | `DisturbanceState*`。`SetFieldSource` が毎 Tick 張り直す。所有しない |
| `stats_` | `ParticleStats` |
| `orderScratch_`, `visScratch_`, `wxScratch_/wyScratch_/wzScratch_` | 描画内だけ有効な作業領域 |
| `instanceBuffer_` ほか | 描画リソース（インスタンス用 structured buffer、CB、ブレンド、サンプラ、ライト CB） |

`ParticleInstance`（`.cpp` 内部）は 48 バイトで、`pos`、`size`、`color`、`age`、`rot`、`stretch`、`flipFrame` を持つ。シェーダの `StructureByteStride` と SRV が 48 バイトを前提にする。CPU は速度の 3 成分を送らず、充填ループでビュー行列を使って「画面角」と「長軸倍率」の 2 スカラへ畳む（64 バイトに広げると 100k 粒子で毎フレーム +1.6MB のアップロードになる、とソースにある）。

## 4. 主要な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Update(world, dt)` | `SyncEmitters` → 直列段でプールごとに `desc` / `WorldMatrixComponent` を取得し、`IsEntityActive` で凍結を判定 → `jobs::System().ParallelRanges(steps.size(), kPoolGrain, ...)` で `StepPool` → `pools_` の順に合算して `stats_` を更新 |
| `SyncEmitters(world)` | 両コンポーネントを持つエンティティを `existing`、そのうちアクティブなものを `active` に集める。`existing` から消えたプールを削除。`active` の新規にだけプールを作り、`rng.Seed(desc->seed, e.index * 2 + 1)` で初期化。最後に `owner.index` 昇順に整列 |
| `StepPool(pool, desc, worldMatrix, dt, world)` | `descCache` / `renderWorld` を更新 → 原点（ローカル空間なら `(0,0,0)`）と基底 `MakeParticleEmitBasis` を作る → プリウォーム → `EmitParticles` → `Simulate` → `KillDead` → バウンズ再計算 → `prevOrigin` / `prewarmed` 更新 |
| `EmitParticles(pool, desc, origin, basis, dt)` | `PlanParticleEmission` で希望数を得る → `maxParticles - alive` で切る（burst 優先）→ SoA を必要なら伸ばす → 粒子ごとに RNG を固定順で引いて SoA へ書く |
| `Simulate(pool, desc, dt, world)` | 加速度 `gravity + wind`、乱流パラメータ `TurbulenceParams`、場の引き込み `FieldPull` を組む。SIMD 条件を満たせば 4-wide、満たさなければ `SimulateScalar` |
| `SimulateScalar(...)` | `[begin, end)` をスカラーで積分。SIMD の端数レーンと、スカラー経路へ落とすプールの本体 |
| `KillDead(pool)` | `life <= 0` の粒子を末尾と入れ替えて削除（swap-and-pop）。入れ替えた要素を再判定するため `i` を進めない |
| `Render(...)` | プール単位のフラスタムカリング → インスタンス充填 → 通常パス → 歪みパス。§6 |
| `Reset()` | `pools_` と `stats_` を空にする |
| `ReleaseGpu()` | D3D オブジェクトだけ手放す。プール（sim 状態）は残す |

## 5. 処理の流れ

### 5.1 放出（`EmitParticles`）

粒子 1 個ぶんの RNG の消費順は固定で、契約である。

1. `SampleParticleShape(desc, pool.rng)`: 方向とオフセット（消費数は `shape` と `emitFrom` の組で決まる。[ParticleCurves.md](ParticleCurves.md)）
2. `speed = Range(speedMin, speedMax)`
3. `lifetime = max(0.01, Range(lifetimeMin, lifetimeMax))`
4. `size = Range(sizeMin, sizeMax)`
5. `ParticleUsesSpawnAttribs(desc)` が真のときだけ `rot0` → `rotVel` → `flipU`（`flipU` は `NextFloat01`）

各機能のゲートは次のとおり。どれも「既定値では演算自体をしない」ことで、`-0.0` が `+0.0` に化ける種類の差まで含めてビット保存している。

| 機能 | ゲート | 動作 |
|---|---|---|
| 放出基底（M61b） | `!basis.identity && !localSpace` | 方向とオフセットへ基底（上 3x3）を適用。RNG は消費しない |
| 速度継承（M61c） | `velocityInheritance != 0 && !localSpace` | `emitterVel = (origin - prevOrigin) / dt` に係数を掛けて速度へ加算 |
| サブフレーム放出（M61c） | `desc.subframeEmission` | `f = ParticleSubframeFraction(n, emit)`。位置を `prevOrigin → origin` の `f` 補間にし、`pos -= vel * f * dt`、`life = lifetime + f * dt`。`invLife` は本来の寿命のまま |
| オフセット | `smp.hasOffset` | false のときは加算しない |

`rot0` / `rotVel` / `flipU` はゲートが off でも必ず書く（0 を書く）。書かないと、死んだ粒子の値がスロットに残り、ハッシュがプールの再利用履歴に依存する。

### 5.2 積分（`Simulate`）

1 粒子の更新は次の順で、スカラーと SIMD で演算列（mul → add）を一致させている。

```
ax = accel.x + turb * (-vz)     // 渦モード (turbulenceMode=0)
ay = accel.y
az = accel.z + turb * vx
vx += ax * dt;  vy += ay * dt;  vz += az * dt
px += vx * dt;  py += vy * dt;  pz += vz * dt   // 半陰的オイラー (更新後の速度で位置を進める)
life -= dt
```

`turbulenceMode == 1` ではノイズ場を使う。`ax = accel.x + turb * curl.x` などで、`curl = EvalCurlNoise(pos * noiseFrequency, ageTicks * dt * noiseSpeed)`。時間は `pool.ageTicks * dt` から作り、実時間は混ぜない。

SIMD 経路に入る条件は `simd_ && pool.alive >= 8 && turbulenceMode != 1 && 場の引き込みなし`。条件を外れるプールは丸ごとスカラーへ落とす。この判定は `desc` と sim 状態だけで決まるので、全構成で同じ結果になる。SIMD は `alive & ~3` 個を 4 粒子ずつ処理し、端数は `SimulateScalar` が引き受ける。

場の引き込み（M96k）は `desc.fieldInfluence > 0` かつ `fieldState_` があり、ローカル空間でないプールだけが行う。`DisturbanceSampleAt(state, world, kNullEntity, pos, out)` で場の流れを引き、`a += influence * (flow - vel)` を足す。`influence` は `kFieldInfluenceMax = 10`（1/s、`Components.cpp` の登録範囲と一致）で頭打ち。2D 層は y 方向の流れを持たないので、`out.vertical` のときだけ y を寄せる。場は読むだけで、World も場の状態も書かない。

### 5.3 凍結とプリウォーム

- **凍結（M61e）**: エンティティは存在するが非アクティブのとき、プールを破棄せず、`EmitParticles` / `Simulate` / `KillDead` / バウンズ / `prevOrigin` のどれも進めない。`rng` も `ageTicks` も不変なのでワールドハッシュも不変。再アクティブ化は凍結の分岐を抜けるだけで、再シードなしに続きから動く。プールの破棄はエンティティまたはコンポーネントが消えたときだけ。
- **プリウォーム（M61e）**: `pool.prewarmed == 0 && prewarmTime > 0 && playing` のとき、`min(600, int(prewarmTime / dt))` 回、`EmitParticles → Simulate → KillDead` を通常処理の前に同じ Tick 内で回す。600 Tick（60 Hz で 10 秒）は誤設定の巨大値が 1 Tick を食い潰さないための上限。`prevOriginValid == 0` のままなので、速度継承とサブフレーム補間は自然に無効になる。`rng`、`ageTicks`、`emitAccum` は普通に進むのでハッシュに乗る。スナップショット復元後は `prewarmed == 1` ごと復元され、再発火しない。

### 5.4 ローカルシミュレーション空間（M61g）

`simulationSpace == 1`（`ParticleIsLocalSpace`）のプールは、SoA をエミッタのローカル座標で持つ。放出原点は常に `(0,0,0)`。エミッタの移動と回転は sim に入らず、描画時に `renderWorld` で位置を変換して全粒子を剛体追従させる。重力や乱流もローカル系のベクトルとして解釈する（エミッタが回ると重力の見た目の向きも回る）。場の引き込み、速度継承、放出基底の適用は無効。実行中に空間を切り替えると生存粒子の座標解釈が変わって絵が跳ぶが、移行処理は書いていない（仕様）。

### 5.5 描画（`Render`）

1. 視錐台は `view.cullFrustum`（非ジッタ。null なら落とさない）。プールごとに `renderSkip`、空、`ParticlePoolVisible` で可視フラグ `visScratch_` を決める。ローカル空間は `TransformAabbToWorld` で保守的なワールド AABB にしてから判定する。拡張量は `ParticleBillboardExpand`。
2. 歪み以外（`ParticleNeedsDrawSort`）は、ビュー空間 z の降順、同値は添字昇順で back-to-front に並べる（`std::sort`、キーは `ParticleAlphaSortViewZ`）。
3. インスタンスを充填する。色は `EvalParticleColor`、サイズは `size0 * EvalParticleSizeScale`、回転は `rot0 + rotVel * elapsed` の閉形式（`ParticleRotationAt`）、ストレッチは `EvalParticleStretchCpu`、フリップブックは `ParticleFlipFrameAt`。
4. CB を埋める。フォグ（`ParticleFogFactor`、`ParticleBlendIsAdditive`）、ソフトフェード、フロクセル、ライティング。ライト CB は 1 ビューにつき 1 回だけ上げる（エミッタごとに変わらないため）。
5. 通常パスを描いた後、`blendMode == 2` のエミッタを歪みバッファへ加算描画する。深度は read-only DSV を使うので、遮蔽された粒子は歪まない。
6. 最後に SRV（深度 t2、フロクセル t3、CSM t4、irradiance t5）を外す。残すと次フレームで別パスが同じテクスチャを UAV / DSV にしたとき D3D が片方を黙って外す。

## 6. 前提と落とし穴

- **並列実行**: `StepPool` はプール間で並列に呼ばれる。World に触れるのは直列段（`GetComponent`、`IsEntityActive`）だけで、並列段は自分のプールのみ書く。場の引き込みは `DisturbanceSampleAt` を並列段から呼ぶので、`DisturbanceState` と World を読み取り専用に保つこと。結果はワーカー数に依存しない。
- **SIMD とスカラーのビット一致**: 浮動小数点は全構成 `/fp:precise`。SIMD は mul と add を別命令にし、スカラーと同じ順にしている。FMA にまとめるとビット一致が崩れる。
- **`KillDead` に SoA を足し忘れない**: `rot0` / `rotVel` / `flipU` を落とすと、粒子が 1 つ死ぬたびに隣へ他人の回転とコマ位置が飛び移る。絵は普通に出るのに合わない壊れ方をするので、気づきにくい（SelfTest の M63a-5 / M63a-6 が検出する）。
- **可視性で sim を止めない**: カリングは描画だけに使う。プールはワールドハッシュ対象なので、カメラの向きで更新を止めると決定論違反になる。
- **描画専用状態の初期値**: `boundsValid` / `renderWorld` はスナップショット復元後に保守側（カリングしない / 恒等）へ戻り、次の `Update` で立て直る。
- **ライティングのゲート**: `lightingMode` が 0 のとき VS も PS もライト関数を呼ばない。「ライト 0 本なら係数 1」ではない（アンビエントが乗って色が動く）。ライトを持たないビュー（アセットプレビュー、SelfTest の手組みビュー）では収集時に 0 へ潰す。0 にしないと全 0 の CB を読んで粒子が真っ黒になる。
- **歪みは CPU 限定**: `particle_distort.hlsl` は `ParticleCB` を手前で切り詰めて宣言するので、ビルボード回転とライティングは歪みに効かない（CB には明示的に 0 を入れる）。

## 7. テスト

[`ParticleSelfTest.cpp`](../../../../../src/Engine/Engine/Particles/ParticleSelfTest.cpp) の節 (C)、(D)、(J)、(L)、(M)、(M1)、(M2)、(M61b-*)、(M61c-*)、(M61g-*)、(M63a-5)、(M63a-6) がこのクラスを直接検査する。内訳は [README §9](README.md#9-テスト)。

## 8. 関連

- [README](README.md)、[GpuParticleBackend.md](GpuParticleBackend.md)、[ParticleCurves.md](ParticleCurves.md)
- [Replay](../Replay/README.md): `HashCpuParticles` と `SimSnapshot` の対応する読み書き
- [Disturbance](../Disturbance/README.md): `DisturbanceSampleAt`
