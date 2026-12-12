# sub-03: Rect Tool (移動・リサイズ・回転・pivot) + `RectToTransform`

- 依存: sub-02
- 状態: 未着手
- 往復: 0

## やること
spec 4.1「A2. Rect Tool」。

1. 純関数 `uilayout::RectToTransform(const UIRect& rect, const UIRect& parentRect, XMFLOAT2 anchorMin, XMFLOAT2 anchorMax, XMFLOAT2 pivot, XMFLOAT2 scale) → (anchoredPosition, sizeDelta)` を `UILayout.h/.cpp` に。`RectFromTransform` (`UILayout.h:133`、式は :129-130) の逆。rect は「回転・スケール前の要素の矩形」(要素の属するキャンバス単位)。往復の selftest (9 アンカー + 伸縮 4 種 × pivot 5 × scale 2 種)。
2. 主選択の UI ノードにハンドル: 4 隅・4 辺中点 (白塗り青縁の四角、画面上 7〜8 px)、pivot (青い輪)、矩形の中 = 移動、角の外側 8〜20 px = 回転。ImGui の前景描画 + `ImGui::SetMouseCursor`。
3. ドラッグ: 押した時点の RectTransform と解決済み矩形・親矩形・xform を保存し、毎フレーム「押下時の状態 + マウスの移動量」から計算し直す (累積誤差を作らない)。
   - 座標の流れ: 画面 → レイ → z=0 の交点 → キャンバス (既定単位、sub-01 の逆変換) → 要素の属するキャンバス単位 (`/ CanvasOf().scale`) → 回転していれば要素の xform の逆でローカル軸へ。
   - リサイズ: 動かす辺だけ変える。Shift (角のみ) で押下時の縦横比、Alt で pivot 固定・両側対称。幅・高さは 0 で止める。結果を RectToTransform で anchoredPosition / sizeDelta へ。
   - 移動: anchoredPosition に差分 (要素の親のキャンバス単位)。Ctrl で整数丸め (既存のスナップ設定があれば従う)。
   - 回転: pivot の画面位置を中心に角度差。Ctrl で 15 度刻み。`RectTransform.rotation` は度、正 = 時計回り (y 下向き)。
   - pivot: 矩形を保って pivot と anchoredPosition を逆算。
4. Undo: 押下で `BeginRecord("Rect Tool")` + `CaptureBefore`、離しで `CaptureAfter` + `EndRecord`。Escape で `CancelRecord` + 押下時の値へ戻す。
5. 駆動される軸 (`uilayout::LayoutDrivenBits`、`UILayoutGroup.h:116-124`) はハンドル無し。全部駆動 / Canvas 要素は点線の枠 + ホバーでツールチップ (Tr)。
6. RectTransform を持たない UIElement は、最初の操作で RectTransform を足す (既定値 = 旧 UIElement 互換の値で、今の見た目と同じ矩形になること) — 足すのも同じ Undo に入れる。

## やらないこと (このサブでは)
- アンカーの三角 (sub-04)。複数選択の同時編集。兄弟の辺へのスナップ。

## 触る場所 (planner の見立て)
- `src/Engine/Engine/UI/UILayout.h/.cpp` (RectToTransform)、`UISelfTest.cpp`
- `src/Editor/Windows/Scene/SceneViewWindow.cpp` (ハンドル、入力の優先順位: ハンドルの上ではクリック選択より Rect Tool が勝つ)
- 必要なら Rect Tool を別ファイル (例 `src/Editor/Windows/Scene/UiRectTool.h/.cpp`) に切り出す — SceneViewWindow.cpp は既に大きい。`gen_project_files.ps1` を再実行。
- `LocalizationTable.inl`

## 受け入れ条件 (このサブ)
spec 5. の 12〜14。
1. RectToTransform の往復 selftest。
2. 一時プローブで、移動・隅・辺・Shift・Alt・回転 (Ctrl)・pivot の合成ドラッグ後の RectTransform の値が期待値と一致 (期待値の計算根拠を SELF_EVAL に)、Undo で戻る、Escape で取り消し。
3. 駆動される要素 (`--ui-demo` の Layout Group の子、Slider の handle) でハンドルが出ず点線の絵。
4. 通常の要素のハンドルの絵 (`--ui-demo --scene-view-ui --select <名前> --screenshot`)。
5. gold0 / `check_rules` / ビルド 0 警告。

## 検証コマンド
- ビルド Debug / Release、`--selftest` (UI 系)、`check_rules`、一時プローブ + `--screenshot`

## 実装メモ (coder が追記)

## フィードバック履歴
