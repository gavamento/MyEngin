#pragma once
#include <cstdint>

#include "Engine/Core/Ecs/EntityID.h"
#include "Shared/MathPod.h" // MyeEntityId

namespace mye {

// エンジンの EntityID → スクリプト ABI の MyeEntityId。
// C++ スクリプトのホスト (ScriptHost)・C# のホスト (ManagedHost)・API 表 (EngineApiTable) が共有する
inline MyeEntityId ToShared(EntityID id)
{
    return { id.index, id.generation };
}

// Start 済みインスタンスの識別子 (M64b)。背景: docs/history/audio-acoustic-ui-script.md「Script/ScriptKeys.h」
// ★エンティティ ID だけでは足りない (同じエンティティの 2 つ目のスクリプトの Start() が呼ばれなくなる)。
//   エンティティ側が 64bit を使い切っているので 2 語持つ
struct ScriptStartedKey {
    uint64_t entity = 0; // index<<32 | generation
    uint64_t script = 0; // そのスクリプト型の ComponentTypeId

    friend bool operator<(const ScriptStartedKey& a, const ScriptStartedKey& b)
    {
        return (a.entity != b.entity) ? (a.entity < b.entity) : (a.script < b.script);
    }
    friend bool operator==(const ScriptStartedKey& a, const ScriptStartedKey& b)
    {
        return a.entity == b.entity && a.script == b.script;
    }
};

// ★C++ と C# の両ホストがこの 1 本でキーを作る (ホストごとにコピーを持たない)
inline ScriptStartedKey MakeScriptStartedKey(EntityID e, uint64_t scriptType)
{
    ScriptStartedKey k;
    k.entity = (static_cast<uint64_t>(e.index) << 32) | e.generation;
    k.script = scriptType;
    return k;
}

} // namespace mye
