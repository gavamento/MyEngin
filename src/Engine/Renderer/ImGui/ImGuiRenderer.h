#pragma once
#include <string>

struct ImDrawList; // imgui.h (グローバル名前空間)

namespace mye {

class GraphicsDevice;
class Win32Window;

// ImGui 初期化オプション (M26)
struct ImGuiInitOptions {
    std::wstring iniPath;    // 空 = ImGui 既定 (CWD 相対の imgui.ini)。非空 = 絶対パスに固定
    bool disableIni = false; // true = レイアウト永続化なし (プロジェクトマネージャ画面用)
    // モニタ DPI 倍率 (テーマ第 3 世代)。1.0 超でフォントとスタイル寸法を実寸へ拡大する。
    // ★--screenshot 中は呼び出し側が 1.0 に固定すること — 撮影サイズは論理ピクセルで
    //   固定されており、撮った機械の DPI で絵が変わると決定的スクショにならない
    float dpiScale = 1.0f;
};

// Dear ImGui の Win32/DX11 バックエンドをラップする。
// レイヤ規約: imgui_impl_* (生の D3D 型を触るコード) を Renderer 層に閉じ込めるための壁。
// Editor 層は imgui.h (描画 API 非依存) のみを使う。
class ImGuiRenderer {
public:
    bool Init(Win32Window& window, GraphicsDevice& device, const ImGuiInitOptions& opts = {});
    void Shutdown();

    // デバイス消失からの復旧 (M88)。ImGui のコンテキスト (ドッキング配置・スタイル) は残し、
    // バックエンドだけを畳んで繋ぎ直す。DX11 の Shutdown は DestroyPlatformWindows でメイン
    // ビューポートの Win32 側データも破棄するため、Win32 も一緒に Init し直す
    void ReleaseDevice();
    bool RecreateDevice(GraphicsDevice& device);

    void BeginFrame();
    void EndFrame(); // ImGui::Render + RenderDrawData (呼び出し前に RTV をバインドしておくこと)

private:
    bool initialized_ = false;
    void* hwnd_ = nullptr;     // RecreateDevice が Win32 バックエンドを繋ぎ直すのに使う
    bool deviceBound_ = false; // DX11 バックエンドが生きているか (ReleaseDevice 中は false)
    bool win32Bound_ = false;  // Win32 バックエンドが生きているか (Shutdown の二重実行を防ぐ)
    // io.IniFilename は文字列をコピーせずポインタを保持するだけなので、寿命をここで保証する
    std::string iniPathUtf8_;
};

// 描画リストに「以降の AddImage を Point (最近傍) / Linear で描く」命令を積む。ドットの拡大表示用。
// バックエンドのサンプラ切替を imgui.h の API だけで頼むので、呼び手 (Editor 層) は D3D を触らない。
// Point にしたら描き終えたところで Linear に戻すこと (戻さないと同じ ImDrawList の後続の画像が Point のまま)
void ImGuiDrawListSetPointSampling(ImDrawList* drawList, bool point);

// ゲームの InputField が IME を受け持つか (M111m)。true の間、ImGui の Win32 バックエンドは IME に触らない:
// 変換位置の設定 (Platform_SetImeDataFn) とメッセージ (WM_IME_COMPOSITION) を止める。
// ゲームが候補窓の位置と変換中の文字の表示を持つので、ImGui が古い位置で上書きしたり、確定文字を先に
// 横取りしたりしないため。EngineLoop が毎フレーム頭に Input::TextInputActive を渡す。メインスレッド専用
void ImGuiSetGameOwnsIme(bool owns);

} // namespace mye
