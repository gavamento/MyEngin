//====================================================================================
//                          LookWindow.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ルック窓 (一覧・試し・適用・戻す。状態は LookSession が持つ)
//====================================================================================
#pragma once
#include <functional>
#include <string>

#include "Editor/Windows/Look/LookLibrary.h"
#include "Editor/Windows/Look/LookSession.h"
#include "Engine/Renderer/Shader/ProjectShaderProperties.h"

namespace mye {

class AssetPreviewCache;
class ToastCenter;
struct EditorSettings;

// 窓が EditorApp から受け取る物 (毎フレーム)
struct LookWindowEnv {
    EngineContext* ctx = nullptr;
    UndoStack* undo = nullptr;
    Selection* selection = nullptr;
    AssetPreviewCache* preview = nullptr; // 表面のサムネイル (球)
    ToastCenter* toasts = nullptr;
    EditorSettings* settings = nullptr; // Scene ビューの「ルックを表示」(lookInSceneView) の切替に使う
    std::wstring scenePath;
    bool playing = false;
    bool actorEdit = false;       // アクタ編集中は本シーンのカメラを触らせない
    bool gameViewOpen = false;
    std::function<void()> openGameView;
    std::function<void()> saveScene;   // シーンと未保存の fxstack を保存する (EditorApp::SaveCurrentScene)
    std::function<void(const std::wstring&)> openInEditor; // 自作シェーダーを外部エディタで開く
};

// 表面の行の対象数が新しいかを、描画通番 (SurfaceOverrideStats::renderSerial) の進みで見る。
// 通番が kStaleFrames フレーム以上進まなければ、そのビューは描かれていない (数は不明)
struct StatsFreshness {
    static constexpr int kStaleFrames = 2;
    // 毎フレーム 1 回 (frame は ImGui のフレーム数)。戻り値 = 数を信じてよいか
    bool Observe(uint64_t serial, int frame)
    {
        if (serial != lastSerial_) {
            lastSerial_ = serial;
            lastChangeFrame_ = frame;
        }
        return serial != 0 && frame - lastChangeFrame_ < kStaleFrames;
    }

private:
    uint64_t lastSerial_ = 0;
    int lastChangeFrame_ = 0;
};

// 窓の操作は LookSession (試し) だけを変える。描画は EditorApp が RenderOverride を Game ビューへ渡す
class LookWindow {
public:
    bool open = false; // 閉じている間は試しを描かない (RenderOverride を渡さない)

    LookSession& Session() { return session_; }
    const LookSession& Session() const { return session_; }
    // 閉じている間は呼ばなくてよい。毎フレーム 1 回 (OnImGui の前)
    void Update(const LookWindowEnv& env);
    void OnImGui(const LookWindowEnv& env);

    // 窓を閉じようとして未適用の試しがある (確認ダイアログを窓の中で出す)
    void RequestCloseConfirm() { closeConfirmRequested_ = true; }
    // 閉じる要求 (× ボタン・メニュー共通)。未適用の変更があれば確認を出して窓は開いたまま、無ければ閉じる
    void RequestClose()
    {
        if (session_.HasChanges()) {
            RequestCloseConfirm();
        } else {
            open = false;
        }
    }

    // Game ビューの左右比較 (左 = 適用中、右 = 試し) を要求しているか。窓を開いている間だけ意味を持つ。保存しない
    bool CompareOn() const { return compare_; }
    void SetCompare(bool on) { compare_ = on; }

private:
    enum class Selected : int { None, Builtin, Row };

    void DrawToolbar(const LookWindowEnv& env);
    void DrawLeft(const LookWindowEnv& env);
    void DrawRight(const LookWindowEnv& env);
    void DrawBuiltinDetail(const LookWindowEnv& env);
    void DrawRowDetail(const LookWindowEnv& env, int index);
    void DrawGroupAssign(const LookWindowEnv& env, int group);
    void DrawLibrary(const LookWindowEnv& env);
    void DrawCloseConfirm(const LookWindowEnv& env);
    void DrawRowList(const LookWindowEnv& env, FxStackKind kind);
    int FindRowById(const std::string& id) const;
    bool IsDeferredPath(const LookWindowEnv& env) const;

    LookSession session_;
    Selected selected_ = Selected::None;
    int selectedBuiltin_ = 0;
    std::string selectedRowId_;
    LookItemKind libraryKind_ = LookItemKind::Surface;
    bool openLibrary_ = false;
    bool closeConfirmRequested_ = false;
    bool compare_ = false;
    LookLibrary library_;
    bool libraryInit_ = false;
    PropertySchemaCache schemaCache_;
    std::string statusText_;
    StatsFreshness statsFreshness_;
};

} // namespace mye
