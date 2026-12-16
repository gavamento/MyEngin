# Engine/Asset — アセット DB、モデルの読み込みとクック、地形と破片のアセット

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Asset/`](../../../../../src/Engine/Engine/Asset/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §10（Asset Pipeline）、特に §10.2（Cooked asset cache）、[ADR-019](../../../../adr/ADR-019-guid-subasset-keys.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

アセットファイルを、エンジンが `AssetID` で引けるリソースへ変える層。次を受け持つ。

- `assets\` の走査と `.meta` サイドカーの管理。パス ⇄ GUID の解決（`AssetDatabase`）
- glTF（cgltf）と FBX（ufbx）の読み込み（`ModelLoader`、`FbxLoader`）
- モデルの読み込み結果のクックキャッシュ（`CookedCache`、`ModelCook`）と、メッシュ LOD の生成（`BuildMeshLods`）
- 地形アセット `.terrain.json` のクックとブラシ編集（`TerrainAsset`、`TerrainEdit`）
- 破片アセット `.mfrac` の保存形式（`FractureAsset`）
- サブアセット ID の旧形式からの移行（`subasset`）

次は受け持たない。

- パス → `AssetID` の既定の計算と、解決フックの差し込み口（`assetkey`、`assetguid`、`importmeta`）→ [Core/Asset](../../Core/Asset/README.md)
- メッシュ、マテリアル、テクスチャ、スキンの保管（`MeshLibrary` などの `RenderResources`）→ [Renderer/Device](../../Renderer/Device/README.md)
- ファイル変更の検知と振り分け（`ReloadHub`）→ [HotReload](../HotReload/README.md)
- プレハブ（`.actor.json` / `.prefab.json`）の登録 → [Scene/Prefab.md](../Scene/Prefab.md)
- 起動時の全アセット登録（`RegisterAssetLibraries`）→ `src/Engine/Engine/Demo/`（[Demo](../Demo/README.md)）

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`AssetDatabase.h`](../../../../../src/Engine/Engine/Asset/AssetDatabase.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/AssetDatabase.cpp) | `.meta` の生成と読み書き、GUID ⇄ パスの表、種別判定。[AssetDatabase.md](AssetDatabase.md) |
| [`CookedCache.h`](../../../../../src/Engine/Engine/Asset/CookedCache.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/CookedCache.cpp) | クックファイルのヘッダ検証と書き出し。`kCookVersion`。[CookedCache.md](CookedCache.md) |
| [`ModelCook.h`](../../../../../src/Engine/Engine/Asset/ModelCook.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/ModelCook.cpp) | モデルのクック結果 `.mmdl` の形式と再生（Replay）。[ModelLoading.md](ModelLoading.md) |
| [`ModelLoader.h`](../../../../../src/Engine/Engine/Asset/ModelLoader.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/ModelLoader.cpp) | glTF 2.0 ローダ。[ModelLoading.md](ModelLoading.md) |
| [`FbxLoader.h`](../../../../../src/Engine/Engine/Asset/FbxLoader.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/FbxLoader.cpp) | FBX ローダ。[ModelLoading.md](ModelLoading.md) |
| [`MeshLodBuilder.h`](../../../../../src/Engine/Engine/Asset/MeshLodBuilder.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/MeshLodBuilder.cpp) | meshoptimizer によるメッシュ LOD の生成。[ModelLoading.md](ModelLoading.md) |
| [`CgltfImpl.cpp`](../../../../../src/Engine/Engine/Asset/CgltfImpl.cpp) | `CGLTF_IMPLEMENTATION` を定義する唯一の翻訳単位 |
| [`UfbxImpl.cpp`](../../../../../src/Engine/Engine/Asset/UfbxImpl.cpp) | `ufbx.c` を取り込む唯一の翻訳単位。サードパーティの警告を `#pragma warning(push, 0)` で抑える |
| [`TerrainAsset.h`](../../../../../src/Engine/Engine/Asset/TerrainAsset.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/TerrainAsset.cpp) | 地形のクック（`.mterr`）。[TerrainAsset.md](TerrainAsset.md) |
| [`TerrainEdit.h`](../../../../../src/Engine/Engine/Asset/TerrainEdit.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/TerrainEdit.cpp) | 地形のブラシ、Undo パッチ、サイドカー `.terrain.edit`。[TerrainAsset.md](TerrainAsset.md) |
| [`FractureAsset.h`](../../../../../src/Engine/Engine/Asset/FractureAsset.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/FractureAsset.cpp) | 破片アセット `.mfrac` の直列化。5.3 節 |
| [`SubAssetMigration.h`](../../../../../src/Engine/Engine/Asset/SubAssetMigration.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/SubAssetMigration.cpp) | `--migrate-subasset-ids` の本体。[AssetDatabase.md](AssetDatabase.md) |
| [`AssetDatabaseSelfTest.h`](../../../../../src/Engine/Engine/Asset/AssetDatabaseSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/AssetDatabaseSelfTest.cpp) | GUID の継承、リネーム耐性、解決フック |
| [`CookedCacheSelfTest.h`](../../../../../src/Engine/Engine/Asset/CookedCacheSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/CookedCacheSelfTest.cpp) | クックの決定性、無効化、封印、地形クック |
| [`MeshLodSelfTest.h`](../../../../../src/Engine/Engine/Asset/MeshLodSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/MeshLodSelfTest.cpp) | LOD の生成、クック、`.meta`、選択 |
| [`SubAssetKeySelfTest.h`](../../../../../src/Engine/Engine/Asset/SubAssetKeySelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Asset/SubAssetKeySelfTest.cpp) | `guid://` 接頭辞と旧 ID の移行 |

分割ページ:

| ページ | 内容 |
|---|---|
| [AssetDatabase.md](AssetDatabase.md) | `.meta`、GUID、パスハッシュ継承、解決フック、サブアセットのキーと移行 |
| [CookedCache.md](CookedCache.md) | クックファイルのヘッダ、無効化の判定、封印キャッシュ、`kCookVersion` の履歴 |
| [ModelLoading.md](ModelLoading.md) | glTF / FBX ローダ、登録キー、`.mmdl` の形式と再生、メッシュ LOD |
| [TerrainAsset.md](TerrainAsset.md) | 地形のクック、手続き生成、スプラットの量子化、ブラシ編集 |

## 3. 全体図

```mermaid
flowchart TD
    FS["assets\ のファイル<br>本体 + .meta"]
    ADB["AssetDatabase<br>GUID ⇄ パス"]
    AK["assetkey / assetguid / importmeta<br>Core/Asset のフック"]
    ML["ModelLoader / FbxLoader"]
    MC["ModelCook<br>ModelCookData"]
    CC["CookedCache<br>cache\cooked\*.mmdl"]
    LOD["BuildMeshLods"]
    RR["RenderResources<br>MeshLibrary ほか"]
    TA["TerrainAsset<br>.mterr"]
    FS --> ADB
    ADB -->|"InstallAsKeyResolver"| AK
    ML -->|"SubAssetKeyPrefix"| AK
    ML --> LOD
    ML -->|"登録と同時に追記"| MC
    MC <-->|"Serialize / ReadValidated"| CC
    ML -->|"Register(key)"| RR
    MC -->|"Replay"| RR
    TA <--> CC
```

`AssetDatabase` は `Core/Asset` のフックへ自分を差し込むだけで、ローダは `AssetDatabase` を直接知らない。Core 層が Engine 層を知らないようにするための関数ポインタ注入である（`AssetKeyResolver.h` のコメント）。

## 4. 主要な型（概要）

詳細は各ページにある。ここでは型どうしの関係だけを示す。

| 型 | ページ | 一言 |
|---|---|---|
| `AssetType` | [AssetDatabase.md](AssetDatabase.md) | 拡張子から決めるアセット種別。追加だけで拡張する（append-only） |
| `AssetMeta` | [AssetDatabase.md](AssetDatabase.md) | `.meta` の中身。`guid`、`type`、`version`、テクスチャ設定、LOD 設定 |
| `AssetDatabase` | [AssetDatabase.md](AssetDatabase.md) | 3 つの表（GUID → パス、パス → GUID、パス → 種別） |
| `ModelCookData` | [ModelLoading.md](ModelLoading.md) | 1 モデル分の登録内容の記録 |
| `TerrainData` | [TerrainAsset.md](TerrainAsset.md) | ハイトマップ、スプラット、レイヤ |
| `FractureData` | 5.3 節 | 破片ごとのメッシュ、凸包、隣接 |

## 5. 主要な処理

### 5.1 アセット ID からリソースが得られるまで

`AssetID` は「登録名の `HashStr`」である。`MeshLibrary::Register` は `AssetID{ HashStr(name) }` を ID にする。モデルのサブアセット（メッシュ、マテリアル、スキン、埋め込みテクスチャ）の登録名は `"guid://<16hex>#mesh0#prim0"` の形で、16hex はモデルの `.meta` の GUID である（M74a、[AssetDatabase.md](AssetDatabase.md)）。シーンの `MeshRenderer` などは、この `AssetID` を値として保存している。

保存済みのシーンを開く経路はローダの `Load` を通らない。起動時の走査 `RegisterAssetLibraries`（`DemoContent.cpp`）が全モデルに `RegisterAssets` を呼び、エンティティを作らずにサブアセットを登録しておく。ソースのコメントは「保存済みシーンをロードする経路は ModelLoader::Load を通らないので、ここが唯一の登録口」としている。

```mermaid
sequenceDiagram
    participant SI as SimInit
    participant DB as AssetDatabase
    participant DC as RegisterAssetLibraries
    participant L as ModelLoader / FbxLoader
    participant MC as ModelCook
    participant CC as CookedCache
    participant R as MeshLibrary ほか
    SI->>DB: ScanAndSync(assetsRoot)
    SI->>DB: InstallAsKeyResolver()
    SI->>CC: Configure(cookedDir, useCookCache)
    DC->>L: RegisterAssets(path, logErrors=false)
    L->>MC: TryReplayFromCache(path)
    MC->>CC: ReadValidated(path, ".mmdl")
    alt ヒット
        MC->>R: Replay（記録どおり Register）
    else ミス
        L->>L: cgltf / ufbx でパース
        L->>R: Register(guid キー)
        L->>MC: SaveToCache(path, cookData)
        MC->>CC: Write
    end
    Note over R: 描画は AssetID で MeshLibrary を引く
```

`ScanAndSync` と `InstallAsKeyResolver` は `SimInit.cpp` の `InitSimAssets`、`CookedCache::Configure` は同じファイルの `ConfigureSimCaches` が呼ぶ。`HeadlessSim.cpp` も `InstallAsKeyResolver` を呼ぶ。

ドラッグ＆ドロップでモデルを置くとき（`ModelLoader::Load` / `FbxLoader::Load`）は、キャッシュを使わず毎回パースし、エンティティの階層を作る。キーの作り方は `RegisterAssets` と同じなので、同じ `AssetID` に同じ内容が登録される。

### 5.2 ファイル変更の検知から再読み込みまで

```mermaid
flowchart TD
    W["FileWatcher<br>assets\ を再帰監視"] --> U["ReloadHub::Update<br>毎フレーム DrainChanges"]
    U --> H["HandleChange(path)<br>拡張子で種別を引く"]
    H -->|".glb / .gltf"| G["ModelLoader::ReloadMeshes"]
    H -->|".fbx"| F["FbxLoader::ReloadMeshes"]
    H -->|".actor.json ほか"| P["PrefabLibrary と<br>PropagateBaseChange"]
    G --> RA["RegisterAssets"]
    F --> RA
    RA --> C{"キャッシュは有効か<br>size / mtime / 内容ハッシュ"}
    C -->|"有効"| RP["Replay"]
    C -->|"無効"| PA["パースして同じキーで Register<br>SaveToCache"]
    RP --> SW["同じ AssetID の中身が差し替わる"]
    PA --> SW
    RA -->|"失敗"| RT["Retry<br>次のフレームに再試行<br>上限 kReloadRetryMax = 60 回"]
```

`ReloadMeshes` の実体は `RegisterAssets` にログを足しただけである。同じ登録名で `Register` し直すと、`AssetID` は変わらずに中身（GPU バッファ）だけが差し替わる。エンティティ側は `AssetID` で参照しているので、何も書き換えずに新しいメッシュが見える（`ModelLoader.h` のコメント、M3）。

ファイルを書き換えた直後に `RegisterAssets` が呼ばれると、キャッシュのヘッダの `srcSize` か `srcMtime` が食い違うので、キャッシュは外れてパースし直しになる（[CookedCache.md](CookedCache.md) の 4 節）。パースに失敗すると（書き込み途中など）`ReloadResult::Retry` を返し、`ReloadHub` が次のフレームにやり直す。

Inspector から `.meta` の設定を変えたときも、`InspectorWindowAssets.cpp` が `ReloadMeshes` を呼ぶ。LOD 設定の変更は、`TryReplayFromCache` が blob の中の設定と現在の `.meta` を比べて検出する。

地形（`.terrain.json`）は `ReloadHub` の振り分け表に入っていない。地形は `TerrainAsset::Load` を呼ぶ側（`TerrainColliderLibrary`、エディタの `SceneViewWindow` など）が読み込む。

### 5.3 破片アセット（`FractureAsset`）

エディタで焼いた Voronoi 分割の結果を保存する形式で、拡張子は `kFractureExt`（`L".mfrac"`）、形式版は `kVersion`（1）。

| 型 | 主なメンバー |
|---|---|
| `FractureData` | `sourceMeshHash`、`seed`、`pieceCount`、`openMeshMode`、`voxelResolution`、`mergedCount`、`droppedNeighborTotal`、`pieces` |
| `PieceRecord` | `origin`（ソース空間の体積重心）、`volume`、`outerVerts` / `outerIndices`、`capVerts` / `capIndices`、`hull`（`ConvexHullData`）、`neighbors`（相手 index 昇順、32 本まで）、`boneName` |
| `NeighborRecord` | `pieceIndex`、`area` |

`Serialize` は同じ入力から同じバイト列を作る（Debug/Release 一致の前提）。`Deserialize` は境界を検査し、壊れた blob でも `false` を返すだけで落ちない。`Save` は `WriteFileReplacing` で書き切れたときだけ置き換える。読み込みは `FractureLibrary.cpp`（Physics）が行う。テストは `src/Engine/Engine/Physics/Fracture/` の `FractureSelfTest.cpp` と `FractureSkinSelfTest.cpp` にある。

## 6. `kCookVersion` の意味

`CookedCache::kCookVersion`（現在 8）は、クックファイルの**中身（blob）の形式**の版である。クックファイルのヘッダに書かれ、`ReadValidated` は値が違えばキャッシュを捨てる。ヘッダの他の検査（サイズ、時刻、内容ハッシュ、パス）はソースファイルの変化を見るだけで、blob の中身は見ない。だから「ソースは同じだが、エンジンの読み方や blob の並びが変わった」ときは、版を上げる以外に古いキャッシュを捨てる方法がない。

```mermaid
flowchart LR
    A["blob の並びを変えた<br>Material の大きさが変わった<br>登録キーの形が変わった<br>ローダの解釈が変わった"] --> B["kCookVersion を上げる"]
    B --> C["全 .mmdl / .mterr / .mpcm の<br>ヘッダの version が不一致"]
    C --> D["ReadValidated が false"]
    D --> E["次の起動でフレッシュパース<br>新しい版で書き直す"]
```

`ModelCook.cpp` の `static_assert(sizeof(Material) == 72, ...)` などが門番で、構造体の大きさが変わるとコンパイルエラーになり、版の上げ忘れを防ぐ。版ごとの理由は [CookedCache.md](CookedCache.md) の 6 節にまとめた。`kCookVersion` は製品の版（`kEngineVersion`）とは別に管理する番号である（AGENTS.md の「版」節）。

## 7. 前提と落とし穴

- **サブアセットのキーに絶対パスを入れない。** 接頭辞は `assetkey::SubAssetKeyPrefix(path)`（`guid://<16hex>`）を使う。絶対パスにすると、シーンに保存した ID が clone 先に依存し、別のマシンではモデルがログもなく描画から消える（`AssetKeyResolver.h`、M74a、ADR-019）。
- **`ModelLoader::Load` と `RegisterAssets` のキーを一致させる。** ずれると同じものが別の `AssetID` で 2 重に登録される。
- **glTF と FBX で座標系の変換方法が違う。** glTF は手動で Z を反転し、FBX は ufbx に変換させる（`target_axes = ufbx_axes_left_handed_y_up`、`handedness_conversion_axis = UFBX_MIRROR_AXIS_Z`）。片方を触るときは両方を確かめる（★ コメント）。
- **クックの再生はフレッシュパースとビット同一が契約。** Replay の登録列が変わると、Replay の決定性検証（`replay_verify.bat`）が壊れる。
- **スレッド。** `assetkey` / `assetguid` の解決はメインスレッド専用である（`AssetKeyResolver.h`）。`CookedCache::Write` は複数プロセスの同時書き込みに備えて一時ファイル名に PID を混ぜる。
- **地形のクックはバイト決定論。** 地形の画素は sim の地形コリジョン（`TerrainColliderLibrary`）でワールドハッシュに入る（[TerrainAsset.md](TerrainAsset.md)）。

## 8. テスト

| スイート名 | 関数 | 主な検査 |
|---|---|---|
| `assetdatabase` | `RunAssetDatabaseSelfTest` | [AssetDatabase.md](AssetDatabase.md) の 7 節 |
| `cookedcache` | `RunCookedCacheSelfTest` | [CookedCache.md](CookedCache.md) の 8 節 |
| `meshlod` | `RunMeshLodSelfTest` | [ModelLoading.md](ModelLoading.md) の 8 節 |
| `subassetkey` | `RunSubAssetKeySelfTest` | [AssetDatabase.md](AssetDatabase.md) の 7 節 |

スイートの登録は `src/Editor/SelfTest/SelfTestSuites.cpp` にあり、4 つとも Fast 層である。地形のブラシとパッチは `src/Editor/SelfTest/TerrainSelfTest.cpp` が検査する。

## 9. 関連

- [Core/Asset](../../Core/Asset/README.md) — `assetkey`、`assetguid`、`importmeta`
- [Renderer/Device](../../Renderer/Device/README.md) — `MeshLibrary`、`TextureLibrary`、`MaterialLibrary`
- [HotReload](../HotReload/README.md) — `ReloadHub`
- [Scene/Prefab.md](../Scene/Prefab.md) — 構成アセット
- [engine_spec.md](../../../../../engine_spec.md) §10、§10.2
- [ADR-019 GUID によるサブアセットキー](../../../../adr/ADR-019-guid-subasset-keys.md)
