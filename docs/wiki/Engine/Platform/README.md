# Platform — Win32 ウィンドウ・入力・時間・OS 機能の包み

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Platform/`](../../../../src/Engine/Platform/) |
| 層 | Platform |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §3.1（Layer Structure）、§5.3（Frame and Tick Phases）、§10.17（Distribution and updates）、§11.3（Replay Consistency Test）、[ADR-037](../../../adr/ADR-037-release-launcher.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

Windows の API を直接呼ぶコードを集めた層。上の層へは、`windows.h` を含まないヘッダだけを見せる。次を受け持つ。

- ウィンドウの生成、メッセージポンプ、表示モード（枠付き / ボーダーレス）の切り替え
- キーボード・マウス・ゲームパッド・文字入力・IME の取り込みと、1 Tick 分の入力 `InputSnapshot` の作成
- 入力アクションマップ（`actions.json`）の読み込みと評価
- 高精度の経過時間（`Clock`）
- クラッシュ時の報告フォルダ（クラッシュバンドル）の書き出し
- パスの解決、UTF-8 と UTF-16 の変換、ファイルの置き換え書き込み
- 配布物の取得に使う部品: HTTPS、SHA-256、zip の展開、ダウンロード物への印付け
- UDP ソケット（[Net/README.md](Net/README.md)）

次は受け持たない。

- `GameLogic.dll` の読み込みとホットリロード → `src/Engine/Engine/HotReload/`（`DllReloader`）。仕様書 §3.1 の図は Platform を「Win32, input, time, DLL loading」と書くが、このフォルダに DLL を読み込むコードはない。`LoadLibraryW` を呼ぶのは `CrashHandler.cpp` の `dbghelp.dll` だけである。
- 固定 Tick のループ、accumulator、入力の記録と再生 → `src/Engine/Engine/Loop/`、`src/Engine/Engine/Replay/`
- 版の比較、GitHub Release の解析、インストール先の管理 → [Engine/Update](../Engine/Update/README.md)
- ネットのプロトコルとセッション → `src/Engine/Engine/Net/`

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`Win32Window.h`](../../../../src/Engine/Platform/Win32Window.h) / [`.cpp`](../../../../src/Engine/Platform/Win32Window.cpp) | ウィンドウ、メッセージポンプ、表示モード、DPI |
| [`Clock.h`](../../../../src/Engine/Platform/Clock.h) / [`.cpp`](../../../../src/Engine/Platform/Clock.cpp) | `QueryPerformanceCounter` による経過秒 |
| [`Input.h`](../../../../src/Engine/Platform/Input.h) / [`.cpp`](../../../../src/Engine/Platform/Input.cpp) | メッセージの蓄積、`InputSnapshot`、合成入力、マウス量の持ち越し。詳細は [Input.md](Input.md) |
| [`InputActions.h`](../../../../src/Engine/Platform/InputActions.h) / [`.cpp`](../../../../src/Engine/Platform/InputActions.cpp) | アクションマップの読み書きと評価、先行入力。詳細は [InputActions.md](InputActions.md) |
| [`VkNameTable.inl`](../../../../src/Engine/Platform/VkNameTable.inl) | 仮想キーコードと名前の対応表（`MYE_VK` の列） |
| [`InputActionsSelfTest.h`](../../../../src/Engine/Platform/InputActionsSelfTest.h) / [`.cpp`](../../../../src/Engine/Platform/InputActionsSelfTest.cpp) | 入力まわりの回帰テスト |
| [`CrashHandler.h`](../../../../src/Engine/Platform/CrashHandler.h) / [`.cpp`](../../../../src/Engine/Platform/CrashHandler.cpp) | クラッシュバンドル、固定バッファの書式化。詳細は [CrashHandler.md](CrashHandler.md) |
| [`PathUtil.h`](../../../../src/Engine/Platform/PathUtil.h) / [`.cpp`](../../../../src/Engine/Platform/PathUtil.cpp) | exe の場所、assets の探索、文字コード変換、置き換え書き込み |
| [`HttpClient.h`](../../../../src/Engine/Platform/HttpClient.h) / [`.cpp`](../../../../src/Engine/Platform/HttpClient.cpp) | WinHTTP による HTTPS の取得 |
| [`Sha256.h`](../../../../src/Engine/Platform/Sha256.h) / [`.cpp`](../../../../src/Engine/Platform/Sha256.cpp) | BCrypt による SHA-256 |
| [`ZipExtract.h`](../../../../src/Engine/Platform/ZipExtract.h) / [`.cpp`](../../../../src/Engine/Platform/ZipExtract.cpp) | miniz による zip の検査付き展開 |
| [`DownloadTrust.h`](../../../../src/Engine/Platform/DownloadTrust.h) / [`.cpp`](../../../../src/Engine/Platform/DownloadTrust.cpp) | ダウンロード物の印付けとスキャン（`IAttachmentExecute`） |
| [`Net/UdpSocket.h`](../../../../src/Engine/Platform/Net/UdpSocket.h) / [`.cpp`](../../../../src/Engine/Platform/Net/UdpSocket.cpp) | UDP ソケット。詳細は [Net/README.md](Net/README.md) |

ページの分け方:

| ページ | 内容 |
|---|---|
| この README | 全体、`Win32Window`、`Clock`、`PathUtil`、配布用の部品 |
| [Input.md](Input.md) | `Input`、`InputSnapshot`、OS のイベントが Tick の入力になるまで（Frame と Tick の境界） |
| [InputActions.md](InputActions.md) | `InputActions`、デッドゾーン、先行入力 |
| [CrashHandler.md](CrashHandler.md) | クラッシュバンドル |
| [Net/README.md](Net/README.md) | `UdpSocket` |

## 3. 全体図

```mermaid
flowchart TD
    OS["Windows<br>メッセージ / XInput / QPC"]
    Win["Win32Window<br>PumpMessages / HandleMsg"]
    Inp["Input<br>蓄積と CaptureSnapshot"]
    Act["InputActions<br>Evaluate"]
    Clk["Clock<br>BeginFrame / Now"]
    Crash["CrashHandler<br>クラッシュバンドル"]
    Path["PathUtil"]
    Dist["HttpClient / Sha256 /<br>ZipExtract / DownloadTrust"]
    Udp["Net/UdpSocket"]
    Loop["EngineLoop<br>src/Engine/Engine/Loop"]
    Tick["RunOneTick<br>TickRunner.cpp"]
    Upd["Engine/Update と Launcher"]
    NetL["Engine/Net と Server"]

    OS --> Win
    Win -->|"登録順にハンドラを呼ぶ"| Inp
    OS -->|"XInputGetState"| Inp
    OS --> Clk
    Inp -->|"InputSnapshot"| Loop
    Clk -->|"経過秒 dt"| Loop
    Loop -->|"確定した入力"| Tick
    Tick --> Act
    Loop --> Crash
    Dist --> Upd
    Udp --> NetL
    Path --> Loop
    Path --> Dist
```

`EngineLoop.cpp` の `Run` が `Win32Window`、`Input`、`InputActions`、`Clock` を 1 個ずつローカル変数として持つ。Platform の型は互いをほとんど知らない。`Input` は `Win32Window` を知らず、`EngineLoop` が `Win32Window::AddMsgHandler` で `Input::HandleMessage` をつなぐ。

## 4. 主要な型

### 4.1 `Win32Window`（`Win32Window.h`）

ウィンドウ 1 枚。ヘッダは `HWND` を `void*` で持ち、`windows.h` を含まない。

| メンバー | 型 | 意味 |
|---|---|---|
| `hwnd_` | `void*` | ウィンドウハンドル。`Create` が成功するまで null |
| `width_` / `height_` | `int` | クライアント領域の寸法（px）。`WM_SIZE` で更新する |
| `minimized_` | `bool` | 最小化中か |
| `resized_` | `bool` | 寸法が変わった印。`ConsumeResize` が読んで戻す |
| `mode_` | `WindowMode` | 現在の表示モード |
| `windowedRect_` | `int32_t[4]` | ボーダーレスへ入る前の通常位置（left, top, right, bottom。ワークスペース座標） |
| `windowedMaximized_` | `bool` | ボーダーレスへ入る前に最大化していたか |
| `hasWindowedRect_` | `bool` | `windowedRect_` が有効か |
| `handlers_` | `std::vector<MsgHandler>` | メッセージハンドラ。登録順に呼ぶ |

`MsgHandler` は `bool(void* hwnd, uint32_t msg, uint64_t wparam, int64_t lparam, int64_t& result)`。`true` を返すと、そのメッセージは消費され、`result` が `LRESULT` として返る。

`WindowMode` は 2 値だけを持つ。排他フルスクリーンはない。

| 値 | 意味 |
|---|---|
| `Windowed`（0） | 枠付き・サイズ変更可（`WS_OVERLAPPEDWINDOW`） |
| `Borderless`（1） | 枠なしで、ウィンドウのあるモニタ全面を覆う（`WS_POPUP`） |

`WindowDesc` は `Create` の引数。既定値は `title = L"MyEngine"`、`width = 1600`、`height = 900`（クライアント寸法、px）、`mode = WindowMode::Windowed`、`startHidden = false`。

### 4.2 `Clock`（`Clock.h`）

| メンバー | 型 | 意味 |
|---|---|---|
| `freq_` | `int64_t` | `QueryPerformanceFrequency` の値（カウント / 秒） |
| `start_` | `int64_t` | `Init` 時点のカウンタ |
| `last_` | `int64_t` | 前回の `BeginFrame` 時点のカウンタ |

実時間は、フレームレートの制御と accumulator への供給にだけ使う。`Clock` の値がゲームロジックへ直接渡ることはない（`Clock.h` 冒頭のコメント、engine_spec.md §11）。

### 4.3 配布用の部品の型

| 型 | ファイル | メンバー |
|---|---|---|
| `HttpOptions` | `HttpClient.h` | `userAgent`（既定 `"MyEngine"`）、`headers`（`"Accept: application/json"` の形）、`connectTimeoutMs`（既定 15000 ミリ秒）、`receiveTimeoutMs`（既定 30000 ミリ秒） |
| `HttpResult` | `HttpClient.h` | `ok`、`cancelled`、`status`（HTTP ステータス。接続できなければ 0）、`error` |
| `ZipExtractResult` | `ZipExtract.h` | `ok`、`cancelled`、`error`、`files`（書いたファイル数）、`bytes`（展開後のバイト数） |
| `DownloadTrustResult` | `DownloadTrust.h` | `ok`、`blocked`（ウイルス対策やポリシーが拒否した）、`error` |

## 5. 主要な関数

### 5.1 `Win32Window`

#### `bool Create(const WindowDesc& desc)`

1. `EnsureProcessDpiAwareness()` を呼ぶ（Per-Monitor V2。`std::call_once` で 1 回だけ）。
2. ウィンドウクラス `MyEngineWindowClass` を登録する。アイコンは exe に埋めたリソース ID 1（`kAppIconResourceId`）を使い、持たない exe では既定のアイコンになる。
3. `AdjustWindowRect` で外形を求めて `CreateWindowExW` を呼ぶ。`lpCreateParams` に `this` を渡し、`WndProc` が `WM_NCCREATE` で `GWLP_USERDATA` へ保存する。
4. 置かれたモニタの DPI で外形を取り直す（`AdjustWindowRectExForDpi` → `SetWindowPos`）。システム DPI 前提のままだと、150% のモニタでクライアント領域が要求より小さくなり、バックバッファの大きさが変わる。
5. `SetMode(desc.mode)` を、見せる前に当てる。
6. `ShowWindow` を呼ぶ。`startHidden` なら `SW_HIDE`。

呼び出し元: `EngineLoop.cpp`、`Editor/Project/ProjectManager.cpp`、`Launcher/LauncherMain.cpp` など。

#### `bool PumpMessages()`

`PeekMessageW(..., PM_REMOVE)` で保留メッセージをすべて取り出し、`TranslateMessage` と `DispatchMessageW` に通す。`WM_QUIT` を受けたら `false` を返す。`TranslateMessage` が `WM_KEYDOWN` から `WM_CHAR` を作るので、文字入力はここで生まれる。

#### `intptr_t HandleMsg(void* hwnd, uint32_t msg, uint64_t wparam, int64_t lparam)`

`WndProc` から呼ばれる本体。

1. `handlers_` を**コピーしてから**登録順に呼ぶ。同期メッセージによる再入の中でハンドラが登録されても、走査中の配列が動かないようにするためである。どれかが `true` を返せば、その `result` を返して終わる。
2. `WM_SIZE`: 最小化なら `minimized_` を立てる。それ以外は寸法を比べ、変わっていれば `width_`、`height_` を更新して `resized_` を立てる。
3. `WM_DPICHANGED`: `Windowed` のときだけ、OS が勧める矩形へ `SetWindowPos` する。
4. `WM_DESTROY`: `PostQuitMessage(0)`。
5. それ以外は `DefWindowProcW`。

`WM_GETMINMAXINFO` だけは `WndProc` が直接処理し、外形の上限を 16384 px（`kMaxTrackSize`）まで広げる。既定の上限は仮想画面の大きさなので、小さいデスクトップで `--width 1280` が黙って 1028 になるのを防ぐ。

#### `void SetMode(WindowMode mode)`

- `Borderless` へ: `GetWindowPlacement` で通常位置と最大化の有無を覚える → `GetMonitorInfoW` でモニタの矩形を得る → スタイルを `WS_POPUP` に**丸ごと置き換える** → `SetWindowPos` でモニタ全面へ。`GetMonitorInfoW` が失敗したら警告を出してウィンドウのままにする。
- `Windowed` へ: スタイルを `WS_OVERLAPPEDWINDOW` に戻す → 覚えていれば `SetWindowPlacement` で復元 → `SWP_FRAMECHANGED` で枠を再計算する。

どちらも `WS_VISIBLE` を引き継ぐ。`WM_SIZE` が同期で届くので、スワップチェーンは次の Frame の `ConsumeResize` で追従する。呼び出し元は `EngineLoop.cpp`（スクリプトの要求と実際のモードが食い違った Frame の末尾）。

#### そのほか

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `AddMsgHandler(handler)` | ハンドラを `handlers_` の末尾へ足す。ImGui → `Input` の順で登録する想定 |
| `ConsumeResize()` | `resized_` を返して `false` に戻す |
| `DpiScale()` | `GetDpiForWindow / 96`。`hwnd_` が null なら 1.0。**sim から読んではいけない**（機種依存の値） |
| `HasFocus()` | 自分がフォアグラウンドウィンドウか。出力レーン専用で、sim から読んではいけない |
| `Show()` / `Destroy()` | 表示、破棄 |

### 5.2 `Clock`

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Init()` | 周波数と現在のカウンタを読み、`freq_`、`start_`、`last_` に入れる |
| `BeginFrame()` | 現在のカウンタを読む → `(現在 - last_) / freq_` を秒で返す → `last_` を更新する |
| `Now()` | `(現在 - start_) / freq_` を秒で返す。状態は変えない |

`EngineLoop` は Frame の頭で `clock.BeginFrame()` を 1 回呼び、戻り値 `dt` を 0.25 秒（`kMaxFrameDt`）で頭打ちにしてから `accumulator` へ足す。`Now()` は処理時間の計測（ログ、プロファイル）に使う。

### 5.3 `PathUtil`

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `GetExecutableDir()` | exe のあるフォルダ（末尾の区切りなし） |
| `FindAssetsRoot()` | exe のフォルダから上へ最大 6 階層、`assets` フォルダを探す。なければカレントディレクトリの `assets` |
| `FindEngineRepoRoot()` | 同じ探索で `src\Shared\ScriptAPI.h` を目印にリポジトリのルートを探す。なければ空 |
| `FindEngineShaderDir()` / `FindEngineDeepModalDir()` | リポジトリの `assets\shaders` / `assets\deepmodal`。なければ空 |
| `WideToUtf8(w)` / `Utf8ToWide(s)` | `WideCharToMultiByte` / `MultiByteToWideChar`（`CP_UTF8`）。空なら空を返す |
| `NormalizePathKey(path)` | 絶対パス化 → `lexically_normal` → `/` を `\` に → 小文字化。`AssetID` のキーとホットリロードの照合に使う |
| `WriteFileReplacing(path, bytes)` | 一時ファイルへ書き、書き切れたときだけ `rename` で置き換える（§7.2） |

### 5.4 配布用の部品

これらは更新確認と Launcher のインストールに使う。結果の届く時刻が実行ごとに違うので、シミュレーションからは使わない（`HttpClient.h` のコメント）。

#### `HttpGetText` / `HttpDownloadFile`（`HttpClient.cpp`）

```cpp
HttpResult HttpGetText(const std::string& url, const HttpOptions& options, std::string& body,
                       size_t maxBytes, const std::atomic<bool>* cancel);
HttpResult HttpDownloadFile(const std::string& url, const std::wstring& path, const HttpOptions& options,
                            const HttpProgressFn& progress, const std::atomic<bool>* cancel);
```

共通の本体は内部関数 `Transfer`。

1. `WinHttpCrackUrl` で URL を分解する。スキームが HTTPS でなければ、接続する前に失敗を返す。
2. `WinHttpOpen`（自動プロキシ。だめなら既定のプロキシ設定）→ `WinHttpSetTimeouts` → `WinHttpConnect` → `WinHttpOpenRequest`（`GET`、`WINHTTP_FLAG_SECURE`）→ `WinHttpSendRequest` → `WinHttpReceiveResponse`。
3. ステータスが 200 番台でなければ `"HTTP status N"` で失敗。
4. `Content-Length` を文字列で読む（4 GB を超えうるため）。
5. 64 KiB（`kReadChunkBytes`）ずつ `WinHttpReadData` で読み、`sink` へ渡す。毎回 `cancel` を確認し、`progress(done, total)` を呼ぶ。
6. `total` が分かっていて `done` と食い違えば「途中で切れた」として失敗にする。

`HttpGetText` の `sink` は `body` へ足し、`maxBytes` を超えたら失敗にする。`HttpDownloadFile` の `sink` は `fwrite` する。失敗や取り消しのときは、書きかけのファイルを消す。リダイレクトには追従する（GitHub の asset の URL が別ドメインへ飛ぶため）。

呼び出し元: `Engine/Update/EngineRelease.cpp`。

#### `Sha256Hex` / `Sha256FileHex`（`Sha256.cpp`）

`BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, ...)` で作ったハッシュへ `BCryptHashData` で流し込み、32 バイトのダイジェストを小文字の 16 進 64 文字にする。`Sha256FileHex` は 1 MiB（`kFileChunkBytes`）ずつ読み、毎回 `cancel` を確認する。BCrypt が使えなければ `Sha256Hex` は空文字列、`Sha256FileHex` は `false` を返す。

呼び出し元: `Launcher/InstallService.cpp`、`Editor/ChangeTracking/` の各ファイルなど。

#### `SanitizeZipEntryPath` / `ExtractZip`（`ZipExtract.cpp`）

§7.1 を参照。呼び出し元は `Launcher/InstallService.cpp`。

#### `MarkAndScanDownload` / `ReadZoneIdentifier` / `WriteZoneIdentifier`（`DownloadTrust.cpp`）

`MarkAndScanDownload(path, sourceUrl)` は、ブラウザと同じ手順でダウンロード物を扱う。

1. 呼んだスレッドで `CoInitializeEx` する（ワーカースレッドから呼んでよい）。
2. `IAttachmentExecute` を作り、クライアント GUID、タイトル、ローカルパス、ファイル名、取得元 URL を設定する。
3. `Save()` を呼ぶ。Windows が `Zone.Identifier`（Mark-of-the-Web）を書き、登録されたウイルス対策にスキャンさせる。
4. 失敗なら `blocked = true`。このときファイルは消されていることがある。

印を付けずに落とした exe を書いて起動すると、振る舞い検知に「防御の回避」と見なされる。v0.86 の Launcher が実際に `Behavior:Win32/DefenseEvasion.A!ml` として止められた（`DownloadTrust.h` のコメント、ADR-037 D9）。

`ReadZoneIdentifier` / `WriteZoneIdentifier` は、代替データストリーム `<path>:Zone.Identifier` を読み書きする。zip を展開したファイルへ印を引き継ぐために使う。

呼び出し元: `Launcher/InstallService.cpp`、`Launcher/LauncherSelf.cpp`。

## 6. 処理の流れ

メッセージ 1 件が届いてからハンドラに渡るまで:

```mermaid
sequenceDiagram
    participant L as EngineLoop
    participant W as Win32Window
    participant P as WndProc
    participant G as ImGui のハンドラ
    participant I as Input
    L->>W: PumpMessages()
    W->>W: PeekMessageW と TranslateMessage
    W->>P: DispatchMessageW
    P->>W: HandleMsg(hwnd, msg, wparam, lparam)
    W->>G: 1 番目のハンドラ
    alt ImGui が消費した
        G-->>W: true と result
        W-->>P: result
    else 消費しない
        G-->>W: false
        W->>I: HandleMessage(...)
        I-->>W: false（IME の一部だけ true）
        W->>W: WM_SIZE などを処理、または DefWindowProcW
    end
    W-->>L: WM_QUIT でなければ true
```

`EngineLoop` は、ImGui のハンドラ登録より後に `Input::HandleMessage` を登録する。ImGui が先にメッセージを見る。

Launcher がエンジンを入れるときの、Platform の部品の使われ方（手順の全体は ADR-037 D3、実装は `src/Launcher/InstallService.cpp`）:

```mermaid
flowchart LR
    A["HttpGetText<br>.sha256 を取得"] --> B["HttpDownloadFile<br>.part へ保存"]
    B --> C["MarkAndScanDownload<br>印付けとスキャン"]
    C --> D["Sha256FileHex<br>公開値と照合"]
    D --> E["ExtractZip<br>staging フォルダへ展開"]
    E --> F["WriteZoneIdentifier<br>展開したファイルへ印を引き継ぐ"]
```

矢印の順序は ADR-037 と engine_spec.md §10.17 の記述による。`InstallService.cpp` の中の正確な呼び出し順は、このページでは確かめていない（Launcher のページを参照）。

## 7. アルゴリズム解説

### 7.1 zip の 2 周展開（`ExtractZip`）

zip のエントリ名は攻撃者が自由に決められる。`..` を含む名前をそのまま書くと、展開先の外へファイルが置かれる（zip slip）。`ExtractZip` は、書き始める前に全エントリを検査する。

```mermaid
flowchart TD
    S["mz_zip_reader_init_file"] --> P1["1 周目: 全エントリを読む"]
    P1 --> C1{"未対応 / 暗号化 /<br>SanitizeZipEntryPath が false"}
    C1 -->|"1 件でもある"| F["何も書かずに失敗"]
    C1 -->|"すべて安全"| T{"stripSingleTopDir かつ<br>全エントリが同じ最上位の下"}
    T -->|"はい"| U["最上位の 1 段を外す"]
    T -->|"いいえ"| P2
    U --> P2["2 周目: フォルダを作り<br>mz_zip_reader_extract_to_callback で書く"]
    P2 --> C2{"取り消し / 書き込み失敗 /<br>CRC 不一致"}
    C2 -->|"あり"| F2["そこで失敗（書きかけは残す）"]
    C2 -->|"なし"| OK["ok = true"]
```

`SanitizeZipEntryPath(name, out)` は、名前を `/` で区切って要素ごとに調べ、次のどれかに当たれば `false` を返す。

- 先頭が `/`（絶対パス）
- 要素が `..`
- 文字が `0x20` 未満、または `:`（ドライブ指定と代替データストリーム）、`*`、`?`、`"`、`<`、`>`、`|`
- 要素の末尾が `.` か空白（Windows が黙って削り、別の名前と同じファイルを指す）
- Windows の予約名（`IsReservedDeviceName`）: 拡張子を除いた部分が `CON`、`PRN`、`AUX`、`NUL`、`COM1`〜`COM9`、`LPT1`〜`LPT9`。`nul.txt` も NUL デバイスを開くため、拡張子を外して判定する

`\` は `/` に直し、空の要素と `.` は詰める。計算量はエントリ数 n、名前の長さ m に対して O(n·m)。

途中で失敗したときの書きかけは消さない。呼び出し側が staging フォルダごと消す前提である（`ZipExtract.h` のコメント）。CRC32 は miniz が展開しながら照合する。

### 7.2 置き換え書き込み（`WriteFileReplacing`）

`std::ofstream` で既存のファイルを直接開くと、その時点で中身が切り詰められる。容量不足などで書き込みが途中で失敗すると、前の内容も新しい内容も残らない。そこで次の手順にする。

1. `<path>.<プロセス ID>.<スレッド ID>.<連番>.tmp` という名前の一時ファイルへ書く。
2. `close` してから失敗を確かめる（書き出しの失敗は `close` で初めて出ることがある）。
3. `std::filesystem::rename` で置き換える。

`rename` はアトミックなので、読み手には「前の完全な内容」か「新しい完全な内容」しか見えない。一時ファイル名にプロセス ID を混ぜるのは、並列の検証プロセスが同じファイルへ書くことがあるためである（`PathUtil.cpp` の ★ コメント）。失敗したら `false` を返し、既存のファイルには触らない。親フォルダは呼び出し側が作る。

## 8. 前提と落とし穴

- **`Clock`、`DpiScale()`、`HasFocus()` の値を sim へ入れない。** どれも実行ごと・機種ごとに違う。Tick は常に固定の `kFixedDt`（1/60 秒）で進み、`Clock` は「Tick を何回回すか」を決めるだけである。
- **ヘッダに `windows.h` を出さない。** `Win32Window.h`、`Input.h`、`UdpSocket.h` は、ハンドルを `void*` や `uintptr_t` で持つ。上の層が `windows.h` のマクロに巻き込まれないようにするためである。
- **`HandleMsg` は `hwnd_` ではなく引数の `hwnd` を `DefWindowProcW` へ渡す。** `CreateWindowExW` の途中（`hwnd_` へ代入する前）にも `WM_NCCALCSIZE` などが届く。
- **`SetMode` はスタイルを丸ごと置き換える。** `WS_MAXIMIZE` を残すと、戻したときに最大化の扱いが食い違う（★ コメント）。
- **`DpiScale()` を使う UI 倍率は、起動時に 1 度読んだ値のまま。** モニタ間を移動すると窓の外形は追従するが、ImGui のフォントの大きさは追従しない（`Win32Window.cpp` に既知の制限として書かれている）。
- **`HttpClient` は HTTPS だけを受け付ける。** 平文の `http://` は接続前に失敗する。更新物の取り違えや差し替えを防ぐためである。
- **`ExtractZip` は失敗時に書きかけを消さない。** 展開先は必ず使い捨てのフォルダにする。
- **Platform は Core に依存している。** `Win32Window.cpp`、`CrashHandler.cpp`、`UdpSocket.cpp` は `Engine/Core/Diagnostics/Log.h` を、`InputActions.cpp` は `Engine/Core/Util/Hash.h` と `CurveJson.h` を、`InputActions.h` は `Shared/FeelMath.h` を include する。仕様書 §3.1 の図では Platform が最下層なので、図の向きとは逆の依存になっている。`InputActions.cpp` の `kPadTable` には「Platform 層から Shared を include しないためここに再掲する」というコメントもあり、ヘッダ側の include と食い違う。
- **Debug と Release で挙動を変える分岐はない。** 構成名は `_DEBUG` ではなく、ビルドが生成する `MyeBuildInfo.h` から受け取る（`BuildConfigName()`）。

## 9. テスト

Platform 専用のテストは [`InputActionsSelfTest.cpp`](../../../../src/Engine/Platform/InputActionsSelfTest.cpp) の `RunInputActionsSelfTest()` で、入力まわりを扱う。内容は [Input.md](Input.md) と [InputActions.md](InputActions.md) にまとめた。

配布用の部品は、別フォルダのテストが固定している。

| テスト | 場所 | 固定している性質 |
|---|---|---|
| `RunUpdateSelfTest()` の「SHA-256」 | `src/Engine/Engine/Update/UpdateSelfTest.cpp` | 空文字列と `"abc"` の既知のダイジェスト、ファイル版と文字列版の一致、存在しないファイルで `false` |
| 同「zip のエントリ名」 | 同上 | 安全な名前の正規化、危険な名前の拒否、`console.txt` や `COM0` は予約名ではない |
| 同「zip の展開」 | 同上 | 最上位 1 段の取り外し、進捗が合計に達する、危険な名前が 1 件あれば何も書かない、CRC 不一致・切り詰め・取り消しで失敗する |
| 同「HTTP は https だけ」 | 同上 | `http://` は接続前に拒否、壊れた URL は失敗（ネットワークには出ない） |

`Win32Window` と `Clock` を直接検査する SelfTest は、このフォルダにはない。

## 10. 関連

- [Input.md](Input.md)、[InputActions.md](InputActions.md)、[CrashHandler.md](CrashHandler.md)、[Net/README.md](Net/README.md)
- [Engine/Update](../Engine/Update/README.md) — `HttpClient` を使う版の確認と取得
- [Engine/App](../Engine/App/README.md) — `WindowMode` を起動をまたいで覚える `DisplaySettings`
- [Engine/Core/Ecs](../Core/Ecs/README.md)
- [engine_spec.md](../../../../engine_spec.md) §3.1、§5.3、§10.17、§11
- [ADR-037 配布と Launcher](../../../adr/ADR-037-release-launcher.md)
