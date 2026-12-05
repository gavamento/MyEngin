#include "Engine/Engine/Loop/EngineLoop.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <memory>
#include <optional>

#include "Engine/Core/Asset/AssetGuidResolver.h" // v8 PlayMusic の生クリップ経路 (GUID → 実パス)
#include "Engine/Engine/Scene/SortingLayers.h" // M94: 2D のソート層の表
#include "Engine/Engine/Scene/TagNames.h" // 汎用タグ: 名前の表と RT の適用範囲
#include "Engine/Core/Diagnostics/Check.h"
#include "Engine/Core/Jobs/JobSystem.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Diagnostics/Profiler.h"
#include "Engine/Core/Util/Hash.h"
#include "Engine/Core/Util/Random.h"
#include "Engine/Engine/Animation/Animation.h"
#include "Engine/Engine/Feel/FeelState.h"
#include "Engine/Engine/Animation/AnimatorController.h"
#include "Engine/Engine/Asset/CookedCache.h"
#include "Engine/Engine/Asset/AssetDatabase.h"
#include "Engine/Engine/Physics/Rigid/CollisionSystem.h"
#include "Engine/Engine/Demo/DemoContent.h" // M75f: --ui-demo-input の台本 (UiDemoScriptInput)
#include "Engine/Engine/App/DisplaySettings.h" // v19: 表示モードの保存と起動時のモード
#include "Engine/Engine/HotReload/DllReloader.h"
#include "Engine/Engine/HotReload/ReloadHub.h"
#include "Engine/Engine/Acoustic/AcousticField.h"
#include "Engine/Engine/Acoustic/AgentSystem.h" // M65f: 敵の思考 (実体はここが持つ)
#include "Engine/Engine/Navigation/NavDebugDraw.h" // M82e: ナビメッシュの塗り・輪郭
#include "Engine/Engine/Navigation/GridNav2D.h" // M94u
#include "Engine/Engine/Navigation/NavSystem.h" // M82b: ナビメッシュ (実体はここが持つ)
#include "Engine/Engine/Perception/PerceptionSystem.h" // M83: 知覚
#include "Engine/Engine/AI/BehaviorTreeLibrary.h" // M85: ビヘイビアツリー (実体はここが持つ)
#include "Engine/Engine/AI/BehaviorTreeSystem.h"
#include "Engine/Engine/Feel/FeelLibrary.h"
#include "Engine/Engine/AI/BlackboardLibrary.h"
#include "Engine/Engine/Audio/Playback/AudioMixer.h"
#include "Engine/Engine/Audio/Playback/AudioSourceSystem.h"
#include "Engine/Engine/Audio/Playback/AudioSystem.h"
#include "Engine/Engine/Audio/Playback/SoundAsset.h"
#include "Engine/Engine/Modal/ModalSoundLibrary.h" // M76e: .dmnet モデル + メッシュ毎の特徴マップの焼き
#include "Engine/Engine/Particles/ParticleSystem.h"
#include "Engine/Engine/Physics/Collider/ConvexColliderLibrary.h"
#include "Engine/Engine/Physics/Fracture/FractureLibrary.h"
#include "Engine/Engine/Physics/Collider/MeshColliderLibrary.h"
#include "Engine/Engine/Animation/SpriteAnim.h"
#include "Engine/Engine/Physics/Collider/Shape2DLibrary.h"
#include "Engine/Engine/Physics/Collider/SpriteShapeCollider.h"
#include "Engine/Engine/Rendering/Sprite2D/SpriteShape.h"
#include "Engine/Engine/Tilemap/TilemapAssets.h"
#include "Engine/Engine/Tilemap/TilemapSystem.h"
#include "Engine/Engine/Physics/Rigid/PhysMatLibrary.h"
#include "Engine/Engine/Rendering/Sprite2D/SpriteLibrary.h"
#include "Engine/Engine/Navigation/NavFilterLibrary.h"
#include "Engine/Engine/Physics/Xpbd/XpbdBackend.h" // M60'b: 変形体の粒子池
#include "Engine/Engine/Physics/Collider/TerrainColliderLibrary.h"
#include "Engine/Engine/Physics/Rigid/PhysicsSystem.h"
#include "Engine/Engine/Scene/Prefab.h"
#include "Engine/Engine/Rendering/ProbeBaker.h"
#include "Engine/Engine/App/Project.h"
#include "Engine/Engine/Rendering/RenderPathSetting.h"
#include "Engine/Engine/Loop/FrameLimiter.h"
#include "Engine/Engine/Rendering/RenderStatsDump.h"
#include "Engine/Engine/Rendering/RenderSystem.h"
#include "Engine/Engine/Net/ClientSession.h"
#include "Engine/Engine/Net/ClientSimRunner.h"
#include "Engine/Engine/Net/NetRollback.h"
#include "Engine/Engine/Net/NetRuntime.h"
#include "Engine/Engine/Net/NetSession.h"
#include "Engine/Engine/Online/HostServerProcess.h"
#include "Engine/Engine/Online/IOnlineService.h"
#include "Engine/Engine/Online/OnlineSession.h"
#include "Engine/Engine/Online/OnlineSettings.h"
#include "Engine/Engine/Replay/CrashRing.h"
#include "Engine/Engine/Replay/Replay.h"
#include "Engine/Engine/Replay/SimSnapshot.h"
#include "Engine/Engine/Replay/TimeTravel.h"
#include "Engine/Engine/Replay/WorldHasher.h"
#include "Engine/Engine/Scene/SaveGame.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Engine/Scene/SceneSerializer.h"
#include "Engine/Engine/Script/ManagedHost.h"
#include "Engine/Engine/Vfx/EffectSystem.h"
#include "Engine/Engine/Physics/Fracture/FractureSystem.h" // M80g: 接着の破断・塊の分離
#include "Engine/Engine/Script/ScriptHost.h"
#include "Engine/Engine/Schema/SchemaCodegen.h"
#include "Engine/Engine/Schema/SchemaComponents.h"
#include "Engine/Engine/Animation/PartFollowSystem.h"
#include "Engine/Engine/Animation/TwoBoneIkSystem.h"
#include "Engine/Engine/Animation/SkinningSystem.h"
#include "Engine/Engine/Loop/DeviceRecovery.h"
#include "Engine/Engine/Loop/SimInit.h"
#include "Engine/Engine/Loop/TickInputs.h"
#include "Engine/Engine/Compute/ComputeService.h"
#include "Engine/Engine/Compute/ComputeSettings.h"
#include "Engine/Engine/Loop/TickRunner.h"
#include "Engine/Engine/Scene/TransformSystem.h"
#include "Engine/Engine/UI/UILayout.h" // ワールド追従 UI の射影コンテキスト
#include "Engine/Engine/UI/UIProjectSettings.h" // M75c: 既定キャンバスの基準解像度
#include "Engine/Engine/UI/UITextMetrics.h"     // M75d: フォント計測表
#include "Engine/Engine/UI/UIRenderer.h"
#include "Engine/Engine/Vfx/VfxRenderer.h"
#include "Engine/Platform/Clock.h"
#include "Engine/Platform/CrashHandler.h"
#include "Engine/Platform/InputActions.h"
#include "Engine/Platform/Net/UdpSocket.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Platform/Win32Window.h"
#include "Engine/Renderer/Compute/ComputeAbiRunner.h" // v21
#include "Engine/Renderer/Pipeline/DeferredPath.h"
#include "Engine/Renderer/Pipeline/ForwardPath.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/ImGui/ImGuiRenderer.h"
#include "Engine/Renderer/Shader/ShaderManager.h"
#include "Engine/Renderer/Device/SwapChain.h"
#include "Shared/EngineAPI.h" // MYE_API_VERSION (ネットのハンドシェイクで照合する)

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>

#include <Windows.h>

namespace mye {
namespace {

constexpr double kFixedDt = 1.0 / 60.0;
constexpr int kMaxTicksPerFrame = 5;   // スパイラルオブデス防止
constexpr double kMaxFrameDt = 0.25;   // ブレークポイント等の巨大 dt をクランプ
// ネットの入力待ち (M52h)。届いていない tick をこの時間だけ受信を回して待つ。
// 長くするとフレームが詰まり、短くすると 1 フレーム空振りして描画が 1 回無駄になる —
// どちらも sim には影響しない (待つのは「いつ回すか」だけ) ので体感で決めてよい値
constexpr uint32_t kNetStallWaitMs = 6;

// 決定的撮影モードで使うマウス位置 (M70c)。**どの UI 要素にも当たらない値**であればよく、
// -1 のような「1 px 外」では anchor 次第で負の座標に置かれた要素に当たりうる。
// 十分に大きな負値にしておけば、キャンバス座標へ正規化しても符号は変わらない
constexpr int32_t kShotMouseX = -100000;
constexpr int32_t kShotMouseY = -100000;

// デバイス復旧で止まっている間、クライアントのネット送受信だけを回すスレッド (M88 / spec 7. R6)。
// サーバの peerTimeoutMs とクライアントの serverTimeoutMs (どちらも 3 s) を、復旧の停止が超えるため。
// ★生きている間 step が触る状態 (ソケット・ClientSession・受信バッファ) の所有者はこのスレッドだけで、
//   構築から破棄 (join) までメインスレッドは触らない。ロックでは共有しない
//   (受け渡しは thread の開始と join の happens-before だけ)。step は tick を回さず、sim・recorder・ECS に触れない
class RecoveryNetPump
{
public:
    explicit RecoveryNetPump(std::function<void()> step)
        : thread_([this, step = std::move(step)]() {
              while (!stop_.load(std::memory_order_acquire)) {
                  step();
                  std::this_thread::sleep_for(kIntervalMs);
              }
          })
    {
    }
    // 成功でも致命停止でも例外でも、スコープを出るときに必ず join する
    ~RecoveryNetPump()
    {
        stop_.store(true, std::memory_order_release);
        thread_.join();
    }
    RecoveryNetPump(const RecoveryNetPump&) = delete;
    RecoveryNetPump& operator=(const RecoveryNetPump&) = delete;

private:
    static constexpr std::chrono::milliseconds kIntervalMs{ 10 };
    std::atomic<bool> stop_{ false };
    std::thread thread_; // stop_ より後に宣言する (初期化順: スレッドが stop_ を読むため)
};

} // namespace

int EngineLoop::Run(const EngineConfig& config, IEngineApp& app)
{
    Win32Window window;
    GraphicsDevice device;
    SwapChain swapChain;
    ImGuiRenderer imgui;
    Input input;
    InputActions inputActions;
    Clock clock;
    Scene scene;
    ShaderManager shaderManager;
    RenderResources resources;
    TransformSystem transformSystem;
    RenderSystem renderSystem;
    ForwardPath forwardPath;
    DeferredPath deferredPath;
    ReloadHub reloadHub;
    ScriptHost scriptHost;
    DllReloader dllReloader;
    ManagedHost managedHost;
    ComputeAbiRunner computeAbi; // v21: スクリプト所有の構造化バッファ
    compute::ComputeService computeService; // M91c: Compute.ForEach のエンジン核 (ABI 露出は M91e)
    ParticleSystem particleSystem;
    CollisionSystem collisionSystem;
    PhysicsSystem physicsSystem; // 剛体積分 + 衝突解決 (M20、ステートレス)
    FractureSystem fractureSystem; // 接着の破断・塊の分離 (M80g)
    std::vector<ShapeImpulse> fractureShapeImpulses; // 物理→破断判定の tick 内受け渡し (M80g)
    MeshColliderLibrary meshColliders; // 静的メッシュコライダーの BVH キャッシュ (M41)
    ConvexColliderLibrary convexColliders;   // 凸包コライダー + .mcvx クック (M60f)
    FractureLibrary fractureAssets; // 破片資産 (.mfrac) の読み込み + メッシュ/凸包登録 (M80c)
    ModalSoundLibrary modalSounds; // Deep-Modal 推論 + .msfm クック (M76e)。sim には触れない
    PhysMatLibrary physMatLibrary;     // .physmat.json (M59a1)。sim の消費は M59a2 から
    NavFilterLibrary navFilterLibrary; // .navfilter.json (M84c)
    BehaviorTreeLibrary behaviorTreeLibrary; // .bt.json (M85)
    BlackboardLibrary blackboardLibrary;     // .bb.json (M85)
    SpriteLibrary spriteLibrary;             // スプライト (M94)
    SpriteAnimLibrary spriteAnimLibrary;     // .spriteanim.json (M94)
    ShapeLibrary2D shapeLibrary2D;           // .shape2d.json (M94h)
    SpriteShapeLibrary spriteShapeLibrary;   // .spriteshape.json (M94s)
    SpriteShapeColliders spriteShapeColliders; // SpriteShape2D の辺の箱。物理の静的形状の供給口 (M94s)
    TilePaletteLibrary tilePaletteLibrary;   // .tilepalette.json (M94j)
    TilemapLibrary tilemapLibrary;           // .tilemap.json (M94j)
    // タイルの書き換え (override 表) と衝突。ECS 外の sim 状態なのでハッシュ節 (SimSources) と snapshot 節 (SimRefs) の
    // 両方へ配線し (3 点セット契約)、PhysicsSystem の静的形状の供給口にもなる (M94k)
    TilemapSystem tilemapSystem;
    FeelLibrary feelLibrary;                 // .feel.json (M94d)
    TerrainColliderLibrary terrainColliders; // 地形コライダー (M59i)。**描画側とは別キャッシュ**
    // XPBD 変形体の粒子池 (M60'b)。ECS 外 sim 状態の 2 例目 — ハッシュ節 (SimSources) と
    // snapshot 節 (SimRefs) の両方へ必ず配線する (3 点セット契約)
    XpbdBackend xpbd;
    // 音響の場 (M65a)。ECS 外 sim 状態の 3 例目 — xpbd と全く同じ 3 点セット契約で運ぶ
    // (ハッシュ節 = SimSources / snapshot 節 = SimRefs / 池 = ここ)。
    // ★シーンに AcousticVolume が 1 個も無ければ Sync は最初の走査で return するので、
    //   ここに実体を置くこと自体は既存シーンのハッシュにも golden にも影響しない
    AcousticField acoustic;
    // M65f: 敵の思考。**ECS 外に持つのは航法グリッド (導出値) だけ**で、
    // FSM の状態は全部 AgentBrainComponent 側 = ECS = snapshot に載っている。
    // だから 3 点セット契約の対象外 (XpbdBackend / AcousticField とはそこが違う)
    AgentSystem agentSystem;
    // M82b: ナビメッシュ。ナビメッシュ本体は .mnav から作る導出値、dtCrowd とスロット表は sim 状態 (SimSnapshot の Nav 節)
    NavSystem navSystem;
    // M94u: 2D グリッド A*。状態は GridAgent2D コンポーネントにあり、ここは作業バッファだけ (3 点セット契約の対象外)
    GridNavSystem gridNavSystem;
    // M82e: ナビメッシュの表示用ジオメトリ (塗り・輪郭)。sim ではなく描画フレームごとに更新する出力レーン。
    // tick を回さない編集中の SceneView にも出すため NavSystem とは別に持つ
    NavDebugView navDebugView;
    // M83: AI の知覚。状態は AIPerception コンポーネントにあり、ここは持たない (3 点セット契約の対象外)
    PerceptionSystem perceptionSystem;
    // M85: ビヘイビアツリーの実行状態 (ブラックボード・ノードごとの状態)。ECS 外の sim 状態なので
    // ハッシュ節 (SimSources) と snapshot 節 (SimRefs) の両方へ必ず配線する (3 点セット契約)
    BehaviorTreeSystem behaviorTreeSystem;
    std::vector<SolidContact> solidContacts; // 物理→衝突イベントの tick 内受け渡し (M28c)
    PrefabLibrary prefabLibrary;
    AnimationLibrary animLibrary;
    AnimationSystem animationSystem;
    ControllerLibrary controllerLibrary;        // Animator Controller (.controller.json、M22)
    AnimatorControllerSystem controllerSystem;  // ステートマシン評価 + ブレンド
    AssetDatabase assetDatabase;                // GUID/.meta サイドカー DB (M23)
    SkinningSystem skinningSystem; // スケルタルアニメの時刻進行 (M18)
    PartFollowSystem partFollowSystem; // 部位のボーン追従 (M48g)
    TwoBoneIkSystem twoBoneIkSystem;   // 2 ボーン IK の目標の解決 (M89l)
    EffectSystem effectSystem;     // 合成エフェクトのライフサイクル (M32e)
    UIRenderer uiRenderer;         // ゲーム内 UI (M21、backbuffer/GameView への重ね描画)
    VfxRenderer vfxRenderer;       // Sprite/Trail/TextMesh (M29c、メッシュ後・パーティクル前)
    AudioSystem audioSystem;       // XAudio2 (M19/M45、決定論レーン外の出力 sink)
    AudioSourceSystem audioSources; // AudioSource/AudioListener → X3DAudio (M45e)
    SoundLibrary soundLibrary;     // .sound.json (M45c)。PCM 実体は AudioSystem 側
    MixerLibrary mixerLibrary;     // .mixer.json (M45d)。バスグラフの実体は AudioSystem 側
    std::vector<ScriptAudioEvent> audioQueue; // スクリプトの再生イベント (tick 内で積む)
    // 再生ハンドルの予約カウンタ (M45)。**採番は push 側 = ゲートされない経路**で行う。
    // AudioSystem 側に置くと記録/検証中 (drain がゲートされる) だけ番号が進まず、
    // スクリプトが受け取る値がリプレイで食い違う。v7 Instantiate の fileId 予約と同型。
    uint64_t audioHandleSeq = 0;
    // スクリプト再生のバリエーション抽選 / 揺らぎ用 (M45g)。**world.Rng() とは別系統** —
    // RNG state はワールドハッシュ対象なので、オーディオが引くと sim が壊れる
    Pcg32 audioScriptRng;
    std::wstring pendingScene;                // LoadScene の遅延ロード先 (tick 末に消費)
    // シーンを読み込んだ回数 (TickRunner が数える)。描画が前のシーンの履歴を捨てる契機
    uint32_t sceneLoadSerial = 0;
    uint32_t renderSceneLoadSerial = 0;
    bool cullFreezeApplied = false; // --cull-freeze-frame を立て済みか
    // M51g: SaveGame/LoadGame のスロット要求 (-1 = なし)。積み手はスクリプト API (v12)。
    // Save は tick 末ハッシュ後の出力レーンで書出、Load は pendingScene と同じ
    // セーフポイントで消費し record/verify 中は no-op + WARN (決定台帳 5)
    int pendingSaveSlot = -1;
    int pendingLoadSlot = -1;
    int pendingLoadPersistSlot = -1; // M70c: LoadPersist (シーンを動かさないロード)
    // M51h: SetPadVibration の目標値。スロットは書くだけで、適用はフレーム末の出力レーン
    // (record/verify 中とフォーカス喪失中は 0 に落とし、終了時も 0 リセット)
    PadVibrationState padVibration;
    // M94c: 手触りの出力倍率 (揺れ / 振動 / 画面効果、アクセシビリティ)。padVibration と同じ出力レーンで、
    // sim は書くだけ・読み返さない。適用はフレーム末の EvaluateFeel
    FeelOutputScale feelOutputScale;
    // M94: エディタのプレビュー表 (描画専用、sim の外)。経過は sim の tick に合わせて進める
    FeelState feelPreview;
    // M64a: SetCursorMode の要求値。padVibration と全く同じ出力レーンで、適用は
    // フレーム末 (record/verify 中・フォーカス喪失中・スクラブ中は強制解除、終了時も解除)
    CursorLockState cursorLock;
    // v19: SetWindowMode の要求値。同じ出力レーンで、切り替えと display.json への保存はフレーム末
    WindowModeState windowMode;
    std::vector<EffectSpawnRequest> effectQueue; // PlayEffect の spawn 要求 (tick 末に消費、M32f)
    std::vector<ScriptMessage> messageQueue; // SendScriptMessage の積み先 (同じ tick の配達点で drain、v30 M93e)
    std::vector<ScriptMessage> messageBatch; // 配達の作業領域 (queue と swap)
    std::vector<DebugLineCmd> debugLines; // DebugDrawLine (v7)。tick 頭クリア → 描画で消費
    // M93e (dogfooding #11): --debug-draw-log の書き先。開けなければ WARN して無効 (sim には無関係)
    std::ofstream debugDrawLog;
    if (!config.debugDrawLogPath.empty()) {
        debugDrawLog.open(std::filesystem::path(config.debugDrawLogPath), std::ios::out | std::ios::trunc);
        if (debugDrawLog.is_open()) {
            MYE_LOG_INFO("[debug-draw] logging DebugDrawLine segments to %s",
                         WideToUtf8(config.debugDrawLogPath).c_str());
        } else {
            MYE_LOG_WARN("[debug-draw] cannot open %s - --debug-draw-log disabled",
                         WideToUtf8(config.debugDrawLogPath).c_str());
        }
    }
    IRenderPath* activePath = &forwardPath;

    using StartupClock = std::chrono::steady_clock;
    StartupClock::time_point startupStageT = StartupClock::now();
    auto reportStartupStage = [&](StartupStage stage) {
        const StartupClock::time_point now = StartupClock::now();
        const double ms = std::chrono::duration<double, std::milli>(now - startupStageT).count();
        MYE_LOG_INFO("[startup] %s %.1f ms", StartupStageLogName(stage), ms);
        startupStageT = now;
        if (config.startupObserver) {
            config.startupObserver->OnStage(stage);
        }
    };
    bool mainWindowShown = !config.startHidden;

    // ---- プロジェクト/アセットルート解決 (M26) ----
    // --project 指定時は <root>\assets を使い、状態ファイル (.mye\) をプロジェクト側へ置く。
    // 未指定はレガシー動作 (exe から上へ assets を探索、imgui.ini は CWD 相対)
    std::wstring assetsRoot;
    std::wstring imguiIniPath = L"imgui.ini";
    if (!ResolveAssetsRoot(config, assetsRoot)) {
        return 1;
    }
    // ---- オンライン (M93) の設定 ----
    // ImGui の要否と出自より前に読む: ロビーから接続するとサーバが contentHash を照合するので、オンラインを使う実行でも計算しておく。
    // --replay-verify と、起動時から CLI でネットへ繋ぐ実行ではオンラインを立てない (経路を混ぜない)
    OnlineSettings onlineSettings;
    LoadOnlineSettings(assetsRoot, onlineSettings);
    if (!config.onlineBackendOverride.empty()
        && !ParseOnlineBackend(WideToUtf8(config.onlineBackendOverride), onlineSettings.backend)) {
        MYE_LOG_WARN("[online] unknown --online-backend \"%s\" (eos / local / none)",
                     WideToUtf8(config.onlineBackendOverride).c_str());
    }
    const bool onlineWanted = onlineSettings.backend != OnlineBackend::None && config.createOnlineService != nullptr
        && config.replayVerifyPath.empty() && config.netRole == 0;

    // Runtime は普段 ImGui を持たないが、オンラインのロビー窓 (Runtime の OnImGui) を出すときだけ立てる
    const bool imguiEnabled = config.enableImGui || (onlineWanted && config.onlineLobbyUi);
    if (!config.projectRoot.empty()) {
        std::error_code fsec;
        const std::wstring localDir = config.projectRoot + L"\\" + kProjectLocalDir;
        std::filesystem::create_directories(localDir, fsec);
        imguiIniPath = localDir + L"\\imgui.ini";
    }

    // M51g: セーブディレクトリ (SaveGame/LoadGame)。二経路は cache\cooked と同じ規則。
    // v19 の display.json も同じ場所 — 窓を作る前に読むのでここで決める
    const std::wstring saveDir =
        (config.projectRoot.empty() ? GetExecutableDir() : config.projectRoot) + L"\\save";
    // v19: 窓を動かしてよい実行か。人の座っていない実行 (record/verify・バッチ・プローブ) で画面全体を奪わない
    // (カーソルロックの batchRun と同じ理由)。ネットは 1 台で 2 プロセスを並べて試すので動かさない
    const bool windowModeLive = config.applyWindowMode && config.replayRecordPath.empty()
        && config.replayVerifyPath.empty() && config.maxFrames <= 0 && !config.IsCaptureRun()
        && config.netRole == 0 && config.timeTravelProbeTicks <= 0 && config.whatIfProbeTicks <= 0;

    // ---- 起動 ----
    WindowDesc wd;
    wd.title = config.title.c_str();
    wd.width = config.width;
    wd.height = config.height;
    wd.mode = windowModeLive ? display::LoadStartupWindowMode(assetsRoot, saveDir) : WindowMode::Windowed;
    wd.startHidden = config.startHidden;
    if (!window.Create(wd)) {
        return 1;
    }
    reportStartupStage(StartupStage::Window);
    windowMode.mode = static_cast<int32_t>(window.Mode()); // GetWindowMode の起動直後の値 = 実際のモード
    bool windowModeIgnoredLogged = false;
    if (!device.Init(config.forceWarp)) {
        return 1;
    }
    if (!swapChain.Init(device, window.Hwnd(), window.Width(), window.Height())) {
        return 1;
    }
    ImGuiInitOptions imguiOpts;
    if (!config.projectRoot.empty()) {
        imguiOpts.iniPath = imguiIniPath; // 空 = ImGui 既定 (CWD の imgui.ini)
    }
    // 高 DPI で UI を実寸へ (テーマ第 3 世代)。--screenshot 中は 1.0 固定 — 撮影サイズは
    // 論理ピクセル指定なので、撮った機械の DPI で golden が変わってはならない
    imguiOpts.dpiScale = !config.IsCaptureRun() ? window.DpiScale() : 1.0f;
    if (imguiEnabled && !imgui.Init(window, device, imguiOpts)) {
        return 1;
    }
    reportStartupStage(StartupStage::Device);
    // ImGui のハンドラ登録より後に登録する (ImGui が先にメッセージを見る)
    window.AddMsgHandler([&input](void* hwnd, uint32_t msg, uint64_t wp, int64_t lp, int64_t& result) {
        return input.HandleMessage(hwnd, msg, wp, lp, result);
    });
    // M64a: 生マウスデルタ (WM_INPUT) の受け口。**ハンドラ登録の後**に呼ぶ —
    // 登録前だと最初の WM_INPUT を誰も受け取らない
    input.AttachRawInput(window.Hwnd());

    // シェーダは 2 ルート解決: <assets>\shaders を先に見て、無ければエンジン組込みへ落ちる。
    // プロジェクトに同名を置けば上書きできる。レガシー起動では両者が同一なので 1 本に畳む。
    // 配布済み Runtime はリポジトリが無いので dist\assets\shaders のみ (DoPackage が同梱する)
    {
        std::vector<std::wstring> shaderDirs{ assetsRoot + L"\\shaders" };
        const std::wstring engineShaders = FindEngineShaderDir();
        if (!engineShaders.empty()
            && NormalizePathKey(engineShaders) != NormalizePathKey(shaderDirs.front())) {
            shaderDirs.push_back(engineShaders);
        }
        shaderManager.Init(device, std::move(shaderDirs));
        shaderManager.SetAssetsRoot(assetsRoot);
        shaderManager.RebuildProjectShaderIndex();
        // バイトコードキャッシュ。置き場所の二経路は cache\cooked と同じ規則 (分岐は projectRoot)。
        // ★Init の直後 = 最初の Load より前に設定する。後だと起動時のシェーダが全部素通りする
        const std::wstring shaderCacheDir =
            (config.projectRoot.empty() ? GetExecutableDir() : config.projectRoot)
            + L"\\cache\\shaders";
        shaderManager.SetCacheDir(shaderCacheDir, config.useShaderCache);
        MYE_LOG_INFO("[shadercache] %s (%s)",
                     config.useShaderCache ? "enabled" : "disabled (compile every launch)",
                     WideToUtf8(shaderCacheDir).c_str());
        // キャッシュの無いシェーダーを先に並列コンパイルしておく。以降の Load は順番どおりのまま
        shaderManager.PrewarmCache();
    }
    reportStartupStage(StartupStage::Shaders);
    resources.Init(device);
    // sim が AssetID から形状・設定を引くライブラリ群 (HeadlessSim と共有、SimInit.h)。
    // 破片資産 (.mfrac) の Clear() 後の再登録は呼び出し側が ReregisterAll() を呼ぶ責務
    // (現状の呼び出し元はまだ無い)
    InstallSimLibraries({ &resources, &meshColliders, &convexColliders, &fractureAssets,
                          &physMatLibrary, &terrainColliders, &navFilterLibrary, &behaviorTreeLibrary,
                          &blackboardLibrary, &spriteLibrary, &spriteAnimLibrary, &shapeLibrary2D, &tilePaletteLibrary,
                          &tilemapLibrary, &tilemapSystem, &physicsSystem, &spriteShapeLibrary, &feelLibrary });
    // M76e: Deep-Modal 推論。CLI (--modal-backend) は綴りだけ検査済みで、未実装名
    // ("d3d11cs") への縮退はここ (SetBackendByName) が WARN 付きでやる。
    // .dmnet が無い (M76h 未実装/未生成) 環境では LoadModel が false を返すだけで、
    // 以後 Request() は常に NoModel = 既存の音経路 (WaveSound 等) に一切影響しない
    modalSounds.Init(&resources);
    modalSounds.SetBackendByName(WideToUtf8(config.modalBackendName));
    modalsound::Install(&modalSounds);
    modalSounds.LoadModel(ResolveDeepModalPath(assetsRoot));
    if (!forwardPath.Init(device, shaderManager)) {
        return 1;
    }
    if (!deferredPath.Init(device, shaderManager)) {
        return 1;
    }
    reportStartupStage(StartupStage::RenderPaths);
    // tick が回る前に 1 回だけ決める sim の静的な入力 (UI 基準解像度 / フォント計測表 / タグ名。
    // HeadlessSim と共有、SimInit.h)。タグ名は下の RT タグ規則の読込より前に済ませる
    InitSimProjectState(assetsRoot);
    SortingLayers::Get().Load(assetsRoot); // M94: 描画順の表 (描画専用。HeadlessSim / Server は描かないので共有部へ置かない)
    // M21: 失敗してもエンジンは継続 (UI が出ないだけ)。M52c: --font-embedded でフォント固定
    uiRenderer.Init(device, shaderManager, assetsRoot, config.fontEmbedded);
    vfxRenderer.Init(device, shaderManager, &uiRenderer); // M29c: 同上 (VFX が出ないだけ)
    reloadHub.Init(&shaderManager, &resources, &scene, &prefabLibrary, &animLibrary, &soundLibrary,
                   &mixerLibrary, &audioSystem, assetsRoot);
    particleSystem.Init(device, shaderManager, assetsRoot, config.particleBackendOverride,
                        config.particleCompareOverride); // M57追補: CLI 上書き (永続化しない)
    reportStartupStage(StartupStage::Ui);

    // ポストプロセス設定を config から反映 (M16)。全ビューポート共通の renderSystem に載る
    renderSystem.assetsRoot = assetsRoot; // M58c: TerrainComponent.source の解決基点
    renderSystem.enablePostFx = config.postFx;
    renderSystem.rtDebugMode = config.rtDebugMode; // M46b (--rt-debug N、Deferred のみ)
    renderSystem.velocityDebugMode = config.velocityDebug; // M55c (--velocity-debug)
    renderSystem.hzbDebugMip = config.hzbDebug;            // M56c (--hzb-debug N)
    renderSystem.hzbDebugMax = config.hzbDebugMax;         // --hzb-debug-max
    renderSystem.cullDebug = config.cullDebug;             // --cull-debug (保存しない)
    // プロジェクト設定 && CLI (--no-* は config 側が false になるだけで、ファイルへは書き戻さない)
    {
        CullingCliOverrides cullingCli = config.cullingCli;
        cullingCli.occlusion = config.occlusionCulling;
        renderSystem.ApplyCullingSettings(ResolveCullingSettings(assetsRoot, cullingCli));
    }
    // 起動時のレンダーパス (rendering.renderPath)。撮影・計測の run は保存値を見ずに Forward —
    // golden PNG や統計が「最後に誰かが保存した設定」で変わらないようにする。--deferred は
    // Editor / Runtime の OnStart がこの後で上書きするので、撮影で Deferred を撮る経路はそのまま
    if (!config.IsCaptureRun() && LoadRenderPathSetting(assetsRoot) == RenderPathKind::Deferred) {
        activePath = &deferredPath;
        MYE_LOG_INFO("[render] start path %s (project_settings.json)", activePath->Name());
    }
    // 描画フレームの上限。垂直同期を切った起動 (記録・検証・計測) と撮影・--frames の起動は従来どおり全速
    FrameLimiter frameLimiter;
    if (config.vsync && !config.IsCaptureRun() && config.maxFrames <= 0) {
        frameLimiter.SetMaxFps(config.maxFps >= 0 ? config.maxFps : LoadMaxFpsSetting(assetsRoot));
        if (frameLimiter.MaxFps() > 0) {
            MYE_LOG_INFO("[render] frame limit %d fps (%s)", frameLimiter.MaxFps(),
                         config.maxFps >= 0 ? "--max-fps" : "project_settings.json rendering.maxFps");
        }
    }
    // 撮影・計測の run だけ統計の読み戻しで GPU を待つ (counts を構成間で一致させる)。対話は待たない
    renderSystem.occlusionStatsWait = config.IsCaptureRun();
    renderSystem.cullTimingProbe = !config.renderStatsDumpPath.empty(); // 視錐台判定だけの CPU 時間も測る
    renderSystem.lodBias = config.lodBias;                 // --lod-bias
    renderSystem.lodForcedStage = config.lodForce;         // --lod-force
    renderSystem.enableAnimUro = config.animUro;           // --no-uro
    renderSystem.enableSsr = config.ssr;                   // M56d (--ssr、Deferred のみ)
    renderSystem.rtTemporal = config.rtTemporal;   // M46d (--rt-no-temporal / --rt-freeze-seed)
    renderSystem.rtFreezeSeed = config.rtFreezeSeed;
    renderSystem.rtSvgf = config.rtSvgf;   // M46e (--rt-no-svgf)
    renderSystem.enableRtGi = config.rtGi;             // M46f (--rt-gi、Deferred のみ)
    // 汎用タグの名前の表は InitSimProjectState で読み済み。
    // RT のタグ規則はプロジェクト設定 → CLI (ON 規則だけ) の順で上書き
    {
        RtTagRules rules = LoadRtTagRules(assetsRoot);
        if (config.rtReceiverTagsSet) {
            rules.receiverOn = config.rtReceiverTagMask;
        }
        if (config.rtSceneTagsSet) {
            rules.sceneOn = config.rtSceneTagMask;
        }
        renderSystem.rtTagRules = rules;
    }
    renderSystem.enableRtShadow = config.rtShadow;     // M46g (--rt-shadow、Deferred のみ)
    renderSystem.enableRtRefl = config.rtRefl;         // M46h (--rt-refl、Deferred のみ)
    renderSystem.rtReflRestir = config.rtRestir;       // M67d (--rt-restir、RT 反射が前提)
    // M67f: ReSTIR の再利用パラメータ。**CLI が触るのはこの 3 つだけ** — クラス表と
    // SVGF の設定は定数表の既定のまま (実行中の調整はエディタのスライダで行う)
    renderSystem.rtReflRestirParams.spatial = config.rtRestirSpatial ? 1 : 0;
    renderSystem.rtReflRestirParams.visRay = config.rtRestirVisRay ? 1 : 0;
    renderSystem.rtReflRestirParams.classOverride = config.rtClassOverride;
    renderSystem.enableFroxel = config.froxel;         // M57b (--froxel)
    renderSystem.froxelSettings.temporal = config.froxelTemporal; // M57c (--froxel-no-temporal)
    renderSystem.froxelDumpFrame = config.froxelDumpFrame; // M57b/M57c (--froxel-dump N)
    // M65d: 音響の残光ボリューム。**ここが唯一の配線点** — AssetPreviewCache が持つ
    // 別の RenderSystem は誰もここを埋めないので、サムネイルに音の光が漏れない
    renderSystem.acousticField = &acoustic;
    // M96: かき乱しフィールド。**ここが唯一の配線点** (残光と同じ理由 — AssetPreviewCache の別インスタンスは埋めない)。
    // scene は EngineLoop のメンバで、シーンの切り替えは中身の差し替えなのでアドレスは変わらない
    renderSystem.disturbance = &scene.Disturbance();
    renderSystem.disturbanceWorld = &scene.GetWorld();
    renderSystem.acousticDumpFrame = config.acousticDumpFrame; // M65d (--acoustic-dump N)
    renderSystem.acousticFront = config.acousticFront;         // 2026-09-12 (--no-acoustic-front)
    // M68a: 音響 × オーディオ。**ここが唯一の配線点** (残光の 1 行上と同じ理由 —
    // AssetPreviewCache が持つ別インスタンスは誰も埋めないので、試聴音が遮蔽されない)
    audioSources.SetAcousticField(&acoustic);
    audioSources.SetAcousticAudioLog(config.acousticAudioLogTicks);
    // M76f: 衝突音のモーダル合成。**ここが唯一の配線点** (残光 / 音響の 1 行上と同じ理由)
    audioSources.SetModalLibrary(&modalSounds);
    audioSources.SetModalAudioLog(config.modalAudioLogTicks);
    audioSources.SetModalSyncBake(config.modalSyncBake);
    audioSources.SetModalWavDump(config.modalWavDumpDir);
    audioSources.SetModalFaceProbe(config.modalFaceProbe);
    renderSystem.postFxSettings.tonemap = config.postFxTonemap;
    renderSystem.postFxSettings.exposure = config.postFxExposure;
    renderSystem.postFxSettings.bloom = config.postFxBloom;
    renderSystem.postFxSettings.bloomThreshold = config.postFxBloomThreshold;
    renderSystem.postFxSettings.bloomIntensity = config.postFxBloomIntensity;
    renderSystem.postFxSettings.fxaa = config.postFxFxaa;
    renderSystem.postFxSettings.taaOn = config.postFxTaa ? 1 : 0; // M55d (--taa、Deferred のみ)
    renderSystem.postFxSettings.motionBlurIntensity = config.postFxMotionBlur; // M55e
    // M44b: リプレイ記録/検証・スクショの実行では露出適応を 1 フレーム収束にして
    // 決定的スクショを成立させる (aeInstant は Merge が base 維持する Settings 専用フィールド)
    renderSystem.postFxSettings.aeInstant = !config.replayVerifyPath.empty()
        || !config.replayRecordPath.empty() || config.IsCaptureRun();
    // M46c: 同じ理由でレイトレのサンプル列もフレームで進めない (毎フレーム同じノイズ =
    // スクリーンショットが決定的になる)。GPU 上で完結し読み戻さないので sim には無関係。
    // M46d: ただし freeze 中はテンポラル蓄積が「同じ 1 サンプルを積む」だけになり
    // デノイズ効果がスクショに写らない。--rt-anim-seed で自動 freeze を明示解除できる
    renderSystem.rtFreezeSeed =
        (config.rtFreezeSeed || renderSystem.postFxSettings.aeInstant) && !config.rtAnimSeed;

    // スキーマ由来の動的コンポーネント (M48j) の登録 → GameLogic.dll のロードは LoadGameLogic
    // (SimInit.cpp。HeadlessSim と共有)。
    // GameLogic.dll (スクリプト層)。監視先は起動形態で 2 通りに分かれる:
    //   レガシー起動 (--project なし) = エンジンの exe と同じ構成のビルド出力。
    //     build\GameLogic.vcxproj が作るもので、replay_verify / selftest はこちらを使う
    //   プロジェクト起動 = <project>\cache\GameLogic.dll。
    //     エディタの Rebuild Scripts が cache\GameLogic.vcxproj を生成して MSBuild で焼く
    //     (AssetOps.cpp の PrepareProjectScriptsBat)。★sln の外なので、エンジンを
    //     ビルドしても追従しない = MYE_API_VERSION を bump すると次に開いたとき拒否される
    //     (M70e: 三校の v15 DLL が v16 のエディタに拒否され、当時の DllReloader は
    //     500ms ごとに再試行して棚を積んだ)。2026-09-18 以降、**エディタ**はこの初回ロード
    //     失敗を見て起動直後に 1 回だけ自動で焼き直す (EditorApp::OnStart の
    //     ShouldAutoRebuildScripts)。Runtime は焼かない — 開始ワールドを固定したまま
    //     走るのが仕事で、途中で DLL が入れ替わるとリプレイ照合もネットの開始ハッシュ
    //     照合も壊れる。Runtime で版違いを踏んだらエディタで開き直すか手で MSBuild する
    // 分岐は assetsRoot ではなく projectRoot の有無で行う — assetsRoot 由来にすると
    // レガシー時に <repo>\cache\GameLogic.dll を見に行って既存の検証経路が壊れる
    {
        const std::wstring cacheHot =
            (std::filesystem::path(assetsRoot).parent_path() / L"cache" / L"hot").wstring();
        const std::wstring dllPath = config.projectRoot.empty()
            ? GetExecutableDir() + L"\\GameLogic.dll"
            : config.projectRoot + L"\\cache\\GameLogic.dll";
        LoadGameLogic(scene, scriptHost, dllReloader, assetsRoot, dllPath, cacheHot,
                      config.projectRoot);
    }
    reportStartupStage(StartupStage::Scripts);

    // C# スクリプトホスト (CoreCLR)。未導入でも失敗ログのみでエンジンは継続する
    if (managedHost.Init(GetExecutableDir(), &scene)) {
        // C# の CPU 版と [ComputeKernels] の宣言は CompileScripts の中で登録される。ForEach の引き先が
        // 後の WireScriptServices まで未設定だと、この起動時のコンパイルの登録がエンジンに拒否される
        managedHost.SetComputeService(&computeService);
        // スキーマ定数/アクセサを生成してからコンパイル (M50d)。Compile は
        // assets\scripts を再帰収集するので Generated\ は追加設定ゼロで混ざる
        schema::WriteCSharpBindings(assetsRoot);
        managedHost.CompileScripts(assetsRoot + L"\\scripts"); // 起動時に既存 C# を一括コンパイル
    }
    reportStartupStage(StartupStage::CSharp);
    // シーン保存/復元時に C# コンポーネントのフィールドを永続化する hook を登録
    SceneSerializer::SetManagedHost(&managedHost);

    // オーディオ (M19/M45)。XAudio2 初期化 + 両ホストへ共有バッファ接続。
    // 初期化失敗 (ヘッドレス / --no-audio) でもエンジンは継続する (再生が no-op になるだけ)。
    // クリップの実ロードは M45c から RegisterAssetLibraries (assets\**\*.wav|*.ogg の走査) が
    // 担う — 単一ファイルのハードコードはここには置かない
    audioSystem.Init(config.audio);
    audioScriptRng.Seed(kAudioScriptRngSeed); // world.Rng() とは別ストリーム
    reportStartupStage(StartupStage::Audio);
    // v13 (M52i): ネットセッションの状態 POD。**宣言はここ** (スクリプトへ配線する
    // 時点で生きていること = Run のスコープ)。中身を書くのはフレーム末の 1 か所だけ
    NetRuntimeInfo netInfo;
    {
        SimSharedServices shared;
        shared.audioQueue = &audioQueue;
        shared.pendingScene = &pendingScene;
        shared.effectQueue = &effectQueue;
        shared.messageQueue = &messageQueue; // v33 (M93e)
        shared.debugLines = &debugLines;
        shared.audioHandleSeq = &audioHandleSeq;
        shared.inputActions = &inputActions;
        shared.pendingSaveSlot = &pendingSaveSlot;
        shared.pendingLoadSlot = &pendingLoadSlot;
        shared.padVibration = &padVibration;
    shared.feelOutputScale = &feelOutputScale; // v31 (M94h)
        shared.netInfo = &netInfo;
        shared.cursorLock = &cursorLock;
        shared.pendingLoadPersistSlot = &pendingLoadPersistSlot;
        shared.windowMode = &windowMode;
        shared.nav = &navSystem;
        shared.tilemap = &tilemapSystem;
        shared.assetsRoot = assetsRoot;
        shared.behaviorTree = &behaviorTreeSystem;
        shared.controllers = &controllerLibrary;
        shared.compute = &computeService;
        shared.kernelDir = assetsRoot + L"\\shaders\\kernels";
        WireScriptServices(scriptHost, managedHost, shared, config.developmentRun);
    }
    computeService.Bind(&device, &shaderManager);
    {
        // --compute-force-cpu は設定ファイルに無い起動オプションなので、Apply が保つ値として先に入れておく
        compute::ComputeConfig launch = computeService.Config();
        launch.forceCpu = config.computeForceCpu;
        computeService.SetConfig(launch);
    }
    compute::ApplyComputeSettings(computeService, compute::LoadComputeSettings(assetsRoot)); // M91: project_settings.json の compute 節
    reloadHub.SetKernelHooks(&computeService, &managedHost);
    scriptHost.SetComputeAbi(&computeAbi, &device, &shaderManager, &resources.textures);
    managedHost.SetComputeAbi(&computeAbi, &device, &shaderManager, &resources.textures);

    clock.Init();

    EngineContext ctx;
    ctx.window = &window;
    ctx.device = &device;
    ctx.swapChain = &swapChain;
    ctx.scene = &scene;
    ctx.shaders = &shaderManager;
    ctx.resources = &resources;
    ctx.renderSystem = &renderSystem;
    ctx.uiRenderer = &uiRenderer;
    ctx.vfx = &vfxRenderer;
    ctx.renderPath = activePath;
    ctx.renderPathForward = &forwardPath;
    ctx.renderPathDeferred = &deferredPath;
    ctx.reloadHub = &reloadHub;
    ctx.scriptHost = &scriptHost;
    ctx.dllReloader = &dllReloader;
    ctx.managedHost = &managedHost;
    ctx.particles = &particleSystem;
    ctx.computeAbi = &computeAbi;
    ctx.computeService = &computeService;
    ctx.prefabs = &prefabLibrary;
    ctx.anims = &animLibrary;
    ctx.controllers = &controllerLibrary;
    ctx.assetDb = &assetDatabase;
    ctx.audio = &audioSystem;
    ctx.sounds = &soundLibrary;
    ctx.audioSources = &audioSources; // M68a: Profiler が音響 × オーディオの統計を引く口
    ctx.mixers = &mixerLibrary;
    ctx.assetsRoot = assetsRoot;
    ctx.projectRoot = config.projectRoot;
    ctx.imguiIniPath = imguiIniPath;
    // 入力アクションマップ (M51d) の読込と AssetDatabase の同期 (M23 / M30c)。
    // アセット登録 (app.OnStart → RegisterAssetLibraries) の前に済ませる
    InitSimAssets(assetDatabase, inputActions, assetsRoot);
    ctx.inputActions = &inputActions;

    // M25: ジョブシステム起動 (min(16, cores-2) ワーカー)。--no-jobs で直列化。
    jobs::System().Init();
    // ★以降の early return (.rep の読み込み・復元の失敗など) でもワーカーを必ず join する。
    //   join しないまま抜けると、プロセス終了で std::thread のデストラクタが std::terminate を呼び、
    //   「.rep が読めない」だけの失敗が異常終了になる。通常の終了経路は下の Shutdown 群が先に呼ぶので、
    //   ここは 2 回目 = 何もしない (Shutdown は冪等)
    struct JobSystemScope {
        ~JobSystemScope() { jobs::System().Shutdown(); }
    } jobSystemScope;
    jobs::System().SetEnabled(config.useJobs);
    MYE_LOG_INFO("[jobs] %s (%d workers)", config.useJobs ? "enabled" : "disabled (serial)",
                 jobs::System().WorkerCount());
    // sim 索引 (M51a) とアセットクックキャッシュ (M51b)。
    // クックのディレクトリの二経路は GameLogic.dll と同じ規則 — 分岐は必ず projectRoot で判定する
    ConfigureSimCaches(config,
                       (config.projectRoot.empty() ? GetExecutableDir() : config.projectRoot)
                           + L"\\cache\\cooked");
    ctx.fixedDt = static_cast<float>(kFixedDt);

    // この実行の出自 (M81c)。assets を書き換えうる起動手順 (InitSimAssets の .meta 同期) の後、
    // シーン構築 (OnStart) の前に 1 回だけ作る。ネットの照合と .rep のヘッダが同じ値を使う
    // contentHash は接続するか .rep を録るときだけ計算する (assets 全体のハッシュは毎回の起動に重い)
    const SimProvenance runProvenance = BuildRunProvenance(
        dllReloader, assetsRoot, kNetProtoVersion,
        config.netRole != 0 || !config.replayRecordPath.empty() || onlineWanted);

    // ---- クラッシュバンドル (M52f) ----
    // ★設置は app.OnStart の**前**。シーンロードやスクリプト初期化で落ちるのは
    //   もっともありふれた壊れ方で、そこを取りこぼすとハンドラの価値が半分になる。
    //   この時点ではリングがまだ空 (crash.rep 無し) だが、minidump と crash.txt は残る。
    // リングとペイロードは Run のスコープに置く = ハンドラが掴むポインタはこの関数が
    // 生きている間だけ有効。解除は下の CrashHandlerScope (RAII) が受け持つ
    CrashRing crashRing;
    CrashPayload crashPayload;
    crashPayload.ring = &crashRing;
    const CrashTestKind crashTestKind = static_cast<CrashTestKind>(config.crashTest);
    if (config.crashHandler) {
        CrashHandlerConfig crashCfg;
        crashCfg.crashRoot =
            config.projectRoot.empty() ? GetExecutableDir() : config.projectRoot;
        crashCfg.appName = config.title;
        crashCfg.tickIndex = &ctx.tickIndex;
        crashCfg.frameIndex = &ctx.frameIndex;
        crashCfg.sceneLabel = crashPayload.sceneSource;
        crashCfg.payload = &WriteCrashPayload;
        crashCfg.payloadUser = &crashPayload;
        InstallCrashHandler(crashCfg);
    }
    // ★Install 以降には early return が何本かある (埋め込みスナップショットの復元失敗など)。
    //   そこで外し忘れると、破棄済みの ctx / crashRing を指したハンドラが Run を抜けた後も
    //   居座る。RAII に任せて経路を数えないで済ませる — この guard は crashRing /
    //   crashPayload / ctx より**後**に宣言してあるので、必ずそれらより先に走る
    struct CrashHandlerScope {
        ~CrashHandlerScope() { UninstallCrashHandler(); }
    } crashHandlerScope;

    app.OnStart(ctx);
    // OnStart で積まれた構造変更 (SetParent 等) を最初の描画前に反映する
    scene.GetWorld().ApplyStructuralChanges();
    MYE_LOG_INFO("Engine loop started (fixed dt = %.4f s, assets = %s)",
                 kFixedDt, WideToUtf8(assetsRoot).c_str());

    // M51d: 前 tick の入力 (アクションの pressed/released 判定用)。tick 0 はゼロ値 (決定台帳 4)。
    // M52g: レーンごとに持つ。**常に kMaxPlayers 本**確保する — 実効レーン数で伸縮させると
    // スナップショット blob のレイアウトが起動オプション依存になる (SimSnapshot.cpp 参照)
    InputSnapshot prevTickInput[kMaxPlayers] = {};

    // ---- sim スナップショットの参照束 (M52d) ----
    // 撮影対象は record/verify がハッシュを撮っている範囲と同一 (決定台帳 1)。
    // --snapshot-stress と、後続サブ (タイムトラベル / クラッシュ / ロールバック) が共有する
    SimRefs simRefs;
    simRefs.scene = &scene;
    simRefs.particles = &particleSystem.Cpu();
    simRefs.xpbd = &xpbd; // M60'b: ハッシュ (SimSources) と対で撮る
    simRefs.acoustic = &acoustic; // M65a: 同上 (復元側が Invalidate も呼ぶ)
    simRefs.nav = &navSystem; // M82c: 同上 (dtCrowd・スロット表)
    simRefs.behaviorTree = &behaviorTreeSystem; // M85: 同上 (ブラックボード・ノードごとの状態)
    simRefs.compute = &computeService; // M91d: 同上 (State バッファ。Fx と C# 用は入れない)
    simRefs.tilemap = &tilemapSystem; // M94k: 同上 (セルの書き換え)
    simRefs.collision = &collisionSystem;
    simRefs.scripts = &scriptHost;
    simRefs.prevTickInput = prevTickInput;
    // M52e: 音の再生ハンドル採番も sim へ戻る値なのでリングに載せる (SimSnapshot.h 参照)
    simRefs.audioHandleSeq = &audioHandleSeq;
    simRefs.tickIndex = &ctx.tickIndex;

    // ---- タイムトラベルのリング (M52e) ----
    // 有効化はエディタ (Play/Stop) か CLI プローブが行う。ここでは器を持つだけ
    TimeTravel timeTravel;
    ctx.timeTravel = &timeTravel;
    ctx.feelPreview = &feelPreview;
    ctx.behaviorTree = &behaviorTreeSystem;
    if (config.timeTravelProbeTicks > 0 || config.whatIfProbeTicks > 0) {
        timeTravel.SetEnabled(true);
    }

    // ---- 入力レーン数の確定 (M52g) ----
    // 走行中は変えない。**検証時だけは .rep の playerCount が指定に勝つ** —
    // tick レコード長がファイル側で決まっているので、ここで食い違うと入力が
    // 1 レーンぶんずつずれて読まれる (無音で全 tick MISMATCH になる最悪の壊れ方)
    ctx.playerCount = 1;
    if (config.localPlayers > 1) {
        ctx.playerCount = (config.localPlayers >= static_cast<int>(kMaxPlayers))
            ? kMaxPlayers
            : static_cast<uint32_t>(config.localPlayers);
    }

    // ---- ネット対戦セッション (M52h、決定台帳 5) ----
    // ここでやることは 2 つだけ: 「同じものを走らせているか」を入口で照合することと、
    // 消費するレーン数を確定させること。以降、tick が何を消費するかは NetSession が
    // そろえた確定入力だけで決まる (= 2 台の .rep がバイト一致する根拠)
    NetSession net;
    InputSnapshot netLiveInput = {}; // フレーム頭のライブ入力 (自レーンぶん)
    // ---- 予測ロールバック (M52i) ----
    // netRb   … 投機記録 + 巻き戻し先スナップショットのリング
    // netInfo … 上位 (エディタの NetWindow / ABI v13 のスロット) へ見せる POD。
    //           **毎フレーム 1 回だけ EngineLoop が書く** (読み手は触らない)
    NetRollback netRb;
    bool netRollbackActive = false;
    bool netDesync = false;
    uint64_t netDesyncTick = 0;
    uint64_t netDesyncScan = 0; // 次に突き合わせる checkpoint tick (M52i)
    // ★接続できなかったときは **return せずにフレームループを 0 周で抜ける**。
    //   ここで早期 return すると下の Shutdown 群 (ジョブのワーカー join / CoreCLR /
    //   D3D) を素通りして、デストラクタ順で abort する = 「相手に断られた」だけなのに
    //   クラッシュハンドラがバンドルを吐く (実装中に実測: exit code 3 + crash\<stamp>\)。
    //   ネットは「繋がらない」が日常的に起きるレーンなので、そこを異常終了にしない
    bool netFailed = false;
    // ★--replay-verify はネットに勝つ。.rep には全レーンの入力が既に入っているので、
    //   そこへネット越しの入力を混ぜたら検証にならない
    const bool netWanted = config.netRole != 0 && config.replayVerifyPath.empty();
    // 専用サーバへ接続するクライアント (M81e) は P2P (host / join) と別の経路 (ClientSimRunner)。
    // netEnabled は P2P だけを指す。どちらも「ネット中」として共有する箇所は netEnabled || clientEnabled と書く
    // ★M93: オンラインのロビーから実行中に接続を始めると false → true になる (StartClient)。
    //   P2P (netEnabled) は起動時に決まったまま
    bool clientEnabled = netWanted && config.netRole == static_cast<int>(NetRole::Client);
    const bool netEnabled = netWanted && !clientEnabled;
    if (config.netRole != 0 && !config.replayVerifyPath.empty()) {
        MYE_LOG_WARN("[net] --replay-verify wins over the net session (the .rep already carries "
                     "every lane's input)");
    }
    // 自レーンの tick 入力。**「tick T の値は T と入力源だけで決まる」**ようにしてあるので、
    // 先出し (priming) でも通常 tick でも同じ関数で作れる。合成入力のときは
    // SynthLaneInput(T, 自レーン) なので、2 台合わせた列は
    // 「--local-players 2 --synth-input のローカル実行」と 1 バイトも変わらない
    // (net_verify.bat はそこまで含めて照合する)
    const auto NetLocalInput = [&](uint64_t targetTick) -> InputSnapshot {
        return config.synthInput ? SynthLaneInput(targetTick, net.LocalPlayerIndex())
                                 : netLiveInput;
    };
    if (netEnabled) {
        NetConfig ncfg;
        ncfg.role = static_cast<NetRole>(config.netRole);
        ncfg.port = static_cast<uint16_t>(config.netPort);
        ncfg.joinTarget = config.netJoinTarget;
        ncfg.playerCount = static_cast<uint32_t>(config.netPlayers);
        ncfg.inputDelay = static_cast<uint32_t>(config.netInputDelay);
        ncfg.lossPercent = static_cast<uint32_t>(config.netLossPercent);
        // ★M52 は 2 人 P2P に限定 (計画「見送り」)。3 人以上はメッシュ / リレー /
        //   NAT 越えが要るので、黙って動くふりをせずここで止める
        if (ncfg.playerCount != 2) {
            MYE_LOG_ERROR("[net] --net-players %u is not supported: this build does 2-player "
                          "peer-to-peer only", ncfg.playerCount);
            netFailed = true;
        }
        NetIdentity id;
        id.prov = runProvenance;
        id.playerCount = ncfg.playerCount;
        id.inputDelay = ncfg.inputDelay;
        id.configBits = BuildSessionConfigBits(config);
        // UI キャンバス (M70b)。**アスペクト比が違う 2 台は入口で弾く** —
        // sim (ヒットテスト / フォーカスナビ) が読むのはレーン 0 = ホスト側のキャンバスなので、
        // 参加側のアスペクトが違うと「見えている場所」と「押せる場所」が参加側だけズレる。
        // ★16:9 同士なら解像度が違っても通る (キャンバスが厳密に 1920x1080 で一致するため)
        {
            const uilayout::CanvasInfo c =
                uilayout::CanvasSize(swapChain.Width(), swapChain.Height());
            id.canvasW = static_cast<float>(c.w);
            id.canvasH = static_cast<float>(c.h);
            // M75b で欄を確保した 2 本 (照合は NetSession 側)。
            // 基準解像度は project_settings の実効値 (M75c)、計測表は起動時に読んだ表の FNV (M75d。
            // 表なし = 0 同士は一致扱い)
            id.referenceW = uilayout::DefaultCanvasDesc().referenceW;
            id.referenceH = uilayout::DefaultCanvasDesc().referenceH;
            id.fontMetricsHash = uitext::ActiveFontMetrics().Hash();
        }
        // 開始点のワールドハッシュ。**tick 末にハッシュを撮るのと同じ点** (OnStart +
        // ApplyStructuralChanges の直後) で撮る = 「同じシーンから始めたか」の機械照合
        id.startWorldHash = HashWorld(scene.GetWorld(),
                                      simRefs.HashSources());
        const bool ok = !netFailed && net.Start(ncfg, id, ctx.tickIndex)
            && net.WaitUntilReady([&window] { return window.PumpMessages(); });
        if (!ok) {
            MYE_LOG_ERROR("[net] could not establish the session - exiting");
            netFailed = true;
        }
        ctx.playerCount = ncfg.playerCount;
        // ---- 先出し (priming) ----
        // 入力遅延 N tick = 「tick T が消費するのは T-N フレームで確定した入力」。
        // 最初の N tick には対応する過去が無いので、ここで作って送っておく。
        // ★これをやらないと tick 0 の時点で自レーンが空 = 双方が永久に stall する
        for (uint32_t k = 0; k < ncfg.inputDelay && !netFailed; ++k) {
            const uint64_t target = ctx.tickIndex + k;
            net.SubmitLocalInput(target, NetLocalInput(target));
        }
        // ---- ロールバックのリング開始 (M52i) ----
        // ★撮影点は startWorldHash を撮ったのと**同じ点** (OnStart + 構造変更適用の直後)。
        //   ここが「tick startTick が走る前」の状態 = 最初の巻き戻し先になる
        if (!netFailed && config.netRollback) {
            netRollbackActive = netRb.Begin(simRefs, ctx.tickIndex, kNetMaxSpeculation);
        }
        if (!netFailed) {
            MYE_LOG_INFO("[net] lockstep ready: local lane %u of %u, input delay %u ticks, "
                         "rollback %s (max %u ticks ahead)",
                         net.LocalPlayerIndex(), ctx.playerCount, ncfg.inputDelay,
                         netRollbackActive ? "on" : "off", netRb.MaxSpeculation());
        }
        netInfo.active = true;
        netInfo.rollbackEnabled = netRollbackActive;
        netInfo.role = config.netRole;
        ctx.net = &netInfo;
        // 最初の checkpoint (開始 tick 以上で kNetHashCheckpoint の倍数)
        netDesyncScan = ((ctx.tickIndex + kNetHashCheckpoint - 1) / kNetHashCheckpoint)
            * kNetHashCheckpoint;
    }

    // ---- リプレイ記録/検証の準備 (spec 11.3) ----
    ReplayRecorder recorder;
    ReplayPlayer player;
    int exitCode = netFailed ? 1 : 0;
    // M81b: 記録者のセッション設定。role は記録者の役割にすぎず再生結果に効かない (--rep-diff も比べない)。
    // 起動時に決まる欄 (configBits / 基準解像度 / 計測表) は FillSessionConfigFromProject、
    // seed は記録開始時に埋める。締め切り / 再接続猶予はサーバ専用なので 0 のまま (M81d 以降)。
    // 検証中は .rep の値で上書きする (下の replayVerifyPath 節)
    SessionConfig sessionConfig = {};
    sessionConfig.role = static_cast<uint32_t>(config.netRole);
    sessionConfig.playerCount = ctx.playerCount;
    sessionConfig.inputDelay = netEnabled ? static_cast<uint32_t>(config.netInputDelay) : 0u;
    FillSessionConfigFromProject(sessionConfig, config);

    // ---- 反射プローブのベイカ (M56e、--probe-bake のときだけ実体を持つ) ----
    // 専用の RenderSystem を内側に抱えるので、使わない実行では確保もしない
    std::unique_ptr<ProbeBaker> probeBaker;
    bool probeBaked = false;
    // M56f: 焼き上がった束 (テクスチャの所有者)。renderSystem がここを指す
    ReflectionProbeArray probeArray;
    if (config.probeBake || config.probeBakeAll) {
        probeBaker = std::make_unique<ProbeBaker>();
        probeBaker->assetsRoot = ctx.assetsRoot; // 地形もキャプチャに写す
        memcpy(probeBaker->clearColor, config.clearColor, sizeof(probeBaker->clearColor));
    }
    uint64_t verifyStartTick = 0; // スナップショット復元後の tick (合否判定が「0 tick 照合」を弾くのに使う)
    if (!config.replayVerifyPath.empty()) {
        if (!player.Load(config.replayVerifyPath)) {
            return 1;
        }
        if (player.PlayerCount() != ctx.playerCount) {
            MYE_LOG_INFO("[replay] player lanes: %u (from the .rep; --local-players said %u)",
                         player.PlayerCount(), ctx.playerCount);
            ctx.playerCount = player.PlayerCount();
        }
        // M81b: システム入力を持つ記録 (flags.bit0) は tick ごとの置換でそれも流す。
        // 以後の CrashRing / 再録画にも同じ役割 (role) を引き継ぐ
        ctx.hasSystemInput = player.HasSystemInput();
        sessionConfig = player.Header().session;
        if (ctx.hasSystemInput) {
            // ライブのセッション中と同じ Net* の答え (HeadlessSim::VerifyReplay と同じ。spec D14)
            netInfo.connected = true;
            netInfo.playerCount = sessionConfig.playerCount;
        }
        if (!player.Snapshot().empty()) {
            // v4 の埋め込み初期状態 (M52d)。**シーンの中身に依存せず**記録開始時点へ丸ごと
            // 戻せるので、配布ビルドで落ちた .rep をどのシーンからでも再生できる (M52f が本命)。
            // RNG も prevTickInput も blob に入っているので個別復元は不要
            if (!RestoreSimSnapshot(simRefs, player.Snapshot().data(), player.Snapshot().size())) {
                MYE_LOG_ERROR("[replay] embedded snapshot could not be restored");
                return 1;
            }
            MYE_LOG_INFO("[replay] restored embedded snapshot (%zu bytes)",
                         player.Snapshot().size());
        } else {
            // 記録開始時の RNG 状態を復元して同一 tick 列を再現する (v3 以来の従来経路)
            scene.GetWorld().Rng().Restore(player.RngState(), player.RngInc());
        }
        verifyStartTick = ctx.tickIndex;
    } else if (!config.replayRecordPath.empty() && !netFailed && !clientEnabled
               && !(onlineWanted && (config.onlineAutoHost || !config.onlineAutoJoin.empty()))) {
        // (専用サーバのクライアントは、参加スナップショットの復元後に onSnapshotApplied が記録を始める)
        // 接続できなかったときは記録も始めない (0 tick の .rep を残すと、後で
        // 「録れているのに中身が無い」という別の謎になる)。
        // --rep-snapshot: 記録開始時点の sim 状態を .rep の先頭へ埋め込む。
        // ここは app.OnStart + ApplyStructuralChanges の直後 = 構造変更が空の撮影点
        std::vector<std::byte> startSnapshot;
        if (config.replayEmbedSnapshot && !CaptureSimSnapshot(simRefs, startSnapshot)) {
            MYE_LOG_ERROR("[replay] could not capture the embedded snapshot");
            return 1;
        }
        // 開始スナップショットの素性 (M81b)。blob を埋めるときだけ worldHash / blobHash を計算する
        // (埋めない記録で余計なハッシュを撮らない)
        sessionConfig.playerCount = ctx.playerCount;
        sessionConfig.seed = scene.GetWorld().Rng().State(); // 記録開始時点の RNG (rngState と同じ値)
        SimProvenance provenance = runProvenance;
        SnapshotMeta startMeta = {};
        startMeta.tick = ctx.tickIndex;
        startMeta.lastEventSeq = scene.Lanes().lastEventSeq;
        startMeta.config = sessionConfig;
        if (!startSnapshot.empty()) {
            startMeta.blobHash = HashBytes(startSnapshot.data(), startSnapshot.size());
            startMeta.worldHash = HashWorld(scene.GetWorld(), simRefs.HashSources());
            provenance.initialSnapshotHash = startMeta.blobHash;
        }
        startMeta.provenance = provenance;
        recorder.Start(config.replayRecordPath, scene.GetWorld().Rng().State(),
                       scene.GetWorld().Rng().Inc(), scene.GetWorld().AliveCount(),
                       ctx.playerCount, startSnapshot.data(), startSnapshot.size(), sessionConfig,
                       provenance, startMeta);
    }

    // ---- クラッシュ .rep のリングを起こす (M52f) ----
    // ★ここが「構造変更が空」の最初の撮影点で、かつ埋め込みスナップショットの復元
    //   (verify) より**後**。先に起こすと復元で tick 番号が飛んでリングが取り直しになる。
    // 記録/検証中も動かす — そこで落ちた .rep も同じ価値がある
    if (config.crashHandler) {
        // ★レコード長を決めるので Begin より前に (M52g)。ここから先 playerCount は動かない
        CrashRingConfig crashCfg = crashRing.Config();
        crashCfg.playerCount = ctx.playerCount;
        // M81b: システム入力を持つセッションは crash.rep にも持たせる (role で flags が決まる)
        sessionConfig.playerCount = ctx.playerCount;
        crashCfg.session = sessionConfig;
        crashCfg.hashInterval = static_cast<uint64_t>(
            (config.crashHashInterval > 0) ? config.crashHashInterval : 1);
        crashRing.Configure(crashCfg);
        crashRing.SetEnabled(true);
        crashRing.Begin(simRefs, ctx.tickIndex);
    }

    // ---- 決定的スクショ (M52c) ----
    // 「同じコマンドを 2 回叩いたら同じ PNG が出る」を成立させるモード。連番撮影
    // (--shot-every) は実時間で回したいライブ検証用なので対象外、--shot-realtime で明示解除。
    // ★frame 番号 == tick 番号になるので --shot-frame N は「N tick 目の絵」を指す
    const bool deterministicShot =
        config.IsCaptureRun() && config.screenshotEvery == 0 && !config.shotRealtime;
    if (deterministicShot) {
        MYE_LOG_INFO("[shot] deterministic capture: fixed dt + async texture drain "
                     "(frame index == tick index)");
    }

    // ★起動時ミキサー (.mixer.json) のバスグラフを**最初のフレームより前**に作っておく。
    //   ApplyMixer は「UI のドラッグ操作を 1 フレームに束ねる」ために再構築を保留するが、
    //   RegisterAssetLibraries が起動時に必ず 1 回呼ぶので、放っておくと**フレーム 0 の
    //   audioSystem.Update() で再構築が走り、その直前に audioSources.Update() が
    //   playOnAwake で鳴らした音を DestroyAllSourceVoices が全部殺す**。
    //   AudioSourceSystem は「voice が消えた = 鳴り終わった」と解釈して started を
    //   立てたままにするので、ループ音が二度と復活しない (M68a の hum が 2 tick で
    //   無音になって発覚。dt = 0 なのでフェードもメーターも進まない)
    audioSystem.Update(0.0f);

    // ---- メインループ (フェーズ構成は engine_spec.md 5.3 / ADR-005) ----
    double accumulator = 0.0;
    // 生マウスデルタとホイールの持ち越し (2026-09-15)。tick の回らないフレームで動かした分を
    // 次に回る tick へ渡し、1 フレームで複数本回っても最初の 1 本にだけ渡す (Input.h の解説)
    PointerDeltaCarry pointerCarry;
    bool running = !netFailed; // 接続失敗時は 1 フレームも回さずに通常の後始末へ落ちる
    // M36b 描画補間: 前 tick 末のワールド行列 (tick 頭に採取)。record/verify 中は不使用
    PrevWorldStore prevWorld;
    bool lastTickSimulated = false;

    // --snapshot-stress の作業領域と実測 (M52d)。撮り直し用にバッファを 2 本持つのは、
    // 「撮る → 戻す → 撮り直してバイト比較」で非対称な復元をその場で捕まえるため
    std::vector<std::byte> stressBlob;
    std::vector<std::byte> stressBlobAgain;
    uint64_t stressCount = 0;
    size_t stressBytes = 0;
    double stressCaptureMs = 0.0;
    double stressRestoreMs = 0.0;

    // ---- tick 本体へ渡す参照束 (M52d) ----
    // 中身はすべてこのスコープのローカルなので、ループ前に 1 回組んで使い回す
    // (契約は TickRunner.h の TickServices)
    // tick 本体が読む設定の写し。参加後の tick 番号で決まる検証用の poke だけを実行中に書き換える
    EngineConfig tickConfig = config;
    TickServices tickServices;
    tickServices.ctx = &ctx;
    tickServices.config = &tickConfig;
    tickServices.scene = &scene;
    tickServices.app = &app;
    tickServices.inputActions = &inputActions;
    tickServices.prevTickInput = prevTickInput;
    tickServices.scriptHost = &scriptHost;
    tickServices.managedHost = &managedHost;
    tickServices.computeAbi = &computeAbi;
    tickServices.computeService = &computeService;
    tickServices.animationSystem = &animationSystem;
    tickServices.animLibrary = &animLibrary;
    tickServices.controllerSystem = &controllerSystem;
    tickServices.controllerLibrary = &controllerLibrary;
    tickServices.skinningSystem = &skinningSystem;
    tickServices.partFollowSystem = &partFollowSystem;
    tickServices.twoBoneIkSystem = &twoBoneIkSystem;
    tickServices.effectSystem = &effectSystem;
    tickServices.physicsSystem = &physicsSystem;
    physicsSystem.AddStaticShapeSource(&tilemapSystem); // M94k: タイルの箱
    physicsSystem.AddStaticShapeSource(&spriteShapeColliders); // M94s: スプライトシェイプの辺の箱
    tickServices.fractureSystem = &fractureSystem; // M80g
    tickServices.shapeImpulses = &fractureShapeImpulses; // M80g
    tickServices.xpbd = &xpbd; // M60'b
    tickServices.acoustic = &acoustic; // M65a
    tickServices.agentSystem = &agentSystem; // M65f
    tickServices.navSystem = &navSystem; // M82b
    tickServices.gridNav = &gridNavSystem; // M94u
    tickServices.perception = &perceptionSystem; // M83
    tickServices.behaviorTree = &behaviorTreeSystem; // M85
    tickServices.tilemap = &tilemapSystem; // M94k
    tickServices.transformSystem = &transformSystem;
    tickServices.collisionSystem = &collisionSystem;
    tickServices.particleSystem = &particleSystem;
    tickServices.vfxRenderer = &vfxRenderer;
    tickServices.resources = &resources;
    tickServices.solidContacts = &solidContacts;
    tickServices.effectQueue = &effectQueue;
    tickServices.messageQueue = &messageQueue; // v33 (M93e)
    tickServices.messageBatch = &messageBatch;
    tickServices.debugLines = &debugLines;
    tickServices.debugDrawLog = debugDrawLog.is_open() ? &debugDrawLog : nullptr; // M93e
    tickServices.audioQueue = &audioQueue;
    tickServices.audioSystem = &audioSystem;
    tickServices.audioSources = &audioSources;
    tickServices.soundLibrary = &soundLibrary;
    tickServices.audioScriptRng = &audioScriptRng;
    tickServices.audioHandleSeq = &audioHandleSeq;
    tickServices.pendingScene = &pendingScene;
    tickServices.sceneLoadSerial = &sceneLoadSerial;
    tickServices.pendingSaveSlot = &pendingSaveSlot;
    tickServices.pendingLoadSlot = &pendingLoadSlot;
    tickServices.pendingLoadPersistSlot = &pendingLoadPersistSlot;
    tickServices.prefabLibrary = &prefabLibrary;
    tickServices.assetsRoot = &assetsRoot;
    tickServices.saveDir = &saveDir;
    tickServices.recorder = &recorder;
    tickServices.player = &player;
    tickServices.prevWorld = &prevWorld;
    tickServices.lastTickSimulated = &lastTickSimulated;
    tickServices.exitCode = &exitCode;
    // M52h: セッションが立った時点で C# レーンは最後まで止める。途中で on/off すると
    // 「片方だけ C# が動いた tick」が生まれて必ず割れるので、走行中は変えない
    tickServices.netLockstep = NetLockstepBoundary(netWanted ? config.netRole : 0);
    // ★ロールバック中は .rep の記録を EngineLoop が引き取る (M52i)。
    //   RunOneTick の中で記録すると**予測で走った tick までファイルに載る**ので、
    //   巻き戻して走り直した tick が二重に並んだ .rep になる。記録してよいのは
    //   「確定入力で走り、もう覆らない」と分かった tick だけ = 確定した瞬間に書く。
    //   ロールバック無しの素のロックステップ (M52h) は全 tick が最初から確定なので
    //   従来どおり RunOneTick の中で記録する (経路を増やさない)
    if (netRollbackActive || clientEnabled) {
        tickServices.recorder = nullptr; // クライアントも確定した tick だけを onCommitted が記録する
    }
    // 専用サーバのクライアントのライブ tick は、サーバと同じゲート (TickRunner.h の IsNetSessionGates) で回す。
    // HeadlessSim のセッション構成は ServerNetSelfTest が同じ関数で検査する
    if (clientEnabled) {
        const TickGates gates = GatesOf(tickServices);
        MYE_LOG_INFO("[net] tick gates: netLockstep=%d resim=%d recorder=%d player=%d", gates.netLockstep ? 1 : 0,
                     gates.resim ? 1 : 0, gates.hasRecorder ? 1 : 0, gates.hasPlayer ? 1 : 0);
        if (!IsNetSessionGates(gates)) {
            MYE_LOG_ERROR("[net] the client's tick gates differ from the server session's (see IsNetSessionGates)");
        }
    }

    // ---- 再シムの共通部 (M52e / M72d) ----
    // lane の記録入力で ctx.tickIndex から target まで、描画なし・出力抑止で RunOneTick を回す。
    // シーク / ゴースト焼き / (M72g) 乖離ダンプの 3 者が**同じ 1 本**を通る — 「抑止の
    // 付け忘れ」を 1 箇所に閉じ込めるため。ghost が非 null なら各 tick の後に採取する
    // (World を読むだけ。RunOneTick が返った時点の状態は tick 末ハッシュと同一)
    struct ResimResult {
        bool ok = true;
        uint64_t ticks = 0;
    };
    const auto RunResim = [&](uint32_t lane, uint64_t target, GhostTrack* ghost) {
        ResimResult r;
        const bool savedSimulate = ctx.simulateScripts;
        InputSnapshot savedInputs[kMaxPlayers] = {};
        for (uint32_t p = 0; p < kMaxPlayers; ++p) {
            savedInputs[p] = ctx.inputs[p];
        }
        audioSystem.SetSuspended(true); // 立ち上がりで全停止 = 捨てた未来の音を断つ
        tickServices.app = nullptr;      // エディタ更新は回さない
        tickServices.recorder = nullptr; // 記録も照合もしない
        tickServices.player = nullptr;
        tickServices.prevWorld = nullptr;
        tickServices.resim = true;
        while (ctx.tickIndex < target) {
            const TimeTravelEntry* e = timeTravel.EntryOn(lane, ctx.tickIndex);
            if (e == nullptr) {
                MYE_LOG_ERROR("[timetravel] missing input for tick %llu on lane %u",
                              static_cast<unsigned long long>(ctx.tickIndex), lane);
                r.ok = false;
                break;
            }
            for (uint32_t p = 0; p < kMaxPlayers; ++p) {
                ctx.inputs[p] = e->inputs[p];
            }
            // ★ポーズ中の tick も「進めない tick」として忠実になぞる —
            //   飛ばすと prevTickInput が食い違ってアクションの pressed/released が割れる
            ctx.simulateScripts = e->simulated;
            RunOneTick(tickServices);
            ++r.ticks;
            if (ghost != nullptr) {
                // 採取する tick 番号は「この状態で始まる tick」= 進めた後の tickIndex
                ghost->Sample(scene.GetWorld(), ctx.tickIndex, timeTravel.Config().ghostMaxBytes);
            }
        }
        tickServices.app = &app;
        tickServices.recorder = &recorder;
        tickServices.player = &player;
        tickServices.prevWorld = &prevWorld;
        tickServices.resim = false;
        ctx.simulateScripts = savedSimulate;
        for (uint32_t p = 0; p < kMaxPlayers; ++p) {
            ctx.inputs[p] = savedInputs[p];
        }
        audioSystem.SetSuspended(recorder.IsActive() || player.IsActive());
        // M36b の補間参照を捨てる: 過去へ飛んだ直後のフレームが「シーク前の行列」と
        // 混ざって 1 フレームだけ幽霊が出るのを防ぐ (Get() が null を返す = 補間しない)
        prevWorld.world.clear();
        prevWorld.generation.clear();
        return r;
    };
    // 非 sim レーンの後始末 (SimSnapshot.h、M52d 申し送り 6): スナップショットから戻した直後に
    // 呼ぶ。タイムトラベルは「未来の残像」を消したいので、トレイルと GPU パーティクルを落とす。
    // **CPU パーティクルの池は blob 側で戻っている**ので触ってはいけない。
    // M65d: 残光も落とす — **捨てた未来で照らした壁が残っていると「過去へ飛んだのに未来の
    // 地図が見えている」**になる。この後の再シムが記録入力で同じ波を立て直す
    const auto ResetNonSimLanesAfterRestore = [&]() {
        vfxRenderer.Reset();
        particleSystem.Gpu().Reset();
        acoustic.ResetVisual();
        renderSystem.ResetRenderHistory(); // LOD の段とパレットも別の時間のもの
    };

    // ---- タイムトラベルのシーク本体 (M52e) ----
    // 「target 以下の最寄りスナップショットへ Restore → 記録入力で target まで描画なし再シム」。
    // (契約は TickRunner.h の TickServices)
    // ★呼べるのは tick 境界だけ (構造変更が空)。フレーム頭から呼ぶので、直前フレームの
    //   ImGui が積んだ編集要求を先に捌いてから戻す (捌かないと破棄済み世界のコマンドが残る)
    // M72a: forceRestore = 現在地が target 以上でも必ずスナップショットから戻す。
    //   レーン切替の直後は「いまの世界」が別レーンの状態なので、前進シークの
    //   「現在地からそのまま再シム」では嘘の世界の続きを回してしまう
    const auto SeekTo = [&](uint64_t target, bool forceRestore = false) {
        SeekReport rep;
        rep.target = target;
        const double t0 = clock.Now();
        scene.GetWorld().ApplyStructuralChanges();
        // ★前進でも、現在地と target の間に編集点 (pinned スナップショット) があれば復元から
        //   行く (M73b で踏んだ): 編集点の手前から記録入力で再シムすると編集前の状態で分岐点を
        //   通過し、その先の記録 (編集後の世界で走った入力列) と噛み合わずに HASH MISMATCH に
        //   なる。Timeline の帯をドラッグすると簡単に踏む経路
        const bool crossesEdit = timeTravel.HasEditPointBetween(ctx.tickIndex, target);
        if (target < ctx.tickIndex || forceRestore || crossesEdit) {
            uint64_t snapTick = 0;
            const std::vector<std::byte>* blob = timeTravel.SnapshotAtOrBefore(target, snapTick);
            if (blob == nullptr
                || !RestoreSimSnapshot(simRefs, blob->data(), blob->size())) {
                // Nav 節の失敗だけは World が差し替わった後に false になる (SimSnapshot.h)。Failed のまま再シムへ進まない
                MYE_LOG_ERROR("[timetravel] no restorable snapshot at or before tick %llu",
                              static_cast<unsigned long long>(target));
                rep.outcome = SeekOutcome::Failed;
                rep.ms = (clock.Now() - t0) * 1000.0;
                timeTravel.ReportSeek(rep);
                return rep;
            }
            rep.fromSnapshot = snapTick;
            ResetNonSimLanesAfterRestore();
        } else {
            // 前進シークは現在地からそのまま再シムする (戻す必要が無い)。
            // 「T-K へ戻ってから記録入力で T まで進めると元の T と一致する」という
            // プローブの主検査はこの経路を通る
            rep.fromSnapshot = ctx.tickIndex;
        }
        // ---- 記録入力で target まで再シム (描画なし) ----
        const ResimResult rr = RunResim(TimeTravel::kLiveLane, target, nullptr);
        rep.resimTicks = rr.ticks;
        if (!rr.ok) {
            rep.outcome = SeekOutcome::Failed;
        }
        if (rep.outcome != SeekOutcome::Failed) {
            // ★シークは毎回**自己検証する**。戻して同じ入力で回した結果が記録と
            //   ビット一致しなければ、決定論の外 (C# レーン等) が混ざっている証拠
            rep.expectedHash = timeTravel.HashAtTick(target);
            rep.actualHash = HashWorld(scene.GetWorld(),
                                       simRefs.HashSources());
            rep.outcome = (rep.expectedHash == rep.actualHash) ? SeekOutcome::Ok
                                                              : SeekOutcome::HashMismatch;
        }
        rep.ms = (clock.Now() - t0) * 1000.0;
        timeTravel.ReportSeek(rep);
        MYE_LOG_INFO("[timetravel] seek to tick %llu from snapshot %llu (%llu ticks re-simulated, "
                     "%.2f ms) -> %s",
                     static_cast<unsigned long long>(rep.target),
                     static_cast<unsigned long long>(rep.fromSnapshot),
                     static_cast<unsigned long long>(rep.resimTicks), rep.ms,
                     rep.outcome == SeekOutcome::Ok
                         ? "hash OK"
                         : (rep.outcome == SeekOutcome::HashMismatch ? "HASH MISMATCH" : "FAILED"));
        return rep;
    };
    // ---- 分岐のゴーストを焼く (M72d) ----
    // ghostBaked が偽の分岐について、その分岐のスナップショットへ戻し、分岐の記録入力で
    // 終端 (または ghostMaxTicks) まで再シムしながら WorldMatrix を採取する。
    // ★終わったときライブの世界は分岐の状態になっている — 呼び出し側が必ず
    //   SeekTo(ctx.tickIndex, forceRestore) で戻すこと (フレーム頭でしか呼ばない理由)。
    //   第 2 のワールドを同時に回す案は採らなかった: TickServices の sim 側シングルトン
    //   (ScriptHost / Collision / Acoustic / XPBD / Particle …) は Init で Scene* を掴んでいて
    //   複製 = EngineLoop の初期化を丸ごと二重化する規模になる。1 回の再シムで済ませる
    const auto BakeGhosts = [&]() {
        std::vector<uint32_t> todo;
        for (const TimeTravelBranch& b : timeTravel.Branches()) {
            if (!b.ghostBaked) {
                todo.push_back(b.id);
            }
        }
        if (todo.empty()) {
            return false;
        }
        scene.GetWorld().ApplyStructuralChanges();
        for (uint32_t id : todo) {
            TimeTravelBranch* b = timeTravel.FindBranchMut(id);
            if (b == nullptr) {
                continue;
            }
            b->ghostBaked = true;
            const double t0 = clock.Now();
            const uint64_t fork = b->forkTick;
            uint64_t snapTick = 0;
            const std::vector<std::byte>* blob = timeTravel.SnapshotAtOrBeforeOn(id, fork, snapTick);
            if (blob == nullptr || !RestoreSimSnapshot(simRefs, blob->data(), blob->size())) {
                MYE_LOG_WARN("[timetravel] ghost of B%u: no restorable snapshot at or before %llu",
                             id, static_cast<unsigned long long>(fork));
                continue;
            }
            ResetNonSimLanesAfterRestore();
            // 分岐点までは観測なしで追いつく (親レーンの入力)
            ResimResult r = RunResim(id, fork, nullptr);
            if (!r.ok) {
                continue;
            }
            const uint64_t end = std::min(timeTravel.EndTickOn(id),
                                          fork + timeTravel.Config().ghostMaxTicks);
            // ★FindBranchMut を取り直す — RunResim の中でリングは動かないが、
            //   参照を跨いで持たない (Branches() の vector が伸びると無効になる型)
            b = timeTravel.FindBranchMut(id);
            b->ghost.Begin(fork);
            b->ghost.Sample(scene.GetWorld(), ctx.tickIndex, timeTravel.Config().ghostMaxBytes);
            r = RunResim(id, end, &b->ghost);
            b = timeTravel.FindBranchMut(id);
            const uint64_t actual = TimeTravel::HashOf(simRefs);
            const uint64_t expected = timeTravel.HashAtTickOn(id, ctx.tickIndex);
            b->ghost.endHash = actual;
            b->ghost.verified = r.ok && actual == expected;
            if (end < timeTravel.EndTickOn(id)) {
                b->ghost.truncated = true;
            }
            const double ms = (clock.Now() - t0) * 1000.0;
            MYE_LOG_INFO("[timetravel] ghost of B%u baked: ticks %llu-%llu (%llu re-simulated), "
                         "%zu entities (%zu moving), %zu keys, %zu KB, %.1f ms -> %s%s",
                         id, static_cast<unsigned long long>(fork),
                         static_cast<unsigned long long>(b->ghost.lastTick),
                         static_cast<unsigned long long>(r.ticks), b->ghost.entities.size(),
                         b->ghost.MovingCount(), b->ghost.keyCount, b->ghost.bytes / 1024, ms,
                         b->ghost.verified ? "hash OK" : "HASH MISMATCH",
                         b->ghost.truncated ? " (truncated by budget)" : "");
        }
        return true;
    };
    // ---- 2 レーンのフィールド差分 (M72g) ----
    // 両レーンを tick まで再シムして HashWorldDump し、DiffHashDumps に掛ける。
    // ★終わったらライブの現在 tick へ強制復元する (BakeGhosts と同じ規約)。
    //   --hash-diff (M52a) と同じフィールド差分を、ファイルを経由せず 2 レーンに対して撃つ
    const auto DiffAt = [&](uint32_t laneA, uint32_t laneB, uint64_t tick) {
        DiffReport rep;
        rep.laneA = laneA;
        rep.laneB = laneB;
        rep.tick = tick;
        const double t0 = clock.Now();
        const uint64_t liveTick = ctx.tickIndex;
        scene.GetWorld().ApplyStructuralChanges();
        HashDump dumps[2];
        const uint32_t lanes[2] = { laneA, laneB };
        bool ok = true;
        for (int i = 0; i < 2 && ok; ++i) {
            uint64_t snapTick = 0;
            const std::vector<std::byte>* blob =
                timeTravel.SnapshotAtOrBeforeOn(lanes[i], tick, snapTick);
            if (blob == nullptr || !RestoreSimSnapshot(simRefs, blob->data(), blob->size())) {
                MYE_LOG_ERROR("[timetravel] diff: no restorable snapshot at or before tick %llu on lane %u",
                              static_cast<unsigned long long>(tick), lanes[i]);
                ok = false;
                break;
            }
            ResetNonSimLanesAfterRestore();
            ok = RunResim(lanes[i], tick, nullptr).ok;
            if (ok) {
                HashWorldDump(scene.GetWorld(),
                              simRefs.HashSources(),
                              tick, dumps[i]);
            }
        }
        if (ok) {
            rep.diff = DiffHashDumps(dumps[0], dumps[1], 64, &rep.lines);
            rep.valid = true;
        }
        const SeekReport back = SeekTo(liveTick, /*forceRestore*/ true);
        rep.restoredOk = back.outcome == SeekOutcome::Ok;
        rep.ms = (clock.Now() - t0) * 1000.0;
        MYE_LOG_INFO("[timetravel] diff lane %u vs %u at tick %llu: %s, %llu field(s) differ, %.1f ms, "
                     "live %s",
                     laneA, laneB, static_cast<unsigned long long>(tick), rep.valid ? "ok" : "FAILED",
                     static_cast<unsigned long long>(rep.diff.valueDiffs), rep.ms,
                     rep.restoredOk ? "restored" : "NOT restored");
        timeTravel.ReportDiff(std::move(rep));
    };
    // ---- tick 末のワールドハッシュ (M52f 申し送り 6 の畳み込み) ----
    // クラッシュリング / タイムトラベル / ロールバックの 3 者が**同じ 1 個**を使う。
    // 消費者ごとに撮ると、複数 on のとき同じ tick でハッシュが複数回走る (約 0.2ms/回)
    uint64_t tickHashCount = 0;
    double tickHashMs = 0.0;
    const auto TickEndHash = [&]() -> uint64_t {
        const double begin = clock.Now();
        const uint64_t hash = HashWorld(
            scene.GetWorld(),
            simRefs.HashSources());
        tickHashMs += (clock.Now() - begin) * 1000.0;
        ++tickHashCount;
        return hash;
    };

    // ---- 予測ロールバック (M52i、決定台帳 2) ----
    // tick が消費する入力レーンを組む。**未着レーンは直近の確定値の繰り返しで埋める**。
    // 1 本でも埋めたら true (= 後で覆りうる投機 tick)
    const auto BuildNetInputs = [&](uint64_t tick, InputSnapshot* out) -> bool {
        bool predicted = false;
        for (uint32_t p = 0; p < ctx.playerCount; ++p) {
            if (const InputSnapshot* in = net.LaneInput(tick, p)) {
                out[p] = *in;
                continue;
            }
            const InputSnapshot* guess = net.PredictLane(tick, p);
            out[p] = (guess != nullptr) ? *guess : InputSnapshot{};
            predicted = true;
        }
        return predicted;
    };

    // from の**直前**まで巻き戻し、そこから現在 tick まで確定入力で走り直す。
    // (契約は TickRunner.h の TickServices)
    // ★タイムトラベルの SeekTo とまったく同じ形にしてあるのは、抑止する対象
    //   (出力レーン / C# / 記録) が「過去をなぞっている」という一点で完全に同じだから。
    // ★ここで net.SubmitLocalInput を呼んではいけない — 自レーンの値は tick ごとに
    //   ちょうど 1 回しか確定させない (M52h 申し送り 6)。再シムで撃ち直すと、相手が
    //   先に消費した値と食い違って本物の desync になる
    const auto NetResimFrom = [&](uint64_t from) -> uint64_t {
        const uint64_t resume = ctx.tickIndex;
        if (from >= resume) {
            return 0;
        }
        scene.GetWorld().ApplyStructuralChanges();
        // ★クラッシュ .rep の tick 列も一緒に巻き戻す。これをしないと再シムの
        //   OnTickBegin が「tick が飛んだ」と見て毎回撮り直し、ネット対戦中は
        //   リングが常に数 tick しか持たない = crash.rep も desync バンドルも
        //   再現に使えない .rep になる (実装中に実測: tickCount が 1 だった)
        crashRing.Rewind(from);
        const std::vector<std::byte>* blob = netRb.SnapshotBefore(from);
        if (blob == nullptr || !RestoreSimSnapshot(simRefs, blob->data(), blob->size())) {
            MYE_LOG_ERROR("[net] rollback: no restorable snapshot for tick %llu",
                          static_cast<unsigned long long>(from));
            return 0;
        }
        // ★非 sim レーン (トレイル / GPU パーティクル) は**あえて落とさない**。
        //   巻き戻し幅は最大 8 tick = 133ms で、残像より「毎ロールバックで全消し」の
        //   ちらつきの方が実害が大きい。タイムトラベル (任意の過去へ飛ぶ) とは
        //   ここだけ方針が違う — 見せ方は消費者の責務 (SimSnapshot.h)
        const bool savedSimulate = ctx.simulateScripts;
        InputSnapshot savedInputs[kMaxPlayers] = {};
        for (uint32_t p = 0; p < kMaxPlayers; ++p) {
            savedInputs[p] = ctx.inputs[p];
        }
        const SystemInputTick savedSystemInput = ctx.systemInput;
        IEngineApp* const savedApp = tickServices.app;
        PrevWorldStore* const savedPrev = tickServices.prevWorld;
        tickServices.app = nullptr;       // エディタ更新は回さない
        tickServices.prevWorld = nullptr; // 描画補間の採取も要らない
        tickServices.resim = true;
        audioSystem.SetSuspended(true); // 捨てた未来の音を断つ
        MYE_PROFILE_SCOPE("net.resim"); // M16: Profiler に再シムの行を出す
        for (uint64_t t = from; t < resume; ++t) {
            const NetSpecTick* e = netRb.Entry(t);
            const bool predicted = BuildNetInputs(t, ctx.inputs);
            // システム入力を持つ構成では、tick ごとに**その tick の記録値**へ差し替える。
            // 差し替えないと、復元後の lastEventSeq に対して古い値が別の tick で適用される
            if (ctx.hasSystemInput) {
                ctx.systemInput = (e != nullptr && e->hasSys) ? e->sys : SystemInputTick{};
            }
            // ポーズ tick も忠実になぞる (飛ばすと prevTickInput が食い違う)
            ctx.simulateScripts = (e != nullptr) ? e->simulated : savedSimulate;
            crashRing.OnTickBegin(t, ctx.inputs, ctx.playerCount,
                                  ctx.hasSystemInput ? &ctx.systemInput : nullptr);
            RunOneTick(tickServices);
            const uint64_t h = TickEndHash();
            crashRing.OnTickEnd(simRefs, t, h);
            netRb.OnTickEnd(simRefs, t, ctx.inputs, ctx.playerCount, h, predicted,
                            ctx.simulateScripts, ctx.hasSystemInput ? &ctx.systemInput : nullptr);
        }
        tickServices.app = savedApp;
        tickServices.prevWorld = savedPrev;
        tickServices.resim = false;
        ctx.simulateScripts = savedSimulate;
        for (uint32_t p = 0; p < kMaxPlayers; ++p) {
            ctx.inputs[p] = savedInputs[p];
        }
        ctx.systemInput = savedSystemInput;
        audioSystem.SetSuspended(recorder.IsActive() || player.IsActive());
        return resume - from;
    };

    // 確定した tick を .rep へ落とし、相手へ「ここまで確定した」と主張する。
    // ★.rep に載るのはここを通った tick だけ = **予測で走った tick は 1 本も載らない**。
    //   これが「ロールバック有りで録った .rep がロックステップのものとバイト一致する」
    //   ことの根拠で、net_verify.bat はそれを機械検証している
    const auto NetCommitConfirmed = [&]() {
        uint64_t confirmed = netRb.ConfirmedTick();
        uint64_t lastTick = 0;
        uint64_t lastHash = 0;
        bool any = false;
        while (confirmed < ctx.tickIndex && net.HasInputs(confirmed)) {
            const NetSpecTick* e = netRb.Entry(confirmed);
            if (e == nullptr || e->predicted) {
                break; // まだ覆りうる (次の Reconcile で片付く)
            }
            if (recorder.IsActive()) {
                recorder.RecordTick(e->inputs, ctx.playerCount, e->hashAfter);
                if (recorder.TickCount() >= static_cast<uint64_t>(config.replayTicks)) {
                    recorder.Finish();
                    ctx.requestExit = true;
                }
            }
            netRb.NoteCommitted(confirmed, e->hashAfter);
            // ★リングの保護下限を進めるのは**確定した tick まで**。投機 tick で進めると、
            //   後から届いた本物の入力が「消費済み」として捨てられ、予測が永久に
            //   直らないまま静かに走り続ける (実装中に最初に踏む罠)
            net.OnTickConsumed(confirmed);
            // 相手へ主張するのは checkpoint tick だけ (NetSession.h の kNetHashCheckpoint)
            if (confirmed % kNetHashCheckpoint == 0) {
                lastTick = confirmed;
                lastHash = e->hashAfter;
                any = true;
            }
            ++confirmed;
        }
        netRb.SetConfirmedTick(confirmed);
        if (any) {
            net.SetLocalConfirmed(lastTick, lastHash);
        }
    };

    // M16: 再シムの実時間の集計 (終了時に [net] resim 行で出す)
    double netResimTotalMs = 0.0;
    double netResimMaxMs = 0.0;
    double netResimMaxPerTickMs = 0.0;
    uint64_t netResimMaxDepth = 0;

    // フレーム頭に 1 回。届いた確定入力と投機記録を突き合わせ、外れていたら巻き戻す
    const auto NetReconcile = [&]() {
        if (!netRollbackActive || !net.Running()) {
            return;
        }
        uint64_t bad = ~0ull;
        for (uint64_t t = netRb.ConfirmedTick(); t < ctx.tickIndex; ++t) {
            if (!net.HasInputs(t)) {
                break; // まだ確定していない = ここから先は判定できない
            }
            const NetSpecTick* e = netRb.Entry(t);
            if (e == nullptr) {
                break; // リングから溢れた (投機上限があるので通常は起きない)
            }
            if (!e->predicted) {
                continue; // 最初から確定入力で走った tick
            }
            if (netRb.InputsMatch(t, net.InputsFor(t), ctx.playerCount)) {
                netRb.MarkConfirmed(t); // 予測が当たった = 巻き戻す理由が無い
                continue;
            }
            bad = t;
            break;
        }
        if (bad != ~0ull) {
            const uint64_t depth = ctx.tickIndex - bad;
            const double t0 = clock.Now();
            if (NetResimFrom(bad) == 0) {
                MYE_LOG_ERROR("[net] rollback failed at tick %llu - cannot continue",
                              static_cast<unsigned long long>(bad));
                exitCode = 1;
                ctx.requestExit = true;
                return;
            }
            netRb.NoteRollback(depth);
            // M16: 再シムの実時間 (1 フレームに収まるかの判断材料)
            const double resimMs = (clock.Now() - t0) * 1000.0;
            netResimTotalMs += resimMs;
            if (resimMs > netResimMaxMs) {
                netResimMaxMs = resimMs;
                netResimMaxDepth = depth;
            }
            const double perTick = resimMs / static_cast<double>(depth);
            if (perTick > netResimMaxPerTickMs) {
                netResimMaxPerTickMs = perTick;
            }
            MYE_LOG_TRACE("[net] rolled back %llu tick(s) to %llu (%.2f ms)",
                          static_cast<unsigned long long>(depth),
                          static_cast<unsigned long long>(bad),
                          (clock.Now() - t0) * 1000.0);
        }
        NetCommitConfirmed();
    };

    // ---- desync 検出 (M52i) ----
    // 相手が主張する確定 (tick, hash) と自分の確定ハッシュを突き合わせる。
    // ★突き合わせてよいのは**確定 tick だけ**。予測で走った tick のハッシュを比べると、
    //   正常に働いているロールバックが desync として誤検出される
    const auto NetCheckDesync = [&]() {
        if (!netEnabled || !net.Running() || netDesync) {
            return;
        }
        // 確定済みの checkpoint を**古い順に**突き合わせる。
        // ★「相手が最後に主張した 1 個」だけを見る作りにすると、比較する tick が
        //   到着タイミングで決まって 2 台が別々の tick を報告する (実測: 60 と 68)。
        //   古い順に舐めれば、どちらも「最初に食い違った checkpoint」に落ち着く
        uint64_t peerTick = 0;
        uint64_t peerHash = 0;
        uint64_t mine = 0;
        while (netDesyncScan < netRb.ConfirmedTick()) {
            if (!net.PeerHashFor(netDesyncScan, peerHash)) {
                uint64_t newestTick = 0;
                uint64_t newestHash = 0;
                // 主張そのものが落ちた (ロス) なら、相手はとうに先へ行っている。
                // ここで待ち続けると検出が永久に止まるので、諦めて次の checkpoint へ
                if (net.PeerConfirmed(newestTick, newestHash)
                    && newestTick > netDesyncScan + kNetHashCheckpoint * 4) {
                    netDesyncScan += kNetHashCheckpoint;
                    continue;
                }
                return; // まだ届いていないだけ
            }
            if (netRb.CommittedHash(netDesyncScan, mine) && mine != peerHash) {
                break; // 見つけた
            }
            netDesyncScan += kNetHashCheckpoint;
        }
        if (netDesyncScan >= netRb.ConfirmedTick()) {
            return; // 食い違いなし
        }
        peerTick = netDesyncScan;
        netDesync = true;
        netDesyncTick = peerTick;
        MYE_LOG_ERROR("[net] DESYNC at tick %llu: local %016llX / peer %016llX",
                      static_cast<unsigned long long>(peerTick),
                      static_cast<unsigned long long>(mine),
                      static_cast<unsigned long long>(peerHash));
        NetDesyncReport report;
        report.tick = peerTick;
        report.nowTick = ctx.tickIndex;
        report.localHash = mine;
        report.peerHash = peerHash;
        report.localPlayer = net.LocalPlayerIndex();
        report.role = config.netRole;
        HashDump dump;
        HashWorldDump(scene.GetWorld(),
                      simRefs.HashSources(), ctx.tickIndex, dump);
        std::wstring dir;
        const std::wstring crashRoot =
            config.projectRoot.empty() ? GetExecutableDir() : config.projectRoot;
        if (WriteNetDesyncBundle(crashRoot, report, crashRing, dump, dir)) {
            MYE_LOG_ERROR("[net]   bundle: %s", WideToUtf8(dir).c_str());
            MYE_LOG_ERROR("[net]   next: --rep-diff both local.rep, then --replay-verify "
                          "--hash-dump-tick %llu on each and --hash-diff (see desync.txt)",
                          static_cast<unsigned long long>(peerTick));
        }
        if (config.netHaltOnDesync) {
            // ★既定で止める。desync 後の世界は 2 台で別物であって「遊べているように
            //   見えるだけ」なので、黙って続けるのが一番たちが悪い
            exitCode = 4; // 4 = desync (1 = 通常の失敗 / 2 = 落とし損ね と区別する)
            ctx.requestExit = true;
        }
    };

    // ---- 専用サーバ構成のクライアント (M81e) ----
    // 経路は ClientSimRunner のフック (runTick / worldHash / liveInput / onCommitted / onSnapshotApplied) だけで
    // 繋ぐ。P2P の NetReconcile 系 lambda と同方式のものを 3 本目として書かない。tick 本体は同じ RunOneTick 1 本
    // (ApplyConfirmedInputs で確定入力を置換してから呼ぶ。verify / P2P と同じ置換の関数)。
    // ★ネット越しの値が sim へ入るのは、サーバが確定した NetConfirmedTick (レーン入力 + SystemInputTick) と
    //   スナップショットだけ。時刻 (実時間) は「いつ tick を回すか」を決めるのみ
    ClientSession clientSession;
    ClientSimRunner clientRunner;
    UdpSocket clientSocket;
    NetAddress clientServerAddr;
    Pcg32 clientLossRng;
    std::vector<uint8_t> clientRecvBuf(2048);
    uint8_t clientPendingChars = 0;     // このフレーム頭に写した文字数。自レーンの入力を確定させたら入力キューから捨てる
    uint64_t clientCommittedTotal = 0;  // .rep の区間をまたいだ確定 tick の累計 (--replay-ticks の判定)
    uint32_t clientRecordSegment = 0;   // 再同期のたびに .rep を切る (tick が連続しなくなるため)
    bool clientDone = false;            // --replay-ticks 到達 (Bye を送って終わる)
    bool clientDropped = false;         // --net-drop-after 到達 (Bye を送らずに終わる)
    bool clientLeft = false;            // ctx.netLeaveRequested (エディタの Stop): Bye を送って tick を止めた
    uint64_t clientNextSyncLogMs = 0;   // 次に時刻同期の状態をログへ出す時刻 (10 秒ごと。実時間の記録で sim には入らない)
    bool clientHasJoined = false;       // 最初の参加スナップショットを復元した
    uint64_t clientFirstTick = 0;       // その tick (--net-drop-after / --net-poke-after の起点)
    const auto ClientNowMs = [&clock]() -> uint64_t { return static_cast<uint64_t>(clock.Now() * 1000.0); };
    // 実行中に始めた接続 (M93) が、参加スナップショットを受け取る前に失敗したとき: sim はまだオフラインの
    // 世界のままなので、そのまま 1 人で遊べる状態へ戻す。参加後の失敗は世界がセッションのものなので戻さない
    const auto StopClientBeforeJoin = [&]() {
        clientSocket.Close();
        clientEnabled = false;
        ctx.hasSystemInput = false;
        ctx.net = nullptr;
        netInfo = NetRuntimeInfo{};
        MYE_LOG_WARN("[client] the connection was not established - back to the offline game");
    };
    const auto ClientRepPath = [&config](uint32_t segment) -> std::wstring {
        if (segment == 0) {
            return config.replayRecordPath;
        }
        const std::filesystem::path path(config.replayRecordPath);
        return (path.parent_path() / (path.stem().wstring() + L".rs" + std::to_wstring(segment)
                                      + path.extension().wstring())).wstring();
    };
    // 接続の開始。起動時の --net-connect と、実行中の要求 (オンラインのロビー、M93) の両方がここを通る。
    // fromCli = false のときはフレーム境界 (tick ループの直前) で呼ぶこと。失敗しても終了せずオフラインのまま戻る
    const auto StartClient = [&](const std::wstring& target, const std::string& playerSessionId, uint64_t playerId,
                                 uint32_t connectTimeoutMs, bool fromCli) -> bool {
        if (!fromCli) {
            // オフラインで走っていた sim を、参加スナップショットで丸ごと差し替える準備。
            // .rep は確定 tick だけを onCommitted / onSnapshotApplied が録る (起動時の経路と同じ)
            if (recorder.IsActive()) {
                MYE_LOG_WARN("[client] the offline recording stops here (the session is recorded from the join snapshot)");
                recorder.Finish();
            }
            tickServices.recorder = nullptr;
            clientDone = clientDropped = clientLeft = clientHasJoined = false;
            clientCommittedTotal = 0;
            clientFirstTick = 0;
            clientEnabled = true;
        }
        ctx.hasSystemInput = true; // 受け取る確定入力は SystemInputTick を持つ
        ctx.net = &netInfo;
        netInfo.active = true;
        netInfo.rollbackEnabled = true;
        netInfo.role = fromCli ? config.netRole : EngineConfig::kNetRoleClient;
        // C# レーンはセッション中ずっと止める (サーバと同じ。起動時の経路は tickServices の初期化で立てている)
        tickServices.netLockstep = NetLockstepBoundary(EngineConfig::kNetRoleClient);

        ClientSessionConfig ccfg;
        ccfg.provenance = runProvenance;
        SessionConfig fill = {};
        FillSessionConfigFromProject(fill, config);
        ccfg.configBits = fill.configBits;
        ccfg.referenceW = fill.referenceW;
        ccfg.referenceH = fill.referenceH;
        ccfg.fontMetricsHash = fill.fontMetricsHash;
        ccfg.playerSessionId = playerSessionId;
        ccfg.playerId = playerId;
        ccfg.allowGameMismatch = config.allowGameMismatch;
        if (connectTimeoutMs > 0) {
            ccfg.connectTimeoutMs = connectTimeoutMs;
        }

        clientSocket.Close(); // 前回の試行のソケット (開いていなければ何もしない)
        const bool clientOk = ResolveEndpoint(target, clientServerAddr) && clientSocket.Open(0);
        if (!clientOk) {
            MYE_LOG_ERROR("[client] could not open a socket to %s", WideToUtf8(target).c_str());
        }
        // ロス注入の乱数は sim の RNG と完全に別のストリーム (ハッシュにも .rep にも影響しない)
        clientLossRng.Seed(static_cast<uint64_t>(clientSocket.LocalPort()) * 0x9E3779B9ull + 1, 4);

        ClientSimHooks hooks;
        hooks.runTick = [&](const InputSnapshot* lanes, uint32_t pc, const SystemInputTick& sys,
                            bool resim) -> uint64_t {
            ctx.playerCount = pc; // サーバの SessionConfig.playerCount (Welcome)。走行中は変わらない
            ApplyConfirmedInputs(ctx, lanes, &sys);
            IEngineApp* const savedApp = tickServices.app;
            PrevWorldStore* const savedPrev = tickServices.prevWorld;
            if (resim) {
                tickServices.app = nullptr;       // エディタ更新は回さない
                tickServices.prevWorld = nullptr; // 描画補間の採取も要らない
                tickServices.resim = true;
                audioSystem.SetSuspended(true); // 捨てた未来の音を断つ
            }
            RunOneTick(tickServices);
            if (resim) {
                tickServices.app = savedApp;
                tickServices.prevWorld = savedPrev;
                tickServices.resim = false;
                audioSystem.SetSuspended(recorder.IsActive() || player.IsActive());
            }
            return TickEndHash();
        };
        hooks.worldHash = [&]() -> uint64_t { return TickEndHash(); };
        hooks.liveInput = [&](uint64_t tick) -> InputSnapshot {
            if (config.synthInput) {
                return SynthLaneInput(tick, clientSession.Lane());
            }
            // ライブ入力は 1 tick ぶんだけ渡す (P2P の自レーンと同じ規則): 文字とマウス量を渡したら捨てる。
            // 次の target へ同じ量を送ると相手側で 2 回打たれる / 回る
            InputSnapshot in = netLiveInput;
            for (uint16_t& c : netLiveInput.chars) {
                c = 0;
            }
            netLiveInput.charCount = 0;
            PointerDeltaCarry::ClearAfterTick(netLiveInput);
            if (clientPendingChars > 0) {
                input.ConsumeChars(clientPendingChars);
                clientPendingChars = 0;
            }
            return in;
        };
        hooks.onCommitted = [&](uint64_t, const NetConfirmedTick& confirmed, uint64_t hashAfter) {
            if (!recorder.IsActive()) {
                return;
            }
            recorder.RecordTick(confirmed.inputs, ctx.playerCount, hashAfter, &confirmed.sys);
            ++clientCommittedTotal;
            if (config.replayTicks > 0 && clientCommittedTotal >= static_cast<uint64_t>(config.replayTicks)) {
                recorder.Finish();
                clientDone = true;
            }
        };
        // 参加 / 再同期のスナップショットを復元した直後 (まだ 1 tick も回していない): ここが .rep と
        // クラッシュリングの開始点。レーン数はサーバの SessionConfig が決める
        hooks.onSnapshotApplied = [&](const SnapshotMeta& meta, const std::vector<std::byte>& blob) {
            const uint32_t pc = clientSession.PlayerCount();
            ctx.playerCount = pc;
            SessionConfig joined = meta.config;
            joined.role = static_cast<uint32_t>(SessionRole::Client);
            joined.playerCount = pc;
            sessionConfig = joined;
            CrashRingConfig crashCfg = crashRing.Config();
            crashCfg.playerCount = pc;
            crashCfg.session = joined;
            crashRing.Configure(crashCfg); // 次の crashRing.Begin (ClientSimRunner が直後に呼ぶ) から効く
            MYE_LOG_INFO("[client] joined: lane=%u playerId=%llu snapshot tick=%llu (%zu bytes, %u lane(s))",
                         clientSession.Lane(), static_cast<unsigned long long>(clientSession.PlayerId()),
                         static_cast<unsigned long long>(meta.tick), blob.size(), pc);
            if (!clientHasJoined) {
                clientHasJoined = true;
                clientFirstTick = meta.tick;
                if (config.netPokeAfterTicks >= 0) {
                    tickConfig.netPokeTick = static_cast<int64_t>(meta.tick) + config.netPokeAfterTicks;
                    MYE_LOG_WARN("[client] --net-poke-after %lld: the sim will be corrupted on purpose at tick %lld",
                                 static_cast<long long>(config.netPokeAfterTicks),
                                 static_cast<long long>(tickConfig.netPokeTick));
                }
            }
            if (config.replayRecordPath.empty()) {
                return;
            }
            if (recorder.IsActive()) {
                recorder.Finish(); // 再同期: 前の区間はここまで
            }
            SimProvenance prov = meta.provenance;
            prov.initialSnapshotHash = meta.blobHash;
            SnapshotMeta start = meta;
            start.config = joined;
            start.provenance = prov;
            // rngState / rngInc は blob の World RNG と同じ値 (復元直後 = まだ tick を回していない)
            recorder.Start(ClientRepPath(clientRecordSegment++), scene.GetWorld().Rng().State(),
                           scene.GetWorld().Rng().Inc(), scene.GetWorld().AliveCount(), pc, blob.data(),
                           blob.size(), joined, prov, start);
        };
        ClientSimRunnerConfig rcfg;
        rcfg.maxSpeculation = kNetMaxSpeculationClient;
        rcfg.crashRing = &crashRing;
        rcfg.crashRoot = config.projectRoot.empty() ? GetExecutableDir() : config.projectRoot;
        // desync は診断バンドルを出して再同期する (spec 4.1.7)。P2P の --net-no-halt-on-desync は対象外
        rcfg.haltOnDesync = false;

        if (clientOk) {
            clientSession.Start(
                ccfg,
                [&](const void* data, size_t size) {
                    NetPacketHeader h;
                    const bool isBye = NetParseHeader(static_cast<const uint8_t*>(data), size, h)
                        && h.type == static_cast<uint16_t>(NetMsg::Bye);
                    if (!isBye && config.netLossPercent > 0
                        && (clientLossRng.NextU32() % 100u) < static_cast<uint32_t>(config.netLossPercent)) {
                        return; // 故意の欠落 (検証用)。再送で埋まる
                    }
                    clientSocket.Send(clientServerAddr, data, size);
                },
                ClientNowMs());
            clientRunner.Attach(&clientSession, simRefs, hooks, rcfg);
            MYE_LOG_INFO("[client] connecting to %s (player session id \"%s\"%s)",
                         WideToUtf8(target).c_str(), ccfg.playerSessionId.c_str(),
                         ccfg.playerId != 0 ? ", reconnecting" : "");
            if (!fromCli) {
                const TickGates gates = GatesOf(tickServices);
                if (!IsNetSessionGates(gates)) {
                    MYE_LOG_ERROR("[net] the client's tick gates differ from the server session's (see IsNetSessionGates)");
                }
            }
            return true;
        }
        if (fromCli) {
            exitCode = 1;
            running = false;
        } else {
            StopClientBeforeJoin();
        }
        return false;
    };
    if (clientEnabled) {
        StartClient(config.netJoinTarget, WideToUtf8(config.netPlayerSessionId), config.netPlayerId, 0, true);
    }

    // ---- オンライン (M93): ロビー → ホストの Server.exe / P2P 中継 → StartClient ----
    // サービスは出力レーンで回す (SDK の時間と受信順は、ClientSession のパケットとしてしか sim 側へ渡らない)
    std::unique_ptr<IOnlineService> online;
    OnlineSession onlineSession;
    bool clientFromOnline = false; // いまのクライアントはロビーから始めた (失敗しても終了せず、ロビーへ戻す)
    bool onlineAutoDone = false;   // --online-host / --online-join を 1 回だけ実行した
    bool onlinePttDown = false;    // このフレームの「押している間だけ送る」キー (フレーム頭の生入力)
    if (onlineWanted) {
        online = config.createOnlineService(onlineSettings.backend);
        if (online && !online->Init(onlineSettings)) {
            MYE_LOG_WARN("[online] %s could not start: %s (playing offline)", OnlineBackendName(onlineSettings.backend),
                         online->LastError());
        }
        HostServerLaunch launch;
        launch.serverExe = DefaultServerExePath();
        launch.projectRoot = config.projectRoot;
        launch.sceneArgs = config.onlineServerSceneArgs;
        launch.logPath = (config.projectRoot.empty() ? GetExecutableDir() : config.projectRoot)
            + L"\\cache\\logs\\online_host_server.log";
        launch.maxPlayers = kOnlineMaxMembers;
        launch.inputDelay = config.netInputDelay;
        launch.synthInput = config.synthInput;
        launch.useJobs = config.useJobs;
        launch.useSimCache = config.useSimCache;
        launch.useCookCache = config.useCookCache;
        launch.computeForceCpu = config.computeForceCpu;
        onlineSession.Attach(online.get(), launch, onlineSettings);
        ctx.online = &onlineSession; // Runtime のロビー窓 (OnImGui) が読む
    }
    // ロビーから始めたセッションの終わり。参加前ならオフラインの世界へ戻し、参加後は世界を止める
    // (世界はもうセッションのものなので、1 人用として続けると他の人の分が宙に浮く)
    const auto EndOnlineClient = [&](const std::string& reason) {
        if (recorder.IsActive()) {
            recorder.Finish();
        }
        if (clientHasJoined) {
            clientLeft = true;
            MYE_LOG_WARN("[client] the online session ended (%s): the world stops here", reason.c_str());
        } else {
            StopClientBeforeJoin();
        }
        clientFromOnline = false;
        onlineSession.NotifySessionEnded(reason.c_str(), clientLeft);
    };
    // ソケットに溜まったパケットをセッションへ渡す。ClientFrame と、復旧中のネット専用スレッド (RecoveryNetPump) で共有する
    const auto ClientReceive = [&]() {
        NetAddress from;
        for (int i = 0; i < 512; ++i) {
            const int n = clientSocket.Recv(clientRecvBuf.data(), clientRecvBuf.size(), from);
            if (n <= 0) {
                break;
            }
            if (from == clientServerAddr) {
                clientSession.OnPacket(clientRecvBuf.data(), static_cast<size_t>(n), ClientNowMs());
            }
        }
    };
    // 1 フレームに 1 回: 受信 → セッション駆動 → tick (ClientSimRunner::Update が Poll も呼ぶ) → 終了条件
    const auto ClientFrame = [&]() {
        if (!clientEnabled || clientDone || clientDropped || clientLeft || !running) {
            return;
        }
        if (ctx.netLeaveRequested) {
            // エディタの Stop: Bye でセッションを抜け (サーバはレーンを予約にして Leave を記録する)、tick を止める。
            // プロセスは終えない (エディタの窓は残る)
            clientLeft = true;
            clientSession.Close(ClientNowMs());
            if (recorder.IsActive()) {
                recorder.Finish();
            }
            MYE_LOG_INFO("[client] left the session (Stop in the editor): Bye sent, the sim stops ticking");
            return;
        }
        ClientReceive();
        clientRunner.Update(ClientNowMs());
        if (clientSession.Running() && clientSession.MarginValid() && ClientNowMs() >= clientNextSyncLogMs) {
            // 定常状態で到着余裕が目標に収束しているかを実プロセスのログで確かめる (server_verify / 手動確認用)
            clientNextSyncLogMs = ClientNowMs() + 10000;
            MYE_LOG_INFO("[client] time sync: arrival margin %.1f ms (target %.1f, sigma %.1f), rtt %.1f ms, speed x%.4f, "
                         "%llu tick(s) run, %llu catch-up",
                         clientSession.MarginMs(), clientSession.TargetMarginMs(), clientSession.SigmaMs(),
                         clientSession.RttMs(),
                         clientSession.SpeedFactor(),
                         static_cast<unsigned long long>(clientRunner.Stats().ticksRun),
                         static_cast<unsigned long long>(clientRunner.Stats().catchUpTicks));
        }
        if (clientSession.State() == ClientState::Failed) {
            if (clientSession.RejectReason() != NetReject::None) {
                MYE_LOG_ERROR("[client] the server refused the connection: %s", clientSession.FailReason().c_str());
            }
            if (clientFromOnline) {
                EndOnlineClient(clientSession.FailReason());
                return;
            }
            exitCode = 1;
            ctx.requestExit = true;
        } else if (clientRunner.Failed()) {
            if (clientFromOnline) {
                EndOnlineClient("the client could not continue (see the log)");
                return;
            }
            exitCode = 1;
            ctx.requestExit = true;
        } else if (clientRunner.Halted()) {
            exitCode = 4;
            ctx.requestExit = true;
        } else if (clientDone) {
            ctx.requestExit = true;
        } else if (config.netDropAfterTicks >= 0 && clientHasJoined && clientSession.Running()
                   && clientRunner.TickIndex() >= clientFirstTick + static_cast<uint64_t>(config.netDropAfterTicks)) {
            MYE_LOG_WARN("[client] --net-drop-after %lld reached (tick %llu): dropping the connection without a Bye",
                         static_cast<long long>(config.netDropAfterTicks),
                         static_cast<unsigned long long>(clientRunner.TickIndex()));
            clientDropped = true;
            if (recorder.IsActive()) {
                recorder.Finish();
            }
            ctx.requestExit = true;
        }
    };

    // --timetravel-selftest の進行状態 (M52e)。各段は「その確認待ち」
    enum class TtStage {
        Running,   // 走行中 (N tick 走ったらシーク往復を検査してスクラブを出す)
        ScrubHold, // スクラブ静止: tick が止まり、記録済みの未来が残っている
        Branch,    // 再開後: 捨てた未来が分岐 B1 として残っている
        Hold,      // ホールド静止 (M73a)
        Step,      // ステップ: 正確に 1 tick 走って再ホールド (M73a)
        Done,
    };
    TtStage ttProbeStage = TtStage::Running;
    int ttProbeFails = 0;
    int ttProbeFramesLeft = 0;
    uint64_t ttScrubTarget = 0;
    uint64_t ttPreScrubEnd = 0;
    uint64_t ttHoldTick = 0;
    // --whatif-selftest の進行状態 (M72b)。上から実行順。N = wiProbeTick、F = wiForkTick。
    // ★値は並び順ではなく識別子 (Ghost は後から Branched と Collapse の間に挟んだ)。ログにも出さない
    enum class WiStage {
        Run = 0,               // N tick 走ったら F = N-100 へ戻す
        ScrubAtFork = 1,       // スクラブ静止 → 再開 (= Fork)
        Branched = 2,          // 元の未来が分岐 B1 として残っている
        Ghost = 20,            // 分岐のゴーストが焼けている (M72d)
        Collapse = 3,          // 同じ入力で N まで → B1 は畳まれる
        EditAtFork = 4,        // もう一度 F へ → 世界を編集して再開
        Diverged = 5,          // 分岐点で乖離 / 戻っても編集が残る
        RunEdited = 6,         // N まで走る (乖離した run)
        SwitchBack = 7,        // 元の分岐へ切り替え → 元の N と一致
        Grafted = 8,           // そこから 30 tick 続けて、継ぎ足したレーンでもシークが通る
        OverrideHold = 40,     // 入力の上書き (M72f): N へ戻ってアクションを押し続ける
        OverrideBranch = 41,   // 上書きで離れた未来が N の分岐になる
        OverrideDiverged = 42, // 押している間に乖離し、範囲の外は元の入力に戻る
        FieldDiff = 43,        // フィールド差分 (M72g): 最初に乖離した tick で 2 レーンを比べる
        Done = 9,
    };
    WiStage wiStage = WiStage::Run;
    int wiFails = 0;
    int wiFramesLeft = 0;
    uint64_t wiProbeTick = 0; // N: プローブを始めた tick
    uint64_t wiForkTick = 0;  // F: 戻って分岐させる tick (N-100)
    uint64_t wiOrigEnd = 0;
    uint64_t wiOrigHashN = 0;
    uint64_t wiEditedHash = 0;
    uint32_t wiBranch = 0;
    uint8_t wiOverrideVk = 0;
    uint64_t wiDiffTick = 0;

    // ---- デバイス消失からの復旧 (M88) ----
    // 状態は Running / Lost の 2 つ (Recovering はフレーム頭の RecoverDevice 呼び出し中)。
    // 検出はフレーム末、復旧は次フレーム頭 (PumpMessages の直後 = ホットリロードと同じセーフポイント)
    bool deviceLost = false;
    DeviceFatalInfo lostInfo;
    DeviceLostLimiter lostLimiter;
    size_t simulatedLostNext = 0; // config.simulateDeviceLostFrames のうち次に発火させるもの
    bool simulatedLostAfterJoinFired = false;
    // 全 GPU 所有者を終了順に手放し、新デバイスで起動順に作り直す。成功したら true。
    // 失敗したら fail に理由を入れて false を返す (呼び出し側が致命停止へ進む)。
    // ★sim (ECS・RNG・物理・スクリプト) には触れない。CPU 側のデータを持つ所有者は GPU 側だけを手放す
    const auto RecoverDevice = [&](DeviceFatalInfo& fail) -> bool {
        const double tStart = clock.Now();
        const uint64_t hashBefore = HashWorld(scene.GetWorld(), simRefs.HashSources());
        MYE_LOG_INFO("[device] recovery started (frame %llu)",
                     static_cast<unsigned long long>(ctx.frameIndex));

        app.OnDeviceLost(ctx);
        // 焼き済みプローブは GPU テクスチャだけなので捨てて、復旧後に同じ入力から焼き直す
        // (ディスクへの書き戻しはしない)。--probe-bake-all で焼いていたときだけ再ベイクする
        const bool reBakeProbes = !probeArray.probes.empty();
        renderSystem.reflectionProbes = nullptr;
        probeArray.Clear();
        if (probeBaker) {
            probeBaker->ReleaseGpu();
        }
        computeAbi.ReleaseGpu();
        computeService.ReleaseGpu();
        vfxRenderer.Shutdown();
        uiRenderer.Shutdown();
        particleSystem.ReleaseGpu();
        renderSystem.ReleaseGpu();
        deferredPath.Shutdown();
        forwardPath.Shutdown();
        resources.ReleaseGpu();
        shaderManager.ReleaseGpu();
        imgui.ReleaseDevice();
        swapChain.Shutdown();
        if (config.simulateDeviceLostStale && lostInfo.simulated) {
            device.HoldChildForTest();
        }

        if (config.simulateDeviceRecoveryDelayMs > 0) {
            // 検証専用: 復旧の所要を延ばしてネットのタイムアウトを確実に越えさせる (描画側の実時間だけで sim に影響しない)
            Sleep(static_cast<DWORD>(config.simulateDeviceRecoveryDelayMs));
        }
        const double tRelease = clock.Now();
        const DeviceRecycleResult recycled = RecycleDevice(device);
        if (recycled.status == DeviceRecycleStatus::StaleDeviceRefs) {
            fail.failure = DeviceFatalInfo::Failure::StaleDeviceRefs;
            fail.staleDeviceRefs = recycled.staleRefs;
            return false;
        }
        if (recycled.status == DeviceRecycleStatus::RecreateFailed) {
            fail.failure = DeviceFatalInfo::Failure::RecreateFailed;
            fail.recreateAttempts = recycled.attempts;
            return false;
        }

        const double tShader = clock.Now();
        const double deviceMs = (tShader - tRelease) * 1000.0;
        const bool rebuilt =
            swapChain.Init(device, window.Hwnd(), window.Width(), window.Height())
            && (!imguiEnabled || imgui.RecreateDevice(device));
        const int shadersFailed = rebuilt ? shaderManager.RecreateAll(device) : 0;
        const double shaderMs = (clock.Now() - tShader) * 1000.0;
        MYE_LOG_INFO("[device] shaders recreated in %.1f ms (%d failed)", shaderMs, shadersFailed);
        if (rebuilt) {
            // 作れなかったアセットは個別にログへ出る (白 / 描画欠けで続行する)
            const double tAssets = clock.Now();
            const int assetsFailed = resources.RecreateGpu(device);
            MYE_LOG_INFO("[device] assets recreated in %.1f ms (%d failed)",
                         (clock.Now() - tAssets) * 1000.0, assetsFailed);
        }
        const bool rebuiltAll = rebuilt && forwardPath.Init(device, shaderManager)
            && deferredPath.Init(device, shaderManager);
        if (rebuiltAll) {
            // 失敗しても継続する (UI / VFX / 粒子が出ないだけ) — 起動時と同じ扱い
            uiRenderer.Init(device, shaderManager, assetsRoot, config.fontEmbedded);
            vfxRenderer.Init(device, shaderManager, &uiRenderer);
            particleSystem.RecreateGpu(device, shaderManager);
            const int computeFailed = computeAbi.RecreateGpu(device.Device());
            if (computeFailed > 0) {
                MYE_LOG_ERROR("[device] %d compute buffer(s) could not be recreated", computeFailed);
            }
            computeService.RecreateGpu(); // Fx は次の GPU 実行で CPU ミラーから作り直す
            if (reBakeProbes && probeBaker
                && probeBaker->BakeAll(scene.GetWorld(), device, forwardPath, shaderManager,
                                       resources, probeArray)) {
                renderSystem.reflectionProbes = &probeArray.set;
            }
            app.OnDeviceRestored(ctx);
        } else {
            fail.failure = DeviceFatalInfo::Failure::RebuildFailed;
            return false;
        }

        const uint64_t hashAfter = HashWorld(scene.GetWorld(), simRefs.HashSources());
        if (hashBefore != hashAfter) {
            MYE_LOG_ERROR("[device] world hash changed across recovery (before=%016llX after=%016llX)",
                          static_cast<unsigned long long>(hashBefore),
                          static_cast<unsigned long long>(hashAfter));
        }
        MYE_LOG_INFO("[device] device recovered in %.1f ms (device %.1f ms, shaders %.1f ms; %d attempt(s), "
                     "world hash %016llX unchanged=%d)",
                     (clock.Now() - tStart) * 1000.0, deviceMs, shaderMs, recycled.attempts,
                     static_cast<unsigned long long>(hashAfter), hashBefore == hashAfter ? 1 : 0);
        return true;
    };

    while (running) {
        // ---- フェーズ 1: 時間更新 / 入力取得 ----
        if (!window.PumpMessages()) {
            break;
        }
        if (deviceLost) {
            // ---- 復旧 (Lost → Recovering → Running / Fatal) ----
            // 復旧に失敗 / 打ち切りなら以降 D3D を呼ばずに致命停止する
            deviceLost = false;
            DeviceFatalInfo fail = lostInfo;
            bool recovered = false;
            if (config.simulateDeviceLostFatal && lostInfo.simulated) {
                fail.failure = DeviceFatalInfo::Failure::SimulatedFatal;
            } else if (!lostLimiter.RecordLoss(clock.Now())) {
                fail.failure = DeviceFatalInfo::Failure::LostTooOften;
            } else {
                // セッションが生きているクライアントだけ、復旧の間ネット送受信を別スレッドで回して切断を避ける。
                // pump のスコープ = ソケットとセッションの所有権をスレッドへ預ける期間 (復旧の成否によらず出口で join)
                std::optional<RecoveryNetPump> netPump;
                if (clientEnabled && clientSocket.IsOpen() && !clientDone && !clientDropped && !clientLeft) {
                    netPump.emplace([&]() {
                        ClientReceive();
                        clientSession.Poll(ClientNowMs());
                    });
                    MYE_LOG_INFO("[device] client network pump started for the recovery");
                }
                recovered = RecoverDevice(fail);
                netPump.reset();
            }
            if (!recovered) {
                MYE_LOG_ERROR("[device] cannot continue; stopping");
                app.OnDeviceFatal(ctx, fail);
                exitCode = kExitCodeDeviceLost;
                running = false;
                continue;
            }
        }
        if (window.ConsumeResize()) {
            swapChain.Resize(window.Width(), window.Height());
        }
        double dt = clock.BeginFrame();
        if (dt > kMaxFrameDt) {
            dt = kMaxFrameDt;
        }
        const bool ttProbeRunning = config.timeTravelProbeTicks > 0 && ttProbeStage != TtStage::Done;
        const bool wiProbeRunning = config.whatIfProbeTicks > 0 && wiStage != WiStage::Done;
        if (deterministicShot || ttProbeRunning || wiProbeRunning) {
            // M52c: accumulator は毎フレームちょうど kFixedDt 増えて 1 tick 消費し 0 に戻る
            // (同じ double を足して引くので誤差ゼロ) = フレームと tick が 1:1 で固定される。
            // M52e のプローブも同じ扱い — 実時間で回すと 400 tick に 6.7 秒かかる
            dt = kFixedDt;
        }
        // ---- 入力レーンの確定 (M52g) ----
        // レーン 0 = キーボード + マウス + パッド 0、レーン n>0 = パッド n (Input.h の規約)。
        // playerCount を超えるレーンには一度も書かない = 恒常ゼロ値
        // ★ネット中はローカルのデバイスを 1 レーンぶんしか読まない。レーン n>0 は
        //   相手の端末が持っている = XInput スロット n を撃つ意味が無い (M52g 申し送り 4 の
        //   「未接続スロットへの XInputGetState は重い」がそのまま効く)
        // M75b: このフレームで写した文字の数。tick が 1 本回ったらこの数だけキューから捨てる
        // (Input::ConsumeChars の解説。フレーム頭で消費すると tick の回らないフレームで文字が消える)
        uint8_t liveCharsPending = 0;
        {
            // ---- ゲーム面 (M70b → M75b) ----
            // **実解像度が sim へ入る唯一の口**。ここで記録した面の寸法とゲーム面 px のマウスが
            // .rep に載るので、再生は窓の大きさに依らず一致する (Input.h の InputSnapshot 解説)。
            // キャンバスへの換算は sim 側の uilayout::CanvasOfInput が行う。
            // 基準はバックバッファ = Runtime のゲーム画面そのもの。エディタのゲーム UI は
            // GameView RT に描かれるので、**描画側のキャンバスは GameViewWindow が
            // 自分の RT から別に解く** — sim 側は下の RebaseSurfaceToArea で、面とマウスを
            // Game ビューの画像 (GameMouseArea) に取り直して同じ土俵に揃える
            InputSurface surface;
            surface.w = static_cast<int32_t>(swapChain.Width());
            surface.h = static_cast<int32_t>(swapChain.Height());
            const uint32_t captureLanes = (netEnabled || clientEnabled) ? 1u : ctx.playerCount;
            for (uint32_t p = 0; p < captureLanes; ++p) {
                ctx.inputs[p] = input.CaptureSnapshot(p, surface);
            }
            if (online) {
                // ボイスの「押している間だけ送る」(M93)。ここで読むのは表示レーンの値で、tick へは渡さない
                onlinePttDown = ctx.inputs[0].KeyDown(static_cast<uint8_t>(onlineSession.PushToTalkKey()));
            }
            // 前のフレームで tick が回らず読まれなかったマウス量を足す (PointerDeltaCarry)。
            // ★画面外のホイールを捨てる下の Mask より前 = 持ち越した分にも同じ規則が効く
            pointerCarry.AddTo(ctx.inputs[0]);
            // ---- ゲームの画面の外のクリックを捨てる (2026-09-14) ----
            // エディタのマウス座標はエディタ全体のクライアント px なので、そのままだと停止ボタンや
            // インスペクタのクリックがゲームの「画面クリック」になる (Esc で放したカーソルを
            // 停止ボタンのクリックでゲームが掴み直し、ボタンが押せなくなった)。
            // ★写した直後 = .rep の記録と verify / synth の置換より前なので決定論は崩れない
            {
                InputRect gameArea;
                if (app.GameMouseArea(gameArea)) {
                    Input::MaskMouseOutside(ctx.inputs[0], gameArea);
                    // ゲーム面を Game ビューの画像に取り直す: sim の UI ヒットテストが画像の上の位置で判定する
                    Input::RebaseSurfaceToArea(ctx.inputs[0], gameArea);
                }
            }
            liveCharsPending = ctx.inputs[0].charCount;
            if (deterministicShot) {
                // ---- 撮影モードの決定化 (M68c / M70c、dt 固定と同じ趣旨) ----
                // **生デバイス由来の**マウスのデルタ・位置・ボタンを中立化する。デルタは視点の yaw に、
                // 位置とボタンは UI の hovered / pressed に効くので、机のマウスで golden が割れる。キーボードは触らない。
                // ★合成入力 (--synth-input) と .rep の記録入力はここより**後**でレーンごと置換されるので影響しない。
                //   位置は 0,0 (左上の正当な座標) ではなく、どのキャンバス座標も指さない値へ倒す
                ctx.inputs[0].mouseDeltaX = 0;
                ctx.inputs[0].mouseDeltaY = 0;
                ctx.inputs[0].mouseX = kShotMouseX;
                ctx.inputs[0].mouseY = kShotMouseY;
                ctx.inputs[0].mouseSurfX = static_cast<float>(kShotMouseX);
                ctx.inputs[0].mouseSurfY = static_cast<float>(kShotMouseY);
                ctx.inputs[0].mouseButtons = 0;
            }
            if (netEnabled) {
                // ★ライブ入力は tick ループへ入る前に退避する。ループ内で ctx.inputs は
                //   ネットの確定入力で丸ごと上書きされるので、そこから自レーンを読むと
                //   「相手から返ってきた自分の入力」を送り直す循環になる
                netLiveInput = ctx.inputs[0];
                net.Poll();
            } else if (clientEnabled) {
                netLiveInput = ctx.inputs[0]; // 同じ理由 (ClientSimRunner の liveInput が読む)
                clientPendingChars = liveCharsPending;
            }
        }
        logging::SetCurrentFrame(ctx.frameIndex);
        prof::BeginFrame();

        // ---- フェーズ 2: ホットリロード適用セーフポイント ----
        prof::SetMemTag(prof::MemTag::Asset);
        const double tReload = clock.Now();
        reloadHub.Update();
        dllReloader.Update();
        resources.textures.PollAsyncLoads(); // M23: 非同期デコード完了分を GPU 公開 (セーフポイント)
        if (deterministicShot) {
            // M52c: 「間に合ったテクスチャだけが写る」を潰す。撮影経路だけの追加待ちなので
            // 通常のフレームレートには一切影響しない
            resources.textures.WaitForAsyncLoads();
        }
        FrameTimings timings;
        timings.reloadMs = static_cast<float>((clock.Now() - tReload) * 1000.0);
        prof::SetMemTag(prof::MemTag::Tick);
        const double tTicks = clock.Now();

        // ---- 固定 tick: フェーズ 3(Script) / 4(Systems) / 5(Late) / 7(構造変更) ----
        accumulator += dt;
        int ticks = 0;
        const bool verifying = player.IsActive();
        // --replay-fast (バッチ記録の早回し): verify と同じく実時間と切り離して回す。
        // ★replayTicks > 0 を条件に含める — 無いと「終わりの無い記録」が全速で回り続ける。
        //   ネットは対象外 (相手の実時間と歩調を合わせる必要があり、早回しの意味が無い)
        const bool fastRecording = config.replayFast && recorder.IsActive() && !netEnabled
            && !clientEnabled && config.replayTicks > 0;
        // ---- オーディオのゲート (M45): 記録/検証中はサスペンドする。
        // drain だけでなく **オーディオ更新フレーム全体** を止めるのが要点 — 検証中は
        // 1 フレームで最大 64 tick 回るので、ゲートが drain だけだと 3D 計算 (M45e) や
        // playOnAwake がその頻度で走ってしまう。サスペンドの立ち上がりで一度だけ全停止し、
        // サスペンド中も voice 回収 (Update) は動き続ける (止めるとスロットが枯れる) ----
        audioSystem.SetSuspended(recorder.IsActive() || verifying);

        // ---- クラッシュバンドルへ添える元シーンのパス (M52f) ----
        // ハンドラ内で std::wstring を触らない (再確保済みの領域を掴む事故) ために、
        // 毎フレーム固定バッファへ写しておく。LoadScene で変わりうるので毎フレーム
        {
            const std::wstring& src = scene.SourcePath();
            const size_t n = src.size() < 519 ? src.size() : 519;
            std::memcpy(crashPayload.sceneSource, src.c_str(), n * sizeof(wchar_t));
            crashPayload.sceneSource[n] = L'\0';
        }

        // ---- Play セッションの開始 (エディタの Play、EngineContext::simSessionResetRequested) ----
        // ★下のタイムトラベルの Begin より前: リングは戻した後の tick 番号から撮り始める。
        //   クラッシュリングは tick 列が飛んだのを見て次の tick 末に撮り直す (CrashRing::OnTickBegin)。
        // 記録 / 検証 / ネット / システム入力の構成では触らない — tick 列が .rep や相手との契約になっている
        if (ctx.simSessionResetRequested) {
            ctx.simSessionResetRequested = false;
            if (!recorder.IsActive() && !verifying && !netEnabled && !clientEnabled && !ctx.hasSystemInput) {
                ResetSimCarryState(tickServices);
                MYE_LOG_INFO("[play] sim session reset (tick %llu -> 0)",
                             static_cast<unsigned long long>(ctx.tickIndex));
                ctx.tickIndex = 0;
            }
        }

        // ---- タイムトラベル (M52e): リングの開始とシーク要求を tick 境界で捌く ----
        // ★どちらもフレーム頭 (= 前フレームの tick が終わった直後) でしか行わない。
        //   ImGui の途中で世界を差し替えると、その後のウィンドウが破棄済み EntityID を掴む
        // 記録/検証中は .rep がタイムラインの役なので、リングは起こさない
        // (起こすと 1 枚撮って entry が 1 つも積まれない空リングが残る)
        // ★ネット中はタイムラインを起こさない (M52i)。相手の居る tick 列を勝手に
        //   巻き戻しても相手はついてこないので、スクラブは原理的に成立しない。
        //   同じ tick 境界を 2 種類の巻き戻し (シークとロールバック) が奪い合う状態も
        //   作らずに済む — この排他は「機能の削り」ではなく意味論の帰結
        // M81d: システム入力 (hasSystemInput) を持つ構成でも起こさない — リングの再シムは
        // tick ごとの SystemInputTick を持たないので、シークすると lanes が食い違う。
        // サーバ/クライアント構成のタイムトラベルは M81 の範囲外
        if (timeTravel.BeginPending() && !recorder.IsActive() && !verifying && !netEnabled
            && !ctx.hasSystemInput) {
            scene.GetWorld().ApplyStructuralChanges(); // 撮影点の前提 (構造変更が空)
            timeTravel.Begin(simRefs, ctx.tickIndex);
        }
        // ---- 分岐のゴースト (M72d) ----
        // Fork (tick ループの頭) や切替で生まれた分岐は、次のフレーム頭で焼く。
        // 焼いた後の世界は分岐の状態なので、必ずライブの現在 tick へ強制復元で戻す
        if (timeTravel.Enabled() && !recorder.IsActive() && !verifying && timeTravel.HasUnbakedGhost()) {
            // ★戻り先は焼く**前**のライブ tick。焼き終わりの ctx.tickIndex は分岐の終端
            const uint64_t liveTick = ctx.tickIndex;
            if (BakeGhosts()) {
                SeekTo(liveTick, /*forceRestore*/ true);
            }
        }
        // ---- 分岐レーンの切替 (M72a) ----
        // 純データ操作でレーンを差し替えてから、必ずスナップショットから戻す
        if (timeTravel.HasPendingSwitch()) {
            const uint32_t branchId = timeTravel.PendingSwitch();
            timeTravel.ClearPendingSwitch();
            uint64_t target = 0;
            scene.GetWorld().ApplyStructuralChanges();
            if (timeTravel.SwitchToBranch(branchId, ctx.tickIndex, target)) {
                SeekTo(target, /*forceRestore*/ true);
            }
        }
        if (timeTravel.HasPendingSeek()) {
            const uint64_t target = timeTravel.PendingSeek();
            timeTravel.ClearPendingSeek();
            SeekTo(target);
        }
        // ---- フィールド差分 (M72g) ----
        if (timeTravel.HasPendingDiff()) {
            const uint32_t a = timeTravel.PendingDiffLaneA();
            const uint32_t b = timeTravel.PendingDiffLaneB();
            const uint64_t t = timeTravel.PendingDiffTick();
            timeTravel.ClearPendingDiff();
            DiffAt(a, b, t);
        }
        // スクラブ中は tick を 1 本も進めない。
        // ★ここを止めないと、シーク直後のポーズ tick が「分岐」としてリングの未来を
        //   消してしまい、行ったり来たりのスクラブが成立しない (実装中に踏んだ罠)。
        //   ポーズ tick は sim を進めないが prevTickInput と tickIndex は動かすので、
        //   「ポーズしているから無害」ではない
        const bool scrubbing = timeTravel.Scrubbing();
        if (scrubbing) {
            accumulator = 0.0; // 再開時に溜まった分が一気に流れないように
            // M75b: 止まっている間に打った文字も溜めない (再開した瞬間に古い文字がゲームへ入る)
            if (liveCharsPending > 0) {
                input.ConsumeChars(liveCharsPending);
                liveCharsPending = 0;
            }
        }
        // タイムトラベルのリングが「このフレームの tick を載せる」条件 (M52e/M72a)。
        // 記録/検証中は .rep がその役なので載せない
        const bool ttLive = timeTravel.Enabled() && !recorder.IsActive() && !verifying;
        // 検証モード (と --replay-fast の記録) は実時間と切り離して最速で回す (spec 11.3)
        const int maxTicksThisFrame = (verifying || fastRecording) ? 64 : kMaxTicksPerFrame;
        // ---- 遅延ロックステップのゲート (M52h) ----
        // ★全 peer の tick 入力がそろうまで **1 tick も進めない**。ここが「揃った入力で
        //   回る」の全部で、これ以上の同期機構は要らない (予測して先へ進むのは M52i)。
        //   届いていなければ数 ms だけ受信を回して待つ — フレームの見た目を滑らかに
        //   するためだけの待ちで、sim には一切影響しない
        bool netStalled = false;
        const auto NetReady = [&](uint64_t tick) {
            if (!netEnabled || !net.Running()) {
                return true;
            }
            if (netRollbackActive && tick >= netRb.ConfirmedTick()
                && tick - netRb.ConfirmedTick() >= netRb.MaxSpeculation()) {
                const double t0 = clock.Now();
                const bool got = net.WaitForInputs(netRb.ConfirmedTick(), kNetStallWaitMs);
                net.NoteStall((clock.Now() - t0) * 1000.0);
                netStalled = !got;
                return false; // 確定Tickの更新は次のNetReconcile後に再評価する
            }
            if (net.HasInputs(tick)) {
                return true;
            }
            // ---- 予測ロールバック (M52i) ----
            // ★そろっていなくても**待たずに**進む。ここで数 ms 待ってから予測すると
            //   「遅延が小さいときだけ滑らか」という中途半端な挙動になり、
            //   ロールバックが本当に効いているのかも分からなくなる。
            //   上限まで先行したら、そこから先は M52h と同じく待つ
            if (netRollbackActive && (tick < netRb.ConfirmedTick()
                || tick - netRb.ConfirmedTick() < netRb.MaxSpeculation())) {
                return true;
            }
            const double t0 = clock.Now();
            const bool got = net.WaitForInputs(tick, kNetStallWaitMs);
            net.NoteStall((clock.Now() - t0) * 1000.0);
            netStalled = !got;
            return got;
        };
        // ---- 突き合わせ (M52i) ----
        // ★tick ループへ入る**直前**に置く。フレーム頭 (ImGui の直後) だと、前フレームの
        //   エディタ操作が積んだ構造変更を巻き込んだ状態で世界を差し替えることになる。
        //   ここはホットリロードのセーフポイントも通過済みで、確実に tick 境界
        NetReconcile();
        NetCheckDesync();
        if (online && onlineSession.TakeLeaveRequest()) {
            // 窓の「退出」: 自分のクライアントに Bye を送らせ、中継へ流してからロビーを抜ける
            if (clientEnabled && clientFromOnline) {
                clientSession.Close(ClientNowMs());
                if (recorder.IsActive()) {
                    recorder.Finish();
                }
                if (clientHasJoined) {
                    clientLeft = true; // 世界はセッションのもの。止めて、1 人で遊ぶには再起動
                } else {
                    StopClientBeforeJoin();
                }
                clientFromOnline = false;
                onlineSession.Update();
                online->Tick();
            }
            onlineSession.Leave();
        }
        if (online) {
            onlineSession.Update(); // 中継の受信側 (P2P → 自分のクライアントのソケット) を tick の前に流す
            OnlineConnectRequest onlineReq;
            if (!clientEnabled && onlineSession.TakeConnectRequest(onlineReq)) {
                clientFromOnline = true;
                if (!StartClient(onlineReq.target, onlineReq.playerSessionId, 0, onlineReq.connectTimeoutMs, false)) {
                    clientFromOnline = false;
                    onlineSession.NotifySessionEnded("could not open the client socket", false);
                }
            }
        }
        if (clientEnabled) {
            ClientFrame();
            accumulator = 0.0; // tick を回すのは ClientSimRunner (自前の accumulator)。ここに溜めない
        }
        // ★Scrubbing() は毎イテレーション読み直す (M73a): ステップ予算を使い切った tick の末で
        //   Hold が立ち、同じフレームの残り accumulator ぶんを走らせずに抜けるため
        while (!clientEnabled && !timeTravel.Scrubbing() && ticks < maxTicksThisFrame
               && (verifying ? player.HasTick(ctx.tickIndex)
                             : ((fastRecording || accumulator >= kFixedDt)
                                && NetReady(ctx.tickIndex)))) {
            // M52i: この tick が未確定レーンを予測で埋めて走ったか (tick 末の投機記録へ)
            bool netTickPredicted = false;
            // ---- 分岐点 (M72a) ----
            // 記録済みの未来があれば、走らせる**前**に分岐へ移す (捨てない)。ポーズ中に
            // Inspector が世界を触っていれば、編集後の状態を撮り直す。どちらでもない
            // 通常の tick では NeedsBoundaryCheck が偽なので、ハッシュは余分に撮らない
            if (ttLive && timeTravel.NeedsBoundaryCheck(ctx.tickIndex)) {
                scene.GetWorld().ApplyStructuralChanges(); // 撮影点の前提 (構造変更が空)
                const uint32_t forked = timeTravel.Fork(simRefs, ctx.tickIndex);
                (void)forked; // M72d: 分岐のゴーストを焼く
            }
            if (verifying) {
                // フェーズ 1 の入力をレーンごと置換する。M81b: システム入力もレーン入力と
                // 同じ場所・同じ時点で置換する (HeadlessSim の verify と同じ関数)
                ApplyReplayInputs(ctx, player);
            } else if (netEnabled && net.Running()) {
                // ネットの確定入力で全レーンを置換する。**verify の置換と同じ場所**に
                // 置いてあるので、この tick が消費した列がそのまま .rep に載る
                // (= 2 台の .rep のバイト一致が「同じ tick 列を回した」証明になる)。
                // ★合成入力より先に見る: ネット中の合成入力は既に相手側のレーンにも
                //   載っていて、ここで上書きすると自分の値で相手のレーンを潰す
                if (netRollbackActive) {
                    // M52i: 未着レーンは予測で埋める (そろっていれば確定値がそのまま入る)
                    netTickPredicted = BuildNetInputs(ctx.tickIndex, ctx.inputs);
                } else {
                    ApplyConfirmedInputs(ctx, net.InputsFor(ctx.tickIndex), nullptr);
                }
            } else if (config.synthInput) {
                // 合成入力 (M52g、--synth-input)。**verify の置換と同じ場所**に置くのが要点 —
                // ここで入れた値がそのまま .rep へ記録され、検証では上の分岐で記録値として
                // 戻ってくる。つまり「合成入力で録った .rep」は普通の .rep と区別なく再生でき、
                // 検証側に --synth-input を渡す必要も無い
                for (uint32_t p = 0; p < ctx.playerCount; ++p) {
                    ctx.inputs[p] = SynthLaneInput(ctx.tickIndex, p);
                }
            }
            // ---- UI の入力台本 (M75f、--ui-demo-input) ----
            // 合成入力と同じ段 (verify / ネットの置換を受けない tick) でレーン 0 のマウスとキーを置く =
            // .rep に載り、検証側では上の置換で記録値として戻ってくる (検証側に渡す必要は無い)
            if (config.uiDemoInput && !verifying && !(netEnabled && net.Running())) {
                UiDemoScriptInput(ctx.tickIndex, ctx.inputs[0]);
            }
            // ---- 入力の上書き (M72f) ----
            // ライブ / 合成の**後**に OR / 置換するので、OnTickEnd がそのままリングに載せる =
            // 後からシークしても同じビットが再現する。verify / net では触らない
            if (ttLive && !netEnabled) {
                timeTravel.Overrides().Apply(ctx.tickIndex, ctx.inputs, ctx.playerCount);
            }
            // ---- 固定 tick 本体 (M52d、決定台帳 2) ----
            // (契約は TickRunner.h の TickServices)
            // ここでの仕事は「この tick が消費する入力を確定させて呼ぶ」だけ
            const uint64_t ranTick = ctx.tickIndex;
            // ---- 自レーンの未来入力を確定させる (M52h) ----
            // ★tick t を回す**直前**に t + delay を送る。ここに置くことで
            //   「1 tick につきちょうど 1 回」が構造的に保証される — フレーム頭に置くと
            //   tick が回らないフレームで同じ target を違う値で送り直してしまい、
            //   相手が先に消費した値と食い違って即 desync する
            if (netEnabled && net.Running()) {
                const uint64_t target = ranTick + net.InputDelay();
                net.SubmitLocalInput(target, NetLocalInput(target));
                // M75b: 文字は 1 tick ぶんだけ送る。同じフレームで次の tick の target を
                // 確定させるときに同じ文字をもう一度送ると、相手側で 2 回打たれる
                for (uint16_t& c : netLiveInput.chars) {
                    c = 0;
                }
                netLiveInput.charCount = 0;
                // マウス量も同じ (PointerDeltaCarry)。次の target へ同じ量を送ると相手側で 2 回回る
                PointerDeltaCarry::ClearAfterTick(netLiveInput);
            }
                    // ★クラッシュ .rep へは tick に**入る前**に入力を載せる (M52f)。
            //   落ちるのは RunOneTick の中なので、tick 末に載せる作りだと
            //   「まさに落ちた tick」が .rep に残らず、再生してもその tick へ入れない
            crashRing.OnTickBegin(ranTick, ctx.inputs, ctx.playerCount,
                                  ctx.hasSystemInput ? &ctx.systemInput : nullptr);
            if (crashTestKind != CrashTestKind::None
                && ranTick == static_cast<uint64_t>(config.crashTestTick)) {
                MYE_LOG_ERROR("[crash] --crash-test %s: crashing on purpose at tick %llu",
                              CrashTestKindName(crashTestKind),
                              static_cast<unsigned long long>(ranTick));
                TriggerTestCrash(crashTestKind);
                // ★ここへ戻ってきたら「落とすつもりが落ちなかった」= 検出器自身の故障。
                //   黙って走り続けると bat が無限に待つ (実装中に踏んだ: Debug CRT の
                //   不正パラメータがアサートダイアログで止まっていた)
                MYE_LOG_ERROR("[crash] --crash-test %s did NOT crash - the handler was not "
                              "exercised (this is a bug in the trigger)",
                              CrashTestKindName(crashTestKind));
                exitCode = 2;
                ctx.requestExit = true;
            }
            RunOneTick(tickServices);
            // M94: プレビュー表の経過 (描画専用)。sim の tick が進んだときだけ進める (編集中は止まる)
            if (ctx.simulateScripts) {
                feelPreview.Advance();
            } else if (feelPreview.HasHashableState()) {
                feelPreview.Clear(); // Stop 後に古いプレビューを残さない
            }
            // ---- tick 末ハッシュは 1 回だけ (M52i、M52f 申し送り 6) ----
            // クラッシュリング / ロールバック / タイムトラベルの 3 者が同じ 1 個を使う。
            // 撮る点は「構造変更が空 = .rep が記録するのと同じ点」
            const bool ttRing = timeTravel.Enabled() && !recorder.IsActive() && !verifying;
            // 録画/検証は .rep の全 tick 照合が契約なので間引かない。CrashRing 単独の
            // 通常プレイだけが hashInterval の checkpoint へ縮退する。
            const bool replayHash = recorder.IsActive() || verifying;
            const bool needTickHash = crashRing.NeedsHashAfterTick(ranTick) || netEnabled || ttRing
                || replayHash;
            const uint64_t tickHash = needTickHash ? TickEndHash() : 0;
            if (crashRing.Enabled()) {
                // checkpoint のハッシュ、または他機能のために撮った共有ハッシュを記録する。
                // それ以外は 0 = 照合なし。入力はハッシュと無関係に全 tick 残る。
                crashRing.OnTickEnd(simRefs, ranTick, tickHash);
            }
            if (netEnabled && net.Running()) {
                if (netRollbackActive) {
                    // 投機記録 + 「次 tick が走る前」のスナップショット (M52i)。
                    // ★ここでは .rep へ書かない / 相手へハッシュを主張しない —
                    //   この tick はまだ覆りうる。確定は NetCommitConfirmed の仕事
                    netRb.OnTickEnd(simRefs, ranTick, ctx.inputs, ctx.playerCount, tickHash,
                                    netTickPredicted, ctx.simulateScripts,
                                    ctx.hasSystemInput ? &ctx.systemInput : nullptr);
                    if (!netRb.Active()) {
                        MYE_LOG_ERROR("[net] rollback ring failed at tick %llu - exiting",
                                      static_cast<unsigned long long>(ranTick));
                        exitCode = 1;
                        ctx.requestExit = true;
                    }
                } else {
                    // 素のロックステップ (M52h): 走った tick はその場で確定している。
                    // desync 検出はこちらの経路でも同じように効く
                    netRb.NoteCommitted(ranTick, tickHash);
                    netRb.SetConfirmedTick(ranTick + 1);
                    if (ranTick % kNetHashCheckpoint == 0) {
                        net.SetLocalConfirmed(ranTick, tickHash);
                    }
                    net.OnTickConsumed(ranTick); // 消費済み tick はリングの保護下限を進める
                }
            }
            // ---- タイムトラベルのリングへ記録 (M52e) ----
            // 記録/検証中は .rep がその役なので載せない。simulateScripts は
            // RunOneTick の中で app が決めた**その tick の実効値**を読む
            if (ttRing) {
                timeTravel.OnTickEnd(simRefs, ranTick, ctx.inputs, ctx.playerCount,
                                     ctx.simulateScripts, tickHash);
                // ---- ステップ (M73a): 予算を使い切った tick の末で再ホールド ----
                // ★OnTickEnd が scrubbedSinceLastTick_ を降ろした**後**に Hold が立て直す順序が
                //   要点 (ホールド中の Inspector 編集を次の再開時の Fork が拾う)
                if (timeTravel.ConsumeStepBudget()) {
                    timeTravel.Hold();
                }
            }
            // ---- スナップショット往復ストレス (M52d、--snapshot-stress N) ----
            // tick 境界 (= 構造変更が空でハッシュを撮ったのと同じ状態) で「撮る → 戻す →
            // 撮り直す」。sim の意味論は変わらないので、これを挟んでも .rep の期待ハッシュは
            // 全 tick 一致するはず。撮り直しのバイト比較まで見るのは、非対称な復元
            // (撮れているのに戻していない項目) をその場で捕まえるため
            if (config.snapshotStress > 0
                && ctx.tickIndex % static_cast<uint64_t>(config.snapshotStress) == 0) {
                const double tCap = clock.Now();
                bool ok = CaptureSimSnapshot(simRefs, stressBlob);
                const double tRes = clock.Now();
                ok = ok && RestoreSimSnapshot(simRefs, stressBlob.data(), stressBlob.size());
                const double tEnd = clock.Now();
                ok = ok && CaptureSimSnapshot(simRefs, stressBlobAgain)
                    && stressBlobAgain == stressBlob;
                if (!ok) {
                    MYE_LOG_ERROR("[snapshot] round-trip failed at tick %llu",
                                  static_cast<unsigned long long>(ctx.tickIndex));
                    exitCode = 1;
                    ctx.requestExit = true;
                }
                ++stressCount;
                stressBytes = stressBlob.size();
                stressCaptureMs += (tRes - tCap) * 1000.0;
                stressRestoreMs += (tEnd - tRes) * 1000.0;
            }
            // ---- 文字キューの消費 (M75b) ----
            // この tick が文字を読み、記録 (.rep / リング / 投機記録) にも上で載った。同じフレームの
            // 次の tick へ同じ文字を渡さない。ライブのキューも写した数だけ捨てる — verify / 合成入力で
            // ライブ値を使わなかった tick でも捨てる (溜めると verify 明けに古い文字が出る)
            for (uint16_t& c : ctx.inputs[0].chars) {
                c = 0;
            }
            ctx.inputs[0].charCount = 0;
            // マウス量も 1 tick ぶんだけ (PointerDeltaCarry)。消さないと同じフレームの次の tick が
            // 同じ量をもう一度足し、fps が 60 を割ったフレームで視点が跳ねる
            PointerDeltaCarry::ClearAfterTick(ctx.inputs[0]);
            if (liveCharsPending > 0) {
                input.ConsumeChars(liveCharsPending);
                liveCharsPending = 0;
            }
            ++ticks;
            if (!verifying && !fastRecording) {
                accumulator -= kFixedDt;
            }
            if (ctx.requestExit) {
                break;
            }
        }
        // 回らなかったフレームのマウス量を次へ持ち越す (回ったフレームは 0 が残る)。
        // ★スクラブ中とフォーカス喪失中は捨てる — 再開した 1 tick で視点が飛ぶ
        pointerCarry.EndFrame(clientEnabled ? netLiveInput : ctx.inputs[0],
                              timeTravel.Scrubbing() || !window.HasFocus());
        if (!verifying && !fastRecording && ticks == kMaxTicksPerFrame && accumulator > kFixedDt) {
            // 追いつけない分は捨てる (スローモーション化を許容し、tick 爆発を防ぐ)
            accumulator = kFixedDt;
        }
        // ★stall 中は実時間を溜めない。溜めると「相手を待っていた 2 秒」ぶんが
        //   復帰した瞬間に早送りとして流れ、遊べたものではなくなる。待たされたのは
        //   ゲームの都合ではないので、その時間は無かったことにする
        if (netStalled && accumulator > kFixedDt) {
            accumulator = kFixedDt;
        }
        if (netEnabled && net.State() == NetState::Failed) {
            MYE_LOG_ERROR("[net] session failed at tick %llu - exiting",
                          static_cast<unsigned long long>(ctx.tickIndex));
            exitCode = 1;
            ctx.requestExit = true;
        }
        // ---- 上位へ見せる状態を更新する (M52i) ----
        // ★書くのはここ 1 か所だけ。エディタの NetWindow も ABI v13 のスロットも
        //   この POD を読むので、複数箇所で書くと「窓とスクリプトで値が違う」になる
        if (netEnabled) {
            netInfo.connected = net.Running();
            netInfo.localPlayer = net.LocalPlayerIndex();
            netInfo.playerCount = net.PlayerCount();
            netInfo.inputDelay = net.InputDelay();
            netInfo.pingMs = net.PingMs();
            netInfo.confirmedTick = netRb.ConfirmedTick();
            netInfo.speculation = static_cast<uint32_t>(
                ctx.tickIndex > netRb.ConfirmedTick() ? ctx.tickIndex - netRb.ConfirmedTick() : 0);
            netInfo.predictedTicks = netRb.PredictedTicks();
            netInfo.rollbacks = netRb.RollbackCount();
            netInfo.rollbackTicks = netRb.RollbackTicks();
            netInfo.maxRollbackDepth = netRb.MaxRollbackDepth();
            uint64_t h = 0;
            if (netRb.ConfirmedTick() > 0 && netRb.CommittedHash(netRb.ConfirmedTick() - 1, h)) {
                netInfo.localHash = h;
            }
            net.PeerConfirmed(netInfo.peerTick, netInfo.peerHash);
            netInfo.desync = netDesync;
            netInfo.desyncTick = netDesyncTick;
            netInfo.packetsSent = net.PacketsSent();
            netInfo.packetsRecv = net.PacketsRecv();
            netInfo.packetsDropped = net.PacketsDropped();
            netInfo.stalls = net.StallCount();
            netInfo.stallMs = net.StallMs();
        }
        if (clientEnabled) {
            // 専用サーバ構成のクライアント (M81e)。書くのはこの 1 か所 (P2P の上の節と同じ規約)
            const NetRollback& rb = clientRunner.Rollback();
            netInfo.connected = clientSession.Running();
            netInfo.localPlayer = clientSession.Lane();
            netInfo.playerCount = clientSession.PlayerCount();
            netInfo.inputDelay = clientSession.InputDelay();
            netInfo.pingMs = static_cast<float>(clientSession.RttMs());
            netInfo.confirmedTick = clientRunner.ConfirmedTick();
            netInfo.speculation = static_cast<uint32_t>(
                clientRunner.TickIndex() > clientRunner.ConfirmedTick()
                    ? clientRunner.TickIndex() - clientRunner.ConfirmedTick() : 0);
            netInfo.predictedTicks = rb.PredictedTicks();
            netInfo.rollbacks = rb.RollbackCount();
            netInfo.rollbackTicks = rb.RollbackTicks();
            netInfo.maxRollbackDepth = rb.MaxRollbackDepth();
            uint64_t h = 0;
            if (rb.ConfirmedTick() > 0 && rb.CommittedHash(rb.ConfirmedTick() - 1, h)) {
                netInfo.localHash = h;
            }
            netInfo.desync = clientRunner.Stats().desyncs > 0;
            netInfo.packetsSent = clientSession.Stats().packetsOut;
            netInfo.packetsRecv = clientSession.Stats().packetsIn;
            netInfo.stalls = clientRunner.Stats().stalls;
            netInfo.stallMs = clientRunner.Stats().stallMs;
            netInfo.playerId = clientSession.PlayerId();
            const SessionLanes& laneView = scene.Lanes();
            for (uint32_t i = 0; i < kMaxPlayers; ++i) {
                netInfo.laneState[i] = laneView.lanes[i].state;
                netInfo.lanePlayerId[i] = laneView.lanes[i].playerId;
            }
            netInfo.arrivalMarginMs = static_cast<float>(clientSession.MarginMs());
            netInfo.resyncs = clientSession.Stats().resyncs;
            netInfo.desyncs = clientRunner.Stats().desyncs;
        }
        // オンラインのロビーの写し (M93、ABI v30 の Online*)。セッションに繋ぐ前のロビーでも埋める
        {
            static_assert(NetRuntimeInfo::kOnlineMembers == kOnlineMaxMembers
                              && NetRuntimeInfo::kOnlineNameBytes == kOnlineNameChars
                              && sizeof(NetRuntimeInfo{}.onlineJoinCode) > kOnlineJoinCodeChars,
                          "NetRuntimeInfo's lobby copy must match OnlineTypes.h");
            const OnlineLobbyView* lobby =
                (online && online->Lobby().state == LobbyState::InLobby) ? &online->Lobby() : nullptr;
            netInfo.onlineMemberCount = lobby != nullptr ? lobby->memberCount : 0u;
            std::memcpy(netInfo.onlineJoinCode, lobby != nullptr ? lobby->joinCode : "",
                        lobby != nullptr ? sizeof(lobby->joinCode) : 1);
            for (uint32_t i = 0; i < kOnlineMaxMembers; ++i) {
                const bool present = lobby != nullptr && i < lobby->memberCount;
                const OnlineMember empty = {};
                const OnlineMember& m = present ? lobby->members[i] : empty;
                const char* name = m.name[0] != '\0' ? m.name : m.id;
                std::memcpy(netInfo.onlineMemberNames[i], name, kOnlineNameChars);
                netInfo.onlineMemberNames[i][kOnlineNameChars - 1] = '\0';
                netInfo.onlineMemberFlags[i] = (m.isOwner ? MYE_ONLINE_MEMBER_OWNER : 0u)
                    | (m.isLocal ? MYE_ONLINE_MEMBER_LOCAL : 0u) | (m.speaking ? MYE_ONLINE_MEMBER_SPEAKING : 0u)
                    | (m.mutedByMe ? MYE_ONLINE_MEMBER_MUTED : 0u);
            }
        }
        // ---- タイムトラベルの自動プローブ (M52e、--timetravel-selftest N) ----
        // 「T まで進める → T-K へ戻す → 記録入力で T まで再シム → 元の T とハッシュ一致」を
        // 複数の K で実走する。エディタ GUI を開かずに巻き戻しの正しさを機械判定する唯一の口
        if (config.timeTravelProbeTicks > 0 && ttProbeStage == TtStage::Running
            && ctx.tickIndex >= static_cast<uint64_t>(config.timeTravelProbeTicks)) {
            const uint64_t here = ctx.tickIndex;
            MYE_LOG_INFO("==== time travel probe: tick %llu, ring [%llu, %llu), %zu snapshots "
                         "(%zu KB) ====",
                         static_cast<unsigned long long>(here),
                         static_cast<unsigned long long>(timeTravel.FirstTick()),
                         static_cast<unsigned long long>(timeTravel.EndTick()),
                         timeTravel.SnapshotCount(), timeTravel.SnapshotBytes() / 1024);
            // K は「スナップショット間隔より短い / ちょうど / 跨ぐ / 大きく跨ぐ」を混ぜる。
            // 短い K は再シム 0 tick の縮退経路 (スナップショットそのものへ戻る) も踏む
            const uint64_t kList[] = { 1, 7, 30, 61, 120 };
            for (uint64_t k : kList) {
                if (here < k || here - k < timeTravel.FirstTick()) {
                    MYE_LOG_INFO("[timetravel]   K=%llu: skipped (outside the ring)",
                                 static_cast<unsigned long long>(k));
                    continue;
                }
                const SeekReport back = SeekTo(here - k);
                const SeekReport fwd = SeekTo(here);
                const bool ok = back.outcome == SeekOutcome::Ok && fwd.outcome == SeekOutcome::Ok;
                if (!ok) {
                    ++ttProbeFails;
                }
                MYE_LOG_INFO("[timetravel]   K=%llu: %s (back %llu ticks / forward %llu ticks)",
                             static_cast<unsigned long long>(k), ok ? "PASS" : "FAIL",
                             static_cast<unsigned long long>(back.resimTicks),
                             static_cast<unsigned long long>(fwd.resimTicks));
            }
            // ---- ここから先はリング操作の「生のループ上での」検査 ----
            // SeekTo を直接叩く上の検査では、スクラブ中に tick が止まることと、
            // 再開したときに未来が捨てられることが確かめられない。この 2 つは
            // 「ポーズ tick が黙ってリングの未来を食う」という一番痛い壊れ方の防波堤なので、
            // 実際に RequestSeek を出してフレームを回して確認する
            ttPreScrubEnd = timeTravel.EndTick();
            ttScrubTarget = (here >= timeTravel.FirstTick() + 60) ? here - 60
                                                                  : timeTravel.FirstTick();
            timeTravel.RequestSeek(ttScrubTarget);
            ttProbeFramesLeft = 3;
            ttProbeStage = TtStage::ScrubHold;
        } else if (ttProbeStage == TtStage::ScrubHold && --ttProbeFramesLeft <= 0) {
            // 3 フレーム回した後: tick は 1 つも進んでおらず、記録済みの未来も残っているはず
            const bool still = ctx.tickIndex == ttScrubTarget;
            const bool futureKept = timeTravel.EndTick() == ttPreScrubEnd;
            if (!still || !futureKept || !timeTravel.Scrubbing()) {
                ++ttProbeFails;
            }
            MYE_LOG_INFO("[timetravel]   scrub hold: %s (tick %llu, ring end %llu)",
                         (still && futureKept) ? "PASS" : "FAIL",
                         static_cast<unsigned long long>(ctx.tickIndex),
                         static_cast<unsigned long long>(timeTravel.EndTick()));
            timeTravel.EndScrub(); // 再生を再開した = ここから分岐する
            ttProbeStage = TtStage::Branch;
        } else if (ttProbeStage == TtStage::Branch && ctx.tickIndex > ttScrubTarget) {
            // M72a: 捨てられた未来は分岐 B1 として残り、その終端が元のリング末尾
            const bool branched = timeTravel.EndTick() == ctx.tickIndex
                && timeTravel.EndTick() < ttPreScrubEnd
                && timeTravel.BranchCount() == 1
                && timeTravel.EndTickOn(timeTravel.Branches().front().id) == ttPreScrubEnd;
            if (!branched) {
                ++ttProbeFails;
            }
            MYE_LOG_INFO("[timetravel]   branch: %s (ring end %llu, was %llu, %zu branch kept)",
                         branched ? "PASS" : "FAIL",
                         static_cast<unsigned long long>(timeTravel.EndTick()),
                         static_cast<unsigned long long>(ttPreScrubEnd),
                         timeTravel.BranchCount());
            // ---- ホールド (M73a): エディタの Pause と同じ口を叩いて tick が止まることを見る ----
            // RequestSeek と違い復元も再シムも起きないので、止まった tick に現在地が留まり、
            // ライブの終端も動かないはず
            timeTravel.Hold();
            ttHoldTick = ctx.tickIndex;
            ttProbeFramesLeft = 3;
            ttProbeStage = TtStage::Hold;
        } else if (ttProbeStage == TtStage::Hold && --ttProbeFramesLeft <= 0) {
            const bool held = ctx.tickIndex == ttHoldTick && timeTravel.Scrubbing()
                && timeTravel.EndTick() == ttHoldTick;
            if (!held) {
                ++ttProbeFails;
            }
            MYE_LOG_INFO("[timetravel]   hold: %s (tick %llu, ring end %llu)",
                         held ? "PASS" : "FAIL",
                         static_cast<unsigned long long>(ctx.tickIndex),
                         static_cast<unsigned long long>(timeTravel.EndTick()));
            // ---- ステップ (M73a): 予算 1 で再開 → 1 tick 走って再ホールド ----
            // プローブ中は dt が固定 tick 長 (1 フレーム = 1 tick) なので、3 フレーム後に +1 で
            // 止まっていれば「正確に 1 tick」、+3 なら再ホールドが効いていない。
            // 再ホールドが境界チェックを要求している (= ホールド中の編集を次の Fork が拾う) ことも見る
            timeTravel.RequestStep(1);
            ttProbeFramesLeft = 3;
            ttProbeStage = TtStage::Step;
        } else if (ttProbeStage == TtStage::Step && --ttProbeFramesLeft <= 0) {
            const bool stepped = ctx.tickIndex == ttHoldTick + 1 && timeTravel.Scrubbing()
                && timeTravel.EndTick() == ttHoldTick + 1
                && timeTravel.NeedsBoundaryCheck(ctx.tickIndex);
            if (!stepped) {
                ++ttProbeFails;
            }
            MYE_LOG_INFO("[timetravel]   step: %s (tick %llu, held at %llu, ring end %llu)",
                         stepped ? "PASS" : "FAIL",
                         static_cast<unsigned long long>(ctx.tickIndex),
                         static_cast<unsigned long long>(ttHoldTick),
                         static_cast<unsigned long long>(timeTravel.EndTick()));
            if (ttProbeFails == 0) {
                MYE_LOG_INFO("==== time travel probe: ALL PASS ====");
            } else {
                MYE_LOG_ERROR("==== time travel probe: %d FAILED ====", ttProbeFails);
                exitCode = 1;
            }
            ttProbeStage = TtStage::Done;
            ctx.requestExit = true;
        }
        // ---- 分岐 (What-if) の自動プローブ (M72b、--whatif-selftest N) ----
        // タイムトラベルのプローブが「戻れる」ことを見るのに対し、こちらは「戻って
        // 別の未来を走らせても、元の未来が分岐として残り、行き来できる」ことを見る。
        // 段の一覧は WiStage の宣言が正本
        if (config.whatIfProbeTicks > 0 && wiStage != WiStage::Done) {
            const auto wiCheck = [&](bool ok, const char* what) {
                if (!ok) {
                    ++wiFails;
                }
                MYE_LOG_INFO("[whatif]   %s: %s", what, ok ? "PASS" : "FAIL");
            };
            // ハッシュの走査順で最初に出てくる LocalTransform を動かす (--net-poke-tick と同じ列)
            const auto PokeFirstTransform = [&](float dx) {
                std::vector<EntityHash> order;
                uint64_t total = 0;
                HashWorldDetailed(scene.GetWorld(),
                                  simRefs.HashSources(),
                                  order, total);
                for (const EntityHash& e : order) {
                    if (auto* t = scene.GetWorld().GetComponent<LocalTransform>(e.entity)) {
                        t->position.x += dx;
                        MYE_LOG_INFO("[whatif] edited %s LocalTransform.position.x by %.2f (stands in for "
                                     "an Inspector edit while paused)",
                                     scene.GetWorld().GetName(e.entity), dx);
                        return true;
                    }
                }
                return false;
            };
            const auto wiBranchOk = [&](uint64_t fork, uint64_t end) {
                if (timeTravel.BranchCount() != 1) {
                    return false;
                }
                const TimeTravelBranch& b = timeTravel.Branches().front();
                return b.forkTick == fork && timeTravel.EndTickOn(b.id) == end
                    && b.parent == TimeTravel::kLiveLane;
            };
            if (wiStage == WiStage::Run && ctx.tickIndex >= static_cast<uint64_t>(config.whatIfProbeTicks)) {
                wiProbeTick = ctx.tickIndex;
                wiForkTick = (wiProbeTick >= timeTravel.FirstTick() + 100) ? wiProbeTick - 100 : timeTravel.FirstTick();
                wiOrigEnd = timeTravel.EndTick();
                wiOrigHashN = timeTravel.HashAtTick(wiProbeTick);
                MYE_LOG_INFO("==== what-if probe: tick %llu, fork at %llu, ring [%llu, %llu), %zu "
                             "snapshots (%zu KB) ====",
                             static_cast<unsigned long long>(wiProbeTick),
                             static_cast<unsigned long long>(wiForkTick),
                             static_cast<unsigned long long>(timeTravel.FirstTick()),
                             static_cast<unsigned long long>(timeTravel.EndTick()),
                             timeTravel.SnapshotCount(), timeTravel.SnapshotBytes() / 1024);
                wiCheck(wiOrigEnd == wiProbeTick && timeTravel.BranchCount() == 0, "no branch before the fork");
                timeTravel.RequestSeek(wiForkTick);
                wiFramesLeft = 3;
                wiStage = WiStage::ScrubAtFork;
            } else if (wiStage == WiStage::ScrubAtFork && --wiFramesLeft <= 0) {
                wiCheck(ctx.tickIndex == wiForkTick && timeTravel.Scrubbing()
                            && timeTravel.LastSeek().outcome == SeekOutcome::Ok,
                        "scrub hold at the fork tick");
                timeTravel.EndScrub(); // 再開 = 次の tick の頭で Fork
                wiStage = WiStage::Branched;
            } else if (wiStage == WiStage::Branched && ctx.tickIndex > wiForkTick) {
                wiCheck(wiBranchOk(wiForkTick, wiOrigEnd), "the old future is kept as branch B1 [F, N)");
                wiCheck(timeTravel.EndTick() == ctx.tickIndex, "the live lane restarts at the fork");
                wiFramesLeft = 2; // ゴーストは次のフレーム頭で焼かれる
                wiStage = WiStage::Ghost;
            } else if (wiStage == WiStage::Ghost && --wiFramesLeft <= 0) {
                const TimeTravelBranch* b = timeTravel.BranchCount() == 1 ? &timeTravel.Branches().front()
                                                                         : nullptr;
                wiCheck(b != nullptr && b->ghostBaked && b->ghost.verified,
                        "the branch's ghost is baked and its end hash matches the record");
                wiCheck(b != nullptr && b->ghost.firstTick == wiForkTick && b->ghost.lastTick == wiOrigEnd
                            && !b->ghost.truncated,
                        "the ghost covers [F, N] without truncation");
                wiCheck(b != nullptr && !b->ghost.entities.empty() && b->ghost.MovingCount() > 0,
                        "the ghost has entities and some of them move");
                // 復元先は焼いた時点のライブ tick (fork の直後)。その後もライブは進んでいるので
                // 「いまの EndTick と等しい」ではなく「fork より後で、いまの EndTick 以下」
                wiCheck(timeTravel.LastSeek().outcome == SeekOutcome::Ok
                            && timeTravel.LastSeek().target > wiForkTick
                            && timeTravel.LastSeek().target <= timeTravel.EndTick(),
                        "after baking, the live lane was restored (seek OK just past the fork)");
                wiStage = WiStage::Collapse;
            } else if (wiStage == WiStage::Collapse && ctx.tickIndex >= wiProbeTick) {
                wiCheck(timeTravel.HashAtTick(wiProbeTick) == wiOrigHashN,
                        "same input from the fork reproduces the original N");
                wiCheck(timeTravel.BranchCount() == 0, "an identical branch collapses");
                timeTravel.RequestSeek(wiForkTick);
                wiFramesLeft = 3;
                wiStage = WiStage::EditAtFork;
            } else if (wiStage == WiStage::EditAtFork && --wiFramesLeft <= 0) {
                wiCheck(ctx.tickIndex == wiForkTick && timeTravel.Scrubbing(), "scrub hold before the edit");
                const uint64_t before = timeTravel.HashAtTick(wiForkTick);
                wiCheck(PokeFirstTransform(0.25f), "an entity to edit exists");
                wiEditedHash = TimeTravel::HashOf(simRefs);
                wiCheck(wiEditedHash != before, "the edit changes the world hash");
                timeTravel.EndScrub();
                wiStage = WiStage::Diverged;
            } else if (wiStage == WiStage::Diverged && ctx.tickIndex > wiForkTick) {
                wiCheck(wiBranchOk(wiForkTick, wiOrigEnd), "the old future is kept again as a branch");
                wiBranch = timeTravel.BranchCount() == 1 ? timeTravel.Branches().front().id : 0;
                const DivergenceReport d = timeTravel.FirstDivergence(TimeTravel::kLiveLane, wiBranch);
                wiCheck(d.comparable && d.diverged && d.firstTick == wiForkTick,
                        "the edit shows as a divergence at the fork tick");
                wiCheck(timeTravel.HashAtTick(wiForkTick) == wiEditedHash,
                        "the live lane's state before F is the edited one");
                // ★M52e で消えていた編集が、戻っても残ること (pinned スナップショット)
                const uint64_t here = ctx.tickIndex;
                const SeekReport back = SeekTo(wiForkTick);
                wiCheck(back.outcome == SeekOutcome::Ok && TimeTravel::HashOf(simRefs) == wiEditedHash,
                        "seeking back to F keeps the edit");
                const SeekReport fwd = SeekTo(here);
                wiCheck(fwd.outcome == SeekOutcome::Ok, "seeking forward again on the edited lane");
                // M73b: 編集点の**手前**から前進で跨ぐ (帯のドラッグで踏む経路)。現在地からの
                // 再シムでは編集前の状態で分岐点を通過してしまうので、SeekTo は間に編集点が
                // あれば復元から行く。ここが赤いと「戻ってから進める」だけで嘘のタイムラインになる
                const SeekReport before = SeekTo(wiForkTick - 11);
                const SeekReport across = SeekTo(here);
                wiCheck(before.outcome == SeekOutcome::Ok && across.outcome == SeekOutcome::Ok
                            && TimeTravel::HashOf(simRefs) == timeTravel.HashAtTick(here),
                        "a forward seek across the edit point restores from the pinned snapshot");
                wiStage = WiStage::RunEdited;
            } else if (wiStage == WiStage::RunEdited && ctx.tickIndex >= wiProbeTick) {
                wiCheck(timeTravel.BranchCount() == 1 && timeTravel.FindBranch(wiBranch) != nullptr,
                        "a diverged branch is not collapsed");
                MYE_LOG_INFO("[whatif]   edited run at N: hash %s the original",
                             timeTravel.HashAtTick(wiProbeTick) == wiOrigHashN ? "equals" : "differs from");
                timeTravel.RequestSwitch(wiBranch);
                wiFramesLeft = 3;
                wiStage = WiStage::SwitchBack;
            } else if (wiStage == WiStage::SwitchBack && --wiFramesLeft <= 0) {
                const SeekReport& s = timeTravel.LastSeek();
                wiCheck(s.outcome == SeekOutcome::Ok && s.target == wiProbeTick && ctx.tickIndex == wiProbeTick,
                        "switching to the original branch restores it and re-simulates to N");
                wiCheck(timeTravel.EndTick() == wiOrigEnd && timeTravel.HashAtTick(wiProbeTick) == wiOrigHashN,
                        "the live lane is the original run again");
                wiCheck(wiBranchOk(wiForkTick, wiProbeTick), "the edited run is kept as a branch [F, N)");
                wiCheck(timeTravel.BranchCount() == 1
                            && timeTravel.HashAtTickOn(timeTravel.Branches().front().id, wiForkTick)
                                == wiEditedHash,
                        "the demoted branch starts from the edited state");
                wiCheck(timeTravel.Scrubbing(), "a switch leaves the ring scrubbing");
                timeTravel.EndScrub();
                wiStage = WiStage::Grafted;
            } else if (wiStage == WiStage::Grafted && ctx.tickIndex >= wiProbeTick + 30) {
                wiCheck(timeTravel.EndTick() == ctx.tickIndex && timeTravel.BranchCount() == 1,
                        "the ring keeps recording after the switch");
                wiCheck(timeTravel.BranchCount() == 1 && timeTravel.Branches().front().ghostBaked
                            && timeTravel.Branches().front().ghost.verified,
                        "the demoted lane got its ghost too");
                const uint64_t here = ctx.tickIndex;
                const SeekReport back = SeekTo(wiProbeTick);
                const SeekReport fwd = SeekTo(here);
                wiCheck(back.outcome == SeekOutcome::Ok && fwd.outcome == SeekOutcome::Ok,
                        "seeks across the grafted lane verify");
                // ---- 入力の上書き (M72f): N へ戻って、アクションを 20 tick 押し続けて分岐 ----
                timeTravel.RequestSeek(wiProbeTick);
                wiFramesLeft = 3;
                wiStage = WiStage::OverrideHold;
            } else if (wiStage == WiStage::OverrideHold && --wiFramesLeft <= 0) {
                wiCheck(ctx.tickIndex == wiProbeTick && timeTravel.Scrubbing(), "scrub hold before the override");
                // ★押すのは**誰かが読むアクション**でないと世界が動かず、分岐は「同一」として
                //   畳まれる (WatcherRun を押しても既定シーンでは何も起きなかった)。既定シーンの
                //   スクリプトが読む "Jump" を優先し、無ければ先頭、それも無ければ Space の仮アクション
                InputActionDef def;
                if (ctx.inputActions != nullptr) {
                    for (const InputActionDef& a : ctx.inputActions->Actions()) {
                        if (a.name == "Jump" && !a.keys.empty()) {
                            def = a;
                        }
                    }
                    if (def.keys.empty() && !ctx.inputActions->Actions().empty()
                        && !ctx.inputActions->Actions().front().keys.empty()) {
                        def = ctx.inputActions->Actions().front();
                    }
                }
                if (def.keys.empty()) {
                    def.name = "probe";
                    def.keys.push_back(0x20); // Space
                }
                wiOverrideVk = def.keys.front();
                timeTravel.Overrides().items.push_back(
                    InputOverride::HoldAction(def, 0, wiProbeTick, wiProbeTick + 20));
                MYE_LOG_INFO("[whatif] override: hold '%s' (vk 0x%02X) on lane 0 for ticks [%llu, %llu)",
                             def.name.c_str(), wiOverrideVk, static_cast<unsigned long long>(wiProbeTick),
                             static_cast<unsigned long long>(wiProbeTick + 20));
                timeTravel.EndScrub();
                wiStage = WiStage::OverrideBranch;
            } else if (wiStage == WiStage::OverrideBranch && ctx.tickIndex > wiProbeTick) {
                // 分岐は 2 本: 編集した run (F) と、いま離れた [N, N+30) の続き
                uint32_t fresh = 0;
                for (const TimeTravelBranch& b : timeTravel.Branches()) {
                    if (b.forkTick == wiProbeTick) {
                        fresh = b.id;
                    }
                }
                wiBranch = fresh;
                wiCheck(timeTravel.BranchCount() == 2 && fresh != 0,
                        "the future left behind by the override run is a branch at N");
                wiCheck(timeTravel.Entry(wiProbeTick) != nullptr
                            && timeTravel.Entry(wiProbeTick)->inputs[0].KeyDown(wiOverrideVk),
                        "the override is recorded into the ring entry of tick N");
                wiStage = WiStage::OverrideDiverged;
            } else if (wiStage == WiStage::OverrideDiverged && ctx.tickIndex >= wiProbeTick + 40) {
                const DivergenceReport d = timeTravel.FirstDivergence(TimeTravel::kLiveLane, wiBranch);
                wiCheck(d.comparable && d.diverged && d.firstTick > wiProbeTick && d.firstTick <= wiProbeTick + 21,
                        "holding an action diverges from the original within the held ticks");
                wiCheck(timeTravel.FindBranch(wiBranch) != nullptr, "the diverged branch stays");
                wiCheck(timeTravel.Entry(wiProbeTick + 25) != nullptr
                            && !timeTravel.Entry(wiProbeTick + 25)->inputs[0].KeyDown(wiOverrideVk)
                            == !SynthLaneInput(wiProbeTick + 25, 0).KeyDown(wiOverrideVk),
                        "past the held range the lane is the plain input again");
                const uint64_t here = ctx.tickIndex;
                const SeekReport back = SeekTo(wiProbeTick + 10);
                const SeekReport fwd = SeekTo(here);
                wiCheck(back.outcome == SeekOutcome::Ok && fwd.outcome == SeekOutcome::Ok,
                        "the overridden ticks replay from the ring (seek OK)");
                timeTravel.Overrides().Clear();
                // ---- フィールド差分 (M72g): 最初に乖離した tick で 2 レーンをダンプして比べる ----
                wiDiffTick = d.diverged ? d.firstTick : wiProbeTick + 1;
                timeTravel.RequestDiff(TimeTravel::kLiveLane, wiBranch, wiDiffTick);
                wiFramesLeft = 3;
                wiStage = WiStage::FieldDiff;
            } else if (wiStage == WiStage::FieldDiff && --wiFramesLeft <= 0) {
                const DiffReport& r = timeTravel.LastDiff();
                wiCheck(r.valid && r.tick == wiDiffTick && r.laneB == wiBranch,
                        "the field diff ran at the first diverging tick");
                wiCheck(r.valid && r.diff.valueDiffs >= 1 && !r.lines.empty(),
                        "at least one leaf field differs and is named");
                wiCheck(r.restoredOk && timeTravel.Scrubbing(),
                        "the live lane was restored after the diff (and the ring is scrubbing)");
                if (!r.lines.empty()) {
                    MYE_LOG_INFO("[whatif]   first differing field: %s", r.lines.front().c_str());
                }
                timeTravel.EndScrub();
                if (wiFails == 0) {
                    MYE_LOG_INFO("==== what-if probe: ALL PASS ====");
                } else {
                    MYE_LOG_ERROR("==== what-if probe: %d FAILED ====", wiFails);
                    exitCode = 1;
                }
                wiStage = WiStage::Done;
                ctx.requestExit = true;
            }
        }
        if (verifying && !player.failed && !player.HasTick(ctx.tickIndex)) {
            std::string verifyFailReason;
            if (JudgeReplayVerification(player, verifyStartTick, verifyFailReason)) {
                // 未完了 tick (クラッシュ .rep の最後の 1 本) がある場合は必ず併記する。
                // 「600 tick 一致」と「599 tick 一致 + 1 tick 未照合」を同じ文で出さない
                MYE_LOG_INFO("[replay] VERIFY PASS: %llu ticks hash-identical%s",
                             static_cast<unsigned long long>(player.verifiedTicks),
                             player.unverifiedTicks > 0
                                 ? " (plus in-flight tick(s) with no expected hash - crash bundle)"
                                 : "");
                // ワーカーが実際に仕事をしたかの観測 (--no-jobs なら 0 / 0)。検証の合否には使わない
                const jobs::JobSystem::Stats jobStats = jobs::System().GetStats();
                MYE_LOG_INFO("[jobs] parallel batches %llu, chunks run by workers %llu",
                             static_cast<unsigned long long>(jobStats.parallelBatches),
                             static_cast<unsigned long long>(jobStats.workerChunks));
            } else {
                MYE_LOG_ERROR("[replay] VERIFY FAIL: %s (verified %llu ticks)", verifyFailReason.c_str(),
                              static_cast<unsigned long long>(player.verifiedTicks));
                exitCode = 1;
            }
            ctx.requestExit = true;
        }
        timings.tickMs = static_cast<float>((clock.Now() - tTicks) * 1000.0);
        timings.ticksThisFrame = ticks;
        // オーディオのフレーム更新 (M19: voice 回収 / M45e: 3D 定位)。
        // ★この位置は意図的で、動かしてはいけない: フレーム末の transformSystem.Update()
        //   (下の「ワールド行列は描画直前に一括更新」) より **前** なので、ここで読める
        //   WorldMatrix は tick 内 (フェーズ 4) で確定した「直前 tick の値」そのものになる。
        //   Runtime は vsync 無効で数千 fps 回るため、フレーム差分で速度を出すと値がノイズに
        //   なる — M45e のドップラーは tick 差分で速度を取る前提でここに置いている。
        //   M45e: AudioSource/AudioListener を先に処理して定位を確定させ、その後に
        //   voice 回収を回す (回収でスロットが空くのは次フレームからで良い)
        // M76e: Deep-Modal の非同期焼き結果の取り込み (+ GPU バックエンドなら 1 フレーム 1 ジョブの
        // 推論もここで回す)。**audioSources.Update より前**に置くこと — 同 tick の接触が
        // Request() した状態 (Ready/Baking) を、鳴らす側 (sub-06) が同じフレームで読めるようにする
        modalSounds.Pump();
        // M73a: ホールド / スクラブ中は sim を止めている扱いで渡す (ctx.simulateScripts は直前 tick
        // の値のまま残るので、そのまま渡すと playOnAwake の source が止まった世界で鳴り出す)
        audioSources.Update(scene.GetWorld(), audioSystem, soundLibrary, ctx.tickIndex,
                            ctx.fixedDt, ctx.simulateScripts && !timeTravel.Scrubbing());
        // dt は**実時間**を渡す (M45f の BGM クロスフェードは絶対経過時間で進むため。
        // 固定 dt を渡すと 6500fps ではフェードが 100 倍速で終わる)
        audioSystem.Update(static_cast<float>(dt));
        // ---- オンライン (M93、出力レーン): SDK を回し、ロビーの出来事を処理し、中継の送信側を流す ----
        if (online) {
            onlineSession.UpdatePushToTalk(onlinePttDown);
            online->Tick();
            if (!onlineAutoDone && online->State() == OnlineState::Ready) {
                onlineAutoDone = true;
                if (config.onlineAutoHost) {
                    onlineSession.Host(config.onlineJoinCodeOverride);
                } else if (!config.onlineAutoJoin.empty()) {
                    onlineSession.Join(WideToUtf8(config.onlineAutoJoin).c_str());
                }
            }
            onlineSession.Update();
        }
        // ---- M94c: 再生中の手触りの評価 (ADR-035)。sim 状態 (Scene::Feel) と描画補間の係数の純関数で、
        // 振動と描画 (カメラの揺れ・キック・画面効果) の両方がこの 1 回の結果を読む。
        // 係数の条件は下の renderSystem.interpAlpha と同一 (補間しないときは最新 tick = 1.0) ----
        const bool feelInterpOk = lastTickSimulated && !recorder.IsActive() && !player.IsActive()
            && !timeTravel.Scrubbing() && !clientEnabled;
        const float feelAlpha = feelInterpOk
            ? std::clamp(static_cast<float>(accumulator / kFixedDt), 0.0f, 1.0f)
            : 1.0f;
        FeelOutputScale feelScale = feelOutputScale;
        if (ctx.feelMuteCamera) {
            feelScale.scale[kFeelChannelCamera] = 0.0f; // M94i: エディタの個人設定 (描画だけ)
        }
        const FeelFrameOutput feelOut = EvaluateFeel(scene.Feel(), feelAlpha, feelScale, &feelPreview);
        // ---- パッド振動の適用 (M51h、出力レーン)。record/verify 中は 0 に落とす
        // (オーディオ suspend と同型)。フォーカス喪失中も 0 (裏で振動し続けない)。
        // 実際の XInputSetState は Input 側が値の変化時だけ発行する ----
        {
            // M52e: スクラブ中も 0 (止まった世界の裏で振動し続けない = 出力レーンの抑止)
            const bool vibSuspend = recorder.IsActive() || player.IsActive()
                || !window.HasFocus() || timeTravel.Scrubbing();
            // M94c: 手触りの振動はモーターごとに SetPadVibration との max (足すと振り切れる)。
            // 左 = 低周波モーター、右 = 高周波モーター (XInput の割り当て)
            const float vibLeft = padVibration.left > feelOut.rumbleLow ? padVibration.left : feelOut.rumbleLow;
            const float vibRight = padVibration.right > feelOut.rumbleHigh ? padVibration.right : feelOut.rumbleHigh;
            input.ApplyVibration(vibSuspend ? 0.0f : vibLeft, vibSuspend ? 0.0f : vibRight);

            // ---- カーソルロックの適用 (M64a、出力レーン)。抑止条件は振動と同一 ----
            // ★Escape は**エンジンが最後の逃げ道として横取りする**。エディタで Play 中に
            //   ロックしたままだと Stop ボタンも押せなくなるため。手放した事実は
            //   cursorLock.escapeReleased に残り、ゲームが SetCursorMode(0) を出し直す
            //   まで再ロックしない (毎 tick 1 を書く実装に Escape を握り潰させない)。
            // ★ここで読む入力は**表示側の判断にしか使わない** — ワールドハッシュには
            //   1 bit も入らないので決定論の対象外で良い (HasFocus と同じ扱い)
            if (ctx.inputs[0].KeyDown(VK_ESCAPE) && cursorLock.mode != 0
                && !cursorLock.escapeReleased) {
                cursorLock.escapeReleased = true;
                MYE_LOG_INFO("[input] cursor lock released by Escape "
                             "(call SetCursorMode(0) then (1) to re-acquire)");
            }
            // ★バッチ実行 (--frames / --screenshot) でも掴まない。**人が座っていない
            //   実行でデスクトップのカーソルを奪うのは事故** — CI とスクショ検証は
            //   record/verify を通らない経路なので、この 1 条件が無いと素通りする
            const bool batchRun = config.maxFrames > 0 || config.IsCaptureRun();
            // エディタは Game ビューの中央へ固定する。Game ビューが見えていないときと、
            // スクリプトが回っていないとき (エディタの Stop 後 / Pause 中) は掴まない —
            // Stop するとスクリプトはもう 0 を出せないので、ここで外さないと隠れたまま残る。
            // ★simulateScripts は Runtime では常に true (EngineContext の解説) = exe は変わらない
            InputRect lockArea;
            const bool hasLockArea = app.GameMouseArea(lockArea);
            const bool lockAreaHidden = hasLockArea && (lockArea.w <= 0 || lockArea.h <= 0);
            input.ApplyCursorLock(window.Hwnd(),
                                  cursorLock.mode != 0 && !vibSuspend && !batchRun
                                      && !cursorLock.escapeReleased && ctx.simulateScripts
                                      && !lockAreaHidden,
                                  hasLockArea ? &lockArea : nullptr);
        }
        // ---- ウィンドウの表示モードの適用 (v19、出力レーン) ----
        // 要求が実際のモードと食い違った瞬間だけ切り替えて display.json へ書く (次の起動は最初からそのモード)。
        // スワップチェーンは SetMode が同期で起こす WM_SIZE を次フレームの ConsumeResize で拾う
        if (windowMode.mode != static_cast<int32_t>(window.Mode())) {
            const WindowMode wanted = static_cast<WindowMode>(windowMode.mode);
            if (windowModeLive) {
                window.SetMode(wanted);
                const bool saved = display::SaveWindowMode(saveDir, wanted);
                MYE_LOG_INFO("[window] mode -> %s (%dx%d)%s", display::WindowModeName(window.Mode()),
                             window.Width(), window.Height(), saved ? "" : " - display.json NOT written");
            } else if (!windowModeIgnoredLogged) {
                windowModeIgnoredLogged = true;
                MYE_LOG_INFO("[window] SetWindowMode(%s) kept as a request only "
                             "(editor / record / verify / batch / net run)",
                             display::WindowModeName(wanted));
            }
        }
        prof::SetMemTag(prof::MemTag::Render);
        const double tRender = clock.Now();

        // エディタ (または将来の設定) によるレンダリングパス切替を反映
        if (ctx.renderPath != nullptr && ctx.renderPath != activePath) {
            activePath = ctx.renderPath;
            MYE_LOG_INFO("[render] path switched to %s", activePath->Name());
        }

        HRESULT presentHr = S_OK;
        if (!window.IsMinimized()) {
            // ---- フェーズ 6: シーン描画 ----
            // ワールド行列は描画直前に一括更新 (LocalTransform の純関数なので sim 状態に影響しない)
            transformSystem.Update(scene.GetWorld());

            // M36b: 補間係数 (accumulator の残り比)。Play 中のみ有効 —
            // 編集中 / record / verify は 1.0 固定 = 従来描画 (リプレイ透過の保証)
            // ★ホールド / スクラブ中も 1.0 (M73a): accumulator は 0 に落とされるので α=0 =
            //   「前 tick の行列」を描き続けてしまう (ステップ直後に 1 フレームだけ新しい位置 →
            //   翌フレームからステップ前の位置、に見える)。止まっている間は最新 tick を出す
            const bool interpOk = lastTickSimulated && !recorder.IsActive() && !player.IsActive()
                && !timeTravel.Scrubbing() && !clientEnabled;
            renderSystem.interpAlpha = interpOk
                ? std::clamp(static_cast<float>(accumulator / kFixedDt), 0.0f, 1.0f)
                : 1.0f;
            renderSystem.prevWorld = &prevWorld;
            renderSystem.feel = feelOut; // M94c: シーンカメラの揺れ・キックと画面効果のパルス (描画専用)
            renderSystem.simTick = ctx.tickIndex; // URO の更新 tick (描画専用。実時間・フレーム数は使わない)
            if (sceneLoadSerial != renderSceneLoadSerial) {
                renderSceneLoadSerial = sceneLoadSerial;
                renderSystem.ResetRenderHistory(); // 別のシーン: 前のシーンの LOD の段とパレットを捨てる
            }
            renderSystem.debugLines = &debugLines; // v7 DebugDrawLine (M37)
            // --cull-freeze-frame N: N フレーム目でカリング用カメラを固定する。一度だけ立てる (以後はメニューで外せる)
            if (config.cullFreezeFrame >= 0 && !cullFreezeApplied
                && ctx.frameIndex >= static_cast<uint64_t>(config.cullFreezeFrame)) {
                cullFreezeApplied = true;
                renderSystem.freezeCullCamera = true;
            }
            // M82e: 表示用のナビメッシュはフレームごとに最新にする (Surface が無ければ走査だけ)。
            // OnRenderViews の前に置く = 編集中の SceneView も Bake 直後の絵になる
            // sim を回している間 (Play / Runtime) は NavSystem の実行時のナビメッシュから組む (Obstacle の切り抜きが映る)。
            // 編集中は NavSystem に前回の Play の状態が残りうるので渡さず、.mnav から組む
            navDebugView.Refresh(scene.GetWorld(), ctx.simulateScripts ? &navSystem : nullptr);
            renderSystem.navView = &navDebugView;

            app.OnRenderViews(ctx); // エディタの SceneView / GameView (独自 RT)

            FrameTarget target;
            target.rtv = swapChain.BackbufferRTV();
            target.dsv = swapChain.DepthDSV();
            target.width = swapChain.Width();
            target.height = swapChain.Height();
            memcpy(target.clearColor, config.clearColor, sizeof(target.clearColor));
            target.depthSRV = swapChain.DepthSRV();          // M42a
            target.dsvReadOnly = swapChain.DepthDSVReadOnly();
            target.viewKey = 1; // runtime バックバッファ
            if (config.renderSceneToBackbuffer) {
                // --render-bench-cut-frame: 指定フレーム以降、描画側だけカメラを横へ飛ばす (検証用)。
                // 壁の裏にあった物が急に見える = オクルージョンの履歴が全部外れるカメラカット。
                // CameraOverride は描画だけの上書きで、シーンのカメラ (sim) には触れない
                CameraOverride benchCut;
                const CameraOverride* cutOverride = nullptr;
                if (config.renderBenchCutFrame >= 0
                    && ctx.frameIndex >= static_cast<uint64_t>(config.renderBenchCutFrame)) {
                    // render_bench の壁 (z=15) の裏のグリッドを、右手前の斜めから見る位置
                    const DirectX::XMVECTOR eye = DirectX::XMVectorSet(45.0f, 8.0f, 35.0f, 1.0f);
                    const DirectX::XMVECTOR at = DirectX::XMVectorSet(0.0f, 2.0f, 70.0f, 1.0f);
                    DirectX::XMStoreFloat4x4(
                        &benchCut.view,
                        DirectX::XMMatrixLookAtLH(eye, at, DirectX::XMVectorSet(0, 1, 0, 0)));
                    DirectX::XMStoreFloat3(&benchCut.position, eye);
                    benchCut.fovYDeg = 60.0f;
                    benchCut.nearZ = 0.1f;
                    benchCut.farZ = 400.0f;
                    cutOverride = &benchCut;
                }
                // M101: CameraOwner 付きのカメラは、このマシンのレーンのものだけ描く
                renderSystem.SetViewLane(netInfo.localPlayer);
                renderSystem.Render(scene.GetWorld(), device, *activePath, shaderManager, resources,
                                    target, cutOverride, &particleSystem, &vfxRenderer);
                // M21: ゲーム内 UI を backbuffer に重ねる (Runtime 経路)。マウスは hover 表示用。
                // ワールド追従 UI は直近 Render のカメラ (補間済み・ジッタ無し) + prevWorld で
                // 3D パスと同じ絵の位置に射影する
                uilayout::UIWorldContext uiWc;
                uiWc.viewProj = renderSystem.lastViewProjNoJitter;
                uiWc.prevWorld = renderSystem.prevWorld;
                uiWc.alpha = renderSystem.interpAlpha;
                uiRenderer.Render(scene.GetWorld(), device, shaderManager, resources, target.rtv,
                                  target.width, target.height, &scene.UI(),
                                  renderSystem.lastCamValid ? &uiWc : nullptr);
            } else {
                // ImGui 描画の下地としてクリアのみ
                ID3D11DeviceContext* dc = device.Context();
                dc->OMSetRenderTargets(1, &target.rtv, target.dsv);
                D3D11_VIEWPORT vp = {};
                vp.Width = static_cast<float>(target.width);
                vp.Height = static_cast<float>(target.height);
                vp.MaxDepth = 1.0f;
                dc->RSSetViewports(1, &vp);
                dc->ClearRenderTargetView(target.rtv, target.clearColor);
                dc->ClearDepthStencilView(target.dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
            }

            timings.renderMs = static_cast<float>((clock.Now() - tRender) * 1000.0);
            // GPU 時間の申告 (プロファイラの履歴用)。エディタのビュー描画も OnRenderViews で済んでいる
            renderSystem.ReportGpuTimings();
            {
                const ParticleStats gpuParticles = particleSystem.Gpu().Stats();
                prof::ReportGpu("particles", gpuParticles.updateMs, gpuParticles.aliveTotal > 0);
            }
            prof::SetMemTag(prof::MemTag::EditorUi);
            const double tImGui = clock.Now();

            // ---- フェーズ 8: ImGui 描画 / Present ----
            if (imguiEnabled) {
                imgui.BeginFrame();
                app.OnImGui(ctx);
                imgui.EndFrame();
            }
            timings.imguiMs = static_cast<float>((clock.Now() - tImGui) * 1000.0);
            prof::SetMemTag(prof::MemTag::General);
            if (!config.screenshotPath.empty()) {
                if (config.screenshotEvery > 0) {
                    if (ctx.frameIndex > 0
                        && ctx.frameIndex % static_cast<uint64_t>(config.screenshotEvery) == 0) {
                        wchar_t numbered[1024];
                        swprintf_s(numbered, L"%s.%05llu.png", config.screenshotPath.c_str(),
                                   static_cast<unsigned long long>(ctx.frameIndex));
                        swapChain.SaveBackbufferPng(numbered);
                    }
                } else if (ctx.frameIndex == static_cast<uint64_t>(config.screenshotFrame)) {
                    swapChain.SaveBackbufferPng(config.screenshotPath);
                }
            }
            // ---- 描画統計のダンプ (M90a、--render-stats-dump) ----
            // ★Present の後 = このフレームの Render が積んだ統計と GPU 時間が出そろっている。
            //   次フレームの prof::BeginFrame が消す前に読む。書いたら終了する
            if (!config.renderStatsDumpPath.empty()
                && ctx.frameIndex == static_cast<uint64_t>(config.screenshotFrame)) {
                const RenderStatsDump dump = CollectRenderStatsDump(
                    renderSystem, ctx.frameIndex, static_cast<uint32_t>(target.width),
                    static_cast<uint32_t>(target.height));
                if (WriteRenderStatsDump(config.renderStatsDumpPath, dump)) {
                    MYE_LOG_INFO("[render-stats] frame %llu -> %s", static_cast<unsigned long long>(ctx.frameIndex),
                                 WideToUtf8(config.renderStatsDumpPath).c_str());
                } else {
                    MYE_LOG_ERROR("[render-stats] could not write %s",
                                  WideToUtf8(config.renderStatsDumpPath).c_str());
                    exitCode = 6;
                }
                running = false;
            }
            // ---- 反射プローブのベイク (M56e、--probe-bake) ----
            // ★スクショ保存の**後**に置く。ベイクは RTV / ビューポート / ラスタライザを
            //   総取り替えするので、撮影より前でやるとその日の PNG が説明のつかない形で
            //   変わりうる。ここなら残るのは Present だけ = 撮影経路と完全に独立
            if (probeBaker && !probeBaked
                && ctx.frameIndex == static_cast<uint64_t>(config.probeBakeFrame)) {
                probeBaked = true; // 成否によらず 1 回で打ち切る (自動リトライは決定性の敵)
                // ---- M56f: シーンのプローブを全部焼いて描画へ載せる (--probe-bake-all) ----
                // ★焼いた束の**面の向き**は M56e と同じ継ぎ目比で機械判定する。ここを
                //   省くと「複数プローブを配列へ詰め替える」段が無検査になり、スライスの
                //   取り違え (プローブ A の絵が B の箱で出る) が絵からしか分からなくなる
                if (config.probeBakeAll) {
                    if (probeBaker->BakeAll(scene.GetWorld(), device, forwardPath, shaderManager,
                                            resources, probeArray)) {
                        renderSystem.reflectionProbes = &probeArray.set;
                        for (size_t pi = 0; pi < probeArray.probes.size(); ++pi) {
                            std::vector<float> faces;
                            int faceSize = 0;
                            ProbeSeamStats seam;
                            if (!ProbeReadFaces(device, probeArray.probes[pi], faces, faceSize)
                                || !ProbeSeamCheck(faces, faceSize, seam)) {
                                MYE_LOG_ERROR("[probe] readback failed (probe %zu)", pi);
                                exitCode = 5;
                                continue;
                            }
                            const bool seamOk = seam.seamRatio < kProbeSeamRatioLimit;
                            MYE_LOG_INFO("[probe] probe %zu at (%.2f, %.2f, %.2f): seam %s, "
                                         "ratio %.3f (limit %.2f)",
                                         pi,
                                         static_cast<double>(probeArray.probes[pi].position.x),
                                         static_cast<double>(probeArray.probes[pi].position.y),
                                         static_cast<double>(probeArray.probes[pi].position.z),
                                         seamOk ? "PASS" : "FAIL",
                                         static_cast<double>(seam.seamRatio),
                                         static_cast<double>(kProbeSeamRatioLimit));
                            if (!seamOk) {
                                exitCode = 5;
                            }
                            // PNG は先頭 1 個だけ (目視の口。残りは上の比が受け持つ)
                            if (pi == 0) {
                                ProbeWriteFacesPng(faces, faceSize,
                                                   config.probeBakePng.empty()
                                                       ? std::wstring(L"tests\\actual\\probe_faces.png")
                                                       : config.probeBakePng);
                            }
                        }
                    } else {
                        exitCode = 5;
                    }
                }
                BakedProbe probe;
                const DirectX::XMFLOAT3 pos = { config.probeBakePos[0], config.probeBakePos[1],
                                                config.probeBakePos[2] };
                // ★キャプチャは **Forward パス固定**。Deferred で撮ると共有 GBuffer 5 枚が
                //   128^2 へ縮んで次フレームに戻される (メイン描画の TAA / SSR 履歴を巻き添えに
                //   する) うえ、プローブの 128^2 に SSAO も SSR も意味が無い
                if (!config.probeBake) {
                    // --probe-bake-all だけ指定された = 位置指定の 1 個焼きは走らせない
                } else if (probeBaker->Bake(scene.GetWorld(), device, forwardPath, shaderManager,
                                            resources, pos, 0.1f, 500.0f, probe)) {
                    std::vector<float> faces;
                    int faceSize = 0;
                    ProbeSeamStats seam;
                    if (ProbeReadFaces(device, probe, faces, faceSize)
                        && ProbeSeamCheck(faces, faceSize, seam)) {
                        const std::wstring png = config.probeBakePng.empty()
                            ? std::wstring(L"tests\\actual\\probe_faces.png")
                            : config.probeBakePng;
                        ProbeWriteFacesPng(faces, faceSize, png);
                        // 「継ぎ目の段差 / 面の中の段差」が 1 前後なら面の向きは合っている。
                        // max は輪郭が継ぎ目をまたぐだけで跳ねるので参考値にとどめる
                        const bool seamOk = seam.seamRatio < kProbeSeamRatioLimit;
                        MYE_LOG_INFO("[probe] seam check %s: ratio %.3f (limit %.2f) = "
                                     "seam %.5f / interior %.5f, max seam %.4f, "
                                     "%d samples, mean luma %.4f",
                                     seamOk ? "PASS" : "FAIL",
                                     static_cast<double>(seam.seamRatio),
                                     static_cast<double>(kProbeSeamRatioLimit),
                                     static_cast<double>(seam.meanSeamDiff),
                                     static_cast<double>(seam.meanInteriorDiff),
                                     static_cast<double>(seam.maxSeamDiff), seam.samples,
                                     static_cast<double>(seam.meanLuma));
                        if (!seamOk) {
                            exitCode = 5; // 5 = プローブの面が合っていない (4 = desync と区別)
                        }
                    } else {
                        MYE_LOG_ERROR("[probe] readback failed");
                        exitCode = 5;
                    }
                } else {
                    exitCode = 5;
                }
            }
            const double tPresent = clock.Now();
            presentHr = swapChain.Present(config.vsync);
            timings.presentMs = static_cast<float>((clock.Now() - tPresent) * 1000.0);
            if (config.startHidden && !mainWindowShown) {
                window.Show();
                mainWindowShown = true;
                reportStartupStage(StartupStage::Ready);
                if (config.startupObserver) {
                    config.startupObserver->OnReady();
                }
            }
            frameLimiter.Wait(clock); // 上限があれば次のフレームの時刻まで待つ (Present の待ちの後)
        } else {
            Sleep(10); // 最小化中はスピンしない
        }

        // ---- デバイス消失の検出 (M88) ----
        // 検出点は Present の HRESULT とフレーム末の GetDeviceRemovedReason の 2 つだけ。
        // 消えた後は D3D を呼ばない (デバッグメッセージの回収も含む)
        const int32_t removedReason = device.DeviceRemovedReason();
        const bool deviceRemoved = SwapChain::IsDeviceLostResult(presentHr) || removedReason != 0;
        if (!deviceRemoved) {
            device.PumpDebugMessages(); // D3D 検証メッセージをログへ (Debug のみ)
        }
        // 疑似消失は各フレーム番号で 1 回ずつだけ発火する (復旧後に毎フレーム再発しない)
        bool simulatedLost = false;
        while (simulatedLostNext < config.simulateDeviceLostFrames.size()
               && ctx.frameIndex >= static_cast<uint64_t>(config.simulateDeviceLostFrames[simulatedLostNext])) {
            simulatedLost = true;
            ++simulatedLostNext;
        }
        if (ctx.requestSimulatedDeviceLost) {
            ctx.requestSimulatedDeviceLost = false;
            simulatedLost = true;
        }
        // --simulate-device-lost-after-join: 参加後の sim tick で 1 回だけ。参加の時刻が実行ごとに違うので、フレーム番号では指せない
        if (!simulatedLostAfterJoinFired && config.simulateDeviceLostAfterJoinTicks >= 0 && clientEnabled
            && clientHasJoined && clientSession.Running()
            && clientRunner.TickIndex()
                >= clientFirstTick + static_cast<uint64_t>(config.simulateDeviceLostAfterJoinTicks)) {
            simulatedLostAfterJoinFired = true;
            simulatedLost = true;
        }
        if (deviceRemoved || simulatedLost) {
            lostInfo = DeviceFatalInfo();
            lostInfo.simulated = simulatedLost && !deviceRemoved;
            lostInfo.presentHr = presentHr;
            lostInfo.removedReason = removedReason;
            lostInfo.interactive = config.maxFrames <= 0 && !config.IsCaptureRun()
                && config.replayRecordPath.empty() && config.replayVerifyPath.empty()
                && config.timeTravelProbeTicks <= 0 && config.whatIfProbeTicks <= 0;
            MYE_LOG_ERROR("[device] lost at frame %llu: present hr=0x%08lX, removed reason=0x%08lX%s",
                          static_cast<unsigned long long>(ctx.frameIndex),
                          static_cast<unsigned long>(presentHr),
                          static_cast<unsigned long>(removedReason),
                          lostInfo.simulated ? " (simulated)" : "");
            // 次フレーム頭の復旧まで描画しない (このフレームの残りは何も無い)。tick は進める
            deviceLost = true;
        }

        timings.frameMs = static_cast<float>(dt * 1000.0);
        ctx.timings = timings;
        {
            prof::FramePhases phases;
            phases.reloadMs = timings.reloadMs;
            phases.tickMs = timings.tickMs;
            phases.renderMs = timings.renderMs;
            phases.imguiMs = timings.imguiMs;
            phases.presentMs = timings.presentMs;
            phases.ticks = timings.ticksThisFrame;
            prof::SetFramePhases(phases, ctx.frameIndex, ctx.tickIndex);
        }

        ++ctx.frameIndex;
        if (config.maxFrames > 0 && ctx.frameIndex >= static_cast<uint64_t>(config.maxFrames)) {
            MYE_LOG_INFO("maxFrames (%lld) reached, exiting", static_cast<long long>(config.maxFrames));
            running = false;
        }
        if (ctx.requestExit) {
            running = false;
        }
    }

    // ---- 終了 (起動の逆順) ----
    input.ApplyVibration(0.0f, 0.0f); // M51h: 終了後に振動を残さない
    // M64a: 終了後にカーソルを掴んだまま / 隠したままにしない。
    // ★ShowCursor は内部カウンタなので、ここを飛ばすと**デスクトップ全体で**
    //   カーソルが消えたままになる (プロセスが死んでも OS は数え直さない)
    input.ApplyCursorLock(window.Hwnd(), false);
    app.OnShutdown(ctx);
    // M65d: 実体 (acoustic) は renderSystem より後に宣言されている = 先に死ぬ。
    // 描画はもう止まっているので実害は無いが、「所有者が死ぬ前に参照を切る」を
    // 1 箇所で守っておく (reflectionProbes と同じ規約)
    renderSystem.acousticField = nullptr;
    renderSystem.disturbance = nullptr;
    renderSystem.disturbanceWorld = nullptr;
    // M41 / M60f / M80c / M59a1 / M59i: sim のライブラリ注入 (各ライブラリ破棄前に必ず外す)
    UninstallSimLibraries();
    modalsound::Install(nullptr); // M76e (modalSounds 破棄前に必ず外す)
    modalSounds.Shutdown(); // ワーカー join (TextureLibrary::AsyncWorker と同じ流儀)
    AssetDatabase::UninstallKeyResolver(); // M30c (assetDatabase 破棄前に必ず外す)
    vfxRenderer.Shutdown(); // M29c
    uiRenderer.Shutdown();  // M21
    audioSystem.Shutdown(); // M19: source voice + XAudio2 を破棄 (host より先でも後でも可)
    jobs::System().Shutdown(); // M25: ワーカー join
    particleSystem.Shutdown();
    scriptHost.Shutdown();
    managedHost.Shutdown();
    computeAbi.Shutdown(); // D3D リソースは device.Shutdown より前に手放す
    computeService.ReleaseGpu();
    reloadHub.Shutdown();
    deferredPath.Shutdown();
    forwardPath.Shutdown();
    imgui.Shutdown();
    swapChain.Shutdown();
    device.Shutdown();
    window.Destroy();
    if (netEnabled) {
        // ★抜ける前に最後の入力を撃ち切る。相手はこちらの最後の数 tick をまだ受け取って
        //   いないかもしれず、黙って終了すると相手だけが stall タイムアウトで落ちる
        net.Finish();
        if (netRollbackActive) {
            // M52i: ロールバックの実測値。予測が当たっていれば rollbacks は 0 に近づき、
            // ロスや相手の遅れが増えるほど伸びる = 回線品質の一次データにもなる
            MYE_LOG_INFO("[net] rollback: %llu rollback(s) / %llu re-simulated tick(s) / "
                         "max depth %llu / %llu predicted tick(s) / snapshots %.1f MB / "
                         "confirmed up to tick %llu",
                         static_cast<unsigned long long>(netRb.RollbackCount()),
                         static_cast<unsigned long long>(netRb.RollbackTicks()),
                         static_cast<unsigned long long>(netRb.MaxRollbackDepth()),
                         static_cast<unsigned long long>(netRb.PredictedTicks()),
                         static_cast<double>(netRb.SnapshotBytes()) / (1024.0 * 1024.0),
                         static_cast<unsigned long long>(netRb.ConfirmedTick()));
            // M16: 再シムが 1 フレーム (16.6 ms) に収まるかの実測
            const uint64_t rbCount = netRb.RollbackCount();
            MYE_LOG_INFO("[net] resim: total %.1f ms / avg %.2f ms per rollback / max %.2f ms (depth %llu) / "
                         "max %.3f ms per tick",
                         netResimTotalMs, rbCount > 0 ? netResimTotalMs / static_cast<double>(rbCount) : 0.0,
                         netResimMaxMs, static_cast<unsigned long long>(netResimMaxDepth), netResimMaxPerTickMs);
        }
        if (netDesync) {
            MYE_LOG_ERROR("[net] session ended on a DESYNC at tick %llu",
                          static_cast<unsigned long long>(netDesyncTick));
        }
    }
    if (clientEnabled && clientSocket.IsOpen()) {
        if (!clientDropped) {
            clientSession.Close(ClientNowMs()); // Bye (予約を早く解放できる)。落ちた扱いのときは送らない
        }
        const NetRollback& rb = clientRunner.Rollback();
        const ClientSimRunnerStats& rs = clientRunner.Stats();
        MYE_LOG_INFO("[client] rollback: %llu rollback(s) / %llu re-simulated tick(s) / max depth %llu / %llu "
                     "predicted tick(s) / %llu resim(s) across system events / confirmed up to tick %llu",
                     static_cast<unsigned long long>(rb.RollbackCount()), static_cast<unsigned long long>(rb.RollbackTicks()),
                     static_cast<unsigned long long>(rb.MaxRollbackDepth()), static_cast<unsigned long long>(rb.PredictedTicks()),
                     static_cast<unsigned long long>(rs.resimsAcrossEvents),
                     static_cast<unsigned long long>(clientRunner.ConfirmedTick()));
        // M16: 再シムが 1 フレーム (16.6 ms) に収まるかの実測
        MYE_LOG_INFO("[client] resim: %llu call(s) / total %.1f ms / avg %.2f ms / max %.2f ms (depth %llu) / "
                     "max %.3f ms per tick",
                     static_cast<unsigned long long>(rs.resimCalls), rs.resimMsTotal,
                     rs.resimCalls > 0 ? rs.resimMsTotal / static_cast<double>(rs.resimCalls) : 0.0, rs.resimMsMax,
                     static_cast<unsigned long long>(rs.resimMaxDepth), rs.resimMsMaxPerTick);
        MYE_LOG_INFO("[client] session:%llu tick(s) run, %llu catch-up, %llu stall(s), %llu snapshot(s) applied, "
                     "%llu resync request(s), %llu desync(s), packets in/out %llu/%llu",
                     static_cast<unsigned long long>(rs.ticksRun), static_cast<unsigned long long>(rs.catchUpTicks),
                     static_cast<unsigned long long>(rs.stalls), static_cast<unsigned long long>(rs.snapshotsApplied),
                     static_cast<unsigned long long>(clientSession.Stats().resyncs),
                     static_cast<unsigned long long>(rs.desyncs),
                     static_cast<unsigned long long>(clientSession.Stats().packetsIn),
                     static_cast<unsigned long long>(clientSession.Stats().packetsOut));
        clientSocket.Close();
    }
    if (online) {
        onlineSession.Update(); // 直前の Bye を中継へ流す (届かなくてもサーバのタイムアウトで同じ結果になる)
        online->Tick();
        onlineSession.Leave();  // ホストなら Server.exe も止める
        online->Shutdown();
    }
    if (recorder.IsActive()) {
        recorder.Finish(); // maxFrames 等で先に抜けた場合も書き出す
    }
    // M68a: 音響 × オーディオの run 総括。**probeMsAvg だけは run-to-run 比較から除く**
    // (実時間なので機種と負荷で動く)。それ以外は同じコマンドなら一致するはずの値。
    // ★ticks == 0 のときは 1 行も出さない — --no-audio では Update が丸ごと return して
    //   統計が 1 つも進まないので、「ヘッドレスはゼロコスト」を出力でも示す
    if (config.acousticAudioLogTicks > 0 && audioSources.AcousticStats().ticks > 0) {
        const AcousticAudioStats& acs = audioSources.AcousticStats();
        MYE_LOG_INFO("[acaudio] summary: ticks=%llu rebuilds=%d boxCells=%d probeMsAvg=%.3f "
                     "shaped=%d classes D/T/O/B=%d/%d/%d/%d shots=%d skipped=%d unknownKey=%d "
                     "dropped=%d room=%.2f playFailed=%d",
                     static_cast<unsigned long long>(acs.ticks), acs.rebuilds, acs.boxCells,
                     static_cast<double>(acs.ProbeMsAvg()), acs.shaped, acs.classCount[0],
                     acs.classCount[1], acs.classCount[2], acs.classCount[3], acs.shots,
                     acs.shotsSkipped, acs.shotsUnknownKey, acs.shotsDropped,
                     static_cast<double>(acs.roomT), acs.shotsPlayFailed);
    }
    // M76f: Deep-Modal 衝突音の run 総括。**bakeMsAvg だけは run-to-run 比較から除く**
    // (実時間なので機種と負荷で動く)。--no-audio では impacts も 0 のまま = 1 行も出ない
    if (config.modalAudioLogTicks > 0 && audioSources.ModalStats().impacts > 0) {
        const ModalAudioStats& ms = audioSources.ModalStats();
        MYE_LOG_INFO("[modal] summary impacts=%d played=%d notReady=%d cooldown=%d belowMin=%d "
                     "dropped=%d poolFull=%d playFailed=%d bakes=%d bakeMsAvg=%.3f",
                     ms.impacts, ms.played, ms.notReady, ms.cooldown, ms.belowMin, ms.dropped,
                     ms.poolFull, ms.playFailed, ms.bakes, static_cast<double>(ms.BakeMsAvg()));
    }
    if (config.rtDebugMode != rtdebug::kOff || config.rtGi || config.rtShadow || config.rtRefl) {
        // M46b: BVH の規模とソフトウェアトラバーサルの実測値 (性能ゲートの一次データ)。
        // M67d: restir = ReSTIR の 2 パス目 (off なら 0.000)。初期 reservoir の書き出しは
        // 反射レイと同じディスパッチなので refl 側に含まれる
        MYE_LOG_INFO("[rt] mode %d: %d instances / %d triangles / build %.3f ms (CPU) / "
                     "trace %.3f ms / gi %.3f ms / temporal %.3f ms / svgf %.3f ms / "
                     "shadow %.3f ms (+ filter %.3f ms) / refl %.3f ms (+ denoise %.3f ms) "
                     "/ restir %.3f ms (GPU, last frame)",
                     config.rtDebugMode, renderSystem.RtInstanceCount(),
                     renderSystem.RtTriangleCount(), renderSystem.RtBuildCpuMs(),
                     renderSystem.RtDebugGpuMs(), renderSystem.RtGiGpuMs(),
                     renderSystem.RtTemporalGpuMs(), renderSystem.RtSvgfGpuMs(),
                     renderSystem.RtShadowGpuMs(), renderSystem.RtShadowFilterGpuMs(),
                     renderSystem.RtReflGpuMs(), renderSystem.RtReflDenoiseGpuMs(),
                     renderSystem.RtRestirGpuMs());
    }
    if (config.ssr) {
        // M56d: SSR の実測 (ヘッドレス撮影で数字を残す唯一の口。理由は下の [hzb] と同じ)。
        // HZB も一緒に出す — SSR の総コストは「ピラミッド構築 + トレース」の和で、
        // WARP でどちらが支配項かはこの 2 つを並べないと分からない
        MYE_LOG_INFO("[ssr] --ssr: trace %.3f ms + hzb %.3f ms (GPU, last frame)",
                     renderSystem.SsrGpuMs(), renderSystem.HzbGpuMs());
    }
    if (probeBaker) {
        // ★「--frames が baked フレームに届かず 1 度も焼かなかった」を黙って緑にしない。
        //   ベイクは 1 フレームの中で完結するので、走らなかった = 指定が噛み合っていない
        if (!probeBaked) {
            MYE_LOG_ERROR("[probe] --probe-bake never fired (frame %d was not reached; "
                          "%llu frames ran)",
                          config.probeBakeFrame, static_cast<unsigned long long>(ctx.frameIndex));
            exitCode = 5;
        } else {
            MYE_LOG_INFO("[probe] bake %.1f ms (CPU, one shot)", probeBaker->LastBakeCpuMs());
        }
        // M56f: 束を捨てる前に指している側を必ず外す (ぶら下がりポインタ)。
        // 描画はもう止まっているので順序が効くわけではないが、「所有者が死ぬ前に
        // 参照を切る」を 1 箇所で守っておかないと、後でここに描画が挟まったときに死ぬ
        renderSystem.reflectionProbes = nullptr;
        probeArray.Clear();
        probeBaker->Shutdown();
    }
    if (config.hzbDebug != 0) {
        // M56c: HZB の実測 (SSR (M56d) が「加速構造の元が取れるか」を判断する一次データ)。
        // ProfilerWindow は GUI がある経路にしか無いので、ヘッドレス撮影で数字を残す口が
        // ここしかない。値は最後に描いたフレームの全段ディスパッチ合計
        // 表示段は DeferredPath 側で段数に頭打ちされるので、ここでは指定値をそのまま出す
        // (「10 段しか無いのに 11 を指定した」が数字から読めるようにするため)
        MYE_LOG_INFO("[hzb] --hzb-debug %d: build %.3f ms (GPU, last frame)", config.hzbDebug,
                     renderSystem.HzbGpuMs());
    }
    if (stressCount > 0) {
        // 1 枚のバイト数と往復の実測 (M52e のリング枚数 / M52i のロールバック予算の一次データ)
        MYE_LOG_INFO("[snapshot] %llu round-trips: %zu bytes/snapshot, "
                     "capture %.3f ms avg / restore %.3f ms avg",
                     static_cast<unsigned long long>(stressCount), stressBytes,
                     stressCaptureMs / static_cast<double>(stressCount),
                     stressRestoreMs / static_cast<double>(stressCount));
    }
    if (crashRing.Enabled()) {
        // 1 本の .rep がどこまで小さく収まっているかの一次データ (バンドルの上限見積り)
        MYE_LOG_INFO("[crash] rep ring: %llu snapshots taken, last image %zu bytes "
                     "(snapshot %zu + %llu ticks)",
                     static_cast<unsigned long long>(crashRing.SnapshotCount()),
                     crashRing.ImageBytes(), crashRing.SnapshotBytes(),
                     static_cast<unsigned long long>(crashRing.RecordCount()));
    }
    if (tickHashCount > 0) {
        MYE_LOG_INFO("[hash] tick-end world hash: %llu calls, %.3f ms total, %.3f ms average",
                     static_cast<unsigned long long>(tickHashCount), tickHashMs,
                     tickHashMs / static_cast<double>(tickHashCount));
    }
    MYE_LOG_INFO("Engine loop finished (%llu frames, %llu ticks)",
                 static_cast<unsigned long long>(ctx.frameIndex),
                 static_cast<unsigned long long>(ctx.tickIndex));
    // ハンドラを外すのは crashHandlerScope (RAII) の仕事 — ここでは何もしない
    return exitCode;
}

} // namespace mye
