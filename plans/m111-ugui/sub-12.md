# sub-12: InputField のマウス選択・クリップボード・複数行

- 依存: sub-11
- 状態: 未着手
- 往復: 0

## やること
spec 4.1「19」のマウス・選択・クリップボード・複数行。

1. マウス: 押した位置 (要素のキャンバス単位) → sub-11 のスクロールの純関数を通して組版のグリフ列から最も近い文字境界 → caret = selectionAnchor。押したまま動かすと caret だけが動く (選択)。編集開始の押下でも同じ。
2. Shift + ← / → / Home / End で選択を伸ばす (anchor は動かさない)。選択があるときの ← / → は選択を畳む (Unity と同じ)。
3. Ctrl+A (全選択)、Ctrl+X (選択の削除 = sim。クリップボードへ書くのは 4.)、Ctrl+C (sim は何もしない)。keys の VK_CONTROL + 文字キーのエッジで読む。Ctrl を押している間の WM_CHAR の制御文字は既に捨てられている (`Input.cpp:95-111`)。
4. クリップボード (Platform / EngineLoop、sim の外):
   - 貼り付け: `Input::HandleMessage` で WM_CHAR 0x16 (Ctrl+V) を受けたら `CF_UNICODETEXT` を読み、BMP の可視文字と改行 ('\n'、CRLF は 1 つに) を文字キューへ積む (サロゲートは捨てる)。1 行の InputField では sim が改行を捨てる。キューが 1 tick 8 文字を超えても後続 tick へ持ち越されること (R5、`ConsumeChars` の挙動を確認。溢れるなら Platform のキューを広げる。`InputSnapshot` は変えない)。
   - コピー・切り取り: EngineLoop がフレーム末に、その tick で Ctrl+C / Ctrl+X のエッジがあり `UIEditingInput` 相当の編集中の InputField に選択があれば、選択範囲の文字列 (切り取りは削除前の値 — sim が消す前に読む順序に注意) を `CF_UNICODETEXT` で書く。パスワードはしない。記録の検証・ネット・再シム・ヘッドレスではしない。
   - エディタの GameView では、ゲームがキーボードを持っているとき (既存の入力の割り当て) だけ。ImGui の Ctrl+V と二重にならないこと。
5. 複数行: lineType 1 (Enter で確定・折返し表示) / 2 (Enter で改行)。上下キーで行を移る (同じ x に最も近い境界)。縦スクロールの純関数。
6. 台本 (`UiDemoScriptInput`) に「ドラッグで選択して打ち替える」と「Shift+← で選択して Backspace」を足す。貼り付けは台本ではなく selftest (文字キューに積まれた後は打鍵と同じ)。

## やらないこと (このサブでは)
- 単語単位の移動・削除、ダブルクリック選択、Undo (Ctrl+Z)。

## 触る場所 (planner の見立て)
- `UIWidgets.cpp` (InputField の更新)、`UIRenderer.cpp` (選択・複数行)、`src/Engine/Platform/Input.h/.cpp` (貼り付け)、`src/Engine/Engine/Loop/EngineLoop.cpp` (コピー)、`DemoContentUi.cpp`、selftest

## 受け入れ条件 (このサブ)
spec 5. の 36。
1. selftest: クリック位置 → caret (1 行・スクロールあり・複数行)、ドラッグ選択、Shift 選択、選択の畳み、Ctrl+A / X、複数行の Enter 2 種と上下キー、貼り付けの文字キュー (CRLF、サロゲート、8 文字超の持ち越し)。
2. 実操作の確認: Runtime.exe `--ui-demo` で、マウス選択・コピー・貼り付けを手で行った結果 (できなければ合成入力の一時プローブ) を SELF_EVAL に。
3. `replay_verify` PASS (`ui` ペア)、gold0 maxDiff 0、`ui_widgets` 更新があれば差分の範囲、`check_rules`、ビルド 0 警告。

## 検証コマンド
- ビルド Debug / Release、`--selftest` (UI 系)、`check_rules`、`tools\shot_verify.bat`、`tools\replay_verify.bat`
- Runtime.exe の実入力 (memory の「Runtime の実入力テスト」の手順)

## 実装メモ (coder が追記)

## フィードバック履歴
