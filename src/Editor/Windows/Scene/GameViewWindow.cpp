#include "Editor/Windows/Scene/GameViewWindow.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Editor/Scene/Selection.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Localization/Localization.h"
#include "Engine/Engine/Rendering/RenderSystem.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Engine/UI/UILayout.h"
#include "Engine/Engine/UI/UILayoutGroup.h" // M75e: LayoutScratch
#include "Engine/Engine/UI/UIRenderer.h"
#include "Engine/Renderer/Pipeline/RenderPath.h"

#include "Engine/Renderer/ImGui/ImGuiTheme.h" // themeColor (意味色)

#include "Engine/Engine/Rendering/LookOverride.h"
#include "imgui.h"

namespace mye {

CompareLayout ComputeCompareLayout(float imageWidth, float split)
{
    CompareLayout layout;
    if (imageWidth <= 0.0f) {
        return layout;
    }
    const float clamped = std::clamp(split, kCompareSplitMin, kCompareSplitMax);
    // 分割線は整数の画素境界へ丸める (左右の画像が 1 画素の隙間・重なりなく接する)
    layout.splitPx = std::floor(imageWidth * clamped + 0.5f);
    layout.uvSplit = layout.splitPx / imageWidth;
    return layout;
}

float CompareSplitFromMouse(float mouseX, float imageLeft, float imageWidth)
{
    if (imageWidth <= 0.0f) {
        return 0.5f;
    }
    return std::clamp((mouseX - imageLeft) / imageWidth, kCompareSplitMin, kCompareSplitMax);
}

InputRect GameMouseAreaFor(const InputRect& imageRect, bool compare, bool dividerHoveredLastFrame, bool dividerPressed,
                           bool pressedOutsideImage)
{
    // 帯を除いた矩形は 1 枚で表せないので、帯に触れている間は 0 にする
    if (pressedOutsideImage || (compare && (dividerHoveredLastFrame || dividerPressed))) {
        return InputRect{};
    }
    return imageRect;
}

namespace {

GameViewPreset MakeBuiltin(GameViewPresetKind kind, int w, int h)
{
    GameViewPreset preset;
    preset.kind = kind;
    preset.w = w;
    preset.h = h;
    char buf[48];
    snprintf(buf, sizeof(buf), kind == GameViewPresetKind::Ratio ? "ratio:%d:%d" : "res:%dx%d", w, h);
    preset.id = buf;
    return preset;
}

// コンボに出す名前。比率は "16:9"、固定は "1920x1080"、縦持ちには注記を付ける
std::string PresetLabel(const GameViewPreset& preset)
{
    if (preset.kind == GameViewPresetKind::Free) {
        return Tr(StrId::GameView_ResFree);
    }
    if (preset.user) {
        return preset.id.substr(5); // "user:" の後ろ = 名前
    }
    char buf[96];
    snprintf(buf, sizeof(buf), preset.kind == GameViewPresetKind::Ratio ? "%d:%d" : "%dx%d", preset.w, preset.h);
    std::string label = buf;
    if (preset.h > preset.w) {
        label += " ";
        label += Tr(StrId::GameView_ResPortrait);
    } else if (preset.kind == GameViewPresetKind::Fixed && preset.w == 2560 && preset.h == 1080) {
        label += " ";
        label += Tr(StrId::GameView_ResUltrawide); // 比率の項目 "21:9" と同じ形だと分かるようにする
    }
    return label;
}

} // namespace

const std::vector<GameViewPreset>& GameViewBuiltinPresets()
{
    static const std::vector<GameViewPreset> kPresets = {
        MakeBuiltin(GameViewPresetKind::Ratio, 16, 9),     MakeBuiltin(GameViewPresetKind::Ratio, 16, 10),
        MakeBuiltin(GameViewPresetKind::Ratio, 4, 3),      MakeBuiltin(GameViewPresetKind::Ratio, 1, 1),
        MakeBuiltin(GameViewPresetKind::Ratio, 21, 9),     MakeBuiltin(GameViewPresetKind::Ratio, 9, 16),
        MakeBuiltin(GameViewPresetKind::Fixed, 1280, 720), MakeBuiltin(GameViewPresetKind::Fixed, 1920, 1080),
        MakeBuiltin(GameViewPresetKind::Fixed, 2560, 1440), MakeBuiltin(GameViewPresetKind::Fixed, 3840, 2160),
        MakeBuiltin(GameViewPresetKind::Fixed, 2560, 1080), MakeBuiltin(GameViewPresetKind::Fixed, 1080, 1920),
        MakeBuiltin(GameViewPresetKind::Fixed, 1170, 2532),
    };
    return kPresets;
}

GameViewPreset GameViewFreePreset()
{
    GameViewPreset preset;
    preset.id = "free";
    return preset;
}

GameViewPreset GameViewUserPresetToPreset(const EditorSettings::GameViewUserPreset& user)
{
    GameViewPreset preset;
    preset.id = "user:" + user.name;
    preset.kind = user.fixedResolution ? GameViewPresetKind::Fixed : GameViewPresetKind::Ratio;
    preset.w = user.w;
    preset.h = user.h;
    preset.user = true;
    return preset;
}

GameViewPreset ResolveGameViewPreset(const EditorSettings& settings, const std::string& id)
{
    for (const GameViewPreset& preset : GameViewBuiltinPresets()) {
        if (preset.id == id) {
            return preset;
        }
    }
    for (const EditorSettings::GameViewUserPreset& user : settings.gameViewUserPresets) {
        GameViewPreset preset = GameViewUserPresetToPreset(user);
        if (preset.id == id) {
            return preset;
        }
    }
    return GameViewFreePreset();
}

bool CanAddGameViewUserPreset(const EditorSettings& settings, const std::string& name, int w, int h)
{
    if (name.empty() || w < 1 || w > kGameViewMaxDimension || h < 1 || h > kGameViewMaxDimension) {
        return false;
    }
    for (const EditorSettings::GameViewUserPreset& user : settings.gameViewUserPresets) {
        if (user.name == name) {
            return false;
        }
    }
    return true;
}

GameViewLayout ComputeGameViewLayout(const GameViewPreset& preset, float availW, float availH)
{
    GameViewLayout layout;
    layout.imageW = availW;
    layout.imageH = availH;
    if (preset.kind == GameViewPresetKind::Fixed && preset.w > 0 && preset.h > 0) {
        // 拡大はしない: パネルより小さければ等倍、大きければ縦横比を保って収める。
        // 表示寸法は整数画素へ切り捨てる (GameArea が整数なので、描く矩形とマウスの矩形を一致させる)
        const float fitX = availW / static_cast<float>(preset.w);
        const float fitY = availH / static_cast<float>(preset.h);
        const float shrink = std::clamp((std::min)(fitX, fitY), 0.0f, 1.0f);
        layout.shrink = shrink;
        layout.imageW = shrink >= 1.0f ? static_cast<float>(preset.w) : std::floor(static_cast<float>(preset.w) * shrink);
        layout.imageH = shrink >= 1.0f ? static_cast<float>(preset.h) : std::floor(static_cast<float>(preset.h) * shrink);
        layout.renderW = preset.w;
        layout.renderH = preset.h;
        return layout;
    }
    if (preset.kind == GameViewPresetKind::Ratio && preset.w > 0 && preset.h > 0 && availW > 1 && availH > 1) {
        const float ratio = static_cast<float>(preset.w) / static_cast<float>(preset.h);
        if (availW / availH > ratio) {
            layout.imageW = availH * ratio; // 横に余白
        } else {
            layout.imageH = availW / ratio; // 縦に余白
        }
    }
    layout.renderW = static_cast<int>((std::max)(layout.imageW, 16.0f));
    layout.renderH = static_cast<int>((std::max)(layout.imageH, 16.0f));
    return layout;
}

void GameViewWindow::OnRenderViews(EngineContext& ctx)
{
    // 見えていない (閉じた / タブの裏) なら描かない。SceneView と同じ規則
    if (!shownLastFrame_ || desiredW_ <= 0 || desiredH_ <= 0) {
        return;
    }
    rt_.Resize(*ctx.device, desiredW_, desiredH_);
    if (!rt_.IsValid()) {
        return;
    }
    // 1 枚描いてゲーム内 UI を重ねる。戻り値 = カメラがあったか。ワールド追従 UI の射影は
    // 描いた直後の Render のカメラを使う (OnImGui のアウトラインも最後に描いた分の値を読む)
    const auto renderOne = [&](RenderTexture& rt, uint32_t viewKey, const LookOverride* look, uint32_t clockViewKey) {
        FrameTarget target;
        target.rtv = rt.RTV();
        target.dsv = rt.DSV();
        target.width = rt.Width();
        target.height = rt.Height();
        target.depthSRV = rt.DepthSRV();       // M42a
        target.dsvReadOnly = rt.DSVReadOnly();
        target.viewKey = viewKey;
        target.look = look; // ルック窓の試し (M109f)。null なら従来と同じ
        target.clockViewKey = clockViewKey;
        const bool found = ctx.renderSystem->Render(ctx.scene->GetWorld(), *ctx.device, *ctx.renderPath,
                                                    *ctx.shaders, *ctx.resources, target, nullptr,
                                                    ctx.particles, ctx.vfx);
        uiWcValid_ = ctx.renderSystem->lastCamValid;
        uiWc_.viewProj = ctx.renderSystem->lastViewProjNoJitter;
        uiWc_.prevWorld = ctx.renderSystem->prevWorld;
        uiWc_.alpha = ctx.renderSystem->interpAlpha;
        // M21: ゲーム内 UI を RT に重ねる。左右比較では両方に重ねる (片側だけ UI が出ない比較にしない)。
        // ★M70c: ハイライトはエンジンが確定した対話状態そのもの。編集中 (非 Play) は
        //   tick が回らないので状態は既定 (全部 null) = ハイライト無し
        if (ctx.uiRenderer) {
            ctx.uiRenderer->Render(ctx.scene->GetWorld(), *ctx.device, *ctx.shaders, *ctx.resources,
                                   target.rtv, target.width, target.height, &ctx.scene->UI(),
                                   uiWcValid_ ? &uiWc_ : nullptr);
        }
        return found;
    };

    // 左右比較: 左 = 適用中 (look なし、viewKey 1)、右 = 試し (viewKey 3)。左は右の描画通番に時計を揃え
    // (clockViewKey = 3。揃え先の通番は右の描画後に進むので左を先に描く)、gTime とジッタが左右で一致する
    if (compareRequested_ && !CompareAllowed(ctx.renderSceneToBackbuffer) && !compareBlockWarned_) {
        compareBlockWarned_ = true;
        MYE_LOG_WARN("[look] compare view disabled: this run renders the scene into the backbuffer (viewKey 1 is in use)");
    }
    compareActive_ = compareRequested_ && CompareAllowed(ctx.renderSceneToBackbuffer);
    if (compareActive_) {
        rtLeft_.Resize(*ctx.device, desiredW_, desiredH_);
        compareActive_ = rtLeft_.IsValid();
    }
    if (compareActive_) {
        if (!compareWasActive_) {
            ctx.renderSystem->ResetViewHistory(1); // 前回の比較の残りを引き継がない
        }
        renderOne(rtLeft_, 1, nullptr, 3);
    } else if (rtLeft_.IsValid()) {
        rtLeft_.Release();
    }
    compareWasActive_ = compareActive_;
    hasCamera_ = renderOne(rt_, 3, look_, FrameTarget::kNoClockView);
}

void GameViewWindow::OnImGui(EngineContext& ctx, const Selection& selection)
{
    // 前フレームのホバーは読んだらすぐ落とす (画像を描けなかったフレームを挟めば持ち越さない)
    const bool dividerHoveredLastFrame = dividerHovered_;
    dividerHovered_ = false;
    gameArea_ = {}; // 画像を描けたフレームだけ下で埋める (早期 return = 見えていない)
    shownLastFrame_ = false;
    if (!open) {
        return;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const bool visible = ImGui::Begin(Tr(StrId::Win_Game), &open);
    ImGui::PopStyleVar();
    if (!visible) {
        ImGui::End();
        return;
    }
    shownLastFrame_ = true;

    // ---- ツールバー (アスペクト比 / 統計オーバーレイ) ----
    // settings_ が無い (テストなど) ときは Free のまま。選択を変えたら保存する
    EditorSettings fallbackSettings;
    EditorSettings& settings = settings_ ? *settings_ : fallbackSettings;
    const GameViewPreset preset = ResolveGameViewPreset(settings, settings.gameViewPreset);
    bool openAddPopup = false;
    ImGui::SetNextItemWidth(150);
    if (ImGui::BeginCombo("##aspect", PresetLabel(preset).c_str(), ImGuiComboFlags_HeightLargest)) {
        const auto selectable = [&](const GameViewPreset& item) {
            if (ImGui::Selectable(PresetLabel(item).c_str(), item.id == preset.id)) {
                settings.gameViewPreset = item.id;
                if (settings_) {
                    settings_->Save();
                }
            }
        };
        selectable(GameViewFreePreset());
        ImGui::SeparatorText(Tr(StrId::GameView_ResRatios));
        for (const GameViewPreset& item : GameViewBuiltinPresets()) {
            if (item.kind == GameViewPresetKind::Ratio) {
                selectable(item);
            }
        }
        ImGui::SeparatorText(Tr(StrId::GameView_ResFixed));
        for (const GameViewPreset& item : GameViewBuiltinPresets()) {
            if (item.kind == GameViewPresetKind::Fixed) {
                selectable(item);
            }
        }
        ImGui::SeparatorText(Tr(StrId::GameView_ResUser));
        for (const EditorSettings::GameViewUserPreset& user : settings.gameViewUserPresets) {
            GameViewPreset item = GameViewUserPresetToPreset(user);
            ImGui::PushID(item.id.c_str());
            // 名前の後ろへ寸法を添える (種類は区切りではなく見た目で分からないため)
            char dims[48];
            snprintf(dims, sizeof(dims), item.kind == GameViewPresetKind::Ratio ? "  (%d:%d)" : "  (%dx%d)", item.w, item.h);
            if (ImGui::Selectable((user.name + dims).c_str(), item.id == preset.id)) {
                settings.gameViewPreset = item.id;
                if (settings_) {
                    settings_->Save();
                }
            }
            ImGui::PopID();
        }
        if (settings_ && ImGui::Selectable(Tr(StrId::GameView_ResAdd))) {
            openAddPopup = true; // OpenPopup はコンボを閉じた後 (コンボのポップアップの子になると一緒に閉じる)
        }
        ImGui::EndCombo();
    }
    if (openAddPopup) {
        addName_[0] = '\0';
        ImGui::OpenPopup("##gameViewAddRes");
    }
    if (preset.user && settings_) {
        ImGui::SameLine();
        if (ImGui::Button(Tr(StrId::Common_Delete))) {
            auto& list = settings_->gameViewUserPresets;
            list.erase(std::remove_if(list.begin(), list.end(),
                                      [&](const EditorSettings::GameViewUserPreset& user) {
                                          return "user:" + user.name == preset.id;
                                      }),
                       list.end());
            settings_->gameViewPreset = "free";
            settings_->Save();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", Tr(StrId::GameView_ResDeleteTip));
        }
    }
    if (ImGui::BeginPopup("##gameViewAddRes")) {
        ImGui::TextUnformatted(Tr(StrId::GameView_ResAddTitle));
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::InputText(Tr(StrId::GameView_ResName), addName_, sizeof(addName_));
        const char* kinds[] = { Tr(StrId::GameView_ResKindRatio), Tr(StrId::GameView_ResKindFixed) };
        int kindIndex = addFixed_ ? 1 : 0;
        if (ImGui::Combo(Tr(StrId::GameView_ResKind), &kindIndex, kinds, 2)) {
            addFixed_ = kindIndex == 1;
        }
        ImGui::InputInt(Tr(StrId::GameView_ResWidth), &addW_, 0);
        ImGui::InputInt(Tr(StrId::GameView_ResHeight), &addH_, 0);
        addW_ = std::clamp(addW_, 1, kGameViewMaxDimension);
        addH_ = std::clamp(addH_, 1, kGameViewMaxDimension);
        const bool canAdd = CanAddGameViewUserPreset(settings, addName_, addW_, addH_);
        if (!canAdd && addName_[0] != '\0') {
            ImGui::TextColored(themeColor::Warning, "%s", Tr(StrId::GameView_ResNameInUse));
        }
        ImGui::BeginDisabled(!canAdd);
        if (ImGui::Button(Tr(StrId::Common_Ok))) {
            EditorSettings::GameViewUserPreset user;
            user.name = addName_;
            user.fixedResolution = addFixed_;
            user.w = addW_;
            user.h = addH_;
            settings.gameViewUserPresets.push_back(user);
            settings.gameViewPreset = GameViewUserPresetToPreset(user).id;
            if (settings_) {
                settings_->Save();
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(Tr(StrId::Common_Cancel))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::Checkbox(Tr(StrId::GameView_Stats), &showStats_);
    const float toolbarY = ImGui::GetItemRectMin().y;
    ImGui::Separator();

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const GameViewLayout viewLayout = ComputeGameViewLayout(preset, avail.x, avail.y);
    // 縮小表示の倍率 (等倍では出さない)。ツールバーの右端
    if (viewLayout.shrink < 1.0f && preset.kind == GameViewPresetKind::Fixed) {
        char scaleText[64];
        snprintf(scaleText, sizeof(scaleText), "%s %.2fx", Tr(StrId::GameView_ResShrunk), viewLayout.shrink);
        const float textW = ImGui::CalcTextSize(scaleText).x;
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - textW - 10.0f, toolbarY + 2.0f),
            ImGui::ColorConvertFloat4ToU32(themeColor::Warning), scaleText);
    }
    ImVec2 imgSize(viewLayout.imageW, viewLayout.imageH);
    desiredW_ = viewLayout.renderW;
    desiredH_ = viewLayout.renderH;

    if (rt_.IsValid()) {
        // レターボックス: 余白分だけカーソルを中央寄せ。固定解像度は整数画素へ揃える (等倍でぼかさない)
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        ImVec2 off((avail.x - imgSize.x) * 0.5f, (avail.y - imgSize.y) * 0.5f);
        if (preset.kind == GameViewPresetKind::Fixed) {
            off = ImVec2(std::floor(off.x), std::floor(off.y));
        }
        ImGui::SetCursorScreenPos(ImVec2(cursor.x + off.x, cursor.y + off.y));
        const ImVec2 imgPos = ImGui::GetCursorScreenPos();
        // ★画像の上のクリックは見えないボタンが受ける。ImGui::Image は操作を受けないアイテムなので、
        //   そのままだと本体クリックが「ウィンドウのドラッグ移動」になり、浮いた Game ウィンドウが
        //   カーソルロック (毎フレーム中央へ SetCursorPos) と噛み合って毎フレーム同じ向きへ
        //   (中央 − クリック点) ずつ動き、画面外へ飛んでいった。ゲームの入力は Win32 の生入力を
        //   gameArea_ で絞って読むので、ImGui がここでクリックを持っても影響しない
        // 左右比較の分割線のつかみ代 (画像の中の縦帯)。ここを押した間はゲームへクリックを渡さない (下の gameArea_)
        const bool compare = compareActive_ && rtLeft_.IsValid();
        const CompareLayout layout = ComputeCompareLayout(imgSize.x, compareSplit_);
        constexpr float kDividerGrab = 12.0f;
        const float dividerX = imgPos.x + layout.splitPx;
        if (!compare || !ImGui::GetIO().MouseDown[ImGuiMouseButton_Left]) {
            dividerPressed_ = false;
        }
        if (imgSize.x > 0.0f && imgSize.y > 0.0f) {
            if (compare) {
                ImGui::SetNextItemAllowOverlap(); // 後から重ねる分割線のつかみが優先される
            }
            ImGui::InvisibleButton("##gameImage", imgSize,
                                   ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight
                                       | ImGuiButtonFlags_MouseButtonMiddle);
            ImDrawList* imageDl = ImGui::GetWindowDrawList();
            const ImVec2 imgEnd(imgPos.x + imgSize.x, imgPos.y + imgSize.y);
            if (compare) {
                // 分割線の x で、左の画像の左側と右の画像の右側を切り貼りする (合成パスは使わない)
                imageDl->AddImage(reinterpret_cast<ImTextureID>(rtLeft_.SRV()), imgPos,
                                  ImVec2(dividerX, imgEnd.y), ImVec2(0.0f, 0.0f), ImVec2(layout.uvSplit, 1.0f));
                imageDl->AddImage(reinterpret_cast<ImTextureID>(rt_.SRV()), ImVec2(dividerX, imgPos.y), imgEnd,
                                  ImVec2(layout.uvSplit, 0.0f), ImVec2(1.0f, 1.0f));
            } else {
                imageDl->AddImage(reinterpret_cast<ImTextureID>(rt_.SRV()), imgPos, imgEnd);
            }
            if (compare) {
                ImGui::SetCursorScreenPos(ImVec2(dividerX - kDividerGrab * 0.5f, imgPos.y));
                ImGui::InvisibleButton("##compareDivider", ImVec2(kDividerGrab, imgSize.y), ImGuiButtonFlags_MouseButtonLeft);
                if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
                }
                dividerHovered_ = ImGui::IsItemHovered();
                if (ImGui::IsItemActivated()) {
                    dividerPressed_ = true;
                }
                if (ImGui::IsItemActive()) {
                    compareSplit_ = CompareSplitFromMouse(ImGui::GetIO().MousePos.x, imgPos.x, imgSize.x);
                }
                // 縦の分割線 (2 px、アクセント色) とつまみ
                const ImU32 accent = ImGui::ColorConvertFloat4ToU32(themeColor::Accent);
                imageDl->AddRectFilled(ImVec2(dividerX - 1.0f, imgPos.y), ImVec2(dividerX + 1.0f, imgEnd.y), accent);
                const ImVec2 knob(dividerX, imgPos.y + imgSize.y * 0.5f);
                imageDl->AddCircleFilled(knob, 9.0f, accent, 24);
                const ImU32 arrow = ImGui::ColorConvertFloat4ToU32(themeColor::BgApp);
                imageDl->AddTriangleFilled(ImVec2(knob.x - 2.0f, knob.y - 4.0f), ImVec2(knob.x - 2.0f, knob.y + 4.0f),
                                           ImVec2(knob.x - 6.0f, knob.y), arrow);
                imageDl->AddTriangleFilled(ImVec2(knob.x + 2.0f, knob.y - 4.0f), ImVec2(knob.x + 2.0f, knob.y + 4.0f),
                                           ImVec2(knob.x + 6.0f, knob.y), arrow);
            }
        }
        // ゲームがクリックを受け取る範囲 = この画像 (EngineLoop が範囲外のクリックを捨てる)。
        // ★マルチビューポートは無効 (ImGuiRenderer は Docking だけ) なので、ImGui のスクリーン座標が
        //   そのままメインウィンドウのクライアント px = InputSnapshot.mouseX/Y と同じ系
        InputRect imageRect;
        imageRect.x = static_cast<int32_t>(imgPos.x);
        imageRect.y = static_cast<int32_t>(imgPos.y);
        imageRect.w = static_cast<int32_t>(imgSize.x);
        imageRect.h = static_cast<int32_t>(imgSize.y);
        // ★画像の外で押したボタンを押し続けている間は「見えていない」(w = h = 0) と報告する。
        //   再生中に Scene タブから Game タブへ切り替えると、タブを押した同じフレームで Game が
        //   見えるようになりカーソルロックが掛かる。ロックは毎フレームカーソルを画像の中央へ
        //   SetCursorPos するので、ImGui には「タブを掴んで右下へ引いた」と見えて Game が
        //   ドックから外れ、外れた窓がマウスを追い、中央へ戻されるたびにまた動いて画面外へ飛んだ。
        //   押した位置はフレーム頭で確定する MouseClickedPos で見る (ActiveId は処理順で後から立つ
        //   ことがある)。0 の範囲は EngineLoop でロック保留とクリック全捨てになるが、押したのは
        //   画像の外なのでゲームが受け取るべきクリックは無い。離した次のフレームからロックが掛かる
        const ImGuiIO& mouseIo = ImGui::GetIO();
        bool pressedOutsideImage = false;
        for (int button = 0; button < ImGuiMouseButton_COUNT; ++button) {
            const ImVec2 pressedAt = mouseIo.MouseClickedPos[button];
            const bool pressedInside = pressedAt.x >= imgPos.x && pressedAt.y >= imgPos.y
                                       && pressedAt.x < imgPos.x + imgSize.x && pressedAt.y < imgPos.y + imgSize.y;
            if (mouseIo.MouseDown[button] && !pressedInside) {
                pressedOutsideImage = true;
                break;
            }
        }
        // 分割線の帯 (前フレームのホバー / 押している間) も 0 にする。押した位置と分割線の位置は
        // 比べない (ドラッグで分割線が動くと外れるため)。押した 1 フレーム目は前フレームのホバーで塞ぐ
        gameArea_ = GameMouseAreaFor(imageRect, compare, dividerHoveredLastFrame, dividerPressed_, pressedOutsideImage);

        ImDrawList* dl = ImGui::GetWindowDrawList();
        float statsOffsetY = 0.0f;
        // 押せない札 (半透明の面 + 文字)。clipMin/clipMax の外へははみ出さない (分割線の向こう側へ重ならない)。
        // 戻り値 = 札の高さ
        const auto drawBadge = [&](const char* label, const ImVec4& color, bool alignRight, const ImVec2& clipMin,
                                   const ImVec2& clipMax) {
            const ImVec2 textSize = ImGui::CalcTextSize(label);
            const ImVec2 pad(8.0f, 3.0f);
            const float width = textSize.x + pad.x * 2.0f;
            const float x0 = alignRight ? imgPos.x + imgSize.x - 8.0f - width : imgPos.x + 8.0f;
            const ImVec2 p0(x0, imgPos.y + 6.0f);
            const ImVec2 p1(p0.x + width, p0.y + textSize.y + pad.y * 2.0f);
            ImVec4 face = color;
            face.w = 0.85f;
            dl->PushClipRect(clipMin, clipMax, true);
            dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(face), 4.0f);
            dl->AddText(ImVec2(p0.x + pad.x, p0.y + pad.y), ImGui::ColorConvertFloat4ToU32(themeColor::BgApp), label);
            dl->PopClipRect();
            return p1.y - p0.y;
        };
        const ImVec2 imgEnd(imgPos.x + imgSize.x, imgPos.y + imgSize.y);
        if (compare) {
            // 比較中: 左 = 適用中、右 = 試し中 (試しの変更が無くても分割の意味を示すため常に出す)
            const ImVec2 split(dividerX, imgEnd.y);
            statsOffsetY = drawBadge(Tr(StrId::Look_AppliedLabel), themeColor::Success, false, imgPos, split) + 4.0f;
            drawBadge(Tr(StrId::Look_TrialBadge), themeColor::Warning, true, ImVec2(dividerX, imgPos.y), imgEnd);
        } else if (look_ != nullptr && look_->isTrial) {
            // 試し中の印 (左上)。適用か戻すまで消えない
            statsOffsetY = drawBadge(Tr(StrId::Look_TrialBadge), themeColor::Warning, false, imgPos, imgEnd) + 4.0f;
        }
        if (showStats_) {
            const ImGuiIO& io = ImGui::GetIO();
            char buf[128];
            snprintf(buf, sizeof(buf), "%.0f fps  %.2f ms\n%u entities  tick %llu", io.Framerate,
                     1000.0f / io.Framerate, ctx.scene->GetWorld().AliveCount(),
                     static_cast<unsigned long long>(ctx.tickIndex));
            dl->AddText(ImVec2(imgPos.x + 8, imgPos.y + 6 + statsOffsetY),
                        ImGui::ColorConvertFloat4ToU32(themeColor::Success), buf);
        }
        if (!hasCamera_) {
            dl->AddText(ImVec2(imgPos.x + imgSize.x * 0.5f - 60.0f, imgPos.y + imgSize.y * 0.5f),
                        ImGui::ColorConvertFloat4ToU32(themeColor::Warning),
                        "No CameraComponent in scene");
        }

        // ---- 選択 UI 要素の解決済み矩形アウトライン (M51f) ----
        // UIRenderer と同じ uilayout::ResolveRect を**同じキャンバス**で解く = 描画とズレない
        // (M70b: RT 実寸ではなく RT から求めたキャンバスで解き、結果に canvas.scale を掛ける)。
        // キャンバス px → 表示 px はさらにスケール変換 (RT はリサイズが 1 フレーム遅れるので、
        // 窓リサイズ中だけ僅かに伸縮するが表示専用なので許容)
        {
            World& world = ctx.scene->GetWorld();
            const uilayout::CanvasInfo canvas = uilayout::CanvasSize(rt_.Width(), rt_.Height());
            const float sx = imgSize.x / static_cast<float>(rt_.Width()) * canvas.scale;
            const float sy = imgSize.y / static_cast<float>(rt_.Height()) * canvas.scale;
            uilayout::LayoutScratch layoutScratch; // M75e: 選択ぶんの解決で自動レイアウトのメモを共有
            for (uint64_t fid : selection.ids) {
                GameObject go = ctx.scene->FindByFileId(fid);
                // M75e: RectTransform だけの器 (Layout Group 等) にも枠を出す — 背景を持たないので
                // Game ビューで大きさを確かめる手段が他に無い
                if (!go
                    || (world.GetComponent<UIElementComponent>(go.Id()) == nullptr
                        && world.GetComponent<RectTransformComponent>(go.Id()) == nullptr)) {
                    continue;
                }
                const uilayout::UIRect r =
                    uilayout::ResolveRect(world, go.Id(), canvas.w, canvas.h,
                                          uiWcValid_ ? &uiWc_ : nullptr, &layoutScratch);
                if (r.w <= 0.0f || r.h <= 0.0f) {
                    continue;
                }
                // M75c: r は要素の属するキャンバスの単位。既定キャンバス単位へ直してから表示 px へ
                const float k = uilayout::CanvasOf(world, go.Id(), canvas.w, canvas.h).scale;
                const ImVec2 p0(imgPos.x + r.x * k * sx, imgPos.y + r.y * k * sy);
                const ImVec2 p1(imgPos.x + (r.x + r.w) * k * sx, imgPos.y + (r.y + r.h) * k * sy);
                dl->AddRect(p0, p1, IM_COL32(255, 160, 40, 255), 0.0f,
                            (fid == selection.primary) ? 2.0f : 1.0f);
            }
        }
    }
    ImGui::End();
}

} // namespace mye
