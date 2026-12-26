# シェーダー（`assets/shaders/`）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`assets/shaders/`](../../../assets/shaders/) の `.hlsl` / `.hlsli`（`.meta` は除く） |
| 関連 | [Renderer（パス側）](../Engine/Renderer/README.md)、[Shader（コンパイル）](../Engine/Renderer/Shader/README.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

エンジンの HLSL の全部。C++ のパスが何をいつ描くかを決め、ここが画素と要素の計算をする。
ファイル単位のコンパイル、キャッシュ、ホットリロードは [Shader](../Engine/Renderer/Shader/README.md) を参照。

## 2. ページ一覧

| ページ | 内容 |
|---|---|
| [ジオメトリと補助描画](ジオメトリと補助描画.md) | GBuffer、Forward、デカール、グループマスク、ピッキング、デバッグ |
| [ライティングとBRDF](ライティングとBRDF.md) | BRDF、IBL、プローブ、フォグ、空 |
| [影](影.md) | CSM と影アトラス |
| [スクリーンスペースと遮蔽](スクリーンスペースと遮蔽.md) | SSAO、HZB、SSR、遮蔽カリング |
| [ポストエフェクト](ポストエフェクト.md) | TAA、DoF、ブルーム、露出、トーンマップ、FXAA |
| [ユーザーポスト](ユーザーポスト.md) | `*.post.hlsl` |
| [サーフェスシェーダー](サーフェスシェーダー.md) | `*.surface.hlsl` と `MyEngineSurface*.hlsli` |
| [地形と水面](地形と水面.md) | 地形のスプラットと水面の波 |
| [ボリュームと霧](ボリュームと霧.md) | フロクセル、地面の霧、かき乱し、音響の残光 |
| [パーティクル](パーティクル.md) | CPU / GPU の粒子、ソート、VFX |
| [レイトレーシング](レイトレーシング.md) | BVH、GI、反射、影、SVGF、ReSTIR |
| [2DとUI](2DとUI.md) | Sprite2D、UI、SDF 文字 |
| [カーネル](カーネル.md) | `Compute.ForEach` のカーネル |

## 3. ファイル索引

| ファイル | ページ |
|---|---|
| `common.hlsli`、`deferred_light.hlsl`、`ibl_common.hlsli`、`ibl_irradiance.hlsl`、`ibl_prefilter.hlsl`、`brdf_lut.hlsl`、`skybox.hlsl`、`skybox_cubemap.hlsl`、`skybox_panoramic.hlsl` | [ライティングとBRDF](ライティングとBRDF.md) |
| `deferred_gbuffer.hlsl`、`deferred_gbuffer_instanced.hlsl`、`deferred_gbuffer_skinned.hlsl`、`forward_lit.hlsl`、`forward_lit_instanced.hlsl`、`forward_skinned.hlsl`、`decal_project.hlsl`、`group_mask.hlsl`、`group_mask_skinned.hlsl`、`group_mask_common.hlsli`、`group_mask_fullscreen.hlsli`、`group_mask_composite.hlsl`、`group_mask_dilate.hlsl`、`group_mask_resolve.hlsl`、`picking.hlsl`、`editor_line.hlsl`、`ghost_mesh.hlsl`、`debug_velocity.hlsl`、`debug_hzb.hlsl` | [ジオメトリと補助描画](ジオメトリと補助描画.md) |
| `shadow_depth.hlsl`、`shadow_depth_instanced.hlsl`、`shadow_depth_skinned.hlsl` | [影](影.md) |
| `ssao.hlsl`、`ssao_blur.hlsl`、`ssr_trace.hlsl`、`hzb_reduce.cs.hlsl`、`hzb_reduce_max.cs.hlsl`、`occlusion_cull.cs.hlsl` | [スクリーンスペースと遮蔽](スクリーンスペースと遮蔽.md) |
| `postfx_taa.hlsl`、`postfx_dof_prefilter.hlsl`、`postfx_dof_gather.hlsl`、`postfx_dof_composite.hlsl`、`postfx_motionblur.hlsl`、`postfx_hist.cs.hlsl`、`postfx_hist_reduce.cs.hlsl`、`postfx_bright.hlsl`、`postfx_blur.hlsl`、`postfx_godray_mask.hlsl`、`postfx_godray_blur.hlsl`、`postfx_tonemap.hlsl`、`postfx_fxaa.hlsl` | [ポストエフェクト](ポストエフェクト.md) |
| `ProjectPostCommon.hlsli`、`MyTint.post.hlsl`、`CrtScanline.post.hlsl`、`StdDither.post.hlsl`、`StdFilmGrain.post.hlsl`、`StdGrayscale.post.hlsl`、`StdHalftone.post.hlsl`、`StdHueShift.post.hlsl`、`StdKuwahara.post.hlsl`、`StdLensDistortion.post.hlsl`、`StdOutline.post.hlsl`、`StdPixelate.post.hlsl`、`StdPosterize.post.hlsl`、`StdRadialBlur.post.hlsl`、`StdSharpen.post.hlsl`、`project_post_blit.hlsl`、`project_post_magenta.hlsl` | [ユーザーポスト](ユーザーポスト.md) |
| `MyEngineSurface.hlsli`、`MyEngineSurfaceEntries.hlsli`、`MyEngineSurfaceSprite.hlsli`、`MyEngineSurfaceSpriteEntries.hlsli`、`surface_error.hlsl`、`StdDissolve.surface.hlsl`、`StdHologram.surface.hlsl`、`StdMatcap.surface.hlsl`、`StdPulse.surface.hlsl`、`StdRim.surface.hlsl`、`StdToon.surface.hlsl`、`StdTriplanar.surface.hlsl`、`StdUvScroll.surface.hlsl`、`StdWobble.surface.hlsl`、`ToonFlat.surface.hlsl`、`GrassField.surface.hlsl`、`WaterGerstner.surface.hlsl`、`SpriteFx.surface.hlsl` | [サーフェスシェーダー](サーフェスシェーダー.md) |
| `deferred_terrain.hlsl`、`forward_terrain.hlsl`、`terrain_common.hlsli`、`terrain_trail.hlsli`、`water_surface.hlsl` | [地形と水面](地形と水面.md) |
| `froxel_common.hlsli`、`froxel_clear.cs.hlsl`、`froxel_inject.cs.hlsl`、`froxel_temporal.cs.hlsl`、`froxel_integrate.cs.hlsl`、`ground_fog.hlsli`、`disturbance_common.hlsli`、`disturbance_noise.hlsli`、`disturbance_volume.hlsli`、`acoustic_common.hlsli`、`forward_background_fog.hlsl` | [ボリュームと霧](ボリュームと霧.md) |
| `particle_billboard.hlsli`、`particle_light.hlsli`、`particle_gpu_common.hlsli`、`particle_emit.cs.hlsl`、`particle_sim.cs.hlsl`、`particle_sort_common.hlsli`、`particle_sort_setup.cs.hlsl`、`particle_sort_lds.cs.hlsl`、`particle_sort_merge.cs.hlsl`、`particle_render.hlsl`、`particle_render_gpu.hlsl`、`particle_distort.hlsl`、`vfx_sprite.hlsl` | [パーティクル](パーティクル.md) |
| `rt_common.hlsli`、`rt_gi.cs.hlsl`、`rt_refl.cs.hlsl`、`rt_refl_restir_spatial.cs.hlsl`、`rt_restir_common.hlsli`、`rt_restir_cb.hlsli`、`rt_reproject.hlsli`、`rt_temporal.cs.hlsl`、`rt_variance.cs.hlsl`、`rt_atrous.cs.hlsl`、`rt_shadow.cs.hlsl`、`rt_shadow_filter.cs.hlsl`、`rt_blit.hlsl`、`rt_debug.cs.hlsl` | [レイトレーシング](レイトレーシング.md) |
| `sprite2d.hlsl`、`sprite2d_blit.hlsl`、`sprite2d_light.hlsl`、`sprite2d_shadow.hlsl`、`sprite2d_normal.hlsl`、`ui.hlsl`、`ui_sdf.hlsl`、`ui_board.hlsl` | [2DとUI](2DとUI.md) |
| `kernels/kernel_common.hlsli`、`kernels/DemoSparkStep.kernel.hlsl`、`kernels/DemoSwarmStep.kernel.hlsl`、`kernels/SelfTestAllFuncs.kernel.hlsl`、`kernels/SelfTestMix.kernel.hlsl`、`kernels/SelfTestSaxpy.kernel.hlsl`、`kernels/SelfTestUnused.kernel.hlsl` | [カーネル](カーネル.md) |

## 4. include の関係

主な共有ヘッダと、それを取り込む側の対応。

```mermaid
flowchart LR
    C["common.hlsli"] --> RAS["ラスタの描画<br>GBuffer / Forward / 光 / 地形 / 水面"]
    FX["froxel_common.hlsli"] --> RAS
    GF["ground_fog.hlsli"] --> RAS
    DF["disturbance_common.hlsli"] --> GF
    DN["disturbance_noise.hlsli"] --> DF
    DF --> DV["disturbance_volume.hlsli"]
    DV --> INJ["froxel_inject.cs<br>particle_sim.cs"]
    AC["acoustic_common.hlsli"] --> RAS
    RT["rt_common.hlsli"] --> RTS["rt_gi / rt_refl / rt_shadow / rt_debug"]
    SF["MyEngineSurface.hlsli"] --> SUR["*.surface.hlsl"]
    PP["ProjectPostCommon.hlsli"] --> POST["*.post.hlsl"]
```

- `common.hlsli` は register 宣言もインクルードガードも持たない。二重に include すると再定義になる。
- `froxel_common.hlsli` は関数だけ。register は使う側が決める。
- `particle_light.hlsli` は register をマクロで受ける（未定義は `#error`）。`disturbance_*` は既定の番号を `#define` で差し替えられる。
- `rt_restir_common.hlsli` と `rt_restir_cb.hlsli` は include 順を `#error` で強制する。
- `hzb_reduce_max.cs.hlsl` は `hzb_reduce.cs.hlsl` を include する。
- `rt_blit.hlsl` は `rt_common` の b0 が衝突するので、クラス色表を写している。

## 5. C++ と共有する定数（`tools/check_rules.ps1` 規則 9）

定数が食い違っても、コンパイルも実行も通る。規則 9 の機械照合が唯一の防波堤である。

| 系統 | 主な対象 |
|---|---|
| スキニングと発光 | `MYE_MAX_BONES`（128）、`MYE_EMISSIVE_MAX` |
| ライトと影 | `MAX_LIGHTS` / `MYE_RT_MAX_LIGHTS`（16）、カスケード数、`kMaxShadowTiles` |
| 地形と HZB と SSR | 地形のレイヤ数とスロット、`MYE_HZB_TG`、SSR の最大ステップ、反射プローブ数 |
| フロクセル | `MYE_FROXEL_GROUP`、ジッタ列の長さ、ボリュームの SRV スロット |
| かき乱しと地面の霧 | 層数、CB の大きさ、SRV / CB スロット、Volume、ノイズ |
| 粒子 | 受光のスロット、場のスロット（`MYE_PFLD_*`）、ソートのブロック長とスレッド数、GPU 版のフロクセルスロット |
| 音響 | 残光と見通しマスクの SRV スロット、波スロット数 |
| RT | スタック深さ、最大訪問数、クラス数、ReSTIR タップ、履歴上限、A-Trous 半径、デバッグ番号 |

構造体の並びは C++ の `static_assert` が大きさを確認する（`ParticleLightCB` 1264 B、`FroxelInjectCB` など）。
式の写し（`RtMath.h`、`ParticleCurves.h`、`froxel` 名前空間）は機械照合がなく、CPU 側の selftest だけが確認する。

## 6. register の慣習

- 1 シェーダの t / b は各ファイルが決める。共有の固定番号があるものは次のとおり。
  - 地面の霧: t32 - t37、b6 - b8、s8 / s9。
  - 地形: b4、t20 - t28。
  - フロクセルの 3D テクスチャと音響: パスごとに違う（規則 9 の表を参照）。
- 行列は C++ が転置して送る。`mul(float4(p,1), M)` の行ベクトル規約。

## 7. 前提と落とし穴

- 既定の経路（機能 off）はビット一致を保つ分岐が多い。`x * 1.0` や `cos(0)` でも最下位ビットが動き、golden が赤くなる。分岐を外さない。
- 乱数は位置、画素、seed の関数にする。実時間を使わない。粒子の乱数は CPU の決定論 RNG が作る。
- コメント内の C++ のパスが古いことがある（例: `froxel_common.hlsli` の `src\Engine\Renderer\RenderTypes.h` は現在 `Pipeline\RenderTypes.h`）。

## 8. テスト

`RenderSelfTest`（フロクセル幾何と HG）、`RtSelfTest`、`ParticleSelfTest`、`HzbSelfTest`、`SsrSelfTest`、`OcclusionSelfTest`、`ProbeBakerSelfTest` が CPU 側の写しを検査する。
描画の絵はスクリーンショット（golden）の一致で確認する。HLSL そのものを単体で実行するテストは、GPU ミラー系のカーネル以外は未確認。

## 9. 関連

- [Renderer](../Engine/Renderer/README.md)
- [Shader コンパイルとキャッシュ](../Engine/Renderer/Shader/コンパイルとキャッシュ.md)
