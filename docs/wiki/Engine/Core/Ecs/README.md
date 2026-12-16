# Core/Ecs — アーキタイプ ECS

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Core/Ecs/`](../../../../../src/Engine/Core/Ecs/) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4（Object Model）、§4.5（Deferred Structural Changes）、[ADR-001](../../../../adr/ADR-001-hybrid-ecs.md)、[ADR-005](../../../../adr/ADR-005-fixed-tick-per-tick-structural.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

エンティティとコンポーネントの保管庫。次を受け持つ。

- エンティティの生成と破棄、世代付きハンドル `EntityID` による生存判定
- コンポーネントをアーキタイプ（型の組み合わせ）ごとの配列に保管すること
- コンポーネントの追加・削除・親子付け替えを、イテレーション中は遅延させて Tick の終わりにまとめて適用すること
- コンポーネント型の登録と、フィールドのメタデータ（リフレクション）
- ワールド全体のスナップショットの書き出しと復元

次は受け持たない。

- Unity 風の `GameObject` API、シーンの保存と読み込み → `src/Engine/Engine/Scene/`
- ワールド行列の計算（`TransformSystem`）→ `src/Engine/Engine/Scene/`
- ワールド状態のハッシュ計算 → `src/Engine/Engine/Replay/`

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`EntityID.h`](../../../../../src/Engine/Core/Ecs/EntityID.h) | `EntityID`、`ComponentTypeId`、`AssetID` の定義 |
| [`Archetype.h`](../../../../../src/Engine/Core/Ecs/Archetype.h) / [`.cpp`](../../../../../src/Engine/Core/Ecs/Archetype.cpp) | 1 つの型の組み合わせ分の SoA ストレージ |
| [`ComponentRegistry.h`](../../../../../src/Engine/Core/Ecs/ComponentRegistry.h) / [`.cpp`](../../../../../src/Engine/Core/Ecs/ComponentRegistry.cpp) | コンポーネント型の一覧と登録 |
| [`Reflection.h`](../../../../../src/Engine/Core/Ecs/Reflection.h) | フィールドのメタデータ `FieldDesc` と登録マクロ |
| [`World.h`](../../../../../src/Engine/Core/Ecs/World.h) / [`.cpp`](../../../../../src/Engine/Core/Ecs/World.cpp) | ECS の本体。詳細は [World.md](World.md) |
| [`HierarchyWalk.h`](../../../../../src/Engine/Core/Ecs/HierarchyWalk.h) | サブツリーを前順で辿る `ForEachInSubtree` |
| [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h) / [`.cpp`](../../../../../src/Engine/Core/Ecs/Components.cpp) | 組み込みコンポーネントの定義と登録。一覧は [Components.md](Components.md) |
| [`EcsSelfTest.cpp`](../../../../../src/Engine/Core/Ecs/EcsSelfTest.cpp) | 回帰テスト |

## 3. 全体図

```mermaid
classDiagram
    class World {
        records_ : EntityRecord の配列
        freeIndices_ : 空きスロットの LIFO
        archetypes_ : Archetype の配列
        commands_ : 遅延コマンド
        queryCache_ : クエリ結果のキャッシュ
        CreateEntity()
        AddComponentRaw()
        ForEachArchetype()
        ApplyStructuralChanges()
    }
    class EntityRecord {
        generation : uint32_t
        archetype : Archetype*
        row : uint32_t
    }
    class Archetype {
        types_ : 型 ID の昇順リスト
        columns_ : 型ごとのバイト列
        entities_ : 行からエンティティ
        AddRow()
        RemoveRow()
        GetPtr()
    }
    class ComponentRegistry {
        descs_ : ComponentDesc の配列
        Register()
        UpdateDesc()
        FindByName()
    }
    class ComponentDesc {
        name
        nameHash
        size
        flags
        construct
        fields : FieldDesc の配列
    }
    class FieldDesc {
        name
        type : FieldType
        offset
        flags
    }
    World "1" *-- "多" EntityRecord
    World "1" *-- "多" Archetype
    EntityRecord --> Archetype : 所属先と行
    Archetype ..> ComponentRegistry : 要素サイズと既定値
    ComponentRegistry "1" *-- "多" ComponentDesc
    ComponentDesc "1" *-- "多" FieldDesc
```

エンティティ 1 個は、`World::records_` の 1 スロットと、所属する `Archetype` の 1 行で表される。
コンポーネントの実体は `Archetype::columns_` にあり、`World` は「どのアーキタイプの何行目か」だけを持つ。

## 4. 主要な型

### 4.1 `EntityID`（`EntityID.h`）

世代付きハンドル。エンティティを指す唯一の正しい方法。

| メンバー | 型 | 意味 |
|---|---|---|
| `index` | `uint32_t` | `World::records_` のスロット番号。無効値は `kInvalidIndex`（`0xFFFFFFFF`） |
| `generation` | `uint32_t` | スロットの世代。破棄のたびに 1 増える |

- `IsNull()` は `index == kInvalidIndex` を返す。`kNullEntity` は既定構築した `EntityID`。
- 比較は `index` と `generation` の両方が一致したときだけ等しい。
- スロットは再利用されるが世代が進むので、破棄済みエンティティを指す古いハンドルは `World::IsAlive` で無効と判定できる。

同じファイルに次の 2 つもある。

- `ComponentTypeId`（`uint32_t`）: `ComponentRegistry` への登録順で決まる型 ID。無効値は `kInvalidComponentType`。
- `AssetID`: 正規化した相対パスの FNV-1a 64 bit ハッシュ。`value == 0` が無効。アセットは生ポインタではなく必ずこの ID で参照する。

### 4.2 `Archetype`（`Archetype.h`）

コンポーネント型の組み合わせ 1 つ分のストレージ。構造は SoA（Structure of Arrays）で、型ごとに 1 本のバイト列を持つ。行がエンティティに対応する。

| メンバー | 型 | 意味 |
|---|---|---|
| `signatureHash_` | `uint64_t` | 型リストのハッシュ。`ComputeSignatureHash` で計算する |
| `types_` | `std::vector<ComponentTypeId>` | 持っている型。**昇順**（コンストラクタの不変条件） |
| `sizes_` | `std::vector<uint32_t>` | 型ごとの要素サイズ（バイト）。`types_` と同じ並び |
| `columns_` | `std::vector<std::vector<std::byte>>` | 型ごとのバイト列。`types_` と同じ並び |
| `entities_` | `std::vector<EntityID>` | 行番号 → エンティティ |

`row` 行目の、`typeIndex` 番目の型のコンポーネントは次の位置にある。

```cpp
columns_[typeIndex].data() + static_cast<size_t>(row) * sizes_[typeIndex]
```

主な関数:

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `FindTypeIndex(t)` | 型 ID → `types_` を `std::lower_bound` で二分探索 → 見つかれば添字、なければ `-1` |
| `AddRow(e)` | エンティティ → 末尾に 1 行足し、全カラムを `ConstructComponent` で既定値にする → 行番号 |
| `RemoveRow(row)` | 行番号 → swap-and-pop で 1 行消す → 消した位置へ移ってきたエンティティ（末尾を消した場合は `kNullEntity`） |
| `GetPtr(typeIndex, row)` | 型の添字と行 → 上の式でアドレスを計算 → コンポーネントへのポインタ |
| `ReplaceColumn(...)` | カラム 1 本を、要素サイズごと差し替える。`World::ReplaceComponentStorage` 専用 |
| `SnapshotLoad(...)` | カラム・サイズ・エンティティ列を丸ごと差し替える。`World::SnapshotRead` 専用 |

`RemoveRow` は行を詰めるだけで、`World::records_` の行番号は直さない。戻り値のエンティティについて `records_[moved.index].row` を書き換えるのは呼び出し側（`World`）の仕事。

### 4.3 `ComponentDesc` と `ComponentRegistry`（`ComponentRegistry.h`）

`ComponentDesc` はコンポーネント型 1 つ分の記述子。

| メンバー | 型 | 意味 |
|---|---|---|
| `name` | `const char*` | 型名。静的文字列か、レジストリが所有する文字列 |
| `nameHash` | `uint64_t` | `HashStr(name)`。同名判定のキー |
| `size` / `align` | `uint32_t` | バイトサイズとアラインメント |
| `flags` | `uint32_t` | `ComponentFlags` の組み合わせ |
| `construct` | `void (*)(void*)` | 既定値を書き込む関数（placement new） |
| `fields` | `std::vector<FieldDesc>` | フィールドのメタデータ |

`ComponentFlags`:

| フラグ | 意味 |
|---|---|
| `kComponentNoSerialize` | シーンに保存しない（`WorldMatrixComponent` などの派生値） |
| `kComponentScriptState` | `GameLogic.dll` のスクリプト状態。動的に登録される |
| `kComponentHidden` | Inspector の Add Component 一覧に出さない |
| `kComponentNoHash` | ワールドハッシュの対象外（C# スクリプト状態 = 非決定論レーン） |
| `kComponentUiAux` | ゲーム内 UI の補助コンポーネント。`uilayout::IsUiOnlyEntity` が「UI 専用オブジェクト」を判定するときに見る |

`ComponentRegistry` はプロセスに 1 つのシングルトン（`ComponentRegistry::Get()`）。`descs_` の添字がそのまま `ComponentTypeId` になる。

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Register(desc)` | 記述子 → 同じ `nameHash` が登録済みならその ID を返す。なければ末尾に追加 → 型 ID |
| `UpdateDesc(id, desc)` | 型 ID と新しい記述子 → `nameHash` の一致を確認して差し替える |
| `Desc(id)` | 型 ID → 記述子への参照 |
| `FindByName(name)` / `FindByNameHash(hash)` | 名前またはハッシュ → 線形に探す → 型 ID、なければ `kInvalidComponentType` |

`RegisterComponent<T>(name, fields, flags)` は組み込み型を登録するテンプレート。`T` が trivially copyable であることと、アラインメントが 16 以下であることを `static_assert` で確認し、登録結果を `T::sTypeId` に書く。`World::GetComponent<T>` は、この `T::sTypeId` を使って型を引く。

`ConstructComponent(desc, dst)` は既定値を書く共通の入口。`desc.construct` が null の型はゼロで埋める。新しい `GameLogic.dll` から消えたスクリプト型がこれに当たり、古い DLL の関数を呼ばないための処置である。

### 4.4 `FieldDesc` と `FieldType`（`Reflection.h`）

フィールド 1 個のメタデータ。この 1 つの形式を、次の 4 つの仕組みが共用する。

- Inspector のウィジェット自動生成
- シーン JSON の保存と読み込み
- `GameLogic.dll` リロード時の状態移行
- ワールド状態ハッシュ

`FieldType` は閉じた集合で、任意の型は扱わない。型を増やすときは、上の 4 つすべてに対応を入れる。

| `FieldType` | サイズ（バイト） | 備考 |
|---|---|---|
| `Float` / `Int32` / `UInt32` | 4 | |
| `UInt64` | 8 | |
| `Bool` | 1 | |
| `Float2` / `Float3` / `Float4` | 8 / 12 / 16 | |
| `Quat` | 16 | Inspector ではオイラー角で表示 |
| `Color` | 16 | Inspector では色編集 |
| `EntityRef` / `AssetRef` | 8 / 8 | `EntityID` / `AssetID` |
| `String64` / `String256` | 64 / 256 | 固定長の `char` 配列 |
| `Float4x4` | 64 | 派生値の表示用 |

サイズは `FieldTypeSize`（`ComponentRegistry.cpp`）が返す。

`FieldDesc` のメンバー:

| メンバー | 意味 |
|---|---|
| `name` | フィールド名。JSON のキーであり、DLL リロード時の移行キーでもある |
| `type` | `FieldType` |
| `offset` | 構造体の先頭からのバイト位置（`offsetof`） |
| `flags` | `FieldFlags` |
| `dragSpeed` / `minVal` / `maxVal` / `tooltip` | Inspector 用。`minVal == maxVal` のときは範囲なし |
| `displayName` | Inspector の日本語表示名。null なら `name` を表示する。**必ず末尾に置く** |

`FieldFlags`:

| フラグ | 意味 |
|---|---|
| `kFieldReadOnly` | Inspector で編集できない |
| `kFieldNoSerialize` | シーンに保存しない。ハッシュの対象からも外れる |
| `kFieldHidden` | Inspector に表示しない |
| `kFieldNoHash` | シーンには保存するが、ワールドハッシュには入れない（描画専用の設定値用） |

登録マクロ:

| マクロ | 用途 |
|---|---|
| `MYE_FIELD(T, member, ftype)` | 基本形 |
| `MYE_FIELD_FLAGS(T, member, ftype, fflags)` | フラグ付き |
| `MYE_FIELD_RANGE(T, member, ftype, lo, hi)` | 範囲付き（スライダとクランプ） |
| `MYE_FIELD_TIP(T, member, ftype, tip)` | ツールチップ付き |
| `MYE_JP(jp, ...)` | 上のどれかを包んで日本語表示名を付ける（`WithJp` を呼ぶ） |

### 4.5 基本 4 コンポーネント（`Components.h`）

`World::CreateEntity` が作るエンティティは、必ず次の 4 つを持つ。これらは `RemoveComponent` で外せない。

| 型 | メンバー | 意味 |
|---|---|---|
| `NameComponent` | `char value[64]` | 名前。UTF-8 の文字境界で切り詰める |
| `LocalTransform` | `position`（`XMFLOAT3`）、`rotation`（`XMFLOAT4`、クォータニオン x,y,z,w）、`scale`（`XMFLOAT3`） | 親からの相対姿勢 |
| `WorldMatrixComponent` | `value`（`XMFLOAT4X4`） | `TransformSystem` が毎 Tick 計算する派生値。保存しない |
| `HierarchyComponent` | `parent`、`firstChild`、`nextSibling`（いずれも `EntityID`）、`depth`、`pad` | 親子関係。書き換えは `World::SetParent` 経由に限る |

組み込みコンポーネント全体の決まり（`Components.h` 冒頭）:

- trivially copyable な POD にする。カラムは `memcpy` で移動するため。
- 全メンバーを宣言時に初期化する。
- `XMMATRIX` や `XMVECTOR` などアライン付きの型は入れない。`XMFLOAT*` を使う。
- パディングは `pad` のように明示して初期化する。ハッシュの対象になるので、未初期化のバイトを残さない。

そのほかの組み込みコンポーネントは [Components.md](Components.md) を参照。

## 5. 主要な関数

`World` の関数は [World.md](World.md) にまとめた。ここでは `World` 以外を扱う。

### `ForEachInSubtree`（`HierarchyWalk.h`）

```cpp
template <typename Visit>
WalkStep ForEachInSubtree(World& world, EntityID root, Visit&& visit, uint32_t rootSiblingIndex = 0);
```

- 入力: 起点 `root` と、`visit(EntityID e, uint32_t siblingIndex) -> WalkStep`。
- 処理: `root` を訪問し、子を兄弟順に再帰で辿る（前順）。
- 出力: どこかで `WalkStep::Stop` が返れば `Stop`、それ以外は `Continue`。

`visit` の戻り値で辿り方を変えられる。

| `WalkStep` | 意味 |
|---|---|
| `Continue` | 子も辿る |
| `SkipChildren` | 子は辿らず、次の兄弟へ進む（プレハブの入れ子インスタンスの境界など） |
| `Stop` | 走査全体を打ち切る |

次の兄弟は、子を訪問する**前に**控えておく。訪問中にその子を破棄したり付け替えたりしても、走査が飛ばないようにするためである。

```cpp
const auto* ch = world.GetComponent<HierarchyComponent>(child);
const EntityID next = ch ? ch->nextSibling : kNullEntity;   // 訪問の前に控える
if (ForEachInSubtree(world, child, visit, index++) == WalkStep::Stop) {
    return WalkStep::Stop;
}
child = next;
```

### `ComputeSignatureHash`（`Archetype.cpp`）

昇順の型リストのバイト列を `HashBytes`（FNV-1a）に通す。アーキタイプの検索キーと、クエリキャッシュのキーの両方に使う。
ハッシュは衝突しうるので、使う側は必ず型リストの完全一致まで確認する。

## 6. 処理の流れ

エンティティにコンポーネントを足すと、エンティティは別のアーキタイプへ引っ越す。

```mermaid
sequenceDiagram
    participant C as 呼び出し側
    participant W as World
    participant S as 移動元 Archetype
    participant D as 移動先 Archetype
    C->>W: AddComponentRaw(e, t)
    W->>W: IsIterating() を確認
    alt イテレーション中ではない
        W->>W: GetOrCreateArchetype(元の型 + t)
        W->>D: AddRow(e) で既定値の行を作る
        W->>D: 共通の型を memcpy でコピー
        W->>S: RemoveRow(元の行) で詰める
        W->>W: records_ の archetype と row を更新
        W-->>C: 実体へのポインタ
    else イテレーション中
        W->>W: scratch 領域に既定値を作り commands_ に積む
        W-->>C: scratch へのポインタ
        Note over W: Tick の終わりの ApplyStructuralChanges で実体へ memcpy
    end
```

1 Tick の中での位置づけ:

```mermaid
flowchart LR
    A["各システムの更新<br>ForEachArchetype で走査"] --> B["構造変更は<br>commands_ に溜まる"]
    B --> C["World::ApplyStructuralChanges<br>呼び出し順に適用"]
    C --> D["Tick 終了<br>スナップショットを撮れる点"]
```

`ApplyStructuralChanges` は、`EngineLoop.cpp` と `HeadlessSim.cpp` から Tick の区切りで呼ばれる。エディタの操作（Inspector でのコンポーネント追加など）も、操作の直後にこれを呼んで結果を反映する。

## 7. アルゴリズム解説

### 7.1 アーキタイプ方式

同じ型の組み合わせを持つエンティティを、1 つの `Archetype` にまとめて保管する。システムは「必要な型をすべて含むアーキタイプ」を列挙し、カラムを先頭から順に読む。同じ型のデータがメモリ上で連続するので、キャッシュに乗りやすい。

代わりに、コンポーネントの追加と削除は、エンティティを別のアーキタイプへ移す処理になる。共通する型のデータを `memcpy` でコピーするので、型が多いエンティティほど重い。

### 7.2 swap-and-pop による行の削除

行を消すとき、末尾の行を消す位置へコピーして、末尾を 1 つ縮める。行の順序は変わるが、配列に穴が開かず、削除は行数によらず一定時間で終わる。

```mermaid
flowchart LR
    subgraph before["削除前"]
        B0["行0: A"] --- B1["行1: B を消す"] --- B2["行2: C"] --- B3["行3: D"]
    end
    subgraph after["削除後"]
        A0["行0: A"] --- A1["行1: D"] --- A2["行2: C"]
    end
    before --> after
```

移動した `D` の行番号が変わるので、`World` は `RemoveRow` の戻り値を使って `records_[D.index].row` を書き換える。

### 7.3 世代付きハンドル

`records_` のスロットは使い回す。破棄のときに `generation` を 1 増やすので、古い `EntityID` は `generation` が合わなくなり、`IsAlive` が `false` を返す。ポインタを長く持つ代わりに `EntityID` を持てば、破棄後のアクセスを確実に検出できる。

空きスロットは `freeIndices_` に LIFO で積む。払い出す順序が実行のたびに同じになり、同じ操作列からは同じ `EntityID` が得られる。

### 7.4 型の探索

`Archetype::FindTypeIndex` は `types_` が昇順であることを使い、二分探索で型を探す。計算量は型数 n に対して O(log n)。スキーマコンポーネント（最大 64 型）が積まれると型数が増えるため、線形探索から切り替えた。線形探索と結果が一致することは `TestFindTypeIndexMatchesLinear` が固定している。

## 8. 前提と落とし穴

- **コンポーネントへのポインタは、その Tick の中でだけ有効。** アーキタイプの移動や行の削除で無効になる。Tick をまたぐ参照は `EntityID` で持つ。
- **コンポーネントは trivially copyable でなければならない。** 移動は `memcpy`、破棄はバイト列を縮めるだけで、デストラクタは呼ばれない。`std::string` や `std::vector` をメンバーにできない。
- **型 ID は登録順で決まる。** 決定性のため、組み込み型は static 初期化子ではなく `RegisterBuiltinComponents()` で固定の順に登録する。登録の順序を変えると型 ID が変わり、アーキタイプの `types_` の並びも変わる。
- **`FieldDesc::displayName` は末尾から動かさない。** `MYE_FIELD` と `MYE_FIELD_FLAGS` は先頭 4 メンバーを位置で初期化している。途中にメンバーを挿すと、すべての登録がずれる。
- **`HierarchyComponent` を直接書き換えない。** 子リストと深度の整合が壊れる。`World::SetParent` と `World::SetSiblingIndex` を使う。
- **アーキタイプの生成順に意味がある。** `ForEachArchetype` の列挙順がワールドハッシュの計算順になる。スナップショットは生成順のまま書き出す。
- **スクリプト型の記述子は DLL リロードで差し替わる。** `construct` が古い DLL を指したままにならないよう、リロード時は必ず `UpdateDesc` を通す。サイズが変わる場合は、先に `World::ReplaceComponentStorage` でカラムを移す。

## 9. テスト

[`EcsSelfTest.cpp`](../../../../../src/Engine/Core/Ecs/EcsSelfTest.cpp) の `RunEcsSelfTest()` が次を実行する。

| テスト | 固定している性質 |
|---|---|
| `TestLifetimeAndGenerations` | 生成と破棄、世代による古いハンドルの無効化 |
| `TestInvalidSnapshotDoesNotMutate` | 壊れたスナップショットを読んでもワールドが変わらない |
| `TestArchetypeMovePreservesData` | アーキタイプ移動で既存のデータが保たれる |
| `TestDeferredCommandsDuringIteration` | イテレーション中の構造変更が遅延され、呼び出し順に適用される |
| `TestHierarchyAndSubtreeDestroy` | 親子付けと、子孫を含む破棄 |
| `TestForEachInSubtree` | 前順の走査と `WalkStep` の挙動 |
| `TestDeterministicRng` | `Pcg32` が同じシードから同じ列を返す |
| `TestQueryCacheTransparency` | クエリキャッシュの有無で列挙結果が変わらない |
| `TestFindTypeIndexMatchesLinear` | 二分探索が線形探索と同じ結果を返す |
| `TestTransformSkipCache` | `TransformSystem` の計算省略が結果を変えない |

## 10. 関連

- [World.md](World.md) — `World` の関数、遅延コマンド、クエリキャッシュ、スナップショット
- [Components.md](Components.md) — 組み込みコンポーネントの一覧
- [../Util/README.md](../Util/README.md) — `HashBytes`、`Pcg32`、`ByteWriter` / `ByteReader`
- [engine_spec.md](../../../../../engine_spec.md) §4
- [ADR-001 ハイブリッド ECS](../../../../adr/ADR-001-hybrid-ecs.md)、[ADR-005 固定 Tick と構造変更](../../../../adr/ADR-005-fixed-tick-per-tick-structural.md)
