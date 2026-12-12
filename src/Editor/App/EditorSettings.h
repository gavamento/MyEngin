#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "Editor/ChangeTracking/OverlayPalette.h"
#include "Editor/Tools/GameLift/GameLiftSettings.h"

namespace mye {

// externalEditorCmd の特別値: スクリプトを生成ソリューションごと Visual Studio で開く (OpenScriptInIde)
inline constexpr const char* kExternalEditorVisualStudio = "{vs}";
// 旧既定値 (VS Code)。保存済み設定にこの値がそのまま残っていれば Load で新しい既定値へ移行する
inline constexpr const char* kLegacyExternalEditorCmd = "code -g {file}:{line}";

// エディタ設定の永続化 (<dir>\editor_settings.json)。
// 置き場はプロジェクト起動時 <project>\.mye\、レガシー起動時 assets\ 直下 (M26)。
// project_settings.json (ParticleSystem) と同じ「読み直して該当キーだけ上書き」の
// マージ保存パターンで、imgui.ini が管理しない設定 (最後に開いたシーン・スナップ量・
// 外部エディタコマンド等) を保持する。root.value(key, default) で前方/後方互換。
struct EditorSettings {
    std::string lastScenePath;                       // 最後に開いた/保存したシーン (UTF-8)
    std::string externalEditorCmd = kExternalEditorVisualStudio; // スクリプトを開く / Console ソースジャンプ (M11)
    // Scene View ギズモのスナップ量 (M9)
    float snapTranslate = 0.5f;
    float snapRotateDeg = 15.0f;
    float snapScale = 0.1f;
    bool gridVisible = true;
    // Scene View カメラの WASD 移動速度 (M27d。RMB ホールド中のホイールで調整)
    float camMoveSpeed = 6.0f;
    // ---- Source Control の背景 fetch (M66f、spec §4.2) ----
    // ★**個人設定**なのでここ (.mye\editor_settings.json) に置く。project_settings.json に
    //   置くとチームで共有されてしまい、「同僚のリポジトリが 1 分ごとに fetch する」
    //   ような設定を押し付けることになる
    bool scmAutoFetch = true;
    int scmFetchIntervalMin = 5;
    // ---- パーティクルの調査用トグル (M66h、spec §4.2 の決定 8) ----
    // ★同上の理由でここ。project_settings.json (チームで共有され、git に載る) に置くと、
    //   比較モードを 1 回入れただけで「全員の画面に粒子が 2 重に出る」差分が push できて
    //   しまう。値は Editor が起動時と変更時に
    //   ParticleSystem の setter へ流す (Engine 層は EditorSettings を知らない)
    bool particleCompareMode = false;
    float particleCompareOffsetX = 4.0f;
    bool particleCpuSimd = true;
    // ---- 手触り (M94i) ----
    // エディタで Play 中にカメラの揺れ・キックを切る (編集しながら長く見ると酔うため)。個人の好みなのでここ。
    // ゲームの出力倍率 (SetFeelOutputScale) とは別で、sim にも録画にも影響しない
    bool feelMuteCamera = false;
    // ---- ルック (M109) ----
    // Scene ビューにも、ルック対象カメラのポストと表面の上書きを出す (Scene ビューのツールバーとルック窓の同じ切替)。
    // 見え方の好みなのでここ。既定 OFF = 従来の Scene ビュー
    bool lookInSceneView = false;
    // ---- シーンビューの UI 板 (M111) ----
    // ゲーム内 UI を板としてシーンビューに出す。見え方の好みなのでここ (シーンには書かない)
    bool sceneViewShowUi = true;
    // 板の上へ UI のフォーカス移動 (上下左右の行き先) を矢印で出す。Inspector の Selectable とシーンビューのツールバーが同じ値を切り替える
    bool uiNavVisualize = false;
    // ---- Game ビューの解像度 (M111) ----
    // 選択中のプリセット。組み込みは "free" / "ratio:16:9" / "res:1920x1080"、ユーザー定義は "user:<名前>"。
    // 見つからない id は Free として扱う (ユーザー定義を消した後など)
    std::string gameViewPreset = "free";
    struct GameViewUserPreset {
        std::string name;
        bool fixedResolution = false; // false = 比率 (w:h)、true = 固定解像度 (w x h)
        int w = 16;
        int h = 9;
    };
    std::vector<GameViewUserPreset> gameViewUserPresets;
    // 手触りモニタの調整欄へ留めたフィールド。Inspector の欄を右クリックして足す。どの値を手元で触りたいかは
    // 人ごとなのでここ。scene はシーン (または編集中のアクター) のパス、fileId はその中のエンティティ。
    // 名前で持つのは、GameLogic.dll の再ビルドで TypeId やフィールドの並びが変わっても留めたままにするため
    struct FeelPin {
        std::string scene;
        uint64_t fileId = 0;
        std::string component;
        std::string field;
    };
    std::vector<FeelPin> feelPins;
    // ---- AI Change Tracking (M104j) ----
    // 追跡サービスへの接続・起動を許すか。**既定は無効**: 有効にすると最初のベースラインで
    // .myei_changeslobs\ に追跡対象の内容が複製される (大きいプロジェクトで数百 MB)。個人の判断なのでここ
    bool changeTrackingEnabled = false;
    // 「ここまで確認済みにする」の印 (documentId → Revision)。**表示だけの印**で、記録にもサービスにも書かない (M104m)
    std::map<std::string, int64_t> aiChangeAcks;
    // 強調の表示の入・切と 4 色 (追加・更新・削除・競合)。個人の好みなのでここ (M104m2)
    bool aiChangeShowOverlay = true;
    bool aiChangeShowGhosts = true; // 削除されたエンティティのゴースト (M104r)
    OverlayPalette aiChangePalette;
    // ---- プロファイラの表示 (M102) ----
    int profilerTab = 0;            // 最後に開いていたタブ (ProfilerWindow のタブ順)
    int profilerAvgFrames = 60;     // 平均・最大を取るフレーム数 (1 = 瞬間値)
    bool profilerHideZero = true;   // 0 ms / 未実行の行を隠す
    bool profilerSortByCost = true; // 重い順に並べる (false = 実行順)
    // スクリプト別・エンティティ別の計測 (呼び出しごとに時計を 2 回読むので既定は off)
    bool profilerItemTiming = false;
    bool profilerCaptureEnabled = true; // 遅いフレームを自動で控える
    float profilerCaptureMs = 20.0f;    // 控えるしきい値 (フレームの壁時計)
    // 項目ごとの予算。key は "cpu/<スコープ名>" か "gpu/<パス名>"。個人の目安なのでここに置く
    struct ProfilerBudget {
        std::string key;
        float ms = 0.0f;
    };
    std::vector<ProfilerBudget> profilerBudgets;
    // ---- GameLift 窓 (M107d) ----
    // AWS アカウントは人ごとなのでここ (project_settings.json に置くと共有される)。トークンは持たない
    GameLiftSettings gameLift;

    void Load(const std::wstring& dir);
    void Save() const;

private:
    std::wstring path_;
};

} // namespace mye
