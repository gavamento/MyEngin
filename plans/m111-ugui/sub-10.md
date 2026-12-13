# sub-10: リッチテキスト (`<color>` `<b>` `<size>`)

- 依存: sub-09
- 状態: OK (commit a980cd27)
- 往復: 1

## やること
spec 4.1 B の「リッチテキスト」。

0. (sub-09 round 1 からの持ち越し、should) 切り詰め (UITextShape.cpp の Shape の overflow 部分) を関数に分け、毎フレームの std::vector keep の確保をなくす (thread_local の pens と同じ扱い)。区間ごとの書式を足す前に行い、golden `ui_text` が不変であることを確かめる。描画側では `g.run` の bold を見ること (sub-08 からの申し送り)。

1. タグの解釈 (組版関数の前段、純関数・scalar): `<color=#RGB|#RRGGBB|#RRGGBBAA|名前>` / `</color>`、`<b>` / `</b>`、`<size=N|Npx|N%|+N|-N>` / `</size>`。名前は red, green, blue, white, black, yellow, orange, purple, grey (値は TMP の色名に合わせる。記憶なら「記憶による」とコメント)。入れ子はスタック、閉じ忘れは文末で閉じる、**解釈できないタグは文字として出す**、タグは測らず描かない。`richText` が false なら何も解釈しない。
2. 組版の run (sub-07 で用意した区間) に色・太字・倍率を載せる。行高はその行の最大の倍率で決める (TMP と同じ。行のベースラインを揃える)。Auto Size は size タグを基準倍率に対する比として一緒に縮める。「…」の色は直前の文字の色。
3. sim の Measure も同じ解釈を通す (size と b が幅・高さに効く。色は効かない)。
4. ショーケースに 1 行 (色の切替・太字・大きさの混在)。`ui_text` 更新。

## やらないこと (このサブでは)
- 他のタグ (`<i>` `<u>` `<s>` `<sprite>` `<noparse>` `<align>` 等)。InputField でのリッチテキスト。

## 触る場所 (planner の見立て)
- 組版関数 (`uitext::`)、UIRenderer の新経路、ショーケース

## 受け入れ条件 (このサブ)
spec 5. の 21, 24, 29。
1. タグの selftest: 各タグの効果、`<戻る` / `a<b` / `<color=zzz>` / `<size=>` は文字のまま、閉じ忘れ、入れ子、richText off。組版の一致 selftest に size / b のタグ入りを追加。
2. 見本の絵。gold0 / `ui_widgets` maxDiff 0、`ui_text` 更新、`replay_verify` PASS、`check_rules`、ビルド 0 警告。

## 検証コマンド
- ビルド Debug / Release、`--selftest` (UI 系)、`check_rules`、`tools\shot_verify.bat`、`tools\replay_verify.bat`

## 実装メモ (coder が追記)
SELF_EVAL: sub-10 (round 1)
実装:
  - src/Engine/Engine/UI/UITextShape.cpp:ApplyOverflow (新設) — Shape の切り詰め部分を関数に分けた。`keep` は thread_local の `std::vector<int32_t>` (assign で再利用、pens と同じ扱い) にして毎フレームの確保をなくした。GlyphPen / ShapeMetrics / RunAdvance も無名名前空間へ出した。
  - UITextShape.cpp:ParseRichText (新設、UITextShape.h に宣言) — `<color=…>` `<b>` `<size=…>` と閉じタグを解釈する純関数。結果はタグを除いた text と、byteBegin が text の位置の TextRun 列 (RichText)。解釈できないタグは文字のまま。
  - UITextShape.cpp:Measure / ShapeStyled — richText が true で '<' を含むときだけ ParseRichText を通す (PrepareText)。size の基準は入力の fontScale (Auto Size で動かす前)。Auto Size の探索は Shape をそのまま呼ぶので size タグが比として一緒に縮む。
  - UITextShape.cpp:Shape — 行ごとに文字の倍率の最大 (ShapedLine::scaleMilli) を求めて行高にする。行高の積み上げは ShapeMetrics (StackHeight / HeightOf / LineHeight)。切り詰め (visLines) と整列 (ln.y) も行ごとの高さで積む。ShapedText::runs に区間を写し、ShapedGlyph::run が指す。
  - src/Engine/Engine/UI/UITextShape.h — ShapedLine::scaleMilli、ShapedText::runs、RichText、ParseRichText を追加。
  - src/Engine/Engine/UI/UIRenderer.cpp:PushStyledText → PushStyledBitmap / PushStyledSdf に分割 (planner の nit)。グリフごとに g.run の倍率・太字・色を使う (太字は style.bold ではなく run.bold)。ベースラインは行の最大倍率の文字で決め、小さい文字は揃える (GlyphTopPx)。色は RunColor (RGB は区間、α は区間の α × 要素の α)。
  - UIRenderer.cpp:BakeSource — 先焼き (PrebakeStyledText) とフェーズ 1 の EnsureText には、タグを除いた文字列を渡す (タグ文字そのものは焼かない)。
  - src/Engine/Engine/UI/UIRenderer.h — PushStyledBitmap / PushStyledSdf / StyledDecor の宣言。
  - src/Engine/Engine/UI/UITextSelfTest.cpp — リッチテキスト 17 項目 (解釈の純関数、組版への効き、「…」の色・倍率、Auto Size、Measure と ShapeForRender の一致 = 7 文字列 × 2 フォント × 字間 2 × 行間 3 × 倍率 2 × 幅 3 × wrap)。
  - src/Engine/Engine/Demo/DemoContentUi.cpp:BuildUiTextShowcaseScene — 末尾に `RichLine` を 1 行足した (色の切替・太字・大きさの混在)。
  - tests/golden/ui_text.png — 更新 (--update は使わず、撮った actual を 1 枚だけコピー)。
技術解説:
  - 技術: タグの前段解釈 (ParseRichText) + 区間 (TextRun) 方式 — 組版 Shape 自体はタグを知らない。前段でタグを取り除いた文字列と「この位置から倍率 / 太字 / 色が変わる」区間の表を作り、Shape は sub-07 から用意されていた `ShapeInput::runs` を引くだけ。sim の Measure も描画の ShapeStyled も同じ PrepareText → ParseRichText → Shape を通るので、タグの有無で箱と文字がずれない (spec D14)。却下した案: Shape の文字ループの中でタグを読む (折り返し・切り詰め・Auto Size の探索の各所でタグ幅 0 の扱いが散る)。
  - 技術: タグ解釈 = '<' から '>' まで (48 バイト以内、途中に '<' / 改行が無い) を切り出して ASCII 大小無視で名前を引く 1 パス。開きタグは直前の値をスタック (種類ごと深さ 16) へ積み、閉じタグで戻す。値が読めない・深さ超過・対応する開きが無い閉じは「解釈できない」とし、'<' を文字として出して次の 1 バイトから読み直す。そのため `<戻る` `a<b` `<color=zzz>` `<size=>` `1 < 2 > 0` は文字のまま、`<<b>>` は内側だけが効く。閉じ忘れは何もしない (最後の区間が文末まで続く = 文末で閉じる)。
  - 技術: size の値は整数の倍率 (scaleMilli、1000 = 1.0) に畳む。`N` / `Npx` = 行高 N キャンバス単位 (比 = N / (kLineH × fontScale))、`N%` = 今の倍率 × N/100 (整数)、`+N` / `-N` = 基準の行高 ± N (累積しない)。範囲は 0.001〜100 倍に頭打ち。float の割り算は入力が整数 (数字は 1000 倍の整数で読む) の 1 回だけ、floor(x + 0.5) で整数へ。
  - 技術: 行高は「その行の最大の倍率」 (TMP と同じ)。Shape は閉じる行ごとに ShapedLine::scaleMilli (文字の run の最大。文字の無い行はそのときの区間) を記録する。行の高さの積み上げは整数 (倍率の和) + 1 回の float 変換 (ShapeMetrics::StackHeight)。全行が 1000 のときは従来の `n × lineScale` と同じ式を通すので、リッチテキストの無い文字のビットは変わらない (ui_text の差分は新しい 1 行の範囲だけ = x 331〜496 / y 128〜145、他の 33 枚は変化なし)。
  - 技術: ベースライン揃え — Shape は文字の y に「行の上端」だけを入れ、描画が `GlyphTopPx` で決める。行の倍率 kLine のベースライン (= ascent × kLine) に対し、区間の倍率 kRun の文字は `lineTop + ascent·kLine + yoff·kRun`、同じ倍率なら従来の `lineTop + (ascent + yoff)·k` の式 (ビット保存)。大きい文字は下へはみ出さず、小さい文字は行の下側に座る。
  - コード: UITextShape.cpp:ParseRichText(src, base, fontScale, out) — 入力 = タグ入り UTF-8。処理 = 上記の 1 パス。出力 = out.text (タグ無し) と out.runs (先頭は base、byteBegin 昇順)。commit は「cur を現在の出力位置から始まる区間にする」で、同じ位置の区間は上書きする (空の区間を残さない)。呼び出し: Measure / ShapeStyled の PrepareText と、UIRenderer の BakeSource (先焼き用に文字だけ取り出す)。
  - コード: UITextShape.cpp:Shape — 追加は 3 点: (1) run の引き直しを '\n' や制御文字より前に出した (空行の高さを今の区間で決めるため)、(2) 文字ごとに lineScaleMilli = max(…, run.scaleMilli)、closeLine で ShapedLine::scaleMilli に入れる、(3) 行間の下限を `-最小の行高` にした (小さい行で行送りが負になって逆順に重ならないよう。全部 1000 なら従来の `-lineScale`)。抜粋:
      `ln.scaleMilli = lineScaleMilli > 0 ? lineScaleMilli : static_cast<int32_t>(runs[runIdx].scaleMilli);`
      `ln.y = top + m.StackHeight(stackedMilli, i) + static_cast<float>(i) * m.lineExtra;`
  - コード: UITextShape.cpp:ApplyOverflow — 切り詰めは (a) 見える行数 visLines を「行の上端 + その行の高さ <= rectH」で数える、(b) 各行の残す文字数 keep を幅で決める、(c) 末尾「…」を最後に見える行の最後の文字の run (ellipsisRun) の倍率・太字で測って付ける、(d) その場で詰め直す、の 4 段。keep は thread_local の vector。ellipsisRun の添字で runs[…] を引くので、「…」の色・倍率・太字は直前の文字と同じになる。
  - コード: UIRenderer.cpp:PushStyledSdf — 区間 (run) が変わるたびに `makePaint(run)` で SdfStyleBlock (色・縁の位置・縁取りの縁・影) と k (焼き px → 実 px) と expandPx を作り直す。距離場の太字 (bodyEdge) と縁取り幅 (widthValue = outlinePx / k × kValuePerPx) は k に依るので、区間ごとに計算し直さないと倍率の違う文字で縁取りの太さが崩れる。縁取り・影の色は要素のまま (タグの色は本体だけ)。PushStyledBitmap (内蔵 8x8) も同様に、重ね描きの太字のずらし量を `run.bold` と run の倍率で決める。
  - コード: UIRenderer.cpp:RunColor — `<color>` の α は要素の α と掛ける (要素のフェードで本文の色も消える。縁取り・影の α を要素の α に掛けるのと同じ考え方)。
  - 前提・落とし穴: (1) richText 既定 true なので、`<` を含む既存の UITextStyle 付き文字は解釈される。解釈できないタグは文字のままなので、`<戻る` のような文字列は変わらない (テストで固定)。UITextStyle を持たない旧経路の文字は不変 (gold0 / ui_widgets は maxDiff 0)。(2) 256 バイトの上限 (UIElement.text) はタグ込み。(3) sim の Measure は色を読まず、size と b だけが幅と高さに効く。色が違っても同じ寸法になる (テストで固定)。(4) 区間の byteBegin は「タグを除いた text」のバイト位置 (元の文字列ではない)。InputField のキャレットなどが元の文字列の位置を使うなら変換が要る (sub-11 以降。リッチテキストは InputField では使わない)。(5) ShapedGlyph::run は ShapedText::runs の添字。Shape は runs を毎回コピーするので、ShapedText は ShapeInput の runs が消えた後でも自己完結している。(6) 描画の Dropdown 差し替え文字 (VisualOverride.text) は L611 の font_.EnsureText に生の文字列を渡しているが、これはリッチテキスト以前から旧アトラスへの焼きで、書式付きの要素は上のフェーズ 1 で BakeSource を通る。
  - 選ばなかった案: (a) タグの数だけ Shape を分けて呼ぶ — 折り返しが区間をまたぐと決まらない。(b) 描画側でタグを読む — sim と描画で解釈が 2 本になり D14 に反する。(c) 行高を行の先頭の文字の倍率で決める — TMP と食い違い、大きい文字が次の行に重なる。
仕様との差分:
  - [追加] 対応する開きが無い閉じタグ (`x</b>` など) は文字として出す — 仕様は「解釈できないタグは文字」だけ。TMP は無視するが、UI 文字列を壊さない側 (可逆) に倒した。無視にするなら ParseRichText の 3 つの `else if (…Depth > 0)` を false の枝で ok = true にするだけ
  - [追加] 深さ 16 (種類ごと) を超える開きタグは文字として出す — 仕様に上限なし (固定長スタックのため)。タグ 1 個は 3 バイト以上、text は 256 バイトなので 16 を超える入れ子は実質作れない
  - [追加] `<size>` は小数 (`12.5`) と `px` 付きの +N / -N も読む。値は 0.001〜100 倍に頭打ち — 仕様の範囲外の入力の扱い
  - [追加] `<color>` の α は要素の α と掛ける — 仕様は未規定 (フェードで消える挙動を優先)
  - [追加] 行送りの下限を「-最小の行高」にした (従来は -lineScale)。size タグで行が小さくなっても行送りが負にならないため。リッチテキストが無ければ同値
  - [追加] 空行 (文字の無い行) の高さは、その位置の区間の倍率で決める — 仕様は未規定
  - [追加] PushStyledText を PushStyledBitmap / PushStyledSdf に分けた (planner の nit)
  - 色の名前の値 (red #FF0000, green #008000, blue #0000FF, white, black, yellow #FFFF00, orange #FFA500, purple #800080, grey #808080) は TMP の色名に合わせたつもりだが記憶による (コメントにも書いた)。特に green が #00FF00 か #008000 かは未確認
検証:
  - Debug / Release ビルド (MSBuild、MyEngine.sln) → 0 警告 0 エラー
  - MYE_SELFTEST_ONLY=ui Editor.exe --selftest (Debug、リポジトリ直下から) → ALL PASS (UI text 自己テストにリッチテキスト 17 項目を追加。初回は size の期待値の作り方の誤りで 1 FAIL → テスト側を直して再実行)
  - Editor.exe --selftest (Debug、fast 層、134 スイート) → 1 FAIL = modalsynth (既知の別件。UI 系は全 PASS)
  - tools\check_rules.ps1 → 0 error (72 warning は既存)
  - tools\shot_verify.bat → 1 枚だけ差分 (ui_text。差分の画素は新しい 1 行の範囲 x 331〜496 / y 128〜145 の 636 画素だけ。ほかの 33 枚、gold0 と ui_widgets を含む、は maxDiff 0〜tol 内で PASS)。ui_text の golden は --update を使わず actual を 1 枚だけコピーして更新。Debug の --ui-text-demo 撮影 SHA-256 (304B8CD5…) は新 golden と同一
  - MYE_REPLAY_JOBS=3 tools\replay_verify.bat (PowerShell ツールから) → PASS (24 ジョブ、403.8 秒)。最初に Bash ツールの `cmd //c` で起動したときは bat の読み取りが崩れて demo / parts が exit 1 になった (起動方法の問題で、PowerShell から起動し直して PASS)
  - 目視 (Read で tests\actual\ui_text.png): `Rich colour bold big and small mix` の 1 行で、colour = 橙・mix = 緑、bold は太く、big は大きく、small は小さく、行のベースラインが揃っている。ほかの部分に崩れなし
  - 一時プローブは足していない。grep -rn PROBE src/Engine/Engine/UI → 残り無し。assets\editor_settings.json は生成していない
自己採点 (1-5):
  仕様適合: 4 — やること 0〜4 を実装。仕様は未規定の差分 (閉じ単独・色の α・小数) を [追加] に挙げた。Inspector の説明は触っていない
  正しさ: 4 — selftest 17 項目 + 既存の一致テスト全 PASS、golden は新しい 1 行の範囲だけ変化、replay PASS。描画の倍率違いのベースライン・縁取りは目視 1 枚のみ (8x8 側のリッチテキストは見本に無く未撮影)
  コード品質: 4 — 切り詰めと描画を関数に分けた。PushStyledSdf の makePaint は区間ごとの再計算で、倍率が違う run を持つ文字列だけ余分に動く。ParseRichText はやや長い (タグ種別の分岐)
  テスト: 4 — 解釈・効き・「…」・Auto Size・一致を固定。描画 (色・ベースラインの座標) は自動テストが無く shot 1 枚の目視
不安・質問:
  - green の値 (#008000 とした) と、対応する開きの無い閉じタグを文字で出す方針の可否 (差分欄)
  - spec 4.1 の「`<size=N>` = fontScale N/10」は、要素の fontScale に対する比として実装した (N = 10 × fontScale で 1.0 倍)。絶対の行高にする (Auto Size で縮めても N は縮まない) 解釈だと「size タグを比として一緒に縮める」と食い違うため
触ったファイル:
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UITextShape.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UITextShape.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIRenderer.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIRenderer.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UITextSelfTest.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\Demo\DemoContentUi.cpp
  - C:\HAL\MyEngin\tests\golden\ui_text.png
  - C:\HAL\MyEngin\plans\m111-ugui\sub-10.md (実装メモのみ)
申し送り:
  - sub-11 (InputField): リッチテキストは InputField では使わない (spec のやらないこと)。InputField の組版が uitext::Shape を使うときは richText を見ずに ShapeInput を直接組むか、style.richText = false で呼ぶこと
  - 区間の byteBegin はタグを除いた text の位置。Measure / ShapeForRender は元の文字列と結果が 1 対 1 でない (glyphs は元の文字列の途中を指さない)
  - 8x8 (内蔵フォント) のリッチテキストの絵は見本に無い。ui_text は --font-embedded で 8x8 になる要素も TTF の要素と同じ経路を通るが、色・倍率が違う 8x8 の見本は足していない
  - AGENTS.md の「次の番号」等は触っていない (ABI / TypeId / SimSnapshot は不変)

## フィードバック履歴
- round 1 (2026-12-13): OK
  - 追加 6 件を承認し、spec 4.1 B に追記した。
  - 色名は uGUI の公式の表と一致していたので、そのまま採った。
  - should: UITextShape.cpp:447 のコメント「TMP の色名の値。記憶による」は事実と違う。値の出典は uGUI の表。sub-11 のやること 0. で直す。
  - nit (reviewer 向け): 次の 2 点は撮影していない。
    - 内蔵 8x8 でのリッチテキスト
    - 倍率の違う文字に縁取り・影を付けたときの絵
