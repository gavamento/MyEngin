# SoundAsset とデコード — `.sound.json`・WAV/Ogg デコーダ・クックキャッシュ

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AudioClip.h`](../../../../../../src/Engine/Engine/Audio/Playback/AudioClip.h) / [`AudioClip.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/AudioClip.cpp)、[`SoundAsset.h`](../../../../../../src/Engine/Engine/Audio/Playback/SoundAsset.h) / [`SoundAsset.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/SoundAsset.cpp) |
| 層 | Engine（出力レーン） |
| 上位ページ | [Playback/README.md](README.md) |
| 確認したコミット | `2863e97` |

## 1. `AudioClip` とデコーダ

### 1.1 `AudioClip`

エンジン内部の音声は 16 bit 符号付き整数・インターリーブへ正規化する。XAudio2 のソースボイスへそのまま渡せる形。

| メンバー | 型 | 意味 |
|---|---|---|
| `samples` | `std::vector<int16_t>` | frame0 の全 ch → frame1 の全 ch → …（WAVE と同じ順） |
| `sampleRate` | `uint32_t` | 既定 44100 [Hz] |
| `channels` | `uint16_t` | 既定 1 |

`Frames()`、`Seconds()`、`Empty()`（サンプルなし・チャンネル 0・レート 0）、`ByteSize()` を持つ。

### 1.2 デコーダ関数

すべてバイト列 → `AudioClip` の純関数（ファイル I/O も D3D も XAudio2 も踏まない）。`selftest` がデバイスなしで叩ける。

| 関数 | 内容 |
|---|---|
| `ParseWavHeader(bytes, len, WavInfo&)` | RIFF/WAVE のチャンク走査。`fmt ` と `data` の位置と形式だけを返す。チャンクサイズは信用せず `len` でクランプ（`0xFFFFFFFF` のストリーム wav 対策）。チャンクはワード境界（奇数サイズは +1）。`WAVE_FORMAT_EXTENSIBLE`（0xFFFE）は `bodySize >= 40` のとき SubFormat GUID の先頭 2 バイトから実フォーマットを解決する。`len < 44`、`fmt ` / `data` なし、PCM 以外・IEEE float 以外（ADPCM など）、ビット深度が PCM の 8 / 16 / 24 / 32・float の 32 / 64 以外は `false`。先頭数十 KB だけ渡してもよい（`data` 本体を含まなくてよい）。 |
| `ConvertWavSamples(src, count, formatTag, bits, dst)` | 生サンプル列 → 16 bit。PCM 16 bit は `memcpy`（x64 はリトルエンディアン）。それ以外はサンプルごとに変換（下表）。`DecodeWav` とストリーマ（[MusicStream](MusicStream.md)）の両方がここを通る。対応フォーマットの判断が 2 箇所に分かれると、全展開では鳴るのにストリーミングでは無音になる。 |
| `DecodeWav` | `ParseWavHeader` → 半端なフレームを捨てて `ConvertWavSamples`。 |
| `DecodeOgg` | `stb_vorbis_decode_memory`（全展開。SE 用）。3 チャンネル以上は `STB_VORBIS_MAX_CHANNELS = 2` の制約で失敗。結果は `memcpy` して `free`。 |
| `DecodeAudio` | 先頭 4 バイトのマジック（`RIFF` / `OggS`）で振り分ける。拡張子には依存しない。 |
| `LoadAudioFile(path, out)` | ファイルを丸ごと読んで `DecodeAudio`。`.ogg` のみクックキャッシュを先に引く。 |
| `LoadCookedClip` / `SaveCookedClip` | `.mpcm`（デコード済み 16 bit PCM）の読み書き。`CookedCache` 無効時は常に `false` / no-op。 |

サンプル変換（`ConvertSample`）:

| 入力 | 変換 |
|---|---|
| 8 bit PCM | 符号なし（128 が無音）。`(v - 128) * 256` |
| 16 bit PCM | そのまま |
| 24 bit PCM | 符号拡張して `v >> 8`（上位 16 bit を採る） |
| 32 bit PCM | `v >> 16` |
| float 32 / 64 bit | `v * 32767` を最近傍丸め（0.5 を足し引き）して `[-32768, 32767]` に飽和 |

### 1.3 `.mpcm` クックキャッシュ

`.wav` は変換がほぼ `memcpy` なので対象外。`.ogg` はデコード結果をクックしてあり、ヒットすればファイル読みも Vorbis デコードも省略する（M51b）。`CookedCache::ReadValidated(path, L".mpcm", payload)` / `CookedCache::Write` を使う。payload の配置:

| オフセット | 型 | 内容 |
|---|---|---|
| 0 | `uint32_t` | sampleRate |
| 4 | `uint16_t` | channels |
| 6 | `uint16_t` | 予約（0） |
| 8 | `uint64_t` | サンプル数 |
| 16〜 | `int16_t[]` | PCM |

読み込み時は、サンプル数が `(payload.size() - 16) / 2` と厳密に一致しなければ破損とみなして警告し、再クックへ回す（巨大なサンプル数の乗算オーバーフロー対策）。チャンネル 0・レート 0 も破損。

## 2. `.sound.json` — `SoundAsset` と `SoundLibrary`

### 2.1 `SoundVariation`

| メンバー | 型 | 意味 |
|---|---|---|
| `clip` | `uint64_t` | 解決済みクリップ = GUID。`AudioSystem` のクリップキーそのもの |
| `clipPath` | `std::string` | 旧形式（文字列パス）。読むだけ。`LoadFromFile` が `.sound.json` のディレクトリ相対で解決して `clip` を埋める |
| `weight` | `int32_t` | 抽選重み（既定 1）。0 以下は候補外 |

### 2.2 `SoundAsset`

| メンバー | 型（既定） | 意味 |
|---|---|---|
| `hash` / `name` / `path` | | `hash` = GUID（`SoundLibrary` のキー） |
| `variations` | `vector<SoundVariation>` | 同じ音の言い回し違いを束ねる |
| `volume` / `volumeRandom` | `float`（1 / 0） | 線形 0..1 と ± 幅 |
| `pitch` / `pitchRandom` | `float`（1 / 0） | 周波数比と ± 幅 |
| `loop` | `bool` | |
| `stream` | `bool` | true なら BGM としてストリーミングレーンで鳴る（PCM 全展開もされない） |
| `bus` | `std::string`（`"SE"`） | 実行中のミキサーの名前で解決。未知名は `AudioSystem::DefaultBus()` |
| `priority` | `int32_t`（128） | 大きいほど重要 |
| `maxInstances` | `int32_t`（0） | 同時発音数の上限（0 = 無制限）。★ソースを検索した範囲では、読み書きとインスペクタの編集欄（`DragInt`、範囲 0..64）以外に参照がなく、再生側で上限を強制するコードは見つからなかった（未配線の可能性。確認した範囲） |
| `spatialBlend` | `float`（0） | 0 = 2D、1 = フル 3D |
| `minDistance` / `maxDistance` | `float`（1 / 50） | 減衰の開始 / 終了 [m] |
| `rolloff` | `SoundRolloff`（`Logarithmic`） | `Logarithmic = 0`、`Linear = 1`、`Inverse = 2`。JSON では名前の文字列 |
| `dopplerScale` | `float`（1） | |
| `reverbSend` | `float`（0） | |
| `loopStartSample` / `loopEndSample` | `int32_t`（0 / 0） | フレーム単位。`end <= start` で末尾まで。`stream` + `loop` で効く |

### 2.3 `SoundLibrary`

| メンバー | 型 | 意味 |
|---|---|---|
| `sounds_` | `unordered_map<uint64_t, SoundAsset>` | GUID → 資産 |
| `named_` | `unordered_map<uint64_t, uint64_t>` | 名前キー（`HashStr(stem)`）→ GUID。挿入口は `Register` 1 か所だけなので同期がずれない |

| 関数 | 内容 |
|---|---|
| `LoadFromFile(path)` | JSON を読み `FromJson`、`name` をファイル名から付け、旧 `clipPath` を `AudioSystem::IdForFile` で GUID へ解決して `Register`。失敗は 0 |
| `ResolveKey(key)` | 名前キーで引き、無ければ `key` を GUID 直指定とみなす。それも無ければ 0 |
| `Enumerate()` | 名前昇順（同名はハッシュ昇順） |
| `UsageOfClip(clip)` | `ClipUsage`: `None`（どの `.sound.json` からも参照なし）/ `Sampled`（1 つでも `stream = false` から参照）/ `StreamOnly`（参照元がすべて `stream = true`）。BGM を PCM 全展開しないための判定。1 つでも `stream = false` があれば `Sampled`（SE と BGM で兼用した素材の SE 側が無音になるのを防ぐ）。「1 つでもあれば」は走査順に依存しない述語 |
| `ToJson` / `FromJson` | JSON キーは `engine`、`sound`（= 1）、`name`、`variations[]`（`clip`、`weight`）、`volume`、`volumeRandom`、`pitch`、`pitchRandom`、`loop`、`stream`、`bus`、`priority`、`maxInstances`、`spatialBlend`、`minDistance`、`maxDistance`、`rolloff`、`dopplerScale`、`reverbSend`、`loopStartSample`、`loopEndSample`。`clip` は数値（GUID）と文字列（旧パス）の両対応。解決済みは GUID で書き（リネーム・移動に追従）、未解決は旧 `clipPath` を温存する（壊れた参照を黙って消さない）。`bool` は数値も受け付ける |

## 3. 純関数と再生補助

### 3.1 `PickVariationIndex(const SoundAsset&, uint32_t roll)`

重み付き抽選。候補は `clip != 0` かつ `weight > 0`。`total = Σ weight`、`pick = roll % total` を作り、候補を順に `pick -= weight` して負になったところの index を返す。候補なしは -1。`roll` は呼び出し側が渡す（`AudioSourceSystem` 所有の `Pcg32` から。`world.Rng()` は RNG state が hash 対象なので使わない）。計算量 O(バリエーション数)。

### 3.2 `MakePlayDesc(asset, variationIndex, volJitter, pitchJitter, audio)`

2D 部分だけを `PlayDesc` へ写す。

$$ \mathrm{volume} = \mathrm{clamp}(v + j_v \cdot v_r,\ 0,\ 1),\quad \mathrm{pitch} = \mathrm{clamp}\left(p + j_p \cdot p_r,\ \frac{1}{k_{max}},\ k_{max}\right) $$

`j_v` / `j_p` は `[-1, 1]` の揺らぎ、`v_r` / `p_r` は `volumeRandom` / `pitchRandom`、`k_max = kMaxFreqRatio`（4.0）。バスは `audio.FindBus(asset.bus)` で解決し、見つからなければ `DefaultBus()`。3D とドップラーは `AudioSourceSystem` が上書きする。

### 3.3 `ResolveSoundKey(audio, lib, key)`

スクリプト v8 の `soundKey` の解決を 1 本に集約した関数。順序は (1) `.sound.json` の名前キー、(2) `.sound.json` の GUID 直指定（ここまで `lib.ResolveKey` + `lib.Get`）、(3) 生クリップ（`audio.ResolveClipKey`。ファイル名 stem → クリップ GUID）。生クリップへのフォールバックを外すと `PlaySound("beep")` が黙って無音になる。`ResolvedSound::Valid()` は `asset != nullptr` または `clip` が非 null。

### 3.4 `PlayMusicSound` / `PreviewSound`

- `PlayMusicSound(audio, asset, fadeSeconds)`: 先頭の「クリップが割り当たっているバリエーション」を使う。`assetguid::ResolvePath(clip)` で実ファイルへ解決し（失敗は警告して `false`）、`MusicDesc` を組んで `audio.PlayMusic`。`key` は `asset.hash`（0 なら `clip`）で、同じ `.sound.json` を再指定しても頭出しし直さない。音量は `clamp(volume, 0, 1)` で、BGM に音量の揺らぎは掛けない。
- `PreviewSound(audio, asset)`: エディタ試聴。`stream` なら `PlayMusicSound` へ回し、無効ハンドルを返す（BGM レーンにボイスハンドルは無い）。それ以外は先頭バリエーション・揺らぎなしで `audio.Play(MakePlayDesc(...))`。クリップが未ロードなら GUID からパスを引いて `LoadClipFile` を試みる。

## 4. 前提と落とし穴

- `LoadClipFile` は `xaudio_ == nullptr` のとき何もしない（`--no-audio`）。`HasClip` は false のままなので、`PreviewSound` などは警告して無効ハンドルを返す。
- GUID（`.meta`）で参照するので、`.wav` / `.ogg` の移動・リネームに `.sound.json` が追従する。旧形式の文字列パスは、ロード時に 1 回だけ解決される。
- `loopStartSample` / `loopEndSample` は `int32_t` で、ストリーミング側では `int64_t` のフレーム位置として使われる（`MusicDesc::loopStartFrame`）。

## 5. テスト

[`AudioSelfTest.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSelfTest.cpp) の (1)〜(8)、(11)〜(13)、(18)。

| テスト | 固定している性質 |
|---|---|
| (1)〜(5) | PCM 16 / 8（符号なし、128 が無音）/ 24（上位 16 bit）/ IEEE float32 / `WAVE_FORMAT_EXTENSIBLE` のデコード |
| (6) | null 入力と非 RIFF を拒否。`data` チャンクサイズが `0xFFFFFFFF` でも `len` でクランプして落ちない |
| (7) | `SynthRender` → `WriteWavToMemory` → `DecodeWav` の往復がサンプル完全一致 |
| (8) | `SynthRender`（Noise を含む）が同じ seed で 2 回完全一致し、`noiseSeed` を変えると変わる |
| (11) | `WriteWavToFile` → `LoadAudioFile` のディスク往復がサンプル完全一致（Save as .wav の経路） |
| (12) | `.sound.json` の ToJson / FromJson 往復、旧形式の文字列 `clip` が `clipPath` に入る、数値の bool、欠損フィールドは既定値 |
| (13) | 重み抽選（重み 3 は roll 0〜2、重み 0 は候補外、roll は合計重みで巻く）、候補なしは -1、未解決クリップは候補外、`MakePlayDesc` のバス名解決（大小無視）と未知バス → SE |
| (18) | `ResolveSoundKey` が名前キー → GUID → 生クリップ（名前・GUID）の順で解決し、未知キーと 0 は無効。`HashBusName` / `FindBusHashed` が `FindBus` と一致し大文字小文字を無視する。`Init` を呼ばない `AudioSystem` で動く |

Ogg のデコードは selftest に fixture を持たない（エンコーダを同梱しないため。ソースのコメント）。実 `.ogg` は実機検証で担保する前提で、自動テストでは未検証。

## 6. 関連

- [AudioSystem](AudioSystem.md)（`LoadClipFile`、`RegisterClip`）
- [AudioSourceSystem](AudioSourceSystem.md)（`MakeSourcePlay` が `MakePlayDesc` を土台にする）
- [Synth/README.md](../Synth/README.md)（`SynthRender`、`WriteWavToFile`）
