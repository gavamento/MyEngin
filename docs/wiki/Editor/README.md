# Editor — ImGui エディタ

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/` |
| 層 | Editor（`Engine` の上に載る。`Editor.exe`） |
| 関連する仕様 | [engine_spec.md](../../../engine_spec.md) |
| 確認したコミット | `2863e97` |

## 役割

`Editor.exe` のソースを置くフォルダ。エディタの起動、ドッキングする窓、Undo、アセット操作、Git 連携、AI などによる変更の追跡、自己テストの登録と実行を持つ。
`Engine` 側の層は Editor に依存しない。実行ファイル `Runtime.exe` にはエディタの UI が入らない（[Runtime](../Runtime/README.md)）。

## 全体図

```mermaid
flowchart TD
    App["App<br>起動と EditorApp"]
    App --> Windows["Windows<br>窓"]
    App --> Undo["Undo"]
    App --> Scene["Scene<br>選択と Play 制御"]
    App --> Project["Project"]
    App --> SelfTest["SelfTest<br>--selftest"]
    Windows --> Widgets["Widgets<br>共通の UI 部品"]
    Windows --> Asset["Asset<br>アセットのファイル操作"]
    Windows --> Undo
    Windows --> Scene
    Windows --> Tools["Tools<br>ベイク・端末・ブラウザ・GameLift"]
    Windows --> SC["SourceControl<br>Git"]
    Windows --> CT["ChangeTracking<br>変更の追跡と復元"]
    App --> Update["Update<br>更新確認"]
```

矢印は主な利用の向きを示す。すべての依存を表してはいない。

## 目次

| ページ | 内容 |
|---|---|
| [App/](App/README.md) | エディタの起動とメインループへの組み込み |
| [Asset/](Asset/README.md) | アセットのファイル操作、サムネイル、ソース位置の検索 |
| [ChangeTracking/](ChangeTracking/README.md) | AI などによる変更の追跡、確認、復元 |
| [Project/](Project/README.md) | プロジェクト管理と共有設定の名前表 |
| [Scene/](Scene/README.md) | 選択、Play 制御、シーン編集の補助 |
| [SelfTest/](SelfTest/README.md) | 自己テストの登録と実行 |
| [SourceControl/](SourceControl/README.md) | エディタ内 Git 連携 |
| [Tools/](Tools/README.md) | ベイク、Visual Studio 起動、ヘッドレス CLI、[端末](Tools/Terminal/README.md)、[ブラウザ](Tools/Browser/README.md)、[GameLift](Tools/GameLift/README.md) |
| [Undo/](Undo/README.md) | Undo / Redo スタック |
| [Update/](Update/README.md) | 更新確認と About |
| [Widgets/](Widgets/README.md) | 窓をまたいで使う UI 部品 |
| [Windows/](Windows/README.md) | エディタの窓（分野ごと） |
