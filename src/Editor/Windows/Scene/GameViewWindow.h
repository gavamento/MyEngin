#pragma once
#include <string>
#include <vector>

#include "Editor/App/EditorSettings.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Engine/Engine/UI/UILayout.h" // ワールド追従 UI の射影コンテキスト
#include "Engine/Renderer/Device/RenderTexture.h"

namespace mye {

struct Selection;
struct LookOverride;

// 左右比較の分割線の位置 (画像の幅に対する割合) の範囲
inline constexpr float kCompareSplitMin = 0.05f;
inline constexpr float kCompareSplitMax = 0.95f;

// 左右比較の切り貼りの計算 (ImGui に依存しない)。画像を分割線で左 (適用中) と右 (試し) に割る
struct CompareLayout {
    float splitPx = 0.0f;  // 画像の左端から分割線まで (表示 px。整数の画素境界に丸める)
    float uvSplit = 0.0f;  // 分割線の UV の x。左の画像は [0, uvSplit]、右の画像は [uvSplit, 1] を貼る
};
// split は kCompareSplitMin..kCompareSplitMax へ丸める。imageWidth <= 0 は {0, 0}
CompareLayout ComputeCompareLayout(float imageWidth, float split);
// つまみのドラッグ: マウスの x から分割線の割合を求める (範囲へ丸める)
float CompareSplitFromMouse(float mouseX, float imageLeft, float imageWidth);

// ゲームがマウスを受け取る範囲を決める (ImGui に依存しない)。
// 0 の範囲 (w = h = 0) は EngineLoop でロック保留 + クリック全捨てになる。
//   pressedOutsideImage: 画像の外で押したボタンを押し続けている
//   dividerHoveredLastFrame / dividerPressed: 比較の分割線の帯へのホバー (前フレーム) / 押している間。
//   EngineLoop は OnImGui より前に前フレームの範囲でマスクするので、押す前のホバーで閉じておく必要がある
InputRect GameMouseAreaFor(const InputRect& imageRect, bool compare, bool dividerHoveredLastFrame, bool dividerPressed,
                           bool pressedOutsideImage);

// ---- 解像度プリセット (M111) ----
enum class GameViewPresetKind {
    Free,  // 表示領域いっぱい
    Ratio, // 縦横比 w:h に黒帯で合わせる (RT = 表示寸法)
    Fixed, // RT = w x h。表示は縦横比を保ってパネルに収める (縮小のみ)
};
struct GameViewPreset {
    std::string id; // EditorSettings::gameViewPreset に保存する値
    GameViewPresetKind kind = GameViewPresetKind::Free;
    int w = 0;
    int h = 0;
    bool user = false;
};
inline constexpr int kGameViewMaxDimension = 8192; // ユーザー定義の幅・高さの上限
// 組み込みの並び (Free を除く)。Ratio と Fixed が連続し、Ratio が先
const std::vector<GameViewPreset>& GameViewBuiltinPresets();
GameViewPreset GameViewFreePreset();
GameViewPreset GameViewUserPresetToPreset(const EditorSettings::GameViewUserPreset& user);
// id から解く。組み込み・ユーザー定義のどれでもなければ Free
GameViewPreset ResolveGameViewPreset(const EditorSettings& settings, const std::string& id);
// 追加できるか (名前が空・既存のユーザー定義と重複・寸法が 1..8192 の外なら false)
bool CanAddGameViewUserPreset(const EditorSettings& settings, const std::string& name, int w, int h);
// 表示の大きさと RT の大きさ (ImGui に依存しない)
struct GameViewLayout {
    float imageW = 0.0f;
    float imageH = 0.0f;
    int renderW = 0;
    int renderH = 0;
    float shrink = 1.0f; // 表示 / RT。1 未満 = 縮小表示 (Fixed だけ)
};
GameViewLayout ComputeGameViewLayout(const GameViewPreset& preset, float availW, float availH);

// ゲームカメラ (シーン内の CameraComponent) 視点の表示 (engine_spec.md 9 章)
class GameViewWindow {
public:
    bool open = true; // 閉じる / 再表示 (タブ [x] と Window メニューに連動)
    // 解像度プリセットの選択と一覧の保存先 (所有は EditorApp)。null なら Free のまま (保存しない)
    void SetEditorSettings(EditorSettings* settings) { settings_ = settings; }
    void OnRenderViews(EngineContext& ctx);
    // ルック窓の試し (M109f)。OnRenderViews の前に毎フレーム渡す。null = 試し無し。
    // 指す先は次の Update までルック窓のセッションが持つ。試し中は左上に「試し中」の印を出す。
    // compare = 左右比較 (左 = 適用中、右 = 試し) を要求する。試しが無くても分割は出る (右も適用中になる)
    void SetLook(const LookOverride* look, bool compare = false)
    {
        look_ = look;
        compareRequested_ = compare;
    }
    // 左右比較は viewKey 1 を左の描画に借りるので、Runtime のようにバックバッファが viewKey 1 を使う実行では使えない
    static bool CompareAllowed(bool renderSceneToBackbuffer) { return !renderSceneToBackbuffer; }
    // 直近の OnRenderViews で左右比較を描いたか
    bool CompareActive() const { return compareActive_; }
    void OnImGui(EngineContext& ctx, const Selection& selection); // M51f: 選択 UI の矩形表示
    // デバイス復旧 (M88): RT を手放す。次の OnRenderViews で作り直される
    void ReleaseGpu()
    {
        rt_.Release();
        rtLeft_.Release();
    }
    // 直近の OnImGui で描いたゲーム画像の矩形 (メインウィンドウのクライアント px、2026-09-14)。
    // IEngineApp::GameMouseArea の中身。見えていない (閉じた / タブの裏) ときは w = h = 0
    InputRect GameArea() const { return gameArea_; }
    // 最後に描いたゲーム画像 (RT) の寸法。シーンビューの UI 板がキャンバスの縦横比を揃えるのに使う。
    // 一度も描いていない (デバイス復旧で手放した後を含む) と false
    bool LastRenderSize(int& outW, int& outH) const
    {
        outW = rt_.Width();
        outH = rt_.Height();
        return rt_.IsValid();
    }
    // 最後に描いたフレームのワールド追従 UI の射影 (UI 板が GameView と同じ位置へ載せる)。描いていなければ null
    const uilayout::UIWorldContext* LastUiWorldContext() const { return uiWcValid_ ? &uiWc_ : nullptr; }

private:
    InputRect gameArea_;
    RenderTexture rt_;
    RenderTexture rtLeft_; // 左右比較の左 (適用中)。比較を切ると解放する
    int desiredW_ = 0;
    int desiredH_ = 0;
    // 直近の OnImGui でビューが実際に見えていたか。理由は SceneViewWindow::shownLastFrame_ と同じ
    bool shownLastFrame_ = false;
    bool hasCamera_ = false;
    const LookOverride* look_ = nullptr;
    bool compareRequested_ = false;
    bool compareActive_ = false;        // 直近の OnRenderViews で 2 枚描いた
    bool compareWasActive_ = false;     // 前回の OnRenderViews で 2 枚描いた (開始の検出用)
    bool compareBlockWarned_ = false;   // 使えない実行での WARN を出した (1 回だけ)
    float compareSplit_ = 0.5f;         // 分割線の位置 (窓のセッション中だけ覚える)
    bool dividerHovered_ = false;       // 前フレームで分割線の帯にホバーしていた
    bool dividerPressed_ = false;       // 分割線を押し始めてからボタンを離すまで
    // OnRenderViews で採ったワールド追従 UI の射影 (OnImGui のアウトラインが同フレームで読む)
    uilayout::UIWorldContext uiWc_;
    bool uiWcValid_ = false;
    EditorSettings* settings_ = nullptr;
    // 「追加...」ポップアップの入力
    char addName_[64] = {};
    bool addFixed_ = false;
    int addW_ = 16;
    int addH_ = 9;
    bool showStats_ = true; // 統計オーバーレイ (FPS/entities/tick)
};

} // namespace mye
