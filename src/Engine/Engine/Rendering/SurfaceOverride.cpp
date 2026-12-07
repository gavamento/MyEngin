//====================================================================================
//                          SurfaceOverride.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          表面の上書きの解決・派生マテリアルの鍵の実装
//====================================================================================
#include "Engine/Engine/Rendering/SurfaceOverride.h"

#include "Engine/Core/Util/Hash.h"

namespace mye {

bool SurfaceOverrideScopeMatches(const FxStackEntry& entry, uint64_t tagMask, uint8_t groupMask)
{
    switch (entry.scope) {
    case SurfaceScope::All:
        return true;
    case SurfaceScope::Tag:
        return entry.tag >= 0 && entry.tag <= kFxStackMaxTag && ((tagMask >> entry.tag) & 1u) != 0;
    case SurfaceScope::Group:
        return entry.group >= 1 && entry.group <= kFxStackMaxGroup
            && ((static_cast<uint32_t>(groupMask) >> (entry.group - 1)) & 1u) != 0;
    default:
        return false;
    }
}

SurfaceOverrideResolution ResolveSurfaceOverride(std::span<const FxStackEntry> passes,
                                                 const SurfaceOverrideItem& item, bool skinSurfaceSupported)
{
    SurfaceOverrideResolution result;
    for (size_t i = 0; i < passes.size(); ++i) {
        const FxStackEntry& entry = passes[i];
        if (entry.kind != FxStackKind::Surface || !entry.enabled || !entry.valid) {
            continue;
        }
        if (!SurfaceOverrideScopeMatches(entry, item.tagMask, item.groupMask)) {
            continue;
        }
        if (item.skinned && !skinSurfaceSupported) {
            result.skinExcluded = true;
            continue;
        }
        if (item.customSurface && !entry.includeCustomSurface) {
            result.customExcluded = true;
            continue;
        }
        result.entry = static_cast<int>(i); // 後の行が勝つ
    }
    if (result.entry >= 0) {
        // 勝者がいるアイテムは「除外された」とは数えない (別の行が掛かっている)
        result.skinExcluded = false;
        result.customExcluded = false;
    }
    return result;
}

uint64_t DerivedSurfaceKey(uint32_t viewKey, uint64_t docIdentity, uint64_t entryIdHash, AssetID baseMaterial)
{
    uint64_t h = HashStr("M109.derivedSurface");
    h = HashCombine(h, viewKey);
    h = HashCombine(h, docIdentity);
    h = HashCombine(h, entryIdHash);
    h = HashCombine(h, baseMaterial.value);
    return h;
}

SurfaceOverrideParams MakeSurfaceOverrideParams(const FxStackEntry& entry, const std::wstring& assetsRoot)
{
    SurfaceOverrideParams params;
    params.shaderName = entry.shader;
    params.properties = entry.properties;
    params.inheritBase = entry.inheritBase;
    params.forceTransparent = entry.forceTransparent;
    params.boundsPadding = entry.boundsPadding;
    params.doubleSided = entry.doubleSided;
    params.assetsRoot = assetsRoot;
    return params;
}

} // namespace mye
