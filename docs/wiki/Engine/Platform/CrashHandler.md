# CrashHandler — クラッシュバンドルの書き出し

| 項目 | 内容 |
|---|---|
| 対象ソース | [`CrashHandler.h`](../../../../src/Engine/Platform/CrashHandler.h)、[`CrashHandler.cpp`](../../../../src/Engine/Platform/CrashHandler.cpp) |
| 層 | Platform |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §11.3（Replay Consistency Test） |
| 確認したコミット | `2863e97` |

## 1. 役割

プロセスが落ちた瞬間に、再現できるバグ報告を 1 フォルダ（クラッシュバンドル）へ残す（M52f）。出力先は `<crashRoot>\crash\<yyyyMMdd_HHmmss>\` で、次のファイルを置く。

| ファイル | 書く者 | 内容 |
|---|---|---|
| `minidump.dmp` | `WriteMiniDump` | `MiniDumpWriteDump` によるスタックとモジュール |
| `crash.txt` | `WriteCrashText` | 例外コード、障害モジュールと RVA、exe の TimeDateStamp、構成、git ハッシュ、Tick、Frame、シーン、コマンドライン、再現手順、直近ログ |
| `crash.rep` | 差し込み口（`CrashRing`） | 開始スナップショットを埋め込んだ `.rep` |
| `scene.json` | 差し込み口 | 元シーンのコピー（ファイル由来のときだけ） |

捕まえる経路は 4 つ: SEH（`SetUnhandledExceptionFilter`）、`std::terminate`、純粋仮想呼び出し（`_purecall`）、CRT の不正パラメータ。どれも既定では WER のダイアログか無言の終了になり、配布ビルドでは手掛かりが残らない（ヘッダのコメント）。

受け持たないこと: 落ちる直前までの入力とスナップショットを溜めておくこと → `src/Engine/Engine/Replay/`（`CrashRing`）。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`CrashHandler.h`](../../../../src/Engine/Platform/CrashHandler.h) | `crashfmt::TextSink`、`CrashPayloadFn`、`CrashHandlerConfig`、公開関数、`CrashTestKind` |
| [`CrashHandler.cpp`](../../../../src/Engine/Platform/CrashHandler.cpp) | 事前確保した作業領域、4 経路のハンドラ、バンドルの書き出し、minidump 用スレッド、`--crash-test` |

## 3. 全体図

```mermaid
flowchart TD
    SEH["UnhandledFilter<br>(SEH)"] --> WB
    TRM["TerminateHandlerFn"] --> SP["SynthesizePointers<br>(RtlCaptureContext)"]
    PC["PureCallHandlerFn"] --> SP
    IP["InvalidParamHandlerFn"] --> SP
    SP --> WB["WriteBundle<br>(再入ガード)"]
    WB --> MD["MakeBundleDir"]
    MD --> CT["WriteCrashText<br>crash.txt"]
    CT --> PL["g_payload<br>crash.rep / scene.json"]
    PL --> DMP["WriteMiniDump<br>別スレッドで minidump.dmp"]
    DMP --> OUT["EmitRawLine<br>[crash] bundle written"]
```

## 4. 主要な型

### `crashfmt::TextSink<C>`

固定バッファへの書式化。クラッシュハンドラ専用。CRT の printf 系はロケール経由でヒープを触りうるので使わない。

| メンバー | 型 | 意味 |
|---|---|---|
| `buf_` | `C*` | 書き込み先（呼び出し側の固定バッファ） |
| `cap_` | `size_t` | 容量（終端を含む） |
| `len_` | `size_t` | 書いた長さ |
| `truncated_` | `bool` | 溢れて捨てた文字があるか |

メソッドは `Ch`、`Str`（同じ文字型の文字列）、`Ascii`（ASCII リテラルを wchar_t Sink へも流す）、`U64(v, minDigits)`（10 進、ゼロ埋め）、`Hex(v, digits)`（1〜16 桁の大文字 16 進）、`Clear`。溢れた分は捨てて `truncated_` を立てる。書けたところまでは必ず終端付きの有効な文字列になる。`Sink` = `TextSink<char>`、`WSink` = `TextSink<wchar_t>`。

### `CrashPayloadFn`

`using CrashPayloadFn = void (*)(void* user, const wchar_t* bundleDir);` バンドルに追加のファイル（`crash.rep`、`scene.json`）を書く差し込み口。★クラッシュハンドラの中から呼ばれるので、新規確保・ロック・重い CRT は禁止。事前に組み上げたバイト列を `CrashWriteFileRaw` で書くだけ、という使い方を想定する（`CrashRing.cpp` が実例）。

### `CrashHandlerConfig`

| メンバー | 型 | 意味 |
|---|---|---|
| `crashRoot` | `std::wstring` | `<crashRoot>\crash\<timestamp>\` に出す。プロジェクトルートか exe の隣 |
| `appName` | `std::wstring` | `"Editor"` / `"Runtime"` など。`crash.txt` の見出し |
| `tickIndex` | `const uint64_t*` | ハンドラが読む現在の Tick |
| `frameIndex` | `const uint64_t*` | ハンドラが読む現在の Frame |
| `sceneLabel` | `const wchar_t*` | 走っていたシーンのパス。固定バッファを指すこと |
| `payload` / `payloadUser` | `CrashPayloadFn` / `void*` | 差し込み口 |
| `streamedReplay` | `bool` | true = `.rep` を逐次書き出すプロセス（Server.exe）。`crash.rep` は無く、再現手順の文面が Server 向けになる |

★`sceneLabel` に `std::wstring` の中身を渡すと、再確保された古い領域をハンドラが掴む事故になる。ポインタは `EngineLoop` の `ctx` が生きている間有効なものを渡す。

### 事前確保した状態（`CrashHandler.cpp` の無名名前空間）

| 名前 | 型 | 意味 |
|---|---|---|
| `kPathMax` | 定数 1024 | パスの最大長（文字） |
| `kTextMax` | 定数 96 * 1024 | `crash.txt` 本文のバイト数 |
| `kRecentLogs` | 定数 96 | 載せる直近ログの件数 |
| `g_text` | `char[kTextMax]` | `crash.txt` の本文 |
| `g_recent` | `LogEntry[kRecentLogs]` | 直近ログの写し |
| `g_bundleDir`, `g_pathScratch`, `g_utf8Scratch`, `g_wideScratch` ほか | 固定配列 | 作業領域 |
| `g_miniDumpWriteDump` | 関数ポインタ | Install 時に `dbghelp.dll` から解決 |
| `g_synthContext` / `g_synthRecord` / `g_synthPointers` | `CONTEXT`（16 バイト境界）など | 非 SEH 経路用の合成コンテキスト |
| `g_inHandler` | `volatile LONG` | 再入ガード |
| `g_dumpStart` / `g_dumpDone` / `g_bundleFinished` / `g_dumpThread` | `HANDLE` | minidump 用スレッドとイベント |

★ハンドラ内の作業領域をすべてファイルスコープに置く理由: スタックオーバーフローで飛んできたとき、残るスタックは 1 ページ程度しかない。数 KB のローカル配列を積んだ瞬間に二重フォルトし、報告ごと消える。再入ガードで単一スレッド化しているので、共有しても問題ない（コメント）。

## 5. 主要な関数

### `InstallCrashHandler`

`void InstallCrashHandler(const CrashHandlerConfig& config)`

- 設定を固定バッファへ写す（`CopyW`）。2 回目以降はここで返る（設定の差し替え）。
- `LoadLibraryW(L"dbghelp.dll")` と `GetProcAddress` で `MiniDumpWriteDump` を解決する。★ハンドラ内の `LoadLibrary` はローダロックを取るので、ローダ絡みで落ちたときに固まる。だから Install 時に解決する。
- イベントを 3 つ作り、minidump 用スレッドを起動する。
- `SetUnhandledExceptionFilter`、`std::set_terminate`、`_set_purecall_handler` を設置し、`SuppressCrtDialogs` の後に `_set_invalid_parameter_handler(InvalidParamHandlerFn)` で本物へ差し替える。
- 呼び出し元: `EngineLoop.cpp`、`Server/ServerMain.cpp`。

### `UninstallCrashHandler`

前のハンドラへ戻し、minidump スレッドに停止を伝えて（`g_dumpStop` = 1、`g_dumpStart` をシグナル）終了を待ち、ハンドルを閉じ、ポインタ類を null に戻す。

### `SuppressCrtDialogs`

CRT のアサート・エラー、`abort`、未処理例外をモーダルダイアログにせず、stderr と終了コードで返す。

- `_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT)`
- デバッガが付いていないときだけ、`_CRT_ASSERT` と `_CRT_ERROR` の報告先を stderr にし、`SEM_NOGPFAULTERRORBOX` などを立てる。
- `_set_invalid_parameter_handler(EarlyInvalidParamHandlerFn)`: バンドルの置き場所が決まる前の不正パラメータは stderr に 1 行出して終了コード 3。

★Debug CRT は不正パラメータで先にアサートを報告してからハンドラを呼ぶ。既定の報告先はモーダルダイアログなので、そこで止まるとハンドラが呼ばれない（実測で Runtime.exe が固まった）。Release では crtdbg.h がこの呼び出しを no-op マクロにするので `#ifdef` は要らない（規則 1）。

呼び出し元: `InstallCrashHandler` の中、`Editor/App/EditorMain.cpp`（`--selftest` などのヘッドレス経路は `EngineLoop` を通らないため）、`Launcher/LauncherMain.cpp`。

### `WriteBundle`（内部）

1. `InterlockedCompareExchange(&g_inHandler, 1, 0)` で再入を防ぐ。すでに中にいれば、`g_bundleFinished` を最大 30000 ミリ秒待って返る。別スレッドが同時に落ちた場合に、先のバンドルが書き終わるまでプロセスを終わらせないためである。
2. `MakeBundleDir` でフォルダを作る。
3. `WriteCrashText` → `g_payload` → `WriteMiniDump` の順に書く。minidump は一番重いので最後に置く。ここで死んでも `.txt` と `.rep` は残る。
4. `EmitRawLine` で `[crash] bundle written: <dir>` を stdout とデバッガへ出す（CRT を通さない）。

### `MakeBundleDir`（内部）

`<crashRoot>\crash\yyyyMMdd_HHmmss` を `GetLocalTime` から組む。同じ秒に 2 回落ちた場合に備え、既に存在すれば `_1`、`_2` … と最大 16 回試す。

### `WriteCrashText`（内部）

`g_text` に UTF-8（BOM 付き）で書き、`CrashWriteFileRaw` 相当で保存する。SEH の例外では、アクセス違反の読み書き種別とアドレス、障害アドレスの属するモジュール（`DescribeAddress`）、そのベースからの RVA と TimeDateStamp を出す。

- `DescribeAddress`: `VirtualQuery` の `AllocationBase` をモジュールのベースとみなす。ローダロックを避けるためである。
- `IsReadable`: 素性の分からないポインタは、コミット済みで読める保護属性かを確かめてから触る。★ハンドラ内で AV を起こすと再入ガードに弾かれて報告ごと消える。
- `ModuleTimeDateStamp`: メモリ上の PE ヘッダから TimeDateStamp を読む（pdb 突き合わせのキー）。

直近ログは `logging::ReadRecentUnsafe` で `g_recent` へ写し、古い順に `[LEVEL] f<frame> message (file:line)` で出す。溢れたら末尾に `(!! crash.txt truncated)` を足す。再現手順の 2 番目は、通常は `Runtime.exe --replay-verify "<dir>\crash.rep"`、`streamedReplay` のときは Server の逐次 `.rep` を `Server.exe --replay-verify` にかける文面になる。

### `WriteMiniDump`（内部）

`minidump.dmp` を開き、`MINIDUMP_EXCEPTION_INFORMATION` に落ちたスレッドの id と例外ポインタを入れ、`g_dumpStart` をシグナルして別スレッドに書かせる。`g_dumpDone` を最大 20000 ミリ秒待つ。失敗したらファイルを消す。ダンプの種類は `MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules`。

### `SynthesizePointers`（内部）

非 SEH 経路で `RtlCaptureContext` により現在地の `CONTEXT` を作り、独自の例外コードを入れた `EXCEPTION_POINTERS` を返す。これが無いと minidump にスタックが載らない。

| 経路 | 関数 | 例外コード | その後 |
|---|---|---|---|
| SEH | `UnhandledFilter` | 実際のコード | `EXCEPTION_EXECUTE_HANDLER` を返して即終了 |
| `std::terminate` | `TerminateHandlerFn` | `0xE0004D59` | `TerminateProcess(..., 3)` |
| `_purecall` | `PureCallHandlerFn` | `0xE0004D5A` | 同上 |
| 不正パラメータ | `InvalidParamHandlerFn` | `0xE0004D5B` | 同上。関数名・式・ファイル・行を detail に入れる |

`UnhandledFilter` が `EXCEPTION_CONTINUE_SEARCH` を返さない理由: WER のダイアログが出て、GUI サブシステムの exe を bat から回す CI や検証がそこで固まる（コメント）。

### `CrashWriteFileRaw`

`bool CrashWriteFileRaw(const wchar_t* path, const void* data, size_t size)`。`CreateFileW` と `WriteFile` だけで書く。1 回の `WriteFile` は最大 0x10000000 バイトに分ける。ハンドラ内から安全に呼べる唯一の書き出しで、`CrashRing.cpp` が使う。

### `BuildConfigName` / `BuildGitHash`

`build\Common.props` の MyeBuildInfo が生成する `MyeBuildInfo.h` の構成名と git ハッシュを返す。生成されていないビルドでは `"unknown"`。この翻訳単位だけがそのヘッダを含むので、Editor / Runtime はここから受け取る（構成名を `_DEBUG` で分岐して作らない。規則 1）。

### `--crash-test`

| 関数 | 処理 |
|---|---|
| `ParseCrashTestKind(s)` | `av` / `purecall` / `terminate` / `invalidparam` / `stackoverflow` を `CrashTestKind` に |
| `CrashTestKindName(kind)` | 逆変換。`None` は `"none"` |
| `TriggerTestCrash(kind)` | 実際に落とす。呼び出し元は `EngineLoop.cpp`、`Server/ServerLoop.cpp` |

落とし方: AV は volatile ポインタ経由で null に書く。PureCall は基底のコンストラクタから仮想関数を呼ぶ（`PureCallBase::Invoke` は noinline）。InvalidParam は `strcpy_s(buf, 0, "x")`。StackOverflow は 1024 バイトの volatile 配列を持つ再帰 `BlowTheStack`。ハンドラが本当に動くかは実際に落として確かめるしかない、というのが理由である。★StackOverflow は「作業領域をスタックへ置かない」という前提を実地で検証する唯一の経路である。

## 6. 処理の流れ

```mermaid
sequenceDiagram
    participant F as "落ちたスレッド"
    participant H as "WriteBundle"
    participant D as "MiniDumpThread"
    F->>H: 4 経路のどれか
    H->>H: 再入ガード / MakeBundleDir
    H->>H: WriteCrashText (crash.txt)
    H->>H: g_payload (crash.rep, scene.json)
    H->>D: SetEvent(g_dumpStart)
    D->>D: MiniDumpWriteDump (新しいスタック)
    D-->>H: SetEvent(g_dumpDone) (最大 20 秒待つ)
    H->>H: EmitRawLine / SetEvent(g_bundleFinished)
    F->>F: プロセス終了
```

## 7. アルゴリズム解説

### minidump を別スレッドで書く理由

スタックオーバーフローで飛んできた場合、落ちたスレッドに残るスタックは 1 ページ程度で、`MiniDumpWriteDump` がその中で落ちる。実測では 0 バイトのダンプが残り、入れ子のフォルトでプロセスが即死して後始末も走らなかった（コメント）。新しいスレッドは新品のスタックを持つので、そこでなら書ける。スレッドは Install 時に作って待機させておき、ハンドラ内ではイベントをシグナルするだけにする。ハンドラ内でスレッドを作るより確保が少ない。

空の `minidump.dmp` を残さないのは、0 バイトのダンプはデバッガに読ませるまで壊れていると分からず、人の時間を無駄にするからである。

## 8. 前提と落とし穴

- ★ハンドラの中では新規確保もロック取得もしない。落ちる直前のヒープは壊れているかもしれず、落ちたスレッドがロックを握ったまま来ることもある。`malloc` や `std::mutex` を踏むと、報告が残らないまま二重フォルトする。
- 差し込み口（`CrashPayloadFn`）にも同じ制約が掛かる。
- `CrashHandlerConfig` のポインタ（`tickIndex`、`frameIndex`、`sceneLabel`）は、ハンドラが設置されている間ずっと有効でなければならない。
- 二重フォルトしたら黙って諦める。再帰するとスタックを使い切り、最初のバンドルまで失うからである。
- ダンプは `WithFullMemory` を使わない。数百 MB になるため。
- Debug と Release で同じ経路を通す。CRT の報告先を変える呼び出しは Release で no-op になるだけで、`_DEBUG` による分岐は書かない。

## 9. テスト

専用の SelfTest ファイルはない。`src/Engine/Engine/Replay/CrashRingSelfTest.cpp` が `crashfmt` と `ParseCrashTestKind` を検査する。

| テスト | 固定している性質 |
|---|---|
| `Sink` の桁埋め・16 進・連結 | `"t=0 p=007 h=0xDEADBEEF"` が作れ、収まれば `Truncated()` は偽 |
| `Sink` の溢れ | 容量 8 で `"0123456"`（長さ 7）に切り詰め、`Truncated()` が立つ |
| `WSink` | `Str` と `Ascii` の混在、`Clear` |
| `ParseCrashTestKind` | 名前から種別への変換 |

ハンドラそのものは `--crash-test <種別>` で実際に落として確かめる。自動テストには入っていない（未確認: CI で `--crash-test` を回しているかは確かめていない）。

## 10. 関連

- [Platform の README](README.md)
- [Engine/Replay](../Engine/Replay/README.md) — `CrashRing`（`crash.rep` を書く差し込み口）
- [Engine/Loop](../Engine/Loop/README.md) — `InstallCrashHandler` の呼び出し
- [engine_spec.md](../../../../engine_spec.md) §11.3
