# Editor/Asset — アセットのファイル操作、サムネイル、ソース位置の検索

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Asset/`](../../../../src/Editor/Asset/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) 9 章、[ADR-011](../../../adr/ADR-011-compose-assets.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

エディタからアセットに対して行う操作をまとめる。多くは `ImGui` に依存しない関数で、Asset Browser などの窓が呼ぶ。

- アセットの新規作成、インポート、移動、リネーム、複製、ごみ箱への削除と、その Undo
- アセットをシーンに置く、エンティティに付ける
- スクリプトのソリューション生成、外部エディタで開く、C++ / C# のビルド起動
- メッシュ、プレハブ、マテリアルなどのサムネイル生成
- スクリプトのフィールドが宣言されている行の検索

アセットの GUID と `.meta` の仕組みは [Engine/Asset の AssetDatabase](../../Engine/Engine/Asset/AssetDatabase.md) が受け持つ。窓の UI は `src/Editor/Windows/Asset/` にある。

## 2. ページの一覧

| ページ | 内容 |
|---|---|
| このページ | 構成、全体図、サムネイル、ソース位置の検索、テスト |
| [AssetOps.md](AssetOps.md) | ファイル操作、配置、Undo、スクリプトのビルド |

## 3. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`AssetOps.h`](../../../../src/Editor/Asset/AssetOps.h) / [`.cpp`](../../../../src/Editor/Asset/AssetOps.cpp) | アセット操作の関数群 |
| [`AssetOpsSelfTest.h`](../../../../src/Editor/Asset/AssetOpsSelfTest.h) / [`.cpp`](../../../../src/Editor/Asset/AssetOpsSelfTest.cpp) | その回帰テスト |
| [`AssetPreviewCache.h`](../../../../src/Editor/Asset/AssetPreviewCache.h) / [`.cpp`](../../../../src/Editor/Asset/AssetPreviewCache.cpp) | サムネイルの生成とキャッシュ |
| [`ScriptSourceLocator.h`](../../../../src/Editor/Asset/ScriptSourceLocator.h) / [`.cpp`](../../../../src/Editor/Asset/ScriptSourceLocator.cpp) | フィールドの宣言位置の検索 |
| [`ScriptSourceLocatorSelfTest.h`](../../../../src/Editor/Asset/ScriptSourceLocatorSelfTest.h) / [`.cpp`](../../../../src/Editor/Asset/ScriptSourceLocatorSelfTest.cpp) | その回帰テスト |

## 4. 全体図

```mermaid
flowchart LR
    AB["AssetBrowser など"] --> Ops["AssetOps"]
    AB --> PC["AssetPreviewCache"]
    IN["Inspector と手触りモニタ"] --> Loc["LocateScriptField"]
    Ops --> DB["AssetDatabase<br>.meta と GUID"]
    Ops --> US["UndoStack"]
    Ops --> Hint["scmhint Changed"]
    Ops --> Build["ChildProcess<br>MSBuild と cargo"]
    PC --> RS["専用の RenderSystem"]
```

## 5. `AssetPreviewCache`

Asset Browser、Inspector、ルック窓が使うサムネイルのキャッシュ。`OnImGui` では要求だけを受け、D3D の描画は `OnRenderViews` で行う。

### 5.1 メンバー

| 名前 | 型 | 意味 |
|---|---|---|
| `cache_` | `unordered_map<wstring, Entry>` | キーは `NormalizePathKey`。パスでないキーは `<...>` の形 |
| `pending_` / `pendingSet_` | 配列 / 集合 | 生成待ちと、二重登録の防止 |
| `rt_` / `previewRender_` | — | 通常のサムネイル用の 128×128 RT と `RenderSystem` |
| `postRt_` / `postPreviewRender_` | — | ポストのサムネイル用 |
| `tempScene_` / `transforms_` | — | 使い回す一時シーン |
| `postRevision_` | `uint64_t` | `LookOverride::fxRevision` の値の元 |

`Entry` は `tex` / `srv`（結果）、`stamp` / `wantStamp`（今の絵と要求された入力）、`lastUsedFrame`、`failed`、ライブ描画用の値を持つ。

### 5.2 要求の種類

| 関数 | スタンプ | 描く内容 |
|---|---|---|
| `GetOrRequest(ctx, path)` | ファイルの更新時刻 | モデル、プレハブ、`.actor.json`、`.mat.json` |
| `GetOrRequestMaterial(ctx, mat, shape, valueHash)` | 値のハッシュと形状 | 編集中のマテリアル（球・立方体・板） |
| `GetOrRequestSurfaceSphere(ctx, shaderName)` | シェーダの更新時刻 | サーフェスシェーダを既定値で当てた球 |
| `GetOrRequestPostScene(ctx, shaderName, insertion)` | シェーダの更新時刻 | 見本のシーンにポストを 1 本掛けた絵 |

### 5.3 生成の流れ

```mermaid
flowchart TB
    A["GetOrRequest"] --> B{"stamp が一致し<br>絵か失敗がある"}
    B -->|"はい"| C["今の絵を返す"]
    B -->|"いいえ"| D["pending_ に積み<br>古い絵を返す"]
    D --> E["OnRenderViews<br>1 Frame 最大 2 件"]
    E --> F["一時シーンを組む"]
    F --> G["AABB にカメラを合わせる"]
    G --> H["128px の RT へ描画"]
    H --> I["CopyResource で保持用へ複製"]
    I --> J["256 件を超えたら<br>古い順に捨てる"]
```

- 失敗は `failed` に控え、入力が変わるまで再試行しない。
- カメラ距離は `radius / sin(fov/2) * 1.1`、画角は 40°。マテリアルは形状ごとに半径と向きを固定する。
- 描画先は `_SRGB` の RT。サムネイルは postFx を切るので、UNORM の RT だとリニア値がそのまま表示されて暗くなる。保持用テクスチャは UNORM で、同じ型グループなので `CopyResource` できる。
- ★`previewRender_.enableShadows = false` は局所ライトのシャドウアトラスも止める。外すと、サムネイルが初期化していないアトラスを読む。
- ポストのサムネイルは `viewKey` 0 で描くので時間が常に 0 になり、同じ入力なら同じ絵になる。
- 追い出しは線形探索で最も古いものを消す。件数は `kMaxCacheEntries = 256`（コメントによると約 16 MB）。
- `ReleaseGpu` はキャッシュと RT と 2 つの `RenderSystem` を手放す。デバイス消失で `EditorApp::OnDeviceLost` が呼ぶ。

## 6. `ScriptSourceLocator`

Inspector や手触りモニタで欄を Shift+クリックすると、宣言の行を開く。ABI の `MyeScriptField` に宣言位置を持たせると版上げと C# 側の修正が要るので、ソースを走査する方式にしている。

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `ScriptTypeNameFromComponent` | 登録名 → 最後の `.` か `+` より後ろ → 型名 |
| `FindFieldLineInSource` | ソース、型名、欄名 → 下の走査 → 1 始まりの行（型がなければ 0） |
| `LocateScriptField` | フォルダと言語 → 対象ファイルを順に調べる → `ScriptSourceLocation` |

走査の手順:

1. コメントと文字列リテラルを取り除く。行数は変えない。
2. `struct` か `class` の直後に型名がある行を探す。`{` の前に `;` が来れば前方宣言として飛ばす。
3. 本体の直下（波括弧の深さ 1、丸括弧の外）の文字だけを行ごとに集める。
4. 欄名の直後が `=`（`==` は除く）、`;`、`{`、`[`、`,` なら宣言とみなす。
5. 見つからなければ型の行を返し、`fieldFound = false`。

ファイルは、C++ が指定フォルダ直下の `.cpp` / `.h` / `.hpp`（生成プロジェクトが集める範囲と同じ）、C# が再帰の `.cs`（`Generated\` を除く）。
型名と同じ名前のファイルを先に、残りはパスの昇順に調べる。列挙順に結果が左右されないようにするためである。
生文字列と逐語的文字列は区別しないが、改行で通常状態に戻すので影響は 1 行にとどまる。

## 7. テスト

| テスト | 固定している性質 |
|---|---|
| [`AssetOpsSelfTest.cpp`](../../../../src/Editor/Asset/AssetOpsSelfTest.cpp)（`assetops`） | リネーム・移動・複製・削除と `.meta`、各アセットの作成と分類、Undo / Redo、ファイル名の扱い、シェーダ雛形、生成する vcxproj / slnx、ビルドログの解析 |
| [`ScriptSourceLocatorSelfTest.cpp`](../../../../src/Editor/Asset/ScriptSourceLocatorSelfTest.cpp)（`scriptsourcelocator`） | 宣言の形ごとの行番号、型がない場合、ファイルの優先順 |

## 8. 関連

- [Editor/App](../App/README.md)、[Editor/Widgets](../Widgets/README.md)
- [Engine/Asset](../../Engine/Engine/Asset/README.md)
