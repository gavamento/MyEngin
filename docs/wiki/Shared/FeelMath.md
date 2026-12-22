# FeelMath.h (決定的なイージング・カーブ・ばね)

| 項目 | 内容 |
|---|---|
| 対象ソース | [`FeelMath.h`](../../../src/Shared/FeelMath.h) |
| 層 | Shared (ヘッダのみ、inline と POD) |
| 関連する仕様 | [ADR-035](../../adr/ADR-035-game-feel.md)、[engine_spec.md](../../../engine_spec.md) §11.2 |
| 確認したコミット | `2863e97` |

## 1. 役割

手触り (ヒットストップ、スロー、揺れ、振動、画面効果) の共通の数学である。`GameLogic.dll` とエンジンが同じ関数を使う。

sim から呼ばれることがあるため、CRT の `sin` / `pow` / `exp` を使わない。四則演算と固定次数の多項式だけで作る。`/fp:precise` の下で、どのビルドでも同じビット列になることを狙う。

`ScriptAPI.h` の `MyeSinRad` とは別の実装である。`MyeSinRad` はリプレイの視点角に効くため、独立に保つ。

## 2. 全体図

```mermaid
flowchart TD
    Desc["MyeFeelDesc"] --> Time["時間: hitStop / slow<br>(sim に効く)"]
    Desc --> Render["揺れ / キック / 振動 / 画面効果<br>(描画専用)"]
    Render --> Curve["MyeEvalCurve"]
    Curve --> Ease["MyeEase"]
    Ease --> Prim["MyeFeelSin / MyeFeelExp2"]
    Render --> Noise["MyeValueNoise"]
```

## 3. 主要な型

### 3.1 イージングと `MyeCurve`

`MYE_EASE_*` は 29 種類である (`MYE_EASE_COUNT` = 29)。順序は Linear、続いて Quad / Cubic / Quart / Quint / Sine / Expo / Back / Elastic / Bounce の In・Out・InOut、最後に Step (28)。番号はスナップショットとハッシュに数値で載るので、**末尾に追加するだけ**にする。ファイル (`.feel.json`、`actions.json`) には名前で書く (`MyeEaseName` / `MyeEaseFromName`、不明は -1)。

| `MyeCurve` のメンバ | 型 | 意味 |
|---|---|---|
| `mode` | `int32_t` | 0 PRESET (`ease` を使う) / 1 CUSTOM (`keys` の Hermite 補間) |
| `ease` | `int32_t` | イージング番号 |
| `from`、`to` | `float` | PRESET の始点と終点 |
| `param` | `float` | Back の行き過ぎ量。0 なら `MYE_EASE_BACK_DEFAULT` (1.70158) |
| `keyCount` | `int32_t` | 制御点の数 (最大 8 = `MYE_CURVE_MAX_KEYS`) |
| `keys` | `MyeCurveKey[8]` | `t`、`value`、`inTangent`、`outTangent` (16 バイト)。`t` の昇順 |

`MyeCurve` は 152 バイトで詰め物がない。状態としてバイト列のままハッシュされる。

### 3.2 `MyeFeelDesc` (手触り 1 回分)

各チャネルは `*Ticks == 0` で無効である。`intensity` (発火の強さ) は描画専用チャネルの振幅だけに掛かる。

| チャネル | メンバ (既定値) | 効く先 |
|---|---|---|
| 時間 | `hitStopTicks`、`slowPercent` (100 = なし)、`slowHoldTicks`、`slowRecoverTicks`、`slowRecoverEase` (OUT_QUAD) | **sim** |
| 揺れ | `shakeTicks`、`shakePosAmp` [m]、`shakeRotAmpDeg` [度]、`shakeFrequencyHz` (20 Hz)、`shakeEnvelope` | 描画 |
| キック | `kickTicks`、`kickOffset` [m]、`kickPitchDeg`、`kickFovDeg`、`kickCurve` | 描画 |
| 振動 | `rumbleTicks`、`rumbleLow`、`rumbleHigh` [0,1]、`rumbleCurve` | 出力 |
| 画面効果 | `flashTicks`、`flashVignette`、`flashChromAberration`、`flashExposure`、`flashSaturation`、`flashColor`、`flashCurve` | 描画 |

出力倍率のチャネル番号は `MYE_FEEL_CHANNEL_CAMERA` 0 / `RUMBLE` 1 / `FLASH` 2 である。`FeelState.cpp` の `static_assert` がエンジン側の定数との一致を固定する。

## 4. 主要な関数

| 関数 | 内容 | 主な呼び出し元 |
|---|---|---|
| `MyeEase(ease, t, param)` | `t` を [0,1] に丸めて写す。未知の番号は Linear | `MyeEvalCurve` |
| `MyeEvalCurve(c, t)` | カーブを評価する | `FeelState.cpp`、`InputActions.cpp`、`CurveEditorWidget.cpp` |
| `MyeCurveIsIdentity(c)` | Linear の 0→1 か。このとき入力の応答カーブ評価を省く | `InputActions.cpp` |
| `MyeAutoTangents(c)` | 接線を隣の点を結ぶ傾きにそろえる | `CurveEditorWidget.cpp` |
| `MyeSpringStep` | 減衰ばねを `dt` 進める。`x` と `v` を書き換える | `SpringFollowSystem.cpp` |
| `MyeValueNoise(seed, x)` | [-1,1] の 1 次元値ノイズ | `FeelState.cpp` |

`MyeSpringStep3` と `MyeSmoothDamp` は、`src/` のエンジン側にはテスト以外の呼び出しを確認できなかった。

## 5. アルゴリズム解説

### 5.1 `MyeFeelSin` / `MyeFeelCos`

1. `x` から 2π の整数倍を引き、[-π, π] に寄せる。
2. さらに [-π/2, π/2] に折り返す。
3. 9 次のテイラー多項式で評価する。

誤差は 4e-6 未満で、定数時間である。`MyeFeelCos(x)` は `MyeFeelSin(x + π/2)`。

### 5.2 `MyeFeelExp2` (2^x)

整数部は 2 倍と半分の繰り返し (誤差なし)、小数部は e^(f ln 2) の 7 次テイラーで求める。相対誤差は 1e-6 未満。`x` は [-126, 126] に丸める。計算量は整数部の大きさに比例する (最大 126 回)。

### 5.3 イージング

式は一般に使われる Penner 系の形である。Sine と Expo と Elastic は上の 2 つの関数を使う。Bounce は区間ごとの 2 次式 (定数 7.5625 と 2.75) である。端点は Back と Elastic を含めて 0 と 1 になる。`MYE_EASE_STEP` は `t >= 1` でだけ 1 になる。

### 5.4 カーブの評価 (3 次 Hermite)

1. `t` を [0,1] に丸める。
2. PRESET なら `from + (to - from) * MyeEase(...)`。
3. CUSTOM で点が 0 個なら 0、1 個なら定数。範囲外は端の値を保つ (外挿しない)。
4. 区間を先頭から線形に探す。最大 8 点なので二分探索は使わない。
5. 区間幅が 0 以下なら段差とみなして右の値を返す。
6. Hermite 基底 h00・h10・h01・h11 で補間する。接線には区間幅を掛ける。

### 5.5 ばね (陰的オイラー)

ω = 2πf、k = ω²、c = 2ζω として、

```cpp
const float denom = 1.0f + dt * c + dt * dt * k;
v = (v - dt * k * (x - target)) / denom;
x += dt * v;
```

後退オイラー法なので、周波数と `dt` がどんな値でも発散しない。`dampingRatio` が 1 なら臨界減衰、1 未満なら揺れる。

### 5.6 `MyeSmoothDamp`

臨界減衰で目標へ寄せる。`exp(-x)` を 1/(1 + x + 0.48x² + 0.235x³) で近似する (Game Programming Gems 4 の式。Unity の SmoothDamp と同じ)。目標を通り越したら目標で止め、速度を 0 にする。

### 5.7 値ノイズ

整数の格子点ごとに `MyeFeelHash32` (lowbias32) で値を決め、smoothstep で繋ぐ。乱数列を消費しないので、揺れを足しても `world.Rng()` の列はずれない。`x` は 0 以上が前提で、負は 0 に丸める。

## 6. 前提と落とし穴

- 時間チャネル (`hitStop`、`slow`) は sim を変える。描画チャネルは変えない。
- `MYE_EASE_*` と `MyeCurve` のレイアウトは、保存したスナップショットとハッシュに影響する。
- `MyeCurve::keys` は `t` の昇順が前提である。評価関数は並べ替えない (読み込み側が正規化する)。
- 多項式の次数や式を変えると sim の結果が変わり得る。

## 7. テスト

[`FeelMathSelfTest.cpp`](../../../src/Engine/Engine/Feel/FeelMathSelfTest.cpp) が次を固定する。

| 性質 | 条件 |
|---|---|
| sin の誤差 | [-60, 60] で 4e-6 未満 |
| exp2 の誤差 | [-30, 10] で相対 1e-6 未満、整数は厳密 |
| 全イージングの端点 | 0 → 0、1 → 1。Step 以外は連続 |
| 特性 | Step の保持、OutBack の行き過ぎ、引数の丸め、未知の番号は Linear |
| カーブ | preset、Hermite、点 1 個は定数、0 個は 0 |
| ばね | 発散しない。臨界減衰で行き過ぎない |
| SmoothDamp / 値ノイズ | 収束する。値の範囲と決定性 |

手触り全体のテストは、同じフォルダの `FeelLibrarySelfTest`、`FeelSystemSelfTest`、`SpringFollowSelfTest` にある。

## 8. 関連

- [README](README.md) / [EngineAPI.md](EngineAPI.md) (`PlayFeel`、`IsSimStepping`)
