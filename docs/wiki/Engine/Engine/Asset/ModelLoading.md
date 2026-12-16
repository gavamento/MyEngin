# モデルの読み込み — glTF / FBX ローダ、`.mmdl` クック、メッシュ LOD

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ModelLoader.h`](../../../../../src/Engine/Engine/Asset/ModelLoader.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/ModelLoader.cpp)、[`FbxLoader.h`](../../../../../src/Engine/Engine/Asset/FbxLoader.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/FbxLoader.cpp)、[`ModelCook.h`](../../../../../src/Engine/Engine/Asset/ModelCook.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/ModelCook.cpp)、[`MeshLodBuilder.h`](../../../../../src/Engine/Engine/Asset/MeshLodBuilder.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/MeshLodBuilder.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §10（Models の行）、§10.2、§10.2.1、[ADR-019](../../../../adr/ADR-019-guid-subasset-keys.md) |
| 確認したコミット | `2863e97` |

[README.md](README.md) から分けたページ。

## 1. 役割

- glTF 2.0（`.glb` / `.gltf`、cgltf）と FBX（`.fbx`、ufbx）を読み、メッシュ、マテリアル、テクスチャ、スキン（`SkinnedModel`）を `RenderResources` に登録する
- `Load` ではノード階層をエンティティ階層として作る。`RegisterAssets` ではエンティティを作らずに登録だけする
- 登録内容を `ModelCookData` に記録して `.mmdl` へクックし、次の起動では再生（Replay）する
- `.meta` の LOD 設定に従って LOD1 以降の index 列を作る（M90e）

## 2. 3 つの入口の違い

両ローダは同じ 4 つの関数を持つ。

| 関数 | エンティティ | キャッシュ | 呼び出し元 |
|---|---|---|---|
| `Load(scene, resources, shaders, path)` | 作る（ルートはファイル名の stem） | 使わない（毎回パース） | エディタのドラッグ＆ドロップ |
| `RegisterAssets(resources, shaders, path, logErrors)` | 作らない | 使う | `RegisterAssetLibraries`（`DemoContent.cpp`）、`RunMigration`、`BuildSettingsWindow.cpp`、`ModalTools.cpp` |
| `ReloadMeshes(resources, shaders, path)` | 作らない | 使う | `ReloadHub.cpp`、`InspectorWindowAssets.cpp` |
| `RegisterSkinnedModels(resources, path)` | 作らない | 使わない | スケルトンだけを登録する（M48g） |

`ReloadMeshes` は `RegisterAssets(..., logErrors = true)` にログを足しただけである。`logErrors = false` は起動時の全走査用で、壊れたファイルや非モデルのファイルでも黙って諦める。

保存済みのシーンを開く経路は `Load` を通らない。`RegisterAssets` を起動時に全モデルへ呼んでおかないと、`MeshRenderer.mesh` / `.material` が指す `AssetID` が誰にも登録されず、モデルが描画されない（`ModelLoader.h` のコメント、M50a）。

## 3. 登録キー

`AssetID` は登録名の `HashStr` なので、キーの綴りが ID そのものである。接頭辞 `lc.keyPrefix` は `assetkey::SubAssetKeyPrefix(path)`（`"guid://<16hex>"`）で、絶対パスは入れない（[AssetDatabase.md](AssetDatabase.md) の 5 節）。

| 種類 | glTF（`ModelLoader.cpp`） | FBX（`FbxLoader.cpp`） |
|---|---|---|
| メッシュ | `%s#mesh%zu#prim%zu` | `%s#mesh%zu#part%zu` |
| マテリアル | `%s#mat%zd`（材質なしは -1） | `%s#mat%u`、なければ `%s#defaultmat` |
| スキン | `%s#skin%zu` | `%s#mesh%u#skin%u` |
| テクスチャ | `#img:<画像名>`、名前がなければ `#img:<材質キー><suffix>` | `%s#tex:%u`（ファイルの `element_id`） |

glTF の名前のない埋め込み画像は、ベースカラーは suffix なし、法線は `#normal`、金属度粗さは `#mr` を付ける。同じキーにすると `CreateFromEncoded` が後から来た画像で上書きし、ベースカラーが法線マップに化けるためである。ベースカラーに suffix を付けないのは、既存の ID と `subasset::LegacyKeyOf` の変換を保つためである（★ コメント）。

## 4. 主要な型（`ModelCook.h`）

`ModelCookData` は「`RegisterAssets` がライブラリへ登録した内容の完全な記録」である。両ローダの登録地点が、登録と同時に追記する（sink）。

| 型 | メンバー | 型 | 意味 |
|---|---|---|---|
| `CookedTexture` | `kind` | `uint8_t` | 0 = 埋め込み（`CreateFromEncoded`）、1 = 外部ファイル（`LoadFile`） |
| | `srgb` | `uint8_t` | sRGB として読むか |
| | `key` | `std::string` | kind 0 のテクスチャキー |
| | `path` | `std::wstring` | kind 1 の解決済み絶対パス。deps にも入る |
| | `bytes` | `std::vector<uint8_t>` | kind 0 のエンコード済み画像。デコードは再生時に行うので `.meta` の設定が効く |
| `CookedMesh` | `key` | `std::string` | 登録名 |
| | `vertices` / `indices` | `std::vector<MeshVertex>` / `std::vector<uint32_t>` | LOD0 |
| | `lodIndices` / `lods` | `std::vector<uint32_t>` / `std::vector<MeshLodLevel>` | LOD1 以降。段なしは両方空 |
| | `skinKey` | `std::string` | 結んだスキンの登録名。空なら結ばれていない（版 7） |
| `CookedMaterial` | `key`、`mat` | `std::string`、`Material` | `Material` は POD。中の `AssetID` はキー由来なので保存してよい |
| `CookedSkin` | `key`、`model` | `std::string`、`SkinnedModel` | スケルトンと全クリップ |
| `ModelCookData` | `lodSettings` | `importmeta::ModelLodSettings` | このクックが使った LOD 設定 |
| | `textures`、`meshes`、`materials`、`skins` | 上の型の配列 | 登録順 |

`AddTexture` / `AddMesh` / `AddMaterial` / `AddSkin` は、同じキーを 2 回目以降は記録しない。フレッシュパースは同じキーを何度も登録し直す（glTF はプリミティブごとの材質、FBX はインスタンスごとのメッシュ）が、同じキーの再登録は同じ内容の上書きなので最終状態は変わらない。重複を記録しないのは、埋め込みテクスチャの blob の重複を避けるためである（ヘッダのコメント）。

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `RegisterMeshWithLods(resources, cook, key, vertices, indices, settings)` | `BuildMeshLods` → `cook` があれば `AddMesh` → `MeshLibrary::Register` → `AssetID`。両ローダのメッシュ登録はここを通る |
| `Serialize(d, out)` | LOD 設定（`Normalize` 済み）→ テクスチャ → メッシュ → マテリアル → スキン（関節、クリップ、トラック）の順に並べる |
| `Deserialize(in, out)` | 境界検査つきで読む。要素数は「最小の直列化サイズ」で残りの長さと突き合わせる。壊れた blob で `false`、落ちない |
| `Replay(resources, shaders, d)` | 下の 6.2 |
| `TryReplayFromCache(resources, shaders, srcPath)` | `ReadValidated(srcPath, kModelExt)` → `Deserialize` → 封印でなければ LOD 設定を `.meta` と比べる → `Replay` → `true`。どこかで外れれば `false` |
| `SaveToCache(srcPath, d)` | `Serialize` → `CookedCache::Write(..., d.ExternalDeps())` |
| `TryLoadCookedMeshVertices(srcPath, meshKey, out)` | `.mmdl` から 1 メッシュの頂点（ボーンウェイト込み）を取り出す。スキン破壊の骨割り当て用（M80j）。`MeshLibrary` の CPU コピーにはボーンウェイトが残らないため |

`kModelExt` は `L".mmdl"`。

## 6. 処理の流れ

### 6.1 `RegisterAssets`（glTF の場合）

```mermaid
flowchart TD
    A["RegisterAssets(path)"] --> B{"TryReplayFromCache"}
    B -->|"ヒット"| Z["true"]
    B -->|"ミス"| C["cgltf_parse_file<br>cgltf_load_buffers"]
    C -->|"失敗"| F["false<br>ReloadHub は Retry"]
    C --> D["LoadContext を作る<br>keyPrefix・baseDir・forward_lit・LOD 設定"]
    D --> E["CookedCache が有効なら<br>lc.cook = cookData"]
    E --> G["メッシュ × プリミティブごとに<br>LoadPrimitiveMesh と LoadMaterial"]
    G --> H["全スキンに LoadSkin"]
    H --> I["SaveToCache(path, cookData)"]
    I --> Z
```

FBX の `RegisterAssets` は、`ufbx_load_file` で読み、メッシュを持つ全ノードに `LoadMeshInto(lc, node, GameObject{})` を呼ぶ点だけが違う。

### 6.2 `Replay`

```mermaid
sequenceDiagram
    participant R as Replay
    participant S as ShaderManager
    participant T as TextureLibrary
    participant M as MeshLibrary
    participant MA as MaterialLibrary
    participant SK as SkinnedModelLibrary
    R->>S: Load("forward_lit")
    R->>T: White()
    R->>T: 記録順に CreateFromEncoded / LoadFile
    R->>M: 記録順に Register(key, ...)
    R->>MA: 記録順に Register(key, mat)
    R->>SK: 記録順に Register(key, model)
    R->>M: skinKey があれば SetSkinModel
```

最初の 2 行は、フレッシュパースが暗黙に行う登録（`Material::shader` の実体と、テクスチャなしの材質が指す白テクスチャの遅延生成）を揃えるためである。メッシュとスキンの結び付けを最後に行うのは、`Register` がメッシュを作り直すので、両方を登録し終えてからでないと結べないためである（ソースのコメント）。

## 7. アルゴリズム解説

### 7.1 座標系の変換

| ローダ | 方法 |
|---|---|
| glTF | 右手系 → 左手系を手動で行う。位置と法線は Z を反転し、巻き順も反転する。ノード行列は `F * M * F`（`F = diag(1, 1, -1)`）の基底変換をしてから分解する |
| FBX | ufbx に任せる。`target_axes = ufbx_axes_left_handed_y_up`、`handedness_conversion_axis = UFBX_MIRROR_AXIS_Z`、`target_unit_meters = 1.0f` |

FBX の `MakeOpts` の ★ コメント:

- `handedness_conversion_axis` は明示的に Z を指定する。既定の NONE はルートのスケール -1 に押し込み、ノードのスケールが負になって破綻する。
- ジオメトリックトランスフォーム（pivot）は ufbx のヘルパーノード（`"geo"`）に任せる。頂点に焼き込むと、ノードを含まないメッシュのキーが複数インスタンス間で衝突し、後勝ちで上書きされる。
- 継承モードは `UFBX_INHERIT_MODE_HANDLING_COMPENSATE` にする。既定の PRESERVE は、親チェーンの単純な積（`JointGlobalFromLocals`）では再現できず、Mixamo のリグで Spine より下が原点に潰れる（`kCookVersion` 4）。

### 7.2 メッシュ LOD の生成（`BuildMeshLods`）

meshoptimizer の `meshopt_simplifyWithAttributes` を使う、エッジ縮約による単純化である。

1. `settings.levels` が 0 以下なら何もしない。三角形が `kMinTrianglesForLod`（16）未満、または index が範囲外なら警告して段なし。
2. **溶接**（`Weld`）。`meshopt_generateVertexRemap` で、位置と属性が同じ頂点を 1 つにまとめた単純化専用の頂点表を作る。FBX は三角形ごとに頂点を持つので、溶接しないと全ての辺が境界になり何も減らない。属性は法線 3、UV 2、スキン付きならボーンウェイト 4 を加えた 5 個か 9 個である。
3. 段ごとに、目標の index 数 = `max(1, floor(LOD0 の三角形数 × ratio[level])) × 3` を求め、**1 つ前の段**を入力にして単純化する。誤差の上限は `kMaxSimplifyError`（0.05、メッシュの大きさに対する比）、境界は `meshopt_SimplifyLockBorder` で固定する。
4. 結果が 3 未満、目標 × `kReachTolerance`（1.25）を超える、または前の段より減っていなければ、その段から先は作らない。
5. 段の画面高さ比は、`.meta` の値か `AutoLodScreenSize(ratio)` = `0.5 × sqrt(ratio)` を使い、前の段 × `kScreenSizeStep`（0.8）より大きくならないように抑える。
6. 溶接後の頂点番号を `toOriginal` で元の頂点バッファの番号に戻して連結する。頂点は変更しない。

属性の重みは `kNormalWeight`、`kUvWeight`、`kBoneWeightWeight` がいずれも 0.5（位置の誤差 1 に対する相対値）。生成は決定的で、同じ入力から同じバイト列になる（ヘッダのコメント）。警告はメッシュのキーごとに 1 回だけ出す（`WarnOnce`、`std::mutex` で保護）。

## 8. 前提と落とし穴

- **`Load` と `RegisterAssets` のキーは厳密に同じにする。** ずれると同じものが別の ID で 2 重に登録される。glTF のスキンの番号は `data->skins` の添字で、`Load` 側も `node->skin - data->skins` で同じ値を作る。
- **`Material` の大きさを変えたら `kCookVersion` を上げる。** `static_assert(sizeof(Material) == 72, ...)` が門番である（[CookedCache.md](CookedCache.md) の 6 節）。
- **LOD 設定の変更は版ではなく `.meta` との比較で検出する。** 封印キャッシュでは比べない。
- **`RegisterSkinnedModels` はキャッシュを通らない。** 毎回パースする。
- **FBX のスキン付きメッシュはノード階層に置かない。** ボーンパレットだけでワールドまで変換するためである（`FbxLoader.cpp` の ★ コメント）。

## 9. テスト

[`MeshLodSelfTest.cpp`](../../../../../src/Engine/Engine/Asset/MeshLodSelfTest.cpp) の `RunMeshLodSelfTest()`（スイート名 `meshlod`）:

| 節 | 固定している性質 |
|---|---|
| (1) | 段の選択関数の境界値 |
| (2) | 生成が単調に減り、決定的で、届かない段は作らない |
| (3) | 登録とクック blob で段表が往復し、LOD0 が変わらない |
| (3b) | GPU で連結した index バッファの作成と、デバイス消失からの復旧（M88）での作り直し |
| (4) | `.meta` の LOD 設定の読み書き |
| (5) | 実ファイル（GLB）で、クックの決定性、キャッシュ経由とフレッシュパースの一致、`.meta` の変更で再クック |
| (6) | 三角形ごとに頂点を持つ FBX（溶接が必要）とスキン付きメッシュ |

クックと再生の一致は [CookedCache.md](CookedCache.md) の `cookedcache` スイートが検査する。

## 10. 関連

- [README.md](README.md)、[CookedCache.md](CookedCache.md)、[AssetDatabase.md](AssetDatabase.md)
- [Renderer/Device](../../Renderer/Device/README.md) — `MeshLibrary`、`MeshLodLevel`、`Material`
- [HotReload](../HotReload/README.md) — `ReloadHub` からの `ReloadMeshes`
- [engine_spec.md](../../../../../engine_spec.md) §10、§10.2
