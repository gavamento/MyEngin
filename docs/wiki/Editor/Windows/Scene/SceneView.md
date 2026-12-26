# Scene View（描画とカメラ）

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/Windows/Scene/SceneViewWindow.{h,cpp}`、`SceneViewGhost.cpp` |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) 9 章 |
| 確認したコミット | `2863e97` |

このフォルダの入口は [README](README.md)。クリック選択は [ピッキング](ピッキング.md)、ドラッグ編集は [ギズモと点編集](ギズモと点編集.md) に分けてある。

## 1. 役割

エディタ所有のカメラでシーンを RT へ描き、ImGui の窓に貼って操作を受ける。カメラはエンティティではない。Play 状態と無関係に動かせる。
カメラの位置・向きはシーンに保存しない。保存するのは 2D モード `mode2d`（レイアウト保存の対象）と `EditorSettings` の項目だけである。

## 2. 1 フレームの 3 段階

`SceneViewWindow` は 1 フレームを 3 つの呼び出しに分ける。呼び出し元は [EditorApp](../../App/README.md)。

```mermaid
sequenceDiagram
    participant App as "EditorApp"
    participant SV as "SceneViewWindow"
    participant RS as "RenderSystem"
    App->>SV: OnRenderViews (ImGui より前)
    SV->>SV: RT の寸法と view / proj を決める
    App->>SV: OnImGui
    SV->>SV: 画像を貼る。入力・ギズモ・ピック
    App->>SV: OnRenderViewsLate → RenderLate
    SV->>RS: Render (準備した行列)
    SV->>SV: 補助線・ゴースト・UI 板・プレビュー
```

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `OnRenderViews` | 前フレームの可視性 `shownLastFrame_` と希望寸法 `desiredW_/H_` を見る。見えていなければ何もしない。`rt_` をリサイズし、`SyncMode2d`、UI 板を出すかの判定、`lastView_` / `lastProj_` の決定をして `prepared_` を立てる。描画はしない |
| `OnImGui` | `rt_` を `ImGui::Image` で貼り、入力を処理する。World と `camPos_` を書き換えるのはこの段 |
| `RenderLate` | `OnRenderViews` で決めた行列で描く。`OnImGui` 内の編集が同じフレームの絵に載る。呼ぶ前に WorldMatrix を更新しておく必要がある（ヘッダのコメント） |

`rt_` のリサイズを `OnRenderViews` だけで行うのは、`OnImGui` が `ImGui::Image` に SRV を渡した後で作り直すと、積んだ描画コマンドが古い SRV を指すためである。
`WantsLateRender` は `prepared_ && shownLastFrame_ && rt_ が有効` を返す。アセット編集の開始・終了で描く対象が変わったときは `CancelLateRender` で取りやめる。
`ReleaseGpu` はデバイス復旧用で、RT と遅延初期化のパスを手放す。

### RenderLate の描画順

1. `RenderSystem::Render`。`CameraOverride` に `lastProj_`（ジッタ無し）を渡し、`viewKey` は 2。TAA のジッタは `RenderSystem` 側で足すので、ギズモとピックは揺れない。
2. `lines_`・`gridLines_`・`ghostMesh_` の遅延初期化。
3. `BuildOverlays` で線とゴーストを積む。
4. `ghostMesh_` → `gridLines_` → `RenderUiBoard` → `lines_` の順に描く。グリッドを別パスにするのは UI 板より先に描くためである。
5. `RenderCameraPreview`。RTV を付け替えるので最後に置く。

表示モード `viewMode_` は 0=Lit、1=Unlit、2=Wireframe。ルック（`SetLook`）は Lit のときだけ描画側へ渡す。

## 3. 投影とカメラ

### 3.1 投影

| 条件 | 投影行列 |
|---|---|
| `mode2d` | 正射影。幅 `2 × orthoSize2d_ × アスペクト`、高さ `2 × orthoSize2d_` |
| `orthographic_`（Ortho トグル） | 正射影。幅 `RT 幅 × 0.02`、高さ `RT 高 × 0.02` |
| それ以外 | 透視。垂直画角 `kEditorFovDeg` = 60 度 |

near は `kNearZ` = 0.1、far は `kFarZ` = 1000（いずれもワールド単位）。UI 板を描くときは `uiboard::BoardFarZ` で板の最遠の角が入るまで far を延ばす。
ビュー行列は 「pitch・yaw の回転 × `camPos_` への平行移動」の逆行列 である。初期値は `camPos_` (0, 7, −16)、`camYaw_` 0、`camPitch_` 18 度。

### 3.2 2D モードの切り替え

`SyncMode2d` は `mode2d` と `applied2d_` の差を見て 1 回だけ働く。ON にするときは 3D の位置・yaw・pitch・Ortho を `saved3d*` へ退避する。視線が z=0 平面に当たる点（前方ベクトルの z が 0.001 より大きい場合）を画面中心にし、yaw=pitch=0、z=`kCamZ2d`（−50）にする。OFF で復元する。

### 3.3 カメラ操作（`HandleCamera`）

| 操作 | 3D | 2D |
|---|---|---|
| 右ドラッグ | 視線回転（0.25 度/px、pitch ±89）＋ WASDQE 移動、Shift で 3 倍 | パン |
| 中ドラッグ | パン（0.02 /px） | パン（`2 × orthoSize2d_ / 表示高` /px） |
| ホイール | ドリー（1 目盛り 1.5） | `orthoSize2d_ × 1.1^(−wheel)`（`kZoomStep2d`） |
| 右ドラッグ中のホイール | 移動速度 `× 1.15^wheel`（0.5〜60、離したとき保存） | — |
| Alt＋左ドラッグ | 前方 12 の点を中心にオービット（0.3 度/px） | — |
| W / E / R | ギズモを移動 / 回転 / 拡大 | 同左 |
| F | `FocusOnSelection` | 同左 |

W / E / R の判定は右ドラッグの分岐より前にあり、右ドラッグ中の W・E でもギズモの種類が変わる。コード内コメントは「RMB 中のみ移動として扱う」と読めるので、食い違っている。
Rect Tool がマウスを掴んでいる間（`rectToolHoldsMouse_`）は Alt オービットを止める。

### 3.4 フレーミング（`FocusOnSelection`）

対象は primary の WorldMatrix の平行移動 `target`。`SelectedMeshLocalBounds` が取れれば、ローカル AABB の大きさ `e` に行列の各軸の長さ `s` を掛ける。

```
radius = max(0.5, |e ⊙ s| / 2)        （AABB が無ければ 1.5）
3D: dist = radius / sin(60°/2) + radius
    camPos = target − forward × dist
2D: camPos.xy = target.xy,  orthoSize2d_ = clamp(radius × 1.2, 0.1, 1000)
```

ワールド AABB を使わないのは、回転だけで箱が最大 √3 倍になり、寄る距離が向きで変わるためである（コメント）。
スキンメッシュは現在ポーズの AABB を使う。cm 単位の FBX はバインドポーズの AABB が 100 倍に見えるためである。

### 3.5 カメラ操縦とプレビュー

Inspector の Camera 欄のボタンが `GetCameraPilot().fileId` に対象を入れる（`Editor/Scene/CameraPilot.h`）。操縦中は同じ飛行操作の書き込み先がそのカメラの `LocalTransform` になる。視点はエディタカメラのままである。

- `HandlePilotCamera` は対象のワールド行列を分解して動かし、`WriteWorldToLocal` で書き戻す。
- 回転は `PilotApplyLook` を使う。yaw はワールド上軸、pitch はカメラ自身の右軸で回すので roll が保たれる。
- 最初に値を書くときに `BeginRecord("Pilot Camera")`。`ClosePilotRecord` が右・中ボタンを両方離したときに閉じる。窓が閉じていても呼ぶため、`OnImGui` の `open` 判定より前にある。
- Esc で操縦をやめる。

`ResolveCameraFid` は「操縦対象、なければ選択中の Camera」を返す。そのカメラに視錐台ワイヤ（`AddFrustumWire`）とプレビュー窓を出す。表示上の遠方は `max(near+0.01, min(farZ, frustumFar_))`（`frustumFar_` の既定 25）。
プレビューは 320×180（`kCamPreviewW` / `kCamPreviewH`、16:9 固定）で、ワイヤの画角と同じアスペクトにする。`viewKey` は 0 である。1〜3 を使うと TAA の履歴が壊れる（コメント）。

## 4. 補助表示（`BuildOverlays`）

`BuildOverlays` は `lines_`（`EditorLinePass`）へ線を積むだけで、World は書かない（例外は 7 章）。

```mermaid
flowchart LR
    G["グリッドと<br>板の枠"] --> Z["showGizmos_ のとき<br>Draw*Gizmos 群"]
    Z --> C["AppendChangeBoxes"]
    C --> R["AppendRemovedGhosts"]
    R --> S["DrawSelectionOutline"]
    S --> B["BuildGhostOverlay"]
```

- グリッド: 3D は間隔 1。2D は間隔 `10^floor(log10(orthoSize2d_ × 0.2))` の XY グリッド。
- `showGizmos_` が OFF でも、Collider 編集中は対象の Collider だけ描く。
- ギズモは種類ごとの関数（Collider、Light、Camera、Joint、2D 系、ナビ、知覚など）。色と寸法は `namespace gizmo` の定数にまとめてある。
- Collider は物理と同じ `shapes::MakePoseFromMatrix` で姿勢を作る。見える形と当たる形を一致させるためである。
- 走査は `ForEachWithWorldMatrix` テンプレート補助を使う。
- AIPerception の扇形は primary だけ、PatrolRoute は選択中のエンティティに描く。

### AI の変更の強調

`SetChangeOverlay` で受けた `SceneChangeOverlay` を読む（[ADR-039](../../../../adr/ADR-039-ai-change-tracking.md)）。
`AppendChangeBoxes` は変更済みエンティティに AABB ワイヤ（メッシュ無しは半径 0.25 の球）を深度テストありで描く。数の上限は `kMaxChangeWireBoxes`。
`AppendRemovedGhosts` は削除されたエンティティを半透明メッシュかワイヤ箱で描く（上限 `kMaxRemovedGhosts`）。メッシュは読み込み済みのものだけを引く。
`GhostAt` はゴーストのクリック判定、`DrawChangeMarks` は「帰属が未確認」の `?` 印と名前を ImGui で重ねる。

### 分岐のゴースト（`SceneViewGhost.cpp`）

`BuildGhostOverlay` は TimeTravel の非ライブ分岐を、現在と同じ Tick（`ctx.tickIndex`）の位置に重ねる。キーが 2 個未満のエンティティは描かない。メッシュは半透明、無ければワイヤ箱。軌跡は現在の 60 Tick 前から 180 Tick 先までで、過去と未来で透明度を変える。読み取り専用である。

## 5. ツールバー

`DrawToolbar` は `ToolbarFlow` で折り返す。ギズモ種類、ローカル / ワールド、Ortho（2D 中は無効）、2D、グリッド、ギズモ、ゴースト、UI 板、UI ナビ表示、物理デバッグ、音響デバッグ、Lit / Unlit / Wire、ルック表示、移動速度、視錐台の打ち切り距離、地形ブラシを持つ。
`GizmoOp()` / `GizmoMode()` は参照を返し、グローバルツールバーと状態を共有する。

## 6. UI 板

画面 UI を z=0 平面の板としてシーンに置いて見せる（M111、[ADR-044](../../../../adr/ADR-044-ugui-editing-text-events.md)）。
キャンバスの 1 単位はワールドの 1 単位で、`uiboard::CanvasToWorld(cx, cy)` は `(cx, canvasH − cy, 0)` を返す。
`RenderUiBoard` は板の 1 単位が画面で何 px かを `BoardPixelsPerUnit`（4 隅と中心の最大）で見積もる。1.5 を超えると板の RT を 2 倍にし、1.3 を下回ると戻す。境界で毎フレーム往復しないためのヒステリシスである。
`ShowUiBoardView`（`--scene-view-ui`）は 2D モードにして板全体が収まる位置へ毎フレーム合わせ、利用者がカメラを触ると解除する。

## 8. 前提と落とし穴

- **画面 UI ノードを選ぶとカメラが固定される（コード読解。実機未確認）。** `DrawSelectionOutline` には、primary が板上の画面 UI ノードなら `camPos_` / `orthoSize2d_` をそのノードに合わせて return する分岐がある。`DrawSelectionOutline` は `BuildOverlays` から毎フレーム呼ばれるので、選択中はパンやズームが次の描画で上書きされる。一方 `FocusOnSelection` に UI 用の分岐は無い。F キー用の処理が別の関数に入っている可能性が高い。
- `OnRenderViews` の可視性判定は前フレームの値である。タブを開いた最初のフレームは描かない。
- 描画専用の状態（視錐台の距離、地形ブラシの設定など）はシーンにもハッシュにも入らない。

## 9. テスト

`SceneViewWindow` の一部は [`SceneChangeOverlaySelfTest.cpp`](../../../../../src/Editor/ChangeTracking/SceneChangeOverlaySelfTest.cpp) が固定する。変更の箱の数と上限、未確認の印、ゴーストの描画・ピック（同じ位置なら小さい fileId、カメラ背面は拾わない）、強調を OFF にすると何も出ないこと、描画で `HashWorld` が変わらないこと。
`PilotApplyLook` は `Editor/Scene/CameraPilotSelfTest.cpp` が固定する（roll の保存、pitch の頭打ち、2000 回の操作後も正規化）。

## 10. 関連

- [README](README.md) / [ピッキング](ピッキング.md) / [ギズモと点編集](ギズモと点編集.md) / [Rect Tool](RectTool.md)
