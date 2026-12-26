# Engine/Perception — AI の知覚

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Perception/`](../../../../../src/Engine/Engine/Perception/) |
| 層 | Engine |
| 関連する仕様 | [ADR-024](../../../../adr/ADR-024-ai-perception.md)、[engine_spec.md](../../../../../engine_spec.md)（フェーズ 3.4a） |
| 確認したコミット | `2863e97` |

## 1. 役割

エンティティが「見える」「聞こえる」「攻撃された」「触れられた」を判定し、結果を `AIPerceptionComponent` に書く。UE の AIPerception に相当する。受け持つ内容は次のとおり。

- 視覚: 距離、視野角、必ず気付く距離、見失う距離、視線（レイ）による遮蔽、陣営
- 聴覚: `ReportNoise` を距離で減衰させる `Distance` モードと、音響の耳が拾った音を読む `Acoustic` モード
- ダメージ: ゲーム側が `PerceptionReportDamage` で知らせた攻撃
- 接触: `CharacterController` どうしのカプセルの重なりと、前の Tick の物理のソリッド接触
- 記憶（最大 8 件、`forgetTicks` で忘れる）と、見失った相手の予測位置

受け持たないもの。

- 知覚の結果を使って行動を決めること → [`Engine/AI`](../AI/README.md)（ビヘイビアツリーの `FindNearestTarget` / `FindTarget` / `SearchArea` が `percepts` を読む）
- 音の波の伝搬と遮蔽 → `src/Engine/Engine/Acoustic/`（`Acoustic` モードの耳が使う）
- コンポーネントの定義と登録 → `src/Engine/Core/Ecs/Components.h`（本文書は読み取り元として参照する）

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`PerceptionSystem.h`](../../../../../src/Engine/Engine/Perception/PerceptionSystem.h) | `PerceptionSystem`、`PerceptionAttitude`、`PerceptionStats`、スクリプトから呼ぶ自由関数の宣言 |
| [`PerceptionSystem.cpp`](../../../../../src/Engine/Engine/Perception/PerceptionSystem.cpp) | 視覚・聴覚・ダメージ・接触の判定、記憶と予測、デバッグ線 |
| [`PerceptionSelfTest.h`](../../../../../src/Engine/Engine/Perception/PerceptionSelfTest.h) | `RunPerceptionSelfTest` の宣言 |
| [`PerceptionSelfTest.cpp`](../../../../../src/Engine/Engine/Perception/PerceptionSelfTest.cpp) | 回帰テスト |

## 3. 全体図

```mermaid
flowchart LR
    subgraph Inputs["入力"]
        A1["AIStimulusSource<br>見られる側"]
        A2["AcousticListener<br>音響の耳"]
        A3["solidContacts<br>前 Tick の物理"]
        A4["スクリプトの報告<br>ReportNoise / ReportDamage"]
    end
    subgraph State["状態 (全部コンポーネント)"]
        B1["AIPerception<br>設定 + 保留欄"]
        B2["percepts 最大 8 件"]
    end
    P["PerceptionSystem::Update<br>フェーズ 3.4a"]
    C1["BehaviorTreeSystem<br>FindNearestTarget など"]
    C2["スクリプト<br>PerceptionGet"]
    A1 --> P
    A2 --> P
    A3 --> P
    A4 -->|"保留欄へ書く"| B1
    B1 --> P
    P -->|"書く"| B2
    B2 --> C1
    B2 --> C2
```

`PerceptionSystem` は状態を持たない。`PerceptionStats` だけがメンバーで、計測用である。結果も報告の保留欄も `AIPerceptionComponent` のフィールドなので、SimSnapshot の World 節とワールドハッシュにそのまま入る（ADR-024 決定 2）。

## 4. 主要な型

### 4.1 `PerceptionAttitude`

相手の陣営への態度。`Friendly`（同じ陣営）、`Neutral`、`Hostile`（`hostileMask` のビットが立つ陣営）の 3 値。

### 4.2 `PerceptionStats`

計測用で、sim 状態ではない。`Update` の冒頭で作り直す。

| メンバー | 型 | 意味 |
|---|---|---|
| `perceivers` | `int` | 直近の `Update` で処理した `AIPerception` の数 |
| `losRays` | `int` | 撃った視線のレイの数（知覚者ごとの値を添字順に合算） |
| `losColliders` | `int` | 視線の判定に集めたコライダーの数。レイを撃つ段に入った知覚者がいたときだけ設定 |
| `updateUs` | `double` | `Update` 全体の時間（マイクロ秒） |

### 4.3 `AIPerceptionComponent` / `AIStimulusSourceComponent` / `AIPercept`

定義は `src/Engine/Core/Ecs/Components.h`。判定に使うフィールドの既定値を示す。

`AIPerceptionComponent`（見る・聞く側）

| メンバー | 型 | 既定値 | 意味 |
|---|---|---|---|
| `sightEnabled` / `hearingEnabled` / `damageEnabled` / `touchEnabled` | `bool` | 全部 `true` | 感覚ごとの有効 |
| `sightRadius` | `float` | 15.0 m | 見つける距離 |
| `loseSightRadius` | `float` | 18.0 m | 前の Tick に見えていた相手を見失う距離。`sightRadius` 未満なら `sightRadius` として扱う |
| `fovDeg` | `float` | 90.0 度 | 視野角（全角）。360 以上なら角度を見ない |
| `eyeHeight` | `float` | 1.6 m | 目の高さ。scale は掛けない |
| `autoSuccessRange` | `float` | 0.5 m | この距離以内は角度と遮蔽に関係なく見える |
| `losLayerMask` | `uint32_t` | `0xFFFFFFFF` | 視線を遮るコライダーのレイヤー |
| `hearingMode` | `int32_t` | `hearingmode::kDistance` | `kDistance`（0）か `kAcoustic`（1） |
| `hearingRange` | `float` | 20.0 m | これより遠い音は聞こえない |
| `hearingThreshold` | `float` | 0.05 | 減衰後の音量がこれ未満なら聞こえない |
| `faction` | `int32_t` | 1 | 自分の陣営（0..31）。`kMaxFactions` は 32 |
| `hostileMask` | `uint32_t` | `0xFFFFFFFF` | ビット i が立つ陣営 i は敵。自分の陣営は常に味方 |
| `detectEnemies` / `detectNeutrals` / `detectFriendlies` | `bool` | `true` / `false` / `false` | どの態度の相手を知覚対象にするか |
| `hearUnaffiliated` | `bool` | `true` | `AIStimulusSource` を持たない音源の音も聞くか |
| `forgetTicks` | `int32_t` | 600 Tick | 最後に知覚してからこれを過ぎた相手を忘れる |
| `predictionTicks` | `int32_t` | 60 Tick | 見失った後、最後の速度で何 Tick 先まで予測するか |
| `forwardAxis` | `int32_t` | `perceptionforward::kZ` | 前方を決めるワールド行列の軸。2D は `kX`（+X 行） |
| `perceivedCount` / `seenCount` | `int32_t` | 0 | `percepts` の有効件数 / この Tick に見えている数 |
| `percepts` | `AIPercept[8]` | 空 | 知覚結果。`kMaxPercepts` = 8 |
| `pendingNoiseSource` / `pendingNoisePos` / `pendingNoiseStrength` | `EntityID` / `XMFLOAT3` / `float` | 無し / 0 / 0 | 音の保留欄。強さ 0 = 保留なし |
| `pendingDamageSource` / `pendingDamagePos` / `pendingDamageAmount` | 同上 | 無し / 0 / 0 | ダメージの保留欄。量 0 = 保留なし |
| `drawDebug` | `bool` | `true` | Play 中にデバッグ線を描く（ハッシュ対象外） |

`AIStimulusSourceComponent`（見られる側）は `faction`（既定 0 = プレイヤー）、`targetHeight`（既定 1.0 m。見られる点の高さ）、`sightEnabled` / `hearingEnabled` / `touchEnabled`（既定 `true`）を持つ。これが付いていない物は視覚の対象にならない。

`AIPercept`（知覚した相手 1 件、64 バイト）

| メンバー | 型 | 意味 |
|---|---|---|
| `target` | `EntityID` | 相手。名乗らない音（鳴らした者がいない音）は `kNullEntity` の 1 件にまとまる |
| `lastSensedTick` | `uint64_t` | 最後に知覚した Tick |
| `currentSenses` | `uint32_t` | この Tick に知覚した感覚（`perceptionsense` のビット。`kSight` 1、`kHearing` 2、`kDamage` 4、`kTouch` 8） |
| `lastSenses` | `uint32_t` | 最後に知覚した Tick の感覚 |
| `lastSensedPos` | `XMFLOAT3` | 最後に知覚した位置。視覚は見られる点、聴覚は音の位置 |
| `strength` | `float` | 視覚は `1 - 距離 / 半径`、聴覚は減衰後の音量、ダメージは量、接触は 1 |
| `velocity` | `XMFLOAT3` | 視覚で続けて見た位置から求めた速度（m/秒） |
| `predictedPos` | `XMFLOAT3` | 見失った後の予測位置。見えている間は `lastSensedPos` |

### 4.4 `PerceptionSystem.cpp` 内部の型

無名名前空間の型。`Update` の途中で作る一時データで、Tick をまたいで残らない。

| 型 | 内容 |
|---|---|
| `Perceiver` | 見る側 1 体。`entity`、`perception`（書き込み先）、`ear`（`AcousticListener`）、`cc`、`pos`（足元）、`eye`、`forward`（正規化したワールド前方。長さ 0 なら視野角の判定は常に失敗） |
| `Stimulus` | 見られる側 1 体。`entity`、`source`、`cc`、`pos`、`point`（見られる点 = `pos` + (0, `targetHeight`, 0)） |
| `LosCollider` | 視線を遮りうるコライダー 1 個。`entity`、`pose`（`ShapePose`）、`layer` |
| `SenseEvent` | この Tick に起きた知覚 1 件。`target`、`sense`、`pos`、`strength` |

### 4.5 定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kMaxLosRaysPerPerceiver` | 16 | 1 体が 1 Tick に撃つ視線の本数の上限 |
| `kPerceiverGrain` | 2 | 並列化の最小単位（知覚者数） |
| `kLosEpsilon` | 0.01 m | レイが相手の手前でこれ未満の距離に当たったものは遮蔽にしない（相手の表面の数値誤差） |
| `kTouchMargin` | 0.05 m | `CharacterController` の接触は、水平距離が半径の和 + この値以下 |
| `kMaxVelocityGapTicks` | 10 Tick | 速度の推定に使う 2 回の目撃の最大間隔 |

## 5. 主要な関数

### 5.1 `PerceptionSystem::Update`

```cpp
void Update(World& world, uint64_t tick, float dt, const std::vector<SolidContact>& contacts);
```

- 入力: World、現在の Tick 番号、固定 dt（秒）、前の Tick の物理のソリッド接触。
- 出力: 各 `AIPerceptionComponent` の `percepts`、`perceivedCount`、`seenCount` を書き直し、保留欄を 0 に戻す。
- 呼び出し元: `TickRunner.cpp` の Tick 処理。`stepSim` が真のときだけ、音響（フェーズ 3.4）の後・`BehaviorTreeSystem::Update` の前に呼ぶ。
- 存在ゲート: `AIPerception` が 1 つも無ければ、集める走査だけで戻る。乱数もハッシュも触らない。

手順は 6 章の図を参照。

### 5.2 `PerceptionReportNoise`

```cpp
int PerceptionReportNoise(World& world, const float pos[3], float loudness, float range, EntityID instigator);
```

- 入力: 音の位置、音量、到達距離、鳴らした者。
- 処理: `hearingMode == kDistance` の全 `AIPerception` を走査する。次のどれかなら飛ばす。
  - 無効なエンティティ、`hearingEnabled` が偽
  - 鳴らした者（または鳴らした者を含む刺激源の持ち主）が自分自身か、自分の子孫
  - 鳴らした者に `AIStimulusSource` があり、`hearingEnabled` が偽、または態度が知覚対象でない
  - `AIStimulusSource` が無く `hearUnaffiliated` が偽
  - 目（位置 + (0, `eyeHeight`, 0)）との距離 `d` が `range` か `hearingRange` を超える
  - 音量 `strength = loudness * (1 - d / range)` が `hearingThreshold` 未満
- 出力: 聞こえた `AIPerception` の数。保留欄は `strength` が現在の `pendingNoiseStrength` より厳密に大きいときだけ上書きする。同じ強さなら先に届いた方が残る。
- 呼び出し元: `EngineApiTable.cpp` の `PerceptionReportNoise`（ABI v25）。スクリプトの Update / LateUpdate / OnCollision などから呼ぶ。
- 鳴らした者は `FindStimulusOwner` で親をたどり、最初の `AIStimulusSource` を持つエンティティ（刺激源の持ち主）に正規化する。

### 5.3 `PerceptionReportDamage`

```cpp
bool PerceptionReportDamage(World& world, EntityID victim, EntityID instigator, float amount, const float hitPos[3]);
```

- 入力: 被害者、攻撃者、ダメージ量、当たった点。
- 処理: 被害者に `AIPerception`（`damageEnabled`）が無い、`amount` が 0 以下または非有限なら `false`。位置は攻撃者のワールド位置を優先し、無ければ `hitPos`（有限値のとき）、それも無ければ被害者の位置を使う。`amount` が保留欄の `pendingDamageAmount` より大きいときだけ上書きする。
- 陣営では絞らない（攻撃されたら誰が相手でも気付く）。
- 呼び出し元: `EngineApiTable.cpp` の `PerceptionReportDamage`。

### 5.4 `PerceptionCanSee`

```cpp
bool PerceptionCanSee(World& world, EntityID observer, EntityID target, uint64_t tick);
```

`Update` の視覚と同じ規則（陣営、距離、視野角、視線）で、今見えるかを即座に返す。結果を `percepts` へ書かない。視線のレイの本数に上限は無い。見失う距離は、前の Tick に見ていたとき（`WasSeenLastTick`）だけ使う。呼び出し元は `EngineApiTable.cpp` の `PerceptionCanSee`（スクリプト API）。ビヘイビアツリー（[`Engine/AI`](../AI/README.md)）は、この関数を呼ばず `percepts` を直接読む。

### 5.5 内部関数

| 関数 | 役割 |
|---|---|
| `PerceptionAttitudeOf` / `PerceptionDetects` | 陣営の態度の判定と、態度が `detect*` に含まれるかの判定。範囲外の陣営は `Neutral` |
| `MakePerceiver` / `MakeStimulus` | ワールド行列から位置、目、前方、見られる点を作る。前方は +Z 行（`forwardAxis` が `kX` なら +X 行） |
| `Detects` | 自分自身と、自分の子に付いた刺激源を除外し、態度で絞る |
| `SightGeometry` | 距離と角度の判定。戻り値は 0（範囲外）、1（範囲内。視線の確認が要る）、2（必ず気付く距離の内側。視線を見ない） |
| `SightStrength` | `max(1 - dist / radius, 0)`。`radius` が 0 以下なら 1 |
| `LineOfSight` | 目から見られる点へレイを撃ち、遮る物が無いか調べる |
| `CollectLosColliders` | トリガーと無効なエンティティを除くコライダーと、タイルマップ・SpriteShape の箱を集め、エンティティキー順に並べる |
| `WasSeenLastTick` | 前の Tick（`lastSensedTick + 1 == tick`）に視覚で見ていたか |
| `Merge` | `SenseEvent` 1 件を `percepts` へ反映する。スロット確保、速度推定、感覚ビットの更新、位置の選択を行う |
| `AppendDebugLines` | `drawDebug` の立った知覚者について、見えている相手への線（緑）、最後の位置の十字（黄）、予測位置への線と十字（橙）を出力レーンへ足す。呼び出し元は `TickRunner.cpp` |

## 6. 処理の流れ

`Update` の 1 回分。

```mermaid
flowchart TD
    S0["知覚者を集める<br>AIPerception + WorldMatrix"] --> S1{"知覚者が 0 体?"}
    S1 -->|"はい"| E0["戻る"]
    S1 -->|"いいえ"| S2["キー順に並べ替え"]
    S2 --> S3["刺激源を集めてキー順に並べ替え"]
    S3 --> S4["視覚の候補があれば<br>コライダーを 1 回集める"]
    S4 --> S5["前 Tick の接触を<br>EntityID の対へ引く"]
    S5 --> S6["知覚者ごとに並列<br>ParallelRanges"]
    S6 --> S7["視覚 → 聴覚 → ダメージ → 接触<br>の順で SenseEvent を積む"]
    S7 --> S8["Merge で percepts へ反映"]
    S8 --> S9["忘却と予測位置の計算"]
    S9 --> S10["キー順に並べ替えて<br>perceivedCount を確定"]
```

各段階の詳細。

1. 存在ゲート: `AIPerception` と `WorldMatrix` を持つ有効なエンティティを `Perceiver` として集める。0 体なら戻る。
2. `Perceiver` と `Stimulus` を `KeyLess`（`index`、次に `generation` の昇順）で並べる。`World` の走査順（アーキタイプ順）に結果を依存させないため。
3. 視覚が有効な知覚者がいて刺激源があれば、`CollectLosColliders` を 1 回だけ呼ぶ。`ForEachArchetype` は並列段に持ち込めないので、直列段で済ませる（ソースのコメント）。
4. 接触: `contacts` の `key` の上位 32 bit と下位 32 bit を `entity.index` として、コライダーを持つエンティティの表から `EntityID` に引く。消えたエンティティが混じるとその接触は捨てる。ペアは両向きで積む。
5. 並列段: `jobs::System().ParallelRanges(perceivers.size(), kPerceiverGrain, ...)`。各知覚者が書くのは自分の `AIPerceptionComponent` だけで、ほかの知覚者・刺激源・コライダーは読み取りだけである。scratch（`events` など）はレンジごとに持ち、ワーカー間で共有しない。レイ数は `raysPerPerceiver` に知覚者ごとに数え、並列段の後で添字順に合算する。
6. 知覚者ごとに、先に `percepts[i].currentSenses` を 0 に戻し、`SenseEvent` を視覚 → 聴覚 → ダメージ → 接触の順に積む。この順は `Merge` の前提で、視覚の event が先に来ないと速度の推定が壊れる（`Merge` のコメント）。
7. `Merge` で `percepts` へ反映した後、忘却と予測を行い、先頭へ詰めて残りを `AIPercept{}` で埋め、並べ替える。

### 6.1 視覚の手順

1. `sightEnabled` と刺激源の `sightEnabled` が真で、`Detects` が真の相手だけを見る。
2. `WasSeenLastTick` で半径を決める。前 Tick に見えていた相手は `max(loseSightRadius, sightRadius)`、そうでなければ `sightRadius`。
3. `SightGeometry` が 2 を返した相手（`autoSuccessRange` 以内）は視線を撃たずに `SenseEvent` にする。1 を返した相手は `sightCandidates` に `(距離, 添字)` で積む。
4. `sightCandidates` を `std::sort` で近い順に並べる（同距離は `stimuli` の添字順 = エンティティキー順）。先頭から最大 `kMaxLosRaysPerPerceiver` 本だけ `LineOfSight` を撃つ。溢れた相手はその Tick は見えない扱い。

```mermaid
flowchart TD
    V0["刺激源 s"] --> V1{"sightEnabled かつ<br>Detects?"}
    V1 -->|"いいえ"| VX["対象外"]
    V1 -->|"はい"| V2["wasSeen で半径を決める"]
    V2 --> V3{"dist > radius?"}
    V3 -->|"はい"| VX
    V3 -->|"いいえ"| V4{"dist <= autoSuccessRange?"}
    V4 -->|"はい"| VA["視線なしで SenseEvent"]
    V4 -->|"いいえ"| V5{"視野角の内側?"}
    V5 -->|"いいえ"| VX
    V5 -->|"はい"| V6["候補に積む"]
    V6 --> V7["近い順に 16 本まで<br>LineOfSight"]
    V7 --> V8{"遮られない?"}
    V8 -->|"はい"| VA
    V8 -->|"いいえ"| VX
```

視野角の判定は、`fovDeg < 360` のときだけ行う。見る側の前方 `forward` と目から見られる点へのベクトルの内積を距離で割った値 `dot` が、`cos(fovDeg / 2)` 未満なら範囲外。

### 6.2 聴覚・ダメージ・接触

- `Acoustic` モード: 耳（`AcousticListenerComponent`）の `lastHeardTick` が 0 でなく、現在の Tick と等しく、`lastLoudness >= hearingThreshold` のときだけ聞く。`lastHeardTick == 0` は「まだ聞いていない」を表す（ソースのコメント ★）。距離は目と `lastHeardPos` の間で測り、`hearingRange` 以内、自分の音でない、陣営が対象、のすべてを満たせば `SenseEvent` にする。
- `Distance` モード: `pendingNoiseStrength > 0` なら保留欄から `SenseEvent` を作る。
- どちらのモードでも、保留欄（音）は Update の中で必ず 0 に戻す。ダメージの保留欄も同じ。保留を作った相手が `World::IsAlive` で偽なら、`target` を `kNullEntity`（名乗らない音）にする。
- 接触: (a) 両方に `CharacterController` があれば、水平距離が `半径の和 + kTouchMargin` 以内で、カプセルの高さ範囲が重なれば接触。(b) そうでなければ前 Tick の `touchPairs` に、見る側の体（自分か子孫）と相手の体の組があれば接触。強さは 1。

## 7. アルゴリズム解説

### 7.1 視線の本数を件数で絞る

視線は、集めた全コライダーに `shapes::Raycast` を撃つ総当たりで、1 本あたり O(コライダー数) になる。1 体の 1 Tick あたりの本数を 16 に固定し、時間では打ち切らない。時間で打ち切ると機種によって結果が変わり、決定性を壊すため（ADR-024 決定 4）。`RaycastWorld` は呼ぶたびにコライダーを集め直すので使わず、自前で 1 回だけ集める。

遮蔽の判定は、当たったコライダーが「見る側自身・祖先・子孫」または「相手の子孫（相手自身を含む）」なら遮蔽にしない。階層をたどる `IsAncestorOrSelf` は、レイが当たったときだけ呼ぶ（レイ 1 本あたりの費用を抑えるため、ソースのコメント）。

ADR-024 の計測値（Release）は、見張り 50 体 × 相手 50 体 + 壁 20 枚で 1 Tick 平均 0.21 ms、Debug は約 7 ms。

### 7.2 見失う距離（ヒステリシス）

見えている相手は `loseSightRadius`、見えていない相手は `sightRadius` で判定する。境界でちらつくのを防ぐ。「見えていた」は `percepts` の `lastSenses` に `kSight` が立ち、`lastSensedTick + 1 == tick` であること。

### 7.3 速度の推定と予測

`Merge` が視覚の `SenseEvent` を受けたとき、次の条件を全部満たせば速度を求める。

- 前回の `lastSenses` に `kSight` がある
- `gap = tick - lastSensedTick` が 1 以上 10（`kMaxVelocityGapTicks`）以下
- `dt > 0`

式は `velocity = (今の位置 - lastSensedPos) / (gap × dt)`。条件を満たさなければ `velocity = 0`。

`Update` の最後で、この Tick に見えていない相手の `predictedPos` を次の式で求める。

```
ahead = min(age, predictionTicks)   // age = tick - lastSensedTick
predictedPos = lastSensedPos + velocity × (ahead × dt)
```

見えている相手は `predictedPos = lastSensedPos`。重力、曲がり角、ナビメッシュは見ない直線予測である（ADR-024「既知の限界」）。

### 7.4 記憶スロットの管理

`percepts` は固定 8 件。

- `Merge` は、同じ `target` のスロットを線形に探す。無ければ空きスロットを使う。
- 満杯なら、この Tick に知覚していない（`currentSenses == 0`）中で `lastSensedTick` が最も古い相手を追い出す。同じ古さなら `target` のキーが大きい方。全員を知覚中なら新しい相手を捨てる。
- 視覚の候補は近い順に入るので、10 体見えても近い 8 体が残る。
- 同じ Tick に複数の感覚で知覚したときの `lastSensedPos` は、感覚の優先度が高い方を採る（`SensePriority`: 視覚 4 > 接触 3 > ダメージ 2 > 聴覚 1）。
- 最後に、`forgetTicks` を超えて経過した記憶と、`target` が `World::IsAlive` で偽の記憶を消す。消えた相手は即座に忘れる。
- 残りは `kNullEntity`（名乗らない音）を先頭にして、次にキー順で並べ替える。スロットの埋まり方に結果を依存させないため。

## 8. 前提と落とし穴

- **決定性**: 並列段の各ワーカーは自分の `AIPerceptionComponent` だけを書く。入力は `perceivers` / `stimuli` のキー順で固定し、`World` のアーキタイプ走査順を結果に使わない。乱数は使わない。
- **読む行列は前 Tick の確定値**: ワールド行列は `TransformSystem` が前の Tick に確定したもの。接触も前 Tick の物理の出力（ソースのコメント ★）。
- **報告のタイミング**: `PerceptionReportNoise` / `PerceptionReportDamage` は呼んだ時点で保留欄へ書く。次の `Update` が消費するので、スクリプトの LateUpdate や OnCollision から呼んでも取りこぼさない。
- **保留欄は 1 Tick に 1 件**: 音もダメージも、受け手ごとに最も強い 1 件だけが残る。
- **`ReportNoise` は `Distance` モード専用**: `Acoustic` モードの `AIPerception` には届かない。壁で回り込む音を出したいときは `AcousticEmitter` を使う（ADR-024 決定 5）。
- **`Update` は `stepSim` が偽の Tick では呼ばれない**: 一時停止中は保留欄も `percepts` も動かない。
- **視野は 3D の円錐**: 上下も同じ全角。視線は目から見られる点 1 本だけで、体の一部が見える状態は判定しない（ADR-024）。
- **`PerceptionCanSee` は `Update` と少し違う**: 視線の本数の上限がない。見失う距離の判定は `percepts` の記録に依存するので、`Update` を回す前の初回は `sightRadius` で判定する。
- **ハッシュ対象**: `percepts` と保留欄は sim 状態。`drawDebug` はハッシュ対象外（`Components.h` のコメント）。
- **ADR との差**: ADR-024 は「前方 = ワールド行列の +Z」と書くが、実装には `forwardAxis`（M94u で追加、2D は +X）がある。また ADR は視線の判定に「自前で集めたコライダー」と書くが、実装はタイルマップ・SpriteShape の箱（`physicsquery::CollectStaticShapes`）も遮蔽に加えている。

## 9. テスト

[`PerceptionSelfTest.cpp`](../../../../../src/Engine/Engine/Perception/PerceptionSelfTest.cpp) の `RunPerceptionSelfTest` が、`TransformSystem` と `PerceptionSystem` だけを回す最小の Tick で次を固定している。

| 項目 | 固定している性質 |
|---|---|
| 視覚の距離と視野角 | 見える距離の外、視野角の外、真後ろは見えない。`autoSuccessRange` 以内は真後ろでも見える |
| 壁 | 壁が遮る。トリガー、`losLayerMask` から外れたレイヤー、相手の体のコライダーは遮らない |
| 見失う距離 | 見えている相手は `loseSightRadius` まで追い、外で見失う。見失った相手は見える距離に入るまで見つからない |
| 陣営 | 敵だけ見える既定と、中立・味方を有効にした場合。`PerceptionAttitudeOf` の値 |
| 記憶と予測 | 歩く相手の速度推定、見失い後の予測位置の式、`forgetTicks` で忘れる、消えた相手は即座に忘れる |
| スロット上限 | 10 体見えても 8 件、近い順 |
| `Distance` モードの聴覚 | 距離による減衰（`1 - 5/10 = 0.5`）、聞こえる距離、閾値、自分の音・味方の音の除外、所属なしの音と `hearUnaffiliated` |
| `Acoustic` モード | `ReportNoise` を距離で判定しない。耳に届いたのが前 Tick なら今は聞いていない |
| ダメージと接触 | 見えない攻撃者のダメージ、`AIPerception` の無い相手には知らせられない、`CharacterController` どうしの接触 |
| スクリプト API（ABI v25） | `EngineApi` の表越しに `PerceptionCanSee` / `ReportNoise` / `ReportDamage` / `PerceptionGetCount` / `PerceptionGet` を呼ぶ |
| 存在ゲートとスナップショット | `AIPerception` が無いシーンでハッシュと RNG が動かない。途中で撮った SimSnapshot へ戻して 120 Tick 進めた毎 Tick のハッシュが連続実行と一致する |
| 2D | `forwardAxis = 1` の前方、`Tilemap` の壁による遮蔽、`Tilemap.layer` による遮蔽の可否 |
| 計測 | 50 体が 50 体を見る計測シーンで、視線のレイを撃っていること |

ビヘイビアツリー側から知覚を使うテストは [`BehaviorTreeSelfTest.cpp`](../../../../../src/Engine/Engine/AI/BehaviorTreeSelfTest.cpp) にある。

## 10. 関連

- [ADR-024: AI の知覚](../../../../adr/ADR-024-ai-perception.md)
- [ADR-025: ビヘイビアツリー](../../../../adr/ADR-025-behavior-tree.md)
- [`Engine/AI`](../AI/README.md)（知覚の結果を読む側）
- `src/Engine/Core/Ecs/Components.h` の `AIPerceptionComponent` / `AIStimulusSourceComponent`
