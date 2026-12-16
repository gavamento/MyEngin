# HeadlessSim と SimInit — GPU なしで同じ Tick を回す

| 項目 | 内容 |
|---|---|
| 対象ソース | [`HeadlessSim.h`](../../../../../src/Engine/Engine/Loop/HeadlessSim.h)、[`HeadlessSim.cpp`](../../../../../src/Engine/Engine/Loop/HeadlessSim.cpp)、[`SimInit.h`](../../../../../src/Engine/Engine/Loop/SimInit.h)、[`SimInit.cpp`](../../../../../src/Engine/Engine/Loop/SimInit.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §5、§11.3 |
| 確認したコミット | `2863e97` |

## 1. 役割

- **SimInit**: `EngineLoop::Run` と `HeadlessSim` が共有する、sim の入力になる起動手順の関数群。手で写すと 1 手順の漏れが Tick 0 からの MISMATCH になる（スキーマ型の登録順は TypeId を動かす）ので、ここにだけ置く（`SimInit.h` のコメント）。
- **HeadlessSim**: GPU デバイス、窓、オーディオ、ImGui を作らずに、`EngineLoop` と同じ `RunOneTick` で sim を進めるホスト。専用サーバ（`Server.exe`）、ヘッドレスの .rep 検証、selftest が使う。sim の経路を増やさない。

## 2. 共通の起動順

呼ぶ順序は呼び出し側の責務で、両者とも次の順に揃える。

| 順 | 関数 | 内容 |
|---|---|---|
| 1 | `ResolveAssetsRoot` | `<projectRoot>\assets`、無ければ `FindAssetsRoot`。見つからなければ ERROR で false |
| 2 | `InstallSimLibraries(SimLibraries)` | sim が AssetID から形状・設定を引くライブラリ群（メッシュコライダー、凸包、破断、物理マテリアル、地形、ナビフィルタ、BT、BB、スプライト系、タイル、Feel など）をプロセス全体へ注入。所有者が死ぬ前に `UninstallSimLibraries` |
| 3 | `InitSimProjectState` | UI の基準解像度、フォント計測表、タグ名の表。途中で変えると同じ .rep の再生が割れる |
| 4 | `LoadGameLogic` | スキーマ型の登録 → GameLogic.dll のロード。**この順序が TypeId を決める**（組込み型 → スキーマ型 → スクリプト型）。DLL が無くても false を返すだけで続ける |
| 5 | `WireScriptServices(SimSharedServices)` | ScriptHost / ManagedHost に共有バッファ（オーディオ、シーン要求、エフェクト、デバッグ線、セーブ・ロード要求、振動、カーソル、ウィンドウモード、BT、Compute、タイル、ナビ、メッセージ）を渡す |
| 6 | `InitSimAssets` | 入力アクションマップの読込と AssetDatabase の同期 |
| 7 | `ConfigureSimCaches` | sim 索引とクックキャッシュの置き場・有効無効 |
| 8 | `BuildRunProvenance` | 出自（engine / game / content / schema / api）。`LoadGameLogic` と `InitSimProjectState` の後 |
| 9 | シーン構築 → `ApplyStructuralChanges` | `OnStart` で積まれた構造変更を確定 |

その他の関数:

| 関数 | 意味 |
|---|---|
| `IsMissingGameLogicExpected(hasProject, scriptSourceCount, dllExists)` | DLL が無いのが正常か。プロジェクト起動で C++ ソースが 0 本のときだけ true |
| `BuildSessionConfigBits` | 決定論に効く起動オプションのビット |
| `FillSessionConfigFromProject` | tickRate、configBits、UI 基準解像度、フォント計測表ハッシュを埋める |
| `kAudioScriptRngSeed` | `0x4D796541536372`（"MyeAScr"）。`world.Rng()` とは別系統で、出力レーンだけが引く |

## 3. HeadlessSim の初期化

```mermaid
sequenceDiagram
    participant Caller as "Server / selftest"
    participant HS as "HeadlessSim::Init"
    participant SI as "SimInit"
    participant SH as "ScriptHost"
    Caller->>HS: "Init(setup)"
    HS->>HS: "useCookCache = false"
    HS->>SI: "ResolveAssetsRoot"
    HS->>HS: "saveDir = save_server<br>影コピー先 = cache\\hot_server\\iN"
    HS->>SI: "InstallSimLibraries"
    HS->>SI: "InitSimProjectState"
    HS->>SI: "LoadGameLogic"
    SI->>SH: "LoadModule"
    HS->>SI: "WireScriptServices"
    HS->>SI: "InitSimAssets"
    HS->>HS: "ジョブシステム（最初のインスタンスだけ）"
    HS->>SI: "ConfigureSimCaches"
    HS->>SI: "BuildRunProvenance（content ハッシュ込み）"
    HS->>HS: "SimRefs と BuildTickServices"
    HS->>HS: "OnStart（起動シーン）"
    HS->>HS: "ApplyStructuralChanges"
    HS-->>Caller: "true"
```

`HeadlessSim.cpp` で確かめた要点:

- ★クックキャッシュは使わない（`useCookCache` を強制 false）。デバイス無しでクックすると texture=0 の材質を `.mmdl` に書き、Editor / Runtime と共有の `cache\cooked` を汚すため。
- セーブの置き場は `<base>\save_server`（`saveDirOverride` で差し替え可）。シャドウコピー先は `cache\hot_server\i<N>`（`g_instanceSerial` で採番）。Editor / Runtime の `cache\hot` とぶつからない。
- ジョブシステムは `g_jobUsers` で参照数を数え、最初のインスタンスだけが起動する。
- `systemInput` が真のとき、`NetRuntimeInfo` を `active=connected=true`、`role=Server`、`playerCount=ctx.playerCount` にする。ゲームが Tick 中に読むので、クライアント側と同じ値にするため（spec D14）。
- `BuildTickServices(netRole)` は `recorder = nullptr`、`netLockstep = NetLockstepBoundary(netRole)`、`prevWorld = nullptr`（補間が要らない）。

## 4. 公開関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Init(setup)` | 上の手順。失敗は ERROR ログ付きで false |
| `Activate()` | プロセス共有の注入先（ライブラリ、ジョブ、AssetDatabase のキー解決、GameLogic の API 文脈）を自分の実体へ付け替える |
| `VerifyReplay()` | `.rep` を読み、Tick ごとに `ApplyReplayInputs` → `RunOneTick`。不一致で `.actual.dump` と `.mismatch.txt` を残して打ち切り → `HeadlessVerifyResult` |
| `RunTick(lanes, sys, resim)` | `ApplyConfirmedInputs` で ctx を置換 → `RunOneTick` → Tick 末のワールドハッシュ。内部で `Activate()` |
| `WorldHash()` / `Refs()` | ハッシュとスナップショット用の参照束 |
| `SetPokeTick` | `--net-poke-tick` と同じ変異 |
| `SetSimulateScripts` | 編集中（`simulateScripts=false`）の門の検査用 |
| `ReloadGameLogic()` | ビルド出力から DLL を読み直す（selftest がホットリロード直後の状態を作る） |
| `Gates()` | selftest が `IsNetSessionGates` で照合 |

`HeadlessVerifyResult` は `ran`、`passed`、`verifiedTicks`、`unverifiedTicks`（期待ハッシュ 0 の Tick）、`totalTicks`、`firstMismatchTick`、`failReason`、`elapsedMs`（ログ用。sim には入らない）を持つ。

## 5. 前提と落とし穴

- **1 プロセスに複数立てられるが、共有物は 1 つ。** 交互に回すときは Tick の直前に `Activate()` を呼ぶ。`RunTick` は自分で呼ぶ。
- **C# レーンは既定で走らない。** `Managed()` を Init するのは selftest だけ。
- **出自の content ハッシュはサーバでは常に計算する**（`withContentHash=true`）。

## 6. 関連

- [Tickのフェーズ.md](Tickのフェーズ.md)、[フレームループ.md](フレームループ.md)
- [Replay](../Replay/README.md)、[HotReload](../HotReload/README.md)、[Schema](../Schema/README.md)
