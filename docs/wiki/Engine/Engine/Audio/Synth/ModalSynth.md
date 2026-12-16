# Audio/Synth/ModalSynth — Deep-Modal 衝突音の合成

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ModalSynth.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ModalSynth.cpp)、[`ModalAudio.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ModalAudio.cpp)、各 SelfTest |
| 層 | Engine（出力レーン） |
| 関連する仕様 | [ADR-020](../../../../../adr/ADR-020-deep-modal.md)（Deep-Modal 衝突音）、[engine_spec.md](../../../../../../engine_spec.md) §10.7 |
| 確認したコミット | `2863e97` |

## 1. 役割

剛体が当たった瞬間に、その物体の形と材質から固有の衝突音を作る。手順は 3 段。

1. `ModalAudio`: 接触（`SolidContact`）から「どの物体の、どの点を、どの力で打ったか」を取り出す。
2. `BuildModes`: 学習済みの特徴マップの 1 cell と力ベクトル、材質から、鳴らすモードの集合（周波数・振幅・減衰）を作る。
3. `ModalSynthRender`: モード集合を 2 次再帰共振器で足し合わせ、PCM にする。

手法は Deep-Modal（ACM MM 2020, Jin et al.）に基づく（ヘッダのコメント）。推論（特徴マップを作る側）は `src/Engine/Engine/Modal/` が持ち、ここは「特徴 + 力 + 材質 → PCM」の後処理と合成だけを扱う。`BuildModes` と `ModalSynthRender` は I/O もデバイスも `World` も触らない純関数で、乱数も使わない。

受け持たない。

- ボクセライザ、特徴マップ、`.dmnet` の読み込みと焼き込み → `src/Engine/Engine/Modal/`
- 衝突の検出と `SolidContact` の生成 → `src/Engine/Engine/Physics/`
- `PendingModalImpact` の取り出しと再生の駆動（クールダウン、プール、`NotReady` 時の波ショット）→ [AudioSourceSystem](../Playback/AudioSourceSystem.md)

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`ModalSynth.h`](../../../../../../src/Engine/Engine/Audio/Synth/ModalSynth.h) | `ModalModeSet`、`ModalPostParams`、`kModalTailAmp`、`kModalSampleRate`、`BuildModes` / `ModalClipSeconds` / `ModalSynthRender` の宣言 |
| [`ModalSynth.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ModalSynth.cpp) | デチューン、トランジェント、ソフトクリップ、`BuildModes`、再帰共振器 |
| [`ModalAudio.h`](../../../../../../src/Engine/Engine/Audio/Synth/ModalAudio.h) | `PendingModalImpact`、`ModalAudioStats`、`ModalShotResult`、`ModalOnCooldown`、公開関数の宣言 |
| [`ModalAudio.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ModalAudio.cpp) | `ResolveModalMesh`、`CollectModalImpacts`、`MakeModalShotPlay`、力積圧縮 |
| [`ModalSynthSelfTest.h`](../../../../../../src/Engine/Engine/Audio/Synth/ModalSynthSelfTest.h) | `RunModalSynthSelfTest` の宣言 |
| [`ModalSynthSelfTest.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ModalSynthSelfTest.cpp) | `BuildModes` と合成の回帰テスト |
| [`ModalAudioSelfTest.h`](../../../../../../src/Engine/Engine/Audio/Synth/ModalAudioSelfTest.h) | `RunModalAudioSelfTest` の宣言 |
| [`ModalAudioSelfTest.cpp`](../../../../../../src/Engine/Engine/Audio/Synth/ModalAudioSelfTest.cpp) | 接触の取り出し・メッシュ解決・クールダウンなどの回帰テスト |

## 3. 全体図

```mermaid
flowchart TD
    SC["SolidContact<br>今 Tick の接触"] --> CMI["CollectModalImpacts"]
    CMI -->|"k = C(J) * 法線(ローカル)"| PMI["PendingModalImpact"]
    PMI --> MSP["MakeModalShotPlay"]
    FM["ModalFeatureMap<br>特徴 cell"] --> MSP
    MAT["PhysMat<br>E, rho, alpha, beta"] --> MSP
    MSP --> BM["BuildModes<br>手順 1-7"]
    BM --> MS["ModalModeSet"]
    MS --> TR["トランジェント設定"]
    TR --> R["ModalSynthRender<br>2 次再帰共振器"]
    R --> CL["AudioClip<br>mono 44100 int16"]
    MSP --> SP["AudioSpatial<br>3D 定位"]
    CL --> PLAY["AudioSystem::Play"]
    SP --> PLAY
```

呼び出し元は `TickRunner`（Tick 側で `CollectModalImpacts` の結果をキューへ積む。`!ts.resim` のときだけ）と `AudioSourceSystem::Update`（Frame 側で取り出して再生する）。Inspector の面打ちプレビューも `MakeModalShotPlay` を共有する（ヘッダのコメント）。衝突の経路とプレビューで規則を分けないため。

## 4. 主要な型

| 型 | 内容 |
|---|---|
| `ModalModeSet` | `count`（最大 `kModalBands` = 32）、`freqHz[]`、`amp[]`、`decay[]`（指数減衰率 [1/s]）、トランジェント設定（`transientAmp` / `transientDecay` / `transientCutoffHz` / `transientSeed`） |
| `ModalPostParams` | 材質とサイズ。`young`（0 = 参照材質）、`density`、`sizeL`、`alpha`、`beta`、`maskThreshold`（0 以下はヘッダ既定）、`gain`、`detuneSeed`（0 = デチューンなし） |
| `PendingModalImpact` | 発音元 Entity、解決済みメッシュ ID、接触点（ワールドとローカル）、力ベクトル `k[3]`（ローカル軸・圧縮済み・符号付き）、圧縮前の `excessImpulse`、`tick`、`key` |
| `ModalShotResult` | `Played` / `NotReady` / `NoModel` / `Cooldown` / `BelowMin` / `PoolFull` / `PlayFailed` |
| `ModalAudioStats` | 検査・再生・各スキップ理由の累積件数、焼き込み回数と時間。末尾追加のみ（終了時の summary 表と 1 対 1） |
| `ModalShotInfo` | `[modal]` ログ専用。cell 座標、モード数、最低・最高周波数、ピーク dBFS、長さ |

`MakeModalShotPlay` の戻り値に `NotReady` は現れない。呼び出し側が `Request()` / `BakeSync()` の結果で先に弾く。`NotReady` のときは波ショットがそのまま鳴る（段階移行）。

## 5. 主要な関数

| 関数 | 入力 → 出力 |
|---|---|
| `ModalImpulseCurve(J)` | 余剰力積 → 圧縮後の力積。`J <= 0` は 0 |
| `ResolveModalMesh(world, e, comp)` | 発音元 → `ModalMeshRef`（焼く形の ID と構成）。規則は §6.5 |
| `ModalWorldScaleOfLongestAxis(frame, worldMatrix)` | ボクセルフレームの最長軸に対応するワールドスケール（行ベクトル長で近似） |
| `CollectModalImpacts(world, contacts, dt, tick, out)` | 接触列 → `PendingModalImpact` 列。`contacts` は key 昇順で、`out` もその順 |
| `MakeModalShotPlay(...)` | 1 件の衝撃 → PCM と `AudioSpatial`。cell 選択 → `BuildModes` → `ModalSynthRender` |
| `BuildModes(feature, k, hdr, post, out)` | 特徴 cell + 力 + 材質 → `ModalModeSet`（§6.2） |
| `ModalClipSeconds(modes)` | モード集合 → 必要な長さ [s]（§6.3） |
| `ModalSynthRender(modes, out)` | モード集合 → `AudioClip`（§6.4） |
| `ModalOnCooldown(everShot, last, cooldownTicks, tick)` | `tick - last < cooldownTicks`。一度も鳴っていないか `cooldownTicks <= 0` なら false |

## 6. アルゴリズム解説

### 6.1 力積の圧縮

衝突の強さは、載っているだけの接触を除いた余剰力積 `J = impulse - RestingImpulse` で表す。`RestingImpulse` は `acoustic::RestingImpulse` で、[Acoustic](../../Acoustic/README.md) の `AcousticField::DrainImpacts` と同じ 1 本を共有する。

```text
excess = impulse - RestingImpulse
excess <= kImpactMinImpulse (0.35) なら捨てる (擦り)
C(J)   = kImpactRefImpulse * (J / kImpactRefImpulse)^p      p = kModalImpulseExponent = 0.5
```

`kImpactRefImpulse = 6` は `AcousticGrid.h` の定数を流用する。`J = 基準` では `C(J) = J` になるため、`p` を変えても振幅の較正（`ampScale`）は動かない（ヘッダのコメント、ADR-020 決定 10）。`p` は「デモが歪まない値」ではなく、現実的な力積域（0.35〜100 N・s）の音量差で選ぶ、とある。

力ベクトルは `k = C(J) * nLocal`。法線を発音元のローカル空間へ逆行列で戻し、単位長へ正規化する。長さがほぼ 0 なら +Y を使う。符号は、`ea` が発音元のとき `n`、`eb` が発音元のとき `-n`。

### 6.2 `BuildModes`（手順 1〜7）

特徴マップの 1 cell は 192 チャンネル。3 つの力軸 j（x, y, z）× 32 帯域 i に対して、マスク用 32 本と振幅用 32 本を持つ（`MaskCh(j,i) = j*64+i`、`AmpCh(j,i) = j*64+32+i`）。帯域は Mel 間隔で 100〜10000 Hz。

| 手順 | 処理 |
|---|---|
| 3 | マスク閾値 `t`（`post.maskThreshold` が正ならそれ、無ければ `hdr.maskThreshold`）を `[1e-6, 1-1e-6]` に寄せ、`logit = ln(t / (1 - t))`。軸 j・帯域 i で `maskLogit <= logit` なら、その軸の寄与を捨てる |
| 2 | 振幅の逆正規化 `lnA = logAmpMin + v * (logAmpMax - logAmpMin)` |
| 4 | 3 軸を `\|k_j\|` で加重和 `a = Σ_j \|k_j\| * exp(lnA_j)`。末尾で `a *= ampScale * gain`。`a <= 0`（`k = 0` や全軸マスク落ち）はスキップ |
| 5 | 帯域中心 `fc`（`detuneSeed != 0` なら `BandDetuneFactor` を掛ける）を参照材質の非減衰角周波数とみなす。`w = 2π fc`、`cRef = 0.5 (refAlpha + refBeta w²)`、`λ = w² + cRef²` |
| 6 | 材質・サイズのスケール則（Deep-Modal の式 12）。`λ *= lambdaScale`、`a *= ampSizeScale` |
| 7 | 目標材質の減衰 `c = 0.5 (α + β λ)`、周波数 `f = sqrt(λ - c²) / 2π`。捨てる条件は下表 |

手順 6 の係数。

```text
σ1 = young / refYoung      (young <= 0 なら 1)
σ2 = density / refDensity
σ3 = sizeL / refSizeL
lambdaScale  = σ1 / (σ2 * σ3²)
ampSizeScale = σ2^-0.5 * σ3^-1.5
```

手順 7 で捨てる条件（`continue`）。

| 条件 | 理由 |
|---|---|
| `!(λ - c² > 0)` | 過減衰（共鳴が起きない）。NaN もここで落ちる。否定形で書いてあるのはそのため（M93c） |
| `f >= 0.45 * 44100` | ナイキスト付近は折り返す |
| `a <= kModalTailAmp`（1/32768） | 聞こえない |

デチューンは、メッシュ固有のシードと帯域番号から `splitmix` 系のハッシュで ±3.5% の係数を作る。帯域中心を Mel 格子のまま使うと人工的な和音になりやすいため。手順 6 の前に掛けるので、E / ρ / L の比率は厳密に保たれる。シードが 0 ならデチューンなし（スケール則の厳密検証用）。

`MakeModalShotPlay` が `post` を作る規則。

- `young` / `density` / `alpha` / `beta` は `PhysMat` の `youngsModulus` / `density` / `rayleighAlpha` / `rayleighBeta`。`mat == nullptr` なら `young = 0`（σ1 = 1）、他はヘッダの参照値。
- `sizeL = frame.longestEdge * worldScaleOfLongestAxis * sizeScale`。`sizeScale <= 0` は 1 扱い。
- `detuneSeed` はメッシュ ID。0 なら固定の既定値。
- 力の和に `\|k_j\|` を使うのは ADR-020 決定 4 に基づく（符号付きの合成ではなく絶対値の和）。

### 6.3 クリップ長

```text
T = clamp( max_i  ln(a_i / kModalTailAmp) / c_i ,  0.05 s,  2.0 s )
```

各モードの振幅が 1 LSB を下回るまでの時間の最大値。`c <= 0`（減衰しない）のモードは長さの決定に入れない（下限へ落ちるだけ）。上限 2 秒で、極端に長いクリップを防ぐ。

### 6.4 `ModalSynthRender`

固定で mono、44100 Hz、int16。内部は `double`。

各モードは `y[n] = amp * r^n * sin(θ n)` を漸化式で進める。

```cpp
const double theta = kTwoPi * freq / rate;
const double r = std::exp(-decay / static_cast<double>(rate));
const double coeff = 2.0 * r * std::cos(theta);
double yPrev1 = amp * r * std::sin(theta);   // y[1] だけ sin を直接評価
...
const double y = coeff * yPrev1 - rSq * yPrev2;
mix[n] += y * AttackGain(n, attackSamples);
```

- 漸化式は `y[n] = 2 r cosθ y[n-1] - r² y[n-2]`。1 サンプルあたり乗算 2 回と減算 1 回。
- 1 ms の線形アタック（`AttackGain`）は出力側のゲインでかける。漸化式そのものに窓をかけると位相が壊れるため。
- `freq <= 0` か `freq >= rate/2`、`amp <= 0` のモードは飛ばす（`BuildModes` を通さない直接構築にも備える）。
- 全モードを足した後、`AddTransientBurst` で打撃の芯を足す。2 極 LPF（12 dB/oct）付きの減衰ノイズで、0.2 ms のアタックを持つ。カットオフは 200 Hz〜`rate * 0.45` にクランプし、シードが 0 なら固定の既定シードを使う。純粋な減衰サインだけだと電子音・ベル的になるため（コメント）。
- 最後に `SoftClip` を通す。`|x| <= 0.8` は無加工。それを超えた分を `0.8 + 0.2 * tanh((|x| - 0.8) / 0.2)` で飽和させる。`0.8` で連続。その後 `[-1, 1]` にクランプし、四捨五入で int16 化する。

正規化は行わない。音量は絶対値で決まる（ADR-020 決定 5）。ソフトクリップはその安全弁。

トランジェントの設定は `MakeModalShotPlay` が行う。

```text
modeRms          = sqrt(Σ amp_i²)
hardness         = clamp(0.5 + 0.25 * log10(max(stiffRatio, 1e-4)), 0, 1)
transientAmp     = min(modeRms * 0.45, 0.85)
transientCutoff  = 1400 + hardness * 5600   [Hz]
transientDecay   = 140  + hardness * 140    [1/s]
transientSeed    = hash(メッシュ ID, 接触 key, tick, cell)
```

硬い材質ほどカットオフが高く、減衰が速い。シードに tick を混ぜるので、同じ位置を打っても tick が違えば微妙に違う音になる。同じ入力（同じ tick・key）なら同じ PCM。

### 6.5 `ResolveModalMesh`（焼く形の決め方）

ADR-020 決定 13 の規則を 1 箇所に集約している。`CollectModalImpacts`、再生の駆動、`ResolveWaveShotSound`、Inspector プレビューが共有する（2 本目を書かない）。

1. `ModalSound.mesh` が非空なら、そのメッシュ単体。
2. 子孫に `MeshRenderer` が無ければ、自分の `MeshRenderer.mesh` 単体。
3. 子孫に `MeshRenderer` があれば、自分と子孫のメッシュを発音元ローカル空間へ変換して合成する。ID はパーツ列のハッシュ。

合成のときの決まり。

- `ModalSound` / `Rigidbody` を持つ子孫、`ActiveComponent.enabled == 0` の子孫は、部分木ごと除く。
- パーツは (メッシュ ID, 行列のビット列) でソートする。走査順に依存させないため。
- ハッシュは `HashStr("modal-composite")` から始める。
- 相対行列は `WorldMatrix` の逆行列ではなく `LocalTransform` の連鎖から組む。丸めの揺れで合成 ID が毎フレーム変わると、焼き直しが暴れるため。
- スキン付きメッシュはバインド姿勢のまま入る。

### 6.6 `CollectModalImpacts` の取り出し規則

- 接触のキーは `(idxA << 32) | idxB`。両 Entity が引けなければ飛ばす（1 tick 古い接触なので、消えた Entity が混じりうる）。
- A 側・B 側をそれぞれ独立に判定する。`ModalSoundComponent` を持つ側だけが発音元になる。両側が持てば両方積む（小 index 側が先）。
- 擦り判定（`excess <= 0.35`）の後でメッシュを解決する（載っているだけの接触は毎 tick 来るため、重い解決を先にしない）。
- メッシュが空、または `WorldMatrixComponent` が無ければ飛ばす。

## 7. 前提と落とし穴

- Tick と Frame: `CollectModalImpacts` の結果は Tick 側（`!resim` のとき）でキューに積まれ、Frame 側で取り出されて鳴る。シミュレーション状態には何も書かない出力レーン。リシミュレーション中に積まない。
- クールダウンは Tick 数で数える（`ModalOnCooldown`）。実時間ではない。
- 衝撃のキューは上限（`kMaxPendingModalImpacts`）を超えると捨てる。統計の `dropped` に数える。
- `BuildModes` の内部では `sinf` などを使わないが、`ModalSynthRender` は `std::sin` / `std::exp` / `std::tanh` を使う。ビット単位の再現は同一ビルド・同一環境での話。
- `k` は圧縮済みの値で、そのまま振幅に効く。`ampScale` の較正はこの前提に立つ。`p` を変えるなら ADR-020 決定 10 を先に読むこと。
- 参照材質の寸法 `refSizeL` は 0.3 から 0.6 へ変更された（ADR-020 決定 7）。`.dmnet` のヘッダが正本で、コードは `hdr.refSizeL` を読むだけ。
- 波ショットは、モーダルの焼き込みが済んだ後だけ消す（ADR-020 決定 6）。未焼きの間は波がそのまま鳴る。
- ADR-020 決定 1: 衝突ごとに合成し、ストリーミングレーンには載せない。

## 8. テスト

### 8.1 `ModalSynthSelfTest`（スイート名 `modalsynth`、Fast 層）

見出しで確認した範囲。

| 番号 | 内容 |
|---|---|
| (1) | 単一モードの周波数・減衰 |
| (2) | 振幅 2 倍で PCM が 2 倍 |
| (3) | クリップ長の上下限 |
| (4) | `MelBandCenters` が倍精度の計算と一致 |
| (5) | スケール則（E / ρ / L を変えたときの周波数・振幅。許容 1e-4） |
| (6) | マスク閾値 |
| (7) | `k = 0` で 0 モード |
| (8) | 過減衰・ナイキスト超えの拒否 |
| (9) | デチューン（決定論的、比率の保存） |
| (10) | トランジェント |

### 8.2 `ModalAudioSelfTest`（スイート名 `modalaudio`、Fast 層）

| 番号 | 内容 |
|---|---|
| (1)〜(2) | 衝突の取り出し、両側が `ModalSound` のとき両方積む |
| (3) | `RestingImpulse` とビット単位で一致する判定 |
| (4) | 65 件目が捨てられる（キュー上限） |
| (5) | 合成メッシュの対応と `BelowMin` |
| (6) | クールダウン |
| (7) | `ResolveWaveShotSound` の消音（焼き込み後のみ） |
| (8) | suspend でキューが空になる |
| (9) | `ModalImpulseCurve`（`ImpulseCurve`） |

どちらも、番号は本体のコメント見出しを読んだ範囲。各 `check` の中身は行単位では確認していない（未確認）。実行は `MYE_SELFTEST_ONLY=modalsynth,modalaudio` を付けて `Editor.exe --selftest`。

## 9. 関連

- [Synth/README.md](README.md)
- [ImpactSynth](ImpactSynth.md)
- [Playback/AudioSourceSystem.md](../Playback/AudioSourceSystem.md)
- [Spatial/AcousticAudio.md](../Spatial/AcousticAudio.md)
- [Acoustic/README.md](../../Acoustic/README.md)
- [ADR-020](../../../../../adr/ADR-020-deep-modal.md)
