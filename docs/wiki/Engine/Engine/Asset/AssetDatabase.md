# AssetDatabase — `.meta`、GUID、パスの解決、サブアセットのキー

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AssetDatabase.h`](../../../../../src/Engine/Engine/Asset/AssetDatabase.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/AssetDatabase.cpp)、[`SubAssetMigration.h`](../../../../../src/Engine/Engine/Asset/SubAssetMigration.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/SubAssetMigration.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §10（Identity の行）、§10.2.1、[ADR-019](../../../../adr/ADR-019-guid-subasset-keys.md) |
| 確認したコミット | `2863e97` |

[README.md](README.md) から分けたページ。

## 1. 役割

- `assets\` 以下を走査し、各アセットに `.meta` サイドカーを作るか読む（M23）
- GUID → 現在のパス、パス → GUID、パス → 種別の 3 つの表を持つ
- 自分を `assetkey` / `assetguid` / `importmeta`（[Core/Asset](../../Core/Asset/README.md)）の解決先として差し込む
- ファイルやフォルダの移動を表へ反映する（M30b）
- 旧形式のサブアセット ID を持つ文書を新形式へ書き換える（`subasset::RunMigration`、M74b）

## 2. GUID の決め方（パスハッシュ継承）

新しいアセットの最初の GUID は、そのパスのハッシュ `HashStr(WideToUtf8(NormalizePathKey(path)))` にする（`PathHash`）。これは `.meta` 導入前の `AssetID` と同じ値である。そのため、`.meta` を導入しても既存のシーンとリプレイはビット単位で変わらない（`SimInit.cpp` のコメント「未移動アセットは GUID == path-hash なので既存シーン/リプレイはビット不変」）。

ファイルを移動するときに `.meta` も一緒に移動すれば、GUID は移動前の値のまま残る。`EnsureMeta` は既存の `.meta` があればその GUID を必ず尊重する。

```mermaid
flowchart TD
    A["GuidForPath(path)"] --> B{"byPath_ に<br>正規化パスがある"}
    B -->|"はい"| R1["表の GUID"]
    B -->|"いいえ"| C{"path.meta を読めて<br>guid が 0 でない"}
    C -->|"はい"| R2["その GUID を表に入れて返す"]
    C -->|"いいえ"| D{"createIfMissing"}
    D -->|"真"| E["EnsureMeta で .meta を書く<br>GUID = PathHash"]
    D -->|"偽"| R3["PathHash を返す<br>何も書かない"]
```

解決フック経由（`KeyResolverThunk`）は `createIfMissing = false` で呼ぶ。解決だけで `.meta` を書かないのは、書き出しを Import / Create 側の責務にしているためである（ソースのコメント）。

## 3. 主要な型

### 3.1 `AssetMeta`

| メンバー | 型 | 意味 |
|---|---|---|
| `guid` | `uint64_t` | 安定識別子。初期値は `PathHash` |
| `type` | `AssetType` | 種別 |
| `version` | `int32_t` | `.meta` 形式の版。既定 1。テクスチャは 2 で書く（M39b） |
| `path` | `std::wstring` | 本体ファイルのパス |
| `tex` | `importmeta::TextureImportSettings` | テクスチャのインポート設定。`type` が `Texture` のときだけ意味を持つ |
| `lod` | `importmeta::ModelLodSettings` | モデルの LOD 設定（M90e）。`"lod"` キーがなければ段なし |

`.meta` は JSON で、`guid` は 16 桁の 16 進文字列（`GuidToHex`）で書く。`WriteMeta` は既定値の項目（`filter`、`pixelsPerUnit`、`sprites`、LOD なしの `"lod"`）を書かないので、それらを使わない `.meta` は機能追加の前とバイト単位で一致する。改行は LF のまま書く（`.gitattributes` の規則）。

### 3.2 `AssetType`

拡張子から決める種別で、`Unknown`（0）から `Font` まで 30 個ある。値は追加だけで拡張する（append-only）。`ClassifyPath` は小文字に直したパスの末尾を比べる。`.component.schema.json` や `.physmat.json` のような複合サフィックスを、短いサフィックス（`.schema.json`、`.mat.json`）より先に判定する（最長サフィックス優先）。

### 3.3 `AssetDatabase`

| メンバー | 型 | 意味 |
|---|---|---|
| `byGuid_` | `std::unordered_map<uint64_t, std::wstring>` | GUID → 現在のパス |
| `byPath_` | `std::unordered_map<std::wstring, uint64_t>` | 正規化パス → GUID |
| `typeByPath_` | `std::unordered_map<std::wstring, AssetType>` | 正規化パス → 種別 |

## 4. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `ScanAndSync(assetsRoot)` | 3 つの表を消し、`recursive_directory_iterator` で全ファイルに `SyncOne`（`.meta` 自体は飛ばす）。新規 `.meta` の数をログに出す | `SimInit.cpp`（`InitSimAssets`）、`ModalTools.cpp`、`PerfBenchmark.cpp`、`RunMigration` |
| `SyncOne(path)`（private） | `EnsureMeta` → 3 つの表に登録 | `ScanAndSync`、`MoveAsset` |
| `EnsureMeta(assetPath)`（static） | `.meta` があればその GUID。なければ `PathHash` で作って書く → GUID | `SyncOne`、`GuidForPath`、エディタの新規作成 |
| `GuidForPath(path, createIfMissing)` | 2 節の図 | 解決フック、エディタ |
| `PathForGuid(guid)` | `byGuid_` を引く。なければ空文字列 | `GuidResolverThunk` |
| `FirstGuidOfType(type)` | 指定種別のうち、正規化パスが辞書順で最小のものの GUID。なければ 0 | エディタ |
| `TypeForPath(path)` | 表にあればその種別、なければ `ClassifyPath` | エディタ |
| `MoveAsset(oldPath, newPath)` | `oldPath` と、その配下（`oldKey + L"\\"` で始まるキー）を 3 つの表から外す → `newPath` を走査し直して `SyncOne` | エディタの `AssetOps` |
| `InstallAsKeyResolver()` | `assetkey::Install`、`assetguid::Install`、`importmeta::Install`、`importmeta::InstallModelLod` に自分を渡す | `SimInit.cpp`、`HeadlessSim.cpp`、`ModalTools.cpp`、`RunMigration` |
| `UninstallKeyResolver()`（static） | 4 つのフックを null に戻す | 終了時、`RunMigration` |

`FirstGuidOfType` は、`unordered_map` の走査順ではなくパスの辞書順で 1 件を選ぶ。同じ構成なら常に同じ 1 件になる（ヘッダのコメント）。

`MoveAsset` は表を更新するだけで、ファイルの物理的な移動（`.meta` の同伴を含む）は呼び出し側（`AssetOps::MoveAssetToFolder`）の責務である。`.meta` がついてこなかった場合は、新しいパスのハッシュで採番し直す。

4 つのフックのうち、`importmeta` の 2 つ（`ImportMetaThunk`、`ModelLodThunk`）は表を持たず、毎回ディスクの `.meta` を読む。テクスチャのインポート設定や LOD 設定の変更がすぐ効くようにするためである（ソースのコメント）。

## 5. サブアセットのキー（M74a）と移行（M74b）

### 5.1 キーの形

モデルから取り出したメッシュ、マテリアル、スキン、埋め込みテクスチャの登録名は `"guid://<16hex>#mesh3#part0"` の形をとる。16hex は `assetkey::Resolve(NormalizePathKey(modelPath))`、つまりモデルの `.meta` の GUID である。`AssetID` はこの登録名の `HashStr` になる。

M74a より前の接頭辞は正規化した絶対パスだった。ADR-019 によれば、別々のパスに clone した 2 台のマシンが同じシーンを触った結果、互いが置いたモデルがログもなく描画から消えた。`.meta` の GUID はリポジトリにコミットされるので、どこに clone しても同じ ID になる。

### 5.2 旧 ID の書き換え（`subasset`）

ハッシュは逆算できないので、旧 ID を求めるには「そのファイルを保存したマシンの clone 先」が必要である。`RunMigration` は旧 clone 先のプロジェクトルートを受け取り、全モデルの新キーから「そこに置かれていた場合の旧キー」を組み立てて対応表を作る。

```mermaid
flowchart TD
    A["RunMigration(assetsRoot, legacyRoots, dryRun)"] --> B["ScanAndSync と InstallAsKeyResolver<br>エンジン起動と同じ順序"]
    B --> C["全 .fbx / .glb / .gltf を<br>RegisterAssets でヘッドレス登録"]
    C --> D["AddLegacyMappings<br>新キー → LegacyKeyOf → 旧 ID"]
    D --> E["*.scene.json / *.prefab.json / *.actor.json<br>をパス順に並べる"]
    E --> F["RewriteIds で数値トークンを置換"]
    F --> G{"dryRun"}
    G -->|"偽"| H["書き戻す"]
    G -->|"真"| I["数えるだけ"]
```

| 関数 | 処理 |
|---|---|
| `LegacyKeyOf(key, legacyPrefix)` | `key` の先頭の `"guid://<16hex>"` と同じ綴りの出現を**すべて**旧接頭辞に置き換える。glTF の `"#img:"` は材質キーを丸ごと埋め込むので、接頭辞が 1 回とは限らない。新形式でなければ空文字列 |
| `AddLegacyMappings(resources, assetsRoot, legacyRoots, out)` | 登録済みの新形式キーごとに、モデルの現在パスの `assetsRoot` からの相対位置を、各旧ルートの下に置いた場合の旧 ID → 新 ID を足す。`assetsRoot` の外にあるモデルは飛ばす |
| `RewriteIds(jsonText, map)` | JSON テキストを先頭から読み、文字列リテラルの外にある 20 桁以下の符号なし整数トークンだけを `map` で置き換える |
| `RunMigration(...)` | 上の図。戻り値は終了コード（0 = 成功、1 = 書き込み失敗、2 = assets ルートがない） |

`RewriteIds` が JSON をパースして書き直さずにテキストのまま置き換えるのは、エンジンの `dump` と外部ツール（Python）の書き出しで浮動小数の綴りが違っても、差分をその ID の桁だけに収めて git の差分を読めるようにするためである（★ コメント）。文字列の中は触らないので、名前に長い数字が入っていても誤って置き換えない。

現在の clone 先は旧ルートに自動で含める。このマシンが M74a より前に保存したシーンの旧 ID は、このパス由来だからである。

## 6. 前提と落とし穴

- **`ScanAndSync` は 3 つの表を消してから作り直す。** 起動時に 1 回呼ぶ。エディタでアセットを作った直後は、静的な `EnsureMeta` だけでは表に入らないので、`AssetOps.cpp` が別途対処している（`AssetOps.cpp` のコメント）。
- **解決フックの差し込み順。** `ScanAndSync` → `InstallAsKeyResolver` の順で呼ぶ。逆にすると、キーの GUID がパスハッシュに落ち、実行時と別の ID になる（`RunMigration` のコメント）。`CookedCache::PathFor` もこの解決を使うので、クックファイル名もずれる。
- **スレッド。** フックの解決はメインスレッド専用である（`AssetKeyResolver.h`）。
- **`.meta` の `guid` が 0 なら無効扱い。** `ReadMeta` は `out.guid != 0` を戻り値にする。

## 7. テスト

[`AssetDatabaseSelfTest.cpp`](../../../../../src/Engine/Engine/Asset/AssetDatabaseSelfTest.cpp) の `RunAssetDatabaseSelfTest()`（スイート名 `assetdatabase`）:

| 節 | 固定している性質 |
|---|---|
| 走査 1 | `.meta` を生成し、GUID が `HashStr(normpath)` と一致する |
| 複合サフィックスの分類 | `.actor.json` などが正しい種別になる |
| リネーム、走査 2、走査 3 | `.meta` を同伴移動すると GUID が残る。再走査しても GUID が変わらない（冪等） |
| `MoveAsset` | フォルダ移動で表が更新される |
| KeyResolver、GuidResolver、end-to-end | `HashForPath` が GUID を返し、GUID からパスが引け、再起動相当でもキーが変わらない |
| `.meta` v2 | テクスチャ設定の往復と、v1 の読み込み |

[`SubAssetKeySelfTest.cpp`](../../../../../src/Engine/Engine/Asset/SubAssetKeySelfTest.cpp) の `RunSubAssetKeySelfTest()`（スイート名 `subassetkey`）:

| 節 | 固定している性質 |
|---|---|
| (1) | 接頭辞の綴りと `ParseSubAssetKey` |
| (2) | 同じ `.meta` を持つ同じモデルを別の絶対パスに置いても ID が一致する |
| (3) | `.meta` がなければパスハッシュに落ちて食い違う（(2) の一致が `.meta` 由来である対照） |
| (4) | 凸包クックのソースパスを GUID から引ける |
| (5)〜(7) | 旧 ID の再計算、テキスト置換が数値トークンだけを書き換えること、`RunMigration` の端から端まで |

## 8. 関連

- [README.md](README.md)、[CookedCache.md](CookedCache.md)、[ModelLoading.md](ModelLoading.md)
- [Core/Asset](../../Core/Asset/README.md) — `assetkey`、`assetguid`、`importmeta`
- [Scene/Prefab.md](../Scene/Prefab.md) — `PrefabLibrary::HashForPath` も同じ解決を使う
- [ADR-019](../../../../adr/ADR-019-guid-subasset-keys.md)
- [engine_spec.md](../../../../../engine_spec.md) §10
