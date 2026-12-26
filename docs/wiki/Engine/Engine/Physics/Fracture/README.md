# Physics/Fracture — 事前分割型の破壊

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Physics/Fracture/`](../../../../../../src/Engine/Engine/Physics/Fracture/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../../engine_spec.md) §10.8（Destructible fracture）、[ADR-021](../../../../../adr/ADR-021-fracture-destruction.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

エディタで 1 回だけメッシュを Voronoi 分割し、破片の列と「どの破片がどの破片と接着しているか」のグラフを作る（焼き）。
実行時は、物理が出した接触インパルスとスクリプトが与えた損傷から接着を切り、切れて孤立した破片の塊を別の剛体へ昇格させる（破断）。
UE の Chaos Destruction に相当する機能を、決定論を保ったまま実現するため、実行中には分割しない（[ADR-021](../../../../../adr/ADR-021-fracture-destruction.md) 決定 1）。

このフォルダが受け持つこと。

- 閉じたメッシュの判定、平面切断、断面の蓋の生成（[平面切断と蓋.md](平面切断と蓋.md)）
- 開いたメッシュのボクセル化と surface nets による閉じたメッシュへの変換（[ボクセル化.md](ボクセル化.md)）
- 内部シード配置、Voronoi セル切断、非連結分離、極小片統合、凸包、接着グラフ（[焼きパイプライン.md](焼きパイプライン.md)）
- 接着の破断、塊の分離、割れた後の後始末、`onBreak` 通知、損傷の加算（[破断判定.md](破断判定.md)）
- `.mfrac` の登録、破片エンティティの事前生成、スキン破壊の骨割り当て（[資産と破片生成.md](資産と破片生成.md)）
- 回帰テストと計測（[テストと計測.md](テストと計測.md)）

次は受け持たない。

- `.mfrac` のバイト列の読み書き → `src/Engine/Engine/Asset/FractureAsset.h`（[Engine/Asset/](../../Asset/README.md)）
- 凸包の生成 `BuildConvexHull` と凸形状の衝突 → [Physics/Collider/](../Collider/README.md)
- 剛体の積分、接触解決、形状単位インパルスの算出 → [Physics/Rigid/](../Rigid/README.md)
- 骨への追従 `PartFollowSystem` → `src/Engine/Engine/Animation/`
- Inspector の「Generate pieces」と非同期焼き（`FractureBakeService`、`FractureBakeCommit`）→ `src/Editor/Tools/`

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`FractureMesh.h`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureMesh.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureMesh.cpp) | `CheckClosedMesh`、`CutMeshByPlane`（平面切断 + libtess2 による蓋） |
| [`FractureVoxel.h`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureVoxel.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureVoxel.cpp) | 開いたメッシュのボクセル化と surface nets |
| [`FractureBake.h`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureBake.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureBake.cpp) | 焼きの入口 `BakeFracture`。Voronoi 分割、統合、凸包、接着グラフ、`FractureBakeDigest` |
| [`FractureSkinBake.h`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureSkinBake.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureSkinBake.cpp) | 焼き結果の破片へ骨を割り当て、骨空間へ変換 |
| [`FractureLibrary.h`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureLibrary.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureLibrary.cpp) | `.mfrac` の読み込みと `MeshLibrary` / `ConvexColliderLibrary` への登録 |
| [`FractureBuilder.h`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureBuilder.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureBuilder.cpp) | `BuildFracturePieces`。root の子として破片エンティティを組む |
| [`FractureSystem.h`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureSystem.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureSystem.cpp) | 実行時の破断・分離・後始末、`ApplyFractureDamage`、資産解決 |
| [`FractureBenchmark.h`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureBenchmark.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureBenchmark.cpp) | `--fracture-bench` のヘッドレス計測（`RunFractureBenchmark`） |
| [`FractureSelfTest.h`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureSelfTest.cpp) | 分割コアから破断・後始末までの回帰テスト（`RunFractureSelfTest`） |
| [`FractureSkinSelfTest.h`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureSkinSelfTest.h) / [`.cpp`](../../../../../../src/Engine/Engine/Physics/Fracture/FractureSkinSelfTest.cpp) | スキン破壊の回帰テスト（`RunFractureSkinSelfTest`） |

## 3. 全体図

焼きは Editor（または `--fracture-demo`）で 1 回だけ走り、結果は `.mfrac` かメモリ上の登録になる。
実行時の `FractureSystem` は焼き方式を知らず、`.mfrac` の隣接表とコンポーネント欄だけを読む。

```mermaid
flowchart LR
    subgraph Bake["焼き（エディタ・純関数）"]
        direction TB
        B1["CheckClosedMesh"] --> B2["VoxelizeMeshForFracture<br>開いたメッシュのみ"]
        B2 --> B3["BakeFracture<br>Voronoi 分割"]
        B1 --> B3
        B3 --> B4["AssignFractureBonesAndTransform<br>スキンのみ"]
    end
    subgraph Asset["資産"]
        direction TB
        A1[".mfrac<br>FractureAsset"]
        A2["FractureLibrary<br>MeshLibrary と<br>ConvexColliderLibrary へ登録"]
        A1 --> A2
    end
    subgraph Build["シーン構築"]
        C1["BuildFracturePieces<br>root の子に Frag と _cap"]
    end
    subgraph Run["実行時（毎 Tick）"]
        direction TB
        R1["PhysicsSystem<br>形状単位インパルス"] --> R2["FractureSystem::Update"]
        R2 --> R3["ApplyStructuralChanges"]
        R3 --> R4["FractureSystem::ApplyDeferredLocals"]
    end
    B3 --> A1
    B4 --> A1
    A2 --> C1
    A2 --> R2
    C1 --> R1
```

## 4. 主要な型

| 型 | 場所 | 役割 |
|---|---|---|
| `FractureMesh` / `FractureVertex` | `FractureMesh.h` | 分割コア専用の最小メッシュ（位置・法線・UV）。Renderer の `MeshVertex` を持ち込まない |
| `FractureBakeInput` / `FractureBakeResult` / `FracturePieceBake` | `FractureBake.h` | 焼きの入力・結果・破片 1 個 |
| `FractureNeighbor` | `FractureBake.h` | 隣接 1 本（相手の破片 index と接触面積） |
| `FractureAssetHandle` / `FracturePieceRef` | `FractureLibrary.h` | 登録済み資産と破片 1 個の参照（メッシュ ID、凸包 ID、隣接表、骨名） |
| `FractureSystem` | `FractureSystem.h` | 実行時の破断処理。キャッシュと「tick 末に書く LocalTransform の表」を持つ |
| `DestructibleComponent` | `src/Engine/Core/Ecs/Components.h` | 壊せる物の root。強度、後始末の種類、`broken`、`detachedCount` |
| `FracturePieceComponent` | `src/Engine/Core/Ecs/Components.h` | 破片 1 個。`root`、`index`、`brokenBonds`、`damage`、`releaseTicks`、`phase` |

各型のメンバー表は、扱うページに書いた。

| 型 | 詳細 |
|---|---|
| `FracturePieceBake`、`FractureBakeInput`、`FractureBakeResult` | [焼きパイプライン.md](焼きパイプライン.md) |
| `DestructibleComponent`、`FracturePieceComponent`、`FractureSystem` | [破断判定.md](破断判定.md) |
| `FractureAssetHandle`、`FracturePieceRef`、`FractureLibrary` | [資産と破片生成.md](資産と破片生成.md) |

## 5. 処理の流れ

エディタで「Generate pieces」を押してから、壊れるまでの通し。

```mermaid
sequenceDiagram
    participant E as "Editor"
    participant BK as "BakeFracture"
    participant LIB as "FractureLibrary"
    participant BLD as "BuildFracturePieces"
    participant TR as "TickRunner"
    participant PH as "PhysicsSystem"
    participant FS as "FractureSystem"
    E->>BK: FractureBakeInput
    BK-->>E: FractureBakeResult
    E->>LIB: .mfrac を書いて ReloadFromFile
    LIB-->>E: FractureAssetHandle
    E->>BLD: root と asset
    BLD-->>E: Frag と _cap の子を生成
    loop 毎 Tick
        TR->>PH: Update(shapeImpulses 出力あり)
        TR->>FS: Update(shapeImpulses)
        FS->>FS: 荷重 → 接着切断 → 塊分離
        TR->>TR: ApplyStructuralChanges
        TR->>FS: ApplyDeferredLocals
    end
```

実行時の呼び出し元は `src/Engine/Engine/Loop/TickRunner.cpp`。
`AnyDestructibles` が真のときだけ物理に `shapeImpulses` の出力先を渡し、`fractureSystem.Update` を呼ぶ。
`ApplyStructuralChanges`（フェーズ 7）の直後に `ApplyDeferredLocals` を呼ぶ。
Destructible が 1 つも無いシーンでは、どちらの追加処理も走らない。

## 6. アルゴリズムの要約

| 段階 | 手法 | 詳細 |
|---|---|---|
| 閉じ判定 | 位置のビット一致で頂点を溶接し、無向辺の使用数と向きを数える | [平面切断と蓋.md](平面切断と蓋.md) |
| 蓋の生成 | 切断面上の境界辺を輪郭へつなぎ、libtess2 の掃引線法で三角形分割 | [平面切断と蓋.md](平面切断と蓋.md) |
| 開いたメッシュ | 占有格子 → 外側からの塗りつぶし → 曖昧配置の解消 → surface nets | [ボクセル化.md](ボクセル化.md) |
| 内部シード | `Pcg32` の棄却サンプリング + +X レイのパリティ判定 | [焼きパイプライン.md](焼きパイプライン.md) |
| セル | 二等分面の半空間による凸多面体クリップ | [焼きパイプライン.md](焼きパイプライン.md) |
| 接着グラフ | 二等分面の断面を 1 回だけ作り両側へ共有。面積を隣接の重みにする | [焼きパイプライン.md](焼きパイプライン.md) |
| 荷重と破断 | `L_i = C_i + damage_i`、`max(L_i, L_j) >= strength * clamp(area/avgArea, 0.25, 4)` | [破断判定.md](破断判定.md) |
| 塊の分離 | 未切断の接着だけで union-find を作り直す | [破断判定.md](破断判定.md) |

## 7. 前提と落とし穴

- **焼きは純関数で、同じ入力から同じバイト列を返す。** `BakeFracture` は `std::map` / `std::set` と明示的な `std::sort` だけで順序を決め、ポインタや `std::unordered_*` の走査順を使わない。乱数は seed を渡した `Pcg32`。確認用に `FractureBakeDigest` がある。
- **焼きの出力が変わる変更をしたら `kFractureBakeVersion` を上げる。** `.mfrac` の保存名の素になる値で、上げ忘れると別の中身が同じ ID で残る。現在の値は `2`。
- **`ConvexColliderLibrary::Clear()` の後は `FractureLibrary::ReregisterAll()` を必ず呼ぶ。** 忘れると `shape=5` の破片の凸包が解決できず、エラーなしで破片がすり抜ける（ADR-021 決定 7）。本番経路で `Clear()` を呼ぶ場所は、ADR 作成時点で 0 件。
- **`FractureSystem::Update` と `ApplyDeferredLocals` は必ず組で呼ぶ。** 分離した破片の `LocalTransform` は `SetParent` の反映後に書くため、片方だけ呼ぶと姿勢が古いままになる。`Update` の冒頭に `MYE_CHECK(pendingLocals_.empty())` がある。
- **破断・分離の状態は ECS のコンポーネント欄だけに置く。** ECS 外の状態を作らないので、リプレイとスナップショットの被覆が自動で得られる（ADR-021 決定 3）。`FractureSystem` の `assetCache_` と `erroredOnce_` は、捨てても結果が変わらないものに限っている。
- **破片は幾何的にだけ閉じている。** 蓋と外側面は別々にクリップするため、継ぎ目の頂点は数 ulp ずれる。位相的な閉じ（頂点共有）は未対応で、非連結分離は頂点の近さ（`kProximityEpsRelative` = `1e-6`）で行う。ADR-021 の「位相的な閉じの再調査」を参照。
- **破片 1 個の当たりは凸包 1 個で近似する。** 凹んだ破片の当たりは見た目よりわずかに太る。

## 8. テスト

| テスト | 実行 | 概要 |
|---|---|---|
| `RunFractureSelfTest`（スイート名 `fracture`、Full 層） | `Editor.exe --selftest-full`、または `MYE_SELFTEST_ONLY=fracture` | 閉じ判定から後始末 6 種まで 21 節 |
| `RunFractureSkinSelfTest`（スイート名 `fractureskin`、Fast 層） | `Editor.exe --selftest` | 骨割り当てと骨追従の破片 |
| `RunFractureBenchmark` | `Editor.exe --fracture-bench` | 計測専用。合否判定はしない |

各テストが固定している性質は [テストと計測.md](テストと計測.md) にまとめた。

## 9. 関連

- 仕様: [engine_spec.md](../../../../../../engine_spec.md) §10.8
- 設計判断: [ADR-021](../../../../../adr/ADR-021-fracture-destruction.md)
- 計画と作業記録: `plans/m80-destruction/`（spec.md、bench.md、topology-survey.md ほか。計画は実装済みの証拠にならない）
- 隣のモジュール: [Physics/Collider/](../Collider/README.md)（凸包）、[Physics/Rigid/](../Rigid/README.md)（剛体と `ShapeImpulse`）、[Physics/Ragdoll/](../Ragdoll/README.md)（同じ置き場の流儀の構築器）、[Engine/Asset/](../../Asset/README.md)（`.mfrac` の形式）、[Engine/Loop/](../../Loop/README.md)（`TickRunner` の呼び出し順）
- コンポーネント定義: [Core/Ecs/](../../../Core/Ecs/README.md)
