# sub-11: InputField の基本 (キーボード編集・表示・プレースホルダ・パスワード・Create メニュー)

- 依存: sub-07
- 状態: 未着手
- 往復: 0

## やること
spec 4.1「19. InputField」のうち、キーボードだけで完結する編集と表示。

0. (sub-10 round 1 からの持ち越し、should)
   - UITextShape.cpp の色名の表のコメント「TMP の色名の値。記憶による」を、出典 https://docs.unity3d.com/Packages/com.unity.ugui@1.0/manual/StyledText.html (Unity uGUI の Rich Text の表) に直す。値は変えない。
   - InputField の組版は、richText = false で呼ぶ (sub-10 の申し送り)。

1. **UIInputField** コンポーネント (ハッシュ対象 + UiAux、末尾 TypeId)。フィールドは spec 4.1 19 の全部 (マウス・選択の値も今作る — sub-12 でレイアウトを変えない)。String256 の 2 つは**どこで書いても尾部ゼロ** (エンジン内の編集・Inspector・SetInputText)。Inspector の列挙 (contentType / lineType)。
2. **sim** (`uiwidgets::Update` の中、simulateScripts の門): 
   - 編集の開始 (pressBegan がこの根 / フォーカス中の UINavSubmit)、終了 (Enter・Escape・他を押す・フォーカス移動)。開始で originalText = text、キャレットは末尾。
   - 文字の挿入 (`InputSnapshot.chars`、選択の置き換え、contentType / characterLimit / 256 バイト、多バイトの途中で切らない)。
   - Backspace / Delete / ← / → / Home / End: keys のエッジ + リピート (30 tick 待ち・3 tick ごと、仮置き。状態は隠しフィールド)。
   - Enter / Escape の規則 (lineType / restoreOnEscape)。
   - 編集中は Evaluate の UINavSubmit / UINav* / UINavCancel を InputField 以外へ流さない (spec D22)。Evaluate と Update の受け渡しは `uiinteract::TickEvents` (tick 内の一時値、snapshot に載せない)。M75b の申し送り「prevSurf は Evaluate の最後で進む」に注意。
   - tick 内イベント (TickEvents) に submitted / endEdited を足す (sub-14 が読む)。text が変わった tick は `changed`。
   - `UIInteractionState` のレイアウトは変えない (SimSnapshot v82 のまま)。変える必要が出たら planner へ (版上げを伴う)。
3. **表示** (描画の上書き、M75g の `kVisText` と同じ形): textGraphic の要素の位置・UITextStyle で text を描く (sub-07 の組版、richText は強制 off)。空ならプレースホルダを描き、空でなければ隠す。パスワードは '*'。キャレット (編集中、`(tick − 最後に編集した tick)` から 30 tick 周期の点滅)、選択範囲の矩形 (sub-12 で操作が付くが描画はここで)。横スクロール (1 行) / 縦スクロール (複数行) は状態を持たない純関数 (sub-12 のクリック位置の換算と共有)。
4. **Create > UI > Input Field**: `UIWidgetFactory` に足す (根: UIElement panel + UISelectable + UIInputField + RectTransform、子: Text と Placeholder、どちらも UITextStyle 付き)。プレハブ往復の selftest (EntityRef の再マップ)。
5. `--ui-demo` の末尾に InputField を 3 つ (名前 (標準)・パスワード・整数) — 見た目を作り込む。`UiDemoScriptInput` (台本) に「名前欄を押す → 打つ → Backspace → Enter」と「整数欄に文字を打って弾かれる」を足し、`ui` replay ペアの被覆にする (台本の罠は m75-ugui.md の M75f/g の申し送り: キーは丸ごと置換、離す tick は根の上)。`ui_widgets` golden を更新。
6. 合成入力の文字 (`SynthLaneInput`、`Input.cpp:380-398`) は既に乗っている — InputField が読むようになるので、合成入力を使う replay ペアで InputField を置いたシーンがあれば結果が変わる (今は `--ui-demo` だけのはず。確認して SELF_EVAL に)。

## やらないこと (このサブでは)
- マウスでのキャレット・ドラッグ選択・Shift 選択・Ctrl+A/C/X/V・複数行の改行入力の確認 (sub-12)。IME (sub-13)。ABI (sub-14)。

## 触る場所 (planner の見立て)
- `src/Engine/Core/Ecs/Components.h/.cpp`
- `src/Engine/Engine/UI/UIWidgets.h/.cpp` (Update)、`UIInteraction.h/.cpp` (TickEvents、編集中のナビの抑止)、`UIRenderer.cpp` (上書き)、`UIWidgetFactory.*`
- `src/Engine/Engine/Demo/DemoContentUi.cpp` (ショーケースと台本)、`src/Editor/Widgets/CreateMenu.cpp`、`InspectorWindow.cpp`、`LocalizationTable.inl`
- `src/Engine/Engine/UI/UIScrollSelfTest.cpp` / `UISelfTest.cpp` か新しい `UIInputFieldSelfTest.cpp`
- `tests/golden/ui_widgets.png`

## 受け入れ条件 (このサブ)
spec 5. の 31〜35, 38。
1. 編集規則の selftest (Evaluate + Update に合成入力を流して text / caret / editing / changed / TickEvents を照合): 挿入・削除・移動・リピート・Enter・Escape (restore on/off)・contentType 4 種・上限・256 バイト・多バイト境界。
2. 尾部ゼロの selftest。
3. 編集中の Space と UINavSubmit・フォーカス移動の selftest。
4. 表示の絵 (`--ui-demo`、編集中のキャレット・プレースホルダ・パスワード・長い文字列の横スクロール)。
5. `replay_verify` PASS (`ui` ペアの台本に文字入力)。`--hash-dump` で text がハッシュに入っていることの確認値を SELF_EVAL に。
6. Create メニューの子構成とプレハブ往復の selftest。
7. gold0 maxDiff 0、`ui_widgets` 更新 (差分は InputField の矩形の中だけ)、`check_rules`、ビルド 0 警告。

## 検証コマンド
- ビルド Debug / Release、`--selftest` (UI 系)、`check_rules`、`tools\shot_verify.bat`、`tools\replay_verify.bat` (`MYE_REPLAY_JOBS=3`)
- `Editor.exe --ui-demo --replay-verify cache\golden_ui.rep --hash-dump X --hash-dump-tick N` (M75g の手順)

## 実装メモ (coder が追記)

## フィードバック履歴
