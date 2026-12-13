# sub-04: アンカーの可視化とドラッグ + プリセットの Shift/Alt + Set Native Size

- 依存: sub-03
- 状態: OK (commit c88ecc2e)
- 往復: 2

## やること
spec 4.1「A3. アンカー」「A4. アンカープリセット」「A5. Set Native Size」。

0. (sub-03 round 1 からの持ち越し。spec 8. 変更履歴を参照)
   (a) Rect Tool の Ctrl 移動の刻みを 1 キャンバス単位に固定する (`snapTranslate` は使わない)。
   (b) Alt + 押下がハンドル (角・辺・回転の帯・pivot) の上なら、Alt オービットより Rect Tool を優先する。ハンドルの外は今どおりオービット。2D・3D の両方で確かめる。
   (c) ハンドルの無い要素の点線を、画面 px で固定の周期 (例 5 px 描いて 4 px 空ける) にする。`--ui-demo` の Slider の Handle に寄った絵で、点線と分かること。

1. アンカーの三角: 主選択の UI ノード (親の基準矩形がある・Canvas でない) について、親矩形 (既定キャンバス単位に直して板の上) の anchorMin / anchorMax の 4 点に三角 (白塗り・暗い縁、外向き)。
2. 三角のドラッグ: その三角が担うアンカー成分を動かし、矩形を保つよう RectToTransform。Shift で、矩形の対応する辺がアンカーと同じ距離だけ動く (余白を保つ)。三角は 1 点に集まっていても個別に掴め、掴んだ三角の成分だけが動いてアンカーが割れる。集まった点の中心 (三角の外、4 px 以内) を掴むと全体を動かす (round 1 で訂正、spec 4.1 A3)。スナップ (親の 0 / 0.5 / 1、兄弟のアンカー値、自分の矩形の辺) は画面上 6 px、Ctrl で無効。ドラッグ中は三角の近くに「x 0.25 / y 0.50」(小数 2 桁)。Undo は Rect Tool と同型。駆動される要素は描くがドラッグ不可。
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
6. (round 1 で追加) GameView が 16:9 でない (例: Free で 2069x1080 の板) とき、伸縮要素 (Title) にプリセット (修飾なし) を当てると、**板と GameView の上の矩形**が変わらない。一時プローブで、プリセットを当てる前後の板キャンバスでの Resolve を 1e-3 以内で比べる。
7. (round 1 で追加) 一致アンカー (TitleBox) の右下の三角を引くと、anchorMax だけが動いてアンカーが割れ、矩形は変わらない。集まった点の中心を引くと、4 値がまとめて動く。一時プローブで値を確かめ、割れた三角の絵を撮る。
0. 上の 0. (a)〜(c): (a) と (b) は合成入力の一時プローブで値を確かめる (Ctrl 移動の anchoredPosition が整数になること / Alt + 辺の押下で対称リサイズになること)。(c) は絵で確かめる。
1. プリセット 16 種 × (修飾なし / Shift / Alt / 両方) × 既存の要素 3 種 (一致アンカー / 伸縮 / 回転) で: 修飾なしは解決済み矩形が 1e-3 以内で不変、Shift は pivot がプリセットの点、Alt は位置がプリセット (固定軸 anchoredPosition 0、伸縮軸 余白 0) — selftest。
2. アンカーのドラッグの一時プローブ (矩形不変 / Shift で角が動く / スナップ)。
3. Set Native Size の selftest (256x128 → sizeDelta 256x128、伸縮 → 一致)。テクスチャ無しで無効の絵。
4. アンカーの三角とドラッグ中の値表示の絵。プリセットの説明行の絵 (ja / en)。
5. gold0 / `check_rules` / ビルド 0 警告。

## 検証コマンド
- ビルド Debug / Release、`--selftest` (UI 系)、`check_rules`、一時プローブ + `--screenshot`、`--ui-demo --select <名前> --height 3000 --screenshot` (Inspector の縦長撮影、M75f の手順)

## 実装メモ (coder が追記)

SELF_EVAL: sub-04 (round 1)
実装:
  - src/Engine/Engine/UI/UILayout.h/.cpp: `ApplyAnchorPreset` (純関数。修飾なし = 矩形保持、setPivot、setPosition) と `ApplyNativeSize` を追加。
  - src/Engine/Engine/UI/UIRectEdit.h: `Handle` にアンカー 4 値 (AnchorTL/TR/BR/BL) と `IsAnchorHandle`、`AnchorSnap` / `AnchorDrag` / `AnchorPosition` / `DragAnchor` (アンカーのドラッグの逆算 + スナップ + Shift) を追加。
  - src/Editor/Windows/Scene/UiRectTool.h/.cpp: アンカーの三角 (幾何・当たり・描画・値表示・スナップ候補 `BuildAnchorSnap`)、0.(a) Ctrl 移動の刻みを 1 キャンバス単位、0.(b) Alt + ハンドル押下を Rect Tool が掴む、0.(c) 点線を画面 px 固定の周期 (5 描く / 4 空ける、周をまたいで連続) に。
  - src/Editor/Windows/Scene/SceneViewWindow.h/.cpp: `rectToolHoldsMouse_` を足し、Rect Tool が掴んでいる間は Alt オービットを止める (3D)。
  - src/Editor/Windows/Scene/InspectorWindow.cpp: 4x4 ピッカーを `ApplyAnchorPresetToSelection` (全員の矩形を書き込み前に取り、Undo 1 件) に。説明行 (押しているキーを橙で強調)。UIElement kind 0 に `DrawNativeSizeButton` (無効理由ツールチップ、Undo 1 件、RectTransform 無しは追加)。
  - src/Engine/Core/Localization/LocalizationTable.inl: Insp_PresetHintShift/Alt、Insp_NativeSize*(4 件) を ja/en で追加。
  - src/Engine/Engine/UI/UIRectEditSelfTest.cpp: プリセット (16 種 x 修飾 4 x 要素 3 = 192 通り)、アンカーのドラッグ、Native Size の selftest を追加。
  - docs/dogfooding.md: 項目 21 (アンカープリセットが矩形を保つ挙動変更)。

技術解説:
  - 技術: アンカー編集は「矩形を固定して、アンカー・pivot・基準矩形から anchoredPosition / sizeDelta を逆算する」方式 (RectToTransform = RectFromTransform の逆。sub-03 で確立)。
    プリセットもアンカーのドラッグも同じ核を通る。どちらも入力は「解決済みの未回転矩形 (要素のキャンバス単位) + 親の基準矩形」で、回転・スケールは触らない
    (rotation は pivot 点まわりの線形部で、矩形フレームには現れないため)。
  - 技術: アンカーのドラッグ = 親フレームでの 1 次元量子化。マウス → 親フレーム (sub-03 の MouseToParentFrame) → `(mouse + grab - parent.xy) / parent.wh` を 0..1 に clamp → 軸ごとに
    スナップ候補 (親の 0 / 0.5 / 1、兄弟のアンカー値、自分の矩形の辺の比) の最寄りへ、画面 6 px を親矩形の画面上の幅・高さで割った比の範囲内で吸着。Ctrl は候補を渡さない (= nullptr)。
    軸ごとに「min == max (一致) なら min / max をまとめて動かす、そうでなければ掴んだ三角が担う側だけ」。これで「4 点が 1 点に集まっていればまとめて動かす」が軸単位に一般化され、片軸だけ一致している場合も自然に動く。
  - 技術: Shift = 矩形の対応する辺を、アンカーが動いた距離 (比 x 親の幅 / 高さ) だけ一緒に動かす (アンカーとの余白を保つ)。左辺は min.x、右辺は max.x、上辺は min.y、下辺は max.y に対応。
    一致軸では両辺が同じだけ動く = 矩形が平行移動する。
  - コード: `uirectedit::DragAnchor(start, handle, mouse, shift, snap)` — start (押下時の DragStart、毎回ここから計算し直すので累積誤差なし) と mouse から `AnchorDrag { rt, shown }` を返す。
    要の流れ: `fx = clamp((mouse.x + grab.x - P.x) / P.w, 0, 1)` → スナップ → `solveAxis` (一致なら両方 f、max 側を掴むなら max = max(f, curMin)、min 側なら min = min(f, curMax)) →
    `rect = s.rect` (Shift なら辺を移動) → `RectToTransform(rect, P, newMin, newMax, pivot, distScale)` → anchoredPosition / sizeDelta (差が 1e-3 未満なら元の値を保つ `Keep`)。
  - コード: `UiRectTool::Update` は毎フレーム `Geometry` に三角 4 つ (先端 = アンカー点の画面位置、外向き = 親フレームの x / y 軸を画面へ写した単位ベクトル) を持つ。親の回転・3D の遠近でも向きが合う。
    三角の 3 頂点は `apex, apex + L(ox + k*oy), apex + L(oy + k*ox)`。当たりは三角の内側か先端 5 px。優先順位は pivot > アンカーの三角 > 角・辺 > 回転の帯 > 移動
    (描画順 = アンカーがハンドルの上、と一致 = 見えている方が掴める)。
  - コード: 押下 → `PrepareStart` が `grab = AnchorPosition - mouse` を固定、`BuildAnchorSnap` が候補を固定 (ForEachArchetype で RectTransform の同親の兄弟を走査)。ドラッグ中は `applyDrag` が `DragAnchor` → `WriteRect`。
    Undo / Escape は Rect Tool と同じ BeginRecord / CaptureAfter / CancelRecord。
  - コード: `ApplyAnchorPreset(rt, col, row, setPivot, setPosition, rect, parentRect, scale)` — 新アンカー・新 pivot (setPivot ならプリセットの点、伸縮軸 0.5) で `RectToTransform` →
    setPosition なら固定軸は anchoredPosition 0 (大きさ = 解決済みのまま)、伸縮軸は sizeDelta 0・anchoredPosition 0。修飾なし・Shift は矩形が 1e-3 以内で不変。
    Inspector 側の `ApplyAnchorPresetToSelection` は **書き込みの前に全選択の矩形を求める** (親子を同時に選んだとき、先に書いた親が子の解決結果を変えないため) → `undo.Record` 1 件。
    Canvas を持つ要素・ワールド追従の根は基準矩形が無いので従来どおりアンカーだけ書く。
  - コード: 0.(b) `SceneViewWindow` は `rectTool_.Update` の戻り値 / `Dragging()` を `rectToolHoldsMouse_` に写し、`HandleCamera` の Alt オービット条件に `!rectToolHoldsMouse_` を足す。
    Update 側は「Alt && hit == Move」のときだけ押下を拒否 (従来は Alt なら全拒否)。2D はもともとオービットが無いので Update の条件だけで通る。
  - コード: 0.(c) `DrawDashedQuad` は 5 px 描く / 4 px 空ける周期を周に沿って連続させる (辺ごとに頭から数え直さない)。1.5 px 線。8x15 px の Slider Handle で白縁との交互が読める。
  - コード: Set Native Size = `NativeSizeBlocker` が理由 (kind != 0 / テクスチャ無し / `IsPending` / 駆動 (`LayoutDrivenBits != 0`)) を返し、全員が不可なら `BeginDisabled` + ホバーのツールチップに主選択側の理由。
    押下は可能な要素だけ `undo.Record(..., StructuralChanges::Apply)` — RectTransform が無ければ AddComponent → ApplyStructuralChanges → `ApplyNativeSize`。
  - 選ばなかった案: (1) アンカーの駆動を Shift なしで `anchoredPosition` ごと保持 (= 矩形が動く) → Unity と逆でユーザーが矩形を見失う。(2) 親フレームではなく画面 px でスナップ候補を比較 → 回転した親・3D で比較軸が曲がる。
    (3) `DragApply` に anchor を入れる → スナップ候補の引数が他のハンドルに不要。専用 `DragAnchor` に分けた。(4) 兄弟走査を HierarchyComponent の linked list で → ルートの兄弟は親が無く辿れない。archetype 走査 + 親一致にした (押下時 1 回)。
  - 前提・落とし穴: (a) `moveSnap` は 1 キャンバス単位固定 (settings.snapTranslate は m 単位でワールド用)。(b) ImGui の入力は Alt オービットと Rect Tool が同じフレームの入力を見るので、
    Update の戻り値を HandleCamera へ渡す順序 (Update → HandleCamera) に依存する。(c) アンカーの座標は親フレーム (親の回転を戻した座標)。親が回転しても `RectPointToScreen(g.parent)` が xform を通す。
    (d) 一致軸の Shift は矩形が平行移動 (anchoredPosition は不変)。(e) 兄弟のスナップ候補は押下時に固定 (ドラッグ中に兄弟が動いても候補は変わらない)。
    (f) Inspector のプリセットが使う基準寸法は `DefaultCanvasDesc()` の reference (RectTransform の解決済み矩形表示と同じ)。シーンビューの板 (GameView 縦横比) と縦横比が違う伸縮要素では、板で見える矩形とは別の基準で逆算される。

仕様との差分:
  - [追加] Shift の意味 = 「矩形の対応する辺がアンカーと同じ距離だけ動く (アンカーとの余白を保つ)」と解釈した。sub の括弧書き「その角の位置をアンカー点に合わせて動かす」は「角をアンカー点へ寄せる (余白 0)」とも読めるが、Unity (UI Basic Layout) の記述と、アンカーを動かす → 見た目の位置が追従する用途に合わせた。余白 0 へ寄せる解釈なら DragAnchor の rect を (アンカー点, 反対側の辺) にする 1 箇所の変更。
  - [追加] アンカーの三角を「ドラッグ可能」とするのは `!locked && !sizeDriven[0] && !sizeDriven[1]`。ContentSizeFitter が片軸の大きさだけ決める要素もドラッグ不可 (描くだけ、薄く)。sub は「駆動される要素は描くがドラッグ不可」とだけ書いており、軸ごとの上書きを含めるかは未指定だった。
  - [追加] 優先順位: アンカーの三角を角・辺のハンドルより優先 (描画で上に出るため)。pivot はアンカーより優先。
  - [追加] アンカーを 0..1 に clamp、min は max を越えない (max は min を下回らない)。Unity は範囲外を許すが、sub の「(0..1)」に従った。
  - [追加] 点線を辺ごとでなく周に沿って連続する周期にした (sub 0.(c) は「画面 px で固定の周期」)。
  - [追加] ドラッグ中の値表示 "x 0.25 / y 0.50" は Tr を通さない (数字と x / y のみ。仕様に無い説明文を足さない)。
  - [追加] Native Size の無効ツールチップ・説明行用に Tr を 6 件 (Insp_PresetHintShift / Alt、Insp_NativeSize / NoTexture / Pending / Driven)。
  - [追加] docs/dogfooding.md に項目 21 (sub-15 でも触る予定の文書だが、運用注意に従い先に書いた)。

検証:
  - msbuild MyEngine.sln Debug|x64 / Release|x64 → どちらも exit 0、警告 0 (Debug は主要 6 ファイルを touch して再コンパイルし確認。/p:MyeWarnAsError=true は未使用 = 既知の GameLiftFlowSelfTest C4244 が落とすため)。LNK1104 / nethost の失敗は出なかった (再試行不要)。
  - `Editor.exe --selftest` Debug (fast, リポジトリ直下) → 134 suites, 1 failed = modalsynth (既知・無関係)。ui は PASS (UI rect edit self test: ALL PASS、プリセット 4 項目・アンカー 8 項目・Native Size 3 項目を含む)。Release の `MYE_SELFTEST_ONLY=ui` → ALL PASS。
  - `tools\check_rules.ps1` → 0 error / 72 warning (すべて既存。sub-03 と同数)。
  - 一時プローブ (ImGuiRenderer::BeginFrame でマウス・修飾キー注入 + UiRectTool / Inspector に一時ログ。検証後に全て撤去、ImGuiRenderer.cpp は元ファイルと一致):
    - 0.(a) Ctrl 移動: INNER ドラッグ (50,30)px + Ctrl → ap = (128.0, -23.0) (整数)、Ctrl なし → ap = (128.2438, -23.0537)。(37,21)px + Ctrl → (95.0, -46.0)。
    - 0.(b) 2D: Alt + 右下角 (40,20)px → ap = (0,-100) 不変・sd = (1405.19, 322.60)、矩形は pivot 中心で左右対称に +2x (Alt なしは sd = (1302.6, 271.3)・左上固定)。Alt + 右辺 → sd.x = 1507.79 (対称)。
      3D (`ShowUiBoardView` を一時的に 3D にして): Alt + 角 / 辺 → 同じ対称リサイズ、ビュー行列 view00/view20 が 1.0000/0.0000 のまま (オービットしない)。Alt + 矩形の中 → view00 = 0.9659 に変化・矩形不変 (オービット)。Alt + 何も無い所 → view00 = 0.8387 (オービット続行)。
    - アンカー (TitleBox = 一致アンカー): 三角 BR を (100,50)px → amin = amax = (0.6240, 0.6187)、矩形 (434.5, 330, 1200, 220) 不変。Shift で TL → 矩形 (690.99, 458.24, 1200, 220) へ平行移動 (ap・sd 不変)。小ドラッグ (3,2)px → x は 0.5 へ、y は自分の矩形の下辺 (0.5093) へ吸着、Ctrl 付き → (0.5037, 0.5047) 吸着なし。
    - アンカー (Title = 親いっぱいの伸縮): TL を (40,30)px → amin = (0.0855, 0.3498)、矩形不変 (ap = (-51.30, -38.47) / sd = (102.60, 76.95))。Shift → 矩形 (537.10, 406.95, 1097.41, 143.05)、ap = sd = 0 (余白保持)。BR を (-1000,-1000) → min 側まで clamp (0,0) で矩形不変。BR を (-4,-3)px → (1,1) に吸着。
    - プリセット (Title、実際のクリック注入): 左上 (0,0) 修飾なし → amin = amax = (0,0)・pivot 0.5・ap (600,110)・sd (1200,220) = 矩形不変。+Shift → pivot (0,0)・ap 0。+Alt → ap 0・pivot 0.5 のまま。右下 + Shift + Alt → anchor (1,1)・pivot (1,1)・ap 0。伸縮 (3,3) は選択済みなので何もしない (canUndo 0)。中央 + Alt → ap 0・sd (1200,220)。全て canUndo = 1 (Undo 1 件)。
    - Native Size (TitleBox に一時的に assets/2d/bg_far.png 256x192 を付与、実際のクリック注入): sd = (256, 192)、anchorMin = anchorMax、ap 不変、canUndo = 1。
  - スクリーンショット (`--ui-demo --scene-view-ui --select <名前> --width 1600 --height 900/3000 --screenshot`、Editor.exe を scratchpad\run から起動) を実際に見た:
    - アンカーの三角: TitleBox (一致) は 4 つの三角が 1 点で星形、Title (伸縮) は親の 4 隅に外向きの白三角。3D でも遠近で向きが追従。ドラッグ中は掴んだ三角が橙、近くに「x 0.09 / y 0.35」の暗い札。
    - Slider の Handle (8x15 px、駆動): 白縁との交互で点線と読める (12 倍拡大で確認)。駆動される要素の三角は薄い。
    - Inspector (縦長): 4x4 ピッカーの下に「Shift: Also set pivot / Alt: Also set position」(ja は「Shift: ピボットも設定 / Alt: 位置も設定」)、押しているキーの側だけ橙。Set Native Size ボタンはテクスチャ無しで無効表示。
  - 未検証: 人の手でのマウス操作の感触、ドラッグ中の無効ボタンのツールチップの絵 (ホバーが要る)、Native Size のツールチップ文言の絵、複数選択でのプリセット (コードは全員分を取る構造だが合成入力では 1 件だけ確認)、`IsPending` のボタン無効の絵 (同期ロードの検証用テクスチャでは pending にならなかった)、replay_verify (sim に触れていないので未実行)。

自己採点 (1-5):
  仕様適合: 4 — 受け入れ条件 0.(a)〜(c) と 1〜5 を満たした (Shift の解釈と 2 点の運用判断は差分欄)。ドラッグ中表示とプリセット説明行は絵で確認。
  正しさ: 4 — プリセット 192 通りの selftest と、実クリック / 実ドラッグ注入での値 (矩形不変・Shift・スナップ・Ctrl・Alt・3D でオービットしない) がすべて予測と一致した。複数選択と IsPending は未確認。
  コード品質: 4 — 計算核は ImGui 非依存の純関数で selftest 済み。UiRectTool.cpp は約 700 行に増え、当たり判定・描画・幾何が同居 (planner の nit の通り。分けるなら幾何 / 当たりを別ファイルに)。
  テスト: 4 — 純関数は網羅 (プリセット 192、アンカー 8、Native Size 3)。ImGui 入力経路は使い捨てプローブでの確認のみで、回帰テストには残っていない。

不安・質問:
  - Q1: Shift の解釈 (差分欄 1 つ目)。「矩形の辺がアンカーと同じ距離だけ動く」で良いか。「その角をアンカー点へ寄せる」なら 1 箇所の変更。
  - Q2: 一致軸のアンカーを Shift なしでドラッグしても、アンカーを広げる (min と max を離す) 手段がシーンビューには無い (Inspector のプリセット / 数値欄のみ)。Unity も同様と理解しているが、要望が出る可能性。
  - Q3: アンカーの三角はピボット / 角のハンドルより優先で当たりを取る。centered な要素でアンカーが矩形の辺の中点と重なるとき (TitleBox)、辺ハンドルの上半分が三角に覆われる。見えている方が掴める挙動にした。
  - 作業中に誤ってリポジトリ直下から `Editor.exe --screenshot` を 1 度起動し、gitignore 済みの `C:\HAL\MyEngin\imgui.ini` を上書きした (窓配置が撮影用レイアウトになった)。コミット対象ではないが、ユーザーのエディタ配置が変わっている可能性がある。以降は scratchpad\run から起動した。

触ったファイル:
  - src/Engine/Engine/UI/UILayout.h
  - src/Engine/Engine/UI/UILayout.cpp
  - src/Engine/Engine/UI/UIRectEdit.h
  - src/Engine/Engine/UI/UIRectEditSelfTest.cpp
  - src/Editor/Windows/Scene/UiRectTool.h
  - src/Editor/Windows/Scene/UiRectTool.cpp
  - src/Editor/Windows/Scene/SceneViewWindow.h
  - src/Editor/Windows/Scene/SceneViewWindow.cpp
  - src/Editor/Windows/Scene/InspectorWindow.cpp
  - src/Engine/Core/Localization/LocalizationTable.inl
  - docs/dogfooding.md

申し送り:
  - UiRectTool.cpp が約 700 行。次にハンドルを足すなら、幾何 (Geometry の計算) と当たり判定を別ファイルへ分けるのが妥当。
  - アンカーの三角を持つ要素の Handle (Slider の Handle) などは薄く描くだけ。sub-05 (ナビゲーションの可視化) は選択枠・三角と同じ ImGui 前景に描くので、描画順は Rect Tool の Draw の後にしないこと (ハンドルが埋まる)。
  - プローブの再利用: `ImGuiRenderer::BeginFrame` で `io.AddMousePosEvent / AddMouseButtonEvent / AddKeyEvent(ImGuiMod_*)` を Win32 NewFrame の後に呼ぶ。UiRectTool の Update 内にフレーム状態機械を置き、目標位置は `Geometry` から取ると座標のハードコードが要らない。Ctrl 移動のように「押下の後で修飾キーを足す」操作は押下フレームより後に立てる (Ctrl + 押下は選択トグルになる)。screenshot は Frames がおよそ 60 未満だと撮れない。

SELF_EVAL: sub-04 (round 2)
実装:
  - #1 (must、プリセットのキャンバス): `ApplyAnchorPresetToSelection` (InspectorWindow.cpp) が、保つ矩形を基準解像度ではなく作者が見ているキャンバスで解くようにした。`InspectorWindow::SetAuthoringCanvas(w, h)` を追加し、EditorApp が板と同じ `uiboard::BoardCanvas(gameW, gameH)` (SceneView へ渡す値と同じ GameView の最後の RT 寸法) を毎フレーム渡す。0 以下 (GameView 未描画) は基準解像度。Resolve / ResolveParentFrame の screen 引数だけを差し替えた。Inspector の「解決済み矩形」の読み取り表示は DefaultCanvasDesc のまま (指示どおり)。
  - #2 (must、三角を個別に掴む): `uirectedit::Handle` に `AnchorAll` を追加。`DragAnchor` は、三角ハンドルなら 1 点に集まっていても掴んだ成分だけ (BR なら anchorMax.x / y) を動かす (旧 `curMin == curMax` → 両方動かす規則を削除。min を越えて引くと max は min で止まる = 割れずに集まったまま)。`AnchorAll` のときだけ min / max の 4 値をまとめて動かす。当たり判定 `HitAnchor` は、4 先端が 1 px 以内なら「集まっている」とみなし、三角の内側 (先端 5 px の余裕は割れているときだけ) を個別に、三角の外で中心から 4 px 以内を `AnchorAll` にする。`AnchorAll` ホバー中は 4 つの三角を橙で強調。
  - #3 (should、分割): `UiRectToolGeometry.h/.cpp` を新設し、`UiRectView` / `UiRectGeometry` (旧 `UiRectTool::View` / `Geometry`、UiRectTool 内では using で別名)、投影・マウス逆変換・点線・三角の形・`HitAnchor` を `uirecttool` 名前空間へ移した。UiRectTool.cpp は 742 → 529 行。`tools\gen_project_files.ps1` を実行 (build/Editor.vcxproj と .filters が更新)。
  - 既存の OK 項目 (0.(a)〜(c)、プリセット純関数、アンカードラッグの矩形保持 / Shift / スナップ / Ctrl / クランプ、Native Size、説明行、dogfooding 21、Tr 6 件) は round 1 のまま。
仕様との差分:
  - [追加] `Handle::AnchorAll` を `uirectedit::Handle` の末尾 (AnchorBL の次) へ足し、`IsAnchorHandle` の範囲に含めた。spec の「中央を掴むと全体を動かす」の表現手段。
  - [追加] 「集まっている」の判定は先端の距離 1 px 以内 (画面 px)。拡大率が極端なとき、値は同じでも 1 px を超えて離れる / 近づく可能性は理論上ある (値の一致ではなく画面上の見た目で決める)。
  - 先端ちょうど (中心 0 px) は三角の内側判定が先に当たり、その中の最寄り (重心が近い) の三角になる。AnchorAll は三角の外の 4 px 以内 (上下左右の隙間) で効く。
検証:
  - Debug / Release ビルド: 0 警告 (M111 の変更ファイルを touch してから確認)。
  - `Editor.exe --selftest` Debug の ui スイート: ALL PASS。追加分: 集まったアンカーの三角引き = 分割 + 矩形保持 / 反対側へ引くと集まったまま / 中心 (AnchorAll) = 4 値が動いて矩形保持 / 中心 + Shift = anchoredPosition 保持で矩形が動く / プリセットを板キャンバス 2069x1080 で解くと 3 要素 × 16 プリセットで板上の Resolve の誤差 0 (許容 1e-3)。
  - 一時プローブ (MYE_PROBE_HIT、撤去済み) で TitleBox の `HitAnchor` を実測: 中心 ±3 px (左 / 上) = AnchorAll、右 6 px = None、BR 側 (+6, +6) = BR、TL 側 (-6, -6) = TL、斜め (+2.5, -2.5) = TR。分割後の絵 (anchorMax を直接動かした状態) で 4 つの三角が矩形の四隅へ散るのを確認。
  - `Editor.exe --selftest` Debug (fast 全体): 134 スイート中 1 失敗 = modalsynth (既知・無関係)。`MYE_SELFTEST_ONLY=ui` の Release: ALL PASS。`tools\check_rules.ps1`: 0 error / 72 warning (既存)。
  - 未実施: 割れた三角・中心を実マウスで掴む合成入力プローブ (HitAnchor の値と DragAnchor の selftest で代替。入力から値までの結線は UiRectTool の既存の分岐 `IsAnchorHandle` → `DragAnchor` を通り round 1 の実入力プローブで確認済みの経路と同じ)。複数選択プリセット・IsPending 無効表示・無効ボタンの絵は nit として reviewer の手動確認へ。
自己採点:
  - 機能性 4 / 正しさ 4 / コード品質 4 / 検証 3。根拠: 追加ケースと selftest・ビルド・check_rules は通ったが、中心・個別掴みの実マウス合成入力は未実施 (値の層だけ確認)。
技術解説:
  - プリセットのキャンバス: Inspector はこれまで `Resolve(world, id, referenceW, referenceH)` で「いま見えている矩形」を作って `ApplyAnchorPreset` へ渡していた。板 (SceneView) と GameView は `BoardCanvas(gameW, gameH)` = `CanvasSize` (Expand) で縦横比に合わせたキャンバスを使うので、1600x900 の窓では 2069x1080。伸縮要素の矩形はキャンバス幅で変わるため、基準解像度 (1920x1080) で逆算すると、固定アンカーへ変えた瞬間に板上で矩形が跳ぶ。EditorApp が毎フレーム `uiboard::BoardCanvas(boardIn.gameW, boardIn.gameH)` を Inspector へ渡し、`ApplyAnchorPresetToSelection` の screenW/H に使う。
      `const int screenW = canvasW > 0 ? canvasW : def.referenceW;`
      `Resolve(world, go.Id(), screenW, screenH, nullptr)` / `ResolveParentFrame(... screenW, screenH ...)`
    選ばなかった案: Inspector が SceneViewWindow を直接参照 (窓同士の依存になる) / 値を ctx へ置く (隠れた状態)。EditorApp は既に GameView と SceneView の両方を持つので、そこで 1 行の受け渡しにした。selftest では純関数へ 2069x1080 の Resolve 結果を渡し、押す前後の Resolve を比較する (純関数は canvas に依らないので、渡す矩形の側が正しいことを保証するテスト)。
  - 三角の個別掴み: Unity も一致アンカーの三角を引いて伸縮アンカーへ割る。`DragAnchor` の `solveAxis` は 3 分岐になった。
      `if (together) { newMin = f; newMax = f; } else if (ownsMax) newMax = max(f, curMin); else newMin = min(f, curMax);`
    集まっていても BR は newMax だけが動く。f が curMin より小さければ max は curMin で止まる (min > max を作らない)。そのあと `RectToTransform` で矩形を保つ (round 1 のまま)。`HitAnchor` は、4 先端の画面距離が 1 px 以内なら集まっているとみなす。三角は先端から外へ細く開く楔 (±斜め 4 方向) なので、上下左右の軸上は三角の隙間になり、その 4 px 以内が `AnchorAll` として残る。割れているときだけ先端の 5 px の余裕を効かせるのは、集まっているときに 4 本の余裕が重なって中心の当たりを潰すのを避けるため。
  - 分割: 画面上の幾何・当たり判定は ImGui の状態と UndoStack に依存しないので、`uirecttool` 名前空間の自由関数 + 構造体へ出した。UiRectTool は入力の取り方・ドラッグの状態機械・描画の呼び出しを持つ。ハンドルの並び (`kCornerHandles` / `kEdgeHandles`) も共有ヘッダへ移した。
前提・落とし穴:
  - `Handle::AnchorAll` は `Handle` の数値順に依存する (`IsAnchorHandle` は TL..All の範囲判定、`AnchorIndex(AnchorTL..BL)` は引き算)。新しいアンカー系ハンドルを足すときは All の前に入れず、範囲判定を直す。
  - SetAuthoringCanvas は 1 フレーム遅れ (GameView が最後に描いた RT の寸法) で、板と同じ値。GameView を畳んだ状態では 0 → 基準解像度に戻る。
  - Inspector の読み取り表示は基準解像度のまま (指示どおり)。表示と実際の保持矩形の寸法が食い違うことがあるが、見えるのは読み取り専用の参考値のみ。
触ったファイル (round 2):
  - src/Editor/Windows/Scene/UiRectToolGeometry.h / .cpp (新規)
  - src/Editor/Windows/Scene/UiRectTool.h / .cpp
  - src/Editor/Windows/Scene/InspectorWindow.h / .cpp
  - src/Editor/App/EditorApp.cpp
  - src/Engine/Engine/UI/UIRectEdit.h
  - src/Engine/Engine/UI/UIRectEditSelfTest.cpp
  - build/Editor.vcxproj / build/Editor.vcxproj.filters (gen_project_files の再生成。新規 2 ファイル分)
申し送り:
  - sub-05 は `uirecttool` の `UiRectGeometry` / `HitAnchor` を再利用できる。幾何の追加は UiRectToolGeometry へ。
  - 不安・質問: なし (4 px の中心判定と 1 px の集まり判定は定数。体感で調整するなら kAnchorCenterHitPx)。

## フィードバック履歴
- round 1: VERDICT REWORK (planner、2026-12-13)。must 2 件。(1) Inspector のプリセットで保つ矩形を、板と同じキャンバス (GameView の縦横比) で解く (受け入れ条件 6)。(2) アンカーの三角を個別に掴めるようにする (割れる)。中心を掴むと全体を動かす (受け入れ条件 7)。Shift の解釈 (余白を保つ) は採用。should は UiRectTool.cpp の分割。nit は複数選択と IsPending の確認を reviewer へ回すこと
- round 2: VERDICT OK (planner、2026-12-13)。must 2 件を解消。プリセットは板キャンバス 2069x1080 で解き、3 要素 × 16 種で板上の Resolve の誤差 0 (selftest)。三角は個別に掴めて割れ、中心の AnchorAll で 4 値がまとめて動く (selftest と HitAnchor の実測、割れた三角の絵)。should の分割も実施 (UiRectToolGeometry)。nit: 実マウスで割る操作と、round 1 の nit 3 点は reviewer の手動確認へ
