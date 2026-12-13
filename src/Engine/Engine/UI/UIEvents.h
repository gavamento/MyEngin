//====================================================================================
//                          UIEvents.h
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          UI のイベント配線 (UIEvents) を発火するメッセージの列に起こす
//====================================================================================
#pragma once
// UIEvents (M111n)。その tick の UI の出来事 (UIInteractionState.clicked / changed と TickEvents の
// submitted / endEdited) を、出来事が起きた要素の UIEventsComponent の並びどおりにメッセージへ起こす純関数。
// 積み先 (ScriptMessage のキュー) と配達は TickRunner が持つ — ここは World と UI の状態だけを読み、何も書かない。
// ★決定論: 出来事の源は clicked → changed → submitted → endEdited の固定順、同じ要素の中は配線の並び順。
//   ハッシュコンテナも entity.index の走査も使わない。
#include <cstdint>
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

class World;
struct UIInteractionState;
namespace uiinteract {
struct TickEvents;
}

namespace uievents {

// 1 件の発火。配達の前に TickRunner が ScriptMessage へ写す
struct Fired {
    EntityID from = kNullEntity;   // 出来事が起きた UI 要素 (OnMessage の from)
    EntityID target = kNullEntity; // 解決済みの呼び先 (配線の target が null なら from)
    uint64_t nameHash = 0;         // MyeNameHash(message)
    int32_t value = 0;
    bool targetAlive = true;       // false = 呼び先が消えている (配達しても届かない。TickRunner が WARN する)
};

// そのイベント種別 (kUIEvent*) の出来事を起こした要素。無ければ null
EntityID SourceOf(const UIInteractionState& state, const uiinteract::TickEvents& events, int32_t eventKind);

// この tick の発火を out へ追記する (out は呼び側がクリアする)。event == kUIEventNone の件と message が空の件は飛ばす
void Collect(World& world, const UIInteractionState& state, const uiinteract::TickEvents& events,
             std::vector<Fired>& out);

// message (UTF-8、64 バイトの固定長) の名前ハッシュ。MyeNameHash (Shared/ScriptAPI.h) と同じ値
uint64_t NameHashOf(const char (&message)[64]);

} // namespace uievents
} // namespace mye
