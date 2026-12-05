#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

class World;

// Transform 階層更新 (engine_spec.md 4.4)。
// 背景: docs/history/engine-core.md「TransformSystem.h — 並列化と比較スキップ」
// 深度でソートされた線形配列を先頭から走査してワールド行列を更新する (再帰なし)。
// 配列は構造変更時のみ再構築する (dirty フラグ)。
//
// M25 並列化: 深度レベルを順に処理し、各レベル内を JobSystem で並列化する (レベル間はバリア)。
// 各エンティティは自分の WorldMatrix だけを書くので、直列とビット一致する。
//
// M51c 比較スキップ: 前回 TRS (10 float) を側テーブルに保持し、ビット比較で不変 + 親も今 tick 不変なら
// ワールド行列を前回値のまま温存する。
// ★前提: WorldMatrixComponent の書き手は本システムだけ (他は全て const 読み)。構造変更は必ず
//   HierarchyDirty → Rebuild を通り、側テーブルを全無効化する。
// World::SimCacheEnabled() == false で全件再計算に素通しする (A/B ゲート)
class TransformSystem {
public:
    void Update(World& world);

    // 直近 Update の再計算/スキップ件数 (M51c の selftest / プロファイル用)
    struct Stats {
        uint32_t computed = 0;
        uint32_t skipped = 0;
    };
    const Stats& LastStats() const { return stats_; }

private:
    void Rebuild(World& world);
    void UpdateCached(World& world, EntityID e);

    std::vector<EntityID> sorted_; // (depth, EntityID.index) 昇順
    // sorted_ 内の深度レベル境界 [begin,end)。Rebuild で算出 (同深度は連続)。
    std::vector<std::pair<size_t, size_t>> levels_;

    // ---- M51c: 比較スキップの側テーブル (EntityID.index 添字、Rebuild で全無効化) ----
    struct TrsBits {
        float v[10]; // LocalTransform の position(3) + rotation(4) + scale(3) 生ビット
    };
    static constexpr uint8_t kSlotValid = 1;   // lastTrs_[i] が有効
    static constexpr uint8_t kSlotChanged = 2; // 今 tick 再計算した (子の据え置き判定に使う)
    std::vector<TrsBits> lastTrs_;
    // 並列時も各エンティティは自分のスロットだけを書く (親のスロットは前レベルの値を読むだけ)
    std::vector<uint8_t> state_;
    Stats stats_;
};

} // namespace mye
