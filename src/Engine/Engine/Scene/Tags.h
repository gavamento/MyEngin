//====================================================================================
//                          Tags.h
//  MyEngin/ 秋田蓮音                                                       09/17/2026
//                                          汎用タグの判定と検索 (sim / 描画 / スクリプト共通)
//====================================================================================
#pragma once
#include <cstdint>
#include <vector>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

class World;

// 背景: docs/history/engine-core.md「Tags.h / TagNames.h — 汎用タグの規則」
// 汎用タグ (TagComponent) の判定と検索。★規則はここの 1 本きり
// (スクリプトの ABI / 描画の RT フィルタ / エディタの表示が同じ関数を見る)
namespace Tags {

// タグ番号 → ビット。範囲外 (負 / kMaxTags 以上) は 0 = どのタグとも一致しない
constexpr uint64_t BitOf(int32_t tagIndex)
{
    return (tagIndex >= 0 && tagIndex < kMaxTags) ? (1ull << static_cast<uint32_t>(tagIndex)) : 0ull;
}

// 自分のタグ集合 (TagComponent が無ければ 0)
uint64_t OwnMask(World& world, EntityID e);

// 自分のタグ集合を差し替える。**0 なら TagComponent 自体を外す**。
// ★「mask=0 のコンポーネント」と「コンポーネント無し」を 1 状態に寄せるための 1 本。保存側は
//   非ゼロのときだけ "tagMask" を書き (SceneSerializer)、ハッシュも非ゼロのときだけ畳む
//   (WorldHasher) ので、実体だけが 2 状態を持つと「タグを付けて外しただけ」でアーキタイプが
//   食い違う。エディタ / シリアライザ / プレハブの復元がここを通ることで 3 者が揃う
void SetOwnMask(World& world, EntityID e, uint64_t mask);

// 自分 + 祖先すべてのタグ集合の OR。
// 描画 (RT のフィルタ) はこちらを使う (モデルのルートに付けたタグを子孫のメッシュに効かせる)。
// スクリプトの HasTag は OwnMask を使う (継承込みだと、敵の子に付いた武器まで「敵」になる)
uint64_t EffectiveMask(World& world, EntityID e);

// フィルタ判定。filterMask == 0 は「制限なし」= 常に true (既定 = 従来の挙動)。
// 非 0 なら、mask がフィルタのどれか 1 つでも持っていれば true
constexpr bool PassesFilter(uint64_t mask, uint64_t filterMask)
{
    return filterMask == 0 || (mask & filterMask) != 0;
}

// tagIndex を自分で持つ生存エンティティを EntityID の index 昇順で集める。
// ★index 昇順に固定する (アーキタイプ内の行順は履歴で変わるので、復元や再シムで答えがずれる。規則 7)
void FindEntitiesWithTag(World& world, int32_t tagIndex, std::vector<EntityID>& out);

} // namespace Tags
} // namespace mye
