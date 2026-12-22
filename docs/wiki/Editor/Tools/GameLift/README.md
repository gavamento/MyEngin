# Editor/Tools/GameLift — エディタからの AWS GameLift 操作

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Tools/GameLift/`](../../../../../src/Editor/Tools/GameLift/) |
| 層 | Editor |
| 関連する仕様 | [docs/gamelift-anywhere.md](../../../../gamelift-anywhere.md)、[plans/m107-gamelift-editor/spec.md](../../../../../plans/m107-gamelift-editor/spec.md)、engine_spec.md §11.5、[ADR-022](../../../../adr/ADR-022-dedicated-server.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

専用サーバ `Server.exe` を AWS GameLift の Anywhere フリート（自分の PC をサーバにする方式）で動かす手順を、エディタから実行する部品。次を受け持つ。

- `aws` CLI の引数の組み立て、子プロセスとしての実行、応答の解析
- 「準備 → サーバ起動 → セッションを作って参加 → 停止 → 片付け」の状態機械
- `Server.exe` と `Runtime.exe` の起動と監視
- GameLift へ上げるサーバ版フォルダの組み立てと局所起動確認

AWS SDK for C++ は組み込まない。`aws` CLI を子プロセスで呼び、JSON を読む（spec.md D3）。

次は受け持たない。

- ImGui の窓 `GameLiftWindow` → [`Editor/Windows/Project`](../../Windows/Project/README.md)
- GameLift Server SDK の呼び出し → [`Server`](../../../Server/README.md)
- 設定ファイル `editor_settings.json` の読み書き（`EditorSettings`）→ [`Editor/App`](../../App/README.md)

**実装の範囲**: 窓から使えるのは Anywhere だけである。EC2 タブは準備中の表示（`GameLift_Ec2Soon`）だけを出す。`upload-build` など EC2 用の argv 組み立てと解析、サーバ版の組み立ては実装済みだが、窓の手順からは呼ばれない（`plans/m107-gamelift-editor/harness.md` では sub-05 が未着手）。

## 2. 詳細ページ

| ページ | 内容 |
|---|---|
| [GameLiftFlow.md](GameLiftFlow.md) | 手順の状態機械、ボタンの有効条件、各手順の CLI の順序 |
| [AwsCli.md](AwsCli.md) | 入力検査、argv の組み立て、応答の解析、エラー分類 |
| [子プロセス.md](子プロセス.md) | `CliProcess` と `ServerProcess`、秘密の扱い |
| [ServerPackage.md](ServerPackage.md) | サーバ版の組み立て、局所起動確認、`--gamelift-server-build` |

## 3. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`GameLiftFlow.h`](../../../../../src/Editor/Tools/GameLift/GameLiftFlow.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/GameLiftFlow.cpp) | 手順の状態機械 `GameLiftFlow` |
| [`GameLiftHost.h`](../../../../../src/Editor/Tools/GameLift/GameLiftHost.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/GameLiftHost.cpp) | 外界に触る口 `IAwsCliRunner` / `ILocalProcessHost` と実装、`OpenAwsLoginConsole` |
| [`GameLiftSettings.h`](../../../../../src/Editor/Tools/GameLift/GameLiftSettings.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/GameLiftSettings.cpp) | 個人設定と、不正値を既定へ戻す処理 |
| [`AwsCliCommands.h`](../../../../../src/Editor/Tools/GameLift/AwsCliCommands.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/AwsCliCommands.cpp) | 入力検査と argv の組み立て、`aws.exe` の探索 |
| [`AwsCliParse.h`](../../../../../src/Editor/Tools/GameLift/AwsCliParse.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/AwsCliParse.cpp) | 応答の解析とエラー分類 |
| [`CliProcess.h`](../../../../../src/Editor/Tools/GameLift/CliProcess.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/CliProcess.cpp) | 出力をメモリへ取る子プロセス実行器 |
| [`ServerProcess.h`](../../../../../src/Editor/Tools/GameLift/ServerProcess.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/ServerProcess.cpp) | `Server.exe` の起動、ログ監視、停止 |
| [`ServerPackage.h`](../../../../../src/Editor/Tools/GameLift/ServerPackage.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/ServerPackage.cpp) | サーバ版の組み立てと局所起動確認 |
| [`GameLiftCliSelfTest.h`](../../../../../src/Editor/Tools/GameLift/GameLiftCliSelfTest.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/GameLiftCliSelfTest.cpp) | CLI 層と `CliProcess` のテスト |
| [`GameLiftFlowSelfTest.h`](../../../../../src/Editor/Tools/GameLift/GameLiftFlowSelfTest.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/GameLiftFlowSelfTest.cpp) | 状態機械と `ServerProcess` のテスト |
| [`GameLiftFlowTestDoubles.h`](../../../../../src/Editor/Tools/GameLift/GameLiftFlowTestDoubles.h) | 偽の CLI、ホスト、AWS の状態（`flowtest` 名前空間） |
| [`ServerPackageSelfTest.h`](../../../../../src/Editor/Tools/GameLift/ServerPackageSelfTest.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/ServerPackageSelfTest.cpp) | サーバ版の組み立てと起動確認のテスト |

## 4. 全体図

```mermaid
flowchart LR
    W["GameLiftWindow"] -->|"Request / Tick"| F["GameLiftFlow"]
    F -->|"AwsCall"| R["IAwsCliRunner"]
    R --> C["CliProcess"]
    C --> A["aws.exe"]
    A --> G["AWS GameLift"]
    F -->|"StartServer / LaunchClient"| H["ILocalProcessHost"]
    H --> S["ServerProcess"]
    S --> SV["Server.exe"]
    H --> RT["Runtime.exe"]
    SV <--> G
    RT -->|"UDP"| SV
    F --> ST["GameLiftSettings"]
```

`EditorApp` は起動時に `gameLift_.Bind` を呼び、毎フレーム `Pump` と `OnImGui` を呼び、終了時に `Shutdown` を呼ぶ。`Pump` は窓が閉じていても呼ぶ。呼ばないと CLI の完了と `Server.exe` の監視が止まる。窓を開くまで `aws` は実行しない（初回に開いたとき `RefreshStatus` を呼ぶ）。

## 5. 全体に共通する決まり

- **1 度に走る操作は 1 つ、CLI は 1 本。** 前の応答を見て次の呼び出しを決める。
- **作成と削除は確認を通る。** `Prepare` と `Cleanup` は `Request` では確認待ちになり、`Confirm` で始まる。
- **UI スレッドは待たない。** `Poll` / `Tick` で状態を進める。例外はエディタ終了時の `Shutdown`（サーバの停止を最大 `serverStopGraceMs` 待つ）と、サーバ版の組み立て（呼び出し側の責任で同期実行）。
- **認証情報を保存しない。** 認証トークンは `get-compute-auth-token` の応答から `Server.exe` の子プロセスの環境変数へ渡すだけで、ファイル、設定、ログに書かない。AWS の資格情報は `aws` CLI が持ち、エディタは読まない。
- **下位層から include しない。** `tools/check_rules.ps1` の規則 22 が、Engine / Runtime / GameLogic / Shared / Server からこのフォルダの include を禁止する。
- **Sim には触れない。** このフォルダは固定 Tick と無関係で、時刻には実時間（`GetTickCount64`、`nowMs`）を使う。

## 6. 設定 `GameLiftSettings`

`<project>\.mye\editor_settings.json` の `"gameLift"` に保存する。AWS アカウントは人ごとなので、共有する設定には置かない。

| メンバー | 型 | 既定値 | 意味 |
|---|---|---|---|
| `region` | `std::string` | 空 | リージョン。空なら状態確認で `aws configure get region` から埋める |
| `locationSuffix` | `std::string` | `mye-dev` | ロケーション名は `custom-` + この値 |
| `anywhereFleetName` | `std::string` | `mye-anywhere` | 作るフリートの名前 |
| `computeName` | `std::string` | 空 | 空なら `DefaultComputeName(PC 名)` |
| `ipAddress` | `std::string` | `127.0.0.1` | クライアントがサーバへ届く IP |
| `port` | `int` | `7777` | UDP ポート |
| `maxPlayers` | `int` | `4` | 1〜4 |
| `anywhereFleetId` | `std::string` | 空 | 準備済みのフリート ID。空なら未準備 |

読み込み直後に `SanitizeGameLiftSettings` を呼ぶ。許可文字や範囲から外れた値は既定値（`region` と `computeName` と `anywhereFleetId` は空）へ戻す。

`DefaultComputeName` は PC 名の英数と `-` を残し、他の文字を `-` に置き換える。先頭の英数でない文字は落とす。64 文字で打ち切り、空になれば `mye-dev-pc` を返す。

## 7. テスト

`src/Editor/SelfTest/SelfTestSuites.cpp` に登録されている。実 AWS と `aws.exe` は使わない。

| スイート名 | 層 | 固定している性質 |
|---|---|---|
| `gameliftcli` | Fast | 引数の引用の往復、入力検査の境界、argv、不正入力で `out` を変えないこと、探索順、環境ブロック、エラー分類、応答の解析 |
| `gameliftcliprocess` | Fast | `cmd.exe` を偽 CLI にして、stdout / stderr の分離、1 MB 超の出力、タイムアウト、取消、環境の到達と親の不変、再利用、秘密の消去、破棄 |
| `gameliftflow` | Fast | ボタンの無効理由、準備の冪等と確認、起動の argv と環境、参加の再試行と上限、片付けの順序、取消、設定の往復（トークンがファイルに無いこと） |
| `gameliftserver` | Fast | 偽サーバ（`cmd` / `powershell`）で、環境の到達、ログと ready 行の検出、stop イベント、強制終了、起動失敗 |
| `serverpackage` | Fast | 入れるものと入れないもの、バイト一致、足りない入力の全列挙、入れ替えの安全側、`vc_redist` の版選び |
| `serverpackagelocal` | Full | 起動確認の失敗系と、実物の `Server.exe` がある場合の成功系。無ければ実物の部分は SKIP |

実 AWS との疎通は自動テストの対象外である。手順書の冒頭には、2026-10-02 に東京リージョンで同一 PC 内の疎通を確認したとある。これは M81 の CLI 手打ちの記録で、M107 の窓を通した実機確認の記録は確認していない。

## 8. 仕様と実装の食い違い

- spec.md §4.1.3 は `aws.exe` の探索順の先頭に「設定の明示パス」を置く。`AwsExecutableCandidates` はその引数を持つが、`GameLiftSettings` に項目が無く、`ProcessAwsCliRunner::Locate` は空文字列を渡す。
- `docs/gamelift-anywhere.md` は CLI を手で打つ手順書で、エディタの窓の説明は無い。
- spec.md の §4.1.6（EC2 の窓）は未実装（§1 参照）。

## 9. 関連

- [docs/gamelift-anywhere.md](../../../../gamelift-anywhere.md) — CLI で行う場合の手順、IAM 権限、既知の制限
- [`Server`](../../../Server/README.md) — `--hosting gamelift` / `gamelift-managed`、`--stop-event`
- [`Editor/Windows/Project`](../../Windows/Project/README.md) — `GameLiftWindow`
