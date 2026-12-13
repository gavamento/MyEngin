# sub-02: 板の枠・クリック選択・巡回・F・ImGuizmo 抑止

- 依存: sub-01
- 状態: OK (commit b1fa3bfe)
- 往復: 1

## やること
spec 4.1「A1. 枠・クリック選択」。

0. (sub-01 round 2 からの持ち越し、spec 8. 変更履歴) 板用 RT の長辺の上限を 4096 → 8192 に変える (`UIBoard.h` の `BoardRtSize` / `BoardCanvas` の上限定数と board: の selftest)。2069x1080 のキャンバスで 2 倍 (4138x2160) になることを selftest で固定し、拡大した 2D の絵を 1 枚撮る (ぼやけていないこと)。

1. `uiinteract::HitTestAll(World&, canvasW, canvasH, x, y, std::vector<EntityID>& out)` を `UIInteraction.h/.cpp` に足す: `HitTest` と**同じ候補の述語** (Active / `ScopeOf().hidden` / `res.visible` / クリップ / 回転の逆変換) と**同じ順序キー** (sortOrder, order, index) で、当たった全要素を手前から順に返す。述語は HitTest と共有する形に切り出してよいが、**HitTest の結果と sim の挙動は 1 ビットも変えない** (UISelfTest に「格子の全点で HitTestAll[0] == HitTest」)。sim からは呼ばない (エディタ専用)。
2. 選択中の UI ノードの枠を板の上に描く (主選択 = 橙 2 px 相当、他 = 1 px)。`Resolve` の xform があれば 4 隅を変換。既定キャンバス単位へは `CanvasOf(...).scale` (GameView の `GameViewWindow.cpp:305-338` と同じ手順)。線は `lines_` の onTop か ImGui の前景描画 (画面上の太さを一定にするため後者が素直。coder の裁量)。
3. クリック選択 (spec D7/D8): `SceneViewWindow.cpp:3549-3614` のクリック処理に、アイコンのヒットの後・メッシュのピックの前で「レイ × z=0 → 板の中 → HitTestAll」を入れる。メッシュのピックと手前比較 (PickingPass の深度を 1 画素読むか、メッシュのワールド点を得る)。同深度は UI。
4. 巡回: 直前のクリックの画面位置から 4 px 以内なら、候補の中で「今の主選択の次」を選ぶ。
5. Ctrl + クリックの追加・解除は既存の規則に合わせる。
6. F: 主選択が UI ノードなら矩形の 4 隅 (ワールド) から半径を出して `FocusOnSelection` (cpp:2772-2811) の 3D / 2D 両方で収める。
7. 画面 UI ノード (RectTransform / UIElement を持ち、**かつ** `uilayout::IsUiOnlyEntity` が真。round 1 で訂正) が主選択のとき `DrawGizmo` を呼ばない。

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

### SELF_EVAL: sub-02 (round 1)
実装:
  - UIBoard.h:kMaxRtSide — 4096 → 8192 (2069x1080 の 2 倍 = 4138x2160 を通す)。NodeCornersCanvas / NodeCornersWorld を追加 (Resolve + xform + CanvasOf().scale で UI ノードの 4 隅を既定キャンバス単位 / 板のワールドで返す)
  - UIInteraction.h/.cpp:HitTestAll — HitTest の述語を TestElementHit / 順序キーを HitKey + IsFrontOf に切り出し、HitTest と HitTestAll が共有。HitTestAll は当たった全件を手前から降順で返す
  - PickingPass.h/.cpp:Pick — outDepth (任意) を足し、ヒット画素の NDC 深度を返す (D24S8 を staging へ CopyResource して 1 画素読む)
  - SceneViewWindow.cpp:PickUiBoard / DrawUiSelectionFrames / FocusOnSelection / クリック処理 / ギズモ分岐 — 枠・クリック選択・巡回・F・ImGuizmo 抑止
  - UISelfTest.cpp — hitall (格子 x 3 解像度で HitTestAll[0] == HitTest、降順)、NodeCorners (回転ノード)、board RT 8192
技術解説:
  - 技術: 述語の共有 (HitTest / HitTestAll) — 元の HitTest のラムダ本体を TestElementHit (候補の述語 + キー計算) へそのまま移し、最前面の判定 (sortOrder, order, index の辞書式) を IsFrontOf に出した。HitTest は「走査して IsFrontOf で最大を更新」、HitTestAll は「全件を集めて std::sort」。index は一意なのでキーは全順序で、走査順 (アーキタイプ順) に依らず決定的。HitTest の式は元の if 連鎖と同値 (ビット単位で同じ分岐) なので sim は変わらない (replay ui ペア PASS)
  - 技術: 板のクリックは「レイ x z=0 平面」 — MouseRay の (origin, dir) から t = -origin.z / dir.z、交点 P を uiboard::WorldToCanvas でキャンバス座標にして HitTestAll へ。板は常に z=0 の平面なので交差は 1 本の除算。2D 正射影でもレイは (0,0,1) 方向で同じ式が通る
  - 技術: メッシュとの手前比較 = ID パスの深度を 1 画素読む。PickingPass は既に ID を R32_UINT に描き、深度は D24S8 の DSV に積んでいる (RenderTexture は R24G8_TYPELESS)。深度ステンシルは CopySubresourceRegion に box を渡せない (試すとステージングが未書き込みの値を返した = 同じ操作で 0 や 0.909 のゴミが返った) ので、全体を CopyResource して Map、(px,py) の下位 24 bit を /16777215 で [0,1] にする。板側は交点を viewProj で射影した z/w。メッシュ深度 < 板深度 - 1e-6 のときだけメッシュが勝つ (同深度は UI)。却下: メッシュの AABB 入口距離で近似 (板が箱を貫くとき手前/奥を誤る)、PickingPass の ID 面に深度を別 RT で足す (描画 2 回)
  - 技術: 枠は ImGui の前景 (ImDrawList::AddPolyline) — lines_ (深度テストあり) ではなく前景にして、ズームしても画面上の太さが一定 (主 2 px / 他 1 px)。回転は NodeCornersCanvas の xform が 4 隅に効くので回した枠が出る
  - コード: SceneViewWindow.cpp のクリック処理 — (1) PickUiBoard で候補 uiCands と boardDepth、(2) picking_.Pick に &meshDepth を渡す、(3) uiUnderCursor && (hit が無い || !(meshDepth < boardDepth - eps)) なら uiPick = uiCands[0]。直前のクリックから 4 px 以内 (lastPickClick_) で Ctrl 無しなら、主選択が uiCands の何番目かを探して次 (末尾は先頭) を取る。(4) 部位ボリュームの判定の後に chosen = uiPick で上書きし、以降の Toggle / SelectOnly は既存の流れ。抜粋:
      `if (uiUnderCursor && (hit.IsNull() || !(meshDepth < boardDepth - kBoardDepthEpsilon))) { uiPick = uiCands[0]; ... }`
  - コード: FocusOnSelection — 主選択が画面 UI ノードで板が出ていれば、4 隅の重心と外接半径 (4 隅までの最大距離、最低 0.5) を出し、2D は camPos_/orthoSize2d_ = radius*1.2、3D は dist = r / sin(fov/2) + r (既存と同じ式) で視線の後ろへ。外接円なので回転しても収まる
  - コード: ギズモ分岐 — IsScreenUiNode = (UIElement か RectTransform を持つ) && uilayout::IsUiOnlyEntity。真なら DrawGizmo を呼ばない (ImGuizmo は BeginFrame で IsOver を毎フレーム落とすので、呼ばなくても IsOver が残って次のクリックを塞ぐことはない)
  - 前提・落とし穴: (a) HitTestAll の候補は UIElement を持つものだけ (HitTest と同じ。RectTransform だけの Layout Group の器はクリックでは選べない、枠は出る)。(b) HitTestAll の worldCtx 引数: null = sim 用の構築、エディタは板に描いた worldCtx を渡す。null のときは板にワールド追従 UI が出ないので PickUiBoard が IsUiOnlyEntity でないものを候補から外す。(c) PickingPass::Pick の深度読みは全面コピー (クリック時のみ)。(d) 「同じ位置の連続クリック」は直前の左クリックの画面位置が基準で、メッシュを押した後に同じ位置でも lastPickClick_ は更新される
仕様との差分:
  - [逸脱] ImGuizmo 抑止の「UI ノード」の定義 — sub は「IsUiOnlyEntity が真、または RectTransform / UIElement を持つ」(OR) だが、OR だと Transform だけの空オブジェクトも IsUiOnlyEntity が真で ImGuizmo が消える。AND (UI コンポーネントを持つ && IsUiOnlyEntity) にした。副作用: 3D オブジェクトに付いたワールド追従の UIElement は物として動かせるよう ImGuizmo が残る (枠と F は UI ノードとして出る)。却下: OR (空オブジェクトが動かせなくなる)
  - [追加] PickingPass::Pick に任意引数 outDepth (既定 null = 既存の呼び出しは不変) — D8 の手前比較に深度が要るため
  - [追加] UIInteraction::HitTestAll の第 7 引数 worldCtx (既定 null) — 板に描いた射影の文脈で判定するため (sub の関数形は 6 引数)
  - [追加] 板の手前にある部位ボリューム (Parts) は UI が勝つ側に倒した (UI が手前なら部位より UI を選ぶ。部位が板より手前かの深度比較はしていない) — D8 が言及するのはメッシュだけのため
  - [未実装] なし
検証:
  - ビルド Debug / Release (sln) → 0 error。M111 に由来する警告 0 (GameLiftFlowSelfTest の C4244 は既存。MyeWarnAsError=true だとそれで止まるため、付けずに回した)。Runtime.exe の LNK1104 等は出なかった
  - MYE_SELFTEST_ONLY=ui Editor.exe --selftest (Debug、リポジトリ直下) → ui PASS。hitall 2 件 (格子 x 3 解像度で HitTestAll[0] == HitTest・空なら両方 null / 手前から降順・3 件以上の重なり有り)、board の NodeCorners 2 件、2069x1080 → 4138x2160 と「上限超の 2 倍は 1 倍へ」が PASS
  - Editor.exe --selftest (全 fast 層) Debug / Release → 134 suites 中 5 失敗 (part / modalsynth / fractureskin / skinbounds / meshshape)。作業ディレクトリをリポジトリ外 (scratchpad) で回したため。リポジトリ直下で再実行すると part / fractureskin / skinbounds / meshshape は PASS (アセットの相対パス依存)。**modalsynth だけは直下でも FAIL** (音響の modal 合成のスイートで UI / ピックには触れない。ベースラインでの再現は未確認 = 作業ツリーに私の変更が乗っているため。stash 禁止なので比較できていない)
  - tools\replay_verify.bat --job ui → VERIFY PASS: hash-identical (600 ticks、v9)。HitTest の切り出しで sim 不変を確認
  - pwsh tools\check_rules.ps1 → 3 error。すべて plans/m111-ugui/{spec,sub-02,sub-15}.md の CRLF (rule 14-c、planner の文書。コードの error は 0)
  - 一時プローブ (合成クリック。ImGuiRenderer::BeginFrame の後に位置・ボタンを差し込む形。Win32 バックエンドが実マウスの位置で上書きするため、最初は結果が実マウスに引きずられた。差し込みを NewFrame の直前へ移して安定。**プローブは削除済み**、grep "PROBE" で 0 件)。--ui-demo --scene-view-ui --width 1600 --height 900 (キャンバス 2069x1080):
      * 板の同じ位置 (960,440) を 4 回 → Title → TitleBox → Background → Title (巡回、末尾の次は先頭)。5 回目の (960,900) → OverlayLabel (別位置は最前面)。Ctrl + (300,100) → 追加 (count=2)、ExpandLabel
      * 手前の箱 (z=-20、カメラ側): メッシュ深度 0.0294 < 板 0.0499 → ProbeCube (箱の外 (1150,440) は Title)。奥の箱 (z=+20): メッシュ 0.0694 > 板 0.0499 → Title、同じ位置の 2 回目は TitleBox (巡回)。箱が板に刺さる (z=0、手前の面 0.0494) → 箱 (面が板より手前)
  - 絵 (scratchpad、`C:\Users\akita\AppData\Local\Temp\claude\s\851732843554\scratchpad\` 以下): selRot.png = TitleBox を 20 度回した枠 (回した四辺形が板の回転パネルに一致)、selBox.png / cubeFront.png = 橙の枠、zoom2x.png = ToggleGroupA に F (ログ `board rt 4138x2160 canvas 2069x1080` = 2 倍 RT、文字がぼやけていない)、focus2d.png / focus3d.png = F (2D / 3D 斜めで矩形が収まる)、gizmoMesh.png = 箱を選ぶと ImGuizmo が出る / selBox.png = UI を選ぶと出ない
  - 未確認: 複数選択の他ノードの 1 px 枠の絵 (主選択の 2 px の枠は確認)。Play 中のクリック選択。ワールド追従 UI (worldCtx あり) の板上のクリック
自己採点 (1-5):
  仕様適合: 4 — 受け入れ条件 0〜4 を満たす。ImGuizmo の対象定義は OR → AND に変えた (差分に記載)
  正しさ: 4 — 合成クリックで巡回・手前比較・Ctrl を実測。ワールド追従 UI と Play 中は未確認
  コード品質: 4 — 述語の共有は HitTest の式を保って移しただけ (replay ui PASS)。PickingPass の深度読みは全面コピー (クリック時のみ)
  テスト: 4 — hitall / NodeCorners / board RT 8192 の selftest と合成クリック。ただしプローブはコミットしないので、クリックの経路そのものの自動テストは無い
不安・質問:
  - ImGuizmo の抑止の定義 (OR → AND) を planner が許すか。OR だと空オブジェクトの W/E/R が消える
  - modalsynth の FAIL が既存か (ベースラインで再現できていない)。司会が master で回せるなら確認してほしい
触ったファイル:
  - src/Engine/Engine/UI/UIBoard.h / UIInteraction.h / UIInteraction.cpp / UISelfTest.cpp
  - src/Engine/Renderer/Passes/PickingPass.h / PickingPass.cpp
  - src/Editor/Windows/Scene/SceneViewWindow.h / SceneViewWindow.cpp
申し送り:
  - sub-03 (Rect Tool): 板上の操作は uiboard::NodeCornersCanvas / NodeCornersWorld で矩形の 4 隅を取れる (xform と CanvasOf().scale 込み)。クリックの巡回は SceneViewWindow の lastPickClick_ を共有する (ハンドルのクリックが先に奪うなら、その判定を `iconClicked` と同じ並び = メッシュのピックの前に置く)
  - UI ノードで ImGuizmo は出ないので、sub-03 は Q3 の裁定どおり「UI 選択中は Rect Tool」にそのまま入れてよい (DrawGizmo の呼び出し分岐の先頭、`IsScreenUiNode` の枝)
  - 一時プローブの注意: Win32 バックエンドは実マウスの位置を毎フレーム差し込む。合成クリックは ImGui::NewFrame の直前 (ImGuiRenderer::BeginFrame) で上書きしないと結果が実マウスに引きずられる
  - plans/m111-ugui/ の CRLF 3 ファイルが rule 14-c の error (spec.md / sub-02.md / sub-15.md、コミット前に LF へ直すか司会が判断)

## フィードバック履歴
- round 1: VERDICT OK (planner、2026-12-13)。受け入れ条件 0、9〜11 を selftest・合成クリック・画像で確認した。ImGuizmo を抑止する条件を OR から AND に変えた点は仕様の誤りとして受け入れ、spec を訂正した。nit 2 件 (部位ボリュームとの深度比較なし、Play 中とワールド追従 UI のクリックは未確認) は reviewer の確認へ回す
