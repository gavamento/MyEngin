# Editor/ChangeTracking — AI などによる変更の追跡

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/ChangeTracking/`](../../../../src/Editor/ChangeTracking/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §9.2、[ADR-039](../../../adr/ADR-039-ai-change-tracking.md)、[docs/ai-change-tracking/](../../../ai-change-tracking/architecture.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

プロジェクトのファイルを誰が(AI、エディタの利用者、復元、不明)どう変えたかを、エディタの中で見て、確認し、戻すための C++ 側の実装。
記録そのものは別プロセスの追跡サービス `mye_track.exe`([`tools/track/`](../../../../tools/track/)、Rust)が行う。このフォルダが受け持つのは次のとおり。

- サービスへの接続(名前付き pipe のクライアント、起動、再接続)
- 表示に使う内容の取得と保持、レビュー(承認・却下・要確認・再開)の送信
- 開いているシーンにかかった変更の強調(Hierarchy / Inspector / Scene View 向けのデータ)
- ファイル・Hunk の復元、ライブのシーンの復元、Before / After の 3D 比較の準備
- エディタ自身の保存をサービスへ知らせること

次は受け持たない。

- ファイル監視、帰属(誰の変更か)の判定、差分の計算、DB への保存 → 追跡サービス(`tools/track/`)
- ImGui の窓の描画 → `src/Editor/Windows/`(`AiChangesWindow`、`ScenePreviewWindow` など。[Editor の窓](../Windows/README.md))
- git の操作 → [`Editor/SourceControl/`](../SourceControl/README.md)。ここはゲートの型と判定だけを借りる
- AI 側の入口(MCP のツール、Claude Code のフック) → `tools/mcp/`、`mye_track.exe hook`

## 2. ページの一覧

| ページ | 内容 |
|---|---|
| [接続とIPC.md](接続とIPC.md) | `ChangeTrackingSession`、`TrackClient`、`TrackIo`、サービスの起動、保存の知らせ、サービスとの境界 |
| [モデルとレビュー.md](モデルとレビュー.md) | `ChangeModel`、`ReviewManager`、文面の整形、大きいファイルの先頭の表示 |
| [復元の判定.md](復元の判定.md) | パスの検査、Hunk の逆適用、`RestorePlan`、プレビュー、ゲート(ファイルを書かない部分) |
| [復元の実行.md](復元の実行.md) | `RestoreRunner`、復元ジャーナル、巻き戻し、起動時の回復 |
| [シーンの復元.md](シーンの復元.md) | ライブのシーンの Field / Component / Entity の復元 |
| [シーンの強調.md](シーンの強調.md) | `SceneChangeOverlay`、ワイヤ箱、削除されたエンティティのゴースト |
| [比較プレビュー.md](比較プレビュー.md) | Before / After の 3D 比較 |

## 3. 構成ファイル

`.h` と `.cpp` の組は 1 行にまとめた。

| ファイル | 役割 |
|---|---|
| [`ChangeTrackingSession.h`](../../../../src/Editor/ChangeTracking/ChangeTrackingSession.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/ChangeTrackingSession.cpp) | 1 プロセス分の持ち主。接続・購読・保存の知らせ |
| [`TrackProtocol.h`](../../../../src/Editor/ChangeTracking/TrackProtocol.h) | プロトコル版、op 名、通知名、エラーコード |
| [`TrackClient.h`](../../../../src/Editor/ChangeTracking/TrackClient.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/TrackClient.cpp) | pipe クライアント(スレッドなし・待たない) |
| [`TrackIo.h`](../../../../src/Editor/ChangeTracking/TrackIo.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/TrackIo.cpp) | I/O の抽象と Win32 実装 |
| [`TrackLaunch.h`](../../../../src/Editor/ChangeTracking/TrackLaunch.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/TrackLaunch.cpp) | `mye_track.exe` の探索と切り離し起動 |
| [`TrackProjectId.h`](../../../../src/Editor/ChangeTracking/TrackProjectId.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/TrackProjectId.cpp) | projectId と pipe 名の計算 |
| [`ChangeModel.h`](../../../../src/Editor/ChangeTracking/ChangeModel.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/ChangeModel.cpp) | 一覧・詳細・Hunk の保持と取り直し |
| [`ReviewManager.h`](../../../../src/Editor/ChangeTracking/ReviewManager.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/ReviewManager.cpp) | レビューの送信とまとめての対象の準備 |
| [`ChangeFormat.h`](../../../../src/Editor/ChangeTracking/ChangeFormat.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/ChangeFormat.cpp) | 一覧・詳細・シーン変更の文面(ImGui を呼ばない) |
| [`BlobHeadView.h`](../../../../src/Editor/ChangeTracking/BlobHeadView.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/BlobHeadView.cpp) | 大きいファイルの先頭 8 KiB、base64 の復号 |
| [`PathGuard.h`](../../../../src/Editor/ChangeTracking/PathGuard.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/PathGuard.cpp) | 復元の書き先の検査 |
| [`RestoreFileIo.h`](../../../../src/Editor/ChangeTracking/RestoreFileIo.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/RestoreFileIo.cpp) | 読み取り専用のファイルの口 |
| [`RestoreWriteIo.h`](../../../../src/Editor/ChangeTracking/RestoreWriteIo.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/RestoreWriteIo.cpp) | 復元が書き換えるときの唯一の口 |
| [`HunkRestore.h`](../../../../src/Editor/ChangeTracking/HunkRestore.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/HunkRestore.cpp) | Hunk の逆適用(純関数) |
| [`RestorePlan.h`](../../../../src/Editor/ChangeTracking/RestorePlan.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/RestorePlan.cpp) | ファイル・Hunk の復元の計画(純関数) |
| [`RestorePreview.h`](../../../../src/Editor/ChangeTracking/RestorePreview.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/RestorePreview.cpp) | 計画に要る内容を集める |
| [`RestoreGate.h`](../../../../src/Editor/ChangeTracking/RestoreGate.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/RestoreGate.cpp) | 復元を止める理由の判定 |
| [`RestoreFormat.h`](../../../../src/Editor/ChangeTracking/RestoreFormat.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/RestoreFormat.cpp) | プレビューの画面の内容 |
| [`RestoreRunner.h`](../../../../src/Editor/ChangeTracking/RestoreRunner.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/RestoreRunner.cpp) | 復元の実行・巻き戻し・回復・履歴 |
| [`RestoreJournal.h`](../../../../src/Editor/ChangeTracking/RestoreJournal.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/RestoreJournal.cpp) | 復元ジャーナルの形と保存 |
| [`RestoreRunFormat.h`](../../../../src/Editor/ChangeTracking/RestoreRunFormat.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/RestoreRunFormat.cpp) | 進行・結果・回復・履歴の文面 |
| [`AssetRegistrySync.h`](../../../../src/Editor/ChangeTracking/AssetRegistrySync.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/AssetRegistrySync.cpp) | 復元の結果を `AssetDatabase` へ反映 |
| [`SceneRestorePlan.h`](../../../../src/Editor/ChangeTracking/SceneRestorePlan.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/SceneRestorePlan.cpp) | ライブのシーンの復元の計画 |
| [`SceneRestoreRunner.h`](../../../../src/Editor/ChangeTracking/SceneRestoreRunner.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/SceneRestoreRunner.cpp) | Undo の中で World を書く |
| [`SceneRestoreFormat.h`](../../../../src/Editor/ChangeTracking/SceneRestoreFormat.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/SceneRestoreFormat.cpp) | シーンの復元の文面 |
| [`SceneChangeOverlay.h`](../../../../src/Editor/ChangeTracking/SceneChangeOverlay.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/SceneChangeOverlay.cpp) | 開いている文書の変更の表 |
| [`SceneChangeWireBoxes.h`](../../../../src/Editor/ChangeTracking/SceneChangeWireBoxes.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/SceneChangeWireBoxes.cpp) | 枠を描くエンティティの選び方 |
| [`RemovedEntityGhosts.h`](../../../../src/Editor/ChangeTracking/RemovedEntityGhosts.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/RemovedEntityGhosts.cpp) | 削除されたエンティティのゴースト |
| [`OverlayPalette.h`](../../../../src/Editor/ChangeTracking/OverlayPalette.h) | 強調の 4 色 |
| [`ScenePreviewContent.h`](../../../../src/Editor/ChangeTracking/ScenePreviewContent.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/ScenePreviewContent.cpp) | 比較用の内容の取得と専用 Scene への読み込み |
| [`ScenePreviewSession.h`](../../../../src/Editor/ChangeTracking/ScenePreviewSession.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/ScenePreviewSession.cpp) | 比較の状態・カメラ・印 |
| [`ScenePreviewFormat.h`](../../../../src/Editor/ChangeTracking/ScenePreviewFormat.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/ScenePreviewFormat.cpp) | 比較の窓の文面 |
| [`ChangeTrackingSelfTest.h`](../../../../src/Editor/ChangeTracking/ChangeTrackingSelfTest.h) / [`.cpp`](../../../../src/Editor/ChangeTracking/ChangeTrackingSelfTest.cpp) | テストの入口。接続・モデル・保存の知らせ |
| [`ChangeTrackingFakeIo.h`](../../../../src/Editor/ChangeTracking/ChangeTrackingFakeIo.h) | テスト用の偽の `TrackIo` |
| [`ChangeViewSelfTest.cpp`](../../../../src/Editor/ChangeTracking/ChangeViewSelfTest.cpp) | 文面と一覧の表示 |
| [`SceneChangeOverlaySelfTest.cpp`](../../../../src/Editor/ChangeTracking/SceneChangeOverlaySelfTest.cpp) | 強調・ワイヤ箱・ゴースト |
| [`ReviewSelfTest.cpp`](../../../../src/Editor/ChangeTracking/ReviewSelfTest.cpp) | レビュー |
| [`RestoreSelfTest.cpp`](../../../../src/Editor/ChangeTracking/RestoreSelfTest.cpp) | 復元の判定 |
| [`RestoreApplySelfTest.cpp`](../../../../src/Editor/ChangeTracking/RestoreApplySelfTest.cpp) | 復元の実行 |
| [`SceneRestoreSelfTest.cpp`](../../../../src/Editor/ChangeTracking/SceneRestoreSelfTest.cpp) | ライブのシーンの復元 |
| [`ScenePreviewSelfTest.cpp`](../../../../src/Editor/ChangeTracking/ScenePreviewSelfTest.cpp) | 3D 比較 |

## 4. 全体図

プロセスと部品の関係。実線は呼び出しやデータの流れを表す。

```mermaid
flowchart LR
    AI["AI のクライアント<br>MCP ・ フック"]
    SVC["mye_track.exe<br>監視・帰属・DB・Blob"]
    FILES["プロジェクトのファイル"]
    subgraph ED["Editor プロセス"]
        SES["ChangeTrackingSession"]
        WIN["AI Changes 窓ほか"]
        SCENE["ライブの Scene"]
    end
    AI -->|"pipe"| SVC
    AI -->|"編集"| FILES
    FILES -->|"監視"| SVC
    SES <-->|"pipe 1 行 1 JSON"| SVC
    WIN --> SES
    SES -->|"復元で書く"| FILES
    SES -->|"Undo に積んで書く"| SCENE
```

`ChangeTrackingSession` の中身と依存の向き。

```mermaid
classDiagram
    class ChangeTrackingSession {
        Poll()
        NoteSaved(absPath)
    }
    class TrackClient
    class ChangeModel
    class ReviewManager
    class SceneChangeOverlay
    class RestoreRunner
    ChangeTrackingSession *-- TrackClient
    ChangeTrackingSession *-- ChangeModel
    ChangeTrackingSession *-- ReviewManager
    ChangeTrackingSession *-- SceneChangeOverlay
    ChangeTrackingSession *-- RestoreRunner
    ChangeModel --> TrackClient : 要求
    ReviewManager --> TrackClient : review_set
    ReviewManager --> ChangeModel : Refresh
    SceneChangeOverlay --> TrackClient : scene_overlay
    RestoreRunner --> TrackClient : blob_get ほか
```

`RestorePreview`(`AiChangesWindow` が持つ)、`SceneRestoreDialog`、`ScenePreviewSession` は窓の側が持ち、`ChangeTrackingSession` の `TrackClient` を借りる。

## 5. 主要な型

型ごとの詳しい表は各ページにある。ここでは持ち主の `ChangeTrackingSession` だけを示す。

| メンバー | 型 | 意味 |
|---|---|---|
| `model_` | `ChangeModel` | 表示用の保持 |
| `review_` | `ReviewManager` | レビューの送信 |
| `overlay_` | `SceneChangeOverlay` | 開いている文書の変更の表 |
| `restore_` | `RestoreRunner` | 復元の実行と回復 |
| `client_` | `TrackClient` | pipe の接続 |
| `seenConnects_` | `uint32_t` | 処理済みの接続回数。新しい接続だけを区別する |
| `projectRoot_` | `std::wstring` | プロジェクトのルート |
| `hasher_` | `SavedFileHasher` | 保存したファイルのハッシュ関数(テストで差し替える) |
| `pendingSaved_` | `std::map` | 保存を知らせる順番待ち。キーは正規化したパス |

メンバーの宣言順には意味がある。`client_` を後に宣言しているので、先に破棄される。`TrackClient` のデストラクタは保留中の要求を失敗で返し、そのコールバックが `model_` や `restore_` に触るためである(`ChangeTrackingSession.h` の★コメント)。

## 6. 処理の流れ

`EditorApp::OnImGui` の先頭で `ChangeTrackingSession::Poll` を毎フレーム 1 回呼ぶ。

```mermaid
sequenceDiagram
    participant A as "EditorApp"
    participant S as "ChangeTrackingSession"
    participant C as "TrackClient"
    participant M as "ChangeModel / Overlay"
    participant R as "RestoreRunner"
    A->>S: Poll
    S->>C: Poll(応答と通知を配る)
    C-->>M: コールバック / 通知
    S->>R: Poll(復元を 1 段進める)
    S->>M: Tick(要る部分だけ要求)
    S->>S: DrainSaved(保存の知らせ)
```

起動と終了の呼び出し元は [`EditorApp.cpp`](../../../../src/Editor/App/EditorApp.cpp)。

| 時点 | 呼ぶもの |
|---|---|
| 起動 | `Start(GetExecutableDir(), ctx.projectRoot, allowChangeTracking && settings_.changeTrackingEnabled)` |
| 起動 | `Restore().SetHooks`(`ReloadHub` の一括適用と `SyncAssetRegistry`) |
| 起動 | `allowChangeTracking` なら `Restore().ScanRecovery()`。回復待ちがあれば回復の画面を開く |
| 終了 | `Restore().Shutdown()` の次に `Shutdown()` |

`allowChangeTracking` は `EditorMain.cpp` が「自動実行の起動でないとき」だけ真にする。`changeTrackingEnabled` の既定は偽である。
復元の回復は追跡が無効でも見る。ジャーナルは利用者のファイルの安全に関わるためである(`EditorApp.cpp` のコメント)。

## 7. 前提と落とし穴

- **シミュレーションに関与しない。** このフォルダは Editor 層で、Engine / Runtime / GameLogic / Shared / Server から include すると `tools\check_rules.ps1` の規則 19 で失敗する。
- **表示のために World を変えない。** 強調は ECS のコンポーネントを足さず、fileId を採番しない。World を書くのは `ApplySceneRestore` だけである([シーンの復元.md](シーンの復元.md))。
- **ファイルを書くのは復元だけ。** 利用者のファイルを書き換える操作は `RestoreWriteIo` を通す。サービスは作業ツリーを書かない。
- **git を起動しない。** 復元は Index を読みも書きもしない(restore-safety.md §1)。
- **毎フレームの処理は待たない。** pipe は overlapped I/O、大きいファイルのハッシュと複写は `std::async` を使う。
- **実時間を使う。** 時間切れや再接続には `steady_clock`、ジャーナルの時刻には `system_clock` を使う。どれも sim の状態には入らない。
- 強調の色には競合(`OverlayColorId::Conflict`)があるが、この色を作る経路はまだ無い(`OverlayPalette.h` のコメント)。

## 8. 仕様書・設計文書との食い違い

- [architecture.md](../../../ai-change-tracking/architecture.md) と [restore-safety.md](../../../ai-change-tracking/restore-safety.md) の冒頭は「設計のみ」のままだが、実装はある。
- restore-safety.md §2 の表は、ライブのシーンの復元の `ActorEdit` を「対象が編集中の文書でなければ止める」と書く。`EvaluateRestoreGate` は `LiveScene` のとき、`ActorEdit` があれば常に止める。

## 9. テスト

スイート名は `changetracking`(fast 層)。[`SelfTestSuites.cpp`](../../../../src/Editor/SelfTest/SelfTestSuites.cpp) に登録され、`RunChangeTrackingSelfTest` が末尾で下の表の関数を順に呼ぶ。サービスなしで動く(偽の I/O と偽の応答)。

| 関数 | 固定している性質の概要 |
|---|---|
| `RunChangeTrackingSelfTest` 本体 | projectId の固定表、行の分割と上限、hello の失敗ごとの状態、時間切れ、再接続、保存の知らせ |
| `RunChangeViewSelfTests` | 英日の文面、節への振り分け、差分の行の組み立て、見えている行だけを描くこと |
| `RunSceneChangeOverlaySelfTests` | 強調の取り直しの契機、World が変わらないこと、ゴーストの行列と上限 |
| `RunReviewSelfTests` | 1000 件ごとの分割、失敗時に表示を先に変えないこと |
| `RunRestoreSelfTests` | 判定。作業ツリーのファイルが変わらないこと |
| `RunRestoreApplySelfTests` | 一時プロジェクトでの適用、巻き戻し、回復、`.git\index` が変わらないこと |
| `RunSceneRestoreSelfTests` | 正規形の照合、Undo / Redo、競合で World が変わらないこと |
| `RunScenePreviewSelfTests` | 専用 Scene への読み込み、本番の Scene とファイルが変わらないこと |

環境変数 `MYE_TRACK_PROBE=1` のときだけ、実サービスとの結合テスト(`RunProbe`)が動く。サービス側の回帰は [`tools/track_verify.bat`](../../../../tools/track_verify.bat) が受け持つ。

## 10. 関連

- [ADR-039](../../../adr/ADR-039-ai-change-tracking.md): 決定と却下した案
- [ipc-contract.md](../../../ai-change-tracking/ipc-contract.md) / [attribution-rules.md](../../../ai-change-tracking/attribution-rules.md) / [restore-safety.md](../../../ai-change-tracking/restore-safety.md) / [db-schema.md](../../../ai-change-tracking/db-schema.md)
- [Editor](../README.md) / [SourceControl](../SourceControl/README.md)
