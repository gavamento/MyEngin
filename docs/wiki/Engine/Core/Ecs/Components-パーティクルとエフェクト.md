# 組み込みコンポーネント — パーティクルとエフェクト

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h)、[`Components.cpp`](../../../../../src/Engine/Core/Ecs/Components.cpp) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4（Object Model）、§11.2 |
| 確認したコミット | `2863e97` |

## 1. 役割

パーティクル、合成エフェクト、手触り（Feel）、かき乱しフィールド。索引と登録順の説明は [Components.md](Components.md) にある。

## 2. 表の読み方

- 「登録」列は `RegisterBuiltinComponents` での `FieldType` と、付いている `FieldFlags`（接頭辞 kField を省いて書く）。`MYE_FIELD_RANGE` の範囲は「範囲 下限〜上限」と書く。
- 「未登録」はリフレクションに載らない欄。保存されず、ワールドハッシュにも Inspector にも出ない（明示パディングや実行時の値）。
- 「要素ごとに補助関数・マクロで登録」は、配列の各要素に `point0`、`param0` のような名前を付けて別々の `FieldDesc` にしている欄。
- 「意味」列は、Inspector の日本語表示名（`MYE_JP`）と、ヘッダのコメントを写したもの。長いコメントは途中で切っている（末尾が「…」）。
- 引用（`>`）は、型の直前に書かれたヘッダのコメント。
- 「参照するファイル」は、型名を Grep して見つかったファイル（拡張子を除く）。SelfTest、デモ（`Demo/`）、シリアライザ、`Prefab`、`WorldHasher`、`EngineApiTable` のような全型を扱う汎用の処理は除いた。読み書きの区別はしていない。

## 3. 一覧

| 型 | 登録名 | TypeId | 欄の数 |
|---|---|---|---|
| [`ParticleEmitterComponent`](#particleemittercomponent) | `ParticleEmitter` | 8 | 65 |
| [`EffectComponent`](#effectcomponent) | `Effect` | 27 | 6 |
| [`FeelTriggerComponent`](#feeltriggercomponent) | `FeelTrigger` | 94 | 7 |
| [`SpringFollowComponent`](#springfollowcomponent) | `SpringFollow` | 95 | 7 |
| [`DisturbanceFieldComponent`](#disturbancefieldcomponent) | `DisturbanceField` | 96 | 40 |
| [`DisturbancePusherComponent`](#disturbancepushercomponent) | `DisturbancePusher` | 98 | 2 |
| [`DisturbanceSourceComponent`](#disturbancesourcecomponent) | `DisturbanceSource` | 97 | 11 |

## 4. 各コンポーネント

### `ParticleEmitterComponent`

- 登録名 `ParticleEmitter`、TypeId 8、フラグ なし
- 参照するファイル（Grep）: `CpuParticleBackend`、`EffectSystem`、`GpuParticleBackend`、`IParticleBackend`、`ParticleCurves`、`ParticleSystem`、`RenderSystem`、`SimSnapshot`。Editor の 1 ファイル

> パーティクルエミッタ定義 (engine_spec.md 7 章)。 CPU / GPU 両バックエンドが同じこのデータを解釈する (spec 7.1)。 ランタイム状態 (プール/乱数ストリーム/放出累積) はバックエンド側が EntityID で管理し、このコンポーネントは純粋な定義データ + シード

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `rate` | `float` | `200.0f` | `Float` | 放出レート。Emission  個/秒 |
| `shape` | `int32_t` | `2` | `Int32` | 形状。0=point 1=sphere 2=cone 3=box |
| `shapeRadius` | `float` | `0.15f` | `Float` | 形状の半径 |
| `coneAngleDeg` | `float` | `20.0f` | `Float` | コーン角 (度) |
| `boxExtents` | `DirectX::XMFLOAT3` | `{ 0.5f, 0.5f, 0.5f }` | `Float3` | ボックスの広がり |
| `lifetimeMin` | `float` | `1.2f` | `Float` | 寿命 (最小)。初期値 (範囲) |
| `lifetimeMax` | `float` | `2.2f` | `Float` | 寿命 (最大) |
| `speedMin` | `float` | `2.0f` | `Float` | 初速 (最小) |
| `speedMax` | `float` | `3.5f` | `Float` | 初速 (最大) |
| `sizeMin` | `float` | `0.10f` | `Float` | サイズ (最小) |
| `sizeMax` | `float` | `0.22f` | `Float` | サイズ (最大) |
| `colorBegin` | `DirectX::XMFLOAT4` | `{ 1.0f, 0.85f, 0.35f, 1.0f }` | `Color` | 開始色 |
| `colorEnd` | `DirectX::XMFLOAT4` | `{ 1.0f, 0.15f, 0.02f, 0.0f }` | `Color` | 終了色 |
| `sizeEndScale` | `float` | `0.25f` | `Float` | サイズ終端の倍率。寿命終端でのサイズ倍率 (線形) |
| `gravity` | `DirectX::XMFLOAT3` | `{ 0.0f, 1.5f, 0.0f }` | `Float3` | 重力。力場 |
| `wind` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 風 |
| `turbulence` | `float` | `0.0f` | `Float` | 乱流 |
| `blendMode` | `int32_t` | `0` | `Int32` | ブレンド。描画  2=distortion (M42d): 歪みバッファへ描き postfx で UV オフセット。強度は color のアルファで表現。 v1 制限: CPU バックエンド限定 (GPU は skip) / enablePostFx=false では描かれない 0=additive 1=alpha 2=distortio… |
| `seed` | `uint32_t` | `12345` | `UInt32` | シード。決定論  エミッタ別 RNG ストリームのシード (spec 7.3) |
| `maxParticles` | `int32_t` | `100000` | `Int32` | 最大数 |
| `playing` | `bool` | `true` | `Bool` | 再生中。ライフサイクル (M32a: 末尾 append。既定 = 従来挙動と同一)  false=放出停止 (生存粒子は生きる)。age/emitAccum 凍結 |
| `durationTicks` | `int32_t` | `0` | `Int32` | 長さ (tick)。放出ウィンドウ長 (tick)。0=無限 |
| `looping` | `bool` | `true` | `Bool` | ループ。durationTicks>0 のときウィンドウ末で巻き戻し再放出 |
| `burstCount` | `int32_t` | `0` | `Int32` | バースト数。ウィンドウ先頭 (age==0) の単発放出数 |
| `colorMid1` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 1.0f }` | `Color` | 中間色 1。多点グラデーション (M32a: begin/end + opt-in 中間キー。T∈(0,1) で有効、0=無効) |
| `colorMidT1` | `float` | `0.0f` | `Float` | 中間色 1 の t |
| `colorMid2` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 1.0f }` | `Color` | 中間色 2 |
| `colorMidT2` | `float` | `0.0f` | `Float` | 中間色 2 の t |
| `sizeMidScale` | `float` | `1.0f` | `Float` | サイズ中間の倍率 |
| `sizeMidT` | `float` | `0.0f` | `Float` | サイズ中間 t |
| `texture` | `AssetID` | `{}` | `AssetRef` | テクスチャ。テクスチャ / フリップブック (M32b)  空=procedural ソフト円 |
| `flipTilesX` | `int32_t` | `1` | `Int32` | フリップ列数 |
| `flipTilesY` | `int32_t` | `1` | `Int32` | フリップ行数 |
| `flipCycles` | `float` | `1.0f` | `Float` | フリップ周回数。寿命あたりのフリップブック周回数 |
| `softFadeDistance` | `float` | `0.0f` | `Float` | ソフトフェード距離。ソフトパーティクル (M32c)  >0 で深度フェード |
| `depthCollision` | `bool` | `false` | `Bool` | 深度バッファ衝突。深度バッファ衝突 (M42e: 末尾 append。hash 対象フィールド追加 = golden 再記録済)  GPU バックエンド限定の見た目効果 (spec 7.5 の等価規約に例外明記)。CPU は素通し。 深度は前フレームの描画結果 = 1 フレーム遅延 / 画面外・空ピクセルとは衝突しない true で GP… |
| `collisionBounce` | `float` | `0.4f` | `Float` 範囲 0.0〜1.0 | 衝突時の反発。反発係数 (0..1) |
| `velocityInheritance` | `float` | `0.0f` | `Float` | 速度の継承。M61a: A群拡張の共有フィールド (末尾 append。既定 = 従来挙動とビット同一)  hash 対象フィールドの追加 = 既存 .rep のハッシュ値は変わる (毎回録り直しなので bump 無し、 M59a2 と同じ扱い)。sizeof が変わるので snapshot 版は v5 へ (descCache の Ra… |
| `simulationSpace` | `int32_t` | `0` | `Int32` | シミュレーション空間。④ 0=ワールド 1=ローカル (実装は M61g) |
| `prewarmTime` | `float` | `0.0f` | `Float` | プリウォーム (秒)。⑤ >0 で開始時に事前シムする秒数 (M42追補 で GPU も先回しする) |
| `subframeEmission` | `bool` | `false` | `Bool` | サブフレーム放出。② true=放出を tick 内で等分散 (false=従来: tick 先頭一括) |
| `turbulenceMode` | `int32_t` | `0` | `Int32` | 乱流モード。⑧ 0=渦 (従来) 1=カールノイズ (実装は M61d) |
| `noiseFrequency` | `float` | `1.0f` | `Float` | ノイズ周波数。⑧ ノイズ空間周波数 (turbulenceMode=1 のみ) |
| `noiseSpeed` | `float` | `0.5f` | `Float` | ノイズ速度。⑧ ノイズ時間スクロール (turbulenceMode=1 のみ) |
| `emitFrom` | `int32_t` | `0` | `Int32` | 放出元。⑦ 0=形状ごとの既定 1=体積 2=表面 (実装は M61b) |
| `rotationMin` | `float` | `0.0f` | `Float` | 回転 (最小)。M63a: B群 (描画表現力) の共有フィールド (末尾 append。既定では B 群を使わない経路とビット同一)  ★既定値でビット同一になる根拠は 2 段構え: ①回転/コマは Pcg32::Range(0,0) が厳密に +0.0f を 返す ②そもそも ParticleUsesSpawnAttribs() が… |
| `rotationMax` | `float` | `0.0f` | `Float` | 回転 (最大) |
| `rotationSpeedMin` | `float` | `0.0f` | `Float` | 角速度 (最小)。C1 角速度の範囲 [rad/s]。rot = rot0 + rotVel * elapsed の閉形式 |
| `rotationSpeedMax` | `float` | `0.0f` | `Float` | 角速度 (最大) |
| `stretchScale` | `float` | `0.0f` | `Float` | 速度ストレッチ。C2 0=off。速度 1 あたり長軸を何倍伸ばすか (実装は M63b) |
| `stretchMax` | `float` | `4.0f` | `Float` | ストレッチ上限。C2 長軸倍率の上限 (カリング拡張量もこれで決まる) |
| `flipFps` | `float` | `0.0f` | `Float` | フリップ FPS。C3 0=従来の flipCycles 送り / >0 で寿命に依らない固定 fps |
| `flipBlend` | `bool` | `false` | `Bool` | フリップ補間。C3 true=隣り合うコマを frac で補間 (PS のサンプルが 2 回になる) |
| `flipRandomStart` | `bool` | `false` | `Bool` | フリップ開始をランダム化。C3 true=粒子ごとに開始コマをずらす (同 tick 湧きの同コマ解消) |
| `lightingMode` | `int32_t` | `0` | `Int32` | ライティング。C4 0=unlit (従来) 1=粒子単位 2=画素単位 (球面法線) |
| `lightWrap` | `float` | `0.5f` | `Float` 範囲 0.0〜1.0 | ラップ拡散。C4 ラップ拡散の回り込み量。0 で素の Lambert へ縮退 |
| `lightIntensity` | `float` | `1.0f` | `Float` | 受光の強さ。C4 受光の倍率 (煙を白飛びさせずに馴染ませる調整代) |
| `lightReceiveShadow` | `bool` | `true` | `Bool` | 影を受ける。C4 true=太陽の CSM 影を受ける (lightingMode=0 なら無視) |
| `collisionThickness` | `float` | `0.0f` | `Float` | 衝突の厚み。C5 深度サーフェスの想定厚み。貫通判定 pen < size0 + これ |
| `collisionFriction` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | 衝突時の摩擦。C5 接線成分の減衰 (0=従来のビット同一な純反射) |
| `collisionLifeLoss` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | 衝突時の寿命損失。C5 1 回の衝突で失う寿命の割合。1.0 = kill-on-collide |
| `collisionFloor` | `bool` | `false` | `Bool` | 解析床と衝突。C5 true=解析床とも衝突する (画面外でも効く proxy。任意形状は不可) |
| `collisionFloorY` | `float` | `0.0f` | `Float` | 解析床の高さ。C5 解析床の高さ |
| `fieldInfluence` | `float` | `0.0f` | `Float` 範囲 0.0〜10.0 | 場の流れへの追従。M96k: かき乱しフィールドの流れに乗る (末尾 append。0 = 場を引かない = 従来とビット同一)  加速度に fieldInfluence * (場の流れ - 粒子の速度) を足す。単位 1/s (場の流れへ寄せる速さ)。ローカル空間では無効 |
| `pendingBurst` | `int32_t` | `0` | 未登録 | 実行時 (非登録=非ハッシュ・非シリアライズ。スクリプト/エディタが即時バーストを積む)  次の Update で消費され 0 に戻る (常に tick 末ハッシュ前に 0) |

### `EffectComponent`

- 登録名 `Effect`、TypeId 27、フラグ なし
- 参照するファイル（Grep）: `EffectSystem`、`EngineAPI`
- 登録箇所のコメント: M32e: 合成エフェクトのライフサイクル。DestroyEntity + 子エミッタ playing を駆動 = hash 対象。

> 複数エミッタ/スプライト/トレイルの子階層を 1 つのエフェクトとして束ね、寿命を管理する。 エフェクト = プレハブ (子に複数エミッタ) + Animator (.anim.json で rate/color を時間変化) + この EffectComponent (ライフサイクル)。移動はルートの LocalTransform で行う (親子変換)。 **DestroyEntity と子エミッタの playing を駆動する = sim 構造変更なので hash 対象** (NoHash 無し)。 無ければ EffectSystem は完全 no-op。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `durationTicks` | `int32_t` | `120` | `Int32` | 長さ (tick)。放出フェーズ長 (tick)。0=手動制御 (自動停止しない) |
| `lingerTicks` | `int32_t` | `120` | `Int32` | 余韻 (tick)。放出停止後、残粒子の消滅を待つ猶予 (autoDestroy 用) |
| `elapsedTicks` | `int32_t` | `0` | `Int32` ReadOnly | 経過 (tick)。経過 tick (ReadOnly、sim 状態) |
| `playing` | `bool` | `true` | `Bool` | 再生中。false=停止 (elapsed 凍結) |
| `looping` | `bool` | `false` | `Bool` | ループ。true=duration 毎に elapsed 巻き戻し + 子エミッタ再開 (autoDestroy 無効) |
| `autoDestroy` | `bool` | `true` | `Bool` | 再生後に破棄。duration+linger 経過で自エンティティ (子孫ごと) 破棄 |

### `FeelTriggerComponent`

- 登録名 `FeelTrigger`、TypeId 94、フラグ なし
- 参照するファイル（Grep）: `FeelTriggerSystem`

> コードを書かずに手触りを鳴らす口: このエンティティの剛体の接触の法線力積が minImpulse を超えた tick に、 feel (.feel.json) を強さ clamp(力積 / fullImpulse, 0, maxIntensity) で鳴らす。鳴らしたら cooldownTicks の間は鳴らさない。 hash 対象 (cooldownLeft はエンジンが書く sim 状態)。物理の直後 (フェーズ 3.6 の末) に評価する

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `feel` | `AssetID` | `{}` | `AssetRef` | 手触り。.feel.json |
| `minImpulse` | `float` | `2.0f` | `Float` 範囲 0.0〜1000.0 | 鳴らす最小の力積。[N*s] これ未満の接触では鳴らさない (載っているだけの接触を除く) |
| `fullImpulse` | `float` | `10.0f` | `Float` 範囲 0.01〜1000.0 | 強さ 1 の力積。[N*s] この力積で強さ 1 |
| `maxIntensity` | `float` | `1.5f` | `Float` 範囲 0.0〜10.0 | 強さの上限。強さの上限 |
| `cooldownTicks` | `int32_t` | `6` | `Int32` 範囲 0.0〜600.0 | 間隔 (tick)。鳴らした後に鳴らさない tick 数 |
| `cooldownLeft` | `int32_t` | `0` | `Int32` ReadOnly | 残りの間隔 (tick)。残りの tick (エンジンが書く) |
| `pad` | `int32_t` | `0` | 未登録 | 明示パディング (スナップショットの生バイトに未初期化を残さない) |

### `SpringFollowComponent`

- 登録名 `SpringFollow`、TypeId 95、フラグ なし
- 参照するファイル（Grep）: `SpringFollowSystem`

> このエンティティの LocalTransform を、target の姿勢 (+ target 空間の offset) へ減衰付きばねで寄せる。 カメラの追従遅れ・追いかける小物・揺れ戻しの二次運動に使う。物理と同じゲート対象 (ヒットストップ中は止まる)。 target の姿勢は WorldMatrix ではなく LocalTransform の親子連鎖から組む (WorldMatrix は描画時にも更新される派生値で、 読むと「描画したかどうか」で sim が変わる)。hash 対象 (velocity / initialized はエンジンが書く sim 状態)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `target` | `EntityID` | `kNullEntity` | `EntityRef` | 追う相手。追う相手 (無効なら何もしない) |
| `offset` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | ずらし (相手の空間)。target のローカル空間でのずらし |
| `frequencyHz` | `float` | `3.0f` | `Float` 範囲 0.0〜30.0 | 位置の速さ (Hz)。位置のばねの固有振動数 (大きいほど速く追いつく) |
| `dampingRatio` | `float` | `1.0f` | `Float` 範囲 0.0〜4.0 | 減衰比。1 = 臨界減衰 (行き過ぎない)、1 未満 = 行き過ぎて揺れる |
| `rotationFrequencyHz` | `float` | `4.0f` | `Float` 範囲 0.0〜30.0 | 回転の速さ (Hz)。回転の追従の速さ (0 = 回転は追わない) |
| `velocity` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` ReadOnly | 速度。位置のばねの速度 (エンジンが書く) |
| `initialized` | `uint32_t` | `0` | `UInt32` ReadOnly | 初期化済み。初回は target の姿勢へ瞬間移動する (エンジンが書く) |

### `DisturbanceFieldComponent`

- 登録名 `DisturbanceField`、TypeId 96、フラグ なし
- 参照するファイル（Grep）: `DisturbanceDebugDraw`、`DisturbanceNoise`、`DisturbanceParams`、`DisturbanceRender`、`DisturbanceStep`、`SimSnapshot`

> 歩き・攻撃・風でかき乱され、時間で静止状態へ戻る格子の場。流れ (速度) は常に持ち、濃さ・跡・波紋は channels で選ぶ。 状態 (格子の中身) は Scene の DisturbanceState が持ち、ここは設定だけ。hash 対象。 sim が読むのは「見た目」の節より上の欄だけ (fog* と drawDebug は描画レーンが読む)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `shape` | `int32_t` | `0` | `Int32` | 形。0 = GroundLayer (地面を這う薄い層) / 1 = Volume (立体。濃さと流れだけ。跡・波紋は無視) |
| `cellsX` | `int32_t` | `128` | `Int32` | マス数 X |
| `cellsY` | `int32_t` | `1` | `Int32` | マス数 Y。GroundLayer では 1 に固定される |
| `cellsZ` | `int32_t` | `128` | `Int32` | マス数 Z |
| `cellSize` | `float` | `0.25f` | `Float` 範囲 0.05〜8.0 | マスの大きさ (m)。[m] 1 マスの辺 |
| `thickness` | `float` | `1.0f` | `Float` 範囲 0.05〜20.0 | 層の厚さ (m)。[m] GroundLayer の層の厚さ |
| `channels` | `uint32_t` | `1` | `UInt32` | チャネル。ビット: 1 = 濃さ / 2 = 跡 / 4 = 波紋 / 8 = 嵩 (GroundLayer だけ) |
| `restDensity` | `float` | `1.0f` | `Float` 範囲 0.0〜1.0 | 静止時の濃さ。静止状態の濃さ [0,1] |
| `densityKeep` | `float` | `0.99f` | `Float` 範囲 0.0〜1.0 | 濃さの残し率。1 tick で濃さが静止状態へ戻る残し率 (1 = 戻らない) |
| `velocityKeep` | `float` | `0.95f` | `Float` 範囲 0.0〜1.0 | 流れの残し率。流れの残し率 |
| `trailKeep` | `float` | `0.999f` | `Float` 範囲 0.0〜1.0 | 跡の残し率。跡の残し率 (1 = 永続) |
| `rippleSpeed` | `float` | `1.5f` | `Float` 範囲 0.0〜20.0 | 波紋の速さ (m/s)。[m/s] 波紋の広がる速さ |
| `rippleKeep` | `float` | `0.995f` | `Float` 範囲 0.0〜1.0 | 波紋の残し率。波紋の残し率 |
| `fogDensity` | `float` | `2.0f` | `Float` 範囲 0.0〜20.0 | 霧の消散係数 (1/m)。見た目 (sim は読まない)  濃さ 1 の消散係数 [1/m] |
| `fogColor` | `DirectX::XMFLOAT3` | `{ 1.0f, 1.0f, 1.0f }` | `Float3` | 霧の色 |
| `fogBrightness` | `float` | `1.0f` | `Float` 範囲 0.0〜10.0 | 霧の明るさ。自己照明の強さ |
| `fogSunLight` | `bool` | `false` | `Bool` | 霧に太陽光を当てる。true: 平行光 (太陽) を霧に当てる (影なし) |
| `autoFroxel` | `bool` | `true` | `Bool` | フロクセルを自動で回す。true: フロクセルが off でもこの場の霧のために自動で回す |
| `drawDebug` | `bool` | `false` | `Bool` | デバッグ描画。速度の矢印と濃さを debugLines に描く |
| `fogLocalLights` | `bool` | `false` | `Bool` | 霧を局所ライトで照らす。true: 点・スポットのライトを霧に当てる (最大 8 本、影なし。地面の霧だけ) |
| `pressureIterations` | `int32_t` | `20` | 要素ごとに補助関数・マクロで登録 | 流れのソルバ (sim が読む。見た目の欄の後ろに足してある)  圧力投影の Jacobi 反復回数 [0,64] (0 = 投影しない) |
| `windScale` | `float` | `1.0f` | 要素ごとに補助関数・マクロで登録 | PhysicsEnvironment の風 (xz) に掛ける倍率。0 = 風の影響なし |
| `buoyancy` | `float` | `0.0f` | `Float` | 浮力。Volume のみ: 静止濃度より濃いぶんだけ上へ加速する [m/s^2 / 濃さ]。0 = 浮力なし |
| `followTarget` | `EntityID` | `kNullEntity` | `EntityRef` | 追従する相手。追従 (sim が読む)  生きていれば、その位置を中心に格子を整数セル単位でずらす。null = 固定 |
| `followMargin` | `int32_t` | `4` | 要素ごとに補助関数・マクロで登録 | 中心とのずれがこのセル数以上になった step でずらす [1, 格子の半分] |
| `followTerrain` | `bool` | `false` | `Bool` | 地形に沿う。地形に沿う (sim が読む。変えたら作り直す)  true: GroundLayer の層の下端を列ごとに地形の高さへ置く (焼き込み。Volume は無視) |
| `ignoreColliders` | `bool` | `false` | `Bool` | コライダーを無視。嵩チャネルの場だけ: true でコライダー (剛体・静的・CharacterController) が嵩を押しのけない。 旧 pad2 の先頭 1 バイト (既定 false = 0 なので既存シーンの生バイトは不変) |
| `pad2` | `uint8_t[2]` | `{}` | 未登録 | 明示パディング (生バイトに未初期化を残さない) |
| `noiseStrength` | `float` | `0.0f` | `Float` | ノイズの強さ。霧のノイズ (見た目。sim と FieldSample は読まない)  霧の濃さに σ × (1 + 強さ × (2n - 1)) を掛けてムラを付ける (n = ノイズ [0,1]。平均の濃さは変えない)。 数値のノイズ (3D の fBm) とマップのノイズ (テクスチャを真上から敷く) は重ねて使える。強さ 0 =… |
| `noiseScale` | `float` | `4.0f` | `Float` 範囲 0.1〜100.0 | ノイズの大きさ (m)。[m] ノイズの模様の大きさ (1 周期) |
| `noiseOctaves` | `int32_t` | `3` | 要素ごとに補助関数・マクロで登録 | 重ねる回数 [1,6] |
| `noiseEvolve` | `float` | `0.15f` | `Float` | ノイズの変化の速さ。模様の形が変わる速さ [1/s] (ノイズの 3 次元目を進める) |
| `noiseScroll` | `DirectX::XMFLOAT3` | `{ 0.3f, 0.0f, 0.1f }` | `Float3` | ノイズの流れ (m/s)。[m/s] 模様が流れる速度 (ワールド) |
| `noiseMapStrength` | `float` | `0.0f` | `Float` | マップノイズの強さ。マップのノイズの強さ [0,1] |
| `noiseMap` | `AssetID` | `{}` | `AssetRef` | ノイズマップ。マップ (R を使う。リニアで読む。空 = マップなし) |
| `noiseMapScale` | `float` | `8.0f` | `Float` 範囲 0.1〜200.0 | マップの大きさ (m)。[m] マップ 1 枚がワールドで覆う辺の長さ (繰り返して敷く) |
| `noiseMapScroll` | `DirectX::XMFLOAT2` | `{ 0.2f, 0.0f }` | `Float2` | マップの流れ (m/s)。[m/s] マップが流れる速度 (ワールドの x, z) |
| `massGravity` | `float` | `0.03f` | 要素ごとに補助関数・マクロで登録 | 霧の嵩 (sim が読む。旧 pad3 の 4 バイトを使う = 大きさは不変)  嵩の重力 [1/tick、0 〜 kMaxMassGravity]。押しのけた穴を周りの嵩が埋める速さ (0 = 埋まらない) |
| `pushMargin` | `float` | `0.0f` | `Float` | 押しのけの余白 (m)。コライダーによる押しのけの既定値 (嵩チャネル。sim が読む。DisturbancePusher を付けた物はそちらが優先)  [m] コライダーの形からさらに外側まで押しのける幅 [0, kMaxPushMargin] |
| `pushStrength` | `float` | `1.0f` | `Float` | 押しのけの強さ。押しのける割合 [0,1] (1 = 中を空にする / 0.5 = 半分残す / 0 = 押しのけない) |

### `DisturbancePusherComponent`

- 登録名 `DisturbancePusher`、TypeId 98、フラグ なし
- 参照するファイル（Grep）: `DisturbanceStep`、`SimSnapshot`

> コライダー (または CharacterController) を持つエンティティに付けると、嵩チャネルの場での押しのけ方を 場の既定値 (pushMargin / pushStrength) の代わりにこの値にする。コライダーが無ければ何もしない。hash 対象

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `margin` | `float` | `0.0f` | `Float` | 押しのけの余白 (m)。[m] 形からさらに外側まで押しのける幅 [0, kMaxPushMargin] |
| `strength` | `float` | `1.0f` | `Float` | 押しのけの強さ。押しのける割合 [0,1] (0 = この物は押しのけない) |

### `DisturbanceSourceComponent`

- 登録名 `DisturbanceSource`、TypeId 97、フラグ なし
- 参照するファイル（Grep）: `DisturbanceStep`、`SimSnapshot`

> このエンティティの動き (Moving) か定常の吹き出し (Constant) で、全ての有効な場を毎 tick かき乱す。 Moving の速度は CharacterController → 非 kinematic Rigidbody → 位置の差分の順に自動で取る。hash 対象

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `mode` | `int32_t` | `0` | `Int32` | モード。0 = Moving / 1 = Constant |
| `offset` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | ずらし。エンティティのローカル空間での位置のずらし |
| `radius` | `float` | `0.75f` | `Float` 範囲 0.0〜20.0 | 半径 (m)。[m] 影響半径 |
| `strength` | `float` | `0.5f` | `Float` 範囲 0.0〜1.0 | 流れの強さ。流れの混ぜ率 (1 tick あたり) |
| `fullSpeed` | `float` | `3.0f` | `Float` 範囲 0.0〜50.0 | 最大効果の速さ (m/s)。[m/s] この速さで濃さ・波紋の係数が 1 (<= 0 なら常に 1) |
| `densityDelta` | `float` | `-0.3f` | `Float` 範囲 -1.0〜1.0 | 濃さの増減。[-1,1] 負 = 晴らす / 正 = 足す (煙) |
| `trailDepth` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | 跡の深さ。跡の深さ [0,1] (速さに依らない) |
| `ripple` | `float` | `0.0f` | `Float` 範囲 -2.0〜2.0 | 波紋の高さ (m)。[m] 波紋の高さ |
| `constantVelocity` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 定常の流れ。Constant の流れ (エンティティのローカル空間) |
| `prevPos` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` ReadOnly | 前の位置。前 tick の位置 (エンジンが書く) |
| `prevValid` | `uint32_t` | `0` | `UInt32` ReadOnly | 前の位置が有効。prevPos が有効か (エンジンが書く) |

## 5. 前提と落とし穴

- `ParticleEmitterComponent` は定義データとシードだけを持つ。プール、乱数ストリーム、放出の累積はバックエンドが `EntityID` で管理する（ヘッダのコメント）。CPU と GPU の両方のバックエンドが同じデータを読む。
- 末尾に足したフィールドは、既定値で旧経路とビット同一になるように決めてある（M32a、M42e、M61a、M63a の登録コメント）。
- `pendingBurst` は登録しない実行時の値で、ハッシュにも保存にも入らない。

## 6. 関連

- [Components.md](Components.md) — 索引、登録順、フラグ
- [README.md](README.md) — ECS 全体
- [Engine/Engine/Particles](../../Engine/Particles/README.md)、[Engine/Engine/Disturbance](../../Engine/Disturbance/README.md)
