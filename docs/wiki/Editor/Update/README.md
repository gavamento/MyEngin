# Editor/Update — エディタの更新確認と About

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Update/`](../../../../src/Editor/Update/) |
| 層 | Editor |
| 関連する仕様 | [docs/release.md](../../../release.md)（公開の手順） |
| 確認したコミット | `2863e97` |

## 1. 役割

- GitHub Releases の最新版を別スレッドで確認し、新しければ知らせる。
- 「更新して再起動」を Launcher に依頼する。
- Help メニューと About を描く。

エディタは自分では入れ替えない。実行中の exe は自分を上書きできず、版ごとの置き場（`InstallLayout`）を扱えるのは Launcher だけだからである（ヘッダのコメント）。

取得は `Engine/Engine/Update/EngineRelease.h`、置き場の判定は `InstallLayout.h` が受け持つ。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`UpdateWindow.h`](../../../../src/Editor/Update/UpdateWindow.h) / [`.cpp`](../../../../src/Editor/Update/UpdateWindow.cpp) | `UpdateWindow`、`ShouldAutoCheckUpdate`、`FindLauncherForUpdate` |
| [`UpdateWindowSelfTest.h`](../../../../src/Editor/Update/UpdateWindowSelfTest.h) / [`.cpp`](../../../../src/Editor/Update/UpdateWindowSelfTest.cpp) | 回帰テスト |

## 3. 全体図

```mermaid
sequenceDiagram
    participant E as "EditorApp"
    participant U as "UpdateWindow"
    participant T as "確認スレッド"
    participant L as "Launcher"
    E->>U: StartupCheck
    U->>T: StartCheck
    T->>T: FetchLatestRelease
    T-->>U: pending_ に結果
    E->>U: OnImGui（毎フレーム）
    U->>U: PollResult
    U-->>E: true（更新して再起動）
    E->>E: 未保存の確認
    E->>L: LaunchUpdater
    E->>E: requestExit
```

## 4. 主要な型

### `UpdateWindow`

| メンバ | 意味 |
|---|---|
| `open` | 更新の窓を表示する |
| `worker_` | 確認スレッド |
| `busy_` / `cancel_` | 確認中 / 中止要求（`std::atomic<bool>`） |
| `mutex_` | `hasPending_` と `pending_` を守る |
| `hasPending_` / `pending_` | スレッドから受け渡す結果 |
| `checked_` / `latest_` | 確認済みか / UI スレッドが持つ最新の結果 |
| `manual_` | 手動の確認か。手動ならトーストを出さない |
| `aboutOpenRequest_` / `requestUpdate_` | 次の描画で処理する要求 |
| `settingsLoaded_` / `autoCheck_` | 自動確認の設定 |
| `managedDir_` / `managedChecked_` | Launcher が入れた置き場（空はソースからのビルド） |

`FetchReleaseResult` は `ok`、`found`（対象の release があるか）、`error`、`release` を持つ。

## 5. 主要な関数

| 関数 | 内容 | 呼び出し元 |
|---|---|---|
| `ShouldAutoCheckUpdate(enabled, lastCheckUnix, nowUnix)` | 有効で、未確認、24 時間（`kAutoCheckIntervalSec`）以上、または時計が戻っていれば `true` | `StartupCheck` |
| `StartupCheck()` | 設定を読み、条件を満たせば確認を始める | `EditorApp`。`allowAutoUpdateCheck` のときだけ |
| `DrawHelpMenu()` | 「更新の確認」と About の項目 | メインメニューバー |
| `OnImGui(toasts)` | 結果の回収と描画。更新ボタンが押されたら `true` | `EditorApp` |
| `FindLauncherForUpdate(installRoot, exeDir)` | Launcher の場所を探す | 描画と `LaunchUpdater` |
| `LaunchUpdater(projectRoot, error)` | `--update --launch-project "<dir>"` で Launcher を起動 | `PendingAction::UpdateAndRestart` |

自動化の起動では `allowAutoUpdateCheck` が `false` になり、ネットワークに出ない。

## 6. 処理の流れ

### 6.1 確認

1. `StartCheck(manual)` は、確認中なら `manual_` を引き継いで戻る。
2. スレッドは `ResolveReleaseSource` の取得元（`MYE_RELEASE_SOURCE` か GitHub）から `FetchLatestRelease` する。プレリリースは含めない。
3. 結果を `mutex_` の下で `pending_` に置き、`busy_` を下げる。
4. `PollResult` が UI スレッドで回収する。成功したときだけ `lastUpdateCheckUnix` を保存する。失敗は次の起動でまた試す。
5. 自動確認で新しい版があれば、トーストを 10 秒出す。自動確認の失敗はログだけにする。

新しいかは `CompareEngineVersion(release.version, CurrentEngineVersion()) > 0` で決める。

### 6.2 更新

「更新して再起動」は、置き場が管理対象（`managedDir_` が非空）で Launcher が見つかるときだけ押せる。押すと `EditorApp` が未保存の確認を通してから `LaunchUpdater` を呼び、成功したら終了する。

Launcher を探す順は次のとおりである。

1. Launcher が記録した場所（`RecordedLauncherPath`）
2. `LauncherDir(installRoot)` の下
3. エディタの exe の隣

## 7. 前提と落とし穴

- デストラクタは `cancel_` を立ててから `join` する。スレッドは `this` を使うので、`join` を外してはいけない。
- 設定の保存は `EditorGlobalSettings` を読み直してから行う。他のキーを消さないためである。
- 時刻（`std::time`）は更新確認にだけ使い、シミュレーションには入らない。
- `Tr()` の書式は `Format` を通して使う。書式指定子の数と順は両言語で揃える。

## 8. テスト

[`UpdateWindowSelfTest.cpp`](../../../../src/Editor/Update/UpdateWindowSelfTest.cpp) の `RunUpdateWindowSelfTest()`。

| 対象 | 固定している性質 |
|---|---|
| `ShouldAutoCheckUpdate` | 未確認、1 日未満、1 日後、時計の巻き戻り、設定 OFF |
| `FindLauncherForUpdate` | 見つからない場合と、隣 < 置き場 < 記録の優先順 |
| `FindManagedInstallDir` | `install.json` の有無で、ソースビルドと区別する |
| `Upd_Available` | 両言語の書式に版と日付が入る |

通信そのものと Launcher の起動は、このテストの対象外である。

## 9. 関連

- [../Project/README.md](../Project/README.md)
- [../SourceControl/README.md](../SourceControl/README.md)
