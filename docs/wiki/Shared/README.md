# Shared (DLL 境界の C ABI)

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Shared/`](../../../src/Shared/) |
| 層 | Shared。エンジン本体 (`Engine.lib`) と `GameLogic.dll` の両方が読むヘッダだけを置く |
| 関連する仕様 | [engine_spec.md](../../../engine_spec.md) §5.2 (スクリプト)・§8.4 (DLL の境界)、[ADR-002](../../adr/ADR-002-dll-only-hot-reload.md)、[ADR-030](../../adr/ADR-030-compute-foreach.md)、[ADR-035](../../adr/ADR-035-game-feel.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

エンジンとスクリプトの間を通る型と関数を定義する。ここにある `.cpp` はない。すべてヘッダである。

- エンジンからスクリプトへ: 関数ポインタの表 `MyeEngineApi` を渡す。
- スクリプトからエンジンへ: スクリプト型の記述子の表 `MyeScriptModule` を返す。
- 境界を越えるのは `extern "C"` の関数ポインタと POD だけである。vtable・STL・例外は越えない ([`EngineAPI.h`](../../../src/Shared/EngineAPI.h) の冒頭)。
- メモリの確保と解放は常にエンジン側で行う。`const char*` は呼び出し中だけ有効である。

C# レーンも同じ表を使う。[`Interop.cs`](../../../src/Scripting/Interop.cs) が表を並び順で写す ([Scripting の解説](../Scripting/README.md))。

## 2. 構成ファイル

| ファイル | 内容 | 解説 |
|---|---|---|
| [`EngineAPI.h`](../../../src/Shared/EngineAPI.h) | `MYE_API_VERSION`、関数表 `MyeEngineApi`、引数に使う POD | [EngineAPI.md](EngineAPI.md) |
| [`MathPod.h`](../../../src/Shared/MathPod.h) | `MyeVec2/3/4`、`MyeQuat`、`MyeColor`、`MyeEntityId` | [EngineAPI.md](EngineAPI.md) |
| [`ScriptTypes.h`](../../../src/Shared/ScriptTypes.h) | スクリプトと BT タスクの記述子 | [ScriptAPI.md](ScriptAPI.md) |
| [`ScriptAPI.h`](../../../src/Shared/ScriptAPI.h) | `REGISTER_SCRIPT` などのマクロと糖衣関数 (DLL 内だけで使う) | [ScriptAPI.md](ScriptAPI.md) |
| [`ScriptCompute.h`](../../../src/Shared/ScriptCompute.h) | `Compute::ForEach` と `Buffer<T>` の糖衣 | [ScriptAPI.md](ScriptAPI.md) |
| [`FeelMath.h`](../../../src/Shared/FeelMath.h) | 決定的なイージング・カーブ・ばねと `MyeFeelDesc` | [FeelMath.md](FeelMath.md) |
| [`KernelCompat.h`](../../../src/Shared/KernelCompat.h) | `.kernel.hlsl` を C++ としてコンパイルするための互換層 | [KernelCompat.md](KernelCompat.md) |
| [`KernelRangeFn.h`](../../../src/Shared/KernelRangeFn.h) | カーネル本体を範囲実行の関数へ変換するテンプレート | [KernelCompat.md](KernelCompat.md) |

`ScriptAPI.h` は `ScriptTypes.h` を読み、末尾で `ScriptCompute.h` を読む。`ScriptTypes.h` は `EngineAPI.h` を読む。

## 3. 全体図

```mermaid
flowchart LR
    Engine["エンジン<br>EngineApiTable.cpp"] -->|"関数表を埋める"| Api["MyeEngineApi"]
    Api --> Host["ScriptHost<br>(C++ レーン)"]
    Api --> Managed["ManagedHost<br>(C# レーン)"]
    Host -->|"GameLogic_GetModule(api)"| Dll["GameLogic.dll"]
    Dll -->|"MyeScriptModule"| Host
    Managed -->|"BootstrapArgs.api"| Cs["MyeScripting.dll<br>Interop.cs"]
    Dll -.->|"ctx.api 経由で呼ぶ"| Api
    Cs -.->|"並び順の写しで呼ぶ"| Api
```

## 4. 主要な型

境界を通る型の中心は 3 つである。表の中身は [EngineAPI.md](EngineAPI.md) と [ScriptAPI.md](ScriptAPI.md) に書く。

| 型 | 向き | 主なメンバ |
|---|---|---|
| `MyeEngineApi` | エンジン → スクリプト | `version` (`uint32_t`)、`engine` (`void*`、各関数の第 1 引数へ渡す不透明ポインタ)、関数ポインタ 212 個 |
| `MyeUpdateContext` | エンジン → スクリプト (呼び出しごと) | `dt` (固定 dt)、`tickIndex` (Tick 番号)、`self` (持ち主の `MyeEntityId`)、`api` |
| `MyeScriptModule` | スクリプト → エンジン | `apiVersion`、`scripts`/`scriptCount`、`btTasks`/`btTaskCount`、`kernels`/`kernelCount` |

## 5. 主要な関数

| 関数 | 場所 | 内容 |
|---|---|---|
| `GameLogic_GetModule` | [`GameLogicMain.cpp`](../../../src/GameLogic/GameLogicMain.cpp) | DLL のエクスポート。静的な `MyeScriptModule` に登録表を詰めて返す。引数の `api` は保持しない |
| `GameLogic_ApiVersion` | 同上 | ビルド時の `MYE_API_VERSION` を返すエクスポート |
| `ScriptHost::LoadModule` | [`ScriptHost.cpp`](../../../src/Engine/Engine/Script/ScriptHost.cpp) | DLL を読み、版と型を検査して登録する |
| `BuildEngineApi` | [`EngineApiTable.cpp`](../../../src/Engine/Engine/Script/EngineApiTable.cpp) | 表を 0 で初期化し、`version`・`engine` と全スロットを代入する。C++ と C# の両ホストが使う |

ホスト側の詳細は [Engine/Script の解説](../Engine/Engine/Script/README.md) にある。

## 6. 処理の流れ

### 6.1 DLL の読み込み

```mermaid
sequenceDiagram
    participant H as "ScriptHost"
    participant D as "GameLogic.dll"
    participant W as "World"
    H->>D: LoadLibraryW
    H->>D: GameLogic_GetModule(api)
    D-->>H: MyeScriptModule
    H->>H: apiVersion を比べる
    H->>H: 型を名前順に並べる
    H->>H: フィールド型を全件検査する
    H->>W: 型を登録 / 更新 / 移行する
```

1. `GameLogic_GetModule` が無ければ DLL を解放して失敗する。
2. `apiVersion` が `MYE_API_VERSION` と違えば拒否する。古い DLL は別の並びの表を呼ぶため、受け入れると未定義動作になる。
3. スクリプトを名前順に並べる。DLL 内の静的初期化順は Debug と Release で違い得る。実行順と型 ID を構成に依存させないための処置である。
4. 対応していないフィールド型が 1 つでもあれば、何も登録せずに DLL ごと拒否する。途中で止めると新旧の型が混ざる。
5. `layoutHash` か状態サイズが変わった型は `World::ReplaceComponentStorage` で状態を移行する。変わらない型は記述子だけ差し替える。
6. 新しい DLL に無い型は、関数ポインタと `construct` を null にする。状態は残る。
7. BT タスク表とカーネル・宣言の表は丸ごと入れ替える。

### 6.2 版 (`MYE_API_VERSION`)

現在の値は `38u`。版は表の形と、境界を通る構造体のレイアウトを表す。版が合わない相手は、次の場所で拒否する。

| 検査する場所 | 不一致のときの動き |
|---|---|
| `ScriptHost::LoadModule` | DLL を読み込まない |
| `Bootstrap.Initialize` ([`Bootstrap.cs`](../../../src/Scripting/Bootstrap.cs)) | 戻り値 3。C# レーンを無効にする |
| `check_rules.ps1` 規則 11 | 静的検査で失敗 |

版の値は、ほかにネット対戦の接続確認 (`NetReject::ApiVersion`) と来歴の記録 (`Provenance.cpp`) でも使う。プロジェクト固有の `<project>\cache\GameLogic.dll` は、版を上げたら再ビルドする。

版ごとの追加内容は `EngineAPI.h` の `#define MYE_API_VERSION` の直前のコメントにある。[EngineAPI.md](EngineAPI.md) に要約した。

### 6.3 スロットを足す手順

1. `MyeEngineApi` の**末尾**に関数ポインタを追加する。既存スロットの順序とシグネチャは変えない。
2. `MYE_API_VERSION` を 1 上げ、版の履歴コメントに 1 行足す。
3. [`tools/check_rules.ps1`](../../../tools/check_rules.ps1) の `$apiVersionSlots` に `<版>=<スロット数>` を足す。
4. [`Interop.cs`](../../../src/Scripting/Interop.cs) の同じ位置に `delegate* unmanaged<...>` を足し、`kExpectedApiVersion` を更新する。
5. `EngineApiTable.cpp` の `BuildEngineApi` 側で `out.<Name> =` を代入する。ハッシュ対象の sim 状態を書くスロットは、`IsManagedLane` などで C# レーンの呼び出しを拒否する。
6. 必要なら糖衣を足す。C++ は `ScriptAPI.h`、C# は `Interop.cs` の `Engine` クラスと `MyeScript.cs`。
7. [`PartSelfTest.cpp`](../../../src/Editor/SelfTest/PartSelfTest.cpp) の `38u` の検査 2 か所を更新し、回帰テストを足す。
8. `GameLogic.dll` (プロジェクトの `cache` 側を含む) と `MyeScripting.dll` ([`tools/build_managed.bat`](../../../tools/build_managed.bat)) を再ビルドする。
9. `tools\check_rules.ps1` を実行する。

境界の構造体のレイアウトを変えたときも版を上げる。たとえば `MyeScriptField` にメンバを足したまま版を上げないと、版が一致した別レイアウトの DLL が受理され、フィールド表がずれる (`ScriptTypes.h` のコメント)。

### 6.4 規則 11 が調べる範囲

| 項目 | 内容 |
|---|---|
| 11-a | `EngineAPI.h` と `Interop.cs` のスロットの順序・個数・名前が一致する |
| 11-b | 引数の個数が一致する |
| 11-c | 版とスロット数の対応表と一致する |
| 11-d | 全スロットが `EngineApiTable.cpp` で代入されている |
| 11-e | `kExpectedApiVersion` が `MYE_API_VERSION` と一致する |

規則 11 は**引数の型と戻り値の型は比べない**。`ManagedVTable` と POD のレイアウトも対象外である。型を変えた場合は手で確認する。

## 7. アルゴリズム解説

このフォルダのアルゴリズムは各ページに書く。

- 状態レイアウトのハッシュ: [ScriptAPI.md](ScriptAPI.md)
- 決定的な三角関数・指数・カーブ・ばね: [FeelMath.md](FeelMath.md)
- HLSL カーネルの CPU 実行: [KernelCompat.md](KernelCompat.md)

## 8. 前提と落とし穴

- **POD のみ**。境界を通る構造体は C ABI と trivially copyable に限る。
- **STL の扱い**。[`MathPod.h`](../../../src/Shared/MathPod.h) のコメントは「このディレクトリのヘッダに STL / DirectXMath / エンジンヘッダを含めてはならない」と書く。実装では `ScriptAPI.h`・`KernelRangeFn.h` が `<vector>` や `<tuple>` などを読み、`KernelCompat.h` も標準ヘッダを読む。これらは DLL の内側だけで使う。STL の型は境界を越えないが、コメントの文面とは一致していない。
- **静的変数**。DLL の静的変数はリロードで消える。スクリプトの状態はエンジン側の ECS に置く (§8.4、`ScriptTypes.h` の冒頭)。
- **DirectXMath とのレイアウト**。`EngineApiTable.cpp` が `static_assert` で `MyeEntityId` と `EntityID` のレイアウト、`sizeof(MyeVec3) == 12`、`MyeNavPath` (4112 バイト)、`MyePercept` (64 バイト) を固定する。
- **コメントの版表記**。表の中のブロックコメントや `ScriptTypes.h` の `onMessage` のコメントには、統合時に番号を振り直す前の版 (v30・v31 など) が残る。正しい版は版の履歴コメントで確認する。

## 9. テスト

| テスト | 固定している性質 |
|---|---|
| [`check_rules.ps1`](../../../tools/check_rules.ps1) 規則 11 | C++ と C# の表の一致 (静的) |
| [`PartSelfTest.cpp`](../../../src/Editor/SelfTest/PartSelfTest.cpp) | `MYE_API_VERSION == 38u`、`MyePartTag` とエンジンの `Parts::TagOf` の一致 |
| [`SchemaSelfTest.cpp`](../../../src/Engine/Engine/Schema/SchemaSelfTest.cpp) | `MyeNameHash` とエンジンの `HashStr` の一致 |
| [`FeelMathSelfTest.cpp`](../../../src/Engine/Engine/Feel/FeelMathSelfTest.cpp) | `FeelMath.h` の誤差と性質 |
| [`ComputeAbiSelfTest.cpp`](../../../src/Engine/Renderer/Compute/ComputeAbiSelfTest.cpp) | v21 の Compute スロット |
| [`TwoDAbiSelfTest.cpp`](../../../src/Engine/Engine/Script/TwoDAbiSelfTest.cpp) | v31 の 2D スロット |

## 10. 関連

- [Scripting (C# ホスト)](../Scripting/README.md)
- [Engine/Script (C++ ホスト)](../Engine/Engine/Script/README.md)
