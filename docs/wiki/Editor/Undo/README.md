# Editor/Undo — Undo / Redo スタック

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Undo/`](../../../../src/Editor/Undo/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

エディタの Undo / Redo を 1 本のスタックで持つ。扱う対象は次の 3 種類である。

| 種類 | Undo / Redo の適用先 |
|---|---|
| シーン編集 | `Scene`（JSON の部分適用） |
| ファイル操作（`UndoFileOp`） | ディスク。実行部は `src/Editor/Asset/AssetOps.cpp` |
| アセット文書（`UndoDocOp`） | メモリ上の文書（Controller、Mixer、Feel、FxStack） |

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`UndoStack.h`](../../../../src/Editor/Undo/UndoStack.h) / [`.cpp`](../../../../src/Editor/Undo/UndoStack.cpp) | `UndoStack`、`UndoFileOp`、`UndoDocOp`、`ExecuteDocOp`、`DocUndoRecorder` |
| [`UndoSelfTest.h`](../../../../src/Editor/Undo/UndoSelfTest.h) / [`.cpp`](../../../../src/Editor/Undo/UndoSelfTest.cpp) | 回帰テスト |

## 3. 全体図

```mermaid
flowchart TD
    W["窓・ツール"] -->|"Begin / Capture / End"| S["UndoStack<br>undo_ と redo_"]
    A["AssetOps<br>地形ブラシ"] -->|"PushFileOp"| S
    D["DocUndoRecorder<br>AudioMixerWindow"] -->|"PushDocOp"| S
    L["LookSession"] -->|"AttachDocument"| S
    S -->|"シーン"| SC["SceneSerializer::ApplyPartial"]
    S -->|"ファイル"| F["ExecuteAssetFileOp"]
    S -->|"文書"| E["ExecuteDocOp"]
```

## 4. 主要な型

### 4.1 `UndoStack::Entry`

| メンバ | 意味 |
|---|---|
| `label` | メニューに出す名前 |
| `before` / `after` | 対象サブツリーの JSON 配列 |
| `createdIds` / `destroyedIds` | 生成・破棄された `fileId` |
| `selBefore` / `selAfter`、`primaryBefore` / `primaryAfter` | 選択の復元用 |
| `session` | 記録した Play セッション番号（0 は対象外） |
| `serial` | 状態 ID（未保存の判定用） |
| `fileOp` / `docOp` | ファイル操作・文書のエントリ（`kind` が `None` でないとき有効） |
| `attachedDoc` | シーン編集に添えた文書 |

### 4.2 `UndoStack` のメンバ

| メンバ | 意味 |
|---|---|
| `undo_` / `redo_` | エントリの列。末尾が次の対象。件数の上限はない |
| `recording_` / `pending_` | 記録中のエントリ。同時に 1 つだけ |
| `sessionCounter_` / `currentSession_` | Play セッションの採番 |
| `serialCounter_` / `baseSerial_` | 状態 ID の採番と、スタックが空のときの ID |
| `prefabs_` | プレハブ override の記録用。未設定なら記録を飛ばす |
| `fileOpCtx_` | ファイル・文書エントリの実行用。`EditorApp` が毎フレーム設定する |

### 4.3 `UndoFileOp::Kind`

| 値 | Undo | Redo |
|---|---|---|
| `Relocate` | `pathB` → `pathA` | `pathA` → `pathB` |
| `Duplicate` | `pathB` をごみ箱へ | `pathA` から再複製 |
| `Create` | `pathB` をごみ箱へ | `bytes` を書き戻す。フォルダは作り直す |
| `TerrainPaint` | 矩形パッチの before を当てる | after を当てる |

対象が無い、または行き先が塞がっているときは、WARN を出して何もしない。

## 5. 主要な関数

### 5.1 シーン編集の記録

`BeginRecord` → `CaptureBefore` → 編集 → `CaptureAfter` → `EndRecord` の順に呼ぶ。`Begin` と `End` は複数フレームに跨いでよい。ドラッグ操作が 1 エントリになる。

- エンティティは `fileId` で識別する。Play / Stop や復元で `EntityID` が変わっても追える。
- `CaptureBefore` / `CaptureAfter` は、指定エンティティと子孫を丸ごと JSON にする。
- `CaptureAfter` は、JSON 化の前に `Prefab::RecordOverridesSubtree` を呼ぶ。エディタの編集経路はすべてここを通る。各編集箇所に記録を置くと漏れが出て、次のロードで上書きがベース値に戻るためである（ソースコメント）。
- `EndRecord` は、`after` だけにある `fileId` を `createdIds`、`before` だけにあるものを `destroyedIds` にする。生成・破棄がなく、`before == after` で、添付文書もなければ積まない。積むと `redo_` は消える。
- 削除は `CaptureBefore` だけを呼べばよい（`CaptureAfter` が無いので破棄扱い）。

`Record(label, scene, selection, fids, structural, edit)` は、1 フレームで終わる編集をまとめるテンプレートである。コンポーネントの追加・削除や親子付けをするときは `StructuralChanges::Apply` を指定する。指定しないと追加分が `after` に写らない。

### 5.2 `Undo` / `Redo`

```mermaid
flowchart TD
    P["末尾のエントリを取り出す"] --> K{"種類"}
    K -->|"fileOp"| F["ExecuteAssetFileOp"]
    K -->|"docOp"| D["ExecuteDocOp"]
    K -->|"シーン"| S1["生成分または破棄分を DestroyEntity"]
    S1 --> S2["ApplyStructuralChanges"]
    S2 --> S3["ApplyPartial と選択の復元"]
    S3 --> S4["attachedDoc があれば ExecuteDocOp"]
    F --> M["反対側のスタックへ積む"]
    D --> M
    S4 --> M
```

ファイル・文書の適用に失敗しても、エントリは反対側へ移す。同じエントリで Ctrl+Z が止まらないようにするためである。

`ApplyPartial` は `removeHiddenMissing = true` で呼ぶ。JSON に無い隠しコンポーネント（プレハブタグ）を消すためである。

呼び出し元は `EditorApp` の編集メニューとショートカットである。どちらも `PlayState::Editing` のときだけ効く。ショートカットは `GitTransaction` と復元の実行中も止める。

### 5.3 `ExecuteDocOp`

| `Kind` | 戻し方 |
|---|---|
| `Controller` | `ControllerLibrary::FromJson` で中身を戻す。`hash`、`name`、`path` は保つ |
| `Mixer` | バス構成が同じなら setter で値だけ戻す。違えば `ApplyMixer` |
| `Feel` | `FeelPreset::desc` だけを戻す |
| `FxStack` | `SetDocument` で文書を戻す。未保存のままになる |

`Mixer` で分けるのは、`ApplyMixer` が次の `Update` でバスグラフを作り直し、再生中の音をすべて止めるためである。

### 5.4 `DocUndoRecorder::Observe`

ImGui の窓が毎フレーム、編集前の JSON（`pre`）と編集後の JSON（`post`）を渡す。

1. 変化があれば、最初の `pre` を `before` に覚える。
2. `anyItemActive` の間は積まない。
3. 操作が離れたフレームで `PushDocOp` する。元の値に戻っていれば捨てる。

文書（`docHash`）が切り替わると、覚えていた分は捨てる。

## 6. 未保存の判定（`StateSerial`）

`StateSerial()` は、`undo_` の末尾の `serial`（空なら `baseSerial_`）を返す。`EditorApp` は保存・ロード成功時の値を `savedStateSerial_` に覚え、違えば未保存とみなす。Undo で保存時点まで戻ると値も一致する。

- `PushFileOp` と `PushDocOp` は現在の値を引き継ぐ。シーンは変わらないためである。
- `ClearAll` は `baseSerial_` を新しい番号にする。過去の値と重ならない。

## 7. Play セッションとアクタ編集

- ツールバーの Play で `BeginPlaySession`、Stop で `EndPlaySession` を呼ぶ。Play 中に積んだシーン編集は破棄する。`session` が 0 のファイル・文書エントリは残る。
- アクタ（プレハブ）編集を開くと、`EditorApp` は `undo_` を退避して新しい `UndoStack` に差し替える。閉じると戻す。

## 8. 前提と落とし穴

- 記録は入れ子にできない。`BeginRecord` は記録中のエントリを上書きする。
- `SetFileOpContext` していないと、ファイル・文書の Undo は WARN だけで何もしない。
- 生成 → Undo → Redo では `EntityID` の generation が変わる。この操作は `HashWorld` の一致を保証しない。
- 次の 2 点はコードから読み取った推定で、実機では確かめていない。
  - Play 中にシーンを編集してからファイル・文書の操作をすると、そのエントリは Play 中のシーン編集の `serial` を引き継ぐ。Stop 後もこのエントリが残るので、シーンが戻っていても未保存と判定されうる。
  - `--autoplay` 経由の Play は `BeginPlaySession` を呼ばない。この状態で Stop を押すと `currentSession_` が 0 のまま `EndPlaySession` が動き、`session` 0 のエントリ（ファイル・文書の操作）も消える。

## 9. テスト

[`UndoSelfTest.cpp`](../../../../src/Editor/Undo/UndoSelfTest.cpp) の `RunUndoSelfTest()`。

| 区分 | 固定している性質 |
|---|---|
| Phase 1 | 生成・破棄を含まない編集は、全 Undo で `HashWorld` が初期値、全 Redo で編集後の値に戻る |
| Phase 2 | 生成・破棄（サブツリーと親子）の往復を構造と値で確かめる |
| Phase 4 | `StateSerial` の clean / dirty と `ClearAll` |
| Phase 4（M40a） | 複数選択の一括編集が 1 エントリになる |
| Phase 5 | コンポーネントのコピー・貼り付けの往復と、欠けたキーの扱い |
| Phase 6 | `Record` の値編集とコンポーネント追加 |
| 文書（M93f / M94e） | `DocUndoRecorder` の畳み込み、Controller と Feel の往復、消えた文書でも redo へ移る |

## 10. 関連

- [../Project/README.md](../Project/README.md)
- [../SourceControl/README.md](../SourceControl/README.md)
