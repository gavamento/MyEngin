# sub-12: InputField のマウス選択・クリップボード・複数行

- 依存: sub-11
- 状態: OK (commit c826edbe)
- 往復: 2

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
SELF_EVAL: sub-12 (round 1)
実装:
  - src/Engine/Engine/UI/UIInputField.h / .cpp — TextFrame / EditContext (新設)、ApplyEditTick に EditContext を足し、マウス (pointerIndex / pointerKeepAnchor)・Ctrl+A / C / X (copyOut)・Shift 選択・↑ ↓ を読む。IndexAtPoint (押した位置 → 最も近い文字境界) と IndexVertical (↑ ↓ の行移動) を公開。LayoutView の中身を Placement (文字境界の表 + 行の上端 + View) の Place / BuildPoints / NearestBoundary に分け、LayoutView・IndexAtPoint・IndexVertical が同じ Place を共有 (planner の nit「LayoutView が長い」への対応)。Update は編集中の欄で BuildTextFrame (textGraphic の矩形・fontScale・align を引く) を作り、押した tick / 押したまま (state.pressed == e) の tick にキャレットを置く。編集の開始 tick は編集前のスクロール 0 の見た目で換算して caret = anchor に置く。Accepts の改行を「lineType != 1 行」に広げた (貼り付けの改行)。
  - src/Engine/Engine/UI/UIWidgets.h / .cpp — PointerInElement (新設、PointerFrame::Local の薄い公開口 + 距離スケール)。
  - src/Engine/Engine/UI/UIInteraction.h — TickEvents::clipboardOut (Ctrl+C / X の選択範囲 UTF-8。sim の外への出口)。
  - src/Engine/Engine/Loop/TickRunner.cpp / EngineLoop.h / EngineLoop.cpp — ctx.uiClipboardOut を足し、TickRunner が (再シム以外で) 受け渡す。EngineLoop がフレーム末に、検証・ネット・撮影でなく GameOwnsKeyboard() のときだけ Input::WriteClipboardText で書いて空に戻す。IEngineApp::GameOwnsKeyboard (既定 true)。フレーム頭 (PumpMessages の前) に input.SetPasteAllowed(app.GameOwnsKeyboard())。
  - src/Editor/App/EditorApp.h / .cpp — GameOwnsKeyboard = !ImGui::GetIO().WantTextInput (ImGui の文字入力欄が Ctrl+C / V を使っている間は二重にしない)。
  - src/Engine/Platform/Input.h / .cpp — 文字キューを 8 → 264 (kCharQueueCapacity = kPasteMaxUnits 256 + 8) に広げ、CaptureSnapshot は先頭 8 文字だけ写す (InputSnapshot は無変更)。WM_CHAR 0x16 (Ctrl+V) でクリップボードの CF_UNICODETEXT を PushPastedText へ。PushPastedText (BMP の可視文字と '\n'、CRLF / 単独 CR は 1 つの '\n'、タブ・DEL・サロゲートは捨てる、1 回 256 文字まで)。WriteClipboardText (UTF-8 → CF_UNICODETEXT、GlobalAlloc + SetClipboardData)。SetPasteAllowed。
  - src/Engine/Engine/Demo/DemoContentUi.cpp — 台本 (UiDemoScriptInput) の名前欄を「左端を押してドラッグ選択 → 'M' で打ち替え → 'oz' → Shift+← ×2 で選択 → Backspace → Enter」に差し替え。Step に vk2 (同時押し) を追加。kPeriod 570 → 600。
  - tools/replay_verify.bat — :job_ui だけ TICKS を 660 以上にする (台本が kStart 30 + 1 周 600 = 630 tick)。
  - src/Engine/Engine/UI/UIInputFieldSelfTest.cpp — (17)〜(21) を追加: クリック → キャレット (1 行・スクロール付き)、ドラッグ選択・Shift+クリック・Shift+矢印・畳み、Ctrl+A / C / X (読み取り専用・パスワード・Alt)、複数行 (IndexAtPoint / IndexVertical / ↑ ↓ / Enter 2 種)、貼り付けの文字キュー (CRLF・サロゲート・8 文字ずつの持ち越し・1 行 / 複数行への流し込み)。
技術解説:
  - 技術: マウス → キャレットは「最近傍の文字境界」。ShapeStyled の結果 (グリフの x と行の y) から、本文のコードポイントごとに {x, xEnd, line, newline} の表 pts (n + 1 個、最後は末尾) を作り (BuildPoints)、押した位置 (矩形の左上原点) に行を選び (上端 <= y の最後の行、範囲外は端の行)、その行の境界 (各文字の左端、折り返しで終わる行は最後の文字の右端、改行で終わる行は改行文字自身の左端 = 行末) から x の差が最小のものを返す (同距離は小さい添字)。描画 (PushInputFieldText) と同じ LayoutView の組版 (Place) を通すので、見えているキャレットの位置とクリックの換算が必ず一致する。却下した案: クリック専用に文字幅を別計算する (sim / 描画 / クリックで 3 本になる)。
  - 技術: スクロールの扱い — スクロール量は状態を持たない純関数 (キャレットが見える最小量) なので、押した位置には「今のキャレットから出るスクロール量」を足して引く。編集前 (開始 tick) は描画がスクロール 0 なので editing = false の複製で換算する。ドラッグで欄の外へ出ると、キャレットが 1 tick ごとに進み、それに追従してスクロールが進む (はみ出した距離に比例した自動スクロール。欄の内側 + 半文字ぶんのうちは動かないことを計算で確認した)。
  - 技術: コピー / 切り取りの決定性 — sim はクリップボードを読まず、書く値 (選択範囲の UTF-8) を TickEvents::clipboardOut → ctx.uiClipboardOut に渡すだけ。値は入力とワールドから決まる純粋な出力で、sim 状態を変えない (ハッシュ・スナップショット・.rep に入らない)。切り取りは同じ関数の中で「先に値を取ってから削除」するので順序の問題が起きない (EngineLoop が削除後に読む案を却下: 1 tick 前の状態を取り直す必要があり、フレーム内に複数 tick が回ると壊れる)。クリップボードへ書くのは EngineLoop のフレーム末で、検証 (verifying)・ネット・クライアント・撮影の run・ゲームがキーボードを持たない間 (GameOwnsKeyboard) は書かずに捨てる。TickRunner は再シム (ts.resim) の出力を捨てる (タイムトラベルのシークが古い Ctrl+C をクリップボードへ書き直さない)。パスワードは sim 側で値を出さない (コピーも切り取りもしない = Unity の Cut/Copy と同じ)。
  - 技術: 貼り付けの決定性 — クリップボードを読むのは Platform (Input::HandleMessage の WM_CHAR 0x16)。読んだ文字列は文字キュー (chars_) へ積まれ、以後は打鍵と同じ経路 (CaptureSnapshot → InputSnapshot::chars (先頭 8 文字) → .rep に記録 → tick ごとに ConsumeChars)。sim が読むのは InputSnapshot だけで、クリップボードの中身が replay を割ることはない (verify では記録された chars が使われる)。キューを広げた (8 → 264) のは、1 回の貼り付け 256 文字を 8 文字ずつ 32 tick に分けて渡すため。上限 256 は InputField の本文 255 バイトに合わせた (InputField が編集中でないときに貼ると、積まれた文字が何 tick も流れ続けるので、長くしない)。InputSnapshot / .rep v9 / SimSnapshot v82 / net v6 / ABI v37 は無変更。
  - 技術: 改行の扱い — Accepts('\n') を「lineType が 1 行でない & 標準 / パスワード」にした。以前は Enter だけが改行を入れた (lineType 2)。貼り付けの '\n' は chars から来るので、複数行 (1: Enter で確定) でも貼り付けの改行は入る (Unity の MultiLineSubmit と同じ)。1 行の欄は捨てる (spec)。
  - 技術: Shift と Ctrl の読み方 — VK_SHIFT / VK_CONTROL / VK_MENU は keys の「押している間」の状態 (in.KeyDown)、A / C / X / 矢印は keyEdges (新しく押された tick)。Ctrl + Alt (AltGr の文字入力) は Ctrl 命令として読まない。Shift 付きの ← → ↑ ↓ Home End は caret だけ動かし anchor を残す。Shift なしで選択ありの ← → は選択の端へ畳む (sub-11 のまま)。キーリピートは ↑ ↓ にも効く (repeatKey)。
  - コード: uiinput::Update の 1 欄あたり — (a) 編集中でなく pressBegan / Submit なら BeginEdit し、pressBegan なら BuildTextFrame → IndexAtPoint (editing = false の複製) でキャレットと anchor を押した位置へ置いて continue (開始 tick は何も読まない、は sub-11 のまま)。(b) 編集中は、押した tick (events.pressBegan == e) / 押したまま (state.pressed == e && MouseDown) / ↑ ↓ を読む tick だけ BuildTextFrame を作り (Resolve + 組版は編集中の欄 1 つぶん、必要な tick だけ)、EditContext {frame, pointerIndex, pointerKeepAnchor = dragging || Shift, copyOut} を ApplyEditTick に渡す。ApplyEditTick は 0. マウス → 0'. Ctrl+A / C / X → 1. 文字 → 2. 移動と削除 (エッジ + リピート) → 3. Escape → 4. Enter の順。copied なら events.clipboardOut = 選択範囲。
    抜粋 (UIInputField.cpp:Update、編集中):
      `if ((began || dragging || vertical) && BuildTextFrame(world, in, *f, scratch, frame, px, py)) {`
      `    ctx.frame = &frame;`
      `    if (began || dragging) { ctx.pointerIndex = IndexAtPoint(*f, frame, px, py); ctx.pointerKeepAnchor = dragging || in.KeyDown(kVkShift); }`
  - コード: BuildTextFrame は描画 (UIRenderer の kind 1 / kVisInputText 経路) が文字を置くときと同じ値を sim で引く — 矩形 = uilayout::Resolve (PointerFrame::Local、回転を外した矩形左上原点のポインタ位置)、倍率 = el.fontScale × 距離スケール、整列 = el.align、書式 = DisplayStyle(textGraphic の UITextStyle)、送り幅 = SimAdvanceSource。mouseSurfX/Y をキャンバスへ換算するのは PointerFrame が既にやっている (CanvasOfInput + SurfaceToCanvas)。
  - コード: Input — chars_[kCharQueueCapacity] / charCount_ (uint16_t)。CaptureSnapshot は先頭 8 文字を s.chars へ写し s.charCount = min(charCount_, 8)。EngineLoop は ctx.inputs[0].charCount (<= 8) を liveCharsPending に取り、tick の後 ConsumeChars(liveCharsPending) で先頭から捨てる (残りは詰めて次のフレームへ)。PushPastedText は CR LF → '\n'、'\r' 単独 → '\n'、(cu < 0x20 && != '\n') / 0x7F / サロゲートを捨て、kPasteMaxUnits まで。
    抜粋 (Input.cpp:HandleMessage):
      `if (cu == 0x16u) { if (pasteAllowed_ && OpenClipboard(static_cast<HWND>(hwnd))) { ... GetClipboardData(CF_UNICODETEXT) ... PushPastedText(...); CloseClipboard(); } break; }`
  - コード: 台本 — UiDemoScriptInput の Step に vk2 を足し、Shift + ← を表せるようにした。名前欄: 568 を押す (キャレット先頭) → 押したまま 726 へ 12 tick で動かす (ドラッグ選択) → 離す → 'M' で打ち替え → 'o' 'z' → Shift + ← を 2 回 → Backspace → Enter。replay (660 tick) の hash-dump で text = "MAmadeus Mozart the Third" ("Wolfgang " を選んで M に置き換え、"oz" を Shift+← で選んで消した結果)、originalText = "Wolfgang Amadeus Mozart the Third" を確認。
  - 選ばなかった案: (a) クリップボードを sim から読む (replay が割れる) — Platform が読んで文字キューへ。(b) コピーを EngineLoop が「tick 前の world から選択範囲を読む」— フレーム内に複数 tick あると 1 本目の前の状態しか取れず、パスワード判定も二重実装になる。(c) 貼り付けを InputSnapshot に専用欄で載せる — レイアウトが変わり .rep / SimSnapshot / net の版を上げる必要がある。文字キューを広げるだけなら snapshot は不変。(d) 単語単位の移動・ダブルクリック選択・Undo は spec どおり対象外。
  - 前提・落とし穴: (1) sim が読む入力は InputSnapshot のみ。クリップボードに触る関数 (Input::HandleMessage の WM_CHAR、WriteClipboardText) は Platform / EngineLoop にあり、sim (UIInputField.cpp) は文字列を ctx へ渡すだけ。(2) 貼り付けは WM_CHAR 0x16 が来たときだけ。Ctrl+V の keys のエッジ (V) は ApplyEditTick が読まない (読むと二重)。(3) エディタでは ImGui の WantTextInput が true の間は貼り付けもコピー書き込みもしない。値は前フレームのもの (メッセージ処理がフレーム頭のため)。(4) コピーの値は撮影 run (--screenshot) では書かれない (IsCaptureRun のゲート)。実機確認は --screenshot なしで起動すること。(5) 文字キューのキャパシティ (264) は貼り付け専用の余裕で、通常の打鍵は 1 フレーム数文字。InputField が編集中でないときに貼ると、最大 256 文字が 32 tick かけて捨てられる。(6) 描画が実グリフの送り幅 / sim が固定メトリクスになる既定フォント (表が無いシステムフォント) では、クリックの換算が描画とずれうる (D14 の既知の非対称。内蔵 8x8 と表のある既定フォント・フォントアセットでは一致)。(7) 折り返しの行末の境界 (次の行の先頭と同じ添字) を押すと、キャレットは次の行の頭に描かれる。(8) Place は呼ばれるたびに組版し直す (欄 1 つ・必要な tick だけ)。
仕様との差分:
  - [逸脱] コピー / 切り取りは「EngineLoop がフレーム末に world の選択範囲を読む」ではなく、sim が値を ctx.uiClipboardOut へ渡し EngineLoop が書く形にした — 切り取りの「削除前の値」を同じ関数の中で取れる / フレーム内に複数 tick があっても壊れない / パスワード判定が 1 か所。クリップボードの読み出し・書き込みと各ゲート (検証・ネット・撮影・GameOwnsKeyboard) は spec どおり sim の外。
  - [追加] IEngineApp::GameOwnsKeyboard (既定 true、エディタは !WantTextInput)。spec 4.「ゲームがキーボードを持っているときだけ」の「既存の入力の割り当て」に該当する仕組みが見つからなかった (GameMouseArea はマウスだけ) ため、最小の可逆な解釈として足した。ImGui の文字入力欄の使用中を「ゲームがキーボードを持っていない」とした。
  - [追加] 文字キューを 8 → 264 に広げた (spec が「溢れるなら広げる」と指示)。1 回の貼り付けは 256 文字まで (InputField の 255 バイトに合わせた)。
  - [追加] 貼り付けの '\n' は lineType 1 (Enter で確定) の欄でも入る (Accepts の条件を lineType != 1 行に)。spec は「1 行の InputField では捨てる」とだけ。
  - [追加] パスワードは Ctrl+C / Ctrl+X ともに何もしない (切り取りでも消さない)。Ctrl+X の読み取り専用は値を渡すが消さない。Ctrl+Alt (AltGr) は命令として読まない。
  - [追加] ↑ ↓ は先頭の行の上で先頭へ、最後の行の下で末尾へ (Unity と同じ)。同じ x に最も近い境界は、前回の x を覚えない (縦移動を続けても x を保たない)。↑ ↓ はキーリピートする。
  - [追加] Shift + クリックでそこまで選択を伸ばす (spec は Shift + 矢印と ドラッグだけ)。
  - [追加] 台本の名前欄を M111k の「Moz」から差し替え、kPeriod を 570 → 600 に、replay_verify.bat の ui ジョブを 660 tick にした (台本が 630 tick 要るため)。他のペアの tick は 600 のまま。
  - [追加] UIWidgets.h に PointerInElement (公開関数と PointerInRect) を足した。
検証:
  - ビルド Debug / Release (MSBuild、MyEngine.sln) → どちらも 0 警告 0 エラー (最終コードで再ビルドして確認)
  - MYE_SELFTEST_ONLY=ui Editor.exe --selftest (Debug / Release) → どちらも PASS。UI input field 自己テストは (17)〜(21) の 52 項目を追加して全 PASS (初回から全部通った。通る理由が自明でない項目 — 長い文字のクリックはスクロール量を足した値と一致、ドラッグ → 欄の外へ出ても追う、↑ ↓ の行移動の数値 — は期待値を手計算してから書いた)
  - Editor.exe --selftest (Release、fast 層、134 スイート、lazy 化の前のコード) → 1 FAIL = modalsynth (既知の別件)。ui / inputactions / characterinput などは PASS。lazy 化後は ui スイートを Debug / Release で再実行して PASS
  - tools\check_rules.ps1 → 0 error (72 warning は既存の docs の絶対パス・unordered iteration)
  - tools\shot_verify.bat (Release の Runtime.exe) → [PASS] 33 枚。--img-diff --tol 0 で gold0 4 枚 (ui_probe / ui_probe_720p / ui_probe_16x10 / flow_title) と ui_text と ui_widgets はすべて maxDiff=0 (golden は更新していない。--ui-demo-input を使わない撮影なので台本の変更は絵に出ない)
  - MYE_REPLAY_JOBS=3 tools\replay_verify.bat (PowerShell ツールから、lazy 化の前のコード) → PASS (24 ジョブ、458.2 秒)。lazy 化の後のコードで tools\replay_verify.bat --job ui → 660 tick が Debug 記録 → Debug stress 付き verify → Release verify → Server.exe の verify まですべて hash-identical
  - hash-dump (Release Editor.exe --ui-demo --replay-verify cache\golden_ui.rep --hash-dump --hash-dump-tick 620) → VERIFY PASS。InputName.text = "MAmadeus Mozart the Third" (台本どおり)、originalText = "Wolfgang Amadeus Mozart the Third"。
  - 実操作 (一時プローブ): Release の Runtime.exe --ui-demo (--screenshot なし = 普通の起動) を実ウィンドウ (1600x900) で起動し、PowerShell から user32 の mouse_event / keybd_event で操作、窓の画面を CopyFromScreen で撮影 → (1) 名前欄を左端から右へドラッグ → "Wolfgang A" が青で選択され、押したままの間も追従 (2) Ctrl+C → Get-Clipboard が "Wolfgang A" (選択範囲) (3) 'm' を打つと選択が置き換わる (4) Shift+← ×2 で "oz" が選択され、Backspace で消える (5) Shift+クリックで選択が右へ伸びる (6) Ctrl+A → Ctrl+X → Get-Clipboard が全文、欄は空でプレースホルダ (7) 貼り付け ("Pasted line1\r\nline2 with more than eight characters" を Set-Clipboard して Ctrl+V) → 改行は捨てられ全文が入る (8) パスワード欄で Ctrl+A → 全文が青く選択、Ctrl+C はクリップボードを変えない ("keep-me" のまま)。撮影は C:\Users\akita\AppData\Local\Temp\claude\s\851732843554\scratchpad\live2\ (リポジトリ外)。罠: --ui-demo は Dropdown が開いた状態で始まり、最初の押下を吸う。矢印キーを keybd_event で送るときは KEYEVENTF_EXTENDEDKEY を付けないと NumLock の影響で Shift が外れる (最初の試行で Shift+← が選択にならなかった原因)。
  - 一時プローブはリポジトリに足していない (probe スクリプトはスクラッチパッドだけ)。git status で未追跡ファイル無し、imgui.ini / editor_settings.json 無し (窓は scratchpad を作業ディレクトリにして起動)
  - 未実施: Debug の --selftest-full、Debug の shot、エディタ (GameView) 上での Ctrl+C / V の実操作 (GameOwnsKeyboard の ImGui との切り分け)、複数行の欄の実ウィンドウ確認 (--ui-demo に複数行の欄が無い。selftest のみ)、日本語の貼り付け・コピーの実操作 (UTF-8 ⇄ UTF-16 変換は WideChar / MultiByte だが日本語は未確認)
自己採点 (1-5):
  仕様適合: 4 — やること 1〜6 を実装。コピーの設計が spec と違う (逸脱欄)。エディタの GameView での実操作が未確認。
  正しさ: 4 — selftest 52 項目追加 + 実ウィンドウでドラッグ・Shift・Ctrl+C/X/V・パスワードを観測し、replay (24 ジョブ + 最終コードの ui ジョブ)・gold0 maxDiff 0。複数行の実画面・エディタ・日本語は未観測。
  コード品質: 4 — Place への分割で LayoutView の長さを解消し、sim → ctx → EngineLoop の出口を 1 本にした。UIInputField.cpp の ApplyEditTick が 100 行を超えて太い。
  テスト: 4 — 入力・選択・コピー・貼り付けの文字キュー・複数行の座標を selftest、実クリップボードの往復は実ウィンドウで (selftest はユーザーのクリップボードを書き換えないので自動化していない)。
不安・質問:
  - コピーの経路 (sim が ctx.uiClipboardOut へ渡し EngineLoop が書く) は spec の「EngineLoop が選択を読んで書く」と違う。決定性と切り取りの順序のためにそうしたが、異論があれば直す
  - GameOwnsKeyboard (エディタは !WantTextInput) は「既存の入力の割り当て」の解釈。Game ビューにフォーカスがあるかどうかまで見るべきか (今は ImGui の文字入力欄が使われていなければゲームが持つ)
  - 折り返しの行末の境界は次の行の先頭と同じ添字になる (行末を押すとキャレットが次の行の頭に出る)。Unity は行末側に置く。気になれば「行末の優先」を別途入れる
触ったファイル:
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIInputField.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIInputField.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIInputFieldSelfTest.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIInteraction.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIWidgets.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIWidgets.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\Loop\TickRunner.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\Loop\EngineLoop.h
  - C:\HAL\MyEngin\src\Engine\Engine\Loop\EngineLoop.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\Demo\DemoContentUi.cpp
  - C:\HAL\MyEngin\src\Engine\Platform\Input.h
  - C:\HAL\MyEngin\src\Engine\Platform\Input.cpp
  - C:\HAL\MyEngin\src\Editor\App\EditorApp.h
  - C:\HAL\MyEngin\src\Editor\App\EditorApp.cpp
  - C:\HAL\MyEngin\tools\replay_verify.bat
  - C:\HAL\MyEngin\plans\m111-ugui\sub-12.md (実装メモのみ)
申し送り:
  - sub-13 (IME) へ: Input::HandleMessage の WM_CHAR 経路と SetPasteAllowed の隣に IME を足す形になる。文字キューは 264 に広がったが CaptureSnapshot は先頭 8 文字だけ写す (IME の確定文字が 8 文字を超えても持ち越される)。IME の未確定文字の表示位置は uiinput::LayoutView の View.caretX / caretY (スクロール前、矩形の左上原点) を使い、スクロール量 scrollX / scrollY を引くこと。クリック換算 (IndexAtPoint) と描画は同じ Place を通る。
  - sub-14 へ: TickEvents の submitted / endEdited は sub-11 のまま。TickEvents に clipboardOut (std::string) が増えたので、tick ごとに TickEvents{} を作る箇所のコスト (空の文字列のコンストラクタ) は無視できる範囲。ABI は無変更。
  - EngineContext::uiClipboardOut / IEngineApp::GameOwnsKeyboard は新設の非 sim の口。sub-15 の文書 (engine_spec の入力 / UI の節、docs の InputField) に載せる: クリップボードの経路 (貼り付け = Platform → 文字キュー → .rep、コピー = sim の値 → EngineLoop のフレーム末)、文字キューの容量、撮影 run ではコピーが書かれない点。
  - 実ウィンドウの入力プローブは --ui-demo が Dropdown 開きで始まる点と、矢印の keybd_event に KEYEVENTF_EXTENDEDKEY が要る点に注意。
  - reviewer 向け: エディタの GameView 上の Ctrl+C / V と、日本語のコピー / 貼り付けは実機で見ていない。

### SELF_EVAL: sub-12 (round 2)

round 2 で変えたこと:
- #1 [must] 貼り付けの門: `Input::SetPasteAllowed` を `SetTextInputActive(bool)` / `TextInputActive()` に置き換えた (Platform/Input.h/.cpp)。EngineLoop が毎フレーム `uiEditingAtFrameEnd && app.GameOwnsKeyboard()` を渡す。`uiEditingAtFrameEnd` は前フレーム末に `uiinput::AnyEditing(world)` (新設、読み取り専用の走査) で作る。false の間 WM_CHAR 0x16 はクリップボードを開かず、文字キュー・.rep・ネットへ何も出ない。信号名と置き場所は sub-13 の IME 有効/無効がそのまま読める (`Input::TextInputActive()`)。
- #2 [should] `tools/replay_verify.bat`: ui の `:diagnose` 呼び出し直前に `if %TICKS% LSS 660 set TICKS=660` を追加 (診断の録り直しが 660 tick になる)。
- #3 [nit] 実ウィンドウのプローブはクリップボードを `Get-Clipboard -Raw` で退避し、終了時に復元した (テキスト 7 文字、復元ログ確認済み)。画像・ファイルなら触らず止める作りにした。

技術解説:
- 技術: 門は 2 条件の AND。(a) 編集中の InputField が前フレーム末にある、(b) ゲームがキーボードを持つ (Editor は ImGui の文字入力欄が使っていない)。Platform は World を知らないので、EngineLoop が World を読んで bool を渡す (レイヤー逆依存なし)。sim 状態は変えない。貼り付け文字は従来どおり文字キュー → InputSnapshot → .rep を通るため決定性は不変。1 フレーム遅れの信号なので、編集開始と同じフレームの Ctrl+V は読まれない (安全側)。却下案: Platform から sim の World を直接見る (依存逆転)、sim 内でクリップボードを読む (再生で再現不能)。
- コード: `uiinput::AnyEditing(World&)` は UIInputFieldComponent を持つアーキタイプを走査し、`editing && IsEntityActive && !IsUiHidden` が 1 つでもあれば true。EngineLoop はループ手前に `bool uiEditingAtFrameEnd`、フレーム頭 (PumpMessages 前) に `input.SetTextInputActive(uiEditingAtFrameEnd && app.GameOwnsKeyboard());`、フレーム末 (クリップボード書き出しの直前) に `uiEditingAtFrameEnd = uiinput::AnyEditing(scene.GetWorld());`。Input.cpp の WM_CHAR 0x16 分岐は `if (textInputActive_ && OpenClipboard(...))`。
- 前提・落とし穴: 信号の初期値は false (最初のフレームは貼り付けない)。sub-13 は第 2 の信号を作らず `TextInputActive()` を読むこと。.rep の再生中は Platform の入力が使われないため門は影響しない。

実装:
  - Platform/Input.h/.cpp: SetPasteAllowed を SetTextInputActive / TextInputActive へ置換
  - UI/UIInputField.h/.cpp: AnyEditing 追加
  - Loop/EngineLoop.cpp: 前フレーム末の編集中フラグと信号の設定、UIInputField.h の include
  - UIInputFieldSelfTest.cpp: 門のテスト追加
  - tools/replay_verify.bat: ui 診断の TICKS 下限 660

仕様との差分: [追加] 信号の名前を TextInputActive とし、貼り付けと IME の共用にした (sub-13 の指示どおり)。それ以外なし。

検証:
  - Debug / Release ビルド → 警告 0・エラー 0
  - MYE_SELFTEST_ONLY=ui → Debug / Release とも ALL PASS (門: 初期値 off、編集なしの Ctrl+V でキュー空、AnyEditing の true/false 遷移を追加)
  - Release `--selftest` (fast) → 134 suites、FAIL は modalsynth のみ (既知)
  - check_rules → 0 error (72 warning は既存)
  - 実ウィンドウ (Runtime.exe --ui-demo、スクラッチパッド起動、自分の PID のみ停止): クリップボード "GATEPASTE" を設定し、編集していない状態で Ctrl+V → 名前欄に入らない (画像 live3\1_after_idle_paste_then_click.png)。名前欄を編集中に Ctrl+V → 入る (2_paste_while_editing.png)。クリップボードは退避・復元済み (復元ログ "text (7 chars)")。
  - replay_verify: 未完了。全体実行 (MYE_REPLAY_JOBS=3) はシステムのメモリ逼迫で Claude Code に停止され、結果が出ていない。再実行は指示により行っていない。round 1 の最終コードでの `--job ui` (660 tick 全構成一致) と全 24 ジョブ PASS が最新の根拠。round 2 の変更は sim に触れない (門は Platform 側のみ) が、再確認は未実施。
  - Debug --selftest-full、shot_verify の再実行: 未実行。
  - 一時プローブ: リポジトリ内に残していない (プローブはスクラッチパッドの live3.ps1 のみ)。

自己採点 (1-5):
  仕様適合: 4 — 門・信号・bat 修正を実装。replay_verify の再確認が未了
  正しさ: 4 — selftest と実ウィンドウで両方向を確認
  コード品質: 4 — 小さな追加のみ
  テスト: 3 — 編集中の貼り付けはクリップボードに触れる都合で実ウィンドウのみ。replay_verify 未完
不安・質問: replay_verify を再実行する場合はメモリに余裕のあるときに司会側でお願いしたい (`--job ui` だけでも可)。
触ったファイル: src/Engine/Platform/Input.h, src/Engine/Platform/Input.cpp, src/Engine/Engine/UI/UIInputField.h, src/Engine/Engine/UI/UIInputField.cpp, src/Engine/Engine/Loop/EngineLoop.cpp, src/Engine/Engine/UI/UIInputFieldSelfTest.cpp, tools/replay_verify.bat, plans/m111-ugui/sub-12.md (round 1 の変更に加えて)
申し送り: sub-13 は `Input::TextInputActive()` を IME の有効/無効に使う (EngineLoop のフレーム頭で設定済み)。

## フィードバック履歴
- round 1 (2026-12-13): REWORK
  - must 1: 貼り付けの門。spec 4.1 19 の「クリップボードの細目」を参照。
  - should 2: replay_verify.bat の :diagnose が、ui ジョブでも TICKS 600 で録り直している。不一致の tick が 600〜659 だと、期待側のダンプが取れない。
  - nit 3: 実操作で Set-Clipboard を使うときは、元の中身を退避して戻す。
  - そのほかの逸脱 (コピーの経路、GameOwnsKeyboard、改行、パスワード、↑↓、Shift + クリック、台本、660 tick) は追認し、spec に明記した。
- round 2 (2026-12-13): OK
  - must 1: 門を実装した。EngineLoop.cpp:2101 で `SetTextInputActive(uiEditingAtFrameEnd && GameOwnsKeyboard())`、:2582 で前フレーム末の AnyEditing を取る。両方向を selftest と実ウィンドウで確認した。
  - should 2: replay_verify.bat:127 を直した。
  - nit 3: クリップボードは退避・復元した。
  - replay: 司会が round 2 の作業ツリーで `--job ui` (660 tick、Server.exe まで hash-identical) を確認した。
  - 全 24 ジョブと shot_verify は round 2 では回していない。変更は Platform の門と EngineLoop の非 sim のフラグだけなので許容する。sub-15 で全体を回す。
