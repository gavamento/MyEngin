# RunOneTick — Tick 1 回のフェーズ順と TickServices

| 項目 | 内容 |
|---|---|
| 対象ソース | [`TickRunner.h`](../../../../../src/Engine/Engine/Loop/TickRunner.h)、[`TickRunner.cpp`](../../../../../src/Engine/Engine/Loop/TickRunner.cpp)、[`GameFlow.h`](../../../../../src/Engine/Engine/Loop/GameFlow.h) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §5.3、[ADR-005](../../../../adr/ADR-005-fixed-tick-per-tick-structural.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

`void RunOneTick(TickServices& ts)` は、固定 60 Hz の Tick を 1 回進め、最後に `ctx.tickIndex` を 1 増やす。呼び出し元は 3 か所だけである（Grep で確認）。

| 呼び出し元 | 経路 |
|---|---|
| `EngineLoop::Run` の Tick ループ | 通常の Tick、検証、ネット、記録 |
| `EngineLoop::Run` の `RunResim` | タイムトラベルのシーク、分岐のゴースト、フィールド差分（`ts.resim = true`） |
| `HeadlessSim::VerifyReplay` / `HeadlessSim::RunTick` | 専用サーバ、ヘッドレスの検証、selftest |

`TickRunner.h` の★: 通常 Tick、タイムトラベルの再シム、ロールバックの再シムは同じ `RunOneTick` を通す。経路ごとに書き直さない。

## 2. 全体図

```mermaid
flowchart TB
    A["入力の評価<br>システム入力 → InputActions::Evaluate<br>→ PlayerInput ミラー → UI 対話"] --> B["CapturePrevWorld<br>app.OnTick"]
    B --> C["UI ウィジェット・UIEvents<br>TimeControl::Advance で stepSim を決める"]
    C --> D["CharacterInput<br>BT イベント配達"]
    D --> E["フェーズ 3<br>Start → Update（C++、C#）"]
    E --> F["メッセージ配達"]
    F --> G["3.4 音響と AgentSystem<br>3.4a 知覚、3.4a2 BT<br>3.4b ナビ、2D グリッド"]
    G --> H["3.5 アニメーション<br>アニメイベント、スキニング、IK、部位追従、エフェクト"]
    H --> I["3.6 物理<br>接触、FeelTrigger"]
    I --> J["フェーズ 4<br>SpringFollow → Transform → 衝突 → 破断 → かき乱し → 粒子 → トレイル"]
    J --> K["フェーズ 5 LateUpdate<br>メッセージ配達、エフェクト生成"]
    K --> L["フェーズ 7<br>ApplyStructuralChanges"]
    L --> M["Tick 末ハッシュ<br>記録 / 照合"]
    M --> N["出力レーン<br>オーディオ、セーブ、ロード、シーン遷移"]
    N --> O["++ctx.tickIndex"]
```

## 3. フェーズ順（コードの呼び出し順そのまま）

表の「ゲート」列の意味: `stepSim` = `ctx.simulateScripts && scene.Time().Advance()` が真の Tick だけ回る。`simulate` = `ctx.simulateScripts` が真の Tick だけ。`常時` = 毎 Tick。

### 3.1 Tick 頭: 入力の確定と評価

| 順 | 呼び出し | ゲート | 説明 |
|---|---|---|---|
| 1 | `ts.computeService->BeginTick(ts.resim)` | 常時 | `Compute.ForEach` の Tick ごとの負荷枠を戻す |
| 2 | `ApplySystemInput(scene.Lanes(), ctx.systemInput)` | `ctx.hasSystemInput` | 参加・離脱。アクション評価より前に 1 回 |
| 3 | `inputActions.Evaluate(ctx.inputs, prevTickInput, ctx.playerCount)` | 常時 | 前 Tick との比較で held / pressed / released と軸値を確定 |
| 4 | `inputActions.UpdateBuffers(scene.InputBuffer())` | simulate | 先行入力の窓を進める |
| 5 | `prevTickInput[p] = ctx.inputs[p]`（全 `kMaxPlayers` 本） | 常時 | 直前にレーン 0 を `prevUiInput` へ写しておく |
| 6 | `UpdatePlayerInputMirror` | 常時 | `PlayerInputComponent` へ写す。★スクリプト層より前。ここで書いた値が Tick 末ハッシュに載る |
| 7 | `uiinteract::Evaluate` | 常時 | UI の hovered / pressed / clicked / focused を確定（レーン 0 だけ） |
| 8 | `CapturePrevWorld(*ts.prevWorld, ...)` | `prevWorld` 非 null かつ非記録・非検証 | 描画補間用に Tick 頭の `WorldMatrixComponent` を採る |
| 9 | `debugLines.clear()`、`SetTickContacts(nullptr)`（両ホスト） | 常時 | 前 Tick の線と接触列を読めなくする |
| 10 | `ts.app->OnTick(ctx)` | `app` 非 null | エディタ更新と `simulateScripts` の決定 |
| 11 | `*ts.lastTickSimulated = ctx.simulateScripts` | | 描画補間を切るかの観測点 |
| 12 | `uiwidgets::Update`、`QueueUiEvents`、クリップボード文字列 | simulate | Toggle / Slider の値（ハッシュ対象）、UIEvents → メッセージ |
| 13 | `stepSim = ctx.simulateScripts && scene.Time().Advance()` | | Tick ゲートの決定（§5） |
| 14 | `scene.Feel().Advance()` | simulate | 手触りの経過。★ゲートしない（ヒットストップ中も揺れは進む） |
| 15 | `SetSimStepping(stepSim)`（両ホスト） | 常時 | スクリプトの `IsSimStepping` の答え |
| 16 | `UpdateCharacterInput` | stepSim | `moveInput` / `jumpSpeed` を書く。スクリプトが同じ Tick に上書きできる |
| 17 | `ts.behaviorTree->DeliverPending(ctx.tickIndex)` | stepSim | 前 Tick に積まれた BT イベントを配る |
| 18 | `runManaged` の決定と `SetManagedLane` | | C# レーンを走らせるか（§6） |

### 3.2 フェーズ 3: スクリプト層 Start → Update

| 順 | 呼び出し | ゲート |
|---|---|---|
| 19 | `scriptHost.SetTickContext` → `scriptHost.RunStartAndUpdate()` | `runScripts` = simulate かつ `scriptHost.IsLoaded()` |
| 20 | `managedHost.SetTickContext` → `managedHost.RunStartAndUpdate()` | `runManaged` |
| 21 | `DeliverScriptMessages`（1 回目） | キュー非空 |

### 3.3 フェーズ 3.4〜3.4b: 音響と AI

| 順 | 呼び出し | ゲート | 説明 |
|---|---|---|---|
| 22 | `acoustic->Sync` → `DrainEmitters` → `DrainImpacts` → `Advance` | stepSim かつ `ts.acoustic` | 発音 → 前進の順。`DrainImpacts` が読む `solidContacts` は前 Tick の物理の出力（意図的な 1 Tick 遅延） |
| 23 | `agentSystem->Update` | 同上 | ★伝播の直後かつ物理の前。書いた `moveInput` が同じ Tick で歩数になる |
| 24 | `DecayVisual`、`UpdateFrontPreview`（後者は非 resim） | 同上 | 描画レーンのデータ。Tick に縛るのは残光の長さを機種依存にしないため |
| 25 | `perception->Update` | stepSim | 3.4a。音響の後・ナビの前 |
| 26 | `behaviorTree->Update` | stepSim | 3.4a2。知覚を読んで目的地を書く |
| 27 | `navSystem->Update` | stepSim | 3.4b。ナビメッシュ（dtCrowd） |
| 28 | `gridNav->Update` | stepSim | 3.4b。2D グリッド A* |

### 3.4 フェーズ 3.5: アニメーション

すべて stepSim のときだけ。

| 順 | 呼び出し | 説明 |
|---|---|---|
| 29 | `animationSystem.Update` | クリップ再生 |
| 30 | `controllerSystem.Update` | Animator Controller のステートマシン |
| 31 | `controllerSystem.FiredEvents()` を `ClipEventKind` ごとに配る | `Script` → BT イベント、`Sound` → `audioQueue`、`Effect` → `effectQueue`、`Noise` → `PerceptionReportNoise`、`Disturb` → `DisturbanceQueueImpulse` |
| 32 | `skinningSystem.Update` | スケルタルアニメの時刻 |
| 33 | `twoBoneIkSystem.Update` | 部位追従より前 |
| 34 | `partFollowSystem.Update` | ★skinning の直後・物理と Transform の前 |
| 35 | `effectSystem.Update` | 合成エフェクトの寿命 |

### 3.5 フェーズ 3.6: 物理

すべて stepSim のときだけ。

| 順 | 呼び出し | 説明 |
|---|---|---|
| 36 | `AnyDestructibles` | `Destructible` が無ければ形状単位インパルスの出力先を渡さない |
| 37 | `physicsSystem.Update(world, fixedDt, &solidContacts, xpbd, ...)` | 剛体の積分と接触 |
| 38 | `navSystem->PostPhysics` | NavMeshLink を渡っている Agent の上書き |
| 39 | `UpdateCamera2DFollow` | 2D カメラ追従（Transform の前 = ラグなし） |
| 40 | `SetTickContacts(&solidContacts)`（両ホスト） | ここから先だけ `GetContactInfo` が読める |
| 41 | `UpdateFeelTriggers` | 接触で手触りを鳴らす |

### 3.6 フェーズ 4: システム層

| 順 | 呼び出し | ゲート |
|---|---|---|
| 42 | `UpdateSpringFollow` | stepSim |
| 43 | `transformSystem.Update` | 常時 |
| 44 | `collisionSystem.Update`（トリガー / 衝突のコールバック。C# は `runManaged` のとき） | stepSim |
| 45 | `fractureSystem.Update` | stepSim かつ `anyDestructibles` |
| 46 | `DisturbanceStep` | stepSim |
| 47 | `particleSystem.Update` | stepSim |
| 48 | `vfxRenderer.UpdateTrails` | stepSim |
| 49 | 物理・音響・ナビ・知覚・BT・かき乱しのデバッグ線を `debugLines` へ | stepSim かつ非 resim |

### 3.7 フェーズ 5: LateUpdate と Tick 末の生成

| 順 | 呼び出し | ゲート |
|---|---|---|
| 50 | `scriptHost.RunLateUpdate()` | `runScripts` |
| 51 | `managedHost.RunLateUpdate()` | `runManaged` |
| 52 | `DeliverScriptMessages`（2 回目） | キュー非空 |
| 53 | `tilemap->DrainEffects` → `effectQueue` へ追加 | `ts.tilemap` |
| 54 | `SpawnEffectRequest` を `effectQueue` の各要素に | ★verify でもゲートしない（sim 状態） |
| 55 | `debugLines` を `--debug-draw-log` へ書く | ファイルが開いているとき |

### 3.8 フェーズ 7: 構造変更の適用

| 順 | 呼び出し | 説明 |
|---|---|---|
| 56 | `scene.GetWorld().ApplyStructuralChanges()` | ADR-005。Tick の末で適用する |
| 57 | `tilemap->Sweep` | 死んだ持ち主のセル書き換えを捨てる。ハッシュの前 |
| 58 | `computeService->ReleaseDeadOwners` | 破棄されたエンティティの Compute バッファを解放 |
| 59 | `fractureSystem.ApplyDeferredLocals` | 分離した破片の新しい `LocalTransform` |

### 3.9 Tick 末ハッシュと記録・照合

| 順 | 呼び出し | 説明 |
|---|---|---|
| 60 | `SimSourcesOf(...)` | ここから先のハッシュの源を 1 つの束にする |
| 61 | `--net-poke-tick` の変異 | ハッシュ順で最初の `LocalTransform.position.x` に +0.001。desync 検出を確かめる口 |
| 62 | `HashWorldDump` → `WriteHashDump` | `--hash-dump` の Tick だけ |
| 63 | 記録: `ts.recorder->RecordTick(...)`、`replayTicks` に達したら `Finish` と `requestExit` | `Recording()` |
| 64 | 照合: `HashWorld` と `ExpectedHash` を比べる。不一致なら上位 8 件のエンティティ別ハッシュ、`.tickN.actual.dump`、`.mismatch.txt` を残して終了コード 1 | `Verifying()` |

### 3.10 出力レーン（ハッシュの後）

| 順 | 呼び出し | ゲート |
|---|---|---|
| 65 | `ApplyScriptAudioEvent`（`audioQueue` の各要素）、生まれた波を `PushWaveShot`、`CollectModalImpacts` → `PushModalImpact` | 非 resim。後二者はオーディオが準備済みかつ非サスペンド |
| 66 | `audioQueue.clear()` | 常時 |
| 67 | セーブ書き出し `SaveGameFile::Write` | `pendingSaveSlot >= 0`。resim なら要求だけ消費して書かない |
| 68 | ロード消費（`PersistStore` を置き換え、`pendingScene` へ積む） | 記録・検証・ネット中は WARN だけ |
| 69 | persist だけのロード | 同上 |
| 70 | シーン遷移: `SceneSerializer::LoadFromFile` → `Rng().Seed(0x4D794531)` → `++sceneLoadSerial` → `ResetSimCarryState` → `PreloadFractureAssets` → `ClearStarted` → GPU バッファ回収 → `audioSystem.StopAll` → `audioSources.Reset` → `audioHandleSeq = 0` | `pendingScene` 非空 |
| 71 | `++ctx.tickIndex` | 常時 |

★ `bornTick == ctx.tickIndex` で「この Tick に生まれた波」を判定しているので、`++ctx.tickIndex` は関数の末尾でなければならない（コメント）。

## 4. 主要な型: `TickServices`

`RunOneTick` に渡す参照の束。`EngineLoop::Run` と `HeadlessSim::Impl::BuildTickServices` が 1 回組んで使い回す。null を許すものは「その経路では走らせないもの」である。

| メンバー | 型 | 意味 |
|---|---|---|
| `ctx` / `config` / `scene` | ポインタ | 文脈、設定（`EngineLoop` は poke だけ書き換える写し `tickConfig`）、シーン |
| `app` | `IEngineApp*` | エディタ更新。再シムでは null |
| `inputActions` | `InputActions*` | アクションマップ |
| `prevTickInput` | `InputSnapshot*` | `kMaxPlayers` 本のレーン配列の先頭 |
| `scriptHost` / `managedHost` | ポインタ | スクリプト層 |
| `computeAbi` / `computeService` | ポインタ | シーン遷移での GPU バッファ回収、Tick 頭の枠、Tick 末の解放。null なら何もしない |
| `animationSystem` … `effectSystem` | ポインタ | アニメ系（`animLibrary`、`controllerSystem`、`controllerLibrary`、`skinningSystem`、`partFollowSystem`、`twoBoneIkSystem` を含む） |
| `physicsSystem` / `fractureSystem` / `shapeImpulses` / `xpbd` | ポインタ | 物理系 |
| `acoustic` / `agentSystem` / `navSystem` / `gridNav` / `perception` / `behaviorTree` / `tilemap` | ポインタ | null = そのシステムを回さない |
| `transformSystem` / `collisionSystem` / `particleSystem` / `vfxRenderer` / `resources` | ポインタ | |
| `solidContacts` / `effectQueue` / `debugLines` / `audioQueue` | `std::vector<...>*` | Tick 内で積んで Tick 内で処理するバッファ |
| `debugDrawLog` | `std::ofstream*` | `--debug-draw-log` の書き先 |
| `messageQueue` / `messageBatch` | `std::vector<ScriptMessage>*` | `SendScriptMessage` の積み先と配達の作業領域。両方非 null のときだけ配る |
| `uiEventWarned` | `std::set<uint64_t>*` | UIEvents の WARN を 1 要素 1 回にする記憶。sim 状態ではない |
| `audioSystem` / `audioSources` / `soundLibrary` / `audioScriptRng` / `audioHandleSeq` | ポインタ | 出力レーン。`audioHandleSeq` はシーン遷移で 0 に戻す |
| `pendingScene` / `sceneLoadSerial` / `pendingSaveSlot` / `pendingLoadSlot` / `pendingLoadPersistSlot` | ポインタ | Tick 末のセーフポイントで消費する遅延要求 |
| `prefabLibrary` / `assetsRoot` / `saveDir` | ポインタ | |
| `recorder` / `player` | `ReplayRecorder*` / `ReplayPlayer*` | 記録と照合。再シムでは両方 null |
| `netLockstep` | `bool` | ネットのセッション中。C# レーンを止め、LoadGame を禁止する |
| `resim` | `bool` | 再シム中。外へ出す側（オーディオ、セーブ）と巻き戻せない側（C#）を止める |
| `prevWorld` / `lastTickSimulated` / `exitCode` | ポインタ | 呼び出し側の観測点 |

★ `resim` は入力側（LoadGame / LoadScene）を抑止しない。抑止すると元の Tick 列と違う世界になり、必ずハッシュが割れる（コメント）。

### 4.1 ゲートの写し `TickGates`

`GatesOf(ts)` は `netLockstep`、`resim`、`hasRecorder`、`hasPlayer` の 4 つを写す。`IsNetSessionGates(g)` は `netLockstep && !resim && !hasRecorder && hasPlayer` を返し、専用サーバのクライアント（`EngineLoop`）とサーバのセッション（`HeadlessSim`）の両方がこの値になることを確かめる。`NetLockstepBoundary(netRole)` は `netRole != 0` を返す 1 本の関数で、片方だけ立て忘れると LoadGame が片側でだけセーブを読んで 2 者のワールドが割れる（コメント）。

## 5. アルゴリズム: `TimeControl` の Tick ゲート

ポーズとタイムスケールは dt を縮めるのではなく、「この Tick でゲート対象のシステムを進めるか」で表す（`GameFlow.h`）。dt を触ると、固定 Tick 時刻の前提が全システムで壊れるため。

### 5.1 メンバー

| メンバー | 型 | 意味 |
|---|---|---|
| `paused` | `bool` | 真でゲート対象を止める |
| `scalePercent` | `int32_t` | 100 = 等速、50 = 半速。有効域 0〜100 |
| `accum` | `int32_t` | スケールの蓄積（0〜99） |
| `freezeTicks` | `int32_t` | 残りのヒットストップ Tick |
| `slowPercent` | `int32_t` | 時限スローの速さ（0〜100） |
| `slowHoldTicks` | `int32_t` | `slowPercent` を保つ残り Tick |
| `slowRecoverTicks` / `slowRecoverLeft` | `int32_t` | 100% へ戻る全 Tick 数と残り |
| `slowRecoverEase` | `int32_t` | 戻り方（`MYE_EASE_*`） |

全フィールドがワールドハッシュの対象。手触りの 6 欄は `HasFeelEffect()` が真のときだけハッシュに畳む。既定値の間は M94 以前の録画とハッシュ列が 1 ビットも変わらない。

### 5.2 `Advance()` の流れ

```mermaid
flowchart TB
    A{"paused"} -->|"真"| F1["false を返す<br>何も進めない"]
    A -->|"偽"| B{"freezeTicks > 0"}
    B -->|"真"| F2["freezeTicks を 1 減らす<br>false を返す"]
    B -->|"偽"| C["scale = min(scalePercent, CurrentSlowPercent)"]
    C --> D["スローの残りを 1 減らす<br>終わったら既定値へ戻す"]
    D --> E["accum += scale"]
    E --> G{"accum >= 100"}
    G -->|"真"| T["accum -= 100<br>true を返す"]
    G -->|"偽"| F3["false を返す"]
```

整数の蓄積なので、速さ $s$ % のとき長い区間で $s/100$ の割合の Tick だけが進む。浮動小数点を使わないので Debug と Release で結果が一致する。

時限スローの戻りの区間では、戻りの $k$ 本目（$k = 1..R$）の速さを次の式で決める。

$$
\text{pct} = \text{slowPercent} + (100 - \text{slowPercent}) \cdot \text{MyeEase}\left(\text{ease},\ \frac{k}{R}\right)
$$

結果は四捨五入して 0〜100 に収める。

要求の規則:

- `RequestFreeze(ticks)`: 残りと比べて長い方を残す。足し算はしない（連打で止まり続けない）。上限 `kMaxFeelTimeTicks`。
- `RequestSlow(...)`: 今のスローより遅いものが勝つ。同じ速さなら残りが長いものが勝つ。

★ `Advance()` は `accum` とスローの残りを進める副作用があるので、sim が走る Tick に 1 回だけ呼ぶ。`RunOneTick` は `ctx.simulateScripts && scene.Time().Advance()` の形で呼ぶので、編集中の Tick では呼ばれない。

### 5.3 ゲートの対象

コメントによると、ゲート対象は音響（3.4）、アニメ（3.5）、物理（3.6、CharacterController を含む）、衝突・粒子・トレイル（4）。スクリプト層、Transform、構造変更の適用、入力、ハッシュ、シーン遷移は常に実行する。表 §3 の「ゲート」列がコードの実際の条件である。

## 6. C# レーンの門

```cpp
const bool runManaged = ctx.simulateScripts && managedHost.IsReady()
    && !Recording() && !Verifying() && !Networked() && !ts.resim;
```

C# の状態はスナップショットに入らず巻き戻らないので、記録・検証・ネット・再シム中は走らせない。`Recording()` と `Verifying()` はラムダで毎回引き直す。記録は最終 Tick の途中で `Finish()` して `IsActive()` が落ちるので、Tick 頭の値で判定すると挙動が変わる（★コメント）。

## 7. `ResetSimCarryState`

世界を作り直した直後に、エンジン側に持ち越している sim 状態を捨てる。呼び出し元は 2 か所（Grep で確認）: `RunOneTick` のシーン遷移と、`EngineLoop::Run` の Play セッション開始。片方だけに追加すると、追加し忘れた側でだけ前の世界の状態が残る（`TickRunner.h` のコメント）。

捨てるもの: `collisionSystem->Reset()`、`particleSystem->ResetParticles()`、`xpbd->Reset()`、`acoustic->Reset()`、`scene.UI().Clear()`、`scene.Time().ClearFeelEffects()`、`scene.Feel().Clear()`、`scene.InputBuffer().Clear()`、`scene.Disturbance().Clear()`、`agentSystem`・`navSystem`・`behaviorTree`・`tilemap` の `Reset()`、`vfxRenderer->Reset()`、`partFollowSystem->Reset()`、`twoBoneIkSystem->Reset()`、`fractureSystem->Reset()`。

含めないもの: スクリプトの Start 済み記録、Compute バッファ、音、RNG、Tick 番号。契機ごとに扱いが違うため。★ `collisionSystem` の前 Tick の接触ペアは entity の index だけで持つので、残すと同じ index で作り直した世界で最初から重なっているペアの Enter が出ない。

## 8. その他の関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `SpawnEffectRequest(scene, prefabLibrary, assetsRoot, req)` | 1 件の生成要求 → `prefabHash` があればそのキー、無ければ `prefabKey` を解決してプレハブを生成 → ルートの fileId（見つからなければ WARN して 0） | `RunOneTick` の Tick 末 |
| `BuildClipEventImpulse(world, ev, out)` | Disturb 種のアニメイベント → 位置は `ev.pos`、向きはコントローラのエンティティの前 Tick の `WorldMatrix` の回転で回して正規化 → `FieldImpulse` | フェーズ 3.5 |
| `DeliverScriptMessages`（ファイル内 static） | キュー → `batch` と swap して配る。配達中に積まれた分は次の巡へ。最大 8 巡、超えた分は WARN して捨てる | フェーズ 3 の後と LateUpdate の後 |
| `QueueUiEvents`（ファイル内 static） | UI の発火 → `ScriptMessage` として `messageQueue` へ。上限 `kScriptMessageQueueMax` | フェーズ 3 の前 |
| `CapturePrevWorld`（無名名前空間） | World → `WorldMatrixComponent` を entity index 添字の配列へ写す | Tick 頭 |

## 9. 前提と落とし穴

- **`Start()` の中では空間クエリが効かない。** `Start()` はフェーズ 3、`TransformSystem` はフェーズ 4 なので、シーンロード直後の最初の Tick では `WorldMatrixComponent` が未確定である（engine_spec.md §5.3）。
- **接触列は物理の後でしか読めない。** 接触列は `SimSnapshot` に入らない使い回しのバッファなので、物理より前に前 Tick の列が読めると、復元やロールバック後の再シムでハッシュが割れる。Tick 頭で null にし、物理の直後に繋ぎ直す。ポーズ中は常に「接触なし」。
- **音響と知覚は前 Tick の接触を読む。** 意図的な 1 Tick 遅延。
- **エフェクトの生成は検証中も行う。** 生成結果は同じ Tick のハッシュに含まれる sim 状態だから。
- **オーディオの再生ハンドルは Tick 内で採番する。** 採番を `AudioSystem` 側に置くと、記録・検証中だけ番号が進まず、スクリプトが受け取る値がリプレイで食い違う（`EngineLoop.cpp` のコメント）。
- **シーン遷移では RNG を `0x4D794531` で再シードする。** 記録・検証とも同じ Tick に同じ状態で新シーンが始まる。

## 10. 仕様との差

engine_spec.md §5.3 の Tick の一覧は、次の点で実装と一致しない（実装を正とする）。

- 3.4 の後に 3.4a（知覚）、3.4a2（BT）、3.4b（ナビメッシュ、2D グリッド）が入っている。仕様は「3.4 Acoustic propagation, then agent AI」までしか書いていない。
- フェーズ 4 は仕様では「SpringFollow → Transform → collision → particles」だが、実装は collision の後に破断（`fractureSystem`）とかき乱しフィールド（`DisturbanceStep`）、particles の後にトレイルがある。
- スクリプト間メッセージの配達（2 回）、BT イベントの配達、エフェクトの生成、フェーズ 7 直後の `Sweep` / `ReleaseDeadOwners` / `ApplyDeferredLocals` が仕様の一覧に無い。

## 11. 関連

- [フレームループ.md](フレームループ.md)、[HeadlessSimとSimInit.md](HeadlessSimとSimInit.md)
- [Replay](../Replay/README.md)（`HashWorld`、`SimSources`、`ReplayRecorder`）
- [Core/Ecs の World.md](../../Core/Ecs/World.md)（`ApplyStructuralChanges`）
- [Script](../Script/README.md)（`ScriptHost::RunStartAndUpdate`）
