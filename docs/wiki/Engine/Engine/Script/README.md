# Script — C++ / C# スクリプトのホストと API 表

| 項目 | 内容 |
|---|---|
| 対象フォルダ | [`src/Engine/Engine/Script/`](../../../../../src/Engine/Engine/Script/) |
| 層 | Engine |
| 行数 | 約 4,500 行 |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §5.2、§5.3、§8.4、[ADR-002](../../../../adr/ADR-002-dll-only-hot-reload.md)、[ADR-003](../../../../adr/ADR-003-engine-side-script-state.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

ゲームのスクリプトを Tick の中で走らせる。

- `ScriptHost`: C++ の `GameLogic.dll` のホスト。スクリプト型ごとに動的 ECS コンポーネントを登録し、状態をアーキタイプのカラムに置く（ADR-003）。Inspector、シリアライズ、ハッシュに自動で載る。
- `ManagedHost`: C# スクリプトのホスト（CoreCLR + Roslyn）。決定論の外のレーンで、記録・検証・ネット・再シム中は走らない。
- `EngineApiTable`: 両ホストが共有する C ABI の関数表 `MyeEngineApi` を組む。スクリプトが Tick 中に積む出力レーンの型もここにある。
- `ScriptKeys.h`: 両ホスト共通のキー。

## 2. 構成ファイル

| ファイル | 内容 |
|---|---|
| [`ScriptHost.h`](../../../../../src/Engine/Engine/Script/ScriptHost.h) / [`ScriptHost.cpp`](../../../../../src/Engine/Engine/Script/ScriptHost.cpp) | `ScriptHost`、`FieldDescFromScriptField` |
| [`ManagedHost.h`](../../../../../src/Engine/Engine/Script/ManagedHost.h) / [`ManagedHost.cpp`](../../../../../src/Engine/Engine/Script/ManagedHost.cpp) | `ManagedHost`、`MyeManagedVTable`、hostfxr による起動 |
| [`EngineApiTable.h`](../../../../../src/Engine/Engine/Script/EngineApiTable.h) / [`EngineApiTable.cpp`](../../../../../src/Engine/Engine/Script/EngineApiTable.cpp) | `ScriptApiContext`、`BuildEngineApi`、出力レーンの型 |
| [`ScriptKeys.h`](../../../../../src/Engine/Engine/Script/ScriptKeys.h) | `ToShared`、`ScriptStartedKey`、`MakeScriptStartedKey` |
| [`TwoDAbiSelfTest.h`](../../../../../src/Engine/Engine/Script/TwoDAbiSelfTest.h) / [`TwoDAbiSelfTest.cpp`](../../../../../src/Engine/Engine/Script/TwoDAbiSelfTest.cpp) | ABI v31 の 2D スロットの検査 |

## 3. 全体図

```mermaid
flowchart LR
    DLL["GameLogic.dll<br>GameLogic_GetModule"] --> SH["ScriptHost"]
    CS["assets\\scripts\\*.cs"] --> MH["ManagedHost<br>MyeScripting.dll"]
    CTX["ScriptApiContext<br>出力レーンのポインタ"] --> API["BuildEngineApi<br>MyeEngineApi"]
    API --> SH
    API --> MH
    SH --> W["World<br>スクリプト型のカラム"]
    MH --> H["World<br>int32 handle カラム"]
    SH --> Q["出力レーン<br>audioQueue / effectQueue / messageQueue"]
    MH --> Q
```

## 4. ScriptHost

### 4.1 `LoadModule(dllPath)` — 読み込みと状態移行

`ScriptHost.cpp` で確かめた順序:

1. `LoadLibrary` → `GameLogic_GetModule` を引く。
2. `apiVersion` を `MYE_API_VERSION`（38）と照合する。違えば拒否。
3. モジュールの型を名前順にソートする（登録順を決定的にする）。
4. 未対応のフィールド型が 1 つでもあれば、ロードごと拒否する。
5. 新しい型は `Register`。既存の型は、`layoutHash` かサイズが変わったら `World::ReplaceComponentStorage`（名前と型が一致するフィールドだけ新しいレイアウトへ移す）、同じなら `UpdateDesc` で関数だけ差し替える。
6. 新しい DLL に無い型（orphan）は関数と construct を null にする。状態は残す。
7. BT タスク（`PublishBtTasks`）と Compute カーネル（`PublishCompute`）を差し替える。
8. 旧 DLL を `FreeLibrary`。失敗したときは新しい DLL を `FreeLibrary` して false。

```mermaid
flowchart TB
    A["LoadLibrary"] --> B{"apiVersion == 38"}
    B -->|"違う"| X["拒否"]
    B -->|"同じ"| C["型を名前順にソート"]
    C --> D{"未対応のフィールド型"}
    D -->|"あり"| X
    D -->|"なし"| E{"既存の型か"}
    E -->|"新規"| F["Register"]
    E -->|"既存"| G{"layoutHash とサイズが同じ"}
    G -->|"同じ"| H["UpdateDesc（関数だけ）"]
    G -->|"違う"| I["ReplaceComponentStorage<br>名前と型が一致するフィールドを移行"]
    F --> J["消えた型の関数を null に"]
    H --> J
    I --> J
    J --> K["BT タスクと Compute を差し替え"]
    K --> L["旧 DLL を FreeLibrary"]
```

### 4.2 実行順

`RunPhase` は「スクリプト型の登録順（`types_`）→ アーキタイプ順 → 行順」で回す（spec §5.3 の決定論）。`RunStartAndUpdate` はフェーズ 3 で、未 Start のインスタンスの `Start` → 全 `Update`。`RunLateUpdate` はフェーズ 5。Start 済みの記録 `started_` は `std::set<ScriptStartedKey>` で、走査順が決定的なのでスナップショットにそのまま書ける。

★`ScriptStartedKey` はエンティティ（`index<<32 | generation`）とスクリプト型の `ComponentTypeId` の 2 語。エンティティだけでは、同じエンティティの 2 つ目のスクリプトの `Start()` が呼ばれなくなる（M64b）。両ホストが `MakeScriptStartedKey` の 1 本でキーを作る。

### 4.3 主な関数

| 関数 | 説明 |
|---|---|
| `Init(scene)` / `Shutdown()` | |
| `SetTickContext(input, tick, dt, playerCount)` | Tick の文脈 |
| `DispatchTrigger` / `DispatchCollision` / `DispatchBreak` / `DispatchScriptMessage` | 衝突・破断・メッセージのコールバック |
| `ClearStarted()` | シーン遷移で呼ぶ |
| `IsScriptComponent` / `HasMessageHandler` / `MessageNames` | Inspector 用。`MessageNames` は v38 の `UI_MESSAGES` の宣言名 |
| `SetBehaviorTree` / `SetComputeService` | DLL と相手のどちらが先に用意されてもよい |
| `FieldDescFromScriptField` | `MyeScriptField` → `FieldDesc`。SchemaSelfTest から直接叩くために公開 |

## 5. ManagedHost（C#）

- **起動**: nethost で `hostfxr.dll` を探し、`exeDir\MyeScripting.dll` と `.runtimeconfig.json` で CoreCLR を立て、`Bootstrap.Initialize` を呼ぶ。返ってきた `MyeManagedVTable`（`Compile`、`CreateInstance`、`Invoke`、`Serialize` など）で以後を呼ぶ。API 版が合わなければ `kBootstrapApiVersionMismatch = 3`。失敗してもエンジンは続く（C# が使えないだけ）。
- **型**: `CompileScripts(scriptsDir)` が `*.cs` を Roslyn でコンパイルし、各型を ECS コンポーネントとして登録する。カラムには int32 の handle だけを置き、フラグは `kComponentScriptState | kComponentNoHash`（ハッシュに入らない）。リロードでは handle をリセットし、孤児インスタンスを解放する。
- **シーン遷移**: managed 側の辞書ごと捨て、handle を 0 にして再生成させる。★`ResetInstances` を呼ばないと旧シーンのインスタンスが辞書に残る。
- **レーンの門**: `RunOneTick` の `runManaged`（[Tickのフェーズ.md](../Loop/Tickのフェーズ.md) §6）。C# の状態はスナップショットに入らず巻き戻らないため。
- `ManagedHost` は `BtManagedTaskLane` を継承し、BT の C# タスクを受け持つ。

## 6. EngineApiTable

`BuildEngineApi(out, ctx)` はラムダで `MyeEngineApi` のスロットを埋め、最後に `FillComputeSlots` / `FillTwoDSlots` / `FillFeelSlots` / `FillDisturbanceSlots` を呼ぶ。`ScriptApiContext` は API の `engine` 不透明ポインタが指す文脈で、Transform / Log / Input / Random は両ホストで同じ実装になる。

出力レーンの型（スクリプトが Tick 中に積み、`RunOneTick` が Tick 末で処理する）:

| 型 | 内容 |
|---|---|
| `ScriptAudioEvent` | `op`（PlayOneShot、SetVoicePitch、PlaySource、SetBusVolume、PlayMusic、SetListener など）、予約済みハンドル、キー、位置、op 依存の値 |
| `EffectSpawnRequest` | `prefabKey`、位置、親、`reservedRootFid`（v7 Instantiate。予約は `Scene::NextFileId()` の消費 = 決定論点）、`prefabHash`。sim 状態なので記録・検証でも実行 |
| `ScriptMessage` | from、target、`nameHash`、value。Tick をまたがないので sim 状態ではない。上限 `kScriptMessageQueueMax = 4096`、超えた送信は 0 を返す |
| `PadVibrationState` / `CursorLockState` / `WindowModeState` | 出力のみの状態 |

★再生ハンドルの採番（`ReserveAudioHandle`）は push 側（スクリプト呼び出しの時点）で行う。採番を `AudioSystem` 側に置くと、記録・検証中だけ番号が進まずリプレイで食い違う。

★ABI を変えるときは `src/Shared/` の定義、`src/Scripting/` の `Interop.cs`（位置ベースのミラー）、この表を同時に直す（AGENTS.md §4.1）。C# は全スロットを写すので「片方だけ null」にしない（`ManagedHost.h` のコメント）。

## 7. 前提と落とし穴

- **orphan の型は状態を残す。** DLL から型を消しても、次に戻せば状態が生きている。
- **未対応のフィールド型は DLL ごと拒否。** 一部の型だけ読む中途半端な状態を作らない。
- **C# は決定論の外。** ハッシュに入らない（NoHash）。ゲームの勝敗に関わる状態を C# に置くとリプレイで再現しない。

## 8. テスト

| テスト | 内容 |
|---|---|
| `TwoDAbiSelfTest.cpp` | ABI v31: スロット 10 本、`GetCell` / Bounds、`WorldToCell`、空間クエリ、`DamageCell`、`SetCell` / `FillRect`、tilemap が null の場合、`SpriteByName`（Fast 層 `twodabi`） |
| [Schema](../Schema/README.md) の SchemaSelfTest | `FieldDescFromScriptField`、汎用フィールド ABI |

## 9. 関連

- [HotReload](../HotReload/README.md)、[Loop](../Loop/README.md)、[Schema](../Schema/README.md)
