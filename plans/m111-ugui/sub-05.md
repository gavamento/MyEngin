# sub-05: ナビゲーションの可視化

- 依存: sub-02
- 状態: 未着手
- 往復: 0

## やること
spec 4.1「A6. ナビゲーションの可視化」。

1. `EditorSettings::uiNavVisualize` (既定 false、保存)。切替は UISelectable の Inspector のボタン (Unity の Visualize) とシーンビューのツールバー (sub-01 の「UI」トグルの隣) の 2 か所、同じ値。
2. ON かつ板を描いているとき: 板の全フォーカス候補 (`IsFocusCandidate`、Active、`ScopeOf().hidden` でない) を entity.index 順に走査し、上下左右それぞれ `uiinteract::FindNextFocus(world, canvasW, canvasH, e, dir)` (板のキャンバス寸法) を呼ぶ。行き先があれば矢印。
3. 矢印: 出発 = 自分の矩形のその向きの辺の中点、終点 = 行き先の反対側の辺の中点、緩い 2 次ベジェ、終点に矢じり。黄。A→B と B→A の組は法線方向に数 px ずらす。画面上の太さ一定 (ImGui の前景描画)。回転した要素は xform を通した辺の中点。
4. 矢印の答えは sim と同じ関数から出す (エディタ側で独自にナビを計算しない)。

## やらないこと (このサブでは)
- 明示ナビ (Explicit) の行き先をシーンビューでドラッグして設定する操作。

## 触る場所 (planner の見立て)
- `src/Editor/Windows/Scene/SceneViewWindow.cpp` (または sub-03 の UI ツールのファイル)
- `src/Editor/Windows/Scene/InspectorWindow.cpp` (UISelectable の描画にボタン)
- `src/Editor/EditorSettings.h/.cpp`、`LocalizationTable.inl`
- `src/Engine/Engine/UI/UIInteraction.h` (`FindNextFocus` / `IsFocusCandidate` が公開されていなければ公開。中身は変えない)

## 受け入れ条件 (このサブ)
spec 5. の 18。
1. `--ui-demo --scene-view-ui` + 一時プローブで ON にした絵 (矢印・矢じり・ずらし)。
2. 一時プローブで (出発, 向き, 行き先) の一覧を出し、同じ World で `FindNextFocus` を直接呼んだ結果と一致。
3. OFF で消え、再起動で設定が残る。
4. gold0 / `check_rules` / ビルド 0 警告。

## 検証コマンド
- ビルド Debug / Release、`check_rules`、一時プローブ + `--screenshot`

## 実装メモ (coder が追記)

## フィードバック履歴
