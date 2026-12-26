# Editor/Windows/Look — `LookSession`

| 項目 | 内容 |
|---|---|
| 対象ソース | [`LookSession.h`](../../../../../src/Editor/Windows/Look/LookSession.h)、[`LookSession.cpp`](../../../../../src/Editor/Windows/Look/LookSession.cpp) |
| 層 | Editor |
| 関連する仕様 | [ADR-043](../../../../adr/ADR-043-look-window.md) §7、[engine_spec.md](../../../../../engine_spec.md) §6.16 |
| 確認したコミット | `2863e97` |

## 1. 役割

ルック対象カメラ 1 台の「適用中」と「試し」を持つ。窓の操作は試しだけを変え、適用のときにシーンと fxstack 文書へ書く。全体像は [README.md](README.md)。

## 2. 型

### `LookSnapshot`

| メンバー | 型 | 意味 |
|---|---|---|
| `hasPostFx` | `bool` | カメラに `CameraPostFxComponent` がある |
| `postFx` | `CameraPostFxComponent` | 無いときは `RenderSystem::LookBaselinePostFx()` の値 |
| `fxGuid` | `AssetID` | `postFx.fxStack` |
| `doc` | `FxStackAsset` | fxstack 文書の写し。GUID が無ければ空 |

### `LookSession` の主なメンバー

| メンバー | 意味 |
|---|---|
| `env_` | `Update` が受け取った `LookEnv`（ctx、undo、selection、シーンパス、Play 中か） |
| `camera_` | 今の対象カメラ |
| `ownerEntity_` / `cameraFileId_` / `cameraName_` / `hasOwner_` | 試しの持ち主のカメラ |
| `detached_` | 変更のある試しが、今の対象でないカメラのもの |
| `applied_` / `trial_` / `base_` | 適用中 / 試し / 試しを始めた時点の適用中 |
| `baseChanged_` | 試しの開始後に適用中が外で変わった |
| `trialRevision_` | 試しの版。`LookOverride::fxRevision` に渡す |
| `strengthMemory_` | 強さ型の効果を OFF にしたときの直前の値（効果の添字 → 値） |
| `newDocs_` | 適用で予約し、まだファイルの無い fxstack の GUID → 書き先 |
| `override_` / `appliedOverride_` | 描画へ渡す構造体の実体。次の `Update` まで有効 |

### 組み込みポストの表

`BuiltinEffects()` は 15 個の `BuiltinEffect` を固定順で返す。内容は、露出とトーンマップ、ブルーム、FXAA、色収差、ビネット、色、LUT、自動露出、被写界深度、モーションブラー、ゴッドレイ、SSAO、SSR、TAA、フロクセル。SSAO、SSR、TAA は `deferredOnly`。

| `BuiltinToggle` | ON / OFF の表し方 |
|---|---|
| `None` | 常に ON（露出、色） |
| `Bool` | `bool` のメンバー |
| `Strength` | 強さの `float` が 0 なら OFF |

各パラメータはメンバーポインタ（`float C::*` など）で持つ。比較（`EffectEqual`）とコピー（`CopyEffect`）を表の 1 か所で回せる。スライダーの範囲はコンポーネントのリフレクションの `MYE_FIELD_RANGE` に合わせる（コメント）。

OFF から ON にするときは `strengthMemory_` の値、無ければ `onDefault`（色収差 0.005、ビネット 0.4、LUT 1.0、被写界深度 6、モーションブラー 0.5、ゴッドレイ 0.5、SSAO 1.0）を書く。

## 3. `Update` — 適用中の取り直しと持ち主の追跡

対象カメラは `camselect::ForEachCameraPick` で選ぶ。持ち主かどうかは `fileId` で比べる。`fileId` が無いカメラは `EntityID` で比べる。「変更あり」は `trial_` と `base_` が違うことである。

```mermaid
flowchart TD
    A["対象カメラを探す"] --> B{"見つかるか"}
    B -->|"いいえ"| C{"持ち主の試しに<br>変更があるか"}
    C -->|"ある"| D["切り離し<br>camera_ = null"]
    C -->|"ない"| E["ClearOwner"]
    B -->|"はい"| F{"持ち主と同じか"}
    F -->|"違う・変更あり"| G["切り離し<br>試しを保持"]
    F -->|"違う・変更なし"| H["新しいカメラを持ち主にして<br>試し = 適用中"]
    F -->|"同じ"| I["RefreshApplied"]
    I --> J{"変更があるか"}
    J -->|"ない"| K["試しと土台を適用中に追従"]
    J -->|"ある"| L["baseChanged_ を判定"]
```

`SnapshotEqual` は、組み込みの効果の値と `lutTexture`、`fxGuid`、行の内容（`FxStackEntryEquals`）を比べる。`hasPostFx` は見ない。

## 4. 主な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `ChangeCount` | 効果ごとの差 + 行の追加・削除・変更 + 表面の並び順の変化（まとめて 1）+ `fxGuid` の差を数える |
| `RenderOverride` | 変更があり切り離し中でなければ、各行の `valid` を求め直して `LookOverride`（`isTrial = true`）を返す。それ以外は `nullptr` |
| `SceneOverride(includeTrial)` | 試しがあれば試し、無ければ `sourceCamera` だけを入れた重ね。カメラが無ければ `nullptr` |
| `AddEntry` | 行を末尾に足す。ポストは優先度を「最大（下限 90）+ 10」、表面は範囲 `All`。`EnsureUniqueFxStackIds` で id を付ける |
| `DuplicateEntry` | 直後に写しを入れて id を付け直す。ポストは優先度を 100 から 10 刻みで振り直す |
| `MoveEntry` | ポストは優先度順の隣と入れ替えて振り直す。表面は同じ種類の隣と配列上で入れ替える |
| `SetScope` / `SetPostGroup` | 値を書いて `Revalidate` |
| `RevertEntry` | 適用中の同じ id の行に戻す。追加した行は削除する |
| `ResetEntryToDefaults` | `properties` を空にし（シェーダーの既定値で描かれる）、表面のフラグを既定にする。範囲、有効、シェーダーは残す |
| `Revert` | 試しを適用中に戻し、`strengthMemory_` を消す。切り離し中は今の対象カメラへ読み直す |

`Revalidate` は読み込み時と同じ規則で、ポストは `group` 0〜`kFxStackMaxGroup` と `maskDilatePx` 0〜`kFxStackMaxMaskDilate`、表面は範囲ごとの番号と `boundsPadding >= 0` を確かめる。

表面の行は後の行が勝つので並び順に意味がある。ポストの行は `priority` 順である。そのため `ChangeCount` は表面の並びだけを別に比べる。

## 5. `Apply`

```mermaid
sequenceDiagram
    participant W as "LookWindow"
    participant S as "LookSession"
    participant L as "FxStackLibrary"
    participant U as "UndoStack"
    participant C as "World のカメラ"
    W->>S: Apply
    S->>S: Play 中・切り離し・変更なしを拒否
    opt 行があり fxstack が無い
        S->>S: NewFxStackPath
        S->>L: Reserve(GUID, パス)
    end
    S->>U: Record Apply Look
    U->>C: コンポーネントを足して試しを書く
    S->>L: SetDocument
    S->>U: AttachDocument(前と後の JSON)
    S->>S: 適用中を読み直し、試しと土台をそろえる
```

戻り値 `LookApplyResult` は `Ok`、`NothingToApply`、`PlayMode`、`NoCamera`、`Detached`、`NoPath`、`Failed`。

エンティティが変わらず文書だけが変わっても Undo に 1 件積まれ、シーンの状態番号が進む。そのため通常の未保存判定がそのまま働く（ADR-043）。

## 6. 新規 fxstack のパスと GUID

`NewFxStackPath` は `<シーンのフォルダ>\<シーン名>.fxstack.json` を作る。シーン未保存なら `<assetsRoot>\Look.fxstack.json`。候補を最大 1000 回試し、次のどれかなら次の名前に進む。

- `.meta` が残っている。
- `newDocs_` が同じパスを予約している。
- そのパスの GUID を `AssetDatabase` か `FxStackLibrary` が知っている。

GUID はパスのハッシュなので、消したり付け替えたりしたファイルの名前を取り直すと、別のファイルと同じ GUID になる。3 番目の条件はこれを避ける（コメント）。

## 7. 保存の補助

| 関数 | 処理 |
|---|---|
| `SaveDirtyDocuments` | 未保存の文書を書く。新規には `.meta` も書く。ファイルが無く行が空で、シーンが参照しない予約は捨てる |
| `DiscardDirtyDocuments` / `HasDirtyDocuments` | 未保存の文書を捨てる / 有無を返す |
| `RetargetNewDocuments` | まだファイルの無い予約を、新しいシーン名のパスへ移す。GUID は変えない。GUID の昇順に処理する |

引数 `oldScenePath` は使っていない。

## 8. グループ割当

`AssignGroup(group, add)` は試しではなくシーンの編集である。選択中の物の `RenderGroupComponent::mask` のビット `group - 1` を付け外しし、Undo 1 件にまとめる。下位 8 ビットがすべて 0 になったらコンポーネントを外す。`CountInGroup` はシーン全体の自分のマスクを数える（祖先からの実効値は含まない）。

## 9. 前提と落とし穴

- `ChangeCount` は `lutTexture` を数えない。`SnapshotEqual` は比べる。窓は `lutTexture` を編集しないので、差が出るのは外で変えた場合だけである。
- `EditPostFx` と `EditEntry` は、呼んだだけで版を進める。値が変わったときだけ呼ぶ。
- `RenderOverride` が返すポインタの中の `fxStack` は `trial_.doc` を指す。次の `Update` をまたいで持たない。
- 行を指すには添字ではなく id を使う。操作で配列が動く。

## 10. 関連

- [README.md](README.md)、[LookWindow.md](LookWindow.md)
- [fxstack とユーザーポスト](../../../Engine/Renderer/PostFx/fxstackとユーザーポスト.md)、[Editor/Undo](../../Undo/README.md)
