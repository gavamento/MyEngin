//====================================================================================
//                          AcousticField.cpp
//  MyEngine/ 秋田蓮音                                                      09/01/2026
//                                          音響の場：占有ベイクと波面伝播（整数チャンファ Dijkstra）
//====================================================================================
#include "Engine/Engine/Acoustic/AcousticField.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Engine/Core/Diagnostics/Check.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Util/Hash.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Diagnostics/Profiler.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/Physics/Rigid/PhysMatLibrary.h"
#include "Engine/Engine/Physics/Rigid/PhysicsSystem.h"
#include "Engine/Engine/Physics/Rigid/Shapes.h"

namespace mye {
namespace {

// 背景: docs/history/audio-acoustic-ui-script.md「Acoustic/AcousticField.cpp」
//
// 静的コライダの署名 (焼き直すかどうかを決める値。ワールドハッシュ対象ではない)。
// ★構造体の生バイトを丸ごと混ぜない (パディングは未初期化)。スカラーを 1 つずつ畳む
uint64_t FoldU64(uint64_t h, uint64_t v)
{
    return HashCombine(h, v);
}

uint64_t FoldF32(uint64_t h, float v)
{
    return HashBytes(&v, sizeof(float), h); // float はビットパターンで畳む
}

// 音を遮る候補 1 件。ShapePose は meshData に生ポインタを持つので署名には使わない
// (署名はコンポーネントのフィールドとワールド行列から作る)
struct Blocker {
    EntityID entity = kNullEntity;
    ColliderComponent col;
    DirectX::XMFLOAT4X4 wm = {};
};

uint64_t FoldBlocker(uint64_t h, const Blocker& b)
{
    h = FoldU64(h, b.entity.index);
    h = FoldU64(h, b.entity.generation);
    h = FoldU64(h, static_cast<uint64_t>(static_cast<uint32_t>(b.col.shape)));
    h = FoldF32(h, b.col.radius);
    h = FoldF32(h, b.col.halfExtents.x);
    h = FoldF32(h, b.col.halfExtents.y);
    h = FoldF32(h, b.col.halfExtents.z);
    h = FoldF32(h, b.col.height);
    h = FoldU64(h, static_cast<uint64_t>(static_cast<uint32_t>(b.col.layer)));
    h = FoldU64(h, b.col.meshAsset.value);
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            h = FoldF32(h, b.wm.m[r][c]);
        }
    }
    return h;
}

// 衝撃音の波の速さ [tick/リング]。足音と揃えてある (cellSize 0.5 なら 15 m/s)
constexpr uint32_t kImpactTicksPerRing = 2;

// CC の真下へレイを撃って床材を引く (M65c)。RaycastWorld は WorldMatrix 基準なので 1 tick 古い床を見る。
// ★自分に当たったら無音扱い (CC と同じエンティティにソリッド Collider を併用すると足音が鳴らない)。
// 材料が無い床は nullptr = 無音
const PhysMat* GroundMaterialUnder(World& world, EntityID self, float wx, float wy, float wz,
                                   float castDown)
{
    MyeRaycastHit hit = {};
    const MyeVec3 origin = { wx, wy, wz };
    const MyeVec3 down = { 0.0f, -1.0f, 0.0f };
    if (RaycastWorld(world, origin, down, castDown, &hit) == 0) {
        return nullptr;
    }
    if (hit.entity.index == self.index) {
        return nullptr;
    }
    const EntityID hitEntity = { hit.entity.index, hit.entity.generation };
    const auto* col = world.GetComponent<ColliderComponent>(hitEntity);
    return (col != nullptr) ? physmat::Resolve(col->physMaterial) : nullptr;
}

} // namespace

AcousticField::AcousticField()
{
    waves_.assign(kMaxWaves, Wave{});
    fields_.assign(kMaxWaves, WaveField{});
    waveSoundHint_.assign(kMaxWaves, 0ull);
}

void AcousticField::Reset()
{
    grid_ = AcousticGridDesc{};
    owner_ = kNullEntity;
    navRatio_ = 2;
    occupancy_.clear();
    occupancy_.shrink_to_fit();
    staticSig_ = 0;
    derivedValid_ = false;
    waves_.assign(kMaxWaves, Wave{});
    fields_.assign(kMaxWaves, WaveField{});
    waveSoundHint_.assign(kMaxWaves, 0ull);
    ResetVisual(); // M65d: 残光もシーンと一緒に捨てる
}

bool AcousticField::IsSolid(int32_t cx, int32_t cy, int32_t cz) const
{
    if (!acoustic::InBounds(grid_, cx, cy, cz)) {
        return true; // グリッド外は壁扱い (波は箱の外へ漏れない)
    }
    const int64_t i = acoustic::CellIndex(grid_, cx, cy, cz);
    return occupancy_[static_cast<size_t>(i)] != 0;
}

bool AcousticField::AnyWaveActive() const
{
    for (const Wave& w : waves_) {
        if (w.active != 0) {
            return true;
        }
    }
    return false;
}

void AcousticField::DebugSetGrid(const AcousticGridDesc& grid, std::vector<uint8_t> occupancy)
{
    MYE_CHECK(grid.Valid());
    MYE_CHECK(static_cast<int64_t>(occupancy.size()) == grid.CellCount());
    grid_ = grid;
    occupancy_ = std::move(occupancy);
    owner_ = kNullEntity;
    staticSig_ = 0;
    derivedValid_ = true; // セルフテストは Sync を呼ばないので「整合済み」を主張しておく
    Rebuild();            // 占有が変わった = 距離場は引き直し (Sync の末尾と同じ扱い)
}

void AcousticField::Sync(World& world)
{
    // ---- 存在ゲート: active な AcousticVolume を entity.index 最小で 1 個だけ採る ----
    // 0 件なら占有配列を resize すらしない
    const ComponentTypeId req[] = { AcousticVolumeComponent::sTypeId,
                                    WorldMatrixComponent::sTypeId };
    EntityID best = kNullEntity;
    AcousticVolumeComponent bestVol;
    DirectX::XMFLOAT4X4 bestWm = {};
    int volumeCount = 0;
    world.ForEachArchetype(req, [&](Archetype& arch) {
        const int vi = arch.FindTypeIndex(AcousticVolumeComponent::sTypeId);
        const int wi = arch.FindTypeIndex(WorldMatrixComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const EntityID e = arch.EntityAt(row);
            const auto* vol = static_cast<const AcousticVolumeComponent*>(arch.GetPtr(vi, row));
            if (!vol->enabled || !IsEntityActive(world, e)) {
                continue;
            }
            ++volumeCount;
            // アーキタイプの列挙順は生成順。明示的な決定論キー (entity.index 最小) で選ぶ (規則 7)
            if (best.IsNull() || e.index < best.index) {
                best = e;
                bestVol = *vol;
                bestWm = static_cast<const WorldMatrixComponent*>(arch.GetPtr(wi, row))->value;
            }
        }
    });
    if (best.IsNull()) {
        if (grid_.Valid()) {
            Reset(); // ボリュームが消えた = 場ごと畳む
        }
        return;
    }
    if (volumeCount > 1) {
        MYE_LOG_WARN("[acoustic] %d volumes in the scene; using entity %u (lowest index)",
                     volumeCount, best.index);
    }

    // ---- グリッドを組む。原点はボリュームのワールド位置 (回転は無視 = 常に軸平行) ----
    AcousticGridDesc desc;
    const bool ok =
        acoustic::MakeGridDesc(bestVol.dimX, bestVol.dimY, bestVol.dimZ, bestVol.cellSize,
                               bestWm.m[3][0], bestWm.m[3][1], bestWm.m[3][2], desc);
    if (!ok) {
        if (grid_.Valid()) {
            Reset();
        }
        return;
    }
    navRatio_ = std::clamp(bestVol.navCellRatio, 1, 8);
    // M65h: 残光の見た目パラメータを鏡へ写す (描画レーン。glowKeepPerTick の範囲ガードは DecayVisual 側)
    glowKeepPerTick_ = bestVol.glowKeepPerTick;
    glowIntensity_ = (bestVol.glowIntensity > 0.0f) ? bestVol.glowIntensity : 0.0f;
    // [0,1] に丸める。比較で落とすのは NaN も 0 へ倒すため (std::clamp は NaN をそのまま返す)
    glowAlbedoMix_ = (bestVol.glowAlbedoMix > 0.0f) ? std::min(bestVol.glowAlbedoMix, 1.0f) : 0.0f;
    // 0 / 負は 1 (毎 tick)。上限 16 = 戻し忘れても 68 秒 (255 段 x 16 tick) で必ず消える
    glowDecayEveryTicks_ = std::clamp(bestVol.glowDecayEveryTicks, 1, kGlowDecayEveryMax);
    if (!acoustic::SameGrid(desc, grid_) || owner_ != best) {
        grid_ = desc;
        owner_ = best;
        derivedValid_ = false; // 形が変わったら占有も距離場も引き直し
        ResetVisual(); // M65d: 残光はグリッドに紐づくので、形が変わったら再アドレスできない
    }

    // ---- 静的コライダの署名。変化していなければ焼き直さない ----
    MYE_PROFILE_SCOPE("acoustic.sync");
    std::vector<Blocker> blockers;
    const ComponentTypeId creq[] = { ColliderComponent::sTypeId, WorldMatrixComponent::sTypeId };
    world.ForEachArchetype(creq, [&](Archetype& arch) {
        // 動く物 (Rigidbody / CharacterController) は遮蔽に入れない
        // (入れると毎 tick 署名が変わって全再ベイクが走る)
        if (arch.HasType(RigidbodyComponent::sTypeId)
            || arch.HasType(CharacterControllerComponent::sTypeId)) {
            return;
        }
        const int ci = arch.FindTypeIndex(ColliderComponent::sTypeId);
        const int wi = arch.FindTypeIndex(WorldMatrixComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const auto* col = static_cast<const ColliderComponent*>(arch.GetPtr(ci, row));
            // トリガーは音を遮らない
            if (col->isTrigger || !shapes::LayerHit(bestVol.blockLayerMask, col->layer)) {
                continue;
            }
            const EntityID e = arch.EntityAt(row);
            if (!IsEntityActive(world, e)) {
                continue;
            }
            Blocker b;
            b.entity = e;
            b.col = *col;
            b.wm = static_cast<const WorldMatrixComponent*>(arch.GetPtr(wi, row))->value;
            blockers.push_back(b);
        }
    });
    // ★明示的な決定論キーで並べる (アーキタイプ列挙順のままだと生成順で署名が変わる)
    std::sort(blockers.begin(), blockers.end(),
              [](const Blocker& a, const Blocker& b) { return a.entity.index < b.entity.index; });

    uint64_t sig = kFnvOffset;
    sig = FoldU64(sig, blockers.size());
    for (const Blocker& b : blockers) {
        sig = FoldBlocker(sig, b);
    }
    if (derivedValid_ && sig == staticSig_) {
        return; // 何も変わっていない
    }
    // シーン構築直後の 1 tick だけは 2 回焼く (フェーズ 3.4 は TransformSystem より前なので、
    // 最初の tick は全コライダの WorldMatrix が既定値のまま)。決定論的な 2 回
    staticSig_ = sig;
    BakeOccupancy(world, bestVol.blockLayerMask);
    // ★占有が変わったら距離場は全部引き直す (通さないと巻き戻しで波の形が変わる)。
    //   snapshot 復元後の Invalidate() もこの経路でここへ来る
    Rebuild();
}

void AcousticField::BakeOccupancy(World& world, uint32_t blockLayerMask)
{
    // ★候補の条件は Sync の署名側と同じに保つ (ずれると署名が変わらないのに occupancy が変わる)
    occupancy_.assign(static_cast<size_t>(grid_.CellCount()), 0u);
    const float half = grid_.cellSize * 0.5f;
    std::vector<Blocker> blockers;
    const ComponentTypeId creq[] = { ColliderComponent::sTypeId, WorldMatrixComponent::sTypeId };
    world.ForEachArchetype(creq, [&](Archetype& arch) {
        if (arch.HasType(RigidbodyComponent::sTypeId)
            || arch.HasType(CharacterControllerComponent::sTypeId)) {
            return;
        }
        const int ci = arch.FindTypeIndex(ColliderComponent::sTypeId);
        const int wi = arch.FindTypeIndex(WorldMatrixComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const auto* col = static_cast<const ColliderComponent*>(arch.GetPtr(ci, row));
            if (col->isTrigger || !shapes::LayerHit(blockLayerMask, col->layer)) {
                continue;
            }
            const EntityID e = arch.EntityAt(row);
            if (!IsEntityActive(world, e)) {
                continue;
            }
            Blocker b;
            b.entity = e;
            b.col = *col;
            b.wm = static_cast<const WorldMatrixComponent*>(arch.GetPtr(wi, row))->value;
            blockers.push_back(b);
        }
    });
    std::sort(blockers.begin(), blockers.end(),
              [](const Blocker& a, const Blocker& b) { return a.entity.index < b.entity.index; });

    ShapePose cell;
    cell.shape = 1; // box。無回転なので M20 互換の AABB fast-path を通る
    cell.identityRot = 1;
    cell.hx = half;
    cell.hy = half;
    cell.hz = half;
    for (const Blocker& b : blockers) {
        // shape=3/4/5 (メッシュ / 地形 / 凸包) は実体を注入しないので「衝突なし」に落ちる。
        // 壁は box / sphere / capsule で組む前提
        const ShapePose pose = shapes::MakePoseFromMatrix(b.col, b.wm);
        float minX, minY, minZ, maxX, maxY, maxZ;
        shapes::ComputeAabb(pose, minX, minY, minZ, maxX, maxY, maxZ);
        // AABB をセル範囲へ落としてから形状判定に掛ける。half を足して広げるのは、
        // セル中心が AABB の外でもセルの箱は重なりうるため
        const auto lo = [&](float v, float minv, int32_t dim) {
            const float f = std::floor((v - half - minv) / grid_.cellSize);
            return f < 0.0f ? 0 : (f >= static_cast<float>(dim) ? dim : static_cast<int32_t>(f));
        };
        const auto hi = [&](float v, float minv, int32_t dim) {
            const float f = std::floor((v + half - minv) / grid_.cellSize);
            return f < 0.0f ? -1 : (f >= static_cast<float>(dim) ? dim - 1 : static_cast<int32_t>(f));
        };
        const int32_t x0 = lo(minX, grid_.minX, grid_.dimX);
        const int32_t y0 = lo(minY, grid_.minY, grid_.dimY);
        const int32_t z0 = lo(minZ, grid_.minZ, grid_.dimZ);
        const int32_t x1 = hi(maxX, grid_.minX, grid_.dimX);
        const int32_t y1 = hi(maxY, grid_.minY, grid_.dimY);
        const int32_t z1 = hi(maxZ, grid_.minZ, grid_.dimZ);
        for (int32_t cz = z0; cz <= z1; ++cz) {
            for (int32_t cy = y0; cy <= y1; ++cy) {
                for (int32_t cx = x0; cx <= x1; ++cx) {
                    const int64_t idx = acoustic::CellIndex(grid_, cx, cy, cz);
                    if (occupancy_[static_cast<size_t>(idx)] != 0) {
                        continue; // もう閉じている
                    }
                    acoustic::CellToWorldCenter(grid_, cx, cy, cz, cell.px, cell.py, cell.pz);
                    if (shapes::Overlap(cell, pose)) {
                        occupancy_[static_cast<size_t>(idx)] = 1u;
                    }
                }
            }
        }
    }
    derivedValid_ = true;
}

// ---- 波面伝播 (M65b) ---------------------------------------------------------------
//
// Dial 法 (バケット付き Dijkstra)。26 近傍 x Borgefors の整数重み <11,16,19> なので
// キーが 0..maxDist の整数に収まり、優先度キューが要らない。
// ★キーが整数であることが決定論の核心 (正本: AcousticGrid.h の kFaceCost)

namespace {

// 局所ボックス内の線形 index。x が最速 (acoustic::CellIndex と同じ並び)
inline int32_t LocalIndex(const AcousticField::WaveField& f, int32_t lx, int32_t ly, int32_t lz)
{
    return (lz * f.sy + ly) * f.sx + lx;
}

} // namespace

void AcousticField::SeedWave(uint32_t slot)
{
    SeedField(waves_[slot], fields_[slot]);
    const Wave& w = waves_[slot];
    WriteShell(slot, w.ox, w.oy, w.oz, 0); // M65d: 音源セルそのものも残光に焼く
}

void AcousticField::SeedField(const Wave& w, WaveField& f) const
{
    // 面コスト 11 = 1 リングぶんなので、箱は原点 ± maxRing で足りる
    const int32_t r = static_cast<int32_t>(w.maxRing);
    const int32_t x0 = (std::max)(0, w.ox - r);
    const int32_t y0 = (std::max)(0, w.oy - r);
    const int32_t z0 = (std::max)(0, w.oz - r);
    const int32_t x1 = (std::min)(grid_.dimX - 1, w.ox + r);
    const int32_t y1 = (std::min)(grid_.dimY - 1, w.oy + r);
    const int32_t z1 = (std::min)(grid_.dimZ - 1, w.oz + r);
    f.x0 = x0;
    f.y0 = y0;
    f.z0 = z0;
    f.sx = x1 - x0 + 1;
    f.sy = y1 - y0 + 1;
    f.sz = z1 - z0 + 1;
    f.maxDist = w.maxRing * acoustic::kFaceCost;

    const size_t n = static_cast<size_t>(f.sx) * static_cast<size_t>(f.sy)
                   * static_cast<size_t>(f.sz);
    f.dist.assign(n, kUnreached);
    f.parentDir.assign(n, kNoParent);
    // バケットは capacity を捨てずに使い回す (波は毎秒何本も立つ)
    f.buckets.resize(static_cast<size_t>(f.maxDist) + 1);
    for (std::vector<int32_t>& b : f.buckets) {
        b.clear();
    }

    const int32_t li = LocalIndex(f, w.ox - x0, w.oy - y0, w.oz - z0);
    f.dist[static_cast<size_t>(li)] = 0;
    f.buckets[0].push_back(li);
}

void AcousticField::AdvanceWaveOneRing(uint32_t slot)
{
    Wave& w = waves_[slot];
    RelaxOneRing(w, fields_[slot], w.ring, static_cast<int32_t>(slot));
    ++w.ring;
}

void AcousticField::RelaxOneRing(const Wave& w, WaveField& f, uint32_t ring, int32_t shellSlot)
{
    (void)w;
    // 1 リング = チャンファ距離 11 ぶん。[ring*11, (ring+1)*11) のバケットを昇順に空にする。
    // relax の挿入先は必ず d+11 以上 = 現区間の外なので、処理済みバケットへは書き戻されない
    const uint32_t lo = ring * acoustic::kFaceCost;
    const uint32_t hi = lo + acoustic::kFaceCost; // 排他
    for (uint32_t d = lo; d < hi && d <= f.maxDist; ++d) {
        std::vector<int32_t>& bucket = f.buckets[d];
        for (size_t k = 0; k < bucket.size(); ++k) {
            const int32_t li = bucket[k];
            if (f.dist[static_cast<size_t>(li)] != static_cast<uint16_t>(d)) {
                continue; // 後からより短い距離で上書きされた古いエントリ
            }
            const int32_t lx = li % f.sx;
            const int32_t ly = (li / f.sx) % f.sy;
            const int32_t lz = li / (f.sx * f.sy);
            for (int i = 0; i < acoustic::kNeighborCount; ++i) {
                const acoustic::Neighbor& nb = acoustic::kNeighbors[i];
                const int32_t nlx = lx + nb.dx;
                const int32_t nly = ly + nb.dy;
                const int32_t nlz = lz + nb.dz;
                if (nlx < 0 || nlx >= f.sx || nly < 0 || nly >= f.sy || nlz < 0 || nlz >= f.sz) {
                    continue; // 箱の外 = この波では必ず maxDist 超え
                }
                const uint32_t nd = d + nb.cost;
                if (nd > f.maxDist) {
                    continue;
                }
                const int32_t ni = LocalIndex(f, nlx, nly, nlz);
                if (nd >= f.dist[static_cast<size_t>(ni)]) {
                    continue;
                }
                // 閉セルは訪れない。★中間セルは見ない (= 斜めの角抜けを許す)。
                //   斜め 1 セル厚の壁は漏れる — 壁は box で組む前提 (軸平行 1 セル厚は漏れない)
                if (IsSolid(nlx + f.x0, nly + f.y0, nlz + f.z0)) {
                    continue;
                }
                f.dist[static_cast<size_t>(ni)] = static_cast<uint16_t>(nd);
                // 親は「隣から自分へ戻る向き」(反転は 25-i)
                f.parentDir[static_cast<size_t>(ni)] =
                    acoustic::OppositeNeighbor(static_cast<uint8_t>(i));
                f.buckets[nd].push_back(ni);
                // ★M65d: 残光を焼くのはここだけ (別ループに切り出さない。正本: AcousticField.h)。
                //   先読み (shellSlot < 0) は焼かない
                if (shellSlot >= 0) {
                    WriteShell(static_cast<uint32_t>(shellSlot), nlx + f.x0, nly + f.y0, nlz + f.z0, nd);
                }
            }
        }
        bucket.clear();
    }
}

// ---- 解析的な波面 = 「描画だけ円」(描画レーン) ---------------------------------------
//
// ★ここから下は描画レーン。sim 状態 (waves_) は読むだけで、書かない。
//   先読みは sim と同じ関数 (SeedField / RelaxOneRing) を同じ入力で回す

void AcousticField::UpdateFrontPreview(uint64_t tick)
{
    if (!grid_.Valid()) {
        if (frontActive_ || !front_.empty()) {
            front_.clear();
            frontActive_ = false;
            ++frontSerial_;
        }
        return;
    }
    if (previews_.size() != kMaxWaves) {
        previews_.assign(kMaxWaves, FrontPreview{});
    }

    // ---- 1. 先読みを sim の数リング先まで進める ----
    bool anyPreview = false;
    for (uint32_t s = 0; s < kMaxWaves; ++s) {
        const Wave& w = waves_[s];
        FrontPreview& p = previews_[s];
        if (w.active != 0) {
            // 同じスロットに別の波が入った / 占有が変わって Rebuild が invalid にした → 引き直す
            const bool same = p.valid && p.deadTick == 0 && p.wave.bornTick == w.bornTick
                && p.wave.ox == w.ox && p.wave.oy == w.oy && p.wave.oz == w.oz
                && p.simMaxRing == w.maxRing && p.wave.source.index == w.source.index;
            if (!same) {
                p.wave = w;
                p.simMaxRing = w.maxRing;
                // 到達上限を 13/11 倍に広げる (見通し判定の閾値と同じ比)
                p.wave.maxRing = (w.maxRing * 13u + 10u) / 11u + 1u;
                p.ring = 0;
                p.deadTick = 0;
                p.valid = true;
                SeedField(p.wave, p.field);
            }
            p.wave.ring = w.ring;   // 半径の計算に使う (先読みの進み具合とは別)
            p.wave.phase = w.phase;
            // 円が八角形からはみ出す最大 13% + 余裕 3 リングを常に先読みしておく
            // (11*(ring+3+ring/8) >= 12.45*(ring+2) を全 ring で満たす)
            const uint32_t target = (std::min)(p.wave.maxRing, w.ring + 3u + w.ring / 8u);
            while (p.ring < target) {
                RelaxOneRing(p.wave, p.field, p.ring, -1);
                ++p.ring;
            }
        } else if (p.valid) {
            // sim から消えた波。名残のあいだは最終半径で描き続ける (残光と同じ速さで薄れる)
            if (p.deadTick == 0) {
                p.deadTick = tick;
            } else if (tick < p.deadTick || tick - p.deadTick > kFrontLingerTicks) {
                p = FrontPreview{}; // 時間が戻った (巻き戻し) か、名残が尽きた
            }
        }
        anyPreview = anyPreview || p.valid;
    }

    if (!anyPreview) {
        if (frontActive_ || !front_.empty()) {
            front_.clear();
            frontActive_ = false;
            ++frontSerial_;
        }
        for (FrontWave& fw : frontWaves_) {
            fw = FrontWave{};
        }
        return;
    }

    // ---- 2. 見通しビットと描画パラメータを作り直す ----
    const size_t cells = static_cast<size_t>(grid_.CellCount());
    front_.assign(cells, 0u);
    for (uint32_t s = 0; s < kMaxWaves; ++s) {
        const FrontPreview& p = previews_[s];
        FrontWave& fw = frontWaves_[s];
        if (!p.valid) {
            fw = FrontWave{};
            continue;
        }
        const WaveField& f = p.field;
        const uint32_t bit = 1u << s; // kMaxWaves = 32 なので uint32
        // ★確定した距離だけを見る (先読みの縁の仮の距離を使うと円の縁が階段になる)
        const uint32_t confirmed = p.ring * acoustic::kFaceCost;
        for (int32_t lz = 0; lz < f.sz; ++lz) {
            for (int32_t ly = 0; ly < f.sy; ++ly) {
                for (int32_t lx = 0; lx < f.sx; ++lx) {
                    const uint16_t d = f.dist[static_cast<size_t>(LocalIndex(f, lx, ly, lz))];
                    if (d == kUnreached || d > f.maxDist || d >= confirmed) {
                        continue;
                    }
                    // 見通し判定: チャンファ距離 d がユークリッド距離 r (セル) の 13/11 倍以内。
                    // 自由空間の最悪は 12.45 倍なので 13 は + 4% の余裕 (12.5 では 3D の斜めが落ちる)。
                    // d <= 13 r  <=>  d^2 <= 169 r^2 (整数のまま比較)
                    const int64_t dx = static_cast<int64_t>(lx + f.x0 - p.wave.ox);
                    const int64_t dy = static_cast<int64_t>(ly + f.y0 - p.wave.oy);
                    const int64_t dz = static_cast<int64_t>(lz + f.z0 - p.wave.oz);
                    const int64_t r2 = dx * dx + dy * dy + dz * dz;
                    const int64_t d2 = static_cast<int64_t>(d) * static_cast<int64_t>(d);
                    if (d2 > 169 * r2) {
                        continue;
                    }
                    front_[static_cast<size_t>(
                        acoustic::CellIndex(grid_, lx + f.x0, ly + f.y0, lz + f.z0))] |= bit;
                }
            }
        }
        acoustic::CellToWorldCenter(grid_, p.wave.ox, p.wave.oy, p.wave.oz, fw.ox, fw.oy, fw.oz);
        const float cell = grid_.cellSize;
        const float tpr = static_cast<float>((std::max)(p.wave.ticksPerRing, 1u));
        // 波面の半径: r セル目の中心が縁の内側に入るよう +0.5。分周の位相で tick 内を補間する
        const float ringF = (p.deadTick == 0)
            ? static_cast<float>(p.wave.ring) + static_cast<float>(p.wave.phase) / tpr
            : static_cast<float>(p.simMaxRing);
        fw.radiusM = (ringF + 0.5f) * cell;
        fw.amplitude = p.wave.amplitude;
        // 到達上限は sim のもの (先読みの広げた上限ではない) = 残光の EnergyAt と同じ 0 点
        fw.maxDistM = static_cast<float>(p.simMaxRing) * cell;
        fw.ticksPerMetre = tpr / cell;
        fw.extraAgeTicks = (p.deadTick == 0) ? 0.0f : static_cast<float>(tick - p.deadTick);
        fw.active = 1;
    }
    frontActive_ = true;
    ++frontSerial_;
}

uint16_t AcousticField::FrontPreviewDistanceAt(uint32_t slot, int32_t cx, int32_t cy,
                                               int32_t cz) const
{
    if (slot >= previews_.size() || !previews_[slot].valid) {
        return kUnreached;
    }
    const WaveField& f = previews_[slot].field;
    const int32_t lx = cx - f.x0;
    const int32_t ly = cy - f.y0;
    const int32_t lz = cz - f.z0;
    if (lx < 0 || lx >= f.sx || ly < 0 || ly >= f.sy || lz < 0 || lz >= f.sz) {
        return kUnreached;
    }
    return f.dist[static_cast<size_t>(LocalIndex(f, lx, ly, lz))];
}

void AcousticField::Rebuild()
{
    if (!grid_.Valid()) {
        for (WaveField& f : fields_) {
            f = WaveField{};
        }
        return;
    }
    for (uint32_t s = 0; s < kMaxWaves; ++s) {
        Wave& w = waves_[s];
        if (w.active == 0) {
            fields_[s] = WaveField{};
            continue;
        }
        // ★増分で育てたときと同じ関数を同じ回数・同じ入力で呼ぶ (結果は memcmp で一致する)
        const uint32_t target = w.ring;
        w.ring = 0;
        SeedWave(s);
        while (w.ring < target) {
            AdvanceWaveOneRing(s);
        }
    }
    // 占有が変わった (または復元した) ので先読みも古い。次の UpdateFrontPreview で引き直す
    for (FrontPreview& p : previews_) {
        p.valid = false;
    }
}

// 発音要求が波にならなかった理由を残す (最初の 16 回だけ。sim には影響しない)
static void LogEmitDrop(const char* why, EntityID source, float wx, float wy, float wz,
                        uint64_t tick)
{
    static int sLogged = 0;
    if (sLogged >= 16) {
        return;
    }
    ++sLogged;
    MYE_LOG_WARN("[acoustic] t=%llu wave dropped (%s): source=%u at (%.1f, %.1f, %.1f)%s",
                 static_cast<unsigned long long>(tick), why, source.index,
                 static_cast<double>(wx), static_cast<double>(wy), static_cast<double>(wz),
                 sLogged == 16 ? " (further drops are not logged)" : "");
}

// 敵の声のために波を追い出したことを残す (最初の 16 回だけ。sim には影響しない)
static void LogEmitEvict(uint32_t slot, EntityID victim, EntityID agent, uint64_t tick)
{
    static int sLogged = 0;
    if (sLogged >= 16) {
        return;
    }
    ++sLogged;
    MYE_LOG_WARN("[acoustic] t=%llu wave slots full: evicted slot %u (source=%u) for agent voice (source=%u)%s",
                 static_cast<unsigned long long>(tick), slot, victim.index, agent.index,
                 sLogged == 16 ? " (further evictions are not logged)" : "");
}

// 発音元が敵 (AgentBrain を持つ生きた実体) か。Emit の優先と追い出し候補の判定で同じ式を使う
static bool IsAgentSource(World& world, EntityID e)
{
    return world.IsAlive(e) && world.GetComponent<AgentBrainComponent>(e) != nullptr;
}

bool AcousticField::Emit(EntityID source, float wx, float wy, float wz, float loudness,
                         float radiusM, uint32_t tone, uint32_t ticksPerRing, uint64_t tick,
                         uint64_t soundHint, World* agentPriority)
{
    if (!grid_.Valid() || loudness <= 0.0f || radiusM <= 0.0f) {
        return false;
    }
    int32_t cx = 0, cy = 0, cz = 0;
    if (!acoustic::WorldToCell(grid_, wx, wy, wz, cx, cy, cz)) {
        LogEmitDrop("outside the acoustic volume", source, wx, wy, wz, tick);
        return false; // ボリュームの外で鳴った音はこの場では表現しない
    }
    if (IsSolid(cx, cy, cz)) {
        // 足元が床コライダの中、は普通に起きる。26 近傍を表の順に見て最初の開セルへ寄せる
        bool moved = false;
        for (int i = 0; i < acoustic::kNeighborCount; ++i) {
            const acoustic::Neighbor& nb = acoustic::kNeighbors[i];
            if (!IsSolid(cx + nb.dx, cy + nb.dy, cz + nb.dz)) {
                cx += nb.dx;
                cy += nb.dy;
                cz += nb.dz;
                moved = true;
                break;
            }
        }
        if (!moved) {
            LogEmitDrop("origin cell and all 26 neighbours are solid", source, wx, wy, wz, tick);
            return false; // 完全に埋まっている
        }
    }

    // ★満杯なら最古を潰さず false を返す
    uint32_t slot = kMaxWaves;
    for (uint32_t s = 0; s < kMaxWaves; ++s) {
        if (waves_[s].active == 0) {
            slot = s; // 最小 index の空き = 決定論のタイブレーク
            break;
        }
    }
    if (slot == kMaxWaves && agentPriority != nullptr && IsAgentSource(*agentPriority, source)) {
        // ★敵の声だけは満杯でも捨てない。追い出すのは発音元が AgentBrain を持たない波のうち
        //   bornTick 最小 (同値は slot 最小)。判定を並列配列のフラグにしない (snapshot 復元で消える)
        uint32_t victim = kMaxWaves;
        for (uint32_t s = 0; s < kMaxWaves; ++s) {
            const Wave& v = waves_[s];
            if (IsAgentSource(*agentPriority, v.source)) {
                continue; // 敵の声どうしは追い出さない
            }
            if (victim == kMaxWaves || v.bornTick < waves_[victim].bornTick) {
                victim = s;
            }
        }
        if (victim != kMaxWaves) {
            LogEmitEvict(victim, waves_[victim].source, source, tick);
            waves_[victim] = Wave{};
            fields_[victim] = WaveField{};
            slot = victim; // 先読み (previews_) は bornTick / source の違いで UpdateFrontPreview が引き直す
        }
    }
    if (slot == kMaxWaves) {
        LogEmitDrop("all wave slots are busy", source, wx, wy, wz, tick);
        return false;
    }

    // 到達上限。float→int の変換はこの 1 式に閉じる (切り捨て)
    const uint32_t rings = static_cast<uint32_t>(radiusM / grid_.cellSize);
    Wave& w = waves_[slot];
    w = Wave{};
    w.active = 1;
    w.source = source;
    w.ox = cx;
    w.oy = cy;
    w.oz = cz;
    w.ring = 0;
    w.maxRing = std::clamp(rings, 1u, acoustic::kMaxWaveRing);
    w.ticksPerRing = std::clamp(ticksPerRing, 1u, 64u);
    w.phase = 0;
    w.amplitude = loudness;
    w.tone = tone;
    w.bornTick = tick;
    waveSoundHint_[slot] = soundHint; // 音レーンの付帯情報 (ハッシュ外)
    SeedWave(slot);
    return true;
}

void AcousticField::DrainEmitters(World& world, float dt, uint64_t tick)
{
    if (!grid_.Valid()) {
        return; // ボリュームが無ければエミッタは走査すらしない
    }
    // 発音要求 1 件。ポインタは書き戻しのハンドルにしか使わない (並べ替えのキーは entity.index)
    struct Pending {
        EntityID entity = kNullEntity;
        AcousticEmitterComponent* comp = nullptr;
        CharacterControllerComponent* cc = nullptr; // 足音 (M65c)。無ければ歩かない
        float wx = 0.0f, wy = 0.0f, wz = 0.0f;
    };
    std::vector<Pending> pend;
    const ComponentTypeId req[] = { AcousticEmitterComponent::sTypeId,
                                    WorldMatrixComponent::sTypeId };
    world.ForEachArchetype(req, [&](Archetype& arch) {
        const int ei = arch.FindTypeIndex(AcousticEmitterComponent::sTypeId);
        const int wi = arch.FindTypeIndex(WorldMatrixComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const EntityID e = arch.EntityAt(row);
            if (!IsEntityActive(world, e)) {
                continue;
            }
            Pending p;
            p.entity = e;
            p.comp = static_cast<AcousticEmitterComponent*>(arch.GetPtr(ei, row));
            // CC は同じアーキタイプに居るとは限らないので型引き。居なければ足音は出ない
            p.cc = world.GetComponent<CharacterControllerComponent>(e);
            const auto& wm =
                static_cast<const WorldMatrixComponent*>(arch.GetPtr(wi, row))->value;
            p.wx = wm.m[3][0];
            p.wy = wm.m[3][1];
            p.wz = wm.m[3][2];
            pend.push_back(p);
        }
    });
    std::sort(pend.begin(), pend.end(),
              [](const Pending& a, const Pending& b) { return a.entity.index < b.entity.index; });

    for (const Pending& p : pend) {
        AcousticEmitterComponent& em = *p.comp;
        uint64_t soundHint = 0; // 足音なら床材のハッシュ (音レーン専用。スクリプトの要求は 0)
        if (em.cooldown > 0) {
            --em.cooldown;
        }
        // ---- 足音 (M65c) ----
        // 歩幅は移動距離で測る。接地していないあいだは溜めない (着地で足音と衝撃音が二重に鳴る)
        if (em.autoFootstep && em.stepDistanceM > 0.0f && p.cc != nullptr) {
            if (!p.cc->isGrounded) {
                em.travelAccum = 0.0f;
            } else {
                const float vx = p.cc->velocity.x;
                const float vz = p.cc->velocity.z;
                em.travelAccum += std::sqrt(vx * vx + vz * vz) * dt;
                if (em.travelAccum >= em.stepDistanceM) {
                    // 余りは持ち越す (切り捨てると速度によって歩幅が伸び縮みする)
                    em.travelAccum -= em.stepDistanceM;
                    const float castDown = p.cc->height * 0.5f + 0.4f;
                    const PhysMat* mat =
                        GroundMaterialUnder(world, p.entity, p.wx, p.wy, p.wz, castDown);
                    const float loud = SelectAcousticLoudness(mat);
                    // スクリプトが同じ tick に書いた要求を踏み潰さない (明示 > 自動)
                    if (loud > 0.0f && em.pendingLoudness <= 0.0f) {
                        // M65h: 振幅係数は振幅と到達距離の両方に掛ける。0 以下は既定 1.0
                        const float gain = (em.footstepGain > 0.0f) ? em.footstepGain : 1.0f;
                        em.pendingLoudness = loud * gain;
                        em.pendingRadiusM = SelectAcousticRadiusM(mat) * gain;
                        em.pendingTone = SelectAcousticTone(mat);
                        soundHint = mat->hash; // loud > 0 なので mat は非 null
                    }
                }
            }
        }
        if (em.pendingLoudness <= 0.0f) {
            continue;
        }
        if (em.cooldown > 0) {
            em.pendingLoudness = 0.0f; // クールダウン中の要求は落とす (溜め込まない)
            continue;
        }
        const uint32_t tone = static_cast<uint32_t>(std::clamp(em.pendingTone, 0, 3));
        const uint32_t tpr = static_cast<uint32_t>(std::clamp(em.ticksPerRing, 1, 64));
        if (Emit(p.entity, p.wx, p.wy, p.wz, em.pendingLoudness, em.pendingRadiusM, tone, tpr,
                 tick, soundHint)) {
            em.cooldown = (std::max)(0, em.cooldownTicks);
        }
        em.pendingLoudness = 0.0f;
        em.pendingRadiusM = 0.0f;
    }
}

namespace acoustic {

// 「載っているだけ」の接触が支えている重さぶんの力積 (DrainImpacts と ModalAudio が共有する)
float RestingImpulse(World& world, EntityID ea, EntityID eb, float gMag, float dt)
{
    // その接触が支えている動的な質量の合計 (kinematic / 静的は 0)
    const auto dynamicMass = [&world](EntityID e) {
        const auto* rb = world.GetComponent<RigidbodyComponent>(e);
        if (rb == nullptr || rb->isKinematic) {
            return 0.0f;
        }
        return EffectiveMassWorld(world, e, *rb);
    };
    return (dynamicMass(ea) + dynamicMass(eb)) * gMag * dt * kImpactRestingMargin;
}

} // namespace acoustic

void AcousticField::DrainImpacts(World& world, const std::vector<SolidContact>& contacts, float dt,
                                 uint64_t tick)
{
    if (!grid_.Valid() || contacts.empty()) {
        return; // ボリュームが無ければ接触表を走査すらしない
    }
    // 接触キーは entity.index の対。現世代のハンドルを引く表を 1 回だけ組んで二分探索する
    std::vector<std::pair<uint32_t, EntityID>> byIndex;
    const ComponentTypeId creq[] = { ColliderComponent::sTypeId };
    world.ForEachArchetype(creq, [&](Archetype& arch) {
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const EntityID e = arch.EntityAt(row);
            byIndex.emplace_back(e.index, e);
        }
    });
    std::sort(byIndex.begin(), byIndex.end(),
              [](const std::pair<uint32_t, EntityID>& a, const std::pair<uint32_t, EntityID>& b) {
                  return a.first < b.first;
              });
    const auto lookup = [&byIndex](uint32_t index) {
        const auto it = std::lower_bound(
            byIndex.begin(), byIndex.end(), index,
            [](const std::pair<uint32_t, EntityID>& p, uint32_t v) { return p.first < v; });
        return (it != byIndex.end() && it->first == index) ? it->second : kNullEntity;
    };

    // 「載っているだけ」の力積を測るための重力。シーンの PhysicsEnvironment を見る
    // (固定 9.81 だと、重力を強くしたシーンで静止した箱が鳴り続ける)
    const PhysicsEnvironmentComponent* env = ResolvePhysicsEnvironment(world);
    const float gx = (env != nullptr) ? env->gravity.x : 0.0f;
    const float gy = (env != nullptr) ? env->gravity.y : -9.81f; // ソルバ既定と同値
    const float gz = (env != nullptr) ? env->gravity.z : 0.0f;
    const float gMag = std::sqrt(gx * gx + gy * gy + gz * gz);

    uint32_t emitted = 0;
    for (const SolidContact& c : contacts) { // ★key 昇順 (PhysicsSystem の出力規約)
        if (emitted >= kMaxImpactsPerTick) {
            break;
        }
        const EntityID ea = lookup(static_cast<uint32_t>(c.key >> 32));
        const EntityID eb = lookup(static_cast<uint32_t>(c.key & 0xFFFFFFFFu));
        if (ea.IsNull() || eb.IsNull()) {
            continue; // 1 tick 古い接触なので、消えたエンティティが混じりうる
        }
        const auto* ca = world.GetComponent<ColliderComponent>(ea);
        const auto* cb = world.GetComponent<ColliderComponent>(eb);
        const PhysMat* ma = (ca != nullptr) ? physmat::Resolve(ca->physMaterial) : nullptr;
        const PhysMat* mb = (cb != nullptr) ? physmat::Resolve(cb->physMaterial) : nullptr;
        // 結合則は max (大きいほうが勝つ)。同値なら key の小さい側 (ea) = 決定論のタイブレーク
        const float la = SelectAcousticLoudness(ma);
        const float lb = SelectAcousticLoudness(mb);
        const PhysMat* mat = (lb > la) ? mb : ma;
        const EntityID src = (lb > la) ? eb : ea;
        const float loud = SelectAcousticLoudness(mat);
        if (loud <= 0.0f) {
            continue; // 材料未割当 = 無音
        }
        const float rest = acoustic::RestingImpulse(world, ea, eb, gMag, dt);
        const float gain = acoustic::ImpactGain(c.impulse - rest);
        if (gain <= 0.0f) {
            continue;
        }
        // 振幅と到達距離の両方を gain で縮める (振幅だけだと「小さいのに遠くまで届く音」になる)
        if (Emit(src, c.px, c.py, c.pz, loud * gain, SelectAcousticRadiusM(mat) * gain,
                 static_cast<uint32_t>(SelectAcousticTone(mat)), kImpactTicksPerRing, tick,
                 mat->hash)) { // loud > 0 なので mat は非 null
            ++emitted;
        }
    }
}

bool AcousticField::TraceToOrigin(uint32_t slot, int32_t cx, int32_t cy, int32_t cz,
                                  int32_t& outX, int32_t& outY, int32_t& outZ) const
{
    if (slot >= kMaxWaves || waves_[slot].active == 0) {
        return false;
    }
    // 打ち切りは maxRing の 2 倍 + 余裕 (必ず有限で終わる)
    const uint32_t limit = waves_[slot].maxRing * 2u + 8u;
    int32_t x = cx, y = cy, z = cz;
    for (uint32_t step = 0; step < limit; ++step) {
        const uint8_t dir = ParentDirAt(slot, x, y, z);
        if (dir == kNoParent) {
            // 親が無い = 音源セルそのもの (距離 0) に辿り着いた
            outX = x;
            outY = y;
            outZ = z;
            return DistanceAt(slot, x, y, z) == 0;
        }
        if (dir >= acoustic::kNeighborCount) {
            return false;
        }
        const acoustic::Neighbor& nb = acoustic::kNeighbors[dir];
        x += nb.dx;
        y += nb.dy;
        z += nb.dz;
    }
    return false; // 親の輪 = 距離場が壊れている (起きたら伝播側のバグ)
}

void AcousticField::DeliverArrivals(uint32_t slot, const std::vector<ListenerSite>& sites,
                                    uint64_t tick, World* world)
{
    const Wave& w = waves_[slot];
    const WaveField& f = fields_[slot];
    // 今のリングで確定した距離の範囲 = [(ring-1)*11, ring*11)
    const uint32_t hi = w.ring * acoustic::kFaceCost;
    const uint32_t lo = (w.ring > 0) ? (hi - acoustic::kFaceCost) : 0u;
    for (const ListenerSite& site : sites) {
        // ★自分が出した音を自分で聞かない (忘れると全個体が永久に追跡状態になる)
        if (site.entity.index == w.source.index && site.entity.generation == w.source.generation) {
            continue;
        }
        const uint16_t d = DistanceAt(slot, site.cx, site.cy, site.cz);
        if (d == kUnreached || d < lo || d >= hi) {
            continue; // 未到達、または前のリングで既に配ってある
        }
        const float energy = acoustic::EnergyAt(d, f.maxDist, w.amplitude, grid_.cellSize);
        if (energy < site.mirror->threshold) {
            continue; // 閾値未満は「聞こえなかった」
        }
        // ★聞かない音は下の「大きいほうが勝つ」より前に落とす
        //   (後で打ち消すと、この tick に届いた別の音まで握り潰す)
        const AcousticListenerComponent& cfg = *site.mirror;
        if (!cfg.ignoreSource.IsNull() && cfg.ignoreSource == w.source) {
            continue; // 慣れた音源
        }
        if (!cfg.hearAgents && world != nullptr && world->IsAlive(w.source)
            && world->GetComponent<AgentBrainComponent>(w.source) != nullptr) {
            continue; // 敵の声を別の敵が聞かない
        }
        // 音源の位置は親方向を遡って得る (角を曲がって届いた音でも、音が通った道の先が出る)
        int32_t ox = 0, oy = 0, oz = 0;
        if (!TraceToOrigin(slot, site.cx, site.cy, site.cz, ox, oy, oz)) {
            continue;
        }
        float wx = 0.0f, wy = 0.0f, wz = 0.0f;
        acoustic::CellToWorldCenter(grid_, ox, oy, oz, wx, wy, wz);
        AcousticListenerComponent& m = *site.mirror;
        // 同じ tick に複数の波が届いたら大きいほうが勝つ (先着にするとスロット番号が行き先を決める)
        if (m.lastHeardTick == tick && m.lastLoudness >= energy) {
            continue;
        }
        m.lastHeardTick = tick;
        m.lastHeardPos = { wx, wy, wz };
        m.lastLoudness = energy;
        m.lastSourceEntity = w.source;
        m.lastTone = static_cast<int32_t>(w.tone);
    }
}

void AcousticField::Advance(World* world, uint64_t tick)
{
    if (!grid_.Valid()) {
        return;
    }
    MYE_PROFILE_SCOPE("acoustic.advance");
    // 聴者は波を進める前に 1 回だけ集める。entity.index 昇順 = 決定論のタイブレーク
    std::vector<ListenerSite> sites;
    if (world != nullptr) {
        const ComponentTypeId req[] = { AcousticListenerComponent::sTypeId,
                                        WorldMatrixComponent::sTypeId };
        world->ForEachArchetype(req, [&](Archetype& arch) {
            const int li = arch.FindTypeIndex(AcousticListenerComponent::sTypeId);
            const int wi = arch.FindTypeIndex(WorldMatrixComponent::sTypeId);
            for (uint32_t row = 0; row < arch.Count(); ++row) {
                const EntityID e = arch.EntityAt(row);
                if (!IsEntityActive(*world, e)) {
                    continue;
                }
                const auto& wm = static_cast<const WorldMatrixComponent*>(arch.GetPtr(wi, row))
                                     ->value;
                ListenerSite site;
                site.entity = e;
                if (!acoustic::WorldToCell(grid_, wm.m[3][0], wm.m[3][1], wm.m[3][2], site.cx,
                                           site.cy, site.cz)) {
                    continue; // ボリュームの外に居る聴者には何も届かない
                }
                site.mirror = static_cast<AcousticListenerComponent*>(arch.GetPtr(li, row));
                sites.push_back(site);
            }
        });
        std::sort(sites.begin(), sites.end(),
                  [](const ListenerSite& a, const ListenerSite& b) {
                      return a.entity.index < b.entity.index;
                  });
    }

    for (uint32_t s = 0; s < kMaxWaves; ++s) {
        Wave& w = waves_[s];
        if (w.active == 0) {
            continue;
        }
        ++w.phase;
        if (w.phase < w.ticksPerRing) {
            continue; // 分周中。伝播速度 = cellSize * 60 / ticksPerRing [m/s]
        }
        w.phase = 0;
        if (w.ring >= w.maxRing) {
            // 最終リングを ticksPerRing のあいだ見せてから消す
            w = Wave{};
            fields_[s] = WaveField{};
            continue;
        }
        AdvanceWaveOneRing(s);
        // ★同じループの中で配る (進めたばかりの dist 配列を、残光と同じ EnergyAt で読む)
        if (!sites.empty()) {
            DeliverArrivals(s, sites, tick, world);
        }
    }
}

// ---- 残光ボリューム (M65d) ---------------------------------------------------------
//
// ★ここから下は描画レーンだけを触る (sim 状態 waves_ は書かない。AcousticSelfTest (16) が固定)

void AcousticField::WriteShell(uint32_t slot, int32_t cx, int32_t cy, int32_t cz, uint32_t dist)
{
    const int64_t cells = grid_.CellCount();
    if (cells <= 0) {
        return;
    }
    // 確保は初回の書き込みまで遅らせる (一度も音が鳴っていないシーンでは 0 バイト)
    if (static_cast<int64_t>(glow_.size()) != cells) {
        glow_.assign(static_cast<size_t>(cells), 0u);
    }
    const Wave& w = waves_[slot];
    const float e = acoustic::EnergyAt(dist, fields_[slot].maxDist, w.amplitude, grid_.cellSize);
    const uint8_t v = acoustic::EncodeGlow(e);
    if (v == 0) {
        return; // 遠すぎて符号化しても 0 (visualSerial_ を無駄に進めない)
    }
    uint8_t& dst = glow_[static_cast<size_t>(acoustic::CellIndex(grid_, cx, cy, cz))];
    if (v > dst) {
        dst = v;
        visualActive_ = true;
        ++visualSerial_;
    }
}

void AcousticField::DecayVisual(float perTick)
{
    if (!visualActive_ || glow_.empty()) {
        return; // 光っていないフレームは glow_ を舐めない
    }
    // (0,1) の外は既定へ倒す (1 以上は永久に残る)
    const float keep = (perTick > 0.0f && perTick < 1.0f) ? perTick : acoustic::kGlowDecayPerTick;
    bool any = false;
    for (uint8_t& v : glow_) {
        if (v == 0) {
            continue;
        }
        // ★切り捨てにする (四捨五入だと v=255, keep=0.999 が 255 のまま永久に消えない)
        v = static_cast<uint8_t>(static_cast<float>(v) * keep);
        any = any || (v != 0);
    }
    visualActive_ = any;
    ++visualSerial_;
}

void AcousticField::ResetVisual()
{
    if (!glow_.empty()) {
        glow_.clear();
        glow_.shrink_to_fit();
    }
    visualActive_ = false;
    ++visualSerial_;
    // 解析的な波面も同じ描画レーン。巻き戻し / シーン遷移で一緒に捨てる
    previews_.clear();
    front_.clear();
    front_.shrink_to_fit();
    for (FrontWave& fw : frontWaves_) {
        fw = FrontWave{};
    }
    frontActive_ = false;
    ++frontSerial_;
}

uint16_t AcousticField::DistanceAt(uint32_t slot, int32_t cx, int32_t cy, int32_t cz) const
{
    if (slot >= kMaxWaves || waves_[slot].active == 0) {
        return kUnreached;
    }
    const WaveField& f = fields_[slot];
    const int32_t lx = cx - f.x0;
    const int32_t ly = cy - f.y0;
    const int32_t lz = cz - f.z0;
    if (lx < 0 || lx >= f.sx || ly < 0 || ly >= f.sy || lz < 0 || lz >= f.sz) {
        return kUnreached;
    }
    return f.dist[static_cast<size_t>(LocalIndex(f, lx, ly, lz))];
}

uint8_t AcousticField::ParentDirAt(uint32_t slot, int32_t cx, int32_t cy, int32_t cz) const
{
    if (slot >= kMaxWaves || waves_[slot].active == 0) {
        return kNoParent;
    }
    const WaveField& f = fields_[slot];
    const int32_t lx = cx - f.x0;
    const int32_t ly = cy - f.y0;
    const int32_t lz = cz - f.z0;
    if (lx < 0 || lx >= f.sx || ly < 0 || ly >= f.sy || lz < 0 || lz >= f.sz) {
        return kNoParent;
    }
    return f.parentDir[static_cast<size_t>(LocalIndex(f, lx, ly, lz))];
}
} // namespace mye
