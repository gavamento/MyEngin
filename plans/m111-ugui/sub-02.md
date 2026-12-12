# sub-02: 板の枠・クリック選択・巡回・F・ImGuizmo 抑止

- 依存: sub-01
- 状態: 未着手
- 往復: 0

## やること
spec 4.1「A1. 枠・クリック選択」。

0. (sub-01 round 2 からの持ち越し、spec 8. 変更履歴) 板用 RT の長辺の上限を 4096 → 8192 に変える (`UIBoard.h` の `BoardRtSize` / `BoardCanvas` の上限定数と board: の selftest)。2069x1080 のキャンバスで 2 倍 (4138x2160) になることを selftest で固定し、拡大した 2D の絵を 1 枚撮る (ぼやけていないこと)。

1. `uiinteract::HitTestAll(World&, canvasW, canvasH, x, y, std::vector<EntityID>& out)` を `UIInteraction.h/.cpp` に足す: `HitTest` と**同じ候補の述語** (Active / `ScopeOf().hidden` / `res.visible` / クリップ / 回転の逆変換) と**同じ順序キー** (sortOrder, order, index) で、当たった全要素を手前から順に返す。述語は HitTest と共有する形に切り出してよいが、**HitTest の結果と sim の挙動は 1 ビットも変えない** (UISelfTest に「格子の全点で HitTestAll[0] == HitTest」)。sim からは呼ばない (エディタ専用)。
2. 選択中の UI ノードの枠を板の上に描く (主選択 = 橙 2 px 相当、他 = 1 px)。`Resolve` の xform があれば 4 隅を変換。既定キャンバス単位へは `CanvasOf(...).scale` (GameView の `GameViewWindow.cpp:305-338` と同じ手順)。線は `lines_` の onTop か ImGui の前景描画 (画面上の太さを一定にするため後者が素直。coder の裁量)。
3. クリック選択 (spec D7/D8): `SceneViewWindow.cpp:3549-3614` のクリック処理に、アイコンのヒットの後・メッシュのピックの前で「レイ × z=0 → 板の中 → HitTestAll」を入れる。メッシュのピックと手前比較 (PickingPass の深度を 1 画素読むか、メッシュのワールド点を得る)。同深度は UI。
4. 巡回: 直前のクリックの画面位置から 4 px 以内なら、候補の中で「今の主選択の次」を選ぶ。
5. Ctrl + クリックの追加・解除は既存の規則に合わせる。
6. F: 主選択が UI ノードなら矩形の 4 隅 (ワールド) から半径を出して `FocusOnSelection` (cpp:2772-2811) の 3D / 2D 両方で収める。
7. UI ノード (`uilayout::IsUiOnlyEntity` が真、または RectTransform / UIElement を持つ) が主選択のとき `DrawGizmo` を呼ばない。

## やらないこと (このサブでは)
- ハンドル (sub-03)。GameView でのクリック選択 (GameView のクリックはゲームへ渡す。今のまま)。

## 触る場所 (planner の見立て)
- `src/Engine/Engine/UI/UIInteraction.h/.cpp` (HitTestAll)、`UISelfTest.cpp`
- `src/Editor/Windows/Scene/SceneViewWindow.cpp` (クリック、F、ギズモの分岐 cpp:3454-3464)
- `src/Engine/Renderer/Passes/PickingPass.*` (深度を返すなら)
- `LocalizationTable.inl` (文言があれば)

## 受け入れ条件 (このサブ)
spec 5. の 9〜11。
0. 上の 0. の selftest と拡大の絵。
1. HitTestAll[0] == HitTest (格子 × 3 解像度 × `--ui-demo` のシーン) の selftest。
2. 一時プローブ (合成クリック) で: 板の上のボタンを押すと選ばれる / 同じ位置の 2 回目で奥 (親のパネル等) / 板の手前の箱を押すと箱。結果をログに出して SELF_EVAL に。
3. `--ui-demo --scene-view-ui --select <名前> --screenshot` で枠が写る (回転した要素があればそれも)。
4. F の後の絵。UI 選択中に ImGuizmo が出ない絵。
5. gold0 / `check_rules` / ビルド 0 警告 / `replay_verify` は不要 (sim 不変。HitTest を触った場合は `ui` ペアだけ回す)。

## 検証コマンド
- ビルド Debug / Release (`/p:MyeWarnAsError=true`)
- `MYE_SELFTEST_ONLY=<UI 系>` `Editor.exe --selftest`
- `pwsh tools\check_rules.ps1`
- 一時プローブ + `--screenshot` (プローブはコミットに含めない)
- HitTest の周辺を切り出して変えた場合: `tools\replay_verify.bat` (`MYE_REPLAY_JOBS=3`)

## 実装メモ (coder が追記)

## フィードバック履歴
