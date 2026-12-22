# AssetOps — アセット操作

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AssetOps.h`](../../../../src/Editor/Asset/AssetOps.h) / [`.cpp`](../../../../src/Editor/Asset/AssetOps.cpp) |
| 層 | Editor |
| 確認したコミット | `2863e97` |

## 1. 型と定数

| 型・定数 | 内容 |
|---|---|
| `kAssetDragPayload` | D&D のペイロード名 `MYE_ASSET`。中身は UTF-8 のパス |
| `ImportResult` | `imported` / `skipped` / `failed` の件数 |
| `DiskAssetCandidate` | `path`（絶対）と `relUtf8`（assets からの相対） |
| `BuildErrorLine` | `file` / `line` / `text` |

## 2. 名前の決まり

| 関数 | 処理 |
|---|---|
| `SanitizeFileName(in, fallback)` | 制御文字と `\/:*?"<>\|` を除き、前後の空白と末尾のドットを落とす。空なら `fallback`。日本語名は通る |
| `MakeUniqueAssetPath(dir, filename)` | 衝突しないパスを返す。連番は `nameutil::MakeUniqueNumbered` で、エンティティの兄弟名と同じ規則 |
| `SplitAssetName` | `.scene.json` などの複合サフィックスを保って stem と suffix に分ける |

複合サフィックスの表は `SplitAssetName` の `kCompound` にある。新しい種類のアセットを足すときはここに追加する。追加しないと連番が `x.prefab (1).json` の形になり、種類の判定ができなくなる。
C++ / C# スクリプトの名前は別に `SanitizeIdentifier` で英数字と `_` にする。

## 3. 新規作成

`Create*Asset` は作ったファイルのパスを返し、失敗は空文字列。多くは次の形をしている。

```mermaid
flowchart TB
    A["SanitizeFileName"] --> B{"同名がある"}
    B -->|"はい"| X["空を返す"]
    B -->|"いいえ"| C["既定値を JSON にする"]
    C --> D["WriteNewAssetFile"]
    D --> E["対応するライブラリへ登録"]
```

`WriteNewAssetFile` は `CREATE_NEW` で開くので既存のファイルを上書きしない。書き込みに失敗した場合は、自分が作った不完全なファイルだけを消す。
生成直後に登録するのは、参照ピッカーですぐ選べるようにするためである。

違いがあるもの:

| 関数 | 違い |
|---|---|
| `CreateActorAsset` / `CreateTerrainAsset` / `CreateFxStackAsset` | 同名は連番にする。Actor は上書きすると既存のインスタンスが空のベースに切り替わる |
| `CreateTerrainAsset` | 作成後に一度読み込み、`.meta` も作る |
| `CreatePostShaderAsset` / `CreateComputeShaderAsset` / `CreateSurfaceShaderAsset` | `ProjectShaderShortNameInUse` で assets 全体の短名の衝突を調べる |
| `CreatePostEffectSet` | post と fxstack を同じ stem で作る。fxstack に失敗したら post を消す |
| `CreateCppScript` / `CreateCSharpScript` | 雛形を書く。同名があればそのパスを返す |

C++ スクリプトの置き場は `CppScriptsDir`（プロジェクト起動なら `<project>`、そうでなければエンジンリポジトリの `src\GameLogic\Scripts`）。C# は `assets\scripts`。

## 4. インポート、移動、リネーム、複製、削除

| 関数 | `.meta` と GUID の扱い |
|---|---|
| `ImportExternalPaths` | 元の `.meta` は持ち込まない。コピー後に `RegisterImported` で発行 |
| `MoveAssetToFolder` / `RenameAsset` | `.meta` を一緒に動かす。GUID が変わらずシーンの参照が保たれる |
| `DuplicateAsset` | `.meta` をコピーしない。新しいパスから GUID を発行する |
| `DeleteAssetToRecycleBin` | `.meta` も一緒にごみ箱へ送る |

- インポートは `.` で始まる名前、`.meta`、`desktop.ini`、`thumbs.db` を飛ばす。フォルダは `CopyDirRecursive` が 1 ファイルずつコピーするので、途中で失敗しても続ける。自分や子孫のフォルダへは入れられない。
- 移動と改名の共通部分は `PerformAssetRelocate`。`fs::rename`、`.meta` の移動、`AssetDatabase::MoveAsset`、`scmhint::Changed`（移動元と移動先の両方）を行う。git から見ると改名は削除と追加なので、両方を知らせる。
- 複製では、宛先に残った孤児の `.meta` を先に消す。残すと古い GUID を引き継いでしまう。
- 削除は `IFileOperation` に `FOF_ALLOWUNDO` を付ける。エディタのメインスレッドは COM 未初期化なので、その場で初期化する。
- 複製は `.meta` を消してから `RegisterImported` するので、同じパスで複製し直すと GUID は同じになる。

## 5. Undo

ファイル操作は `UndoStack::PushFileOp` に `UndoFileOp` を積む。実行は `ExecuteAssetFileOp(ctx, op, redo)` で、`UndoStack` が呼ぶ。

| `Kind` | Undo | Redo |
|---|---|---|
| `Relocate` | `pathB` → `pathA` | `pathA` → `pathB` |
| `Duplicate` | 複製物をごみ箱へ | もう一度コピー |
| `Create` | 生成物をごみ箱へ | 控えた内容を書き戻す |
| `TerrainPaint` | パッチを逆に適用 | パッチを適用 |

対象が消えている、または宛先が埋まっている場合は警告を出して何もしない。
削除は Undo に積まない。復元はごみ箱から行う。`RecordAssetCreated` は Asset Browser の Create だけが呼ぶ。`InstantiateAssetAtPath` の中で作る `.sound.json` を、別の Undo に分けないためである。
地形の書き戻しはブラシと同じ `TerrainEdit::SaveEdits` を通す。その後 `InvalidateTerrainCaches` が描画のチャンクと `TerrainColliderLibrary` の両方を捨てる。描画だけ捨てると、物理の当たりとナビメッシュのベイクが古い高さを読み続ける。

## 6. シーンへの配置と割り当て

`InstantiateAssetAtPath(ctx, selection, undo, path, pos, parentFileId)` は 1 件の Undo「Place Asset」にまとめる。

| 入力 | 作るもの |
|---|---|
| `.actor.json` / `.prefab.json` | `Prefab::Instantiate` |
| `.glb` / `.gltf` / `.fbx` | `ModelLoader` / `FbxLoader` |
| テクスチャ | `SpriteRendererComponent` を持つ物。読み込み済みなら縦横比を `size` に反映 |
| `.sound.json` | `AudioSourceComponent` を持つ物 |
| 生の音声ファイル | 隣に `.sound.json` を作り（`spatialBlend = 1.0`）、それを参照する |

どれでもないか失敗した場合は `CancelRecord` する。配置後にルートの名前を兄弟内で一意にしてから `CaptureAfter` する。順序を逆にすると Undo / Redo で名前が戻る。

`AttachScriptToEntity` は `.cs` のファイル名をコンポーネント名とみなす。未登録なら `CompileCSharpScripts` を呼んでから引き直す。二重付与は拒否する。
`AssignMaterialToEntity` は `MeshRendererComponent` の `material` を差し替える。

`CollectDiskAssetCandidates` は assets を再帰で走査し、指定した種類を相対パス順に返す。`.meta` は作らない。走査が重いので、ピッカーを開いている間だけ呼ぶ。

## 7. スクリプトのソリューションとビルド

### 7.1 生成物

プロジェクト起動では `<project>\cache\` に次を作る。内容が同じなら書かない（`WriteTextIfChanged`）。更新時刻が動くと MSBuild の再コンパイルが起きるからである。

| ファイル | 作る関数 |
|---|---|
| `GameLogic.vcxproj`、`GameLogicMain.cpp` | `WriteGameLogicProject` |
| `Generated\SchemaComponents.gen.h`、`Generated\Kernels.gen.cpp` | 同上 |
| `Scripts\Scripts.csproj` | `WriteScriptsCsproj`（VS で編集するため。実行に使うのは Roslyn の結果） |
| `<フォルダ名>.slnx` | `WriteScriptSolution` |
| `build_scripts.bat` | `PrepareProjectScriptsBat` |

- スクリプトのソース一覧は並べ替える。リンク順は静的初期化の順に影響する。
- vcxproj はエンジンの `build\Common.props` を import するので、コンパイラ設定がエンジンと一致する。
- bat は CP_ACP で書く。cmd.exe は ANSI コードページで読むためである。
- 構成（Debug / Release）は `RunningRelease` が exe のパスから判定する。構成マクロの分岐は使わない。

プロジェクトなしの起動では `MyEngine.sln` と `tools\build_scripts.bat` を使う。

### 7.2 起動

| 関数 | 処理 |
|---|---|
| `StartGameLogicBuild(ctx, logPathOut)` | bat を `cmd.exe /c` で起動し、ハンドルを返す。ログは `build_scripts.log` |
| `ShouldAutoRebuildScripts` | プロジェクトあり、パッケージ中でない、ロード失敗、ソースが 1 本以上、のとき true（純関数） |
| `StartCollabBuild` | `cargo.exe` があれば `tools\build_collab.bat` を起動。なければ何も出さず nullptr |

返したハンドルは呼び出し側が閉じる。実行中は git の書き込みを止める必要がある。`bin\` と `cache\` を書き換えるためである。

`ParseBuildErrorLines` は `: error ` か `: fatal error ` を含む行だけを拾い、重複を落とす。`x.cpp(12,34):` の形なら `file` と `line` を取り出す。
`CompileCSharpScripts` は `schema::WriteCSharpBindings` の後に `ManagedHost::CompileScripts` を呼ぶ。

### 7.3 外部エディタで開く

`OpenScriptInIde(ctx, editorCmd, vs, path, line)` の分岐:

| `editorCmd` | 動作 |
|---|---|
| `{vs}` | ソリューションを作り `VisualStudioLauncher::Open`。作れないか VS がなければ OS の関連付け |
| 空 | OS の関連付け |
| その他 | `{file}` と `{line}` を置き換えて `cmd.exe /c` |

## 8. 呼び出し元

SelfTest を除く主な呼び出し元。

| 関数 | 呼び出し元 |
|---|---|
| `InstantiateAssetAtPath` | `AssetBrowserWindow`、`HierarchyWindow`、`SceneViewWindow` |
| `ImportExternalPaths` | `EditorApp`（エクスプローラーからのドロップ） |
| `MoveAssetToFolder`、`RenameAsset`、`DuplicateAsset`、`DeleteAssetToRecycleBin`、`RecordAssetCreated`、`CompileCSharpScripts` | `AssetBrowserWindow` |
| `AttachScriptToEntity` | `InspectorWindow`、`HierarchyWindow`、`SceneViewWindow` |
| `AssignMaterialToEntity` | `HierarchyWindow`、`SceneViewWindow` |
| `CollectDiskAssetCandidates` | `InspectorWindow` |
| `StartGameLogicBuild` | `EditorApp`、`BuildSettingsWindow`、Asset Browser の再ビルド |
| `StartCollabBuild`、`ParseBuildErrorLines` | `EditorApp` |
| `OpenScriptInIde` | `EditorApp` など |
| `InvalidateTerrainCaches` | `SceneViewWindow`、`CreateMenu`、`GitTransaction` |

## 9. 前提と落とし穴

- `.meta` を置き去りにする操作を足さない。GUID が変わると参照が切れる。
- ファイルを書く操作を足すときは `scmhint::Changed` を呼ぶ。
- `InvalidateTerrainCaches` はメインスレッドの Tick 外で呼ぶ。

## 10. 関連

- [README](README.md)、[Editor/App](../App/README.md)
- [TerrainAsset](../../Engine/Engine/Asset/TerrainAsset.md)、[Prefab](../../Engine/Engine/Scene/Prefab.md)
