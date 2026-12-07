//====================================================================================
//                          PropertiesWidget.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          Properties DSL のスキーマ駆動ウィジェット (Inspector とルック窓が共有)
//====================================================================================
#include "Editor/Widgets/PropertiesWidget.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <string>
#include <system_error>
#include <variant>
#include <vector>

#include "Engine/Core/Localization/Localization.h"
#include "Engine/Engine/Asset/AssetDatabase.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/ImGui/ImGuiTheme.h"
#include "Engine/Renderer/Shader/ShaderManager.h"

#include "imgui.h"

namespace mye {
namespace {

// 値の辞書に無いプロパティはスキーマの既定値で読む (Draw と同じ規則)
PropValue EffectiveValue(const PropertySchema& prop, const std::unordered_map<std::string, PropValue>& values)
{
    const auto it = values.find(prop.name);
    switch (prop.type) {
    case PropType::Float:
    case PropType::Range:
        if (it != values.end() && std::holds_alternative<float>(it->second)) {
            return it->second;
        }
        return prop.defaultFloat;
    case PropType::Color:
    case PropType::Vector:
        if (it != values.end() && std::holds_alternative<std::array<float, 4>>(it->second)) {
            return it->second;
        }
        return prop.defaultVec4;
    case PropType::Tex2D:
        if (it != values.end() && std::holds_alternative<std::string>(it->second)) {
            return it->second;
        }
        return prop.defaultTex.empty() ? std::string("white") : prop.defaultTex;
    }
    return prop.defaultFloat;
}

bool SamePropValue(const PropValue& a, const PropValue& b)
{
    return a == b;
}

} // namespace

const PropertyParseResult& GetOrFetchPropertySchema(EngineContext& ctx, const std::string& shaderName,
                                                    PropertySchemaCache& cache)
{
    // shaders 未設定 / シェーダ未選択はキャッシュせず毎回空スキーマ (元々パースを伴わない)
    static const PropertyParseResult kEmpty = ParseProperties(std::string_view{});
    if (!ctx.shaders || shaderName.empty()) {
        return kEmpty;
    }
    // shaderName だけでなく解決先ファイルの更新時刻もキャッシュ鍵にする (ホットリロードで Properties が変わる)
    return cache.GetOrFetch(shaderName, ctx.shaders->ResolveShaderPath(shaderName),
                            [&]() { return ctx.shaders->FetchPropertySchema(shaderName); });
}

bool DrawPropertiesEditor(EngineContext& ctx, const PropertyParseResult& schema,
                          std::unordered_map<std::string, PropValue>& values, const char* idScope,
                          const std::function<std::string(uint64_t)>& texAssetEncode,
                          const std::unordered_map<std::string, PropValue>* baseline)
{
    namespace fs = std::filesystem;
    const std::unordered_map<std::string, PropValue> valuesBefore = values;
    ImGui::PushID(idScope);
    const bool hasSchema = schema.ok && !schema.properties.empty();

    if (hasSchema) {
        // スキーマ順にウィジェット描画
        for (const auto& prop : schema.properties) {
            // [HideInInspector] はスキップ
            if (prop.attr.hideInInspector) {
                continue;
            }
            // [Header(name)] 行: name.empty() && cbOffset == -1
            if (prop.name.empty() && prop.cbOffset == -1) {
                if (!prop.attr.header.empty()) {
                    ImGui::SeparatorText(prop.attr.header.c_str());
                }
                continue;
            }

            ImGui::PushID(prop.name.c_str());
            const char* label =
                prop.displayName.empty() ? prop.name.c_str() : prop.displayName.c_str();
            const ImVec2 rowTop = ImGui::GetCursorScreenPos();

            switch (prop.type) {
            case PropType::Float: {
                float v = prop.defaultFloat;
                auto it = values.find(prop.name);
                if (it != values.end()) {
                    if (const float* fp = std::get_if<float>(&it->second)) {
                        v = *fp;
                    }
                }
                ImGui::SetNextItemWidth(160.0f);
                if (ImGui::DragFloat(label, &v, 0.01f)) {
                    values[prop.name] = v;
                }
                break;
            }
            case PropType::Range: {
                float v = prop.defaultFloat;
                auto it = values.find(prop.name);
                if (it != values.end()) {
                    if (const float* fp = std::get_if<float>(&it->second)) {
                        v = *fp;
                    }
                }
                ImGui::SetNextItemWidth(160.0f);
                if (ImGui::SliderFloat(label, &v, prop.attr.rangeMin, prop.attr.rangeMax)) {
                    values[prop.name] = v;
                }
                break;
            }
            case PropType::Color: {
                using Vec4 = std::array<float, 4>;
                Vec4 v = prop.defaultVec4;
                auto it = values.find(prop.name);
                if (it != values.end()) {
                    if (const Vec4* vp = std::get_if<Vec4>(&it->second)) {
                        v = *vp;
                    }
                }
                ImGuiColorEditFlags flags =
                    ImGuiColorEditFlags_Float | ImGuiColorEditFlags_DisplayRGB;
                if (prop.attr.isHDR) {
                    flags |= ImGuiColorEditFlags_HDR;
                }
                if (ImGui::ColorEdit4(label, v.data(), flags)) {
                    values[prop.name] = v;
                }
                break;
            }
            case PropType::Vector: {
                using Vec4 = std::array<float, 4>;
                Vec4 v = prop.defaultVec4;
                auto it = values.find(prop.name);
                if (it != values.end()) {
                    if (const Vec4* vp = std::get_if<Vec4>(&it->second)) {
                        v = *vp;
                    }
                }
                ImGui::SetNextItemWidth(220.0f);
                if (ImGui::DragFloat4(label, v.data(), 0.01f)) {
                    values[prop.name] = v;
                }
                break;
            }
            case PropType::Tex2D: {
                // 現在値 (string: ビルトイン名 / GUID の文字列表現)
                std::string cur = prop.defaultTex.empty() ? "white" : prop.defaultTex;
                auto it = values.find(prop.name);
                if (it != values.end()) {
                    if (const std::string* sp = std::get_if<std::string>(&it->second)) {
                        cur = *sp;
                    }
                }

                // ラベル + ピッカーボタン (mat の texPicker 流儀)
                ImGui::TextUnformatted(label);
                ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.35f);
                const std::string popId = std::string("##tex_") + prop.name;
                if (ImGui::Button(cur.c_str(), ImVec2(-1, 0))) {
                    ImGui::OpenPopup(popId.c_str());
                }
                if (ImGui::BeginPopup(popId.c_str())) {
                    // ビルトイン名
                    for (const char* bn : { "white", "black", "gray", "bump" }) {
                        if (ImGui::Selectable(bn)) {
                            values[prop.name] = std::string(bn);
                        }
                    }
                    ImGui::Separator();
                    // プロジェクト assets からテクスチャを列挙
                    if (!ctx.assetsRoot.empty()) {
                        std::error_code ec2;
                        for (const auto& e :
                             fs::recursive_directory_iterator(ctx.assetsRoot, ec2)) {
                            if (!e.is_regular_file(ec2)) {
                                continue;
                            }
                            const std::wstring wp = e.path().wstring();
                            if (AssetDatabase::IsMetaPath(wp)
                                || AssetDatabase::ClassifyPath(wp) != AssetType::Texture) {
                                continue;
                            }
                            ImGui::PushID(WideToUtf8(wp).c_str());
                            const std::string rel =
                                WideToUtf8(fs::relative(e.path(), ctx.assetsRoot, ec2).wstring());
                            if (ImGui::Selectable(rel.c_str())) {
                                const uint64_t guid = AssetDatabase::EnsureMeta(wp);
                                values[prop.name] = texAssetEncode(guid);
                            }
                            ImGui::PopID();
                        }
                    }
                    ImGui::EndPopup();
                }
                break;
            }
            } // switch

            // 基準 (適用中) と違う値の行の左端に印 (Unity の上書き印と同じ考え方)
            if (baseline != nullptr
                && !SamePropValue(EffectiveValue(prop, values), EffectiveValue(prop, *baseline))) {
                const float rowBottom = ImGui::GetCursorScreenPos().y - ImGui::GetStyle().ItemSpacing.y;
                ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(rowTop.x - 7.0f, rowTop.y),
                                                          ImVec2(rowTop.x - 5.0f, rowBottom),
                                                          ImGui::ColorConvertFloat4ToU32(themeColor::Accent));
            }
            ImGui::PopID();
        }
    } else if (!values.empty()) {
        // スキーマ未取得の場合はフォールバック: JSON キー列挙 (シェーダ不在・パース失敗)
        std::vector<std::string> keys;
        keys.reserve(values.size());
        for (const auto& kv : values) {
            keys.push_back(kv.first);
        }
        std::sort(keys.begin(), keys.end());
        for (const std::string& key : keys) {
            PropValue& val = values[key];
            ImGui::PushID(key.c_str());
            if (std::holds_alternative<float>(val)) {
                float v = std::get<float>(val);
                ImGui::SetNextItemWidth(160.0f);
                if (ImGui::DragFloat(key.c_str(), &v, 0.01f)) {
                    val = v;
                }
            } else if (std::holds_alternative<std::array<float, 4>>(val)) {
                auto& arr = std::get<std::array<float, 4>>(val);
                ImGui::SetNextItemWidth(200.0f);
                ImGui::ColorEdit4(key.c_str(), arr.data(),
                                 ImGuiColorEditFlags_Float | ImGuiColorEditFlags_DisplayRGB);
            } else if (std::holds_alternative<std::string>(val)) {
                std::string sv = std::get<std::string>(val);
                ImGui::TextUnformatted(key.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("[tex] %s", sv.c_str());
            }
            ImGui::PopID();
        }
    } else {
        ImGui::TextDisabled("(no properties)");
    }
    ImGui::PopID();
    return values != valuesBefore;
}


} // namespace mye
