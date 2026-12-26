# Engine/RayTracing — RT シーンの構築と適用範囲

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/RayTracing/`](../../../../../src/Engine/Engine/RayTracing/) |
| 層 | Engine |
| 関連する仕様 | [ADR-009](../../../../adr/ADR-009-hybrid-path-tracing.md)、[ADR-016](../../../../adr/ADR-016-restir-reflection.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

ECS 側のメッシュとマテリアルを、Renderer 層の `RtPasses` が読める GPU バッファへ変換する。次を受け持つ。

- メッシュ単位の BLAS を焼き、1 本の連結バッファにする（`RtScene`、`FlattenBlas`）
- 毎フレーム、TLAS、インスタンス、マテリアルを作って GPU へ上げる（`RtScene::Update`、`BuildTlas`）
- どのエンティティを BVH に入れるか、どれが RT の GI・影・反射を受けるかの判定（`ResolveRtScope`）
- 上記の CPU 側の回帰テストと、HLSL と同一式の CPU ミラーの検証（`RtSelfTest`）

次は受け持たない。

- コンピュートパスの発行、デノイズ、ReSTIR → [Renderer/RayTracing](../../Renderer/RayTracing/README.md)
- BVH の元データ（`MeshColliderData`）の生成 → Physics の `MeshColliderLibrary`
- ECS からのインスタンス収集 → `RenderSystem`（[Rendering](../Rendering/README.md)）

RT は描画専用レーンで、sim、ワールドハッシュ、リプレイに関与しない（ADR-009）。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`RtScene.h`](../../../../../src/Engine/Engine/RayTracing/RtScene.h) / [`.cpp`](../../../../../src/Engine/Engine/RayTracing/RtScene.cpp) | `RtScene`。BLAS のキャッシュと連結、TLAS・インスタンス・マテリアルの毎フレーム再構築、GPU アップロード |
| [`RtSceneBuild.h`](../../../../../src/Engine/Engine/RayTracing/RtSceneBuild.h) / [`.cpp`](../../../../../src/Engine/Engine/RayTracing/RtSceneBuild.cpp) | `FlattenBlas`、`BuildTlas`。D3D に依存しない純関数 |
| [`RtScope.h`](../../../../../src/Engine/Engine/RayTracing/RtScope.h) / [`.cpp`](../../../../../src/Engine/Engine/RayTracing/RtScope.cpp) | `ResolveRtScope`。RT の適用範囲の判定 |
| [`RtSelfTest.h`](../../../../../src/Engine/Engine/RayTracing/RtSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/RayTracing/RtSelfTest.cpp) | 回帰テスト `RunRtSelfTest` |

## 3. 全体図

```mermaid
flowchart LR
    RS["RenderSystem<br>rtInstances_ を収集"] -->|"InstanceDesc の配列"| UP["RtScene.Update"]
    SC["ResolveRtScope"] -->|"inScene と receiver"| RS
    MC["MeshColliderLibrary<br>MeshColliderData"] --> FB["FlattenBlas"]
    UP --> FB
    UP --> BT["BuildTlas"]
    FB -->|"連結 BLAS"| GB["GPU 構造化バッファ x 6"]
    BT --> GB
    GB -->|"RtSceneBindings"| RP["RtPasses<br>Renderer 層"]
```

## 4. 主要な型

### 4.1 `RtScene`

GPU 常駐の RT シーン。所有者は `RenderSystem` の `rtScene_`。`Update` が毎フレーム呼ばれ、結果は `Bindings()` を `view.rtScene` へ渡して `RtPasses` に届く。Engine 層で D3D リソースを持つが、`GpuParticleBackend` と同じ既存の前例に従う（ヘッダのコメント）。

| メンバー | 型 | 意味 |
|---|---|---|
| `device_` | `GraphicsDevice*` | `Init` で受け取る |
| `blasSlots_` | `unordered_map<uint64_t, BlasSlot>` | メッシュ `AssetID.value` から連結配列での位置（`nodeBase`、`triBase`、`valid`） |
| `blasKeys_` | `vector<uint64_t>` | 前回焼いたメッシュ集合（ソート済み。差分検知用） |
| `nodes_`、`tris_`、`attrs_` | `GpuArray` | 全 BLAS 連結のノード・三角形・頂点属性 |
| `tlas_`、`instances_`、`materials_` | `GpuArray` | 毎フレーム作り直す TLAS、インスタンス、マテリアル |
| `bindings_` | `RtSceneBindings` | `Update` が最後に詰める SRV の束 |
| `triCount_` | `int32_t` | 連結後の三角形数 |
| `buildMs_` | `float` | 直近の `Update` の CPU 時間（ミリ秒） |
| `*Scratch_` | `vector` 各種 | フレーム毎のスクラッチ（アロケーション回避） |

`GpuArray` は `buf`、`srv`、`capacity` を持つ構造化バッファ。`Upload` は容量不足のとき `count + count / 2 + 16` で作り直す（1.5 倍と余裕。毎フレームの再確保を避ける）。

`InstanceDesc`（入力 1 件）は `mesh`、`material`（`AssetID`）と `world`（`XMFLOAT4X4`）。

### 4.2 `RtBlas`

`FlattenBlas` の出力。連結前のローカル index の `nodes`、`tris`、`attrs`。

### 4.3 `RtAabb`

TLAS 構築の入力。インスタンスのワールド AABB（`min`、`max`）。

### 4.4 `RtScope` と `RtScopeLane`

| 型 | メンバー | 意味 |
|---|---|---|
| `RtScopeLane` | `on` | 実効値 |
| | `source` | `RtScopeSource`: `Default`（既定 OFF）、`Explicit`（`RayTracingComponent`）、`Tag`（タグ規則） |
| | `from` | `Explicit` のときの持ち主エンティティ |
| | `tagIndex` | `Tag` のときの決め手。該当が複数なら最小番号 |
| `RtScope` | `inScene` | BVH に入る（反射に映る、RT の影を落とす） |
| | `receiver` | RT の GI・影・反射を受ける |

`source` と `from` は Inspector が「実効: ON（親 X の設定）」と根拠を出すためにある。

## 5. 主要な関数

### `RtScene::Update`

`void Update(const vector<InstanceDesc>& instances, RenderResources& resources, int classOverride)`

- 入力: `RenderSystem` が収集したインスタンス、メッシュ・マテリアルのライブラリ、ReflectionClass の上書き値
- 処理:
  1. `bindings_` と `buildMs_` をリセット。`instances` が空なら終了
  2. `RebuildBlasIfNeeded`（メッシュ集合が変わったときだけ BLAS を焼き直す）
  3. インスタンスごとにワールド AABB（`WorldAabb`）、`worldToLocal`（`XMMatrixInverse`）、`RtInstance`、`RtMaterial` を作る
  4. `BuildTlas` で TLAS を作り、`outOrder` の順にインスタンスを並べ替える
  5. TLAS、インスタンス、マテリアルを `Upload`。成功したら `bindings_` を詰める
- 出力: `Bindings()`。インスタンスが 0 のときは無効（`IsValid() == false`）
- 呼び出し元: `RenderSystem::UpdateRtScene`。RT が何か on（デバッグ表示を含む）で、`rtInstances_` が空でないときだけ呼ぶ

要点。

- マテリアルはインスタンスと 1:1。重複排除しない（32 B/インスタンスなので実害が小さい）。マテリアルを先に引くのは、`RtInstance` が `reflectionClass` を載せるため
- `classOverride` が `[0, kRtReflClassCount)` の範囲外なら off 扱い。打ち間違いが表の外を引く状態にならないよう、ここ 1 か所で正規化する。`Material` 側は書き換えない
- `reflectionClass` は、上書きが有効ならその値、なければ `mat->reflectionClass`、マテリアル未解決なら `kRtReflClassDefault`
- `emissive = linear(baseColor) * emissiveIntensity`。ラスタ側の `gbMaterial.b` と同じ「albedo に強度を掛ける」規約（ADR-009）
- `baseColor` は `SrgbToLinear` 済み
- `mesh` の CPU 頂点がない、`MeshColliderData` が引けない、BLAS が空のインスタンスは黙って除外される

### `RtScene::RebuildBlasIfNeeded`

- 入力: 参照されているメッシュ集合（`AssetID.value` をソートして重複除去）
- 処理: 前回の `blasKeys_` と同じなら何もしない。違えば `blasSlots_` と連結配列を全部作り直す。各メッシュで `meshcol::Resolve`（物理と共用の BVH、lazy 構築とキャッシュ済み）→ `FlattenBlas` → 葉と子 index を連結後の位置へずらして追記
  - 葉: `left = -((-left - 1) + triBase + 1)`
  - 内部: `left += nodeBase`、`right += nodeBase`
- 出力: `nodes_`、`tris_`、`attrs_` へ `Upload`。`[rt] BLAS rebuild` をログに出す（焼き直した回だけ。破壊物が割れて破片メッシュが新たに参照された瞬間のスパイクを観測するため）
- 順序は `AssetID` のソート順なので、同じメッシュ集合から同じ連結配列ができる

### `FlattenBlas`

`void FlattenBlas(const MeshColliderData& src, normals, uvs, RtBlas& out)`

- 三角形を `triOrder` の順に展開し、`RtTri`（`p0`、`e1`、`e2`）と `RtTriAttr` を作る。これで葉が `triOrder` を間接参照せず、`[triStart, triStart + triCount)` の連続範囲を直接指せる
- ノードは index 対応を保って変換。葉は `left = -(triStart + 1)`、`right = triCount`
- 法線や UV が頂点数より少ないメッシュは、面法線（`cross(e1, e2)` の正規化）と UV = 0 で補う
- `src.nodes` か `src.triOrder` が空なら空の `out`。純関数

### `BuildTlas`

`void BuildTlas(const vector<RtAabb>& bounds, vector<RtBvhNode>& outNodes, vector<int32_t>& outOrder)`

- 手順は後述の 7.1。`outOrder` は葉が参照するインスタンス番号列。呼び出し側がこの順にインスタンスバッファを並べ替える
- 空入力は空を返す。呼び出し側は `instanceCount == 0` で無効化できる

### `ResolveRtScope`

`RtScope ResolveRtScope(World& world, EntityID e, const RtTagRules& rules)`

- 処理: 自分から祖先へ辿り（`world.GetParent`）、最初に見つかった `RayTracingComponent` の ON/OFF をレーンごとに採用する。同じループで各階層のタグマスク（`Tags::OwnMask`）を OR で集める
- 個別設定で決まらなかったレーンはタグ規則で決める。OFF 規則に当たれば OFF、次に ON 規則、どれにも当たらなければ既定 OFF
- 決め手のタグは `std::countr_zero(hit)`（最小の番号）
- 呼び出し元: `RenderSystem`（BVH への収集と `rtReceiver` の判定、地形を含む）、`InspectorWindow`（表示）。規則を 1 本にして、エディタの表示と実際の絵が食い違わないようにしている（`RtScope.h` のコメント）

`RayTracingComponent` の値は `kRtScopeInherit`（既定）、`kRtScopeOn`（1）、`kRtScopeOff`（2）。継承と範囲外の値は素通りして親へ進む。個別設定をタグ規則より強くしたのは、「背景タグは全部 ON、ただしこの 1 個だけ OFF」のような例外を物に直接書けるようにするため（コメント）。

## 6. 処理の流れ

```mermaid
sequenceDiagram
    participant R as "RenderSystem"
    participant S as "ResolveRtScope"
    participant U as "RtScene"
    participant G as "GPU"
    R->>S: "各メッシュの適用範囲"
    S-->>R: "inScene が ON なら収集"
    Note over R: "スキンメッシュと半透明は収集しない"
    R->>U: "Update(instances, resources, classOverride)"
    U->>U: "RebuildBlasIfNeeded (集合が変わったときだけ)"
    U->>U: "インスタンスと AABB とマテリアル"
    U->>U: "BuildTlas と並べ替え"
    U->>G: "Upload x 3 (TLAS, 並べ替え済み instances, materials)"
    U-->>R: "Bindings()"
```

収集の条件は `RenderSystem` にある。`rtScope.inScene.on` かつ `SkinnedMeshComponent` を持たず、マテリアルが未解決か `transparent == 0` のものだけを `rtInstances_` に入れる。フラスタムカリングはしない（画面外の物体も反射や GI に効くため）。

## 7. アルゴリズム解説

### 7.1 TLAS の構築（決定論的な中央二分）

`BuildTlasNode` が `[start, start + count)` を再帰分割する。BLAS 側（`MeshColliderLibrary::BuildNode`）と同じ手順で、決定論になるようにしている。

1. 範囲のインスタンスの AABB を結合してノードの AABB にする
2. `count <= kRtTlasLeafSize`（2）または `depth >= 32` なら葉。`order` へインスタンス番号を追記し、`left = -(outStart + 1)`、`right = count`
3. そうでなければ、AABB 中心（centroid）の範囲が最長の軸を選ぶ（同値なら x、y、z の順）
4. `(centroid の軸座標, インスタンス番号)` で `std::sort`。タイブレークがインスタンス番号（収集順）なので結果が一意
5. 中央（`mid = count / 2`）で二分して再帰

計算量は 1 フレームあたり O(N log^2 N)。N が増えるたびに全再構築するので動く物体に無条件で追従できる（ヘッダのコメント）。リファイットや SAH は使っていない。

### 7.2 インスタンス行列

`RtInstance` は `worldToLocal` の 4x3 だけを持つ（行ベクトル規約）。レイの方向を正規化せずにローカルへ移すので、求まる `t` はワールドのパラメータのまま、インスタンス間で直接比較できる。法線をワールドへ戻すときは `mul(float3x3(invRow0..2), nLocal)`（`RtTypes.h` のコメント）。

## 8. 前提と落とし穴

- **決定論。** BLAS の連結順はメッシュ `AssetID` のソート順、TLAS の分割は `(centroid, index)` の全順序なので、同じ入力から同じバイト列ができる（`TestBuildDeterminism` が固定）。ポインタアドレスやハッシュコンテナの走査順には依存していない。`blasSlots_` は `unordered_map` だが、書き込み順は `meshKeyScratch_` のソート順で、走査には使っていない。
- **BLAS のキャッシュはメッシュ集合の差分でしか無効化されない。** 同じ `AssetID` のメッシュの頂点が書き換わっても、この経路では検知しない（集合が同じなら焼き直さない）。未確認だが、ホットリロードやメッシュ再読み込みの扱いは `RenderSystem` 側を確認すること。
- **BVH に載らないもの。** スキンメッシュ、半透明、CPU 頂点のないメッシュ、`MeshColliderData` が引けないメッシュ。影も落とさず、映り込みもしない（ADR-009）。
- **ReflectionClass の範囲。** `ParseMaterialJson` が範囲外を落とす前提で、`RtScene` ではクランプしない（コメント）。上書き値だけは `Update` で範囲検査する。
- **GPU 構造体のレイアウト。** `RtInstance` は 80 B、`RtBvhNode` は 32 B で HLSL と一致させる。変えると golden の撮り直しになる（ADR-016）。
- **Update が毎フレーム呼ぶ負荷。** 実測値は ADR-009 に TLAS 構築が 0.02〜0.20 ミリ秒（CPU）とある。この文書では再測定していない。

## 9. テスト

[`RtSelfTest.cpp`](../../../../../src/Engine/Engine/RayTracing/RtSelfTest.cpp)。スイート名 `rt`、`SelfTestTier::Fast`（`SelfTestSuites.cpp` に登録）。GPU を使わず、HLSL と同一式の CPU ミラー（`RtMath.h`）と純関数を検証する。`RunRtSelfTest` が次の順で呼ぶ。

| テスト | 固定している性質 |
|---|---|
| `TestRayPrimitives` | スラブテストと Möller-Trumbore の境界 |
| `TestBlasTraversal` | 200 三角形のランダムメッシュで、BVH の最近ヒットが総当たり（`BruteForceClosest`）と一致する。葉の範囲が妥当で、全三角形が葉に 1 回ずつ入る。ヒット数が十分あり、レイの張り方が退化していない |
| `TestBuildDeterminism` | 同じ入力から同じバイト列（`memcmp`）が出る。属性が頂点データから来ている（面法線フォールバックに落ちていない） |
| `TestTlas` | 37 インスタンス（葉サイズ 2 で割り切れない）で、`order` が 0..N-1 の並べ替え、葉の範囲の合計がインスタンス数、ルート AABB が全体を包む。空入力は空 |
| `TestSampling` | `RtPcg3d` と `RtCosineHemisphere` の分布 |
| `TestShadowSampling` | 半頂角から cos、円錐サンプル、影レイのオフセット（近景は絶対下限、遠景は距離比例） |
| `TestReflection` | `RtGgxVndf`（alpha = 0 で法線、サンプルの健全性、alpha が大きいほどローブが広がる、z = -1 の法線で ONB が破綻しない）、`RtReflWeight` の連続性 |
| `TestTemporal` | クリップ座標から履歴 UV、速度経路と射影経路の 2 経路、再投影の妥当性、履歴長と重み |
| `TestSvgf` | Rec.709 輝度、モーメントから分散、履歴長で割る / 凍結時は割らない、A-Trous カーネルと深度・法線・輝度の重み |
| `TestRestir` | VNDF pdf の正規化と解析値、target function、streaming RIS の採用確率、resolve の M = 1 ビット一致、Jacobian、merge、M クランプで W が変わらない、temporal 再利用の往復、半径の α スケール、Vogel タップ、クラス表 |

`ResolveRtScope` のテストは [`TagSelfTest.cpp`](../../../../../src/Engine/Engine/Scene/TagSelfTest.cpp) にある（個別設定、タグ規則、既定 OFF の優先順位）。

HLSL そのものの出力は、この自己テストでは検証しない。HLSL と同一式という前提を、C++ 側の式を固定することで担保している。golden によるピクセル回帰は ADR-014、ADR-016 の運用で、この文書では確認していない。

## 10. 関連

- [Renderer/RayTracing](../../Renderer/RayTracing/README.md): GI、影、反射、デノイズ、ReSTIR の GPU パスとアルゴリズム
- [ADR-009](../../../../adr/ADR-009-hybrid-path-tracing.md)、[ADR-016](../../../../adr/ADR-016-restir-reflection.md)
- [Rendering](../Rendering/README.md): `RenderSystem` による収集
- [Scene](../Scene/README.md): タグ（`Tags`、`RtTagRules`）
- [Physics](../Physics/README.md): `MeshColliderLibrary`（BLAS の元データ）
