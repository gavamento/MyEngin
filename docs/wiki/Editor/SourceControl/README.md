# Editor/SourceControl — エディタ内 Git 連携

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/SourceControl/`](../../../../src/Editor/SourceControl/)。Rust 側は [`tools/collab/`](../../../../tools/collab/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §14、[ADR-015](../../../adr/ADR-015-in-process-rust-collab.md)、[Git管理.md](../../../../Git管理.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

**プロジェクト**のリポジトリを、エディタから操作する。変更の確認、stage、commit、fetch / pull / push、ブランチ、競合の解決を受け持つ。git の実行は Rust の DLL `MyeCollab.dll` が行い、C++ 側は要求の送信、表示モデル、書き込みの安全な適用を受け持つ。

次は受け持たない。

- 窓の描画 → `src/Editor/Windows/Project/SourceControlWindow.cpp`
- 一括ホットリロード → `src/Engine/Engine/HotReload/`
- エンジン本体のリポジトリ。engine_spec.md §14 は対象外としている

この機能はシミュレーションに触れない。`Engine` / `Runtime` / `GameLogic` / `Shared` からの include は `tools/check_rules.ps1` の規則 12 が禁じる。

## 2. 構成ファイル

| ファイル | 役割 | 詳細 |
|---|---|---|
| [`CollabClient.h`](../../../../src/Editor/SourceControl/CollabClient.h) / [`.cpp`](../../../../src/Editor/SourceControl/CollabClient.cpp) | DLL の読み込み、要求と応答の配線 | [CollabClient.md](CollabClient.md) |
| [`CollabProtocol.h`](../../../../src/Editor/SourceControl/CollabProtocol.h) | 版番号、op 名、エラーコード、`Unavailable` | [CollabClient.md](CollabClient.md) |
| [`SourceControlState.h`](../../../../src/Editor/SourceControl/SourceControlState.h) / [`.cpp`](../../../../src/Editor/SourceControl/SourceControlState.cpp) | 表示モデルと `SourceControlSession` | [SourceControlState.md](SourceControlState.md) |
| [`PairRule.h`](../../../../src/Editor/SourceControl/PairRule.h) / [`.cpp`](../../../../src/Editor/SourceControl/PairRule.cpp) | 本体と `.meta` などの対の規則 | [SourceControlState.md](SourceControlState.md) |
| [`ScmHint.h`](../../../../src/Editor/SourceControl/ScmHint.h) / [`.cpp`](../../../../src/Editor/SourceControl/ScmHint.cpp) | 保存直後の通知の中継 | [SourceControlState.md](SourceControlState.md) |
| [`GitTransaction.h`](../../../../src/Editor/SourceControl/GitTransaction.h) / [`.cpp`](../../../../src/Editor/SourceControl/GitTransaction.cpp) | 書き込みのゲート、確認、適用 | [GitTransaction.md](GitTransaction.md) |
| [`StageClassifier.h`](../../../../src/Editor/SourceControl/StageClassifier.h) / [`.cpp`](../../../../src/Editor/SourceControl/StageClassifier.cpp) | 適用段階 A / B / C の判定 | [GitTransaction.md](GitTransaction.md) |
| [`SourceControlSelfTest.h`](../../../../src/Editor/SourceControl/SourceControlSelfTest.h) / [`.cpp`](../../../../src/Editor/SourceControl/SourceControlSelfTest.cpp) | 回帰テスト | §5 |

## 3. 全体図

```mermaid
flowchart TD
    APP["EditorApp"] --> WIN["SourceControlWindow"]
    APP --> SES["SourceControlSession"]
    APP --> TX["GitTransaction"]
    WIN --> SES
    WIN -->|"要求"| TX
    TX --> SES
    TX --> CLS["StageClassifier"]
    TX --> HUB["ReloadHub"]
    SES --> PR["pairrule"]
    SES --> CLI["CollabClient"]
    CLI --> DLL["MyeCollab.dll"]
    HINT["scmhint"] -->|"保存の通知"| APP
    BRW["AssetBrowserWindow"] -->|"バッジ"| SES
```

## 4. 主な流れ

### 4.1 status の更新

status は次の 3 つの経路から来て、すべて `ApplyStatusResult` に入る。

1. `status` の応答（起動時、窓の更新ボタン）。
2. `hint_changed` の応答（保存直後）。
3. 監視による `status_changed` 通知。

### 4.2 書き込み

作業ツリーを変えない操作（stage、commit、push、fetch、resolve）は `SourceControlSession` から直接送る。pull、checkout、破棄、マージの中止と完了は `GitTransaction` が通す。[GitTransaction.md](GitTransaction.md) を参照。

### 4.3 利用できないとき

理由は `Unavailable` で区別する。`NoProject`、`NoService`、`ProtoMismatch`、`NoGit`、`GitTooOld`、`NotRepo`、`ToplevelMismatch`、`ServiceDied` である。理由ごとにユーザーがすべき対処が違うためである。DLL が無いのは異常ではなく、エディタのほかの機能は変わらない。

## 5. テスト

[`SourceControlSelfTest.cpp`](../../../../src/Editor/SourceControl/SourceControlSelfTest.cpp) の `RunSourceControlSelfTest()`。大半は DLL なしで動く。

| 区分 | 固定している性質 |
|---|---|
| (a) | 応答と通知の配線、重複応答、壊れた行、`operation` でゲートが閉じること、op の分類 |
| (b)(b2) | DLL との実往復と `RetryAfterBuild` の冪等性。DLL が無ければ SKIP。`MYE_COLLAB_REQUIRED=1` なら失敗 |
| (c1)(c2)(d) 系 | 対の束ね、`PairRule`、フォルダ集約、フォルダ単位の選択、バッジ引きと色 |
| (e)(e1) | ゲートの全理由が 1 件ずつ返ること（`static_assert` で表の行数を固定）、`repo_check` の判定 |
| (f)(f2) | `EndBatch` の適用順と削除の除外、段階分類の表と 200 件の境界 |
| (g)(h)(i) | 推奨 `.gitignore`、`EditorSettings` の新しいキー、`canonicalRoot` の保存 |
| (j)(k) | 競合のモデル、ブランチ解析、`remote_state`、コミット失敗時の扱い、15 秒の案内 |
| プローブ | `MYE_COLLAB_PROBE=<repo>` のときだけ、実 DLL と実リポジトリで保存ヒント、バッジ、revert、失敗するコミット、checkout を通す |

Rust 側のテストは [CollabClient.md](CollabClient.md) §7。

## 6. 既知の制限

- 競合中の保存の禁止は、シーンとミニシーン編集だけに掛かる（`EditorApp` の `IsConflictedPath` の確認）。Animation や Audio Mixer の窓は競合中のファイルを保存できる（engine_spec.md §14.6）。
- 書き込みは中止できない（[GitTransaction.md](GitTransaction.md) §5.2）。
- エディタ外の git は、トーストで知らせるだけである。

## 7. 関連

- [../Project/README.md](../Project/README.md) — `ProjectManager`（`RelaunchSelfWithProject`）
- [../Update/README.md](../Update/README.md) — エンジン自体の更新
- [engine_spec.md](../../../../engine_spec.md) §14.6 — 制限の一覧
