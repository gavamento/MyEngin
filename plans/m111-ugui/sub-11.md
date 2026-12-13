# sub-11: InputField の基本 (キーボード編集・表示・プレースホルダ・パスワード・Create メニュー)

- 依存: sub-07
- 状態: OK (commit bc613a01)
- 往復: 1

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
SELF_EVAL: sub-11 (round 1)
実装:
  - src/Engine/Core/Ecs/Components.h / Components.cpp — UIInputFieldComponent (TypeId 104、hashed + UiAux、sizeof 600 の static_assert) を追加。text / originalText は String256 (kInputFieldTextBytes)、textGraphic / placeholder (EntityRef)、caretColor / selectionColor / caretWidth、caret / selectionAnchor / characterLimit / contentType / lineType (kInputContent* / kInputLine*)、隠しの repeatKey / repeatTicks / idleTicks (kFieldHidden でもハッシュ・保存される)、editing / readOnly / restoreOnEscape。TypeId 103 は UITextStyle が使用済みなので 104。
  - src/Engine/Engine/UI/UIInputField.h / .cpp (新規、namespace mye::uiinput) — 編集規則 (sim) と表示の配置。BeginEdit / EndEdit / InsertCodePoint / ApplyEditTick / Update / EditingField、表示用の BuildDisplayText / CaretVisible / DisplayStyle / LayoutView。LayoutView は状態を持たない純関数で、sub-12 のクリック → キャレット変換と共有する。
  - src/Engine/Engine/UI/UIInteraction.h / .cpp — TickEvents に keyEdges[32] / pointerPressEdge / submitTarget / submitted / endEdited を追加 (UIInteractionState は無変更 = SimSnapshot v82 のまま)。編集中は UINav の方向・Submit を無効にし (D22: Space は文字、矢印はキャレット)、編集中でない Submit は submitTarget に積む。
  - src/Engine/Engine/UI/UIWidgets.h / .cpp — Update の events を非 const に変え、Dropdown より前に uiinput::Update を呼ぶ (Escape を InputField が受けたら ev.cancel を落とし、開いた Dropdown を巻き添えで閉じない)。IsWidgetRoot に UIInputField を追加。VisualOverride に kVisInputText (bit 5) と inputOwner を追加し、CollectVisualOverrides で textGraphic に「表示用の文字 (パスワードは '*')」を差し替え、text が空でなければ placeholder を kVisHidden にする。
  - src/Engine/Engine/UI/UIRenderer.h / .cpp — PushInputFieldText (新設)。選択矩形 → PushStyledText → キャレットの順に、文字の要素の矩形でシザーして描く。フェーズ 1 の先焼きは inputText のとき DisplayStyle (richText 強制 off) で焼く。
  - src/Engine/Engine/UI/UIWidgetFactory.h / .cpp:CreateInputField — 根 (白い UIElement 160x30 + UISelectable + UIInputField)、子 Text / Placeholder (ともに UIElement kind 1 + UITextStyle、余白 10/6/10/7、align 3)。
  - src/Editor/Widgets/CreateMenu.h / .cpp、LocalizationTable.inl — Create > UI > Input Field (Create_UIInputField、EN/JA 両方)。EditorComponentCatalog.cpp に UIInputField (ICON_FA_I_CURSOR)。InspectorWindow.cpp の kEnumFields に contentType (5 択) / lineType (3 択) を EN/JA で追加。
  - src/Engine/Engine/UI/UITextShape.cpp — 0. 色名表のコメントを Unity uGUI の Rich Text の表 (出典 URL) に直した。値は無変更。
  - src/Engine/Engine/Replay/SimSnapshot.h — コメントだけ (「M111k の UIInputField = TypeId 104 は上げていない」)。kSimSnapshotVersion は 82 のまま。
  - src/Engine/Engine/UI/UIInputFieldSelfTest.cpp (新規) + UISelfTest.h/.cpp — RunUIInputFieldSelfTest。RunUISelfTest の末尾から呼ぶ。
  - src/Engine/Engine/Demo/DemoContentUi.cpp — --ui-demo の末尾に WidgetInputs の箱 (名前 / パスワード / 整数の 3 欄)。UiDemoScriptInput に ch (1 文字の文字キュー) を持つ Step と入力欄の台本を追加し、kPeriod を 490 → 570 に変更。毎 tick lane0.chars / charCount を置き換える。
  - tests/golden/ui_widgets.png — 更新 (--update は使わず、撮った actual を 1 枚だけコピー)。
  - build/Engine.vcxproj(.filters) — tools\gen_project_files.ps1 の再生成 (新規 3 ファイル)。
技術解説:
  - 技術: 固定 tick の入力欄 = 「純関数の編集 tick + アーキタイプ走査の外側の明示キー」。uiinput::Update は UIInputField を持つエンティティを entity.index 昇順にソートして 1 つずつ処理する (ハッシュコンテナ・アーキタイプの並びに依らない。AGENTS 4.2)。編集の中身 ApplyEditTick(f, in, keyEdges, cancel) は InputSnapshot とそのエッジ配列だけを読むので、ヘッドレスの selftest からも同じ関数を呼べる。
  - 技術: 文字の挿入は「選択を消した後の文字列 after」に対して受理判定する (Accepts)。整数は '-' が先頭 (at == 0) かつ after が '-' で始まらないときだけ、小数はさらに '.' を 1 個だけ、英数字は ASCII のみ、標準・パスワードは 0x20 以上 (0x7F を除く)。改行は Enter からだけ入り (lineType == 2 かつ標準 / パスワード)、InputSnapshot.chars が制御文字を落とすことと整合する。characterLimit はコードポイント数 (after + 1 > limit なら拒否)。拒否された文字は選択を壊さない。
  - 技術: 255 バイト上限 — String256 は終端 NUL を残すので本文は最大 255 バイト (仕様の「256 バイト」は NUL を含む文字配列の長さと解釈)。Splice は新しい長さ > 255 なら何も書かず false を返すので、多バイト文字は途中まで書かれず丸ごと捨てられ、続く 1 バイト文字は入る (selftest: 254 バイトの後ろへ「あb」→ b だけ入る)。Splice の最後に必ず memset で終端以降を 0 にするので、String256 の「尾部が必ず 0」(ハッシュ・保存・レプリカの一致) が編集のたびに保たれる。BeginEdit / ApplyEditTick は先頭で Normalize して、Inspector や古いデータの残骸も掃除する。
  - 技術: キーリピート — repeatKey / repeatTicks を component に持つ (hashed)。押した tick にエッジで 1 回、repeatTicks >= 30 から (t-30) % 3 == 0 の tick で 1 回、離したら 0 に戻す。repeatTicks は 33 を超えたら 3 引いて有界にする (位相は保つ)。リピートするのは Backspace / Delete / ← / → のみ (Home / End はエッジだけ)。新しいキーを押すとそのキーが引き継ぐ。時間は tick の数だけで、実時間・描画フレームを使わない。
  - 技術: 点滅 — 仕様の「最後に編集した tick」の代わりに idleTicks (hashed) を持つ。編集中に毎 tick 1 進め (60 で 1 周)、文字を打つ / キャレットを動かすと 0 に戻る。CaretVisible = (idleTicks / 30) % 2 == 0。描画側が現在の tick を知らなくても済む (UIRenderer は tick を持たない)。却下した案: lastEditTick + 描画へ tick を渡す (描画に sim の時刻を引き込む)。
  - 技術: 編集中の入力抑止 (D22) — UIInteraction の nav 部で EditingField(world, state.focused) が非 null の間は UINav 方向と Submit を読まない。Space は UINavSubmit に割り当てられているが文字キューで文字として入り、Down はフォーカスを動かさず、← → はキャレットを動かす。確定は UINav ではなく生の VK_RETURN のエッジ (keyEdges) で判定する (Space が確定にならないように)。取り消しは UINavCancel (ev.cancel) か VK_ESCAPE のエッジ。却下した案: UINavSubmit を確定キーにする (Space で確定してしまう)。
  - 技術: 編集の開始 / 終了 — 開始は「押下の began (ev.pressBegan == e)」か「フォーカス中の Submit (ev.submitTarget == e)」。開始した tick は何も読まない (Submit した Enter が即確定にならない、押下と同時の文字が入らない)。終了は フォーカス移動 / 使えなくなった / 他を押した (pointerPressEdge && pressBegan != e)。OnEndEdit は ev.endEdited、OnSubmit は ev.submitted、値の変化は state.changed。authored の editing = true はフォーカスが無ければ最初の tick で終わる (整合しない状態を持ち越さない)。
  - 技術: 表示 — 共通の組版 (uitext::ShapeStyled) を 1 本だけ使う。BuildDisplayText は本文 (パスワードは '*' × コードポイント数) の末尾に番兵 U+0001 (幅 0 の制御文字) を付ける。Shape は末尾の空行を数えないが、末尾が制御文字なら行として数えるので、改行で終わる文字のキャレットが次の行の頭に出て、AlignY の高さ計算も描画と一致する。LayoutView は 1 行なら矩形より長いとき列を左揃えへ、複数行なら行を上揃えへ寄せ直して組み直し (中央揃えのまま長い文字がはみ出すと頭が矩形の外へ出るため)、コードポイントごとの x / xEnd / 行の表を作る。キャレット = 表の点、選択 = 行ごとに繋いだ矩形、スクロール = 1 行は max(0, caretX + caretWidth - rectW)、複数行は max(0, caretY + lineH - rectH) (キャレットが見える最小量)。非編集中はスクロール 0・選択なし。
    抜粋 (UIInputField.cpp:LayoutView):
      `out.scrollX = std::max(0.0f, out.caretX + std::max(f.caretWidth, 0.0f) - rectW);`
  - 技術: 描画 — M75g の kVisText (Dropdown の表題) と同じ「VisualOverride による差し替え」。CollectVisualOverrides が textGraphic に kVisText | kVisInputText と表示用の文字を渡すので、フェーズ 1 の先焼き (BakeSource) もパスワードの '*' を焼ける。フェーズ 2 の kind 1 で kVisInputText を見たら PushInputFieldText を呼ぶ。内部で curScissor_ を文字の矩形に絞って (回転 / スケール付きは切らない)、選択クアッド → PushStyledText (originX/Y をスクロール分ずらす) → キャレットクアッドの順に積み、最後にシザーを戻す。sim へ書くのは入力欄の component だけで、UIElement.text へのミラーはしない (D23)。
  - コード: Update の流れ — fields を index 昇順に並べ、各欄で (1) editing なら 続けられない条件を判定して EndEdit + endEdited、(2) editing でなく usable で pressBegan / submitTarget が自分なら BeginEdit + state.focused = e して continue、(3) それ以外 (編集中) は ApplyEditTick を実行して textChanged → state.changed、submitted、ended を TickEvents に反映。Escape / Cancel を受けた (ended) ときは events.cancel = false にして UpdateDropdowns に渡す。呼び出し元は uiwidgets::Update の先頭 (TickRunner が simulateScripts のときだけ呼ぶ = エディタの非 Play では編集されない)。
  - コード: ApplyEditTick の順序 — 文字 (読み取り専用は受けない) → Backspace / Delete / ← / → / Home / End (エッジ + リピート) → Escape / Cancel (restoreOnEscape なら AssignText(text, originalText) で戻して EndEdit) → Enter (lineType 2 は挿入、それ以外は EndEdit + submitted)。Escape を Enter より前にしたので、同じ tick に両方来たら取り消しが勝つ。
  - コード: DemoContentUi.cpp — 名前の欄は BeginEdit + UIElement.focused = 1 を authored で持つ。uiinteract::Evaluate が最初の 1 回だけ authored の focused を拾う (adoptedAuthored) ので、Runtime が撮る golden にはキャレットと長い文字の横スクロールが写る。台本の Step は { from, to, x0, y0, x1, y1, buttons, vk, wheel, ch } で、ch は 1 tick 区間に 1 文字だけ入れる。文字キューとキーは毎 tick 丸ごと置き換える (同じフレームの 2 本目以降の tick が前の tick の入力を引き継ぐため。OR にするとエッジが立たない)。
  - 前提・落とし穴: (1) String256 のハッシュは 256 バイト全部を畳むので、尾部が 0 でないとリプレイが割れる。text を直接書く経路 (Inspector・JSON・ABI) は既存の ZeroStringTail / FieldFromJson / SetComponentField が尾を 0 にする。(2) kFieldHidden の repeat* / idleTicks もハッシュ・保存に入る (SimSnapshot は生のカラムバイトなので sizeof 600 の static_assert で暗黙パディングを禁止)。(3) UIInteractionState のレイアウトは変えていない。TickEvents は tick ごとに作り直す一時データなのでスナップショットに入らない。(4) richText は InputField の文字では強制 off (sub-10 の申し送り。キャレットの位置がタグを除いた文字列の位置と食い違うため)。(5) 台本の押下は離す tick も欄の上に置く (根の外で離すと押下が欄に残らない)。(6) kPeriod を 570 にしたのは 600 tick の replay で台本が 1 周収まるため。既存の 490 までの手は同じ tick に動く (2 周目の始まりが 490 → 570 に遅くなるだけで、既存の replay は 600 tick = 1 周目までしか使わなかった範囲が増えた)。
  - 選ばなかった案: (a) 確定を UINavSubmit にする — Space で確定してしまう。(b) 点滅に lastEditTick + 描画へ現在の tick を渡す — 描画が sim の時刻を引き込む。(c) 文字を UIElement.text にミラーする — D23 に反し、ハッシュが二重になる。(d) 文字の配置を描画側の PushStyledText の内部で別に計算する — sim / 描画 / sub-12 のクリック変換で 3 本になる。
仕様との差分:
  - [追加] 点滅の位相は「最後に編集した tick」ではなく component の idleTicks (hashed、60 で循環) で持つ — 描画が現在の tick を知らなくて済む (仕様の意図: 打つと点灯から始まる、は同じ)
  - [追加] 本文は最大 255 バイト (仕様の「256 バイト」は終端 NUL を含む配列長と解釈) — String256 に終端を必ず残すため
  - [追加] 開始 tick は何も読まない / 確定は生の VK_RETURN のエッジ (UINavSubmit ではない) / Escape と Enter が同じ tick なら取り消しが勝つ / 編集中でない Submit は ev.submitTarget に積む — 仕様に書かれていない境界の決め
  - [追加] Home / End は '\n' で区切った論理行の先頭 / 末尾 (1 行の欄は全体)。Left / Right は選択があれば選択の端へ折りたたむ
  - [追加] 台本の kPeriod を 490 → 570 に変えた (入力欄の台本を 1 周に収めるため)。名前の欄は authored で編集中 + フォーカス済み (台本の最初の押下で終わる)
  - [追加] 入力欄の根は Create 時に UISelectable を持つ (D22: フォーカスの候補と状態色のため。UIInputField だけでも IsWidgetRoot / IsFocusCandidate は成り立つが、Selectable の遷移色を使う)
  - [追加] kVisInputText と VisualOverride.inputOwner を追加 (UIWidgets.h の公開構造体。M75g の kVisText と同じ差し替え経路)
検証:
  - Debug / Release ビルド (MSBuild、MyEngine.sln) → どちらも 0 警告 0 エラー (出力を error|warning で絞って空)
  - MYE_SELFTEST_ONLY=ui Editor.exe --selftest (Debug) → PASS。UI input field 自己テストは約 65 項目 (check 66 個、うち 1 個は lambda 定義): 登録 (TypeId 104 / hashed / UiAux / sizeof 600)・開始 (原本 / キャレット / フォーカス / 開始 tick の文字無視)・挿入 / changed / 選択置換 / 多バイト・Backspace / Delete / ← / → / Home / End・キーリピート (0 / 30 / 33 / 36 / 39 tick で 1 文字ずつ)・Enter / Escape (restore on / off、複数行 2 種)・contentType 4 種 + パスワード表示・characterLimit・255 バイトと多バイト境界・尾部ゼロ (残骸あり開始・入力・Backspace・Escape 復元・AssignText)・編集中の Space / Down / Left・フォーカス中の Submit で開始・終了 4 経路・読み取り専用・ハッシュ (同じ入力は同じ / 文字が入ると変わる)・配置 (キャレット x = Measure の幅、最小スクロール、選択 1 矩形、末尾改行のキャレット)・Create の子構成とプレハブ往復 (EntityRef が各インスタンスの子へ付け替わる)。初回は 255 バイトの項目だけ FAIL (テストの入力が 252 バイトで足りなかった = テスト側の誤り) → 反復回数を直して PASS。
  - Editor.exe --selftest (Release、fast 層、134 スイート) → 1 FAIL = modalsynth (既知の別件)。UI 系は全 PASS
  - tools\check_rules.ps1 → 0 error (72 warning は既存の docs の絶対パス)
  - tools\shot_verify.bat (Release の Runtime.exe を使う。Debug だけだと古い exe を撮るので Release をビルドしてから) → [PASS] 33 枚。--img-diff --tol 0 で gold0 4 枚 (ui_probe / ui_probe_720p / ui_probe_16x10 / flow_title) と ui_text と更新後の ui_widgets はすべて maxDiff=0。更新前の ui_widgets との差は 25500 画素で、外接矩形が (270,486)-(779,535) = 入力欄の箱 (キャンバス 540..1560 x 972..1072 の 0.5 倍) と一致 (外は 0 画素)
  - MYE_REPLAY_JOBS=3 tools\replay_verify.bat (PowerShell ツールから) → PASS (24 ジョブ、410.7 秒)。ui ペアの台本は文字入力を含む。
  - hash-dump (text がハッシュに入っている証拠): Release Editor.exe --ui-demo --replay-verify cache\golden_ui.rep --hash-dump … --hash-dump-tick 598 → VERIFY PASS 600 ticks。ダンプの UIInputField.text は InputName = "Wolfgang Amadeus Mozart the ThirdMo" (台本の "Moz" + Backspace)、InputInteger = "42" ("a4b2" から数字だけ)、InputPassword = "secret99" ('x' を打って Escape で復元)。text の行にはフィールドのハッシュ (DFFEC20F86641CC9 など) が付いており、selftest でも「文字が入るとワールドハッシュが変わる」を確認
  - 目視 (Read で 1920x1080 の --ui-demo 撮影): 名前の欄は先頭が欄の左端で切れ、末尾の「Third」の後ろに細いキャレットが出ている (横スクロール)。パスワードは "********" (8 個)、整数は薄いグレーのプレースホルダ。箱は既存の箱と重ならない。8x8 の内蔵フォントで見ている (本物のフォント / 日本語の欄は未撮影)
  - item 6 (SynthLaneInput の chars): assets に UIInputField を持つシーンは無く (grep -rl UIInputField assets → 無し)、UIInputField を足したのは --ui-demo だけ。--synth-input を使う replay ペア (flow / mp / 2d など) は InputField を持たないので、文字キューが入っても結果は変わらない。replay_verify の全ペア PASS でも確認
  - 一時プローブは足していない。grep で PROBE / TODO を src に当てて残り無し。imgui.ini / assets\editor_settings.json は生成されていない (窓つきの起動は scratchpad から)
  - 未実施: Debug の --selftest-full、Debug の shot (Release で撮った)、実ウィンドウでのキー入力 (IME・実際の Backspace 長押し)
自己採点 (1-5):
  仕様適合: 4 — やること 0〜6 を実装。点滅の位相・255 バイト・確定キーなどの差分を [追加] に挙げた。マウスのキャレット移動・ドラッグ選択・Ctrl+A / コピペは sub-12 の範囲として未実装 (フィールドは用意済み)
  正しさ: 4 — selftest 45 項目 + 既存の全スイート PASS、replay PASS、hash-dump で text がハッシュに入ることを実測、gold0 maxDiff 0。実キーボード・IME は未確認 (文字キューの経路は M75 以来のものを使うだけ)
  コード品質: 4 — 編集規則・配置を UIInputField.cpp に集め、描画は 1 関数。LayoutView が長い (点の表 + 選択 + スクロール)。UIWidgets.h の VisualOverride が 1 つ太った
  テスト: 4 — 編集規則・尾部・Space・配置・Create・プレハブを selftest で、表示は shot の目視と golden 1 枚。キャレットの点滅の見た目 (描画) は自動テストが無い (CaretVisible の式だけ間接的)
不安・質問:
  - 点滅の位相を idleTicks (hashed) にした件と 255 バイトの解釈 (差分欄) で良いか
  - 台本の kPeriod を 490 → 570 に延ばした (既存の手の時刻は不変)。2 周目の始まりが遅くなるだけだが、600 tick の replay が 1.2 周から 1.05 周になる点
  - キャレットの幅・色・選択色の既定値は Unity の既定 (caret 50,50,50 / 選択 168,206,255) を写したつもりだが記憶による
触ったファイル:
  - C:\HAL\MyEngin\src\Engine\Core\Ecs\Components.h
  - C:\HAL\MyEngin\src\Engine\Core\Ecs\Components.cpp
  - C:\HAL\MyEngin\src\Engine\Core\Localization\LocalizationTable.inl
  - C:\HAL\MyEngin\src\Engine\Engine\Replay\SimSnapshot.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIInputField.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIInputField.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIInputFieldSelfTest.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIInteraction.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIInteraction.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIWidgets.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIWidgets.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIWidgetFactory.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIWidgetFactory.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIRenderer.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIRenderer.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UITextShape.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UISelfTest.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UISelfTest.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\Demo\DemoContentUi.cpp
  - C:\HAL\MyEngin\src\Editor\Widgets\CreateMenu.h
  - C:\HAL\MyEngin\src\Editor\Widgets\CreateMenu.cpp
  - C:\HAL\MyEngin\src\Editor\Widgets\EditorComponentCatalog.cpp
  - C:\HAL\MyEngin\src\Editor\Windows\Scene\InspectorWindow.cpp
  - C:\HAL\MyEngin\tests\golden\ui_widgets.png
  - C:\HAL\MyEngin\plans\m111-ugui\sub-11.md (実装メモのみ)
申し送り:
  - sub-12 へ: uiinput::LayoutView / BuildDisplayText / DisplayStyle がクリック → キャレット位置の変換の入口 (点の表は LayoutView の中の pts。今は caret と選択だけ出しているので、クリック用には pts から x → 最近傍の添字を引く関数を足すのがよい)。mouseSurfX/Y は uiinteract の canvas 座標へ変換済みの値を使うこと。selectionAnchor / caret はフィールド済みで、Update 側の開始 tick 規則 (押下 tick は何も読まない) をクリックの配置と合わせる必要がある。
  - UIWidgets.h の IsWidgetRoot に UIInputField を足したので、子 (Text / Placeholder) への押下は BubbleTarget で入力欄へ泡立つ。子を Selectable にすると奪われる点に注意。
  - UiDemoScriptInput の chars / charCount 置き換えは --ui-demo-input のときだけ走る (SynthLaneInput とは別経路)。
  - Debug の shot_verify は Runtime.exe が古いと撮れない (shot_verify は Release を使う)。ABI v37 / SimSnapshot v82 / .rep v9 / net v6 は無変更。TypeId の次は 105。

## フィードバック履歴
- round 1 (2026-12-13): OK
  - [追加] 7 件を承認し、spec 4.1 19 に明記した。
  - 既定の色は uGUI のソースで裏取りした。caretWidth 2 は、差分欄に挙がっていなかった (uGUI は 1)。理由を付けて spec 側で追認した。
  - nit (reviewer 向け): 次の 3 点は未確認。
    - 実キーボード (長押しのリピート)
    - 実フォントと日本語の欄の絵
    - Debug の shot
