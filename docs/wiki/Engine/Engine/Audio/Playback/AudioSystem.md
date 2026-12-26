# AudioSystem — XAudio2 のバスグラフ・ボイスプール・3D 定位

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AudioSystem.h`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSystem.h) / [`AudioSystem.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSystem.cpp) |
| 層 | Engine（出力レーン） |
| 上位ページ | [Playback/README.md](README.md) |
| 確認したコミット | `2863e97` |

`AudioSystem` は XAudio2 の窓口である。クリップ（デコード済み PCM）の登録、64 本のソースボイスの管理、バス（サブミックス）グラフの構築、X3DAudio による 3D 定位、リバーブ、メーターを受け持つ。ECS（`World`）は一切知らない。ECS を読んで `AudioSystem` を駆動するのは [AudioSourceSystem](AudioSourceSystem.md)。

## 1. 主要な型

### 1.1 `AudioHandle`

| メンバー | 型 | 意味 |
|---|---|---|
| `index` | `uint32_t` | `voices_` のスロット番号 |
| `generation` | `uint32_t` | スロットの世代。`0` は無効値の予約 |

`Play` のたびにスロットの `generation` が 1 増える（`0` になったら `1` へ戻す）。古いハンドルで `Stop` / `SetVoiceVolume` / `ApplyVoiceSpatial` を呼んでも、世代が合わなければ何もしない。`Pack()` / `Unpack()` で 64 bit に往復できる。

### 1.2 `Voice`（`AudioSystem` の private 内部型）

1 スロット = 1 本のソースボイス。フォーマットとバスが同じ限り XAudio2 のボイスを作り直さない。

| メンバー | 型 | 意味 |
|---|---|---|
| `voice` | `IXAudio2SourceVoice*` | XAudio2 のソースボイス |
| `generation` | `uint32_t` | 世代。`Play` のたびに +1 |
| `active` | `bool` | 再生中か |
| `priority` | `int32_t` | 大きいほど重要（既定 128） |
| `startSeq` | `uint64_t` | 再生開始の通し番号（`playSeq_` の値）。スティールの「古さ」 |
| `clip` | `AssetID` | 再生中のクリップ |
| `tag` | `uint64_t` | スクリプト v8 の予約ハンドル（`PlayDesc::tag`）。`0` = なし |
| `volume` | `float` | 基準音量。実際に書く値は `volume * フェード係数` |
| `fadeRemain` / `fadeTotal` | `float` | フェードアウトの残り秒数と全長。`fadeRemain > 0` の間フェード中 |
| `bus` / `channels` / `sampleRate` | `int` / `uint16_t` / `uint32_t` | ボイス再利用の判定キー |

### 1.3 `BusSlot` と `AudioBusState`

`AudioBusState` は `.mixer.json` の `MixerBus` を「親名 → 親 index」まで解決した形（`name`、`parent`、`volumeDb`、`mute`、`solo`、`reverbSend`）。`BusSlot` はそれに XAudio2 のサブミックス `voice`、メーターの効果 index `meterEffect`（`-1` = メーターなし）、表示用の `level` / `hold` を足したもの。`AudioSystem::buses_` が `BusSlot` の配列を持つ。

### 1.4 `AudioSpatial` / `AudioListenerState`

| 型 | メンバー | 意味 |
|---|---|---|
| `AudioSpatial` | `position`, `velocity` | ワールド座標（左手系・メートル）と速度（m/s） |
| | `spatialBlend` | 0 = 2D、1 = フル 3D |
| | `minDistance`, `maxDistance` | 減衰の開始距離と無音になる距離 [m]（既定 1、50） |
| | `rolloff` | 0 = Logarithmic、1 = Linear、2 = Inverse |
| | `dopplerScale` | 0 = ドップラー無効 |
| | `reverbSend` | リバーブバスへの送り量 |
| | `pitch` | ドップラーと合成する基準ピッチ |
| | `lpfCoefficient` | 直達側の追加ローパス係数（1 = 素通し、0 = 閉じ切る）。M68a で追加 |
| `AudioListenerState` | `position`, `forward`, `up`, `velocity` | `forward` の既定は +Z、`up` は +Y |

### 1.5 `PlayDesc` / `MusicDesc` / `AudioReverbParams`

- `PlayDesc`: `clip`、`bus`（既定 2 = SE）、`volume`、`pitch`、`loop`、`priority`、`spatial`（借用ポインタ。`Play` の呼び出し中だけ有効）、`tag`。
- `MusicDesc`: `path`、`key`、`bus`（既定 1 = BGM）、`volume`、`fadeSeconds`、`loop`、`loopStartFrame`、`loopEndFrame`。BGM は PCM 全展開せず [MusicStream](MusicStream.md) で鳴らす。
- `AudioReverbParams`: SDK の `XAUDIO2FX_REVERB_I3DL2_PARAMETERS` と同名・同順・同型の 13 個の POD。`.cpp` の `static_assert` が `sizeof` を一致させる。既定値は I3DL2 の DEFAULT（`Room = -10000` = 実質リバーブなし）。ゼロ初期化にしない（`DecayTime = 0` は SDK の有効範囲外）。

### 1.6 `AudioSystem` の定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kMaxVoices` | 64 | 同時発音数の上限 |
| `kMaxFreqRatio` | 4.0 | ソースボイス生成時に固定する周波数比の上限。ドップラー × ピッチ揺らぎで飽和しないよう、XAudio2 既定の 2.0 ではなく 4.0 |
| `kMaxBusChannels` | 8 | メーターとスクラッチの最大チャンネル数（7.1 まで） |
| `kSpatialHandleBytes` | 20 | `X3DAUDIO_HANDLE_BYTESIZE` と同値。`.cpp` の `static_assert` で検査 |
| `kMusicDefaultFadeSeconds` | 1.0 | BGM の既定クロスフェード長 [秒] |
| `kMusicStopFadeSeconds` | 0.1 | エディタで BGM を切るときの最小フェード [秒] |
| `kReverbMaxRate` | 48000 | リバーブサブミックスのサンプルレート上限 [Hz]（APO の制約）。`.cpp` 内 |
| `kReverbChannels` | 2 | リバーブサブミックスはステレオ固定 |
| `kMeterFallPerSec` / `kMeterHoldFallPerSec` | 1.6 / 0.35 | メーターの減衰速度（フルスケール/秒）。`.cpp` 内 |

## 2. 全体図

```mermaid
flowchart LR
    subgraph SRC["ソースボイス 64 本"]
        V1["Voice 0..63"]
    end
    subgraph BUS["バスグラフ（.mixer.json）"]
        BGM["BGM"]
        SE["SE"]
        UI["UI"]
        MASTER["Master（ルート）"]
    end
    REV["リバーブ サブミックス<br>ステレオ・上限 48000 Hz"]
    OUT["Mastering Voice"]
    MS["MusicStreamer<br>スロット 2"]
    V1 -->|"ドライ行列（X3DAudio）"| SE
    V1 -->|"リバーブ送り（スカラー）"| REV
    MS --> BGM
    BGM --> MASTER
    SE --> MASTER
    UI --> MASTER
    REV --> MASTER
    MASTER --> OUT
```

上図は既定の `DefaultMixer()`（`Master` の下に `BGM` / `SE` / `UI`）の場合。バスは `.mixer.json` で自由に増減できる。非ルートのバスは常に「親」と「リバーブ」の 2 本の send を持ち、送り量 0 で作っておく。こうするとリバーブ送りの変更が `SetOutputMatrix` だけで済み、ボイスの作り直しが要らない。

## 3. 主要な関数

### 3.1 初期化と終了

| 関数 | 内容 |
|---|---|
| `Init(bool enabled)` | `enabled == false`（`--no-audio`）なら何もせず `false`。COM を `CoInitializeEx(COINIT_MULTITHREADED)` で初期化し、`XAudio2Create`、`CreateMasteringVoice` の順に作る。`GetVoiceDetails` でマスターのチャンネル数（最大 8 に切り詰め）とサンプルレートを `masterChannels_` / `masterSampleRate_` へ控える。`BuildBusGraph` が失敗したら `Shutdown` して `false`。成功したら `voices_` を 64 本に `resize` し、`InitSpatial`、`music_->Init(xaudio_)`。 |
| `InitSpatial()` | `GetChannelMask` が 0 を返す仮想・ループバックデバイスでは `DefaultChannelMask(masterChannels_)` でチャンネル数から推定する。それでも 0 なら 3D を諦める。`X3DAudioInitialize(mask, X3DAUDIO_SPEED_OF_SOUND, ...)` が成功したら `x3dReady_ = true`。失敗してもオーディオ全体は落とさず 2D で動く。x3daudio.lib は Win10 SDK に存在せず、`xaudio2.lib` が `X3DAudioInitialize` / `X3DAudioCalculate` をエクスポートしている（ソース冒頭の注記）。 |
| `Shutdown()` | 先に `music_->Shutdown()`（ワーカースレッドを止めてから BGM ボイスを破棄）、次にソースボイス、バスグラフの順。 |

### 3.2 `BuildBusGraph()` — バスグラフの構築

処理の流れ:

1. `BusDepths(maxDepth)` で各バスのルートからの深さを求める。
2. 処理段（processing stage）を決める。`stageOf(i) = 2 * (maxDepth - depth[i]) + 1`、リバーブは `2 * maxDepth`。XAudio2 では段の小さいボイスが先に処理されるため、子バス → リバーブ → 親バス → ルートの順で処理される。
3. ルートバスを mastering voice 直結で作る。各バスには音量メーター APO（`XAudio2CreateVolumeMeter`、`OutputChannels = masterChannels_`）を 1 個載せる。
4. リバーブサブミックスを作る（ステレオ、レートは `min(masterSampleRate_, kReverbMaxRate)`、`XAudio2CreateReverb` の APO）。出力先はルートバス。失敗しても警告ログのみでリバーブなしで続行する。
5. 残りのバスを深さの昇順に作る（親が先に存在している必要がある）。send は `[親, リバーブ]`。
6. 全バスの `voice` が非 null か確認し、`ApplyBusGains` → `ApplyReverbSends` → `ApplyReverbParams` を呼ぶ。

`DestroyBusGraph()` は逆順で破棄する。入力を持つボイスの `DestroyVoice` は未定義動作なので、深さの降順 → リバーブ → ルートの順に回す。

### 3.3 バスの操作と再構築

| 関数 | 内容 |
|---|---|
| `ApplyMixer(const MixerAsset&)` | `ValidateMixer` で検証し、失敗なら警告ログを出して現在のグラフを保つ。成功なら `pendingBuses_` に写す。音量は `[kMinDb, kMaxBusDb]` へクランプ、`reverbSend` は `[0, 1]`（ルートは強制 0。ルートから送ると閉路になる）。`pendingRebuild_ = true` にするだけで、実際の再構築は次の `Update` で行う。 |
| `RebuildBusGraphNow()` | `Update` の頭から呼ばれる。`DestroyAllSourceVoices`（BGM も `StopNow`）→ `DestroyBusGraph` → `buses_` 入れ替え → `BuildBusGraph`。失敗したら `ResetToDefaultBuses` で既定ミキサーへ戻して再構築。デバイスなし（`xaudio_ == nullptr`）ならデータだけ差し替える。 |
| `SetBusVolumeDb` / `SetBusMute` / `SetBusSolo` / `SetBusReverbSend` / `SetReverbPreset` / `SetReverbWetDryMix` | 値を書いて `ApplyBusGains` / `ApplyReverbSends` / `ApplyReverbParams` を呼ぶ。ボイスの作り直しは起きない。 |
| `ApplyBusGains()` | `SoloEffectiveMutes(parents, mute, solo)`（[AudioMixer](AudioMixer.md)）でソロ規則を適用し、各サブミックスへ `SetVolume(silenced ? 0 : DbToLinear(volumeDb))`。 |
| `ApplyReverbSends()` | 各非ルートバスから `reverbVoice_` への送り行列を `SetOutputMatrix`。ステレオへの落とし込みは「偶数チャンネル → L、奇数チャンネル → R」（`(s % 2) == d`）。マスターがモノなら両側へ送る。 |
| `ApplyReverbParams()` | 響きを選ぶ唯一の場所（後述 §5.3）。 |
| `FindBus` / `HashBusName` / `FindBusHashed` | `FindBus` は大文字小文字を無視した名前引き（`_stricmp`）。`HashBusName` は小文字化してからハッシュする。スクリプト v8 の POD イベントが文字列を運べないための経路で、この 2 本以外でバス名をハッシュしない。 |

### 3.4 `Play(const PlayDesc&)`

入力は `PlayDesc`。出力は `AudioHandle`（失敗は無効ハンドル）。

1. `xaudio_ == nullptr`、`suspended_`、クリップ未登録、`clip.Empty()`、バスのボイスが null のいずれかなら `{}`。
2. `AcquireSlot(priority)`: 空きスロットを先頭から探す。なければ `PickVoiceToSteal`（[VoicePolicy.h](../../../../../../src/Engine/Engine/Audio/Playback/VoicePolicy.h)）で奪う相手を決め、`StopSlot` して再利用する。候補なし（全部が自分より重要）なら再生を諦める。
3. `EnsureSourceVoice`: チャンネル数・サンプルレート・バスが同じなら再利用。違えば `DestroyVoice` して作り直す。作成時に `XAUDIO2_VOICE_USEFILTER`、最大周波数比 `kMaxFreqRatio`、send は `[バス, リバーブ]`（両方 `XAUDIO2_SEND_USEFILTER`）。作成直後に XAudio2 が張った既定出力行列を `defaultMatrix_[channels-1]` へ読み出して控える（1ch / 2ch のみ）。リバーブ send は既定だと素通しなので `kZeroMatrix` で潰す。
4. `XAUDIO2_BUFFER` を組む。`pAudioData` は `clips_` の実体を直接指す（コピーしない）。`loop` なら `XAUDIO2_LOOP_INFINITE`。
5. `SetVolume(ClampVolume)`、`SetFrequencyRatio(ClampPitch)`。
6. 定位を `Start` の前に確定する。`desc.spatial != nullptr` なら `ApplySpatialToVoice`、なければ `ResetVoiceTo2D`。スロットは使い回されるので、2D の音でも必ず `ResetVoiceTo2D` を通る。
7. `SubmitSourceBuffer` と `Start(0)`。失敗なら `StopSlot` して `{}`。
8. `active`、`priority`、`clip`、`tag`、`volume` を書き、フェードをクリアし、`startSeq = ++playSeq_`、`++generation`。

`Stop(h)` は世代が合うときだけ `StopSlot`。`Stop(h, fadeSeconds)` は `fadeSeconds <= 0` なら即停止。すでにフェード中で残りが指定以下なら何もしない（連打で停止が延びない）。それ以外は `fadeTotal` / `fadeRemain` を設定するだけで、実際の音量低下は `Update` が行う。

`StopSlot(Voice&)` は `Stop(0)` と `FlushSourceBuffers`（提出済みバッファの参照を切る）の後、`active`、`clip`、`tag`、フェード状態を落とす。`tag` を落とさないと、鳴り終わったハンドルが次の音を掴む。

### 3.5 `Update(float dt)`

呼び出し元は `EngineLoop`（`audioSystem.Update(dt)`。`dt` は実時間秒）。

1. `pendingRebuild_` なら `RebuildBusGraphNow`。UI のドラッグで 1 フレームに何度 `ApplyMixer` が呼ばれても、再構築は 1 回で済む。
2. `xaudio_ == nullptr` なら終了。
3. 全ボイスを走査する。フェード中なら `fadeRemain -= dt`、0 以下で `StopSlot`、そうでなければ `SetVolume(volume * fadeRemain / fadeTotal)`。続いて `GetState` で `BuffersQueued == 0` のボイスを `StopSlot` で回収する（ループ再生中は 1 のままなので回収されない）。
4. `music_->Update(dt)`。

`suspended_` でも 3 と 4 は回る。早期 return すると、再生し終えたボイスが `active` のまま残ってスロットが枯れる。

`SetSuspended(true)` は立ち上がりの 1 回だけ `StopAll()`（ボイスプールのみ）と `music_->StopNow()` を呼ぶ。以後 `Play` / `PlayMusic` は無効を返す。呼び出し元は `EngineLoop` で、記録中・再生検証中・捨てた未来の音を断つ場面。

## 4. 3D 定位 — `ApplySpatialToVoice`

入力は `Voice` と `AudioSpatial`。X3DAudio で行列・ドップラー・LPF・リバーブ量を求め、`spatialBlend`（`blend`）で 2D 側と補間する。

```mermaid
flowchart TD
    A["AudioSpatial + listener_"] --> B{"x3dReady_ かつ<br>src が 1〜2ch か"}
    B -->|"いいえ"| R["ResetVoiceTo2D<br>素通し"]
    B -->|"はい"| C["BuildRolloffCurve<br>正規化カーブ点列"]
    C --> D["X3DAudioCalculate<br>MATRIX / DOPPLER / LPF_DIRECT<br>+ REVERB / LPF_REVERB"]
    D --> E["ドライ行列<br>Lerp(def2D, 3D行列, blend)"]
    D --> F["リバーブ送り<br>reverbSend * Lerp(1, ReverbLevel, blend)"]
    D --> G["LPF 周波数<br>2 sin(pi/6 * c)"]
    D --> H["周波数比<br>pitch * Lerp(1, DopplerFactor, blend)"]
```

要点:

- エミッタの設定: `CurveDistanceScaler = maxDistance`（下限 1e-4）、`pVolumeCurve` は `BuildRolloffCurve` の点列（2 点以上のとき）、`ChannelRadius = kEmitterChannelRadius`（1.0）、`pChannelAzimuths = kStereoAzimuths`（左 270°、右 90°）、`DopplerScaler = max(dopplerScale, 0)`。`pLPFDirectCurve` などは null（X3DAudio の既定）。
- ドライ行列は `blendScratch_[i] = Lerp(def2D[i], matrixScratch_[i], blend)`。`def2D` は §3.4 で控えた XAudio2 の既定行列。これを自前で書き起こすと 5.1 / 7.1 環境で既定と違う鳴り方になるため、読み出した値を使う。
- リバーブ送りは X3DAudio が返すスカラー `ReverbLevel` を使う。モノ音源は両チャンネルへ、ステレオ音源は同じ index へ 1 対 1 で送る（全要素へ複製するとステレオだけエネルギーが 2 倍になる）。
- LPF は経路別（ドライとリバーブ）に `SetOutputFilterParameters`。周波数は `2 sin(π/6 · c)`（`c = Lerp(1, coefficient, blend)`）。ドライ側の係数は `min(dsp.LPFDirectCoefficient, s.lpfCoefficient)`。乗算ではなく `min` なので、遮蔽ぶんを足しても二重に暗くならない。`s.lpfCoefficient` の既定 1.0 なら 1 ビットも変わらない。
- `blend = 0` は 3D を通さない 2D 再生と完全に同一になるよう保つ。
- 3 チャンネル以上のソースは 3D を諦めて素通し（デコーダが返すのは 1ch / 2ch のみ。stb_vorbis は `STB_VORBIS_MAX_CHANNELS = 2`）。「定位より音が消えないこと」を優先する。

### 4.1 距離減衰カーブ

`RolloffGain` と `BuildRolloffCurve` は [Spatial/README.md](../Spatial/README.md) の `SpatialMath.h` にある純関数。`AudioSystem` はカーブ点列を `X3DAUDIO_DISTANCE_CURVE_POINT` へ写すだけ。

## 5. リバーブとメーター

### 5.1 プリセット

`kReverbPresets` は 11 個。名前の並びは Default、Generic、Room、SmallRoom、MediumRoom、LargeRoom、Hall、Cave、Underwater、Arena、Plate で、`Hall` の実体は `XAUDIO2FX_I3DL2_PRESET_MEDIUMHALL`。名前の表は `AudioMixer.cpp` の `kReverbPresetNames` にあり、`kReverbPresetCount`（11）を `static_assert` で一致させる。`.mixer.json` には名前で保存するので、表の並びを変えても既存ファイルは壊れない。

### 5.2 上書き（M68b）

`SetReverbOverride(p)` / `ClearReverbOverride()` は `reverbOverride_` と `reverbOverrideActive_` だけを書き、`ApplyReverbParams()` を呼ぶ。`reverbPreset_`（ミキサー窓の combo と `.mixer.json` の値）には書き戻さない。

### 5.3 `ApplyReverbParams()`

```cpp
XAUDIO2FX_REVERB_I3DL2_PARAMETERS i3dl2 =
    reverbOverrideActive_ ? FromPod(reverbOverride_) : kReverbPresets[idx];
XAUDIO2FX_REVERB_PARAMETERS native = {};
ReverbConvertI3DL2ToNative(&i3dl2, &native, FALSE); // FALSE = ステレオ
native.WetDryMix = std::clamp(reverbWetDry_, 0.0f, 100.0f);
reverbVoice_->SetEffectParameters(0, &native, sizeof(native));
```

「上書きがあればそれ、なければ資産のプリセット」の選択はここ 1 か所だけ。分岐を増やすと、ホットリロードやバスグラフ再構築の経路が上書きを取りこぼす（ソースの注記）。再構築の経路は `BuildBusGraph` の末尾でこれを呼ぶので、上書きは自動で再適用される。

### 5.4 `PollBusMeters(float dt)`

窓が開いている間だけ呼ぶ。流入する `active` ボイスが 1 つもないバスは 0 へ落とす（入力のないサブミックスは APO が回らず、`GetEffectParameters` が前の値を返し続けるため）。「流入あり」は各 `active` ボイスのバスから親を辿って印を付ける。ピークは `+12 dB` 相当（線形 4.0）で頭打ち。`level` はアタック即時、リリースは `kMeterFallPerSec * dt` で落とす。`hold` は `kMeterHoldFallPerSec * dt` で落とす。減衰を実時間 `dt` で掛けるのは、6500 fps でもチラつかせないため。

## 6. クリップの登録

| 関数 | 内容 |
|---|---|
| `IdForFile(path)` | `assetkey::Resolve(NormalizePathKey(path))`。`.meta` の GUID がキー（未移動のアセットは path-hash と同値）。 |
| `LoadClipFile(path)` | `xaudio_ == nullptr` なら何もしない（`--no-audio` で BGM などの大きなファイルを展開しない）。登録済みなら冪等に ID を返す。`LoadAudioFile` でデコードし `RegisterClip`。 |
| `RegisterClip(id, clip, name)` | 差し替え前に `StopVoicesUsingClip(id)` を呼ぶ。`XAUDIO2_BUFFER` が `clips_` のバイト列を直接指しているため、止めずに差し替えると use-after-free になる。 |
| `RegisterClipName(key, id)` | 名前キー（`HashStr(key)`）→ ID。同名は後勝ち。`PlaySound("beep")` 経路の入口はここ 1 か所。 |
| `ReloadClipFile(path)` | ホットリロード用。未登録のパスは何もしない。読み込み失敗（書き込み途中の共有違反など）は `false` を返し、呼び出し側がリトライしてよい。 |
| `ResolveClipKey(key)` | 名前キーで引き、無ければ `AssetID` そのものとみなす（スクリプトは名前でもパス GUID でも指せる）。 |
| `Enumerate()` | 名前昇順、同名なら ID 昇順で返す（ハッシュの反復順を表に出さない）。 |

`StopVoicesUsingClip` は該当ボイスを `StopSlot` した上で `DestroyVoice` する。`DestroyVoice` は音声スレッドがそのボイスのデータ参照を終えるまで待つので、直後の旧 PCM 解放が安全になる。

## 7. 前提と落とし穴

- 決定論レーンの外。sim はミキサーの値もボイスの状態も読まない。再生位置や再生中判定を sim へ公開するとリプレイが壊れる（ヘッダ冒頭の注記）。
- `AudioHandle` 以外でボイスを指さない。スロットは使い回される。
- バスグラフの再構築は全ソースボイスと BGM を破棄する。トポロジ変更はエディタ操作でしか起きないので許容されている。
- `Update` の `dt` は実時間。フェードの進行に固定 Tick の `fixedDt` を使うと、6500 fps の Runtime でフェードが 100 倍速で終わる（ソースの注記）。
- `AudioSystem.h` は `x3daudio.h`（と Windows.h）を include できないため、`X3DAUDIO_HANDLE`（20 バイト）を `uint32_t x3dHandle_[kSpatialHandleBytes / 4]` で持つ。`alignas(4)` の `BYTE[]` にしないのは C4324 を避けるため（ヘッダのコメント）。
- `Play` が返す `AudioHandle` が無効になる理由は 5 つ以上ある（デバイスなし、`suspended_`、クリップ未登録、全ボイスが自分より重要、`SubmitSourceBuffer` 失敗）。呼び出し側は戻り値を確認する。

## 8. 関連

- 駆動側: [AudioSourceSystem](AudioSourceSystem.md)
- ミキサーの検証とソロ規則: [AudioMixer](AudioMixer.md)
- BGM: [MusicStream](MusicStream.md)
- 距離減衰の式: [Spatial/README.md](../Spatial/README.md)
- ADR: [ADR-017](../../../../../adr/ADR-017-acoustic-audio.md)
