# Scripting (C# スクリプトのホスト、managed 側)

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Scripting/`](../../../src/Scripting/) |
| 層 | C# アセンブリ `MyeScripting.dll`。エンジンが CoreCLR に読み込む |
| 関連する仕様 | [engine_spec.md](../../../engine_spec.md) §5.2、Compute.ForEach と BT の節、[ADR-004](../../adr/ADR-004-replay-consistency.md)、[ADR-030](../../adr/ADR-030-compute-foreach.md) |
| 確認したコミット | `2863e97` |

ホスト側の C++ (`ManagedHost`) の解説は [Engine/Script](../Engine/Engine/Script/README.md) にある。

## 1. 役割

`assets/scripts/*.cs` を実行時にコンパイルして動かす。C++ スクリプトと並ぶ 2 本目のレーンである。

- エンジンとの通信は、[`EngineAPI.h`](../../../src/Shared/EngineAPI.h) の表だけで行う ([Shared の解説](../Shared/README.md))。
- C# レーンは決定性の対象外である。フィールドの値は managed オブジェクトが持ち、ECS 側は `int32` の handle だけを持つ。
- そのコンポーネントには `kComponentScriptState | kComponentNoHash` が付く。

## 2. 構成ファイル

| ファイル | 内容 | 解説 |
|---|---|---|
| [`Bootstrap.cs`](../../../src/Scripting/Bootstrap.cs) | 起動の入口。版を照合し、vtable を埋める | [Interop.md](Interop.md) |
| [`Interop.cs`](../../../src/Scripting/Interop.cs) | POD の写し、`MyeEngineApi`、`ManagedVTable`、`Engine` 静的クラス | [Interop.md](Interop.md) |
| [`ScriptRuntime.cs`](../../../src/Scripting/ScriptRuntime.cs) | Roslyn のコンパイル、インスタンス、フィールド、BT タスク | [ScriptRuntime.md](ScriptRuntime.md) |
| [`MyeScript.cs`](../../../src/Scripting/MyeScript.cs) | ユーザーが使う `MyeScript`、`MyeEntity`、`MyeBtTask` | [MyeScript.md](MyeScript.md) |
| [`Compute.cs`](../../../src/Scripting/Compute.cs) | `Compute.ForEach` の C# 側と、C# CPU 版の登録 | [Compute.md](Compute.md) |
| [`KernelCompat.cs`](../../../src/Scripting/KernelCompat.cs) | 変換されたカーネルが使う HLSL 互換層 | [Compute.md](Compute.md) |
| [`MyeScripting.csproj`](../../../src/Scripting/MyeScripting.csproj) | net8.0、x64、`AllowUnsafeBlocks`、Roslyn (`Microsoft.CodeAnalysis.CSharp` 4.8.0) | 本ページ |

出力先は `bin\x64\<構成>\` である。`MyEngine.sln` とは別に、[`tools/build_managed.bat`](../../../tools/build_managed.bat) `<構成>` でビルドする。復元を伴う手順を、ネイティブの MSBuild に混ぜないためである。

## 3. 全体図

```mermaid
flowchart LR
    Loop["EngineLoop"] -->|"Init"| Host["ManagedHost (C++)"]
    Host -->|"hostfxr"| Clr["CoreCLR"]
    Clr --> Boot["Bootstrap.Initialize"]
    Boot -->|"vtable を埋める"| Host
    Host -->|"vtable 呼び出し"| Rt["ScriptRuntime"]
    Rt -->|"Roslyn"| Alc["collectible ALC<br>ユーザー型"]
    Alc -->|"MyeScript の糖衣"| Eng["Engine (Interop.cs)"]
    Eng -->|"関数ポインタ"| Api["MyeEngineApi"]
```

## 4. 主要な型

| 型 | 内容 |
|---|---|
| `MyeEngineApi` (C#) | 表の写し。`kExpectedApiVersion = 38u` |
| `ManagedVTable` / `MyeManagedVTable` | エンジン → C# の関数ポインタ 19 個 |
| `BootstrapArgs` / `MyeBootstrapArgs` | `api`、`outVtable`、`managedApiVersion` |
| `ScriptRuntime` | シングルトン `Inst`。型・インスタンス・退避データを持つ |

## 5. 起動の流れ

```mermaid
sequenceDiagram
    participant E as "EngineLoop"
    participant H as "ManagedHost"
    participant F as "hostfxr"
    participant B as "Bootstrap"
    E->>H: Init(exeDir, scene)
    H->>H: BuildEngineApi
    H->>F: initialize_for_runtime_config
    H->>F: get_runtime_delegate
    H->>B: Initialize(args)
    B-->>H: 版の照合と vtable
    E->>H: SetComputeService
    E->>H: CompileScripts(assets\scripts)
```

1. `ManagedHost::Init` は、exe の隣の `MyeScripting.dll` と `.runtimeconfig.json` を確かめる。なければ WARN を出して C# レーンを無効にする。
2. exe の隣に `dotnet\host\fxr` があれば、`DOTNET_ROOT` をそこへ向ける。.NET を入れていない配布先でも動く。
3. `nethost` の `get_hostfxr_path` で `hostfxr.dll` を探し、読み込む。
4. `hostfxr_initialize_for_runtime_config` の戻り値は 0・1・2 を成功とする。
5. `load_assembly_and_get_function_pointer` で `MyeScripting.Bootstrap.Initialize` を取り出す。
6. `Initialize` が版を照合し、vtable を埋める。版が違えば戻り値 3 で、C# レーンだけが止まる。C++ レーンは動き続ける。
7. `EngineLoop` は `SetComputeService` を `CompileScripts` より**前**に呼ぶ。逆だとカーネルの登録が拒否される。
8. `schema::WriteCSharpBindings` で定数とアクセサを生成し、`CompileScripts` を呼ぶ。

終了時の `Shutdown` は、C# のカーネル表と宣言表を空にしてから `hostfxr_close` を呼ぶ。表がランタイム内のコードを指しているためである。

## 6. C# レーンが動く条件

`TickRunner.cpp` は Tick ごとに次を判定する。

```cpp
runManaged = ctx.simulateScripts && managedHost.IsReady()
    && !Recording() && !Verifying() && !Networked() && !ts.resim;
```

| 状況 | C# の動き |
|---|---|
| 通常の Play | 動く |
| リプレイの記録・検証、ネット対戦、再シミュレーション | 動かない。BT の C# タスクは失敗になる |

1 Tick の順序は次のとおりである。

| フェーズ | 呼び出し |
|---|---|
| 3 | C++ の `RunStartAndUpdate` の後に C# の `RunStartAndUpdate`。続いてメッセージ配達 |
| 衝突の後 | Trigger / Collision の配信 |
| 5 | LateUpdate。続いてメッセージ配達 |

順序の詳細は `TickRunner.cpp` と [Engine/Script の解説](../Engine/Engine/Script/README.md) を参照する。

## 7. 前提と落とし穴

- C# のフィールド値は World の外にあり、ハッシュにもスナップショットにも入らない。C# が変えた Transform などは ECS に残るが、記録・検証では C# が走らない。
- ハッシュ対象の状態を作る一部のスロット (メッセージ送信、手触りの再生、`FieldAddImpulse`、`SetInputText`) は、C# からの呼び出しを拒否する。
- 一方、`Transform` の書き込みや剛体の操作は C# からも通る。C# だけで作ったゲームの動きは、リプレイで再現できない。
- `Interop.cs` は位置で対応する。表を変えたら必ず両方を直す ([Shared の手順](../Shared/README.md))。

## 8. テスト

| テスト | 固定している性質 |
|---|---|
| [`check_rules.ps1`](../../../tools/check_rules.ps1) 規則 11 | 表の写しと版の一致 |
| [`ComputeManagedSelfTest.cpp`](../../../src/Engine/Engine/Compute/ComputeManagedSelfTest.cpp) | 実物の CoreCLR と Roslyn での `Compute.ForEach`。`MyeScripting.dll` がなければ SKIP |
| [`SceneRestoreSelfTest.cpp`](../../../src/Editor/ChangeTracking/SceneRestoreSelfTest.cpp) | C# コンポーネントの復元。DLL がなければ SKIP |
| [`BehaviorTreeSelfTest.cpp`](../../../src/Engine/Engine/AI/BehaviorTreeSelfTest.cpp) | BT タスクの扱い |

SKIP は成功ではない。C# の経路を確かめるには、先に `build_managed.bat` でビルドする。

## 9. 関連

- [Shared (C ABI)](../Shared/README.md)
- [Engine/Script (C++ ホスト)](../Engine/Engine/Script/README.md)
