# sub-13: InputField の IME (未確定文字の表示と候補窓、有効/無効)

- 依存: sub-11
- 状態: OK (commit 04fe39dd)
- 往復: 1

## やること
spec 4.1「19」の IME (spec D24)。**表示専用で sim に入れない** (確定文字は既存の WM_CHAR → 文字キュー経路)。

1. Platform (`Win32Window` / `Input`): WM_IME_STARTCOMPOSITION / WM_IME_COMPOSITION (`GCS_COMPSTR`、`GCS_CURSORPOS`) / WM_IME_ENDCOMPOSITION を扱い、未確定文字列 (UTF-16) と未確定内のカーソル位置を保持 (sim の外の状態。`InputSnapshot` に入れない)。確定 (`GCS_RESULTSTR`) は DefWindowProc に任せて WM_CHAR で届く今の経路のまま (二重に積まない)。
2. IME の有効 / 無効: 編集中の InputField があるときだけゲームの窓に入力コンテキストを関連付け (`ImmAssociateContextEx` 等)、それ以外は外す。編集が終わったら未確定を破棄 (`ImmNotifyIME(NI_COMPOSITIONSTR, CPS_CANCEL)`)。判定は EngineLoop がフレームごとに World の UIInputField.editing を読んで Platform へ伝える (sim は読むだけ)。 **この信号は sub-12 round 2 で貼り付けの門として作られた**: `Input::TextInputActive()`。EngineLoop がフレーム頭に `SetTextInputActive(前フレーム末の AnyEditing && GameOwnsKeyboard)` を設定する。同じ信号を使い、二重に作らない。
3. 描画: 編集中の InputField のキャレット位置に未確定文字列を挿入して見せる (下線、未確定内のカーソル)。text は変えない。組版は sub-07 の関数 (表示用の一時文字列で)。
4. 候補窓: 前フレームのキャレットの画面位置 (ウィンドウのクライアント px。エディタでは GameView の表示領域の換算を通す) を `ImmSetCompositionWindow` / `ImmSetCandidateWindow` へ。
5. エディタの GameView: ImGui の Win32 バックエンドの IME 処理 (`io.PlatformSetImeDataFn` 等) と衝突しないこと (R6)。ゲームの InputField 編集中は ImGui 側の IME 位置更新を止める等の調停。

## やらないこと (このサブでは)
- 再変換、IME の入力モード (かな / 英数) の制御、IME の候補窓をゲーム内で描くこと。

## 触る場所 (planner の見立て)
- `src/Engine/Platform/Win32Window.cpp` (メッセージ、cpp:106 TranslateMessage 付近)、`src/Engine/Platform/Input.h/.cpp`
- `src/Engine/Engine/Loop/EngineLoop.cpp` (有効 / 無効と候補窓の位置)、`UIRenderer.cpp` (未確定文字の表示)
- `src/Editor/` の ImGui バックエンド周り (GameView のとき)
- `imm32.lib` のリンク (ビルド定義)

## 受け入れ条件 (このサブ)
spec 5. の 37。
1. 実操作: Runtime.exe `--ui-demo` と Editor の GameView で、名前欄に日本語を入力 → 未確定文字がキャレット位置に下線付きで出る、候補窓がキャレットの近く、確定で text に入る、の撮影 (ユーザーの環境の IME で。撮れない部分は撮れない理由を明記)。
2. InputField 以外 (編集していないとき) は IME が無効で、IME を ON にした状態でも WASD がゲームに届く (実操作)。
3. 未確定文字は sim に入らない: 未確定のまま tick を回してもハッシュが変わらない (一時プローブか selftest で Platform の状態を直接積んで確認)。
4. `replay_verify` PASS (sim 不変の確認)、gold0 maxDiff 0、`check_rules`、ビルド 0 警告。
5. 自動検証できない項目を SELF_EVAL の「検証」に「手動・未自動化」と明記。

## 検証コマンド
- ビルド Debug / Release、`check_rules`、`tools\replay_verify.bat`、実操作 (Runtime.exe / Editor.exe)

## 実装メモ (coder が追記)

SELF_EVAL: sub-13 (round 1)
実装:
  - src/Engine/Platform/Input.h/.cpp: 未確定文字の状態 (`ImeCompositionUtf8` / `ImeCompositionCursor` / `SetImeComposition`)、IME の有効 / 無効 (`SetImeEnabled`)、候補窓の位置 (`SetImeAnchor`)。`HandleMessage` に WM_IME_STARTCOMPOSITION / WM_IME_COMPOSITION / WM_IME_ENDCOMPOSITION を追加 (TextInputActive の間だけ受け持つ。確定文字列は DefWindowProc に渡して WM_CHAR の既存経路へ)。`imm32.lib` は Input.cpp の `#pragma comment(lib)` (Xinput と同じ流儀)。InputSnapshot は 1 バイトも変えていない
  - src/Engine/Renderer/ImGui/ImGuiRenderer.h/.cpp: `ImGuiSetGameOwnsIme(bool)`。ゲームが IME を受け持つ間は ImGui の `Platform_SetImeDataFn` (変換位置の通知) と WM_IME_COMPOSITION の ImGui への転送を止める
  - src/Engine/Engine/UI/UIInputField.h/.cpp: `BuildComposedField` (表示専用。本文のコピーのキャレット位置へ未確定文字を差し込む。選択は置き換え、255 バイト / characterLimit で切る)
  - src/Engine/Engine/UI/UIRenderer.h/.cpp: `SetImeComposition` / `TakeImeAnchor` / `Render(..., imeTarget)`。`PushInputFieldText` が差し込んだ本文を同じ `LayoutView` で組み、未確定の範囲に下線、未確定内のカーソルにキャレットを描き、候補窓の位置 (RT px) を記録。未確定文字のグリフ焼成を Phase 1 に追加
  - src/Engine/Engine/Loop/EngineLoop.cpp: フレーム頭に `ImGuiSetGameOwnsIme` / `SetImeEnabled` / アンカーの換算 (RT px → クライアント px、エディタは `GameMouseArea` の画像矩形) と `SetImeAnchor`、PumpMessages の後に `uiRenderer.SetImeComposition`
  - src/Editor/Windows/Scene/SceneViewWindow.cpp: UI 板の `Render` に `imeTarget=false`
  - src/Engine/Engine/UI/UIInputFieldSelfTest.cpp: (17) IME の 22 項目
技術解説:
  - 技術: Win32 IMM32 の合成メッセージ — 変換中は WM_IME_STARTCOMPOSITION → WM_IME_COMPOSITION (lparam の GCS_COMPSTR = 未確定文字列、GCS_CURSORPOS = その中のカーソル、GCS_RESULTSTR = 確定) → WM_IME_ENDCOMPOSITION が来る。アプリが DefWindowProc に渡さなければ OS は未確定文字を自分では描かない (アプリ描画の流儀。出典: IMM の「アプリが自前で composition window を持つ場合」、SDL / Chromium も同じ)。確定 (GCS_RESULTSTR) だけは DefWindowProc が WM_IME_CHAR → WM_CHAR にして既存の文字キューへ流す。だから確定文字は打鍵と同じ経路 = .rep に載り、未確定は Input の外の表示専用状態。却下: GCS_RESULTSTR を ImmGetCompositionString で読んで自分で文字キューへ積む案 (WM_CHAR と二重になる / 打鍵と別経路で .rep の意味が割れる)
  - 技術: 有効 / 無効 = `ImmAssociateContext(hwnd, nullptr)` (外す) / `ImmAssociateContextEx(hwnd, nullptr, IACE_DEFAULT)` (戻す)。外した窓には IME が付かないので、IME が ON のままでも WASD は変換されず WM_KEYDOWN の生の VK で届く (IME が付いていると VK_PROCESSKEY 0xE5 に化ける)。外す前に `ImmNotifyIME(NI_COMPOSITIONSTR, CPS_CANCEL)` で未確定を捨てる。却下: WM_IME_SETCONTEXT で UI を隠すだけの案 (キー変換は止まらない)
  - 技術: 候補窓 = `ImmSetCompositionWindow(CFS_POINT)` + `ImmSetCandidateWindow(CFS_EXCLUDE)`。除外矩形に未確定の範囲を渡すので、候補一覧が未確定文字の真下に出て文字に重ならない
  - コード: Input.cpp `HandleMessage` の IME 3 メッセージ。入力は textInputActive_ (EngineLoop がフレーム頭に決める。sub-12 で作った信号をそのまま使い、第 2 の信号は作っていない) と imeComposing_ (受け持った変換の終わりまで面倒を見るための印)。出力は imeUtf8_ / imeCursorCp_ (UTF-16 → UTF-8、カーソルは UTF-16 単位 → コードポイント数。片割れサロゲートは U+FFFD) と、戻り値 true (= Win32Window が DefWindowProc を呼ばない)。要の箇所:
    ```cpp
    if ((flags & GCS_RESULTSTR) != 0 && h != nullptr) {
        result = DefWindowProcW(h, WM_IME_COMPOSITION, wparam, lparam); // → WM_IME_CHAR → WM_CHAR (既存の文字キュー)
    } else { result = 0; }
    return true; // それ以外は OS に未確定を描かせない
    ```
  - コード: EngineLoop.cpp フレーム頭 (`input.SetTextInputActive` の隣)。`gameTextInput = uiEditingAtFrameEnd && GameOwnsKeyboard()` を `ImGuiSetGameOwnsIme` と Input に渡し、`SetImeEnabled(hwnd, uiEditingAtFrameEnd || !GameOwnsKeyboard())` で IME 自体の有効 / 無効を決める (エディタで ImGui の入力欄が文字入力を使っている間は IME を外さない。ImGui の欄の変換は従来どおり OS 標準表示)。前フレームの `uiRenderer.TakeImeAnchor()` を RT px → クライアント px に換算して `SetImeAnchor` (エディタは GameView の画像矩形 `GameMouseArea` の幅 / RT 幅の比で拡縮、Runtime はバックバッファ = クライアントなので等倍)。PumpMessages の後に `uiRenderer.SetImeComposition(input.ImeCompositionUtf8(), cursor)`。流れ: Input (メッセージ) → EngineLoop (毎フレーム 1 回渡す) → UIRenderer (描く + アンカーを返す) → 次フレーム頭に IME へ。呼び出し順は 1 本で、sim (tick) は一切読まない
  - コード: UIInputField.cpp `BuildComposedField`。入力: 実体の `UIInputFieldComponent` (const)、未確定 UTF-8、未確定内カーソル。処理: 選択範囲 [a,b) を未確定で置き換えた本文のコピーを作り (入りきらない分は 1 コードポイントずつ後ろから切る = 255 バイトと characterLimit)、caret / selectionAnchor を「a + 未確定内カーソル」へ。出力: コピーと start/end。UIRenderer はこのコピーを **同じ `LayoutView`** に 2 回通す (1 回目 = caret を未確定内カーソルに置いてスクロールとキャレット位置、2 回目 = anchor=start / caret=end にして `View.selection` を未確定範囲の矩形として借りる)。クリック換算 `IndexAtPoint` と描画が同じ `Place` を通る不変条件はそのまま (本文の実体は触らないので、変換中のクリックは実体の caret で換算される)
  - 選ばなかった案: (1) 未確定を UIInputFieldComponent / sim に入れる案 — spec Q2 の推奨と逆で、.rep / ハッシュ / net に載る。(2) 組版 (uitext) に未確定の種別を足して別の見た目にする案 — 表示専用の下線に過ぎず、共通組版の 1 本化を壊す。(3) ImGui の IME ハンドラを全部止める案 — ImGui の欄の変換表示が壊れる。ゲームが受け持つ間だけ止める
  - 前提・落とし穴: (a) 未確定は InputSnapshot / .rep / ハッシュに 1 ビットも入らない (selftest でスナップショットがビット一致)。(b) エディタは ImGui の handler が先に走る。IME 位置の ImGui 通知は `Platform_SetImeDataFn` を差し替えて止め、WM_IME_COMPOSITION は ImGui の handler の前段で捨てる (さもないと ImGui が DefWindowProc を先に呼んで GCS_RESULTSTR を「消費済み」にし、Input が未確定を更新できない)。(c) 受け持ち中は WM_IME_STARTCOMPOSITION / ENDCOMPOSITION を DefWindowProc に渡さない。信号が途中で落ちても imeComposing_ が残る間は ENDCOMPOSITION まで受ける。(d) SceneView の UI 板は imeTarget=false (別の RT で、候補窓の位置を上書きしないため)。(e) EngineLoop の `SetImeEnabled` は毎フレーム呼ぶが状態が変わったときだけ Imm を叩く。ウィンドウが無いとき (hwnd null) は状態だけ更新する。(f) 起動 1 フレーム目から IME は外れる (編集中の入力欄が無いゲームは IME が付かない = 仕様どおり)。(g) 未確定文字のグリフは Phase 1 で焼く (焼成予算 kSdfBakePerFrame に従うので、初めて出る漢字は 1〜数フレーム遅れて出うる)
仕様との差分:
  - [追加] `UIRenderer::Render` に末尾引数 `bool imeTarget = true` を追加 — SceneView の UI 板の Render が GameView の候補窓の位置 (ImeAnchor) を上書きしないため。既定 true で既存の呼び出し (GameView / Runtime / 試験) は変わらない
  - [追加] `ImGuiSetGameOwnsIme` (ImGuiRenderer.h) — spec 5「ImGui と衝突しないこと (R6)」の調停の実体。sub に名前の指定はなかったので最小の自由関数にした。ImGui の IME 位置通知と WM_IME_COMPOSITION 転送だけを止める
  - [追加] SetImeEnabled の条件を `uiEditingAtFrameEnd || !GameOwnsKeyboard()` にした (sub の「編集中の InputField があるときだけ」より広い) — エディタで ImGui の入力欄が文字入力を使っている間に IME を外すと、ImGui の欄の日本語入力が壊れる (回帰) ため。Runtime は GameOwnsKeyboard が常に true なので「編集中だけ」と同じ
  - [追加] 未確定が選択範囲をまたぐとき、表示は選択を置き換えて見せる (確定のときの sim の挙動 = 選択の置き換えと揃えた)。sub に指定はない解釈
  - [未実装] clause (変換中の文節) ごとの強調 (変換対象の文節だけ太い下線など) — 下線は未確定全体に 1 本。sub の「やらないこと」には書かれていないが、sub の要求 (下線、未確定内のカーソル) の範囲に留めた
検証:
  - Debug / Release ビルド (MSBuild MyEngine.sln /m) → どちらも 0 警告 0 エラー (変更した 7 ファイルを touch して再コンパイルし、ログを grep)
  - `MYE_SELFTEST_ONLY=ui,inputactions,characterinput Editor.exe --selftest` (リポジトリ直下、Debug / Release) → どちらも 3 スイート PASS。IME の 22 項目 (取り込みの変換 5 / メッセージの受け持ちと素通し 7 / スナップショットのビット一致 + 同じ打鍵でのワールドハッシュ一致 2 / 差し込み 8) 全 PASS。リポジトリ外から起動すると既存の font テストが「run from the repo root」で FAIL する (既知の作法違反で、直下から起動し直して PASS)
  - Release `Editor.exe --selftest` (fast、134 スイート) → FAIL は modalsynth のみ (既知の別件)。他は全 PASS
  - `tools\check_rules.ps1` → 0 error / 72 warning (すべて既存の rule 7 / 17 の警告。今回触ったファイルは新規なし)
  - `MYE_REPLAY_JOBS=3 tools\replay_verify.bat` → 全 24 ジョブ PASS (441 s。ui を含む。IME は sim に入らないので sim 不変)
  - `tools\shot_verify.bat` → 33 枚 PASS。`Editor.exe --img-diff <golden> <actual> --tol 0` で ui_probe / ui_probe_720p / ui_probe_16x10 / flow_title / ui_widgets / ui_text → 全て maxDiff=0 diffPixels=0
  - 実ウィンドウ (Runtime.exe Debug `--ui-demo`、実 Microsoft IME。PowerShell から keybd_event / mouse_event、スクラッチパッド起動・自分の PID だけ停止): 名前欄を押して編集 → VK_IME_ON (IME 状態 0 → 1) → n i h o n → 「にほn」が名前欄のキャレット位置に**下線付き**で出る、OS 標準の候補窓 (「Press Tab to select」) が未確定の先頭の真下 → Space で「日本」が下線付き + 未確定内のカーソル → Enter で text に「日本」が入る (確定の二重なし)。画像: scratchpad\ime11\01_composing_nihon.png / 02_converting.png / 03_committed.png (切り出し ime11\crops.png)。欄の途中で編集した場合も未確定が途中のキャレットに出て、候補窓がそこに付く (ime11\crops.png)。編集を終えて (Selectable ボタンを押す) IME を ON にして n i h o n を打っても、未確定は出ず text も変わらない (05_typed_while_not_editing.png)
  - 実ウィンドウ (Editor.exe Release、`--project <スクラッチパッドの新規プロジェクト> --ui-demo`、GameView で Play): GameView の名前欄で VK_IME_ON → 同様に下線付きの未確定と、候補窓が RT → クライアント換算どおり未確定の先頭の真下 (ed2\c1_composing.png、c1_zoom.png)、確定で「日本」(c3_committed.png)。ImGui の入力欄 (Hierarchy の Search) で同じ操作 → OS 標準の未確定表示と候補窓が従来どおり出て、確定で入る (ed2\e1_crop.png) = ImGui と取り合っていない。GameView の Toggle を押して編集を終えると、VK_IME_ON を送っても IME 状態は 0 のまま (入力コンテキストが外れている)、n i h o n を打っても何も出ない (ed2\f1_not_editing.png)
  - ユーザーの IME の状態: 上のプローブで IME を ON にしたのは起動した Runtime / Editor の窓の中だけ。終わりに VK_IME_OFF を送って状態 0 を確認し (Runtime)、Editor はプロセスごと終了。起動前後でフォアグラウンド (別プロセスの窓) の IME 状態は同じ (問い合わせ値 -1 = 取得不可のまま)、タスクバーの入力モード表示は起動前 (A) のまま。クリップボードは触っていない
  - 手動・未自動化: 上の実ウィンドウ操作 (本物の IME と入力経路が要るため selftest 化できない)。Editor の撮影は PowerShell の CopyFromScreen (候補窓は別ウィンドウなのでバックバッファ撮影に写らない)
  - 未実施: Debug の `--selftest-full`、`net_verify`、「IME ON の状態で WASD がゲームへ届く」の直接観測 (`--ui-demo` が WASD に反応しないため。代わりに「編集していないとき IME が外れている (VK_IME_ON を送っても状態が 0 のまま)」を観測。IME が付いていなければ WM_KEYDOWN は VK_PROCESSKEY にならない、という Win32 の仕様に依る推論)、複数行の欄での未確定の折り返し (selftest は文字列の差し込みまで。複数行の実画面は未観測)、パスワード欄・整数欄の実画面、高 DPI
自己採点 (1-5):
  仕様適合: 4 — sub のやること 1〜5 と受け入れ 1〜5 を実装 / 観測。文節ごとの強調は未実装 (要求は下線 + カーソル)、WASD の直接観測は推論で代替
  正しさ: 4 — 実 IME で Runtime と Editor の GameView / ImGui の 3 経路を観測、selftest 22 項目、sim 不変は replay 24 ジョブ + gold0 maxDiff 0。複数行・パスワード・高 DPI は未観測
  コード品質: 4 — 既存の信号 (TextInputActive) を再利用し、組版は既存の LayoutView を 2 回通すだけ。Platform の状態は 3 つの小さい関数に収めた。EngineLoop のフレーム頭の塊がやや厚い
  テスト: 4 — Platform / 差し込み / ハッシュ・スナップショット不変は自動。実 IME との結線は実ウィンドウでのみ (手動・未自動化)
不安・質問:
  - Editor で ImGui の入力欄にフォーカスがある間も、sim にはキーのエッジ (Ctrl+A / Delete など) が届き、編集中の GameView の欄が巻き込まれて消えた (プローブ中に観測: ImGui の Search で Ctrl+A → Delete を送ったら GameView の名前欄の本文が空になった)。M111 以前からの挙動で IME とは無関係と見ているが (GameOwnsKeyboard は貼り付けの門にしか使われていない)、仕様の範囲外なので触っていない。別件として扱うかの判断を
  - 起動 1 フレーム目から IME を外す (編集中の入力欄が無いゲームは IME が付かない) のは仕様どおりだが、Runtime の他の用途 (将来のチャット欄を C# スクリプトで自前に作るなど) が IME を使えなくなる。必要になったら「ゲームが IME を要求する API」が要る (今回は作っていない)
触ったファイル:
  - src/Engine/Platform/Input.h
  - src/Engine/Platform/Input.cpp
  - src/Engine/Renderer/ImGui/ImGuiRenderer.h
  - src/Engine/Renderer/ImGui/ImGuiRenderer.cpp
  - src/Engine/Engine/UI/UIInputField.h
  - src/Engine/Engine/UI/UIInputField.cpp
  - src/Engine/Engine/UI/UIRenderer.h
  - src/Engine/Engine/UI/UIRenderer.cpp
  - src/Engine/Engine/UI/UIInputFieldSelfTest.cpp
  - src/Engine/Engine/Loop/EngineLoop.cpp
  - src/Editor/Windows/Scene/SceneViewWindow.cpp
  - plans/m111-ugui/sub-13.md (実装メモ)
申し送り:
  - 一時プローブはスクラッチパッドの PowerShell (ime_probe.ps1 / ime_lib.ps1) とスクラッチパッドの新規プロジェクト (edproj) だけで、リポジトリには何も足していない。grep で残りなし (`git status` に plans と上記 src 以外の変更なし)。assets\editor_settings.json は生成されていない
  - sub-14 以降: SimSnapshot / .rep / net / ABI の版は上げていない (InputSnapshot も不変)。IME のドキュメント (engine_spec、ADR、test_checklists の手動項目 = 日本語 IME での未確定表示・候補窓・非編集時 IME 無効) は sub-15 で書く。README 的な注意: IME の実機確認は Windows の Microsoft IME で行い、`ImmAssociateContext` で外した窓は IME が OFF 表示になる
  - 複数行・パスワードの欄の IME 実画面、高 DPI での候補窓の位置は未観測。reviewer が見るなら Editor.exe `--project` + `--ui-demo` の GameView (Play) が早い

## フィードバック履歴
- round 1 (2026-12-13): OK
  - 追加 4 件と未実装 1 件 (文節ごとの強調) を追認し、spec 4.1 19 に明記した。
  - 受け入れ 2 (WASD) は、「編集していないとき、VK_IME_ON を送っても IME 状態が 0 のまま」の観測と、Win32 の VK_PROCESSKEY の仕様からの推論で代えた。reviewer が WASD を読むデモで直接観測できれば、なおよい。
  - 質問 1 (ImGui に打っている間もキーが届く) は R9 として別件にした。質問 2 (IME を要求する API) は後回しにした。
