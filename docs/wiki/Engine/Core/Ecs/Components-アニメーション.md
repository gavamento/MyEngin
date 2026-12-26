# 組み込みコンポーネント — アニメーション

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h)、[`Components.cpp`](../../../../../src/Engine/Core/Ecs/Components.cpp) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4（Object Model）、§11.2 |
| 確認したコミット | `2863e97` |

## 1. 役割

アニメーター、スキニング、部位（ソケット）、2 ボーン IK。索引と登録順の説明は [Components.md](Components.md) にある。

## 2. 表の読み方

- 「登録」列は `RegisterBuiltinComponents` での `FieldType` と、付いている `FieldFlags`（接頭辞 kField を省いて書く）。`MYE_FIELD_RANGE` の範囲は「範囲 下限〜上限」と書く。
- 「未登録」はリフレクションに載らない欄。保存されず、ワールドハッシュにも Inspector にも出ない（明示パディングや実行時の値）。
- 「要素ごとに補助関数・マクロで登録」は、配列の各要素に `point0`、`param0` のような名前を付けて別々の `FieldDesc` にしている欄。
- 「意味」列は、Inspector の日本語表示名（`MYE_JP`）と、ヘッダのコメントを写したもの。長いコメントは途中で切っている（末尾が「…」）。
- 引用（`>`）は、型の直前に書かれたヘッダのコメント。
- 「参照するファイル」は、型名を Grep して見つかったファイル（拡張子を除く）。SelfTest、デモ（`Demo/`）、シリアライザ、`Prefab`、`WorldHasher`、`EngineApiTable` のような全型を扱う汎用の処理は除いた。読み書きの区別はしていない。

## 3. 一覧

| 型 | 登録名 | TypeId | 欄の数 |
|---|---|---|---|
| [`AnimatorComponent`](#animatorcomponent) | `Animator` | 13 | 5 |
| [`SkinnedMeshComponent`](#skinnedmeshcomponent) | `SkinnedMesh` | 14 | 21 |
| [`AnimatorControllerComponent`](#animatorcontrollercomponent) | `AnimatorController` | 17 | 15 |
| [`PartComponent`](#partcomponent) | `Part` | 30 | 3 |
| [`PartBoundsComponent`](#partboundscomponent) | `PartBounds` | 31 | 3 |
| [`TwoBoneIKComponent`](#twoboneikcomponent) | `TwoBoneIK` | 80 | 6 |

## 4. 各コンポーネント

### `AnimatorComponent`

- 登録名 `Animator`、TypeId 13、フラグ なし
- 参照するファイル（Grep）: `Animation`、`EffectSystem`。Editor の 3 ファイル
- 登録箇所のコメント: M14: アニメータ。無ければ何もしない

> AnimationClip (.anim.json) を再生する。**無ければ何もしない**。 時間は **tick カウント (int)** で持つ (float 秒累積は決定論違反リスク)。 トラックの補間係数は整数キー位置の比なのでプラットフォーム非依存。serialize+hash 対象

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `clip` | `AssetID` | `{}` | `AssetRef` | クリップ。AnimationClip アセット (AnimationLibrary のキー = パスハッシュ) |
| `timeTicks` | `int32_t` | `0` | `Int32` ReadOnly | 再生位置 (tick)。現在の再生位置 (clip 内 tick) |
| `speed` | `int32_t` | `1` | `Int32` | 速度。1 update あたりに進める tick 数 (負で逆再生) |
| `loop` | `bool` | `true` | `Bool` | ループ。false=一度きり(末尾停止) true=ループ |
| `playing` | `bool` | `true` | `Bool` | 再生中。false=停止 |

### `SkinnedMeshComponent`

- 登録名 `SkinnedMesh`、TypeId 14、フラグ kComponentNoHash
- 参照するファイル（Grep）: `AnimatorController`、`FbxLoader`、`FootIkSystem`、`FractureBuilder`、`ModelLoader`、`PartFollowSystem`、`Parts`、`RagdollBuilder`、`RenderSystem`、`SkinPaletteCache` ほか 3 件。Editor の 5 ファイル
- 登録箇所のコメント: M18: スケルタルスキニング。ポーズは描画専用なので **kComponentNoHash**。 M18 追補: loop / fadeTicks (設定) と、クロスフェードの再生状態 5 本 (末尾)。 再生状態は SkinningSystem が毎 tick 書く値なので **シーンに保存しない** (kFieldNoSerialize)。 保存すると「編集中に clip を変えて保存」したシーンが、再生開始の 1 tick 目に古い clip から フェードしてしまう。生バイトは snapshot に載る

> スキン付き glTF メッシュ。ポーズ (ボーン行列) は描画専用のため **hash しない** (kComponentNoHash)。時刻は tick で保持し、 RenderSystem がフレーム毎に SkinnedModel からサンプルしてボーンパレットを構築する。  clip を書き換えると SkinningSystem が切り替えとして検出し、新しいクリップを頭から再生し直す。 fadeTicks > 0 なら直前のクリップの姿勢から fadeTicks tick かけて溶かす (スクリプトは clip を 書くだけでよい)。一度きりのクリップ (警戒・ひるみ等) は loop = 0 で最後のコマに止める。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `model` | `AssetID` | `{}` | `AssetRef` | モデル。SkinnedModelLibrary のキー (glTF skin 由来) |
| `clip` | `int32_t` | `0` | `Int32` | クリップ。再生クリップ index |
| `timeTicks` | `int32_t` | `0` | `Int32` ReadOnly | 再生位置 (tick)。再生位置 (tick、60Hz 前提でサンプル秒 = timeTicks/60) |
| `playing` | `bool` | `true` | `Bool` | 再生中。false=停止 |
| `loop` | `bool` | `true` | `Bool` | ループ。false=一度きり (末尾のコマで止める) true=ループ (M18 の挙動) |
| `fadeTicks` | `int32_t` | `0` | `Int32` | クロスフェード (tick)。clip 切り替え時のクロスフェード長 (tick)。0=即時 |
| `observedClip` | `int32_t` | `kClipUnobserved` | `Int32` ReadOnly、NoSerialize | 観測したクリップ。以下は SkinningSystem の再生状態 (シーンに保存しない)  前 tick までに観測した clip。clip と違えば切り替え。kClipUnobserved = まだ見ていない (ロード / 生成直後の 1 回目を切り替えと誤認して、保存済みの timeTicks を潰さないため) |
| `fromClip` | `int32_t` | `-1` | `Int32` ReadOnly、NoSerialize | フェード元クリップ。フェード元のクリップ |
| `fromTimeTicks` | `int32_t` | `0` | `Int32` ReadOnly、NoSerialize | フェード元の再生位置 (tick)。フェード元の再生位置。★フェード中は進めない (凍らせて溶かす) |
| `fadeElapsed` | `int32_t` | `0` | `Int32` ReadOnly、NoSerialize | フェード経過 (tick)。経過 tick。重み = fadeElapsed / fadeTotal (整数の比) |
| `fadeTotal` | `int32_t` | `0` | `Int32` ReadOnly、NoSerialize | フェード長 (tick)。開始時に確定したフェード長。0 = フェードしていない |
| `poseLayerCount` | `int32_t` | `0` | 未登録 | 0 = 旧経路。1..kMaxPoseLayers = poseLayers の先頭から有効 |
| `poseClaim` | `int32_t` | `0` | 未登録 | その tick にコントローラがプログラムを書いた印。SkinningSystem が見て 0 に戻す (立っていれば旧経路の時計を進めない。立っていなければ poseLayerCount を 0 に戻す) |
| `poseLayers` | `PoseLayer[kMaxPoseLayers]` | `{}` | 未登録 |  |
| `poseRootJoint` | `int32_t` | `-1` | 未登録 | ルートモーション (M89j)  poseRootJoint のジョイントの移動のうち水平分 (層ごとの「今の時刻 − クリップの先頭」を重みで混ぜたもの) を ポーズから抜く (水平の移動はエンティティ側が速度で受け取る)。-1 = 抜かない |
| `poseRootUp` | `float[3]` | `{ 0.0f, 1.0f, 0.0f }` | 未登録 | ワールドの上 (0, 1, 0) を poseRootJoint の親空間 (= このメッシュのエンティティ空間) へ戻した単位ベクトル。 LocalTransform の連鎖の回転だけから求める (スケールは見ない) |
| `poseRootYaw` | `int32_t` | `0` | 未登録 | ルートモーションのヨー (M89k)  1: poseRootJoint の回転のうち poseRootUp まわりのひねり (クリップの先頭からの変化、層ごとに重みで混ぜる) も ポーズから抜く (向きはエンティティ側が回して受け取る)。0 = 抜かない (NavMeshAgent が向きを握っている等) |
| `poseIkCount` | `int32_t` | `0` | 未登録 | poseIk の先頭から有効な本数。1 本以上なら局所行列の経路 (UsesLocalsPath) を通る |
| `poseIk` | `PoseIkChain[kMaxPoseIkChains]` | `{}` | 未登録 |  |
| `poseIkPelvisJoint` | `int32_t` | `-1` | 未登録 | 足の接地 (M89m): 鎖を解く前に、このジョイントのグローバル位置を poseIkPelvisOffset (このエンティティの空間) だけずらす。 -1 = ずらさない。FootIkSystem が毎 tick 書く |
| `poseIkPelvisOffset` | `float[3]` | `{}` | 未登録 |  |

### `AnimatorControllerComponent`

- 登録名 `AnimatorController`、TypeId 17、フラグ なし
- 参照するファイル（Grep）: `AnimatorController`、`BehaviorTreeSystem`、`SimSnapshot`。Editor の 3 ファイル
- 登録箇所のコメント: M22: Animator Controller。LocalTransform を駆動するので **hash 対象** (kComponentNoHash 無し)。 params[16] は配列なので各要素を Int32 で登録する (hash + serialize + Inspector)

> ステートマシンでアニメーションクリップを切替・ブレンドする。**無ければ何もしない** (opt-in)。 LocalTransform (ハッシュ対象) を駆動するので状態は決定論・**hash 対象** (kComponentNoHash を付けない)。 時刻は tick、ブレンド係数は transitionTick/duration の整数比 → プラットフォーム非依存。 params は整数パラメータ (遷移条件が参照)。遷移中は transitionTo>=0。 骨クリップを持つステート (M89b) は部分木の SkinnedMesh へポーズプログラムを書く (AnimatorController.h)。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `controller` | `AssetID` | `{}` | `AssetRef` | コントローラ。.controller.json (ControllerLibrary のキー = パスハッシュ) |
| `currentState` | `int32_t` | `0` | `Int32` ReadOnly | 現在のステート。現在の state index |
| `stateTimeTicks` | `int32_t` | `0` | `Int32` ReadOnly | ステート経過 (tick)。現 state の再生位置 (tick) |
| `transitionTo` | `int32_t` | `-1` | `Int32` ReadOnly | 遷移先。遷移中の目標 state (-1 = 遷移なし) |
| `transitionTick` | `int32_t` | `0` | `Int32` ReadOnly | 遷移経過 (tick)。遷移経過 tick |
| `transitionDuration` | `int32_t` | `0` | `Int32` ReadOnly | 遷移時間 (tick)。遷移全長 tick |
| `transitionToTime` | `int32_t` | `0` | `Int32` ReadOnly | 遷移先の再生位置。遷移先 state の再生位置 (tick) |
| `params` | `int32_t[kMaxParams]` | `{}` | 要素ごとに補助関数・マクロで登録 | パラメータ (遷移条件が index で参照)。型はコントローラのアセットが宣言する (M89c: int / float / bool / trigger)。 float はビット列のまま入れる — 保存・ハッシュ・スナップショットが整数のまま扱えて、型を知らない経路でも値が変わらない |
| `statePhase` | `uint32_t` | `0` | `UInt32` ReadOnly | ステートの位相。M89d 追加 (末尾 append): ブレンドツリーのステートの再生位置  1 周 = 2^32 の位相。子のクリップは長さが違っても同じ位相で進む (歩きと走りの足がそろう)。 ブレンドツリーでないステートでは使わない (0 のまま) 現 state の位相 |
| `transitionToPhase` | `uint32_t` | `0` | `UInt32` ReadOnly | 遷移先の位相。遷移先 state の位相 |
| `stateEntered` | `int32_t` | `1` | `Int32` ReadOnly | ステートに入った直後。M89h 追加 (末尾 append): アニメイベントの「ステートに入った tick」  1 = 現 state の時刻をまだ 1 度も進めていない。次の進みは位置 0 のイベントも含めて発火する ([0, new])。 最初の tick と AnimatorPlay の即切り替えで 1、進めたら 0。遷移先の入り… |
| `rootMotionVelocity` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` ReadOnly | ルートモーションの速度。M89j 追加 (末尾 append): ルートモーション (水平移動)  骨クリップのルートジョイントの動きを、主 SkinnedMesh のモデルで tick ごとに測った速度 (ワールド)。 y はステートの rootMotionY の層があるときだけ (M95)、無ければ 0。 applyRootMotio… |
| `applyRootMotion` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | true: 上の速度でこのエンティティを動かし、駆動する SkinnedMesh のポーズからルートの水平移動を抜く。 動かす先は NavMeshAgent (updatePosition が true の間は Nav が動かすので何もしない) → 非 kinematic の Rigidbody の水平速度 → CharacterCont… |
| `rootMotionDeltaRotation` | `DirectX::XMFLOAT4` | `{ 0.0f, 0.0f, 0.0f, 1.0f }` | `Quat` ReadOnly | ルートモーションの回転。M89k 追加 (末尾 append): ルートモーションのヨー  この tick のルートジョイントの、上まわりの回転 (ワールド、Y 軸まわりだけの四元数 (0, sin, 0, cos))。 rootMotionVelocity と同じく毎 tick 書く。applyRootMotion なら LocalTr… |
| `pauseTicks` | `int32_t` | `0` | `Int32` ReadOnly | 停止の残り (tick)。M95: ヒットストップ  > 0 の間、Animator は時刻・遷移・イベントを進めず 1 tick ごとに 1 減る (ルートモーションは 0)。hash 対象 |

### `PartComponent`

- 登録名 `Part`、TypeId 30、フラグ なし
- 参照するファイル（Grep）: `EngineAPI`、`FractureBuilder`、`FractureSystem`、`PartAttachDemo`、`PartFollowSystem`、`Parts`、`Ragdoll`、`RagdollBuilder`。Editor の 5 ファイル
- 登録箇所のコメント: M48f: 部位 (ソケット)。**hash 対象** — M48g の PartFollowSystem が LocalTransform を 駆動する = sim 状態の入力になるため

> 「コードから引けるアタッチポイント」。UE のソケット相当で、`SetEffect(leg)` のように **アセット側で決めた場所へランタイムが物を付ける**のが本来の用途。 部位は特別な構文ではなく **Part コンポーネントを持つ普通の子エンティティ** — 変換は LocalTransform、階層は HierarchyComponent がそのまま担う。  - **kComponentHidden にしない**: Inspector で編集する対象そのものだから - `source` を EntityRef にしているのは、インスタンス化・複製で `RemapEntityRefsInComponents` が自動で追従してくれるため (fileId で保存される)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `tag` | `uint64_t` | `0` | `UInt64` | タグ。部位タグ = `mye::HashStr(タグ名)`。0 = 未分類。 **sim が見るのはハッシュ値だけ**で、名前表はエディタ専用テーブル (PartTagNames)。 ★タグ名を変えると ID が変わる = 既存シーンの参照が切れる (レイヤー番号と違う性質) |
| `joint` | `char[64]` | `{}` | `String64` | ジョイント。追従するジョイント名 (空 = 静的ソケット = 親に対して固定)。 実際に骨へ追従させるのは M48g の PartFollowSystem |
| `source` | `EntityID` | `kNullEntity` | `EntityRef` | 骨の供給元。骨の供給元 (SkinnedMesh を持つエンティティ)。null または無効なら **最も近い SkinnedMesh 祖先**へフォールバックする (`Parts::ResolvePartSource` が唯一の実装。 PartFollowSystem と Inspector のジョイント一覧が同じ答えを見るため) |

### `PartBoundsComponent`

- 登録名 `PartBounds`、TypeId 31、フラグ なし
- 参照するファイル（Grep）: `Parts`、`RagdollBuilder`。Editor の 2 ファイル
- 登録箇所のコメント: M49: 部位の範囲 (箱/球ボリューム)。**hash 対象** — Parts::RaycastParts の結果を スクリプトが読んで挙動を変える = sim 状態の入力になるため (Part と同じ判断)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `shape` | `int32_t` | `partboundsshape::kBox` | `Int32` | 形状。partboundsshape:: の番号 |
| `center` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 中心。ローカルオフセット |
| `halfExtents` | `DirectX::XMFLOAT3` | `{ 0.5f, 0.5f, 0.5f }` | `Float3` | ハーフサイズ。球は x を半径に使う (y/z 無視) |

### `TwoBoneIKComponent`

- 登録名 `TwoBoneIK`、TypeId 80、フラグ なし
- 参照するファイル（Grep）: `FootIkSystem`、`SimSnapshot`、`TwoBoneIkSystem`。Editor の 2 ファイル

> 2 ボーン IK (M89l)。SkinnedMesh と同じエンティティに付ける。鎖ごとに先端ジョイントを名前で指し、 中間 = その親、根 = 中間の親を回して先端を目標へ届かせる。TwoBoneIkSystem が毎 tick 目標をメッシュの空間へ直して SkinnedMesh のポーズ入力 (poseIk) に書き、SampleSkinnedLocals の最後で解く (描画・部位追従が同じ姿勢を使う)。 ラグドールの作動中は解かない。hash 対象 (目標は sim の入力)。スクリプトは SetComponentField で鎖の欄を書く

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `chains` | `Chain[kMaxTwoBoneIkChains]` | `{}` | 要素ごとに補助関数・マクロで登録 |  |
| `pelvisJoint` | `char[64]` | `{}` | `String64` | 骨盤ジョイント。足の接地 (M89m、mode = kGround の鎖だけが使う)  下げる骨盤のジョイント名。空 = 親の無い最初のジョイント |
| `pelvisMaxDrop` | `float` | `0.3f` | `Float` 範囲 0.0〜2.0 | 骨盤を下げる上限。骨盤を下げる上限 (m、ワールド) |
| `groundProbe` | `float` | `0.5f` | `Float` | 地面を探す範囲。足元の面の上下この距離 (m) の範囲で地面を探す |
| `groundLayerMask` | `uint32_t` | `0xFFFFFFFFu` | `UInt32` | 地面のレイヤー。地面として当てるコライダーのレイヤー |
| `footMaxTilt` | `float` | `1.0f` | `Float` | 足首を傾ける上限 (勾配、1 = 45 度、0 = 揃えない)。足首を地面の傾きに揃えて傾ける上限 (M89q)。勾配 (水平 1 に対する高さ。1 = 45 度) で持つのは、 角度だと上限で切るのに tan / acos が要るため (ADR-027 決定 17)。0 以下 = 揃えない (足首はアニメの向きを脚が運ぶまま) |

## 5. 前提と落とし穴

- 時間はすべて Tick（固定 60 Hz）の整数で持つ。ブレンド係数も整数の比で求め、プラットフォームに依存しない。
- `SkinnedMeshComponent` はハッシュ対象外（`kComponentNoHash`）。ポーズは描画専用だからである。一方 `AnimatorControllerComponent` は `LocalTransform` を動かすのでハッシュ対象。
- `SkinnedMeshComponent` の `pose*` 欄は登録しない実行時の受け渡し領域で、コントローラや IK が毎 Tick 書き、`SkinningSystem` が読む。

## 6. 関連

- [Components.md](Components.md) — 索引、登録順、フラグ
- [README.md](README.md) — ECS 全体
- [Engine/Engine/Animation](../../Engine/Animation/README.md)
