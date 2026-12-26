# EngineConfig — 起動設定の全項目

| 項目 | 内容 |
|---|---|
| 対象ソース | [`EngineLoop.h`](../../../../../src/Engine/Engine/Loop/EngineLoop.h) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §5、§11.3 |
| 確認したコミット | `2863e97` |

## 1. 役割

`EngineConfig` は `EngineLoop::Run` へ渡す起動設定の構造体。Editor、Runtime、Server の各 `main` がコマンドライン引数を読んで埋める。ここにある値はすべて既定値を宣言時に持つ（AGENTS.md §4.3 の「変数は宣言時に初期化する」）。

`netRole` と `crashTest` が型ではなく `int` なのは、`Engine/Net` や `Platform` の型を持ち込まないため（コメント）。

## 2. 分類の全体図

```mermaid
flowchart LR
    C["EngineConfig"] --> W["ウィンドウと起動"]
    C --> R["描画と検証用の描画"]
    C --> S["sim の切り分け<br>useJobs / useSimCache / useCookCache"]
    C --> A["オーディオと音響"]
    C --> P["プロジェクトと実行の種類"]
    C --> RP["リプレイ・ハッシュ・プローブ"]
    C --> N["ネットとオンライン"]
    C --> CR["クラッシュとデバイス消失"]
```

## 3. 全項目

### 3.1 ウィンドウ・起動

| フィールド | 型 | 既定値 | 意味 |
|---|---|---|---|
| `title` | `std::wstring` | `L"MyEngine"` | ウィンドウのタイトル |
| `width` / `height` | `int` | 1600 / 900 | クライアント領域の大きさ |
| `maxFrames` | `int64_t` | -1 | 正の値ならそのフレーム数で自動終了（スモークテスト、CI） |
| `enableImGui` | `bool` | true | false = エディタ UI なし（Runtime） |
| `startHidden` | `bool` | false | 作成直後は非表示。最初の Present の後に Show（エディタのスプラッシュ） |
| `startupObserver` | `IStartupObserver*` | nullptr | 起動段階の通知先 |
| `vsync` | `bool` | true | 垂直同期 |
| `maxFps` | `int` | -1 | -1 = `project_settings.json` の `rendering.maxFps`、0 = 上限なし、N = N fps。垂直同期なし・撮影・`--frames` では効かない |
| `clearColor` | `float[4]` | {0.08, 0.09, 0.11, 1} | 背景のクリア色 |
| `renderSceneToBackbuffer` | `bool` | true | true = バックバッファへ直接描く。false = `OnRenderViews` に委ねる（エディタ） |
| `applyWindowMode` | `bool` | false | Runtime だけが立てる。`<saveDir>\display.json` で開き、スクリプトの `SetWindowMode` で切り替えて保存 |

### 3.2 撮影・計測

| フィールド | 型 | 既定値 | 意味 |
|---|---|---|---|
| `screenshotPath` | `std::wstring` | 空 | 空でなければ `screenshotFrame` で PNG を保存 |
| `screenshotFrame` | `int64_t` | 60 | 撮影フレーム |
| `screenshotEvery` | `int64_t` | 0 | 正なら N フレームごとに連番保存 |
| `renderStatsDumpPath` | `std::wstring` | 空 | M90a。ビュー別の描画統計と GPU 時間を JSON で書いて終了 |
| `debugDrawLogPath` | `std::wstring` | 空 | M93e。`DebugDrawLine` を Tick ごとに 1 行 `tick ax ay az bx by bz rrggbbaa` で追記 |
| `shotRealtime` | `bool` | false | M52c。撮影時は dt を固定 Tick 幅にする（フレーム番号 = Tick 番号）。true で実時間へ戻す |
| `fontEmbedded` | `bool` | false | フォントを内蔵 8x8 ASCII に固定（golden を機体の TTF から切り離す） |
| `IsCaptureRun()` | 関数 | | `screenshotPath` か `renderStatsDumpPath` が空でない |

### 3.3 ポストプロセス・描画機能

| フィールド | 型 | 既定値 | 意味 |
|---|---|---|---|
| `postFx` | `bool` | true | M16。false で HDR 配管をバイパス |
| `postFxTonemap` | `int` | 1 | 0 = passthrough、1 = ACES、2 = Reinhard |
| `postFxExposure` | `float` | 1.0 | 露出 |
| `postFxBloom` / `postFxBloomThreshold` / `postFxBloomIntensity` | `bool` / `float` / `float` | true / 1.0 / 0.6 | ブルーム |
| `postFxFxaa` | `bool` | true | FXAA |
| `postFxMotionBlur` | `float` | 0 | M55e。シーンカメラの `CameraPostFx` が勝つ |
| `postFxTaa` | `bool` | false | M55d。Deferred のみ |
| `ssr` | `bool` | false | M56d。Deferred のみ。on で HZB も組む |
| `rtDebugMode` | `int` | 0 | M46b。0 = off、1 = BVH ヒートマップ … 8 = 推定分散 |
| `velocityDebug` | `int` | 0 | M55c。velocity バッファの可視化 |
| `hzbDebug` / `hzbDebugMax` | `int` / `bool` | 0 / false | M56c。HZB の可視化 |
| `occlusionCulling` | `bool` | true | GPU オクルージョンカリング（`--no-occlusion`） |
| `cullingCli` | `CullingCliOverrides` | | 視錐台・距離・画面サイズのカリングの上書き |
| `cullFreezeFrame` | `int64_t` | -1 | このフレームでカリング用カメラを固定 |
| `cullDebug` | `bool` | false | 落とした物の枠を理由別の色で重ねる |
| `lodBias` / `lodForce` | `float` / `int` | 1.0 / -1 | メッシュ LOD の調整と固定 |
| `animUro` | `bool` | true | アニメの距離間引き。描画専用 |
| `renderBenchCutFrame` | `int64_t` | -1 | 以降、描画側でカメラを切り替える（sim には触れない） |
| `probeBake` / `probeBakePos` / `probeBakeFrame` / `probeBakePng` | | false / {0,3,8} / 3 / 空 | M56e。反射プローブを 1 回焼いて 6 面を PNG に。★自動ベイクにしない |
| `probeBakeAll` | `bool` | false | M56f。全 `ReflectionProbeComponent` を焼く。★スクショ保存の後に走る |
| `rtTemporal` / `rtFreezeSeed` / `rtAnimSeed` | `bool` | true / false / false | M46d。テンポラル蓄積と乱数列の固定 |
| `rtSvgf` | `bool` | true | M46e。SVGF |
| `rtGi` | `bool` | false | M46f。off なら BVH を作らない |
| `rtReceiverTagsSet` / `rtReceiverTagMask` / `rtSceneTagsSet` / `rtSceneTagMask` | | false / 0 / false / 0 | RT の ON 規則の CLI 上書き。設定へ書き戻さない |
| `rtShadow` / `rtRefl` | `bool` | false | M46g / M46h |
| `rtRestir` / `rtRestirSpatial` / `rtRestirVisRay` | `bool` | false | M67d / M67f |
| `rtClassOverride` | `int` | -1 | M67f。全インスタンスの ReflectionClass を強制 |
| `froxel` / `froxelTemporal` / `froxelDumpFrame` | | false / true / -1 | M57 フロクセル |
| `particleBackendOverride` | `int` | -1 | -1 = 設定に従う、0 = CPU、1 = GPU。★設定へ書き戻さない |
| `particleCompareOverride` | `int` | -1 | CPU / GPU を並走 |
| `forceWarp` | `bool` | false | M52b。WARP を直接使う。golden は WARP で撮る |
| `useShaderCache` | `bool` | true | `cache\shaders\` を使う |

### 3.4 sim の切り分け

| フィールド | 型 | 既定値 | 意味 |
|---|---|---|---|
| `useJobs` | `bool` | true | M25。false で全並列を直列化 |
| `useSimCache` | `bool` | true | M51a。World クエリキャッシュと fileId 索引。結果はビット同一 |
| `useCookCache` | `bool` | true | M51b。`cache\cooked\`。HeadlessSim は強制的に false |
| `computeForceCpu` | `bool` | false | M91。Fx のカーネルも CPU で |

### 3.5 オーディオ・音響

| フィールド | 型 | 既定値 | 意味 |
|---|---|---|---|
| `audio` | `bool` | true | M45。false で XAudio2 を初期化しない |
| `acousticDumpFrame` | `int` | -1 | M65d。残光ボリュームを読み戻して CPU 側と突き合わせ |
| `acousticFront` | `bool` | true | 解析的な波面の描画 |
| `acousticAudioLogTicks` | `int` | 0 | M68a。voice / shot ごとのログ |
| `modalBackendName` | `std::wstring` | `L"cpu"` | M76e。`d3d11cs` は未実装で WARN して cpu へ縮退 |
| `modalAudioLogTicks` / `modalSyncBake` / `modalWavDumpDir` / `modalFaceProbe` | | 0 / false / 空 / false | M76f。Deep-Modal 衝突音の検証用 |

### 3.6 プロジェクト・実行の種類

| フィールド | 型 | 既定値 | 意味 |
|---|---|---|---|
| `projectRoot` | `std::wstring` | 空 | 空 = `FindAssetsRoot`、非空 = `<projectRoot>\assets` |
| `developmentRun` | `bool` | true | ABI v18 `IsDevelopmentRun`。配布物の Runtime は false |

### 3.7 リプレイ・ハッシュ・プローブ

| フィールド | 型 | 既定値 | 意味 |
|---|---|---|---|
| `replayRecordPath` | `std::wstring` | 空 | 記録モード（`replayTicks` 分記録して終了） |
| `replayVerifyPath` | `std::wstring` | 空 | 検証モード（終了コード 0 / 1） |
| `replayTicks` | `int64_t` | 600 | 記録 Tick 数（60 Hz で 10 秒） |
| `replayEmbedSnapshot` | `bool` | false | M52d。記録開始時の sim 状態を .rep に埋める |
| `replayFast` | `bool` | false | 64 Tick/Frame。記録 + `replayTicks > 0` + 非ネットのときだけ。★バッチ専用 |
| `hashDumpPath` / `hashDumpTick` | | 空 / 0 | M52a。フィールド単位ダンプ |
| `snapshotStress` | `int64_t` | 0 | M52d。N Tick ごとに撮って戻して撮り直す |
| `timeTravelProbeTicks` | `int64_t` | 0 | M52e。シーク → 再シム → ハッシュ一致のプローブ |
| `whatIfProbeTicks` | `int64_t` | 0 | M72b。分岐のプローブ |
| `localPlayers` | `int` | 1 | M52g。入力レーン数 |
| `synthInput` | `bool` | false | レーンごとの合成入力。★無いと全レーン恒常ゼロで配線ミスが隠れる |
| `uiDemoInput` | `bool` | false | M75f。UI デモの入力台本 |

### 3.8 ネット・オンライン

| フィールド | 型 | 既定値 | 意味 |
|---|---|---|---|
| `netRole` | `int` | 0 | 0 = off、1 = host、2 = join、4 = 専用サーバのクライアント（`kNetRoleClient`） |
| `netPort` | `int` | 7777 | `--net-host PORT` |
| `netJoinTarget` | `std::wstring` | 空 | `HOST:PORT` |
| `netPlayers` | `int` | 2 | 人数 |
| `netInputDelay` | `int` | 3 | 入力遅延 Tick。全 peer で一致必須 |
| `netLossPercent` | `int` | 0 | 入力パケットを故意に捨てる |
| `allowGameMismatch` | `bool` | false | M81c。GameLogic.dll の食い違いを WARN に落とす |
| `netPlayerSessionId` / `netPlayerId` | | 空 / 0 | M81e。認証と再接続 |
| `netDropAfterTicks` / `netPokeAfterTicks` | `int64_t` | -1 | 参加から N Tick 後の切断と状態破壊（検証用） |
| `createOnlineService` | 関数ポインタ | nullptr | M93。Runtime だけが入れる（Server に EOS を持ち込まない） |
| `onlineBackendOverride` / `onlineLobbyUi` / `onlineAutoHost` / `onlineAutoJoin` / `onlineJoinCodeOverride` / `onlineServerSceneArgs` | | 空 / true / false / 空 / 空 / 空 | ロビーの検証用設定 |
| `netRollback` | `bool` | true | M52i。予測ロールバック |
| `netHaltOnDesync` | `bool` | true | 割れたら `crash\desync_<tick>\` を出して停止 |
| `netPokeTick` | `int64_t` | -1 | Tick 末に意図的に desync（[Tickのフェーズ.md](Tickのフェーズ.md) §3.9） |

### 3.9 クラッシュ・デバイス消失

| フィールド | 型 | 既定値 | 意味 |
|---|---|---|---|
| `crashHandler` | `bool` | true | M52f。minidump、crash.rep、crash.txt、scene.json |
| `crashHashInterval` | `int64_t` | 60 | CrashRing の照合ハッシュ間隔 |
| `crashTest` / `crashTestTick` | `int` / `int64_t` | 0 / 120 | 意図的なクラッシュ |
| `simulateDeviceLostFrames` | `std::vector<int64_t>` | 空 | M88。昇順のフレーム番号で消失を偽装 |
| `simulateDeviceLostFatal` / `simulateDeviceLostStale` | `bool` | false | 致命経路・参照数ゲート不合格の検証 |
| `simulateDeviceLostAfterJoinTicks` | `int64_t` | -1 | 参加から N Tick 後に 1 回 |
| `simulateDeviceRecoveryDelayMs` | `int` | 0 | 再作成の前で眠る |

関連する定数として、ヘッダは `kExitCodeDeviceLost = 6` を定義する（1 = 失敗、2 = 落とし損ね、4 = desync、5 = プローブ）。

## 4. 落とし穴

- 設定ファイルの上書き系（`particleBackendOverride`、`rt*TagsSet`）は設定へ書き戻さない。撮影 1 回のために開発者の永続設定を変えないため。
- `replayFast` を手動の記録に使うと、ライブ入力は 1 フレーム 1 回しか採らないので、複数 Tick が同じ入力を食う。

## 5. 関連

- [README.md](README.md)、[フレームループ.md](フレームループ.md)
