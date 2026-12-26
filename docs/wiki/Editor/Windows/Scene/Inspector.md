# Inspector 窓（エンティティ）

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/Windows/Scene/InspectorWindow.{h,cpp}`、`InspectorWindowNav.cpp`、`InspectorChangeMarks.{h,cpp}`、`ComputeInspectorSection.{h,cpp}` |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) 9 章、[ADR-012](../../../../adr/ADR-012-structural-overrides.md)、[ADR-021](../../../../adr/ADR-021-fracture-destruction.md)、[ADR-023](../../../../adr/ADR-023-navmesh.md) |
| 確認したコミット | `2863e97` |

入口は [README](README.md)。アセット選択時の画面は [InspectorAssets](InspectorAssets.md)。

## 1. 役割

選択中のエンティティのコンポーネントを `ComponentRegistry` のフィールド表から自動で widget にする。マルチ選択では全員が持つコンポーネントだけを出し、値は primary を表示し、編集は全対象へ 1 エントリで適用する。

ヘッダのコメントは「コンポーネント個別の UI コードは存在しない」と書いているが、実装には個別の分岐が多い（`DrawField` の専用コンボ、`DrawComponentNotes`、専用ブロック）。コメントが現状に合っていない。

## 2. 主要な型

| 型 | 内容 |
|---|---|
| `InspectorTargets` | primary の `fid` / `e`、生存する選択 `fids` / `ents`（primary が先頭）、`multi`、`prefabRoot`、`isPrefabMember` |
| `InspectorComponentRow` | 1 型ぶんの `type`、`desc`、`fids`、`comps`、`managed`（C#）、`addedInInstance` |

`InspectorWindow` は `EditorApp::inspector_` として 1 個だけ存在する。焼きのワーカー `fractureBakeService_` / `navBakeService_` を所有する。
`EditorApp` は `TakePending*` で依頼（スプライトエディタ、タイルパレット、手触りモニタ、スクリプト宣言を開く）を取り出す。

## 3. 全体の流れ

```mermaid
flowchart TB
    O["OnImGui"] --> N["CommitReadyNavBakes"]
    N --> Q{"open か"}
    Q -->|"いいえ"| X["終了"]
    Q -->|"はい"| P["fractureBakeService_.Pump"]
    P --> A{"アセット選択"}
    A -->|"はい"| AS["DrawAssetInspector"]
    A -->|"いいえ"| H["名前・タグ・対象・Prefab バー"]
    H --> C["DrawComponent<br>TypeId 順"]
    C --> E["削除済み comp・不明 comp<br>Add Component・スクリプト投下"]
```

コンポーネントの型の列は、ループの前に `arch->Types()` をコピーする。ループ内の追加・削除で archetype が変わっても安全にするためである。
`fractureBakeService_.Pump` は「窓の開閉に関係なく毎フレーム進める」というコメントがあるが、実際は `!open` の return より後にある。窓を閉じている間は進まない。

## 4. Undo の作り方

### 4.1 ドラッグ系（`HandleEditUndoMulti`）

ImGui の item 状態で区切る。

| 状態 | 処理 |
|---|---|
| `IsItemActivated` かつ記録中でない | `BeginRecord` + 全対象の `CaptureBefore` |
| `IsItemDeactivatedAfterEdit` | 全対象の `CaptureAfter` + `EndRecord` |
| `IsItemDeactivated`（値は不変） | `CancelRecord` |

この関数は直前の 1 item を見る。複数の item を並べる widget は、編集本体を最後に描く（scale の比率固定チェックを先に描く理由）。

### 4.2 クリック確定系

コンボ・ピッカー・ボタンは `UndoStack::Record` に変更内容を渡す。参照ピッカー、`Collider.mask`、`Collider.materialOverrideBits`、`RenderGroup.mask` は自前で記録するので、`DrawComponentFields` は `HandleEditUndoMulti` を呼ばない。

```mermaid
sequenceDiagram
    participant I as "InspectorWindow"
    participant U as "UndoStack"
    participant W as "World"
    I->>U: Record (label, fids, Apply, edit)
    U->>U: CaptureBefore
    U->>I: edit() を実行
    I->>W: AddComponent などを予約
    U->>W: ApplyStructuralChanges
    U->>U: CaptureAfter と EndRecord
```

`Apply` を忘れると、追加したコンポーネントが after に入らない。`CaptureAfter` は Prefab のオーバーライド記録も行う（[Undo](../../Undo/README.md)）。

## 5. 上部の行

| 関数 | 内容 |
|---|---|
| `DrawNameRow` | 名前。部位ロック中は読み取り専用。`FinishRename` を `HandleEditUndo` より先に呼ぶ（Esc で戻すため） |
| `DrawTagRow` | `TagComponent` の唯一の編集口（一覧には出ない）。`Tags::SetOwnMask`、`Record("Modify Tags")`。タグの新規追加は `project_settings.json` に書き、Undo しない。上限 `kMaxTags`（64） |
| `DrawTargetInfoRow` | 件数 / Entity の index:generation |
| `DrawPrefabBar` | Revert All はルートに `Record`。Apply All はアセットを書くので Undo しない |

## 6. コンポーネント欄

`DrawComponent` は、非表示（`kComponentHidden`、ただし `LocalTransform` は出す）と Name を飛ばす。
見出しの右クリック（`DrawComponentContextMenu`）は Copy / Paste / Reset（`desc.construct`）/ Remove / Revert Added Component で、すべて `Apply` 付きの `Record`。必須の基本コンポーネントは `World` が除去を拒否する。

中身は 3 通りある。

- `UIEvents`: `DrawUIEventsBlocks`。件ごとに、イベント種類・呼び先・メッセージ名・引数を描く。最大 4 件。単一選択のみ。
- C# スクリプト: managed 側の値を `ManagedHost` 経由で読み書きする。**Undo の呼び出しが無い。** マルチ選択でも primary だけ書く。
- それ以外: `DrawComponentFields`。

その後に `ComputeInspectorSection`（C#/C++ スクリプトのみ）と `DrawComponentNotes` が続く。

### 6.1 `DrawComponentFields`

1. 効かない欄を隠す（Collider の center/rotation、Camera の `fovYDeg` / `orthoSize`、Joint の種類別欄は `JointFieldApplies`）。
2. `DrawField` で widget を描く。C++ スクリプトの欄を Shift＋クリックすると宣言を開く依頼になる。
3. Collider の寸法は最小 0.0001、カプセルの高さは `2r` 以上に丸める。
4. マルチ選択は、変更されたフィールドのバイトを他の対象へコピーする（POD の反映型だけ。参照型は除く）。
5. `NavMeshSurface.agentTypeId` を変えたら、その型の寸法を全対象に写す（同じ Undo に入る）。
6. Undo を記録する。
7. 右クリックで「手触りモニタに追加」、Prefab の Revert / Apply。追加コンポーネントは Revert Field が無効。
8. `RectTransform` は解決済み矩形と、レイアウトに駆動されている旨を表示する。
9. `UIElement` の画像には `DrawNativeSizeButton`。コンポーネント追加が起き得るので関数の最後に置き、呼んだ後は `row.comps` を読まない。

### 6.2 `DrawField` の型別処理

| 型 | 処理 |
|---|---|
| `Int32` / `UInt32` | 欄名ごとの専用コンボとマスク（Joint 種類、Collider layer / mask、sortingLayer、キーコード、列挙の表）。未知の値は丸めない |
| `Float2` | `RectTransform` にはアンカープリセット 4×4（Shift は pivot も、Alt は位置も） |
| `Float3` | `LocalTransform.scale` は比率固定。基準はドラッグ開始時の値 |
| `Quat` | オイラー角（度）で編集。編集中は `eulerCache_` を使う |
| `String64` / `256` | `ZeroStringTail`（生バイトがハッシュされる） |
| `AssetRef` / `EntityRef` | ピッカー（`DrawAssetRef` / `DrawEntityRef`） |
| `Float4x4` | 読み取り専用 |

**オイラー角の往復。** クォータニオン → 角度 → クォータニオンを毎フレーム行うと値がずれる。編集中は入力した角度を保持する。`QuatToEulerDeg` は `sinPitch = −m32`、`|sinPitch|` が 0.9999 を超えたら z=0 とする。

**scale の比率固定。** `r = 新しい値 / 開始時の値` を他の 2 軸の開始時の値に掛ける。開始値が 0 の軸は比が定義できないので 3 軸を同じ値にする。毎フレームの比を累積しないので、0 を通過しても他の軸が潰れたままにならない。

**`DrawAssetRef`。** 欄名を小文字にして、候補を出すライブラリを選ぶ。判定の順序に意味がある（`physmat` は `material` より先など）。ディスク走査はポップアップを開いている間だけ。GUID は選んだときに確定する（`.meta` を作る）。割り当ては `Record("Assign asset")` で全対象。normalmap が sRGB の場合や、スプライトが未解決の場合は警告する。
**`DrawEntityRef`。** エンティティ一覧をポップアップの前に集める。走査中は `ApplyStructuralChanges` を呼べず記録できないためである。

## 7. コンポーネント固有の欄（`DrawComponentNotes`）

注意書き（WaterWave、Sprite2D の材質、2D 系、TwoBoneIK、PartBounds、BehaviorTree など）と操作ボタンがある。
Camera の操縦ボタン、Joint の「2D 軸を設定」、TwoBoneIK の自動設定は単一選択だけに出す。

### 7.1 ModalSound の面打ちプレビュー

`FireModalPreviewFace` は AABB の面の中心に内向きの力積を与えた `PendingModalImpact` を作り、ランタイムと同じ `ModalImpulseCurve` と `MakeModalShotPlay` で音を作る。結果（鳴らなかった理由を含む）を `modalPreview_` に残す。`ExportModalPreviewWav` は `assets\audio` に重複しない名前で書き出す。

### 7.2 Destructible の破片焼き

```mermaid
flowchart TB
    B["生成ボタン"] --> R["FractureBakeService へ依頼"]
    R --> P["Pump (毎フレーム)"]
    P --> Y{"Ready"}
    Y -->|"記録中"| W["次のフレームへ"]
    Y -->|"記録中でない"| C["CommitFractureBake<br>.mfrac 保存・子を再構築<br>Undo 1 件"]
```

ボタンは Play 中、Prefab の一員、メッシュ無し、重みの無いスキンでは無効になる。64 個を超える破片は警告する。
スキンの重みは `GetCachedSkinWeights` が `.mmdl` の読み込みを fid ごとにキャッシュし、`ReloadHub::ReloadCount()` が変わったら読み直す。

### 7.3 ナビメッシュ（`InspectorWindowNav.cpp`）

- `CommitReadyNavBakes` は選択や窓の状態に関係なく完了分を確定する。記録中なら次へ延ばす。
- `DrawNavMeshSurfaceNotes`: Bake / Clear、進捗、結果。Play 中は無効。Bake は型の寸法を適用（`Record("Apply Agent Type")`）してから `NavBakeService::Request`。
- `GetNavAssetSummary` はタイル数・ポリゴン数の集計を GUID ごとに 1 回だけ作る。
- `DrawNavMeshAgentNotes`: 状態の表示と、CharacterController 無し、Rigidbody・AgentBrain の併用、該当 Surface 無し、寸法超過（+1e-4）、段差が不足の警告。

`DrawPatrolRouteNotes` は点の追加・削除・上下移動を `Record` し、待ち Tick は最大 216000（60 Hz で 1 時間）。

## 8. 追加と補足の欄

- `DrawAddComponentPopup`: 分類と検索。`AddComponentWithRequirements`（NavMeshAgent は CharacterController も追加）、`ApplyStructuralChanges`、TwoBoneIK の自動設定までが 1 エントリ。
- `DrawScriptDropTarget`: `.cs` を落とすと `AttachScriptToEntity`。
- `DrawRemovedPrefabComponents`: インスタンスで外したコンポーネントを `Record("Restore Component")` で戻す（単一選択のみ）。
- `DrawUnknownComponents`: 登録に無いコンポーネントの欄（中身は本ページでは未確認）。

## 9. 変更の印と Compute 欄

`InspectorChangeMarks` は描画専用である。`SetOverlay` / `BeginFrame` / `SetEntity` の後、見出しに `DrawComponentMark`、欄に `DrawFieldMark` を呼ぶ。半径 4 の点で、Prefab からの伝播は中空。

`DrawComputeInspectorSection` は `compute::BuildComputeInspectorRows` の行を描く。行が無ければ何も出さない。文言の関数（`ComputeRowStateText` など）は描画から切り離してあり、テストできる。カーネルを CPU 実行にする切り替え（`SetKernelOverrideCpu`）は、そのカーネルを使う全スクリプトに効く。

## 9. テスト

| テスト | 固定する性質 |
|---|---|
| `SelfTest/ComputeInspectorSelfTest.cpp` | 状態・対象・版の文言が区別できる。版の食い違いは C++ と C# で別の文言 |
| `Tools/FractureEditorSelfTest.cpp` | `GetCachedSkinWeights` がキャッシュを使い、別の fid とは共有しない |
| `ChangeTracking/SceneChangeOverlaySelfTest.cpp` | Field・コンポーネントの印の表示（`InspectorWindow::OnImGui` を headless で実行） |
| `Tools/NavEditorSelfTest.cpp` | ベイクの確定対象の走査（`CommitReadyNavBakes` と同じ条件） |

いずれも `src/Editor/` 以下にある。

## 10. 関連

- [README](README.md) / [InspectorAssets](InspectorAssets.md) / [Hierarchy](Hierarchy.md) / [Undo](../../Undo/README.md)
