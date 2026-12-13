//====================================================================================
//                          UIEvents.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          UI のイベント配線 (UIEvents) の発火の組み立て
//====================================================================================
#include "Engine/Engine/UI/UIEvents.h"

#include <cstring>
#include <string_view>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Core/Util/Hash.h"
#include "Engine/Engine/UI/UIInteraction.h"

namespace mye {
namespace uievents {

uint64_t NameHashOf(const char (&message)[64])
{
    return HashStr(std::string_view(message, strnlen(message, sizeof(message))));
}

EntityID SourceOf(const UIInteractionState& state, const uiinteract::TickEvents& events, int32_t eventKind)
{
    switch (eventKind) {
    case kUIEventClick:
        return state.clicked;
    case kUIEventValueChanged:
        return state.changed;
    case kUIEventSubmit:
        return events.submitted;
    case kUIEventEndEdit:
        return events.endEdited;
    default:
        return kNullEntity;
    }
}

void Collect(World& world, const UIInteractionState& state, const uiinteract::TickEvents& events,
             std::vector<Fired>& out)
{
    // 出来事の種別の昇順 (kUIEventClick..kUIEventEndEdit)。同じ要素が複数の出来事を起こした tick
    // (Toggle のクリックは clicked と changed の両方が立つ) も、種別の順 → 配線の並びの順で固定
    for (int32_t kind = kUIEventClick; kind < kUIEventKindCount; ++kind) {
        const EntityID source = SourceOf(state, events, kind);
        if (source.IsNull() || !world.IsAlive(source)) {
            continue;
        }
        const auto* wiring = world.GetComponent<UIEventsComponent>(source);
        if (wiring == nullptr) {
            continue;
        }
        for (const UIEventsComponent::Binding& b : wiring->bindings) {
            if (b.event != kind || b.message[0] == '\0') {
                continue;
            }
            Fired f;
            f.from = source;
            f.target = b.target.IsNull() ? source : b.target;
            f.nameHash = NameHashOf(b.message);
            f.value = b.value;
            f.targetAlive = world.IsAlive(f.target);
            out.push_back(f);
        }
    }
}

} // namespace uievents
} // namespace mye
