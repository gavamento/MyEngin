# Engine/Engine/Rendering — World から描画リストを作り、Renderer 層のパスへ渡す

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Rendering/`](../../../../../src/Engine/Engine/Rendering)（直下 46 ファイル、約 12,500 行。`Sprite2D/` は別ページ） |
| 層 | Engine（D3D の型は `RenderSystem` 内で Renderer 層の型を通して扱う） |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6.3、§6.15、[ADR-029 描画の軽量化](../../../../adr/ADR-029-render-optimization.md)、[ADR-038 カリング](../../../../adr/ADR-038-culling.md)、[ADR-033 2D レーン](../../../../adr/ADR-033-2d-lane.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

シーン（`World`）の状態から、その Frame に描くものを集め、Renderer 層（[Renderer/Pipeline](../../Renderer/Pipeline/README.md)）の `ForwardPath` / `DeferredPath` へ渡す。入口は `RenderSystem::Render`。

- 描画専用で、sim の状態とハッシュには書かない（例外は `Camera2DFollow` で、これは sim のコード。[カメラ.md](カメラ.md)）。
- 収集: メッシュ、地形、デカール、水面、ライト、影の対象、スキンのパレット、2D。
- 最適化: 視錐台・距離・画面サイズのカリング、LOD、URO（スキンの更新間引き）、GPU オクルージョンの入力。
- 周辺機能: カメラの選択、ピクセルパーフェクト、反射プローブの焼き込み、描画統計のダンプ、表面とルックの上書き。

固定 60 Hz の Tick と、描画の Frame は別である。`RenderSystem` は Frame ごとに呼ばれ、補間係数（`interpAlpha`）で Tick 間を補間する。同じ Tick の状態から、描画 FPS に依らず同じゲーム結果になる。

## 2. 構成ファイル

直下の 46 ファイルすべてと、記述先。

| ファイル | 役割 | 記述先 |
|---|---|---|
| [`RenderSystem.h`](../../../../../src/Engine/Engine/Rendering/RenderSystem.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/RenderSystem.cpp) | 描画の司令塔。`Render` の段の並び、`FrameTarget` | [RenderSystem.md](RenderSystem.md)、[収集とカリング.md](収集とカリング.md) |
| [`LightSelection.h`](../../../../../src/Engine/Engine/Rendering/LightSelection.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/LightSelection.cpp) | ライトの選択と並び | [影とライト.md](影とライト.md) |
| [`ShadowCullSelfTest.h`](../../../../../src/Engine/Engine/Rendering/ShadowCullSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/ShadowCullSelfTest.cpp) | 影のカリングのテスト | [影とライト.md](影とライト.md) |
| [`SkinPaletteCache.h`](../../../../../src/Engine/Engine/Rendering/SkinPaletteCache.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/SkinPaletteCache.cpp) | スキンのパレットの、ビューをまたぐキャッシュ | [スキンとURO.md](スキンとURO.md) |
| [`SkinPaletteCacheSelfTest.h`](../../../../../src/Engine/Engine/Rendering/SkinPaletteCacheSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/SkinPaletteCacheSelfTest.cpp) | 同テスト | [スキンとURO.md](スキンとURO.md) |
| [`SkinBoundsSelfTest.h`](../../../../../src/Engine/Engine/Rendering/SkinBoundsSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/SkinBoundsSelfTest.cpp) | スキンの保守的 AABB のテスト | [スキンとURO.md](スキンとURO.md) |
| [`DistanceCull.h`](../../../../../src/Engine/Engine/Rendering/DistanceCull.h) | 距離カリングの純関数 | [収集とカリング.md](収集とカリング.md) |
| [`DistanceCullSelfTest.h`](../../../../../src/Engine/Engine/Rendering/DistanceCullSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/DistanceCullSelfTest.cpp) | 同テスト | [収集とカリング.md](収集とカリング.md) |
| [`TerrainSystem.h`](../../../../../src/Engine/Engine/Rendering/TerrainSystem.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/TerrainSystem.cpp) | 地形のチャンクメッシュと LOD | [地形とプローブ.md](地形とプローブ.md) |
| [`ProbeBaker.h`](../../../../../src/Engine/Engine/Rendering/ProbeBaker.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/ProbeBaker.cpp) | 反射プローブの焼き込み | [地形とプローブ.md](地形とプローブ.md) |
| [`CameraSelect.h`](../../../../../src/Engine/Engine/Rendering/CameraSelect.h) | カメラの選択規則 | [カメラ.md](カメラ.md) |
| [`CameraSelectSelfTest.h`](../../../../../src/Engine/Engine/Rendering/CameraSelectSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/CameraSelectSelfTest.cpp) | 同テスト | [カメラ.md](カメラ.md) |
| [`Camera2DFollow.h`](../../../../../src/Engine/Engine/Rendering/Camera2DFollow.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/Camera2DFollow.cpp) | 2D カメラの追従（sim 側） | [カメラ.md](カメラ.md) |
| [`Camera2DFollowSelfTest.h`](../../../../../src/Engine/Engine/Rendering/Camera2DFollowSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/Camera2DFollowSelfTest.cpp) | 同テスト | [カメラ.md](カメラ.md) |
| [`CullingSettings.h`](../../../../../src/Engine/Engine/Rendering/CullingSettings.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/CullingSettings.cpp) | カリング設定の読み書き | [設定と統計とルック.md](設定と統計とルック.md) |
| [`RenderPathSetting.h`](../../../../../src/Engine/Engine/Rendering/RenderPathSetting.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/RenderPathSetting.cpp) | Forward / Deferred の起動設定 | [設定と統計とルック.md](設定と統計とルック.md) |
| [`RenderStatsDump.h`](../../../../../src/Engine/Engine/Rendering/RenderStatsDump.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/RenderStatsDump.cpp) | 描画統計の JSON | [設定と統計とルック.md](設定と統計とルック.md) |
| [`RenderStatsSelfTest.h`](../../../../../src/Engine/Engine/Rendering/RenderStatsSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/RenderStatsSelfTest.cpp) | 同テスト | [設定と統計とルック.md](設定と統計とルック.md) |
| [`SurfaceOverride.h`](../../../../../src/Engine/Engine/Rendering/SurfaceOverride.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/SurfaceOverride.cpp) | 表面の上書きの解決と派生マテリアルの鍵 | [設定と統計とルック.md](設定と統計とルック.md) |
| [`SurfaceOverrideSelfTest.h`](../../../../../src/Engine/Engine/Rendering/SurfaceOverrideSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/SurfaceOverrideSelfTest.cpp) | 同テスト | [設定と統計とルック.md](設定と統計とルック.md) |
| [`LookOverride.h`](../../../../../src/Engine/Engine/Rendering/LookOverride.h) | ビュー単位のルックの重ね | [設定と統計とルック.md](設定と統計とルック.md) |
| [`DebugDraw.h`](../../../../../src/Engine/Engine/Rendering/DebugDraw.h) | デバッグ線と塗りの頂点の POD | [設定と統計とルック.md](設定と統計とルック.md) |
| [`GroupMaskSelfTest.h`](../../../../../src/Engine/Engine/Rendering/GroupMaskSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/GroupMaskSelfTest.cpp) | ポストの物単位（RenderGroup）のテスト | [設定と統計とルック.md](設定と統計とルック.md) |
| [`StandardSurfaceSelfTest.h`](../../../../../src/Engine/Engine/Rendering/StandardSurfaceSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/StandardSurfaceSelfTest.cpp) | 標準表面シェーダー 9 本のテスト | [設定と統計とルック.md](設定と統計とルック.md) |
| [`WaterWaveSelfTest.h`](../../../../../src/Engine/Engine/Rendering/WaterWaveSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/WaterWaveSelfTest.cpp) | 水面波（Gerstner 波）のテスト | [設定と統計とルック.md](設定と統計とルック.md) |

`Sprite2D/` の 14 ファイルは [Sprite2D/README.md](Sprite2D/README.md)。

## 3. ページ構成

| ページ | 内容 |
|---|---|
| [RenderSystem.md](RenderSystem.md) | `Render` の段の順序、`FrameTarget`、`FrameContext`、ビュー別の状態 |
| [収集とカリング.md](収集とカリング.md) | `CollectDrawables`、視錐台・距離・画面サイズのカリング、LOD、BVH を採らなかった理由（ADR-038） |
| [影とライト.md](影とライト.md) | ライトの選択、CSM、局所影のアトラス |
| [スキンとURO.md](スキンとURO.md) | スキンのパレット、URO、保守的 AABB（ADR-029） |
| [地形とプローブ.md](地形とプローブ.md) | 地形のチャンクと LOD、反射プローブの焼き込み |
| [カメラ.md](カメラ.md) | カメラの選択、`Camera2DFollow`、ピクセルパーフェクト |
| [設定と統計とルック.md](設定と統計とルック.md) | カリング設定、レンダーパス設定、統計ダンプ、表面とルックの上書き、描画系のセルフテスト |
| [Sprite2D/README.md](Sprite2D/README.md) | 2D レーン（スプライト、線、形状、タイル、2D ライト）の収集とソート |

## 4. 全体図

World から Renderer 層のパスへ渡るまでの経路。

```mermaid
flowchart TB
    subgraph W["World の状態"]
        T["Transform と Mesh<br>Skinned Decal Water"]
        L["Light Camera"]
        S2["2D コンポーネント"]
    end
    subgraph RS["RenderSystem::Render"]
        P1["ResolveCamera<br>ResolveFxStack"]
        P2["CollectLights"]
        P3["CollectDrawables<br>カリング LOD スキン"]
        P4["RenderCascadeShadows<br>AllocateShadowAtlas"]
        P5["queue_.Sort"]
    end
    T --> P3
    L --> P1
    L --> P2
    P1 --> P2
    P2 --> P3
    P3 --> P4
    P4 --> P5
    P5 --> PATH["ForwardPath または DeferredPath<br>Renderer 層"]
    PATH --> PX["DrawParticlesAndVfx<br>Sprite2D VFX particles"]
    S2 --> PX
    PX --> POST["ResolvePost<br>DrawDebugOverlay"]
```

`RenderSystem::Render` の段の順序は [RenderSystem.md](RenderSystem.md) の段の表にある。

## 5. 最適化の要点（ADR-029、ADR-038）

詳細は各ページ。ここでは全体の方針だけを書く。

| 項目 | 決定 | ページ |
|---|---|---|
| sim に入れない | LOD、オクルージョン、URO、カリングはすべて描画側で、ハッシュに入らない（ADR-029 背景 1） | 各ページ |
| 既定の絵を変えない | LOD はオプトイン。オクルージョンは保守的。URO は閾値より近い物は毎 Tick | [スキンとURO.md](スキンとURO.md) |
| カリングの段 | 視錐台、距離、画面サイズの順に落とし、理由は 1 つだけ数える。段 1 は直列で候補を集め、段 2 は `ParallelRanges`（粒度 256）で判定し、段 3 は直列で積む | [収集とカリング.md](収集とカリング.md) |
| BVH を採らない | 視錐台の判定は全体の 3.7%（K=16 で 0.477 ms）で、段 1 が約 62%。効果が小さいため | [収集とカリング.md](収集とカリング.md) |
| 視錐台スイッチ OFF でも不変 | OFF でも影の候補、CSM のフィット、前フレームの描画記録は ON と同じ（ADR-038 D3） | [収集とカリング.md](収集とカリング.md) |
| 2D のカリング | `OrthoWorldBounds` の矩形で判定。透視と視差の繰り返しは落とさない（D13、D14） | [Sprite2D/README.md](Sprite2D/README.md) |
| 性能ゲートは決定的な数だけ | `--render-stats-dump` の `counts` は Debug、Release、WARP で一致する。ms は参考値 | [設定と統計とルック.md](設定と統計とルック.md) |

## 6. 前提と落とし穴

- **Render は再入しない**。`ProbeBaker` は専用の `RenderSystem` を持つ（[地形とプローブ.md](地形とプローブ.md)）。
- **ビューごとの状態**: 前フレームの VP、LOD の履歴、画面サイズカリングの履歴、カリング固定は `viewKey`（0 = 履歴なし、1 = Runtime、2 = SceneView、3 = GameView）で別の配列に持つ。
- **カリングの `projNoJitter`**: カリング、カスケードのフィット、前フレームの VP は、TAA のジッタを除いた射影を使う。
- **ADR と実装の差**: ADR-029 決定 4-1 は、局所影のアトラスが画面外のキャスターを描かないと書く。ADR-038 D4 がこれを直し、現在の実装は描く。
- **`Camera2DFollow` だけが sim 側のコード**で、ハッシュに載る。ここへ描画の都合を持ち込まない。
- ファイルを追加したら、`tools\gen_project_files.ps1` でソース一覧を更新する（AGENTS.md 第 7 章）。

## 7. テスト

セルフテストは `Editor.exe --selftest`（既定は fast 層）、`--selftest-full`、`MYE_SELFTEST_ONLY=<名,...>` で実行する。このフォルダのテストの一覧は次のとおり。

| テスト | 対象 | ページ |
|---|---|---|
| `DistanceCullSelfTest` | 距離カリング | [収集とカリング.md](収集とカリング.md) |
| `ShadowCullSelfTest` | 影のカリング | [影とライト.md](影とライト.md) |
| `SkinPaletteCacheSelfTest`、`SkinBoundsSelfTest` | スキンのキャッシュと AABB | [スキンとURO.md](スキンとURO.md) |
| `CameraSelectSelfTest`、`Camera2DFollowSelfTest` | カメラ | [カメラ.md](カメラ.md) |
| `RenderStatsSelfTest`、`SurfaceOverrideSelfTest`、`GroupMaskSelfTest`、`StandardSurfaceSelfTest`、`WaterWaveSelfTest` | 統計、表面、ポスト、水面 | [設定と統計とルック.md](設定と統計とルック.md) |
| `Line2DSelfTest`、`Sprite2DAssetSelfTest`、`SpriteShapeSelfTest` | 2D | [Sprite2D/README.md](Sprite2D/README.md) |
| `LightSelectionSelfTest`、`TerrainSelfTest`、`ProbeBakerSelfTest`、`DecalSelfTest` | `src/Editor/SelfTest/` にある（このフォルダの外） | [影とライト.md](影とライト.md)、[地形とプローブ.md](地形とプローブ.md) |

決定性の確認は `tools\replay_verify.bat`、カリングの確認は ADR-038 が挙げる `tools\cull_verify.bat`。

## 8. 関連

- [Renderer/Pipeline](../../Renderer/Pipeline/README.md)（`ForwardPath`、`DeferredPath`。このフォルダの出力先。重複して書かない）
- [Particles](../Particles/README.md)、[Animation](../Animation/README.md)、[Tilemap](../Tilemap/README.md)
- [ADR-029](../../../../adr/ADR-029-render-optimization.md)、[ADR-033](../../../../adr/ADR-033-2d-lane.md)、[ADR-038](../../../../adr/ADR-038-culling.md)
