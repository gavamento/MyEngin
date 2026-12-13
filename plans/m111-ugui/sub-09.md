# sub-09: 文字の Auto Size と Overflow (切り詰め・末尾の省略記号)

- 依存: sub-08
- 状態: OK (commit f52fd2ea)
- 往復: 1

## やること
spec 4.1 B の「Auto Size」「Overflow」。

0. (sub-08 round 1 からの持ち越し、should) 先焼きの 2 回目以降のコストを計測し、SELF_EVAL に書く。
   - 状況: World::Clear が繰り返される場合 (Play の開始と終了の復元、タイムトラベルのシーク)。グリフはすでに焼けている。
   - 期待: 走査だけで済み、`--ui-text-demo` で Release 1 ms 未満の見込み。
   - 大きければ、焼けているかの確認を安くする (例: 要素の文字ごとに、前回焼いた World の版を覚える)。

1. Auto Size: `fontScaleMin..fontScaleMax` を 0.01 刻みの整数に直し、固定回数の二分探索で「矩形に収まる最大」を選ぶ (収まり = 組版の幅 ≤ 矩形幅 (wrap なしのとき) かつ高さ ≤ 矩形高さ)。収まらなければ最小。決定的 (反復回数固定、整数の刻み)。Layout Group の preferred は `fontScaleMax` で測る。
2. Overflow: 0 はみ出し (今と同じ) / 1 切り詰め (矩形の高さに入る行まで。wrap なしで幅を超える行は超える文字から描かない) / 2 末尾「…」(最後に見える行の末尾を「…」が入るまで削って付ける。U+2026 がフォントに無ければ "...")。preferred は切り詰め前。
3. 組版関数の出力に「描かれる範囲」を入れ、描画はそれだけを描く。sim の Measure は preferred (切り詰め前) を返す。
4. Inspector: autoSize が off のとき min/max を無効表示。overflow の列挙 (ja / en)。
5. ショーケースに Auto Size の箱 (同じ文字列を大きさの違う 3 つの箱に) と、切り詰め・「…」の箱を積み増す。`ui_text` 更新。

## やらないこと (このサブでは)
- Masking / Page / Linked / Scroll Rect。Auto Size の文字幅の圧縮 (TMP の WD%) と行間の調整。

## 触る場所 (planner の見立て)
- 組版関数、UIRenderer の新経路、`UILayoutGroup.cpp` (preferred の扱い)、`InspectorWindow.cpp`、`LocalizationTable.inl`、ショーケース

## 受け入れ条件 (このサブ)
spec 5. の 21, 24, 28。
1. Auto Size の selftest: 選ばれた倍率で収まり、+0.01 では収まらない (上限でなければ)。
2. Overflow の selftest: 切り詰めの行数、「…」の位置、「…」の無いフォントで "..."。
3. 見本の絵。gold0 / `ui_widgets` maxDiff 0、`ui_text` 更新、`replay_verify` PASS、`check_rules`、ビルド 0 警告。

## 検証コマンド
- ビルド Debug / Release、`--selftest` (UI 系)、`check_rules`、`tools\shot_verify.bat`、`tools\replay_verify.bat`

## 実装メモ (coder が追記)

SELF_EVAL: sub-09 (round 1)
実装:
  - src/Engine/Engine/UI/UITextShape.h / .cpp: ShapeInput.overflow、ShapedText.visible / fontScale / truncated、AdvanceSource::Has を追加。Shape に切り詰め・末尾「…」を実装 (文字ごとの整数ペン位置を記録して、行数 → 幅 → 「…」の順に詰め直す)。ShapeStyled に Auto Size の固定回数の二分探索 (0.01 刻みの整数)、Measure は Auto Size の要素を fontScaleMax・切り詰め前で測る
  - src/Engine/Engine/UI/UIRenderer.cpp: PushStyledText の文字倍率を shaped_.fontScale (Auto Size が選んだ値) に。距離スケール (res.scale) がある Auto Size の要素は min / max にも掛けて渡す。overflow == 2 の要素は「…」と '.' を焼成 (先焼き・フェーズ 1 の両方)
  - src/Engine/Engine/UI/UITextSelfTest.cpp: Auto Size の数値と性質 (384 ケース)、Overflow の数値 (切り詰め行数・幅・「…」の位置・"..." への切替・実フォント) を追加
  - src/Engine/Engine/Demo/DemoContentUi.cpp: ショーケースに Auto Size の箱 3 つ (同じ "Auto Size" を 330x100 / 200x56 / 114x56) と Overflow の箱 3 つ (切り詰め / 「…」 / 1 行の「…」) を末尾へ積み増し。tests/golden/ui_text.png を更新
  - src/Engine/Core/Ecs/Components.h: UITextStyle のコメントを現状に (挙動変更なし)
  - 0. 先焼きの 2 回目以降のコスト: 計測のみ (一時プローブ、削除済み) → 変更不要と判断
技術解説:
  - 技術: Auto Size = 整数の二分探索。倍率を 0.01 刻みの整数 (100 = 1.0) に直した [lo, hi] (fontScaleMin / Max を floor(x*100+0.5)、非有限は 1.0、max < min は min に揃える) で、「収まる」(組版の高さ <= 矩形高さ、折り返さないときは幅も <= 矩形幅) の最大を探す。mid = lo + (hi-lo+1)/2 で、収まれば lo = mid、収まらなければ hi = mid-1。反復回数は定数 kAutoSizeIterations = 17 (範囲の上限 100000 = 2^17 未満) で打ち切るので、入力が同じなら同じ手順・同じ結果。float は mid / 100.0f の 1 回の除算だけ。どれも収まらないと lo (= 最小) のまま。探索中の試し組版は同じ Shape() を overflow 無しで呼び、収まりは out.size で見る。却下案: (a) 線形走査 (最大 100000 回の組版)、(b) 実数の二分探索 (反復の収束が float の丸めに依存)、(c) 1 回の組版から倍率を逆算 (折り返しで行数が非線形に変わるので当たらない)。
  - 技術: Overflow の切り詰め = Shape の中で整列の前に詰め直す。各文字を置くたびに (置いた後のペン位置, 最後の字間を引いた行幅) の整数を thread_local の pens へ記録する (overflow が 0 のときは記録しない)。(1) 高さ: stride = 行高 + 行間 (>= 0) として i * stride + 行高 <= rectH を満たす行数だけ残す (1 行にも満たない箱でも先頭行は残す)。(2) 幅: 折り返さないとき (wrap off かつ rectW > 0)、各行で toWidth(widthEnd) <= rectW の文字までを残す。(3) overflow == 2 で最後に見える行が切られた / 下の行を描かないとき、その行末へ「…」を付ける: U+2026 を AdvanceSource::Has が持つと答えれば 1 字、無ければ '.' 3 つ。「…」の幅 (最後の字間を引く) を求め、行の末尾の文字を 1 つずつ削って ペン位置 + 幅 <= rectW になるところで付ける。「…」だけでも入らない箱は何も付けず、その行は空。glyphs は同じ配列の中で前へ詰める (書き込み位置 <= 読み位置)。整列 (AlignX / AlignY) は切り詰め後の寸法 (out.visible) に対して行う。out.size は切り詰め前のまま = sim の Measure / preferred と同じ値。
  - 技術: 「…」の有無の判定 = AdvanceSource::Has。face があれば FontFace::HasGlyph、無ければ cook 済みの表 FontMetrics::Has (BMP 外と表なしは常に false)。内蔵 8x8 (表も face も無い) は false なので "..." へ倒れる。
  - コード: UITextShape.cpp:ShapeStyled (描画の入口、ShapeForRender 経由で UIRenderer::PushStyledText が毎フレーム呼ぶ) — autoSize のとき rectW / rectH > 0 なら二分探索、in.fontScale = lo / 100.0f にして最後に本番の Shape (overflow 有り) を 1 回。要の部分:
      for (int32_t i = 0; i < kAutoSizeIterations && lo < hi; ++i) {
          const int32_t mid = lo + (hi - lo + 1) / 2;
          probeIn.fontScale = static_cast<float>(mid) / 100.0f;
          Shape(probeIn, advance, probe);
          if (AutoSizeFits(probe.size, wrap, rectW, rectH)) { lo = mid; } else { hi = mid - 1; }
      }
    Measure (Layout Group の preferred、sim) は同じ MakeInput で組んで overflow = 0、Auto Size は hi / 100.0f (= fontScaleMax) で測る。箱が十分大きいとき ShapeForRender と bit 一致 (selftest で固定)。描画側 PushStyledText は textScale = shaped_.fontScale * canvasScale で SDF / 8x8 のグリフ寸法を決める (Auto Size が選んだ倍率で描く)。
  - コード: UIRenderer.cpp の先焼き / フェーズ 1 — overflow == 2 の要素は "…." を EnsureText する (「…」か '.' のどちらを使うかは Shape が決めるため両方焼く)。焼けていないグリフは描かれないので、これが無いと「…」が消える。
  - コード: 先焼き (PrebakeStyledText) の 2 回目以降の計測 (task 0): Release で `--ui-text-demo` の先焼きを同じ呼び出しで 3 回続けて測ると 1 回目 75.8 ms (110 字を焼く)、2 回目 0.0081 ms、3 回目 0.0040 ms (一時プローブ、削除済み)。要素 約 90 個の走査だけで 10 マイクロ秒未満 = 見込みの 1 ms を 100 倍以上下回るので、焼き済み判定は安くしない (World の版を覚える等の複雑さを足さない)。World::Clear (Play の開始/終了・タイムトラベルのシーク) ごとに起きても影響しない規模。Debug の 2 回目は未測定。
  - 前提・落とし穴: (1) Auto Size は Layout Group の preferred を fontScaleMax で測るので、Auto Size の要素を Content Size Fitter に入れると箱は最大倍率の大きさに伸びる (仕様どおり)。(2) 折り返しありの Auto Size の収まりは「高さ <= 矩形高さ」だけで見る (幅は折り返しで決まる)。折り返しで行数が増減するため、倍率に対する収まりは厳密には単調でない。二分探索は単調を仮定するので、選ばれた値は「収まる」を保証するが「+0.01 で必ず収まらない」を保証しない場合があり得る (selftest の 384 ケース = 6 文字列 x 4 幅 x 4 高さ x wrap 有無 x 2 フォントでは全て成立)。(3) 距離スケール (ワールド UI) の要素は el.fontScale と矩形の両方に res.scale が掛かるので、Auto Size の min / max にも掛けて渡している。(4) overflow の「先頭行は必ず残す」は仕様の「矩形の高さに入る行まで」からの解釈 (差分欄)。(5) sim は Measure (切り詰め前・Auto Size は max) だけを読み、切り詰めと Auto Size の探索は描画専用 (ShapeForRender) なので、sim の決定性・SimSnapshot・.rep には影響しない。
仕様との差分:
  - [追加] 高さが 1 行にも満たない箱でも先頭行は残す (overflow 1 / 2) — 仕様は「矩形の高さに入る行まで」。0 行だと描き始めの小さな箱で文字が丸ごと消えるため、最も小さく可逆な解釈として 1 行を保証した。0 行にしたければ UITextShape.cpp の `std::max(fit, 1)` を外すだけ
  - [追加] 「…」だけでも入らない箱は何も付けず、その行を空にする — 仕様は未規定
  - [追加] 「…」は最後に見える行にだけ付ける。ほかの行が幅を超える場合は切り詰めと同じく文字を落とすだけで「…」は付かない — 仕様の「最後に見える行の末尾」に従った
  - [追加] Auto Size の探索は rectW <= 0 または rectH <= 0 のとき最小倍率で描く (何も収まらないのと同じ扱い)
  - [追加] AdvanceSource::Has、ShapedText.visible / fontScale / truncated、ShapeInput.overflow — 組版関数の出力に「描かれる範囲」を入れる (やること 3) ための型の追加
  - [追加] Auto Size の min / max は res.scale (ワールド UI の距離スケール) を掛けて渡す — 仕様に無いが、fontScale と矩形が同じ倍率で動くため
  - 切り詰め・Auto Size の探索は描画専用 (ShapeForRender)。「Layout Group の preferred は fontScaleMax で測る」「preferred は切り詰め前」は Measure が担う (仕様どおり)
  - Inspector (autoSize off のとき min / max を無効表示、overflow の ja / en 列挙) は sub-07 / sub-08 で既に入っており、このサブでは変更していない
検証:
  - Debug / Release ビルド (MSBuild、MyEngine.sln) → 0 警告 0 エラー (UITextSelfTest の変数遮蔽の警告 C4456 が 1 度出たので直して再ビルド)
  - MYE_SELFTEST_ONLY=ui Editor.exe --selftest (Debug) → ALL PASS (UI text 自己テストに autosize 10 項目 + overflow 12 項目を追加。autosize の性質テストは 384 ケース)
  - Editor.exe --selftest (Debug、fast 層、134 スイート) → 1 FAIL = modalsynth (申し送りの既知の別件。UI 系は全 PASS)
  - tools\check_rules.ps1 → 0 error (72 warning は既存。今回触っていない箇所)
  - tools\shot_verify.bat → 33 枚すべて PASS。gold0 (ui_probe x3, flow_title) と ui_widgets は golden を触らず maxDiff 0 のまま。ui_text は更新した golden で通る (--update は使っていない)。Debug と Release の `--ui-text-demo` 撮影は同一バイト (SHA-256 C149DFF0...)
  - MYE_REPLAY_JOBS=3 tools\replay_verify.bat → PASS (24 ジョブ、409 秒)
  - 目視 (Read で画像を確認): Auto Size の 3 箱は箱の大きさに応じて文字が大・中・小になり、切り詰めの箱は 2 行 (3 行目以降が消える)、「…」の箱は 2 行目末尾が「…」、1 行の箱は幅で切れて末尾が「…」。ショーケースの既存部分に崩れなし
  - 先焼きの 2 回目以降の計測 → 上記。Release 0.004〜0.008 ms
  - 一時プローブ (UIRenderer.cpp の PROBE 行) は削除済み。grep -rn PROBE src/Engine/Engine/UI → 残り無し。スクラッチパッドにしか画像・ログを置いていない (assets\editor_settings.json は生成していない)
自己採点 (1-5):
  仕様適合: 4 — 1〜5 を実装。差分欄の [追加] は小さく可逆 (特に最小 1 行の保証は planner の判断待ち)
  正しさ: 4 — 数値の期待値・性質テスト・Measure との一致・Debug/Release の絵の一致を確認。折り返し有りの Auto Size の非単調性は理論上残る (テスト内では未発生)
  コード品質: 3 — UITextShape::Shape が長くなった (切り詰めの lambda 化・関数分けを見送った)。PushStyledText の分割 (planner の nit) は任意として見送り
  テスト: 4 — 数値・性質・一致を網羅。GPU を通した「…」の絵は目視 + golden のみ。実フォントに U+2026 があるかで分岐するテスト項目は片方の分岐しか通らない
不安・質問:
  - 「高さが 1 行に満たない箱でも先頭行は残す」でよいか (仕様どおり 0 行にするなら 1 行を消すだけ)
  - ui_text の golden は WARP の 1 台でしか撮っていない (sub-07 から続く CI での確認は sub-15)
触ったファイル:
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UITextShape.h
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UITextShape.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UIRenderer.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\UI\UITextSelfTest.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\Demo\DemoContentUi.cpp
  - C:\HAL\MyEngin\src\Engine\Core\Ecs\Components.h
  - C:\HAL\MyEngin\tests\golden\ui_text.png
  - C:\HAL\MyEngin\plans\m111-ugui\sub-09.md (実装メモ)
申し送り:
  - sub-10 (リッチテキスト): ShapeStyled が TextRun 1 個を作る箇所 (Shape の runs) に区間を足す。切り詰めの「…」は最後の文字の run (ellipsisRun) の倍率・太字を使う。rich text で <size> が入ると、Auto Size の探索は Shape をそのまま呼ぶのでそのまま効く。pens はグリフと同じ添字で並ぶ前提 (制御文字は glyph に入らないので揃っている)
  - 先焼き: 今回は変更不要。Debug の 2 回目コストは未測定 (Release 0.008 ms)
  - 「…」はフォントが U+2026 を持たないと "..." (3 グリフ)。テストフォント MPLUS1p が U+2026 を持つかは selftest の分岐でどちらでも通る作りで、持つかどうかの記録はしていない

## フィードバック履歴
- round 1 (2026-12-13): OK
  - 「最低 1 行」「…」が入らない行は空」「矩形 0 以下は最小倍率」「距離スケールを min / max へ」を承認し、spec 4.1 B に追記した。最低 1 行は [ユーザーに聞ける]。
  - should: 次の 2 点は、sub-10 で切り詰めに区間ごとの書式が入るときに直す。
    - 切り詰めで毎フレーム確保している std::vector keep を、thread_local の pens と同じ扱いにする。
    - Shape の切り詰め部分を関数に分ける。
  - nit: MPLUS1p に U+2026 があるかを記録していない。selftest の「…」の分岐は片側しか通っていない。内蔵 8x8 の側で "..." は通っているので、このままでよい。
