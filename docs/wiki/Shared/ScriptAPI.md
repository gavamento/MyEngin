# ScriptTypes.h / ScriptAPI.h / ScriptCompute.h (C++ スクリプトの書き方)

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ScriptTypes.h`](../../../src/Shared/ScriptTypes.h)、[`ScriptAPI.h`](../../../src/Shared/ScriptAPI.h)、[`ScriptCompute.h`](../../../src/Shared/ScriptCompute.h) |
| 層 | Shared。`GameLogic.dll` の内側で使う |
| 関連する仕様 | [engine_spec.md](../../../engine_spec.md) §5.2、[ADR-003](../../adr/ADR-003-engine-side-script-state.md)、[ADR-030](../../adr/ADR-030-compute-foreach.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

C++ のスクリプトを 1 つの構造体として書き、エンジンへ登録するための道具である。

- 状態は構造体のメンバに書く。実体はエンジン側の ECS に置く ([ADR-003](../../adr/ADR-003-engine-side-script-state.md))。
- 登録したフィールドだけがホットリロードをまたいで残る。
- 糖衣関数は `ctx.api` のスロットを呼ぶだけで、DLL の内側で完結する。

```cpp
struct PlayerController : Script<PlayerController> {
    float moveSpeed = 5.0f;
    int32_t jumpCount = 0;
    void Update(MyeUpdateContext& ctx) { /* ... */ }
};
REGISTER_SCRIPT(PlayerController, FIELDS(moveSpeed, jumpCount));
```

## 2. 全体図

```mermaid
flowchart LR
    Src["スクリプトの .cpp"] -->|"REGISTER_SCRIPT"| Reg["Registry()"]
    Src -->|"REGISTER_BT_TASK"| Bt["BtTaskRegistry()"]
    Gen["Kernels.gen.cpp"] -->|"KernelRegistrar"| Ker["KernelRegistry()"]
    Reg --> Mod["GameLogic_GetModule"]
    Bt --> Mod
    Ker --> Mod
    Mod --> Host["ScriptHost::LoadModule"]
```

## 3. 主要な型

### 3.1 `MyeScriptDesc` (スクリプト型 1 つ)

| メンバ | 型 | 意味 |
|---|---|---|
| `name` | `const char*` | 型名。登録名になる |
| `stateSize`、`stateAlign` | `uint32_t` | 状態のサイズと整列 |
| `layoutHash` | `uint64_t` | (name, type, offset) 列の FNV-1a |
| `fields`、`fieldCount` | `const MyeScriptField*`、`uint32_t` | 登録フィールドの表 |
| `construct` | 関数ポインタ | 既定値を書く (`new (dst) T()`) |
| `start`、`update`、`lateUpdate` | 関数ポインタ | 定義がなければ null |
| `onTriggerEnter` / `Exit`、`onCollisionEnter` / `Stay` / `Exit` | 関数ポインタ | イベント。`normal` は相手 → 自分 |
| `onBreak` | 関数ポインタ | 破壊イベント (v22) |
| `kernelNameCount`、`kernelNames` | 数と名前表 | `ForEach` で呼んでよいカーネル |
| `onMessage` | 関数ポインタ | スクリプト間メッセージの受信 |
| `messageNameCount`、`messageNames` | 数と名前表 | Inspector の候補だけに使う。配達は宣言に依らない |

### 3.2 `MyeScriptField`

| メンバ | 型 | 意味 |
|---|---|---|
| `name` | `const char*` | フィールド名。シリアライズのキー |
| `type` | `int32_t` | `MyeFieldType` |
| `offset` | `uint32_t` | 構造体先頭からの位置 |
| `displayName` | `const char*` | Inspector の表示名。null なら `name` |
| `rangeMin`、`rangeMax` | `float` | スライダ範囲。両方 0 なら指定なし |

`MyeFieldType` は `Reflection.h` の `FieldType` と同じ番号である: 0 FLOAT、1 INT32、2 UINT32、3 UINT64、4 BOOL、5 FLOAT2、6 FLOAT3、7 FLOAT4、8 QUAT、9 COLOR、10 ENTITYREF、11 ASSETREF、12 STRING64、13 FLOAT4X4、14 STRING256。

C++ の型から変換する `MyeTypeOf` が持つのは 0〜10 の型だけである。

### 3.3 BT タスクとモジュール

| 型 | 内容 |
|---|---|
| `MyeBtStatus` | RUNNING 0 / SUCCESS 1 / FAILURE 2 |
| `MyeBtTaskContext` | `dt`、`tickIndex`、`self` (木の持ち主)、`api` |
| `MyeBtTaskDesc` | `name`、状態サイズと整列、`layoutHash`、フィールド表、`construct`、`onStart`、`onTick`、`onAbort` |
| `MyeScriptModule` | `apiVersion`、スクリプト表、BT タスク表、カーネル表 |

BT タスクの状態は最大 112 バイトである。超えたタスクは登録されず、そのノードは Failure になる。FIELDS に書かないメンバとパディングは、呼ぶたびに 0 に戻る。状態は BT の表とワールドハッシュに入るためである。`onStart` が null なら、入った Tick に `onTick` を呼ぶ。`layoutHash` が変わった実行中の木は、`OnAbort` を呼ばずに状態を捨てて根からやり直す。

## 4. 主要な関数とマクロ

### 4.1 登録マクロ

| マクロ | 用途 |
|---|---|
| `REGISTER_SCRIPT(T, FIELDS(...))` | スクリプト型を登録する |
| `REGISTER_SCRIPT_NO_FIELDS(T)` | フィールドなし |
| `FIELDS(...)` | フィールドの列挙。最大 32 個。`/Zc:preprocessor` が要る |
| `MYE_F_JP(m, jp)` | 表示名を付ける |
| `MYE_F_RANGE(m, jp, lo, hi)` | 表示名とスライダ範囲を付ける |
| `COMPUTE_KERNELS(T, "A", ...)` | 使うカーネルを宣言する |
| `UI_MESSAGES(T, "A", ...)` | 受け付けるメッセージ名を宣言する |
| `REGISTER_BT_TASK` / `REGISTER_BT_TASK_NO_FIELDS` | BT タスクを登録する |

`MYE_F_JP` と `MYE_F_RANGE` は括弧で包んだ組に展開される。`MYE_SF_IS_PAREN` が括弧の有無で分岐するため、素の名前と混ぜて書ける。

### 4.2 コールバックの署名

定義したものだけが登録される。`mye_script_detail::GetStartFn<T>` などは `requires` 式でメンバの有無を調べ、なければ null を返す。

| メンバ関数 | 引数 (先頭の `MyeUpdateContext&` を除く) |
|---|---|
| `Start`、`Update`、`LateUpdate` | なし |
| `OnTriggerEnter`、`OnTriggerExit` | `MyeEntityId other` |
| `OnCollisionEnter` | `MyeEntityId other, MyeVec3 normal` |
| `OnCollisionStay`、`OnCollisionExit` | `MyeEntityId other` |
| `OnBreak` | `MyeEntityId piece, MyeVec3 point, float impulse` |
| `OnMessage` | `MyeEntityId from, uint64_t nameHash, int32_t value` |

BT タスクは `OnStart` / `OnTick` / `OnAbort` が `MyeBtTaskContext&` を受ける。

### 4.3 糖衣関数の分類

| 分類 | 主な関数・型 |
|---|---|
| ログ・名前 | `MyeLogf` (512 バイトのバッファ、INFO)、`MyeNameHash` |
| エンティティ | `MyeGameObject`、`MyeSelf` |
| 角度 | `MyeSinRad`、`MyeCosRad`、`MyeWrapDeg`、`MyeQuatFromEuler`、`MyeForwardOf` |
| オーディオ | `MyePlaySound`、`MyePlaySoundAt`、`MyePlaySoundHere`、`MyePlayMusic` など |
| 部位 | `MyePartTag`、`MyeFindPart`、`MyeAttachToPart`、`MyeRaycastParts` など |
| フィールドアクセス | `MyeGetComponentField`、`MyeSetComponentField`、`MyeGetField`、`MyeSetField` |
| UI | `MyeMouseInRect`、`MyeButtonClicked`、`MyeUIClicked`、`MyeGetUIRect`、`MyeSetUIRect`、`MyeGetInputText` など |
| 入力 | `MyeActionHeld`、`MyeActionPressed`、`MyeActionReleased`、`MyeAxis`、各 `...For`、`MyeGetMouseWheel`、`MyeMouseDelta` |
| 流れ・保存 | `MyeSetPaused`、`MyeSetTimeScale`、`MyePersist*`、`MyeSaveGame`、`MyeLoadGame`、`MyeGetSceneName` |
| 手触り | `MyePlayFeel`、`MyeHitStop`、`MyeCameraShake`、`MyeActionBuffered` など |
| フィールド | `MyeMakeFieldImpulse`、`MyeFieldPoint` / `Radial` / `Cone`、`MyeTickWindowMark` / `Open` |
| ネット | `MyeNet*`、`MyeOnline*` |
| 2D・Nav・知覚・物理 | `MyeTilemap*`、`MyeNav*`、`MyePerception*`、`MyeAddForceAtPosition` など |
| Compute (v21) | `MyeCreateComputeBuffer`、`MyeDispatchCompute` など |

個々の動作はスロットの注意と同じである ([EngineAPI.md](EngineAPI.md))。`MyeSetPaused` と `MyeSetTimeScale` は、`GetTimeControl` で今の値を読み、片方だけ変えて書き戻す。

`MyeTickWindowMark` は「条件が最後に真だった Tick からの経過」を数える。コヨーテタイムに使う。経過はスクリプトの int32 フィールドに持たせ、`0x3FFFFFFF` で頭打ちにする。

### 4.4 `Compute` 名前空間 (`ScriptCompute.h`)

| 型・関数 | 内容 |
|---|---|
| `BufferKind` | `State` 0 / `Fx` 1 |
| `Execution` | `Auto` 0 / `Cpu` 1 / `Gpu` 2 |
| `Compute::Job` | `handle` だけを持つ。`Ok`、`Status`、`Target`、`Wait` |
| `Compute::Buffer<T>` | `handle_` と `count_` だけを持つ値型。`Write`、`Read`、`Release`、`FromHandle` |
| `Compute::CreateBuffer<T>` | 持ち主を `ctx.self` にして作る。失敗は `Valid() == false` |
| `Compute::ForEach` | 要素数は先頭バッファで決まる。バッファは宣言順に渡す |

`Buffer<T>` の要素は trivially copyable で、サイズは 4 の倍数かつ 2048 バイト以下である (`static_assert`)。

配列を直接渡す `ForEach` は、一時の State バッファを作り、写し、実行し、成功時だけ書き戻して解放する。失敗時は元の配列を変えない。

## 5. 処理の流れ (登録)

1. 静的初期化で `Registrar` が `MyeScriptDesc` を `Registry()` に積む。
2. `COMPUTE_KERNELS` と `UI_MESSAGES` は保留表に入る。`REGISTER_SCRIPT` の前後どちらに書いても、相手が先にあれば結び付ける。
3. `GameLogic_GetModule` が 3 つの表をまとめて返す。
4. `ScriptHost::LoadModule` が名前順に登録する ([README](README.md) の 6.1)。

静的初期化の順序は構成によって違うため、登録順に意味を持たせてはいけない。

## 6. アルゴリズム解説

### 6.1 レイアウトハッシュ

`mye_script_detail::LayoutHash` は FNV-1a 64bit である。定数は開始値 14695981039346656037、乗数 1099511628211 で、エンジンの `Hash.h` と同じ値を書き写している (Shared はエンジンヘッダを読めない)。

各フィールドについて、名前の文字、`type`、`offset` のバイトを順に混ぜる。計算量はフィールド名の総長に比例する。表示名とスライダ範囲は混ぜない。表示を直しただけで状態移行が走り、調整中の値が飛ぶのを避けるためである。

### 6.2 角度の関数

- `MyeSinRad` は、1 回折り返したあとの 9 次テイラー多項式である。有効範囲は |x| ≤ 3π/2、誤差は 1e-9 未満 (ソースのコメント)。
- 標準の `sinf` を使わないのは、sim の値を構成間で一致させるためである。ソースは「命令を 1 つでも変えるとリプレイが壊れる」と注意している。
- `MyeQuatFromEuler` の回転順は roll → pitch → yaw で、`XMQuaternionRotationRollPitchYaw` に合わせてある。

### 6.3 `MyeGameObject::GetWorldPosition`

1. `Hierarchy.parent` を `GetComponentField` で読む。
2. 親がなければローカル位置を返す。
3. 親があれば `WorldMatrix.value` の添字 12〜14 (平行移動) を返す。

`WorldMatrix` は作成時から単位行列なので、「まだ計算していない」と「原点にある」を行列だけでは区別できない。親がない場合はローカル位置を返すことで、この問題を避けている。親があるエンティティは、最初の Tick の `Start` では原点になる。

## 7. 前提と落とし穴

- 状態は trivially copyable で、整列は 16 以下 (`static_assert`)。ポインタや `std::vector` はメンバにできない。
- `MyeScriptField` のレイアウトを変えるときは `MYE_API_VERSION` を上げる。
- global / static 変数はリロードで消える。
- Fx の `Compute` 結果 (ハンドル、状態、実行先、読み取り値) をフィールドに保存したり、sim の分岐に使ったりしない。CPU と GPU のどちらで動くかで値が変わり得る。
- `ForEach` は、宣言していないカーネルやコールバックの外からの呼び出しを実行しない。

## 8. テスト

| テスト | 固定している性質 |
|---|---|
| [`SchemaSelfTest.cpp`](../../../src/Engine/Engine/Schema/SchemaSelfTest.cpp) | `MyeNameHash` とエンジンの `HashStr` の一致、`MyeQuatFromEuler` と `XMQuaternionRotationRollPitchYaw` の一致 |
| [`PartSelfTest.cpp`](../../../src/Editor/SelfTest/PartSelfTest.cpp) | `MyePartTag` と `Parts::TagOf` の一致 |
| [`ComputeScriptSelfTest.cpp`](../../../src/Engine/Engine/Compute/ComputeScriptSelfTest.cpp) | スクリプトからの `Compute` の利用 |
| [`BehaviorTreeSelfTest.cpp`](../../../src/Engine/Engine/AI/BehaviorTreeSelfTest.cpp) | BT タスクのモジュール読み込み |

## 9. 関連

- [README](README.md) / [EngineAPI.md](EngineAPI.md) / [KernelCompat.md](KernelCompat.md)
- [Engine/Script の解説](../Engine/Engine/Script/README.md)
