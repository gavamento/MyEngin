# Engine/Particles — CPU / GPU パーティクル

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Particles/`](../../../../../src/Engine/Engine/Particles/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §7（Particle System）、[ADR-008](../../../../adr/ADR-008-particle-determinism.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

`ParticleEmitterComponent` を持つエンティティから粒子を放出し、1 Tick ごとに更新し、シーン描画の後段で描く。同じ定義データを解釈する実装を 2 つ持ち、実行時に切り替えられる。

- `CpuParticleBackend`: SoA（配列の構造体）＋ SSE 4-wide で更新する。状態はワールドハッシュとスナップショットの対象。
- `GpuParticleBackend`: Compute Shader で更新する。乱数は CPU で作った放出バッファを GPU が消費する。ワールドハッシュの対象外で、CPU へ読み戻さない。
- `ParticleSystem`: 2 つのバックエンドを保持し、切替、比較モード、設定の保存を受け持つ。

受け持たないこと。

- エミッタの寿命管理（`duration` / `linger` による自動破棄、`RestartEffect`）→ [`src/Engine/Engine/Vfx/`](../Vfx/README.md) の `EffectSystem`
- かき乱しフィールドの計算 → [`src/Engine/Engine/Disturbance/`](../Disturbance/README.md)。粒子は場を読むだけで書かない。
- 粒子シェーダ（`assets/shaders/particle_*.hlsl` / `.hlsli`）。この wiki の対象外。C++ 側のミラー関係だけ [ParticleCurves.md](ParticleCurves.md) に書く。
- ワールドハッシュの計算 → [`src/Engine/Engine/Replay/`](../Replay/README.md)（`WorldHasher.cpp` の `HashCpuParticles`）

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`IParticleBackend.h`](../../../../../src/Engine/Engine/Particles/IParticleBackend.h) | 切替インターフェース `IParticleBackend` と統計 `ParticleStats` |
| [`ParticleSystem.h`](../../../../../src/Engine/Engine/Particles/ParticleSystem.h) / [`.cpp`](../../../../../src/Engine/Engine/Particles/ParticleSystem.cpp) | 司令塔。切替、比較モード、`project_settings.json` の `particleBackend` の読み書き |
| [`CpuParticleBackend.h`](../../../../../src/Engine/Engine/Particles/CpuParticleBackend.h) / [`.cpp`](../../../../../src/Engine/Engine/Particles/CpuParticleBackend.cpp) | CPU 実装。詳細は [CpuParticleBackend.md](CpuParticleBackend.md) |
| [`GpuParticleBackend.h`](../../../../../src/Engine/Engine/Particles/GpuParticleBackend.h) / [`.cpp`](../../../../../src/Engine/Engine/Particles/GpuParticleBackend.cpp) | GPU 実装。詳細は [GpuParticleBackend.md](GpuParticleBackend.md) |
| [`GpuAliveEstimator.h`](../../../../../src/Engine/Engine/Particles/GpuAliveEstimator.h) | GPU 粒子の生存数を CPU 側で推定する寿命スケジュール |
| [`ParticleCurves.h`](../../../../../src/Engine/Engine/Particles/ParticleCurves.h) | 両バックエンドと SelfTest が共有する純関数群。詳細は [ParticleCurves.md](ParticleCurves.md) |
| [`ParticleSelfTest.h`](../../../../../src/Engine/Engine/Particles/ParticleSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Particles/ParticleSelfTest.cpp) | `RunParticleSelfTest`。節の一覧は §9 |

分割ページ。

| ページ | 内容 |
|---|---|
| [CpuParticleBackend.md](CpuParticleBackend.md) | `EmitterPool`、放出、SIMD 積分、凍結、プリウォーム、描画 |
| [GpuParticleBackend.md](GpuParticleBackend.md) | dead list / alive list、放出 CS と sim CS、アイドル省略、ソート、場と深度の入力 |
| [ParticleCurves.md](ParticleCurves.md) | 放出計画、グラデーション、カールノイズ、ビットニックソート、GPU 上界などの純関数 |

## 3. 全体図

```mermaid
flowchart TD
    TR["TickRunner<br>フェーズ: disturbance → particles"] -->|"Update(world, dt, disturbance)"| PS["ParticleSystem"]
    PS -->|"SetFieldSource + Update"| CPU["CpuParticleBackend"]
    PS -->|"Update"| GPU["GpuParticleBackend"]
    RS["RenderSystem"] -->|"Render(view)"| PS
    RS -->|"SetSceneDepth / SetFieldGpu"| GPU
    CPU -->|"Pools()"| WH["WorldHasher / SimSnapshot"]
    CPU --> CV["ParticleCurves.h 純関数"]
    GPU --> CV
    GPU --> EST["GpuAliveEstimator"]
    ST["ParticleSelfTest"] --> CV
    ED["Editor: ParticleSettingsWindow"] -->|"SetActiveKind / SetCompareMode"| PS
```

`TickRunner.cpp` は `DisturbanceStep` を呼んだ直後に `particleSystem.Update(scene.GetWorld(), ctx.fixedDt, &scene.Disturbance())` を呼ぶ（それぞれ `MYE_PROFILE_SCOPE("disturbance")` / `("particles")`）。粒子はこの Tick のかき乱し状態を読む。

## 4. 主要な型

### `IParticleBackend`

| メンバー | 意味 |
|---|---|
| `Name()` | 表示名。`"CPU (SIMD)"` / `"GPU (Compute)"` |
| `Init(device, shaders)` / `Shutdown()` / `Reset()` | 初期化、解放、生存粒子の全破棄 |
| `Update(world, dt)` | 固定 Tick のフェーズ 4 で呼ぶ。World からエミッタを列挙して同期し、更新する |
| `Render(device, view, shaders, resources, renderOffsetX)` | シーン描画後に呼ぶ。`renderOffsetX` は比較モードで横へずらす量 [m] |
| `Stats()` | `ParticleStats`（`aliveTotal`、`updateMs`） |

`ParticleStats::aliveTotal` は CPU では正確、GPU では寿命スケジュールからの推定。`updateMs` は CPU が CPU 時間、GPU が `GpuTimer` の計測値。

### `ParticleSystem`

| メンバー | 型 | 意味 |
|---|---|---|
| `cpu_` / `gpu_` | `CpuParticleBackend` / `GpuParticleBackend` | 値で保持する 2 つの実装 |
| `active_` | `ParticleBackendKind` | 既定 `Cpu`。`Active()` が返す側 |
| `compareMode_` | `bool` | 比較モード。既定 `false` |
| `compareOffsetX_` | `float` | 比較時に GPU 側を横へずらす量。既定 4.0 [m] |
| `compareFromCli_` | `bool` | `--particle-compare` で起動したか |
| `settingsPath_` | `std::wstring` | `project_settings.json` のパス |

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `ParticleSystem::Init(device, shaders, assetsRoot, backendOverride, compareOverride)` | 両バックエンドを `Init`、`LoadSettings` で `particleBackend` を読み、CLI 指定（`-1` = 未指定）があれば直接代入で上書き | `EngineLoop.cpp` / `HeadlessSim.cpp`（後者は `Init` の代わりに選択だけ行う） |
| `ParticleSystem::Update(world, dt, disturbance)` | `cpu_.SetFieldSource(disturbance)` → 比較モードなら CPU と GPU の両方、そうでなければ `Active()` だけ `Update` → `ClearPendingBursts` | `TickRunner.cpp` |
| `ParticleSystem::ClearPendingBursts` | 全エミッタの `pendingBurst` を 0 にする。両バックエンドが読み終えた後に実行する | `Update` |
| `ParticleSystem::Render` | 比較モードなら CPU を `renderOffsetX=0`、GPU を `compareOffsetX_` で描く | `RenderSystem.cpp` |
| `SetActiveKind(kind)` | 同じなら何もしない。違えば両方 `Reset()` して `active_` を替える。設定ファイルは書かない | エディタの Particle Settings 窓 |
| `SetCompareMode(enabled)` | 変化があれば両方 `Reset()` | 同上、Editor が個人設定から流し込む |
| `ReleaseGpu()` / `RecreateGpu()` | デバイス消失からの復旧（M88）。CPU のプールと設定は残し、GPU オブジェクトだけを手放す / 作り直す。GPU 粒子の中身は失われる | `EngineLoop.cpp`（デバイス消失の復旧） |
| `LoadSettings(path)` | `particleBackend` が `"gpu"` なら `Gpu`、それ以外は `Cpu`。旧キー 3 つは読まない | `Init`、SelfTest |
| `SaveSettings()` | `UpdateProjectSettingsFile` で `particleBackend` だけをマージ保存。パス未設定なら `false` | Project Settings 窓の 1 箇所だけ |

## 6. 処理の流れ

1 Tick の更新と、描画での利用。

```mermaid
sequenceDiagram
    participant T as "TickRunner"
    participant P as "ParticleSystem"
    participant C as "CpuParticleBackend"
    participant G as "GpuParticleBackend"
    participant R as "RenderSystem"
    T->>P: Update(world, fixedDt, disturbance)
    P->>C: SetFieldSource(disturbance)
    alt "比較モード"
        P->>C: Update
        P->>G: Update
    else "通常"
        P->>C: Update (active のほう)
    end
    P->>P: ClearPendingBursts(world)
    R->>G: SetSceneDepth / SetFieldGpu
    R->>P: Render(view)
    P->>C: Render(offset 0)
    P->>G: Render(offset compareOffsetX)
```

`SetFieldSource` は Active が GPU のときも毎 Tick 呼ばれる。GPU 側の場は `RenderSystem` が描画のたびに `SetFieldGpu` で渡す別経路である。

## 7. アルゴリズム解説

各アルゴリズムは分割ページに書く。

- 放出計画 `PlanParticleEmission`、形状サンプリング、カールノイズ、グラデーション評価 → [ParticleCurves.md](ParticleCurves.md)
- swap-and-pop、SSE 4-wide 積分、プリウォーム → [CpuParticleBackend.md](CpuParticleBackend.md)
- dead list / alive list ピンポン、ビットニックソート、生存数推定 → [GpuParticleBackend.md](GpuParticleBackend.md)、[ParticleCurves.md](ParticleCurves.md)

## 8. 前提と落とし穴

- **決定論の範囲**: ワールドハッシュに載るのは CPU バックエンドの `EmitterPool` だけ（`WorldHasher.cpp` の `HashCpuParticles` が `owner`、`alive`、`emitAccum`、`ageTicks`、RNG 状態、`prevOrigin`、`prewarmed`、SoA 12 本を畳む）。GPU の粒子は描画出力として除外され、検証は比較モードの目視による（ADR-008）。
- **GPU は読み戻さない**: 生存数は `GpuAliveEstimator` の推定。ゲームロジックや sim 状態に使ってはならない。
- **設定の永続化は 1 キー**: `project_settings.json` に書くのは `particleBackend` だけ。比較モード、比較オフセット、CPU の SIMD 切替は個人設定（`<project>\.mye\editor_settings.json`）にあり、Editor が setter へ流し込む（`ParticleSystem.h` のコメント、M66h）。旧 3 キーが JSON に残っていても読まず、消さない。
- **セッション上書きと保存を分ける**: `SetActiveKind` など setter は設定ファイルを書かない。保存するのは `SaveSettings()` を呼ぶ Project Settings 窓だけにする。CLI の `--particle-backend` / `--particle-compare` も書き戻さない（engine_spec.md §7.4）。
- **切替で粒子は破棄**: CPU から GPU への持ち越しは読み戻しが必要になるため、しない（engine_spec.md §7.4）。
- **`pendingBurst` のクリア位置**: スクリプトやエディタが積んだ `pendingBurst` は、両バックエンドが読んだ後に `ParticleSystem::Update` が 0 に戻す。これで Tick 末のハッシュ前に 0 が保証され、比較モードでも両者が同じ値を見る。`EngineApiTable.cpp` の API は `em->pendingBurst += count` で積む。
- **既知の乖離**: プール飽和時、CPU は `min(emit, maxParticles - alive)` で放出を切り乱数を引くのをやめるが、GPU は容量で切って引き続けるため、以降は両者の粒子集合が割れる（engine_spec.md §7.5）。ワールドハッシュには影響しない。
- **GPU バックエンド限定の機能**: 深度衝突（`depthCollision`）、解析床（`collisionFloor`）は GPU のみ。歪み（`blendMode == 2`）は CPU のみで、GPU は描かない（engine_spec.md §7.5）。
- **ビット保存の契約**: 追加機能（回転、フリップブック、ライティング、サブフレーム放出など）は、既定値のとき従来と 1 ビットも違わない演算列になるよう、ゲート（フラグ）で包んである。「同じ値だから分岐は要らない」と外すと既存の golden 画像が動く。各ゲートは [ParticleCurves.md](ParticleCurves.md) に載せた。

## 9. テスト

[`ParticleSelfTest.cpp`](../../../../../src/Engine/Engine/Particles/ParticleSelfTest.cpp) の `RunParticleSelfTest` 1 関数に全節がある。`SelfTestSuites.cpp` では名前 `particle`、`SelfTestTier::Fast` として登録されている。節ごとの固定する性質は次のとおり。

| 節 | 固定する性質 |
|---|---|
| (A) | `PlanParticleEmission` の burst / duration / loop / playing の放出数 |
| (B) | `EvalParticleColor` / `EvalParticleSizeScale` は中間キーなしで 2 点線形と一致し、ありで折れ線になる |
| (B2)(B3)(B4) | ソフトフェード係数、深度衝突の座標変換と反射、5 タップ法線のタップ選択と摩擦つき反射（HLSL ミラーの純関数側） |
| (C) | SIMD と スカラー `Simulate` が 120 Tick でビット一致 |
| (D) | 同一エミッタ 2 個の Tick ごとの sim ハッシュが一致 |
| (E)〜(H) | `EffectSystem` の duration 停止、linger 破棄、looping、`RestartEffect`（[Vfx](../Vfx/README.md) 側の挙動） |
| (I) | `GpuAliveEstimator` の推定 |
| (J) | 描画専用バウンズとフラスタムカリング判定 |
| (K) | `StepGpuIdleSkip` の猶予判定 |
| (L) | 原点履歴とスナップショット往復（M61a） |
| (M61b-1〜5) | 放出基底、恒等基底のビット一致、90 度回転、`emitFrom` の幾何レンジ、回転つきでの SIMD/スカラー一致 |
| (M61c-1〜3) | 係数 0 / subframe 0 のビット同一、速度継承、サブフレーム放出の等分散 |
| (M) | カールノイズ（同一入力でビット同一、出力が有限、数値発散がほぼ 0、モード 1 で SIMD の on/off がビット一致、渦モードと RNG 状態が一致 = RNG を消費しない） |
| (M1)(M2) | 非アクティブ化は凍結で再シードしない、プリウォーム |
| (M61f) | GPU 容量追従とバースト上限（純関数） |
| (M61g-1〜4) | ローカル空間でエミッタの移動・回転が sim へ漏れない、`TransformAabbToWorld`、速度継承の無効、プリウォーム |
| (M57追補) | 霧係数と合成規則 |
| (N) | ビットニックネットワークが `std::sort` と一致 |
| (M63a-1〜6) | RNG 消費ゲート、`Range(0,0)` が厳密に +0.0f、閉形式回転、ビルボード四隅、`KillDead` が不変属性 3 本を一緒に運ぶ |
| (M63b-1〜3) | ビルボードゲート、速度ストレッチ、カリング拡張量 |
| (M63c-1〜6) | フリップブックのゲート、縮退のビット同一、固定 fps、ランダム開始、コマ位置、UV |
| (M66h) | 調査用トグルが `project_settings.json` を 1 バイトも書かない |
| (M99) | `ParticleGpuBound` の上界 |

## 10. 関連

- [engine_spec.md](../../../../../engine_spec.md) §7、[ADR-008](../../../../adr/ADR-008-particle-determinism.md)
- [Disturbance](../Disturbance/README.md): 粒子が読む場。`fieldInfluence > 0` のエミッタだけが引く。
- [Vfx](../Vfx/README.md): エミッタを持つエフェクトの生成と破棄。
- [Replay](../Replay/README.md): `WorldHasher` と `SimSnapshot` が `Pools()` / `PoolsForSnapshot()` を使う。
