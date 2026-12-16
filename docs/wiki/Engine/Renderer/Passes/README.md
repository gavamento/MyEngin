# Renderer/Passes — 描画パス

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Renderer/Passes/`](../../../../../src/Engine/Renderer/Passes/)（55 ファイル） |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6（Renderer Specification）、§6.7、§6.8、§6.9、§6.14、§6.15、[ADR-029](../../../../adr/ADR-029-render-optimization.md)、[ADR-038](../../../../adr/ADR-038-culling.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

1 種類の描画処理を 1 クラスにまとめた「パス」の置き場所。各パスは自分のシェーダ・定数バッファ・ステート・中間テクスチャを所有し、`Init` / `Render`（または `Build`、`Upload`）/ `Shutdown` を持つ。

次は受け持たない。

- パスを呼ぶ順序の決定 → 経路（[Pipeline](../Pipeline/README.md) の `ForwardPath` / `DeferredPath`）と `RenderSystem`（[Engine/Engine/Rendering](../../Engine/Rendering/README.md)）
- GBuffer の書き込み、全画面の光パス、SSAO、デカール → `DeferredPath` の中（[Pipeline/DeferredPath.md](../Pipeline/DeferredPath.md)）
- ポストエフェクトのチェーン → [PostFx](../PostFx/README.md)（`TaaPass` はここにあるが、呼ぶのは `PostProcess`）
- レイトレーシング → [RayTracing](../RayTracing/README.md)
- HLSL の中身 → [Shaders](../../../Shaders/README.md)

パスは描画専用で、シミュレーションの状態に書き込まない。多くのヘッダに「決定論規約: sim には触れない」「描画専用でハッシュ非対象」と明記されている。

## 2. 構成ファイル

パスを系統ごとに分け、系統ごとに分割ページを用意した。

| 系統 | ページ |
|---|---|
| 影（CSM、局所ライトのアトラス） | [影.md](影.md) |
| 空と環境光（スカイボックス、IBL のベイク） | [空と環境光.md](空と環境光.md) |
| 深度ピラミッドとオクルージョン（HZB、GPU オクルージョン） | [深度ピラミッドとオクルージョン.md](深度ピラミッドとオクルージョン.md) |
| スクリーンスペース（SSR、TAA） | [スクリーンスペース.md](スクリーンスペース.md) |
| ボリューム（フロクセル、かき乱しフィールド、音響の残光） | [ボリューム.md](ボリューム.md) |
| 地形と水面 | [地形と水面.md](地形と水面.md) |
| 2D とエディタ補助（Sprite2D、ピッキング、補助線、グループマスク） | [2Dとエディタ補助.md](2Dとエディタ補助.md) |

| ファイル | 系統 | 役割 |
|---|---|---|
| [`ShadowPass.h`](../../../../../src/Engine/Renderer/Passes/ShadowPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/ShadowPass.cpp) | 影 | 平行光の CSM 3 カスケード（`Texture2DArray`） |
| [`ShadowAtlas.h`](../../../../../src/Engine/Renderer/Passes/ShadowAtlas.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/ShadowAtlas.cpp) | 影 | スポット・点光源の影を 4096² の 1 枚にタイルで詰める |
| [`SkyboxPass.h`](../../../../../src/Engine/Renderer/Passes/SkyboxPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/SkyboxPass.cpp) | 空 | グラデーション / キューブ / パノラマの空、Forward の背景の霧 |
| [`EnvMapBaker.h`](../../../../../src/Engine/Renderer/Passes/EnvMapBaker.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/EnvMapBaker.cpp) | 空 | IBL（irradiance、GGX プリフィルタ、BRDF LUT）の GPU ベイク |
| [`SkyResolve.h`](../../../../../src/Engine/Renderer/Passes/SkyResolve.h) | 空 | 空の描画モードと RT の空入力を決める純関数 |
| [`HzbPass.h`](../../../../../src/Engine/Renderer/Passes/HzbPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/HzbPass.cpp) | 深度 | 深度の min-Z / max-Z ピラミッド |
| [`HzbDebugPass.h`](../../../../../src/Engine/Renderer/Passes/HzbDebugPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/HzbDebugPass.cpp) | 深度 | ピラミッドの 1 段を全画面に表示 |
| [`OcclusionCullPass.h`](../../../../../src/Engine/Renderer/Passes/OcclusionCullPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/OcclusionCullPass.cpp) | 深度 | `OcclusionCuller`。2 フェーズの GPU オクルージョン |
| [`OcclusionMath.h`](../../../../../src/Engine/Renderer/Passes/OcclusionMath.h) | 深度 | AABB の投影と判定の純関数（HLSL の CPU 鏡） |
| [`OcclusionSelfTest.h`](../../../../../src/Engine/Renderer/Passes/OcclusionSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/OcclusionSelfTest.cpp) | 深度 | GPU オクルージョンの回帰テスト |
| [`SsrPass.h`](../../../../../src/Engine/Renderer/Passes/SsrPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/SsrPass.cpp) | 画面 | 階層 Z トレースのスクリーンスペース反射 |
| [`TaaPass.h`](../../../../../src/Engine/Renderer/Passes/TaaPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/TaaPass.cpp) | 画面 | テンポラル AA |
| [`FroxelPass.h`](../../../../../src/Engine/Renderer/Passes/FroxelPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/FroxelPass.cpp) | ボリューム | フロクセルの注入 → テンポラル → 前方積分 |
| [`DisturbanceFieldPass.h`](../../../../../src/Engine/Renderer/Passes/DisturbanceFieldPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/DisturbanceFieldPass.cpp) | ボリューム | かき乱しフィールドの 2D 層をテクスチャ配列へ転送、地面の霧の束縛 |
| [`DisturbanceVolumePass.h`](../../../../../src/Engine/Renderer/Passes/DisturbanceVolumePass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/DisturbanceVolumePass.cpp) | ボリューム | かき乱しフィールドの Volume を `Texture3D` へ転送 |
| [`DisturbanceNoise.h`](../../../../../src/Engine/Renderer/Passes/DisturbanceNoise.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/DisturbanceNoise.cpp) | ボリューム | 霧のノイズの CB を詰める `PackDisturbanceNoise` |
| [`AcousticVolumePass.h`](../../../../../src/Engine/Renderer/Passes/AcousticVolumePass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/AcousticVolumePass.cpp) | ボリューム | 音響の残光と見通しビットを 3D テクスチャへ転送 |
| [`TerrainPass.h`](../../../../../src/Engine/Renderer/Passes/TerrainPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/TerrainPass.cpp) | 地形・水面 | 地形チャンク（GBuffer 版と Forward 版） |
| [`WaterPass.h`](../../../../../src/Engine/Renderer/Passes/WaterPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/WaterPass.cpp) | 地形・水面 | Gerstner 波の水面 |
| [`WaterSurfaceSelfTest.h`](../../../../../src/Engine/Renderer/Passes/WaterSurfaceSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/WaterSurfaceSelfTest.cpp) | 地形・水面 | 水面のサーフェス経路の回帰テスト |
| [`Sprite2DPass.h`](../../../../../src/Engine/Renderer/Passes/Sprite2DPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/Sprite2DPass.cpp) | 2D | 2D スプライト、2D ライト、2D 影、ステンシルマスク |
| [`Sprite2DDrawList.h`](../../../../../src/Engine/Renderer/Passes/Sprite2DDrawList.h) | 2D | `Sprite2DPass` へ渡す描画リストの型 |
| [`PixelPerfectBlitPass.h`](../../../../../src/Engine/Renderer/Passes/PixelPerfectBlitPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/PixelPerfectBlitPass.cpp) | 2D | 低解像度 RT を整数倍で画面へ貼る |
| [`EditorLinePass.h`](../../../../../src/Engine/Renderer/Passes/EditorLinePass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/EditorLinePass.cpp) | エディタ | グリッド・ワイヤ・デバッグ線 |
| [`NavFillPass.h`](../../../../../src/Engine/Renderer/Passes/NavFillPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/NavFillPass.cpp) | エディタ | ナビメッシュの半透明の塗り |
| [`PickingPass.h`](../../../../../src/Engine/Renderer/Passes/PickingPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/PickingPass.cpp) | エディタ | マウスピッキング（ID を `R32_UINT` へ描いて 1 画素読み戻す） |
| [`GhostMeshPass.h`](../../../../../src/Engine/Renderer/Passes/GhostMeshPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/GhostMeshPass.cpp) | エディタ | 分岐実行のゴーストを半透明で重ねる |
| [`UiBoardPass.h`](../../../../../src/Engine/Renderer/Passes/UiBoardPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/UiBoardPass.cpp) | エディタ | UI を別 RT に描いてシーンビューの板として合成 |
| [`GroupMaskPass.h`](../../../../../src/Engine/Renderer/Passes/GroupMaskPass.h) / [`.cpp`](../../../../../src/Engine/Renderer/Passes/GroupMaskPass.cpp) | ポスト入力 | 描画グループ単位の可視マスク（Custom Stencil 相当） |

## 3. 全体図（パスの所有者）

```mermaid
flowchart LR
    RS["RenderSystem"] --> SP["ShadowPass"]
    RS --> SA["ShadowAtlas"]
    RS --> EB["EnvMapBaker"]
    RS --> FP["FroxelPass"]
    RS --> DF["DisturbanceFieldPass<br>DisturbanceVolumePass"]
    RS --> AV["AcousticVolumePass"]
    RS --> S2["Sprite2DPass"]
    RS --> GM["GroupMaskPass"]
    RS --> EL["EditorLinePass<br>NavFillPass<br>PixelPerfectBlitPass"]
    FWD["ForwardPath"] --> SK["SkyboxPass<br>TerrainPass<br>WaterPass"]
    FWD --> OC["OcclusionCuller"]
    DEF["DeferredPath"] --> SK
    DEF --> OC
    DEF --> HZ["HzbPass / SsrPass"]
    PP["PostProcess"] --> TA["TaaPass"]
    SV["SceneViewWindow<br>（Editor）"] --> ED["PickingPass<br>GhostMeshPass<br>UiBoardPass"]
```

所有者は Grep で確認した（`RenderSystem.h` のメンバー、`DeferredPath.h` / `ForwardPath.h` のメンバー、`PostProcess.h`、`SceneViewWindow.h`）。`OcclusionCuller` は内部に `HzbPass`（max-Z）を viewKey ごとに持つ。

## 4. 1 Frame の中でのパスの実行順

`RenderSystem::Render` と経路の `Render` の呼び出し順をそのまま並べた（Deferred の場合）。Forward は破線の箱の部分が [Pipeline/ForwardPath.md](../Pipeline/ForwardPath.md) の順序に入れ替わる。

```mermaid
flowchart TD
    P1["DisturbanceFieldPass::Upload<br>DisturbanceVolumePass::Upload"] --> P2["ShadowPass::Render<br>（3 カスケード）"]
    P2 --> P3["ShadowAtlas::Render<br>（局所ライト）"]
    P3 --> P4["EnvMapBaker::GetFor*<br>（キャッシュ。初回だけベイク）"]
    P4 --> P5["FroxelPass::Render<br>注入 → テンポラル → 積分"]
    P5 --> P6["AcousticVolumePass::Upload"]
    P6 --> D1["DeferredPath: GBuffer<br>+ OcclusionCuller + TerrainPass::RenderGBuffer"]
    D1 --> D2["デカール → SSAO"]
    D2 --> D3["HzbPass::Build（min-Z）"]
    D3 --> D4["光パス → SkyboxPass::Render"]
    D4 --> D5["SsrPass::Render"]
    D5 --> D6["サーフェス段 → Forward 専用不透明<br>→ WaterPass::Render → 半透明"]
    D6 --> Q1["Sprite2DPass::Render<br>→ VFX → パーティクル"]
    Q1 --> Q2["GroupMaskPass::Render<br>→ PostProcess（TaaPass::Run を含む）"]
    Q2 --> Q3["NavFillPass / EditorLinePass"]
    Q3 --> Q4["PixelPerfectBlitPass::Blit<br>（低解像度 RT のとき）"]
```

`ShadowPass` はフロクセルや IBL より前に呼ばれる。`ShadowPass.h` のコメントは、このため影エントリ用の `MyEnginePerFrame` を全 0 で運用すると書いている（光・霧・IBL はまだ `RenderView` に埋まっていない）。エディタ専用のパス（`PickingPass`、`GhostMeshPass`、`UiBoardPass`）は `SceneViewWindow` が本描画の後に呼ぶ。

## 5. パスの一覧（入力・出力・シェーダ）

| パス | 入力 | 出力（形式） | シェーダ（`assets/shaders/`） |
|---|---|---|---|
| `ShadowPass` | カスケードごとの不透明キュー、`lightViewProj` | `Texture2DArray` 3 枚（`R32_TYPELESS`、DSV `D32_FLOAT`、SRV `R32_FLOAT`）、既定 2048² | `shadow_depth`、`shadow_depth_instanced`、`shadow_depth_skinned` |
| `ShadowAtlas` | 不透明キュー、`ShadowTile` の列 | 4096² `R32_TYPELESS` 1 枚（タイル 1024²） | 同上 |
| `SkyboxPass` | `RenderView` の空設定、t7 フロクセル | `view.rtv`（深度 1.0 の画素だけ） | `skybox`、`skybox_cubemap`、`skybox_panoramic`、`forward_background_fog` |
| `EnvMapBaker` | スカイの cubemap / パノラマ / 3 色 | irradiance 32² cube、prefiltered 128² cube 5 mip（`R16G16B16A16_FLOAT`）、BRDF LUT 256²（`R16G16_FLOAT`） | `ibl_irradiance`、`ibl_prefilter`、`brdf_lut` |
| `HzbPass` | `view.depthSRV` | ミップ付き `R32_FLOAT`（UAV / SRV を段ごとに持つ） | `hzb_reduce.cs`（Min）、`hzb_reduce_max.cs`（Max） |
| `HzbDebugPass` | HZB | `view.rtv` | `debug_hzb` |
| `OcclusionCuller` | 項目の AABB、コマンド、深度 | 間接描画の引数バッファ、remap、可視ビット | `occlusion_cull.cs` |
| `SsrPass` | HZB、GBuffer、SSAO、シーン色のコピー | `view.rtv` へ加算 | `ssr_trace` |
| `TaaPass` | 今の HDR、前の TAA 結果、画面速度 | 履歴の ping-pong RT（フル解像度 HDR） | `postfx_taa` |
| `FroxelPass` | ライト、影、かき乱しフィールド | 160x90x64 の `R16G16B16A16_FLOAT` 3D テクスチャ | `froxel_inject.cs`、`froxel_temporal.cs`、`froxel_integrate.cs` |
| `TerrainPass` | `view.terrain`、スプラット、レイヤ 4 枚 | GBuffer または `view.rtv` | `deferred_terrain`、`forward_terrain` |
| `WaterPass` | `view.water`、空、影、IBL、フロクセル、RT 反射 | `view.rtv`（アルファブレンド） | `water_surface` |
| `Sprite2DPass` | `Sprite2DDrawList` | `view.rtv`（アルファブレンド） | `sprite2d`、`sprite2d_light`、`sprite2d_shadow`、`sprite2d_normal` |
| `PixelPerfectBlitPass` | 低解像度 RT | 画面の RTV | `sprite2d_blit` |
| `EditorLinePass` / `NavFillPass` | 線分 / 三角形の頂点 | 指定の RTV | `editor_line` |
| `PickingPass` | `World` の MeshRenderer | `R32_UINT` + 深度、1 画素の読み戻し | `picking` |
| `GhostMeshPass` | `(Mesh, world, 色)` の列 | 指定の RTV | `ghost_mesh` |
| `UiBoardPass` | UI の描画結果 | 板用 RT（RGBA8 ミップ付き）→ 指定の RTV | `ui_board` |
| `GroupMaskPass` | グループ付きの不透明物、シーン深度 | RGBA8 2 枚 + `R32G32_FLOAT`（zlimit） | `group_mask`、`group_mask_skinned`、`group_mask_resolve` |

## 6. 共通の作法

- **失敗しても続行する。** 経路の `Init` は、パスの初期化に失敗しても描画を止めない（`DeferredPath::Init` の「失敗しても続行 (空が clearColor になるだけ)」など）。障害の局所化（AGENTS.md §3.4）の実装である。
- **何も無ければ 1 命令も出さない。** 地形・水面・デカール・Sprite2D・オクルージョンの統計などは、対象が空なら状態にも触れずに return する。既定シーンの golden がビット一致する根拠になっている。
- **遅延 Init。** `ShadowAtlas`（64 MB）、`FroxelPass`（7 MB）、`Sprite2DPass`、`EditorLinePass`、`NavFillPass`、`PixelPerfectBlitPass` は、使う物が現れるまで確保しない。
- **スロットの予約。** 地形は t20 以降、地面の霧は t32 以降と b6〜b8・s8〜s9 を使い、ホストのパスが使う若い番号と重ならないようにしている（`TerrainPass.h`、`DisturbanceFieldPass.h`）。
- **使い終わった SRV を剥がす。** UAV と SRV の二重バインドは D3D が黙って片方を外すので、各パスは描画後に自分が張った SRV を null に戻す。

## 7. テスト

| テスト | 対象 | 固定している性質 |
|---|---|---|
| `RunOcclusionSelfTest`（[`OcclusionSelfTest.cpp`](../../../../../src/Engine/Renderer/Passes/OcclusionSelfTest.cpp)） | HZB、`OcclusionCuller` | max-Z の縮小の被覆、AABB 投影の境界値、GPU と CPU の一致、経路ごとの ON / OFF 画素一致、作成失敗の局所化 |
| `RunWaterSurfaceSelfTest`（[`WaterSurfaceSelfTest.cpp`](../../../../../src/Engine/Renderer/Passes/WaterSurfaceSelfTest.cpp)） | 水面、`ShadowPass` | `MyEngineWater` と水面時刻の供給、`useSurfaceRoute` 時の二重描画なし、波の本数 |

ほかに、このフォルダ外のテストがパスの純関数を検査する。`SsrSelfTest`（`SsrCellAdvance` など）、`HzbSelfTest`（`HzbReduceSpan`）、`TerrainSelfTest`（`TerrainDrawOrderLess`）、`ProbeBakerSelfTest`（`CubeFace`）、`DisturbanceFieldSelfTest`、`GroupMaskSelfTest`、`Line2DSelfTest`。それぞれ各ヘッダのコメントで名前を確認した。

## 8. 関連

- [Pipeline](../Pipeline/README.md)、[Pipeline/DeferredPath.md](../Pipeline/DeferredPath.md)、[Pipeline/ForwardPath.md](../Pipeline/ForwardPath.md)、[Pipeline/RenderTypes.md](../Pipeline/RenderTypes.md)
- [Engine/Engine/Rendering](../../Engine/Rendering/README.md)、[PostFx](../PostFx/README.md)、[RayTracing](../RayTracing/README.md)、[Device](../Device/README.md)、[Shader](../Shader/README.md)、[Shaders](../../../Shaders/README.md)
- [engine_spec.md](../../../../../engine_spec.md) §6、[ADR-029](../../../../adr/ADR-029-render-optimization.md)、[ADR-038](../../../../adr/ADR-038-culling.md)
