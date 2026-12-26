# Core/Ecs — `World`

| 項目 | 内容 |
|---|---|
| 対象ソース | [`World.h`](../../../../../src/Engine/Core/Ecs/World.h)、[`World.cpp`](../../../../../src/Engine/Core/Ecs/World.cpp) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4.5、§8.4、[ADR-005](../../../../adr/ADR-005-fixed-tick-per-tick-structural.md) |
| 確認したコミット | `2863e97` |

`World` は ECS の本体で、エンティティのレコード表、アーキタイプの配列、遅延コマンド、クエリキャッシュ、標準の乱数を持つ。
型の全体像は [README.md](README.md) を参照。

## 1. メンバー変数

| メンバー | 型 | 意味 | スナップショット |
|---|---|---|---|
| `records_` | `std::vector<EntityRecord>` | スロットごとの `generation`、所属 `archetype`、`row` | 含む |
| `freeIndices_` | `std::vector<uint32_t>` | 空きスロット。末尾から取り出す LIFO | 含む |
| `archetypes_` | `std::vector<std::unique_ptr<Archetype>>` | アーキタイプ。生成順に並ぶ | 含む |
| `queryCache_` | `std::unordered_map<uint64_t, std::vector<std::unique_ptr<QueryCacheEntry>>>` | クエリ結果のキャッシュ | 含まない（復元時に破棄） |
| `commands_` | `std::vector<Command>` | 遅延した構造変更 | 撮影時は空であること |
| `cmdPayloads_` | `std::vector<std::unique_ptr<std::byte[]>>` | 遅延 `AddComponent` の初期値 | 撮影時は空であること |
| `baseTypes_` | `std::vector<ComponentTypeId>` | 基本 4 コンポーネントの型 ID（昇順） | 含まない |
| `firstRoot_` | `EntityID` | 親を持たないエンティティの兄弟リストの先頭 | 含む |
| `iterationDepth_` | `int` | `ForEachArchetype` の入れ子の深さ。0 より大きければイテレーション中 | 含まない |
| `hierarchyDirty_` | `bool` | 階層が変わった印。`TransformSystem` が見て再構築する | 復元時に必ず `true` |
| `clearCount_` | `uint32_t` | `Clear()` の回数。描画側がシーンの入れ替わりを知るための表示専用の値 | 含まない |
| `aliveCount_` | `uint32_t` | 生きているエンティティの数 | 含む |
| `rng_` | `Pcg32` | ワールド標準の乱数 | 含む（`state` と `inc`） |
| `cameraFx_` | `std::unordered_map<uint32_t, CameraFxState>` | カメラごとのポストエフェクト状態。表示専用 | 含まない |
| `sSimCacheEnabled_` | `static bool` | クエリキャッシュを使うか。既定は `true` | 含まない |

`EntityRecord` の `archetype` が `nullptr` のスロットは未使用を表す。

`Command` は遅延コマンド 1 件を表す。

| メンバー | 意味 |
|---|---|
| `type` | `CmdType`: `AddComponent` / `RemoveComponent` / `Destroy` / `SetParent` / `SetSiblingIndex` |
| `entity` | 対象のエンティティ |
| `component` | 対象の型 ID（`AddComponent` と `RemoveComponent` で使う） |
| `parent` | `SetParent` の新しい親 |
| `payloadIndex` | `AddComponent` の初期値が入っている `cmdPayloads_` の添字 |
| `order` | `SetSiblingIndex` の位置 |

## 2. 構造変更の方針

どの操作がいつ適用されるかは、次の表のとおり。

| 操作 | イテレーション中ではない | イテレーション中 |
|---|---|---|
| `CreateEntity` | 即時 | 即時（基本アーキタイプは作成済みなので配列が伸びない） |
| `AddComponentRaw` | 即時 | 遅延。scratch 領域を返す |
| `RemoveComponentRaw` | 即時 | 遅延 |
| `DestroyEntity` | 常に遅延 | 常に遅延 |
| `SetParent` | 常に遅延 | 常に遅延 |
| `SetSiblingIndex` | 常に遅延 | 常に遅延 |

「イテレーション中」とは、`ForEachArchetype` のコールバックの中にいる状態（`iterationDepth_ > 0`）を指す。
遅延した操作は `ApplyStructuralChanges` が呼び出し順に適用する。

遅延させる理由は 2 つある。走査中にカラムが再配置されてポインタが無効になるのを防ぐことと、適用の順序を固定して、Debug と Release、記録と再生で同じ結果にすることである。

## 3. 関数

### 3.1 生成と破棄

#### `World::World()`

1. `RegisterBuiltinComponents()` を呼び、組み込み型を固定の順に登録する（何度呼んでも結果は同じ）。
2. `baseTypes_` に基本 4 型の ID を入れて昇順に並べる。
3. 基本アーキタイプを先に作る。イテレーション中の `CreateEntity` が `archetypes_` を伸ばさないようにするため。
4. `rng_` を固定値 `0x4D794531`（`'MyE1'`）でシードする。シーンの読み込みやリプレイの側で、後から再シードされる。

#### `EntityID CreateEntity(std::string_view name)`

- 入力: 名前。
- 処理:
  1. `freeIndices_` が空でなければ末尾から 1 つ取り出す。空なら `records_` を 1 つ伸ばす。
  2. そのスロットの現在の `generation` と組にして `EntityID` を作る。
  3. 基本アーキタイプに `AddRow` し、`records_` に所属と行を書く。
  4. 名前を `NameComponent::value` へ書く。63 バイトに収まらない場合は `nameutil::TruncateUtf8` で UTF-8 の文字境界に合わせて切る。
  5. `hierarchyDirty_` を立て、ルートの兄弟リストの末尾へつなぐ。
- 出力: 新しい `EntityID`。

名前をバイト単位で切ると多バイト文字が途中で切れ、シーンの保存時に JSON ライブラリが不正な UTF-8 として例外を投げる。文字境界で切るのはそのためである。

#### `void DestroyEntity(EntityID e)`

生きていれば `Destroy` コマンドを積むだけで、その場では何もしない。実際の破棄は `DestroyImmediate`（後述）が行い、子孫も一緒に破棄する。

#### `bool IsAlive(EntityID e) const`

次の 3 つをすべて満たせば生きている。

```cpp
return e.index < records_.size()
    && records_[e.index].generation == e.generation
    && records_[e.index].archetype != nullptr;
```

#### `EntityID EntityFromIndex(uint32_t index) const`

スロット番号から、現在有効な `EntityID` を O(1) で返す。空きスロットか範囲外なら `kNullEntity`。スロット番号だけを保持しているイベント列などが、安全なハンドルへ戻すための入口。

#### `void Clear()`

全エンティティを即時に破棄する。シーンの読み込みと、Play 終了時の復元で使う。

1. `clearCount_` を増やし、`cameraFx_`、`commands_`、`cmdPayloads_`、`archetypes_`、`queryCache_`、`freeIndices_` を空にする。
2. `records_` を**末尾から先頭へ**走査し、使用中のスロットは `generation` を進めて解放する。全スロットを `freeIndices_` に積む。
3. 基本アーキタイプを作り直す。

末尾から積むのは、LIFO で取り出したときにスロット 0 から昇順に払い出されるようにするためで、新しく作ったワールドと同じ順になる。`generation` は保持して進めるので、`Clear` の前のハンドルが新しいエンティティと一致することはない。

### 3.2 コンポーネント

#### `void* AddComponentRaw(EntityID e, ComponentTypeId t)`

- 入力: エンティティと型 ID。
- 出力: コンポーネント（既定値で構築済み）へのポインタ。死んだエンティティなら警告を出して `nullptr`。

イテレーション中かどうかで処理が分かれる。

```mermaid
flowchart TD
    S["AddComponentRaw(e, t)"] --> A{"e は生きているか"}
    A -->|"いいえ"| R0["警告を出して nullptr"]
    A -->|"はい"| B{"イテレーション中か"}
    B -->|"いいえ"| C{"既に持っているか"}
    C -->|"はい"| R1["既存のポインタを返す"]
    C -->|"いいえ"| R2["AddComponentImmediate<br>アーキタイプを移動して返す"]
    B -->|"はい"| D["commands_ を末尾から探し<br>同じ e と t の Add か Remove を見つける"]
    D --> E{"見つかったコマンド"}
    E -->|"Add"| R3["その Add の scratch を返す"]
    E -->|"Remove"| F["新しい Add を積む"]
    E -->|"なし"| G{"実体が既にあるか"}
    G -->|"はい"| R1
    G -->|"いいえ"| F
    F --> R4["scratch に既定値を作り<br>そのポインタを返す"]
```

イテレーション中は、実体だけでなく未適用のコマンドまで含めた「Tick の終わりの姿」で判断する。理由は次の 2 つの順序にある。

- 同じ Tick で `Remove` → `Add` と呼ばれた場合。実体だけを見ると「まだ付いている」と判断して `Add` を積まず、Tick の終わりに `Remove` だけが適用されて外れたままになる。
- 同じ Tick で `Add` → `Add` と呼ばれた場合。2 つ積むと、後の `Add` の既定値が、先に書いた値を上書きする。そこで最初の `Add` の scratch を返す。

scratch は `cmdPayloads_` の要素として 1 件ずつヒープに確保する。`cmdPayloads_` が伸びても、すでに返したポインタが動かないようにするためである。

#### `void RemoveComponentRaw(EntityID e, ComponentTypeId t)`

イテレーション中でなければ `RemoveComponentImmediate` を呼ぶ。イテレーション中なら `RemoveComponent` コマンドを積む。

#### `void* GetComponentRaw(EntityID e, ComponentTypeId t)`

`records_` から所属アーキタイプと行を引き、`FindTypeIndex` で型の添字を求めて `GetPtr` を返す。持っていなければ `nullptr`。
イテレーション中に `AddComponentRaw` で足したばかりのコンポーネントは、まだ実体がないのでここでは `nullptr` になる。

#### `bool IsBaseComponent(ComponentTypeId t) const`

基本 4 コンポーネントかどうかを返す。`RemoveComponentImmediate` は基本コンポーネントの削除を警告だけ出して拒否する。呼び出し側（ABI の `RemoveComponentByName` など）が「外せない」ことを戻り値で伝えられるように公開してある。

テンプレート版の `AddComponent<T>`、`GetComponent<T>`、`RemoveComponent<T>` は、`T::sTypeId` を渡して上の Raw 版を呼ぶだけである。

### 3.3 階層

親子関係は `HierarchyComponent` の `parent`、`firstChild`、`nextSibling` で作る単方向リストで表す。親を持たないエンティティも、`firstRoot_` を先頭とする同じ形の兄弟リストに入る。

```mermaid
flowchart TD
    Root["firstRoot_"] --> E1["エンティティ A<br>parent = null"]
    E1 -->|"nextSibling"| E2["エンティティ B<br>parent = null"]
    E1 -->|"firstChild"| C1["エンティティ A1<br>parent = A"]
    C1 -->|"nextSibling"| C2["エンティティ A2<br>parent = A"]
```

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `SetParent(child, parent)` | `SetParent` コマンドを積む。`parent` に `kNullEntity` を渡すとルートになる |
| `SetSiblingIndex(e, index)` | `SetSiblingIndex` コマンドを積む。兄弟の中での位置を変える |
| `GetParent(e)` | `HierarchyComponent::parent` を返す。なければ `kNullEntity` |
| `FirstRoot()` | ルートの兄弟リストの先頭。シーンの保存や Hierarchy ウィンドウの走査の起点 |
| `HierarchyDirty()` / `ClearHierarchyDirty()` | 階層が変わった印の読み取りと解除 |

内部関数:

| 関数 | 処理 |
|---|---|
| `ChildListHead(parent)` | 子リストの先頭を指すスロットへのポインタを返す。`parent` が null なら `&firstRoot_` |
| `AppendToChildList(parent, child)` | 子リストを末尾まで辿って `child` をつなぐ |
| `UnlinkFromParent(e)` | 今の親の子リストから `e` を外し、`parent` と `nextSibling` を null にする |
| `ApplySetParent(child, parent)` | 循環を確認してから付け替える。`parent` から祖先を辿り、途中に `child` がいれば警告を出して拒否する |
| `ApplySetSiblingIndex(e, index)` | 一度リストから外し、`index` 番目に挿し直す。`index` が末尾を超えたら末尾に入れる |
| `CollectSubtree(root, out)` | `root` と子孫を前順で `out` に集める |

`AppendToChildList` は末尾へ追加するので、兄弟の順序は「適用した順」で決まる。生成順と付け替え順が同じなら、兄弟順も同じになる。

兄弟順はワールドハッシュに入らない（シミュレーションに影響しない）。ただし、シーンの保存順と Hierarchy ウィンドウの表示順はこれで決まる。

### 3.4 イテレーション

#### `ForEachArchetype(required, fn)`

`required` の型をすべて含み、1 行以上あるアーキタイプを列挙して `fn(Archetype&)` を呼ぶ。呼んでいる間は `iterationDepth_` が増えているので、コールバックの中の構造変更は自動的に遅延される。

列挙には 2 つの経路がある。

| 経路 | 条件 | 処理 |
|---|---|---|
| キャッシュ経路 | `SimCacheEnabled()` が `true` | `QueryArchetypes` が返す添字の列を順に辿る |
| 線形経路 | `SimCacheEnabled()` が `false` | 全アーキタイプを順に調べ、`HasType` で照合する |

どちらの経路でも、列挙の順序はアーキタイプの生成順で同じになる。

#### `QueryArchetypes(required)`（内部）

- 入力: 必要な型のリスト。
- 出力: 一致するアーキタイプの添字の列へのポインタ。キャッシュが無効なら `nullptr`。

1. `ComputeSignatureHash(required)` をキーにして `queryCache_` のバケットを引く。
2. バケットの中で、`required` と完全に一致するエントリを探す。あればそれを返す。
3. なければ全アーキタイプを照合して新しいエントリを作り、バケットに足して返す。

照合は行数を見ない。空のアーキタイプも集合に入れておき、列挙するときに飛ばす。行数の増減はキャッシュへ通知されないので、集合は型の構成だけで決める必要がある。

#### `GetOrCreateArchetype(sortedTypes)`（内部）

1. `ComputeSignatureHash` でハッシュを計算し、既存のアーキタイプから同じハッシュのものを探す。型リストが完全に一致すればそれを返す。
2. なければ新しく作る。イテレーション中の生成は `MYE_CHECKF` で止める。
3. 新しいアーキタイプを、`queryCache_` の全エントリと照合し、一致するエントリの末尾に添字を足す。

### 3.5 構造変更の適用

#### `void ApplyStructuralChanges()`

溜まったコマンドを、積まれた順に適用する。イテレーション中に呼ぶと `MYE_CHECK` で止まる。

```cpp
std::vector<Command> cmds;
cmds.swap(commands_);
std::vector<std::unique_ptr<std::byte[]>> payloads;
payloads.swap(cmdPayloads_);
```

最初に `commands_` と `cmdPayloads_` をローカル変数へ入れ替える。適用の途中で新しいコマンドが積まれても、処理中の配列が壊れない。

| `CmdType` | 適用する処理 |
|---|---|
| `AddComponent` | 生きていれば `AddComponentImmediate` で実体を作り、scratch の内容を `memcpy` する |
| `RemoveComponent` | 生きていれば `RemoveComponentImmediate` |
| `Destroy` | `DestroyImmediate` |
| `SetParent` | `ApplySetParent` |
| `SetSiblingIndex` | `ApplySetSiblingIndex` |

#### `MoveEntity(e, dst)`（内部）

エンティティを別のアーキタイプへ移す。`AddComponentImmediate` と `RemoveComponentImmediate` の共通部分。

1. `dst->AddRow(e)` で、既定値の行を作る。
2. 移動元の型を順に見て、移動先にも同じ型があれば `memcpy` でコピーする。
3. `src->RemoveRow(srcRow)` で元の行を消す。詰めるために別のエンティティが移ってきた場合は、そのエンティティの `records_[...].row` を `srcRow` に直す。
4. `e` の `records_` を新しいアーキタイプと行に更新する。

#### `DestroyImmediate(e)`（内部）

1. `CollectSubtree` で `e` と子孫を集める。
2. `e` を親の子リストから外す。
3. 集めた各エンティティについて、`cameraFx_` の状態を消し、所属アーキタイプから行を消し、`archetype` を `nullptr` にして `generation` を進め、スロットを `freeIndices_` に積む。

### 3.6 スクリプト状態の移行

#### `void ReplaceComponentStorage(ComponentTypeId t, ComponentDesc newDesc)`

`GameLogic.dll` をリロードして、スクリプトのコンポーネントのレイアウトが変わったときに呼ぶ。型 `t` を持つ全アーキタイプについて、古いカラムを新しいレイアウトのカラムへ作り替える。

1. 古い記述子のフィールド表をコピーしておく（後の `UpdateDesc` で参照が無効になるため）。
2. 行ごとに、新しいレイアウトの領域を既定値で構築する。
3. 新しいフィールドそれぞれについて、**名前と型が両方一致する**古いフィールドを探し、あれば値をコピーする。
4. `Archetype::ReplaceColumn` でカラムを差し替える。
5. 最後に `ComponentRegistry::UpdateDesc` で記述子を差し替える。

名前が同じでも型が違うフィールドは引き継がず、既定値になる。新しく増えたフィールドも既定値になる。

### 3.7 スナップショット

#### `void SnapshotWrite(ByteWriter& w) const` / `bool SnapshotRead(ByteReader& r)`

ワールドのシミュレーション状態を、バイト列へ書き出し、そこから復元する。巻き戻しや分岐実行で使う。

書き出す内容と順序:

```mermaid
flowchart TD
    M["マジック 'WRL1'"] --> A["アーキタイプの数"]
    A --> B["アーキタイプごと（生成順）<br>型 ID の列 / 要素サイズの列 /<br>エンティティの列 / カラムの生バイト"]
    B --> C["レコード表<br>generation / アーキタイプの添字 / row"]
    C --> D["freeIndices_（並びそのまま）"]
    D --> E["firstRoot_ / aliveCount_"]
    E --> F["乱数の state と inc"]
```

レコード表の `archetype` はポインタなので、アーキタイプの添字に直して書く。復元先ではアドレスが変わるためである。未使用スロットは `0xFFFFFFFF` を書く。

`SnapshotRead` は、**すべて読み切って検証してから**メンバーを差し替える。途中で失敗しても、今のワールドは壊れない。検証する内容は次のとおり。

- マジックが一致する。
- 各アーキタイプの型 ID が登録済みで、要素サイズが現在のレジストリと一致し、型 ID が厳密に昇順である。
- カラムの長さが「行数 × 要素サイズ」に等しい。
- レコードが指すアーキタイプと行が範囲内で、同じ行を 2 つのレコードが指していない。
- 行に入っている `EntityID` が、レコードのスロット番号と `generation` に一致する。
- すべての行が、いずれかのレコードから指されている。
- 生きているレコードの数が `aliveCount_` と一致する。
- `freeIndices_` に重複がなく、未使用スロットだけを指している。

差し替えのときは、`commands_`、`cmdPayloads_`、`queryCache_` を空にし、`hierarchyDirty_` を `true` にする。

## 4. アルゴリズム解説

### 4.1 クエリキャッシュ

毎 Tick、多くのシステムが同じ型の組み合わせで `ForEachArchetype` を呼ぶ。そのたびに全アーキタイプを照合すると無駄なので、照合の結果を覚えておく。

この仕組みが成り立つのは、アーキタイプが `Clear()` まで追加されるだけで、消えたり並び替わったりしないからである。新しいアーキタイプが生まれた時点で、全エントリと照合して末尾に足せば、キャッシュは常に最新になる。添字は末尾に足されるので、生成順も保たれる。

キャッシュは「結果を変えず、計算だけを省く」種類のもので、`SetSimCacheEnabled(false)` で切ることができる。キャッシュありで記録したリプレイを、キャッシュなしで再生してビット単位で一致すれば、キャッシュが結果に影響していないと確かめられる。障害の切り分けにも使う。`EngineLoop` が `EngineConfig::useSimCache` の値で設定する。

キャッシュを切っている間も、`GetOrCreateArchetype` はエントリへの追記を続ける。実行中にフラグを切り替えても、集合が欠けないようにするためである。

エントリを `std::unique_ptr` で持つのは、入れ子の `ForEachArchetype` が別のクエリを追加してバケットの配列が再配置されても、外側が使っている添字の列が動かないようにするためである。

### 4.2 遅延コマンドバッファ

走査中の配列を書き換えると、ポインタやイテレーターが無効になる。そこで、構造変更は「何をするか」だけを `commands_` に記録し、走査が終わってからまとめて適用する。

適用の順序は積んだ順で固定されている。同じ入力からは、同じ順で同じコマンドが積まれるので、アーキタイプの生成順、行の並び、スロットの払い出し順がすべて再現される。

### 4.3 スナップショットと派生データ

スナップショットに入れるのは、そこから他のすべてを作り直せる「元になる状態」だけである。`queryCache_` や `TransformSystem` の内部テーブルのように、元の状態から計算できるものは入れず、復元のときに捨てて作り直させる。

`hierarchyDirty_` を必ず `true` にするのはこのためである。立て忘れると、`TransformSystem` が「`LocalTransform` が前回と同じビット列だから再計算しない」と判断し、復元前の `WorldMatrixComponent` が残る。

## 5. 前提と落とし穴

- **スナップショットを撮れるのは Tick の終わりだけ。** `commands_` と `cmdPayloads_` が空で、イテレーション中でないことを `MYE_CHECKF` で確認している。遅延コマンドを抱えたまま撮ると、まだ適用されていない構造変更が失われる。
- **アーキタイプは生成順のまま書き出す。** `ForEachArchetype` の列挙順がワールドハッシュの計算順なので、復元で順序が変わるとハッシュが変わる。
- **`AddComponentRaw` がイテレーション中に返すポインタは scratch を指す。** 書き込んだ値は Tick の終わりに実体へコピーされる。同じ Tick の中で `GetComponentRaw` を呼んでも、その値は見えない。
- **`freeIndices_` の順序を変えない。** LIFO であることが、同じ操作から同じ `EntityID` を得る前提になっている。スナップショットも並びをそのまま保存する。
- **イテレーション中に新しいアーキタイプを作れない。** `GetOrCreateArchetype` が `MYE_CHECKF` で止める。イテレーション中の構造変更はすべて遅延されるので、通常の使い方では起きない。
- **`cameraFx_` と `clearCount_` は表示専用。** シミュレーションの状態ではなく、ハッシュにもスナップショットにも入らない。シミュレーションの判断に使ってはならない。
- **`Rng()` の乱数列を消費する順序が結果を決める。** シードの管理は Scene と Replay の側が行う。

## 6. 関連

- [README.md](README.md) — ECS 全体の構成、`Archetype`、`ComponentRegistry`、リフレクション
- [Components.md](Components.md) — 組み込みコンポーネントの一覧
- [engine_spec.md](../../../../../engine_spec.md) §4.5（遅延構造変更）、§8.4（スクリプト状態の移行）
- [ADR-005 固定 Tick と構造変更](../../../../adr/ADR-005-fixed-tick-per-tick-structural.md)
