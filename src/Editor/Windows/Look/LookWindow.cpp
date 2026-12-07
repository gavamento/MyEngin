//====================================================================================
//                          LookWindow.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ルック窓の描画 (操作は LookSession へ渡すだけ。状態は持たない)
//====================================================================================
#include "Editor/Windows/Look/LookWindow.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "Editor/App/EditorSettings.h"
#include "Editor/Asset/AssetPreviewCache.h"
#include "Editor/Widgets/EditorWidgets.h"
#include "Editor/Widgets/PropertiesWidget.h"
#include "Editor/Widgets/ToastCenter.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Engine/Engine/Rendering/RenderSystem.h"
#include "Engine/Engine/Scene/TagNames.h"
#include "Engine/Renderer/ImGui/ImGuiTheme.h"
#include "Engine/Renderer/Shader/ShaderManager.h"
#include "Engine/Renderer/Shader/SurfaceProgram.h"
#include "imgui.h"
#include "fontawesome/IconsFontAwesome6.h"

namespace mye {

namespace {

constexpr float kLeftWidth = 280.0f;
constexpr float kCardSize = 104.0f;
constexpr int kCardDescriptionLines = 2;
constexpr int kGameViewKey = 3; // GameView の viewKey (統計の読み先)

ImU32 Col(const ImVec4& v)
{
    return ImGui::ColorConvertFloat4ToU32(v);
}

// 現在の行の右端 (ウィンドウ座標。SameLine の位置指定に使う)
float RightEdgeX()
{
    return ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
}

// 行の左端に 2px の色の印 (試しで変わった / 追加した)
void MarkRowLeft(const ImVec4& color)
{
    const ImVec2 mn = ImGui::GetItemRectMin();
    const ImVec2 mx = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(mn.x - 3.0f, mn.y), ImVec2(mn.x - 1.0f, mx.y), Col(color));
}

// Tr() を書式にせず出す (TextDisabled 相当)
// 行頭に置いてはいけない文字 (句読点・閉じ括弧・長音など)。行末にぶら下げる
bool IsLineHeadProhibited(const std::string& ch)
{
    static const char* const kProhibited[] = { "、", "。", "，", "．", "」", "』", ")", "）", "】", "！", "？", "ー", "・", ",", ".", "!", "?", ":", ";" };
    for (const char* p : kProhibited) {
        if (ch == p) {
            return true;
        }
    }
    return false;
}

// text を幅 width で折り返して最大 maxLines 行にし、改行で連結して返す。ImGui の折り返しの代わりに自前で行う
// (日本語の行頭禁則: 句読点などは前の行の末尾にぶら下げる)。収まらなければ最後の行を "..." で省略する
std::string WrapDescription(const char* text, float width, int maxLines)
{
    std::vector<std::string> chars; // UTF-8 の 1 文字ずつ
    for (const char* p = text; *p != '\0';) {
        const unsigned char lead = static_cast<unsigned char>(*p);
        const size_t n = (lead < 0x80) ? 1 : (lead >= 0xF0) ? 4 : (lead >= 0xE0) ? 3 : 2;
        chars.emplace_back(p, std::min(n, std::strlen(p)));
        p += chars.back().size();
    }
    auto widthOf = [](const std::string& s) { return ImGui::CalcTextSize(s.c_str()).x; };
    std::vector<std::string> lines(1);
    bool truncated = false;
    for (size_t i = 0; i < chars.size(); ++i) {
        const std::string& ch = chars[i];
        if (lines.back().empty() && ch == " ") {
            continue; // 行頭の空白は捨てる
        }
        if (widthOf(lines.back() + ch) > width && !lines.back().empty() && !IsLineHeadProhibited(ch)) {
            // 英単語の途中なら直前の空白で折る
            std::string carry;
            const size_t space = lines.back().rfind(' ');
            if (ch != " " && space != std::string::npos && static_cast<unsigned char>(ch[0]) < 0x80) {
                carry = lines.back().substr(space + 1);
                lines.back().resize(space);
            }
            if (static_cast<int>(lines.size()) >= maxLines) {
                truncated = true;
                break;
            }
            lines.push_back(carry);
            if (ch == " ") {
                continue;
            }
        }
        lines.back() += ch;
    }
    if (truncated) {
        std::string& last = lines.back();
        while (!last.empty() && widthOf(last + "...") > width) {
            size_t cut = last.size() - 1; // UTF-8 の文字境界まで戻る
            while (cut > 0 && (static_cast<unsigned char>(last[cut]) & 0xC0) == 0x80) {
                --cut;
            }
            last.resize(cut);
        }
        while (!last.empty() && last.back() == ' ') {
            last.pop_back();
        }
        last += "...";
    }
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) {
            out += '\n';
        }
        out += lines[i];
    }
    return out;
}

void DimText(const char* text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, themeColor::TextDim);
    ImGui::PushTextWrapPos(0.0f); // 左の一覧の幅に収まらない説明は折り返す
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

std::string RowLabel(const FxStackEntry& e)
{
    return e.shader.empty() ? std::string(Tr(StrId::Look_NoShader)) : ShortShaderName(e.shader);
}

// シェーダーの読み込みエラーの 1 行目 (無ければ空)
std::string ShaderErrorLine(EngineContext& ctx, const FxStackEntry& e)
{
    if (ctx.shaders == nullptr || e.shader.empty()) {
        return {};
    }
    std::string message;
    if (e.kind == FxStackKind::Surface) {
        const AssetID id = ctx.shaders->LoadSurface(e.shader);
        const SurfaceProgram* prog = ctx.shaders->GetSurface(id);
        if (prog == nullptr) {
            message = std::string(Tr(StrId::Look_ErrNotFound)) + e.shader;
        } else if (!prog->valid) {
            message = prog->errorMessage.empty() ? std::string(Tr(StrId::Look_ErrCompile)) : prog->errorMessage;
        }
    } else if (e.kind == FxStackKind::Post) {
        const AssetID id = ctx.shaders->Load(e.shader);
        const ShaderProgram* prog = ctx.shaders->Get(id);
        if (prog == nullptr || !prog->valid) {
            message = std::string(Tr(StrId::Look_ErrNotFound)) + e.shader;
        }
    }
    const size_t eol = message.find('\n');
    return eol == std::string::npos ? message : message.substr(0, eol);
}

// G1〜G8 (allowZero なら先頭に「全体」) を並べて 1 つ選ぶ。選んだ値を返す (変えなければ -1)
int DrawGroupButtons(int current, bool allowZero)
{
    int picked = -1;
    const int first = allowZero ? 0 : 1;
    for (int g = first; g <= kFxStackMaxGroup; ++g) {
        ImGui::PushID(g);
        if (g > first) {
            ImGui::SameLine();
        }
        const bool on = g == current;
        if (on) {
            ImGui::PushStyleColor(ImGuiCol_Button, themeColor::AccentSoft);
        }
        const std::string label = FormatGroupBadge(g);
        if (ImGui::Button(label.c_str(), ImVec2(g == 0 ? 0.0f : 34.0f, 0.0f)) && !on) {
            picked = g;
        }
        if (on) {
            ImGui::PopStyleColor();
        }
        ImGui::PopID();
    }
    return picked;
}

// 項目名の右に出す説明ツールチップ
void Tip(StrId text)
{
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", Tr(text));
    }
}

} // namespace

bool LookWindow::IsDeferredPath(const LookWindowEnv& env) const
{
    return env.ctx != nullptr && env.ctx->renderPathDeferred != nullptr && env.ctx->renderPath == env.ctx->renderPathDeferred;
}

int LookWindow::FindRowById(const std::string& id) const
{
    const auto& passes = session_.Trial().doc.passes;
    for (size_t i = 0; i < passes.size(); ++i) {
        if (passes[i].id == id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void LookWindow::Update(const LookWindowEnv& env)
{
    if (!libraryInit_) {
        RegisterStandardLookItems(library_);
        libraryInit_ = true;
    }
    LookEnv e;
    e.ctx = env.ctx;
    e.undo = env.undo;
    e.selection = env.selection;
    e.scenePath = env.scenePath;
    e.playing = env.playing;
    if (env.actorEdit) {
        return; // アクタ編集中は ctx.scene が差し替わるので触らない
    }
    session_.Update(e);
}

// ---------------------------------------------------------------------------

void LookWindow::OnImGui(const LookWindowEnv& env)
{
    if (!open) {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
                            ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(920.0f, 700.0f), ImGuiCond_FirstUseEver);
    bool stayOpen = true;
    const bool visible = ImGui::Begin(Tr(StrId::Win_Look), &stayOpen);
    if (!stayOpen) {
        RequestClose(); // 未適用の試しがあれば、閉じる前に確認する
    }
    if (!visible) {
        if (closeConfirmRequested_) {
            ImGui::SetWindowFocus(); // タブの裏で確認が出せないので前面に出す
        }
        ImGui::End();
        return;
    }
    if (env.actorEdit || (!session_.HasCamera() && !session_.Detached())) {
        DimText(Tr(StrId::Look_NoCamera));
        ImGui::End();
        return;
    }
    DrawToolbar(env);
    DrawLeft(env);
    ImGui::SameLine();
    DrawRight(env);
    DrawLibrary(env);
    DrawCloseConfirm(env);
    ImGui::End();
}

void LookWindow::DrawToolbar(const LookWindowEnv& env)
{
    EngineContext& ctx = *env.ctx;
    char buf[192];
    std::snprintf(buf, sizeof(buf), Tr(StrId::Look_Target), session_.CameraName().c_str());
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(buf);
    const int changes = session_.ChangeCount();
    if (changes > 0) {
        ImGui::SameLine();
        std::snprintf(buf, sizeof(buf), Tr(StrId::Look_Changes), changes);
        ImGui::PushStyleColor(ImGuiCol_Text, themeColor::Warning);
        ImGui::TextUnformatted(buf);
        ImGui::PopStyleColor();
    }

    // 右寄せのボタン: 適用 / 戻す / 保存
    const float buttonW = 92.0f;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    ImGui::SameLine(RightEdgeX() - (buttonW * 3.0f + spacing * 2.0f));
    const bool detached = session_.Detached();
    ImGui::BeginDisabled(changes == 0 || env.playing || detached);
    ImGui::PushStyleColor(ImGuiCol_Button, themeColor::AccentSoft);
    if (ImGui::Button((std::string(ICON_FA_CHECK " ") + Tr(StrId::Look_Apply)).c_str(), ImVec2(buttonW, 0))) {
        const LookApplyResult result = session_.Apply();
        if (result != LookApplyResult::Ok && env.toasts != nullptr) {
            env.toasts->Notify(LogLevel::Warn, Tr(StrId::Look_ApplyFailed));
        }
    }
    ImGui::PopStyleColor();
    ImGui::EndDisabled();
    if ((env.playing || detached) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", Tr(env.playing ? StrId::Look_PlayRefuse : StrId::Look_DetachedApplyRefuse));
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(changes == 0);
    if (ImGui::Button((std::string(ICON_FA_ROTATE_LEFT " ") + Tr(StrId::Look_Revert)).c_str(), ImVec2(buttonW, 0))) {
        session_.Revert();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(env.playing || !env.saveScene);
    if (ImGui::Button((std::string(ICON_FA_FLOPPY_DISK " ") + Tr(StrId::Look_Save)).c_str(), ImVec2(buttonW, 0))) {
        env.saveScene();
    }
    ImGui::EndDisabled();

    // 比較 (Game ビューの左右分割。この窓を開いている間・セッション中だけ覚える) と、Scene ビューへの表示
    if (ToolbarToggle((std::string(ICON_FA_TABLE_COLUMNS " ") + Tr(StrId::Look_Compare)).c_str(), compare_,
                      Tr(StrId::Look_CompareTip))) {
        compare_ = !compare_;
    }
    if (env.settings != nullptr) {
        ImGui::SameLine();
        if (ImGui::Checkbox(Tr(StrId::Look_ShowInSceneAlso), &env.settings->lookInSceneView)) {
            env.settings->Save();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", Tr(StrId::Look_ShowInSceneTip));
        }
    }
    // 結果は Game ビューに出る (この窓には絵を持たない)
    DimText(Tr(StrId::Look_ResultInGame));
    if (!env.gameViewOpen && env.openGameView) {
        ImGui::SameLine();
        if (ImGui::SmallButton((std::string(ICON_FA_GAMEPAD " ") + Tr(StrId::Look_OpenGame)).c_str())) {
            env.openGameView();
        }
    }
    const std::wstring fxPath = session_.FxStackPath();
    ImGui::SameLine();
    if (!fxPath.empty()) {
        const std::string utf8 = WideToUtf8(std::filesystem::path(fxPath).filename().wstring());
        std::snprintf(buf, sizeof(buf), Tr(StrId::Look_FxStackFile), utf8.c_str());
        DimText((std::string(buf) + (session_.FxStackIsDirty() ? std::string(" ") + Tr(StrId::Look_Unsaved) : std::string())).c_str());
    } else {
        DimText(Tr(StrId::Look_FxStackNone));
    }

    // 対象カメラが変わった・消えた: 変更のある試しは元のカメラのものとして保持している
    if (detached) {
        std::snprintf(buf, sizeof(buf), Tr(StrId::Look_Detached), session_.CameraName().c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, themeColor::Warning);
        ImGui::TextUnformatted((std::string(ICON_FA_TRIANGLE_EXCLAMATION " ") + buf).c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::SmallButton(Tr(StrId::Look_DetachedRevert))) {
            session_.Revert();
        }
    }
    // 外で適用中が変わった (Inspector / Undo)
    if (session_.BaseChanged()) {
        ImGui::PushStyleColor(ImGuiCol_Text, themeColor::Warning);
        ImGui::TextUnformatted((std::string(ICON_FA_TRIANGLE_EXCLAMATION " ") + Tr(StrId::Look_BaseChanged)).c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::SmallButton(Tr(StrId::Look_Revert))) {
            session_.Revert();
        }
    }
    // シェーダーの読み込み失敗は赤いバナー (その行だけ描かれない。ほかは動く)
    for (const FxStackEntry& e : session_.Trial().doc.passes) {
        if (!e.enabled) {
            continue;
        }
        const std::string error = ShaderErrorLine(ctx, e);
        if (!error.empty()) {
            std::snprintf(buf, sizeof(buf), Tr(StrId::Look_ShaderError), error.c_str());
            ImGui::PushStyleColor(ImGuiCol_Text, themeColor::Error);
            ImGui::TextWrapped("%s %s", ICON_FA_TRIANGLE_EXCLAMATION, buf);
            ImGui::PopStyleColor();
            break;
        }
    }
    ImGui::Separator();
}

void LookWindow::DrawLeft(const LookWindowEnv& env)
{
    const float height = ImGui::GetContentRegionAvail().y;
    ImGui::BeginChild("##lookLeft", ImVec2(kLeftWidth, height), ImGuiChildFlags_Borders);
    const bool deferredPath = IsDeferredPath(env);

    // ---- 組み込みポスト ----
    // 3 区分のうち組み込みは数が多いので折りたためる
    const bool builtinOpen = ImGui::CollapsingHeader(Tr(StrId::Look_SecBuiltin), ImGuiTreeNodeFlags_DefaultOpen);
    const auto& effects = BuiltinEffects();
    for (int i = 0; builtinOpen && i < static_cast<int>(effects.size()); ++i) {
        const BuiltinEffect& fx = effects[static_cast<size_t>(i)];
        ImGui::PushID(i);
        const bool greyed = fx.deferredOnly && !deferredPath;
        ImGui::BeginDisabled(greyed);
        if (fx.toggle != BuiltinToggle::None) {
            bool on = session_.BuiltinOn(i);
            if (ImGui::Checkbox("##on", &on)) {
                session_.SetBuiltinOn(i, on);
            }
        } else {
            ImGui::Dummy(ImVec2(ImGui::GetFrameHeight(), ImGui::GetFrameHeight()));
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        const bool isSelected = selected_ == Selected::Builtin && selectedBuiltin_ == i;
        ImGui::BeginDisabled(greyed);
        if (ImGui::Selectable(Tr(fx.name), isSelected)) {
            selected_ = Selected::Builtin;
            selectedBuiltin_ = i;
        }
        ImGui::EndDisabled();
        if (session_.BuiltinModified(i)) {
            MarkRowLeft(themeColor::Accent);
        }
        if (greyed && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", Tr(StrId::Look_DeferredOnlyTip));
        }
        ImGui::PopID();
    }

    // ---- 表面 / ポスト ----
    DrawRowList(env, FxStackKind::Surface);
    DrawRowList(env, FxStackKind::Post);

    // コンピュート / 不明の行は窓では編集せず保持する (件数だけ出す。編集は Inspector)
    int keptRows = 0;
    for (const FxStackEntry& e : session_.Trial().doc.passes) {
        if (e.kind == FxStackKind::Compute || e.kind == FxStackKind::Unknown) {
            ++keptRows;
        }
    }
    if (keptRows > 0) {
        ImGui::Spacing();
        char keptBuf[160];
        std::snprintf(keptBuf, sizeof(keptBuf), Tr(StrId::Look_ComputeRows), keptRows);
        DimText(keptBuf);
    }
    ImGui::EndChild();
}

void LookWindow::DrawRowList(const LookWindowEnv& env, FxStackKind kind)
{
    const bool isSurface = kind == FxStackKind::Surface;
    ImGui::Spacing();
    ImGui::SeparatorText(Tr(isSurface ? StrId::Look_SecSurface : StrId::Look_SecPost));
    if (ImGui::SmallButton(((std::string(ICON_FA_PLUS " ") + Tr(StrId::Look_Add)) + (isSurface ? "##addSurface" : "##addPost")).c_str())) {
        libraryKind_ = isSurface ? LookItemKind::Surface : LookItemKind::Post;
        openLibrary_ = true;
    }

    // 表示順: 表面 = 並び順 (後勝ち) / ポスト = 優先度 → 配列順
    std::vector<int> order;
    const auto& passes = session_.Trial().doc.passes;
    for (int i = 0; i < static_cast<int>(passes.size()); ++i) {
        if (passes[static_cast<size_t>(i)].kind == kind) {
            order.push_back(i);
        }
    }
    if (!isSurface) {
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            return passes[static_cast<size_t>(a)].priority < passes[static_cast<size_t>(b)].priority;
        });
    }
    if (order.empty()) {
        DimText(Tr(isSurface ? StrId::Look_HintSurface : StrId::Look_HintPost));
        return;
    }
    for (int index : order) {
        const FxStackEntry& e = passes[static_cast<size_t>(index)];
        ImGui::PushID(e.id.c_str());
        bool enabled = e.enabled;
        if (ImGui::Checkbox("##en", &enabled)) {
            session_.SetEnabled(index, enabled);
        }
        ImGui::SameLine();
        // 行の先頭の小さなサムネイル (シェーダーの既定値の絵。行ごとの値は反映しない)。未生成の間はアイコン
        {
            const float side = ImGui::GetFrameHeight();
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(side, side));
            auto* thumb = env.preview == nullptr ? nullptr
                          : isSurface ? env.preview->GetOrRequestSurfaceSphere(*env.ctx, e.shader)
                                      : env.preview->GetOrRequestPostScene(*env.ctx, e.shader, e.insertion);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            if (thumb != nullptr) {
                dl->AddImage(reinterpret_cast<ImTextureID>(thumb), origin, ImVec2(origin.x + side, origin.y + side));
            } else {
                const char* icon = isSurface ? ICON_FA_CUBE : ICON_FA_PALETTE;
                const ImVec2 ts = ImGui::CalcTextSize(icon);
                dl->AddText(ImVec2(origin.x + (side - ts.x) * 0.5f, origin.y + (side - ts.y) * 0.5f), Col(themeColor::TextDim), icon);
            }
            ImGui::SameLine();
        }
        const bool isSelected = selected_ == Selected::Row && selectedRowId_ == e.id;
        const std::string label = RowLabel(e);
        if (ImGui::Selectable(label.c_str(), isSelected)) {
            selected_ = Selected::Row;
            selectedRowId_ = e.id;
        }
        const LookRowDiff diff = session_.RowDiff(index);
        if (diff != LookRowDiff::Same) {
            MarkRowLeft(diff == LookRowDiff::Added ? themeColor::Success : themeColor::Accent);
        }
        // 右端: 範囲 / 挿入点の短い表示
        const std::string right = isSurface ? FormatScopeLabel(e)
                                            : (e.group > 0 ? FormatGroupBadge(e.group) : std::string(Tr(StrId::Look_ScopeAll)));
        const float w = ImGui::CalcTextSize(right.c_str()).x;
        ImGui::SameLine(RightEdgeX() - w - 4.0f);
        DimText(right.c_str());
        ImGui::PopID();
    }
}

void LookWindow::DrawRight(const LookWindowEnv& env)
{
    ImGui::BeginChild("##lookRight", ImVec2(0, ImGui::GetContentRegionAvail().y), ImGuiChildFlags_Borders);
    if (selected_ == Selected::Builtin) {
        DrawBuiltinDetail(env);
    } else if (selected_ == Selected::Row) {
        const int index = FindRowById(selectedRowId_);
        if (index < 0) {
            selected_ = Selected::None; // 削除された
        } else {
            DrawRowDetail(env, index);
        }
    }
    if (selected_ == Selected::None) {
        DimText(Tr(StrId::Look_Pick));
    }
    ImGui::EndChild();
}

void LookWindow::DrawBuiltinDetail(const LookWindowEnv& env)
{
    const auto& effects = BuiltinEffects();
    const int index = selectedBuiltin_;
    const BuiltinEffect& fx = effects[static_cast<size_t>(index)];
    ImGui::PushFont(EditorHeadingFont(), ImGui::GetStyle().FontSizeBase * 1.08f);
    ImGui::TextUnformatted(Tr(fx.name));
    ImGui::PopFont();
    if (session_.BuiltinModified(index)) {
        ImGui::SameLine();
        if (ImGui::SmallButton(Tr(StrId::Look_Revert))) {
            session_.RevertBuiltin(index);
        }
    }
    if (fx.deferredOnly) {
        DimText(IsDeferredPath(env) ? Tr(StrId::Look_DeferredOnly) : Tr(StrId::Look_DeferredOnlyTip));
    }
    if (fx.note != StrId::Win_Look) {
        DimText(Tr(fx.note));
    }
    ImGui::Spacing();
    if (fx.toggle != BuiltinToggle::None) {
        bool on = session_.BuiltinOn(index);
        if (ImGui::Checkbox(Tr(StrId::Look_Enabled), &on)) {
            session_.SetBuiltinOn(index, on);
        }
    }
    // 値は試しの写しを編集し、変わったときだけセッションへ書く (版を毎フレーム進めない)
    CameraPostFxComponent edit = session_.Trial().postFx;
    const CameraPostFxComponent& applied = session_.Applied().postFx;
    bool changed = false;
    for (const BuiltinParam& p : fx.params) {
        ImGui::PushID(Tr(p.label));
        switch (p.type) {
        case BuiltinParamType::Float:
            changed |= ImGui::SliderFloat(Tr(p.label), &(edit.*p.floatField), p.minValue, p.maxValue, "%.3f");
            break;
        case BuiltinParamType::Int:
        {
            const char* names[3] = { Tr(StrId::Look_Tm_Off), Tr(StrId::Look_Tm_Aces), Tr(StrId::Look_Tm_Reinhard) };
            changed |= ImGui::Combo(Tr(p.label), &(edit.*p.intField), names, 3);
        }
            break;
        case BuiltinParamType::Bool:
            changed |= ImGui::Checkbox(Tr(p.label), &(edit.*p.boolField));
            break;
        case BuiltinParamType::Color:
            changed |= ImGui::ColorEdit4(Tr(p.label), &(edit.*p.colorField).x);
            break;
        }
        const bool differs = p.type == BuiltinParamType::Float ? (edit.*p.floatField != applied.*p.floatField)
                           : p.type == BuiltinParamType::Int   ? (edit.*p.intField != applied.*p.intField)
                           : p.type == BuiltinParamType::Bool  ? (edit.*p.boolField != applied.*p.boolField)
                                                               : (std::memcmp(&(edit.*p.colorField), &(applied.*p.colorField), sizeof(DirectX::XMFLOAT4)) != 0);
        if (differs) {
            MarkRowLeft(themeColor::Accent);
        }
        ImGui::PopID();
    }
    if (changed) {
        session_.EditPostFx() = edit;
    }
}

void LookWindow::DrawRowDetail(const LookWindowEnv& env, int index)
{
    EngineContext& ctx = *env.ctx;
    const FxStackEntry entry = session_.Trial().doc.passes[static_cast<size_t>(index)]; // 操作で配列が動くので写しで読む
    const bool isSurface = entry.kind == FxStackKind::Surface;
    ImGui::PushID(entry.id.c_str());

    ImGui::PushFont(EditorHeadingFont(), ImGui::GetStyle().FontSizeBase * 1.08f);
    ImGui::TextUnformatted(RowLabel(entry).c_str());
    ImGui::PopFont();

    // 行の操作 (上へ / 下へ / 複製 / 削除 / この行を戻す / 既定へ)
    struct RowAction { const char* icon; StrId tip; };
    auto Action = [&](const char* icon, StrId tip) {
        ImGui::SameLine();
        const bool pressed = ImGui::SmallButton(icon);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", Tr(tip));
        }
        return pressed;
    };
    int moved = index;
    bool structural = false;
    if (Action(ICON_FA_ARROW_UP "##up", StrId::Look_MoveUp)) {
        moved = session_.MoveEntry(index, -1);
        structural = true;
    }
    if (!structural && Action(ICON_FA_ARROW_DOWN "##down", StrId::Look_MoveDown)) {
        moved = session_.MoveEntry(index, +1);
        structural = true;
    }
    if (!structural && Action(ICON_FA_COPY "##dup", StrId::Look_Duplicate)) {
        const int copy = session_.DuplicateEntry(index);
        if (copy >= 0) {
            selectedRowId_ = session_.Trial().doc.passes[static_cast<size_t>(copy)].id;
        }
        structural = true;
    }
    if (!structural && Action(ICON_FA_ROTATE_LEFT "##revertRow", StrId::Look_RevertRow)) {
        session_.RevertEntry(index);
        structural = true;
    }
    if (!structural && Action(ICON_FA_SLIDERS "##defaults", StrId::Look_ResetDefaults)) {
        const LookLibraryItem* item = library_.FindStandard(entry.shader);
        session_.ResetEntryToDefaults(index, item != nullptr && item->defaultForceTransparent,
                                      item != nullptr ? item->defaultBoundsPadding : 0.0f);
        structural = true;
    }
    if (!structural && Action(ICON_FA_TRASH "##del", StrId::Look_Delete)) {
        session_.RemoveEntry(index);
        selected_ = Selected::None;
        structural = true;
    }
    (void)moved;
    if (structural) {
        ImGui::PopID();
        return; // 次のフレームで添字を引き直して描く
    }

    bool enabled = entry.enabled;
    if (ImGui::Checkbox(Tr(StrId::Look_Enabled), &enabled)) {
        session_.SetEnabled(index, enabled);
    }

    // シェーダー: 標準は「複製して自作にする」、自作は「エディタで開く」
    DimText((std::string(Tr(StrId::Look_Shader)) + ": " + entry.shader).c_str());
    const bool standard = library_.IsStandard(entry.shader);
    if (standard) {
        if (ImGui::SmallButton(Tr(StrId::Look_DupCustom)) && ctx.shaders != nullptr) {
            const LookDuplicateResult r = DuplicateShaderToProject(*ctx.shaders, ctx.assetsRoot, entry.shader);
            if (r.ok) {
                session_.ReplaceShader(index, r.newShaderName); // 値・範囲は保つ
            } else if (env.toasts != nullptr) {
                env.toasts->Notify(LogLevel::Error, std::string(Tr(StrId::Look_DupFailed)) + " " + r.error);
            }
        }
    } else if (ctx.shaders != nullptr && env.openInEditor) {
        const std::wstring path = ctx.shaders->ResolveShaderPath(entry.shader);
        if (!path.empty()) {
            if (ImGui::SmallButton(Tr(StrId::Look_OpenEditor))) {
                env.openInEditor(path);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton((std::string(Tr(StrId::Look_DupCustom)) + "##dupCustom").c_str())) {
                const LookDuplicateResult r = DuplicateShaderToProject(*ctx.shaders, ctx.assetsRoot, entry.shader);
                if (r.ok) {
                    session_.ReplaceShader(index, r.newShaderName);
                }
            }
        }
    }
    ImGui::Spacing();

    char buf[128];
    if (isSurface) {
        // 範囲: 全体 / タグ / グループ
        int scopeIndex = entry.scope == SurfaceScope::Tag ? 1 : entry.scope == SurfaceScope::Group ? 2 : 0;
        const char* scopeNames[3] = { Tr(StrId::Look_ScopeAll), Tr(StrId::Look_ScopeTag), Tr(StrId::Look_Group) };
        if (ImGui::Combo(Tr(StrId::Look_Scope), &scopeIndex, scopeNames, 3)) {
            const SurfaceScope scope = scopeIndex == 1 ? SurfaceScope::Tag : scopeIndex == 2 ? SurfaceScope::Group : SurfaceScope::All;
            session_.SetScope(index, scope, scope == SurfaceScope::Tag ? std::max(entry.tag, 0) : entry.tag,
                              scope == SurfaceScope::Group ? std::max(entry.group, 1) : entry.group);
        }
        if (entry.scope == SurfaceScope::Tag) {
            int tag = std::clamp(entry.tag, 0, kFxStackMaxTag);
            if (ImGui::BeginCombo(Tr(StrId::Look_ScopeTagPick), TagNames::Get().Display(tag))) {
                for (int t = 0; t <= kFxStackMaxTag; ++t) {
                    if (TagNames::Get().Name(t)[0] == '\0' && t != tag) {
                        continue; // 名前の無い番号は出さない
                    }
                    if (ImGui::Selectable(TagNames::Get().Display(t), t == tag)) {
                        session_.SetScope(index, SurfaceScope::Tag, t, entry.group);
                    }
                }
                ImGui::EndCombo();
            }
        } else if (entry.scope == SurfaceScope::Group) {
            const int group = std::clamp(entry.group, 1, kFxStackMaxGroup);
            ImGui::TextUnformatted(Tr(StrId::Look_Group));
            const int picked = DrawGroupButtons(group, /*allowZero=*/false);
            if (picked > 0) {
                session_.SetScope(index, SurfaceScope::Group, entry.tag, picked);
            }
            DrawGroupAssign(env, group);
        }
        // この行が実際に当たっている数 (Game ビューの直近の描画。試し中も同じ添字)
        if (ctx.renderSystem != nullptr) {
            const SurfaceOverrideStats& st = ctx.renderSystem->SurfaceOverrideStatsOf(kGameViewKey);
            // Game ビューが描かれていない (タブが背面など) ときは 0 と断定せず不明と出す
            const bool statsFresh = statsFreshness_.Observe(st.renderSerial, ImGui::GetFrameCount());
            const size_t k = static_cast<size_t>(index);
            const int hit = k < st.entryOverridden.size() ? st.entryOverridden[k] : 0;
            const int skinned = statsFresh && k < st.entrySkinned.size() ? st.entrySkinned[k] : 0;
            if (statsFresh) {
                std::snprintf(buf, sizeof(buf), Tr(StrId::Look_Targets), hit, st.customExcluded + st.skinExcluded);
            } else {
                std::snprintf(buf, sizeof(buf), "%s", Tr(StrId::Look_TargetsUnknown));
            }
            DimText(buf);
            if (skinned > 0) {
                ImGui::SameLine();
                std::snprintf(buf, sizeof(buf), Tr(StrId::Look_Skinned), skinned);
                DimText(buf);
            }
            if (statsFresh && st.customExcluded > 0 && !entry.includeCustomSurface) {
                DimText(Tr(StrId::Look_ExcludedNote));
            }
        }
        bool forceTransparent = entry.forceTransparent;
        bool includeCustom = entry.includeCustomSurface;
        bool doubleSided = entry.doubleSided;
        bool inheritBase = entry.inheritBase;
        float padding = entry.boundsPadding;
        bool flagsChanged = false;
        flagsChanged |= ImGui::Checkbox(Tr(StrId::Look_Transparent), &forceTransparent);
        Tip(StrId::Look_TransparentTip);
        flagsChanged |= ImGui::Checkbox(Tr(StrId::Look_InheritBase), &inheritBase);
        Tip(StrId::Look_InheritBaseTip);
        flagsChanged |= ImGui::Checkbox(Tr(StrId::Look_IncludeCustom), &includeCustom);
        Tip(StrId::Look_IncludeCustomTip);
        flagsChanged |= ImGui::Checkbox(Tr(StrId::Look_DoubleSided), &doubleSided);
        Tip(StrId::Look_DoubleSidedTip);
        flagsChanged |= ImGui::DragFloat(Tr(StrId::Look_BoundsPadding), &padding, 0.05f, 0.0f, 100.0f, "%.2f m");
        Tip(StrId::Look_BoundsPaddingTip);
        // 頂点を動かす標準シェーダーは、振幅に対して余白が足りないとき提案を出す
        if (const LookLibraryItem* item = library_.FindStandard(entry.shader)) {
            const float suggested = SuggestedBoundsPadding(*item, entry, GetOrFetchPropertySchema(ctx, entry.shader, schemaCache_));
            if (suggested > 0.0f && padding + 1e-3f < suggested) {
                char note[384];
                std::snprintf(note, sizeof(note), "%s %.2f m", Tr(StrId::Look_PaddingSuggest), suggested);
                DimText(note);
                if (ImGui::SmallButton(Tr(StrId::Look_PaddingApply))) {
                    padding = suggested;
                    flagsChanged = true;
                }
            }
        }
        if (flagsChanged) {
            if (FxStackEntry* e = session_.EditEntry(index)) {
                e->forceTransparent = forceTransparent;
                e->inheritBase = inheritBase;
                e->includeCustomSurface = includeCustom;
                e->doubleSided = doubleSided;
                e->boundsPadding = std::max(padding, 0.0f);
            }
        }
    } else {
        int insertion = entry.insertion == PostInsertionPoint::AfterTonemap ? 1 : 0;
        const char* insertionNames[2] = { Tr(StrId::Look_InsBeforeTonemap), Tr(StrId::Look_InsAfterTonemap) };
        if (ImGui::Combo(Tr(StrId::Look_Insertion), &insertion, insertionNames, 2)) {
            session_.SetInsertion(index, insertion == 1 ? PostInsertionPoint::AfterTonemap : PostInsertionPoint::BeforeTonemap);
        }
        Tip(StrId::Look_InsertionTip);
        const int group = std::clamp(entry.group, 0, kFxStackMaxGroup);
        ImGui::TextUnformatted(Tr(StrId::Look_Group));
        const int picked = DrawGroupButtons(group, /*allowZero=*/true);
        if (picked >= 0) {
            session_.SetPostGroup(index, picked, entry.maskDilatePx);
        }
        if (group > 0) {
            int dilate = entry.maskDilatePx;
            if (ImGui::SliderInt(Tr(StrId::Look_Dilate), &dilate, 0, kFxStackMaxMaskDilate)) {
                session_.SetPostGroup(index, group, dilate);
            }
            Tip(StrId::Look_DilateTip);
            DrawGroupAssign(env, group);
        }
    }

    // Properties (シェーダーの Properties ブロック)
    ImGui::Spacing();
    ImGui::SeparatorText(Tr(StrId::Look_Properties));
    const PropertyParseResult& schema = GetOrFetchPropertySchema(ctx, entry.shader, schemaCache_);
    std::unordered_map<std::string, PropValue> values = entry.properties;
    const FxStackEntry* appliedRow = session_.AppliedEntryById(entry.id);
    if (DrawPropertiesEditor(ctx, schema, values, "look", [](uint64_t guid) {
            char hex[20];
            std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(guid));
            return std::string(hex);
        }, appliedRow != nullptr ? &appliedRow->properties : nullptr)) {
        if (FxStackEntry* e = session_.EditEntry(index)) {
            e->properties = std::move(values);
        }
    }
    ImGui::PopID();
}

void LookWindow::DrawGroupAssign(const LookWindowEnv& env, int group)
{
    char buf[160];
    const int selected = session_.SelectedCount();
    std::snprintf(buf, sizeof(buf), Tr(StrId::Look_Selected), selected, LookSession::CountInGroup(*env.ctx, group));
    DimText(buf);
    ImGui::BeginDisabled(selected == 0);
    if (ImGui::SmallButton((std::string(Tr(StrId::Look_Assign)) + "##assign").c_str())) {
        session_.AssignGroup(group, true);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton((std::string(Tr(StrId::Look_Unassign)) + "##unassign").c_str())) {
        session_.AssignGroup(group, false);
    }
    ImGui::EndDisabled();
}

// ---------------------------------------------------------------------------
// ライブラリ (追加のポップアップ)
// ---------------------------------------------------------------------------

void LookWindow::DrawLibrary(const LookWindowEnv& env)
{
    const std::string popupName = std::string(Tr(StrId::Look_LibTitle)) + "###LookLibrary";
    if (openLibrary_) {
        ImGui::OpenPopup(popupName.c_str());
        openLibrary_ = false;
    }
    ImGui::SetNextWindowSize(ImVec2(640.0f, 520.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(popupName.c_str(), nullptr, ImGuiWindowFlags_None)) {
        return;
    }
    EngineContext& ctx = *env.ctx;
    const bool surface = libraryKind_ == LookItemKind::Surface;
    bool close = false;

    struct Card {
        std::string shaderName;
        std::string title;
        const char* description = nullptr;
        bool standard = false;
        PostInsertionPoint insertion = PostInsertionPoint::BeforeTonemap;
        bool forceTransparent = false;
        float boundsPadding = 0.0f;
    };
    auto DrawCards = [&](const std::vector<Card>& cards, StrId emptyText) {
        // カードの列は子ウィンドウに入れ、下に閉じるボタンの 1 行を空ける。
        // (列の最後の SameLine が閉じるボタンへ効いて、最後のカードに重なるのを防ぐ)
        const float footerHeight = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 2.0f;
        ImGui::BeginChild("##libCards", ImVec2(0.0f, -footerHeight));
        if (cards.empty()) {
            DimText(Tr(emptyText));
            ImGui::EndChild();
            return;
        }
        // 1 枚の幅 = サムネイルと「複製して自作にする」ボタンの広い方 (ボタンが広いと次のカードに重なる)
        const float cardWidth = std::max(kCardSize, ImGui::CalcTextSize(Tr(StrId::Look_DupCustom)).x + ImGui::GetStyle().FramePadding.x * 2.0f);
        const float cell = cardWidth + ImGui::GetStyle().ItemSpacing.x;
        const int columns = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / cell));
        int column = 0;
        for (const Card& card : cards) {
            ImGui::PushID(card.shaderName.c_str());
            ImGui::BeginGroup();
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            const ImVec2 size(kCardSize, kCardSize);
            if (ImGui::InvisibleButton("##card", size)) {
                const int added = session_.AddEntry(surface ? FxStackKind::Surface : FxStackKind::Post, card.shaderName,
                                                    card.insertion, card.forceTransparent, card.boundsPadding);
                selected_ = Selected::Row;
                selectedRowId_ = session_.Trial().doc.passes[static_cast<size_t>(added)].id;
                close = true;
            }
            const bool hovered = ImGui::IsItemHovered();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), Col(themeColor::BgApp), 6.0f);
            auto* thumb = env.preview == nullptr ? nullptr
                          : surface ? env.preview->GetOrRequestSurfaceSphere(ctx, card.shaderName)
                                    : env.preview->GetOrRequestPostScene(ctx, card.shaderName, card.insertion);
            if (thumb != nullptr) {
                dl->AddImage(reinterpret_cast<ImTextureID>(thumb), origin, ImVec2(origin.x + size.x, origin.y + size.y));
            } else {
                const char* icon = surface ? ICON_FA_CUBE : ICON_FA_PALETTE;
                const ImVec2 ts = ImGui::CalcTextSize(icon);
                dl->AddText(ImVec2(origin.x + (size.x - ts.x) * 0.5f, origin.y + (size.y - ts.y) * 0.5f),
                            Col(themeColor::TextDim), icon);
            }
            dl->AddRect(origin, ImVec2(origin.x + size.x, origin.y + size.y),
                        Col(hovered ? themeColor::Accent : themeColor::Border), 6.0f, hovered ? 2.0f : 1.0f);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + kCardSize);
            ImGui::TextUnformatted(card.title.c_str());
            ImGui::PopTextWrapPos();
            if (card.description != nullptr && card.description[0] != '\0') {
                // 説明は名前の下に 2 行まで (長ければ省略記号。全文はツールチップ)
                const std::string brief = WrapDescription(card.description, kCardSize, kCardDescriptionLines);
                ImGui::PushStyleColor(ImGuiCol_Text, themeColor::TextDim);
                ImGui::TextUnformatted(brief.c_str());
                ImGui::PopStyleColor();
            }
            if (card.standard && ctx.shaders != nullptr) {
                if (ImGui::SmallButton(Tr(StrId::Look_DupCustom))) {
                    const LookDuplicateResult r = DuplicateShaderToProject(*ctx.shaders, ctx.assetsRoot, card.shaderName);
                    if (r.ok) {
                        const int added = session_.AddEntry(surface ? FxStackKind::Surface : FxStackKind::Post, r.newShaderName,
                                                            card.insertion, card.forceTransparent, card.boundsPadding);
                        selected_ = Selected::Row;
                        selectedRowId_ = session_.Trial().doc.passes[static_cast<size_t>(added)].id;
                        close = true;
                    } else if (env.toasts != nullptr) {
                        env.toasts->Notify(LogLevel::Error, std::string(Tr(StrId::Look_DupFailed)) + " " + r.error);
                    }
                }
            }
            if (hovered && card.description != nullptr) {
                ImGui::SetTooltip("%s", card.description);
            }
            ImGui::EndGroup();
            if (++column < columns) {
                ImGui::SameLine();
            } else {
                column = 0;
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
    };

    if (ImGui::BeginTabBar("##libTabs")) {
        if (ImGui::BeginTabItem(Tr(StrId::Look_LibStandard))) {
            std::vector<Card> cards;
            for (const LookLibraryItem* item : library_.StandardOf(libraryKind_)) {
                Card c;
                c.shaderName = ShaderNameOf(*item);
                c.title = Tr(item->displayName);
                c.description = Tr(item->description);
                c.standard = true;
                c.insertion = item->defaultInsertion;
                c.forceTransparent = item->defaultForceTransparent;
                c.boundsPadding = item->defaultBoundsPadding;
                cards.push_back(std::move(c));
            }
            DrawCards(cards, StrId::Look_LibEmptyStandard);
            ImGui::EndTabItem();
        }
        ImGuiTabItemFlags customFlags = ImGuiTabItemFlags_None;
        if (ImGui::BeginTabItem(Tr(StrId::Look_LibCustom), nullptr, customFlags)) {
            std::vector<Card> cards;
            if (ctx.shaders != nullptr) {
                for (const std::string& name : library_.Custom(*ctx.shaders, libraryKind_)) {
                    Card c;
                    c.shaderName = name;
                    c.title = ShortShaderName(name);
                    cards.push_back(std::move(c));
                }
            }
            DrawCards(cards, StrId::Look_LibEmptyCustom);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::Separator();
    if (ImGui::Button(Tr(StrId::Common_Close)) || close) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// ---------------------------------------------------------------------------
// 閉じるときの確認 (未適用の試しがあるとき)
// ---------------------------------------------------------------------------

void LookWindow::DrawCloseConfirm(const LookWindowEnv& env)
{
    const std::string popupName = std::string(Tr(StrId::Look_ConfirmTitle));
    if (closeConfirmRequested_) {
        ImGui::OpenPopup(popupName.c_str());
        closeConfirmRequested_ = false;
    }
    if (!ImGui::BeginPopupModal(popupName.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::TextUnformatted(Tr(StrId::Look_ConfirmBody));
    ImGui::Spacing();
    // 切り離し中は適用できない (黙って適用しない・捨てない)。破棄かキャンセルを選ぶ
    ImGui::BeginDisabled(env.playing || session_.Detached());
    if (ImGui::Button(Tr(StrId::Look_Apply))) {
        if (session_.Apply() == LookApplyResult::Ok || !session_.HasChanges()) {
            open = false;
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    if (session_.Detached() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", Tr(StrId::Look_DetachedApplyRefuse));
    }
    ImGui::SameLine();
    if (ImGui::Button(Tr(StrId::Look_Discard))) {
        session_.Revert();
        open = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(Tr(StrId::Common_Cancel))) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

} // namespace mye
