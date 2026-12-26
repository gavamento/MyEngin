# AwsCli — 引数の組み立てと応答の解析

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AwsCliCommands.h`](../../../../../src/Editor/Tools/GameLift/AwsCliCommands.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/AwsCliCommands.cpp)、[`AwsCliParse.h`](../../../../../src/Editor/Tools/GameLift/AwsCliParse.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/AwsCliParse.cpp) |
| 層 | Editor |
| 確認したコミット | `2863e97` |

[README.md](README.md) に戻る。

## 1. 役割

`aws` CLI の 1 回の呼び出しを表す `AwsCall` を作り、応答を構造体へ直す。どちらもほぼ純関数で、プロセスを起こさない（`FindAwsExecutable` だけがファイルを調べる）。

| `AwsCall` のメンバー | 意味 |
|---|---|
| `args` | exe を含まない引数の配列 |
| `label` | UI に出してよい名前（例 `gamelift describe-compute`）。値や秘密を含まない |
| `secret` | 出力にトークンを含むか |

## 2. 全体図

```mermaid
flowchart LR
    I["利用者の入力と AWS の ID"] --> V{"IsValid 系の検査"}
    V -->|"不正"| N["false を返し out を変えない"]
    V -->|"正しい"| C["AwsCall を作る"]
    C --> P["プロセス実行"]
    P --> O["終了コードと stderr"]
    O --> CL["ClassifyAwsFailure"]
    P --> J["stdout"]
    J --> PA["Parse 系"]
```

## 3. 入力検査

利用者が入れる値は、引数にする前に検査する。どの文字列も先頭は ASCII の英数である。`-` 始まりを許すと CLI のオプションとして解釈されるためである。検査を通った値だけを `Widen`（ASCII の 1 文字ずつの変換）へ渡す。

| 関数 | 英数以外に許す文字 | 長さ・範囲 |
|---|---|---|
| `IsValidLocationSuffix` | `-` | 1〜57 文字（`custom-` を足して 64 以内）。`custom-` 始まりは拒否 |
| `IsValidComputeName` | `-` | 1〜64 文字 |
| `IsValidFleetName` / `IsValidBuildName` / `IsValidBuildVersion` / `IsValidPlayerId` | `-` `_` `.` | 1〜64 文字 |
| `IsValidInstanceType` | `-` `_` `.` | 1〜32 文字 |
| `IsValidResourceId` | `-` `_` `.` `:` `/` | 1〜512 文字（ゲームセッション ID は ARN で長い） |
| `IsValidRegion` | `-` | 3〜30 文字。小文字始まり、小文字と数字と `-` |
| `IsValidIpv4` | — | 4 つの 0〜255。先頭ゼロは拒否 |
| `IsValidPort` / `IsValidMaxPlayers` | — | 1〜65535 / 1〜4 |

コンピュート名とロケーション接尾辞が `_` と `.` を通さないのは、AWS の `register-compute` / `create-location` がこれらを拒むためである（spec.md D14）。`custom-` はエディタが付ける。手入力で二重に付けた失敗が実疎通で起きたためである（spec.md D15）。

`IsValidResourceId` は、AWS が返した値（フリート ID、SDK エンドポイント、接続先ホスト、player session ID）を次の引数に使う前の検査にも使う。

## 4. argv の組み立て

gamelift の呼び出しは `MakeGameLiftCall` が共通の形を作る。

```text
gamelift <op> <引数...> --output json --no-cli-pager --region <region>
```

利用者の CLI 設定（出力形式、ページャ）に結果が左右されないように、常に明示する。`sts` はリージョンが空なら `--region` を省く。

| 関数 | CLI の操作 | 窓の手順で使うか |
|---|---|---|
| `AwsVersionCall` / `AwsConfigureGetRegionCall` / `AwsStsGetCallerIdentityCall` | 状態確認 | 使う |
| `GameLiftListCustomLocationsCall` / `GameLiftCreateLocationCall` / `GameLiftDeleteLocationCall` | ロケーション | 使う |
| `GameLiftCreateAnywhereFleetCall` / `GameLiftDeleteFleetCall` / `GameLiftDescribeFleetAttributesCall` | フリート | 使う |
| `GameLiftRegisterComputeCall` / `GameLiftDeregisterComputeCall` / `GameLiftDescribeComputeCall` / `GameLiftGetComputeAuthTokenCall` | コンピュート | 使う |
| `GameLiftCreateGameSessionCall` / `GameLiftDescribeGameSessionsCall` / `GameLiftCreatePlayerSessionCall` | セッション | 使う |
| `GameLiftCreateFleetFromJsonCall` / `GameLiftDescribeFleetCapacityCall` / `GameLiftDescribeFleetEventsCall` / `GameLiftUpdateFleetCapacityCall` | EC2 フリート | 使わない（EC2 用） |
| `GameLiftUploadBuildCall` / `GameLiftDescribeBuildCall` / `GameLiftDeleteBuildCall` | ビルド | 使わない（EC2 用） |

- `GameLiftUploadBuildCall` は OS を `WINDOWS_2022`、サーバ SDK を `5.6.0` に固定する。
- `GameLiftUpdateFleetCapacityCall` は台数を 0 か 1 だけに制限する。
- `GameLiftCreateFleetFromJsonCall` は `--cli-input-json file://<path>` を使う。構造のある要求は shorthand だと `\` や `,` が壊れやすいためである（spec.md D14）。

`aws.exe` の候補は、指定パス → `SearchPathW` の結果 → `C:\Program Files\Amazon\AWSCLIV2\aws.exe` の順で、最初に実在するファイルを使う。

## 5. エラー分類

`ClassifyAwsFailure(exitCode, stderrText)` は `AwsError`（`kind`、`code`、`operation`、`message`）を返す。終了コード 0 は常に `None` である。

```mermaid
flowchart TD
    A{"exitCode == 0"} -->|"yes"| N["None"]
    A -->|"no"| B{"An error occurred (Code) がある"}
    B -->|"yes"| C["コード名から分類"]
    B -->|"no"| D{"資格情報の定型文"}
    D -->|"yes"| E["Credentials"]
    D -->|"no"| F{"region 未指定の文"}
    F -->|"yes"| G["NoRegion"]
    F -->|"no"| H["Other"]
```

| `AwsErrorKind` | 条件 | 手順での扱い |
|---|---|---|
| `Credentials` | `ExpiredToken` などの 10 種のコード、または `Unable to locate credentials` などの文 | ログイン状態を `NotLoggedIn` にする |
| `NotFound` | `NotFoundException` | 準備では「作る」、片付けでは「済み」 |
| `CapacityExceeded` | `FleetCapacityExceededException` | 参加で再試行 |
| `Conflict` | `ConflictException`、`UniqueIdentifierConflictException` | ロケーション作成とコンピュート登録では成功扱い |
| `InvalidRequest` | `InvalidRequestException` | 失敗 |
| `NoRegion` / `Other` | 上記の図 | 失敗 |

定型文の照合は大文字小文字を区別しない。

## 6. 応答の解析

JSON の解析は `nlohmann::json` を例外なしで使う（`Json::parse(text, nullptr, false)`）。

- 値の型が違っても例外にせず、`Str` は空文字列、`Int` は 0 を返す。
- 必須キー（ID など）が空なら `false` と `error` を返す。
- 一覧系は、キーが無ければ空の一覧として成功にする。CLI は空の結果でキーを省くことがある。
- `describe-fleet-attributes` は消えたフリートに空配列を返す。片付けはこれを「消えた」と判定する。

テキスト応答の解析は次の 3 つである。

| 関数 | 内容 |
|---|---|
| `ParseAwsCliVersion` | `aws-cli/X.Y.Z` を含む行から版を読む |
| `ParseSingleLineText` | 空行を除いた先頭行を返す |
| `ParseUploadBuildOutput` | `\r` と `\n` で区切り、最後の `NN.NN%` と `Build ID:` を読む |

`upload-build` の進捗の形は CLI リファレンスの出力例に基づく。`plans/m107-gamelift-editor/harness.md` は、実際の出力では未確認（fixture は推測）と記録している。

`AwsComputeAuthToken::Wipe` はトークンの文字列をゼロで埋めて空にする。

`AwsFleetCapacity::Billable` は `active + pending`（課金が続く台数）を返す。窓の手順は現状これを使わない。

## 7. テスト

[`GameLiftCliSelfTest.cpp`](../../../../../src/Editor/Tools/GameLift/GameLiftCliSelfTest.cpp) の `RunGameLiftCliSelfTest`。解析の fixture は公式ドキュメントの応答例の形で、実 AWS の応答を採取したものではない。

## 8. 関連

- [子プロセス.md](子プロセス.md) — `AwsCall` を実行する側
- [GameLiftFlow.md](GameLiftFlow.md) — 呼び出し順
