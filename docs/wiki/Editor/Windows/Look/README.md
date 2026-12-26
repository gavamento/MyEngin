# Editor/Windows/Look — ルック窓

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Windows/Look/`](../../../../../src/Editor/Windows/Look/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6.16、[ADR-043](../../../../adr/ADR-043-look-window.md)、[look-window-shaders.md](../../../../look-window-shaders.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

シーンの見た目（ルック）を、本物のデータを書き換えずに試し、比べ、適用する窓。扱うものは次の 3 つ。

- カメラの `CameraPostFxComponent` にある組み込みポスト
- カメラが参照する `*.fxstack.json` の `post` 行（自作と標準のポスト）
- 同じファイルの `surface` 行（全体 / タグ / 描画グループ単位の表面の上書き）

対象は「ルック対象カメラ」1 台で、Game ビューが描くカメラと同じ規則で選ぶ。

受け持たないもの。

- fxstack の読み書き、描画への反映 → [Renderer/PostFx](../../../Engine/Renderer/PostFx/README.md)、[fxstack とユーザーポスト](../../../Engine/Renderer/PostFx/fxstackとユーザーポスト.md)
- `LookOverride` を受けて描く側 → [設定と統計とルック](../../../Engine/Engine/Rendering/設定と統計とルック.md)
- compute 行と未知の `kind` の行の編集（件数だけ表示して保持する。編集は Inspector）

## 2. 構成ファイル

| ファイル | 役割 | ページ |
|---|---|---|
| [`LookSession.h`](../../../../../src/Editor/Windows/Look/LookSession.h) / [`.cpp`](../../../../../src/Editor/Windows/Look/LookSession.cpp) | 試し、適用、戻す、グループ割当、保存の補助。ImGui に依存しない | [LookSession.md](LookSession.md) |
| [`LookWindow.h`](../../../../../src/Editor/Windows/Look/LookWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Look/LookWindow.cpp) | 窓の描画。操作は `LookSession` に渡す | [LookWindow.md](LookWindow.md) |
| [`LookLibrary.h`](../../../../../src/Editor/Windows/Look/LookLibrary.h) / [`.cpp`](../../../../../src/Editor/Windows/Look/LookLibrary.cpp) | ライブラリの表、複製して自作にする、表示用の文字列 | [LookWindow.md](LookWindow.md) |
| [`LookLibraryStandard.cpp`](../../../../../src/Editor/Windows/Look/LookLibraryStandard.cpp) | 標準シェーダー（表面 9、ポスト 12）の登録 | [LookWindow.md](LookWindow.md) |
| [`LookSelfTest.h`](../../../../../src/Editor/Windows/Look/LookSelfTest.h) / [`.cpp`](../../../../../src/Editor/Windows/Look/LookSelfTest.cpp) | 回帰テスト | このページ |

## 3. 全体図

```mermaid
flowchart LR
    APP["EditorApp"]
    WIN["LookWindow<br>ImGui"]
    LIB["LookLibrary"]
    SES["LookSession<br>applied_ / trial_ / base_"]
    WORLD["カメラの<br>CameraPostFxComponent"]
    DOC["FxStackLibrary<br>fxstack 文書"]
    UNDO["UndoStack"]
    GV["GameViewWindow<br>SceneView"]
    APP -->|"Update / OnImGui"| WIN
    WIN --> LIB
    WIN -->|"操作"| SES
    SES -->|"読む"| WORLD
    SES -->|"読む"| DOC
    SES -->|"Apply"| UNDO
    UNDO --> WORLD
    UNDO --> DOC
    APP -->|"RenderOverride"| GV
```

## 4. 試し・適用・保存の関係

```mermaid
stateDiagram-v2
    state "試し = 適用中" as Same
    state "試しに変更あり" as Edited
    state "切り離し" as Detached
    state "適用済み・未保存" as Dirty
    [*] --> Same
    Same --> Edited: 窓で操作
    Edited --> Same: 戻す
    Edited --> Detached: 対象カメラが変わる
    Detached --> Edited: 元のカメラが戻る
    Detached --> Same: 戻す
    Edited --> Dirty: 適用（Undo 1 件）
    Dirty --> Same: 保存
    Dirty --> Edited: 窓で操作
```

| 段階 | どこにあるか | Undo | ファイル |
|---|---|---|---|
| 試し | `LookSession::trial_` | 積まない | 書かない |
| 適用 | カメラのコンポーネントと `FxStackLibrary` のメモリ | 1 件 | 書かない |
| 保存 | `*.scene.json` と `*.fxstack.json` | — | 書く |

適用のたびにファイルを書かない理由は、Undo と二重管理になり「保存せず閉じたのに fxstack だけ変わる」が起きるからである（ADR-043 §7）。

## 5. 呼び出し元（EditorApp）

| 呼び出し | 場面 |
|---|---|
| `LookWindow::Update` / `OnImGui` | 毎フレーム。アクター編集中は `Update` が `LookSession` を更新しない |
| `RenderOverride` → `GameViewWindow::SetLook` | 窓が開いていてアクター編集中でないとき。比較の on / off も渡す |
| `SceneOverride` → Scene ビューの `SetLook` | `EditorSettings::lookInSceneView` が on のとき |
| `LookSession::SaveDirtyDocuments` | シーン保存の最初。1 つでも失敗したらシーンも書かない |
| `RetargetNewDocuments` | 名前を付けて保存 |
| `DiscardDirtyDocuments` / `Reset` | シーンの新規作成と読み込み |
| `DrawLookConfirmModal` | 未適用の試しがある状態でシーン切替や終了をするとき、適用 / 破棄 / キャンセルを聞く |

`LookSession` の静的関数 `HasDirtyDocuments` などはセッションの状態に依らない。`FormatScopeLabel` は Inspector の fxstack 一覧も使う。

## 6. 前提と落とし穴

- すべてメインスレッド専用。
- ルックは描画だけに効く。`RenderGroupComponent` は `kComponentNoHash` で、ワールドハッシュとリプレイに入らない（ADR-043）。
- 同じ fxstack を複数のシーンが参照していれば、保存はすべてに効く（ADR-043「制限」）。
- 適用は試しの `CameraPostFxComponent` を丸ごと書く。試しの開始後に Inspector で変えた値は、適用で上書きされる。窓は「外で変わった」の帯を出すが、自動では合成しない。

## 7. テスト

[`LookSelfTest.cpp`](../../../../../src/Editor/Windows/Look/LookSelfTest.cpp) の `RunLookSelfTest`（スイート名 `look`、Fast 層）。ImGui も D3D も使わず、一時フォルダの資産で `LookSession` と純関数を通す。

| 固定している性質 |
|---|
| 変更が無ければ `RenderOverride` は null。変更のたびに `TrialRevision` が進む |
| 強さ 0 が OFF の効果は、ON に戻すと直前の値になる |
| 行の追加、並べ替え、複製（id が別になる）、範囲の指定、`Revert` |
| 適用は Undo 1 件。Undo / Redo でカメラと文書の両方が戻る。`.meta` は保存まで書かない |
| 外で適用中が変わると `BaseChanged`。Play 中の適用は拒否 |
| `CameraPostFx` の無いカメラへの適用と Undo |
| 新規 fxstack の名前と GUID が、未保存シーン、名前を付けて保存、2 つ目のシーンで衝突しない |
| グループ割当は Undo 1 件。全ビット 0 でコンポーネントを外す |
| 複製して自作にする（一意名、索引の更新、値の保持）と、境界の余白の既定と提案 |
| 対象カメラの入れ替えと消失（切り離し） |
| 比較の分割位置の計算、Game ビューのマウス領域、統計の新しさ判定、Scene ビューへ渡す重ね |
| `EditorSettings` の関連キーの既定値と往復、Game ビューの解像度プリセット |

`EditorSettings` と Game ビューのテストもこのファイルに含まれる。

## 8. 関連

- [LookSession.md](LookSession.md)、[LookWindow.md](LookWindow.md)
- [ADR-043](../../../../adr/ADR-043-look-window.md)、[look-window-shaders.md](../../../../look-window-shaders.md)
- [Editor/App](../../App/README.md)、[Renderer/Shader](../../../Engine/Renderer/Shader/README.md)
