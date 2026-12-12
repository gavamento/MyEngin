# sub-10: リッチテキスト (`<color>` `<b>` `<size>`)

- 依存: sub-09
- 状態: 未着手
- 往復: 0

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

## フィードバック履歴
