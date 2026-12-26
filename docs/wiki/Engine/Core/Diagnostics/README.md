# Core/Diagnostics — 検証マクロ、ログ、プロファイラ、メモリ計測

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Core/Diagnostics/`](../../../../../src/Engine/Core/Diagnostics/) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §11.2（Coding Rules and Prohibited Practices） |
| 確認したコミット | `2863e97` |

## 1. 役割

エンジン全体が使う観測と検証の土台を持つ。

- `MYE_CHECK` / `MYE_CHECKF`：Debug と Release の両方で評価される検証マクロ
- `MYE_LOG_*`：ログ。デバッガとコンソールへの出力と、Console ウィンドウが読むリングバッファ
- `prof::`：CPU の階層スコープ計測、確定済みフレームの履歴、GPU パス時間、描画統計、項目別計測、アセット読み込み記録、重いフレームの控え
- `MemoryTrack.cpp`：グローバル `operator new` / `delete` のフックによる確保回数とバイト数

次は受け持たない。

- 計測値の表示 → Editor の `ProfilerWindow`、`ConsoleWindow`（[Editor/Windows/Debug](../../../Editor/Windows/Debug/README.md)）
- クラッシュレポートの作成 → `CrashHandler`（[Engine/Platform](../../Platform/README.md)）
- GPU クエリの発行 → Renderer 層

プロファイラの計測値はシミュレーションの状態でもワールドハッシュの入力でもない。よってリプレイに影響しない（`Profiler.h` 冒頭のコメント）。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`Check.h`](../../../../../src/Engine/Core/Diagnostics/Check.h) / [`.cpp`](../../../../../src/Engine/Core/Diagnostics/Check.cpp) | `MYE_CHECK`、`MYE_CHECKF` と `detail::CheckFailed` |
| [`Log.h`](../../../../../src/Engine/Core/Diagnostics/Log.h) / [`.cpp`](../../../../../src/Engine/Core/Diagnostics/Log.cpp) | `LogEntry`、`logging::` の書き込みと読み出し、`MYE_LOG_*` |
| [`Profiler.h`](../../../../../src/Engine/Core/Diagnostics/Profiler.h) / [`.cpp`](../../../../../src/Engine/Core/Diagnostics/Profiler.cpp) | `prof::` 全体と、メモリ札 `t_memTag` の実体 |
| [`MemoryTrack.cpp`](../../../../../src/Engine/Core/Diagnostics/MemoryTrack.cpp) | グローバル `operator new` / `delete` の置き換えと `GetMemoryStats` |
| [`ProfilerSelfTest.h`](../../../../../src/Engine/Core/Diagnostics/ProfilerSelfTest.h) / [`.cpp`](../../../../../src/Engine/Core/Diagnostics/ProfilerSelfTest.cpp) | スコープの合算、履歴のリング、控え、項目別計測、アセット記録のテスト |

## 3. 全体図

```mermaid
flowchart LR
    SYS["各システム<br>MYE_PROFILE_SCOPE"]
    LOOP["EngineLoop"]
    R["RenderSystem 等<br>AddDraw / ReportGpu"]
    LD["ローダ<br>AssetLoadScope"]
    PROF["prof::<br>g_records / g_history"]
    CAP["g_captures<br>重いフレーム"]
    UI["ProfilerWindow"]
    LOG["logging::<br>g_ring 4096 件"]
    CON["ConsoleWindow<br>StatusBar / ToastCenter"]
    CR["CrashHandler"]
    SYS --> PROF
    LOOP -->|"BeginFrame<br>SetFramePhases"| PROF
    R --> PROF
    LD --> PROF
    PROF --> CAP
    PROF --> UI
    CAP --> UI
    LOG -->|"ReadSince"| CON
    LOG -->|"ReadRecentUnsafe"| CR
```

## 4. 主要な型

### 4.1 `LogEntry`（`Log.h`）

Console ウィンドウが読むリングバッファの 1 要素。固定長の POD。

| 名前 | 型 | 意味 |
|---|---|---|
| `level` | `LogLevel` | `Trace` = 0、`Info` = 1、`Warn` = 2、`Error` = 3 |
| `frame` | `uint64_t` | 記録時の Frame 番号（`SetCurrentFrame` の値） |
| `message` | `char[240]` | null 終端。超えた分は UTF-8 の文字単位で切る |
| `file` | `char[160]` | `__FILE__`。DLL や API 経由のログでは空 |
| `line` | `int32_t` | 行番号。0 は無し |

### 4.2 `prof::ScopeRecord` と `prof::ScopeStat`

`ScopeRecord` は今 Frame の生の記録で、開始順（親 → 子）に並ぶ。`ScopeStat` は「同じ親の下の同名スコープ」を 1 行に合算したもの。1 Frame に Tick が複数回まわると同名が並ぶので合算する。

| 型 | メンバー | 意味 |
|---|---|---|
| `ScopeRecord` | `name` | 呼び出し側が寿命を保証する文字列 |
| | `ms` | 閉じるまでは 0 |
| | `depth` | 入れ子の深さ |
| | `parent` | `FrameScopes()` 内の親の添字。ルートは −1 |
| `ScopeStat` | `name`, `ms`, `calls`, `depth`, `parent` | `ms` は合計、`calls` は合算した回数。親は必ず自分より前にある |

### 4.3 `prof::FramePhases`

Frame の壁時計の内訳。`EngineLoop` が `SetFramePhases` で渡す。単位はすべてミリ秒。

| 名前 | 意味 |
|---|---|
| `reloadMs` | フェーズ 2（ホットリロード） |
| `tickMs` | 全 Tick（フェーズ 3〜5、7） |
| `renderMs` | フェーズ 6（シーン描画の CPU 側） |
| `imguiMs` | フェーズ 8 の ImGui 構築と描画 |
| `presentMs` | Present 呼び出し（vsync 待ちを含む） |
| `ticks` | この Frame で回した Tick 数 |

### 4.4 `prof::FrameRecord`

確定済みの 1 Frame。履歴のリングに固定長で持ち、確定時に確保しない。

| 名前 | 型 | 意味 |
|---|---|---|
| `frameIndex`, `tickIndex` | `uint64_t` | `SetFramePhases` で渡された番号 |
| `frameMs` | `float` | `BeginFrame` の間隔（ミリ秒） |
| `phases` | `FramePhases` | 内訳 |
| `scopeCount`, `scopes` | `int`, `ScopeStat[192]` | 合算後のスコープ |
| `droppedScopes` | `int` | 上限を超えて捨てた記録数 |
| `itemCount`, `items` | `int`, `ItemStat[256]` | エンティティ別の項目 |
| `itemNameCount`, `itemNames` | `int`, `ItemStat[64]` | 名前別の項目 |
| `droppedItems` | `int` | エンティティ別の上限を超えて捨てた組の数 |
| `gpuFrameMs`, `gpuCount`, `gpu` | `float`, `int`, `GpuStat[48]` | GPU 時間 |
| `render`, `renderByView` | `RenderStats`, `RenderStats[4]` | 全ビューの和と viewKey 別 |

### 4.5 `prof::RenderStats`

描画統計。影の draw は本描画の欄に混ぜない。ビュー別の集計の和が累積値と一致する。

| 欄 | 意味 |
|---|---|
| `drawCalls`, `triangles` | 本描画の DrawIndexed 回数と三角形数 |
| `culled` | フラスタムカリングで除外したメッシュ数（M16） |
| `shadowDrawCalls`, `shadowTriangles`, `shadowCascadeDraws[3]` | 影の描画。カスケード別 |
| `shadowCasterCandidates`, `shadowCascadeCasters[3]` | CSM キャスターの候補数とカスケードごとに残った数 |
| `lodDraws[4]`, `lodTriangles[4]` | LOD 段ごとのオブジェクト数と三角形数 |
| `paletteEvaluated`, `paletteReused` | スキンのパレット評価と再利用 |
| `occlusionPhase1Draws`, `occlusionPhase2Draws`, `occluded` | オクルージョンカリング |
| `culledDistance`, `culledScreenSize`, `culledNonMesh`, `unculledGpuEmitters` | 理由別のカリング数 |

### 4.6 その他の型

| 型 | 役割 |
|---|---|
| `GpuStat` | `name`、`ms`、`ran`。`ran = false` は前回値が残っているので表示は灰色、合計に入れない |
| `ItemStat` | `category`、`name`（prof が持つ写し）、`entityIndex`、`entityGeneration`、`ms`、`calls` |
| `ItemScope` | 1 件分の処理を囲む RAII。計測が止まっていれば `start_ = 0` で何もしない |
| `AssetLoadRecord` | `kind`（リテラル）、`name`（UTF-8、160 バイト）、`ms`、`atSeconds` |
| `AssetLoadScope` | 読み込み 1 件を囲む RAII。抜けるときに `RecordAssetLoad` |
| `ScopeTimer` | `PushScope` / `PopScope` の RAII。`MYE_PROFILE_SCOPE(name)` が `__LINE__` 付きの変数名で作る |
| `MemTag` | `General`、`Asset`、`Tick`、`Physics`、`Script`、`Render`、`EditorUi`。確保を処理の種類で分ける札 |
| `MemTagScope` | 札をスコープの間だけ差し替える |
| `MemStats` | `totalAllocs`、`totalFrees`、`liveAllocs`、`totalBytes`、`liveBytes`、`tagAllocs[]`、`tagBytes[]` |

### 4.7 定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kCapacity`（`Log.cpp`） | 4096 | ログのリングの件数。2 のべき乗であること |
| `kFrameHistory` | 240 | 保持する Frame 数（60 fps で 4 秒） |
| `kMaxFrameScopes` | 192 | 1 Frame の合算後スコープ数の上限 |
| `kMaxRawScopes` | 4096 | 1 Frame の生の記録数の上限 |
| `kMaxScopeDepth`（`Profiler.cpp`） | 64 | スコープの入れ子の上限 |
| `kMaxGpuPasses` | 48 | GPU パスの数 |
| `kMaxFrameItems` / `kMaxFrameItemNames` | 256 / 64 | 項目別計測の行数 |
| `kItemSlots`（`Profiler.cpp`） | 1024 | エンティティ別のハッシュ表のスロット数。負荷率 25% 以下 |
| `kMaxAssetLoads` / `kAssetNameLength` | 256 / 160 | アセット記録の件数と名前のバイト数 |
| `kMinAssetLoadMs` | 0.05 ミリ秒 | これ未満は記録しない |
| `kMaxCaptures` | 32 | 重いフレームの控えの件数 |
| `kRenderStatsViewSlots` / `kRenderStatsLodSlots` / `kRenderStatsCascadeSlots` | 4 / 4 / 3 | 描画統計の配列の大きさ |

## 5. 主要な関数

### 5.1 検証とログ

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `MYE_CHECK(expr)` / `MYE_CHECKF(expr, fmt, ...)` | 条件が偽なら `CheckFailed` | エンジン全体 |
| `detail::CheckFailed` | 詳細を 512 バイトへ整形 → `MYE_LOG_ERROR("CHECK failed: ...")` → デバッガ接続時だけ `__debugbreak()` | マクロ |
| `logging::WriteSrcV` | 1024 バイトへ整形 → `[LEVEL] 本文` を `EmitUtf8` で出力 → `g_mutex` の下でリングへ書く | `MYE_LOG_*`、`Write`、`WriteV` |
| `logging::SetCurrentFrame` | `g_currentFrame` を更新 | `EngineLoop.cpp` |
| `logging::ReadSince(cursor, out, maxOut)` | 上書き済みなら `cursor` を最古へ進め、続きを写す | `ConsoleWindow.cpp`、`StatusBar.cpp`、`ToastCenter.cpp`、`StartupSplash.cpp`、各 SelfTest |
| `logging::ReadRecentUnsafe` | ロックを取らず直近を古い順に写す | `CrashHandler.cpp` |
| `logging::TotalWritten` / `Clear` | 通し番号の取得と 0 戻し | — |

`EmitUtf8` は UTF-8 を UTF-16 に変えて `OutputDebugStringW` に渡す。標準出力がコンソールなら `WriteConsoleW`、リダイレクトやパイプなら UTF-8 のまま `fputs` する。`SetConsoleOutputCP(CP_UTF8)` を使わない理由は、コードページがコンソール側の状態でプロセス終了後も残り、`AttachConsole` で相乗りした親の cmd を壊すからとコメントにある。

### 5.2 プロファイラ

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `BeginFrame()` | 初回に履歴と控えを確保 → 前 Frame を `SealFrame` で確定（一時停止中は確定しない）→ 今 Frame の記録と描画統計を空にする | `EngineLoop.cpp`、ベンチマークと SelfTest |
| `PushScope(name)` / `PopScope()` | 下記 | `ScopeTimer` |
| `SetFramePhases(phases, frameIndex, tickIndex)` | 次の `BeginFrame` が確定する Frame に付ける | `EngineLoop.cpp` |
| `ReportGpu(name, ms, ran)` | 同名があれば上書き（後勝ち）、なければ追加 | 描画側 |
| `AddDraw` / `AddCulled` / `AddShadowDraw` / `AddRenderStats` | `Accumulate` で累積値と現在ビューの両方に加算 | 描画パス |
| `SetRenderStatsView(viewKey)` | 範囲外は 0 番 | `RenderSystem::Render` の先頭 |
| `AddItemSample` | 下記 | `ItemScope` |
| `RecordAssetLoad(kind, name, ms)` | 0.05 ミリ秒未満は捨てる → `g_assetMutex` の下でリングへ | `AssetLoadScope` |
| `History(age)` / `Capture(index)` | 範囲外は `g_emptyFrame` | Editor |
| `GetMemoryStats()` | atomic を読む | Editor |

## 6. 処理の流れ

### 6.1 Frame の確定

```mermaid
sequenceDiagram
    participant L as "EngineLoop"
    participant P as "prof"
    participant H as "g_history"
    L->>P: BeginFrame()
    P->>H: SealFrame(now) 前 Frame を確定
    P->>P: 記録・GPU・描画統計を空に
    L->>P: MYE_PROFILE_SCOPE で Push / Pop
    L->>P: SetFramePhases(phases, frame, tick)
    L->>P: 次の BeginFrame()
    P->>H: AggregateScopes して 1 件書く
    alt frameMs が閾値を超えた
        P->>P: g_captures へ写す
    end
```

`SealFrame` は Frame を確定するたびに、`frameMs > g_captureThresholdMs` なら `FrameRecord` を丸ごと `g_captures` へコピーする。履歴は 4 秒で流れるので、まれな引っかかりを後から開けるようにするためである。

### 6.2 スコープの記録

`PushScope` は、記録が残っている直近の祖先を親にする。記録数が `kMaxRawScopes` に達したスコープは `record = -1` で記録せず、`g_droppedScopes` を数える。入れ子が `kMaxScopeDepth` を超えても `g_stackTop` は増やし続け、`PopScope` で対になるように減らす。

## 7. アルゴリズム解説

### 7.1 スコープの合算（`AggregateScopes`）

生の記録を開始順に走査し、`(親の合算後の添字, 名前)` が同じ行を探して足す。親は必ず子より前に現れるので、生の添字から合算後の添字への表 `rawToStat` を前から順に引ける。親が上限で落ちた子は数えない。行の探索は線形なので、生の記録数 n と合算後の行数 m に対して O(n·m)。m の上限は 192。`rawToStat` は 4096 要素の関数内 static で、スタックに置くには大きいとコメントにある。

### 7.2 項目別の計測（`AddItemSample`）

エンティティ別の表は開番地法（線形探査）のハッシュ表で引く。スクリプト呼び出しごとに線形探索すると、計測自体が測りたい時間を歪めるためとコメントにある。

```cpp
const uint64_t mixed = (reinterpret_cast<uintptr_t>(name) >> 3) * 0x9E3779B97F4A7C15ull
                       ^ (static_cast<uint64_t>(entityIndex) * 0xC2B2AE3D27D4EB4Full);
uint32_t slot = static_cast<uint32_t>(mixed >> 40) & (kItemSlots - 1);
```

キーは名前のポインタとエンティティ。分類はハッシュに混ぜず文字列として比べる。Debug では文字列プールが無効で、同じ綴りのリテラルでも呼び出し箇所ごとにアドレスが違いうるためである。表に残す名前は `InternName` で `std::deque<std::string>` に写す。deque なので要素のアドレスは変わらず、ホットリロードでスクリプト型の文字列が解放されても履歴の名前は壊れない。名前別の表は種類が少ないので線形探索で足りる。

### 7.3 メモリ計測（`MemoryTrack.cpp`）

`operator new` は `malloc` で確保し、回数、要求サイズ、`_msize(p)` を atomic に足す。`operator delete` は回数と `_msize(p)` を足してから `free` する。生存バイト数は確保側と解放側の `_msize` の和の差である。ブロックにヘッダを付けないのはアライメントを崩さないためで、要求サイズで引かないのは解放側が要求サイズを知らないためである。`_msize` のコストは実測で 1 回あたり 10 ナノ秒前後とコメントにある。札別に出せるのは確保の回数とバイト数だけで、札別の生存量は出せない。

## 8. 前提と落とし穴

- **`MYE_CHECK` は Release でも消えない。** 条件式は両構成で評価され、失敗時の処理も同じ。ロジックをこのマクロの有無で分岐させてはならない（`Check.h`、§11.2）。
- **★`ReadRecentUnsafe` は意図的に無施錠。** 落ちたスレッドが `g_mutex` を握ったままクラッシュハンドラへ来ることがあり、そこでロックするとデッドロックして報告が残らない。1 行乱れる方がましという判断である。`utf8::CopyTruncated` が常に終端を書き、読み出し側も最終バイトを `'\0'` にするので暴走しない。通常の読み出しには使わない。
- **プロファイラのスコープ・描画統計・履歴はメインスレッド専用。** ロックを持たない。ジョブのワーカーから呼ばない。アセット読み込みの記録だけは焼き込み用スレッドから呼ばれうるので `g_assetMutex` で守る。
- **スコープ名の寿命。** `ScopeRecord::name` はリテラルか、Frame をまたいでアドレスが変わらない文字列であること。
- **メモリ札の実体は `Profiler.cpp` に置く。** `MemoryTrack.cpp` に置くと、札を立てるだけのコード（`EngineLoop`、`TickRunner`）が new/delete のフックまでリンクに引き込み、フックを使わない実行ファイル（Runtime、Server）の確保経路が変わるためとコメントにある。
- **GameLogic.dll の確保は数えない。** Engine.lib をリンクしない別の CRT モジュールだからである。
- **`GetMemoryStats` の生存バイト数は瞬間的にずれる。** 2 つの atomic を別々に読むため。負になる場合だけ 0 に丸める。
- **計測値をシミュレーションに使わない。** プロファイラの値は決定的でない。

## 9. テスト

[`ProfilerSelfTest.cpp`](../../../../../src/Engine/Core/Diagnostics/ProfilerSelfTest.cpp) が次を確かめる。

| 項目 | 固定している性質 |
|---|---|
| 生の記録 | `PushScope` 1 回につき 1 件。開始順で、`parent` と `depth` が正しい |
| 合算 | 同じ親の下の同名だけが 1 行になる。親の違う同名は別の行。どの行も親より後にある |
| 確定 | `frameIndex`、`tickIndex`、`phases` が確定 Frame に付く。`History(1)` が 1 つ前 |
| 上限 | 生の記録は `kMaxRawScopes` で止まり、超過分を数える |
| 履歴のリング | `kFrameHistory` 件で頭打ち。巻き戻り後の最古と最新、範囲外は空 |
| GPU | 確定 Frame に入り、次の Frame では空になる |
| 一時停止 | 停止中は履歴が進まない |
| 控え | 閾値未満は控えない。`kMaxCaptures` で頭打ちして古い順に並ぶ。閾値 0 で止まる。`ClearCaptures` で空 |
| 項目別 | (分類, 名前, エンティティ) ごとに 1 行。綴りが同じ別バッファの名前は合算。名前の写しが呼び出し側より長生き。上限超過を数える |
| アセット記録 | 0.05 ミリ秒未満は記録しない。新しい順。長い名前は末尾側を残し、UTF-8 の途中から始めない。`kMaxAssetLoads` で頭打ち |

描画統計のビュー別の和は Engine 層の `RenderStatsSelfTest.cpp` が確かめる（ファイルの存在は Grep で確認。内容は未確認）。

## 10. 関連

- [Core/Jobs](../Jobs/README.md) — ワーカーの時間統計
- [Core/Util](../Util/README.md) — `utf8::CopyTruncated`
- [Engine/Engine/Loop](../../Engine/Loop/README.md) — `BeginFrame` と `SetFramePhases` の呼び出し
- [Engine/Platform](../../Platform/README.md) — `CrashHandler`
- [Core](../README.md)
