# M111 司会の事前調査 (planner の出発点。裁定で変えてよい)

## 現状 (2026-12-13 に実コードで確認)

- UI を描く経路は 2 つだけ:
  - Runtime のバックバッファ: `src/Engine/Engine/Loop/EngineLoop.cpp` の `uiRenderer.Render(...)` (renderSceneToBackbuffer の枝)
  - GameView: `src/Editor/Windows/Scene/GameViewWindow.cpp:89` (`ctx.uiRenderer->Render`)
- シーンビュー `SceneViewWindow::OnRenderViews` (`src/Editor/Windows/Scene/SceneViewWindow.cpp:209`) は
  RenderSystem::Render → GhostMeshPass → EditorLinePass → RenderCameraPreview だけ。UI は描かない。カメラプレビュー窓も同じ。
- `UIRenderer::Render(World&, GraphicsDevice&, ShaderManager&, RenderResources&, ID3D11RenderTargetView*, int w, int h, const UIInteractionState*, const uilayout::UIWorldContext*)`
  は任意の RTV に描ける。クリップ (clipChildren / ScrollRect) は画面 px のシザー。
- GameView の選択枠 (M51f) は `GameViewWindow.cpp:305-338`: `uilayout::CanvasSize(rtW, rtH)` → `ResolveRect` → `CanvasOf(...).scale` → ImGui の AddRect。
  クリックで UI を選ぶ処理は GameView にも無い。
- `uiinteract::HitTest(World&, canvasW, canvasH, x, y)` (`UIInteraction.h:82`) は sim 用 (ABI の UIHitTest も同じ)。エディタのピックに使えるかは要確認
  (interactable / raycast 対象だけを返すなら、エディタ選択用には「描かれている一番手前」を返す別関数が要る。順序キーは
  `(canvas.sortOrder, element.order, entity.index)` = plans/m75-ugui.md C 節)。
- ワールド追従 UI の射影: `uilayout::BuildSimWorldContext(world, canvasW, canvasH, out)` (scalar 決定論、ゲームカメラ)。
- シーンビュー定数: kNearZ 0.1 / **kFarZ 1000** / kMaxOrthoSize2d 1000 (`SceneViewWindow.cpp:62-65`)。1px = 1 単位で 1920x1080 の板を 3D 透視で全体表示するには far を広げる必要がありうる。
- シーンビューは `EditorLinePass lines_` / `GhostMeshPass ghostMesh_` / `PickingPass` を持つ (`SceneViewWindow.h`)。テクスチャ付き四角形を世界に貼るパスは無い → `src/Engine/Renderer/Passes/` に新設が自然 (規則 16 の D3D 境界の内側)。
- 板方式は「UI をキャンバス寸法の別 RT に描く → 四角形として深度テスト付きで合成」を推す。直接 3D 射影はシザーのクリップが壊れるため不可。
  RT の合成で半透明を正しく出すには UIRenderer のブレンドの**アルファ成分**の扱い確認が要る (RGB を変えなければ GameView / Runtime の golden は不変の見込み。要検証)。
- UI 要素を選んだときシーンビューの移動ギズモ (ImGuizmo) が LocalTransform に対して出る → UI 要素には出さない (Rect Tool で置き換え)。
- GameView の縦横比プリセット: `GameViewWindow.cpp:140` `kAspects[] = { "Free", "16:9", "4:3", "1:1" }`。
- Inspector のアンカープリセット 4x4: `InspectorWindow.cpp:344-398, 2726-`。
- UIElementComponent (`Components.h:482`): kind / color / texture / fontScale / order / text[256] / fill / 9-slice / focusable / clipChildren / align / wrap / ワールド追従オプション。フォント指定・縁取り・太字等の欄は無い。NoHash。
- フォント: FontAtlas は `assets\fonts\*.ttf/.ttc` 名前順の先頭 1 書体 (`FontAtlas::kUILineH = 10`)。sim のテキスト計測は `uitext::FontMetrics` (`.fontmetrics.json`、M75d)、表のハッシュはネット fingerprint に載る。
  → 要素ごとのフォントは「書体ごとの計測表」「sim の計測が書体を引く」「fingerprint」に波及する。
- ボタンの受け取りは今はスクリプトが `UIButtonState` (ABI) をポーリング。Inspector のイベント配線 (OnClick) は ABI / C# ミラー / 呼ぶ順序の決定性の設計が要る。
- 既存計画 `plans/m75-ugui.md`: H 節 = Rect Tool (gameSurface、SurfaceToCanvas、RectToTransform、Undo の型)、F/G 節 = InputField (`UIInputField` コンポーネント、ZeroStringTail、repeatTicks、ABI)。
  ABI 番号は着手時の `EngineAPI.h` / `check_rules.ps1` の `$apiVersionSlots` から取り直すこと (計画内の v19/v25/v32 は古い)。
- 現在の番号 (メモリ、要再確認): ABI v37 (M109 で不変)、SimSnapshot v82、次の TypeId 103、次の ADR 044、check_rules 規則 20 まで。

## 未確定 (planner に委ねる)
- 依頼の範囲が大きい (A 7 項目 + B 7 項目 + イベント配線 + InputField)。サブ分割と依存順。
- SDF (14) を先に入れて 9/10 を SDF の上に作るか、ビットマップのまま 9/10 を作るか。
- フォント指定 (8) と SDF (14) のアセット形式 (フォントアセット = .ttf + 設定の .meta か、専用アセットか)。
- イベント配線 (18) の呼び出し先 (C++ GameLogic / C# / 両方)、呼ぶタイミング (tick 内のどこ)、保存形式。
