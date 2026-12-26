# MusicStream — BGM のストリーミングとクロスフェード

| 項目 | 内容 |
|---|---|
| 対象ソース | [`MusicStream.h`](../../../../../../src/Engine/Engine/Audio/Playback/MusicStream.h) / [`MusicStream.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/MusicStream.cpp)、[`MusicMath.h`](../../../../../../src/Engine/Engine/Audio/Playback/MusicMath.h)、[`StbVorbis.h`](../../../../../../src/Engine/Engine/Audio/Playback/StbVorbis.h) / [`StbVorbisImpl.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/StbVorbisImpl.cpp) |
| 層 | Engine（出力レーン） |
| 上位ページ | [Playback/README.md](README.md) |
| 確認したコミット | `2863e97` |

数分の BGM を PCM へ全展開すると数十 MB になる。そこで SE の `AudioClip` 表（`clips_`）には載せず、ディスク（wav）または圧縮バイト列（ogg）から逐次デコードして鳴らす。ボイスプールとは別のレーンで、ワーカースレッド 1 本とスロット 2 個（A / B）で動く。曲を切り替えると等パワークロスフェードする。決定論レーンの外で、sim は結果を一切読まない。

## 1. 全体図

```mermaid
flowchart LR
    subgraph MAIN["メインスレッド"]
        PL["Play / Stop / StopNow<br>Update（フェード進行）"]
    end
    subgraph WK["ワーカー 1 本"]
        FL["WorkerLoop<br>FillSlot（デコード + Submit）"]
    end
    subgraph AU["XAudio2 オーディオスレッド"]
        CB["OnBufferEnd<br>SetEvent のみ"]
    end
    subgraph SL["Slot A / Slot B"]
        RING["ring: 4 ブロック x 200 ms"]
        SRC["MusicSource<br>wav シーク読み / ogg 逐次デコード"]
    end
    PL -->|"mu_"| SL
    FL -->|"mu_"| SL
    SRC --> RING
    RING -->|"SubmitSourceBuffer"| VOICE["IXAudio2SourceVoice"]
    VOICE --> CB
    CB -->|"bufferEnd_ イベント"| FL
    VOICE --> BGM["BGM バス"]
```

スレッド分担（崩すと即クラッシュする、とヘッダが明記している）:

| スレッド | やってよいこと |
|---|---|
| メイン | ボイスの生成・破棄、ファイルを開く・閉じる、`Start` / `Stop`、ゲイン（フェード）の更新 |
| ワーカー | リングの補充（デコードと `SubmitSourceBuffer`）のみ。ECS も `World` も読まない（決定論契約 7） |
| オーディオスレッド | `OnBufferEnd` コールバックで `SetEvent` を 1 回呼ぶだけ。`SubmitSourceBuffer` / `Stop` / `GetState` / `DestroyVoice` を呼ぶと自己デッドロックする |

排他は `mu_` 1 本（スロット状態と voice ポインタ）。コールバックは `mu_` を取らないので、`mu_` を持ったまま `DestroyVoice` を呼んでもデッドロックしない。

## 2. 主要な型

### 2.1 `MusicSource`

ストリーミング元。XAudio2 にもスレッドにも依存せず、selftest がデバイスなしで叩ける。

| メンバー | 型 | 意味 |
|---|---|---|
| `channels_` / `sampleRate_` | `uint16_t` / `uint32_t` | `channels_ != 0` が「開いている」 |
| `totalFrames_` | `int64_t` | 総フレーム数 |
| `pos_` | `int64_t` | 次に読むフレーム位置 |
| `file_` / `info_` / `scratch_` | `std::ifstream` / `WavInfo` / `vector<uint8_t>` | wav 用。`scratch_` は生バイト → 16 bit 変換の中継（ブロック 1 枚ぶん） |
| `vorbis_` / `oggBytes_` / `arena_` | `stb_vorbis*` / `vector<uint8_t>` / `vector<char>` | ogg 用。圧縮バイト列は丸ごとメモリへ読み、展開はしない |

`Open(path)`: 先頭 64 KiB（`kWavHeaderProbeBytes`）を読んで `ParseWavHeader` を試す。wav なら `data` チャンクが名乗る長さを信用せずファイル長でクランプして `totalFrames_` を決め、ファイルは開いたままにする（0xFFFFFFFF を書くストリーム wav が実在するため）。wav でなければ ogg とみなし、`stb_vorbis_open_memory` を 1 MiB（`kVorbisArenaBytes`）のアリーナ付きで開く。`stb_vorbis` はフレーム毎の一時領域を既定で `alloca` で取るので、ワーカー（既定スタック 1 MB）で回すにはアリーナが要る。アリーナ不足で開けなければ `alloca` 経路へ戻して再挑戦する。

`Read(dst, frames)`: 残りフレームでクランプして `ReadWav` か `ReadOgg`。`ReadWav` は毎回 `seekg` で絶対位置へ移ってから読み、`ConvertWavSamples`（`AudioClip.h`）で 16 bit へ変換する。変換を `DecodeWav` と同じ 1 本に通すのは、全展開では鳴るのにストリーミングでは無音、という食い違いを防ぐため。`Seek(frame)` は ogg では `stb_vorbis_seek` を呼び、wav では位置を覚えるだけ。

### 2.2 `MusicStreamer::Slot`（`.cpp` 内）

1 スロット = 1 曲。オーディオスレッドが `cb` とリングを直接見るので、アドレスが動いてはいけない。`std::array<unique_ptr<Slot>, 2>` で持つ（再確保で move する `std::vector` は禁止）。

| メンバー | 型 | 意味 |
|---|---|---|
| `voice` | `IXAudio2SourceVoice*` | |
| `cb` | `MusicVoiceCallback` | `DestroyVoice` まで参照される。ボイスより長生きさせる |
| `ring` | `vector<int16_t>` | `kMusicRingBlocks × blockFrames × channels`。開いた時に 1 度だけ確保し、再生中に `resize` しない |
| `src` | `MusicSource` | |
| `key` | `uint64_t` | 同一曲判定用 |
| `blockFrames` / `lastBlock` / `cursor` | `int` / `int` / `int64_t` | 1 ブロックのフレーム数、最後に書いたブロック、次に読むフレーム |
| `loop` / `looping` | `MusicLoop` / `bool` | |
| `active` / `feeding` / `playing` / `underrun` | `bool` | 使用中 / まだ供給する / `Start` 済み / アンダーラン報告済み |
| `loops` | `int64_t` | ループ点を回った回数（停止ログに出る） |
| `volume` / `gain` / `appliedVolume` | `float` | 曲の音量、フェードのゲイン、最後に `SetVolume` した値 |
| `fadeElapsed` / `fadeLength` / `fadeDir` | `double` / `double` / `int` | +1 = フェードイン、-1 = フェードアウト、0 = 定常 |

### 2.3 定数（`MusicMath.h`）

| 定数 | 値 | 意味 |
|---|---|---|
| `kMusicRingBlocks` | 4 | リングのブロック数 |
| `kMusicBlockMs` | 200 | 1 ブロックの長さ [ms]。4 × 0.2 秒 = 0.8 秒の先読みで、メインスレッドがその間止まっても途切れない |
| `MusicStreamer::kSlots` | 2 | クロスフェード用のスロット数 |

## 3. 主要な関数

### 3.1 `MusicStreamer::Play(const MusicRequest&, IXAudio2SubmixVoice* dest)`

1. 同じ `key` の曲が `active` かつ `fadeDir >= 0` で鳴っていれば、頭出しし直さず音量だけ更新して `true`（シーン遷移での BGM 引き継ぎ）。フェードアウト中のものは対象外。
2. `AcquireSlot`: 空きスロット、なければ `gain * volume` が最小のスロットを捨てる（聞こえている音への影響が最小）。`ReleaseSlot` で前の曲の残骸を消す。
3. `MusicSource::Open`。1 ブロックのフレーム数は `sampleRate * kMusicBlockMs / 1000`。リングを確保し、`ResolveMusicLoop` でループ点を正規化。
4. ソースボイス作成。送りは BGM バス 1 本だけ（3D 行列もリバーブ送りも通さない）、最大周波数比は 1.0（ピッチを動かさない）。コールバックは `Slot::cb`。
5. 他のアクティブなスロットを旧曲とみなす。`fade <= 0` なら即 `ReleaseSlot`。そうでなければ `fadeDir = -1`、`fadeElapsed = MusicFadeOutElapsedFor(gain, fade)`、`key = 0`。
6. 新曲は `fadeDir = +1`（`fade <= 0` なら定常でゲイン 1）、ゲイン 0 から開始。
7. メインスレッドで `FillSlot` してリングを満たしてから `Start(0)`（先読み 0 で始めると出だしが途切れる）。`playing = true` にして `bufferEnd_` を `SetEvent` し、以後の補充をワーカーに任せる。

`Stop(fadeSeconds)`: `<= 0` で即 `ReleaseSlot`。そうでなければフェードアウトへ（すでにフェードアウト中のものは長さを上書きしない）。`StopNow()` は全スロットを即解放する。バスグラフ再構築と `SetSuspended` の前に必ず呼ぶ（送り先サブミックスが消えるため）。

### 3.2 `FillSlot`（ワーカーと `Play` が呼ぶ）

```cpp
int refill = MusicRefillCount(static_cast<int>(st.BuffersQueued), kMusicRingBlocks);
while (refill-- > 0 && s.feeding) {
    const int block = MusicNextBlock(s.lastBlock, kMusicRingBlocks);
    ...
    const int64_t take = MusicChunkFrames(s.cursor, want, s.loop, s.looping, s.src.TotalFrames());
    if (take <= 0) { /* looping なら s.src.Seek(s.loop.start); s.cursor = s.loop.start; */ }
```

- 空きブロック数は `MusicRefillCount(queued, blocks)`（`queued < blocks` の間だけ `blocks - queued`）。`queued == blocks` で書くと XAudio2 が読んでいるブロックを上書きする。
- 1 ブロックの途中でループ点に当たったら、同じブロックの続きを `loop.start` から埋める。ループ点をブロック境界で量子化しないので、サンプル単位で継ぎ目なく回る。直後にまた 0 フレームしか取れなければ壊れた素材として供給を止める（無限ループ防止）。
- 読み取り失敗（共有違反・破損）、`SubmitSourceBuffer` 失敗はそこで `feeding = false`。最後のブロックには `XAUDIO2_END_OF_STREAM` を付ける。
- `playing` かつ `feeding` なのに `BuffersQueued == 0` ならアンダーラン。1 再生につき 1 度だけ警告ログを出す。

### 3.3 `Update(float dt)`（メインスレッド、`AudioSystem::Update` から）

フェード中のスロットは `fadeElapsed += dt` として `MusicCrossfadeGains(fadeElapsed, fadeLength)` から `gain` を決める（フェードアウトは `from`、フェードインは `to`）。`fadeElapsed >= fadeLength` で、フェードアウトなら `ReleaseSlot`、フェードインなら `gain = 1`。`gain * volume` が前回値と違うときだけ `SetVolume`。`feeding == false` かつ `BuffersQueued == 0` の非ループ曲の鳴り終わりもここで回収する。

### 3.4 `WorkerLoop`

優先度 `THREAD_PRIORITY_ABOVE_NORMAL`。`WaitForMultipleObjects`（`bufferEnd_` と `quit_`、タイムアウト 50 ms）で待ち、起きるたびに `mu_` を取って全 `active` スロットへ `FillSlot`。タイムアウトは起床イベントを取りこぼしても追いつくため。バッファごとのログは出さない（`logging::SetCurrentFrame` がメインスレッド専用のため）。

### 3.5 `Shutdown`

破棄順はここが唯一の正（ソースコメント）。1) ワーカーを `quit_` で止めて `join`、2) `Stop` → 3) `FlushSourceBuffers` → 4) `DestroyVoice` → 5) リング・デコーダ解放（`ReleaseSlot` がこの順）。`AudioSystem::Shutdown` は BGM を最初に止める。

## 4. アルゴリズム

### 4.1 ループ点の正規化 `ResolveMusicLoop(loopStart, loopEnd, totalFrames)`

| 入力 | 結果 |
|---|---|
| `totalFrames <= 0` | `0..0`（呼び出し側は再生を諦める） |
| `loopStart <= 0` | `start = 0`。`start >= totalFrames` も 0 に戻す |
| `loopEnd <= 0` または `loopEnd > totalFrames` | `end = totalFrames` |
| `end <= start` | `0..totalFrames`（全体ループ） |

`MusicChunkFrames(cursor, want, loop, looping, totalFrames)` は `limit = looping ? loop.end : totalFrames` として `min(want, limit - cursor)`、`limit - cursor <= 0` なら 0。カーソルがループ区間より手前（イントロ）にあってもよい（`loop.end` に達して初めて `loop.start` へ戻る）。

### 4.2 等パワークロスフェード

線形補間だと中間でパワーが約 -3 dB へこむので、cos / sin を使う。

$$ t = \frac{\mathrm{elapsed}}{\mathrm{duration}},\quad g_{from} = \cos\left(\frac{\pi}{2}t\right),\quad g_{to} = \sin\left(\frac{\pi}{2}t\right) $$

`g_from² + g_to² = 1` が全域で成り立つ。`duration <= 0` または `elapsed >= duration` は完了（`from = 0`、`to = 1`）。`elapsed` は開始からの絶対経過時間で渡す。毎フレーム掛け足すと高 fps で丸め誤差が積もるため。

フェード中の曲をさらに上書きするときは、逆関数で現在のゲインに相当する経過時間から継ぐ。

$$ \mathrm{elapsed} = \frac{\arccos(g)}{\pi/2}\cdot \mathrm{duration} $$

経過 0 から始めるとゲインが 1.0 へ跳ねてクリックノイズが出る（`MusicFadeOutElapsedFor`）。

## 5. stb_vorbis の取り込み規則

- [`StbVorbis.h`](../../../../../../src/Engine/Engine/Audio/Playback/StbVorbis.h) が設定マクロの単一情報源。`STB_VORBIS_NO_STDIO`、`STB_VORBIS_NO_PUSHDATA_API`、`STB_VORBIS_MAX_CHANNELS 2` を定義し、`STB_VORBIS_HEADER_ONLY` で宣言部だけを取り込む。`NO_PULLDATA_API` と `NO_INTEGER_CONVERSION` は定義しない（前者を消すと `stb_vorbis_seek` が、後者を消すと 16 bit 直取りが消えるため）。マクロが TU 間でズレると ODR 違反になるので、利用側は必ずこのヘッダを通す。
- [`StbVorbisImpl.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/StbVorbisImpl.cpp) は実装部を展開する専用 TU。実装部がファイルスコープで `int8` / `uint8` / `int16` といった無プレフィックスの typedef を撒くため、他のコードと同居させない。`StbImpl.cpp` へ混ぜてはいけない。サードパーティ警告は `#pragma warning(push, 0)` と C4701 / C4702 / C4703 の明示 disable で抑える。
- 3 チャンネル以上の ogg は `STB_VORBIS_MAX_CHANNELS = 2` の制約でデコードに失敗する（`DecodeOgg` のコメント）。

## 6. 前提と落とし穴

- `AudioSystem::SetSuspended(true)` と、バスグラフ再構築（`DestroyAllSourceVoices`）は BGM を止める。送り先サブミックスが消えるため。
- BGM レーンは 1 本（スロット 2 個はクロスフェード用）。`stream` の `AudioSource` を 2 つ置くと後勝ちでクロスフェードし、「この音源の曲だけ止める」は原理的にできない（`StopEntity` のコメント）。
- ブロック単位のログは出さない。`ReleaseSlot` の停止ログに `loops`（ループ点を回った回数）と `underrun` が出るので、継ぎ目とアンダーランの実測に使える。
- `MusicPlaying()` と `MusicKey()` はエディタ UI 専用。ABI へは絶対に出さない（決定論契約 5: 再生状態を sim へ戻さない）。

## 7. テスト

`AudioSelfTest.cpp` の (16)（`MusicMath.h` の純関数）と (17)（ストリーミング読み出し）が対応する。

| テスト | 固定している性質 |
|---|---|
| (16) ループ点 | 0 指定 = 全体、明示点は保持、逆転・末尾超過・先頭超過は全体へ、空ソースは `end == 0` |
| (16) チャンク | ループ終端で切れる、終端で 0（巻き戻し）、非ループはファイル末尾まで、イントロから途切れず供給 |
| (16) リング | 空なら全ブロック補充、満杯なら 0、1 ブロック減れば 1 ブロックだけ補充、投入は厳密に round-robin |
| (16) クロスフェード | 開始 `from = 1, to = 0`、終了 `from = 0, to = 1`、中間で `from² + to² ≈ 1`、長さ 0 は即時、途中から再開してもゲイン連続 |
| (17) ストリーミング | 一時 wav（ステレオ 0.25 秒）を `MusicSource` で 700 フレームずつ読んだ連結が `DecodeWav` の全展開と完全一致、EOF で 0、シーク後の 700 フレームが全展開と一致、EOF 超えのシークは拒否 |

## 8. 関連

- [AudioSystem](AudioSystem.md)（`PlayMusic`、`StopMusic`、`Update`）
- [SoundAsset とデコード](SoundAsset.md)（`PlayMusicSound`、`ConvertWavSamples`）
- [Playback/README.md](README.md)
