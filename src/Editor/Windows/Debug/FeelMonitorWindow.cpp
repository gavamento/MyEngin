//====================================================================================
//                          FeelMonitorWindow.cpp
//  MyEngin/ 秋田蓮音                                                       11/04/2026
//                                          手触りモニタ (M94i、ADR-035) の実装
//====================================================================================
#include "Editor/Windows/Debug/FeelMonitorWindow.h"

#include <cfloat>
#include <cstdio>
#include <string>

#include "imgui.h"

#include "Editor/App/EditorSettings.h"
#include "Editor/Scene/Selection.h"
#include "Editor/Undo/UndoStack.h"
#include "Editor/Widgets/EditorComponentCatalog.h"
#include "Engine/Core/Ecs/ComponentRegistry.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/Reflection.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Core/Localization/Localization.h"
#include "Engine/Engine/Feel/FeelLibrary.h"
#include "Engine/Engine/Feel/FeelState.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Engine/Engine/Loop/GameFlow.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Engine/Script/ManagedHost.h"
#include "Engine/Engine/Script/ScriptHost.h"
#include "Engine/Platform/InputActions.h"

namespace mye {

namespace {

// スロットの表示名: プリセットなら名前、コードで組んだ desc なら固定の表示
std::string SourceName(uint64_t sourceKey)
{
    if (sourceKey == 0) {
        return Tr(StrId::FeelMon_FromCode);
    }
    if (const FeelPreset* p = feellib::ResolveName(sourceKey)) {
        return p->name;
    }
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(sourceKey));
    return buf;
}

std::string Channels(const MyeFeelDesc& d)
{
    std::string s;
    const auto add = [&s](bool on, const char* tag) {
        if (on) {
            s += s.empty() ? tag : std::string(" ") + tag;
        }
    };
    add(d.hitStopTicks > 0, "stop");
    add(d.slowPercent < 100, "slow");
    add(d.shakeTicks > 0, "shake");
    add(d.kickTicks > 0, "kick");
    add(d.rumbleTicks > 0, "rumble");
    add(d.flashTicks > 0, "flash");
    return s;
}

// 「ラベル | 値」の 1 行。訳文 (Tr) はラベルとして文字列のまま出し、printf 系の書式には渡さない (AGENTS 4.3)
void ValueRow(const char* label, const char* value)
{
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(label);
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(value);
}

void IntRow(const char* label, int value)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", value);
    ValueRow(label, buf);
}

// 書式は常にリテラル (桁数は %.*f の引数で渡す)
void FloatRow(const char* label, float value, int decimals, bool showSign)
{
    char buf[48];
    if (showSign) {
        std::snprintf(buf, sizeof(buf), "%+.*f", decimals, static_cast<double>(value));
    } else {
        std::snprintf(buf, sizeof(buf), "%.*f", decimals, static_cast<double>(value));
    }
    ValueRow(label, buf);
}

void Vec3Row(const char* label, const float v[3], int decimals)
{
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%.*f, %.*f, %.*f", decimals, static_cast<double>(v[0]), decimals,
                  static_cast<double>(v[1]), decimals, static_cast<double>(v[2]));
    ValueRow(label, buf);
}

constexpr ImGuiTableFlags kValueTableFlags = ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg;

// 留めた欄の値の widget。Inspector の汎用の欄 (InspectorWindow::DrawField) と同じ種類・同じ速さ・同じ範囲にする。
// ラベルは左の列に出すので ID だけを渡す
bool DrawPinnedValue(const FieldDesc& field, void* value)
{
    // FieldDesc の 0 は「型ごとの既定」、min == max は範囲なし (Reflection.h)
    constexpr float kDefaultDragSpeed = 0.05f;
    const float speed = (field.dragSpeed > 0.0f) ? field.dragSpeed : kDefaultDragSpeed;
    const float lo = field.minVal;
    const float hi = field.maxVal;
    switch (field.type) {
    case FieldType::Float:
        return ImGui::DragFloat("##value", static_cast<float*>(value), speed, lo, hi);
    case FieldType::Int32:
        return ImGui::DragInt("##value", static_cast<int*>(value), 1.0f, static_cast<int>(lo), static_cast<int>(hi));
    case FieldType::UInt32:
        return ImGui::InputScalar("##value", ImGuiDataType_U32, value);
    case FieldType::Bool: {
        bool b = *static_cast<uint8_t*>(value) != 0;
        if (ImGui::Checkbox("##value", &b)) {
            *static_cast<uint8_t*>(value) = b ? 1 : 0;
            return true;
        }
        return false;
    }
    case FieldType::Float2:
        return ImGui::DragFloat2("##value", static_cast<float*>(value), speed, lo, hi);
    case FieldType::Float3:
        return ImGui::DragFloat3("##value", static_cast<float*>(value), speed, lo, hi);
    case FieldType::Float4:
        return ImGui::DragFloat4("##value", static_cast<float*>(value), speed, lo, hi);
    case FieldType::Color:
        return ImGui::ColorEdit4("##value", static_cast<float*>(value));
    default:
        return false; // IsFeelPinnable が通さない型
    }
}

// 留めた欄が指す先。comp が null なら「いまのシーンに見つからない」(エンティティが消えた・コンポーネントを外した・
// スクリプトから欄が消えた)。ポインタはこのフレームの中だけ有効
struct ResolvedPin {
    EntityID entity = kNullEntity;
    const ComponentDesc* desc = nullptr;
    const FieldDesc* field = nullptr;
    void* comp = nullptr;
};

ResolvedPin ResolvePin(EngineContext& ctx, const EditorSettings::FeelPin& pin)
{
    ResolvedPin r;
    World& world = ctx.scene->GetWorld();
    GameObject go = ctx.scene->FindByFileId(pin.fileId);
    if (!go || !world.IsAlive(go.Id())) {
        return r;
    }
    const ComponentRegistry& registry = ComponentRegistry::Get();
    const ComponentTypeId type = registry.FindByName(pin.component);
    // C# のコンポーネントは欄を managed 側が持つので、コンポーネントのメモリを欄の位置で読み書きできない
    if (type == kInvalidComponentType || (ctx.managedHost != nullptr && ctx.managedHost->IsManagedComponent(type))) {
        return r;
    }
    const ComponentDesc& desc = registry.Desc(type);
    for (const FieldDesc& f : desc.fields) {
        if (pin.field == f.name && IsFeelPinnable(f)) {
            r.entity = go.Id();
            r.desc = &desc;
            r.field = &f;
            r.comp = world.GetComponentRaw(go.Id(), type);
            break;
        }
    }
    return r;
}

} // namespace

bool IsFeelPinnable(const FieldDesc& field)
{
    if ((field.flags & (kFieldReadOnly | kFieldHidden)) != 0) {
        return false;
    }
    switch (field.type) {
    case FieldType::Float:
    case FieldType::Int32:
    case FieldType::UInt32:
    case FieldType::Bool:
    case FieldType::Float2:
    case FieldType::Float3:
    case FieldType::Float4:
    case FieldType::Color:
        return true;
    default:
        return false;
    }
}

bool AddFeelPin(EditorSettings& settings, const std::string& sceneKey, const FeelPinRequest& request)
{
    if (request.fileId == 0 || request.component.empty() || request.field.empty()) {
        return false;
    }
    for (const EditorSettings::FeelPin& pin : settings.feelPins) {
        if (pin.scene == sceneKey && pin.fileId == request.fileId && pin.component == request.component
            && pin.field == request.field) {
            return false;
        }
    }
    settings.feelPins.push_back(EditorSettings::FeelPin{ sceneKey, request.fileId, request.component, request.field });
    settings.Save();
    return true;
}

void FeelMonitorWindow::DrawTuning(EngineContext& ctx, EditorSettings& settings, Selection& selection, UndoStack& undo,
                                   const std::string& sceneKey)
{
    ImGui::SeparatorText(Tr(StrId::FeelMon_Tuning));
    bool anyPin = false;
    for (const EditorSettings::FeelPin& pin : settings.feelPins) {
        anyPin = anyPin || pin.scene == sceneKey;
    }
    if (!anyPin) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", Tr(StrId::FeelMon_TuningHint));
        ImGui::PopTextWrapPos();
        return;
    }
    if (!ImGui::BeginTable("##pins", 3, kValueTableFlags)) {
        return;
    }
    ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("##remove", ImGuiTableColumnFlags_WidthFixed);
    const bool japanese = CurrentLanguage() != Lang::En;
    // 外すのは一覧を回し終えてから (回している最中に消すと、後ろの行の添字と ImGui の ID がずれる)
    constexpr size_t kNoRemove = static_cast<size_t>(-1);
    size_t removeIndex = kNoRemove;
    for (size_t i = 0; i < settings.feelPins.size(); ++i) {
        const EditorSettings::FeelPin& pin = settings.feelPins[i];
        if (pin.scene != sceneKey) {
            continue;
        }
        const ResolvedPin r = ResolvePin(ctx, pin);
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextRow();

        // 欄の名前と、その持ち主 (エンティティ名 / コンポーネント名)
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        const char* fieldLabel = pin.field.c_str();
        if (r.field != nullptr && r.field->displayName != nullptr && japanese) {
            fieldLabel = r.field->displayName;
        }
        ImGui::TextUnformatted(fieldLabel);
        // C++ スクリプトの欄は名前の Shift+クリックで宣言位置を開く (Inspector と同じ操作)。名前は編集部品ではないので
        // Inspector のように無効化しなくてよい。エンティティが見つからなくても、型が登録されていればソースは引ける
        const ComponentTypeId pinType = ComponentRegistry::Get().FindByName(pin.component);
        const bool scriptField = pinType != kInvalidComponentType && ctx.scriptHost != nullptr
            && ctx.scriptHost->IsScriptComponent(pinType);
        if (scriptField && ImGui::GetIO().KeyShift && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", Tr(StrId::Insp_OpenFieldSource));
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                pendingFieldSource_ = ScriptFieldSourceRequest{ pin.component, pin.field, ScriptLang::Cpp };
            }
        } else if (r.field != nullptr && r.field->tooltip != nullptr && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", r.field->tooltip);
        }
        const char* entityName = "";
        if (r.comp != nullptr) {
            if (const NameComponent* name = ctx.scene->GetWorld().GetComponent<NameComponent>(r.entity)) {
                entityName = name->value;
            }
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s / %s", entityName, ComponentDisplayName(pin.component.c_str()));

        ImGui::TableNextColumn();
        if (r.comp != nullptr) {
            ImGui::SetNextItemWidth(-FLT_MIN);
            DrawPinnedValue(*r.field, static_cast<uint8_t*>(r.comp) + r.field->offset);
            // Inspector の HandleEditUndoMulti と同じ: 掴んだときの値と離したときの値で 1 つの Undo にする
            if (ImGui::IsItemActivated() && !undo.IsRecording()) {
                undo.BeginRecord("Modify", selection);
                undo.CaptureBefore(*ctx.scene, pin.fileId);
            }
            if (undo.IsRecording()) {
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    undo.CaptureAfter(*ctx.scene, pin.fileId);
                    undo.EndRecord(selection);
                } else if (ImGui::IsItemDeactivated()) {
                    undo.CancelRecord(); // 値を変えずに離した
                }
            }
        } else {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", Tr(StrId::FeelMon_PinMissing));
        }

        ImGui::TableNextColumn();
        if (ImGui::SmallButton("x")) {
            removeIndex = i;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", Tr(StrId::FeelMon_PinRemove));
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
    if (removeIndex != kNoRemove) {
        settings.feelPins.erase(settings.feelPins.begin() + static_cast<std::ptrdiff_t>(removeIndex));
        settings.Save();
    }
}

void FeelMonitorWindow::OnImGui(EngineContext& ctx, EditorSettings& settings, Selection& selection, UndoStack& undo,
                                const std::string& sceneKey)
{
    if (!open) {
        return;
    }
    if (!ImGui::Begin(Tr(StrId::Win_FeelMonitor), &open)) {
        ImGui::End();
        return;
    }
    if (ImGui::Checkbox(Tr(StrId::FeelMon_MuteCamera), &settings.feelMuteCamera)) {
        settings.Save(); // 描画への反映は EditorApp が毎フレーム ctx.feelMuteCamera へ写す (窓を閉じていても効く)
    }
    if (ctx.scene == nullptr) {
        ImGui::End();
        return;
    }
    DrawTuning(ctx, settings, selection, undo, sceneKey);

    const Scene& scene = *ctx.scene;
    const TimeControl& tc = scene.Time();

    ImGui::SeparatorText(Tr(StrId::FeelMon_Time));
    if (ImGui::BeginTable("##time", 2, kValueTableFlags)) {
        IntRow(Tr(StrId::Feel_HitStop), tc.freezeTicks);
        IntRow(Tr(StrId::Feel_SlowPercent), tc.CurrentSlowPercent());
        IntRow(Tr(StrId::Feel_SlowHold), tc.slowHoldTicks);
        IntRow(Tr(StrId::FeelMon_RecoverLeft), tc.slowRecoverLeft);
        IntRow(Tr(StrId::FeelMon_BaseScale), tc.scalePercent);
        ImGui::EndTable();
    }

    ImGui::SeparatorText(Tr(StrId::FeelMon_Playing));
    const FeelState& fs = scene.Feel();
    if (fs.ActiveCount() == 0) {
        ImGui::TextDisabled("%s", Tr(StrId::FeelMon_None));
    } else if (ImGui::BeginTable("##feel", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("#");
        ImGui::TableSetupColumn(Tr(StrId::FeelMon_ColSource));
        ImGui::TableSetupColumn(Tr(StrId::FeelMon_ColIntensity));
        ImGui::TableSetupColumn(Tr(StrId::FeelMon_ColAge));
        ImGui::TableSetupColumn(Tr(StrId::FeelMon_ColChannels));
        ImGui::TableHeadersRow();
        for (uint32_t i = 0; i < kMaxFeelInstances; ++i) {
            const FeelInstance& s = fs.Slot(i);
            if (s.active == 0) {
                continue;
            }
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%u", i);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(SourceName(s.sourceKey).c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", static_cast<double>(s.intensity));
            ImGui::TableNextColumn();
            ImGui::Text("%d / %d", s.ageTicks, FeelPresentationTicks(s.desc));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(Channels(s.desc).c_str());
        }
        ImGui::EndTable();
    }

    // いまの出力 (最新 tick の値。描画は補間で間を出す)
    ImGui::SeparatorText(Tr(StrId::FeelMon_Output));
    const FeelFrameOutput o = EvaluateFeel(fs, 1.0f, FeelOutputScale{});
    if (ImGui::BeginTable("##out", 2, kValueTableFlags)) {
        Vec3Row(Tr(StrId::FeelMon_CamOffset), o.camPos, 3);
        Vec3Row(Tr(StrId::FeelMon_CamRot), o.camRotDeg, 2);
        FloatRow(Tr(StrId::Feel_KickFov), o.fovDeg, 2, true);
        FloatRow(Tr(StrId::Feel_RumbleLow), o.rumbleLow, 2, false);
        FloatRow(Tr(StrId::Feel_RumbleHigh), o.rumbleHigh, 2, false);
        FloatRow(Tr(StrId::Feel_FlashVignette), o.vignette, 3, true);
        FloatRow(Tr(StrId::Feel_FlashExposure), o.exposure, 3, true);
        FloatRow(Tr(StrId::FeelMon_FlashWeight), o.flashWeight, 2, false);
        ImGui::EndTable();
    }

    // 先行入力 (bufferTicks を持つアクションだけ、レーン 0)
    ImGui::SeparatorText(Tr(StrId::FeelMon_Buffer));
    bool anyBuffer = false;
    bool anyBufferTable = false;
    if (ctx.inputActions != nullptr) {
        const std::vector<InputActionDef>& actions = ctx.inputActions->Actions();
        for (size_t i = 0; i < actions.size() && i < kMaxBufferedActions; ++i) {
            if (actions[i].bufferTicks == 0) {
                continue;
            }
            anyBuffer = true;
            const uint8_t age = scene.InputBuffer().pressAge[0][i];
            // 訳文は %s の引数として渡す (書式は固定)。アクション名はラベル列
            char value[64];
            if (age == kInputBufferNone) {
                std::snprintf(value, sizeof(value), "%s %d", Tr(StrId::FeelMon_BufClosed),
                              static_cast<int>(actions[i].bufferTicks));
            } else {
                std::snprintf(value, sizeof(value), "%s %d / %d", Tr(StrId::FeelMon_BufOpen), static_cast<int>(age),
                              static_cast<int>(actions[i].bufferTicks));
            }
            if (!anyBufferTable) {
                anyBufferTable = ImGui::BeginTable("##buffer", 2, kValueTableFlags);
            }
            if (anyBufferTable) {
                ValueRow(actions[i].name.c_str(), value);
            }
        }
    }
    if (anyBufferTable) {
        ImGui::EndTable();
    }
    if (!anyBuffer) {
        ImGui::TextDisabled("%s", Tr(StrId::FeelMon_NoBuffer));
    }
    ImGui::End();
}

} // namespace mye
