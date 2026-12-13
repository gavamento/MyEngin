# sub-13: InputField の IME (未確定文字の表示と候補窓、有効/無効)

- 依存: sub-11
- 状態: 未着手
- 往復: 0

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

## フィードバック履歴
