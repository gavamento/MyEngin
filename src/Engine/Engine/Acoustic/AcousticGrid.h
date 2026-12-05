//====================================================================================
//                          AcousticGrid.h
//  MyEngine/ 秋田蓮音                                                      09/01/2026
//                                          音響ボクセルグリッドの座標変換とチャンファ重み（純関数のみ）
//====================================================================================
#pragma once
#include <cmath>
#include <cstdint>

#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

class World; // 前方宣言のみ (定義が要るのは AcousticField.cpp の RestingImpulse だけ)

// 音響ボクセルグリッドの寸法と原点 (M65a、計画 hushed-rippling-beacon)。
// 背景: docs/history/audio-acoustic-ui-script.md「Acoustic/AcousticGrid.h」
// ★次元は整数で持ち、範囲 (extent) を導出値にする (逆にすると float -> int の丸めがグリッド形状になり、
//   丸めが 1 変わるだけで波の到達セルが全部ずれる)。グリッドは常に軸平行 (回転は無視)。
struct AcousticGridDesc {
    int32_t dimX = 0, dimY = 0, dimZ = 0;
    float cellSize = 0.5f;
    float minX = 0.0f, minY = 0.0f, minZ = 0.0f; // セル (0,0,0) の最小角のワールド座標 (中心ではない)

    bool Valid() const
    {
        return dimX > 0 && dimY > 0 && dimZ > 0 && cellSize > 0.0f;
    }
    int64_t CellCount() const
    {
        return static_cast<int64_t>(dimX) * static_cast<int64_t>(dimY)
            * static_cast<int64_t>(dimZ);
    }
};

namespace acoustic {

// ---- チャンファ距離の重み (Borgefors <11,16,19>) ----
// 面 / 辺 / 角に 11 / 16 / 19。ChamferToMeters は s = 11 (面方向が厳密、対角は 2.9% 長く出る)。
// ★整数であること自体が決定論の核心 (順序比較が 1 ulp ずれると訪問順 → 親リンク → AI が聞く方向が変わる)。
//   この層の規約:「順序を決めるものは全部整数、float は整数から導く末端の 1 式 (ChamferToMeters) だけ」
inline constexpr uint16_t kFaceCost = 11;
inline constexpr uint16_t kEdgeCost = 16;
inline constexpr uint16_t kCornerCost = 19;

// 26 近傍のオフセットと重み。
// ★並び順は決定論のタイブレークそのもの (先に visit した側が親になる)。変更・並べ替え禁止
struct Neighbor {
    int8_t dx, dy, dz;
    uint16_t cost;
};
inline constexpr int kNeighborCount = 26;
extern const Neighbor kNeighbors[kNeighborCount];

// 逆方向の近傍 index。kNeighbors は (dz,dy,dx) の辞書順で中心だけを抜いた並びなので 25 - i
inline constexpr uint8_t OppositeNeighbor(uint8_t i)
{
    return static_cast<uint8_t>(kNeighborCount - 1 - i);
}

// グリッドの上限 (4M セルで占有 4MB / 残光 4MB)。超える設定は Sync がクランプして警告を出す
inline constexpr int32_t kMaxDim = 256;
inline constexpr int64_t kMaxCells = 4 * 1024 * 1024;

// セル座標がグリッド内か
inline bool InBounds(const AcousticGridDesc& g, int32_t cx, int32_t cy, int32_t cz)
{
    return cx >= 0 && cy >= 0 && cz >= 0 && cx < g.dimX && cy < g.dimY && cz < g.dimZ;
}

// セル座標 -> 線形 index。x が最内、次に y、最後に z。InBounds を通してから呼ぶ (範囲検査はしない)
inline int64_t CellIndex(const AcousticGridDesc& g, int32_t cx, int32_t cy, int32_t cz)
{
    return (static_cast<int64_t>(cz) * g.dimY + cy) * g.dimX + cx;
}

// ワールド座標 -> セル座標。グリッド外なら false (out は書かない)。
// 境界は「最小角を含み、最大角を含まない」半開区間
bool WorldToCell(const AcousticGridDesc& g, float x, float y, float z, int32_t& outX,
                 int32_t& outY, int32_t& outZ);

// セル座標 -> セル中心のワールド座標
void CellToWorldCenter(const AcousticGridDesc& g, int32_t cx, int32_t cy, int32_t cz, float& outX,
                       float& outY, float& outZ);

// チャンファ距離 -> メートル。float が出てくる唯一の式
inline float ChamferToMeters(uint32_t dist, float cellSize)
{
    return static_cast<float>(dist) * cellSize / static_cast<float>(kFaceCost);
}

// 到達エネルギー (M65b)。★整数チャンファ距離の純関数であること (経路依存にしない) が設計の土台。
// 減衰式は Audio/SpatialMath.h の RolloffGain (逆二乗)。d >= maxD で厳密に 0
float EnergyAt(uint32_t chamferDist, uint32_t maxChamferDist, float amplitude, float cellSize);

// ---- 衝撃音の強さ (M65c) ----
// 接触の法線インパルス [N*s] から発音の倍率 [0,1] を作る純関数。
// ★引数は「載っているだけの力積 (RestingImpulse) を差し引いた残り」(差し引きは呼び出し側)
inline constexpr float kImpactRefImpulse = 6.0f;    // 倍率 1.0 に達する力積 (1.5kg を 1m 落下)
inline constexpr float kImpactMinImpulse = 0.35f;   // これ以下は擦り扱いで鳴らさない
inline constexpr float kImpactRestingMargin = 2.0f; // 静止支持ぶんの何倍を超えたら「当たった」
inline float ImpactGain(float excessImpulse)
{
    if (excessImpulse <= kImpactMinImpulse) {
        return 0.0f; // 境界で厳密に 0 (微小な擦りが波を毎 tick 立てない)
    }
    const float g = excessImpulse / kImpactRefImpulse;
    return (g < 1.0f) ? g : 1.0f;
}

// 接触ペア (ea, eb) が「載っているだけ」で支えている力積 (M76f)。DrainImpacts と ModalSound の
// J_excess の両方がここを通る (規則は 1 本)。★浮動小数の評価順を変えない (sim の最終ビットが変わる)
float RestingImpulse(World& world, EntityID ea, EntityID eb, float gMag, float dt);

// ---- 残光の符号化 (M65d) ----
// 残光ボリュームは R8_UNORM の 3D テクスチャ (1 セル 1 バイト)。格納時にガンマ 1/4 を掛ける。
// ★実装は sqrt を 2 回 (pow を使わない。sqrt は IEEE-754 で正しく丸められ、golden に載るバイトが
//   Debug/Release/WARP で同じになる)。復号 (acoustic_common.hlsli) は v^4 = (v*v)*(v*v)
inline constexpr float kGlowGamma = 0.25f;

inline uint8_t EncodeGlow(float energy)
{
    if (!(energy > 0.0f)) {
        return 0; // NaN もここで 0 に落ちる
    }
    const float e = (energy < 1.0f) ? energy : 1.0f;
    const float g = std::sqrt(std::sqrt(e));
    const int v = static_cast<int>(g * 255.0f + 0.5f);
    return static_cast<uint8_t>((v < 0) ? 0 : ((v > 255) ? 255 : v));
}

inline float DecodeGlow(uint8_t v)
{
    const float t = static_cast<float>(v) / 255.0f;
    const float t2 = t * t;
    return t2 * t2;
}

// 残光が 1 tick に残る割合。255 から 0 まで 227 tick = 約 3.8 秒。
// uint8 の乗算は切り捨て = 1 tick に最低 1 は減るので、割合をいくら 1 に近づけても
// 255 tick (4.25 秒) より長くは持てない (伸ばす口は AcousticVolume.glowDecayEveryTicks)
inline constexpr float kGlowDecayPerTick = 0.995f;

// 波 1 本が使う局所ボックスの半径 [セル]。到達距離の上限 = R * cellSize [m] (64 * 0.5 = 32m)。
// メモリは min((2R+1)^3, グリッド全体) * 3B / 波。縮退は ticksPerRing / cellSize から先に触る
inline constexpr uint32_t kMaxWaveRing = 64;

// 中心とセル数から desc を組む (ボリュームの WorldMatrix の平行移動が center)。
// dim は 1..kMaxDim にクランプ。総セル数が kMaxCells を超えたら false (黙って解像度を変えない)
bool MakeGridDesc(int32_t dimX, int32_t dimY, int32_t dimZ, float cellSize, float centerX,
                  float centerY, float centerZ, AcousticGridDesc& out);

// 2 つの desc が同一か (Sync が「前回と同じグリッドか」を見るためだけの比較)
bool SameGrid(const AcousticGridDesc& a, const AcousticGridDesc& b);

} // namespace acoustic
} // namespace mye
