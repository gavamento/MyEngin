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
    static const char* kAspects[] = { "Free", "16:9", "4:3", "1:1" };
    ImGui::SetNextItemWidth(90);
    ImGui::Combo("##aspect", &aspectMode_, kAspects, IM_ARRAYSIZE(kAspects));
    ImGui::SameLine();
    ImGui::Checkbox(Tr(StrId::GameView_Stats), &showStats_);
    ImGui::Separator();

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    // 目標アスペクトに合わせてレターボックス (Free は avail 全体)
    float ratio = 0.0f;
    switch (aspectMode_) {
    case 1: ratio = 16.0f / 9.0f; break;
    case 2: ratio = 4.0f / 3.0f; break;
    case 3: ratio = 1.0f; break;
    default: break;
    }
    ImVec2 imgSize = avail;
    if (ratio > 0.0f && avail.x > 1 && avail.y > 1) {
        if (avail.x / avail.y > ratio) {
            imgSize = ImVec2(avail.y * ratio, avail.y); // 横に余白
        } else {
            imgSize = ImVec2(avail.x, avail.x / ratio); // 縦に余白
        }
    }
    desiredW_ = static_cast<int>(std::max(imgSize.x, 16.0f));
    desiredH_ = static_cast<int>(std::max(imgSize.y, 16.0f));

    if (rt_.IsValid()) {
        // レターボックス: 余白分だけカーソルを中央寄せ
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const ImVec2 off((avail.x - imgSize.x) * 0.5f, (avail.y - imgSize.y) * 0.5f);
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
