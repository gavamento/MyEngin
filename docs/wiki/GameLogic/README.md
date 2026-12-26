# GameLogic — ホットリロードするスクリプト DLL

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/GameLogic/`](../../../src/GameLogic/) |
| 層 | ユーザー DLL（`GameLogic.dll`） |
| 関連する仕様 | engine_spec.md 8.4（DLL 境界） |
| 確認したコミット | `2863e97` |

## 1. 役割

C++ で書くゲームロジックを入れる DLL である。中身は次の 3 種類の登録表である。

- スクリプト（`REGISTER_SCRIPT`）。エンジン側ではコンポーネント型になる。
- ビヘイビアツリーの C++ タスク（`REGISTER_BT_TASK`）。
- `Compute.ForEach` の CPU 版カーネル（`Generated/Kernels.gen.*`）。

現在入っているのはデモと検証用の probe である。個々の内容は [スクリプト一覧](スクリプト.md) にまとめた。

エンジンとの境界は C ABI だけである。`GameLogicMain.cpp` のコメントは、C++ のクラス、STL、例外を境界越しに渡さないと定めている。スクリプトの状態はエンジンの ECS に置く。グローバル変数や static 変数の永続は保証せず、規約で禁止している。

```mermaid
flowchart LR
    subgraph DLL[GameLogic.dll]
        S["Scripts/*.cpp<br>REGISTER_SCRIPT など"] --> R["登録表<br>Registry / BtTaskRegistry / KernelRegistry"]
        K["Generated/Kernels.gen.cpp"] --> R
        R --> M["GameLogic_GetModule<br>MyeScriptModule"]
    end
    subgraph Engine[エンジン]
        H["ScriptHost"] --> C["ComponentRegistry / World"]
    end
    H -- "GameLogic_GetModule(api)" --> M
    S -- "MyeEngineApi の関数表" --> Engine
```

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`GameLogicMain.cpp`](../../../src/GameLogic/GameLogicMain.cpp) | DLL のエクスポート 2 関数 |
| [`Generated/Kernels.gen.h`](../../../src/GameLogic/Generated/Kernels.gen.h) | 自動生成。HLSL カーネルを C++ として取り込む |
| [`Generated/Kernels.gen.cpp`](../../../src/GameLogic/Generated/Kernels.gen.cpp) | 自動生成。カーネル表への登録 |
| [`Scripts/AudioDemo.cpp`](../../../src/GameLogic/Scripts/AudioDemo.cpp) | BGM、3D 音、バス音量のデモ |
| [`Scripts/BtDemoDriver.cpp`](../../../src/GameLogic/Scripts/BtDemoDriver.cpp) | BT デモのプレイヤー役 |
| [`Scripts/BtProbeTask.cpp`](../../../src/GameLogic/Scripts/BtProbeTask.cpp) | BT の C++ タスク probe |
| [`Scripts/ComputeDemoSparks.cpp`](../../../src/GameLogic/Scripts/ComputeDemoSparks.cpp) | Fx バッファの火花 |
| [`Scripts/ComputeDemoSwarm.cpp`](../../../src/GameLogic/Scripts/ComputeDemoSwarm.cpp) | State バッファの群れ |
| [`Scripts/ComputeProbe.cpp`](../../../src/GameLogic/Scripts/ComputeProbe.cpp) | `Compute::ForEach` の probe |
| [`Scripts/FeelDemo.cpp`](../../../src/GameLogic/Scripts/FeelDemo.cpp) | ヒットストップや揺れの台本 |
| [`Scripts/FlowGameDriver.cpp`](../../../src/GameLogic/Scripts/FlowGameDriver.cpp) | フロー統合デモのゲーム画面 |
| [`Scripts/FlowTitleDriver.cpp`](../../../src/GameLogic/Scripts/FlowTitleDriver.cpp) | フロー統合デモのタイトル画面 |
| [`Scripts/FractureDamageProbe.cpp`](../../../src/GameLogic/Scripts/FractureDamageProbe.cpp) | 破壊 API の probe |
| [`Scripts/LocalPlayerDemo.cpp`](../../../src/GameLogic/Scripts/LocalPlayerDemo.cpp) | ローカルマルチの移動 |
| [`Scripts/MessageProbe.cpp`](../../../src/GameLogic/Scripts/MessageProbe.cpp) | スクリプト間メッセージの probe |
| [`Scripts/NavDemoDriver.cpp`](../../../src/GameLogic/Scripts/NavDemoDriver.cpp) | NavMeshAgent と Nav API の実走 |
| [`Scripts/NavModifierDriver.cpp`](../../../src/GameLogic/Scripts/NavModifierDriver.cpp) | NavMeshModifier の切り替え |
| [`Scripts/NavObstacleDriver.cpp`](../../../src/GameLogic/Scripts/NavObstacleDriver.cpp) | NavMeshObstacle の出し入れ |
| [`Scripts/NetDuelDemo.cpp`](../../../src/GameLogic/Scripts/NetDuelDemo.cpp) | 2 人対戦の移動と得点 |
| [`Scripts/NetEventProbe.cpp`](../../../src/GameLogic/Scripts/NetEventProbe.cpp) | 参加・離脱イベントの probe |
| [`Scripts/NetHudDemo.cpp`](../../../src/GameLogic/Scripts/NetHudDemo.cpp) | 対戦の HUD |
| [`Scripts/NetInfoProbe.cpp`](../../../src/GameLogic/Scripts/NetInfoProbe.cpp) | 表示用ネット値の probe |
| [`Scripts/PartAttachDemo.cpp`](../../../src/GameLogic/Scripts/PartAttachDemo.cpp) | 部位への取り付け |
| [`Scripts/PartRaycastDemo.cpp`](../../../src/GameLogic/Scripts/PartRaycastDemo.cpp) | 部位レイキャスト |
| [`Scripts/PerceptionDemoGuard.cpp`](../../../src/GameLogic/Scripts/PerceptionDemoGuard.cpp) | 知覚した相手へ向く見張り |
| [`Scripts/PerceptionDemoIntruder.cpp`](../../../src/GameLogic/Scripts/PerceptionDemoIntruder.cpp) | 足音と攻撃を知らせる侵入者 |
| [`Scripts/PlayerController.cpp`](../../../src/GameLogic/Scripts/PlayerController.cpp) | 既定デモの操作 |
| [`Scripts/Rotator.cpp`](../../../src/GameLogic/Scripts/Rotator.cpp) | 回転させるだけの最小例 |
| [`Scripts/SaveLoadProbe.cpp`](../../../src/GameLogic/Scripts/SaveLoadProbe.cpp) | ネット中のロード境界の probe |
| [`Scripts/SchemaHealthDemo.cpp`](../../../src/GameLogic/Scripts/SchemaHealthDemo.cpp) | 汎用フィールド API の probe |
| [`Scripts/Spawner.cpp`](../../../src/GameLogic/Scripts/Spawner.cpp) | 生成と破棄を繰り返す |
| [`Scripts/UIButtonDemo.cpp`](../../../src/GameLogic/Scripts/UIButtonDemo.cpp) | UI ボタンのクリック |
| [`Scripts/UiEventDemo.cpp`](../../../src/GameLogic/Scripts/UiEventDemo.cpp) | UI イベント配線の受け手 |
| [`Scripts/VehicleDemoDriver.cpp`](../../../src/GameLogic/Scripts/VehicleDemoDriver.cpp) | 車両の走行プログラム |
| [`Scripts/WalkerDemo.cpp`](../../../src/GameLogic/Scripts/WalkerDemo.cpp) | CharacterController の操作 |
| [`Scripts/WatcherFpsCamera.cpp`](../../../src/GameLogic/Scripts/WatcherFpsCamera.cpp) | 一人称の視点と移動 |
| [`Scripts/WatcherLightTool.cpp`](../../../src/GameLogic/Scripts/WatcherLightTool.cpp) | 光の設置、回収、復活 |
| [`Scripts/WatcherThrowTool.cpp`](../../../src/GameLogic/Scripts/WatcherThrowTool.cpp) | 石と瓶の投擲 |
| [`Scripts/WavePinger.cpp`](../../../src/GameLogic/Scripts/WavePinger.cpp) | 一定間隔の発音 |
| [`Scripts/WaveWalker.cpp`](../../../src/GameLogic/Scripts/WaveWalker.cpp) | 足音用の往復歩行 |
| [`Scripts/ZTwoDHero.cpp`](../../../src/GameLogic/Scripts/ZTwoDHero.cpp) | 2D の主人公と動く床 |
| [`Scripts/ZZFieldDemoDriver.cpp`](../../../src/GameLogic/Scripts/ZZFieldDemoDriver.cpp) | かき乱しフィールドの操作役 |
| [`Scripts/ZZFogKickDriver.cpp`](../../../src/GameLogic/Scripts/ZZFogKickDriver.cpp) | 霧を蹴る人 |

## 3. エクスポート関数

[`GameLogicMain.cpp`](../../../src/GameLogic/GameLogicMain.cpp) が公開するのは 2 つだけである。

| 関数 | 入力 | 出力 |
|---|---|---|
| `GameLogic_GetModule` | エンジンの `MyeEngineApi` | static な `MyeScriptModule`。`apiVersion`、スクリプト表、BT タスク表、カーネル表を持つ |
| `GameLogic_ApiVersion` | なし | `MYE_API_VERSION`（このコミットでは 38） |

返す表の配列は DLL 内の `std::vector` を指す。DLL を解放するとポインタは無効になる。

## 4. 登録の仕組み

登録マクロは [`Shared/ScriptAPI.h`](../../../src/Shared/ScriptAPI.h) にある。詳しくは [Shared の ScriptAPI](../Shared/ScriptAPI.md) を参照。

| マクロ | 作る物 |
|---|---|
| `REGISTER_SCRIPT(T, ...)` | フィールド表と `Registrar`。static 初期化で `Registry()` に積む |
| `REGISTER_SCRIPT_NO_FIELDS(T)` | フィールドなしのスクリプト |
| `COMPUTE_KERNELS(T, ...)` | `T` が `ForEach` で呼んでよいカーネル名の宣言 |
| `UI_MESSAGES(T, ...)` | `OnMessage` で受ける名前の宣言。Inspector の候補に使う |
| `REGISTER_BT_TASK(T, ...)` | BT のタスク。フィールドは BT エディタのノードの設定項目になる |

`Script<T>` は CRTP の目印だけの空の基底である。`MakeDesc<T>` は `requires` 式で `Start`、`Update`、`OnMessage` などの有無を調べ、ある関数だけを関数ポインタにする。仮想関数は使わない。

`FIELDS` に書けるメンバは最大 32 個である。書いたメンバは登録フィールドになる。スクリプトのコメントによると、登録フィールドはワールドハッシュ、スナップショット、`.rep` の対象であり、DLL のホットリロードでも保持される。書かないメンバはこの対象から外れる。

### 4.1 エンジン側の読み込み

`ScriptHost::LoadModule`（[`ScriptHost.cpp`](../../../src/Engine/Engine/Script/ScriptHost.cpp)）が表を取り込む。

```mermaid
sequenceDiagram
    participant H as ScriptHost
    participant D as GameLogic.dll
    participant R as ComponentRegistry
    H->>D: LoadLibraryW
    Note over D: static 初期化で登録表が埋まる
    H->>D: GameLogic_GetModule(&api_)
    D-->>H: MyeScriptModule
    H->>H: apiVersion を照合
    H->>H: スクリプトを名前順に並べる
    H->>H: フィールドの型番号を検査
    loop 型ごと
        alt 新しい型
            H->>R: Register または UpdateDesc
        else レイアウト変更
            H->>R: World::ReplaceComponentStorage
        else 同じレイアウト
            H->>R: UpdateDesc（関数ポインタを差し替え）
        end
    end
    H->>H: DLL から消えた型は関数を外す（状態は残す）
```

名前順に並べるのは、DLL 内の static 初期化順が Debug と Release で異なりうるためである。登録順が実行順と TypeId を決めるので、順序を構成に依存させない（`LoadModule` のコメント）。

版の不一致、または未対応のフィールド型があると、DLL 全体の読み込みをやめる。型の検査は登録を始める前に行う。途中で止めると新旧の型が混ざるからである。読み込みの詳細は [Engine/Script](../Engine/Engine/Script/README.md) を参照。

## 5. 生成されるカーネル表

[`tools/gen_project_files.ps1`](../../../tools/gen_project_files.ps1) の `Update-KernelGenerated` が `Generated/` を作る。手で編集しても次の実行で上書きされる。

1. `assets/shaders/kernels/*.kernel.hlsl` を列挙する。
2. `KERNEL(名前, 引数型, RW(...) RO(...))` の宣言を読む。名前がファイル名と違うと失敗する。
3. ソースのハッシュを計算する。BOM と CRLF の CR を除いてから FNV-1a 64bit をとる。
4. 名前の序数順に並べ、ヘッダで HLSL を `#include` し、cpp で `KernelRegistrar` に登録する。

現在の表は `DemoSparkStep`、`DemoSwarmStep`、`SelfTestAllFuncs`、`SelfTestMix`、`SelfTestSaxpy`、`SelfTestUnused` の 6 本である。

`.kernel.hlsl` を編集したら、生成スクリプトを実行して `GameLogic` を再ビルドする。表のハッシュとディスク上のファイルが食い違うと、エンジンは CPU 版を古いものとして扱う（生成ファイルの冒頭コメント）。カーネルの仕組みは [Compute のカーネル](../Engine/Engine/Compute/カーネル.md) と [スクリプト連携](../Engine/Engine/Compute/スクリプト連携.md) を参照。

## 6. 書くときの約束

スクリプトのコメントから読み取れる約束である。

| 約束 | 理由 |
|---|---|
| 時間は登録フィールドの整数 Tick で数える | 実時間は sim に混ぜない。秒の `float` 累積は加算順で値が割れる |
| `sin` / `cos` は CRT を使わず `MyeSinRad` / `MyeCosRad` を使う | CRT の実装が違うとビットが変わりうる |
| API の結果は登録フィールドか ECS へ書き戻す（probe の場合） | 呼ぶだけでは Debug と Release の差をリプレイ照合が検出できない |
| 機種依存の値（ping、巻き戻し回数、Fx の結果）は sim に書かない | 2 台のワールドハッシュが割れる。表示にだけ使う |
| 追加したコンポーネントへの書き込みは次の Tick にする | 追加は Tick 末まで反映されない |
| null の `MyeEntityId` は `{ 0xFFFFFFFF, 0 }` で初期化する | `{}` は実在のエンティティを指しうる（`ZTwoDHero.cpp` のコメント） |

## 7. 落とし穴

- **スクリプト名の順序。** いくつかのスクリプトは、既存の TypeId を動かさないために名前が後ろに並ぶように付けたとコメントに書いている（`WalkerDemo`、`WaveWalker`、`ZTwoDHero`、`ZZFieldDemoDriver` など）。一方、`FeelDemo` や `UiEventDemo` のような名前順で中ほどに入るスクリプトもある。名前を足すと、後ろの型の登録順は変わる。
- **寿命。** 登録表の関数ポインタは DLL の中を指す。`ScriptHost` は DLL から消えた型の `construct` も外す。残すと、アーキタイプ移動で解放済みのコードを呼ぶ。
- **ABI。** `EngineAPI.h` の版を上げたら DLL を再ビルドする。版が違うと読み込まれない。
- **デモの前提。** 多くのデモは `FindByName` で相手を名前で引く。シーンの名前を変えると動かなくなる。
- **PCH。** `GameLogic.vcxproj` は強制インクルードを指定していない。各ファイルが必要なヘッダを直接 `#include` する。他の実行ファイルの PCH は [Runtime](../Runtime/README.md) で説明した。
- **層。** `tools\check_rules.ps1` は `src/GameLogic` から `SourceControl/`、ネット層、生の D3D 型を使うことを禁じる対象に含めている。

## 8. テスト

`src/GameLogic/` の中に自己テストはない。probe は別の場所のテストから名前で引いて使う。

| probe / スクリプト | 使うテスト | 固定する性質 |
|---|---|---|
| `NetEventProbe`、`SaveLoadProbe`、`NetInfoProbe` | [`ServerNetSelfTest.cpp`](../../../src/Engine/Engine/Net/ServerNetSelfTest.cpp) | イベントを同じ Tick に読むこと、ネット中のロード抑止、表示用の値の一致 |
| `ComputeProbe` | [`ComputeScriptSelfTest.cpp`](../../../src/Engine/Engine/Compute/ComputeScriptSelfTest.cpp) | 宣言したカーネルだけが実行されること |
| `BtProbeTask` | [`BehaviorTreeSelfTest.cpp`](../../../src/Engine/Engine/AI/BehaviorTreeSelfTest.cpp) | BT の C++ タスクの開始、Tick、中断 |
| `UiEventDemo` | [`UIEventsSelfTest.cpp`](../../../src/Engine/Engine/UI/UIEventsSelfTest.cpp) | UI イベントの配達と `GetInputText` |
| `ZTwoDHero` | [`TwoDDemoSelfTest.cpp`](../../../src/Engine/Engine/Demo/TwoDDemoSelfTest.cpp) | 2D デモの攻撃が働くこと |
| デモに付くスクリプト | `tools\replay_verify.bat` | 記録と再生、Debug と Release でワールドハッシュが一致すること |

`UIEventsSelfTest` は、DLL に `UiEventDemo` がないと Tick 経路の検証を飛ばして警告を出す。成功表示だけでは、この経路を実行したと言えない。

## 9. 関連

- [スクリプト一覧](スクリプト.md)
- [Shared](../Shared/README.md)
- [Engine/Script](../Engine/Engine/Script/README.md)
- [Engine/Demo](../Engine/Engine/Demo/README.md)（デモへの取り付け）
- [自己テスト](../Editor/SelfTest/README.md)
