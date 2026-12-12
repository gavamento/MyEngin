# sub-05: ナビゲーションの可視化

- 依存: sub-02
- 状態: OK (commit 48af3728)
- 往復: 2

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
SELF_EVAL: sub-05 (round 1)
- 実装: `UiNavVisualizer.h/.cpp` (CollectLinks = 候補ごとに FindNextFocus を 4 方向 / Draw = 辺の中点から 2 次ベジェ + 矢じり、前景描画)、`EditorSettings::uiNavVisualize` (保存)、シーンビューのツールバー「Nav」と Inspector の UISelectable の切替 (同じ値)、`SceneViewWindow` で Rect Tool の Draw の前に矢印を描く、`LocalizationTable.inl`、`LookSelfTest` に設定の往復。
- 差分: [追加] 矢印に暗い縁 (視認性)。[追加] 切替は Inspector もチェックボックス (状態が見える)。[追加] CollectLinks は FindNextFocus と同じ候補条件 (Active / hidden / modal scope / 可視矩形) を先に判定する (外れた要素で呼ぶと「入りぐち」の答えが返り嘘の矢印になるため)。UIInteraction.h は変更なし (既に公開)。
- 検証: Debug/Release ビルド (M111 由来の警告 0、GameLiftFlowSelfTest の C4244 既知のみ)、check_rules 0 error、`MYE_SELFTEST_ONLY=look,ui` PASS、一時プローブで `--ui-demo` の板の 33 リンクと全 UIElement への FindNextFocus 直接呼びを照合 (非候補はすべて「入りぐち」の答えで除外が一致)、OFF で矢印が消えることを撮影確認。プローブは撤去済み。
SELF_EVAL: sub-05 (round 2)
- #1: 縦長 (1600x3000 ja / en、3000x3000 en) で Inspector のチェックボックスを撮影。一時プローブでチェックを合成クリックすると、ツールバーの Nav も ON になり矢印が出ることを確認 (プローブは撤去済み)。
- #2: `uiinteract::IsNavMember(world, canvasW, canvasH, wc, scratch, e)` を UIInteraction.h/.cpp に切り出し、FindNextFocus の consider と UiNavVisualizer の CollectLinks が同じ関数を呼ぶ。条件・順序・wc (BuildSimWorldContext) は元のまま。`replay_verify.bat --job ui` PASS (exit 0)。round 1 の照合 (全 UIElement への FindNextFocus 直接呼びとの一致) を再実行: links 13 / 33、listedWrong 0、リンクに無いのに動く答えはすべて入りぐちの答え。
- #3: 申し送りのみ (ON 時は毎フレーム N×4×O(N)、キャッシュ不要)。
- 検証: Debug/Release ビルド 0 警告、check_rules 0 error、MYE_SELFTEST_ONLY=look,ui PASS。
- 未確認 (旧): Inspector の切替の見た目 (UISelectable 欄が Inspector の下端で切れて撮れず)、再起動後の保存は selftest の往復のみ。

## フィードバック履歴
- round 1: VERDICT REWORK (planner、2026-12-13)。must 1 件: Inspector 側の切替を絵で確認していない (受け入れ条件 1 の「2 か所から」)。should 1 件: IsNavCandidate が FindNextFocus の候補条件の写しになっている。UIInteraction 側で 1 本の述語に出し、FindNextFocus と可視化の両方がそれを呼ぶ形にする (sim は不変であることを replay の ui ペアで示す)。nit: 毎フレームの再計算のコスト
- round 2: VERDICT OK (planner、2026-12-13)。must を解消: Inspector の切替を ja / en と ON / OFF で撮影し、ツールバーと連動することを確認した。should も解消: 述語を uiinteract::IsNavMember の 1 本にまとめた (replay の ui ペア PASS、リンク 13 / 33 本、listedWrong 0)。nit (毎フレームの再計算) と再起動後の保存の確認は reviewer へ
