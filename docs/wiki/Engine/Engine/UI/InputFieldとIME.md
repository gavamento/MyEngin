# Engine/UI — InputField と IME

| 項目 | 内容 |
|---|---|
| 対象ソース | [`UIInputField.h`](../../../../../src/Engine/Engine/UI/UIInputField.h)、[`UIInputField.cpp`](../../../../../src/Engine/Engine/UI/UIInputField.cpp)。関連: [`UIRenderer.cpp`](../../../../../src/Engine/Engine/UI/UIRenderer.cpp) の `PushInputFieldText`、[`Input.cpp`](../../../../../src/Engine/Platform/Input.cpp) の IME 処理 |
| 層 | Engine（編集規則は sim、配置は sim と描画で共有、IME の未確定文字は描画だけ） |
| 関連する仕様 | [ADR-044](../../../../adr/ADR-044-ugui-editing-text-events.md) 決定 9・10、[docs/ui-authoring.md](../../../../ui-authoring.md) §4 |
| 確認したコミット | `2863e97` |

Unity の `InputField` / `TMP_InputField` の意味論を、「規則は純関数、状態はハッシュ対象の `UIInputFieldComponent`」の形で持つ。
IME とクリップボードは sim の外に置く。理由は、sim が外部の値（OS のクリップボード、IME の未確定文字列）を読むと `.rep` で再現できないからである（ADR-044 決定 10）。

## 1. 型と定数

### 1.1 `UIInputFieldComponent`（主な部分）

メンバー全体は [Components-UI.md](../../Core/Ecs/Components-UI.md) にある。編集で書き換わる状態:

| メンバー | 型 | 意味 |
|---|---|---|
| `text` | `char[kInputFieldTextBytes]`（256） | 内容（UTF-8）。ハッシュ対象 |
| `originalText` | 同 | 編集開始時の `text`。Escape で戻す |
| `caret` / `selectionAnchor` | `int32_t` | コードポイント位置。同じ値なら選択なし |
| `characterLimit` | `int32_t` | コードポイント数の上限。0 = 無制限（255 バイトの上限は常に効く） |
| `contentType` / `lineType` | `int32_t` | `kInputContentStandard` / `Integer` / `Decimal` / `Alphanumeric` / `Password`（0〜4）、`kInputLineSingle` / `kInputLineMultiSubmit` / `kInputLineMultiNewline`（0〜2） |
| `repeatKey` / `repeatTicks` | `int32_t` | キーリピート中の VK と押し続けた Tick 数 |
| `idleTicks` | `int32_t` | 最後の編集・キャレット移動からの Tick 数。点滅の位相 |
| `editing` / `readOnly` / `restoreOnEscape` | `bool` | 編集中 / 編集を受けない / Escape で元へ戻す |

### 1.2 定数（`UIInputField.h`）

| 定数 | 値 | 意味 |
|---|---|---|
| `kMaxTextBytes` | `kInputFieldTextBytes - 1`（255 バイト） | 内容の上限。終端の 0 を必ず残す |
| `kCaretBlinkTicks` | 30 Tick | 見える / 見えないの切り替え間隔（0.5 秒） |
| `kKeyRepeatDelayTicks` | 30 Tick | 押してからリピートが始まるまで（仮置き） |
| `kKeyRepeatIntervalTicks` | 3 Tick | リピートの間隔（仮置き） |
| `kMaxCharsPerTick`（`.cpp` 内） | 8 | `InputSnapshot::chars` の長さ。1 Tick に読む文字の上限 |
| `kBlinkCycleTicks`（`.cpp` 内） | `kCaretBlinkTicks * 2` = 60 Tick | `idleTicks` の循環周期 |
| `kSentinel`（`.cpp` 内） | `'\x01'` | 表示用文字列の末尾に足す組版の番兵 |

`kVkBack`、`kVkReturn`、`kVkShift`、`kVkControl`、`kVkMenu`（Alt）、`kVkEscape`、`kVkEnd`、`kVkHome`、`kVkLeft`、`kVkUp`、`kVkRight`、`kVkDown`、`kVkDelete` は Win32 の VK 値（`windows.h` を引かないため定数で持つ）。

### 1.3 補助の型

| 型 | 内容 |
|---|---|
| `TickOutcome` | `textChanged`（`OnValueChanged`）、`submitted`（`OnSubmit`）、`ended`（`OnEndEdit`）、`copied` |
| `EditContext` | `frame`（上下キーの配置用）、`pointerIndex`（マウスで指した文字境界。負 = 動かさない）、`pointerKeepAnchor`（ドラッグ・Shift+クリック）、`copyOut` |
| `TextFrame` | 配置の入力の束。`style`、`fontScale`、`rectW/H`、`align`、`advance`（`AdvanceSource`）、`scratch` |
| `View` | `caretX/Y`、`lineH`、`scrollX/Y`、`align`、`selection`（行ごとの `ViewRect`） |
| `ComposedField` | IME の未確定文字を差し込んだコピー（`field`、`start`、`end`）。描画専用 |

## 2. 不変条件

- **`text` の 256 バイトは終端より後ろも全部ハッシュに畳まれる。** 書き込みは `AssignText` か `ApplyEditTick`（内部の `Splice`）を通し、終端より後ろを 0 にする。`Normalize` が毎 Tick の頭で `text` / `originalText` の終端より後ろを 0 にし、`caret` / `selectionAnchor` を `[0, 文字数]` へ収める（Inspector・JSON・スクリプトの書いた範囲外の値や残骸で壊れた状態から始めない）。
- UTF-8 は多バイトの途中で切らない（`AssignText`、`Splice`、`BuildComposedField`）。
- **`kVkReturn` などの制御文字は `InputSnapshot::chars` に載らない**（`Input.cpp`）。改行は Enter のエッジか貼り付けの `'\n'` から来る。

## 3. 編集の流れ

### 3.1 `uiinput::Update`

```cpp
void Update(World& world, const InputSnapshot& in, uiinteract::TickEvents& events, UIInteractionState& state);
```

`uiwidgets::Update` の最初に呼ばれる。全 InputField を `entity.index` 昇順に 1 Tick 進める（走査順に依らないキー）。

```mermaid
flowchart TD
    A["各 InputField<br>index 昇順"] --> U{"usable<br>Active かつ hidden でなく<br>interactable"}
    U --> E{"editing"}
    E -->|"はい"| C{"使えない<br>または focused != 自分<br>または 他を押した"}
    C -->|"はい"| EN["EndEdit<br>events.endEdited = e"]
    C -->|"いいえ"| M["マウスと上下キーの配置を作る<br>ApplyEditTick"]
    E -->|"いいえ"| S{"usable かつ<br>pressBegan == e<br>または submitTarget == e"}
    S -->|"はい"| B["BeginEdit<br>focused = e<br>マウスなら押した位置へキャレット<br>開始 Tick は何も読まない"]
    M --> R["textChanged なら state.changed<br>submitted と ended を events へ<br>ended なら events.cancel を落とす"]
```

- 終了条件: `!usable`、`state.focused != e`、`events.pointerPressEdge && events.pressBegan != e`（空き地を押した場合も含む）。`EndEdit` して `events.endEdited = e`。
- 開始条件: `events.pressBegan == e`（マウス）または `events.submitTarget == e`（Submit）。**開始した Tick は何も読まない**（Submit を押した Enter / Space や、押下と同時の文字を編集に流さない）。マウスで始めたときは、`BuildTextFrame` で文字の要素の配置を作り、編集の前のスクロール 0 の見た目（`editing = false` のコピー）で押した位置へキャレットを置く。Submit で始めたときは `BeginEdit` のまま（末尾）。
- 配置（レイアウトの解決 + 組版）が要るのは、ポインタで動かす Tick（`began` / `dragging`）と上下キーを読む Tick だけ。`dragging` は `!began && state.pressed == e && MouseDown(0)`。
- `began || dragging` のとき `ctx.pointerIndex = IndexAtPoint(...)`、`ctx.pointerKeepAnchor = dragging || Shift`。
- コピーされた文字列は `events.clipboardOut` に入る。
- `Escape`（または `UINavCancel`）を InputField が受けたとき（`r.ended`）は `events.cancel = false` にし、開いた Dropdown を巻き添えで閉じない。

`Evaluate` は編集中の InputField があると `UINav*` / `UINavSubmit` をフォーカス移動・クリックへ流さない（`EditingField`）。

### 3.2 `ApplyEditTick`

```cpp
TickOutcome ApplyEditTick(UIInputFieldComponent& f, const InputSnapshot& in, const uint8_t keyEdges[32],
                          bool cancelPressed, const EditContext& ctx = EditContext{});
```

入力 → 処理 → 出力。編集中の 1 Tick は次の順に読む。

| 段 | 内容 |
|---|---|
| 0 | マウス: `ctx.pointerIndex >= 0` なら `caret = clamp(pointerIndex)`。`pointerKeepAnchor` でなければ `selectionAnchor = caret` |
| 0' | Ctrl（Alt を押していなければ。Alt も押していれば AltGr の文字入力）+ A（全選択）/ C / X。選択があり `Password` でないとき `copyOut` へ選択範囲を書く（切り取りは削除より前の文字列）。`wantCut && !readOnly` で選択を削除 |
| 1 | 文字: `min(in.charCount, 8)` 個。`readOnly` は受けない。片割れのサロゲート（0xD800〜0xDFFF）は捨てる。1 つずつ `InsertCodePoint` |
| 2 | 移動と削除: 編集キー（`kVkBack`、`kVkDelete`、`kVkLeft`、`kVkRight`、`kVkUp`、`kVkDown`、`kVkHome`、`kVkEnd`）のエッジで `ApplyKey`。リピートは下の式 |
| 3 | Escape（`cancelPressed` または `kVkEscape` のエッジ）: `restoreOnEscape` なら `originalText` へ戻して末尾へ。`EndEdit`、`ended = true`、`textChanged = (before != after)`。**ここで返る** |
| 4 | Enter: `kInputLineMultiNewline` なら `'\n'` を挿入（`readOnly` を除く）。それ以外は `EndEdit`、`submitted = true`、`ended = true`。**ここで返る** |

最後に `idleTicks = (acted || textChanged || moved) ? 0 : (idleTicks + 1) % kBlinkCycleTicks`。編集・キャレットの移動で 0 へ戻り（見える側から始まる）、あとは 1 Tick ずつ進む。

#### キーリピート

押した Tick に 1 回発火し、`kKeyRepeatDelayTicks`（30）後から `kKeyRepeatIntervalTicks`（3）ごとに発火する。

```text
repeatTicks += 1                       (押し続けている間)
repeatTicks >= 30 かつ (repeatTicks - 30) % 3 == 0  → ApplyKey を発火
repeatTicks >= 33 → repeatTicks -= 3   (位相を保ったまま有界にする)
```

リピートできるキーは Back、Delete、← → ↑ ↓（`IsRepeatable`）。Home / End は 1 回だけで、押すと `repeatKey = 0`。リピート中のキーは最後に押したもの。離すと止まる。

#### `InsertCodePoint` と受け付けの規則

1. `Normalize` し、選択を消した後の文字列 `after` を作る。
2. `Accepts(f, cp, at, after)`:
   - `'\n'`: `lineType != kInputLineSingle` かつ `contentType` が標準 / パスワードのときだけ。
   - 制御文字（`< 0x20`、`0x7F`）と `> 0x10FFFF` は不可。
   - `Integer` / `Decimal`: `'-'` は先頭（`at == 0`）にだけ。既にある先頭の `'-'` の前へは何も入れない（入れると `'-'` が途中へ押し出される）。数字は可。`Decimal` は `'.'` を `after` に `'.'` が無いときだけ。
   - `Alphanumeric`: `[0-9A-Za-z]` のみ。標準 / パスワードは何でも可。
3. `characterLimit > 0` なら `CodePointCount(after) + 1 <= characterLimit`。
4. `Splice` で 255 バイト（`kMaxTextBytes`）に収まるときだけ書く。収まらなければ `false` で何も変えない。
5. `caret = selectionAnchor = at + 1`。

#### `ApplyKey`

- Back / Delete: 選択があれば削除、なければ 1 コードポイント削除。`readOnly` は不可。
- ←: 選択があって Shift なしなら選択の先頭へ畳む（Unity と同じ）。そうでなければ `caret - 1`。→ も対称。Shift なら `selectionAnchor` を残す。
- ↑ / ↓: `frame` が無い、または 1 行の欄なら何もしない。`IndexVertical` で動かす。
- Home / End: `'\n'` で区切った論理行の先頭 / 末尾（1 行の欄は全体）。

### 3.3 `uiwidgets::Update` / TickRunner との関係

| 項目 | 内容 |
|---|---|
| 呼び出し元 | `uiwidgets::Update` の最初（Dropdown より前） |
| `TickEvents` へ書く | `submitted`、`endEdited`、`clipboardOut`、`cancel`（落とす） |
| `UIInteractionState` へ書く | `changed`（`textChanged` のとき）、`focused`（開始時） |
| スクリプトメッセージ | `UIEvents` の `kUIEventValueChanged` / `kUIEventSubmit` / `kUIEventEndEdit`（[入力とイベント.md](入力とイベント.md) §6） |

## 4. 表示と配置

### 4.1 表示用の文字列

`BuildDisplayText(f, out)`: `Password` は文字数ぶんの `'*'`、それ以外は `text`。末尾に組版の番兵 `'\x01'`（幅 0）を 1 つ足す。`text` が `'\n'` で終わるとき、最後の空行を組版が行として数える（キャレットの置き場になる）ためである。

`DisplayStyle(authored)`: 書式から `richText = false`、`autoSize = false`、`overflow = 0` にする（キャレット位置が文字列と 1 対 1 でなくなるため）。太字・字間・行間・フォントはそのまま。

### 4.2 `LayoutView`

```cpp
void LayoutView(const UIInputFieldComponent& f, const std::string& display, const UITextStyleComponent& style,
                float fontScale, float rectW, float rectH, int32_t align, const uitext::AdvanceSource& advance,
                uitext::ShapedText& scratch, View& out);
```

描画（`PushInputFieldText`）とマウスのクリック位置の換算（`IndexAtPoint`、`IndexVertical`）が同じ内部関数 `Place` を引く。`advance` は sim なら `SimAdvanceSource`、描画なら `RenderAdvanceSource`。

`Place` の手順:

1. `uitext::ShapeStyled(display, fontScale, style, multi, rectW, rectH, align, advance, scratch)`。`multi = lineType != kInputLineSingle`（複数行のとき折り返す）。
2. 1 行で矩形より長い文字（`size.w > rectW`）を中央 / 右寄せにすると、はみ出した側の頭が矩形の外へ出る。この場合は左寄せ（複数行で矩形より高い場合は上寄せ）にして組み直す。
3. `BuildPoints`: 本文のコードポイントと組版のグリフ列を順に突き合わせ、文字境界ごとの位置 `Point{ x, xEnd, line, newline }`（`n + 1` 個。最後は末尾）を作る。
4. `caretX` / `caretY`: `pts[caret]` の `x` と、その行の `y`。`lineH = kLineH * scratch.fontScale`。
5. 編集中なら、選択を行ごとの矩形にまとめる（同じ行は 1 枚に繋ぐ）。
6. スクロール量（状態を持たない純関数）:

```text
複数行:  scrollY = max(0, caretY + lineH - rectH)
1 行:    scrollX = max(0, caretX + max(caretWidth, 0) - rectW)
```

1 行は「キャレットが見える最小の左ずらし」、複数行は「キャレットの行が見える最小の上ずらし」。編集中でなければ 0。

### 4.3 マウスの換算

- `IndexAtPoint(f, frame, x, y)`: ポインタ位置（文字の要素の矩形の左上が原点）に最も近い文字境界。編集中はキャレットに追従した今のスクロール量を足して引く（見えているとおりの位置を指せる）。まず `y` から行を選ぶ（上端が `py` 以下の最後の行）。次に `NearestBoundary` で、その行の中で `x` に最も近い境界（同じ距離なら小さい添字）。矩形の外でも最も近い境界を返す（ドラッグで欄の外へ出てもキャレットが追う）。
- `IndexVertical(f, frame, dir)`: 現在の行の `±1` 行の、同じ `x` に最も近い境界。先頭の行の上は 0、最後の行の下は末尾（Unity と同じ）。
- 折り返しの行末の境界は、次の行の頭と同じ添字になる（Unity は行末側、ADR-044 の既知の制限）。
- `PointerInElement`（[ウィジェット.md](ウィジェット.md) §3）が、文字の要素の矩形の中でのポインタ位置を返す。回転・スケールは外す。

### 4.4 描画の側（`UIRenderer::PushInputFieldText`）

| 項目 | 内容 |
|---|---|
| 呼び出し元 | `UIRenderer::Render`。`VisualOverride` の `kVisInputText` が付いた kind 1 の要素 |
| 文字の書体 | `DisplayStyle(authoredStyle)`、`RenderAdvanceSource(style.font, DefaultFace())` |
| 描くもの | 選択（`selectionColor`、行ごと）→ 文字（`PushStyledText`）→ 未確定の下線 → キャレット（`CaretVisible` かつ `caretWidth > 0`、`caretColor`） |
| クリップ | 回転・スケールなし: シザーを欄の矩形で切る。あり: 変換前の座標で四角形ごと切る（`localClipOn_`、`uirender::ClipQuad`） |
| 点滅 | `idleTicks`（ハッシュ対象、60 Tick で循環）から導く。`CaretVisible` = `editing && (max(idleTicks, 0) / 30) % 2 == 0`。スクリーンショットが決定的になる |
| 警告 | `font 0` で既定フォントに表が無く TTF で描くとき（`InputFieldAdvanceMismatch`）、要素ごとにセッションで 1 回 WARN |

## 5. IME

### 5.1 全体の流れ

IME の未確定文字列は **Platform が保持し、描画にだけ渡す**。`text`、`.rep`、sim には入らない。確定した文字は既存の `WM_CHAR` の経路で `InputSnapshot::chars` へ載る。

```mermaid
sequenceDiagram
    participant OS as "Windows IME"
    participant IN as "Input (Platform)"
    participant EL as "EngineLoop"
    participant SIM as "sim (uiinput)"
    participant RD as "UIRenderer"
    EL->>IN: "SetTextInputActive(前フレーム末に編集中 かつ ゲームがキーボードを持つ)"
    EL->>IN: "SetImeEnabled(編集中 または ImGui の文字入力)"
    OS->>IN: "WM_IME_COMPOSITION 未確定"
    IN->>IN: "SetImeComposition UTF-16 を UTF-8 に"
    OS->>IN: "GCS_RESULTSTR 確定"
    IN->>IN: "DefWindowProc が WM_CHAR にして chars へ"
    EL->>RD: "SetImeComposition(utf8, cursorCp)"
    RD->>RD: "BuildComposedField で差し込んだコピーを組版"
    RD-->>EL: "TakeImeAnchor 次フレーム頭"
    EL->>IN: "SetImeAnchor(クライアント px)"
    IN->>OS: "ImmSetCompositionWindow と ImmSetCandidateWindow"
    IN->>SIM: "chars は InputSnapshot 経由"
```

### 5.2 Platform（`Input.cpp`）

| メッセージ | 処理 |
|---|---|
| `WM_IME_STARTCOMPOSITION` | `textInputActive_` のとき `imeComposing_ = true`。`DefWindowProc` へ渡さない（OS が未確定を重ねて描かない） |
| `WM_IME_COMPOSITION` | `GCS_COMPSTR`（またはカーソルだけの変化）で `ImmGetCompositionStringW` から未確定と `GCS_CURSORPOS` を読み `SetImeComposition`。`GCS_RESULTSTR` があれば `DefWindowProcW` へ渡し、確定文字列を `WM_IME_CHAR` → `WM_CHAR` にさせる（ここで積むと二重になる） |
| `WM_IME_ENDCOMPOSITION` | 未確定を空にする |
| `WM_KILLFOCUS` | 未確定を空にし、全キーを解除する |
| `WM_CHAR` | 制御文字とサロゲートは積まない。`0x16`（Ctrl+V）は `textInputActive_` のときだけクリップボードを読んで `PushPastedText` で文字キューへ積む |

- `SetImeComposition(utf16, len, cursorUnits)`: UTF-16（上限 `kImeMaxUnits` = 256 単位）を UTF-8 へ変換する。サロゲートペアは 1 コードポイントへ、片割れは U+FFFD へ置換する。`cursorUnits`（UTF-16 の位置）はコードポイント数 `imeCursorCp_` へ換算する。
- `SetImeEnabled(hwnd, enabled)`: `false` なら入力コンテキストを外す（`ImmAssociateContext(h, nullptr)`）。IME が ON のままでも WASD などは `WM_KEYDOWN` でそのまま届く。
- `SetImeAnchor(hwnd, rect)`: `ImmSetCompositionWindow`（`CFS_POINT`）と `ImmSetCandidateWindow`（`CFS_EXCLUDE`、未確定の真下）。前回と同じなら何もしない。

### 5.3 EngineLoop の配線

`EngineLoop.cpp` の 1 Frame の頭（Platform のメッセージ処理の前）:

1. `gameTextInput = uiEditingAtFrameEnd && gameOwnsKeyboard`。前フレーム末に編集中の InputField があり、ゲームがキーボードを持つ（エディタで ImGui の文字入力欄が使っている間は持たない）。
2. `input.SetTextInputActive(gameTextInput)`、`ImGuiSetGameOwnsIme(gameTextInput)`、`input.SetImeEnabled(hwnd, uiEditingAtFrameEnd || !gameOwnsKeyboard)`。
3. `uiRenderer.TakeImeAnchor()` を読み、有効なら RT の px をクライアント px へ（エディタは GameView の矩形へ、Runtime はクライアント全体）換算して `SetImeAnchor`。
4. `window.PumpMessages()` の後で `uiRenderer.SetImeComposition(input.ImeCompositionUtf8(), input.ImeCompositionCursor())`。
5. Frame 末（Tick のループの後）: `uiEditingAtFrameEnd = uiinput::AnyEditing(world)`。

`AnyEditing` は Active で hidden でない編集中の InputField が 1 つでもあるか。読むだけで World を書かない。

### 5.4 未確定文字の差し込み（`BuildComposedField`）

```cpp
bool BuildComposedField(const UIInputFieldComponent& f, const char* compUtf8, int32_t compCursorCp, ComposedField& out);
```

- 入力: 本文、未確定文字列（UTF-8）、未確定の中のカーソル（コードポイント数）。
- 処理: 本文のコピーを作り、選択範囲があれば確定のときと同じく置き換え、キャレット位置（選択の先頭 `a`）へ未確定を差し込む。`roomBytes = kMaxTextBytes - (len - 選択のバイト数)` と `roomCps`（`characterLimit` から）に収まる分だけ、1 コードポイントずつ取る。取れた分は 0 なら `false`。
- 出力: `out.field`（`caret = selectionAnchor = a + clamp(compCursorCp, 0, takeCps)`）、`out.start = a`、`out.end = a + takeCps`。`text` は変えない。

`PushInputFieldText` はこれを `LayoutView` に通して組む。未確定の範囲は、`out.start` から `out.end` を選択に見立てた `LayoutView` の `selection` 矩形で求め、行高の 7%（最低 1 px）の下線を引く（`underlineH = max(1, round(lineH · canvasScale · 0.07))`）。ADR-044 の既知の制限どおり、IME の文節ごとの強調は無く、下線は未確定の全体に 1 本である。
空欄で IME の変換を始めたとき、sim の `text` は空のままなのでプレースホルダが残り、未確定文字と重なる。これを防ぐため `CollectComposingPlaceholders` が、変換中の欄のプレースホルダを描かない。

候補窓の位置（`ImeAnchor`）: 変換中は未確定の範囲のうちカーソルの行（`r.y == view.caretY`）の `x0` / `x1`、そうでなければキャレット位置。`x = originX + x0·canvasScale`、`y = originY + caretY·canvasScale`、`w = (x1 - x0)·canvasScale`、`h = lineH·canvasScale`。回転・スケールのある欄は、描いたキャレットと同じ変換に通した位置（`uirender::XformRectBounds`）。`imeTarget` が偽の描画（シーンビューの UI 板）は、未確定の差し込みも `imeAnchor_` の上書きもしない。

## 6. クリップボード

| 方向 | 経路 |
|---|---|
| 貼り付け | Platform が Ctrl+V の `WM_CHAR`（0x16）でクリップボードを読み、**文字キューへ積む**（打鍵と同じ経路で `InputSnapshot` → `.rep` に載る）。門は `textInputActive_`（前フレーム末に編集中、かつゲームがキーボードを持つ）。入力欄の無いゲームで Ctrl+V を押すだけで、クリップボードが `.rep` とネットへ流れないようにするため（ADR-044） |
| コピー / 切り取り | sim が `ApplyEditTick` の `copyOut` → `TickEvents::clipboardOut` → `TickRunner` が `ctx.uiClipboardOut` へ → `EngineLoop` が Frame 末に `Input::WriteClipboardText` で書く。パスワードはコピーも切り取りもしない |

`TickRunner` は `!ts.resim` のときだけ `uiClipboardOut` を渡す（再シム、シークなどで過去の Tick をなぞり直す出力は捨てる）。`EngineLoop` は人が操作している実行（`!verifying`、`!netEnabled`、`!clientEnabled`、`!IsCaptureRun()`、`GameOwnsKeyboard()`）だけクリップボードへ書く。

## 7. スクリプトからの入口

| 関数 | 内容 |
|---|---|
| `SetText(world, e, utf8)` | ABI の `SetInputText`。`characterLimit` と 255 バイトで切り詰め（多バイトの途中で切らない）、終端より後ろを 0 にし、`caret` と `selectionAnchor` を末尾へ、`idleTicks = 0`。`editing` と `originalText` は触らず、`state.changed` も立てない（書いたスクリプト自身が結果を知っている）。`OnValueChanged` は出さない |
| `FirstEditing(world)` | 編集中（Active、hidden でない）の InputField のうち `entity.index` 最小。ABI の `UIEditingInput` |
| `EditingField(world, focused)` | フォーカス中の `focused` が編集中の InputField ならそれ。`Evaluate` が `UINav*` を止める条件 |

C# のラッパーは Get と `UIEditingInput` だけで、`SetInputText`（ハッシュ対象への書き込み）は C# レーンに出さない（ADR-044 決定 11）。

## 8. 前提と落とし穴

- **sim から呼ぶ関数は整数と四則だけ**（`BuildDisplayText` 以外の編集系と `LayoutView` の sim 側の呼び出し）。組版は `uitext::Shape` を同じ送り幅の出どころで呼ぶ。
- **クリック位置のずれ（R10）。** 既定フォントに表が無く、TTF で描く構成で `UITextStyle.font` が 0 の欄は、マウスのクリック位置が描画された字とずれる（欄の左端から離れるほど大きい）。sim は `SimAdvanceSource`（表 / 固定メトリクス）、描画は実フォントの導出送り幅で測るためである。作る経路（`--ui-demo`、Create > UI > Input Field）はフォントアセットを入れる。WARN と Inspector の注意で知らせるだけで、ずれは残る。[テキスト組版.md](テキスト組版.md) §6。
- **IME の未確定文字列は sim に入らない。** 確定した文字が入力として記録される。
- **エディタでは ImGui の入力欄に打っている間も、ゲームの sim にキーのエッジ（Ctrl+A、Delete、矢印）が届く**（ADR-044 の既知の制限 R9）。編集中の GameView の InputField が巻き込まれて書き換わる。
- サロゲートペア（絵文字）の入力は未対応。IME はすべての `contentType` で有効で、整数欄で確定した全角文字は受け付けの規則で捨てられる。
- `text` を書く新しい経路を足すときは、必ず `AssignText` か `Splice` を通す（ハッシュが終端より後ろまで畳むため）。

## 9. テスト

[`UIInputFieldSelfTest.cpp`](../../../../../src/Engine/Engine/UI/UIInputFieldSelfTest.cpp) の 1 Tick は `TickRunner` と同じ順（アクション評価 → `Evaluate` → `Update`）で回す。

| 区画 | 固定している性質 |
|---|---|
| (1) 登録 | ハッシュ対象 + UiAux、TypeId は末尾（104） |
| (2) 開始 | 押下で `editing`、`originalText = text`、キャレットは末尾、フォーカスを取る。開始 Tick の文字は読まない |
| (3)〜(4) | 挿入、`changed`、選択の置き換え、Back / Delete / ← / → / Home / End |
| (5) | キーリピート: 押した Tick に 1 回、30 Tick 後から 3 Tick ごと。離すと止まる |
| (6)〜(8) | Enter / Escape、内容の種類、文字数の上限と 255 バイト |
| (9) | 尾部ゼロ: 編集・Escape での復元・`AssignText` のどれの後でも、終端より後ろは全部 0 |
| (10)〜(12) | 編集中の Space は文字で、ナビ・クリップが起きない。フォーカス中の Submit で始まる。終了条件（他を押す、フォーカス移動、空き地を押す） |
| (13)〜(14) | 読み取り専用はキャレットだけ動く。`text` はハッシュに載り、同じ入力列は同じハッシュ |
| (15) | キャレット位置は組版（`Measure`）の幅と一致し、スクロールは「キャレットが見える最小」 |
| (17) マウス | 押した位置 → キャレット。ドラッグ選択、Shift+クリック、Shift+矢印 |
| (19)〜(21) | Ctrl+A / C / X（コピーの値は `TickEvents::clipboardOut`）、複数行（行と列、上下キー、Enter の 2 種）、貼り付け（BMP の可視文字と改行だけ、CRLF は 1 つ、サロゲートは捨てる） |
| IME（M111m） | 変換中の文字は表示専用で sim に入らない。取り込みの変換・`Input` の状態・差し込みの規則 |
| Create 構成 | プレハブ往復で `EntityRef` が付け替わる。フォントアセットを渡すと Text と Placeholder の `UITextStyle.font` に入り、渡さなければ 0 |

[`UIEventsSelfTest.cpp`](../../../../../src/Engine/Engine/UI/UIEventsSelfTest.cpp) の (3) が `GetInputText` / `SetInputText` / `UIEditingInput`（ABI v38）を固定する。
(16)(17) のように番号が重複・前後している区画があるが、ソースの番号のまま書いた。テストは本作業では実行していない。

## 10. 関連

- [README.md](README.md)、[入力とイベント.md](入力とイベント.md)、[ウィジェット.md](ウィジェット.md)、[テキスト組版.md](テキスト組版.md)、[描画.md](描画.md)
- [Platform](../../Platform/README.md)（`Input`）、[Loop](../Loop/README.md)（`EngineLoop`、`TickRunner`）
- [Components-UI.md](../../Core/Ecs/Components-UI.md)
- [ADR-044](../../../../adr/ADR-044-ugui-editing-text-events.md)、[docs/ui-authoring.md](../../../../ui-authoring.md)
