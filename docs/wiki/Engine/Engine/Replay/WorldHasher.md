# WorldHasher — ワールド状態ハッシュとフィールド単位ダンプ

| 項目 | 内容 |
|---|---|
| 対象ソース | [`WorldHasher.h`](../../../../../src/Engine/Engine/Replay/WorldHasher.h)、[`WorldHasher.cpp`](../../../../../src/Engine/Engine/Replay/WorldHasher.cpp)、[`WorldHasherSelfTest.cpp`](../../../../../src/Engine/Engine/Replay/WorldHasherSelfTest.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §11.3（Replay Consistency Test、Field-level divergence diagnosis）、[ADR-004](../../../../adr/ADR-004-replay-consistency.md) |
| 確認したコミット | `2863e97` |

[Replay の入口](README.md) に戻る。

## 1. 役割

1 Tick 終了時点の sim 状態を、1 個の `uint64_t` に畳み込む。`.rep` の各 Tick レコードの末尾に入るのがこの値で、再生時にこの値を比べて Debug と Release の一致を判定する。

同じ走査から、次の 3 つの出口を出す。

| 出口 | 出力 | 用途 |
|---|---|---|
| `HashWorld(world, src)` | total だけ | 記録、照合、タイムトラベルとネットのハッシュ |
| `HashWorldDetailed(world, src, outEntities, outTotal)` | total とエンティティごとのサブハッシュ | 照合失敗時のログ（`TickRunner.cpp` が先頭 8 体を出す） |
| `HashWorldDump(world, src, tick, out)` | total と、ハッシュ単位ごとの 1 行 | `--hash-dump` / `--hash-diff` によるフィールドの特定 |

3 つは別々の実装を持たない。内部関数 `HashWorldImpl` が唯一の実装で、要らない出力のポインタを null にして呼ぶ。別々に実装すると、いつか結果が食い違い、診断が嘘をつくためである（engine_spec.md §11.3、`WorldHasher.h` の★）。

## 2. 全体図

```mermaid
flowchart TB
    S["SimSourcesOf(scene, ...)<br>SimSources の束"] --> IMPL
    W["World"] --> IMPL["HashWorldImpl"]
    IMPL --> E["HashEntity<br>エンティティごと"]
    IMPL --> G["RNG / HashGameFlow<br>HashUiInteraction<br>HashSessionLanes"]
    IMPL --> X["ECS 外の節<br>Particles / Xpbd / Acoustic / Nav<br>BehaviorTree / Compute / Tilemap<br>InputBuffer / Feel / Disturbance"]
    IMPL --> O1["HashWorld"]
    IMPL --> O2["HashWorldDetailed"]
    IMPL --> O3["HashWorldDump"]
    O3 --> WD["WriteHashDump"]
    WD --> RD["ReadHashDump"]
    RD --> DF["DiffHashDumps"]
```

## 3. 主要な型

### 3.1 `SimSources`

ハッシュに畳む ECS 外の sim 状態へのポインタの束。組み立ては `SimSnapshot.cpp` の `SimSourcesOf` 1 か所に限る。`SimSourcesOf` は位置指定の波括弧初期化で組んでいるので、メンバーは必ず末尾へ追加する（`WorldHasher.h` の★）。

| メンバー | 型 | 意味 | ゲート |
|---|---|---|---|
| `particles` | `const CpuParticleBackend*` | CPU パーティクルの池 | null でなければ畳む |
| `time` | `const TimeControl*` | ポーズ、時間倍率、ヒットストップ | null でなければ畳む |
| `persist` | `const PersistStore*` | シーンをまたいで持ち越す値 | null でなければ畳む |
| `xpbd` | `const XpbdBackend*` | XPBD 変形体の池 | 内容ゲート（池が空なら畳まない） |
| `acoustic` | `const AcousticField*` | 音響の波スロット表 | 内容ゲート（active な波が無ければ畳まない） |
| `ui` | `const UIInteractionState*` | UI の対話状態 | ゲートなし（既定値でも畳む） |
| `sessionLanes` | `const SessionLanes*` | セッションのレーン状態 | システム入力を持つ記録のときだけ非 null |
| `nav` | `const NavSystem*` | dtCrowd のエージェント配列など | 内容ゲート（`HasHashableState`） |
| `behaviorTree` | `const BehaviorTreeSystem*` | ブラックボードとノードの状態 | 内容ゲート（`HasHashableState`） |
| `computeState` | `const compute::ComputeBufferStore*` | Compute.ForEach の State バッファ（C++ 用ストア） | 内容ゲート（`HasLiveState`） |
| `tilemap` | `const TilemapSystem*` | タイルの書き換え表 | 内容ゲート（`HasLiveState`） |
| `feel` | `const FeelState*` | 再生中の手触り | 内容ゲート（`HasHashableState`） |
| `inputBuffer` | `const InputBufferState*` | 先行入力の窓 | 内容ゲート（`HasHashableState`） |
| `disturbance` | `const DisturbanceState*` | かき乱しフィールド | 内容ゲート（`HasHashableState`） |

内容ゲートとは、その機能を使っていない（状態が空の）ときに節ごと畳まないことを指す。新しい節を配線しても、その機能を使わない既存シーンのハッシュ列が 1 Tick も動かないので、既存の `.rep` が検証可能なまま残る（`WorldHasher.h` の各メンバーのコメント）。`ui` だけは逆に、ゲートせず常に畳む。節の有無を状態に依存させないためである。

`SimSourcesOf` は `scene.Lanes().systemInput != 0` のときだけ `sessionLanes` に `&scene.Lanes()` を入れる。システム入力を持たない記録（オフラインと P2P）のハッシュ列を動かさないためである（`SimSnapshot.cpp` のコメント「D10」）。

### 3.2 `EntityHash`

| メンバー | 型 | 意味 |
|---|---|---|
| `entity` | `EntityID` | 対象のエンティティ |
| `hash` | `uint64_t` | そのエンティティだけのサブハッシュ（`HashEntity` の戻り値） |

### 3.3 `HashDump`

| メンバー | 型 | 意味 |
|---|---|---|
| `tick` | `uint64_t` | ダンプした Tick |
| `total` | `uint64_t` | `HashWorld` と同じ値 |
| `lines` | `std::vector<std::string>` | ハッシュ単位ごとの 1 行 |

行はタブ区切り 7 列で、次の順に並ぶ。

| 列 | 内容 |
|---|---|
| 1 | Tick |
| 2 | エンティティ（`index:generation`。大域行は `-`） |
| 3 | 名前（`World::GetName`。Persist の行ではキーの 16 進） |
| 4 | コンポーネント（節の名前。例: `World`、`Particles`） |
| 5 | フィールド |
| 6 | 値。ハッシュが読むバイト範囲そのままの 16 進（`String64` の終端以降も含む） |
| 7 | 畳み込み値。フィールド行はエンティティ内の途中値、`#entity` 行と大域行はワールド全体の途中値 |

最後の行の 7 列目は `total` に一致する。フィールド名が `#` で始まる行（`#nameHash`、`#entity`、`#total`）は、他の行から決まるまとめ値である。

### 3.4 `HashDumpDiff`

| メンバー | 型 | 意味 |
|---|---|---|
| `valueDiffs` | `uint64_t` | 値の列が食い違った葉の行の数 |
| `rollupDiffs` | `uint64_t` | 値が食い違ったまとめ値の行（`#` 始まり）の数 |
| `firstFoldLine` | `size_t` | 畳み込み列が最初に割れた行（0 起点。無ければ `-1`） |
| `structureDiffers` | `bool` | キー列（tick 以外の 4 列）か行数が食い違う |
| `totalDiffers` | `bool` | `total` が違う |

`Same()` は 4 つすべてが差なしのとき `true` を返す。

## 4. 主要な関数

### 4.1 `HashWorldImpl`（内部）

- 入力: `World&`、`SimSources`、要るときだけ `std::vector<EntityHash>*` と `DumpCtx*`。
- 処理: 下の「7. アルゴリズム解説」の順に畳む。
- 出力: total。`outEntities` と `d` には途中経過を書く。
- 状態への書き込み: なし。`World` を読むだけで、RNG も引かない。

### 4.2 `HashEntity`（内部）

1 エンティティぶんのサブハッシュを返す。シードは `kFnvOffset`。

```cpp
for (ComponentTypeId t : arch->Types()) { // TypeId 昇順 = 決定論
    const ComponentDesc& desc = reg.Desc(t);
    if (desc.flags & (kComponentNoSerialize | kComponentNoHash)) {
        continue; // WorldMatrix (派生値) / Hierarchy / FileId / C# スクリプト状態 (別レーン)
    }
    ...
    FoldU64(h, d, desc.name, "#nameHash", desc.nameHash);
    for (const FieldDesc& f : desc.fields) {
        if (f.flags & (kFieldNoSerialize | kFieldNoHash)) {
            continue;
        }
        FoldBytes(h, d, desc.name, f.name, bytes, FieldTypeSize(f.type));
    }
}
```

### 4.3 `FoldU64` / `FoldBytes` / `FoldFloats` / `FoldU32s`（内部）

畳み込みとダンプの 1 行を必ず組で行う関数群。ダンプの行とハッシュの単位を 1 対 1 に保つための決まりで、`--hash-diff` が「1 フィールドの変異は `valueDiffs == 1`」を保証できる前提になっている（`WorldHasher.cpp` 冒頭の★）。

| 関数 | 畳み方 | ダンプ |
|---|---|---|
| `FoldU64(h, d, comp, field, v)` | `h = HashCombine(h, v)`。u32 もここで u64 に広げる | 値 1 行 |
| `FoldBytes(h, d, comp, field, data, size)` | `h = HashBytes(data, size, h)`。float 1 個もビットパターンのまま | 生バイトの 16 進 1 行 |
| `FoldFloats` / `FoldU32s` | SoA 配列を生バイトで畳む | 要素数とサブハッシュの 1 行 |

### 4.4 `WriteHashDump` / `ReadHashDump`

テキストで書き出す。先頭の 4 行は `#` で始まるヘッダ（`#mye-hash-dump v1`、`#tick`、`#total`、`#columns`）で、その後に本文の行が続く。`ReadHashDump` は `#mye-hash-dump` の行が無いファイルを拒否する。

### 4.5 `DiffHashDumps(a, b, maxReport, outReport)`

2 つのダンプを行ごとに突き合わせる。

1. 7 列に分解できない行があれば `structureDiffers` を立てて打ち切る。
2. キー列（エンティティ、名前、コンポーネント、フィールド）が違えば、以降の行はずれているので `structureDiffers` を立てて打ち切る。
3. 畳み込み列が最初に違った行を `firstFoldLine` に記録する。畳み込み列は 1 つ割れると以降が全部ずれるので、最初の位置の特定にだけ使う。
4. 値の列が違えば、`#` 始まりなら `rollupDiffs`、それ以外は `valueDiffs` を 1 増やす。
5. まとめ値だけが割れて葉が 1 つも割れていなければ、「ダンプがハッシュの対象を取りこぼしている」としてエラーを出す。

`outReport` が非 null のとき（エディタの Timeline からの差分、M72g）は、詳細行を INFO で出し、同じ内容を 5 列のタブ区切りで `outReport` に積む。CLI の `--hash-diff` では ERROR で出す。

## 5. 処理の流れ

`HashWorldImpl` が畳む順序:

```mermaid
flowchart TB
    A["CollectEntitiesSorted<br>index 昇順"] --> B["エンティティごとに<br>HashEntity を HashCombine"]
    B --> C["World RNG<br>State と Inc"]
    C --> D["HashGameFlow<br>TimeControl と PersistStore"]
    D --> E["HashUiInteraction"]
    E --> F["HashSessionLanes"]
    F --> G["Particles / Xpbd / Acoustic"]
    G --> H["Nav / BehaviorTree<br>Compute / Tilemap"]
    H --> I["InputBuffer / Feel<br>Disturbance"]
    I --> J["total"]
```

ECS 外の節は、節ごとに `kFnvOffset` から始めた小計を作り、`HashCombine(total, 小計)` で total へ足す（`#total` 行がその小計）。例外は `InputBuffer` で、`pressAge` 配列を `FoldBytes` で total へ直接畳む。また `SimSources` のメンバー順は `feel` → `inputBuffer` だが、畳み込みの順は `inputBuffer` → `feel` である。畳む順を決めるのは `HashWorldImpl` であり、`SimSourcesOf` の並びは関係しない（`SimSnapshot.cpp` のコメント）。

## 6. 畳む内容と除外するもの

### 6.1 エンティティ 1 体（`HashEntity`）

| 順 | 内容 | 備考 |
|---|---|---|
| 1 | `index`、`generation` | |
| 2 | 親の `index`、`generation` | `World::GetParent` |
| 3 | `tagMask` | `Tags::OwnMask` が 0 でないときだけ。`TagComponent` は NoSerialize なので、ここが唯一の折り込み点 |
| 4 | コンポーネントごとに `#nameHash` と各フィールドの生バイト | アーキタイプの `Types()` の順（TypeId 昇順） |

### 6.2 大域の節

| 節 | 畳む内容 |
|---|---|
| World | `world.Rng().State()`、`world.Rng().Inc()` |
| TimeControl | `paused`、`scalePercent`、`accum`。`HasFeelEffect()` のときだけ `freezeTicks` 以下 6 語を足す |
| Persist | `PersistStore::Entries()`（`std::map` なのでキー昇順）の `key`、`size`、`blob` |
| UIInteraction | `hovered`、`pressed`、`clicked`、`focused`（各 index と generation）、`adoptedAuthored`、`changed`、`pressSurfX` 〜 `prevSurfY`、`dragging` |
| SessionLanes | `lastEventSeq`、レーンごとの `state` と `playerId`、`appliedCount`、適用済みイベント `appliedCount` 件 |
| Particles | 池ごと（owner.index 昇順）に owner、`alive`、`emitAccum`、`ageTicks`、池の RNG、`prevOrigin` 等と、生存粒子 `alive` 個ぶんの SoA 配列 |
| Xpbd | 池ごとに owner、`kind`、粒子数と拘束数、粒子の SoA、拘束 `ca` / `cb` / `rest`、アタッチの焼き込み |
| Acoustic | 固定長の波スロット表を空きスロットも含めて全部。空きスロットの位置が次の割り当てを決める sim 状態だから |
| Nav | 載っている Agent 数と `NavSystem::StateHash()` の 2 語 |
| BehaviorTree | 木の数と `BehaviorTreeSystem::StateHash()` の 2 語 |
| Compute | 使用中の State スロットごとに slot、世代、持ち主、`count`、`stride` と中身 |
| Tilemap | 書き換え表の件数と、各行の `layer`、`cellKey`、`value` |
| InputBuffer | `pressAge` 配列の生バイト |
| Feel | `nextSerial` と、使用中スロットの `serial`、`ageTicks`、`intensity`、`sourceKey`、`desc` |
| Disturbance | 場の数、場ごとの寸法と全配列、配送待ちのインパルス |

### 6.3 除外するもの

| 除外されるもの | 理由（出典） |
|---|---|
| `kComponentNoSerialize` の型（`WorldMatrixComponent`、`HierarchyComponent` など） | 派生値。親子関係は親リンクとして別に畳む（`HashEntity` のコメント） |
| `kComponentNoHash` の型（C# スクリプト状態） | 非決定論のレーン（`HashEntity` のコメント） |
| `kFieldNoSerialize` / `kFieldNoHash` のフィールド | 描画専用の設定値（M79 sub-05） |
| GPU パーティクル | 描画出力扱い（`WorldHasher.h`、engine_spec.md §11.3） |
| 音響の占有グリッド、距離場、残光 | 波スロット表からの導出値（`SimSources::acoustic` のコメント） |
| Compute の Fx バッファと C# 用ストア | State だけが sim 状態（`SimSources::computeState` のコメント、ADR-030） |
| タイルマップのアセット | 初期値。コンポーネントの参照だけが ECS 側で畳まれる（`SimSources::tilemap` のコメント） |
| `SessionLanes` の未使用の適用スロット | `appliedCount` 件だけを畳む（`HashSessionLanes` のコメント） |

## 7. アルゴリズム解説

### 7.1 FNV-1a 64 bit による逐次の畳み込み

基本の演算は `src/Engine/Core/Util/Hash.h` の FNV-1a である。

```
h = kFnvOffset (14695981039346656037)
各バイト b について: h = (h XOR b) * kFnvPrime (1099511628211)
```

`HashCombine(seed, v)` は、`v` の 8 バイトを `seed` から始めて FNV-1a に通す。total は「エンティティのサブハッシュ、RNG、各節の小計」を順に `HashCombine` で足したものになる。計算量は畳むバイト数に比例する。順序に依存する畳み方なので、走査順が決定的でなければならない。

### 7.2 走査順の固定

- エンティティは `CollectEntitiesSorted` が `NameComponent` を持つアーキタイプ（全エンティティが持つ）から集め、`index` 昇順に `std::sort` する。アーキタイプの生成順や行の並びには依存しない（コメント「明示キー (規則 7)」）。
- コンポーネントはアーキタイプの型リストの順（TypeId 昇順）。
- `PersistStore` は `std::map` で、キー昇順に走査する。
- パーティクルと XPBD の池は owner.index 昇順。

### 7.3 float をビットパターンで畳む

float は値として比べず、生バイトをそのまま畳む（engine_spec.md §11.3、`HashEntity` のコメント）。`-0.0` と `+0.0`、NaN の表現の違いも差として現れる。

### 7.4 `HashStateBytes` — 8 バイト語の 4 レーン混合

Compute の State バッファとかき乱しフィールドの配列は大きい。バイト単位の FNV では 16 MiB で 1 Tick の時間を超えたため、別の畳み方を使う（`HashStateBytes` のコメント）。

```cpp
auto mix = [](uint64_t h, uint64_t w) {
    h = (h ^ w) * kMul;          // kMul = 0x9E3779B97F4A7C15
    return h ^ (h >> 32);
};
```

- 32 バイトずつ読み、4 本のレーン `lane[0..3]` に 8 バイト語を 1 つずつ流し込む。レーンを分けて依存の鎖を断つ。
- 32 バイトに満たない残りのうち 8 バイト単位の語は、レーン 0 から順に流す。
- 最後に `seed` から 4 本のレーンを `HashCombine` し、長さも畳み、端数のバイトを従来の `HashBytes` で畳む。
- 語は `memcpy` で読むので、アラインメントに依存しない。対象は x64 のリトルエンディアンだけ。

### 7.5 内容ゲート

新しい節を足しても過去の `.rep` を壊さないための方針。節は「状態が空なら 1 単位も畳まない」。例えば XPBD は `src.xpbd && !src.xpbd->Pools().empty()` のときだけ畳む。タグも同じで、`tagMask == 0` なら畳まない。その結果、「タグを付けて外した」はハッシュに残らない（`HashEntity` のコメント）。

## 8. 前提と落とし穴

- **実装を変えると過去の `.rep` が検証不能になる。** 変えたら `kReplayFileVersion` を上げる（`WorldHasher.h` の★）。
- **畳み込みと Emit は必ず組で書く。** 片方だけ書くと、ハッシュは割れるのにダンプの差分が 0 件、という食い違いが起きる。`DiffHashDumps` は「まとめ値だけが割れた」場合をエラーとして報告する。
- **`EntityID` は index と generation の 2 行で出す。** generation の行が無いと、同じ index を再利用した別エンティティへの付け替えが、ハッシュでは割れるのに `--hash-diff` では差 0 件に見える（`HashUiInteraction` の★）。
- **`String64` などは終端以降のバイトも畳まれる。** 未初期化のバイトを残すとハッシュが割れる（テストの「M48i の罠」）。コンポーネントの全バイトを初期化する決まり（[Core/Ecs](../../Core/Ecs/README.md) §4.5）はこのためにある。
- **`HashWorld` は `World&`（非 const）を取るが、状態は書かない。** `World::Rng()` に非 const 版しか無いため。
- **null の項目は畳まない。** `World` 単体のセルフテストは `{nullptr, &scene.Time(), &scene.Persist()}` のように一部だけを渡して使う。本番の経路は必ず `SimSourcesOf` を通す。

## 9. テスト

[`WorldHasherSelfTest.cpp`](../../../../../src/Engine/Engine/Replay/WorldHasherSelfTest.cpp) の `RunWorldHasherSelfTest()`。親子 2 体とゲームフロー状態のワールドで次を確かめる。

| 項目 | 固定している性質 |
|---|---|
| UI 対話状態の節 | `prevSurfX` などの行があり、1 欄の変化が 1 行の差になる。generation だけの差も 1 行になる |
| 3 出口の total 一致 | `HashWorld`、`HashWorldDetailed`、`HashWorldDump` の total が一致し、ダンプの最終行の畳み込み列が total と一致する。`#entity` 行はハッシュしたエンティティの数だけある |
| 1 フィールドの変異 | `LocalTransform` を 1 欄変えると `valueDiffs == 1`、`rollupDiffs == 1`、構造差なし。`firstFoldLine` がその行を指す |
| `String64` の終端以降 | 終端の後ろのバイトだけを変えても 1 行の差として見える |
| PersistStore | 値の違いが 1 行として見える |
| ファイル往復 | `WriteHashDump` → `ReadHashDump` で tick、total、行が一致し、差分が空 |
| エンティティの増減 | 行がずれる差は `structureDiffers` として報告される |

## 10. 関連

- [Replay の入口](README.md)、[SimSnapshot.md](SimSnapshot.md)（`SimSourcesOf` と 3 点セットの契約）
- [Core/Ecs](../../Core/Ecs/README.md) — `ComponentFlags`、`FieldFlags`、`FieldTypeSize`
- [engine_spec.md](../../../../../engine_spec.md) §11.3
- [ADR-004](../../../../adr/ADR-004-replay-consistency.md)
