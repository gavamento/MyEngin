//====================================================================================
//                          ScriptSourceLocatorSelfTest.cpp
//  MyEngin/ 秋田蓮音                                                       12/03/2026
//                                          スクリプトの欄の宣言位置探しの回帰テスト実装
//====================================================================================
#include "Editor/Asset/ScriptSourceLocatorSelfTest.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "Editor/Asset/ScriptSourceLocator.h"
#include "Engine/Core/Diagnostics/Log.h"

namespace fs = std::filesystem;

namespace mye {

namespace {

void WriteText(const fs::path& path, const std::string& text)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream f(path, std::ios::binary);
    f << text;
}

} // namespace

bool RunScriptSourceLocatorSelfTest()
{
    MYE_LOG_INFO("==== ScriptSourceLocator self test ====");
    int failCount = 0;
    auto check = [&](bool cond, const char* what) {
        if (cond) {
            MYE_LOG_INFO("  PASS: %s", what);
        } else {
            MYE_LOG_ERROR("  FAIL: %s", what);
            ++failCount;
        }
    };
    auto lineOf = [](const std::string& text, const char* type, const char* field, bool* found = nullptr) {
        return FindFieldLineInSource(text, type, field, found);
    };

    // ---- 登録名 → 型名 ----
    check(ScriptTypeNameFromComponent("Mover") == "Mover" && ScriptTypeNameFromComponent("Game.Mover") == "Mover"
              && ScriptTypeNameFromComponent("Game.Outer+Inner") == "Inner",
          "the type name is the last part of a C# full name");

    // ---- C++: テンプレートどおりの宣言 ----
    {
        const std::string cpp =
            "#include \"Shared/ScriptAPI.h\"\n"         // 1
            "// struct Mover { float speed; } の注釈\n" // 2
            "struct Mover : Script<Mover> {\n"          // 3
            "    float speed = 1.0f; // 速さ\n"         // 4
            "    int32_t lanes{3};\n"                   // 5
            "    float a, jump;\n"                      // 6
            "    MyeVec3 path[4];\n"                    // 7
            "    void Update(MyeUpdateContext& ctx)\n"  // 8
            "    {\n"                                   // 9
            "        float local = speed;\n"            // 10
            "    }\n"                                   // 11
            "};\n"                                      // 12
            "REGISTER_SCRIPT(Mover, FIELDS(speed, lanes, jump, path));\n";
        bool found = false;
        check(lineOf(cpp, "Mover", "speed", &found) == 4 && found, "a member with an initializer (not the comment above)");
        check(lineOf(cpp, "Mover", "lanes") == 5, "a brace-initialized member");
        check(lineOf(cpp, "Mover", "jump") == 6, "the second name in a comma list");
        check(lineOf(cpp, "Mover", "path") == 7, "an array member");
        check(lineOf(cpp, "Mover", "local", &found) == 3 && !found,
              "a local variable inside a method is not a field (falls back to the type line)");
        check(lineOf(cpp, "Missing", "speed", &found) == 0 && !found, "an unknown type gives 0");
        check(lineOf(cpp, "Mover", "") == 0 && lineOf(cpp, "", "speed") == 0, "empty names give 0");
    }

    // ---- C++: 1 ファイルに複数の型・前方宣言・引数・文字列・ブロック注釈・CRLF ----
    {
        const std::string cpp =
            "struct Jumper;\r\n"                                     // 1
            "template<class Jumper> void F();\r\n"                   // 2
            "struct Runner : Script<Runner> {\r\n"                   // 3
            "    float height = 2.0f;\r\n"                           // 4
            "};\r\n"                                                 // 5
            "struct Jumper : Script<Jumper> {\r\n"                   // 6
            "    void Jump(float height, int n);\r\n"                // 7
            "    const char* label = \"height = 1;\";\r\n"           // 8
            "    /* float height;\r\n"                               // 9
            "       still a comment */\r\n"                          // 10
            "    float speed = 1.0f;\r\n"                            // 11
            "};\r\n";
        bool found = false;
        check(lineOf(cpp, "Runner", "height") == 4, "the field of the first type in a file");
        check(lineOf(cpp, "Jumper", "speed", &found) == 11 && found,
              "a forward declaration and a template parameter are not the type definition (CRLF lines keep their numbers)");
        check(lineOf(cpp, "Jumper", "height", &found) == 6 && !found,
              "parameters, strings and block comments are not matched");
    }

    // ---- C# ----
    {
        const std::string cs =
            "using MyeScripting;\n"                              // 1
            "\n"                                                 // 2
            "namespace Game\n"                                   // 3
            "{\n"                                                // 4
            "    public class Mover : MyeScript\n"               // 5
            "    {\n"                                            // 6
            "        [Range(0, 10)] public float speed = 1.0f;\n" // 7
            "        public bool jump;\n"                        // 8
            "        public override void Update(float dt)\n"    // 9
            "        {\n"                                        // 10
            "            Log($\"{speed}\");\n"                   // 11
            "        }\n"                                        // 12
            "    }\n"                                            // 13
            "}\n";
        check(lineOf(cs, "Mover", "speed") == 7 && lineOf(cs, "Mover", "jump") == 8,
              "C# public fields (with an attribute) inside a namespace");
    }

    // ---- ファイルの選び方 ----
    const fs::path dir = fs::temp_directory_path() / L"mye_scriptsourcelocator_selftest";
    std::error_code ec;
    fs::remove_all(dir, ec);
    {
        const fs::path cppDir = dir / L"cpp";
        WriteText(cppDir / L"Alpha.cpp", "struct Mover : Script<Mover> {\n    int other = 0;\n};\n");
        WriteText(cppDir / L"Mover.h", "struct Mover : Script<Mover> {\n\n    float speed = 1.0f;\n};\n");
        WriteText(cppDir / L"sub" / L"Mover.cpp", "struct Mover {\n    float speed;\n};\n"); // 直下だけを見る
        const ScriptSourceLocation loc = LocateScriptField(cppDir.wstring(), ScriptLang::Cpp, "Mover", "speed");
        check(loc.fieldFound && loc.line == 3 && fs::path(loc.path).filename() == L"Mover.h",
              "C++: the file that declares the field wins over a file that only has the type");
        const ScriptSourceLocation none = LocateScriptField(cppDir.wstring(), ScriptLang::Cpp, "Mover", "gone");
        check(!none.fieldFound && none.line == 1 && fs::path(none.path).filename() == L"Mover.h",
              "C++: an unknown field falls back to the type line, preferring the file named after the type");

        const fs::path csDir = dir / L"scripts";
        WriteText(csDir / L"Generated" / L"Mover.cs", "public class Mover { public float speed; }\n");
        WriteText(csDir / L"Enemies" / L"Mover.cs", "public class Mover : MyeScript\n{\n    public float speed;\n}\n");
        const ScriptSourceLocation cs = LocateScriptField(csDir.wstring(), ScriptLang::CSharp, "Game.Mover", "speed");
        check(cs.fieldFound && cs.line == 3 && fs::path(cs.path).parent_path().filename() == L"Enemies",
              "C#: subfolders are searched, Generated is skipped and the full name is reduced to the class name");
        check(LocateScriptField((dir / L"missing").wstring(), ScriptLang::CSharp, "Mover", "speed").path.empty(),
              "a missing folder finds nothing");
    }
    fs::remove_all(dir, ec);

    MYE_LOG_INFO("ScriptSourceLocator self test: %s", failCount == 0 ? "ALL PASS" : "FAILED");
    return failCount == 0;
}

} // namespace mye
