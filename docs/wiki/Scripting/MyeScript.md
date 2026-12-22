# MyeScript.cs (ユーザー向け API)

| 項目 | 内容 |
|---|---|
| 対象ソース | [`MyeScript.cs`](../../../src/Scripting/MyeScript.cs) |
| 層 | C# (`MyeScripting` の公開 API) |
| 関連する仕様 | [engine_spec.md](../../../engine_spec.md) §5.2 |
| 確認したコミット | `2863e97` |

## 1. 役割

ユーザーが `assets/scripts/*.cs` で使う型を定義する。中身は `Engine` クラス ([Interop.md](Interop.md)) への薄い糖衣で、状態はほとんど持たない。

```csharp
public class Spinner : MyeScript
{
    public float speed = 1.0f;   // Inspector に出て、保存される
    public override void Update(float dt) { /* Position などを操作する */ }
}
```

## 2. 全体図

```mermaid
classDiagram
    class MyeScript {
        +MyeEntity Self
        +ulong Tick
        +Start()
        +Update(float dt)
        +LateUpdate()
    }
    class MyeEntity {
        +bool IsAlive
        +MyeVec3 Position
    }
    class MyeTransform {
        +MyeVec3 LocalPosition
    }
    class MyeBtTask {
        +OnStart()
        +OnTick()
        +OnAbort()
    }
    MyeScript --> MyeEntity
    MyeScript --> MyeTransform
    MyeBtTask --> MyeEntity
```

## 3. 主要な型

| 型 | 内容 |
|---|---|
| `PadButtons` | XInput と同じ値のボタンマスク |
| `OnlineMember` | Owner 1 / Local 2 / Speaking 4 / Muted 8 |
| `MyeEntity` | `MyeEntityId` を包む readonly struct。操作の入口 |
| `MyeTransform` | ローカル位置・回転・スケール。`Transform.LocalPosition = v` を書けるようにするため class |
| `MyeReceivedEvent` | BT のイベント 1 件。`Is(name)` で名前を比べる |
| `MyeBtStatus` / `BtTaskAttribute` / `MyeBtTask` | C# の BT タスク |
| `MyeScript` | すべての C# スクリプトの基底 |

`MyeScript` の状態は `SelfId`、`_transform` (遅延生成)、`Tick` だけである。

## 4. ライフサイクル

すべて任意にオーバーライドする。

| 仮想関数 | 呼ばれる時 |
|---|---|
| `Start()` | そのエンティティと型の組で最初の 1 回 (フェーズ 3) |
| `Update(float dt)` | 毎 Tick (フェーズ 3) |
| `LateUpdate()` | 毎 Tick (フェーズ 5) |
| `OnTriggerEnter/Exit(MyeEntity)` | トリガー |
| `OnCollisionEnter(other, normal)`、`OnCollisionStay/Exit(other)` | ソリッド衝突。`normal` は相手 → 自分 |
| `OnBreak(piece, point, impulse)` | 破壊。`impulse` は N |
| `OnMessage(from, nameHash, value)` | C++ の `SendScriptMessage` を受ける。C# からは送れない |

`MyeBtTask` は、ノードに入った Tick に新しいインスタンスで `OnStart` (既定は `OnTick`)、以降は `OnTick`、中断で `OnAbort` が呼ばれる。進め方は [ScriptRuntime.md](ScriptRuntime.md) の 6 章にある。

## 5. 糖衣の分類

| 分類 | 主なメンバ |
|---|---|
| 自分 | `Self`、`Transform`、`Position`、`Rotation`、`Scale`、`WorldPosition`、`Tick` |
| 基本 | `Log`、`NameHash`、`GetKey`、`GetMouseButton`、`Random01`、`RandomRange` |
| 入力 | `ActionHeld/Pressed/Released`、`Axis`、`...For` (レーン指定)、`MouseWheel`、`MouseDelta`、`SetCursorMode`、パッド各種 |
| UI | `UIClicked` など (読み取り)、`UIFocusNav`、`UIHitTest`、`MouseCanvasPos`、`GetInputText`、`UIEditingInput` |
| ゲーム | `PauseGame`、`SetTimeScale`、`PersistSet`、`TryPersistGet`、`SaveGame`、`LoadGame`、`LoadScene` |
| 物理・検索 | `Velocity`、`AddForce`、`Raycast`、`OverlapSphere`、`SphereCast`、`CharacterMove`、`GetContactInfo` |
| 生成・演出 | `Instantiate`、`FindByFileId`、`PlayEffect`、`DebugDrawLine`、音声一式 |
| 部位・タグ・2D | `FindPart`、`AttachToPart`、`RaycastParts`、`HasTag`、`FindEntitiesWithTag`、`Tilemap*` |
| AI | `Nav*`、`PerceptionGet...`、`CanSee`、`ReportNoise`、ブラックボード、`SendEvent`、`PlayAnimation` |
| その他 | `IsSimStepping`、`SetFeelOutputScale`、`FieldSample`、v21 の Compute、`ApplyFractureDamage`、コンポーネント付け外し |

`MyeEntity` にも、他のエンティティを対象にした同じ系統の操作がある (見た目、CC、エフェクト、アニメータの型付き操作、UI 演出、接触、汎用フィールドアクセス、ブラックボード)。

### 配列を返す検索

呼び出し側が配列を渡し、戻り値は切り捨て前の総数である。`FillEntities` がネイティブの `MyeEntityId[]` を `MyeEntity` に包み直す。

## 6. C# に開けていない操作

| 操作 | 理由 |
|---|---|
| `SetUIRect` / `SetUILayout` / `SetUIFocused` | UI の当たり判定が変わり、ハッシュ対象の状態を C# が間接的に書き換える |
| `UISetFocused`、`SetInputText` | ハッシュ対象の状態を書く |
| `PlayFeel` / `StopFeel`、`FieldAddImpulse`、`SendScriptMessage` | エンジンが C# レーンの呼び出しを拒否する |

C# レーンは再シム中とネット対戦中に止まる。ここから当たり判定を書くと、記録時と再生時で違う結果になる。ただし `MyeEntity.SetUIText` などの演出の書き込み (テキスト、色、塗り率、テクスチャ) はできる。これらは描画レーンの値である。

## 7. 前提と落とし穴

- `WorldPosition` は、親があるエンティティでは最初の Tick の `Start` で原点になる。空間検索も同じで、`Start` では当たらない。
- `Instantiate` は Tick 末に生成する。戻り値の fileId を覚え、次の Tick 以降に `FindByFileId` で解決する。
- `AddComponent` / `RemoveComponent` は Tick 末に適用される。`HasComponent` は Tick の頭の状態を返す。
- `Net*` と `Online*` の値は機種依存である。表示にだけ使う。
- `PersistSet` は sim 状態を書けるが、C# からの書き込みはリプレイの被覆外である。
- 乱数は `Random01` / `RandomRange` (エンジン管理) を使う。

## 8. テスト

[README](README.md) の 8 章を参照する。

## 9. 関連

- [README](README.md) / [ScriptRuntime.md](ScriptRuntime.md) / [Compute.md](Compute.md)
- C++ の対応: [Shared/ScriptAPI.md](../Shared/ScriptAPI.md)
