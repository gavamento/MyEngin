# Engine/Session — セッション型、システム入力、出自情報

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Session/`](../../../../../src/Engine/Engine/Session/) |
| 層 | Engine（sim 側） |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §11.3（Replay Consistency Test）、[AGENTS.md](../../../../../AGENTS.md) 第 4.2 章、第 8 章「版」 |
| 確認したコミット | `2863e97` |

## 1. 役割

専用サーバ（M81）のセッションを、sim の側から見た型と純関数を置くフォルダ。

- `SessionConfig`、`SimProvenance`、`SnapshotMeta`: `.rep`（v9）とスナップショットに載る POD
- システム入力（参加・離脱）の型 `SystemEvent` / `SystemInputTick` と、その適用 `ApplySystemInput`
- レーンの状態 `SessionLanes`（sim 状態。`Scene` が持つ）
- 締め切りに遅れた入力の代替、クライアントの予測入力
- 出自情報（「同じものを走らせているか」の指紋）の算出と照合（M81c）
- `content_manifest.json`（assets の中身のハッシュ）の書き出しと読み込み

受け持たないこと:

- 通信、ハンドシェイク、ロールバック → `src/Engine/Engine/Net/`（`ServerSession`、`ClientSession`、`NetSession`）
- `.rep` の読み書き → `src/Engine/Engine/Replay/`
- Tick の中で `ApplySystemInput` を呼ぶ順序 → `src/Engine/Engine/Loop/TickRunner.cpp`

★このフォルダは sim 側で、`Net/` を include しない。`Net/` → `Session/` の依存は許可、逆は `tools/check_rules.ps1` の規則 13-b が禁止する（ヘッダのコメント）。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`SessionTypes.h`](../../../../../src/Engine/Engine/Session/SessionTypes.h) / [`.cpp`](../../../../../src/Engine/Engine/Session/SessionTypes.cpp) | セッションの POD、システム入力の適用、レーンの割り当て、代替入力と予測入力 |
| [`Provenance.h`](../../../../../src/Engine/Engine/Session/Provenance.h) / [`.cpp`](../../../../../src/Engine/Engine/Session/Provenance.cpp) | engine / game / schema / content の各指紋、`content_manifest.json`、照合 |
| [`SessionSelfTest.h`](../../../../../src/Engine/Engine/Session/SessionSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Session/SessionSelfTest.cpp) | レーン状態、`.rep` v9、スナップショット、出自情報のテスト |

## 3. 全体図

```mermaid
flowchart TD
    SS["Net: ServerSession"] -->|"SystemInputTick を確定"| CTX["ctx.systemInput / ctx.inputs"]
    SS -->|"SubstituteLateInput"| CTX
    CS["Net: ClientSession"] -->|"PredictLaneInput"| PRED["予測入力 (確定値ではない)"]
    CTX --> TR["TickRunner"]
    TR -->|"ApplySystemInput"| SL["SessionLanes<br>(Scene が持つ sim 状態)"]
    SL --> HASH["ワールドハッシュ / SimSnapshot"]
    REP["Replay / CrashRing / NetProtocol"] -->|"NormalizeSystemInput"| CTX
    SI["Loop: SimInit"] -->|"MakeSimProvenance"| PV["SimProvenance"]
    PV -->|"CompareProvenance"| NET["Net: 接続時の照合"]
    RC["ResolveContentHash"] --> PV
    DLL["HotReload: DllReloader<br>HashFileBytes"] --> PV
```

## 4. 主要な型

すべて POD で、バイト列がそのまま `.rep`（v9）に載る。★レイアウトを変えたら `kReplayFileVersion` を上げる（ヘッダのコメント）。サイズは `static_assert` で固定している。

### `SessionRole`

`enum class SessionRole : uint32_t { None = 0, Host = 1, Join = 2, Server = 3, Client = 4 }`。`NetRole` の生値と同じ数値で、記録者の役割を表すだけである。再生結果は role に依存しない。`RoleHasSystemInput(role)` は Server と Client で真になり、`.rep` ヘッダの flags とハッシュの SessionLanes 節のゲートに使う。

### `SessionConfigBits`

決定性に効く起動オプション。「ビット同一のはず」と分かっているものも入れる。食い違ったまま desync を追うより、入口で弾くほうが安いからである。

| 定数 | 値 | 起動オプション |
|---|---|---|
| `kCfgSynthInput` | `1u << 0` | `--synth-input` |
| `kCfgJobs` | `1u << 1` | Job の有無 |
| `kCfgSimCache` | `1u << 2` | sim キャッシュ |
| `kCfgCookCache` | `1u << 3` | クックキャッシュ |
| `kCfgAllowGameMismatch` | `1u << 4` | `--allow-game-mismatch`。照合の方針なので `--rep-diff` と接続時の照合では無視する |
| `kCfgComputeForceCpu` | `1u << 5` | `--compute-force-cpu` |

### `SessionConfig`（88 バイト）

セッション開始時に確定し、走行中は変えない。0 は「不明 / 未設定」の予約値。

| メンバー | 型 | 意味 |
|---|---|---|
| `role` | `uint32_t` | `SessionRole` |
| `playerCount` | `uint32_t` | 最大人数（入力レーン数） |
| `tickRate` | `uint32_t` | 60 固定（照合用） |
| `inputDelay` | `uint32_t` | 入力遅延（Tick） |
| `deadlineTicks` | `uint32_t` | サーバの確定待ちの締め切り（Tick） |
| `rejoinTimeoutTicks` | `uint32_t` | 切断レーンの予約期間（Tick） |
| `configBits` | `uint32_t` | 上の `SessionConfigBits` |
| `referenceW`, `referenceH` | `uint32_t` | UI 基準解像度 |
| `pad0` | `uint32_t` | 明示パディング |
| `seed` | `uint64_t` | 乱数の seed |
| `fontMetricsHash` | `uint64_t` | フォント計量のハッシュ |
| `reserved` | `uint64_t[4]` | 予約 |

### `SimProvenance`（48 バイト）

| メンバー | 型 | 意味 |
|---|---|---|
| `engineVersion` | `uint64_t` | git 記述子のハッシュ（ビルド ID）。0 = 不明 |
| `protocolVersion` | `uint32_t` | Net 層の版（呼び出し側が渡す） |
| `apiVersion` | `uint32_t` | `MYE_API_VERSION` |
| `schemaVersion` | `uint32_t` | `ComputeSchemaVersion()` |
| `replayVersion` | `uint32_t` | `kReplayFileVersion` |
| `gameVersion` | `uint64_t` | ロードした `GameLogic.dll` のバイト列ハッシュ |
| `contentHash` | `uint64_t` | assets の中身のハッシュ |
| `initialSnapshotHash` | `uint64_t` | 開始スナップショット blob のハッシュ |

★`engineVersion` は製品の版 `kEngineVersion`（[Engine/App](../App/README.md)）とは別物で、git から作るビルド ID である。AGENTS.md 第 8 章も「Provenance の engineVersion は製品の版とは別に管理する」と定めている。

### `SnapshotMeta`（168 バイト）

スナップショットの素性。`tick`（回し始める Tick）、`worldHash`、`blobHash`、`lastEventSeq`、`config`、`provenance`。RNG は持たない（blob の World 節が真値）。

### システム入力

| 型 | メンバー | 意味 |
|---|---|---|
| `SystemEventKind` | `None` / `Join` / `Leave` / `Rejoin` / `Release` | イベントの種類（`uint8_t`） |
| `SystemEvent`（24 バイト） | `eventSeq` | セッション全体で単調増加、1 始まり |
| | `playerId` | 初回 Join の `eventSeq` |
| | `kind`, `lane`, `pad[6]` | `lane` は Leave / Release では対象の指定、Join / Rejoin では無視 |
| `SystemInputTick`（200 バイト） | `eventCount`, `pad`, `events[8]` | 1 Tick 分。`events[eventCount..]` と `pad` は 0 |

`kMaxSystemEventsPerTick` = 8。

### レーン状態

| 型 | メンバー | 意味 |
|---|---|---|
| `LaneState` | `Empty = 0` / `Connected = 1` / `Reserved = 2` | レーンの状態 |
| `LaneSlot` | `state`, `pad`, `playerId` | Empty なら `playerId` = 0 |
| `SessionLanes` | `systemInput` | 1 = この記録はシステム入力を持つ。ハッシュの SessionLanes 節のゲート |
| | `appliedCount` | 直近の `ApplySystemInput` で適用したイベント数 |
| | `lastEventSeq` | 適用済みの最後の `eventSeq` |
| | `lanes[kMaxPlayers]` | 各レーン |
| | `applied[8]` | 直近に適用されたイベントの写し（`lane` は割り当て結果）。ゲームが「この Tick の参加・離脱」として読む |

`SessionLanes` は暗黙のパディングを持たず、trivially copyable であることを `static_assert` で確かめている。`kNoLane` = -1。

`systemInput` のゲートを持つ理由: システム入力の無い記録のハッシュ列を 1 ビットも動かさないためである。

## 5. 主要な関数

### `ApplySystemInput`

`void ApplySystemInput(SessionLanes& lanes, const SystemInputTick& input)`

Tick 頭にシステム入力を適用する純関数。サーバ、クライアント、再生で同じ判定になる。呼び出し元は `TickRunner.cpp`（`ctx.hasSystemInput` のとき、アクション評価の前に 1 回）と `ServerSession.cpp`。

1. `appliedCount` と `applied` を 0 にする。
2. `eventCount` が 8 を超えれば ERROR を出して 8 に丸める。
3. イベントを `eventSeq` の昇順に `std::stable_sort` した写しで処理する（同じ `eventSeq` は入力順を保つ）。入力の並びに依らず同じ結果にするためである。
4. `eventSeq` が 0 か `lastEventSeq` 以下なら、重複・順序逆転として無視する（状態も `lastEventSeq` も動かさない）。
5. それ以外は、イベントが無効でも `lastEventSeq` を進める。サーバが発行した番号と適用側の欠番検出を食い違わせないためである。
6. 種類ごとに状態を遷移させ、成功したものだけを `applied` に積む。

不正なイベントは ERROR ログを出して無視する。`MYE_CHECK` で止めないのは、全員で同じ判定になる純関数の中の出来事だからである（ヘッダのコメント）。

```mermaid
stateDiagram-v2
    [*] --> Empty
    Empty --> Connected: Join (最小の Empty レーン)
    Connected --> Reserved: Leave (lane と playerId が一致)
    Reserved --> Connected: Rejoin (playerId の Reserved レーン)
    Reserved --> Empty: Release (lane と playerId が一致)
```

| 種類 | 有効の条件 | 無視される例 |
|---|---|---|
| Join | `playerId` ≠ 0、どのレーンにも居ない、Empty のレーンがある | 満員、同じ `playerId` が Connected / Reserved |
| Leave | `lane` < 4 で Connected かつ `playerId` 一致 | 存在しないレーン |
| Rejoin | `playerId` の Reserved レーンがある | 予約が無い |
| Release | `lane` < 4 で Reserved かつ `playerId` 一致 | Connected のレーン |

### `AllocateLane` / `DefaultLanesFor`

`AllocateLane` は Empty のレーンのうち番号が最小のものを返し、満員なら `kNoLane`。Reserved のレーンは割り当てない。`DefaultLanesFor(playerCount)` はシステム入力の無い構成（オフライン / P2P）の既定で、`[0, playerCount)` を Connected（`playerId` 0）にする。`playerCount` は `kMaxPlayers` に丸める。呼び出し元は `EngineApiTable.cpp`。

### `SubstituteLateInput` / `PredictLaneInput`

| 関数 | 用途 | 0 にする欄 | 繰り返す欄 |
|---|---|---|---|
| `SubstituteLateInput(prev)` | サーバが締め切りを超えたレーンの確定入力にする（`ServerSession.cpp`） | `chars`、`charCount`、`mouseDeltaX/Y`、`wheelDelta` | それ以外 |
| `PredictLaneInput(latest)` | クライアントが他レーンの未着 Tick を予測する（`ClientSession.cpp`） | `chars`、`charCount`、`wheelDelta` | `mouseDeltaX/Y` を含むそれ以外 |

消費型の欄（[Platform の Input.md](../../Platform/Input.md) の「量」）をそのまま繰り返すと、文字が 2 回打たれ、視点が 2 回回る。予測では視点の回転を繰り返す。回転は連続しやすく、0 にすると外れるからである。予測は確定値に入らず sim の正しさに関係しないので、当たりやすさだけで決めてよい。サーバの代替は確定値になるので `SubstituteLateInput` のままにする（ヘッダのコメント）。

### `NormalizeSystemInput` / `FirstDifferentSystemInputField`

`NormalizeSystemInput` は `eventCount` を 8 に丸め、`events[eventCount..]` と各イベントの `pad` を 0 にした写しを返す。`.rep` やパケットへ書く前に通し、バイト列を決定的にする。呼び出し元は `Replay.cpp`、`CrashRing.cpp`、`NetProtocol.cpp`、`NetRollback.cpp`。

`FirstDifferentSystemInputField` は 2 つの `SystemInputTick` の最初の食い違いの項目名（例 `"systemInput.eventCount"`）を返す。`--rep-diff` 用（`Replay.cpp`）。

### 出自情報の各指紋

| 関数 | 出力 | 算出 |
|---|---|---|
| `EngineBuildGit()` | git 記述子 | ビルド時の `MYE_GIT_HASH`（無ければ `"unknown"`） |
| `EngineVersionFromGit(git)` | `uint64_t` | 空か `"unknown"` なら 0、それ以外は `HashStr(git)`（0 になったら 1） |
| `IsDirtyGit(git)` | `bool` | `"-dirty"` で終わるか。dirty 同士は中身が違っても一致してしまう |
| `HashFileBytes(path)` | `uint64_t` | ファイル全体の FNV-1a（1 MiB ずつ）。読めなければ 0、0 になったら 1。`DllReloader.cpp` が GameLogic.dll に使う |
| `ComputeSchemaVersion()` | `uint32_t` | `HashStr("mye.schema.v1")` に `kSimSnapshotVersion`、`sizeof(InputSnapshot)`、`kReplayFileVersion` を `HashCombine` し、上位と下位の 32 ビットを XOR |

★Debug と Release で同じ値でなければならない項目（engine / content / schema）は、構成名・コンパイラ・最適化に依存させない（ヘッダのコメント）。

### contentHash と `content_manifest.json`

| 関数 | 処理 |
|---|---|
| `IsContentExcludedExtension(ext)` | 描画・音声専用の拡張子か（ASCII で小文字化して比較） |
| `CollectContentEntries(assetsRoot, out)` | 対象ファイルを列挙してハッシュを取り、正規化パスの順に整列する。読めないファイルがあれば false |
| `FoldContentEntries(entries)` | エントリ列を 1 つの 64 ビット値に畳む |
| `WriteContentManifest(path, assetsRoot, outHash)` | `version` = 1、`contentHash`、`fileCount`、`files[]` の JSON（タブ字下げ）を書く。呼び出し元は `EngineCli.cpp` の `RunWriteContentManifestCli` |
| `ReadContentManifest(path, outHash, outFileCount)` | エントリを畳み直して記録値と一致したときだけ true |
| `ResolveContentHash(assetsRoot)` | assets 直下に manifest があれば読み、使えなければ計算する。所要時間をログに出す。失敗は 0 |

除外する拡張子（`kExcludedExtensions`）: 画像 `.png` `.jpg` `.jpeg` `.tga` `.dds` `.hdr` `.bmp`、シェーダ `.hlsl` `.hlsli` `.surface` `.cso`、音声 `.wav` `.ogg` `.mp3` `.flac`、フォント実体 `.ttf` `.otf`。sim はこれらを読まない（コメント）。除外は明示リスト方式で、新しい資産の種類は既定で対象に入る。多めに含めるのは安全側だからである。

ほかに除外するもの:

- 除外する種類の `.meta`（`x.png.meta`、`x.dds.meta`）。DDS の一括クックや初回起動で `.meta` が増えても contentHash が動かないようにする。その他の `.meta` は GUID を持つので対象に残す。
- `content_manifest.json` 自身とその `.meta`（自己参照になる）。
- `boot_scene.json.meta`。配布先の初回起動で AssetDatabase が付けるので、焼いた時点の値と食い違わないようにする。`boot_scene.json` 自身は対象。
- `scripts/generated/` 以下。起動のたびに `schema::WriteCSharpBindings` が書き直す派生物で、Server は書かないので、対象にすると「Runtime を一度起動したか」で contentHash が割れる。

`ReadContentManifest` は手で編集された manifest を黙って信用しないために畳み直すが、配布物の中身との照合まではしない。改ざん検知は対象外である（コメント）。

### `MakeSimProvenance` / `FormatProvenance`

`MakeSimProvenance(dllHash, contentHash, protocolVersion)` は上の各値を集めて `SimProvenance` を作る。`initialSnapshotHash` は 0 のまま返す。呼び出し元は `SimInit.cpp`（`dllReloader.LoadedGameVersion()` と、必要なときだけ `ResolveContentHash(assetsRoot)` を渡す）。`FormatProvenance` は起動ログ 1 行 `[provenance] engine=... game=... content=... api=... schema=... proto=... rep=...` を作る。

### `CompareProvenance`

`ProvenanceMismatch CompareProvenance(const SimProvenance& a, const SimProvenance& b, bool allowGameMismatch = false)`

次の順に比べ、最初に食い違った項目だけを返す。全部並べるより原因が 1 行で読めるからである。

```mermaid
flowchart LR
    P["protocolVersion"] --> A["apiVersion"] --> R["replayVersion"] --> S["schemaVersion"] --> E["engineVersion"] --> G["gameVersion"] --> C["contentHash"] --> I["initialSnapshotHash"] --> N["None"]
```

- `engineVersion` と `contentHash` が双方 0（不明）なら WARN を出して一致扱い。片方だけ 0 なら不一致。
- `allowGameMismatch`（`--allow-game-mismatch`）のときは `gameVersion` の不一致だけを WARN に落とす。

呼び出し元は `NetSession.cpp`、`ServerSession.cpp`、`ClientSession.cpp`。結果は `NetRejectFromProvenance` で接続拒否の理由に変換される。照合項目はここ 1 本から導き、2 か所で管理しない（ヘッダのコメント）。`ProvenanceMismatchName` は表示名（例 `"GameLogic.dll"`、`"assets content"`）を返す。

## 6. 処理の流れ

サーバの 1 Tick で、システム入力が sim に入るまで。

```mermaid
sequenceDiagram
    participant SV as "ServerSession"
    participant ST as "SessionTypes"
    participant TR as "TickRunner"
    participant SC as "Scene"
    SV->>ST: SubstituteLateInput (締め切り超過のレーン)
    SV->>ST: ApplySystemInput (サーバ側のレーン状態)
    SV-->>TR: ctx.inputs[] + ctx.systemInput
    TR->>SC: lanes.systemInput = 1
    TR->>ST: ApplySystemInput(scene.Lanes(), ctx.systemInput)
    TR->>TR: InputActions::Evaluate ...
```

入力の流れの約束（`SessionTypes.h` の冒頭）: 呼び出し側が Tick ごとに `InputSnapshot[kMaxPlayers]` と `SystemInputTick` を確定させ、`RunOneTick` が `ApplySystemInput` を 1 回呼ぶ。実時間・受信順・SDK 由来の値はここへ入れない。

## 7. アルゴリズム解説

### contentHash の畳み込み

1. assets を再帰走査し、除外規則を通ったファイルごとに FNV-1a（`HashBytes`、初期値 `kFnvOffset`）を 1 MiB ずつ読んで計算する。
2. パスは assets ルート相対・`/` 区切り・ASCII 小文字に正規化する。ロケール依存の `towlower` は使わない（全環境で同じ並びにするため）。
3. 走査順はファイルシステム依存なので、正規化パスのバイト順（同じなら size、hash）で整列し直す。
4. $h_0 =$ `HashStr("mye.content.v1")` から始め、各エントリについて パスの長さ → パスのバイト列 → size → hash の順に `HashCombine` / `HashBytes` で畳む。最後に 0 なら 1 にする（0 は「不明」の予約値）。

パスの長さを先に混ぜるので、パスの区切りが曖昧になる衝突（`"ab"+"c"` と `"a"+"bc"`）を避けられる。計算量はファイル数 N と総バイト数 B に対して O(B + N log N)。

## 8. 前提と落とし穴

- **POD とレイアウト**: `SessionConfig`（88）、`SimProvenance`（48）、`SnapshotMeta`（168）、`SystemEvent`（24）、`SystemInputTick`（200）は `.rep` の一部。変えたら `kReplayFileVersion` を上げる。パディングは 0 にしてから書く（`NormalizeSystemInput`）。
- **依存の向き**: `Session/` から `Net/` を include しない（規則 13-b）。
- **純関数性**: `ApplySystemInput` などはログ以外の副作用を持たず、受信順や実時間を読まない。イベントの順序は `eventSeq` で決め、入力配列の並びに依らない。
- **製品の版との区別**: `SimProvenance::engineVersion` は git 由来のビルド ID。`kEngineVersion` を上げても変わらず、逆も同じ。
- **contentHash の除外**: sim が読む新しい資産を除外リストの拡張子で作ると、中身が違っても照合を通ってしまう。
- **dirty ビルド**: `-dirty` の記述子同士は中身が違っても一致する。`IsDirtyGit` で検出できる。

## 9. テスト

[`SessionSelfTest.cpp`](../../../../../src/Engine/Engine/Session/SessionSelfTest.cpp) の `RunSessionSelfTest`（スイート名 `session`、Fast 層）。`.rep` と SimSnapshot の経路も含む。

| 区分 | 固定している性質 |
|---|---|
| 型のサイズ | `SystemEvent` 24、`SystemInputTick` 200、`kMaxSystemEventsPerTick` 8 |
| S1 レーン状態 | Join でレーン 0..3 が埋まり、満員なら無視。Leave で Reserved、Reserved は割り当てられない。Rejoin で戻る。Release 後の Join は最小の空きレーン。不正なイベントは状態を変えない。重複 seq は無視。8 件を超える入力は丸める。`SubstituteLateInput` は量の欄だけ 0、`PredictLaneInput` は生デルタを残す。`DefaultLanesFor` は `kMaxPlayers` に丸める |
| S2 `.rep` v9 | システム入力の有無それぞれで読み書きできる。未知のヘッダ flags と `eventCount` > 8 を拒む。v8 は読め、v7 と新しすぎる版は拒む。`--rep-diff` は `SessionConfig.role` を無視する。重なった区間だけの比較 |
| R4 逐次書き出し | 逐次と一括で同じバイト列。途中で切れたファイルの回復、スナップショット内で切れたファイルの拒否 |
| S3 スナップショット | `SessionLanes` が往復し、再撮影でバイト一致。SES 節がある。ゲートが立たないダンプに SessionLanes の行が出ない。`CrashRing` がシステム入力付きで書ける |
| D9 | ヘッダの RNG が埋め込みスナップショットと違えば拒む |
| P1 engineVersion | `"unknown"` と空は 0。dirty は別の値になり検出できる。`MakeSimProvenance` がこのビルドの値を運ぶ |
| P2 照合 | gameVersion はバイト列ハッシュ（同じなら一致、無いファイルは 0）。各項目が自分の名前で報告される。`--allow-game-mismatch` は game だけを落とし、content の不一致は隠さない。双方 0 は一致、片方 0 は不一致。schemaVersion は安定。`--rep-diff` は allow ビットを無視し、他の configBits は比べる |
| P3 contentHash | 除外拡張子（大文字小文字を問わない）。scenes・prefab・`.meta`・未知の種類は含む。除外ファイルの変更・追加で値が変わらない。除外種類の `.meta` は数えない。`scripts/generated/` は数えない。manifest の往復と、畳み直しの不一致の検出 |

## 10. 関連

- [Engine/App](../App/README.md) — 製品の版 `kEngineVersion`、`--write-content-manifest`
- [Engine/Net](../Net/README.md) — `ServerSession` / `ClientSession` / `NetSession`
- [Engine/Replay](../Replay/README.md) — `.rep` v9 と `CrashRing`
- [Engine/Loop](../Loop/README.md) — `TickRunner`、`SimInit`
- [Platform の Input.md](../../Platform/Input.md) — `InputSnapshot` と `kMaxPlayers`
- [engine_spec.md](../../../../../engine_spec.md) §11.3
