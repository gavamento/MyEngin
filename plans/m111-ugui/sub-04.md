# sub-04: アンカーの可視化とドラッグ + プリセットの Shift/Alt + Set Native Size

- 依存: sub-03
- 状態: 未着手
- 往復: 0

## やること
spec 4.1「A3. アンカー」「A4. アンカープリセット」「A5. Set Native Size」。

0. (sub-03 round 1 からの持ち越し。spec 8. 変更履歴を参照)
   (a) Rect Tool の Ctrl 移動の刻みを 1 キャンバス単位に固定する (`snapTranslate` は使わない)。
   (b) Alt + 押下がハンドル (角・辺・回転の帯・pivot) の上なら、Alt オービットより Rect Tool を優先する。ハンドルの外は今どおりオービット。2D・3D の両方で確かめる。
   (c) ハンドルの無い要素の点線を、画面 px で固定の周期 (例 5 px 描いて 4 px 空ける) にする。`--ui-demo` の Slider の Handle に寄った絵で、点線と分かること。

1. アンカーの三角: 主選択の UI ノード (親の基準矩形がある・Canvas でない) について、親矩形 (既定キャンバス単位に直して板の上) の anchorMin / anchorMax の 4 点に三角 (白塗り・暗い縁、外向き)。
2. 三角のドラッグ: その三角が担うアンカー成分を動かし、矩形を保つよう RectToTransform。Shift で矩形の対応する角も一緒に (= その角の位置をアンカー点に合わせて動かす)。アンカーが 1 点に集まっているときはまとめて動かす。スナップ (親の 0 / 0.5 / 1、兄弟のアンカー値、自分の矩形の辺) は画面上 6 px、Ctrl で無効。ドラッグ中は三角の近くに「x 0.25 / y 0.50」(小数 2 桁)。Undo は Rect Tool と同型。駆動される要素は描くがドラッグ不可。
3. プリセット: Inspector の 4x4 ピッカー (`InspectorWindow.cpp:2723-2775`) の書き込みを、純関数 (例 `uilayout::ApplyAnchorPreset(rt, presetCol, presetRow, setPivot, setPosition, resolvedRect, parentRect)`) に出して:
   - 修飾なし = 矩形を保つ、Shift = pivot も、Alt = 位置も (spec 4.1 A4)。`ImGui::GetIO().KeyShift / KeyAlt` を読む。
   - ピッカーの下に「Shift: ピボットも設定 / Alt: 位置も設定」(Tr)。押しているキーの側を強調表示。
   - 複数選択は各要素に適用、Undo 1 件 (`undo.Record` の既存の形)。
4. Set Native Size: UIElement の Inspector (kind 0) にボタン「ネイティブサイズ」(Tr、英語 "Set Native Size")。押すと選択中の各要素: RectTransform が無ければ追加、`anchorMax = anchorMin`、`sizeDelta = (tex.width, tex.height)`。テクスチャ無し・`IsPending`・駆動される要素では `BeginDisabled` + ツールチップで理由。Undo 1 件。

## やらないこと (このサブでは)
- Inspector の数値欄でアンカー / pivot を変えたときの逆算 (今どおり生の値)。Raw モード。

## 触る場所 (planner の見立て)
- `src/Engine/Engine/UI/UILayout.h/.cpp` (ApplyAnchorPreset、アンカーのドラッグの逆算)、`UISelfTest.cpp`
- `src/Editor/Windows/Scene/InspectorWindow.cpp` (ピッカー cpp:2723-2775、ラベル cpp:344-398、UIElement の描画)
- `src/Editor/Windows/Scene/SceneViewWindow.cpp` / sub-03 の Rect Tool のファイル
- `LocalizationTable.inl`

## 受け入れ条件 (このサブ)
spec 5. の 15〜17。
0. 上の 0. (a)〜(c): (a) と (b) は合成入力の一時プローブで値を確かめる (Ctrl 移動の anchoredPosition が整数になること / Alt + 辺の押下で対称リサイズになること)。(c) は絵で確かめる。
1. プリセット 16 種 × (修飾なし / Shift / Alt / 両方) × 既存の要素 3 種 (一致アンカー / 伸縮 / 回転) で: 修飾なしは解決済み矩形が 1e-3 以内で不変、Shift は pivot がプリセットの点、Alt は位置がプリセット (固定軸 anchoredPosition 0、伸縮軸 余白 0) — selftest。
2. アンカーのドラッグの一時プローブ (矩形不変 / Shift で角が動く / スナップ)。
3. Set Native Size の selftest (256x128 → sizeDelta 256x128、伸縮 → 一致)。テクスチャ無しで無効の絵。
4. アンカーの三角とドラッグ中の値表示の絵。プリセットの説明行の絵 (ja / en)。
5. gold0 / `check_rules` / ビルド 0 警告。

## 検証コマンド
- ビルド Debug / Release、`--selftest` (UI 系)、`check_rules`、一時プローブ + `--screenshot`、`--ui-demo --select <名前> --height 3000 --screenshot` (Inspector の縦長撮影、M75f の手順)

## 実装メモ (coder が追記)

## フィードバック履歴
