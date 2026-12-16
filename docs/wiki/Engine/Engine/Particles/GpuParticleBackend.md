# GpuParticleBackend — GPU パーティクル

| 項目 | 内容 |
|---|---|
| 対象ソース | [`GpuParticleBackend.h`](../../../../../src/Engine/Engine/Particles/GpuParticleBackend.h) / [`.cpp`](../../../../../src/Engine/Engine/Particles/GpuParticleBackend.cpp)、[`GpuAliveEstimator.h`](../../../../../src/Engine/Engine/Particles/GpuAliveEstimator.h) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §7.3、§7.5、[ADR-008](../../../../adr/ADR-008-particle-determinism.md) |
| 確認したコミット | `2863e97` |

[README](README.md) の分割ページ。

## 1. 役割

`ParticleEmitterComponent` を Compute Shader で更新する。粒子の乱数は GPU で作らず、CPU が `Pcg32` から引いた初期値のバッファ（`EmitData`）を GPU が消費する。CPU へは何も読み戻さない（ADR-008）。表示用のベストエフォートであり、ワールドハッシュとスナップショットの対象外である。CPU バックエンドと同じ見た目になるよう、放出コードと各ゲートは CPU 側と同じ純関数（[ParticleCurves.md](ParticleCurves.md)）を通す。

使うシェーダ（`assets/shaders/`）: `particle_emit.cs`（`numthreads(64,1,1)`）、`particle_sim.cs`（`numthreads(256,1,1)`）、`particle_render_gpu`、`particle_sort_setup.cs` / `particle_sort_lds.cs` / `particle_sort_merge.cs`。

## 2. 全体図

```mermaid
flowchart LR
    CPUE["CPU: PlanParticleEmission<br>SampleParticleShape / Pcg32"] -->|"EmitData 48B/粒"| EB["emitBuffer"]
    EB --> EMIT["emit CS<br>dead list から取り出し<br>pool へ書き aliveIn へ追加"]
    EMIT --> SIM["sim CS<br>積分 / 衝突 / 場<br>生存は aliveOut へ圧縮、死亡は dead list へ"]
    SIM --> ARGS["CopyStructureCount<br>→ indirectArgs / counts"]
    ARGS --> SORT["ソート CS 3 本<br>(歪み以外)"]
    SORT --> DRAW["DrawInstancedIndirect"]
    SIM -.->|"寿命のみ記帳"| EST["GpuAliveEstimator<br>表示用の推定"]
```

## 3. 主要な型

### `GpuEmitter`（エミッタ 1 つぶんの GPU 状態。`emitters_` は `owner.index` 昇順）

| メンバー | 型 | 意味 |
|---|---|---|
| `owner` / `capacity` | `EntityID` / `uint32_t` | 持ち主 / プール容量（`GpuEmitterCapacityFor`） |
| `emitAccum` / `ageTicks` | `float` / `int32_t` | CPU 側の放出計画の状態（表示用） |
| `rng` | `Pcg32` | `Seed(desc->seed, e.index * 2 + 1)`。CPU の `pool.rng` のミラー |
| `aliveEst` | `GpuAliveEstimator` | 生存数の推定 |
| `idleTicks` / `gpuIdle` | `int32_t` / `bool` | 「放出 0 かつ推定生存 0」の連続 Tick 数 / この Tick の GPU 作業を省いたか |
| `prevOrigin` / `prevOriginValid` | | 原点履歴。速度継承とサブフレーム補間用 |
| `frozen` | `bool` | owner 非アクティブ。放出計画も推定器の記帳も止める |
| `prewarmed` | `uint32_t` | プリウォーム済み |
| `renderWorld` | `XMFLOAT4X4` | `simulationSpace=1` のとき VS が位置を変換する行列 |
| `bound`, `boundKnown`, `boundStableTicks`, `boundUsable`, `viewCulled` | | 描画用の上界（`ParticleGpuBound`）と視錐台判定の状態 |
| `descCache` | `ParticleEmitterComponent` | `Update` 時のコピー |
| `pool` / `poolUAV` / `poolSRV` | | `GpuParticleData`（48B）の structured buffer |
| `deadList` / `deadUAV` | | 空きスロットの添字。APPEND フラグ |
| `alive[2]` / `aliveUAV[2]` / `aliveSRV[2]` | | 生存添字のピンポン。COUNTER フラグ |
| `aliveCurrent` | `int` | 描画に使う側（直近 sim の出力） |
| `counts` / `countsSRV` | | `[0]=deadCount [1]=aliveInCount [2]=aliveOutCount`。typed `Buffer<uint>` |
| `emitBuffer` / `emitSRV` / `emitCapacity` | | CPU 生成の初期値（動的） |
| `indirectArgs` | | `DrawInstancedIndirect` の引数。初期値 `{4, 0, 0, 0}` |
| `sortCapacity`, `sortValid`, `sortKeys`, `sortIdx`, `sortIdxSRV`, `sortArgs` ほか | | 描画順ソート用。必要になった Tick に遅延確保する |

`GpuParticleData`（48 バイト）は `pos`、`life`、`vel`、`invLife`、`size0`、`rot0`、`rotVel`、`flipU`。`EmitData`（同じく 48 バイト）は `pos`、`life`、`vel`、`size`、`invLife`、`rot0`、`rotVel`、`flipU`。

定数。

| 名前 | 値 | 意味 |
|---|---|---|
| `kGpuIdleGraceTicks` | 8 [Tick] | 空 Dispatch を省くまでの猶予。推定は境界で ±1 Tick ずれるため保守側に取る |
| GPU プール容量 | 1,024〜1,000,000 | `GpuEmitterCapacityFor(maxParticles)` の clamp。48B/粒で最大約 48MB |
| `kParticleFieldFlowSrvSlot` ほか | 3 / 4 / 3 / 4 / 1 / 8 | sim CS が場を読む束縛番号（HLSL の `MYE_PFLD_*` と一致、規則 9 で照合） |

`GpuParticleCB`（368 バイト）、`GpuRenderCB`、`ParticleSortCB` は `.cpp` の無名名前空間にあり、HLSL の cbuffer と 1 バイトも違えてはならない（`static_assert(sizeof(GpuParticleCB) == 368)`）。末尾に追記する形で機能を足してきた（M42追補、M61g、M63a〜e、M96k）。

### `GpuAliveEstimator`

| メンバー | 型 | 意味 |
|---|---|---|
| `deathBuckets_` | `std::map<int32_t, uint32_t>` | 死亡予定 Tick → 個数（昇順 = 満期順） |
| `alive_` | `uint32_t` | バケット合計のミラー |
| `tick_` | `int32_t` | 内部の Tick カウンタ |

`OnEmit(lifeSeconds, dt)` は `k = ceil(life / dt)`（最小 1）を求め、`deathBuckets_[tick_ + k - 1] += 1` と `++alive_`。放出 Tick にも sim が走る（放出 → 更新の順）ので、初回の `life -= dt` は当 Tick に起きる。`EndTick()` は `tick_` 以前のバケットを満期として減算し、`tick_` を進める。`Alive(capacity)` は容量で頭打ちにして返す。

推定がずれる要因はソースのコメントに 3 つ書かれている: dead list 枯渇、`life - dt` の逐次減算と `ceil` の丸め差（境界で ±1 Tick）、`collisionLifeLoss > 0` の早死に。早死には過大推定になるが、過大推定は `StepGpuIdleSkip` の省略を遅らせるだけなので安全側である。

## 4. 主要な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Init(device, shaders)` | CS 5 本（emit、sim、ソート 3 本）と描画シェーダをロード。CB、ブレンド、深度ステート、サンプラを作る。失敗すると `false` |
| `Update(world, dt)` | シェーダが無効なら何もしない。`SyncEmitters` → エミッタごとに凍結判定、上界更新、容量追従、原点と基底、プリウォーム、`RunEmitterTick` → `stats_` 更新 |
| `RunEmitterTick(t, allowIdleSkip)` | 1 Tick ぶんの {放出計画 → `EmitData` 生成 → emit Dispatch → sim Dispatch → 記帳}。戻り値 `false` は「GPU 作業をしなかった」 |
| `CreateEmitterResources(device, em, capacity)` | プール、dead list（0..capacity-1 で初期化）、alive A/B、`counts`、`indirectArgs` を作る。カウンタは UAV を一度バインドして事前初期化（dead = capacity、alive = 0） |
| `SyncEmitters(world, device)` | CPU と同じ意味論。消えたエミッタだけ破棄、新規はアクティブ時のみ作成、非アクティブ化は凍結保持 |
| `SetSceneDepth(...)` | 深度衝突用に前フレームの深度 SRV と行列を保持（`RenderSystem` が呼ぶ。ComPtr 保持） |
| `SetFieldGpu(layers, volumes)` | 場の GPU テクスチャを受け取る（`RenderSystem` が描画のたびに呼ぶ）。`fieldAvailable_` を更新 |
| `EnsureSortResources` / `SortEmittersForDraw` | ソート資源の遅延確保 / 描画前に全エミッタを並べる |
| `MarkCulledEmitters(view, renderOffsetX)` | `viewCulled` を立てる。`view.cullFrustum` が null なら何も落とさない |
| `Render(...)` | §5.4 |

### `RunEmitterTick` の中身

1. `PlanParticleEmission` で希望数を得て、`ClampGpuEmitCount(emit, capacity)` で切る（容量全量まで許可。dead list 枯渇分は emit CS の `deadCount` ガードが捨てる）。
2. 空 Dispatch の回避（`allowIdleSkip` のとき）: `StepGpuIdleSkip(emitCount, aliveEstimate, kGpuIdleGraceTicks, idleTicks)` が真なら GPU 作業を丸ごと省き `gpuIdle = true`。放出計画と推定器は進め続ける。プリウォーム中は判定ごと飛ばす。
3. 粒子ごとに CPU バックエンドと同じ順で RNG を引き、`EmitData` を作る。`aliveEst.OnEmit(lifeInit, dt)` で寿命を記帳する。`invLife` は CPU で作った `1/lifetime` をそのまま渡す。emit CS が `life` から作り直すと、サブフレーム前倒しの分だけ age 曲線がずれて alpha のフェードが CPU と食い違うため。
4. CB（`GpuParticleCB`）を埋めて `simCB_` へ上げる。深度衝突はエミッタの `depthCollision` かつ深度供給済みかつ非ローカル空間のときだけ有効。解析床（`collisionFloor`）は独立のゲートで、ローカル空間では無効。乱流モードは `== 1` のときだけ 1.0 に正規化して渡す（HLSL は `> 0.5f` の閾値比較なので、生値だと不正値で CPU と GPU の分岐が割れる）。
5. `CopyStructureCount` で `counts[0]`（dead）と `counts[1]`（aliveIn）を更新。
6. emit Dispatch（`(emitCount + 63) / 64` グループ）。aliveIn のカウンタを保持（initial count = -1）して追記。
7. sim Dispatch（`(capacity + 255) / 256` グループ）。aliveIn を読み、生存は aliveOut へ圧縮（カウンタを 0 でリセット）、死亡は dead list へ戻す。場を読むエミッタ（`fieldInfluence > 0`、非ローカル、`fieldAvailable_`）のときだけ `BindFieldInputs` で場を張る。
8. `CopyStructureCount` で aliveOut の個数を `indirectArgs`（InstanceCount）と `counts[2]` へ落とし、`aliveCurrent = aliveOut`。`aliveEst.EndTick()`。

## 5. 処理の流れ

### 5.1 dead list / alive list ピンポン

スロットの管理は dead list（空き添字の APPEND/CONSUME バッファ）で行う。放出は dead list から添字を取り出し、`pool` に書いて aliveIn へ追加する。sim は aliveIn の添字を順に読み、生きていれば aliveOut へ追加（圧縮）、寿命が尽きれば dead list へ戻す。次 Tick は aliveIn と aliveOut を入れ替える。CPU へ個数を戻さず、`CopyStructureCount` で GPU 上だけで InstanceCount を確定する。`CopyStructureCount` の宛先は structured buffer にできない（D3D の制約）ので、typed `Buffer<uint>` を使う。

### 5.2 描画順ソート（`SortEmittersForDraw`）

歪み以外（`ParticleNeedsDrawSort`）で、凍結でも空 Dispatch 回避中でもないエミッタが対象。ソート資源は初めて必要になった Tick に確保するので、歪み専用のエミッタは 1 バイトも余分に確保しない。

1. setup CS: ビュー行列の第 3 列との内積でキーを作り、生存数から間接引数（パスごとのグループ数）を書く。
2. ネットワーク: `ParticleSortBuildPasses` が組んだ表のとおり、ブロックソート CS（LDS、2048 要素）→ 全域マージ CS ⇔ ブロック内マージ CS を、`DispatchIndirect` で回す。生存数が 1 ブロック（2048）に収まる間は、最初の 1 本以外はすべて 0 グループで即帰る。
3. 結果の `sortIdxSRV` は alive list と同じ `StructuredBuffer<uint>` で、描画シェーダが同じ t1 を読む。

注意: 引数バッファを UAV に張ったまま `DispatchIndirect` しても読めないので、必ず外す。アルゴリズムの詳細は [ParticleCurves.md](ParticleCurves.md) の「ビットニックソート」。

### 5.3 CPU 描画との共通ゲート

CPU と GPU が同じ 1 本の関数を呼ぶことが、両者の絵が割れないことの機械的な保証になっている。

| 項目 | 共通の関数 |
|---|---|
| 加算か | `ParticleBlendIsAdditive` |
| 並べ替え対象か | `ParticleNeedsDrawSort` |
| 回転 / ストレッチを使うか | `ParticleUsesRotation` / `ParticleUsesStretch` / `ParticleUsesBillboard` |
| フリップブック | `ParticleUsesFlipbook` |
| ライティング | `ParticleLightingMode` |
| 放出消費列 | `ParticleUsesSpawnAttribs`、`SampleParticleShape`、`ParticleSubframeFraction` |
| ローカル空間 | `ParticleIsLocalSpace` |

### 5.4 描画（`Render`）

1. `MarkCulledEmitters` → `SortEmittersForDraw` を描画ループより前に全部済ませる。
2. フォグ、フロクセル、ライティングの共通部を CPU 側と同じ意味で張る。フロクセルは無効でも明示的に `nullptr` を張る（前のビューの SRV が残るのを防ぐ）。
3. エミッタごとに、凍結、`gpuIdle`、`viewCulled`、`blendMode == 2` のどれかなら `continue`。それ以外は、`GpuParticleCB`（描画でも VS が読む中間キー）と `GpuRenderCB`（`emitterWorld`、フォグ、ビルボード）を更新して `DrawInstancedIndirect`。
4. `GpuRenderCB` はローカル空間でエミッタごとに変わるため、エミッタループ内で毎回上げる。ライト CB はビューにつき 1 回。

## 6. 前提と落とし穴

- **ワールドハッシュに載せない**: GPU の状態（`ageTicks`、`prevOrigin`、`rng` など）はミラーであり、ハッシュにもスナップショットにも載らない。`aliveEst` と `Stats().aliveTotal` を sim 状態に使わない。
- **1 フレーム遅れの入力**: sim は Tick で走るため、深度衝突の相手は前フレームの深度、場は直近の描画が上げたテクスチャ。見た目だけのレーン。
- **容量変更**: `maxParticles` が変わるとリソース一式を作り直す。一時オブジェクトで作って成功時だけ `move` で差し替えるので、失敗（VRAM 不足など）しても旧プールは壊れない。既存の粒子は消える。`rng` は保持する。
- **プリウォームの `prewarmed` を立てる位置**: `RunEmitterTick(tick, true)` の前でなければならない。後ろに置くと空 Dispatch 回避の `continue` に食われ、アイドルのたびに先回しが再発火する。
- **凍結と空 Dispatch 回避の違い**: 空 Dispatch 回避は D3D 作業だけ省き、放出計画と推定器の記帳は続ける。凍結は両方止める。混同すると解凍時に放出スケジュールが凍結時間ぶん飛ぶ。
- **描画上界の使用条件**: `ParticleGpuBoundSupported` が偽（乱流、場、速度継承、深度衝突、解析床のいずれか）の記述子は上界を持たず常に描く。上界が変わった Tick から寿命ぶんは、変更前に放出された粒子が残るので判定に使わない（`boundStableTicks` と `ParticleGpuBoundSettleTicks`）。
- **機械照合されない同期箇所**: HLSL の cbuffer レイアウトは `static_assert` で全体サイズだけ検査される。カーブ、カールノイズ、ビルボードの HLSL ミラーはコメント同期で、機械照合はない。両方同時に直すこと。
- **場の影響度の上限**: CPU は `kFieldInfluenceMax`（10）、GPU は `GpuParticleBackend.cpp` で `std::min(desc->fieldInfluence, 10.0f)` と数値を直接書いている。値は一致しているが、定数は共有されていない。
- **既知の乖離**: 飽和後の CPU との粒子集合の割れ、衝突と歪みの GPU/CPU 限定は [README §8](README.md#8-前提と落とし穴)。

## 7. テスト

D3D 実機を必要とする経路（実際の Dispatch と描画）は SelfTest で回せず、golden スクリーンショットの担当である。SelfTest では純関数の側を検査する: (I) `GpuAliveEstimator`、(K) `StepGpuIdleSkip`、(M61f) 容量追従とバースト上限、(N) ビットニックネットワークが `std::sort` と一致、(M99) `ParticleGpuBound`、(B3)(B4) 衝突の座標変換と 5 タップ選択。一覧は [README §9](README.md#9-テスト)。

## 8. 関連

- [README](README.md)、[CpuParticleBackend.md](CpuParticleBackend.md)、[ParticleCurves.md](ParticleCurves.md)
- [Disturbance](../Disturbance/README.md): `DisturbanceFieldGpu` / `DisturbanceVolumeGpu`（`Renderer/Passes/` 側の型）が場を GPU へ渡す
