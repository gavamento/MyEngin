#pragma once

namespace mye {

struct ShapePose;

// ---- 面サンプリング空力カーネル (M59c) ----
// 背景: docs/history/physics-replay.md「Physics/Rigid/AeroSampling.h / AeroSampling.cpp」
// 「表面要素 (点・外向き法線・面積・その点の速度) → 力・トルクの蓄積」の純関数。
// 面ごとに圧力を積むので、揚力と風見安定が式の別成分として出る。カーネルは形状を知らない。
//
// ★加算順序は固定で、並列化は禁止。float の加算は非結合なので、要素を足す順が結果のビットを
//   決める。要素列は必ず下記の固定順で回す (並べ替えると Debug/Release/WARP のビット一致が壊れる)。
// ★三角関数を呼ばない (std::cos/std::sin は CRT 実装依存でビットが動きうる)。
//   方向が要るのはカプセルの方位分割だけで、定数表 (kAeroAzimuth) で持つ。

// 表面要素 1 枚
struct SurfaceElement {
    float px = 0, py = 0, pz = 0; // 代表点 (ワールド)
    float nx = 0, ny = 1, nz = 0; // 外向き単位法線 (ワールド)
    float area = 0;               // [m^2]
    float vx = 0, vy = 0, vz = 0; // その点の速度 (ワールド。剛体なら v + omega x r)
};

// 空気の状態と平板モデルの係数
struct AeroCoeffs {
    float density = 1.225f;        // [kg/m^3]
    float windX = 0, windY = 0, windZ = 0; // 一様定常風 [m/s]
    // 風上面の圧力係数 Cn。F = Cn * rho * A * un^2。呼び出し側は Cd/2 を渡す規約
    // (正対した平板の抗力が 1/2 rho Cd A u^2 と一致する値。球の実効 Cd は Cn になる)
    float normalCoeff = 0.5f;
    float tangentCoeff = 0.01f; // 表面摩擦 (風上/風下を問わず接線方向に効く)
};

// 力とトルクの蓄積先
struct AeroAccum {
    float fx = 0, fy = 0, fz = 0; // 合力 [N]
    float tx = 0, ty = 0, tz = 0; // 基準点まわりの合トルク [N*m]
};

// 1 要素ぶんの空気力を acc へ積む。ref = トルクの基準点 (質量中心)。純関数
void AccumulateSurfaceElement(const SurfaceElement& e, const AeroCoeffs& c, float refX, float refY,
                              float refZ, AeroAccum& acc);

// カプセル側面の方位分割数。★定数表 (kAeroAzimuth) と対なので、変えるときは表も差し替える
inline constexpr int kAeroCapsuleSegments = 8;

// 形状を固定順の表面要素へ分解して acc へ積む。
//   box     : 基底順の 6 面 (+X, -X, +Y, -Y, +Z, -Z)
//   capsule : 方位 8 分割の側面 (kAeroAzimuth の順) → +Y 端 → -Y 端
//             (半球端は「面積 pi r^2 / 2 の円盤」で近似。傾いた流れでの横力は落ちる)
//   sphere  : 解析 1 発 (面積分の閉形式。等方なのでトルクは出ない)
//   mesh    : 対象外 (要素を 1 枚も出さない)
// v / omega はワールド。基準点は pose の中心 (= 現状の質量中心)
void AccumulateShapeAero(const ShapePose& pose, float vx, float vy, float vz, float wx, float wy,
                         float wz, const AeroCoeffs& c, AeroAccum& acc);

} // namespace mye
