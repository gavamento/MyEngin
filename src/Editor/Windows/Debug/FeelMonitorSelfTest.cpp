//====================================================================================
//                          FeelMonitorSelfTest.cpp
//  MyEngin/ 秋田蓮音                                                       12/03/2026
//                                          手触りモニタの調整欄 (留めた欄) の回帰テスト実装
//====================================================================================
#include "Editor/Windows/Debug/FeelMonitorSelfTest.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "Editor/App/EditorSettings.h"
#include "Editor/Windows/Debug/FeelMonitorWindow.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/Reflection.h"

namespace fs = std::filesystem;

namespace mye {

bool RunFeelMonitorSelfTest()
{
    MYE_LOG_INFO("==== FeelMonitor self test ====");
    int failCount = 0;
    auto check = [&](bool cond, const char* what) {
        if (cond) {
            MYE_LOG_INFO("  PASS: %s", what);
        } else {
            MYE_LOG_ERROR("  FAIL: %s", what);
            ++failCount;
        }
    };

    // ---- 留められる欄の種類 ----
    {
        const auto field = [](FieldType type, uint32_t flags) {
            FieldDesc f;
            f.name = "value";
            f.type = type;
            f.flags = flags;
            return f;
        };
        check(IsFeelPinnable(field(FieldType::Float, kFieldNone)) && IsFeelPinnable(field(FieldType::Int32, kFieldNone))
                  && IsFeelPinnable(field(FieldType::UInt32, kFieldNone)) && IsFeelPinnable(field(FieldType::Bool, kFieldNone))
                  && IsFeelPinnable(field(FieldType::Float2, kFieldNone)) && IsFeelPinnable(field(FieldType::Float3, kFieldNone))
                  && IsFeelPinnable(field(FieldType::Float4, kFieldNone)) && IsFeelPinnable(field(FieldType::Color, kFieldNone)),
              "numbers, bools and colors can be pinned");
        check(!IsFeelPinnable(field(FieldType::EntityRef, kFieldNone)) && !IsFeelPinnable(field(FieldType::AssetRef, kFieldNone))
                  && !IsFeelPinnable(field(FieldType::String64, kFieldNone)) && !IsFeelPinnable(field(FieldType::String256, kFieldNone))
                  && !IsFeelPinnable(field(FieldType::Quat, kFieldNone)) && !IsFeelPinnable(field(FieldType::UInt64, kFieldNone))
                  && !IsFeelPinnable(field(FieldType::Float4x4, kFieldNone)),
              "references, strings, rotations, 64-bit ids and matrices cannot be pinned");
        check(!IsFeelPinnable(field(FieldType::Float, kFieldReadOnly)) && !IsFeelPinnable(field(FieldType::Float, kFieldHidden))
                  && IsFeelPinnable(field(FieldType::Float, kFieldNoSerialize | kFieldNoHash)),
              "read-only and hidden fields cannot be pinned (the other flags do not matter)");
    }

    const fs::path dir = fs::temp_directory_path() / L"mye_feelmonitor_selftest";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    // ---- 留める: 重複は足さない。別のシーン・別のエンティティ・別の欄は別物 ----
    {
        EditorSettings s;
        s.Load(dir.wstring());
        const FeelPinRequest thrust{ 12, "SpTuning", "thrustNPerSize" };
        check(AddFeelPin(s, "scenes/a.scene.json", thrust) && s.feelPins.size() == 1, "the first pin is added");
        check(!AddFeelPin(s, "scenes/a.scene.json", thrust) && s.feelPins.size() == 1, "the same field in the same scene is not added twice");
        check(AddFeelPin(s, "scenes/b.scene.json", thrust) && AddFeelPin(s, "scenes/a.scene.json", FeelPinRequest{ 13, "SpTuning", "thrustNPerSize" })
                  && AddFeelPin(s, "scenes/a.scene.json", FeelPinRequest{ 12, "SpTuning", "burstTicks" }) && s.feelPins.size() == 4,
              "another scene, another entity and another field are separate pins");
        check(!AddFeelPin(s, "scenes/a.scene.json", FeelPinRequest{ 0, "SpTuning", "burstTicks" })
                  && !AddFeelPin(s, "scenes/a.scene.json", FeelPinRequest{ 12, "", "burstTicks" })
                  && !AddFeelPin(s, "scenes/a.scene.json", FeelPinRequest{ 12, "SpTuning", "" }) && s.feelPins.size() == 4,
              "a request without an entity, a component or a field is refused");

        // ---- 往復: AddFeelPin が保存している。順序も保つ (調整欄の並び = 留めた順) ----
        EditorSettings back;
        back.Load(dir.wstring());
        check(back.feelPins.size() == 4 && back.feelPins[0].scene == "scenes/a.scene.json" && back.feelPins[0].fileId == 12
                  && back.feelPins[0].component == "SpTuning" && back.feelPins[0].field == "thrustNPerSize"
                  && back.feelPins[1].scene == "scenes/b.scene.json" && back.feelPins[2].fileId == 13 && back.feelPins[3].field == "burstTicks",
              "pins survive a save and a load in the same order");
    }

    // ---- 壊れた項目は読み飛ばし、正しい項目と他のキーは保つ ----
    {
        {
            std::ofstream broken(dir / L"editor_settings.json", std::ios::binary);
            broken << R"({"snapScale":0.25,"feelPins":[)"
                   << R"({"scene":"s","fileId":7,"component":"Rigidbody","field":"mass"},)"
                   << R"({"scene":"s","fileId":"7","component":"Rigidbody","field":"mass"},)"
                   << R"({"scene":"s","fileId":-3,"component":"Rigidbody","field":"mass"},)"
                   << R"({"scene":"s","fileId":0,"component":"Rigidbody","field":"mass"},)"
                   << R"({"scene":"s","fileId":8,"component":"","field":"mass"},)"
                   << R"({"scene":"s","fileId":9,"component":"Rigidbody"},)"
                   << R"(42,)"
                   << R"({"scene":"s","fileId":18446744073709551615,"component":"Rigidbody","field":"drag"}]})";
        }
        EditorSettings s;
        s.Load(dir.wstring());
        check(s.snapScale == 0.25f && s.feelPins.size() == 2 && s.feelPins[0].fileId == 7 && s.feelPins[0].field == "mass"
                  && s.feelPins[1].fileId == 18446744073709551615ull && s.feelPins[1].field == "drag",
              "broken pin entries are skipped (valid ones and the other keys are kept)");
        {
            std::ofstream notArray(dir / L"editor_settings.json", std::ios::binary);
            notArray << R"({"snapScale":0.5,"feelPins":"oops"})";
        }
        EditorSettings t;
        t.Load(dir.wstring());
        check(t.snapScale == 0.5f && t.feelPins.empty(), "feelPins of the wrong type reads as no pins");
    }

    fs::remove_all(dir, ec);
    MYE_LOG_INFO("FeelMonitor self test: %s", failCount == 0 ? "ALL PASS" : "FAILED");
    return failCount == 0;
}

} // namespace mye
