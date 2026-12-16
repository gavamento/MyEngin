# Audio/Spatial — 3D 定位の純関数と音響 × オーディオの橋渡し

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Audio/Spatial/`](../../../../../../src/Engine/Engine/Audio/Spatial/) |
| 層 | Engine（出力レーン） |
| 関連する仕様 | [ADR-017](../../../../../adr/ADR-017-acoustic-audio.md)（音響 × オーディオ）、[engine_spec.md](../../../../../../engine_spec.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

- `SpatialMath.h`: 距離減衰カーブ、ドップラー用の速度推定。XAudio2・X3DAudio・ECS に依存しない純関数。
- `AcousticAudio.h` / `.cpp`: 音響の場（`AcousticField`）を「耳へ出す」橋渡し。リスナーを原点にした距離場（`AcousticProbe`）、遮蔽・回折の整形（`ShapeAcousticSpatial`）、部屋の残響の補間、波の一発再生（`MakeWaveShotPlay`）。詳細は [AcousticAudio](AcousticAudio.md)。

受け持たない。

- X3DAudio の呼び出しと行列の組み立て → [Playback/AudioSystem.md](../Playback/AudioSystem.md)
- 波の伝播そのもの（占有・Dial 法・波スロット表）→ [Acoustic/README.md](../../Acoustic/README.md)

どちらも決定論レーンの外。sim はこの結果を一切読まない。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`SpatialMath.h`](../../../../../../src/Engine/Engine/Audio/Spatial/SpatialMath.h) | `AudioVec3`、`RolloffGain`、`BuildRolloffCurve`、`VelocitySample` / `UpdateVelocitySample` |
| [`AcousticAudio.h`](../../../../../../src/Engine/Engine/Audio/Spatial/AcousticAudio.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Spatial/AcousticAudio.cpp) | リスナー場、整形、残響補間、波の一発再生。[AcousticAudio](AcousticAudio.md) |
| [`AcousticAudioSelfTest.h`](../../../../../../src/Engine/Engine/Audio/Spatial/AcousticAudioSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Spatial/AcousticAudioSelfTest.cpp) | `RunAcousticAudioSelfTest`（スイート名 `acousticaudio`）。[AcousticAudio](AcousticAudio.md) §9 |

## 3. 全体図

```mermaid
flowchart LR
    SM["SpatialMath.h<br>RolloffGain / BuildRolloffCurve<br>UpdateVelocitySample"]
    AS["AudioSystem<br>ApplySpatialToVoice"]
    ASS["AudioSourceSystem"]
    AA["AcousticAudio<br>ShapeAcousticSpatial"]
    AF["AcousticField<br>（Acoustic）"]
    SM -->|"カーブ点列"| AS
    ASS -->|"速度推定"| SM
    ASS --> AA
    AF -->|"読むだけ"| AA
    AA -->|"AudioSpatial を書き換え"| AS
    SM -->|"RolloffGain"| AF
```

`AcousticField.h` は `AcousticAudio.h` を include しない。include の向きは Engine/Audio → Engine/Acoustic の一方向（ヘッダのコメント）。`EnergyAt`（Acoustic 側）は `RolloffGain` を使うので、距離減衰の式の正本は `SpatialMath.h` の 1 か所。

## 4. 主要な型（`SpatialMath.h`）

### 4.1 `AudioVec3` と `AudioCurvePoint`

`AudioVec3` は `x` / `y` / `z`（既定 0）の最小 POD。DirectXMath を `AudioSystem.h` へ引き込まないために使う。`AudioCurvePoint` は `distance`（`maxDistance` で正規化した 0..1）と `dsp`（既定 1）の 1 点。`kMaxRolloffCurvePoints` は 16。

### 4.2 `VelocitySample`

| メンバー | 型 | 意味 |
|---|---|---|
| `position` | `AudioVec3` | 最後にサンプルした位置 |
| `velocity` | `AudioVec3` | 平滑化済み速度 [m/s] |
| `tick` | `uint64_t` | 最後にサンプルした `tickIndex` |
| `valid` | `bool` | false = 初回（速度 0 で立ち上げる） |

## 5. アルゴリズム

### 5.1 距離減衰 `RolloffGain(rolloff, minDistance, maxDistance, d)`

`minD = max(minDistance, 1e-4)`、`maxD = max(maxDistance, minD * 1.0001)`。

| `rolloff` | 名前 | 式（`minD < d < maxD`） |
|---|---|---|
| 0 | Logarithmic | $g = \dfrac{minD}{d}$ |
| 1 | Linear | $g = \dfrac{maxD - d}{maxD - minD}$ |
| 2 | Inverse | $g = \left(\dfrac{minD}{d}\right)^2$ |

- `d <= minD`（NaN を含む。`!(d > minD)`）は 1.0。手編集された `.sound.json` 対策。
- `d >= maxD` は全カーブで厳密な 0。X3DAudio はカーブ最終点の値をそれ以降も保持するので、0 にしないと音が無限遠まで聞こえ続ける。
- Logarithmic は Unity の Logarithmic と同じ「逆数」カーブで、物理的なパワー減衰ではない。Inverse が逆二乗。

### 5.2 カーブ点列 `BuildRolloffCurve(rolloff, min, max, out, maxPoints)`

X3DAudio の `X3DAUDIO_DISTANCE_CURVE` は距離の狭義単調増加と、先頭 0.0・末尾 1.0 を要求する。

1. `t0 = clamp(minD / maxD, 1e-3, 0.5)`。
2. `out[0] = {0, 1}`、`out[1] = {t0, 1}`（減衰の始まる位置を必ず 1 点置く）。
3. 点数 `n = min(maxPoints, 16)`。`n < 4` は退化ケース（`n == 2` は `{0,1}`、`{1,0}`。`n == 3` は `{0,1}`、`{t0,1}`、`{1,0}`）。
4. `n >= 4` なら `t0` から 1 まで等比に刻む。比は `ratio = (1/t0)^(1/(last-1))`、`last = n - 1`。各点は `distance = t`、`dsp = RolloffGain(..., t * maxD)`。最終点は `{1, 0}`。

均等刻みにしない理由（ソースのコメント）: 近距離の急降下が最初の 1 区間へ潰れ、近くの音の減衰が線形になるため。`AudioSystem` は `CurveDistanceScaler = maxDistance` を渡すので、正規化距離 1.0 がちょうど `maxDistance` に対応する。

### 5.3 速度推定 `UpdateVelocitySample(s, pos, tick, fixedDt)`

フレームではなく tick でサンプリングする。フレーム差分だと、高 fps で「位置は前 tick のまま・dt だけ極小」になり速度が発散する。

| 条件 | 動作 |
|---|---|
| `!s.valid` または `tick < s.tick` | 速度 0 で仕切り直す（初回、シーン再ロード、リプレイ開始） |
| `tick == s.tick` | 何もしない（0-tick フレームは前回の速度を使う。再計算するとノイズになる） |
| それ以外 | `dTicks = tick - s.tick`、`dt = dTicks * fixedDt`。移動量が `kTeleportMetersPerTick * dTicks`（5 m/tick）以内なら `raw = Δ / dt`、超えたら `raw = 0`（テレポートの度にピッチが飛ぶのを防ぐ）。 |

平滑化は半減期の指数移動平均。

$$ \alpha = 1 - 0.5^{\,dTicks / kVelocityHalfLifeTicks},\qquad v \leftarrow v + (raw - v)\,\alpha $$

`kVelocityHalfLifeTicks` は 3 Tick。整数 tick 基準なので実フレームレートに依存しない（複数 tick を一度に進めるフレームでも、1 tick ずつ進めた結果と一致する。テストで固定）。

| 定数 | 値 | 意味 |
|---|---|---|
| `kMaxRolloffCurvePoints` | 16 | カーブ点列の最大点数 |
| `kTeleportMetersPerTick` | 5.0 m/Tick | これを超える移動は瞬間移動とみなす |
| `kVelocityHalfLifeTicks` | 3.0 Tick | 速度平滑化の半減期 |

## 6. 前提と落とし穴

- `RolloffGain` が `d >= maxD` で 0 を返すことが、波の一発再生の「波が届く所でだけ聞こえる」の構造的な根拠になっている（`maxDistance = maxRing * cellSize`。[AcousticAudio](AcousticAudio.md) §6）。
- 速度推定は呼び出し側（`AudioSourceSystem`）が tick ごとに 1 回だけ呼ぶ前提。`tick` を巻き戻すとリセットされる。

## 7. テスト

距離減衰と速度推定は `AudioSelfTest.cpp` の (15)（[Playback/README.md](../Playback/README.md) §6）。

| テスト | 固定している性質 |
|---|---|
| (15) カーブ | 降順の 0..1 カーブ、`min/max` が退化しても 2 点カーブ、極端な比でも狭義単調増加 |
| (15) 減衰 | `minDistance` 内は減衰なし、`maxDistance` 以遠は 0、Logarithmic は 2 倍距離で半分、Inverse は Logarithmic の 2 乗、Linear は `maxDistance` の半分で 0.5 |
| (15) 速度 | 初回は静止、tick が進めば速度が立つ、0-tick フレームは不変、等速運動で真値へ収束、複数 tick のまとめ更新が 1 tick ずつの更新と一致、テレポートで巨大速度にならない、tick 巻き戻しでリセット |

`AcousticAudioSelfTest` は [AcousticAudio](AcousticAudio.md) §9。

## 8. 関連

- 入口: [Audio/README.md](../README.md)
- [Playback/AudioSystem.md](../Playback/AudioSystem.md)（`ApplySpatialToVoice`）
- [Acoustic/README.md](../../Acoustic/README.md)
