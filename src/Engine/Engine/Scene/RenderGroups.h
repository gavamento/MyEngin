//====================================================================================
//                          RenderGroups.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          描画グループ (見た目専用の 8 ビット印) の判定
//====================================================================================
#pragma once
#include <cstdint>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

class World;

// RenderGroupComponent の判定。描画専用 (WorldHash・リプレイには入らない)。
// 規則はここの 1 本きり: 表面の上書き・ポストの物単位・エディタの表示が同じ関数を見る
namespace RenderGroups {

constexpr int kGroupCount = 8;

// グループ番号 (1..8) → ビット。範囲外は 0 = どのグループとも一致しない
constexpr uint8_t BitOf(int32_t group)
{
    return (group >= 1 && group <= kGroupCount) ? static_cast<uint8_t>(1u << static_cast<uint32_t>(group - 1)) : uint8_t{ 0 };
}

// 自分のマスク (RenderGroupComponent が無ければ 0)
uint8_t OwnMask(World& world, EntityID e);

// 自分 + 祖先すべての OR。モデルのルートに付ければ子孫のメッシュ全部に効く (Tags::EffectiveMask と同じ走り方)
uint8_t EffectiveMask(World& world, EntityID e);

// 1 つでも RenderGroupComponent を持つエンティティがあるか。無ければ EffectiveMask は常に 0 なので、
// 描画側は祖先を辿らずに済む (存在の門)
bool AnyInWorld(World& world);

} // namespace RenderGroups
} // namespace mye
