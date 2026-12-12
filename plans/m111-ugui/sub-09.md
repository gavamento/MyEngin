# sub-09: 文字の Auto Size と Overflow (切り詰め・末尾の省略記号)

- 依存: sub-08
- 状態: 未着手
- 往復: 0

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

## フィードバック履歴
