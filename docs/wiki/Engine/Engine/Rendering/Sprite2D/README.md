# Rendering/Sprite2D — 2D レーンの収集とソート、線・形状・スプライト資産

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Rendering/Sprite2D/`](../../../../../../src/Engine/Engine/Rendering/Sprite2D)（14 ファイル、約 5,500 行） |
| 層 | Engine（収集は Engine 層。描画は Renderer 層の `Sprite2DPass`） |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) §6.15、[ADR-033 2D レーン](../../../../../adr/ADR-033-2d-lane.md)、[ADR-038 カリング](../../../../../adr/ADR-038-culling.md)（D13、D14） |
| 確認したコミット | `2863e97` |

## 1. 役割

World の active な `Sprite2D`、`SpriteMask2D`、`Line2D`、`SpriteShape2D`、`Tilemap` と `Light2D`、`ShadowCaster2D` を集める。スプライトの定義（`SpriteDef`）を解決して三角形リストに展開し、**整数のソートキー**で並べた `Sprite2DDrawList` を作る。この描画リストを Renderer 層の `Sprite2DPass` が描く。

- 描画専用で、sim の入力ではない（ハッシュ対象外）。メインスレッド専用。
- 3D の `RenderSystem::CollectDrawables` とは別系統。3D のメッシュ収集（[収集とカリング.md](../収集とカリング.md)）には入らない。
- 既存の `SpriteRendererComponent`（VFX のビルボード）には触れない。ADR-033 決定 3 の理由は、viewZ 降順の浮動小数点ソート、UV 固定、常に LINEAR という責務の違い。
- 2D スケルタルアニメと見下ろし（Y ソート）は対象外（ADR-033 の背景）。

## 2. 構成ファイル

| ファイル | 行数 | 役割 |
|---|---|---|
| [`Sprite2DRenderer.h`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/Sprite2DRenderer.h) | 311 | 収集クラス `Sprite2DRenderer`。公開 API と、テスト・ギズモが共有する純関数 |
| [`Sprite2DRenderer.cpp`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/Sprite2DRenderer.cpp) | 1813 | 収集、ソート、スライス分割、タイルの焼き込み、ライト、影、法線 |
| [`SpriteLibrary.h`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/SpriteLibrary.h) / [`.cpp`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/SpriteLibrary.cpp) | 87 / 196 | スプライト（テクスチャのスライス）の AssetID から `SpriteDef` への解決表 |
| [`Line2DGeometry.h`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/Line2DGeometry.h) / [`.cpp`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/Line2DGeometry.cpp) | 39 / 171 | `Line2D` の帯（マイター / ベベル）と塗りの頂点生成。純関数 |
| [`SpriteShape.h`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/SpriteShape.h) / [`.cpp`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/SpriteShape.cpp) | 152 / 567 | `SpriteShape2D` のプロファイル登録表と、輪郭・縁・塗りの純関数 |
| [`Line2DSelfTest.h`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/Line2DSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/Line2DSelfTest.cpp) | 14 / 351 | 帯・三角形分割・描画リストの回帰テスト |
| [`Sprite2DAssetSelfTest.h`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/Sprite2DAssetSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/Sprite2DAssetSelfTest.cpp) | 14 / 949 | スプライト資産、ソート層、スライス、ライト、影、視差、視錐台の回帰テスト |
| [`SpriteShapeSelfTest.h`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/SpriteShapeSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/SpriteShapeSelfTest.cpp) | 15 / 787 | 輪郭・縁・塗り・衝突の回帰テスト |

親フォルダの全体は [../README.md](../README.md)。

## 3. 全体図

```mermaid
flowchart TB
    subgraph SRC["World の 2D コンポーネント"]
        SP["Sprite2D"]
        MK["SpriteMask2D"]
        LN["Line2D"]
        SH["SpriteShape2D"]
        TM["Tilemap"]
        LT["Light2D<br>ShadowCaster2D"]
    end
    SP --> COL["Sprite2DRenderer::Collect"]
    MK --> COL
    LN --> COL
    SH --> COL
    TM --> COL
    LT --> COL
    LIB["SpriteLibrary<br>SpriteDef 解決"] --> COL
    COL --> DL["Sprite2DDrawList<br>頂点 バッチ ライト群 影 法線"]
    DL --> PASS["Sprite2DPass<br>Renderer 層"]
```

`RenderSystem::Render` から見た位置は次のとおり（`RenderSystem.cpp`）。`CollectDrawables` とは別に、`path.Render` の後の `DrawParticlesAndVfx` の中で呼ばれる（Sprite2D → VFX → パーティクルの順）。

```mermaid
sequenceDiagram
    participant RS as "RenderSystem"
    participant SR as "Sprite2DRenderer"
    participant SL as "SpriteLibrary"
    participant PS as "Sprite2DPass"
    RS->>SR: SetPixelSnapUnit SetFrustumCulling
    RS->>SR: SetCullCameraOverride 固定中だけ
    RS->>SR: Collect world resources view proj simTick
    SR->>SL: Get AssetID
    SL-->>SR: SpriteDef
    SR-->>RS: Sprite2DDrawList の参照
    RS->>PS: Render list view proj dsv
```

## 4. 主要な型

### 4.1 `Sprite2DRenderer::Item`（収集の 1 項目）

| メンバー | 意味 |
|---|---|
| `outerLayer`, `outerOrder`, `outerIndex` | 外側のキー。ソート層の配列順、`orderInLayer`、`entity.index` |
| `innerLayer`, `innerOrder`, `innerIndex` | 内側のキー。グループの子孫だけが使う。それ以外は 0 |
| `layerId` | ライトの対象層に使う安定 id（グループの子孫はグループの層） |
| `isMask` / `isLine` / `isShape` / `isTile` | 項目の種類 |
| `tileLayer`, `tileChunk`, `tileEntity`, `tileOrigin` | タイルのチャンクの特定 |
| `sprite`, `mask`, `line`, `shape`, `parallax`, `world` | コンポーネントとワールド行列へのポインタ。`Collect` の間だけ有効 |

### 4.2 描画リスト（`Sprite2DDrawList`、Renderer 層）

| 型 | 内容 |
|---|---|
| `Sprite2DVertex`（36 バイト） | `pos[3]`（ワールド）、`uv[2]`、`color[4]`。`sprite2d.hlsl` の `VSIn` と一致 |
| `Sprite2DBatch` | 同じ (texture, pointFilter, stencil, alphaCutoff, lit, material) で続く頂点の区間 |
| `sprite2dstencil` | `kNone` 0、`kWriteMask` 1、`kTestInside` 2、`kTestOutside` 3 |
| `Light2DInstance` / `Light2DVertex`（20 バイト） | ライト 1 個と、その頂点（Spot、Freeform、Sprite の 3 形状） |
| `Sprite2DLightGroup` | 同じライト集合で描くバッチの区間。`anyLit`、`globalColor`（Global ライトの合計） |
| `Shadow2DCaster` | 影の輪郭 `shadowPoints` と、`selfShadow == false` のときの塗り `shadowFill` の区間 |
| `Sprite2DNormalBatch` | 法線 RT 用のバッチ。頂点色は法線の 2x2 変換 |

Engine 層に D3D の型を出さないため、テクスチャは `AssetID` で持ち、SRV への解決は `Sprite2DPass` が行う。

### 4.3 `Sprite2DRenderer` の主なメンバー

| メンバー | 意味 |
|---|---|
| `items_` | この `Collect` の項目。ソートして走査する |
| `scratch_` | 1 スプライト分の頂点（上限 `kMaxSpriteVertices` = 4096） |
| `tileCache_` | `map<TileCacheKey, BakedChunk>`。焼いたチャンク。走査は挿入と削除だけで、描画順には使わない |
| `lightMeta_`, `lightSets_`, `layerLightSet_[32]`, `groupSetIds_` | ライトの対象層、集合、層から集合への対応 |
| `seenMasks_` | 描画順でここまでに出たマスクの `[rangeBack, rangeFront]` |
| `cullActive_`, `cullMin_`, `cullMax_` | この `Collect` で視錐台判定が効くか、余裕込みの AABB |
| `pixelSnapUnit_`, `frustumCulling_`, `hasCullOverride_` | `Set*` で渡された設定 |
| `simTick_`, `tileFrame_` | アニメーションタイルのコマ選び用の Tick 番号、キャッシュ掃除用の通し番号 |

## 5. 主要な関数

| 関数 | 入力 → 出力 | 備考 |
|---|---|---|
| `Collect(world, resources, view, proj, simTick)` | → `const Sprite2DDrawList&` | 次の `Collect` まで有効。2D が無ければ空 |
| `OrthoWorldBounds(view, proj, min, max)` | 行列 → 正射影の視錐台を囲む AABB | `_34 != 0` か `_44 != 1`（透視）、行列なし、行列式の絶対値が 1e-20 未満は false |
| `AabbOutsideBounds(box, bounds)` | → 外か | 3 軸とも比べる。重なれば false |
| `LocalRect(def, texW, texH, out)` | `SpriteDef` → pivot 原点のローカル矩形 | 描画とギズモが同じ寸法を使う |
| `SliceLocalRect(pivot, size, out)` | → Sliced / Tiled のローカル矩形 | `BuildSliceQuads` と視錐台判定が共有 |
| `BuildSliceQuads(in, out)` | `SliceInput` → `SliceQuad[]`、上限で切れたら true | 3x3 分割。GPU に依らない純関数 |
| `TileCornerUv(...)` | UV 範囲、flip、回転 → 4 隅の UV | flip を先に掛け、その後に 90 度単位で回す |
| `TileNeighborsAt(around, lx, ly)` | 3x3 チャンクの実効セル → 隣接 8 マスの `tileId` | ルールタイル用。チャンク境界は隣のチャンクを読む |
| `NormalTransform(m, flipX, flipY, out)` | → 法線の 2x2 変換 | スケールを除いた軸の向きに flip の符号を掛ける |
| `BuildShadowPolygon(world, entity, caster, m, out)` | → 輪郭（ワールド XY） | 3 点未満は false。ギズモと共有 |
| `SpriteLibrary::Get` | `AssetID` → `SpriteDef*` | 未登録のテクスチャ ID は遅延登録 |
| `line2d::BuildStroke`、`line2d::Triangulate` | 点列 → 三角形リスト | 6.4 節 |
| `spriteshape::EvaluateSpline`、`SelectEdge`、`BuildEdgeQuads`、`BuildFill` | 6.5 節 | 純関数 |

## 6. 処理の流れ

### 6.1 `Collect` の段階

```mermaid
flowchart TB
    A["list_ と状態をクリア<br>tileFrame_ を進める"] --> B["グループの有無を調べる"]
    B --> C["cullActive_ を決める<br>OrthoWorldBounds と余裕"]
    C --> D["CollectSprites Masks Lines Shapes Tilemaps<br>items_ を作る"]
    D --> E["stable_sort 整数キー"]
    E --> F["CollectLights<br>影があれば CollectShadowCasters"]
    F --> G["項目ごとに Emit<br>SwitchLightGroup と Push"]
    G --> H["法線が使えなければ法線を捨てる<br>未使用チャンクを掃除"]
    H --> I["ReportCulled<br>culledNonMesh へ"]
```

1. `list_.Clear()` と、各状態のリセット。`tileFrame_` を 1 進める。
2. `SortingGroup2D` がシーンに 1 つでもあるかを調べる（無ければ祖先を辿らない）。
3. `cullActive_ = frustumCulling_ && OrthoWorldBounds(...)`。`SetCullCameraOverride` があれば、それを視錐台判定だけに使う（視差と描画は上書きしない）。成立したら、AABB の 3 軸それぞれに余裕 `extent × kCullMarginRatio`（0.01）を足し、XY にはさらに `pixelSnapUnit_` を足す。TAA のジッタとピクセルスナップで境界の物を落とさないため。
4. 種類ごとに収集して `items_` へ積む。`IsEntityActive` でないエンティティは飛ばす。`Parallax2D` は、シーンに 1 つでもあるときだけ、スプライトごとに引く。視差があれば、カメラの XY を `view` の逆行列の平行移動から求め、`hasOrtho_` も取る。
5. 整数キーで `std::stable_sort`（6.2 節）。
6. `CollectLights`。影を落とすライトがあれば `CollectShadowCasters`。
7. 項目を順に出す。ライトのあるシーンでは、項目ごとに `SwitchLightGroup(layerId, lit)`。種類ごとに `EmitTileChunk`、`EmitMask`、`EmitLine`、`EmitShape`、`EmitSprite`。
8. 使える法線マップが 1 枚も無ければ `normalVertices` と `normalBatches` を捨てる。今回使われなかったタイルのキャッシュを `erase`。

### 6.2 ソートキー

比較は次の `std::tie` の辞書式。

```
(outerLayer, outerOrder, outerIndex, innerLayer, innerOrder, innerIndex,
 isMask, isLine, isShape, tileLayer, tileChunk.cy, tileChunk.cx)
```

- 浮動小数点（viewZ）は使わない。`entity.index` まで入るので、アーキタイプの走査順に結果が依らない。
- `AssignKeys`: 外側 = 自分のキー（`OrderOf(sortingLayerId)`、`orderInLayer`、`entity.index`）、内側 = 0。祖先に `SortingGroup2D` があれば（`FindGroup`、辿る深さの上限 `kMaxGroupWalk` = 64）、外側 = グループのキー、内側 = 自分のキー。マスクはグループを見ない。
- `SortingLayers::OrderOf` は、層の配列順を返す。層の id は 0 から 31（上限 32。`Light2D` の `targetLayerMask` が `uint32_t` のため）。
- 同じエンティティにスプライトとマスクがあるときだけ `isMask` で決まる。タイルは、同じタイルマップのレイヤー添字、チャンクの (cy, cx) の順。

### 6.3 `EmitSprite`

1. `Resolve(sprite)` で `SpriteDef` とテクスチャ寸法を引く。テクスチャが未ロードなら読み込みを頼み、**このフレームは描かない**。1x1 の白のプレースホルダの間も描かない。`SpriteDef` が無い、またはテクスチャのパスが引けないときは、内蔵の 16x16 マゼンタ（`EnsureMissingTexture`、1 ワールド単位 = 16 画素）で描く。
2. 視錐台: `cullActive_` かつ `parallax == nullptr` のとき、`SpriteLocalRect` をワールド行列で運んだ 4 隅の外接 AABB を `AabbOutsideBounds` で判定する。外なら `culledCount_` を足して戻る。ただし、法線 RT を作るかの判定（`anyNormalReady_`）は落としても変えない。
3. 視差: `shifted._41 += (camera.x - _41) * (1 - factor.x)`（y も同様）。描画位置だけをずらし、回転・スケールは変えない。
4. 頂点: `drawMode` が 1（Sliced）か 2（Tiled）で、マゼンタでなければ `BuildSliceQuads` の結果、そうでなければ `AddQuad` 1 枚。`AddQuad` は flip を位置の符号反転で処理し、UV はそのまま。`pixelSnapUnit_` が正なら、頂点の XY をその格子へ丸める。
5. マスク: `maskInteraction` が 1 か 2 のとき、`seenMasks_` の range に自分の `orderInLayer` が入るマスクがあれば、`kTestInside` / `kTestOutside` にする。
6. 視差の繰り返し: `ParallaxRepeatRange` が複製の添字範囲を求める。複製ごとに `Push`。
7. ライトがあり `lit` なら、法線バッチにも同じ頂点列を `PushNormal` する。法線マップが無いスプライトも平らな法線で描き、奥の法線を隠す。

`Push` は、直前のバッチと (texture, pointFilter, stencil, alphaCutoff, lit, material) がすべて同じなら、頂点を同じバッチへ足す。1 つでも違うか、`forceNewBatch_` が立っていれば、新しいバッチを作る。

### 6.4 `Line2D` の帯と塗り

`EmitLine`: 点数を `kLine2DMaxPoints`（32）に丸める。`stroke = width > 0 && n >= 2`、`fill = fill && n >= 3`。どちらも成立しなければ、テクスチャの読み込みも頼まない。視錐台は点列の AABB に、帯の張り出し `width / 2 × kMiterLimit`（2.0）を足して判定する。塗りは点列の内側。`line2d::Triangulate`（耳刈り。実体は Physics の `TriangulatePolygon2D`）の三角形を先に、帯を後に同じバッチへ積む。塗りの UV はローカル座標 / 1 単位で、v は符号を反転する。ライトのあるシーンでは、`Line2D`、`SpriteShape2D`、タイルは常に lit（`lit` の欄が無い）。

`BuildStroke(points, count, width, loop, out)` の手順は次のとおり。

1. 距離が `kMinSegmentLength`（1e-5）以下の点を 1 つにまとめる。`loop` なら最後と最初が同位置でも 1 つにする。2 点未満は空。
2. 線分ごとに単位方向、左法線（方向を反時計回りに 90 度）、始点までの弧長を求める。`closed = loop && n >= 3`。
3. 継ぎ目ごとに、`n0`、`n1`（前後の線分の法線）から `|n0 + n1| = 2cos(角/2)` を求める。`cosHalf × kMiterLimit >= 1` ならマイター。左右の点は `±(n0 + n1) × (2·half / |n0+n1|²)`。前後の線分が共有する。足りなければベベル。線分ごとの法線で別の点を持つ。
4. 線分ごとに四角形（6 頂点）。u は弧長 / 全長、v は左 0 から右 1。ベベルは、曲がりの外側（`cross` の符号で決める）の隙間を三角形（3 頂点）で埋める。端は平ら。

### 6.5 `SpriteShape2D`

`EmitShape` の流れは次のとおり。

1. `EvaluateSpline` で折れ線にする。`smooth` なら Catmull-Rom（1 区間を `kSpriteShapeSubdivisions` = 8 分割）。開いた線の端は端点を複製して挟み、閉じた輪郭は最初の点を末尾に重ねない。戻る点数は開 smooth が `(count - 1) × 8 + 1`、閉 smooth が `count × 8`。sim（衝突）も使うので、三角関数を通さず float の四則だけ。
2. 折れ線をワールド XY へ移す（向きの正規化と格子の切りをワールドで行うため）。z はエンティティ原点の z で一定。
3. 視錐台: 帯の張り出し `height / 2 × kSpriteShapeMaxMiterScale`（2.0）を足して `WorldRectOutsideFrustum`。
4. 塗り（閉じた輪郭で `profile->fill != 0` のとき）: `BuildFill` の結果を 1 バッチにする。縁の下に敷く。
5. 縁: `profile->edges` のスプライトを解決し、`BuildEdgeQuads` の結果を縁の添字順に、同じ縁ごとに 1 バッチへ積む。

`BuildEdgeQuads` の規則（ヘッダと実装）は次のとおり。

- 重複点をまとめる。閉じた輪郭は時計回りに揃える（進行方向の左が外側）。
- 区間ごとに、外向き法線の角度（`OutwardAngleDeg` = `atan2(-nx, ny)` を度にしたもの。+Y が 0、反時計回りが正）から縁を選ぶ（`SelectEdge`: 角度を [-180, 180] に畳み、`edges` を先頭から見て、範囲に入る最初の縁。±360 度ずらした値も試すので、180 度をまたぐ範囲も書ける。先勝ち）。スプライトが解決できない縁は縁なしにする。
- 帯は輪郭の線を中心に `height` の厚み。区間の長さをスプライト幅で割って繰り返し、端数は UV を切る。同じ縁が続く区間は位相を引き継ぎ、継ぎ目は法線の平均（`MiterOffset`）。縁が変わる区間と縁なしの区間で、位相は 0 に戻る。
- クアッド数が `maxQuads`（`kMaxSpriteVertices / 6` = 682）を超えたら打ち切って true。

`BuildFill`: 閉じた輪郭を耳刈りで三角形にし、`tileW × tileH`（スプライト 1 枚のワールド寸法）の格子で Sutherland-Hodgman 法により切って、各格子の中でスプライトの UV を 1 回敷く。wrap サンプラが無いので、頂点で繰り返す。1 三角形が跨ぐ格子が 4096 を超えるか、頂点が上限を超えたら打ち切る。

### 6.6 タイルのチャンク

`CollectTilemaps` が、レイヤー × チャンクを 1 項目にする。チャンクの列挙は、sim の `EnumerateChunks`（書き換えたセルだけで埋まったチャンクも含む）。正射影なら、チャンクの矩形がカメラの AABB の外にあれば項目にしない（`lastUsed` だけ更新してキャッシュを残す）。この判定の AABB には、スプライトと違って余裕（`kCullMarginRatio`）を足していない（`CollectTilemaps` は `cullMin_` / `cullMax_` を使わず、自分で `OrthoWorldBounds` を呼ぶ）。

`EmitTileChunk` は、`tileCache_[key]` の焼き込み済みチャンクが次のどれかのとき `BakeTileChunk` で焼き直す。

| 条件 | 意味 |
|---|---|
| `!complete` | 非同期ロード中のスプライトがあった |
| `mapEpoch` / `paletteEpoch` / `spriteEpoch` が変わった | ライブラリの版（`TilemapLibrary::Epoch`、`TilePaletteLibrary::Epoch`、`SpriteLibrary::Epoch`） |
| `dirtyEpoch` が変わった | `TilemapSystem::DirtyEpoch`（セルの書き換え） |
| `animChanged` | チャンクに含まれるアニメーションタイルのコマが、今の Tick で変わった（`TileAnimFrameIndex`） |

焼くときは、実効セル（アセット + sim の override）を読み、`tileId` からパレットを引き、絵を anim、rule（隣接 8 マス）、sprite の順で選ぶ（`ResolveTileSprite`）。ルールタイルがあるパレットだけ、3x3 チャンクの実効セルを読む。頂点はタイルマップの原点基準で `BakedChunk` に持ち、描画のたびに `tileOrigin` を足して `Push` する。アニメーションのコマ選びは `simTick_`（sim の Tick 番号）で、実時間と描画フレーム数は使わない。

### 6.7 2D ライト、影、法線

- `CollectLights`: `Light2D` と `WorldMatrix` を持つ有効なものを集め、`entity.index`（同値は世代）で並べる（加算なので順序は結果に効かないが、走査順に依らせない）。形状が作れないライト（`outerRadius <= 0`、Freeform の頂点不足、スプライトが未解決、未知の種類）は数えない。= ライトが 0 個のシーンと同じ扱い（presence gate）。Global は `list_.lights` に入れず、群の `globalColor` へ足す。
- 形状: Spot は外半径の外接クアッドで、減衰は PS が計算する。`cosOuter`、`invCosRange = 1 / max(cosInner - cosOuter, kMinCosRange)`。外角が 360 度以上なら全周。Freeform は点列を三角形にし、外縁を広げる（`kMinMiterDot`）。Sprite はテクスチャ付きクアッド。
- 群: `SwitchLightGroup(layerId, lit)` が、描画順に走る中でライト集合を切り替える。`LightSetOf(layerId)` は、層を照らすライト（`targetMask` のビットが立つもの）の添字の昇順の配列を作り、同じ集合は同じ id にする。集合が変わると新しい群を作り、`forceNewBatch_` を立ててバッチを割る。`lit` でない項目（マスク、`lit = false`）は今の群にそのまま入る。
- 影: 影を落とすライトがあるシーンだけ `CollectShadowCasters`。`castsShadows` のものを `entity.index` 順に積む。輪郭は `BuildShadowPolygon`（点列、Box の XY 断面、Sphere の 16 角形（`kShadowCircleSegments`）、`Polygon2D`）。`selfShadow == false` のときだけ、塗りの三角形も持つ（影を描いた後に 0 で描き戻して、自分を明るく保つ）。
- 法線: `anyNormalMap_`（lit で法線マップを持つスプライトがある）のときだけ、`PushNormal` で法線バッチを積む。法線マップが未ロードなら読み込みを頼み、そのスプライトは平らな法線にする。`anyNormalReady_` が false のままなら、法線 RT を作らない。

## 7. アルゴリズム解説

| 名前 | 場所 | 仕組み | 計算量 | 理由 |
|---|---|---|---|---|
| 整数キーの辞書式ソート | `Collect` | `std::stable_sort` と `std::tie` | O(n log n) | 描画順を viewZ と走査順に依らせず、毎回同じにする（ADR-033 決定 3） |
| 9 分割（9-slice）とタイル | `BuildSliceQuads` | border を矩形に収め、角を size に収まるよう比例縮小。中央の行と列は伸縮か、原寸で並べて端を切る | O(ピース数)、1 方向 700 枚、頂点 4096 で打ち切り | 1 スプライトの頂点数を抑える |
| 視錐台の AABB 判定 | `OrthoWorldBounds` | NDC の 8 隅を `(view × proj)` の逆行列で戻し、min / max を取る | O(1) | 正射影の視錐台は直方体なので AABB 同士の比較で足りる（ADR-038 D14） |
| 視差の繰り返し範囲 | `ParallaxRepeatRange` | 周期 `p`、`ceil((viewLo - hi) / p)` から `floor((viewHi - lo) / p)` | O(複製数) | 画面内に入る複製だけを出す。上限 64 枚（両軸なら 1 辺 8 枚）。超えたら中央付近だけ描き、WARN を 1 回出す |
| マイターとベベル | `BuildStroke` | 法線の和の長さで角度を判定 | O(n) | 鋭い角で帯が飛び出さない |
| Catmull-Rom スプライン | `EvaluateSpline` | 4 点から 8 分割 | O(count × 8) | 滑らかな輪郭。float の四則だけで決定的 |
| 耳刈り | `Triangulate`、`BuildFill` | 凸でも凹でも三角形に割る。自己交差は未定義（入力側の責務） | O(n²) 級（実装は Physics 側） | Freeform ライトと同じ実装を共有 |
| Sutherland-Hodgman 法 | `ClipHalfPlane` | 4 つの半平面で三角形を切る。境界上の座標は厳密に `bound` にする | O(格子数) | 隣の格子との間に割れ目を作らない |
| チャンクの焼き込みキャッシュ | `tileCache_` | 版（epoch）とアニメのコマで無効化 | 焼くときだけ O(256 セル) | 100x50x3 層の全チャンクを焼き直しても最悪 2.8 ms / フレーム（ADR-033）。dirty のチャンク単位化は不要と判断した |

## 8. 前提と落とし穴

- **ハッシュ対象外**: 描画専用で、sim の状態には書かない。`SpriteLibrary` も描画専用。`SpriteShape2D` のプロファイル資産は sim が引かない（衝突は輪郭の点列だけから作る）。ただし `EvaluateSpline` は sim（衝突）も使うので、浮動小数点の演算順を変えるとリプレイが壊れる。
- **Tick と Frame**: アニメーションタイルのコマは `simTick_` で選ぶ。実時間や描画フレーム数を持ち込まない。
- **視錐台の判定対象**（ADR-038 D13 と D14）:
  - 判定する: `Sprite2D`（視差なし）、`Line2D`、`SpriteShape2D`、タイルのチャンク。
  - 判定しない: 透視カメラ、視差付きの `Sprite2D`、`SpriteMask2D`（`EmitMask` に判定が無い）。
  - 落とした数は `RenderStats` の `culledNonMesh` に入る（`ReportCulled`）。
- **ライトのあるシーン**: `Line2D`、`SpriteShape2D`、タイルは常に lit。ライトが 1 つも無ければライトバッファを作らない（既存の絵が変わらない）。
- **`SetPixelSnapUnit`**: `Sprite2D` の頂点だけを丸める。`Line2D`、`SpriteShape2D`、タイルは対象外（ヘッダのコメント）。
- **未ロードのテクスチャ**: そのフレームは描かない（ポップインする）。パスが引けないものだけマゼンタ。マスクは `allowMissing = false` で、未ロードや無いスプライトのマスクは何も書かない。
- **ポインタの寿命**: `Item` が持つコンポーネントとワールド行列のポインタは `Collect` の間だけ有効。返す `Sprite2DDrawList` の参照も、次の `Collect` までしか使えない。
- **頂点の上限**: `Tiled` / `Sliced` と `SpriteShape2D` は `kMaxSpriteVertices`（4096）で切り、WARN を 1 回だけ出す（`warnedVertexCap_`、`warnedShapeCap_`）。
- **`SpriteLibrary::Register` は `.meta` を読み直す**。以前の登録は消える。`Epoch` が進むので、タイルのキャッシュも焼き直される。同じスライス id が `.meta` に複数あれば後勝ちで WARN を出す。`Get` は解決に失敗した ID を `unresolved_` に覚え、毎フレームの GUID 引きを避ける。次の `Register` か `Clear` で消える。
- **AssetID**: スライスは `HashStr(SubAssetKeyPrefix(texPath) + "#sprite" + id)`。GUID の接頭辞なので、移動や改名で変わらない（ADR-033 決定 4）。
- **`SpriteDef::texSrgbOn`**: テクスチャの `.meta` が `srgb = on` だと、2D の Passthrough では暗く出る（Inspector が警告する）。
- **ADR-033 の v1 の限界**（影・法線・Freeform、`SpriteShape` の height など）は engine_spec §10.13 末尾に集約されている。

## 9. テスト

3 つとも `Editor.exe --selftest` で実行される。

| テスト | 内容 |
|---|---|
| [`Line2DSelfTest`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/Line2DSelfTest.cpp) | (a) `BuildStroke`（継ぎ目、ループ、境界）、(b) `Triangulate`（凸、凹、向き）、(c) コンポーネントの登録、(d) `Sprite2DRenderer` の `Line2D` 収集。WARP デバイスだけを作る |
| [`Sprite2DAssetSelfTest`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/Sprite2DAssetSelfTest.cpp) | (a) `.meta` の往復（sprites、filter、PPU）、(b) 改名しても同じ AssetID、新規 id は最大 + 1、(c)(d) ソート層の編集と保存、(e) `Sprite2D` の登録とローカル矩形、(f) `SortingGroup2D` と `SpriteMask2D`、Sliced / Tiled の分割、(g) `Light2D` の登録と、収集からライト群、(h) `ShadowCaster2D` と法線の変換、(i) `Parallax2D` と `Sprite2D.material`、(j) 正射影の視錐台で落とす項目。D3D もウィンドウも作らない |
| [`SpriteShapeSelfTest`](../../../../../../src/Engine/Engine/Rendering/Sprite2D/SpriteShapeSelfTest.cpp) | (a) `EvaluateSpline`、(b) 縁の選択、(c) `BuildEdgeQuads`、(d) `BuildFill`、(e) プロファイルの JSON とライブラリ、(f) コンポーネントの登録（ハッシュ対象）、(g) 描画リスト、(h) 辺の箱の供給（物理）、(i) 丘を転がる球（plane2D）の決定論、2 ワールド並走、絞り込みの有無。GPU は使わない |

2D の描画そのもの（`Sprite2DPass`）、2D ライトバッファ、影 RT の描画は Renderer 層の領域である。

## 10. 関連

- [../README.md](../README.md)（Rendering の全体）、[../カメラ.md](../カメラ.md)（ピクセルパーフェクトと `Camera2DFollow`）、[../収集とカリング.md](../収集とカリング.md)
- [Renderer/Pipeline](../../../Renderer/Pipeline/README.md)
- [Tilemap](../../Tilemap/README.md)（`TilemapSystem`、`TilemapAssets`）
- [Physics](../../Physics/README.md)（`TriangulatePolygon2D`、`Shape2DLibrary`）
- [ADR-033](../../../../../adr/ADR-033-2d-lane.md)、[ADR-038](../../../../../adr/ADR-038-culling.md)
