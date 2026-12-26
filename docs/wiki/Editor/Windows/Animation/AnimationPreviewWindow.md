# Animation/AnimationPreviewWindow — 骨アニメのプレビューとイベント編集

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AnimationPreviewWindow.h`](../../../../../src/Editor/Windows/Animation/AnimationPreviewWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Animation/AnimationPreviewWindow.cpp)、[`ClipEventEdit.cpp`](../../../../../src/Editor/Windows/Animation/ClipEventEdit.cpp) |
| 層 | Editor |
| 確認したコミット | `2863e97` |

ポーズの仕組みは [SkinningAndPose.md](../../../Engine/Engine/Animation/SkinningAndPose.md)、イベントは [ClipEvents.md](../../../Engine/Engine/Animation/ClipEvents.md) を参照。

## 1. 役割

選択エンティティが駆動する SkinnedMesh を専用の一時シーンへ写し、任意の tick で描く。シーンのシミュレーションには触れない。モードは 2 つ。

- **クリップ**: 主 SkinnedMesh のモデルの名前付き骨クリップ 1 本
- **ステート**: コントローラの、骨を駆動するステート（`StateDrivesSkeleton`）

SkinnedMesh が無く、コントローラにスプライトのステートがある場合は、`DrawSpritePreview` がコマを表示する。一時シーンは使わない。

## 2. 主なメンバー

| メンバー | 型 | 意味 |
|---|---|---|
| `scene_` / `transforms_` / `render_` / `rt_` | `Scene` / `TransformSystem` / `RenderSystem` / `RenderTexture` | 一時シーンと描画 |
| `meshes_` / `mainMesh_` | | 写した SkinnedMesh。主は元の entity index が最小のもの |
| `builtFor_` / `builtCount_` / `built_` | | 写し直しの判定 |
| `mode_` / `clipName_` / `stateIndex_` / `spriteStateIndex_` | | 何を見せるか |
| `paramX_` / `paramY_` | `float` | ブレンドのパラメータ。窓の中だけの値 |
| `sources_` | `vector<Source>` | ポーズの元の層（クリップ名、ハッシュ、位相を使うか、`weightQ`） |
| `tick_` / `lengthTicks_` / `loop_` / `playing_` / `playAccum_` | | 時刻 |
| `selClipHash_` / `selEvent_` / `dragging_` | | イベントの選択とドラッグ |
| `trail_` / `eventTimelineTicks_` | | ルートの軌跡と、その上のイベント位置 |
| `yaw_` / `pitch_` / `distance_` / `center_` | | 対象を回るカメラ |
| `controllers_` / `touched_` / `docUndo_` | | 未保存判定と Undo |

## 3. 1 Frame の流れ

```mermaid
sequenceDiagram
    participant A as "EditorApp"
    participant W as "PreviewWindow"
    A->>W: "OnImGui"
    W->>W: "Rebuild (必要なとき)"
    W->>W: "sources_ と長さを決める"
    W->>W: "DrawTimeline"
    W->>W: "ComputeRootTrail"
    W->>W: "WritePose(tick_)"
    W->>W: "DrawOverlay"
    A->>W: "OnRenderViews"
    W->>W: "rt_ へ Render"
```

`OnImGui` は `rt_` の内容を `ImGui::Image` で表示する。D3D の描画は `OnRenderViews` でだけ行う。

## 4. 主要な関数

| 関数 | 処理 |
|---|---|
| `Rebuild(ctx, root, driven)` | 一時シーンを消し、各メッシュを元の根の空間へ写す。`SkinnedMeshComponent` は丸ごと複写して `ResetPoseInputs` する。`MeshRendererComponent` と平行光 1 個を足す |
| `WritePose(models, tick)` | 一時シーンのメッシュへポーズプログラム（`poseLayers`）を書く |
| `FitCamera(models)` | 関節位置の外接箱に合わせて中心と距離を決める。距離 = 半径 / sin(FOV/2) × 1.2 |
| `ComputeRootTrail(models, model)` | 0 から `LastTick()` まで `WritePose` してルート関節の位置を集める |
| `DrawOverlay(...)` | 軌跡、イベントの丸、今の位置、骨の線を画像に重ねる |
| `OnRenderViews(ctx)` | `R8G8B8A8_UNORM_SRGB` の RT へ、ポストプロセスと影を切った Forward で描く |
| `ReleaseGpu()` | デバイス消失で `rt_` と `render_` を解放する |
| `SetTick(tick)` | 再生を止めて tick を指定する。`--anim-preview-tick` が使う |

写し直すのは、Reload ボタン、未作成、選択の変更、駆動するメッシュ数の変化のときである。元のシーンの他の編集は自動では反映しない。

## 5. ポーズと時刻

`ResetPoseInputs` は `playing`、フェード、IK、ルートモーションを外し、ポーズを `poseLayers` だけで決まる状態にする。

`WritePose` の時刻は次のとおり。

| 層の種類 | `timeQ` |
|---|---|
| クリップ 1 本 | `tick * kPoseTimeQPerTick` |
| ブレンドツリーの子 | 位相 `(tick << 32) / lengthTicks_`（末尾は `UINT32_MAX`）を `BlendPhaseToTimeQ` でメッシュごとの長さの時刻にする |

ステートモードの重みは `ComputeBlendWeights`、長さは `ControllerStateLengthTicks` で、エンジンと同じ関数を使う。パラメータはコンポーネントの値の写しに `paramX_` / `paramY_` を上書きする。元のコンポーネントは変えない。

`LastTick()` はループなら `lengthTicks_ - 1`、非ループなら `lengthTicks_`。再生は `DeltaTime × 60` を `playAccum_` にためて整数 tick だけ進める。

ルートの水平移動はポーズから抜かないので、メッシュは軌跡に沿って動く。

## 6. アニメイベントの編集

タイムラインの下の帯に、**最も重い層**のクリップのイベントを三角で表示する。ブレンドツリーの子は位相を共有するので、クリップの長さに対する割合でタイムラインへ置く。

| 操作 | 処理 |
|---|---|
| 印を押す | 選択してつかむ（許容距離 `kEventPickRadius` = 6 px） |
| ドラッグ | `mouseClipTick()` で tick を書く |
| 空きをダブルクリック / Add ボタン | `AddClipEvent` |
| Delete ボタン | `RemoveClipEvent` |
| Save ボタン | `ControllerLibrary::SaveToFile` |

`ClipEventEdit` の関数:

| 関数 | 処理 |
|---|---|
| `AddClipEvent(ctrl, clip, tick)` | クリップの一覧が無ければ作り、名前 `Event`、種類 Script を足して添字を返す |
| `RemoveClipEvent(ctrl, hash, index)` | 1 件消す。一覧が空になれば一覧ごと消す |
| `SetClipEventName` / `SetClipEventAsset` | 文字列とハッシュを同時に書く |
| `SetClipEventKind` | 種類が変わるときは `asset` を空にする。Sound は音のキー、Effect はプレハブのキーで意味が違う |
| `TimelineTickToClipTick` | 割合で写して四捨五入し、0〜`clipTicks` に収める |

変換の式は整数演算である。

```cpp
const int64_t scaled = (static_cast<int64_t>(timelineTick) * clipTicks * 2 + timelineTicks)
                       / (2 * static_cast<int64_t>(timelineTicks));
```

`DrawEventFields` が出す欄は、共通の名前・tick（秒を併記）・種類・`minWeight`・関節と、種類ごとの欄である。

| 種類 | 欄 |
|---|---|
| script | `value`、`intValue` |
| sound | 音のキー、`volume`、`pitch` |
| effect | プレハブのキー |
| noise | `loudness`、`range` |
| disturb | 半径、速さ、形（point / radial / cone）、向き、円錐角、密度、軌跡、波紋 |

編集は共有の資産を直接書き換え、`docUndo_.Observe`（ラベル `Animation Events`）で Undo に積む。

## 7. スプライトのプレビュー

ステートを選び、`SpriteAnimFrameAt` でコマを引く。エンジンが Sprite2D に書くコマと同じ関数である。非ループは末尾で止まる。

## 8. 落とし穴

- 一時シーンは写した時点の内容である。元のキャラを編集したら Reload を押す。
- `ComputeRootTrail` は毎 Frame、1 周ぶんの全 tick をサンプルする。軌跡表示が ON の長いクリップでは、その回数だけ計算が増える。直後に `WritePose(tick_)` で現在の tick に戻すので、呼び出し順を変えてはいけない。
- カメラの合わせ込みは関節の位置だけを使い、頂点は見ない。

## 9. テスト

`AnimatorControllerEditSelfTest.cpp` が、イベントの追加とハッシュの一致、種類変更で `asset` が空になること、JSON の往復、空の一覧が保存に残らないこと、`TimelineTickToClipTick` の丸めと範囲を固定している。描画と UI はこのスイートの対象外である。

## 10. 関連

- [README.md](README.md)
- [AnimatorControllerWindow.md](AnimatorControllerWindow.md)
