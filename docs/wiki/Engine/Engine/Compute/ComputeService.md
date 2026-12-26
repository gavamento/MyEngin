# Compute — ComputeService

[README に戻る](README.md)

対象: [`ComputeService.h`](../../../../../src/Engine/Engine/Compute/ComputeService.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/ComputeService.cpp)、[`ComputeTypes.h`](../../../../../src/Engine/Engine/Compute/ComputeTypes.h)

`ComputeService` はエンジン核である。カーネル表、宣言表、ソース情報、2 本のバッファストア、GPU バックエンド、観測の表を 1 か所に持ち、`ForEach` を実行する。コピー不可（`= delete`）。名前空間は `mye::compute`。

## 1. 共通 enum と定数（`ComputeTypes.h`）

| 名前 | 値 | 意味 |
|---|---|---|
| `BufferKind::State` / `Fx` | 0 / 1 | State = ゲーム状態（常に CPU・決定的）。Fx = 演出（GPU 候補） |
| `Execution::Auto` / `Cpu` / `Gpu` | 0 / 1 / 2 | 実行先の指定。ABI の `execution` と同値 |
| `CallerKind::Cpp` / `CSharp` | 0 / 1 | 呼び出し元の言語。CPU 版とストアがこれで決まる（ADR-030 D25） |
| `JobStatus::Done` / `Pending` / `Failed` / `Skipped` | 0 / 1 / 2 / 3 | `Status()` の結果 |
| `JobTarget::None` / `Cpu` / `Gpu` | 0 / 1 / 2 | `Target()` の結果 |
| `kJobFailed` | 0 | 失敗 |
| `kJobDoneCpu` | 1 | 同期で完了した CPU 実行 |
| `kJobSkipped` | 2 | resim の Fx |
| `kJobGpuBase` | `0x100` | GPU の非同期ジョブ。この値 + `FxGpuBackend` の連番 |

CPU 実行と Skipped を定数にする理由はソースのコメントにある。ハンドルをスクリプトの FIELD に保存されても、record / resim / デバイスの有無で値が割れないようにするためである。

## 2. 設定と登録の型

### `ComputeConfig`（負荷枠と実行ポリシー）

| メンバー | 型 | 既定 | 意味 |
|---|---|---|---|
| `gpuMinElements` | `uint32_t` | 4096 | `Auto` で GPU を選ぶ要素数の下限 |
| `cpuMaxChunks` | `uint32_t` | 0 | CPU 版の chunk 数の上限。0 = 制限なし |
| `fxUploadBytesPerTick` | `uint64_t` | 8388608（8 MiB） | 1 Tick に GPU へ写す Fx のバイト数の上限 |
| `fxDispatchPerTick` | `uint32_t` | 64 | 1 Tick の GPU dispatch 回数の上限 |
| `stateTotalBytes` | `uint64_t` | 8388608（8 MiB） | 生きている State の合計バイト数の上限 |
| `forceCpu` | `bool` | `false` | `--compute-force-cpu`。Fx も CPU に固定する |
| `alwaysWaitGpu` | `bool` | `false` | 決定的撮影・selftest。GPU 実行の直後に結果を待って反映する |

`SetConfig` は `stateTotalBytes` を 2 本のストアへ渡す。読み込みは [設定とインスペクター.md](設定とインスペクター.md)。

### `ComputeKernelDesc` とその部品

| 型 | メンバー | 意味 |
|---|---|---|
| `KernelArgDesc` | `name` | HLSL の変数名。GPU のバインドはシェーダのリフレクションの名前で引く |
| | `writable` | `RW` なら真 |
| | `stride` | 1 要素のバイト数 |
| `CpuImpl` | `range` | `KernelRangeFn`。無ければ `nullptr` |
| | `sourceHash` | この CPU 版を作ったときの `HashKernelSource` |
| `ComputeKernelDesc` | `name` | カーネル名 |
| | `paramsSize` | params 構造体のバイト数（4 の倍数、0 より大きい） |
| | `args` | 宣言順。`[0]` は `RW` 必須 |
| | `cpp` / `csharp` | 言語ごとの CPU 版。独立に持てる（ADR-030 D25） |

`ValidateKernelDesc` が検査する条件は、`name` が空でない、`paramsSize > 0` かつ 4 の倍数、`args` が空でなく `args[0].writable`、各引数の `name` が空でなく `stride > 0` かつ 4 の倍数、`RW` の数が `FxGpuBackend::kMaxReadWrite`（8）以下、`RO` の数が `FxGpuBackend::kMaxReadOnly`（32）以下。満たさなければ ERROR ログを出して登録しない。

### `KernelSourceInfo`（ディスク上のソースの検査結果）

| メンバー | 型 | 意味 |
|---|---|---|
| `lint` | `LintState` | `Ok` / `Violation` / `Unknown` |
| `hash` | `uint64_t` | `HashKernelSource` の値 |
| `path` | `std::wstring` | 読んだファイル（`NormalizePathKey` 済み）。空 = 手で登録した情報 |
| `violation` | `std::string` | 最初の検査違反（`file(12): error KL005 [swizzle]: ...`）。違反が無ければ空 |
| `conflict` | `std::string` | GPU が読む `.kernel.hlsl` と別のファイルだったときの説明 |

### `ForEachArgs` と `ComputeCaller`

| 型 | メンバー | 意味 |
|---|---|---|
| `ComputeCaller` | `kind` | 呼び出し元の言語 |
| | `scriptType` | スクリプト型名。空 = スクリプトではない（BT タスクなど） |
| `ForEachArgs` | `caller`、`kernel` | 呼び出し元とカーネル名 |
| | `execution` | `Auto` / `Cpu` / `Gpu` |
| | `params`、`paramsSize` | params 構造体の先頭とバイト数 |
| | `buffers`、`bufferCount` | バッファのハンドルの配列（宣言順） |

### 観測の表

`KernelObservation` は（スクリプト型 x カーネル名）ごとの最後の実行の記録で、表示専用である。スナップショットにもハッシュにも入れない。

| メンバー | 型 | 意味 |
|---|---|---|
| `lastKind` | `DecisionKind` | 最後の決定（既定は `Failed`） |
| `lastFail` | `FailReason` | 最後の失敗理由 |
| `lastNote` | `DecisionNote` | `SubstitutedByCpu` など |
| `lastTarget` | `JobTarget` | 実際に走った先 |
| `lastElements` | `uint32_t` | 要素数 |
| `lastUploadBytes` / `lastReadbackBytes` | `uint64_t` | 最後の GPU 実行の upload と readback のバイト数 |
| `lastCpuMs` | `double` | CPU 実行の所要時間（ミリ秒。`steady_clock`）。判断に使わない |
| `calls` / `failures` / `gpuDispatches` / `waitCount` | `uint64_t` | 累計 |

キーは `ObservationKey{scriptType, kernel}` で、`operator<` が型名、カーネル名の順に比べる。`std::map` なので走査順は昇順で決定的である。

## 3. `ComputeService` のメンバー変数

| 名前 | 型 | 意味 |
|---|---|---|
| `config_` | `ComputeConfig` | 負荷枠と実行ポリシー |
| `gameStore_` | `ComputeBufferStore` | C++ レーンのストア（`StoreLane::Game`）。State はスナップショットとハッシュの対象 |
| `scriptStore_` | `ComputeBufferStore` | C# レーンのストア（`StoreLane::Script`）。NoHash |
| `jobs_` | `jobs::JobSystem*` | CPU 版を割る JobSystem。既定は `jobs::System()`、`Bind` で差し替え可 |
| `gpu_` | `std::unique_ptr<FxGpuBackend>` | Fx の GPU 実行（[Renderer/Compute](../../Renderer/Compute/README.md)） |
| `resim_` | `bool` | `BeginTick` で受け取った resim の印 |
| `tickDispatches_` / `tickUploadBytes_` | `uint32_t` / `uint64_t` | 今 Tick の GPU 枠の使用量。`BeginTick` で 0 に戻る |
| `kernels_` | `std::map<std::string, ComputeKernelDesc>` | カーネル表（名前の昇順） |
| `declarations_[2]` | `DeclarationMap` | 宣言表。`[CallerKind]` で引く。スクリプト型名から宣言したカーネル名の `std::set` |
| `sources_` | `std::map<std::string, KernelSourceInfo>` | ディスク上のソースの情報 |
| `kernelDir_` | `std::wstring` | `ScanKernelSources` が渡された dir |
| `shaders_` | `ShaderManager*` | CPU と GPU が同じファイルを読むかの照合に使う |
| `overrideCpu_` | `std::set<std::string>` | カーネル単位の CPU 固定 |
| `lintCache_` | `kernel::KernelLintCache` | 検査結果のキャッシュ（ソースのハッシュが変われば作り直す） |
| `observations_` | `std::map<ObservationKey, KernelObservation>` | 観測の表 |
| `logged_` | `std::set<std::string>` | `LogOnce` の重複抑止のキー |

宣言表は `std::less<>` の透過比較で、`std::string_view` のまま引ける。

## 4. 主要な関数

### 4.1 配線と Tick

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `Bind(device, shaders, js)` | `FxGpuBackend::Bind` で GPU を渡し、`shaders_` を覚え、`VerifyKernelSourceAgreement()` を呼び、`jobs_` を設定する。device / shaders が null ならデバイス無し（Fx は CPU 版で代替） | `EngineLoop.cpp`（デバイスあり）、`HeadlessSim.cpp`（`Bind(nullptr, nullptr)`） |
| `SetConfig(config)` | `config_` を差し替え、2 本のストアへ `stateTotalBytes` を渡す | `ApplyComputeSettings`、`EngineLoop.cpp` の起動オプション |
| `BeginTick(resim)` | `resim_` を設定し、`tickDispatches_` と `tickUploadBytes_` を 0 に戻す | `TickRunner.cpp`（Tick の頭） |

### 4.2 カーネル表と宣言

| 関数 | 内容 |
|---|---|
| `RegisterKernel(desc)` | `ValidateKernelDesc` を通れば `kernels_[name]` に入れる（既存は上書き） |
| `ClearKernels()` | `kernels_` を空にする |
| `ReplaceKernels(lane, descs)` | その言語（lane）の CPU 版を全部外し、`descs` で置き換える。詳細は次項 |
| `ReplaceDeclarations(lane, map)` | `declarations_[lane]` を丸ごと差し替える（スクリプト型名から宣言名の集合）。引数なしのオーバーロードは `CallerKind::Cpp` |
| `IsDeclared(lane, type, kernel)` | その言語の宣言表にあるか。lane を省略すると、どちらかにあれば真（インスペクター用） |
| `DeclaredKernels(lane, type)` | 宣言したカーネル名（`std::set` なので名前順） |

**`ReplaceKernels` の手順**（`ComputeService.cpp`）:

1. 全カーネルについて、lane の CPU 版（`range != nullptr`）を持っていたものを `hadImpl` に記録し、lane の CPU 版を空にする。もう一方の言語の CPU 版は残す。
2. `descs` の各要素を `ValidateKernelDesc` で検査し、不合格はスキップする。
3. 表に無ければそのまま追加する。表にあって引数表（`paramsSize`、`args` の名前、`writable`、`stride`）が食い違えば、もう一方の言語の CPU 版を空にし、引数表を新しいものに置き換える（古い版を新しい引数表で走らせない）。lane の CPU 版は新しいものを入れる。
4. 最後に、どちらの CPU 版も無くなり、かつこの lane が差し替え前に持っていたカーネルだけを表から消す。

`ReplaceKernels` と `ReplaceDeclarations` は、GameLogic.dll の読込・ホットリロード（C++）と C# の再コンパイル（C#）で、旧モジュールの解放の前に呼ばれる。詳細は [スクリプト連携.md](スクリプト連携.md)。

### 4.3 ソース情報

| 関数 | 内容 | 呼び出し元 |
|---|---|---|
| `ScanKernelSources(dir)` | `sources_` を空にし、`kernelDir_` を覚え、`dir` 直下の `*.kernel.hlsl` をパスの昇順（検査ログの順序を決定的にするため）に読んで `UpdateKernelSource` を呼ぶ。読めた数を返す | `ScriptHost::PublishCompute` |
| `UpdateKernelSource(fileName, text, path)` | `lintCache_.Get` で検査し、`KernelSourceInfo`（`lint`、`hash`、`path`、最初の `violation`）を作って `sources_[kernelName]` に入れる。違反はすべて ERROR ログに出す | `ScanKernelSources`、`ReloadKernelSource` |
| `ReloadKernelSource(normPath)` | FileWatcher が拾った 1 本を読み直す。FileWatcher のパスは小文字化済みなので、カーネル名の綴りはディスクのファイル名から取る。ファイルが無ければ覚えていたカーネルを `sources_` から外す。内容（ハッシュ）が変わった・現れた・消えたら真 | `ReloadHub.cpp` |
| `VerifyKernelSourceAgreement()` | 各カーネルについて、CPU 側が覚えたパスと `ShaderManager::ResolveShaderPath(<名前>.kernel)` のパスを比べる。食い違えば `conflict` を立て `lint = Violation` にして ERROR を 1 回出す。食い違った数を返す | `Bind`、`PublishCompute`、`ReloadHub.cpp` |
| `SetKernelSourceInfo`、`HasKernelSource`、`HasKernel`、`FindKernel`、`FindKernelSource` | 表の設定と問い合わせ | テスト、インスペクター |
| `SetKernelOverrideCpu(kernel, cpuOnly)`、`IsKernelOverrideCpu`、`KernelOverridesCpu` | カーネル単位の CPU 固定 | インスペクター、`ApplyComputeSettings` |

`VerifyKernelSourceAgreement` が必要な理由は ADR-030 決定 17 にある。外部プロジェクトでは `ShaderManager` の索引が assetsRoot 配下だけを走査するので、プロジェクト内の同名カーネル、`kernels\` 以外に置いたファイルがあると、CPU と GPU が別のファイルを読む。食い違いを検査違反扱いにして、その場で `ForEach` を失敗にする。

### 4.4 バッファ

| 関数 | 内容 |
|---|---|
| `CreateBuffer(lane, count, stride, kind, owner)` | `Store(lane).Create(...)`。0 = 失敗。`owner` が null でなければ、そのエンティティが破棄された Tick の末に自動解放 |
| `ReleaseBuffer(lane, handle)` | ストアから解放し、成功したら `gpu_->Forget(handle)` で GPU 側の対応物も捨てる |
| `WriteBuffer(lane, handle, src, count)` | ストアへ書き、成功したら `gpu_->Discard(handle)`（CPU が書いたので、GPU から戻る古い結果で上書きされないようにする） |
| `ReadBuffer(lane, handle, dst, count, wait)` | Fx で GPU に未反映の結果があれば `Poll(..., wait)` でミラーへ取り込み、ストアから読む。Fx は最新の完了済み結果を返す（待たない）。`wait=true` で明示ストール |
| `Store(lane)` | `CallerKind::Cpp` なら `gameStore_`、それ以外は `scriptStore_` |
| `ReleaseDeadOwners(world)` | 両方のストア、State と Fx の順、各表のスロット昇順に走査し、`live` かつ `owner` が null でなく `!world.IsAlive(owner)` のものを `ReleaseBuffer` する。解放数を返す |
| `ReleaseAllBuffers()` | 両ストアの Fx について `gpu_->Forget` を呼んだうえで `ReleaseAll()`（スロット表と世代を初期状態へ）。次のセッションの採番が新規起動と同じになる |
| `WriteGameSnapshot` / `ReadGameSnapshot` / `ApplyGameSnapshot` | `gameStore_` の State の表だけをスナップショットへ入出力する（Fx と C# 用ストアは入れない）。`ApplyGameSnapshot` は Fx の表と GPU 側に触らない（ADR-030 D11） |

### 4.5 実行

| 関数 | 内容 |
|---|---|
| `ForEach(args)` | 実行の入口。流れは [実行モデル.md](実行モデル.md) 3 節 |
| `Status(job)` | `kJobFailed` は `Failed`、`kJobDoneCpu` は `Done`、`kJobSkipped` は `Skipped`。`kJobGpuBase` 未満の他の値は `Failed`。GPU のジョブは `serial = job - kJobGpuBase` で、`serial == 0` か `serial > Submitted()` なら `Failed`、`Completed() >= serial` なら `Done`、そうでなければ `Pending` |
| `Target(job)` | `kJobDoneCpu` は `Cpu`。`job != kJobGpuBase` かつ `job - kJobGpuBase <= Submitted()` なら `Gpu`。それ以外（`kJobSkipped` を含む）は `None` |
| `Wait(job)` | `kJobGpuBase` 未満は `kJobDoneCpu` と `kJobSkipped` のとき真。GPU のジョブは `WaitSerial(serial)` |
| `ReleaseGpu()` / `RecreateGpu()` | デバイス消失（M88）。`ReleaseGpu` は終わっていた Fx の結果を拾えるだけ拾い（`Poll(wait=false)`）、全 Fx の `fxCpuDirty = true`（復旧後は CPU ミラーから作り直して upload する）にして `gpu_->ReleaseGpu()`。CPU ミラーは残る |

### 4.6 内部関数

**`Resolve(args, desc, out, why)`** は引数を検証して `Resolved` を作る。

| `Resolved` のメンバー | 型 | 意味 |
|---|---|---|
| `store` | `ComputeBufferStore*` | 呼び出し元の言語のストア |
| `slots` | `std::vector<Slot*>` | 引数の並び |
| `handles` | `std::vector<uint64_t>` | ハンドルの写し |
| `elementCount` | `uint32_t` | 第 1 引数の要素数 |
| `hasState` | `bool` | 1 つでも State があるか |
| `writesStateReadsFx` | `bool` | State の `RW` があり、かつ Fx が混ざる |
| `pendingUploadBytes` | `uint64_t` | GPU で走らせるときに写す量（`fxCpuDirty` の Fx の `count * stride` の合計。枠の判定用） |

失敗する条件（理由は既定で `BadArgs`）:

1. `desc == nullptr`、`bufferCount != desc->args.size()`、`buffers == nullptr`、`paramsSize != desc->paramsSize`、`params == nullptr`
2. ハンドルが無効、または `stride` が引数表と違う
3. `elementCount` が `kMaxKernelElements`（4194240）を超える（理由は `TooManyElements`）
4. `RW` の引数の要素数が `elementCount` 未満
5. 同じハンドルが 2 回渡され、どちらかが `RW`

**`MakeDecisionInput`** は決定表の入力 `DecisionInput` を作る。`callerIsScript = !scriptType.empty()`、`declared = IsDeclared(kind, scriptType, kernel)`、`lint` は `sources_` の値（カーネルかソースが無ければ `Unknown`）、`cpuVersion` は呼び出し元の言語の `CpuImpl::range != nullptr`、`hashMatch` は `impl.sourceHash == sources_[kernel].hash`。`gpuBudgetOk` は `tickDispatches_ < fxDispatchPerTick` かつ `tickUploadBytes_ + pendingUpload <= fxUploadBytesPerTick`。時間は入れない。

**`RunCpu`** は次の順に動く。

1. `SyncFxMirror`: Fx の引数で GPU に未反映の結果があれば、`waitCount` を増やして `Poll(wait=true)` で待つ。失敗すれば `CpuRunFailed`。
2. 各引数から `KernelBufferRef{data, count, stride}` を作る。
3. 呼び出し元の言語の `CpuImpl` を選び、`RunOptions::maxChunks = cpuMaxChunks` で `RunKernelRange` を呼ぶ。所要時間を `lastCpuMs` に記録する。
4. 失敗時は `RunStatus` を `FailReason`（`InJob`、`TooManyElements`、`CpuRunFailed`）へ変換して `kJobFailed`。
5. 成功時、書き込み可能な Fx の引数について `fxCpuDirty = true` と `gpu_->Discard(handle)`。`lastTarget = Cpu` として `kJobDoneCpu`。

**`RunGpu`** は `FxGpuBackend::Request` を作る。`io.upload = fxCpuDirty`、`RW` は `readWrite`、`RO` は `readOnly` の列へ入れる。`gpu_->Dispatch(req, &uploaded)` が 0 を返せば `GpuDispatchFailed`。成功したら `fxCpuDirty = false`、`tickDispatches_` と `tickUploadBytes_` を加算し、観測（`lastUploadBytes`、`lastReadbackBytes`、`gpuDispatches`）を更新し、`kJobGpuBase + serial` を返す。`alwaysWaitGpu` なら `WaitSerial` と `Poll(wait=true)` で結果を反映する。

**`LogOnce`** は `scriptType|kernel|level|理由|detail` をキーに `logged_` へ挿入し、初回だけログを出す（失敗は ERROR、代替実行は WARN）。`ClearObservations()` が `logged_` も空にする。

**`KernelDescFromAbi(desc, lane)`** は ABI の `MyeKernelDesc` を `ComputeKernelDesc` へ変換する。文字列はすべてコピーするので、DLL を解放しても残る。lane 側の `CpuImpl` に `range` と `sourceHash` が入る。

## 5. 呼び出し元

| 呼び出し | 場所 |
|---|---|
| `ForEach`、`CreateBuffer`、`ReleaseBuffer`、`WriteBuffer`、`ReadBuffer`、`Status`、`Target`、`Wait`、`ReplaceKernels`（C#）、`ReplaceDeclarations`（C#） | [`EngineApiTable.cpp`](../../../../../src/Engine/Engine/Script/EngineApiTable.cpp) の `FillComputeSlots` |
| `ReplaceKernels`（C++）、`ReplaceDeclarations`（C++）、`ScanKernelSources`、`VerifyKernelSourceAgreement` | [`ScriptHost.cpp`](../../../../../src/Engine/Engine/Script/ScriptHost.cpp) の `PublishCompute` |
| `ReplaceKernels` / `ReplaceDeclarations`（C# を空にする） | [`ManagedHost.cpp`](../../../../../src/Engine/Engine/Script/ManagedHost.cpp) |
| `BeginTick`、`ReleaseDeadOwners`、`ReleaseAllBuffers` | [`TickRunner.cpp`](../../../../../src/Engine/Engine/Loop/TickRunner.cpp) |
| `ReleaseAllBuffers` | [`PlayModeController.cpp`](../../../../../src/Editor/Scene/PlayModeController.cpp) |
| `Bind`、`SetConfig`、`ReleaseGpu`、`RecreateGpu` | [`EngineLoop.cpp`](../../../../../src/Engine/Engine/Loop/EngineLoop.cpp) |
| `Bind(nullptr, nullptr)` | [`HeadlessSim.cpp`](../../../../../src/Engine/Engine/Loop/HeadlessSim.cpp) |
| `ReloadKernelSource`、`VerifyKernelSourceAgreement` | [`ReloadHub.cpp`](../../../../../src/Engine/Engine/HotReload/ReloadHub.cpp) |
| `Write/Read/ApplyGameSnapshot` | [`SimSnapshot.cpp`](../../../../../src/Engine/Engine/Replay/SimSnapshot.cpp) |

## 6. 前提と落とし穴

- **宣言の判定が最初。** 宣言していない呼び出しは、引数が不正でもカーネルが無くても `NotDeclared` になる（`MakeDecisionInput` は `Resolve` が失敗しても作られ、`DecideExecution` が先に宣言を見る）。
- **失敗した判定ではバッファに触らない。** `Resolve` は読むだけで、失敗の経路は `Slot::data` に書かない。`ComputeServiceSelfTest` が「失敗時の不変」を確かめる。
- **ハンドルは言語ごとに別空間。** C# のストアのハンドルを C++ レーンに渡すと 0（無効）になる。世代欄の上位 2 bit の印（Game = `0b10`、Script = `0b11`）で弾く。[バッファストア.md](バッファストア.md) 参照。
- **`Status` と `Target` は Fx の値が実行先で変わる。** FIELD に保存したり sim の分岐に使ったりしてはいけない（`ScriptCompute.h` の注意）。
- **`ReleaseGpu` の後も `ForEach` は呼べる。** CPU ミラーが残るので、復旧後の最初の GPU 実行で作り直して upload する。
- **`jobs_` の寿命。** 既定では `jobs::System()` を指す。`Bind` で渡す JobSystem はサービスより長く生きる必要がある（所有しない生ポインタ）。
- **スレッド。** `ComputeService` 自身はロックを持たない。`ForEach` や `Create` は sim のスレッドから呼ぶ前提である。並列化されるのは `RunKernelRange` の中だけ。`KernelLintCache` だけは `std::mutex` を持つ。

## 7. 関連

- [実行モデル.md](実行モデル.md)、[決定表.md](決定表.md)、[バッファストア.md](バッファストア.md)、[スクリプト連携.md](スクリプト連携.md)
- [Renderer/Compute](../../Renderer/Compute/README.md)（`FxGpuBackend`）
- [ADR-030](../../../../adr/ADR-030-compute-foreach.md)
