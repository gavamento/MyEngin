# Editor/Windows/Sprite — スプライトエディタ

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Windows/Sprite/`](../../../../../src/Editor/Windows/Sprite/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md)（M94 の 2D レーン、「Sprites in the `.meta`」） |
| 確認したコミット | `2863e97` |

## 1. 役割

テクスチャ 1 枚を開き、`.meta` の `tex.sprites[]`（スライスの矩形、名前、pivot、border）を編集して保存する窓。`filter` や `pixelsPerUnit` はこの窓では編集せず、保存のときに `.meta` の値を保つ。

スライスの登録と参照は [Sprite2D](../../../Engine/Engine/Rendering/Sprite2D/README.md) の `SpriteLibrary` が受け持つ。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`SpriteEditModel.h`](../../../../../src/Editor/Windows/Sprite/SpriteEditModel.h) / [`.cpp`](../../../../../src/Editor/Windows/Sprite/SpriteEditModel.cpp) | スライスの純関数（`spriteedit` 名前空間）と、編集中の一覧、Undo、保存。ImGui に依存しない |
| [`SpriteEditorWindow.h`](../../../../../src/Editor/Windows/Sprite/SpriteEditorWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Sprite/SpriteEditorWindow.cpp) | 窓の描画と入力 |

テストは [`src/Editor/SelfTest/SpriteEditorSelfTest.cpp`](../../../../../src/Editor/SelfTest/SpriteEditorSelfTest.cpp) にある。

## 3. 全体図

```mermaid
flowchart LR
    AB["AssetBrowserWindow<br>ダブルクリック"]
    IN["InspectorWindow<br>開くボタン"]
    W["SpriteEditorWindow"]
    M["SpriteEditModel"]
    META[".meta<br>tex.sprites"]
    LIB["SpriteLibrary"]
    TL["TextureLibrary"]
    AB -->|"OpenTexture"| W
    IN -->|"OpenTexture"| W
    W --> M
    M -->|"Load / Save"| META
    M -->|"Register"| LIB
    W -->|"ReplaceFromFile"| TL
```

呼び出し元は `EditorApp`。Asset Browser と Inspector の `TakePendingOpenSpriteEditor` を受けて `OpenTexture` を呼び、毎フレーム `OnImGui` を呼ぶ。`HasUnsavedChanges` は保存確認とソース管理の判定に使う。

開ける形式は `.png`、`.jpg`、`.jpeg`、`.bmp`、`.tga`（`CanOpenInSpriteEditor`）。`.dds` などは OS の既定アプリに渡す。

## 4. 主要な型

### 座標系

| 値 | 座標系 |
|---|---|
| 矩形 `x, y, w, h`（`IRect`） | ピクセル、左上原点 |
| pivot | 0〜1、左下原点 |
| border | ピクセル。順序は左、下、右、上 |

描画では pivot の Y を `(1 - pivotY)` に変換する。

### `SpriteEditModel` のメンバー

| メンバー | 意味 |
|---|---|
| `loaded_` / `path_` / `texW_` / `texH_` | 開いているテクスチャ |
| `sprites_` | 編集中のスライス |
| `saved_` / `savedKey_` | 保存済みの一覧と、その比較用の文字列 |
| `undo_` / `redo_` | 一覧全体の写しの列。上限 128（`kMaxUndo`） |
| `gesture_` / `gesturePushed_` | 連続操作中か、その中で 1 段積んだか |
| `revision_` / `dirtyRevision_` / `dirtyCache_` | `Dirty()` の結果のキャッシュ |

### `SpriteEditorWindow` の主なメンバー

| メンバー | 意味 |
|---|---|
| `model_` | 編集モデル |
| `stem_` | テクスチャのファイル名。新しいスライスの名前の接頭辞 |
| `selected_` | 選択中の添字（-1 = なし） |
| `zoom_` / `panX_` / `panY_` / `fitPending_` | 表示 |
| `drag_` / `dragHandle_` / `dragStartRect_` / `dragStartX_` / `dragStartY_` / `createRect_` | ドラッグの状態（`Create`、`Move`、`Resize`） |
| `sliceType_` ほか | Slice パネルの設定（セル 16×16、4×4、最小 4 px が初期値） |
| `pendingPath_` / `modalRequest_` | 未保存のまま別の画像を開くときの確認 |
| `status_` / `statusCount_` | 直近の結果の表示 |

## 5. 主な関数

### 開く

`OpenTexture` は、同じファイルなら読み直さない。別のファイルで未保存の変更があれば、保存 / 破棄 / キャンセルを聞く。`LoadTexture` は `stbi_info` で寸法を読み、`SpriteEditModel::Load` で `.meta` の一覧を取る。`.meta` が無ければスライス 0 個で開く。

### 分割して適用する

```mermaid
flowchart TD
    A["適用ボタン DoSlice"] --> B{"画素が要るか"}
    B -->|"自動か空セルを捨てる"| C["stbi_load"]
    B -->|"不要"| D["分割の純関数"]
    C --> D
    D --> E{"矩形が 0 個か"}
    E -->|"はい"| F["何もしないで知らせる"]
    E -->|"いいえ"| G["ApplySlices<br>置き換えか追加"]
    G --> H["ReplaceAll<br>Undo 1 段"]
```

矩形が 0 個のときに何もしないのは、置き換えの指定で全部が消えないようにするためである。

| `SliceMethod` | 動作 |
|---|---|
| `DeleteExisting` | 既存を全部捨てて置き換える |
| `Safe` | 既存を残し、既存と重なる新しい矩形は捨てる。辺が接するだけは重なりにしない |

新しい id は「今の最大 + 1」から振る。`DeleteExisting` でも消した id を使い回さないので、古い参照が別の絵を指すことは無い。ただし基準は適用直前の一覧であり、下の「前提と落とし穴」の場合は使い回しが起きる。名前は `<stem_>_<n>` で、既存と重ならない n を選ぶ。

### 保存

`SpriteEditModel::Save` の順序。

1. `AssetDatabase::EnsureMeta` で `.meta` を確保する。
2. `.meta` を読み直す。
3. `tex.sprites` だけを差し替えて書く。
4. `SpriteLibrary::Register` を呼ぶ。`.meta` 単体の変更は `ReloadHub` が拾わないからである。

読み直してから書くので、窓を開いた後に Inspector で変えた Import Settings は残る。窓はこの後 `TextureLibrary::ReplaceFromFile` と `scmhint::Changed` を呼ぶ。

## 6. アルゴリズム解説

### グリッド分割

- セルの大きさ指定（`SliceGridByCellSize`）: オフセットから「セル + 余白」ずつ進み、画像に収まるセルを行優先で返す。端の余りは捨てる。
- 個数指定（`SliceGridByCellCount`）: セルの幅は `(texW - offX - padX * (cols - 1)) / cols`（整数除算）。高さも同じ。
- 空セルを捨てる指定では、アルファがすべて 0 のセルを除く。

### 自動分割（`SliceAutomatic`）

アルファが 0 でない画素の 4 連結成分を塗りつぶしで探し、それぞれの外接矩形を返す。再帰を避けて明示的なスタックを使う。幅か高さが `minSize` 未満の成分は捨てる。並びは各成分の最初の画素を走査順（上から下、左から右）に見つけた順である。計算量は画素数に比例する。斜めにしか接しない図形は別の成分になる。

### Undo とジェスチャ

1 段は一覧全体の写しである。`BeforeChange` が変更の直前に積み、redo を消す。値が変わらない呼び出しは何も積まない。

ドラッグや数値欄の操作は `BeginGesture` から `EndGesture` までを 1 段にする。開いている間は `CanUndo` が false になる。この Undo はシーンの `UndoStack` とは別である。

`Dirty` は一覧を文字列にして保存時と比べる。浮動小数は `%a`（16 進）で書くので、値が違えば文字列も違う。結果は `revision_` が変わるまで使い回す。

## 7. 画面と操作

```mermaid
flowchart TD
    A["DrawToolbar<br>Undo / Redo / 保存 / 戻す / 全体表示"] --> B["DrawSlicePanel"]
    B --> C["DrawCanvas<br>左"]
    B --> D["DrawDetail<br>右 290 px"]
```

| 操作 | 結果 |
|---|---|
| ホイール | マウス位置を固定して拡大縮小（0.5〜64 倍の段階） |
| 中か右ドラッグ | 表示の移動 |
| 左クリック | 選択。選択中の矩形を優先し、次に後ろの添字（手前に描く方）を取る |
| 矩形を左ドラッグ | 移動。大きさを保って画像内に収める |
| 8 個のハンドル | リサイズ。最小 1 px |
| 何も無い所を左ドラッグ | 新規追加。幅か高さが 2 px 以上のとき |
| Delete / Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z / Ctrl+S | 削除 / Undo / Redo / Redo / 保存 |

キー操作は窓にフォーカスがあり文字入力中でないときだけ受ける。`ImGui::SetKeyOwner` で握るので、エディタ全体の同じショートカットは動かない。ドラッグ中は受け付けない。

画像は `ImGuiDrawListSetPointSampling` を使って Point サンプリングで描く。非同期読み込み中の 1×1 の仮画像は描かない。

## 8. 前提と落とし穴

- ヘッダの `SpriteEditorWindow` のコメントは「表示のフィルターは常にリニア」と書いているが、実装は Point である。
- engine_spec.md はこの窓の機能に PPU と filter を挙げているが、窓にはその編集欄が無い。
- 保存ボタンは変更が無くても押せて、`.meta` を書く。
- `NextId` は現在の一覧の最大値から計算する。最大の id のスライスを削除してから追加や分割をすると、同じ id がもう一度使われる。engine_spec.md は「再利用しない」と書いている。
- `SpriteSlice::name` は固定長の配列で、長い名前は切り詰める。

## 9. テスト

`RunSpriteEditorSelfTest`（スイート名 `spriteeditor`、Fast 層）。

| 固定している性質 |
|---|
| グリッド分割の個数、順序、オフセット、余白、余り、不正な指定で空、空セルの除去 |
| 自動分割の 4 連結、外接矩形、`minSize`、アルファ 0 は背景、画素が null なら空 |
| `Safe` と `DeleteExisting` の id と名前、接する矩形は重なりでない |
| pivot プリセット 9 個の往復 |
| Undo / Redo、ジェスチャが 1 段、無変更は積まない、矩形と border の丸め、128 段の上限、戻すも Undo できる |
| 保存が `filter`、`srgb`、新しい PPU、GUID を保ち、`SpriteLibrary` を登録し直す |
| `.meta` の重複 id は後勝ち |
| ダブルクリックでこの窓に送る拡張子 |

## 10. 関連

- [Engine/Engine/Rendering/Sprite2D](../../../Engine/Engine/Rendering/Sprite2D/README.md)
- [Editor/Windows/Asset](../Asset/README.md)、[Editor/Windows/Tilemap](../Tilemap/README.md)
