# Editor/Windows/AI — ビヘイビアツリーの窓

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Windows/AI/`](../../../../../src/Editor/Windows/AI/) |
| 層 | Editor |
| 関連する仕様 | [ADR-025](../../../../adr/ADR-025-behavior-tree.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

`.bt.json`（ビヘイビアツリー）と `.bb.json`（ブラックボード）をグラフで編集する。実行中のエンティティの状態を重ねて表示する。

- ツリーの実行、ノードの意味、タスク → [Engine/AI/](../../../Engine/Engine/AI/README.md)
- アセットの読み込みと SubTree の展開 → [アセットと展開.md](../../../Engine/Engine/AI/アセットと展開.md)
- ブラックボード → [ブラックボード.md](../../../Engine/Engine/AI/ブラックボード.md)

## 2. 構成ファイル

| ファイル | 役割 | 解説 |
|---|---|---|
| [`BehaviorTreeEditModel.h`](../../../../../src/Editor/Windows/AI/BehaviorTreeEditModel.h) / [`.cpp`](../../../../../src/Editor/Windows/AI/BehaviorTreeEditModel.cpp) | 編集モデル。ノード操作、Undo、検査、保存。ImGui に依存しない | [BehaviorTreeEditModel.md](BehaviorTreeEditModel.md) |
| [`BehaviorTreeWindow.h`](../../../../../src/Editor/Windows/AI/BehaviorTreeWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/AI/BehaviorTreeWindow.cpp) | 窓。キャンバス、パレット、欄、ライブ表示 | [BehaviorTreeWindow.md](BehaviorTreeWindow.md) |
| [`BtDisplayNames.h`](../../../../../src/Editor/Windows/AI/BtDisplayNames.h) / [`.cpp`](../../../../../src/Editor/Windows/AI/BtDisplayNames.cpp) | 識別子の表示名 | このページ §4 |

## 3. 全体図

```mermaid
flowchart LR
    App["EditorApp"] -->|"OnImGui / OpenAsset"| Win["BehaviorTreeWindow"]
    Win --> Model["BehaviorTreeEditModel"]
    Model --> Trees["BehaviorTreeLibrary"]
    Model --> Boards["BlackboardLibrary"]
    Model --> Files[".bt.json / .bb.json"]
    Sys["BehaviorTreeSystem"] -->|"実行状態を読む"| Win
    Names["BtDisplayNames"] --> Win
    Names --> SV["SceneViewWindow"]
```

窓はモデルを描き、マウスとキーをモデルの操作に変える。実行状態の持ち主は `BehaviorTreeSystem` で、窓は読むだけである。

## 4. 表示名（`BtDisplayNames`）

`.bt.json` の識別子（ノード種類、Decorator、パラメータ、選択肢、キー欄の名前）を UI 用の名前にする。ファイルに保存する識別子は変えない。

表 `kBtNames` は識別子と `StrId` の組で、`FindName` が最初の呼び出しで `std::unordered_map` を作る。この map は検索にだけ使い、走査しない。

| 関数 | 出力 |
|---|---|
| `BtDisplayName(id)` | 日本語 UI は「日本語名 (識別子)」、英語 UI は識別子。表に無ければそのまま |
| `BtShortName(id)` | `" ("` より前だけ。ノードの箱や帯に使う |
| `BtFieldLabel(id)` | `表示名##識別子`。言語を切り替えても ImGui の欄の ID が変わらない |

呼び出し元は BT 窓と `SceneViewWindow`（`BtDisplayName`）。

## 5. 関連

- [BehaviorTreeEditModel.md](BehaviorTreeEditModel.md)
- [BehaviorTreeWindow.md](BehaviorTreeWindow.md)
- [ノード.md](../../../Engine/Engine/AI/ノード.md)
