#include "Engine/Engine/App/Project.h"

#include <filesystem>
#include <fstream>

#include "nlohmann/json.hpp"

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Platform/PathUtil.h"

namespace mye {

namespace {

std::wstring ManifestPath(const std::wstring& root)
{
    return root + L"\\" + kProjectManifestFile;
}

constexpr const char* kSceneSuffix = ".scene.json";

std::wstring AssetsRelativePath(const std::wstring& assetsRoot, const std::string& rel)
{
    std::wstring wide = Utf8ToWide(rel);
    for (wchar_t& c : wide) {
        if (c == L'/') {
            c = L'\\';
        }
    }
    return assetsRoot + L"\\" + wide;
}

// assets の中の *.scene.json を指す相対パスか。配布物の boot_scene.json は手で書き換えられるので、
// assets の外 (絶対パス / ドライブ指定 / "..") へ出る値は読まない
bool IsAssetsRelativeScene(const std::string& rel)
{
    const std::string suffix = kSceneSuffix;
    if (rel.size() <= suffix.size() || rel.compare(rel.size() - suffix.size(), suffix.size(), suffix) != 0) {
        return false;
    }
    if (rel.front() == '/' || rel.find('\\') != std::string::npos || rel.find(':') != std::string::npos) {
        return false;
    }
    return rel.find("..") == std::string::npos;
}

constexpr const char* kStartContentDemo = "demo";
constexpr const char* kStartContentEmpty = "empty";

// 知らない綴りは Unspecified (新しい版が書いた値を古い版が読んでも落ちない)
ProjectStartContent ParseStartContent(const std::string& text)
{
    if (text == kStartContentDemo) {
        return ProjectStartContent::Demo;
    }
    if (text == kStartContentEmpty) {
        return ProjectStartContent::Empty;
    }
    return ProjectStartContent::Unspecified;
}

} // namespace

bool IsProjectRoot(const std::wstring& dir)
{
    std::error_code ec;
    return std::filesystem::exists(ManifestPath(dir), ec);
}

bool LoadProjectManifest(const std::wstring& root, ProjectManifest& out)
{
    std::ifstream f(std::filesystem::path(ManifestPath(root)), std::ios::binary);
    if (!f) {
        return false;
    }
    try {
        nlohmann::json j;
        f >> j;
        out.name = j.value("name", out.name);
        out.engineVersion = j.value("engineVersion", out.engineVersion);
        out.bootScene = j.value("bootScene", out.bootScene);
        out.canonicalRoot = j.value("canonicalRoot", out.canonicalRoot);
        out.startContent = ParseStartContent(j.value("startContent", std::string()));
        return true;
    } catch (const nlohmann::json::exception& ex) {
        MYE_LOG_WARN("project.mye.json parse error: %s", ex.what());
        return false;
    }
}

bool SaveProjectManifest(const std::wstring& root, const ProjectManifest& m)
{
    nlohmann::json j;
    j["formatVersion"] = 1;
    j["name"] = m.name;
    j["engineVersion"] = m.engineVersion;
    j["bootScene"] = m.bootScene;
    // 空なら**キー自体を書かない**。既定値の "" を書き出すと、
    // 「未記録」と「空に設定した」の区別が付かなくなる (M66b)
    if (!m.canonicalRoot.empty()) {
        j["canonicalRoot"] = m.canonicalRoot;
    }
    // Unspecified はキーを書かない (読み直しても「推定する」のままにする)
    if (m.startContent == ProjectStartContent::Demo) {
        j["startContent"] = kStartContentDemo;
    } else if (m.startContent == ProjectStartContent::Empty) {
        j["startContent"] = kStartContentEmpty;
    }

    std::ofstream f(std::filesystem::path(ManifestPath(root)), std::ios::binary);
    if (!f) {
        return false;
    }
    const std::string text = j.dump(2);
    f.write(text.data(), static_cast<std::streamsize>(text.size()));
    return true;
}

std::wstring ProjectBootScenePath(const std::wstring& root, const ProjectManifest& m)
{
    std::wstring rel = Utf8ToWide(m.bootScene);
    for (wchar_t& c : rel) {
        if (c == L'/') {
            c = L'\\';
        }
    }
    return root + L"\\assets\\" + rel;
}

bool SavePackagedBootScene(const std::wstring& assetsRoot, const std::string& bootScene)
{
    if (!IsAssetsRelativeScene(bootScene)) {
        return false;
    }
    nlohmann::json j;
    j["bootScene"] = bootScene;
    std::ofstream f(std::filesystem::path(assetsRoot + L"\\" + kPackagedBootFile), std::ios::binary);
    if (!f) {
        return false;
    }
    const std::string text = j.dump(2);
    f.write(text.data(), static_cast<std::streamsize>(text.size()));
    f.close();
    return !f.fail();
}

bool LoadPackagedBootScene(const std::wstring& assetsRoot, std::string& outBootScene)
{
    std::ifstream f(std::filesystem::path(assetsRoot + L"\\" + kPackagedBootFile), std::ios::binary);
    if (!f) {
        return false;
    }
    try {
        nlohmann::json j;
        f >> j;
        const std::string value = j.value("bootScene", std::string());
        if (!IsAssetsRelativeScene(value)) {
            MYE_LOG_WARN("boot_scene.json: bootScene must be an assets-relative *.scene.json");
            return false;
        }
        outBootScene = value;
        return true;
    } catch (const nlohmann::json::exception& ex) {
        MYE_LOG_WARN("boot_scene.json parse error: %s", ex.what());
        return false;
    }
}

std::wstring ResolveStartScenePath(const std::wstring& assetsRoot, const std::wstring& projectRoot)
{
    ProjectManifest manifest;
    if (!projectRoot.empty() && LoadProjectManifest(projectRoot, manifest)) {
        return ProjectBootScenePath(projectRoot, manifest);
    }
    std::string packaged;
    if (LoadPackagedBootScene(assetsRoot, packaged)) {
        const std::wstring path = AssetsRelativePath(assetsRoot, packaged);
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            return path;
        }
        MYE_LOG_WARN("boot_scene.json points to a missing scene (%s) - starting main.scene.json", packaged.c_str());
    }
    return assetsRoot + L"\\scenes\\main.scene.json";
}

size_t CountProjectScriptSources(const std::wstring& projectRoot)
{
    if (projectRoot.empty()) {
        return 0;
    }
    // ディレクトリが無い場合は error_code 版の directory_iterator が end を返す = 0 本
    std::error_code ec;
    size_t count = 0;
    const std::wstring scriptsDir = projectRoot + L"\\src\\GameLogic\\Scripts";
    for (const auto& entry : std::filesystem::directory_iterator(scriptsDir, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == L".cpp") {
            ++count;
        }
    }
    return count;
}

} // namespace mye
