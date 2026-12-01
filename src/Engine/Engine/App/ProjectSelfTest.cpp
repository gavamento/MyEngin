//====================================================================================
//                          ProjectSelfTest.cpp
//  MyEngin/ 秋田蓮音                                                       12/01/2026
//                                          起動シーンの決め方の回帰テスト
//====================================================================================
#include "Engine/Engine/App/ProjectSelfTest.h"

#include <filesystem>
#include <fstream>
#include <process.h>
#include <string>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Engine/App/Project.h"

namespace mye {
namespace {

namespace fs = std::filesystem;

void WriteAll(const fs::path& file, const std::string& text)
{
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    f.write(text.data(), static_cast<std::streamsize>(text.size()));
}

} // namespace

bool RunProjectSelfTest()
{
    MYE_LOG_INFO("==== start scene resolution self test ====");
    int failCount = 0;
    const auto check = [&](bool cond, const char* what) {
        if (cond) {
            MYE_LOG_INFO("  PASS: %s", what);
        } else {
            MYE_LOG_ERROR("  FAIL: %s", what);
            ++failCount;
        }
    };

    // Debug と Release の selftest を同時に回しても消し合わないよう PID を混ぜる
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / (L"mye_project_selftest_" + std::to_wstring(_getpid()));
    fs::remove_all(root, ec);
    const fs::path assets = root / L"assets";
    fs::create_directories(assets / L"scenes", ec);
    const std::wstring assetsRoot = assets.wstring();
    const fs::path mainScene = assets / L"scenes" / L"main.scene.json";
    const fs::path titleScene = assets / L"scenes" / L"title.scene.json";
    const fs::path bootFile = assets / kPackagedBootFile;
    WriteAll(mainScene, "{}");
    WriteAll(titleScene, "{}");

    // ---- boot_scene.json が無い: 古い配布物・エンジン同梱のデモと同じく main.scene.json ----
    {
        std::string boot = "untouched";
        check(!LoadPackagedBootScene(assetsRoot, boot) && boot == "untouched",
              "missing: load reports false and leaves the output alone");
        check(fs::path(ResolveStartScenePath(assetsRoot, L"")) == mainScene,
              "missing: no manifest and no boot_scene.json starts main.scene.json");
    }

    // ---- 配布物: 書いた名前が読め、そのシーンから始まる。main.scene.json は別のシーンとして残る ----
    {
        std::string boot;
        check(SavePackagedBootScene(assetsRoot, "scenes/title.scene.json") && fs::exists(bootFile, ec)
                  && LoadPackagedBootScene(assetsRoot, boot) && boot == "scenes/title.scene.json",
              "packaged: save then load round-trips the assets-relative name");
        check(fs::path(ResolveStartScenePath(assetsRoot, L"")) == titleScene && fs::exists(mainScene, ec),
              "packaged: boot_scene.json picks the start scene and main.scene.json stays in place");
    }

    // ---- 指す先が無い: 黙って落ちずに main.scene.json へ ----
    {
        check(SavePackagedBootScene(assetsRoot, "scenes/gone.scene.json")
                  && fs::path(ResolveStartScenePath(assetsRoot, L"")) == mainScene,
              "packaged: a boot_scene.json that points to a missing scene falls back to main.scene.json");
    }

    // ---- assets の外を指す値・壊れたファイルは読まない (書き込みも拒む) ----
    {
        std::string boot = "untouched";
        check(!SavePackagedBootScene(assetsRoot, "../outside.scene.json")
                  && !SavePackagedBootScene(assetsRoot, "C:/abs.scene.json")
                  && !SavePackagedBootScene(assetsRoot, "/rooted.scene.json")
                  && !SavePackagedBootScene(assetsRoot, "scenes\\back.scene.json")
                  && !SavePackagedBootScene(assetsRoot, "scenes/title.json") && !SavePackagedBootScene(assetsRoot, ""),
              "unsafe: save refuses parent / absolute / rooted / backslash paths and non-scene names");
        WriteAll(bootFile, "{\"bootScene\":\"../../outside.scene.json\"}");
        check(!LoadPackagedBootScene(assetsRoot, boot) && boot == "untouched"
                  && fs::path(ResolveStartScenePath(assetsRoot, L"")) == mainScene,
              "unsafe: a hand-edited boot_scene.json that leaves assets is ignored");
        WriteAll(bootFile, "{ not json");
        check(!LoadPackagedBootScene(assetsRoot, boot)
                  && fs::path(ResolveStartScenePath(assetsRoot, L"")) == mainScene,
              "broken: an unparsable boot_scene.json is ignored");
        WriteAll(bootFile, "{\"other\":1}");
        check(!LoadPackagedBootScene(assetsRoot, boot), "broken: a boot_scene.json without bootScene is ignored");
    }

    // ---- 開発時: マニフェストが正本で、boot_scene.json は読まない ----
    {
        ProjectManifest manifest;
        manifest.name = "selftest";
        manifest.bootScene = "scenes/main.scene.json";
        check(SaveProjectManifest(root.wstring(), manifest) && SavePackagedBootScene(assetsRoot, "scenes/title.scene.json")
                  && fs::path(ResolveStartScenePath(assetsRoot, root.wstring())) == mainScene,
              "project: the manifest wins over a stray boot_scene.json");
        manifest.bootScene = "scenes/title.scene.json";
        check(SaveProjectManifest(root.wstring(), manifest)
                  && fs::path(ResolveStartScenePath(assetsRoot, root.wstring())) == titleScene,
              "project: the manifest's bootScene is the start scene");
        check(fs::path(ResolveStartScenePath(assetsRoot, (root / L"no_such_project").wstring())) == titleScene,
              "project: a project root without a manifest falls through to boot_scene.json");
    }

    fs::remove_all(root, ec);
    MYE_LOG_INFO("start scene resolution self test: %s (%d failure(s))", failCount == 0 ? "OK" : "FAILED", failCount);
    return failCount == 0;
}

} // namespace mye
