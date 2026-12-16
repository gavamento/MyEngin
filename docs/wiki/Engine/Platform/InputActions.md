# InputActions — アクションマップの評価と先行入力

| 項目 | 内容 |
|---|---|
| 対象ソース | [`InputActions.h`](../../../../src/Engine/Platform/InputActions.h)、[`InputActions.cpp`](../../../../src/Engine/Platform/InputActions.cpp)、[`VkNameTable.inl`](../../../../src/Engine/Platform/VkNameTable.inl)、[`InputActionsSelfTest.cpp`](../../../../src/Engine/Platform/InputActionsSelfTest.cpp) |
| 層 | Platform |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §5.3、[ADR-035](../../../adr/ADR-035-game-feel.md)（先行入力） |
| 確認したコミット | `2863e97` |

## 1. 役割

`InputActions` は `<assetsRoot>\input\actions.json` を読み、毎 Tick、記録済みの `InputSnapshot` 2 枚（今 Tick と前 Tick）から、アクション（押下 / 押した / 離した）と軸（-1..+1）を確定する。先行入力（押してから数 Tick のあいだ受け付ける窓）の計算も行う。

受け持たないこと:

- OS のメッセージから `InputSnapshot` を作ること → [Input.md](Input.md)
- 評価を呼ぶ順序（Tick の中の位置） → `src/Engine/Engine/Loop/TickRunner.cpp`
- 先行入力の窓（`InputBufferState`）の保持 → `Scene`（`scene.InputBuffer()`）
- スクリプトへの公開 → `src/Engine/Engine/Script/EngineApiTable.cpp`

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`InputActions.h`](../../../../src/Engine/Platform/InputActions.h) | `PadAxis`、`kAction*`、`InputBufferState`、`InputActionDef`、`InputAxisDef`、`InputActions` |
| [`InputActions.cpp`](../../../../src/Engine/Platform/InputActions.cpp) | JSON の読み書き、`Evaluate`、先行入力、名前テーブル、デッドゾーン |
| [`VkNameTable.inl`](../../../../src/Engine/Platform/VkNameTable.inl) | VK コードと表示名の対応表（`MYE_VK(コード, 名前)` を 1 行 1 キー） |
| [`InputActionsSelfTest.h`](../../../../src/Engine/Platform/InputActionsSelfTest.h) / [`.cpp`](../../../../src/Engine/Platform/InputActionsSelfTest.cpp) | `RunInputActionsSelfTest`。`Input` の検査も含む |

## 3. 全体図

```mermaid
flowchart LR
    J["actions.json"] -->|"Load / LoadFromJsonText"| D["actions_ / axes_"]
    CUR["ctx.inputs<br>(今 Tick)"] --> EV["Evaluate"]
    PRV["prevTickInput<br>(前 Tick)"] --> EV
    D --> EV
    EV --> AB["actionBits_<br>axisValues_<br>mouseDelta_"]
    AB --> UB["UpdateBuffers"]
    UB --> BS["InputBufferState<br>(Scene が持つ sim 状態)"]
    AB --> Q["ActionState / AxisValue"]
    BS --> QB["ActionStateBuffered<br>ConsumeBuffered"]
```

## 4. 主要な型

### `PadAxis`

`enum class PadAxis : uint8_t { None, LX, LY, RX, RY, LT, RT, Count }`。JSON では `"LX"` などの名前で書く。

### アクション状態のビット

| 定数 | 値 | 意味 |
|---|---|---|
| `kActionHeld` | `1u << 0` | 今 Tick 押下中 |
| `kActionPressed` | `1u << 1` | この Tick で押された（前 Tick は離していた） |
| `kActionReleased` | `1u << 2` | この Tick で離された |
| `kActionBuffered` | `1u << 3` | 先行受付の窓の中。`ActionStateBuffered` だけが立てる |

値は ABI の `GetActionState` と同じにしてある（決定台帳 4）。

### 定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kMaxBufferedActions` | 32 | 先行受付を持てるのは定義順の先頭 32 本 |
| `kInputBufferNone` | `0xFF` | 窓の外 |
| `kMaxInputBufferTicks` | 120 | `bufferTicks` の上限（Tick） |

### `InputActionDef`

| メンバー | 型 | 意味 |
|---|---|---|
| `name` | `std::string` | アクション名 |
| `nameHash` | `uint64_t` | `HashStr(name)`。照会の鍵 |
| `keys` | `std::vector<uint8_t>` | VK コード列 |
| `padMask` | `uint16_t` | パッドボタンの論理和 |
| `mouseMask` | `uint8_t` | `InputSnapshot::mouseButtons` と同じビット |
| `bufferTicks` | `uint8_t` | 先行受付の窓（Tick）。0 = なし |

keys / pad / mouse のどれかが押下なら押下とする（OR 合成）。

### `InputAxisDef`

| メンバー | 型 | 意味 |
|---|---|---|
| `name`, `nameHash` | `std::string`, `uint64_t` | 軸名とそのハッシュ |
| `posKey`, `negKey` | `uint8_t` | 正方向・負方向のキー（0 = なし） |
| `padAxis` | `PadAxis` | パッドの軸 |
| `deadzone` | `float` | 内側の遮断幅（既定 0.24、XInput 既定に近い値）。読み込み時に 0..0.95 に丸める |
| `outerDeadzone` | `float` | 外側の遮断（既定 0）。読み込み時に 0..0.9 に丸める |
| `response` | `MyeCurve` | 応答カーブ（既定は線形の恒等） |

### `InputBufferState`

| メンバー | 型 | 意味 |
|---|---|---|
| `pressAge` | `uint8_t[kMaxPlayers][kMaxBufferedActions]` | 押してからの Tick 数。`kInputBufferNone` は窓の外 |

sim 状態で、`Scene` が持つ。WorldHash には `HasHashableState()` が真のときだけ節を載せる（ヘッダのコメント）。SimSnapshot の Scene 節にも入る。`UpdateBuffers` だけが進め、`ConsumeBuffered` だけが消す。

### `InputActions`

| メンバー | 型 | 意味 |
|---|---|---|
| `actions_` | `std::vector<InputActionDef>` | アクション定義 |
| `axes_` | `std::vector<InputAxisDef>` | 軸定義 |
| `actionBits_` | `std::vector<uint8_t>` | 評価結果。`[player * 定義数 + index]` のレーン major |
| `axisValues_` | `std::vector<float>` | 軸の評価結果。同じ並び |
| `mouseDelta_` | `int32_t[kMaxPlayers][2]` | レーン別の生マウスデルタ（M101） |
| `loadedRoot_` | `std::wstring` | 冪等判定用の読み込み済みルート |

★`actionBits_` と `axisValues_` の長さは常に「定義数 x `kMaxPlayers`」で、`playerCount` で伸縮させない。伸縮させると、レーンを増やした Tick だけ添字がずれる事故が起きる（ヘッダのコメント）。

## 5. 主要な関数

### `Load` / `LoadFromJsonText`

`void Load(const std::wstring& assetsRoot, bool force = false)`

- 同じルートを 2 回目に呼ぶと何もしない（`force` で読み直す。Project Settings の保存後）。
- 定義と結果をすべて消してから `<assetsRoot>\input\actions.json` を読む。
- ファイルが無ければ空マップ（完全 no-op）。解析に失敗したら WARN を出して空マップのままエンジンは続行する。
- 呼び出し元: `EngineLoop.cpp` から `InitSimAssets` 経由（`inputActions` を渡している）。

`LoadFromJsonText` は実体。名前の無いアクション、重複名（先の定義が勝つ）、不明なキー名・パッド名・マウス名は WARN を出して飛ばす。`bufferTicks` は 0..120 に丸め、33 本目以降のアクションに `bufferTicks` があれば WARN を出す。

`Save` / `ToJsonText` は逆向きで、`LoadFromJsonText` と往復できる。`input\` フォルダが無ければ作る。

### `Evaluate`

`void Evaluate(const InputSnapshot* cur, const InputSnapshot* prev, uint32_t playerCount)`

- 入力: `kMaxPlayers` 本のレーン配列 2 つと、使うレーン数
- 処理: 結果配列の長さを定義数に合わせる。全レーン（`kMaxPlayers` 本）について、`playerCount` 未満なら記録値、以上ならゼロ値の入力で評価する。アクションは `ActionDown` を今と前で比べて 3 ビットを作る。軸は `EvalAxis`。生マウスデルタを `mouseDelta_` に写す。
- 出力: `actionBits_`、`axisValues_`、`mouseDelta_`
- 呼び出し元: `TickRunner.cpp` の Tick 頭、`inputActions.Evaluate(ctx.inputs, prevTickInput, ctx.playerCount)`。verify の入力置換とシステム入力の適用の後。

★`playerCount` 以降のレーンは評価を飛ばさず、ゼロ入力で毎 Tick 潰す。飛ばすとパッドを抜いた瞬間の値が残り、押しっぱなしのまま固まる。

決定性の根拠: `Evaluate` は (cur, prev) の純関数で、ライブデバイスや時刻を読まない。record / verify では記録入力から同じ状態列が再現される。マップ定義はアセットと同じ扱いで、verify は記録時と同じ `actions.json` で行う前提である。

### `UpdateBuffers`

`void UpdateBuffers(InputBufferState& state) const`

`Evaluate` の直後に 1 回呼ぶ。`TickRunner.cpp` では `ctx.simulateScripts` のときだけ呼ぶので、エディタの編集中（非 Play）は窓が進まない。§7 で式を示す。

### `ActionStateBuffered` / `ConsumeBuffered`

| 関数 | 処理 |
|---|---|
| `ActionStateBuffered(nameHash, player, state)` | `ActionStateAt` の結果に、窓の中なら `kActionBuffered` を足す。ABI の `GetActionState` の実体 |
| `ConsumeBuffered(nameHash, player, state)` | 窓の中なら `pressAge` を `kInputBufferNone` にして true。同じ押下で 2 回跳ばないため |

呼び出し元: `EngineApiTable.cpp`（スクリプト ABI）、`CharacterInputSystem.cpp`（ジャンプ）。

### 照会と名前テーブル

| 関数 | 処理 |
|---|---|
| `ActionState(nameHash, player)` / `AxisValue(...)` | 定義を線形走査して結果を返す。未定義は 0 |
| `ActionStateAt(i, player)` / `AxisValueAt(i, player)` | 添字で引く（編集 UI のライブ表示）。範囲外は 0 |
| `MouseDelta(player, dx, dy)` | レーン別の生デルタ。範囲外のレーンは 0 |
| `ActionDown(a, s)` | 1 枚のスナップショットでアクションが押下か。Timeline が過去 Tick の記録を見るためにも公開している |
| `AnyActionDown(s)` | 定義のどれかが押下か |
| `VkNameStr` / `VkFromName` | `VkNameTable.inl` の名前。未収載は `"0xNN"` で往復する |
| `PadButtonName` / `PadMaskFromName`、`PadAxisName` / `PadAxisFromName`、`MouseButtonName` / `MouseBitFromName` | パッドとマウスの名前。マウスは `Left` / `Right` / `Middle` / `X1` / `X2` |

★`VkNameTable.inl` の既存の名前は `actions.json` に書かれる ID なので、改名は禁止（追加のみ）。修飾キーは汎用 VK（Shift / Ctrl / Alt）だけを載せる。

## 6. 処理の流れ

```mermaid
sequenceDiagram
    participant TR as "TickRunner"
    participant IA as "InputActions"
    participant SC as "Scene"
    participant SY as "スクリプト / CharacterInputSystem"
    TR->>IA: Evaluate(ctx.inputs, prevTickInput, playerCount)
    TR->>IA: UpdateBuffers(scene.InputBuffer())  (simulateScripts のとき)
    TR->>TR: prevTickInput = ctx.inputs
    TR->>SC: UpdatePlayerInputMirror (PlayerInputComponent へ写す)
    SY->>IA: ActionStateBuffered / ConsumeBuffered
    IA->>SC: pressAge を書き換え
```

評価結果を `PlayerInputComponent` へ写すのはスクリプト層より前である。ここで書いた値が Tick 末のハッシュに載るので、レーンの配線を `replay_verify` が検査できる（`TickRunner.cpp` のコメント）。

## 7. アルゴリズム解説

### 押下の遷移

前 Tick の押下 `was` と今 Tick の押下 `now` から、`Held = now`、`Pressed = now && !was`、`Released = !now && was` を作る。計算量は 1 Tick あたり O(レーン数 x 定義数 x 割り当て数)。

### 軸の値

```mermaid
flowchart LR
    K["キー成分<br>+1 (posKey) -1 (negKey)"] --> S["和"]
    R["パッド生値"] --> N["正規化<br>スティック: raw / 32767 (下限 -1)<br>トリガー: raw / 255"]
    N --> DZ["ApplyDeadzone"]
    DZ --> SH["ShapePadValue<br>外側遮断 + 応答カーブ"]
    SH --> S
    S --> C["clamp(-1, +1)"]
```

デッドゾーン $d$（`ApplyDeadzone`）は、$|v| \le d$ なら 0、それ以外は残りの範囲を 0..1 に引き伸ばす。

$$v' = \operatorname{sign}(v)\cdot\min\left(1, \frac{|v| - d}{1 - d}\right)$$

$d \le 0$ なら clamp だけ、$d \ge 1$ なら常に 0 である。スティックの -32768 は -1 に飽和させて、正負を対称にする。

`ShapePadValue` は外側の遮断 $o$ と応答カーブ $f$ を掛ける。

$$m = f\left(\min\left(1, \frac{|v|}{1 - o}\right)\right),\quad v'' = \operatorname{sign}(v)\cdot\operatorname{clamp}(m, 0, 1)$$

$o = 0$ かつ $f$ が恒等なら評価を飛ばして $v$ をそのまま返す。既定値の軸は従来の値と 1 ビットも変わらない（ヘッダのコメント）。キー成分（±1）にはカーブを掛けない。

### 先行入力の窓

レーン p、アクション i の窓幅を $w$（`bufferTicks`）、状態を $a$（`pressAge`）とすると、`UpdateBuffers` は毎 Tick 次を行う。

- $w = 0$ または定義が無い枠: $a \leftarrow$ `kInputBufferNone`（定義の伸縮で残骸を残さない）
- この Tick で `kActionPressed`: $a \leftarrow 0$（押した Tick 自身も窓の中）
- それ以外で窓の中: $a + 1 > w$ なら窓の外へ、そうでなければ $a \leftarrow a + 1$

したがって押した Tick を含めて $w + 1$ Tick のあいだ `kActionBuffered` が立つ。テストは「`bufferTicks` 3 で、押した後さらに 3 Tick 保ち、その後閉じる」を固定している。

## 8. 前提と落とし穴

- **純関数性**: `Evaluate` は (cur, prev) 以外を読まない。ここでライブデバイスや時刻を読むと record / verify が壊れる。
- **呼ぶ位置**: verify の入力置換の後に呼ぶ。Tick 0 の `prev` はゼロ値。
- **窓は sim 状態**: `InputBufferState` は `InputActions` ではなく `Scene` にあり、ハッシュとスナップショットに載る。`UpdateBuffers` を呼ばない Tick は窓が進まない。
- **編集 UI**: `Actions()` / `Axes()` で定義を伸縮した後、次の `Evaluate` まで `At` 系は 0 を返す。保存後は `Load(force = true)` で正規形に読み直す。
- **アセット扱い**: verify は記録時と同じ内容の `actions.json` で行う。違う内容で照合すると不一致になる。
- **線形走査**: 名前ハッシュでの照会は線形走査。アクションは多くても数十本という前提である。

## 9. テスト

[`InputActionsSelfTest.cpp`](../../../../src/Engine/Platform/InputActionsSelfTest.cpp) の `RunInputActionsSelfTest`（`SelfTestSuites.cpp` にスイート名 `inputactions`、Fast 層で登録）。`Input` 側の検査は [Input.md](Input.md) §9 にまとめた。

| テスト | 固定している性質 |
|---|---|
| JSON の解析 | アクション 2 本・軸 3 本の読み込み。マウス割り当て（`Left` = bit0） |
| 遷移 | none→down で Held+Pressed、down→down で Held、down→none で Released、none→none で 0。未定義は 0 |
| 軸 | posKey 単独 +1、negKey 単独 -1、両方で 0。スティック全倒しで +1、デッドゾーン内で 0、残域の引き伸ばし、-32768 は -1。トリガー 255 で +1。キーとパッドの和は +1 に丸まる |
| レーン | レーン 1 はレーン 0 のキーを見ない（逆も）。`playerCount` 外のレーンは 0。範囲外の player は 0 |
| デッドゾーン | 2.0 は 1 に丸まる。`deadzone >= 1` で軸が消える |
| 不正な JSON | 構文エラーとオブジェクト以外のルートで false と空マップ。不明な名前は飛ばす |
| 名前テーブル | 全エントリが名前→VK で往復。`"0xE8"` のような 16 進名 |
| Save / Load | 全定義が往復。ファイルが無ければ空マップ |
| 先行入力 | 既定状態は窓の外。押した Tick で `pressAge` 0。`bufferTicks` 3 で 3 Tick 保って閉じる。消費後は立たない。0 のアクションには立たない |
| 応答カーブ | InQuad は大きさを 2 乗して符号を保つ。外側遮断は 1 へ引き伸ばし、1 - o を超えると 1。恒等は値を変えない。JSON の往復 |

## 10. 関連

- [Platform の README](README.md)
- [Input.md](Input.md)
- [Engine/Loop](../Engine/Loop/README.md) — `TickRunner` の呼び出し順
- [Engine/Script](../Engine/Script/README.md) — `GetActionState` などの ABI
- [engine_spec.md](../../../../engine_spec.md) §5.3
