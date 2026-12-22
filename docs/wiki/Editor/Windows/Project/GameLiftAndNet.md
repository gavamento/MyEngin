# GameLiftWindow と NetWindow

| 項目 | 内容 |
|---|---|
| 対象ソース | `GameLiftWindow.h` / `.cpp`、`NetWindow.h` / `.cpp` |
| 層 | Editor |
| 関連する仕様 | `engine_spec.md` §11.5、ADR-022 |
| 確認したコミット | `2863e97` |

## 1. 役割

`GameLiftWindow` は GameLift Anywhere の準備、サーバの起動、参加、片付けを操作する。手順の判断は `GameLiftFlow`（[Tools](../../Tools/README.md)）が行う。
`NetWindow` は通信の状態を表示し、接続用のもう 1 つのエディタを起動する。

## 2. 構成ファイル

上記の 4 ファイル。[親ページ](README.md)

## 3. 全体図

```mermaid
flowchart LR
    GW["GameLiftWindow"] --> FL["GameLiftFlow"]
    FL --> AWS["aws CLI の実行器"]
    FL --> SV["Server.exe / Runtime.exe"]
    NW["NetWindow"] --> INFO["EngineContext の net<br>NetRuntimeInfo"]
    NW -->|"ShellExecuteW"| ED["接続するエディタ"]
```

## 4. 主要な型

| 型 | メンバー | 意味 |
|---|---|---|
| `GameLiftWindow` | `ownedRunner_`, `ownedHost_`, `runner_`, `host_` | 実物の実行器。試験は `Bind` の前に `UseBackends` で差し替える |
| `GameLiftWindow` | `flow_`, `settings_`, `saveSettings_` | 手順と設定 |
| `GameLiftWindow` | `region_`, `suffix_`, `fleetName_`, `computeName_`, `ipAddress_` | 入力欄のバッファ |
| `NetWindow` | `hostPort_`, `playerSessionId_` | 接続先（既定 `127.0.0.1:7777`） |
| `NetWindow` | `launchResult_` | 0 は未実行、1 は起動、-1 は失敗 |

## 5. 主要な関数

| 関数 | 内容 |
|---|---|
| `GameLiftWindow::Pump` | 環境を渡して `flow_->Tick` を毎フレーム呼ぶ |
| `GameLiftWindow::Shutdown` | `flow_->Shutdown`。`Server.exe` を止める |
| `SyncTextBuffer` | 設定が外から変わったとき入力欄を合わせる |
| `NetWindow::BuildConnectArgs` | `--project`、`--net-connect`、`--autoplay` などの引数を作る |

## 6. 処理の流れ

```mermaid
flowchart TD
    O["窓を初めて開く"] --> C["状態を確認<br>開くまで aws に触らない"]
    C --> P["準備<br>確認ダイアログ"]
    P --> S["サーバ起動"]
    S --> J["参加"]
    J --> T["停止"]
    T --> D["片付け<br>確認ダイアログ"]
```

ボタンが無効なときは理由を表示する（実行中の理由を除く）。確認ダイアログは中止側に初期フォーカスを置き、Esc は拒否になる。aws CLI の版が 2 より古いと使えない。
タブは Anywhere と EC2 で、EC2 は未実装の表示だけである。窓の大きさは 640×720、下段のログの高さは 120。

`NetWindow` は、役割、接続の状態、ロールバックの統計、ハッシュ、desync を表示する。

## 7. アルゴリズム解説

手順の状態機械は `GameLiftFlow` にある。窓は `FlowAction`（`Prepare`, `StartServer`, `Join`, `StopServer`, `Cleanup`）のボタンと、`BlockReason` の文章化を担当する。

## 8. 前提と落とし穴

- 認証トークンは引数ではなく環境変数 `MYE_GAMELIFT_AUTH_TOKEN` で渡す（`GameLiftFlow.h`）。
- エディタ終了時は `EditorApp::OnShutdown` が `GameLiftWindow::Shutdown` を呼び、サーバを止める。
- `NetWindow` は `EngineContext` の `net`（POD）だけを読む。`BuildConnectArgs` は空白以下の文字、`"`、0x7F を含む値を拒否する。

## 9. テスト

`Tools/GameLift/GameLiftFlowSelfTest.cpp`（スイート `gameliftflow`）が手順と `SyncTextBuffer` を確かめる。`NetWindow` を直接使う SelfTest は見つからなかった。

## 10. 関連

[Tools](../../Tools/README.md) / [Server](../../../Server/README.md)
