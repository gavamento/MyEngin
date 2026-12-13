#include "Editor/App/EditorSettings.h"

#include <filesystem>
#include <fstream>

#include "nlohmann/json.hpp"

#include "Engine/Core/Diagnostics/Log.h"

namespace mye {
namespace {

// OverlayColorId の並びと同じ (追加・更新・削除・競合)
constexpr const char* kAiChangeColorKeys[kOverlayColorCount] = {
    "aiChangeColorAdded", "aiChangeColorModified", "aiChangeColorRemoved", "aiChangeColorConflict",
};

} // namespace

void EditorSettings::Load(const std::wstring& dir)
{
    path_ = dir + L"\\editor_settings.json";
    std::ifstream f(std::filesystem::path(path_), std::ios::binary);
    if (!f) {
        return;
    }
    try {
        nlohmann::json root;
        f >> root;
        lastScenePath = root.value("lastScenePath", lastScenePath);
        externalEditorCmd = root.value("externalEditorCmd", externalEditorCmd);
        // Save は既定値のままでもキーを書くので、旧既定値は「選んだ値」と区別できない。
        // 旧既定値と完全一致するときだけ移行し、手で変えた値は残す
        if (externalEditorCmd == kLegacyExternalEditorCmd) {
            externalEditorCmd = kExternalEditorVisualStudio;
        }
        snapTranslate = root.value("snapTranslate", snapTranslate);
        snapRotateDeg = root.value("snapRotateDeg", snapRotateDeg);
        snapScale = root.value("snapScale", snapScale);
        gridVisible = root.value("gridVisible", gridVisible);
        camMoveSpeed = root.value("camMoveSpeed", camMoveSpeed);
        scmAutoFetch = root.value("scmAutoFetch", scmAutoFetch);
        scmFetchIntervalMin = root.value("scmFetchIntervalMin", scmFetchIntervalMin);
        particleCompareMode = root.value("particleCompareMode", particleCompareMode);
        particleCompareOffsetX = root.value("particleCompareOffsetX", particleCompareOffsetX);
        particleCpuSimd = root.value("particleCpuSimd", particleCpuSimd);
        feelMuteCamera = root.value("feelMuteCamera", feelMuteCamera);
        lookInSceneView = root.value("lookInSceneView", lookInSceneView);
        sceneViewShowUi = root.value("sceneViewShowUi", sceneViewShowUi);
        uiNavVisualize = root.value("uiNavVisualize", uiNavVisualize);
        gameViewPreset = root.value("gameViewPreset", gameViewPreset);
        if (root.contains("gameViewUserPresets") && root["gameViewUserPresets"].is_array()) {
            gameViewUserPresets.clear();
            for (const nlohmann::json& item : root["gameViewUserPresets"]) {
                // 壊れた 1 件で他を失わない。寸法は 1..8192、名前は空と重複を捨てる (id が名前なので一意でないと選べない)
                if (!item.is_object() || !item.contains("name") || !item["name"].is_string()
                    || !item.contains("w") || !item["w"].is_number_integer()
                    || !item.contains("h") || !item["h"].is_number_integer()) {
                    continue;
                }
                GameViewUserPreset preset;
                preset.name = item["name"].get<std::string>();
                preset.fixedResolution = item.contains("fixed") && item["fixed"].is_boolean() && item["fixed"].get<bool>();
                preset.w = item["w"].get<int>();
                preset.h = item["h"].get<int>();
                bool duplicate = false;
                for (const GameViewUserPreset& other : gameViewUserPresets) {
                    duplicate = duplicate || other.name == preset.name;
                }
                if (!preset.name.empty() && !duplicate && preset.w >= 1 && preset.w <= 8192 && preset.h >= 1
                    && preset.h <= 8192) {
                    gameViewUserPresets.push_back(std::move(preset));
                }
            }
        }
        if (root.contains("feelPins") && root["feelPins"].is_array()) {
            feelPins.clear();
            for (const nlohmann::json& item : root["feelPins"]) {
                // 型が違う・欠けている項目は捨てる (手で壊した 1 件で他の留めた欄まで失わない)
                if (!item.is_object() || !item.contains("scene") || !item["scene"].is_string()
                    || !item.contains("fileId") || !item["fileId"].is_number_unsigned()
                    || !item.contains("component") || !item["component"].is_string()
                    || !item.contains("field") || !item["field"].is_string()) {
                    continue;
                }
                FeelPin pin;
                pin.scene = item["scene"].get<std::string>();
                pin.fileId = item["fileId"].get<uint64_t>();
                pin.component = item["component"].get<std::string>();
                pin.field = item["field"].get<std::string>();
                if (pin.fileId != 0 && !pin.component.empty() && !pin.field.empty()) {
                    feelPins.push_back(std::move(pin));
                }
            }
        }
        changeTrackingEnabled = root.value("changeTrackingEnabled", changeTrackingEnabled);
        if (root.contains("aiChangeAcks") && root["aiChangeAcks"].is_object()) {
            aiChangeAcks.clear();
            for (const auto& item : root["aiChangeAcks"].items()) {
                if (item.value().is_number_integer()) {
                    aiChangeAcks[item.key()] = item.value().get<int64_t>();
                }
            }
        }
        aiChangeShowOverlay = root.value("aiChangeShowOverlay", aiChangeShowOverlay);
        aiChangeShowGhosts = root.value("aiChangeShowGhosts", aiChangeShowGhosts);
        for (int i = 0; i < kOverlayColorCount; ++i) {
            const char* key = kAiChangeColorKeys[i];
            if (!root.contains(key) || !root[key].is_array() || root[key].size() != 4) {
                continue;
            }
            OverlayColor color = aiChangePalette.colors[i];
            float* components[4] = { &color.r, &color.g, &color.b, &color.a };
            bool valid = true;
            for (int c = 0; c < 4; ++c) {
                valid = valid && root[key][c].is_number();
                if (valid) {
                    *components[c] = root[key][c].get<float>();
                }
            }
            if (valid) {
                aiChangePalette.colors[i] = color;
            }
        }
        profilerTab = root.value("profilerTab", profilerTab);
        profilerAvgFrames = root.value("profilerAvgFrames", profilerAvgFrames);
        profilerHideZero = root.value("profilerHideZero", profilerHideZero);
        profilerSortByCost = root.value("profilerSortByCost", profilerSortByCost);
        profilerItemTiming = root.value("profilerItemTiming", profilerItemTiming);
        profilerCaptureEnabled = root.value("profilerCaptureEnabled", profilerCaptureEnabled);
        profilerCaptureMs = root.value("profilerCaptureMs", profilerCaptureMs);
        if (root.contains("profilerBudgets") && root["profilerBudgets"].is_object()) {
            profilerBudgets.clear();
            for (const auto& item : root["profilerBudgets"].items()) {
                if (item.value().is_number()) {
                    profilerBudgets.push_back(ProfilerBudget{ item.key(), item.value().get<float>() });
                }
            }
        }
        if (root.contains("gameLift") && root["gameLift"].is_object()) {
            const nlohmann::json& g = root["gameLift"];
            // 型が違うキーは value() が例外を投げるので、キーごとに型を見て読む (壊れた値は既定のまま)
            const auto readString = [&g](const char* key, std::string& out) {
                if (g.contains(key) && g[key].is_string()) {
                    out = g[key].get<std::string>();
                }
            };
            const auto readInt = [&g](const char* key, int& out) {
                if (g.contains(key) && g[key].is_number_integer()) {
                    out = g[key].get<int>();
                }
            };
            readString("region", gameLift.region);
            readString("locationSuffix", gameLift.locationSuffix);
            readString("anywhereFleetName", gameLift.anywhereFleetName);
            readString("computeName", gameLift.computeName);
            readString("ipAddress", gameLift.ipAddress);
            readInt("port", gameLift.port);
            readInt("maxPlayers", gameLift.maxPlayers);
            readString("anywhereFleetId", gameLift.anywhereFleetId);
            SanitizeGameLiftSettings(gameLift);
        }
    } catch (const nlohmann::json::exception& ex) {
        MYE_LOG_WARN("editor_settings.json parse error: %s", ex.what());
    }
}

void EditorSettings::Save() const
{
    if (path_.empty()) {
        return;
    }
    // 既存の内容を保持しつつエディタ設定キーのみ更新 (マージ保存)
    nlohmann::json root;
    {
        std::ifstream f(std::filesystem::path(path_), std::ios::binary);
        if (f) {
            try {
                f >> root;
            } catch (const nlohmann::json::exception&) {
                root = nlohmann::json::object();
            }
        }
    }
    root["lastScenePath"] = lastScenePath;
    root["externalEditorCmd"] = externalEditorCmd;
    root["snapTranslate"] = snapTranslate;
    root["snapRotateDeg"] = snapRotateDeg;
    root["snapScale"] = snapScale;
    root["gridVisible"] = gridVisible;
    root["camMoveSpeed"] = camMoveSpeed;
    root["scmAutoFetch"] = scmAutoFetch;
    root["scmFetchIntervalMin"] = scmFetchIntervalMin;
    root["particleCompareMode"] = particleCompareMode;
    root["particleCompareOffsetX"] = particleCompareOffsetX;
    root["particleCpuSimd"] = particleCpuSimd;
    root["feelMuteCamera"] = feelMuteCamera;
    root["lookInSceneView"] = lookInSceneView;
    root["sceneViewShowUi"] = sceneViewShowUi;
    root["uiNavVisualize"] = uiNavVisualize;
    root["gameViewPreset"] = gameViewPreset;
    {
        nlohmann::json presets = nlohmann::json::array();
        for (const GameViewUserPreset& preset : gameViewUserPresets) {
            presets.push_back({ { "name", preset.name }, { "fixed", preset.fixedResolution }, { "w", preset.w }, { "h", preset.h } });
        }
        root["gameViewUserPresets"] = presets;
    }
    {
        nlohmann::json pins = nlohmann::json::array();
        for (const FeelPin& pin : feelPins) {
            pins.push_back({ { "scene", pin.scene }, { "fileId", pin.fileId }, { "component", pin.component }, { "field", pin.field } });
        }
        root["feelPins"] = pins;
    }
    root["changeTrackingEnabled"] = changeTrackingEnabled;
    {
        nlohmann::json acks = nlohmann::json::object();
        for (const auto& [documentId, revisionId] : aiChangeAcks) {
            acks[documentId] = revisionId;
        }
        root["aiChangeAcks"] = acks;
    }
    root["aiChangeShowOverlay"] = aiChangeShowOverlay;
    root["aiChangeShowGhosts"] = aiChangeShowGhosts;
    for (int i = 0; i < kOverlayColorCount; ++i) {
        const OverlayColor& color = aiChangePalette.colors[i];
        root[kAiChangeColorKeys[i]] = nlohmann::json::array({ color.r, color.g, color.b, color.a });
    }
    root["profilerTab"] = profilerTab;
    root["profilerAvgFrames"] = profilerAvgFrames;
    root["profilerHideZero"] = profilerHideZero;
    root["profilerSortByCost"] = profilerSortByCost;
    root["profilerItemTiming"] = profilerItemTiming;
    root["profilerCaptureEnabled"] = profilerCaptureEnabled;
    root["profilerCaptureMs"] = profilerCaptureMs;
    {
        nlohmann::json budgets = nlohmann::json::object();
        for (const ProfilerBudget& budget : profilerBudgets) {
            budgets[budget.key] = budget.ms;
        }
        root["profilerBudgets"] = budgets;
    }
    {
        // 認証トークン・資格情報は書かない (GameLiftSettings がそもそも持たない)
        nlohmann::json g = nlohmann::json::object();
        g["region"] = gameLift.region;
        g["locationSuffix"] = gameLift.locationSuffix;
        g["anywhereFleetName"] = gameLift.anywhereFleetName;
        g["computeName"] = gameLift.computeName;
        g["ipAddress"] = gameLift.ipAddress;
        g["port"] = gameLift.port;
        g["maxPlayers"] = gameLift.maxPlayers;
        g["anywhereFleetId"] = gameLift.anywhereFleetId;
        root["gameLift"] = g;
    }

    std::ofstream f(std::filesystem::path(path_), std::ios::binary);
    if (f) {
        const std::string text = root.dump(2);
        f.write(text.data(), static_cast<std::streamsize>(text.size()));
    }
}

} // namespace mye
