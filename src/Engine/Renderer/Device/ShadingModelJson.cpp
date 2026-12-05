//====================================================================================
//                          ShadingModelJson.cpp
//  MyEngine/ 秋田蓮音                                                      12/03/2026
//                                          .mat.json の shadingModel を読む唯一の規則
//====================================================================================
#include "Engine/Renderer/Device/ShadingModelJson.h"

#include <string>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Renderer/Device/ShadingModel.h"

namespace mye {

int32_t ParseShadingModelJson(const nlohmann::json& root)
{
    constexpr const char* kKey = "shadingModel";
    if (!root.contains(kKey)) {
        return static_cast<int32_t>(ShadingModel::DefaultLit);
    }
    const nlohmann::json& node = root[kKey];
    if (node.is_string()) {
        const std::string& name = node.get_ref<const std::string&>();
        for (int32_t i = 0; i < kShadingModelCount; ++i) {
            if (name == kShadingModelJsonNames[i]) {
                return i;
            }
        }
    }
    // 番号では受けない: 番号は内部表現で、.mat.json は名前で書く (並べ替えに強くするため)。
    // dump は不正 UTF-8 で投げないよう置換ハンドラを明示する (ReflectionClassJson.cpp と同じ)
    MYE_LOG_WARN("material: %s=%s is not a known shading model; using defaultLit", kKey,
                 node.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).c_str());
    return static_cast<int32_t>(ShadingModel::DefaultLit);
}

} // namespace mye
