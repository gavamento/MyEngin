# Animation（アニメーション）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Animation/`](../../../../../src/Engine/Engine/Animation/)（20 ファイル、約 8,700 行）。ポーズの純関数は [`src/Engine/Renderer/Mesh/Skeleton.cpp`](../../../../../src/Engine/Renderer/Mesh/Skeleton.cpp) |
| 層 | Engine（`Engine/Engine/`）。ソルバとサンプラは Renderer/Mesh |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §10.13（2D / スプライトアニメ）、§10.14（アクション戦闘: ヒットストップ、遷移の中断、縦のルートモーション、イベント時刻）、§12.2（M18 / M39 / M48 / M85 / M89 / M94 / M95 の行） |
| 関連する ADR | [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md)（ポーズプログラム、決定 1〜17） |
| 確認したコミット | `2863e97` |

## 1. 役割

固定 60 Hz の Tick で、プロパティアニメ、スプライトアニメ、骨（スケルタル）アニメの時計を進め、ポーズを決める。

- **プロパティクリップ**（`.anim.json`）: 任意のコンポーネント欄を時間でキー補間して書く。
- **アニメーターコントローラ**（`.controller.json`）: ステートマシン。型付きパラメータ、遷移条件、クロスフェード、ブレンドツリー、イベント、ルートモーションを持つ。
- **ポーズプログラム**: 骨アニメを「層の列（クリップ、時刻、重み）」として `SkinnedMeshComponent` に書き、純関数で局所行列にする。描画、ラグドール、部位追従が同じ関数を通る。
- **IK**: 2 ボーン IK、足の接地、足首の向き。
- **部位（Parts）**: 骨に付く子エンティティの検索、追従、ヒット判定用の範囲クエリ。

受け持たないこと。

- ボーンパレットの GPU 転送、スキニングシェーダー → Renderer
- 物理ラグドールの駆動 → [Physics](../Physics/Rigid/README.md)
- アニメイベントの音・エフェクトの再生側 → [Audio](../Audio/README.md)、[AI](../AI/README.md)（`Noise` / `Disturb` の受け口）

設計の軸は決定性である。時間は整数 Tick（骨のポーズだけ 1/256 Tick）、重みは整数比（Q16）、位相は 32 ビット整数、ルートモーションのヨーは半角の `(cos, sin)` で持ち、`acos` / `atan2` を sim へ持ち込まない。

## 2. 構成ファイル

| ファイル | 行数 | 内容 | 解説ページ |
|---|---:|---|---|
| [`Animation.h`](../../../../../src/Engine/Engine/Animation/Animation.h) / [`Animation.cpp`](../../../../../src/Engine/Engine/Animation/Animation.cpp) | 106 / 428 | プロパティクリップ（`AnimTrack`、`AnimationClipAsset`、`AnimationLibrary`）、サンプラ、`AnimationSystem` | [AnimationClip.md](AnimationClip.md) |
| [`SpriteAnim.h`](../../../../../src/Engine/Engine/Animation/SpriteAnim.h) / [`SpriteAnim.cpp`](../../../../../src/Engine/Engine/Animation/SpriteAnim.cpp) | 84 / 210 | 2D スプライトアニメのクリップ資産とフレーム解決 | [AnimationClip.md](AnimationClip.md) |
| [`AnimatorController.h`](../../../../../src/Engine/Engine/Animation/AnimatorController.h) / [`AnimatorController.cpp`](../../../../../src/Engine/Engine/Animation/AnimatorController.cpp) | 343 / 2170 | コントローラ資産、`ControllerLibrary`、`AnimatorControllerSystem`、ブレンドツリー、イベント、ルートモーション | [AnimatorController.md](AnimatorController.md)、[BlendTree.md](BlendTree.md)、[ClipEvents.md](ClipEvents.md)、[RootMotion.md](RootMotion.md) |
| [`SkinningSystem.h`](../../../../../src/Engine/Engine/Animation/SkinningSystem.h) / [`SkinningSystem.cpp`](../../../../../src/Engine/Engine/Animation/SkinningSystem.cpp) | 68 / 338 | 旧経路の時計、ポーズの評価 `SampleSkinnedLocals`、`ApplyPoseIk`、同じポーズか | [SkinningAndPose.md](SkinningAndPose.md) |
| [`TwoBoneIkSystem.h`](../../../../../src/Engine/Engine/Animation/TwoBoneIkSystem.h) / [`TwoBoneIkSystem.cpp`](../../../../../src/Engine/Engine/Animation/TwoBoneIkSystem.cpp) | 46 / 168 | 2 ボーン IK の解決段 | [TwoBoneIk.md](TwoBoneIk.md) |
| [`FootIkSystem.h`](../../../../../src/Engine/Engine/Animation/FootIkSystem.h) / [`FootIkSystem.cpp`](../../../../../src/Engine/Engine/Animation/FootIkSystem.cpp) | 37 / 254 | 足の接地（レイ、骨盤、足首の向き） | [TwoBoneIk.md](TwoBoneIk.md) |
| [`Parts.h`](../../../../../src/Engine/Engine/Animation/Parts.h) / [`Parts.cpp`](../../../../../src/Engine/Engine/Animation/Parts.cpp) | 92 / 390 | 部位の検索、範囲のレイ・重なり・掃引、構造ロック | [Parts.md](Parts.md) |
| [`PartFollowSystem.h`](../../../../../src/Engine/Engine/Animation/PartFollowSystem.h) / [`PartFollowSystem.cpp`](../../../../../src/Engine/Engine/Animation/PartFollowSystem.cpp) | 54 / 242 | 部位の骨追従、`DecomposeRowMajorTRS` | [Parts.md](Parts.md) |
| [`SkeletonSelfTest.h`](../../../../../src/Engine/Engine/Animation/SkeletonSelfTest.h) / [`SkeletonSelfTest.cpp`](../../../../../src/Engine/Engine/Animation/SkeletonSelfTest.cpp) | 11 / 1233 | スケルトン、ポーズプログラム、IK のテスト | 本書 §9 |
| [`AnimatorControllerSelfTest.h`](../../../../../src/Engine/Engine/Animation/AnimatorControllerSelfTest.h) / [`AnimatorControllerSelfTest.cpp`](../../../../../src/Engine/Engine/Animation/AnimatorControllerSelfTest.cpp) | 9 / 2436 | コントローラのテスト | 本書 §9 |

ファイル外の主な関連: `Components.h`（`AnimatorComponent`、`SkinnedMeshComponent`、`AnimatorControllerComponent`、`TwoBoneIKComponent`、`PartComponent`）、`Renderer/Mesh/Skeleton.h`（`SkinnedModel`、サンプラ、ソルバ）、`Loop/TickRunner.cpp`（呼び出し）。

## 3. 全体図

### 3.1 Tick 内の呼び出し順

`TickRunner.cpp` のフェーズ 3.5。順序は固定で、変えると 1 Tick ずれる。

| 順 | 呼び出し | 書くもの |
|---|---|---|
| 1 | `animationSystem.Update` | プロパティクリップ（`AnimatorComponent`）による任意欄 |
| 2 | `controllerSystem.Update` | コントローラの状態、プロパティと骨のポーズ入力（`poseLayers`、`poseClaim`）、スプライト、ルートモーション |
| 3 | `FiredEvents` の配信 | コントローラが貯めた `AnimEventFired` を音・ノイズ・擾乱・スクリプトへ |
| 4 | `skinningSystem.Update` | 旧経路の時計（claim があれば進めない） |
| 5 | `twoBoneIkSystem.Update`（末尾で `FootIkSystem`） | `poseIk`、`poseIkPelvis*` |
| 6 | `partFollowSystem.Update` | 骨に付く部位の `LocalTransform` |
| 7 | `effectSystem.Update` | （アニメ外。物理の前） |
| 8 | 物理（フェーズ 3.6） | |

```mermaid
flowchart TD
    CL["clip assets<br>(.anim.json / .controller.json / glb)"] --> AS["AnimationSystem"]
    CL --> CS["AnimatorControllerSystem"]
    AS -->|"任意の欄"| W["World components"]
    CS -->|"poseLayers / poseClaim"| SM["SkinnedMeshComponent"]
    CS -->|"sprite / root motion"| W
    CS -->|"FiredEvents"| EV["event dispatch<br>(Audio / AI / Script)"]
    SM --> SK["SkinningSystem"]
    SK --> IK["TwoBoneIkSystem<br>+ FootIkSystem"]
    IK --> PF["PartFollowSystem"]
    SM --> SL["SampleSkinnedLocals"]
    SL --> RD["render"]
    SL --> RG["ragdoll"]
    PF --> TS["TransformSystem / physics"]
```

### 3.2 ポーズプログラムのデータの流れ

```mermaid
flowchart LR
    ST["state / transition<br>(controller)"] --> BT["blend tree weights<br>(ComputeBlendWeights)"]
    BT --> Q["QuantizeWeights<br>(Q16)"]
    Q --> PL["poseLayers<br>(clip, timeQ, weightQ)"]
    PL --> LY["ComputeJointLocalsLayered"]
    LY --> IK2["ApplyPoseIk<br>(SolveTwoBoneIk)"]
    IK2 --> BP["bone palette / part follow"]
```

## 4. 主要な型（概観）

詳細は各ページ。

| 型 | 場所 | 要点 |
|---|---|---|
| `AnimationClipAsset` / `AnimTrack` / `AnimKey` | `Animation.h` | 欄のパスと値種別（Float / Vec3 / Quat など）、キー（Tick、値）、補間（Linear / Step / Quat slerp） |
| `ControllerAsset` | `AnimatorController.h` | ステート、パラメータ（最大 16、Int / Float / Bool / Trigger）、遷移、Any State |
| `AnimatorControllerComponent` | `Components.h` | 現在のステート、遷移中の相手、時計、パラメータの値、イベントの位置など。sim 状態（hash 対象） |
| `SkinnedMeshComponent` | `Components.h` | 旧経路（`clip`、`timeTicks`、フェード）とポーズプログラム（最大 8 層）、IK の入力。NoHash |
| `TwoBoneIKComponent` | `Components.h` | 鎖 4 本、骨盤、接地の探索。hash 対象 |
| `PartComponent` / `PartBoundsComponent` | `Components.h` | 部位のタグ、ジョイント名、供給元、判定範囲 |

## 5. 主要な定数

| 名前 | 値 | 意味 |
|---|---|---|
| `kPoseTimeQPerTick` | 256 | ポーズ時刻の分解能（1/256 Tick） |
| `kPoseWeightOne` | 65536 | 重みの Q16 の 1.0。層の重みの和 |
| `kMaxPoseLayers` | 8 | ポーズプログラムの層数 |
| `kMaxPoseIkChains` / `kMaxTwoBoneIkChains` | 4 | IK の鎖数 |
| `kMaxSkeletalLayers` | 8 | `ComputeJointLocalsLayered` の入力の層数 |
| `kMaxSpriteAnimFrames` / `kMaxSpriteAnimFrameTicks` | 4096 / 100000 | スプライトアニメの上限 |
| `kIkEpsilon`（Skeleton.cpp 内） | `1e-6` | IK で「向きが決まらない」長さの閾値 |
| `kIkGrain` / `kPoseGrain` / `kFollowGrain` | 64 / 2 / 64 | 並列の粒度（要素数） |

## 6. 処理の流れ（まとめ）

1. 毎 Tick、`controllerSystem` が全 `AnimatorControllerComponent` を走査し、遷移条件を宣言順に評価、クリップのトラックを書き、骨アニメなら `poseLayers` を書く（[AnimatorController.md](AnimatorController.md) §4）。
2. 骨クリップは名前で引かれ、`SkeletalClipTicks` で整数 Tick 化され、ブレンドツリーなら位相（`uint32`）から時刻へ変換される（[BlendTree.md](BlendTree.md)）。
3. クリップのイベントが通過した区間で判定され、`FiredEvents` に積まれて Tick の後段で配信される（[ClipEvents.md](ClipEvents.md)）。
4. ルートモーションは同じ層から測られ、キャラクターコントローラ、リジッドボディ、`LocalTransform` のいずれかへ適用される（[RootMotion.md](RootMotion.md)）。
5. `skinningSystem` が claim の無い旧経路の時計を進める（[SkinningAndPose.md](SkinningAndPose.md)）。
6. IK 段が目標をメッシュの空間へ直して `poseIk` を書く（[TwoBoneIk.md](TwoBoneIk.md)）。
7. 部位追従が同じ `SampleSkinnedLocals` で局所行列を取り、ジョイントのグローバル行列を部位の `LocalTransform` へ分解する（[Parts.md](Parts.md)）。
8. 描画は同じ関数でパレットを作る（Renderer）。描画補間は時刻だけを補間し、決定的撮影、編集中、記録 / 再生中は補間しない（ADR-027 決定 8）。

## 7. アルゴリズムの要点

| アルゴリズム | 要旨 | 詳細 |
|---|---|---|
| キーフレームの線形補間と四元数 slerp | `f = (t - a) / (b - a)`、キーが 1 つなら定数、範囲外は端 | [AnimationClip.md](AnimationClip.md) §5 |
| 層の畳み込み | `ratio_i = w_i / (w_0 + ... + w_i)` で先頭から順に lerp / slerp | [SkinningAndPose.md](SkinningAndPose.md) §5.3 |
| 重みの整数化 | Q16、和が 65536 になるよう端数を配分 | [BlendTree.md](BlendTree.md) |
| 1D / 2D ブレンドツリー | 1D は隣接 2 本、2D は Freeform Cartesian（gradient band）の上位 4 本 | [BlendTree.md](BlendTree.md) |
| 位相の進行 | `Δ = speed * 2^48 / Σ(wQ * L)`（`uint32` の位相、2^32 で 1 周） | [BlendTree.md](BlendTree.md) |
| ルートモーション | クリップ位置の差分を、ループの折り返しは 1 周ぶんを足して測る。ヨーは半角 `(cos, sin)` | [RootMotion.md](RootMotion.md) |
| 2 ボーン IK | 余弦定理を長さのまま解き、`ShortestArc` の半角公式で骨を回す | [TwoBoneIk.md](TwoBoneIk.md) |
| 足の接地 | 真下のレイ、骨盤を最も低い地面まで下げる、足首は 2 本のレイで傾ける | [TwoBoneIk.md](TwoBoneIk.md) §7 |
| TRS 分解（Shepperd） | `XMMatrixDecompose` を避け、四則と `sqrt` の固定手順 | [Parts.md](Parts.md) §5.2 |

## 8. 前提と落とし穴

- **固定 Tick 基準。** 時間は整数 Tick。描画 FPS で結果が変わらない。骨のポーズの `timeQ` は 1/256 Tick 単位の整数。
- **ビット同一の保証。** 旧経路のクリップ（`poseLayerCount = 0`）、1 層のポーズ、2 層のポーズは、旧関数と演算列を揃えてあり、リプレイとゴールデンが変わらない（ADR-027 決定 3）。
- **claim の順序。** コントローラは `SkinningSystem` より前に走ること。後に走ると旧経路の時計が 1 Tick 進む。
- **ハッシュ対象と対象外。** `AnimatorControllerComponent`、`LocalTransform`、`TwoBoneIKComponent` は hash 対象。`SkinnedMeshComponent` は NoHash（導出値）。
- **並列処理。** `TwoBoneIkSystem` と `PartFollowSystem` は、アーキタイプの走査と警告ログを直列段に置き、ポーズの評価と書き込みだけを `ParallelRanges` に出す。書き込み先はエンティティごとに別。
- **ラグドール作動中。** IK も部位追従も動かさない（骨は物理が決める）。
- **モデル未登録。** 骨クリップのステートの長さがモデルの読み込みに依存する。読めない構成ではステートの時刻が進まない（ADR-027 決定 5）。
- **ジョイント名は線形探索。** `FindJointByName` は Tick ごとに呼ばれる箇所がある（IK の鎖、部位追従）。ジョイント数が多いモデルでは増える。計測はしていない。
- **`AnimatorPlay` の挙動と、ヘッダのコメントの食い違い。** [AnimatorController.md](AnimatorController.md) の落とし穴を参照。

### 仕様 / ADR と実装の差、コードの不整合

| 項目 | 内容 |
|---|---|
| `AnimatorPlay` のコメント | `AnimatorController.h` のコメントは「遷移中に `durationTicks > 0` なら遷移先だけを差し替えて混ぜ直す」と読めるが、実装は近い側に確定してから新しい遷移を始める（`SettleTransitionToNearest`）。engine_spec §10.14 C は実装と一致する |
| `ControllerAsset::defaultState` | 保存・読み込みされるが、`AnimatorControllerSystem::Update` は使わない（エディタ表示のみが読む） |
| `ControllerLibrary::Enumerate` | 順序が整列されていない（`unordered_map` 順）。`AnimationLibrary` / `SpriteAnimLibrary` は整列される |
| `PartFollowSystem.h` のコメント | 「skinningSystem.Update の直後」とあるが、実際は `twoBoneIkSystem.Update` を挟んで呼ばれる |
| engine_spec の節番号 | `Animation.h` のコメントは「spec 11.3」と書くが、§11.3 は Replay の一貫性テスト。アニメは §10.13 / §10.14 / §12.2 |

## 9. テスト

2 つの SelfTest はどちらも既存の `*SelfTest` パターン（エディタの `--selftest` が実行する）に従う。

### 9.1 `SkeletonSelfTest.cpp`（`RunSkeletonSelfTest`）

| ブロック | 固定する性質 |
|---|---|
| (1) | ジョイント名の保持と `FindJointByName` |
| (2) | `ComputeJointGlobal` の再評価がビット同一（隠れ状態の検出） |
| (3) | パレットの合成が一致する |
| (4) | 構成間チェックサム（Debug / Release で同じ値） |
| (5)〜(7) | 部位ワールド = `jointGlobal * entityWorld` の規約、既知ポーズ（skinned_beam）、人型の部位の式 |
| (8) | クロスフェード（M18） |
| (9) | `SkinningSystem` の再生規則（ループ、一度きり、切り替え、フェード） |
| (10) | ポーズプログラムの多層サンプラ（M89a）、描画補間（M89f） |
| (M89b) | 生成素材 `anim_test.glb` |
| (M89p) | glTF STEP / CUBICSPLINE の線形キー列への展開 |
| (M89l) / (M89m) / (M89q) | IK、足の接地、足首の向き（内訳は [TwoBoneIk.md](TwoBoneIk.md) §9） |

### 9.2 `AnimatorControllerSelfTest.cpp`（`RunAnimatorControllerSelfTest`）

| ブロック | 固定する性質 |
|---|---|
| (1) | 決定性。同じ入力から Tick ごとのハッシュ列が同じ |
| (2) | Idle ↔ Walk の遷移 |
| (3) | クリップがポーズを書く |
| (M39a) | クリップの GUID の往復 |
| (M85f) | `AnimatorPlay` |
| (M89b) | 骨クリップのステート |
| (M89c) | 型付きパラメータ（Int / Float / Bool / Trigger） |
| (M89d) / (M89e) | 1D / 2D ブレンドツリー |
| (M89h) / (M89i) | アニメイベント、エンジンが直接処理するイベント |
| (M89j) | ルートモーション |
| (M94) | スプライトアニメ |
| (M95) | ヒットストップ、遷移の中断、縦のルートモーション、秒 / フレームでのイベント時刻 |

各ブロックの個々の期待値は、見出しとチェック文言を読んだ範囲での要約であり、全件は読んでいない（未確認）。

実行方法は `MYE_SELFTEST_ONLY=<名,...>`（名前は `Editor.exe --selftest-list`）。実際のスイート名は未確認。

## 10. ページ一覧と関連

| ページ | 内容 | 行数 |
|---|---|---:|
| [AnimationClip.md](AnimationClip.md) | プロパティクリップ、サンプラ、`AnimationSystem`、スプライトアニメ | 210 |
| [AnimatorController.md](AnimatorController.md) | コントローラの資産、ステートマシン、遷移、`Update` の流れ | 350 |
| [BlendTree.md](BlendTree.md) | 1D / 2D ブレンド、重みの量子化、位相 | 208 |
| [ClipEvents.md](ClipEvents.md) | クリップイベントの判定と配信 | 169 |
| [RootMotion.md](RootMotion.md) | ルートモーションの測定と適用 | 160 |
| [SkinningAndPose.md](SkinningAndPose.md) | `SkinningSystem`、ポーズプログラム、層の畳み込み | 200 |
| [TwoBoneIk.md](TwoBoneIk.md) | 2 ボーン IK、足の接地 | 194 |
| [Parts.md](Parts.md) | 部位 API、骨追従、範囲クエリ | 153 |

関連: [ADR-027](../../../../adr/ADR-027-skeletal-pose-program.md)、[Core/Ecs](../../Core/Ecs/README.md)、[Physics](../Physics/Rigid/README.md)、[Audio](../Audio/README.md)、[Loop](../Loop/README.md)（`TickRunner` の呼び出し）。
