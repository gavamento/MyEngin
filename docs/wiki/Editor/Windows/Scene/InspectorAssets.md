# Inspector 窓（アセット）

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/Windows/Scene/InspectorWindowAssets.cpp`、`FeelAssetInspector.{h,cpp}`、`Shape2DEditor.{h,cpp}`、`SpriteShapeEditor.{h,cpp}`、`TileAssetInspector.{h,cpp}` |
| 層 | Editor |
| 関連する仕様 | [ADR-035](../../../../adr/ADR-035-game-feel.md)、[ADR-033](../../../../adr/ADR-033-2d-lane.md) |
| 確認したコミット | `2863e97` |

入口は [README](README.md)。エンティティ側は [Inspector](Inspector.md)。

## 1. 役割

`Selection::assetPath` があるとき、`DrawAssetInspector` が名前・種別・GUID（あれば）・`assets` からの相対パスを出し、種別ごとの編集欄を描く。アセット選択とエンティティ選択は排他である。

## 2. 流れ

```mermaid
flowchart TB
    S["DrawAssetInspector"] --> C{"パスが変わった"}
    C -->|"はい"| L["編集用の写しを読み直す<br>.meta や JSON"]
    C -->|"いいえ"| D["種別で分岐"]
    L --> D
    D --> E["写しを編集"]
    E --> A{"Save / Apply"}
    A -->|"はい"| W["ファイルへ書く<br>scmhint::Changed<br>ライブラリを再読込"]
    A -->|"Revert"| L2["ファイルから読み直す"]
```

写しを持つのは、途中の値でファイルやランタイムを書き換えないためである。例外は Feel（4 章）。
`assetEditPath_` が前回のパスを覚える。`Actor` / `Prefab` の登録は選択が変わったときだけ試す。毎フレーム読むと不正なファイルで警告が出続けるためである。

## 3. 種別ごとの画面

| 種別 | 関数 | 保存後の反映 |
|---|---|---|
| Actor / Prefab | 読み取り専用の要約（エンティティ数・ルート数） | 編集はミニシーンモード |
| Texture | プレビュー、Import Settings（sRGB、mip、圧縮、filter、PPU） | `.meta` を書き、`SpriteLibrary` 再登録、`textures.ReplaceFromFile` |
| Model | LOD の段数・比率・画面サイズ | `.meta` を書き、`FbxLoader` / `ModelLoader` の `ReloadMeshes` |
| Material | `DrawMaterialInspector` | `materials.LoadFromFile` |
| Sound | `DrawSoundInspector` | `sounds->LoadFromFile` |
| PhysMat / NavFilter | 同じ形の固定スキーマ | 対応ライブラリの `LoadFromFile` |
| FxStack | `DrawFxStackInspector` | `SaveFxStack`、`fxStacks.SetDocument` と `MarkSaved` |
| SpriteAnim | `DrawSpriteAnimInspector` | （別フォルダ） |
| Shape2D / SpriteShape | `Shape2DEditor` / `SpriteShapeEditor` | `SaveShape2D` / `SaveSpriteShape` |
| TilePalette / Tilemap | `DrawTileAssetInspector` | 読み取り専用 |
| Audio | 試聴と停止 | 編集対象は `.sound.json` |

**アセットの編集は Undo の対象外**（Feel を除く）。ヘッダのコメントが規約として書いている。

Texture の Apply は、`.meta` のスライス（`sprites`）を読んだ値で残す。選択時の写しで上書きすると、スプライトエディタが書いたスライスが消えるためである。GUID（`AssetID`）は変わらないので、参照側の解決し直しは要らない。

### マテリアルのライブプレビュー

`MaterialEditToJson` の結果をプレビューと Save の両方が使う。プレビューで見た絵と保存結果がずれない。
プレビュー用の `Material` は JSON 本文の `HashStr` が変わったときだけ作り直す。サーフェスシェーダ（`*.surface`）は、匿名登録の経路では解決できないので `forward_lit` で表示する。
テクスチャは GUID で保存する。`Properties` は共有の `DrawPropertiesEditor` が描き、スキーマは `PropertySchemaCache` がファイル更新時刻で無効化する。

## 4. 手触りプリセット（`FeelAssetInspector`）

`FeelLibrary` に登録されたプリセットを直接書き換える。スライダを動かした直後の発火から効く。ファイルは Save のときだけ書く。

```mermaid
flowchart LR
    B["編集前の JSON"] --> W["各欄を編集"]
    W --> O["DocUndoRecorder<br>Observe"]
    O --> U["UndoStack<br>Feel 文書エントリ"]
```

- Revert はディスクの値 `saved_` に戻す。戻し自体も Undo できる。
- Save の前に `SanitizeFeelDesc`（手入力の NaN と範囲外を除く）。
- ドラッグは、離したフレームで 1 件にまとめる（`IsAnyItemActive` を渡す）。
- Preview は Play 中だけ。`PresentationOnly(d)` を描画専用のプレビュー表へ鳴らす。sim の `Scene::Feel` と `TimeControl` には触れない。描画フレームからハッシュ対象を書くと、録画・検証・再シミュレーションが再現できなくなる（[AGENTS.md](../../../../../AGENTS.md) 4.2）。時間効果（ヒットストップ、スロー）は鳴らさない。

## 5. 2D 形状とスプライトシェイプ

`Shape2DEditor` は `.shape2d.json` の点の一覧、閉じる / 半厚 / 厚み、追加・削除を編集する。`SaveShape2D` は `ShapeLibrary2D::Sanitize` → 書き込み → 同じ GUID で `LoadFromFile` → `scmhint::Changed` の順。Scene View の点ドラッグも同じ保存関数を使う（[点の編集](ギズモと点編集.md)）。

`SpriteShapeEditor` は同じ型である。塗りのスプライト、縁の厚み、角度範囲（±360）を持つ縁の一覧を編集し、並べ替えできる。シーンに反映されるのは Save の後である。

## 6. 前提と落とし穴

- Save していない編集は、別のアセットを選ぶと捨てられる（写しを読み直す）。Feel だけはライブラリに残る。
- `.meta` だけの変更は `ReloadHub` が拾わないので、ここで直接ライブラリを再登録している。

## 10. 関連

- [README](README.md) / [Inspector](Inspector.md) / [Undo](../../Undo/README.md)
