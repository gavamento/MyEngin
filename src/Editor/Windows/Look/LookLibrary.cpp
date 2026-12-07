//====================================================================================
//                          LookLibrary.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ルック窓のライブラリ表と「複製して自作にする」の実装
//====================================================================================
#include "Editor/Windows/Look/LookLibrary.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Engine/Scene/TagNames.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Shader/ShaderManager.h"

namespace mye {

namespace fs = std::filesystem;

namespace {

bool HasSuffix(const std::string& s, const char* suffix)
{
    const std::string suf = suffix;
    return s.size() > suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

} // namespace

std::string ShaderNameOf(const LookLibraryItem& item)
{
    return item.shortName + (item.kind == LookItemKind::Surface ? ".surface" : ".post");
}

bool ShaderKindOf(const std::string& shaderName, LookItemKind& kind)
{
    if (HasSuffix(shaderName, ".surface")) {
        kind = LookItemKind::Surface;
        return true;
    }
    if (HasSuffix(shaderName, ".post")) {
        kind = LookItemKind::Post;
        return true;
    }
    return false;
}

std::string ShortShaderName(const std::string& shaderName)
{
    for (const char* suffix : { ".surface", ".post", ".cs" }) {
        if (HasSuffix(shaderName, suffix)) {
            return shaderName.substr(0, shaderName.size() - std::char_traits<char>::length(suffix));
        }
    }
    return shaderName;
}

void LookLibrary::Add(LookLibraryItem item)
{
    items_.push_back(std::move(item));
}

std::vector<const LookLibraryItem*> LookLibrary::StandardOf(LookItemKind kind) const
{
    std::vector<const LookLibraryItem*> out;
    for (const LookLibraryItem& item : items_) {
        if (item.kind == kind) {
            out.push_back(&item);
        }
    }
    return out;
}

const LookLibraryItem* LookLibrary::FindStandard(const std::string& shaderName) const
{
    for (const LookLibraryItem& item : items_) {
        if (ShaderNameOf(item) == shaderName) {
            return &item;
        }
    }
    return nullptr;
}

std::vector<std::string> LookLibrary::Custom(const ShaderManager& shaders, LookItemKind kind) const
{
    std::vector<std::string> out;
    for (std::string& name : shaders.ProjectShaderNames(kind == LookItemKind::Surface ? ".surface" : ".post")) {
        if (!IsStandard(name)) {
            out.push_back(std::move(name));
        }
    }
    return out; // ProjectShaderNames は昇順
}

LookDuplicateResult DuplicateShaderToProject(ShaderManager& shaders, const std::wstring& assetsRoot,
                                             const std::string& shaderName)
{
    LookDuplicateResult result;
    LookItemKind kind = LookItemKind::Surface;
    if (!ShaderKindOf(shaderName, kind)) {
        result.error = "not a surface / post shader: " + shaderName;
        return result;
    }
    const std::wstring source = shaders.ResolveShaderPath(shaderName);
    std::error_code ec;
    if (source.empty() || !fs::is_regular_file(source, ec)) {
        result.error = "shader file not found: " + shaderName;
        return result;
    }
    if (assetsRoot.empty()) {
        result.error = "no project assets folder";
        return result;
    }
    const char* ext = kind == LookItemKind::Surface ? ".surface" : ".post";
    const std::string baseName = ShortShaderName(shaderName);
    const fs::path dir = fs::path(assetsRoot) / L"shaders";
    fs::create_directories(dir, ec);

    // 短名はプロジェクト内で一意 (索引が短名で引くため)。索引とファイルの両方で空いている名前を探す
    const std::vector<std::string> indexed = shaders.ProjectShaderNames();
    std::string newShort;
    fs::path newPath;
    for (int n = 1;; ++n) {
        newShort = baseName + "_Copy" + (n > 1 ? std::to_string(n) : std::string());
        const std::string candidate = newShort + ext;
        newPath = dir / Utf8ToWide(candidate + ".hlsl");
        if (std::find(indexed.begin(), indexed.end(), candidate) == indexed.end() && !fs::exists(newPath, ec)) {
            break;
        }
        if (n > 999) {
            result.error = "no free name for the copy";
            return result;
        }
    }

    std::ifstream in(source, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!in.good() && !in.eof()) {
        result.error = "could not read: " + WideToUtf8(source);
        return result;
    }
    std::ofstream out(newPath, std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    if (!out.good()) {
        result.error = "could not write: " + WideToUtf8(newPath.wstring());
        return result;
    }
    shaders.RebuildProjectShaderIndex();
    MYE_LOG_INFO("look: shader copied %s -> %s", shaderName.c_str(), WideToUtf8(newPath.wstring()).c_str());
    result.ok = true;
    result.newShaderName = newShort + ext;
    result.newPath = newPath.wstring();
    return result;
}

std::string FormatScopeLabel(const FxStackEntry& entry)
{
    char buf[96];
    switch (entry.scope) {
    case SurfaceScope::All:
        return Tr(StrId::Look_ScopeAll);
    case SurfaceScope::Tag: {
        const char* tagName = TagNames::Get().Display(entry.tag);
        std::snprintf(buf, sizeof(buf), "%s: %s", Tr(StrId::Look_ScopeTag), tagName);
        return buf;
    }
    case SurfaceScope::Group:
        std::snprintf(buf, sizeof(buf), "G%d", entry.group);
        return buf;
    default:
        return Tr(StrId::Look_ScopeUnknown);
    }
}

float SuggestedBoundsPadding(const LookLibraryItem& item, const FxStackEntry& entry, const PropertyParseResult& schema)
{
    if (item.paddingAmplitudeProperty == nullptr || item.paddingPerAmplitude <= 0.0f) {
        return -1.0f;
    }
    const auto set = entry.properties.find(item.paddingAmplitudeProperty);
    if (set != entry.properties.end()) {
        const float* value = std::get_if<float>(&set->second);
        return value != nullptr ? std::max(*value, 0.0f) * item.paddingPerAmplitude : -1.0f;
    }
    for (const PropertySchema& p : schema.properties) {
        if (p.name == item.paddingAmplitudeProperty) {
            return std::max(p.defaultFloat, 0.0f) * item.paddingPerAmplitude;
        }
    }
    return -1.0f;
}

std::string FormatGroupBadge(int group)
{
    if (group <= 0) {
        return Tr(StrId::Look_ScopeAll);
    }
    char buf[16];
    std::snprintf(buf, sizeof(buf), "G%d", group);
    return buf;
}

const char* CategoryName(LookCategory category)
{
    switch (category) {
    case LookCategory::Stylize: return Tr(StrId::Look_CatStylize);
    case LookCategory::Color:   return Tr(StrId::Look_CatColor);
    case LookCategory::Lens:    return Tr(StrId::Look_CatLens);
    case LookCategory::Light:   return Tr(StrId::Look_CatLight);
    case LookCategory::Motion:  return Tr(StrId::Look_CatMotion);
    }
    return "";
}

} // namespace mye
