# Engine/Scene — シーン、GameObject、階層、シリアライズ、プレハブ

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Scene/`](../../../../../src/Engine/Engine/Scene/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4（Object Model）、§8.3（Parameters / Scene Data）、§10.1（Compose assets）、[ADR-001](../../../../adr/ADR-001-hybrid-ecs.md)、[ADR-011](../../../../adr/ADR-011-compose-assets.md)、[ADR-012](../../../../adr/ADR-012-structural-overrides.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

ECS の `World` を「シーン」として使うための層。次を受け持つ。

- `World` の所有と、ECS の外に置くシーン単位の状態（`Scene`）
- Unity 風のハンドル `GameObject`
- ワールド行列の計算（`TransformSystem`）
- シーン文書（JSON）の保存、読み込み、差分適用（`SceneSerializer`）
- 構成アセット（`.actor.json` / `.prefab.json`）のインスタンス化と上書きの追跡（`Prefab`、`PrefabLibrary`）
- エンティティ名の規則、汎用タグ、描画グループ、ソート層、ランタイムセーブのファイル形式

次は受け持たない。

- エンティティとコンポーネントの保管、遅延コマンド、スナップショット → [Core/Ecs](../../Core/Ecs/README.md)
- ワールドハッシュの計算 → `src/Engine/Engine/Replay/`（[Replay](../Replay/README.md)）
- ファイル変更の検知と振り分け → `src/Engine/Engine/HotReload/`（[HotReload](../HotReload/README.md)）
- メッシュやテクスチャなどのアセット → [Asset](../Asset/README.md)

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`Scene.h`](../../../../../src/Engine/Engine/Scene/Scene.h) / [`.cpp`](../../../../../src/Engine/Engine/Scene/Scene.cpp) | `World` の所有者。fileId 索引、上書きリスト、未知コンポーネントの預かり表 |
| [`GameObject.h`](../../../../../src/Engine/Engine/Scene/GameObject.h) | `EntityID` と `World*` を包む軽量ハンドル |
| [`TransformSystem.h`](../../../../../src/Engine/Engine/Scene/TransformSystem.h) / [`.cpp`](../../../../../src/Engine/Engine/Scene/TransformSystem.cpp) | ワールド行列の更新。詳細は [TransformSystem.md](TransformSystem.md) |
| [`SceneSerializer.h`](../../../../../src/Engine/Engine/Scene/SceneSerializer.h) / [`.cpp`](../../../../../src/Engine/Engine/Scene/SceneSerializer.cpp) | シーン JSON の読み書き。詳細は [SceneSerializer.md](SceneSerializer.md) |
| [`Prefab.h`](../../../../../src/Engine/Engine/Scene/Prefab.h) / [`.cpp`](../../../../../src/Engine/Engine/Scene/Prefab.cpp) | 構成アセットと上書き。詳細は [Prefab.md](Prefab.md) |
| [`EntityNaming.h`](../../../../../src/Engine/Engine/Scene/EntityNaming.h) / [`.cpp`](../../../../../src/Engine/Engine/Scene/EntityNaming.cpp) | 名前の書き込み、兄弟内の一意化、リネームの確定処理 |
| [`Tags.h`](../../../../../src/Engine/Engine/Scene/Tags.h) / [`.cpp`](../../../../../src/Engine/Engine/Scene/Tags.cpp) | 汎用タグ（`TagComponent`）の判定と検索 |
| [`TagNames.h`](../../../../../src/Engine/Engine/Scene/TagNames.h) / [`.cpp`](../../../../../src/Engine/Engine/Scene/TagNames.cpp) | タグ名の表、レイトレーシングのタグ規則、オクルージョンカリング設定の読み書き |
| [`SortingLayers.h`](../../../../../src/Engine/Engine/Scene/SortingLayers.h) / [`.cpp`](../../../../../src/Engine/Engine/Scene/SortingLayers.cpp) | 2D スプライトのソート層の表 |
| [`RenderGroups.h`](../../../../../src/Engine/Engine/Scene/RenderGroups.h) / [`.cpp`](../../../../../src/Engine/Engine/Scene/RenderGroups.cpp) | 描画グループ（`RenderGroupComponent`）の判定 |
| [`SaveGame.h`](../../../../../src/Engine/Engine/Scene/SaveGame.h) / [`.cpp`](../../../../../src/Engine/Engine/Scene/SaveGame.cpp) | ランタイムセーブのファイル形式 |
| [`SceneSelfTest.h`](../../../../../src/Engine/Engine/Scene/SceneSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Scene/SceneSelfTest.cpp) | シリアライズとプレハブの回帰テスト |
| [`TagSelfTest.h`](../../../../../src/Engine/Engine/Scene/TagSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Scene/TagSelfTest.cpp) | 汎用タグと関連設定の回帰テスト |

## 3. 全体図

```mermaid
flowchart TD
    subgraph sceneBox["Scene"]
        W["World<br>エンティティとコンポーネント"]
        OV["overrides_<br>fileId ごとの上書きキー"]
        UK["unknownComps_<br>未登録型の生 JSON"]
        FC["fileIdCache_<br>fileId から EntityID"]
        SIM["Time / Persist / UI / Feel ほか<br>シーンが持つ sim 状態"]
    end
    GO["GameObject<br>EntityID と World*"] --> W
    TS["TransformSystem"] -->|"WorldMatrixComponent を書く"| W
    SS["SceneSerializer"] -->|"JSON と相互変換"| sceneBox
    PF["Prefab 名前空間"] -->|"ApplyPartial で展開"| SS
    PF -->|"上書きキーを記録"| OV
    PL["PrefabLibrary<br>ハッシュから PrefabAsset"] --> PF
    FILE[".scene.json / .actor.json"] <--> SS
    FILE <--> PL
```

シーン 1 つは `Scene` 1 個で表す。`Scene` は `World` を値で持ち、ECS に入れられない編集用の表を横に持つ。
`SceneSerializer` と `Prefab` は状態を持たない関数群で、引数の `Scene&` を読み書きする。

## 4. 主要な型

### 4.1 `Scene`（`Scene.h`）

| メンバー | 型 | 意味 |
|---|---|---|
| `world_` | `World` | アクティブなワールド |
| `name_` | `std::string` | シーン名。既定は `"Untitled"` |
| `nextFileId_` | `uint64_t` | 次に払い出す fileId。初期値 1 |
| `loadedVersion_` | `int` | 読み込んだ文書の `version`。`LoadFromJson` が上書きする |
| `overrides_` | `std::unordered_map<uint64_t, OverrideSet>` | fileId → 上書きキーの集合。[Prefab.md](Prefab.md) を参照 |
| `unknownComps_` | `std::unordered_map<uint64_t, UnknownCompSet>` | fileId → 未登録型の生 JSON（型名 → JSON 文字列） |
| `fileIdCache_` | `std::unordered_map<uint64_t, EntityID>` | fileId → `EntityID` の検証つきキャッシュ |
| `fileIdHistory_` | `std::unordered_map<uint64_t, EntityID>` | fileId が最後に指していた `EntityID`。Undo の再生成で参照を付け替えるのに使う |
| `time_` | `TimeControl` | ポーズとタイムスケール |
| `ui_` | `UIInteractionState` | UI の hovered / pressed / clicked / focused |
| `feel_` | `FeelState` | 再生中の手触り（ヒットストップなど） |
| `inputBuffer_` | `InputBufferState` | 先行入力の窓 |
| `disturbance_` | `DisturbanceState` | かき乱しフィールドの状態 |
| `persist_` | `PersistStore` | シーンをまたいで残す値 |
| `lanes_` | `SessionLanes` | セッションのレーン状態 |
| `sourcePath_` | `std::wstring` | 読み書きしたファイルの絶対パス。メモリ上で組んだシーンは空 |

定数 `Scene::kDocVersion` は 4。`SaveToJson` が `version` に書く値で、版ごとの意味は [SceneSerializer.md](SceneSerializer.md) にまとめた。

`OverrideSet` は `std::set<std::string>`、`UnknownCompSet` は `std::map<std::string, std::string>` である。どちらもソート済みのコンテナにして、ファイルへの出力順を固定している。

`Scene::Clear()` が消すものと残すものは、次のとおり。

| 消す | 残す |
|---|---|
| `world_`（`World::Clear`）、`overrides_`、`unknownComps_`、`fileIdCache_`、`fileIdHistory_` | `name_`、`nextFileId_`、`time_`、`persist_`、`ui_`、`feel_`、`inputBuffer_`、`disturbance_`、`lanes_` |

`persist_` と `lanes_` は、シーンの読み込みをまたいで続くことが役目なので消さない。`ui_`、`feel_`、`inputBuffer_`、`disturbance_` は、シーン遷移（`TickRunner`）と Play / Stop（`PlayModeController`）が明示的に消す（`Scene.h` のコメント）。

主な関数:

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `CreateGameObject(name)` | 名前 → `World::CreateEntity` → `GameObject`。シリアライザの読み込み経路が使う |
| `CreateGameObjectTracked(name)` | 名前 → 生成し、`FileIdComponent` に `NextFileId()` を入れる → `GameObject`。エディタからの生成用 |
| `Find(name)` | 名前 → `NameComponent` を持つアーキタイプを線形に探す → 最初に一致した `GameObject`。重複名は先勝ち |
| `FindByFileId(fileId)` | fileId → キャッシュを検証し、外れたら線形走査で補修 → `GameObject` |
| `LastEntityForFileId(fileId)` | fileId → `fileIdHistory_` を引く → `EntityID`、なければ `kNullEntity` |
| `EnsureFileId(e)` | エンティティ → fileId がなければ採番し、キャッシュと履歴に入れる → fileId（死んでいれば 0） |
| `SetOverrides` / `MarkOverride` / `UnmarkOverride` / `ClearOverrides` / `GetOverrides` / `HasOverrideRecord` | 上書きリストの操作。fileId が 0 のときは書き込まない |
| `SetUnknownComponents` / `GetUnknownComponents` / `RetainUnknownComponents` / `UnknownComponentCount` | 未知コンポーネントの預かり表の操作 |
| `OverridesTable()` / `ReplaceOverridesTable(t)` / `InvalidateFileIdCache()` | sim スナップショット専用の入口 |

#### `FindByFileId` の検証つきキャッシュ

```cpp
if (auto it = fileIdCache_.find(fileId); it != fileIdCache_.end()) {
    const EntityID e = it->second;
    if (world_.IsAlive(e)) {
        if (const auto* f = world_.GetComponent<FileIdComponent>(e);
            f && f->value == fileId) {
            fileIdHistory_[fileId] = e;
            return GameObject(&world_, e);
        }
    }
    fileIdCache_.erase(it); // stale — 線形走査へフォールバックして補修
}
```

キャッシュに当たっても、そのエンティティが生きていて、今も同じ fileId を持つことを毎回確かめる。確かめに失敗したエントリは消して、線形走査の結果で入れ直す。検証が当たるたびに走るので、fileId を書き換える側（シリアライザ、プレハブ、Undo の復元）からキャッシュへ通知する必要がない。`World::SimCacheEnabled()` が `false` のとき、または fileId が 0 のときは、キャッシュを使わず線形走査だけを行う。

### 4.2 `GameObject`（`GameObject.h`）

`World* world_` と `EntityID id_` の 2 つだけを持つ。コピーしてよい。

| 関数 | 処理 |
|---|---|
| `explicit operator bool()` | `world_` が非 null で `World::IsAlive(id_)` が真なら `true` |
| `AddComponent<T>()` / `GetComponent<T>()` / `RemoveComponent<T>()` | `World` の同名関数へ転送する。`world_` が null なら `nullptr` を返すか何もしない |
| `Destroy()` | `World::DestroyEntity` を呼ぶ。実際の破棄は Tick の終わり |
| `SetParent(parent)` | `World::SetParent` を呼ぶ。これも遅延される |
| `SetLocalPosition` / `SetLocalScale` | `LocalTransform` の `position` / `scale` を書く |
| `SetLocalRotationEuler(pitchDeg, yawDeg, rollDeg)` | 度をラジアンへ直し、`XMQuaternionRotationRollPitchYaw` でクォータニオンにして `rotation` へ書く |

`GetComponent` が返すポインタは、その Tick の中でだけ有効である。Tick をまたぐ参照は `GameObject`（つまり `EntityID`）で持つ。

### 4.3 エンティティ名（`EntityNaming.h`）

`kMaxEntityNameBytes` は 63（終端 NUL を除いたバイト数）。`NameComponent::value` は 64 バイトである。

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `SetEntityName(world, e, name)` | 名前 → `nameutil::TruncateUtf8` で 63 バイト以内に切り、64 バイト全体をゼロで埋めてから書く |
| `MakeUniqueSiblingName(world, parent, desired, exclude)` | 親と希望名 → 兄弟の名前を `std::vector` に集め、`nameutil::MakeUniqueNumbered` で衝突しない名前を作る → 名前 |
| `SanitizeEntityName(desired, fallback)` | 希望名 → `'/'` を取り除き、前後の ASCII 空白を削る → 空なら `fallback` |
| `FinishRename(world, e, edited, original)` | 編集後と編集前の名前 → 同じならゼロ埋めの書き直しだけ。違えば `SanitizeEntityName` → `MakeUniqueSiblingName` → `SetEntityName` |

ゼロで埋めるのは、ワールドハッシュが `NameComponent::value` の 64 バイトをそのまま読むためである。NUL より後ろに前の名前の残りがあると、同じ名前でもハッシュが変わる。

`'/'` を禁止するのは、部位パス `"a/b/c"` の区切りに使っているからである。

### 4.4 汎用タグ（`Tags.h`、`TagNames.h`）

`TagComponent::mask` は 64 ビットのビット集合で、ビット i がタグ i を表す。`kMaxTags` は 64。

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Tags::BitOf(tagIndex)` | タグ番号 → 範囲内なら `1ull << tagIndex`、範囲外は 0 |
| `Tags::OwnMask(world, e)` | 自分の `TagComponent::mask`。なければ 0 |
| `Tags::SetOwnMask(world, e, mask)` | `mask` が 0 なら `TagComponent` を外す。非 0 なら付けて書く |
| `Tags::EffectiveMask(world, e)` | 自分から親をたどり、全員の `OwnMask` を OR する |
| `Tags::PassesFilter(mask, filterMask)` | `filterMask` が 0 なら常に真。非 0 なら 1 ビットでも重なれば真 |
| `Tags::FindEntitiesWithTag(world, tagIndex, out)` | タグを自分で持つエンティティを集め、`EntityID::index` の昇順に並べる |

`TagNames` はタグ名の表で、プロセスに 1 つ（`TagNames::Get()`）。`assets\project_settings.json` の `"tags"` 配列を読む。`kCount` は 64、`kNameCapacity` は 32 バイト。

| メンバー | 型 | 意味 |
|---|---|---|
| `names_` | `char[kCount][kNameCapacity]` | 番号ごとの名前。空欄は未使用 |
| `loadedRoot_` | `std::wstring` | 最後に読んだ `assetsRoot`。同じ値なら `Load` は読み直さない |

同じファイルに、設定の読み書き関数がある。

| 関数 | 対象のキー |
|---|---|
| `LoadRtTagRules` / `SaveRtTagRules` | `"rayTracingTags"` の `sceneOn` / `sceneOff` / `receiverOn` / `receiverOff`（タグ番号の配列）。結果は `RtTagRules` の 4 つのビット集合 |
| `LoadOcclusionCullingSetting` / `SaveOcclusionCullingSetting` | `"rendering": {"occlusionCulling"}`。キーがなければ `true` |
| `ParseTagIndexList(text, out)` | `"0,3,5"` のようなカンマ区切りをビット集合へ。空要素、3 桁以上、64 以上は失敗 |

保存はどれも、ファイルを読んでから 1 キーだけ差し替えて書き戻す（`UpdateProjectSettingsFile`）。ほかのキーは壊さない。

### 4.5 描画グループとソート層

`RenderGroups`（`RenderGroups.h`）は `RenderGroupComponent` の判定で、描画専用である。`kGroupCount` は 8、グループ番号は 1〜8。

| 関数 | 処理 |
|---|---|
| `RenderGroups::BitOf(group)` | 1〜8 なら `1 << (group - 1)`、範囲外は 0 |
| `RenderGroups::OwnMask` | 自分のマスクの下位 8 ビット |
| `RenderGroups::EffectiveMask` | 自分と祖先の OR |
| `RenderGroups::AnyInWorld` | `RenderGroupComponent` を持つエンティティが 1 つでもあるか。なければ描画側は祖先をたどらずに済む |

`SortingLayers`（`SortingLayers.h`）は 2D スプライトのソート層の表で、プロセスに 1 つ。`project_settings.json` の `"sortingLayers"` を読む。

| メンバー | 型 | 意味 |
|---|---|---|
| `layers_` | `std::vector<SortingLayer>` | 配列の順が描画順（先頭が奥）。`SortingLayer` は `id`（`int32_t`）と `name`（`char[32]`） |
| `loadedRoot_` | `std::wstring` | 最後に読んだ `assetsRoot` |

- `kMaxLayers` は 32。上限が 32 なのは、2D ライトの対象を `uint32_t` のビット（ビット = id）で持つためである。
- `kDefaultId` は 0。id 0（`"Default"`）は `Remove` できない。`Load` は、表に id 0 がなければ先頭に補う。
- `Add` は 0〜31 のうち未使用の最小の id を割り当てる。id は改名や並べ替えでは変わらない。
- `OrderOf(id)` は描画順の添字を返す。表にない id は Default の添字を返す。

### 4.6 ランタイムセーブ（`SaveGame.h`）

`SaveGameData` は、`scenePath`（`std::wstring`）と `persist`（`PersistStore::Map`）の 2 つを持つ。

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `SaveGameFile::PathForSlot(saveDir, slot)` | `<saveDir>\slot<N>.json` を返す |
| `SaveGameFile::Write(path, scenePath, persist)` | `PersistStore` をキー昇順で JSON にし、`WriteFileReplacing` で書く |
| `SaveGameFile::Read(path, out)` | JSON を読み、検証に通ったときだけ `out` を書き換える |

ファイルの形:

```json
{
  "version": 1,
  "scene": "scenes\\stage1.scene.json",
  "persist": { "00000000DEADBEEF": "0A0B0C" }
}
```

`persist` のキーは 16 桁固定の 16 進数、値はバイト列の 16 進数である。キーを固定幅にしているので、JSON の辞書順がそのまま数値の昇順になり、出力が決定的になる。`Read` は、JSON の不正、`version` の不一致、16 進数の不正のどれかがあれば全体を失敗にし、一部だけ読み込むことはしない。

呼び出し元は `TickRunner.cpp` で、書き出しと読み込みの両方をそこから行う。

## 5. 主要な関数

大きい 3 つは別ページに分けた。

| ページ | 内容 |
|---|---|
| [TransformSystem.md](TransformSystem.md) | 深度順の更新、レベル単位の並列化、計算の省略（M51c） |
| [SceneSerializer.md](SceneSerializer.md) | シーン JSON の形式、保存、読み込み、差分適用、複製 |
| [Prefab.md](Prefab.md) | 構成アセット、インスタンス化、上書きリスト、ベース変更の伝播 |

## 6. 処理の流れ

エディタでシーンを開くときの流れ（`EditorApp.cpp`）:

```mermaid
sequenceDiagram
    participant E as EditorApp
    participant S as SceneSerializer
    participant SC as Scene
    participant P as Prefab
    participant T as TransformSystem
    E->>S: LoadFromFile(scene, path)
    S->>S: JSON を読み ValidateDocument で検査
    S->>SC: Clear()
    S->>SC: エンティティ生成、コンポーネント、親子付け
    S-->>E: true
    E->>P: RefreshNonOverridden(scene, prefabs)
    P->>SC: 上書きされていないフィールドをベースの値へ更新
    Note over T: 次の Tick と Frame で Update が WorldMatrixComponent を計算する
```

`Prefab::RefreshNonOverridden` を読み込みの直後に 1 回だけ呼ぶのは、`EditorApp.cpp` と `StartScene.cpp` である。Play / Stop で使う `LoadFromJson` の後では呼ばない（往復で値が動かないようにするため。`Prefab.h` のコメント）。

## 7. アルゴリズム解説

このページの範囲では、fileId の検証つきキャッシュ（4.1）だけがアルゴリズムに当たる。計算量は、当たれば O(1)、外れれば `FileIdComponent` を持つエンティティ数 n に対して O(n)。ほかのアルゴリズムは各ページを参照。

## 8. 前提と落とし穴

- **`MakeUniqueSiblingName` と `FinishRename` はエディタ操作からだけ呼ぶ。** シーンの読み込み、ランタイムの生成、Undo の復元で呼ぶと `NameComponent` が変わり、ワールドハッシュが変わる。兄弟名の一意は不変条件ではなく、エディタで生成や改名をした時点の保証である。
- **`MakeUniqueSiblingName` の `exclude` は必ず明示する。** 生成前に名前を決める経路は `kNullEntity`、生成後に改名する経路は対象自身を渡す。対象自身を渡し忘れると、自分と衝突して `" (1)"` が付く。
- **`FinishRename` は確定時に 1 回だけ呼ぶ。** 毎 Frame 呼ぶと、入力途中の文字列が兄弟と衝突して目的の名前を打てなくなる。
- **名前は必ず `SetEntityName` で書く。** ImGui の入力欄は NUL より後ろのバイトを消さないので、文字列が変わっていなくても確定時にここを通す。
- **タグは `Tags::SetOwnMask` で書く。** 保存は `mask` が非 0 のときだけ `"tagMask"` を書き、ワールドハッシュも非 0 のときだけ畳む。`mask` が 0 の `TagComponent` を残すと、タグを付けて外しただけでアーキタイプが食い違う。
- **`Tags::FindEntitiesWithTag` の結果の順序を変えない。** アーキタイプの中の行順は操作の履歴で変わるので、`EntityID::index` の昇順に固定している。
- **描画とスクリプトでタグの見方が違う。** 描画（レイトレーシングのフィルタ）は祖先も含む `EffectiveMask` を使う。スクリプトの `HasTag` は `OwnMask` を使う。継承を含めると、敵の子に付いた武器まで「敵」になるためである。
- **`TagNames`、`SortingLayers`、`RenderGroups` はシミュレーションの入力ではない。** sim が見るのはタグの番号だけである。`TagNames::Load` は `EngineLoop` が起動時に先に呼ぶので、Tick の途中で表が書き換わることはない。`SortingLayers` はメインスレッド専用。
- **`overrides_` と `unknownComps_` はワールドハッシュに入らない。** `overrides_` は sim スナップショットには入り、書き出しは fileId の昇順に整列する（`unordered_map` の走査順だとバイト列が実行ごとに変わるため）。`unknownComps_` はスナップショットにも入らない。
- **`fileIdCache_` は派生物である。** スナップショットから復元すると `EntityID` が総入れ替えになるので、`InvalidateFileIdCache()` で必ず捨てる。

## 9. テスト

[`SceneSelfTest.cpp`](../../../../../src/Engine/Engine/Scene/SceneSelfTest.cpp) の `RunSceneSerializerSelfTest()`（スイート名 `sceneserializer`）は、1 つの関数の中に節が並ぶ形になっている。

| 節 | 固定している性質 |
|---|---|
| 保存 → 読込 → 再保存 | fileId 単位で比較して、往復で内容が変わらない |
| `EntityRef` の fileId 往復 | 参照が fileId で保存され、読み込みで解決される |
| 兄弟順の保存と復元 | `childIndex` で兄弟順が戻る |
| `CloneSubtree` | 複製で新しい fileId が振られ、値は一致する |
| remap の一本化 | 集合の外への `EntityRef` の扱いが、複製と抽出で逆になる |
| 兄弟名の一意化、ゼロ埋めと正規化、`FinishRename` | 4.3 の規則 |
| 同名兄弟のロード冪等性 | 同名の兄弟がいるシーンを読んでも名前が変わらない |
| `ActiveComponent` | 有効と無効の往復、階層への伝播 |
| プレハブ、入れ子（2 階層と 3 階層）、境界の 3 つの穴 | [Prefab.md](Prefab.md) の ID ドメインと境界 |
| Unpack、`.actor.json` と `.prefab.json` の互換、複数ルート | 切り離しと、ラッパーで包む動作 |
| 上書きリストとロード時のベース更新 | 保存型の上書きと `RefreshNonOverridden` |
| 構造上書きとシーン文書 v3 | `"+C"` / `"-C"` キーと、`RevertComponent` |
| Undo 復元でプレハブタグが消える | `ApplyPartial` の `removeHiddenMissing` |
| ミニシーン編集モード | `MakeEditDocument` と `SaveEdited` が localId を保つ |
| fileId 索引 | キャッシュの補修と、線形走査との一致 |
| 未知コンポーネントのパススルー | 未登録型が保存で失われない |

[`TagSelfTest.cpp`](../../../../../src/Engine/Engine/Scene/TagSelfTest.cpp) の `RunTagSelfTest()`（スイート名 `tag`）:

| 節 | 固定している性質 |
|---|---|
| ビットとフィルタ | `BitOf` の範囲外と `PassesFilter` |
| 階層での継承と検索 | `EffectiveMask` と `FindEntitiesWithTag` の順序 |
| ハッシュ被覆とシリアライズ往復 | タグがハッシュに入り、`"tagMask"` で往復する |
| プレハブ | タグが名前と同じ枠で上書き追跡される |
| ABI の配線、名前表、設定、CLI 解析 | `TagNames`、`RtTagRules`、`ParseTagIndexList` |
| レイトレーシングの適用範囲、インスタンス run の分割、シェーダキャッシュの形式 | このフォルダの外の機能。同じスイートで検査している |

`TransformSystem` の計算省略は、[Core/Ecs](../../Core/Ecs/README.md) の `TestTransformSkipCache` が固定している。`SaveGameFile` は `src/Editor/SelfTest/GameFlowSelfTest.cpp` が検査する。

## 10. 関連

- [TransformSystem.md](TransformSystem.md)、[SceneSerializer.md](SceneSerializer.md)、[Prefab.md](Prefab.md)
- [Core/Ecs](../../Core/Ecs/README.md) — `World`、`EntityID`、基本 4 コンポーネント、`ForEachInSubtree`
- [Asset](../Asset/README.md) — `AssetID` が指す先
- [engine_spec.md](../../../../../engine_spec.md) §4、§8.3、§10.1
- [ADR-001 ハイブリッド ECS](../../../../adr/ADR-001-hybrid-ecs.md)、[ADR-011 構成定義アセット](../../../../adr/ADR-011-compose-assets.md)、[ADR-012 構造上書き](../../../../adr/ADR-012-structural-overrides.md)
