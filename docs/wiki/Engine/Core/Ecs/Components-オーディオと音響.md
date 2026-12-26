# 組み込みコンポーネント — オーディオと音響

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h)、[`Components.cpp`](../../../../../src/Engine/Core/Ecs/Components.cpp) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4（Object Model）、§11.2 |
| 確認したコミット | `2863e97` |

## 1. 役割

音の再生、音響伝播、音で動くエージェント、合成音。索引と登録順の説明は [Components.md](Components.md) にある。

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
| [`AudioListenerComponent`](#audiolistenercomponent) | `AudioListener` | 28 | 1 |
| [`AudioSourceComponent`](#audiosourcecomponent) | `AudioSource` | 29 | 15 |
| [`AcousticVolumeComponent`](#acousticvolumecomponent) | `AcousticVolume` | 45 | 9 |
| [`AcousticEmitterComponent`](#acousticemittercomponent) | `AcousticEmitter` | 46 | 10 |
| [`AcousticListenerComponent`](#acousticlistenercomponent) | `AcousticListener` | 47 | 8 |
| [`LightSeekerComponent`](#lightseekercomponent) | `LightSeeker` | 48 | 5 |
| [`AgentBrainComponent`](#agentbraincomponent) | `AgentBrain` | 49 | 13 |
| [`AcousticAudioComponent`](#acousticaudiocomponent) | `AcousticAudio` | 50 | 23 |
| [`WaveSoundComponent`](#wavesoundcomponent) | `WaveSound` | 51 | 1 |
| [`ModalSoundComponent`](#modalsoundcomponent) | `ModalSound` | 61 | 7 |

## 4. 各コンポーネント

### `AudioListenerComponent`

- 登録名 `AudioListener`、TypeId 28、フラグ kComponentNoHash
- 参照するファイル（Grep）: `AudioSourceSystem`。Editor の 2 ファイル
- 登録箇所のコメント: M45e: 3D オーディオ。**出力 sink であり決定論レーン外なので kComponentNoHash** (WorldHasher.cpp が NoHash を丸ごとスキップする)。

> 3D 定位の基準点。シーン内の **最初の active な 1 個** (entity.index 最小) を使い、 無ければ primary カメラへフォールバックする (SkyboxComponent と同じ「最初の 1 個」規約)。 位置と向きは WorldMatrix から取る (+Z = 前、+Y = 上。X3DAudio もエンジンも左手系)。 **オーディオは決定論レーン外の出力 sink なので kComponentNoHash** = 既存シーンのハッシュ不変。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `enabled` | `bool` | `true` | `Bool` | 有効。false = このリスナーを無視 (複数置いて切り替える用) |

### `AudioSourceComponent`

- 登録名 `AudioSource`、TypeId 29、フラグ kComponentNoHash
- 参照するファイル（Grep）: `AudioSourceSystem`、`SoundAsset`。Editor の 4 ファイル

> シーンに置く音源。再生パラメータの本体は `.sound.json` (SoundAsset) 側にあり、 ここはその **インスタンス毎の上書き**を持つ。**kComponentNoHash** (上と同じ理由)。  上書きの規約: - volume / pitch は アセット値への **乗算** (1.0 = アセットのまま) - loop は 3 値: -1 = アセット既定 / 0 = ループしない / 1 = ループする - bus は空文字列 = アセット既定。非空なら実行中ミキサーの名前で解決 - priority は -1 = アセット既定 - **3D 系 (spatialBlend 以下) は overrideAttenuation != 0 のときだけ効く** — 既定ではアセット 1 箇所を直せば全インスタンスに効く方が扱いやすいため

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `sound` | `AssetID` | `{}` | `AssetRef` | サウンド。★フィールド名は `sound` にすること。`clip` は AnimatorComponent.clip = アニメーションクリップの既存規約で、被せると Inspector の AssetRef ピッカーが壊れる .sound.json の GUID |
| `playOnAwake` | `bool` | `true` | `Bool` | 起動時に再生。Play 開始時 (と生成時) に自動再生する |
| `loop` | `int32_t` | `-1` | `Int32` | ループ。-1 = アセット既定 / 0 = 単発 / 1 = ループ |
| `volume` | `float` | `1.0f` | `Float` 範囲 0.0〜1.0 | 音量。アセット volume への乗算 |
| `pitch` | `float` | `1.0f` | `Float` 範囲 0.25〜4.0 | ピッチ。アセット pitch への乗算 |
| `mute` | `bool` | `false` | `Bool` | ミュート。true = 無音 (再生自体は続く) |
| `priority` | `int32_t` | `-1` | `Int32` | 優先度。-1 = アセット既定。大きいほど重要 (VoicePolicy と同じ規約) |
| `bus` | `char[64]` | `{}` | `String64` | バス。空 = アセット既定 |
| `overrideAttenuation` | `bool` | `false` | `Bool` | 減衰を上書き。true = 以下の 3D 値でアセットを上書きする |
| `spatialBlend` | `float` | `1.0f` | `Float` 範囲 0.0〜1.0 | spatial blend。0 = 2D (定位も減衰もドップラーも無し) / 1 = フル 3D |
| `minDistance` | `float` | `1.0f` | `Float` 範囲 0.01〜1000.0 | 最小距離。これより近ければ減衰なし |
| `maxDistance` | `float` | `50.0f` | `Float` 範囲 0.02〜10000.0 | 最大距離。これ以遠は無音 (SpatialMath.h の規約) |
| `rolloff` | `int32_t` | `0` | `Int32` | 減衰カーブ。SoundRolloff: 0=Logarithmic 1=Linear 2=Inverse |
| `dopplerScale` | `float` | `1.0f` | `Float` 範囲 0.0〜5.0 | ドップラー。0 = ドップラー無効 (速度推定ごとスキップされる) |
| `reverbSend` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | リバーブ送り。リバーブバスへの送り量 (0 = ドライのみ) |

### `AcousticVolumeComponent`

- 登録名 `AcousticVolume`、TypeId 45、フラグ なし
- 参照するファイル（Grep）: `AcousticField`
- 登録箇所のコメント: 音のボクセル場を張る箱。**この 1 個の有無が音響システム全体の存在ゲート**。 hash 対象 — グリッドの形は波の到達セルを決める sim 入力そのもの

> 音のボクセル場を張る箱 (存在ゲート)。グリッドは軸平行で回転は無視。hash 対象

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `dimX` | `int32_t` | `64` | `Int32` 範囲 1.0〜256.0 | セル数 X。セル数。範囲は dim*cellSize/2 の導出値 |
| `dimY` | `int32_t` | `16` | `Int32` 範囲 1.0〜256.0 | セル数 X。セル数。範囲は dim*cellSize/2 の導出値 |
| `dimZ` | `int32_t` | `64` | `Int32` 範囲 1.0〜256.0 | セル数 X。セル数。範囲は dim*cellSize/2 の導出値 |
| `cellSize` | `float` | `0.5f` | 要素ごとに補助関数・マクロで登録 | [m]。伝播速度 = cellSize * 60 / ticksPerRing |
| `navCellRatio` | `int32_t` | `2` | `Int32` 範囲 1.0〜8.0 | 航法グリッドの間引き比 (音響 N セル → 航法 1 セル) |
| `blockLayerMask` | `uint32_t` | `0xFFFFFFFFu` | `UInt32` | 音を遮るコライダーのレイヤー (Raycast の mask と同じ) |
| `enabled` | `bool` | `true` | `Bool` | 有効 |
| `glowKeepPerTick` | `float` | `0.0f` | 要素ごとに補助関数・マクロで登録 | 残光の見た目 (M65h 追補)。描画にしか効かないが、生バイトはハッシュに載る  減衰率 [/tick]。0 または >= 1.0 = 既定 0.995。uint8 の切り捨てで最長 ~4.25 秒 |
| `glowIntensity` | `float` | `1.0f` | `Float` 範囲 0.0〜4.0 | ライティングへ合成する明るさ |
| `glowAlbedoMix` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | 強い残光にだけ面の albedo を混ぜる割合 [0,1] |
| `glowDecayEveryTicks` | `int32_t` | `0` | 要素ごとに補助関数・マクロで登録 | N tick に 1 回だけ減衰 (0 / 1 = 毎 tick、上限 16)。~4.25 秒を超える唯一の口。位相は tick 番号 |

### `AcousticEmitterComponent`

- 登録名 `AcousticEmitter`、TypeId 46、フラグ なし
- 参照するファイル（Grep）: `AcousticField`、`WatcherFpsCamera`、`WavePinger`
- 登録箇所のコメント: 音を出す口。pending* を書くと次の音響フェーズで波が 1 本生まれる。 travelAccum / cooldown は **sim 状態** (エンジンが書く) なので hash 対象のまま置く

> 音を出す口 (TypeId =46)。pending* を書くと次の音響フェーズで波が 1 本生まれ、 エンジンが pending* を 0 へ戻す

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `pendingLoudness` | `float` | `0.0f` | 要素ごとに補助関数・マクロで登録 | > 0 で発音 |
| `pendingRadiusM` | `float` | `0.0f` | `Float` | 発音の到達距離。到達距離 [m]。maxRing = radiusM / cellSize (切り捨て) |
| `pendingTone` | `int32_t` | `0` | `Int32` 範囲 0.0〜3.0 | 音色。音色 0..3 (描画の色と敵の反応の区別) |
| `ticksPerRing` | `int32_t` | `1` | `Int32` | 波面の分周。大きいほどゆっくり広がる |
| `autoFootstep` | `bool` | `false` | `Bool` | 足音を自動生成。CharacterController の移動距離から足音を自動生成 |
| `stepDistanceM` | `float` | `0.8f` | `Float` | 歩幅。足音 1 歩ぶんの移動距離 [m] |
| `travelAccum` | `float` | `0.0f` | `Float` ReadOnly | 歩幅の累積。歩幅の累積。sim 状態 |
| `cooldownTicks` | `int32_t` | `0` | `Int32` | 発音間隔。連続発音の下限間隔 (0 = 制限なし) |
| `cooldown` | `int32_t` | `0` | `Int32` ReadOnly | 発音待ち。残り tick。sim 状態 |
| `footstepGain` | `float` | `1.0f` | 要素ごとに補助関数・マクロで登録 | 足音の振幅と到達距離に乗算。0 以下 = 1.0。★聴者の判定に効く = sim 入力 (.rep に影響) |

### `AcousticListenerComponent`

- 登録名 `AcousticListener`、TypeId 47、フラグ なし
- 参照するファイル（Grep）: `AcousticDebugDraw`、`AcousticField`、`AgentSystem`、`PerceptionSystem`。Editor の 1 ファイル
- 登録箇所のコメント: 音を聞く耳。★ミラーに kFieldNoSerialize を付けないこと — 付けるとハッシュ対象から 外れて「波がいつ・どこから届いたか」の被覆が丸ごと消える (PlayerInput と同じ罠)

> 音を聞く耳 (TypeId =47)。エンジンが毎 tick 書く鏡 (PlayerInputComponent と同型)。 ★kFieldNoSerialize を付けない — ハッシュから外れ、波の到達を replay_verify が検査できなくなる

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `threshold` | `float` | `0.02f` | `Float` | 聴取しきい値。この強度未満の到達は無視する (作者が設定する唯一の値) |
| `lastHeardTick` | `uint64_t` | `0` | `UInt64` ReadOnly | 最終聴取 tick。以下は sim 状態  0 = まだ一度も聞いていない |
| `lastHeardPos` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` ReadOnly | 最終聴取位置。推定位置 (角を曲がった音は曲がり角の側) |
| `lastLoudness` | `float` | `0.0f` | `Float` ReadOnly | 最終聴取の大きさ |
| `lastSourceEntity` | `EntityID` | `kNullEntity` | `EntityRef` ReadOnly | 最終音源。自分の音の除外にも使う |
| `lastTone` | `int32_t` | `0` | `Int32` ReadOnly | 最終音色 |
| `hearAgents` | `bool` | `true` | 要素ごとに補助関数・マクロで登録 | 聞かない音 (スクリプトが書く = sim 入力)。届いてから打ち消さず、配らない  false = AgentBrain 持ちが出した波を聞かない |
| `ignoreSource` | `EntityID` | `kNullEntity` | 要素ごとに補助関数・マクロで登録 | この実体が出した波を聞かない |

### `LightSeekerComponent`

- 登録名 `LightSeeker`、TypeId 48、フラグ なし
- 参照するファイル（Grep）: `AgentSystem`、`WatcherLightTool`
- 登録箇所のコメント: 光に寄る目。光源は既存の LightComponent をそのまま読む (新しい光の概念を作らない)

> 光に寄る目 (M65f、TypeId =48)。光源は既存の LightComponent (hash 対象 = 光の設置が sim 入力)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `attractRadius` | `float` | `12.0f` | `Float` | 感知半径。この距離までの光を見る [m] |
| `minIntensity` | `float` | `0.05f` | 要素ごとに補助関数・マクロで登録 | これ未満の光は見えない |
| `nearestLight` | `EntityID` | `kNullEntity` | `EntityRef` ReadOnly | 最寄りの光。以下は sim 状態 |
| `nearestPos` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` ReadOnly | 最寄りの光の位置 |
| `nearestStrength` | `float` | `0.0f` | `Float` ReadOnly | 最寄りの光の強さ |

### `AgentBrainComponent`

- 登録名 `AgentBrain`、TypeId 49、フラグ なし
- 参照するファイル（Grep）: `AcousticField`、`AgentSystem`。Editor の 2 ファイル
- 登録箇所のコメント: 敵の共通思考。**性格づけはこのフィールド値だけ** — 遷移表は 5 状態固定でコードに持つ

> 敵の共通思考 (M65f、TypeId =49)。5 状態固定。性格づけ = 載っているセンサーとこのフィールド値

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `state` | `int32_t` | `0` | `Int32` | 状態。0=巡回 1=警戒 2=探索 3=追跡 4=帰還。sim 状態 |
| `stateTicks` | `int32_t` | `0` | `Int32` ReadOnly | 状態経過 tick。現在状態に入ってからの tick。sim 状態 |
| `home` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 帰還先。帰還先 (初回 Update で現在地を焼く) |
| `target` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` ReadOnly | 目標。sim 状態 |
| `alertTicks` | `int32_t` | `30` | 要素ごとに補助関数・マクロで登録 | 警戒 (自分の波を止める) 時間 |
| `searchTicks` | `int32_t` | `180` | `Int32` | 探索時間 |
| `loseTicks` | `int32_t` | `120` | `Int32` | 追跡を諦める時間。追跡を諦めるまでの無音時間 |
| `memoryTicks` | `int32_t` | `600` | `Int32` | 記憶時間。調べ終えた場所を覚えている時間 |
| `walkSpeed` | `float` | `1.2f` | `Float` | 歩行速度。[m/s] 巡回 / 探索 |
| `runSpeed` | `float` | `3.0f` | `Float` | 走行速度。[m/s] 追跡 |
| `emitEveryTicks` | `int32_t` | `45` | `Int32` | 自発音の間隔。自分が音を出す間隔。警戒中は出さない |
| `emitLoudness` | `float` | `0.35f` | `Float` | 自発音の大きさ |
| `emitPhase` | `int32_t` | `0` | `Int32` ReadOnly | 自発音の位相。sim 状態 |

### `AcousticAudioComponent`

- 登録名 `AcousticAudio`、TypeId 50、フラグ kComponentNoHash
- 参照するファイル（Grep）: `AcousticAudio`、`AudioSourceSystem`
- 登録箇所のコメント: ---- M68a: 音響 × オーディオの調整卓 (TypeId 50、末尾 append) ---- ★**kComponentNoHash** — 出力レーンしか触らないので、WorldHasher が丸ごとスキップする (AudioListener / AudioSource と同じ根拠)。 ★実行中に Inspector で全部触れることが設計の一部。調整値は耳でしか決まらないので、 「触っても replay が割れない」ことがそのまま作業速度になる。

> 音響伝播を実際の音へ差し込む調整卓 (M68a、TypeId =50)。kComponentNoHash = 実行中に動かしても .rep は変わらない

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `enabled` | `bool` | `true` | `Bool` | 有効 |
| `probeMaxRing` | `int32_t` | `96` | `Int32` 範囲 1.0〜256.0 | リスナー場  96 セル = 48m。★上限を超えた音は Occluded に落ちて段差が出る (削ってもコストは変わらない) |
| `bendFullM` | `float` | `8.0f` | `Float` 範囲 0.5〜64.0 | 遮蔽・回折  回り込みがこの長さで LPF が床に着く |
| `lpfFloor` | `float` | `0.25f` | `Float` 範囲 0.0〜1.0 | 回折 LPF の下限 (0 = 完全に潰す) |
| `occludedGain` | `float` | `0.15f` | `Float` 範囲 0.0〜1.0 | 届かない音の音量 |
| `occludedLpf` | `float` | `0.10f` | `Float` 範囲 0.0〜1.0 | 同 LPF |
| `smoothTicks` | `int32_t` | `6` | `Int32` 範囲 0.0〜120.0 | gain/lpf/位置の半減期 [tick]。0 = スナップ |
| `roomProbeM` | `float` | `6.0f` | `Float` 範囲 1.0〜32.0 | 部屋の残響 (M68b)  開放度を測る半径 [m] |
| `openSmall` | `float` | `0.30f` | `Float` 範囲 0.0〜1.0 | ★開放度は局所の自由体積で、「部屋の隅」と「廊下の端」を区別できない (v1 の割り切り) 開放度 → 補間パラメータ t の下端 |
| `openLarge` | `float` | `0.8f` | `Float` 範囲 0.0〜1.0 | 同 上端 |
| `roomSmoothTicks` | `int32_t` | `18` | `Int32` 範囲 0.0〜300.0 | 残響の半減期 [tick] |
| `reverbSmall` | `int32_t` | `3` | `Int32` 範囲 0.0〜10.0 | 狭い側のプリセット index (SmallRoom) |
| `reverbLarge` | `int32_t` | `6` | `Int32` 範囲 0.0〜10.0 | 広い側 (Hall = MEDIUMHALL) |
| `detourWet` | `float` | `0.25f` | `Float` 範囲 0.0〜1.0 | Detour / Occluded に足すリバーブ送り |
| `waveVolume` | `float` | `1.0f` | `Float` 範囲 0.0〜4.0 | 鳴る波 (M68b)  波の振幅 → 音量の係数 |
| `minWaveVolume` | `float` | `0.10f` | `Float` 範囲 0.0〜1.0 | これ未満は鳴らさない。カーブ前の線形振幅で判定 |
| `waveVolumeExp` | `float` | `1.0f` | `Float` 範囲 0.25〜4.0 | 聴感カーブ: 音量 = (振幅 × waveVolume)^waveVolumeExp |
| `waveReverbSend` | `float` | `0.35f` | `Float` 範囲 0.0〜1.0 |  |
| `waveRolloff` | `int32_t` | `0` | `Int32` 範囲 0.0〜2.0 | ★0 = Logarithmic。逆二乗 (2) は使わない — EnergyAt はエネルギー、volume は振幅なので無音になる |
| `toneSound0` | `char[64]` | `{}` | `String64` | 音色 0 の音。tone 0..3 → .sound.json の名前 (または生クリップの stem)。空 = 鳴らさない |
| `toneSound1` | `char[64]` | `{}` | `String64` | 音色 1 の音 |
| `toneSound2` | `char[64]` | `{}` | `String64` | 音色 2 の音 |
| `toneSound3` | `char[64]` | `{}` | `String64` | 音色 3 の音 |

### `WaveSoundComponent`

- 登録名 `WaveSound`、TypeId 51、フラグ kComponentNoHash
- 参照するファイル（Grep）: `AcousticAudio`
- 登録箇所のコメント: ImpactSynth: 発音元ごとの波の音 (=51)。音レーン専用なので NoHash。 付けなければ床材 → tone マップに従う = 既存シーンの音は 1 音も変わらない

> 発音元ごとの「波の音」(TypeId =51)。kComponentNoHash。 付けた = sound で鳴る (空 = 無音) / 付けない = 床材 → AcousticAudio の tone マップ。 選択規則の正本は AcousticAudio.cpp の ResolveWaveShotSound。足音には付けない (床材で決まる)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `sound` | `char[64]` | `{}` | 要素ごとに補助関数・マクロで登録 | .sound.json / .impact.json の名前キー。空 = 無音 |

### `ModalSoundComponent`

- 登録名 `ModalSound`、TypeId 61、フラグ kComponentNoHash
- 参照するファイル（Grep）: `AcousticAudio`、`AudioSourceSystem`、`ModalAudio`。Editor の 2 ファイル
- 登録箇所のコメント: M76f: Deep-Modal 衝突音 (TypeId=61、**末尾 append**)。ModalSound を持つ物だけ接触音が モーダル合成に差し替わる (無ければ従来の WaveSound / 床材 / tone のまま)。 kComponentNoHash — sim 状態はゼロ (WaveSoundComponent と同じ音レーン)

> Deep-Modal 衝突音 (M76f、TypeId=61)。**kComponentNoHash** — WaveSoundComponent と同じ音レーンで、 sim には 1 バイトも影響しない。付けた発音元は接触のたびに CollectModalImpacts / AudioSourceSystem がモーダル合成 (学習済み 3D-CNN → 再帰共振器) で鳴らす。 メッシュがまだ焼けていない (Baking/Failed/未登録) 間は WaveSound / 床材 / tone の従来経路が そのまま鳴る (段階移行、AcousticAudio.cpp の ResolveWaveShotSound 冒頭が焼き上がりを見て黙らせる)。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `mesh` | `AssetID` | `{}` | `AssetRef` | メッシュ。空 = 自分 + 子孫の MeshRenderer から解決 (規則は ResolveModalMesh、M76j) |
| `gain` | `float` | `1.0f` | `Float` | 音量 |
| `maskThreshold` | `float` | `0.0f` | `Float` | マスク閾値。≤0 は .dmnet ヘッダの既定 (DmNetHeader.maskThreshold) を使う |
| `cooldownTicks` | `int32_t` | `3` | `Int32` | クールダウン (tick)。この tick 数だけ同じ発音元の再発音を止める (Played 成立時に起点を更新) |
| `sizeScale` | `float` | `1.0f` | `Float` | サイズ倍率。σ3 の L_obj (spec §4.1 手順 6) に追加で掛ける倍率 |
| `maxDistance` | `float` | `30.0f` | `Float` | 最大距離。AudioSpatial.maxDistance (これ以遠は無音) |
| `muteWave` | `bool` | `true` | `Bool` | 波の耳出しを消す。true: 焼き上がったら WaveSound 側の耳出しを黙らせる |

## 5. 前提と落とし穴

- ハッシュの扱いが型で分かれる。`AudioListenerComponent`、`AudioSourceComponent`、`AcousticAudioComponent`、`WaveSoundComponent`、`ModalSoundComponent` は `kComponentNoHash`（ワールドハッシュ対象外）。`AcousticVolumeComponent`、`AcousticEmitterComponent`、`AcousticListenerComponent`、`LightSeekerComponent`、`AgentBrainComponent` はハッシュ対象である。後者をシミュレーションの外の値で書き換えない。

## 6. 関連

- [Components.md](Components.md) — 索引、登録順、フラグ
- [README.md](README.md) — ECS 全体
- [Engine/Engine/Audio](../../Engine/Audio/README.md)、[Engine/Engine/Acoustic](../../Engine/Acoustic/README.md)
