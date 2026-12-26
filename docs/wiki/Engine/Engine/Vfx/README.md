# Engine/Vfx — 合成エフェクトと Sprite / Trail / TextMesh の描画

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Vfx/`](../../../../../src/Engine/Engine/Vfx/) |
| 層 | Engine（描画は Renderer の `RenderSystem` から呼ばれる） |
| 関連する仕様 | [ADR-005](../../../../adr/ADR-005-fixed-tick-per-tick-structural.md)（Tick 末の構造変更）、[ADR-008](../../../../adr/ADR-008-particle-determinism.md)（粒子の決定性）。エフェクト自体の位置づけは [Particles](../Particles/README.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

このフォルダには、性質の違う 2 つの仕事が同居している。

| 仕事 | 担当 | 決定論レーン |
|---|---|---|
| 合成エフェクト（`EffectComponent`）の寿命管理: 放出の停止、ループ、自動破棄 | `EffectSystem` | sim（Tick）。整数 Tick とコンポーネント書き込みだけ |
| Sprite / Trail / TextMesh のワールド空間描画と、トレイル点列の蓄積 | `VfxRenderer`、`TrailStore`、`vfx::` の純関数 | 描画専用。コンポーネントは `kComponentNoHash` でハッシュに入らない |

受け持たないこと。

- 粒子の発生と更新 → [Particles](../Particles/README.md)。`EffectSystem` は子エミッタの `playing` を切り替えるだけ。
- スカイボックス、フォグの環境収集（`CollectEnvironment`）。ただし `VfxSelfTest` が検査する（§9）。
- フォントアトラス → `UIRenderer`（`ui_->Font()`）。このクラスは共有して読むだけ。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`EffectSystem.h`](../../../../../src/Engine/Engine/Vfx/EffectSystem.h) / [`.cpp`](../../../../../src/Engine/Engine/Vfx/EffectSystem.cpp) | `EffectSystem::Update`、`RestartEffect`。D3D 非依存 |
| [`VfxGeometry.h`](../../../../../src/Engine/Engine/Vfx/VfxGeometry.h) | `VfxVertex`、`vfx::TrailPoint`、頂点構築と視錐台判定とビルボード基底の純関数（header-only、D3D 非依存） |
| [`VfxRenderer.h`](../../../../../src/Engine/Engine/Vfx/VfxRenderer.h) / [`.cpp`](../../../../../src/Engine/Engine/Vfx/VfxRenderer.cpp) | `TrailStore`（点列の蓄積）、`BuildVfxFogParams`、`VfxRenderer`（生 D3D11 はここに閉じる） |
| [`VfxSelfTest.h`](../../../../../src/Engine/Engine/Vfx/VfxSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Vfx/VfxSelfTest.cpp) | ヘッドレス回帰テスト `RunVfxSelfTest` |

シェーダーはこのフォルダの外: [`assets/shaders/vfx_sprite.hlsl`](../../../../../assets/shaders/vfx_sprite.hlsl)。

## 3. 全体図

```mermaid
flowchart TD
    subgraph Tick["Tick (固定 60 Hz)"]
        EF["EffectSystem.Update<br>フェーズ 3.5 アニメ後・物理前"] --> EM["子の ParticleEmitter.playing<br>Trail.emitting / Animator"]
        TS["TrailStore.Update<br>UpdateTrails"] --> BUF["点列バッファ<br>owner.index 昇順"]
    end
    subgraph Frame["Frame (描画)"]
        RS["RenderSystem<br>不透明と透明メッシュの後・粒子の前"] --> VR["VfxRenderer.Render"]
        BUF --> VR
        VR --> GEO["vfx:: 純関数<br>クアッド / リボン / ビルボード / 視錐台"]
        VR --> SH["vfx_sprite.hlsl<br>HDR 中間 → ポストエフェクト"]
    end
```

## 4. 主要な型

### `EffectComponent`（`Components.h`、sim 状態）

| 欄 | 既定 | 意味 |
|---|---|---|
| `durationTicks` | 120 | 放出フェーズ長 [Tick]。0 以下 = 手動制御（自動停止も破棄もしない） |
| `lingerTicks` | 120 | 放出停止後、残粒子の消滅を待つ猶予 [Tick] |
| `elapsedTicks` | 0 | 経過 Tick（読み取り専用） |
| `playing` | true | false なら `elapsedTicks` が凍結 |
| `looping` | false | true なら `durationTicks` ごとに巻き戻して再開（`autoDestroy` は効かない） |
| `autoDestroy` | true | `durationTicks + lingerTicks` 経過で自エンティティを子孫ごと破棄 |

### 描画専用コンポーネント（すべて `kComponentNoHash`）

| 型 | 主な欄 |
|---|---|
| `SpriteRendererComponent` | `texture`（空 = 白）、`color`、`size`（ワールド単位）、`billboardMode`（0 = Billboard、1 = BillboardY、2 = World） |
| `TrailRendererComponent` | `duration` [秒]、`width`、`colorBegin` / `colorEnd`、`minVertexDistance`、`emitting` |
| `TextMeshComponent` | `text[256]`（UTF-8）、`fontScale`、`color`、`billboardMode` |

### このフォルダの型

| 型 | 内容 |
|---|---|
| `VfxVertex` | `pos`（XMFLOAT3）、`uv`、`color` |
| `vfx::TrailPoint` | `pos`、`tick`（追加した Tick。寿命判定に使う） |
| `kVfxWorldPerPx` | 0.0375。TextMesh の「レガシー px」1 px のワールド長。行高 10 px で約 0.375 単位 |
| `TrailStore` | `kMaxPoints` = 256。`Buffer{owner, pts}` の配列を `owner.index` 昇順で持つ。`Update`、`Reset`、`Buffers` |
| `VfxFogParams` | `BuildVfxFogParams(RenderView)` の結果。`fogMode`、色、`fogDensity`、`fogStart/End`、`heightFalloff`、`baseHeight`、`inscatterIntensity/Power`、太陽の向きと色、`froxelEnabled`、`froxelNearZ/FarZ/Slices`、`screenW/H` |
| `VfxRenderer` | `Init` / `Shutdown`、`UpdateTrails`、`Reset`、`Render`。内部に定数バッファ、動的頂点バッファ（`vbCapacity_`）、LINEAR / POINT の 2 サンプラー、アルファブレンド、深度読み取り専用、`verts_` / `batches_` / `scratch_` の作業領域 |

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `EffectSystem::Update(world)` | `EffectComponent` を持つ全エンティティを `index` 昇順に集める → 各 `playing` について `elapsedTicks` を +1 → 窓末で §6.1 の分岐 | `TickRunner.cpp`（`simulateScripts` のとき、Animator 系の後） |
| `EffectSystem::RestartEffect(world, root)` | `elapsedTicks = 0`、`playing = true`、サブツリーの `ParticleEmitter.playing` と `Trail.emitting` を 1、`Animator` を `timeTicks = 0` かつ `playing = true` に戻す | `Update`（ループ時）、`EngineApiTable.cpp`（ABI `RestartEffect`）、`SceneSelfTest.cpp` |
| `TrailStore::Update(world, tick)` | 現存する `TrailRenderer` + `WorldMatrix` のエンティティを `index` 昇順で収集 → バッファを引き継ぎ（`index` と `generation` が一致するもののみ）→ 寿命失効 → 追加 | `VfxRenderer::UpdateTrails`（`TickRunner.cpp`、`simulateScripts` 中） |
| `VfxRenderer::Render(...)` | §6.2 | `RenderSystem.cpp` |
| `BuildVfxFogParams(view)` | `RenderView` のフォグ / フロクセル欄を `VfxFogParams` へ写す（D3D 非依存） | `Render`、`VfxSelfTest` |
| `vfx::BuildTextQuadsLocal` | UTF-8 文字列 → ローカル XY 平面のクアッド列（6 頂点 / 文字）。総送り幅で水平中央、バウンディングボックス中心で垂直中央。戻り値は追加頂点数 | `Render` |
| `vfx::BuildTrailRibbon` | 点列 → 隣接 2 点ごとに 6 頂点のリボン。戻り値は追加頂点数 | `Render` |
| `vfx::BillboardBasis` | `billboardMode` と世界行列とカメラ基底から right / up を決める | `Render` |
| `vfx::SpriteInFrustum` / `TrailInFrustum` | 視錐台との交差判定（§7） | `Render` |

## 6. 処理の流れ

### 6.1 `EffectSystem::Update`

```mermaid
flowchart TD
    A["elapsedTicks を +1"] --> B{"durationTicks が 0 以下"}
    B -->|"はい"| Z["手動制御 何もしない"]
    B -->|"いいえ"| C{"elapsedTicks が durationTicks 未満"}
    C -->|"はい"| Z2["放出フェーズ継続"]
    C -->|"いいえ"| D{"looping"}
    D -->|"はい"| R["RestartEffect<br>巻き戻して再開"]
    D -->|"いいえ"| E{"今 Tick に窓末へ到達 (prev が duration 未満)"}
    E -->|"はい"| F["サブツリーの放出を停止<br>残粒子は寿命で消える"]
    E --> G{"autoDestroy かつ elapsed が duration+linger 以上"}
    F --> G
    G -->|"はい"| H["DestroyEntity<br>Tick 末に子孫ごと破棄"]
```

- `EffectComponent` を持つエンティティが無いシーンでは何も起きない（完全 no-op）。
- 破棄は ADR-005 の「Tick 末の構造変更」に従う（ヘッダのコメント）。
- 無効化されたエンティティ（`IsEntityActive` が偽）は飛ばす。

### 6.2 `VfxRenderer::Render`

1. 準備が済んでいない（`ready_`）、ビューが 0 サイズ、シェーダーが無効、のいずれかなら何もしない。
2. カメラの right / up を view 行列の列から取る（粒子の描画と同じ規約）。
3. 収集: Sprite（`SpriteRenderer` + `WorldMatrix`）、TextMesh（フォントアトラスが使える場合のみ。ここで `EnsureText` によりグリフを焼く。クアッド構築前にアトラスを安定させるため）、Trail（点が 2 つ以上、`world.IsAlive` かつ active）。視錐台（`view.cullFrustum`）が与えられていれば、Sprite と Trail のうち外のものを落とす（TextMesh は判定しない）。落とした数は `prof::RenderStats::culledNonMesh` に足す。
4. `viewZ` 降順（遠い順）、同値は `entity.index` 昇順で整列する。
5. 頂点を構築する。SRV が変わる所でバッチを分ける。Sprite はテクスチャ、無ければ白。Trail は白。TextMesh はフォントアトラス（8x8 のビットマップは POINT、TTF は LINEAR）。
6. 動的頂点バッファへアップロードする。定数バッファに `viewProj`（転置）、`cameraPos`、フォグ、フロクセルを入れる。
7. 描画する。深度テストあり、書き込みなし（透明同士の順序は自前の整列）。フロクセルの SRV は `t1`（`froxel::kVfxSrvSlot`、`static_assert` で固定）。無効のときも `nullptr` を明示して前のビューの SRV を残さない。
8. 終了時にフロクセル SRV（`t1`）と `t0` を外す。

トレイルの「現在時刻」は `TrailStore` の最新の点の Tick で近似する（`UpdateTrails` と同じ時計。コメントより）。

## 7. アルゴリズム解説

- **トレイルのリボン**: 各点の幅方向 = `normalize(cross(進行方向, 視線方向))`。点の `age = min(1, (now - tick) / lifeTicks)`、半幅 = `width / 2 * (1 - age)`、色は `colorBegin` から `colorEnd` へ `age` で補間。UV は `(age, 0..1)`。視線と平行で外積が縮退したときは Y 軸固定。内部点の進行方向は「後続方向」の簡易版（コメントに明記）。
- **点列の蓄積を Tick 側に置く理由**: Render 側で蓄積すると、SceneView / GameView / バックバッファの多重描画で多重サンプルされるため（`VfxRenderer.h` のコメント）。寿命は `max(1, duration * 60)` [Tick]、新しい点は `minVertexDistance` の 2 乗以上動いたときだけ追加、容量超過は最古を落とす。`tick` が最新の点より小さいとき（巻き戻し）はバッファを空にする。
- **ビルボード基底**: mode 0 はカメラ基底そのまま、mode 1 は水平方向だけカメラへ向ける（`right = (-tz, 0, tx) / len`、`up = +Y`。真上 / 真下からはカメラ基底へ退避）、mode 2 は世界行列の X / Y 軸を正規化。
- **視錐台判定**: Sprite は位置を中心とした球の外接箱で判定する。半径 = `0.5 * |size|` と世界行列の最大軸スケール（下限 1）の積。縮小スケールでも描画は `size` をそのまま使うため、縮んだ半径で落とさない（下限 1 の理由）。Trail は点列の AABB を `width / 2` だけ広げた箱。点が 0 個なら判定せず真。
- **フォグの一致**: `BuildVfxFogParams` が `forward_lit` と同じ `RenderView` 欄を読む。1 本でも読み落とすと、同じシーンでメッシュと VFX の霧の濃さが食い違うのに絵でしか気づけない。そこで D3D 非依存の純関数に切り出し、`VfxSelfTest` で機械検査する（コメント）。フロクセルの有効判定は `FroxelIsBound` 1 本で決め、自作のゲートを書かない。

## 8. 前提と落とし穴

- **描画専用コンポーネントの float は決定論契約の外**: Sprite / Trail / TextMesh は `kComponentNoHash` のため `XMVECTOR` を使える（`VfxGeometry.h` の冒頭コメント）。sim へ値を戻さないこと。
- **透明メッシュとの相互ソートはしない**（制限）。VFX アイテム同士だけが `viewZ` 順。
- **`Render` は GPU 状態を巻き戻さない**。ブレンドと深度は次段（粒子、ポスト）が自前で設定する前提。ただし SRV は自分で剥がす。フロクセルの `t1` を残すと、次フレームの積分パスが同じテクスチャを UAV に取った瞬間に D3D が片方を黙って外す（M57d / M57e が `t15` / `t7` / `t3` で踏んだ罠、コメントより）。
- **サンプラー `s1`** は常に LINEAR / CLAMP。`s0` が内蔵 8x8 フォントで POINT に化けるため、フロクセルを `s0` で引くとそのバッチだけブロックノイズが出る（コメントより）。
- **`TrailStore` は GPU を持たない**ので、デバイス復旧（`Shutdown`）をまたいで残す。シーン遷移では `Reset`（`TickRunner.cpp` のシーン切替）。
- **トレイルの点列は SimSnapshot の対象外**（`SimSnapshot.h` の「対象外」記述）。巻き戻しでは再蓄積される。
- **ループ再生の Animator**: 非ループの Animator は末尾で自ら `playing = 0` になるので、`timeTicks` だけ戻しても動かない。`RestartSubtreeAnimators` は `playing` も 1 に戻す。
- **`durationTicks <= 0`** は自動停止も自動破棄もしない。誰かが破棄しない限り残り続ける。
- 見た目の確認は golden 画像が担当する。`--fog-demo`（golden 15 枚目）が `VfxRenderer` の唯一のピクセル被覆。Trail は親を `Rotator`（GameLogic.dll）で回して初めてリボンになるので、DLL が焼けていないと golden が静かに変わる（`DemoContent.h` のコメント）。

## 9. テスト

`SelfTestSuites.cpp` に `vfx` スイートが `Fast` 層で登録されている（説明欄は空）。`RunVfxSelfTest` の節は次のとおり。

| 節 | 対象 |
|---|---|
| (1) | `TrailStore`: 点の追加、`minVertexDistance`、寿命、容量、エンティティとの同期 |
| (2) | `BuildTextQuadsLocal`: 頂点数、中央揃え、色 |
| (3) | `BuildTrailRibbon`: 頂点数、幅のテーパ |
| (3.5) | `CollectEnvironment`（M29d）: 最初の active な Skybox / Fog が選ばれる（`index` が小さい方が勝つ） |
| (3.7) | `BuildVfxFogParams`: VFX がメッシュと同じ霧を読んでいるか |
| (3.6) | `MergeCameraPostFx`（M29e）: 上書きマージと `applyGamma` の維持 |
| (4) | `BillboardBasis`: 各モードの基底 |
| (5) | M29 の 9 コンポーネントのシーン JSON の往復 |
| (M99) | `SpriteInFrustum` / `TrailInFrustum`: 前方は残す、横の遠方は落とす、枠をまたぐ巨大スプライトは残す、縮小スケールで縮んだ半径にしない、細いトレイルは落とす、幅の半分で箱が画面へ届けば残す、点なしは判定しない |

節 (3.5) と (3.6) は、他モジュール（Scene / Renderer）の関数を検査する。
`EffectSystem` 自体の回帰は `ParticleSelfTest.cpp` の節 (E)（duration で停止、linger で自動破棄）、(F)（ループで巻き戻し、破棄しない）、(G)（`RestartEffect`）にある（[Particles](../Particles/README.md)）。`SceneSelfTest.cpp` も `RestartEffect` を呼ぶ。

節の内部の細部は、見出しと一部の検査文だけを確認した（それ以外は **未確認**）。

## 10. 関連

- [Particles](../Particles/README.md)、[Demo](../Demo/README.md)（`--fog-demo`）
- 呼び出し元: `src/Engine/Engine/Loop/TickRunner.cpp`（Tick 側）、`src/Engine/Engine/Rendering/RenderSystem.cpp`（描画側）
