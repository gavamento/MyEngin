# CrashRing — クラッシュ時に書き出す .rep のリング

| 項目 | 内容 |
|---|---|
| 対象ソース | [`CrashRing.h`](../../../../../src/Engine/Engine/Replay/CrashRing.h)、[`CrashRing.cpp`](../../../../../src/Engine/Engine/Replay/CrashRing.cpp)、[`CrashRingSelfTest.cpp`](../../../../../src/Engine/Engine/Replay/CrashRingSelfTest.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §11.3、§11.4（desync バンドル） |
| 確認したコミット | `2863e97` |

[Replay の入口](README.md) に戻る。

## 1. 役割

「直近のスナップショット 1 枚 + そこから今までの全 Tick の入力」を、常に `.rep` ファイルのバイト列そのままの形でメモリに持つ。プロセスが落ちたとき、クラッシュハンドラがするのは、このバイト列をファイルへ書くことだけである。確保もロックも直列化も走らない（`CrashRing.h`）。

書き出した `crash.rep` は埋め込みスナップショット付きの普通の `.rep` なので、`--replay-verify` でそのまま再生できる。ネット対戦の desync バンドル（`local.rep`）も同じイメージを使う（[Net](../Net/README.md)）。

`TimeTravel` とは器を分けている。理由の背景は `docs/history/physics-replay.md` の「Replay/CrashRing.h — TimeTravel と器を分けた理由」にある。

## 2. 全体図

`image_` の中身（`.rep` と同じ並び）:

```mermaid
flowchart LR
    H["MyeReplayHeader<br>tickCount が公開の境界"] --> S["スナップショット<br>snapshotBytes_"]
    S --> R0["レコード 0"]
    R0 --> R1["レコード 1"]
    R1 --> RK["... tickCount 本"]
    RK --> F["未使用の領域<br>maxTicks 本まで確保済み"]
```

`recordBase_` がレコード 0 本目のオフセット、`RecordBytes()` が 1 本の長さである。

## 3. 主要な型

### 3.1 `CrashRingConfig`

| メンバー | 型 | 既定値 | 意味 |
|---|---|---|---|
| `snapshotInterval` | `uint64_t` | 600 Tick（10 秒） | 何 Tick ごとにスナップショットを撮り直すか。撮り直すとレコードは 0 本に戻る |
| `hashInterval` | `uint64_t` | 60 Tick | `CrashRing` 自身がハッシュを要求する間隔。入力は全 Tick 保存する |
| `maxTicks` | `size_t` | 720 | レコードの上限。到達したら次の境界で撮り直す |
| `playerCount` | `uint32_t` | 1 | 入力レーン数。レコード長を決めるので `Begin` より前に確定させる |
| `session` | `SessionConfig` | `{}` | role が Server か Client ならレコードに `SystemInputTick` が付く |

ネットや `TimeTravel` が要求した Tick のハッシュは `EngineLoop` で共有され、間隔外でも記録される（`hashInterval` のコメント）。

### 3.2 `CrashRing` のメンバー変数

| メンバー | 型 | 意味 |
|---|---|---|
| `config_` | `CrashRingConfig` | 設定 |
| `enabled_` | `bool` | 有効 |
| `ready_` | `bool` | イメージが `.rep` として一貫している。撮影中は `false`。ハンドラはこれだけを見る |
| `inFlight_` | `bool` | 走行中の Tick のレコードがある（ハッシュ未確定） |
| `snapshotTick_` | `uint64_t` | 保持スナップショットの Tick |
| `nextTick_` | `uint64_t` | 次に来るはずの Tick。ずれたら撮り直す |
| `ticksSinceSnapshot_` | `uint64_t` | 撮影からの Tick 数 |
| `snapshotCount_` | `uint64_t` | 撮影回数 |
| `snapshotBytes_` | `size_t` | スナップショットの大きさ |
| `recordBytes_` | `size_t` | 1 レコードの長さ。撮影時に確定する |
| `recordBase_` | `size_t` | レコード 0 本目のオフセット |
| `image_` | `std::vector<std::byte>` | `.rep` そのもののバイト列 |
| `scratch_` | `std::vector<std::byte>` | 撮影の作業領域。Tick 境界でしか触らない |

### 3.3 `CrashPayload`

クラッシュハンドラへ渡す実引数。

| メンバー | 型 | 意味 |
|---|---|---|
| `ring` | `const CrashRing*` | 書き出すリング |
| `sceneSource` | `wchar_t[520]` | 元シーンの絶対パス。`std::wstring` だとハンドラ内で再確保済みのバッファを掴みうるので固定長 |

## 4. 主要な関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Begin(refs, tick)` | `TakeSnapshot` で 1 枚目を撮る。失敗したら `enabled_ = false` |
| `OnTickBegin(tick, inputs, playerCount, systemInput)` | Tick 本体の直前に、その Tick が消費する入力を載せる。ハッシュ欄は 0。`tickCount` を 1 増やして公開し、`inFlight_ = true` |
| `NeedsHashAfterTick(ranTick)` | `(ranTick - snapshotTick_ + 1) % hashInterval == 0` なら `true`。呼び出し側はこのときハッシュを撮る |
| `OnTickEnd(refs, ranTick, hashAfter)` | 走行中のレコードのハッシュ欄を上書きする。間隔か上限に達したら撮り直す |
| `Rewind(tick)` | ロールバック再シムの直前に呼ぶ。`tickCount` を `tick - snapshotTick_` へ切り詰める |
| `RepImage(outSize)` | 一貫したイメージの先頭と長さ。撮影中なら `nullptr` |
| `WriteRepFile(path)` | `RepImage` を `CrashWriteFileRaw` で書く |
| `WriteCrashPayload(user, bundleDir)` | `crash.rep` と `scene.json` を書く。クラッシュハンドラの差し込み口 |

`TakeSnapshot` の要点:

```cpp
ready_ = false;
recordBytes_ = recordBytes;          // ★ready_ = true までの区間で更新する
if (image_.size() < need) {
    image_.assign(need, std::byte{ 0 });
}
...                                  // ヘッダとスナップショットを image_ へ写す
recordBase_ = sizeof(header) + scratch_.size();
...
ready_ = true;
```

必要な大きさは `sizeof(MyeReplayHeader) + スナップショット + maxTicks * recordBytes` で、ここで一度に確保する。ヘッダには RNG、エンティティ数、`playerCount`、`flags`、`session`、`startMeta.tick`、`startMeta.lastEventSeq` を書く。`startMeta.worldHash` と `blobHash` は 0（未計算）のままにする。撮影のたびに全体をハッシュする必要はないためである（コメント）。

## 5. 処理の流れ

```mermaid
sequenceDiagram
    participant L as "EngineLoop / ClientSimRunner"
    participant C as "CrashRing"
    participant H as "クラッシュハンドラ"
    L->>C: Begin(refs, tick)
    loop Tick ごと
        L->>C: OnTickBegin(tick, inputs)
        Note over C: レコードを書いてハッシュ欄 0<br>tickCount += 1 で公開
        L->>L: RunOneTick
        alt ここで落ちた
            H->>C: WriteRepFile
            Note over H: 落ちた Tick の入力が残る<br>ハッシュは 0 = 期待値なし
        end
        L->>C: NeedsHashAfterTick(tick)
        L->>C: OnTickEnd(refs, tick, hash)
        Note over C: 8 バイトの単一ストアで<br>ハッシュ欄を上書き
    end
```

`OnTickBegin` で `tick != nextTick_` を見つけたら（シークやシーンの切り替えで Tick 列が飛んだ）、連続しない入力列は `.rep` として意味を成さないので `ready_ = false` にする。次の `OnTickEnd` で撮り直す。

## 6. アルゴリズム解説

### 6.1 公開の 1 ストア

レコードは書き終えてから `header->tickCount += 1` で公開する。発行は `tickCount` の 1 ストアだけなので、どこで落ちてもイメージは常に整合する。書きかけのレコードは `tickCount` の範囲外に居るためである。ハッシュの上書きも 8 バイト整列の単一ストアで、途中で落ちても中途半端な値にならない（コメント）。

### 6.2 入力は Tick の前、ハッシュは Tick の後

落ちるのは Tick の中なので、Tick 末に入力を載せる方式では落ちた Tick の入力が残らない。そこで入力は Tick に入る前に載せ、ハッシュ欄は予約値 0（期待値なし）で置いておく（`CrashRing.h` の★）。再生側（`TickRunner`）は 0 を照合せず `unverifiedTicks` に数え、「今回は落ちなかった」とログに出す。

### 6.3 ハッシュの間引き

入力は全 Tick 保存するが、期待ハッシュは `hashInterval` ごとにしか書かない。それ以外の Tick のハッシュ欄は 0 のままである。ハッシュの計算は軽くないので、毎 Tick の負担を避ける。

### 6.4 ハンドラ内では確保しない

`WriteCrashPayload` はパスの組み立てにファイルスコープの固定バッファ `g_payloadPath`（1024 文字）と `crashfmt::WSink` を使う。シーンは再シリアライズしない（JSON 生成は確保の塊）。元ファイルを `CopyFileW` で丸ごと写すだけである。コードから組んだシーンは `sceneSource` が空なので何も出ないが、`crash.rep` に開始スナップショットが埋まっているので再現には要らない。

## 7. 前提と落とし穴

- **ロールバック再シムの前には `Rewind` を呼ぶ。** 呼ばないと、再シムの `OnTickBegin` が「Tick 列が飛んだ」と判定して毎回撮り直し、`.rep` が 1〜2 Tick へ痩せる（★）。`EngineLoop.cpp` の `NetResimFrom` と `ClientSimRunner::ResimFrom` が呼んでいる。
- **保持スナップショットより前へは戻せない。** `Rewind` の `tick` が `snapshotTick_` より前か `nextTick_` より後なら `ready_ = false` にして、次の Tick 末で撮り直す。
- **`playerCount` と `session` は `Begin` より前に確定させる。** レコード長を決めるからである。
- **`RecordBytes()` は撮影時に固めた値を返す。** `config_` を直接読まない。撮影後にレーン数が変わっても、取り直すまではイメージ内のヘッダ（撮影時の形）が正しい（★）。
- **`CrashPayload` は生きているオブジェクトを指したまま保つ。** ハンドラ内で参照される。

## 8. テスト

[`CrashRingSelfTest.cpp`](../../../../../src/Engine/Engine/Replay/CrashRingSelfTest.cpp) の `RunCrashRingSelfTest()`。

| 項目 | 固定している性質 |
|---|---|
| 1. 固定バッファ書式化 | `crashfmt` の `Sink` の桁埋め、16 進、連結、溢れの切り詰めと truncated、`WSink` の連結と Clear、`ParseCrashTestKind` |
| 2. リング本体 | 完走 3 Tick が 3 レコードになり、本物の `ReplayPlayer` で読み直せる。入力とハッシュが往復し、開始スナップショットを別シーンへ復元できる |
| 3. 走行中の Tick | `OnTickBegin` だけでレコードが 1 本増え、そのハッシュは 0、完走した Tick は期待値を持つ。走り切ると同じレコードが確定ハッシュで上書きされる |
| 4. 撮り直し | 上限と間隔で撮り直し、レコードは上限を超えず、スナップショットの Tick が前へ進む |
| 5. Tick の飛び | Tick が飛ぶとイメージを出さなくなり、次の Tick 末で撮り直して復帰する |
| 5.5 マルチレーン | 2 レーンでレコード長が `sizeof(InputSnapshot) * 2 + sizeof(uint64_t)` になり、レーンごとの入力とハッシュが往復する |
| 6. ハッシュの checkpoint | 3 Tick ごとだけハッシュを要求し、入力は全 Tick 保存する。checkpoint 外のハッシュは 0 |
| 7. 無効化 | 無効のリングは何もしない |

## 9. 関連

- [Replay の入口](README.md)、[リプレイファイル.md](リプレイファイル.md)、[SimSnapshot.md](SimSnapshot.md)
- [Net](../Net/README.md) — desync バンドル `WriteNetDesyncBundle`
- [engine_spec.md](../../../../../engine_spec.md) §11.3、§11.4
