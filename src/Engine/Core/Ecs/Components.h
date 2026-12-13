#pragma once
#include <DirectXMath.h>
#include <limits>

#include "Engine/Core/Ecs/ComponentRegistry.h"
#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Core/Util/WaveMath.h"

namespace mye {

// 組み込みコンポーネント。
// 規約:
//   - trivially copyable な POD であること (ECS カラムは memcpy 移動)
//   - 全メンバを宣言時初期化する (spec 11.2 規則 3)
//   - DirectXMath のアライン付き型 (XMMATRIX/XMVECTOR) は格納禁止 — XMFLOAT* を使う

struct NameComponent {
    char value[64] = {};
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

struct LocalTransform {
    DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f }; // クォータニオン (x,y,z,w)
    DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// TransformSystem が毎 tick 再計算する派生値 (シリアライズ対象外)
struct WorldMatrixComponent {
    DirectX::XMFLOAT4X4 value = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// 親子関係 (engine_spec.md 4.4)。書き換えは World::SetParent 経由のみ
// (直接編集すると子リスト/深度の整合が壊れる)。depth は TransformSystem の再構築で更新される
struct HierarchyComponent {
    EntityID parent = kNullEntity;
    EntityID firstChild = kNullEntity;
    EntityID nextSibling = kNullEntity;
    uint32_t depth = 0;
    uint32_t pad = 0; // 明示パディング (ハッシュ対象になるため未初期化バイトを残さない)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

struct MeshRendererComponent {
    AssetID mesh = {};
    AssetID material = {};
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

struct CameraComponent {
    float fovYDeg = 60.0f;
    float nearZ = 0.1f;
    float farZ = 1000.0f;
    bool isPrimary = true;
    bool orthographic = false; // true: 正射影 (視野角は無視)。2D 横スクロール用
    float orthoSize = 5.0f;    // 正射影の半高 (ワールド単位)。半幅は orthoSize × アスペクト比
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// LightComponent::type の番号。フィールドは int32_t のまま (シーン JSON と .rep に整数で載るので値は変えない)
namespace lighttype {
inline constexpr int32_t kDirectional = 0; // 平行光
inline constexpr int32_t kPoint = 1;       // 点光源
inline constexpr int32_t kSpot = 2;        // スポット
inline constexpr int32_t kCount = 3;
} // namespace lighttype

// ライト (spec 6.2)。向きはエンティティの前方 (+Z)、位置はワールド行列から取る。
// type は lighttype:: の番号
struct LightComponent {
    DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
    float intensity = 1.0f;
    DirectX::XMFLOAT3 ambient = { 0.15f, 0.16f, 0.18f };
    int32_t type = lighttype::kDirectional;
    float range = 15.0f;        // Point/Spot: 減衰半径
    float spotInnerDeg = 25.0f; // Spot: フル強度の内角 (度)
    float spotOuterDeg = 35.0f; // Spot: 減衰端の外角 (度)
    // M54b: 影を落とすか。
    // 対象は**局所ライト (点/スポット)** — 平行光の影は既存の CSM が常に担当する。
    bool castShadow = false;
    // 完成したゲーム用光の水平安全半径。0 は通常照明 (敵に影響しない)。
    float safeRadius = 0.0f;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// シーンファイル上の永続 ID (engine_spec.md 8.3 の差分適用で使用)。
// 保存時に未割り当てなら Scene の nextFileId から採番される
struct FileIdComponent {
    uint64_t value = 0;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// パーティクルエミッタ定義 (engine_spec.md 7 章)。
// CPU / GPU 両バックエンドが同じこのデータを解釈する (spec 7.1)。
// ランタイム状態 (プール/乱数ストリーム/放出累積) はバックエンド側が
// EntityID で管理し、このコンポーネントは純粋な定義データ + シード
struct ParticleEmitterComponent {
    // ---- Emission ----
    float rate = 200.0f;   // 個/秒
    int32_t shape = 2;     // 0=point 1=sphere 2=cone 3=box
    float shapeRadius = 0.15f;
    float coneAngleDeg = 20.0f;
    DirectX::XMFLOAT3 boxExtents = { 0.5f, 0.5f, 0.5f };
    // ---- 初期値 (範囲) ----
    float lifetimeMin = 1.2f;
    float lifetimeMax = 2.2f;
    float speedMin = 2.0f;
    float speedMax = 3.5f;
    float sizeMin = 0.10f;
    float sizeMax = 0.22f;
    DirectX::XMFLOAT4 colorBegin = { 1.0f, 0.85f, 0.35f, 1.0f };
    DirectX::XMFLOAT4 colorEnd = { 1.0f, 0.15f, 0.02f, 0.0f };
    float sizeEndScale = 0.25f; // 寿命終端でのサイズ倍率 (線形)
    // ---- 力場 ----
    DirectX::XMFLOAT3 gravity = { 0.0f, 1.5f, 0.0f };
    DirectX::XMFLOAT3 wind = { 0.0f, 0.0f, 0.0f };
    float turbulence = 0.0f;
    // ---- 描画 ----
    // 2=distortion (M42d): 歪みバッファへ描き postfx で UV オフセット。強度は color のアルファで表現。
    // v1 制限: CPU バックエンド限定 (GPU は skip) / enablePostFx=false では描かれない
    int32_t blendMode = 0; // 0=additive 1=alpha 2=distortion
    // ---- 決定論 ----
    uint32_t seed = 12345; // エミッタ別 RNG ストリームのシード (spec 7.3)
    int32_t maxParticles = 100000;
    // ---- ライフサイクル (M32a: 末尾 append。既定 = 従来挙動と同一) ----
    bool playing = true;       // false=放出停止 (生存粒子は生きる)。age/emitAccum 凍結
    int32_t durationTicks = 0; // 放出ウィンドウ長 (tick)。0=無限
    bool looping = true;       // durationTicks>0 のときウィンドウ末で巻き戻し再放出
    int32_t burstCount = 0;    // ウィンドウ先頭 (age==0) の単発放出数
    // ---- 多点グラデーション (M32a: begin/end + opt-in 中間キー。T∈(0,1) で有効、0=無効) ----
    DirectX::XMFLOAT4 colorMid1 = { 1.0f, 1.0f, 1.0f, 1.0f };
    float colorMidT1 = 0.0f;
    DirectX::XMFLOAT4 colorMid2 = { 1.0f, 1.0f, 1.0f, 1.0f };
    float colorMidT2 = 0.0f;
    float sizeMidScale = 1.0f;
    float sizeMidT = 0.0f;
    // ---- テクスチャ / フリップブック (M32b) ----
    AssetID texture = {};  // 空=procedural ソフト円
    int32_t flipTilesX = 1;
    int32_t flipTilesY = 1;
    float flipCycles = 1.0f; // 寿命あたりのフリップブック周回数
    // ---- ソフトパーティクル (M32c) ----
    float softFadeDistance = 0.0f; // >0 で深度フェード
    // ---- 深度バッファ衝突 (M42e: 末尾 append。hash 対象フィールド追加 = golden 再記録済) ----
    // GPU バックエンド限定の見た目効果 (spec 7.5 の等価規約に例外明記)。CPU は素通し。
    // 深度は前フレームの描画結果 = 1 フレーム遅延 / 画面外・空ピクセルとは衝突しない
    bool depthCollision = false;   // true で GPU sim がシーン深度と衝突
    float collisionBounce = 0.4f; // 反発係数 (0..1)
    // ---- M61a: A群拡張の共有フィールド (末尾 append。既定 = 従来挙動とビット同一) ----
    // hash 対象フィールドの追加 = 既存 .rep のハッシュ値は変わる (毎回録り直しなので bump 無し、
    // M59a2 と同じ扱い)。sizeof が変わるので snapshot 版は v5 へ (descCache の Raw 書きが伸びる)
    float velocityInheritance = 0.0f; // ③ エミッタ移動速度を初速へ加算する係数 (0=off)
    int32_t simulationSpace = 0;      // ④ 0=ワールド 1=ローカル (実装は M61g)
    float prewarmTime = 0.0f;         // ⑤ >0 で開始時に事前シムする秒数 (M42追補 で GPU も先回しする)
    bool subframeEmission = false;     // ② true=放出を tick 内で等分散 (false=従来: tick 先頭一括)
    int32_t turbulenceMode = 0;       // ⑧ 0=渦 (従来) 1=カールノイズ (実装は M61d)
    float noiseFrequency = 1.0f;      // ⑧ ノイズ空間周波数 (turbulenceMode=1 のみ)
    float noiseSpeed = 0.5f;          // ⑧ ノイズ時間スクロール (turbulenceMode=1 のみ)
    int32_t emitFrom = 0;             // ⑦ 0=形状ごとの既定 1=体積 2=表面 (実装は M61b)
    // ---- M63a: B群 (描画表現力) の共有フィールド (末尾 append。既定では B 群を使わない経路とビット同一) ----
    // ★既定値でビット同一になる根拠は 2 段構え: ①回転/コマは Pcg32::Range(0,0) が厳密に +0.0f を
    //   返す ②そもそも ParticleUsesSpawnAttribs() が false のとき **1 draw も引かない**
    //   (引いてしまうと後続粒子の方向/位置/速度/寿命/サイズが全部ずれて golden が全部動く)
    float rotationMin = 0.0f;         // C1 初期回転角の範囲 [rad]
    float rotationMax = 0.0f;
    float rotationSpeedMin = 0.0f;    // C1 角速度の範囲 [rad/s]。rot = rot0 + rotVel * elapsed の閉形式
    float rotationSpeedMax = 0.0f;
    float stretchScale = 0.0f;        // C2 0=off。速度 1 あたり長軸を何倍伸ばすか (実装は M63b)
    float stretchMax = 4.0f;          // C2 長軸倍率の上限 (カリング拡張量もこれで決まる)
    float flipFps = 0.0f;             // C3 0=従来の flipCycles 送り / >0 で寿命に依らない固定 fps
    bool flipBlend = false;            // C3 true=隣り合うコマを frac で補間 (PS のサンプルが 2 回になる)
    bool flipRandomStart = false;      // C3 true=粒子ごとに開始コマをずらす (同 tick 湧きの同コマ解消)
    int32_t lightingMode = 0;         // C4 0=unlit (従来) 1=粒子単位 2=画素単位 (球面法線)
    float lightWrap = 0.5f;           // C4 ラップ拡散の回り込み量。0 で素の Lambert へ縮退
    float lightIntensity = 1.0f;      // C4 受光の倍率 (煙を白飛びさせずに馴染ませる調整代)
    bool lightReceiveShadow = true;   // C4 true=太陽の CSM 影を受ける (lightingMode=0 なら無視)
    float collisionThickness = 0.0f;  // C5 深度サーフェスの想定厚み。貫通判定 pen < size0 + これ
    float collisionFriction = 0.0f;   // C5 接線成分の減衰 (0=従来のビット同一な純反射)
    float collisionLifeLoss = 0.0f;   // C5 1 回の衝突で失う寿命の割合。1.0 = kill-on-collide
    bool collisionFloor = false;       // C5 true=解析床とも衝突する (画面外でも効く proxy。任意形状は不可)
    float collisionFloorY = 0.0f;     // C5 解析床の高さ
    // ---- M96k: かき乱しフィールドの流れに乗る (末尾 append。0 = 場を引かない = 従来とビット同一) ----
    // 加速度に fieldInfluence * (場の流れ - 粒子の速度) を足す。単位 1/s (場の流れへ寄せる速さ)。ローカル空間では無効
    float fieldInfluence = 0.0f;
    // ---- 実行時 (非登録=非ハッシュ・非シリアライズ。スクリプト/エディタが即時バーストを積む) ----
    int32_t pendingBurst = 0; // 次の Update で消費され 0 に戻る (常に tick 末ハッシュ前に 0)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// M59a2: Collider.materialOverrideBits のビット割当。材料 (.physmat.json) を割り当てたまま
// 特定プロパティだけ既存フィールドの値へ戻すための opt-out。材料プロパティを増やすときは
// 下へ append する — 値はシーン JSON に焼かれるので
// 既存ビットの再割当は不可
constexpr uint32_t kPhysMatOverrideFriction = 1u << 0;    // 摩擦は Collider.friction を使う
constexpr uint32_t kPhysMatOverrideRestitution = 1u << 1; // 反発は Rigidbody.restitution (静的は 0)
// M59f2: 転がり抵抗だけ材料から切り離す。★摩擦のビットは **μs と μd の両方**を覆う —
// Collider 側の格納庫が friction 1 本しかない以上、片方だけ既存フィールドへ戻す意味が無い。
// 転がり抵抗には既存フィールドが無いので、このビットは「0 = 従来値を使う」を意味する
constexpr uint32_t kPhysMatOverrideRolling = 1u << 2;

// 衝突形状 (M7 トリガー / M20 ソリッド / M28a 形状拡張)。判定は Physics/Shapes.cpp に統合。
// box はエンティティ回転を考慮する OBB (M28a)。無回転なら M20 の AABB 判定とビット同一。
// 球はスケールの最大成分で拡大、capsule はローカル Y 軸・radius は max(sx,sz) スケール。
// ColliderComponent::shape と ShapePose::shape (Shapes.h) の共通の番号。
// フィールドは int32_t のまま (シーン JSON と .rep に整数で載るので値は変えない)。
// ★PartBoundsComponent::shape は番号が**逆** — partboundsshape:: を使う
namespace collidershape {
inline constexpr int32_t kSphere = 0;
inline constexpr int32_t kBox = 1;     // OBB
inline constexpr int32_t kCapsule = 2; // ローカル Y 軸
inline constexpr int32_t kMesh = 3;    // 三角形メッシュ (静的専用、M41)
inline constexpr int32_t kTerrain = 4; // 地形ハイトフィールド (静的専用、M59i)
inline constexpr int32_t kConvex = 5;  // 凸包 (M60f、動的剛体でも使える)
// M94h: 2D 形状。meshAsset が `.shape2d.json` を指す。静的 = 押し出した多角形の三角形スープ (凹も可)、
// 動的 = その凸包 (凹は埋まる)。kEdge2D は静的専用で、線分ごとの薄い箱として解く
inline constexpr int32_t kPolygon2D = 6;
inline constexpr int32_t kEdge2D = 7;
inline constexpr int32_t kCount = 8;
} // namespace collidershape

struct ColliderComponent {
    // collidershape:: の番号。kMesh と kTerrain は meshAsset を共有する
    // (kMesh = メッシュ資産 / kTerrain = `.terrain.json`)。**自然な使い方は TerrainComponent と
    //  同じエンティティに置いて同じ地形を指すこと**
    int32_t shape = collidershape::kSphere;
    float radius = 0.5f; // sphere / capsule
    DirectX::XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f }; // box
    // M51 後続で int32→bool 化 + 既定をソリッドへ (旧データの 0/1 数値は FieldFromJson が受理)。
    // 1B 化で WorldHash のバイト列が変わるため golden は再記録済み。後続 3B はパディング
    // (ハッシュ/シリアライズはフィールド単位なので不算入)
    bool isTrigger = false;
    // ---- M28a 追加 (末尾 append = シーン/リプレイ互換維持) ----
    float height = 2.0f;   // capsule 全高 (両端の半球を含む)。線分半長 = max(0, height/2 − radius)
    float friction = 0.5f; // クーロン摩擦係数 (M28b のソルバで使用。ペアは sqrt(μa·μb))
    // ---- M36a 追加: 衝突レイヤー (hash 対象) ----
    int32_t layer = 0;          // 所属レイヤー 0..31 (名前は project_settings.json、sim は index のみ)
    uint32_t mask = 0xFFFFFFFFu; // 衝突相手レイヤーのビット集合。判定は双方向 (CanCollide)
    // shape=3 なら静的メッシュ資産、shape=4 なら `.terrain.json` (M59i)、shape=6 / 7 なら `.shape2d.json` (M94h)。空 = 従来形状
    AssetID meshAsset = {};
    // ---- M59a2 追加: 物理マテリアル (末尾 append = シーン/リプレイ互換維持) ----
    // 摩擦/反発の解決順は「overrideBits のビット → 既存フィールド / 材料割当あり → .physmat 値 /
    // 未割当 → 既存フィールド」(PhysicsSystem.h の SelectFriction/SelectRestitution が正本)。
    // 未割当なら従来と同じメモリを同じ経路で読む = 既存シーンはビット同一
    AssetID physMaterial = {};         // .physmat.json (PhysMatLibrary のキー。空 = 未割当)
    uint32_t materialOverrideBits = 0; // kPhysMatOverride* の集合 (立てたビットは材料より既存フィールドが勝つ)
    DirectX::XMFLOAT3 center = { 0, 0, 0 }; // オブジェクト原点からのローカル位置
    DirectX::XMFLOAT4 rotation = { 0, 0, 0, 1 }; // 基本形状のローカル姿勢
    // ---- M94a 追加: 一方通行 (末尾 append) ----
    // true の静的 / kinematic コライダーは、下から・横から来る物を通し、上から乗る物だけを受け止める
    // (接触法線の y が上向き、かつ相手の tick 開始時の最下点が天面付近以上のときだけ接触を作る)。
    // 両者とも oneWay なら通常の接触。isTrigger との併用では無視される
    bool oneWay = false;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// 有効/無効フラグ (M10)。**このコンポーネントが無ければ有効**。
// enabled==false で自身**と子孫すべて**を sim (スクリプト/衝突/物理/パーティクル) と描画から外す。
// ★**階層に伝播する** (M64b)。判定の実体と、自エンティティだけを見てはいけない理由は
//   IsEntityActive (Components.cpp)。
struct ActiveComponent {
    bool enabled = true;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- プレハブ (M13) ----
// インスタンスの **ルートのみ** に付く。元 .prefab.json をパスハッシュで指す
// (PrefabLibrary のキー = PrefabInstanceComponent.prefabHash)。
// **無ければプレハブインスタンスでない**。
// シリアライズ+ハッシュ対象だが、どのシステムにも参加しない純データタグ (sim 非影響)
struct PrefabInstanceComponent {
    uint64_t prefabHash = 0;
    // M48c: 入れ子インスタンスのルートが「外側ベースのどのエントリか」を指す localId。
    // 0 = 入れ子でない (シーンに直接配置)。**PrefabLink.localId とはドメインが違う** —
    // 入れ子ルートの PrefabLink は内側ベースのドメイン (常に 1) なので、外側での位置を
    // 記録する場所がここにしかない。詳細は Prefab.h の「ID ドメイン」節
    uint64_t outerLocalId = 0;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// インスタンス内の **全エンティティ** に付く。プレハブ内ローカル fileId (localId) を保持し、
// ベースとのオーバーライド diff / 伝播に使う。所属インスタンスのルートは親を上に辿り、
// 最初に PrefabInstanceComponent を持つ祖先 (= 自身含む)。rootFileId を持たないため、
// 複製 (CloneSubtree) しても壊れない (localId はそのまま流用でよい)。
// **入れ子 (M48c): localId は「自分が直接所属するインスタンスのベース」のドメインの値**。
// 内側インスタンスのメンバは内側ベースの番号を持ち、外側の連番では上書きされない
struct PrefabLinkComponent {
    uint64_t localId = 0;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- アニメーション (M14) ----
// AnimationClip (.anim.json) を再生する。**無ければ何もしない**。
// 時間は **tick カウント (int)** で持つ (float 秒累積は決定論違反リスク)。
// トラックの補間係数は整数キー位置の比なのでプラットフォーム非依存。serialize+hash 対象
struct AnimatorComponent {
    AssetID clip = {};       // AnimationClip アセット (AnimationLibrary のキー = パスハッシュ)
    int32_t timeTicks = 0;   // 現在の再生位置 (clip 内 tick)
    int32_t speed = 1;       // 1 update あたりに進める tick 数 (負で逆再生)
    bool loop = true;        // false=一度きり(末尾停止) true=ループ
    bool playing = true;     // false=停止
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- スケルタルスキニング (M18) ----
// スキン付き glTF メッシュ。ポーズ (ボーン行列) は描画専用のため **hash しない**
// (kComponentNoHash)。時刻は tick で保持し、
// RenderSystem がフレーム毎に SkinnedModel からサンプルしてボーンパレットを構築する。
//
// ---- クロスフェード (M18 追補) ----
// clip を書き換えると SkinningSystem が切り替えとして検出し、新しいクリップを頭から再生し直す。
// fadeTicks > 0 なら直前のクリップの姿勢から fadeTicks tick かけて溶かす (スクリプトは clip を
// 書くだけでよい)。一度きりのクリップ (警戒・ひるみ等) は loop = 0 で最後のコマに止める。
struct SkinnedMeshComponent {
    AssetID model = {};    // SkinnedModelLibrary のキー (glTF skin 由来)
    int32_t clip = 0;      // 再生クリップ index
    int32_t timeTicks = 0; // 再生位置 (tick、60Hz 前提でサンプル秒 = timeTicks/60)
    bool playing = true;   // false=停止
    bool loop = true;      // false=一度きり (末尾のコマで止める) true=ループ (M18 の挙動)
    int32_t fadeTicks = 0; // clip 切り替え時のクロスフェード長 (tick)。0=即時
    // ---- 以下は SkinningSystem の再生状態 (シーンに保存しない) ----
    // 前 tick までに観測した clip。clip と違えば切り替え。kClipUnobserved = まだ見ていない
    // (ロード / 生成直後の 1 回目を切り替えと誤認して、保存済みの timeTicks を潰さないため)
    int32_t observedClip = kClipUnobserved;
    int32_t fromClip = -1;     // フェード元のクリップ
    int32_t fromTimeTicks = 0; // フェード元の再生位置。★フェード中は進めない (凍らせて溶かす)
    int32_t fadeElapsed = 0;   // 経過 tick。重み = fadeElapsed / fadeTotal (整数の比)
    int32_t fadeTotal = 0;     // 開始時に確定したフェード長。0 = フェードしていない
    static constexpr int32_t kClipUnobserved = -2147483647 - 1;

    // ---- ポーズプログラム (M89a) ----
    // ポーズを決める純関数の入力一式。書くのは AnimatorController (と IK の解決段) だけで、
    // 描画・部位追従・ラグドールは SampleSkinnedLocals を通してこれを評価する。
    // フィールド登録しない = シーンに保存しない・Inspector に出ない。生バイトは snapshot に載る。
    // ★poseLayerCount = 0 は旧経路 (clip / timeTicks / クロスフェード)。その経路は 1 命令も変えない。
    // ★コントローラが駆動している間 (poseClaim が立っている tick) は clip への直書きを無視する
    //   (SkinningSystem が observedClip を clip に揃えるので、駆動を外した後にも遅れて効かない)。
    static constexpr int32_t kMaxPoseLayers = 8;
    static constexpr int32_t kPoseTimeQPerTick = 256; // timeQ の単位 = 1/256 tick
    static constexpr int32_t kPoseWeightOne = 65536;  // weightQ の合計はちょうどこの値 (Q16)
    struct PoseLayer {
        int32_t clip = -1;   // クリップ index。範囲外はバインドポーズ
        int32_t timeQ = 0;   // サンプル時刻 (1/256 tick)
        int32_t weightQ = 0; // 重み (Q16)。0 の層は評価しない
        // ---- 描画補間 (M89f) ----
        // 描画だけが prevTimeQ + stepQ * interpAlpha で引く (alpha = 1 は timeQ そのもの)。
        // sim・部位追従・ラグドールは読まない = ポーズの入力ではない (SamePoseInputs も見ない)。
        // stepQ は折り返す前の進み: ループの折り返しでは prevTimeQ + stepQ がクリップの末尾を越え、
        // サンプラのクランプで末尾のコマへ寄る (ループのクリップは末尾と先頭が同じ姿勢)
        int32_t prevTimeQ = 0; // 前 tick のこの層の時刻 (1/256 tick)
        int32_t stepQ = 0;     // この tick の進み (1/256 tick)。0 = 補間しない
        // ---- M95: ルートモーションの縦 ----
        int32_t rootMotionY = 0; // 1 = この層はルートの縦の動きも担う (ポーズから縦も抜く)。NoHash だが snapshot の生バイトには載る
    };
    int32_t poseLayerCount = 0; // 0 = 旧経路。1..kMaxPoseLayers = poseLayers の先頭から有効
    // その tick にコントローラがプログラムを書いた印。SkinningSystem が見て 0 に戻す
    // (立っていれば旧経路の時計を進めない。立っていなければ poseLayerCount を 0 に戻す)
    int32_t poseClaim = 0;
    PoseLayer poseLayers[kMaxPoseLayers] = {};
    // ---- ルートモーション (M89j) ----
    // poseRootJoint のジョイントの移動のうち水平分 (層ごとの「今の時刻 − クリップの先頭」を重みで混ぜたもの) を
    // ポーズから抜く (水平の移動はエンティティ側が速度で受け取る)。-1 = 抜かない
    int32_t poseRootJoint = -1;
    // ワールドの上 (0, 1, 0) を poseRootJoint の親空間 (= このメッシュのエンティティ空間) へ戻した単位ベクトル。
    // LocalTransform の連鎖の回転だけから求める (スケールは見ない)
    float poseRootUp[3] = { 0.0f, 1.0f, 0.0f };
    // ---- ルートモーションのヨー (M89k) ----
    // 1: poseRootJoint の回転のうち poseRootUp まわりのひねり (クリップの先頭からの変化、層ごとに重みで混ぜる) も
    // ポーズから抜く (向きはエンティティ側が回して受け取る)。0 = 抜かない (NavMeshAgent が向きを握っている等)
    int32_t poseRootYaw = 0;
    // ---- 2 ボーン IK (M89l) ----
    // TwoBoneIkSystem が毎 tick 書く (TwoBoneIKComponent が無い・ラグドール作動中は 0 本)。座標はこのエンティティの空間
    struct PoseIkChain {
        int32_t endJoint = -1;
        int32_t useRotation = 0;
        int32_t hasPole = 0;
        float weight = 0.0f;
        float target[3] = {};
        float rotation[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        float pole[3] = {};
    };
    static constexpr int kMaxPoseIkChains = 4;
    int32_t poseIkCount = 0; // poseIk の先頭から有効な本数。1 本以上なら局所行列の経路 (UsesLocalsPath) を通る
    PoseIkChain poseIk[kMaxPoseIkChains] = {};
    // 足の接地 (M89m): 鎖を解く前に、このジョイントのグローバル位置を poseIkPelvisOffset (このエンティティの空間) だけずらす。
    // -1 = ずらさない。FootIkSystem が毎 tick 書く
    int32_t poseIkPelvisJoint = -1;
    float poseIkPelvisOffset[3] = {};
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 剛体物理 (M20) ----
// 重力・速度で動く動的ボディ。**無ければ物理は関与しない**。
// ソリッドな ColliderComponent (isTrigger==0) が衝突面。位置は LocalTransform に書き戻される
// (ルート = ワールド位置前提)。velocity は sim 状態なので **hash 対象** (決定論的に積分される)。
// PhysicsSystem が TransformSystem 直前に積分 + 固定反復ソルバで貫通を解消する。
struct RigidbodyComponent {
    DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f }; // m/s (ワールド、ルート)
    float mass = 1.0f;             // >0。<=0 は 1 として扱う
    float linearDamping = 0.0f;    // 毎 tick の速度減衰率 (0=無、0.02≈2%/tick)
    float restitution = 0.0f;      // 反発係数 0..1 (接触ペアは min を採用)
    float gravityScale = 1.0f;     // 重力倍率 (0=無重力)
    bool isKinematic = false;       // true=物理で動かさない (スクリプト制御。他はブロックする)
    // ---- M28b 追加 (末尾 append = シーン互換維持)。回転剛体 ----
    DirectX::XMFLOAT3 angularVelocity = { 0.0f, 0.0f, 0.0f }; // rad/s (ワールド)。sim 状態 = hash 対象
    float angularDamping = 0.05f;  // 毎 tick の角速度減衰率 (スタック静止安定の柱の 1 つ)
    // true = 回転積分・角応答をしない (並進のみ)。旧シーンの int の 0/1 数値は
    // isTrigger と同じ FieldFromJson のシムが受理する
    bool freezeRotation = false;
    // ---- M59a2 追加: 密度→質量導出 (opt-in、末尾 append = シーン互換維持) ----
    // true かつ コライダーに材料割当済みなら 質量 = 材料密度 × ワールドスケール済み形状体積
    // (PhysicsSystem.h の ResolveBodyMass が正本。ソルバと ABI の AddForce/AddImpulse/AddTorque
    // が同じ関数を通る = 質量は常に一義)。材料なし / コライダーなし / mesh 形状は mass へ
    // フォールバック (= 従来値)。ON 中も mass フィールドは保存され OFF で復帰する
    bool useDensity = false;
    // ---- M59f1 追加 (末尾 append) ----
    // ジャイロ項 ω×Iω を積むか。**既定 off = 既存シーンとビット同一** (存在ゲートと同じ理屈で、
    // 「入れた = 新しい運動方程式に opt-in した」と読む)。慣性主軸の値が全て等しい形状 (球) では
    // 数学的に効かないので、効くのは箱・カプセル・スケールで歪めた球だけ。
    // ★陽的に積むと必ず発散するので実装は**陰的 (Newton 反復 kGyroIterations 回)**。
    bool gyroscopic = false;
    // 質量中心のローカルオフセット (m、エンティティのローカル空間 = ワールドスケール適用前)。
    // 既定 (0,0,0) = 形状原点が質量中心 (従来どおり)。**非ゼロのときだけ**別経路へ分岐する
    // (値ゲートではなく分岐ゲート — `p + 0.0f` は -0.0f を +0.0f に化けさせるため、
    //  「0 を足しても同じ」に依存してはいけない。決定台帳 1 と同じ理由)。
    // ★慣性テンソルは**この質量中心まわり**として扱う (Unity / PhysX と同じ規約)。形状から
    //   導いた対角慣性を平行軸で移し替えることはしない — 重心をずらす = 質量分布が形状と
    //   違うという宣言なので、移し替えには根拠が無い
    DirectX::XMFLOAT3 centerOfMass = { 0.0f, 0.0f, 0.0f };
    // ---- M59h 追加: スリープ状態 (末尾 append) ----
    // **状態を Rigidbody に置くのが肝** — hash / JSON / SimSnapshot / DLL 移行が
    // フィールド表の既存機構で自動的に被覆される (専用の節を足さずに済む)。
    // ★入眠時に velocity / angularVelocity を**厳密に 0.0f** へ書く: 眠っているあいだ
    //   ワールドハッシュが完全に静止し、残留ビットが構成差を運ぶ余地も消える。
    // ★sleepTicks は閾値でクランプする — 眠っているあいだ増え続けると
    //   「ハッシュが動かない」という上の性質そのものが壊れる
    int32_t sleepTicks = 0;
    bool isSleeping = false;
    // ---- M59j 追加: 連続衝突判定 (CCD、末尾 append) ----
    // true にしたボディだけが、1 サブステップの移動量が自分の外接球半径を超えるときに
    // 掃引されて最初に触れる位置で止まる。**既定 off = 既存シーンとビット同一**
    // (存在ゲートではなくフィールドゲートだが、off のあいだは掃引パスが
    //  ボディ 1 個ぶんの bool 読みで抜けるので fp 演算がゼロという点は同じ)。
    // ★これは「速いときだけ」効く保険であって、通常の接触解決を置き換えるものではない。
    //   止まった直後は速度が落ちて掃引の起動しきい値を外れ、以降は通常の離散ソルバが
    //   摩擦も反発もスタックも面倒を見る (PhysicsSystem.cpp の CCD 節が正本)
    bool ccd = false;
    // ---- M60e 追加: 複合コライダー (末尾 append) ----
    // true にすると、**Rigidbody を持たない子孫の Collider を自分の形状として集約**する
    // (既定 false のあいだ、それらは従来どおり独立した静的コライダーとして収集される —
    //  挙動が変わるので既定 off は必須)。集約先は「最も近い Rigidbody 祖先」で、
    // AeroSurface (M59d) の探索と同じ規約。
    // ★質量中心と慣性は複合形状から導く (体積加重の重心 + 平行軸で合成した **3x3 フル
    //   テンソル**)。M59f1 の「形状から導いた対角慣性を移し替えない」は**単一形状の話** —
    //   複合では質量分布が実際に分かっているので移し替えが正当。意図的な非対称。
    // ★`centerOfMass` を明示指定していればそちらが勝つ (既存規約を壊さない)。
    // ★v1 の制限: 密度からの質量導出は**親自身の形状しか見ない** (複合の質量は
    //   `mass` で与える)。材料・レイヤーも body 単位で、親の Collider が無ければ
    //   最初の子から採る。ジャイロ項は複合では効かない (フルテンソルを要求するため)
    bool compoundColliders = false;
    // ---- M94a 追加: 平面拘束 (末尾 append) ----
    // true で XY 平面の 2D 剛体として拘束する。z 位置は tick 開始時の値で固定、z 速度と X/Y 軸回りの
    // 角速度・姿勢は厳密に 0.0f。**異なる z の物同士は当たらない** (3D ソルバのままなので、
    // z が接触距離より離れた plane2D 剛体は触れない)。既定 off = 既存シーンとビット同一。
    // 拘束の置き場と手順は PhysicsSystem.cpp の plane2D 節が正本
    bool plane2D = false;
    // ---- M95: ルートモーションの縦 ----
    bool useVerticalInput = false; // true の tick は物理が重力積分の代わりに verticalInput を縦速度に使い、使ったら false に戻す
    float verticalInput = 0.0f;    // m/s。ルートモーションの縦 (rootMotionY) が毎 tick 書く
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- ゲーム内 UI (M21) ----
// スクリーン空間の UI 要素の**見た目**。**無ければ何も描かない** (opt-in)。描画専用なので
// **kComponentNoHash** (ワールドハッシュ非対象)。
// ただしシリアライズはされる (シーンに UI を保存できる)。
// ★M75a: 配置 (anchor / x / y / w / h / space) は **RectTransformComponent へ分離**した
//   (Unity の RectTransform + Image/Text/Button の分け方)。旧シーン (v3 以前) の値は
//   SceneSerializer がロード時に RectTransform へ変換する (uilayout::FromLegacyRect)。
//   押下判定はエンジンが持つ (UIInteraction、M70c) — ここは見た目だけ。
struct UIElementComponent {
    int32_t kind = 0;     // 0=panel/image, 1=text, 2=button
    DirectX::XMFLOAT4 color = { 1.0f, 1.0f, 1.0f, 1.0f }; // panel/button 背景色 or text 色
    AssetID texture = {}; // kind==0 の画像 (0=単色)
    float fontScale = 1.0f; // text/button ラベルのフォント倍率
    int32_t order = 0;    // 描画順 (小さいほど奥)。同値は entity.index 昇順
    char text[256] = {};  // kind 1/2 のテキスト/ラベル (UTF-8。M34 で日本語対応 + 256B 化)
    // ---- M35 拡張 (末尾 append、NoHash なので旧シーンは既定値ロードで互換) ----
    float fillAmount = 1.0f; // kind0 の塗り率 0..1 (HP バー。fillMode!=0 で有効)
    int32_t fillMode = 0;    // 0=off 1=水平(左→右) 2=垂直(下→上)
    DirectX::XMFLOAT4 sliceBorder = { 0, 0, 0, 0 }; // 9-slice 境界 px (l,t,r,b)。sliced!=0 で有効
    bool sliced = false;      // kind0 + texture 有りで 9-slice 描画
    bool focusable = false;   // パッドナビ候補 (状態はスクリプト側 — UINav.h 参照)
    bool focused = false;     // フォーカス枠の表示 (表示専用。スクリプトが書く)
    // ---- M51e 拡張 (末尾 append、NoHash なので旧シーンは既定値ロードで互換) ----
    bool clipChildren = false; // true で子孫要素を自矩形へシザークリップ (自分自身は切らない)
    int32_t align = 0;        // kind1(text) の矩形内整列 (9-grid 0..8)。ボタンラベルは中央固定
    int32_t wrap = 0;         // kind1(text) の文字単位折返し (幅 w で折る、日本語前提)。0=off
    // ---- ワールド追従 UI 拡張 (末尾 append、NoHash = 旧シーン互換・リプレイ不変) ----
    // 追従自体は**エンティティ構成による完全自動判定** (UILayout.h 冒頭): UI 専用でない
    // オブジェクト (メッシュ/コライダー等を持つ) に付いた UIElement はそのオブジェクトの
    // ワールド位置の射影点が基準になる。以下はその追従要素にだけ効くオプション
    bool distanceScale = false; // 距離で縮む (distanceRef の距離で等倍。子にも伝播)
    float distanceRef = 5.0f;   // 等倍になるカメラ距離 (m)。<=0 は 1m 扱い
    bool clampToScreen = false; // 画面端クランプ (ON: 背面も方向反転で端に貼る / OFF: 背面は非表示)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- RectTransform (M75a) ----
// UI 要素の配置。Unity の RectTransform と同じ語彙 (anchorMin/anchorMax/pivot/anchoredPosition/
// sizeDelta) で、**座標系だけ左上原点・y 下向き** (Unity は y 上向き)。anchor (0,0) = 親の左上、
// (1,1) = 右下。rotation の正は画面上で時計回り (y 下向きの帰結。Unity と逆)。
//   幅  w  = 親幅 * (anchorMax.x - anchorMin.x) + sizeDelta.x
//   左端 x = 親左 + 親幅 * anchorMin.x + anchoredPosition.x - pivot.x * sizeDelta.x
// (Unity の offsetMin = anchoredPosition - sizeDelta*pivot と同じ式。UILayout.cpp が正本)
// anchorMin == anchorMax なら固定サイズ、離せば親に追従して伸びる (ストレッチ)。
// 描画専用データなので **kComponentNoHash** (UIElement と同じ)。UI 専用オブジェクトの
// 判定 (uilayout::IsUiOnlyEntity) には **kComponentUiAux** で載せる。
// ★既定値は**旧 UIElement の既定 (左上アンカー・pivot 0・160x40) と同値**にしてある —
//   RectTransform を持たない UIElement (スクリプトが AddComponent だけした等) は既定の
//   RectTransform 相当で解決するので、M75a 以前のスクリプトの見た目が変わらない。
//   エディタの Create > UI は Unity 風 (中央アンカー・pivot 0.5) を明示的に書く。
// ★sim レーン (ヒットテスト) からも読まれるが、UIElement と同じ「authored な NoHash 入力」
//   のクラス。スクリプトから書く口は SetUIRect / SetUILayout / SetRectTransform (write-only)
struct RectTransformComponent {
    DirectX::XMFLOAT2 anchorMin = { 0.0f, 0.0f };        // 親矩形の 0..1 (左上 = 0,0)
    DirectX::XMFLOAT2 anchorMax = { 0.0f, 0.0f };
    DirectX::XMFLOAT2 pivot = { 0.0f, 0.0f };            // 自矩形の 0..1。回転/スケールの中心
    DirectX::XMFLOAT2 anchoredPosition = { 0.0f, 0.0f }; // アンカー基準点 → pivot のオフセット
    DirectX::XMFLOAT2 sizeDelta = { 160.0f, 40.0f };     // アンカー矩形からのサイズ差 (一致アンカーでは実寸)
    float rotation = 0.0f;                               // Z 回転 (度)。正 = 時計回り
    DirectX::XMFLOAT2 scale = { 1.0f, 1.0f };            // pivot 中心のスケール
    // 基準矩形: 0 = 最寄りの UI 祖先 (RectTransform / UIElement 持ち) の矩形。無ければキャンバス
    //           1 = 常にキャンバス (旧 space=0 の「親の下にいても画面基準」に相当)
    int32_t basis = 0;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Canvas (M75c) ----
// Unity の Canvas (Screen Space - Overlay) + Canvas Scaler (Scale With Screen Size) を 1 つにしたもの。
// 子孫の UI 要素はこのキャンバスの座標系 (キャンバス単位) で解け、描画/ヒットテストは
// **sortOrder が第 1 キー** (次に UIElement.order、最後に entity.index)。
// **Canvas の無い UI は暗黙の既定キャンバス** (project_settings の ui.referenceW/H + Expand) に
// 属する = M75c 以前のシーンは 1 ビットも変わらない。
// ★ConstantPixelSize は作らない (キャンバス寸法が画素数の関数になり、sim のヒットテストが
//   ウィンドウの画素数に依存する)。World Space も作らない (既存のワールド追従 UI が代わる)。
// ★入れ子は非対応: 最寄りの Canvas 祖先が勝ち、その上の階層とは座標系もクリップも切れる。
//   Canvas を持つ要素自身の矩形は RectTransform に依らず常にキャンバス全面。
// 描画専用データ (kComponentNoHash + kComponentUiAux)。壊れれば hovered/pressed で表面化する
// (UIElement / RectTransform と同じ「authored な NoHash 入力」のクラス)
struct UICanvasComponent {
    int32_t referenceW = 0; // 基準解像度。<= 0 = project_settings の ui.referenceW/H に従う
    int32_t referenceH = 0;
    int32_t scaleMode = 0;  // 0 = Expand (min) / 1 = Shrink (max) / 2 = Match Width Or Height
    float match = 0.0f;     // scaleMode 2 の比重。0 = 幅に合わせる / 1 = 高さに合わせる
    int32_t sortOrder = 0;  // 大きいほど手前。既定キャンバスは 0
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Layout Group (M75e) ----
// Unity の HorizontalLayoutGroup / VerticalLayoutGroup / GridLayoutGroup を kind で 1 つにしたもの。
// **直属の子** (Active・RectTransform か UIElement を持つ・basis=0・ignoreLayout でない・Canvas でない) を
// Hierarchy の兄弟順に並べる。子の RectTransform には**書き込まない** — uilayout::Resolve が子の矩形を
// 解くときに配置結果を使う (UILayoutGroup.h)。並べられた子の anchor と位置は効かず、サイズは
// Group が制御する軸だけ無視される (Unity と同じ意味論)。
// 描画専用データ (kComponentNoHash + kComponentUiAux)。壊れれば hovered/pressed で表面化する
// (UIElement / RectTransform と同じ「authored な NoHash 入力」のクラス)
struct UILayoutGroupComponent {
    int32_t kind = 0; // 0 = 水平 / 1 = 垂直 / 2 = グリッド
    DirectX::XMFLOAT4 padding = { 0.0f, 0.0f, 0.0f, 0.0f }; // 内側の余白 (左, 上, 右, 下)。sliceBorder と同じ並び
    DirectX::XMFLOAT2 spacing = { 0.0f, 0.0f }; // 子の間隔。水平は x、垂直は y、グリッドは両方
    int32_t childAlignment = 0; // 9-grid 0..8 (0 = 左上。Unity の TextAnchor と同じ並び)
    // ---- 水平 / 垂直 ----
    // 既定は Unity で Add Component したときと同じ (Control Child Size は off、Force Expand は on)
    bool controlChildWidth = false;  // 子の幅を Group が決める (false = 子の sizeDelta のまま)
    bool controlChildHeight = false;
    bool forceExpandWidth = true;   // 余りを子へ配る (子の flexible を最低 1 にする)
    bool forceExpandHeight = true;
    bool reverseArrangement = false; // 兄弟順の逆に並べる
    // ---- グリッド ----
    DirectX::XMFLOAT2 cellSize = { 100.0f, 100.0f };
    int32_t startCorner = 0;     // 0 = 左上 / 1 = 右上 / 2 = 左下 / 3 = 右下
    int32_t startAxis = 0;       // 0 = 横に埋める / 1 = 縦に埋める
    int32_t constraint = 0;      // 0 = 幅に合わせる / 1 = 列数を固定 / 2 = 行数を固定
    int32_t constraintCount = 2; // 固定する列数 / 行数 (1 未満は 1)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Layout Element (M75e) ----
// Unity の LayoutElement。親の Layout Group / 自分の ContentSizeFitter が読む大きさの希望を上書きする。
// **負の値 = 未指定** (テキストの計測値や Group の集計に任せる)。提供者 (テキスト / Group は優先度 0、
// これは layoutPriority) のうち最高優先度が勝ち、同じ優先度なら大きい値
struct UILayoutElementComponent {
    bool ignoreLayout = false; // 親の Layout Group に並べられない (自分の RectTransform で置く)
    float minWidth = -1.0f;
    float minHeight = -1.0f;
    float preferredWidth = -1.0f;
    float preferredHeight = -1.0f;
    float flexibleWidth = -1.0f;
    float flexibleHeight = -1.0f;
    int32_t layoutPriority = 1;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Content Size Fitter (M75e) ----
// Unity の ContentSizeFitter。自分の大きさを中身 (テキストの計測値 / Group の集計 / LayoutElement) に
// 合わせる。anchoredPosition は pivot の位置なので、pivot を中心に伸び縮みする。
// 親の Layout Group がその軸を制御しているときは Group が勝つ
struct UIContentSizeFitterComponent {
    int32_t horizontalFit = 0; // 0 = 制約なし / 1 = 最小サイズ / 2 = 推奨サイズ
    int32_t verticalFit = 0;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Selectable (M75f) ----
// Unity の Selectable (Interactable / Transition / Navigation / Target Graphic)。Toggle / Slider (と M75g〜h の
// ウィジェット) の共通部分で、単独で付ければ「押せる・選べる・状態で色が変わる」要素になる。
// ★押下は**祖先へ泡立つ**: 子の画像や文字の上で押しても、最寄りのウィジェット (Selectable / Toggle /
//   Slider を持つノード) が hovered / pressed / clicked を受ける (uiwidgets::BubbleTarget)。
//   Selectable の無い旧来のボタン (UIElement kind 2) は従来どおり自分で受け、ハイライトもハードコードのまま。
// ★見た目 (Transition) は描画だけが読む。色は Unity の ColorBlock と同じく targetGraphic の color に**掛ける**。
//   fadeDuration は無い (状態が変わった描画フレームで切り替わる)。Animation 遷移も無い。
// 描画 / ヒット / ナビの入力なので NoHash + UiAux (UIElement / RectTransform と同じ「authored な NoHash 入力」
// のクラス)。壊れれば hovered / focused と Toggle / Slider の値 (ハッシュ対象) で表面化する
struct UISelectableComponent {
    bool interactable = true; // false = 押下を吸うが pressed / clicked / フォーカスを立てない (disabledColor で描く)
    int32_t transition = 1;   // 0 = なし / 1 = 色 (Color Tint) / 2 = 画像の差し替え (Sprite Swap)
    // Unity の ColorBlock.defaultColorBlock と同じ既定値 (245 / 200 / 128 を 255 で割った値)
    DirectX::XMFLOAT4 normalColor = { 1.0f, 1.0f, 1.0f, 1.0f };
    DirectX::XMFLOAT4 highlightedColor = { 0.9607843f, 0.9607843f, 0.9607843f, 1.0f };
    DirectX::XMFLOAT4 pressedColor = { 0.7843137f, 0.7843137f, 0.7843137f, 1.0f };
    DirectX::XMFLOAT4 selectedColor = { 0.9607843f, 0.9607843f, 0.9607843f, 1.0f };
    DirectX::XMFLOAT4 disabledColor = { 0.7843137f, 0.7843137f, 0.7843137f, 0.5019608f };
    float colorMultiplier = 1.0f; // 状態色に掛ける倍率 (Unity と同じ 1..5)
    // Sprite Swap。0 = その状態でも元のテクスチャのまま (Normal は targetGraphic 自身の texture)
    AssetID highlightedSprite = {};
    AssetID pressedSprite = {};
    AssetID selectedSprite = {};
    AssetID disabledSprite = {};
    // Unity の Navigation.Mode と同じ値 (ビット: 1 = 左右 / 2 = 上下)。0 = なし (フォーカス候補にならない)
    // 1 = 左右だけ自動 / 2 = 上下だけ自動 / 3 = 自動 / 4 = 明示 (selectOn* の参照先へ)
    int32_t navigationMode = 3;
    EntityID selectOnUp = kNullEntity;
    EntityID selectOnDown = kNullEntity;
    EntityID selectOnLeft = kNullEntity;
    EntityID selectOnRight = kNullEntity;
    // 色 / 画像を当てる UIElement。null = 自分の UIElement (無ければ見た目は変わらない)
    EntityID targetGraphic = kNullEntity;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Toggle (M75f) ----
// Unity の Toggle。クリック (Submit を含む) で isOn が反転する。graphic (チェックマーク) は isOn == 0 の間
// 描かれない (Unity の CrossFadeAlpha 0 相当。ヒットテストには残るが、押下は Toggle へ泡立つ)。
// group が UIToggleGroup を持つエンティティを指せば、同じ group の Toggle のうち 1 つだけが on になる。
// ★**ハッシュ対象** (NoHash を付けない) — isOn は sim が書く状態。値が変わった tick は
//   UIInteractionState.changed に自分が立つ
struct UIToggleComponent {
    bool isOn = true;
    EntityID graphic = kNullEntity; // isOn の間だけ描く UIElement (チェックマーク)
    EntityID group = kNullEntity;   // UIToggleGroup を持つエンティティ (null = 単独)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Slider (M75f) ----
// Unity の Slider。fillRect / handleRect の**アンカーを value から導く** (Unity は書き込むが、ここでは
// Layout Group と同じく書かない — uilayout::Resolve が解くときに uiwidgets::SliderDrivenTransform を通す)。
// 押した点へ値が飛び、押したままのドラッグで追従する (ハンドルの上で押したときは掴んだ位置を保つ)。
// フォーカス中は向きの軸の UINav* で値を 1 段 (wholeNumbers なら 1、それ以外は範囲の 1/10) 動かす。
// ★**ハッシュ対象** — value と dragOffset は sim が書く状態
struct UISliderComponent {
    EntityID fillRect = kNullEntity;   // 塗り。親 (Fill Area) の中でアンカーが 0..value に張られる
    EntityID handleRect = kNullEntity; // つまみ。親 (Handle Slide Area) の中でアンカーが value の位置に来る
    int32_t direction = 0; // 0 = 左→右 / 1 = 右→左 / 2 = 下→上 / 3 = 上→下 (Unity と同じ並び)
    float minValue = 0.0f;
    float maxValue = 1.0f;
    bool wholeNumbers = false; // 値を整数に丸める (偶数丸め = Unity の Mathf.Round と同じ)
    float value = 0.0f;
    // ハンドルを掴んだ点とハンドルの pivot の差 (キャンバス単位。Unity の m_Offset)。押下の tick に書き、
    // ドラッグ中はこの分だけずらして値を解く = 掴んだ瞬間にハンドルが飛ばない。Inspector には出さない
    DirectX::XMFLOAT2 dragOffset = { 0.0f, 0.0f };
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Toggle Group (M75f) ----
// Unity の ToggleGroup。UIToggle.group がこれを持つエンティティを指す。allowSwitchOff == 0 のとき、
// on の Toggle をクリックしても (群に他の on が無ければ) off にならない。
// ★Unity の EnsureValidState (有効化時に「どれも on でなければ先頭を on」) は**無い** — tick ごとに
//   正規化するとエディタで作者が書いた値を勝手に書き換えるため。整えるのはクリックされたときだけ。
// 群の規則の入力なので NoHash + UiAux (結果の isOn はハッシュ対象)
struct UIToggleGroupComponent {
    bool allowSwitchOff = false;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Scrollbar (M75g) ----
// Unity の Scrollbar。handleRect の**アンカーを value と size から導く** (Slider と同じく書き込まない —
// uilayout::Resolve が uiwidgets::WidgetDrivenTransform を通す)。つまみを掴めば掴んだ位置を保って追従し、
// 溝を押せばつまみの中心が押した点へ飛ぶ (Unity の ClickRepeat が毎フレーム UpdateDrag するのと同じ結果)。
// ScrollRect に繋がっている間は value / size を ScrollRect が毎 tick 書き、操作された value を ScrollRect が読む。
// ★**ハッシュ対象** — value / size / dragOffset は sim が書く状態
struct UIScrollbarComponent {
    EntityID handleRect = kNullEntity; // つまみ。親 (Sliding Area) の中でアンカーが value と size から決まる
    int32_t direction = 0; // 0 = 左→右 / 1 = 右→左 / 2 = 下→上 / 3 = 上→下 (Slider と同じ並び)
    // 0..1。ScrollRect が Elastic で引っ張っている間は 0..1 を越えうる (Unity と同じ。見た目は 0..1 に切る)
    float value = 0.0f;
    float size = 0.2f;         // つまみの長さ (溝に対する比 0..1)
    int32_t numberOfSteps = 0; // 2 以上なら value をその段数に丸めて読む (0 / 1 = 連続)
    // つまみを掴んだ点とつまみの中心の差 (キャンバス単位。Unity の m_Offset)。Inspector には出さない
    DirectX::XMFLOAT2 dragOffset = { 0.0f, 0.0f };
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Scroll Rect (M75g) ----
// Unity の ScrollRect。content を viewport の中で動かす。ホイール / ドラッグ / スクロールバーで動き、
// Elastic は端を越えた分をバネで戻し、慣性 (inertia) は離した後も decelerationRate で減速しながら滑る。
// 時間は**固定 tick (1/60 秒)** で進める (Unity の unscaledDeltaTime の代わり) = 描画の速さに依らない。
// ★content の RectTransform には**書き込まない**: position (スクロール量) を足した位置で uilayout::Resolve が
//   解く (Slider / Layout Group と同じ「駆動しても保存値は変えない」形)。座標は y 下向き (position.y が増えると
//   中身が下へ動く = 上の方が見える)
// ★**ハッシュ対象** — position / velocity / ドラッグの状態は sim が書く
struct UIScrollRectComponent {
    EntityID content = kNullEntity;  // 動かす矩形
    EntityID viewport = kNullEntity; // 見える範囲。null = 自分の矩形 (Unity と同じ)
    bool horizontal = true;
    bool vertical = true;
    int32_t movementType = 1; // 0 = 制限なし / 1 = Elastic (端で戻る) / 2 = Clamped (端で止まる)。既定は Unity と同じ
    float elasticity = 0.1f;  // Elastic の戻りの時定数 (秒)
    bool inertia = true;
    float decelerationRate = 0.135f; // 1 秒あたりに残る速度の比 (0 = 即停止、1 = 減速なし)
    // ホイール 1 目盛りで動く量 (キャンバス単位)。★Unity は 1 目盛り = 1 単位 × scrollSensitivity (既定 1) で、
    //   実用には遅すぎるので既定を 40 にした
    float scrollSensitivity = 40.0f;
    EntityID horizontalScrollbar = kNullEntity;
    EntityID verticalScrollbar = kNullEntity;
    DirectX::XMFLOAT2 position = { 0.0f, 0.0f }; // content の anchoredPosition に足すスクロール量
    // ---- ここから Inspector に出さない状態 ----
    DirectX::XMFLOAT2 velocity = { 0.0f, 0.0f }; // 単位 / 秒
    bool dragging = false;
    DirectX::XMFLOAT2 pointerStart = { 0.0f, 0.0f }; // ドラッグを始めた点 (キャンバス単位)
    DirectX::XMFLOAT2 contentStart = { 0.0f, 0.0f }; // そのときの position
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Dropdown (M75g) ----
// Unity の Dropdown。押すと一覧 (templateRect) が開き、項目を押すと value が変わって閉じる。開いている間は
// 一覧の外の押下が全部「閉じる」になる (Unity の Blocker)。Cancel (Escape / パッド B) でも閉じる。
// 選択肢は**文字列の配列** (kDropdownMaxOptions 個まで、optionCount 個を使う)。一覧の項目は
// Create > UI > Dropdown が kDropdownMaxOptions 個を常設の子として作り、index >= optionCount の項目は
// uiwidgets::IsUiHidden で描画 / ヒット / ナビ / 自動レイアウトから外れる (tick の途中で物を生成しない)。
// 表題 (captionText) と項目のラベルの文字は描画の上書きで選択肢から引く (UIElement.text には書かない)。
// ★**ハッシュ対象** — value / expanded は sim が書く状態 (選択肢の文字列も一緒に畳まれる)
inline constexpr int kDropdownMaxOptions = 8;
struct UIDropdownComponent {
    EntityID templateRect = kNullEntity; // 開いたときに見せる一覧 (閉じている間は描かない・当たらない)
    EntityID captionText = kNullEntity;  // 選択中の選択肢を表示する UIElement (文字)
    int32_t value = 0;                   // 選択中の index
    bool expanded = false;
    int32_t optionCount = 3;
    char option0[64] = "Option A";
    char option1[64] = "Option B";
    char option2[64] = "Option C";
    char option3[64] = {};
    char option4[64] = {};
    char option5[64] = {};
    char option6[64] = {};
    char option7[64] = {};
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Dropdown Item (M75g) ----
// Dropdown の一覧の項目 1 つ (Unity の DropdownItem)。持ち主は最寄りの祖先の UIDropdown。
// label に選択肢 index の文字を、checkmark を value == index の間だけ描く (どちらも描画の上書き)。
// 押せるのは同じエンティティの UISelectable (Create > UI > Dropdown が付ける)。
// 見た目と規則の入力なので NoHash + UiAux
struct UIDropdownItemComponent {
    int32_t index = 0;
    EntityID label = kNullEntity;     // 選択肢の文字を描く UIElement
    EntityID checkmark = kNullEntity; // 選択中の印 (value == index の間だけ描く)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- Animator Controller (M22) ----
// ステートマシンでアニメーションクリップを切替・ブレンドする。**無ければ何もしない** (opt-in)。
// LocalTransform (ハッシュ対象) を駆動するので状態は決定論・**hash 対象** (kComponentNoHash を付けない)。
// 時刻は tick、ブレンド係数は transitionTick/duration の整数比 → プラットフォーム非依存。
// params は整数パラメータ (遷移条件が参照)。遷移中は transitionTo>=0。
// 骨クリップを持つステート (M89b) は部分木の SkinnedMesh へポーズプログラムを書く (AnimatorController.h)。
struct AnimatorControllerComponent {
    AssetID controller = {};         // .controller.json (ControllerLibrary のキー = パスハッシュ)
    int32_t currentState = 0;        // 現在の state index
    int32_t stateTimeTicks = 0;      // 現 state の再生位置 (tick)
    int32_t transitionTo = -1;       // 遷移中の目標 state (-1 = 遷移なし)
    int32_t transitionTick = 0;      // 遷移経過 tick
    int32_t transitionDuration = 0;  // 遷移全長 tick
    int32_t transitionToTime = 0;    // 遷移先 state の再生位置 (tick)
    // パラメータ (遷移条件が index で参照)。型はコントローラのアセットが宣言する (M89c: int / float / bool / trigger)。
    // float はビット列のまま入れる — 保存・ハッシュ・スナップショットが整数のまま扱えて、型を知らない経路でも値が変わらない
    static constexpr int kMaxParams = 16;
    int32_t params[kMaxParams] = {};
    // ---- M89d 追加 (末尾 append): ブレンドツリーのステートの再生位置 ----
    // 1 周 = 2^32 の位相。子のクリップは長さが違っても同じ位相で進む (歩きと走りの足がそろう)。
    // ブレンドツリーでないステートでは使わない (0 のまま)
    uint32_t statePhase = 0;        // 現 state の位相
    uint32_t transitionToPhase = 0; // 遷移先 state の位相
    // ---- M89h 追加 (末尾 append): アニメイベントの「ステートに入った tick」 ----
    // 1 = 現 state の時刻をまだ 1 度も進めていない。次の進みは位置 0 のイベントも含めて発火する ([0, new])。
    // 最初の tick と AnimatorPlay の即切り替えで 1、進めたら 0。遷移先の入りは transitionTick == 0 で分かるので使わない。
    // ★時刻だけからは決められない (ループが 0 ちょうどへ折り返した次の tick と、入った tick がどちらも 0 から進む)
    int32_t stateEntered = 1;
    // ---- M89j 追加 (末尾 append): ルートモーション (水平移動) ----
    // 骨クリップのルートジョイントの動きを、主 SkinnedMesh のモデルで tick ごとに測った速度 (ワールド)。
    // y はステートの rootMotionY の層があるときだけ (M95)、無ければ 0。
    // applyRootMotion に関わらず毎 tick 書く (スクリプトが自分で動かすときに読む)。骨を駆動していない tick は 0
    DirectX::XMFLOAT3 rootMotionVelocity = { 0.0f, 0.0f, 0.0f };
    // true: 上の速度でこのエンティティを動かし、駆動する SkinnedMesh のポーズからルートの水平移動を抜く。
    // 動かす先は NavMeshAgent (updatePosition が true の間は Nav が動かすので何もしない) → 非 kinematic の
    // Rigidbody の水平速度 → CharacterController.moveInput → LocalTransform.position の順で最初に当たったもの。
    // ★毎 tick 上書きする (骨を駆動しない tick は 0 を書く)。false へ戻しても最後に書いた moveInput / 速度は残る
    bool applyRootMotion = false;
    // ---- M89k 追加 (末尾 append): ルートモーションのヨー ----
    // この tick のルートジョイントの、上まわりの回転 (ワールド、Y 軸まわりだけの四元数 (0, sin, 0, cos))。
    // rootMotionVelocity と同じく毎 tick 書く。applyRootMotion なら LocalTransform.rotation へ掛ける
    // (NavMeshAgent が updateRotation で向きを握っている間は回さず、ポーズのひねりも抜かない)
    DirectX::XMFLOAT4 rootMotionDeltaRotation = { 0.0f, 0.0f, 0.0f, 1.0f };
    // ---- M95: ヒットストップ ----
    // > 0 の間、Animator は時刻・遷移・イベントを進めず 1 tick ごとに 1 減る (ルートモーションは 0)。hash 対象
    int32_t pauseTicks = 0;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 定常力 (M29a) ----
// Rigidbody へ毎 tick 力/トルクを加え続ける。**無ければ何もしない** (opt-in → 既存シーン不変)。
// Rigidbody の velocity (hash 対象) を決定論的に駆動する入力データなので **hash 対象**。
// Rigidbody 非所持・kinematic のエンティティでは無効。
struct ConstantForceComponent {
    DirectX::XMFLOAT3 force = { 0.0f, 0.0f, 0.0f };  // N。毎 tick v += F/m·dt
    DirectX::XMFLOAT3 torque = { 0.0f, 0.0f, 0.0f }; // N·m。毎 tick ω += I⁻¹·τ·dt (freezeRotation 中は無効)
    int32_t relative = 0; // 0=World 1=Local (エンティティのワールド姿勢で回転して適用)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 距離バネジョイント (M29a) ----
// 自エンティティと connectedEntity を自然長 restLength のばねで繋ぐ。**無ければ何もしない** (opt-in)。
// 速度レベルの単一インパルス (ステートレス = warm starting 不要) で、減衰は implicit
// (分母に組込) なので damping はいくら大きくても発散しない。剛性の安定目安:
// stiffness·dt²/mass < 4 (dt=1/60 → mass=1 で k < 14400)。
// どちらか一方が動的 Rigidbody なら機能する (もう一方は不動アンカー扱い)。hash 対象。
struct SpringJointComponent {
    EntityID connectedEntity = kNullEntity; // 接続先 (null = 何もしない)
    float restLength = 2.0f; // 自然長 (m)
    float stiffness = 50.0f; // ばね定数 k (N/m)
    float damping = 5.0f;    // 減衰係数 c (N·s/m)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- キャラクターコントローラ (M29b) ----
// カプセル形状のキネマティック移動体 (move-then-depenetrate + 接地判定)。**無ければ何もしない**
// (opt-in)。Rigidbody と両方持つ場合は Rigidbody が優先され CC は無効。カプセルは常にワールド
// Y 軸 (エンティティの回転は形状に影響しない)。LocalTransform (hash 対象) を駆動する sim
// 状態なので **hash 対象**。moveInput / jumpSpeed は決定論スクリプトが ABI で書く sim 入力。
// ソリッドな Collider (capsule) を併用すると剛体側からもブロック面として見える (推奨パターン。
// その場合 collider は tick 頭の位置で判定される = 1 tick 遅延は許容)。
// ★**カプセルは Transform のスケールを拾う** (dogfooding #5、M70d で明記)。
//   PhysicsSystem::SolveCharacters が radius / height に scale を掛けるので、見た目のために
//   本体へ scale [0.7, 1.8, 0.7] を入れると当たり判定も 1.8 倍に伸びる。
//   **本体は無スケールにして、見た目は子エンティティへ逃がすこと** —
//   VehicleComponent の「車体は無スケール」と同じ罠・同じ回避で、DemoContent.cpp の
//   車とプレイヤーはどちらもその形になっている。
struct CharacterControllerComponent {
    float radius = 0.3f;         // カプセル半径 (m)。★Transform の scale が掛かる
    float height = 1.8f;         // 全高 (両端の半球込み)。線分半長 = max(0, height/2 − radius)
    float slopeLimitDeg = 45.0f; // これ以下の傾斜の面を「接地」とみなす (面法線と Y の角度)
    float skinWidth = 0.02f;     // 接地プローブの探り距離
    float gravityScale = 1.0f;
    DirectX::XMFLOAT3 moveInput = { 0.0f, 0.0f, 0.0f }; // 水平移動速度 m/s (y 無視)。保持される
    DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f };  // y=重力積分状態、x/z=前 tick の実効速度
    float jumpSpeed = 0.0f; // >0 なら次 tick 接地時に vy=jumpSpeed (接地可否に関わらず消費)
    bool isGrounded = false; // 前 tick の接地判定 (読み取り専用)
    float stepOffset = 0.3f; // 接地中に登る段差の高さ (m)。実効値は x |scale.y| (height と同じ)。0 = 登らない。既定は Unity と同じ

    // ---- 2D モード (M94i)。plane2D が false のあいだは以下を一切読み書きしない (既存シーンとビット同一) ----
    // 床は kinematic Rigidbody の velocity で動かす (Transform を直接動かした床には乗れない)。
    // z は tick 開始時の値に固定され、異なる z の物とは当たらない。
    bool plane2D = false;      // ON: moveInput.z を無視して z を固定し、以下の機能を有効にする
    bool ignoreOneWay = false; // true の間は oneWay の床を無視する (下入力で降りる)
    float pushPower = 0.0f;    // > 0: 非 kinematic の plane2D 剛体を押すと velocity.x += pushPower x moveInput.x (質量で割らない単純則)
    int32_t wallContact = 0;   // 読み取り専用。壁に接している側 (押し出し法線が横向き): -1 左 / 0 無し / 1 右 / 2 両側
    int32_t ticksSinceGrounded = 0; // 読み取り専用。接地で 0、離地で +1、kMaxTicksSinceGrounded で飽和
    EntityID groundEntity = {};     // 読み取り専用。接地している床のエンティティ (無ければ無効 ID)
    DirectX::XMFLOAT3 groundVelocity = { 0.0f, 0.0f, 0.0f }; // 読み取り専用。床の Rigidbody.velocity (Rigidbody が無ければ 0)
    static constexpr int32_t kMaxTicksSinceGrounded = 32767;
    // ---- M95: CC 同士の押し出しと接触通知 (opt-in、既定 off。ADR-034) ----
    bool collideCharacters = false; // 両者が true の CC 同士だけ、相手の tick 頭のカプセルから押し出す
    int32_t pushPriority = 0;       // 高い側は低い側を無視する (低い側だけ押し出される)。同値なら互いに止まる
    bool reportContacts = false;    // この CC が触れた相手 (床 / 剛体 / CC) を SolidContact (impulse 0) で出す
    // ---- M95: ルートモーションの縦 ----
    bool useVerticalInput = false; // true の tick は物理が重力積分の代わりに verticalInput を縦速度に使い、使ったら false に戻す
    float verticalInput = 0.0f;    // m/s。ルートモーションの縦 (rootMotionY) が毎 tick 書く
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- スプライト/ビルボード (M29c) ----
// ワールド空間のテクスチャ付き板。**無ければ何も描かない** (opt-in)。描画専用なので
// **kComponentNoHash**。VfxRenderer が
// 透明メッシュの後・パーティクルの前に描く (透明メッシュとの相互ソートはしない)。
struct SpriteRendererComponent {
    AssetID texture = {};                          // 空 = 白 (単色板)
    DirectX::XMFLOAT4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
    DirectX::XMFLOAT2 size = { 1.0f, 1.0f };       // ワールド単位 (幅, 高さ)
    int32_t billboardMode = 0; // 0=Billboard(常にカメラ正対) 1=BillboardY(ヨーのみ) 2=World(姿勢基底)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- トレイル (M29c) ----
// 移動軌跡のリボン。**無ければ何も描かない** (opt-in)。描画専用 = **kComponentNoHash**。
// 点列はコンポーネント外 (VfxRenderer の TrailStore) に常駐し、tick 側で蓄積される
// (Render 側で蓄積すると SceneView/GameView の多重描画で多重サンプルされるため)。
struct TrailRendererComponent {
    float duration = 0.5f;          // 点の寿命 (秒)
    float width = 0.2f;             // リボン幅 (新しい端。古い端へ 0 にテーパ)
    DirectX::XMFLOAT4 colorBegin = { 1.0f, 1.0f, 1.0f, 1.0f }; // 新しい端
    DirectX::XMFLOAT4 colorEnd = { 1.0f, 1.0f, 1.0f, 0.0f };   // 古い端
    float minVertexDistance = 0.05f; // この距離以上動いたら点を追加
    bool emitting = true;            // false = 新規点の追加停止 (既存点は寿命で消える)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 3D テキスト (M29c) ----
// ワールド空間の中央揃え単一行テキスト。**無ければ何も描かない** (opt-in)。描画専用 =
// **kComponentNoHash**。フォントは UIRenderer の埋め込み 8x8 アトラスを共有。
// スクリプトからは ABI SetTextMeshText で文字列を設定できる (非 hash なので sim 安全)。
struct TextMeshComponent {
    char text[256] = "Text"; // UTF-8 (M34 で日本語対応 + 256B 化)
    float fontScale = 1.0f; // 1.0 で行高 ≈ 0.3 ワールド単位
    DirectX::XMFLOAT4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
    int32_t billboardMode = 0; // SpriteRenderer と同じ enum
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- スカイボックス (M29d) ----
// 背景の空。シーン内の **最初の active な 1 個** (entity.index 最小) を使用 (isPrimary カメラ前例)。
// **無ければ clearColor 背景** (opt-in)。描画専用 = **kComponentNoHash**。
struct SkyboxComponent {
    // 0=Gradient 1=Cubemap 2=Panoramic (M38b / M76: SkyboxPass の skybox_cubemap / skybox_panoramic +
    // DDS cubemap / 2D パノラマ画像 + RtPasses/EnvMapBaker の環境サンプル)。
    // テクスチャ形式 (Cube or 2D) は自動判別され適切に描画される。SRV が解決できないときだけ Gradient へフォールバックする
    int32_t mode = 0;
    DirectX::XMFLOAT4 topColor = { 0.24f, 0.42f, 0.83f, 1.0f };     // 天頂
    DirectX::XMFLOAT4 horizonColor = { 0.74f, 0.81f, 0.90f, 1.0f }; // 地平線
    DirectX::XMFLOAT4 bottomColor = { 0.28f, 0.25f, 0.22f, 1.0f };  // 地面方向
    AssetID cubemapTexture = {}; // mode=1,2 用のテクスチャ (DDS cubemap または PNG/JPG/DDS 2D パノラマ)
    // ---- 2026-09-14: 手続きの星空 + 環境光の切り離し (末尾 append。既定 = 星なし + 空で環境光) ----
    // 星は gradient モードだけに描く (テクスチャは絵そのものが空なので足さない)。
    // starDensity が 0 ならシェーダは星の分岐に入らない
    float starDensity = 0.0f;    // 星のあるセルの割合 (0..1)
    float starBrightness = 1.0f; // 星の明るさ (リニア HDR。1 を超えるとブルームで滲む)
    float starTwinkle = 0.0f;    // 瞬きの深さ (0 = 静止 / 1 = 暗い瞬間に 0 まで落ちる)
    int32_t starCells = 180;     // キューブ 1 面あたりの分割数 (多いほど星が小さく細かい。1..1024 に丸める)
    // true = 空の色から IBL を焼いて環境光に使う (既定、M38c)。
    // false = 背景に描くだけで、ライトの ambient (定数アンビエント) を残す。
    // ★暗いゲームでほぼ黒の空を置くと、true のままでは環境光まで黒い空に置き換わって世界の下地が消える
    bool lighting = true;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- フォグ (M29d) ----
// 距離フォグ。シーン内の **最初の active な 1 個** を使用。**無ければフォグ無し** (opt-in)。
// 描画専用 = **kComponentNoHash**。不透明+透明メッシュ (forward/deferred 両パス) と、
// パーティクル / VFX (スプライト・トレイル・3D テキスト) の各シェーダが同じ式で掛ける。
// スカイボックスには掛からない (空に ApplyFog を掛けない規約。skybox.hlsl)。
struct FogComponent {
    int32_t mode = 0; // 0=Linear (start..end) 1=Exp (1-e^-ρd) 2=Exp2 (1-e^-(ρd)²)
    DirectX::XMFLOAT4 color = { 0.65f, 0.70f, 0.75f, 1.0f };
    float density = 0.02f; // Exp/Exp2 用
    float start = 10.0f;   // Linear 用
    float end = 80.0f;     // Linear 用
    // ---- M43a: ハイトフォグ + 太陽インスキャッタ (末尾 append。既定 = 恒等) ----
    float heightFalloff = 0.0f;      // 高度による密度の指数減衰係数 (0 = 高さ一様)
    float baseHeight = 0.0f;         // 密度基準の高さ (これより上で薄くなる)
    float inscatterIntensity = 0.0f; // 太陽方向へのフォグ色寄せ (0 = 無効)
    float inscatterPower = 8.0f;     // 寄せの鋭さ (大きいほど太陽周辺に集中)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- カメラ別ポストプロセス (M29e) ----
// シーンカメラに付けて既存 PostProcess::Settings をシーンオーサリングする。
// **無ければグローバル設定 (renderSystem.postFxSettings) のまま** (opt-in)。
// 描画専用 = **kComponentNoHash** (末尾にフィールドを足してもハッシュは変わらない)。
// SceneView のエディタカメラ (CameraOverride) には
// 適用されない (エディタ操作視界は不変)。enablePostFx=false 時は無視される。
struct CameraPostFxComponent {
    float exposure = 1.0f;       // トーンマップ前の露出倍率
    int32_t tonemapMode = 1;     // 0=Passthrough 1=ACES 2=Reinhard
    bool bloomOn = true;
    float bloomThreshold = 1.0f; // bright-pass しきい値 (輝度)
    float bloomIntensity = 0.6f; // 合成強度
    bool fxaaOn = true;
    // ---- M32d: 追加ポスト効果 (末尾 append。既定 = 無効) ----
    float chromAberration = 0.0f;   // 色収差 (UV スケール、0=off)
    float vignetteIntensity = 0.0f; // 周辺減光 (0=off)
    float vignetteRadius = 0.75f;   // 減光開始半径 (0..1)
    float saturation = 1.0f;        // 彩度 (1=変化なし)
    float contrast = 1.0f;          // コントラスト (1=変化なし)
    DirectX::XMFLOAT4 colorFilter = { 1.0f, 1.0f, 1.0f, 1.0f }; // 乗算カラーフィルタ
    // ---- M40d: SSAO パラメータ (Deferred のみ。末尾 append) ----
    float ssaoRadius = 0.8f;    // サンプル半球の半径 (ワールド単位)
    float ssaoIntensity = 1.0f; // 遮蔽の効き (0=off 相当)
    // ---- M43b: スクリーンスペースゴッドレイ (末尾 append) ----
    float godrayIntensity = 0.0f; // 空マスクの明るさ倍率 (0=off)
    float godrayDecay = 0.95f;    // 放射ブラーのタップ毎減衰
    // ---- M44a: カラーグレーディング LUT (末尾 append) ----
    AssetID lutTexture = {};   // 256x16 ストリップ (sRGB off でロードされる)
    float lutIntensity = 0.0f; // 0=off / 1=LUT 全適用
    // ---- M44b: 自動露出 (末尾 append) ----
    bool autoExposure = false; // 輝度ヒストグラム → 露出適応
    float aeSpeed = 3.0f;     // 適応速度 (1/s)
    float aeMin = 0.25f;      // 露出倍率の下限
    float aeMax = 4.0f;       // 上限
    // ---- M44c: 被写界深度 (末尾 append) ----
    float dofFocusDistance = 10.0f; // 焦点距離 (ビュー空間 z)
    float dofFocusRange = 5.0f;     // 焦点面からボケが最大に達するまでの距離
    float dofMaxRadius = 0.0f;      // 最大ボケ半径 (px、0=off)
    // ---- M44d: カメラモーションブラー (末尾 append) ----
    float motionBlurIntensity = 0.0f; // 0=off (SceneView は常に強制 0)
    float mbMaxPixels = 16.0f;        // 速度クランプ (px)
    // ---- M55d: TAA (末尾 append) ----
    // **Deferred 専用** — 画面速度が GBuffer RT4 にしか無いため。Forward では
    // カメラジッタごと無効化する (TAA 無しでジッタだけ載ると画面が揺れるだけになる)
    bool taaOn = false;
    float taaFeedback = 0.9f; // 履歴の残し率 [0,0.95]。大きいほど滑らかで残像も増える
    // ---- M56d: SSR (末尾 append) ----
    // **Deferred 専用** — GBuffer と HZB (min-Z ピラミッド) が前提。
    // ssrMaxRoughness 以上の粗さの面には厳密に 0 を足す (= その面は IBL のまま)
    bool ssrOn = false;
    float ssrMaxRoughness = 0.6f; // これを超える粗さの面は反射しない (RT 反射と同じ既定値)
    float ssrIntensity = 1.0f;    // 1 = IBL スペキュラをちょうど反射で置き換える
    // ---- M57c: フロクセル・ボリュメトリック (末尾 append) ----
    // ★既定 0 = 恒等。1 にすると不透明 / 透明 / 地形 / スカイ / パーティクルの全部に
    //   合成され、同時に **ゴッドレイが自動 off** になる (フォグの三重計上の解消。M57d)
    bool froxelOn = false;
    float froxelDensity = 0.02f;   // 基準の消散係数 σ_t [1/m] (高度スケール前)
    float froxelAnisotropy = 0.3f; // HG 位相関数の g (>0 = 前方散乱 = 光源側が明るい)
    // ---- M78c: プロジェクトポスト／コンピュートスタック (末尾 append) ----
    // *.fxstack.json の AssetRef。null = ユーザーパスなし (既存シーン互換)。
    // 描画専用 (kComponentNoHash と同じコンポーネント内) なので WorldHash は変わらない
    AssetID fxStack = {};
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 合成エフェクト (M32e) ----
// 複数エミッタ/スプライト/トレイルの子階層を 1 つのエフェクトとして束ね、寿命を管理する。
// エフェクト = プレハブ (子に複数エミッタ) + Animator (.anim.json で rate/color を時間変化) +
// この EffectComponent (ライフサイクル)。移動はルートの LocalTransform で行う (親子変換)。
// **DestroyEntity と子エミッタの playing を駆動する = sim 構造変更なので hash 対象** (NoHash 無し)。
// 無ければ EffectSystem は完全 no-op。
struct EffectComponent {
    int32_t durationTicks = 120; // 放出フェーズ長 (tick)。0=手動制御 (自動停止しない)
    int32_t lingerTicks = 120;   // 放出停止後、残粒子の消滅を待つ猶予 (autoDestroy 用)
    int32_t elapsedTicks = 0;    // 経過 tick (ReadOnly、sim 状態)
    bool playing = true;         // false=停止 (elapsed 凍結)
    bool looping = false;         // true=duration 毎に elapsed 巻き戻し + 子エミッタ再開 (autoDestroy 無効)
    bool autoDestroy = true;     // duration+linger 経過で自エンティティ (子孫ごと) 破棄
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- オーディオ (M45e) ----
// 3D 定位の基準点。シーン内の **最初の active な 1 個** (entity.index 最小) を使い、
// 無ければ primary カメラへフォールバックする (SkyboxComponent と同じ「最初の 1 個」規約)。
// 位置と向きは WorldMatrix から取る (+Z = 前、+Y = 上。X3DAudio もエンジンも左手系)。
// **オーディオは決定論レーン外の出力 sink なので kComponentNoHash** = 既存シーンのハッシュ不変。
struct AudioListenerComponent {
    bool enabled = true; // false = このリスナーを無視 (複数置いて切り替える用)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// シーンに置く音源。再生パラメータの本体は `.sound.json` (SoundAsset) 側にあり、
// ここはその **インスタンス毎の上書き**を持つ。**kComponentNoHash** (上と同じ理由)。
//
// 上書きの規約:
//   - volume / pitch は アセット値への **乗算** (1.0 = アセットのまま)
//   - loop は 3 値: -1 = アセット既定 / 0 = ループしない / 1 = ループする
//   - bus は空文字列 = アセット既定。非空なら実行中ミキサーの名前で解決
//   - priority は -1 = アセット既定
//   - **3D 系 (spatialBlend 以下) は overrideAttenuation != 0 のときだけ効く** —
//     既定ではアセット 1 箇所を直せば全インスタンスに効く方が扱いやすいため
struct AudioSourceComponent {
    // ★フィールド名は `sound` にすること。`clip` は AnimatorComponent.clip =
    //   アニメーションクリップの既存規約で、被せると Inspector の AssetRef ピッカーが壊れる
    AssetID sound = {};        // .sound.json の GUID
    bool playOnAwake = true;   // Play 開始時 (と生成時) に自動再生する
    int32_t loop = -1;         // -1 = アセット既定 / 0 = 単発 / 1 = ループ
    float volume = 1.0f;       // アセット volume への乗算
    float pitch = 1.0f;        // アセット pitch への乗算
    bool mute = false;          // true = 無音 (再生自体は続く)
    int32_t priority = -1;     // -1 = アセット既定。大きいほど重要 (VoicePolicy と同じ規約)
    char bus[64] = {};         // 空 = アセット既定
    bool overrideAttenuation = false; // true = 以下の 3D 値でアセットを上書きする
    float spatialBlend = 1.0f; // 0 = 2D (定位も減衰もドップラーも無し) / 1 = フル 3D
    float minDistance = 1.0f;  // これより近ければ減衰なし
    float maxDistance = 50.0f; // これ以遠は無音 (SpatialMath.h の規約)
    int32_t rolloff = 0;       // SoundRolloff: 0=Logarithmic 1=Linear 2=Inverse
    float dopplerScale = 1.0f; // 0 = ドップラー無効 (速度推定ごとスキップされる)
    float reverbSend = 0.0f;   // リバーブバスへの送り量 (0 = ドライのみ)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 部位 = ソケット (M48f) ----
// 「コードから引けるアタッチポイント」。UE のソケット相当で、`SetEffect(leg)` のように
// **アセット側で決めた場所へランタイムが物を付ける**のが本来の用途。
// 部位は特別な構文ではなく **Part コンポーネントを持つ普通の子エンティティ** —
// 変換は LocalTransform、階層は HierarchyComponent がそのまま担う。
//
// - **kComponentHidden にしない**: Inspector で編集する対象そのものだから
// - `source` を EntityRef にしているのは、インスタンス化・複製で
//   `RemapEntityRefsInComponents` が自動で追従してくれるため (fileId で保存される)
struct PartComponent {
    // 部位タグ = `mye::HashStr(タグ名)`。0 = 未分類。
    // **sim が見るのはハッシュ値だけ**で、名前表はエディタ専用テーブル (PartTagNames)。
    // ★タグ名を変えると ID が変わる = 既存シーンの参照が切れる (レイヤー番号と違う性質)
    uint64_t tag = 0;
    // 追従するジョイント名 (空 = 静的ソケット = 親に対して固定)。
    // 実際に骨へ追従させるのは M48g の PartFollowSystem
    char joint[64] = {};
    // 骨の供給元 (SkinnedMesh を持つエンティティ)。null または無効なら
    // **最も近い SkinnedMesh 祖先**へフォールバックする (`Parts::ResolvePartSource` が唯一の実装。
    // PartFollowSystem と Inspector のジョイント一覧が同じ答えを見るため)
    EntityID source = kNullEntity;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 部位の範囲 (M49) ----
// 部位に「クリックできる/レイが当たる広がり」を持たせる任意の添え物。ボーンの無い
// 静的オブジェクトでも「メッシュの一部分」を部位として選択・判定できるようにする。
// Part と同じエンティティに載せる想定 (Parts::RaycastParts の対象は Part + PartBounds 両持ちのみ)。
// 部位エンティティ自体が PartFollowSystem で骨に追従するので、範囲もそのまま追従する。
//
// ★shape の番号は ShapePose (collidershape::kSphere=0 / kBox=1) と**逆**。変換は Parts::MakePartBoundsPose の
//   1 箇所に閉じ込めてあり、対応は PartSelfTest が機械検査する
namespace partboundsshape {
inline constexpr int32_t kBox = 0;
inline constexpr int32_t kSphere = 1;
} // namespace partboundsshape

struct PartBoundsComponent {
    int32_t shape = partboundsshape::kBox;                // partboundsshape:: の番号
    DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };      // ローカルオフセット
    DirectX::XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f }; // 球は x を半径に使う (y/z 無視)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 入力レーンの結び付け (M52g) ----
// 「このエンティティはどのプレイヤーの入力で動くか」。`playerIndex` 以外は
// **エンジン (PlayerInputSystem) が毎 tick 上書きする読み取り専用ミラー**で、
// アクションマップ (assets\input\actions.json) をそのレーンの入力で評価した結果を写す。
//
// なぜミラーを ECS に置くのか (2 つとも効いている):
//  1. **ハッシュ被覆**。アクション状態は ECS の外にある tick 限りの一時値なので、入力を
//     レーン化しただけではワールドハッシュに 1 ビットも現れない = replay_verify が
//     レーンの配線を検査できない (記録側と検証側で対称に壊れて一致してしまう)。
//     ミラーを登録フィールドにすると「レーン 1 がレーン 0 を読んでいる」類の配線ミスが
//     その tick のハッシュ差として必ず出る。
//  2. **ABI を増やさずにスクリプトから読める**。v11 の GetComponentField (名前ハッシュで
//     任意コンポーネントの登録フィールドを引く汎用スロット) がそのまま使える。
//     レーン別の専用スロット (GetActionForPlayer 等) は M52i の ABI v13 へ束ねる
//     (M48h / M51h と同じ「bump は 1 マイルストーン 1 回」運用)。
//
// 参照は**アクション名ではなく index** で行う: 名前で持つと固定長文字列表が要るうえ、
// actions.json を並べ替えるたびにシーンが壊れる。index は actions.json の定義順
// (= ProjectSettings の表示順) そのもの。定義が無い index は 0 / false になる。
struct PlayerInputComponent {
    int32_t playerIndex = 0; // 読むレーン (0..kMaxPlayers-1)。作者が設定する唯一の値
    // ---- 以下はエンジンが毎 tick 書く (Inspector では読み取り専用) ----
    // そのレーンに入力源があるか。レーン 0 はキーボード/マウスがあるので常に true、
    // レーン n>0 は XInput スロット n の接続状態そのもの
    bool connected = false;
    DirectX::XMFLOAT4 axes = { 0.0f, 0.0f, 0.0f, 0.0f }; // 軸 index 0..3 の値 [-1,+1]
    uint32_t heldBits = 0;     // アクション index 0..31 の held (bit i = actions[i])
    uint32_t pressedBits = 0;  // 同 pressed (この tick で押された)
    uint32_t releasedBits = 0; // 同 released
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 地形 (M58b、spec §6.5) ----
// **描画専用 (kComponentNoHash)** — 地形は sim / ワールドハッシュに 1 バイトも触らない。
// 地形コリジョン (ハイトフィールド = sim レーン入り) は Collider (shape=4、M59i) 側が持つ。
//
// アセットを AssetID ではなく**相対パス文字列**で持つ理由が 2 つある:
//  1. AssetRef の Inspector ピッカーはフィールド名から Mesh/Material/Texture 等の
//     ランタイムライブラリを推定する (InspectorWindow::DrawAssetRef) が、地形は
//     そのライブラリを持たない — TerrainSystem がパスをキーに直接キャッシュする。
//  2. 相対パスならシーン JSON がチェックアウト先に依存しない。絶対パス由来の ID は clone 先が
//     違うと参照が切れる (AssetKeyResolver.h の★。ADR-019)。
struct TerrainComponent {
    char source[64] = {}; // assets\ からの相対パス (例 "terrain/demo.terrain.json")。空 = 無効
    // チャンク 1 辺のタイル数。**範囲外の値は TerrainSystem::ClampChunkTiles が丸める**ので
    // ここでは検査しない (Core 層は Engine 層のヘッダを読めないため定数を共有できない —
    // 既定 32 / 範囲 2..256 の正本は Engine\Engine\Rendering\TerrainSystem.h の kTerrain*ChunkTiles)
    int32_t chunkTiles = 32;
    // ---- LOD (M58e) ----
    // LOD 1 へ落とす**カメラ空間深度** (m)。0 = LOD 無効 (既定)。
    // LOD n の切替は lodDistance * 2^n で、段が上がるほど遠い。段数の正本は
    // Engine\Engine\Rendering\TerrainSystem.h の kTerrainLodCount (Core 層は Engine を読めない)
    float lodDistance = 0.0f;
    // LOD 境界の隙間を塞ぐスカートの深さ (m)。**0 = 自動**が既定で、「LOD 対がこの地形の縁に
    // 作りうる最大段差」を測って使う (TerrainSystem の ComputeMaxLodEdgeGap)。
    // > 0 で明示指定、**< 0 でスカート無し** (クラックの A/B 用)。
    // lodDistance == 0 のときは無視される (スカートは LOD 有効時にしか出ない)
    float skirtDepth = 0.0f;
    // ---- 跡の見た目 (M96 sub-13、末尾 append) ----
    // かき乱しフィールドの 2D 層の跡チャネルを、この地面がどう見せるか (雪か砂か)。描画専用で sim は読まない。
    // 強さ 0 (既定) = 跡を描かない = 既存の地形と同じ絵。跡の元は同じ高さ・範囲にある 2D 層 (場の側は変えない)
    DirectX::XMFLOAT4 trailColor = { 0.35f, 0.42f, 0.55f, 1.0f }; // authored sRGB (a は使わない)
    float trailStrength = 0.0f;  // 跡の色へ寄せる強さ [0,1]。0 = 跡を描かない
    float trailBendDepth = 0.1f; // 跡の凹みの深さ [m]。法線を曲げるだけで、高さ・当たり判定・影は変えない
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- デカール (M56a / M56b、spec §6.6) ----
// **描画専用 (kComponentNoHash)** — 弾痕 / 汚れ / 路面標示のような「既に描かれた面の
// albedo (M56a) と法線 / roughness (M56b) を後から上描きする」投影ボックス。
// sim / ワールドハッシュには 1 バイトも触らない。
//
// 箱の形はエンティティのワールド行列そのもの (単位立方体 [-0.5,0.5]^3 をスケール/回転/移動
// したもの) で、**投影方向はローカル +Z**。ライトの向きと同じ規約 (RenderSystem が
// ワールド行列の第 3 行を使う) に揃えてあるので、「ライトを置くのと同じ感覚で向ける」で通る。
//
// ★**Deferred 専用 (v1)**。Forward には GBuffer が無く、「もう描かれた面の albedo」という
//   上描き先が存在しない。engine_spec.md §6.6 に制限として明記してある。
struct DecalComponent {
    AssetID texture = {}; // 貼る画像 (null = 白 = color がそのまま出る)
    // authored な sRGB 色 (RenderSystem がリニアへ)。**a = 不透明度** —
    // 色と濃さを 1 つの ColorEdit で扱えるようにするための相乗り (a<=0 は描かない)
    DirectX::XMFLOAT4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
    // UV の切り出し (アトラスから 1 枚選ぶ用)。**v1 のサンプラは LINEAR/CLAMP 固定**
    // (デカールの縁で反対側の画素がにじむのを防ぐため) なので、
    // uvScale > 1 は「繰り返す」ではなく「端で伸びる」になる。この 2 本は [0,1] の
    // 内側に収まる部分矩形を選ぶためのもの
    DirectX::XMFLOAT2 uvScale = { 1.0f, 1.0f };
    DirectX::XMFLOAT2 uvOffset = { 0.0f, 0.0f };
    // 受け面の法線が投影方向からどれだけ傾いたら消えるか [度]。既定 90 = cos フェード
    // (正対で 1、直角で 0)。小さくするほど「正面を向いた面にしか乗らない」
    float angleFadeDeg = 90.0f;
    // 同じ画素に複数枚乗るときの順序 (小さいほど先 = 下)。同値は EntityID で決定論に割る
    int32_t sortOrder = 0;
    // ---- M56b: 受け面の法線 / roughness も上描きする (末尾 append) ----
    // ★**強度がそのままハードウェアのブレンド係数になる**設計。既定 0 は
    //   「src*0 + dst*1」= GBuffer を 1 ビットも変えない = 恒等が式として保証される
    //   (シェーダ側で「書かない」分岐を持つのではなく、係数 0 で殺す)。
    // 接線空間の法線マップ。null = 平坦 (0,0,1) = デカール面そのものの向き。
    // ★TBN はデカールの OBB 基底から作る (T = ローカル +X / B = ローカル -Y /
    //   N = -投影方向)。common.hlsli の PerturbNormal は使えない — posW の ddx/ddy が
    //   「投影ボックスの面」のものになって受け面の微分にならないため。
    // 注: Inspector のアセットピッカーの名前推定は小文字 "tex" を探す (大文字 T の
    //     "normalTex" は一致しない) ので、このフィールドは総当たりの一覧に落ちる
    AssetID normalTex = {};
    // 受け面の法線をデカールの法線へどれだけ寄せるか [0,1]。0 = 法線を書かない
    float normalStrength = 0.0f;
    // 上書きする roughness (GBuffer RT3 の g)。metallic / emissive は書込マスクで守る
    float roughness = 0.5f;
    float roughnessStrength = 0.0f; // 0 = roughness を書かない
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ローカル反射プローブ (M56f)。**kComponentNoHash** — 「この場所から見た景色」を焼いた
// cubemap をスペキュラ環境項へ差し込むだけの描画レーンで、sim には 1 バイトも触らない。
//
// ★**ベイクは明示指示のときだけ** (`View > Rendering` のボタン / `--probe-bake-all`)。
//   置いただけでは 1 命令も走らず絵は 1 ビットも変わらない — 「見えたら焼く」にすると
//   撮影ごとに焼き上がりが変わって決定的撮影 (M52c) が根元から壊れる。
// ★**箱は軸平行** (v1)。エンティティの回転もスケールも見ない — 影響範囲も視差補正で
//   ぶつける内壁も下の extents だけで決まる (engine_spec §6.10 に制限として明記)。
// ★**Deferred 専用 (v1)**。Forward には差し替える環境項の受け皿 (GBuffer) が無い。
struct ReflectionProbeComponent {
    // 影響ボックスの半径 (エンティティのワールド位置が中心)。この箱が「どこに効くか」と
    // 「視差補正でぶつける内壁」の**両方**を兼ねる — 部屋なら部屋の寸法に合わせる
    DirectX::XMFLOAT3 extents = { 8.0f, 4.0f, 8.0f };
    // 箱の内側どれだけで重みが 0 → 1 へ立ち上がるか [world]。0 = 境界でいきなり切り替わる
    float blendDistance = 1.0f;
    float intensity = 1.0f;    // 焼いた放射輝度に掛ける倍率 (1 = そのまま)
    bool boxProjection = true; // false = 無限遠キューブ (視差補正なし)
    // キャプチャの near/far。far がシーンの奥行きに届かないと遠景が抜ける
    float nearZ = 0.1f;
    float farZ = 500.0f;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 物理環境 (M59b、TypeId 36) ----
// 重力ベクトル / 空気 / 風 / 水面 を **シーン全体で 1 つ**持つ設定。消費は Skybox / Fog と
// 同じ「**entity.index 最小の active な 1 個**」規約 (RenderSystem::CollectEnvironment 前例)。
//
// ★**存在ゲート**が契約 (M59 決定台帳 1): このコンポーネントが無いシーンは
//   PhysicsSystem の定数重力の式 `vy += kGravity * gravityScale * dt` を 1 文字も変えずに通る
//   分岐へ落ちる。「gravity を (0,-9.81,0) にしておけば置いても挙動不変」は**約束しない** —
//   -0.0f + 0.0f = +0.0f でビットが動くので、値ゲート (係数 0 で中立) は成立しない。
//   **置いた = 新しい数式に opt-in した**と読むこと。
//
// velocity (hash 対象) を駆動する sim 入力なので **hash 対象**。
//
// ★CharacterController は M59 では**この env に従わない** (kGravity 直参照のまま) —
//   接地判定が Y 軸前提で組まれており、任意重力ベクトルは CC の意味論ごと壊すため。
//   engine_spec 10.4 に制限として明記してある。
struct PhysicsEnvironmentComponent {
    // 重力加速度 (m/s^2、ワールド)。既定は kGravity と同じ -9.81 (ただし上記のとおり
    // 「置くだけでビット不変」は約束しない)
    DirectX::XMFLOAT3 gravity = { 0.0f, -9.81f, 0.0f };
    float airDensity = 1.225f; // kg/m^3 (海面 15 degC)。Aero の抗力・マグヌスが使う
    // 一様定常風 (m/s、ワールド)。抗力は **相対速度 v - wind** に効く。
    // 乱流 (tick とセル座標から PCG32 で導出) は M59 のスコープ外 (予約事項 5)
    DirectX::XMFLOAT3 windVelocity = { 0.0f, 0.0f, 0.0f };
    float waterPlaneY = 0.0f;     // 水面の高さ (M59b2 の Buoyancy が使う)
    float waterDensity = 1000.0f; // kg/m^3 (M59b2)
    // ---- M59g2 追加: サブステップ数 (末尾 append) ----
    // 1 tick を何分割して積分・解決するか。**定数にしないのは車両 (M60) が 8 を要求しがち**
    // だから (予約事項 4)。範囲は [1, 16] にクランプされる。
    // ★**env が無いシーンは 1 固定** — 存在ゲートの一部で、置いていないシーンは
    //   1 回積分の経路をそのまま通る。
    // ★サブステップは反復回数を増やすより効く: 同じコストなら接触の解像度が上がり、
    //   反発の頂点保存も貫通も改善する。代償として「1 tick あたりの力」を使う項
    //   (ConstantForce / 空力 / 浮力 / 翼 / ばね) は h = dt / substeps 刻みで効く
    int32_t substeps = 4;
    // ---- M59h 追加: スリープ (末尾 append) ----
    // ★**閾値の置き場が env = 存在ゲートの内側**。env を置いていないシーンは
    //   スリープしない。sleepDelayTicks <= 0 でも無効。
    // ★判定は **int の tick カウンタ**で行う (秒の float 累積は禁止 — 加算順で割れる)。
    float sleepLinearThreshold = 0.05f;  // m/s。これ未満が続いたら候補
    float sleepAngularThreshold = 0.1f;  // rad/s
    int32_t sleepDelayTicks = 60;        // 連続して下回った tick 数がこれに達したら入眠
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 等方空力 (M59b、TypeId 37) ----
// 「向きを持たない代表面積」1 つで効かせる抗力・角抗力・マグヌス。**無ければ何もしない**
// (opt-in)。面ごとの正しい積分 (揚力・失速・風見安定) は M59c/M59d の面サンプリングが担当し、
// こちらは終端速度とカーブボールを安く出すための等方近似。
//
// 基準面積は **Cauchy の平均投影面積 (= 凸形状の表面積 / 4)**。球で pi*r^2 に一致する
// = 「向きに依らない代表面積」の物理的に正しい唯一の選び方 (PhysicsSystem.h の
// MeanProjectedAreaWorld が正本)。
//
// 抗力は**閉形式 implicit** (`v <- v / (1 + (k|v|/m) dt)`、除算のみ) なので係数をいくら
// 大きくしても発散しない。マグヌスだけは方向を変える陽的な項なので、SpringJoint の前例に
// ならって 1 tick の Delta-v に決定論的な上限クランプを掛けてある。
//
// velocity / angularVelocity (hash 対象) を駆動するので **hash 対象**。
// bool の OFF は**項の計算ごとスキップ**する (係数 0 を掛けるのではない = fp 演算が走らない)。
struct AeroComponent {
    bool enableDrag = true;        // 等方二次抗力 F = 0.5 rho Cd A |v_rel| v_rel
    bool enableAngularDrag = true; // 角二次抗力 (無いとマグヌスで回った球が永遠に回り続ける)
    bool enableMagnus = false;     // マグヌス力 F = S (omega x v_rel)。既定 OFF (球技用)
    // Cd の上書き。**<= 0 で「材料の dragCoefficient を使う」**(材料も無ければ球の 0.47)。
    // Cd は本来こちら (形状) 側が正 — 材料値はあくまで既定値
    float dragCoefficient = 0.0f;
    float areaScale = 1.0f; // 基準面積の倍率 (パラシュートを開く等の演出用)
    // 角抗力係数。トルク = 0.5 rho Cda A r^3 |omega| omega (r = 面積から作る等価半径)
    float angularDragCoefficient = 0.1f;
    float magnusCoefficient = 1.0f; // S = magnusCoefficient * 0.5 rho A r の倍率
    // ---- M59c 追加: 面ベース空力 (末尾 append) ----
    // true で抗力の計算を**向きを見る面サンプリング** (AeroSampling.h) に切り替える。
    // enableDrag が OFF なら無関係 (「抗力を出すか」と「どう出すか」の 2 段)。
    // 等方近似と違って**揚力・風見安定が式の別成分として自然に出る**代わりに、
    // 面ごとの陽的な力になるので 1 tick の Delta-v / Delta-omega をクランプしてある
    bool surfaceModel = false;
    float skinFriction = 0.01f; // 面モデルの表面摩擦係数 (風上/風下を問わず接線に効く)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 浮力 (M59b2、TypeId 38) ----
// PhysicsEnvironment の waterPlaneY / waterDensity が定める**軸平行な水面**より下に沈んだ
// 排除体積ぶんの上向き力と、水中の抗力。**無ければ何もしない** (opt-in)。
// env が無いシーンでも既定の水 (y=0 / 1000 kg/m^3) で働く (Aero と同じ扱い)。
//
// 没水体積は球だけ球冠の解析式 (多項式のみ)、box / capsule は保守 AABB の高さ比近似。
//
// ★**v1 に復原モーメントは無い** — 没水重心の水平ずれを近似が拾わないため、傾いて浮かぶ
//   箱は傾いたまま (角度は水中角抗力で減衰するだけ) になる。船が自力で起き上がる挙動は
//   面ごとの圧力積分が要る = M59c の面サンプリングカーネルの仕事。
//   engine_spec 10.4 に制限として明記してある。
// ★水面は軸平行なので、重力ベクトルを傾けても**浮力は常に +Y** (大きさだけ |g| に従う)。
//
// velocity / angularVelocity (hash 対象) を駆動するので **hash 対象**。
struct BuoyancyComponent {
    // 排除体積の倍率 (中空の船体・積荷の近似)。**<= 0 で無効** (項ごとスキップ)
    float volumeScale = 1.0f;
    // 水中の線形抗力 [1/s]。没水割合で按分され、閉形式 implicit なので大きくても発散しない。
    // 浮力は陽的な復元力なので、これを 0 にすると軽い物体がいつまでも上下に揺れる
    float linearDrag = 2.0f;
    float angularDrag = 2.0f; // 水中の角抗力 [1/s] (同じ按分・同じ implicit)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 翼面 (M59d、TypeId 39) ----
// 「1 枚の翼」= 揚力係数曲線を持つ面。**子エンティティに複数置く流儀** (Part と同じ) で、
// 力とトルクは**最も近い Rigidbody 祖先** (自分が持っていれば自分) へ入る。
//
// ★子に置くことが本質。M59c で確かめたとおり、対称な形状に一様流を当てても幾何中心
//   まわりのトルクは原理的に厳密 0 で、風見安定は「**圧力中心が質量中心からずれている**」
//   ことからしか出てこない。翼を子エンティティに置く = そのずれを LocalTransform で
//   authoring する、というのがこのコンポーネントの設計そのもの。
//
// 等方空力 (Aero) との違い: あちらは物体全体の抗力、こちらは 1 枚の面の揚力/抗力。
// 併用してよい (紙飛行機 = 胴体に Aero、主翼と尾翼に AeroSurface が素直な組み方)。
//
// velocity / angularVelocity (hash 対象) を駆動するので **hash 対象**。
struct AeroSurfaceComponent {
    // 翼面のローカル法線 (**正の迎角でこちら側へ揚力が出る**)。非単位でもよい (内部で正規化)
    DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
    float area = 0.5f;            // 翼面積 [m^2]。<= 0 で無効
    // 揚力傾斜 dCL/d(sin alpha)。薄翼理論の 2*pi が既定。
    // ★迎角そのものではなく **sin(alpha)** に対する傾斜として持つ — 小迎角では同値で、
    //   逆三角関数を一度も呼ばずに済む (決定論の観点で安い)
    float liftSlope = 6.2831853f;
    float stallAngleDeg = 15.0f;   // これを超えると平板挙動へ落ちる (失速)
    float dragCoefficient = 0.02f; // 有害抗力 CD0
    float inducedDrag = 0.05f;     // 誘導抗力 k (CD += k * CL^2)
    float stalledDrag = 1.2f;      // 90 度で流れに立ちはだかったときの CD
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// JointComponent::type の番号。フィールドは int32_t のまま (シーン JSON と .rep に整数で載るので値は変えない)
namespace jointtype {
inline constexpr int32_t kBall = 0;
inline constexpr int32_t kHinge = 1;
inline constexpr int32_t kFixed = 2;
inline constexpr int32_t kSlider = 3;
inline constexpr int32_t kCone = 4; // swing + twist
inline constexpr int32_t kCount = 5;
} // namespace jointtype

// ---- 関節 (M60a) ----
// 2 つの剛体 (または剛体とワールドの不動点) を拘束する。**無ければ物理は何も足さない**。
//
// ★内部表現は「1 自由度の拘束行 (Jacobian 1 行 + 蓄積λ) の集合」で、**`type` は
//   どの行を立てるかのプリセットにすぎない** (M60 決定台帳 1)。型ごとに別コンポーネントを
//   切らないのは、差が Inspector 上の見た目にしかならないから。将来の完全 D6 (軸ごとに
//   free/limited/locked) も同じ箱に入る。
// ★**関節は「子側」= 動かしたいほうのエンティティに付ける**。ECS のアーキタイプ SoA に
//   従い 1 エンティティ 1 関節 (決定台帳 2)。複数要るなら中間エンティティを挟む —
//   ラグドールの骨も車輪も自然に片側 1 個なので、実用上これで足りる。
// broken は sim 状態 = **hash 対象** (ソルバが書き、snapshot と JSON が運ぶ)。
struct JointComponent {
    EntityID connectedEntity = kNullEntity; // null = ワールドの不動アンカーへ繋ぐ
    int32_t type = jointtype::kBall; // jointtype:: の番号
    // アンカー点。owner 側は**このエンティティのローカル**、相手側は**相手のローカル**。
    // ★相手が null のときだけ connectedAnchor は**ワールド座標**として読む
    //   (自動算出はしない — エディタ時ロジックが sim の契約の外に増えるため)
    DirectX::XMFLOAT3 anchor = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 connectedAnchor = { 0.0f, 0.0f, 0.0f };
    // 軸 (owner ローカル)。Hinge = 回転軸 / Slider = 滑る方向 / Cone = 円錐の中心軸。
    // Ball / Fixed は使わない。非単位でもよい (内部で正規化)
    DirectX::XMFLOAT3 axis = { 0.0f, 1.0f, 0.0f };
    // ---- リミット (M60c) ----
    // ★**関節の値は「owner が connectedEntity に対して軸方向にどれだけ動いたか」**。
    //   ドアを +30 度開いたら関節角も +30 度。相手が null (ワールド) なら owner 自身の
    //   軸まわり回転そのもの。restRotation が rest = 0 の位置を決める
    // ★useLimit=false なら**行を一切立てない** (Cone なら swing も twist も効かない = Ball)。
    //   limitMin > limitMax の逆転も「満たしようが無い」ので行を立てない (自由になる)
    // ★リミットは**片側不等式**なので、範囲外に出たときだけ行が立つ。行き過ぎは
    //   「行が立つ前に 1 サブステップ進むぶん」= 速度×h で、substeps を増やすと減る
    bool useLimit = false;
    float limitMin = -45.0f;     // Hinge: 角度[度] / Slider: 変位[m] / Cone: twist 角[度]
    float limitMax = 45.0f;      // 同 上限
    float swingLimitDeg = 45.0f; // Cone のみ: 軸の円錐半頂角[度]。useLimit で一緒に効く
    // ---- モータ (M60c)。**maxForce <= 0 なら行を立てない** (値ゲートではなく分岐ゲート) ----
    // 目標速度の符号もリミットと同じ規約 (+ なら owner が +軸まわり / +軸方向へ動く)。
    // maxForce は Hinge では**トルク** [N·m]、Slider では力 [N]。リミットとモータを
    // 両方付けた場合は**リミットが勝つ** (各反復でリミットを後に解いている)
    float motorTargetVelocity = 0.0f; // Hinge: rad/s / Slider: m/s
    float motorMaxForce = 0.0f;
    // ---- 破断 (M60d)。<= 0 = 無限 (壊れない) ----
    // ★判定量は「**その tick に関節が受け止めた力積 ÷ dt**」= 平均反力 [N] / [N·m]。
    //   tick 全体で溜めてから割るので **substeps を変えても閾値の意味が動かない**。
    // ★数えるのは等式行とリミット行 (= 反力) だけで、**モータ行は数えない** —
    //   駆動であって反力ではないため (数えるとモータを強くしただけで自分の関節が折れる)。
    // ★Ball は角ブロックを立てないので breakTorque が働く余地は無い。
    // ★判定は tick の末尾。折れた関節はその tick ぶんは働き、行が消えるのは次 tick から
    float breakForce = 0.0f;
    float breakTorque = 0.0f;
    // true のあいだ行を一切立てない (= 自由になる)。**コンポーネントを外すのではなく
    // フラグで落とす** — 構造変更をソルバ内から起こさないのが家風 (決定台帳 5)。
    // 復帰は Inspector / スクリプトが false へ戻すだけ
    bool broken = false;
    // ---- M60b 追加 (末尾 append) ----
    // 「相対姿勢がこれのとき拘束が満たされている」という**基準の相対回転** =
    // conj(qOwner) * qConnected (相手が null ならワールドなので conj(qOwner) そのもの)。
    // Hinge / Fixed / Slider / Cone が角度自由度を持つには基準が要る — 速度だけを
    // 拘束すると軸のずれが**積分誤差として累積する**ので、位置補正に基準が必要になる。
    // ★既定は単位 = 「両者のローカル軸が揃っているのが rest」。自動採取 (Unity の
    //   auto-configure 相当) はアンカーと同じ理由で入れない。両者が無回転で置かれている
    //   ふつうの authoring では既定のまま正しい。
    DirectX::XMFLOAT4 restRotation = { 0.0f, 0.0f, 0.0f, 1.0f };
    // ---- M60j 追加 (末尾 append) ----
    // true = **この関節が繋ぐ 2 体どうしの接触を作らない** (Unity の Enable Collision の裏返し)。
    // 隣り合う骨・ロープの節・車体と溶接腕は関節点を共有するので、形どおりのコライダーを
    // 張ると必ず食い込む。
    // ★切るのは**直接繋がった 1 ペアだけ**で、伝播はしない (A-B-C の A と C は当たる)。
    //   ラグドールの自己衝突を丸ごと切ると却って暴れる (M60g2-4 の実測: |w| が 3〜5 倍) —
    //   接触は暴れの原因であると同時に**減衰源**でもあるため、隣接だけを外すのが要点。
    // ★`broken` が立った関節は行も接触除外も**両方**消える (収集の時点で落ちる) —
    //   折れたら普通にぶつかるのが自然で、除外だけ残すと折れた腕がすり抜ける。
    // ★既定 false = 全ペアが接触する (存在ゲート)
    bool disableCollision = false;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- ラグドール (M60g1) ----
// **SkinnedMesh を持つエンティティ側に付く小さな札**。骨そのものは
// `Part`(joint 名) + `Collider` + `Rigidbody` + `Joint` を持つ**直子エンティティ**で、
// これは M48g のボーン追従部位とまったく同じ形 — ラグドールは新しい骨の表現を
// 持ち込むのではなく、**既にある部位の駆動方向を反転させるだけ**の機能。
//
// ★`active` が「どちらが骨を駆動するか」の唯一のスイッチ:
//   - false (既定) = **アニメ → 骨 → 部位**。`PartFollowSystem` が部位の LocalTransform を
//     書き、物理は部位を kinematic として扱う (収集時に分岐 = Rigidbody は書き換えない)
//   - true          = **物理 → 部位 → 骨**。`PartFollowSystem` は該当部位を skip し、
//     描画側が部位の LocalTransform からボーンパレットを組み直す
// ★切替の連続性がタダで手に入るのがこの設計の要点 — false→true の瞬間、部位の
//   LocalTransform には**アニメが置いた骨姿勢そのもの**が入っているので、剛体の初期姿勢が
//   飛ばない。ブレンド (物理とアニメの混ぜ合わせ) は v1 では約束しない。
// ★**hash 対象** (sim 状態)。active が物理の収集を分岐させるので、snapshot と .rep が
//   これを運ばないと巻き戻しで駆動方向が食い違う。
// ★骨のポーズ自体は描画専用のまま (SkinnedMesh は kComponentNoHash)。ハッシュに載るのは
//   部位の LocalTransform = もともとハッシュ対象のものだけで、決定論の面積は広がらない
struct RagdollComponent {
    bool active = false;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 車輪 + レイキャストサスペンション (M60h1、TypeId 42) ----
// **車輪エンティティ (車体の子) に付ける**。力の入れ先は AeroSurface (M59d) と同じ
// 「最も近い Rigidbody 祖先」で、車輪自身は剛体でなくてよい。
//
// ★車輪を剛体にしてヒンジで吊るほうが物理的には素直だが、実用の車両が例外なく
//   レイキャストサスを採るのは安定性がまるで違うため — タイヤの接地を 1 本のレイで
//   代表すると、接触の解像度 (法線の跳び・マニフォールドの点数) に車体の挙動が
//   引きずられなくなる。
// ★レイは **PhysicsSystem が `bodies[].pose` へ直接撃つ**。`RaycastWorld` は
//   `WorldMatrixComponent` 基準で、`TransformSystem` は物理の**後**に走る以上
//   ソルバ実行中は 1 tick 古い (M59j の CCD が同じ罠を明記している)。
// ★レイの向きは**車輪エンティティのローカル -Y** = 「車輪から見た下」。車体が傾けば
//   サスも一緒に傾くし、キャンバー/キャスターを LocalTransform で authoring できる。
// ★サスは**押すだけで引かない**。伸び側でダンパが勝った瞬間に負の力を出すと、
//   接地したまま車体を地面へ吸い付けてしまう (レイキャストサスの定番の壊れ方)。
// ★v1 の制限: 反作用を**当たった相手へ返さない** (片側のみ)。動く板の上を走らせても
//   板は沈まない。返すには相手の島・起床の配線も要るので h2 以降の判断に回す。
//
// velocity / angularVelocity を駆動し、出力フィールドも sim 状態なので **hash 対象**。
struct WheelComponent {
    // サスの静止長 [m] = 無負荷のときの「取り付け点 → 車輪中心」の距離。
    // レイの長さは restLength + radius (= 完全に伸びきった車輪の接地点まで)
    float restLength = 0.4f;
    // ばね定数 [N/m]。静止時の沈み込みは解析的に **mg/k** (h1 の試験がこれを固定する)。
    // ★硬さはサブステップで買える (M59g2-7) — 車両が substeps 8 を要求しがちなのはこれ
    float stiffness = 20000.0f;
    float damping = 2000.0f; // ダンパ [N・s/m]。縮み側・伸び側とも同じ係数 (v1)
    float radius = 0.35f;    // 車輪半径 [m]
    // 圧縮の上限 [m] (**<= 0 で無制限**)。底付きの表現で、これを超える沈み込みはばねに
    // 乗らない。バンプストップのような「底付きで急に硬くなる」挙動は入れていない —
    // それ以上沈むのを止めるのは車体自身のコライダーの仕事
    float maxCompression = 0.3f;
    // ---- 出力 (kFieldReadOnly。ソルバが毎 tick 書く = **sim 状態**) ----
    // 範型は CharacterController の moveInput(入力) / isGrounded(出力) の書き分け
    bool isGrounded = false;   // レイが車輪の接地面まで届いたか
    float compression = 0.0f; // 今の圧縮量 [m] (maxCompression でクランプ済み)
    // ---- M60h2 追加: タイヤ (末尾 append) ----
    // ★**タイヤの摩擦が効くのは車体に `Vehicle` が付いているときだけ**。Wheel 単体は
    //   「サス = 縦の支え」しか持たない。分岐ゲートをコンポーネントの有無に置いたので、
    //   Wheel だけのシーンはタイヤの演算を 1 つも通らない。
    float steerFactor = 0.0f;   // ステア入力への追従率 (前輪 1 / 後輪 0 / 逆位相なら -1)
    float driveFactor = 0.0f;   // 駆動力の配分 (FF なら前 1 / 後 0)
    float brakeFactor = 1.0f;   // 制動力の配分 (サイドブレーキを作るなら後輪だけ 1)
    // 横力の傾き [N/rad]。**スリップ角に比例し μN で頭打ち**という v1 のモデル
    // (Pacejka の魔法の公式は入れない — 係数の意味が測定値と結びつかないと調整できない)。
    // 乗用車のタイヤ 1 本で 3 万 N/rad 前後が実測の目安
    float corneringStiffness = 30000.0f;
    // タイヤの μ。接地面の材料と **sqrt(積)** で結合する (接触ソルバと同じ結合則)。
    // ゴム-乾燥路面 ~1.0 が目安 (PhysMatLibrary.h の換算表)
    float friction = 1.0f;
    // 転がり抵抗。接地面の材料と **max** で結合する (これも接触ソルバと同じ —
    // sqrt(積) だと相手が 0 の瞬間に消える)。タイヤ-舗装 0.02 が目安
    float rollingResistance = 0.02f;
    // ---- 出力 (kFieldReadOnly。ソルバが毎 tick 書く = sim 状態) ----
    // ★**見た目 (LocalTransform) は書かない**。書くとハッシュ対象が増えるので、
    //   描画側がこの 2 つを読んで車輪メッシュを回す (ラグドールのパレットと同じ
    //   「決定論の面積を広げない」判断)。回すのは M60i の描画配線。
    float steerAngle = 0.0f;    // 今の切れ角 [rad] (steer * steerFactor * maxSteerAngleDeg)
    float rotationAngle = 0.0f; // 転がりの回転角 [rad]。[-pi, pi] に折り返す
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 車両 (M60h2、TypeId 43) ----
// **車輪が力を入れる剛体と同じエンティティ (= 車体) に付ける**。役割は 2 つだけ:
// ①運転入力の置き場 ②「この剛体の車輪はタイヤの摩擦を持つ」という宣言。
//
// ★**入力を ABI ではなく sim 状態フィールドに置く**のが設計の核心。スクリプトは既存の
//   `SetComponentField` で書けるので、**車両のために ABI スロットを 1 本も足していない**
//   (前例は `CharacterControllerComponent.moveInput`)。おまけに入力が sim 状態なので
//   snapshot / .rep / タイムトラベルが**何もしなくても**運転操作を運ぶ。
// ★Vehicle が無ければ車輪はサス (縦の支え) しか出さない — タイヤの摩擦を
//   コンポーネントの有無で分岐ゲートしてある (Wheel の M60h2 の節)。
// ★v1 に**駆動系のモデルは無い** — エンジン回転もギアもデフも持たず、throttle に比例した
//   力を駆動輪へ直接入れる。トルク曲線を入れるなら「回転角を sim 状態に持っている」
//   ここから素直に伸ばせる (v1 の回転角は転がりから逆算した見た目用)。
//
// velocity / angularVelocity を駆動するので **hash 対象**。
struct VehicleComponent {
    // ---- 運転入力 (スクリプトが毎 tick 書く。**hash 対象 = sim 状態**) ----
    float steer = 0.0f;    // -1..1 (+ で右へ切る)。範囲外はクランプされる
    float throttle = 0.0f; // -1..1 (- で後退)。範囲外はクランプされる
    float brake = 0.0f;    // 0..1
    // ---- 諸元 ----
    float maxSteerAngleDeg = 30.0f; // steer=1 のときの切れ角
    float motorForce = 4000.0f;     // 駆動輪 1 本あたりの最大駆動力 [N]
    float brakeForce = 6000.0f;     // 制動輪 1 本あたりの最大制動力 [N]
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- ロープ (M60'c、TypeId 44) ----
// XPBD 変形体の第 1 号。**状態 (粒子・拘束) は XpbdBackend の池に住む** — 粒子数が
// オーサリング依存で可変なので ECS カラムに置けない (計画 supple-weaving-loom 決定台帳 3)。
// このコンポーネントはオーサリングだけを持ち、フィールドはシリアライズ対象 = hash 対象。
// ★**segmentCount を変えると池が組み直される** (粒子状態は捨てて初期配置へ戻る)。
//   length / mass / ピンは生成時に焼き込まれる値。ライブ編集が効くのは
//   compliance / damping (毎 tick コンポーネントから読む導出値) だけ。
// ★初期配置は「エンティティのワールド姿勢のローカル -Y へ直線に垂らす」。
struct RopeComponent {
    int32_t segmentCount = 16; // 距離拘束の本数。粒子は +1 本。変更 = 池の組み直し
    float length = 4.0f;       // 全長 [m]。生成時に均等割りして rest 長へ焼き込む
    float radius = 0.05f;      // 粒子の衝突/描画半径 [m] (衝突は M60'e から)
    float mass = 1.0f;         // 全質量 [kg]。粒子へ均等割り (生成時)
    float compliance = 0.0f;   // XPBD compliance = 1/k [m/N]。0 = 伸びない
    float damping = 0.0f;      // 毎 tick の速度減衰率 (Rigidbody.linearDamping と同じ規約)
    // 先頭粒子をこのエンティティのワールド位置へピンし、**毎 tick 追従**させる (生成時に確定)
    bool attachStart = true;
    // 末尾粒子を**生成時のワールド位置**へピンする (動かない点。生成時に確定)
    bool attachEnd = false;
    // 末尾の接続先 (M60'd)
    EntityID connectedEntity = kNullEntity;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 音響伝播 (M65a、計画 hushed-rippling-beacon) ----
// 背景と実測: docs/history/shaders-core-platform.md「Components.h — 音響コンポーネント」
// 共通の規約: どれも opt-in (無ければその機能は働かない)。Volume / Audio の消費は
// entity.index 最小の active な 1 個。「sim 状態」= エンジンが書く値 (Inspector は読み取り専用)

// 音のボクセル場を張る箱 (存在ゲート)。グリッドは軸平行で回転は無視。hash 対象
struct AcousticVolumeComponent {
    int32_t dimX = 64, dimY = 16, dimZ = 64; // セル数。範囲は dim*cellSize/2 の導出値
    float cellSize = 0.5f;                   // [m]。伝播速度 = cellSize * 60 / ticksPerRing
    int32_t navCellRatio = 2;                // 航法グリッドの間引き比 (音響 N セル → 航法 1 セル)
    uint32_t blockLayerMask = 0xFFFFFFFFu;   // 音を遮るコライダーのレイヤー (Raycast の mask と同じ)
    bool enabled = true;
    // ---- 残光の見た目 (M65h 追補)。描画にしか効かないが、生バイトはハッシュに載る ----
    // 減衰率 [/tick]。0 または >= 1.0 = 既定 0.995。uint8 の切り捨てで最長 ~4.25 秒
    float glowKeepPerTick = 0.0f;
    float glowIntensity = 1.0f; // ライティングへ合成する明るさ
    float glowAlbedoMix = 0.0f; // 強い残光にだけ面の albedo を混ぜる割合 [0,1]
    // N tick に 1 回だけ減衰 (0 / 1 = 毎 tick、上限 16)。~4.25 秒を超える唯一の口。位相は tick 番号
    int32_t glowDecayEveryTicks = 0;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// 音を出す口 (TypeId =46)。pending* を書くと次の音響フェーズで波が 1 本生まれ、
// エンジンが pending* を 0 へ戻す
struct AcousticEmitterComponent {
    float pendingLoudness = 0.0f; // > 0 で発音
    float pendingRadiusM = 0.0f;  // 到達距離 [m]。maxRing = radiusM / cellSize (切り捨て)
    int32_t pendingTone = 0;      // 音色 0..3 (描画の色と敵の反応の区別)
    int32_t ticksPerRing = 1;     // 波面の分周。大きいほどゆっくり広がる
    bool autoFootstep = false;    // CharacterController の移動距離から足音を自動生成
    float stepDistanceM = 0.8f;   // 足音 1 歩ぶんの移動距離 [m]
    float travelAccum = 0.0f;     // 歩幅の累積。sim 状態
    int32_t cooldownTicks = 0;    // 連続発音の下限間隔 (0 = 制限なし)
    int32_t cooldown = 0;         // 残り tick。sim 状態
    // 足音の振幅と到達距離に乗算。0 以下 = 1.0。★聴者の判定に効く = sim 入力 (.rep に影響)
    float footstepGain = 1.0f;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// 音を聞く耳 (TypeId =47)。エンジンが毎 tick 書く鏡 (PlayerInputComponent と同型)。
// ★kFieldNoSerialize を付けない — ハッシュから外れ、波の到達を replay_verify が検査できなくなる
struct AcousticListenerComponent {
    float threshold = 0.02f; // この強度未満の到達は無視する (作者が設定する唯一の値)
    // ---- 以下は sim 状態 ----
    uint64_t lastHeardTick = 0; // 0 = まだ一度も聞いていない
    DirectX::XMFLOAT3 lastHeardPos = { 0.0f, 0.0f, 0.0f }; // 推定位置 (角を曲がった音は曲がり角の側)
    float lastLoudness = 0.0f;
    EntityID lastSourceEntity = kNullEntity; // 自分の音の除外にも使う
    int32_t lastTone = 0;
    // ---- 聞かない音 (スクリプトが書く = sim 入力)。届いてから打ち消さず、配らない ----
    bool hearAgents = true;              // false = AgentBrain 持ちが出した波を聞かない
    EntityID ignoreSource = kNullEntity; // この実体が出した波を聞かない
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// 光に寄る目 (M65f、TypeId =48)。光源は既存の LightComponent (hash 対象 = 光の設置が sim 入力)
struct LightSeekerComponent {
    float attractRadius = 12.0f; // この距離までの光を見る [m]
    float minIntensity = 0.05f;  // これ未満の光は見えない
    // ---- 以下は sim 状態 ----
    EntityID nearestLight = kNullEntity;
    DirectX::XMFLOAT3 nearestPos = { 0.0f, 0.0f, 0.0f };
    float nearestStrength = 0.0f;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// 敵の共通思考 (M65f、TypeId =49)。5 状態固定。性格づけ = 載っているセンサーとこのフィールド値
struct AgentBrainComponent {
    int32_t state = 0;      // 0=巡回 1=警戒 2=探索 3=追跡 4=帰還。sim 状態
    int32_t stateTicks = 0; // 現在状態に入ってからの tick。sim 状態
    DirectX::XMFLOAT3 home = { 0.0f, 0.0f, 0.0f };   // 帰還先 (初回 Update で現在地を焼く)
    DirectX::XMFLOAT3 target = { 0.0f, 0.0f, 0.0f }; // sim 状態
    int32_t alertTicks = 30;     // 警戒 (自分の波を止める) 時間
    int32_t searchTicks = 180;
    int32_t loseTicks = 120;     // 追跡を諦めるまでの無音時間
    int32_t memoryTicks = 600;   // 調べ終えた場所を覚えている時間
    float walkSpeed = 1.2f;      // [m/s] 巡回 / 探索
    float runSpeed = 3.0f;       // [m/s] 追跡
    int32_t emitEveryTicks = 45; // 自分が音を出す間隔。警戒中は出さない
    float emitLoudness = 0.35f;
    int32_t emitPhase = 0; // sim 状態
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// 音響伝播を実際の音へ差し込む調整卓 (M68a、TypeId =50)。kComponentNoHash =
// 実行中に動かしても .rep は変わらない
struct AcousticAudioComponent {
    bool enabled = true;
    // ---- リスナー場 ----
    // 96 セル = 48m。★上限を超えた音は Occluded に落ちて段差が出る (削ってもコストは変わらない)
    int32_t probeMaxRing = 96;
    // ---- 遮蔽・回折 ----
    float bendFullM = 8.0f;    // 回り込みがこの長さで LPF が床に着く
    float lpfFloor = 0.25f;    // 回折 LPF の下限 (0 = 完全に潰す)
    float occludedGain = 0.15f; // 届かない音の音量
    float occludedLpf = 0.10f;  // 同 LPF
    int32_t smoothTicks = 6;    // gain/lpf/位置の半減期 [tick]。0 = スナップ
    // ---- 部屋の残響 (M68b) ----
    float roomProbeM = 6.0f;    // 開放度を測る半径 [m]
    // ★開放度は局所の自由体積で、「部屋の隅」と「廊下の端」を区別できない (v1 の割り切り)
    float openSmall = 0.30f;    // 開放度 → 補間パラメータ t の下端
    float openLarge = 0.8f;     // 同 上端
    int32_t roomSmoothTicks = 18; // 残響の半減期 [tick]
    int32_t reverbSmall = 3;    // 狭い側のプリセット index (SmallRoom)
    int32_t reverbLarge = 6;    // 広い側 (Hall = MEDIUMHALL)
    float detourWet = 0.25f;    // Detour / Occluded に足すリバーブ送り
    // ---- 鳴る波 (M68b) ----
    float waveVolume = 1.0f;    // 波の振幅 → 音量の係数
    float minWaveVolume = 0.10f; // これ未満は鳴らさない。カーブ前の線形振幅で判定
    float waveVolumeExp = 1.0f;  // 聴感カーブ: 音量 = (振幅 × waveVolume)^waveVolumeExp
    float waveReverbSend = 0.35f;
    // ★0 = Logarithmic。逆二乗 (2) は使わない — EnergyAt はエネルギー、volume は振幅なので無音になる
    int32_t waveRolloff = 0;
    // tone 0..3 → .sound.json の名前 (または生クリップの stem)。空 = 鳴らさない
    char toneSound0[64] = {};
    char toneSound1[64] = {};
    char toneSound2[64] = {};
    char toneSound3[64] = {};
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// 発音元ごとの「波の音」(TypeId =51)。kComponentNoHash。
// 付けた = sound で鳴る (空 = 無音) / 付けない = 床材 → AcousticAudio の tone マップ。
// 選択規則の正本は AcousticAudio.cpp の ResolveWaveShotSound。足音には付けない (床材で決まる)
struct WaveSoundComponent {
    char sound[64] = {}; // .sound.json / .impact.json の名前キー。空 = 無音
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// Deep-Modal 衝突音 (M76f、TypeId=61)。**kComponentNoHash** — WaveSoundComponent と同じ音レーンで、
// sim には 1 バイトも影響しない。付けた発音元は接触のたびに CollectModalImpacts /
// AudioSourceSystem がモーダル合成 (学習済み 3D-CNN → 再帰共振器) で鳴らす。
// メッシュがまだ焼けていない (Baking/Failed/未登録) 間は WaveSound / 床材 / tone の従来経路が
// そのまま鳴る (段階移行、AcousticAudio.cpp の ResolveWaveShotSound 冒頭が焼き上がりを見て黙らせる)。
struct ModalSoundComponent {
    AssetID mesh = {};          // 空 = 自分 + 子孫の MeshRenderer から解決 (規則は ResolveModalMesh、M76j)
    float gain = 1.0f;
    float maskThreshold = 0.0f; // ≤0 は .dmnet ヘッダの既定 (DmNetHeader.maskThreshold) を使う
    int32_t cooldownTicks = 3;  // この tick 数だけ同じ発音元の再発音を止める (Played 成立時に起点を更新)
    float sizeScale = 1.0f;     // σ3 の L_obj (spec §4.1 手順 6) に追加で掛ける倍率
    float maxDistance = 30.0f;  // AudioSpatial.maxDistance (これ以遠は無音)
    bool muteWave = true;       // true: 焼き上がったら WaveSound 側の耳出しを黙らせる
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 汎用タグ (TypeId=62) ----
// エンティティに付ける「印」の集合。**タグ番号 (0..63) のビット集合**を 1 本持つ。
// 名前はプロジェクト設定 (project_settings.json の "tags") にあり、sim が見るのは番号だけ —
// 物理レイヤーと同じ規約 (名前を変えても既存シーンの参照は切れない)。
// Unity の Tag (1 物 1 個) ではなく複数持てる形にしたのは、「RT の対象」と
// 「ゲーム用の分類 (敵 / 拾える物)」を同じ物に同時に付けたいから。
// ★hash 対象 (スクリプトが HasTag / FindEntitiesWithTag で分岐する sim 入力)。ただし
//   NoSerialize なので汎用ループには乗らず、WorldHasher が mask != 0 のときだけ明示的に畳む
// ★保存はエンティティ直下キー "tagMask" (非ゼロのときだけ) — mask=0 とコンポーネント無しを
//   同値に保つため。実体の付け外しは Tags::SetOwnMask の 1 本に通すこと
// ★判定の規則は Tags.h の 1 本きり。描画 (RT のフィルタ) は祖先のタグも継承して見るが、
//   スクリプトの HasTag は自分のタグだけを見る — 理由は Tags.h の EffectiveTagMask
inline constexpr int kMaxTags = 64;
struct TagComponent {
    uint64_t mask = 0; // bit i = タグ i を持つ
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 水面波 (TypeId=63) ----
// 三角関数 (Gerstner 波) によるリアルな水面波パラメータ。
// 頂点シェーダーでの水面変位と法線計算、および物理浮力 (Buoyancy) との動的波高連動を担当する。
// 水面の高さ = 持ち主エンティティのワールド y + baseHeight + 波 (描画と浮力で共通)。
// 波はワールド xz で評価するので、エンティティの x/z 移動と Y 軸回転は平面の置き場所だけに効く。
// X/Z 軸回りに傾けた水面は非対応 (描画は傾くが、浮力は水平面・+Y 向きのまま)
struct WaterWaveComponent {
    static constexpr int kMaxWaves = 4;

    bool enabled = true;
    float baseHeight = 0.0f;     // エンティティのワールド y からの基準水面の高さ [m]
    float overallScale = 1.0f;   // 全体波高スケール
    float timeScale = 1.0f;      // 時間倍率
    int32_t waveCount = 4;       // 有効な波の本数 (1〜4)
    bool affectBuoyancy = true;  // 浮力 (Buoyancy) と連動するか

    // 波 0 (主うねり: ゆったりとした大きなうねり)
    float wave0Amplitude = 0.18f;
    float wave0Wavelength = 24.0f;
    float wave0Speed = 0.8f;
    float wave0DirAngle = 20.0f;
    float wave0Steepness = 0.20f;

    // 波 1 (風波: なだらかな中波)
    float wave1Amplitude = 0.10f;
    float wave1Wavelength = 14.0f;
    float wave1Speed = 1.0f;
    float wave1DirAngle = 55.0f;
    float wave1Steepness = 0.18f;

    // 波 2 (細波: 穏やかな補助波)
    float wave2Amplitude = 0.05f;
    float wave2Wavelength = 8.0f;
    float wave2Speed = 1.2f;
    float wave2DirAngle = -35.0f;
    float wave2Steepness = 0.15f;

    // 波 3 (小波: ごくわずかな水面の揺らぎ)
    float wave3Amplitude = 0.02f;
    float wave3Wavelength = 4.0f;
    float wave3Speed = 1.4f;
    float wave3DirAngle = 110.0f;
    float wave3Steepness = 0.12f;

    // 水面レンダリング用マテリアル・光学設定
    DirectX::XMFLOAT4 deepColor = { 0.02f, 0.08f, 0.18f, 0.85f };    // 深水色
    DirectX::XMFLOAT4 shallowColor = { 0.10f, 0.35f, 0.45f, 0.60f }; // 浅水色
    float foamStrength = 0.15f;  // 波頭の白波強度 (穏やかな水面)
    float fresnelPower = 4.0f;   // フレネル反射係数
    float smoothness = 0.95f;    // 滑らかさ (スペキュラ)
    float pad = 0.0f;

    // M79 sub-05: 水面をサーフェスシェーダ (*.surface.hlsl の .mat.json) で描く差し替え口。
    // 描画専用 — 浮力 (Buoyancy) の式・時計には一切関与せず、WorldHash にも畳まない
    // (kFieldNoHash、Components.cpp)。null = 従来どおり組込み WaterPass (water_surface.hlsl) で描く
    AssetID surfaceMaterial = {};

    // 波の時計 = 物理が進めたシミュレーション tick 数 (60Hz 固定、PhysicsSystem が tick ごとに +1)。
    // 浮力も水面の描画も「timeTicks / 60 秒」を使う (描画フレーム数や実時間では進めない)。
    // コンポーネントに置くので WorldHash・SimSnapshot・シーン JSON に載り、Play 開始 (JSON 読み直し)・
    // 巻き戻し・分岐実行で位相が自動で揃う (プロセス内の累積時刻だった頃はリプレイが割れた)
    int32_t timeTicks = 0;

    static inline ComponentTypeId sTypeId = kInvalidComponentType;

    // 波の時刻 [秒] (timeScale を掛ける前)。浮力の評価時刻
    float TimeSeconds() const { return static_cast<float>(timeTicks) * (1.0f / 60.0f); }

    // 実際に使う波の本数 (1〜kMaxWaves)。範囲の制限は Inspector の UI にしか無く、シーン JSON や
    // スクリプトから範囲外が入りうるので、読む側は必ずこれを通す (物理と描画で同じ規則にする。
    // 5 以上をそのまま使うと浮力が波配列の範囲外を読んで非決定になる)
    int32_t ClampedWaveCount() const
    {
        return waveCount < 1 ? 1 : (waveCount > kMaxWaves ? kMaxWaves : waveCount);
    }

    // GerstnerWave 配列への展開ヘルパー
    void ExtractWaves(GerstnerWave* outWaves, int maxOut) const
    {
        if (!outWaves || maxOut <= 0) return;
        if (maxOut >= 1) outWaves[0] = { wave0Amplitude, wave0Wavelength, wave0Speed, wave0DirAngle, wave0Steepness };
        if (maxOut >= 2) outWaves[1] = { wave1Amplitude, wave1Wavelength, wave1Speed, wave1DirAngle, wave1Steepness };
        if (maxOut >= 3) outWaves[2] = { wave2Amplitude, wave2Wavelength, wave2Speed, wave2DirAngle, wave2Steepness };
        if (maxOut >= 4) outWaves[3] = { wave3Amplitude, wave3Wavelength, wave3Speed, wave3DirAngle, wave3Steepness };
    }
};

// ---- 破壊 (Destructible、TypeId=64、M80f) ----
// 「壊せる物」のルート。事前生成 (BuildFracturePieces) で子として破片 (FracturePiece) の
// 複合を組む。焼きの入力欄 (fractureAsset 以外) は**焼き直しにだけ**効く — 実行時の破断は
// `.mfrac` (FractureLibrary) の中身を正とし、ここの pieceCount 等を直接は見ない。
// hash 対象: broken / detachedCount は割れたかどうかを表す sim 状態
struct DestructibleComponent {
    AssetID fractureAsset = {};    // .mfrac (spec §4.2)
    int32_t pieceCount = 16;       // 焼き直しの目安値 (2..256)
    uint32_t seed = 1;             // 焼き直しの分割 seed
    int32_t openMeshMode = 0;      // 0=拒否 1=ボクセル化を許容 (焼き直しにだけ効く)
    // ボクセルの最長辺セル数 (焼き直しにだけ効く)。Inspector の選べる範囲は 16..72
    // (bench.md 参照)。クランプ自体は FractureVoxel.h の 16..256 のまま
    int32_t voxelResolution = 32;
    AssetID innerMaterial = {};    // 断面 (_cap) のマテリアル。null = ルートのもの
    // 接着の基準強度 [N]。既定値の根拠は plans/m80-destruction/bench.md
    // (質量が変われば範囲も変わるので調整すること)
    float strength = 70.0f;
    int32_t afterBreak = 0;        // 割れた後の挙動 0..5 (spec §4.1)
    int32_t afterBreakTicks = 300; // 挙動 1/2/3 の開始までの tick
    int32_t fadeTicks = 60;        // 挙動 2/3 の長さ (tick)
    int32_t maxDebris = 64;        // 挙動 5 の上限 (この Destructible だけの上限)
    bool broken = false;           // 一度でも割れたか。sim 状態
    int32_t detachedCount = 0;     // 分かれた塊の累計 (ReadOnly、sim 状態)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 破片 (FracturePiece、TypeId=65、M80f) ----
// Destructible の直子。1 個が `.mfrac` の破片 1 個に対応する。root と index は生成時に固定し
// 以後書き換えない (書き換えると資産との対応が壊れる)。全欄 hash 対象
struct FracturePieceComponent {
    EntityID root = kNullEntity; // Destructible を持つルート
    int32_t index = 0;           // .mfrac の破片 index
    uint32_t brokenBonds = 0;    // 隣接表の k 番目が切れていれば bit k
    float damage = 0.0f;         // ApplyFractureDamage の蓄積
    int32_t releaseTicks = -1;   // 分かれてからの tick (リーダーだけが進める。-1 = 未分離)
    int32_t phase = 0;           // 割れた後の段階 (0 通常 / 1 沈み・縮み中)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- レイトレ適用 (RayTracing、TypeId=66) ----
// この物 (と子孫) に RT を効かせるかの個別設定。**kComponentNoHash** — 描画専用レーン。
// 各欄は 継承 / ON / OFF の 3 状態で、判定規則は RtScope.h の ResolveRtScope 1 本きり:
//   自分 → 祖先の順に最初の ON/OFF → タグ規則 (project_settings.json) → 既定 OFF
// 継承を 3 状態目に持つのは、FBX のようにメッシュが子孫に分かれた物をルート 1 か所で
// 切り替えつつ、特定の子だけ上書きできるようにするため
inline constexpr int32_t kRtScopeInherit = 0;
inline constexpr int32_t kRtScopeOn = 1;
inline constexpr int32_t kRtScopeOff = 2;
struct RayTracingComponent {
    int32_t inScene = kRtScopeInherit;  // BVH に入る (反射に映る / RT の影を落とす)
    int32_t receiver = kRtScopeInherit; // RT の GI / 影 / 反射を受ける面
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- NavMesh Surface (M82b) ----
// エリア ID は 0..15。0 = 歩行可 (コスト 1)、1 = 歩行不可、2 = Jump。areaCosts は Surface のエリアごとのコスト
inline constexpr int32_t kNavAreaCount = 16;

// NavMeshLink の渡り方 (traversal)
namespace navlinktraversal {
enum : int32_t {
    kLinear = 0, // 入口から出口へ一定速度の直線
    kJump = 1,   // 放物線 (頂点が jumpHeight だけ高い)
    kManual = 2, // 入口で止まり、Agent.linkComplete が立つまで待つ (status = OnLink)
};
} // namespace navlinktraversal

// ナビメッシュのベイク範囲と設定。ベイク結果 (.mnav) は navAsset が GUID で指す。
// hash 対象 = 設定値と navAsset。表示フラグだけ kFieldNoHash (描画専用)。
// ベイク寸法 (agentRadius 等) はベイク時の定数で、実行時の CharacterController とは別物 (M82 spec 2. #6)
struct NavMeshSurfaceComponent {
    int32_t agentTypeId = 0;                              // Agent と Surface の対応キー
    DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };      // ベイク範囲 (エンティティのローカル空間)
    DirectX::XMFLOAT3 size = { 20.0f, 10.0f, 20.0f };
    float agentRadius = 0.3f;
    float agentHeight = 1.8f;
    float maxClimb = 0.3f;       // 登れる段差 (m)。CC.stepOffset の既定と揃える。Agent の CC は stepOffset がこれ以上必要
    float maxSlopeDeg = 45.0f;   // 設定値。実効の上限は atan(maxClimb / (2 * cellSize)) にも縛られる (autoCellSize が揃える)
    float cellSize = 0.3f;       // autoCellSize が false のときだけ使う
    float cellHeight = 0.1f;
    int32_t tileSize = 48;       // 1 タイルの一辺 (セル数)。既定のセル 0.15 m で 20 x 20 m が 3 x 3 枚 (旧 32 は 5 x 5 枚で遅く大きい)
    uint32_t collectLayerMask = 0xFFFFFFFFu; // 入力にするコライダーのレイヤー集合
    float areaCosts[kNavAreaCount] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                                       1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
    AssetID navAsset = {};       // .mnav (null = 未ベイク)
    bool drawNavMesh = true;     // 輪郭の描画 (kFieldNoHash)
    bool drawTileBounds = false; // タイル境界の描画 (kFieldNoHash)
    bool drawAgentPaths = true;  // この Surface の Agent の経路 (コリドーの角) の描画 (kFieldNoHash、M82c)
    bool autoCellSize = true;    // true: セルを agentRadius / maxClimb / maxSlopeDeg から決める (NavResolveCellSize)
    bool drawNavMeshFill = true; // 半透明の塗りの描画 (kFieldNoHash、M82e)
    bool drawObstacles = true;   // 実行時に NavMesh を切り抜いている障害物の枠線の描画 (kFieldNoHash、M82f)
    bool drawLinks = true;       // NavMeshLink の線 (入口 -> 出口と矢印) の描画 (kFieldNoHash、M82h)
    // ---- Link の自動生成 (M84e、Unity の Generate Links) ----
    // ベイクの最後にナビメッシュの外周を調べ、飛び降り・飛び越えの Link を .mnav に焼く。グループ (M84b) では leader の値を使う
    bool generateLinks = false;
    float dropHeight = 2.0f;     // 飛び降りられる高さ (m)。Agent Type の写し
    float jumpDistance = 1.0f;   // 飛び越えられる隙間の幅 (m、縁から縁)。Agent Type の写し
    // 生成した Link の渡り方。ベイクには入らず、渡り始めに読む (変えても再ベイクは要らない)
    int32_t generatedLinkTraversal = navlinktraversal::kJump;
    float generatedLinkSpeed = 3.5f;
    float generatedLinkJumpHeight = 0.5f;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// NavMeshAgent の実行状態 (status)。Link の渡り中は OnLink (M82h)
namespace navagentstatus {
enum : int32_t {
    kIdle = 0,     // 目的地なし
    kMoving = 1,
    kArrived = 2,  // 目的地 (部分経路なら届く限りの最寄り) に着いた
    kNoPath = 3,   // 始点か目的地がナビメッシュに乗らない / 経路探索の失敗
    kOnLink = 4,
    kInactive = 5, // 動かせない (CC が無い・Surface が無い・容量超過など)
    kStuck = 6,    // 経路の残りを一定 tick 縮められない (表示と通知だけ。押し続け、前進が戻れば Moving)
};
} // namespace navagentstatus

// ナビメッシュ上を目的地へ歩くエージェント (M82c)。**CharacterController 必須**: NavSystem が
// dtCrowd で求めた速度を CharacterController.moveInput へ書き、重力・接地・衝突は CC が担う。
// 同じエンティティに AgentBrain があれば、後に走る NavSystem の moveInput が勝つ。
// hash 対象 (実行状態の status / remainingDistance / pathPartial は NavSystem が毎 tick 書く sim 状態)。
// destination は ABI の Get/SetComponentField で書ける
struct NavMeshAgentComponent {
    int32_t agentTypeId = 0;        // 同じ値の Surface に乗る
    float speed = 3.5f;             // 最高速度 (m/s)
    float acceleration = 8.0f;      // 最大加速度 (m/s^2)
    float angularSpeedDeg = 360.0f; // 進行方向への旋回速度 (度/秒)。0 なら回転しない
    float stoppingDistance = 0.1f;  // 目的地までこの距離以内で Arrived
    float radius = 0.3f;            // 回避用の半径
    float height = 1.8f;
    int32_t avoidanceQuality = 2;   // 0 = 回避なし (すり抜ける) / 1..3 = 回避の品質 (大きいほど重い)
    DirectX::XMFLOAT3 destination = { 0.0f, 0.0f, 0.0f };
    bool hasDestination = false;
    // ---- 実行状態 (kFieldReadOnly) ----
    int32_t status = navagentstatus::kIdle;
    float remainingDistance = 0.0f; // 経路に沿った残りの距離の見積り
    bool pathPartial = false;       // 目的地まで届かず、届く限りの最寄りへ向かっている
    uint32_t areaMask = 0xFFFFFFFFu; // 歩いてよいエリアの集合 (ビット i = エリア i、M82g)。0 = どこも歩けない
    // ---- Link の渡り (M82h) ----
    bool linkComplete = false;       // Manual の Link で止まっている間に true を書くと、出口へ移って渡り終える (NavSystem が false に戻す)
    DirectX::XMFLOAT3 linkStart = { 0.0f, 0.0f, 0.0f }; // 渡っている Link の入口 (ワールド。kFieldReadOnly、渡っていない間は前回の値)
    DirectX::XMFLOAT3 linkEnd = { 0.0f, 0.0f, 0.0f };   // 同じく出口
    // ---- エリアのフィルタ (M84c) ----
    AssetID navFilter = {}; // .navfilter.json。Surface の areaCosts を上書きし、通れないエリアを足す (null = Surface のまま)
    // ---- 細かい制御 (M84d、Unity の NavMeshAgent と同じ意味) ----
    bool isStopped = false;          // 目的地と経路を保ったまま、加速度に従って減速して止まる (Stuck にはならない)
    bool autoBraking = true;         // 経路の終点の手前 (半径の 2 倍) で減速する。false なら最高速度のまま着く
    int32_t avoidancePriority = 50;  // 0..99。小さいほど優先: 近傍との組で避ける量を (自分+1) : (相手+1) で分ける
    float separationWeight = 2.0f;   // 近傍の Agent から離れようとする強さ (回避の品質 1 以上で効く)
    bool updatePosition = true;      // false: moveInput を書かない (ルートモーション・スクリプトが desiredVelocity を見て動かす)
    bool updateRotation = true;      // false: 進行方向へ回さない
    DirectX::XMFLOAT3 desiredVelocity = { 0.0f, 0.0f, 0.0f }; // 回避後の望む速度 (kFieldReadOnly)
    DirectX::XMFLOAT3 nextPosition = { 0.0f, 0.0f, 0.0f };    // Nav がこの tick に進めた足元の位置 (ワールド。kFieldReadOnly)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};


// NavMeshObstacle の形 (shape)
namespace navobstacleshape {
enum : int32_t {
    kBox = 0,
    kCylinder = 1,
};
} // namespace navobstacleshape

// ナビメッシュを動的に切り抜く障害物 (M82f)。carve が立っていると NavSystem が tick 頭に TileCache へ
// 追加・移動・撤去し、その tick の Agent の経路から新しいタイルを使う。carve が倒れていると何もしない
// (Unity の carve=false は回避専用だが、dtCrowd には動く障害物の回避が無いので対象外)。
// 形はエンティティのワールド変換に従う: Box は y 軸まわりの回転だけなら回転した箱のまま、傾いていれば回転後の AABB で切り抜く、
// Cylinder は y 軸まわりの回転を無視し、radius は max(|sx|, |sz|)・height は |sy| 倍する。
// hash 対象 (全フィールド)
struct NavMeshObstacleComponent {
    int32_t shape = navobstacleshape::kBox;
    DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };  // ローカル中心
    DirectX::XMFLOAT3 size = { 1.0f, 1.0f, 1.0f };    // Box の寸法
    float radius = 0.5f;                              // Cylinder
    float height = 1.0f;                              // Cylinder (中心から上下に半分ずつ)
    bool carve = true;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ナビメッシュの範囲内のエリアを書き換える箱 (M82g)。ベイクには焼き込まず、NavSystem が毎 tick の状態を
// TileCache の層の上へ塗る (Obstacle と同じ tick 境界の同期確定)。動かす・外す・増やすがそのまま効き、
// 同じセルに重なれば entity キーの大きい方が勝つ。形はワールド変換に従う (y 回転だけなら実形、傾けると外接 AABB)。
// area 0 = 歩行可 / 1 = 歩行不可 (その範囲は歩けなくなる) / 2 = Jump / 3..15 = ユーザー定義。
// hash 対象 (全フィールド)
struct NavMeshModifierComponent {
    DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };  // ローカル中心
    DirectX::XMFLOAT3 size = { 2.0f, 2.0f, 2.0f };
    int32_t area = 3;                                 // 0..15
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// 離れた 2 点の歩行面をつなぐ Off-Mesh Link (M82h)。start / end はローカル座標 (エンティティの変換に従う)。
// ベイクには入れず、NavSystem が毎 tick の状態を TileCache のタイルへ差し込む (Obstacle / Modifier と同じ tick 境界の同期確定)。
// 片方向 (bidirectional = false) の Link は end から start へは使われない。area は 2 = Jump が既定
// (Agent の areaMask と Surface の areaCosts がそのまま効く)。hash 対象 (全フィールド)
struct NavMeshLinkComponent {
    DirectX::XMFLOAT3 start = { -1.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 end = { 1.0f, 0.0f, 0.0f };
    float width = 1.0f;             // 両端が歩行面から外れていてもよい幅 (m)。半分が吸着半径
    bool bidirectional = true;
    int32_t area = 2;               // 0..15
    int32_t traversal = navlinktraversal::kJump;
    float traversalSpeed = 3.5f;    // Linear / Jump で渡る速さ (m/s)
    float jumpHeight = 1.0f;        // Jump の弧の高さ (m。両端の高い方からではなく、直線からの持ち上げ)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 知覚 (M83、UE の AIPerception 相当) ----

// 知覚の感覚 (ビット)。AIPercept の currentSenses / lastSenses に立つ
namespace perceptionsense {
enum : uint32_t {
    kSight = 1u << 0,
    kHearing = 1u << 1,
    kDamage = 1u << 2,
    kTouch = 1u << 3,
};
} // namespace perceptionsense

// 聴覚の判定方式 (hearingMode)
namespace hearingmode {
enum : int32_t {
    kDistance = 0, // ReportNoise を距離の減衰で判定する (壁を見ない)
    kAcoustic = 1, // 同じエンティティの AcousticListener に届いた音を聞く (壁の回り込み・遮蔽は音響に任せる)
};
} // namespace hearingmode

// 視野の前方を決めるワールド行列の軸 (AIPerception.forwardAxis)
namespace perceptionforward {
enum : int32_t {
    kZ = 0, // +Z (3D の既定)
    kX = 1, // +X (横スクロール 2D。Z 回転で向きが変わる)
};
} // namespace perceptionforward

inline constexpr int32_t kMaxPercepts = 8;
inline constexpr int32_t kMaxFactions = 32;

// 知覚している相手 1 件。PerceptionSystem だけが書く。パディングが出ないよう 8 バイト境界で並べてある (64 バイト)
struct AIPercept {
    EntityID target = kNullEntity;  // 相手。名乗らない音 (instigator 無し) は kNullEntity の 1 件にまとめる
    uint64_t lastSensedTick = 0;    // 最後に知覚した tick (有効なのは先頭 perceivedCount 件だけ)
    uint32_t currentSenses = 0;     // この tick に知覚した感覚 (perceptionsense のビット)
    uint32_t lastSenses = 0;        // 最後に知覚した tick の感覚
    DirectX::XMFLOAT3 lastSensedPos = { 0.0f, 0.0f, 0.0f }; // 最後に知覚した位置 (視覚 = 見られる点、聴覚 = 音の位置)
    float strength = 0.0f;          // 最後に知覚した強さ (視覚 1 - 距離/半径、聴覚 減衰後の音量、ダメージ 量、接触 1)
    DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f };      // 視覚で続けて見た位置から求めた速度 (予測用)
    DirectX::XMFLOAT3 predictedPos = { 0.0f, 0.0f, 0.0f };  // 見失った後の予測位置 (見えている間は lastSensedPos)
};

// 見る・聞く側 (M83)。PerceptionSystem が毎 tick 結果 (percepts) を書く。
// 前方 = エンティティのワールド行列の +Z、目 = ワールド位置 + (0, eyeHeight, 0)。
// 見えるのは AIStimulusSource を持つ相手だけで、陣営 (faction) と hostileMask で敵・味方・中立を分ける。
// 結果と保留欄は sim 状態 (hash 対象・スナップショットは World 節)
struct AIPerceptionComponent {
    // ---- 視覚 ----
    bool sightEnabled = true;
    bool hearingEnabled = true;
    bool damageEnabled = true;
    bool touchEnabled = true;
    float sightRadius = 15.0f;       // 見つける距離
    float loseSightRadius = 18.0f;   // 見えている相手を見失う距離 (sightRadius 未満なら sightRadius として扱う)
    float fovDeg = 90.0f;            // 視野角 (全角)
    float eyeHeight = 1.6f;          // 目の高さ (ワールド m、scale を掛けない)
    float autoSuccessRange = 0.5f;   // この距離以内は角度と遮蔽に関係なく見える
    uint32_t losLayerMask = 0xFFFFFFFFu; // 視線を遮るコライダーのレイヤー
    // ---- 聴覚 ----
    int32_t hearingMode = hearingmode::kDistance;
    float hearingRange = 20.0f;      // この距離より遠い音は聞こえない
    float hearingThreshold = 0.05f;  // 減衰後の音量がこれ未満なら聞こえない
    // ---- 陣営 ----
    int32_t faction = 1;             // 自分の陣営 (0..31)。既定はプレイヤー (AIStimulusSource の既定 0) の敵
    uint32_t hostileMask = 0xFFFFFFFFu; // bit i = 陣営 i は敵。自分の陣営は常に味方
    bool detectEnemies = true;
    bool detectNeutrals = false;
    bool detectFriendlies = false;
    bool hearUnaffiliated = true;    // AIStimulusSource を持たない音源 (投げた石など) の音も聞く
    // ---- 記憶と予測 ----
    int32_t forgetTicks = 600;       // 最後に知覚してからこの tick が過ぎた相手を忘れる
    int32_t predictionTicks = 60;    // 見失った後、最後の速度で何 tick 先まで予測するか
    bool drawDebug = true;           // Play 中に視線・最後の位置・予測位置の線を描く (kFieldNoHash)
    // ---- 結果 (PerceptionSystem が書く、読み取り専用) ----
    int32_t perceivedCount = 0;      // percepts の先頭から有効な件数
    int32_t seenCount = 0;           // この tick に見えている相手の数
    AIPercept percepts[kMaxPercepts] = {};
    // ---- 保留欄 (ReportNoise / ReportDamage が書き、次の Update が消費する) ----
    // 1 tick に届く音・ダメージは強い 1 件だけ残す (同じ強さなら先に届いた方)。スクリプトの LateUpdate や
    // OnCollision から報告しても取りこぼさないよう、報告はコンポーネントに溜めて次の Update で読む
    EntityID pendingNoiseSource = kNullEntity;
    DirectX::XMFLOAT3 pendingNoisePos = { 0.0f, 0.0f, 0.0f };
    float pendingNoiseStrength = 0.0f; // 0 = 保留なし
    EntityID pendingDamageSource = kNullEntity;
    DirectX::XMFLOAT3 pendingDamagePos = { 0.0f, 0.0f, 0.0f };
    float pendingDamageAmount = 0.0f;  // 0 = 保留なし
    // ---- 視野の前方 (M94u、末尾 append) ----
    int32_t forwardAxis = perceptionforward::kZ; // perceptionforward。2D は kX
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// 知覚される側 (M83、UE の AIPerceptionStimuliSource)。付いていないエンティティは見えない。
// プレイヤーにも付ける。陣営は AIPerception.faction と同じ番号空間
struct AIStimulusSourceComponent {
    int32_t faction = 0;             // 0..31。既定 0 = プレイヤー
    float targetHeight = 1.0f;       // 見られる点の高さ (ワールド m、エンティティ位置から上へ)
    bool sightEnabled = true;        // 見られる
    bool hearingEnabled = true;      // 自分が出した音が聞かれる
    bool touchEnabled = true;        // 触れたら気付かれる
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// BehaviorTreeComponent.status
namespace btstatus {
enum : int32_t {
    kIdle = 0,         // 動いていない (無効、または根が無い)
    kRunning = 1,
    kSucceeded = 2,    // 根が Success で終わった tick。次の tick に根からやり直す
    kFailed = 3,       // 根が Failure で終わった tick。同上
    kAssetMissing = 4, // tree の GUID が未登録 (木が読めなかった)
};
} // namespace btstatus

constexpr int kBtEntityInitialCount = 4;  // BehaviorTreeComponent の Entity キーの初期値の組の数
constexpr int kBtEntityKeyBytes = 64;     // その key 名の領域 (String64。BB のキー名は 63 バイトまで)

// ビヘイビアツリーで動くエンティティ (M85、UE の BehaviorTreeComponent + Blackboard)。
// 木と実行状態 (ブラックボード・実行中のノード) は BehaviorTreeSystem が表で持ち、BT 節に入る。
// ここにあるのは設定と、システムが毎 tick 写す表示用の値 (読み取り専用だが sim 状態なので hash 対象)
struct BehaviorTreeComponent {
    AssetID tree = {};               // .bt.json
    bool enabled = true;             // false の間は止まる (実行中なら Abort。ブラックボードは保つ)
    bool drawDebug = false;          // SceneView に実行中のタスク名などを出す (描画専用、NoHash)
    int32_t status = btstatus::kIdle;
    int32_t activeNodeId = -1;       // 実行中の一番深いノードの id。-1 = 無し
    int32_t lastAbortTick = -1;      // 最後にノードを Abort した tick。-1 = まだ無い
    // Entity キーの初期値 (木を始める / やり直すときにブラックボードへ書く)。キー名が BB に無い・Entity 型でない組、
    // 値が null の組は書かない (.bb.json の初期値はアセットなのでシーンのエンティティを指せない代わり)
    char bbEntityKey[kBtEntityInitialCount][kBtEntityKeyBytes] = {};
    EntityID bbEntityValue[kBtEntityInitialCount] = {};
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

constexpr int kMaxPatrolPoints = 32; // PatrolRouteComponent の点の数の上限

// PatrolRouteComponent.mode
namespace patrolmode {
enum : int32_t {
    kLoop = 0,     // 最後の点の次は最初の点
    kPingPong = 1, // 端で折り返す
    kOnce = 2,     // 最後の点で待ち終えたら終わる
};
} // namespace patrolmode

// 巡回ルート (M85、BT の Patrol タスクが読む)。点はこのエンティティのローカル座標で、ワールド位置は
// エンティティのワールド行列 x 点。「次の点」は巡回する側 (Patrol ノード) の状態で、ここには持たない
struct PatrolRouteComponent {
    int32_t mode = patrolmode::kLoop;
    int32_t pointCount = 0;          // points / waitTicks の先頭から有効な件数 (0..kMaxPatrolPoints)
    DirectX::XMFLOAT3 points[kMaxPatrolPoints] = {};
    int32_t waitTicks[kMaxPatrolPoints] = {}; // 点に着いてから次へ向かうまでの待ち (tick)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

constexpr int kMaxTwoBoneIkChains = 4; // TwoBoneIKComponent の鎖の数 (両手・両足)

// TwoBoneIKComponent の鎖の mode
namespace twoboneikmode {
enum : int32_t {
    kOff = 0,
    kPosition = 1,         // 先端の位置だけ合わせる
    kPositionRotation = 2, // 先端の回転も目標の回転に合わせる
    // 足の接地 (M89m): 目標は使わず、先端の真下の地面へアニメの高さのまま置く (FootIkSystem)。
    // 地面が足元の面より低い足があれば、骨盤を pelvisMaxDrop まで下げて届かせる。
    // 足首の向きは地面の傾きに揃える (M89q、footMaxTilt まで)
    kGround = 3,
};
} // namespace twoboneikmode

// 2 ボーン IK (M89l)。SkinnedMesh と同じエンティティに付ける。鎖ごとに先端ジョイントを名前で指し、
// 中間 = その親、根 = 中間の親を回して先端を目標へ届かせる。TwoBoneIkSystem が毎 tick 目標をメッシュの空間へ直して
// SkinnedMesh のポーズ入力 (poseIk) に書き、SampleSkinnedLocals の最後で解く (描画・部位追従が同じ姿勢を使う)。
// ラグドールの作動中は解かない。hash 対象 (目標は sim の入力)。スクリプトは SetComponentField で鎖の欄を書く
struct TwoBoneIKComponent {
    struct Chain {
        char endJoint[64] = {};        // 先端のジョイント名 (手首・足首)
        int32_t mode = twoboneikmode::kOff;
        // 目標: target が有効ならそのエンティティのローカル座標の点 targetPosition (と、そのワールド回転 × targetRotation)。
        // 無効ならワールドの点 targetPosition (とワールド回転 targetRotation)
        EntityID target = kNullEntity;
        DirectX::XMFLOAT3 targetPosition = { 0.0f, 0.0f, 0.0f };
        DirectX::XMFLOAT4 targetRotation = { 0.0f, 0.0f, 0.0f, 1.0f };
        // 中間 (肘・膝) を曲げる側の点。このエンティティのローカル座標。(0, 0, 0) = 今のポーズの曲げ面のまま
        DirectX::XMFLOAT3 poleHint = { 0.0f, 0.0f, 0.0f };
        float weight = 1.0f; // 0..1
    };
    Chain chains[kMaxTwoBoneIkChains] = {};
    // ---- 足の接地 (M89m、mode = kGround の鎖だけが使う) ----
    char pelvisJoint[64] = {};       // 下げる骨盤のジョイント名。空 = 親の無い最初のジョイント
    float pelvisMaxDrop = 0.3f;      // 骨盤を下げる上限 (m、ワールド)
    float groundProbe = 0.5f;        // 足元の面の上下この距離 (m) の範囲で地面を探す
    uint32_t groundLayerMask = 0xFFFFFFFFu; // 地面として当てるコライダーのレイヤー
    // 足首を地面の傾きに揃えて傾ける上限 (M89q)。勾配 (水平 1 に対する高さ。1 = 45 度) で持つのは、
    // 角度だと上限で切るのに tan / acos が要るため (ADR-027 決定 17)。0 以下 = 揃えない (足首はアニメの向きを脚が運ぶまま)
    float footMaxTilt = 1.0f;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 2D スプライト (M94、TypeId=81) ----
// 横スクロール 2D (XY 平面、+Z が奥) 用のスプライト。**無ければ何も描かない** (opt-in)。描画専用なので
// **kComponentNoHash**。SpriteRenderer (VFX 用ビルボード) とは別物で、Sprite2DRenderer / Sprite2DPass が
// ソート層 → orderInLayer → entity.index の整数キーで描く (viewZ は見ない)。
// drawMode 以降の欄は後続サブ (Sliced / Tiled / マスク / ライト / マテリアル) が使う。生バイトを伸ばさないため先に置いてある
struct Sprite2DComponent {
    AssetID sprite = {};                           // SpriteLibrary の AssetID (スライス or テクスチャ全面)。空 = マゼンタ
    DirectX::XMFLOAT4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
    DirectX::XMFLOAT2 size = { 1.0f, 1.0f };       // Sliced / Tiled のワールド寸法
    int32_t drawMode = 0;                          // 0 Simple / 1 Sliced / 2 Tiled
    int32_t sortingLayerId = 0;                    // SortingLayers の id
    int32_t orderInLayer = 0;
    int32_t maskInteraction = 0;                   // 0 None / 1 VisibleInside / 2 VisibleOutside
    AssetID material = {};                         // 空 = 内蔵
    AssetID normalMap = {};
    bool flipX = false;                            // pivot まわりに左右反転
    bool flipY = false;
    bool lit = true;                               // 2D ライトの対象にする
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 2D ソートグループ (M94、TypeId=82) ----
// 子孫の Sprite2D を 1 つの塊として、この層 / 順序の位置へ並べる (最も近い祖先が勝つ)。塊の内側は各スプライト自身のキー。
// 描画専用なので **kComponentNoHash**
struct SortingGroup2DComponent {
    int32_t sortingLayerId = 0;
    int32_t orderInLayer = 0;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 2D スプライトマスク (M94、TypeId=83) ----
// alpha >= alphaCutoff の画素にステンシル 1 を書く (色は書かない)。マスクは Sprite2D と一緒に整列し、自分の位置より後に描かれる
// maskInteraction != 0 のスプライトだけが効く。range は orderInLayer の範囲で、範囲外のスプライトはマスクされない。
// 描画専用なので **kComponentNoHash**
struct SpriteMask2DComponent {
    AssetID sprite = {};
    float alphaCutoff = 0.5f;
    int32_t sortingLayerId = 0;
    int32_t orderInLayer = 0;
    int32_t rangeBack = (std::numeric_limits<int32_t>::min)();  // この orderInLayer 以上のスプライトが対象
    int32_t rangeFront = (std::numeric_limits<int32_t>::max)(); // この orderInLayer 以下のスプライトが対象
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 2D タイルマップ (M94、TypeId=84) ----
// .tilemap.json (セル配列はアセットが初期値) をエンティティに置く。原点 = エンティティのワールド位置 (セル (0,0) の左下)、
// ワールドの回転・スケールは無視する。hash 対象 (sim 入力。衝突 = sub-11 とセル書き換えが sim に効く)。
// 描画は Sprite2DRenderer がチャンクごとに頂点列を焼いて Sprite2D と同じ整列に混ぜる
struct TilemapComponent {
    AssetID tilemap = {};              // TilemapLibrary の AssetID
    int32_t layer = 0;                 // タイル衝突の所属レイヤー 0..31 (Collider.layer と同じ)
    uint32_t mask = 0xFFFFFFFFu;       // 衝突相手レイヤーのビット集合
    float friction = 0.5f;             // タイル衝突の摩擦係数
    AssetID physMaterial = {};         // .physmat.json (空 = 未割当)
    bool showCollision = false;        // Scene View に衝突の箱を引く (kFieldNoHash、描画専用)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 2D ライト (M94、TypeId=85) ----
// Sprite2DRenderer が収集し、Sprite2DPass が RGBA16F のライトバッファへ加算して lit なスプライトに乗算する。
// 向きはエンティティの Z 回転。描画専用なので **kComponentNoHash**。
// shadows = ShadowCaster2D の影を受ける (Global には効かない)、shadowStrength = 影の濃さ、
// normalMapDistance = 法線マップ付きスプライトの N·L に使う、ライトの平面からの高さ
namespace light2dtype {
inline constexpr int32_t kGlobal = 0;   // 画面全体を一様に照らす
inline constexpr int32_t kSpot = 1;     // 円 / 扇形 (半径と角度の減衰)
inline constexpr int32_t kFreeform = 2; // 多角形 (points) と外縁のグラデーション
inline constexpr int32_t kSprite = 3;   // スプライトの形そのもの
} // namespace light2dtype
inline constexpr int32_t kLight2DMaxPoints = 16;

struct Light2DComponent {
    int32_t type = light2dtype::kGlobal;
    DirectX::XMFLOAT4 color = { 1.0f, 1.0f, 1.0f, 1.0f }; // rgb だけ使う
    float intensity = 1.0f;
    uint32_t targetLayerMask = 0xFFFFFFFFu;        // bit = ソート層の安定 id。立っている層のスプライトだけ照らす
    float innerRadius = 0.0f;                      // Spot: この半径までは減衰しない
    float outerRadius = 3.0f;                      // Spot: この半径で 0
    float innerAngleDeg = 360.0f;                  // Spot: 扇の全角。outer が 360 以上なら全周
    float outerAngleDeg = 360.0f;
    float falloff = 1.0f;                          // Spot: 半径方向の減衰の指数 (1 = 線形)
    int32_t pointCount = 0;                        // Freeform
    DirectX::XMFLOAT2 points[kLight2DMaxPoints] = {}; // Freeform: ローカル座標
    float falloffWidth = 0.5f;                     // Freeform: 外縁のグラデーション幅 (ワールド単位)
    AssetID sprite = {};                           // Sprite
    bool shadows = false;
    float shadowStrength = 1.0f;
    float normalMapDistance = 1.0f;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 2D シャドウキャスター (M94、TypeId=86) ----
// shadows が立った Light2D の影を落とす多角形。source 0 = 同じエンティティの Collider の形 (Box は 4 点、
// Sphere は 16 角、Polygon2D は点列。それ以外は影なし)、1 = points。描画専用なので **kComponentNoHash**
namespace shadowcaster2dsource {
inline constexpr int32_t kCollider = 0;
inline constexpr int32_t kPoints = 1;
} // namespace shadowcaster2dsource
inline constexpr int32_t kShadowCaster2DMaxPoints = 16;

struct ShadowCaster2DComponent {
    int32_t source = shadowcaster2dsource::kCollider;
    bool selfShadow = false;   // false = 自分の多角形の内側は影にしない (箔自身は明るいまま)
    bool castsShadows = true;
    int32_t pointCount = 0;    // source 1
    DirectX::XMFLOAT2 points[kShadowCaster2DMaxPoints] = {}; // source 1: ローカル座標
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 2D 視差 (M94、TypeId=87) ----
// 同じエンティティの Sprite2D をカメラ位置に応じてずらす。描画位置 = pos + (cam.xy - pos.xy) * (1 - factor)
// (0 = カメラに固定、1 = 通常)。repeat は正射影の表示範囲を覆う枚数だけ複製する (透視カメラでは複製しない)。
// 描画専用なので **kComponentNoHash**
struct Parallax2DComponent {
    DirectX::XMFLOAT2 factor = { 1.0f, 1.0f };
    bool repeatX = false;
    bool repeatY = false;
    DirectX::XMFLOAT2 repeatSize = { 0.0f, 0.0f }; // 繰り返しの間隔 (ワールド単位)。0 = スプライト寸法
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 2D 折れ線 / 多角形 (M94、TypeId=88) ----
// points (ローカル XY) を幅 width の帯にして描く (継ぎ目はマイター、鋭すぎればベベル。端は平ら)。
// fill は点列を閉じた多角形として color で塗る (帯の下)。texture が空なら白。
// Sprite2D と同じソートキーで並ぶ。描画専用なので **kComponentNoHash**
inline constexpr int32_t kLine2DMaxPoints = 32;
struct Line2DComponent {
    int32_t pointCount = 2;
    DirectX::XMFLOAT2 points[kLine2DMaxPoints] = { { -1.0f, 0.0f }, { 1.0f, 0.0f } };
    float width = 0.1f;
    DirectX::XMFLOAT4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
    AssetID texture = {};
    bool loop = false;
    bool fill = false;
    int32_t sortingLayerId = 0;
    int32_t orderInLayer = 0;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 2D スプライトシェイプ (M94、TypeId=89) ----
// points (ローカル XY、最大 24 点) を輪郭にして、profile (.spriteshape.json) の縁スプライトを輪郭に沿って敷き、
// closed なら fill も塗る。smooth は Catmull-Rom で 1 区間 8 分割する。
// collider は輪郭を静的な辺の箱として物理へ供給する (oneWay は上から乗る床だけ受け止める)。
// 点列が物理の入力になるので **hash 対象** (kComponentNoHash を付けない)
inline constexpr int32_t kSpriteShape2DMaxPoints = 24;
struct SpriteShape2DComponent {
    AssetID profile = {};
    int32_t pointCount = 2;
    DirectX::XMFLOAT2 points[kSpriteShape2DMaxPoints] = { { -2.0f, 0.0f }, { 2.0f, 0.0f } };
    bool closed = false;
    bool smooth = false;
    bool collider = false;
    bool oneWay = false;
    int32_t sortingLayerId = 0;
    int32_t orderInLayer = 0;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 2D エフェクター (M94、TypeId=90) ----
// 同じエンティティの ColliderComponent を領域にして、領域に重なる plane2D の非 kinematic 剛体へ力を足す。
// Area / Point / Buoyancy は毎サブステップの外力、Surface は接触解決の段で接線の目標速度になる
// (Surface の領域は ソリッドな Collider の静的 / kinematic の面。トリガーは接触を作らない)。
// sim の入力なので **hash 対象**
namespace effector2dtype {
inline constexpr int32_t kArea = 0;     // 一定の力 force [N]
inline constexpr int32_t kSurface = 1;  // 接触面が surfaceSpeed [m/s] で動く (ベルトコンベア)
inline constexpr int32_t kBuoyancy = 2; // 領域の天面を水面にした浮力 + 水中抗力
inline constexpr int32_t kPoint = 3;    // 領域中心への力 (magnitude が負なら反発)
inline constexpr int32_t kCount = 4;
} // namespace effector2dtype
struct Effector2DComponent {
    int32_t type = effector2dtype::kArea;
    DirectX::XMFLOAT2 force = { 0.0f, 0.0f }; // Area: 一定の力 [N] (ワールド XY)
    float surfaceSpeed = 2.0f;                // Surface: 接触面の速度 [m/s]。+X をエンティティの Z 回転で回した向き
    float density = 1000.0f;                  // Buoyancy: 流体密度 [kg/m^3]
    float drag = 1.0f;                        // Buoyancy: 水中抗力 (没水割合で按分する線形抗力係数 [1/s])
    float magnitude = 10.0f;                  // Point: 中心への力 [N]。負で反発
    bool useMask = false;                     // true なら mask のレイヤーの剛体だけを対象にする
    uint32_t mask = 0xFFFFFFFFu;              // 対象レイヤー (Collider.layer のビット)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 2D グリッド A* エージェント (M94、TypeId=91) ----
// tilemap の collision レイヤーの歩行可能セルを A* で歩き、同じエンティティの plane2D な CharacterController の
// moveInput.x / jumpSpeed を書く (GridNavSystem、NavMeshAgent と同じ位相)。status は navagentstatus の値を流用する。
// 経路はコンポーネントに持たない (導出値。毎 tick 同じ入力から同じ経路が引ける)。sim の入力・出力なので **hash 対象**
struct GridAgent2DComponent {
    EntityID tilemap = kNullEntity;       // 経路を引く Tilemap を持つエンティティ
    DirectX::XMFLOAT3 destination = { 0.0f, 0.0f, 0.0f };
    bool hasDestination = false;
    float speed = 3.0f;                   // 歩く速さ (m/s)
    int32_t maxJumpHeight = 2;            // 登れる段差 (セル)
    int32_t maxJumpLength = 3;            // 越えられる水平距離 (セル)
    float jumpSpeed = 8.0f;               // ジャンプ辺の始点で CC.jumpSpeed に書く値 (m/s)
    int32_t replanInterval = 30;          // 経路を引き直す間隔 (tick)。0 = 目的地が変わったときだけ
    // ---- 実行状態 (kFieldReadOnly) ----
    int32_t status = navagentstatus::kIdle;
    int32_t nextCellX = 0;                // 向かっている次のセル
    int32_t nextCellY = 0;
    // ---- 経路の追従に要る状態 (kFieldHidden | kFieldReadOnly)。経路そのものは持たず、1 つ先のセルだけ覚える ----
    bool hasPlan = false;                 // goalCell に対して計画済み (status が Arrived / NoPath でも立つ)
    int32_t planAge = 0;                  // 計画してからの tick
    int32_t goalCellX = 0;                // 計画したときの目的地セル (置き換え前)。変わったら引き直す
    int32_t goalCellY = 0;
    int32_t stuckTicks = 0;               // 次のセルへ近づけていない tick
    float bestDistance = 0.0f;            // 次のセルへの距離の最良値 (進展の基準)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 2D カメラ追従 (M94、TypeId=92) ----
// 同じエンティティの Camera の LocalTransform.position.xy を、物理の後・Transform の前の tick 位相で書く
// (Camera2DFollowSystem)。カメラはルート前提 (親があっても親の逆変換はしない)。z は触らない。
// 画面寸法を sim に持ち込まないため、境界のクランプは Camera.orthoSize と boundsAspect で半幅半高を決める。
// カメラ位置 (LocalTransform) を決める sim の入力なので **hash 対象**
struct Camera2DFollowComponent {
    EntityID target = kNullEntity;
    DirectX::XMFLOAT2 offset = { 0.0f, 0.0f };
    DirectX::XMFLOAT2 deadZone = { 0.0f, 0.0f };  // 半幅・半高。0 = 無し
    DirectX::XMFLOAT2 damping = { 0.15f, 0.15f }; // 0..1。1 tick で desired へ詰める割合
    float lookAheadX = 0.0f;                      // 対象の速度 x の符号 × この距離を desired に足す
    bool useBounds = false;
    DirectX::XMFLOAT2 boundsMin = { -10.0f, -10.0f };
    DirectX::XMFLOAT2 boundsMax = { 10.0f, 10.0f };
    EntityID boundsFromTilemap = kNullEntity;     // 有効な Tilemap なら、その衝突レイヤーの外接矩形が boundsMin/Max の代わり
    float boundsAspect = 16.0f / 9.0f;            // クランプに使う画面の縦横比 (半幅 = orthoSize × この値)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- ピクセルパーフェクトカメラ (M94、TypeId=93) ----
// 主カメラ (正射影) のエンティティに付ける。画面に整数倍で収まる zoom を決め、orthoSize の有効値を上書きする
// (pixelperfect2d::Compute)。upscaleRT なら低解像度 RT に描いて整数倍に拡大し、TAA と FXAA は止める。
// 描画専用なので **kComponentNoHash**
struct PixelPerfectCamera2DComponent {
    int32_t assetsPPU = 100;      // スプライトの 1 ワールド単位あたりのピクセル数
    int32_t refResolutionX = 320; // 基準解像度
    int32_t refResolutionY = 180;
    bool upscaleRT = true;        // true: 低解像度 RT に描いて整数倍拡大 / false: 解像度そのままで orthoSize だけ合わせる
    bool pixelSnapping = false;   // Sprite2D の頂点とカメラ位置を 1/assetsPPU の格子へ丸める (描画のみ)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 手触りの発火 (M94d、ADR-035、TypeId 94。GitHub 側では 81) ----
// コードを書かずに手触りを鳴らす口: このエンティティの剛体の接触の法線力積が minImpulse を超えた tick に、
// feel (.feel.json) を強さ clamp(力積 / fullImpulse, 0, maxIntensity) で鳴らす。鳴らしたら cooldownTicks の間は鳴らさない。
// hash 対象 (cooldownLeft はエンジンが書く sim 状態)。物理の直後 (フェーズ 3.6 の末) に評価する
struct FeelTriggerComponent {
    AssetID feel = {};          // .feel.json
    float minImpulse = 2.0f;    // [N*s] これ未満の接触では鳴らさない (載っているだけの接触を除く)
    float fullImpulse = 10.0f;  // [N*s] この力積で強さ 1
    float maxIntensity = 1.5f;  // 強さの上限
    int32_t cooldownTicks = 6;  // 鳴らした後に鳴らさない tick 数
    int32_t cooldownLeft = 0;   // 残りの tick (エンジンが書く)
    int32_t pad = 0;            // 明示パディング (スナップショットの生バイトに未初期化を残さない)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- ばね追従 (M94g、ADR-035、TypeId 95。GitHub 側では 82) ----
// このエンティティの LocalTransform を、target の姿勢 (+ target 空間の offset) へ減衰付きばねで寄せる。
// カメラの追従遅れ・追いかける小物・揺れ戻しの二次運動に使う。物理と同じゲート対象 (ヒットストップ中は止まる)。
// target の姿勢は WorldMatrix ではなく LocalTransform の親子連鎖から組む (WorldMatrix は描画時にも更新される派生値で、
// 読むと「描画したかどうか」で sim が変わる)。hash 対象 (velocity / initialized はエンジンが書く sim 状態)
struct SpringFollowComponent {
    EntityID target = kNullEntity;               // 追う相手 (無効なら何もしない)
    DirectX::XMFLOAT3 offset = { 0.0f, 0.0f, 0.0f }; // target のローカル空間でのずらし
    float frequencyHz = 3.0f;                    // 位置のばねの固有振動数 (大きいほど速く追いつく)
    float dampingRatio = 1.0f;                   // 1 = 臨界減衰 (行き過ぎない)、1 未満 = 行き過ぎて揺れる
    float rotationFrequencyHz = 4.0f;            // 回転の追従の速さ (0 = 回転は追わない)
    DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f }; // 位置のばねの速度 (エンジンが書く)
    uint32_t initialized = 0;                    // 初回は target の姿勢へ瞬間移動する (エンジンが書く)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- かき乱しフィールド (M96、TypeId=96) ----
// 歩き・攻撃・風でかき乱され、時間で静止状態へ戻る格子の場。流れ (速度) は常に持ち、濃さ・跡・波紋は channels で選ぶ。
// 状態 (格子の中身) は Scene の DisturbanceState が持ち、ここは設定だけ。hash 対象。
// sim が読むのは「見た目」の節より上の欄だけ (fog* と drawDebug は描画レーンが読む)
struct DisturbanceFieldComponent {
    int32_t shape = 0;          // 0 = GroundLayer (地面を這う薄い層) / 1 = Volume (立体。濃さと流れだけ。跡・波紋は無視)
    int32_t cellsX = 128;
    int32_t cellsY = 1;         // GroundLayer では 1 に固定される
    int32_t cellsZ = 128;
    float cellSize = 0.25f;     // [m] 1 マスの辺
    float thickness = 1.0f;     // [m] GroundLayer の層の厚さ
    uint32_t channels = 1;      // ビット: 1 = 濃さ / 2 = 跡 / 4 = 波紋 / 8 = 嵩 (GroundLayer だけ)
    float restDensity = 1.0f;   // 静止状態の濃さ [0,1]
    float densityKeep = 0.99f;  // 1 tick で濃さが静止状態へ戻る残し率 (1 = 戻らない)
    float velocityKeep = 0.95f; // 流れの残し率
    float trailKeep = 0.999f;   // 跡の残し率 (1 = 永続)
    float rippleSpeed = 1.5f;   // [m/s] 波紋の広がる速さ
    float rippleKeep = 0.995f;  // 波紋の残し率
    // ---- 見た目 (sim は読まない) ----
    float fogDensity = 2.0f;    // 濃さ 1 の消散係数 [1/m]
    DirectX::XMFLOAT3 fogColor = { 1.0f, 1.0f, 1.0f };
    float fogBrightness = 1.0f; // 自己照明の強さ
    bool fogSunLight = false;   // true: 平行光 (太陽) を霧に当てる (影なし)
    bool autoFroxel = true;     // true: フロクセルが off でもこの場の霧のために自動で回す
    bool drawDebug = false;     // 速度の矢印と濃さを debugLines に描く
    bool fogLocalLights = false; // true: 点・スポットのライトを霧に当てる (最大 8 本、影なし。地面の霧だけ)
    // ---- 流れのソルバ (sim が読む。見た目の欄の後ろに足してある) ----
    int32_t pressureIterations = 20; // 圧力投影の Jacobi 反復回数 [0,64] (0 = 投影しない)
    float windScale = 1.0f;          // PhysicsEnvironment の風 (xz) に掛ける倍率。0 = 風の影響なし
    float buoyancy = 0.0f;           // Volume のみ: 静止濃度より濃いぶんだけ上へ加速する [m/s^2 / 濃さ]。0 = 浮力なし
    // ---- 追従 (sim が読む) ----
    EntityID followTarget = kNullEntity;   // 生きていれば、その位置を中心に格子を整数セル単位でずらす。null = 固定
    int32_t followMargin = 4;             // 中心とのずれがこのセル数以上になった step でずらす [1, 格子の半分]
    // ---- 地形に沿う (sim が読む。変えたら作り直す) ----
    bool followTerrain = false;           // true: GroundLayer の層の下端を列ごとに地形の高さへ置く (焼き込み。Volume は無視)
    // 嵩チャネルの場だけ: true でコライダー (剛体・静的・CharacterController) が嵩を押しのけない。
    // 旧 pad2 の先頭 1 バイト (既定 false = 0 なので既存シーンの生バイトは不変)
    bool ignoreColliders = false;
    uint8_t pad2[2] = {};                 // 明示パディング (生バイトに未初期化を残さない)
    // ---- 霧のノイズ (見た目。sim と FieldSample は読まない) ----
    // 霧の濃さに σ × (1 + 強さ × (2n - 1)) を掛けてムラを付ける (n = ノイズ [0,1]。平均の濃さは変えない)。
    // 数値のノイズ (3D の fBm) とマップのノイズ (テクスチャを真上から敷く) は重ねて使える。強さ 0 = 無効 (従来の絵とビット一致)
    float noiseStrength = 0.0f;           // 数値のノイズの強さ [0,1]
    float noiseScale = 4.0f;              // [m] ノイズの模様の大きさ (1 周期)
    int32_t noiseOctaves = 3;             // 重ねる回数 [1,6]
    float noiseEvolve = 0.15f;            // 模様の形が変わる速さ [1/s] (ノイズの 3 次元目を進める)
    DirectX::XMFLOAT3 noiseScroll = { 0.3f, 0.0f, 0.1f }; // [m/s] 模様が流れる速度 (ワールド)
    float noiseMapStrength = 0.0f;        // マップのノイズの強さ [0,1]
    AssetID noiseMap = {};                // マップ (R を使う。リニアで読む。空 = マップなし)
    float noiseMapScale = 8.0f;           // [m] マップ 1 枚がワールドで覆う辺の長さ (繰り返して敷く)
    DirectX::XMFLOAT2 noiseMapScroll = { 0.2f, 0.0f }; // [m/s] マップが流れる速度 (ワールドの x, z)
    // ---- 霧の嵩 (sim が読む。旧 pad3 の 4 バイトを使う = 大きさは不変) ----
    float massGravity = 0.03f;            // 嵩の重力 [1/tick、0 〜 kMaxMassGravity]。押しのけた穴を周りの嵩が埋める速さ (0 = 埋まらない)
    // ---- コライダーによる押しのけの既定値 (嵩チャネル。sim が読む。DisturbancePusher を付けた物はそちらが優先) ----
    float pushMargin = 0.0f;              // [m] コライダーの形からさらに外側まで押しのける幅 [0, kMaxPushMargin]
    float pushStrength = 1.0f;            // 押しのける割合 [0,1] (1 = 中を空にする / 0.5 = 半分残す / 0 = 押しのけない)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 霧を押しのける (M96 の後の追補、TypeId=98) ----
// コライダー (または CharacterController) を持つエンティティに付けると、嵩チャネルの場での押しのけ方を
// 場の既定値 (pushMargin / pushStrength) の代わりにこの値にする。コライダーが無ければ何もしない。hash 対象
struct DisturbancePusherComponent {
    float margin = 0.0f;   // [m] 形からさらに外側まで押しのける幅 [0, kMaxPushMargin]
    float strength = 1.0f; // 押しのける割合 [0,1] (0 = この物は押しのけない)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- かき乱しの源 (M96、TypeId=97) ----
// このエンティティの動き (Moving) か定常の吹き出し (Constant) で、全ての有効な場を毎 tick かき乱す。
// Moving の速度は CharacterController → 非 kinematic Rigidbody → 位置の差分の順に自動で取る。hash 対象
struct DisturbanceSourceComponent {
    int32_t mode = 0;                    // 0 = Moving / 1 = Constant
    DirectX::XMFLOAT3 offset = { 0.0f, 0.0f, 0.0f }; // エンティティのローカル空間での位置のずらし
    float radius = 0.75f;                // [m] 影響半径
    float strength = 0.5f;               // 流れの混ぜ率 (1 tick あたり)
    float fullSpeed = 3.0f;              // [m/s] この速さで濃さ・波紋の係数が 1 (<= 0 なら常に 1)
    float densityDelta = -0.3f;          // [-1,1] 負 = 晴らす / 正 = 足す (煙)
    float trailDepth = 0.0f;             // 跡の深さ [0,1] (速さに依らない)
    float ripple = 0.0f;                 // [m] 波紋の高さ
    DirectX::XMFLOAT3 constantVelocity = { 0.0f, 0.0f, 0.0f }; // Constant の流れ (エンティティのローカル空間)
    DirectX::XMFLOAT3 prevPos = { 0.0f, 0.0f, 0.0f };          // 前 tick の位置 (エンジンが書く)
    uint32_t prevValid = 0;              // prevPos が有効か (エンジンが書く)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// CharacterInputComponent::mode の番号。フィールドは int32_t のまま (シーン JSON と .rep に整数で載るので値は変えない)
namespace charinputmode {
inline constexpr int32_t kWorldAxes3D = 0;      // 左右 → ワールド X、前後 → ワールド Z
inline constexpr int32_t kCameraRelative3D = 1; // カメラの向き (yaw) を基準に動き、進む方へ体を向ける
inline constexpr int32_t kSideScroll2D = 2;     // 左右 → ワールド X だけ (plane2D の CharacterController 用)
inline constexpr int32_t kCount = 3;
} // namespace charinputmode

// CharacterInputComponent の直接キーの既定値 (仮想キーコード。VkNameTable.inl と同じ番号)
namespace charinputkey {
inline constexpr int32_t kNone = 0;
inline constexpr int32_t kDefaultForward = 0x57; // W
inline constexpr int32_t kDefaultBack = 0x53;    // S
inline constexpr int32_t kDefaultLeft = 0x41;    // A
inline constexpr int32_t kDefaultRight = 0x44;   // D
inline constexpr int32_t kDefaultJump = 0x20;    // Space
} // namespace charinputkey

// ---- キャラクターの入力操作 (M97a、TypeId=99) ----
// スクリプトを書かずにプレイヤーを動かす口: 入力レーン playerIndex のキーと actions.json の軸 / アクションを読み、
// 同じエンティティの CharacterController の moveInput / jumpSpeed へ毎 tick 書く (CharacterInputSystem)。
// CharacterController が無ければ何もしない。
// 入力は 2 系統の合成: 直接キー (key*。このコンポーネントが持つ) と、名前で引く actions.json の軸 / アクション
// (パッドと先行入力はこちら)。**両方が既定で有効**なので、キーを完全に別のものへ移すときは軸名も空にする
// (空の名前 = その系統を使わない)。
// スクリプト層より前に書くので、同じ tick にスクリプトが CharacterMove / CharacterJump を呼べばそちらが勝つ。
// NavMeshAgent / GridAgent2D / Agent / ルートモーションも後段で moveInput を書くので、併用するとそちらが勝つ。
// hash 対象 (jumpKeyWasDown はエンジンが書く sim 状態)
struct CharacterInputComponent {
    int32_t mode = charinputmode::kWorldAxes3D;
    int32_t playerIndex = 0;      // 入力レーン。範囲外 (負 / playerCount 以上) は無入力
    float moveSpeed = 4.0f;       // [m/s]
    float jumpSpeed = 5.0f;       // [m/s] ジャンプの初速。0 以下 = ジャンプしない
    float turnSpeedDeg = 720.0f;  // [度/秒] kCameraRelative3D だけ: 進む方へ向く速さ。0 以下 = 向きを変えない
    EntityID cameraEntity = kNullEntity; // kCameraRelative3D の基準。無効ならシーンの主カメラ
    int32_t keyForward = charinputkey::kDefaultForward; // 仮想キーコード [1,255]。それ以外 = 割り当てなし
    int32_t keyBack = charinputkey::kDefaultBack;
    int32_t keyLeft = charinputkey::kDefaultLeft;
    int32_t keyRight = charinputkey::kDefaultRight;
    int32_t keyJump = charinputkey::kDefaultJump;
    char moveXAxis[64] = "MoveX";  // actions.json の軸の名前 (左右)
    char moveYAxis[64] = "MoveY";  // 同上 (前後)
    char jumpAction[64] = "Jump";  // actions.json のアクションの名前
    uint32_t jumpKeyWasDown = 0;   // 前回の評価で keyJump が押されていたか (エンジンが書く。押した瞬間の検出用)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 描画のカリング設定 (M99f、TypeId=100) ----
// メッシュの距離カリング・画面サイズカリングを物ごとに調整する。描画専用なので **kComponentNoHash**。
// maxDrawDistance: カメラからこの物の AABB までの最大描画距離 [m]。0 = 物ごとの指定なし
//   (タグ別・プロジェクト既定の距離は別に効く。実効距離はそのうち 0 より大きい最小)。
// exemptFromSizeCulling: 画面サイズカリングで落とさない。距離カリングには効かない。
struct RenderCullingComponent {
    float maxDrawDistance = 0.0f;
    bool exemptFromSizeCulling = false;
    uint8_t reserved[3] = {};
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- カメラの持ち主 (M101、TypeId=101) ----
// 付けたカメラは lane のマシンでだけ描画の候補になる (オンラインで各自が自分のカメラを見る)。
// 選び方は Rendering/CameraSelect.h。付いていないカメラは全レーンの候補 (従来どおり)。
// 描画専用なので **kComponentNoHash** (各マシンで見るカメラが違っても sim は分かれない)
struct CameraOwnerComponent {
    int32_t lane = 0; // 入力レーン (= NetLocalPlayer)。負なら誰にも出さない
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- 描画グループ (M109、TypeId=102) ----
// 見た目専用の印。表面の上書きとポストの物単位の「範囲」に使う (ルック窓)。bit i = グループ i+1 (1〜8)。
// 描画専用なので **kComponentNoHash** (付け外しで WorldHash・リプレイは変わらない)。
// 実効値は自分 + 祖先の OR (Engine/Scene/RenderGroups.h)。
// mask は 4 バイトで持つが意味があるのは下位 8 ビットだけ (Inspector / 判定側が上位を無視する)
struct RenderGroupComponent {
    uint32_t mask = 0;
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- UI の文字の書式 (M111g、TypeId=103) ----
// UIElement の kind 1 (テキスト) / kind 2 (ボタンのラベル) に足す。**持つ要素だけ**が新しい経路
// (共通の組版 + SDF) を通り、持たない要素は従来の描画のまま 1 ビットも変わらない。
// 既定値は「付けただけでは文字の位置・大きさが旧経路と同じ」(効果なし・字間行間 0・Auto Size なし・はみ出し)。
// 描画専用データ (kComponentNoHash + kComponentUiAux)。ただしレイアウトの preferred を通じて
// sim が読む (uitext::Measure) ので、UIElement と同じ「authored な NoHash 入力」のクラス。
// 効かせる欄: 太字・字間・行間・縁取り・影 (M111h) / Auto Size・Overflow (M111i)。richText はリッチテキストの実装が効かせる
struct UITextStyleComponent {
    AssetID font = {};                                     // フォントアセット (.ttf/.ttc)。0 = 既定フォント
    DirectX::XMFLOAT4 outlineColor = { 0.0f, 0.0f, 0.0f, 1.0f };
    DirectX::XMFLOAT4 shadowColor = { 0.0f, 0.0f, 0.0f, 0.6f };
    DirectX::XMFLOAT2 shadowOffset = { 1.5f, 1.5f };      // キャンバス単位、y 下向き
    float characterSpacing = 0.0f;                         // 行高の 1/100 単位 (TMP の em/100 相当)
    float lineSpacing = 0.0f;                              // 同
    float outlineWidth = 1.0f;                             // キャンバス単位
    float shadowSoftness = 0.3f;                           // 0..1
    float fontScaleMin = 0.5f;                             // Auto Size の範囲 (UIElement.fontScale と同じ単位)
    float fontScaleMax = 4.0f;
    int32_t overflow = 0;                                  // 0 はみ出し / 1 切り詰め / 2 末尾「…」
    bool bold = false;
    bool outline = false;
    bool shadow = false;
    bool autoSize = false;
    bool richText = true;                                  // 新しい型なので既存の文字には影響しない
    uint8_t reserved[7] = {};                              // 暗黙の詰め物を作らない (SimSnapshot は列の生バイト)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- InputField (M111k、TypeId=104) ----
// Unity の InputField / TMP_InputField。押下かフォーカス中の Submit で編集が始まり、編集中は文字・Backspace・
// Delete・矢印・Home・End を読む。Enter で確定、Escape で取り消し (restoreOnEscape なら originalText へ戻す)。
// 文字は textGraphic の UIElement (kind 1) へ描画の上書きで描き (UIElement.text には書かない)、空ならプレースホルダを見せる。
// ★**ハッシュ対象** — 入力した文字が sim の状態になる (UIElement は NoHash なので、ここを外すと入力が replay に出ない)。
//   text / originalText は 256 バイト全部が畳まれるので、**どこで書いても終端より後ろを 0 にする**
//   (uiinput::AssignText)。内容は最大 255 バイト (終端の 0 を必ず残す)
// 表示専用の状態 (キャレットの点滅) も idleTicks として持つ = 描画が現在の tick を知らなくても、tick から決まる絵になる
inline constexpr int kInputFieldTextBytes = 256;
// contentType (Unity の InputField.ContentType の一部)
inline constexpr int32_t kInputContentStandard = 0;
inline constexpr int32_t kInputContentInteger = 1;
inline constexpr int32_t kInputContentDecimal = 2;
inline constexpr int32_t kInputContentAlphanumeric = 3;
inline constexpr int32_t kInputContentPassword = 4;
// lineType (Unity の InputField.LineType)
inline constexpr int32_t kInputLineSingle = 0;
inline constexpr int32_t kInputLineMultiSubmit = 1;  // 複数行 (折り返す)。Enter で確定
inline constexpr int32_t kInputLineMultiNewline = 2; // 複数行 (折り返す)。Enter で改行
struct UIInputFieldComponent {
    char text[kInputFieldTextBytes] = {};
    char originalText[kInputFieldTextBytes] = {}; // 編集開始時の text (Escape で戻す)
    EntityID textGraphic = kNullEntity;           // 文字を描く UIElement (kind 1)
    EntityID placeholder = kNullEntity;           // text が空の間だけ見せる UIElement
    DirectX::XMFLOAT4 caretColor = { 0.19607843f, 0.19607843f, 0.19607843f, 1.0f };     // Unity の既定 (50, 50, 50)
    DirectX::XMFLOAT4 selectionColor = { 0.65882355f, 0.80784315f, 1.0f, 0.7529412f }; // Unity の既定 (168, 206, 255, 192)
    float caretWidth = 2.0f;                      // キャンバス単位
    int32_t caret = 0;                            // コードポイント位置 (0..文字数)
    int32_t selectionAnchor = 0;                  // 選択の反対側。caret と同じなら選択なし
    int32_t characterLimit = 0;                   // コードポイント数の上限。0 = 無制限 (255 バイトの上限は常に効く)
    int32_t contentType = kInputContentStandard;
    int32_t lineType = kInputLineSingle;
    // ---- ここから Inspector に出さない状態 (どれも sim が書く) ----
    int32_t repeatKey = 0;   // キーリピート中の VK (0 = なし)
    int32_t repeatTicks = 0; // repeatKey を押し続けた tick 数
    int32_t idleTicks = 0;   // 最後の編集 / キャレット移動からの tick 数 (キャレットの点滅の位相)。点滅 2 周期で 0 へ戻る
    bool editing = false;
    bool readOnly = false;         // 編集と削除を受けない (キャレットと選択は動く)
    bool restoreOnEscape = true;
    uint8_t reserved = 0;          // 暗黙の詰め物を作らない (SimSnapshot は列の生バイト)
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

// ---- UI のイベント配線 (M111n、TypeId=105) ----
// Unity の Button.onClick などに当たる。UI 要素の出来事 (クリック・値の変化・入力欄の確定・編集終了) を、
// スクリプトメッセージ (SendScriptMessage と同じキュー) として target のスクリプトの OnMessage へ届ける。
// 並びが配線の優先順で、1 要素 4 件まで。呼び先の宣言名は UI_MESSAGES (ScriptAPI.h) が Inspector の候補になる。
// 描画・入力の authored データ (kComponentNoHash + kComponentUiAux)。発火の結果 (スクリプトが書く状態) はハッシュに載る。
// message は 64 バイト全部を持つので、書くときは終端より後ろを 0 に保つ (Inspector / シーン読み込みが保つ)
inline constexpr int kUIEventsMax = 4;
inline constexpr int32_t kUIEventNone = 0;
inline constexpr int32_t kUIEventClick = 1;        // OnClick: 要素を押して、その上で離した
inline constexpr int32_t kUIEventValueChanged = 2; // OnValueChanged: Toggle / Slider / Scrollbar / ScrollRect / Dropdown / InputField の値が変わった
inline constexpr int32_t kUIEventSubmit = 3;       // OnSubmit: InputField を Enter で確定した
inline constexpr int32_t kUIEventEndEdit = 4;      // OnEndEdit: InputField の編集が終わった (確定・Escape・フォーカス移動)
inline constexpr int32_t kUIEventKindCount = 5;    // 0..4 (Inspector のコンボの件数)
struct UIEventsComponent {
    struct Binding {
        int32_t event = kUIEventNone;
        int32_t value = 0;                // OnMessage の value (固定の整数引数)
        EntityID target = kNullEntity;    // 呼び先。null = このコンポーネントを持つ要素自身
        char message[64] = {};            // メッセージ名 (MyeNameHash の入力)。空の件は何もしない
    };
    Binding bindings[kUIEventsMax] = {};
    static inline ComponentTypeId sTypeId = kInvalidComponentType;
};

class World;

// エンティティが有効か。ActiveComponent が無ければ有効 / enabled==false なら無効。
// **自分と祖先すべてを見る** (M64b) — 親が無効なら子も無効
bool IsEntityActive(World& world, EntityID e);

// 固定順で登録する (TypeId の決定論)。多重呼び出しは無害
void RegisterBuiltinComponents();

} // namespace mye
