# Compute.cs / KernelCompat.cs (C# の Compute.ForEach)

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Compute.cs`](../../../src/Scripting/Compute.cs)、[`KernelCompat.cs`](../../../src/Scripting/KernelCompat.cs) |
| 層 | C# (`MyeScripting`、`MyeScripting.KernelCompat`) |
| 関連する仕様 | [engine_spec.md](../../../engine_spec.md) の Compute.ForEach の節、[ADR-030](../../adr/ADR-030-compute-foreach.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

- C# スクリプトから `Compute.ForEach` を呼ぶ API。名前・引数の順・戻り値は C++ の [`ScriptCompute.h`](../Shared/ScriptAPI.md) にそろえる。
- 変換されたカーネル (C# CPU 版) と `[ComputeKernels]` の宣言を、エンジンへ登録する。
- 変換後のコードが使う HLSL 互換型と関数を提供する。

C# CPU 版のソースは `assets/scripts/Generated/Kernels.gen.cs` である。`ManagedHost::CompileScripts` が `kernel::WriteCSharpKernels` で作り直し、ユーザーのスクリプトと一緒にコンパイルする。

## 2. 全体図

```mermaid
flowchart TD
    Hlsl[".kernel.hlsl"] -->|"WriteCSharpKernels"| Gen["Kernels.gen.cs"]
    Gen -->|"Roslyn"| Cpu["MyeKernels.名前.CpuKernel"]
    Cpu -->|"ComputeRegistration.Register"| Tbl["エンジンの C# カーネル表"]
    Attr["[ComputeKernels]"] --> Tbl
    Call["Compute.ForEach"] --> Svc["ComputeService"]
    Tbl --> Svc
```

## 3. 主要な型

| 型 | 内容 |
|---|---|
| `BufferKind` | State 0 / Fx 1 |
| `Execution` | Auto 0 / Cpu 1 / Gpu 2 |
| `JobStatus` / `JobTarget` | Done・Pending・Failed・Skipped / None・Cpu・Gpu |
| `ComputeKernelsAttribute` | クラスが使うカーネル名の宣言 |
| `Job` | `Handle` だけを持つ。0 は失敗 |
| `Buffer<T>` | `_handle` と `_count`。`T` は unmanaged |
| `ComputeCaller` | 実行中のスクリプトの型名 (`ScriptType`) とエンティティ (`Self`) |
| `KernelId`、`RWView<T>`、`ROView<T>`、`KernelBuffer` | C++ 版と同じ契約。`RWView` の添字は `KernelId` だけ、`ROView` の範囲外は `default` |

## 4. 主要な関数

| 関数 | 内容 |
|---|---|
| `Compute.CreateBuffer<T>(count, kind)` | 持ち主は `ComputeCaller.Self`。失敗は `Valid == false` |
| `Compute.ForEach(kernel, execution, in prm, b0..)` | バッファは 1〜4 本の固定オーバーロード |
| `Compute.ForEach(T[] data, ...)` | 一時の State バッファで実行し、成功時だけ書き戻す。追加バッファは 2 本まで |
| `ComputeRegistration.Register(allTypes, scriptTypes)` | カーネルと宣言を登録し、カーネル数を返す |

C++ の `ForEach` は可変長テンプレートで本数の固定上限がない (5 本以上は未テスト、engine_spec)。C# は 4 本までである。

### `ComputeCaller.Scope`

`ScriptRuntime` が各コールバックを `using` で囲む。抜けるときに前の値へ戻す。コールバックの外では `ScriptType` が null で、`ForEach` は失敗する。BT タスクの呼び出しは `Scope` で囲まないので、そこからは実行できない。

## 5. 処理の流れ (登録)

```mermaid
sequenceDiagram
    participant R as "ScriptRuntime.Compile"
    participant G as "ComputeRegistration"
    participant E as "エンジン"
    R->>G: Register(allTypes, types)
    G->>G: CpuKernel を集めて名前順
    G->>G: AllocHGlobal で表を作る
    G->>E: ComputeRegisterManagedKernels
    G->>E: ComputeSetManagedDeclarations
    G->>G: 確保した領域を解放
```

1. 名前空間が `MyeKernels.` で始まる `CpuKernel` クラスを集め、名前順に並べる。
2. `KernelName`、`SourceHash` の定数を読む。`Body` の第 2 引数の型から params のサイズを得る。第 3 引数以降は `RWView` / `ROView` で、引数名・stride・書き込み可否を取る。
3. `Range` メソッド (引数 5 個) の関数ポインタを取る。
4. 表を非管理メモリに作り、登録する。呼び出し後にすぐ解放するので、エンジン側は内容を写し取る前提である。
5. 登録は**丸ごと差し替え**である。前のアセンブリの表は残らない。

失敗したカーネルはログに出して飛ばす。エンジンが登録を断ると WARN を出す。

## 6. 実行先

C# レーンが呼ぶ `ForEach` の実行先は、エンジンの `DecideExecution` ([`ComputeDecision.cpp`](../../../src/Engine/Engine/Compute/ComputeDecision.cpp)) が決める。

| 条件 | 実行先 |
|---|---|
| State を含む | CPU (C# 版)。`Execution.Gpu` は失敗 |
| すべて Fx | 指定と設定に従う。GPU を選ぶと HLSL のシェーダが走る |
| すべて Fx で再シム中 | 省略 (Skipped) |

`Compute.cs` の冒頭コメントは「C# が呼ぶ ForEach は常に C# の CPU 版で走る」と書く。実装では Fx は GPU でも走る。コメントは「CPU で走るときは C++ 版ではなく C# 版」と読むのが実装に合う。

## 7. アルゴリズム解説 (KernelCompat)

C++ 版の [`KernelCompat.h`](../Shared/KernelCompat.md) と同じ値を返すことが契約である。C# の CPU 版の出力は、6 通りの JIT 構成で C++ 版とバイト一致すると engine_spec が記録している。

| 決まり | 理由 (ソースのコメント) |
|---|---|
| `System.Numerics` を使わない | SIMD の水平加算で、内積の加算順が変わる |
| `Math.Min` / `Max` でなく三項演算子 | C++ 版と同じ式にする |
| `Math.FusedMultiplyAdd` を使わない | FMA の縮約で値が変わる |
| 各演算の結果を `(float)(...)` で包む | 中間精度を float に固定する |
| 構造体は `Pack = 4` | HLSL の構造化バッファと同じ 4 バイト詰め |

`KernelMath` の `sin` / `cos`、`FloatToInt`、`FloatToUint`、`HashU32`、`dot` は C++ 版と同じ式である。

## 8. 前提と落とし穴

- `ForEach` できるのは `[ComputeKernels]` で宣言したカーネルだけ。属性は継承されない (`Inherited = false`)。
- Fx のハンドル・状態・実行先・読み取り値は、実行先で変わり得る。sim の分岐やフィールドの保存に使わない。
- C# が作るバッファは NoHash の別ストアに置かれ、リプレイの被覆外である。
- 式を変えたら、C++ 版との照合をやり直す (ソースのコメント)。
- カーネルを保存すると `CompileScripts` が同期で走り、数秒止まる。

## 9. テスト

| テスト | 固定している性質 |
|---|---|
| [`ComputeManagedSelfTest.cpp`](../../../src/Engine/Engine/Compute/ComputeManagedSelfTest.cpp) | C# の `ForEach` と C# CPU 版。`MyeScripting.dll` がなければ SKIP |

## 10. 関連

- [Shared/KernelCompat.md](../Shared/KernelCompat.md) / [ScriptRuntime.md](ScriptRuntime.md)
