# Audio/Synth/ImpactSynth — 衝撃音の合成と `.impact.json`

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ImpactSynth.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSynth.cpp)、[`ImpactSoundAsset.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSoundAsset.cpp)、[`ImpactSynthSelfTest.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSynthSelfTest.cpp) |
| 層 | Engine（出力レーン） |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) §10.7 |
| 確認したコミット | `2863e97` |

## 1. 役割

足音・物体衝突・ガラス破壊の音を、録音なしで作る。`ImpactSynthRender` は純関数で、`ImpactSynthParams`（種別・材質・強さ・サイズ・seed など）から 16 bit モノラル PCM を返す。同じ入力ならビット単位で同じ結果になる。

`ImpactSoundAsset` は `.impact.json` を読み、`variations` 本のクリップをまとめて生成して `AudioSystem` と `SoundLibrary` に登録する。衝突のたびに合成はしない。起動時かアセット読込時に 1 回だけ作る。

受け持たない。

- 衝突ごとに合成する Deep-Modal → [ModalSynth](ModalSynth.md)
- 基本波形 + ADSR → [README](README.md)
- 再生・定位 → [Playback](../Playback/README.md)

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`ImpactSynth.h`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSynth.h) | `ImpactSoundKind`、`AcousticMaterial`、`ImpactSynthParams`、`ImpactMaterialPreset`、公開関数の宣言 |
| [`ImpactSynth.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSynth.cpp) | 材質プリセット、補助関数、`ImpactSynthRender` |
| [`ImpactSoundAsset.h`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSoundAsset.h) | `ImpactSoundDesc`、読み込み・登録関数の宣言 |
| [`ImpactSoundAsset.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSoundAsset.cpp) | `.impact.json` の解析、クリップ生成、登録 |
| [`ImpactSynthSelfTest.h`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSynthSelfTest.h) | `RunImpactSynthSelfTest` の宣言 |
| [`ImpactSynthSelfTest.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ImpactSynthSelfTest.cpp) | 回帰テスト（§8） |

## 3. 全体図

```mermaid
flowchart TD
    J[".impact.json"] --> P["ParseImpactSound"]
    P --> D["ImpactSoundDesc"]
    D --> R["RegisterImpactSound"]
    R -->|"variation i: seed + i"| S["ImpactSynthRender"]
    S --> T["1 Transient"]
    S --> B["1b Body"]
    S --> M["2 Resonator Bank"]
    S --> G["3 Shard Events<br>GlassBreak のみ"]
    T --> N["4 ピーク正規化 0.89"]
    B --> N
    M --> N
    G --> N
    N --> F["5 終端フェード"]
    F --> Q["6-7 int16 化"]
    Q --> C["AudioClip<br>synth://name#i"]
    C -->|"RegisterClip"| A["AudioSystem"]
    R -->|"SoundAsset.variations"| L["SoundLibrary<br>synth://name"]
```

ホットリロード（`ReloadHub`）とデモ（`DemoContent`）が `LoadImpactSoundFile` を呼ぶ。

## 4. 主要な型

| 型 | 内容 |
|---|---|
| `ImpactSoundKind` | `Footstep`(0) / `Impact`(1) / `GlassBreak`(2) |
| `AcousticMaterial` | Wood / Metal / Concrete / Glass / Plastic / Grass / Gravel（0..6、`kAcousticMaterialCount = 7`） |
| `ImpactSynthParams` | `kind`、`materialA`（主体）、`materialB`（相手。足音では地面）、`strength`、`size`、`brightness`、`durationSec`、`sampleRate`、`seed` |
| `ImpactMaterialPreset` | 材質ごとの 8 値（§6.1） |
| `ImpactSoundDesc` | `name`、`synth`、`variations`（1..16）、`sound`（再生側の `SoundAsset`） |

`AcousticMaterial` は名前が `Acoustic` で始まるが、`Acoustic/` フォルダの音響伝播とは別物。ここでは合成用の材質識別子である。

## 5. 主要な関数

| 関数 | 入力 → 出力 |
|---|---|
| `ImpactSynthRender(params, out)` | パラメータ → `AudioClip`（mono / int16）。`frames == 0` なら空クリップ |
| `MaterialPreset(m)` | 材質 → プリセット。範囲外の値は Wood を返す |
| `ImpactSoundKindName` / `AcousticMaterialName` | 列挙値 → 名前。範囲外は Impact / Wood |
| `ParseImpactSoundKind` / `ParseAcousticMaterial` | 名前 → 列挙値。名前は大文字小文字を区別する（完全一致） |
| `ParseImpactSound(j, out)` | JSON → `ImpactSoundDesc`。`impactSound` キーが必須 |
| `ImpactClipName(name, i)` | `synth://<name>#<i>` |
| `ImpactClipId(name, i)` | 上の名前の `HashStr` → `AssetID` |
| `RegisterImpactSound(audio, sounds, desc)` | クリップを `variations` 本生成して登録し、`SoundAsset` を `synth://<name>` で登録する |
| `LoadImpactSoundFile(audio, sounds, path)` | ファイル → 解析 → 登録。名前はファイル名の stem から `.impact` を除いたもの |

`RegisterImpactSound` と `LoadImpactSoundFile` の戻り値は `uint64_t`。呼び出し側（`DemoContent`、`ReloadHub`）は `== 0` を失敗として扱っている。

## 6. アルゴリズム解説

### 6.1 材質プリセット

`kPresets` の値（`ImpactSynth.cpp`）。

| 材質 | baseFrequency [Hz] | resonanceDecay [1/s] | resonanceAmount | noiseAmount | brightness | shardAmount | transientDecay [1/s] | bodyAmount |
|---|---|---|---|---|---|---|---|---|
| Wood | 260 | 24 | 0.80 | 0.60 | 0.25 | 0.10 | 120 | 0.60 |
| Metal | 650 | 6 | 1.00 | 0.15 | 0.75 | 0.20 | 220 | 0.30 |
| Concrete | 170 | 40 | 0.35 | 0.90 | 0.35 | 0.00 | 180 | 0.55 |
| Glass | 1200 | 45 | 1.00 | 0.55 | 0.90 | 1.00 | 200 | 0.15 |
| Plastic | 220 | 45 | 0.60 | 0.50 | 0.20 | 0.00 | 150 | 0.50 |
| Grass | 130 | 60 | 0.10 | 1.00 | 0.10 | 0.00 | 55 | 0.70 |
| Gravel | 420 | 50 | 0.30 | 0.90 | 0.50 | 0.00 | 320 | 0.40 |

コメントによると、値の由来は `docs/history/audio-acoustic-ui-script.md` にある（このページでは中身を未確認）。

### 6.2 パラメータの前処理

```text
primary   = footstep ? materialB : materialA
corr      = footstep ? 補正なし : CorrectionFor(materialB)
size      = clamp(size, 0.25, 4)
strength  = clamp(strength, 0.05, 4)
amp       = sqrt(strength)                      // 強さの非線形
brightScale = clamp(brightness, 0.25, 2)
brightness  = clamp(pre.brightness * brightScale + corr.brightnessAdd
                    + 0.15 * (strength - 1), 0, 1.3)
```

相手材質による補正（`CorrectionFor`）は 4 つだけ。

| 相手 | 効果 |
|---|---|
| Concrete | `transientMul = 1.3` |
| Metal | `brightnessAdd = +0.2` |
| Wood | `highFreqMul = 0.7`（高次モードを削る） |
| Grass | `transientMul = 0.6` |

上限 1.3 は、倍率 2 を掛けた Glass が動く範囲を確保するため（コメント）。

乱数は `Pcg32` を `params.seed` だけでシードする。`kind` は混ぜない。種別が違っても seed が同じなら乱数列の先頭は同じ。

### 6.3 合成の段階

全段階を 1 本の `float` バッファ `mix` に加算する。

**1. Transient。** `AddNoiseBurst` は白色ノイズを 1 極 LPF 2 段（12 dB/oct）に通し、`exp(-decay * t)` を掛ける。

- 係数は `alpha = 1 - exp(-2π fc / fs)`。
- カットオフは `TransientCutoffHz = 400 * 25^clamp(brightness, 0, 1.3)`。brightness 0 で 400 Hz、1 で 10 kHz。上限は `rate * 0.45`。
- 振幅は `noiseAmount * (0.6 + 0.4 * strength) * transientMul`。
- 包絡が 1e-4 を下回ったら打ち切る。

種別ごとの違い。

| 種別 | transient |
|---|---|
| Footstep（Gravel 以外） | 1 本。減衰は `transientDecay * 0.8`。Grass は暗い尾（振幅 0.5 倍、減衰 0.35 倍、brightness 0.5 倍）を 5 ms 後に追加 |
| Footstep（Gravel） | 3〜6 個のクリックを 0〜40 ms にランダム配置。振幅は 0.5〜1.0 倍 |
| Impact | 1 本 |
| GlassBreak | Crack。振幅 1.2 倍、減衰 150、brightness + 0.2（上限 1.3） |

**1b. Body。** 低域の「ドン」。減衰正弦を 2 本足す。

- 周波数は `clamp(rand(70, 110) / sqrt(size), 40, 160)`。もう 1 本は 2.1 倍。
- `bodyAmt = bodyAmount * (footstep ? 1 : 0.8)`（GlassBreak はさらに 0.5 倍）。基本側の振幅は `bodyAmt * amp * 0.9`、2.1 倍側は `bodyAmt * amp * 0.25`。
- 減衰は足音 32、他 24。2.1 倍側は 1.6 倍。
- 純正弦だと「ブー」になるため 2.1 倍成分を足す（コメント）。

**2. Resonator Bank。** `AddDampedSine` で最大 6 モードを足す。

```cpp
const float f0 = (pre.baseFrequency / size) * (1.0f + rng.Range(-0.03f, 0.03f));
const float hf = Clamp((0.35f + 0.45f * brightness) * corr.highFreqMul, 0.1f, 0.85f);
for (int m = 0; m < modes; ++m) {
    const float f = f0 * kModeRatios[m] * (1.0f + rng.Range(-0.01f, 0.01f));
    const float a = resAmp * std::pow(hf, static_cast<float>(m));
    const float d = pre.resonanceDecay * decayMul * (1.0f + 0.18f * static_cast<float>(m));
    ...
}
```

- モード比は `kModeRatios = {1.00, 1.37, 1.91, 2.63, 3.42, 4.71}`。
- `resAmp = resonanceAmount * amp * 0.6`。
- 足音のモード数は 3（Grass は 1）。GlassBreak は `decayMul = 2`、`resAmp` を 0.7 倍にする。
- `AddDampedSine` は 1 ms のアタックを持つ。`freq >= rate * 0.45` は捨てる（折り返し防止）。

**3. Shard Events（GlassBreak のみ）。** 破片の短い純音を多数足す。

| 値 | 式 |
|---|---|
| 個数 | `clamp(int(36 * shardAmount(materialA) * clamp(strength, 0.5, 2) + 0.5), 0, 72)` |
| 開始 | `0.004 + 0.22 * r²`（r は 0..1 の一様乱数。crack 側へ寄る） |
| 周波数 | `rand(2000, 10000) * brightScale` |
| 振幅 | `rand(0.03, 0.12) * amp` |
| 減衰 | `rand(60, 250)` |

最後に飛散ノイズ（10 ms 開始、減衰 12、振幅 `noiseAmount * 0.25 * amp * shardAmount`）を足す。コメントによると、「遅い減衰 + 一様な開始」に戻すと crack より後ろが大きくなる。`ImpactSynthSelfTest` がこれを固定している。

**4〜7. 仕上げ。**

1. ピークを求め、`gain = 0.89 / peak`（約 -1 dBFS）。ピークがほぼ 0 なら gain は 0。
2. 終端フェード長は `max(rate * 0.005, frames / 12)`。末尾に向かって線形に 0 へ。
3. `[-1, 1]` にクランプしてから `* 32767`、四捨五入（ゼロから遠い側）で `int16`。SynthCore と同じ丸め。ソフトクリップはない（正規化済みのため）。

材質ごとの音量差は、波形ではなく `SoundAsset.volume` で付ける（コメント）。ここでは全材質が同じピークに揃う。

### 6.4 `.impact.json` と登録

`ParseImpactSound` が読むキー（`ImpactSoundAsset.cpp`）。

| キー | 内容 |
|---|---|
| `impactSound` | 必須。存在だけを見る（値は使わない。テストは `1`） |
| `name` | 文字列。ただし `LoadImpactSoundFile` が後でファイル名で上書きする |
| `kind` / `materialA` / `materialB` | 文字列。未知の名前なら警告して失敗 |
| `strength` / `size` / `brightness` | 数値。無ければ `ImpactSynthParams` の既定値 |
| `durationSec` | 数値。0.02〜5 にクランプ |
| `sampleRate` / `seed` | 符号なし整数 |
| `variations` | 整数。1〜16 にクランプ |
| `sound` | オブジェクト。`SoundLibrary::FromJson` が `.sound.json` と同じ規則で読む |

`sound` を読んだ後で `loop` と `stream` を false にし、`variations` を空にする。一発再生の資産なので BGM レーンへ迷い込ませないため（コメント）。

名前の決め方: `LoadImpactSoundFile` はファイル名の stem（`glass_break.impact.json` なら `glass_break`）を正本にする。JSON の `name` は使われない。`RegisterImpactSound` は名前が空なら 0 を返す。

`RegisterImpactSound` の流れ。

1. `i = 0 .. variations-1` について、`seed + i` で `ImpactSynthRender` を呼ぶ。
2. クリップ名 `synth://<name>#<i>`、ID は `HashStr(名前)`（`ImpactClipId`）。`AudioSystem::RegisterClip` で登録する。空クリップや登録失敗の変異は飛ばす。
3. 1 本も作れなければ 0 を返す。作れたら `SoundAsset.variations`（重み 1）に ID を並べ、仮想パス `synth://<name>` で `SoundLibrary::Register` する。戻り値はそのハッシュ。

再生側のバリエーション選択は [SoundAsset](../Playback/SoundAsset.md) の `PickVariationIndex` が行う。

## 7. 前提と落とし穴

- 決定性: 乱数は `Pcg32` のみ。`sin` / `exp` / `pow` は標準ライブラリを使うため、**同じビルド・同じ環境内**での再現性は保証されるが、コンパイラや CRT が違えば最下位ビットが変わりうる（ここは出力レーンで、シミュレーション状態には入らない）。
- `seed` の `kind` 非混合: 同じ seed で種別だけ変えると、乱数列の消費順が違うだけで序盤は同じ値を引く。
- 終端フェードのコメントは「8%」だが、コードは `max(5 ms, frames / 12)`（約 8.3%）。意図は同じで、実装を正とする。
- `AcousticMaterial` は `Acoustic/` の音響伝播（[Acoustic](../../Acoustic/README.md)）とは無関係。
- 変更するときは、`kPresets` の順序を `AcousticMaterial` の列挙値と合わせる（添字で引くため）。

## 8. テスト

`RunImpactSynthSelfTest`（スイート名 `impactsynth`、Fast 層）。見出しで確認した範囲。

| 番号 | 内容 |
|---|---|
| (1) | 同じ入力で同じ PCM、seed が違えば違う PCM、長さ 0 は空クリップ（落ちない） |
| (2) | 全種別 × 全材質で長さが `durationSec * sampleRate`、ピークが -6 dBFS 以上でクリップしない |
| (3)〜(5) | GlassBreak の尾が Impact より長い、Impact・足音の尾が減衰する、brightness の単調性、Concrete 足音の低域成分（200 Hz 未満が RMS の 15% 超） |
| (6) | 種別・材質の名前が往復し、未知の名前（`Marble`）は拒否される |
| (7) | `.impact.json` の解析（名前・種別・`sound` の音量、既定値、`impactSound` 欠落と未知の kind は失敗） |
| (8) | クリップ ID が `HashStr("synth://...")` と一致、登録で `variations` 本だけ登録される、名前キーで引ける、再登録で上書きされる、全プリセットの WAV ダンプ |

番号と内容の対応は `check` の文言から読み取った範囲で、見出しの番号とずれる箇所がありうる。
テスト本体の行単位の確認はしていない。実行は `MYE_SELFTEST_ONLY=impactsynth` を付けて `Editor.exe --selftest`。

## 9. 関連

- [Synth/README.md](README.md)
- [ModalSynth](ModalSynth.md)
- [Playback/SoundAsset.md](../Playback/SoundAsset.md)
- [Playback/AudioSystem.md](../Playback/AudioSystem.md)
- [Audio/README.md](../README.md)
