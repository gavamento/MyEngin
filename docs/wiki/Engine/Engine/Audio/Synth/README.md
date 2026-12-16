# Audio/Synth — 手続き的な音の合成

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Audio/Synth/`](../../../../../../src/Engine/Engine/Audio/Synth/) |
| 層 | Engine（出力レーン） |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) §10.7、[ADR-020](../../../../../adr/ADR-020-deep-modal.md)（Deep-Modal 衝突音） |
| 確認したコミット | `2863e97` |

## 1. 役割

録音済みの音ファイルを使わず、パラメータから PCM（16 bit・モノラルまたはステレオ）を作る。3 系統ある。

| 系統 | 用途 | ページ |
|---|---|---|
| `SynthCore` | 基本波形（サイン・矩形・のこぎり・三角・ノイズ）+ ADSR。Sound Generator ウィンドウと selftest の素材、WAV 書き出し | このページ |
| `ImpactSynth` / `ImpactSoundAsset` | 足音・物体衝突・ガラス破壊。Transient + Resonator Bank + Shard Events。`.impact.json` から起動時に生成して登録 | [ImpactSynth](ImpactSynth.md) |
| `ModalSynth` / `ModalAudio` | Deep-Modal。学習済みの特徴マップから衝突ごとにモード集合を作り、2 次再帰共振器で合成 | [ModalSynth](ModalSynth.md) |

どれも「PCM を作るだけ」。再生制御は [Playback](../Playback/README.md)（`AudioSystem::Play`）が受け持つ。合成関数は純関数で、同じ入力ならビット単位で同じ PCM を返す。乱数は `Pcg32` のみ（`rand()` は使わない。spec 11.2 規則 8）。

受け持たない。

- 特徴マップ・ボクセライザ・推論バックエンド → `src/Engine/Engine/Modal/`
- 衝突の検出（`SolidContact`）→ `src/Engine/Engine/Physics/`
- 音の再生・定位 → [Playback/README.md](../Playback/README.md)、[Spatial/README.md](../Spatial/README.md)

## 2. 構成ファイル

| ファイル | 役割 | 詳細 |
|---|---|---|
| [`SynthCore.h`](../../../../../../src/Engine/Engine/Audio/Synth/SynthCore.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/SynthCore.cpp) | `SynthParams`、`SynthRender`、`WriteWavToMemory`、`WriteWavToFile` | §4 |
| [`ImpactSynth.h`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSynth.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSynth.cpp) | 衝撃音の合成（材質プリセット 7 種、3 種別） | [ImpactSynth](ImpactSynth.md) |
| [`ImpactSoundAsset.h`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSoundAsset.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSoundAsset.cpp) | `.impact.json` の読み込みとクリップ・`SoundAsset` の登録 | [ImpactSynth](ImpactSynth.md) |
| [`ImpactSynthSelfTest.h`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSynthSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSynthSelfTest.cpp) | `RunImpactSynthSelfTest` | [ImpactSynth](ImpactSynth.md) |
| [`ModalSynth.h`](../../../../../../src/Engine/Engine/Audio/Synth/ModalSynth.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ModalSynth.cpp) | `BuildModes`（特徴 → モード集合）、`ModalSynthRender`（2 次再帰共振器） | [ModalSynth](ModalSynth.md) |
| [`ModalSynthSelfTest.h`](../../../../../../src/Engine/Engine/Audio/Synth/ModalSynthSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ModalSynthSelfTest.cpp) | `RunModalSynthSelfTest` | [ModalSynth](ModalSynth.md) |
| [`ModalAudio.h`](../../../../../../src/Engine/Engine/Audio/Synth/ModalAudio.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ModalAudio.cpp) | 接触 → `PendingModalImpact`、メッシュ解決、`MakeModalShotPlay` | [ModalSynth](ModalSynth.md) |
| [`ModalAudioSelfTest.h`](../../../../../../src/Engine/Engine/Audio/Synth/ModalAudioSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ModalAudioSelfTest.cpp) | `RunModalAudioSelfTest` | [ModalSynth](ModalSynth.md) |

## 3. 全体図

```mermaid
flowchart TD
    UI["Sound Generator<br>selftest"] --> SC["SynthRender<br>SynthCore"]
    IJ[".impact.json"] --> IA["RegisterImpactSound<br>ImpactSoundAsset"]
    IA --> IS["ImpactSynthRender"]
    CT["SolidContact<br>（Physics）"] --> CMI["CollectModalImpacts<br>ModalAudio"]
    CMI --> Q["PendingModalImpact"]
    Q --> MS["MakeModalShotPlay"]
    FM["ModalFeatureMap<br>（Modal）"] --> MS
    MS --> BM["BuildModes"]
    BM --> MR["ModalSynthRender"]
    SC --> CLIP["AudioClip"]
    IS --> CLIP
    MR --> CLIP
    CLIP -->|"RegisterClip + Play"| AS["AudioSystem"]
```

モーダル経路は [AudioSourceSystem](../Playback/AudioSourceSystem.md) が `Update` の中で駆動する。衝撃音（Impact）は起動時 / アセット読込時に `variations` 本のクリップを生成して `RegisterClip` し、衝突のたびには呼ばない。モーダルは衝突ごとに合成する（ADR-020 決定 1）。

## 4. `SynthCore` — 基本波形シンセ

### 4.1 `SynthParams`

| メンバー | 型（既定） | 意味 |
|---|---|---|
| `wave` | `SynthWave`（`Sine`） | `Sine = 0`、`Square = 1`、`Saw = 2`、`Triangle = 3`、`Noise = 4` |
| `freqStart` / `freqEnd` | `float`（440 / 440） | 周波数 [Hz]。同じ値ならスイープなし |
| `durationSec` | `float`（0.5） | 長さ [秒] |
| `amplitude` | `float`（0.5） | 0..1 |
| `duty` | `float`（0.5） | Square のデューティ比 0..1 |
| `attackSec` / `decaySec` / `sustainLevel` / `releaseSec` | `float`（0.01 / 0.05 / 0.7 / 0.10） | ADSR [秒]。`sustainLevel` は 0..1 |
| `sampleRate` | `uint32_t`（44100） | 0 の場合は 44100 |
| `channels` | `uint16_t`（1） | 0 の場合は 1。全チャンネルに同じ値を複製する |
| `noiseSeed` | `uint64_t`（`0x9E3779B97F4A7C15`） | Noise 波形の決定論シード |

### 4.2 `SynthRender(params, out)`

入力は `SynthParams`、出力は `AudioClip`（`out` を作り直す）。長さは `frames = round(durationSec * sampleRate)` で、0 なら空のクリップ。呼び出し元は `RunAudioSelfTest` と Sound Generator（UI）。確認した範囲では `AudioSourceSystem` などの実行時経路は呼ばない。

サンプルごとの処理:

1. 周波数は線形スイープ。`u = i / (frames - 1)`、`freq = freqStart + (freqEnd - freqStart) * u`。
2. 位相 `phase`（`[0, 1)`）は周波数を積分して進める。`phase += freq / sampleRate` で、1 を超えたら小数部へ戻す。スイープしても位相が連続するのでクリックが出ない。
3. 波形値（`WaveValue`）:

| 波形 | 式（`phase = p`、`duty = d`） |
|---|---|
| Sine | $\sin(2\pi p)$ |
| Square | `p < d` なら +1、それ以外は -1 |
| Saw | $2p - 1$ |
| Triangle | `p < 0.5` なら $4p - 1$、それ以外は $3 - 4p$ |
| Noise | `rng.NextFloat01() * 2 - 1`（`Pcg32` を `noiseSeed` で初期化） |

4. エンベロープ `Envelope(t, total, attack, decay, sustain, release)`: `attack + decay + release` が `total` を超えるときは比例縮小する（パラメータの矛盾で無音にしない）。Attack は 0 → 1 の線形、Decay は 1 → `sustain` の線形、Sustain は一定、Release は `sustain * (total - t) / release`。
5. `s = v * env * amplitude * 32767` を `[-32768, 32767]` に飽和し、四捨五入（ゼロから遠い側）で `int16_t` 化。

### 4.3 WAV 書き出し

- `WriteWavToMemory(clip, out)`: 44 バイトヘッダ（`RIFF`、`fmt `、`WAVE_FORMAT_PCM`、16 bit、`data`）+ 生 PCM。空のクリップは `false`。
- `WriteWavToFile(clip, path)`: 上をファイルへ書く。唯一の非純粋な出口（ログも出る）。`--modal-wav-dump`（[AudioSourceSystem](../Playback/AudioSourceSystem.md)）も使う。

## 5. 前提と落とし穴

- 合成の決定論: 同じ `SynthParams` なら常にビット単位で同じ結果（`AudioSelfTest` の (7)(8) が固定。[Playback/SoundAsset.md](../Playback/SoundAsset.md) §5）。
- 合成は決定論レーンの外にあるが、`Pcg32` を使うのは、同じ `.impact.json` から再現可能なクリップを得るため。`world.Rng()` は使わない。
- 衝撃音とモーダルの `AudioClip` は `AudioSystem::RegisterClip` で登録する。`RegisterClip` は同じ ID の再生中ボイスを止めてから差し替える。

## 6. テスト

| テスト | スイート名 | 詳細 |
|---|---|---|
| `AudioSelfTest.cpp` の (7)(8)(11)(16 前半)(17) | `audio` | `SynthRender` と WAV 往復。[Playback/SoundAsset.md](../Playback/SoundAsset.md) |
| `ImpactSynthSelfTest.cpp` | `impactsynth` | [ImpactSynth](ImpactSynth.md) |
| `ModalSynthSelfTest.cpp` | `modalsynth` | [ModalSynth](ModalSynth.md) |
| `ModalAudioSelfTest.cpp` | `modalaudio` | [ModalSynth](ModalSynth.md) |

3 スイートとも `SelfTestSuites.cpp` で `SelfTestTier::Fast`。

## 7. 関連

- 入口: [Audio/README.md](../README.md)
- [Playback/README.md](../Playback/README.md)（再生側）、[Spatial/README.md](../Spatial/README.md)
- [ADR-020](../../../../../adr/ADR-020-deep-modal.md)
