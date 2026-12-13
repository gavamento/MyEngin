# M111 uGUI の続き — REVIEW round 2

- 対象: `6b7215966076d86732aadef54022282001c66758..172ba706` (round 1 の範囲 + 修正コミット 172ba706 M111o)。重点は 172ba706 の差分
- 日付: 2026-12-13
- 画像・ログの置き場: `C:\Users\akita\AppData\Local\Temp\claude\s\851732843554\scratchpad\` (以下 `<sp>`)。round 2 の画像は `<sp>\r2shots\`

```
REVIEW: PASS
round: 2
軸 (1-5):
  製品の深度: 4 — 既定の構成 (TTF もフォントの表も無い。リポジトリの既定) で InputField のクリックとドラッグが字に一致するようになった。Create > UI > Input Field は、フォントアセットのあるプロジェクトではパスの昇順で先頭のフォントを入れ、無いプロジェクトでは 0 のまま WARN と Inspector の注意を出す (どちらも実画面で確認)。font 0 に戻した欄のずれ (R10) と、未実在のパスの登録 (R11) は、既知の制限・別件として spec と docs に記録されている。減点は、複数行の欄の「Enter で確定」の種類と、変換中の折り返しを実画面で見ていないこと
  機能性: 4 — review-1 の #1〜#3 を元の操作で消し込んだ。selftest-full は既知の 3 件以外 PASS、shot_verify 33 枚 PASS、check_rules 0 error。減点は、net_verify と replay_verify を自分では完走できなかったこと (下の「未実行」。メモリ不足で、背景のコマンドが Claude Code に止められた)
  ビジュアルデザイン: 4 — <sp>\r2shots\combo_mouse.png (クリックとドラッグが目印と一致する)、combo_ime.png / ime1_x4.png (変換中はプレースホルダが消える)、ed_none_insp.png / ed_none_tip.png (黄色の注意と ja のツールチップ)、font_text_insp.png (Create が a_fonts\first.ttf を入れる)、uidemo1080_sys.png / uidemo1080_emb.png。入力欄の文字が小さくなった件は、直さなくてよいと判断した (下の「planner の should への判断」)
  コード品質: 4 — 判定を純関数 `uitext::InputFieldAdvanceMismatch` にまとめ、描画の WARN と Inspector が同じ式を使う。sim・ハッシュ・ABI には触れていない。Engine の factory は AssetDatabase を知らず、フォントは呼び元 (Editor の CreateMenu) が選ぶので、依存の向きが守られている。FirstGuidOfType は最小値を選ぶので、走査順に依らない (規則 7 の WARN +1 は planner が許容済み)。仕様の「差分」に無い変更は見つからなかった (selftest suite `createmenu`、`HasDefaultFace`、`FirstGuidOfType` は SELF_EVAL の [追加] に記載がある)
指摘: なし
検証した手段:
  - ビルド: 172ba706 で MSBuild (/m) の Release|x64 と Debug|x64 → どちらも exit 0、warning / error の行なし
  - selftest: bin\x64\Debug\Editor.exe --selftest-full をリポジトリ直下から非表示で実行し、`total 155 suites, 3 failed` (1419 s)。FAIL は modalsynth (既知)、browserembedproc と terminalconpty (非表示起動の既知) の 3 件だけ。ui PASS、createmenu PASS (ログ <sp>\selftest_full2.log)
  - check_rules: pwsh tools\check_rules.ps1 → `0 error(s), 73 warning(s)`。増えた 1 件は AssetDatabase.cpp:477 の規則 7 (FirstGuidOfType、planner が許容済み)
  - shot_verify: tools\shot_verify.bat → `[PASS] screenshot regression (33 shots, warp, ...)` exit 0、208.7 s (ログ <sp>\r2_shot.log)。golden を --update で書き換えてはいない
  - 実ウィンドウ (送る前に、窓を topmost にし、WindowFromPoint の最上位窓が自分の窓であることを毎回確かめた。確かめられなければ止める作り = <sp>\r2.ps1 の Guard)
    - #1: Runtime Release `--ui-demo` を --font-embedded なしで起動 (システムフォント YuGothM.ttc の構成、960x540、副モニタ)。開いたままの Dropdown を閉じるクリックを 1 回入れてから、名前欄 client (330, 519) をクリック → キャレットが x=330 の目印の上に来る。x=300→360 のドラッグ → 選択の左右端が x=300 と x=360 の目印に一致する (<sp>\r2shots\combo_mouse.png。4 倍に拡大し、赤い目印は x=300/330/360)。review-1 の症状 (x=330 → 302、x=300→360 → 292..315) は消えた
    - #2: 同じ Runtime の空の整数欄をクリックし、IME を ON にして "12niho" を打つ → 下線付きの "１２にほ" だけが出て、プレースホルダは描かれない。予測変換の窓は欄のすぐ下に出る。Escape で取り消すとプレースホルダが戻る (<sp>\r2shots\combo_ime.png 3 段 = 編集開始 / 変換中 / 取り消し後、ime1_x4.png)
    - Create (デモなしのスクラッチのプロジェクト、Release Editor)
      - フォントアセット無し (<sp>\r2none、--lang ja): ゲームオブジェクト > UI > 入力欄 (Input Field) → ログに `[WARN ] [ui] InputField 'Input Field' uses the default font without a metrics table - clicks will not line up with the glyphs. Assign a font asset to its UITextStyle.` が 1 行だけ出る (シーンビューの板に描かれた時点で出る。<sp>\r2_ed_none.log)。Inspector の入力欄に黄色の「⚠ 文字が既定フォントです」、ホバーで ja のツールチップが出る (ed_none_insp.png / ed_none_tip.png)
      - フォントアセット有り (<sp>\r2font、--lang en。同じ TTF を assets\b_fonts\second.ttf と assets\a_fonts\first.ttf に置いた): Text と Placeholder の UITextStyle.font がどちらも `a_fonts\first.ttf` (パスの昇順の先頭) になり、UIInputField に注意は出ず、ログに InputField の WARN は無い (font_text_insp.png / font_ph_insp.png / font_root_insp.png)
    - #3: 172ba706 の GameViewWindow.cpp:85-87 と LocalizationTable.inl の GameView_ResUltrawide を読んだうえで、coder の実画面 (<sp>\s16\shots\ja_gv.png / gv1.png を切り出した <sp>\r2shots\gv_both.png) で、ja と en の両方に「2560x1080 (21:9)」が出ていることを見た。自分ではこの一覧を撮り直していない
    - review-1 で未確認だった複数行 (一部): r2font で Create した欄を 1600x800、lineType を「Multi Line (Enter inserts a new line)」にして Play し、"abc" Enter "def" Enter "ghi jkl ..." と打つと 3 行になる。↑ で 2 行目へ移り、打った字は 2 行目の末尾に入る (<sp>\r2shots\ml10.png / ml11.png)。画素が小さく、行末の 1 字が残っているかまでは読み取れない
  - 読んだ範囲: sub-16.md (SELF_EVAL と VERDICT)、spec.md の D28 / 4.1 の送り幅 (203-208 行) / 受け入れ条件 36 / R10・R11、172ba706 の src・docs・engine_spec の差分全部 (DemoContentUi、UIWidgetFactory、CreateMenu と CreateMenuSelfTest、AssetDatabase::FirstGuidOfType、UITextShape::InputFieldAdvanceMismatch、UIRenderer の CollectComposingPlaceholders / WarnInputFieldFontOnce、InspectorWindow、GameViewWindow、LocalizationTable、ADR-044、ui-authoring、test_checklists、engine_spec §6.17)。InputField を作る呼び出しは CreateMenu.cpp:419 と DemoContentUi.cpp:460 の 2 か所だけ (残りは selftest) で、作る経路の漏れは無い
  - 未実行 (理由):
    - net_verify / replay_verify: shot_verify の後に同じ背景のコマンドで続けて実行したが、net_verify の case A の途中で、Claude Code がメモリ不足を理由に背景のコマンドを止めた (結果の行は出ていない。<sp>\r2_net.log)。止められたコマンドは自分から再実行しない指示なので、そのままにした。参考: coder は同じコミットで `MYE_REPLAY_JOBS=3 tools\replay_verify.bat` → `all 24 jobs passed in 508.4s` を報告している (sub-16 の SELF_EVAL)。net_verify は sub-16 でも誰も実行していない。172ba706 は `--ui-demo` の欄の sim の入力 (フォント) を変えたので、司会がメモリに余裕のあるときに 2 本を実行し直すことを勧める。止められた後、Runtime / Editor / Server のプロセスは残っていない
  - 未確認 (round 1 から残るもの): 高 DPI (モニタが 2 枚とも 96 DPI)、ゲームパッド (接続なし)、複数行の「Enter で確定」と変換中の折り返し、ボードの RT のヒステリシス、ワールド追従 UI のクリック、IsPending の表示、回転した要素の影、ja 画面での UIEvents
planner の should への判断 (入力欄の文字が小さくなった件): 直さなくてよい (指摘にしない)
  - 根拠: 1920x1080 で撮って測った (<sp>\r2shots\uidemo1080_sys.png / uidemo1080_emb.png、切り出しは ud_sys_crop.png / ud_emb_crop.png)。リポジトリの既定 (システムフォント) の構成では、欄の文字の字面は約 11 px (ディセンダまで 14 px)。隣の WIRED は 9 px、見出し "INPUT FIELD NAME / ..." は 11 px で、ほぼ同じか欄の方が大きい。小さく見えるのは `--font-embedded` (golden と shot_verify の構成) で、周りの 8x8 が 14 px と太いためだけ (golden で旧 8x8 は字面 7 px、MPLUS1p は字面 5〜7 px と細い。r2_oldnew_inputs.png)
  - fontScale を上げると、golden ui_widgets と、台本のクリック位置から決まる添字 (replay の ui ペアの値) がまた変わる。既定の構成で隣より小さくないので、作り直す価値は低いと判断した
  - 960x540 では字が小さく、"Mozart" の字形が潰れる (combo_mouse.png)。1080p では読める (ud_sys_crop.png)。デモの窓の大きさの問題で、欄の作りの問題ではない
後始末:
  - クリップボード: 書き換える操作はしなかった。開始時と終了時に Get-Clipboard -Raw の長さ (7 文字) が同じであることを確かめた
  - IME: ON にしたのは自分の Runtime (PID 47208) の窓だけ。WM_IME_CONTROL の IMC_SETOPENSTATUS で ON (OpenStatus 1) にし、閉じる前に同じ方法で 0 に戻し、IMC_GETOPENSTATUS で 0 を確かめた (開始時も 0)
  - プロセス: 自分が起動した Runtime (47208、--screenshot の 2 本) と Editor (35760 / 49896 / 32952、プロジェクトが見つからなかった 23740) だけを止めた。selftest-full (31060) は自然に終わった。shot / net / replay の背景のコマンドは、メモリ不足で止められた。残っている Editor / Runtime / Server は 0
  - リポジトリ: git status は、既存の plans の変更 2 件 (harness.md / sub-16.md) とこの review-2.md だけ。assets\editor_settings.json は作られていない。一時の道具 (r2.ps1) とプロジェクト (r2none / r2font) はスクラッチパッドにだけ置いた
前回指摘の消込:
  1. [major] 既定フォントが表なしのとき InputField のマウス → キャレットがずれる — 解消。planner が D28 (作る経路でフォントアセットを入れる + font 0 の不一致は WARN と Inspector の注意) を選び、spec 4.1 の「既存の WARN」の誤り (spec.md:206) と受け入れ条件 36 を直した。元の操作で一致を確認した (combo_mouse.png)。Create の両方の構成も確認した。font 0 に戻した欄のずれは R10 として docs 3 か所 (ADR-044 / ui-authoring 4.7 / engine_spec §6.17) と test_checklists に書かれている
  2. [minor] IME の変換中にプレースホルダが重なる — 解消。UIRenderer::CollectComposingPlaceholders が、未確定文字を差し込んで描く欄のプレースホルダを描画で飛ばす。sim の条件 (UIWidgets.cpp:1523) とハッシュは不変。実画面で確認した (combo_ime.png)
  3. [minor] 「2560x1080 (21:9)」の表記 — 解消。GameViewWindow.cpp:85-87 と Tr の GameView_ResUltrawide (ja / en)。画面は coder の撮影で確認した (gv_both.png)
```
