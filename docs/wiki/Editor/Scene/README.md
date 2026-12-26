# Editor/Scene — 選択、Play 制御、シーン編集の補助

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Scene/`](../../../../src/Editor/Scene/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) 9 章 |
| 確認したコミット | `2863e97` |

## 1. 役割

複数の窓が共有する編集状態と、ImGui に依存しない編集の処理を置く。

- 選択の状態、Play / Pause / Step の制御
- カメラ操縦モードの状態と姿勢の計算
- コンポーネントのコピー、必須コンポーネントの追加、Two Bone IK の自動設定

シーンそのものと保存形式は [Engine/Scene](../../Engine/Engine/Scene/README.md) が受け持つ。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`Selection.h`](../../../../src/Editor/Scene/Selection.h) | 選択状態 |
| [`PlayModeController.h`](../../../../src/Editor/Scene/PlayModeController.h) / [`.cpp`](../../../../src/Editor/Scene/PlayModeController.cpp) | Play / Pause / Step |
| [`CameraPilot.h`](../../../../src/Editor/Scene/CameraPilot.h) / [`.cpp`](../../../../src/Editor/Scene/CameraPilot.cpp) | カメラ操縦 |
| [`CameraPilotSelfTest.h`](../../../../src/Editor/Scene/CameraPilotSelfTest.h) / [`.cpp`](../../../../src/Editor/Scene/CameraPilotSelfTest.cpp) | その回帰テスト |
| [`ComponentClipboard.h`](../../../../src/Editor/Scene/ComponentClipboard.h) / [`.cpp`](../../../../src/Editor/Scene/ComponentClipboard.cpp) | コンポーネントの値のコピー |
| [`ComponentDependencies.h`](../../../../src/Editor/Scene/ComponentDependencies.h) / [`.cpp`](../../../../src/Editor/Scene/ComponentDependencies.cpp) | 必須コンポーネントの同時追加 |
| [`TwoBoneIkAutoSetup.h`](../../../../src/Editor/Scene/TwoBoneIkAutoSetup.h) / [`.cpp`](../../../../src/Editor/Scene/TwoBoneIkAutoSetup.cpp) | IK の手足の自動設定 |

## 3. 全体図

```mermaid
flowchart LR
    App["EditorApp"] --> Sel["Selection"]
    App --> PM["PlayModeController"]
    PM --> Ser["SceneSerializer"]
    PM --> TT["TimeTravel"]
    Ins["InspectorWindow"] --> Clip["ComponentClipboard"]
    Ins --> Dep["AddComponentWithRequirements"]
    Ins --> IK["ApplyTwoBoneIkAutoSetup"]
    Ins --> Pilot["CameraPilotState"]
    SV["SceneViewWindow"] --> Pilot
```

## 4. `Selection`

選択は `EntityID` ではなく fileId で持つ。Undo / Redo、Play / Stop、再ロードで `EntityID` は作り直されるからである。`EntityID` への解決は `Scene::FindByFileId` で行う。

| メンバー | 型 | 意味 |
|---|---|---|
| `ids` | `std::vector<uint64_t>` | 選択中の fileId（選択順） |
| `primary` | `uint64_t` | Inspector の対象。0 はなし |
| `colliderEditFileId` | `uint64_t` | コライダー編集の対象。`primary` と一致するときだけ有効 |
| `assetPath` | `std::wstring` | 選択中のアセット |

エンティティの選択とアセットの選択は同時に持たない。

| 関数 | 動作 |
|---|---|
| `SelectOnly` / `SelectAsset` | 単一選択。反対側の選択を消す |
| `Add` / `Remove` / `Toggle` | 複数選択の追加と解除。`primary` を外すと末尾が `primary` になる |
| `Set` | Undo / Redo の復元 |
| `Clear` | 全部消す |

## 5. `PlayModeController`

### 5.1 メンバー

| 名前 | 型 | 意味 |
|---|---|---|
| `state_` | `PlayState` | `Editing` / `Playing` / `Paused` |
| `snapshot_` | `nlohmann::json` | Play 開始前のシーン文書 |
| `timeSnapshot_` / `persistSnapshot_` | `TimeControl` / `PersistStore` | シーン文書の外にある sim 状態 |
| `stepPending_` | `bool` | ステップ要求 |
| `netClientLocked_` | `bool` | 専用サーバのクライアントでは Pause / Step を無効にする |
| `tt_` | `TimeTravel*` | 所有しない |

### 5.2 状態遷移

```mermaid
stateDiagram-v2
    [*] --> Editing
    Editing --> Playing: Play
    Playing --> Paused: Pause
    Paused --> Playing: Resume
    Paused --> Paused: Step
    Playing --> Editing: Stop
    Paused --> Editing: Stop
```

### 5.3 関数

| 関数 | 処理 |
|---|---|
| `Play(scene)` | シーン、`TimeControl`、`PersistStore` を控える → **控えた JSON を読み直す** → 手触り、入力バッファ、かき乱しを消す |
| `Stop(scene)` | 控えから復元し、同じ 3 つを消す |
| `Pause` / `Resume` / `TogglePause` | 状態を変え、リングがあれば `Hold` / `EndScrub` |
| `Step` | `Paused` のときだけ `stepPending_` を立てる。ホールド中なら `RequestStep(1)` |
| `ConsumeSimulateTick` | この Tick でゲームロジックを進めるか。ステップは 1 回で消費する |

`Play` で読み直すのは `EntityID` の割り当てを新規ロードと同じにするためである。読み直さないと、エディタで録った .rep がフレッシュロードの `replay_verify` と一致しなくなる。
`Resume` は `stepPending_` を消す。残すと次の `Pause` がステップ待ちと誤認して `Hold` しない。
`EditorApp::OnTick` はサーバのクライアントでは常に `simulateScripts = true` にする。止めた Tick があると world が食い違う。

`ReleasePlaySessionEngineState(audio, computeAbi, computeService)` は、シーン文書に含まれない状態を片付ける。全ボイスと BGM の停止、スクリプトが作ったコンピュートバッファの解放である。引数が null のものは飛ばす。`Stop` の中では呼ばないので、呼び出し側が行う。

## 6. カメラ操縦（`CameraPilot`）

Inspector の Camera のボタンが始め、SceneView が操作を受ける。両者を結ぶために `GetCameraPilot()` が返すグローバル 1 個を使う。
`CameraPilotState` は `fileId` だけを持つ（0 は操縦していない）。`Selection` に入れないのは、ミニシーン編集が `Selection` を丸ごと入れ替えるためである。

`PilotApplyLook(rot, dx, dy)` はマウス移動量（px）から新しいクォータニオンを返す。

- ヨーはワールドの上方向まわり（後から掛ける）。
- ピッチはカメラの右軸まわり（先に掛ける）。
- 感度は `kPilotLookDegPerPixel = 0.25` 度 / px。
- 前方ベクトルの y の絶対値が `kPilotPitchLimit = 0.9998` 以上になるピッチは捨てる。

yaw / pitch に分解して組み直さないのは、ロールが失われてギズモで付けた傾きが消えるからである。入力が 0 なら同じ値を返す。

## 7. コンポーネントの補助

### 7.1 `ComponentClipboard`

`GetComponentClipboard()` が返すグローバル 1 個。`componentName` と、`FieldToJson` 形式の `fields` を持つ。
`ComponentFieldsFromJson` は、キーがない、型が合わない、`EntityRef` の場合は黙って飛ばし、現在の値を残す。

### 7.2 `AddComponentWithRequirements`

`NavMeshAgent` と `CharacterInput` を足すとき、`CharacterControllerComponent` がなければ一緒に足す。構造変更の適用は呼び出し側が行う。同じ Undo レコードで囲めば 1 回で戻る。

## 8. Two Bone IK の自動設定

### 8.1 骨の名前の判定

`FindIkLimbJoints(model)` は手首と足首を名前から探す。

1. `:` か `|` より前の接頭辞を落とす。
2. 区切り文字、小文字→大文字、文字↔数字の境目で語に分ける。`lefthand` や `handl` も分ける。
3. 除外語（指、つま先、`ik`、`end`、`twist`、`weapon` など）を含む骨は対象外。
4. 部位語（`hand` / `wrist`、`foot` / `ankle`）と左右（`l` / `left`、`r` / `right`）が 1 つずつ決まる骨を候補にする。
5. 親と祖父母があること（深さ 2 以上）、名前が 63 バイト以下であることを条件にする。
6. 候補が複数ならルートに最も近いもの。同じ深さなら index の小さい方。

名前の手がかりがない骨は形から推測しない。誤った骨に IK を掛けるより、空のまま手で選ぶ方が原因を追いやすいためである（ヘッダのコメント）。

### 8.2 適用

`ApplyTwoBoneIkAutoSetup(scene, mesh, model)` は `TwoBoneIkAutoSetupResult`（`filledMask`、`missingMask`、`createdTargets`）を返す。

```mermaid
flowchart TB
    A["FindIkLimbJoints"] --> B["空いている鎖に<br>骨の名前と mode と weight"]
    B --> C["手の鎖の目標を<br>mesh の子に作る"]
    C --> D["目標を鎖に結ぶ"]
```

| 鎖 | mode | weight |
|---|---|---|
| 手（0 / 1） | 位置。目標の子をバインドポーズの手首に置く | 0 |
| 足（2 / 3） | 接地 | 1 |

手の重みを 0 にするのは、1 だとアニメーション中も手がバインド位置に張り付くからである。
骨がすでに入っている鎖と、別の鎖が指している骨は触らない。再実行しても手で設定した値は残る。
子を作るとアーキタイプが動くことがあるので、コンポーネントのポインタは段をまたいで使わない。名前は `memset` してから書く。生のバイトがワールドハッシュの対象だからである。
呼び出し元は `InspectorWindow` で、Undo は呼び出し側が mesh のサブツリーを撮って囲む。

## 9. 前提と落とし穴

- 選択と操縦対象は fileId で持つ。`EntityID` を長く保持しない。
- Play 中の編集は Stop で破棄される。
- sim の状態でシーン文書の外にあるものを増やしたら、`Play` / `Stop` の控えと復元に足す。
- `TwoBoneIkAutoSetup` はエディタの操作からだけ呼ぶ。

## 10. テスト

| テスト | 固定している性質 |
|---|---|
| [`CameraPilotSelfTest.cpp`](../../../../src/Editor/Scene/CameraPilotSelfTest.cpp)（`camerapilot`） | 入力 0 で変化なし、ヨーがワールド軸まわり、ピッチで右軸が不変、ロールが消えないこと、真上と真下の頭打ち、2000 回後の正規化 |
| [`TwoBoneIkAutoSetupSelfTest.cpp`](../../../../src/Editor/SelfTest/TwoBoneIkAutoSetupSelfTest.cpp) | 自動設定の結果と再実行 |
| [`UndoSelfTest.cpp`](../../../../src/Editor/Undo/UndoSelfTest.cpp) | `ComponentClipboard` を使う Undo |
| [`NavEditorSelfTest.cpp`](../../../../src/Editor/Tools/NavEditorSelfTest.cpp) | `ComponentDependencies` |

## 11. 関連

- [Editor/App](../App/README.md)
- [Engine/Animation の TwoBoneIk](../../Engine/Engine/Animation/TwoBoneIk.md)、[Replay](../../Engine/Engine/Replay/README.md)
