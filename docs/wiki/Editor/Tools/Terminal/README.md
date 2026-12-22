# Editor/Tools/Terminal — 統合ターミナル

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Tools/Terminal/`](../../../../../src/Editor/Tools/Terminal/) |
| 層 | Editor |
| 関連する仕様 | [ADR-041](../../../../adr/ADR-041-integrated-terminal.md)、[test_checklists.md](../../../../test_checklists.md) の M106 |
| 確認したコミット | `2863e97` |

## 1. 役割

エディタの中で PowerShell や cmd などの対話型 CLI を動かすための下回りである。
子プロセスは ConPTY (Windows の疑似コンソール) で動かす。出力の VT シーケンスは同梱の libvterm 0.3.3 で解釈する。
このフォルダは画面のモデルと子プロセスの管理までを持つ。ImGui での描画と入力の受け取りは [`TerminalWindow`](../../../../../src/Editor/Windows/Project/TerminalWindow.cpp) が持つ ([Editor/Windows](../../Windows/README.md))。

シミュレーション、リプレイ、SimSnapshot、ABI、シーン形式には触れない。決定性の契約の外である。
`Engine`、`Runtime`、`GameLogic`、`Shared`、`Server` から include することは [`check_rules.ps1`](../../../../../tools/check_rules.ps1) の規則 21 が禁じる。

### ページの構成

| ページ | 内容 |
|---|---|
| このページ | 全体像、構成ファイル、毎 Frame の流れ、前提、テスト |
| [セッションとConPTY.md](セッションとConPTY.md) | `TerminalSession`、`TerminalHost`、ConPTY の実装、`TerminalByteQueue` |
| [画面と入力.md](画面と入力.md) | `TerminalScreen`、キー入力と貼付、描画と選択の純関数 |
| [起動環境.md](起動環境.md) | シェルの解決、環境ブロック、VS 開発者環境 |

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`TerminalByteQueue.h`](../../../../../src/Editor/Tools/Terminal/TerminalByteQueue.h) / [`.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalByteQueue.cpp) | 読み取りスレッドから UI スレッドへ渡すバイトのキュー |
| [`TerminalHost.h`](../../../../../src/Editor/Tools/Terminal/TerminalHost.h) | 子プロセスの抽象インターフェースと起動指定 |
| [`TerminalConPtyHost.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalConPtyHost.cpp) | `TerminalHost` の ConPTY 実装 (Win32) |
| [`TerminalSession.h`](../../../../../src/Editor/Tools/Terminal/TerminalSession.h) / [`.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalSession.cpp) | 画面とホストを束ねる 1 セッション |
| [`TerminalScreen.h`](../../../../../src/Editor/Tools/Terminal/TerminalScreen.h) / [`.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalScreen.cpp) | libvterm を持つ画面モデルとスクロールバック |
| [`TerminalInput.h`](../../../../../src/Editor/Tools/Terminal/TerminalInput.h) / [`.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalInput.cpp) | キーと貼付を VT バイト列にする |
| [`TerminalLayout.h`](../../../../../src/Editor/Tools/Terminal/TerminalLayout.h) / [`.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalLayout.cpp) | 描画ラン、選択、寸法、スクロール、キー振り分けの純関数 |
| [`TerminalEnvironment.h`](../../../../../src/Editor/Tools/Terminal/TerminalEnvironment.h) / [`.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalEnvironment.cpp) | Windows の環境ブロックの組み立て |
| [`TerminalShellResolve.h`](../../../../../src/Editor/Tools/Terminal/TerminalShellResolve.h) / [`.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalShellResolve.cpp) | 起動するシェルの決定 |
| [`TerminalVsEnv.h`](../../../../../src/Editor/Tools/Terminal/TerminalVsEnv.h) / [`.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalVsEnv.cpp) | `set` 出力の解析、差分、非同期ローダー、起動環境の組み立て |
| [`TerminalVsEnvWin32.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalVsEnvWin32.cpp) | VS 環境の取得、親環境の列挙、エディタの識別 (Win32) |
| [`TerminalCoreSelfTest.h`](../../../../../src/Editor/Tools/Terminal/TerminalCoreSelfTest.h) / [`.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalCoreSelfTest.cpp) | 画面、キー、シェル解決、環境の回帰テスト |
| [`TerminalSessionSelfTest.h`](../../../../../src/Editor/Tools/Terminal/TerminalSessionSelfTest.h) / [`.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalSessionSelfTest.cpp) | キュー、セッション、実 ConPTY の回帰テスト |
| [`TerminalLayoutSelfTest.h`](../../../../../src/Editor/Tools/Terminal/TerminalLayoutSelfTest.h) / [`.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalLayoutSelfTest.cpp) | 窓の純関数の回帰テスト |
| [`TerminalVsEnvSelfTest.h`](../../../../../src/Editor/Tools/Terminal/TerminalVsEnvSelfTest.h) / [`.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalVsEnvSelfTest.cpp) | VS 環境の解析・差分・ローダーの回帰テスト |

`Windows.h` を include するのは `TerminalConPtyHost.cpp` と `TerminalVsEnvWin32.cpp` だけである。

## 3. 全体図

```mermaid
flowchart LR
    WIN["TerminalWindow"] --> SES["TerminalSession"]
    WIN --> LAY["TerminalLayout 純関数"]
    WIN --> VSL["TerminalVsEnvLoader"]
    WIN --> SHR["ResolveTerminalShell"]
    SES --> SCR["TerminalScreen (libvterm)"]
    SES --> INP["TerminalInput"]
    SES --> HOST["TerminalHost"]
    HOST --> PTY["ConPtyTerminalHost"]
    PTY --> Q["TerminalByteQueue"]
    PTY --> CHILD["シェルのプロセス"]
    LAY --> SCR
```

## 4. 処理の流れ

[`EditorApp.cpp`](../../../../../src/Editor/App/EditorApp.cpp) は毎 Frame、`terminal_.Pump()`、`terminal_.OnImGui(...)` の順に呼ぶ。
`Pump` は窓が閉じていてもタブが隠れていても呼ぶ。呼ばないと出力キューが満杯になり、子が書き込みで止まる。

```mermaid
sequenceDiagram
    participant W as "TerminalWindow"
    participant S as "TerminalSession"
    participant H as "ConPtyTerminalHost"
    participant V as "TerminalScreen"
    W->>S: Pump
    S->>H: ReadOutput (最大 256 KiB)
    S->>V: Feed
    V-->>S: TakeOutput (DA などの応答)
    S->>H: Write
    S->>H: PollExit
    W->>V: GetCell / GetCursor (表示中のみ)
    W->>S: SendKey / SendChar / SendPaste
```

シェルは、パネルが最初に描かれたときに起動する (遅延起動)。VS 開発者環境を読む設定なら、読み込みが終わるか 30 秒で時間切れになるまで起動を保留する。
窓を閉じてもセッションは残る。エディタの終了時は `Shutdown` でセッションを破棄し、子孫ごと終わらせる。
`TerminalWindow` の「再起動」は `session_` を破棄して作り直す。`TerminalSession::Restart` は使っていない (呼んでいるのは SelfTest)。

## 5. 前提と落とし穴

- スレッドは 3 種類ある。UI スレッド、ConPTY の読み取りスレッド、VS 環境を読むワーカースレッドである。libvterm と画面モデルは UI スレッドだけが触る。読み取りスレッドはバイトをキューへ積むだけである。
- ★`ClosePseudoConsole` は出力が読まれるまで返らないことがある。閉じる前にキューを `Unbounded` か `Discard` にする。
- 端末の出力には任意の制御列が含まれる。貼付本文は必ず `SanitizeTerminalPaste` を通す。
- DECSET 2026 (同期出力) は libvterm 0.3.3 が無視する。マウスレポート、OSC 8 のクリック、インライン IME 変換は対象外である (ADR-041)。

## 6. テスト

| スイート名 | 層 | 関数 | 固定している性質 |
|---|---|---|---|
| `terminalcore` | Fast | `RunTerminalCoreSelfTest` | UTF-8 と全角、途中で切れた列、色と属性、代替画面、スクロールバック上限、リサイズ、大量出力、キー→VT、貼付の消毒、シェル解決の順と引用、環境ブロックの並びと重複 |
| `terminalsession` | Fast | `RunTerminalSessionSelfTest` | キューの背圧とモード、偽ホストでのセッションの状態遷移、1 回の投入上限、応答の返送、再起動、起動失敗 |
| `terminalconpty` | Full | `RunTerminalConPtySelfTest` | 実 ConPTY での `cmd /c echo`、リサイズ、入力、再起動、終了コード 7、API が無い場合の `Unsupported` |
| `terminalwindow` | Fast | `RunTerminalLayoutSelfTest` | 設定値のクランプ、描画ラン、選択の文字列、ピクセルとセルの変換、スクロール、出力への追従、Ctrl キーの振り分け |
| `terminalvsenv` | Fast | `RunTerminalVsEnvSelfTest` | `set` 出力の解析 (目印、隠し変数、日本語)、差分と適用、起動環境、ローダーの結果・時間切れ・破棄 |

[test_checklists.md](../../../../test_checklists.md) の M106 では、Windows での実機確認が未実施の項目が残っている。

## 7. 仕様・文書との食い違い

- ADR-041 の状態欄は「M106a〜e」が実装済みと書く。実装には、AI 変更追跡との紐付け (`TerminalIdBelongsToEditor` を [`AiChangesWindow.cpp`](../../../../../src/Editor/Windows/Project/AiChangesWindow.cpp) が使う) も入っている。test_checklists.md はこれを M106f と呼ぶ。
- test_checklists.md は `external\libvterm\VERSIONS.md` を参照する。実際の版の記録は [`external/VERSIONS.md`](../../../../../external/VERSIONS.md) にある。

## 8. 関連

- [Editor/Tools](../README.md)
- [VisualStudioLauncher.md](../VisualStudioLauncher.md)
