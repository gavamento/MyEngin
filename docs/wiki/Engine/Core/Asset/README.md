# Core/Asset — アセット解決フック

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Core/Asset/`](../../../../../src/Engine/Core/Asset/) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md)（アセットの GUID と .meta の章） |
| 確認したコミット | `2863e97` |

## 1. 役割

Core 層と Renderer 層のローダが、Engine 層の `AssetDatabase` を直接参照せずに、次の 3 種類の問い合わせをするための「関数ポインタの差し込み口」を持つ。

- パス → `AssetID` のキー（`assetkey::Resolve`）
- GUID → 現在のファイルパス（`assetguid::ResolvePath`）
- パス → `.meta` のインポート設定（`importmeta::Resolve`、`importmeta::ResolveModelLod`）

ソースのコメントにあるとおり、「Core は Engine を知らない」という層の規約を守るため、上位層が関数ポインタを注入する方式を取る。`prof::` や `jobs::` と同じ流儀である。

次は受け持たない。

- GUID と `.meta` の管理、ファイル移動の追跡 → `AssetDatabase`（[Engine/Engine/Asset](../../Engine/Asset/README.md)）
- テクスチャやモデルの実際の読み込み → [Engine/Renderer/Device](../../Renderer/Device/README.md)、[Engine/Engine/Asset](../../Engine/Asset/README.md)

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`AssetKeyResolver.h`](../../../../../src/Engine/Core/Asset/AssetKeyResolver.h) / [`.cpp`](../../../../../src/Engine/Core/Asset/AssetKeyResolver.cpp) | パス → キーのフック。モデル由来サブアセットの `guid://` キーの生成と解析 |
| [`AssetGuidResolver.h`](../../../../../src/Engine/Core/Asset/AssetGuidResolver.h) / [`.cpp`](../../../../../src/Engine/Core/Asset/AssetGuidResolver.cpp) | GUID → 現在パスのフック（M39a） |
| [`ImportMetaResolver.h`](../../../../../src/Engine/Core/Asset/ImportMetaResolver.h) / [`.cpp`](../../../../../src/Engine/Core/Asset/ImportMetaResolver.cpp) | テクスチャのインポート設定（M39b）、スプライトのスライス（M94）、モデルの LOD 設定（M90e）の型とフック |

このフォルダに SelfTest はない。`guid://` キーの性質は Engine 層の `SubAssetKeySelfTest.cpp` が確かめる（[9. テスト](#9-テスト)）。

## 3. 全体図

```mermaid
flowchart LR
    DB["AssetDatabase<br>(Engine 層)"]
    IK["InstallAsKeyResolver()"]
    AK["assetkey::Install"]
    AG["assetguid::Install"]
    IM["importmeta::Install<br>InstallModelLod"]
    GR["GpuResources<br>(Renderer 層)"]
    AN["Animation / SpriteAnim<br>AnimatorController"]
    CC["CookedCache"]
    ED["InspectorWindow など<br>(Editor)"]
    DB --> IK
    IK --> AK
    IK --> AG
    IK --> IM
    GR -->|"Resolve / ResolvePath"| AK
    GR --> AG
    GR --> IM
    AN --> AK
    CC --> AK
    ED --> AG
```

## 4. 主要な型

### 4.1 フックの関数型

| 型 | シグネチャ | 未設定時の既定 |
|---|---|---|
| `assetkey::ResolverFn` | `uint64_t (*)(void* user, const std::wstring& normalizedPath)` | `HashStr(WideToUtf8(normalizedPath))`（パスのハッシュ） |
| `assetguid::ResolvePathFn` | `std::wstring (*)(void* user, uint64_t guid)` | 空文字列（未解決） |
| `importmeta::ResolveFn` | `bool (*)(void* user, const std::wstring& path, TextureImportSettings& out)` | `false`（未解決） |
| `importmeta::ModelLodResolveFn` | `bool (*)(void* user, const std::wstring& path, ModelLodSettings& out)` | `false`、`out` は段なしの既定値 |

各 `.cpp` は匿名名前空間に `g_fn` と `g_user`（LOD 用は `g_lodFn` と `g_lodUser`）を持つ。どれもグローバル変数で、同期はしない。

### 4.2 `importmeta::SpriteSlice`

テクスチャ内の 1 スプライト（M94）。

| 名前 | 型 | 既定値 | 意味 |
|---|---|---|---|
| `id` | `uint32_t` | 0 | 1 以上でテクスチャ内で一意。改名や並べ替えで変わらない |
| `name` | `char[64]` | 空 | 表示名 |
| `x`, `y`, `w`, `h` | `int32_t` | 0 | 矩形。画素単位、左上原点 |
| `pivotX`, `pivotY` | `float` | 0.5 | ピボット。0..1、左下原点 |
| `borderL`, `borderB`, `borderR`, `borderT` | `int32_t` | 0 | 9 スライスの縁。左・下・右・上の画素数 |

### 4.3 `importmeta::TextureImportSettings`

`.meta` v2 のテクスチャ設定。既定値は「`.meta` が無いときの挙動」と同じになるように決めてある。

| 名前 | 型 | 既定値 | 意味 |
|---|---|---|---|
| `srgb` | `int32_t` | 0 | 0 = auto（ロードする側のヒント）、1 = on（`_SRGB`）、2 = off（UNORM） |
| `generateMips` | `int32_t` | 1 | 0 = mip0 のみ、1 = フルチェーン |
| `compress` | `int32_t` | 0 | DDS への Cook。0 = auto（BC1/BC3 自動）、1 = none（RGBA8 非圧縮） |
| `filter` | `int32_t` | 0 | `Sprite2D` のサンプラ。0 = auto（linear）、1 = linear、2 = point。UI の画像は 1 のときだけ linear、0 と 2 は point |
| `pixelsPerUnit` | `int32_t` | `kDefaultPixelsPerUnit`（100） | 1 ワールド単位あたりの画素数 |
| `sprites` | `std::vector<SpriteSlice>` | 空 | 空ならスライスなしで、`.meta` に書かない |

`NextSpriteId()` は既存の最大 `id` + 1 を返す。途中のスライスを消しても、他の `id` は動かない。サンプラのアドレスモード（wrap）は、サンプラがパス単位のため v1 では見送ったとコメントにある。

### 4.4 `importmeta::ModelLodSettings`

`.meta` の `"lod"`（M90e）。

| 名前 | 型 | 既定値 | 意味 |
|---|---|---|---|
| `kMaxExtraLevels` | `static constexpr int` | 3 | LOD0 に加える段の最大数。合計 4 段 |
| `levels` | `int32_t` | 0 | 追加の段数。0 は段なしで、従来と同じ結果になる |
| `ratio` | `float[3]` | 0.5, 0.25, 0.125 | 段 k の三角形数 = LOD0 × `ratio[k-1]` |
| `screenSize` | `float[3]` | 0, 0, 0 | 段 k へ落とす画面高さ比。0 は比から自動 |

`Normalize()` は `levels` を 0..3 に収め、`ratio` を 0.01..0.95、`screenSize` を 0..1 に切り詰める。使わない段は既定値へ戻す。コメントによると、blob に書く値を 1 通りにして比較を安定させるためである。`operator==` は既定の比較。

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元（Grep で確認） |
|---|---|---|
| `assetkey::Install(fn, user)` | フックを差し替える。`fn = nullptr` で既定に戻す | `AssetDatabase::InstallAsKeyResolver` / `UninstallKeyResolver` |
| `assetkey::Resolve(normalizedPath)` | フックがあれば呼ぶ。なければパスのハッシュ | `GpuResources.cpp`、`Animation.cpp`、`SpriteAnim.cpp`、`AnimatorController.cpp`、`CookedCache.cpp` |
| `assetkey::SubAssetKeyPrefix(modelPath)` | `Resolve(NormalizePathKey(modelPath))` の GUID を `guid://` + 16 桁小文字 16 進にする | `ModelLoader.cpp`、`FbxLoader.cpp`、`FractureLibrary.cpp`、`SubAssetKeySelfTest.cpp` |
| `assetkey::ParseSubAssetKey(key, guidOut)` | `guid://` と 16 桁の 16 進を読む。直後が終端か `#` 以外なら `false` | `SubAssetKeySelfTest.cpp` ほか |
| `assetkey::SourcePathForSubAssetKey(meshName)` | `ParseSubAssetKey` → `assetguid::ResolvePath`。解決できなければ空 | `ConvexColliderLibrary.cpp`、`ModalSoundLibrary.cpp`、`InspectorWindow.cpp` |
| `assetguid::Install` / `ResolvePath(guid)` | `guid == 0` か未設定なら空文字列 | `GpuResources.cpp`、`FxStackLibrary.cpp`、`InspectorWindow*.cpp`、`SpriteAnimEditor.cpp` |
| `importmeta::Resolve(path, out)` | フックが無ければ `false`。呼び出し側は既定値を使う | `GpuResources.cpp`（テクスチャのロード 3 か所）、`InspectorWindow.cpp` |
| `importmeta::ResolveModelLod(path, out)` | `out` を既定に初期化 → フックが `true` なら `Normalize()` → `levels > 0` を返す | `ModelLoader.cpp`、`FbxLoader.cpp`、`ModelCook.cpp` |

`SubAssetKeyPrefix` の書式は次のとおり。

```cpp
// ★16 桁固定・小文字。.meta の "guid" と同じ綴りにしておくと、ログのキーから .meta を grep できる
std::snprintf(buf, sizeof(buf), "%.*s%016llx", static_cast<int>(kSubAssetKeyScheme.size()),
              kSubAssetKeyScheme.data(), static_cast<unsigned long long>(guid));
```

## 6. 処理の流れ

`AssetDatabase` 側の差し込み関数（`KeyResolverThunk` など）は [`AssetDatabase.cpp`](../../../../../src/Engine/Engine/Asset/AssetDatabase.cpp) にある。

```mermaid
sequenceDiagram
    participant L as "TextureLibrary 等"
    participant K as "assetkey"
    participant D as "AssetDatabase"
    L->>K: Resolve(NormalizePathKey(path))
    alt フックあり
        K->>D: KeyResolverThunk
        D-->>K: GuidForPath(createIfMissing=false)
    else フックなし
        K-->>K: HashStr(WideToUtf8(path))
    end
    K-->>L: AssetID の値
```

`KeyResolverThunk` は `createIfMissing=false` で呼ぶ。解決だけを行い、`.meta` を書き出さない。`ImportMetaThunk` と `ModelLodThunk` はテーブルを持たず、毎回 `path + L".meta"` をディスクから読む。Import Settings の変更が次のロードで即反映されるようにするためとコメントにある。

## 7. アルゴリズム解説

サブアセットの登録名は `guid://<16hex>#mesh3#part0` の形をとる。`AssetID` はこの登録名の `HashStr` である。16 桁の部分はモデルの `.meta` の GUID で、`.meta` が無いファイルや、フック未設定の SelfTest ではパスのハッシュになる。

`ParseSubAssetKey` は 16 進数字を 1 文字ずつ `v = (v << 4) | d` で読む。計算量は O(1)（16 文字固定）。大文字の `A`〜`F` は受け付けない。

## 8. 前提と落とし穴

- **★サブアセットキーの接頭辞に正規化した絶対パスを使ってはいけない。** シーン JSON に保存したサブアセット ID がチェックアウト先に依存し、clone 先が違うと他人が置いたモデルがログも無く描画から消える。GUID は `.meta` ごとコミットされるので、clone 先やアセットの移動に関係なく同じ ID になる。
- **`assetkey::Resolve` の引数は `NormalizePathKey` 済みであること。** 呼び出し側の責務とヘッダに書いてある。
- **スレッド。** すべての `Install` と `Resolve` はメインスレッド専用。グローバル変数を同期なしで読み書きする。
- **フック未設定でも動く。** SelfTest や Runtime の一部はフックなしで走る。そのときキーはパスのハッシュ、GUID 解決は空、インポート設定は既定値になる。`SourcePathForSubAssetKey` が空を返すと、Cook はその場生成（毎起動焼き直し）の扱いになる。
- **寿命。** `user` に渡した `AssetDatabase` が先に破棄される場合は、`UninstallKeyResolver` で外す必要がある。

## 9. テスト

このフォルダ専用の SelfTest はない。次が関係する性質を確かめる。

| テスト | 固定している性質 |
|---|---|
| [`SubAssetKeySelfTest.cpp`](../../../../../src/Engine/Engine/Asset/SubAssetKeySelfTest.cpp) | `SubAssetKeyPrefix` の書式、`ParseSubAssetKey` が `builtin://cube`・絶対パス・桁不足・16 桁直後の余分な文字を拒否すること、未知 GUID の `ResolvePath` が空であること |
| [`AssetDatabaseSelfTest.cpp`](../../../../../src/Engine/Engine/Asset/AssetDatabaseSelfTest.cpp) | 移動後のパスでも `assetkey::Resolve` が同じ GUID を返すこと |

## 10. 関連

- [Engine/Engine/Asset](../../Engine/Asset/README.md) — `AssetDatabase`、`.meta`、Cook
- [Engine/Renderer/Device](../../Renderer/Device/README.md) — テクスチャのロード
- [Core/Util](../Util/README.md) — `HashStr`
- [Core](../README.md) — Core 層の入口
