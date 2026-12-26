# Prefab — 構成アセット、インスタンス化、上書き、ベース変更の伝播

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Prefab.h`](../../../../../src/Engine/Engine/Scene/Prefab.h) / [`Prefab.cpp`](../../../../../src/Engine/Engine/Scene/Prefab.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4、§10.1、[ADR-011](../../../../adr/ADR-011-compose-assets.md)、[ADR-012](../../../../adr/ADR-012-structural-overrides.md)、[ADR-019](../../../../adr/ADR-019-guid-subasset-keys.md) |
| 確認したコミット | `2863e97` |

[README.md](README.md) の 5 節から分けたページ。`Prefab.h` のコメントは「設計と制限の正本は ADR-011 / ADR-012」としている。

## 1. 役割

- 構成アセット（`.actor.json` と `.prefab.json`）の登録と取得（`PrefabLibrary`）
- シーンのサブツリーからアセットを作る（`CreateAsset`、`ExtractLocal`）
- アセットをシーンへ展開する（`Instantiate`、`InstantiateEntities`）
- 上書き（オーバーライド）の記録、判定、取り消し（`RecordOverrides`、`IsFieldOverridden`、`RevertField`、`RevertComponent`、`RevertInstance`）
- インスタンスの値をベースへ書き戻し、他のインスタンスへ伝える（`ApplyInstance`、`PropagateBaseChange`）
- 読み込み直後のベース追随（`RefreshNonOverridden`）
- 切り離し（`UnpackInstance`）とミニシーン編集（`MakeEditDocument`、`SaveEdited`）

JSON の読み書きそのものは [SceneSerializer.md](SceneSerializer.md) の `SubtreeToJson` と `ApplyPartial` に任せる。ファイル変更の検知は [HotReload](../HotReload/README.md) の `ReloadHub` が受け持ち、ここの `PrefabLibrary::LoadFromFile` と `PropagateBaseChange` を呼ぶ。

`.prefab.json` は `.actor.json` の部分集合（単一ルート、部位なし、上書きなし）として読み込める。上書きの仕組み、ライブラリ、タグはすべて共通で、違いは宣言キー（`"actor": 1` か `"prefab": 1`）と拡張子だけである（`Prefab.h` のコメント）。

## 2. 全体図

```mermaid
flowchart LR
    FILE[".actor.json / .prefab.json"]
    LIB["PrefabLibrary<br>hash → PrefabAsset"]
    INST["インスタンス<br>PrefabInstance + PrefabLink"]
    OV["Scene::overrides_<br>fileId → 上書きキー"]
    FILE -->|"LoadFromFile"| LIB
    LIB -->|"Instantiate"| INST
    INST -->|"CreateAsset / ApplyInstance<br>WritePrefabFile"| FILE
    INST -->|"RecordOverrides"| OV
    OV -->|"RefreshNonOverridden<br>PropagateBaseChange"| INST
    RH["ReloadHub"] -->|"変更検知"| LIB
    RH -->|"PropagateBaseChange"| INST
```

## 3. アセットの形式

```json
{
  "engine": "MyEngine",
  "actor": 1,
  "name": "Enemy",
  "entities": [
    { "fileId": 1, "name": "Enemy", "childIndex": 0, "components": { } },
    { "fileId": 2, "name": "Weapon", "parent": 1, "childIndex": 0, "components": { } }
  ]
}
```

`entities` は `SubtreeToJson` と同じ形で、`fileId` はアセットの中だけで通じる**ローカル ID**（localId）である。`ExtractLocal` で作ると、DFS 順に 1..N が振られ、ルートが 1 になる。`fileId` が 0 のものは「ベースに対応物がない」予約値で、`FindLocal` は 0 を必ず見つからない扱いにする。

書き出しは `WritePrefabFile` が行い、宣言キーは読み込んだときのもの（`PrefabAsset::actorFormat`）を保つ。既存の `.prefab.json` を勝手に新形式へ移すと、ユーザーの差分が汚れるためである（`Prefab.h` のコメント）。

## 4. 主要な型

### 4.1 インスタンスを表す 2 つのタグ（`Components.h`）

| 型 | メンバー | 型 | 意味 |
|---|---|---|---|
| `PrefabInstanceComponent` | `prefabHash` | `uint64_t` | どのアセットのインスタンスか（`PrefabLibrary` のキー） |
| | `outerLocalId` | `uint64_t` | 入れ子のとき、外側ベースの中での自分の localId。0 = シーンに直接置いたもの |
| `PrefabLinkComponent` | `localId` | `uint64_t` | 自分が直接所属するインスタンスのベースでの localId |

`PrefabInstanceComponent` はインスタンスのルートだけが持つ。`PrefabLinkComponent` はルートを含む全メンバーが持つ。どちらも `kComponentHidden` で、Revert と伝播の対象外である（「プレハブタグ自体はデータではない」）。

### 4.2 `PrefabAsset`

| メンバー | 型 | 意味 |
|---|---|---|
| `hash` | `uint64_t` | `PrefabLibrary::HashForPath(path)` の値 |
| `name` | `std::string` | 表示名。ファイルの `"name"`、なければ拡張子なしのファイル名 |
| `path` | `std::wstring` | 絶対パス |
| `entities` | `nlohmann::json` | ローカル ID のエンティティ配列 |
| `actorFormat` | `bool` | 真なら `"actor": 1`、偽なら `"prefab": 1` で書き戻す |

### 4.3 `PrefabLibrary`

`std::unordered_map<uint64_t, PrefabAsset> assets_` だけを持つ。

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `IsComposePath(path)` | `kActorSuffix`（`L".actor.json"`）か `kPrefabSuffix`（`L".prefab.json"`）で終わるか。大文字小文字は無視。判定はここ 1 か所に集める（種類が増えるたびに各所へ書き足すと漏れるため） |
| `HashForPath(path)` | `assetkey::Resolve(NormalizePathKey(path))`。移動・改名済みのアセットは `.meta` の GUID がキーになり、未移動ならパスハッシュと同じ値（M30c、[Core/Asset](../../Core/Asset/README.md)） |
| `LoadFromFile(path)` | ファイルを読み、`"actor": 1` か `"prefab": 1` がなければ 0。`entities` が配列でなければ 0。`Register` してから `SetActorFormat` で宣言キーを正とする → hash |
| `Register(path, name, entities)` | 既存を置き換えて登録。`actorFormat` は拡張子から推定 → hash |
| `Get(hash)` / `Contains(hash)` | 取得 |
| `Enumerate()` | 名前順に並べた `PrefabEntry` の一覧（エディタ UI 用） |

### 4.4 上書きキー

上書きは `Scene` の `overrides_`（fileId → `std::set<std::string>`）に保存する（M48e の保存型モデル）。キーの形は 4 種類で、先頭の文字で区別できる。

| キー | 意味 |
|---|---|
| `"name"`（`kNameOverrideKey`） | 名前を変えた |
| `"tagMask"`（`kTagMaskOverrideKey`） | 汎用タグを変えた（M76k） |
| `"Component.field"` | フィールドの値を変えた |
| `"+Component"` / `"-Component"` | コンポーネントを追加した / 削除した（M50c） |

`CompOverride` 列挙（`None` / `Added` / `Removed`）は、`ComponentOverrideState` の戻り値である。

## 5. 主要な関数

### 5.1 作成と展開

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `ExtractLocal(scene, root)` | `SubtreeToJson` → DFS 順に 1..N を振る → 集合外の親は消してルートにする → `EntityRef` を `zeroExternal = true` で付け替え → `RebaseTags` → 配列 | `CreateAsset`、SelfTest |
| `CreateAsset(scene, lib, path, root)` | `ExtractLocal` → `WritePrefabFile`（宣言キーは拡張子に従う）→ `Register` → 元のサブツリーにタグを付けてインスタンスにする → hash（失敗時 0） | `HierarchyWindow.cpp` |
| `InstantiateEntities(scene, local, hash, parentFileId, forcedRootFileId, wrapperName)` | 下の 7.1 → 新しいルートの fileId | `Instantiate` |
| `Instantiate(scene, lib, hash, parentFileId, forcedRootFileId)` | `lib.Get(hash)` → `InstantiateEntities`（ラッパー名 = アセット名） | `AssetBrowserWindow.cpp`、`AssetOps.cpp`、`AssetPreviewCache.cpp`、`EngineApiTable.cpp`、`TickRunner.cpp` |

`ExtractLocal` の中の `RebaseTags` は、抽出した要素のプレハブタグを整える。自レベルの要素からは `PrefabInstance`、`PrefabLink`、`overrides` を剥がす（その値が新しいベースの定義になるので上書きは 0 件）。入れ子のルートは内側の識別を保ち、`outerLocalId` だけを新しい localId に付け替える。入れ子の配下には触らない。

`forcedRootFileId` は、`Instantiate` を呼ぶ側が `Scene::NextFileId()` で先に確保した ID をルートに使わせるための引数である（「v7 Instantiate の予約方式」、M37）。

### 5.2 上書きの判定と取り消し

| 関数 | 処理 |
|---|---|
| `IsFieldOverridden` | `EntityRef` は常に `false`。ベースにないコンポーネントかフィールドなら `true`。記録があれば記録のキーで判定し、なければライブ diff（`FieldJsonEquals`）に落ちる |
| `IsNameOverridden` / `IsTagMaskOverridden` | 同じく、記録優先でライブ diff は予備 |
| `RevertField` | ベース値を `FieldFromJson` で書き、記録からキーを消す。`EntityRef` は何もしない |
| `RevertTagMask` | `Tags::SetOwnMask` でベース値に戻し、キーを消す |
| `ComponentOverrideState` | 記録（なければライブ diff）に `"+C"` があれば `Added`、`"-C"` があれば `Removed` |
| `RemovedPrefabComponents` | `"-C"` のうち、実体が持っておらず、ベースにまだあるものだけを名前順で返す。Inspector の「Removed prefab components [Restore]」用 |
| `RevertComponent` | `"-C"` ならベース値で再生成（`EntityRef` は null のまま）、`"+C"` なら除去。構造が一致していれば `false` |
| `RevertInstance` | 直属メンバー全員について、名前、タグ、全フィールド、構造をベースに戻し、記録を空集合にする。入れ子の境界は越えない |

### 5.3 書き戻しと伝播

| 関数 | 処理 | 呼び出し元 |
|---|---|---|
| `ApplyInstance(scene, lib, rootFileId)` | 旧ベースをコピー → `ExtractLocalByLinks` で新ベースを作る → ルートの名前だけ旧ベースの名前に戻す → `WritePrefabFile` → `Register` と `SetActorFormat` → `PropagateBaseChange` | `InspectorWindow.cpp` |
| `PropagateBaseChange(scene, oldBase, newBase, hash)` | 7.3 | `ReloadHub.cpp`、`StageClassifier.cpp`、`ApplyInstance` |
| `RecordOverrides(scene, lib, e)` | fileId 0 なら何もしない。`PrefabLink` がなければ記録を消す。ベースが引けなければ記録を残す。引ければ `OverridesAgainstBase` で記録し直す | `RecordOverridesSubtree` |
| `RecordOverridesSubtree(scene, lib, root)` | サブツリー全体に `RecordOverrides` | `UndoStack.cpp`（`CaptureAfter`） |
| `RefreshNonOverridden(scene, lib)` | 7.4 | `EditorApp.cpp`、`StartScene.cpp` |
| `UnpackInstance(scene, rootFileId)` | 7.5 | `HierarchyWindow.cpp` |

`ApplyInstance` がルートの名前を書き戻さないのは、兄弟名の一意化で付いた `"Enemy (1)"` がベースを汚し、伝播で兄弟の一意性が壊れるためである（★ コメント、M48b）。ルート以外のメンバーの名前は書き戻す。

`RecordOverrides` がベースを引けないときに記録を消さないのは、アセットが戻ったときに上書きを失うと復旧できないためである。

### 5.4 ミニシーン編集（M48k）

アセットを専用の `Scene` に展開して編集し、書き戻す経路で、Unity の Prefab Mode に当たる。呼び出し元は `EditorApp.cpp`。

| 関数 | 処理 |
|---|---|
| `MakeEditDocument(asset)` | `version` を 2、`nextFileId` を `max(fileId) + 1` にしたシーン文書を作る |
| `SaveEdited(miniScene, lib, path, name, actorFormat)` | `SaveToJson` の `entities` をそのままアセットとして書く。空なら書かない。`Register` してライブラリを即更新 |

★ コメントにある 3 つの理由:

- localId（ミニシーンでの fileId）は開いても保存しても振り直さない。配置済みインスタンスの `PrefabLink.localId` がこの番号でベースを指しているので、振り直すと上書きと伝播が別のメンバーに掛かる。
- `nextFileId` を `max + 1` にするのは、既定の 1 のままだと編集中に足したエンティティが既存の localId と衝突するため。
- `version` を 2 にするのは、v3 の構造追随を旧アセットの入れ子メンバーに掛けると、開いて保存しただけでアセットが変わるため。

配置済みインスタンスへの伝播は、ファイル監視（`ReloadHub`）が拾う既存の経路に任せる。

## 6. 処理の流れ

### 6.1 ベースの変更がインスタンスへ届くまで

```mermaid
sequenceDiagram
    participant U as ユーザー
    participant I as InspectorWindow
    participant P as Prefab
    participant F as アセットファイル
    participant RH as ReloadHub
    U->>I: Apply
    I->>P: ApplyInstance(rootFileId)
    P->>P: ExtractLocalByLinks
    P->>F: WritePrefabFile
    P->>P: PropagateBaseChange
    Note over F,RH: 外部で編集した場合
    F-->>RH: 変更を検知
    RH->>RH: 旧ベースをコピーし<br>PrefabLibrary::LoadFromFile
    RH->>P: PropagateBaseChange(old, new, hash)
```

`ReloadHub` は、`LoadFromFile` が 0 を返したら（書き込み途中やパースエラー）`Retry` を返して後でやり直す。

### 6.2 シーンを開くとき

`SceneSerializer::LoadFromFile` の直後に `RefreshNonOverridden` を 1 回だけ呼ぶ（[README.md](README.md) の 6 節）。Play / Stop の `LoadFromJson` の後では呼ばない。往復で値が動かないようにするためである。

## 7. アルゴリズム解説

### 7.1 インスタンス化（`InstantiateEntities`）

1. 集合内に親を持たない要素をルートとして集める。0 個なら警告して 0 を返す（親が循環している）。
2. ルートが 2 個以上なら、ラッパーで包む（M48d）。単一ルートでないと `FindInstanceRoot`、選択、Undo が割れるためである。ラッパーの fileId はメンバーより先に確保し、`forcedRootFileId` があればラッパーが受け取る。
3. localId → 新しいシーン fileId の `remap` を作る（`NextFileId()` で採番）。
4. 各要素の `fileId`、`parent`、`EntityRef`（`zeroExternal = true`）を付け替える。親のない要素は、ラッパーか `parentFileId` の子にする。
5. `SceneSerializer::ApplyPartial` で実体を作り、`ApplyStructuralChanges`。
6. `ClassifyBase` で自レベルの要素を決め、localId の昇順にタグを付ける。ルートには `PrefabInstance{hash, outerLocalId = 0}` と `PrefabLink{localId}`、自レベルのメンバーには `PrefabLink`。ラッパーは `PrefabLink.localId = 0`。記録のないメンバーには空の上書き集合を入れる。

入れ子のインスタンスはアセットの中に展開済みの形で入っているので、再帰的にインスタンス化しない。内側のタグと上書きは `ApplyPartial` が JSON から復元する。

```cpp
// ★PrefabInstance のフィールドを先に書く (続く AddComponent がポインタを無効化する)
auto* inst = g.AddComponent<PrefabInstanceComponent>();
inst->prefabHash = prefabHash;
inst->outerLocalId = 0;
g.AddComponent<PrefabLinkComponent>()->localId = local;
```

### 7.2 入れ子の ID ドメインと境界

`Prefab.h` の「入れ子インスタンスの ID ドメイン (M48c)」節の規則:

1. `PrefabLink.localId` は、自分が直接所属するインスタンスのベースのドメインの値である。
2. 内側のルートは、`PrefabInstance{内側, outerLocalId}` と `PrefabLink{localId = 1}` を同時に持つ。外側での位置は `outerLocalId` にしか記録できない。
3. 所属の境界は `FindInstanceRoot`（自分から親をたどって最初に `PrefabInstanceComponent` を持つもの）だけが定義する。列挙、抽出、タグ付けはすべてこの境界に合わせる。

```mermaid
flowchart TD
    R["Outer ルート<br>PrefabInstance(outer, 0)<br>PrefabLink 1"]
    A["メンバー A<br>PrefabLink 2"]
    IR["Inner ルート<br>PrefabInstance(inner, outerLocalId 3)<br>PrefabLink 1"]
    IB["Inner のメンバー<br>PrefabLink 2（inner のドメイン）"]
    R --> A
    R --> IR
    IR --> IB
```

境界を実装する関数は、シーン側とベース JSON 側で 2 組ある。

| 対象 | 関数 | 分け方 |
|---|---|---|
| シーン | `CollectInstanceMembers`、`SplitLevels` | `ForEachInSubtree` で降り、ルート以外で `PrefabInstanceComponent` を持つノードに当たったら `SkipChildren` |
| ベース JSON | `ClassifyBase`、`FindOwnLevelLocal` | 親をたどり、祖先に `PrefabInstance` を持つ要素があれば内側の持ち物 |

★ コメントによれば、判定は `PrefabInstance` の位置だけで行い、`PrefabLink` の有無で代用しない。代用すると、内側の配下にユーザーが足したタグなしの子に外側の localId を付けてしまう。また `FindOwnLevelLocal` が内側の配下に当たったら `nullptr` を返すのは、番号の使い回しで無関係なエンティティのベース値を書き込まないためである。`ClassifyBase` と `FindOwnLevelLocal` の親たどりには、手書きファイルの循環に備えて要素数 + 1 回の上限がある。

### 7.3 上書きの記録（ライブ diff）と伝播

`OverridesAgainstBase(w, e, base)` は、実体とベースの要素を比べてキー集合を作る。

- 名前、`tagMask` を比べる。
- ベースの各コンポーネントについて、実体になければ `"-C"`（構造追跡の対象なら）、あれば各フィールドを `FieldJsonEquals` で比べて違えば `"C.f"`。`EntityRef`、`kFieldNoSerialize`、`kComponentHidden` は見ない。
- 実体のアーキタイプの型（`ComponentTypeId` 昇順）のうち、追跡対象でベースにないものは `"+C"`。

構造追跡の対象（`IsStructureTracked`）は、`SceneSerializer` の `ReadEntityComponents` が `removeMissing` で外さない集合の写しである。`NameComponent`、`LocalTransform`、`kComponentNoSerialize`、`kComponentHidden` は対象外。

記録を撮るのは「ベースが現行と一致している」3 か所に限る（`Prefab.h`）。編集直後（`UndoStack::CaptureAfter` → `RecordOverridesSubtree`）、ベース更新の直後（`PropagateBaseChange` の最後）、読み込み直後のレガシー移行（`RefreshNonOverridden`）である。ADR-012 は、構造キーを増分で管理せずライブ diff から導出する理由を「全置換とマージの 2 方式が同居すると取りこぼしが静かなデータ損失になる」としている。

`PropagateBaseChange` は、`prefabHash` が一致する全インスタンスの直属メンバーについて、旧ベースと新ベースの同じ localId の要素を比べる。

```mermaid
flowchart TD
    S["メンバー m と<br>新ベースの要素 nb"] --> N{"nb がある"}
    N -->|"いいえ"| X["触らない"]
    N -->|"はい"| C["コンポーネント C ごと"]
    C --> H{"実体に C がある"}
    H -->|"いいえ"| RM{"記録に -C"}
    RM -->|"はい"| SK["復活させない"]
    RM -->|"いいえ"| AD["追加して新ベース値で埋める"]
    H -->|"はい"| PL{"記録に +C"}
    PL -->|"はい"| SK2["値の伝播を丸ごと飛ばす"]
    PL -->|"いいえ"| FD{"フィールドの現在値が<br>旧ベース値と一致<br>または旧ベースにない"}
    FD -->|"はい"| W["新ベース値を書く"]
    FD -->|"いいえ"| K["上書きとみなして残す"]
    W --> RE["最後に記録を<br>OverridesAgainstBase で撮り直す"]
    K --> RE
```

伝播は記録ではなく「現在値が旧ベース値と一致するか」で上書きを判定する。名前とタグも同じ規則である。`"+C"` でスキップするのは、インスタンスで追加したコンポーネントと同名のものをベースが後から獲得したとき、インスタンスの値をベースの既定値で潰さないためである（ADR-012）。記録を読むときはコピーを取る。ループ内の `SetOverrides` が `overrides_` を書き換え、参照が失効するためである（★ コメント）。

計算量は、インスタンス数 × メンバー数 × ベース要素の線形探索（`FindLocal` は配列を先頭から探す）で、メンバー数を m とすると 1 インスタンスあたり O(m²) である。

### 7.4 読み込み直後のベース追随（`RefreshNonOverridden`）

閉じている間にアセットが更新されても、上書きしていないフィールドは最新のベースに追随させる。

1. 全インスタンスのルートを集め、**fileId 昇順**に並べる。`ForEachArchetype` の走査順はアーキタイプの生成履歴に依存するので、そのままだと決定論を落とす（★ コメント）。
2. 各ルートで直属メンバーを集め、**localId 昇順**に並べる。
3. メンバーごとに、記録がなければレガシー（M48d 以前のシーン）として、ライブ diff から記録だけを作る。値には一切触らない。
4. 記録があれば、`LoadedVersion()` が 3 未満のとき、ライブ diff の構造キーだけを記録へマージする（実体は変えない）。
5. 記録にない名前とタグをベース値にする。名前は `SetEntityName` で書き、`MakeUniqueSiblingName` は通さない（ワールドハッシュが変わるため）。
6. ベースの各コンポーネントについて、実体になく、v3 以上で、`"-C"` がなければ追加する。`"+C"` があればフィールドの更新を飛ばす。記録にないフィールドをベース値で書く。

結果は入力（シーン JSON とアセット JSON）だけで決まる純関数で、決定的である（`Prefab.h`）。v2 の文書では、ユーザーの削除と閉じている間のベースの成長が区別できず、どちらも `"-C"` になる（ソースのコメント、ADR-012 の「明記済みの妥協」）。

### 7.5 Apply 用の抽出（`ExtractLocalByLinks`）と Unpack

`ExtractLocal` は 1..N を振り直すが、Apply では既存の localId を保つ必要がある。`ExtractLocalByLinks` は外側での ID を次のように決める。

| 要素 | ID |
|---|---|
| 自レベル | `PrefabLink.localId`。`PrefabLink` がない（ユーザーが足した子）なら、サブツリーごと新ベースに入れない |
| 自レベルのラッパー（localId 0） | 新ベースに出さないが、子は残す |
| 入れ子のルート | `PrefabInstance.outerLocalId`。0（後から差し込んだ入れ子）なら入れない |
| 入れ子の配下 | DFS 順に、最小の空き番号 |

既に他の要素が名乗った番号は名乗らせない（他のインスタンスのメンバーをドラッグ＆ドロップした場合などで重複しうる）。さらに、旧ベースの自レベルと入れ子ルートの番号は、空いていても再利用しない。削除されたメンバーの番号を配ると、別のインスタンスがまだその番号を名乗っていて、直後の `PropagateBaseChange` が別のエンティティのベース値を書き込むためである（★ コメント）。

`UnpackInstance` は、祖先にインスタンスのルートがあれば `false` を返す（外側の Apply でこの枝が新ベースから落ちるため。外側から順に Unpack すれば解ける）。そうでなければ、入れ子のルートの `outerLocalId` を 0（シーンに直接置いた扱い）にし、直属メンバーの記録と `PrefabLink`、ルートの `PrefabInstance` を外す。内側のインスタンスは無傷で残る。呼び出し後は `World::ApplyStructuralChanges` を回す必要がある。

## 8. 前提と落とし穴

- **決定性。** タグ付けは localId 昇順、`RefreshNonOverridden` は fileId 昇順 → localId 昇順で処理する。`unordered_map` や `ForEachArchetype` の順に任せない。
- **`EntityRef` は上書き判定と Revert の対象外。** remap の判定が不確実なためである。`RevertComponent` と `RevertInstance` で再生成したコンポーネントの `EntityRef` は null のまま残る。
- **localId を振り直さない。** ミニシーン編集、Apply のどちらも既存の番号を保つ。振り直すと配置済みインスタンスの上書きと伝播が別のメンバーに掛かる。
- **ポインタの失効。** `AddComponent` / `RemoveComponentRaw` はアーキタイプを移すので、直前に取ったコンポーネントのポインタは無効になる。`InstantiateEntities` は `PrefabInstance` のフィールドを先に書き、`UnpackInstance` は内側ルートを先に処理する。
- **`WritePrefabFile` は `WriteFileReplacing` を使わない。** `std::ofstream` で直接開いて書く。シーン保存（`SceneSerializer::SaveToFile`）が避けている「途中で失敗すると前の内容も失う」問題は、構成アセットの書き出しには残っている。
- **アセットが欠けていても値と記録を壊さない。** `RefreshNonOverridden` はアセットのないインスタンスを飛ばし、`RecordOverrides` は記録を残す。
- **ラッパーは diff、Revert、伝播から外れる。** `PrefabLink.localId = 0` で、`FindLocal(0)` は必ず `nullptr` を返す。

## 9. テスト

[`SceneSelfTest.cpp`](../../../../../src/Engine/Engine/Scene/SceneSelfTest.cpp) の `RunSceneSerializerSelfTest()`（スイート名 `sceneserializer`）のうち、このページの範囲:

| 節 | 固定している性質 |
|---|---|
| プレハブ、入れ子（2 階層と 3 階層）、境界の 3 つの穴 | 7.2 の ID ドメインと境界 |
| Unpack、`.actor.json` と `.prefab.json` の互換、複数ルート | 切り離しとラッパー |
| 上書きリストとロード時のベース更新 | 保存型の記録と `RefreshNonOverridden` |
| 構造上書きとシーン文書 v3 | `"+C"` / `"-C"` と `RevertComponent` |
| ミニシーン編集モード | `MakeEditDocument` と `SaveEdited` が localId を保つ |

タグが名前と同じ枠で上書き追跡されることは、[`TagSelfTest.cpp`](../../../../../src/Engine/Engine/Scene/TagSelfTest.cpp) のプレハブの節が検査する。

## 10. 関連

- [README.md](README.md)、[SceneSerializer.md](SceneSerializer.md)
- [Core/Ecs](../../Core/Ecs/README.md) — `ForEachInSubtree`、`FieldJsonEquals`、`ComponentRegistry`
- [Core/Asset](../../Core/Asset/README.md) — `assetkey::Resolve` と GUID キー
- [HotReload](../HotReload/README.md) — `ReloadHub` からの伝播
- [ADR-011 構成定義アセット](../../../../adr/ADR-011-compose-assets.md)、[ADR-012 構造上書き](../../../../adr/ADR-012-structural-overrides.md)、[ADR-019](../../../../adr/ADR-019-guid-subasset-keys.md)
- [engine_spec.md](../../../../../engine_spec.md) §4、§10.1
