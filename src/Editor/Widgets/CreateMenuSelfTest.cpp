//====================================================================================
//                          CreateMenuSelfTest.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          Create メニューの UI ウィジェット生成（InputField のフォント）の回帰テスト
//====================================================================================
#include "Editor/Widgets/CreateMenuSelfTest.h"

#include <filesystem>
#include <fstream>
#include <system_error>

#include "Editor/Widgets/CreateMenu.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/ComponentRegistry.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Engine/Asset/AssetDatabase.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Engine/Engine/Scene/Scene.h"

namespace fs = std::filesystem;

namespace mye {
namespace {

void WriteDummy(const fs::path& path)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream f(path, std::ios::binary);
    f << "dummy";
}

// Create > UI > Input Field で作った入力欄の Text / Placeholder の UITextStyle.font
struct CreatedFonts {
    bool valid = false;
    uint64_t text = 0;
    uint64_t placeholder = 0;
};

CreatedFonts CreateAndRead(EngineContext& ctx)
{
    CreatedFonts out;
    const GameObject go = CreateUIInputField(ctx, "SelfTestInput");
    World& w = ctx.scene->GetWorld();
    w.ApplyStructuralChanges();
    const auto* field = w.GetComponent<UIInputFieldComponent>(go.Id());
    if (field == nullptr) {
        return out;
    }
    const auto* t = w.GetComponent<UITextStyleComponent>(field->textGraphic);
    const auto* p = w.GetComponent<UITextStyleComponent>(field->placeholder);
    if (t != nullptr && p != nullptr) {
        out.valid = true;
        out.text = t->font.value;
        out.placeholder = p->font.value;
    }
    return out;
}

} // namespace

bool RunCreateMenuSelfTest()
{
    MYE_LOG_INFO("==== Create menu self test ====");
    int failCount = 0;
    auto check = [&](bool cond, const char* what) {
        if (cond) {
            MYE_LOG_INFO("  PASS: %s", what);
        } else {
            MYE_LOG_ERROR("  FAIL: %s", what);
            ++failCount;
        }
    };
    RegisterBuiltinComponents();

    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / L"mye_createmenu_selftest";
    fs::remove_all(root, ec);

    // フォントアセットが無いプロジェクト: 0 のまま (描画側の WARN と Inspector の注意が受け持つ)
    {
        const fs::path assets = root / L"none" / L"assets";
        WriteDummy(assets / L"tex.png");
        AssetDatabase db;
        db.ScanAndSync(assets.wstring());
        Scene scene;
        EngineContext ctx;
        ctx.scene = &scene;
        ctx.assetDb = &db;
        const CreatedFonts r = CreateAndRead(ctx);
        check(r.valid && r.text == 0 && r.placeholder == 0, "create input field: no font asset in the project -> font stays 0");
    }

    // 2 件あるプロジェクト: 正規化パスの昇順で先頭の GUID が Text と Placeholder の両方に入る
    {
        const fs::path assets = root / L"some" / L"assets";
        WriteDummy(assets / L"ui" / L"zeta.ttf");
        WriteDummy(assets / L"ui" / L"alpha.ttf");
        WriteDummy(assets / L"fonts" / L"mid.ttc");
        AssetDatabase db;
        db.ScanAndSync(assets.wstring());
        const uint64_t expected = db.GuidForPath((assets / L"fonts" / L"mid.ttc").wstring(), false);
        Scene scene;
        EngineContext ctx;
        ctx.scene = &scene;
        ctx.assetDb = &db;
        const CreatedFonts r = CreateAndRead(ctx);
        check(r.valid && expected != 0 && r.text == expected && r.placeholder == expected,
              "create input field: the first font asset by normalized path goes into Text and Placeholder");
        check(db.FirstGuidOfType(AssetType::Font) == expected && db.FirstGuidOfType(AssetType::Mixer) == 0,
              "asset database: FirstGuidOfType picks the path-ordered first of the type, 0 when none");
    }

    // AssetDatabase が無い構成 (null) でも落ちず 0
    {
        Scene scene;
        EngineContext ctx;
        ctx.scene = &scene;
        const CreatedFonts r = CreateAndRead(ctx);
        check(r.valid && r.text == 0, "create input field: without an asset database the font is 0");
    }

    fs::remove_all(root, ec);
    if (failCount == 0) {
        MYE_LOG_INFO("==== Create menu self test: ALL PASS ====");
        return true;
    }
    MYE_LOG_ERROR("==== Create menu self test: %d FAILURE(S) ====", failCount);
    return false;
}

} // namespace mye
