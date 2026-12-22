# Editor / Windows / Scene

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/Windows/Scene/` |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) 9 章、[ADR-012](../../../../adr/ADR-012-structural-overrides.md)、[ADR-039](../../../../adr/ADR-039-ai-change-tracking.md)、[ADR-044](../../../../adr/ADR-044-ugui-editing-text-events.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

シーンを編集する窓をまとめたフォルダである。Hierarchy、Inspector、Scene View、Game View、パーティクル設定を持つ。
窓は `EditorApp` のメンバで、毎フレーム順に呼ばれる。選択は `Selection`（`Editor/Scene/Selection.h`）、取り消しは `UndoStack`（[Undo](../../Undo/README.md)）で共有する。

## ページ一覧

| ページ | 内容 |
|---|---|
| [Hierarchy](Hierarchy.md) | ツリー、改名、親子付け、Prefab 化 |
| [Inspector](Inspector.md) | エンティティのコンポーネント欄 |
| [InspectorAssets](InspectorAssets.md) | アセットの編集欄 |
| [SceneView](SceneView.md) | 描画の 3 段階、カメラ、補助表示、UI 板 |
| [ピッキング](ピッキング.md) | クリックで選ぶ計算 |
| [ギズモと点編集](ギズモと点編集.md) | 変形ギズモ、点列、地形ブラシ |
| [Rect Tool](RectTool.md) | UI の矩形編集、フォーカス移動の表示 |
| [GameView](GameView.md) | ゲーム画面、解像度、比較、パーティクル設定 |

## 2. 構成ファイル

| ファイル | 役割 | ページ |
|---|---|---|
| [`ComputeInspectorSection.h`](../../../../../src/Editor/Windows/Scene/ComputeInspectorSection.h) / [`ComputeInspectorSection.cpp`](../../../../../src/Editor/Windows/Scene/ComputeInspectorSection.cpp) | スクリプトの Compute 欄と文言の関数 | Inspector |
| [`FeelAssetInspector.h`](../../../../../src/Editor/Windows/Scene/FeelAssetInspector.h) / [`FeelAssetInspector.cpp`](../../../../../src/Editor/Windows/Scene/FeelAssetInspector.cpp) | `.feel.json` の編集とプレビュー | InspectorAssets |
| [`GameViewWindow.h`](../../../../../src/Editor/Windows/Scene/GameViewWindow.h) / [`GameViewWindow.cpp`](../../../../../src/Editor/Windows/Scene/GameViewWindow.cpp) | ゲームカメラの表示、解像度、比較、マウス範囲 | GameView |
| [`HierarchyWindow.h`](../../../../../src/Editor/Windows/Scene/HierarchyWindow.h) / [`HierarchyWindow.cpp`](../../../../../src/Editor/Windows/Scene/HierarchyWindow.cpp) | シーンツリー | Hierarchy |
| [`InspectorChangeMarks.h`](../../../../../src/Editor/Windows/Scene/InspectorChangeMarks.h) / [`InspectorChangeMarks.cpp`](../../../../../src/Editor/Windows/Scene/InspectorChangeMarks.cpp) | AI の変更の印（描画専用） | Inspector |
| [`InspectorWindow.h`](../../../../../src/Editor/Windows/Scene/InspectorWindow.h) / [`InspectorWindow.cpp`](../../../../../src/Editor/Windows/Scene/InspectorWindow.cpp) | Inspector 本体とコンポーネント欄 | Inspector |
| [`InspectorWindowAssets.cpp`](../../../../../src/Editor/Windows/Scene/InspectorWindowAssets.cpp) | アセット選択時の編集欄 | InspectorAssets |
| [`InspectorWindowNav.cpp`](../../../../../src/Editor/Windows/Scene/InspectorWindowNav.cpp) | ナビのベイクと Agent の欄 | Inspector |
| [`ParticleSettingsWindow.h`](../../../../../src/Editor/Windows/Scene/ParticleSettingsWindow.h) / [`ParticleSettingsWindow.cpp`](../../../../../src/Editor/Windows/Scene/ParticleSettingsWindow.cpp) | パーティクルのバックエンド・比較・SIMD | GameView |
| [`SceneViewGhost.cpp`](../../../../../src/Editor/Windows/Scene/SceneViewGhost.cpp) | TimeTravel の分岐ゴースト | SceneView |
| [`SceneViewWindow.h`](../../../../../src/Editor/Windows/Scene/SceneViewWindow.h) / [`SceneViewWindow.cpp`](../../../../../src/Editor/Windows/Scene/SceneViewWindow.cpp) | Scene View 本体 | SceneView、ピッキング、ギズモ |
| [`Shape2DEditor.h`](../../../../../src/Editor/Windows/Scene/Shape2DEditor.h) / [`Shape2DEditor.cpp`](../../../../../src/Editor/Windows/Scene/Shape2DEditor.cpp) | `.shape2d.json` の保存と編集 | InspectorAssets |
| [`SpriteShapeEditor.h`](../../../../../src/Editor/Windows/Scene/SpriteShapeEditor.h) / [`SpriteShapeEditor.cpp`](../../../../../src/Editor/Windows/Scene/SpriteShapeEditor.cpp) | `.spriteshape.json` の保存と編集 | InspectorAssets |
| [`TileAssetInspector.h`](../../../../../src/Editor/Windows/Scene/TileAssetInspector.h) / [`TileAssetInspector.cpp`](../../../../../src/Editor/Windows/Scene/TileAssetInspector.cpp) | タイル資産の読み取り専用表示 | InspectorAssets |
| [`UiNavVisualizer.h`](../../../../../src/Editor/Windows/Scene/UiNavVisualizer.h) / [`UiNavVisualizer.cpp`](../../../../../src/Editor/Windows/Scene/UiNavVisualizer.cpp) | UI フォーカス移動の矢印 | Rect Tool |
| [`UiRectTool.h`](../../../../../src/Editor/Windows/Scene/UiRectTool.h) / [`UiRectTool.cpp`](../../../../../src/Editor/Windows/Scene/UiRectTool.cpp) | 板の上の矩形編集の入力と Undo | Rect Tool |
| [`UiRectToolGeometry.h`](../../../../../src/Editor/Windows/Scene/UiRectToolGeometry.h) / [`UiRectToolGeometry.cpp`](../../../../../src/Editor/Windows/Scene/UiRectToolGeometry.cpp) | 座標変換、当たり判定、描画補助 | Rect Tool |

このフォルダに SelfTest のファイルは無い。テストは他の場所にある（9 章）。

## 3. 全体図

```mermaid
flowchart TB
    APP["EditorApp"] --> H["HierarchyWindow"]
    APP --> I["InspectorWindow"]
    APP --> SV["SceneViewWindow"]
    APP --> GV["GameViewWindow"]
    H --> SEL["Selection"]
    I --> SEL
    SV --> SEL
    H --> U["UndoStack"]
    I --> U
    SV --> U
    H --> W["World"]
    I --> W
    SV --> W
    U --> W
    SV --> RS["RenderSystem"]
    GV --> RS
```

矢印は呼び出し・読み書きの向きである。窓どうしは直接呼ばず、`Selection` を介して同期する。`GameViewWindow` の寸法と UI 射影だけは `EditorApp` が Scene View へ渡す（`SetUiBoardInput`）。

## 4. 主要な型（`Selection`）

| 名前 | 意味 |
|---|---|
| `ids` | 選択中の fileId（選んだ順） |
| `primary` | 表示値とギズモの対象 |
| `colliderEditFileId` | Collider 編集中の対象。`primary` と同じときだけ有効 |
| `assetPath` | アセット選択。エンティティ選択と排他 |

fileId で持つので、Undo がエンティティを作り直しても選択が残る。

## 6. 処理の流れ: 編集が Undo と World に届くまで

```mermaid
flowchart LR
    E["窓の操作"] --> B["CaptureBefore<br>サブツリー JSON"]
    B --> M["World を編集"]
    M --> S{"構造変更"}
    S -->|"あり"| A["ApplyStructuralChanges"]
    S -->|"なし"| C["CaptureAfter"]
    A --> C
    C --> R["EndRecord"]
```

`World` の構造変更には、すぐ反映されるものと遅延されるものがある。`DestroyEntity`、`SetParent`、`SetSiblingIndex` は常に遅延される（[World](../../../Engine/Core/Ecs/World.md)）。反映前に after を撮ると変更が記録に入らない。`UndoStack::Record` は `StructuralChanges::Apply` を渡すとこれを行う。

| 操作の形 | 記録の仕方 | 例 |
|---|---|---|
| 一度で確定 | `UndoStack::Record` | ボタン、コンボ、参照の割り当て、削除 |
| ドラッグ | 開始で `BeginRecord` + `CaptureBefore`、終了で `CaptureAfter` + `EndRecord` | ギズモ、DragFloat、Rect Tool |
| ファイルの変更 | `PushFileOp` | 地形ブラシ |
| 文書（アセット）の変更 | `DocUndoRecorder` | 手触りプリセット |
| 記録しない | — | 他のアセット編集、2D 形状の点、C# スクリプトの欄、表示の設定、タグの追加 |

Play 中の編集は Stop で消える（`UndoStack::EndPlaySession`）。ファイルの操作は残る。

## 8. 前提と落とし穴

- 窓は World を固定 Tick の外から直接書く。`InputSnapshot` を通らない変更なので、Play 中の編集は決定性の対象外の操作である。
- fileId を持たないエンティティがある。表示だけの処理は `EnsureFileId` を呼ばない（World とハッシュを変えないため）。
- 生の `char` 配列の欄は、残りバイトを 0 にする必要がある（WorldHash が生バイトを読む）。
- 見つけた食い違い: 画面 UI ノード選択中のカメラ固定（[SceneView](SceneView.md) 8 章、実機未確認）、`Inspector` のヘッダコメントと実装の差、破片焼きの `Pump` が窓を閉じると止まる（[Inspector](Inspector.md) 3 章）、W/E/R が右ドラッグ中も効く（[SceneView](SceneView.md) 3.3）。

## 9. テスト

| テスト | 対象 |
|---|---|
| [`SceneChangeOverlaySelfTest.cpp`](../../../../../src/Editor/ChangeTracking/SceneChangeOverlaySelfTest.cpp) | 3 窓の AI 変更表示 |
| [`LookSelfTest.cpp`](../../../../../src/Editor/Windows/Look/LookSelfTest.cpp) | Game View の比較・プリセット・マウス範囲 |
| `Engine/Engine/UI/UIRectEditSelfTest.cpp` | Rect Tool の計算 |
| `Editor/Scene/CameraPilotSelfTest.cpp` | カメラ操縦の回転 |
| `Editor/SelfTest/ComputeInspectorSelfTest.cpp` | Compute 欄の文言 |
| `Editor/Tools/FractureEditorSelfTest.cpp` | 破片焼きの重みキャッシュ |
| `Editor/Tools/PatrolRouteEditSelfTest.cpp` | 巡回点の Undo の順 |

## 10. 関連

- [Editor / App](../../App/README.md)
- [Editor / Undo](../../Undo/README.md)
- [描画パス](../../../Engine/Renderer/Passes/README.md)
- [UI モジュール](../../../Engine/Engine/UI/README.md)
- [ECS](../../../Engine/Core/Ecs/README.md)
