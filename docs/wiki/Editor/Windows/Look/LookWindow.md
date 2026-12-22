# Editor/Windows/Look — `LookWindow` と `LookLibrary`

| 項目 | 内容 |
|---|---|
| 対象ソース | [`LookWindow.cpp`](../../../../../src/Editor/Windows/Look/LookWindow.cpp)、[`LookLibrary.cpp`](../../../../../src/Editor/Windows/Look/LookLibrary.cpp)、[`LookLibraryStandard.cpp`](../../../../../src/Editor/Windows/Look/LookLibraryStandard.cpp) |
| 層 | Editor |
| 関連する仕様 | [look-window-shaders.md](../../../../look-window-shaders.md)、[ADR-043](../../../../adr/ADR-043-look-window.md) |
| 確認したコミット | `2863e97` |

## 1. 型

### `LookWindowEnv`

`EditorApp` が毎フレーム渡す。`ctx`、`undo`、`selection`、サムネイル用の `preview`、`toasts`、`settings`、`scenePath`、`playing`、`actorEdit`、`gameViewOpen`、コールバック `openGameView` / `saveScene` / `openInEditor`。

### `LookWindow` の主なメンバー

| メンバー | 意味 |
|---|---|
| `open` | 閉じている間は試しを描画に渡さない |
| `session_` | [`LookSession`](LookSession.md) |
| `selected_` / `selectedBuiltin_` / `selectedRowId_` | 右の詳細に出す対象。行は id で覚える |
| `libraryKind_` / `openLibrary_` | ライブラリのポップアップ |
| `compare_` | Game ビューの左右比較。保存しない |
| `closeConfirmRequested_` | 閉じる確認を出す |
| `library_`、`schemaCache_` | 標準の項目の表、シェーダーの Properties のキャッシュ |
| `statsFreshness_` | 表面の対象数が新しいかの判定 |

`StatsFreshness::Observe(serial, frame)` は、描画通番が 2 フレーム（`kStaleFrames`）以上進まなければ「不明」を返す。Game ビューが裏のタブで描かれていないとき、対象数を 0 と表示しないためである。

`RequestClose` は、未適用の変更があれば確認を出して窓を開いたままにする。閉じるボタンと Window メニューが同じ関数を使う。

## 2. 画面の構成

```mermaid
flowchart TD
    A["DrawToolbar<br>適用 / 戻す / 保存 / 比較 / 帯"] --> B["DrawLeft<br>組み込み / 表面の行 / ポストの行"]
    B --> C["DrawRight<br>DrawBuiltinDetail か DrawRowDetail"]
    C --> D["DrawLibrary<br>追加のポップアップ"]
    D --> E["DrawCloseConfirm"]
```

対象カメラが無いか、アクター編集中のときは案内文だけを出す。

帯に出すもの。

- 切り離し中の警告と「戻す」ボタン。
- `BaseChanged` の警告と「戻す」ボタン。
- 有効な行のうち、最初に読み込みに失敗したシェーダーの 1 行目（`ShaderErrorLine`）。

左の一覧の印は、追加した行が `themeColor::Success`、変更した行と効果が `themeColor::Accent`。Forward のときは `deferredOnly` の効果を無効表示にする。

## 3. 行の詳細（`DrawRowDetail`）

行の写しを取ってから描く。上下移動、複製、戻す、既定へ、削除のどれかを押したら、そのフレームは残りを描かずに戻る。配列が動くので、次のフレームで id から添字を引き直す。

| 行の種類 | 編集項目 |
|---|---|
| 表面 | 範囲（全体 / タグ / グループ）、半透明、元の色・テクスチャの引き継ぎ、自作サーフェスも含める、両面、境界の余白、Properties |
| ポスト | 挿入点（トーンマップ前 / 後）、グループ（全体 / G1〜G8）、マスクの膨張 [px]、Properties |

表面では、Game ビュー（`viewKey` 3）の `SurfaceOverrideStatsOf` から、この行が当たった数、除外された数、スキンメッシュの数を出す。

Properties は `DrawPropertiesEditor` に適用中の行の値を渡し、試しで変わった値を区別できるようにする。変更があったときだけ `EditEntry` を呼ぶ。組み込みの効果も、コピーを編集して変わったときだけ `EditPostFx` に書く。版を毎フレーム進めないためである。

## 4. ライブラリと追加

「+ 追加」はモーダルを開く。タブは「標準」と「自作」。カードを押すと `AddEntry` する。サムネイルは `AssetPreviewCache` の `GetOrRequestSurfaceSphere`（表面）と `GetOrRequestPostScene`（ポスト）で、未生成の間はアイコンを出す。行の一覧のサムネイルはシェーダーの既定値の絵で、行ごとの値は反映しない。

カードの説明は `WrapDescription` が 2 行に折り返す。UTF-8 を 1 文字ずつ測り、句読点や閉じ括弧は行頭に置かずに前の行に残す。英単語の途中なら直前の空白で折る。収まらなければ末尾を `...` にする。

### `LookLibraryItem`

| メンバー | 意味 |
|---|---|
| `shortName`、`kind` | `ShaderNameOf` が `StdToon.surface` のような名前にする |
| `displayName`、`description` | `StrId` |
| `category` | 分類（`LookCategory`） |
| `defaultInsertion` | ポストの既定の挿入点 |
| `defaultForceTransparent` | 表面の既定。`StdHologram` だけ `true` |
| `defaultBoundsPadding`、`paddingAmplitudeProperty`、`paddingPerAmplitude` | 境界の余白の既定と提案。`StdWobble` だけ（0.1 m、`_Amplitude` × 1.6） |

標準ポストの挿入点は、`StdLensDistortion` と `StdRadialBlur` がトーンマップ前、残り 10 本が後。HDR のリニア値を前提にする効果は前に置く（コメント）。

`LookLibrary::Custom` は `ShaderManager::ProjectShaderNames` から標準の表にある名前を除く。

### 境界の余白の提案

`SuggestedBoundsPadding` は、行の `properties`（無ければ schema の既定値）の振幅に `paddingPerAmplitude` を掛ける。提案が無い項目や振幅が分からないときは負を返す。頂点が境界の外に出ると視錐台カリングで欠けるので、余白が足りなければ窓が提案する。1.6 倍は、3 方向の波を合成した最大変位が振幅の約 1.54 倍であることから決めた値（コメント）。

## 5. 複製して自作にする

`DuplicateShaderToProject(shaders, assetsRoot, shaderName)` の流れ。

```mermaid
flowchart TD
    A["拡張子で surface / post を判定"] --> B["ResolveShaderPath で元を探す"]
    B --> C["索引とファイルの両方で<br>空いている 短名_CopyN を探す"]
    C --> D["assets/shaders へ書き写す"]
    D --> E["RebuildProjectShaderIndex"]
    E --> F["行の shader を差し替える<br>値と範囲は保つ"]
```

短名はプロジェクト内で一意にする。索引が短名で引くからである。

## 6. 前提と落とし穴

- 結果の絵は Game ビューに出る。この窓は絵を持たない（サムネイルを除く）。
- 自作シェーダーの詳細にある「複製して自作にする」は、失敗してもトーストを出さない。標準シェーダーの側は出す。
- `LookLibraryItem::category` と `CategoryName` は、今の窓では表示に使っていない。
- 標準シェーダーを足すときは、`assets\shaders` の HLSL、`LookLibraryStandard.cpp` の行、`LocalizationTable.inl` の名前と説明をそろえる。テストは表面が 9 本であることを確かめる。

## 7. 関連

- [README.md](README.md)、[LookSession.md](LookSession.md)
- [Editor/Widgets](../../Widgets/README.md)、[Editor/Asset](../../Asset/README.md)
