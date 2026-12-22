# ScriptRuntime.cs (コンパイル・インスタンス・BT タスク)

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ScriptRuntime.cs`](../../../src/Scripting/ScriptRuntime.cs) (ホスト側: [`ManagedHost.cpp`](../../../src/Engine/Engine/Script/ManagedHost.cpp)) |
| 層 | C# (`MyeScripting`) |
| 関連する仕様 | [engine_spec.md](../../../engine_spec.md) §5.2、BT の節 |
| 確認したコミット | `2863e97` |

## 1. 役割

- `*.cs` をメモリ上でコンパイルし、回収可能な `AssemblyLoadContext` に読み込む。
- `MyeScript` 派生型のインスタンスを handle で管理し、コールバックを呼ぶ。
- public フィールドを Inspector とシーン保存に公開し、リロードをまたいで引き継ぐ。
- ビヘイビアツリーの C# タスクを進める。

## 2. 主要な型

### `ScriptRuntime` のフィールド

| 名前 | 型 | 意味 |
|---|---|---|
| `_alc` | `AssemblyLoadContext` | 現在のユーザーアセンブリ |
| `_types` | `List<Type>` | `MyeScript` 派生型。`FullName` の序数順 |
| `_instances` | `Dictionary<int, MyeScript>` | handle → インスタンス |
| `_fieldCache` | `Dictionary<Type, FieldInfo[]>` | 公開フィールドの一覧 |
| `_persist` | `Dictionary<(string, uint, uint), string>` | (型名, index, generation) → フィールド JSON |
| `_btTaskTypes` | `Dictionary<string, Type>` | `[BtTask]` クラス |
| `_btTasks` | `Dictionary<(uint, uint, int), MyeBtTask>` | (持ち主の index, generation, ノード番号) → タスク |
| `_btFieldWarned` | `HashSet<(string, string)>` | 警告は (クラス, フィールド) ごとに 1 回 |
| `_btCatalog` | `string` | `BtTaskCatalog` の結果のキャッシュ |
| `_nextHandle` | `int` | 次の handle (1 から) |
| `_reloadCounter` | `int` | アセンブリ名の連番 |

### ホスト側の `CsType`

`name` (C# の `FullName`)、`componentId`、`managedIndex` (リロードで変わり得る)、`fields` を持つ。`std::deque` に入れるのは、`name.c_str()` のアドレスを安定させるためである。`liveHandles_` は、作成してまだ破棄していない handle の集合である。

## 3. コンパイルとホットリロード

```mermaid
flowchart TD
    A["CompileScripts"] --> B["WriteCSharpKernels"]
    B --> C["SnapshotForReload"]
    C --> D["*.cs を収集して Emit"]
    D -->|"失敗"| E["エラーを出し、前の版を残す (-1)"]
    D -->|"成功"| F["新しい ALC に読み込む"]
    F --> G["型を集めて並べる<br>カーネルを登録"]
    G --> H["古い ALC を Unload"]
    H --> I["RegisterTypes<br>ResetHandles"]
```

### 呼び出し元

| 呼び出し元 | 契機 |
|---|---|
| `EngineLoop.cpp` | 起動時 |
| `ReloadHub.cpp` | `.kernel.hlsl` の変更時 |
| `EditorApp.cpp` | Git 操作後のフック (`hooks.compileCs`) |
| `AssetOps.cpp` の `CompileCSharpScripts` | Asset Browser のボタン、スクリプトの取り付け時 |
| `BuildSettingsWindow.cpp` | パッケージ作成の C# ビルド段 |

`CompileScripts` の呼び出し元は上の表だけである。`ReloadHub` の対象表に `.cs` はなく、`.cs` を保存しただけでは自動コンパイルされない。

### `Compile` の手順

1. `SnapshotForReload`: 生きている全インスタンスのフィールドを JSON にして `_persist` に入れる。
2. `scriptsDir` 以下の `*.cs` を再帰的に集め、パスの序数順に並べる。
3. 参照は `TRUSTED_PLATFORM_ASSEMBLIES` と `MyeScripting.dll`。
4. 出力は DLL、最適化は Release、unsafe 許可。名前は `MyeGameScripts_<連番>`。
5. 失敗したら、エラーを最大 25 件ログに出して -1 を返す。前の型は残る。
6. 新しい ALC に `LoadFromStream` で読み込む。
7. `MyeScript` 派生と `[BtTask]` 付き `MyeBtTask` 派生 (abstract 以外) を集める。`[BtTask]` がない派生は警告して無視する。
8. `_types` を `FullName` 順に並べ、`ComputeRegistration.Register` を呼ぶ。
9. 古い ALC を `Unload` する。

`Resolving` ハンドラは、`MyeScripting` に実行中のアセンブリを返す。`hostfxr` はこの DLL を Default ではないコンテキストに読み込むためである。別の実体を読み込むと、`MyeScript` が別の型になり、`IsAssignableFrom` が成り立たない。

型の並びを固定する理由は、ソースのコメントでは `FullName` 昇順とだけ示される。`managedIndex` はこの並びの番号である。

### ホスト側の後処理

| 関数 | 内容 |
|---|---|
| `RegisterTypes` | 型名 (最大 255 バイト) とフィールド名 (最大 127 バイト) を取り、未登録の型を `ComponentRegistry` に登録する。コンポーネントは `int32` 1 個。未対応の型のフィールドがあれば、型ごと無効にする |
| `ResetHandles` | 全 C# コンポーネントの handle を 0 にし、`started_` と `liveHandles_` を消す |
| `reloadGeneration_` | 1 増やす。BT タスク一覧の取り直しに使う |

型ごと無効にするのは、フィールドの添字が managed 側の並びそのままだからである。1 本だけ飛ばすと、隣のフィールドを読む。

## 4. インスタンスの実行

```mermaid
sequenceDiagram
    participant H as "ManagedHost"
    participant R as "ScriptRuntime"
    participant S as "MyeScript"
    H->>H: ReleaseOrphanInstances
    H->>R: CreateInstance (handle が無いとき)
    R->>S: new して SelfId と退避値を適用
    H->>R: Invoke(handle, 0) 初回のみ
    R->>S: Start
    H->>R: Invoke(handle, 1)
    R->>S: Update(dt)
```

- `RunPhase` は登録順の型、次にアーキタイプの行の順に回る。非アクティブなエンティティは飛ばす。
- handle が 0 か `liveHandles_` にない場合は作り直す。スナップショット復元でカラムに古い値が戻る場合があるためである。
- `Start` は (エンティティ, 型) の組ごとに 1 回。`started_` が覚える。
- コンポーネント除去やエンティティ破棄は通知されない。フェーズ 3 の頭に、参照されない handle を `DestroyInstance` する。
- `Invoke` は `inst.Tick` を書いてから呼ぶ。C# にある決定的な時間カウンタは、この Tick 番号だけである。
- コールバックの例外は捕えてログに出す。`ComputeCaller.Scope` は呼び出し中のスクリプトを記録する。
- 計測は `prof::ItemScope` の区分 `script.cs` に出る。

## 5. フィールドと保存

公開対象は public のインスタンスフィールドで、名前の序数順である。対応する型と `MyeFieldType` の番号は次のとおりである。

| C# の型 | 番号 |
|---|---|
| `float`、`int`、`uint` | 0、1、2 |
| `ulong`、`long` | 3 |
| `bool` | 4 |
| `MyeVec2/3/4`、`MyeQuat`、`MyeColor` | 5〜9 |

`EntityRef` や文字列は対象外である。

- Inspector は `GetFieldValue` / `SetFieldValue` で、バイト列として読み書きする。編集モードでは `EnsureInstance` がインスタンスを作る。
- シーン保存は `SerializeComponent` → `Serialize` が JSON を返す。ホストは 4096 バイトのバッファを使い、足りなければ必要な長さで取り直す。
- `ApplyJson` は、型が合わない値を無視する。

## 6. BT の C# タスク

`RunBtTask` の `phase` は 0 = enter、1 = tick、2 = abort。戻り値は `MyeBtStatus` で、クラスがなければ -1 である。

| 条件 | 動き |
|---|---|
| enter、またはインスタンスがない tick | 新しいインスタンスを作り、`fields` を適用して `OnStart` |
| tick | `OnTick` |
| abort | `OnAbort` を呼んで捨てる |
| Success / Failure / 例外 | インスタンスを捨てる。例外は Failure |

- enter のたびに `DropDeadBtTasks` が、持ち主が破棄されたタスクを消す。
- フィールドは public かつ readonly でない `bool`、`int`、`float`、`string`、`MyeVec3`。整数には `3.0` のような整数値の小数も受ける。
- `BtTaskCatalog` は `[{"class":…, "fields":[{"name","type","default"}]}]` の JSON を返す。既定値は実際に 1 個作って読む。NaN と無限大は 0 にする。
- ホストは長さだけを先に聞き、次に本体を取る。`reloadGeneration_` が同じ間はキャッシュする。

## 7. 前提と落とし穴

- BT タスクの状態は World の外にある。巻き戻しでは戻らない。
- `_persist` は、次にその型・index・generation でインスタンスを作るときに使って消す。コンパイルに失敗した回の退避も残り、`ResetInstances` は `_persist` を消さない。
- シーン遷移の `OnSceneReloaded` は `ResetInstances` を呼ぶ。インスタンスと BT タスクを捨てる。
- ALC は、古い型を参照するオブジェクトが残ると回収されない。`Compile` はキャッシュを先に消す。静的イベントなどに型を残すユーザーコードは回収を妨げる。
- 入口は `[UnmanagedCallersOnly]` である。`Compile`、`BtTask`、`BtTaskCatalog` は外側でも例外を捕える。`Invoke` 系と `CreateInstance` は内側の `try` で捕える。`GetFieldValue`、`SetFieldValue`、`Serialize`、`Deserialize`、`GetFieldInfo` には、外側の `try` がない。
- `CompileScripts` は `ReloadHub` から同期で呼ばれるため、`.kernel.hlsl` の保存時は Roslyn が数秒フレームを止める (engine_spec の既知の制約)。

## 8. テスト

[README](README.md) の 8 章を参照する。`ScriptRuntime` だけを対象にした C# の単体テストは `src/Scripting/` にはない。

## 9. 関連

- [README](README.md) / [MyeScript.md](MyeScript.md) / [Interop.md](Interop.md)
