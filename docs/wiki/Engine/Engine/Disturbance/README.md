# Engine/Disturbance — かき乱しフィールド

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Disturbance/`](../../../../../src/Engine/Engine/Disturbance/) |
| 層 | Engine |
| 関連する仕様 | [ADR-036](../../../../adr/ADR-036-disturbance-field.md)（かき乱しフィールド）、ADR-036 D5 が引用する ADR-028（並列は出力次元だけを割る）と ADR-030 決定 13（`HashStateBytes`） |
| 確認したコミット | `2863e97` |

## 1. 役割

歩くと割れ、斬ると渦を巻いて散り、時間で戻る霧のような「場」を、固定 60 Hz の sim 状態として持つ。場は格子（セル）の配列で、流れ、濃さ、跡、波紋、霧の嵩を持つ。草の倒れ、水面の波紋、粒子の流れ、霧の描画、ゲームロジックの読み取り（`FieldSample`）が同じ場を読む。

このフォルダが受け持つこと。

- 場の状態 `DisturbanceState` と `DisturbanceSlot`（Scene が持つ。WorldHash とスナップショットの対象）
- 1 Tick の計算 `DisturbanceStep`（源とインパルスの注入、流れの移流と圧力投影、濃さと嵩の移流、波紋）
- 読み取り `DisturbanceSampleAt`
- コンポーネントの設定値を切る `SanitizeField`（sim と描画で共有）
- sim の状態を、描画層が受け取る転送指示 POD へ詰め替える `BuildDisturbanceFieldUpload` / `BuildDisturbanceVolumeUpload`
- デバッグ描画の線の生成 `DisturbanceAppendDebugLines`

受け持たないこと。

- 場の描画（地面の霧の板レイマーチ、Volume のフロクセル注入、背景パス）→ `src/Engine/Renderer/Passes/DisturbanceFieldPass.*` / `DisturbanceVolumePass.*`。このフォルダは POD を渡すだけで、D3D を知らない。
- 粒子が場を読む部分 → [Particles](../Particles/README.md)（CPU は `DisturbanceSampleAt`、GPU は 1 フレーム遅れのテクスチャ）
- 物理（剛体、布、ロープ、空力、浮力）は場に押されない。ADR-036 の「採らなかった案」に明記されている。
- コンポーネント定義（`DisturbanceFieldComponent`、`DisturbanceSourceComponent`、`DisturbancePusherComponent`）→ `src/Engine/Core/Ecs/Components.h`

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`DisturbanceState.h`](../../../../../src/Engine/Engine/Disturbance/DisturbanceState.h) / [`.cpp`](../../../../../src/Engine/Engine/Disturbance/DisturbanceState.cpp) | 状態の型、定数、`Clear` / `QueueImpulse` / `Write` / `Read`、`DisturbanceStep` と読み取りの宣言 |
| [`DisturbanceParams.h`](../../../../../src/Engine/Engine/Disturbance/DisturbanceParams.h) / [`.cpp`](../../../../../src/Engine/Engine/Disturbance/DisturbanceParams.cpp) | `FieldParams`、`SanitizeField`、`OriginCellOf`、`CollectFields` |
| [`DisturbanceStep.cpp`](../../../../../src/Engine/Engine/Disturbance/DisturbanceStep.cpp) | 1 Tick の計算の全部と `DisturbanceSampleAt`。詳細は [DisturbanceSolver.md](DisturbanceSolver.md) |
| [`DisturbanceRender.h`](../../../../../src/Engine/Engine/Disturbance/DisturbanceRender.h) / [`.cpp`](../../../../../src/Engine/Engine/Disturbance/DisturbanceRender.cpp) | sim 状態から描画への転送指示を作る |
| [`DisturbanceDebugDraw.cpp`](../../../../../src/Engine/Engine/Disturbance/DisturbanceDebugDraw.cpp) | 流れの矢印と濃さの十字を `DebugLineCmd` として積む（出力レーン） |
| [`DisturbanceFieldSelfTest.h`](../../../../../src/Engine/Engine/Disturbance/DisturbanceFieldSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Disturbance/DisturbanceFieldSelfTest.cpp) | 回帰テスト（§9） |

## 3. 全体図

```mermaid
flowchart TD
    COMP["ECS<br>DisturbanceFieldComponent<br>DisturbanceSourceComponent<br>DisturbancePusherComponent"] --> STEP["DisturbanceStep<br>フェーズ 4"]
    IMP["FieldAddImpulse / アニメイベント disturb"] -->|"DisturbanceQueueImpulse"| Q["DisturbanceState::queue_<br>最大 256 件"]
    Q --> STEP
    WM["WorldMatrix / CharacterController /<br>Rigidbody / PhysicsEnvironment の風"] --> STEP
    STEP --> ST["DisturbanceState<br>slots_ 最大 4 個"]
    ST --> SAMP["DisturbanceSampleAt<br>FieldSample / 粒子 CPU"]
    ST --> REND["Build...Upload<br>描画への POD"]
    ST --> HASH["WorldHasher / SimSnapshot DFLD 節"]
    ST --> DBG["DisturbanceAppendDebugLines"]
    REND --> GPU["Renderer: 霧 / 草 / 水 / 粒子 GPU / 跡"]
```

`Scene::Disturbance()` が `DisturbanceState` を持つ（ADR-036 D1）。EngineLoop 所有にすると、`SimSourcesOf`、`SimRefs`、`TickServices`、`HeadlessSim`、`SimInit` の 5 か所の配線とシーン切替の Reset が要り、渡し忘れが静かに壊れる、という理由で Scene 所有にした。`FeelState` と同じ型で、`Server.exe`（HeadlessSim）も自動で回る。

## 4. 主要な型

### 定数（`DisturbanceState.h`）

| 名前 | 値 | 意味 |
|---|---|---|
| `kMaxDisturbanceFields` | 4 | 同時に sim する場。entity index 昇順の先頭 4 個。5 個目以降は sim しない（WARN を 1 回） |
| `kMaxDisturbanceQueue` | 256 | 配送待ちインパルスの上限 |
| `kMaxDisturbanceCells` | 262,144 | 1 つの場のマス数の上限（512 × 512） |
| `kMinDisturbanceSide` / `kMaxDisturbanceSide` | 2 / 512 | 1 辺のマス数 |
| `kMaxRippleHeight` | 2.0 [m] | 波紋の高さの上限 |
| `kMaxRippleCourant` | 0.7 | 波紋のクーラン数の上限（2D の安定条件 1/√2 未満） |
| `kMaxPressureIterations` | 64 | 圧力投影の Jacobi 反復の上限 |
| `kMaxWindScale` | 10 | 風の倍率の上限 |
| `kMaxBuoyancy` | 20 [m/s² / 濃さ] | 浮力の上限 |
| `kDisturbanceTickRate` | 60 [Hz] | `cellSize × この値` が流れの速さの上限（1 Tick に 1 マス） |
| `kMaxFogMass` | 4 | 霧の嵩の上限（静止状態は 1） |
| `kMaxMassGravity` | `0.25 / kMaxFogMass` = 0.0625 [1/Tick] | 嵩の重力係数の上限。陽解法の拡散の安定条件（係数 ≤ 0.25）を嵩の上限でも守る値 |
| `kMinColumnThickness` | 0.001 [m] | 嵩 0 の列の層の厚さの下限。HLSL の `MYE_DFLD_MIN_COLUMN_THICKNESS` と一致 |
| `kMaxPushMargin` | 4 [m] | コライダーの押しのけの余白の上限 |

チャネルのビット `DisturbanceChannel`: 濃さ 1、跡 2、波紋 4、嵩 8（GroundLayer だけ）、マスク 15。形 `DisturbanceShape`: `kDisturbanceGroundLayer`（0）、`kDisturbanceVolume`（1）。

### `FieldImpulse`（配送待ちの 1 件。52 バイト、詰め物なし）

`static_assert(sizeof(FieldImpulse) == 52)`。ハッシュとスナップショットが生バイトで扱うため、暗黙のパディングを持たない。

| 名前 | 型 | 意味 |
|---|---|---|
| `pos[3]` / `dir[3]` | `float` | 位置 / 向き |
| `radius` | `float` | 半径 [m] |
| `speed` | `float` | 速さ [m/s] |
| `shape` | `uint32_t` | `kFieldImpulsePoint`（0、`dir` 向きの一様な流れ）/ `kFieldImpulseRadial`（1、点から外向き）/ `kFieldImpulseCone`（2、`dir` を軸とする円錐の中だけの Point） |
| `coneCos` | `float` | Cone の半角の cos |
| `density` | `float` | [-1,1]。負 = 晴らす、正 = 足す |
| `trail` / `ripple` | `float` | 跡 [0,1] / 波紋 [m] |

### `DisturbanceSlot`（場 1 つの状態）

配列の添字は `index = x + cellsX * (z + cellsZ * y)`。有効なチャネルの分だけ確保し、無効なチャネルの配列は空。GroundLayer は `y = 0` だけ。セル中心のワールド座標は `(originCell + (x, y, z) + 0.5) * cellSize`。

| 名前 | 型 | 意味 |
|---|---|---|
| `entity` | `EntityID` | 場のエンティティ |
| `shape` / `cellsX,Y,Z` / `channels` / `cellSize` | | 形、寸法、チャネル、1 マスの辺 [m] |
| `originCell[3]` | `int32_t` | 格子の最小角のセル番号（整数）。追従で整数セル単位にずらす |
| `baseY` | `float` | GroundLayer の層の下端の高さ [m] |
| `flowX` / `flowZ` | `vector<float>` | 流れ [m/s] |
| `flowY` | `vector<float>` | Volume だけ。y 方向の流れ |
| `columnBaseY` | `vector<float>` | `followTerrain` の GroundLayer だけ。列ごとの層の下端の絶対高さ。空 = 平らな層 |
| `density` | `vector<float>` | [0,1] |
| `trail` | `vector<float>` | [0,1] |
| `ripple` / `ripplePrev` | `vector<float>` | 波紋の高さ h [m] / 1 Tick 前の h |
| `mass` | `vector<float>` | 霧の嵩 [0, `kMaxFogMass`]。列の層の厚さ = `thickness × mass` |

### `DisturbanceState`

| メンバー | 意味 | ハッシュ / スナップショット |
|---|---|---|
| `slots_` | `entity.index` 昇順のスロット列 | 対象 |
| `queue_` | 配送待ちインパルス | 対象 |
| `renderSerial_` | 描画の通番。Step のたびに +1。同じなら描画は転送を省く | 対象外 |
| `overflowWarnCount_`、`queueFullWarned_`、`warnedFields_` | 警告の記録 | 対象外 |
| `rippleScratch_`、`shiftScratch_`、`solver_`（`SolverScratch`） | 作業領域。毎 Tick 確保し直さないよう持ち続ける | 対象外 |

`friend void DisturbanceStep(...)` で、Step だけが `slots_` を作り替える。

`HasHashableState()` は `!slots_.empty() || !queue_.empty()`。偽ならハッシュに節を畳まない（内容ゲート。場を置かないシーンのハッシュ列を 1 ビットも動かさない、ADR-036 制約 2）。

### `FieldParams`（`DisturbanceParams.h`）

`SanitizeField` が `DisturbanceFieldComponent` から切って作る値の束。sim も描画もこの値だけで動く（描画が別の切り方をすると絵と状態がずれる）。主な値と切り方は次のとおり。

| 項目 | 切り方 |
|---|---|
| `cellsX` / `cellsZ` | `[2, 512]`。`cellsX × cellsY × cellsZ > 262144` の間は `cellsZ` を詰める |
| `cellsY` | GroundLayer は 1、Volume は `[2, 512]` |
| `cellSize` | `[0.05, 8]`、既定 0.25 [m] |
| `thickness` | `[0.05, 20]`、既定 1 [m] |
| `channels` | Volume は濃さだけ。GroundLayer は `kDisturbanceChannelMask` |
| `restDensity` / `densityKeep` / `velocityKeep` / `trailKeep` / `rippleKeep` | `[0,1]` |
| `rippleSpeed` | `[0, 1e6]` |
| `pressureIterations` | `[0, 64]` |
| `windScale` | `[0, 10]` |
| `buoyancy` | `[0, 20]` |
| `massGravity` | `[0, 0.0625]` |
| `pushMargin` / `pushStrength` | `[0, 4]` / `[0, 1]` |
| `followMargin` | `[1, 最小の辺 / 2]` |
| `followTerrain` | GroundLayer のときだけ true |

`ClampOr(v, lo, hi, fallback)` は非有限なら `fallback`、そうでなければ `[lo, hi]` に切る。

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `DisturbanceStep(world, state)` | 1 Tick の計算。§6 と [DisturbanceSolver.md](DisturbanceSolver.md)。呼び出し元は `TickRunner.cpp`（Profiler スコープ `disturbance`） |
| `DisturbanceState::QueueImpulse(impulse)` | 全欄が有限でなく、または `shape > kFieldImpulseCone` なら WARN を出して `false`。満杯（256）なら Step ごとに 1 回だけ WARN して `false`。それ以外は積んで `true` |
| `DisturbanceQueueImpulse(scene, impulse)` | `scene.Disturbance().QueueImpulse` の転送。積んだ後の最初の Step で消費される |
| `DisturbanceSampleAt(state, world, field, pos, out)` | `pos` での場の値を、セル中心の双線形（Volume は三線形）で返す。`field` が null なら、`pos` を含む場のうち entity index 最小。返り値は「場の中か」で、外なら `out` は 0 埋め。格子の外のマスは静止状態（風）として補間する。呼び出し元: `EngineApiTable.cpp`（`FieldSample`）、`CpuParticleBackend.cpp`（`AddFieldPull`） |
| `DisturbanceState::Write(w)` / `Read(r, out)` | スナップショットの DFLD 節の中身。`Read` は検証に失敗したら `out` を触らず `false`（一時オブジェクトへ読み、成功時に `std::move`） |
| `DisturbanceState::Clear()` | スロット、キュー、警告の記録を消す。`renderSerial_` は巻き戻さず +1 する |
| `DisturbanceState::InheritRenderSerial(previous)` | 復元で新品の状態へ差し替える直前に呼び、`previous` の通番 + 1 を引き継ぐ。0 に戻すと、直前に転送した通番とたまたま一致して中身の違う場の転送を省いてしまう |
| `SanitizeField(e, c, pos)` | §4 の表のとおり切る |
| `OriginCellOf(worldPos, cellSize, cells)` | `floor(worldPos / cellSize + 0.5) - cells / 2`（int32 へ落とす前に ±1e8 に切る）。最初の Step と編集中の描画が同じ格子を指すための共有式 |
| `CollectFields(world, out)` | 場を持つ全エンティティを entity index 昇順で集める（アーキタイプ順に依らない明示キー） |
| `BuildDisturbanceFieldUpload(world, state, out)` | 2D 層を `DisturbanceFieldUpload` へ。戻り値は層の数（0 = 場なし = 従来と同じ絵） |
| `BuildDisturbanceVolumeUpload(world, state, out)` | Volume を `DisturbanceVolumeUpload` へ（最大 4、同じ順） |
| `DisturbanceAppendDebugLines(world, state, out)` | `drawDebug` の場について、4 マスおきに矢印と十字を積む。読むだけ |

## 6. 処理の流れ

### 6.1 `DisturbanceStep` の手順

```mermaid
flowchart TD
    A["1 場を集めて先頭 4 個を SanitizeField<br>スロットを再利用 or MakeRestSlot"] --> B["2 FollowShift<br>追従のずらし"]
    B --> C["3 源の注入 EvaluateSource / InjectSource"]
    C --> D["4 配送待ちの注入 InjectImpulse<br>注入後に queue_ を空にする"]
    D --> E["5 流れ: 移流 → 減衰 → 上限"]
    E --> F["6 圧力投影"]
    F --> G["7 濃さの移流"]
    G --> H["8 嵩: 押しのけ → 移流 → 重力"]
    H --> I["9 復元 → 波紋 → 範囲の強制"]
    I --> J["源の prevPos を更新<br>renderSerial_ を +1"]
```

要点。

- スロットの作り直し判定は `SlotMatches`（形、寸法、チャネル、マスの大きさ、`columnBaseY` の有無が同じか）。同じなら中身を引き継ぎ、違えば `MakeRestSlot`（流れ 0、濃さ `restDensity`、跡 0、波紋 0、嵩 1）で作り直す。
- 個数が同じなら要素を入れ替えるだけにして、`slots_` の確保先を動かさない（スロットへの参照を持つ側が dangling にならない）。
- 源とインパルスの注入は**直列**。重なる源の加算順が結果に効くため。
- 5 個目以降の場は `WarnOnce` で警告し、sim しない。警告済みの記録は、もう無い場を外す（番号の再利用で警告が出なくなるのを防ぐため、世代つきで比べる）。
- 場が 1 つも無く配送待ちも空なら、走査だけで抜ける。

### 6.2 1 Tick の位置づけ

`TickRunner.cpp` では、フェーズ 4 の中で、`transformSystem.Update` と `collisionSystem.Update` の後、すべて `if (stepSim)` の内側で、`DisturbanceStep` → `particleSystem.Update(..., &scene.Disturbance())` の順で呼ぶ（フェーズ 4）。`FieldSample` は呼んだ時点の状態を返し、Update（フェーズ 3）からは前 Tick の結果、LateUpdate からはこの Tick の結果になる。ヒットストップ中は場も止まる（Step が `stepSim` のゲートの中）。キューは止まっている間も積め、再開後の最初の Step で消費される。

```mermaid
sequenceDiagram
    participant S as "Script / AnimEvent"
    participant T as "TickRunner"
    participant D as "DisturbanceState"
    participant P as "ParticleSystem"
    S->>D: QueueImpulse (積むだけ)
    T->>D: DisturbanceStep(world, state)
    D->>D: 注入 → 投影 → 移流 → 復元
    T->>P: Update(world, dt, &state)
    P->>D: DisturbanceSampleAt (読むだけ)
    T->>D: DisturbanceAppendDebugLines (再シム中は呼ばない)
```

## 7. アルゴリズム解説

[DisturbanceSolver.md](DisturbanceSolver.md) にまとめた。

- 注入（二乗の距離減衰、`Radial` の発散源）
- 半ラグランジュ移流（Stam の安定流体）と速さの上限
- 圧力投影（Jacobi、幅 2 の 5 点 / 7 点、毎 Tick 0 から固定回数）
- 嵩の donor-cell 移流、重力の薄膜拡散、コライダーの押しのけ
- 波紋の波動方程式
- 追従の整数セルずらしと、地形に沿う列の焼き込み

## 8. 前提と落とし穴

- **浮動小数点は `+ - * / sqrt floor ceil min max` だけ**。CRT の超越関数（`exp` / `pow` / `log` / `sin` / `cos` / `tan`）を使わない（ADR-036 D3）。Debug / Release / WARP でビットが揃う保証がないため。`check_rules.ps1` 規則 18 が `src/Engine/Engine/Disturbance/*.cpp`（SelfTest と描画への詰め替えを除く）を機械検査し、`tools/check_rules_selftest.ps1` が違反を仕込むと実際に error になることを確かめる。減衰は「残し率（keep / Tick）」で持つ。例外はインパルスを組む境界の `coneCos` を作る `std::cos`（ABI の `FieldAddImpulse` とアニメイベント。規則 18 の検査範囲外）。
- **並列は「出力次元だけを割る」**（ADR-028）。移流、投影、復元、波紋は前の配列を読んで自分のマスだけを書くダブルバッファにし、2D は z 行、3D は (y, z) 行で `jobs::System().ParallelRanges` に割る（`kRowGrain = 8`）。jobs あり / なしでハッシュが一致することを SelfTest と `replay_verify` の jobs A/B が見る。加算の順は `(E+W)+(N+S)` に固定し、x と z を入れ替えてもビットが揃うようにしてある。
- **内容ゲートと DFLD 節**: スロットが 0 でキューも空ならハッシュに何も畳まない。SimSnapshot の `'DFLD'` 節は常に書く（件数 0 でもレイアウト固定）。`flowY`、`columnBaseY`、`mass` は非空のときだけ畳む（場を置かない、または 2D だけのシーンのハッシュ列を動かさない）。
- **圧力は状態ではない**: 毎 Tick 0 から Jacobi を固定回数回す作業領域。warm start は、ハッシュとスナップショットが 1 チャネル太るため採らなかった。
- **格子の原点は整数セル**（ADR-036 D7）。固定の場は最初の Step で丸めて 1 回だけ決め、追従は 1 セル以上のずれで整数セル単位にずらす。
- **導出値でも状態に入れる**: `columnBaseY` は地形から焼いた値だが、地形のコライダーが実行時に動いても「焼いた時点の値」で決定的になり、復元後に焼き直す順序の誤りを作らないため、状態に入れる（ADR-036 D15）。地形を実行時に動かしても追わない。
- **描画レーンは sim の状態を作らない**: 場のスロットがまだ無い（編集中、Play 最初の Step の前）層は、状態を読まず `restDensity` の定数として描く指示になる。`OriginCellOf` を Step と共有するので同じ格子を指す。
- **物理は押されない**: `SampleWind` と空力は変えていない。C# レーンは書き込めず（`FieldAddImpulse` は 0 を返す）、読み取り（`FieldSample`）だけ使える。
- **霧のノイズは見た目だけ**: `FieldSample` の濃さにはノイズが入らない（ADR-036 D18）。ゲームの判定は決定的で、見た目の濃さとノイズの分だけずれる。
- **`FieldImpulse` は生バイトでハッシュされる**: 欄を足すときは `static_assert` のサイズと、スナップショット版、焼き込みハッシュを一緒に見直す。
- **既知の制限**（ADR-036 の「制限」より）: 跡のマス（既定 0.25 m）では足跡の形にならず通った筋になる。投影の Jacobi は幅 2 の 5 点なので格子が 4 つの部分格子に分かれ、市松模様の圧力成分が減衰しない（絵にムラが出たらスタガード格子を検討、ADR R14）。タイムトラベルで遡れる秒数は場の数と大きさで短くなる。

## 9. テスト

[`DisturbanceFieldSelfTest.cpp`](../../../../../src/Engine/Engine/Disturbance/DisturbanceFieldSelfTest.cpp)（3,700 行）。`SelfTestSuites.cpp` に 2 つ登録されている。

| スイート名 | 層 | 関数 |
|---|---|---|
| `disturbance` | Fast | `RunDisturbanceFieldSelfTest`（`RunDisturbanceFieldImpl(false)` ほか） |
| `disturbancelong` | Full | `RunDisturbanceFieldLongSelfTest`（128×128 を 600 Tick、1200 Tick の復元、10000 Tick の波紋、2 ワールド 600 Tick と焼き込みハッシュなど） |

`RunDisturbanceFieldBenchmark`（`--field-bench`）は計測専用で、戻り値は常に 0。128×128・全チャネル・20 反復の Step とハッシュの ms、スナップショットのバイト数、焼き込みハッシュの再採取値、ソルバの断言（発散・渦・風）をログへ出す。

主な節（関数名、`// ----` 見出し、スイートの説明文から。各節の細部は未確認）。

| 節 | 固定する性質 |
|---|---|
| 場の無いシーンのハッシュ（acc 1） | 場を置かないシーンのハッシュ列が動かない |
| 静止状態（acc 2） | 源もインパルスも無い場は 600 Tick 静止状態とビット一致 |
| 減衰と復元（acc 3） | 源を止めた後に静止状態へ戻る |
| スナップショット往復（acc 4）| 書いて読んだ状態が一致 |
| 境界（acc 5） | 16×16 マスの小さな場での注入の境界（細部は未確認） |
| 源の速度の 3 経路（acc 6） | CharacterController → Rigidbody → 位置の差分、`Constant` の向き |
| 波紋（acc 7）、波紋の対称性 | 波の対称性、`RunDisturbanceWaterRippleTests` |
| 場の寿命（acc 8） | 注入で状態が動き、`cellsX` を変えると次の Tick で静止状態の新品に作り直される（ほかは未確認） |
| 2 ワールド並走（acc 9） | 同じ入力から同じ状態（焼き込みハッシュを含む） |
| ソルバ（acc 3/13/16） | 投影後の発散が 10% 以下、源の左右で回転の符号が逆、風 |
| 描画への詰め替え | 転送指示の中身（GPU は使わない） |
| `RunDisturbanceAbiTests` | `FieldAddImpulse` / `FieldSample` の表の充填と拒否、3 形の向き、積む時点と効く Step |
| `RunDisturbanceVolumeTests` | Volume の浮力、風の 3 成分、読み取り、並走、往復 |
| `RunDisturbanceNoiseTests` | 霧のノイズ |
| `RunDisturbanceMassTests` | 蹴りで穴と縁、重力なしで総量保存、jobs 一致、コライダーの押しのけ |
| `RunDisturbanceRobustnessTests` | 復元後の通番、巨大な速度でも `cellSize * 60` を超えない、格子の外は風 |
| `RunDisturbanceFollowTests` | 追従のずらし（余白ちょうどで整数セル）、決定論、風の中 |
| `RunDisturbanceParticleTests`、`RunDisturbanceGrassTests`、`RunDisturbanceTerrainTests`、`RunDisturbanceTerrainTrailTests` | 粒子、草、地形に沿う層、跡 |
| `RunDisturbanceLocalLightTests`、`RunBackgroundFogConditionTests`、`RunVolumeFroxelModeTests`、`RunDisturbanceAnimEventTests` | 局所ライト、背景パスの条件、フロクセルの場だけのモード、アニメイベント |

ほかに `SimParallelSelfTest.cpp`（jobs あり / なしの一致）が `DisturbanceStep` を呼ぶ。

## 10. 関連

- [ADR-036](../../../../adr/ADR-036-disturbance-field.md)。計測値（128×128 全チャネルで jobs なし 約 1.2 ms、など）と却下した案もそこにある。
- [Particles](../Particles/README.md)、[Replay](../Replay/README.md)（`HashDisturbanceState`、DFLD 節）、[Loop](../Loop/README.md)（`TickRunner`）、[Script](../Script/README.md)（`FieldSample` / `FieldAddImpulse`）
