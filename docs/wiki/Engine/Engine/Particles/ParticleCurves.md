# ParticleCurves — 両バックエンドが共有する純関数

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ParticleCurves.h`](../../../../../src/Engine/Engine/Particles/ParticleCurves.h)（ヘッダのみ、約 1,100 行） |
| 層 | Engine（D3D 非依存） |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §7.5、[ADR-008](../../../../adr/ADR-008-particle-determinism.md) |
| 確認したコミット | `2863e97` |

[README](README.md) の分割ページ。

## 1. 役割

CPU / GPU バックエンドと SelfTest が同じ式を使うための純関数の集まり。次の 3 つの目的がある。

1. **決定論の核**: 放出計画（`PlanParticleEmission`）と形状サンプリング（`SampleParticleShape`）は RNG 消費列の正本。
2. **CPU / GPU のパリティ**: 判定（ゲート）を 1 本にして、両バックエンドが同じ関数を呼ぶ。HLSL 側には同じ式のコメント同期ミラーがあるが、**機械照合は無い**もの（カーブ、カールノイズ、ビルボード、フリップブック、衝突）が多い。変更時は C++ と HLSL を同時に直す。機械照合があるのはソート定数（`kParticleSortBlock` と HLSL の `MYE_PARTICLE_SORT_BLOCK`、`check_rules.ps1` 規則 9）などに限られる。
3. **D3D なしの検証**: D3D 実機を回せない SelfTest が、HLSL のミラーをここで検証する。

## 2. 関数の分類

| 分類 | 関数 | 備考 |
|---|---|---|
| 放出計画 | `PlanParticleEmission` | §3.1 |
| グラデーション | `EvalParticleColor`、`EvalParticleSizeScale` | §3.2 |
| 描画係数 | `LinearizeParticleDepth`、`SoftFadeFactor`、`ParticleFogFactor` | `LinearizeParticleDepth` は `PostFxMath.h` の `LinearizeDepth` への別名。式の正本はそちら |
| ゲート | `ParticleBlendIsAdditive`、`ParticleNeedsDrawSort`、`ParticleUsesSpawnAttribs`、`ParticleUsesRotation`、`ParticleUsesStretch`、`ParticleUsesBillboard`、`ParticleUsesFlipbook`、`ParticleLightingMode`、`ParticleIsLocalSpace` | §3.7 |
| 衝突（GPU 限定） | `ParticleClipToUv`、`ParticlePickPlusTap`、`ReflectWithRestitution`、`ReflectWithFriction` | §3.5 |
| カリング | `ParticlePoolVisible`、`ParticleBillboardExpand`、`TransformAabbToWorld`、`ParticleGpuBound` 系 | §3.6 |
| GPU 運用 | `StepGpuIdleSkip`、`GpuEmitterCapacityFor`、`GpuCapacityNeedsRecreate`、`ClampGpuEmitCount` | [GpuParticleBackend.md](GpuParticleBackend.md) |
| 描画順ソート | `ParticleSort*`、`kParticleSort*` | §3.4 |
| 放出基底と形状 | `ParticleEmitBasis`、`MakeParticleEmitBasis`、`ParticleBasisRotateDir`、`ParticleBasisTransformOffset`、`SampleParticleShape`、`ParticleSubframeFraction` | §3.3 |
| 乱流 | `CurlNoiseHash`、`CurlNoiseLattice`、`CurlValueNoise`、`CurlPotX/Y/Z`、`EvalCurlNoise` | §3.3 |
| ビルボード / フリップブック | `ParticleElapsedFromLife`、`ParticleRotationAt`、`ParticleBillboardCornerCpu`、`EvalParticleStretchCpu`、`ParticleFlipFrameAt`、`ParticleFlipTilePos`、`ParticleFlipTileUvCpu` | §3.8 |

## 3. アルゴリズム解説

### 3.1 放出計画 `PlanParticleEmission(d, ageTicks&, emitAccum&, dt)`

入力は定義 `d` と、ageTicks / emitAccum の参照（副作用で進める）。この Tick の放出希望数（cap 適用前）を返す。cap（`maxParticles`、GPU 容量）は呼び出し側が適用する。

```mermaid
flowchart TD
    A["burst = pendingBurst (0 以上)"] --> B{"playing?"}
    B -->|"いいえ"| R0["burst だけ返す<br>ageTicks と emitAccum は凍結"]
    B -->|"はい"| C{"durationTicks > 0 かつ<br>ageTicks >= durationTicks?"}
    C -->|"はい かつ looping"| D["ageTicks = 0<br>windowStart = true"]
    C -->|"はい かつ非ループ"| E["emitting = false<br>rate 蓄積もしない"]
    C -->|"いいえ"| F["続行"]
    D --> G
    E --> G
    F --> G["windowStart かつ burstCount > 0 なら<br>burst += burstCount"]
    G --> H["emitting なら<br>emitAccum += rate * dt<br>rateEmit = int(emitAccum)<br>emitAccum -= rateEmit"]
    H --> I["ageTicks++<br>return burst + rateEmit"]
```

放出順の意味は (1) ウィンドウ先頭の burst、(2) スクリプト起因の `pendingBurst`、(3) rate 蓄積。返り値は総数だけで、burst と rate の区別は「先頭優先で cap する」ためにしか使わない。`pendingBurst` は `playing` に関わらず 1 回通す。既定エミッタ（`duration=0`、`burst=0`）では従来の `emitAccum` ロジックとビット同一に縮退する。計算量は O(1)。

### 3.2 グラデーションとサイズカーブ

`EvalParticleColor(d, age)` は `age` を `[0,1]` に clamp し、キー `begin(0)`、`colorMid1@colorMidT1`、`colorMid2@colorMidT2`、`end(1)` から折れ線補間する。中間キーは `T ∈ (0,1)` のときだけ有効（0 は無効）。キーを T の昇順に挿入ソートし（n ≤ 4、安定）、`age <= keys[i+1].t` の区間で `f = (age - t_i) / (t_{i+1} - t_i)` の線形補間をする。無効時は `begin → end` の 2 点線形とビット同一。

`EvalParticleSizeScale(d, age)` は `sizeMidT ∈ (0,1)` のとき `1.0 → sizeMidScale → sizeEndScale` の折れ線、それ以外は `1.0 + (sizeEndScale - 1.0) * age`。

GPU 側は `particle_render_gpu.hlsl` にコメント同期のミラーを持つ。GPU の CB に中間キーのスロットが無かった時期は、全グラデーションが 2 点線形に潰れていた（engine_spec.md §7.5）。

### 3.3 放出基底、形状サンプリング、サブフレーム、カールノイズ

**放出基底**: `MakeParticleEmitBasis(w)` はワールド行列の上 3x3（行ベクトル規約 `v' = v * M`）を取り、9 成分の float 完全一致で恒等かを判定する。恒等のとき呼び出し側は基底適用を飛ばし、従来とビット同一になる。`ParticleBasisRotateDir` は適用後に正規化する（退化したときは `(0,1,0)`、RNG は消費しない）。`ParticleBasisTransformOffset` は正規化しない（スケール込み）。

**形状サンプリング** `SampleParticleShape(d, rng)`: RNG 消費数は `(shape, emitFrom)` の組で固定で、変更禁止の契約。

| shape | emitFrom | 消費回数 | 内容 |
|---|---|---|---|
| 0 point | 無視 | 0 | 方向 `(0,1,0)`、オフセットなし |
| 1 sphere | 1（体積） | 3（`z`、`phi`、`u`） | 方向は球面上一様。半径 `r = shapeRadius * cbrt(u)`（体積一様は `r ∝ cbrt(u)`） |
| 1 sphere | それ以外 | 2（`z`、`phi`） | 半径 `shapeRadius` の球面 |
| 2 cone | 0 | 2（`cosT`、`phi`） | 頂点から放出。`cosT = 1 - u * (1 - cos(coneAngleDeg))` |
| 2 cone | 1 または 2 | 4（`cosT`、`phi`、`u`、`v`） | `y=0` 面の円盤から放出。`rd = shapeRadius * sqrt(u)`（面一様） |
| 3 box | 2（表面） | 3（面選択、`a`、`b`） | 6 面の 1 つ。面は `min(int(fu * 6), 5)` |
| 3 box | それ以外 | 3（`x`、`y`、`z`） | 各軸独立の一様。方向は `(0,1,0)` |

未知の `emitFrom` は 0 へ倒す。`hasOffset == false` のとき、呼び出し側は加算演算そのものを行わない（`origin.x + 0.0f` でも `-0.0` が `+0.0` に化けるため）。`kParticleEmitPi` は `u * 2.0f * kParticleEmitPi` の演算列で使う前提の定数（コメントで指定）。

**サブフレーム** `ParticleSubframeFraction(n, total) = (n + 0.5) / total`。RNG を消費しない固定式で、`+0.5` は区間の両端（0 と 1）を避けるため。`f=0` は前 Tick の放出末尾と重なり、`f=1` は「この Tick では 1 度も動かない」粒になる。

**カールノイズ乱流**（`turbulenceMode == 1`）: `EvalCurlNoise(p, t)` は `p` に時間ドリフト `(t*1.0, t*0.35, t*0.71)` を足し、3 本のポテンシャル場 `CurlPotX/Y/Z`（同じバリューノイズのオフセット違い）の curl `∇×F` を中心差分（刻み `kCurlNoiseEps = 0.25`）で求める。偏微分 6 個で、ノイズ評価は 12 回。

- ノイズは `CurlValueNoise`: 整数格子ハッシュ（`CurlNoiseHash`）の値 `[-1, 1)` を、quintic フェード `t^3 (t (6t - 15) + 10)` でトリリニア補間する。quintic（C2 連続）なのは、中心差分で curl を取るので、smoothstep（C1）だと格子境界で 2 階微分が跳ねて縞状のアーティファクトが出るため。
- 時間は斜めのドリフト（場全体の平行移動）として入れる。4D ノイズより安価で、軸沿いだと格子の縞が流れて見えるため。
- `div(∇×F) = 0` は、差分演算子が厳密に可換（同じ 4 点の同じ係数和）なので、同じ刻みで測った数値発散でも丸め誤差レベルで成り立つ。SelfTest は同じ刻みを使って検証する。
- 乱数（`pool.rng`）は 1 回も消費しない。位置と時間だけの純関数で、時間は呼び出し側が `pool.ageTicks * dt` から与える。
- `int32_t` への変換域（`|x| > 2^31`）を超える座標は飽和値になるが、x64 の全ビルドで同一命令なので決定論は保たれる。

HLSL の `particle_sim.cs.hlsl` にコメント同期のミラーがある（機械照合なし）。

### 3.4 ビットニックソート（GPU 描画順）

目的: GPU の alive list は圧縮順で、ビューと無関係かつ非決定なので、CPU の `std::sort` と同じ順序（ビュー空間 z 降順、同値は添字昇順）に並べる。加算合成も並べる。厳密演算では順序非依存でも、ブレンドはクォッド 1 枚ごとに RT の精度へ丸めるのでビットレベルでは順序依存だから、とソースにある（fog ショーケースで 8 画素の差が 0 になった、と engine_spec.md §7.5）。

仕組み。

- キー: `ParticleAlphaSortViewZ(x, y, z, view) = x*view._13 + y*view._23 + z*view._33`（view 行列の第 3 列との内積、平行移動項なし）を `ParticleSortKeyFromViewZ` で順序保存の `uint32_t` にする（符号ビットなら全ビット反転、そうでなければ最上位ビットを立てる）。
- 比較: `ParticleSortBefore(keyA, idxA, keyB, idxB)` は `keyA != keyB ? keyA > keyB : idxA < idxB`。
- 配列長: `ParticleSortCapacityFor(capacity)` は 2 冪へ切り上げ（最小は `kParticleSortBlock`）。実際に回す範囲は `ParticleSortPadFor(alive, sortCapacity)`。
- パス表 `ParticleSortBuildPasses`: `[BlockSort]`、続いて `k = 2*block .. sortCapacity` ごとに `[Merge(j = k/2 .. block)]` と `[BlockMerge]`。CPU（発行側）と GPU（間接引数を書く側）が同じ表を見る唯一の生成点。
- 1 パスのグループ数 `ParticleSortGroupsFor`: `k > pad` のパスは 0 グループ（即帰る）。これが「実仕事量を GPU 側が決める」仕組みで、生存数が 2048 以下ならブロックソート 1 本だけが働く。
- ペア写像 `ParticleSortPairIndex(t, j) = low | ((t & ~(j-1)) << 1)`（`low = t & (j-1)`）。全スレッドがちょうど 1 ペアを担当する（半分が遊ぶ `i ^ j` 方式より速い）。
- `ParticleSortApplyPass` が CPU 参照実装で、3 本の CS の添字演算と 1 対 1。SelfTest は全パスを回した結果が `std::sort` と一致することを確認する。

定数。

| 名前 | 値 | 意味 |
|---|---|---|
| `kParticleSortBlock` | 2048 | LDS 1 ブロックの要素数（`uint` 2 本 × 2048 = 16KB。`cs_5_0` の上限 32KB 以内） |
| `kParticleSortThreads` | 1024 | ブロック内 CS のスレッド数（1 スレッドが 2 要素）。D3D11 の上限ちょうど |
| `kParticleSortMergeThreads` | 256 | 全域マージ CS のスレッド数（1 スレッドが 1 ペア） |
| `kParticleSortMaxPasses` | 64 | パス表の上限。`sortCapacity = 2^20` で最大 55 本 |

計算量は O(n log^2 n) の比較交換（ビットニックネットワークの一般的な性質。ソースに式の記述はない）。

落とし穴。

- 向き `dir` は**グローバル添字**から決める（`(i & pass.k) == 0`）。ブロックローカル添字で決めると `k == block` のとき隣り合うブロックが同じ向きに揃い、後段のマージが成立しない。
- `-0.0` と `+0.0` は別キーになる。`float` の比較では等しいので添字順になるのに対し、キー化後は `-0.0` が後ろへ回る。ソースに「実害の無い唯一の乖離」と明記されている。
- 同値のタイブレーク領域は、CPU が SoA 添字、GPU がプールスロット。ちょうど同じ深度の 2 粒子は入れ替わりうる（engine_spec.md §7.5）。

### 3.5 GPU 深度衝突（GPU バックエンド限定）

`ParticleClipToUv`（背面 `w <= 0` は衝突しない）、`ParticlePickPlusTap(dCenter, dMinus, dPlus)`（5 タップ法線で、軸ごとに深度差の小さいほうの隣を選ぶ。タイは `<=` で +1 側）、`ReflectWithRestitution`（`v' = (v - 2(v·n)n) * restitution`）、`ReflectWithFriction`（法線成分は `restitution`、接線成分は `restitution * (1 - min(friction, 1))`）。

`ReflectWithFriction` は `friction <= 0` で早期 return し `ReflectWithRestitution` を呼ぶ。代数的には同じ式だが float の演算列が違い、M42e からの golden のビットを動かさない条件がこの早期 return である。HLSL の正本は `particle_gpu_common.hlsli` で、sim CS は同名関数を呼ぶ。

### 3.6 カリングと GPU 上界

CPU プールは実位置の AABB（`Update` が毎 Tick 計算）で、`ParticlePoolVisible(f, bmin, bmax, expand, renderOffsetX)` に渡す。`expand` は `ParticleBillboardExpand = maxSize0 * max(1, |sizeMidScale|, |sizeEndScale|) * 1.5`（1.5 は √2 の保守的丸め）。ストレッチが on（`stretchScale != 0`）のときだけ `max(1, stretchMax)` を掛ける。既定の `stretchMax` は 4.0 なので、無条件に掛けると従来カリングされていたプールが可視に転じて golden が割れる。

GPU は位置を読み戻せないので、記述子から解析的に求めた球で近似する。`ComputeParticleGpuBound(d, world, dt)` は `bounded` が真のとき

```
radius = shapeExtent * basisNorm + speed * life + 0.5 * accel * life^2
life   = max(0.01, lifetimeMin, lifetimeMax) + 3 * dt
```

（`ParticleGpuBoundLifetime`）。`shapeExtent` は sphere / cone で `|shapeRadius|`、box で `boxExtents` の長さ。`basisNorm` はワールド空間のときワールド行列の上 3x3 のフロベニウスノルム（回転で変わらない上界）で、ローカル空間では 1。`accel = |gravity + wind|`、`speed = max(|speedMin|, |speedMax|)`。乱流、場、速度継承、深度衝突、解析床のいずれかを使う記述子は式が成り立たないので `bounded = false`（常に描く）。

どのカリングも描画専用で、sim の更新を止めない（CPU プールはワールドハッシュ対象で、可視性で更新を止めるとカメラの向きがシム結果を変えるため）。

### 3.7 ゲートの一覧

| 関数 | 真になる条件 | 偽のときの意味 |
|---|---|---|
| `ParticleBlendIsAdditive(mode)` | `mode != 1` | alpha（1）のときだけ偽 |
| `ParticleNeedsDrawSort(mode)` | `mode != 2` | 歪みは GPU が描かないので並べない |
| `ParticleUsesSpawnAttribs(d)` | 回転範囲 4 値のいずれかが 0 でない、または `flipRandomStart != 0` | `rot0` / `rotVel` / `flipU` の 3 draw を引かない = 従来と 1 draw も違わない消費列 |
| `ParticleUsesRotation(d)` | 回転範囲 4 値のいずれかが 0 でない | |
| `ParticleUsesStretch(d)` | `stretchScale != 0` | `stretchMax` は見ない（既定 4.0 のため） |
| `ParticleUsesBillboard(d)` | 回転またはストレッチ | 偽なら VS は corner を素通し |
| `ParticleUsesFlipbook(d)` | `flipFps > 0` または `flipBlend != 0` または `flipRandomStart != 0` | 偽なら PS が `age` から従来の式で作る。`flipFps < 0` では開けない |
| `ParticleLightingMode(d)` | `1` または `2` のとき値、それ以外は 0 | 未知の値と負値を 0 へ潰す。「ライトが 0 本なら 0」にはしない |
| `ParticleIsLocalSpace(d)` | `simulationSpace == 1` | 1 以外はすべてワールド扱い |

3 本の属性（`rot0`、`rotVel`、`flipU`）を 1 つのゲートで消費するのは、「回転だけ立っている」「開始コマだけ立っている」で消費数が変わる 4 系統にすると、組み合わせごとに `.rep` が別物になり誰も検証できなくなるため（ソースのコメント）。

### 3.8 ビルボードとフリップブックの式

- 経過秒 `ParticleElapsedFromLife(life, invLife) = 1 / invLife - life`。サブフレームで `life` が前倒しされた粒子では僅かに負になるが、連続に効くだけなので clamp しない（clamp すると湧いた瞬間だけ段差が出る）。
- 回転角 `ParticleRotationAt(rot0, rotVel, elapsed) = rot0 + rotVel * elapsed`。定数角速度なら積分結果とこの閉形式が厳密に一致するので、SoA に積分用の列を足したり SIMD レーンや GPU sim CS を直したりしない。角速度に減衰を入れるとこの前提は崩れるので、そのときは sim 状態へ移す。
- 四隅 `ParticleBillboardCornerCpu`: `cx = cornerX * stretch`、`out = (cx cos - cornerY sin, cx sin + cornerY cos)`。`rot=0`、`stretch=1` で呼んでもビット同一にはならないので、恒等のビット保存は呼び出し側のフラグ分岐の責務。
- 速度ストレッチ `EvalParticleStretchCpu`: 速度を画面基底（`camRight`、`camUp`）へ射影し、`angle = atan2(du, dr)`、`stretch = clamp(1 + speed * stretchScale, 1, max(1, stretchMax))`。倍率の元は 3D 速度の長さではなく射影後の長さ。3D 長だと、カメラへ真っ直ぐ飛ぶ粒子が長く伸びるうえ、`atan2` の入力が 0 近傍で向きが毎フレーム暴れる。射影長 `< 1e-4` では `0.0f` / `1.0f` をリテラルで返す（式を通すと `-0.0` や `1.0 ± ulp` が混ざる）。`clamp` の上限を `max(1, stretchMax)` にするのは、`stretchMax < 1` を Inspector で入れられ、`std::clamp` の `lo > hi` が未定義動作になるため。返す角度は `rot` に加算される。
- フリップブック `ParticleFlipFrameAt(age, elapsed, flipCycles, flipFps, flipU, tiles, randomStart)`: `f = (flipFps > 0) ? elapsed * flipFps : age * flipCycles * tiles`、`randomStart` なら `f += flipU * tiles`。`ParticleFlipTilePos` は `f` を `max(0)` で切り、整数部 `idx = uint(floor(f)) % tiles`、ブレンド先 `(idx + 1) % tiles`（先頭コマへ循環、ユーザー決定 2026-08-31）、補間係数 `f - floor(f)`。

## 4. 前提と落とし穴

- ヘッダのコメントにある★の規則はどれも「既定値で従来とビット同一」を守るためのもの。ゲートを外す、`x * 1.0f` や `+ 0.0f` を通す、RNG を余計に引く、のいずれも既存の golden 画像と `.rep` を動かす。
- C++ と HLSL のミラーは、コメントで同期しているものが多い。関数名の対応は各関数のコメントにある（`particle_billboard.hlsli`、`particle_gpu_common.hlsli`、`particle_sim.cs.hlsl`、`particle_render_gpu.hlsl`、`particle_light.hlsli`）。
- `ParticleFogFactor` は HLSL の `common.hlsli::FogFactor` と同じ式で、片方だけ直すと CPU 粒子と GPU 粒子で霧の濃さが違って見える（絵でしか気づけない）。`fogMode < 0` は厳密に 0 を返すので、加算の `(1 - f)` 倍も alpha の lerp も恒等になる。

## 5. テスト

[`ParticleSelfTest.cpp`](../../../../../src/Engine/Engine/Particles/ParticleSelfTest.cpp) の節 (A)、(B)〜(B4)、(K)、(M)、(M57追補)、(N)、(M63a-*)〜(M63c-*)、(M99) がこのヘッダの関数を検査する。一覧は [README §9](README.md#9-テスト)。

## 6. 関連

- [README](README.md)、[CpuParticleBackend.md](CpuParticleBackend.md)、[GpuParticleBackend.md](GpuParticleBackend.md)
- `src/Engine/Renderer/PostFx/PostFxMath.h`（`LinearizeDepth`）、`src/Engine/Renderer/Pipeline/FrustumCull.h`（`Frustum`、`WorldAabbInFrustum`）
