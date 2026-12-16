# Engine/Acoustic — 音響伝播（波面・聴者・敵の耳）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Acoustic/`](../../../../../src/Engine/Engine/Acoustic/) |
| 層 | Engine（シミュレーション層。波スロット表だけが sim 状態） |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md)、[ADR-017](../../../../adr/ADR-017-acoustic-audio.md)（音響の音声化）、[ADR-023](../../../../adr/ADR-023-navmesh.md)（汎用ナビ） |
| 確認したコミット | `2863e97` |

## 1. 役割

「音がどう伝わるか」をボクセルグリッド上で計算する。壁で遮られ、角を回り込み、遠くほど弱くなる。この場を 3 つが使う。

| 使う側 | 何に使うか |
|---|---|
| 敵（`AgentSystem`） | 聴者（`AcousticListenerComponent`）の鏡に「最後に聞いた位置と大きさ」を書き、敵が追う |
| 音声（[Audio/Spatial](../Audio/Spatial/AcousticAudio.md)） | 遮蔽・回折・部屋の広さ（残響）を、鳴る音の音量・LPF・定位へ変える |
| 描画 | 残光ボリュームと波面の円。描画レーン専用 |

受け持たない。

- 距離減衰の式 `RolloffGain` → [Audio/Spatial/README.md](../Audio/Spatial/README.md)
- 音響の結果を `AudioSpatial` に変える整形 → [Audio/Spatial/AcousticAudio.md](../Audio/Spatial/AcousticAudio.md)
- 汎用の移動（段差・坂・回避）→ NavMesh（ADR-023）。音響ナビは音の通り道だけを使う
- 衝突の検出（`SolidContact` を作る側）→ `src/Engine/Engine/Physics/`

## 2. 構成ファイル

| ファイル | 役割 | 詳細 |
|---|---|---|
| [`AcousticGrid.h`](../../../../../src/Engine/Engine/Acoustic/AcousticGrid.h) | グリッド記述子、チャンファ重み、`EnergyAt`、衝撃の強さ、残光の符号化の宣言と inline 関数 | [AcousticField](AcousticField.md) §3 |
| [`AcousticGrid.cpp`](../../../../../src/Engine/Engine/Acoustic/AcousticGrid.cpp) | 26 近傍表 `kNeighbors`、`WorldToCell`、`CellToWorldCenter`、`MakeGridDesc`、`EnergyAt`、`SameGrid` | [AcousticField](AcousticField.md) §3 |
| [`AcousticField.h`](../../../../../src/Engine/Engine/Acoustic/AcousticField.h) | 波スロット表、距離場、残光、波面の円の宣言 | [AcousticField](AcousticField.md) |
| [`AcousticField.cpp`](../../../../../src/Engine/Engine/Acoustic/AcousticField.cpp) | `Sync`、占有ベイク、Dial 法、`Emit`、`DrainEmitters`、`DrainImpacts`、`Advance`、残光、波面の円 | [AcousticField](AcousticField.md) |
| [`AcousticNav.h`](../../../../../src/Engine/Engine/Acoustic/AcousticNav.h) | 航法グリッドと流れ場の宣言 | [AgentAI](AgentAI.md) §2 |
| [`AcousticNav.cpp`](../../../../../src/Engine/Engine/Acoustic/AcousticNav.cpp) | 粗グリッドの構築、流れ場、向きの取得、到達判定、最寄りの辿れる点 | [AgentAI](AgentAI.md) §2 |
| [`AgentSystem.h`](../../../../../src/Engine/Engine/Acoustic/AgentSystem.h) | `AgentState`、`AgentSystem` の宣言 | [AgentAI](AgentAI.md) §3 |
| [`AgentSystem.cpp`](../../../../../src/Engine/Engine/Acoustic/AgentSystem.cpp) | 敵の FSM、センサー、譲り合い、光の安全地帯 | [AgentAI](AgentAI.md) §3 |
| [`AcousticDebugDraw.h`](../../../../../src/Engine/Engine/Acoustic/AcousticDebugDraw.h) | `AcousticDebugFlags`、`BuildAcousticDebugLines` の宣言 | §6 |
| [`AcousticDebugDraw.cpp`](../../../../../src/Engine/Engine/Acoustic/AcousticDebugDraw.cpp) | 波面・占有・音源・聴者・境界のデバッグ線 | §6 |
| [`AcousticSelfTest.h`](../../../../../src/Engine/Engine/Acoustic/AcousticSelfTest.h) | `RunAcousticSelfTest` の宣言 | §7 |
| [`AcousticSelfTest.cpp`](../../../../../src/Engine/Engine/Acoustic/AcousticSelfTest.cpp) | 回帰テスト（24 項目 + 枝番） | §7 |

## 3. 全体図

```mermaid
flowchart TD
    VOL["AcousticVolume<br>ボリューム 1 個"] --> SY["Sync<br>占有ベイク"]
    COL["静的 Collider"] --> SY
    SY --> OCC["占有グリッド<br>導出値"]
    EMT["AcousticEmitter<br>足音・スクリプト"] --> DE["DrainEmitters"]
    CON["SolidContact<br>前 Tick の接触"] --> DI["DrainImpacts"]
    DE --> EM["Emit"]
    DI --> EM
    AGS["AgentSystem<br>敵の声"] --> EM
    EM --> WT["波スロット表<br>32 本 sim 状態"]
    OCC --> ADV["Advance<br>1 リング前進"]
    WT --> ADV
    ADV --> DF["距離場<br>導出値"]
    DF --> MIR["AcousticListener の鏡<br>lastHeardPos ほか"]
    DF --> GL["残光 glow<br>描画レーン"]
    MIR --> AGS
    WT --> AA["AcousticAudio<br>Audio/Spatial"]
    DF --> AA
    OCC --> NAV["AcousticNav<br>粗グリッド"]
    NAV --> AGS
```

## 4. 状態の置き場所

このフォルダの鍵は、何が sim 状態で何が導出値かを分けていること。

| 状態 | 区分 | 置き場所 | ハッシュ・スナップショット |
|---|---|---|---|
| 波スロット表 `waves_`（32 本） | **sim 状態** | `AcousticField` | 入る（`HashAcousticWaves`、スナップショット節 `'ACU1'`） |
| 聴者の鏡（`lastHeardTick` など） | sim 状態（ECS コンポーネント） | `AcousticListenerComponent` | コンポーネントとして入る |
| 敵の状態（`AgentBrainComponent`） | sim 状態（ECS コンポーネント） | ECS | コンポーネントとして入る |
| 占有・距離場・航法グリッド・流れ場 | 導出値 | `AcousticField` / `AcousticNav` | 入らない。引き直せる |
| 残光 `glow_`、波面の円（`front_`、`previews_`） | 描画レーン | `AcousticField` | 入らない |
| 床材ヒント `waveSoundHint_` | 音レーン | `AcousticField` | 入らない（復元後の古い波は 0 に見える） |

Tick 内の順序（`TickRunner.cpp` フェーズ 3.4。`stepSim` のときだけ回る）。

1. `Sync`: ボリュームを探し、占有を必要なら焼き直す。
2. `DrainEmitters`: エミッタの発音要求と足音を波にする。
3. `DrainImpacts`: **前 Tick** の `SolidContact` から衝撃音の波を立てる（意図的な 1 Tick 遅延）。
4. `Advance`: 全波を 1 リング進め、聴者の鏡へ到達を配る。
5. `AgentSystem::Update`: 伝播の直後（今 Tick に届いた音を消費する）かつ物理の前（書いた `moveInput` が同じ Tick で歩数になる）。
6. `DecayVisual`（`ShouldDecayVisual` が真のとき）と、`!resim` のときの `UpdateFrontPreview`。

呼び出し元は `TickRunner` で、`AgentSystem` は `HeadlessSim` と `EngineLoop` が持つ。

## 5. 守っている規則

- 順序を決めるものは全部整数。チャンファ距離（11 / 16 / 19）、バケット、26 近傍の表順。`float` は整数から導く末端の 1 式だけ（`ChamferToMeters`、向きの正規化）。
- 並べ替えは明示キー（`entity.index` 昇順）。アーキタイプの列挙順や生成順に頼らない。
- 伝播中に材質で減衰させない。エネルギーが経路依存になり、セル配列が sim 状態に入ってしまうため。
- 満杯の `Emit` は最古を潰さず `false` を返す。例外は敵の声だけ（`agentPriority`）。
- 導出値（占有・距離場）は `Rebuild` で引き直せる。増分で育てた場と、引き直した場は `memcmp` で一致する（テスト (9)）。
- 敵の存在ゲート: `AgentBrain` が 0 個なら `world.Rng()` を 1 回も引かない。引くと既存の全リプレイの乱数列がずれる。
- 描画レーン（残光・波面の円）は sim 状態を読むだけで書かない。巻き戻し中（`resim`）は波面の円の更新を飛ばす。

## 6. デバッグ可視化

`AcousticDebugFlags`（既定は全部 off、グローバル 1 個）を `GetAcousticDebugFlags()` で取る。`TickRunner` が Tick の頭で `debugLines` を空にし、`BuildAcousticDebugLines` が線を追記する。`Physics/PhysicsDebugDraw` と同じ型（World と場を読むだけ、出力は線への一方通行、`.rep` に影響しない）。

| フラグ | 描くもの |
|---|---|
| `frontier` | 直近に確定したリングのセル。親の方角へ短い線（回り込みの向き）。色は音色、明るさはエネルギー |
| `occupancy` | 開セルに面した閉セルの十字（くすんだ青灰） |
| `waveOrigin` | 音源セルの大きい十字。音色 0〜3 で水色・白・橙・桃 |
| `listener` | 聴者の十字（緑）と、最後に聞いた位置への線（黄） |
| `bounds` | ボリュームの AABB の 12 辺（水色）。壁より低いと波が壁を飛び越えるのを目で確かめる用 |

出力量は上限付き（占有 24000、波面 24000 本。128x32x128 の占有を全部描くと 150 万本になるため）。`frontier` は距離配列から引き直す（バケットは処理後に空になるため）。線の向きは AI が読む親方向と同じ 1 バイト。

## 7. テスト

`RunAcousticSelfTest`（スイート名 `acoustic`、Fast 層）。World もウィンドウも作らないヘッドレス実行。見出しの番号と、`check` の文言から確認した内容。

| 番号 | 固定している性質 |
|---|---|
| (1)〜(4) | グリッドの寸法・最小角・往復変換、チャンファ重みが球の 2% 以内、26 近傍の重みと「全 26 本が 1 回ずつ」「反対向きが `25 - i`」、0 次元・0 セルサイズ・上限超えの拒否 |
| (5) | 占有ベイク: 1 m の箱がちょうど 2x2x2 セルを閉じる。署名が不変なら不変、コライダを動かすと変わる。トリガーは遮らない |
| (6) | ハッシュの中立性（波がハッシュに入る側と、導出値が入らない側） |
| (7)〜(8b) | `DebugSetGrid`、L 字迷路で壁を貫通せず角を回り込む、軸平行 1 セル厚の壁は漏らさない |
| (9) | 増分で育てた場と `Rebuild` で引き直した場がビット同一（最重要の不変条件） |
| (10)〜(11) | スロット割当（最小 index の空き、満杯は false、敵の声だけ最古の非敵を追い出す）、原点が閉セルなら開セルへ寄せる |
| (12)〜(15) | エネルギーは整数距離の純関数、床材（出荷している `.physmat.json`）が発音を決める、到達距離 → `maxRing` は切り捨て、力積 → 発音倍率 |
| (16)〜(19) | 残光と波面の円は描画レーン（ハッシュが動かない）、減衰は単調で必ず 0 に届く、残光は閉セルに入らず「聞こえた所しか光らない」、符号化が 2% 以内で復元 |
| (20) | 法線押し出しが壁面で開セルを拾う。シェーダ `acoustic_common.hlsli` の `AcousticSample` の幾何を CPU で再現し、押し出し量 0.75 セルが隣の開セルに入る（2 セル先へは行かない）ことを残光で確かめる |
| (21) | 流れ場: 勾配を降りると目標に着く、壁に入らない、同じ目標は同じ場、12 個の異なる目標を 1 Tick で捌く、履歴を持たない、譲り合い、光の安全地帯（半径の描画・ハッシュ・シーン往復・スナップショット）、壁の隙間だけを越える |
| (22) | 敵 FSM: Patrol から始まり、聞こえたら Alert、Alert は 1 本も波を出さない、時間で Chase、追跡は発音する、手がかりが切れたら Search、時間で Return |
| (23) | 聴覚の鏡: 他者の波は聞こえ、自分の波は聞こえない、閾値未満は書かれない、無視する音源、敵の声 |
| (24) | 残光パラメータの鏡（`glowKeepPerTick`、`glowIntensity`、`glowAlbedoMix`、`glowDecayEveryTicks` のクランプ） |

(21) 〜 (23) の個別の `check` は文言だけ確認した。(1)〜(19) も、代表的な `check` の文言から書いた箇所がある（コードの細部は未確認）。実行は `MYE_SELFTEST_ONLY=acoustic` を付けて `Editor.exe --selftest`。音声側のテストは [AcousticAudio](../Audio/Spatial/AcousticAudio.md) §9 にある。

## 8. 仕様と実装の差

- ADR-017 は、スナップショット版 11 や `MYE_API_VERSION` v15 に言及している。現行は `kSimSnapshotVersion` が 82（`SimSnapshot.h`）。ADR は書かれた時点の記録で、意図の食い違いではない。数値の正本はコード。
- `AcousticField.h` の `FrontWave` の説明は、見通しビットを「直線距離の 1.14 倍以内」と書く。`AcousticField.cpp` の実装は `d² <= 169 r²`（13/11、約 1.18 倍以内）。`.cpp` のコメントによると 12.45/11 = 約 1.13 が自由空間の最悪で、13 はそれに +4% の余裕を足した値。ヘッダの 1.14 は最悪値の概数で、判定の閾値そのものではない。実装（13/11）を正とした。

## 9. 関連

- [AcousticField](AcousticField.md)
- [AgentAI](AgentAI.md)
- [Audio/Spatial/AcousticAudio.md](../Audio/Spatial/AcousticAudio.md)
- [Audio/README.md](../Audio/README.md)
- [ADR-017](../../../../adr/ADR-017-acoustic-audio.md)
- [Replay/README.md](../Replay/README.md)（`WorldHasher`、`SimSnapshot`）
- [Loop/README.md](../Loop/README.md)（`TickRunner`）
