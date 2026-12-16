# Engine/Loop — メインループ、固定 60 Hz Tick、ヘッドレス sim

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Loop/`](../../../../../src/Engine/Engine/Loop/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §5（Update Model）、§5.3（Frame and Tick Phases）、§5.4（Simulation parallelism）、§8（Hot-Reloading）、[ADR-005](../../../../adr/ADR-005-fixed-tick-per-tick-structural.md)、[ADR-028](../../../../adr/ADR-028-sim-parallelism.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

エンジンの中心にあるループ。次を受け持つ。

- 起動から終了までの手順（`EngineLoop::Run`）。窓、GPU デバイス、シェーダ、描画パス、スクリプト、オーディオ、ジョブシステムを順に起こし、最後に逆順で止める
- 実時間を積み立て、固定 60 Hz の Tick を 1 Frame に 0 回以上回す（accumulator 方式）
- Tick 1 回の中身（`RunOneTick`）。入力の評価 → スクリプト → AI → アニメ → 物理 → システム → LateUpdate → 構造変更の適用 → ハッシュ → 出力レーン、の順で各システムを呼ぶ
- 描画（フェーズ 6）、ImGui と Present（フェーズ 8）
- GPU・窓を持たずに同じ `RunOneTick` を回すホスト（`HeadlessSim`）。専用サーバと selftest が使う
- `EngineLoop` と `HeadlessSim` が共有する sim 側の起動手順（`SimInit.h`）
- デバイス消失からの復旧、描画フレームの上限、起動段階の通知
- 入力 → `PlayerInputComponent` / `CharacterControllerComponent` の橋渡し

次は受け持たない。

- ワールドハッシュ、.rep の記録と照合、タイムトラベル、スナップショット → [Replay](../Replay/README.md)
- ネットのロックステップ、ロールバック、専用サーバのクライアント → [Net](../Net/README.md)
- ファイル変更の検知と GameLogic.dll の差し替え → [HotReload](../HotReload/README.md)
- スクリプトの実行と C ABI の API 表 → [Script](../Script/README.md)
- 各システム（物理、アニメ、AI など）の中身 → それぞれのモジュール

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`EngineLoop.h`](../../../../../src/Engine/Engine/Loop/EngineLoop.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/EngineLoop.cpp) | `EngineConfig`、`EngineContext`、`IEngineApp`、`EngineLoop::Run`。詳細は [フレームループ.md](フレームループ.md) と [EngineConfig.md](EngineConfig.md) |
| [`TickRunner.h`](../../../../../src/Engine/Engine/Loop/TickRunner.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/TickRunner.cpp) | `TickServices`、`RunOneTick`、`ResetSimCarryState`。詳細は [Tickのフェーズ.md](Tickのフェーズ.md) |
| [`TickInputs.h`](../../../../../src/Engine/Engine/Loop/TickInputs.h) | 確定入力を `ctx.inputs` へ置き換える唯一の関数 `ApplyConfirmedInputs` / `ApplyReplayInputs` |
| [`GameFlow.h`](../../../../../src/Engine/Engine/Loop/GameFlow.h) | ポーズ・タイムスケール・ヒットストップ・時限スローの Tick ゲート `TimeControl` と、シーンをまたぐ `PersistStore` |
| [`HeadlessSim.h`](../../../../../src/Engine/Engine/Loop/HeadlessSim.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/HeadlessSim.cpp) | GPU・窓・オーディオ無しの sim ホスト。詳細は [HeadlessSimとSimInit.md](HeadlessSimとSimInit.md) |
| [`SimInit.h`](../../../../../src/Engine/Engine/Loop/SimInit.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/SimInit.cpp) | sim 側の起動手順（ライブラリ注入、GameLogic.dll のロード、出自情報） |
| [`StartupProgress.h`](../../../../../src/Engine/Engine/Loop/StartupProgress.h) | 起動段階 `StartupStage` と通知先 `IStartupObserver` |
| [`DeviceRecovery.h`](../../../../../src/Engine/Engine/Loop/DeviceRecovery.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/DeviceRecovery.cpp) | デバイス消失の連続回数の制限と、旧デバイスの参照数ゲート。詳細は [周辺機能.md](周辺機能.md) |
| [`DeviceFatal.h`](../../../../../src/Engine/Engine/Loop/DeviceFatal.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/DeviceFatal.cpp) | 復旧できないときの通知文とメッセージボックス |
| [`FrameLimiter.h`](../../../../../src/Engine/Engine/Loop/FrameLimiter.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/FrameLimiter.cpp) | 描画フレームの上限（`rendering.maxFps`） |
| [`PlayerInputSystem.h`](../../../../../src/Engine/Engine/Loop/PlayerInputSystem.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/PlayerInputSystem.cpp) | 入力レーン → `PlayerInputComponent` のミラー |
| [`CharacterInputSystem.h`](../../../../../src/Engine/Engine/Loop/CharacterInputSystem.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/CharacterInputSystem.cpp) | 入力 → `CharacterControllerComponent` の `moveInput` / `jumpSpeed` |
| [`CharacterInputSelfTest.h`](../../../../../src/Engine/Engine/Loop/CharacterInputSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/CharacterInputSelfTest.cpp) | `UpdateCharacterInput` の回帰テスト |
| [`DeviceRecoverySelfTest.h`](../../../../../src/Engine/Engine/Loop/DeviceRecoverySelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/DeviceRecoverySelfTest.cpp) | デバイス復旧の回帰テスト |
| [`FrameLimiterSelfTest.h`](../../../../../src/Engine/Engine/Loop/FrameLimiterSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/FrameLimiterSelfTest.cpp) | `FrameLimiter` の回帰テスト |
| [`SimParallelSelfTest.h`](../../../../../src/Engine/Engine/Loop/SimParallelSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Loop/SimParallelSelfTest.cpp) | sim の並列化（jobs あり / なし）でハッシュが一致することの回帰テスト |

## 3. 全体図

```mermaid
flowchart TB
    Editor["Editor.exe<br>EditorMain.cpp"] --> Run["EngineLoop::Run"]
    Runtime["Runtime.exe<br>RuntimeMain.cpp"] --> Run
    Server["Server.exe / selftest"] --> HS["HeadlessSim"]
    Run --> Init["SimInit.h の起動手順"]
    HS --> Init
    Run --> Frame["Frame ループ<br>フェーズ 1, 2, 6, 8"]
    Frame -->|"0..5 回"| ROT["RunOneTick<br>フェーズ 3〜7"]
    HS -->|"VerifyReplay / RunTick"| ROT
    ROT --> TS["TickServices<br>参照の束"]
    ROT --> Gate["TimeControl::Advance<br>Tick ゲート"]
    ROT --> Inp["UpdatePlayerInputMirror<br>UpdateCharacterInput"]
    Frame --> Dev["DeviceLostLimiter<br>RecycleDevice"]
    Frame --> FL["FrameLimiter"]
```

`EngineLoop::Run` と `HeadlessSim` は、どちらも同じ `RunOneTick` を呼ぶ。sim の経路を 1 本にしておくことで、Editor・Runtime・専用サーバ・リプレイ検証が同じ Tick 列から同じハッシュを得る。

## 4. ページ一覧

| ページ | 内容 |
|---|---|
| [フレームループ.md](フレームループ.md) | `EngineLoop::Run` の起動 → Frame の各フェーズ → 1 Frame の Tick 回数の決め方 → 描画 → 終了。`EngineContext` と `IEngineApp` |
| [Tickのフェーズ.md](Tickのフェーズ.md) | `RunOneTick` の呼び出し順、`TickServices`、`TimeControl` の Tick ゲート、`ResetSimCarryState` |
| [EngineConfig.md](EngineConfig.md) | `EngineConfig` の全項目 |
| [HeadlessSimとSimInit.md](HeadlessSimとSimInit.md) | `HeadlessSim`、`SimInit.h` の起動手順、`TickInputs.h` |
| [周辺機能.md](周辺機能.md) | デバイス消失からの復旧、`FrameLimiter`、`StartupProgress`、入力の橋渡し 2 種 |

## 5. 主要な定数

| 定数 | 値 | 場所 | 意味 |
|---|---|---|---|
| `kFixedDt` | `1.0 / 60.0` 秒 | `EngineLoop.cpp`、`HeadlessSim.cpp` の無名名前空間 | Tick 1 回の幅。`ctx.fixedDt` にも `float` で写す |
| `kMaxTicksPerFrame` | 5 Tick | `EngineLoop.cpp` | 通常時の 1 Frame の Tick 上限（コメント「スパイラルオブデス防止」） |
| `kMaxFrameDt` | 0.25 秒 | `EngineLoop.cpp` | 1 Frame の実時間の上限。ブレークポイント等の巨大な dt を切り詰める |
| `kNetStallWaitMs` | 6 ミリ秒 | `EngineLoop.cpp` | ネットの入力が届いていない Tick で受信を回して待つ時間 |
| `kShotMouseX` / `kShotMouseY` | -100000 | `EngineLoop.cpp` | 決定的撮影モードでマウス位置を固定する値。どの UI 要素にも当たらない |
| `kExitCodeDeviceLost` | 6 | `EngineLoop.h` | デバイス消失で続行できないときの終了コード |
| `kAudioScriptRngSeed` | `0x4D796541536372` | `SimInit.h` | オーディオのバリエーション抽選用 RNG の種。`world.Rng()` とは別系統 |
| `kMaxFeelTimeTicks` | 600 Tick（10 秒） | `GameFlow.h` | ヒットストップ・時限スローの 1 回の要求の上限 |
| 検証時の Tick 上限 | 64 Tick / Frame | `EngineLoop.cpp` の `maxTicksThisFrame` | `--replay-verify` と `--replay-fast` の記録で使う |

## 6. 前提と落とし穴（全体）

各ページにも書いているが、このフォルダ全体に効くものをまとめる。

- **Tick と Frame を混ぜない。** sim の状態を変えるものは `RunOneTick` の中だけで行う。Frame 側（描画、オーディオの更新、振動、カーソルロック）は sim の状態を読むだけで書かない。この区別を「出力レーン」と呼んでいる。
- **構造変更は Tick の末尾で適用する**（[ADR-005](../../../../adr/ADR-005-fixed-tick-per-tick-structural.md)）。Frame の末尾にすると、1 Frame に何 Tick 回ったかで適用の時期が変わり、Debug と Release でハッシュが割れる。
- **起動手順の順序が TypeId を決める。** スキーマ型は組込み型の後・GameLogic.dll のスクリプト型の前に登録する（`LoadGameLogic`）。`EngineLoop` と `HeadlessSim` で手順を写し分けると、tick 0 から MISMATCH になる（`SimInit.h` 冒頭のコメント）。
- **C# スクリプトは決定論の外。** 記録・検証・ネット・再シム中は C# レーンを走らせない（`runManaged` の条件）。C# の状態はスナップショットにもハッシュにも入らない。
- **ECS 外の sim 状態は「3 点セット契約」で運ぶ。** `XpbdBackend`、`AcousticField`、`BehaviorTreeSystem`、`TilemapSystem` などは、`TickServices`、ハッシュ節（`SimSources`）、スナップショット節（`SimRefs`）の 3 か所へ同じ実体を配線する（`EngineLoop.cpp` のメンバー宣言のコメント）。

## 7. テスト

| テスト | 固定している性質 |
|---|---|
| [`CharacterInputSelfTest.cpp`](../../../../../src/Engine/Engine/Loop/CharacterInputSelfTest.cpp) | 11 項目。登録と既定値、ワールド軸の移動と斜めの速さ、キー変更と actions.json の軸の合成、カメラ相対、2D 横スクロール、ジャンプは押した瞬間だけ、先行入力、入力レーン、何もしない場合、止めた Tick のジャンプが再開時に暴発しないこと、同じ入力列で毎 Tick のハッシュが一致すること |
| [`DeviceRecoverySelfTest.cpp`](../../../../../src/Engine/Engine/Loop/DeviceRecoverySelfTest.cpp) | 連続消失の窓判定（2 回までは復旧、窓内 3 回目で諦める、窓の外で数え直す）、旧デバイスの子を握ったままだとゲート不合格、WARP で新デバイスを作り直せること、復旧の前後でメッシュ・テクスチャの中身と World のハッシュが変わらないこと |
| [`FrameLimiterSelfTest.cpp`](../../../../../src/Engine/Engine/Loop/FrameLimiterSelfTest.cpp) | `NextDeadline` の進め方、範囲への丸め、`project_settings.json` の読み方、100 fps で 10 Frame が 90 ミリ秒を下回らないこと |
| [`SimParallelSelfTest.cpp`](../../../../../src/Engine/Engine/Loop/SimParallelSelfTest.cpp) | CPU 粒子、Perception、TwoBoneIk + PartFollow、かき乱しフィールド（2D と Volume）について、jobs あり / なしで毎 Tick のワールドハッシュが一致し、仕事が実際にワーカーへ配られること（[ADR-028](../../../../adr/ADR-028-sim-parallelism.md)） |

セルフテストの登録名は `characterinput`、`devicerecovery`、`framelimiter`（Fast 層）、`simparallel`（Full 層）（[`SelfTestSuites.cpp`](../../../../../src/Editor/SelfTest/SelfTestSuites.cpp)）。

`RunOneTick` 自体の決定論は、このフォルダの selftest ではなく `tools\replay_verify.bat`（Debug と Release の .rep 照合）と、`HeadlessSim` を使う各 selftest（Server、Net、UI など）が固定している。

## 8. 関連

- 仕様: [engine_spec.md](../../../../../engine_spec.md) §5.3、§5.4、§9.0（起動スプラッシュ）、§11.3（リプレイ）
- ADR: [ADR-005](../../../../adr/ADR-005-fixed-tick-per-tick-structural.md)（固定 Tick と Tick 末の構造変更）、[ADR-028](../../../../adr/ADR-028-sim-parallelism.md)（sim の並列化）、[ADR-002](../../../../adr/ADR-002-dll-only-hot-reload.md)、[ADR-003](../../../../adr/ADR-003-engine-side-script-state.md)
- 隣のモジュール: [Core/Ecs](../../Core/Ecs/README.md)、[Scene](../Scene/README.md)、[Replay](../Replay/README.md)、[Net](../Net/README.md)、[HotReload](../HotReload/README.md)、[Script](../Script/README.md)、[Schema](../Schema/README.md)
