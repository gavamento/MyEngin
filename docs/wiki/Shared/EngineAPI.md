# EngineAPI.h (関数テーブル)

| 項目 | 内容 |
|---|---|
| 対象ソース | [`EngineAPI.h`](../../../src/Shared/EngineAPI.h)、[`MathPod.h`](../../../src/Shared/MathPod.h) |
| 層 | Shared |
| 関連する仕様 | [engine_spec.md](../../../engine_spec.md) §8.4、[history/api-scripting-tools.md](../../history/api-scripting-tools.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

`MyeEngineApi` はエンジンの機能をスクリプトへ渡す関数ポインタの表である。先頭に `version` と `engine` があり、その後に 212 個のスロットが並ぶ。`engine` は各関数の第 1 引数に渡す。

C# 側は並び順で対応する。順序やシグネチャを変えると、別の関数を呼ぶことになる。追加手順は [README](README.md) の 6.3 にある。

表は `BuildEngineApi` ([`EngineApiTable.cpp`](../../../src/Engine/Engine/Script/EngineApiTable.cpp)) が埋める。全体図と流れは [README](README.md) にある。

### 共通の約束

- `int` を返す操作は、多くが 1 = 成功、0 = 失敗。例外は各表に書く。
- 配列を返す検索は、呼び出し側がバッファを確保する。戻り値は**切り捨て前の総数**である。
- 名前の指定には、多くの場所で FNV-1a 64bit ハッシュ (`MyeNameHash`) を使う。
- 「C# 拒否」は、C# レーン (`CallerKind::CSharp`) からの呼び出しを失敗にすることを表す。
- 「出力レーン」は、要求を書くだけで sim 状態に残らない処理を表す。

## 2. POD 型

### 2.1 `MathPod.h`

| 型 | 中身 |
|---|---|
| `MyeVec2` / `MyeVec3` / `MyeVec4` | `float` の 2 / 3 / 4 成分 |
| `MyeQuat` | 4 成分。`w` の既定値は 1 |
| `MyeColor` | 既定値は (1,1,1,1) |
| `MyeEntityId` | `index` (既定 `0xFFFFFFFF`)、`generation` (既定 0)。`MyeEntityIdIsNull` で無効を判定 |

### 2.2 `EngineAPI.h` の型

| 型 | 主な中身 |
|---|---|
| `MyeUpdateContext` | `dt`、`tickIndex`、`self`、`api` |
| `MyeRaycastHit` | `entity`、`point`、`normal`、`distance` |
| `MyeContactInfo` | `other`、`point`、`normal` (相手 → 自分)、`impulse` [N·s] |
| `MyeUIRect` | 解決済みのキャンバス矩形 |
| `MyeFieldImpulse` (52 バイト) | `pos`、`dir`、`radius`、`speed`、`coneDeg`、`densityDelta`、`trailDepth`、`ripple`、`shape` |
| `MyeFieldSample` (32 バイト) | かき乱しフィールドの読み取り値 |
| `MyeNetSystemEvent` | `eventSeq`、`playerId`、`kind` (1 Join / 2 Leave / 3 Rejoin / 4 Release)、`lane` |
| `MyeNavAgentState` | `status`: 0 Idle / 1 Moving / 2 Arrived / 3 NoPath / 4 OnLink / 5 Inactive / 6 Stuck |
| `MyeNavPath` (4112 バイト)、`MyeNavRaycastHit` | 経路 (ポリゴンと角は最大 256) と、ナビメッシュ上の直線判定 |
| `MyePercept` (64 バイト) | 知覚した相手 1 件 |
| `MyeBbType` / `MyeBbValue` / `MyeBtEventPayload` / `MyeBtEvent` | ビヘイビアツリーのブラックボードとイベント |
| `MyeAnimatorParamType` / `MyeAnimatorParam` / `MyeAnimatorState` | 型は INT 0 / FLOAT 1 / BOOL 2 / TRIGGER 3 |
| `MyeKernelBuffer` | `data`、`count`、`stride` |
| `MyeKernelRangeFn` | `(params, bufs, bufCount, begin, end)` を受ける範囲実行の関数型 |
| `MyeKernelArg` / `MyeKernelDesc` / `MyeComputeDecl` | カーネルの引数・本体・スクリプトごとの宣言 |

サイズは `EngineAPI.h` と `EngineApiTable.cpp` の `static_assert` が固定している。

### 2.3 定数

| 定数 | 値 |
|---|---|
| ログレベル | TRACE 0 / INFO 1 / WARN 2 / ERROR 3 |
| `MyePadButton` | XInput と同じ値 (例: DPAD_UP `0x0001`、A `0x1000`、Y `0x8000`) |
| `MYE_ONLINE_MEMBER_*` | OWNER 1 / LOCAL 2 / SPEAKING 4 / MUTED 8 |
| `MYE_PERSIST_MAX_BLOB` | 65536 バイト |
| `MYE_COMPUTE_BUFFER_*` | STRUCTURED `0x01` / UAV `0x02` |
| `MYE_NAV_PATH_MAX_POLYS` / `CORNERS` | 256 |
| ウィンドウモード | 0 ウィンドウ / 1 ボーダーレス |

## 3. スロット一覧

`#` は表の先頭からの番号 (1 始まり) で、`version` と `engine` は数えない。版は追加された `MYE_API_VERSION`。

### 3.1 基本・入力・エンティティ

| # | 版 | スロット | 内容 |
|---|---|---|---|
| 1 | ～2 | `Log` | ログ出力 |
| 2–4 | ～2 | `KeyDown`、`MouseButton`、`MousePos` | 現在 Tick の入力スナップショット。`MousePos` はクライアント実 px |
| 5–9 | ～2 | `CreateGameObject`、`DestroyGameObject`、`IsAlive`、`FindByName`、`SetParent` | 破棄は Tick 末に適用 |
| 10–15 | ～2 | `GetLocalPosition` / `Set`、`GetLocalRotation` / `Set`、`GetLocalScale` / `Set` | ローカル変換 |
| 16–17 | ～2 | `RandomFloat01`、`RandomRange` | エンジン管理の決定的な乱数 |
| 18–19 | 2 | `AddComponentByName`、`SetMeshRenderer` | 登録名・アセットキーで指定 |
| 20–23 | 3 | `PadConnected`、`PadButton`、`PadSticks`、`PadTriggers` | パッド 0。入力スナップショット由来 |

版の「～2」は、版の履歴コメント (v3 以降) より前からあるスロットを指す。

### 3.2 物理・空間検索・キャラクター

| # | 版 | スロット | 内容 |
|---|---|---|---|
| 24 | 3 | `Raycast` | 最近ヒット 1 件 |
| 28–32 | 4 | `AddForce`、`AddImpulse`、`AddTorque`、`GetVelocity`、`SetVelocity` | `AddForce` は 1 Tick 分の加速 (dv = F/m · fixedDt) を即時適用。kinematic には 0 |
| 33–35 | 4 | `OverlapSphere`、`OverlapBox`、`SphereCast` | 結果は entity の index 昇順。トリガーも対象 |
| 36–39 | 5 | `CharacterMove`、`CharacterJump`、`CharacterIsGrounded`、`CharacterGetVelocity` | `CharacterJump` は接地を調べない。呼ぶ側が確かめる |
| 55–57 | 7 | `RaycastMasked`、`OverlapSphereMasked`、`SphereCastMasked` | `mask` のビット = レイヤー |
| 97 | 14 | `AddForceAtPosition` | 作用点付きの力。回転も同時に入る |
| 98 | 14 | `GetContactInfo` | OnCollisionEnter / Stay と LateUpdate だけで値が返る |
| 99–100 | 14 | `SampleWind`、`SampleTerrainHeight` | 風速と、衝突に使う地形の高さ・法線 |
| 101–102 | 14 | `WakeRigidbody`、`IsSleeping` | 力や速度を触る API は自動で起こす |

空間検索は最初の Tick の `Start` では当たらない。`Start` は Tick のフェーズ 3 で、`TransformSystem` はその後だからである。描画前に Tick が回る `Runtime.exe` でだけ症状が出る。検索は `Update` に置く。

### 3.3 シーン・コンポーネント・汎用アクセス

| # | 版 | スロット | 内容 |
|---|---|---|---|
| 27 | 3 | `LoadScene` | Tick 末に遅延ロード |
| 44 | 6 | `PlayEffect` | prefab を Tick 末に生成。戻り値なし |
| 45–46 | 7 | `Instantiate`、`FindByFileId` | `Instantiate` は fileId を予約して返す。次の Tick 以降に解決 |
| 69–71 | 9/10 | `FindPart`、`FindPartsByTag`、`RaycastParts` | 部位 (ソケット) の検索。`RaycastParts` は v10 |
| 72–73 | 11 | `GetComponentField`、`SetComponentField` | 名前ハッシュでフィールドを値コピー |
| 95–96 | 14 | `RemoveComponentByName`、`HasComponentByName` | 付け外しは Tick 末に適用 ([ADR-005](../../adr/ADR-005-fixed-tick-per-tick-structural.md))。基本 4 型は外せない |
| 111 | 17 | `GetSceneName` | パスでなく名前を返す (チェックアウト先に依存しない) |
| 115–118 | 20 | `TagIndex`、`HasTag`、`SetTag`、`FindEntitiesWithTag` | タグ番号 0..63 |
| 126 | 22 | `ApplyFractureDamage` | 呼んだ時点で damage に書く |

`GetComponentField` と `SetComponentField` は非対称である。`kComponentNoHash` のコンポーネントは、Get が常に 0 を返し、Set は通る。NoHash の値を sim が読むと、リプレイで違う結果になるためである。

`HasComponentByName` は「この Tick の頭の状態」を答える。付けた直後は 0、外した直後は 1 になる。

### 3.4 エフェクト・アニメーション・描画

| # | 版 | スロット | 内容 |
|---|---|---|---|
| 40 | 5 | `SetTextMeshText` | TextMesh の文字列 |
| 41–43 | 6 | `EmitterBurst`、`SetEmitterPlaying`、`RestartEffect` | パーティクルと Effect の制御 |
| 47–48 | 7 | `SetAnimatorParam`、`GetAnimatorParam` | index 0..15。型を見ないビット列 |
| 54 | 7 | `DebugDrawLine` | 描画専用 |
| 157 | 27 | `AnimatorPlay` | ステート名ハッシュへ強制遷移 |
| 159–164 | 28 | `AnimatorSetFloat` / `Int` / `Bool` / `Trigger`、`AnimatorGetParam`、`AnimatorGetState` | 型付きパラメータ。宣言と型が違う Set は 0 |
| 189–190 | 32 | `AnimatorSetPause`、`AnimatorGetPause` | アニメの一時停止 |
| 204–209 | 37 | `SetCameraFxFloat`、`SetCameraFxVector`、`ClearCameraFxProperty`、`ClearCameraFxPass`、`ClearCameraFxOverrides`、`WasCameraFxPassDrawn` | カメラごとの fxstack パス上書き |

### 3.5 UI・入力アクション・ゲームフロー

| # | 版 | スロット | 内容 |
|---|---|---|---|
| 49–53 | 7 | `SetUIText`、`SetUIFill`、`SetUIColor`、`SetUIFocused`、`UIFocusNav` | 動的 UI。`SetUIFocused` は `UISetFocused` へ委譲 |
| 74 | 12 | `GetMouseWheel` | 累積値 (120 単位) |
| 75–78 | 12 | `SetUIRect`、`SetUILayout`、`SetUITexture`、`UIHitTest` | `SetUIRect` の負の w/h は現値維持。C# には UI の位置を書く糖衣がない |
| 79–80 | 12 | `GetActionState`、`GetAxisValue` | `actions.json` の名前ハッシュ。bit0 held / 1 pressed / 2 released |
| 81–82 | 12 | `SetTimeControl`、`GetTimeControl` | ポーズと 0..100% の時間倍率。sim 状態 |
| 93–94 | 13 | `GetActionForPlayer`、`GetAxisForPlayer` | レーン指定。範囲外は 0 (レーン 0 へ落とさない) |
| 103–104 | 15 | `GetMouseDelta`、`SetCursorMode` | 生マウスの差分。カーソルロックは出力レーン |
| 105–109 | 16 | `UIButtonState`、`UIGetFocused`、`UISetFocused`、`MouseCanvasPos`、`GetUIRect` | 判定はエンジンが持つ。bit0 hovered / 1 pressed / 2 clicked / 3 focused |
| 203 | 36 | `GetMouseDeltaFor` | レーン別のマウス差分 |
| 210–212 | 38 | `GetInputText`、`SetInputText`、`UIEditingInput` | InputField。`SetInputText` は C# 拒否 |

`SetTimeControl` が止めるのはアニメ・物理・衝突・パーティクルである。入力・UI・スクリプトは動き続けるので、ポーズはスクリプトから解除できる。

### 3.6 永続化・出力・実行環境

| # | 版 | スロット | 内容 |
|---|---|---|---|
| 83–84 | 12 | `PersistSet`、`PersistGet` | シーンをまたぐ KV。`WorldHash` の対象。不在の Get は -1 |
| 85–86 | 12 | `SaveGame`、`LoadGame` | Tick 末に処理。`LoadGame` は record/verify 中は何もせず WARN |
| 87 | 12 | `SetPadVibration` | 出力レーン |
| 110 | 16 | `LoadPersist` | セーブから PersistStore だけを読む。record/verify/ネット中は何もしない |
| 112 | 18 | `IsDevelopmentRun` | エディタ等は 1、配布物は 0。sim 状態ではない |
| 113–114 | 19 | `SetWindowMode`、`GetWindowMode` | 出力レーン。戻り値を登録フィールドに書かない |

### 3.7 オーディオ (v3 と v8)

| # | 版 | スロット | 内容 |
|---|---|---|---|
| 25 | 3 | `PlaySound` | voice ハンドル (0 = 失敗) |
| 26 | 3 | `StopSound` | 非推奨。何もしない。`StopVoice` を使う |
| 58–62 | 8 | `PlaySound2`、`PlaySoundAt`、`StopVoice`、`SetVoiceVolume`、`SetVoicePitch` | ハンドルは呼び出し時に予約する単調増加値 |
| 63–68 | 8 | `PlayAudioSource`、`StopAudioSource`、`SetBusVolume`、`PlayMusic`、`StopMusic`、`SetListenerEntity` | BGM はフェード付き |

オーディオは書き込み専用である。再生位置や再生中かを返す API は追加しない。実時間とデバイスに依存する値を sim が読むと、リプレイが壊れるためである。

### 3.8 ネット・オンライン

| # | 版 | スロット | 内容 |
|---|---|---|---|
| 88–92 | 13 | `NetIsConnected`、`NetLocalPlayer`、`NetPlayerCount`、`NetPingMs`、`NetRollbackCount` | **表示用**。機種依存なので sim に書かない |
| 127–131 | 23 | `NetLaneMask`、`NetLaneState`、`NetLanePlayerId`、`NetSystemEventCount`、`NetGetSystemEvent` | 確定入力から作る sim 状態。`Update` で読んで sim に使える。状態は 0 Empty / 1 Connected / 2 Reserved |
| 175–178 | 30 | `OnlineMemberCount`、`OnlineMemberName`、`OnlineMemberFlags`、`OnlineJoinCode` | ロビー情報。表示専用 |

### 3.9 NavMesh・知覚・ビヘイビアツリー

| # | 版 | スロット | 内容 |
|---|---|---|---|
| 132–139 | 24 | `NavSetDestination`、`NavStop`、`NavGetAgentState`、`NavFindPath`、`NavSamplePosition`、`NavRaycast`、`NavFindRandomPoint`、`NavCompleteLink` | `NavFindRandomPoint` は World の乱数を使う |
| 140–144 | 25 | `PerceptionReportNoise`、`PerceptionReportDamage`、`PerceptionGetCount`、`PerceptionGet`、`PerceptionCanSee` | `Update` が読むのは前の Tick の知覚結果 |
| 145–151 | 26 | `NavWarp`、`NavCalculatePath`、`NavSetPath`、`NavFindPathFiltered`、`NavSamplePositionFiltered`、`NavRaycastFiltered`、`NavFindRandomPointFiltered` | 引数を足さず別スロットにした (既存の引数は変えない規則) |
| 152–156 | 27 | `BtGetBlackboard`、`BtSetBlackboard`、`BtSendEvent`、`BtEventCount`、`BtGetEvent` | イベントは次の Tick の頭に配る。待ち行列の上限は 256 |
| 158 | 27 | `BtRestart` | 木を Abort して根からやり直す。ブラックボードは残る |

### 3.10 Compute

| # | 版 | スロット | 内容 |
|---|---|---|---|
| 119–125 | 21 | `CreateComputeBuffer`、`ReleaseComputeBuffer`、`SetComputeBuffer`、`SetComputeFloat`、`SetComputeFloat4`、`SetComputeTextureFromAsset`、`DispatchCompute` | GPU シェーダを直接 Dispatch する。結果を sim に戻さない |
| 165–172 | 29 | `ComputeCreateBuffer`、`ComputeReleaseBuffer`、`ComputeWriteBuffer`、`ComputeReadBuffer`、`ComputeForEach`、`ComputeJobStatus`、`ComputeJobTarget`、`ComputeJobWait` | `Compute.ForEach`。v21 とはハンドルもストアも別 |
| 173–174 | 29 | `ComputeRegisterManagedKernels`、`ComputeSetManagedDeclarations` | C# のカーネル表と宣言表を入れ替える。C# レーンだけが呼べる |

v29 の値:

| 対象 | 値 |
|---|---|
| バッファ種別 `kind` | 0 State (CPU、ハッシュとスナップショットの対象) / 1 Fx (GPU 可、sim の分岐に使わない) |
| `ComputeForEach` の戻り値 | 0 失敗 / 1 CPU で完了 / 2 再シムで省略 / `0x100` 以上は GPU の非同期ジョブ |
| `ComputeJobStatus` | 0 Done / 1 Pending / 2 Failed / 3 Skipped |
| `ComputeJobTarget` | 0 None / 1 Cpu / 2 Gpu |

`ComputeForEach` は、`COMPUTE_KERNELS` などで宣言したカーネルだけを実行する。宣言がないカーネルや、スクリプトのコールバックの外からの呼び出しは 0 を返す。

### 3.11 2D (v31) と部位ボリューム (v32)

| # | 版 | スロット | 内容 |
|---|---|---|---|
| 179–180 | 31 | `OverlapBoxMasked`、`BoxCast` | `BoxCast` は箱の 27 点から撃つ Raycast の近似。すり抜けがあり得る |
| 181 | 31 | `SpriteByName` | スプライト名からアセット ID |
| 182–188 | 31 | `TilemapGetCell`、`TilemapSetCell`、`TilemapFillRect`、`TilemapDamageCell`、`TilemapWorldToCell`、`TilemapCellToWorld`、`TilemapGetBounds` | `FillRect` の上限は 262144 セル。`DamageCell` は -1 対象外 / 0 無傷 / 1 損傷 / 2 破壊 |
| 191–193 | 32 | `OverlapSphereParts`、`SphereCastParts`、`OverlapCapsuleParts` | 部位ボリュームへの重なりと掃引 |

タイルのセル値: ビット 0–15 がタイル id、16 flipX、17 flipY、18–19 回転、24–31 損傷。

### 3.12 メッセージ・手触り・フィールド (v33〜v35)

| # | 版 | スロット | 内容 |
|---|---|---|---|
| 194 | 33 | `SendScriptMessage` | 同じ Tick のフェーズ 3 とフェーズ 5 の後に配達。最大 8 回繰り返し、1 Tick の上限 4096。C# 拒否 |
| 195–198 | 34 | `PlayFeel`、`PlayFeelDesc`、`StopFeel`、`ConsumeAction` | ハッシュ対象の状態を書く。C# 拒否 |
| 199 | 34 | `IsSimStepping` | この Tick で物理などが進むか |
| 200 | 34 | `SetFeelOutputScale` | 出力レーン。C# からも呼べる |
| 201 | 35 | `FieldAddImpulse` | 待ち行列の上限 256。フェーズ 4 で消費。C# 拒否 |
| 202 | 35 | `FieldSample` | かき乱しフィールドの読み取り |

## 4. 前提と落とし穴

- 文字列引数は呼び出し中だけ有効。受け側が残すならコピーする。
- 表の中のブロックコメントの版番号は、統合前の番号が残る箇所がある (例: 手触りのブロックは「v31」、版の履歴では v34)。本ページは版の履歴コメントに合わせた。
- 一部のスロット (`GetSceneName`、ウィンドウモード、Net のレーン系など) には、C# の糖衣がない。`Interop.cs` は位置を保つために宣言する。

## 5. テスト

[README](README.md) の 9 章にまとめた。

## 6. 関連

- [ScriptAPI.md](ScriptAPI.md): C++ の糖衣
- [Scripting/Interop.md](../Scripting/Interop.md): C# の写し
- [Engine/Script の解説](../Engine/Engine/Script/README.md): 各スロットの実装側
