# AudioMixer — `.mixer.json` とバストポロジの検証

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AudioMixer.h`](../../../../../../src/Engine/Engine/Audio/Playback/AudioMixer.h) / [`AudioMixer.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/AudioMixer.cpp)、[`VoicePolicy.h`](../../../../../../src/Engine/Engine/Audio/Playback/VoicePolicy.h) |
| 層 | Engine（出力レーン） |
| 上位ページ | [Playback/README.md](README.md) |
| 確認したコミット | `2863e97` |

ミキサーの編集データ（`MixerAsset`）と、その検証・ソロ規則の純関数を置く。XAudio2 には依存しないので、`RunAudioSelfTest` がデバイスなしで叩ける。実行時のバスグラフは [AudioSystem](AudioSystem.md) が持ち、`ApplyMixer(const MixerAsset&)` で写す。決定論レーン外で、sim はミキサーの値を一切読まない。

## 1. 主要な型

### 1.1 `MixerBus`

| メンバー | 型 | 意味 |
|---|---|---|
| `name` | `std::string` | 空不可。大文字小文字を無視して一意 |
| `parent` | `std::string` | 空 = ルート。ルートはちょうど 1 本 |
| `volumeDb` | `float` | dB。`kMinDb`（-80）で無音。上端は `kMaxBusDb`（12） |
| `mute` / `solo` | `bool` | |
| `reverbSend` | `float` | リバーブバスへの送り量 0..1。ルートは常に 0（リバーブの出力先がルートなので、ルートから送ると閉路になる） |

### 1.2 `MixerAsset`

| メンバー | 型 | 意味 |
|---|---|---|
| `hash` | `uint64_t` | = GUID。`MixerLibrary` のキー |
| `name` / `path` | `std::string` / `std::wstring` | |
| `buses` | `std::vector<MixerBus>` | |
| `reverbPreset` | `std::string` | 名前で保存（既定 `"Default"`）。`ReverbPresetIndex` で解決 |
| `reverbWetDryMix` | `float` | 既定 100。リバーブ「バス」は 100 % wet が既定で、送り量で調整する |

### 1.3 `MixerLibrary`

登録済み `.mixer.json` の管理（`SoundLibrary` と同じ流儀）。メンバーは `mixers_`（`unordered_map<uint64_t, MixerAsset>`）と `active_`（今鳴っているミキサーのハッシュ。`AudioSystem` のバスグラフはグローバルに 1 つなので、ライブラリ側で「どれが鳴っているか」を持つ）。

| 関数 | 内容 |
|---|---|
| `HashForPath(path)` | `assetkey::Resolve(NormalizePathKey(path))`。`.meta` の GUID がキー |
| `LoadFromFile(path)` | JSON を読み、`FromJson` → `name` をファイル名から付け → `ValidateMixer`。壊れたトポロジは読み込み自体を拒否して 0 を返す（中途半端に適用すると「どのバスに音が流れているか」が説明できなくなるため）。成功なら `Register` |
| `SaveToFile(hash)` | `ToJson` を 2 スペースで書く（`WriteFileReplacing`） |
| `Enumerate()` | 名前昇順（同名はハッシュ昇順）。ハッシュコンテナの反復順を表に出さない |
| `PickStartupMixer()` | 名前が `default`（大文字小文字無視）のものを優先し、無ければ名前順の先頭。1 本も無ければ 0 |
| `ToJson` / `FromJson` | キーは `engine`、`mixer`（= 1）、`name`、`buses[]`（`name` / `parent` / `volumeDb` / `mute` / `solo` / `reverbSend`）、`reverbPreset`、`reverbWetDryMix`。読み込み時に `volumeDb` を `[kMinDb, kMaxBusDb]`、`reverbSend` を `[0, 1]`、`reverbWetDryMix` を `[0, 100]` へクランプする |

## 2. 純関数

| 関数 | 内容 |
|---|---|
| `FindMixerBus(m, name)` | 大文字小文字を無視して線形探索。見つからなければ -1 |
| `MixerBusParents(m)` | 各バスの親 index。-1 = ルート（`parent` が空）、-2 = 親名が解決できない（孤児）。自分自身を親に指定した場合も -2 |
| `MixerBusDepths(m)` | ルートからの深さ。親を辿って `n` 回を超えたら循環とみなし -1。孤児に辿り着いたバスも -1。検証用 |
| `ValidateMixer(m, &error)` | 下記の 5 条件。最初の違反だけ `error` に書く |
| `SoloEffectiveMutes(parents, mute, solo)` | ソロ規則の実体。実行時とアセット編集が同じ 1 実装を共有する |
| `MixerEffectiveMutes(m)` | `MixerAsset` 版 |
| `DefaultMixer()` | `Master` の下に `BGM` / `SE` / `UI`。`AudioSystem` の初期バス構成でもある |
| `ReverbPresetName(index)` / `ReverbPresetIndex(name)` | 範囲外は `"Default"`、未知名は 0 |

`AudioSystem::BusDepths` は検証済みの木が前提で -1 を持たない別実装（ヘッダとソースのコメントで区別されている）。

### 2.1 `ValidateMixer` の条件

1. バスが 1 本以上ある。
2. 名前が非空で、`FindMixerBus` が自分の index を返す（= 重複なし）。
3. `parent` が空のバスがちょうど 1 本（ルート）。
4. すべての親名が解決できる。
5. 循環がない（`MixerBusDepths` が全バスで 0 以上）。

### 2.2 ソロ規則 `SoloEffectiveMutes`

```mermaid
flowchart TD
    A["solo が 1 つでも立っているか"] -->|"いいえ"| B["keep = 全バス 1<br>mute のものだけ無音"]
    A -->|"はい"| C["keep = 全バス 0 から始める"]
    C --> D["各バス i を根へ辿り<br>途中にソロがあれば keep[i] = 1<br>（ソロの子孫）"]
    C --> E["i 自身がソロなら<br>祖先すべての keep = 1"]
    D --> F["mutes[i] = mute[i] または keep[i] == 0"]
    E --> F
```

ソロが立つと「ソロバス自身 + その祖先 + その子孫」以外を落とす。祖先を残さないと、ソロにした音がマスターまで届かない。入力のサイズ（`mute` / `solo` と `parents`）が合わないときは全 0 を返す（呼び出し側の組み立てミスで無音にはしない）。計算量は O(n²) 程度（各バスから根まで辿る。`n` はバス数で数本）。

## 3. `VoicePolicy.h`

XAudio2 にも D3D にも依存しない純関数のヘッダ。

| 要素 | 内容 |
|---|---|
| `VoiceSlotInfo` | `active`、`priority`（既定 128。大きいほど重要。Unity の 0 = 最重要とは逆）、`startSeq`（小さいほど古い） |
| `PickVoiceToSteal(slots, count, newPriority)` | 候補は `active` かつ `priority <= newPriority`（自分より重要な音は奪わない）。候補のうち `priority` が最小のもの、同値なら `startSeq` が最小（最古）のものの index を返す。候補なしは -1。比較キー `(priority, startSeq)` が全順序で `startSeq` が一意なので、走査順に依存しない（spec 11.2 規則 7） |
| `kMinDb` | -80。dB フェーダの下端で、-∞ 扱いの無音 |
| `DbToLinear(db)` | `db > kMinDb` でなければ 0（NaN もここで無音に落ちる）。それ以外は `10^(db/20)` |
| `LinearToDb(linear)` | `linear <= 0` は `kMinDb`。それ以外は `20 log10(linear)` を `kMinDb` で下限クランプ |

## 4. テスト

[`AudioSelfTest.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSelfTest.cpp) の (9)(10)(14) が対応する。

| テスト | 固定している性質 |
|---|---|
| (9) ボイススティール | 優先度が低いものから、同値なら古いものから奪う |
| (10) dB ⇄ 線形 | 往復の一致、`kMinDb` 以下は厳密な 0 |
| (14) ミキサー | 0 dB = 等倍、-6 dB ≒ 0.5012、既定ミキサーが妥当、名前引きは大文字小文字無視、深さ、重複名・未知の親・第 2 ルート・循環・空名の拒否、ソロ（ソロ + 祖先 + 子孫が残り他は無音）、ミュートのみ、JSON 往復、プリセット名の往復と未知名 → Default |

## 5. 関連

- [AudioSystem](AudioSystem.md)（`ApplyMixer`、`ApplyBusGains`）
- [Playback/README.md](README.md)
