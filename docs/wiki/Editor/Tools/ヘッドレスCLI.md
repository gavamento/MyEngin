# Editor/Tools — ヘッドレス CLI (`modaltools`、`EngineIndexDump`)

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ModalTools.h`](../../../../src/Editor/Tools/ModalTools.h)、[`ModalTools.cpp`](../../../../src/Editor/Tools/ModalTools.cpp)、[`EngineIndexDump.h`](../../../../src/Editor/Tools/EngineIndexDump.h)、[`EngineIndexDump.cpp`](../../../../src/Editor/Tools/EngineIndexDump.cpp) |
| 層 | Editor |
| 関連する仕様 | [ADR-020](../../../adr/ADR-020-deep-modal.md) |
| 確認したコミット | `2863e97` |

このページは [README.md](README.md) の一部である。

## 1. 役割

`Editor.exe` をウィンドウも D3D も作らずに実行する 3 つの CLI である。引数の解釈は [`EditorMain.cpp`](../../../../src/Editor/App/EditorMain.cpp) が行う。

| フラグ | 関数 | 出力 | 終了コード |
|---|---|---|---|
| `--modal-voxelize --list F --out DIR` | `modaltools::RunModalVoxelizeCli` | `.mvox` | 0 = 全部成功、1 = 1 件以上失敗または list が読めない |
| `--modal-bake [--project DIR] [--modal-backend cpu\|d3d11cs]` | `modaltools::RunModalBakeCli` | `.msfm` | 0 = 成功、1 = assets が無いか backend 名が不明、2 = `.dmnet` が無いか読めない |
| `--dump-index FILE` | `RunDumpIndexCli` | JSON | 0 = 書いた、1 = 失敗 |

```mermaid
flowchart LR
    V["--modal-voxelize"] --> VL["list の各行を読む"] --> VX["VoxelizeMesh"] --> MV[".mvox"]
    B["--modal-bake"] --> BR["assets のモデルを登録"] --> BS["ModalSoundLibrary BakeSync"] --> MS[".msfm"]
    D["--dump-index"] --> DJ["ComponentRegistry と CLI 表"] --> JS["JSON"]
```

## 2. `RunModalVoxelizeCli`

`list` は 1 行 1 入力で、空行と `#` で始まる行は飛ばす。入力の形式で処理が分かれる。

| 形式 | 処理 |
|---|---|
| `builtin://<name>` | `cube` / `sphere` / `plane` / `quad` / `cylinder` / `capsule` の組み込みメッシュ |
| `.off` / `.obj` | `modal::LoadOffText` / `modal::LoadObjText` で三角形の集まりにする |
| `.fbx` / `.gltf` / `.glb` | `FbxLoader::RegisterAssets` / `ModelLoader::RegisterAssets` で登録し、増えたメッシュを全部処理する |

- 出力名は `<stem>#mesh<N>#prim<M>.mvox` である。モデルは `CollectNewMeshes` が登録前後の差分を取り、`meshIdx`、`primIdx` の順に `stable_sort` する。
- `VoxelizeAndWrite` が `modal::VoxelizeMesh`、`modal::SerializeVox`、`WriteFileReplacing` を順に呼ぶ。格子は 32^3 である (ヘッダのコメント)。
- 1 件の失敗は標準エラーに書いて次の行へ進む。
- `GraphicsDevice` を持たない `RenderResources` を使うので、CPU 側の頂点とインデックスだけが登録される。

## 3. `RunModalBakeCli`

1. assets ルートを決める。`--project` があれば `<DIR>\assets`、無ければ `FindAssetsRoot()`。
2. `CookedCache::Configure` でキャッシュ先 (`cache\cooked`) を設定する。これが無いと `.msfm` が次の起動で再利用されない。
3. `AssetDatabase` を走査して `guid://` キーの解決役にする。
4. backend を選ぶ。空文字は `cpu`。`ModalSoundLibrary::SetBackendByName` が失敗したら終了コード 1。
5. `ResolveDeepModalPath` の `.dmnet` を読む。
6. assets 以下の `.fbx` / `.glb` / `.gltf` を登録する。
7. 全メッシュを `BakeSync` で焼き、1 行ずつ `名前 状態 ミリ秒 有効セル数` を出す。全帯域でマスクが落ちたメッシュは `silent` と付ける。
8. 合計行を出し、`FlushDirtyTables` で `.msfm` の表を 1 回だけ書く。★これを忘れるとディスクに何も残らない (コメント)。

出力順は `resources.meshes.Enumerate()` の名前昇順で決まる。

## 4. `EngineIndexDump`

`BuildEngineIndexDumpJson()` は次の JSON を作る。`--dump-index` を使うのは [`tools/gen_engine_index.ps1`](../../../../tools/gen_engine_index.ps1) である。

| キー | 内容 |
|---|---|
| `schema` | 1 |
| `components` | `ComponentRegistry` の型 (`kComponentScriptState` の型は除く)。名前、`typeId`、`size`、`align`、フラグ名、フィールド |
| `cliEngine` | `ListEngineCliFlags()` の名前と値の書式 |
| `cliShowcase` | `ListShowcases()` のフラグと `editorOnly` |

- 同じバイナリなら何度呼んでもバイト単位で同じ文字列になる。時刻、パス、PID を含めない。
- 浮動小数は `std::to_chars` の最短表現で書く。`printf` の丸めに依存せず、Debug と Release で同じになる。
- フィールドの `min` と `max` は、`minVal != maxVal` のときだけ出す。
- ★`FieldType` を追加したら `FieldTypeName` にも足す。忘れると `Unknown` になり、SelfTest が検出する。

## 5. テスト

`engineindexdump` (`RunEngineIndexDumpSelfTest`、Fast) は次を固定する。2 回の出力が同一。JSON として読める。`components` の件数が組み込み登録数と一致する。型名が全部解決する。名前が一意。`typeId` が昇順。`LocalTransform.position` が `Float3` で `jp` 付き。CLI 表の件数が一致する。
このスイートには `VerifySelfTestSelectionRules` (SelfTest の選択規則の検査) も同居している。

`ModalTools` の CLI を直接呼ぶテストは、このフォルダには無い。

## 6. 関連

- [README.md](README.md)
- [Engine の Modal](../../Engine/Engine/Modal/README.md)
