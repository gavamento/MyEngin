# Engine/Feel — 手触り（ゲームフィール）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Feel/`](../../../../../src/Engine/Engine/Feel/) |
| 層 | Engine |
| 関連する仕様 | [ADR-035](../../../../adr/ADR-035-game-feel.md)（手触り）。共有の数学は [`src/Shared/FeelMath.h`](../../../../../src/Shared/FeelMath.h) |
| 確認したコミット | `2863e97` |

## 1. 役割

ヒットストップ、時限スロー、カメラの揺れとキック、パッドの振動、画面効果のパルス、ばね追従を提供する。設計の核は次の 1 点である（ADR-035 D1）。

> sim 状態には「何をいつ鳴らしたか」だけを持つ。揺れ、振動、画面効果の値は、その状態と経過 Tick からの純関数で毎フレーム評価する。

こうすると、スナップショットを戻せば揺れも戻り（タイムトラベル、What-if、ロールバック）、揺れの値を巻き戻らない出力レーンの状態として持たずに済む。

このフォルダが受け持つこと。

- 再生中の手触りの表 `FeelState`（最大 16 件、Scene が持つ sim 状態）と、描画専用の評価 `EvaluateFeel`
- 手触りのプリセット資産（`.feel.json`）の読み書き `FeelLibrary`
- 接触で鳴らす `FeelTrigger` の評価 `UpdateFeelTriggers`
- ばね追従 `UpdateSpringFollow`

受け持たないこと。

- 時間効果（ヒットストップ、スロー）の実体 → `TimeControl`（`src/Engine/Engine/Loop/GameFlow.h`）。このフォルダは要求するだけ。
- イージング、カーブ、ばね、値ノイズの数式 → `src/Shared/FeelMath.h`（GameLogic.dll とエンジンが同じ関数を使うための header-only）
- カメラへの適用、ポストエフェクト → `RenderSystem`、パッド振動の適用 → `EngineLoop.cpp`
- 先行入力、スティックの応答カーブ → `src/Engine/Platform/InputActions.*`
- エディタ側（`FeelAssetInspector`、`FeelMonitorWindow`）

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`FeelState.h`](../../../../../src/Engine/Engine/Feel/FeelState.h) / [`.cpp`](../../../../../src/Engine/Engine/Feel/FeelState.cpp) | `FeelState`、`FeelInstance`、`SanitizeFeelDesc`、`EvaluateFeel`、`PresentationOnly` |
| [`FeelLibrary.h`](../../../../../src/Engine/Engine/Feel/FeelLibrary.h) / [`.cpp`](../../../../../src/Engine/Engine/Feel/FeelLibrary.cpp) | `.feel.json` プリセットの管理 `FeelLibrary`、`feellib::` 名前空間（モジュール注入） |
| [`FeelTriggerSystem.h`](../../../../../src/Engine/Engine/Feel/FeelTriggerSystem.h) / [`.cpp`](../../../../../src/Engine/Engine/Feel/FeelTriggerSystem.cpp) | `UpdateFeelTriggers` |
| [`SpringFollowSystem.h`](../../../../../src/Engine/Engine/Feel/SpringFollowSystem.h) / [`.cpp`](../../../../../src/Engine/Engine/Feel/SpringFollowSystem.cpp) | `UpdateSpringFollow` |
| [`FeelMathSelfTest.h`](../../../../../src/Engine/Engine/Feel/FeelMathSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Feel/FeelMathSelfTest.cpp) | イージング、カーブ、ばね、値ノイズのテスト |
| [`FeelSystemSelfTest.h`](../../../../../src/Engine/Engine/Feel/FeelSystemSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Feel/FeelSystemSelfTest.cpp) | `FeelState` の再生、置換、評価、内容ゲート |
| [`FeelLibrarySelfTest.h`](../../../../../src/Engine/Engine/Feel/FeelLibrarySelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Feel/FeelLibrarySelfTest.cpp) | `.feel.json` の往復、名前の解決、`FeelTrigger` |
| [`SpringFollowSelfTest.h`](../../../../../src/Engine/Engine/Feel/SpringFollowSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Feel/SpringFollowSelfTest.cpp) | ばね追従のテスト |

## 3. 全体図

```mermaid
flowchart TD
    SC["スクリプト MyePlayFeel など<br>フェーズ 3"] -->|"Play"| FS["FeelState<br>最大 16 件・発火時に desc をコピー"]
    FT["FeelTrigger<br>接触の力積"] -->|"UpdateFeelTriggers → Play"| FS
    FS -->|"RequestFreeze / RequestSlow"| TC["TimeControl<br>ゲート対象を止める"]
    TK["tick 頭 Advance"] --> FS
    FS --> EV["EvaluateFeel<br>状態と経過の純関数"]
    PV["feelPreview<br>描画専用のプレビュー表"] --> EV
    EV --> CAM["カメラ揺れ・キック"]
    EV --> RUM["パッド振動"]
    EV --> FX["画面効果"]
    LIB["FeelLibrary<br>.feel.json"] --> SC
    LIB --> FT
    SF["UpdateSpringFollow<br>Transform 確定の直前"] --> TR["LocalTransform"]
```

## 4. 主要な型

### 定数（`FeelState.h`）

| 名前 | 値 | 意味 |
|---|---|---|
| `kMaxFeelInstances` | 16 | 同時に再生できる件数。満杯なら残り時間が最短のものを置き換える |
| `kMaxFeelChannelTicks` | 600 [Tick] | 1 チャネルの持続の上限（10 秒）。desc の `*Ticks` はここへクランプ |
| `kFeelHandleTimeOnly` | 0 | `Play` の戻り値: 時間効果だけで描画チャネルを持たない |
| `kFeelHandleInvalid` | -1 | `Play` の戻り値: 失敗。`Stop(-1)` は全部止める |

`FeelState.cpp` の内部定数: `kMaxShakePosAmp` 10 [m]、`kMaxShakeRotAmpDeg` 45 [度]、`kMaxShakeFrequencyHz` 120、`kMaxKickOffset` 10 [m]、`kMaxKickAngleDeg` 45、`kMaxFlashAmount` 4、`kMaxIntensity` 10、`kTicksPerSecond` 60。

### `FeelInstance`（再生中の 1 件）

| メンバー | 型 | 意味 |
|---|---|---|
| `active` | `uint32_t` | 0 = 空きスロット。空きは全欄が既定値（正規形） |
| `serial` | `uint32_t` | 発火の通し番号。ハンドルの世代と、値ノイズの種 |
| `ageTicks` | `int32_t` | 発火した Tick の末で 0、以後 Tick ごとに +1 |
| `intensity` | `float` | 描画チャネルの振幅に掛ける強さ（`[0, 10]`） |
| `sourceKey` | `uint64_t` | プリセット名のハッシュ。0 = コードで組んだ desc。モニタの表示用 |
| `desc` | `MyeFeelDesc` | 発火時にコピーした記述子 |

末尾に整列の詰め物があるため、ハッシュとスナップショットは生バイトでなく欄ごとに畳む / 書く。

### `FeelState`

| メンバー | 意味 |
|---|---|
| `slots_` | `std::vector<FeelInstance>`（16 件）。ヒープに置く（約 12KB）。`Scene` が値で持ち、SelfTest が Scene を何十個もスタックに置く関数があり、配列のままだと既定の 1MB スタックを超えたため（2026-11-05 の合流で判明、ヘッダのコメント） |
| `nextSerial_` | 次の通し番号。1 から数え、27 bit（`0x07FFFFFF`）で折り返す。0 は使わない |

ハンドルは `(serial << 4) | slot`（`MakeHandle`）。古いハンドルは、`serial` が合わないので `Stop` が無視する。

### `MyeFeelDesc`（`src/Shared/FeelMath.h`）

プリセットの中身。チャネルごとに「持続 Tick 数」「大きさ」「カーブ」を持つ。

| チャネル | 欄 | 種別 |
|---|---|---|
| 時間（sim） | `hitStopTicks`、`slowPercent`（[0,100]、100 = スローなし）、`slowHoldTicks`、`slowRecoverTicks`、`slowRecoverEase` | `TimeControl` へ要求 |
| 揺れ | `shakeTicks`、`shakePosAmp` [m]、`shakeRotAmpDeg` [度]、`shakeFrequencyHz`（既定 20）、`shakeEnvelope` | 描画 |
| キック | `kickTicks`、`kickOffset` [m]、`kickPitchDeg`、`kickFovDeg`、`kickCurve` | 描画 |
| 振動 | `rumbleTicks`、`rumbleLow`、`rumbleHigh`、`rumbleCurve` | 出力 |
| 画面効果 | `flashTicks`、`flashVignette`、`flashChromAberration`、`flashExposure`、`flashSaturation`、`flashColor`、`flashCurve` | 描画 |

### `FeelFrameOutput`（`EvaluateFeel` の結果）

`cameraActive`、`camPos[3]`（カメラ局所の平行移動 [m]）、`camRotDeg[3]`（pitch / yaw / roll [度]）、`fovDeg`、`rumbleLow` / `rumbleHigh`（[0,1]）、`flashActive`、`vignette`、`chromAberration`、`exposure`、`saturation`（いずれも加算量）、`flashColor[3]`、`flashWeight`（乗算フィルタを `flashColor` へ寄せる重み [0,1]）。

### `FeelOutputScale`

利用者の出力倍率（揺れ酔いや振動が苦手な人のため）。`scale[kFeelChannelCamera / kFeelChannelRumble / kFeelChannelFlash]`（0 / 1 / 2、各 [0,1]、既定 1）。sim は書くだけで読み返さない出力レーン。この番号は ABI（v31 の `SetFeelOutputScale`）の一部で、`static_assert` が `MYE_FEEL_CHANNEL_*` との一致を固定している。

### `FeelPreset` / `FeelLibrary`

| メンバー | 型 | 意味 |
|---|---|---|
| `FeelPreset::hash` | `uint64_t` | AssetID（`.meta` の GUID。未移動なら正規化パスのハッシュ） |
| `FeelPreset::nameHash` | `uint64_t` | 名前の FNV-1a（`HashStr`）。`PlayFeel(名前)` の鍵 |
| `FeelPreset::name` | `std::string` | `"HeavyHit"`（`.feel.json` を除いたファイル名） |
| `FeelPreset::path` / `desc` | | パス / 正規化済みの記述子 |
| `FeelLibrary::presets_` | `unordered_map<uint64_t, FeelPreset>` | hash で引く |

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `FeelState::Play(desc, intensity, sourceKey, time)` | `desc` を `SanitizeFeelDesc` → `hitStopTicks > 0` なら `time.RequestFreeze`、`slowPercent < 100` なら `time.RequestSlow` → `FeelPresentationTicks(desc)`（4 チャネルの持続の最大）が 0 なら `kFeelHandleTimeOnly` を返す → 空きスロットの先頭、無ければ残り時間が最短（同率は添字が小さい方）を置き換える → ハンドルを返す | `EngineApiTable.cpp`（`PlayFeel` の名前版と desc 版）、`UpdateFeelTriggers` |
| `FeelState::Stop(handle)` | `-1` なら全件を既定値へ。それ以外は `slot` と `serial` が一致する件だけ空ける | スクリプト API |
| `FeelState::Advance()` | 全件の `ageTicks` を +1。`ageTicks >= FeelPresentationTicks` なら既定値へ戻す（ハッシュが空きの中身に依存しない） | `TickRunner.cpp`（`ctx.simulateScripts` のとき、フェーズ 3 のスクリプト層より前） |
| `FeelState::Clear()` | 全件を空け、`nextSerial_ = 1` | シーン遷移、Play / Stop（`TickRunner.cpp`、`PlayModeController.cpp`） |
| `FeelState::HasHashableState()` | `nextSerial_ != 1 \|\| ActiveCount() != 0`。一度でも鳴らしたら真 | `WorldHasher` |
| `SanitizeFeelDesc(desc)` | Tick を `[0, 600]`、`slowPercent` を `[0, 100]`、振幅や色を各範囲へ。非有限値は 0（`shakeFrequencyHz` は 20、色は 1）。カーブの制御点を `t` 昇順の安定な挿入ソートで整列 | `Play`、`FeelLibrary::Register` |
| `EvaluateFeel(state, interpAlpha, scale, preview)` | 表の全件を足し合わせ、出力倍率を掛ける。§6.2 | `EngineLoop.cpp`（フレーム末に 1 回） |
| `PresentationOnly(desc)` | 時間効果（`hitStopTicks`、`slowPercent`、`slowHoldTicks`、`slowRecoverTicks`）を外した desc を返す | エディタのプレビュー |
| `UpdateFeelTriggers(world, contacts, feel, time)` | §6.3 | `TickRunner.cpp` |
| `UpdateSpringFollow(world, dt)` | §6.4 | `TickRunner.cpp` |
| `FeelLibrary::LoadFromFile(path)` | JSON を読み、`FromJson` → `Register`。失敗は 0 | 起動走査、ReloadHub |
| `FeelLibrary::FindByName(nameHash)` | 名前ハッシュで引く。同名が複数あるときはパスの序数比較で最小（走査順に依らない） | `feellib::ResolveName` |
| `FeelLibrary::ToJson` / `FromJson` | `"feel": 1`（`kFeelFileVersion`）を持つ JSON と `MyeFeelDesc` の往復。`"feel"` キーが無ければ `false`。欠けたキーは既定値（前方互換）。読み値は `SanitizeFeelDesc` 済み | |
| `feellib::Install(lib)` | モジュール注入（メインスレッド専用）。`SimInit.cpp` が `libs.feels` で設定 / 解除 | `SimInit.cpp` |

## 6. 処理の流れ

### 6.1 発火から終了まで

```mermaid
sequenceDiagram
    participant S as "スクリプト (フェーズ 3)"
    participant F as "FeelState"
    participant T as "TimeControl"
    participant A as "Advance (tick 頭)"
    participant E as "EvaluateFeel (フレーム末)"
    S->>F: Play(desc, intensity)
    F->>T: RequestFreeze / RequestSlow
    F->>F: 空きスロットに desc をコピー (age 0)
    A->>F: ageTicks を +1、終了した件を空ける
    E->>F: 読むだけ (状態を書かない)
    E-->>E: camPos / rumble / flash を出力
```

時間効果の反映は次 Tick からである。tick N のスクリプトが要求した時間効果は tick N+1 から効く（`stepSim` はスクリプト層より前に決まるため、ADR-035 D2）。揺れと振動の経過（`Advance`）は**ゲートしない**。止まった世界が震えるのが手触りの定番だから。`Advance` を `simulateScripts` で囲むのも、この位置による。スクリプト層より前なので、その Tick に鳴らしたものは経過 0 で Tick を終え、描画は経過 0 から見せる。

### 6.2 `EvaluateFeel` の式

`AccumulateFeel` が表の各件について次を足し込む。

```
tt = ageTicks + alpha - 1            (負なら 0)     // 描画は tick N-1 と N の間 (alpha) を出す。最新 tick で発火した件 (age 0) は alpha = 1 で経過 0
envelope = MyeEvalCurve(curve, tt / ticks)          // tt >= ticks または ticks <= 0 なら 0
```

| チャネル | 計算 |
|---|---|
| 揺れ | `x = tt / 60 * shakeFrequencyHz`。`seed = MyeFeelHash32(serial * 2654435761)`。軸 0〜2 ごとに `camPos[a] += shakePosAmp * shake * MyeValueNoise(seed + a, x)`、`camRotDeg[a] += shakeRotAmpDeg * shake * MyeValueNoise(seed + 3 + a, x)`。`shake = envelope * intensity` |
| キック | `camPos += kickOffset * kick`、`camRotDeg[0] -= kickPitchDeg * kick`（pitch は下向きが正なので符号を反転）、`fovDeg += kickFovDeg * kick` |
| 振動 | `rumbleLow/High = max(現在値, 大きさ * rumble)`。重なりは max（足すと振り切れる） |
| 画面効果 | `vignette`、`chromAberration`、`exposure`、`saturation` へ加算。色は `flashColor.rgb * (flashColor.a * flash)` の重みつき平均で、`flashWeight` は 1 で頭打ち |

`preview`（エディタのプレビュー用の描画専用の表。sim 状態ではない）があれば同じ式で足し合わせる。最後に出力倍率を掛ける（カメラ 0 なら `cameraActive` も偽）。

### 6.3 `UpdateFeelTriggers`

物理の直後（フェーズ 3.6）に 1 回。`FeelTriggerComponent` を持つエンティティが 1 つも無ければ何もしない（存在ゲート）。

1. `FeelTriggerComponent` を `entity.index` 昇順に集める（アーキタイプの並びに依らない）。
2. 各 `cooldownLeft` を 1 減らす。
3. 接触列 `contacts`（`PhysicsSystem` の出力規約どおり `key` 昇順）を順に見る。`key` の上位 32 ビットと下位 32 ビットがそれぞれエンティティ index で、両側を評価する（鳴らす順が決定的）。
4. `cooldownLeft == 0` かつ `impulse >= minImpulse` で、`feellib::Resolve(feel)` がプリセットを返せば `intensity = clamp(impulse / max(fullImpulse, 0.01), 0, maxIntensity)` で `Play`、`cooldownLeft = clamp(cooldownTicks, 0, 600)`。未割当、未登録の資産は鳴らさない。

コンポーネント既定値: `minImpulse` 2.0 [N·s]、`fullImpulse` 10.0、`maxIntensity` 1.5、`cooldownTicks` 6。

### 6.4 `UpdateSpringFollow`

フェーズ 4 の `transformSystem.Update` の直前に 1 回（`stepSim` のゲート対象。ヒットストップ中は止まる）。`SpringFollowComponent` と `LocalTransform` を持つエンティティを `entity.index` 昇順で処理する（追従の連鎖 A→B→C の結果が回す順で変わるため、明示キーで決める）。

1. 目標の world 姿勢を、`WorldMatrix` ではなく `LocalTransform` の親子連鎖から組む（`WorldFromLocals`、深さ 64 で打ち切り）。`WorldMatrix` は描画時にも更新される派生値で、読むと「描画したかどうか」で sim が変わるため（ADR-035 D9）。
2. 目標位置 = 目標の位置 + `offset`（目標の空間）。自分の親があれば、親の空間へ直す。
3. `initialized == 0` なら目標へ瞬間移動し `velocity = 0`、`initialized = 1`。
4. 位置は軸ごとに `MyeSpringStep(x, v, goal, frequencyHz, dampingRatio, dt)`。
5. 回転は `rotationFrequencyHz > 0` のとき、`k = 1 - 2^(-2π f dt / ln2)` で球面補間する（`MyeFeelExp2` で CRT の `exp` を避ける）。

## 7. アルゴリズム解説

- **陰的オイラーのばね** `MyeSpringStep`: `omega = 2π f`、`k = omega²`、`c = 2ζ omega`、`v = (v - dt k (x - target)) / (1 + dt c + dt² k)`、`x += dt v`。後退オイラーなので周波数と `dt` に依らず発散しない（FeelMathSelfTest が硬いばねの安定を固定）。`ζ = 1` で臨界減衰（行き過ぎない）、1 未満で行き過ぎて揺れる。
- **値ノイズ** `MyeValueNoise(seed, x)`: 格子点ごとに整数ハッシュ `MyeFeelHash32`（lowbias32）で `[-1, 1]` の値を決め、`smoothstep` で繋ぐ。**乱数列を消費しない**ので `world.Rng()` の列がずれない。種は `(serial, 軸)` で決まる。
- **決定論の初等関数**: sim から呼ばれうる関数に CRT の `sin` / `pow` / `exp` を使わない。`MyeFeelSin` は 2π の整数倍を引いて `[-π/2, π/2]` へ折り返し 9 次のテイラーで評価する（誤差 4e-6 未満）。`MyeFeelExp2` は整数部を 2 倍 / 半分の繰り返し（厳密）、小数部を 7 次テイラー（相対誤差 1e-6 未満）で求める。
- **カーブ** `MyeEvalCurve`: preset（イージング 29 種 + `from` / `to` / `param`）と custom（制御点 8 個まで（`MYE_CURVE_MAX_KEYS`）の Hermite）の 2 方式。制御点の外側は端の値を保持し、同時刻の 2 点は段差になる。カーブは `.feel.json` と `actions.json` の中だけに置き、新しい `FieldType` は作らない（ADR-035 D5）。
- **時間効果の合成**（`TimeControl`）: freeze は残りの max（足さない。連打で止まり続けない）。スローは遅い方が勝ち、同率は残りが長い方が勝つ。スローの Tick はヒットストップが明けてから数える。実効の速さは `min(scalePercent, スローの現在値)`。

採らなかった案（ADR-035）: `dt` をスケールするスローモーション（固定 Tick の前提が壊れる）、低い % のスローを補間でならす、揺れのオフセットを出力レーンの状態として持つ（巻き戻らない）、カーブを新しい `FieldType` にする、個別ヒットストップ（エンティティ単位のゲートが要る。別機構として `AnimatorSetPause`、ADR-034 がある）。

## 8. 前提と落とし穴

- **鳴らす・止めるは sim 状態を書く**ので、C# レーンからは受けない（ADR-035 D7）。C# から使えるのは出力倍率（`SetFeelOutputScale`）と `IsSimStepping` だけ。
- **描画フレームから sim 状態を書かない**: エディタの「プレビュー」は sim の表へ鳴らさず、EngineLoop が持つ描画専用のプレビュー表（`feelPreview`）へ、時間効果を外した `PresentationOnly` を鳴らす（録画、検証、タイムトラベルの再シミュレーションで再現できないため）。
- **発火時にコピーする**: 再生中にアセットを編集しても、再生中の結果は変わらない。`FeelLibrary::GetMutable` による編集は「次に鳴らした分から」効く。
- **内容ゲート**: 一度も鳴らしていない間は、ハッシュに `FeelState` を畳まない（`HasHashableState`）。`TimeControl` の 6 欄も効果が残っているときだけ畳む。SimSnapshot は常に書く（レイアウト固定）。手触りを使わないシーンのハッシュ列と見た目を 1 ビットも変えないための設計。
- **ハッシュに入るもの**: `WorldHasher.cpp` は `FeelInstance` の `intensity`、`sourceKey`、`desc` などを欄ごとに畳む（生バイトでなく）。
- **資産は「再生時に同じ資産がある」前提**: ヒットストップとスローの Tick 数は sim を変える。値は発火時に `FeelState` へコピーされるので、ワールドハッシュには「鳴らした結果」として入る（資産の中身を別にハッシュしない）。`FeelLibrary` の読み書きは起動走査、ReloadHub、エディタのメインスレッドのみ。
- **`FeelTrigger` は同名プリセットの曖昧さに注意**: 名前で引く経路（`ResolveName`）は、同名が複数あるとパスの序数比較で最小のものを選ぶ。資産 GUID で引く `FeelTrigger` ではこの問題は起きない。
- **既知の制約**（ADR-035）: 低い % のスローはゲート対象が交互に進むのでカクつく。早送り（100% 超）は不可。見た目と実パッドの振動は CI で確認できず、`docs/test_checklists.md` の M94 節で手動確認する。
- **ADR と実装の食い違い**: ADR-035 は TypeId を `FeelTrigger` 81 / `SpringFollow` 82 と書くが、`Components.h` のコメントは 94 / 95（「GitHub 側では 81 / 82」）と書く。ADR は GitHub 側の番号を残したまま（ADR 冒頭の「改番」注記は ADR 番号のみ）。実装の値は `Components.h` のコメントに従う（実行時の `sTypeId` は未確認）。

## 9. テスト

SelfTest スイートは `SelfTestSuites.cpp` に `Fast` 層で登録されている。

| スイート名 | ファイル | 固定する性質 |
|---|---|---|
| `feelmath` | `FeelMathSelfTest.cpp` | `MyeFeelSin` が `[-60, 60]` で 4e-6 以内、`MyeFeelExp2` の相対誤差 1e-6 未満と整数で厳密。全イージングが 0 → 0、1 → 1 で連続（STEP 以外）。STEP は `t = 1` まで 0 を保持。OUT_BACK は行き過ぎる。`t` は `[0,1]` にクランプ。未知のイージングは線形。preset と custom カーブの評価、1 点 / 0 点のカーブ。硬いばねが安定、臨界減衰で行き過ぎない、`MyeSmoothDamp` の収束。値ノイズが `[-1, 1]` で決定的 |
| `feelsystem` | `FeelSystemSelfTest.cpp` | 時間効果だけの feel は `kFeelHandleTimeOnly` で表を占有しない。描画チャネルのある feel は経過 0 でスロットを占め、持続の間だけ残り、期限でスロットが既定値に戻る。満杯時の置換、古いハンドルが置換後の件を止めない、`Stop(-1)`、`Clear`。`EvaluateFeel` のキック、出力倍率 0 でカメラ出力が消える、振動の max 合成、揺れの振幅内、同じ入力で同じ出力、flash の色と重み。`SanitizeFeelDesc` のクランプとカーブ整列。未使用の feel はハッシュに何も畳まない、鳴らすとハッシュに入り、経過もハッシュに入る |
| `feellibrary` | `FeelLibrarySelfTest.cpp` | `ToJson` → `FromJson` がビット単位で往復、欠けたキーは既定値、`"feel"` キーが無い JSON の拒否、プリセットが資産 ID で引ける、名前の解決と `.feel.json` の除去、未登録名は null。`FeelTrigger`: `minImpulse` 未満は鳴らさない、鳴らして `cooldown` が次 Tick を止める、未割当プリセットは鳴らさない |
| （`SpringFollowSelfTest.cpp`） | `RunSpringFollowSelfTest` | 初回の瞬間移動、臨界減衰が行き過ぎず追いつく、`offset` は目標の空間、自分自身 / 目標なしは何もしない、親の空間への変換、回転が目標へ収束。**スイート名の登録は未確認**（`SelfTestSuites.cpp` の `spring` 系の行は grep で見つけていない） |

`replay_verify.bat` には `feel` ジョブがある（ADR-035。先行入力は台本で入力を作らないため被覆しない）。

## 10. 関連

- [ADR-035](../../../../adr/ADR-035-game-feel.md)
- デモ: `--feel-demo`（[Demo](../Demo/README.md) の `BuildFeelShowcaseScene`）。リグ、`SpringFollow` で遅れて追うカメラ、`FeelTrigger` でプリセット `Bump` を鳴らすボールを並べる。
- [Loop](../Loop/README.md)（`TickRunner`、`GameFlow.h` の `TimeControl`）、[Replay](../Replay/README.md)（`HashFeelState`）、[Script](../Script/README.md)（`PlayFeel`）
