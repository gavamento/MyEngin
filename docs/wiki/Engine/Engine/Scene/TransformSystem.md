# Engine/Scene — `TransformSystem`

| 項目 | 内容 |
|---|---|
| 対象ソース | [`TransformSystem.h`](../../../../../src/Engine/Engine/Scene/TransformSystem.h)、[`TransformSystem.cpp`](../../../../../src/Engine/Engine/Scene/TransformSystem.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4.4（Transform Hierarchy）、§11.2（規則 7）、[ADR-028](../../../../adr/ADR-028-sim-parallelism.md) |
| 確認したコミット | `2863e97` |

`TransformSystem` は、各エンティティの `LocalTransform`（親からの相対姿勢）と親子関係から、`WorldMatrixComponent`（ワールド行列）を計算する。
再帰は使わず、深度の浅い順に並べた配列を先頭から処理する。シーン全体の位置づけは [README.md](README.md) を参照。

## 1. メンバー変数

| メンバー | 型 | 意味 |
|---|---|---|
| `sorted_` | `std::vector<EntityID>` | `HierarchyComponent` を持つ全エンティティ。（深度、`EntityID::index`）の昇順 |
| `levels_` | `std::vector<std::pair<size_t, size_t>>` | `sorted_` の中の、同じ深度が続く範囲 `[begin, end)`。深度 0 から順に並ぶ |
| `lastTrs_` | `std::vector<TrsBits>` | 前回計算したときの `LocalTransform` の生ビット。`EntityID::index` で引く |
| `state_` | `std::vector<uint8_t>` | スロットごとの状態フラグ。`EntityID::index` で引く |
| `stats_` | `Stats` | 直近の `Update` で再計算した件数（`computed`）と省略した件数（`skipped`） |

`TrsBits` は `float v[10]` で、`position`（3）、`rotation`（4）、`scale`（3）の 40 バイトをそのまま写したものである。`LocalTransform` が 40 バイトの連続した配置であることは `static_assert` で確かめている。

定数:

| 定数 | 値 | 意味 |
|---|---|---|
| `kSlotValid` | 1 | `lastTrs_` のそのスロットが有効 |
| `kSlotChanged` | 2 | この Tick で再計算した。子が省略できるかの判定に使う |
| `kTransformGrain` | 256 件 | 1 レベルの件数がこれより少なければ並列にせず直列で処理する |

## 2. 関数

### `void Update(World& world)`

- 入力: ワールド。
- 処理:
  1. `World::HierarchyDirty()` が真なら `Rebuild` を呼び、`ClearHierarchyDirty()` で印を下ろす。
  2. `World::SimCacheEnabled()` を読んで、省略経路を使うかどうかを決める。
  3. `levels_` を深度の浅い順に処理する。各レベルの中は `jobs::System().ParallelRanges` で並列に処理する。1 件ごとに、省略経路なら `UpdateCached`、そうでなければ `ComputeWorld` を呼ぶ。
  4. `stats_` を更新する。
- 状態への書き込み: 各エンティティの `WorldMatrixComponent::value`、`lastTrs_`、`state_`、`stats_`。`Rebuild` が走った場合は `HierarchyComponent::depth` も書く。

呼び出し元:

| 呼び出し元 | タイミング |
|---|---|
| `TickRunner.cpp`（フェーズ 4） | 毎 Tick。衝突判定などより前に呼び、ワールド位置を Tick の中で確定させる |
| `EngineLoop.cpp`（フェーズ 6） | 毎 Frame。シーンを描画する直前 |
| `EngineLoop.cpp`（ImGui の後） | `app.WantsRenderViewsLate(ctx)` が真の Frame。ギズモなどで動かした結果を同じ Frame に反映する |
| `EditorApp.cpp`（`actorTransform_`） | ミニシーン編集モード。エンジンの Tick はミニシーンを回さないため、エディタが自分で呼ぶ |

ワールド行列は `LocalTransform` と親子関係だけから決まる派生値なので、Frame の側で何度呼んでもシミュレーションの状態は変わらない（`EngineLoop.cpp` のコメント）。

### `void Rebuild(World& world)`（内部）

階層が変わったときに、`sorted_` と `levels_` を作り直す。

1. `HierarchyComponent` を持つ全エンティティを `ForEachArchetype` で集める。同時に `EntityID::index` の最大値を求める。
2. 全エンティティの深度を計算する（3.1）。結果を `HierarchyComponent::depth` に書き戻す。
3. （深度、`EntityID::index`）で並べ替えて `sorted_` を作る。
4. 同じ深度が続く範囲を `levels_` に記録する。
5. `lastTrs_` を最大 index + 1 の長さにし、`state_` を全部 0 にする。計算の省略に使う記録は、ここですべて無効になる。

### `void UpdateCached(World& world, EntityID e)`（内部）

1 エンティティ分の更新。前回と同じ結果になると分かる場合は計算を省く（3.3）。

### `ComputeWorldFrom` と `ComputeWorld`（ファイル内の関数）

`ComputeWorldFrom(world, lt, wm, h)` がワールド行列を計算する唯一の関数で、通常経路と省略経路の両方がこれを呼ぶ。

```cpp
XMMATRIX local = XMMatrixAffineTransformation(s, XMVectorZero(), r, t);
if (!h->parent.IsNull()) {
    if (auto* pw = world.GetComponent<WorldMatrixComponent>(h->parent)) {
        local = XMMatrixMultiply(local, XMLoadFloat4x4(&pw->value));
    }
}
XMStoreFloat4x4(&wm->value, local);
```

式で書くと、行ベクトルの規約で次のとおり。

```
ローカル行列 = スケール × 回転 × 平行移動
ワールド行列 = ローカル行列 × 親のワールド行列（親がいなければローカル行列のまま）
```

`ComputeWorld(world, e)` は、3 つのコンポーネントを取り出して `ComputeWorldFrom` を呼ぶだけである。どれかが取れなければ何もしない（破棄の直後など。次の `Rebuild` で配列から外れる）。

## 3. アルゴリズム解説

### 3.1 深度の計算（親チェーンのメモ化）

深度は「親をたどって根に着くまでの段数」である。エンティティごとに親を根までたどると、深い階層では合計の手間が増える。そこで、一度求めた深度を表（`memo`）に覚えておき、たどる途中で深度が分かっている祖先に着いたらそこで止める。

深度の規則は次の 3 つで、`TransformSystem.cpp` のコメントが「変えない」と明記している。

| 親の状態 | 深度 |
|---|---|
| 親が null | 0 |
| 親が生きていて `HierarchyComponent` を持つ | 親の深度 + 1 |
| それ以外（破棄済み、世代が合わない、`HierarchyComponent` がない） | 1 |

手順:

```mermaid
flowchart TD
    S["エンティティ e の深度を求める"] --> A{"memo に e の深度があるか"}
    A -->|"ある"| R["その値を使う"]
    A -->|"ない"| B["chain に今の index を積む"]
    B --> C{"親は null か"}
    C -->|"はい"| D0["base = 0 で打ち切り"]
    C -->|"いいえ"| E{"親は集めた集合にいて<br>世代も一致するか"}
    E -->|"いいえ"| D1["base = 1 で打ち切り"]
    E -->|"はい"| F{"memo に親の深度があるか"}
    F -->|"ある"| D2["base = 親の深度 + 1 で打ち切り"]
    F -->|"ない"| G["親へ進む"]
    G --> B
    D0 --> W["chain を根の側から順に<br>base, base+1, ... と memo に書く"]
    D1 --> W
    D2 --> W
    W --> R
```

`chain` には、深度が決まらないままたどった index が、子から祖先の順に積まれる。打ち切ったときの `base` は、`chain` の末尾（一番祖先側）の深度である。末尾から先頭へ向かって 1 ずつ増やしながら `memo` に書く。

計算量は、エンティティ数 N に対して O(N)。各 index が `memo` に書かれるのは 1 回だけで、`chain` に積まれるのも 1 回だけだからである。

親が「集めた集合にいるか」は、index で引く 3 つの表（`parentOf`、`genOf`、`inSet`）で判定する。`World` に問い合わせず、集めた時点の情報だけで決めている。

### 3.2 深度順の配列とレベル単位の並列化

並べ替えのキーは（深度、`EntityID::index`）の 2 つで、どちらも明示的な整数である。ポインタやハッシュコンテナの走査順を使わないので、同じワールドからは必ず同じ並びになる（engine_spec.md §11.2 の規則 7）。並べ替えは `std::sort` で O(N log N)。

親は必ず子より浅いので、深度の浅い順に処理すれば、子を計算する時点で親のワールド行列は確定している。

```mermaid
flowchart LR
    subgraph L0["レベル 0（深度 0）"]
        A["A"]
        R2["R2"]
    end
    subgraph L1["レベル 1（深度 1）"]
        B["B"]
        F["F"]
    end
    subgraph L2["レベル 2（深度 2）"]
        C["C"]
    end
    A --> B
    R2 --> F
    B --> C
    L0 -->|"全件が終わってから次へ"| L1
    L1 -->|"全件が終わってから次へ"| L2
```

同じレベルの中のエンティティは、互いに親子ではない。各エンティティが書くのは自分の `WorldMatrixComponent` と、自分の index の `lastTrs_` と `state_` だけで、読むのは 1 つ浅いレベルで確定済みの親の値だけである。そのため、同じレベルの中は並列に処理できる。`ParallelRanges` は全レンジが終わってから戻るので、レベルとレベルの間が区切りになる。

どのワーカーがどの範囲を処理しても、各エンティティの計算は同じ入力から同じ式で行われる。直列で処理した結果とビット単位で一致する（`TransformSystem.h` のコメント）。

配列の作り直しは、階層が変わったとき（`HierarchyDirty`）だけ行う。階層が変わらない Tick では、並べ替えのコストはかからない。

### 3.3 計算の省略（M51c の比較スキップ）

動いていないエンティティのワールド行列は、前の Tick と同じになる。次の 3 つをすべて満たすとき、行列を計算せず、`WorldMatrixComponent` を前回の値のまま残す。

1. 親が「安定」している。親が null か、親のスロットの `state_` がちょうど `kSlotValid`（有効で、この Tick では再計算していない）。
2. 自分のスロットが有効（`kSlotValid` が立っている）。
3. 自分の `LocalTransform` の 40 バイトが、`lastTrs_` の記録と `memcmp` で一致する。

```cpp
const bool parentStable = h->parent.IsNull()
    || (h->parent.index < state_.size() && state_[h->parent.index] == kSlotValid);
if (parentStable && (st & kSlotValid) != 0
    && std::memcmp(&lastTrs_[e.index], lt, sizeof(TrsBits)) == 0) {
    st = kSlotValid; // スキップ (前回値温存)。changed を落として子にも据え置きを許す
    return;
}
std::memcpy(&lastTrs_[e.index], lt, sizeof(TrsBits));
ComputeWorldFrom(world, lt, wm, h);
st = kSlotValid | kSlotChanged;
```

スロットの状態は次のように移る。

```mermaid
stateDiagram-v2
    [*] --> Invalid : Rebuild が 0 にする
    Invalid --> Recomputed : 計算して記録する
    Recomputed --> Stable : 次の Tick で条件を満たし省略
    Recomputed --> Recomputed : 自分か親が変わり再計算
    Stable --> Stable : 省略を続ける
    Stable --> Recomputed : 自分か親が変わり再計算
    Recomputed --> Missing : コンポーネントが取れない
    Stable --> Missing : コンポーネントが取れない
    Missing --> Recomputed : 取れるようになり再計算
```

| 図の状態 | `state_` の値 |
|---|---|
| Invalid | 0 |
| Recomputed | `kSlotValid \| kSlotChanged`（3） |
| Stable | `kSlotValid`（1） |
| Missing | `kSlotChanged`（2） |

親の判定を `== kSlotValid` の完全一致にしているのが要点である。親がこの Tick で再計算された（3）、親の記録が無効（0）、親のコンポーネントが取れない（2）、親の index が表の範囲外、のどれであっても「変化あり」として扱い、子は再計算する。判定に迷う場合はすべて再計算の側に倒している。

変化は親から子へ伝わる。親が再計算されると親の `state_` は 3 になり、次のレベルの子は条件 1 を満たさず再計算される。その子の `state_` も 3 になるので、さらに下の孫も再計算される。

比較にビットの一致（`memcmp`）を使うのは、「入力のビットが同じなら出力のビットも同じ」と言えるからである。値としての等しさ（`==`）で比べると、`-0.0` と `0.0` のようにビットは違うが等しい値を見逃し、出力のビットが変わる場合を取りこぼす。

この仕組みは「結果を変えず、計算だけを省く」種類のものである。`World::SetSimCacheEnabled(false)` にすると `UpdateCached` を通らず、全件を `ComputeWorld` で計算する。省略ありと省略なしで結果がビット単位で一致することを、テストで確かめられる。

## 4. 前提と落とし穴

- **`WorldMatrixComponent` を書くのは `TransformSystem` だけ。** ほかのシステムが書くと、省略経路は「入力が変わっていない」と判断して、その書き換えを残したままにする。ほかはすべて読むだけにする。
- **階層の変更は必ず `HierarchyDirty` を通す。** `World::SetParent` などの正規の経路は印を立てる。印が立てば `Rebuild` が走り、`lastTrs_` と `state_` が全部無効になる。`HierarchyComponent` を直接書き換えると印が立たず、古い並びと古い記録のまま計算が続く。
- **スナップショットからの復元でも印が要る。** `World::SnapshotRead` は `hierarchyDirty_` を必ず `true` にする。立て忘れると、`LocalTransform` が前回と同じビットであるために計算が省かれ、復元前の行列が残る（[Core/Ecs の World.md](../../Core/Ecs/World.md) 4.3）。
- **`lastTrs_` と `state_` は `EntityID::index` で引く。** 世代は見ていない。スロットが別のエンティティに使い回されるのは構造変更のときで、そのときは `Rebuild` が全部を無効にするので問題にならない。
- **`Update` の中で入れ子の並列呼び出しをしない。** `ParallelRanges` は入れ子に対応していない（`JobSystem.h` のコメント）。
- **1 つの `TransformSystem` を複数のワールドで使い回さない。** `sorted_` や `lastTrs_` は 1 つのワールドの内容である。エディタのプレビューやミニシーンは、それぞれ専用のインスタンスを持っている（`EditorApp::actorTransform_`、`AssetPreviewCache::transforms_` など）。
- **深度の規則を変えない。** `HierarchyComponent::depth` は `World` のスナップショット（カラムの生バイト）に入る。`TransformSystem.cpp` のコメントは「`depth` はワールドハッシュの対象」と書いているが、`WorldHasher.cpp` の `HashEntity` は `kComponentNoSerialize` の型を飛ばしており、`Hierarchy` はその対象である。確認した範囲では、ハッシュに入るのは親の `EntityID` で、`depth` そのものは入らない。コメントと実装が食い違っている。

## 5. テスト

`TransformSystem` 専用のテストファイルはこのフォルダにない。計算の省略は、[`EcsSelfTest.cpp`](../../../../../src/Engine/Core/Ecs/EcsSelfTest.cpp) の `TestTransformSkipCache` が固定している。

| 検査 | 固定している性質 |
|---|---|
| 子 → 親の順で生成してから再構築 | 深度のメモ化が、未確定のチェーンを巻き戻す経路でも親チェーンの長さと一致する |
| 再構築の直後 | 全件を再計算する |
| 何も変えない Tick | 全件を省略する |
| 中間のノードを動かす | そのノードと子孫だけを再計算し、親や別の家系には波及しない |
| 同じ値を書き直す | ビットが変わらなければ省略する |
| 構造変更 | 記録を全部無効にして全件を再計算する |
| 省略ありと省略なしの比較 | 省略して残した行列が、毎 Tick 全件を再計算した結果とビット単位で一致する |

レベル単位の並列化が直列と一致することは、`src/Engine/Engine/Loop/SimParallelSelfTest.cpp` が `TransformSystem` を含む構成で検査している。

## 6. 関連

- [README.md](README.md) — シーン全体
- [Core/Ecs](../../Core/Ecs/README.md) — `LocalTransform`、`WorldMatrixComponent`、`HierarchyComponent`
- [Core/Jobs](../../Core/Jobs/README.md) — `ParallelRanges`
- [engine_spec.md](../../../../../engine_spec.md) §4.4
