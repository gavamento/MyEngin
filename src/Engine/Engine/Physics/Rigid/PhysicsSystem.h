#pragma once
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Engine/Physics/Rigid/StaticShapeSource.h" // 空間クエリが供給口の形状を受け取る
#include "Shared/EngineAPI.h" // MyeRaycastHit / MyeVec3

namespace mye {

class World;
class XpbdBackend;
struct ColliderComponent;
struct RigidbodyComponent;
struct PhysMat;
struct PhysicsEnvironmentComponent;
struct WaterWaveComponent;
struct ShapePose;

// 背景: docs/history/physics-replay.md「Physics/Rigid/PhysicsSystem.h — 公開口の背景」
//
// ソリッド接触ペア (M28c)。PhysicsSystem が tick 毎に全サブステップの接触から集めた和集合を
// key 昇順で出し、CollisionSystem が前 tick 差分から OnCollisionEnter/Stay/Exit を配信する。
// key = (小 index << 32) | 大 index。normal は大 index 側 → 小 index 側
struct SolidContact {
    uint64_t key = 0;
    float nx = 0, ny = 1, nz = 0;
    // ---- M59e 追加 (末尾 append) ----
    float px = 0, py = 0, pz = 0; // 代表接触点 (ワールド) = マニフォールド最大 4 点の重心
    // その tick にこのペアへ入った法線インパルスの合計 [N*s] (全反復・全サブステップの総和)。
    // 静止した質量 m を支える接触では m*g*dt。★最終反復ぶんだけにしない (ほぼ 0 になる)
    float impulse = 0.0f;
};

// 形状単位の法線インパルス (M60e の複合コライダー向け)。SolidContact がボディ対 1 件へ畳むのに対し、
// 当たった子形状 (エンティティ) ごとにその tick の法線インパルス合計を出す。単体ボディなら shape==entity。
// Update の outShapeImpulses が非 null のときだけ作られる。出力は entity index 昇順。
// 1 回の接触で両側の形状に同じ量が入る (合計規約は SolidContact.impulse と同じ)
struct ShapeImpulse {
    EntityID entity;
    float impulse = 0.0f;
};

// M60'c: 親チェーンを LocalTransform から scalar 合成したワールド位置/回転。物理フェーズは
// WorldMatrix を読めない (1 tick 古い) ための公開口。剛体収集の ComposeParentFrame/ApplyFrame と
// 同じ式を通る。scale は位置にだけ効き、回転は正規化前提
void ComposeEntityWorldPose(World& world, EntityID e, float& px, float& py, float& pz, float& qx,
                            float& qy, float& qz, float& qw);
// M94s: 同じ親フレーム合成のワールドスケール (符号つき)。LocalTransform の無いエンティティは (1, 1, 1)。
// SpriteShape2D の辺の箱が点列をスケールするのに使う
void ComposeEntityWorldScale(World& world, EntityID e, float& sx, float& sy, float& sz);

// 剛体物理 (M20 / M28 / M59 / M60)。決定論契約に従う逐次インパルスソルバ。システムはステートレス
// (状態は全てコンポーネントに常駐。M94h の静的形状の供給口は配線であって sim 状態ではない)。
// Rigidbody が 1 個も無いシーンでは完全 no-op。
//   収集 (entity.index 昇順) → サブステップごとに [速度積分 → マニフォールド生成 (index 順、最大 4 点)
//   → 固定反復・固定順の速度ソルバ (関節 → 接触) → 位置補正の別パス → XPBD / CCD → 位置積分] → 書戻し
// - 慣性テンソルは形状 + 質量から毎 tick 導出。freezeRotation は並進のみ。スリープは env の閾値が有効なときだけ
// - 親子階層 (M28d): 親チェーンを scalar 合成してワールド姿勢で sim し、ローカルへ書き戻す。
//   親は運動学的フレーム扱い (同 tick の親の積分は子に伝播しない)。速度は常にワールド系
// - ブロードフェーズは毎 tick 再構築の 1 軸 sort & sweep (Broadphase.cpp)。形状判定は Shapes.cpp
// - CCD (M59j): Rigidbody.ccd のボディだけ、1 サブステップの移動量が外接球半径を超えるとき掃引する。
//   相手は不動として扱う近似。CCD が作った接触も outContacts に載る
// 実装の置き場所: ソルバ本体は PhysicsSystem.cpp、CharacterController の押し出しは PhysicsCharacters.cpp
// (作業用の Body / CharBody と共有ヘルパーは PhysicsSystemInternal.h)
class PhysicsSystem {
public:
    // TransformSystem の直前に呼ぶ (Play / 検証時のみ)。dt は固定 tick (1/60)。
    // outContacts 非 null なら clear して接触ペアを key 昇順で書く (両方不動のペアは出ない)。
    // xpbd: 変形体の粒子池。先頭で Sync し、サブステップごとに Predict / Solve を呼ぶ。
    // outShapeImpulses: 非 null なら clear して形状単位インパルスを entity index 昇順で書く。null なら計算しない
    void Update(World& world, float dt, std::vector<SolidContact>* outContacts = nullptr,
                XpbdBackend* xpbd = nullptr, std::vector<ShapeImpulse>* outShapeImpulses = nullptr);

    // M94h: 静的形状の供給口 (StaticShapeSource.h)。Update の静的収集が登録順に Collect を呼ぶ。
    // 所有は呼び出し側 (外すまで生かす)。同じ source の二重登録は無視、未登録の Remove は何もしない
    void AddStaticShapeSource(StaticShapeSource* source);
    void RemoveStaticShapeSource(StaticShapeSource* source);
    // 登録済みの供給口 (登録順)。空間クエリ (physicsquery) が読む
    const std::vector<StaticShapeSource*>& StaticShapeSources() const { return staticSources_; }

    // PhysicsSelfTest 用: true でブロードフェーズを総当たりに切替 (挙動はビット同一 = selftest が照合)
    static inline bool sDisableBroadphaseForTest = false;

private:
    std::vector<StaticShapeSource*> staticSources_;
    // M93e (dogfooding #19): 「Vehicle があるのに PhysicsEnvironment が無い」を 1 回だけ WARN した印。
    // ログのためだけの状態で sim には触れない (ハッシュ・スナップショットの対象外)
    bool warnedVehicleWithoutEnvironment_ = false;
};

// 空間クエリ (RaycastWorld / OverlapSphereWorld / OverlapBoxWorld / SphereCastWorld / BoxCastWorld) が、通常の Collider に加えて
// 見る静的形状の供給口 (タイルの箱など)。World だけを取るクエリが PhysicsSystem の登録を引けるようにする注入口で、
// sim の持ち主 (EngineLoop / HeadlessSim) が Install し、終了時に nullptr で外す。未接続の間は供給口を見ない
namespace physicsquery {
void Install(const PhysicsSystem* physics);
// 供給口の Collect 全体 (絞り込まない) のうち mask に合うレイヤーの形状を、登録順・供給元の返す順で out の末尾へ足す
void CollectStaticShapes(World& world, uint32_t mask, std::vector<StaticShape>& out);
} // namespace physicsquery

// ---- 物理マテリアル解決 (M59a2)。全て純関数 — ソルバ収集と ABI が共有する。実装は PhysicsMaterials.cpp ----
// 値の選択のみ (fp 演算なし): override ビット → 既存フィールド / 材料あり → .physmat / 未割当 →
// 既存フィールド。★未割当シーンはビット同一 (PhysicsSelfTest が照合)。結合則: μ = sqrt(μa·μb) / e = min
float SelectFriction(const ColliderComponent& col, const PhysMat* mat);
// 静止摩擦 μs (M59f2)。★材料が無ければ μd と同じ値を返す (= 未割当シーンのビット同一の根拠)
float SelectStaticFriction(const ColliderComponent& col, const PhysMat* mat);
// 転がり抵抗係数 (M59f2、無次元)。材料が無ければ 0
float SelectRollingResistance(const ColliderComponent& col, const PhysMat* mat);
float SelectRestitution(const ColliderComponent* col, const RigidbodyComponent* rb,
                        const PhysMat* mat);
// 粘着力 [N] (M60d) = 接触が引っ張る側へ耐えられる上限。材料が無ければ 0。結合則は min
float SelectAdhesion(const PhysMat* mat);
// 音響 3 本 (M65c)。材料が無ければ無音。結合則を持たない (2 材質が当たるときは呼び出し側が大きいほうを採る)
float SelectAcousticLoudness(const PhysMat* mat);
float SelectAcousticRadiusM(const PhysMat* mat);
int32_t SelectAcousticTone(const PhysMat* mat);

// ワールドスケール済み衝突形状の体積 (m^3)。スケール規約は shapes::ApplyScaledExtents と
// 同一 (球 = 最大成分 / box = 成分別 / capsule = 半径 max(sx,sz)・高さ sy)。mesh (shape=3) は 0
float ShapeVolumeWorld(const ColliderComponent& col, float sx, float sy, float sz);

// 質量の解決: useDensity かつ材料ありなら 密度 × 体積、それ以外は (mass>0) ? mass : 1。
// 導出値が 0 以下 (半径 0 等) も後者へ落ちる (1/m の防波堤)
float ResolveBodyMass(const RigidbodyComponent& rb, const ColliderComponent* col,
                      const PhysMat* mat, float sx, float sy, float sz);

// ABI (AddForce/AddImpulse/AddTorque) 用の 1 発解決。スケールは LocalTransform 直読み
// (スケール付きの親を持つ剛体ではソルバの親合成と厳密には一致しない既知の割り切り)
float EffectiveMassWorld(World& world, EntityID e, const RigidbodyComponent& rb);

// ---- 物理環境と等方空力 (M59b)。全て純関数。実装は PhysicsMaterials.cpp ----

// env 不在時の既定値 (env が無いが Aero だけ付いているボディ用)。★「env を置く」= 新しい数式への
// opt-in で、「env を既定値で置けば挙動不変」ではない
inline constexpr float kDefaultAirDensity = 1.225f;      // kg/m^3 (海面 15 degC)
inline constexpr float kDefaultDragCoefficient = 0.47f;  // 球の Cd (PhysMat の既定と同値)
inline constexpr float kDefaultWaterDensity = 1000.0f;   // kg/m^3 (真水 4 degC)
inline constexpr float kDefaultWaterPlaneY = 0.0f;       // 水面のワールド Y

// シーンの物理環境 = entity.index 最小の active な 1 個。無ければ nullptr = 定数重力。
// ★戻り値はアーキタイプ記憶域を指す — 構造変更を挟むと無効になるので tick 内で使い切る
const PhysicsEnvironmentComponent* ResolvePhysicsEnvironment(World& world);

// シーンの水面波 = entity.index 最小の active かつ enabled な 1 個。
// 無ければ nullptr = 従来の固定水面へ落ちる。outEntity を渡すとその持ち主を返す (無ければ kNullEntity)
const WaterWaveComponent* ResolveActiveWaterWave(World& world, EntityID* outEntity = nullptr);

// 等方空力の基準面積 [m^2] = Cauchy の平均投影面積 (凸形状の表面積 / 4)。球で pi*r^2。
// スケール規約は ShapeVolumeWorld と同一。col == nullptr / mesh (shape=3) は半径 0.5 の球へ落ちる
float MeanProjectedAreaWorld(const ColliderComponent* col, float sx, float sy, float sz);

// 水面 (ワールド Y = planeY) より下にある体積の割合 [0,1] と、没水部分の体積重心の Y を返す (M59b2)。
// 球は球冠の解析式 (多項式のみ = 三角関数を通さない)。box / capsule は保守 AABB の高さ比近似。
// 水面より上なら 0 を返し、呼び出し側は項ごとスキップする
float SubmergedFractionWorld(const ShapePose& pose, float planeY, float& outCentroidY);

// ---- ABI の 1 発適用 (M28b / M59k)。実装は PhysicsBodyOps.cpp ----

// ワールドトルクを 1 tick 分適用 (M28b、ABI AddTorque の実装本体)。ω += I⁻¹·τ·dt を即時適用。
// Rigidbody 非所持 / kinematic / freezeRotation は 0 を返す
int ApplyTorqueWorld(World& world, EntityID e, MyeVec3 torque, float dt);

// 作用点付きの力を 1 tick 分適用 (M59k、ABI AddForceAtPosition の実装本体)。
// Δv = F/m·dt と Δω = I⁻¹(r×F)·dt を同時に入れる (r = worldPoint − 質量中心)。
// freezeRotation は並進のみ入れて 1 を返す (ApplyTorqueWorld の 0 とは意図的に非対称)。
// Rigidbody 非所持 / kinematic は 0。姿勢の出所は LocalTransform (ApplyTorqueWorld と同じ割り切り)
int ApplyForceAtWorldPoint(World& world, EntityID e, MyeVec3 force, MyeVec3 worldPoint, float dt);

// ワールド XZ の地形表面をサンプルする (M59k、ABI SampleTerrainHeight の実装本体)。
// 描画ではなく当たる地形を引く: shape=4 のコライダーを index 昇順に走査し、ワールド AABB の天井から
// 真下へ地形レイキャストを撃つ。ヒットで 1 (outHeight / outNormal は null 可)。
// 複数の地形が重なるときは最も高いヒット、同値は entity.index が小さい側 (決定論)
int SampleTerrainHeightWorld(World& world, float x, float z, float* outHeight,
                             MyeVec3* outNormal);

// ワールドのコライダーに対するレイキャスト (M20、ABI Raycast の実装本体。実装は PhysicsQueries.cpp)。
// dir は非正規化でよい。最近ヒットを outHit に書いて 1、無ければ 0。走査は entity.index 昇順 (決定論)。
// トリガー / ソリッドを問わず全コライダーが対象。WorldMatrix ベース。
// mask (M36a): LayerHit(mask, collider.layer) のコライダーだけ対象。既定 = 全レイヤー。
// skip (M89m): 非 null なら skip(world, entity, skipUser) が true のコライダーを収集段階で除く (足の接地が自分の体を除く)
using RaycastSkipFn = bool (*)(World& world, EntityID entity, const void* user);
int RaycastWorld(World& world, MyeVec3 origin, MyeVec3 dir, float maxDist, MyeRaycastHit* outHit,
                 uint32_t mask = 0xFFFFFFFFu, RaycastSkipFn skip = nullptr, const void* skipUser = nullptr);

// ---- 空間クエリ (M28c、ABI OverlapSphere/OverlapBox/SphereCast の実装本体) ----
// 収集規約と mask は Raycast と同じ。実装は PhysicsQueries.cpp。
// Overlap 系: ヒットを outEntities に最大 maxCount 個 (index 昇順) 書き、
// 戻り値は切り捨て前の総ヒット数 (outEntities null / maxCount 0 は数えるだけ)
int OverlapSphereWorld(World& world, MyeVec3 center, float radius, MyeEntityId* outEntities,
                       int maxCount, uint32_t mask = 0xFFFFFFFFu);
int OverlapBoxWorld(World& world, MyeVec3 center, MyeVec3 halfExtents, MyeQuat rotation,
                    MyeEntityId* outEntities, int maxCount, uint32_t mask = 0xFFFFFFFFu);
// 半径 radius の球を dir 方向に掃引し最近ヒットを返す (Raycast の太い版)。
// sphere/capsule 相手は解析解 (半径膨張レイ)、box 相手は固定 32 回の保守的前進 (決定論)。
int SphereCastWorld(World& world, MyeVec3 origin, MyeVec3 dir, float radius, float maxDist,
                    MyeRaycastHit* outHit, uint32_t mask = 0xFFFFFFFFu);
// M94h: 軸平行の箱 (center ± halfExtents、無回転) を dir 方向へ掃引し最近ヒットを返す。
// 始点で重なっていれば距離 0・法線 -dir。それ以外は箱の 27 点 (頂点・辺の中点・面の中心・中心) から
// 進行方向へ撃つレイの最短距離 (近似。形状の突端が撃つ点の隙間に入る場合は取りこぼす)。
// 2D の足元判定などで使う。skip の意味は RaycastWorld と同じ
int BoxCastWorld(World& world, MyeVec3 center, MyeVec3 halfExtents, MyeVec3 dir, float maxDist,
                 MyeRaycastHit* outHit, uint32_t mask = 0xFFFFFFFFu, RaycastSkipFn skip = nullptr,
                 const void* skipUser = nullptr);

} // namespace mye
