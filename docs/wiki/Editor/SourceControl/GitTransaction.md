# Editor/SourceControl — 書き込みトランザクションと段階分類

| 項目 | 内容 |
|---|---|
| 対象ソース | [`GitTransaction.h`](../../../../src/Editor/SourceControl/GitTransaction.h)、[`GitTransaction.cpp`](../../../../src/Editor/SourceControl/GitTransaction.cpp)、[`StageClassifier.h`](../../../../src/Editor/SourceControl/StageClassifier.h)、[`StageClassifier.cpp`](../../../../src/Editor/SourceControl/StageClassifier.cpp) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §14.3、§14.4 |
| 確認したコミット | `2863e97` |

[README.md](README.md) に戻る。

pull や checkout は、開いている文書のファイルを差し替える。`GitTransaction` はその操作を「ゲート → 予測 → 確認 → 実行 → 適用」の 1 本にまとめる。

## 1. ゲート

`ComputeBlockers(GateInputs)` は、立っている理由を `GateBlocker` の宣言順で全部返す。最初の 1 件で止めない。`GateInputs` はすべて `bool` である。

| `GateBlocker` | 条件（`EditorApp::BuildGateInputs` が集める） |
|---|---|
| `SceneDirty` | `IsSceneDirty()` |
| `ActorEdit` | ミニシーン編集中 |
| `AnimationDirty` / `ControllerDirty` / `MixerDirty` / `BehaviorTreeDirty` / `ProjectSettingsDirty` / `SpriteEditorDirty` / `TilePaletteDirty` | 各窓の `HasUnsavedChanges()`。`ControllerDirty` は Animation Preview 窓も含む |
| `Playing` | 再生中かポーズ中 |
| `NetActive` | ネットセッション中 |
| `BuildRunning` | Build Settings のパイプライン実行中 |
| `ScriptBuildRunning` | GameLogic のビルド中（Build Settings か Asset Browser） |
| `OpInFlight` | 書き込み系の応答待ち、または AI Change Tracking の復元が書き込み中 |
| `MergeInProgress` | マージやリベースの途中 |
| `ServiceUnavailable` | `scm_.State()` が `None` でない |

`GateBlocker` は `Count` を除いて 16 種類ある。engine_spec.md §14.3 は「13 種類」と書き、表に `BehaviorTreeDirty`、`SpriteEditorDirty`、`TilePaletteDirty` が無い。実装が新しい。

- `GateBlockerText` は各理由を `StrId` にする。
- `BlockersForConflictOps` は `MergeInProgress` を除く。解消のための操作が自分で止まらないようにする。
- 窓の未保存判定は直列化してファイルと比較するので重い。`CachedDirty` が `kDirtyCacheMs` = 500 ms キャッシュする。
- `freshBlockers` フックは実行の直前に判定し直す。6 個の窓は最新値で上書きするが、`tilePaletteDirty` は上書きしないので 500 ms キャッシュの値のままである（`EditorApp` のラムダ）。

`CanRunGitWriteOp` は `ComputeBlockers` を呼び、空なら `true` を返す。

## 2. 状態機械

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Predict : Action / Checkout / Pull
    Idle --> Confirm : Revert / MergeAbort / MergeContinue
    Predict --> Confirm : 予測が届く
    Predict --> Report : 予測に失敗
    Confirm --> Idle : キャンセル
    Confirm --> Running : 実行
    Confirm --> Report : ゲートが閉じた
    Running --> Applying : 応答
    Running --> Report : ツリーを変えない Action
    Applying --> ConflictScan : pull が競合
    ConflictScan --> Applying : conflicts の応答
    Applying --> Restart : 段階 C
    Applying --> Report : 失敗か競合
    Applying --> Idle : 成功
    Report --> Running : マージして pull
    Report --> Idle : 閉じる
    Restart --> Idle : 再起動に成功
```

`Busy()` は `Idle` 以外で `true` になる。各段階は ImGui のモーダルで表示する。

| `OpKind` | 開始 | 予測の方法 |
|---|---|---|
| `Action` | `RequestAction(args)` | `action_preview`。ツリーを変えるのは `discard`、`commit_revert`、`cherry_pick` |
| `Revert` | `RequestRevert(paths, untrackedCount)` | 全パスを `Modified` と仮定。現在の UI からは呼ばれない（破棄は `RequestAction` の `discard` を使う） |
| `Checkout` | `RequestCheckout(target)` | `diff_names("HEAD", target)` |
| `Pull` | `RequestPull()` | `diff_names("HEAD", "@{u}")`。fetch していなければ空になる |
| `MergeAbort` / `MergeContinue` | `RequestMergeAbort(known)` / `RequestMergeContinue(known)` | `ConflictChangeSet()`（競合 + マージ済み）で見積もる。予測の要求は送らない |

予測は楽観側になりうる。`.meta` の guid が変わるかは実行するまで分からない。実行後に必ず本物の集合で分類し直す。

## 3. 主な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `OnImGui(ctx, scm)` | `projectRoot_` を控える。`Applying` なら `ApplyResult`。必要なら予測や `conflicts` を送り、モーダルを描く。`scm.Poll()` の後に呼ぶ |
| `BeginOp(ctx, scm)` | ゲート再判定 → ツリーを変えない `Action` はそのまま実行 → 音楽停止、テクスチャの非同期ロード待ち、`ReloadHub::BeginBatch` → 各パスの実在と `.meta` の guid を記録 → 要求を送る |
| `ApplyResult(ctx, scm)` | 応答から変更集合を作り、段階を決めて適用する（§5） |
| `BuildChangeSet` | 実行前後のディスクを比べて `Added` / `Modified` / `Deleted` と guid の変化を作る（`Revert` 用） |
| `ResolveMetaGuidChanges` | git が返した `names` の `.meta` に guid の変化を付ける。予測に無かった `.meta` は変わったとみなす |
| `RegisterAdded` | `assets/` の新規資産を `AssetDatabase::GuidForPath` で登録する |
| `ApplyStageB` | キャッシュを捨てて開き直す（§5） |

フック `Hooks` は `EditorApp` が設定する。`freshBlockers`、`openPath`、`loadScene`、`newScene`、`toast`、`compileCs`、`relaunch`、`activeScenePath` の 8 個で、`GitTransaction` は `EngineContext` 以外のエディタ状態を持たない。

## 4. 段階分類

`Classify(StageInputs)` が変更集合から最も重い段階を選ぶ。`ApplyStage` は `A` < `B` < `C` である。

| 段階 | 対象 | エディタの動き |
|---|---|---|
| A | `ReloadHub` が差し替えられる拡張子の変更と追加（`IsReloadableAsset`）。非アクティブのシーン、未知の拡張子、`.meta`（guid 不変） | その場で反映 |
| B | 開いているシーン、C++ / C# スクリプト、`.controller.json`、`.terrain.json`、`.terrain.edit`、`assets/input/actions.json`、`assets/project_settings.json`、A の拡張子の**削除**、actor / prefab とシーンの同時変更 | 開き直す |
| C | `assets/schemas/`、guid が変わった `.meta` かリネームされた `.meta`、変更が `kCollabMaxBatchApply` = 200 件を超える | 再起動する |

```mermaid
flowchart TD
    N{"件数 > 200"} -->|"はい"| C["C"]
    N -->|"いいえ"| S{"assets/schemas/ 配下"}
    S -->|"はい"| C
    S -->|"いいえ"| M{".meta"}
    M -->|"guid 変化かリネーム"| C
    M -->|"それ以外の .meta"| A["A"]
    M -->|".meta でない"| B1{"開いているシーン<br>スクリプトや設定<br>削除された A の資産"}
    B1 -->|"はい"| B["B"]
    B1 -->|"いいえ"| A
```

述語は `IsInsideAssets`、`IsSchemaPath`、`IsCppScript`（`src/gamelogic/scripts/` の `.cpp` `.h` `.hpp` `.inl`）、`IsCsScript`、`IsMetaSidecar` で、どれも ASCII 小文字化して比較する。`IsReloadableAsset` の一覧は `ReloadHub::HandleChange` の分岐と 1 対 1 に対応させる（`.hlsl .hlsli .png .tga .jpg .jpeg .dds .wav .ogg .glb .gltf .fbx .mat.json .anim.json .sound.json .mixer.json .physmat.json .navfilter.json .bt.json .bb.json .feel.json .actor.json .prefab.json`）。engine_spec.md の段階 A の一覧には `.navfilter.json`、`.bt.json`、`.bb.json` が無い。

削除が B になるのは、削除されたファイルは `ReloadHub` に届かないためである。

## 5. 適用

```mermaid
flowchart TD
    R["応答"] --> Q{"成功か"}
    Q -->|"pull の競合"| CS["ConflictScan<br>merged を取得"]
    CS --> R
    Q -->|"失敗"| F["EndBatch 空<br>Report"]
    Q -->|"成功"| CL["変更集合を作り Classify"]
    CL -->|"C"| RS["EndBatch 空<br>Restart"]
    CL -->|"A か B"| AD["RegisterAdded"]
    AD --> EB["A の変更だけで EndBatch"]
    EB --> SB{"B か"}
    SB -->|"はい"| AB["ApplyStageB"]
    SB -->|"いいえ"| T["トーストとログ"]
    AB --> T
```

- `EndBatch` には、単体で段階 A の変更だけを渡す。`ReloadHub` 側の `OrderBatch` が削除を除き、テクスチャ → マテリアル → モデル → actor → シーンの順に並べる（SelfTest (f)）。
- pull が競合したら、一括モードのまま `conflicts` を取得し、競合しなかった `merged` を適用してから競合を報告する。飛ばすと相手のファイルがディスクだけ新しくなる。
- `MergeAbort`、`MergeContinue`、`Action` が失敗しても変更があれば、適用してから失敗を表示する（`conflictReport_`）。
- `ApplyStageB` は、コントローラの再読込、地形キャッシュの破棄（`InvalidateTerrainCaches`）、`InputActions` の再読込、`PhysicsLayerNames` と `PartTagNames` の再読込を行う。次にアクティブシーンを読み直す。ファイルが消えていれば新規シーンにする。`.cs` は再コンパイルし、C++ は「スクリプトを再ビルド」のトーストを出す。

### 5.1 段階 C

モーダルは「再起動」のボタンだけを持つ。`relaunch` フックが失敗したらモーダルを閉じずに失敗を表示する。閉じると、古いスキーマのまま保存してコンポーネントが失われうるためである（engine_spec.md §14.3）。

### 5.2 戻らない git

書き込み系は中止できない。`pre-commit` などの hook が返らないとエディタが固まる。`ShouldShowStuckHint` は経過が `kStuckHintSec` = 15 秒を超えたら `true` を返し、実行中のモーダルに「エディタを終了して回復する」案内を出す。時刻は `ImGui::GetTime()`（実時間）で、シミュレーションには影響しない。

## 6. 落とし穴

- 作業ツリーを変える op は `GitTransaction` 経由で呼ぶ。直接呼ぶと未保存の編集が失われ、ホットリロードが中間状態で走る。
- `ApplyResult` は応答コールバックの中で呼ばない。コールバックは `Poll` の中で走るので、`Phase::Applying` にして次の `OnImGui` で処理する。
- `ChangesFromNames` で `D` を `Modified` と扱うと、消えたファイルが `ReloadHub` の再試行に残り続ける。
- `pull` は既定で `--ff-only` である。非 fast-forward のときだけ、ユーザーが「マージして pull」を選んで `allowMerge_` が立つ。
