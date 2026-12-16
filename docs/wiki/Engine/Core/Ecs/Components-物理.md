# 組み込みコンポーネント — 物理

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h)、[`Components.cpp`](../../../../../src/Engine/Core/Ecs/Components.cpp) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4（Object Model）、§11.2 |
| 確認したコミット | `2863e97` |

## 1. 役割

コライダー、剛体、関節、車両、ロープ、空力・浮力、破壊。索引と登録順の説明は [Components.md](Components.md) にある。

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
| [`ColliderComponent`](#collidercomponent) | `Collider` | 9 | 14 |
| [`RigidbodyComponent`](#rigidbodycomponent) | `Rigidbody` | 15 | 19 |
| [`ConstantForceComponent`](#constantforcecomponent) | `ConstantForce` | 18 | 3 |
| [`SpringJointComponent`](#springjointcomponent) | `SpringJoint` | 19 | 4 |
| [`CharacterControllerComponent`](#charactercontrollercomponent) | `CharacterController` | 20 | 22 |
| [`PhysicsEnvironmentComponent`](#physicsenvironmentcomponent) | `PhysicsEnvironment` | 36 | 9 |
| [`AeroComponent`](#aerocomponent) | `Aero` | 37 | 9 |
| [`BuoyancyComponent`](#buoyancycomponent) | `Buoyancy` | 38 | 3 |
| [`AeroSurfaceComponent`](#aerosurfacecomponent) | `AeroSurface` | 39 | 7 |
| [`JointComponent`](#jointcomponent) | `Joint` | 40 | 16 |
| [`RagdollComponent`](#ragdollcomponent) | `Ragdoll` | 41 | 1 |
| [`WheelComponent`](#wheelcomponent) | `Wheel` | 42 | 15 |
| [`VehicleComponent`](#vehiclecomponent) | `Vehicle` | 43 | 6 |
| [`RopeComponent`](#ropecomponent) | `Rope` | 44 | 9 |
| [`DestructibleComponent`](#destructiblecomponent) | `Destructible` | 64 | 13 |
| [`FracturePieceComponent`](#fracturepiececomponent) | `FracturePiece` | 65 | 6 |

## 4. 各コンポーネント

### `ColliderComponent`

- 登録名 `Collider`、TypeId 9、フラグ なし
- 参照するファイル（Grep）: `AcousticField`、`AudioSourceSystem`、`CollisionSystem`、`DisturbanceStep`、`FractureBenchmark`、`FractureBuilder`、`FractureSystem`、`ModalAudio`、`NavBakeInput`、`Parts` ほか 13 件。Editor の 4 ファイル
- 登録箇所のコメント: M28a: height / friction、M36a: layer / mask / meshAsset を末尾 append (フィールド順変更なし = シーン互換維持。既存シーンは欠損フィールドをデフォルト値でロード。 hash 対象)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `shape` | `int32_t` | `collidershape::kSphere` | `Int32` | 形状。collidershape:: の番号。kMesh と kTerrain は meshAsset を共有する (kMesh = メッシュ資産 / kTerrain = `.terrain.json`)。**自然な使い方は TerrainComponent と 同じエンティティに置いて同じ地形を指すこと** |
| `radius` | `float` | `0.5f` | `Float` | 半径。sphere / capsule |
| `halfExtents` | `DirectX::XMFLOAT3` | `{ 0.5f, 0.5f, 0.5f }` | `Float3` | ハーフサイズ。box |
| `isTrigger` | `bool` | `false` | `Bool` | トリガー。M51 後続で int32→bool 化 + 既定をソリッドへ (旧データの 0/1 数値は FieldFromJson が受理)。 1B 化で WorldHash のバイト列が変わるため golden は再記録済み。後続 3B はパディング (ハッシュ/シリアライズはフィールド単位なので不算入) |
| `height` | `float` | `2.0f` | `Float` | 高さ。M28a 追加 (末尾 append = シーン/リプレイ互換維持)  capsule 全高 (両端の半球を含む)。線分半長 = max(0, height/2 − radius) |
| `friction` | `float` | `0.5f` | `Float` | 摩擦。クーロン摩擦係数 (M28b のソルバで使用。ペアは sqrt(μa·μb)) |
| `layer` | `int32_t` | `0` | `Int32` | レイヤー。M36a 追加: 衝突レイヤー (hash 対象)  所属レイヤー 0..31 (名前は project_settings.json、sim は index のみ) |
| `mask` | `uint32_t` | `0xFFFFFFFFu` | `UInt32` | 衝突マスク。衝突相手レイヤーのビット集合。判定は双方向 (CanCollide) |
| `meshAsset` | `AssetID` | `{}` | `AssetRef` | メッシュアセット。shape=3 なら静的メッシュ資産、shape=4 なら `.terrain.json` (M59i)、shape=6 / 7 なら `.shape2d.json` (M94h)。空 = 従来形状 |
| `physMaterial` | `AssetID` | `{}` | `AssetRef` | 物理マテリアル。M59a2 追加: 物理マテリアル (末尾 append = シーン/リプレイ互換維持)  摩擦/反発の解決順は「overrideBits のビット → 既存フィールド / 材料割当あり → .physmat 値 / 未割当 → 既存フィールド」(PhysicsSystem.h の SelectFriction/Selec… |
| `materialOverrideBits` | `uint32_t` | `0` | `UInt32` | 材料の上書き。kPhysMatOverride* の集合 (立てたビットは材料より既存フィールドが勝つ) |
| `center` | `DirectX::XMFLOAT3` | `{ 0, 0, 0 }` | `Float3` | 中心。オブジェクト原点からのローカル位置 |
| `rotation` | `DirectX::XMFLOAT4` | `{ 0, 0, 0, 1 }` | `Quat` | 回転。基本形状のローカル姿勢 |
| `oneWay` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | M94a 追加: 一方通行 (末尾 append)  true の静的 / kinematic コライダーは、下から・横から来る物を通し、上から乗る物だけを受け止める (接触法線の y が上向き、かつ相手の tick 開始時の最下点が天面付近以上のときだけ接触を作る)。 両者とも oneWay なら通常の接触。isTrigger との併用… |

### `RigidbodyComponent`

- 登録名 `Rigidbody`、TypeId 15、フラグ なし
- 参照するファイル（Grep）: `AcousticField`、`AnimatorController`、`Camera2DFollow`、`DisturbanceStep`、`FractureBenchmark`、`FractureBuilder`、`FractureSystem`、`ModalAudio`、`NavBakeInput`、`NavSystem` ほか 9 件。Editor の 2 ファイル
- 登録箇所のコメント: M20: 剛体。velocity は積分される sim 状態なので **hash 対象** (kComponentNoHash を付けない)。 M28b: angularVelocity / angularDamping / freezeRotation を末尾 append。 angularVelocity は積分される sim 状態なので hash 対象 (velocity と同格)

> 重力・速度で動く動的ボディ。**無ければ物理は関与しない**。 ソリッドな ColliderComponent (isTrigger==0) が衝突面。位置は LocalTransform に書き戻される (ルート = ワールド位置前提)。velocity は sim 状態なので **hash 対象** (決定論的に積分される)。 PhysicsSystem が TransformSystem 直前に積分 + 固定反復ソルバで貫通を解消する。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `velocity` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 速度。m/s (ワールド、ルート) |
| `mass` | `float` | `1.0f` | `Float` | 質量。>0。<=0 は 1 として扱う |
| `linearDamping` | `float` | `0.0f` | `Float` | 移動の減衰。毎 tick の速度減衰率 (0=無、0.02≈2%/tick) |
| `restitution` | `float` | `0.0f` | `Float` | 反発。反発係数 0..1 (接触ペアは min を採用) |
| `gravityScale` | `float` | `1.0f` | `Float` | 重力スケール。重力倍率 (0=無重力) |
| `isKinematic` | `bool` | `false` | `Bool` | キネマティック。true=物理で動かさない (スクリプト制御。他はブロックする) |
| `angularVelocity` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 角速度。M28b 追加 (末尾 append = シーン互換維持)。回転剛体  rad/s (ワールド)。sim 状態 = hash 対象 |
| `angularDamping` | `float` | `0.05f` | `Float` | 回転の減衰。毎 tick の角速度減衰率 (スタック静止安定の柱の 1 つ) |
| `freezeRotation` | `bool` | `false` | `Bool` | 回転を固定。true = 回転積分・角応答をしない (並進のみ)。旧シーンの int の 0/1 数値は isTrigger と同じ FieldFromJson のシムが受理する |
| `useDensity` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | M59a2 追加: 密度→質量導出 (opt-in、末尾 append = シーン互換維持)  true かつ コライダーに材料割当済みなら 質量 = 材料密度 × ワールドスケール済み形状体積 (PhysicsSystem.h の ResolveBodyMass が正本。ソルバと ABI の AddForce/AddImpulse/Ad… |
| `gyroscopic` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | M59f1 追加 (末尾 append)  ジャイロ項 ω×Iω を積むか。**既定 off = 既存シーンとビット同一** (存在ゲートと同じ理屈で、 「入れた = 新しい運動方程式に opt-in した」と読む)。慣性主軸の値が全て等しい形状 (球) では 数学的に効かないので、効くのは箱・カプセル・スケールで歪めた球だけ。 ★陽的に… |
| `centerOfMass` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | 要素ごとに補助関数・マクロで登録 | 質量中心のローカルオフセット (m、エンティティのローカル空間 = ワールドスケール適用前)。 既定 (0,0,0) = 形状原点が質量中心 (従来どおり)。**非ゼロのときだけ**別経路へ分岐する (値ゲートではなく分岐ゲート — `p + 0.0f` は -0.0f を +0.0f に化けさせるため、 「0 を足しても同じ」に依存して… |
| `sleepTicks` | `int32_t` | `0` | `Int32` | M59h 追加: スリープ状態 (末尾 append)  **状態を Rigidbody に置くのが肝** — hash / JSON / SimSnapshot / DLL 移行が フィールド表の既存機構で自動的に被覆される (専用の節を足さずに済む)。 ★入眠時に velocity / angularVelocity を**厳密に 0… |
| `isSleeping` | `bool` | `false` | `Bool` |  |
| `ccd` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | M59j 追加: 連続衝突判定 (CCD、末尾 append)  true にしたボディだけが、1 サブステップの移動量が自分の外接球半径を超えるときに 掃引されて最初に触れる位置で止まる。**既定 off = 既存シーンとビット同一** (存在ゲートではなくフィールドゲートだが、off のあいだは掃引パスが ボディ 1 個ぶんの boo… |
| `compoundColliders` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | M60e 追加: 複合コライダー (末尾 append)  true にすると、**Rigidbody を持たない子孫の Collider を自分の形状として集約**する (既定 false のあいだ、それらは従来どおり独立した静的コライダーとして収集される — 挙動が変わるので既定 off は必須)。集約先は「最も近い Rigidbod… |
| `plane2D` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | M94a 追加: 平面拘束 (末尾 append)  true で XY 平面の 2D 剛体として拘束する。z 位置は tick 開始時の値で固定、z 速度と X/Y 軸回りの 角速度・姿勢は厳密に 0.0f。**異なる z の物同士は当たらない** (3D ソルバのままなので、 z が接触距離より離れた plane2D 剛体は触れない)… |
| `useVerticalInput` | `bool` | `false` | `Bool` ReadOnly | M95: ルートモーションの縦  true の tick は物理が重力積分の代わりに verticalInput を縦速度に使い、使ったら false に戻す |
| `verticalInput` | `float` | `0.0f` | `Float` ReadOnly | m/s。ルートモーションの縦 (rootMotionY) が毎 tick 書く |

### `ConstantForceComponent`

- 登録名 `ConstantForce`、TypeId 18、フラグ なし
- 参照するファイル（Grep）: `PhysicsSystem`。Editor の 1 ファイル
- 登録箇所のコメント: M29a: 定常力。Rigidbody の velocity (hash 対象) を決定論的に駆動するので **hash 対象**。

> Rigidbody へ毎 tick 力/トルクを加え続ける。**無ければ何もしない** (opt-in → 既存シーン不変)。 Rigidbody の velocity (hash 対象) を決定論的に駆動する入力データなので **hash 対象**。 Rigidbody 非所持・kinematic のエンティティでは無効。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `force` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 力。N。毎 tick v += F/m·dt |
| `torque` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | トルク。N·m。毎 tick ω += I⁻¹·τ·dt (freezeRotation 中は無効) |
| `relative` | `int32_t` | `0` | `Int32` | ローカル座標系。0=World 1=Local (エンティティのワールド姿勢で回転して適用) |

### `SpringJointComponent`

- 登録名 `SpringJoint`、TypeId 19、フラグ なし
- 参照するファイル（Grep）: `PhysicsSystem`。Editor の 1 ファイル
- 登録箇所のコメント: M29a: 距離バネジョイント。速度を駆動するので **hash 対象**。 connectedEntity は EntityRef → シーン保存は fileId 変換、プレハブは既存 remap が面倒を見る

> 自エンティティと connectedEntity を自然長 restLength のばねで繋ぐ。**無ければ何もしない** (opt-in)。 速度レベルの単一インパルス (ステートレス = warm starting 不要) で、減衰は implicit (分母に組込) なので damping はいくら大きくても発散しない。剛性の安定目安: stiffness·dt²/mass < 4 (dt=1/60 → mass=1 で k < 14400)。 どちらか一方が動的 Rigidbody なら機能する (もう一方は不動アンカー扱い)。hash 対象。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `connectedEntity` | `EntityID` | `kNullEntity` | `EntityRef` | 接続先。接続先 (null = 何もしない) |
| `restLength` | `float` | `2.0f` | `Float` 範囲 0.0〜1000.0 | 自然長。自然長 (m) |
| `stiffness` | `float` | `50.0f` | `Float` | ばね定数。ばね定数 k (N/m) |
| `damping` | `float` | `5.0f` | `Float` 範囲 0.0〜100000.0 | 減衰。減衰係数 c (N·s/m) |

### `CharacterControllerComponent`

- 登録名 `CharacterController`、TypeId 20、フラグ なし
- 参照するファイル（Grep）: `AcousticField`、`AgentSystem`、`AnimatorController`、`Camera2DFollow`、`CharacterInputSystem`、`DisturbanceStep`、`GridNav2D`、`NavBakeInput`、`NavSystem`、`PerceptionSystem` ほか 4 件。Editor の 4 ファイル
- 登録箇所のコメント: M29b: キャラクターコントローラ。LocalTransform を駆動する sim 状態なので **hash 対象**。

> カプセル形状のキネマティック移動体 (move-then-depenetrate + 接地判定)。**無ければ何もしない** (opt-in)。Rigidbody と両方持つ場合は Rigidbody が優先され CC は無効。カプセルは常にワールド Y 軸 (エンティティの回転は形状に影響しない)。LocalTransform (hash 対象) を駆動する sim 状態なので **hash 対象**。moveInput / jumpSpeed は決定論スクリプトが ABI で書く sim 入力。 ソリッドな Collider (capsule) を併用すると剛体側からもブロック面として見える (推奨パターン。 その場合 collider は tick 頭の位置で判定される = 1 tick 遅延は許容)。 ★**カプセルは Transform のスケールを拾う** (dogfooding #5、M70d で明記)。 PhysicsSystem::SolveCharacters が radius / height に scale を掛けるので、見た目のために 本体へ scale [0.7, 1.8, 0.7] を入れると当たり判定も 1.8 倍に伸びる。 **本体は無スケールにして、見た目は子エンティティへ逃がすこと** — VehicleComponent の「車体は無スケール」と同じ罠・同じ回避で、DemoContent.cpp の 車とプレイヤーはどちらもその形になっている。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `radius` | `float` | `0.3f` | `Float` 範囲 0.01〜10.0 | 半径。カプセル半径 (m)。★Transform の scale が掛かる |
| `height` | `float` | `1.8f` | `Float` 範囲 0.1〜20.0 | 高さ。全高 (両端の半球込み)。線分半長 = max(0, height/2 − radius) |
| `slopeLimitDeg` | `float` | `45.0f` | `Float` 範囲 0.0〜89.0 | 登れる傾斜 (度)。これ以下の傾斜の面を「接地」とみなす (面法線と Y の角度) |
| `skinWidth` | `float` | `0.02f` | `Float` 範囲 0.0〜0.5 | スキン幅。接地プローブの探り距離 |
| `gravityScale` | `float` | `1.0f` | `Float` | 重力スケール |
| `moveInput` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 移動入力。水平移動速度 m/s (y 無視)。保持される |
| `velocity` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` ReadOnly | 速度。y=重力積分状態、x/z=前 tick の実効速度 |
| `jumpSpeed` | `float` | `0.0f` | `Float` Hidden | ジャンプ速度。>0 なら次 tick 接地時に vy=jumpSpeed (接地可否に関わらず消費) |
| `isGrounded` | `bool` | `false` | `Bool` ReadOnly | 接地している。前 tick の接地判定 (読み取り専用) |
| `stepOffset` | `float` | `0.3f` | `Float` 範囲 0.0〜5.0 | 登れる段差。接地中に登る段差の高さ (m)。実効値は x \|scale.y\| (height と同じ)。0 = 登らない。既定は Unity と同じ |
| `plane2D` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | 2D モード (M94i)。plane2D が false のあいだは以下を一切読み書きしない (既存シーンとビット同一)  床は kinematic Rigidbody の velocity で動かす (Transform を直接動かした床には乗れない)。 z は tick 開始時の値に固定され、異なる z の物とは当たらない。 ON:… |
| `ignoreOneWay` | `bool` | `false` | `Bool` | true の間は oneWay の床を無視する (下入力で降りる) |
| `pushPower` | `float` | `0.0f` | 要素ごとに補助関数・マクロで登録 | > 0: 非 kinematic の plane2D 剛体を押すと velocity.x += pushPower x moveInput.x (質量で割らない単純則) |
| `wallContact` | `int32_t` | `0` | `Int32` ReadOnly | 読み取り専用。壁に接している側 (押し出し法線が横向き): -1 左 / 0 無し / 1 右 / 2 両側 |
| `ticksSinceGrounded` | `int32_t` | `0` | `Int32` ReadOnly | 読み取り専用。接地で 0、離地で +1、kMaxTicksSinceGrounded で飽和 |
| `groundEntity` | `EntityID` | `{}` | `EntityRef` ReadOnly | 読み取り専用。接地している床のエンティティ (無ければ無効 ID) |
| `groundVelocity` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` ReadOnly | 読み取り専用。床の Rigidbody.velocity (Rigidbody が無ければ 0) |
| `collideCharacters` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | M95: CC 同士の押し出しと接触通知 (opt-in、既定 off。ADR-034)  両者が true の CC 同士だけ、相手の tick 頭のカプセルから押し出す |
| `pushPriority` | `int32_t` | `0` | 要素ごとに補助関数・マクロで登録 | 高い側は低い側を無視する (低い側だけ押し出される)。同値なら互いに止まる |
| `reportContacts` | `bool` | `false` | `Bool` | この CC が触れた相手 (床 / 剛体 / CC) を SolidContact (impulse 0) で出す |
| `useVerticalInput` | `bool` | `false` | `Bool` ReadOnly | M95: ルートモーションの縦  true の tick は物理が重力積分の代わりに verticalInput を縦速度に使い、使ったら false に戻す |
| `verticalInput` | `float` | `0.0f` | `Float` ReadOnly | m/s。ルートモーションの縦 (rootMotionY) が毎 tick 書く |

### `PhysicsEnvironmentComponent`

- 登録名 `PhysicsEnvironment`、TypeId 36、フラグ なし
- 参照するファイル（Grep）: `AcousticField`、`DisturbanceStep`、`FractureBenchmark`、`ModalAudio`、`PhysicsMaterials`、`PhysicsSystem`
- 登録箇所のコメント: M59b: 物理環境。**hash 対象** — 重力ベクトル / 風 / 空気密度は velocity を決定論的に 駆動する sim 入力そのもの。 消費は「entity.index 最小の active な 1 個」(Skybox/Fog 規約) — 2 個以上置いても 決定論は保たれるが 2 個目以降は黙って無視される

> 重力ベクトル / 空気 / 風 / 水面 を **シーン全体で 1 つ**持つ設定。消費は Skybox / Fog と 同じ「**entity.index 最小の active な 1 個**」規約 (RenderSystem::CollectEnvironment 前例)。  ★**存在ゲート**が契約 (M59 決定台帳 1): このコンポーネントが無いシーンは PhysicsSystem の定数重力の式 `vy += kGravity * gravityScale * dt` を 1 文字も変えずに通る 分岐へ落ちる。「gravity を (0,-9.81,0) にしておけば置いても挙動不変」は**約束しない** — -0.0f + 0.0f = +0.0f でビットが動くので、値ゲート (係数 0 で中立) は成立しない。 **置いた = 新しい数式に opt-in した**と読むこと。  velocity (hash 対象) を駆動する sim 入力なので **hash 対象**。  ★CharacterController は M59 では**この env に従わない** (kGravity 直参照のまま) — 接地判定が Y 軸前提で組まれており、任意重力ベクトルは CC の意味論ごと壊すため。 engine_spec 10.4 に制限として明記してある。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `gravity` | `DirectX::XMFLOAT3` | `{ 0.0f, -9.81f, 0.0f }` | `Float3` | 重力。重力加速度 (m/s^2、ワールド)。既定は kGravity と同じ -9.81 (ただし上記のとおり 「置くだけでビット不変」は約束しない) |
| `airDensity` | `float` | `1.225f` | `Float` 範囲 0.0〜100.0 | kg/m^3 (海面 15 degC)。Aero の抗力・マグヌスが使う |
| `windVelocity` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | 風。一様定常風 (m/s、ワールド)。抗力は **相対速度 v - wind** に効く。 乱流 (tick とセル座標から PCG32 で導出) は M59 のスコープ外 (予約事項 5) |
| `waterPlaneY` | `float` | `0.0f` | `Float` | 水面の高さ。水面の高さ (M59b2 の Buoyancy が使う) |
| `waterDensity` | `float` | `1000.0f` | `Float` 範囲 0.0〜20000.0 | kg/m^3 (M59b2) |
| `substeps` | `int32_t` | `4` | 要素ごとに補助関数・マクロで登録 | M59g2 追加: サブステップ数 (末尾 append)  1 tick を何分割して積分・解決するか。**定数にしないのは車両 (M60) が 8 を要求しがち** だから (予約事項 4)。範囲は [1, 16] にクランプされる。 ★**env が無いシーンは 1 固定** — 存在ゲートの一部で、置いていないシーンは 1 回積分… |
| `sleepLinearThreshold` | `float` | `0.05f` | 要素ごとに補助関数・マクロで登録 | M59h 追加: スリープ (末尾 append)  ★**閾値の置き場が env = 存在ゲートの内側**。env を置いていないシーンは スリープしない。sleepDelayTicks <= 0 でも無効。 ★判定は **int の tick カウンタ**で行う (秒の float 累積は禁止 — 加算順で割れる)。 m/s。これ未満… |
| `sleepAngularThreshold` | `float` | `0.1f` | 要素ごとに補助関数・マクロで登録 | rad/s |
| `sleepDelayTicks` | `int32_t` | `60` | 要素ごとに補助関数・マクロで登録 | 連続して下回った tick 数がこれに達したら入眠 |

### `AeroComponent`

- 登録名 `Aero`、TypeId 37、フラグ なし
- 参照するファイル（Grep）: `PhysicsSystem`
- 登録箇所のコメント: M59b: 等方空力。**hash 対象** — velocity / angularVelocity を駆動する。 **装着 = 新数式への opt-in** (係数 0 でのビット中立は 約束しない = M59 決定台帳 1 の存在ゲート)

> 「向きを持たない代表面積」1 つで効かせる抗力・角抗力・マグヌス。**無ければ何もしない** (opt-in)。面ごとの正しい積分 (揚力・失速・風見安定) は M59c/M59d の面サンプリングが担当し、 こちらは終端速度とカーブボールを安く出すための等方近似。  基準面積は **Cauchy の平均投影面積 (= 凸形状の表面積 / 4)**。球で pi*r^2 に一致する = 「向きに依らない代表面積」の物理的に正しい唯一の選び方 (PhysicsSystem.h の MeanProjectedAreaWorld が正本)。  抗力は**閉形式 implicit** (`v <- v / (1 + (k|v|/m) dt)`、除算のみ) なので係数をいくら 大きくしても発散しない。マグヌスだけは方向を変える陽的な項なので、SpringJoint の前例に ならって 1 tick の Delta-v に決定論的な上限クランプを掛けてある。  velocity / angularVelocity (hash 対象) を駆動するので **hash 対象**。 bool の OFF は**項の計算ごとスキップ**する (係数 0 を掛けるのではない = fp 演算が走らない)。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `enableDrag` | `bool` | `true` | `Bool` | 抗力。等方二次抗力 F = 0.5 rho Cd A \|v_rel\| v_rel |
| `enableAngularDrag` | `bool` | `true` | `Bool` | 角抗力。角二次抗力 (無いとマグヌスで回った球が永遠に回り続ける) |
| `enableMagnus` | `bool` | `false` | `Bool` | マグヌス。マグヌス力 F = S (omega x v_rel)。既定 OFF (球技用) |
| `dragCoefficient` | `float` | `0.0f` | `Float` | 抗力係数 Cd。Cd の上書き。**<= 0 で「材料の dragCoefficient を使う」**(材料も無ければ球の 0.47)。 Cd は本来こちら (形状) 側が正 — 材料値はあくまで既定値 |
| `areaScale` | `float` | `1.0f` | `Float` 範囲 0.0〜100.0 | 面積倍率。基準面積の倍率 (パラシュートを開く等の演出用) |
| `angularDragCoefficient` | `float` | `0.1f` | `Float` 範囲 0.0〜100.0 | 角抗力係数。トルク = 0.5 rho Cda A r^3 \|omega\| omega (r = 面積から作る等価半径) |
| `magnusCoefficient` | `float` | `1.0f` | `Float` 範囲 0.0〜100.0 | S = magnusCoefficient * 0.5 rho A r の倍率 |
| `surfaceModel` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | M59c 追加: 面ベース空力 (末尾 append)  true で抗力の計算を**向きを見る面サンプリング** (AeroSampling.h) に切り替える。 enableDrag が OFF なら無関係 (「抗力を出すか」と「どう出すか」の 2 段)。 等方近似と違って**揚力・風見安定が式の別成分として自然に出る**代わりに、… |
| `skinFriction` | `float` | `0.01f` | `Float` 範囲 0.0〜10.0 | 表面摩擦。面モデルの表面摩擦係数 (風上/風下を問わず接線に効く) |

### `BuoyancyComponent`

- 登録名 `Buoyancy`、TypeId 38、フラグ なし
- 参照するファイル（Grep）: `PhysicsSystem`
- 登録箇所のコメント: M59b2: 浮力。**hash 対象** — velocity / angularVelocity を駆動する。 水面と水の密度は PhysicsEnvironment 側 (env 不在なら 既定の水)。**v1 に復原モーメントは無い** (Components.h の制限コメント参照)

> PhysicsEnvironment の waterPlaneY / waterDensity が定める**軸平行な水面**より下に沈んだ 排除体積ぶんの上向き力と、水中の抗力。**無ければ何もしない** (opt-in)。 env が無いシーンでも既定の水 (y=0 / 1000 kg/m^3) で働く (Aero と同じ扱い)。  没水体積は球だけ球冠の解析式 (多項式のみ)、box / capsule は保守 AABB の高さ比近似。  ★**v1 に復原モーメントは無い** — 没水重心の水平ずれを近似が拾わないため、傾いて浮かぶ 箱は傾いたまま (角度は水中角抗力で減衰するだけ) になる。船が自力で起き上がる挙動は 面ごとの圧力積分が要る = M59c の面サンプリングカーネルの仕事。 engine_spec 10.4 に制限として明記してある。 ★水面は軸平行なので、重力ベクトルを傾けても**浮力は常に +Y** (大きさだけ |g| に従う)。  velocity / angularVelocity (hash 対象) を駆動するので **hash 対象**。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `volumeScale` | `float` | `1.0f` | `Float` | 排除体積倍率。排除体積の倍率 (中空の船体・積荷の近似)。**<= 0 で無効** (項ごとスキップ) |
| `linearDrag` | `float` | `2.0f` | `Float` 範囲 0.0〜100.0 | 水中の抵抗。水中の線形抗力 [1/s]。没水割合で按分され、閉形式 implicit なので大きくても発散しない。 浮力は陽的な復元力なので、これを 0 にすると軽い物体がいつまでも上下に揺れる |
| `angularDrag` | `float` | `2.0f` | `Float` 範囲 0.0〜100.0 | 水中の角抗力 [1/s] (同じ按分・同じ implicit) |

### `AeroSurfaceComponent`

- 登録名 `AeroSurface`、TypeId 39、フラグ なし
- 参照するファイル（Grep）: `PhysicsSystem`
- 登録箇所のコメント: M59d: 翼面。**hash 対象** — 親剛体の velocity / angularVelocity を駆動する。 子エンティティに置いて質量中心からずらすのが本来の 使い方 (Components.h の設計コメント参照)

> 「1 枚の翼」= 揚力係数曲線を持つ面。**子エンティティに複数置く流儀** (Part と同じ) で、 力とトルクは**最も近い Rigidbody 祖先** (自分が持っていれば自分) へ入る。  ★子に置くことが本質。M59c で確かめたとおり、対称な形状に一様流を当てても幾何中心 まわりのトルクは原理的に厳密 0 で、風見安定は「**圧力中心が質量中心からずれている**」 ことからしか出てこない。翼を子エンティティに置く = そのずれを LocalTransform で authoring する、というのがこのコンポーネントの設計そのもの。  等方空力 (Aero) との違い: あちらは物体全体の抗力、こちらは 1 枚の面の揚力/抗力。 併用してよい (紙飛行機 = 胴体に Aero、主翼と尾翼に AeroSurface が素直な組み方)。  velocity / angularVelocity (hash 対象) を駆動するので **hash 対象**。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `normal` | `DirectX::XMFLOAT3` | `{ 0.0f, 1.0f, 0.0f }` | `Float3` | 法線。翼面のローカル法線 (**正の迎角でこちら側へ揚力が出る**)。非単位でもよい (内部で正規化) |
| `area` | `float` | `0.5f` | `Float` 範囲 0.0〜1000.0 | 翼面積。翼面積 [m^2]。<= 0 で無効 |
| `liftSlope` | `float` | `6.2831853f` | `Float` | 揚力傾斜。揚力傾斜 dCL/d(sin alpha)。薄翼理論の 2*pi が既定。 ★迎角そのものではなく **sin(alpha)** に対する傾斜として持つ — 小迎角では同値で、 逆三角関数を一度も呼ばずに済む (決定論の観点で安い) |
| `stallAngleDeg` | `float` | `15.0f` | `Float` 範囲 0.0〜89.0 | これを超えると平板挙動へ落ちる (失速) |
| `dragCoefficient` | `float` | `0.02f` | `Float` 範囲 0.0〜10.0 | 有害抗力 CD0 |
| `inducedDrag` | `float` | `0.05f` | `Float` 範囲 0.0〜10.0 | 誘導抗力。誘導抗力 k (CD += k * CL^2) |
| `stalledDrag` | `float` | `1.2f` | `Float` 範囲 0.0〜10.0 | 90 度で流れに立ちはだかったときの CD |

### `JointComponent`

- 登録名 `Joint`、TypeId 40、フラグ なし
- 参照するファイル（Grep）: `PhysicsDebugDraw`、`PhysicsSystem`、`RagdollBuilder`。Editor の 2 ファイル
- 登録箇所のコメント: M60a: 関節。**hash 対象** — broken が sim 状態で、拘束が velocity / angularVelocity / LocalTransform を駆動する。type は「どの拘束行を立てるか」のプリセット (Components.h の jointtype)

> 2 つの剛体 (または剛体とワールドの不動点) を拘束する。**無ければ物理は何も足さない**。  ★内部表現は「1 自由度の拘束行 (Jacobian 1 行 + 蓄積λ) の集合」で、**`type` は どの行を立てるかのプリセットにすぎない** (M60 決定台帳 1)。型ごとに別コンポーネントを 切らないのは、差が Inspector 上の見た目にしかならないから。将来の完全 D6 (軸ごとに free/limited/locked) も同じ箱に入る。 ★**関節は「子側」= 動かしたいほうのエンティティに付ける**。ECS のアーキタイプ SoA に 従い 1 エンティティ 1 関節 (決定台帳 2)。複数要るなら中間エンティティを挟む — ラグドールの骨も車輪も自然に片側 1 個なので、実用上これで足りる。 broken は sim 状態 = **hash 対象** (ソルバが書き、snapshot と JSON が運ぶ)。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `connectedEntity` | `EntityID` | `kNullEntity` | `EntityRef` | 接続先。null = ワールドの不動アンカーへ繋ぐ |
| `type` | `int32_t` | `jointtype::kBall` | `Int32` | 種類。jointtype:: の番号 |
| `anchor` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | `Float3` | アンカー。アンカー点。owner 側は**このエンティティのローカル**、相手側は**相手のローカル**。 ★相手が null のときだけ connectedAnchor は**ワールド座標**として読む (自動算出はしない — エディタ時ロジックが sim の契約の外に増えるため) |
| `connectedAnchor` | `DirectX::XMFLOAT3` | `{ 0.0f, 0.0f, 0.0f }` | 要素ごとに補助関数・マクロで登録 |  |
| `axis` | `DirectX::XMFLOAT3` | `{ 0.0f, 1.0f, 0.0f }` | `Float3` | 軸。軸 (owner ローカル)。Hinge = 回転軸 / Slider = 滑る方向 / Cone = 円錐の中心軸。 Ball / Fixed は使わない。非単位でもよい (内部で正規化) |
| `useLimit` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | リミット (M60c)  ★**関節の値は「owner が connectedEntity に対して軸方向にどれだけ動いたか」**。 ドアを +30 度開いたら関節角も +30 度。相手が null (ワールド) なら owner 自身の 軸まわり回転そのもの。restRotation が rest = 0 の位置を決める ★useLim… |
| `limitMin` | `float` | `-45.0f` | 要素ごとに補助関数・マクロで登録 | Hinge: 角度[度] / Slider: 変位[m] / Cone: twist 角[度] |
| `limitMax` | `float` | `45.0f` | `Float` | リミット上限。同 上限 |
| `swingLimitDeg` | `float` | `45.0f` | `Float` 範囲 0.0〜179.0 | Cone のみ: 軸の円錐半頂角[度]。useLimit で一緒に効く |
| `motorTargetVelocity` | `float` | `0.0f` | 要素ごとに補助関数・マクロで登録 | モータ (M60c)。**maxForce <= 0 なら行を立てない** (値ゲートではなく分岐ゲート)  目標速度の符号もリミットと同じ規約 (+ なら owner が +軸まわり / +軸方向へ動く)。 maxForce は Hinge では**トルク** [N·m]、Slider では力 [N]。リミットとモータを 両方付けた場合… |
| `motorMaxForce` | `float` | `0.0f` | `Float` | モータ最大力 |
| `breakForce` | `float` | `0.0f` | 要素ごとに補助関数・マクロで登録 | 破断 (M60d)。<= 0 = 無限 (壊れない)  ★判定量は「**その tick に関節が受け止めた力積 ÷ dt**」= 平均反力 [N] / [N·m]。 tick 全体で溜めてから割るので **substeps を変えても閾値の意味が動かない**。 ★数えるのは等式行とリミット行 (= 反力) だけで、**モータ行は数えない*… |
| `breakTorque` | `float` | `0.0f` | 要素ごとに補助関数・マクロで登録 |  |
| `broken` | `bool` | `false` | `Bool` | 破断済み。true のあいだ行を一切立てない (= 自由になる)。**コンポーネントを外すのではなく フラグで落とす** — 構造変更をソルバ内から起こさないのが家風 (決定台帳 5)。 復帰は Inspector / スクリプトが false へ戻すだけ |
| `restRotation` | `DirectX::XMFLOAT4` | `{ 0.0f, 0.0f, 0.0f, 1.0f }` | 要素ごとに補助関数・マクロで登録 | M60b 追加 (末尾 append)  「相対姿勢がこれのとき拘束が満たされている」という**基準の相対回転** = conj(qOwner) * qConnected (相手が null ならワールドなので conj(qOwner) そのもの)。 Hinge / Fixed / Slider / Cone が角度自由度を持つには基準が… |
| `disableCollision` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | M60j 追加 (末尾 append)  true = **この関節が繋ぐ 2 体どうしの接触を作らない** (Unity の Enable Collision の裏返し)。 隣り合う骨・ロープの節・車体と溶接腕は関節点を共有するので、形どおりのコライダーを 張ると必ず食い込む。 ★切るのは**直接繋がった 1 ペアだけ**で、伝播はしな… |

### `RagdollComponent`

- 登録名 `Ragdoll`、TypeId 41、フラグ なし
- 参照するファイル（Grep）: `FootIkSystem`、`PhysicsSystem`、`Ragdoll`、`RagdollBuilder`、`RenderSystem`、`TwoBoneIkSystem`
- 登録箇所のコメント: M60g1: ラグドール。**hash 対象** — active が「アニメが骨を駆動するか / 物理が駆動するか」 を切り替え、物理の収集分岐 (部位を kinematic として扱うか) がこれを読む。 SkinnedMesh 側に付く札で、骨の実体は Part を持つ直子エンティティ

> **SkinnedMesh を持つエンティティ側に付く小さな札**。骨そのものは `Part`(joint 名) + `Collider` + `Rigidbody` + `Joint` を持つ**直子エンティティ**で、 これは M48g のボーン追従部位とまったく同じ形 — ラグドールは新しい骨の表現を 持ち込むのではなく、**既にある部位の駆動方向を反転させるだけ**の機能。  ★`active` が「どちらが骨を駆動するか」の唯一のスイッチ: - false (既定) = **アニメ → 骨 → 部位**。`PartFollowSystem` が部位の LocalTransform を 書き、物理は部位を kinematic として扱う (収集時に分岐 = Rigidbody は書き換えない) - true          = **物理 → 部位 → 骨**。`PartFollowSystem` は該当部位を skip し、 描画側が部位の LocalTransform からボーンパレットを組み直す ★切替の連続性がタダで手に入るのがこの設計の要点 — false→true の瞬間、部位の LocalTransform には**アニメが置いた骨姿勢そのもの**が入っているので、剛体の初期姿勢が 飛ばない。ブレンド (物理とアニメの混ぜ合わせ) は v1 では約束しない。 ★**hash 対象** (sim 状態)。active が物理の収集を分岐させるので、snapshot と .rep が これを運ばないと巻き戻しで駆動方向が食い違う。 ★骨のポーズ自体は描画専用のまま (SkinnedMesh は kComponentNoHash)。ハッシュに載るのは 部位の LocalTransform = もともとハッシュ対象のものだけで、決定論の面積は広がらない

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `active` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 |  |

### `WheelComponent`

- 登録名 `Wheel`、TypeId 42、フラグ なし
- 参照するファイル（Grep）: `PhysicsSystem`、`RenderSystem`
- 登録箇所のコメント: M60h1: 車輪 (レイキャストサスペンション)。**hash 対象** — 親剛体の velocity / angularVelocity を駆動し、出力 2 本もソルバが毎 tick 書く sim 状態。 車体の**子**に置いて質量中心からずらすのが本来の 使い方 (AeroSurface と同じ「子に置くとレバー腕が生まれる」設計)

> **車輪エンティティ (車体の子) に付ける**。力の入れ先は AeroSurface (M59d) と同じ 「最も近い Rigidbody 祖先」で、車輪自身は剛体でなくてよい。  ★車輪を剛体にしてヒンジで吊るほうが物理的には素直だが、実用の車両が例外なく レイキャストサスを採るのは安定性がまるで違うため — タイヤの接地を 1 本のレイで 代表すると、接触の解像度 (法線の跳び・マニフォールドの点数) に車体の挙動が 引きずられなくなる。 ★レイは **PhysicsSystem が `bodies[].pose` へ直接撃つ**。`RaycastWorld` は `WorldMatrixComponent` 基準で、`TransformSystem` は物理の**後**に走る以上 ソルバ実行中は 1 tick 古い (M59j の CCD が同じ罠を明記している)。 ★レイの向きは**車輪エンティティのローカル -Y** = 「車輪から見た下」。車体が傾けば サスも一緒に傾くし、キャンバー/キャスターを LocalTransform で authoring できる。 ★サスは**押すだけで引かない**。伸び側でダンパが勝った瞬間に負の力を出すと、 接地したまま車体を地面へ吸い付けてしまう (レイキャストサスの定番の壊れ方)。 ★v1 の制限: 反作用を**当たった相手へ返さない** (片側のみ)。動く板の上を走らせても 板は沈まない。返すには相手の島・起床の配線も要るので h2 以降の判断に回す。  velocity / angularVelocity を駆動し、出力フィールドも sim 状態なので **hash 対象**。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `restLength` | `float` | `0.4f` | 要素ごとに補助関数・マクロで登録 | サスの静止長 [m] = 無負荷のときの「取り付け点 → 車輪中心」の距離。 レイの長さは restLength + radius (= 完全に伸びきった車輪の接地点まで) |
| `stiffness` | `float` | `20000.0f` | 要素ごとに補助関数・マクロで登録 | ばね定数 [N/m]。静止時の沈み込みは解析的に **mg/k** (h1 の試験がこれを固定する)。 ★硬さはサブステップで買える (M59g2-7) — 車両が substeps 8 を要求しがちなのはこれ |
| `damping` | `float` | `2000.0f` | `Float` 範囲 0.0〜1000000.0 | ダンパ。ダンパ [N・s/m]。縮み側・伸び側とも同じ係数 (v1) |
| `radius` | `float` | `0.35f` | `Float` 範囲 0.0〜100.0 | 車輪半径。車輪半径 [m] |
| `maxCompression` | `float` | `0.3f` | 要素ごとに補助関数・マクロで登録 | 圧縮の上限 [m] (**<= 0 で無制限**)。底付きの表現で、これを超える沈み込みはばねに 乗らない。バンプストップのような「底付きで急に硬くなる」挙動は入れていない — それ以上沈むのを止めるのは車体自身のコライダーの仕事 |
| `isGrounded` | `bool` | `false` | `Bool` ReadOnly | 出力 (kFieldReadOnly。ソルバが毎 tick 書く = **sim 状態**)  範型は CharacterController の moveInput(入力) / isGrounded(出力) の書き分け レイが車輪の接地面まで届いたか |
| `compression` | `float` | `0.0f` | `Float` ReadOnly | 圧縮量。今の圧縮量 [m] (maxCompression でクランプ済み) |
| `steerFactor` | `float` | `0.0f` | 要素ごとに補助関数・マクロで登録 | M60h2 追加: タイヤ (末尾 append)  ★**タイヤの摩擦が効くのは車体に `Vehicle` が付いているときだけ**。Wheel 単体は 「サス = 縦の支え」しか持たない。分岐ゲートをコンポーネントの有無に置いたので、 Wheel だけのシーンはタイヤの演算を 1 つも通らない。 ステア入力への追従率 (前輪 1 /… |
| `driveFactor` | `float` | `0.0f` | `Float` 範囲 -1.0〜1.0 | 駆動配分。駆動力の配分 (FF なら前 1 / 後 0) |
| `brakeFactor` | `float` | `1.0f` | `Float` 範囲 0.0〜1.0 | 制動配分。制動力の配分 (サイドブレーキを作るなら後輪だけ 1) |
| `corneringStiffness` | `float` | `30000.0f` | `Float` | 横力の傾き [N/rad]。**スリップ角に比例し μN で頭打ち**という v1 のモデル (Pacejka の魔法の公式は入れない — 係数の意味が測定値と結びつかないと調整できない)。 乗用車のタイヤ 1 本で 3 万 N/rad 前後が実測の目安 |
| `friction` | `float` | `1.0f` | 要素ごとに補助関数・マクロで登録 | タイヤの μ。接地面の材料と **sqrt(積)** で結合する (接触ソルバと同じ結合則)。 ゴム-乾燥路面 ~1.0 が目安 (PhysMatLibrary.h の換算表) |
| `rollingResistance` | `float` | `0.02f` | `Float` | 転がり抵抗。転がり抵抗。接地面の材料と **max** で結合する (これも接触ソルバと同じ — sqrt(積) だと相手が 0 の瞬間に消える)。タイヤ-舗装 0.02 が目安 |
| `steerAngle` | `float` | `0.0f` | `Float` ReadOnly | 出力 (kFieldReadOnly。ソルバが毎 tick 書く = sim 状態)  ★**見た目 (LocalTransform) は書かない**。書くとハッシュ対象が増えるので、 描画側がこの 2 つを読んで車輪メッシュを回す (ラグドールのパレットと同じ 「決定論の面積を広げない」判断)。回すのは M60i の描画配線。 今の切れ… |
| `rotationAngle` | `float` | `0.0f` | `Float` ReadOnly | 転がりの回転角 [rad]。[-pi, pi] に折り返す |

### `VehicleComponent`

- 登録名 `Vehicle`、TypeId 43、フラグ なし
- 参照するファイル（Grep）: `PhysicsSystem`、`VehicleDemoDriver`
- 登録箇所のコメント: M60h2: 車両。**hash 対象** — steer / throttle / brake が sim 状態の運転入力で、 タイヤ力が velocity / angularVelocity を駆動する。 ★入力を ABI ではなくフィールドに置いたので **ABI 追加ゼロ** (スクリプトは既存の SetComponentField で書く)。同時に「この車体の車輪はタイヤ摩擦を持つ」の宣言も 兼ねていて、Vehicle が無ければ車輪は M60h1 のサスだけ = ビット同一の経路を通る

> **車輪が力を入れる剛体と同じエンティティ (= 車体) に付ける**。役割は 2 つだけ: ①運転入力の置き場 ②「この剛体の車輪はタイヤの摩擦を持つ」という宣言。  ★**入力を ABI ではなく sim 状態フィールドに置く**のが設計の核心。スクリプトは既存の `SetComponentField` で書けるので、**車両のために ABI スロットを 1 本も足していない** (前例は `CharacterControllerComponent.moveInput`)。おまけに入力が sim 状態なので snapshot / .rep / タイムトラベルが**何もしなくても**運転操作を運ぶ。 ★Vehicle が無ければ車輪はサス (縦の支え) しか出さない — タイヤの摩擦を コンポーネントの有無で分岐ゲートしてある (Wheel の M60h2 の節)。 ★v1 に**駆動系のモデルは無い** — エンジン回転もギアもデフも持たず、throttle に比例した 力を駆動輪へ直接入れる。トルク曲線を入れるなら「回転角を sim 状態に持っている」 ここから素直に伸ばせる (v1 の回転角は転がりから逆算した見た目用)。  velocity / angularVelocity を駆動するので **hash 対象**。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `steer` | `float` | `0.0f` | 要素ごとに補助関数・マクロで登録 | 運転入力 (スクリプトが毎 tick 書く。**hash 対象 = sim 状態**)  -1..1 (+ で右へ切る)。範囲外はクランプされる |
| `throttle` | `float` | `0.0f` | `Float` | スロットル。-1..1 (- で後退)。範囲外はクランプされる |
| `brake` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | ブレーキ。0..1 |
| `maxSteerAngleDeg` | `float` | `30.0f` | `Float` 範囲 0.0〜89.0 | 諸元  steer=1 のときの切れ角 |
| `motorForce` | `float` | `4000.0f` | `Float` | 駆動力。駆動輪 1 本あたりの最大駆動力 [N] |
| `brakeForce` | `float` | `6000.0f` | `Float` | 制動力。制動輪 1 本あたりの最大制動力 [N] |

### `RopeComponent`

- 登録名 `Rope`、TypeId 44、フラグ なし
- 参照するファイル（Grep）: `PhysicsSystem`、`XpbdBackend`
- 登録箇所のコメント: M60'c: ロープ (XPBD 変形体第 1 号)。状態は XpbdBackend の池 (ECS 外 sim 状態) に 住み、ここはオーサリングのみ。フィールドは **hash 対象**。池の組み直し条件は「粒子数 (segmentCount+1) の不一致」だけ — snapshot 復元後の Sync が池を壊さないための規約 (XpbdBackend::Sync 参照)

> XPBD 変形体の第 1 号。**状態 (粒子・拘束) は XpbdBackend の池に住む** — 粒子数が オーサリング依存で可変なので ECS カラムに置けない (計画 supple-weaving-loom 決定台帳 3)。 このコンポーネントはオーサリングだけを持ち、フィールドはシリアライズ対象 = hash 対象。 ★**segmentCount を変えると池が組み直される** (粒子状態は捨てて初期配置へ戻る)。 length / mass / ピンは生成時に焼き込まれる値。ライブ編集が効くのは compliance / damping (毎 tick コンポーネントから読む導出値) だけ。 ★初期配置は「エンティティのワールド姿勢のローカル -Y へ直線に垂らす」。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `segmentCount` | `int32_t` | `16` | `Int32` 範囲 1.0〜256.0 | 分割数。距離拘束の本数。粒子は +1 本。変更 = 池の組み直し |
| `length` | `float` | `4.0f` | 要素ごとに補助関数・マクロで登録 | 全長 [m]。生成時に均等割りして rest 長へ焼き込む |
| `radius` | `float` | `0.05f` | `Float` 範囲 0.001〜10.0 | 半径。粒子の衝突/描画半径 [m] (衝突は M60'e から) |
| `mass` | `float` | `1.0f` | 要素ごとに補助関数・マクロで登録 | 全質量 [kg]。粒子へ均等割り (生成時) |
| `compliance` | `float` | `0.0f` | 要素ごとに補助関数・マクロで登録 | XPBD compliance = 1/k [m/N]。0 = 伸びない |
| `damping` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | 減衰。毎 tick の速度減衰率 (Rigidbody.linearDamping と同じ規約) |
| `attachStart` | `bool` | `true` | 要素ごとに補助関数・マクロで登録 | 先頭粒子をこのエンティティのワールド位置へピンし、**毎 tick 追従**させる (生成時に確定) |
| `attachEnd` | `bool` | `false` | 要素ごとに補助関数・マクロで登録 | 末尾粒子を**生成時のワールド位置**へピンする (動かない点。生成時に確定) |
| `connectedEntity` | `EntityID` | `kNullEntity` | 要素ごとに補助関数・マクロで登録 | 末尾の接続先 (M60'd) |

### `DestructibleComponent`

- 登録名 `Destructible`、TypeId 64、フラグ なし
- 参照するファイル（Grep）: `FractureBenchmark`、`FractureBuilder`、`FractureLibrary`、`FractureSystem`、`RenderSystem`。Editor の 2 ファイル
- 登録箇所のコメント: M80f: 破壊のルート。新規 opt-in 型 (既存シーンに居ないので追加自体は WorldHash 不変)。 broken/detachedCount は破断結果を表す sim 状態、他は焼き直し専用の設定値

> 「壊せる物」のルート。事前生成 (BuildFracturePieces) で子として破片 (FracturePiece) の 複合を組む。焼きの入力欄 (fractureAsset 以外) は**焼き直しにだけ**効く — 実行時の破断は `.mfrac` (FractureLibrary) の中身を正とし、ここの pieceCount 等を直接は見ない。 hash 対象: broken / detachedCount は割れたかどうかを表す sim 状態

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `fractureAsset` | `AssetID` | `{}` | `AssetRef` | 破片資産。.mfrac (spec §4.2) |
| `pieceCount` | `int32_t` | `16` | 要素ごとに補助関数・マクロで登録 | 焼き直しの目安値 (2..256) |
| `seed` | `uint32_t` | `1` | `UInt32` | 分割 seed。焼き直しの分割 seed |
| `openMeshMode` | `int32_t` | `0` | `Int32` | 0=拒否 1=ボクセル化を許容 (焼き直しにだけ効く) |
| `voxelResolution` | `int32_t` | `32` | 要素ごとに補助関数・マクロで登録 | ボクセルの最長辺セル数 (焼き直しにだけ効く)。Inspector の選べる範囲は 16..72 (bench.md 参照)。クランプ自体は FractureVoxel.h の 16..256 のまま |
| `innerMaterial` | `AssetID` | `{}` | `AssetRef` | 断面マテリアル。断面 (_cap) のマテリアル。null = ルートのもの |
| `strength` | `float` | `70.0f` | 要素ごとに補助関数・マクロで登録 | 接着の基準強度 [N]。既定値の根拠は plans/m80-destruction/bench.md (質量が変われば範囲も変わるので調整すること) |
| `afterBreak` | `int32_t` | `0` | 要素ごとに補助関数・マクロで登録 | 割れた後の挙動 0..5 (spec §4.1) |
| `afterBreakTicks` | `int32_t` | `300` | `Int32` | 挙動 1/2/3 の開始までの tick |
| `fadeTicks` | `int32_t` | `60` | `Int32` | 挙動 2/3 の長さ (tick) |
| `maxDebris` | `int32_t` | `64` | `Int32` | 挙動 5 の上限 (この Destructible だけの上限) |
| `broken` | `bool` | `false` | `Bool` ReadOnly | 割れた。一度でも割れたか。sim 状態 |
| `detachedCount` | `int32_t` | `0` | `Int32` ReadOnly | 分かれた塊の累計 (ReadOnly、sim 状態) |

### `FracturePieceComponent`

- 登録名 `FracturePiece`、TypeId 65、フラグ なし
- 参照するファイル（Grep）: `FractureBuilder`、`FractureSystem`、`RenderSystem`
- 登録箇所のコメント: M80f: 破片。root/index は生成時に固定 (資産との対応)。全欄 hash 対象

> Destructible の直子。1 個が `.mfrac` の破片 1 個に対応する。root と index は生成時に固定し 以後書き換えない (書き換えると資産との対応が壊れる)。全欄 hash 対象

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `root` | `EntityID` | `kNullEntity` | `EntityRef` ReadOnly | ルート。Destructible を持つルート |
| `index` | `int32_t` | `0` | `Int32` ReadOnly | 破片 index。.mfrac の破片 index |
| `brokenBonds` | `uint32_t` | `0` | `UInt32` ReadOnly | 隣接表の k 番目が切れていれば bit k |
| `damage` | `float` | `0.0f` | `Float` | 蓄積ダメージ。ApplyFractureDamage の蓄積 |
| `releaseTicks` | `int32_t` | `-1` | `Int32` | 分かれてからの tick (リーダーだけが進める。-1 = 未分離) |
| `phase` | `int32_t` | `0` | `Int32` ReadOnly | 段階。割れた後の段階 (0 通常 / 1 沈み・縮み中) |

## 5. 前提と落とし穴

- ★`PhysicsEnvironmentComponent` は「置いたかどうか」で数式を切り替える存在ゲート。既定値の重力を入れて置いても、置かないときとビット一致することは約束しない（-0.0f + 0.0f = +0.0f でビットが動く）。
- ★`CharacterControllerComponent` は `PhysicsEnvironmentComponent` の重力に従わない。接地判定が Y 軸前提のため（ヘッダのコメント）。
- スリープの判定は整数の Tick カウンタで行う。秒を float で積み上げると加算順で結果が割れるため。
- 多くの物理コンポーネントは「無ければ何もしない」opt-in である。既存シーンの挙動は、置かない限り変わらない。

## 6. 関連

- [Components.md](Components.md) — 索引、登録順、フラグ
- [README.md](README.md) — ECS 全体
- [Engine/Engine/Physics](../../Engine/Physics/README.md)
