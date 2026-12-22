# AI/BehaviorTreeEditModel — BT の編集モデル

| 項目 | 内容 |
|---|---|
| 対象ソース | [`BehaviorTreeEditModel.h`](../../../../../src/Editor/Windows/AI/BehaviorTreeEditModel.h) / [`.cpp`](../../../../../src/Editor/Windows/AI/BehaviorTreeEditModel.cpp) |
| 層 | Editor |
| 関連する仕様 | [ADR-025](../../../../adr/ADR-025-behavior-tree.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

編集中の木 1 本と、その木が使うブラックボード（BB）の作業用コピーを持つ。ノード、接続、パラメータ、BB のキーの操作、Undo、検査、保存を受け持つ。ImGui を使わないので、SelfTest から直接操作できる。

親子関係は `BtNodeDef::childIds` が正本である。`BehaviorTreeAsset` の導出値（children / parent / slot）は、保存のときに `BtLinkAsset` が作り直す。子の順序は x 座標の左からで、`Connect` と移動のたびに並べ直す。

## 2. 主なメンバー

| メンバー | 型 | 意味 |
|---|---|---|
| `asset_` | `BehaviorTreeAsset` | 編集中の木 |
| `board_` / `boardLoaded_` | `BlackboardAsset` / `bool` | BB の作業用コピー |
| `boardRegistered_` / `registered_` | `shared_ptr` | 読み込んだときの登録。同一性の比較で外部の変更を検出する |
| `savedBtJson_` / `savedBoardJson_` | `std::string` | 保存時点の JSON。`Dirty()` / `BoardDirty()` の比較元 |
| `undo_` / `redo_` | `deque<EditSnapshot>` | 履歴。上限 `kBtMaxUndoSteps` = 128 |
| `committed_` | `EditSnapshot` | 直前の操作が終わった時点の状態 |
| `gesture_` / `gesturePushed_` | `bool` | 複数の変更を 1 段にまとめているか |
| `revision_` | `uint64_t` | 変更のたびに増える番号 |
| `managedTasks_` | ポインタ | C# タスクの記述子。所有しない |
| `trees_` / `boards_` | ポインタ | 登録先。null 可 |

`EditSnapshot` は `asset`、`board`、`boardLoaded` を持つ。

レイアウトの定数（グラフ座標）:

| 定数 | 値 |
|---|---|
| `kBtNodeWidth` | 190 |
| `kBtNodeBodyHeight` | 50 |
| `kBtDecoratorBandHeight` | 20 |
| `kBtLayoutGapX` / `kBtLayoutGapY` | 36 / 56 |

箱の高さ（`NodeHeight`）は本体 + Decorator 数 × 帯の高さである。

## 3. 型の関係

```mermaid
classDiagram
    class BehaviorTreeEditModel {
        asset_
        board_
        undo_
        redo_
        Connect()
        Inspect()
        Save()
    }
    class EditSnapshot {
        asset
        board
        boardLoaded
    }
    class BtIssue {
        kind
        severity
        nodeId
    }
    BehaviorTreeEditModel *-- EditSnapshot
    BehaviorTreeEditModel ..> BtIssue : "Inspect が返す"
```

## 4. ノードと接続の操作

操作は、成功して内容が変わったら `Touch()` を呼んで `true` を返す。変化がなければ `false` で、履歴にも積まない。

| 関数 | 内容と拒否条件 |
|---|---|
| `AddNode(kind, x, y)` | id = 最大 + 1、種類表の既定値で作る。根が無ければ根にする。`kBtMaxNodes` なら -1 |
| `Connect(parent, child)` | 別の親があれば付け替える。下の条件で拒む |
| `Disconnect(child)` | 親から外す。親なしなら `false` |
| `Remove(id, mode)` | `WithDescendants` は子孫ごと。`KeepChildren` は子が親なしの根として残る。根を消すと `rootId = -1` |
| `SetRoot(id)` | 親を持たないノードだけ |
| `MoveNode` / `MoveSubtree` | 位置を書き、親の子の順を並べ直す。非有限値は拒む |

`Connect` が拒むのは次の場合である。

- どちらかが存在しない、同じノード、`child` が根
- `parent` の祖先に `child` がいる（循環）
- `parent` の子が `MaxChildren` に達している
- `DepthOf(parent) + 1 + HeightOf(child) >= kBtMaxDepth`

`MaxChildren` は `SubTree` で 0 を返す。取り込んだ部分木は実行用の木にだけ付くからである。無制限の種類は `kBtMaxNodes` を返す。

## 5. パラメータ、キー、Decorator

| 関数 | 内容 |
|---|---|
| `SetParam` | `NormalizeParam` で範囲に丸める。Float の非有限値と長すぎる String は拒む |
| `SetTaskField` | CppTask / CsTask の `fields`。数、真偽、短い文字列、要素 16 個以下の数値配列だけを受ける。件数は `kBtMaxTaskFieldEntries` まで |
| `SetCsTaskClass` | クラス名を変え、`keepFields` に無い名前の値を同じ 1 操作で消す |
| `SetKey` | BB のキー名。空 = 未指定。`kBbMaxNameBytes` を超えると拒む |
| `AddDecorator` | `kBtMaxDecoratorsPerNode` まで。キーを使う種類は BB の先頭キーで始め、BB にキーが無ければ -1 |
| `RemoveDecorator` / `MoveDecorator` / `SetDecoratorParam` / `SetDecoratorKey` | Decorator の操作。キーは空にできない |
| `SetBlackboard` | 使う BB を替え、作業用コピーを読み直す。ノードのキー名は消さない |

BB の操作（`AddBoardKey`、`RemoveBoardKey`、`RenameBoardKey`、`SetBoardKeyType`、`SetBoardKeyInitial`、`SetBoardKeyEventName`）は `board_` に掛かる。

- `RenameBoardKey` はノードと Decorator のキー参照も同じ操作で付け替える。
- `RemoveBoardKey` はノードのキー欄を未指定にする。Decorator のキーは空にできないので残り、検査が「無い」と出す。
- `SetBoardKeyType` は初期値を「なし」に戻す。
- Entity 型の初期値は拒む。アセットからエンティティを指せないからである。

## 6. Undo / Redo とジェスチャ

差分ではなく、状態全体のコピーを積む。JSON にしないのは、子が足りない `SimpleParallel` のような保存できない途中の状態も戻すためである（ヘッダのコメント）。

```mermaid
flowchart TD
    A["操作"] --> B["Touch"]
    B --> C{"ジェスチャ中?"}
    C -->|"いいえ"| D["committed_ を undo_ に積み<br>committed_ を更新"]
    C -->|"はい"| E{"このジェスチャで<br>積んだ?"}
    E -->|"まだ"| F["committed_ を積む"]
    E -->|"積んだ"| G["何も積まない"]
```

`EndGesture` は、積んでいれば `committed_` を今の状態にする。ジェスチャ中は `CanUndo()` / `CanRedo()` が `false` である。`Touch` は `redo_` を消す。保存しても履歴は消えない。`Load` と `Clear` で空になる。

## 7. BB と登録の同期

`SyncBoardWithRegistry` は窓が毎 Frame 呼ぶ。登録が差し替わっていて、ジェスチャ中でなく、BB に未保存の編集が無ければ、作業用コピーを読み直す。履歴には積まない。

## 8. 検査（`Inspect`）

ノード順に `BtIssue` を返す。保存は止めない。

| `BtIssueKind` | 条件 | 重さ |
|---|---|---|
| `ChildCount` | 子の数が種類の範囲外 | Error |
| `ParallelMainNotTask` | `SimpleParallel` の左の子が Task でない | Error |
| `LowerPriorityParent` | 親が Selector でないノードの LowerPriority / Both | Error |
| `SubTreeUnresolved` | 取り込む木が未指定、未登録、根なし | Warning |
| `SubTreeBoardMismatch` | 取り込む木の BB が違う | Error |
| `KeyUnset` / `KeyMissing` / `KeyTypeMismatch` | 必須キーが空、BB に無い名前、型違い | Error |
| `CSharpTask` | `CsTask`、または C# タスクを含む部分木の取り込み | Warning |
| `CSharpField` | `fields` の名前か型がクラスの記述子に合わない | Warning |

どのキー欄が必須かは `KeyRequired` が種類ごとに決める。`SetBlackboard` の source キーは `source` が Copy のときだけ必須、`SearchArea` は `usePrediction` で必須の欄が替わる。欄が受ける型は `KeyAccepts` が決める（例: `MoveTo` は Vector か Entity）。

`managedTasks_` が null（C# 未読込）のときは `CSharpField` を調べない。

## 9. 保存

`CheckSavable` は、子の数の範囲外（`ChildCount`）と、`BtLinkAsset` が拒む構造（`Structure`）だけを保存不可にする。

```mermaid
sequenceDiagram
    participant M as "EditModel"
    participant F as "ファイル"
    participant L as "BehaviorTreeLibrary"
    M->>M: "CheckSavable"
    M->>M: "BtLinkAsset (コピーに適用)"
    M->>F: "WriteFileReplacing"
    M->>L: "Register"
```

`WriteFileReplacing` は一時ファイルへ書いてから rename する。書き込みに失敗しても既存のファイルは残る。`Register` で、走っている木は次の tick に Abort して根からやり直す（spec 4.1.9 とコードのコメント）。

`SaveBoard` も同じ方法で `.bb.json` を書いて登録する。`CreateBoardFile` は空の BB を作って読み込み、GUID を返す。

`Load` は、全ノードが同じ位置の木（手書きの `.bt.json`）を `LayoutAll` で整列する。このとき `Dirty()` は `false` のままである。

## 10. 整列アルゴリズム（`LayoutAll`）

根の部分木、次に親のないノードの部分木を、順に左から並べる。

1. 子孫を含む幅を再帰で計算する。`max(kBtNodeWidth, 子の幅の和 + 間隔)`。
2. 親を幅の中央に、子の並びをその下の中央に置く。
3. 段ごとに箱の高さの最大を取り、段の上端を `前の段の上端 + 高さ + kBtLayoutGapY` にする。

孤立した部分木の間は `2 * kBtLayoutGapX` 空ける。

## 11. 前提と落とし穴

- `ParentOf` は全ノードの `childIds` を走査する。`DepthOf` はそれを繰り返すので、ノード数を大きくする変更では計算量に注意する。
- `savedBtJson_` との比較なので、Undo で保存時の内容へ戻ると `Dirty()` は `false` になる。

## 12. テスト

[`BehaviorTreeEditorSelfTest.cpp`](../../../../../src/Editor/SelfTest/BehaviorTreeEditorSelfTest.cpp)（スイート名 `behaviortreeeditor`）が固定している性質:

| 区分 | 性質 |
|---|---|
| 種類表 | 全ノード種類の全キー欄に選べる BB の型がある |
| 接続 | 根・循環・自分自身・上限・深さの拒否、子の順は x の左から |
| 削除 | 子を残す削除と子ごと削除、根を消すと根なし |
| 値 | 範囲への丸め、長すぎる文字列の拒否、Decorator の上限 |
| 保存 | 往復で位置・順序・値が戻る。拒んだ保存はファイルを 1 バイトも変えない |
| 整列 | 位置の無い木だけ整列し、箱が重ならない |
| Undo | 全部戻すと元のバイト列、ジェスチャは 1 段、128 段の上限、保存できない途中の状態も戻る |
| BB | 改名の参照追従、外部差し替えの取り込みと保護 |
| 検査 | 各 `BtIssueKind` の条件 |
| タスク | CppTask / CsTask の `fields` の保存と Undo |
