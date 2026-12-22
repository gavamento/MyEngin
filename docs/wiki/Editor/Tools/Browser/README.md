# Editor/Tools/Browser — 組み込みブラウザ

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Tools/Browser/`](../../../../../src/Editor/Tools/Browser/) |
| 層 | Editor |
| 関連する仕様 | [ADR-040](../../../../adr/ADR-040-embedded-browser.md)、[plans/m105-embedded-browser/spec.md](../../../../../plans/m105-embedded-browser/spec.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

PC にインストール済みのブラウザを起動し、その別プロセスのトップレベル窓を `SetParent` でエディタのメイン窓の子にする。普段のブラウザそのもの（拡張機能、ログイン状態、IME）をドック窓の中で使うためである。WebView2 や CEF は使わない（ADR-040「却下した案」）。

このフォルダが受け持つのは、ブラウザの検出、起動、窓の特定、埋め込みと解除、表示・矩形・フォーカスの追従、状態の判定である。

次は受け持たない。

- ドック窓の UI と、ImGui の内部状態から重なりを集める処理（`BrowserWindow`）→ [`Editor/Windows/Project`](../../Windows/Project/README.md)
- メイン窓のメッセージの受け取りと設定の保存 → [`Editor/App`](../../App/README.md)

`tools/check_rules.ps1` の規則 20 が、Engine / Runtime / GameLogic / Shared / Server からこのフォルダの include を禁止する。ここで扱うのはエディタの UI 状態で、Sim の入力ではない。時刻は `BrowserNowMs`（`steady_clock` のミリ秒）を使い、固定 Tick とは関係しない。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`BrowserHost.h`](../../../../../src/Editor/Tools/Browser/BrowserHost.h) / [`.cpp`](../../../../../src/Editor/Tools/Browser/BrowserHost.cpp) | 中核。窓の特定、状態機械、可視判定の純関数と、`BrowserHost` |
| [`BrowserCatalog.h`](../../../../../src/Editor/Tools/Browser/BrowserCatalog.h) / [`.cpp`](../../../../../src/Editor/Tools/Browser/BrowserCatalog.cpp) | インストール済みブラウザの検出と起動引数 |
| [`BrowserProbe.h`](../../../../../src/Editor/Tools/Browser/BrowserProbe.h) / [`.cpp`](../../../../../src/Editor/Tools/Browser/BrowserProbe.cpp) | 検証用のダミー窓プロセスと、埋め込みのプローブ |
| [`BrowserEmbedSelfTest.h`](../../../../../src/Editor/Tools/Browser/BrowserEmbedSelfTest.h) / [`.cpp`](../../../../../src/Editor/Tools/Browser/BrowserEmbedSelfTest.cpp) | 回帰テスト |

## 3. 全体図

```mermaid
flowchart LR
    APP["EditorApp"] -->|"OnImGui / ApplyToHost"| BW["BrowserWindow"]
    APP -->|"WM_PARENTNOTIFY など"| BW
    BW --> CAT["BrowserCatalog"]
    CAT --> REG["Windows レジストリ"]
    BW -->|"Launch / Update / Detach"| HOST["BrowserHost"]
    HOST -->|"CreateProcessW"| PROC["ブラウザのプロセス"]
    HOST -->|"SetParent / SetWindowPos"| WIN["ブラウザの窓"]
    PROC --- WIN
    WIN -->|"子窓"| MAIN["エディタのメイン窓"]
```

## 4. 主要な型

### `BrowserHost`

別プロセスのブラウザ窓を 1 枚だけ持つ。UI スレッド専用である。コピーできない。

| メンバー | 型 | 意味 |
|---|---|---|
| `mainHwnd_` | `void*` | 親にするメイン窓 |
| `childHwnd_` | `void*` | 埋め込み中の窓 |
| `ownerProcess_` | `void*` | 窓の所有プロセスのハンドル。落ちたかを調べる |
| `status_` | `BrowserStatus` | 状態と「応答なし」の印 |
| `failReason_` / `message_` | `BrowserFailReason` / `std::string` | UI 用の理由の種別と、ログ用の英語の詳細 |
| `snapshot_` | `std::vector<void*>` | 起動直前の可視・所有者なしの窓 |
| `launchExe_` / `launchMatch_` | `std::wstring` / `BrowserImageMatch` | 特定に使う exe と突き合わせ方 |
| `saved_` | `SavedWindow` | 元のスタイル、拡張スタイル、通常時の矩形、最大化の有無 |
| `shown_` | `bool` | 子窓を見せているか |
| `goneSinceMs_` / `parentLostSinceMs_` | `int64_t` | 窓の消滅・親の喪失を最初に見た時刻（-1 は未発生） |
| `rectLimiter_` | `BrowserRateLimiter` | 矩形合わせの回数制限 |
| `focusChildPending_` | `bool` | 次の `Update` で子窓へフォーカスを渡す予約 |

`BrowserRect` は px の矩形である。`Overlaps` は辺が触れるだけ（面積 0）を重なりとしない。

### `BrowserCandidate`

`id`（レジストリのサブキー名）、`displayName`、`exePath`、`family`（`Chromium` / `Firefox` / `Unknown`）、`isDefault`（https の既定ブラウザ）を持つ。

### 定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kBrowserLaunchTimeoutMs` | 15,000 ms | 窓が見つからなければ `TimedOut` |
| `kBrowserLaunchPollMs` | 100 ms | 起動待ち中の列挙の間隔 |
| `kBrowserGoneGraceMs` | 400 ms | 窓が消えた後、プロセスの終了を待つ猶予 |
| `kBrowserParentLostConfirmMs` | 150 ms | 親の喪失を確定するまでの時間 |
| `kBrowserMinWindowWidth` / `kBrowserMinWindowHeight` | 200 / 150 px | 候補にする窓の下限 |

## 5. 検出と起動引数

`DetectInstalledBrowsers` は `SOFTWARE\Clients\StartMenuInternet` を HKCU → HKLM → WOW6432Node の順に読む。パネルを開いたときと「再検出」のときだけ呼ぶ。

`BuildBrowserCandidates`（純関数）は次の処理をする。

1. `shell\open\command` から `ExtractBrowserExePath` で exe を取り出す。引用符が無い場合は最初の `.exe` までを使う。
2. 空、`iexplore.exe`、実在しないものを除く。`iexplore.exe` は Windows 11 で Edge へ転送され、窓の特定に失敗するためである。
3. exe のパス（小文字、区切りを統一）が同じものは、先に読んだ方を残す。
4. 表示名、次に exe パスの順に並べる。

起動引数は `BuildBrowserLaunchArgs` が作る。系統は exe のファイル名で決める（`ClassifyBrowserFamily`）。

| 系統 | 引数 |
|---|---|
| `Chromium`（`chrome.exe`、`msedge.exe`、`brave.exe`、`vivaldi.exe`、`opera.exe` など） | `--new-window ["URL"]` |
| `Firefox`（`firefox.exe`、`librewolf.exe`、`floorp.exe` など） | `-new-window ["URL"]` |
| `Unknown` | `["URL"]` |

専用の `--user-data-dir` は付けない。普段の拡張機能とログイン状態を使えなくなるためである（ADR-040）。

`--browser-list` は `RunBrowserListCli` で候補を stdout に出す。

## 6. 窓の特定

Chromium 系と Firefox は、既に起動中だと新しいプロセスが既存のプロセスへ依頼して終了する。窓を作るのは既存のプロセスなので、PID では特定できない。そこで起動前後のトップレベル窓の差分を使う。

```mermaid
flowchart TD
    A["Launch: 可視で所有者なしの窓を snapshot_ に控える"] --> B["CreateProcessW"]
    B --> C["100 ms ごとに EnumWindows"]
    C --> D{"候補条件を満たす窓がある"}
    D -->|"無い"| E{"15 秒を超えた"}
    E -->|"no"| C
    E -->|"yes"| F["TimedOut"]
    D -->|"ある"| G["Z 順の先頭を AttachWindow"]
```

候補条件（`FilterBrowserWindows`）はすべてを満たすことである。

- `snapshot_` に無い
- 可視、所有者なし、`WS_EX_TOOLWINDOW` でない
- 200 × 150 px 以上
- 所有プロセスの exe が `BrowserImageMatchesRegistered` を満たす

exe の突き合わせは 2 通りある。

| `BrowserImageMatch` | 条件 | 使う場面 |
|---|---|---|
| `SameFileName` | 同じファイル名で、登録 exe のフォルダかその配下 | 検出したブラウザ。更新プログラムなどの窓を拾わない |
| `AnyFileNameUnderDir` | 登録 exe のフォルダかその配下。名前は問わない | 「その他 (exe を指定)」。別名の実体が窓を作るランチャー型 |

配下の判定は「フォルダ名 + `\`」の前方一致なので、`Opera` と `Opera GX` を混同しない。Opera GX は登録 exe がランチャーで実体が版フォルダにあるため、配下も認める。

`OpenProcess` は他の条件を満たした窓にだけ呼び、1 回の列挙の間は pid → パスをキャッシュする。列挙は O(窓の数 × snapshot の窓の数) である。

自動の特定に失敗した場合は「既存の窓を取り込む」を使う。`EnumerateBrowserWindows` は snapshot 条件なしで同じ絞り込みをする。タイトルは `GetWindowTextW` で読む。他プロセスの窓にはメッセージを送らないので、応答なしでも待たされない。

## 7. 埋め込みと解除

### `AttachWindow`

1. メイン窓と対象の存在を確かめる。対象が応答なしなら失敗する。
2. DPI 認識がメイン窓と違えば失敗する。親子にするとブラウザ側の DPI 認識が強制的に変えられるためである。
3. 所有プロセスを開き、`SavedWindow` を控える。最大化中なら先に `SW_RESTORE` する。
4. トップレベル用のスタイル（`WS_POPUP`、`WS_CAPTION`、`WS_THICKFRAME` など）を外して `WS_CHILD` を付ける。
5. `SetParent`。失敗すればスタイルを戻して失敗する。
6. メイン窓に `WS_CLIPCHILDREN` を足し、`SetWindowPos`（`SWP_FRAMECHANGED`）、`WM_CHANGEUISTATE` の Post を行う。
7. `GetParent` がメイン窓でなければ `RestoreTopLevel` して `ParentRemoved` で失敗する。

失敗の種別は `MainWindowMissing`、`TargetGone`、`NotResponding`、`DpiMismatch`、`SetParentFailed`、`ParentRemoved`、`LaunchFailed` である。

### 解除（`Detach` / `RestoreTopLevel`）

`SetParent(child, nullptr)` の後で元のスタイルを戻し、今の画面位置に通常時の大きさで置く。元が最大化なら最大化し直す。順序は `SetParent` の公式の注意に従う。

置く矩形は `FitBrowserRectToWorkArea` でモニタの作業領域に収める。はみ出す分は位置をずらし、入らない辺だけ縮める。左上（タイトルバー側）を必ず中に置く。

ブラウザを閉じるのは `RequestClose`（`PostMessageW` の `WM_CLOSE`）だけである。パネルの ×、「切り離す」、エディタの正常終了は、ブラウザを閉じずに普通の窓へ戻す。

| 呼び出し | 呼び出し元 |
|---|---|
| `Detach` | 「切り離す」ボタン、`BrowserWindow::ApplyToHost`（パネルが閉じられたとき）、`BrowserWindow::Shutdown` |
| `CancelLaunch` | `ApplyToHost`（起動待ち中にパネルが閉じられたとき）。起動したブラウザは閉じない |
| `BrowserWindow::Shutdown` | `EditorApp` の終了処理。メイン窓の破棄より前に呼ぶ |

## 8. 状態機械

遷移は純関数 `StepBrowserState` が決める。Win32 の観測は `BrowserObservation` に集めて渡す。

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Launching: Launch
    Launching --> Embedded: Attach 成功
    Launching --> Failed: Attach 失敗
    Launching --> TimedOut: 15 秒
    Launching --> Idle: CancelLaunch
    Embedded --> Failed: 親の喪失
    Embedded --> Lost: 消滅 かつ 終了コード 非 0
    Embedded --> Closed: 消滅 それ以外
    Embedded --> Idle: Detach
```

- `Closed`、`Lost`、`TimedOut`、`Failed` からも `Launch` と `AttachExisting` で再開できる。`CreateProcessW` の失敗と `AttachExisting` の失敗は、直接 `Failed` になる。
- 窓が消えても、終了コードが 0 以外で読めるまで最大 400 ms は `Embedded` のままにする。強制終了の直後は、窓が先に消えて終了コードが遅れることがあるためである。
- 「応答なし」は状態ではなく `BrowserStatus::hung` で表す。応答が戻れば消える。

## 9. 毎フレームの処理

`EditorApp` は ImGui の窓をすべて提出した後に `ApplyToHost` を呼ぶ。パネルが描かれないフレームも呼ぶ。消滅や親の喪失の確定が、毎フレームの呼び出しに依存するためである。

```mermaid
sequenceDiagram
    participant A as "EditorApp"
    participant W as "BrowserWindow"
    participant H as "BrowserHost"
    A->>W: OnImGui (内容矩形を記録)
    A->>W: SetIgnoredWindowIds (通知)
    A->>W: ApplyToHost(mainMinimized)
    W->>W: EvaluateBrowserVisibility
    W->>H: Update(nowMs, show, contentRect)
    H->>H: 観測して StepBrowserState
    H->>H: 表示切替 / 矩形合わせ / フォーカス
```

### 表示の判定（airspace）

子窓は ImGui の描画より常に手前に出る。そのため、手前に何かがあるときは子窓を隠す。`EvaluateBrowserVisibility` は次の順で調べ、最初に当たった `BrowserHideReason` を返す。

1. `PanelNotDrawn` — パネルが描かれていない
2. `EmptyRect` — 内容矩形が 1 px 未満
3. `MainMinimized`
4. `WindowDragging` — ImGui の窓の移動中
5. `ModalOpen`
6. `Overlapped` — 手前の窓（ポップアップ、メニューを含む）と重なる

ツールチップ、パネル自身の子窓、選ばれていないドックタブ、通知（`ToastCenter`）は重なりに数えない。通知は入力を取らず、保存のたびに出るので、数えるとブラウザが点滅するためである（ADR-040 決定 3）。

### `UpdateEmbedded`

- 表示の切り替えは、値が変わったときだけ `ShowWindowAsync` で行う。隠すとき子窓がフォーカスを持っていれば、メイン窓へ戻す。
- 矩形は、実際の矩形が内容矩形と違うか、最小化・最大化されているときだけ合わせる。`BrowserRateLimiter` が 1 秒 10 回に制限し、ブラウザ側と矩形を取り合って点滅しないようにする。
- 応答なしの間は、表示切替も矩形合わせもフォーカス移動もしない。

### フォーカスの往復

`WS_CHILD` にしたブラウザは `WM_ACTIVATE` を受けないので、クリックされても自分でフォーカスを取り直さない（ADR-040 O10）。

| 向き | きっかけ | 処理 |
|---|---|---|
| メイン窓 → ブラウザ | メイン窓に届く `WM_PARENTNOTIFY`（子孫窓でのボタン押下） | `NoteMouseDownAt` がカーソルと子窓の矩形を照合して予約し、次の `Update` で `SetFocus(child)` |
| ブラウザ → メイン窓 | メイン窓のクライアント領域でのボタン押下 | `ReturnFocusToMain` |

通知の中では `SetFocus` しない。`WM_PARENTNOTIFY` はブラウザのスレッドからの同期送信で、その中でフォーカスを動かすと再入になるためである。予約は、渡せない状態のフレームでも必ず消費する。後のフレームで勝手にフォーカスを奪わないためである。`WindowFromPoint` は他スレッドの窓へメッセージを送りうるので使わない。

## 10. 前提と落とし穴

- **入力キューが結合する。** 別プロセスの親子窓は、両スレッドの入力キューを結合する。エディタが長く止まるとブラウザの入力も止まる。ブラウザ窓へ同期メッセージを投げる呼び出しを足さないこと。
- **`IsHungAppWindow` は 5 秒の無応答で初めて真になる**（ADR-040）。止まってから最初の 5 秒は、`SetWindowPos` などでエディタが待たされうる。
- **エディタが強制終了すると、埋め込み中の窓は道連れで破棄される**（ADR-040 O7）。タブは失われる。
- **応答なしのまま終了する場合は切り離せない。** `Shutdown` はログを残して終える。
- **`WS_CLIPCHILDREN` は外さない。** `AttachWindow` がメイン窓に足し、解除しても残る。要否は未決である（ADR-040 O6）。
- **Opera GX はベストエフォート。** ブラウザ側が親を外すことがあり、原因は特定されていない（ADR-040 O9）。
- **子窓にフォーカスがある間の生マウス（`WM_INPUT`）は未確認**（ADR-040 O8）。
- `BrowserHost.h` の `focusChildPending_` のコメントは `NoteMouseDownOverChild` と書くが、実在する関数は `NoteMouseDownAt` である。

## 11. 設定と検証用オプション

設定は `editor_global.json` の `browserId`、`browserCustomExe`、`browserStartUrl` の 3 つである。エディタの起動時にブラウザは自動起動しない。

| オプション | 内容 |
|---|---|
| `--browser-list` | 検出した候補を出して終了 |
| `--browser-window` | ブラウザ窓を開く。ブラウザは起動しない |
| `--browser-dummy-window` | ダミー窓プロセス。`--browser-dummy-hang-after-ms` と `--browser-dummy-unparent-after-ms` で応答なしと親外しを再現する。寿命は `kBrowserDummyLifetimeMs`（120 秒） |
| `--browser-embed-probe <id>` | 起動 → 埋め込み → 保持 → 切り離しを行い、観測をログに出す。`--browser-probe-url`、`--browser-probe-hold-ms`、`--browser-probe-clip` で調整する |

`BrowserEmbedProbe` は `Warmup` → `Launching` → `Holding` → `Done` と進む。保持の後、親がメイン窓であること、矩形の一致、切り離し後のスタイルを確かめて終了コードにする。`id` が `dummy` / `dummy-hang` ならダミー窓を使う。

## 12. テスト

[`BrowserEmbedSelfTest.cpp`](../../../../../src/Editor/Tools/Browser/BrowserEmbedSelfTest.cpp)。

| スイート | 層 | 固定している性質 |
|---|---|---|
| `browserembed` | Fast | exe の取り出しと系統、候補の重複・除外・並び・既定の印、窓の絞り込み、作業領域への収め方、状態遷移、隠す理由の優先順、設定の往復、ImGui を画面なしで回した重なり判定、フォーカスの判定、回数制限 |
| `browserembedproc` | Full | `Editor.exe` をダミー窓として起動し、特定、Attach、表示切替、矩形の追従、フォーカスの往復、Detach と再 Attach、`Closed` と `Lost`、応答なし中の 1 フレーム 50 ms 以内、親外し、起動中のパネル閉じ |

実ブラウザでの確認は自動テストに含まない。実機の観測結果は ADR-040 の「観測結果」にある。

## 13. 関連

- [ADR-040](../../../../adr/ADR-040-embedded-browser.md) — 方式、却下した案、実機の観測
- [`Editor/Windows/Project`](../../Windows/Project/README.md) — `BrowserWindow`
- [`Editor/App`](../../App/README.md) — メッセージハンドラと設定の保存
