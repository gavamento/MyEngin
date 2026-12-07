//====================================================================================
//                          RenderGroups.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          描画グループの判定の実装
//====================================================================================
#include "Engine/Engine/Scene/RenderGroups.h"

#include "Engine/Core/Ecs/World.h"

namespace mye::RenderGroups {

namespace {
// マスクは下位 8 ビットだけが意味を持つ (保存ファイルに範囲外のビットが混ざっても無視する)
constexpr uint32_t kMaskBits = 0xFFu;
} // namespace

uint8_t OwnMask(World& world, EntityID e)
{
    const auto* g = world.GetComponent<RenderGroupComponent>(e);
    return (g != nullptr) ? static_cast<uint8_t>(g->mask & kMaskBits) : uint8_t{ 0 };
}

uint8_t EffectiveMask(World& world, EntityID e)
{
    uint8_t mask = 0;
    for (EntityID cur = e; !cur.IsNull(); cur = world.GetParent(cur)) {
        mask = static_cast<uint8_t>(mask | OwnMask(world, cur));
    }
    return mask;
}

bool AnyInWorld(World& world)
{
    bool any = false;
    const ComponentTypeId req[] = { RenderGroupComponent::sTypeId };
    world.ForEachArchetype(req, [&](Archetype& a) { any = any || a.Count() != 0; });
    return any;
}

} // namespace mye::RenderGroups
