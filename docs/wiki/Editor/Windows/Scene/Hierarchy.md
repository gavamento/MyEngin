# Hierarchy 窓

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/Windows/Scene/HierarchyWindow.{h,cpp}` |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) 9 章、[ADR-012](../../../../adr/ADR-012-structural-overrides.md) |
| 確認したコミット | `2863e97` |

入口は [README](README.md)。

## 1. 役割

シーンツリーを表示し、選択・作成・削除・改名・親子付け・兄弟順の並べ替え・Prefab 化を行う。`EditorApp` が `OnImGui(ctx, selection, undo)` を毎フレーム呼ぶ。

## 2. 主要なメンバ

| 名前 | 意味 |
|---|---|
| `searchBuf_[64]` | 検索文字。空なら木、あれば一覧表示 |
| `renamingFid_` / `renameOriginal_` | インライン改名中の fileId と開始時の名前 |
| `visibleOrder_` / `visibleOrderPrev_` | 今と前のフレームの表示順。Shift 範囲選択は前フレームを使う |
| `anchorFid_` | 範囲選択の起点 |
| `prefabModalFid_` / `prefabAsActor_` | Prefab 化モーダルの対象と形式（既定は `.actor.json`） |
| `unpackModalFid_` | Unpack 確認の対象 |
| `overlay_` と `drawn*Badges_` | AI の変更バッジと、描いた数（試験用） |

モーダルは要求フラグを立てて次のフレームで `OpenPopup` する。コンテキストメニューの中からは開けないためである。

## 3. 表示

```mermaid
flowchart TB
    O["OnImGui"] --> Q{"検索文字"}
    Q -->|"空"| T["world.FirstRoot から<br>nextSibling を辿る"]
    Q -->|"あり"| F["DrawFiltered<br>名前の部分一致"]
    T --> N["DrawEntityNode<br>(再帰)"]
    N --> B["DrawChangeBadge"]
    F --> B
```

- 木は `HierarchyComponent::nextSibling` の順で辿る。保存される兄弟順と同じである。
- 検索は大文字小文字を区別しない部分一致で、`ForEachArchetype` の順の一覧になる。木の順ではない。
- 行の順は、有効チェック → 木ノード → 名前。`ActiveComponent` を足すと archetype が変わるので、チェックボックスは `HierarchyComponent` のポインタを取る前に処理する。
- Prefab インスタンスの文字色は `themeColor::Prefab`。

## 4. 選択（`ApplyClick`）

| 修飾 | 動き |
|---|---|
| なし | `SelectOnly` |
| Ctrl | `Toggle` |
| Shift | `visibleOrderPrev_` 上で `anchorFid_` とクリック位置の間を選ぶ。起点が見つからなければ `Add` |

## 5. 編集操作と Undo

| 操作 | 記録 | World の構造変更 |
|---|---|---|
| 有効の切替 | `Record("Toggle Active")` | コンポーネント追加があり得る |
| 改名（F2） | `BeginRecord("Rename")` … `CaptureAfter` + `EndRecord` | 無し |
| 削除 | `BeginRecord("Delete")`、`CaptureBefore`、`EndRecord` | `DestroyEntity` → `ApplyStructuralChanges` |
| 親子付け | `Record("Reparent")`、`Apply` | `SetParent` |
| 兄弟順 | `Record("Reorder")` | `SetParent`（必要時）+ `SetSiblingIndex` |
| Prefab 化 | `Record("Create Prefab")` + `Prefab::CreateAsset` | インスタンス情報の付与 |
| Unpack | `Record("Unpack Prefab")` + `Prefab::UnpackInstance` | インスタンス情報の除去 |

`DestroyEntity` / `SetParent` / `SetSiblingIndex` は常に遅延される（[World](../../../Engine/Core/Ecs/World.md)）。`Apply` を指定すると `ApplyStructuralChanges` の後で after を撮るので、変更が記録に入る。
削除は `CaptureAfter` を呼ばないので、`UndoStack` は「消えたエンティティ」として扱う。

### 改名

F2 では部位ロック（`BlockedByPartLock`）を `BeginRecord` より先に調べる。入力欄は `NameComponent` の値へ直接書く。欄を離れたら `FinishRename` を呼ぶ。`FinishRename` は必ず `SetEntityName` を通し、前の名前の残りバイトを 0 で埋める。残りバイトは WorldHash に影響するためである（★コメント）。

コードからの推定だが、改名中の行が描かれなくなった場合（親を畳む、検索する）は `FinishRename` に到達しない。記録は開いたまま残り、次の `BeginRecord` が上書きする。実機では未確認。

### 親子付けと兄弟順

行へのドロップは縦位置で 3 分割する。

```mermaid
flowchart LR
    D["ドロップ位置 t"] --> A{"t < 0.25"}
    A -->|"はい"| Bf["対象の前へ<br>ReorderAsSibling"]
    A -->|"いいえ"| C{"t > 0.75"}
    C -->|"はい"| Af["対象の後へ<br>ReorderAsSibling"]
    C -->|"いいえ"| Ch["子にする<br>SetParent"]
```

- 循環する親子付けは `World` が拒否する。`ReorderAsSibling` は対象が移動元の子孫なら何もしない。
- 挿入位置 `insertIdx` は、移動元を除いた兄弟列で数える（後ろに入れるなら +1）。`SetSiblingIndex` が移動元を除いた列を基準にするためである。
- 兄弟順は WorldHash に入らない。シーン JSON には `childIndex` として保存する。
- 空き領域へのドロップはルートへ出す。
- 部位（`Parts::IsStructureLocked`）は削除・親の付け替え・改名ができない。兄弟順の変更はできる。

アセットを行へ落とすと、Script はエンティティへ付与、Material は割り当て、その他は子として配置する。空き領域へ Script を落とすと警告を出す。

## 6. Prefab

`CreatePrefabFromEntity` は名前を `SanitizeFileName` し、`assets\prefabs` に保存する。同名がある場合は `MakeUniqueAssetPath` で別名にする。既存ファイルを上書きすると、そのファイルを使う既存インスタンスの基準が変わるためである。
Unpack はインスタンスのルートだけに出し、入れ子の場合は無効にする。

## 7. AI の変更バッジ（`DrawChangeBadge`）

行の右端に半径 4 px の点を描く。追加と変更で色を分ける。子孫にだけ変更がある行は薄い点、Prefab から伝播した変更は輪、帰属が未確認なら `?` を添える。ツールチップは `OverlayBadgeTooltip`。fileId の無いエンティティには描かず、`EnsureFileId` も呼ばない（表示が World を変えないため）。

## 9. テスト

[`SceneChangeOverlaySelfTest.cpp`](../../../../../src/Editor/ChangeTracking/SceneChangeOverlaySelfTest.cpp) が固定する: 木と検索の両経路でバッジが出る、OFF なら何も描かない、描画で `HashWorld`・エンティティ数・archetype 数が変わらない、Play 相当の 120 回の更新で表示の有無が結果を変えない。
ドラッグや改名の ImGui 操作を固定するテストは、このフォルダを参照するテストの中には見つからなかった。

## 10. 関連

- [README](README.md) / [Inspector](Inspector.md) / [Undo](../../Undo/README.md)
