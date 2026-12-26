# Editor/Windows/Animation — アニメーション編集の窓

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Windows/Animation/`](../../../../../src/Editor/Windows/Animation/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) 9 章 |
| 確認したコミット | `2863e97` |

## 1. 役割

アニメーション資産を編集し、確認する。

| 窓・UI | 対象 | 説明 |
|---|---|---|
| Animation 窓（`AnimationWindow`） | `.anim.json`（プロパティクリップ） | このページ |
| Animator 窓（`AnimatorControllerWindow`） | `.controller.json` | [AnimatorControllerWindow.md](AnimatorControllerWindow.md) |
| 骨アニメのプレビュー窓（`AnimationPreviewWindow`） | 骨クリップとステートの再生、アニメイベント | [AnimationPreviewWindow.md](AnimationPreviewWindow.md) |
| スプライト列の編集（`SpriteAnimEditor`） | `.spriteanim.json` | このページ。Inspector の中に描く |

再生そのもの（サンプリング、ステートマシン、ポーズ合成、イベント配送）は [Engine/Animation/](../../../Engine/Engine/Animation/README.md) が受け持つ。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`AnimationWindow.h`](../../../../../src/Editor/Windows/Animation/AnimationWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Animation/AnimationWindow.cpp) | プロパティクリップのキー編集 |
| [`AnimatorControllerWindow.h`](../../../../../src/Editor/Windows/Animation/AnimatorControllerWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Animation/AnimatorControllerWindow.cpp) | コントローラのノードグラフ |
| [`AnimationPreviewWindow.h`](../../../../../src/Editor/Windows/Animation/AnimationPreviewWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Animation/AnimationPreviewWindow.cpp) | 骨アニメのプレビューとイベント編集 |
| [`ControllerStateEdit.h`](../../../../../src/Editor/Windows/Animation/ControllerStateEdit.h) / [`.cpp`](../../../../../src/Editor/Windows/Animation/ControllerStateEdit.cpp) | ステートの骨の駆動を書き換える純関数 |
| [`ClipEventEdit.h`](../../../../../src/Editor/Windows/Animation/ClipEventEdit.h) / [`.cpp`](../../../../../src/Editor/Windows/Animation/ClipEventEdit.cpp) | アニメイベントを書き換える純関数 |
| [`SpriteAnimEditor.h`](../../../../../src/Editor/Windows/Animation/SpriteAnimEditor.h) / [`.cpp`](../../../../../src/Editor/Windows/Animation/SpriteAnimEditor.cpp) | スプライト列クリップの編集 UI、サムネイル、ピッカー |

## 3. 全体図

```mermaid
flowchart LR
    App["EditorApp"] --> AW["AnimationWindow"]
    App --> AC["AnimatorControllerWindow"]
    App --> AP["AnimationPreviewWindow"]
    Insp["InspectorWindow"] --> SA["DrawSpriteAnimInspector"]
    AW --> AL["AnimationLibrary"]
    AC --> CL["ControllerLibrary"]
    AP --> CL
    AC --> CSE["ControllerStateEdit"]
    AP --> CSE
    AP --> CEE["ClipEventEdit"]
    AP --> SA
    SA --> SL["SpriteAnimLibrary"]
```

## 4. 未保存の扱い

Animation、Animator、プレビューの各窓は dirty フラグを持たない。メモリ上の資産を直接書き換え、Save ボタンでだけファイルへ書く。

- 窓は、触った資産のハッシュを `touched_` に覚える。
- `HasUnsavedChanges()` は、触った資産を直列化し、`TextDiffersFromDisk` でファイルと比べる。改行と末尾の空白は無視する（`DiskCompare.h`）。
- `AnimationWindow.h` のコメントによると、編集点が散っているので、フラグの立て忘れを避けるためにこの方式にしている。
- `EditorApp` はこの結果を git 操作のゲートと未保存一覧に使う。コントローラ側は `animatorController_` と `animPreview_` の OR である。

`SpriteAnimEditor` は `touched_` を持たず、Inspector の Save / Revert ボタンで扱う。

## 5. Animation 窓

選択エンティティの `AnimatorComponent` が指すクリップを編集する。

### 5.1 メンバー

| メンバー | 型 | 意味 |
|---|---|---|
| `open` | `bool` | 表示。既定 `true` |
| `previewTick_` | `int32_t` | タイムラインの現在 tick |
| `preview_` / `playing_` / `recording_` | `bool` | プレビュー、自動再生、レコード |
| `activeFid_` | `uint64_t` | プレビューまたはレコード中のエンティティ |
| `snapshot_` | `(EntityID, LocalTransform)` の配列 | プレビュー前のポーズ |
| `recPos_` / `recRot_` / `recScl_` / `recValid_` | | レコードの変化検出に使う前回値 |
| `sampler_` | `AnimationSystem` | プレビューのサンプリング |
| `anims_` / `touched_` | | 未保存判定 |

### 5.2 操作

| 操作 | 処理 |
|---|---|
| Animator が無いエンティティで Create Clip | エンティティ名の英数字・`_`・`-` 以外を `_` にした名前で `animations\<名前>.anim.json` を作る（長さ 60）。`AnimatorComponent` の追加は `UndoStack::Record` に積む |
| Position / Rotation / Scale | `KeyChannel` → `FindOrCreateTrack` → `UpsertKey`。同じ tick があれば上書き、なければ追加して tick 順に並べる。補間は `Linear` |
| Delete Keys | 全トラックから現在 tick のキーを消す |
| ドープシートの行をクリック | その位置の tick へ移動する |
| 行の `x` | トラックを消す |

### 5.3 プレビューとレコード

編集中は `AnimationSystem` が時間を進めないので、窓が `sampler_.Evaluate` を呼んで**シーンの実体へ直接**ポーズを書く。

```mermaid
flowchart TD
    A["Preview ON"] --> B["StartPreview<br>部分木の LocalTransform を保存"]
    B --> C["毎 Frame<br>sampler_.Evaluate"]
    C --> D{"Preview OFF か<br>選択変更?"}
    D -->|"はい"| E["StopPreview<br>保存した値へ戻す"]
    D -->|"いいえ"| C
```

レコード（`HandleRecord`）は、前回の `OnImGui` から `position` / `rotation` / `scale` が変わったチャンネルだけを現在 tick にキー化する。対象は選択エンティティ自身（`target = 0`）だけで、子は記録しない。レコードを ON にすると先にプレビューを止める。プレビュー中はキー追加ボタンが無効になる。

## 6. SpriteAnimEditor

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `DrawSpriteThumb(ctx, sprite, box)` | スプライトを縦横比を保って Point サンプリングで描く。テクスチャが未ロードなら `RequestLoadFileAsync` して枠だけ描き、`false` を返す | この窓群、タイルパレット窓 |
| `DrawSpritePicker(id, sprite, width)` | 絞り込み付きのポップアップ。選び直したら `true` | 同上 |
| `SpriteDisplayName(id)` | `"tex"` か `"tex#name"`。`SpriteLibrary::Enumerate` を線形に探す | ピッカー |
| `ListSlicedTextures()` | スライス済みテクスチャごとのスライス一覧（自然順） | コマの一括追加、タイルパレット窓 |
| `LoadSpriteAnimEdit(path, state)` | ファイルを読んで `SpriteAnimLibrary::FromJson` に通す。失敗なら `valid = false` | `InspectorWindow` |
| `DrawSpriteAnimInspector(ctx, path, state)` | 名前、プレビュー、コマ一覧、保存と戻す | `InspectorWindow` |

`SpriteAnimEditState` は `anim`、`valid`、`previewTick`、`playing`、`playAccum` を持つ。

自然順の比較（`NaturalLess`）は、数字の並びを先頭の 0 を除いた桁数、次に文字列で比べる。`walk_2` が `walk_10` より前になる。

コマの上限は `kMaxSpriteAnimFrames`、1 コマの tick 数の上限は `kMaxSpriteAnimFrameTicks`。一括追加は直前のコマの `ticks`（コマが無ければ 6）を使う。保存は `Sanitize` してから書き、`SpriteAnimLibrary::LoadFromFile` で同じ GUID のまま登録し直す。

## 7. 前提と落とし穴

- **プレビューの再生はシミュレーションではない。** プレビュー窓と `SpriteAnimEditor` は `ImGui::GetIO().DeltaTime` に 60 を掛けて tick を進める。Animation 窓の自動再生は `OnImGui` 1 回（1 Frame）ごとに 1 tick 進むので、速さは描画の FPS で変わる。
- **Animation 窓のプレビューは実シーンを書き換える。** 戻すのは `LocalTransform` だけである。読み込んだクリップが他のコンポーネントを動かすトラックを持つと、その値は戻らない（`ApplyClipPose` はトラックの型と offset に書く）。
- **窓を閉じてもプレビューは解除されない。** `OnImGui` は `!open` で先に戻るので `StopPreview` が呼ばれない。開き直すと続きになる。
- **Create Clip は同名のファイルを上書きする。** `AnimationLibrary::Register` は同じパスを置き換える。英数字以外は `_` になるので、日本語名のエンティティは名前が衝突しやすい。
- **Animation 窓のキー編集は `UndoStack` に載らない。** 載るのは Animator の追加だけである。

## 8. テスト

[`AnimatorControllerEditSelfTest.cpp`](../../../../../src/Editor/SelfTest/AnimatorControllerEditSelfTest.cpp)（スイート名 `animatorcontrolleredit`）が `ControllerStateEdit` と `ClipEventEdit` を検査する。内容は各ページに書く。3 つの窓の描画と `SpriteAnimEditor` をこのスイートは検査しない。

## 9. 関連

- [AnimatorControllerWindow.md](AnimatorControllerWindow.md)
- [AnimationPreviewWindow.md](AnimationPreviewWindow.md)
- [Engine/Animation/](../../../Engine/Engine/Animation/README.md)
- [Tilemap/](../Tilemap/README.md)
