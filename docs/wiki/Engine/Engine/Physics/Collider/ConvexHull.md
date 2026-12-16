# Collider/ConvexHull — 凸包の生成と質量特性

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ConvexHull.h`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexHull.h) / [`ConvexHull.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexHull.cpp) / [`ConvexSelfTest.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexSelfTest.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) 「Compound colliders and convex hulls (M60e, M60f)」、[ADR-021](../../../../../../docs/adr/ADR-021-fracture-destruction.md)（破片の凸包） |
| 確認したコミット | `2863e97` |

`Collider.shape = 5`（`collidershape::kConvex`）が使う凸多面体 `ConvexHullData` を、点群から作る関数群。フォルダ全体の入口は [README.md](README.md)。

## 1. 役割

- 点群 `std::vector<XMFLOAT3>` から、面（凸多角形）・稜線・質量特性・AABB を持つ `ConvexHullData` を作る（`BuildConvexHull`）。
- スケールを掛けた後の質量・重心・慣性テンソルを積分し直す（`ConvexMassProperties`）。
- SAT が使う支持点を 1 箇所で定義する（`ConvexSupportLocal`）。
- `.mcvx` クックで使う blob への書き出しと読み込みを行う（`SerializeConvexHull` / `DeserializeConvexHull`）。

受け持たないこと。

- 凸体どうしの衝突判定 → [ConvexCollision.md](ConvexCollision.md)
- メッシュ資産からの遅延生成とキャッシュ、`.mcvx` ファイルの読み書き → [ColliderLibraries.md](ColliderLibraries.md)
- 破片（`Fracture`）の凸包の焼き込み。`BuildConvexHull` を呼ぶ側であり、ここは入口だけを提供する。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`ConvexHull.h`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexHull.h) | `ConvexHullData`・`ConvexFace`・`ConvexEdge`、上限定数、公開関数の宣言 |
| [`ConvexHull.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexHull.cpp) | 逐次追加の三角形凸包、面の統合、稜線表、質量積分、blob の読み書き |
| [`ConvexSelfTest.cpp`](../../../../../../src/Engine/Engine/Physics/Collider/ConvexSelfTest.cpp) | 凸包の回帰テスト（[テスト](#9-テスト)） |

## 3. 全体図

```mermaid
flowchart TD
    P["points: 入力点群"] --> S1["前処理<br>非有限除去 / -0.0 を畳む<br>全順序ソート / 重複除去"]
    S1 --> T["BuildTriHull<br>初期四面体 + 逐次追加"]
    T -->|"失敗: 点/線分/平面"| B["BuildBoxHull<br>AABB の箱へ退避"]
    T --> R["頂点を詰め直し<br>(ソート順を保つ)"]
    R --> M["MergeFaces<br>同一平面の三角形を多角形へ"]
    M --> F["FinalizeHull<br>BuildEdges / AABB / boundRadius / IntegrateMass"]
    F --> C{"妥当性検査<br>Valid かつ重心が全面の裏側"}
    C -->|"合格"| O["ConvexHullData"]
    C -->|"不合格"| B
    B --> O2["ConvexHullData<br>(戻り値 false)"]
```

## 4. 主要な型

### 4.1 `ConvexHullData`（`ConvexHull.h`）

| メンバー | 型 | 意味 |
|---|---|---|
| `verts` | `std::vector<XMFLOAT3>` | 頂点。形状ローカル、スケール未適用。入力点のうち凸包が参照するものを、ソート順のまま詰めたもの |
| `faces` | `std::vector<ConvexFace>` | 面。凸多角形 |
| `faceVerts` | `std::vector<int32_t>` | 面の頂点 index 列。`faces[i].first` から `count` 個が面 `i` の頂点（外から見て CCW） |
| `edges` | `std::vector<ConvexEdge>` | 無向の稜線表。SAT の稜線×稜線軸に使う |
| `volume` | `float` | 密度 1・スケール未適用の体積 |
| `com` | `XMFLOAT3` | 同じく重心 |
| `inertia` | `float[3][3]` | 重心まわりのフルテンソル（一般に非対角） |
| `aabbMin` / `aabbMax` | `XMFLOAT3` | 頂点の AABB |
| `boundRadius` | `float` | 形状原点から最も遠い頂点までの距離。CCD の起動しきい値と粗い棄却に使う |

`Valid()` は `verts.size() >= 4 && faces.size() >= 4 && volume > 0` を返す。

### 4.2 `ConvexFace` / `ConvexEdge`

| 型 | メンバー | 意味 |
|---|---|---|
| `ConvexFace` | `nx, ny, nz` | 外向き単位法線（ローカル、スケール未適用） |
| | `d` | 支持平面 `n·x = d` |
| | `first`, `count` | `faceVerts` 内の開始位置と頂点数（3 以上） |
| `ConvexEdge` | `v0`, `v1` | 端点の頂点 index。`v0 < v1` に正規化済み |
| | `f0`, `f1` | 稜線を共有する 2 面の index。Gauss map の枝刈りに使う |

面を三角形ではなく多角形にしてある理由は、参照面クリップで 4 点接触を出すため（`ConvexHull.h` のコメント）。

### 4.3 上限定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kConvexMaxVerts` | 64 | 頂点数の上限。SAT の稜線ペアが O(EA·EB) になるため。上限に達したら以降の点を足さず、真の凸包の部分集合になる（凸性は保たれる） |
| `kConvexMaxFaces` | `2 * 64 - 4` = 124 | 全面三角形の単体多面体の面数から導いた上限。面の統合は数を減らすだけなので超えない |
| `kConvexMaxEdges` | `3 * 64 - 6` = 186 | 同じく稜線数の上限 |

衝突側は上限を超えた分を黙って切り捨てる（`convex::Body` の配列がこの大きさ）。

## 5. 主要な関数

### 5.1 `BuildConvexHull(points, out)`

- 入力: 点群。出力: `out`。戻り値 `true` は通常の凸包、`false` は縮退（点・線分・平面に潰れている）。
- 縮退時、`out` には入力 AABB の箱が入る。潰れた軸には `extent` の 1e-4 倍（下限 1e-6）の最小厚みを与える。零体積は慣性が発散して剛体が壊れるため（`BuildBoxHull` のコメント）。
- 呼び出し元: `ConvexColliderLibrary::Get`、`Shape2D::RebuildDerived`、`Fracture/FractureBake.cpp` と `Fracture/FractureSkinBake.cpp`（破片の凸包）。

しきい値はすべて形状の広がり `extent`（AABB の最大辺）に比例させる。絶対値で書くと単位系で意味が変わるため。

| 名前 | 式 | 用途 |
|---|---|---|
| `eps` | `max(extent * 1e-5, 1e-7)` | 点が面の外側にあるかの判定、初期四面体の選択 |
| `areaEps` | `max(extent * eps, 1e-12)` | 三角形の外積の長さがこれ以下なら縮退 |
| `planeEps` | `max(extent * 1e-4, 1e-6)` | 面の統合の平面距離、最終の重心検査 |
| `thick` | `max(extent * 1e-4, 1e-6)` | 縮退時の箱の最小厚み |

### 5.2 `ConvexMassProperties(h, sx, sy, sz, volume, com, inertia)`

スケール後の質量特性を返す。`IntegrateMass` に `fabs(sx)` 等を渡すだけの薄い関数。スケールは絶対値で扱う（`ApplyScaledExtents` / `ShapeVolumeWorld` と同じ規約、ヘッダのコメント）。呼び出し元は `Rigid/PhysicsSystem.cpp`（剛体の質量・慣性、複合コライダーの子の凸包）。

### 5.3 `ConvexSupportLocal(h, dx, dy, dz)`

方向に最も遠い頂点の index を返す。同値は index の小さいほうが勝つ（`d > bestDot` の strict）。

### 5.4 `SerializeConvexHull` / `DeserializeConvexHull`

- 書き出しは `kHullBlobVersion`（1）、`verts` / `faces` / `faceVerts` / `edges` の各配列（件数 + 生バイト）、`volume`、`com`、`inertia`、`aabbMin`、`aabbMax`、`boundRadius` の順。
- 読み込みは `Reader` が境界を検査する。件数は `kBlobSanityCap`（`1u << 20`）以下、かつ頂点・面・稜線がそれぞれ `kConvexMax*` 以下であること。面の `first` / `count` の範囲と、`faceVerts` の頂点 index の範囲を検査する。壊れていれば `false`。成功したときだけ `pos` を進める。
- 検査していないもの: `edges` の `v0` / `v1` / `f0` / `f1` の範囲。衝突側（`SatQuery`）は `f0` / `f1` が `faceCount` 以上のものを飛ばすが、`v0` / `v1` は参照時に検査しない。

## 6. 処理の流れ

`BuildConvexHull` の手順（図は [3. 全体図](#3-全体図)）。

1. **前処理。** 非有限の点を落とし、`Zeroed` で `-0.0` を `+0.0` に畳む。`(x, y, z, 元 index)` の全順序（`PointLess`）でソートし、座標が完全一致する点を落とす。ここで入力順への依存をすべて消す。
2. **`BuildTriHull`。** 三角形の凸包を作る（次節）。失敗したら `BuildBoxHull` で箱にして `false` を返す。
3. **詰め直し。** 三角形が参照する頂点だけを、ソート順のまま `out.verts` に並べる。
4. **`MergeFaces`。** 同一平面の三角形を多角形の面にまとめる。
5. **`FinalizeHull`。** `BuildEdges`、AABB、`boundRadius`、`IntegrateMass`（スケール 1）を確定する。
6. **妥当性検査。** `Valid()` であり、重心が全面の支持平面の裏側（`n·com - d <= planeEps`）にあること。駄目なら箱へ退避して `false`。

## 7. アルゴリズム解説

### 7.1 逐次追加の三角形凸包（`BuildTriHull`）

総当たりの逐次追加で、QuickHull ではない（`ConvexHull.h` のコメント）。

1. **初期四面体。** `i0` はソート後の先頭（辞書順最小）。`i1` は `i0` から最も遠い点、`i2` は直線 `i0-i1` から最も遠い点、`i3` は三角形 `i0-i1-i2` の平面から最も遠い点。各選択で距離が `eps` を超えなければ、それぞれ点・線分・平面に潰れているとして `false`。距離が同じなら index の小さいほうを採る（strict `>`）。
2. **向きの補正。** 4 面の重心を使い、重心が表側に来る面は頂点の順を入れ替える。
3. **繰り返し。** 頂点数が `kConvexMaxVerts` に達するか、外側の候補が尽きるまで繰り返す。
   - 外側の候補 `outside`（index 昇順）について、生きている全面への距離の最大値 `dmax` を測る。`dmax <= eps` の点は内側に入ったので候補から除く。`dmax` が最大の点を `pick` にする（同値は先着 = index 小）。1 回の走査で「最遠点の選定」と「内側に入った点の除去」を兼ねる。
   - `pick` から見える面（`PlaneDist > eps`）を集め、可視面の有向辺のうち、逆向きの辺が別の可視面にないものを地平線 `horizon` とする。面 index 昇順 × 面内の辺順で走査するので順序は決定的。
   - 地平線の各辺と `pick` で新しい三角形を作る。**新しい面を全部作れることを確かめてから差し替える。** 1 枚でも縮退していれば、その `pick` を `outside` から外して次の周回へ進む。半分だけ張り替えると凸包が開いて復旧できないため。
4. 生きている面だけを詰めて返す。

`outside` から `pick` を外す処理は、無限ループの修正で入った。外さないと `tris` も `outside` も変わらないまま同じ `pick` が選ばれ続ける（`ConvexHull.cpp` のコメント。`ConvexSelfTest.cpp` に回帰フィクスチャ `TorusRank7Points` がある）。

計算量は、1 周回あたり「候補数 × 生きている面数」の距離計算が主。周回数は追加される頂点数（最大 60 回）で抑えられる。

### 7.2 面の統合（`MergeFaces`）

- 三角形を index 昇順に見て、「法線の内積が `kMergeCos`（0.99995、約 0.57 度）より大きく、`d` の差が `planeEps` 以下」の最初の既存グループへ入れる。なければ新しいグループを作る。64 頂点まで落とした球でも、面同士は十数度離れるので誤統合しない（コメント）。
- 2 枚以上のグループは、グループ内で相方のいない有向辺を境界として集め、`ChainLoop` で 1 本の環につなぐ。単純な閉路にならなければ失敗扱い。
- 環上で一直線に並んだ頂点（外積の長さが `areaEps` 以下）を落とす。判定は元の隣接関係で行うので 1 パスで決まる。
- `NewellPlane` で面の法線と `d` を求める。
- 統合できなかったグループは三角形のまま出す。品質は落ちるが必ず閉じる。

凸包では同一平面の三角形は必ず連結なので、隣接を辿らず全体で突き合わせても結果は同じ（コメント）。

### 7.3 稜線表（`BuildEdges`）

面の巻き順から `(小さい頂点, 大きい頂点, 面)` を作ってソートし、同じ頂点対が並んだ 2 件を 1 本の稜線にする。相方のいない辺（非多様体）は飛ばし、SAT の軸候補から外すだけで済ませる。

### 7.4 質量特性の積分（`IntegrateMass`）

面を先頭頂点から扇状に三角形に分け、原点を頂点とする四面体の寄与を足す。密度は 1。出典はコメントにある Blow & Binstock の手法。

- `det = p0 · (p1 × p2)`（四面体の符号付き体積の 6 倍）。
- 体積 `volume += det / 6`。
- 重心の累積 `comAcc += (p0 + p1 + p2) * det / 24`。
- 共分散 `C = ∫ x xᵀ dV` に `det / 120 * (p0 p0ᵀ + p1 p1ᵀ + p2 p2ᵀ + s sᵀ)`（`s = p0 + p1 + p2`）を足す。行列積を展開せずに済む。
- `volume > 1e-12` でなければ `volume = 0` にして終わる。
- 重心へ平行移動し（`C -= volume * com comᵀ`）、`I = tr(C)·E - C` を作る。

走査順は「面 index 昇順 × 扇の順」で固定。和の丸めまで決定的にするため。非一様スケールでは慣性テンソルが相似変換にならないので、`ConvexMassProperties` はスケール後の頂点で積分し直す。

## 8. 前提と落とし穴

- **決定論。** 生成結果は入力頂点の順序に依らない。最遠点・可視面・面の統合の選択はすべて index 昇順のタイブレークで決める。`.mcvx` のクック blob はフレッシュ生成とビット同一でなければならない。崩れると、キャッシュの有無でワールドハッシュが変わる（`ConvexHull.h` のコメント）。
- **`-0.0` の扱い。** `Zeroed` は分岐で書く。`v + 0.0f` のような値ゲートは使わない（コメントの「M59f1-4」）。
- **失敗時は必ず有効な形状が返る。** 縮退入力も箱が入る。呼び出し側は戻り値 `false` を見ても、`Valid()` な形状として使える。すり抜けより安全という方針。
- **頂点数の上限は 64。** 上限に達すると、遠い点から足した部分集合になる。入力順には依らない。
- **blob を変えるときは版を上げる。** `kHullBlobVersion` は `ConvexHullData` の配置を変えたら上げること。`.mcvx` の表側にも別の版 `kTableVersion` がある（[ColliderLibraries.md](ColliderLibraries.md)）。
- **`BuildConvexHull` の入力点数。** `FractureBake.cpp` のコメントによれば、`BuildConvexHull` は入力点数に対して重い処理を含む。破片の焼き込みは、位置が完全一致する点だけを `DedupPositionsExact` でまとめてから渡している。

## 9. テスト

`RunConvexSelfTest`（スイート名 `convex`、`SelfTestSuites.cpp` では Fast 層）。D3D もウィンドウも使わない。

| 節 | 固定している性質 |
|---|---|
| 単位立方体 | 頂点 8・面 6（同一平面の三角形が四角形に統合）・稜線 12、オイラーの多面体定理 V - E + F = 2、体積 1、重心が原点、慣性テンソルが `diag(1/6)` |
| 入力順に依らない | 立方体の 8 通りの並べ替えで、blob がバイト一致 |
| 重複点と内部点 | 重複と内部点を混ぜても結果が変わらない（`ConvexSelfTest.cpp` の見出しコメントによる） |
| 四面体 | 頂点 4・面 4・稜線 6、体積 1/6、重心 |
| 非一様スケール | スケール 2 の立方体で体積と慣性が解析値と一致。負のスケールは絶対値で扱う |
| 球の点群 | 400 点のフィボナッチ球を並べ替えても blob がバイト一致。頂点数が `kConvexMaxVerts` 以下。体積が球の解析値の 0.8 倍を超え、解析値未満。重心が全面の裏側。`boundRadius` が単位球に合う |
| 縮退入力 | 1 点・共線・共平面・空の点群が、戻り値 `false` かつ `Valid()` な薄い箱になる |
| blob の往復 | 読み戻した結果の再シリアライズがバイト一致。書いたバイト数をちょうど消費する。切り詰めた blob と壊れた版を拒否する |
| 支持点 | `ConvexSupportLocal` の方向選択 |
| 無限ループ回帰 | `TorusRank7Points`（トーラスの破片の 195 点）で `BuildConvexHull` が終了し、有効な凸包を返す |

凸包どうしの衝突、剛体としての静止、慣性の一致などは `Rigid/PhysicsSelfTest.cpp`（`convex:` で始まるチェック）が受け持つ。

## 10. 関連

- [README.md](README.md) — Collider フォルダの入口
- [ConvexCollision.md](ConvexCollision.md) — この凸包を使う SAT
- [ColliderLibraries.md](ColliderLibraries.md) — 遅延生成・キャッシュ・`.mcvx` クック
- Fracture（破片の凸包の焼き込み）: `docs/wiki/Engine/Engine/Physics/Fracture/README.md`
- Rigid（質量と慣性の利用側）: `docs/wiki/Engine/Engine/Physics/Rigid/README.md`
