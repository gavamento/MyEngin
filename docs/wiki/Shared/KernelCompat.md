# KernelCompat.h / KernelRangeFn.h (カーネルの C++ CPU 版)

| 項目 | 内容 |
|---|---|
| 対象ソース | [`KernelCompat.h`](../../../src/Shared/KernelCompat.h)、[`KernelRangeFn.h`](../../../src/Shared/KernelRangeFn.h) |
| 層 | Shared。`GameLogic.dll` とエンジンの両方が読む |
| 関連する仕様 | [engine_spec.md](../../../engine_spec.md) の Compute.ForEach の節、[ADR-030](../../adr/ADR-030-compute-foreach.md)、[ADR-028](../../adr/ADR-028-sim-parallelism.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

1 本の `*.kernel.hlsl` を、GPU・C++ の CPU 版・C# の CPU 版で動かす。このページは C++ の CPU 版の部分である。

- `KernelCompat.h`: HLSL の型と組込み関数を C++ で再現する (D3D に依存しない)。
- `KernelRangeFn.h`: カーネル本体を、型を消した「範囲実行の関数」にする。

C# の CPU 版は [Scripting/Compute.md](../Scripting/Compute.md) にある。

## 2. 全体図

```mermaid
flowchart LR
    K["X.kernel.hlsl"] -->|"#include"| Ns["namespace mye::kernel::cpu::X"]
    Compat["KernelCompat.h"] --> Ns
    Ns --> Thunk["MakeRangeFn<br>(KernelRangeFn.h)"]
    Thunk --> Desc["MyeKernelDesc"]
    Desc --> Mod["MyeScriptModule.kernels"]
    Mod --> Run["RunKernelRange<br>(エンジン側)"]
```

`Kernels.gen.cpp` は [`tools/gen_project_files.ps1`](../../../tools/gen_project_files.ps1) が生成する。

## 3. 主要な型

### 3.1 ベクトル型 (`mye::kernel`)

`float2/3/4`、`int2/3/4`、`uint2/3/4` は `Vec2/3/4<T>` の別名である。成分は `.x .y .z .w` だけで、スウィズルはない。演算子は `+ - * / % & | ^ << >>` と単項 `-` を成分ごとに定義する。比較演算子は定義しない。

### 3.2 要素番号とビュー

| 型 | 内容 |
|---|---|
| `KernelId` | 要素番号。`uint` へは変換できる。作れるのは `KernelLauncher` だけ |
| `RWView<T>` | `data_`、`count_`。添字は `KernelId` だけ。他の型の `operator[]` は `= delete` |
| `ROView<T>` | `data_`、`count_`。`uint` で読む。範囲外は 0 初期化の `T` (D3D11 と同じ) |

`particles[id + 1]` は `id + 1` が `uint` になるため、コンパイルエラーになる。「自分の要素だけを書く」という ADR-028 の約束を型で守る。

### 3.3 範囲実行 (`KernelRangeFn.h`)

| 型・関数 | 内容 |
|---|---|
| `KernelBufferRef` | `MyeKernelBuffer` の別名 (`data`、`count`、`stride`) |
| `KernelRangeFn` | `MyeKernelRangeFn` の別名 |
| `detail::ViewOf<V>` | ビュー型ごとの stride、書き込み可否、作り方 |
| `detail::RangeTraits<Fn>` | 引数数、params サイズ、stride と書き込み可否の配列、`Thunk` |
| `MakeRangeFn<Fn>()` | カーネル本体を `KernelRangeFn` にする |
| `MakeKernelArgs<Fn>(names)` | 引数表を作る。名前の数が RW/RO の数と違うと `static_assert` |
| `MakeKernelDesc<Fn>(name, hash, args)` | カーネル表の 1 行を作る |

## 4. 主要な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Thunk<Fn>` | `bufCount` が引数数と違えば何もしない。同じならビューを作り、`[begin, end)` の各番号で `Fn(id, params, views...)` を呼ぶ |
| `RunKernelRange` ([`KernelRange.h`](../../../src/Engine/Engine/Compute/KernelRange.h)、エンジン側) | 要素を 8 個単位の塊に分けて `JobSystem::ParallelRanges` で実行する。戻るときには全要素が終わっている |

バッファの個数・stride・長さの検査は、呼び出し側の `ComputeService` が行う。要素数の上限は `kMaxKernelElements` = 4194240 で、超えると `TooManyElements` を返す。ジョブの中から呼ぶと `InJob` を返す。

## 5. 処理の流れ

```mermaid
sequenceDiagram
    participant S as "ComputeService"
    participant R as "RunKernelRange"
    participant J as "JobSystem"
    participant T as "Thunk"
    S->>R: fn, params, bufs, elementCount
    R->>J: ParallelRanges(塊の数, grain)
    J->>T: fn(params, bufs, begin, end)
    T->>T: カーネル本体を id ごとに呼ぶ
    R-->>S: RunStatus
```

## 6. アルゴリズム解説

### 6.1 名前解決

取り込む側は、カーネルを `namespace mye::kernel::cpu::<Name>` の中で `#include` する。`mye::kernel` の内側に置くと、修飾なしの `sin` や `sqrt` が CRT より先にこのヘッダの定義に解決される。外側に置くと `float` 同士で曖昧になる。

### 6.2 組込み関数の決定性

要素ごとの演算列は、左から右のスカラー式に固定する。`/fp:precise` の下で、Debug/Release とジョブ数に依らずビット一致させる。C# 版と HLSL 版も同じ式にそろえる。

| 関数 | 実装の要点 |
|---|---|
| `min` / `max` | 三項演算子 |
| `abs(float)` | 符号ビットを落とす (`std::bit_cast`)。-0.0 は +0.0 |
| `rsqrt` | 1 / `sqrt`。GPU は近似 |
| `sign` | HLSL と同じく `int` を返す |
| `sin` / `cos` | `MyeSinRad` / `MyeCosRad` を使う。範囲外だけ x - 2π·floor(x/2π + 0.5) で戻す |
| `dot` | x, y, z, w の順に左から足す |
| `normalize` | `v * rsqrt(dot(v, v))`。長さ 0 は NaN |
| `FloatToInt` | NaN は 0。[-2147483648, 2147483520] に丸めて 0 方向へ切り捨て |
| `FloatToUint` | 0 以下と NaN は 0。上限は 4294967040 |

`FloatToInt` を使うのは、C++ の float から int へのキャストが範囲外と NaN で未定義だからである。検査器は C 形式のキャストを禁止する。

### 6.3 整数ハッシュ

乱数の代わりに `HashU32` (PCG の出力関数) を使う。

```cpp
const uint state = v * 747796405u + 2891336453u;
const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
return (word >> 22u) ^ word;
```

`HashToUnitFloat` は上位 24 ビットを 1/16777216 倍して [0, 1) にする。24 ビットは `float` で厳密に表せるので、CPU と GPU でビット一致する。

### 6.4 範囲の分割

`elementCount` を 8 要素の塊に切り上げて数える。塊の区切りを固定すると、結果は分割数やジョブの有無に依らない。

## 7. 前提と落とし穴

- カーネルは自分の要素だけを書く。他の要素の書き込み結果は読まない。エンジン API、乱数、ログも使わない (engine_spec の Compute.ForEach の節)。
- 式を 1 つ変えると、C++・C#・HLSL の一致が崩れる。3 か所を同時に直す: このヘッダ、`KernelCompat.cs`、`kernel_common.hlsli`。
- ソースのコメントは、式の一覧を `plans/m91-compute-foreach/sub-01.md` の実装メモに置くと書く。計画書は実装の証拠ではない。
- カーネルを変えたら、C++ 版は `GameLogic.dll` の再ビルドが要る。ソースハッシュが違う State カーネルは実行されない。

## 8. テスト

| テスト | 固定している性質 |
|---|---|
| [`KernelSelfTest.cpp`](../../../src/Engine/Engine/Compute/KernelSelfTest.cpp) | 互換層、実行器、ハッシュ、GPU と CPU の差 |
| [`KernelLintSelfTest.cpp`](../../../src/Engine/Engine/Compute/KernelLintSelfTest.cpp) | HLSL サブセットの検査器 |
| [`ComputeScriptSelfTest.cpp`](../../../src/Engine/Engine/Compute/ComputeScriptSelfTest.cpp) | `GameLogic` のカーネル表と `ForEach` の ABI |

## 9. 関連

- [README](README.md) / [ScriptAPI.md](ScriptAPI.md) (`Compute::ForEach`)
- [Scripting/Compute.md](../Scripting/Compute.md)
