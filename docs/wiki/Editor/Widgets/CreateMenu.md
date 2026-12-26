# CreateMenu — 生成メニュー

| 項目 | 内容 |
|---|---|
| 対象ソース | [`CreateMenu.h`](../../../../src/Editor/Widgets/CreateMenu.h) / [`.cpp`](../../../../src/Editor/Widgets/CreateMenu.cpp) |
| 層 | Editor |
| 確認したコミット | `2863e97` |

## 1. 役割

Hierarchy の右クリック、SceneView の右クリック、`EditorApp` のメニューが、同じ `DrawCreateMenuItems` を呼ぶ。

## 2. 生成関数

`Create*(ctx, name)` は `CreateGameObjectTracked` で作り、コンポーネントを付けて返す。Undo、選択、親子付けはしない。

| 分類 | 既定値の要点 |
|---|---|
| 3D プリミティブ | 組み込みメッシュと既定マテリアル |
| Terrain | 地形アセットを新規作成し、`TerrainComponent`（`chunkTiles = 32`）と地形コライダーを付ける |
| Light | `type` 0 = 平行光、1 = 点光、2 = スポット |
| Camera | `isPrimary = 0`。既存のメインカメラを奪わない |
| Camera 2D | 正射影、追従、ピクセルパーフェクト。`orthoSize` は基準解像度の高さ / (2 × PPU)。z = -10 |
| Effector 2D | トリガーの箱（4 × 2）と `Effector2DComponent` |
| UI | 中央アンカーと中央 pivot。Toggle 以降の子構成は Engine の `uiwidgets` が正本 |
| Input Field | フォントはプロジェクトのフォントアセットのうちパス昇順の先頭。なければ 0 |

UI の関数は `RectTransformComponent` を `UIElementComponent` より先に足す。`AddComponent` はアーキタイプを移すので、後から足すと握っているポインタが無効になる。
UI の初期テキスト（`Button`、`Text`）は英語固定である。シーンに保存されるデータだからである。

## 3. `RecordCreate`

```mermaid
flowchart TB
    A["BeginRecord"] --> B["make を実行"]
    B --> C["ApplyStructuralChanges"]
    C --> D["EnsureFileId と SelectOnly"]
    D --> E["CaptureAfter"]
    E --> F["EndRecord"]
```

生成 1 回が Undo 1 件になる。子構成を持つウィジェットは根のサブツリーごと記録される。

## 4. `DrawCreateMenuItems`

引数の `parent` があれば子にし、`spawnPos` があればその位置に置く。名前は `MakeUniqueSiblingName` で兄弟内の一意にする。`SetParent` は遅延適用なので、生成前に引数の `parent` で名前を決める。

特別な扱いの項目:

| 項目 | 扱い |
|---|---|
| UI（Canvas 以外） | `parent` がなければ、選択中が UI ノードならその子にする。`spawnPos` は使わない |
| Canvas | 選択の子にしない。入れ子の Canvas に対応していない |
| Terrain | 先に `assets\terrain` にアセットを作る。相対パスが 63 バイトを超えたら生成しない |
| Part | 親にメッシュがあれば、その AABB に `PartBoundsComponent` を合わせる |
| Ragdoll | 親の SkinnedMesh のスケルトンから組む。骨がなければ項目を無効にする |

Ragdoll は生成物がルート 1 個に収まらないので、親を `CaptureBefore` と `CaptureAfter` で撮って 1 件にする。生成後は SkinnedMesh 側を選択する。
Terrain で作るアセットファイルは Undo の対象ではない（Undo するのはエンティティの生成だけ）。

## 5. テスト

[`CreateMenuSelfTest.cpp`](../../../../src/Editor/Widgets/CreateMenuSelfTest.cpp) は D3D なしで次を固定する。

- フォントアセットがなければ、Text と Placeholder の font は 0。
- 複数あれば、正規化パス昇順の先頭の GUID が両方に入る。
- `AssetDatabase` が null でも落ちない。

## 6. 関連

- [README](README.md)、[Editor/Asset](../Asset/AssetOps.md)
- [Engine/UI](../../Engine/Engine/UI/README.md)
