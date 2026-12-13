# sub-16: review-1 の修正 (既定フォントの InputField、IME 中のプレースホルダ、21:9 の表記)

- 依存: sub-15
- 状態: OK (commit 172ba706)
- 往復: 1

## やること
review-1 (C:\HAL\MyEngin\plans\m111-ugui\review-1.md) の #1〜#3。spec の D28 と、4.1 の「送り幅の出どころ」(review-1 #1 で訂正した行) を参照する。

1. **(#1 major) InputField を作る経路でフォントアセットを入れる**
   - `--ui-demo` の入力欄 3 つ (名前 / パスワード / 整数): Text と Placeholder の UITextStyle.font に、テストフォント `assets\ui\fonts\MPLUS1p-Regular.ttf` の GUID を入れる。`BuildUiTextShowcaseScene` (DemoContentUi.cpp:717-722) と同じ取り方をする。
   - Create > UI > Input Field (`UIWidgetFactory::CreateInputField` と CreateMenu): Text と Placeholder の font に、プロジェクトのフォントアセットを入れる。
     - 選び方は決定的にする: AssetDatabase の Font 型を、正規化したパスの昇順に並べた先頭。
     - フォントアセットが無ければ 0 のまま。
     - Engine の factory が AssetDatabase を知らない作りなら、呼び元 (Editor の CreateMenu) が選んで引数で渡す。依存の向きを守る。
   - 描画側の WARN: 次の 3 つがそろったら、要素ごとにセッションで 1 回 WARN を出す。sim は変えない。
     - 既定フォントの表と、描画フォントが一致しない (表が無い / システムフォント)
     - InputField の文字 (textGraphic) の font が 0
     - `--font-embedded` でない
     - 文面 (英語のログ) の例: `[ui] InputField '<name>' uses the default font without a metrics table - clicks will not line up with the glyphs. Assign a font asset to its UITextStyle.`
   - Inspector: UIInputField の選択中に、textGraphic の UITextStyle.font が 0 で、既定フォントの表が無いとき、黄色の注意 + ツールチップ (Tr、ja / en) を出す。sub-14 の注意アイコンと同じ形にする。
   - 文書: ADR-044 の既知の制限、docs/ui-authoring.md の InputField の節、engine_spec §6.17 の Known limits に、R10 と対処 (フォントアセットを指定する) を書く。
2. **(#2 minor) IME の変換中はプレースホルダを隠す**
   - UIWidgets.cpp:1523 の条件 (sim の text だけを見ている) はそのまま。描画側で、未確定文字を差し込んでいる欄 (BuildComposedField が成立した欄) のプレースホルダを描かない。
   - sim の状態とハッシュは変えない。
3. **(#3 minor) GameView の固定解像度の表記**: 「2560x1080 (21:9)」を Tr (ja / en) で出す (spec A7)。縦持ちの 2 項目と同じ作りにする。

## やらないこと (このサブでは)
- 既定フォントの表の同梱 (案 A)。InputField だけ sim の送り幅で描くこと (案 B)。プロジェクト設定としての「既定フォントアセット」の欄 (TMP Settings 相当)。必要なら後回し。

## 触る場所 (planner の見立て)
- `src/Engine/Engine/Demo/DemoContentUi.cpp` (--ui-demo の入力欄)、`src/Engine/Engine/UI/UIWidgetFactory.*`、`src/Editor/Widgets/CreateMenu.cpp`
- `src/Engine/Engine/UI/UIRenderer.cpp` (WARN、IME 中のプレースホルダ)、`src/Editor/Windows/Scene/InspectorWindow.cpp`、`LocalizationTable.inl`
- `src/Editor/Windows/Game/GameViewWindow.cpp` (21:9 の表記)
- `docs/adr/ADR-044-ugui-editing-text-events.md`、`docs/ui-authoring.md`、`engine_spec.md`
- `tests/golden/ui_widgets.png` (入力欄の字形が変わる。差分が入力欄の箱の中だけであることを確かめる)

## 受け入れ条件 (このサブ)
spec 5. の 36 (review-1 #1 で追記した部分)、37、19。
1. Runtime Release の `--ui-demo` を、`--font-embedded` なし (システムフォントの構成) で実操作する。名前欄で、クリックの位置とキャレット、ドラッグの範囲と選択が一致することを撮影する。review-1 の combo1.png と同じ操作 (x=330 のクリック、x=300→360 のドラッグ)。
2. selftest で次を確かめる。
   - Create の Input Field に、フォントアセットのあるプロジェクトでは GUID が入り、無いプロジェクトでは 0 になる。
   - font 0 の不一致の構成で、WARN が要素ごとに 1 回出る。描画側の判定関数を純関数にして試験する。
3. 空の整数欄で IME を変換している間、プレースホルダが出ないことを撮影する (review-1 ime_int1 と同じ操作)。確定してから文字を消すと、プレースホルダがまた出る。
4. GameView の一覧に「2560x1080 (21:9)」が ja / en で出ることを撮影する。
5. 次がすべて通る: gold0 maxDiff 0、`ui_text` maxDiff 0、`ui_widgets` 更新 (差分は入力欄の箱の中だけ)、`replay_verify` (`ui` ペアを含む全ジョブ)、`check_rules`、ビルド 0 警告、UI 系の selftest。
   - 実操作では、クリップボードと IME の状態を退避して戻す (harness.md の規則)。

## 検証コマンド
- ビルド Debug / Release、`MYE_SELFTEST_ONLY=ui Editor.exe --selftest`、`check_rules`、`tools\shot_verify.bat`、`MYE_REPLAY_JOBS=3 tools\replay_verify.bat`、Runtime.exe の実入力

## 実装メモ (coder が追記)

SELF_EVAL: sub-16 (round 1)
実装:
  - src/Engine/Engine/Demo/DemoContentUi.cpp:TestFontAsset / BuildUiShowcaseScene — #1: `--ui-demo` の 3 欄 (InputName / InputPassword / InputInteger) に、テストフォント assets\ui\fonts\MPLUS1p-Regular.ttf の GUID を渡す。GUID の取り方は BuildUiTextShowcaseScene と同じ (GuidForPath(createIfMissing) / EnsureMeta) で、無名 namespace の関数 TestFontAsset に出して 2 か所が共有。
  - src/Engine/Engine/UI/UIWidgetFactory.{h,cpp}:CreateInputField — #1: 第 4 引数 `AssetID font = {}` (既定 0)。Text / Placeholder の UITextStyle.font に入れる。既存の呼び出し (selftest 等) は無変更。
  - src/Engine/Engine/Asset/AssetDatabase.{h,cpp}:FirstGuidOfType — #1: 種別 type のアセットのうち正規化パス (typeByPath_ のキー) の昇順で先頭の GUID、無ければ 0。
  - src/Editor/Widgets/CreateMenu.cpp:CreateUIInputField — #1: ctx.assetDb->FirstGuidOfType(AssetType::Font) を factory へ渡す (呼び元が選ぶ = Engine の factory は AssetDatabase を知らない)。assetDb が null なら 0。
  - src/Engine/Engine/UI/UITextShape.{h,cpp}:InputFieldAdvanceMismatch — #1: 純関数 `font==0 && 既定の表が空 && 描画が TTF` のとき true。描画の WARN と Inspector の注意が共有。
  - src/Engine/Engine/UI/UIRenderer.{h,cpp}:PushInputFieldText / WarnInputFieldFontOnce / HasDefaultFace — #1: 上の純関数が true なら要素 (EntityID の index<<32|generation) ごとにセッションで 1 回 WARN (planner 指定の英文)。sim は不変。HasDefaultFace は Inspector 用の公開口 (DefaultFace() != nullptr)。
  - src/Editor/Windows/Scene/InspectorWindow.cpp:DrawComponentFields — #1: UIInputField の選択中、textGraphic の UITextStyle.font が 0 で上の関数が true なら、黄色の注意アイコン (ツールチップ) + 「文字が既定フォントです」を出す。LocalizationTable.inl に Insp_InputFieldFontWarn / Insp_InputFieldFontWarnTip (ja / en)。
  - src/Engine/Engine/UI/UIRenderer.cpp:CollectComposingPlaceholders / Render — #2: 編集中の欄で BuildComposedField が成立する (= 未確定文字を差し込んで描く) 欄のプレースホルダ要素を集め、描画ループで continue する。判定は PushInputFieldText の composing と同じ式 (imeTarget_ && editing && BuildComposedField)。UIWidgets.cpp:1523 の sim 側の条件と sim の状態・ハッシュは不変。
  - src/Editor/Windows/Scene/GameViewWindow.cpp:PresetLabel + LocalizationTable.inl GameView_ResUltrawide — #3: Fixed 2560x1080 の表示に Tr の " (21:9)" を足す (縦持ちの 2 項目と同じ作り)。
  - 試験: src/Engine/Engine/UI/UIInputFieldSelfTest.cpp (17: factory の font 引数と純関数の 4 通りの真理値表)、新規 src/Editor/Widgets/CreateMenuSelfTest.{h,cpp} + SelfTestSuites.cpp の suite `createmenu` (フォント無しプロジェクト = 0、fonts\mid.ttc / ui\alpha.ttf / ui\zeta.ttf の 3 件で挿入順でなくパス昇順の先頭 (fonts\mid.ttc) が Text と Placeholder の両方に入る、FirstGuidOfType、assetDb null = 0)。
  - 文書: ADR-044 (決定 5 の訂正と D28、既知の制限 R10)、engine_spec §6.17 (InputField font と Known limits の R10)、docs/ui-authoring.md (4.1 と 4.7)、docs/test_checklists.md (M111 InputField に 4 項目 + 既知の制限に R10)。
  - tests/golden/ui_widgets.png — 入力欄の字形が内蔵 8x8 から MPLUS1p (SDF) に変わるので、変わった 1 枚だけ actual をコピー (--update は不使用)。
技術解説:
  - 技術: 原因の構造 — InputField のクリック位置は sim の uiinput::IndexAtPoint が `SimAdvanceSource(font)` の送り幅で組版して求め、画面は `RenderAdvanceSource(font, defaultFace)` の送り幅で描く。font != 0 なら両者とも FontFace (フォントファイルから stbtt の整数 HMetrics で導出した表) で同じ値。font == 0 では sim = ActiveFontMetrics() (cook 済みの表、無ければ固定 0.8 行/字) で、描画は表が空かつ既定フォントが TTF のとき実グリフ (defaultFace) の送り幅になる。この 2 つは決定性の理由で統一できない (sim が描画フォントを知ると描画の状態が sim に入る)。だから案 D は「ずれる組み合わせを作らない」: 作る経路は必ずフォントアセットを入れ、残る font 0 には WARN と Inspector で知らせる。
  - 技術: 純関数での判定 — `InputFieldAdvanceMismatch(font, defaultTableEmpty, defaultFaceAvailable)` は 3 つの bool 相当を引数に取る (グローバル状態を読まない) ので selftest で真理値表を直接試験でき、描画 (UIRenderer が ActiveFontMetrics().Empty() と DefaultFace() を渡す) と Inspector (同じ ActiveFontMetrics().Empty() と ctx.uiRenderer->HasDefaultFace()) が同じ式を使う。要素ごとの 1 回は `std::unordered_set<uint64_t>` (index<<32|generation) への insert の戻り値で判定する。走査しない集合なので順序に依らない (描画専用の状態で sim に入らない)。Shutdown (デバイス復旧) では消さない = 「セッションで 1 回」。
  - 技術: Create のフォント選び — `AssetDatabase::FirstGuidOfType(type)` は typeByPath_ (unordered_map) を全走査して、種別が一致する中で最小のキー (正規化パス) を選び byPath_ から GUID を引く。走査順に結果が依らない (最小値の選択、キーは一意)。check_rules の規則 7 (unordered iteration) の WARN が 1 件増える (MoveAsset と同じ種類。順序非依存の最小選択)。
  - コード: DemoContentUi.cpp — 無名 namespace の TestFontAsset(ctx) が `ctx.assetsRoot + L"\\ui\\fonts\\MPLUS1p-Regular.ttf"` の GUID を `ctx.assetDb ? GuidForPath(path, true) : AssetDatabase::EnsureMeta(path)` で返す (BuildUiTextShowcaseScene の 4 行をそのまま関数にした)。BuildUiShowcaseScene は `const AssetID inputFont = TestFontAsset(ctx);` を取り、ループ内で `uiwidgets::CreateInputField(s, names[i], 2.0f, inputFont)`。入力台本の座標は変わらない。
  - コード: UIRenderer::PushInputFieldText — 要の 3 行: `if (uitext::InputFieldAdvanceMismatch(style.font, uitext::ActiveFontMetrics().Empty(), DefaultFace() != nullptr)) { WarnInputFieldFontOnce(world, owner); }`。呼び出し元は Render のループ (kVisInputText の要素)。--font-embedded なら DefaultFace() が nullptr なので出ない (8x8 は固定メトリクスと一致する)。
  - コード: プレースホルダ (#2) — Render は収集の後、描画ループの前に `CollectComposingPlaceholders(world, composingPlaceholders)` を呼ぶ。World の UIInputField を走査し、`f->editing && !placeholder.IsNull() && BuildComposedField(*f, imeText_, imeCursorCp_, composed)` の欄の placeholder (EntityID) を vector へ。imeTarget_ が偽 (シーンビューの板) または imeText_ が空なら即 return。描画ループで `std::find(...) != end` の要素を continue。vector は通常 0〜1 件なので線形探索で足りる。sim が隠す条件 (UIWidgets.cpp の `f->text[0] != '\0'`) は触らない: 隠す・出すの 2 つの経路が「どちらかが隠せば隠れる」の OR になるだけ。
  - コード: Inspector の注意 — DrawComponentFields の UIRenderer 無しの経路を避けるため `ctx.uiRenderer != nullptr` を条件に含め、textGraphic が生きていて UITextStyle を持たない (= font 0 扱い) 場合も同じ判定にする。TextColored(themeColor::Warning) の注意アイコン + SetTooltip + 折返しの 1 行。
  - 選ばなかった案: (A) 既定フォントの表 + TTF の同梱 — 配布サイズとライセンスの確認が要る (planner 裁定で却下)。(B) InputField だけ sim の固定メトリクスで描く — その欄だけ字間が不自然。プロジェクト設定の「既定フォントアセット」欄 — 後回し。#2 では「sim の条件を変えてプレースホルダを隠す」案を却下: sim 側の条件は text (ハッシュ対象) だけを見ており、変換中の未確定文字は描画専用の状態 (imeText_) なので、sim に持ち込むと再現できない状態が sim に入る。
  - 前提・落とし穴: (1) 描画の WARN / Inspector の注意 / `InputFieldAdvanceMismatch` は font == 0 だけが対象。font が非 0 でも解決できないアセット (別マシンで開いた --ui-demo 等) は既存の `[ui] font asset N could not be read` で知らせる経路 (UIFontLibrary.cpp:174) に任せている。(2) `--ui-demo` はシーン構築時に GuidForPath(createIfMissing) でテストフォントのパスを AssetDatabase に登録する。フォントファイルが無いプロジェクトで --ui-demo を開いた Editor は、その未実在パスが byGuid_/typeByPath_ に残り、続く Create > UI > Input Field が FirstGuidOfType でそれを拾う (実機確認の途中で気づいた。デモを開いていない通常のプロジェクトでは起きない。今回の確認はデモなしの projNone で行い直した)。(3) golden ui_widgets の入力欄は MPLUS1p (SDF) で描かれ、8x8 のときより小さく見える。fontScale 2.0 は行高に対する倍率で、フォントごとに字面の大きさが違う。台本のクリック座標と見た目の大きさは今回変えていない。(4) replay の `ui` ペア: 台本のクリック位置から得られる文字の添字が変わった。tick 659 の UiEventDemo の lastTextLength は 25 → 15 (sub-14 の記録と今回の hash-dump の比較。他の値 clickCount 1 / lastClickValue 7 / clickOrder 12 / submitCount 1 / endCount 2 / changeCount 3 / lastFromIndex 177 は同じ)。Debug / Release と再生の照合は PASS。
仕様との差分:
  - [追加] 新しい selftest suite `createmenu` (src/Editor/Widgets/CreateMenuSelfTest.{h,cpp} と SelfTestSuites.cpp の 1 行) — sub-16 の受け入れ 2 (Create が GUID を入れる / 無ければ 0) を、Editor 層の CreateUIInputField を直接呼ぶ形で試験するため。既存の suite に混ぜると責務が散るので Fast 層の独立 suite にした。build/Editor.vcxproj と .filters は tools\gen_project_files.ps1 の出力 (コミット対象に含めてほしい)。
  - [追加] `UIRenderer::HasDefaultFace()` (公開) と `AssetDatabase::FirstGuidOfType` — Inspector / Create が必要とする最小の口。
  - [追加] test_checklists.md の M111 に 4 項目 (R10 以外に、既定構成のマウス・Create のフォント・IME 変換中のプレースホルダ・21:9 の表記) を足した。
  - [逸脱なし] sub-16 の「触る場所」の GameViewWindow は実際には src\Editor\Windows\Scene\GameViewWindow.cpp (planner の見立ての Game\ ではない)。
  - [未実装] なし。ただし判定は font == 0 に限った (planner 指定どおり)。非 0 だが解決できないフォントでの mismatch は WARN の対象外 (上記 前提・落とし穴 1)。
検証:
  - ビルド: Debug|x64 と Release|x64 を MSBuild (/m) → exit 0、警告なし。Release は全体、Debug は LocalizationTable.inl の変更で広く再コンパイルされた後、更に触った 11 TU を touch して再ビルドしたログ (scratchpad\s16\build_dbg.log) に warning / error 行なし。
  - `MYE_SELFTEST_ONLY=ui,createmenu,assetdatabase,localization Editor.exe --selftest` (Debug) → 4 suite 0 failed (ui の中の input field に 17 番の 6 件 PASS、createmenu 4 件 PASS、assetdatabase / localization PASS)。
  - `Editor.exe --selftest` (Debug、fast 層、リポジトリ直下) → 135 suites 中 FAIL 1 = modalsynth (既知で M111 と無関係)。204.7 s。
  - `pwsh tools\check_rules.ps1` → 0 error / 73 warning (前回 72 → +1 = AssetDatabase.cpp:477 の規則 7 unordered iteration。FirstGuidOfType の最小選択で順序非依存。既存の同種 (MoveAsset) と同じ扱いで許容した)。
  - `tools\shot_verify.bat` (Release、WARP、リポジトリ直下) 1 回目 → 33 枚中 1 枚 FAIL = ui_widgets のみ (maxDiff=205 diffPixels=1260 anyDiff=1276/518400)。差分の範囲を数値で確認: tol 超 (diff>3) の 1260 画素の bbox は x=283..757 / y=514..523 (960x540)、1276 画素すべて入力欄 3 つの箱 (x 278..438 / 445..605 / 612..772、y 508..530) の中で、箱の外は 0。gold0 の 4 枚 (ui_probe / ui_probe_720p / ui_probe_16x10 / flow_title) と ui_text はすべて maxDiff=0 diffPixels=0。ui_widgets だけ `Copy-Item tests\actual\ui_widgets.png tests\golden\ui_widgets.png` (--update は不使用)。2 回目 (全体) → `[PASS] screenshot regression (33 shots ...)`、すべて diffPixels=0。
  - `MYE_REPLAY_JOBS=3 tools\replay_verify.bat` (PowerShell ツールから、Debug / Release ビルド込み) → `[parallel] all 24 jobs passed in 508.4s`、exit 0。ui ペアは PASS。time travel / what-if probe も ALL PASS。「batch label chain が見つからない」の失敗は出なかった。chcp は変えていない。ui ペアの hash-dump (Debug `Editor.exe --ui-demo --ui-demo-input --replay-record x.rep --replay-ticks 660 --replay-fast --hash-dump x.dump --hash-dump-tick 659`): UiEventHandler の UiEventDemo = clickCount 1 / lastClickValue 7 / clickOrder 12 / submitCount 1 / endCount 2 / changeCount 3 / **lastTextLength 15 (sub-14 では 25)** / lastFromIndex 177。
  - 実ウィンドウ 1 (受け入れ 1、#1): Runtime Release `--ui-demo` (--font-embedded なし、システムフォント YuGothM.ttc の構成) を副モニタの 960x540 クライアントで実操作 (SendInput 相当の mouse_event、窓は topmost で前面を確認してから操作)。最初に開いたままの Dropdown を閉じるクリックを 1 回入れ、名前欄 client (330, 519) をクリック → キャレットは x≈330.5 (拡大画像 scratchpad\s16\shots\sys_1_click330_0.png で赤い目印 x=330 の真上)。x=300→360 をドラッグ → 選択は x≈300..360 (scratchpad\s16\shots\sys_3_dragdone.png、赤い目印 x=300 と x=360 に選択の左右端が一致)。review-1 の症状 (x=330 → 302、x=300→360 → 292..315) は消えた。
  - 実ウィンドウ 2 (受け入れ 3、#2): 同じ Runtime で整数欄 (空) をクリック → IME ON → "12niho" → 未確定の "１２にほ" が下線付きで出て、プレースホルダ "AGE (NUMBERS ONLY)" は出ない (scratchpad\s16\shots\ime_sys_1_composing.png)。Escape で取り消すとプレースホルダが戻る (ime_sys_2_after_cancel.png)。もう一度打って Enter で確定 (整数欄は全角を捨てる) してもプレースホルダが出る (ime_sys_3_after_commit.png)。半角 "5" を入れるとプレースホルダは隠れ (ime_sys_4_typed_5.png)、Backspace で消すとまた出る (ime_sys_5_after_backspace.png)。
  - 実ウィンドウ 3 (受け入れ 4、#3): Editor Release `--lang en` / `--lang ja` で GameView の解像度の一覧 → en "2560x1080 (21:9)" (scratchpad\s16\shots\gv1.png)、ja "2560x1080 (21:9)" (ja_gv.png)。
  - 実ウィンドウ 4 (受け入れ 2、Create の GUI): スクラッチのプロジェクトで GameObject > UI > Input Field。フォントアセットの無い projNone (デモなし): GameView に描かれると、コンソールとステータスバーに `[ui] InputField 'Input Field' uses the default font without a metrics table - clicks will not line up with the glyphs. Assign a font asset to its UITextStyle.` が 1 回、Inspector の UIInputField に黄色の注意「The text uses the default font」(scratchpad\s16\shots\n1.png / n3.png)。フォントアセット (assets\fonts\MPLUS1p-Regular.ttf) のある projFont (ja): Text の UITextStyle の font が `fonts\MPLUS1p-Regular.ttf`、UIInputField に注意なし、WARN なし (p3.png / p5.png)。なお最初に --ui-demo 付きの projNone で試したところ、デモが登録した未実在のテストフォントのパスが DB に残り、Create がそれを拾った (前提・落とし穴 2)。デモなしで撮り直した。
  - 後始末: クリップボードは Runtime 操作の前後で `-ceq` 比較して変化なし (ime.ps1 は Set-Clipboard / Ctrl+C を使わない。`clipboard unchanged = True` が 2 回)。IME は自分が起動した窓の OpenStatus が開始時 0 → ON で 1 → 閉じる前に ImeSet(false) で 0 に戻したことを確認 (`before close = 0 (start was 0)`。VK_IME_OFF キーだけでは status が 1 のままだったので、WM_IME_CONTROL の IMC_SETOPENSTATUS で戻した)。起動した Editor / Runtime は自分の PID だけ止め、完了後に Editor / Runtime のプロセスが残っていないことを Get-Process で確認。EditorSettings は --project のスクラッチ側 (.mye) にしか書かれず、リポジトリの assets\editor_settings.json は作られていない。一時プローブ (PowerShell / スクリーンショット) はすべて scratchpad\s16 の中で、リポジトリには置いていない (git status は src / docs / tests / build / plans の変更と新規 CreateMenuSelfTest.{h,cpp} のみ)。
  - 反省: 実ウィンドウ 1 の最初の試行で、副モニタの最前面に別アプリの窓があり Runtime が前面に出ていないまま、画面座標のクリックとドラッグを数回送ってしまった (その窓に当たった。内容の変更は確認していない)。以降は窓を topmost にして `WindowFromPoint` の最上位窓が Runtime であることを確かめてからでないと送らない形に直した。
自己採点 (1-5):
  仕様適合: 5 — #1〜#3 の全項目と sub-16 の受け入れ 1〜5 を満たした。案 D の 3 点 (--ui-demo / Create / WARN + Inspector)、R10 の文書 4 か所、gold0 maxDiff 0、ui_widgets の差分が入力欄の箱の中だけ、ui ペアの値の記録。
  正しさ: 4 — 症状 (x=330 → 302 ずれ) の元の操作で一致を実機確認、プレースホルダの重なり解消も実機確認。減点は font != 0 で解決できないアセットが mismatch を起こす構成 (別プロジェクトで開いた --ui-demo) が WARN / 注意の対象外な点 (既存の別の WARN が出る) と、Release の実操作だけで Debug の実操作はしていない点。
  コード品質: 4 — 純関数で判定を共有し、sim・ハッシュ・ABI に触れていない。減点は check_rules 規則 7 の WARN が 1 件増えた点 (順序非依存で説明済み) と、プレースホルダの除外が描画ループに 1 本追加された点。
  テスト: 4 — 純関数の真理値表、Create の GUID (あり / なし / 挿入順でなくパス昇順 / DB なし)、全 suite の fast、shot_verify 33 枚、replay_verify 24 ジョブ、実ウィンドウ 4 通り。減点は WARN の「要素ごとに 1 回」を selftest で直接は試験していない (描画パスは D3D が要る。実画面で 1 回だけ出ることを確認) 点。
不安・質問:
  - font が非 0 だが解決できない (ファイルが無い) InputField も、既定フォントに倒れて同じ mismatch になる。今回は planner 指定どおり font 0 だけを WARN / 注意の対象にした。別プロジェクトで `--ui-demo` を開くケースが主で、既存の `[ui] font asset ... could not be read` が出る。対象を「font が解決できないもの全部」へ広げるか (引数を `fontResolved` にする小さな変更) は planner の判断に任せたい。
  - AssetDatabase に未実在のパスが登録される挙動 (GuidForPath(createIfMissing) が byGuid_ / typeByPath_ へファイルの有無を見ずに足す、M111g の既存) のため、FirstGuidOfType が未実在のフォントを返し得る。通常は起きないので今回は触らないが、別件として扱うか。
触ったファイル:
  - src/Engine/Engine/Demo/DemoContentUi.cpp
  - src/Engine/Engine/UI/UIWidgetFactory.h / UIWidgetFactory.cpp
  - src/Engine/Engine/Asset/AssetDatabase.h / AssetDatabase.cpp
  - src/Engine/Engine/UI/UITextShape.h / UITextShape.cpp
  - src/Engine/Engine/UI/UIRenderer.h / UIRenderer.cpp
  - src/Engine/Engine/UI/UIInputFieldSelfTest.cpp
  - src/Engine/Core/Localization/LocalizationTable.inl
  - src/Editor/Widgets/CreateMenu.cpp
  - src/Editor/Widgets/CreateMenuSelfTest.h / CreateMenuSelfTest.cpp (新規)
  - src/Editor/SelfTest/SelfTestSuites.cpp
  - src/Editor/Windows/Scene/InspectorWindow.cpp
  - src/Editor/Windows/Scene/GameViewWindow.cpp
  - tests/golden/ui_widgets.png
  - docs/adr/ADR-044-ugui-editing-text-events.md / docs/ui-authoring.md / docs/test_checklists.md / engine_spec.md
  - plans/m111-ugui/sub-16.md (実装メモのみ)
  - (生成物として build/Editor.vcxproj と build/Editor.vcxproj.filters が tools\gen_project_files.ps1 で更新されている。新規ファイル 2 本を含むのでコミットに含めてほしい)
申し送り:
  - reviewer: 実ウィンドウの画像は scratchpad\s16\shots\ にある (sys_*.png = 実操作 #1、ime_sys_*.png = #2、gv1.png / ja_gv.png = #3、n*.png / p*.png = Create)。--ui-demo はシステムフォントの構成でも名前欄で一致する。入力欄の字は MPLUS1p (SDF) になり golden の見た目が変わった (箱は不変)。
  - planner: replay の ui ペアの lastTextLength が 25 → 15 になった (台本の編集の結果が変わった。ハッシュは再生と一致)。
  - 次の人: 未実在のフォントパスが AssetDatabase に入る挙動 (上記 不安 2) と、font 非 0 で解決できないアセットを WARN に含めるか (不安 1)。

## フィードバック履歴
- round 1 (2026-12-13): OK
  - #1〜#3 を、元の操作 (x=330 のクリック、x=300→360 のドラッグ、空の整数欄での変換、GameView の一覧) で消し込んだ。
  - should (見た目): `--ui-demo` の入力欄の文字が、MPLUS1p にしたことで小さくなった。箱の高さの 4 割ほどで、他のウィジェットの文字より明らかに小さい (tests\golden\ui_widgets.png の下端)。fontScale を上げて箱に見合う大きさにすることを勧める。reviewer round 2 の判断に任せる。
  - 別件 R11: 未実在のパスが AssetDatabase に登録されるため、FirstGuidOfType が実在しないフォントを返しうる (GuidForPath(createIfMissing) は M111g からの既存の挙動)。
  - font が 0 でなくても解決できない場合は、WARN の対象外。既存の `font asset ... could not be read` が出るので、そのままとする。
