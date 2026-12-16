# AcousticAudio — リスナー場・遮蔽と回折の整形・部屋の残響・波の一発再生

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AcousticAudio.h`](../../../../../../src/Engine/Engine/Audio/Spatial/AcousticAudio.h) / [`AcousticAudio.cpp`](../../../../../../src/Engine/Engine/Audio/Spatial/AcousticAudio.cpp)、[`AcousticAudioSelfTest.cpp`](../../../../../../src/Engine/Engine/Audio/Spatial/AcousticAudioSelfTest.cpp) |
| 層 | Engine（出力レーン） |
| 関連する仕様 | [ADR-017](../../../../../adr/ADR-017-acoustic-audio.md)（M68a〜M68c） |
| 上位ページ | [Spatial/README.md](README.md) |
| 確認したコミット | `2863e97` |

音響の場（[Acoustic](../../Acoustic/README.md) の `AcousticField`）を実際の音へ出す。ここは全部「出力レーン」で、sim 状態を持たず、`World` へ書き戻さず、`AcousticField` は読むだけ。

## 1. 役割

1. リスナーを原点にした距離場 `AcousticProbe` を焼く（`UpdateAcousticProbe`）。
2. 音源 1 つぶんの `AudioSpatial` を「遮蔽・回折」で整形する唯一の関数 `ShapeAcousticSpatial`。
3. 開放度から部屋の残響パラメータを作る（`RoomBlend`、`LerpReverbParams`）。
4. 波 1 本を一発再生の `PlayDesc` + `AudioSpatial` に変換する（`MakeWaveShotPlay`、`ResolveWaveShotSound`）。

include の向きは Engine/Audio → Engine/Acoustic の一方向。`AcousticField.h` からここを include しない。

## 2. 全体図

```mermaid
flowchart TD
    FIELD["AcousticField<br>占有 IsSolid / 静的署名"] --> PROBE["UpdateAcousticProbe<br>リスナー場を焼く"]
    PROBE --> P["AcousticProbe<br>dist / parentDir / openness"]
    P --> SHAPE["ShapeAcousticSpatial<br>Direct / Detour / Occluded / Bypass"]
    SRC["音源位置 + AudioSpatial"] --> SHAPE
    SHAPE -->|"position / lpfCoefficient<br>dopplerScale / reverbSend"| SP["AudioSpatial"]
    SHAPE -->|"gainOut"| VOL["PlayDesc.volume に乗算"]
    P -->|"openness"| RB["RoomBlend → LerpReverbParams"]
    RB --> REV["AudioSystem::SetReverbOverride"]
    WAVE["PendingWaveShot"] --> MAKE["MakeWaveShotPlay"]
    MAKE --> SHAPE
```

Dial 法（整数チャンファ距離を 26 近傍で広げる）は 3 本ある。波（`AcousticField`）、ナビ（`AcousticNav`）、そしてここのリスナー場。3 本とも同じ 26 近傍表、同じ重み、同じ「閉セルは訪れない / 中間セルは見ない」規則を使う。ADR-017 が「共通化せず 3 本目の写しにした」理由として挙げるのは、共通化すると波の内側（sim 状態を生む唯一の場所）を触ることになり、「replay 7 ペアが無風」の主張が弱まるため。代わりに、規則は `acoustic::kNeighbors` の 1 か所に置き、テスト T2 / T3 / T11 で「3 本目が同じ距離を出す」ことを固定している。

## 3. 主要な型

### 3.1 `AcousticPathClass`

値を動かさない（0..3 が summary の `classes D/T/O/B` の並びそのもの）。

| 値 | 名前 | 意味 |
|---|---|---|
| 0 | `Direct` | 直線とほぼ同じ長さで届く（遮蔽なし） |
| 1 | `Detour` | 回り込んで届く。仮想発音位置 + 回折 LPF |
| 2 | `Occluded` | 届かない（密閉・経路上限超え）。一律の減衰 |
| 3 | `Bypass` | 場がない / リスナーがグリッド外。何もしない |

### 3.2 `AcousticProbe`

| メンバー | 型 | 意味 |
|---|---|---|
| `waveField` | `AcousticField::WaveField` | 波の場の型をそのまま流用（箱 `x0..` / `sx..`、`dist`、`parentDir`、`buckets`） |
| `ox` / `oy` / `oz` | `int32_t` | 原点セル（リスナーの居るセル） |
| `maxRing` / `requestRing` | `int32_t` | 実際に使ったリングと要求値（再構築契機の比較用） |
| `valid` | `bool` | false = 場がない / リスナーがグリッド外 |
| `signature` | `uint64_t` | `AcousticField::StaticSignature()` の写し |
| `grid` | `AcousticGridDesc` | 焼いたときのグリッド（`SameGrid` で比較） |
| `openness` / `opennessProbeM` | `float` | 開放度 0..1 と、それを計算した `roomProbeM` |
| `budgetWarned` | `bool` | 予算警告は 1 回だけ |

`DistAt(cx, cy, cz)` と `ParentAt(...)` はグリッド座標で引く。箱の外と未到達は `kUnreached`（0xFFFF）/ `kNoParent`（0xFF）。

### 3.3 `AcousticShapeState`（voice 1 本の平滑化状態）

`valid`、`gain`、`lpf`、`position`。コンポーネントには持たせず、`AudioSourceSystem::SourceState::shape` に置く。`valid == false` なら次の整形で目標へスナップする。

### 3.4 `AcousticShapeInfo` と `AcousticAudioStats`

`AcousticShapeInfo` は 1 回の整形の観測値（`cls`、`dPath` [m]、`dLine` [m]、`dReal` [m]、`lpf`、`gain`）。`Occluded` / `Bypass` は `dPath = dLine = -1`。`dReal` は実座標間の直線で、量子化の影響を受けない参照値。

`AcousticAudioStats`（Profiler と終了時 summary が読む POD）: `ticks`、`rebuilds`、`boxCells`、`probeMsTotal` / `probeMsLast` [ms]、`shaped`、`classCount[4]`、`openness`、`active`、波の一発再生の内訳 `shots`、`shotsSkipped`、`shotsUnknownKey`、`shotsDropped`、`shotsPlayFailed`、`roomT`。`ProbeMsAvg()` は `probeMsTotal / rebuilds`。

### 3.5 `PendingWaveShot`

「この tick に生まれた波」を鳴らすための POD。tick 側で積み、フレーム側（`AudioSourceSystem::Update`）で流す。

| メンバー | 型 | 意味 |
|---|---|---|
| `ox` / `oy` / `oz` | `int32_t` | 原点セル |
| `tone` | `uint32_t` | 音色 0..3 |
| `amplitude` | `float` | 波の振幅 |
| `maxRing` | `uint32_t` | 到達リング上限 |
| `bornTick` | `uint64_t` | 生まれた tick |
| `source` | `EntityID` | 発音元 |
| `soundKey` | `uint64_t` | 積む側が決めた名前キーのハッシュ。0 = `AcousticAudio` の tone マップに従う |
| `mute` | `uint8_t` | 1 = 鳴らさない（発音元が `WaveSound` を空で持っている） |

### 3.6 `AcousticAudioComponent`（調整卓。`Components.h`）

`kComponentNoHash`（TypeId 50）。sim に影響しないので、実行中に Inspector で触れる。ADR-017 は、これらの値を「spec の計算に基づく初期値であって最終値ではない」とする。

| メンバー | 既定 | 意味 |
|---|---|---|
| `enabled` | true | |
| `probeMaxRing` | 96 | リスナー場のリング上限（96 セル = 48 m）。超えた音は Occluded に落ちて段差が出る |
| `bendFullM` | 8.0 m | 回り込みがこの長さで LPF が床に着く |
| `lpfFloor` | 0.25 | 回折 LPF の下限 |
| `occludedGain` / `occludedLpf` | 0.15 / 0.10 | 届かない音の音量と LPF |
| `smoothTicks` | 6 Tick | gain / lpf / 位置の半減期。0 = スナップ |
| `roomProbeM` | 6.0 m | 開放度を測る半径 |
| `openSmall` / `openLarge` | 0.30 / 0.8 | 開放度 → 補間パラメータの下端と上端 |
| `roomSmoothTicks` | 18 Tick | 残響の半減期 |
| `reverbSmall` / `reverbLarge` | 3 / 6 | 狭い側・広い側のプリセット index（SmallRoom / Hall） |
| `detourWet` | 0.25 | Detour / Occluded に足すリバーブ送り |
| `waveVolume` / `minWaveVolume` / `waveVolumeExp` | 1.0 / 0.10 / 1.0 | 波の振幅 → 音量の係数、足切り、聴感カーブの指数 |
| `waveReverbSend` | 0.35 | 波のリバーブ送り |
| `waveRolloff` | 0 | 0 = Logarithmic。逆二乗（2）は使わない（`EnergyAt` はエネルギー、volume は振幅なので無音になる） |
| `toneSound0..3` | 空 | tone 0..3 → `.sound.json` の名前または生クリップの stem。空 = 鳴らさない |

## 4. 主要な関数

### 4.1 `UpdateAcousticProbe(field, comp, listenerPos, io)`

戻り値 = 焼き直したか。呼び出し元は `AudioSourceSystem::Update`。

1. `!field.HasVolume()` なら `io.valid = false`（配列は捨てない。部屋の出入りで確保を往復させない）。
2. `WorldToCell` でリスナーのセルを求める。グリッド外なら `valid = false`（= Bypass）。
3. `want = clamp(comp.probeMaxRing, 1, 256)`。次がすべて一致するなら焼き直さない: probe が有効、原点セル、`requestRing`、`signature`（`StaticSignature()`）、`SameGrid`。このとき `roomProbeM` だけが変わっていれば、焼いた場から `openness` だけ引き直す（Inspector で `roomProbeM` を動かすとその場で残響に出る）。
4. セル予算に収める。`BoxCellsFor` が `kProbeCellBudget`（262144 = 64³）を超えるあいだ `ring /= 2`。縮んだら一度だけ警告する。効くのは 256³ 級のグリッドだけ。
5. `BuildProbeField` で焼く（§5.1）。`ox/oy/oz`、`maxRing`、`requestRing`、`signature`、`grid`、`valid = true`、`openness`、`opennessProbeM` を更新。

### 4.2 `ShapeAcousticSpatial(field, probe, comp, listenerPos, sourcePos, io, gainOut, smooth, dTicks, info)`

音源 1 つぶんの `AudioSpatial` を整形する唯一の関数。per-voice の毎フレーム更新と、波の一発再生（`MakeWaveShotPlay`）の両方がこれを呼ぶ。2 本目を書かない。

入力: `io`（入出力の `AudioSpatial`）、`smooth`（非 null なら平滑化。null = 一発再生）、`dTicks`（前回整形からの tick 差。最小 1）。出力: `io` の `position` / `lpfCoefficient`（全 class で書く）/ `dopplerScale`（Detour のみ 0）/ `reverbSend`、`gainOut`（`PlayDesc::volume` に掛ける倍率）、`info`。

```mermaid
flowchart TD
    A["probe.valid ?"] -->|"いいえ"| BY["Bypass<br>io に触れない<br>smooth をリセット"]
    A -->|"はい"| B["音源セル<br>グリッド外なら Bypass"]
    B --> C["壁の中なら 26 近傍で<br>最初の開セルへ寄せる<br>全部閉なら Occluded"]
    C --> D["dist = probe.DistAt"]
    D -->|"kUnreached"| OC["Occluded"]
    D -->|"到達"| E["dPath dLine detour を計算"]
    E --> F{"detour <= cellSize + 0.03 dLine"}
    F -->|"はい"| DI["Direct"]
    F -->|"いいえ"| G["parentDir を耳まで辿る<br>最後の 1 歩 = 到来方向"]
    G -->|"鎖が壊れた"| OC
    G -->|"成功"| DE["Detour"]
    DI --> T["目標値 → 平滑化 → io に反映"]
    DE --> T
    OC --> T
```

手順の要点（`.cpp` の番号に対応）:

- (2) 音源が壁の中（`field.IsSolid`）なら、`Emit` と同じ表順の 26 近傍で最初の開セルへ寄せる。すべて閉なら Occluded。
- (4) `dPath = ChamferToMeters(dist, cellSize)`。`dLine` はセル中心間の直線距離（実座標間だと量子化のせいで `dPath < dLine` が普通に起きる）。`detour = max(dPath - dLine, 0)`。`detour <= cellSize + 0.03 * dLine` なら Direct。自由空間の対角はチャンファが 2.9 % 長く出るので、セル 1 個ぶん + 3 % を Direct に含めている。
- (5) Detour のみ到来方向を求める。`parentDir` を原点セルまで辿る（最大 `maxRing * 2 + 8` ステップ）。鎖が壊れた（親なし・原点に着かない・ステップ超過）場合は Occluded に落とす。方向は最後の 1 歩の `OppositeNeighbor` を正規化したもの。数歩の平均にしないのは、角を曲がった直後の 1〜2 セルで平均ベクトルが壁の中を指しうるのと、`smoothTicks` の平滑化で跳びが補間済みなため（ADR-017）。
- (6) 目標値。

| class | `position` | LPF | gain | その他 |
|---|---|---|---|---|
| Direct | 実位置 | 1 | 1 | |
| Detour | `L + dir * dPath`（仮想発音位置） | `clamp(1 - detour / bendFullM, lpfFloor, 1)` | 1 | `dopplerScale = 0`（位置がセル単位で跳ぶので、そこから導いた速度はドップラーでなくチャープになる） |
| Occluded | 実位置 | `occludedLpf` | `occludedGain` | |

  Detour と Occluded は `reverbSend = min(1, reverbSend + detourWet)`（平滑化しない）。`bendFullM` は下限 1e-3、`lpfFloor` は `[0, 1]` へクランプ。
- (7) 平滑化。`smooth` が非 null で、`valid` かつ `smoothTicks > 0` なら
  $$ \alpha = 1 - 0.5^{\max(dTicks,1)/smoothTicks} $$
  として `gain`、`lpf`、`position` を目標へ `Lerp`。初回・スナップ指定は目標へ即座に合わせる。
- (8) 反映。`io.lpfCoefficient = lpf`（`applyLpf` 側で `Lerp(1, c, blend)` されるので二重に掛けない）、`gainOut = Lerp(1, gain, clamp(spatialBlend, 0, 1))`。

Bypass では `io` に 1 バイトも触らない。場がないシーンの音が `AcousticAudio` があっても 1 ビットも変わらない根拠はこれ（T15）。

### 4.3 `LerpReverbParams(a, b, t)` と `RoomBlend`

`LerpReverbParams` は I3DL2 の 13 パラメータを線形補間する。`u = clamp(t, 0, 1)`、浮動小数は `(1 - u) * x + u * y`。`a + (b - a) * t` の形にしないのは、`t = 1` で 1 ulp ずれて端点が一致しないことがあるため（厳密な 0 / 1 の係数なら端点が厳密に一致する）。整数（mB 単位の `Room`、`RoomHF`、`Reflections`、`Reverb`）は float で混ぜてから `lround` で四捨五入する（切り捨てだと単調性のテストが不定になる）。

`RoomBlend(openness, openSmall, openLarge)` は smoothstep。

$$ u = \mathrm{clamp}\left(\frac{openness - openSmall}{openLarge - openSmall},\ 0,\ 1\right),\qquad t = u^2 (3 - 2u) $$

端点で微分 0。`openLarge <= openSmall`（Inspector でスライダを交差させると起きる）は段関数に落とす（`openness >= openLarge ? 1 : 0`）。

### 4.4 `ResolveWaveShotSound(world, source, materialHint, shot)`

波 1 本の「鳴らす音」を決めて `shot.soundKey` / `shot.mute` に書く。規則はこの 1 本だけ。呼ぶのは `TickRunner.cpp` の `!resim` ブロック（`PushWaveShot` の直前）。`World` は読むだけ。

1. 発音元が生きていて `ModalSoundComponent` を持ち、`muteWave` が真で、`ResolveModalMesh` が返したメッシュが `modalsound::IsReady` なら `mute = 1` で終了（モーダル側が代わりに鳴らす。焼けるまでは次の規則が鳴る）。
2. 発音元が生きていて `WaveSoundComponent` を持てば、その名前（空なら `mute = 1`、非空なら `soundKey = HashStr(名前)`）。`IsAlive` を先に見る（drain は tick の後なので、主体が既に破棄されうる）。
3. `materialHint`（床材の `PhysMat` のハッシュ）で `physmat::Resolve` し、`acousticSound` が非空なら `soundKey = HashStr(acousticSound)`。
4. どれでもなければ `soundKey = 0`（tone マップ）。

### 4.5 `MakeWaveShotPlay(field, probe, comp, shot, listenerPos, audio, sounds, rng, outDesc, outSpatial, info)`

波 1 本 → `PlayDesc` + `AudioSpatial` の純関数（`AudioSystem::Play` は呼ばない）。戻り値 `WaveShotResult`: `Played`、`BelowMin`、`UnknownKey`、`Stream`、`Muted`。`Played` 以外は 1 音も鳴らない。

1. `shot.mute != 0` は `Muted`。
2. 足切り。`vol = shot.amplitude * waveVolume`。`!(vol >= minWaveVolume) || !(vol > 0)` なら `BelowMin`（`outDesc` に触る前に判定する。捨てないと微音が voice を食い潰す）。足切りは線形振幅、鳴らす音量は `heard = pow(vol, waveVolumeExp)`（`waveVolumeExp <= 0` は不正値として 1 扱い。1.0 なら `pow` を通さない）。
3. 名前キー。`shot.soundKey` が非 0 ならそれ。0 なら `toneSound0..3`（`tone >= 4` は 0 扱い）。空文字は `UnknownKey`（その音色は鳴らさない設定）。`ResolveSoundKey` が無効なら `UnknownKey`。`.sound.json` が `stream` なら `Stream`（BGM を一発再生に流すと 1 本きりのレーンを奪う）。
4. 2D 部分。`.sound.json` なら `PickVariationIndex(asset, rng.NextU32())`、揺らぎを `rng.Range(-1, 1)` で 2 回引き、`MakePlayDesc`。音量に `heard` を掛ける。生クリップなら `bus = DefaultBus()`、`volume = heard`。`loop = false`（ループする `.sound.json` を指されても鳴りっぱなしにしない）。
5. 3D は波から組む。位置 = 原点セル中心、`spatialBlend = 1`、`minDistance = cellSize`、`maxDistance = maxRing * cellSize`、`rolloff = clamp(waveRolloff, 0, 2)`、`dopplerScale = 0`（波は動かない）、`reverbSend = clamp(waveReverbSend, 0, 1)`。
6. `ShapeAcousticSpatial(..., smooth = nullptr, dTicks = 1, info)` を通し、`gain` を音量へ掛ける。`outDesc.spatial = &outSpatial`（借用ポインタ）。

`rng` は `AudioSourceSystem` 所有の `Pcg32`。`world.Rng()` は sim が壊れ、`audioScriptRng` はスクリプトの一発再生の乱数列が動くので使わない。

## 5. アルゴリズム

### 5.1 `BuildProbeField` — Dial 法をリング分周なしで完走する

`AcousticField::SeedWave` + `AdvanceWaveOneRing` を、1 tick 1 リングに分けず一気に完走した形。訪問順が同じなので、`dist` も `parentDir` もビット一致する（T2）。残光（`WriteShell`）は焼かない。

- 箱: 原点 ± `maxRing` をグリッドでクリップ。`maxDist = maxRing * kFaceCost`（11）。`dist` は `kUnreached`、`parentDir` は `kNoParent` で初期化。バケットは容量を捨てずに使い回す。
- 重み: 26 近傍の面 / 辺 / 角が 11 / 16 / 19（Borgefors `<11,16,19>`、`kFaceCost`、`kEdgeCost`、`kCornerCost`）。
- Dial 法: 距離 `d` ごとのバケット（`buckets[d]`）を `d = 0..maxDist` の昇順に処理する。バケット内のエントリが `dist != d` なら古い（より短い距離で上書き済み）として飛ばす。各近傍について `nd = d + cost`、箱内・`maxDist` 以下・`nd < dist[ni]` を満たし、`field.IsSolid` でなければ更新して `parentDir[ni] = OppositeNeighbor(i)`、`buckets[nd]` へ追加。
- 計算量: O(セル数 × 26)。バケット数は `maxDist + 1`。Dial 法は重みが小さな整数なので、優先度付きキューの O(log n) を避けられる。ADR-017 は、コストはリング数ではなくセル数で決まる（デモの 16224 セルでは箱が常にグリッド全体）と述べ、実測値として 1 回あたり Debug 9.3 ms、Release 0.65 ms を挙げている。
- 整数であることの意味（ADR-017 決定 0）: 訪問順を決める量がすべて整数なので、構成や機種で揺れない。float だと 1 ULP の差が訪問順を入れ替え、親リンク（= 到来方向）が変わる。
- 閉セルは訪れない / 中間セルは見ない。これを緩めると「聞こえる範囲」と「波が届く範囲」がずれる。

### 5.2 開放度 `ComputeOpenness`

「半径 R 以内で実際に届くセル数 / 同じ半径の自由空間のセル数」。`cells = round(roomProbeM / cellSize)`（最小 1）、`r = cells * 11`。箱内の各セルで閉形式 `ChamferClosedForm(dx, dy, dz)` が `r` 以下のものを分母に数え、そのうち実 `dist <= r` のものを分子に数える。

$$ \mathrm{openness} = \frac{\#\{c : dist(c) \le r\}}{\#\{c : \mathrm{ChamferClosedForm}(c) \le r\}} $$

閉形式は `|dx|,|dy|,|dz|` を降順 `a >= b >= c` に並べた `11(a-b) + 16(b-c) + 19c`。自由空間なら Dial と厳密に一致する（T11）。分母を数える専用の走査を持たず閉形式にするのは、占有を無視した球を直接数えられるため。ADR-017 は、この指標が局所の自由体積しか見ず「部屋の隅」と「廊下の端」を区別できないと明記している（v1 の割り切り）。計算量は箱のセル数に比例。

## 6. 設計判断の根拠（ADR-017）

- 波 → 音量は「振幅 = √エネルギー」。`RolloffGain(2, ...)` も残光もエネルギーを扱うが、XAudio2 の volume は振幅なので、逆二乗をそのまま振幅に掛けると 10 m で約 -52 dB になり実質無音になる。そこでカーブではなく関係式 `gain² · amplitude == EnergyAt` を固定している（T13）。既定は Logarithmic（`waveRolloff = 0`）。
- 到達範囲は波そのもの。`maxDistance = maxRing * cellSize` なので、`RolloffGain` が `d >= maxD` で厳密な 0 を返すことで「波が届く所でだけ聞こえる」が調整値でなく構造で成立する。
- `minWaveVolume` の既定 0.10 は、呼吸の `breathLoudness = 0.07` と carpet の `acousticLoudness = 0.12` の間に置いた値（ADR-017）。
- push は tick 側、drain はフレーム側。理由は [Playback/AudioSourceSystem.md](../Playback/AudioSourceSystem.md) §4.3。
- 一発再生の整形は Play 時 1 回・状態なし（`smooth = nullptr`）。追従させるには (voice ハンドル, 原点セル, 生成 tick) の 3 つ目の側テーブルと生存確認が要る。クリップは 0.45 秒以下でリスナー移動が 2 セル未満なので割に合わない、というのが ADR-017 の判断。

## 7. 前提と落とし穴

- `AcousticProbe` は sim 状態ではない。ハッシュにもスナップショットにも載らない。`kSimSnapshotVersion` や `MYE_API_VERSION` を動かさずに済む（ADR-017）。
- `UpdateAcousticProbe` の再構築契機は「probe 無効 / 原点セル移動 / 静的署名変化 / グリッド変化 / `probeMaxRing` 変化」。リスナーが 1 セル動くたびに焼き直すので、`AudioSourceSystem` が所要時間を `steady_clock` で測って `probeMsLast` に積む。Debug 9.3 ms は 1 フレームのヒッチとして見えうる（ADR-017 は v1 で許容）。
- 動く物は遮蔽しない（占有は静的コライダのベイクだけ）。伝播中の材質吸収もない（ADR-017 の既知の制限）。
- 経路上限（`probeMaxRing`）を超えると Detour から Occluded へ段が出る。`smoothTicks` が 1 段のランプに均す。
- 壁越しの音は多くの場合 `Detour` で、`Occluded` になるのは密閉と経路上限超えだけ。ログを読むときの注意（ADR-017）。
- `reverbSend` の加算は平滑化しない。

## 8. 呼び出し関係

| 関数 | 呼び出し元（確認済み） |
|---|---|
| `UpdateAcousticProbe`、`ShapeAcousticSpatial`、`MakeWaveShotPlay`、`RoomBlend`、`LerpReverbParams` | `AudioSourceSystem::Update`（[AudioSourceSystem](../Playback/AudioSourceSystem.md)） |
| `ResolveWaveShotSound` | `TickRunner.cpp` の `!ts.resim` ブロック |
| `ShapeAcousticSpatial`（モーダル衝突音） | `AudioSourceSystem::Update` のモーダル枝（`smooth = nullptr`、`dTicks = 1`） |

## 9. テスト

[`AcousticAudioSelfTest.cpp`](../../../../../../src/Engine/Engine/Audio/Spatial/AcousticAudioSelfTest.cpp) の `RunAcousticAudioSelfTest()`（スイート `acousticaudio`、`SelfTestTier::Fast`）。土台は、1 セル幅の L 字廊下（24×1×24 セル、`cellSize = 0.5`、腕 1: x ∈ [2, 20]・z = 2、腕 2: x = 20・z ∈ [2, 20]）と、自由空間の箱（24×4×24）。

| テスト | 固定している性質 |
|---|---|
| T1 | `AcousticAudioComponent` の TypeId が 50（登録順そのもの。ずれたら既存シーンと `.rep` が壊れる）、`kComponentNoHash` が立つ、`kSimSnapshotVersion == 82`（NoHash なので `AcousticAudio` を足してもスナップショット版は動かない、という主張を値で固定） |
| T2 | 同一原点なら波の場と probe の箱・`dist`・`parentDir` がビット一致（3 本目が同じ距離場を出す証明） |
| T3 | 対称性。probe(L) から見た S の距離 == 波(S) から見た L |
| T4 | 再現性。同じ入力で 2 回組んでも同じバイト列 |
| T5 | 密閉した音源は Occluded、gain = `occludedGain`、LPF = `occludedLpf`、位置は実位置のまま、`dPath` / `dLine` は -1 |
| T6 | `probeMaxRing` を超えた音源は Occluded。グリッド外の音源は整形せず素通し。グリッド外のリスナーは probe を無効にする。無効な probe では整形が素通し |
| T7 | Detour の到来方向 = L 字の腕の向き（最後の 1 歩なので厳密に書ける） |
| T8 | 直線廊下と自由空間の対角が Direct |
| T9 | L 字を歩くとクラス列が Occluded → Detour → Direct の順で逆戻りしない。到達可能な各ステップで `dPath >= 0.99 * dLine`。リスナーが近づくほど `dPath` が単調減少 |
| T10 | 回り込みが伸びるほど LPF が閉じ、`lpfFloor` で止まる |
| T11 | 開放度と閉形式。自由空間の Dial が閉形式と一致 |
| T12 | 平滑化は整数 tick 基準。初回は目標へスナップ、1 tick × 3 回 == 3 tick × 1 回、`smoothTicks = 0` は毎回スナップ |
| T13 | `gain² · amplitude == EnergyAt`（1 / 3 / 7 m）、到達上限以遠は両側とも厳密な 0 |
| T14 | 壁の中の音源は 26 近傍へ寄る |
| T15 | ボリュームがないシーンは `io` に 1 バイトも触らない（Bypass、gain = 1） |
| T16 | `t = 0` / `t = 1` で 13 フィールドが端点と `memcmp` 一致、`t = 0.5` で中点（整数含む）、整数は切り捨てでなく四捨五入、`DecayTime` が `t` に対して単調 |
| T17 | `RoomBlend`: `openSmall` 以下で 0、`openLarge` 以上で 1、中点でちょうど 0.5、開放度に対して単調 |
| T18 | 一発再生のキュー。`Reset` で全捨て、`Update` の `IsReady` 早期 return より前に空になる、65 本目は捨てて数える |
| T19 | `minWaveVolume` の足切り |
| T20 / T20b / T20c | tone → 名前キー → クリップ。`soundKey` / `mute`。`ResolveWaveShotSound` の優先順 `WaveSound` > 床材 > tone マップ |
| T21 | 波 → spatial、Detour の追加リバーブ送り |
| T22 | `roomProbeM` だけを変えたら、場を焼き直さず開放度だけ引き直す（新規 probe と同値） |
| T23 | セル数の予算で `probeMaxRing` 96 が 48 に縮み、警告フラグが立つ。縮んだ箱の内側は Direct、外側は Occluded |

T1、T2、T5、T6、T9、T12、T13、T15〜T18、T22、T23 は `check` 文言まで確認した。それ以外（T3、T4、T7、T8、T10、T11、T14、T19〜T21）は `.cpp` の見出しコメントに基づく。

## 10. 関連

- [Spatial/README.md](README.md)、[Playback/AudioSourceSystem.md](../Playback/AudioSourceSystem.md)、[Playback/AudioSystem.md](../Playback/AudioSystem.md)
- [Acoustic/README.md](../../Acoustic/README.md)
- [ADR-017](../../../../../adr/ADR-017-acoustic-audio.md)
