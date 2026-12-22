# TerminalWindow と BrowserWindow

| 項目 | 内容 |
|---|---|
| 対象ソース | `TerminalWindow.h` / `.cpp`、`BrowserWindow.h` / `.cpp` |
| 層 | Editor |
| 関連する仕様 | `engine_spec.md` §9.3、§9.4、ADR-040、ADR-041 |
| 確認したコミット | `2863e97` |

## 1. 役割

エディタを離れずに外部の道具を使うための 2 つの窓。
`TerminalWindow` は ConPTY のシェルを libvterm の画面モデルを通して ImGui で描く。`BrowserWindow` は普段使うブラウザの窓をエディタの子窓として埋め込む。
ロジックは [Tools](../../Tools/README.md) にあり、この 2 窓は描画と操作を担当する。

## 2. 構成ファイル

上記の 4 ファイル。[親ページ](README.md)

## 3. 全体図

```mermaid
flowchart LR
    APP["EditorApp"]
    T["TerminalWindow"]
    S["TerminalSession<br>と VS 環境ローダー"]
    B["BrowserWindow"]
    H["BrowserHost"]
    EXT["ブラウザのプロセス"]
    APP -->|"Pump と OnImGui"| T
    T --> S
    APP -->|"OnImGui と ApplyToHost"| B
    B --> H
    H --> EXT
```

## 4. 主要な型

| 型 | メンバー | 意味 |
|---|---|---|
| `TerminalWindowSettings` | `shell`, `fontSize`, `scrollback`, `loadVsDevEnv` | 空の `shell` は自動検出。フォント既定 14（8〜32）、履歴既定 5000 行（100〜100000） |
| `TerminalWindow` | `session_`, `vsLoader_`, `vsEnvPending_` | シェルと、VS 開発者環境の読み込み待ち |
| `TerminalWindow` | `shellSerial_` | `MYE_TERMINAL_ID` の連番。起動のたびに増える |
| `TerminalWindow` | `grid_`, `selection_`, `viewOffset_` | 列数と行数、選択、履歴を何行戻って見ているか（0 は最下部） |
| `BrowserWindowSettings` | `id`, `customExe`, `startUrl` | 選んだ候補（`custom` は exe 指定） |
| `BrowserWindow` | `host_`, `candidates_`, `selectedId_` | 埋め込みの状態機械と検出した候補 |
| `BrowserWindow` | `panelDrawn_`, `contentRect_`, `lastHide_` | このフレームのパネル矩形と、直近に隠した理由 |

## 5. 主要な関数

| 関数 | 内容 |
|---|---|
| `TerminalWindow::Pump` | 出力を取り込む。窓を閉じていても毎フレーム呼ぶ |
| `TerminalWindow::StartSession` | シェルを解決し、親環境に VS の差分とエンジンの変数を足して ConPTY を作る |
| `TerminalWindow::DrawSurface` / `HandleKeyboard` | 画面の描画とマウス操作 / キーの送信 |
| `BrowserWindow::OnImGui` | パネルの内容矩形を記録し、起動待ち・埋め込み・隠し中を描く |
| `BrowserWindow::ApplyToHost` | 全窓の描画後に、表示の可否を判定して `BrowserHost::Update` を呼ぶ |

## 6. 処理の流れ

### ターミナル

```mermaid
flowchart TD
    A["窓を最初に表示"] --> B{"VS 環境を読むか"}
    B -->|"読む"| C["完了を待つ<br>最長 30 秒"]
    B -->|"読まない"| D["シェルを起動"]
    C --> D
    D --> E["毎フレーム Pump で出力を取り込む"]
    E --> F["セルを同じ見た目の区間にまとめて描く"]
```

起動に失敗しても毎フレームは試し直さない（`startAttempted_`）。再起動で下ろす。VS 環境の読み込みはエディタの起動につき 1 回だけである。

### ブラウザの 2 段階

```mermaid
flowchart TD
    A["OnImGui: パネル矩形を記録"] --> B["ほかの窓をすべて描く"]
    B --> C["ApplyToHost: 手前の窓の矩形を集める"]
    C --> D["EvaluateBrowserVisibility"]
    D -->|"None"| E["子窓を矩形へ合わせて表示"]
    D -->|"理由あり"| F["子窓を隠す"]
```

子窓は ImGui より常に手前に出る。そのため、隠す理由を毎フレーム調べる。理由は順に、パネル未描画、矩形が空、メイン窓の最小化、窓のドラッグ中、モーダル、手前の窓との重なりである。
通知（トースト）の窓 ID は `SetIgnoredWindowIds` で除く。保存のたびにブラウザが点滅するのを避けるためである。

## 7. アルゴリズム解説

**キーの振り分け。** 表のキーと F1〜F12 は VT の列へ変換する。Shift+PageUp / PageDown は履歴の移動、Ctrl+英字は `ClassifyTerminalCtrlLetter` がコピー・貼付・シェル送信に分ける。文字入力では 0x20 未満と 0x7F を捨てる。
キー入力は、窓にフォーカスがあり、前のフレームにポップアップが無いときだけ受ける。窓は `ImGuiWindowFlags_NoNavInputs` を指定し、ImGui のキー操作に矢印などを取られないようにする。ターミナルが文字入力を要求している間は、エディタのショートカットを抑える。
定数はホイール 1 目盛り 3 行、選択の塗りの alpha 90。

**ブラウザの選択。** 保存した id が無ければ、既定の印の候補、次に先頭、最後に `custom` の順で選ぶ。埋め込む窓の所有プロセスは、検出したブラウザでは同じファイル名、exe 指定ではそのフォルダ配下の任意のファイル名で判定する。

**後始末。** 「閉じる」だけがブラウザを閉じる。パネルを閉じたり、エディタを終了したりしたときは切り離す。起動待ちの間に閉じたら、待つのをやめる。応答が無いときは「切り離す」を無効にする。`Shutdown` はメイン窓が壊れる前に切り離す。

## 8. 前提と落とし穴

- `Pump` を止めると読み取りキューが詰まり、子プロセスが止まる。
- 出力が増えたときの表示位置は `FollowTerminalViewOnOutput` が決める。最下部を見ているときだけ追従する。
- 別プロセスの親子窓は入力キューが結合する。エディタが長く止まるとブラウザの入力も止まる（ADR-040 の「既知の制限」）。
- `BrowserWindow::ApplyToHost` は、全部の窓を描いた後に呼ぶ。順番を変えると重なりを見落とす。
- ADR-041 は、Windows の実機確認が未実施の項目があると書いている。

## 9. テスト

窓のクラスを直接使う SelfTest は見つからなかった。下の層に `browserembed`、`browserembedproc`、`terminalcore`、`terminalsession`、`terminalconpty`、`terminalwindow`、`terminalvsenv` のスイートがある（`src/Editor/Tools/`）。`terminalwindow` の対象は描画ラン、選択、行列の計算、追従、キーの振り分け、設定の丸めなどの純粋関数である。

## 10. 関連

[Tools](../../Tools/README.md)
