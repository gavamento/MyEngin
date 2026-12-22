# Animation/AnimatorControllerWindow — コントローラのノードグラフ

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AnimatorControllerWindow.h`](../../../../../src/Editor/Windows/Animation/AnimatorControllerWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Animation/AnimatorControllerWindow.cpp)、[`ControllerStateEdit.cpp`](../../../../../src/Editor/Windows/Animation/ControllerStateEdit.cpp) |
| 層 | Editor |
| 確認したコミット | `2863e97` |

資産の形式とステートマシンの動きは [AnimatorController.md](../../../Engine/Engine/Animation/AnimatorController.md)、重みの計算は [BlendTree.md](../../../Engine/Engine/Animation/BlendTree.md) を参照。

## 1. 画面の構成

```mermaid
flowchart TD
    W["OnImGui"] --> T["ツールバー<br>Add State / Add Transition / Save"]
    W --> L["左: パラメータ、ポーズの層、<br>選択ステートの設定"]
    W --> C["右: ノードグラフ"]
    W --> R["下: 遷移と条件の一覧"]
    L --> D["DrawSkeletonDrive"]
    L --> P["DrawPoseLayers"]
```

対象は、選択エンティティの `AnimatorControllerComponent::controller` が指す資産である。

## 2. メンバー

| メンバー | 型 | 意味 |
|---|---|---|
| `open` | `bool` | 表示。既定 `true` |
| `layout_` | `unordered_map<uint64_t, vector<NodePos>>` | コントローラごとのノード位置。資産には保存しない |
| `selectedState_` / `selectedTransition_` | `int` | 選択中の添字（-1 = 無し） |
| `driven_` | `std::vector<EntityID>` | `DrawPoseLayers` の作業領域 |
| `controllers_` / `touched_` | | 未保存判定 |
| `docUndo_` | `DocUndoRecorder` | 文書の Undo |

`NodePositions` は足りない分を 3 列の格子（x = 30 + 170 × 列、y = 30 + 90 × 行）に置く。

## 3. 編集できるもの

| 対象 | 操作 |
|---|---|
| ステート | 追加、名前、プロパティクリップ（`clipHash`）、`speed`、`loop`、骨の駆動 |
| 遷移 | 追加（`from = 0`、`to = 1`）、`from`、`to`、`duration`、`hasExitTime`、`canInterrupt` |
| 条件 | 追加、削除、パラメータ、演算子、値 |
| パラメータ | 追加、名前、型。上限は `AnimatorControllerComponent::kMaxParams` |
| ブレンドツリーの子 | 追加、削除、クリップ、閾値または位置 |

この窓には、ステート、遷移、パラメータを削除するボタンが無い。

パラメータの「値」は資産ではなく、選択エンティティの `comp->params` を直接書き換える。Play 中に値を変えて遷移を試せる。float はビット列（`std::bit_cast`）で持つ。型を変えると値は 0 に戻る。条件の入力欄は型で変わり、Trigger は演算子と値を出さない。

## 4. ノードグラフ

ノードは `ImDrawList` で自作している。大きさは 140 × 60。

| 表示 | 意味 |
|---|---|
| 緑の塗り | `currentState` |
| 黄の塗り | `transitionTo` |
| 緑の太い矢印 | 進行中の遷移 |
| 2 行目 | 骨クリップ名、`sprite: 名前`、ブレンドの種類と子の数、`-` |
| `default` | `defaultState` |

`from` が -1（Any）の遷移は矢印を描かず、一覧にだけ出る。

## 5. 骨の駆動の種類

資産は種類の欄を持たない。`GetStateSkelKind` が `spriteHash`、`blendType`、`skelClip` の順に見て決める。

| `StateSkelKind` | 条件 |
|---|---|
| `Sprite` | `spriteHash != 0` |
| `Blend1D` / `Blend2D` | `blendType` |
| `Clip` | 上以外で `skelClip` が空でない |
| `None` | 上のどれでもない |

`SetStateSkelKind` はコンボを行き来しても編集中の値が消えないように、使わない側を残す。例外は次のとおり。

- `None` と `Sprite` は `skelClip` を空にする。残すと骨を駆動してしまう。
- `Sprite` 以外は `spriteHash` を 0 にする。読み込みは sprite を優先するからである。
- `Clip` で `skelClip` が空なら、最初の名前付きの子、次に候補の先頭で埋める。
- `Blend1D` / `Blend2D` で子が無ければ 1 個作る。
- `Sprite` は `spriteHash` が 0 なら `fallbackSprite` を入れる。候補が無ければ `None` のままになる。

関連する関数:

| 関数 | 処理 |
|---|---|
| `SetStateSkelClip` / `SetBlendChildClip` | 名前とハッシュ（`HashStr`、空なら 0）を同時に書く |
| `AddBlendChild` | 末尾に追加し、直前の子の閾値 + 1（2D は x + 1）に置く |
| `NamedSkeletalClips(model)` | 名前のある骨クリップの一覧 |

クリップ名は一覧にない名前も手入力できる。モデルに無い名前には警告色の表示が出る。

## 6. ブレンドの図

図と子の重みは、選択エンティティの今のパラメータ値を `ComputeBlendWeights` に渡して出す。シミュレーションと同じ関数である。

- 1D: 横軸に閾値を並べ、重みで点を太らせ、今の値に縦線を引く。
- 2D: 子の位置を散布し、縦横の縮尺をそろえる。今の (x, y) に十字を描く。
- `FitRange` は幅が 0 なら ±1 に広げ、両端に 8% の余白を足す。非有限値は範囲に入れない。

## 7. ポーズの層の表示

`DrawPoseLayers` は、現在と遷移先のステートの位相（`statePhase`、1 周 = 2^32）、スプライトのコマ番号、駆動する各 SkinnedMesh の `poseLayers`（クリップ名、時刻、重み）を表示する。`poseLayerCount == 0` は旧経路の表示になる。主モデルは `MainSkinnedModel`、対象メッシュは `CollectDrivenSkinnedMeshes` で集める。

## 8. Undo と保存

Frame の頭で `ControllerLibrary::ToJson(*ctrl)` を取り、末尾の JSON と一緒に `docUndo_.Observe` へ渡す。`Observe` は差が出た Frame の前の JSON を覚え、ImGui の項目が操作中でなくなった Frame に 1 件の `UndoDocOp` として `PushDocOp` する。ドラッグ 1 回が Undo 1 件になる。途中で対象の文書が替わると、覚えた分は捨てる。

保存は `ControllerLibrary::SaveToFile` と `scmhint::Changed`。

## 9. 落とし穴

- 資産は共有の実体を直接編集する。保存していなくても、同じコントローラを使う他のエンティティに効く。
- 遷移の `from` / `to` は整数の直接入力である。範囲外でも入力できる。
- `selectedState_` は添字なので、別のコントローラへ切り替えても番号が残る。

## 10. テスト

`AnimatorControllerEditSelfTest.cpp` が固定している性質:

- 種類の判定、切り替えの往復で値が残ること、`None` だけが駆動を止めること
- 名前とハッシュが一致すること、空の名前のハッシュは 0
- ブレンドからクリップへの切り替えで最初の名前付きの子を使うこと
- 編集結果が JSON の往復で保たれること（使わない側は保存されない）
- `NamedSkeletalClips` が無名のクリップと null モデルを扱えること
- スプライトと骨の排他

## 11. 関連

- [README.md](README.md)
- [AnimationPreviewWindow.md](AnimationPreviewWindow.md)
