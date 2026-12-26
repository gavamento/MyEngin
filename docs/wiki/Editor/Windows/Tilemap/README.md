# Editor/Windows/Tilemap — タイルパレット窓

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Windows/Tilemap/`](../../../../../src/Editor/Windows/Tilemap/) |
| 層 | Editor |
| 関連する仕様 | [ADR-033](../../../../adr/ADR-033-2d-lane.md)（2D レーン） |
| 確認したコミット | `2863e97` |

## 1. 役割

シーン内の Tilemap エンティティを 1 つ対象にして、その `.tilemap.json` と、参照先の `.tilepalette.json` を編集する窓。次を受け持つ。

- ツール（選択 / ブラシ / 消去 / 塗り潰し / 矩形 / ピック）による塗り。塗る操作は Scene View の 2D モードのドラッグで行う
- レイヤーの追加・削除・並べ替え・設定
- パレットのタイルの追加・削除・設定（衝突、一方通行、HP、破壊、ルール、アニメ）
- 独自の Undo と、未保存の確認

次は受け持たない。

- 資産の型と JSON の読み書き、登録表 → [Engine/Tilemap/TilemapAssets.md](../../../Engine/Engine/Tilemap/TilemapAssets.md)
- 実効セル・衝突・実行中の書き換え → [Engine/Tilemap/](../../../Engine/Engine/Tilemap/README.md)
- Scene View のマウス位置からセルへの変換と枠の描画 → `SceneViewWindow::HandleTilePaint`
- スプライトのサムネイルと選択 UI → [Animation/](../Animation/README.md) の `SpriteAnimEditor`

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`TilemapEditModel.h`](../../../../../src/Editor/Windows/Tilemap/TilemapEditModel.h) / [`.cpp`](../../../../../src/Editor/Windows/Tilemap/TilemapEditModel.cpp) | マップの編集モデル。塗りの処理と Undo。ImGui に依存しない |
| [`TilePaletteEditModel.h`](../../../../../src/Editor/Windows/Tilemap/TilePaletteEditModel.h) / [`.cpp`](../../../../../src/Editor/Windows/Tilemap/TilePaletteEditModel.cpp) | パレットの編集モデルと Undo |
| [`TilePaletteWindow.h`](../../../../../src/Editor/Windows/Tilemap/TilePaletteWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Tilemap/TilePaletteWindow.cpp) | 窓。対象の選択、入力、ライブ反映、保存 |
| [`TileAssetEditUi.h`](../../../../../src/Editor/Windows/Tilemap/TileAssetEditUi.h) / [`.cpp`](../../../../../src/Editor/Windows/Tilemap/TileAssetEditUi.cpp) | 窓の下半分の描画関数（レイヤー欄、パレット欄、タイル設定） |

## 3. 全体図

```mermaid
flowchart LR
    SV["SceneViewWindow::<br>HandleTilePaint"] -->|"TileSceneInput"| Win["TilePaletteWindow"]
    Win -->|"TileSceneOverlay"| SV
    UI["tileui の描画関数"] --> MM["TilemapEditModel"]
    UI --> PM["TilePaletteEditModel"]
    Win --> UI
    Win --> MM
    Win --> PM
    MM <-->|"SyncLive"| ML["TilemapLibrary"]
    PM <-->|"SyncPaletteLive"| PL["TilePaletteLibrary"]
    Win -->|"Ctrl+S"| File[".tilemap.json<br>.tilepalette.json"]
```

窓は資産のコピーをモデルに持ち、コピーを編集する。編集結果はファイルを書かずに `TilemapLibrary` / `TilePaletteLibrary` へ登録するので、描画にはすぐ反映される。ファイルへの書き込みは保存操作のときだけ行う。

## 4. 主要な型

### 4.1 `TilemapEditModel`

| メンバー | 型 | 意味 |
|---|---|---|
| `loaded_` | `bool` | 資産を読み込んでいるか |
| `asset_` | `TilemapAsset` | 編集中のコピー |
| `saved_` | `std::vector<TilemapLayer>` | 最後に読み込んだ、または保存したレイヤー |
| `undo_` / `redo_` | `std::deque<Step>` | 履歴。`Step` はセル差分か、レイヤー配列の前後 |
| `gesture_` / `gesturePushed_` | `bool` | ドラッグ中か。このドラッグで段を積んだか |
| `revision_` | `uint64_t` | 内容が変わるたびに増える番号 |
| `dirtyRevision_` / `dirtyCache_` | `uint64_t` / `bool` | `Dirty()` の結果のキャッシュ |
| `hasSelection_` / `selection_` | `bool` / `tileedit::CellRect` | Select ツールの選択矩形 |

定数:

| 名前 | 値 | 意味 |
|---|---|---|
| `kMaxUndo` | 128 | 履歴の段数の上限。超えた分は古いものから捨てる |
| `kMaxFloodCells` | 65536 | 塗り潰し 1 回で書けるセル数 |
| `kMaxRectCells` | 1 << 18（262144） | 矩形 1 回で書けるセル数 |

編集関数は `tileedit::EditResult` を返す。`Changed`（書き換えた）、`NoChange`（同じ値）、`TooLarge`（上限超え。何も書かない）、`Invalid`（範囲外か未ロード）の 4 つ。

`Step` の種類は `layerOp` で分かれる。

- セルの編集: `cells` に `CellEdit{ layer, x, y, before, after }` を積む。
- レイヤーの操作: `beforeLayers` と `afterLayers` にレイヤー配列全体を持つ。添字がずれる操作を差分で表さないためである。

### 4.2 `TilePaletteEditModel`

パレットは小さな表なので、差分を取らず `tiles` 配列の前後をそのまま `Step{ before, after }` に積む（ヘッダのコメント）。`kMaxUndo` は 128。`revision_`、`saved_`、ジェスチャの扱いは `TilemapEditModel` と同じ。

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `AddTile(name, sprite, outId)` | `TilePalette::Add` で id = 最大 + 1 の 1 種を足す → id が尽きていたら `false` |
| `AddTiles(entries)` | 複数をまとめて足し、Undo は 1 段。足せた数を返す |
| `RemoveTile(id)` | 消し、他のタイルの `destroyedTile` が指していたら 0 にする。マップのセルに残る id は消さない |
| `SetTile(def)` | 同じ id を差し替え、`TilePaletteLibrary::Sanitize` で範囲に丸める。丸めた結果が変化なしなら `false` |

### 4.3 `TilePaletteWindow`

| メンバー | 型 | 意味 |
|---|---|---|
| `open` | `bool` | 窓の表示 |
| `model_` / `paletteModel_` | 編集モデル | マップとパレット。パレットが無ければ未ロード |
| `targets_` | `std::vector<TargetEntry>` | シーン内の Tilemap エンティティ（`fileId`、資産ハッシュ、表示名） |
| `targetFid_` | `uint64_t` | 編集対象の fileId。0 = 無し |
| `syncedRevision_` / `syncedEpoch_` | `uint64_t` | 最後に `TilemapLibrary` と揃えたときのモデルの番号と登録表の版 |
| `syncedPaletteRevision_` / `syncedPaletteEpoch_` | `uint64_t` | 同じくパレット側 |
| `seenMapRevision_` / `seenPaletteRevision_` / `lastEditPalette_` | | どちらを最後に編集したか |
| `tool_` / `layer_` | `tileedit::Tool` / `int` | 現在のツールとレイヤー添字 |
| `brushTile_` | `uint32_t` | 塗るタイル id。0 = 未選択 |
| `flipX_` / `flipY_` / `rotation_` | | ブラシの反転と回転（90 度の個数） |
| `sceneEdit_` | `bool` | Scene View のクリックを塗りに使うか |
| `stroking_` / `anchorX_` / `anchorY_` / `lastX_` / `lastY_` | | ドラッグの状態。開始セルと直前のセル |
| `deleteClaimFrame_` | `int` | Delete キーを使える状態だった最後の ImGui フレーム |
| `pendingFid_` / `modalRequest_` | | 未保存確認のあとに切り替える対象 |

Scene View との受け渡しは 2 つの構造体で行う。

- `TileSceneInput`: `hasCell`、`cellX` / `cellY`、`hovered`、`pressed`、`down`、`released`
- `TileSceneOverlay`: カーソルのセル、ドラッグ中の矩形、確定した選択矩形

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `OnImGui(ctx, selection)` | 入力の途切れたドラッグを閉じる → `SyncLive` / `SyncPaletteLive` / `TrackLastEdited` → 窓の描画 | `EditorApp` |
| `OpenForEntity(ctx, fid)` | 窓を開き、対象を切り替える | `EditorApp`（Inspector の Open Tile Palette） |
| `RequestTarget(ctx, fid)` | 同じ資産なら対象だけ替える。未保存なら確認モーダル。それ以外は `LoadTarget` | 対象コンボ、`OnImGui` |
| `OnSceneInput(in)` | カーソル更新、ツールキー、ストロークの開始・継続・終了 | `SceneViewWindow::HandleTilePaint` |
| `SceneOverlay()` | 現在の状態から描く枠を返す | 同上 |
| `SceneEditActive()` | `open`、モデル読み込み済み、Play 中でない、対象あり、`sceneEdit_` の全部 | 同上 |
| `ClaimsDeleteKey()` | Select ツールで選択があり、直近 1 フレーム以内に窓か Scene View が使える状態だったか | `EditorApp` のグローバル Delete |
| `HasUnsavedChanges()` | どちらかのモデルが `Dirty()` | `EditorApp` の未保存一覧 |

`RequestTarget` の対象が無いとき、`OnImGui` は選択中のエンティティ（`selection.primary`）を自動で対象にする。`CollectTargets` は `TilemapComponent` を持つアーキタイプを走査し、表示名と fileId の順に並べる。

## 6. 処理の流れ

### 6.1 ドラッグで塗る

```mermaid
sequenceDiagram
    participant SV as "SceneViewWindow"
    participant W as "TilePaletteWindow"
    participant M as "TilemapEditModel"
    SV->>W: "OnSceneInput(pressed)"
    W->>M: "BeginGesture()"
    W->>M: "PaintCell(最初のセル)"
    loop "ボタンを押している間"
        SV->>W: "OnSceneInput(down)"
        W->>M: "PaintCell(直前から今までの各セル)"
    end
    SV->>W: "OnSceneInput(released)"
    W->>M: "EndGesture()"
```

ツールごとの違いは次のとおり。

| ツール（キー） | 押した瞬間 | ドラッグ中 | 離した瞬間 |
|---|---|---|---|
| Brush（B） | `BeginGesture` と 1 セル塗り | 線を塗る | `EndGesture` |
| Erase（D） | 同上（値 0） | 同上 | 同上 |
| Fill（G） | `FloodFill` | なし | なし |
| Rect（U） | 開始点を記録 | 枠の表示 | `FillRect` |
| Select（S） | 開始点を記録 | 枠の表示 | `SelectRect` |
| Pick（I） | セルの id・反転・回転をブラシに取り込み、Brush に戻る | なし | なし |

塗る値は `tilecell::Make(brushTile_, flipX_, flipY_, rotation_)`。ドラッグ中は `SetTool` が何もしない。途中で道具を替えると Undo の 1 段が壊れるためである。

Scene View 側は、カーソルのレイと Tilemap の原点の z 平面の交点を求め、`TilemapSystem::WorldToCell` でセルにする。セル座標が `kCellCoordMin`〜`kCellCoordMax` の外のときは、`int32_t` への変換が未定義にならないよう先に `double` で範囲を調べて `hasCell` を立てない。

### 6.2 ライブ反映と外部変更の取り込み

`SyncLive` は `OnImGui` のたびに、モデルの `Revision()` と `TilemapLibrary::Epoch()` を前回値と比べる。

```mermaid
flowchart TD
    A["SyncLive"] --> B{"どちらかが変わった?"}
    B -->|"いいえ"| Z["何もしない"]
    B -->|"はい"| C{"モデルが変わった?"}
    C -->|"はい"| R["lib.Register で<br>編集内容を登録"]
    C -->|"いいえ"| D{"登録表の内容が<br>モデルと同じ?"}
    D -->|"はい"| E["版だけ更新"]
    D -->|"いいえ"| F{"Dirty?"}
    F -->|"いいえ"| G["model_.Load で取り込む<br>Undo は捨てる"]
    F -->|"はい"| R
```

登録表が外から変わる例は、git の切り替えのあとの再読み込みである。未保存の編集があるときは編集側を優先する。`SyncPaletteLive` も同じ規則で動く。

### 6.3 保存と破棄

`DoSave` はマップを常に書き、パレットは `Dirty()` のときだけ書く。マップの書き込みに失敗するとパレットは書かない。`SaveTilemap` は `TilemapLibrary::ToJson(asset).dump(2)` を書き、`scmhint::Changed` でソース管理へ通知して `MarkSaved` する。

`DiscardEdits` はモデルを `Clear` してから、登録表へ反映済みの内容を `LoadFromFile` で読み直して戻す。

## 7. アルゴリズム解説

### 7.1 線の補間（Bresenham）

`ContinueStroke` は、直前のセルから今のセルまでを整数の Bresenham で 1 セルずつ辿って塗る。マウスを速く動かしても線が途切れない。`err = dx + dy`（`dy` は負）を使う形で、8 方向に進む。計算量は移動セル数に比例する。

### 7.2 塗り潰し（幅優先探索）

`TilemapEditModel::FloodFill` は、開始セルと同じ値で 4 近傍に連結するセルを集める。

1. セルの鍵（`TilemapSystem::MakeCellKey`）を `std::vector` の待ち行列に積む。
2. `head` を進めながら、右・左・上・下の順で隣を調べる。
3. 同じ値で未訪問（`std::unordered_set` で判定）なら積む。
4. 件数が `kMaxFloodCells` を超えた時点で `TooLarge` を返し、1 セルも書かない。
5. 超えなければ、積んだ順に `CellEdit` を作って `Commit` する。

`std::unordered_set` は訪問判定にだけ使う。書き込み順は待ち行列の順で決まるので、ハッシュの走査順は結果に影響しない。空白の領域は座標範囲の端まで広がるので、壁で囲っていない空白の塗り潰しは `TooLarge` になる。

### 7.3 Undo のジェスチャ

`BeginGesture` のあと、最初の変更で 1 段だけ積む。続く変更はその段へ追記する（セル編集は `cells` を連結し、レイヤーとパレットの操作は `after` だけ更新する）。何も変えないドラッグは段を残さない。ジェスチャ中は `CanUndo()` / `CanRedo()` が `false` になる。新しい編集は `redo_` を消す。

逆方向の適用は `cells` を後ろから戻す。1 段の中で同じセルを 2 回書いても元の値に戻る。

### 7.4 2 つの履歴の使い分け

マップとパレットは別々の履歴を持つ。`TrackLastEdited` が両モデルの `Revision()` の変化を見て、直前に変わった側を `lastEditPalette_` に記録する。`UndoLast` / `RedoLast` はその側を先に戻し、戻せなければもう一方を戻す。

### 7.5 タイル設定の UI と Undo

`TileAssetEditUi.cpp` の `GestureTracker` は、ImGui の項目が `IsItemActivated` になったら `BeginGesture`、`IsItemDeactivated` になったら `EndGesture` を呼ぶ。`DrawTileInspector` と `DrawLayerPanel` は、現在値をコピーした一時変数を編集させ、変化があれば `SetTile` / `SetLayerProps` に渡す。これでドラッグ 1 回が Undo 1 段になる。

ルールタイルの隣接指定は 3x3 のボタンで編集する。クリックで `.`（任意）→ `x`（同じタイル）→ `o`（空）の順に切り替わる。UI の上限は、変種 64（`kMaxVariants`）、アニメのコマ 256（`kMaxAnimFrames`）、1 コマの Tick 数 3600（`kMaxTicksPerFrameUi`）。

## 8. 前提と落とし穴

- **Play 中は編集できない。** ツール欄と下半分は無効になり、`SceneEditActive()` も `false` になる。Play 中の書き換えはスクリプトの `TilemapSetCell` だけである（`TilePaletteWindow.h` のコメント）。`Ctrl+S` の保存は Play 中も通る。
- **シーンの `UndoStack` には載らない。** 窓にフォーカスがある間は `ImGui::SetKeyOwner` で Delete / Z / Y / S を握り、エディタ全体のショートカットと衝突しないようにする。
- **Delete の取り合い。** Scene View 上にカーソルがあるだけでも窓が Delete を使うので、`EditorApp` は `ClaimsDeleteKey()` が真なら選択エンティティを削除しない。
- **レイヤーを足し引きした関数は描画を打ち切る。** `DrawLayerPanel` は `layers` の参照が無効になるので、その場で `return` する。
- **ライブ反映は登録表を書き換える。** 未保存でも描画と衝突が参照する内容が変わる。窓を閉じても未保存の内容は登録表に残る。
- **窓を閉じたり Play に入ったりしたとき。** `OnImGui` の先頭と `!open` の分岐で、開いたままのジェスチャを閉じる。

## 9. テスト

[`TilePaletteSelfTest.cpp`](../../../../../src/Editor/SelfTest/TilePaletteSelfTest.cpp)（スイート名 `tilepalette`）が、2 つの編集モデルを検査する。

| 区分 | 固定している性質 |
|---|---|
| 塗り潰し | 4 連結で、壁の外や角の先へ漏れない。同じ値なら `NoChange`。65536 セルは通り、超えると何も書かない |
| 矩形 | 順不同の 2 隅、チャンク境界と負座標、上限超え、不正レイヤー |
| ピック・選択 | 反転と回転を含む値を返す。選択消去と Undo |
| Undo / Redo | 3 段の往復、ジェスチャ 1 段、空のドラッグは段なし、128 段の上限、`Dirty()` は保存時点との内容比較 |
| 保存形式 | JSON の書き → 読み → 書きが一致する |
| レイヤー | 並べ替えの往復、削除をまたぐ Undo のセル添字、9 枚目と最後の 1 枚の拒否、設定ドラッグが 1 段 |
| パレット | 追加 id、一括追加の Undo、`Sanitize` による丸め、削除で `destroyedTile` が 0、Undo で戻る |

窓と `TileAssetEditUi.cpp` の描画を検査するテストは、このスイートには無い。

## 10. 関連

- [Engine/Tilemap/](../../../Engine/Engine/Tilemap/README.md)
- [Engine/Tilemap/TilemapAssets.md](../../../Engine/Engine/Tilemap/TilemapAssets.md)
- [Animation/](../Animation/README.md)（`DrawSpriteThumb`、`DrawSpritePicker`、`ListSlicedTextures`）
- [ADR-033](../../../../adr/ADR-033-2d-lane.md)
