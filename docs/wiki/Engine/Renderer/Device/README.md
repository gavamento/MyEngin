# Renderer/Device — D3D11 デバイス、スワップチェーン、GPU リソース

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Renderer/Device/`](../../../../../src/Engine/Renderer/Device/) |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6.3（DirectX 11 Abstraction）、§6.13（Device loss and recovery）、[ADR-026](../../../../adr/ADR-026-device-lost-recovery.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

描画の土台になる D3D11 のオブジェクトを所有するフォルダ。次を受け持つ。

- D3D11 デバイスと即時コンテキストの作成・破棄、HARDWARE → WARP のフォールバック、デバッグレイヤのメッセージ転送（`GraphicsDevice`）
- flip-model のスワップチェーン、バックバッファの RTV、深度バッファ（`SwapChain`）
- デバイス消失の検出に使う値（`Present` の HRESULT、`GetDeviceRemovedReason`）と、復旧で使う「旧デバイスの外部参照数」の測定
- オフスクリーンの描画先 `RenderTexture` と 3D テクスチャ `VolumeTexture`
- メッシュ・テクスチャ・マテリアルの台帳（`MeshLibrary`、`TextureLibrary`、`MaterialLibrary`、まとめて `RenderResources`）→ 詳細は [GpuResources.md](GpuResources.md)
- GPU 時間の計測（`GpuTimer`）、GPU メモリの見積もり（`gpumem`）、構造化バッファ・定数バッファ作成の補助（`gpubuf`）
- マテリアルのシェーディングモデルの番号と、`.mat.json` の一部キーの読み方（`ShadingModel`、`ParseShadingModelJson`、`ParseReflectionClassJson`）

次は受け持たない。

- デバイス消失の検出点の配置と、復旧の手順そのもの（全 GPU 所有者の解放と再作成の順序）→ `src/Engine/Engine/Loop/`（[Engine/Loop](../../Engine/Loop/README.md)）。このフォルダの部品を使う流れは [デバイス消失からの復旧.md](デバイス消失からの復旧.md) にまとめた
- シェーダーのコンパイル → [Renderer/Shader](../Shader/README.md)
- 描画パスとパイプライン → [Renderer/Pipeline](../Pipeline/README.md)、[Renderer/Passes](../Passes/README.md)、[Renderer/PostFx](../PostFx/README.md)、[Renderer/RayTracing](../RayTracing/README.md)

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`GraphicsDevice.h`](../../../../../src/Engine/Renderer/Device/GraphicsDevice.h) / [`.cpp`](../../../../../src/Engine/Renderer/Device/GraphicsDevice.cpp) | デバイスとコンテキストの所有者。作成、作り直し、参照数の測定、デバッグメッセージ |
| [`SwapChain.h`](../../../../../src/Engine/Renderer/Device/SwapChain.h) / [`.cpp`](../../../../../src/Engine/Renderer/Device/SwapChain.cpp) | スワップチェーン、バックバッファ RTV、深度（DSV / 読み取り専用 DSV / SRV）、PNG 保存 |
| [`RenderTexture.h`](../../../../../src/Engine/Renderer/Device/RenderTexture.h) / [`.cpp`](../../../../../src/Engine/Renderer/Device/RenderTexture.cpp) | オフスクリーンの描画先（カラー RTV + SRV、任意で深度と UAV） |
| [`VolumeTexture.h`](../../../../../src/Engine/Renderer/Device/VolumeTexture.h) / [`.cpp`](../../../../../src/Engine/Renderer/Device/VolumeTexture.cpp) | 3D テクスチャ（フロクセル、音響の残光）と WARP 実測プローブ `RunFroxelVolumeProbe` |
| [`GpuResources.h`](../../../../../src/Engine/Renderer/Device/GpuResources.h) / [`.cpp`](../../../../../src/Engine/Renderer/Device/GpuResources.cpp) | `MeshLibrary`、`TextureLibrary`、`MaterialLibrary`、`RenderResources`。詳細は [GpuResources.md](GpuResources.md) |
| [`GpuTimer.h`](../../../../../src/Engine/Renderer/Device/GpuTimer.h) / [`.cpp`](../../../../../src/Engine/Renderer/Device/GpuTimer.cpp) | TIMESTAMP クエリのリングによる GPU 時間計測 |
| [`GpuMemoryStats.h`](../../../../../src/Engine/Renderer/Device/GpuMemoryStats.h) | GPU メモリ統計の読み出し側（D3D の型を含まない） |
| [`GpuMemoryTracker.h`](../../../../../src/Engine/Renderer/Device/GpuMemoryTracker.h) / [`.cpp`](../../../../../src/Engine/Renderer/Device/GpuMemoryTracker.cpp) | GPU メモリ統計の登録側（D3D の型を受ける） |
| [`GpuBufferUtil.h`](../../../../../src/Engine/Renderer/Device/GpuBufferUtil.h) | `gpubuf::CreateStructured` / `CreateConstant` / `UploadCB`（ヘッダのみ） |
| [`ShadingModel.h`](../../../../../src/Engine/Renderer/Device/ShadingModel.h) | `ShadingModel` の番号と `.mat.json` の名前表 |
| [`ShadingModelJson.h`](../../../../../src/Engine/Renderer/Device/ShadingModelJson.h) / [`.cpp`](../../../../../src/Engine/Renderer/Device/ShadingModelJson.cpp) | `.mat.json` の `shadingModel` を読む唯一の規則 |
| [`ReflectionClassJson.h`](../../../../../src/Engine/Renderer/Device/ReflectionClassJson.h) / [`.cpp`](../../../../../src/Engine/Renderer/Device/ReflectionClassJson.cpp) | `.mat.json` の `reflectionClass` を読む唯一の規則 |
| [`GpuMemorySelfTest.h`](../../../../../src/Engine/Renderer/Device/GpuMemorySelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Device/GpuMemorySelfTest.cpp) | `TextureBytes` の回帰テスト |
| [`TextureLoadBatchSelfTest.h`](../../../../../src/Engine/Renderer/Device/TextureLoadBatchSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Device/TextureLoadBatchSelfTest.cpp) | テクスチャのまとめ読みの回帰テスト |

### 分割ページ

| ページ | 内容 |
|---|---|
| [GpuResources.md](GpuResources.md) | `MeshLibrary` / `TextureLibrary`（非同期デコード、まとめ読み、再生成レシピ）/ `MaterialLibrary`（`.mat.json`、サーフェスマテリアル、派生マテリアル） |
| [デバイス消失からの復旧.md](デバイス消失からの復旧.md) | 検出から復旧・致命停止までの手順、参照数ゲート、各所有者の `ReleaseGpu` / `RecreateGpu` |

## 3. 全体図

```mermaid
classDiagram
    class GraphicsDevice {
        device_ : ID3D11Device
        context_ : ID3D11DeviceContext
        adapterName_
        warp_
        debugLayer_
        Init(forceWarp)
        Recreate()
        CountExternalDeviceRefs() int
        DeviceRemovedReason() long
        ReleaseContext()
        ReleaseDevice()
    }
    class SwapChain {
        swapChain_ : IDXGISwapChain1
        rtv_
        depthTex_
        dsv_ dsvReadOnly_ depthSrv_
        Present(vsync) HRESULT
        IsDeviceLostResult(hr) bool
        Resize()
    }
    class RenderTexture {
        color_ depth_
        rtv_ dsv_ srv_ uav_
        Create()
        Resize()
    }
    class VolumeTexture {
        tex_ srv_ uav_
        Create()
        Resize()
    }
    class RenderResources {
        meshes : MeshLibrary
        textures : TextureLibrary
        materials : MaterialLibrary
        skinnedModels
        fxStacks
        ReleaseGpu()
        RecreateGpu()
    }
    class GpuTimer {
        frames_ : 6 本のクエリ組
        Begin()
        End()
    }
    SwapChain --> GraphicsDevice : 借りる
    RenderTexture ..> GraphicsDevice : 引数で受ける
    VolumeTexture ..> GraphicsDevice : 引数で受ける
    RenderResources --> GraphicsDevice : Init で借りる
    GpuTimer ..> GraphicsDevice : 引数で受ける
```

`GraphicsDevice` はデバイスとコンテキストを所有する唯一の型で、他の型は参照かポインタで借りる。`SwapChain` は `device_` にポインタを保持し、`RenderTexture` / `VolumeTexture` / `GpuTimer` は関数ごとに引数で受け取る。

## 4. 主要な型

### 4.1 `GraphicsDevice`

| メンバー | 型 | 意味 |
|---|---|---|
| `device_` | `ComPtr<ID3D11Device>` | デバイス |
| `context_` | `ComPtr<ID3D11DeviceContext>` | 即時コンテキスト |
| `testHeldChild_` | `ComPtr<ID3D11Buffer>` | 検証専用。`HoldChildForTest` が握る旧デバイスの子 |
| `adapterName_` | `std::string` | 採用したアダプタ名（診断用）。WARP なら `"WARP"` |
| `debugMsgCursor_` | `uint64_t` | InfoQueue のどこまでをログへ転送したか |
| `debugLayer_` | `bool` | デバッグレイヤ付きで作れたか |
| `warp_` | `bool` | WARP で作ったか |

不変条件: `device_` と `context_` は両方あるか両方無いか（`CreateDevice` が失敗時に両方を `Reset` する）。例外は復旧中で、`ReleaseContext` の後〜`ReleaseDevice` までは `device_` だけが残る。

### 4.2 `SwapChain`

| メンバー | 型 | 意味 |
|---|---|---|
| `device_` | `GraphicsDevice*` | 借りているデバイス |
| `swapChain_` | `ComPtr<IDXGISwapChain1>` | flip-model のスワップチェーン |
| `rtv_` | `ComPtr<ID3D11RenderTargetView>` | バックバッファの RTV |
| `depthTex_` | `ComPtr<ID3D11Texture2D>` | 深度テクスチャ（`R24G8_TYPELESS`） |
| `dsv_` / `dsvReadOnly_` | `ComPtr<ID3D11DepthStencilView>` | 深度 DSV と読み取り専用 DSV（M42a） |
| `depthSrv_` | `ComPtr<ID3D11ShaderResourceView>` | 深度の SRV（`R24_UNORM_X8_TYPELESS`、`.r` が [0,1] の深度） |
| `width_` / `height_` | `int` | 寸法 |

作成時の設定: `R8G8B8A8_UNORM`、バッファ 2 本、`DXGI_SWAP_EFFECT_FLIP_DISCARD`、`DXGI_SCALING_STRETCH`。sRGB 変換はレンダリングパス側で扱う方針（M6.5）。Alt+Enter の排他フルスクリーン遷移は `DXGI_MWA_NO_ALT_ENTER` で無効にし、ボーダーレスで扱う。

### 4.3 `RenderTexture`

SceneView / GameView / GBuffer などのオフスクリーン描画先。

| メンバー | 型 | 意味 |
|---|---|---|
| `color_` / `rtv_` / `srv_` | `ComPtr` | カラーとその RTV / SRV |
| `uav_` | `ComPtr<ID3D11UnorderedAccessView>` | `withUav` のときだけ（M46a。RT パスの出力先） |
| `depth_` / `dsv_` / `dsvReadOnly_` / `depthSrv_` | `ComPtr` | 深度一式（`withDepth` のとき） |
| `width_` / `height_` / `format_` / `withDepth_` / `withUav_` | | 作成時の条件。`Resize` が同じ条件なら何もしない |

`withUav` は FL11_0 で typed UAV ストアができるフォーマット（R32、R16G16B16A16_FLOAT、R8G8B8A8_UNORM、R16_FLOAT など）に限る。非対応なら UAV 作成が失敗し `Create` が `false` を返す。
深度の読み取り専用 DSV と SRV を両方持つのは、深度テストを続けながら同じ深度を SRV で読む（ソフトパーティクルなど）同時バインドを合法にするため（コメント）。

### 4.4 `VolumeTexture`

3D テクスチャ + typed UAV + SRV（M57a）。`RenderTexture` に相乗りしないのは、そちらが RTV / DSV / 読み取り専用 DSV / 深度 SRV の 4 点を抱えていて、3D を足すと 2D 経路の全呼び出し側にフラグが 1 本増えるため（コメント）。

| メンバー | 型 | 意味 |
|---|---|---|
| `tex_` / `srv_` / `uav_` | `ComPtr` | 3D テクスチャとビュー |
| `width_` / `height_` / `depth_` | `int` | 寸法 |
| `format_` | `DXGI_FORMAT` | 既定 `R16G16B16A16_FLOAT` |
| `hasUav_` | `bool` | `Resize` の「同じ構成か」判定に要る（M65d） |

`withUav = false` で SRV だけの 3D テクスチャになる。`R8_UNORM` は FL11_0 の typed UAV 必須リストの外なので、UAV 付きで作ると `Create` ごと失敗する。音響の残光は CPU が `UpdateSubresource` で流し込み PS が読むだけなので UAV が要らない（M65d）。
ミップは持たない（フロクセルの積分は最細のまま Z 列を走査するため）。

### 4.5 `GpuTimer`

| メンバー | 型 | 意味 |
|---|---|---|
| `frames_[kFrames]` | `Frame` | `disjoint`、`begin`、`end` の 3 クエリと `pending` |
| `current_` | `int` | 次に使うスロット |
| `skip_` | `bool` | このフレームは計測を飛ばす |
| `ready_` | `bool` | `Init` 成功 |
| `lastMs_` | `float` | 直近に完了した計測値（ミリ秒） |

`kFrames = 6`。1 フレームに複数 Tick を計測しても耐える深さ（コメント）。

### 4.6 GPU メモリ統計（`gpumem`）

読み出し側（`GpuMemoryStats.h`、D3D の型なし）と登録側（`GpuMemoryTracker.h`、D3D の型を受ける）にヘッダを分けている。エディタは読み出し側だけを使う。

| 名前 | 内容 |
|---|---|
| `Kind` | `Texture`、`RenderTarget`、`Buffer`、`Mesh`、`Volume`（`kKindCount = 5`） |
| `Totals` | 種類ごとのバイト数と個数 |
| `Entry` | 1 リソースの種類・バイト数・名前（`kNameLength = 96` 文字） |
| `VideoMemory` | DXGI 1.4 の `QueryVideoMemoryInfo`（ローカルセグメント）の使用量と予算。取れなければ `valid = false` |

数えているのは追跡口（`RenderTexture`、`gpubuf` のバッファ、`TextureLibrary`、`MeshLibrary`、`VolumeTexture`）を通して作ったリソースだけ。各パスが直接作った分は入らない。バイト数は desc からの見積もりで、ドライバのパディングは含まない（コメント）。

### 4.7 `ShadingModel`

| 名前 | 値 | 内容 |
|---|---|---|
| `DefaultLit` | 0 | Cook-Torrance GGX。既存マテリアルはすべてこれ |
| `Subsurface` | 1 | ラップ拡散 + 背面透過 |
| `ClearCoat` | 2 | GGX の下地 + 固定の薄いクリア層 |
| `Unlit` | 3 | ライティングなし |
| `Cloth` | 4 | Charlie シーン（布）。Forward 専用 |

`kShadingModelCount = 5`、`kFirstForwardOnlyShadingModel = 4`。番号は `.mat.json`・cooked キャッシュ・GPU へそのまま流れるので、並べ替えも再利用もしない。HLSL 側の正本ミラーは `common.hlsli` の `MYE_SHADING_*` で、`tools/check_rules.ps1` 規則 9 が照合する。`.mat.json` には番号ではなく名前（`kShadingModelJsonNames`）で書く。

## 5. 主要な関数

### 5.1 `bool GraphicsDevice::Init(bool forceWarp)` / `bool Recreate()`

どちらも内部の `CreateDevice(tryHardware, tryWarp)` を呼ぶ。

| 呼び方 | 試す順 |
|---|---|
| `Init(false)` | HARDWARE → WARP |
| `Init(true)`（`--warp`） | WARP だけ |
| `Recreate()` | 消失前と同じ種類だけ（`warp_` を見る） |

`CreateDevice` の処理:

1. 機能レベル `D3D_FEATURE_LEVEL_11_0`、フラグ `D3D11_CREATE_DEVICE_BGRA_SUPPORT`（Debug 構成ではデバッグレイヤ付き）で `D3D11CreateDevice` を試す。
2. デバッグレイヤ付きで失敗したら（Graphics Tools 未インストール）、警告してデバッグレイヤ無しで同じ種類をもう一度試す。
3. 全部失敗したら `device_` / `context_` を空にして `false`。
4. Debug 構成でデバッグレイヤが有効なら、InfoQueue に ID 376（`RENDERTARGET_DOESNOTSUPPORT_BLENDING`）の抑制を入れる。ピッキングの R32_UINT ターゲットで出る既知の偽陽性。
5. DXGI からアダプタ名を取り、ログに出す（CI が本当に WARP を掴んだかを確認できる）。

`forceWarp` はハードウェアを試さない。「CI と同じ絵で撮る」明示指定なので、黙って GPU へ戻ると golden スクリーンショットが撮影機ごとに変わる（コメント）。
`Recreate` が WARP へ自動フォールバックしないのは、黙って WARP へ落ちると「動いているが原因が分からない」状態になるため（コメント、ADR-026）。
Debug 構成だけデバッグレイヤを付けるのは、診断出力だけで状態に影響しないので、構成差の規則（spec 11.2 規則 1）に抵触しないため（コメント）。

### 5.2 `int GraphicsDevice::CountExternalDeviceRefs() const`

`device_->AddRef()` の戻り値（その時点の参照数）から、自分の `device_` と今の `AddRef` の 2 本を引いた値を返し、すぐ `Release` する。
全所有者が手放した後に呼ぶと、旧デバイスを他者が握っている参照数になる。生の D3D 型を上へ出さないために整数で返す。呼び出し元は `RecycleDevice`（[デバイス消失からの復旧.md](デバイス消失からの復旧.md)）。

### 5.3 `long GraphicsDevice::DeviceRemovedReason() const`

`GetDeviceRemovedReason` の HRESULT を `long` で返す。0（`S_OK`）は消失していない。デバイスが無ければ 0。
呼び出し元は `EngineLoop` のフレーム末の検出点。

### 5.4 `void GraphicsDevice::PumpDebugMessages()`

Debug 構成でデバッグレイヤが有効なとき、InfoQueue の `debugMsgCursor_` 以降のメッセージを読み、ERROR / CORRUPTION は `MYE_LOG_ERROR`、WARNING は `MYE_LOG_WARN` へ転送する。Release では何もしない。デバッガを繋がなくても D3D の検証結果をログで確認するため。
`EngineLoop` は、デバイスが消えていないフレームだけこれを呼ぶ（消えた後は D3D を呼ばない）。

### 5.5 `HRESULT SwapChain::Present(bool vsync)` / `static bool IsDeviceLostResult(HRESULT hr)`

`Present(vsync ? 1 : 0, 0)` の HRESULT をそのまま返す。消失の判定は呼び出し側が `IsDeviceLostResult` で行う（`DXGI_ERROR_DEVICE_REMOVED` か `DXGI_ERROR_DEVICE_RESET`）。

### 5.6 `void SwapChain::Resize(int width, int height)`

寸法が 0 以下か同じなら何もしない。flip model の必須要件として、バックバッファへの参照（`rtv_`、`dsv_`、`depthTex_`）を全部外し、`OMSetRenderTargets(0, nullptr, nullptr)` と `Flush` の後に `ResizeBuffers` を呼ぶ。その後 RTV と深度を作り直す。
注意: `Resize` は `dsvReadOnly_` と `depthSrv_` を事前に `Reset` しない（`CreateDepth` の `ReleaseAndGetAddressOf` で差し替わる）。深度テクスチャへの参照がビュー経由で `ResizeBuffers` の時点まで残るが、深度はバックバッファではないので `ResizeBuffers` の要件には当たらない（コードからの推論。コメントは無い）。

### 5.7 `void SwapChain::BindAndClearBackbuffer(const float rgba[4])` / `bool SaveBackbufferPng(const std::wstring& path)`

`BindAndClearBackbuffer` はバックバッファを描画先にして全面を塗る。ImGui だけを描く小さな窓（Launcher、M98b）が生の D3D 型に触れずに済むようにするための関数。
`SaveBackbufferPng` は `Present` の前に呼ぶ。STAGING テクスチャへ `CopyResource` して `Map` し、`WritePngRGBA`（[Renderer/Texture](../Texture/README.md)）で保存する。検証・CI 用。

### 5.8 `void GpuTimer::Begin(GraphicsDevice&)` / `End(GraphicsDevice&)`

`Begin` は今のスロットに前回の計測が残っていれば `GetData(..., D3D11_ASYNC_GETDATA_DONOTFLUSH)` で回収する。3 つとも揃い、`Disjoint` でなければ `(t1 - t0) / Frequency * 1000` ミリ秒を `lastMs_` に入れる。まだ GPU が終えていなければ、このフレームは計測を飛ばす（スロットを再利用しない）。
その後 `Begin(disjoint)` と `End(begin)` を積む（TIMESTAMP は `End` のみ）。`Init` が失敗していれば何もしない（計測が 0 のまま）。

### 5.9 `gpumem` の登録と集計

| 関数 | 処理 |
|---|---|
| `TrackTexture2D` / `TrackTexture3D` / `TrackBuffer` | desc からバイト数を計算し、リソースに `Tracker` をぶら下げる（§7.2） |
| `Rename` | ぶら下げた `Tracker` の名前を付け直す（`GetPrivateData` で引く） |
| `GetTotals` | 全 `Tracker` を走査して種類ごとに合計 |
| `CopyLargest(out, maxEntries)` | 大きい順の上位 N 件を、一覧全体を写さずに 1 周で作る（挿入ソート） |
| `TextureBytes(...)` | §7.3 |
| `QueryVideoMemory(device)` | DXGI 1.4 でプロセス全体のビデオメモリを問い合わせる |

### 5.10 `gpubuf`

| 関数 | 内容 |
|---|---|
| `CreateStructured(dev, elemSize, count, initData, uavFlags, buf, uav, srv)` | `D3D11_USAGE_DEFAULT` の構造化バッファと、任意で UAV / SRV。`uav` / `srv` に `nullptr` を渡せば作らない |
| `CreateConstant(dev, size, out)` | DYNAMIC + CPU 書き込みの定数バッファ。`size` は 16 の倍数 |
| `UploadCB(dc, cb, data)` | `WRITE_DISCARD` で全体を書き換える。`Map` 失敗時は前の内容が残る |

どれも作った直後に `gpumem::TrackBuffer` を呼ぶ。状態を持たない薄い層（コメント）。

## 6. 処理の流れ

起動時の初期化順（`EngineLoop.cpp` で確認した部分）。

```mermaid
sequenceDiagram
    participant L as "EngineLoop"
    participant D as "GraphicsDevice"
    participant S as "SwapChain"
    participant SM as "ShaderManager"
    participant R as "RenderResources"
    L->>D: Init(forceWarp)
    L->>S: Init(device, hwnd, w, h)
    L->>SM: Init, SetAssetsRoot, RebuildProjectShaderIndex
    L->>SM: SetCacheDir, PrewarmCache
    L->>R: Init(device)
    Note over L: 毎フレーム
    L->>S: Present(vsync)
    L->>D: DeviceRemovedReason()
    L->>D: PumpDebugMessages() (消失していなければ)
```

デバイス消失を検出してから復旧するまでの流れは [デバイス消失からの復旧.md](デバイス消失からの復旧.md) に図付きで書いた。

## 7. アルゴリズム解説

### 7.1 HARDWARE → WARP のフォールバック

候補の配列 `{ D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP }` を順に試し、`tryHardware` / `tryWarp` が偽の候補は飛ばす。GPU の無い CI ランナーでもデバイス生成で止まらず、同じ検証一式（selftest / `replay_verify`）が回るようにするため（M52b）。sim は CPU 専用なので、リプレイのハッシュは採用したドライバに依らない（コメント）。

### 7.2 リソースにぶら下げる寿命追跡

`gpumem::Track*` は小さな COM オブジェクト `Tracker` を作り、`SetPrivateDataInterface(kTrackerGuid, tracker)` でリソースへ付ける。D3D はリソースを壊すときにこれを `Release` し、参照数 0 で `Tracker` のデストラクタが双方向リストから自分を外す。
こうすると生成側は「作った直後に `Track` を 1 回呼ぶ」だけでよく、`ComPtr::Reset`、デバイス消失からの作り直し、遅延破棄といった解放の経路を 1 つずつ追わずに済む（ヘッダのコメント）。リソースの破棄はどのスレッドからでも起こりうるので、一覧は `g_mutex` で守る。同じリソースを 2 度 `Track` すると、`SetPrivateDataInterface` の差し替えで前の記録が `Release` される。

### 7.3 テクスチャのバイト数（`TextureBytes`）

ミップ段ごとに、幅・高さ・奥行きを半分（最小 1）にしながら足す。

- 非圧縮: 画素数 × 奥行き × bpp / 8
- ブロック圧縮: `((w + 3) / 4) * ((h + 3) / 4) * 16` を画素数として数え、`bitsPerPixel` はブロックあたりのビット数 / 16 を渡す（1x1 の段でも 1 ブロック）

最後に配列数（キューブなら 6）を掛ける。0 の寸法・配列数・ミップ数は 1 として扱う。2D ではさらにサンプル数を掛ける。表に無いフォーマットは 32 bpp として見積もる。

## 8. 前提と落とし穴

### 8.1 生の D3D 型を描画境界の外へ出さない（AGENTS.md §4.1、規則 16）

`tools/check_rules.ps1` の規則 16 は、`src/Engine/Core`、`src/Engine/Engine`、`src/Editor`、`src/Runtime`、`src/GameLogic`、`src/Shared`、`src/Server`、`src/Launcher` のソースについて、許可リストのファイル以外が次を含むとエラーにする。

- `d3d11*` / `dxgi*` / `d3dcompiler` / `d3d11shader` の `#include`
- `ID3D11*` / `IDXGI*` / `D3D11_*` / `DXGI_*` の識別子（`//` コメントの後ろは除く）

許可リストは「今ある場所を固定して新しい場所へ広がるのを止める」ラチェットで、足すには理由を書き、engine_spec.md §6.3 の表も同時に直す。リストの項目のファイルが消えたら項目も消す（規則 16-b）。

この制約は、このフォルダの型に次の形で現れている。

| 型・関数 | 境界の外へ出す形 | 理由（ソースのコメント） |
|---|---|---|
| `GraphicsDevice::DeviceRemovedReason` | `HRESULT` ではなく `long` | 生の D3D 型を上へ出さないため |
| `GraphicsDevice::CountExternalDeviceRefs` | 参照数を `int` で返す。測定は内部で `AddRef` / `Release` | 復旧手順（Engine 層の `RecycleDevice`）が `ID3D11Device` に触れずにゲートを判定できる |
| `GraphicsDevice::HoldChildForTest` | 旧デバイスの子を内部の `testHeldChild_` に握る | 検証のために Engine 層から子オブジェクトを作らせない |
| `SwapChain::Init(GraphicsDevice&, void* hwnd, ...)` | `HWND` を `void*` で受ける | ヘッダに `windows.h` 由来の型を出さない |
| `SwapChain::BindAndClearBackbuffer` | 色の配列だけを受ける | Launcher（M98b）が生の D3D 型に触れずにバックバッファを塗れる |
| `gpumem` の 2 ヘッダ | 読み出し側 `GpuMemoryStats.h` は D3D の型を含まず、登録側 `GpuMemoryTracker.h` だけが含む | エディタは読み出し側だけを使う |
| `RenderResources` | Engine 層へは束で渡し、Engine 層は `AssetID` で引く | ヘッダのコメント「Engine 層へはこの束で渡す」 |

注意: 規則 16 は行単位の字句検査なので、`GpuResources.h`（`<d3d11.h>` を include する）や `GraphicsDevice.h` を include するだけのファイルは検出されない。`GraphicsDevice::Device()` は `ID3D11Device*` を返すが、型名を書かずに受け渡すだけならこれも検出されない。Engine 層で型名を書いて D3D を呼ぶファイルは許可リストに載っている（`RenderSystem.cpp`、`EngineLoop.cpp` など）。`GraphicsDevice.h` には「生の `ID3D11*` を Renderer 層より上のコードから呼び出してはならない（Engine 層はこのオブジェクトを所有・受け渡しするだけ）」というコメントがあるが、許可リストの Engine 層ファイルは実際に呼んでいるので、このコメントは engine_spec.md §6.3 の現状（境界は許可リストまで広がっている）より狭い。

### 8.2 その他

- **消失後は D3D を呼ばない。** `EngineLoop` は検出したフレームの残りで `PumpDebugMessages` も呼ばない。
- **Debug / Release の一致。** デバイス作成の分岐は構成値（`--warp`）によるもので、Debug / Release で変わるのはデバッグレイヤの有無だけ（診断出力のみ）。
- **`RenderTexture::ReadbackRgba8`、`VolumeTexture::ReadbackTexel` / `ReadbackBytes` は GPU を完全に待つ。** 毎フレームの経路から呼ばない（検証・撮影専用）。`VolumeTexture::ReadbackBytes` は CPU 配列と `memcmp` できる並び（x が最内、次に y、最後に z）で返し、`SysMemPitch` / `SysMemSlicePitch` の取り違えを捕まえる唯一の網になっている（コメント）。
- **`VolumeTexture` の UAV ロード。** FL11_0 の typed UAV ロード（`RWTexture3D` からの読み）は R32_FLOAT / UINT / SINT 限定。フロクセルの各パスは UAV へ書いて SRV で読むだけなのでこの制限に当たらない（コメント）。
- **`ShadingModel` の番号を変えない。** cooked キャッシュに `Material` が `memcpy` で丸ごと書かれる（[GpuResources.md](GpuResources.md) §4.4）。
- **`ParseReflectionClassJson` / `ParseShadingModelJson` は例外を投げない。** 呼び元の `ParseMaterialJson` は try の外なので、ここで nlohmann の `type_error` が飛ぶとマテリアル 1 枚で起動ごと落ちる。範囲外の `reflectionClass` はクランプせず既定値（4）+ 警告にする。`-1` が 0（Hero、最も重いクラス）に丸まると、打ち間違いが静かにコストだけ増やすため（コメント）。これらのヘッダは nlohmann を引くので、`.mat.json` を読む 2 か所だけが include する。

## 9. テスト

| テスト | スイート名 | 固定している性質 |
|---|---|---|
| [`GpuMemorySelfTest.cpp`](../../../../../src/Engine/Renderer/Device/GpuMemorySelfTest.cpp) | `gpumemory`（Fast） | `TextureBytes`: RGBA8 256x256 の 1 段 = 262144、全段 = 349524。非正方形の短辺は 1 で止まる。キューブは 6 面。3D は段ごとに奥行きも半分。BC1 256x256 = 32768。ブロック圧縮は 4x4 へ切り上げ、1x1 でも 1 ブロック。0 は 1 として扱う。デバイスを作らない |
| [`TextureLoadBatchSelfTest.cpp`](../../../../../src/Engine/Renderer/Device/TextureLoadBatchSelfTest.cpp) | `textureloadbatch`（Fast、WARP） | まとめ読みの結果（ID、寸法、sRGB、フォーマット、ミップ数、画素）が同期ロードと一致。範囲内の `LoadFile` は公開前に戻る。範囲を出ると保留が 0。入れ子の内側は待たない。DDS と存在しないファイルの扱い。ワーカー数が 1〜8。ヘッドレスでは何もしない |

デバイス消失からの復旧のテストは `src/Engine/Engine/Loop/DeviceRecoverySelfTest.cpp`（スイート `devicerecovery`）にある。内容は [デバイス消失からの復旧.md](デバイス消失からの復旧.md) §9。

## 10. 関連

- [GpuResources.md](GpuResources.md)、[デバイス消失からの復旧.md](デバイス消失からの復旧.md)
- [engine_spec.md](../../../../../engine_spec.md) §6.3、§6.13
- [ADR-026](../../../../adr/ADR-026-device-lost-recovery.md) — デバイス消失からの復旧
- [Renderer/Shader](../Shader/README.md)、[Renderer/Texture](../Texture/README.md)、[Renderer/Mesh](../Mesh/README.md)、[Renderer/ImGui](../ImGui/README.md)、[Renderer/Compute](../Compute/README.md)
- [Renderer/Pipeline](../Pipeline/README.md)、[Renderer/Passes](../Passes/README.md)、[Renderer/PostFx](../PostFx/README.md)、[Renderer/RayTracing](../RayTracing/README.md)
- [Engine/Loop](../../Engine/Loop/README.md) — `EngineLoop`、`DeviceRecovery`
- `tools/check_rules.ps1` 規則 16 / 規則 9
