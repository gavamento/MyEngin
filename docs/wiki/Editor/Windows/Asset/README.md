# Editor/Windows/Asset

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/Windows/Asset/` |
| 層 | Editor |
| 関連する仕様 | `engine_spec.md` §9（Asset Browser）、§10（アセット） |
| 確認したコミット | `2863e97` |

## 1. 役割

アセットを見て操作する窓（`AssetBrowserWindow`）と、シーンとアセットを横断して探す窓（`SearchWindow`）を置く。
ファイルの作成・改名・移動・削除の本体は `src/Editor/Asset/AssetOps.h` の関数にある。

## 2. 構成ファイル

| ファイル | 主な型 / 関数 | 役割 |
|---|---|---|
| `AssetBrowserWindow.h` / `.cpp` | `AssetBrowserWindow`, `AssetTileLabel` | フォルダツリーとファイルの一覧、作成、右クリック操作 |
| `SearchWindow.h` / `.cpp` | `SearchWindow` | 名前やコンポーネント型の検索、参照の逆引き |

## 3. 全体図

```mermaid
flowchart LR
    APP["EditorApp"]
    AB["AssetBrowserWindow"]
    OPS["AssetOps"]
    GIT["SourceControlSession<br>バッジ"]
    PREV["AssetPreviewCache<br>サムネイル"]
    SW["SearchWindow"]
    WORLD["World と各ライブラリ"]
    APP --> AB
    AB --> OPS
    AB --> GIT
    AB --> PREV
    AB -->|"Take 関数"| APP
    APP --> SW
    SW --> WORLD
```

## 4. 主要な型

### `AssetBrowserWindow`

| 名前 | 型 | 意味 |
|---|---|---|
| `open` | `bool` | 表示中か |
| `drawGitMenu` | `function` | 右クリックの Git メニュー。`EditorApp` が中身を入れる |
| `scm_` | `const SourceControlSession*` | バッジの参照先。1 フレームだけ借りる。null でも動く |
| `current_` | `wstring` | 表示中のフォルダ（絶対パス） |
| `pendingOpenScene_` / `pendingOpenScript_` / `pendingOpenActor_` / `pendingOpenBehaviorTree_` / `pendingOpenSpriteEditor_` | `wstring` | ダブルクリックの結果。`EditorApp` が取り出す |
| `openMixerRequest_` / `rebuildScriptsRequest_` | `bool` | ミキサー窓を開く / スクリプトの再ビルド |
| `pendingMoveSrc_` / `pendingMoveDstDir_` / `pendingDuplicatePath_` | `wstring` | 描画後に実行する移動と複製 |
| `pendingDeletePath_` / `pendingRenamePath_` / `pendingImportPath_` | `wstring` | モーダルの対象 |
| `searchBuf_` / `typeFilterIdx_` | `char[96]` / `int` | 検索語と型の絞り込み。どちらかがあれば再帰検索 |
| `panelMin_` / `panelMax_` / `panelRectValid_` | `float[2]` / `bool` | ファイルのドロップを受ける矩形 |

`SearchWindow` の状態は `open` と `query_[128]` だけである。

## 5. 主要な関数

| 関数 | 内容 | 呼び出し元 |
|---|---|---|
| `AssetBrowserWindow::OnImGui` | ツリー、一覧、モーダル、遅延した操作の実行 | `EditorApp::OnImGui` |
| `DrawDirTree` | フォルダを再帰して描く。ドロップ先と Git バッジを持つ | `OnImGui` |
| `DoCreate` | 命名モーダルの確定で資産を作り、Undo に記録する | 作成モーダル |
| `IsClientPosInPanel` / `CurrentDir` | 外部からのファイルドロップの受け先 | `EditorApp::ProcessPendingFileDrops` |
| `AssetTileLabel` | パスからタイルの文字ラベルを返す | タイル描画、試験 |
| `SearchWindow::OnImGui` | 検索と逆引きを描く | `EditorApp::OnImGui` |

## 6. 処理の流れ

### ダブルクリック

```mermaid
flowchart TD
    D["ダブルクリック"] --> K{"種類"}
    K -->|"actor / prefab"| A["ミニシーン編集を要求"]
    K -->|"anim / mat / sound"| B["選択エンティティへ割り当て"]
    K -->|"mixer / bt / scene / script"| C["対応する窓やロードを要求"]
    K -->|"テクスチャ"| E["スプライトエディタ<br>開ける場合"]
    K -->|"音声"| P["試聴"]
    K -->|"その他"| O["OS の既定アプリ"]
```

割り当て先が無いとき、`.mat` は OS の既定アプリ、`.sound` は試聴になる。`anim` の割り当ては `AnimatorComponent` を足すことがあり、Undo に記録する。

### ファイルを変える操作

```mermaid
flowchart LR
    U["操作"] --> P["pending に記録"]
    P --> L["一覧の描画を終える"]
    L --> X["AssetOps を実行"]
    X --> S["ソース管理へ通知"]
```

ディレクトリを列挙している最中にファイルを変えると列挙が壊れるので、移動と複製は描画の後に実行する。

## 7. アルゴリズム解説

**一覧。** 毎フレーム、ファイルシステムを列挙する。`.meta` は隠し、名前順（大文字小文字を区別しない）に並べる。検索語か型の絞り込みがあるときは、現在のフォルダ以下のファイルを再帰的に出す。タイルの 1 辺は `kCell` = 88。

**サムネイル。** 画像は `textures.RequestLoadFileAsync` で読み込みを頼む。それ以外でプレビューできる種類は `AssetPreviewCache::GetOrRequest` を使う。タイルは ID を持つ `Button` にする。`Image` には ID が無く、ドラッグ＆ドロップの assert に当たるためである。

**削除。** 確認モーダルのあと `DeleteAssetToRecycleBin` でごみ箱へ送る。`UndoStack` には積まない。

**複製。** `DuplicateAsset` は `.meta` を写さない。写すと GUID が重複するためである。改名と移動は `.meta` を一緒に動かす。

**作成。** `Create*Asset` のあと `RecordAssetCreated` で Undo に記録する。C++ と C# のスクリプトは記録しない。Undo で既存のソースをごみ箱へ送らないためである。ポストエフェクトセットはポストシェーダーと fxstack を順に作り、後者が失敗したら前者を消す。

**Import Settings。** `.meta`（v2）へ書く。スプライトの定義は残し、テクスチャを読み直す。

**スクリプト。** `[Rebuild Scripts]` は要求を立てるだけで、起動は `EditorApp` が行う。ビルド中は Git の書き込み操作を止めるためである。C# のコンパイルのボタンは、この窓から `CompileCSharpScripts` を直接呼ぶ。

**検索。** 名前とコンポーネント型名（表示名を含む）を部分一致で調べる。エンティティは最大 200 件を表示する。アセット（メッシュ、マテリアル、テクスチャ、プレハブ、アニメーション）は名前の列挙だけで、選択できない。逆引きは、保存対象のコンポーネントの `EntityRef` フィールドを走査して、選択中のエンティティを指すものを出す。

## 8. 前提と落とし穴

- `scm_` はフレームをまたいで持たない。
- `panelMin_` などはクライアント座標として使う。ImGui の multi-viewport を有効にすると画面座標になるので、直す必要がある。
- `SearchWindow` は開いている間、毎フレーム World 全体を走査する。
- `SearchWindow` で結果を選ぶと `EnsureFileId` を呼ぶ。`FileId` が無いエンティティには書き込みが起きる。
- 大文字小文字の無視は `std::tolower` のバイト単位なので、ASCII にだけ効く。
- 検索欄のヒントや Import Settings の一部の選択肢は直書きの英語で、`Tr()` を通らない。

## 9. テスト

このフォルダに SelfTest は無い。`src/Editor/Asset/AssetOpsSelfTest.cpp`（スイート `assetops`）が、`AssetTileLabel` をパスの表で固定する。`SearchWindow` を直接使うテストは見つからなかった。

## 10. 関連

- 親: [Editor/Windows](../README.md)
- [Editor/Asset](../../Asset/README.md) / [SourceControlWindow](../Project/SourceControlWindow.md)
