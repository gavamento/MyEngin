# Editor/Windows/Debug — 観測とデバッグのウィンドウ

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Windows/Debug/`](../../../../../src/Editor/Windows/Debug/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §9（Editor GUI）、[ADR-018](../../../../adr/ADR-018-whatif-branches.md)、[ADR-035](../../../../adr/ADR-035-game-feel.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

実行中のエンジンを観察するウィンドウを集めたフォルダ。

| ウィンドウ | 内容 | ページ |
|---|---|---|
| `ConsoleWindow` | ログの表示、絞り込み、ソースを開く要求 | このページ |
| `PerformanceCompareWindow` | コミットを選んで性能 CI を起動し、結果を比べる | このページ |
| `ProfilerWindow` | CPU / GPU / 描画 / メモリ / アセット / ジョブの計測値 | [Profiler.md](Profiler.md) |
| `TimelineWindow` | Play 中の過去 tick へのシーク、分岐、入力の上書き | [Timeline.md](Timeline.md) |
| `FeelMonitorWindow` | 手触り（カメラ揺れ、振動、ヒットストップ）の観測と欄の調整 | [FeelMonitor.md](FeelMonitor.md) |

受け持たないもの。

- 計測そのもの → [Engine/Core/Diagnostics](../../../Engine/Core/Diagnostics/README.md)
- 巻き戻しのリングと再シミュレーション → [Engine/Engine/Replay](../../../Engine/Engine/Replay/README.md)
- ウィンドウの生成、Window メニュー、外部エディタの起動 → `EditorApp`（[Editor/App](../../App/README.md)）

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`ConsoleWindow.h`](../../../../../src/Editor/Windows/Debug/ConsoleWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Debug/ConsoleWindow.cpp) | ログ表示 |
| [`PerformanceCompareWindow.h`](../../../../../src/Editor/Windows/Debug/PerformanceCompareWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Debug/PerformanceCompareWindow.cpp) | 性能比較 |
| [`ProfilerWindow.h`](../../../../../src/Editor/Windows/Debug/ProfilerWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Debug/ProfilerWindow.cpp) | プロファイラの本体、帯、概要タブ、統計の作り直し |
| [`ProfilerWindowTabs.cpp`](../../../../../src/Editor/Windows/Debug/ProfilerWindowTabs.cpp) | プロファイラの各タブ |
| [`ProfilerWidgets.h`](../../../../../src/Editor/Windows/Debug/ProfilerWidgets.h) | プロファイラの表の部品（`mye::profui`） |
| [`TimelineWindow.h`](../../../../../src/Editor/Windows/Debug/TimelineWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Debug/TimelineWindow.cpp) | タイムライン。分岐の色の表も持つ |
| [`FeelMonitorWindow.h`](../../../../../src/Editor/Windows/Debug/FeelMonitorWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Debug/FeelMonitorWindow.cpp) | 手触りモニタ |
| [`FeelMonitorSelfTest.h`](../../../../../src/Editor/Windows/Debug/FeelMonitorSelfTest.h) / [`.cpp`](../../../../../src/Editor/Windows/Debug/FeelMonitorSelfTest.cpp) | 手触りモニタの回帰テスト |

## 3. 全体図

```mermaid
flowchart LR
    APP["EditorApp<br>毎フレーム OnImGui"]
    LOG["logging::<br>リングバッファ"]
    PROF["prof::<br>確定済みフレーム"]
    TT["TimeTravel"]
    FEEL["Scene の FeelState"]
    PS["tools の perf スクリプト<br>子プロセス"]
    CON["ConsoleWindow"]
    PW["ProfilerWindow"]
    TL["TimelineWindow"]
    FM["FeelMonitorWindow"]
    PC["PerformanceCompareWindow"]
    APP --> CON
    APP --> PW
    APP --> TL
    APP --> FM
    APP --> PC
    LOG --> CON
    PROF --> PW
    TT --> TL
    FEEL --> FM
    PC --> PS
```

## 4. ConsoleWindow

### メンバー

| メンバー | 型 | 意味 |
|---|---|---|
| `open` | `bool` | 表示中か。Window メニューと StatusBar から切り替える |
| `entries_` | `std::vector<LogEntry>` | 取り込んだログ。最大 8192 件（`kMaxLocal`） |
| `cursor_` | `uint64_t` | `logging::ReadSince` の読み位置 |
| `searchBuf_` | `char[128]` | 絞り込みの文字列 |
| `showTrace_` / `showInfo_` / `showWarn_` / `showError_` | `bool` | レベル別の表示。初期値は Trace だけ off |
| `autoScroll_` | `bool` | 末尾にいるとき新しい行を追う |
| `collapse_` | `bool` | 連続する同じ行をまとめる |
| `pendingSourceFile_` / `pendingSourceLine_` | `std::wstring` / `int` | ダブルクリックされた行のソース位置 |

### `OnImGui` の流れ

1. `logging::ReadSince` を 256 件ずつ、空になるまで呼んで `entries_` に足す。この取り込みは窓を閉じていても行う。
2. 8192 件を超えた分は古い方から消す。
3. Warn と Error の件数を `entries_` 全体から数える。
4. 表示するレベルで、かつ本文が検索語を含む行だけを描く。比較は `tolower` で小文字にそろえる。
5. `collapse_` が on なら、レベルと本文が同じ連続行を 1 行にし、先頭に回数を付ける。
6. 行をダブルクリックし、`file` が空でなく `line` が 1 以上なら、ソース位置を控える。

`EditorApp` は `TakeOpenSourceRequest(file, line)` で控えを受け取り、`OpenScriptInIde` を呼ぶ。外部エディタの起動待ちを持つのが `EditorApp` だからである（`ConsoleWindow.h` のコメント）。

Clear ボタンは `entries_` を消すだけで、エンジン側のリングバッファは消さない。

## 5. PerformanceCompareWindow

現在の HEAD と、Gitline で選んだコミット（未選択なら第 1 親）の性能を、GitHub Actions の CI で測って並べる。

### 主なメンバー

| メンバー | 意味 |
|---|---|
| `repoRoot_` | `FindEngineRepoRoot()` の結果。空ならこの窓は使えない |
| `commits_` | `CommitRow`（SHA、親、日付、件名、レーン番号、行の前後のレーン配置） |
| `headSha_` / `firstParentSha_` / `selectedSha_` | HEAD、第 1 親、選んだ基準 |
| `historyProcess_` / `perfProcess_` | 履歴取得と CI 起動の子プロセス。デストラクタで `CloseChildProcess` する |
| `launchedTarget_` / `launchedBase_` | 起動した比較の対象。結果の検証に使う |
| `perfRows_` | `PerfRow`（指標名、今回の中央値、基準の中央値、目標値） |
| `diffSession_` | コミットの差分を取る `SourceControlSession` |

### 流れ

```mermaid
sequenceDiagram
    participant W as "PerformanceCompareWindow"
    participant H as "perf_history.ps1"
    participant D as "perf_dispatch.ps1"
    participant G as "GitHub Actions"
    W->>H: RequestHistory（-Count 500）
    H-->>W: HEAD= / PARENT= / COMMIT= の行
    W->>W: BuildLanes
    W->>D: RunComparison（-TargetSha -BaseSha -ResultDir）
    D->>G: ci.yml を workflow_dispatch
    D-->>W: PERF_URL= / PERF_STATUS=
    D->>G: 成果物 mye-performance を 15 秒ごとに確認
    D-->>W: PERF_RESULT_DIR=
    W->>W: LoadPerformanceResult
```

子プロセスの出力は一時フォルダのログファイルへ書かれる。`PollHistory` は終了後に 1 回読む。`PollPerformanceCi` は実行中も毎フレーム先頭から読み直して、状態と URL を更新する。どちらも窓を閉じていても呼ばれる。

[`perf_dispatch.ps1`](../../../../../tools/perf_dispatch.ps1) は、`gh` の認証、ブランチと 2 つのコミットが origin に push 済みであること、HEAD が選択時から変わっていないことを確かめてから CI を起動する。結果の待ち時間の上限は 95 分。

### `BuildLanes`（Git グラフのレーン割り当て）

コミットは `git log --topo-order` の順に届く。「次に現れるはずのコミット」を列にした配列 `active` を持ち、行ごとに次を行う。

1. 自分の SHA が `active` に無ければ末尾に足す。その位置がこの行のレーンになる。
2. 親が無ければ自分のレーンを消す。あればレーンを第 1 親で置き換え、残りの親を右隣に挿す。
3. 同じ SHA が 2 つ以上になったら後ろを消す（合流）。

計算量は、行数を n、同時レーン数を w として O(n·w²)。`DrawGitline` は `lanesBefore` と `lanesAfter` から線を引く。色は 4 色の繰り返し。

### `LoadPerformanceResult` の検証

`target.json`（必須）と `base.json`（無ければ基準なし）を読む。次のどれかに当たると失敗にする。

- `schema` が 1 でない。
- 指標の数が `kMetrics` の 8 個と違う、または指標が欠けている（`ecs_update_10k`、`transform_10k`、`broadphase_10k`、`xpbd_particles_10k`、`draw_submission_1000`、`rollback_snapshot`、`replay_hash`、`asset_database_10k`）。
- 値が有限でない、今回の中央値が負、目標値が 0 以下、基準の中央値が 0 以下。
- `commit` が起動した `launchedTarget_` / `launchedBase_` と違う。

表には、今回と基準の中央値 [ms]、増減率 `100 × (今回 / 基準 − 1)` [%]、目標比 `今回 / 目標` を出す。

## 6. 前提と落とし穴

- `ConsoleWindow` の検索欄のヒント文は英語の固定文字列で、`Tr()` を通していない（AGENTS.md §4.3 の UI 文字列の規則と合わない）。
- `ConsoleWindow` はログ本文をそのまま `ImGui::Selectable` のラベルに使う。ImGui は `##` 以降を ID とみなすので、本文に `##` があるとそれ以降は表示されない。
- `PerformanceCompareWindow` は Windows の `pwsh`、`git`、`gh` に依存する。作った一時ログと結果フォルダを消すコードは、この窓には無い。
- このフォルダの窓は、`TimelineWindow`（シーク、分岐、入力の上書き）と `FeelMonitorWindow`（留めた欄の編集）を除き、シミュレーションの状態を書き換えない。

## 7. テスト

このフォルダにあるテストは [`FeelMonitorSelfTest.cpp`](../../../../../src/Editor/Windows/Debug/FeelMonitorSelfTest.cpp) だけ（[FeelMonitor.md](FeelMonitor.md)）。ImGui の描画を確かめるテストは無い。計測側は `ProfilerSelfTest`（[Core/Diagnostics](../../../Engine/Core/Diagnostics/README.md)）が確かめる。

## 8. 関連

- [Profiler.md](Profiler.md)、[Timeline.md](Timeline.md)、[FeelMonitor.md](FeelMonitor.md)
- [Editor/App](../../App/README.md) — ウィンドウの呼び出し元
