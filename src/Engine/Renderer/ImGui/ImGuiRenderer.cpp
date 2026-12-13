#include "Engine/Renderer/ImGui/ImGuiRenderer.h"

#include "Engine/Core/Localization/Localization.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Platform/Win32Window.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/ImGui/ImGuiTheme.h"

#include <Windows.h>

#include "imgui.h"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"

// imgui_impl_win32.h のコメントで指示されている前方宣言
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace mye {

namespace {

bool gGameOwnsIme = false;
// ImGui 既定の Platform_SetImeDataFn (ImmSetCompositionWindow / ImmSetCandidateWindow)。Init で控える
void (*gDefaultSetImeData)(ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData*) = nullptr;

void SetImeDataUnlessGameOwns(ImGuiContext* ctx, ImGuiViewport* viewport, ImGuiPlatformImeData* data)
{
    if (!gGameOwnsIme && gDefaultSetImeData != nullptr) {
        gDefaultSetImeData(ctx, viewport, data);
    }
}

} // namespace

void ImGuiSetGameOwnsIme(bool owns)
{
    gGameOwnsIme = owns;
}

bool ImGuiRenderer::Init(Win32Window& window, GraphicsDevice& device, const ImGuiInitOptions& opts)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    // multi-viewport は初期スコープ外 (DX11 との組み合わせで工数が膨らむため封印)

    // ini の置き場 (M26): プロジェクト起動時は <project>\.mye\imgui.ini に固定して CWD 揺れを防ぐ
    if (opts.disableIni) {
        io.IniFilename = nullptr;
    } else if (!opts.iniPath.empty()) {
        iniPathUtf8_ = WideToUtf8(opts.iniPath);
        io.IniFilename = iniPathUtf8_.c_str();
    }

    ImGui::StyleColorsDark();
    ApplyEditorTheme(ImGui::GetStyle()); // テーマ第 3 世代
    // M47a: 日本語グリフが無い環境 (英語版 Windows の最小構成など) で日本語 UI にすると
    // 画面全体が豆腐になるので、フォント側の実情に合わせて英語へ落とす
    if (!SetupEditorFonts() && CurrentLanguage() == Lang::Ja) {
        MYE_LOG_WARN("no Japanese font available - falling back to English UI");
        SetLanguage(Lang::En);
    }
    // 高 DPI (テーマ第 3 世代): PerMonitorV2 なので OS は拡大してくれない。スタイル寸法は
    // ここで実寸へ、フォントは FontScaleDpi (1.92 の動的アトラスが実寸で再ラスタライズする
    // = ビットマップ拡大のにじみは出ない)。★ScaleAllSizes はテーマ適用より後に呼ぶこと
    if (opts.dpiScale > 1.0f) {
        ImGui::GetStyle().ScaleAllSizes(opts.dpiScale);
        ImGui::GetStyle().FontScaleDpi = opts.dpiScale;
    }

    if (!ImGui_ImplWin32_Init(window.Hwnd())) {
        MYE_LOG_ERROR("ImGui_ImplWin32_Init failed");
        return false;
    }
    if (!ImGui_ImplDX11_Init(device.Device(), device.Context())) {
        MYE_LOG_ERROR("ImGui_ImplDX11_Init failed");
        ImGui_ImplWin32_Shutdown();
        return false;
    }

    // IME の位置の通知は、ゲームの InputField が受け持つ間は止める (ImGui の Context ごとに 1 回だけ差し替える)
    {
        ImGuiPlatformIO& platformIo = ImGui::GetPlatformIO();
        if (platformIo.Platform_SetImeDataFn != &SetImeDataUnlessGameOwns) {
            gDefaultSetImeData = platformIo.Platform_SetImeDataFn;
            platformIo.Platform_SetImeDataFn = &SetImeDataUnlessGameOwns;
        }
    }

    window.AddMsgHandler([](void* hwnd, uint32_t msg, uint64_t wparam, int64_t lparam, int64_t& result) {
        // ゲームが IME を受け持つ間の WM_IME_COMPOSITION は Input が読む。ImGui へ渡すと確定文字の WM_CHAR を
        // 先に作って「消費済み」にしてしまい、Input が未確定の更新を受けられない
        if (gGameOwnsIme && msg == WM_IME_COMPOSITION) {
            return false;
        }
        const LRESULT r = ImGui_ImplWin32_WndProcHandler(
            static_cast<HWND>(hwnd), msg, static_cast<WPARAM>(wparam), static_cast<LPARAM>(lparam));
        if (r != 0) {
            result = r;
            return true;
        }
        return false;
    });

    initialized_ = true;
    deviceBound_ = true;
    win32Bound_ = true;
    hwnd_ = window.Hwnd();
    MYE_LOG_INFO("ImGui initialized (%s, docking)", IMGUI_VERSION);
    return true;
}

void ImGuiRenderer::Shutdown()
{
    if (!initialized_) {
        return;
    }
    // 復旧の途中で止まると Win32 側だけ先に畳まれていることがある。生きている方だけを畳む
    if (deviceBound_) {
        ImGui_ImplDX11_Shutdown();
    }
    if (win32Bound_) {
        ImGui_ImplWin32_Shutdown();
    }
    ImGui::DestroyContext();
    initialized_ = false;
    deviceBound_ = false;
    win32Bound_ = false;
}

void ImGuiRenderer::ReleaseDevice()
{
    if (!initialized_ || !deviceBound_) {
        return;
    }
    // コンテキスト (ウィンドウ配置・スタイル・ini) は残し、D3D 側のバックエンドだけを畳む。
    // フォントアトラスは次の NewFrame で新デバイスへ作り直される (1.92 の動的テクスチャ)
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    deviceBound_ = false;
    win32Bound_ = false;
}

bool ImGuiRenderer::RecreateDevice(GraphicsDevice& device)
{
    if (!initialized_ || deviceBound_) {
        return initialized_;
    }
    if (!ImGui_ImplWin32_Init(hwnd_)) {
        MYE_LOG_ERROR("ImGui_ImplWin32_Init failed (device recovery)");
        return false;
    }
    win32Bound_ = true;
    if (!ImGui_ImplDX11_Init(device.Device(), device.Context())) {
        MYE_LOG_ERROR("ImGui_ImplDX11_Init failed (device recovery)");
        ImGui_ImplWin32_Shutdown();
        win32Bound_ = false;
        return false;
    }
    deviceBound_ = true;
    return true;
}

void ImGuiRenderer::BeginFrame()
{
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
}

void ImGuiRenderer::EndFrame()
{
    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

void ImGuiDrawListSetPointSampling(ImDrawList* drawList, bool point)
{
    const ImGuiPlatformIO& io = ImGui::GetPlatformIO();
    drawList->AddCallback(point ? io.DrawCallback_SetSamplerNearest : io.DrawCallback_SetSamplerLinear, nullptr);
}

} // namespace mye
