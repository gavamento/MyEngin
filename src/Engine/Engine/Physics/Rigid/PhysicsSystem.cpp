#include "Engine/Engine/Physics/Rigid/PhysicsSystem.h"
#include "Engine/Engine/Physics/Rigid/PhysicsSystemInternal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <vector>

#include <DirectXMath.h>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Diagnostics/Profiler.h" // M80k: phys.collect/broad/narrow/solve/writeback スコープ
#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/Physics/Rigid/AeroSampling.h" // M59c: 面サンプリング
#include "Engine/Engine/Physics/Rigid/Broadphase.h"
#include "Engine/Engine/Physics/Collider/ConvexColliderLibrary.h" // M60f: convexcol::Resolve
#include "Engine/Engine/Physics/Collider/ConvexHull.h"            // M60f: 凸包の質量特性
#include "Engine/Engine/Physics/Collider/Shape2DLibrary.h"        // M94h: 動的な多角形の凸包 / 体積
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Engine/Physics/Rigid/PhysMatLibrary.h" // M59a2: physmat::Resolve (材料解決)
#include "Engine/Engine/Physics/Rigid/Shapes.h"
#include "Engine/Engine/Physics/Rigid/StaticShapeSource.h" // M94h
#include "Engine/Engine/Physics/Xpbd/XpbdBackend.h" // M60'b: 変形体の粒子池
#include "Engine/Engine/Physics/Xpbd/XpbdSolver.h"  // M60'c: XPBD 距離拘束の射影
#include "Engine/Engine/Physics/Ragdoll/Ragdoll.h" // M60g1: 休止中のラグドールは kinematic 扱い

using namespace DirectX;

namespace mye {
namespace {

// 背景と実測: docs/history/physics-replay.md の「Physics/Rigid/PhysicsSystem.cpp — …」の各節
//
// ★決定論のため全て scalar float 演算 (XMVECTOR SIMD を使わない = Debug/Release で同一ビット)。
//   反復は全て固定回数 (収束判定による早期終了をしない)
constexpr int kSolverIterations = 8;    // 速度ソルバの反復数 (CollideManifold は呼ばない安い計算)
// 位置補正のパス数 (M59g1)。真の貫通量が要るので毎回 CollideManifold を呼ぶ。★4 では 10 段スタックが床を抜ける
constexpr int kPositionIterations = 8;
constexpr int kMaxSubsteps = 16;        // PhysicsEnvironment.substeps のクランプ上限 (M59g2)
// ジャイロ項の Newton 反復数 (M59f1)。★2 以上でないと陰的中点にならない (1 反復は後退 Euler と同じ式)
constexpr int kGyroIterations = 3;
constexpr float kPenetrationSlop = 0.0005f; // 微小めり込みは許容 (ジッタ抑制)
// これより速く降下している物は、天面より深くめり込んで始まった tick でも「上から着地中」とみなす。
// 着地した tick の貫通は 1 tick の降下量 (速度 x dt) まで深くなり、次 tick の開始時点で kOneWaySlop を
// 超えるため、深さだけで判定すると速く落ちた物が床を素通りする
constexpr float kOneWayLandingSpeed = 0.5f;
// |vn| がこの閾値未満の接触は反発 0 扱い (micro-bounce 除去 = 静止安定の柱。~2g·dt)
constexpr float kRestitutionVelThreshold = 0.3f;
float SolverCoefficient(float value, float upper)
{
    return std::isfinite(value) ? std::clamp(value, 0.0f, upper) : 0.0f;
}
// ブロードフェーズ AABB の膨張量 (M28d)。位置補正の移動を保守的に覆う (漏れても次 tick で解決)
constexpr float kBroadphaseMargin = 0.1f;
// 陽的な項 (マグヌス / 浮力) の 1 サブステップあたり Delta-v 上限 [m/s] = 発散防止の決定論的クランプ。
// 抗力系は閉形式 implicit なので要らない
constexpr float kExplicitMaxDeltaV = 100.0f;
// M94t: Surface の起床判定で面の AABB を広げる量 [m] (接触候補の余裕。kOneWaySlop と同じ値)
constexpr float kEffectorWakeMargin = 0.05f;
constexpr float kExplicitMaxDeltaOmega = 100.0f; // 面サンプリング (M59c) のトルク側の同じ防波堤 [rad/s]
// ---- CCD (M59j) ----
// 掃引の起動しきい値: 1 サブステップの移動量が「外接球半径 × これ」を超えたら掃引する。
// ★低速でも掃引すると、壁際の CCD ボディが毎回「触れる手前」で止められて接触が作られず、
//   離散ソルバへ引き継げないまま浮き続ける
constexpr float kCcdMotionRatio = 0.5f;
constexpr int kCcdAdvanceSteps = 32;    // 保守的前進の固定反復数 (ヒット後も回数は消化する = 決定論)
constexpr float kCcdTouchEps = 1e-4f;   // 保守的前進の停止距離 [m] (SphereCastWorld と同値)
// TOI で止めるときに残す隙間 [m]。★0 にすると次の掃引が「既に触れている」判定に落ちて無効化される
constexpr float kCcdSkin = 0.001f;
// ---- 関節 (M60a) ----
// 等式行のクランプ幅 = 実質無限大。★∞ を使わない (inf 同士の引き算で NaN が生まれる)
constexpr float kJointRowUnbounded = 1e30f;
// ---- XPBD 終端アタッチ (M60'd) ----
// 眠った剛体を「ロープに引かれた」とみなして起こすしきい値 [m] (AttachContext::outAbsCorr と比べる)。
// ★吊り下げ静止でも毎サブステップ g·h² ≈ 2.7mm の補正が入るので、それより小さくしない (毎 tick 起きる)
constexpr float kXpbdAttachWakeSlop = 0.005f;
// 静的形状の供給元へ渡す「動かす物体が届く範囲」の余裕: 速度の 2 tick ぶんに足す固定の長さ (m)。
// ソルバが tick 内で速度を足しても、サスペンションや段差の探りが届く範囲
constexpr float kStaticRegionMargin = 2.0f;
constexpr float kStaticRegionHuge = 1.0e30f; // 非有限の位置 (NaN) の物体は全部を含む範囲にする
// ---- タイヤ (M60h2) ----
// スリップ角の計算で前進速度へ噛ませる下限 [m/s]。この速度までは横力が角ではなく横滑り速度に比例する
// (停止寸前でスリップ角が 90 度に張り付いて車が震えるのを防ぐ)
constexpr float kTireSlipRefSpeed = 2.0f;

// e の親チェーンを LocalTransform から scalar 合成する (M28d)。
// ★WorldMatrix は使わない (物理は TransformSystem 前 = WorldMatrix は 1 tick 古い)。
// 親は運動学的フレーム扱い (同 tick の親の積分結果は伝播しない)
WorldFrame ComposeParentFrame(World& world, EntityID e)
{
    WorldFrame f;
    EntityID cur = world.GetParent(e);
    while (!cur.IsNull()) {
        const auto* plt = world.GetComponent<LocalTransform>(cur);
        if (!plt) {
            break;
        }
        // f' = T_parent ∘ f
        const float px = plt->position.x, py = plt->position.y, pz = plt->position.z;
        const float qx = plt->rotation.x, qy = plt->rotation.y, qz = plt->rotation.z,
                    qw = plt->rotation.w;
        const float sx = plt->scale.x, sy = plt->scale.y, sz = plt->scale.z;
        float rx, ry, rz;
        QuatRotate(qx, qy, qz, qw, sx * f.px, sy * f.py, sz * f.pz, rx, ry, rz);
        f.px = px + rx;
        f.py = py + ry;
        f.pz = pz + rz;
        float nqx, nqy, nqz, nqw;
        QuatMul(qx, qy, qz, qw, f.qx, f.qy, f.qz, f.qw, nqx, nqy, nqz, nqw);
        f.qx = nqx; f.qy = nqy; f.qz = nqz; f.qw = nqw;
        f.sx *= sx; f.sy *= sy; f.sz *= sz;
        f.identity = false;
        cur = world.GetParent(cur);
    }
    return f;
}

// frame ∘ local を適用したワールド position/rotation/scale
void ApplyFrame(const WorldFrame& f, const LocalTransform& lt, XMFLOAT3& outPos, XMFLOAT4& outRot,
                XMFLOAT3& outScale)
{
    if (f.identity) {
        outPos = lt.position;
        outRot = lt.rotation;
        outScale = lt.scale;
        return;
    }
    float rx, ry, rz;
    QuatRotate(f.qx, f.qy, f.qz, f.qw, f.sx * lt.position.x, f.sy * lt.position.y,
               f.sz * lt.position.z, rx, ry, rz);
    outPos = { f.px + rx, f.py + ry, f.pz + rz };
    float qx, qy, qz, qw;
    QuatMul(f.qx, f.qy, f.qz, f.qw, lt.rotation.x, lt.rotation.y, lt.rotation.z, lt.rotation.w,
            qx, qy, qz, qw);
    outRot = { qx, qy, qz, qw };
    outScale = { f.sx * lt.scale.x, f.sy * lt.scale.y, f.sz * lt.scale.z };
}

void SetBodyShape(Body& b, const ColliderComponent& col, const XMFLOAT3& pos,
                  const XMFLOAT4& rot, const XMFLOAT3& scale)
{
    b.pose = shapes::MakePose(col, pos, rot, scale);
    if (b.rb != nullptr && !b.kinematic) {
        shapes::UseHullForDynamicPolygon2D(b.pose, col); // M94h: 動的な多角形は凸包で解く
    }
    b.colliderOffset = {};
    if (col.shape <= collidershape::kCapsule
        && (col.center.x != 0 || col.center.y != 0 || col.center.z != 0)) {
        b.colliderOffset = { b.pose.px - pos.x, b.pose.py - pos.y, b.pose.pz - pos.z };
        b.pose.px = pos.x; b.pose.py = pos.y; b.pose.pz = pos.z;
    }
}

// Effector2D の重なり判定に使う剛体の形状。浮力と同じく shapeCol から組み直す
// (トリガー併用のボディや質量中心オフセットでも同じ姿勢)。コライダー無しは半径 0.5 の球
ShapePose EffectorBodyPose(const Body& b)
{
    ShapePose bp = b.pose;
    if (b.shapeCol) {
        bp = shapes::MakePose(*b.shapeCol, { b.pose.px, b.pose.py, b.pose.pz }, { b.qx, b.qy, b.qz, b.qw },
                              b.scale);
    } else {
        bp.shape = collidershape::kSphere;
        bp.radius = 0.5f;
        bp.identityRot = 1;
    }
    return bp;
}

ShapePose BodyCollisionPose(const Body& b)
{
    ShapePose pose = b.pose;
    if (b.colliderOffset.x != 0 || b.colliderOffset.y != 0 || b.colliderOffset.z != 0) {
        pose.px += b.colliderOffset.x;
        pose.py += b.colliderOffset.y;
        pose.pz += b.colliderOffset.z;
    }
    return pose;
}

// plane2D の逆慣性: Z 軸まわりの成分 (ワールド zz) だけ残す。接触・関節がどんな腕で
// インパルスを入れても X/Y 軸回りの角速度が生まれない (M94a の拘束 A)
void RestrictInertiaToZ(Body& b)
{
    const float zz = b.invI[2][2];
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            b.invI[r][c] = 0.0f;
        }
    }
    b.invI[2][2] = zz;
}

// 一方通行 (M94a): A, B の形状ペア (pa, pb、法線は b→a で ny はその y 成分) の接触を捨てるか。
// 捨てるのは、床 (静的 / kinematic の oneWay) から見て法線が上向きでない接触、または相手の
// tick 開始時の最下点が床の天面 (床の tick 開始時の姿勢) より kOneWaySlop 以上深く、かつ着地の速さで降下していない接触。
// 両方 oneWay なら通常の接触
bool RejectOneWayContact(const Body& A, const Body& B, const ShapePose& pa, const ShapePose& pb,
                         float ny)
{
    if (A.oneWay == B.oneWay) {
        return false;
    }
    const bool floorIsB = B.oneWay;
    const Body& floorBody = floorIsB ? B : A;
    const Body& mover = floorIsB ? A : B;
    if ((floorBody.rb != nullptr && !floorBody.kinematic) || mover.rb == nullptr
        || mover.kinematic) {
        return false;
    }
    const float upward = floorIsB ? ny : -ny;
    if (upward <= 0.0f) {
        return true;
    }
    float minX, minY, minZ, maxX, maxY, maxZ;
    shapes::ComputeAabb(floorIsB ? pb : pa, minX, minY, minZ, maxX, maxY, maxZ);
    if (mover.startMinY >= maxY - OneWayFloorShift(floorBody) - kOneWaySlop) {
        return false;
    }
    return mover.startVy - floorBody.vy >= -kOneWayLandingSpeed;
}

// bodies は収集後に entity.index 昇順へソート済み。generationも一致する対象だけ返す。
int32_t FindBodyIndex(const std::vector<Body>& bodies, EntityID e)
{
    auto it = std::lower_bound(bodies.begin(), bodies.end(), e.index,
                               [](const Body& b, uint32_t idx) { return b.entity.index < idx; });
    if (it != bodies.end() && it->entity == e) {
        return static_cast<int32_t>(it - bodies.begin());
    }
    return -1;
}

// FindBodyIndex のポインタ版。見つからなければ nullptr
Body* FindBody(std::vector<Body>& bodies, EntityID e)
{
    const int32_t i = FindBodyIndex(bodies, e);
    return (i >= 0) ? &bodies[static_cast<size_t>(i)] : nullptr;
}

// q += (ω_quat ⊗ q)·h/2 を 1 回積んで正規化する。hx/hy/hz は「軸 × 半角」で、呼び出し側が
// 自分の式 (角速度 × 0.5 × h / 補正回転 × 0.5) で作って渡す。
// ★姿勢補正 (ApplyPoseRotation)・位置積分・XPBD アタッチの先読みの 3 か所がこの 1 本を通る。
//   先読みは位置積分とビット一致である前提で書かれているので、式を変えるときはここだけを変える
inline void IntegrateQuatNormalized(float hx, float hy, float hz, float& qx, float& qy, float& qz, float& qw)
{
    const float dqw = -(hx * qx + hy * qy + hz * qz);
    const float dqx = hx * qw + hy * qz - hz * qy;
    const float dqy = hy * qw + hz * qx - hx * qz;
    const float dqz = hz * qw + hx * qy - hy * qx;
    qx += dqx;
    qy += dqy;
    qz += dqz;
    qw += dqw;
    const float len2 = qx * qx + qy * qy + qz * qz + qw * qw;
    if (len2 > 1e-12f) {
        const float inv = 1.0f / std::sqrt(len2);
        qx *= inv;
        qy *= inv;
        qz *= inv;
        qw *= inv;
    } else {
        qx = 0.0f;
        qy = 0.0f;
        qz = 0.0f;
        qw = 1.0f;
    }
}

// 姿勢クォータニオンの正規直交基底 (M60e)。複合コライダーは自分の形状を持たないことがあるので
// pose の基底に頼らず姿勢から直接作る
void QuatBasis(float qx, float qy, float qz, float qw, float bx[3], float by[3], float bz[3])
{
    QuatRotate(qx, qy, qz, qw, 1.0f, 0.0f, 0.0f, bx[0], bx[1], bx[2]);
    QuatRotate(qx, qy, qz, qw, 0.0f, 1.0f, 0.0f, by[0], by[1], by[2]);
    QuatRotate(qx, qy, qz, qw, 0.0f, 0.0f, 1.0f, bz[0], bz[1], bz[2]);
}

// 主軸 b_k と主慣性 i_k から慣性テンソル Σ i_k (b_k ⊗ b_k) を組む (M60e)。
// ★逆にしない — 複合では平行軸で足し合わせてから最後に 1 回だけ逆行列を作る
void TensorFromDiag(const float bx[3], const float by[3], const float bz[3], float ix, float iy,
                    float iz, float out[3][3])
{
    const float d[3] = { ix, iy, iz };
    const float* B[3] = { bx, by, bz };
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            out[r][c] = d[0] * B[0][r] * B[0][c] + d[1] * B[1][r] * B[1][c]
                      + d[2] * B[2][r] * B[2][c];
        }
    }
}

// out = B · M · Bᵀ (B の列が bx/by/bz) (M60e)。局所の I⁻¹ を毎サブステップ世界へ回すのに使う。
// ★対角しか持たない単一形状は InvInertiaWorld のままで、こちらを通るのは複合だけ
void RotateTensor(const float bx[3], const float by[3], const float bz[3], const float m[3][3],
                  float out[3][3])
{
    const float* B[3] = { bx, by, bz }; // B[i] = 列 i
    float t[3][3];                      // t = M · Bᵀ
    for (int i = 0; i < 3; ++i) {
        for (int c = 0; c < 3; ++c) {
            t[i][c] = m[i][0] * B[0][c] + m[i][1] * B[1][c] + m[i][2] * B[2][c];
        }
    }
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            out[r][c] = B[0][r] * t[0][c] + B[1][r] * t[1][c] + B[2][r] * t[2][c];
        }
    }
}

// M60e の複合コライダー 1 個ぶんの質量入力 (sub-05)。固定長配列 (旧 kMaxCompoundShapes=16)
// を廃止し、子形状の数だけ vector で扱う。cx/cy/cz は剛体ローカルでの実体の中心
// (box/球/カプセルは形状原点、凸包は実重心)
struct ShapeMassEntry {
    const ColliderComponent* col = nullptr;
    ShapePose pose;         // 剛体ローカルでの姿勢 (子は既に body-local へ畳み済み)
    float vol = 0.0f;
    float cx = 0.0f, cy = 0.0f, cz = 0.0f;
    bool hullValid = false; // 凸包の実質量特性を使うか
    float hullI[3][3] = {}; // 凸包の重心まわりフルテンソル (密度 1、子ローカル軸)
};

// 凸包 (shape=5) なら実体積・実重心・フルテンソルで e を上書きする (M60f の単体ボディ経路と
// 同じ ConvexMassProperties を使う)。box/球/カプセル、または凸包が未生成のときは何もしない。
// e.cx/cy/cz は呼び出し前の値 (剛体ローカルでの形状原点) へ、子の姿勢で回した重心オフセットを足す
void FillConvexShapeMass(ShapeMassEntry& e, float sx, float sy, float sz)
{
    if (e.col->shape != collidershape::kConvex) {
        return;
    }
    const ConvexHullData* h = static_cast<const ConvexHullData*>(e.pose.meshData);
    if (!h || !h->Valid()) {
        return;
    }
    float vol = 0.0f;
    XMFLOAT3 com{};
    float I[3][3];
    ConvexMassProperties(*h, sx, sy, sz, vol, com, I);
    if (!(vol > 1e-12f)) {
        return;
    }
    e.vol = vol;
    e.cx += com.x * e.pose.bx[0] + com.y * e.pose.by[0] + com.z * e.pose.bz[0];
    e.cy += com.x * e.pose.bx[1] + com.y * e.pose.by[1] + com.z * e.pose.bz[1];
    e.cz += com.x * e.pose.bx[2] + com.y * e.pose.by[2] + com.z * e.pose.bz[2];
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            e.hullI[r][c] = I[r][c];
        }
    }
    e.hullValid = true;
}

// 3x3 の線形方程式 A x = b を Cramer で解く (M59f1)。除算しか増やさないので決定論的。
// 行列式がほぼ 0 なら false を返して呼び側が「何もしない」を選べるようにする
bool Solve3x3(const float a[3][3], const float b[3], float out[3])
{
    const float c00 = a[1][1] * a[2][2] - a[1][2] * a[2][1];
    const float c01 = a[1][2] * a[2][0] - a[1][0] * a[2][2];
    const float c02 = a[1][0] * a[2][1] - a[1][1] * a[2][0];
    const float det = a[0][0] * c00 + a[0][1] * c01 + a[0][2] * c02;
    if (det > -1e-12f && det < 1e-12f) {
        return false;
    }
    const float inv = 1.0f / det;
    const float c10 = a[0][2] * a[2][1] - a[0][1] * a[2][2];
    const float c11 = a[0][0] * a[2][2] - a[0][2] * a[2][0];
    const float c12 = a[0][1] * a[2][0] - a[0][0] * a[2][1];
    const float c20 = a[0][1] * a[1][2] - a[0][2] * a[1][1];
    const float c21 = a[0][2] * a[1][0] - a[0][0] * a[1][2];
    const float c22 = a[0][0] * a[1][1] - a[0][1] * a[1][0];
    out[0] = (c00 * b[0] + c10 * b[1] + c20 * b[2]) * inv;
    out[1] = (c01 * b[0] + c11 * b[1] + c21 * b[2]) * inv;
    out[2] = (c02 * b[0] + c12 * b[1] + c22 * b[2]) * inv;
    return true;
}

// 3x3 の逆行列 (M60a)。拘束ブロックは同じ K で何度も解くので逆を 1 回だけ作って持つ。
// 行列式がほぼ 0 (= 誰も動かせない拘束) なら false (呼び側はブロックごと捨てる)
bool Invert3x3(const float a[3][3], float out[3][3])
{
    const float c00 = a[1][1] * a[2][2] - a[1][2] * a[2][1];
    const float c01 = a[1][2] * a[2][0] - a[1][0] * a[2][2];
    const float c02 = a[1][0] * a[2][1] - a[1][1] * a[2][0];
    const float det = a[0][0] * c00 + a[0][1] * c01 + a[0][2] * c02;
    if (det > -1e-12f && det < 1e-12f) {
        return false;
    }
    const float inv = 1.0f / det;
    out[0][0] = c00 * inv;
    out[1][0] = c01 * inv;
    out[2][0] = c02 * inv;
    out[0][1] = (a[0][2] * a[2][1] - a[0][1] * a[2][2]) * inv;
    out[1][1] = (a[0][0] * a[2][2] - a[0][2] * a[2][0]) * inv;
    out[2][1] = (a[0][1] * a[2][0] - a[0][0] * a[2][1]) * inv;
    out[0][2] = (a[0][1] * a[1][2] - a[0][2] * a[1][1]) * inv;
    out[1][2] = (a[0][2] * a[1][0] - a[0][0] * a[1][2]) * inv;
    out[2][2] = (a[0][0] * a[1][1] - a[0][1] * a[1][0]) * inv;
    return true;
}

// 接触点方向 d の有効質量逆数: invMass + d·((I⁻¹(r×d))×r)
float EffectiveMassInv(const Body& b, float rx, float ry, float rz, float dx, float dy, float dz)
{
    float cx, cy, cz;
    Cross(rx, ry, rz, dx, dy, dz, cx, cy, cz);
    float ix, iy, iz;
    MulInvI(b.invI, cx, cy, cz, ix, iy, iz);
    float ox, oy, oz;
    Cross(ix, iy, iz, rx, ry, rz, ox, oy, oz);
    return b.invMass + dx * ox + dy * oy + dz * oz;
}

// インパルス j·(dx,dy,dz) を接触点 (r = 点 − 重心) に適用
void ApplyImpulse(Body& b, float rx, float ry, float rz, float jx, float jy, float jz, float sign)
{
    b.vx += jx * b.invMass * sign;
    b.vy += jy * b.invMass * sign;
    b.vz += jz * b.invMass * sign;
    float cx, cy, cz;
    Cross(rx, ry, rz, jx * sign, jy * sign, jz * sign, cx, cy, cz);
    float ix, iy, iz;
    MulInvI(b.invI, cx, cy, cz, ix, iy, iz);
    b.wx += ix;
    b.wy += iy;
    b.wz += iz;
}

// ---- 拘束ブロック (M60a) ----
// 関節を表す 1〜3 自由度の速度拘束。線形ブロック (共通のアンカー点まわり、方向 d[i]) と
// 角ブロック (軸 d[i]) があり、`angular` で分岐する。接触制約 (ContactConstraint) とは別物。
// ★自由度ごとの行を独立に (Gauss-Seidel で) 解かない — アンカーが質量中心から離れると K が悪条件で
//   8 反復でも収束しない。ブロックごと K⁻¹ を掛ける (1 反復で厳密)
// ★K⁻¹ は生成時に 1 回だけ作る。count < 3 の余りは単位行列で埋める (解く側は常に 3x3 の積)
// ★clamp (lo/hi) が意味を持つのは count==1 (リミット / モータ) だけ。等式は ±kJointRowUnbounded
// ★bias に位置誤差を入れない (位置補正は別パス)。bias が入るのはモータの目標速度だけ

// 関節 1 本ぶんの作業データ。Update が tick 頭に jointLinks へ集め、サブステップごとの
// 行ブロック組みと位置補正が読む
struct JointLink {
    EntityID owner;
    // M60d: 書き込み可。破断は `broken` フラグを立てるだけ (ソルバ内から構造変更を起こさない)
    JointComponent* jc = nullptr;
    int32_t ai = -1; // owner の bodies index (-1 = 不動アンカー)
    int32_t bi = -1; // 相手の bodies index (-1 = 不動アンカー)
    // bodies に居ない側の固定ワールドアンカー (相手 null / 変換だけのエンティティ)
    float wax = 0, way = 0, waz = 0;
    float wbx = 0, wby = 0, wbz = 0;
    // 同じく固定側のワールド回転 (body 側は Body の作業用姿勢が正なので使わない)
    float waq[4] = { 0, 0, 0, 1 };
    float wbq[4] = { 0, 0, 0, 1 };
    // ---- リミットのしきい値 (M60c) ----
    // ★tick 頭に 1 回だけ作る (半角の sin/cos で持ち、サブステップの中では三角関数を呼ばない)。
    // limitOn = useLimit かつ範囲が正順。逆転した範囲 (min > max) は行を立てない = 自由
    bool limitOn = false;
    float sinHalfLo = 0.0f, cosHalfLo = 1.0f; // limitMin/2 (Hinge / Cone twist)
    float sinHalfHi = 0.0f, cosHalfHi = 1.0f; // limitMax/2
    float sinSwing = 0.0f, cosSwing = 1.0f;   // swingLimitDeg (Cone のみ)
};

struct ConstraintBlock {
    int32_t ai = -1; // bodies index (-1 = 不動アンカー = ワールド)
    int32_t bi = -1;
    int32_t count = 0;    // 自由度 1..3
    bool angular = false; // true = 角ブロック (ra/rb を使わない)
    float d[3][3] = {};   // 各自由度の方向 / 軸 (単位、互いに直交)
    float ra[3] = {};     // A の質量中心 → アンカー (線形ブロックのみ)
    float rb[3] = {};
    float kinv[3][3] = {}; // 有効質量行列の逆 (余りは単位で埋める)
    float bias[3] = {};
    float lo[3] = { -kJointRowUnbounded, -kJointRowUnbounded, -kJointRowUnbounded };
    float hi[3] = { kJointRowUnbounded, kJointRowUnbounded, kJointRowUnbounded };
    float lambda[3] = {}; // 蓄積 (サブステップ内で閉じる)
    // M60d: 破断の集計先 = jointLinks の添字。-1 = 集計しない。
    // ★モータ行だけが -1 (駆動は反力ではない。数えるとモータを強くしただけで関節が折れる)
    int32_t breakJoint = -1;
};

// 有効質量行列を組んで逆を持たせる。false = 誰も動かせない拘束 (静的同士 / 睡眠中) で、
// 呼び側はブロックごと捨てる
bool FinalizeConstraintBlock(ConstraintBlock& blk, const Body& A, const Body& B)
{
    float K[3][3] = {};
    if (blk.angular) {
        // K_ij = d_i · ((Ia⁻¹ + Ib⁻¹) d_j)
        for (int j = 0; j < blk.count; ++j) {
            float ax, ay, az, bx, by, bz;
            MulInvI(A.invI, blk.d[j][0], blk.d[j][1], blk.d[j][2], ax, ay, az);
            MulInvI(B.invI, blk.d[j][0], blk.d[j][1], blk.d[j][2], bx, by, bz);
            const float sx = ax + bx, sy = ay + by, sz = az + bz;
            for (int i = 0; i < blk.count; ++i) {
                K[i][j] = blk.d[i][0] * sx + blk.d[i][1] * sy + blk.d[i][2] * sz;
            }
        }
    } else {
        // K_ij = (1/ma + 1/mb)(d_i·d_j) + d_i · [(Ia⁻¹(ra×d_j))×ra + (Ib⁻¹(rb×d_j))×rb]
        // (i==j なら EffectiveMassInv と同じ式。非対角がここで初めて出てくる)
        const float invm = A.invMass + B.invMass;
        for (int j = 0; j < blk.count; ++j) {
            float cx, cy, cz, ix, iy, iz;
            float oax, oay, oaz, obx, oby, obz;
            Cross(blk.ra[0], blk.ra[1], blk.ra[2], blk.d[j][0], blk.d[j][1], blk.d[j][2], cx, cy,
                  cz);
            MulInvI(A.invI, cx, cy, cz, ix, iy, iz);
            Cross(ix, iy, iz, blk.ra[0], blk.ra[1], blk.ra[2], oax, oay, oaz);
            Cross(blk.rb[0], blk.rb[1], blk.rb[2], blk.d[j][0], blk.d[j][1], blk.d[j][2], cx, cy,
                  cz);
            MulInvI(B.invI, cx, cy, cz, ix, iy, iz);
            Cross(ix, iy, iz, blk.rb[0], blk.rb[1], blk.rb[2], obx, oby, obz);
            const float sx = oax + obx, sy = oay + oby, sz = oaz + obz;
            for (int i = 0; i < blk.count; ++i) {
                const float dot = blk.d[i][0] * blk.d[j][0] + blk.d[i][1] * blk.d[j][1]
                                + blk.d[i][2] * blk.d[j][2];
                K[i][j] = invm * dot + blk.d[i][0] * sx + blk.d[i][1] * sy + blk.d[i][2] * sz;
            }
        }
    }
    for (int i = blk.count; i < 3; ++i) {
        K[i][i] = 1.0f; // 余りは単位 (K も K⁻¹ もブロック対角になり、余りの自由度が混ざらない)
    }
    return Invert3x3(K, blk.kinv);
}

// 拘束ブロックを 1 つ解く。接触の各段と同じ「Δλ を計算 → 累積してクランプ → 差分を適用」。
// A / B は呼び側が解決済み (不動アンカーは invMass 0 / invI 零行列の番人ボディ)
void SolveConstraintBlock(ConstraintBlock& blk, Body& A, Body& B)
{
    float cdot[3] = { 0.0f, 0.0f, 0.0f };
    if (blk.angular) {
        const float rwx = A.wx - B.wx, rwy = A.wy - B.wy, rwz = A.wz - B.wz;
        for (int i = 0; i < blk.count; ++i) {
            cdot[i] = rwx * blk.d[i][0] + rwy * blk.d[i][1] + rwz * blk.d[i][2];
        }
    } else {
        float wax, way, waz, wbx, wby, wbz;
        Cross(A.wx, A.wy, A.wz, blk.ra[0], blk.ra[1], blk.ra[2], wax, way, waz);
        Cross(B.wx, B.wy, B.wz, blk.rb[0], blk.rb[1], blk.rb[2], wbx, wby, wbz);
        const float rvx = (A.vx + wax) - (B.vx + wbx);
        const float rvy = (A.vy + way) - (B.vy + wby);
        const float rvz = (A.vz + waz) - (B.vz + wbz);
        for (int i = 0; i < blk.count; ++i) {
            cdot[i] = rvx * blk.d[i][0] + rvy * blk.d[i][1] + rvz * blk.d[i][2];
        }
    }
    float rhs[3] = { 0.0f, 0.0f, 0.0f };
    for (int i = 0; i < blk.count; ++i) {
        rhs[i] = -(cdot[i] - blk.bias[i]);
    }
    // 余りは rhs 0 かつ K⁻¹ がブロック対角なので、そのまま 3x3 の積で書ける
    float jx = 0.0f, jy = 0.0f, jz = 0.0f;
    bool any = false;
    for (int i = 0; i < blk.count; ++i) {
        const float dl = blk.kinv[i][0] * rhs[0] + blk.kinv[i][1] * rhs[1] + blk.kinv[i][2] * rhs[2];
        const float old = blk.lambda[i];
        float now = old + dl;
        if (now < blk.lo[i]) {
            now = blk.lo[i];
        } else if (now > blk.hi[i]) {
            now = blk.hi[i];
        }
        const float step = now - old;
        blk.lambda[i] = now;
        if (step != 0.0f) {
            any = true;
            jx += blk.d[i][0] * step;
            jy += blk.d[i][1] * step;
            jz += blk.d[i][2] * step;
        }
    }
    if (!any) {
        return;
    }
    if (blk.angular) {
        // 純粋な角インパルス (並進には効かない)。転がり抵抗 (M59f2) と同じ形
        float ix, iy, iz;
        MulInvI(A.invI, jx, jy, jz, ix, iy, iz);
        A.wx += ix;
        A.wy += iy;
        A.wz += iz;
        MulInvI(B.invI, jx, jy, jz, ix, iy, iz);
        B.wx -= ix;
        B.wy -= iy;
        B.wz -= iz;
    } else {
        ApplyImpulse(A, blk.ra[0], blk.ra[1], blk.ra[2], jx, jy, jz, 1.0f);
        ApplyImpulse(B, blk.rb[0], blk.rb[1], blk.rb[2], jx, jy, jz, -1.0f);
    }
}

// ---- 関節の幾何ヘルパ (M60b) ----

// 単位ベクトル n に直交する 2 方向を決定論的に作る (接触の接線基底と同じ古典手法)
void OrthoBasis(float nx, float ny, float nz, float t1[3], float t2[3])
{
    float ax, ay, az;
    if (std::fabs(nx) >= 0.57735f) { // 1/sqrt(3): 最も長い成分を避けて桁落ちを防ぐ
        ax = ny;
        ay = -nx;
        az = 0.0f;
    } else {
        ax = 0.0f;
        ay = nz;
        az = -ny;
    }
    const float al = std::sqrt(ax * ax + ay * ay + az * az);
    if (al > 1e-8f) {
        t1[0] = ax / al;
        t1[1] = ay / al;
        t1[2] = az / al;
    } else {
        t1[0] = 1.0f;
        t1[1] = 0.0f;
        t1[2] = 0.0f;
    }
    Cross(nx, ny, nz, t1[0], t1[1], t1[2], t2[0], t2[1], t2[2]);
}

// 関節の軸をワールドへ (owner の姿勢で回して正規化)。縮退軸なら false
bool JointAxisWorld(const float q[4], const JointComponent& jc, float out[3])
{
    QuatRotate(q[0], q[1], q[2], q[3], jc.axis.x, jc.axis.y, jc.axis.z, out[0], out[1], out[2]);
    const float l2 = out[0] * out[0] + out[1] * out[1] + out[2] * out[2];
    if (l2 < 1e-12f) {
        return false;
    }
    const float inv = 1.0f / std::sqrt(l2);
    out[0] *= inv;
    out[1] *= inv;
    out[2] *= inv;
    return true;
}

// 相対姿勢の「誤差回転」 qE = qB ⊗ conj(qA ⊗ restRotation) (ワールド左作用) を返す (M60b)。
// 意味は「B があるべき姿勢からどれだけ余分に回っているか」。
// ★w を正へ揃える (揃えないと 180 度側へ回そうとして関節が裏返る)。反転は 4 成分すべて —
//   ツイスト角は (ベクトル部·軸, w) を半角 sin/cos の 1 組として読むので、片方だけだと符号が壊れる
void JointRelativeQuat(const float qa[4], const float qb[4], const JointComponent& jc,
                       float out[4])
{
    float tx, ty, tz, tw; // qBtarget = qA ⊗ qRest
    QuatMul(qa[0], qa[1], qa[2], qa[3], jc.restRotation.x, jc.restRotation.y, jc.restRotation.z,
            jc.restRotation.w, tx, ty, tz, tw);
    QuatMul(qb[0], qb[1], qb[2], qb[3], -tx, -ty, -tz, tw, out[0], out[1], out[2], out[3]);
    if (out[3] < 0.0f) {
        out[0] = -out[0];
        out[1] = -out[1];
        out[2] = -out[2];
        out[3] = -out[3];
    }
}

// 相対姿勢の誤差をワールドの回転ベクトルで返す (M60b)。
// 取り出しは 2·(x,y,z) = 2·sin(θ/2)·軸 の近似 (★acos を通さない)
void JointOrientationError(const float qa[4], const float qb[4], const JointComponent& jc,
                           float out[3])
{
    float e[4];
    JointRelativeQuat(qa, qb, jc, e);
    out[0] = 2.0f * e[0];
    out[1] = 2.0f * e[1];
    out[2] = 2.0f * e[2];
}

// 関節角 θ (= owner が connected に対して軸まわりにどれだけ回っているか) の半角 sin/cos を
// 返す (M60c)。false = ツイストが縮退 (θ ≈ ±180°) して向きが決まらない。
// ★acos も atan2 も通さない。qE の w が正なので θ/2 ∈ [-90°, 90°] = 大小比較は半角のままで単調
// ★qE は「B が余分に回っている量」なので、owner から見た角はベクトル部の符号を反転する
//   (間違えるとリミットもモータも裏返る)
// ★軸成分だけを取り出して単位化する (swing-twist の twist 側)。コーンでは swing 込みの半角を
//   twist と読むとツイストリミットが誤爆する
// 既知の限界: θ は [-180°, 180°] に折り返る = 回転数を数えない (無限に回すモータとリミットの併用は想定外)
bool JointTwistHalf(const float qe[4], const float ax[3], float& sinHalf, float& cosHalf)
{
    const float s = -(qe[0] * ax[0] + qe[1] * ax[1] + qe[2] * ax[2]);
    const float c = qe[3];
    const float n2 = s * s + c * c;
    if (n2 < 1e-12f) {
        return false;
    }
    const float inv = 1.0f / std::sqrt(n2);
    sinHalf = s * inv;
    cosHalf = c * inv;
    return true;
}

// コーンの「相手側が担いでいる軸」をワールドで返す (M60c)。rest では owner の軸と一致する。
// 相手ローカルでの表現は conj(restRotation)·axis。swing 角はこの軸と owner 側の軸のなす角
bool JointConeAxisB(const float qb[4], const JointComponent& jc, float out[3])
{
    float lx, ly, lz;
    QuatRotate(-jc.restRotation.x, -jc.restRotation.y, -jc.restRotation.z, jc.restRotation.w,
               jc.axis.x, jc.axis.y, jc.axis.z, lx, ly, lz);
    QuatRotate(qb[0], qb[1], qb[2], qb[3], lx, ly, lz, out[0], out[1], out[2]);
    const float l2 = out[0] * out[0] + out[1] * out[1] + out[2] * out[2];
    if (l2 < 1e-12f) {
        return false;
    }
    const float inv = 1.0f / std::sqrt(l2);
    out[0] *= inv;
    out[1] *= inv;
    out[2] *= inv;
    return true;
}

// ---- 関節リミット (M60c) ----
// 速度行 (範囲外なら押し戻す 1 行を積む) と位置補正 (はみ出しを姿勢 / 並進で戻す) が同じ判定を使う。
// ★判定の式はここ 1 か所 — 2 か所で食い違うと「行は立つのに位置補正が戻さない」関節になる

// ツイスト角 (Hinge の回転角 / Cone のツイスト角) のはみ出し。sh / ch = 関節角の半角 sin/cos (JointTwistHalf)。
// over > 0 ⇔ θ > hi、under > 0 ⇔ θ < lo — sin(θ/2 − hi/2) > 0 ⇔ θ > hi (どちらも [-90°,90°] なので単調)。
// 値は「はみ出した半角の sin」なので、位置補正は 2 倍して戻す量に使う
void TwistLimitError(const JointLink& l, float sh, float ch, float& over, float& under)
{
    over = sh * l.cosHalfHi - ch * l.sinHalfHi;
    under = l.sinHalfLo * ch - l.cosHalfLo * sh;
}

// コーンのスイング角 (軸そのものが円錐から出たか)。出ていれば true で、
// n = 軸 × 相手の軸 (nl = |n| = sinθ) と dot = cosθ を返す。
// ★真裏 (180°) は回す向きが決められないので false — swingLimitDeg の上限を 179 に切ってあるので通常は届かない
bool SwingLimitAxis(const JointLink& l, const float ax[3], const float axB[3], float& dot, float& nx, float& ny,
                    float& nz, float& nl)
{
    dot = ax[0] * axB[0] + ax[1] * axB[1] + ax[2] * axB[2];
    if (dot < l.cosSwing) { // cos は単調減少なので「角が大きい」
        Cross(ax[0], ax[1], ax[2], axB[0], axB[1], axB[2], nx, ny, nz);
        nl = std::sqrt(nx * nx + ny * ny + nz * nz);
        return nl > 1e-6f;
    }
    return false;
}

// スライダの変位 u = (アンカーA − アンカーB)·軸 = owner が +軸側へ滑った量 [m]
float SliderDisplacement(float pax, float pay, float paz, float pbx, float pby, float pbz, const float ax[3])
{
    return (pax - pbx) * ax[0] + (pay - pby) * ax[1] + (paz - pbz) * ax[2];
}

// 関節の行ブロックの共通部分。breakJoint = 破断の集計先 (-1 = 数えない。ConstraintBlock::breakJoint)
void InitJointBlock(ConstraintBlock& blk, const JointLink& l, int32_t breakJoint)
{
    blk.ai = l.ai;
    blk.bi = l.bi;
    blk.breakJoint = breakJoint;
}

// 線形の行の腕 = 質量中心からアンカーへ (M59f1)。com* は hasCom が false なら +0.0f 固定なので
// 「x - (+0.0f) == x」でビットを崩さない
void SetJointArms(ConstraintBlock& blk, const Body& A, const Body& B, float pax, float pay, float paz, float pbx,
                  float pby, float pbz)
{
    blk.ra[0] = pax - A.pose.px - A.comx;
    blk.ra[1] = pay - A.pose.py - A.comy;
    blk.ra[2] = paz - A.pose.pz - A.comz;
    blk.rb[0] = pbx - B.pose.px - B.comx;
    blk.rb[1] = pby - B.pose.py - B.comy;
    blk.rb[2] = pbz - B.pose.pz - B.comz;
}

// 有効質量を組んで積む。組めない = 誰も動かせない (静的同士 / 睡眠中) ブロックは捨てる
void PushJointBlock(std::vector<ConstraintBlock>& out, ConstraintBlock& blk, const Body& A, const Body& B)
{
    if (FinalizeConstraintBlock(blk, A, B)) {
        out.push_back(blk);
    }
}

// リミット行はどれも片側不等式の 1 行: 違反している向きの速度が cdot < 0 になる d を取り、
// λ を [0, ∞) にクランプする (呼び出し側「リミット行 (M60c)」の注記)。範囲内なら何も積まない

// 角度リミット (Hinge の回転角 / Cone のツイスト角)
void AppendTwistLimitRow(std::vector<ConstraintBlock>& out, const JointLink& l, int32_t breakJoint, const Body& A,
                         const Body& B, const float qa[4], const float qb[4], const float ax[3])
{
    float qe[4];
    JointRelativeQuat(qa, qb, *l.jc, qe);
    float sh, ch;
    if (!JointTwistHalf(qe, ax, sh, ch)) {
        return;
    }
    float over = 0.0f, under = 0.0f;
    TwistLimitError(l, sh, ch, over, under);
    float sgn = 0.0f;
    if (over > 0.0f) {
        sgn = -1.0f; // θ を増やす速度 (cdot>0) を止めたい → d = -軸
    } else if (under > 0.0f) {
        sgn = 1.0f;
    }
    if (sgn == 0.0f) {
        return;
    }
    ConstraintBlock blk;
    InitJointBlock(blk, l, breakJoint); // M60d: リミットは反力なので数える
    blk.count = 1;
    blk.angular = true;
    for (int k = 0; k < 3; ++k) {
        blk.d[0][k] = sgn * ax[k];
    }
    blk.lo[0] = 0.0f; // 押し戻す向きにだけ効く
    blk.hi[0] = kJointRowUnbounded;
    PushJointBlock(out, blk, A, B);
}

// コーンのスイング角 (軸そのものが円錐から出たら止める)
void AppendSwingLimitRow(std::vector<ConstraintBlock>& out, const JointLink& l, int32_t breakJoint, const Body& A,
                         const Body& B, const float qb[4], const float ax[3])
{
    float axB[3];
    if (!JointConeAxisB(qb, *l.jc, axB)) {
        return;
    }
    float dot = 0.0f, nx = 0.0f, ny = 0.0f, nz = 0.0f, nl = 0.0f;
    if (!SwingLimitAxis(l, ax, axB, dot, nx, ny, nz, nl)) {
        return;
    }
    ConstraintBlock blk;
    InitJointBlock(blk, l, breakJoint); // M60d
    blk.count = 1;
    blk.angular = true;
    // B は n まわりに swing 角だけ余分に回っている → d = n なら「swing を増やす速度」が cdot < 0 になる
    blk.d[0][0] = nx / nl;
    blk.d[0][1] = ny / nl;
    blk.d[0][2] = nz / nl;
    blk.lo[0] = 0.0f;
    blk.hi[0] = kJointRowUnbounded;
    PushJointBlock(out, blk, A, B);
}

// スライダの変位リミット (軸方向の並進)
void AppendSliderLimitRow(std::vector<ConstraintBlock>& out, const JointLink& l, int32_t breakJoint, const Body& A,
                          const Body& B, float pax, float pay, float paz, float pbx, float pby, float pbz,
                          const float ax[3])
{
    const float u = SliderDisplacement(pax, pay, paz, pbx, pby, pbz, ax);
    float sgn = 0.0f;
    if (u > l.jc->limitMax) {
        sgn = -1.0f;
    } else if (u < l.jc->limitMin) {
        sgn = 1.0f;
    }
    if (sgn == 0.0f) {
        return;
    }
    ConstraintBlock blk;
    InitJointBlock(blk, l, breakJoint); // M60d
    blk.count = 1;
    blk.angular = false;
    for (int k = 0; k < 3; ++k) {
        blk.d[0][k] = sgn * ax[k];
    }
    SetJointArms(blk, A, B, pax, pay, paz, pbx, pby, pbz);
    blk.lo[0] = 0.0f;
    blk.hi[0] = kJointRowUnbounded;
    PushJointBlock(out, blk, A, B);
}

// 位置補正パスから姿勢を回す (M60b)。質量中心まわりに回すのは位置積分と同じ規約。
// 形状の基底は組み直す — 同じパスの接触判定がこの pose を読むため
void ApplyPoseRotation(Body& b, float ex, float ey, float ez)
{
    float comWx = b.pose.px, comWy = b.pose.py, comWz = b.pose.pz;
    if (b.hasCom) {
        comWx += b.comx;
        comWy += b.comy;
        comWz += b.comz;
    }
    IntegrateQuatNormalized(ex * 0.5f, ey * 0.5f, ez * 0.5f, b.qx, b.qy, b.qz, b.qw);
    if (b.hasCom) {
        float ox, oy, oz;
        QuatRotate(b.qx, b.qy, b.qz, b.qw, b.comLx, b.comLy, b.comLz, ox, oy, oz);
        b.comx = ox;
        b.comy = oy;
        b.comz = oz;
        b.pose.px = comWx - ox;
        b.pose.py = comWy - oy;
        b.pose.pz = comWz - oz;
    }
    if (b.col) {
        const XMFLOAT3 pos = { b.pose.px, b.pose.py, b.pose.pz };
        const XMFLOAT4 rot = { b.qx, b.qy, b.qz, b.qw };
        SetBodyShape(b, *b.col, pos, rot, b.scale);
    }
}

// 軸 n まわりに姿勢を回したときの「回しやすさ」 n·I⁻¹·n (位置補正の質量比に使う)
float AngularCorrectionWeight(const Body& b, float nx, float ny, float nz)
{
    float ix, iy, iz;
    MulInvI(b.invI, nx, ny, nz, ix, iy, iz);
    const float k = nx * ix + ny * iy + nz * iz;
    return (k > 0.0f) ? k : 0.0f;
}

// サブステップ 1 回ぶんの接触列 (key 昇順) を tick 全体の列へ合流させる (M59g2)。
// 同じペアが複数のサブステップで出たらインパルスを足し、幾何は後のもので上書きする。
// どちらも key 昇順なので線形マージで済む (順序が結果のビットを決めるので手順は固定)
void MergeSubstepContacts(const std::vector<SolidContact>& sub, std::vector<SolidContact>& acc)
{
    if (sub.empty()) {
        return;
    }
    if (acc.empty()) {
        acc = sub;
        return;
    }
    std::vector<SolidContact> merged;
    merged.reserve(acc.size() + sub.size());
    size_t i = 0, j = 0;
    while (i < acc.size() && j < sub.size()) {
        if (acc[i].key < sub[j].key) {
            merged.push_back(acc[i++]);
        } else if (sub[j].key < acc[i].key) {
            merged.push_back(sub[j++]);
        } else {
            SolidContact c = sub[j];          // 幾何は後のサブステップを採る
            c.impulse += acc[i].impulse;      // インパルスは足す
            merged.push_back(c);
            ++i;
            ++j;
        }
    }
    while (i < acc.size()) {
        merged.push_back(acc[i++]);
    }
    while (j < sub.size()) {
        merged.push_back(sub[j++]);
    }
    acc.swap(merged);
}

// 形状単位インパルス (sub-05)。entity.index 昇順の一覧内で、同じエンティティが 2 件以上
// 並んでいたら合算して 1 件に畳む (複数の相手と同じサブステップで当たった分)。
// MergeSubstepShapeImpulses に渡す前提 (どちらの入力も呼ぶ前に重複が無いこと)
void DedupeShapeImpulses(std::vector<ShapeImpulse>& v)
{
    if (v.size() < 2) {
        return;
    }
    std::sort(v.begin(), v.end(), [](const ShapeImpulse& a, const ShapeImpulse& b) {
        return a.entity.index < b.entity.index;
    });
    size_t w = 0;
    for (size_t k = 0; k < v.size(); ++k) {
        if (w > 0 && v[w - 1].entity.index == v[k].entity.index) {
            v[w - 1].impulse += v[k].impulse;
        } else {
            v[w++] = v[k];
        }
    }
    v.resize(w);
}

// MergeSubstepContacts の形状単位版。key の代わりに entity.index で線形マージする
// (両方とも DedupeShapeImpulses 済み = 重複無しが前提)
void MergeSubstepShapeImpulses(const std::vector<ShapeImpulse>& sub, std::vector<ShapeImpulse>& acc)
{
    if (sub.empty()) {
        return;
    }
    if (acc.empty()) {
        acc = sub;
        return;
    }
    std::vector<ShapeImpulse> merged;
    merged.reserve(acc.size() + sub.size());
    size_t i = 0, j = 0;
    while (i < acc.size() && j < sub.size()) {
        if (acc[i].entity.index < sub[j].entity.index) {
            merged.push_back(acc[i++]);
        } else if (sub[j].entity.index < acc[i].entity.index) {
            merged.push_back(sub[j++]);
        } else {
            ShapeImpulse s = acc[i];
            s.impulse += sub[j].impulse;
            merged.push_back(s);
            ++i;
            ++j;
        }
    }
    while (i < acc.size()) {
        merged.push_back(acc[i++]);
    }
    while (j < sub.size()) {
        merged.push_back(sub[j++]);
    }
    acc.swap(merged);
}

// ---- CCD (M59j) ----

// 移動体を掃引するときの外接球半径。box / capsule では真の形状より大きい = TOI は手前に出る
// (貫通しない側の誤差。手前で止まったぶんは離散ソルバが詰める)
float CcdBoundingRadius(const ShapePose& p)
{
    if (p.shape == collidershape::kSphere) {
        return p.radius;
    }
    if (p.shape == collidershape::kBox) {
        return std::sqrt(p.hx * p.hx + p.hy * p.hy + p.hz * p.hz);
    }
    if (p.shape == collidershape::kCapsule) {
        return p.halfSeg + p.radius;
    }
    if (p.shape == collidershape::kConvex) { // M60f: 生成時に測った外接半径。スケールは最大成分で保守側へ
        const ConvexHullData* h = static_cast<const ConvexHullData*>(p.meshData);
        const float s = std::max(std::fabs(p.sx), std::max(std::fabs(p.sy), std::fabs(p.sz)));
        return h ? h->boundRadius * s : 0.0f;
    }
    return 0.0f; // mesh / terrain は動的ボディになれない (収集時に col が外れている)
}

// 外接球を (ox,oy,oz) から方向 (dx,dy,dz) へ maxDist まで掃引し、target に最初に触れる距離を返す。
// sphere/capsule は「半径を膨らませた形状へのレイ」の解析解、box/mesh/terrain は DistanceToShape の
// 保守的前進 (SphereCastWorld と同じ 2 本立て)。
// ★SphereCastWorld は呼ばない (WorldMatrix 基準 = この時点では 1 tick 古い)。bodies[] の pose で掃引する
bool CcdSweepTarget(const ShapePose& target, float ox, float oy, float oz, float dx, float dy,
                    float dz, float radius, float maxDist, float& outT, float& onx, float& ony,
                    float& onz, float& opx, float& opy, float& opz)
{
    // ★既に触れている相手は掃引しない (TOI=0 を拾うと壁沿いに滑るボディがその場に凍りつく)
    if (shapes::DistanceToShape(target, ox, oy, oz) - radius <= kCcdTouchEps) {
        return false;
    }
    if (target.shape == collidershape::kSphere || target.shape == collidershape::kCapsule) {
        ShapePose inflated = target;
        inflated.radius += radius;
        float t, nx, ny, nz;
        if (!shapes::Raycast(inflated, ox, oy, oz, dx, dy, dz, maxDist, t, nx, ny, nz)) {
            return false;
        }
        outT = t;
        onx = nx; ony = ny; onz = nz;
        // 掃引球の中心位置から元形状の表面点を復元 (SphereCastWorld と同じ復元式)
        opx = ox + dx * t - nx * radius;
        opy = oy + dy * t - ny * radius;
        opz = oz + dz * t - nz * radius;
        return true;
    }
    // box / mesh / terrain: 保守的前進 (固定回数、ヒット後も回数は消化する = 決定論)
    float ct = 0.0f;
    bool found = false;
    float foundT = 0.0f;
    for (int step = 0; step < kCcdAdvanceSteps; ++step) {
        if (found || ct > maxDist) {
            continue;
        }
        const float px = ox + dx * ct, py = oy + dy * ct, pz = oz + dz * ct;
        const float d = shapes::DistanceToShape(target, px, py, pz) - radius;
        if (d < kCcdTouchEps) {
            found = true;
            foundT = ct;
        } else {
            ct += d;
        }
    }
    if (!found || foundT > maxDist) {
        return false;
    }
    const float px = ox + dx * foundT, py = oy + dy * foundT, pz = oz + dz * foundT;
    float qx, qy, qz;
    shapes::ClosestPointOnShape(target, px, py, pz, qx, qy, qz);
    const float vx = px - qx, vy = py - qy, vz = pz - qz;
    const float vlen = std::sqrt(vx * vx + vy * vy + vz * vz);
    if (vlen < 1e-6f) {
        return false; // 縮退 (中心が形状内)。上の「既に触れている」判定で普通は届かない
    }
    outT = foundT;
    onx = vx / vlen; ony = vy / vlen; onz = vz / vlen;
    opx = qx; opy = qy; opz = qz;
    return true;
}

} // namespace

// M60'c: 剛体収集と同じ親フレーム合成でワールド姿勢を返す公開口 (PhysicsSystem.h 参照)
void ComposeEntityWorldPose(World& world, EntityID e, float& px, float& py, float& pz, float& qx,
                            float& qy, float& qz, float& qw)
{
    px = 0.0f; py = 0.0f; pz = 0.0f;
    qx = 0.0f; qy = 0.0f; qz = 0.0f; qw = 1.0f;
    const auto* lt = world.GetComponent<LocalTransform>(e);
    if (!lt) {
        return;
    }
    const WorldFrame f = ComposeParentFrame(world, e);
    XMFLOAT3 wpos;
    XMFLOAT4 wrot;
    XMFLOAT3 wscale;
    ApplyFrame(f, *lt, wpos, wrot, wscale);
    px = wpos.x; py = wpos.y; pz = wpos.z;
    qx = wrot.x; qy = wrot.y; qz = wrot.z; qw = wrot.w;
}

void ComposeEntityWorldScale(World& world, EntityID e, float& sx, float& sy, float& sz)
{
    sx = 1.0f; sy = 1.0f; sz = 1.0f;
    const auto* lt = world.GetComponent<LocalTransform>(e);
    if (!lt) {
        return;
    }
    const WorldFrame f = ComposeParentFrame(world, e);
    XMFLOAT3 wpos;
    XMFLOAT4 wrot;
    XMFLOAT3 wscale;
    ApplyFrame(f, *lt, wpos, wrot, wscale);
    sx = wscale.x; sy = wscale.y; sz = wscale.z;
}

void PhysicsSystem::AddStaticShapeSource(StaticShapeSource* source)
{
    if (source != nullptr
        && std::find(staticSources_.begin(), staticSources_.end(), source) == staticSources_.end()) {
        staticSources_.push_back(source);
    }
}

void PhysicsSystem::RemoveStaticShapeSource(StaticShapeSource* source)
{
    staticSources_.erase(std::remove(staticSources_.begin(), staticSources_.end(), source),
                         staticSources_.end());
}

void PhysicsSystem::Update(World& world, float dt, std::vector<SolidContact>* outContacts,
                           XpbdBackend* xpbd, std::vector<ShapeImpulse>* outShapeImpulses)
{
    if (outContacts) {
        outContacts->clear();
    }
    if (outShapeImpulses) {
        outShapeImpulses->clear();
    }
    // M80k: 内部フェーズの計測。emplace で前段の Pop → 新段の Push が起きる (std::optional の
    // 契約) ので、この巨大な 1 関数のどこに早期 return が増えても対応が崩れない。
    // 区分 (収集 / 広域 / 狭域 / ソルバ / 書き戻し) はサブステップの外側にある処理を
    // 「収集」、内側の積分〜起床判定を「広域」にまとめるなど大まかな割り当てで、
    // 車輪出力・破断判定・入眠判定・キャラクターコントローラ解決は「ソルバ」「書き戻し」の
    // 前後に相乗りする (5 区分に収める coder 判断、意味の厳密さより計測の安全性を優先)
    std::optional<prof::ScopeTimer> profScope;
    profScope.emplace("phys.collect");
    // 波の時計を 1 tick 進める (浮力はこの tick の時刻 = 進めた後の timeTicks / 60 で評価する。
    // 旧実装の「time += dt してから評価」と同じ位置関係)。全 WaterWave を同じ規則で進める —
    // どれが有効かは描画・浮力とも ResolveActiveWaterWave が決めるので、切り替えても位相が飛ばない。
    // ★時計を PhysicsSystem 内に持たないこと: プロセス内の累積値はスナップショットにもハッシュにも
    //   入らず、2 回目の Play や巻き戻しでリプレイが割れた (レビュー #3)
    {
        const ComponentTypeId waveReq[] = { WaterWaveComponent::sTypeId };
        world.ForEachArchetype(waveReq, [&](Archetype& arch) {
            const int wi = arch.FindTypeIndex(WaterWaveComponent::sTypeId);
            for (uint32_t row = 0; row < arch.Count(); ++row) {
                static_cast<WaterWaveComponent*>(arch.GetPtr(wi, row))->timeTicks += 1;
            }
        });
    }
    // M60'b: 変形体の池をコンポーネントの有無と同期する。
    // ★剛体の存在ゲートより前に置く — 布だけのシーン (剛体ゼロ) でも池は同期される必要がある
    if (xpbd) {
        xpbd->Sync(world);
    }
    // M60'c: 池ごとの導出パラメータ (compliance / damping) の引き先。Sync 直後なので owner は
    // 必ず生きている。池に値をキャッシュしない (正本はコンポーネント。snapshot 復元後も何もしなくて済む)
    std::vector<const RopeComponent*> xpbdParams;
    if (xpbd && !xpbd->Pools().empty()) {
        xpbdParams.reserve(xpbd->Pools().size());
        for (const XpbdBackend::Pool& p : xpbd->Pools()) {
            xpbdParams.push_back(world.GetComponent<RopeComponent>(p.owner));
        }
    }
    // ---- 収集 (動的: Rigidbody + LocalTransform) ----
    std::vector<Body> bodies;
    bool anyCompound = false; // M60e: 複合コライダーを要求した剛体が 1 つでも居るか
    // M94a: plane2D の剛体 / oneWay のコライダーが 1 つでも居るか。居なければ該当の帯ごと通らない
    bool anyPlane2D = false;
    bool anyOneWay = false;
    // M60g1: 存在ゲート。RagdollComponent が 1 つも無ければ部位の探索ごと通らない (ビット同一)
    const bool anyRagdoll = ragdoll::AnyRagdoll(world);
    const ComponentTypeId dynReq[] = { RigidbodyComponent::sTypeId, LocalTransform::sTypeId };
    world.ForEachArchetype(dynReq, [&](Archetype& arch) {
        const int ri = arch.FindTypeIndex(RigidbodyComponent::sTypeId);
        const int li = arch.FindTypeIndex(LocalTransform::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const EntityID e = arch.EntityAt(row);
            if (!IsEntityActive(world, e)) {
                continue;
            }
            auto* rb = static_cast<RigidbodyComponent*>(arch.GetPtr(ri, row));
            auto* lt = static_cast<LocalTransform*>(arch.GetPtr(li, row));
            // M60g1: 休止中のラグドールの骨は kinematic 扱い (アニメが LocalTransform を握っている)。
            // ★分岐ゲートで書く —「係数 0 を掛ける」形にすると -0.0f 化けでワールドハッシュが動く
            const bool held = anyRagdoll && ragdoll::IsPartHeld(world, e);
            const bool kinematic = rb->isKinematic || held;
            Body b;
            b.entity = e;
            b.kinematic = kinematic;
            b.lt = lt;
            b.rb = rb;
            // 親チェーンを合成しワールド姿勢で sim する (M28d。ルートは lt そのまま = 従来通り)
            b.frame = ComposeParentFrame(world, e);
            XMFLOAT3 wpos;
            XMFLOAT4 wrot;
            XMFLOAT3 wscale;
            ApplyFrame(b.frame, *lt, wpos, wrot, wscale);
            b.pose.px = wpos.x;
            b.pose.py = wpos.y;
            b.pose.pz = wpos.z;
            b.scale = wscale;
            b.qx = wrot.x;
            b.qy = wrot.y;
            b.qz = wrot.z;
            b.qw = wrot.w;
            b.vx = rb->velocity.x;
            if (rb->useVerticalInput && !kinematic) {
                // M95: ルートモーションの縦。この tick の縦速度は入力で決め、重力は足さない。消費は収集で行う
                b.vy = rb->verticalInput;
                b.skipGravityY = true;
            } else {
                b.vy = rb->velocity.y;
            }
            rb->useVerticalInput = false;
            b.vz = rb->velocity.z;
            b.wx = rb->angularVelocity.x;
            b.wy = rb->angularVelocity.y;
            b.wz = rb->angularVelocity.z;
            if (held) {
                // ★速度を 0 へ落とす (残すと固定中の骨が相手を突き飛ばし、active 復帰の瞬間に弾け飛ぶ)。
                //   rb 側にも書く — 休止中は書き戻しが走らない (invMass==0)。代入なので -0.0f 化けは無い
                b.vx = 0.0f; b.vy = 0.0f; b.vz = 0.0f;
                b.wx = 0.0f; b.wy = 0.0f; b.wz = 0.0f;
                rb->velocity = { 0.0f, 0.0f, 0.0f };
                rb->angularVelocity = { 0.0f, 0.0f, 0.0f };
            }
            // M94a: 平面拘束。z0 は tick 開始時のワールド z で、サブステップをまたいで同じ値を使う。
            // 姿勢は Z 回転だけに正規化し直し、速度 / 角速度の面外成分も入口で落とす
            if (rb->plane2D && (!kinematic || !held)) {
                b.plane2D = !kinematic;
                b.kinDrive = kinematic;
                anyPlane2D = anyPlane2D || !kinematic;
                b.z0 = b.pose.pz;
                b.vz = 0.0f;
                b.wx = 0.0f;
                b.wy = 0.0f;
                if (b.qx != 0.0f || b.qy != 0.0f) {
                    const float zLen = std::sqrt(b.qz * b.qz + b.qw * b.qw);
                    b.qx = 0.0f;
                    b.qy = 0.0f;
                    if (zLen > 1e-6f) {
                        b.qz /= zLen;
                        b.qw /= zLen;
                    } else {
                        b.qz = 0.0f;
                        b.qw = 1.0f;
                    }
                }
            }
            // コライダーがあり isTrigger==0 ならソリッド。メッシュ (shape=3) は静的/kinematic 専用で
            // 動的剛体では無視する (慣性を定義しない)。取得は質量計算より前 (質量導出が体積を要る)
            auto* col = world.GetComponent<ColliderComponent>(e);
            if (col && col->shape == collidershape::kMesh && !kinematic) {
                col = nullptr;
            }
            if (col && col->shape == collidershape::kEdge2D) {
                // M94h: 辺の列は静的専用 (線分ごとの箱を静的収集で作る)。動的 / kinematic に付いていたら無視する
                static bool warned = false;
                if (!warned) {
                    warned = true;
                    MYE_LOG_WARN("[phys] Edge2D collider on a Rigidbody entity is ignored (static only)");
                }
                col = nullptr;
            }
            const PhysMat* mat = col ? physmat::Resolve(col->physMaterial) : nullptr; // M59a2
            b.shapeCol = col; // M59b: 空力の基準面積も同じ「形状」の読みを共有する
            const float mass = ResolveBodyMass(*rb, col, mat, wscale.x, wscale.y, wscale.z);
            b.invMass = kinematic ? 0.0f : (1.0f / mass);
            b.restitution = SelectRestitution(col, rb, mat);
            b.freezeRot = rb->freezeRotation || kinematic;
            // M59f1: ジャイロ項と質量中心オフセット。どちらも既定は無効 (無効なら従来側 = ビット同一)
            b.gyro = rb->gyroscopic;
            if (rb->compoundColliders) {
                anyCompound = true; // M60e: 1 個も無ければ子形状の探索ごと通らない
            }
            // M59h: 眠っているボディは不動として収集する。ブロードフェーズには残す
            // (残さないと起きているボディがすり抜ける)
            b.awakeInvMass = b.invMass;
            b.awakeFreezeRot = b.freezeRot;
            if (rb->isSleeping && !kinematic) {
                b.sleeping = true;
                b.invMass = 0.0f;
                b.freezeRot = true;
            }
            if (rb->centerOfMass.x != 0.0f || rb->centerOfMass.y != 0.0f
                || rb->centerOfMass.z != 0.0f) {
                // ワールドスケールを掛けてローカルオフセットを作る (形状の寸法と同じ扱い)
                b.comLx = rb->centerOfMass.x * wscale.x;
                b.comLy = rb->centerOfMass.y * wscale.y;
                b.comLz = rb->centerOfMass.z * wscale.z;
                b.hasCom = true;
            }
            if (col && !col->isTrigger) {
                b.solid = true;
                b.ownShape = true; // M60e
                b.col = col;
                b.friction = SelectFriction(*col, mat);
                b.frictionS = SelectStaticFriction(*col, mat);   // M59f2
                b.roll = SelectRollingResistance(*col, mat);     // M59f2
                b.adhesion = SelectAdhesion(mat);                 // M60d
                b.layer = col->layer; // M36a
                b.mask = col->mask;
                if (col->oneWay) {
                    b.oneWay = true; // M94a
                    anyOneWay = true;
                }
            }
            bodies.push_back(b);
        }
    });

    // ---- 複合コライダー (M60e) の材料 ----
    // 存在ゲート: compoundColliders を立てた剛体が 1 個も無ければ祖先探索も合成も通らない
    struct CompoundShape {
        const ColliderComponent* col = nullptr;
        EntityID owner;                           // 集約先の剛体 (並べ替えのキー)
        EntityID child;                           // 子コライダー自身 (同上)
        float wpx = 0, wpy = 0, wpz = 0;          // 収集時のワールド位置 (→ 局所へ畳む)
        float wqx = 0, wqy = 0, wqz = 0, wqw = 1; // 同 ワールド回転
        float lpx = 0, lpy = 0, lpz = 0;          // 剛体ローカルでの位置
        float lqx = 0, lqy = 0, lqz = 0, lqw = 1; // 剛体ローカルでの回転
        float sx = 1, sy = 1, sz = 1;             // 形状に掛けるワールドスケール
        ShapePose pose;                   // サブステップごとに組み直す作業用
    };
    std::vector<CompoundShape> compoundShapes;

    // ---- 収集 (静的: Collider(isTrigger==0) + LocalTransform、Rigidbody 非所持) ----
    // 静的ボディの形状以外の欄 (材料 / レイヤー / oneWay)。Collider の通常経路と供給口が共有する
    const auto makeStaticBody = [&](EntityID e, const ColliderComponent* col) {
        Body b;
        b.entity = e;
        b.solid = true;
        b.ownShape = true; // M60e
        b.invMass = 0.0f;  // 静的 = 不動
        const PhysMat* mat = physmat::Resolve(col->physMaterial); // M59a2
        b.friction = SelectFriction(*col, mat);
        // M59a2: 材料付き静的コライダーは e を主張できる (従来は構造的に 0 = 新規能力。
        // 未割当は mat=nullptr → SelectRestitution が従来どおり 0 を返す)
        b.restitution = SelectRestitution(col, nullptr, mat);
        b.frictionS = SelectStaticFriction(*col, mat); // M59f2
        b.roll = SelectRollingResistance(*col, mat);   // M59f2
        b.adhesion = SelectAdhesion(mat);              // M60d
        b.layer = col->layer; // M36a
        b.mask = col->mask;
        if (col->oneWay) {
            b.oneWay = true; // M94a
            anyOneWay = true;
        }
        return b;
    };
    const ComponentTypeId colReq[] = { ColliderComponent::sTypeId, LocalTransform::sTypeId };
    world.ForEachArchetype(colReq, [&](Archetype& arch) {
        const int ci = arch.FindTypeIndex(ColliderComponent::sTypeId);
        const int li = arch.FindTypeIndex(LocalTransform::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const EntityID e = arch.EntityAt(row);
            if (!IsEntityActive(world, e)) {
                continue;
            }
            if (world.HasComponent(e, RigidbodyComponent::sTypeId)) {
                continue; // 動的側で収集済み
            }
            auto* col = static_cast<const ColliderComponent*>(arch.GetPtr(ci, row));
            if (col->isTrigger) {
                continue; // トリガーはソリッド衝突面でない (CollisionSystem がイベントを出す)
            }
            auto* lt = static_cast<const LocalTransform*>(arch.GetPtr(li, row));
            // ---- 複合コライダーへの吸収 (M60e) ----
            // ★ここで拾った子は静的ボディにしない (両方で収集すると自分自身と衝突する)。
            //   集約先は「最も近い Rigidbody 祖先」。それが compoundColliders を立てていなければ静的のまま
            if (anyCompound) {
                EntityID cowner = kNullEntity;
                for (EntityID cur = world.GetParent(e); !cur.IsNull(); cur = world.GetParent(cur)) {
                    const auto* prb = world.GetComponent<RigidbodyComponent>(cur);
                    if (prb) {
                        if (prb->compoundColliders) {
                            cowner = cur;
                        }
                        break; // 最初に見つけた剛体で打ち切り (入れ子の剛体は境界)
                    }
                }
                if (!cowner.IsNull()) {
                    const WorldFrame cf = ComposeParentFrame(world, e);
                    XMFLOAT3 cwpos;
                    XMFLOAT4 cwrot;
                    XMFLOAT3 cwscale;
                    ApplyFrame(cf, *lt, cwpos, cwrot, cwscale);
                    CompoundShape cs;
                    cs.col = col;
                    cs.owner = cowner;
                    cs.child = e;
                    cs.wpx = cwpos.x;
                    cs.wpy = cwpos.y;
                    cs.wpz = cwpos.z;
                    cs.wqx = cwrot.x;
                    cs.wqy = cwrot.y;
                    cs.wqz = cwrot.z;
                    cs.wqw = cwrot.w;
                    cs.sx = cwscale.x;
                    cs.sy = cwscale.y;
                    cs.sz = cwscale.z;
                    compoundShapes.push_back(cs); // 剛体ローカルへ畳むのは並べ替えのあと
                    continue;
                }
            }
            Body b = makeStaticBody(e, col);
            // M28d: 親付き静的コライダーもワールド姿勢で判定 (lt 直読みでは親の姿勢が抜ける)
            const WorldFrame f = ComposeParentFrame(world, e);
            XMFLOAT3 wpos;
            XMFLOAT4 wrot;
            XMFLOAT3 wscale;
            ApplyFrame(f, *lt, wpos, wrot, wscale);
            if (col->shape == collidershape::kEdge2D) {
                // M94h: 線分ごとの薄い箱へ展開する。同じ持ち主の箱は線分の並びで隣り合う
                SetBodyShape(b, *col, wpos, wrot, wscale);
                std::vector<ShapePose> boxes;
                shapes::ExpandEdge2D(*col, b.pose, boxes);
                for (const ShapePose& box : boxes) {
                    Body eb = b;
                    eb.pose = box;
                    bodies.push_back(eb);
                }
                continue;
            }
            SetBodyShape(b, *col, wpos, wrot, wscale);
            bodies.push_back(b);
        }
    });
    // M94h: 呼び出し側が持つ静的形状の供給口 (タイルの箱など)。登録順に呼ぶ
    if (!staticSources_.empty()) {
        // この tick に動かす物体が届く範囲。供給元が形状を絞りたいときだけ、最初の Get() で組む
        MotionRegions regions([&](std::vector<StaticRegion>& out) {
            const auto addRegion = [&](float minX, float minY, float minZ, float maxX, float maxY, float maxZ,
                                       float speedL1) {
                const float pad = speedL1 * dt * 2.0f + kStaticRegionMargin;
                StaticRegion r{ minX - pad, minY - pad, minZ - pad, maxX + pad, maxY + pad, maxZ + pad };
                if (!std::isfinite(r.minX + r.minY + r.minZ + r.maxX + r.maxY + r.maxZ)) {
                    r = { -kStaticRegionHuge, -kStaticRegionHuge, -kStaticRegionHuge, kStaticRegionHuge, kStaticRegionHuge, kStaticRegionHuge };
                }
                out.push_back(r);
            };
            const auto addPose = [&](const ShapePose& p, float speedL1) {
                float minX, minY, minZ, maxX, maxY, maxZ;
                shapes::ComputeAabb(p, minX, minY, minZ, maxX, maxY, maxZ);
                addRegion(minX, minY, minZ, maxX, maxY, maxZ, speedL1);
            };
            // 眠っている剛体も入れる (接触で起きた次の瞬間に、足場が無いことにならないように)。kinematic は静的と当たらない
            for (const Body& b : bodies) {
                if (b.rb == nullptr || b.kinematic || b.col == nullptr) {
                    continue;
                }
                const ShapePose p = shapes::MakePose(*b.col, { b.pose.px, b.pose.py, b.pose.pz },
                                                     { b.qx, b.qy, b.qz, b.qw }, b.scale);
                addPose(p, std::fabs(b.vx) + std::fabs(b.vy) + std::fabs(b.vz));
            }
            for (const CompoundShape& cs : compoundShapes) {
                const ShapePose p = shapes::MakePose(*cs.col, { cs.wpx, cs.wpy, cs.wpz }, { cs.wqx, cs.wqy, cs.wqz, cs.wqw },
                                                     { cs.sx, cs.sy, cs.sz });
                const auto* ownerRb = world.GetComponent<RigidbodyComponent>(cs.owner);
                const float speed = (ownerRb != nullptr)
                    ? std::fabs(ownerRb->velocity.x) + std::fabs(ownerRb->velocity.y) + std::fabs(ownerRb->velocity.z)
                    : 0.0f;
                addPose(p, speed);
            }
            if (xpbd != nullptr) {
                for (const XpbdBackend::Pool& pool : xpbd->Pools()) {
                    if (pool.px.empty()) {
                        continue;
                    }
                    float minX = pool.px[0], maxX = pool.px[0], minY = pool.py[0], maxY = pool.py[0];
                    float minZ = pool.pz[0], maxZ = pool.pz[0], speed = 0.0f;
                    for (size_t i = 0; i < pool.px.size(); ++i) {
                        minX = std::min(minX, pool.px[i]);
                        maxX = std::max(maxX, pool.px[i]);
                        minY = std::min(minY, pool.py[i]);
                        maxY = std::max(maxY, pool.py[i]);
                        minZ = std::min(minZ, pool.pz[i]);
                        maxZ = std::max(maxZ, pool.pz[i]);
                        speed = std::max(speed, std::fabs(pool.vx[i]) + std::fabs(pool.vy[i]) + std::fabs(pool.vz[i]));
                    }
                    addRegion(minX, minY, minZ, maxX, maxY, maxZ, speed);
                }
            }
            // キャラクター (Rigidbody 非所持): カプセルの外接箱 + 段差 + 今 tick の移動
            const ComponentTypeId ccRegionReq[] = { CharacterControllerComponent::sTypeId, LocalTransform::sTypeId };
            world.ForEachArchetype(ccRegionReq, [&](Archetype& arch) {
                const int ci = arch.FindTypeIndex(CharacterControllerComponent::sTypeId);
                const int li = arch.FindTypeIndex(LocalTransform::sTypeId);
                for (uint32_t row = 0; row < arch.Count(); ++row) {
                    const EntityID e = arch.EntityAt(row);
                    if (!IsEntityActive(world, e) || world.HasComponent(e, RigidbodyComponent::sTypeId)) {
                        continue;
                    }
                    const auto* cc = static_cast<const CharacterControllerComponent*>(arch.GetPtr(ci, row));
                    const auto* lt = static_cast<const LocalTransform*>(arch.GetPtr(li, row));
                    XMFLOAT3 wpos;
                    XMFLOAT4 wrot;
                    XMFLOAT3 wscale;
                    ApplyFrame(ComposeParentFrame(world, e), *lt, wpos, wrot, wscale);
                    const float reach = std::max(cc->radius * std::max(std::fabs(wscale.x), std::fabs(wscale.z)),
                                                 cc->height * 0.5f * std::fabs(wscale.y))
                                        + std::max(cc->stepOffset, 0.0f) * std::fabs(wscale.y);
                    const float speed = std::fabs(cc->moveInput.x) + std::fabs(cc->moveInput.y) + std::fabs(cc->moveInput.z)
                                        + std::fabs(cc->velocity.x) + std::fabs(cc->velocity.y) + std::fabs(cc->velocity.z)
                                        + std::fabs(cc->jumpSpeed);
                    addRegion(wpos.x - reach, wpos.y - reach, wpos.z - reach, wpos.x + reach, wpos.y + reach, wpos.z + reach, speed);
                }
            });
        });
        std::vector<StaticShape> supplied;
        for (StaticShapeSource* source : staticSources_) {
            source->CollectWithin(world, regions, supplied);
        }
        for (const StaticShape& s : supplied) {
            if (s.col == nullptr || s.col->isTrigger) {
                continue;
            }
            Body b = makeStaticBody(s.owner, s.col);
            b.pose = s.pose;
            bodies.push_back(b);
        }
    }

    // ---- 収集 (キャラクターコントローラ: CC + LocalTransform、Rigidbody 非所持) (M29b) ----
    std::vector<CharBody> chars;
    const ComponentTypeId ccReq[] = { CharacterControllerComponent::sTypeId,
                                      LocalTransform::sTypeId };
    world.ForEachArchetype(ccReq, [&](Archetype& arch) {
        const int ci = arch.FindTypeIndex(CharacterControllerComponent::sTypeId);
        const int li = arch.FindTypeIndex(LocalTransform::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const EntityID e = arch.EntityAt(row);
            if (!IsEntityActive(world, e)) {
                continue;
            }
            if (world.HasComponent(e, RigidbodyComponent::sTypeId)) {
                continue; // Rigidbody が優先 (CC は無効)
            }
            CharBody c;
            c.entity = e;
            c.cc = static_cast<CharacterControllerComponent*>(arch.GetPtr(ci, row));
            c.lt = static_cast<LocalTransform*>(arch.GetPtr(li, row));
            c.frame = ComposeParentFrame(world, e);
            XMFLOAT3 wpos;
            XMFLOAT4 wrot;
            XMFLOAT3 wscale;
            ApplyFrame(c.frame, *c.lt, wpos, wrot, wscale);
            c.px = wpos.x;
            c.py = wpos.y;
            c.pz = wpos.z;
            c.startVelY = c.cc->velocity.y;
            // カプセル寸法は MakePose の capsule 規約をミラー (回転は形状に影響しない)
            const float asx = std::fabs(wscale.x);
            const float asy = std::fabs(wscale.y);
            const float asz = std::fabs(wscale.z);
            const float wr = c.cc->radius * std::max(asx, asz);
            const float wh = c.cc->height * 0.5f * asy;
            c.radius = wr;
            c.halfSeg = (wh > wr) ? (wh - wr) : 0.0f;
            // 段差は height と同じ Y スケール (親を含むワールド) を掛ける。縦の長さなので radius の水平 max 規則は使わない。
            // 全高を上限にし、負・NaN は 0 = 登らない
            c.stepHeight = (c.cc->stepOffset > 0.0f)
                ? std::min(c.cc->stepOffset * asy, 2.0f * (c.halfSeg + c.radius))
                : 0.0f;
            // M36a: 併用 Collider があればそのレイヤー/マスクを CC の判定にも使う
            if (const auto* ccol = world.GetComponent<ColliderComponent>(e)) {
                c.layer = ccol->layer;
                c.mask = ccol->mask;
            }
            chars.push_back(c);
        }
    });

    // M60'c: 変形体の池が生きていれば剛体ゼロでも substep を回す (ロープだけのシーン)
    if (bodies.empty() && chars.empty() && (xpbd == nullptr || xpbd->Pools().empty())) {
        return;
    }
    // M94h: 同じ持ち主の静的形状 (辺の箱 / 供給口の形状) が複数並ぶので安定ソートにする。
    // 持ち主が一意の既存シーンでは std::sort と同じ並びになる
    std::stable_sort(bodies.begin(), bodies.end(),
                     [](const Body& a, const Body& b) { return a.entity.index < b.entity.index; });

    // ---- Effector2D (M94t) の収集 ----
    // ★**存在ゲート**: plane2D の動的剛体が居ない / Effector2D が 1 つも無いシーンは効く相手も領域も無いので、
    //   以降のサブステップの帯と接触生成の分岐ごと通らない (fp 演算ゼロ = 既存シーンとビット同一)。
    // 領域の姿勢は tick 開始時のもの (サブステップの途中で動く kinematic の領域には追従しない)。
    // Surface は外力でなく接触の目標速度なので、領域の一覧ではなく持ち主の Body に印を付ける
    struct EffectorRegion {
        const Effector2DComponent* eff = nullptr;
        ShapePose pose;
        float minX = 0, minY = 0, minZ = 0, maxX = 0, maxY = 0, maxZ = 0; // pose のワールド AABB
        EntityID entity;
    };
    std::vector<EffectorRegion> effectorRegions;
    bool anySurface = false;
    if (anyPlane2D) {
        const ComponentTypeId effReq[] = { Effector2DComponent::sTypeId, ColliderComponent::sTypeId,
                                           LocalTransform::sTypeId };
        world.ForEachArchetype(effReq, [&](Archetype& arch) {
            const int ei = arch.FindTypeIndex(Effector2DComponent::sTypeId);
            const int ci = arch.FindTypeIndex(ColliderComponent::sTypeId);
            for (uint32_t row = 0; row < arch.Count(); ++row) {
                const EntityID e = arch.EntityAt(row);
                if (!IsEntityActive(world, e)) {
                    continue;
                }
                const auto* eff = static_cast<const Effector2DComponent*>(arch.GetPtr(ei, row));
                const auto* ecol = static_cast<const ColliderComponent*>(arch.GetPtr(ci, row));
                // 領域にできない形状 (三角形メッシュ / 地形 / 辺の列) は無視する
                if (ecol->shape == collidershape::kMesh || ecol->shape == collidershape::kTerrain
                    || ecol->shape == collidershape::kEdge2D) {
                    continue;
                }
                float px, py, pz, qx, qy, qz, qw, sx, sy, sz;
                ComposeEntityWorldPose(world, e, px, py, pz, qx, qy, qz, qw);
                ComposeEntityWorldScale(world, e, sx, sy, sz);
                if (eff->type == effector2dtype::kSurface) {
                    // 面になれるのは solid な静的 / kinematic の形状だけ (トリガーは接触を作らない)
                    const int32_t bi = FindBodyIndex(bodies, e);
                    if (bi < 0 || !bodies[static_cast<size_t>(bi)].solid) {
                        continue;
                    }
                    Body& belt = bodies[static_cast<size_t>(bi)];
                    if (belt.rb != nullptr && !belt.kinematic) {
                        continue;
                    }
                    float dx, dy, dz;
                    QuatRotate(qx, qy, qz, qw, 1.0f, 0.0f, 0.0f, dx, dy, dz);
                    belt.surface = true;
                    belt.surfaceVel[0] = dx * eff->surfaceSpeed;
                    belt.surfaceVel[1] = dy * eff->surfaceSpeed;
                    belt.surfaceVel[2] = dz * eff->surfaceSpeed;
                    anySurface = true; // 領域の一覧にも入れる (起床判定が面の範囲を見る)
                }
                EffectorRegion r;
                r.eff = eff;
                r.entity = e;
                r.pose = shapes::MakePose(*ecol, { px, py, pz }, { qx, qy, qz, qw }, { sx, sy, sz });
                shapes::ComputeAabb(r.pose, r.minX, r.minY, r.minZ, r.maxX, r.maxY, r.maxZ);
                effectorRegions.push_back(r);
            }
        });
        // 足す順序をアーキタイプの走査順に任せない (速度への加算は fp なので順序が結果のビットを決める)
        std::sort(effectorRegions.begin(), effectorRegions.end(),
                  [](const EffectorRegion& a, const EffectorRegion& b) { return a.entity.index < b.entity.index; });
        // 起床: 有効な領域に重なる plane2D の剛体は眠らせない。眠っていれば収集時の「不動」を戻して起こす
        // (慣性は後の pose 確定で組み直される)。判定は tick 開始時の sim 状態だけで行う = 決定的。
        // 有効 = Area は force != 0、Point は magnitude != 0、Buoyancy は没水割合 > 0、
        // Surface は surfaceSpeed != 0 で面の AABB を kEffectorWakeMargin 広げた範囲に入る
        for (Body& b : bodies) {
            if (!b.plane2D || !b.rb) {
                continue;
            }
            const ShapePose bp = EffectorBodyPose(b);
            float bMinX, bMinY, bMinZ, bMaxX, bMaxY, bMaxZ;
            shapes::ComputeAabb(bp, bMinX, bMinY, bMinZ, bMaxX, bMaxY, bMaxZ);
            bool hold = false;
            for (const EffectorRegion& r : effectorRegions) {
                const Effector2DComponent& eff = *r.eff;
                if (eff.useMask && (b.layer < 0 || b.layer > 31 || ((eff.mask >> b.layer) & 1u) == 0u)) {
                    continue;
                }
                if (eff.type == effector2dtype::kSurface) {
                    hold = eff.surfaceSpeed != 0.0f && bMaxX >= r.minX - kEffectorWakeMargin
                        && bMinX <= r.maxX + kEffectorWakeMargin && bMaxY >= r.minY - kEffectorWakeMargin
                        && bMinY <= r.maxY + kEffectorWakeMargin && bMaxZ >= r.minZ - kEffectorWakeMargin
                        && bMinZ <= r.maxZ + kEffectorWakeMargin;
                } else {
                    if (bMaxX < r.minX || bMinX > r.maxX || bMaxY < r.minY || bMinY > r.maxY || bMaxZ < r.minZ
                        || bMinZ > r.maxZ || !shapes::Overlap(r.pose, bp)) {
                        continue;
                    }
                    if (eff.type == effector2dtype::kArea) {
                        hold = eff.force.x != 0.0f || eff.force.y != 0.0f;
                    } else if (eff.type == effector2dtype::kPoint) {
                        hold = eff.magnitude != 0.0f;
                    } else if (eff.type == effector2dtype::kBuoyancy && eff.density > 0.0f) {
                        float centroidY = bp.py;
                        hold = SubmergedFractionWorld(bp, r.maxY, centroidY) > 0.0f;
                    }
                }
                if (hold) {
                    break;
                }
            }
            if (!hold) {
                continue;
            }
            b.effectorHold = true;
            if (b.sleeping) {
                b.sleeping = false;
                b.rb->isSleeping = false;
                b.invMass = b.awakeInvMass;
                b.freezeRot = b.awakeFreezeRot;
            }
            b.rb->sleepTicks = 0;
        }
    }

    // ---- 複合コライダーの合成 (M60e) ----
    // ★bodies の並べ替えのあとにやる (subFirst/subCount は並べ替え後の添字)。
    // ★子形状の順序は (親 index, 子 index) 昇順で固定する。慣性の足し算は fp なので順序が
    //   結果のビットを決める (アーキタイプの走査順に依存させない)
    if (!compoundShapes.empty()) {
        std::sort(compoundShapes.begin(), compoundShapes.end(),
                  [](const CompoundShape& a, const CompoundShape& b) {
                      if (a.owner.index != b.owner.index) {
                          return a.owner.index < b.owner.index;
                      }
                      return a.child.index < b.child.index;
                  });
        size_t ci0 = 0;
        // 質量入力の作業バッファ (sub-05)。body ごとに clear して詰め直す — while の外に
        // 置いて確保を使い回す (固定長配列を廃止したぶんの tick ごとの確保増を避ける)
        std::vector<ShapeMassEntry> shapeMassBuf;
        while (ci0 < compoundShapes.size()) {
            const EntityID owner = compoundShapes[ci0].owner;
            size_t ci1 = ci0;
            while (ci1 < compoundShapes.size() && compoundShapes[ci1].owner.index == owner.index
                   && compoundShapes[ci1].owner.generation == owner.generation) {
                ++ci1;
            }
            Body* body = FindBody(bodies, owner);
            if (!body) {
                ci0 = ci1;
                continue; // 親が非アクティブ等で収集されていない = 子形状ごと捨てる
            }
            body->subFirst = static_cast<int32_t>(ci0);
            body->subCount = static_cast<int32_t>(ci1 - ci0);
            body->solid = true; // 自分にコライダーが無くても複合は衝突面を持つ (ownShape は別)
            // 子の配置を剛体ローカルへ畳む。以降はサブステップごとにここから組み直す
            const float iqx = -body->qx, iqy = -body->qy, iqz = -body->qz, iqw = body->qw;
            for (size_t k = ci0; k < ci1; ++k) {
                CompoundShape& cs = compoundShapes[k];
                const float dx = cs.wpx - body->pose.px;
                const float dy = cs.wpy - body->pose.py;
                const float dz = cs.wpz - body->pose.pz;
                QuatRotate(iqx, iqy, iqz, iqw, dx, dy, dz, cs.lpx, cs.lpy, cs.lpz);
                QuatMul(iqx, iqy, iqz, iqw, cs.wqx, cs.wqy, cs.wqz, cs.wqw, cs.lqx, cs.lqy, cs.lqz,
                        cs.lqw);
            }
            // 材料 / レイヤーは body 単位のまま (v1)。親にコライダーが無ければ最初の子から採る
            if (!body->ownShape) {
                const ColliderComponent* fc = compoundShapes[ci0].col;
                const PhysMat* fmat = physmat::Resolve(fc->physMaterial);
                body->friction = SelectFriction(*fc, fmat);
                body->frictionS = SelectStaticFriction(*fc, fmat);
                body->roll = SelectRollingResistance(*fc, fmat);
                body->adhesion = SelectAdhesion(fmat);
                body->restitution = SelectRestitution(fc, body->rb, fmat);
                body->layer = fc->layer;
                body->mask = fc->mask;
            }
            // ---- 質量中心と慣性 ----
            // 複合は質量分布が分かっているので平行軸で移し替える (単一形状の M59f1 とは意図的に非対称)。
            // 合成すると非対角が出るので 3x3 フルテンソルを局所で持ち、毎サブステップ B·I⁻¹·Bᵀ で
            // ワールドへ回す。形状の中心は pose の原点 (box / 球 / カプセルは原点対称)。
            // ★凸包 (shape=5) だけは原点非対称: FillConvexShapeMass が実体積・実重心・フルテンソルに
            //   差し替える (単体ボディ経路と同じ ConvexMassProperties)。子形状の数に上限は無い
            shapeMassBuf.clear();
            if (body->ownShape) {
                ShapeMassEntry e;
                e.pose = shapes::MakePose(*body->col, { 0.0f, 0.0f, 0.0f },
                                          { 0.0f, 0.0f, 0.0f, 1.0f }, body->scale);
                e.col = body->col;
                e.vol = ShapeVolumeWorld(*body->col, body->scale.x, body->scale.y, body->scale.z);
                e.cx = e.pose.px; e.cy = e.pose.py; e.cz = e.pose.pz;
                FillConvexShapeMass(e, body->scale.x, body->scale.y, body->scale.z);
                shapeMassBuf.push_back(e);
            }
            for (size_t k = ci0; k < ci1; ++k) {
                const CompoundShape& cs = compoundShapes[k];
                ShapeMassEntry e;
                e.pose = shapes::MakePose(*cs.col, { cs.lpx, cs.lpy, cs.lpz },
                                          { cs.lqx, cs.lqy, cs.lqz, cs.lqw },
                                          { cs.sx, cs.sy, cs.sz });
                e.col = cs.col;
                e.vol = ShapeVolumeWorld(*cs.col, cs.sx, cs.sy, cs.sz);
                e.cx = e.pose.px;
                e.cy = e.pose.py;
                e.cz = e.pose.pz;
                FillConvexShapeMass(e, cs.sx, cs.sy, cs.sz);
                shapeMassBuf.push_back(e);
            }
            const int nshape = static_cast<int>(shapeMassBuf.size());
            float vtot = 0.0f;
            for (int k = 0; k < nshape; ++k) {
                vtot += shapeMassBuf[k].vol;
            }
            if (vtot > 1e-12f && body->invMass > 0.0f && !body->freezeRot) {
                // 体積加重の重心。明示指定の centerOfMass があればそちらが勝つ
                if (!body->hasCom) {
                    float mx = 0.0f, my = 0.0f, mz = 0.0f;
                    for (int k = 0; k < nshape; ++k) {
                        const float w = shapeMassBuf[k].vol / vtot;
                        mx += shapeMassBuf[k].cx * w;
                        my += shapeMassBuf[k].cy * w;
                        mz += shapeMassBuf[k].cz * w;
                    }
                    if (mx != 0.0f || my != 0.0f || mz != 0.0f) {
                        body->comLx = mx;
                        body->comLy = my;
                        body->comLz = mz;
                        body->hasCom = true;
                    }
                }
                const float mass = 1.0f / body->invMass;
                float Isum[3][3] = {};
                for (int k = 0; k < nshape; ++k) {
                    const ShapeMassEntry& s = shapeMassBuf[k];
                    const float mk = mass * (s.vol / vtot);
                    float Ik[3][3];
                    if (s.hullValid) {
                        // 凸包: 子ローカル軸のフルテンソル (密度 1) を子の姿勢で回してから
                        // 実質量へスケール (単体ボディの ConvexMassProperties 経路と同じ式)
                        float Irot[3][3];
                        RotateTensor(s.pose.bx, s.pose.by, s.pose.bz, s.hullI, Irot);
                        const float sc = mk / s.vol;
                        for (int r = 0; r < 3; ++r) {
                            for (int c = 0; c < 3; ++c) {
                                Ik[r][c] = Irot[r][c] * sc;
                            }
                        }
                    } else {
                        float ix, iy, iz;
                        LocalInertiaDiag(s.col, s.pose, mk, ix, iy, iz);
                        TensorFromDiag(s.pose.bx, s.pose.by, s.pose.bz, ix, iy, iz, Ik);
                    }
                    // 平行軸の定理: I += m (|d|² δ − d dᵀ)
                    const float dv[3] = { s.cx - body->comLx, s.cy - body->comLy,
                                          s.cz - body->comLz };
                    const float d2 = dv[0] * dv[0] + dv[1] * dv[1] + dv[2] * dv[2];
                    for (int r = 0; r < 3; ++r) {
                        for (int c = 0; c < 3; ++c) {
                            const float delta = (r == c) ? 1.0f : 0.0f;
                            Isum[r][c] += Ik[r][c] + mk * (d2 * delta - dv[r] * dv[c]);
                        }
                    }
                }
                body->fullInertia = true;
                if (!Invert3x3(Isum, body->invILocal)) {
                    // 退化 (体積 0 の形状しかない等) は角応答なしで通す
                    for (int r = 0; r < 3; ++r) {
                        for (int c = 0; c < 3; ++c) {
                            body->invILocal[r][c] = 0.0f;
                        }
                    }
                }
            }
            ci0 = ci1;
        }
    }

    // ---- 凸包 (M60f) の質量中心と慣性 ----
    // 単一形状だが慣性は一般に非対角なので、複合 (M60e) と同じフル 3x3 経路へ載せる。
    // ★複合の子として集約された凸包はここへ来ない (subCount > 0)。二重に組むと後勝ちで静かに壊れる
    for (Body& b : bodies) {
        if (!b.rb || b.subCount > 0 || !b.ownShape || !b.col
            || (b.col->shape != collidershape::kConvex && b.col->shape != collidershape::kPolygon2D)) {
            continue;
        }
        if (b.invMass <= 0.0f || b.freezeRot) {
            continue; // kinematic / 回転凍結は角応答なし = 慣性を組む意味がない
        }
        const ConvexHullData* h = static_cast<const ConvexHullData*>(b.pose.meshData);
        if (!h || !h->Valid()) {
            continue; // 凸包が未生成 = LocalInertiaDiag の対角近似へ落ちる
        }
        float vol = 0.0f;
        XMFLOAT3 com{};
        float I[3][3];
        ConvexMassProperties(*h, b.scale.x, b.scale.y, b.scale.z, vol, com, I);
        if (!(vol > 1e-12f)) {
            continue;
        }
        // 重心は凸包の実体積重心 (明示指定の centerOfMass が勝つ)。★0 の判定は分岐ゲートで書く
        if (!b.hasCom && (com.x != 0.0f || com.y != 0.0f || com.z != 0.0f)) {
            b.comLx = com.x;
            b.comLy = com.y;
            b.comLz = com.z;
            b.hasCom = true;
        }
        const float mass = 1.0f / b.invMass;
        const float s = mass / vol; // 密度 1 の積分値を実質量へ
        // ConvexMassProperties が返すのは凸包重心まわり。明示指定でずれている場合だけ平行軸で移す
        const float dv[3] = { com.x - b.comLx, com.y - b.comLy, com.z - b.comLz };
        const float d2 = dv[0] * dv[0] + dv[1] * dv[1] + dv[2] * dv[2];
        float Isum[3][3];
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                const float delta = (r == c) ? 1.0f : 0.0f;
                Isum[r][c] = I[r][c] * s + mass * (d2 * delta - dv[r] * dv[c]);
            }
        }
        b.fullInertia = true;
        if (!Invert3x3(Isum, b.invILocal)) {
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                    b.invILocal[r][c] = 0.0f;
                }
            }
        }
    }

    // ---- 物理環境の解決 (M59b)。不在 (= 既存シーンの全部) なら以降は全て従来経路 ----
    const PhysicsEnvironmentComponent* env = ResolvePhysicsEnvironment(world);
    // M93e (dogfooding #19): 車輪のばねは substeps 1 では硬すぎるのに、PhysicsEnvironment が無いと
    // 黙って従来経路 (substeps 1 相当) を通って柔らかい車になる。原因に辿り着けるよう 1 回だけ WARN する。
    // 走査はアーキタイプの件数を見るだけ (エンティティは触らない)。ログだけで sim は変えない
    if (env == nullptr && !warnedVehicleWithoutEnvironment_) {
        bool anyVehicle = false;
        const ComponentTypeId vehicleReq[] = { VehicleComponent::sTypeId };
        world.ForEachArchetype(vehicleReq, [&](Archetype& arch) {
            if (arch.Count() > 0) {
                anyVehicle = true;
            }
        });
        if (anyVehicle) {
            warnedVehicleWithoutEnvironment_ = true;
            MYE_LOG_WARN("[phys] a Vehicle exists but the scene has no PhysicsEnvironment - wheel springs run with "
                         "substeps 1 and the car feels soft. Add a PhysicsEnvironment (substeps 8-16) to the scene");
        }
    }

    // ---- CCD の有無 (M59j) ----
    // 1 個も居なければ掃引パスごと通らない (存在ゲート)。tick 中に変わらないので 1 回だけ見る
    bool anyCcd = false;
    for (const Body& b : bodies) {
        if (b.rb && b.rb->ccd && b.solid) {
            anyCcd = true;
            break;
        }
    }

    // ---- 関節の収集 (M60a) ----
    // 1 tick に 1 回だけ (島と起床の配線にも同じ表を使う)。行そのものは姿勢が動くので
    // サブステップごとに作り直す。1 個も無ければ以降の関節帯は全て空ループ
    std::vector<JointLink> jointLinks;
    // M60j: 接触を作らないボディ対の表 ((小 index << 32) | 大 index、昇順・重複なし)。
    // ブロードフェーズの候補キーと同じ組み方なので二分探索で引ける
    std::vector<uint64_t> jointNoCollide;
    // 不動アンカー用の番人ボディ (invMass 0 / invI 零行列 = 行の適用が「何も起きない」へ落ちる)
    Body worldAnchorBody;
    {
        const ComponentTypeId jReq[] = { JointComponent::sTypeId, LocalTransform::sTypeId };
        world.ForEachArchetype(jReq, [&](Archetype& arch) {
            const int ji = arch.FindTypeIndex(JointComponent::sTypeId);
            for (uint32_t row = 0; row < arch.Count(); ++row) {
                const EntityID e = arch.EntityAt(row);
                if (!IsEntityActive(world, e)) {
                    continue;
                }
                auto* jc = static_cast<JointComponent*>(arch.GetPtr(ji, row));
                if (jc->broken) {
                    continue; // 折れた関節は行を立てない (M60d が立てるフラグ、読みは a から)
                }
                JointLink l;
                l.owner = e;
                l.jc = jc;
                jointLinks.push_back(l);
            }
        });
    }
    if (!jointLinks.empty()) {
        // 決定論の順序: owner の entity.index 昇順 (SpringJoint と同じ流儀)
        std::sort(jointLinks.begin(), jointLinks.end(),
                  [](const JointLink& a, const JointLink& b) { return a.owner.index < b.owner.index; });
        // bodies に居ないエンティティ (剛体もコライダーも無い) は変換から不動アンカーを作る。
        // 動かないので tick 頭に 1 回計算すれば足りる
        auto fixedAnchor = [&world](EntityID e, const XMFLOAT3& local, float& ox, float& oy,
                                    float& oz, float q[4]) -> bool {
            const auto* alt = world.GetComponent<LocalTransform>(e);
            if (!alt) {
                return false;
            }
            const WorldFrame f = ComposeParentFrame(world, e);
            XMFLOAT3 wpos;
            XMFLOAT4 wrot;
            XMFLOAT3 wscale;
            ApplyFrame(f, *alt, wpos, wrot, wscale);
            float rx, ry, rz;
            QuatRotate(wrot.x, wrot.y, wrot.z, wrot.w, local.x * wscale.x, local.y * wscale.y,
                       local.z * wscale.z, rx, ry, rz);
            ox = wpos.x + rx;
            oy = wpos.y + ry;
            oz = wpos.z + rz;
            q[0] = wrot.x;
            q[1] = wrot.y;
            q[2] = wrot.z;
            q[3] = wrot.w;
            return true;
        };
        size_t w = 0;
        for (JointLink& l : jointLinks) {
            l.ai = FindBodyIndex(bodies, l.owner);
            if (l.ai < 0 && !fixedAnchor(l.owner, l.jc->anchor, l.wax, l.way, l.waz, l.waq)) {
                continue; // owner の位置すら決まらない = 何もできない
            }
            const EntityID other = l.jc->connectedEntity;
            if (other.IsNull()) {
                // ★相手が null のときだけ connectedAnchor はワールド座標
                l.wbx = l.jc->connectedAnchor.x;
                l.wby = l.jc->connectedAnchor.y;
                l.wbz = l.jc->connectedAnchor.z;
            } else if (other.index == l.owner.index && other.generation == l.owner.generation) {
                continue; // 自分自身への関節は成立しない
            } else if (!world.IsAlive(other) || !IsEntityActive(world, other)) {
                continue;
            } else {
                l.bi = FindBodyIndex(bodies, other);
                if (l.bi < 0
                    && !fixedAnchor(other, l.jc->connectedAnchor, l.wbx, l.wby, l.wbz, l.wbq)) {
                    continue;
                }
            }
            if (l.ai < 0 && l.bi < 0) {
                continue; // 両側とも不動アンカー = 拘束する相手が居ない
            }
            // リミットのしきい値を先に落としておく (M60c。useLimit が false なら三角関数を通らない)
            if (l.jc->useLimit && l.jc->limitMin <= l.jc->limitMax) {
                l.limitOn = true;
                constexpr float kDeg2Rad = 3.14159265f / 180.0f;
                const int32_t ty = l.jc->type;
                if (ty == jointtype::kHinge || ty == jointtype::kCone) { // 角度リミット (度) → 半角の sin/cos
                    const float hlo = l.jc->limitMin * kDeg2Rad * 0.5f;
                    const float hhi = l.jc->limitMax * kDeg2Rad * 0.5f;
                    l.sinHalfLo = std::sin(hlo);
                    l.cosHalfLo = std::cos(hlo);
                    l.sinHalfHi = std::sin(hhi);
                    l.cosHalfHi = std::cos(hhi);
                }
                if (ty == jointtype::kCone) { // 円錐半頂角はそのまま cos/sin のしきい値で持つ
                    const float sw = l.jc->swingLimitDeg * kDeg2Rad;
                    l.sinSwing = std::sin(sw);
                    l.cosSwing = std::cos(sw);
                }
                // Slider (ty == 3) の limitMin/Max はメートルなので変換しない
            }
            jointLinks[w++] = l;
        }
        jointLinks.resize(w);
        // ---- 接触を外すペアの表を作る (M60j) ----
        // tick 頭に 1 回だけ作る (繋がりも body index も tick 中は変わらない)。
        // 不動アンカー側 (ai < 0 / bi < 0) は外せない。静的コライダーは bodies に居るので外れる
        for (const JointLink& l : jointLinks) {
            if (!l.jc->disableCollision || l.ai < 0 || l.bi < 0) {
                continue;
            }
            const uint64_t ja = static_cast<uint64_t>(l.ai);
            const uint64_t jb = static_cast<uint64_t>(l.bi);
            jointNoCollide.push_back((ja < jb) ? ((ja << 32) | jb) : ((jb << 32) | ja));
        }
        if (!jointNoCollide.empty()) {
            // 二分探索の前提を作る (同じ 2 体を複数の関節が繋ぎうるので unique も掛ける)
            std::sort(jointNoCollide.begin(), jointNoCollide.end());
            jointNoCollide.erase(std::unique(jointNoCollide.begin(), jointNoCollide.end()),
                                 jointNoCollide.end());
        }
    }
    // 関節のアンカー 2 点をワールドで取り直す (姿勢が動くので毎回計算する)
    auto jointAnchorsWorld = [&bodies](const JointLink& l, float& pax, float& pay, float& paz,
                                       float& pbx, float& pby, float& pbz) {
        if (l.ai >= 0) {
            const Body& A = bodies[static_cast<size_t>(l.ai)];
            float ox, oy, oz;
            QuatRotate(A.qx, A.qy, A.qz, A.qw, l.jc->anchor.x * A.scale.x,
                       l.jc->anchor.y * A.scale.y, l.jc->anchor.z * A.scale.z, ox, oy, oz);
            pax = A.pose.px + ox;
            pay = A.pose.py + oy;
            paz = A.pose.pz + oz;
        } else {
            pax = l.wax;
            pay = l.way;
            paz = l.waz;
        }
        if (l.bi >= 0) {
            const Body& B = bodies[static_cast<size_t>(l.bi)];
            float ox, oy, oz;
            QuatRotate(B.qx, B.qy, B.qz, B.qw, l.jc->connectedAnchor.x * B.scale.x,
                       l.jc->connectedAnchor.y * B.scale.y, l.jc->connectedAnchor.z * B.scale.z,
                       ox, oy, oz);
            pbx = B.pose.px + ox;
            pby = B.pose.py + oy;
            pbz = B.pose.pz + oz;
        } else {
            pbx = l.wbx;
            pby = l.wby;
            pbz = l.wbz;
        }
    };
    // 関節の両側のワールド姿勢 (M60b)。body なら作業用姿勢、そうでなければ収集時の固定値
    auto jointQuats = [&bodies](const JointLink& l, float qa[4], float qb[4]) {
        if (l.ai >= 0) {
            const Body& A = bodies[static_cast<size_t>(l.ai)];
            qa[0] = A.qx;
            qa[1] = A.qy;
            qa[2] = A.qz;
            qa[3] = A.qw;
        } else {
            qa[0] = l.waq[0];
            qa[1] = l.waq[1];
            qa[2] = l.waq[2];
            qa[3] = l.waq[3];
        }
        if (l.bi >= 0) {
            const Body& B = bodies[static_cast<size_t>(l.bi)];
            qb[0] = B.qx;
            qb[1] = B.qy;
            qb[2] = B.qz;
            qb[3] = B.qw;
        } else {
            qb[0] = l.wbq[0];
            qb[1] = l.wbq[1];
            qb[2] = l.wbq[2];
            qb[3] = l.wbq[3];
        }
    };
    // 位置補正パスで姿勢のずれを戻す (M60b。M60c のリミットも同じ口を使う)。
    // 引数 e は「B が e だけ余分に回っている」というワールドの回転ベクトルで、
    // A を +e 側 / B を -e 側へ寄せると 0 になる。分配の重みは n·I⁻¹·n (方向ごとの回しやすさ)
    auto applyJointAngular = [&bodies](const JointLink& l, float ex, float ey, float ez) {
        const float l2 = ex * ex + ey * ey + ez * ez;
        if (l2 <= 1e-14f) {
            return;
        }
        const float len = std::sqrt(l2);
        const float nx = ex / len, ny = ey / len, nz = ez / len;
        const float kA = (l.ai >= 0)
                             ? AngularCorrectionWeight(bodies[static_cast<size_t>(l.ai)], nx, ny, nz)
                             : 0.0f;
        const float kB = (l.bi >= 0)
                             ? AngularCorrectionWeight(bodies[static_cast<size_t>(l.bi)], nx, ny, nz)
                             : 0.0f;
        const float ksum = kA + kB;
        if (ksum <= 0.0f) {
            return;
        }
        if (kA > 0.0f) {
            const float s = kA / ksum;
            ApplyPoseRotation(bodies[static_cast<size_t>(l.ai)], ex * s, ey * s, ez * s);
        }
        if (kB > 0.0f) {
            const float s = kB / ksum;
            ApplyPoseRotation(bodies[static_cast<size_t>(l.bi)], -ex * s, -ey * s, -ez * s);
        }
    };
    // ---- ボディの形状を列挙する (M60e) ----
    // 非複合は「自分の pose 1 個」= 従来の経路そのまま (CollideManifold の呼び出し列は不変)。
    // ★自分の形状の有無は ownShape で判定する (pose.shape を見ると既定の球として当たってしまう)
    auto forEachShape = [&compoundShapes](const Body& b, auto&& fn) {
        if (b.ownShape) {
            fn(BodyCollisionPose(b));
        }
        for (int k = 0; k < b.subCount; ++k) {
            fn(compoundShapes[static_cast<size_t>(b.subFirst + k)].pose);
        }
    };
    // ボディを並進だけ動かす (位置補正用)。★複合の子形状の pose も同じだけ動かす
    // (子形状はサブステップ先頭で組んだあと固定。親だけ動かすと子形状が古い位置で同じ貫通を測り続け、
    // 接地した子形状の数 × 反復回数ぶん押し出して剛体が跳ねる)。並進は向き・寸法に触らないので原点を
    // ずらすだけで厳密。子形状を持たないボディは従来の 3 行と同じ演算
    auto translateBody = [&compoundShapes](Body& b, float dx, float dy, float dz) {
        b.pose.px += dx;
        b.pose.py += dy;
        b.pose.pz += dz;
        for (int k = 0; k < b.subCount; ++k) {
            ShapePose& sp = compoundShapes[static_cast<size_t>(b.subFirst + k)].pose;
            sp.px += dx;
            sp.py += dy;
            sp.pz += dz;
        }
    };
    // 形状ペアの総当たり。複合 × 複合でも「同じボディペア」として扱う
    auto forEachShapePair = [&forEachShape](const Body& A, const Body& B, auto&& fn) {
        forEachShape(A, [&](const ShapePose& pa) {
            forEachShape(B, [&](const ShapePose& pb) { fn(pa, pb); });
        });
    };
    // forEachShape/forEachShapePair の所有エンティティ付き版 (sub-05: 形状単位インパルス用)。
    // ★既存の forEachShape/forEachShapePair は 3 箇所の別用途でも使われているため、
    //   シグネチャを変えずに別関数として足す (反復順序と対象は完全に同じ)
    auto forEachShapeEntity = [&compoundShapes](const Body& b, auto&& fn) {
        if (b.ownShape) {
            fn(BodyCollisionPose(b), b.entity);
        }
        for (int k = 0; k < b.subCount; ++k) {
            const CompoundShape& cs = compoundShapes[static_cast<size_t>(b.subFirst + k)];
            fn(cs.pose, cs.child);
        }
    };
    auto forEachShapePairEntity = [&forEachShapeEntity](const Body& A, const Body& B, auto&& fn) {
        forEachShapeEntity(A, [&](const ShapePose& pa, EntityID ea) {
            forEachShapeEntity(B, [&](const ShapePose& pb, EntityID eb) { fn(pa, ea, pb, eb); });
        });
    };
    std::vector<ConstraintBlock> jointBlocks; // サブステップごとに作り直す (capacity は使い回す)
    // ---- 破断の集計 (M60d): 関節 1 個につき 線形 3 + 角 3 の力積ベクトル ----
    // ★tick 全体で溜める (力積 ÷ dt = 平均反力 = substeps を変えても閾値が動かない)。
    // ★ベクトルで足す (|λ| を足すと押しと引きが打ち消し合う場面で過大評価する)
    std::vector<float> breakImpulse;
    bool anyBreakable = false;
    for (const JointLink& l : jointLinks) {
        // 分岐ゲート: 破断を設定していない関節しか無いシーンでは集計を回さない
        if (l.jc->breakForce > 0.0f || l.jc->breakTorque > 0.0f) {
            anyBreakable = true;
            break;
        }
    }
    if (anyBreakable) {
        breakImpulse.assign(jointLinks.size() * 6, 0.0f);
    }

    // ---- 車輪の配線 (M60h1): レイキャストサスペンション ----
    // 1 tick に 1 回。取り付け点とサスの向きを剛体ローカルへ畳んでおき、サブステップごとに
    // 今の姿勢から組み直す (M60e の複合子形状と同じ流儀)。
    // ★畳む材料に LocalTransform を使えるのはこの位置だけ (サブステップが回ると pose と食い違う)。
    // ★力の入れ先 = 最も近い Rigidbody 祖先。rb の有無だけで決める (invMass > 0 を条件に入れると
    //   車体が眠っているあいだだけ祖父の剛体へ力が飛ぶ)
    struct WheelLink {
        EntityID owner;
        WheelComponent* wc = nullptr;
        int32_t bi = -1;                  // 力の入れ先 = bodies の添字
        float lpx = 0, lpy = 0, lpz = 0;  // 取り付け点 (剛体ローカル、pose 原点から)
        float ldx = 0, ldy = -1, ldz = 0; // サスの向き (剛体ローカル、単位)
        bool grounded = false;            // 出力 (最後のサブステップの値を tick 末に書く)
        float compression = 0.0f;
        // サブステップ内のスクラッチ: 1 パス目で測った力積と、その作用点 / 向き
        float impulse = 0.0f;
        float rx = 0, ry = 0, rz = 0;
        float ux = 0, uy = 0, uz = 0;
        // ---- タイヤ (M60h2)。veh == nullptr なら以下は 1 つも触らない ----
        VehicleComponent* veh = nullptr;   // 車体に付いた運転入力 (無ければタイヤ力なし)
        float lfx = 0, lfy = 0, lfz = 1;   // 車輪の前方向 (剛体ローカル、単位)
        float steerAngle = 0.0f;           // 今 tick の切れ角 [rad] (tick 中は不変)
        float steerSin = 0.0f, steerCos = 1.0f; // その sin/cos (サブステップで三角関数を呼ばない)
        bool hasTangent = false;           // 接線方向の力積を出したか (分岐ゲート)
        float tjx = 0, tjy = 0, tjz = 0;   // 接線方向の力積 (駆動 / 制動 / 横力の合成)
        float spin = 0.0f;                 // この tick に転がった角度 [rad] (サブステップで累積)
    };
    std::vector<WheelLink> wheelLinks;
    {
        const ComponentTypeId wReq[] = { WheelComponent::sTypeId, LocalTransform::sTypeId };
        world.ForEachArchetype(wReq, [&](Archetype& arch) {
            const int wi = arch.FindTypeIndex(WheelComponent::sTypeId);
            for (uint32_t row = 0; row < arch.Count(); ++row) {
                const EntityID e = arch.EntityAt(row);
                if (!IsEntityActive(world, e)) {
                    continue;
                }
                WheelLink l;
                l.owner = e;
                l.wc = static_cast<WheelComponent*>(arch.GetPtr(wi, row));
                wheelLinks.push_back(l);
            }
        });
    }
    if (!wheelLinks.empty()) {
        // 決定論の順序: owner の entity.index 昇順 (SpringJoint / Joint と同じ流儀)
        std::sort(wheelLinks.begin(), wheelLinks.end(),
                  [](const WheelLink& a, const WheelLink& b) { return a.owner.index < b.owner.index; });
        size_t w = 0;
        for (WheelLink& l : wheelLinks) {
            // 力の入れ先 = 自分 → 祖先の順に最初に見つかった Rigidbody
            for (EntityID cur = l.owner; !cur.IsNull(); cur = world.GetParent(cur)) {
                const int32_t bi = FindBodyIndex(bodies, cur);
                if (bi >= 0 && bodies[static_cast<size_t>(bi)].rb) {
                    l.bi = bi;
                    break;
                }
            }
            const auto* wlt = (l.bi >= 0) ? world.GetComponent<LocalTransform>(l.owner) : nullptr;
            if (!wlt) {
                // 行き先が無い車輪 = 何もしないが、出力は倒しておく (残すと isGrounded が凍る)
                l.wc->isGrounded = false;
                l.wc->compression = 0.0f;
                continue;
            }
            const WorldFrame wf = ComposeParentFrame(world, l.owner);
            XMFLOAT3 wpos;
            XMFLOAT4 wrot;
            XMFLOAT3 wscale;
            ApplyFrame(wf, *wlt, wpos, wrot, wscale);
            // サスの向き = 車輪エンティティのローカル -Y をワールドへ
            float dwx, dwy, dwz;
            QuatRotate(wrot.x, wrot.y, wrot.z, wrot.w, 0.0f, -1.0f, 0.0f, dwx, dwy, dwz);
            const Body& A = bodies[static_cast<size_t>(l.bi)];
            const float iqx = -A.qx, iqy = -A.qy, iqz = -A.qz, iqw = A.qw; // 共役 = 逆 (単位)
            QuatRotate(iqx, iqy, iqz, iqw, wpos.x - A.pose.px, wpos.y - A.pose.py,
                       wpos.z - A.pose.pz, l.lpx, l.lpy, l.lpz);
            QuatRotate(iqx, iqy, iqz, iqw, dwx, dwy, dwz, l.ldx, l.ldy, l.ldz);
            // 正規化 (レイの t を距離として読むので、長さのずれがそのまま沈み込みの誤差になる)
            const float dl2 = l.ldx * l.ldx + l.ldy * l.ldy + l.ldz * l.ldz;
            if (dl2 < 1e-12f) {
                l.wc->isGrounded = false;
                l.wc->compression = 0.0f;
                continue; // 向きが定義できない (決定論的分岐)
            }
            const float dinv = 1.0f / std::sqrt(dl2);
            l.ldx *= dinv;
            l.ldy *= dinv;
            l.ldz *= dinv;
            // 出力の初期値は前 tick の値 (車体が眠っているあいだは眠った瞬間の接地状態を保つ)
            l.grounded = l.wc->isGrounded;
            l.compression = l.wc->compression;
            // ---- タイヤ (M60h2): 車体に Vehicle が付いているときだけ ----
            // 探すのは「力を入れる剛体と同じエンティティ」1 箇所だけ (祖先を辿らない)
            l.veh = world.GetComponent<VehicleComponent>(A.entity);
            if (l.veh) {
                // 前方向 = 車輪エンティティのローカル +Z (ワールド → 剛体ローカルへ畳む)
                float fwx, fwy, fwz;
                QuatRotate(wrot.x, wrot.y, wrot.z, wrot.w, 0.0f, 0.0f, 1.0f, fwx, fwy, fwz);
                QuatRotate(iqx, iqy, iqz, iqw, fwx, fwy, fwz, l.lfx, l.lfy, l.lfz);
                const float fl2 = l.lfx * l.lfx + l.lfy * l.lfy + l.lfz * l.lfz;
                if (fl2 < 1e-12f) {
                    l.veh = nullptr; // 前方向が定義できない = タイヤ力を出さない
                } else {
                    const float finv = 1.0f / std::sqrt(fl2);
                    l.lfx *= finv;
                    l.lfy *= finv;
                    l.lfz *= finv;
                    // 切れ角は tick 中に変わらないので sin/cos をここで 1 回だけ作る
                    constexpr float kDeg2Rad = 3.14159265f / 180.0f;
                    float st = l.veh->steer;
                    if (st > 1.0f) { st = 1.0f; } else if (st < -1.0f) { st = -1.0f; }
                    l.steerAngle = st * l.wc->steerFactor * l.veh->maxSteerAngleDeg * kDeg2Rad;
                    l.steerSin = std::sin(l.steerAngle);
                    l.steerCos = std::cos(l.steerAngle);
                }
            }
            l.spin = 0.0f;
            wheelLinks[w++] = l;
        }
        wheelLinks.resize(w);
    }

    // ---- サブステップ (M59g2) ----
    // 1 tick を substeps 回に割って「積分 → 制約生成 → 解決 → 位置補正 → 前進」を繰り返す。
    // env が無ければ 1 (存在ゲート)
    int substeps = 1;
    if (env) {
        substeps = env->substeps;
        if (substeps < 1) {
            substeps = 1;
        } else if (substeps > kMaxSubsteps) {
            substeps = kMaxSubsteps;
        }
    }
    const float h = dt / static_cast<float>(substeps);
    // 反発の速度閾値は「重力が 1 ステップで与える速度の ~2 倍」。★刻みに比例して下げる
    // (下げないとサブステップを増やすほど跳ねなくなる)
    const float restitutionVelThreshold = kRestitutionVelThreshold * (h / dt);
    std::vector<SolidContact> subContacts; // サブステップ 1 回ぶんの接触 (合算前)
    std::vector<ShapeImpulse> subShapeImpulses; // sub-05: 同上の形状単位版 (outShapeImpulses 用)
    std::vector<float> xpbdLambda; // M60'c: XPBD の λ スクラッチ (sim 状態ではない)
    // M60'e: 粒子 vs 世界の形状と接触平面。どちらもサブステップごとに作り直すスクラッチ
    std::vector<xpbd::WorldShape> xpbdShapes;
    std::vector<xpbd::ParticleContact> xpbdContacts;
    // ---- XPBD 終端アタッチの解決と焼き込み (M60'd) ----
    // connectedEntity → bodies の添字を tick 頭に 1 回引く。初回解決の tick に末尾粒子の現在位置を
    // 剛体の質量中心系ローカルへ焼く (焼き込みは sim 状態。XpbdBackend.h)。
    // 相手が消えた/剛体でなくなったら attachValid=0 へ戻す (繋ぎ直せばその時点で焼き直す)
    std::vector<int32_t> xpbdAttachBody; // pools と同じ並び。-1 = アタッチ無し (tick 内のみ)
    if (xpbd && !xpbd->Pools().empty()) {
        std::vector<XpbdBackend::Pool>& pools = xpbd->PoolsForSnapshot();
        xpbdAttachBody.assign(pools.size(), -1);
        for (size_t k = 0; k < pools.size(); ++k) {
            const RopeComponent* rope = xpbdParams[k];
            XpbdBackend::Pool& pool = pools[k];
            const EntityID other = rope != nullptr ? rope->connectedEntity : kNullEntity;
            if (other.IsNull() || pool.px.empty() || !world.IsAlive(other)
                || !IsEntityActive(world, other)) {
                pool.attachValid = 0;
                continue;
            }
            const int32_t attachIndex = FindBodyIndex(bodies, other);
            if (attachIndex < 0) {
                pool.attachValid = 0; // 剛体でもコライダーでもない相手には繋げない
                continue;
            }
            if (pool.attachValid == 0) {
                // COM 系ローカルへ焼く: L = R⁻¹·(p_end − com)。逆回転は共役クォータニオン
                const Body& b = bodies[static_cast<size_t>(attachIndex)];
                const size_t last = pool.px.size() - 1;
                float comX = b.pose.px, comY = b.pose.py, comZ = b.pose.pz;
                if (b.hasCom) {
                    comX += b.comx;
                    comY += b.comy;
                    comZ += b.comz;
                }
                QuatRotate(-b.qx, -b.qy, -b.qz, b.qw, pool.px[last] - comX,
                           pool.py[last] - comY, pool.pz[last] - comZ, pool.attachLx,
                           pool.attachLy, pool.attachLz);
                pool.attachValid = 1;
            }
            xpbdAttachBody[k] = attachIndex;
        }
    }
    // M59h: 島 (union-find) の材料。最後のサブステップの候補ペアを使う (入眠判定は tick 末の速度)
    std::vector<uint64_t> islandPairs;
    for (int sub = 0; sub < substeps; ++sub) {
        profScope.emplace("phys.broad"); // 積分・外力もここに含める (5 区分の割り当て、上のコメント参照)
        // ---- 速度積分 (動的・非 kinematic のみ)。位置はまだ動かさない ----
        // 「速度積分 → ソルバ → 位置積分」の順 (静止接触の毎 tick クリープが出ない)
        for (Body& b : bodies) {
            if (b.invMass == 0.0f || !b.rb) {
                continue;
            }
            // M59b: env は存在ゲート。★無条件のベクトル加算にしない — vx += -0.0f * s * h が
            //   -0.0f を +0.0f へ化けさせてワールドハッシュが動く (値ゲートは float では成立しない)
            if (env) {
                const float gs = b.rb->gravityScale;
                b.vx += env->gravity.x * gs * h;
                if (!b.skipGravityY) {
                    b.vy += env->gravity.y * gs * h;
                }
                b.vz += env->gravity.z * gs * h;
            } else if (!b.skipGravityY) {
                b.vy += kGravity * b.rb->gravityScale * h;
            }
            // ★減衰は毎 tick の率なので最初のサブステップで 1 回だけ掛ける (毎回だと N 乗になる)
            if (sub == 0) {
                float damp = 1.0f - b.rb->linearDamping;
                if (damp < 0.0f) { damp = 0.0f; }
                b.vx *= damp; b.vy *= damp; b.vz *= damp;
                if (!b.freezeRot) {
                    float adamp = 1.0f - b.rb->angularDamping;
                    if (adamp < 0.0f) { adamp = 0.0f; }
                    b.wx *= adamp; b.wy *= adamp; b.wz *= adamp;
                }
            }
        }

        // ---- XPBD 変形体: 重力 → 減衰 → 位置予測 (M60'c)。剛体の速度積分と同じ段 ----
        // 池が無ければ 1 分岐で抜ける (存在ゲート)
        if (xpbd && !xpbd->Pools().empty()) {
            const float gx = env ? env->gravity.x : 0.0f;
            const float gy = env ? env->gravity.y : kGravity;
            const float gz = env ? env->gravity.z : 0.0f;
            std::vector<XpbdBackend::Pool>& pools = xpbd->PoolsForSnapshot();
            for (size_t k = 0; k < pools.size(); ++k) {
                const RopeComponent* rope = xpbdParams[k];
                xpbd::Predict(pools[k], gx, gy, gz, h, sub == 0,
                              rope ? rope->damping : 0.0f);
            }
        }

        // ---- 動的ボディの pose (基底) と慣性を確定 (前 tick 末の姿勢で) ----
        for (Body& b : bodies) {
            if (!b.rb) {
                continue; // 静的は収集時に確定済み
            }
            if (b.col) {
                const XMFLOAT3 pos = { b.pose.px, b.pose.py, b.pose.pz };
                const XMFLOAT4 rot = { b.qx, b.qy, b.qz, b.qw };
                SetBodyShape(b, *b.col, pos, rot, b.scale);
            }
            // M60e: 子形状のワールド姿勢を親から組み直す (収集時に畳んだローカル配置から)
            for (int k = 0; k < b.subCount; ++k) {
                CompoundShape& cs = compoundShapes[static_cast<size_t>(b.subFirst + k)];
                float ox, oy, oz;
                QuatRotate(b.qx, b.qy, b.qz, b.qw, cs.lpx, cs.lpy, cs.lpz, ox, oy, oz);
                float cqx, cqy, cqz, cqw;
                QuatMul(b.qx, b.qy, b.qz, b.qw, cs.lqx, cs.lqy, cs.lqz, cs.lqw, cqx, cqy, cqz,
                        cqw);
                cs.pose = shapes::MakePose(
                    *cs.col, { b.pose.px + ox, b.pose.py + oy, b.pose.pz + oz },
                    { cqx, cqy, cqz, cqw }, { cs.sx, cs.sy, cs.sz });
            }
            if (!b.freezeRot && b.invMass > 0.0f) {
                if (b.fullInertia) {
                    // 複合 (M60e) / 凸包 (M60f) は局所の I⁻¹ (3x3 フル) を姿勢で回すだけ。
                    // ★ジャイロ項 (M59f1) はフルテンソルでは効かせない (対角近似は黙って間違う)
                    float bx[3], by[3], bz[3];
                    QuatBasis(b.qx, b.qy, b.qz, b.qw, bx, by, bz);
                    RotateTensor(bx, by, bz, b.invILocal, b.invI);
                    b.Ilx = 0.0f;
                    b.Ily = 0.0f;
                    b.Ilz = 0.0f;
                } else {
                    float ix, iy, iz;
                    LocalInertiaDiag(b.col, b.pose, 1.0f / b.invMass, ix, iy, iz);
                    InvInertiaWorld(b.pose, ix, iy, iz, b.invI);
                    b.Ilx = ix; // M59f1: ジャイロ項は I 自身が要る
                    b.Ily = iy;
                    b.Ilz = iz;
                }
            } // freezeRot / kinematic は零行列のまま = 角応答なし
            if (b.plane2D) {
                RestrictInertiaToZ(b); // M94a 拘束 A
            }
            // M94a: 一方通行の判定に使う「tick 開始時の最下点」。この pose は前 tick 末の姿勢
            if (anyOneWay && sub == 0 && b.solid) {
                b.startVy = b.vy;
                b.startPy = b.pose.py;
                bool firstShape = true;
                forEachShape(b, [&](const ShapePose& sp) {
                    float nx0, ny0, nz0, nx1, ny1, nz1;
                    shapes::ComputeAabb(sp, nx0, ny0, nz0, nx1, ny1, nz1);
                    if (firstShape || ny0 < b.startMinY) {
                        b.startMinY = ny0;
                        firstShape = false;
                    }
                });
            }
            if (b.hasCom) {
                // 形状原点 → 質量中心のワールドオフセット。姿勢が変わるたび取り直す
                QuatRotate(b.qx, b.qy, b.qz, b.qw, b.comLx, b.comLy, b.comLz, b.comx, b.comy,
                           b.comz);
            }
        }

        // ---- ConstantForce (M29a): 定常な力/トルク (h 刻みで積む)。opt-in = 非所持は fp 演算ゼロ ----
        for (Body& b : bodies) {
            if (!b.rb || b.invMass == 0.0f) {
                continue;
            }
            const auto* cf = world.GetComponent<ConstantForceComponent>(b.entity);
            if (!cf) {
                continue;
            }
            float fx = cf->force.x, fy = cf->force.y, fz = cf->force.z;
            float tx = cf->torque.x, ty = cf->torque.y, tz = cf->torque.z;
            if (cf->relative != 0) {
                float rx, ry, rz;
                QuatRotate(b.qx, b.qy, b.qz, b.qw, fx, fy, fz, rx, ry, rz);
                fx = rx; fy = ry; fz = rz;
                QuatRotate(b.qx, b.qy, b.qz, b.qw, tx, ty, tz, rx, ry, rz);
                tx = rx; ty = ry; tz = rz;
            }
            b.vx += fx * b.invMass * h;
            b.vy += fy * b.invMass * h;
            b.vz += fz * b.invMass * h;
            // 角: freezeRot / kinematic は invI が零行列なので自然に無効
            float ax, ay, az;
            MulInvI(b.invI, tx * h, ty * h, tz * h, ax, ay, az);
            b.wx += ax;
            b.wy += ay;
            b.wz += az;
        }

        // ---- 空力 (M59b): 等方抗力 / マグヌス / 角抗力。ConstantForce の直後 = 「その tick の
        //      力を足し終えた速度」に効かせる。opt-in = AeroComponent 非所持は fp 演算ゼロ ----
        for (Body& b : bodies) {
            if (!b.rb || b.invMass == 0.0f) {
                continue;
            }
            const auto* aero = world.GetComponent<AeroComponent>(b.entity);
            if (!aero) {
                continue;
            }
            // 基準面積 = Cauchy の平均投影面積 x 演出用倍率。0 以下は項ごと落とす
            const float area = MeanProjectedAreaWorld(b.shapeCol, b.scale.x, b.scale.y, b.scale.z)
                             * aero->areaScale;
            if (area <= 0.0f) {
                continue;
            }
            const float rho = env ? env->airDensity : kDefaultAirDensity;
            // Cd: Aero の上書き (>0) → 材料の既定 → 球の 0.47
            float cd = aero->dragCoefficient;
            if (cd <= 0.0f) {
                const PhysMat* mat = b.shapeCol ? physmat::Resolve(b.shapeCol->physMaterial) : nullptr;
                cd = mat ? mat->dragCoefficient : kDefaultDragCoefficient;
            }
            // 面積から作る等価半径 (球なら実半径に一致)。マグヌスと角抗力の「腕の長さ」
            const float rEq = std::sqrt(area / XM_PI);
            // ---- 並進: 風に対する相対速度に効かせ、最後に風を足し戻す ----
            // ★両方 OFF のときは相対速度への往復自体を走らせない (v - w + w は float では v に戻らない)。
            // M59c: 面モデルを使うときは抗力を等方経路から外す (マグヌスは常に等方経路)
            const bool isoDrag = aero->enableDrag && !aero->surfaceModel;
            if (isoDrag || aero->enableMagnus) {
                const float wndX = env ? env->windVelocity.x : 0.0f;
                const float wndY = env ? env->windVelocity.y : 0.0f;
                const float wndZ = env ? env->windVelocity.z : 0.0f;
                float rvx = b.vx - wndX, rvy = b.vy - wndY, rvz = b.vz - wndZ;
                if (isoDrag) {
                    // F = k |v| v (k = 0.5 rho Cd A) を閉形式 implicit で解く (無条件安定):
                    //   v' = v / (1 + (k |v| / m) h)。終端速度は v_t = sqrt(mg/k)
                    const float speed = std::sqrt(rvx * rvx + rvy * rvy + rvz * rvz);
                    if (speed > 0.0f) {
                        const float k = 0.5f * rho * cd * area;
                        const float scale = 1.0f / (1.0f + (k * speed * b.invMass) * h);
                        rvx *= scale;
                        rvy *= scale;
                        rvz *= scale;
                    }
                }
                if (aero->enableMagnus) {
                    // F = S (omega x v_rel)、S = magnus * 0.5 rho A r。符号: +X へ進み +Y 軸まわりに
                    // 回る球の力は -Z (PhysicsSelfTest が断言)
                    float mx, my, mz;
                    Cross(b.wx, b.wy, b.wz, rvx, rvy, rvz, mx, my, mz);
                    const float sMag = aero->magnusCoefficient * 0.5f * rho * area * rEq;
                    float dvx = mx * sMag * b.invMass * h;
                    float dvy = my * sMag * b.invMass * h;
                    float dvz = mz * sMag * b.invMass * h;
                    const float d2 = dvx * dvx + dvy * dvy + dvz * dvz;
                    if (d2 > kExplicitMaxDeltaV * kExplicitMaxDeltaV) {
                        const float clamp = kExplicitMaxDeltaV / std::sqrt(d2);
                        dvx *= clamp;
                        dvy *= clamp;
                        dvz *= clamp;
                    }
                    rvx += dvx;
                    rvy += dvy;
                    rvz += dvz;
                }
                b.vx = rvx + wndX;
                b.vy = rvy + wndY;
                b.vz = rvz + wndZ;
            }
            // ---- 面サンプリング空力 (M59c): 向きを見る抗力・揚力・風見安定 ----
            // 等方抗力の置き換え。面ごとの陽的な力なので Delta-v / Delta-omega をクランプする
            if (aero->enableDrag && aero->surfaceModel) {
                ShapePose ap = b.pose;
                if (b.shapeCol) {
                    ap = shapes::MakePose(*b.shapeCol, { b.pose.px, b.pose.py, b.pose.pz },
                                          { b.qx, b.qy, b.qz, b.qw }, b.scale);
                } else {
                    ap.shape = collidershape::kSphere;
                    ap.radius = 0.5f; // 慣性・等方空力と同じ既定
                    ap.identityRot = 1;
                }
                AeroCoeffs ac;
                ac.density = rho;
                ac.windX = env ? env->windVelocity.x : 0.0f;
                ac.windY = env ? env->windVelocity.y : 0.0f;
                ac.windZ = env ? env->windVelocity.z : 0.0f;
                // 正対した平板の抗力が 1/2 rho Cd A u^2 と一致するのは Cn = Cd/2 のとき
                ac.normalCoeff = cd * 0.5f;
                ac.tangentCoeff = aero->skinFriction;
                AeroAccum acm;
                // ★M59f1: カーネルは「ap の原点まわり」で組む。質量中心がずれているときは
                //   原点における速度 v - ω×com を渡し、返ってきたトルクを τ - com×F で移す
                float avx = b.vx, avy = b.vy, avz = b.vz;
                if (b.hasCom) {
                    float wcx, wcy, wcz;
                    Cross(b.wx, b.wy, b.wz, b.comx, b.comy, b.comz, wcx, wcy, wcz);
                    avx -= wcx;
                    avy -= wcy;
                    avz -= wcz;
                }
                AccumulateShapeAero(ap, avx, avy, avz, b.wx, b.wy, b.wz, ac, acm);
                if (b.hasCom) {
                    float ccx, ccy, ccz;
                    Cross(b.comx, b.comy, b.comz, acm.fx, acm.fy, acm.fz, ccx, ccy, ccz);
                    acm.tx -= ccx;
                    acm.ty -= ccy;
                    acm.tz -= ccz;
                }
                // 面積倍率は力もトルクも線形なので後掛けでよい
                const float as = aero->areaScale;
                float dvx = acm.fx * as * b.invMass * h;
                float dvy = acm.fy * as * b.invMass * h;
                float dvz = acm.fz * as * b.invMass * h;
                const float d2 = dvx * dvx + dvy * dvy + dvz * dvz;
                if (d2 > kExplicitMaxDeltaV * kExplicitMaxDeltaV) {
                    const float clamp = kExplicitMaxDeltaV / std::sqrt(d2);
                    dvx *= clamp;
                    dvy *= clamp;
                    dvz *= clamp;
                }
                b.vx += dvx;
                b.vy += dvy;
                b.vz += dvz;
                // トルク (freezeRot / kinematic は invI が零行列なので自然に無効)
                float dwx, dwy, dwz;
                MulInvI(b.invI, acm.tx * as * h, acm.ty * as * h, acm.tz * as * h, dwx, dwy, dwz);
                const float w2 = dwx * dwx + dwy * dwy + dwz * dwz;
                if (w2 > kExplicitMaxDeltaOmega * kExplicitMaxDeltaOmega) {
                    const float clamp = kExplicitMaxDeltaOmega / std::sqrt(w2);
                    dwx *= clamp;
                    dwy *= clamp;
                    dwz *= clamp;
                }
                b.wx += dwx;
                b.wy += dwy;
                b.wz += dwz;
            }

            // ---- 角速度の二次抗力 (同じ閉形式 implicit) ----
            // これが無いとマグヌスで回り始めた球が永遠に回り続ける。慣性は invI の対角平均
            // (freezeRot / kinematic は零行列なので自然に無効)
            if (aero->enableAngularDrag) {
                const float invIbar = (b.invI[0][0] + b.invI[1][1] + b.invI[2][2]) / 3.0f;
                const float wlen = std::sqrt(b.wx * b.wx + b.wy * b.wy + b.wz * b.wz);
                if (invIbar > 0.0f && wlen > 0.0f) {
                    const float kw = 0.5f * rho * aero->angularDragCoefficient * area * rEq * rEq
                                   * rEq;
                    const float scale = 1.0f / (1.0f + (kw * wlen * invIbar) * h);
                    b.wx *= scale;
                    b.wy *= scale;
                    b.wz *= scale;
                }
            }
        }

        // ---- 翼面 (M59d): 子エンティティに置いた翼パネルが「最も近い動的 Rigidbody 祖先」へ
        //      力とトルクを入れる (子に置くことでレバー腕が生まれる) ----
        {
            struct Panel {
                EntityID owner;
                const AeroSurfaceComponent* surf = nullptr;
                const LocalTransform* lt = nullptr;
            };
            std::vector<Panel> panels;
            const ComponentTypeId asReq[] = { AeroSurfaceComponent::sTypeId, LocalTransform::sTypeId };
            world.ForEachArchetype(asReq, [&](Archetype& arch) {
                const int si = arch.FindTypeIndex(AeroSurfaceComponent::sTypeId);
                const int li = arch.FindTypeIndex(LocalTransform::sTypeId);
                for (uint32_t row = 0; row < arch.Count(); ++row) {
                    const EntityID e = arch.EntityAt(row);
                    if (!IsEntityActive(world, e)) {
                        continue;
                    }
                    panels.push_back({ e,
                                       static_cast<const AeroSurfaceComponent*>(arch.GetPtr(si, row)),
                                       static_cast<const LocalTransform*>(arch.GetPtr(li, row)) });
                }
            });
            if (!panels.empty()) {
                std::sort(panels.begin(), panels.end(),
                          [](const Panel& a, const Panel& b) { return a.owner.index < b.owner.index; });
                const float rhoAir = env ? env->airDensity : kDefaultAirDensity;
                const float wndX = env ? env->windVelocity.x : 0.0f;
                const float wndY = env ? env->windVelocity.y : 0.0f;
                const float wndZ = env ? env->windVelocity.z : 0.0f;
                constexpr float kDeg2Rad = 3.14159265f / 180.0f;
                for (const Panel& p : panels) {
                    if (p.surf->area <= 0.0f) {
                        continue;
                    }
                    // 力の入り先 = 自分 → 祖先の順に最初に見つかった動的剛体
                    Body* body = nullptr;
                    for (EntityID cur = p.owner; !cur.IsNull(); cur = world.GetParent(cur)) {
                        Body* b = FindBody(bodies, cur);
                        if (b && b->rb && b->invMass > 0.0f) {
                            body = b;
                            break;
                        }
                    }
                    if (!body) {
                        continue; // 静的 / kinematic 祖先しかいない = 翼は何も動かせない
                    }
                    // パネルのワールド姿勢 (剛体と同じ scalar 合成)
                    const WorldFrame pf = ComposeParentFrame(world, p.owner);
                    XMFLOAT3 wpos;
                    XMFLOAT4 wrot;
                    XMFLOAT3 wscale;
                    ApplyFrame(pf, *p.lt, wpos, wrot, wscale);
                    float nx, ny, nz;
                    QuatRotate(wrot.x, wrot.y, wrot.z, wrot.w, p.surf->normal.x, p.surf->normal.y,
                               p.surf->normal.z, nx, ny, nz);
                    const float nlen2 = nx * nx + ny * ny + nz * nz;
                    if (nlen2 < 1e-12f) {
                        continue; // 法線が定義できない (決定論的分岐)
                    }
                    const float ninv = 1.0f / std::sqrt(nlen2);
                    nx *= ninv;
                    ny *= ninv;
                    nz *= ninv;
                    // パネル点の速度 (親剛体の剛体運動) から見た相対風
                    // M59f1: 腕は質量中心から測る (com は hasCom が false なら +0.0f 固定)
                    const float rx = wpos.x - body->pose.px - body->comx;
                    const float ry = wpos.y - body->pose.py - body->comy;
                    const float rz = wpos.z - body->pose.pz - body->comz;
                    float wr0, wr1, wr2;
                    Cross(body->wx, body->wy, body->wz, rx, ry, rz, wr0, wr1, wr2);
                    const float ux = body->vx + wr0 - wndX;
                    const float uy = body->vy + wr1 - wndY;
                    const float uz = body->vz + wr2 - wndZ;
                    const float sp2 = ux * ux + uy * uy + uz * uz;
                    if (sp2 < 1e-8f) {
                        continue; // 流れが無い
                    }
                    const float sp = std::sqrt(sp2);
                    const float ihx = ux / sp, ihy = uy / sp, ihz = uz / sp;
                    const float ndotu = nx * ihx + ny * ihy + nz * ihz;
                    const float sinA = -ndotu; // 正 = 法線側から風を受ける = 正の迎角
                    // 揚力方向 = 流れに垂直な法線成分 (正の迎角で法線側を向く)
                    float lx = nx - ndotu * ihx;
                    float ly = ny - ndotu * ihy;
                    float lz = nz - ndotu * ihz;
                    const float l2 = lx * lx + ly * ly + lz * lz;
                    float cl = 0.0f;
                    if (l2 > 1e-12f) {
                        const float linv = 1.0f / std::sqrt(l2);
                        lx *= linv;
                        ly *= linv;
                        lz *= linv;
                        // CL: 失速角までは薄翼理論の線形、超えたら平板 (2 sin cos) へ落ちる。
                        // ★平板側を「失速点で連続」になるよう正規化しない (失速後に CL が増えて意味が逆転する)。
                        //   段差は失速角の 0.5 倍の幅で線形に混ぜて均す
                        const float sStall = std::sin(p.surf->stallAngleDeg * kDeg2Rad);
                        const float aAbs = std::fabs(sinA);
                        if (aAbs <= sStall) {
                            cl = p.surf->liftSlope * sinA;
                        } else {
                            const float c2 = 1.0f - sinA * sinA;
                            const float cosA = (c2 > 0.0f) ? std::sqrt(c2) : 0.0f;
                            const float flat = 2.0f * aAbs * cosA;
                            const float clMax = p.surf->liftSlope * sStall;
                            const float wnd = sStall * 0.5f;
                            float t = (wnd > 1e-8f) ? (aAbs - sStall) / wnd : 1.0f;
                            if (t > 1.0f) {
                                t = 1.0f;
                            }
                            const float sign = (sinA >= 0.0f) ? 1.0f : -1.0f;
                            cl = sign * (clMax * (1.0f - t) + flat * t);
                        }
                    } else {
                        lx = 0.0f;
                        ly = 0.0f;
                        lz = 0.0f; // 流れが法線と平行 = 揚力の向きが定義できない
                    }
                    const float cd = p.surf->dragCoefficient + p.surf->inducedDrag * cl * cl
                                   + p.surf->stalledDrag * sinA * sinA;
                    const float q = 0.5f * rhoAir * sp2 * p.surf->area;
                    const float fx = q * (cl * lx - cd * ihx);
                    const float fy = q * (cl * ly - cd * ihy);
                    const float fz = q * (cl * lz - cd * ihz);
                    // 陽的な力なので Delta-v / Delta-omega に決定論的な頭打ちを掛ける
                    float dvx = fx * body->invMass * h;
                    float dvy = fy * body->invMass * h;
                    float dvz = fz * body->invMass * h;
                    const float d2 = dvx * dvx + dvy * dvy + dvz * dvz;
                    if (d2 > kExplicitMaxDeltaV * kExplicitMaxDeltaV) {
                        const float clampV = kExplicitMaxDeltaV / std::sqrt(d2);
                        dvx *= clampV;
                        dvy *= clampV;
                        dvz *= clampV;
                    }
                    body->vx += dvx;
                    body->vy += dvy;
                    body->vz += dvz;
                    float tx, ty, tz;
                    Cross(rx, ry, rz, fx, fy, fz, tx, ty, tz);
                    float dwx, dwy, dwz;
                    MulInvI(body->invI, tx * h, ty * h, tz * h, dwx, dwy, dwz);
                    const float w2 = dwx * dwx + dwy * dwy + dwz * dwz;
                    if (w2 > kExplicitMaxDeltaOmega * kExplicitMaxDeltaOmega) {
                        const float clampW = kExplicitMaxDeltaOmega / std::sqrt(w2);
                        dwx *= clampW;
                        dwy *= clampW;
                        dwz *= clampW;
                    }
                    body->wx += dwx;
                    body->wy += dwy;
                    body->wz += dwz;
                }
            }
        }

        // ---- 浮力 (M59b2): 水面より下の排除体積ぶんの上向き力 + 水中抗力。空力の直後
        //      (浮力で付いた速度を同じ tick の水中抗力が減衰させる)。opt-in ----
        EntityID activeWaveEntity = kNullEntity;
        const WaterWaveComponent* activeWave = ResolveActiveWaterWave(world, &activeWaveEntity);
        GerstnerWave activeWaveParams[WaterWaveComponent::kMaxWaves];
        const int32_t activeWaveCount = activeWave ? activeWave->ClampedWaveCount() : 0;
        // 水面の平面の高さ = 水面エンティティのワールド y (描画と同じ基準。baseHeight と波はその上に足す)。
        // WorldMatrix は 1 tick 古いので剛体収集と同じ親合成 (ComposeEntityWorldPose) で取る。
        // 波はワールド xz で評価するので x/z はずらさない。傾けた水面は非対応
        float activeWavePlaneY = 0.0f;
        if (activeWave) {
            activeWave->ExtractWaves(activeWaveParams, activeWaveCount);
            float wx = 0.0f, wz = 0.0f, qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
            ComposeEntityWorldPose(world, activeWaveEntity, wx, activeWavePlaneY, wz, qx, qy, qz, qw);
        }
        for (Body& b : bodies) {
            if (!b.rb || b.invMass == 0.0f) {
                continue;
            }
            const auto* buoy = world.GetComponent<BuoyancyComponent>(b.entity);
            if (!buoy || buoy->volumeScale <= 0.0f) {
                continue;
            }
            const float rhoW = env ? env->waterDensity : kDefaultWaterDensity;
            if (rhoW <= 0.0f) {
                continue;
            }
            // 形状は shapeCol から組み直す (b.pose はソリッドなコライダーのときしか形状が入っていない)
            ShapePose bp = b.pose;
            if (b.shapeCol) {
                bp = shapes::MakePose(*b.shapeCol, { b.pose.px, b.pose.py, b.pose.pz },
                                      { b.qx, b.qy, b.qz, b.qw }, b.scale);
            } else {
                bp.shape = collidershape::kSphere;
                bp.radius = 0.5f; // 慣性・空力と同じ「半径 0.5 の球」既定
                bp.identityRot = 1;
            }
            float planeY = env ? env->waterPlaneY : kDefaultWaterPlaneY;
            if (activeWave && activeWave->affectBuoyancy) {
                planeY = activeWavePlaneY
                         + wave::EvaluateWaveHeight(activeWaveParams, activeWaveCount,
                                                    bp.px, bp.pz, activeWave->TimeSeconds(),
                                                    activeWave->baseHeight, activeWave->overallScale,
                                                    activeWave->timeScale);
            }
            float centroidY = bp.py;
            const float frac = SubmergedFractionWorld(bp, planeY, centroidY);
            if (frac <= 0.0f) {
                continue; // 完全に水面より上 = 何も足さない (陸上シーンは従来経路のまま)
            }
            float total = b.shapeCol ? ShapeVolumeWorld(*b.shapeCol, b.scale.x, b.scale.y, b.scale.z)
                                     : 0.0f;
            if (total <= 0.0f) {
                total = (4.0f / 3.0f) * XM_PI * 0.125f; // 半径 0.5 の球 (mesh / コライダー無し)
            }
            const float vSub = total * buoy->volumeScale * frac;
            // 浮力 = rho_w * V_sub * |g|、向きは +Y 固定 (水面が軸平行なので)
            float gMag = -kGravity; // env 不在は従来定数の大きさ
            if (env) {
                gMag = std::sqrt(env->gravity.x * env->gravity.x + env->gravity.y * env->gravity.y
                                 + env->gravity.z * env->gravity.z);
            }
            float jy = rhoW * vSub * gMag * h;
            const float maxJ = kExplicitMaxDeltaV / b.invMass;
            if (jy > maxJ) {
                jy = maxJ;
            }
            // 作用点は浮力中心 (没水部分の体積重心)。腕は質量中心から測る
            // (centerOfMass を下げた浮体では r × (0, jy, 0) が復原モーメントになる)
            ApplyImpulse(b, -b.comx, centroidY - bp.py - b.comy, -b.comz, 0.0f, jy, 0.0f, 1.0f);
            // 水中抗力: 没水割合で按分した閉形式 implicit (静水前提 = 流れの場は持たない)
            if (buoy->linearDrag > 0.0f) {
                const float scale = 1.0f / (1.0f + buoy->linearDrag * frac * h);
                b.vx *= scale;
                b.vy *= scale;
                b.vz *= scale;
            }
            if (buoy->angularDrag > 0.0f) {
                const float scale = 1.0f / (1.0f + buoy->angularDrag * frac * h);
                b.wx *= scale;
                b.wy *= scale;
                b.wz *= scale;
            }
        }

        // ---- Effector2D (M94t): Area / Point / Buoyancy。浮力の直後 = 水中抗力が他の外力を受けた速度に効く。
        //      領域が 1 つも無ければ帯ごと通らない (存在ゲート)。対象は plane2D の非 kinematic 剛体で、
        //      領域の AABB → shapes::Overlap の順で絞る。Surface は接触解決の段 (ContactConstraint::surf) ----
        if (!effectorRegions.empty()) {
            for (Body& b : bodies) {
                if (!b.plane2D || b.invMass == 0.0f) {
                    continue; // plane2D は非 kinematic にしか立たない。眠っているボディも invMass == 0 で外れる
                }
                const ShapePose bp = EffectorBodyPose(b);
                float bMinX, bMinY, bMinZ, bMaxX, bMaxY, bMaxZ;
                shapes::ComputeAabb(bp, bMinX, bMinY, bMinZ, bMaxX, bMaxY, bMaxZ);
                for (const EffectorRegion& r : effectorRegions) {
                    const Effector2DComponent& eff = *r.eff;
                    if (eff.type == effector2dtype::kSurface) {
                        continue; // 接触解決の段で扱う
                    }
                    if (eff.useMask && (b.layer < 0 || b.layer > 31 || ((eff.mask >> b.layer) & 1u) == 0u)) {
                        continue;
                    }
                    if (bMaxX < r.minX || bMinX > r.maxX || bMaxY < r.minY || bMinY > r.maxY
                        || bMaxZ < r.minZ || bMinZ > r.maxZ || !shapes::Overlap(r.pose, bp)) {
                        continue;
                    }
                    // Area / Point の力積 → 速度。1 サブステップの Δv は他の陽的な力と同じ上限で抑える
                    const auto addForce = [&](float fx, float fy) {
                        float dvx = fx * b.invMass * h;
                        float dvy = fy * b.invMass * h;
                        const float d2 = dvx * dvx + dvy * dvy;
                        if (d2 > kExplicitMaxDeltaV * kExplicitMaxDeltaV) {
                            const float clampV = kExplicitMaxDeltaV / std::sqrt(d2);
                            dvx *= clampV;
                            dvy *= clampV;
                        }
                        b.vx += dvx;
                        b.vy += dvy;
                    };
                    if (eff.type == effector2dtype::kArea) {
                        addForce(eff.force.x, eff.force.y);
                    } else if (eff.type == effector2dtype::kPoint) {
                        const float dx = r.pose.px - bp.px;
                        const float dy = r.pose.py - bp.py;
                        const float dist = std::sqrt(dx * dx + dy * dy);
                        if (dist > 1e-6f) { // 中心と重なる物体は向きが定義できない (決定論的分岐)
                            addForce(dx / dist * eff.magnitude, dy / dist * eff.magnitude);
                        }
                    } else if (eff.type == effector2dtype::kBuoyancy && eff.density > 0.0f) {
                        // 水面 = 領域 AABB の天面。没水体積 × 密度 × |g| を +Y へ、没水部分の重心に作用させる
                        float centroidY = bp.py;
                        const float frac = SubmergedFractionWorld(bp, r.maxY, centroidY);
                        if (frac <= 0.0f) {
                            continue;
                        }
                        float total = b.shapeCol ? ShapeVolumeWorld(*b.shapeCol, b.scale.x, b.scale.y, b.scale.z)
                                                 : 0.0f;
                        if (total <= 0.0f) {
                            total = (4.0f / 3.0f) * XM_PI * 0.125f; // 半径 0.5 の球 (コライダー無し)
                        }
                        float gMag = -kGravity;
                        if (env) {
                            gMag = std::sqrt(env->gravity.x * env->gravity.x + env->gravity.y * env->gravity.y
                                             + env->gravity.z * env->gravity.z);
                        }
                        float jy = eff.density * total * frac * gMag * h;
                        const float maxJ = kExplicitMaxDeltaV / b.invMass;
                        if (jy > maxJ) {
                            jy = maxJ;
                        }
                        ApplyImpulse(b, -b.comx, centroidY - bp.py - b.comy, -b.comz, 0.0f, jy, 0.0f, 1.0f);
                        if (eff.drag > 0.0f) {
                            const float scale = 1.0f / (1.0f + eff.drag * frac * h);
                            b.vx *= scale;
                            b.vy *= scale;
                            b.wz *= scale; // plane2D の角速度は Z だけが生きている
                        }
                    }
                }
            }
        }

        // ---- ジャイロ項 ω×Iω (M59f1): 陰的に解く。opt-in (Rigidbody.gyroscopic) ----
        // I ω̇ + ω×Iω = τ の第 2 項。陽的に足すと発散するので、陰的中点を Newton で解く:
        //   f(ω) = I ω - I ω₀ + h (ω̄ × I ω̄) = 0    (ω̄ = (ω + ω₀)/2)
        //   J     = I + (h/2) ( skew(ω̄)·I - skew(I ω̄) )
        // ★後退 Euler にしない (|L| を保存しない)。1 反復目は後退 Euler と同一なので 2 反復以上が要る。
        // 主軸ローカル (I が対角) で解いてワールドへ戻す。反復数は固定 (収束判定なし)
        for (Body& b : bodies) {
            if (!b.rb || !b.gyro || b.freezeRot || b.invMass == 0.0f) {
                continue;
            }
            if (b.subCount > 0) {
                // M60e: 複合はフルテンソルなので主軸ローカルで解くこの実装が使えない = 効かせない
                continue;
            }
            const float* B[3] = { b.pose.bx, b.pose.by, b.pose.bz };
            const float I[3] = { b.Ilx, b.Ily, b.Ilz };
            // ワールド → 主軸ローカル (基底は正規直交なので転置が逆行列)
            float w[3] = { b.wx * B[0][0] + b.wy * B[0][1] + b.wz * B[0][2],
                           b.wx * B[1][0] + b.wy * B[1][1] + b.wz * B[1][2],
                           b.wx * B[2][0] + b.wy * B[2][1] + b.wz * B[2][2] };
            const float Iw0[3] = { I[0] * w[0], I[1] * w[1], I[2] * w[2] };
            const float w0[3] = { w[0], w[1], w[2] };
            const float hh = h * 0.5f;
            for (int it = 0; it < kGyroIterations; ++it) {
                // 中点の角速度で ω×Iω を評価する
                const float wm[3] = { (w[0] + w0[0]) * 0.5f, (w[1] + w0[1]) * 0.5f,
                                      (w[2] + w0[2]) * 0.5f };
                const float Iwm[3] = { I[0] * wm[0], I[1] * wm[1], I[2] * wm[2] };
                float cx, cy, cz;
                Cross(wm[0], wm[1], wm[2], Iwm[0], Iwm[1], Iwm[2], cx, cy, cz);
                const float f[3] = { I[0] * w[0] - Iw0[0] + h * cx,
                                     I[1] * w[1] - Iw0[1] + h * cy,
                                     I[2] * w[2] - Iw0[2] + h * cz };
                // J = diag(I) + (h/2) ( skew(ω̄)diag(I) - skew(Iω̄) )。行 i の非対角は共通因子
                // (I_{i+2} - I_{i+1}) を持つ (主軸慣性が全て等しい球では何も起こらない)
                const float d0 = I[2] - I[1];
                const float d1 = I[0] - I[2];
                const float d2 = I[1] - I[0];
                const float J[3][3] = {
                    { I[0], hh * wm[2] * d0, hh * wm[1] * d0 },
                    { hh * wm[2] * d1, I[1], hh * wm[0] * d1 },
                    { hh * wm[1] * d2, hh * wm[0] * d2, I[2] },
                };
                float dw[3];
                if (!Solve3x3(J, f, dw)) {
                    break; // 退化 (慣性 0 等) — 何もしないのが安全側
                }
                w[0] -= dw[0];
                w[1] -= dw[1];
                w[2] -= dw[2];
            }
            b.wx = w[0] * B[0][0] + w[1] * B[1][0] + w[2] * B[2][0];
            b.wy = w[0] * B[0][1] + w[1] * B[1][1] + w[2] * B[2][1];
            b.wz = w[0] * B[0][2] + w[1] * B[1][2] + w[2] * B[2][2];
        }

        // ---- SpringJoint (M29a): 距離バネ (速度レベル・ステートレス)。owner index 昇順。
        //      broadphase の前に置く = ばねで変わった速度が候補 AABB の margin に反映される ----
        {
            struct Joint {
                EntityID owner;
                const SpringJointComponent* sj = nullptr;
            };
            std::vector<Joint> joints;
            const ComponentTypeId sjReq[] = { SpringJointComponent::sTypeId, LocalTransform::sTypeId };
            world.ForEachArchetype(sjReq, [&](Archetype& arch) {
                const int si = arch.FindTypeIndex(SpringJointComponent::sTypeId);
                for (uint32_t row = 0; row < arch.Count(); ++row) {
                    const EntityID e = arch.EntityAt(row);
                    if (!IsEntityActive(world, e)) {
                        continue;
                    }
                    joints.push_back(
                        { e, static_cast<const SpringJointComponent*>(arch.GetPtr(si, row)) });
                }
            });
            if (!joints.empty()) {
                std::sort(joints.begin(), joints.end(),
                          [](const Joint& a, const Joint& b) { return a.owner.index < b.owner.index; });
                // bodies に居ないエンティティ (コライダー/Rigidbody 無し) は変換から不動アンカー位置
                auto anchorPos = [&world](EntityID e, float& px, float& py, float& pz) -> bool {
                    const auto* alt = world.GetComponent<LocalTransform>(e);
                    if (!alt) {
                        return false;
                    }
                    const WorldFrame f = ComposeParentFrame(world, e);
                    XMFLOAT3 wpos;
                    XMFLOAT4 wrot;
                    XMFLOAT3 wscale;
                    ApplyFrame(f, *alt, wpos, wrot, wscale);
                    px = wpos.x;
                    py = wpos.y;
                    pz = wpos.z;
                    return true;
                };
                for (const Joint& j : joints) {
                    const EntityID other = j.sj->connectedEntity;
                    if (other.IsNull() || !world.IsAlive(other) || !IsEntityActive(world, other)) {
                        continue;
                    }
                    Body* ba = FindBody(bodies, j.owner);
                    Body* bb = FindBody(bodies, other);
                    float pax, pay, paz, pbx, pby, pbz;
                    if (ba) {
                        pax = ba->pose.px; pay = ba->pose.py; paz = ba->pose.pz;
                    } else if (!anchorPos(j.owner, pax, pay, paz)) {
                        continue;
                    }
                    if (bb) {
                        pbx = bb->pose.px; pby = bb->pose.py; pbz = bb->pose.pz;
                    } else if (!anchorPos(other, pbx, pby, pbz)) {
                        continue;
                    }
                    const float invA = ba ? ba->invMass : 0.0f;
                    const float invB = bb ? bb->invMass : 0.0f;
                    const float invSum = invA + invB;
                    if (invSum == 0.0f) {
                        continue; // 両側不動 = ばねは何も動かせない
                    }
                    const float dxv = pax - pbx, dyv = pay - pby, dzv = paz - pbz;
                    const float dist2 = dxv * dxv + dyv * dyv + dzv * dzv;
                    if (dist2 < 1e-16f) {
                        continue; // 同一点はばね方向が定義できない (決定論的分岐)
                    }
                    const float dist = std::sqrt(dist2);
                    const float ux = dxv / dist, uy = dyv / dist, uz = dzv / dist;
                    const float k = (j.sj->stiffness > 0.0f) ? j.sj->stiffness : 0.0f;
                    const float c = (j.sj->damping > 0.0f) ? j.sj->damping : 0.0f;
                    const float stretch = dist - j.sj->restLength;
                    const float vax = ba ? ba->vx : 0.0f, vay = ba ? ba->vy : 0.0f,
                                vaz = ba ? ba->vz : 0.0f;
                    const float vbx = bb ? bb->vx : 0.0f, vby = bb ? bb->vy : 0.0f,
                                vbz = bb ? bb->vz : 0.0f;
                    const float vrel = (vax - vbx) * ux + (vay - vby) * uy + (vaz - vbz) * uz;
                    // λ = −(k·stretch + c·vrel)·h / (1 + c·h·Σinvm)。分母が implicit damping
                    float lambda = -(k * stretch + c * vrel) * h / (1.0f + c * h * invSum);
                    // 極端な剛性でも 1 サブステップの Δv を 100 m/s に制限 (発散防止の決定論的クランプ)
                    const float maxInv = (invA > invB) ? invA : invB; // invSum>0 → maxInv>0
                    const float maxJ = 100.0f / maxInv;
                    if (lambda > maxJ) { lambda = maxJ; }
                    if (lambda < -maxJ) { lambda = -maxJ; }
                    if (ba && invA > 0.0f) {
                        ba->vx += ux * lambda * invA;
                        ba->vy += uy * lambda * invA;
                        ba->vz += uz * lambda * invA;
                    }
                    if (bb && invB > 0.0f) {
                        bb->vx -= ux * lambda * invB;
                        bb->vy -= uy * lambda * invB;
                        bb->vz -= uz * lambda * invB;
                    }
                }
            }
        }

        // ---- 車輪 + レイキャストサスペンション (M60h1) ----
        // 取り付け点から車輪の下向きへレイを撃ち、沈み込みぶんのばね力を接地点へ入れる。
        // 置き場は SpringJoint の直後・ブロードフェーズの直前 (変わった速度が候補 AABB に反映される)。
        // ★レイは自前ループ (RaycastWorld は WorldMatrix 基準 = ソルバ実行中は 1 tick 古い)。
        // ★2 パスに割る (Jacobi): 1 パス目で全車輪の力を同じ速度から測り、2 パス目でまとめて入れる。
        //   逐次に入れると後の車輪が「もう縮んでいない」と読み、4 輪対称の車体が傾く
        for (WheelLink& l : wheelLinks) {
            Body& A = bodies[static_cast<size_t>(l.bi)];
            l.impulse = 0.0f;      // ★必ず先に落とす — 2 パス目が前サブステップの力積を撃たないため
            l.hasTangent = false;  // 同上 (タイヤ力の分岐ゲート)
            if (A.invMass <= 0.0f) {
                // 眠っている / kinematic な車体は押しても動かない。★出力は前の値のまま凍らせる
                //   (潰すと眠っているあいだにワールドハッシュが動く)
                continue;
            }
            l.grounded = false;
            l.compression = 0.0f;
            const float maxDist = l.wc->restLength + l.wc->radius;
            if (maxDist <= 0.0f) {
                continue; // 長さゼロのサスは接地を定義できない (分岐ゲート)
            }
            // 取り付け点と向きを今の姿勢から組み直す (収集時に畳んだ剛体ローカルから)
            float ox, oy, oz;
            QuatRotate(A.qx, A.qy, A.qz, A.qw, l.lpx, l.lpy, l.lpz, ox, oy, oz);
            const float px = A.pose.px + ox, py = A.pose.py + oy, pz = A.pose.pz + oz;
            float dx, dy, dz;
            QuatRotate(A.qx, A.qy, A.qz, A.qw, l.ldx, l.ldy, l.ldz, dx, dy, dz);
            // レイ区間の AABB (枝刈り用。保守的なので結果は変わらない)
            const float ex = px + dx * maxDist, ey = py + dy * maxDist, ez = pz + dz * maxDist;
            const float rMinX = (px < ex) ? px : ex, rMaxX = (px > ex) ? px : ex;
            const float rMinY = (py < ey) ? py : ey, rMaxY = (py > ey) ? py : ey;
            const float rMinZ = (pz < ez) ? pz : ez, rMaxZ = (pz > ez) ? pz : ez;
            float bestT = maxDist;
            bool hit = false;
            size_t hitBody = 0;              // M60h2: 接地面の材料を引く相手
            float hnx = 0, hny = 1, hnz = 0; // M60h2: 接地面の法線 (坂でタイヤ力を寝かせる)
            const size_t wn = bodies.size();
            for (size_t j = 0; j < wn; ++j) {
                if (j == static_cast<size_t>(l.bi)) {
                    // 自分の車体を外す (複合の子形状も同じ Body なので添字ひとつで全部落ちる)
                    continue;
                }
                const Body& B = bodies[j];
                // レイヤーは車体のもので判定する (車輪はふつうコライダーを持たない)
                if (!B.solid || !shapes::CanCollide(A.layer, A.mask, B.layer, B.mask)) {
                    continue; // トリガーは接地面にならない (RaycastWorld と違う点)
                }
                forEachShape(B, [&](const ShapePose& sp) {
                    float tminX, tminY, tminZ, tmaxX, tmaxY, tmaxZ;
                    shapes::ComputeAabb(sp, tminX, tminY, tminZ, tmaxX, tmaxY, tmaxZ);
                    if (tmaxX < rMinX || tminX > rMaxX || tmaxY < rMinY || tminY > rMaxY
                        || tmaxZ < rMinZ || tminZ > rMaxZ) {
                        return;
                    }
                    float t, nx, ny, nz;
                    if (!shapes::Raycast(sp, px, py, pz, dx, dy, dz, bestT, t, nx, ny, nz)) {
                        return;
                    }
                    if (t >= bestT) {
                        return; // 厳密 < = 同距離は低 index が勝つ (決定論)
                    }
                    bestT = t;
                    hit = true;
                    hitBody = j;
                    hnx = nx;
                    hny = ny;
                    hnz = nz;
                });
            }
            if (!hit) {
                continue; // 宙に浮いている = サスは力を出さない (接地フラグも落ちたまま)
            }
            l.grounded = true;
            float comp = l.wc->restLength - (bestT - l.wc->radius);
            if (comp <= 0.0f) {
                continue; // レイは届いたが車輪はまだ触れていない (丸めの境目)
            }
            if (l.wc->maxCompression > 0.0f && comp > l.wc->maxCompression) {
                comp = l.wc->maxCompression; // 底付き (値ゲートではなく分岐ゲート)
            }
            l.compression = comp;
            // 接地点と、そこまでの腕 (M59f1: 腕は質量中心から測る)
            const float cx = px + dx * bestT, cy = py + dy * bestT, cz = pz + dz * bestT;
            const float rx = cx - A.pose.px - A.comx;
            const float ry = cy - A.pose.py - A.comy;
            const float rz = cz - A.pose.pz - A.comz;
            float wr0, wr1, wr2;
            Cross(A.wx, A.wy, A.wz, rx, ry, rz, wr0, wr1, wr2);
            // 力の向き = サスが伸びる向き = レイの逆
            const float ux = -dx, uy = -dy, uz = -dz;
            const float vUp = (A.vx + wr0) * ux + (A.vy + wr1) * uy + (A.vz + wr2) * uz;
            // ばね/ダンパは「力」なので刻み h を掛ける (率ではないので sub==0 ゲートには乗せない)。
            // ★ダンパは陰的に入れる (分母の 1 + c·h·kEff。SpringJoint と同じ形)。陽に入れると重力の g·h を
            //   「縮んでいる」と読んで押し返し、沈み込みが mg/k より浅くなる (刻みに依存する)。
            //   有効質量は接地点を up 方向に押したときの応答 = EffectiveMassInv
            const float kEff = EffectiveMassInv(A, rx, ry, rz, ux, uy, uz);
            float impulse = (l.wc->stiffness * comp - l.wc->damping * vUp) * h
                          / (1.0f + l.wc->damping * h * kEff);
            if (impulse <= 0.0f) {
                continue; // ★サスは押すだけ = 引かない。負の力を出すと車体を地面へ吸い付ける
            }
            // 極端な設定でも 1 サブステップの Δv を 100 m/s に制限する防波堤 (SpringJoint と同じ値)
            const float maxJ = 100.0f / A.invMass;
            if (impulse > maxJ) {
                impulse = maxJ;
            }
            l.impulse = impulse;
            l.rx = rx;
            l.ry = ry;
            l.rz = rz;
            l.ux = ux;
            l.uy = uy;
            l.uz = uz;
            // ---- タイヤ力 (M60h2): 駆動 / 制動 / 転がり抵抗 / 横力 ----
            // Vehicle が無ければ 1 行も通らない (分岐ゲート = Wheel だけのシーンはビット同一)
            if (!l.veh) {
                continue;
            }
            const float loadN = impulse / h; // このサブステップの接地荷重 [N]
            // 接地面の法線。サスの up ではなく実際に当たった面を使う (裏向き / 真横は up へ倒す)
            float nx = hnx, ny = hny, nz = hnz;
            if (nx * ux + ny * uy + nz * uz <= 0.0f) {
                nx = ux;
                ny = uy;
                nz = uz;
            }
            // 前方向 = 剛体ローカルの車輪 +Z → ワールド → 切れ角ぶんサス軸まわりに回す
            float fx, fy, fz;
            QuatRotate(A.qx, A.qy, A.qz, A.qw, l.lfx, l.lfy, l.lfz, fx, fy, fz);
            if (l.steerSin != 0.0f) {
                // ロドリゲス回転 (軸 = サス軸 u)。第 3 項はキャンバー/キャスター付きの車輪で効く
                float cux, cuy, cuz;
                Cross(ux, uy, uz, fx, fy, fz, cux, cuy, cuz);
                const float dotUF = ux * fx + uy * fy + uz * fz;
                const float k1 = 1.0f - l.steerCos;
                fx = fx * l.steerCos + cux * l.steerSin + ux * dotUF * k1;
                fy = fy * l.steerCos + cuy * l.steerSin + uy * dotUF * k1;
                fz = fz * l.steerCos + cuz * l.steerSin + uz * dotUF * k1;
            }
            // 接地面へ射影 = 坂では前後方向も面に寝る
            const float fdn = fx * nx + fy * ny + fz * nz;
            fx -= nx * fdn;
            fy -= ny * fdn;
            fz -= nz * fdn;
            const float fl2 = fx * fx + fy * fy + fz * fz;
            if (fl2 < 1e-8f) {
                continue; // 車輪が接地面を正面から向いている = 前後が定義できない
            }
            const float finv = 1.0f / std::sqrt(fl2);
            fx *= finv;
            fy *= finv;
            fz *= finv;
            // 右方向 = n × f (左手系の +X。n ⊥ f なので単位のまま)
            float rgx, rgy, rgz;
            Cross(nx, ny, nz, fx, fy, fz, rgx, rgy, rgz);
            // 接地点の速度はサスと同じ vp = v + ω×r
            const float vpx = A.vx + wr0, vpy = A.vy + wr1, vpz = A.vz + wr2;
            const float vLong = vpx * fx + vpy * fy + vpz * fz;
            const float vLat = vpx * rgx + vpy * rgy + vpz * rgz;
            if (l.wc->radius > 0.0f) {
                // 見た目の回転角。滑りは見ていない (v1 は転がり前提 = ロックした車輪も回って見える)
                l.spin += (vLong / l.wc->radius) * h;
            }
            // 材料の結合則は接触と同じ — μ は sqrt(積)、転がり抵抗は max (正本: c.muRoll を決める所)
            const Body& G = bodies[hitBody];
            const float mu = std::sqrt(SolverCoefficient(l.wc->friction, 100.0f)
                                       * SolverCoefficient(G.friction, 100.0f));
            const float roll = (std::max)(SolverCoefficient(l.wc->rollingResistance, 10.0f),
                                           SolverCoefficient(G.roll, 10.0f));
            const float kEffF = EffectiveMassInv(A, rx, ry, rz, fx, fy, fz);
            const float kEffR = EffectiveMassInv(A, rx, ry, rz, rgx, rgy, rgz);
            float thr = l.veh->throttle;
            if (thr > 1.0f) {
                thr = 1.0f;
            } else if (thr < -1.0f) {
                thr = -1.0f;
            }
            float br = l.veh->brake;
            if (br < 0.0f) {
                br = 0.0f;
            } else if (br > 1.0f) {
                br = 1.0f;
            }
            // ---- 縦力: 駆動 − (制動 + 転がり抵抗) ----
            float jLong = l.veh->motorForce * thr * l.wc->driveFactor * h;
            const float resist = (l.veh->brakeForce * br * l.wc->brakeFactor + roll * loadN) * h;
            if (resist > 0.0f && vLong != 0.0f && kEffF > 0.0f) {
                // ★速度を反転させない (上限は「ちょうど止める」まで。無いとブレーキで後ろへ走り出す)
                float jr = resist;
                const float cancel = ((vLong > 0.0f) ? vLong : -vLong) / kEffF;
                if (jr > cancel) {
                    jr = cancel;
                }
                jLong -= (vLong > 0.0f) ? jr : -jr;
            }
            // ---- 横力: スリップ角の線形飽和 (Pacejka は入れない) ----
            float jLat = 0.0f;
            if (vLat != 0.0f && kEffR > 0.0f) {
                const float aLong = (vLong > 0.0f) ? vLong : -vLong;
                const float vRef = (aLong > kTireSlipRefSpeed) ? aLong : kTireSlipRefSpeed;
                // スリップ角の小角近似 (atan を呼ばない)。横滑りと逆向きへ効く
                jLat = -l.wc->corneringStiffness * (vLat / vRef) * h;
                // 縦と同じ理由の上限 — 横滑りを跳ね返して振動する経路を塞ぐ
                const float cancel = ((vLat > 0.0f) ? vLat : -vLat) / kEffR;
                if (jLat > cancel) {
                    jLat = cancel;
                } else if (jLat < -cancel) {
                    jLat = -cancel;
                }
            }
            // ---- 摩擦円: 縦横あわせて μN を超えない (軸ごとのクランプだと √2 倍のグリップが出る) ----
            const float mag2 = jLong * jLong + jLat * jLat;
            const float maxTan = mu * loadN * h;
            if (mag2 > maxTan * maxTan) {
                const float sc = maxTan / std::sqrt(mag2);
                jLong *= sc;
                jLat *= sc;
            }
            if (jLong != 0.0f || jLat != 0.0f) {
                l.hasTangent = true;
                l.tjx = fx * jLong + rgx * jLat;
                l.tjy = fy * jLong + rgy * jLat;
                l.tjz = fz * jLong + rgz * jLat;
            }
        }
        // 2 パス目: 測った力積をまとめて入れる (対称な 4 輪なら左右のトルクがビット単位で打ち消し合う)
        for (const WheelLink& l : wheelLinks) {
            if (l.impulse <= 0.0f) {
                continue;
            }
            ApplyImpulse(bodies[static_cast<size_t>(l.bi)], l.rx, l.ry, l.rz, l.ux * l.impulse,
                         l.uy * l.impulse, l.uz * l.impulse, 1.0f);
            // ★タイヤ力は別の呼び出しで足す (合成して 1 回で入れると Vehicle 無しのシーンのビットが動く)
            if (l.hasTangent) {
                ApplyImpulse(bodies[static_cast<size_t>(l.bi)], l.rx, l.ry, l.rz, l.tjx, l.tjy,
                             l.tjz, 1.0f);
            }
        }

        // ---- ブロードフェーズ (M28d): 候補ペア列挙 (1 軸 sort & sweep、margin 込み) ----
        // 候補列は真の接触ペアのスーパーセット + 走査順は (小,大) 昇順 = 総当たりとビット同一
        // (selftest が総当たりとのハッシュ比較で検証)
        const size_t n = bodies.size();
        std::vector<uint64_t> candidates;
        {
            std::vector<BroadphaseEntry> entries;
            entries.reserve(n);
            for (size_t i = 0; i < n; ++i) {
                if (!bodies[i].solid) {
                    continue;
                }
                BroadphaseEntry e;
                e.id = static_cast<uint32_t>(i);
                e.staticOnly = bodies[i].rb == nullptr; // タイルの箱のように数が多い静的同士を、候補の段階で落とす
                // M60e: 複合は全子形状の和の AABB を 1 エントリで出す (ペアキーは body ベースのまま)。
                // 非複合ではこのループが 1 回 = 従来と同じ ComputeAabb 呼び出し 1 回
                {
                    bool first = true;
                    forEachShape(bodies[i], [&](const ShapePose& p) {
                        float nx0, ny0, nz0, nx1, ny1, nz1;
                        shapes::ComputeAabb(p, nx0, ny0, nz0, nx1, ny1, nz1);
                        if (first) {
                            e.minX = nx0; e.minY = ny0; e.minZ = nz0;
                            e.maxX = nx1; e.maxY = ny1; e.maxZ = nz1;
                            first = false;
                            return;
                        }
                        if (nx0 < e.minX) { e.minX = nx0; }
                        if (ny0 < e.minY) { e.minY = ny0; }
                        if (nz0 < e.minZ) { e.minZ = nz0; }
                        if (nx1 > e.maxX) { e.maxX = nx1; }
                        if (ny1 > e.maxY) { e.maxY = ny1; }
                        if (nz1 > e.maxZ) { e.maxZ = nz1; }
                    });
                }
                const float mx = std::fabs(bodies[i].vx) * h + kBroadphaseMargin;
                const float my = std::fabs(bodies[i].vy) * h + kBroadphaseMargin;
                const float mz = std::fabs(bodies[i].vz) * h + kBroadphaseMargin;
                e.minX -= mx; e.maxX += mx;
                e.minY -= my; e.maxY += my;
                e.minZ -= mz; e.maxZ += mz;
                entries.push_back(e);
            }
            if (PhysicsSystem::sDisableBroadphaseForTest) {
                // 等価性テスト用: 全ソリッドペア (昇順) を候補にする
                for (size_t i = 0; i < entries.size(); ++i) {
                    for (size_t j = i + 1; j < entries.size(); ++j) {
                        candidates.push_back((static_cast<uint64_t>(entries[i].id) << 32)
                                             | entries[j].id);
                    }
                }
            } else {
                ComputeCandidatePairs(entries, candidates);
            }
        }

        // ---- レイヤーフィルタ (M36a): 非マッチペアを候補から除外 (順序保存 = 決定論) ----
        {
            size_t w = 0;
            for (const uint64_t key : candidates) {
                const Body& A = bodies[static_cast<size_t>(key >> 32)];
                const Body& B = bodies[static_cast<size_t>(key & 0xFFFFFFFFu)];
                if (shapes::CanCollide(A.layer, A.mask, B.layer, B.mask)) {
                    candidates[w++] = key;
                }
            }
            candidates.resize(w);
        }

        // ---- 関節ペアの除外 (M60j): disableCollision な関節が繋ぐ 2 体を候補から落とす ----
        // 島 (islandPairs) と起床には効かない (どちらも関節ペアを別途足してある)。
        // ★CCD の掃引でも同じ表を引く (片方だけ外すと速い骨が隣の骨を CCD 経由でだけ蹴る)
        if (!jointNoCollide.empty()) {
            size_t w = 0;
            for (const uint64_t key : candidates) {
                if (!std::binary_search(jointNoCollide.begin(), jointNoCollide.end(), key)) {
                    candidates[w++] = key;
                }
            }
            candidates.resize(w);
        }

        // ---- 起床 (M59h): 覚醒中のボディに触られたら起きる ----
        // 候補ペア (小,大) 昇順の 1 パス。連鎖が届かなかったぶんは次 tick へ持ち越す (決定論的)
        auto wakeBody = [&](Body& b) {
            if (!b.sleeping) {
                return;
            }
            b.sleeping = false;
            b.rb->isSleeping = false;
            b.rb->sleepTicks = 0;
            b.invMass = b.awakeInvMass;
            b.freezeRot = b.awakeFreezeRot;
            // 眠っていたあいだ pose 確定で飛ばされていた慣性を組み直す
            if (!b.freezeRot && b.invMass > 0.0f) {
                if (b.fullInertia) {
                    float bx[3], by[3], bz[3]; // M60e/M60f: 局所テンソルを回すだけ
                    QuatBasis(b.qx, b.qy, b.qz, b.qw, bx, by, bz);
                    RotateTensor(bx, by, bz, b.invILocal, b.invI);
                } else {
                    float ix, iy, iz;
                    LocalInertiaDiag(b.col, b.pose, 1.0f / b.invMass, ix, iy, iz);
                    InvInertiaWorld(b.pose, ix, iy, iz, b.invI);
                    b.Ilx = ix;
                    b.Ily = iy;
                    b.Ilz = iz;
                }
                if (b.plane2D) {
                    RestrictInertiaToZ(b); // M94a 拘束 A (起床で組み直した慣性にも掛ける)
                }
            }
        };
        for (const uint64_t pairKey : candidates) {
            Body& A = bodies[static_cast<size_t>(pairKey >> 32)];
            Body& B = bodies[static_cast<size_t>(pairKey & 0xFFFFFFFFu)];
            // 相手が覚醒中の動的剛体 (invMass>0) のときだけ起こす (床の隣で起き続けるのを防ぐ)
            if (A.sleeping && B.invMass > 0.0f) {
                wakeBody(A);
            } else if (B.sleeping && A.invMass > 0.0f) {
                wakeBody(B);
            }
        }

        // ---- 起床 (M60a): 関節で繋がった相手も起こす ----
        // ★接触候補の走査だけでは関節越しに伝播しない。足さないと繋がった片方だけが眠り、
        //   眠った側が不動になってロープの 1 節が空中に固定される
        for (const JointLink& l : jointLinks) {
            if (l.ai < 0 || l.bi < 0) {
                continue; // 不動アンカー側には起こす相手が居ない
            }
            Body& A = bodies[static_cast<size_t>(l.ai)];
            Body& B = bodies[static_cast<size_t>(l.bi)];
            if (A.sleeping && B.invMass > 0.0f) {
                wakeBody(A);
            } else if (B.sleeping && A.invMass > 0.0f) {
                wakeBody(B);
            }
        }

        profScope.emplace("phys.narrow");
        // ---- 関節の拘束ブロックを組む (M60a) ----
        // サブステップごとに作り直す (姿勢が変わればアンカーの腕も有効質量も変わる)。λ の蓄積は
        // サブステップ内で閉じる (warm starting なし)。★順序 = jointLinks の順 (owner の entity.index
        // 昇順) → 同一関節内はブロック番号昇順 (決定論)。
        // type は「どのブロックを立てるか」のプリセットで、別実装ではない:
        //     0 Ball   線形 3 (アンカー一致)            / 角 0
        //     1 Hinge  線形 3                           / 角 2 (軸に直交する 2 方向)
        //     2 Fixed  線形 3                           / 角 3 (相対姿勢を丸ごと固定)
        //     3 Slider 線形 2 (軸に直交)                / 角 3
        //     4 Cone   線形 3                           / 角 0 (M60c が swing/twist を足す)
        jointBlocks.clear();
        for (size_t li = 0; li < jointLinks.size(); ++li) {
            const JointLink& l = jointLinks[li];
            // 破断の集計先。設定が無いシーンでは -1 のままで集計自体が走らない (M60d)
            const int32_t breakJoint = anyBreakable ? static_cast<int32_t>(li) : -1;
            const int32_t type = l.jc->type;
            const Body& A = (l.ai >= 0) ? bodies[static_cast<size_t>(l.ai)] : worldAnchorBody;
            const Body& B = (l.bi >= 0) ? bodies[static_cast<size_t>(l.bi)] : worldAnchorBody;
            float qa[4], qb[4];
            jointQuats(l, qa, qb);
            // 軸を使う型 (Hinge / Slider) は縮退軸なら Ball へ落とす (線形だけは必ず残す)
            float ax[3] = { 0.0f, 1.0f, 0.0f };
            const bool hasAxis = JointAxisWorld(qa, *l.jc, ax);
            float t1[3], t2[3];
            OrthoBasis(ax[0], ax[1], ax[2], t1, t2);

            // アンカーは線形ブロックとスライダのリミット / モータで共用する
            float pax, pay, paz, pbx, pby, pbz;
            jointAnchorsWorld(l, pax, pay, paz, pbx, pby, pbz);

            // ---- 線形ブロック ----
            {
                ConstraintBlock blk;
                InitJointBlock(blk, l, breakJoint); // M60d
                SetJointArms(blk, A, B, pax, pay, paz, pbx, pby, pbz);
                blk.angular = false;
                if (type == jointtype::kSlider && hasAxis) {
                    // Slider は軸方向に自由 → 軸に直交する 2 自由度だけ拘束する
                    blk.count = 2;
                    for (int k = 0; k < 3; ++k) {
                        blk.d[0][k] = t1[k];
                        blk.d[1][k] = t2[k];
                    }
                } else {
                    // アンカー 2 点を一致させる線形 3 自由度。方向はワールド軸 (ブロックごと K⁻¹ で
                    // 解くので基底の取り方は結果に効かない)
                    blk.count = 3;
                    blk.d[0][0] = 1.0f;
                    blk.d[1][1] = 1.0f;
                    blk.d[2][2] = 1.0f;
                }
                PushJointBlock(jointBlocks, blk, A, B);
            }

            // ---- 角ブロック (M60b) ----
            // 相対角速度だけを拘束する (姿勢のずれは位置補正パスの担当)
            if (type == jointtype::kHinge || type == jointtype::kFixed || type == jointtype::kSlider) {
                ConstraintBlock blk;
                InitJointBlock(blk, l, breakJoint); // M60d
                blk.angular = true;
                if (type == jointtype::kHinge) {
                    if (!hasAxis) {
                        // 軸が縮退したヒンジ = 線形だけ (= Ball) で通す。
                        // ★この continue は関節 1 個ぶんを飛ばす (下のモータ / リミットも落ちる)。
                        //   軸を要らない行をこの後ろに足すときはここを分岐へ直すこと
                        continue;
                    }
                    blk.count = 2; // 軸まわりの回転だけを許す
                    for (int k = 0; k < 3; ++k) {
                        blk.d[0][k] = t1[k];
                        blk.d[1][k] = t2[k];
                    }
                } else {
                    blk.count = 3; // 相対姿勢を丸ごと固定 (Fixed / Slider)
                    blk.d[0][0] = 1.0f;
                    blk.d[1][1] = 1.0f;
                    blk.d[2][2] = 1.0f;
                }
                PushJointBlock(jointBlocks, blk, A, B);
            }

            // ---- モータ行 (M60c): 目標速度を bias に持つ両側行 (bias が入る唯一の行) ----
            // クランプは |λ| ≤ maxForce·h (λ は力積なので刻みを掛ける)。
            // ★motorMaxForce <= 0 は分岐ゲート (0 を掛ける値ゲートは -0.0f 化けでハッシュが動く)
            if ((type == jointtype::kHinge || type == jointtype::kSlider) && hasAxis
                && l.jc->motorMaxForce > 0.0f) {
                ConstraintBlock blk;
                InitJointBlock(blk, l, -1); // ★モータは駆動であって反力ではない = 破断に数えない (M60d)
                blk.count = 1;
                blk.angular = (type == jointtype::kHinge);
                for (int k = 0; k < 3; ++k) {
                    blk.d[0][k] = ax[k];
                }
                if (!blk.angular) {
                    SetJointArms(blk, A, B, pax, pay, paz, pbx, pby, pbz);
                }
                // d = +軸 なので cdot = 関節角の角速度 (線形なら軸方向相対速度)。
                // 目標速度をそのまま入れれば「+ なら owner が +軸まわりに回る」
                blk.bias[0] = l.jc->motorTargetVelocity;
                const float cap = l.jc->motorMaxForce * h;
                blk.lo[0] = -cap;
                blk.hi[0] = cap;
                PushJointBlock(jointBlocks, blk, A, B);
            }

            // ---- リミット行 (M60c): 片側不等式 (λ を [0, ∞) にクランプ) ----
            // ★範囲外に出たときだけ行を立てる (分岐ゲート。常に立てるとリミット未使用の関節のビットに触れる)。
            // ★向きの規約: 違反している向きの速度が cdot < 0 になるように d を取る (等式と同じソルバで解ける)。
            // ★モータより後に積む (Gauss-Seidel は後の行が勝つ。逆順だとモータが可動域を突き抜ける)
            if (l.limitOn && hasAxis) {
                if (type == jointtype::kHinge || type == jointtype::kCone) {
                    AppendTwistLimitRow(jointBlocks, l, breakJoint, A, B, qa, qb, ax);
                }
                if (type == jointtype::kCone) {
                    AppendSwingLimitRow(jointBlocks, l, breakJoint, A, B, qb, ax);
                }
                if (type == jointtype::kSlider) {
                    AppendSliderLimitRow(jointBlocks, l, breakJoint, A, B, pax, pay, paz, pbx, pby, pbz, ax);
                }
            }
        }

        // 眠っているペアの接触 (M59h)。key 昇順で溜め、出力時に本線へマージする
        std::vector<SolidContact> sleepContacts;

        // ---- 接触制約の生成 (M59g1): マニフォールドは 1 ステップに 1 回だけ作る ----
        // (蓄積インパルスの前提 = 接触点が反復をまたいで同じ)。
        // ★解き方の形は「中央法線 1 発 → 点毎 Jacobi → 重心摩擦」。点ごとの Gauss-Seidel へ
        //   作り替えない (warm starting 無しではスタックが歩く)。
        // 結合則: mu = sqrt(mu_a * mu_b) / e = min(e_a, e_b)
        struct ContactPoint {
            float ra[3] = { 0, 0, 0 }; // 接触点 - A 重心 (生成時に固定)
            float rb[3] = { 0, 0, 0 };
            float depth = 0.0f;
            float massN = 0.0f;   // 法線方向の有効質量
            float lambdaN = 0.0f; // 蓄積法線インパルス (>= 0)
        };
        struct ContactConstraint {
            uint32_t ai = 0, bi = 0;
            // sub-05: 実際に当たった子形状の所有エンティティ (非複合なら ai/bi の本人と同じ)。
            // 形状単位インパルスの出力先を、ボディ対とは別に持たせるためだけの欄
            EntityID aShape;
            EntityID bShape;
            float nx = 0, ny = 1, nz = 0;
            float t1[3] = { 1, 0, 0 };
            float t2[3] = { 0, 0, 1 };
            float mu = 0.0f;
            // M59f2: 静止摩擦の上限と転がり抵抗。muS == mu / muRoll == 0 なら従来経路
            float muS = 0.0f;
            float muRoll = 0.0f;
            float rollAxis[3] = { 0, 0, 0 }; // 生成時の相対角速度の向き (蓄積のため固定)
            float rollRadius = 0.0f;
            float massRoll = 0.0f;
            float lambdaRoll = 0.0f;
            int count = 0;
            float cpx = 0, cpy = 0, cpz = 0; // 代表点 = マニフォールド重心 (M59e の出力)
            float raC[3] = { 0, 0, 0 };      // 重心の r (中央インパルスと摩擦の作用点)
            float rbC[3] = { 0, 0, 0 };
            float massNc = 0.0f;             // 重心での法線有効質量
            float massT1 = 0.0f, massT2 = 0.0f;
            float biasC = 0.0f;              // 反発の目標法線速度 (閾値適用済み)
            // M60d: 中央法線インパルスの下限。既定 0 = 押すだけ。粘着材料のときだけ -adhesion·h
            float lambdaNcMin = 0.0f;
            float lambdaNc = 0.0f;           // 蓄積: 中央法線
            float lambdaT1 = 0.0f, lambdaT2 = 0.0f; // 蓄積: 重心摩擦
            // M94t: Effector2D(Surface) の面との接触。摩擦が目指す接線の相対速度 (A - B、ワールド)。
            // surf が false の接触は従来の式 (目標 0) を通る
            bool surf = false;
            float surfV[3] = { 0.0f, 0.0f, 0.0f };
            ContactPoint pts[4];
        };
        std::vector<ContactConstraint> constraints;
        constraints.reserve(candidates.size());
        for (const uint64_t pairKey : candidates) {
            const uint32_t ai = static_cast<uint32_t>(pairKey >> 32);
            const uint32_t bi = static_cast<uint32_t>(pairKey & 0xFFFFFFFFu);
            Body& A = bodies[ai];
            Body& B = bodies[bi];
            if (A.invMass + B.invMass == 0.0f) {
                // ★眠っているペアは「解かないが報告はする」(M59h)。ここで落とすと CollisionSystem が
                //   OnCollisionExit を誤発火する。コストは最後のサブステップの 1 回だけ
                if ((A.sleeping || B.sleeping) && outContacts && sub == substeps - 1) {
                    // M60e: 複合は最初に当たった子形状を代表にする (報告は 1 ペア 1 件)
                    shapes::Manifold sm;
                    bool hit = false;
                    forEachShapePair(A, B, [&](const ShapePose& pa,
                                               const ShapePose& pb) {
                        if (hit) {
                            return;
                        }
                        shapes::Manifold t;
                        if (shapes::CollideManifold(pa, pb, t) && t.count > 0
                            && !(anyOneWay && RejectOneWayContact(A, B, pa, pb, t.ny))) {
                            sm = t;
                            hit = true;
                        }
                    });
                    if (hit) {
                        SolidContact sc;
                        sc.key = (static_cast<uint64_t>(A.entity.index) << 32) | B.entity.index;
                        sc.nx = sm.nx;
                        sc.ny = sm.ny;
                        sc.nz = sm.nz;
                        float cx = 0.0f, cy = 0.0f, cz = 0.0f;
                        for (int k = 0; k < sm.count; ++k) {
                            cx += sm.pts[k].px;
                            cy += sm.pts[k].py;
                            cz += sm.pts[k].pz;
                        }
                        const float inv = 1.0f / static_cast<float>(sm.count);
                        sc.px = cx * inv;
                        sc.py = cy * inv;
                        sc.pz = cz * inv;
                        sc.impulse = 0.0f; // 眠っている = この tick に交換した力積は無い
                        sleepContacts.push_back(sc);
                    }
                }
                continue; // 両方不動 (静的 / kinematic 同士 / 睡眠)
            }
            // M60e: 形状ペアごとに 1 本ずつ制約を作る (法線が形状ごとに違う。出力側で 1 ボディペア
            // 1 件へ統合する)。非複合ではこのラムダが 1 回だけ回る。
            // 当たった子形状のエンティティも拾う (幾何・反復順序は forEachShapePair と同一)
            forEachShapePairEntity(A, B,
                                   [&](const ShapePose& pa, EntityID ea, const ShapePose& pb,
                                       EntityID eb) {
            shapes::Manifold m;
            if (!shapes::CollideManifold(pa, pb, m)) {
                return;
            }
            if (anyOneWay && RejectOneWayContact(A, B, pa, pb, m.ny)) {
                return; // M94a: 一方通行の床が通す側の接触は作らない
            }
            ContactConstraint c;
            c.ai = ai;
            c.bi = bi;
            c.aShape = ea;
            c.bShape = eb;
            c.nx = m.nx;
            c.ny = m.ny;
            c.nz = m.nz;
            c.mu = std::sqrt(SolverCoefficient(A.friction, 100.0f)
                             * SolverCoefficient(B.friction, 100.0f));
            // M59f2: μs も同じ結合則 (材料未割当なら muS == mu で静止/動の分岐が消える)
            c.muS = std::sqrt(SolverCoefficient(A.frictionS, 100.0f)
                              * SolverCoefficient(B.frictionS, 100.0f));
            // ★転がり抵抗だけ max で結合する (片方の材料のヒステリシスで生まれる。
            //   sqrt(積) だと相手が 0 の瞬間に消える)
            c.muRoll = (std::max)(SolverCoefficient(A.roll, 10.0f),
                                  SolverCoefficient(B.roll, 10.0f));
            c.count = m.count;
            // 法線から接線基底を決定論的に作る (0.57735 = 1/sqrt(3): 最も長い成分を避けて桁落ちを防ぐ)。
            // ★接線は生成時に固定する (蓄積するには方向が反復をまたいで動いてはいけない)
            {
                float ax, ay, az;
                if (std::fabs(c.nx) >= 0.57735f) {
                    ax = c.ny; ay = -c.nx; az = 0.0f;
                } else {
                    ax = 0.0f; ay = c.nz; az = -c.ny;
                }
                const float al = std::sqrt(ax * ax + ay * ay + az * az);
                if (al > 1e-8f) {
                    c.t1[0] = ax / al; c.t1[1] = ay / al; c.t1[2] = az / al;
                }
                Cross(c.nx, c.ny, c.nz, c.t1[0], c.t1[1], c.t1[2], c.t2[0], c.t2[1], c.t2[2]);
            }
            // M94t: 面 (Surface) と plane2D の動的剛体の接触。面の速度を接触面へ射影して目標にする。
            // ソルバが測る相対速度は ボディ速度の A - B (面そのものの速度は含まない) なので、
            // 面が A なら相手が面と同じ速さになる相対速度は −sv、面が B なら +sv
            if (anySurface && A.surface != B.surface) {
                const Body& belt = A.surface ? A : B;
                const Body& mover = A.surface ? B : A;
                if (mover.plane2D) {
                    const float dn = belt.surfaceVel[0] * c.nx + belt.surfaceVel[1] * c.ny
                                   + belt.surfaceVel[2] * c.nz;
                    const float sign = A.surface ? -1.0f : 1.0f;
                    c.surf = true;
                    c.surfV[0] = sign * (belt.surfaceVel[0] - dn * c.nx);
                    c.surfV[1] = sign * (belt.surfaceVel[1] - dn * c.ny);
                    c.surfV[2] = sign * (belt.surfaceVel[2] - dn * c.nz);
                }
            }
            const float e = (std::min)(SolverCoefficient(A.restitution, 1.0f),
                                       SolverCoefficient(B.restitution, 1.0f));
            // ---- 粘着 (M60d): 法線インパルスの下限を負まで開ける ----
            // 結合則は min (弱いほうが勝つ)。★分岐ゲートで書く (常に -adh*h を代入すると
            //   adh==0 でも -0.0f が生まれ、クランプ結果の符号ゼロが変わりうる)
            const float adh = (A.adhesion < B.adhesion) ? A.adhesion : B.adhesion;
            if (adh > 0.0f) {
                // λ は力積なので刻みを掛ける。★下限を開けるのは中央法線インパルスだけ
                //   (点ごとに負を許すと、粘着で吊った物体が点の取り方しだいで回り出す)
                c.lambdaNcMin = -adh * h;
            }
            const float invCount = 1.0f / static_cast<float>(m.count);
            for (int k = 0; k < m.count; ++k) {
                ContactPoint& p = c.pts[k];
                // M59f1: 腕は質量中心から (com* は hasCom が false なら +0.0f 固定 = ビット同一)
                p.ra[0] = m.pts[k].px - A.pose.px - A.comx;
                p.ra[1] = m.pts[k].py - A.pose.py - A.comy;
                p.ra[2] = m.pts[k].pz - A.pose.pz - A.comz;
                p.rb[0] = m.pts[k].px - B.pose.px - B.comx;
                p.rb[1] = m.pts[k].py - B.pose.py - B.comy;
                p.rb[2] = m.pts[k].pz - B.pose.pz - B.comz;
                p.depth = m.pts[k].depth;
                c.cpx += m.pts[k].px * invCount;
                c.cpy += m.pts[k].py * invCount;
                c.cpz += m.pts[k].pz * invCount;
                const float kn = EffectiveMassInv(A, p.ra[0], p.ra[1], p.ra[2], c.nx, c.ny, c.nz)
                               + EffectiveMassInv(B, p.rb[0], p.rb[1], p.rb[2], c.nx, c.ny, c.nz);
                p.massN = (kn > 0.0f) ? 1.0f / kn : 0.0f;
            }
            c.raC[0] = c.cpx - A.pose.px - A.comx;
            c.raC[1] = c.cpy - A.pose.py - A.comy;
            c.raC[2] = c.cpz - A.pose.pz - A.comz;
            c.rbC[0] = c.cpx - B.pose.px - B.comx;
            c.rbC[1] = c.cpy - B.pose.py - B.comy;
            c.rbC[2] = c.cpz - B.pose.pz - B.comz;
            {
                const float kn = EffectiveMassInv(A, c.raC[0], c.raC[1], c.raC[2], c.nx, c.ny, c.nz)
                               + EffectiveMassInv(B, c.rbC[0], c.rbC[1], c.rbC[2], c.nx, c.ny, c.nz);
                c.massNc = (kn > 0.0f) ? 1.0f / kn : 0.0f;
                const float kt1 = EffectiveMassInv(A, c.raC[0], c.raC[1], c.raC[2], c.t1[0], c.t1[1],
                                                   c.t1[2])
                                + EffectiveMassInv(B, c.rbC[0], c.rbC[1], c.rbC[2], c.t1[0], c.t1[1],
                                                   c.t1[2]);
                c.massT1 = (kt1 > 0.0f) ? 1.0f / kt1 : 0.0f;
                const float kt2 = EffectiveMassInv(A, c.raC[0], c.raC[1], c.raC[2], c.t2[0], c.t2[1],
                                                   c.t2[2])
                                + EffectiveMassInv(B, c.rbC[0], c.rbC[1], c.rbC[2], c.t2[0], c.t2[1],
                                                   c.t2[2]);
                c.massT2 = (kt2 > 0.0f) ? 1.0f / kt2 : 0.0f;
            }
            // ---- 転がり抵抗の軸と有効慣性 (M59f2) ----
            // ★軸は生成時の相対角速度の向きで固定する (蓄積インパルスは回る軸を追いかけられない)。
            //   転がっていない (ω_rel ≈ 0) 接触は無効化する
            if (c.muRoll > 0.0f) {
                const float wrx = A.wx - B.wx;
                const float wry = A.wy - B.wy;
                const float wrz = A.wz - B.wz;
                const float wl2 = wrx * wrx + wry * wry + wrz * wrz;
                if (wl2 > 1e-12f) {
                    const float winv = 1.0f / std::sqrt(wl2);
                    c.rollAxis[0] = wrx * winv;
                    c.rollAxis[1] = wry * winv;
                    c.rollAxis[2] = wrz * winv;
                    float iax, iay, iaz, ibx, iby, ibz;
                    MulInvI(A.invI, c.rollAxis[0], c.rollAxis[1], c.rollAxis[2], iax, iay, iaz);
                    MulInvI(B.invI, c.rollAxis[0], c.rollAxis[1], c.rollAxis[2], ibx, iby, ibz);
                    const float kr = c.rollAxis[0] * (iax + ibx) + c.rollAxis[1] * (iay + iby)
                                   + c.rollAxis[2] * (iaz + ibz);
                    c.massRoll = (kr > 0.0f) ? 1.0f / kr : 0.0f;
                    // 転がり半径 = 接触点までの腕の長い側 (τ = Crr N R の R)
                    const float ra = std::sqrt(c.raC[0] * c.raC[0] + c.raC[1] * c.raC[1]
                                               + c.raC[2] * c.raC[2]);
                    const float rbl = std::sqrt(c.rbC[0] * c.rbC[0] + c.rbC[1] * c.rbC[1]
                                                + c.rbC[2] * c.rbC[2]);
                    c.rollRadius = (ra > rbl) ? ra : rbl;
                } else {
                    c.muRoll = 0.0f; // 回っていない = 転がり抵抗は定義できない
                }
            }
            // ★反発のバイアスは生成時の接近速度から 1 回だけ決める (反復ごとに測り直すと二重に効く)
            {
                float wax, way, waz, wbx, wby, wbz;
                Cross(A.wx, A.wy, A.wz, c.raC[0], c.raC[1], c.raC[2], wax, way, waz);
                Cross(B.wx, B.wy, B.wz, c.rbC[0], c.rbC[1], c.rbC[2], wbx, wby, wbz);
                const float rvx = (A.vx + wax) - (B.vx + wbx);
                const float rvy = (A.vy + way) - (B.vy + wby);
                const float rvz = (A.vz + waz) - (B.vz + wbz);
                const float vn = rvx * c.nx + rvy * c.ny + rvz * c.nz;
                // 低速接触は e=0 扱い (micro-bounce 除去 = 静止安定の柱)
                if (vn < 0.0f && -vn >= restitutionVelThreshold) {
                    c.biasC = -e * vn;
                }
            }
            constraints.push_back(c);
            });
        }

        profScope.emplace("phys.solve");
        // ---- 接触解決 (固定反復・生成順 = 候補ペアの (小,大) 昇順 = 決定論) ----
        // 3 段構成。各段が蓄積量 lambda を持ちクランプする:
        //   1. 重心での中央法線インパルス (反発込み) — 並進を全質量で 1 発。lambda >= 0
        //   2. 点毎 Jacobi 法線インパルス (同一速度から一括計算) — 回転の不均衡だけ。
        //      対称接触では自動的にゼロになる = スタックが歩かない
        //   3. 重心でのクーロン摩擦 (固定接線 2 方向)。上限はその時点の蓄積法線インパルス合計
        for (int iter = 0; iter < kSolverIterations; ++iter) {
            // ---- 関節 → 接触 の順 (貫通のほうが目に見えるので接触を最後に置く) ----
            for (ConstraintBlock& blk : jointBlocks) {
                SolveConstraintBlock(
                    blk, (blk.ai >= 0) ? bodies[static_cast<size_t>(blk.ai)] : worldAnchorBody,
                    (blk.bi >= 0) ? bodies[static_cast<size_t>(blk.bi)] : worldAnchorBody);
            }
            for (ContactConstraint& c : constraints) {
                Body& A = bodies[c.ai];
                Body& B = bodies[c.bi];
                auto relVelAt = [&](const float rA[3], const float rB[3], float& rvx, float& rvy,
                                    float& rvz) {
                    float wax, way, waz, wbx, wby, wbz;
                    Cross(A.wx, A.wy, A.wz, rA[0], rA[1], rA[2], wax, way, waz);
                    Cross(B.wx, B.wy, B.wz, rB[0], rB[1], rB[2], wbx, wby, wbz);
                    rvx = (A.vx + wax) - (B.vx + wbx);
                    rvy = (A.vy + way) - (B.vy + wby);
                    rvz = (A.vz + waz) - (B.vz + wbz);
                };
                // ---- 1. 中央法線インパルス ----
                if (c.massNc > 0.0f) {
                    float rvx, rvy, rvz;
                    relVelAt(c.raC, c.rbC, rvx, rvy, rvz);
                    const float vn = rvx * c.nx + rvy * c.ny + rvz * c.nz;
                    float dl = -(vn - c.biasC) * c.massNc;
                    const float old = c.lambdaNc;
                    float now = old + dl;
                    if (now < c.lambdaNcMin) {
                        // 接触は押すだけ。粘着材料のときだけ下限が負になり、そのぶん引っ張れる (M60d)
                        now = c.lambdaNcMin;
                    }
                    dl = now - old;
                    c.lambdaNc = now;
                    if (dl != 0.0f) {
                        ApplyImpulse(A, c.raC[0], c.raC[1], c.raC[2], c.nx * dl, c.ny * dl, c.nz * dl,
                                     1.0f);
                        ApplyImpulse(B, c.rbC[0], c.rbC[1], c.rbC[2], c.nx * dl, c.ny * dl, c.nz * dl,
                                     -1.0f);
                    }
                }
                // ---- 2. 点毎 法線インパルス (反発なし。回転の不均衡だけを担当) ----
                // ★1/count に緩和しない (蓄積インパルスでは収束の律速になり 2 段タワーも静定しない)。
                // ★一括適用 (Jacobi) は維持する (点を順に適用すると走査順の非対称がトルクとして残り、
                //   対称なスタックが歩き出す)
                float totalJn = c.lambdaNc;
                if (c.count > 1) {
                    float dls[4] = {};
                    for (int k = 0; k < c.count; ++k) { // 同一速度から一括計算 = Jacobi
                        ContactPoint& p = c.pts[k];
                        if (p.massN <= 0.0f) {
                            continue;
                        }
                        float rvx, rvy, rvz;
                        relVelAt(p.ra, p.rb, rvx, rvy, rvz);
                        const float vn = rvx * c.nx + rvy * c.ny + rvz * c.nz;
                        float dl = -vn * p.massN;
                        const float old = p.lambdaN;
                        float now = old + dl;
                        if (now < 0.0f) {
                            now = 0.0f;
                        }
                        dls[k] = now - old;
                        p.lambdaN = now;
                    }
                    for (int k = 0; k < c.count; ++k) { // まとめて適用
                        if (dls[k] != 0.0f) {
                            const ContactPoint& p = c.pts[k];
                            ApplyImpulse(A, p.ra[0], p.ra[1], p.ra[2], c.nx * dls[k], c.ny * dls[k],
                                         c.nz * dls[k], 1.0f);
                            ApplyImpulse(B, p.rb[0], p.rb[1], p.rb[2], c.nx * dls[k], c.ny * dls[k],
                                         c.nz * dls[k], -1.0f);
                        }
                    }
                }
                for (int k = 0; k < c.count; ++k) {
                    totalJn += c.pts[k].lambdaN;
                }
                // ---- 3. 重心でのクーロン摩擦 (固定接線 2 方向、蓄積してクランプ) ----
                if (totalJn > 0.0f) {
                    // 静止/動摩擦の分離 (M59f2): μs の枠で止められなければ「滑っている」として μd へ落とす
                    // (μs == μd なら 1 本のクランプに畳まれる)
                    const float maxF = c.mu * totalJn;
                    const float maxS = c.muS * totalJn;
                    for (int ti = 0; ti < 2; ++ti) {
                        const float* d = (ti == 0) ? c.t1 : c.t2;
                        const float mass = (ti == 0) ? c.massT1 : c.massT2;
                        float& acc = (ti == 0) ? c.lambdaT1 : c.lambdaT2;
                        if (mass <= 0.0f) {
                            continue;
                        }
                        float rvx, rvy, rvz;
                        relVelAt(c.raC, c.rbC, rvx, rvy, rvz);
                        const float vt = rvx * d[0] + rvy * d[1] + rvz * d[2];
                        // 面の接触は接線の目標速度との差を消す (M94t)。それ以外は従来式のまま (目標 0)
                        float dl = c.surf ? -(vt - (c.surfV[0] * d[0] + c.surfV[1] * d[1] + c.surfV[2] * d[2])) * mass
                                          : -vt * mass;
                        const float old = acc;
                        float now = old + dl;
                        // 枠は既定で μs。超えたら滑走に転じたので μd の枠を採る
                        float lim = maxS;
                        if (now > lim || now < -lim) {
                            lim = maxF;
                        }
                        if (now > lim) {
                            now = lim;
                        } else if (now < -lim) {
                            now = -lim;
                        }
                        dl = now - old;
                        acc = now;
                        if (dl != 0.0f) {
                            ApplyImpulse(A, c.raC[0], c.raC[1], c.raC[2], d[0] * dl, d[1] * dl,
                                         d[2] * dl, 1.0f);
                            ApplyImpulse(B, c.rbC[0], c.rbC[1], c.rbC[2], d[0] * dl, d[1] * dl,
                                         d[2] * dl, -1.0f);
                        }
                    }
                    // ---- 4. 転がり抵抗 (M59f2): 固定軸まわりの純粋な角インパルス ----
                    // 上限は Crr · ΣJn · R。並進には効かない (回転だけが枯れて止まる = スリープの前提)
                    if (c.muRoll > 0.0f && c.massRoll > 0.0f) {
                        const float wn = (A.wx - B.wx) * c.rollAxis[0]
                                       + (A.wy - B.wy) * c.rollAxis[1]
                                       + (A.wz - B.wz) * c.rollAxis[2];
                        float dl = -wn * c.massRoll;
                        const float old = c.lambdaRoll;
                        float now = old + dl;
                        const float lim = c.muRoll * totalJn * c.rollRadius;
                        if (now > lim) {
                            now = lim;
                        } else if (now < -lim) {
                            now = -lim;
                        }
                        dl = now - old;
                        c.lambdaRoll = now;
                        if (dl != 0.0f) {
                            float ax, ay, az;
                            MulInvI(A.invI, c.rollAxis[0] * dl, c.rollAxis[1] * dl,
                                    c.rollAxis[2] * dl, ax, ay, az);
                            A.wx += ax;
                            A.wy += ay;
                            A.wz += az;
                            MulInvI(B.invI, c.rollAxis[0] * dl, c.rollAxis[1] * dl,
                                    c.rollAxis[2] * dl, ax, ay, az);
                            B.wx -= ax;
                            B.wy -= ay;
                            B.wz -= az;
                        }
                    }
                }
            }
        }

        // ---- 平面拘束 B (M94a): 速度ソルバの直後・位置補正の前に面外の速度を落とす ----
        // 位置補正は速度を見ないが、CCD と下の位置積分が b.v* を読むので、ここで厳密に 0 にする。
        // 代入であって演算ではない (-0.0f 化けを起こさない)。OFF のボディは何も通らない
        if (anyPlane2D) {
            for (Body& b : bodies) {
                if (b.plane2D && b.invMass != 0.0f) {
                    b.vz = 0.0f;
                    b.wx = 0.0f;
                    b.wy = 0.0f;
                }
            }
        }

        // ---- 破断の集計 (M60d): このサブステップで関節が受け止めた力積を足す ----
        // ★反復ループの外で 1 回だけ読む (λ は蓄積量。中で読むと収束前の途中経過まで足してしまう)
        if (!breakImpulse.empty()) {
            for (const ConstraintBlock& blk : jointBlocks) {
                if (blk.breakJoint < 0) {
                    continue; // モータ行 (駆動であって反力ではない)
                }
                const size_t base = static_cast<size_t>(blk.breakJoint) * 6
                                  + (blk.angular ? 3u : 0u);
                for (int i = 0; i < blk.count; ++i) {
                    breakImpulse[base + 0] += blk.d[i][0] * blk.lambda[i];
                    breakImpulse[base + 1] += blk.d[i][1] * blk.lambda[i];
                    breakImpulse[base + 2] += blk.d[i][2] * blk.lambda[i];
                }
            }
        }

        // ---- 位置補正 (M59g1): 速度ソルバから切り離した別パス ----
        // ★速度を解いている最中に姿勢を動かさない (生成時に固定した接触点・有効質量・法線と食い違う)。
        // 押し出しはその場の真の貫通量が要るので、ここでだけ CollideManifold を呼び直す。回転補正はしない
        for (int pass = 0; pass < kPositionIterations; ++pass) {
            // ---- 関節の位置補正 (M60a)。接触より先 (速度ソルバと同順) ----
            // アンカーのずれを質量比で分けて並進だけで詰める (ボールジョイントはこれで厳密に 0 になる =
            // 速度行に Baumgarte の bias を入れずに済む)
            for (const JointLink& l : jointLinks) {
                const int32_t type = l.jc->type;
                float qa[4], qb[4];
                jointQuats(l, qa, qb);
                float ax[3] = { 0.0f, 1.0f, 0.0f };
                const bool hasAxis = JointAxisWorld(qa, *l.jc, ax);
                // ---- (1) 姿勢のずれ (M60b)。並進より先に回す (回すとアンカーが動くため) ----
                // 速度拘束だけでは軸のずれが積分誤差として累積するので、姿勢そのものを回して戻す
                if (type == jointtype::kHinge || type == jointtype::kFixed || type == jointtype::kSlider) {
                    float e[3];
                    JointOrientationError(qa, qb, *l.jc, e);
                    if (type == jointtype::kHinge && hasAxis) {
                        // ヒンジは軸まわりの回転が自由 → 軸成分を落として直交成分だけ直す
                        const float d = e[0] * ax[0] + e[1] * ax[1] + e[2] * ax[2];
                        e[0] -= d * ax[0];
                        e[1] -= d * ax[1];
                        e[2] -= d * ax[2];
                    }
                    // A を +e 側へ、B を -e 側へ寄せると 0 になる
                    applyJointAngular(l, e[0], e[1], e[2]);
                }
                // ---- (1b) リミットのはみ出しを姿勢で戻す (M60c) ----
                // ★速度行だけでは範囲外で静止した関節が永久に戻らない (cdot が 0 なら λ が立たない)。
                // 戻す量は 2·sin(はみ出し/2) (swing は sin(はみ出し))。常に過小評価なので行き過ぎない
                if (l.limitOn && hasAxis) {
                    if (type == jointtype::kHinge || type == jointtype::kCone) {
                        float qe[4];
                        JointRelativeQuat(qa, qb, *l.jc, qe);
                        float sh, ch;
                        if (JointTwistHalf(qe, ax, sh, ch)) {
                            float over = 0.0f, under = 0.0f;
                            TwistLimitError(l, sh, ch, over, under);
                            float corr = 0.0f; // 関節角をこれだけ動かしたい (符号つき)
                            if (over > 0.0f) {
                                corr = -2.0f * over;
                            } else if (under > 0.0f) {
                                corr = 2.0f * under;
                            }
                            if (corr != 0.0f) {
                                // 関節角は「owner が軸まわりに回った量」= B から見れば逆符号。
                                // applyJointAngular は B 基準なので corr をそのまま軸に乗せる
                                applyJointAngular(l, corr * ax[0], corr * ax[1], corr * ax[2]);
                            }
                        }
                    }
                    if (type == jointtype::kCone) {
                        float axB[3];
                        float dot = 0.0f, nx = 0.0f, ny = 0.0f, nz = 0.0f, nl = 0.0f;
                        if (JointConeAxisB(qb, *l.jc, axB) && SwingLimitAxis(l, ax, axB, dot, nx, ny, nz, nl)) {
                            // sin(θ−L) = sinθ·cosL − cosθ·sinL (nl = sinθ, dot = cosθ)
                            const float sd = nl * l.cosSwing - dot * l.sinSwing;
                            if (sd > 0.0f) {
                                const float s = sd / nl;
                                applyJointAngular(l, nx * s, ny * s, nz * s);
                            }
                        }
                    }
                }
                // ---- (2) アンカーのずれ (並進のみ) ----
                const float invA = (l.ai >= 0) ? bodies[static_cast<size_t>(l.ai)].invMass : 0.0f;
                const float invB = (l.bi >= 0) ? bodies[static_cast<size_t>(l.bi)].invMass : 0.0f;
                const float tim = invA + invB;
                if (tim == 0.0f) {
                    continue;
                }
                float pax, pay, paz, pbx, pby, pbz;
                jointAnchorsWorld(l, pax, pay, paz, pbx, pby, pbz);
                float ex = pbx - pax;
                float ey = pby - pay;
                float ez = pbz - paz;
                if (type == jointtype::kSlider && hasAxis) {
                    // Slider は軸方向のずれを「ずれ」とみなさない (そこが可動域)
                    const float d = ex * ax[0] + ey * ax[1] + ez * ax[2];
                    ex -= d * ax[0];
                    ey -= d * ax[1];
                    ez -= d * ax[2];
                }
                if (invA > 0.0f) {
                    Body& A = bodies[static_cast<size_t>(l.ai)];
                    const float s = invA / tim;
                    A.pose.px += ex * s;
                    A.pose.py += ey * s;
                    A.pose.pz += ez * s;
                }
                if (invB > 0.0f) {
                    Body& B = bodies[static_cast<size_t>(l.bi)];
                    const float s = invB / tim;
                    B.pose.px -= ex * s;
                    B.pose.py -= ey * s;
                    B.pose.pz -= ez * s;
                }
                // ---- (2b) スライダの変位リミット (M60c): 軸方向のはみ出しを並進で戻す ----
                // (2) が動かしたのは軸に直交する成分だけなので、u は上のアンカーからそのまま測ってよい
                if (l.limitOn && hasAxis && type == jointtype::kSlider) {
                    const float u = SliderDisplacement(pax, pay, paz, pbx, pby, pbz, ax);
                    float corr = 0.0f;
                    if (u > l.jc->limitMax) {
                        corr = l.jc->limitMax - u;
                    } else if (u < l.jc->limitMin) {
                        corr = l.jc->limitMin - u;
                    }
                    if (corr != 0.0f) {
                        if (invA > 0.0f) {
                            Body& A = bodies[static_cast<size_t>(l.ai)];
                            const float s = corr * invA / tim;
                            A.pose.px += ax[0] * s;
                            A.pose.py += ax[1] * s;
                            A.pose.pz += ax[2] * s;
                        }
                        if (invB > 0.0f) {
                            Body& B = bodies[static_cast<size_t>(l.bi)];
                            const float s = corr * invB / tim;
                            B.pose.px -= ax[0] * s;
                            B.pose.py -= ax[1] * s;
                            B.pose.pz -= ax[2] * s;
                        }
                    }
                }
            }
            for (const uint64_t pairKey : candidates) {
                Body& A = bodies[static_cast<size_t>(pairKey >> 32)];
                Body& B = bodies[static_cast<size_t>(pairKey & 0xFFFFFFFFu)];
                const float tim = A.invMass + B.invMass;
                if (tim == 0.0f) {
                    continue;
                }
                // M60e: 複合は形状ペアごとに押し出す。★押した結果が次の測定に反映されること (translateBody)
                forEachShapePair(A, B, [&](const ShapePose& pa,
                                           const ShapePose& pb) {
                shapes::Manifold m;
                if (!shapes::CollideManifold(pa, pb, m)) {
                    return;
                }
                if (anyOneWay && RejectOneWayContact(A, B, pa, pb, m.ny)) {
                    return; // M94a: 位置補正も一方通行の床が通す側は押し出さない
                }
                float maxDepth = 0.0f;
                for (int k = 0; k < m.count; ++k) {
                    if (m.pts[k].depth > maxDepth) {
                        maxDepth = m.pts[k].depth;
                    }
                }
                const float corr = std::max(maxDepth - kPenetrationSlop, 0.0f);
                const float ci = corr * A.invMass / tim;
                const float cj = corr * B.invMass / tim;
                translateBody(A, m.nx * ci, m.ny * ci, m.nz * ci);
                translateBody(B, -m.nx * cj, -m.ny * cj, -m.nz * cj);
                });
            }
        }

        // ---- XPBD 変形体: 拘束射影 → 速度確定 (M60'c)。剛体ソルバ/位置補正の後 ----
        // M60'd: アタッチの連成行をここで混ぜる。規約の正本は XpbdSolver.h の AttachContext。
        // ★アンカーはこのサブステップの位置積分後を先取りした予測姿勢で組む (予測式は位置積分とミラー。
        //   CCD の差し替えは見ない)。★補正は速度へだけ返す (姿勢へも書くと二重適用)
        if (xpbd && !xpbd->Pools().empty()) {
            // ---- 世界の形状を並べる (M60'e、片方向の衝突)。剛体は不動として見る ----
            // 位置補正の後・位置積分の前の pose = 剛体どうしの接触が解けた姿勢。
            // 並びは bodies (entity.index 昇順) × forEachShape の順 = 明示キーの固定順。
            // 粒子はレイヤー 0・全マスク扱い (Collider の既定と同じ) で CanCollide を通す
            xpbdShapes.clear();
            for (const Body& b : bodies) {
                if (!b.solid || !shapes::CanCollide(0, 0xFFFFFFFFu, b.layer, b.mask)) {
                    continue;
                }
                const float muK = SolverCoefficient(b.friction, 100.0f);
                const float muS = SolverCoefficient(b.frictionS, 100.0f);
                forEachShape(b, [&](const ShapePose& sp) {
                    xpbd::WorldShape ws;
                    ws.pose = sp;
                    shapes::ComputeAabb(sp, ws.minX, ws.minY, ws.minZ, ws.maxX, ws.maxY, ws.maxZ);
                    ws.muS = muS;
                    ws.muK = muK;
                    ws.entity = b.entity;
                    xpbdShapes.push_back(ws);
                });
            }
            std::vector<XpbdBackend::Pool>& pools = xpbd->PoolsForSnapshot();
            for (size_t k = 0; k < pools.size(); ++k) {
                const RopeComponent* rope = xpbdParams[k];
                const float compliance = rope != nullptr ? rope->compliance : 0.0f;
                const int32_t bi = xpbdAttachBody.empty() ? -1 : xpbdAttachBody[k];
                const bool attached = bi >= 0 && pools[k].attachValid != 0;
                xpbd::CollectContacts(pools[k], rope != nullptr ? rope->radius : 0.0f, xpbdShapes,
                                      pools[k].owner,
                                      attached ? bodies[static_cast<size_t>(bi)].entity
                                               : kNullEntity,
                                      xpbdContacts);
                if (!attached) {
                    xpbd::Solve(pools[k], compliance, h, xpbdLambda, nullptr, &xpbdContacts);
                    continue;
                }
                XpbdBackend::Pool& pool = pools[k];
                Body& b = bodies[static_cast<size_t>(bi)];
                const size_t last = pool.px.size() - 1;
                // 予測 COM と予測姿勢 (不動 = invMass 0 は現在姿勢のまま。眠りもここに落ちる)
                float comX = b.pose.px, comY = b.pose.py, comZ = b.pose.pz;
                if (b.hasCom) {
                    comX += b.comx;
                    comY += b.comy;
                    comZ += b.comz;
                }
                float qx = b.qx, qy = b.qy, qz = b.qz, qw = b.qw;
                if (b.invMass > 0.0f) {
                    comX += b.vx * h;
                    comY += b.vy * h;
                    comZ += b.vz * h;
                    if (!b.freezeRot) {
                        // 位置積分と同じ 1 本で先取りする (ビット一致)
                        IntegrateQuatNormalized(b.wx * 0.5f * h, b.wy * 0.5f * h, b.wz * 0.5f * h, qx, qy,
                                                qz, qw);
                    }
                }
                xpbd::AttachContext ctx;
                ctx.particle = static_cast<uint32_t>(last);
                QuatRotate(qx, qy, qz, qw, pool.attachLx, pool.attachLy, pool.attachLz, ctx.rx,
                           ctx.ry, ctx.rz);
                ctx.ax = comX + ctx.rx;
                ctx.ay = comY + ctx.ry;
                ctx.az = comZ + ctx.rz;
                // 眠り中は invMass 0 (+ invI は下でゲート) = アタッチは静的ピンとして安定。
                // ★invI は眠り中に古い値が残っている可能性があるので invMass でゲートする
                ctx.invMass = b.invMass;
                if (b.invMass > 0.0f && !b.freezeRot) {
                    for (int row = 0; row < 3; ++row) {
                        for (int col = 0; col < 3; ++col) {
                            ctx.invI[row][col] = b.invI[row][col];
                        }
                    }
                }
                xpbd::Solve(pool, compliance, h, xpbdLambda, &ctx, &xpbdContacts);
                // ---- 起床 (M60'd): 眠った剛体はロープに引かれたら起こす ----
                // 信号はアタッチ行が実際に適用した補正の総和 (kXpbdAttachWakeSlop)。効くのは次のサブステップから
                if (b.sleeping && ctx.outAbsCorr > kXpbdAttachWakeSlop) {
                    wakeBody(b);
                }
                if (b.invMass > 0.0f && b.rb != nullptr) {
                    const float invH = 1.0f / h;
                    b.vx += ctx.outDx * invH;
                    b.vy += ctx.outDy * invH;
                    b.vz += ctx.outDz * invH;
                    if (!b.freezeRot) {
                        b.wx += ctx.outTx * invH;
                        b.wy += ctx.outTy * invH;
                        b.wz += ctx.outTz * invH;
                    }
                }
            }
        }

        // ---- CCD (M59j): 位置積分の直前に掃引して、最初に触れる位置で止める ----
        // 置き場は「位置補正の後・位置積分の前」(最終ポーズが確定し、まだ誰も前進していない地点)。
        // ★位置積分ループの中で 1 体ずつやらない (相手のポーズが積分済み/未で混ざり、走査順が結果に載る)。
        // 相手は不動として扱う (掃引でも応答でも)。
        // ★接触イベントも報告する (跳ね返った弾は貫通を作らないので、出さないと OnCollisionEnter が飛ばない)
        std::vector<SolidContact> ccdContacts;
        std::vector<ShapeImpulse> ccdShapeImpulses; // sub-05: 同上の形状単位版
        if (anyCcd) {
            for (Body& b : bodies) {
                b.ccdClamped = false;
            }
            const size_t bn = bodies.size();
            for (size_t i = 0; i < bn; ++i) {
                Body& A = bodies[i];
                if (!A.rb || !A.rb->ccd || !A.solid || A.invMass == 0.0f || A.sleeping) {
                    continue;
                }
                const float mvx = A.vx * h, mvy = A.vy * h, mvz = A.vz * h;
                const float mv = std::sqrt(mvx * mvx + mvy * mvy + mvz * mvz);
                // M60e の複合コライダーでは親自身の形状しか掃かない (v1 の制限。親に形状が無ければ R==0)
                const float R = CcdBoundingRadius(A.pose);
                if (R <= 0.0f || mv <= kCcdMotionRatio * R) {
                    continue; // 起動しきい値 (kCcdMotionRatio)
                }
                const float invMv = 1.0f / mv;
                const float dx = mvx * invMv, dy = mvy * invMv, dz = mvz * invMv;
                // 掃引した外接球が占める領域の AABB (保守的 = 結果を変えない枝刈り)
                const ShapePose sweepPose = BodyCollisionPose(A);
                const float ex = sweepPose.px + mvx, ey = sweepPose.py + mvy, ez = sweepPose.pz + mvz;
                const float sMinX = ((sweepPose.px < ex) ? sweepPose.px : ex) - R;
                const float sMaxX = ((sweepPose.px > ex) ? sweepPose.px : ex) + R;
                const float sMinY = ((sweepPose.py < ey) ? sweepPose.py : ey) - R;
                const float sMaxY = ((sweepPose.py > ey) ? sweepPose.py : ey) + R;
                const float sMinZ = ((sweepPose.pz < ez) ? sweepPose.pz : ez) - R;
                const float sMaxZ = ((sweepPose.pz > ez) ? sweepPose.pz : ez) + R;
                float bestT = mv;
                bool hit = false;
                size_t hitJ = 0;
                float hnx = 0, hny = 0, hnz = 0, hpx = 0, hpy = 0, hpz = 0;
                for (size_t j = 0; j < bn; ++j) {
                    if (j == i) {
                        continue;
                    }
                    const Body& B = bodies[j];
                    if (!B.solid || !shapes::CanCollide(A.layer, A.mask, B.layer, B.mask)) {
                        continue;
                    }
                    // M60j: ブロードフェーズで外したペアは掃引でも外す (同じ表を引く)
                    if (!jointNoCollide.empty()) {
                        const uint64_t lo = (i < j) ? i : j;
                        const uint64_t hi = (i < j) ? j : i;
                        if (std::binary_search(jointNoCollide.begin(), jointNoCollide.end(),
                                               (lo << 32) | hi)) {
                            continue;
                        }
                    }
                    float tminX, tminY, tminZ, tmaxX, tmaxY, tmaxZ;
                    shapes::ComputeAabb(BodyCollisionPose(B), tminX, tminY, tminZ, tmaxX, tmaxY, tmaxZ);
                    if (tmaxX < sMinX || tminX > sMaxX || tmaxY < sMinY || tminY > sMaxY
                        || tmaxZ < sMinZ || tminZ > sMaxZ) {
                        continue;
                    }
                    float t, nx, ny, nz, cpx, cpy, cpz;
                    if (!CcdSweepTarget(BodyCollisionPose(B), sweepPose.px, sweepPose.py, sweepPose.pz, dx, dy, dz, R,
                                        bestT, t, nx, ny, nz, cpx, cpy, cpz)) {
                        continue;
                    }
                    if (anyOneWay && RejectOneWayContact(A, B, sweepPose, BodyCollisionPose(B), ny)) {
                        continue; // M94a: 一方通行の床が通す側では掃引でも止めない
                    }
                    if (t >= bestT) {
                        continue; // 厳密 < = 同距離は低 index が勝つ (決定論)
                    }
                    bestT = t;
                    hit = true;
                    hitJ = j;
                    hnx = nx; hny = ny; hnz = nz;
                    hpx = cpx; hpy = cpy; hpz = cpz;
                }
                if (!hit) {
                    continue;
                }
                const float ccx = A.pose.px + dx * bestT + A.comx;
                const float ccy = A.pose.py + dy * bestT + A.comy;
                const float ccz = A.pose.pz + dz * bestT + A.comz;
                const float rx = hpx - ccx, ry = hpy - ccy, rz = hpz - ccz;
                float pvx, pvy, pvz;
                Cross(A.wx, A.wy, A.wz, rx, ry, rz, pvx, pvy, pvz);
                pvx += A.vx; pvy += A.vy; pvz += A.vz;
                const float vn = pvx * hnx + pvy * hny + pvz * hnz; // 法線は相手→A 向き
                // ★掃引が当たっても、法線方向の進みが小さいなら止めない (面に沿って高速で滑るボディが
                //   TOI≈0 で凍る)。しきい値は起動ゲートと同じ kCcdMotionRatio * R
                if (vn >= 0.0f || -vn * h <= kCcdMotionRatio * R) {
                    continue; // 離れつつある / かすっているだけ = 離散ソルバの担当
                }
                // 1) このサブステップの移動量を TOI まで詰める (skin ぶん手前で止める)
                float travel = bestT - kCcdSkin;
                if (travel < 0.0f) {
                    travel = 0.0f;
                }
                A.ccdClamped = true;
                A.ccdDx = dx * travel;
                A.ccdDy = dy * travel;
                A.ccdDz = dz * travel;
                // 2) 法線インパルスを 1 発。★止めるだけにしない (速度が残ると毎サブステップ同じ TOI で
                //    止められ、壁の手前で永久に浮く)
                const Body& B = bodies[hitJ];
                float rest = (std::min)(SolverCoefficient(A.restitution, 1.0f),
                                         SolverCoefficient(B.restitution, 1.0f));
                if (vn > -restitutionVelThreshold) {
                    rest = 0.0f; // 通常ソルバと同じ micro-bounce 除去の規約
                }
                const float km = EffectiveMassInv(A, rx, ry, rz, hnx, hny, hnz);
                if (km <= 0.0f) {
                    continue;
                }
                const float jn = -(1.0f + rest) * vn / km;
                ApplyImpulse(A, rx, ry, rz, hnx * jn, hny * jn, hnz * jn, 1.0f);
                // 3) 接触イベント。法線の向きは SolidContact の規約
                //    「大 index 側 → 小 index 側」に合わせる (bodies は index 昇順)
                SolidContact sc;
                const uint32_t ia = A.entity.index;
                const uint32_t ib = B.entity.index;
                if (i < hitJ) {
                    sc.key = (static_cast<uint64_t>(ia) << 32) | ib;
                    sc.nx = hnx; sc.ny = hny; sc.nz = hnz;
                } else {
                    sc.key = (static_cast<uint64_t>(ib) << 32) | ia;
                    sc.nx = -hnx; sc.ny = -hny; sc.nz = -hnz;
                }
                sc.px = hpx; sc.py = hpy; sc.pz = hpz;
                sc.impulse = jn;
                ccdContacts.push_back(sc);
                if (outShapeImpulses) {
                    // ★CCD は**親自身の形状しか掃かない** (上のコメント) ので A/B とも
                    //   単体ボディの本人がそのまま形状エンティティになる
                    ccdShapeImpulses.push_back({ A.entity, jn });
                    ccdShapeImpulses.push_back({ B.entity, jn });
                }
            }
            // 出力は key 昇順が契約。CCD ボディ同士の正面衝突では同じペアが両側から
            // 報告されるので、ここで 1 本に畳む (インパルスは足す = MergeSubstepContacts と同規約)
            std::sort(ccdContacts.begin(), ccdContacts.end(),
                      [](const SolidContact& a, const SolidContact& b) { return a.key < b.key; });
            size_t cw = 0;
            for (size_t k = 0; k < ccdContacts.size(); ++k) {
                if (cw > 0 && ccdContacts[cw - 1].key == ccdContacts[k].key) {
                    ccdContacts[cw - 1].impulse += ccdContacts[k].impulse;
                } else {
                    ccdContacts[cw++] = ccdContacts[k];
                }
            }
            ccdContacts.resize(cw);
            DedupeShapeImpulses(ccdShapeImpulses);
        }

        // ---- 接触ペアの出力 (M28c、M59e で代表点と法線インパルス、M59g2 でサブステップ合算) ----
        // ★key 昇順を保つ (生成順 = 候補ペアの (小,大) 昇順。CollisionSystem の二分探索の前提)。
        // impulse は蓄積 lambda の合計で、サブステップをまたいで足す (substeps に依らず m*g*dt)。
        // 出力は各サブステップの和集合 (1 度でも触れたペアは報告される)
        if (outContacts) {
            // M60e: 複合コライダーは同じボディペアに子形状のぶんだけ制約が並ぶ (同じ key は必ず隣り合う)。
            // ★1 ボディペア 1 件へ畳む。インパルスは足し、幾何は最も強く押した子形状を代表にする
            uint64_t lastKey = 0;
            float lastRep = 0.0f;
            bool hasLast = false;
            for (const ContactConstraint& c : constraints) {
                SolidContact sc;
                sc.key = (static_cast<uint64_t>(bodies[c.ai].entity.index) << 32)
                       | bodies[c.bi].entity.index;
                sc.nx = c.nx;
                sc.ny = c.ny;
                sc.nz = c.nz;
                sc.px = c.cpx;
                sc.py = c.cpy;
                sc.pz = c.cpz;
                float total = c.lambdaNc;
                for (int k = 0; k < c.count; ++k) {
                    total += c.pts[k].lambdaN;
                }
                sc.impulse = total;
                if (hasLast && sc.key == lastKey) {
                    SolidContact& back = subContacts.back();
                    back.impulse += total;
                    if (total > lastRep) {
                        lastRep = total;
                        back.nx = sc.nx;
                        back.ny = sc.ny;
                        back.nz = sc.nz;
                        back.px = sc.px;
                        back.py = sc.py;
                        back.pz = sc.pz;
                    }
                    continue;
                }
                subContacts.push_back(sc);
                lastKey = sc.key;
                lastRep = total;
                hasLast = true;
            }
            // 眠りペア (key 昇順) を先に合流させる (キーは衝突しない。線形マージで昇順が保たれる)
            MergeSubstepContacts(sleepContacts, subContacts);
            MergeSubstepContacts(ccdContacts, subContacts); // M59j
            MergeSubstepContacts(subContacts, *outContacts);
            subContacts.clear();
        }

        // ---- 形状単位インパルスの出力 (sub-05) ----
        // SolidContact と違い**ボディ対へ畳まない** — ContactConstraint 1 本 (= 実際に
        // 当たった子形状ペア 1 組) ごとに、両側の形状エンティティへ同じ量を足す。
        // 眠りペアは impulse == 0 (sleepContacts) なので寄与しない = 足す必要が無い
        if (outShapeImpulses) {
            for (const ContactConstraint& c : constraints) {
                float total = c.lambdaNc;
                for (int k = 0; k < c.count; ++k) {
                    total += c.pts[k].lambdaN;
                }
                subShapeImpulses.push_back({ c.aShape, total });
                subShapeImpulses.push_back({ c.bShape, total });
            }
            DedupeShapeImpulses(subShapeImpulses);
            MergeSubstepShapeImpulses(ccdShapeImpulses, subShapeImpulses); // M59j 相当
            MergeSubstepShapeImpulses(subShapeImpulses, *outShapeImpulses);
            subShapeImpulses.clear();
        }

        if (sub == substeps - 1) {
            islandPairs = candidates; // M59h: 入眠判定に使う (最後のステップのぶん)
            // ★関節ペアも島に入れる (M60a)。忘れると繋がった 2 体が別々の島になり、片方だけ先に眠る。
            //   union-find の根は最小 index へ正規化されるので追記の順序は結果に効かない
            for (const JointLink& l : jointLinks) {
                if (l.ai < 0 || l.bi < 0) {
                    continue;
                }
                const uint32_t ja = static_cast<uint32_t>(l.ai);
                const uint32_t jb = static_cast<uint32_t>(l.bi);
                const uint64_t lo2 = (ja < jb) ? ja : jb;
                const uint64_t hi2 = (ja < jb) ? jb : ja;
                islandPairs.push_back((lo2 << 32) | hi2);
            }
        }

        // ---- 位置・姿勢積分 (解決後の速度で前進) ----
        for (Body& b : bodies) {
            if (b.kinDrive) {
                // M94i: kinematic + plane2D は velocity で動く。z と X/Y 回転は動かさない (質量中心は持たない)
                b.pose.px += b.vx * h;
                b.pose.py += b.vy * h;
                if (b.wz != 0.0f) {
                    IntegrateQuatNormalized(0.0f, 0.0f, b.wz * 0.5f * h, b.qx, b.qy, b.qz, b.qw);
                }
                continue;
            }
            if (b.invMass == 0.0f || !b.rb) {
                continue;
            }
            // ★M59f1: 回転の中心は質量中心。オフセットがあるときは「質量中心を前進 → 姿勢を積分 →
            //   形状原点を逆算」の順。オフセット無しの経路と共通化しない (`pose.p + 0.0f` が -0.0f を
            //   +0.0f に化けさせる)。
            // M59j: CCD が掃引で確定した移動量があれば差し替える (係数ではない。Body::ccdClamped)
            float mvx, mvy, mvz;
            if (b.ccdClamped) {
                mvx = b.ccdDx; mvy = b.ccdDy; mvz = b.ccdDz;
            } else {
                mvx = b.vx * h; mvy = b.vy * h; mvz = b.vz * h;
            }
            float comWx = 0.0f, comWy = 0.0f, comWz = 0.0f;
            if (b.hasCom) {
                comWx = b.pose.px + b.comx + mvx;
                comWy = b.pose.py + b.comy + mvy;
                comWz = b.pose.pz + b.comz + mvz;
            } else {
                b.pose.px += mvx;
                b.pose.py += mvy;
                b.pose.pz += mvz;
            }
            if (!b.freezeRot) {
                IntegrateQuatNormalized(b.wx * 0.5f * h, b.wy * 0.5f * h, b.wz * 0.5f * h, b.qx, b.qy, b.qz,
                                        b.qw);
            }
            if (b.hasCom) {
                // 新しい姿勢でのオフセットを引いて形状原点を戻す
                float ox, oy, oz;
                QuatRotate(b.qx, b.qy, b.qz, b.qw, b.comLx, b.comLy, b.comLz, ox, oy, oz);
                b.pose.px = comWx - ox;
                b.pose.py = comWy - oy;
                b.pose.pz = comWz - oz;
            }
            // 平面拘束 D (M94a): 積分・CCD の差し替え・質量中心の逆算が済んだ最後に面外を戻す。
            // 姿勢は x/y 成分を捨てるだけ (Z 回転だけの姿勢に積分されているので正規化は崩れない)
            if (b.plane2D) {
                b.pose.pz = b.z0;
                b.qx = 0.0f;
                b.qy = 0.0f;
                b.vz = 0.0f;
                b.wx = 0.0f;
                b.wy = 0.0f;
            }
        }

    }

    // ---- 車輪の出力フィールド (M60h1) ----
    // 書くのは tick の末尾に 1 回 (コンポーネントを書くのは tick 境界)
    for (const WheelLink& l : wheelLinks) {
        l.wc->isGrounded = l.grounded;
        l.wc->compression = l.compression;
        if (l.veh) {
            l.wc->steerAngle = l.steerAngle;
            // 転がり角は [-pi, pi] へ折り返す (hash 対象。際限なく増やすと float の分解能が落ちる)。
            // ★while で引かない (半径が極端に小さいと止まらなくなる)。回転数を数えて 1 回で引く
            constexpr float kTwoPi = 6.2831853f;
            constexpr float kInvTwoPi = 1.0f / 6.2831853f;
            const float a = l.wc->rotationAngle + l.spin;
            l.wc->rotationAngle = a - std::floor(a * kInvTwoPi + 0.5f) * kTwoPi;
        }
    }

    // ---- 破断 (M60d): tick 全体の反力が閾値を超えた関節を折る ----
    // ★コンポーネントを外さずフラグを立てる (ソルバ内から構造変更を起こすと、同じ tick に取った
    //   ポインタが全部死ぬ)。復帰は `broken` を false へ戻すだけ。broken は hash 対象 = sim 状態。
    // ★力積 ÷ dt (サブステップの h ではない。集計が tick 全体なので substeps を変えても閾値が動かない)。
    // 判定は tick の末尾 = 折れた関節の行が消えるのは次 tick から
    if (!breakImpulse.empty()) {
        const float invDt = (dt > 0.0f) ? 1.0f / dt : 0.0f;
        for (size_t li = 0; li < jointLinks.size(); ++li) {
            JointComponent& jc = *jointLinks[li].jc;
            const size_t base = li * 6;
            if (jc.breakForce > 0.0f) {
                const float fx = breakImpulse[base + 0];
                const float fy = breakImpulse[base + 1];
                const float fz = breakImpulse[base + 2];
                const float f = std::sqrt(fx * fx + fy * fy + fz * fz) * invDt;
                if (f > jc.breakForce) {
                    jc.broken = true;
                }
            }
            if (jc.breakTorque > 0.0f) {
                const float tx = breakImpulse[base + 3];
                const float ty = breakImpulse[base + 4];
                const float tz = breakImpulse[base + 5];
                const float t = std::sqrt(tx * tx + ty * ty + tz * tz) * invDt;
                if (t > jc.breakTorque) {
                    jc.broken = true;
                }
            }
        }
    }

    // ---- 入眠判定 (M59h): 島の全員が静かなときだけ眠らせる ----
    // 閾値は env の中 = 存在ゲート。
    // ★判定は int の tick カウンタ (秒の float 累積は加算順で割れるので禁止)。
    // ★島単位で揃える (土台だけ先に眠ると、次 tick に起こされて跳ねる「まばたき」が出る)
    if (env && env->sleepDelayTicks > 0) {
        const float linT = env->sleepLinearThreshold;
        const float angT = env->sleepAngularThreshold;
        const int32_t delay = env->sleepDelayTicks;
        // 1) 静けさの計数。眠っているボディは触らない (眠っているあいだワールドハッシュを動かさない)
        for (Body& b : bodies) {
            if (!b.rb || b.sleeping || b.invMass == 0.0f) {
                continue;
            }
            if (b.effectorHold) {
                b.rb->sleepTicks = 0; // M94t: 有効な Effector2D の中の剛体は眠らせない
                continue;
            }
            const float v2 = b.vx * b.vx + b.vy * b.vy + b.vz * b.vz;
            const float w2 = b.wx * b.wx + b.wy * b.wy + b.wz * b.wz;
            if (v2 <= linT * linT && w2 <= angT * angT) {
                if (b.rb->sleepTicks < delay) {
                    b.rb->sleepTicks += 1; // ★閾値でクランプ (眠る前もハッシュを揺らさない)
                }
            } else {
                b.rb->sleepTicks = 0;
            }
        }
        // 2) 島 (union-find)。★根は常に最小 index へ正規化する (ペアの処理順に依らずラベルが一意)
        std::vector<uint32_t> parent(bodies.size());
        for (size_t i = 0; i < parent.size(); ++i) {
            parent[i] = static_cast<uint32_t>(i);
        }
        auto findRoot = [&](uint32_t x) -> uint32_t {
            while (parent[x] != x) {
                parent[x] = parent[parent[x]]; // 経路圧縮 (結果は根なので決定論に影響しない)
                x = parent[x];
            }
            return x;
        };
        auto unite = [&](uint32_t a, uint32_t b) {
            const uint32_t ra = findRoot(a);
            const uint32_t rb2 = findRoot(b);
            if (ra == rb2) {
                return;
            }
            // 小さいほうを根にする = ラベルが入力順に依存しない
            if (ra < rb2) {
                parent[rb2] = ra;
            } else {
                parent[ra] = rb2;
            }
        };
        // 静的/kinematic は繋がない — 繋ぐと床を介して世界中が 1 つの島になる
        auto isDynamic = [&](const Body& b) { return b.rb && !b.kinematic; };
        for (const uint64_t pairKey : islandPairs) {
            const uint32_t ai = static_cast<uint32_t>(pairKey >> 32);
            const uint32_t bi = static_cast<uint32_t>(pairKey & 0xFFFFFFFFu);
            if (isDynamic(bodies[ai]) && isDynamic(bodies[bi])) {
                unite(ai, bi);
            }
        }
        // 3) 島ごとの最小カウンタ。1 体でも足りなければ島全体が起きたまま
        std::vector<int32_t> islandMin(bodies.size(), delay);
        std::vector<uint8_t> islandHas(bodies.size(), 0);
        for (size_t i = 0; i < bodies.size(); ++i) {
            Body& b = bodies[i];
            if (!b.rb || b.sleeping || b.invMass == 0.0f) {
                continue;
            }
            const uint32_t r = findRoot(static_cast<uint32_t>(i));
            islandHas[r] = 1;
            if (b.rb->sleepTicks < islandMin[r]) {
                islandMin[r] = b.rb->sleepTicks;
            }
        }
        // 4) 入眠。velocity / angularVelocity を厳密 0.0f へ書く (書き戻しが拾う)
        for (size_t i = 0; i < bodies.size(); ++i) {
            Body& b = bodies[i];
            if (!b.rb || b.sleeping || b.invMass == 0.0f) {
                continue;
            }
            const uint32_t r = findRoot(static_cast<uint32_t>(i));
            if (!islandHas[r] || islandMin[r] < delay) {
                continue;
            }
            b.rb->isSleeping = true;
            b.rb->sleepTicks = delay;
            b.vx = 0.0f; b.vy = 0.0f; b.vz = 0.0f;
            b.wx = 0.0f; b.wy = 0.0f; b.wz = 0.0f;
        }
    }

    profScope.emplace("phys.writeback");
    // ---- 書き戻し (動的・非 kinematic のみ。kinematic は物理が何も変えないので
    //      スキップ = 親付きの world→local 往復変換ドリフトも出ない) ----
    for (Body& b : bodies) {
        if (!b.rb || (b.invMass == 0.0f && !b.kinDrive)) {
            continue;
        }
        if (b.frame.identity) {
            // ルート: 従来通りの直接代入 (ビット同一 fast-path)
            b.lt->position.x = b.pose.px;
            b.lt->position.y = b.pose.py;
            b.lt->position.z = b.pose.pz;
            b.lt->rotation = { b.qx, b.qy, b.qz, b.qw };
        } else {
            // 親付き: 収集時に固定した親フレームの逆変換でローカルへ (M28d)
            const float cqx = -b.frame.qx, cqy = -b.frame.qy, cqz = -b.frame.qz,
                        cqw = b.frame.qw;
            float lx, ly, lz;
            QuatRotate(cqx, cqy, cqz, cqw, b.pose.px - b.frame.px, b.pose.py - b.frame.py,
                       b.pose.pz - b.frame.pz, lx, ly, lz);
            const float isx = (std::fabs(b.frame.sx) > 1e-8f) ? 1.0f / b.frame.sx : 1.0f;
            const float isy = (std::fabs(b.frame.sy) > 1e-8f) ? 1.0f / b.frame.sy : 1.0f;
            const float isz = (std::fabs(b.frame.sz) > 1e-8f) ? 1.0f / b.frame.sz : 1.0f;
            b.lt->position = { lx * isx, ly * isy, lz * isz };
            float lqx, lqy, lqz, lqw;
            QuatMul(cqx, cqy, cqz, cqw, b.qx, b.qy, b.qz, b.qw, lqx, lqy, lqz, lqw);
            const float len2 = lqx * lqx + lqy * lqy + lqz * lqz + lqw * lqw;
            if (len2 > 1e-12f) {
                const float inv = 1.0f / std::sqrt(len2);
                lqx *= inv; lqy *= inv; lqz *= inv; lqw *= inv;
            }
            b.lt->rotation = { lqx, lqy, lqz, lqw };
        }
        if (b.kinDrive) {
            continue; // kinematic の速度は利用者の入力。物理は書き換えない
        }
        b.rb->velocity.x = b.vx;
        b.rb->velocity.y = b.vy;
        b.rb->velocity.z = b.vz;
        b.rb->angularVelocity.x = b.wx;
        b.rb->angularVelocity.y = b.wy;
        b.rb->angularVelocity.z = b.wz;
    }

    // ---- キャラクターコントローラ解決 (M29b)。剛体解決後の最終 pose を障害物として使う ----
    SolveCharacters(bodies, chars, dt, outContacts);
}

} // namespace mye
