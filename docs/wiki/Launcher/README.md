# Launcher — 配布版のインストールと更新

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Launcher/`](../../../src/Launcher/) |
| 層 | 実行ファイル（`MyEngineLauncher.exe`） |
| 関連する仕様 | [ADR-037](../../adr/ADR-037-release-launcher.md)、[docs/release.md](../../release.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

GitHub Releases から版ごとの zip を取得し、版ごとのフォルダに入れる。インストール済みの版の一覧、起動、依存の導入、削除、自分自身の更新も受け持つ。
動いている exe は自分を上書きできないので、エディタは新しい版の確認だけを行い、入れ替えは Launcher が行う（ADR-037 D4）。

版の比較、Release JSON の解析、置き場と `install.json`、HTTP、SHA-256、zip 展開は Engine 層にある（[Engine/Update](../Engine/Engine/Update/README.md)、[Platform](../Engine/Platform/README.md)）。Launcher は Editor 層に依存しない。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`LauncherMain.cpp`](../../../src/Launcher/LauncherMain.cpp) | `wWinMain`。引数、単一起動の印、窓と描画ループ |
| [`InstallService.h`](../../../src/Launcher/InstallService.h) / [`.cpp`](../../../src/Launcher/InstallService.cpp) | インストール、削除、残骸の片付け、ワーカー `LauncherJob` |
| [`LauncherSelf.h`](../../../src/Launcher/LauncherSelf.h) / [`.cpp`](../../../src/Launcher/LauncherSelf.cpp) | 自分の配置、自己更新、`Setup.ps1` の起動 |
| [`LauncherUi.h`](../../../src/Launcher/LauncherUi.h) / [`.cpp`](../../../src/Launcher/LauncherUi.cpp) | ImGui の画面と `--update` の流れ |
| [`LauncherSelfTest.h`](../../../src/Launcher/LauncherSelfTest.h) / [`.cpp`](../../../src/Launcher/LauncherSelfTest.cpp) | `MyEngineLauncher.exe --selftest` |

## 3. 全体図

```mermaid
flowchart LR
    Src["取得元<br>GitHub Releases か<br>ローカルフォルダ"] --> Job["LauncherJob<br>ワーカースレッド"]
    UI["LauncherUi<br>メインスレッド"] -->|"Start と Cancel"| Job
    Job -->|"進捗と結果"| UI
    Job --> Inst["InstallRelease<br>UninstallEngine"]
    Job --> Self["DownloadLauncherUpdate"]
    Inst --> Dirs["版のフォルダ<br>install.json"]
    UI --> Apply["ApplyLauncherUpdate"]
    UI --> Editor["LaunchInstalledEditor"]
    UI --> Setup["RunSetupScript"]
```

## 4. 起動（`LauncherMain.cpp`）

| 引数 | 意味 |
|---|---|
| `--selftest` | 自己テストを英語で回して終了（成功 0、失敗 1） |
| `--update` | エディタの「更新して再起動」から来た |
| `--launch-project <p>` | 更新後に開くプロジェクト |
| `--include-prerelease` | プレリリースも見る |
| `--release-source <dir>` | 取得元をローカルフォルダにする |
| `--install-root <dir>` | 置き場のルートを差し替える |
| `--lang <ja|en>` | 表示言語 |
| `--warp` | WARP で描画する |
| `--frames N` / `--screenshot <png>` | 検証用。N Frame で終了し、画面を保存する |

言語は、指定がなければ `%LOCALAPPDATA%\MyEngine\editor_global.json` の `uiLanguage` を読む。Editor 層に依存せず、このキーだけを直接読む。

起動の順序は次のとおり。

```mermaid
flowchart TD
    A["引数解析と言語"] --> B["名前付き mutex<br>Local の MyEngineLauncher"]
    B --> C{"最初の Launcher か"}
    C -->|"はい"| D["CleanupStaleInstallWork<br>CleanupOldLauncherFiles<br>RecordLauncherLocation"]
    C -->|"いいえ"| E["片付けを飛ばす"]
    D --> F["窓と D3D11 と ImGui"]
    E --> F
    F --> G["LauncherBegin"]
    G --> H["毎 Frame<br>LauncherTick と DrawLauncherUi"]
```

2 つ目の Launcher が片付けを飛ばすのは、相手が展開中の staging を消さないためである。
窓の大きさは 820 x 560。最小化中は描画せず 10 ms 眠る。

## 5. 主要な型

### 5.1 `LauncherOptions` と `LauncherState`

`LauncherOptions` は `source`（`ReleaseSource`）、`includePrerelease`、`root`、`updateMode`、`launchProject` を持つ。

| `LauncherState` のメンバー | 意味 |
|---|---|
| `job` | ワーカー |
| `checkDone` / `latest` | 最新版の確認結果 |
| `installed` | インストール済みの版（`InstalledEngine` の列、新しい順） |
| `message` / `messageIsError` | 直近の結果の表示 |
| `deleteTarget` / `deleteLabel` | 削除確認の対象 |
| `updateFlowDone` | `--update` の自動処理が終わったか |
| `inStartMenu` | false の間だけ登録ボタンを出す |

### 5.2 `InstallOutcome`

`ok`、`cancelled`、`alreadyInstalled`、`error`、`installDir`、`version`（`v` を外した表記）。
自己更新では、`installDir` に落とした `.new.exe` のパスが入る。

### 5.3 `LauncherJob`

確認、インストール、削除、自己更新のどれか 1 つを 1 本のスレッドで回す。画面を止めないためである。

| メンバー | 型 | 意味 |
|---|---|---|
| `thread_` | `std::thread` | ワーカー |
| `running_` / `cancel_` | `std::atomic<bool>` | 実行中と取り消し要求 |
| `mutex_` | `std::mutex` | 下の値を守る |
| `kind_` / `stage_` / `done_` / `total_` | | 種類と進捗 |
| `hasCheck_` / `check_` | | 確認の結果 |
| `hasInstall_` / `install_` | | インストール、削除、自己更新の結果 |

- `Launch` は実行中なら何もしない。画面側がボタンを無効にしている。
- 結果は `TakeCheckResult` / `TakeInstallResult` で 1 回だけ受け取る。
- デストラクタは `Cancel` してから `join` する。

## 6. インストール（`InstallRelease`）

引数は取得元、Release、`root`、置き場 `enginesDir`、進捗コールバック、取り消しフラグである。

```mermaid
flowchart TD
    A{"版のフォルダに<br>install.json があるか"} -->|"ある"| Z["alreadyInstalled で成功"]
    A -->|"ない"| B{"同名フォルダだけあるか"}
    B -->|"ある"| X["失敗。消さない"]
    B -->|"ない"| C["sha256 の asset を取得して解析"]
    C --> D["Downloads へ<br>名前に PID を付けた .part を取得"]
    D --> E["https なら印を付けてスキャン"]
    E --> F["SHA-256 を照合"]
    F --> G["版.staging-PID へ展開"]
    G --> H["Zone.Identifier を全ファイルへ"]
    H --> I["Editor.exe の存在確認"]
    I --> J["install.json を書く"]
    J --> K["版のフォルダへ rename"]
```

設計上の要点:

- **小さい `.sha256` を先に取る。** 取れないなら大きな zip を落とす意味がない。
- **置き場を作れなければ、ダウンロード前に止める。** Program Files などを選んだ場合に当たる。
- **失敗や取り消しでは `.part` と staging を消し、既存の版と版のフォルダには触れない。** ローカルの `fail` ラムダが一括で行う。
- **rename が失敗したら `install.json` を読み直す。** 別の Launcher が同じ版を先に入れ終えた場合は、成功（`alreadyInstalled`）にする。
- **公開は rename 1 回。** 途中の状態が版のフォルダとして見えることはない。
- **インターネット由来の印。** https の場合は `MarkAndScanDownload` を通し、展開した全ファイルへ印を引き継ぐ。印のない exe を書いて起動すると、振る舞い検知に防御の回避と見なされる（ADR-037 D9）。`file` の取得元（検証用）には付けない。

zip のエントリ名の検査（zip slip 対策）は `ExtractZip` が持つ。

## 7. 削除と片付け

### `UninstallEngine`

`install.json` がないフォルダは拒否する。まず `<版>.deleting-<PID>` へ rename し、成功してから `remove_all` する。
エディタが動いていると rename が失敗するので、1 ファイルも消さずに止まる。
rename 後の削除に失敗した分は警告し、次回起動で片付ける。

### `CleanupStaleInstallWork`

`KnownEnginesDirs` のすべてを走査し、`IsInstallWorkFolderName` に当たるフォルダと、`Downloads` の `.part` を消す。最初の Launcher だけが呼ぶ。

### `LaunchInstalledEditor`

版のフォルダの `Editor.exe` を `ShellExecuteW` で起動する。プロジェクトがあれば `--project` を付け、作業フォルダをプロジェクトにする。

## 8. 自分の配置と更新（`LauncherSelf`）

Launcher は起動時に自分を複製しない。置かれた場所を `RecordLauncherLocation` で記録するだけである（ADR-037 D7）。

| 関数 | 処理 |
|---|---|
| `AddLauncherToStartMenu` | ボタンを押したときだけ。`<root>\Launcher\` へ自分を写し（置いてある方が新しければ写さない）、`launcher.json` に版を書き、ショートカット `MyEngine Launcher.lnk` を作る |
| `LauncherUpdateAvailable` | Release の版が現在より新しく、exe と `.sha256` の asset があるか |
| `DownloadLauncherUpdate` | `MyEngineLauncher.new.exe` へ落とし、印とスキャン、SHA-256 照合。失敗したら消す |
| `ApplyLauncherUpdate` | 現在の exe を `.old.exe` へ移し、`.new.exe` を元の名前へ移す。2 段目が失敗したら戻す。指定すれば新しい exe を起動する |
| `CleanupOldLauncherFiles` | 次の起動で `.old.exe` と `.new.exe` を消す |

実行中の exe は削除できないが rename はできる。この性質を使って入れ替える。

`RunSetupScript` は、版のフォルダの `Setup.ps1` を `powershell.exe`（5.1）で別窓に表示して実行する。
引数は `-NoExit -NoProfile -ExecutionPolicy Bypass -File <script> -NoLaunch`。
スクリプトの本文に `$NoUnblock` があるときだけ `-NoUnblock` を足す（0.86 の `Setup.ps1` はこの引数を知らない）。

## 9. 画面と `--update` の流れ（`LauncherUi.cpp`）

画面は上から、題名と版、最新版、進捗、結果、インストール済み一覧の順である。
一覧の各行には、起動、`Setup.ps1` の実行、フォルダを開く、削除のボタンがある。取り消しボタンはインストール中だけ出る。

インストールボタンを押すと、毎回フォルダ選択を出す（ADR-037 D11）。`StartInstallTo` は、版の中のフォルダを拒否し、`RememberEnginesDir` で置き場を記録できたときだけ始める。記録できないと、入れた版が一覧に出ないためである。

```mermaid
sequenceDiagram
    participant E as エディタ
    participant U as LauncherTick
    participant J as LauncherJob
    E->>U: --update --launch-project で起動
    U->>J: StartCheck
    J-->>U: 確認結果
    alt 最新版が未インストール
        U->>J: 前回の置き場へ StartInstall
        J-->>U: InstallOutcome
        U->>U: FinishUpdateFlow でエディタを起動して終了
    else 最新版が入っている
        U->>U: FinishUpdateFlow
    else 確認に失敗
        U->>U: 理由を出して画面に残る
    end
```

`LauncherTick` は、この機械で初めて版を入れた場合（`installed` が空だった場合）に `RunSetupScript` も実行する。`--update` のときは実行しない。
自己更新が成功すると `ApplyLauncherUpdate` が新しい Launcher を起動し、`LauncherTick` は false を返して古い方を終わらせる。

`Tr()` の結果を書式として直接使わないために、`Format1` が `snprintf` で整形する（規則 10）。

## 10. 前提と落とし穴

- **自分を自動で複製したり、印を外したりしない。** 0.86 は Windows Defender に止められた（ADR-037 D7、D9）。
- **asset 名は契約である。** `MyEngine-<版>-win64.zip` とその `.sha256`、`MyEngineLauncher.exe` とその `.sha256`。`EngineRelease.h`、`release.yml`、`make_dist.ps1` で揃える（D2）。
- **`install.json` のないフォルダは消さない。** 手で置かれたものかもしれない。
- **Launcher の版は `kEngineVersion`。** 自己更新の判定もこの値と比較する。
- **ワーカーと画面の受け渡しは `mutex_` を通す。** `LauncherState` はメインスレッドだけが触る。
- **このフォルダの処理は sim に関係しない。** 実時間とネットワークを使ってよい。

## 11. テスト

`MyEngineLauncher.exe --selftest` は、ローカルの取得元と一時フォルダを使い、ネットワークに出ない。`release.yml` が実行する。

| 対象 | 固定している性質 |
|---|---|
| インストール | 成功、進捗の報告、`install.json`、残骸がない、同じ版の再実行は何もしない、複数版の並び順 |
| 失敗 | SHA-256 不一致、中身の欠け、zip slip、取り消し、印のない同名フォルダを消さない |
| 削除 | 使用中の版はそのまま残る、管理外のフォルダは拒否、片付けは残骸だけを消す |
| 置き場 | 選んだフォルダへの導入と一覧への反映、版の新旧の比較、版の中の判定 |
| 自己更新 | 記録がないときは空、新しい Launcher の検出、入れ替え、`.old.exe` の片付け、SHA 不一致の拒否 |
| 印 | 無害なダウンロードがスキャンを通り `ZoneId=3` が付く |

エディタ側の更新確認は `Editor.exe --selftest` の `update` と `editorupdate` が検査する。

## 12. 関連

- [ADR-037](../../adr/ADR-037-release-launcher.md)、[docs/release.md](../../release.md)
- [Engine/Update](../Engine/Engine/Update/README.md)
