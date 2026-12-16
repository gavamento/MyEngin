# Engine/AI — ビヘイビアツリー

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/AI/`](../../../../../src/Engine/Engine/AI/) |
| 層 | Engine |
| 関連する仕様 | [ADR-025](../../../../adr/ADR-025-behavior-tree.md)、[ADR-024](../../../../adr/ADR-024-ai-perception.md)、[engine_spec.md](../../../../../engine_spec.md)（フェーズ 3.4a2） |
| 確認したコミット | `2863e97` |

## 1. 役割

ビヘイビアツリー（BT）とブラックボード（BB）の実行基盤。UE の Behavior Tree + Blackboard に相当する。木をアセット（`.bt.json`）として組み、BB の値を共有しながら、エンティティごとに固定 60 Hz の Tick で進める。次を受け持つ。

- 木のアセットの読み書きと検査（`BehaviorTreeLibrary`）、ノードの種類の表
- BB のアセット（`BlackboardLibrary`）と、実行時の値
- 木の実行（`BehaviorTreeSystem`）: ノードの評価、Decorator による Abort の監視、`SubTree` の展開
- 汎用イベントのキューと配送
- C++ タスク（`BtTaskRegistry`）と C# タスク（`BtManagedTaskLane`）の窓口
- 実行状態の保存・復元（SimSnapshot の BT 節）とワールドハッシュへの寄与

受け持たないもの。

| 内容 | 担当 |
|---|---|
| 見る・聞くの判定と記憶 | [`Engine/Perception`](../Perception/README.md)（BT は結果の `percepts` を読む） |
| 経路探索と Agent の移動 | `src/Engine/Engine/Navigation/`（BT は目的地を書き、`status` を読む） |
| BT の編集 UI | `src/Editor/Windows/AI/`（`BehaviorTreeWindow`、`BehaviorTreeEditModel`） |
| `BehaviorTreeComponent`、`PatrolRouteComponent` の定義 | `src/Engine/Core/Ecs/Components.h` |
| ノードの動作が呼ぶ Animator | `src/Engine/Engine/Animation/` |

既存の `AgentBrain`（音響の敵）は変更せず、共存する（ADR-025）。

## 2. 構成ファイル

| ファイル | 役割 | 詳細ページ |
|---|---|---|
| [`BehaviorTreeLibrary.h`](../../../../../src/Engine/Engine/AI/BehaviorTreeLibrary.h) / [`.cpp`](../../../../../src/Engine/Engine/AI/BehaviorTreeLibrary.cpp) | `.bt.json` の読み書き、ノード種類の表（`BtNodeKind`、`BtNodeTypeInfo`）、`BtLinkAsset`、`BtExpandSubTrees`、`BehaviorTreeLibrary` | [アセットと展開.md](アセットと展開.md)、[ノード.md](ノード.md) |
| [`BehaviorTreeSystem.h`](../../../../../src/Engine/Engine/AI/BehaviorTreeSystem.h) / [`.cpp`](../../../../../src/Engine/Engine/AI/BehaviorTreeSystem.cpp) | 実行器。ノードの評価、表 `instances_`、イベントキュー、スナップショット、ハッシュ | [実行器.md](実行器.md)、[ノード.md](ノード.md)、[イベント配送.md](イベント配送.md) |
| [`BlackboardLibrary.h`](../../../../../src/Engine/Engine/AI/BlackboardLibrary.h) / [`.cpp`](../../../../../src/Engine/Engine/AI/BlackboardLibrary.cpp) | `.bb.json` の読み書き、`BbType`、`BbValue`、`BlackboardAsset` | [ブラックボード.md](ブラックボード.md) |
| [`BtTaskRegistry.h`](../../../../../src/Engine/Engine/AI/BtTaskRegistry.h) / [`.cpp`](../../../../../src/Engine/Engine/AI/BtTaskRegistry.cpp) | C++ タスクの登録表と、状態・フィールドの変換 | [タスク.md](タスク.md) |
| [`BtManagedTaskLane.h`](../../../../../src/Engine/Engine/AI/BtManagedTaskLane.h) | C# タスクを動かす別レーンの窓口（抽象クラス）と、フィールドの記述子 | [タスク.md](タスク.md) |
| [`BehaviorTreeSelfTest.h`](../../../../../src/Engine/Engine/AI/BehaviorTreeSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/AI/BehaviorTreeSelfTest.cpp) | 回帰テスト | [テスト.md](テスト.md) |

## 3. 詳細ページ

| ページ | 内容 |
|---|---|
| [ノード.md](ノード.md) | ノードと Decorator の種類の表、実行状態の欄、評価の手順（`Visit`、`RunLevel`、`MonitorNode`、`AbortNode`）、ノードごとの動作 |
| [ブラックボード.md](ブラックボード.md) | `.bb.json`、`BbValue`、初期化、Entity キーの初期値、ABI からの読み書き |
| [イベント配送.md](イベント配送.md) | `SendEvent` と `DeliverPending`、配送順、ブラックボードへの反映 |
| [アセットと展開.md](アセットと展開.md) | `.bt.json` の書式と検査、`BtLinkAsset`、`SubTree` の平らな展開、ライブラリ |
| [実行器.md](実行器.md) | `BehaviorTreeSystem` の表、`Update` と `StepOwnerBody` の手順、スナップショット、ハッシュ |
| [タスク.md](タスク.md) | C++ タスクの登録と実行、C# タスクのレーン |
| [テスト.md](テスト.md) | `BehaviorTreeSelfTest` が固定する性質 |

## 4. 全体図

### 4.1 データの流れ

```mermaid
flowchart LR
    BT[".bt.json"] --> BL["BehaviorTreeLibrary"]
    BB[".bb.json"] --> BBL["BlackboardLibrary"]
    BL -->|"ResolveTree<br>SubTree を展開"| SYS
    BBL --> SYS["BehaviorTreeSystem<br>instances_"]
    COMP["BehaviorTreeComponent<br>tree / enabled"] --> SYS
    PER["AIPerception<br>percepts"] -->|"読む"| SYS
    SYS -->|"目的地を書く"| NAV["NavMeshAgent<br>GridAgent2D"]
    SYS -->|"遷移を始める"| ANI["Animator"]
    SYS -->|"表示用の値を写す"| COMP
    TASK["GameLogic.dll<br>C++ タスク"] <-->|"onStart / onTick / onAbort"| SYS
    SCR["スクリプト<br>ABI"] <-->|"BB / イベント / Restart"| SYS
```

### 4.2 評価の概観

```mermaid
flowchart TD
    U["Update<br>エンティティキー昇順"] --> S["StepOwnerBody<br>木・BB の同期とライフサイクル"]
    S --> E["ApplyEventsToBlackboard<br>配達済みイベントを BB へ"]
    E --> M["MonitorNode<br>Decorator の条件を毎 Tick 評価"]
    M -->|"条件が変わった"| A["AbortNode<br>深い方から止める"]
    M --> V["Visit 根<br>入っているノードだけを再訪"]
    A --> V
    V --> R["status / activeNodeId を<br>BehaviorTreeComponent へ"]
    V -->|"根が終わった"| N["次の Tick に根からやり直す"]
```

### 4.3 型の関係

```mermaid
classDiagram
    class BehaviorTreeAsset {
        hash
        blackboard
        nodes
        rootIndex
        stateSlotCount
    }
    class BtNodeDef {
        id
        kind
        params
        keys
        decorators
        children
    }
    class BtInstance {
        entity
        rootStatus
        blackboard
        nodes
        extra
    }
    class BtNodeState {
        active
        phase
        child
        counter
    }
    class BbValue {
        isSet
        i
        f
        v
        entity
    }
    BehaviorTreeAsset "1" *-- "多" BtNodeDef
    BtInstance "1" *-- "多" BtNodeState
    BtInstance "1" *-- "多" BbValue
    BtInstance ..> BehaviorTreeAsset : "実行する木"
```

アセット（`BehaviorTreeAsset`）は不変で共有され、実行状態（`BtInstance`）はエンティティごとに 1 つ持つ。ノード 1 個の状態は、`BtInstance::nodes` の同じ添字の欄と、`extra` の `extraOffset` 以降に入る。

## 5. Tick の中の位置

`TickRunner.cpp` の 1 Tick 分の中で、BT 関連の処理は次のとおり（`stepSim` が真のとき）。

1. Tick の頭（スクリプト層より前）: `DeliverPending`。前の Tick までに積まれたイベントを配る。
2. フェーズ 3: スクリプト層。ABI で BB の読み書き、イベント送信、`BtRestart` ができる。
3. フェーズ 3.4: 音響。
4. フェーズ 3.4a: 知覚（`PerceptionSystem::Update`）。
5. フェーズ 3.4a2: `BehaviorTreeSystem::Update`。
6. フェーズ 3.4b: ナビメッシュ（`NavSystem::Update`）。BT が書いた目的地をここで受け取る。

BT が目的地を書いた Tick は、ナビメッシュがまだ走っていない。そのため `MoveTo` などは、その Tick の Agent の `status` を読まない（[ノード.md](ノード.md)）。

## 6. 主要な定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kBtMaxNodes` | 1024 | 1 アセットのノード数 |
| `kBtMaxDepth` | 64 | 根からの深さ |
| `kBtMaxStepsPerTick` | 256 | 1 体 1 Tick のノード訪問の手数 |
| `kBtMaxSubTreeDepth` | 8 | `SubTree` の入れ子 |
| `kBtMaxDecoratorsPerNode` | 8 | 1 ノードの Decorator 数 |
| `kBtMaxEventsPerTick` | 256 | イベントの配送待ち |
| `kBbMaxKeys` | 64 | 1 つの BB のキー数 |
| `kBbMaxNameBytes` | 63 | キー名・イベント名のバイト数 |
| `kBtCppTaskMaxStateBytes` | 112 | C++ タスクの状態 |

## 7. 前提と落とし穴

- **決定性**: 処理順はエンティティキー（`index` → `generation`）昇順で、ハッシュコンテナの走査順を使わない。乱数は `World` の RNG だけで、BT がある Tick にだけ引く。時間ではなく件数（手数 256、イベント 256）で上限を決める。
- **BT を使わないシーンのハッシュを動かさない**: `BehaviorTreeComponent` が無く、表も配送待ちも空なら、`Update` は走査だけで戻り、ワールドハッシュは BT を何も畳まない（ADR-025）。
- **実行状態は ECS の外**: `BehaviorTreeComponent` は設定と表示用の値だけを持つ。状態は `BehaviorTreeSystem::instances_` にあり、SimSnapshot の BT 節で運ぶ。`World` を差し替えるときは `ApplySnapshot` が表を作り直す。
- **木を `shared_ptr` で持つ**: 登録が置き換わっても、実行中のエンティティは古い木のまま Abort できる。置き換えの検出は `shared_ptr` の同一性。
- **`activeNodeId` は展開後の id**: `SubTree` を含む木では、アセット上の id と一致しない（[アセットと展開.md](アセットと展開.md)）。
- **C# タスクは決定論の保証外**: 記録・検証・Net・再シムでは C# レーンが止まり、`CsTask` は `Failure` になる（[タスク.md](タスク.md)）。
- **ABI**: BB とイベントの ABI は v27 で追加された（`BtGetBlackboard`、`BtSetBlackboard`、`BtSendEvent`、`BtEventCount`、`BtGetEvent`、`BtRestart`）。ADR-025 は ABI v27 = 158 スロットと書くが、現在の `MYE_API_VERSION` は 38 である。
- **UE との違い**: Service が無い。Abort の監視は毎 Tick のポーリング。根が終わった後は次の Tick に再開。SubTree は同じ BB が必須で平らな展開。詳細は ADR-025 の「UE との違い」。ADR-025 は、UE の規則が記憶に基づき未照合だと述べている。

## 8. テスト

[`BehaviorTreeSelfTest.cpp`](../../../../../src/Engine/Engine/AI/BehaviorTreeSelfTest.cpp) が、アセットの往復と防波堤、Composite、Decorator と Abort、各ノード、イベント、`SubTree`、C++ / C# タスク、スナップショットの往復、BT が無いシーンのハッシュ不変を固定する。節ごとの対応は [テスト.md](テスト.md)。

## 9. 関連

- [ADR-025: ビヘイビアツリー](../../../../adr/ADR-025-behavior-tree.md)
- [ADR-024: AI の知覚](../../../../adr/ADR-024-ai-perception.md)
- [`Engine/Perception`](../Perception/README.md)
- [`Engine/Navigation`](../Navigation/README.md)
- [`Engine/Script`](../Script/README.md)
- [`Engine/Replay`](../Replay/README.md)（SimSnapshot と `WorldHasher`）
