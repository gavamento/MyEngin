# GpuResources（メッシュ・テクスチャ・マテリアルの台帳）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`GpuResources.h`](../../../../../src/Engine/Renderer/Device/GpuResources.h)、[`GpuResources.cpp`](../../../../../src/Engine/Renderer/Device/GpuResources.cpp) |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6、[ADR-026](../../../../adr/ADR-026-device-lost-recovery.md) |
| 確認したコミット | `2863e97` |

このページは `GpuResources.h` の型を説明する。モジュール全体は [Renderer/Device](README.md)、メッシュとテクスチャの周辺機能は [Renderer/Mesh](../Mesh/README.md) と [Renderer/Texture](../Texture/README.md) を参照。

## 1. 役割

メッシュ・テクスチャ・マテリアルを `AssetID`（名前や正規化パスのハッシュ）で引ける台帳にまとめ、`RenderResources` という束で Engine 層へ渡す。
GPU オブジェクト（`ComPtr<ID3D11Buffer>` など）と、それを作り直すための CPU 側のデータを同じエントリに持つ。これにより、デバイス消失から `AssetID` とポインタを保ったまま GPU 側だけを入れ替えられる（[デバイス消失からの復旧](デバイス消失からの復旧.md)）。

## 2. 全体の形

```mermaid
classDiagram
    class RenderResources {
        MeshLibrary meshes
        TextureLibrary textures
        MaterialLibrary materials
        SkinnedModelLibrary skinnedModels
        FxStackLibrary fxStacks
        Init()
        InitHeadless()
        ReleaseGpu()
        RecreateGpu()
    }
    class MeshLibrary
    class TextureLibrary
    class MaterialLibrary
    class Mesh
    class Texture
    class TextureRecipe
    class Material
    class SurfaceMaterialState
    RenderResources *-- MeshLibrary
    RenderResources *-- TextureLibrary
    RenderResources *-- MaterialLibrary
    MeshLibrary o-- Mesh
    TextureLibrary o-- Texture
    TextureLibrary o-- TextureRecipe
    MaterialLibrary o-- Material
    MaterialLibrary o-- SurfaceMaterialState
```

`skinnedModels` と `fxStacks` は GPU を持たないので、`ReleaseGpu` / `RecreateGpu` の対象外。
`InitHeadless` はヘッドレスの Server 用で、組込みメッシュだけを CPU 側データで登録する（sim が読む `positions` / `indices` を揃えるため）。

## 3. メッシュ

### 3.1 `MeshVertex`（52 バイト）

| メンバ | 型 | 入力要素 |
|---|---|---|
| `position` | `XMFLOAT3` | `POSITION` |
| `normal` | `XMFLOAT3` | `NORMAL` |
| `uv` | `XMFLOAT2` | `TEXCOORD0` |
| `boneIndices[4]` | `uint8_t` | `BLENDINDICES`（`R8G8B8A8_UINT`） |
| `boneWeights` | `XMFLOAT4` | `BLENDWEIGHT`（`R32G32B32A32_FLOAT`） |

スキン属性を末尾に置いているので、非スキンのシェーダー（3 要素のレイアウト）も同じ VB を同じストライドで読める。VB を二重に持たないための配置（コメント）。非スキンメッシュは重み 0 で、スキニング VS 側が恒等変換に戻す。
サーフェスシェーダーの入力レイアウトはこのオフセットを固定値で使う（[Renderer/Shader](../Shader/README.md)）。

### 3.2 `Mesh`

| メンバ | 用途 |
|---|---|
| `vb` / `ib` | GPU バッファ。`ib` は LOD0 の後ろに粗い段を連結して持つ |
| `indexCount` / `lods` / `lodIndices` | LOD0 の本数、段表（M90e）、段 1 以降の index 列。`LodRange(lod)` は段数を超えた指定を最も粗い段へ寄せる |
| `aabbMin` / `aabbMax` | 登録時に頂点から計算するローカル AABB |
| `positions` / `indices` | 物理（メッシュコライダー）、NavMesh、ピッキング用の CPU コピー |
| `normals` / `uvs` | RT のヒット属性用（M46a） |
| `skin` | 復旧で VB を作り直す素材（M88）。全頂点のスキン属性が 0 なら空 |
| `skinModel` | 描画で変形するスキンのキー。FBX のローダとクック再生だけが入れる |
| `revision` | `Register` の通番。再登録で変わり、GPU の作り直しでは変わらない。スキンの保守的 AABB などの派生キャッシュの無効化に使う |

`MeshLibrary` の主な API: `Register` 系、`Get`、`GetDrawable`（描画可能なものだけ）、組込みプリミティブ（`Cube` / `Sphere` / `Plane` / `Quad` / `Cylinder` / `Capsule` / `Wheel` / `WaterPlane`）、`Enumerate`、`ReleaseGpu` / `RecreateGpu`。

## 4. マテリアル

### 4.1 `Material`（64 バイト）

`shader` / `texture` / `normalTex` / `ormTex`（`AssetID`）、`baseColor`、`metallic`、`roughness`、`transparent`、`emissiveIntensity`、`reflectionClass`、`shadingModel` を持つ。GPU オブジェクトは持たない。

- `Material` はクック済みキャッシュ（ModelCook）に `memcpy` で丸ごと書かれ、`CookedCacheSelfTest` が `sizeof(Material)` 全体を比較する。`reflectionClass` まで足すと 60 バイトで、`AssetID` のアラインメント 8 のため 64 に丸められる。暗黙パディングのままだと値が不定になり、同じ入力から作ったクック済みファイルが実行ごとに違ってしまうので、その 4 バイトを明示メンバ `shadingModel` にしている。旧ファイルはここが 0（DefaultLit）として読める。
- `ormTex` が無いときは係数をそのまま使う。glTF は係数を省略すると 1.0 なので、テクスチャを読まないと金属度 1 で真っ黒になる（コメント）。
- `reflectionClass` は範囲外を 4（中立）にする。打ち間違いが 0（Hero、最も重いクラス）に丸まるのを避けるため。

### 4.2 `MaterialLibrary`

- `Register`（名前のハッシュ）と `RegisterAnonymous`（呼び出し側が決める固定キー、エディタのプレビュー用で列挙に出ない）。
- `LoadFromFile`：`.mat.json` を読む。`AssetID` は正規化パスのハッシュ（`HashForPath`）。`MaterialFromJsonText` と同じ本体を通るので、Inspector のプレビューと保存後の見た目が一致する。
- `Default`：灰色の `forward_lit` を遅延生成する。
- サーフェスマテリアル（M79）：`shader` が `*.surface` の短名なら、生テキスト由来の情報を横テーブル `surfaceSources_` に入れる（`propertiesJson`、`boundsPadding`、`doubleSided`、`revision`）。`GetOrBuildSurfaceState` が描画直前にシェーダーを読み、Properties をパックし、Tex2D を解決して `SurfaceMaterialState` を返す。`revision` とシェーダーの世代が前回と同じなら再パックしない。`forSprite` はスプライト用エントリの有無で `ready` を決める。
- 派生マテリアル（M109）：`AcquireDerivedSurface` が（上書き, 元マテリアル）の組ごとに名前なしマテリアルを作る。キーと `paramsFingerprint`（`SurfaceOverrideFingerprint`、Properties を名前順に畳む FNV-1a）と元の `Material` が同じなら作り直さない。`SweepDerivedSurfaces` はその owner の今回の描画で取得されなかった分を捨てる。同じシェーダーの同じ失敗は 1 回だけログに出す。
- `GetSurfaceBoundsPadding` などの横テーブル読み取りは、並列カリングの中で呼ばない（ヘッダのコメント）。

## 5. テクスチャ

### 5.1 `Texture` と `TextureLibrary`

`Texture` は `tex` / `srv` / `width` / `height` / `srgb`。`TextureLibrary` は `LoadFile`（png / tga / jpg / dds、`srgb` 指定、同じ ID は先勝ち）、`CreateSolid`、`White`（遅延生成）、非同期読み込み（`RequestLoadFileAsync` / `PollAsyncLoads` / `WaitForAsyncLoads`、デコードワーカー最大 `kMaxDecodeWorkers = 8`）、`TextureLoadBatch`（RAII で `BeginLoadBatch` / `EndLoadBatch`）、`ReplaceFromFile`（ホットリロード）を持つ。詳細は [Renderer/Texture](../Texture/README.md)。

### 5.2 `TextureRecipe`

| `Kind` | 持つもの | 復旧での作り方 |
|---|---|---|
| `File` | `path`、`srgb`、`mips` | ディスクの現在の内容を読む（ホットリロードと同じ扱い）。消えていれば失敗として数える |
| `Encoded` | エンコード済みバイト列（GLB 埋め込みなど）、`srgb` | 保持したバイトをデコード |
| `Rgba8` | 生 RGBA8、`width` / `height`、`srgb`、`mips` | 保持したバイトをアップロード。単色もここ |

## 6. 前提と落とし穴

- 台帳は `unordered_map` だが、復旧での作り直しは ID 昇順で行う（ログの順序を揃えるため。[Renderer/Mesh](../Mesh/README.md)、[Renderer/Texture](../Texture/README.md)）。
- `Material` のレイアウトを変えるとクック済みキャッシュの互換が崩れる。暗黙パディングを作らないこと。
- `SurfaceMaterialState` の `builtFromRevision` / `builtFromGeneration` は `GetOrBuildSurfaceState` だけが読み書きする。`ReleaseGpu` は `builtFromRevision = 0` にして次回の再パックを強制する（[デバイス消失からの復旧](デバイス消失からの復旧.md) §7）。
- このヘッダは `ID3D11*` を含むので、取り込めるのは規則 16 の許可リストにある場所だけ（[README](README.md) §8.1）。

## 7. 関連

- [Renderer/Device](README.md)、[デバイス消失からの復旧](デバイス消失からの復旧.md)
- [Renderer/Shader](../Shader/README.md)、[サーフェスシェーダー](../Shader/サーフェスシェーダー.md)
