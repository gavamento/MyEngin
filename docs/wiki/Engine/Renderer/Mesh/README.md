# Renderer/Mesh — スケルトン・LOD・インスタンシング・メッシュのバインド

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Renderer/Mesh/`](../../../../../src/Engine/Renderer/Mesh/) |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6（Renderer Specification） |
| 確認したコミット | `2863e97` |

## 1. 役割

メッシュを描くときと、スキンメッシュの姿勢を求めるときの、状態をほとんど持たない部品を集めたフォルダ。次を受け持つ。

- スケルトンとアニメーションクリップのデータ型（`SkinnedModel`）と、その登録先 `SkinnedModelLibrary`
- クリップのサンプリング、ボーンパレットの計算、クロスフェード、多層ブレンド、ルートモーション、2 ボーン IK（`Skeleton.h`）
- スキンメッシュの保守的な AABB（全クリップの全姿勢を包む箱）とそのキャッシュ（`SkinBounds.h`）
- 物理・音がスキンメッシュから形を作るときのバインドポーズ頂点（`MeshShape.h`）
- メッシュ LOD の段の選択（画面サイズとヒステリシス、`MeshLod.h`）
- 同じマテリアル・同じメッシュの連続をまとめる GPU インスタンシング（`MeshInstancing.h`）
- Forward / Deferred が共有する、メッシュ 1 個の頂点バッファ・テクスチャ・定数バッファのバインド（`MeshBind.h`）

次は受け持たない。

- メッシュの実体 `Mesh` と `MeshLibrary`（頂点バッファ・インデックスバッファの作成、デバイス消失からの作り直し）→ [Device/テクスチャとメッシュのライブラリ](../Device/GpuResources.md)
- アニメーションの再生状態、ステートマシン、スキンパレットのキャッシュ → [Engine/Animation](../../Engine/Animation/README.md)、[Engine/Rendering](../../Engine/Rendering/README.md)
- 実際の描画呼び出し → [Renderer/Pipeline](../Pipeline/README.md)、[Renderer/Passes](../Passes/README.md)

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`Skeleton.h`](../../../../../src/Engine/Renderer/Mesh/Skeleton.h) / [`.cpp`](../../../../../src/Engine/Renderer/Mesh/Skeleton.cpp) | スケルトン、クリップ、`SkinnedModelLibrary`、姿勢の計算関数群 |
| [`SkinBounds.h`](../../../../../src/Engine/Renderer/Mesh/SkinBounds.h) / [`.cpp`](../../../../../src/Engine/Renderer/Mesh/SkinBounds.cpp) | スキンメッシュの保守的 AABB と `SkinBoundsCache` |
| [`MeshShape.h`](../../../../../src/Engine/Renderer/Mesh/MeshShape.h) / [`.cpp`](../../../../../src/Engine/Renderer/Mesh/MeshShape.cpp) | バインドポーズの頂点（凸包・メッシュコライダー・ModalSound 用） |
| [`MeshLod.h`](../../../../../src/Engine/Renderer/Mesh/MeshLod.h) | LOD の画面サイズと段の選択、ビューごとの履歴 `LodHistory`（ヘッダのみ） |
| [`MeshInstancing.h`](../../../../../src/Engine/Renderer/Mesh/MeshInstancing.h) / [`.cpp`](../../../../../src/Engine/Renderer/Mesh/MeshInstancing.cpp) | 連続 run の検出 `BuildInstanceRuns` と、ワールド行列の構造化バッファ `MeshInstanceBuffer` |
| [`MeshBind.h`](../../../../../src/Engine/Renderer/Mesh/MeshBind.h) | `PerObjectCB` / `MaterialCB` と、バインドを省く `MeshBindState`（ヘッダのみ） |

このフォルダに SelfTest は無い。テストは呼び出し側のフォルダにある（§9）。

## 3. 全体図

```mermaid
flowchart TD
    lib["SkinnedModelLibrary<br>(SkinnedModel の台帳)"] --> sk["Skeleton.h<br>ComputeJointLocals 系"]
    sk -->|"locals"| pal["ComputeBonePalette<br>パレット (転置済み)"]
    sk -->|"locals"| ik["SolveTwoBoneIk<br>OffsetJointGlobal"]
    sk --> sb["SkinBounds<br>保守的 AABB"]
    sk --> ms["MeshShape<br>バインドポーズ頂点"]
    mesh["Mesh / MeshLibrary<br>(Device/GpuResources)"] --> sb
    mesh --> ms
    mesh --> lod["MeshLod<br>SelectLod"]
    lod --> runs["MeshInstancing<br>BuildInstanceRuns"]
    runs --> bind["MeshBind<br>BindMeshBuffers ほか"]
    bind --> paths["ForwardPath / DeferredPath<br>ShadowPass"]
    pal --> paths
```

## 4. 主要な型

### 4.1 `SkeletonJoint` / `JointTrack` / `SkeletalClip` / `SkinnedModel`

行列はすべて行ベクトル規約（`頂点 * M`）。座標は Z 反転済み（右手系 → 左手系）。

`SkeletonJoint`:

| メンバー | 型 | 意味 |
|---|---|---|
| `parent` | `int32_t` | 親ジョイントの index。-1 はルート |
| `name` | `std::string` | ジョイント名。部位ソケットが名前で引く（M48a） |
| `inverseBind` | `XMFLOAT4X4` | メッシュ空間 → ジョイントのバインド局所空間 |
| `bindT` / `bindR` / `bindS` | `XMFLOAT3` / `XMFLOAT4` / `XMFLOAT3` | バインドポーズのローカル TRS。トラックが無いチャネルで使う |

`JointTrack` は T・R・S それぞれに時刻列（秒）と値列を持つ（`tTimes` / `tVals` など）。空のチャネルはバインド値を使う。
`SkeletalClip` は `name`、`duration`（秒）、`tracks`（ジョイント数ぶん）を持つ。

`SkinnedModel`:

| メンバー | 型 | 意味 |
|---|---|---|
| `joints` | `std::vector<SkeletonJoint>` | スケルトン |
| `clips` | `std::vector<SkeletalClip>` | クリップ群 |
| `revision` | `uint64_t` | `SkinnedModelLibrary::Register` が振る登録通番。派生キャッシュ（保守的 AABB）の無効化に使う。0 は未登録 |

`FindJointByName`（先頭一致、空名は -1）と `FindClipByHash`（`HashStr(クリップ名)` で引く。M89b）を持つ。

### 4.2 `SkinnedModelLibrary`

| メンバー | 型 | 意味 |
|---|---|---|
| `models_` | `unordered_map<uint64_t, SkinnedModel>` | AssetID の値 → モデル |
| `names_` | `unordered_map<uint64_t, std::string>` | 列挙用の名前 |
| `registerCount_` | `uint64_t` | `revision` の出所 |

`Register` は同名なら差し替える。`Enumerate` は `SkinnedModelEntry`（`hash` と `name`）を返す。
`GpuResources.h` の `AssetEntry` を使わないのは、`GpuResources.h` がこのヘッダを include する下流側だから（ヘッダのコメント）。
GPU のオブジェクトを持たないので、デバイス消失の復旧では何もしない（`RenderResources::ReleaseGpu` のコメント）。

### 4.3 `SkeletalLayer`

多層ブレンド（M89a）の 1 層。`clip`（範囲外はバインドポーズ）、`timeSec`、`weight`（`int32_t`。0 以下は評価しない）。
重みを整数で持つのは、層を畳む比 `w_i / (w_0 + ... + w_i)` を整数の和から作り、float の累積誤差を持たないため。上限は `kMaxSkeletalLayers = 8`。

### 4.4 `TwoBoneIkGoal`

| メンバー | 型 | 意味 |
|---|---|---|
| `endJoint` | `int32_t` | 先端。中間はその親、根は中間の親 |
| `target` | `XMFLOAT3` | 先端を置く位置（エンティティ空間） |
| `useRotation` / `targetRotation` | `bool` / `XMFLOAT4` | 先端の回転を指定するか |
| `hasPole` / `pole` | `bool` / `XMFLOAT3` | 中間を曲げる側の指定 |
| `weight` | `float` | 0〜1。0 は何もしない |

### 4.5 `SkinnedLocalAabb` と `SkinBoundsCache`

`SkinnedLocalAabb` は `min` / `max`。空間は「パレットを掛けた後、ワールド行列を掛ける前」。

`SkinBoundsCache`:

| メンバー | 型 | 意味 |
|---|---|---|
| `entries_` | `std::map<std::pair<uint64_t, uint64_t>, Entry>` | (モデル, メッシュ) の組 → 結果 |
| `Entry::modelRevision` / `meshRevision` | `uint64_t` | 計算したときの登録通番 |
| `Entry::valid` / `box` | `bool` / `SkinnedLocalAabb` | 結果 |
| `computed_` | `size_t` | 計算した回数（テスト用） |

組はエンティティでしか決まらないので、登録時ではなく最初に描くときに計算する。どちらかの `revision` が変わったら計算し直す（ホットリロード）。

### 4.6 `LodSelectParams` と `LodHistory`

`LodSelectParams` は `lodBias`（既定 1。1 より大きいと詳細な段を長く使う）と `forcedLod`（-1 は自動）。

`LodHistory` はビューごとの前フレームの段を、エンティティの index で引く表。

| メンバー | 型 | 意味 |
|---|---|---|
| `stage_` | `std::vector<uint8_t>` | index → 前フレームの段 |
| `generation_` | `std::vector<uint32_t>` | `entity.generation + 1`。0 は無効スロット |

世代が違えば履歴なし（-1）を返す。破棄されて再利用されたスロットに前の持ち主の段を引き継がせないため。書き込みは直列の段だけで行い、並列の段は `Get` だけを呼ぶ（コメント）。

### 4.7 `MeshInstanceRun` と `MeshInstanceBuffer`

`MeshInstanceRun` は `first`（items 内の開始）、`count`（常に 2 以上）、`base`（インスタンスバッファ内の開始位置）。

`MeshInstanceBuffer` は `buffer_`（DYNAMIC の構造化バッファ）、`srv_`、`capacity_`（要素数）を持つ。Forward / Deferred / Shadow の各パスが 1 個ずつ所有する。

### 4.8 `PerObjectCB` / `MaterialCB` / `MeshBindState`（`MeshBind.h`）

`PerObjectCB` は `forward_lit.hlsl` / `deferred_gbuffer.hlsl` の `PerObject`（b1）と一致させる。

| メンバー | 型 | 意味 |
|---|---|---|
| `world` | `XMFLOAT4X4` | ワールド行列 |
| `baseColor` | `XMFLOAT4` | ベースカラー |
| `instanceBase` | `int32_t` | インスタンスバッファ内の開始位置（M38f） |
| `rtReceiver` | `float` | RT を受ける面か（1 / 0）。GBuffer 系シェーダ 3 本だけが読む |
| `remapPlus1` | `int32_t` | GPU オクルージョンの remap 番号 + 1。0 は無効 |
| `instPad` | `float` | 詰め物 |

`MaterialCB`（b2、32 バイト。`static_assert` で固定）は `metallic`、`roughness`、`hasNormal`、`emissive`、`shadingModel`、`hasOrm`、`shadingPad[2]`。

`MeshBindState` は直前に張った `mesh` / `texture` / `normal` / `orm` の AssetID 値を覚え、同じなら張り直さない。

| 定数 | 値 | 意味 |
|---|---|---|
| `kForwardNormalSlot` | 2 | `forward_lit` のノーマルマップ（t1 は影） |
| `kGBufferNormalSlot` | 1 | GBuffer のノーマルマップ |
| `kForwardOrmSlot` | 10 | `forward_lit` の金属度・粗さ（t3〜t9 が埋まっているため） |
| `kGBufferOrmSlot` | 2 | GBuffer の金属度・粗さ |

## 5. 主要な関数

### 5.1 姿勢の計算（`Skeleton.h`）

| 関数 | 入力 → 出力 | 要点 |
|---|---|---|
| `ComputeJointLocals(model, clip, timeSec, outLocals)` | クリップと時刻 → 全ジョイントのローカル行列 | `local = S * R * T`。M18 からビット不変であることが selftest の対象 |
| `JointGlobalFromLocals(model, locals, jointIndex)` | ローカル列 → 1 ジョイントのグローバル行列 | 親チェーンを上へたどって掛ける。範囲外は恒等 |
| `ComputeBonePalette(model, clip, timeSec, out)` | → パレット | 各ジョイントで `transpose(inverseBind * global)`。シェーダへそのまま上げる |
| `ComputeJointGlobal(model, clip, timeSec, jointIndex)` | → 1 ジョイントのグローバル | 毎回全ローカルを作り直すので、複数ジョイントを引くなら `ComputeJointLocals` を 1 回だけ呼ぶ |
| `ComputeJointLocalsBlended(...)` | 2 クリップ → 混ぜたローカル | T / S は線形、R は slerp。行列同士を線形に混ぜない（回転成分が縮んで皮膚が痩せる） |
| `ComputeJointLocalsLayered(model, layers, layerCount, outLocals)` | 層の列 → ローカル | §7.2 |
| `SampleJointTranslation` / `FindRootJoint` / `SampleJointYaw` | ルートモーション（M89j / M89k） | ヨーは swing-twist の twist を `(cos(θ/2), sin(θ/2))` で返す。sqrt と四則だけ |
| `SolveTwoBoneIk(model, goal, locals)` | locals を書き換える | §7.3 |
| `OffsetJointGlobal(model, joint, offset, locals)` | 1 ジョイント（と子孫）をずらす | 足の接地の骨盤（M89m） |
| `ComputeBonePaletteWithOverrides(...)` | override 付きパレット | ラグドール（M60g1）。override が無ければ `ComputeBonePalette` とビット一致 |
| `ExpandToLinearKeys(interp, times, raw, comps, normalize, sampleHz, outTimes, outVals)` | Step / CubicSpline のキー → 線形キー列 | glTF の補間を読み込み時に線形へ直す（M89p） |

呼び出し元: `SkinningSystem.cpp` と `AnimatorController.cpp`（[Engine/Animation](../../Engine/Animation/README.md)）がサンプリング・ブレンド・IK を呼ぶ（Grep で確認）。

### 5.2 `bool ComputeSkinnedLocalAabb(const SkinnedModel& model, const std::vector<XMFLOAT3>& positions, const std::vector<MeshSkinVertex>& skin, SkinnedLocalAabb& out)`

- 入力: モデル、メッシュの CPU 側の位置とスキン属性。
- 処理: §7.4 の骨ごとの箱の和集合。
- 出力: 成功で `true`。位置が空、属性の数が合わない、結果が非有限なら `false`（呼び出し側は常に可視として扱う）。
- 呼び出し元: `SkinBoundsCache::Get`。キャッシュは `RenderSystem`（[Engine/Rendering](../../Engine/Rendering/README.md)）が持つ。

`ComputeSkinnedPoseAabb` は同じ方法で 1 姿勢だけを包む（余白なし）。エディタの選択枠・Focus 用。

### 5.3 `const std::vector<XMFLOAT3>* MeshShapePositions(const SkinnedModelLibrary& models, const Mesh& mesh, std::vector<XMFLOAT3>& scratch)`

- `mesh.skinModel` が空なら `&mesh.positions` を返す。
- スキンに結ばれたメッシュ（FBX）は、バインドポーズのパレットを掛けた頂点を `scratch` に作って返す。FBX はエンティティが恒等で、cm → m の 0.01 をパレットが持つため、`positions` のままだと描画より 100 倍大きい形になる（コメント）。
- スキンがまだ未登録なら `nullptr`。呼び出し側は結果をキャッシュしてはならない。
- 呼び出し元: `MeshColliderLibrary.cpp`、`ConvexColliderLibrary.cpp`、`ModalSoundLibrary.cpp`（Grep で確認）。

`ComputeBindPosePositions` の式はスキニングシェーダ（`forward_skinned.hlsl`）と同じ。重みの和が 1e-4 以下の頂点はそのまま、それ以外は `sum_k w_k * (p * transpose(palette[k]))`。

### 5.4 `uint32_t SelectLod(const std::vector<MeshLodLevel>& lods, float screenSize, int32_t prevLod, const LodSelectParams& params)`

§7.5 を参照。純関数。呼び出し元は `RenderSystem`（Grep で確認）。画面サイズは `LodScreenSize` / `BoxScreenSize` で求める。`BoxScreenSize` は LOD と URO（アニメの間引き）が共有する。

### 5.5 `void BuildInstanceRuns(const std::vector<RenderItem>& items, const std::vector<uint8_t>& canInstance, std::vector<MeshInstanceRun>& outRuns, std::vector<XMFLOAT4X4>& outWorlds)`

- 入力: ソート済みの不透明キュー（マテリアル → メッシュ → viewZ の順）と、項目ごとのインスタンス化可否。
- 処理: 先頭から、`canInstance` が真で、`material`・`mesh`・`lod`・`rtReceiver` がすべて等しい項目が 2 件以上続く範囲を 1 つの run にする。`canInstance[i] = false`（スキン、シェーダ差し替え、欠損リソース）は run に入らず、境界にもなる。
- 出力: run の列と、run に入った項目のワールド行列（row-major のまま）。
- 計算量: O(項目数)。items の並び順だけで決まる（決定的）。
- 呼び出し元: `ForwardPath.cpp`、`DeferredPath.cpp`、`ShadowPass.cpp`、`ShadowAtlas.cpp`（Grep で確認）。

### 5.6 `bool MeshInstanceBuffer::Upload(GraphicsDevice& device, const std::vector<XMFLOAT4X4>& worlds)`

容量が足りなければ `max(total, capacity_ * 2 + 256)` 要素に作り直す（`CpuParticleBackend` と同じ成長則）。その後 `D3D11_MAP_WRITE_DISCARD` で全体を書き換える。
D3D11 の `SV_InstanceID` は `StartInstanceLocation` に関係なく 0 から始まるので、バッファ内の開始位置は `PerObjectCB::instanceBase` で渡す（ヘッダのコメント）。

### 5.7 バインド関数（`MeshBind.h`）

| 関数 | 処理 |
|---|---|
| `BindMaterialTextures(dc, textures, mat, normalSlot, ormSlot, bound)` | アルベドを t0、ノーマルを `normalSlot`、ORM を `ormSlot` へ張る。無ければ `White`。`bound` と同じなら省く |
| `BindMeshBuffers(dc, mesh, meshId, bound)` | 頂点バッファ（ストライド `sizeof(MeshVertex)`）と R32_UINT のインデックスバッファを張る |
| `MakeMaterialCB(mat)` | `Material` から `MaterialCB` を作る。`hasNormal` / `hasOrm` はテクスチャ ID が null でないか |

Forward の不透明・インスタンス、Deferred の GBuffer・インスタンス・透明後段の 5 か所が同じ手順で描くため、違いのあるノーマルマップのスロットだけを引数に出して 1 本にした（ヘッダのコメント）。

## 6. 処理の流れ

描画パスが不透明キューを描くときの、LOD → run → バインドの順。

```mermaid
sequenceDiagram
    participant RS as "RenderSystem"
    participant L as "MeshLod"
    participant P as "ForwardPath / DeferredPath"
    participant I as "MeshInstancing"
    participant B as "MeshBind"
    RS->>L: BoxScreenSize と LodHistory.Get
    L-->>RS: SelectLod の段
    RS->>RS: RenderItem.lod を設定し LodHistory.Set
    P->>I: BuildInstanceRuns(items, canInstance)
    I-->>P: runs と worlds
    P->>I: MeshInstanceBuffer.Upload(worlds)
    loop run ごと
        P->>B: BindMaterialTextures / BindMeshBuffers
        P->>P: PerObjectCB.instanceBase = run.base
        P->>P: DrawIndexedInstanced
    end
    loop run に入らない項目
        P->>B: BindMaterialTextures / BindMeshBuffers
        P->>P: DrawIndexed
    end
```

RenderSystem 側の手順は呼び出し関係（`SelectLod` を呼ぶのが `RenderSystem.cpp`）までを確認した。各パス内の描画ループの細部は [Renderer/Pipeline](../Pipeline/README.md) を参照。

## 7. アルゴリズム解説

### 7.1 クリップのサンプリング

`FindSpan` は昇順の時刻列から、`times[i0] <= t < times[i0+1]` となる区間を線形探索で探す（キー数が小さいため。コメント）。範囲外は端にクランプする。
T と S は `XMVectorLerp`、R は `XMQuaternionSlerp` で補間する。ジョイント 1 個あたり O(キー数)。

### 7.2 多層ブレンド（`ComputeJointLocalsLayered`）

重みが正の層だけを先頭から最大 8 枚取り出す。

- 0 枚ならバインドポーズ、1 枚なら `ComputeJointLocals` をそのまま呼ぶ（単一クリップのステートが旧経路とビット一致することをこの分岐で固定）。
- 2 枚以上なら、層 i を「ここまでの結果」と比 r_i で混ぜる。

r_i = w_i / (w_0 + w_1 + ... + w_i)

和は `int64_t` で持ち、float へは 1 回だけ変換する。2 層なら `ComputeJointLocalsBlended` と同じ混ぜ方になる。層の順序で結果が変わるので、並びも入力の一部である。

### 7.3 2 ボーン IK（`SolveTwoBoneIk`）

先端 c、中間 b（c の親）、根 a（b の親）の 3 ジョイントを回す。骨の長さは変えない。

1. 3 ジョイントのグローバル位置を求め、上腕長と前腕長を出す。どちらかが `kIkEpsilon` 未満なら何もしない。
2. 目標を「今の先端」から `goal.target` へ `weight` だけ寄せる。
3. 届かない距離は伸び切り・縮み切りで止める（根から目標への直線上）。
4. 根と中間は「今の向き → 新しい向き」の最短の弧で回す。弧は `ShortestArc` が半角公式 `(u×v, 1 + u·v)` を正規化して作り、`acos` / `atan2` を使わない。ちょうど逆向きは u に垂直な軸で 180 度。

`weight` は目標・曲げ面・先端の回転をそれぞれ線形に寄せるので、0 の近くで姿勢が飛ばない（コメント）。

### 7.4 保守的 AABB（骨ごとの箱の和集合）

スキニングは頂点位置の凸結合（重みの和 1）なので、各ボーンに影響する頂点の箱を、そのボーンの行列で動かした像の和集合は、その姿勢の全頂点を包む（コメント）。

```mermaid
flowchart TD
    A["BuildEnvelopes<br>ボーンごとの頂点の箱 (バインド空間)<br>重み和 <= 1e-4 は rigid へ"] --> B["samplePose(-1, 0)<br>バインドポーズ"]
    B --> C["クリップごとに CollectSampleTimes<br>キー時刻 + 0 + 末尾<br>間を 1/30 秒以下に刻む"]
    C --> D["各時刻で ComputeJointLocals<br>ComputeGlobals"]
    D --> E["ExtendPosedEnvelopes<br>箱の 8 隅を inverseBind * global で送る"]
    E --> F{"全時刻を処理した?"}
    F -->|"いいえ"| D
    F -->|"はい"| G["余白 = max(最長辺 * 0.5, 0.05 m)"]
```

| 定数 | 値 | 意味 |
|---|---|---|
| `kMaxSampleStepSec` | 1/30 秒 | キーの間をこれより粗く空けない（回転補間の弧が両端より外へ膨らむ分を拾う） |
| `kMaxSamplesPerClip` | 8192 | 1 クリップのサンプル数の上限。超えたら等間隔に間引き、末尾は必ず残す |
| `kMarginRatio` | 0.5 | 余白 = 最長辺の半分 |
| `kMinMarginM` | 0.05 m | 余白の下限 |
| `kWeightSum` | 1e-4 | スキニングする頂点の閾値（シェーダと同じ） |

余白は、クリップ間のブレンドと 2 ボーン IK・足の接地が作る、どのキーフレームにも無い姿勢の分（ヘッダのコメント）。ラグドールは骨がアニメと無関係に動くので、呼び出し側が常に可視にする。
計算量は O(ボーン数 × サンプル時刻数 × 8) に、各時刻のローカル行列計算が加わる。結果は入力だけで決まる。

### 7.5 LOD の段選択（ヒステリシス付き）

画面サイズ s は外接球の半径 r、距離 d、投影行列の `_22`（`projScaleY`）から求める。

- 透視: s = r × projScaleY / max(d, 1e-4)
- 正射影: s = r × projScaleY

段 k（1 以上）は `s × lodBias < lods[k].screenSize` のとき選ばれる。前フレームの段 p があるときは、境目で段が毎フレーム行き来しないように幅を付ける（`kLodHysteresis = 0.1`）。

- 粗い側へ進む: `s × lodBias < lods[p+1].screenSize × (1 - 0.1)`
- 細かい側へ戻る: `s × lodBias >= lods[p].screenSize × (1 + 0.1)`

`forcedLod >= 0` ならその段（無ければ最も粗い段）。`Mesh::LodRange` も、段数を超える指定は最も粗い段へ寄せる。

## 8. 前提と落とし穴

- **ビット一致の約束。** `ComputeJointLocals` は M18 から結果が変わらないことを selftest が固定している（pose checksum）。ブレンドを別関数にしてあるのはこのため。`ComputeJointLocalsLayered` の 1 層の分岐と、`ComputeBonePaletteWithOverrides` の override 無しの経路も、旧経路とビット一致することが前提。式や積の順序を変えると、Replay や golden 画像が変わる。
- **重みの整数化。** 多層ブレンドの重みを float で累積しない。比は整数の和から 1 回だけ float にする。
- **`LodHistory` の書き込みは直列の段だけ。** 並列のカリング段から `Set` を呼ばない。
- **`SkinBoundsCache` は描画スレッドの直列部でだけ呼ぶ**（ヘッダのコメント）。`std::map` を使っているので走査順は決定的。
- **`PerObjectCB` の `rtReceiver` は既定 0。** `po = {}` で作るので、GBuffer へ描く 3 か所で `RenderItem::rtReceiver` を必ず入れる。入れ忘れると RT が全部の面で消える（コメント）。
- **`MaterialCB` と HLSL の `MaterialParams` は 32 バイトで一致させる。** `static_assert` が C++ 側だけを守る。
- **ノーマルマップのスロットはパスで違う。** Forward は t2、GBuffer は t1。Deferred の透明後段は `forward_lit` を使うので t2。
- `MeshShapePositions` が `nullptr` を返したら結果をキャッシュしない（スキンが後から登録されうる）。

## 9. テスト

このフォルダに SelfTest は無い。対応するテストは次のファイルにある（いずれも Grep で `SkinBoundsCache` / `SelectLod` / `ComputeBonePalette` などの使用を確認）。各テストの検査項目は、それぞれのモジュールのページを参照する。

| テスト | 対象 |
|---|---|
| `src/Engine/Engine/Animation/SkeletonSelfTest.cpp` | サンプリング、パレット、ブレンド、IK |
| `src/Engine/Engine/Rendering/SkinBoundsSelfTest.cpp` | 保守的 AABB とキャッシュ |
| `src/Engine/Engine/Asset/MeshLodSelfTest.cpp` | LOD の段選択と index buffer の範囲 |
| `src/Engine/Engine/Physics/Ragdoll/RagdollSelfTest.cpp` | override 付きパレット |
| `src/Engine/Renderer/Pipeline/RenderSelfTest.cpp` | インスタンシングを含む描画 |

## 10. 関連

- [Renderer/Device — テクスチャとメッシュのライブラリ](../Device/GpuResources.md) — `Mesh`、`MeshLibrary`、`MeshVertex`
- [Renderer/Pipeline](../Pipeline/README.md)、[Renderer/Passes](../Passes/README.md) — 描画の本体
- [Engine/Animation](../../Engine/Animation/README.md) — 再生とステートマシン
- [Engine/Rendering](../../Engine/Rendering/README.md) — `RenderSystem`（LOD の選択、`SkinBoundsCache` の所有）
- [engine_spec.md](../../../../../engine_spec.md) §6
