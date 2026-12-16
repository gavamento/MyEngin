# Engine/Audio — 音の再生・定位・合成

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Audio/`](../../../../../src/Engine/Engine/Audio/) |
| 層 | Engine（出力レーン。決定論のシミュレーションからは読まれない） |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §10.7、[ADR-017](../../../../adr/ADR-017-acoustic-audio.md)、[ADR-020](../../../../adr/ADR-020-deep-modal.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

音に関わる処理をまとめたフォルダ。3 つのサブフォルダに分かれる（合計 39 ファイル、約 11,300 行）。

| サブフォルダ | ファイル数 | 内容 | ページ |
|---|---|---|---|
| `Playback/` | 18 | XAudio2 のバスグラフとボイスプール、ミキサー、`.sound.json`、BGM ストリーミング、ECS からの駆動 | [Playback/README.md](Playback/README.md) |
| `Spatial/` | 5 | 距離減衰カーブ・速度推定の純関数、音響の場（`Acoustic/`）を音の定位へつなぐ層 | [Spatial/README.md](Spatial/README.md) |
| `Synth/` | 16 | 基本波形、衝撃音、Deep-Modal の合成。PCM を作るだけ | [Synth/README.md](Synth/README.md) |

音響の伝播（遮蔽・回折・残響の判断）そのものは兄弟フォルダ [Acoustic/README.md](../Acoustic/README.md) が持つ。ここの `Spatial/AcousticAudio` がその結果を `AudioSpatial` に変換する。

## 2. 全体図

```mermaid
flowchart TD
    ECS["ECS<br>AudioSource / AudioListener<br>ModalSound"] --> ASS["AudioSourceSystem<br>Playback"]
    ASS --> MSP["MakeSourcePlay"]
    SA["SoundAsset<br>.sound.json"] --> MSP
    MSP --> AS["AudioSystem<br>XAudio2"]
    SYN["Synth<br>ImpactSynth / ModalSynth"] -->|"AudioClip"| AS
    AC["Acoustic<br>AcousticField"] --> AA["AcousticAudio<br>Spatial"]
    AA -->|"ShapeAcousticSpatial"| ASS
    SM["SpatialMath<br>Spatial"] --> AS
    AS --> BUS["バスグラフ<br>Master / BGM / SE / UI<br>+ Reverb"]
    BUS --> DEV["音声デバイス"]
    MS["MusicStream<br>BGM"] --> AS
```

## 3. 読む順序

1. 音がどう鳴るか知りたい → [Playback/AudioSystem.md](Playback/AudioSystem.md)、続いて [Playback/AudioSourceSystem.md](Playback/AudioSourceSystem.md)
2. ミキサー、バス、ソロ、リバーブ → [Playback/AudioMixer.md](Playback/AudioMixer.md)
3. BGM のクロスフェード → [Playback/MusicStream.md](Playback/MusicStream.md)
4. 距離減衰・ドップラーの式 → [Spatial/README.md](Spatial/README.md)
5. 遮蔽・回折・部屋の響き → [Spatial/AcousticAudio.md](Spatial/AcousticAudio.md)、[Acoustic/README.md](../Acoustic/README.md)
6. 衝撃音・衝突音の合成 → [Synth/ImpactSynth.md](Synth/ImpactSynth.md)、[Synth/ModalSynth.md](Synth/ModalSynth.md)

## 4. 守っている規則

- 出力レーン: 音の状態（再生位置・再生中か・ボリューム）をシミュレーションへ返さない。返した瞬間にリプレイが壊れる。ハッシュとスナップショットにも入らない。
- 乱数は `Pcg32` のみ。`rand()` を使わない。合成関数は純関数で、同じ入力から同じ PCM を作る。
- Tick（固定 60 Hz）で積んだ事象を、Frame（描画）側で取り出して鳴らす。Tick 側のコードは `!resim` のときだけ積む。
- スレッド: 主スレッドがボイスを所有する。BGM のデコードはワーカー 1 本が補充だけを行い、XAudio2 のコールバックは `SetEvent` だけを呼ぶ。詳細は [Playback/MusicStream.md](Playback/MusicStream.md)。

## 5. テスト

スイートは全て Fast 層。実行は `MYE_SELFTEST_ONLY=<名,...>` を付けて `Editor.exe --selftest`（名前は `--selftest-list`）。

| スイート名 | 範囲 | 詳細 |
|---|---|---|
| `audio` | `Playback/AudioSelfTest`（`SpatialMath` の純関数テストも含む） | [Playback/README.md](Playback/README.md)、[Spatial/README.md](Spatial/README.md) |
| `acousticaudio` | `Spatial/AcousticAudioSelfTest`（T1〜T23） | [Spatial/AcousticAudio.md](Spatial/AcousticAudio.md) |
| `impactsynth` | `Synth/ImpactSynthSelfTest` | [Synth/ImpactSynth.md](Synth/ImpactSynth.md) |
| `modalsynth` / `modalaudio` | `Synth/ModalSynthSelfTest` / `ModalAudioSelfTest` | [Synth/ModalSynth.md](Synth/ModalSynth.md) |

`audio` は Playback 側のページに書いたとおり `SelfTestSuites.cpp` で確認した。`SpatialMath` を含むかどうかは [Spatial/README.md](Spatial/README.md) のテスト節を正とする。

## 6. 関連

- [Playback/README.md](Playback/README.md)
- [Spatial/README.md](Spatial/README.md)
- [Synth/README.md](Synth/README.md)
- [Acoustic/README.md](../Acoustic/README.md)
- [ADR-017](../../../../adr/ADR-017-acoustic-audio.md)
- [ADR-020](../../../../adr/ADR-020-deep-modal.md)
