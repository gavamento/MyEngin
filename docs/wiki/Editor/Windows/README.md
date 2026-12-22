# Editor/Windows

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/Windows/` |
| 層 | Editor |
| 関連する仕様 | `engine_spec.md` §9 |
| 確認したコミット | `2863e97` |

## 1. 役割

エディタの ImGui の窓を、分野ごとの子フォルダに分けて置く。このフォルダの直下にソースファイルは無い。

## 2. 構成ファイル

| 子フォルダ | 内容 | 主なファイル |
|---|---|---|
| [AI](AI/README.md) | ビヘイビアツリーの編集窓 | `BehaviorTreeWindow`, `BehaviorTreeEditModel`, `BtDisplayNames` |
| [Animation](Animation/README.md) | アニメーション、Animator コントローラ、スプライトのクリップの編集 | `AnimationWindow`, `AnimatorControllerWindow`, `AnimationPreviewWindow`, `SpriteAnimEditor` |
| [Asset](Asset/README.md) | アセットの一覧と操作、全体検索 | `AssetBrowserWindow`, `SearchWindow` |
| [Audio](Audio/README.md) | ミキサーと効果音の合成 | `AudioMixerWindow`, `SoundGenWindow` |
| [Debug](Debug/README.md) | ログ、プロファイラ、性能比較、手触りの監視、タイムライン | `ConsoleWindow`, `ProfilerWindow`, `TimelineWindow`, `FeelMonitorWindow` |
| [Look](Look/README.md) | 見た目（ルック）の一覧、試し、適用 | `LookWindow`, `LookSession`, `LookLibrary` |
| [Project](Project/README.md) | AI の変更、復元、Git、ターミナル、ブラウザ、ビルド、設定、GameLift、通信 | `AiChangesWindow`, `SourceControlWindow`, `BuildSettingsWindow` |
| [Scene](Scene/README.md) | Hierarchy、Inspector、Scene View、Game View と関連の編集道具 | `HierarchyWindow`, `InspectorWindow`, `SceneViewWindow`, `GameViewWindow` |
| [Sprite](Sprite/README.md) | テクスチャのスライス編集 | `SpriteEditorWindow`, `SpriteEditModel` |
| [Tilemap](Tilemap/README.md) | タイルパレットとタイルマップの編集 | `TilePaletteWindow`, `TilemapEditModel` |

## 3. 全体図

```mermaid
flowchart TD
    APP["EditorApp"]
    APP --> SC["Scene"]
    APP --> AS["Asset"]
    APP --> PR["Project"]
    APP --> DB["Debug"]
    APP --> ED["AI, Animation, Audio,<br>Look, Sprite, Tilemap"]
    AS -->|"開く要求を EditorApp が中継"| ED
    DB -.->|"レーンの色を共有"| SC
```

`Asset` の窓でのダブルクリックは、`EditorApp` が取り出して Behavior Tree、Audio Mixer、スプライトエディタの窓を開く。`Scene/SceneViewGhost.cpp` は `Debug/TimelineWindow.h` の `kBranchLaneColors` を使う。

## 4. 主要な型

型は各子フォルダのページで説明する。

## 5. 主要な関数

窓の関数は各子フォルダのページで説明する。呼び出し元は [EditorApp](../App/README.md) である。

## 6. 処理の流れ

各子フォルダのページを参照する。

## 7. アルゴリズム解説

このフォルダ直下の処理は無い。

## 8. 前提と落とし穴

窓は Editor 層にあり、描画の Frame で動く。各窓の注意点は子フォルダのページに書く。

## 9. テスト

子フォルダのページを参照する。

## 10. 関連

[Editor/App](../App/README.md)
