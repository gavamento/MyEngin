# sub-03: Rect Tool (移動・リサイズ・回転・pivot) + `RectToTransform`

- 依存: sub-02
- 状態: OK (commit b203180b)
- 往復: 1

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

SELF_EVAL: sub-03 (round 1)

実装:
- Rect Tool 一式 (移動・4 角/4 辺リサイズ・回転・pivot 移動・Shift/Alt/Ctrl・Escape 取り消し・Undo) をシーンビューの UI 板の上に実装。
- `uilayout::RectToTransform` (UILayout.h/.cpp): 見た目の rect から anchoredPosition / sizeDelta を逆算 (RectFromTransform の逆)。`ResolveParentFrame` も追加 (親の基準 rect・scale・親 xform を返す)。
- 計算核は header-only の `src/Engine/Engine/UI/UIRectEdit.h` (namespace `mye::uirectedit`)。ImGui に依存しない純粋な数学 (DragMove / DragResize / DragRotate / DragPivot / DragApply)。
- ImGui 側は `src/Editor/Windows/Scene/UiRectTool.h/.cpp` (hit 判定・描画・Undo・Escape)。SceneViewWindow.cpp/.h へ結線 (primary が画面 UI ノードのときだけ Update/Draw、ImGuizmo は出さない)。
- 駆動された要素 (Layout Group の子、Slider/Scrollbar/ScrollRect 配下、Canvas) はハンドル無し + 破線枠 + ツールチップ `SceneView_UiRectDriven` (ja/en 両方を LocalizationTable.inl に追加)。サイズだけ駆動される軸は、その軸のリサイズだけ隠す。
- 自己テスト `RunUIRectEditSelfTest` (UIRectEditSelfTest.cpp、18 項目) を RunUISelfTest の末尾から呼ぶ。

技術解説:
- 技術:
  - 親フレーム = 親 rect の回転前座標系 (要素自身の canvas 単位)。要素の rect はそこにあり、自身の回転・スケールは線形部 A = R(rot)·S (UILayout.cpp ResolveImpl と同じ a=cs·sx, b=sn·sx, c=-sn·sy, d=cs·sy) を pivot 点まわりに適用する: L(x) = p + A(x−p)。
  - リサイズは閉じた式。ドラッグ中のハンドルの割合 uv と固定側の割合 uf (反対の辺。Alt なら pivot) から target − F = A((uv−uf)∘wh') なので wh' = A⁻¹(target−F)/(uv−uf) を軸ごとに解く。rect の原点は r'.xy = F − A((uf−pivot)∘wh') − pivot∘wh' で置き直し、F が動かない。反復解法や数値微分を使わないので回転・スケール・off-centre pivot でも誤差が出ない。
  - pivot 移動は、rect 座標の差分 Δ = A⁻¹(mouse−press) だけ pivot を動かし、見た目を変えないよう rect を (A−I)Δ だけずらす。
  - 押下時のハンドル位置とマウスの差 (grab オフセット) を覚え、押した瞬間に値が飛ばないようにする。1e-3 未満の差は元の値を保つ (`Keep`)。
  - マウス → 親フレーム: 画面 → レイ → z=0 の板との交点 → `WorldToCanvas` → CanvasOf().scale で割る → 親 xform の逆。
  - 採らなかった案: (a) 純 ImGuizmo 流用 — UI ノードは 2D の rect で、pivot/anchor の意味が違うため不可。 (b) 毎フレーム差分を足す — 浮動小数点の誤差が蓄積し、Undo の「前」とも食い違うので、押下時 snapshot から毎回計算し直す方式にした。 (c) 回転カーソルは ImGui に無いので Hand + 隣に小さな弧を描く。
- コード:
  - `UiRectTool::Update` (SceneViewWindow から毎フレーム): 見た目 (画面 px) の角・辺中点・pivot・中心を求める → 進行中ならドラッグ適用/確定/Escape → そうでなければ hit 判定。優先順位は pivot > 角 > 辺 > 回転の帯 (四角形の外側 8–20 px) > 内部 (移動)。
  - 内部の押下は PendingMove。4 px 動くまで確定せず、動かさず離したら `deferredClick` を立て SceneViewWindow の既存クリック選択 (sub-02 のサイクル選択) に任せる。
  - 変更は Undo に 1 レコード: 押下で `BeginRecord` + `CaptureBefore`、離して `CaptureAfter` + `EndRecord`。RectTransform が無い要素は最初の実変更で追加し、同じレコードに入れる。Escape は追加分も消して値を戻し `CancelRecord` (undo に積まない)。
  - 要の抜粋 (リサイズの固定点):
    `r'.xy = F − A((uf−pivot)∘wh') − pivot∘wh'` (UIRectEdit.h DragResize)
- 前提・落とし穴:
  - Alt は 3D の orbit 修飾なので、押下の瞬間の Alt は無視 (ドラッグ中に押せば効く)。Ctrl は押下時に Move 内ならクリック選択の加減。
  - pivot が中心 (既定) のとき、中心を押すと Move でなく pivot を掴む (pivot 優先)。
  - 幅・高さは 0 で止まる。0 になると離した後はハンドルが消える。
  - build/*.vcxproj(.filters) は gen_project_files.ps1 の生成物 (新規ファイル追加のため変更あり)。
  - 位置を駆動する要素にはリサイズも回転も付けない (固定点が決まらず、レイアウトと喧嘩するため)。

仕様との差分:
- [逸脱] `RectToTransform` の scale は `XMFLOAT2` でなく `float` の距離スケール (RectFromTransform と同じ)。要素自身のスケールは呼び出し側 (UIRectEdit.h) が A として扱う。
- [追加] `ResolveParentFrame` (UILayout の公開関数) と header-only の `UIRectEdit.h` (純粋な計算) を足した。planner の見立ての UiRectTool.h/.cpp も存在する。
- [逸脱] 位置が駆動される要素 (Layout Group 子・Slider/Scrollbar/ScrollRect) はハンドルを一切出さず破線枠のみ。仕様は軸ごとの非表示だったが、位置が駆動される場合は固定点が決められないため単純化した。サイズだけの駆動は軸ごと。
- [追加] 押下時の Alt は無視 (3D の orbit と競合)、ドラッグ中の Alt/Ctrl は有効。
- [逸脱] Ctrl 移動は `settings.snapTranslate` (既定 0.5)、回転は `settings.snapRotateDeg` (既定 15)。仕様の「1 刻み」とは違う。
- [追加] 回転カーソルは ImGuiMouseCursor_Hand + 小さな弧 (ImGui に回転カーソルが無い)。
- [追加] 辺が画面上 24 px 未満なら辺ハンドルは隠す。
- [追加] 内部押下は 4 px の閾値で移動開始、動かなければクリック選択に回す (sub-02 の循環選択を壊さないため)。Ctrl+クリックは従来の選択の加減。
- [追加] Canvas 要素は板の上のどこでもツールチップを出す。

検証:
- Debug / Release の MyEngine.sln ビルド: 両方 exit 0、警告 0 (M111 由来)。
- `Editor.exe --selftest` Debug (fast 層): 134 suites, 1 failed = modalsynth (既知の無関係な FAIL)。ui は PASS (UI rect edit 18 項目 ALL PASS)。Release の `MYE_SELFTEST_ONLY=ui` も ALL PASS。
- `tools\check_rules.ps1`: 0 error / 72 warning (すべて既存)。
- 一時プローブ (ImGuiRenderer::BeginFrame でマウス・キーを注入。検証後に撤去済み、ImGuiRenderer.cpp は元ファイルに戻した)。注入した位置は整数 px に丸められるので、期待値は整数 px から計算した。TitleBox (anchor/pivot 0.5, ap (0,-100), sd (1200,220), ppu 0.3899) の実測:
  - 移動 (+50,+30 px): 期待 Δ = (48.7326, 30.7785) → ap = (48.7326, -69.2214)。Undo で元に戻る。
  - 右下角 (+40,+20): 期待 Δ = (41.038, 20.519) → sd = (1241.0382, 240.5190)、ap = (20.519, -89.7405)。左上が固定のまま。
  - 右辺 + Alt (+60): 幅が 2×61.557 増え sd.x = 1323.1145、ap は不変 (pivot 中心の対称)。
  - 左上角 + Shift: 縦横比保持 (sd = 1230.7784 × 225.6427、比 5.4545 = 1200/220)。
  - 回転 + Ctrl: マウス角 90.05° → 90.0 にスナップ。
  - pivot (+100): pivot.x = 0.5812、ap.x = 97.4653 (見た目の rect 不変)。
  - Escape: 値が元に戻り canUndo = 0。
  - Ctrl 移動: ap = (31.0, -82.0) = 0.5 刻み。
  - 回転 30° の要素: 移動 ap = (48.7327, -69.2215)。BR 角 sd = (1243.5784, 218.5333)・ap = (19.2367, -89.7405)。右辺 Alt sd.x = 1302.1775。Ctrl 回転 → 120.0 (= 30 + 90、snap)。pivot ap.x = 97.4653、pivot = (0.5703, 0.2785)。Escape で復元。Ctrl 移動 ap = (33.5, -82.0)。数値はすべて、回転した親フレーム (R(-30°)·整数 px 差分 / ppu) の期待値と一致 (BR 角: v = R(-30°)·(38.4731, 20.5190) から sd 増分を逆算して合う)。
  - RectTransform 無しの要素: 最初の実変更で RectTransform が追加され (ap=(51.2975,30.7784) sd=(160,40))、Undo で RectTransform 無しに戻る。Escape では追加されない。Ctrl 回転 → 60.0。
- スクリーンショット (`--ui-demo --scene-view-ui --select <name> --screenshot`、1600×900) を実際に見た:
  - TitleBox: 白塗り + 青縁の四角ハンドル 8 個 (4 角 + 4 辺中点) と、中央に青い pivot の輪。
  - 回転 30° の TitleBox: ハンドルと枠が傾いた四角形に追従。
  - RowFlex1 (Layout Group の子): ハンドル無し、オレンジの破線枠。
  - Slider の Handle: ハンドル無し、枠 (駆動)。
- 未検証: マウスの実操作 (人の手での操作感、カーソル形状の見た目)、Ctrl+クリックの選択トグル後の挙動の目視、Layout 非駆動の Canvas 子の連続編集。

自己採点 (1-5):
- 仕様適合: 4 — 受け入れ条件の 5 項目を満たした。ただし Ctrl の刻み・位置駆動の扱い・押下 Alt の扱いで仕様と異なる点が 5 つある (差分欄)。
- 正しさ: 4 — 整数 px を根拠にした期待値とプローブ実測が回転なし/30°/RT 無しの 3 通りで一致、selftest 18 項目 PASS。実際の手操作は未検証。
- コード品質: 4 — 数学核は header-only で ImGui 非依存、状態は UiRectTool の 1 か所。ただし UiRectTool.cpp は 500 行超で、hit 判定と描画が同居している。
- テスト: 4 — RectToTransform の往復 (13 anchor × 5 pivot × 2 scale)、非正 scale、移動/角/辺/Shift/Alt/回転/pivot を網羅。ImGui の入力経路は selftest に無く、使い捨てプローブでのみ確認した。

不安・質問:
- Q1: Layout Group の子のように位置が駆動される要素には、リサイズ/回転/pivot を一切付けていない (差分欄)。仕様の「軸ごと非表示」に揃えるべきか、現状で良いか。
- Q2: Ctrl 移動の刻みを snapTranslate (既定 0.5) にした。仕様の「1 刻み」にするなら 1 行の変更。
- Q3: `--ui-demo` の Canvas 直下で RectTransform を持たない要素は UI ノードとして扱われるか未確認 (TitleBox は RT を持つので検証できていない)。
- 別途: Release ビルドの前に他セッションの Runtime.exe による LNK1104 は発生しなかった (再試行不要だった)。

触ったファイル:
- src/Engine/Engine/UI/UILayout.h
- src/Engine/Engine/UI/UILayout.cpp
- src/Engine/Engine/UI/UIRectEdit.h (新規)
- src/Engine/Engine/UI/UIRectEditSelfTest.cpp (新規)
- src/Engine/Engine/UI/UISelfTest.h
- src/Engine/Engine/UI/UISelfTest.cpp
- src/Engine/Core/Localization/LocalizationTable.inl
- src/Editor/Windows/Scene/UiRectTool.h (新規)
- src/Editor/Windows/Scene/UiRectTool.cpp (新規)
- src/Editor/Windows/Scene/SceneViewWindow.h
- src/Editor/Windows/Scene/SceneViewWindow.cpp
- plans/m111-ugui/sub-03.md (実装メモ)
- (生成物: build/Editor.vcxproj(.filters)、build/Engine.vcxproj(.filters) は gen_project_files.ps1 で更新。コミットに含める必要あり)

申し送り:
- ImGui の入力経路 (押下・ドラッグ・Escape) を selftest で回す仕組みは無い。今回は ImGuiRenderer::BeginFrame に一時的に入力を注入して確認し撤去した。恒久化するなら入力注入のテストフックが要る。
- 左上角 + Shift の縦横比は角ハンドルだけで有効 (辺では効かない)。
- Rect Tool は T キーを持たない (Q3 の合意どおり。UI 選択中は常に有効)。
- AGENTS.md 8 章の版上げは行っていない (ブランチ上のサブのため)。
- modalsynth の selftest FAIL と GameLiftFlowSelfTest.cpp の C4244 は既知の無関係な問題で、触っていない。


## フィードバック履歴
- round 1: VERDICT OK (planner、2026-12-13)。受け入れ条件 12〜14 を、selftest 18 項目と合成ドラッグの実測 (回転なし / 30 度 / RectTransform 無し) と絵で確認した。should 3 件 (Ctrl の移動を 1 単位にする / Alt + 押下でハンドルを優先する / 点線を画面 px で固定の周期にし、小さい Slider の Handle で点線と分かる絵を撮る) は sub-04 のやること 0. へ持ち越す。位置が駆動される要素にハンドルを一切出さない点は spec を訂正して受け入れた
