# SceneSerializer — シーン JSON の形式、保存、読み込み、差分適用

| 項目 | 内容 |
|---|---|
| 対象ソース | [`SceneSerializer.h`](../../../../../src/Engine/Engine/Scene/SceneSerializer.h) / [`SceneSerializer.cpp`](../../../../../src/Engine/Engine/Scene/SceneSerializer.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §8.3、§10、[ADR-012](../../../../adr/ADR-012-structural-overrides.md) |
| 確認したコミット | `2863e97` |

[README.md](README.md) の 5 節から分けたページ。`SceneSerializer` は状態を持たない関数群で、引数の `Scene&` を読み書きする。唯一のグローバル状態は C# 連携用の `g_managedHost` である。

## 1. 役割

- `Scene` と JSON 文書の相互変換（`SaveToJson` / `LoadFromJson`、ファイル版の `SaveToFile` / `LoadFromFile`）
- 外部で編集されたシーンファイルの差分適用（`ApplyDiff`）
- 1 エンティティ・サブツリー単位の書き出しと適用（`EntityToJson` / `SubtreeToJson` / `ApplyPartial`）。Undo/Redo、コピー＆ペースト、プレハブ展開の土台
- 複製（`CloneSubtree`）と、`EntityRef` の付け替え（`RemapEntityRefsInComponents`）

コンポーネントのフィールドの JSON 変換そのもの（`FieldToJson` / `FieldFromJson`）とリフレクション表（`ComponentRegistry`）は [Core/Ecs](../../Core/Ecs/README.md) の受け持ちで、ここでは呼ぶだけである。プレハブの意味論は [Prefab.md](Prefab.md) を参照。

## 2. 全体図

```mermaid
flowchart TD
    SC["Scene / World"]
    WE["WriteEntity<br>1 エンティティ → JSON"]
    VD["ValidateDocument<br>事前検査"]
    RC["ReadEntityComponents<br>components → 実体"]
    RO["ReadEntityOverrides<br>overrides → Scene"]
    TM["ApplyTagMask<br>tagMask → TagComponent"]
    S2J["SaveToJson"] --> WE
    E2J["EntityToJson / SubtreeToJson"] --> WE
    WE -->|"読む"| SC
    LFJ["LoadFromJson"] --> VD
    AD["ApplyDiff"] --> VD
    LFJ --> TM
    LFJ --> RC
    LFJ --> RO
    AD --> RC
    AP["ApplyPartial"] --> RC
    CS["CloneSubtree"] --> AP
    RC -->|"書く"| SC
```

書き出しの出口は `WriteEntity` の 1 つだけ、読み込みは `ReadEntityComponents` + `ReadEntityOverrides` + `ApplyTagMask` の組で、3 つの適用経路（`LoadFromJson` / `ApplyDiff` / `ApplyPartial`）すべてがこの組を呼ぶ。`overrides` キーの出口が 1 か所であることは、ソースのコメントに「★ここが overrides キーの唯一の出口 (M48e)」と書かれている。

## 3. シーン文書の形式

```json
{
  "engine": "MyEngine",
  "version": 4,
  "sceneName": "stage1",
  "nextFileId": 12,
  "entities": [
    {
      "fileId": 3, "name": "Enemy", "parent": 1, "childIndex": 0,
      "tagMask": 5,
      "components": { "LocalTransform": { "position": [0, 1, 0] } },
      "overrides": ["LocalTransform.position", "+RigidBody"]
    }
  ]
}
```

この例は形を示すためのもので、フィールド値の JSON 表現はフィールド型ごとに `FieldToJson`（[Core/Ecs](../../Core/Ecs/README.md)）が決める。

| キー | 型 | 意味 |
|---|---|---|
| `engine` | 文字列 | 常に `"MyEngine"`。読み込みでは見ない |
| `version` | 整数 | 文書の版。`Scene::kDocVersion`（4）を書く。キーがなければ 1 とみなす |
| `sceneName` | 文字列 | `Scene::Name()`。なければ `"Untitled"` |
| `nextFileId` | 非負整数 | 次に払い出す fileId。なければ 1 |
| `entities` | 配列 | エンティティ。必須 |
| `entities[].fileId` | 正の整数 | 永続 ID。0 と重複は不正 |
| `entities[].name` | 文字列 | `NameComponent`。components には入れない |
| `entities[].parent` | 非負整数 | 親の fileId。ルートはキーなし |
| `entities[].childIndex` | 整数 | 兄弟の中の位置（0 始まり） |
| `entities[].tagMask` | 非負整数 | 汎用タグ。非 0 のときだけ書く |
| `entities[].components` | オブジェクト | 型名 → フィールド名 → 値 |
| `entities[].overrides` | 文字列配列 | プレハブ上書きキー。記録があるときだけ書く（空配列も書く） |

値の表し方の要点:

- `EntityRef` 型のフィールドは参照先の fileId（0 = null）で書く。参照先が死んでいるか `FileIdComponent` を持たなければ 0 になる（`FidOf`）。
- コンポーネントは、アーキタイプの型リストの順（`ComponentTypeId` 昇順）に書く。`kComponentNoSerialize` の型と、`kFieldNoSerialize` のフィールドは書かない。
- C# スクリプトのコンポーネントは `g_managedHost->SerializeComponent` が返す JSON 文字列をそのまま埋め込む。
- 読み込めなかった型（未登録）の JSON は `Scene` が預かっていて、`WriteEntity` が同名の登録済み型がない場合に限って書き戻す（M70a）。

### 3.1 文書の版（`Scene::kDocVersion`）

`Scene.h` のコメントが正本である。

| 版 | 変更 |
|---|---|
| v1 | `EntityRef` を `[index, generation]` の配列で保存（M8 以前） |
| v2 | `EntityRef` を fileId で保存し、`childIndex` を追加（M8） |
| v3 | 「キー不在 = ベース追随」をコンポーネントの構造まで広げる（M50c、ADR-012） |
| v4 | UI の配置を `UIElement` から `RectTransform` へ分離（M75a） |

v1 の配列形式の `EntityRef` は、読み込みで null として読み捨てる。v3 かどうかは `Scene::LoadedVersion()` に残り、`Prefab::RefreshNonOverridden` が構造の追随を掛けるかどうかの判定に使う。v4 の移行（旧 `UIElement` の配置）は版番号ではなく、「`UIElement` に `anchor` キーがあり、`RectTransform` がない」ことで検出する。

## 4. 主要な関数

### 4.1 書き出し

| 関数 | 入力 → 処理 → 出力 | 状態への書き込み |
|---|---|---|
| `SaveToJson(scene)` | `World::ApplyStructuralChanges` → `CollectHierarchyOrdered` で DFS 順に集める → 全員に `EnsureFileId` → `RetainUnknownComponents` で生きている fileId の預かりだけ残す → `WriteEntity` を並べる → 文書 | fileId の採番、`nextFileId_`、預かり表の掃除 |
| `SaveToFile(scene, path)` | `SaveToJson` → `dump(2)` → `WriteFileReplacing` → 成功なら `SetSourcePath` | `sourcePath_` |
| `EntityToJson(scene, e)` | 構造変更を反映 → `EnsureFileId` → `WriteEntity(e, SiblingIndexOf(e))` → 1 要素 | fileId の採番 |
| `SubtreeToJson(scene, root)` | 構造変更を反映 → `CollectSubtreeOrdered` で DFS → 全員に `EnsureFileId` → 配列 | fileId の採番 |

`SaveToJson` は、fileId の採番を一覧が確定した後で行う。`FileIdComponent` の追加はアーキタイプの移動を伴うからである（`EntityID` は変わらない）。

`SaveToFile` は、`WriteFileReplacing`（一時ファイルへ書いてから置き換える）を使う。ソースの ★ コメントによれば、直接開くと既存の中身がその場で切り詰められ、書き込みが途中で失敗すると前の保存も失うためである。`false` を返すと、エディタは保存済みの基準を更新せず dirty のまま残す。

### 4.2 読み込み（`LoadFromJson`）

`bool LoadFromJson(Scene& scene, const json& root)` は既存の内容を捨てて置き換える。

1. `ValidateDocument` で検査する。不正なら `Scene` に触らずに `false`。
2. `scene.Clear()`、`SetName`、`SetNextFileId`、`SetLoadedVersion`。
3. ファイル順に全エンティティを `CreateGameObject` で作り、`FileIdComponent` にファイルの値を入れ、`byFileId`（fileId → `EntityID`）を作る。
4. もう一度ファイル順に、`ApplyTagMask` → `ReadEntityComponents`（`removeMissing = false`）→ `ReadEntityOverrides`。`EntityRef` は `byFileId` で解決する。
5. ファイル順に `World::SetParent` を呼び、`ApplyStructuralChanges`。
6. 旧 `UIElement` から作った `RectTransform` の `basis` を確定する（UI の祖先がなければ 1 から 0 へ戻す）。

生成順がファイル順（DFS の兄弟順）なので、親子を付けた後の兄弟順もファイル順に戻る。`LoadFromJson` 自体は `childIndex` を読まない。

```mermaid
flowchart TD
    A["LoadFromFile(path)"] --> B{"ファイルを開けて<br>JSON として読めるか"}
    B -->|"いいえ"| F["false を返す<br>シーンは無傷"]
    B -->|"はい"| C{"ValidateDocument"}
    C -->|"不正"| F
    C -->|"正常"| D["beforeApply()<br>例: ManagedHost::OnSceneReloaded"]
    D --> E["LoadFromJson"]
    E --> G["Clear と名前・nextFileId・版"]
    G --> H["1. 全エンティティ生成<br>byFileId を作る"]
    H --> I["2. tagMask・components・overrides"]
    I --> J["3. SetParent<br>ApplyStructuralChanges"]
    J --> K["4. RectTransform の basis 確定"]
    K --> L["SetSourcePath して true"]
```

`LoadFromFile` は `ValidateDocument` を `beforeApply` の前に 1 回通し、`LoadFromJson` の中でもう 1 回通る。`LoadFromJson` を `try` で囲み、検査をすり抜けた型不一致の例外も「開けなかった」として `false` にする。

### 4.3 `ValidateDocument`（内部）

`Clear` の後で `json` の型不一致の例外が出ると、不正なファイルを開こうとしただけで編集中のシーンが消える（★ コメント）。そこで、読み出し側が `value` / `get` で型を仮定しているキーだけを先に検査する。

| 検査 | 失敗の文言 |
|---|---|
| ルートがオブジェクト、`entities` が配列 | `the root is not an object` / `'entities' is not an array` |
| `sceneName` が文字列、`nextFileId` が非負整数、`version` が整数 | — |
| 各要素がオブジェクト、`fileId` が正の整数で重複なし | `.fileId must be a positive integer` / `is used twice` |
| `name` が文字列、`tagMask` / `parent` が非負整数、`childIndex` が整数 | — |
| `components` がオブジェクトで、各コンポーネントもオブジェクト | — |
| 旧 `UIElement` の `anchor` `x` `y` `w` `h` `space` が数値 | — |

fileId の重複を弾くのは、fileId → `EntityID` の表が後勝ちになり、親と参照が別の実体を指すためである。フィールドの値そのものは `FieldFromJson` が例外を自分で捕まえるので検査しない。★ コメントは「読み出しにキーを足したらここにも足すこと」と求めている。

### 4.4 `ReadEntityComponents`（内部）

```cpp
int ReadEntityComponents(Scene& scene, uint64_t fileId, EntityID e, const json& item,
                         const std::function<EntityID(uint64_t)>& toEntity, bool removeMissing,
                         bool removeHiddenMissing = false,
                         std::vector<EntityID>* outMigratedRects = nullptr)
```

- 型名を `ComponentRegistry::FindByName` で引く。引けなければ JSON 文字列を `unknown` に入れて警告を出す。
- 引ければ `AddComponentRaw`（既にあればそのポインタ）。C# 型なら `DeserializeComponent` に渡す。それ以外はフィールドごとに `FieldFromJson`。JSON にないフィールドは触らない（既定値か現在値のまま）。
- `EntityRef` は数値なら `toEntity(fileId)`、それ以外（v1 の配列）は null。
- 預かり表は `SetUnknownComponents` で必ず置き換える（マージしない）。
- `removeMissing` が真なら、JSON にないシリアライズ対象のコンポーネントを外す。外さないのは `kComponentNoSerialize`、`NameComponent`、`LocalTransform`、旧形式から今作った `RectTransform`、そして `removeHiddenMissing` が偽のときの `kComponentHidden`（プレハブタグ）である。
- 戻り値は預けた未知コンポーネントの数。

この除外集合は、`Prefab.cpp` の `IsStructureTracked` が「ミラー」として写している。片方だけ変えると構造上書きの判定がずれる（[Prefab.md](Prefab.md) の 7.3）。

### 4.5 `ApplyDiff`

`bool ApplyDiff(Scene& scene, const json& root)` は、実行中のシーンに外部エディタでの編集を反映する（engine_spec.md §8.3）。呼び出し元は `ReloadHub.cpp` だけである。

1. `ValidateDocument`。壊れていれば何もしない（途中で例外になると差分が半分だけ当たるため）。
2. `FileIdComponent` を持つ全エンティティから `existing`（fileId → `EntityID`）を作る。fileId 0 は入れない。
3. ファイルの配列順に、`existing` にない fileId を生成する。
4. 配列順に、`SetEntityName` → `ApplyTagMask` → `ReadEntityComponents`（`removeMissing = true`）→ `ReadEntityOverrides`。
5. ファイルから消えた fileId を**昇順に並べて**から `DestroyEntity`。
6. 配列順に、親が変わったものだけ `SetParent`、全員に `SetSiblingIndex(childIndex)`。`ApplyStructuralChanges`。
7. 文書の `nextFileId` が今より大きければ採用する。

fileId を持たないエンティティ（未保存の編集中のもの）は `existing` に入らないので、壊されない。

### 4.6 `ApplyPartial`

`bool ApplyPartial(Scene& scene, const json& entities, bool removeHiddenMissing = false)` は、`entities` 配列だけを適用する。`ApplyDiff` と違い、配列にないエンティティは消さない。`ValidateDocument` は通さない（`ApplyTagMask` などが型を自分で確かめる）。

1. 各要素について `Scene::FindByFileId` で探し、なければ生成する。生成した場合、`Scene::LastEntityForFileId` が返す以前の `EntityID` と違えば、`regenerated`（以前の `EntityID` → 新しい `EntityID`）に記録する。
2. 名前、タグ、コンポーネント（`removeMissing = true`）、上書きを適用。`EntityRef` は、配列の中を先に引き、なければシーン全体を `FindByFileId` で引く。
3. 親と `childIndex` を当てる。`parent` キーがなければルートにする。
4. `regenerated` が空でなければ、全アーキタイプの全 `EntityRef` フィールドを走査し、以前の `EntityID` を指すものを新しい `EntityID` に書き換える。

4 は Undo で消したエンティティを Redo で作り直したとき、シーンの他の場所からの参照を付け替えるための処理である。キーは `(index << 32) | generation` の 64 ビット値で作る。

`removeHiddenMissing = true` は Undo/Redo の復元だけが使う。偽のままだと「Create Prefab → Undo」でプレハブタグだけが残り、偽のインスタンスになる（`SceneSerializer.h` のコメント、M48c）。

呼び出し元: `UndoStack.cpp`、`SceneRestoreRunner.cpp`、`Prefab.cpp`（`InstantiateEntities`）、`CloneSubtree`。

### 4.7 `RemapEntityRefsInComponents` と `CloneSubtree`

```cpp
void RemapEntityRefsInComponents(json& components,
                                 const std::unordered_map<uint64_t, uint64_t>& remap,
                                 bool zeroExternal);
```

`components` の中の `EntityRef` フィールド（fileId の生値）を `remap` で付け替える。`remap` にない値は、`zeroExternal` が真なら 0 に、偽なら据え置く。ヘッダの ★ コメントのとおり、既定値はわざと与えていない。

| 呼び出し側 | `zeroExternal` | 理由 |
|---|---|---|
| `Prefab::ExtractLocal`、`ExtractLocalByLinks`、`InstantiateEntities` | `true` | アセットの外への参照は持ち込めない |
| `CloneSubtree` | `false` | 複製はシーン内の同じ相手を指し続けるべき |

未登録型（預かり分）はフィールド表がないので付け替えられない。複製先の参照は元の fileId を指したままになる（ソースに「制限」と明記）。

`CloneSubtree(scene, subtree)` は、集合内の全 fileId に `NextFileId()` で新番号を振り、`fileId`、集合内の `parent`、`EntityRef` を付け替えて `ApplyPartial` に渡す。集合外の親はそのまま残すので、複製は元と同じ親の兄弟になる。戻り値は、集合内に親を持たない要素の新 fileId（複製後の選択に使う）。呼び出し元は `EditorApp.cpp`。

## 5. 処理の流れ: 呼び出し元ごとの経路

| 経路 | 使う関数 | 呼び出し元 |
|---|---|---|
| エディタでシーンを開く | `LoadFromFile` → `Prefab::RefreshNonOverridden` | `EditorApp.cpp`、`StartScene.cpp` |
| ランタイムのシーン遷移 | `LoadFromFile`（`beforeApply` で `OnSceneReloaded`）→ RNG を再シード | `TickRunner.cpp` |
| 保存 | `SaveToFile` | `EditorApp.cpp`、`DemoContentFlow.cpp` |
| Play / Stop | `SaveToJson` で退避、`LoadFromJson` で復元 | `PlayModeController.cpp` |
| 外部編集の反映 | `ApplyDiff` | `ReloadHub.cpp` |
| Undo / Redo | `SubtreeToJson` → `ApplyPartial(..., true)` | `UndoStack.cpp` |
| 複製 | `SubtreeToJson` → `CloneSubtree` | `EditorApp.cpp` |

```mermaid
sequenceDiagram
    participant RH as ReloadHub
    participant SS as SceneSerializer
    participant W as World
    RH->>RH: scene.json を読む<br>パース失敗なら Skipped
    RH->>SS: ApplyDiff(scene, root)
    SS->>SS: ValidateDocument
    SS->>W: 新しい fileId を生成
    SS->>W: 名前・タグ・components を上書き
    SS->>W: 消えた fileId を昇順に DestroyEntity
    SS->>W: SetParent と SetSiblingIndex
    SS->>W: ApplyStructuralChanges
```

`TickRunner.cpp` は `LoadFromFile` の成功後に `scene.GetWorld().Rng().Seed(0x4D794531ull)` を呼び、RNG を `World` の既定値で再シードする。

`SetManagedHost` は `EngineLoop.cpp` と `HeadlessSim.cpp` が起動時に呼ぶ。null のままなら C# のフィールドは保存されず、コンポーネントの存在だけが残る。

## 6. アルゴリズム解説

### 6.1 DFS 順の書き出しと兄弟順の復元

`CollectHierarchyOrdered` は `World::FirstRoot()` から `nextSibling` をたどってルートを並べ、各ルートで `ForEachInSubtree`（[Core/Ecs](../../Core/Ecs/README.md)）を呼ぶ。深さ優先・兄弟順で、計算量はエンティティ数 n に対して O(n)。各要素に兄弟の中の位置 `childIndex` を付ける。

読み込みでは、ファイル順に生成し、ファイル順に `SetParent` するだけで兄弟順が戻る。`ApplyDiff` と `ApplyPartial` は既存のエンティティを並べ替える必要があるので、`SetSiblingIndex(childIndex)` を配列の前から順に当てる。配列の中では兄弟が `childIndex` の昇順に並んでいるので、前から差し込めば並びが揃う（ソースのコメント）。

`SiblingIndexOf` は兄弟リストを先頭から数えるので O(兄弟数) である。

### 6.2 fileId による参照の解決

実行時の `EntityID` は読み込みのたびに変わるので、ファイルには永続の fileId を書く。読み込み側は、まず全エンティティを作って fileId → `EntityID` の表を作り、その後でコンポーネントを読む 2 段構えにしている。こうすると、前方参照（後ろに出てくるエンティティへの `EntityRef`）も解決できる。

## 7. 前提と落とし穴

- **生成と破棄の順序を `unordered_map` の走査順に任せない。** `ApplyDiff` は生成を配列順、破棄を fileId 昇順で行う。走査順で生成すると、ルートの兄弟順と `EntityID` の払い出しが通常のロードと食い違う。破棄の順は空きスロットの再利用順になる（★ コメント）。
- **`overrides` と `tagMask` は「JSON が唯一の正解」。** キーがなければ記録もタグも消す。`ReadEntityComponents` を呼ぶ経路では、必ず `ReadEntityOverrides` と `ApplyTagMask` も呼ぶ。
- **`tagMask` は非 0 のときだけ書く。** `TagComponent` は `kComponentNoSerialize` なので components には出ない。0 のときに書かないことで、「`mask` が 0 のコンポーネント」と「コンポーネントなし」がファイル上で同じになる。旧形式の `components.Tag.mask` も読むが、書くのは新形式だけである。
- **読み込みは名前を一意化しない。** `LoadFromJson` は `CreateGameObject` で名前をそのまま入れる。`ApplyDiff` と `ApplyPartial` も `SetEntityName` だけを使う。一意化はエディタ操作の時点の保証である（[README.md](README.md) の 8 節）。
- **`LocalTransform` は `removeMissing` でも外さない。** 生成時に必ず付く基本コンポーネントだからである（`NameComponent` も同じ）。
- **未登録型の `EntityRef` は複製で付け替わらない。** 4.7 の制限。
- **`ApplyPartial` は `ValidateDocument` を通らない。** 呼び出し元が自分で作った JSON を渡す前提である。
- **スレッド。** すべてメインスレッドから `World` を直接書き換える。並列実行の仕組みはない。

## 8. テスト

[`SceneSelfTest.cpp`](../../../../../src/Engine/Engine/Scene/SceneSelfTest.cpp) の `RunSceneSerializerSelfTest()`（スイート名 `sceneserializer`）のうち、このページの範囲は次のとおり。全体の表は [README.md](README.md) の 9 節。

| 節 | 固定している性質 |
|---|---|
| 保存 → 読込 → 再保存 | fileId 単位で比較して、往復で内容が変わらない |
| `EntityRef` の fileId 往復 | 参照が fileId で保存され、読み込みで解決される |
| 兄弟順の保存と復元 | `childIndex` で兄弟順が戻る |
| `CloneSubtree` | 新しい fileId が振られ、値が一致する |
| remap の一本化 | `zeroExternal` の扱いが複製と抽出で逆になる |
| 同名兄弟のロード冪等性 | 読み込みで名前が変わらない |
| Undo 復元でプレハブタグが消える | `ApplyPartial` の `removeHiddenMissing` |
| 未知コンポーネントのパススルー | 未登録型が保存で失われない |

## 9. 関連

- [README.md](README.md)（`Scene` の表と全体）、[Prefab.md](Prefab.md)、[TransformSystem.md](TransformSystem.md)
- [Core/Ecs](../../Core/Ecs/README.md) — `ComponentRegistry`、`FieldToJson`、`ForEachInSubtree`、`ApplyStructuralChanges`
- [HotReload](../HotReload/README.md) — `ApplyDiff` を呼ぶ `ReloadHub`
- [engine_spec.md](../../../../../engine_spec.md) §8.3、§10
- [ADR-012 構造上書き](../../../../adr/ADR-012-structural-overrides.md)
