#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Engine/Engine/Loop/StartupProgress.h"
#include "Engine/Engine/Rendering/CullingSettings.h"
#include "Engine/Engine/Session/SessionTypes.h"
#include "Engine/Platform/Input.h"

namespace mye {

class Win32Window;
class GraphicsDevice;
class SwapChain;
class Scene;
class FeelState;
class ShaderManager;
class RenderSystem;
class UIRenderer;
class VfxRenderer;
class IRenderPath;
class ReloadHub;
class ScriptHost;
class DllReloader;
class ManagedHost;
class ParticleSystem;
class PrefabLibrary;
class AnimationLibrary;
class ControllerLibrary;
class AssetDatabase;
class AudioSystem;
class AudioSourceSystem;
class ComputeAbiRunner;
namespace compute {
class ComputeService;
}
class SoundLibrary;
class MixerLibrary;
class InputActions;
class TimeTravel;
class BehaviorTreeSystem;
struct RenderResources;
struct NetRuntimeInfo;
class IOnlineService;
class OnlineSession;
enum class OnlineBackend : uint8_t;

struct EngineConfig {
    std::wstring title = L"MyEngine";
    int width = 1600;
    int height = 900;
    int64_t maxFrames = -1;  // >0 でそのフレーム数後に自動終了 (スモークテスト / CI 用)
    bool enableImGui = true; // false = エディタ UI 無し (Runtime.exe が使う)
    // true = 作成直後は非表示 (Editor スプラッシュ)。初回 Present の後に Show する
    bool startHidden = false;
    IStartupObserver* startupObserver = nullptr; // 起動段階の通知 (Editor スプラッシュ等)
    bool vsync = true;
    // 描画フレームの上限 (FrameLimiter)。-1 = project_settings.json の rendering.maxFps に従う、0 = 上限なし、
    // N = N fps まで (--max-fps N)。垂直同期を切った起動・撮影・--frames の起動では効かない
    int maxFps = -1;
    float clearColor[4] = { 0.08f, 0.09f, 0.11f, 1.0f };
    std::wstring screenshotPath; // 空でなければ screenshotFrame で PNG 保存 (検証用)
    int64_t screenshotFrame = 60;
    int64_t screenshotEvery = 0; // >0 で N フレーム毎に連番保存 (ライブ検証用)
    // --render-stats-dump (M90a): 空でなければ screenshotFrame のフレームを描いた直後に、ビュー別の描画統計と
    // GPU 時間を JSON で書いて終了する。決定的撮影・バッチ実行の扱いは --screenshot と同じ
    std::wstring renderStatsDumpPath;
    // --debug-draw-log <path> (M93e): DebugDrawLine の線分を tick ごとにテキストで追記する (sim とハッシュには無関係)。
    // 1 行 = "tick ax ay az bx by bz rrggbbaa" (ワールド座標、色は 0xRRGGBBAA の 16 進)
    std::wstring debugDrawLogPath;
    // 撮影 / 計測を目的としたバッチ実行か (--screenshot または --render-stats-dump)
    bool IsCaptureRun() const { return !screenshotPath.empty() || !renderStatsDumpPath.empty(); }
    // ---- 決定的スクショ (M52c)。背景: docs/history/engine-core.md「EngineLoop.h — EngineConfig」 ----
    // --screenshot 指定 (--shot-every を除く) で自動 on。dt を固定 tick 幅にし (frame 番号 == tick 番号)、
    // 非同期テクスチャのデコードを撮影前に待ち切る。--shot-realtime で実時間駆動へ戻す
    bool shotRealtime = false;
    // --font-embedded: UI のフォントアトラスを内蔵 8x8 (ASCII) に固定する (golden を機体の TTF から切り離す)
    bool fontEmbedded = false;
    // true: シーンをバックバッファへ直接描画 (Runtime / M1 デモ)。
    // false: 描画は app の OnRenderViews に委ねる (エディタは SceneView/GameView の RT へ描く)
    bool renderSceneToBackbuffer = true;

    // ---- ポストプロセス (M16) ----
    bool postFx = true;         // false で HDR 配管をバイパス (従来の直描き)
    int postFxTonemap = 1;      // 0=passthrough(配管検証) 1=ACES 2=Reinhard
    float postFxExposure = 1.0f;
    bool postFxBloom = true;
    float postFxBloomThreshold = 1.0f;
    float postFxBloomIntensity = 0.6f;
    bool postFxFxaa = true;
    // M55e: モーションブラー強度のグローバル既定 (--motion-blur N)。0 = off。
    // シーンカメラの CameraPostFx が勝ち、SceneView は常に 0
    float postFxMotionBlur = 0.0f;

    // ---- ジョブシステム (M25) ----
    bool useJobs = true; // false で全並列を直列化 (決定論ゲート / 計測比較用)

    // ---- sim 索引 (M51a) ----
    // false で World クエリキャッシュ / Scene fileId 索引を素通しする (切り分け用)。結果はビット同一
    bool useSimCache = true;

    // ---- アセットクックキャッシュ (M51b) ----
    // false で cache\cooked\ を使わず毎回フルパース (切り分け / A-B 計測用)。登録内容はビット同一
    bool useCookCache = true;

    // ---- Compute.ForEach (M91) ----
    // true で Fx のカーネルも CPU 版で走らせる (--compute-force-cpu)。State は常に CPU なので、sim の結果は変わらないはず (A/B 検証用)
    bool computeForceCpu = false;

    // ---- シェーダのバイトコードキャッシュ ----
    // false で cache\shaders\ を使わず毎回 D3DCompile (切り分け / A-B 計測用)。描画結果はビット同一
    bool useShaderCache = true;

    // ---- レイトレのデバッグ表示 (M46b、--rt-debug N)。Deferred のみ ----
    // 0=off 1=BVH ヒートマップ 2=ヒット法線 3=インスタンス ID 4=生 GI (1spp) 5=蓄積 GI
    // 6=履歴長 7=SVGF 後 8=推定分散。終了時に BVH の規模とトラバーサルの GPU 時間をログに出す
    int rtDebugMode = 0;
    // M55c: velocity バッファ (GBuffer RT4) の可視化 (--velocity-debug)。0=off。Deferred のみ
    int velocityDebug = 0;
    // M56c: HZB の可視化 (--hzb-debug N)。0=off / N=ミップ N-1 を表示。min-Z 表示は Deferred のみ
    // (--hzb-debug-max の max-Z 表示は Forward でも出る)。0 のときはピラミッドを組まない (--ssr が on なら組む)
    int hzbDebug = 0;
    // --hzb-debug-max: hzbDebug の表示をオクルージョン用 max-Z + 隠れた物の AABB にする
    bool hzbDebugMax = false;
    // GPU オクルージョンカリング (--no-occlusion で off)。Deferred / Forward の不透明 (影・半透明は対象外)。
    // 描かれる画素は off と同じ (A/B 比較と切り分け用)
    bool occlusionCulling = true;
    // 視錐台・距離・画面サイズのカリングの CLI 上書き (--no-frustum-culling / --no-distance-culling /
    // --no-size-culling / --cull-max-distance / --cull-min-screen-size)。occlusion は上の occlusionCulling が正本
    CullingCliOverrides cullingCli;
    // --cull-freeze-frame N: N フレーム目 (描画フレーム) でカリング用カメラを固定する。負 = しない。
    // --render-bench-cut-frame と組むと、固定した視点の判定のままカメラだけ動かせる
    int64_t cullFreezeFrame = -1;
    // --cull-debug: 落とした物の枠を理由別の色で重ねる (メニュー「落とした物を表示」の起動時の値)
    bool cullDebug = false;
    // メッシュ LOD (.meta で段を作ったモデルだけに効く)。--lod-bias F で詳細な段を長く使う (> 1) / 早く落とす (< 1)、
    // --lod-force N で段を固定 (-1 = 自動、N が無ければ最も粗い段)。A/B 比較と切り分け用
    float lodBias = 1.0f;
    int lodForce = -1;
    // アニメの距離間引き (URO、--no-uro で off)。画面で小さいスキンのパレットを数 tick に 1 回だけ作り直す。描画専用
    bool animUro = true;
    // --render-bench-cut-frame N: このフレーム以降、描画側のカメラ上書きでカメラを別の位置へ切り替える
    // (render_bench の検証用。sim には触れない)。負 = 切り替えない。
    // カット直後のフレームでオクルージョンの履歴が全部外れても欠けないことの確認に使う
    int64_t renderBenchCutFrame = -1;
    // M56d: SSR (--ssr)。Deferred のみ。シーンカメラの CameraPostFx.ssrOn が勝つ。on で HZB も組まれる
    bool ssr = false;
    // M56e: 反射プローブのシーンキャプチャ (--probe-bake X,Y,Z)。probeBakeFrame で 1 回だけ焼き、
    // 6 面を PNG に落とす。★自動ベイクにしない (撮影ごとに焼き上がりが変わり決定的撮影が壊れる)
    bool probeBake = false;
    float probeBakePos[3] = { 0.0f, 3.0f, 8.0f }; // --render-demo の反射パッチの真上あたり
    int probeBakeFrame = 3;                       // 撮影 (--shot-frame) と同じ既定
    std::wstring probeBakePng;                    // 空 = tests\actual\probe_faces.png
    // M56f: シーン中の ReflectionProbeComponent を全部焼いて描画へ載せる (--probe-bake-all)。
    // ★ベイクはスクショ保存の後に走る。撮影に映すならベイクのフレームを --shot-frame より前にする
    bool probeBakeAll = false;
    // M55d: TAA (--taa)。Deferred のみ。シーンカメラの CameraPostFx.taaOn が勝つ
    bool postFxTaa = false;
    // M46d: テンポラル蓄積 (--rt-no-temporal で off = 1spp 生のまま)。乱数列の freeze は
    // スクショ/リプレイ時に自動 on。--rt-freeze-seed で常時 on、--rt-anim-seed で自動 on を解除
    // (蓄積のデノイズ効果をスクショに写すには後者が要る)
    bool rtTemporal = true;
    bool rtFreezeSeed = false;
    bool rtAnimSeed = false;
    // M46e: SVGF 空間フィルタ (--rt-no-svgf で off)。rtTemporal=false では動かない
    bool rtSvgf = true;
    // M46f: レイトレ GI を最終画像へ合成する (--rt-gi)。Deferred のみ。off なら BVH の構築も転送も走らない
    bool rtGi = false;
    // 汎用タグによる RT の ON 規則の CLI 上書き (--rt-receiver-tags / --rt-scene-tags "0,3")。
    // RtTagRules の receiverOn / sceneOn だけを差し替え、OFF 規則はプロジェクト設定のまま。
    // *Set が false なら project_settings.json の "rayTracingTags"。設定へ書き戻さない
    bool rtReceiverTagsSet = false;
    uint64_t rtReceiverTagMask = 0;
    bool rtSceneTagsSet = false;
    uint64_t rtSceneTagMask = 0;
    // M46g: 平行光の影をレイトレで作る (--rt-shadow)。Deferred のみ
    bool rtShadow = false;
    // M46h: スペキュラ環境項をレイトレ反射で置き換える (--rt-refl)。Deferred のみ
    bool rtRefl = false;
    // M67d: ReSTIR 反射 (--rt-restir)。--rt-refl と併用する (単体ではデバッグ 12 / 14 以外何も起きない)。
    // off なら絵は M67d 以前とビット一致
    bool rtRestir = false;
    // M67f: 空間再利用。既定 off。--rt-restir-spatial で on / --rt-restir-no-spatial で明示 off。
    // どちらも --rt-restir を一緒に立てる
    bool rtRestirSpatial = false;
    // M67f: --rt-restir-visray。候補ごとに可視レイを撃つ (既定 off = 光漏れを許容)。
    // 可視レイはタップの中でしか撃たないので、--rt-restir と空間再利用も一緒に立てる
    bool rtRestirVisRay = false;
    // M67f: --rt-class-override N。全インスタンスの ReflectionClass を N に強制 (-1 = off)。
    // Material は書き換えない。ReSTIR とは独立なので --rt-restir は立てない
    int rtClassOverride = -1;
    // M57: フロクセル (--froxel)。Deferred/Forward + 地形 / スカイ / パーティクルに載る (既定 off)
    bool froxel = false;
    // M57c: --froxel-no-temporal。深度スライスジッタと履歴の混合を止める (A/B 用)
    bool froxelTemporal = true;
    // M57b/M57c: --froxel-dump N。N 回目の描画でグリッド全セルを読み戻し、統計と CPU 参照との
    // 突き合わせをログへ出す (負値 = 何もしない)。--froxel も一緒に立てる
    int froxelDumpFrame = -1;

    // M65d: --acoustic-dump N。N 回目の描画で残光ボリュームを読み戻し、CPU 側の配列とバイト単位で
    // 突き合わせてログへ出す (負値 = 何もしない)。他のフラグは立てない
    int acousticDumpFrame = -1;
    // 解析的な波面 (「描画だけ円」)。false (--no-acoustic-front) で残光だけの絵に戻す (A/B 用)
    bool acousticFront = true;

    // M68a: --acoustic-audio-log N。tick < N のあいだ voice と shot ごとに 1 行を標準出力へ出し、
    // 終了時に summary を足す (0 = 出さない)。--no-audio では 1 行も出ない
    int acousticAudioLogTicks = 0;

    // ---- パーティクルバックエンドの CLI 上書き (M57追補) ----
    // -1 = 未指定 (project_settings.json に従う) / 0 = CPU / 1 = GPU。
    // ★設定ファイルへ書き戻さない (撮影 1 回のために開発者の永続設定を変えない)
    int particleBackendOverride = -1;
    // --particle-compare: CPU/GPU を並走させ GPU 側を横にオフセットして並べる (spec 7.4)。永続化しない
    int particleCompareOverride = -1;

    // ---- Deep-Modal 推論バックエンド (M76e、--modal-backend <cpu|d3d11cs>) ----
    // "d3d11cs" は未実装 = ModalSoundLibrary::SetBackendByName が WARN + cpu へ縮退 (CLI は綴りだけ検査)
    std::wstring modalBackendName = L"cpu";

    // ---- Deep-Modal 衝突音 (M76f、--modal-audio-log N / --modal-sync-bake) ----
    // tick < N のあいだ 1 impact = 1 行を標準出力へ出し、終了時に summary を足す (0 = 出さない)。
    // --no-audio では 1 行も出ない
    int modalAudioLogTicks = 0;
    // Ready でないメッシュをその場で BakeSync() する ([modal] ログをワーカーの完了タイミングから切り離す)
    bool modalSyncBake = false;
    // --modal-wav-dump DIR: 合成した実クリップを 1 発ごとに `<dir>\shot_<tick>_<src>.wav` へ書く
    // (空 = off。BelowMin は書かない)
    std::wstring modalWavDumpDir;
    // --modal-face-probe: --modal-wav-dump と併用。最初に鳴った発音元の 6 面ぶんを合成し直して
    // `<dir>\probe_<mesh>_<face>.wav` にも書く (実衝突は常に重力方向の面にしか当たらないため)
    bool modalFaceProbe = false;

    // ---- グラフィックスドライバ (M52b) ----
    // true (--warp) で WARP を直接使う。false でも HARDWARE の生成に失敗すれば WARP へ自動フォールバック。
    // sim は CPU 専用なのでハッシュはドライバに依らない。golden は --warp 固定で撮る
    bool forceWarp = false;

    // ---- オーディオ (M45) ----
    // false (--no-audio) で XAudio2 を一切初期化しない (端末の無い CI / スクショ専用実行向け)
    bool audio = true;

    // ---- プロジェクト (M26) ----
    // 空 = 従来動作 (FindAssetsRoot で単一リポジトリレイアウトを探索)。
    // 非空 = <projectRoot>\assets をアセットルートにする (--project で注入)
    std::wstring projectRoot;

    // ---- 開発中の実行か (ABI v18 IsDevelopmentRun) ----
    // true = エディタ / --project 付きの Runtime、false = 配布物 (--project 無しの Runtime)。
    // Runtime は引数を読み終えてから projectRoot の有無で上書きする
    bool developmentRun = true;

    // ---- ウィンドウの表示モード (ABI v19 SetWindowMode) ----
    // true = 起動時に <saveDir>\display.json (無ければ project_settings.json の window.defaultMode) で開き、
    // スクリプトの要求で切り替えて保存する。Runtime.exe だけが立てる (エディタは要求を覚えるだけ)。
    // record/verify・--frames・--screenshot・ネット・プローブの実行では窓を動かさない
    bool applyWindowMode = false;

    // ---- リプレイ一貫性検証 (engine_spec.md 11.3) ----
    std::wstring replayRecordPath; // 空でなければ記録モード (replayTicks 分記録して終了)
    std::wstring replayVerifyPath; // 空でなければ検証モード (全 tick 照合、exit code 0/1)
    int64_t replayTicks = 600;     // 記録する tick 数 (60Hz で 10 秒)
    // M52d: --rep-snapshot。記録開始時点の sim 状態を .rep の先頭へ埋め込む (既定 off)。
    // 埋め込みがあれば検証側はシーンの中身に依存せず再生できる
    bool replayEmbedSnapshot = false;
    // --replay-fast: 記録も実時間と切り離して最速で回す (64 tick/frame)。.rep はバイト一致する。
    // 効くのは記録モード + replayTicks > 0 + 非ネットだけ。
    // ★バッチ専用。ライブ入力は 1 フレーム 1 回しか採らないので、手動記録では複数 tick が同じ入力を食う
    bool replayFast = false;

    // ---- ハッシュ差分診断 (M52a) ----
    // 空でなければ hashDumpTick の tick 末にフィールド単位ダンプを書き出す (どのモードでも効く)。
    // 検証中の MISMATCH では指定が無くても <rep>.tick<N>.actual.dump + <rep>.mismatch.txt を吐く
    std::wstring hashDumpPath;
    int64_t hashDumpTick = 0;

    // ---- スナップショット往復ストレス (M52d) ----
    // >0 で N tick ごとに「撮って戻して撮り直す」を tick 境界へ挟む。期待ハッシュは全一致するはず
    // (撮れるが戻らない項目を実データで炙り出す。replay_verify.bat が全ペアに掛ける)
    int64_t snapshotStress = 0;

    // ---- タイムトラベルの自動プローブ (M52e、--timetravel-selftest [N]) ----
    // >0 で「N tick 進める → N-K へシーク → 再シム → ハッシュが元の N と一致するか」を複数の K で
    // 実走し、exit code で返す。Editor では --autoplay と併用 (両 Main が自動で立てる)
    int64_t timeTravelProbeTicks = 0;
    // ---- 分岐 (What-if) の自動プローブ (M72b、--whatif-selftest [N]) ----
    // >0 で「戻って再開 → 同じ入力なら分岐が畳まれる → 編集してから再開 → 乖離 → 元の分岐へ
    // 切り替えると元の N と一致」を実走する。synthInput を自分で立てる。Editor では --autoplay と併用
    int64_t whatIfProbeTicks = 0;

    // ---- マルチプレイヤー入力レーン (M52g) ----
    // --local-players N (1..kMaxPlayers)。.rep の playerCount に入る。検証中は .rep 側の値が優先。
    // レーン n は XInput スロット n を見る (Input.h のレーン規約)
    int localPlayers = 1;
    // --synth-input: レーンごとに違う合成入力を流し込む (SynthLaneInput)。記録され検証でも再現する。
    // ★無いとヘッドレスの入力は全レーン恒常ゼロで、配線ミスが記録側と検証側で対称に起きて一致してしまう
    bool synthInput = false;
    // --ui-demo-input (M75f): --ui-demo のウィジェットを押す決定論の入力台本 (UiDemoScriptInput) を
    // レーン 0 に置く。記録され検証でも再現する。replay 8 ペア目の記録側にだけ渡す
    bool uiDemoInput = false;

    // ---- ネット対戦: UDP + 遅延ロックステップ (M52h) ----
    // NetRole の生値 (0=off / 1=host / 2=join / 4=専用サーバへ接続するクライアント)。Engine/Net の型を持ち込まないため int
    int netRole = 0;
    static constexpr int kNetRoleClient = 4; // 専用サーバへ接続するクライアント (NetRole::Client の生値。上の理由で型は持ち込まない)
    int netPort = 7777;            // --net-host PORT
    std::wstring netJoinTarget;    // --net-join HOST:PORT
    int netPlayers = 2;            // --net-players N (M52 は 2 人 P2P 固定)
    int netInputDelay = 3;         // --net-delay N (tick)。全 peer で一致必須
    int netLossPercent = 0;        // --net-loss N (入力パケットを故意に捨てる。検証用)
    // --allow-game-mismatch (M81c): GameLogic.dll の食い違いだけを WARN に落として接続を許す。
    // Debug と Release の混在検証用 (本番では使わない)。.rep の SessionConfig.configBits に残る
    bool allowGameMismatch = false;
    // ---- 専用サーバへ接続するクライアント (M81e、--net-connect HOST:PORT) ----
    // 接続先は netJoinTarget、netRole = 4。ネット越しの値は確定入力 (レーン入力 + システム入力) の形でだけ sim へ入る
    std::wstring netPlayerSessionId; // --player-session-id (ホスティングの認証。空 = 認証なし)
    uint64_t netPlayerId = 0;        // --net-player-id (再接続の主張。0 = 新規参加)
    // 検証用の仕掛け。どちらも「最初の参加スナップショットの tick から数えて N tick 後」(参加 tick は実行ごとに違うため)
    int64_t netDropAfterTicks = -1;  // --net-drop-after N: Bye を送らずに終了する (クラッシュ・回線断の再現)。-1 = 無効
    int64_t netPokeAfterTicks = -1;  // --net-poke-after N: その tick の末に sim 状態を 1 フィールド壊す (--net-poke-tick と同じ変異)

    // ---- オンライン (M93: ロビー・P2P 中継・ボイス。ホスト兼サーバ、ADR-031) ----
    // 実装の生成関数。Runtime の main が CreateOnlineService を入れる。Server.exe は入れない = EOS SDK の
    // import を Server へ持ち込まない (Engine.lib の中から生成関数を直接呼ぶと、リンクで引き込まれる)。
    // null、または project_settings.json の online.backend が none ならオンライン機能なし
    std::unique_ptr<IOnlineService> (*createOnlineService)(OnlineBackend) = nullptr;
    // --online-backend eos|local|none: project_settings.json の online.backend を上書きする (設定ファイルを触らずに試す)
    std::wstring onlineBackendOverride;
    bool onlineLobbyUi = true;            // false (--online-no-ui): ロビー窓を出さない (Runtime で ImGui を立てない)
    bool onlineAutoHost = false;          // --online-host: ログインできたらロビーを作ってホストになる
    std::wstring onlineAutoJoin;          // --online-join CODE: ログインできたらその参加コードのロビーへ入る
    std::string onlineJoinCodeOverride;   // --online-code CODE: --online-host の参加コードを固定する (検証用)
    // ホストの Server.exe に渡す起動シーンの引数 (Runtime の --scene <path> / --*-demo をそのまま)。空 = 既定の解決
    std::wstring onlineServerSceneArgs;

    // ---- 予測ロールバック + desync 検出 (M52i) ----
    // 既定 on。--net-no-rollback で素の遅延ロックステップ (そろうまで止まる) へ落とす (切り分け用)
    bool netRollback = true;
    // 確定 tick のハッシュを交換し、割れたら crash\desync_<tick>\ を吐いて停止する。
    // --net-no-halt-on-desync で警告だけにして走り続ける (観察用)
    bool netHaltOnDesync = true;
    // --net-poke-tick N: 意図的に desync を起こす。tick N の末にハッシュ順で最初のエンティティの
    // 位置 x へ +0.001 する。ネット非依存で効くので .rep の再生でも再現できる
    int64_t netPokeTick = -1;

    // ---- クラッシュバンドル (M52f) ----
    // 落ちたら <projectRoot|exeDir>\crash\<timestamp>\ に minidump + crash.rep + crash.txt + scene.json
    // を残す。既定 on。--no-crash-handler で外せる
    bool crashHandler = true;
    // --crash-hash-interval N: CrashRing の照合ハッシュ間隔。1 は毎 tick。
    int64_t crashHashInterval = 60;
    // --crash-test <av|purecall|terminate|invalidparam|stackoverflow>: crashTestTick の tick 本体へ
    // 入る直前に意図的に落とす
    int crashTest = 0;            // CrashTestKind の生値 (Platform への依存を持ち込まない)
    int64_t crashTestTick = 120;  // --crash-at-tick N

    // ---- デバイス消失の疑似発生 (M88、--simulate-device-lost <frame>[,<frame>...]) ----
    // 昇順の描画フレーム番号。各フレームの Present 判定で 1 回ずつ「デバイスが消えた」ことにする
    // (D3D11 には消失を即時に起こす API が無い。以降の経路は本物と同一)。空 = 無効
    std::vector<int64_t> simulateDeviceLostFrames;
    // --simulate-device-lost-fatal: 復旧を試みず致命停止へ進める (致命経路の自動テスト用)
    bool simulateDeviceLostFatal = false;
    // --simulate-device-lost-stale: 復旧の途中で旧デバイスの子を握らせ、参照数ゲート不合格 → 致命停止を通す
    bool simulateDeviceLostStale = false;
    // --simulate-device-lost-after-join <ticks>: 専用サーバのクライアントが参加した tick の N tick 後に 1 回だけ消失を偽装する。-1 = 無効
    int64_t simulateDeviceLostAfterJoinTicks = -1;
    // --simulate-device-recovery-delay-ms <ms>: 復旧のデバイス再作成の前で眠る (ネットのタイムアウトを越える検証用)。0 = 無効
    int simulateDeviceRecoveryDelayMs = 0;
};

// デバイス消失で続行できないときの終了コード (1 = 失敗 / 2 = 落とし損ね / 4 = desync / 5 = プローブと衝突しない値)
constexpr int kExitCodeDeviceLost = 6;

// フレーム計測 (Profiler ウィンドウ表示用)。EngineLoop が毎フレーム更新する
struct FrameTimings {
    float frameMs = 0.0f;   // フレーム全体
    float reloadMs = 0.0f;  // フェーズ 2 (ホットリロード)
    float tickMs = 0.0f;    // 全 tick (フェーズ 3-5,7)
    float renderMs = 0.0f;  // フェーズ 6 (シーン描画 + OnRenderViews)
    float imguiMs = 0.0f;   // フェーズ 8 の ImGui (構築 + 描画)
    float presentMs = 0.0f; // Present 呼び出し (vsync 待ちを含む)
    int ticksThisFrame = 0;
};

// アプリ側 (Editor / Runtime) がサブシステムへアクセスするための窓口
struct EngineContext {
    // オンラインのロビー (M93)。オンラインを使わない実行では null。Runtime のロビー窓だけが読む (sim の外)
    OnlineSession* online = nullptr;
    Win32Window* window = nullptr;
    GraphicsDevice* device = nullptr;
    SwapChain* swapChain = nullptr;
    Scene* scene = nullptr;             // アクティブシーン (EngineLoop が所有)
    ShaderManager* shaders = nullptr;
    RenderResources* resources = nullptr;
    RenderSystem* renderSystem = nullptr;
    UIRenderer* uiRenderer = nullptr;          // ゲーム内 UI (M21)。GameView / Runtime が重ね描画
    VfxRenderer* vfx = nullptr;                // Sprite/Trail/TextMesh (M29c)。RenderSystem に渡す
    IRenderPath* renderPath = nullptr;         // 現在アクティブなパス (書き換えると切替)
    IRenderPath* renderPathForward = nullptr;  // 選択肢: Forward
    IRenderPath* renderPathDeferred = nullptr; // 選択肢: Deferred
    ReloadHub* reloadHub = nullptr;
    ScriptHost* scriptHost = nullptr;
    DllReloader* dllReloader = nullptr;
    ManagedHost* managedHost = nullptr; // C# スクリプトホスト (CoreCLR)。未導入時は null/未 ready
    ParticleSystem* particles = nullptr;
    PrefabLibrary* prefabs = nullptr;   // 登録済みプレハブ (.prefab.json) — Editor / ReloadHub が使う
    AnimationLibrary* anims = nullptr;  // 登録済み AnimationClip (.anim.json)
    ControllerLibrary* controllers = nullptr; // 登録済み Animator Controller (.controller.json、M22)
    AssetDatabase* assetDb = nullptr;   // GUID/.meta サイドカー DB (M23)。パス⇄GUID 解決
    // オーディオ (M45)。★決定論レーン外の出力 sink。sim から再生位置や再生中判定を読み戻さない
    AudioSystem* audio = nullptr;
    SoundLibrary* sounds = nullptr;     // 登録済みサウンドアセット (.sound.json、M45c)
    // M68a: AudioSource/AudioListener の駆動系。統計を引くためだけに公開 (書き込み禁止)
    AudioSourceSystem* audioSources = nullptr;
    MixerLibrary* mixers = nullptr;     // 登録済みミキサー (.mixer.json、M45d)。アクティブは 1 本
    // スクリプト所有のコンピュートバッファ (ABI v21)。EngineLoop が所有する。エディタは Play の終了と
    // Play 中のシーン切替で Shutdown して回収するためだけに使う (スクリプトの LoadScene と同じ後始末)
    ComputeAbiRunner* computeAbi = nullptr;
    // M91d: Compute.ForEach のバッファ。エディタは Play の終了とシーン切替で ReleaseAllBuffers して回収するためだけに使う
    compute::ComputeService* computeService = nullptr;
    std::wstring assetsRoot;            // assets\ の絶対パス
    std::wstring projectRoot;           // プロジェクトルート (M26)。レガシー起動時は空
    std::wstring imguiIniPath;          // imgui.ini の解決済みパス (レガシー時は L"imgui.ini")
    // 入力レーン (M52g)。現フレームのスナップショット (tick 中も同一)。inputs[0] が従来の単一入力で
    // Input() はその別名。playerCount 以降のレーンは常にゼロ値
    InputSnapshot inputs[kMaxPlayers] = {};
    // 消費するレーン数 (1..kMaxPlayers)。★走行中は変えない (.rep の tick レコード長が変わる)
    uint32_t playerCount = 1;
    InputSnapshot& Input() { return inputs[0]; }
    const InputSnapshot& Input() const { return inputs[0]; }
    // システム入力 (M81b、参加・離脱)。inputs と同じく呼び出し側が確定させてから RunOneTick へ渡す。
    // hasSystemInput が偽のセッション (オフライン / P2P) では何もしない。
    // ★値は .rep の記録か確定入力を作るサーバからだけ入れる (実時間や受信順を直接入れない)
    SystemInputTick systemInput = {};
    bool hasSystemInput = false;
    // アクションマップ (M51d)。EngineLoop が所有し tick 頭に評価済み。actions.json が無ければ空マップ
    InputActions* inputActions = nullptr;
    // タイムトラベルのリング (M52e)。EngineLoop が所有し、シーク要求は tick 境界で捌く
    TimeTravel* timeTravel = nullptr;
    // M94: 手触りのエディタ用プレビュー表 (EngineLoop 所有)。★sim 状態ではない (ハッシュにもスナップショットにも
    //   入らない)。描画の評価でだけ sim の表 (Scene::Feel) と足し合わせる。エディタは PresentationOnly の desc だけを鳴らす
    FeelState* feelPreview = nullptr;
    // ビヘイビアツリーの実行状態 (M85j)。BT 窓と SceneView のライブ表示が読むだけ (書き込み禁止)
    const BehaviorTreeSystem* behaviorTree = nullptr;
    // ネットセッションの状態 (M52i)。EngineLoop が毎フレーム書く読み取り専用の POD。null = ネット無し。
    // ★中身は機種依存。sim 状態へ書き戻さない (NetRuntime.h)
    const NetRuntimeInfo* net = nullptr;
    // この tick でスクリプト層 (フェーズ 3/5) を実行するか。エディタが OnTick で設定する (Runtime は常に true)
    bool simulateScripts = true;
    // M94i: カメラの揺れ・キックを描画で切る (エディタの個人設定。sim の状態にも出力倍率にも触れない)
    bool feelMuteCamera = false;
    // EngineConfig::renderSceneToBackbuffer の写し (読み取り専用)。true の実行は viewKey 1 をバックバッファの
    // 描画に使うので、エディタの左右比較 (viewKey 1 を借りる) は使えない
    bool renderSceneToBackbuffer = true;
    // M111l: InputField の Ctrl+C / Ctrl+X でコピーされた文字列 (UTF-8)。sim (TickRunner) が書き、EngineLoop が
    // フレーム末にクリップボードへ書いて空に戻す。★sim 状態ではない (ハッシュにもスナップショットにも入らない。
    // 検証・ネット・撮影ではクリップボードへ書かずに捨てる)
    std::string uiClipboardOut;
    uint64_t frameIndex = 0;  // 描画フレーム数
    uint64_t tickIndex = 0;   // 累計固定 tick 数 (シミュレーション時間 = tickIndex * fixedDt)
    float fixedDt = 1.0f / 60.0f;
    FrameTimings timings;     // 前フレームの計測値
    bool requestExit = false;
    // true にすると、このフレーム末にデバイス消失を偽装する (エディタのメニュー。CLI の --simulate-device-lost と同じ経路)。
    // EngineLoop が読んだら false に戻す
    bool requestSimulatedDeviceLost = false;
    // 専用サーバのクライアント構成で、エディタの Stop などが「セッションを抜ける」ことを要求する。
    // EngineLoop が Bye を送って tick を止める (プロセスは終わらない)。それ以外の構成では読まれない
    bool netLeaveRequested = false;
    // エディタの Play 開始が「新しい sim セッションとして始める」ことを要求する。EngineLoop が次のフレーム頭
    // (= Play の最初の tick より前) で持ち越し状態を捨て (ResetSimCarryState)、tickIndex を 0 へ戻す。
    // これが無いと Play は Runtime.exe の起動と違う状態から始まる: tickIndex は編集中も進むので絶対 tick を
    // 見るスクリプトが開始直後に発火し、前の Play の接触ペアが残っていると OnTriggerEnter が出ない。
    // 記録 / 検証 / ネット中は tick 列がそれぞれの契約なので EngineLoop が無視する
    bool simSessionResetRequested = false;
};

// OnDeviceFatal へ渡す、デバイス消失の事実。HRESULT は生の値 (D3D 型を上へ出さない)
struct DeviceFatalInfo {
    int32_t presentHr = 0;       // 消失を検出した Present の HRESULT (0 = Present 以外で検出)
    int32_t removedReason = 0;   // GetDeviceRemovedReason の値 (疑似消失では 0)
    bool simulated = false;      // --simulate-device-lost による疑似消失
    // 復旧を試みたが続行できなかった理由 (None = 復旧を試みていない)。以下は理由ごとの付帯情報
    enum class Failure { None, StaleDeviceRefs, RecreateFailed, RebuildFailed, LostTooOften, SimulatedFatal };
    Failure failure = Failure::None;
    int32_t staleDeviceRefs = 0; // StaleDeviceRefs: 旧デバイスを握ったままの参照数
    int32_t recreateAttempts = 0; // RecreateFailed: 試した回数
    bool interactive = true;     // false = 人が見ていない実行 (--frames / --screenshot / replay 等)。ダイアログを出さない
};

class IEngineApp {
public:
    virtual ~IEngineApp() = default;
    virtual void OnStart(EngineContext&) {}
    virtual void OnTick(EngineContext&) {}        // 固定 tick 毎 (spec 5.3 フェーズ 3 スロット)
    virtual void OnRenderViews(EngineContext&) {} // フェーズ 6: 独自 RT への描画 (エディタの SceneView 等)
    virtual void OnImGui(EngineContext&) {}       // 描画フレーム毎 (spec 5.3 フェーズ 8)
    // フェーズ 8 の OnImGui の後、ImGui を画面へ描く前 (ImGui が有効なときだけ)。true を返したフレームは
    // WorldMatrix を更新し直してから OnRenderViewsLate を呼ぶ。ImGui の中の編集 (ギズモ等) を同じフレームの
    // 独自 RT の絵に載せるための口 (エディタの SceneView)。RT の作り直しはここでしない (ImGui が SRV を握っている)
    virtual bool WantsRenderViewsLate(EngineContext&) { return false; }
    virtual void OnRenderViewsLate(EngineContext&) {}
    virtual void OnShutdown(EngineContext&) {}
    // デバイス消失からの復旧 (M88)。Lost: アプリが持つ GPU オブジェクト (RT・ImTextureID 等) を
    // 手放す。旧デバイスは使えない (D3D を呼んではいけない)。Restored: 新デバイスで作り直す
    virtual void OnDeviceLost(EngineContext&) {}
    virtual void OnDeviceRestored(EngineContext&) {}
    // デバイス消失から続行できないとき、ループを抜ける直前に 1 回だけ呼ばれる。
    // D3D は呼ばないこと (消えたデバイスへ投げない)。保存とユーザーへの通知だけを行う
    virtual void OnDeviceFatal(EngineContext&, const DeviceFatalInfo&) {}
    // ゲームがマウスのクリックを受け取ってよい範囲。false = 制限なし (Runtime)。true なら範囲外の
    // マウスのボタン / ホイールをレーン 0 から捨て、カーソルロックも範囲の中央へ固定する。
    // エディタは Game ビューの画像を返す (w/h = 0 = どこも受け取らない)
    virtual bool GameMouseArea(InputRect&) { return false; }
    // ゲームがキーボードを持っているか。false の間は、貼り付け (Ctrl+V) を文字キューへ積まず、InputField の
    // コピーもクリップボードへ書かない (エディタで ImGui の文字入力欄が Ctrl+C / V を使っているとき二重にしない)。
    // 判定の値は前フレームまでのもの (メッセージの処理はフレーム頭)
    virtual bool GameOwnsKeyboard() { return true; }
};

// メインループ (engine_spec.md 5.3)。sim は 60Hz 固定 tick で、構造変更の適用は tick 末
// (正本: docs/adr/ADR-005)。フレーム構造:
//     1. 時間更新 / 入力スナップショット確定
//     2. ホットリロード適用 (セーフポイント)
//     [tick × N] 3. スクリプト Update → 4. システム → 5. LateUpdate → 7. 構造変更適用
//     6. シーン描画
//     8. ImGui 描画 / Present
class EngineLoop {
public:
    int Run(const EngineConfig& config, IEngineApp& app);
};

} // namespace mye
