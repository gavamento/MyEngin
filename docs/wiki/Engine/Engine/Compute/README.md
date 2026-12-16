# Engine/Compute — Compute.ForEach（要素ごとの計算とカーネル）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Compute/`](../../../../../src/Engine/Engine/Compute/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §10.12（Compute.ForEach）、[ADR-030](../../../../adr/ADR-030-compute-foreach.md)、[ADR-028](../../../../adr/ADR-028-sim-parallelism.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

スクリプト（C++ の GameLogic と C#）から「配列の要素ごとに独立した計算」を 1 つの呼び方で走らせる仕組み。呼び出しは `Compute::ForEach`（C++）と `Compute.ForEach`（C#）で、エンジン側の受け口が `ComputeService::ForEach`。次を受け持つ。

- バッファ（`State` と `Fx` の 2 種別）の保管と、決定的なハンドルの採番（`ComputeBufferStore`）
- 実行先（CPU か GPU か、失敗か）の判断（`DecideExecution`。時間を使わない純粋関数）
- CPU 版カーネルを JobSystem で割って走らせること（`RunKernelRange`）
- カーネルソース `*.kernel.hlsl` の検査（HLSL サブセットの検査器）、ソースハッシュ、C# 版と C++ 版カーネル表の生成
- 宣言（`COMPUTE_KERNELS` / `[ComputeKernels]`）と実行状況の対応表、`project_settings.json` の `"compute"` 節

次は受け持たない。

- GPU でカーネルを走らせる本体（シェーダ生成、アップロード、遅延読み戻し）→ [`Renderer/Compute`](../../Renderer/Compute/README.md)（`FxGpuBackend`）
- スクリプトの ABI 境界の定義（`MyeKernelDesc` など）と C++ 糖衣 → `src/Shared/`（[`ScriptCompute.h`](../../../../../src/Shared/ScriptCompute.h)。別担当のページ [Shared](../../../Shared/README.md)）
- C# 側の API と C# の CPU 版の登録 → `src/Scripting/`（[`Compute.cs`](../../../../../src/Scripting/Compute.cs)。別担当のページ [Scripting](../../../Scripting/README.md)）
- JobSystem そのもの → [`Core/Jobs`](../../Core/Jobs/README.md)
- スナップショットとワールドハッシュへの組み込みの本体 → [`Replay`](../Replay/README.md)

## 2. ページの構成

| ページ | 内容 |
|---|---|
| [実行モデル.md](実行モデル.md) | 並列化の単位、結果を状態へ反映する順序、決定性。`ForEach` 1 回の流れ、Tick との関係 |
| [ComputeService.md](ComputeService.md) | `ComputeService` と周辺の型（メンバー、関数、`Resolve`、`RunCpu`、`RunGpu`、観測の表） |
| [決定表.md](決定表.md) | `DecideExecution`（実行先の決定表）と `FailReason` |
| [バッファストア.md](バッファストア.md) | `ComputeBufferStore`（ハンドルの構造、採番、上限、スナップショット、ハッシュ、寿命） |
| [カーネル.md](カーネル.md) | `*.kernel.hlsl` の検査（`KernelLint`、`KernelParser`）、C# 変換、C++ カーネル表の生成、ソースハッシュ、`KernelRunner` |
| [スクリプト連携.md](スクリプト連携.md) | C++ / C# スクリプトからの呼び出し経路、登録、宣言、ホットリロード |
| [設定とインスペクター.md](設定とインスペクター.md) | `ComputeSettings`（`project_settings.json`）、`ComputeInspectorRows` |
| [テスト.md](テスト.md) | 7 組の `*SelfTest` が固定している性質 |

## 3. 構成ファイル

38 ファイルすべてを載せる。

| ファイル | 役割 |
|---|---|
| [`ComputeTypes.h`](../../../../../src/Engine/Engine/Compute/ComputeTypes.h) | 共通 enum（`BufferKind`、`Execution`、`CallerKind`、`JobStatus`、`JobTarget`）とジョブハンドルの定数 |
| [`ComputeService.h`](../../../../../src/Engine/Engine/Compute/ComputeService.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/ComputeService.cpp) | エンジン核。カーネル表、宣言表、ストア 2 本、`ForEach`、観測の表 |
| [`ComputeDecision.h`](../../../../../src/Engine/Engine/Compute/ComputeDecision.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/ComputeDecision.cpp) | 実行先を決める純粋関数 `DecideExecution` と `FailReason` |
| [`ComputeBufferStore.h`](../../../../../src/Engine/Engine/Compute/ComputeBufferStore.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/ComputeBufferStore.cpp) | バッファのストア。決定的な採番、上限、スナップショットの読み書き |
| [`ComputeSettings.h`](../../../../../src/Engine/Engine/Compute/ComputeSettings.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/ComputeSettings.cpp) | `project_settings.json` の `"compute"` 節の読み書き |
| [`ComputeInspectorRows.h`](../../../../../src/Engine/Engine/Compute/ComputeInspectorRows.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/ComputeInspectorRows.cpp) | スクリプトのインスペクターの Compute 欄の行を組み立てる |
| [`KernelRunner.h`](../../../../../src/Engine/Engine/Compute/KernelRunner.h) | 型つきの C++ 版カーネルの実行器 `RunKernelCpu`（8 要素境界の分割） |
| [`KernelRange.h`](../../../../../src/Engine/Engine/Compute/KernelRange.h) | 型を消したレンジ関数の実行器 `RunKernelRange`（`ForEach` が使う） |
| [`KernelHash.h`](../../../../../src/Engine/Engine/Compute/KernelHash.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/KernelHash.cpp) | ソースハッシュ `HashKernelSource`（BOM 除去、CRLF 正規化、FNV-1a 64） |
| [`KernelAst.h`](../../../../../src/Engine/Engine/Compute/KernelAst.h) | HLSL サブセットの構文木と型（`KType`、`Expr`、`Stmt`、`KernelProgram`） |
| [`KernelLint.h`](../../../../../src/Engine/Engine/Compute/KernelLint.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/KernelLint.cpp) | 検査器（規則 KL001〜KL028）の公開 API と型検査 `Checker` |
| [`KernelLintInternal.h`](../../../../../src/Engine/Engine/Compute/KernelLintInternal.h) | パーサと型検査が共有する内部宣言（`DiagSink`、名前の表） |
| [`KernelParser.cpp`](../../../../../src/Engine/Engine/Compute/KernelParser.cpp) | 字句解析 `Lexer` と構文解析 `Parser` |
| [`KernelCSharp.h`](../../../../../src/Engine/Engine/Compute/KernelCSharp.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/KernelCSharp.cpp) | 検査済みカーネルの C# への変換と `Kernels.gen.cs` の生成 |
| [`KernelCppCodegen.h`](../../../../../src/Engine/Engine/Compute/KernelCppCodegen.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/KernelCppCodegen.cpp) | 外部プロジェクト用の C++ カーネル表 `Kernels.gen.{h,cpp}` の生成 |
| [`ComputeServiceSelfTest.h`](../../../../../src/Engine/Engine/Compute/ComputeServiceSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/ComputeServiceSelfTest.cpp) | ストア、決定表、CPU 実行、Fx の GPU 経路（WARP） |
| [`ComputeStateSelfTest.h`](../../../../../src/Engine/Engine/Compute/ComputeStateSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/ComputeStateSelfTest.cpp) | State のスナップショット、ワールドハッシュ、寿命 |
| [`ComputeSettingsSelfTest.h`](../../../../../src/Engine/Engine/Compute/ComputeSettingsSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/ComputeSettingsSelfTest.cpp) | `"compute"` 節、Compute 欄の行、カーネルのホットリロード |
| [`ComputeScriptSelfTest.h`](../../../../../src/Engine/Engine/Compute/ComputeScriptSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/ComputeScriptSelfTest.cpp) | ABI スロット、表の差し替え、GameLogic のカーネル表と宣言 |
| [`ComputeManagedSelfTest.h`](../../../../../src/Engine/Engine/Compute/ComputeManagedSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/ComputeManagedSelfTest.cpp) | C# の `Compute.ForEach` と C# の CPU 版 |
| [`KernelSelfTest.h`](../../../../../src/Engine/Engine/Compute/KernelSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/KernelSelfTest.cpp) | 互換層、実行器、ハッシュ、GPU と CPU の差 |
| [`KernelLintSelfTest.h`](../../../../../src/Engine/Engine/Compute/KernelLintSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Compute/KernelLintSelfTest.cpp) | 検査器の負例、C# 変換の golden、コード生成 |

## 4. 全体図

```mermaid
flowchart TB
    subgraph SCR["スクリプト"]
        CPP["C++ GameLogic<br>Compute::ForEach"]
        CS["C# スクリプト<br>Compute.ForEach"]
    end
    ABI["EngineAPI の Compute スロット<br>(EngineApiTable.cpp)"]
    SVC["ComputeService"]
    DEC["DecideExecution<br>(純粋関数)"]
    STORE["ComputeBufferStore x 2<br>Game / Script"]
    RUN["RunKernelRange<br>JobSystem で並列"]
    GPU["FxGpuBackend<br>(Renderer/Compute)"]
    SRC["*.kernel.hlsl"]
    LINT["KernelLint<br>KL001-KL028"]
    GEN["KernelCSharp / KernelCppCodegen<br>CPU 版の生成"]

    CPP --> ABI
    CS --> ABI
    ABI --> SVC
    SVC --> DEC
    SVC --> STORE
    SVC --> RUN
    SVC --> GPU
    SRC --> LINT
    LINT --> SVC
    LINT --> GEN
    GEN --> CPP
    GEN --> CS
```

`ComputeService` は 1 つのプロセスに 1 つ。`EngineLoop` と `HeadlessSim` がメンバーとして持ち、`Bind` で GPU の有無を渡す（呼び出し元は [スクリプト連携.md](スクリプト連携.md) の 2 節）。

型の関係は次のとおり。

```mermaid
classDiagram
    class ComputeService {
        config_ : ComputeConfig
        gameStore_ : ComputeBufferStore
        scriptStore_ : ComputeBufferStore
        kernels_ : カーネル表
        declarations_ : 宣言表 2 言語
        sources_ : KernelSourceInfo の表
        observations_ : 観測の対応表
        ForEach()
        BeginTick()
    }
    class ComputeBufferStore {
        slots_ : State と Fx の 2 表
        Create()
        Release()
        WriteSnapshot()
    }
    class ComputeKernelDesc {
        name
        paramsSize
        args
        cpp : CpuImpl
        csharp : CpuImpl
    }
    class FxGpuBackend
    class KernelLintCache
    ComputeService *-- ComputeBufferStore
    ComputeService o-- ComputeKernelDesc
    ComputeService *-- FxGpuBackend
    ComputeService *-- KernelLintCache
```

## 5. 読み方

- 呼び出し 1 回の挙動と決定性の理由を知りたい → [実行モデル.md](実行モデル.md)
- 「なぜ失敗したか」を調べたい → [決定表.md](決定表.md) の `FailReason` の表と、[ComputeService.md](ComputeService.md) の `Resolve`
- カーネルを書く・検査で弾かれた → [カーネル.md](カーネル.md)
- C# から呼ぶ・宣言を書く → [スクリプト連携.md](スクリプト連携.md)

## 6. 前提と落とし穴（要約）

詳細は各ページに書く。ここには全体に関わるものだけを挙げる。

- **State は常に CPU で同期実行する。** スナップショット、ワールドハッシュ、Replay の対象。GPU を候補にするのは `Fx` だけで、`Fx` の値を sim の分岐に使ってはいけない（ADR-030 D1、D11）。
- **カーネルは「自分の要素だけを書く」。** この約束があるので、割り方（chunk 数、ワーカー数、jobs の有無）が結果に影響しない。`RW` の添字を `KernelId` だけにして型で守る（ADR-030 D4）。
- **宣言していないカーネルは実行せずに失敗する。** 判定はすべての判定より先（ADR-030 D18）。BT タスクなど、スクリプトのコールバックの外からの呼び出しも失敗する。
- **ジョブの中から `ForEach` を呼ぶと失敗する。** JobSystem はネスト並列に対応しない。
- **CPU 版が古い（ソースハッシュが違う）と `State` の実行は拒否される。** C++ は GameLogic の再ビルドが要る。
- **C# の呼び出しは常に C# 版、C++ の呼び出しは常に C++ 版。** 両者はバイト一致するが、レーンごとにストアが別（C# のストアは Replay の対象外）。

## 7. 実装とドキュメントの食い違い

読んだ範囲で見つけたもの。

- ADR-030 D7 は State のストアを `ComputeStateStore` と書くが、実装の型名は `ComputeBufferStore`（State と Fx の両方の表を持つ）。
- `ComputeBufferStore.h` のコメントは「ADR-030 D29」を参照するが、ADR-030 の見出しは D1〜D28 までで、D29 は D7 と D11 の本文中の言及にとどまる。内容（State と Fx を別の表と採番にする）は ADR の D11 に書かれている。

## 8. 関連

- 仕様: [engine_spec.md](../../../../../engine_spec.md) §10.12、§11（決定性）
- ADR: [ADR-030](../../../../adr/ADR-030-compute-foreach.md)、[ADR-028](../../../../adr/ADR-028-sim-parallelism.md)
- 隣のモジュール: [Renderer/Compute](../../Renderer/Compute/README.md)、[Core/Jobs](../../Core/Jobs/README.md)、[Replay](../Replay/README.md)、[Script](../Script/README.md)、[Loop](../Loop/README.md)、[HotReload](../HotReload/README.md)
