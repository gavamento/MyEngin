# Renderer/Compute — コンピュートシェーダの実行基盤

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Renderer/Compute/`](../../../../../src/Engine/Renderer/Compute/) |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6（Renderer Specification）、§6.3（描画境界） |
| 確認したコミット | `2863e97` |

## 1. 役割

コンピュートシェーダ（CS）を走らせる 3 つの経路の、D3D を触る部分を受け持つ。

| 型 | 経路 | 使う側 |
|---|---|---|
| `ProjectComputeRunner` | fxstack に書いたプロジェクトのコンピュートパス（M78d）。ポストプロセスの 3 つの起動点で画面全体に Dispatch する | `PostProcess`、`RenderSystem` |
| `ComputeAbiRunner` | GameLogic / C# が ABI v21 経由で作るバッファと名前バインドの Dispatch（M78e） | `EngineApiTable`、`EngineLoop`、`HeadlessSim` |
| `compute::FxGpuBackend` | `Compute.ForEach` の Fx バッファを GPU で走らせる。アップロード、Dispatch、遅延読み戻しリング（M91） | `ComputeService`（[Engine/Compute](../../Engine/Compute/README.md)） |

次は受け持たない。

- CS のコンパイル、キャッシュ、ホットリロード → [Renderer/Shader](../Shader/README.md)（`ShaderManager::LoadCompute`）
- `Compute.ForEach` の実行方式の決定（CPU か GPU か）、CPU ミラーの所有 → [Engine/Compute](../../Engine/Compute/README.md)
- ポストプロセスのパス順序 → [Renderer/PostFx](../PostFx/README.md)

3 つの型はどれも生の D3D 型を Engine 層・Shared 層へ出さない。Engine 側は ID と整数だけを見る（`FxGpuBackend.h`、`ComputeAbiRunner.h` のコメント）。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`ProjectComputeRunner.h`](../../../../../src/Engine/Renderer/Compute/ProjectComputeRunner.h) / [`.cpp`](../../../../../src/Engine/Renderer/Compute/ProjectComputeRunner.cpp) | fxstack のコンピュートパスの登録と実行 |
| [`ComputeAbiRunner.h`](../../../../../src/Engine/Renderer/Compute/ComputeAbiRunner.h) / [`.cpp`](../../../../../src/Engine/Renderer/Compute/ComputeAbiRunner.cpp) | ABI v21 のバッファ管理と名前バインドの Dispatch |
| [`FxGpuBackend.h`](../../../../../src/Engine/Renderer/Compute/FxGpuBackend.h) / [`.cpp`](../../../../../src/Engine/Renderer/Compute/FxGpuBackend.cpp) | Fx バッファの GPU 実行 |
| [`ProjectComputeRunnerSelfTest.h`](../../../../../src/Engine/Renderer/Compute/ProjectComputeRunnerSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Compute/ProjectComputeRunnerSelfTest.cpp) | `ProjectComputeRunner` の回帰テスト |
| [`ComputeAbiSelfTest.h`](../../../../../src/Engine/Renderer/Compute/ComputeAbiSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Compute/ComputeAbiSelfTest.cpp) | ABI v21 の回帰テスト（デバイス復旧を含む） |

## 3. 全体図

```mermaid
flowchart TD
    fx["fxstack のコンピュートパス"] --> pcr["ProjectComputeRunner"]
    gl["GameLogic / C#<br>ABI v21"] --> api["EngineApiTable"]
    api --> abi["ComputeAbiRunner"]
    fe["Compute.ForEach"] --> cs["ComputeService<br>(Engine/Compute)"]
    cs --> fgb["FxGpuBackend"]
    pcr --> sm["ShaderManager<br>LoadCompute"]
    abi --> sm
    fgb --> sm
    pcr --> rt["RenderTexture<br>UAV 出力"]
    abi --> gb["gpubuf::CreateStructured"]
    fgb --> stg["ステージング 3 本<br>EVENT クエリ"]
    pp["PostProcess / RenderSystem"] -->|"RunDispatch(point)"| pcr
```

## 4. 主要な型

### 4.1 `ComputeDispatchPoint` と `ProjectComputePassDesc`

| `ComputeDispatchPoint` | 値 | 起動点 |
|---|---|---|
| `BeforePost` | 0 | ポストプロセス開始前（HDR 描画の直後） |
| `BeforeTonemap` | 1 | TAA / DoF / MB の後、トーンマップの前 |
| `AfterTonemap` | 2 | トーンマップ / FXAA の後 |

`DispatchPointFromString` は未知の文字列を `BeforePost` にする。

`ProjectComputePassDesc`:

| メンバー | 型 | 意味 |
|---|---|---|
| `shader` | `std::string` | `LoadCompute` に渡す名前（例 `"MySim.cs"`） |
| `dispatchPoint` | `ComputeDispatchPoint` | 起動点 |
| `priority` | `int` | 同じ起動点の中の順序（昇順）。既定 50 |
| `enabled` | `bool` | 有効か |
| `propertyValues` | `unordered_map<std::string, PropValue>` | Properties の値 |
| `groupsX` / `groupsY` / `groupsZ` | `uint32_t` | グループ数。0 なら画面サイズから自動（`ceil(w/8)`, `ceil(h/8)`, 1） |
| `writesSceneColor` | `bool` | `AfterTonemap` で出力をシーン色として後段へ渡すか |
| `id` | `std::string` | カメラごとの動的な上書き（`CameraFxState`）を引くキー |

### 4.2 `ProjectComputeRunner`

| メンバー | 型 | 意味 |
|---|---|---|
| `passes_` | `std::vector<CachedComputePass>` | パスのランタイムキャッシュ |
| `cameraState_` | `CameraFxState*` | カメラごとの Properties 上書き。借り物 |

`CachedComputePass` は `desc`、`shaderID`、`schema`（Properties のスキーマ）、`schemaReady`、`builtFromGeneration`（スキーマを取った `ShaderProgram::generation`）、`userCB`（b1）、`engineCB`（b0）、`outputTex`（`RenderTexture`、R16G16B16A16_FLOAT、UAV 付き）、`cachedW` / `cachedH` を持つ。

| 定数 | 値 | 意味 |
|---|---|---|
| `kMaxComputePasses` | 8 | スタック駆動パスの上限 |
| `kDefaultGroupSize` | 8 | HLSL の `[numthreads(8,8,1)]` に対応 |

エンジン共通 CB `EngineComputeCB`（b0）は `screenW`、`screenH`、`invScreenW`、`invScreenH`。

### 4.3 `ComputeAbiRunner`

| メンバー | 型 | 意味 |
|---|---|---|
| `bufSlots_` | `std::array<BufferSlot, kMaxAbiBuffers>` | 固定表。上限が定数なので COM ポインタを再配置しない |
| `slotCount_` | `uint32_t` | 一度でも使ったスロットの高水位 |
| `freeList_` | `std::vector<uint32_t>` | 再利用できるスロット |
| `shaderStates_` | `unordered_map<std::string, ShaderState>` | シェーダ名ごとの予約状態（バッファ・float4・テクスチャの名前 → 値） |
| `nextGeneration_` | `uint32_t` | 次の世代。`Shutdown` でも戻さない |

`BufferSlot` は `buf` / `srv` / `uav`、`generation`（0 は未発行。解放しても戻さない）、`live`、`hasUav`、`count`、`stride`（復旧で同じ desc で作り直すため保持）。

ハンドルは 64 bit で、上位 32 bit が世代、下位 32 bit がスロット番号。世代はプロセス内で単調増加し、解放やシーン遷移の後にスロットが再利用されても古いハンドルとは一致しない。`kMaxAbiBuffers = 64`。

### 4.4 `compute::FxGpuBackend`

| メンバー | 型 | 意味 |
|---|---|---|
| `device_` / `shaders_` | ポインタ | `Bind` で受ける借り物 |
| `released_` | `bool` | `ReleaseGpu` 中か |
| `submitted_` / `completed_` | `uint64_t` | 発行した最後の serial / GPU が終えた最後の serial |
| `bufs_` | `unordered_map<uint64_t, GpuBuf>` | ストアのハンドル → GPU 側のバッファ |
| `pending_` | `std::deque<Pending>` | serial と `D3D11_QUERY_EVENT` の組 |
| `countCb_` | `ComPtr<ID3D11Buffer>` | 要素数を渡す 16 バイトの CB（`__KernelCount`） |

`GpuBuf` は `buf` / `srv` / `uav`、ステージング 3 本と各々の serial、`writeIndex`、`appliedSerial`（CPU ミラーへ反映した最後の serial）、`count`、`stride`、`paddedCount`。

| 定数 | 値 | 意味 |
|---|---|---|
| `kMaxReadWrite` | 8 | cs_5_0 の UAV スロット数 |
| `kMaxReadOnly` | 32 | 読み取り専用バッファの上限 |
| `kStagingRing` | 3 | 読み戻しのステージング本数 |
| `kMinGpuElements` | 64 | GPU バッファの最小要素数（numthreads と同じ） |

## 5. 主要な関数

### 5.1 `ID3D11ShaderResourceView* ProjectComputeRunner::RunDispatch(point, device, shaders, sceneSRV, depthSRV, width, height)`

- 入力: 起動点、入力のシーン色 SRV と深度 SRV、画面サイズ。
- 処理:
  1. 起動点が一致し有効なパスを集め、`priority` の昇順で安定ソートする。
  2. パスごとに `EnsureCached` でシェーダ・スキーマ・CB・出力テクスチャを最新にする。
  3. CS が無効、または出力 UAV が無いパスはエラーを出して飛ばす（パイプライン全体は止めない）。
  4. b0 へ画面サイズ、b1 へ Properties を `PackProperties`（パース順のオフセット）で詰める。カメラごとの上書きがあれば重ねる。
  5. b0 / b1、t0 = シーン色、t1 = 深度、u0 = 出力を張って Dispatch する。
  6. CS・UAV・SRV・CB を必ず外す（後続の描画パスが同じスロットを安全に使うため。`FroxelPass::Inject` と同じ理由）。
  7. `AfterTonemap` で `writesSceneColor` なら、以後の `sceneSRV` をこのパスの出力に差し替える。
- 出力: 最後の `sceneSRV`。パスが 0 件なら入力をそのまま返す（恒等経路）。
- 呼び出し元: `PostProcess.cpp`（`BeforeTonemap` で確認）と `RenderSystem`（ヘッダのコメント）。ランナーは `RenderSystem` がビューごとに 4 個（`projectComputeRunner_[4]`）持つ。

### 5.2 `uint64_t ComputeAbiRunner::CreateBuffer(ID3D11Device* dev, uint32_t count, uint32_t stride, uint32_t flags)`

空きスロット（`freeList_` か高水位の次）を取り、`gpubuf::CreateStructured` で構造化バッファと SRV（`MYE_COMPUTE_BUFFER_UAV` なら UAV も）を作る。世代を 1 進めてハンドルを返す。失敗・上限超過は 0。
`ComPtr` のアドレスを渡すときは `std::addressof` を使う。`ComPtr::operator&` は `ComPtrRef` を返し、ポインタへの変換時に `Release` するため（コメント）。

### 5.3 `int ComputeAbiRunner::Dispatch(device, shaders, texLib, shader, gx, gy, gz)`

`LoadCompute` で CS を取り、`ShaderProgram::csBytecode` を D3DReflect して、予約済みのバッファ・テクスチャ・float を**名前で**スロットへ張る。リフレクションの bind slot だけを使い、先着順の代用はしない（コメント）。SRV は 16、UAV は 8 スロットまで。
シェーダが無効、デバイスが無い、グループ数 0 は 0 を返して落ちない。

### 5.4 `uint64_t FxGpuBackend::Dispatch(const Request& req, uint64_t* uploadedBytes)`

- 入力: カーネル名（`"Foo"` → `Foo.kernel.hlsl`）、params（4 の倍数バイト）、要素数、読み取り専用と読み書きのバッファ列。
- 処理:
  1. `Reflect` で、リフレクションの名前（`__kernel_params`、`__KernelCount`、各バッファの変数名）と `req` の引数を対応づけ、構造化バッファの stride（`NumSamples`）が一致するか確かめる。FXC は未使用の資源を落として詰めるので、位置ではなく名前で引く（コメント）。
  2. `EnsureGpuBuffer` で各バッファの GPU 側を用意する。寸法が変われば作り直し（最小 64 要素に詰める）、`upload` が真なら `UpdateSubresource`。どちらも `appliedSerial = submitted_` にして、古い GPU 結果を CPU ミラーへ戻さない。
  3. params は SRV だけの構造化バッファとして毎回作る。SRV + UAV の 4 バイト × 1 個は WARP の debug layer が落ちたため（ヘッダのコメント）。
  4. 張って `Dispatch((elementCount + 63) / 64, 1, 1)`、外す。
  5. serial を 1 進め、読み書きバッファごとにステージングのリングへ `CopyResource` する。`D3D11_QUERY_EVENT` を `End` して `pending_` に積む。
- 出力: serial（1 から単調増加）。失敗は 0 で、バッファは壊さない。

`Completed` は `pending_` の先頭から `GetData(..., 0)` で完了を拾う（待たない）。`GetData` が失敗したらデバイス消失とみなし、全部を完了扱いにする。
`Poll(key, cpu, count, stride, wait)` はステージングを新しい順に試し、`appliedSerial` より新しいものを `Map` して CPU ミラーへ写す。`wait` が偽なら `D3D11_MAP_FLAG_DO_NOT_WAIT`。

## 6. 処理の流れ

`FxGpuBackend` の読み戻しリング。

```mermaid
sequenceDiagram
    participant CS as "ComputeService"
    participant B as "FxGpuBackend"
    participant G as "GPU"
    CS->>B: Dispatch(req)
    B->>G: UpdateSubresource (upload=true の分)
    B->>G: Dispatch, CopyResource to staging[writeIndex % 3]
    B->>G: End(EVENT query)
    B-->>CS: serial
    Note over CS,B: 後のフレーム
    CS->>B: Completed()
    B->>G: GetData(query) 待たない
    B-->>CS: completed serial
    CS->>B: Poll(key, cpu, wait=false)
    B->>G: Map(DO_NOT_WAIT) 新しい順
    B-->>CS: CPU ミラーへ反映したら true
```

デバイス消失からの復旧での 3 つの型の扱い（`EngineLoop.cpp` の `RecoverDevice` で確認）。

| 型 | 手放す | 作り直す |
|---|---|---|
| `ComputeAbiRunner` | `ReleaseGpu`: 全スロットの GPU オブジェクトだけ。ハンドル・世代・desc・予約状態は残す | `RecreateGpu(dev)`: 生きているスロットを同じハンドル・同じ desc・**ゼロ内容**で作る。失敗数を返す |
| `FxGpuBackend` | `ReleaseGpu`: GPU オブジェクトを全部手放し、未完了の serial は完了扱い | `RecreateGpu`: 手放し状態を解くだけ。GPU バッファは次の Dispatch で CPU ミラーから作る |
| `ProjectComputeRunner` | `RenderSystem::ReleaseGpu` がビューごとのランナー（`projectComputeRunner_[4]`）を既定構築で置き換える | 次の `RunDispatch` の `EnsureCached` が作る |

## 7. アルゴリズム解説

### 7.1 遅延読み戻しリング

GPU の結果を CPU へ読むとき、同じフレームで `Map` するとパイプラインが止まる。そこで結果を 3 本のステージングに順番に写し、後のフレームで終わっているものだけを `DO_NOT_WAIT` で拾う（`OcclusionCuller::PollStats` と同じ流儀。ヘッダのコメント）。
`appliedSerial` より古い結果は反映しないので、CPU 側がミラーを書き換えた（`upload`）後に、それより前の GPU 結果で上書きされることはない。

### 7.2 世代付きハンドル

`ComputeAbiRunner` のハンドルは ECS の `EntityID` と同じ考え方で、スロット番号に世代を組み合わせる。`ResolveSlot` は世代が一致しないか範囲外なら `nullptr` を返す。解放済みのハンドルで `SetBuffer` しても 0 が返るだけで落ちない。

## 8. 前提と落とし穴

- **ABI。** `ComputeAbiRunner` は `src/Shared/` の C ABI（v21）の裏側。生の D3D 型を Shared へ出さず、ハンドルは `uint64_t`。テストが `MYE_API_VERSION` との一致を確かめる。
- **復旧後の ABI バッファは中身が 0。** GPU だけにあった内容は失われる。CPU 側にミラーを持たないので、スクリプト側が詰め直す必要がある。
- **バインドを外す。** CS の UAV を張ったまま次のパスで同じテクスチャを SRV として読むと、D3D が黙ってバインドを剥がす。各 Dispatch の後で必ず外している。
- **`FxGpuBackend` の `unordered_map` のポインタ。** `EnsureGpuBuffer` で要素が増えると再配置で `GpuBuf*` が動きうるので、全部作り終えてから `bufs_[key]` で取り直している。
- **決定性。** `Compute.ForEach` の結果を sim へ反映するタイミングと方式は `ComputeService` が決める。GPU の完了順や時刻で sim が変わらないことは、そちらの契約（[Engine/Compute](../../Engine/Compute/README.md)）。
- **Properties の詰め方の違い。** `ProjectComputeRunner` は `PackProperties`（パース順のオフセット）を使う。サーフェスマテリアルは `PackPropertiesReflected`（D3DReflect のオフセット）を使う（[Shader/サーフェスシェーダー](../Shader/サーフェスシェーダー.md)）。

## 9. テスト

| テスト | スイート名 | 固定している性質 |
|---|---|---|
| [`ProjectComputeRunnerSelfTest.cpp`](../../../../../src/Engine/Renderer/Compute/ProjectComputeRunnerSelfTest.cpp) | `projectcomputerunner`（Fast） | 空スタック、`DispatchPoint` の文字列変換と定数値、`HasPasses` の起動点フィルタ、上限 `kMaxComputePasses`、グループ数の計算、`ClearPasses`、カメラごとの上書きが他のカメラ・他のパスへ漏れないこと |
| [`ComputeAbiSelfTest.cpp`](../../../../../src/Engine/Renderer/Compute/ComputeAbiSelfTest.cpp) | `computeabi`（Fast） | API 版が `MYE_API_VERSION` と一致。バッファの作成、UAV / SRV 名でのバインド、未知の名前は 0。`SetComputeFloat` / `Float4`。テクスチャの `"white"` / `"builtin://white"`、assetId 0 は 0。Dispatch 成功。復旧（旧デバイスの参照数ゲート通過、シェーダ・バッファの作り直し、復旧後の Dispatch 成功）。解放後の再発行は新しい世代。上限に届く |

`FxGpuBackend` のテストは `src/Engine/Engine/Compute/ComputeServiceSelfTest.cpp` にある（ヘッダのコメントで確認）。

## 10. 関連

- [Engine/Compute](../../Engine/Compute/README.md) — `ComputeService`、`Compute.ForEach`
- [Renderer/Shader](../Shader/README.md) — `LoadCompute`、`csBytecode`
- [Renderer/PostFx](../PostFx/README.md) — 起動点を呼ぶ側
- [Renderer/Device](../Device/README.md) — `gpubuf`、`RenderTexture`、デバイス消失からの復旧
- [Shared](../../../Shared/README.md) — ABI v21
