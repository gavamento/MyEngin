# ForwardPath — Forward 経路

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ForwardPath.h`](../../../../../src/Engine/Renderer/Pipeline/ForwardPath.h) / [`ForwardPath.cpp`](../../../../../src/Engine/Renderer/Pipeline/ForwardPath.cpp) |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6.1、[ADR-007](../../../../adr/ADR-007-dual-render-path.md)、[ADR-029](../../../../adr/ADR-029-render-optimization.md) |
| 確認したコミット | `2863e97` |

[README](README.md) に戻る。

## 1. 役割

不透明を手前順、半透明を奥順に、マテリアルのシェーダで直接 `view.rtv` へ描く（engine_spec.md §6.1 Option A）。GBuffer を持たないので、SSAO・デカール・SSR・画面速度（＝TAA）は使えない。撮影実行（`--screenshot` / `--render-stats-dump`）は保存値にかかわらず Forward で始まる（engine_spec.md §6.1）。

## 2. 全体図（1 Frame の描画順）

`ForwardPath::Render` の呼び出し順をそのまま並べた。

```mermaid
flowchart TD
    F0["RTV + DSV を張ってクリア"] --> F1["PerFrameCB と予約 CB を組んで Upload"]
    F1 --> F2["b0-b2、s0-s2、PS t1-t9 を張る"]
    F2 --> F3["インスタンス run を検出<br>（forward_lit の非スキン不透明）"]
    F3 --> F4["PlanItems（不透明）"]
    F4 --> F5{"GPU オクルージョン<br>Begin 成功？"}
    F5 -->|"いいえ"| F6["DrawUnits(-1)<br>→ terrain_.RenderForward"]
    F5 -->|"はい"| F7["SelectPhase1 → DrawUnits(0)<br>→ terrain_.RenderForward<br>→ TestPhase2 → DrawUnits(1)"]
    F6 --> F8["skybox_.Render<br>skybox_.RenderBackgroundFog"]
    F7 --> F8
    F8 --> F9["water_.Render"]
    F9 --> F10["BindForwardLitFixed<br>→ PlanItems / DrawUnits（半透明）"]
    F10 --> F11["HZB max-Z 表示（--hzb-debug-max）"]
    F11 --> F12["PS t1-t8 を null で剥がす"]
```

空と背景の霧は Wireframe では描かない（全画面三角形が線になるため）。RTV と DSV は張ったまま返し、パーティクル後段へ引き継ぐ。

## 3. 主要な型

### `ForwardPath::DrawUnit`

1 回の描画単位。`PlanItems` が組み、従来の描画と GPU オクルージョンの 2 フェーズが同じ列を使う。スキップ規則とサーフェス判定はここ 1 箇所に集まる。

| メンバー | 型 | 意味 |
|---|---|---|
| `kind` | `Kind`（`Run` / `Single` / `Surface`） | インスタンス run、単発、サーフェスシェーダ |
| `first` / `count` | `size_t` / `uint32_t` | 先頭項目と項目数 |
| `run` | `const MeshInstanceRun*` | `Run` のみ |
| `mat` / `mesh` / `surf` | ポインタ | マテリアル、メッシュ、`SurfaceMaterialState`（`Surface` のみ） |
| `shaderId` | `AssetID` | `Single` のシェーダ。スキンなら `forward_skinned` |
| `skinned` | `bool` | スキンメッシュか |
| `cmdIndex` | `int32_t` | オクルージョンのコマンド番号。-1 = 判定対象外（`Surface`） |

### 主なメンバー変数

| 名前 | 型 | 意味 |
|---|---|---|
| `perFrameCB_` / `perObjectCB_` / `materialCB_` / `boneCB_` | `ID3D11Buffer` | b0 / b1 / b2 / b3 |
| `litShader_` / `litInstancedShader_` / `skinnedShader_` | `AssetID` | `forward_lit` / `forward_lit_instanced` / `forward_skinned` |
| `instanceBuf_` | `MeshInstanceBuffer` | run の world 行列（VS t0） |
| `opaqueUnits_` / `transparentUnits_` | `std::vector<DrawUnit>` | フレームごとのスクラッチ |
| `skybox_` / `terrain_` / `water_` | 各パス | [Passes](../Passes/README.md) |
| `occlusion_` / `hzbDebug_` | `OcclusionCuller` / `HzbDebugPass` | GPU オクルージョンと max-Z 表示 |
| `opaqueTimer_` | `GpuTimer` | 不透明 + 地形の GPU 時間 |

## 4. 定数バッファとスロット

### `PerFrameCB`（b0、`ForwardPath.cpp` 内）

`forward_lit.hlsl` の b0 と同じ並び。`DeferredPath.cpp` の `PerFrameCB` と**同一のレイアウト**でなければならない（Deferred の透明後段が `forward_lit` をそのまま使うため。両ファイルに★コメントがある）。

| ブロック | フィールド |
|---|---|
| 基本 | `viewProj`、`cameraPos`、`lightCount`、`ambient`、`lights[kMaxLights]` |
| 影 | `shadowVP`（カスケード 0）、`shadowTexel`、`shadowEnabled` |
| フォグ（M29d） | `fogColor`、`fogMode`（-1 = 無効）、`fogDensity`、`fogStart`、`fogEnd` |
| IBL（M38c） | `iblEnabled`、`iblSpecMips` |
| CSM（M38d） | `shadowVP12[2]`、`cascadeInfo[4]`（xyz = 分割の far、w = 数） |
| ハイトフォグ（M43a） | `fogHeightFalloff`、`fogBaseHeight`、`fogInscatterIntensity`、`fogInscatterPower`、`sunDirection`、`sunColor` |
| アトラス（M54e） | `shadowAtlasEnabled`、`shadowAtlasTexel`、`shadowTiles[kMaxShadowTiles]` |
| フロクセル（M57e） | `froxel`（`FroxelForwardCB`） |
| 音響（M65e） | `acoustic`（`AcousticCB`） |

新しいブロックは必ず末尾に追加し、既存の HLSL がそのまま動くようにしてきた（各ブロックのコメント「末尾 append」）。

### スロットの割り当て

| 種類 | スロット | 中身 |
|---|---|---|
| CB | b0 / b1 / b2 / b3 / b4 | `PerFrameCB` / `PerObjectCB` / `MaterialCB` / ボーン / 地形専用 |
| PS SRV | t0、t2 | マテリアル albedo、法線マップ（ORM は `kForwardOrmSlot`） |
| PS SRV | t1、t3〜t9 | 影、IBL 3 本、アトラス、フロクセル、残光、見通しビット |
| VS SRV | t0、t1 | インスタンス行列、オクルージョンの remap |
| サンプラ | s0 / s1 / s2 | 異方性 WRAP / 比較 / LINEAR CLAMP（フロクセルも s2 を流用） |

`PerObjectCB` と `MaterialCB` は `MeshBind.h` にあり、Deferred と共有する（[Mesh](../Mesh/README.md) の担当）。

## 5. 主要な関数

### `void ForwardPath::Render(...)`

- 入力: `RenderView`、ソート済みの `RenderQueue`、`SceneLightData`。
- 処理: §2 の順。`debugViewMode != 0`（Unlit / Wireframe）ではライトを白の定数アンビエント `(1,1,1)` に差し替え、影・IBL・フォグを切る。
- 出力: `view.rtv` と `view.dsv`。
- 状態への書き込み: `opaqueTimer_`、`occDebugBoxes_`、オクルージョンの履歴。
- 呼び出し元: `RenderSystem::Render`（`path.Render`）、SelfTest。

サーフェスシェーダの予約 CB（`MyEnginePerFrameCB`、`MyEngineSurfaceFrameCB`、`MyEngineWaterCB`）もここで毎 Frame 埋める。`MyEngineSurfaceFrameCB` の `curTime` は `viewFrameIndex * (1/60)`（engine_spec の時計）、`prevViewProj` は `prevViewProjValid` が 0 なら今の非ジッタ VP。

### `void ForwardPath::PlanItems(...)`

`items` を上から見て `DrawUnit` に畳む。

1. インスタンス run の先頭なら `Run` を 1 個積み、run 全体を飛ばす。
2. マテリアルかメッシュが無ければ飛ばす。
3. サーフェスマテリアル（`isSurfaceShader`）なら `Surface`。`cmdIndex` は -1 のまま（判定対象外）。
4. それ以外は `Single`。シェーダはスキンなら `skinnedShader_`、そうでなければ `mat->shader`。シェーダが無効なら飛ばす。

`cmdIndex` は `Run` と `Single` にだけ連番で振る。この番号が `OcclusionCuller::ArgsByteOffset` の引数になる。

### `void ForwardPath::DrawUnits(..., int phase)`

`phase` は -1 = 従来（CPU が数を決めて直接描く）、0 = フェーズ 1、1 = フェーズ 2。0 と 1 は `DrawIndexedInstancedIndirect` で描く。

- `Surface` は `DrawSurfaceItem` で描き、直後に `restoreForwardLitBindings`（`BindForwardLitFixed` を呼び、記憶したバインドを捨てる）。フェーズ 2 では描かない（フェーズ 1 で描き済み）。
- `Run` は `forward_lit_instanced`。`PerObjectCB::instanceBase = run.base`、フェーズ描画では `remapPlus1 = RemapRegion(phase) + run.base + 1`。
- `Single` は `unit.shaderId`。スキンならボーンを b3 へ `Map` する。

```cpp
if (phase >= 0) {
    dc->DrawIndexedInstancedIndirect(occlusion_.ArgsBuffer(),
        occlusion_.ArgsByteOffset(phase, static_cast<uint32_t>(unit.cmdIndex)));
} else {
    dc->DrawIndexed(lodRange.indexCount, lodRange.indexStart, 0);
}
```

描く index 範囲は `Mesh::LodRange(item.lod)` で LOD の段を選ぶ。

### `void ForwardPath::BindForwardLitFixed(dc, view, instSrv, remapSrv)`

`forward_lit` が前提にする固定バインド（VS / PS b0〜b2、PS t1〜t9、s0〜s2、VS t0 / t1、トポロジ、ラスタライザ）を張り直す。水面の後とサーフェスアイテムの後に呼ぶ。VS t0 を毎回張り直すのは、サーフェスの VS が名前解決で VS t0 に `Texture2D` を張ると、次の instanced run が型不一致で丸ごと消えるため（コメント「review-1 #2」）。

## 6. 前提と落とし穴

- **水面の後のバインド。** `WaterPass` は b1 / b2 を自前の CB に替え、PS t0〜t8 を null にし、Cull None を残す。半透明の前に `BindForwardLitFixed` を必ず呼ぶ（呼ばないと透明メッシュが水面の world 行列で描かれる）。
- **地形の位置。** 地形は不透明メッシュの直後、空の前に描く。深度を書くので「地形の向こうの空が塗られない」が成り立つ。地形の CB は b4 なので b0〜b2 は張り替わらない。
- **SRV の剥がし。** 最後に PS t1〜t8 を null にする。t9（見通しビット）は SRV 専用のテクスチャで UAV と衝突しないので剥がしていない。
- **インスタンシングの条件。** run にするのは `mat->shader == forward_lit` の非スキン不透明だけ。半透明はインスタンス化しない。
- **オクルージョンの履歴は経路ごと。** Forward と Deferred がそれぞれ `OcclusionCuller` を持つので、経路を切り替えた直後は履歴なし（欠けない側に倒れる）。

## 7. テスト

| テスト | 固定している性質 |
|---|---|
| `SurfaceMaterialSelfTest.cpp`（`src/Engine/Renderer/Shader/`） | `ForwardPath::Render` でのサーフェスアイテムと通常アイテムの混在、失敗時のマゼンタ |
| `OcclusionSelfTest.cpp` の `TestPathAB` / `TestStats` | Forward でもオクルージョン ON / OFF の画素一致と統計 |
| `WaterSurfaceSelfTest.cpp` | 水面 CB の供給と `useSurfaceRoute` 時の二重描画なし |

## 8. 関連

- [README](README.md)、[DeferredPath.md](DeferredPath.md)、[RenderTypes.md](RenderTypes.md)
- [Passes/空と環境光.md](../Passes/空と環境光.md)、[Passes/地形と水面.md](../Passes/地形と水面.md)、[Passes/深度ピラミッドとオクルージョン.md](../Passes/深度ピラミッドとオクルージョン.md)
- [ADR-007](../../../../adr/ADR-007-dual-render-path.md)、[ADR-029](../../../../adr/ADR-029-render-optimization.md)
