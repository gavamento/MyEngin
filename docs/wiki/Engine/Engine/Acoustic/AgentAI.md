# Acoustic/AgentAI — 航法グリッド・流れ場・敵の FSM

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AcousticNav.h`](../../../../../src/Engine/Engine/Acoustic/AcousticNav.h)、[`AcousticNav.cpp`](../../../../../src/Engine/Engine/Acoustic/AcousticNav.cpp)、[`AgentSystem.h`](../../../../../src/Engine/Engine/Acoustic/AgentSystem.h)、[`AgentSystem.cpp`](../../../../../src/Engine/Engine/Acoustic/AgentSystem.cpp) |
| 層 | Engine（sim 層。フェーズ 3.4） |
| 関連する仕様 | [ADR-023](../../../../adr/ADR-023-navmesh.md)（汎用ナビ）、[ADR-017](../../../../adr/ADR-017-acoustic-audio.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

音と光を手がかりに動く敵のための、最小の思考系。

- `AcousticNav`: 音響グリッドを間引いた粗グリッドの上で、目標から流れ場（距離場）を作る。敵は自分のセルで勾配を降りる。
- `AgentSystem`: 5 状態の FSM と、差し替え可能なセンサー（耳 = `AcousticListenerComponent`、目 = `LightSeekerComponent`）。両方あれば音が優先。

汎用の移動（段差・坂・回避・Link）は NavMesh が受け持つ。音響ナビは NavMesh を使わず、音が通る道だけを辿る（ヘッダのコメント）。

## 2. `AcousticNav`

### 2.1 粗グリッド

`Sync(field)` は、`AcousticField` のグリッドを `navCellRatio`（1〜8にクランプ済み）で間引く。

- 寸法は切り上げ `(dim + ratio - 1) / ratio`。端の半端なセルも 1 個持つ（切り捨てると敵が入れない帯ができる）。`cellSize` は `ratio` 倍。最小角は元と同じ。
- 粗セルが開く条件は「サブセルの過半が開」（`open * 2 > total`）。端の半端は総数に数えない。「1 個でも開」だと壁をすり抜け、「全部開」だと 1 m 幅の廊下が消える（コメント）。
- 元の `StaticSignature()`、`ratio`、グリッド形が同じなら焼き直さない。粗占有は (細占有, ratio) の純関数。

### 2.2 流れ場

```mermaid
flowchart TD
    BT["BeginTick<br>流れ場と除外を全部捨てる"] --> EX["ExcludeCircle<br>光の安全地帯"]
    EX --> BF["BuildFlowField<br>目標のワールド座標"]
    BF --> TG["目標を補正<br>除外内は最寄りの開セル<br>閉セルは 26 近傍の表順<br>空中は真下の床まで"]
    TG --> SH{"同じ粗セルの場があるか"}
    SH -->|"はい"| RET["その場の index"]
    SH -->|"いいえ"| BD["BuildDistance<br>Dial 法 towardTarget"]
    BD --> RET
    RET --> SD["SampleDirection<br>厳密に小さい隣へ"]
    RET --> NR["NearestReachable<br>辿れない目標の差し替え"]
    RET --> RC["ReachedTarget<br>同じ粗セルか"]
```

`BuildDistance(field, towardTarget)` は、伝播と同じ Dial 法・同じ重み <11,16,19> を使う。「音が回り込んだ道」と「敵が歩く道」が同じ形になる。

- バケットの数は、番兵 `kUnreached`（0xFFFF）の 1 つ手前（65534）か、`セル数 × 11` の小さいほうまで。それを超える距離は到達不能。
- **敵は登らない。** 辺は「同じ層か下の層」だけ張る。上の空いた層を通る道を張ると、敵が障害物の側面を押し続ける。目標へ向かう場（`towardTarget = true`）では `nb.dy < 0` の隣をスキップし、目標から出発点側へ広がる場（`false`）では逆向き（`nb.dy > 0`）をスキップする。辺に向きが付くので、2 つの場は同じにならない。
- 空中の目標は、真下が閉じるまで層を落とす（`BuildFlowField`）。落とさないと誰も着けず、`ReachedTarget` が永久に偽になる。
- 光の安全地帯（`ExcludeCircle`）は、Tick 限りの通行禁止円。音響の占有は変えない。円内で鳴った音への目標は、整数の 2 乗距離が最小の開セル（同点は z, y, x の走査順で先勝ち）へ寄せる。

`SampleDirection(field, pos, dx, dz)` の選び方。

1. 自分のセルを解決する（閉セルなら開いた隣へ表順で逃がす）。
2. 場の値が `kUnreached`（目標と繋がらない）または 0（もう目標セル）なら `false`。
3. 26 近傍のうち、上の層（`dy > 0`）と閉セルを除き、**厳密に小さい**値の隣を選ぶ。「以下」だと同距離のセルの間を往復しうる。同点は表の順で先勝ち。
4. 返す向きは、今の位置から選んだ隣のセル中心への水平方向の単位ベクトル。隣の向きそのままだと角で面へ直角に押し続けて固まる。

選択は整数の比較だけで行う。`float` は選んだ後の向きの 1 式だけ。縦の移動は `CharacterController` の重力に任せる。

`NearestReachable` は、目標へ辿れないとき、自分のセルから「出発点から」の向きで場を張り、届いたセルのうち目標セルに最も近いもの（整数の 2 乗距離、同点は走査順）の中心を返す。光で入口を塞がれた部屋の中の目標がこれに当たる。

`ReachedTarget` は「同じ粗セルに入ったら到着」。距離で測ると `float` の比較が状態遷移を決めてしまう。

### 2.3 キャッシュを持たない

流れ場は毎 Tick 全部捨てて引き直す（`BeginTick` を Tick の先頭で必ず呼ぶ）。LRU・遅延構築・予算分割を入れない。理由: 「場が間に合ったか」が敵の `moveInput`（ワールドハッシュ対象）を変え、巻き戻しでだけ割れる隠れた sim 状態になるため。重いときは解像度を落とす（`navCellRatio` 2 → 4）。同じ Tick 内で同じ粗セルを指す要求は、1 本の場を共有する。

## 3. `AgentSystem`

### 3.1 状態

```mermaid
stateDiagram-v2
    [*] --> Patrol
    Patrol --> Alert: 音を聞いた
    Return --> Alert: 音を聞いた
    Patrol --> Chase: 光が見える
    Return --> Chase: 光が見える
    Return --> Patrol: home の粗セルに着いた
    Alert --> Chase: alertTicks 経過
    Chase --> Search: 手がかりが切れた
    Search --> Chase: 音を聞いた
    Search --> Return: searchTicks 経過
```

| 状態 | 値 | 動き |
|---|---|---|
| `kAgentPatrol` | 0 | `home` の周りを歩き、自分でも音を出す。120 Tick ごとに半径 4 m の円内へ再目標づけ（乱数 2 回） |
| `kAgentAlert` | 1 | 止まって黙る。自分の波を 1 本も出さない |
| `kAgentSearch` | 2 | 最後に聞いた場所の周りを不規則に歩く。45 Tick ごとに 1.5〜4.5 m の乱数オフセット |
| `kAgentChase` | 3 | 走って刺激源へ向かう（`runSpeed`） |
| `kAgentReturn` | 4 | `home` へ戻る |

5 状態固定。増やすなら `.json` 資産化を先に検討する（ヘッダのコメント）。

遷移は整数の比較だけで決める。`stateTicks` と閾値、`ReachedTarget` のセル一致。距離の比較は使わない。状態が変わると `stateTicks = 0`、同じなら 1 増やす。

### 3.2 `Update` の順序

1. `AgentBrain` + `CharacterController` + `WorldMatrix` を持つ有効な Entity を集める。0 件なら戻る（存在ゲート。`world.Rng()` を引かない）。`entity.index` 昇順に並べる。
2. `nav_.Sync(field)` と `nav_.BeginTick()`。
3. 光（平行光を除く `LightComponent`）を 1 回だけ集める。`entity.index` 昇順。キャッシュしない（隠れた状態になるため）。`safeRadius > 0` の光ごとに `ExcludeCircle`。
4. 敵ごとに（昇順）:
   1. `home` が厳密に原点なら、今の位置を `home` に焼く（初回のみ）。
   2. センサー。光は `attractRadius` 内で最強のものを選ぶ。同値は index の小さいほうが勝つ（「厳密に大きいときだけ更新」）。`safeRadius` を持つ光は誘引に使わない（外周で追跡 → 探索 → 帰還 → 追跡を永久に繰り返すため）。音は `lastHeardTick != 0`（0 は未聴）を先に見て、`heardNow`（今 Tick に聞いた）と `soundFresh`（`loseTicks` 以内）を決める。
   3. 状態遷移（§3.1）。
   4. 移動。Alert 以外は `BuildFlowField(target)`、辿れなければ `RetargetReachable` で最寄りの辿れる点へ差し替え、`SampleDirection` の向きに速度（Chase は `runSpeed`、他は `walkSpeed`）を掛ける。
   5. 譲り合い（`YieldToLeader`）。
   6. 光の安全地帯からの退避。
   7. `cc->moveInput = { vx, 0, vz }`。
   8. 自分の音。Alert 以外で `emitEveryTicks > 0` かつ `emitLoudness > 0` のとき、`emitPhase` を進め、閾値に達したら `field.Emit(..., emitLoudness * 18, tone 1, ticksPerRing 2, ..., &world)`。Alert 中は位相を進めない（進めると警戒明けの位相が警戒時間に依存する）。

乱数を引くのは、巡回の目標点とここの探索の 2 箇所だけ。

### 3.3 音と光

- 音は光に勝つ（音は減衰窓を持つ事象、光は常在）。
- Alert から Chase に上がるとき、目標は最後に聞いた位置。Chase 中に `heardNow` なら目標を更新し続ける。
- Chase 中に光だけが見えているとき、光のそばまで辿れなければ（`RetargetReachable` が差し替えて、その点に着いた）Search へ落とす。追跡のままだと光が見えている限り入口の前で立ち尽くす。
- 光の目標は、安全地帯を持つ光なら、半径 + 2 粗セル分だけ離した 8 方向の 1 つ（敵の通し番号 % 8）に置く。

### 3.4 譲り合い

敵にソリッド Collider を併用すると、正面から来た 2 体が永久に止まる。そこで `YieldToLeader` が、`entity.index` の大きいほうに道を譲らせる。

- 前方 1.5 m 以内（`kYieldRangeM`）に index の小さい敵が居て、進路からの横ずれが 0.8 m（`kYieldClearM`）未満のとき。
- 同じ向きへ進む先行者には付いていくだけ（譲らない）。止まっている相手と向かってくる相手には譲る。
- 退く側は「相手が寄っていない側」（相手が右にいれば左、同点は右）。横が閉なら後ずさり、それも閉なら止まる。判定は粗セル単位（`kYieldProbeM = 0.8`）。
- 履歴を持たない。全員の Tick 頭の位置と、先行者の `moveInput`（走査が昇順なので確定済み）の純関数。Tick を跨ぐ状態を持つと、巻き戻しでだけ割れる。
- 光の退避より前に置く（安全圏からの脱出が上書きする = 譲っている最中でも外へ出る）。

### 3.5 光の安全地帯

`safeRadius > 0` の光は、敵を追い出す。

- 半径内にいる敵は、光の中心から離れる向きに `runSpeed` で退避する。
- 半径の外にいる敵は、この Tick の線分（速度 × `dt`）が円に入るなら止める。壁との衝突は通常の `CharacterController` が処理する。

## 4. 前提と落とし穴

- `AgentSystem` は、スクリプト層の後・物理の前（フェーズ 3.4）で回る。同じ Entity にスクリプトが付いていると、AI が後から `moveInput` を上書きして勝つ。手で動かしたい敵には `AgentBrain` を付けない。
- `AcousticNav` の流れ場を Tick を跨いで持ち越さない。
- 敵は登らない。段差や坂が要る敵は NavMesh（`NavSystem`）の側で動かす。
- 流れ場が張れない目標（グリッド外、開セルへ寄せられない）は `-1`。呼び出し側は `fi >= 0` を確認する。
- 到達判定は粗セル 1 個ぶんの粒度。
- 変更するとき: 26 近傍表の順序、`kYield*`、乱数を引く箇所の増減（既存の全リプレイがずれる）。

## 5. テスト

[README](README.md) §7 の (21)（航法・流れ場・譲り合い・安全地帯）と (22)（FSM）、(23)（聴覚の鏡）。FSM のテストは、ボリューム有り、Patrol 開始、聞いたら Alert、Alert は 1 本も出さない、時間で Chase、Chase は出す、手がかりが切れたら Search、時間で Return を順に検査する。

## 6. 関連

- [README](README.md)
- [AcousticField](AcousticField.md)
- [Perception/README.md](../Perception/README.md)
- [Navigation/README.md](../Navigation/README.md)（NavMesh）
- [ADR-023](../../../../adr/ADR-023-navmesh.md)
