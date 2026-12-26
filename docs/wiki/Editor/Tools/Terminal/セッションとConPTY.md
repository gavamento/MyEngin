# Terminal — セッションと ConPTY

| 項目 | 内容 |
|---|---|
| 対象ソース | [`TerminalSession.h`](../../../../../src/Editor/Tools/Terminal/TerminalSession.h)、[`TerminalHost.h`](../../../../../src/Editor/Tools/Terminal/TerminalHost.h)、[`TerminalConPtyHost.cpp`](../../../../../src/Editor/Tools/Terminal/TerminalConPtyHost.cpp)、[`TerminalByteQueue.h`](../../../../../src/Editor/Tools/Terminal/TerminalByteQueue.h) |
| 層 | Editor |
| 関連する仕様 | [ADR-041](../../../../adr/ADR-041-integrated-terminal.md) |
| 確認したコミット | `2863e97` |

このページは [README.md](README.md) の一部である。

## 1. `TerminalSession`

1 つのシェルと 1 つの画面を束ねる。所有者は `TerminalWindow` で、UI スレッドだけが触る。

| メンバー | 型 | 意味 |
|---|---|---|
| `m_host` | `std::unique_ptr<TerminalHost>` | 子プロセス |
| `m_screen` | `std::unique_ptr<TerminalScreen>` | 画面モデル |
| `m_scrollbackLimit` | `int` | 再起動で画面を作り直すときに使う |
| `m_spec`、`m_hasSpec` | `TerminalLaunchSpec`、`bool` | `Restart` 用の起動指定 |
| `m_state` | `TerminalSessionState` | 状態 |
| `m_exitCode`、`m_error` | `uint32_t`、`std::string` | 終了コードと起動失敗の理由 |
| `m_feedScratch` | `std::string` | `Pump` で使い回す読み取りバッファ |

### 状態

```mermaid
stateDiagram-v2
    [*] --> NotStarted
    NotStarted --> Running: Start 成功
    NotStarted --> Failed: 起動失敗
    NotStarted --> Unsupported: ConPTY が無い
    Running --> Exited: PollExit が真
    Exited --> Running: Restart
    Failed --> Running: Restart
    Running --> Running: Restart
```

`Unsupported` は `Restart` しても変わらない。

### 主な関数

| 関数 | 処理 |
|---|---|
| `Start(spec)` | `Running` 中は `false`。`spec` を保存し、画面の列数と行数でホストを起動する |
| `Restart()` | `Close(false)` で前の出力を捨て、画面を作り直して同じ `spec` で起動する |
| `Pump(maxBytes)` | 出力を最大 `kTerminalFeedBytesPerFrame` (256 KiB) 投入し、応答を書き戻し、終了を調べる。投入したバイト数を返す |
| `ClearScrollback()` | 自分の画面へ `CSI 3 J` を流す。子には何も送らない |
| `SendKey` / `SendChar` / `SendPaste` | `TerminalInput` で変換し、`FlushScreenOutput` で書く |
| `Resize(cols, rows)` | 画面が実際に変わり、`Running` ならホストにも伝える |

`Pump` は `Exited` と `Failed` でも出力を読む。子の終了を検出した Frame では `Close(true)` を呼び、最後の出力をキューに残す。残りは次の Frame の `Pump` が画面に入れる。
`FlushScreenOutput` は `Running` でなければバイトを捨てる。
デストラクタは `Close(false)` を呼ぶ。

上限を 256 KiB にするのは、大量の出力でも UI が固まらないようにするためである (spec 4.4 とヘッダにある)。

## 2. `TerminalHost`

子プロセスに触る口を 1 か所に集めた抽象クラスである。試験は偽物に差し替える。

| 関数 | 契約 |
|---|---|
| `Start(spec, cols, rows, errorOut)` | `Started` / `Unsupported` / `Failed` を返す |
| `ReadOutput(out, maxBytes)` | 溜まった出力を移す。`Close` 後も残りを読める |
| `Write(bytes)` | 同期書き込み |
| `Resize(cols, rows)` | 疑似端末の大きさを変える |
| `PollExit(exitCode)` | 終わっていれば真 |
| `Close(keepPendingOutput)` | 何度呼んでもよい。子孫も終わらせる |

`TerminalLaunchSpec` は `exePath`、`args` (引用前)、`workDir`、`environment` を持つ。文字列は UTF-8 である。

## 3. ConPTY の実装 (`ConPtyTerminalHost`)

`CreateConPtyTerminalHost(apiSource)` が作る。`TerminalConPtyApiSource::Missing` は API が無い OS を試験で作る値である。

- `CreatePseudoConsole`、`ResizePseudoConsole`、`ClosePseudoConsole` は実行時に `kernel32.dll` から引く。静的リンクすると Windows 10 1809 より前で `Editor.exe` が起動しなくなるためである。
- 型 `HPCON` は自前の `PseudoConsoleHandle` を使う。属性値は `kProcThreadAttributePseudoConsole` (0x00020016) を持つ。対象 OS の下限を上げないためである。

### 起動

```mermaid
flowchart TD
    A["CreatePipe 2 本"] --> B["CreatePseudoConsole"]
    B --> C["子側の端 2 つを閉じる"]
    C --> D["読み取りスレッド開始"]
    D --> E["属性リストに HPCON"]
    E --> F["コマンドラインと環境ブロック"]
    F --> G["Job を作り KILL_ON_JOB_CLOSE"]
    G --> H["CreateProcessW を CREATE_SUSPENDED で"]
    H --> I["Job に入れて ResumeThread"]
```

順序には理由がある。

- ★子側の出力パイプの端を持ち続けると、conhost が終わっても `ReadFile` が EOF にならず、読み取りスレッドを `join` できない。
- 読み取りは子の起動より先に始める。conhost は起動直後から出力を書くためである。
- 停止状態で作って Job に入れてから走らせる。先に走らせると、孫が Job の外に出る。
- `bInheritHandles` は `FALSE` にする。エディタのハンドルを子へ渡さない。
- `STARTF_USESTDHANDLES` を立て、標準ハンドルは空のままにする。立てないと、標準出力をリダイレクトしてエディタを起動したとき、子の出力が疑似コンソールではなくリダイレクト先へ流れる。
- 引数は、空白、タブ、`"` を含むか空の場合だけ引用する (`QuoteArgIfNeeded`)。cmd.exe は引用された `"/c"` をスイッチと解釈しないためである。
- `AssignProcessToJobObject` に失敗した場合は WARN を出して続ける。孫がエディタより長く残ることがある。

### 読み取りと終了

`ReadLoop` は `ReadFile` で最大 `kReadChunkBytes` (64 KiB) ずつ読み、キューへ積む。読み取り失敗か 0 バイトで抜ける。
`Close` の順序は固定である。

1. キューを `Unbounded` (出力を残す) か `Discard` (捨てる) にする。
2. `ClosePseudoConsole` を呼ぶ。
3. 読み取りスレッドを `join` する。
4. ハンドルを閉じる。Job を閉じると残った子孫が終わる。

`Write` は同期である。子が入力を読まないと、大きな貼付で UI スレッドが待つ (コメント)。

`FindTerminalExecutable` は `SearchPathW` で名前かパスを解決し、ディレクトリは弾く。

## 4. `TerminalByteQueue`

読み取りスレッドが `Push` し、UI スレッドが `PopUpTo` する。上限は `kOutputQueueCapacity` (4 MiB) で、1 Frame の投入上限の 16 倍である。

| モード | `Push` の動作 | 使う場面 |
|---|---|---|
| `Bounded` | 満杯なら待つ | 通常 |
| `Unbounded` | 上限を無視して積む | 子が自分で終わったときの最後の出力 |
| `Discard` | 捨てる。中身も消す | 破棄と再起動 |

待つことで子の出力パイプが詰まり、子が書き込みで待つ。これが背圧になる。
1 回の `Push` は上限を少し超えてよい。読み取った塊を分けずに済む。

`PopUpTo` は、取り出すたびに先頭を消すと O(n^2) になるので、読み出し位置 `m_head` を持つ。読み終えた部分が全体の半分を超えたときだけ `erase` する。移動の量は償却で O(1) になる。
`Reset` は読み取りスレッドがいないときにだけ呼ぶ (`Start` の中)。

## 5. 関連

- [README.md](README.md)、[画面と入力.md](画面と入力.md)、[起動環境.md](起動環境.md)
