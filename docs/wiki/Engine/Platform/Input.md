# Input — OS の入力から 1 Tick 分の `InputSnapshot` へ

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Input.h`](../../../../src/Engine/Platform/Input.h)、[`Input.cpp`](../../../../src/Engine/Platform/Input.cpp) |
| 層 | Platform |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §5.3（Frame and Tick Phases）、§11.2、§11.3（Replay Consistency Test） |
| 確認したコミット | `2863e97` |

## 1. 役割

`Input` は Win32 のメッセージ（キー、マウス、Raw Input、文字、IME）を Frame の間に溜め、Frame の頭で 1 枚の `InputSnapshot` に写す。`InputSnapshot` は 1 Tick 分の入力で、そのビット列がそのまま `.rep` に保存され、ハッシュされる。

受け持たないこと:

- アクション名・軸への変換と先行入力 → [InputActions.md](InputActions.md)
- 固定 Tick のループ、Frame と Tick の対応づけ → `src/Engine/Engine/Loop/`（`EngineLoop.cpp`、`TickRunner.cpp`）
- 入力の記録と再生 → `src/Engine/Engine/Replay/`

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`Input.h`](../../../../src/Engine/Platform/Input.h) | `kMaxPlayers`、`InputSurface`、`InputRect`、`InputSnapshot`、`Input`、`SynthLaneInput`、`PointerDeltaCarry` |
| [`Input.cpp`](../../../../src/Engine/Platform/Input.cpp) | メッセージの取り込み、スナップショットの作成、IME、クリップボード、振動、カーソルロック、合成入力 |

テストは [`InputActionsSelfTest.cpp`](../../../../src/Engine/Platform/InputActionsSelfTest.cpp) にまとめて入っている（§9）。

## 3. 全体図

Frame（描画 1 回）と Tick（固定 60 Hz のシミュレーション 1 回）の境界を示す。`Input` の内部状態は Frame 側、`ctx.inputs` から先は Tick 側である。

```mermaid
flowchart LR
    OS["Win32 メッセージ<br>WM_KEYDOWN / WM_INPUT / WM_CHAR ..."] --> HM["Input::HandleMessage<br>(PumpMessages の中)"]
    HM --> ST["Input の内部状態<br>keys_ / buttons_ / wheelAccum_<br>mouseDeltaX_ / chars_"]
    XI["XInputGetState"] --> CS
    ST --> CS["Input::CaptureSnapshot<br>(Frame 頭、レーンごと)"]
    CS --> FIX["AddTo / MaskMouseOutside<br>RebaseSurfaceToArea / MaskKeyboard"]
    FIX --> CTX["ctx.inputs[kMaxPlayers]"]
    CTX --> REP["記録 / verify / 合成入力の置換"]
    REP --> TICK["Tick 0..N 本<br>TickRunner: InputActions::Evaluate"]
    TICK --> CLR["Tick 後: chars 消去<br>ClearAfterTick / ConsumeChars"]
    CLR --> END1["Frame 末: PointerDeltaCarry::EndFrame"]
```

## 4. 主要な型

### `kMaxPlayers`

`inline constexpr uint32_t kMaxPlayers = 4;` 入力レーンの上限。XInput のスロット数がそのまま上限になっている。`.rep` の playerCount、`EngineContext::inputs`、TimeTravel のリング、`PlayerInputComponent` が同じ定数を使う。★増やすと SimSnapshot の blob レイアウトと TimeTravel の 1 エントリ長が変わり、`kSimSnapshotVersion` を上げる必要がある。

### `InputSurface`

このフレームのゲーム面の寸法（実 px）。

| メンバー | 型 | 意味 |
|---|---|---|
| `w` | `int32_t` | ゲーム面の幅。Runtime ではバックバッファの幅 |
| `h` | `int32_t` | ゲーム面の高さ |

`w`/`h` が 0 以下なら「未確定」で、`CaptureSnapshot` は面の寸法欄を 0 のままにする。★ここでキャンバス座標へ正規化してはいけない。キャンバスは複数あり倍率がそれぞれ違うため、換算は sim 側の `uilayout::CanvasOfInput` が行う。

### `InputRect`

ゲームがクリックを受け取ってよい範囲（メインウィンドウのクライアント px）。エディタの Game ビューの画像を表す。

| メンバー | 型 | 意味 |
|---|---|---|
| `x`, `y` | `int32_t` | 左上 |
| `w`, `h` | `int32_t` | 大きさ。0 以下は「どこも受け取らない」 |

`Contains` は右端と下端を含まない半開区間で判定する。隣り合う矩形で 1 px を二重に取らないためである。

### `InputSnapshot`

1 Tick 分の入力。リプレイ記録の最小単位（spec 11.3）。POD で、`static_assert(sizeof(InputSnapshot) == 112)` でサイズを固定している。

| メンバー | 型 | 意味 |
|---|---|---|
| `keys` | `uint8_t[32]` | VK コード 256 ビットのビットセット |
| `mouseX`, `mouseY` | `int32_t` | マウス位置（クライアント px）。`WM_MOUSEMOVE` が正本 |
| `mouseDeltaX`, `mouseDeltaY` | `int32_t` | `WM_INPUT`（Raw Input）の生カウント。位置の差分ではない |
| `wheelDelta` | `int32_t` | この Tick へ渡すホイール量（`WHEEL_DELTA` = 120 単位） |
| `mouseButtons` | `uint8_t` | bit0:L bit1:R bit2:M bit3:X1 bit4:X2 |
| `pad` | `uint8_t[3]` | 明示パディング |
| `padButtons` | `uint16_t` | `XINPUT_GAMEPAD_*` のビットマスク |
| `padLeftTrigger`, `padRightTrigger` | `uint8_t` | 0..255 |
| `padLX`, `padLY`, `padRX`, `padRY` | `int16_t` | スティック（-32768..32767） |
| `padConnected` | `uint8_t` | 0 = 未接続、1 = 接続 |
| `pad2` | `uint8_t[3]` | 明示パディング |
| `mouseSurfX`, `mouseSurfY` | `float` | ゲーム面 px のマウス位置。レーン 0 だけ |
| `surfW`, `surfH` | `int32_t` | ゲーム面の寸法。0 は未確定。レーン 0 だけ |
| `chars` | `uint16_t[8]` | この Tick が消費する `WM_CHAR` の UTF-16 コード単位。レーン 0 だけ |
| `charCount` | `uint8_t` | 0..8 |
| `pad3` | `uint8_t[7]` | 明示パディング |

不変条件:

- パディングと `chars[charCount..]` は必ず 0 にする。`.rep` とハッシュに未初期化バイトを載せないためである。
- ★レイアウトを変えたら `kReplayFileVersion`、`kSimSnapshotVersion`、`kNetProtoVersion` を同時に上げる。3 つともこのビット列をそのまま持ち回る。
- ゲーム面を入力に載せる理由: 面の寸法はウィンドウの大きさという機種依存の値で、`UIElement` は `kComponentNoHash` なのでワールドハッシュに出ない。`.rep` に記録すれば、再生は窓の大きさに依らず一致する（ヘッダのコメント）。

便利関数 `KeyDown(vk)`、`MouseDown(button)`、`PadButton(mask)` はビットを読むだけである。

### 文字キューの定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kPasteMaxUnits` | 256 | 1 回の貼り付けで積む上限（UTF-16 単位）。8 文字ずつで 32 Tick |
| `kCharQueueCapacity` | `kPasteMaxUnits + 8` = 264 | 文字キューの容量 |
| `kImeMaxUnits` | 256 | 未確定の文字列の上限（UTF-16 単位） |

1 Tick 8 文字の上限は、60 Hz で 480 字/秒に当たる。

### `Input`

Win32 メッセージを溜める本体。`EngineLoop` が 1 つ持つ。

| メンバー | 型 | 意味 |
|---|---|---|
| `keys_` | `uint8_t[32]` | 押下中のキー |
| `mouseX_`, `mouseY_` | `int32_t` | 最後の `WM_MOUSEMOVE` の位置 |
| `wheelAccum_` | `int32_t` | ホイールの累積。`CaptureSnapshot`（レーン 0）で 0 に戻る |
| `mouseDeltaX_`, `mouseDeltaY_` | `int32_t` | `WM_INPUT` で積む生デルタ。`CaptureSnapshot` で 0 に戻る |
| `rawAbsX_`, `rawAbsY_` | `int32_t` | `MOUSE_MOVE_ABSOLUTE` の機器（RDP、タブレット）の前回の絶対値 |
| `rawAbsValid_` | `bool` | 上の基準が有効か |
| `cursorLocked_` | `bool` | カーソルロックの現状態。`ShowCursor` を二重に進めないため |
| `buttons_` | `uint8_t` | マウスボタン |
| `chars_` | `uint16_t[kCharQueueCapacity]` | `WM_CHAR` のキュー |
| `charCount_` | `uint16_t` | キューの長さ |
| `textInputActive_` | `bool` | ゲームが文字入力を受けているか（Ctrl+V と IME の可否） |
| `imeUtf8_`, `imeCursorCp_` | `std::string`, `int32_t` | 未確定の文字列と、その中のカーソル位置（コードポイント数） |
| `imeComposing_` | `bool` | 変換を受け持った間 |
| `imeEnabled_` | `bool` | IME の入力コンテキストを付けているか（既定 true） |
| `imeAnchorValid_`, `imeAnchor_` | `bool`, `InputRect` | 最後に IME へ送った候補窓の位置 |
| `lastVibLeft_`, `lastVibRight_` | `uint16_t` | 最後に送った振動の量子化値 |

### `PointerDeltaCarry`

生マウスデルタとホイールを「実際に回った Tick」へ 1 回だけ渡すための持ち越し。

| メンバー | 型 | 意味 |
|---|---|---|
| `dx`, `dy` | `int32_t` | 前の Frame で Tick に読まれなかった生デルタ |
| `wheel` | `int32_t` | 同じくホイール量 |

## 5. 主要な関数

### `Input::HandleMessage`

`bool HandleMessage(void* hwnd, uint32_t msg, uint64_t wparam, int64_t lparam, int64_t& result)`

`Win32Window` の MsgHandler として登録され、`PumpMessages` の中で呼ばれる。基本は内部状態を書き換えて `false`（消費しない）を返し、ImGui など他のハンドラにもメッセージを流す。

| メッセージ | 処理 |
|---|---|
| `WM_KEYDOWN` / `WM_SYSKEYDOWN` / `WM_KEYUP` / `WM_SYSKEYUP` | `SetKey` で `keys_` のビットを立てる / 落とす |
| `WM_MOUSEMOVE` | `mouseX_`, `mouseY_` を書く |
| `WM_INPUT` | `GetRawInputData` でマウスの生デルタを `mouseDeltaX_/Y_` に足す。`mouseX_/Y_` は触らない |
| `WM_*BUTTONDOWN/UP` | `buttons_` のビット |
| `WM_MOUSEWHEEL` | `wheelAccum_` に足す |
| `WM_CHAR` | 0x16（Ctrl+V）なら `textInputActive_` のときだけクリップボードを読んで `PushPastedText`。それ以外は制御文字とサロゲートを捨て、`chars_` に積む |
| `WM_IME_STARTCOMPOSITION` / `WM_IME_COMPOSITION` / `WM_IME_ENDCOMPOSITION` | `textInputActive_` か `imeComposing_` のときだけ受け持ち、`true` を返す |
| `WM_KILLFOCUS` | キー・ボタン・生デルタ・未確定を全部捨てる |

`WM_INPUT` で `MOUSE_MOVE_ABSOLUTE` が立つ機器は正規化された絶対座標（0..65535）を送る。前回値との差に画面幅を掛けて 65536 で割り、px 相当のデルタに直す。基準が無い初回は 0 にする（視点を跳ねさせない）。

`WM_KILLFOCUS` で全キーを解除する理由は、フォーカスを失っている間の KEYUP が届かず、押しっぱなしになるためである。生デルタを捨てるのは、裏で動かした分が復帰時に 1 Tick でまとめて入ると視点が飛ぶためである。

IME の確定文字列は `DefWindowProcW` に渡して `WM_CHAR` にさせる。ここで直接積むと二重になる。

### `Input::CaptureSnapshot`

`InputSnapshot CaptureSnapshot(uint32_t lane, const InputSurface& surface)`

- 入力: レーン番号、このフレームのゲーム面
- 処理: ゼロ初期化した `InputSnapshot` を作る。レーン 0 なら、キー、マウス、生デルタ、ホイール、ボタン、ゲーム面、文字キューの先頭 8 文字までを写す。全レーンで `XInputGetState(lane)` を読み、パッドを写す。
- 状態への書き込み: レーン 0 のとき `wheelAccum_`、`mouseDeltaX_`、`mouseDeltaY_` を 0 にする。文字キューは消費しない。
- 呼び出し元: `EngineLoop.cpp` のフレーム頭（`captureLanes` 本ぶん）。ネット中は 1 レーンだけ写す。

レーンの規約は次のとおり。

| レーン | 内容 |
|---|---|
| 0 | キーボード + マウス + XInput スロット 0 + ゲーム面 + 文字 |
| n > 0 | XInput スロット n だけ |

★ホイールの累積リセットはレーン 0 でしか行わない。レーンの数だけ呼ばれるので、どのレーンでも消費すると 2 人目以降でホイールが消える。ローカル 2P には物理パッドが 2 本要る。キーボードを分割しないのは、アクションマップがプロジェクト共有の 1 本だからである（ヘッダのコメント）。

### `Input::ConsumeChars`

`void ConsumeChars(uint8_t count)`

文字キューの先頭 `count` 個を捨て、残りを先頭へ詰め、空いた末尾を 0 に戻す。`EngineLoop` が Tick を 1 本回した後に、そのフレームで写した `charCount`（`liveCharsPending`）を渡して呼ぶ。スクラブ中も呼ぶ。

`CaptureSnapshot` で消費しない理由: `CaptureSnapshot` は毎フレーム呼ばれるので、そこで消すと Tick の回らないフレーム（fps が 60 を超えると過半）に打った文字が消える。全消去にしないのは、写した後にフレーム途中で届いた文字を巻き込まないためである。

### `Input::PushPastedText`

貼り付けた UTF-16 文字列を文字キューへ積む。CRLF と単独の CR は `'\n'` 1 つにし、改行以外の制御文字とサロゲートを捨てる。1 回に `kPasteMaxUnits` 文字まで。積んだ後は打鍵と同じ経路（1 Tick 8 文字ずつ）で `.rep` に載る。

### `Input::SetImeComposition` / `SetImeEnabled` / `SetImeAnchor`

| 関数 | 処理 |
|---|---|
| `SetImeComposition(text, length, cursorUnits)` | UTF-16 の未確定文字列を UTF-8 に変換して `imeUtf8_` に入れ、UTF-16 位置のカーソルをコードポイント数に直す。片割れのサロゲートは U+FFFD にする。`kImeMaxUnits` を超える分は捨てる |
| `SetImeEnabled(hwnd, enabled)` | 状態が変わるときだけ動く。無効にするときは未確定を `CPS_CANCEL` で捨て、`ImmAssociateContext(h, nullptr)` で入力コンテキストを外す。有効にするときは `ImmAssociateContextEx(..., IACE_DEFAULT)` |
| `SetImeAnchor(hwnd, rect)` | 前回と同じ位置なら何もしない。違えば `ImmSetCompositionWindow` と `ImmSetCandidateWindow`（`CFS_EXCLUDE` で未確定の範囲を避ける）を呼ぶ |

未確定の文字列は表示専用で、`InputSnapshot` にも `.rep` にも載らない。sim に入るのは確定した文字だけである。呼び出し元は `EngineLoop.cpp`（`SetTextInputActive`、`SetImeEnabled`、`SetImeAnchor` を毎フレーム呼ぶ）。

### 出力レーン: `ApplyVibration` / `ApplyCursorLock` / `WriteClipboardText`

| 関数 | 処理 |
|---|---|
| `ApplyVibration(left, right)` | 0..1 を 0..65535 に量子化し、前回と違うときだけ `XInputSetState(0, ...)` を呼ぶ。毎フレーム呼んでよい |
| `ApplyCursorLock(hwnd, locked, area)` | ロック中は毎フレーム `ClipCursor` の矩形と `SetCursorPos`（矩形の中央）を打ち直す。`ShowCursor` は状態が変わったときだけ 1 回呼ぶ |
| `WriteClipboardText(hwnd, utf8)` | UTF-8 を UTF-16 にして `CF_UNICODETEXT` で書く。成功後はメモリの所有権がクリップボードへ移る |

どれも sim から状態を読み返す口を持たない。★`ShowCursor` は内部カウンタなので、同じ向きに 2 回呼ぶとカーソルが戻らなくなる。★`ClipCursor` はスクリーン座標なので、ウィンドウを動かすと前の矩形が無関係な場所に残る。だから毎フレーム打ち直す。中央へ戻すのは、エディタで `MaskMouseOutside` が位置でクリックを選り分けるため、端に張り付くと 1 px の誤差でクリックが捨てられうるからである。

### `Input::AttachRawInput`

ウィンドウ生成後に 1 回呼ぶ（`EngineLoop.cpp`）。`RAWINPUTDEVICE` に Usage Page 0x01 / Usage 0x02（マウス）、`dwFlags = 0` で登録する。★`RIDEV_NOLEGACY` を付けない。付けると `WM_MOUSEMOVE` とボタンのメッセージが止まり、ImGui とエディタのヒットテストが動かなくなる。`RIDEV_INPUTSINK` も付けない。登録に失敗してもデルタが常に 0 になるだけで続行する。

### スナップショットの補正（静的関数）

どれも `EngineLoop` が `CaptureSnapshot` の直後、`.rep` の記録と verify / 合成入力の置換より前に呼ぶ。記録されるのは補正後の値なので、決定性は崩れない。

| 関数 | 処理 |
|---|---|
| `MaskMouseOutside(s, area)` | マウス位置が `area` の外なら `mouseButtons` と `wheelDelta` を 0 にする。キー・パッド・位置・生デルタは触らない |
| `MaskKeyboard(s)` | `keys` と `chars` を 0、`charCount` を 0 にする。エディタの ImGui の文字入力欄が使っている間に呼ぶ |
| `RebaseSurfaceToArea(s, area)` | `surfW/H` を `area` の大きさに、`mouseSurfX/Y` を `area` の左上からの位置にする。空の `area` なら何もしない |

### `SynthLaneInput`

`InputSnapshot SynthLaneInput(uint64_t tick, uint32_t lane)`

`--synth-input` 用の合成入力。(tick, lane) だけの純関数で、ライブデバイスも実時間も読まない。§7 で仕組みを説明する。呼び出し元は `EngineLoop.cpp`、`NetSelfTest.cpp`、`ServerNetSelfTest.cpp`、`TwoDDemoSelfTest.cpp` など。

### `PointerDeltaCarry`

| 関数 | 呼ぶ場所（`EngineLoop.cpp`） | 処理 |
|---|---|---|
| `AddTo(s)` | フレーム頭、写した直後、Mask より前 | 持ち越し分を `s` に足す |
| `ClearAfterTick(s)` | Tick を 1 本回した後 | `s` の生デルタとホイールを 0 にする |
| `EndFrame(s, drop)` | Tick ループの後 | `s` に残った量を持ち越す。`drop` なら 0 |

`drop` には `timeTravel.Scrubbing() || !window.HasFocus()` が渡る。止まっていた間や裏で動かした分を、再開の 1 Tick にまとめて入れないためである。

## 6. 処理の流れ

### 1 Frame の中の入力

`EngineLoop.cpp` のフレーム処理から、入力に関わる部分だけを抜き出した順序である。

```mermaid
sequenceDiagram
    participant L as "EngineLoop"
    participant W as "Win32Window"
    participant I as "Input"
    participant C as "PointerDeltaCarry"
    participant T as "TickRunner"
    L->>I: SetTextInputActive / SetImeEnabled
    L->>W: PumpMessages
    W->>I: HandleMessage (メッセージごと)
    loop レーン p
        L->>I: CaptureSnapshot(p, surface)
    end
    L->>C: AddTo(ctx.inputs[0])
    L->>I: MaskMouseOutside / RebaseSurfaceToArea / MaskKeyboard
    Note over L: liveCharsPending = charCount<br>記録 / verify / 合成入力の置換
    loop accumulator が kFixedDt 以上 (0..N 本)
        L->>T: Tick (InputActions::Evaluate など)
        L->>C: ClearAfterTick(ctx.inputs[0])
        L->>I: ConsumeChars(liveCharsPending)
    end
    L->>C: EndFrame(ctx.inputs[0], drop)
```

Tick を 1 本回した後、`EngineLoop` は `ctx.inputs[0].chars` を 0 で埋め、`charCount` を 0 にしてから `ClearAfterTick` を呼ぶ。同じフレームの 2 本目以降の Tick には、文字もマウス量も渡らない。キー・ボタン・パッドは「状態」なので、同じ値が全 Tick に渡る。

### 量と状態の扱いの違い

```mermaid
flowchart TD
    A["Frame 頭で写した値"] --> B{"種類"}
    B -->|"状態<br>keys / buttons / pad / 位置"| C["そのフレームの全 Tick に同じ値"]
    B -->|"量<br>mouseDelta / wheel"| D["最初の Tick だけ<br>回らなければ次フレームへ持ち越し"]
    B -->|"文字<br>chars"| E["最初の Tick だけ<br>キューから消すのは Tick 後"]
```

## 7. アルゴリズム解説

### マウス量の持ち越し

`CaptureSnapshot` はフレーム頭に 1 回だけ呼ばれ、同じ `ctx.inputs` でそのフレームの Tick を 0〜N 本回す。量をそのまま渡すと、Tick の回らないフレームで動かした分が消え（180 Hz なら 3 回に 2 回）、1 フレームで 2 本以上回ると同じ量が本数ぶん足される。視点が「たまにがくがく」し、感度が fps で変わる（ヘッダのコメント、三校で発生）。

解き方は「持ち越して足す」である。Frame k で写した量を $d_k$、持ち越しを $c_k$ とすると、Frame k の最初の Tick が読む量は $d_k + c_k$ になる。Frame k で Tick が 1 本も回らなければ $c_{k+1} = d_k + c_k$、回れば $c_{k+1} = 0$ である。計算量は Frame あたり O(1)。ワールドに入るのは Tick が読んだ値だけで、それは `.rep` に載るので、記録と照合の対称は崩れない。

### 合成入力 `SynthLaneInput`

レーンを増やしただけでは `replay_verify` は配線ミスを検出できない。ヘッドレス実行の実入力は全レーンでゼロなので、「レーン 1 がレーン 0 を読む」ような誤りが記録側と検証側で対称に起き、ハッシュが一致してしまう。そこでレーンごとに違う入力を流す（ヘッダのコメント）。

```mermaid
flowchart LR
    T["tick, lane"] --> B["block = 11 + lane * 5"]
    B --> H["h = SplitMix64((tick / block) * 4 + lane + 1)"]
    H --> K["A/D, W/S, Space<br>(h の下位ビット)"]
    H --> P["padLX / padLY / A ボタン / D-Pad"]
    H --> M["mouseDelta = span3 - span3<br>(平均 0)"]
    T --> CH["lane 0: 37 tick ごとに<br>1..3 文字、surf 1920x1080"]
```

- 撹拌関数は SplitMix64。整数演算だけで、浮動小数を触らない。エンジンの sim 乱数（PCG32）を使わないのは、合成入力は sim の外で作られる値で、ワールドの RNG を 1 歩も進めてはいけないためである。
- Tick ごとに撹拌せず、レーンごとに長さの違うブロック（11、16、21、26 Tick）へ量子化してから撹拌する。毎 Tick 変えると pressed/released が全 Tick で立ち、診断として読めないからである。
- 左右・上下は排他にする（同時押しは軸が 0 になる）。D-Pad も 8 通りのうち 4 通りだけ 1 方向を押す。
- ★マウスの位置は動かさない。動かすとエディタの Game ビューと UI が誤爆する。生デルタは載せる。
- ★生デルタは独立な 3 ビット 2 本の差（範囲 [-7, +7]）で作り、平均を厳密に 0 にする。非対称な範囲では直流バイアスが残り、実測で 1400 Tick 後に視点のピッチが上限 80 度に張り付いた（コメント）。
- レーン 0 だけ、面を基準解像度 1920 x 1080 に固定し、37 Tick に 1 回、固定文字列 `"MyEngine uGUI 75b"` から 1〜3 文字を載せる。

## 8. 前提と落とし穴

- **Frame と Tick の境界**: `Input` の内部状態は Frame ごとに変わる値で、sim から直接読んではいけない。sim が読むのは `ctx.inputs` に写された `InputSnapshot` だけで、それが記録・照合される。
- **レイアウト**: `InputSnapshot` は 112 バイト固定。変えたら 3 つの版（`kReplayFileVersion`、`kSimSnapshotVersion`、`kNetProtoVersion`）を同時に上げる。パディングは必ず 0。
- **ゲーム面の正本**: 実解像度が sim に入る口は `CaptureSnapshot` の `surface` 引数だけ。消費側はレーン 0 を読み、`uilayout::CanvasOfInput` を通す。
- **生デルタの単位**: ポインタ加速の掛からない生カウントなので OS のマウス設定には依存しないが、DPI は機種によって違う。感度はプロジェクト側の調整値で割る。
- **修飾キー**: `WM_KEYDOWN` は Shift / Ctrl / Alt を汎用 VK（0x10〜0x12）で届ける。L/R を区別する VK は押下にならない（`VkNameTable.inl` のコメント）。
- **補正の順序**: `MaskMouseOutside` などは記録より前に呼ぶ。後ろに置くと記録値と実際に使われた値がずれる。
- **出力レーン**: 振動とカーソルロックは sim から読み返さない。record / verify 中とフォーカス喪失中にロックを外す判断は `EngineLoop` 側にある。
- **スレッド**: すべてメインスレッドのメッセージポンプとフレーム処理から呼ばれる。ロックは持たない。

## 9. テスト

`Input` 専用の SelfTest ファイルはなく、[`InputActionsSelfTest.cpp`](../../../../src/Engine/Platform/InputActionsSelfTest.cpp)（スイート名 `inputactions`）が次を固定している。IME とクリップボードの経路は `src/Engine/Engine/UI/UIInputFieldSelfTest.cpp` が検査する。

| テスト | 固定している性質 |
|---|---|
| synth の純関数性 | 同じ (tick, lane) で同じビット列。レーン間で生デルタが違う。長い区間で生デルタの合計が小さい（平均 0）。マウス位置は 0 のまま |
| 文字の往復 | `WM_CHAR` → `CaptureSnapshot` → `ConsumeChars`。`chars` の末尾と `pad3` が 0。消費は写した先頭だけで、後から届いた文字は残る。キューは 8 文字で飽和する。レーン 1 は文字も面も持たない |
| ゲーム面 | 写した面の寸法とゲーム面 px。退化した面では寸法が 0 のまま、位置は書かれる |
| synth の M75b 欄 | 文字と面も (tick, lane) の純関数。レーン 0 が実際に文字を運ぶ。可視 ASCII だけ。面は 1920 x 1080 |
| `MaskMouseOutside` | 内側は無変更。外側はボタンとホイールだけ消える。右端は外、左端は内。空の範囲はクリックを受けない |
| `MaskKeyboard` | キーと文字が消え、マウスとパッドは残る |
| `RebaseSurfaceToArea` | 面と位置を範囲基準に取り直し、`mouseX/Y` は残す。空の範囲では何もしない |
| `PointerDeltaCarry` | `EngineLoop` と同じ順で回し、動かした量が最初の Tick にだけ 1 回渡る。`drop` で捨てた分は再開時に入らない |

## 10. 関連

- [Platform の README](README.md)
- [InputActions.md](InputActions.md) — `InputSnapshot` を読むアクション評価
- [engine_spec.md](../../../../engine_spec.md) §5.3、§11.3
- `src/Engine/Engine/Loop/` のページ: [Engine/Loop](../Engine/Loop/README.md)
- `src/Engine/Engine/Replay/` のページ: [Engine/Replay](../Engine/Replay/README.md)
