# M111 uGUI の続き — REVIEW round 1

- 対象: `6b7215966076d86732aadef54022282001c66758..32662690` (branch m111-ugui、15 コミット M111a〜M111n + M111)
- 日付: 2026-12-13
- 画像・ログの置き場: `C:\Users\akita\AppData\Local\Temp\claude\s\851732843554\scratchpad\` (以下 `<sp>`)。画像は `<sp>\shots\`

```
REVIEW: FAIL
round: 1
軸 (1-5):
  製品の深度: 3 — 境界はよく作られている (単一行への改行入り貼り付けで改行を落とす、整数欄が "a-1b2-3" を "-123" に絞る、Escape で元の文字に戻る、Backspace の長押しリピート、日本語のコピーと貼り付け、IME の確定 Enter で欄を確定しない、パスワード欄の未確定文字が '*')。ただし既定の構成 (プロジェクトに TTF が無く、システムフォントで描く) では、InputField のマウス操作でキャレットがクリックした位置から大きくずれる (指摘 1)。エンジン自身の --ui-demo と、Create > UI > Input Field を TTF の無いプロジェクトで使った場合が該当する
  機能性: 3 — 受け入れ条件 36 (マウスでキャレット位置・ドラッグ選択) が既定の構成で満たせない (指摘 1)。それ以外は実際に操作して確認した。キー編集、Ctrl+A/C/V、IME、WASD が届くこと、Rect Tool、プリセット (Shift/Alt、複数選択)、ナビの表示、GameView の解像度、UIEvents の配線と C# の受け手、WARN の抑止
  ビジュアルデザイン: 4 — <sp>\shots\textdemo_sys.png / textdemo_emb.png (システム TTF と 8x8 の両方で、縁取り・影・リッチテキスト・字間・Auto Size が崩れない)、combo_rt.png、combo_ms.png、uiev_en2.png。空欄に IME で打つと、未確定文字がプレースホルダに重なって読めない (指摘 2、ime_int1_x4.png)
  コード品質: 4 — check_rules 0 error。ABI v38 = 212 で、EngineAPI.h と Interop.cs の位置ミラーが一致し、TypeId 103〜105 は末尾への追加。SimSnapshot v82 / .rep v9 / net v6 の定数は差分で動いていない。版 0.95.4 は 3 か所で揃っている。仕様の「差分」に無い変更は見つからなかった。UIWidgets.cpp:1523 はプレースホルダを隠す条件が sim の text だけを見ている (指摘 2)
指摘:
  1. [major] 宛先: planner — 既定フォントが表なし (システムフォント) のとき、InputField のマウス → キャレット位置が大きくずれる。spec D14 (spec.md:60) と 4.1 (spec.md:204) は、既定フォントで表が無いときだけ「描画は実グリフの送り幅・sim は固定メトリクス (0.8 line/字)」という今までの非対称を残すとした。しかし InputField では sim の IndexAtPoint (固定メトリクス) と描画 (実グリフ) が食い違い、クリックした文字にキャレットが来ない。リポジトリの assets に TTF が無いので、エンジン自身の `--ui-demo` がこの構成で動く。受け入れ条件 36 が既定の状態で満たせない。さらに spec.md:204 が前提にしている「既存の WARN」はこの経路に存在しない。UITextMetrics.cpp:331-333 は、フォントファイルが無いとき何も言わずに `{}` を返す (a82cba33 = M75e からそのまま)。そのため利用者にはずれる理由が見えない — 根拠: Runtime Release `--ui-demo` を 960x540 で実操作した。名前欄の client x=330 をクリックするとキャレットは x≈302 に来た。x=300→360 をドラッグすると x≈292..315 が選択された (<sp>\shots\combo1.png、3 段: 元 / クリック / ドラッグ)。ずれは欄の左端から離れるほど大きい。対照として `--ui-demo --font-embedded` (内蔵 8x8、sim と描画の送り幅が一致する) で同じく x=300→360 をドラッグすると、選択はドラッグした範囲と一致する (<sp>\shots\combo_emb.png)。原因は表なしの非対称に絞れる。ログ <sp>\rt_live.log にはフォントについて `[font] atlas font: C:\WINDOWS\Fonts\YuGothM.ttc` しか出ず、WARN は無い。sub-12 の coder の短所 (6) は、ずれ得ることを書いていたが、確認は全角のドラッグだけだった — 期待: planner が次のどれかに決め、受け入れ条件 36 に「既定フォント (表なし) の構成」を足す。A) エンジン同梱の既定 TTF と .fontmetrics.json を assets に置き、表なしの構成を既定から無くす (決定性を保ったまま一致する。代わりに配布サイズとフォントのライセンスを確認する手間がかかる)。B) 表なしの既定フォントのとき、InputField の文字だけは sim の固定メトリクスの送り幅で並べて描く (クリック位置と一致する。代わりにその欄だけ字間が不自然になる)。C) 非対称を受け入れて文書化し、表なしで InputField を持つシーンを読んだとき WARN を 1 行出す。Create > UI > Input Field でも案内を出す (実装は最小。代わりにデモと既定の状態でずれが残る)。どれを選んでも、spec.md:204 の「既存の WARN」を実態に合わせて直す
  2. [minor] 宛先: coder — 空の InputField で IME の変換を始めても、プレースホルダが消えず、未確定文字がプレースホルダの文字に重なって描かれる。年齢欄 (整数、プレースホルダ "AGE (NUMBERS ONLY)") で "１２にほn" を変換すると、両方が重なって読めない。原因: UIWidgets.cpp:1523 のプレースホルダを隠す条件が `f->text[0] != '\0'` (sim の確定文字) だけで、描画側で差し込む未確定文字 (BuildComposedField) を見ていない。空欄に日本語を打つのは IME で最初に通る道なので目に付く — 根拠: Runtime Release `--ui-demo` で、年齢欄をクリックして VK_IME_ON にし、"12niho" と打った。<sp>\shots\ime_int1_x4.png (4 倍に拡大) — 期待: 描画で未確定文字を差し込む経路で、未確定文字が空でない間はプレースホルダも隠す (uGUI も、文字か未確定文字があれば placeholder を出さない)。sim の状態とハッシュは変えない
  3. [minor] 宛先: coder — GameView の固定解像度の項目が spec と違う。spec.md:183 は「2560x1080 (21:9)」だが、一覧の表示は「2560x1080」だけ。縦持ちの 2 項目には注記が付いている — 根拠: <sp>\shots\gv_res_list.png — 期待: 「2560x1080 (21:9)」(ja/en の両方を Tr で)
検証した手段:
  - ビルド: Debug|x64 と Release|x64 を MSBuild で差分ビルドし、exit 0。エラーと警告の行は無い (再コンパイルは 2 TU だけ。全再ビルドでの警告確認はしていない)
  - selftest: bin\x64\Debug\Editor.exe --selftest-full をリポジトリ直下から (非表示) 実行した。154 スイート中 FAIL 2 = modalsynth (既知) と terminalconpty (非表示起動の既知)。ログ <sp>\selftest_full.log。browserembedproc は今回 PASS
  - check_rules: pwsh tools\check_rules.ps1 → 0 error / 72 warning (既存の rule 17 など)
  - replay_verify: 24 ジョブ PASS (下に詳細)
  - 版と番号: コミット範囲の diff で確認した。MYE_API_VERSION 38 (EngineAPI.h)、Interop.cs の kExpectedApiVersion 38 と末尾 3 デリゲートの順 (GetInputText / SetInputText / UIEditingInput) が EngineAPI.h の末尾 3 スロットと一致、check_rules の `38 = 212`。TypeId 103 UITextStyle (NoHash+UiAux) / 104 UIInputField (hashed+UiAux) / 105 UIEvents (NoHash+UiAux)。kSimSnapshotVersion / kReplayFileVersion / kNetProtoVersion を書き換える行は diff に無い。kEngineVersion "0.95.4" (Project.h)、engine_spec.md の Version 行、collab_fixture.ps1 の engineVersion が揃っている
  - Runtime Release `--ui-demo` を実操作した (SendInput、窓は副モニタ)
    - パスワード欄で入力すると '*' が 8→11 に増える。End、Backspace 長押し 1.2 秒でリピートして 15 字消える、Home の後に入力できる、Escape で元に戻る (combo3.png)
    - 整数欄に "a-1b2-3" を打つと "-123" になる。Ctrl+A/C でクリップボードが "-123" になる。Ctrl+V で貼り付く。単一行に "ab\r\ncd" を貼ると改行が落ちる。Enter で確定 (combo4.png)
    - 日本語 "日本語テスト" (VK_PACKET) が出る。Ctrl+C で "日本語テスト" がコピーされる。"貼り付け漢字" を貼り付けられる。Shift+←×3 と Shift+Home で選択できる (combo5.png / combo6.png)
    - Dropdown を開いて HARD を選び、閉じた後の Toggle SOLO の押下が効く (d1_open.png / d2_after.png)。WIRED のクリック
    - マウスのクリックとドラッグ → 指摘 1 (combo1.png)
  - IME (Microsoft IME。VK_IME_ON / OFF は自分が起動した窓にだけ送った)
    - パスワード欄では未確定文字が '*' と下線で出て、候補窓が未確定文字のすぐ下に出る (ime_pw1_screen.png)
    - 整数欄では確定した全角文字が捨てられる。変換を確定する Enter では欄を確定せず、編集が続く (combo8/9/10.png)
    - プレースホルダとの重なり → 指摘 2 (ime_int1_x4.png)
    - `--2d-demo` で IME を ON にしても、D と A の長押しでプレイヤーが左右に動く = WASD がゲームに届く (wasd.png)
  - Editor Release (`--project <sp>\rvproj --ui-demo --scene-view-ui`、作業ディレクトリは <sp>)
    - ボードで WIRED をクリックすると選択される。Hierarchy と Inspector が追従し、橙の枠とハンドルが出て、ImGuizmo は出ない (ed2_selwired.png)
    - Rect Tool で移動、右辺のリサイズ、回転をして、Undo 3 回で元に戻る (combo_rt.png)
    - アンカーのプリセット: Alt + 中央中央で anchor 0.5 / pos 0 / Rect x960 y540。ヒント行 "Shift: ピボットも設定 / Alt: 位置も設定" が出る (preset_alt_after.png / insp_rt.png)
    - 複数選択: Play 中にボードで Ctrl+クリックして 2 要素 (赤パネルと WIRED) を選ぶと、両方に枠が出る (主選択にハンドル、副選択に細い枠)。Inspector に "2 entities selected"。Shift + 中央中央で 2 つとも anchor/pivot 0.5 になり、矩形は動かない。Undo で戻る (combo_ms.png / combo_msp.png)
    - Set Native Size: テクスチャ無しの Panel ではボタンが無効表示になり、ホバーで "No texture to take the size from" が出る (native4.png / native5.png)
    - Nav ON: 開いた Dropdown の中だけに矢印が出て、モーダルの範囲と一致する (nav_on.png)。Play 中のボードの矢印 (play_scene0.png)。uiNavVisualize / gameViewPreset / sceneViewShowUi は rvproj\.mye\editor_settings.json に保存され、再起動後も Nav は ON のまま
    - GameView: 解像度の一覧 (gv_res_list.png → 指摘 3)。1920x1080 固定にすると "縮小 0.33x" (gv_1080.png)
    - UIEvents の Inspector (en 画面、WiredButton を選択): 説明文、行番号、OnClick、Target、Message、Value、× と "+ Add event" (uiev_en.png / uiev_en2.png)。呼び先に UI_MESSAGES が無いと、▼ の候補欄に "(no UI_MESSAGES declared on the target)" と出る (uiev_dd.png)。+ で 3 行目 (Target = this element、Message が空で警告マーク) が増え、× で消え、Ctrl+Z 2 回で順に戻る (uiev_add.png / combo_uiev.png)
    - WARN: GameLogic を読まない rvproj で Play し、WIRED ×2、SOLO、名前欄の確定をすると、"[ui] UIEvents on '…': the target has no script with OnMessage" が要素ごとに 1 回だけ出る (play1.png)。呼び先 UiEventHandler に C# プローブ (rvproj\assets\scripts\RvMsgProbe.cs、OnMessage でログを出すだけ) を付けると、WARN は 0 件になり、プローブが OnMessage を受け取る。WIRED 1 回で value=7 と value=-1 の 2 件が配線順に届き、SOLO と名前欄の分も届く (play2.png、<sp>\ed2.log)
    - Editor の GameView で Ctrl+C / Ctrl+V: 名前欄で Ctrl+A/C を押すとクリップボードが "abc" になる。"PASTE1" と "日本語の貼り付け" を貼り付けてコピーし直すと "abcPASTE1日本語の貼り付け" になる。ImGui の検索欄での Ctrl+C は ImGui 側のコピー ("wir") になり、ゲームは書き込まない
  - 文字: `Runtime.exe --ui-text-demo` を 1920x1080 で撮った。システムフォント (YuGothM.ttc) と `--font-embedded` (8x8) の 2 通り。縁取りと影、回転なしの影、8x8 のリッチテキスト (outline + shadow / bold / spacing)、大小混在の縁取り、Auto Size、Truncate / Ellipsis (textdemo_sys.png / textdemo_emb.png)
  - 読んだ範囲: spec.md、sub-01〜15.md、harness.md (申し送りを含む)、コミット範囲の diff。重点は UIInputField.cpp 全体、UIInteraction.cpp、UIWidgets.cpp の InputField 部、TickRunner.cpp の QueueUiEvents とクリップボード、EngineLoop.cpp の IME / クリップボード (2611-2621 の書き込み条件。リプレイ再生 = player.IsActive() と再シムでは書かない)、Input.cpp の IME 処理、UITextMetrics.cpp、InspectorWindow.cpp の Native Size / プリセット、DemoContentUi.cpp、ADR-044、test_checklists の M111、dogfooding #21/#22、engine_spec §6.17/§9.5、ui-authoring.md
  - 既知の制限として文書にあることを確認した: R9、ゲームから IME を求める API が無いこと、文節ごとの強調が無いこと、contentType によらず IME を ON にすること
  - 未確認 (理由):
    - 高 DPI での候補窓の位置: 2 枚のモニタがどちらも 96 DPI で、DPI を変えると利用者の画面設定を書き換えることになる
    - ゲームパッド: 接続されていない
    - 複数行 InputField の実操作 (2 種の Enter、未確定文字の折り返し): デモに複数行の欄が無い。selftest-full の UI スイートは PASS したが、実画面は見ていない
    - ボードの RT のヒステリシス (ズームで RT を作り直すか): ズームの往復を計測していない
    - ワールド追従 UI のクリック選択: デモに対象が無く、作る時間を取らなかった
    - Native Size の IsPending 表示: 読み込み中のテクスチャを再現する手段が無かった (コードは InspectorWindow.cpp:1254 で分岐している)
    - 回転した要素の影: text demo に回転した要素が無い
    - Editor の ja 画面での UIEvents: 2 回目の起動から UI が英語になり、ja では撮っていない (Tr の両言語はあると check_rules で確認)
    - 主モニタでの操作: 利用者の全画面窓 (PickerHost) が前面にあるため、主モニタではマウス入力が届かない。すべて副モニタで行った
replay_verify の結果: MYE_REPLAY_JOBS=3 で tools\replay_verify.bat を PowerShell ツールから実行し、`[parallel] all 24 jobs passed in 467.1s`、exit 0 (ログ <sp>\replay.log。time travel / what-if probe も ALL PASS)。chcp は変えていない。shot_verify と net_verify は coder の sub-15 の結果 (shot 33 PASS / net PASS) を参照しただけで、再実行していない
後始末:
  - クリップボード: 試験の前に Get-Clipboard -Raw で文字 (7 文字) を <sp>\clip_backup.txt に退避した。試験で "-123" / "ab\r\ncd" / "日本語テスト" / "貼り付け漢字" / "abc…" / "wir" に書き換わったので、最後に Set-Clipboard で退避した文字に戻した (戻した後に Get-Clipboard で 7 文字、一致を確認した)
  - IME: VK_IME_ON にした窓 (自分の Runtime の 3 窓) では、終わる前に VK_IME_OFF を送ってから閉じた。利用者の他の窓の IME には触れていない
  - プロセス: 自分が起動した Editor (35740 ほか) と Runtime (3564 ほか) だけを止めた。replay_verify は自然に終わり、残っているプロセスは無い。selftest-full (45108) は自然に終わった
  - リポジトリ: git status は既存の plans の変更 2 件と、この review-1.md だけ。プローブ (RvMsgProbe.cs) はスクラッチのプロジェクト <sp>\rvproj にだけ置いた。assets\editor_settings.json は作られていない
前回指摘の消込: (round 1 のため無し)
```
