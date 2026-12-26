# Interop.cs / Bootstrap.cs (表の写しと起動)

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Interop.cs`](../../../src/Scripting/Interop.cs)、[`Bootstrap.cs`](../../../src/Scripting/Bootstrap.cs) |
| 層 | C# (`MyeScripting`、`unsafe`) |
| 関連する仕様 | [engine_spec.md](../../../engine_spec.md) の静的検査の節 (規則 11) |
| 確認したコミット | `2863e97` |

## 1. 役割

- C ABI の POD と関数表を C# の型として書き写す。
- エンジンが C# を呼ぶための `ManagedVTable` を埋める。
- `Engine` 静的クラスで、関数ポインタを C# らしい関数に包む。

## 2. 全体図

```mermaid
flowchart LR
    H["EngineAPI.h"] -.->|"並び順で写す"| M["MyeEngineApi (C#)"]
    B["Bootstrap.Initialize"] -->|"保存"| E["Engine._api"]
    B -->|"書き込む"| V["ManagedVTable"]
    W["Engine のラッパ"] --> E
    E --> M
```

## 3. 主要な型

`Interop.cs` は、前から順に次を宣言する。

| 部分 | 内容 |
|---|---|
| POD | `MyeEntityId`、ベクトル類、`MyeRaycastHit`、`MyeNavPath` (固定配列)、`MyeBbValue`、`MyeKernelDesc` など |
| `MyeEngineApi` | 表の写し。`kExpectedApiVersion = 38u`。各スロットは `delegate* unmanaged<void*, ..., 戻り値>` |
| `ManagedVTable` | エンジン → C# の 19 個 |
| `BootstrapArgs` | `Api`、`OutVtable`、`ManagedApiVersion` |
| `Engine` | ラッパ関数群 |

POD は `[StructLayout(LayoutKind.Sequential)]` で、C++ 側と同じ並びにする。コメントに大きさがある型 (`MyeBtEvent` 48 バイト、`MyeAnimatorState` 40 バイト、`MyeKernelDesc` 40 バイトなど) は、フィールドを変えるときに両側を直す。

### `ManagedVTable` の順

C++ の `MyeManagedVTable` ([`ManagedHost.h`](../../../src/Engine/Engine/Script/ManagedHost.h)) と同じ順である。

`Compile`、`GetTypeCount`、`GetTypeName`、`GetFieldCount`、`GetFieldInfo`、`CreateInstance`、`DestroyInstance`、`Invoke`、`InvokeTrigger`、`GetFieldValue`、`SetFieldValue`、`Serialize`、`Deserialize`、`ResetInstances`、`InvokeCollision` (M28c)、`InvokeBreak` (v22)、`BtTask`、`BtTaskCatalog` (v27)、`InvokeMessage` (v33)。

**この表は規則 11 の検査対象外**である。末尾に足し、両側を同じ順にする。`ManagedHost` は `InvokeCollision` 以降の一部を null 検査してから呼ぶ。古い `MyeScripting.dll` はそのスロットを埋めないためである。

## 4. 主要な関数

### `Bootstrap.Initialize(IntPtr arg, int argLength)`

| 戻り値 | 意味 |
|---|---|
| 0 `kResultOk` | 成功 |
| 1 `kResultBadArgs` | 引数か `Api` が null |
| 2 `kResultNoVtable` | `OutVtable` が null |
| 3 `kResultApiVersionMismatch` | 版が違う |

1. 引数を検査する。
2. `argLength` が構造体以上なら `ManagedApiVersion` を書き戻す。古いエンジンが知らない欄には書かない。
3. 版を照合する。違えば `Engine.Init` より**前**に戻る。ずれた表では、ログのスロットを呼ぶこと自体が別の関数呼び出しになるためである。
4. `Engine.Init` で表のポインタを保存する。
5. vtable を埋め、ランタイムの版をログに出す。

### `Engine` のラッパの共通の形

```csharp
public static bool AddForce(MyeEntityId id, MyeVec3 force)
    => _api != null && _api->AddForce(_api->Engine, id, force) != 0;
```

- `_api` が null なら、`false`・0・`default` を返す。
- 文字列は `Utf8` で NUL 終端の `byte[]` を作り、`fixed` で渡す。呼び出しごとに確保が起きる。
- `out` の値は呼び出し前に既定値を入れる (例: `GetLocalRotation` は単位クォータニオン、`GetLocalScale` は (1,1,1))。

### 注意のあるラッパ

| 関数 | 内容 |
|---|---|
| `NameHash` / `PartTag` | FNV-1a 64bit。定数はエンジンの `HashStr` と同じ |
| `GetWorldPosition` | ABI を足さず、`Hierarchy.parent` と `WorldMatrix.value` を汎用アクセスで読む。C++ の `MyeGameObject::GetWorldPosition` と同じ規則 |
| `TryGetField<T>` | 返ったバイト数が `sizeof(T)` と違えば false |
| `TryGetFieldString` | 256 バイトのバッファで String64 / 256 を受ける |
| `ComputeForEach` | `callerScript` が null なら null を渡す。エンジンが失敗にする |

## 5. 処理の流れ

起動の順は [README](README.md) の 5 章にある。

## 6. アルゴリズム解説

### 位置ベースのミラー

P/Invoke の名前解決は使わない。構造体のフィールド順で、表の何番目の関数かが決まる。名前が同じでも順序が違えば、別の関数を呼ぶ。クラッシュしない場合もあり、結果が静かに壊れる。

防御は 2 段である。

| 段 | 方法 | 捕えられるもの |
|---|---|---|
| 静的 | `check_rules.ps1` 規則 11 | ソースのずれ (順序・個数・名前・引数の数・版) |
| 実行時 | `Bootstrap.Initialize` の版照合 | 古いバイナリ |

型の違いはどちらも捕えない。

## 7. 前提と落とし穴

- スロットは末尾に追加する。使わないスロットも宣言する (位置のため)。`GetSceneName`、`IsDevelopmentRun`、ウィンドウモード、Net のレーン系などは、ラッパがない。
- `engine` ポインタが指す `ScriptApiContext` は、エンジンが毎 Tick 更新する。C# 側は値をキャッシュしない。
- `Engine` は `internal` である。ユーザーコードは [`MyeScript`](MyeScript.md) の糖衣を使う。

## 8. テスト

[README](README.md) の 8 章を参照する。

## 9. 関連

- [Shared/EngineAPI.md](../Shared/EngineAPI.md): スロットの意味
- [Engine/Script の解説](../Engine/Engine/Script/README.md)
