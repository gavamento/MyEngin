//====================================================================================
//                          XpbdBackend.h
//  MyEngine/ 秋田蓮音                                                      08/27/2026
//                                          XPBD 変形体の粒子池（ECS 外 sim 状態の 2 例目）
//====================================================================================
#pragma once
#include <cstdint>
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

class World;

// XPBD 変形体 (ロープ / 布 / ソフトボディ) の粒子池 (M60'b、計画 supple-weaving-loom)。
// ECS 外の sim 状態 (粒子数がオーサリング依存で可変なのでコンポーネントに置けない)。
// ★sim 状態は 3 点セットで運ぶ: 池 (ここ) + ハッシュ節 (WorldHasher の HashXpbdPools) +
//   snapshot 節 (SimSnapshot)。片方だけ足すと「リプレイは通るのに巻き戻しで割れる」
// ここは状態だけを持つ。ソルバは XpbdSolver にあり、PhysicsSystem のサブステップが呼ぶ
// 背景: docs/history/physics-replay.md「Physics/Xpbd/XpbdBackend.h — 池を ECS の外に置いた理由」
class XpbdBackend {
public:
    // 池の種別。★値はハッシュと blob に生で入るので変更・並べ替え不可 (追加は末尾)
    enum class PoolKind : uint32_t { Rope = 0, Cloth = 1, SoftBody = 2 };

    // 1 コンポーネント = 1 池。粒子は SoA。
    // ★member を足したら HashXpbdPools と SimSnapshot の Write/ReadXpbd へ同時に足し、
    //   kSimSnapshotVersion も bump する
    struct Pool {
        EntityID owner = kNullEntity;
        uint32_t kind = 0; // PoolKind (blob へ生バイトで書くので enum にしない)
        // 粒子状態 (全てハッシュ + snapshot 対象)
        std::vector<float> px, py, pz;          // 位置 (ワールド)
        std::vector<float> vx, vy, vz;          // 速度
        std::vector<float> prevX, prevY, prevZ; // substep 冒頭の位置 (XPBD の速度更新用)
        std::vector<float> invMass;             // 逆質量。0 = ピン留め
        // 距離拘束。rest は塑性 (M60'l) が書き換えるので導出値ではなく状態
        std::vector<uint32_t> ca, cb; // 粒子 index のペア
        std::vector<float> rest;      // 自然長
        // ---- 終端アタッチ (M60'd) ----
        // connectedEntity が剛体に初めて解決された tick に、末尾粒子位置を剛体の質量中心系ローカルへ
        // 焼く (attachL* = COM → アンカー)。connectedEntity が消えると attachValid=0 へ戻り、再解決で焼き直す。
        // ★導出値ではなく状態 — 毎 tick 引き直すとドリフトし、snapshot 復元後の再シムも割れる
        uint32_t attachValid = 0;
        float attachLx = 0.0f, attachLy = 0.0f, attachLz = 0.0f;
    };

    // コンポーネントの有無から池を生成/破棄する (owner.index 昇順を維持)。PhysicsSystem::Update の
    // 先頭から毎 tick 呼ばれる。Rope の生成/破棄/組み直し + 始端ピンの追従。
    // ★組み直し条件は「粒子数の不一致」だけ (snapshot 復元直後の Sync が復元された池を壊さないため)
    void Sync(World& world);

    // シーン遷移時の全消し (TickRunner の LoadScene 反映ブロックから呼ばれる)
    void Reset() { pools_.clear(); }

    const std::vector<Pool>& Pools() const { return pools_; }
    // 可変アクセス。書き換えてよいのは SimSnapshot / セルフテスト / 物理ソルバの 3 者だけ
    std::vector<Pool>& PoolsForSnapshot() { return pools_; }

private:
    std::vector<Pool> pools_; // owner.index 昇順 (決定論)
};

} // namespace mye
