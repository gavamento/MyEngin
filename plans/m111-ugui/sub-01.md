# sub-01: シーンビューの UI 板 (別 RT + 合成 + 深度 + far + トグル + `--scene-view-ui`)

- 依存: なし
- 状態: OK (commit f57a5945)
- 往復: 2

## やること
spec 4.1「A1. シーンビューの UI 板」を実装する。このサブは「シーンビューに UI が GameView と同じ色で、正しい位置・深度で見える」ところまで。

1. GameView が最後に描いた RT の寸法 (`rt_` の幅・高さ) をエディタ側で共有する (例: `GameViewWindow::LastRenderSize()` を EditorApp 経由で SceneView へ。未描画なら「無し」)。
2. 板のキャンバス寸法 = `uilayout::CanvasSize(gw, gh)` (無しなら `DefaultCanvasDesc` の基準解像度)。UI 座標 → ワールドの変換 `(cx, cy) → (cx, canvasH - cy, 0)` を 1 か所の関数にする (sub-02 以降も使う。逆変換も)。
3. 板用 RT (シーンビューが所有) を作り、`UIRenderer::Render` で UI を描く (GameView と同じ World / `scene->UI()` / ワールド追従の文脈。GameView の `GameViewWindow.cpp:82-92` と同じ組み立て)。RT の寸法の規則は spec 4.1 (CanvasSize(rtW, rtH) == 板のキャンバス、長辺 ≤ 4096、拡大時 2 倍)。ミップを生成。
4. 合成パスを `src/Engine/Renderer/Passes/` に新設 (例 `UiBoardPass`): 世界の四角形 1 枚、事前乗算の over (One / InvSrcAlpha)、`rt_` の DSV で LESS_EQUAL、深度書き込みなし、三線形サンプラ。`EditorLinePass` / `GhostMeshPass` の後、`RenderCameraPreview` の前 (枠線は板の上に乗るよう lines より後でもよい — 順序の理由をコメントに)。
5. キャンバスの外枠 (板の 4 辺、白 α 0.35 程度、深度テストあり) を `lines_` で。
6. far の延長 (spec D5)。板を描かないフレームは今と同じ投影 (定数を変えない)。
7. シーンビューのツールバーに「UI」トグル (`EditorSettings::sceneViewShowUi`、既定 true、保存)。World に UI ノードが無ければ RT を作らず何もしない。
8. CLI `--scene-view-ui` (Editor.exe): Scene タブを前面、2D モード、既定キャンバス全体が収まる orthoSize とカメラ位置。`EditorMain.cpp` の else-if 連鎖は MSVC の入れ子上限 (C1061) に達しているので、M75d と同じく連鎖の手前で拾って `continue`。
9. Tr (ja/en) を足す。

## やらないこと (このサブでは)
- 枠 (選択)・クリック選択・F・ImGuizmo の抑止 (sub-02)。ハンドル類 (sub-03〜05)。
- UIRenderer のブレンド・シェーダの変更 (spec D3: 変えない)。

## 触る場所 (planner の見立て)
- `src/Editor/Windows/Scene/SceneViewWindow.h/.cpp` — `OnRenderViews` (cpp:209-293)、定数 (cpp:62-67)、ツールバー、`SyncMode2d` (cpp:2813-2844) の 2D 姿勢。
- `src/Editor/Windows/Scene/GameViewWindow.h/.cpp` — RT 寸法の公開。
- `src/Editor/EditorApp.cpp` — 受け渡し、`--scene-view-ui` の起動時処理 (タブ前面: `ImGui::SetWindowFocus("Scene")` 相当、Game が既定で前面になる事情は cpp:2477-2499)。
- `src/Editor/EditorMain.cpp` — CLI。
- `src/Engine/Renderer/Passes/` 新規ファイル + `tools\gen_project_files.ps1` の再実行。
- `src/Engine/Engine/UI/UIRenderer.h/.cpp` — 原則触らない。RT の寸法と canvasScale の扱いで必要なら最小限 (golden 不変が条件)。
- `src/Editor/EditorSettings.h/.cpp`、`LocalizationTable.inl`。
- UI ⇄ ワールドの変換関数: `src/Engine/Engine/UI/UILayout.h` か Editor 側の小さなヘッダ (sim から呼ばれない純関数なのでどちらでもよい。UISelfTest で検査するなら Engine 側)。

## 受け入れ条件 (このサブ)
spec 5. の 1〜8。
1. `Editor.exe --ui-demo --scene-view-ui --screenshot <path>` で 2D 正面の板が写る。3D 斜めの 1 枚も (一時プローブでカメラを置いてよい)。
2. UI (0, canvasH) → ワールド (0,0,0)、(canvasW, 0) → (canvasW, canvasH, 0) を selftest で。
3. GameView と板の色の画素比較 (不透明 ±2 / 半透明 ±3)。比較した座標と値を SELF_EVAL に。
4. 深度テスト (板の手前・奥に置いた箱) の絵。
5. GameView 4:3 で板が 4:3 (1920x1440 のキャンバス — Expand は限界の軸が基準解像度。round 1 で訂正)、未描画起動では 1920x1080。
9. (round 1 で追加) シーンのグリッドは板の下に描かれる: 板の不透明な部分ではグリッドが見えず、透明な部分では見える (GameView と同じ見た目、spec 4.1 A1)。
10. (round 1 で追加) 板用 RT が 2 倍のとき (拡大表示) も、クリップ (ScrollView の viewport / Dropdown の一覧) と 9-slice が 1 倍と同じ位置で切れる。
6. トグル OFF が保存される。
7. far の延長で板が切れない絵、UI の無いシーンでは投影が今と同値 (selftest か一時プローブで行列を比較)。
8. gold0 (`ui_probe` ×3 / `flow_title` の tol 0)、`check_rules` 0 error、Debug / Release ビルド 0 警告。

## 検証コマンド
- `msbuild MyEngine.sln /p:Configuration=Debug /p:Platform=x64 /p:MyeWarnAsError=true` と Release
- `pwsh tools\gen_project_files.ps1` (ファイル追加後)
- `MYE_SELFTEST_ONLY=<UI 系>` + `bin\x64\Debug\Editor.exe --selftest`
- `pwsh tools\check_rules.ps1`
- gold0: Runtime で 4 シーンを撮って `Editor.exe --img-diff <golden> <actual> --tol 0` (もしくは `tools\shot_verify.bat` の該当分)
- `bin\x64\Debug\Editor.exe --ui-demo --scene-view-ui --width 1600 --height 900 --screenshot <scratchpad>\board.png`
- ★エディタを窓付きで起動するときはリポジトリ外の作業ディレクトリで (imgui.ini を汚さない、M104 の申し送り)

## 実装メモ (coder が追記)

```
SELF_EVAL: sub-01 (round 1)
実装:
  - src/Engine/Engine/UI/UIBoard.h (新規) — 板の純関数。BoardCanvas(gw,gh) (CanvasSize、長辺 > 4096 は基準解像度へ倒す)、
    BoardRtSize(canvas, upscale) (キャンバス寸法の 1 倍 / 2 倍、上限超えは 1 倍)、CanvasToWorld / WorldToCanvas (UI (cx,cy) <-> ワールド (cx, canvasH-cy, 0)。
    以降のサブもこの 2 本だけを通す)、BoardFarZ (板の 4 隅までの最遠 x 1.05 と baseFar の大きい方)
  - src/Engine/Renderer/Passes/UiBoardPass.h/.cpp (新規) — 板用 RT (RGBA8 + 全段ミップ + GENERATE_MIPS) の所有・透明クリア (BeginBoard)、
    GenerateMips (EndBoard)、世界の XY 平面の四角形 1 枚の合成 (Composite: 事前乗算 over One/InvSrcAlpha、rt_ の DSV で LESS_EQUAL・深度書き込みなし、三線形 CLAMP)。生 D3D はここに閉じる
  - assets/shaders/ui_board.hlsl (+ .meta) (新規) — SV_VertexID から 6 頂点、cbuffer = 転置 viewProj + 板寸法、PS はサンプルをそのまま返す
  - src/Editor/Windows/Scene/SceneViewWindow.h/.cpp — OnRenderViews: 板を描くか判定 (UI 要素が有り && 表示 ON && UIRenderer 準備済み)、
    描くフレームだけ far を BoardFarZ で延長 (描かないフレームは kFarZ のまま = 今と同じ式)、RenderUiBoard (UIRenderer::Render を GameView と同じ引数で板 RT へ → EndBoard → Composite。
    RT を 2 倍にするかは BoardPixelsPerUnit (板の 4 隅と中心の 1 単位あたり画素の最大) > 1.5)、ghostMesh の後・lines の前に合成。
    BuildOverlays: 板の外枠 (白 α 0.35、深度テストあり) を lines_ へ。ShowUiBoardView (--scene-view-ui: 2D + 毎フレーム板全体へフィット + Scene タブ前面 8 フレーム要求)。
    ツールバーに「UI」チェックボックス (settings.sceneViewShowUi、変更で Save)。HandleCamera: ホイール / 右・中ボタン / F でフィットを手放す
  - src/Editor/Windows/Scene/GameViewWindow.h — LastRenderSize() (最後に描いた RT の寸法) と LastUiWorldContext() (最後のワールド追従 UI の射影)
  - src/Editor/App/EditorApp.cpp/.h — OnRenderViews で GameView の寸法と射影コンテキスト + 設定の表示フラグを SceneView へ渡す。sceneViewUi フラグで ShowUiBoardView を呼ぶ
  - src/Editor/App/EditorMain.cpp — --scene-view-ui (連鎖の手前で拾って continue、C1061 回避)
  - src/Editor/App/EditorSettings.h/.cpp — sceneViewShowUi (既定 true、保存・読み込み)
  - src/Engine/Core/Localization/LocalizationTable.inl — SceneView_Ui / SceneView_UiTip (ja/en)
  - src/Engine/Engine/UI/UISelfTest.cpp — board: 10 件 (変換・キャンバス寸法・RT 寸法が CanvasSize へ戻る・上限・far)
  - src/Editor/Windows/Look/LookSelfTest.cpp — settings: sceneViewShowUi の既定 ON / OFF の保存往復 (既存の EditorSettings 往復試験の隣)
技術解説:
  - 技術: 別 RT + 世界の四角形で合成 (D2) — UIRenderer は「画面 px のシザー・9-slice・回転」を前提に作られているので、3D へ直接射影せず、
    いつもの UIRenderer::Render を板用 RT (透明クリア) に走らせ、できた絵を XY 平面の四角形 1 枚としてシーンビューの RT に貼る。
    UIRenderer 側のブレンドは RGB = SrcAlpha/InvSrcAlpha、α = One/InvSrcAlpha なので、(0,0,0,0) に描くと RGB は α を掛け済みの色・α は被覆率になる。
    これを One/InvSrcAlpha の over で貼ると、c + dst*(1-A) = s2*a2 + c1*(1-a2) + D*(1-a2)*(1-a1) となり、UI を直接 rt_ に重ねたときと代数的に同じ (層が複数でも成り立つ)。
    UIRenderer のシェーダ・ブレンドは 1 バイトも変えていない (gold0 の根拠)。
  - 技術: 板用 RT の寸法 = キャンバス寸法の整数倍。CanvasSize (Expand) は限界の軸が基準解像度と一致するので、W = canvasW*k, H = canvasH*k の RT は
    CanvasSize(W,H) = (canvasW, canvasH) にちょうど戻る (k=1,2 を 7 種の縦横比で selftest)。UIRenderer は渡された RT 寸法から自分でキャンバスを解くので、
    板のキャンバス == UIRenderer が描いたキャンバスが構造的に保証される。RT の長辺 <= 4096 を超える k=2 は 1 倍へ、1 倍でも超える極端な縦横比 (GameView が 20:1 など) は基準解像度のキャンバスへ倒す。
  - 技術: ミップ (D3D11 GENERATE_MIPS) — MipLevels=0 + BIND_RENDER_TARGET|SHADER_RESOURCE + MISC_GENERATE_MIPS のテクスチャを RTV (mip 0) と全段 SRV で見て、UI を描いたあとに
    GenerateMips (ボックスフィルタ) して三線形で引く。縮小表示 (板 1920 単位を 900 px に収めるなど) で UI の細い線・文字がちらつかない。2 倍 RT は拡大時だけ (縮小側にミップが効く)。
  - 技術: far の延長 (D5) — 板は 1 キャンバス単位 = 1 ワールド単位なので 1920 単位あり、kFarZ=1000 では斜めから切れる。BoardFarZ はカメラから板 4 隅までの最遠距離 x 1.05 を baseFar と比べて大きい方を採る。
    透視は直線距離、正射影は視線方向の奥行き (2D モードのカメラは z=-50 から +Z を見る = 板は 50 先で今の far に収まり変わらない)。near は不変。板を描かないフレームは同じ式に kFarZ を渡すだけ (実測: UI なしシーンで p33=1.000100017, p43=-0.100010000 = 1000/(1000-0.1) と同じ)。
  - コード: SceneViewWindow::OnRenderViews (呼び出し元 EditorApp::OnRenderViews、1 フレーム 1 回) — 流れ:
    (1) uiBoardDrawn_ = show && UIRenderer 準備済み && HasUiElements(World) (UIElement が 1 つでもある)。描くなら boardCanvas = uiboard::BoardCanvas(gameW, gameH)。
    (2) --scene-view-ui のフィット中ならここで orthoSize2d_/camPos_ を決める (ドックの配置が落ち着くまで縦横比が変わるので毎フレーム、人がカメラを触るまで)。
    (3) farZ = 描くなら BoardFarZ、でなければ kFarZ。cam.farZ と 3 つの射影 (2D / 平行 / 透視) がこの 1 つの farZ から出る (lastProj_ も同じ = ギズモ・ピックと一致)。
    (4) RenderSystem::Render → ghostMesh_ → (板) → lines_ の順。板を lines の前に置く理由: 選択アウトライン・ギズモの最前面の線 (onTop) と板の外枠が板の上に乗る。板は深度を書かないので板の奥の線も深度テストを通る。
    副作用として深度テストありのグリッド (z=0) は板の上に線として乗る (Unity の 2D のグリッドと同じ見え方。外す場合は設定で Grid を切る)。
    RenderUiBoard の要: auto* boardRtv = uiBoard_.BeginBoard(dev, w, h); ctx.uiRenderer->Render(world, ..., boardRtv, w, h, &ctx.scene->UI(), uiBoardIn_.worldCtx); uiBoard_.EndBoard(dev); uiBoard_.Composite(...)
    (ワールド追従 UI の射影は GameView が最後に描いた uiWc_ を借りる = GameView と同じ位置に載る。GameView が未描画なら null で追従要素は出ない。EndBoard は RTV を外してから GenerateMips する。)
  - コード: UiBoardPass::Composite → ui_board.hlsl。VS は SV_VertexID (0..5) から [0,1]^2 の 2 三角形を作り、gBoardSize を掛けて (x, y, 0) のワールド座標 (左下 = 原点)、uv = (x, 1-y) (テクスチャは左上原点)。
    cbuffer の viewProj は EditorLinePass と同じく XMMatrixTranspose(view*proj) を送る。PS は gBoard.Sample(三線形, CLAMP) を返すだけ (事前乗算済みなのでここで何も掛けない)。
    UiBoardPass は遅延 Init (Init 失敗でも毎フレーム再試行するだけ)、ReleaseGpu (デバイス復旧) で Shutdown。
  - コード: GameView → SceneView の受け渡し。GameViewWindow::LastRenderSize は rt_.IsValid() が false (未描画 / 復旧で手放した直後) なら false を返し、EditorApp は gameW/H = 0 のまま渡す =
    BoardCanvas が基準解像度へ。EditorApp::OnRenderViews は SceneView の OnRenderViews の前に呼ぶので板の縦横比は GameView の 1 フレーム前の値 (OnRenderViews の順は Scene → Game)。
  - 選ばなかった案: (a) UI を 3D へ直接射影して描く — シザー (clipChildren) と 9-slice・回転の AABB を全部作り直す (D2)。(b) UIRenderer のブレンドを事前乗算に変える — GameView/Runtime の 1 バイトも動かさない条件に反する。
    (c) シーンビューの rt_ に直接 UI を描いて板を深度テストしない — 板の手前の 3D 物体が UI を隠せない。(d) RenderTexture にミップ機能を足す — 板専用の要件で他の RT に波及する。UiBoardPass が自分でテクスチャを持つ。
    (e) 板を lines の後に合成 — onTop の選択アウトライン・ギズモが板の下に隠れる。
  - 前提・落とし穴: 4:3 の GameView のキャンバスは 1920x1440 (CanvasSize の Expand = 限界の軸が基準解像度。sub 本文の「1440x1080」は誤り)。
    板は Scene タブが見えているとき (shownLastFrame_) だけ描く = Game タブが一度も見えていない起動 (--scene-view-ui) は基準解像度 1920x1080。
    UIRenderer は共有の 1 台 (フォントアトラスのオンデマンドのグリフを GameView と共有)。板の RT のフォーマットは GameView と同じ RGBA8 UNORM (sRGB にしない = 色を一致させる)。
    HasUiElements は Active を見ない (非アクティブな UI だけのシーンでも透明な板を描く。害は無い)。ShowUiBoardView のフィットは人がカメラを触る (ホイール・右/中ボタン・F) まで毎フレーム効く。
    EditorSettings::sceneViewShowUi はエディタ個人設定 (シーンには書かない)。ABI / SimSnapshot / .rep / TypeId は不変 (Editor + Renderer のみ)。
仕様との差分:
  - [逸脱] 受け入れ条件 5 / sub 本文の「4:3 で 1440x1080 のキャンバス」 — spec 4.1 の規則 (CanvasSize(gw,gh)、Expand) に従うと 4:3 は 1920x1440。規則を正として 1920x1440 で実装 (selftest で 4:3 -> 1920x1440 を固定)。
    sub の数字の誤りと思われる。planner に確認したい
  - [追加] 板用 RT の長辺 > 4096 になる極端な縦横比の GameView (例 20:1) は板のキャンバスを基準解像度へ倒す (spec は「長辺 <= 4096」とだけ) — RT を作れないため。最小かつ可逆な解釈
  - [追加] --scene-view-ui のカメラは「最初の 1 回」でなく「人がカメラを触るまで毎フレーム」板全体へフィット (ホイール・右/中ボタン・F で解除)。理由: ドックの配置が落ち着くまで画面の縦横比が変わり、最初の 1 回では収まらなかった (実測)。余白 1.2 倍、ツールバーに被らないよう板を下へ 4% ずらす
  - [追加] 板の枠線の色 0xFFFFFF59 (白 α 0.35)。深度テストありのグリッドが板の上に線として乗る (spec 4.1 の順序「lines より後でもよい」の理由は上の 4 番)
  - [追加] 「UI」トグルはツールバーのチェックボックス (他の Grid / Gizmos / Ghosts と同じ形)。変更したら settings.Save() (look と同じ)。ツールチップ付き
  - [追加] LookSelfTest.cpp に sceneViewShowUi の往復 2 件 (既存の EditorSettings 往復試験の隣)。UISelfTest.cpp に board: 10 件
  - [未実装] spec 5-7 の「UI の無いシーンで投影行列が今と同じ」を selftest にしていない — 板を描かないフレームは同じ式に kFarZ を渡すだけで、一時プローブの実測 (下) で同値を確認した。恒久テストは SceneViewWindow が EngineContext 等を要するため作っていない
検証:
  - Debug Editor ビルド (build\Editor.vcxproj、MyeWarnAsError 無し) → exit 0、警告は src\Editor\Tools\GameLift\GameLiftFlowSelfTest.cpp の C4244 1 件のみ (M107d 由来、私の変更と無関係)
  - /p:MyeWarnAsError=true の Debug Editor ビルド → 上記の GameLift の C4244 だけがエラー化して exit 1 (私のファイルからの警告は 0 件)。★master でも同じ失敗になる見込み (未確認)
  - Debug / Release の MyEngine.sln ビルド (MyeWarnAsError 無し) → exit 0 (別セッションが同じ bin の Runtime.exe を掴んでいて LNK1104 / nethost.dll のコピー失敗が数回出たので、Runtime が居ない隙に再試行した)
  - MYE_SELFTEST_ONLY=ui,look Editor.exe --selftest → PASS (ui 3756 ms / look 131 ms)。board: 10 件 + settings: sceneViewShowUi 2 件 PASS
  - pwsh tools\check_rules.ps1 → 0 error / 72 warning (全て既存。私のファイル由来 0)。途中で規則 16-a (SceneViewWindow.cpp の ID3D11RenderTargetView*) が出たので auto* へ直して 0 に
  - gold0 (Release Runtime、--warp --font-embedded、tol 0): ui_probe 960x540 / ui_probe_720p 1280x720 / ui_probe_16x10 960x600 / flow_title 960x540 → 全て maxDiff=0 diffPixels=0
  - 色の画素比較 (Debug Editor、--ui-demo、g = Game タブ前面 / b = --scene-view-ui の板。Background 以外は不透明パネル。座標は 1600x900 スクショ内):
      青 game(320,215) board(400,250) = (51,89,178) 両方 / 緑 (1000,250)(960,280) = (51,140,76) / 赤 (650,440)(660,450) = (191,51,51) / 橙 (330,580)(400,560) = (178,115,38)
      / 水色 (760,540)(760,525) = (51,153,178) / 紫 (1130,550)(1060,560) = (115,64,153) / 灰紺パネル (560,350)(600,370) = (36,38,51) / 背景 (1080,330)(1030,350) = (20,23,31) → 差 0 (±2 以内)
      半透明: Background の α を一時的に 0.5 にした絵で背景 game(1080,330) board(1030,350) = (18,20,26) 両方 (0.5*(20,23,31) + 0.5*シーン背景 (16,18,22) と一致) → 差 0 (±3 以内)。α 0 では両方 (16,18,22)
      ※グリッドは板の上に線として乗るので、比較は --scene-view-ui で Grid/Gizmos を切った絵 (一時プローブ) で取った。画像: scratchpad の g_1.png / b_1.png / g_0.5.png / b_0.5.png / g_0.png / b_0.png
  - 深度テストの絵 (一時プローブで板の手前 z=-300 に箱・板の奥 z=+700 に大きな箱を置き、カメラを斜め 3D): 手前の箱は板を隠し、奥の箱は板の範囲では隠れて板の右の外にだけ見えた。画像: scratchpad の board3d.png。
    カメラは板から約 2400 離れていて far = 2898 (kFarZ=1000 なら全部切れる距離) — 板は欠けなかった
  - 投影行列 (一時プローブで lastProj_ をログ): UI なしの既定シーン far=1000 p33=1.000100017 p43=-0.100010000 / --ui-demo + 3D 斜め far=2898.4565 p33=1.000034571 (板あり) / 「UI」OFF far=1000 (板なし)
  - GameView 4:3 (一時プローブで Game を前面 → aspect 4:3 → Scene を前面): 板は 4:3 (1920x1440、orthoSize = 1.2 x 720 = 864 がログの p22 から確認)。画像: scratchpad の aspect43.png。未描画起動は 1920x1080 (final2d.png)
  - 「UI」OFF (一時プローブで設定を OFF): 板も枠も出ない (uioff.png)。保存は LookSelfTest の往復で確認 (実際の再起動での目視は未実施)
  - 最終の絵: Debug Editor.exe --ui-demo --scene-view-ui --width 1600 --height 900 --screenshot (scratchpad の final2d.png) — 2D 正面、板全体が収まり、白い外枠、ツールバーに被らない
  - 一時プローブ (箱 2 個・カメラ姿勢・Game 前面・設定 OFF・射影ログ・背景 α) は全部消した (grep TMPPROBE = 0 件)。最終ソースでの再撮影は final2d.png の 1 枚だけ
自己採点 (1-5):
  仕様適合: 4 — 受け入れ 1〜8 の機能は一時プローブ込みで確認。「UI なしで投影が今と同じ」を恒久テストにしていない (差分欄)、4:3 の寸法は sub の数字と食い違う (差分欄)
  正しさ: 4 — 色は 0 差、深度・far・4:3・OFF を絵で確認、selftest 12 件 + gold0 4 枚 maxDiff 0。2 倍 RT (拡大側) の絵は未確認、Play 中・アクタ編集中・デバイス復旧後の板は未確認
  コード品質: 4 — 純関数は UIBoard.h に集約し selftest 済み、D3D は Renderer 層に閉じ規則 16 0 error。SceneViewWindow.cpp (既に巨大) に 100 行ほど足した。ヒステリシス無し (2 倍 RT の境界で RT が毎フレーム作り直されうる)
  テスト: 3 — 純関数と設定の往復は selftest。描画 (板の合成・深度・far) は一時プローブの目視 + 画素比較で、恒久の自動テストは無い (SceneView は ImGui + EngineContext が要る)
不安・質問:
  - Q1 (sub の数字): 受け入れ条件 5 の「4:3 で 1440x1080 のキャンバス」は、spec 4.1 の規則 (CanvasSize、Expand) だと 1920x1440。規則を正としたが、planner が意図した寸法が別にあれば教えてほしい
  - Q2 (既存の警告): src\Editor\Tools\GameLift\GameLiftFlowSelfTest.cpp の C4244 (wchar_t -> char) で /p:MyeWarnAsError=true の Editor ビルドが落ちる。M107d 由来で私の変更と無関係。sub の検証コマンドの「0 警告」は master でも満たされない可能性がある (司会 / planner が別途直すか決めてほしい。私は触っていない)
  - Q3 (運用): 別セッションが同じリポジトリの bin\x64\{Debug,Release}\Runtime.exe を実行していて、ビルドの最終リンクと nethost.dll のコピーが何度か失敗した (Runtime が居ない隙に再試行して通した)。reviewer がビルドするときも同じ衝突が起きうる
  - Q4 (グリッド): 深度テストありのグリッド (z=0) が板の上に線として乗る。UI を見るときに邪魔なら sub-02 以降で「板の上ではグリッドを薄くする」などの扱いが要る。今は何もしていない
触ったファイル:
  - src/Engine/Engine/UI/UIBoard.h (新規)
  - src/Engine/Renderer/Passes/UiBoardPass.h (新規)
  - src/Engine/Renderer/Passes/UiBoardPass.cpp (新規)
  - assets/shaders/ui_board.hlsl (新規)
  - assets/shaders/ui_board.hlsl.meta (新規)
  - src/Editor/Windows/Scene/SceneViewWindow.h
  - src/Editor/Windows/Scene/SceneViewWindow.cpp
  - src/Editor/Windows/Scene/GameViewWindow.h
  - src/Editor/App/EditorApp.cpp
  - src/Editor/App/EditorApp.h
  - src/Editor/App/EditorMain.cpp
  - src/Editor/App/EditorSettings.h
  - src/Editor/App/EditorSettings.cpp
  - src/Engine/Core/Localization/LocalizationTable.inl
  - src/Engine/Engine/UI/UISelfTest.cpp
  - src/Editor/Windows/Look/LookSelfTest.cpp
  - (生成物 = ステージ対象外の扱いは司会の判断: build/Engine.vcxproj, build/Engine.vcxproj.filters は gen_project_files.ps1 で更新済み。ファイル追加のため差分が出ている)
申し送り:
  - sub-02 以降へ: UI ⇄ ワールドは uiboard::CanvasToWorld / WorldToCanvas (UIBoard.h) の 2 本だけを通す。板のキャンバス寸法は SceneViewWindow::UiBoardCanvasW/H()、板を描いたかは UiBoardDrawn()。
    ワールド追従 UI の射影は SetUiBoardInput(worldCtx) の値を使う。板のキャンバス (既定キャンバス) の寸法を sim と同じ式で引くときは uiboard::BoardCanvas(gameW, gameH) を使うこと (CanvasSize(rtW, rtH) と同じ答えになる)
  - 絵を撮る手順 (一時プローブは消えている): Editor.exe --ui-demo --scene-view-ui --width 1600 --height 900 --screenshot <path> --frames 70 (--frames が無いと撮った後も終了しない)。作業ディレクトリはリポジトリ外
  - 色の画素比較は Python (Pillow 無し) の自前 PNG デコーダで行った (scratchpad の px.py)。再現するなら Game タブ前面の絵を撮る口が CLI に無いので一時プローブが要る
  - SceneViewWindow.cpp の kFrontTabFrames (8)・kToolbarShift (0.04)・kFitMargin (1.2) は撮影用の見た目の定数 (ツールバーの高さ依存。ツールバーが変わったら見直す)
```

```
SELF_EVAL: sub-01 (round 2)
実装:
  - #1 (must) グリッドを板の下へ: SceneViewWindow に gridLines_ (EditorLinePass 2 個目) を足し、BuildOverlays の AddGridXY (2D) / AddGrid (3D) の呼び先だけを lines_ から gridLines_ へ変えた。
    OnRenderViews の順序は ghostMesh_ → gridLines_.Render → (板) RenderUiBoard → lines_.Render。depth テスト付きの線 (コライダ等) と最前面の線 (選択アウトライン・ギズモ) と板の外枠は lines_ のまま板の後なので、
    従来どおり (板の深度で判定 / 最前面は板の上)。Init / Begin / Shutdown は lines_ と同じ位置に gridLines_ を並べた。
  - #2 (must) 2 倍 RT の検証 (結果は検証欄): 一時プローブで 1 倍 / 2 倍を強制して撮り比べた。UIRenderer・板の描画コードは直す必要が無かった (位置ずれ無し)。プローブは全部消した (grep TMPPROBE / MYE_PROBE = 0、DemoContentUi.cpp は git checkout で元に戻した)。
  - #3 (should) ヒステリシス: SceneViewWindow に uiBoardUpscaled_ を持ち、画面 px/単位 > 1.5 (kUpscalePixelsPerUnit) で 2 倍へ、< 1.3 (kDownscalePixelsPerUnit、UIBoard.h に追加) で 1 倍へ戻す。間の値では前回の状態を保つ。
  - #4 (nit): 対応なし (指示どおり)。
技術解説 (round 2 の変更分だけ。他は round 1 のとおり):
  - 技術: 「板より先」を満たすには、グリッドだけを別の EditorLinePass に分けて板の前に Render する。1 つの lines_ を板の前後で 2 回 Render する案もあるが、EditorLinePass は Begin 〜 Render の
    1 サイクルで頂点を溜めて 1 回で吐く作りで、分割には内部の改造が要る。別インスタンスなら既存クラスをそのまま使え、dynamic VB が 1 本増えるだけ (グリッドは数百本の線)。
    板は深度を書かない (DepthWrite 無し、LESS_EQUAL テストのみ) ので、板の前に描いたグリッドの深度は板に影響されず、板の不透明な画素は premultiplied over (One / InvSrcAlpha) でグリッドの色ごと上書きされ、
    透明な画素 (alpha 0) ではグリッドがそのまま残る。これが「不透明な所で見えず透明な所で見える」の仕組み。
    ヒステリシスは単純な 2 しきい値 (Schmitt トリガ) で、状態 1 bit (uiBoardUpscaled_) を SceneViewWindow が持つ。決定性の対象外 (表示だけ、sim を触らない)。
  - コード: OnRenderViews の抜粋。
      lines_.Begin(); gridLines_.Begin(); ghostMesh_.Begin(); BuildOverlays(ctx, selection);
      ghostMesh_.Render(...);
      gridLines_.Render(*ctx.device, *ctx.shaders, rt_.RTV(), rt_.DSV(), rt_.Width(), rt_.Height(), lastView_, lastProj_);
      if (uiBoardDrawn_) { RenderUiBoard(ctx); }
      lines_.Render(...);
    RenderUiBoard 内:
      if (pxPerUnit > uiboard::kUpscalePixelsPerUnit) uiBoardUpscaled_ = true;
      else if (pxPerUnit < uiboard::kDownscalePixelsPerUnit) uiBoardUpscaled_ = false;
      uiboard::BoardRtSize(canvas, uiBoardUpscaled_, boardW, boardH);
    pxPerUnit は BoardPixelsPerUnit (板の 4 隅 + 中心の 1 キャンバス単位の画面 px の最大) で round 1 から変わらない。
  - 前提・落とし穴: (a) グリッドは板が描かれない (UI OFF / UI 要素なし) ときも gridLines_ 経由だが、描画順は ghost の後・lines_ の前で、板が無ければ以前と同じ合成結果 (深度テスト付きの線同士は
    互いに順序を持たないが、グリッドと他の線は線同士なので Z ファイトの出方が変わりうる程度)。(b) 2 倍 RT は BoardRtSize の上限 (長辺 4096) で 1 倍へ倒れる: キャンバスの長辺 > 2048 だと拡大しても 2 倍にならない
    (下の「不安・質問」)。(c) uiBoardUpscaled_ は板が描かれないフレームでは更新されない。
仕様との差分:
  - [追加] kDownscalePixelsPerUnit = 1.3 を UIBoard.h に追加 (FIX_REQUEST #3 のとおり。ほかの数値は変更なし)。
  - 仕様どおり (round 1 の [追加] はそのまま有効)。
検証:
  - ビルド: Debug / Release とも sln ビルド exit 0。他セッションの Runtime.exe が走っているあいだは LNK / nethost.dll のコピーが失敗するので、居なくなるのを待って再実行した (今回の最終ビルドは 1 回目で通った)。
    SceneViewWindow.cpp / UiBoardPass.cpp / UISelfTest.cpp を touch した Debug 再ビルドで MSBuild の warning 行 0 件。/p:MyeWarnAsError=true は既存の GameLiftFlowSelfTest.cpp の C4244 (M107d) だけで落ちる。M111 の変更由来の警告は 0。
  - selftest (MYE_SELFTEST_ONLY=ui,look, Debug): ALL PASS (board 10 件 + settings 2 件を含む)。
  - check_rules.ps1: 0 error / 72 warning (既存、増減なし)。
  - gold0 (Release Runtime / --warp --font-embedded --no-fxaa、Editor.exe --img-diff --tol 0): ui_probe 960x540、ui_probe_720p、ui_probe_16x10、flow_title すべて maxDiff=0 diffPixels=0。
  - 受け入れ条件 9 (グリッド): 画像 grid_on.png (--ui-demo --scene-view-ui、グリッド ON 既定) — 板の外側では縦横の線が見え、不透明な青い箱の中 (385..540, y=190) では明るさの山 0 個。
    不透明な背景を alpha 0 にした一時プローブ (grid_bga.png) では板の内側の透明部分 y=580 で 39 画素ごとの線が 15 本検出され (603, 642, 681, ... 1032)、板の外の線 (x=330) と同じ格子に乗る。
    板の外枠・選択ギズモの位置は従来と同じ (lines_ のまま)。
  - 受け入れ条件 10 (2 倍 RT): 一時プローブで MYE_PROBE_VIEW (ortho 半高 110〜130 の拡大、板の画面 px/単位 ≒ 3.5〜4)・MYE_PROBE_UP (1/2 倍を強制)・MYE_PROBE_CANVAS (1920x1080 固定) を使い、
    PROBE ログで board 1920x1080 (1 倍) と 3840x2160 (2 倍) を確認して撮った。1 倍と 2 倍の同じ範囲のエッジ位置 (輝度差 40 以上の画素位置) を比べた:
      ScrollView (viewport クリップ): 行 y=300 のエッジは 1 倍 349,350,351,419,420,... 2 倍 351,419,420,...。クリップ端の列 x=700 は 1 倍 194,268,276,350,359,433,441,486,528 に対し 2 倍 195,269,277,351,359,433,441,486,528 (差 0〜1 画素。1 倍は拡大でぼけるので検出が 1 画素ずれる)。
      クリップの下端 (ROW 3 が切れる線) は x=700 / x=1120 とも 486〜487 で一致。
      Dropdown の一覧: 列 x=1000 のエッジは 1 倍 255..262, 551..553 に対し 2 倍 255,256,260,261,552,553。行 y=330 は 408..410 / 1087..1090 に対し 408,409 / 1088,1089。
      9-slice (64x64 の画像、境界 16): 一時プローブで ui-demo に 300x200 の 9-slice 要素を足した。角 (黄) と辺 (赤) と中央 (緑) の画像 s9_up0.png / s9_up1.png が目視で同一、行 y=330 のエッジは 465 付近、列 x=1000 は 171..173 と 558..559 で 1 倍・2 倍とも同値。
      領域差分: ScrollView の領域で 1 倍 vs 2 倍の平均絶対差 0.93 (最大 143 はテキストと縁のサブピクセル)、Dropdown 1.34、9-slice 0.36。位置ずれは無い。
    結論: クリップ (scissor) も 9-slice (自前ジオメトリ) も RT 画素単位で計算され、キャンバス単位の位置は RT の倍率に依らず同じ。UIRenderer を変える必要は無し。gold0 は tol 0 のまま通っている。
    2 倍の撮影の手前で見つけたこと: 1600x900 の窓だと GameView のアスペクトから板のキャンバスが 2069x1080 になり、2 倍にすると 4138 で上限 (4096) を超えるため、上の強制 (UP=1) でも 1 倍に倒れて
    比較が自己一致 (差 0) になった。気づいたので MYE_PROBE_CANVAS で 1920x1080 に固定して撮り直した (上の数字は撮り直し後)。
  - ヒステリシス (#3): 値の挙動は目視していない (切替を人が起こす操作は撮れない)。コードを読んで 1.5 超 → 2 倍、1.3 未満 → 1 倍、間 → 保持になることを確認した。実機の拡大縮小は未確認。
自己採点:
  - 正しさ: 4/5 — グリッド・2 倍 RT は画像と数値で確認、ヒステリシスは未実機確認 (コード確認のみ)
  - 仕様準拠: 5/5 — FIX_REQUEST の #1〜#3 に対応、受け入れ条件 9・10 を画像と数値で示した
  - 回帰: 5/5 — gold0 tol 0 で 4 枚 maxDiff=0、selftest ALL PASS、check_rules 0 error
  - コード品質: 4/5 — gridLines_ の追加は最小。2 倍の上限による 1 倍固定の扱い (下) は設計判断が残る
不安・質問:
  - (planner へ) 板のキャンバスの長辺が 2048 を超えると、RT が上限 4096 を超えるので 2 倍にならず常に 1 倍 (拡大してもぼける)。ウィンドウが横長 (GameView が 16:9 より横長、1600x900 の実測で 2069x1080) のとき起こる。
    仕様 (spec R1 の上限 4096) の範囲内の挙動なので直していないが、横長の GameView で拡大が荒れる。対策案: A) 2 倍の代わりに 1.5 倍等の整数でない倍率を許す (キャンバスと RT の比が整数でなくなり、クリップ・9-slice の
    位置の保証が変わるので要検証)、B) 上限を 8192 へ上げる (VRAM 4 倍)、C) 現状維持 (仕様どおり)。推奨は C (影響が拡大時の見た目に限られる)。
  - (planner へ) 2×RT を人の手で拡大縮小して切り替えるときの見た目の確認 (ヒステリシスの実機確認) は撮影では出せなかった。reviewer の手動確認項目に載せたい。
触ったファイル:
  - src/Editor/Windows/Scene/SceneViewWindow.cpp (gridLines_ 追加・描画順・ヒステリシス)
  - src/Editor/Windows/Scene/SceneViewWindow.h (gridLines_、uiBoardUpscaled_)
  - src/Engine/Engine/UI/UIBoard.h (kDownscalePixelsPerUnit)
  - plans/m111-ugui/sub-01.md (実装メモ)
申し送り:
  - 一時プローブ (MYE_PROBE_VIEW / UP / CANVAS / BGA、DemoContentUi.cpp の 9-slice 要素) は消した。再現するなら 2 倍・1 倍の強制と canvas 固定が要る (上の 2069 幅の罠に注意)。
  - 1 倍 vs 2 倍の比較で 1 倍が自己一致 (差 0) になる罠: 長辺 > 2048 のキャンバスでは UP=1 でも 1 倍に倒れる。
```

## フィードバック履歴
- round 1: VERDICT REWORK (planner、2026-12-13)。must 2 件 = (1) グリッドを板の下に (受け入れ条件 9 を追加)、(2) 2 倍 RT のクリップと 9-slice の確認 (受け入れ条件 10、spec R1)。should = 2 倍/1 倍の切替のヒステリシス、Q2 の既存 C4244 の扱い。nit = 投影の恒久テストは不要。4:3 のキャンバスは 1920x1440 が正 (sub の誤記を訂正)
- round 2: VERDICT OK (planner、2026-12-13)。must 2 件 (グリッドを板の下に / 2 倍 RT のクリップと 9-slice) は画像と数値で解消、should (ヒステリシス) も対応済み。coder の質問「長辺 > 2048 で 2 倍が効かない」は spec を変更 (RT の上限 4096 → 8192) し、sub-02 の冒頭で適用する。ヒステリシスの実機確認は reviewer の手動確認と test_checklists (sub-15) へ
