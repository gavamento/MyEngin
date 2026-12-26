# Acoustic/AcousticField — 波スロット表・Dial 法の伝播・残光

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AcousticGrid.h`](../../../../../src/Engine/Engine/Acoustic/AcousticGrid.h)、[`AcousticGrid.cpp`](../../../../../src/Engine/Engine/Acoustic/AcousticGrid.cpp)、[`AcousticField.h`](../../../../../src/Engine/Engine/Acoustic/AcousticField.h)、[`AcousticField.cpp`](../../../../../src/Engine/Engine/Acoustic/AcousticField.cpp) |
| 層 | Engine |
| 関連する仕様 | [ADR-017](../../../../adr/ADR-017-acoustic-audio.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

音を「波スロット」として持ち、占有グリッド上でチャンファ距離を 1 リングずつ広げる。結果は 3 つの形で読まれる。

- 聴者の鏡（`AcousticListenerComponent`）への到達通知（敵の耳）
- 距離場（`DistanceAt` / `ParentDirAt`）。音声側の遮蔽・回折の判断と、デバッグ線が読む
- 残光・波面の円（描画レーン）

## 2. 全体図

```mermaid
flowchart TD
    A["Advance(tick)"] --> B{"波 slot が active か"}
    B -->|"いいえ"| A
    B -->|"はい"| C["phase を 1 進める"]
    C --> D{"phase が<br>ticksPerRing 未満か"}
    D -->|"はい"| A
    D -->|"いいえ"| E["phase を 0 に戻す"]
    E --> F{"ring が<br>maxRing 以上か"}
    F -->|"はい"| G["波を消す<br>Wave と WaveField を初期化"]
    F -->|"いいえ"| H["AdvanceWaveOneRing<br>バケット ring*11 から"]
    H --> I["RelaxOneRing<br>26 近傍を緩和"]
    I --> J["WriteShell<br>残光に焼く"]
    H --> K["DeliverArrivals<br>聴者の鏡へ配る"]
```

## 3. グリッドと整数のチャンファ距離

### 3.1 `AcousticGridDesc`

`dimX/Y/Z`（整数）、`cellSize`、最小角 `minX/Y/Z`（セル (0,0,0) の最小角のワールド座標。中心ではない）。次元を整数で持ち範囲を導出値にしている。逆にすると `float` から `int` への丸めがグリッドの形になり、丸めが 1 変わるだけで到達セルが全部ずれるため。グリッドは常に軸平行（ボリュームの回転は無視する）。

| 関数 | 内容 |
|---|---|
| `MakeGridDesc` | 中心とセル数から作る。最小角は `center - dim * cellSize / 2`。`dim > kMaxDim`（256）か総セル数 > `kMaxCells`（4M）なら警告して `false`（黙って解像度を変えない） |
| `WorldToCell` | `floor((x - min) / cellSize)`。範囲外は `false`（`int32` へ落とす前に範囲で弾く）。半開区間（最小角を含み最大角を含まない） |
| `CellToWorldCenter` | `min + (c + 0.5) * cellSize` |
| `CellIndex` | `(z * dimY + y) * dimX + x`（x が最内。範囲検査なし。先に `InBounds`） |
| `SameGrid` | 全フィールドの完全一致。`Sync` が前回と同じ形か見るためだけ |

`floor` を通すのは、負側を切り捨てで丸めると原点をまたぐ 2 セルが同じ index に落ちるため（コメント）。

### 3.2 Borgefors の重み <11, 16, 19>

26 近傍は、1 歩ごとの重みが「非ゼロ成分の数」で決まる（面 1 = 11、辺 2 = 16、角 3 = 19）。

```text
kFaceCost = 11,  kEdgeCost = 16,  kCornerCost = 19
ChamferToMeters(d, cellSize) = d * cellSize / 11
```

面方向は厳密、対角は 2.9% 長く出る（コメント）。テスト (2) は「最良のスケールで球の 2% 以内」を固定している。

`kNeighbors[26]` は `(dz, dy, dx)` の辞書順で中心 (0,0,0) だけを抜いた並び。逆向きは `OppositeNeighbor(i) = 25 - i`（表を引かずに求まる）。この並びは決定論のタイブレークそのもの。先に訪れた側が親になるため、並べ替えると同コストのセルの親が変わり、敵が聞く方向が動く。

整数であること自体が決定論の核心。`float` の順序比較が 1 ulp ずれると、訪問順・親リンク・敵の聞く方向が変わる。

### 3.3 エネルギー

```text
EnergyAt(d, maxD, amp, cell) = 0                                   (d > maxD)
                             = amp * RolloffGain(2, cell, maxDm, dm)  (それ以外)
dm = ChamferToMeters(d),  maxDm = ChamferToMeters(maxD)
```

`rolloff 2` は逆二乗（物理的なパワー減衰）。`minD` は 1 セル分で、音源セルそのものは減衰しない。`RolloffGain` は `d >= maxD` で厳密に 0 を返す（[Audio/Spatial/README.md](../Audio/Spatial/README.md)）。`EnergyAt` は整数距離だけの純関数で、経路に依らない。

### 3.4 衝撃の強さと残光の符号化

```text
ImpactGain(J) = 0                         (J <= kImpactMinImpulse = 0.35)
              = min(J / kImpactRefImpulse, 1)   (kImpactRefImpulse = 6)
```

引数は「載っているだけの力積 `RestingImpulse` を引いた残り」（引き算は呼ぶ側）。境界で厳密に 0 なので、微小な擦りが毎 Tick に波を立てない。`kImpactRefImpulse = 6` は「1.5 kg を 1 m 落とした力積」（コメント）。

残光は 1 セル 1 バイト（`R8_UNORM` の 3D テクスチャ）。ガンマ 1/4 で符号化する。

```cpp
const float g = std::sqrt(std::sqrt(e));           // e を [0,1] にクランプ後
const int v = static_cast<int>(g * 255.0f + 0.5f);
```

`pow` を使わず `sqrt` を 2 回にしている。`sqrt` は IEEE-754 で正しく丸められるので、Debug / Release / WARP で同じバイトになる（ゴールデン画像のため）。復号は `v^4`（`DecodeGlow`、シェーダ側は `(v*v)*(v*v)`）。逆二乗のダイナミックレンジを 8 bit に載せるための選択。

## 4. 波スロット表

```cpp
struct Wave {
    uint32_t active; EntityID source;
    int32_t ox, oy, oz;      // 原点セル
    uint32_t ring, maxRing, ticksPerRing, phase;
    float amplitude; uint32_t tone;  // 音色 0..3
    uint64_t bornTick;
};
```

- 常に `kMaxWaves = 32` 本。空きは `active == 0`。
- 波の全状態がここに閉じる。距離場は占有から引き直せる。
- メンバーを足したら、`HashAcousticWaves` と `SimSnapshot` の `WriteAcoustic` / `ReadAcoustic` の両方に足し、`kSimSnapshotVersion` を上げる（ヘッダの注意書き）。
- `kMaxWaves` を変えるときは `RenderView::kAcousticWaveSlots` / `MYE_ACOUSTIC_WAVE_SLOTS`（`check_rules` 規則 9）と、見通しマスクのビット幅（`uint32` = 32 本まで）も動かす。
- `HashAcousticWaves` は 32 スロット全部を畳む（空きも）。「どのスロットが空きか」が `Emit` の割当を決める sim 状態のため。`float` はビットパターンで畳む。

### 4.1 `Emit`

```mermaid
flowchart TD
    S["Emit"] --> V{"グリッド有効かつ<br>loudness と radius が正か"}
    V -->|"いいえ"| F["false"]
    V -->|"はい"| W{"WorldToCell が成功か"}
    W -->|"いいえ"| F
    W -->|"はい"| O{"原点セルが閉か"}
    O -->|"はい"| N["26 近傍を表の順に見て<br>最初の開セルへ寄せる"]
    N -->|"全部閉"| F
    N --> SL
    O -->|"いいえ"| SL["最小 index の空きスロット"]
    SL -->|"空きなし<br>かつ敵の声"| EV["AgentBrain を持たない波のうち<br>bornTick 最小を追い出す"]
    SL -->|"空きなし"| F
    EV --> ST
    SL -->|"空きあり"| ST["Wave を書く<br>maxRing = radius / cellSize を切り捨て"]
    ST --> SW["SeedWave"]
    SW --> T["true"]
```

要点。

- 到達上限 `maxRing = clamp(uint(radiusM / cellSize), 1, kMaxWaveRing = 64)`。`float` から `int` への変換はこの 1 式に閉じる。
- `ticksPerRing` は 1〜64 にクランプ。伝播速度は `cellSize * 60 / ticksPerRing` [m/s]。
- 満杯のとき最古を潰さない（潰すと満杯時の挙動が到着順に依存する）。
- 敵の声だけは満杯でも立てる。追い出す対象は、発音元が `AgentBrain` を持たない波のうち `bornTick` 最小（同値は slot 最小）。判定を並列配列のフラグにしないのは、スナップショット復元で消えるため。
- 落とした理由は `LogEmitDrop` が最初の 16 回だけログに残す。

### 4.2 `DrainEmitters`

`AcousticEmitterComponent` の要求を波にする。`entity.index` 昇順。

1. `cooldown` を 1 減らす。
2. 足音（`autoFootstep`、`stepDistanceM > 0`、`CharacterController` あり）。接地していないあいだは `travelAccum = 0`。接地中は水平速度 × `dt` を積み、歩幅を超えたら余りを持ち越す（切り捨てると速度で歩幅が伸び縮みする）。足元へレイを撃って床材（`PhysMat`）を引き、`SelectAcousticLoudness/RadiusM/Tone` で大きさ・到達距離・音色を決める。
3. スクリプトが同じ Tick に書いた要求（`pendingLoudness > 0`）は踏み潰さない（明示 > 自動）。
4. クールダウン中の要求は捨てる（溜め込まない）。
5. `Emit` に成功したら `cooldown = max(0, cooldownTicks)`。要求を 0 に戻す。満杯で落ちた要求は次 Tick に持ち越さない。

`dt` は歩幅の積算に使う唯一の実数。

### 4.3 `DrainImpacts`

前 Tick の `SolidContact`（`key` 昇順）から衝撃音の波を立てる。1 Tick に `kMaxImpactsPerTick = 4` 本まで（key 昇順で先着。大きさで選ぶと順序が `float` で決まるため）。

1. 接触の `key` の上位 32 bit / 下位 32 bit が `entity.index`。現世代のハンドルを引く表（`entity.index` でソート済み）を 1 回だけ組み、二分探索する。引けなければ飛ばす（1 Tick 古い接触なので消えた Entity が混じりうる）。
2. 両側の材質の `SelectAcousticLoudness` を比べ、大きいほうを発音元にする（同値は `ea`）。無音（0 以下）は飛ばす。
3. 余剰力積 `c.impulse - RestingImpulse(...)` から `ImpactGain`。`RestingImpulse = (動的質量の和) * |g| * dt * 2` で、重力は `PhysicsEnvironment` から取る。固定 9.81 だと重力を強くしたシーンで静止した箱が鳴り続けるため。
4. `Emit(loud * gain, radius * gain, ...)`。振幅と到達距離の両方を縮める（振幅だけだと「小さいのに遠くまで届く音」になる）。`ticksPerRing = 2`（`kImpactTicksPerRing`。cellSize 0.5 で 15 m/s）。

`RestingImpulse` は `ModalAudio` と共有する 1 本（[ModalSynth](../Audio/Synth/ModalSynth.md)）。浮動小数の評価順を変えない（sim の最終ビットが変わる）。

## 5. 占有（`Sync` と `BakeOccupancy`）

`Sync` は毎 Tick の音響フェーズの先頭で呼ばれる。

1. 存在ゲート: `AcousticVolume` が有効（`enabled`、`IsEntityActive`）な Entity を走査し、`entity.index` 最小の 1 個を採る（複数あると警告）。0 個なら、場があれば `Reset` して戻る。占有配列を `resize` もしない。
2. `MakeGridDesc` でグリッドを組む。原点はボリュームのワールド位置。失敗すれば `Reset`。
3. 見た目パラメータ（`glowKeepPerTick` など）を鏡へ写す。`NaN` も 0 へ倒すため、`std::clamp` でなく比較で丸める。
4. 形か所有者が変わったら `derivedValid_ = false` にして残光を捨てる。
5. 静的コライダの署名を作る。対象は `Rigidbody` / `CharacterController` を持たず、トリガーでなく、`blockLayerMask` にヒットし、有効なもの。動く物を入れると毎 Tick 署名が変わって全再ベイクになる。`entity.index` でソートし、FNV で畳む（`FoldBlocker`）。
6. `derivedValid_` かつ署名が同じなら戻る。違えば `BakeOccupancy` → `Rebuild`。

`BakeOccupancy` は、コライダごとに AABB をセル範囲へ落とし（±半セルで広げる。セル中心が AABB の外でもセルの箱は重なりうるため）、範囲内のセルだけ形状判定（`shapes::Overlap`、セルは無回転の箱）に掛ける。メッシュ・地形・凸包（shape 3/4/5）は実体を注入しないので「衝突なし」に落ちる。壁は箱・球・カプセルで組む前提。

シーン構築直後の 1 Tick だけは 2 回焼く（フェーズ 3.4 は `TransformSystem` より前なので、最初の Tick は全コライダの `WorldMatrix` が既定値のまま）。決定論的な 2 回。

`IsSolid` はグリッド外を閉扱いにする（波は箱の外へ漏れない）。

## 6. Dial 法の伝播

Dial 法はバケット付き Dijkstra。キーが整数 `0..maxDist` に収まるので優先度キューが要らない。

```text
SeedField:  局所ボックス = 原点 ± maxRing（グリッドでクリップ）
            dist[] = kUnreached, parentDir[] = kNoParent
            dist[原点] = 0,  buckets[0] = {原点}
RelaxOneRing(ring):
    for d in [ring*11, ring*11 + 11):          # 1 リング = チャンファ距離 11 ぶん
        for 各セル li in buckets[d]:
            if dist[li] != d: continue         # 後で短い距離に上書きされた古い項目
            for 26 近傍 i:
                nd = d + cost[i]
                if nd > maxDist or nd >= dist[近傍]: continue
                if 近傍が閉セル: continue
                dist[近傍] = nd,  parentDir[近傍] = 25 - i
                buckets[nd].push(近傍)
                WriteShell(...)
        buckets[d].clear()
```

要点。

- 緩和の挿入先は必ず `d + 11` 以上。現リングの区間の外なので、処理済みバケットへは書き戻されない。
- 局所ボックスの外は、この波では必ず `maxDist` 超え。
- 中間セルは見ない。斜めの角抜けを許すので、斜め 1 セル厚の壁は漏れる。軸平行の 1 セル厚の壁は漏れない（テスト (8b)）。
- `parentDir` は「隣から自分へ戻る向き」。敵はこれを遡って音源へ向かう。
- バケットは `capacity` を捨てずに使い回す（波は毎秒何本も立つ）。

`Rebuild` は、有効な波ごとに `ring` を 0 に戻し、`SeedWave` してから元の `ring` まで `AdvanceWaveOneRing` を呼ぶ。増分で育てたときと同じ関数を同じ回数・同じ入力で呼ぶので、結果は `memcmp` で一致する（テスト (9)）。占有が変わったとき、スナップショット復元後（`Invalidate()` → 次の `Sync`）に使う。

### 6.1 `Advance` と到達の配達

`Advance(world, tick)` の順序。

1. 聴者を 1 回だけ集める（`AcousticListener` + `WorldMatrix`、有効なもの、ボリューム内。`entity.index` 昇順）。
2. 波ごとに `phase` を 1 進め、`ticksPerRing` 未満なら次へ。
3. `ring >= maxRing` なら波を消す（最終リングを `ticksPerRing` のあいだ見せてから）。
4. そうでなければ 1 リング進め、同じループの中で `DeliverArrivals`。

`DeliverArrivals(slot, sites, tick, world)` は、今のリングで確定した距離 `[(ring-1)*11, ring*11)` のセルに居る聴者へ配る。

1. 自分が出した音は聞かない（忘れると全個体が永久に追跡状態になる）。
2. 未到達、または前のリングで配達済みなら飛ばす。
3. `energy = EnergyAt(...)`。聴者の `threshold` 未満は聞こえなかったことにする。
4. 聞かない音は「大きいほうが勝つ」より前に落とす（後で打ち消すと、この Tick に届いた別の音まで握り潰す）。`ignoreSource`（慣れた音源）と、`hearAgents == false` のときの敵の声。
5. `TraceToOrigin` で親方向を遡って音源セルを得る。角を曲がって届いた音でも「音が通った道の先」が出る。遡れなければ（距離場が壊れている）飛ばす。
6. 同じ Tick に複数の波が届いたら、大きいほうが勝つ。先着にするとスロット番号が行き先を決めてしまう。
7. 鏡（`lastHeardTick`、`lastHeardPos`、`lastLoudness`、`lastSourceEntity`、`lastTone`）に書く。

配達を波ごとのループに置くのは、バケットの内側で配ると `Rebuild` のたびに過去の到達が再通知されるため。「聞こえた場所」と「光った場所」が一致することは、同じ `dist` 配列と同じ `EnergyAt` から出ていることが根拠。

## 7. 描画レーン（残光と波面の円）

**残光。** 距離を確定した瞬間に `WriteShell` が 1 セルに焼く。別ループに切り出さない（聞こえる場所と光る場所がずれるため）。値は `max` で合成（塗り順に依らない）。確保は初回の書き込みまで遅らせる。`visualSerial_` が内容の変化ごとに +1 され、GPU 側は前回と通番が違うときだけ転送し直す。

`DecayVisual(keep)` は全セルに `v = uint8(v * keep)` を掛ける。切り捨てにしている理由は、四捨五入だと `v = 255`、`keep = 0.999` が永久に 255 のまま消えないため。既定は `kGlowDecayPerTick = 0.995`（255 から 0 まで 227 Tick、約 3.8 秒）。切り捨てなので 1 Tick に最低 1 は減り、どれだけ 1 に近づけても 255 Tick（4.25 秒）より長くは持てない。長くしたいときは `glowDecayEveryTicks`（1〜16）で間引く。位相は Tick 番号そのもの（自前のカウンタを持たない = スナップショットに載せる状態を増やさない）。

**波面の円。** チャンファの等距離面は八角形に近い。sim はそのままにして、絵だけ真円にする。

- 波ごとの「先読み」距離場（`previews_`）を、sim と同じ `SeedField` / `RelaxOneRing`（`shellSlot = -1` で残光へは焼かない）で数リング先まで進める。先読み量は `ring + 3 + ring/8`、`maxRing` は sim の 13/11 倍に広げる（同じ上限だと八角形で切れて円の縁が階段になる）。
- 見通しビット `front_`（bit s = slot s）は、先読みの確定済みセルのうち `d² <= 169 r²` のものだけ立てる。角を曲がって届くセルは立てない。
- 描画パラメータ `FrontWave`（半径、振幅、最大距離、`ticksPerMetre`）。半径は `(ring + phase / ticksPerRing + 0.5) * cellSize`。
- 消えた波は `kFrontLingerTicks = 240` のあいだ最終半径で描き続ける。時間が戻ったとき（巻き戻し）も名残は捨てる。

見えている所と敵に届く所は、最大で半径の約 10% ずれる（ヘッダの注意書き）。`UpdateFrontPreview` は `!resim` のときだけ呼ばれる。

## 8. 前提と落とし穴

- `Emit` の `agentPriority` は `World*`。非 null かつ発音元が `AgentBrain` を持つときだけ追い出しが働く。
- `DrainImpacts` が読む接触は 1 Tick 古い（物理フェーズ 3.6 の出力）。`DrainEmitters` が読む `WorldMatrix` も前 Tick のもの。
- `Invalidate()` を呼び忘れると、スナップショット復元後に古い距離場を使う。
- `Reset()` はシーン遷移で呼ぶ。`waves_` も残光も捨てる。
- `WorldToCell` のグリッド外で鳴った音は表現しない（ログに残る）。
- 変更するとき: 26 近傍表の並び、`kMaxWaves`、`Wave` のメンバー、`RestingImpulse` の評価順。どれも決定論かスナップショットの版に触れる。

## 9. テスト

[README](README.md) §7 の (1)〜(20)、(24) が対象。

## 10. 関連

- [README](README.md)
- [AgentAI](AgentAI.md)
- [Audio/Spatial/AcousticAudio.md](../Audio/Spatial/AcousticAudio.md)
- [Audio/Spatial/README.md](../Audio/Spatial/README.md)
- [Physics/README.md](../Physics/README.md)（`SolidContact`、`PhysMat`）
- [Replay/README.md](../Replay/README.md)
