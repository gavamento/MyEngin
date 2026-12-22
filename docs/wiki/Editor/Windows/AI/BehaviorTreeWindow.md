# AI/BehaviorTreeWindow — BT グラフエディタの窓

| 項目 | 内容 |
|---|---|
| 対象ソース | [`BehaviorTreeWindow.h`](../../../../../src/Editor/Windows/AI/BehaviorTreeWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/AI/BehaviorTreeWindow.cpp) |
| 層 | Editor |
| 関連する仕様 | [ADR-025](../../../../adr/ADR-025-behavior-tree.md) |
| 確認したコミット | `2863e97` |

## 1. 役割と画面

`open` の既定は `false`。Window メニュー、または `.bt.json` のダブルクリック（`OpenAsset`）で開く。

```mermaid
flowchart TD
    W["OnImGui"] --> T["DrawToolbar"]
    W --> L["DrawLeftPanel<br>パレットと欄"]
    W --> B["DrawLiveBar"]
    W --> C["DrawCanvas"]
    W --> I["DrawIssuePanel"]
    W --> M["DrawUnsavedModal"]
```

## 2. 主な型とメンバー

| 型 | 内容 |
|---|---|
| `CanvasView` | `min`、`size`、`pan`、`zoom`。`ToScreen` / `ToGraph` / `RectOf`。描画、当たり判定、ライブ表示が同じ変換を使う |
| `LiveView` | 1 Frame ぶんの実行状態の読み値（実行中ノード、直前の Abort、BB の値） |
| `Hit` | カーソル下のノードと、出力の点かどうか |
| `CanvasStyle` | ズームと文字サイズから作る色と寸法 |

| メンバー | 意味 |
|---|---|
| `model_` | 編集モデル |
| `selected_` / `dragNode_` / `contextNode_` | ノード id。-1 = 無し |
| `drag_` | `None` / `Pan` / `Node` / `Connect` |
| `gestureOwner_` | まとめ中の操作の持ち主。`Canvas` か `Widget` |
| `issues_` / `issueSeverityOfNode_` / `issuesRevision_` | 検査結果のキャッシュ |
| `textSlot_` / `textBuf_` | 確定前の文字列 |
| `pendingGuid_` / `openModal_` | 未保存確認のあとに開く木 |
| `tasks_` / `managedTasks_` | C++ タスクの登録表と C# タスクの記述子。毎 Frame 取り直す |

定数（`.cpp`）: `kMinZoom` 0.25、`kMaxZoom` 2.0、`kZoomStep` 1.1、`kPinHitRadius` 9 px、`kNodeDragThreshold` 3 px、`kIssueRefreshFrames` 30、`kMinTextPixels` 7、`kAbortFadeTicks` 30 tick。

## 3. 木を開く・保存する

| 関数 | 処理 |
|---|---|
| `OpenAsset(path)` | 未登録なら `LoadFromFile`。登録済みは読み直さない（`Register` し直すと走っている木がやり直しになる） |
| `RequestOpen(guid)` | 同じ木なら何もしない。未保存（BT か BB）なら確認モーダル |
| `OpenGuid(guid)` | `GetShared` → `model_.Load`、選択と表示の状態を初期化し、全体表示を予約する |
| `ReloadFromRegistry()` | 登録が差し替わり、BT に未保存の編集が無ければ読み直す |
| `DoSave()` / `DoSaveBoard()` | モデルの保存を呼び、結果を `status_` に出す。成功すれば `scmhint::Changed` |
| `HasUnsavedChanges()` | `model_.Dirty()` か `BoardDirty()`。git 操作のゲートが使う |

BT と BB は別々に保存する。ツールバーの Save は BT、BB の欄の Save Board は BB である。BT に未保存の編集があり、登録が別の経路で差し替わっていると、警告（`Bt_ExternalChange`）を出す。

## 4. キャンバスの操作

| 操作 | 動作 |
|---|---|
| ホイール | ズーム。カーソル下のグラフ座標を固定する |
| 中ボタンドラッグ、Space + 左ドラッグ | 移動 |
| ノードを左ドラッグ | `MoveSubtree`（子孫も動く） |
| 下の点からドラッグ | 離した先のノードへ `Connect` |
| 右クリック | ノードのメニュー（切断、根にする、削除）か、追加メニュー |
| パレットをクリック / ドロップ | ノードを追加する |
| Delete / Shift+Delete | 子を残して削除 / 子ごと削除 |
| Ctrl+Z、Ctrl+Y、Ctrl+Shift+Z | Undo / Redo |

窓にフォーカスがある間は `ImGui::SetKeyOwner` で Delete、Z、Y を握り、エディタ全体のショートカットがシーンを操作しないようにする。Ctrl+S は握らない。

`HitTest` は先に出力の点、次に箱を調べる。どちらもノード配列の逆順（後に描いた方が先）である。

## 5. 編集とジェスチャ

```mermaid
stateDiagram-v2
    [*] --> None
    None --> Canvas: ノードを押す
    Canvas --> None: ボタンを離す
    None --> Widget: 欄の値が変わる
    Widget --> None: 操作中の項目が無くなる
```

欄の編集は `CommitEdit` を通す。最初の変更で `BeginGesture` し、`FinishWidgetGesture` が `IsAnyItemActive()` が偽の Frame で `EndGesture` する。文字欄（BB のキー名、eventName）は `DrawCommitText` が確定まで `textBuf_` に持ち、入力途中の文字列を操作にしない。コンボやボタンの操作は 1 回で 1 段になる。

## 6. 左の欄

- **パレット**: 種類表（`BtNodeTypeOf`）を分類ごとに並べる。種類を足すと窓を変えなくても出る。
- **木の設定**: ノード数、根、使う BB。
- **BB の欄**: 新規作成、保存、キーの追加と編集。実行中は現在値を併記する。`CreateBoard` は木と同じフォルダに `MakeUniqueAssetPath` で `.bb.json` を作る。作ったファイルは Undo で消えない。
- **ノードの欄**: キー、パラメータ、タスクのフィールド、Decorator。

パラメータの欄は `BtParamDesc` の型から `DrawParam` が作る。`vectorX` / `vectorY` / `vectorZ` は 1 つの 3 要素欄にする。Guid は名前が `tree` なら木の一覧（自分自身を除く）、`navFilter` ならナビフィルタの一覧、それ以外は 16 進の入力にする。

CppTask のフィールドは、`BtTaskInitState` で状態を作って欄を描き、変わった欄だけ `BtTaskReadField` で JSON にして書く。CsTask のフィールドは C# の記述子から作り、値が無いか型が合わなければ既定値を表示する。

`BlackboardCondition` は、比べるキーが Float なら `floatValue`、それ以外は `intValue` の欄を出す。`IsSet` / `IsNotSet` はどちらも出さない。

## 7. 検査の表示

`RefreshIssues` は、初回、`Revision()` の変化、30 Frame ごとに `Inspect` を呼ぶ。定期的に呼ぶのは、取り込む木の登録が外で変わる場合に追従するためである。ノードには赤（Error）か橙（Warning）の枠を重ね、下の一覧をクリックすると `FocusNode` で中央に持ってくる。

## 8. ライブ表示

`RefreshLive` は毎 Frame、選択エンティティの `BehaviorTreeComponent` と `BehaviorTreeSystem::FindInstance` を読み直す。巻き戻した tick でも、復元された状態がそのまま引ける。

```mermaid
flowchart TD
    A["選択エンティティ"] --> B["FindInstance"]
    B --> C["ActiveNodeIndices"]
    C --> D["元の木の GUID と id へ戻す"]
    D --> E["実行中ノードを緑枠"]
    B --> F["lastAbort"]
    F --> G["30 tick で薄れる橙の矢印"]
    B --> H["BB の現在値"]
```

SubTree の展開で実行木の id は振り直されるので、`OriginTreeOf` / `OriginIdOf` / `DisplayedIdOf` で表示中の木の id に戻す。表示中の木がそのエンティティの木でも部分木でもなければ、開くボタンを出す。BB の値は、実行中の BB と表示中の BB のハッシュが同じで、キーの名前と型が合うものだけを出す。

## 9. 前提と落とし穴

- 窓は実行状態を持たず、シーンも書き換えない。
- 欄の描画中に操作すると `model_` 内の配列が組み替わる。`DrawNodeProperties` はタスク欄のあとで `FindNode` し直し、`DrawBoardKey` はキーを値でコピーする。
- 保存すると走っている木がやり直しになる。
- **BB だけ未保存のときの読み直し。** `ReloadFromRegistry` は BT の `Dirty()` しか見ない。`.bt.json` が外で差し替わると `model_.Load` が BB も登録内容から読み直すので、BB の未保存の編集が失われる（コードを読んで確認。実機では未確認）。

## 10. テスト

窓そのものの SelfTest は無い。操作の結果は [BehaviorTreeEditModel.md](BehaviorTreeEditModel.md) のテストがモデル側で固定している。ADR-025 は、画面の実操作の目視確認を `docs/test_checklists.md` の項目としている。
