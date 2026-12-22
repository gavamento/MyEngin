# Editor/Tools — `VisualStudioLauncher`

| 項目 | 内容 |
|---|---|
| 対象ソース | [`VisualStudioLauncher.h`](../../../../src/Editor/Tools/VisualStudioLauncher.h)、[`VisualStudioLauncher.cpp`](../../../../src/Editor/Tools/VisualStudioLauncher.cpp) |
| 層 | Editor (Win32 と COM) |
| 確認したコミット | `2863e97` |

このページは [README.md](README.md) の一部である。

## 1. 役割

スクリプトを「ソリューションのコンテキストで」Visual Studio に開かせ、指定行へ移動する。
あわせて `vswhere` の実行を公開する。統合ターミナルの [VS 開発者環境の取得](Terminal/起動環境.md) も使う。
ソリューションの生成と、外部エディタ設定による分岐は `OpenScriptInIde` ([`AssetOps.cpp`](../../../../src/Editor/Asset/AssetOps.cpp)) が持つ。

## 2. 公開するもの

| 名前 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `RunVswhere(property)` | `%ProgramFiles(x86)%` の `vswhere.exe` を `-latest -prerelease -utf8 -property` で同期実行し、1 行目を返す。パスが存在しなければ空 | 下の 2 関数 |
| `FindLatestDevenv()` | `productPath` を取り、関数内 `static` に保持する | `OpenScriptInIde`、`Open` |
| `FindLatestVsInstallPath()` | `installationPath` を取る。キャッシュしない | `FetchTerminalVsDevEnvironment` |
| `VisualStudioLauncher::Open(solution, file, line)` | 起動中の VS を探して開かせる。無ければ起動して待つ | `OpenScriptInIde` |
| `VisualStudioLauncher::Poll()` | 起動待ちがあれば 1 秒ごとに状態を調べる | `EditorApp` (毎 Frame) |

`VisualStudioLauncher` の状態は `std::optional<PendingOpen> pending_` だけである。

| `PendingOpen` のメンバー | 意味 |
|---|---|
| `solution`、`file`、`line` | 開く対象 |
| `pid` | 起動した `devenv` |
| `deadlineMs`、`nextPollMs` | `GetTickCount64` 基準の期限と次の問い合わせ時刻 |
| `lastProjectCount`、`stablePolls` | 読み込みが落ち着いたかの判定に使う |

定数は次のとおり。

| 定数 | 値 |
|---|---|
| `kPollIntervalMs` | 1000 ミリ秒 |
| `kStablePollsBeforeOpen` | 2 回 |
| `kLaunchTimeoutMs` | 180000 ミリ秒 |
| `kVswhereTimeoutMs` | 10000 ミリ秒 |

## 3. 処理の流れ

```mermaid
flowchart TD
    A["Open"] --> B{"同じソリューションの起動待ち中"}
    B -->|"はい"| C["file と line を差し替える"]
    B -->|"いいえ"| D["FindDte で ROT を列挙"]
    D -->|"Found"| E["OpenInRunningDte"]
    D -->|"Busy"| F["WARN を出して開かない"]
    E -->|"失敗"| F
    D -->|"NotFound"| G["devenv をソリューションだけで起動"]
    G --> H["pending_ に記録"]
    H --> I["Poll: プロジェクト数が 2 回続けて不変"]
    I --> E
```

- `FindDte` は ROT (Running Object Table) から表示名が `!VisualStudio.DTE.` で始まる項目を調べ、`Solution.FullName` が一致する VS を返す。パスは `lexically_normal` の後、大文字小文字を無視して比べる。
- 応答を拒否した VS (`RPC_E_CALL_REJECTED` / `RPC_E_SERVERCALL_RETRYLATER`) があり、一致が見つからなければ `Busy` を返す。同じソリューションの VS を 2 つ起動しないためである。
- `OpenInRunningDte` は `ItemOperations.OpenFile` を呼び、`line > 0` なら `Edit.GoTo` を実行する。行移動の失敗は無視する。`AllowSetForegroundWindow` を呼んでから `MainWindow.Activate` を呼ぶ。
- COM は遅延バインド (`IDispatch`) で呼ぶ。`ScopedComInit` が呼び出しのたびに初期化する。
- `Poll` は、起動した `devenv` が終了していたら待つのをやめる。期限を過ぎたら WARN を出してやめる。

## 4. 前提と落とし穴

- ★起動引数でファイルを渡さない。プロジェクトの読み込みより先に開いたファイルは「その他のファイル」扱いになり、IntelliSense と行移動が効かない (ヘッダのコメント。実機で確認とある)。
- `RunVswhere` は 100 ミリ秒前後かかる同期処理である。UI スレッドから繰り返し呼ばない。
- ★`RunVswhere` は `ReadFile` が EOF を返すまで読んでから `WaitForSingleObject` を呼ぶ。そのため `kVswhereTimeoutMs` は、`vswhere` が出力を閉じないまま止まった場合の上限にはならない。
- DTE の呼び出しは同期のプロセス間 COM 呼び出しである。
- このクラスの回帰テストは `Editor/Tools` 直下には無い。

## 5. 関連

- [README.md](README.md)
- [Terminal/起動環境.md](Terminal/起動環境.md)
