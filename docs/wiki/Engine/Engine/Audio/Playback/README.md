# Audio/Playback — XAudio2 再生・ミキサー・BGM ストリーミング

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Audio/Playback/`](../../../../../../src/Engine/Engine/Audio/Playback/) |
| 層 | Engine（出力レーン） |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md)、[ADR-017](../../../../../adr/ADR-017-acoustic-audio.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

XAudio2 で実際に音を出す部分を受け持つ。

- WAV / Ogg のデコードと、デコード済み PCM（`AudioClip`）の保持
- 64 本のソースボイスのプール、優先度によるスティール、フェードアウト停止
- `.mixer.json` によるバス（サブミックス）グラフ、ミュート・ソロ、リバーブ、レベルメーター
- X3DAudio による 3D 定位（距離減衰・ドップラー・ローパス・リバーブ送り）
- `.sound.json`（バリエーション抽選・揺らぎ・3D 設定）
- BGM のストリーミング再生とクロスフェード
- `AudioSource` / `AudioListener` コンポーネントを読んで上記を駆動する `AudioSourceSystem`

受け持たない。

- 距離減衰カーブの式、速度推定 → [Spatial/README.md](../Spatial/README.md)
- 音響の場（遮蔽・回折・部屋の残響の判断）→ [Spatial/AcousticAudio.md](../Spatial/AcousticAudio.md)、[Acoustic/README.md](../../Acoustic/README.md)
- 手続き音の合成（`SynthRender`、衝撃音、モーダル）→ [Synth/README.md](../Synth/README.md)
- ECS のコンポーネント定義 → `src/Engine/Core/Ecs/`

全体が決定論レーンの外（出力 sink）。sim はここの値を一切読まない。再生位置や再生中判定を sim へ公開した瞬間にリプレイが壊れる。

## 2. 構成ファイル

| ファイル | 役割 | 詳細 |
|---|---|---|
| [`AudioSystem.h`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSystem.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSystem.cpp) | XAudio2 のバスグラフ・ボイスプール・3D・リバーブ・メーター | [AudioSystem](AudioSystem.md) |
| [`AudioSourceSystem.h`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSourceSystem.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSourceSystem.cpp) | ECS を読んで `AudioSystem` を駆動。`MakeSourcePlay`、波の一発再生、モーダル衝突音 | [AudioSourceSystem](AudioSourceSystem.md) |
| [`AudioMixer.h`](../../../../../../src/Engine/Engine/Audio/Playback/AudioMixer.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/AudioMixer.cpp) | `.mixer.json`、トポロジ検証、ソロ規則、リバーブプリセット名 | [AudioMixer](AudioMixer.md) |
| [`VoicePolicy.h`](../../../../../../src/Engine/Engine/Audio/Playback/VoicePolicy.h) | ボイススティール判定、dB ⇄ 線形 | [AudioMixer](AudioMixer.md) |
| [`SoundAsset.h`](../../../../../../src/Engine/Engine/Audio/Playback/SoundAsset.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/SoundAsset.cpp) | `.sound.json`、バリエーション抽選、`ResolveSoundKey`、試聴 | [SoundAsset](SoundAsset.md) |
| [`AudioClip.h`](../../../../../../src/Engine/Engine/Audio/Playback/AudioClip.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/AudioClip.cpp) | `AudioClip`、WAV / Ogg デコーダ、`.mpcm` クックキャッシュ | [SoundAsset](SoundAsset.md) |
| [`MusicStream.h`](../../../../../../src/Engine/Engine/Audio/Playback/MusicStream.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/MusicStream.cpp) | BGM ストリーマ（ワーカー 1 本 + スロット 2 個）、`MusicSource` | [MusicStream](MusicStream.md) |
| [`MusicMath.h`](../../../../../../src/Engine/Engine/Audio/Playback/MusicMath.h) | ループ点・リング演算・等パワークロスフェードの純関数 | [MusicStream](MusicStream.md) |
| [`StbVorbis.h`](../../../../../../src/Engine/Engine/Audio/Playback/StbVorbis.h) / [`StbVorbisImpl.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/StbVorbisImpl.cpp) | stb_vorbis の設定マクロの単一情報源と、実装を展開する専用 TU | [MusicStream](MusicStream.md) §5 |
| [`AudioSelfTest.h`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSelfTest.cpp) | `RunAudioSelfTest`。XAudio2 を開かないヘッドレス回帰 | §6 |

## 3. 全体図

```mermaid
flowchart TD
    ECS["World<br>AudioSource / AudioListener"] --> ASS["AudioSourceSystem"]
    SL["SoundLibrary<br>.sound.json"] --> ASS
    ASS -->|"Play / ApplyVoiceSpatial / SetListener"| AS["AudioSystem"]
    ASS -->|"PlayMusic"| MS["MusicStreamer"]
    CLIP["AudioClip<br>WAV / Ogg デコード"] --> AS
    ML["MixerLibrary<br>.mixer.json"] -->|"ApplyMixer"| AS
    AS --> XA["XAudio2<br>ソースボイス → バス → Master"]
    AS --> X3["X3DAudio"]
    MS --> XA
    ACO["Acoustic の場<br>AcousticField"] -.->|"整形（読むだけ）"| ASS
```

呼び出しの位置（`EngineLoop.cpp`）: フレームの中で tick ループの後に `audioSources.Update(...)`、続けて `audioSystem.Update(dt)`。配線は `audioSources.SetAcousticField(&acoustic)` と `SetModalLibrary(&modalSounds)` の 1 か所ずつ。

## 4. クラス図

```mermaid
classDiagram
    class AudioSystem {
        voices_ : Voice の配列 64
        buses_ : BusSlot の配列
        clips_ : AssetID から Clip
        music_ : MusicStreamer
        listener_ : AudioListenerState
        Play()
        Update()
        ApplyVoiceSpatial()
        ApplyMixer()
    }
    class AudioSourceSystem {
        states_ : SourceState の配列
        acProbe_ : AcousticProbe
        pendingShots_ : PendingWaveShot
        rng_ : Pcg32
        Update()
        PlayEntity()
        StopEntity()
    }
    class MusicStreamer {
        slots_ : Slot 2 個
        worker_ : thread
        Play()
        Update()
    }
    class SoundLibrary {
        sounds_ : GUID から SoundAsset
        named_ : 名前キーから GUID
    }
    class MixerLibrary {
        mixers_ : GUID から MixerAsset
        active_ : uint64_t
    }
    AudioSourceSystem --> AudioSystem : 駆動
    AudioSourceSystem --> SoundLibrary : 参照
    AudioSystem "1" *-- "1" MusicStreamer
    MixerLibrary ..> AudioSystem : ApplyMixer の入力
```

## 5. 設計上の要点

| 項目 | 内容 |
|---|---|
| 決定論レーン外 | `AudioSourceSystem` の乱数は専用 `Pcg32`。`world.Rng()` に触れない。`AudioSystem` の読み取り API を sim へ公開しない |
| 記録・検証中は無音 | `SetSuspended(true)` で `StopAll` と BGM の `StopNow`。`Play` / `PlayMusic` は無効を返す。回収（`Update` のボイス回収）は止めない |
| ハンドルは世代付き | `AudioHandle` の世代で、スロット再利用後の古い `Stop` / `SetVolume` を無視する |
| バスの規則は 1 実装 | ソロ規則は `SoloEffectiveMutes` を実行時とアセット編集が共有する。`MakeSourcePlay` も 1 本だけ |
| 失敗の局所化 | X3DAudio 初期化失敗は 3D だけ無効（2D は動く）。リバーブ作成失敗はリバーブなし。バスグラフ再構築失敗は既定ミキサーへ戻す。`--no-audio` では全 API が no-op |
| BGM はプール外 | PCM 全展開しない。スレッド分担は [MusicStream](MusicStream.md) |

## 6. テスト

[`AudioSelfTest.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSelfTest.cpp) の `RunAudioSelfTest()` が、デコード・スティール・dB・`.sound.json`・ミキサー・3D 純関数・`MakeSourcePlay`・BGM 純関数・ストリーミング・キー解決を、XAudio2 デバイスを開かずに検証する。スイート名は `audio`（`SelfTestSuites.cpp` で `SelfTestTier::Fast`）。

| 番号 | 対象 | 詳細ページ |
|---|---|---|
| (1)〜(8)、(11) | WAV デコードと合成の往復 | [SoundAsset](SoundAsset.md) |
| (9)、(10)、(14) | スティール、dB、ミキサー | [AudioMixer](AudioMixer.md) |
| (12)、(13)、(18) | `.sound.json`、抽選、キー解決 | [SoundAsset](SoundAsset.md) |
| (15) | 距離減衰カーブと速度推定 | [Spatial/README.md](../Spatial/README.md) |
| (16) 前半 | `MakeSourcePlay` | [AudioSourceSystem](AudioSourceSystem.md) |
| (16) 後半、(17) | BGM の純関数とストリーミング | [MusicStream](MusicStream.md) |

(16) の番号は 2 か所に付いている（ソース上の重複。`MakeSourcePlay` と BGM の純関数）。Ogg のデコードは fixture を持たず自動テストの範囲外。

## 7. 関連

- 入口: [Audio/README.md](../README.md)
- [Spatial/README.md](../Spatial/README.md)、[Synth/README.md](../Synth/README.md)、[Acoustic/README.md](../../Acoustic/README.md)
- ADR: [ADR-017](../../../../../adr/ADR-017-acoustic-audio.md)
