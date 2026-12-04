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
    // --render-stats-dump: 空でなければ screenshotFrame のフレームを描いた直後に、ビュー別の描画統計と
    // GPU 時間を JSON で書いて終了する (M90a)。決定的撮影・バッチ実行の扱いは --screenshot と同じ
    std::wstring renderStatsDumpPath;
    // --debug-draw-log <path> (M93e、dogfooding #11): DebugDrawLine が積んだ線分を tick ごとにテキストで追記する。
    // ヘッドレス (--warp --no-audio) の記録 / 検証でも、スクリプトの射線や物理・AI の可視化を後から追えるようにする。
    // 描画レーンの写しなので sim とハッシュには一切関係しない (書いても書かなくても .rep は同じ)。
    // 1 行 = "tick ax ay az bx by bz rrggbbaa" (ワールド座標、色は 0xRRGGBBAA の 16 進)
    std::wstring debugDrawLogPath;
    // 撮影 / 計測を目的としたバッチ実行か (--screenshot または --render-stats-dump)
    bool IsCaptureRun() const { return !screenshotPath.empty() || !renderStatsDumpPath.empty(); }
    // ---- 決定的スクショ (M52c) ----
    // --screenshot 指定 (連番の --shot-every を除く) で**自動 on**。フレームの dt を実時間
    // ではなく固定 tick 幅に固定し (= frame 番号がそのまま tick 番号)、非同期テクスチャの
    // デコードを撮影前に待ち切る。これが無いと「1 フレームに何 tick 回ったか」と
    // 「テクスチャが間に合ったか」が実時間で変わり、同条件 2 回の PNG が一致しない
    // (M52c で実測)。--shot-realtime で従来の実時間駆動へ戻せる
    bool shotRealtime = false;
    // --font-embedded: UI のフォントアトラスを内蔵 8x8 (ASCII) に固定する。
    // golden PNG を「そのマシンに入っている TTF」から切り離すためのもので、
    // 英語版 Windows Server の CI ランナーには日本語 TTF が無い = 探索させると別の絵になる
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
    // シーンカメラに CameraPostFx があればそちらが勝ち、SceneView は常に強制 0。
    // これが無いと「既定 off の機能を撮影して確かめる」手段が Inspector 操作しかない
    float postFxMotionBlur = 0.0f;

    // ---- ジョブシステム (M25) ----
    bool useJobs = true; // false で全並列を直列化 (決定論ゲート / 計測比較用)

    // ---- sim 索引 (M51a) ----
    // false で World クエリキャッシュ / Scene fileId 索引を素通しして線形経路に落とす
    // (決定論ゲート / 障害切り分け用)。結果はキャッシュ有無でビット同一
    bool useSimCache = true;

    // ---- アセットクックキャッシュ (M51b) ----
    // false で cache\cooked\ を読み書きせず毎回フルパース (障害切り分け / A-B 計測用)。
    // 登録される内容はクック有無でビット同一 (CookedCacheSelfTest + replay_verify が保証)
    bool useCookCache = true;

    // ---- Compute.ForEach (M91) ----
    // true で Fx のカーネルも CPU 版で走らせる (--compute-force-cpu)。State は常に CPU なので、sim の結果は変わらないはず (A/B 検証用)
    bool computeForceCpu = false;

    // ---- シェーダのバイトコードキャッシュ ----
    // false で cache\shaders\ を読み書きせず毎回 D3DCompile (障害切り分け / A-B 計測用)。
    // バイトコードはコンパイル結果そのものなので、描画結果はキャッシュ有無でビット同一
    bool useShaderCache = true;

    // ---- レイトレのデバッグ表示 (M46b、--rt-debug N) ----
    // 0=off 1=BVH ヒートマップ 2=ヒット法線 3=インスタンス ID
    // 4=生 GI (1spp) 5=蓄積 GI 6=履歴長 (M46c/M46d) 7=SVGF 後 8=推定分散 (M46e)。
    // Deferred パスのみ効く。
    // 終了時に BVH の規模とトラバーサルの GPU 時間をログに出す (性能実測用)
    int rtDebugMode = 0;
    // M55c: velocity バッファ (GBuffer RT4) の可視化 (--velocity-debug)。0=off。
    // Deferred パスのみ効く。velocity の中身を直接見る目視口
    int velocityDebug = 0;
    // M56c: HZB (min-Z ピラミッド) の可視化 (--hzb-debug N)。0=off / N=ミップ N-1 を表示。
    // min-Z 表示は Deferred のみ (--hzb-debug-max の max-Z 表示は Forward でも出る)。**0 のときはピラミッドを組みもしない** (--ssr が on なら組む)。
    // 「本当に段が積めているか」を直接見る目視口
    int hzbDebug = 0;
    // --hzb-debug-max: hzbDebug の表示をオクルージョン用 max-Z + 隠れた物の AABB にする
    bool hzbDebugMax = false;
    // GPU オクルージョンカリング (--no-occlusion で off)。Deferred / Forward の不透明 (影・半透明は対象外)。
    // 描かれる画素は off と同じで、A/B 比較 (img-diff) と原因の切り分け用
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
    // M56d: SSR (--ssr)。**Deferred のみ** (GBuffer と HZB が前提)。
    // シーンカメラに CameraPostFx があればそちらの ssrOn が勝つ (TAA と同じ規則)。
    // on にすると HZB (min-Z ピラミッド) も一緒に組まれる
    bool ssr = false;
    // M56e: 反射プローブのシーンキャプチャ (--probe-bake X,Y,Z)。
    // probeBakeFrame でちょうど **1 回だけ** 焼き、6 面を PNG に落として面の向きを
    // 機械判定する。★自動ベイクにしない — 「見えたら焼く」にすると撮影ごとに焼き上がりが
    // 変わって決定的撮影 (M52c) が根元から壊れるため、常に明示指示だけで走らせる
    bool probeBake = false;
    float probeBakePos[3] = { 0.0f, 3.0f, 8.0f }; // --render-demo の反射パッチの真上あたり
    int probeBakeFrame = 3;                       // 撮影 (--shot-frame) と同じ既定
    std::wstring probeBakePng;                    // 空 = tests\actual\probe_faces.png
    // M56f: シーン中の ReflectionProbeComponent を**全部**焼いて描画へ載せる
    // (--probe-bake-all)。--probe-bake と同じく probeBakeFrame でちょうど 1 回だけ走る。
    // ★撮影に映したいならベイクのフレームを **--shot-frame より前**にすること —
    //   ベイクはスクショ保存の**後**に走るので、同じフレームを指定すると間に合わない
    bool probeBakeAll = false;
    // M55d: TAA (--taa)。**Deferred のみ** (画面速度が GBuffer RT4 にしかない)。
    // シーンカメラに CameraPostFx があればそちらの taaOn が勝つ (ポスプロ設定と同じ規則)
    bool postFxTaa = false;
    // M46d: テンポラル蓄積 (--rt-no-temporal で off = 1spp 生のまま。A/B 計測用)。
    // 乱数列の freeze は既定でスクショ/リプレイ時に自動 on (M46c)。
    // --rt-freeze-seed で常時 on、--rt-anim-seed でその自動 on を解除する
    // (蓄積のデノイズ効果をスクリーンショットに写すには後者が要る)
    bool rtTemporal = true;
    bool rtFreezeSeed = false;
    bool rtAnimSeed = false;
    // M46e: SVGF 空間フィルタ (--rt-no-svgf で off)。rtTemporal=false では元から動かない
    bool rtSvgf = true;
    // M46f: レイトレ GI を最終画像へ合成する (--rt-gi)。Deferred パスのみ。
    // off なら BVH の構築も転送も走らないので既定の描画経路は一切変わらない
    bool rtGi = false;
    // タグによる RT の ON 規則の CLI 上書き (--rt-receiver-tags / --rt-scene-tags "0,3")。
    // RtTagRules の receiverOn / sceneOn だけを差し替え、OFF 規則はプロジェクト設定のまま。
    // *Set が false なら project_settings.json の "rayTracingTags" を使う。
    // **書き戻さない** (--particle-backend と同じ「その実行だけ」の上書き)
    bool rtReceiverTagsSet = false;
    uint64_t rtReceiverTagMask = 0;
    bool rtSceneTagsSet = false;
    uint64_t rtSceneTagMask = 0;
    // M46g: 平行光の影をレイトレで作る (--rt-shadow)。Deferred パスのみ。同上
    bool rtShadow = false;
    // M46h: スペキュラ環境項をレイトレ反射で置き換える (--rt-refl)。Deferred パスのみ。同上
    bool rtRefl = false;
    // M67d: ReSTIR 反射 (--rt-restir)。**--rt-refl と併用する**もので、単体では
    // (デバッグ 12 / 14 を除いて) 何も起きない。off なら反射シェーダの uniform 分岐が
    // M67d 以前の経路を走るので絵はビット一致する
    bool rtRestir = false;
    // M67f: 空間再利用。**既定 off** (sub-06 round 2 の計測 = spec §7 U7)。
    // `--rt-restir-spatial` で on、`--rt-restir-no-spatial` で明示 off (既定と同じだが
    // 意図を書き残せるので残す)。どちらも --froxel-no-temporal と同じ流儀で
    // **--rt-restir を一緒に立てる** (単体で渡して「何も起きない」より事故が少ない)
    bool rtRestirSpatial = false;
    // M67f: --rt-restir-visray。候補ごとに可視レイを撃って遮蔽された候補を捨てる。
    // 既定 off = 光漏れを許容 (v1 の既知バイアス)。**可視レイはタップの中でしか撃たない**
    // ので、これを渡したら --rt-restir と一緒に空間再利用も立てる (でないと無効果)
    bool rtRestirVisRay = false;
    // M67f: --rt-class-override N。全インスタンスの ReflectionClass を N に強制する
    // (-1 = off)。**Material は書き換えない**ので、クラスごとの効きを機械で比べる口。
    // ReSTIR とは独立 (デバッグ 13 = 一次ヒットのクラス色にも効く) なので
    // --rt-restir は立てない
    int rtClassOverride = -1;
    // M57: フロクセル (--froxel)。注入 → テンポラル → 前方積分 → 最終画像へ合成まで。
    // Deferred/Forward の両方 + 地形 / スカイ / パーティクルに載る (既定 off)
    bool froxel = false;
    // M57c: --froxel-no-temporal。深度スライスジッタと履歴の混合を止める (A/B 用)。
    // off にすると代表点が厳密にスライス中心 = M57b の注入とビット一致する
    bool froxelTemporal = true;
    // M57b/M57c: --froxel-dump N。そのビューの N 回目の描画でグリッド全セルを読み戻し、
    // 影あり/なしの統計・積分と CPU 参照の突き合わせ・テンポラルの恒等性検査をログへ出す
    // (負値 = 何もしない)。--froxel も一緒に立てる
    int froxelDumpFrame = -1;

    // M65d: --acoustic-dump N。そのビューの N 回目の描画で残光ボリュームを全セル
    // 読み戻し、CPU 側の配列とバイト単位で突き合わせて統計をログへ出す (負値 = 何もしない)。
    // ★--froxel-dump と違い**他のフラグを立てない** — 残光は「音響ボリュームが
    //   シーンに在る」ことだけが条件で、CLI で on/off するものではないから
    int acousticDumpFrame = -1;
    // 2026-09-12: 解析的な波面 (「描画だけ円」)。false (--no-acoustic-front) で残光だけの
    // 従来の絵に戻す。A/B と、万一の描画不具合の逃げ道
    bool acousticFront = true;

    // M68a: --acoustic-audio-log N。tick < N のあいだ、整形した voice と shot ごとに
    // 1 行を標準出力へ出し、終了時に summary を 1 行足す (0 = 何も出さない)。
    // ★**耳を使わずに配管を検査する唯一の口**。--no-audio では 1 行も出ない
    //   (AudioSourceSystem::Update が IsReady() で return する = ヘッドレスはゼロコスト)
    int acousticAudioLogTicks = 0;

    // ---- パーティクルバックエンドの CLI 上書き (M57追補) ----
    // -1 = 未指定 (project_settings.json に従う) / 0 = CPU / 1 = GPU。
    // ★これが無いと GPU バックエンドはエディタ GUI と設定ファイルからしか選べず、
    //   --screenshot で GPU 粒子の絵を撮る手段が無い = GPU 描画経路のピクセル被覆がゼロ
    //   (壊れても golden が全部緑)。
    // ★上書きは**設定ファイルへ書き戻さない** — 撮影 1 回のために開発者の永続設定を
    //   書き換えると、次に GUI を開いたときバックエンドが変わっている
    int particleBackendOverride = -1;
    // --particle-compare: CPU/GPU を並走させ GPU 側を横にオフセットして並べる (spec 7.4)。
    // 同上、永続化しない
    int particleCompareOverride = -1;

    // ---- Deep-Modal 推論バックエンド (M76e、--modal-backend <cpu|d3d11cs>) ----
    // "d3d11cs" は未実装なので ModalSoundLibrary::SetBackendByName が WARN + cpu へ縮退させる
    // (CLI 側は綴りだけ検査する。particleBackendOverride と違って永続化の概念自体が無い —
    // Deep-Modal はプロジェクト設定を持たないため)
    std::wstring modalBackendName = L"cpu";

    // ---- Deep-Modal 衝突音 (M76f、--modal-audio-log N / --modal-sync-bake) ----
    // tick < N のあいだ 1 impact = 1 行を標準出力へ出し、終了時に summary を 1 行足す
    // (0 = 何も出さない)。--no-audio では 1 行も出ない (AudioSourceSystem::Update が
    // IsReady() で return する = ヘッドレスはゼロコスト、--acoustic-audio-log と同じ設計)
    int modalAudioLogTicks = 0;
    // Request() が Ready を返さないメッシュをその場で BakeSync() する (非同期ワーカーの
    // 完了タイミングに依らず [modal] ログを決定的にする。--modal-demo の 2 run 一致検証が使う)
    bool modalSyncBake = false;
    // 合成した実クリップを 1 発ごとに .wav へ書き出す (空 = off、M76h の耳確認用調査ツール。
    // `--acoustic-dump` / `--froxel-dump` と同じ「耳を使わずに検査する」系列の 1 本。
    // BelowMin (励起なし) は書かない。ファイル名は `<dir>\shot_<tick>_<src>.wav`)
    std::wstring modalWavDumpDir;
    // --modal-wav-dump と併用: 実衝突を待たず、最初に鳴った発音元の 6 面ぶんを
    // 合成し直して `<dir>\probe_<mesh>_<face>.wav` にも書く (M76h の耳確認用。
    // 「面で音が変わる」を物理の落下待ちに頼らず確認するための調査ツール。
    // 実際の物理落下は常に同じ面 (重力方向) にしか当たらないため、この経路が無いと
    // 面の違いを実測できない)
    bool modalFaceProbe = false;

    // ---- グラフィックスドライバ (M52b) ----
    // true (--warp) で D3D_DRIVER_TYPE_WARP (ソフトウェアラスタライザ) を直接使う。
    // false でも HARDWARE の生成に失敗すれば WARP へ自動フォールバックするので、
    // GPU の無い CI runner でも selftest / replay_verify がそのまま回る。
    // sim は CPU 専用 = リプレイのハッシュは採用ドライバに依らない。
    // golden スクリーンショットは撮影機と CI を一致させるため --warp 固定で撮る
    bool forceWarp = false;

    // ---- オーディオ (M45) ----
    // false (--no-audio) で XAudio2 を一切初期化しない。オーディオ端末の無い CI や
    // スクリーンショット専用実行で、デバイス確保とストリーミングスレッドを避けるため
    bool audio = true;

    // ---- プロジェクト (M26) ----
    // 空 = 従来動作 (FindAssetsRoot で単一リポジトリレイアウトを探索)。
    // 非空 = <projectRoot>\assets をアセットルートにする (--project で注入)
    std::wstring projectRoot;

    // ---- 開発中の実行か (ABI v18 IsDevelopmentRun) ----
    // true = エディタ / --project 付きの Runtime、false = 配布物 (--project 無しの Runtime)。
    // Editor は既定の true のまま。Runtime は引数を読み終えてから projectRoot の有無で上書きする
    // (判定を他の二経路と同じ projectRoot に揃える)
    bool developmentRun = true;

    // ---- ウィンドウの表示モード (ABI v19 SetWindowMode) ----
    // true = 起動時に <saveDir>\display.json (無ければ project_settings.json の window.defaultMode) のモードで開き、
    // スクリプトの要求で切り替えて保存する。**Runtime.exe だけが立てる** — エディタの Game ビューはパネルなので
    // 要求を覚えるだけ。立っていても record/verify・--frames・--screenshot・ネット・プローブの実行では窓を動かさない
    bool applyWindowMode = false;

    // ---- リプレイ一貫性検証 (engine_spec.md 11.3) ----
    std::wstring replayRecordPath; // 空でなければ記録モード (replayTicks 分記録して終了)
    std::wstring replayVerifyPath; // 空でなければ検証モード (全 tick 照合、exit code 0/1)
    int64_t replayTicks = 600;     // 記録する tick 数 (60Hz で 10 秒)
    // M52d: --rep-snapshot で「記録開始時点の sim 状態」を .rep の先頭へ埋め込む。
    // 埋め込みがあれば検証側は**シーンの中身に依存せず**その状態から再生できる
    // (配布ビルドのクラッシュ .rep が本命 = M52f)。既定 off なので .rep のサイズは従来どおり
    bool replayEmbedSnapshot = false;
    // --replay-fast: 記録も verify と同じく実時間と切り離して最速で回す (64 tick/frame)。
    // sim は実時間を一切読まない (規則 3) ので .rep はバイト一致する — replay_verify.bat の
    // 記録 6 本が「600 tick = 実時間 10 秒」の壁時計を払っていたのを潰すのが目的。
    // ★効くのは記録モード + replayTicks > 0 + 非ネットのときだけ。ライブ入力は 1 フレーム
    //   1 回しか採らないので、人間が録るときにこれを立てると複数 tick が同じ入力を食う
    //   (= バッチ専用フラグ。手動記録には渡さないこと)
    bool replayFast = false;

    // ---- ハッシュ差分診断 (M52a) ----
    // 空でなければ hashDumpTick の tick 末 (= ハッシュを撮るのと同じ点) で
    // フィールド単位ダンプを書き出す。記録/検証/通常再生のどのモードでも効く。
    // 検証中の MISMATCH では指定の有無に関わらず自動で
    // <rep>.tick<N>.actual.dump + <rep>.mismatch.txt (tick 番号) を吐く
    std::wstring hashDumpPath;
    int64_t hashDumpTick = 0;

    // ---- スナップショット往復ストレス (M52d) ----
    // >0 で N tick ごとに「撮って戻して撮り直す」を tick 境界へ挟む。sim の意味論は
    // 一切変わらないので**期待ハッシュは全一致するはず** — 復元の非対称性 (撮れるが
    // 戻らない項目) を 600 tick の実データで炙り出すための道具で、selftest の小さな
    // 世界では出ない取りこぼしはここでしか捕まらない。tools\replay_verify.bat が
    // 3 ペアすべてに掛ける
    int64_t snapshotStress = 0;

    // ---- タイムトラベルの自動プローブ (M52e、--timetravel-selftest [N]) ----
    // >0 で「N tick 進める → N-K へシーク → 記録入力で N まで再シム → ハッシュが
    // 元の N と一致するか」を複数の K で実走し、結果を exit code で返す。
    // ★これがエディタ GUI を開かずにタイムトラベルを検証できる唯一の口。
    // Editor では --autoplay と併用しないと sim が進まない (両 Main が自動で立てる)
    int64_t timeTravelProbeTicks = 0;
    // ---- 分岐 (What-if) の自動プローブ (M72b、--whatif-selftest [N]) ----
    // >0 で「N tick 進める → N-100 へ戻って再開 (未来は分岐へ) → 同じ入力で N まで
    // なぞると分岐が畳まれる → もう一度戻って世界を編集してから再開 → 分岐点で乖離 /
    // 編集が戻っても残る → 元の分岐へ切り替えると元の N と一致」を実走する。
    // 合成入力 (synthInput) を自分で立てる。Editor では --autoplay と併用 (両 Main が立てる)
    int64_t whatIfProbeTicks = 0;

    // ---- マルチプレイヤー入力レーン (M52g) ----
    // --local-players N (1..kMaxPlayers)。sim が消費する入力レーンの本数で、
    // .rep の playerCount にそのまま入る。**検証中は .rep 側の値が優先**
    // (レコード長がファイルで決まっているので、指定と食い違ったら .rep に従う)。
    // レーン n はキーボードではなく XInput スロット n を見る (Input.h のレーン規約)
    int localPlayers = 1;
    // --synth-input: レーンごとに違う合成入力を tick へ流し込む (SynthLaneInput)。
    // ライブ入力の代わりに置くだけなので **記録もされ検証でも再現する** =
    // 「合成入力で録った .rep」は普通の .rep と同じ扱いで verify できる。
    // ★これが無いとヘッドレスの入力は全レーン恒常ゼロで、レーンの配線ミスが
    //   記録側と検証側で対称に起きてハッシュ一致してしまう (Input.h の SynthLaneInput 参照)
    bool synthInput = false;
    // --ui-demo-input (M75f): --ui-demo のウィジェットを押す決定論の入力台本 (UiDemoScriptInput) を
    // レーン 0 のマウスとキーに置く。synthInput と同じく記録され検証でも再現する = **replay 8 ペア目の
    // 記録側にだけ**渡す。--ui-demo と別フラグなのは、手で触る実走 (Runtime --ui-demo) を台本で潰さないため
    bool uiDemoInput = false;

    // ---- ネット対戦: UDP + 遅延ロックステップ (M52h、決定台帳 5) ----
    // NetRole の生値 (0=off / 1=host / 2=join / 4=専用サーバへ接続するクライアント)。**Engine/Net の型をここへ持ち込まない**
    // ために int で持つ (crashTest と同じ流儀 — EngineLoop.h はほぼ全 TU が読む)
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
    // 既定 on。未着レーンを予測 (直近の確定値の繰り返し) で埋めて先へ進み、外れたら
    // 巻き戻して確定入力で再シムする。--net-no-rollback で M52h の素の遅延ロックステップ
    // (そろうまで止まる) へ落とせる — 「ロールバックが原因か」を切り分けるための口
    bool netRollback = true;
    // 確定 tick のワールドハッシュを交換し、割れたら crash\desync_<tick>\ を吐いて停止する。
    // --net-no-halt-on-desync で「検出して警告するが走り続ける」へ落とせる (観察用)。
    // ★止めるのが既定なのは、desync 後の世界は 2 台で別物であって「遊べているように
    //   見えるだけ」だから。黙って続けるのは一番たちが悪い
    bool netHaltOnDesync = true;
    // --net-poke-tick N: **意図的に desync を起こす**。tick N の末に sim 状態を 1 フィールド
    // だけ壊す (ハッシュ順で最初のエンティティの位置 x に +0.001)。検出器と診断チェーン
    // (--rep-diff → --hash-diff) が本当に働くかは、実際に壊して確かめるしかない
    // (--crash-test と同じ流儀)。ネット非依存で効くので **.rep の再生でも再現できる**
    int64_t netPokeTick = -1;

    // ---- クラッシュバンドル (M52f) ----
    // 落ちたら <projectRoot|exeDir>\crash\<timestamp>\ に minidump + crash.rep +
    // crash.txt + scene.json を残す。既定 on (配布ビルドのバグ報告が本命なので、
    // 「調子が悪いときだけ有効にする」形にはしない)。--no-crash-handler で外せる
    bool crashHandler = true;
    // --crash-hash-interval N: CrashRing の照合ハッシュ間隔。1 は毎 tick。
    int64_t crashHashInterval = 60;
    // --crash-test <av|purecall|terminate|invalidparam|stackoverflow>: crashTestTick の
    // tick 本体へ入る直前に意図的に落とす。ハンドラが「本当に落ちたときに動くか」は
    // 実際に落として確かめるしかない (M52a 申し送り 5 と同じ流儀)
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
    // オーディオ (M45)。**決定論レーン外の出力 sink** — sim から再生位置や再生中判定を
    // 読み戻してはいけない (読んだ瞬間にリプレイが壊れる)。エディタの試聴/ミキサー用に公開する
    AudioSystem* audio = nullptr;
    SoundLibrary* sounds = nullptr;     // 登録済みサウンドアセット (.sound.json、M45c)
    // M68a: AudioSource/AudioListener の駆動系。Profiler と終了時 summary が
    // 音響 × オーディオの統計を引くためだけに公開している (**書き込み禁止**)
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
    // 入力レーン (M52g)。現フレームのスナップショット (tick 中も同一)。
    // inputs[0] が従来の単一入力そのもので、Input() はその別名 —
    // 「1 本の入力」を前提にしていた既存コード (エディタの UI ヒットテスト / C++ / C#
    // スクリプトの KeyDown 系) は全部レーン 0 を見続ける。
    // playerCount 以降のレーンは常にゼロ値 (Evaluate が毎 tick 潰す)
    InputSnapshot inputs[kMaxPlayers] = {};
    // 消費するレーン数 (1..kMaxPlayers)。--local-players N か、検証中は .rep の
    // playerCount がそのまま入る。**走行中は変わらない** (途中で変えると .rep の
    // tick レコード長が変わって読めなくなる)
    uint32_t playerCount = 1;
    InputSnapshot& Input() { return inputs[0]; }
    const InputSnapshot& Input() const { return inputs[0]; }
    // システム入力 (M81b、参加・離脱)。inputs と同じく**呼び出し側が確定させてから** RunOneTick へ渡す。
    // hasSystemInput が偽のセッション (オフライン / P2P) では RunOneTick は何もしない。
    // 値の出どころは .rep の記録か、確定入力を作るサーバだけ — 実時間や受信順を直接入れない
    SystemInputTick systemInput = {};
    bool hasSystemInput = false;
    // アクションマップ (M51d)。EngineLoop が所有し tick 頭に評価済み。
    // assets\input\actions.json が無ければ空マップ (ActionState/AxisValue は常に 0)
    InputActions* inputActions = nullptr;
    // タイムトラベルのリング (M52e)。EngineLoop が所有し、シーク要求は tick 境界で捌く。
    // エディタは「Play で有効化 → タイムライン窓から RequestSeek」しか触らない
    // (Restore と再シムはここでは起きない = 途中の状態を UI に見せない)
    TimeTravel* timeTravel = nullptr;
    // M94: 手触りのエディタ用プレビュー表 (EngineLoop 所有)。**sim 状態ではない** — ハッシュにもスナップショットにも
    // 入らず、描画の評価でだけ sim の表 (Scene::Feel) と足し合わせる。エディタは時間効果を外した desc
    // (PresentationOnly) だけをここへ鳴らす。描画フレームから sim 状態を書かないための分離 (AGENTS 4.2)
    FeelState* feelPreview = nullptr;
    // ビヘイビアツリーの実行状態 (M85j)。BT 窓と SceneView のライブ表示が**読むだけ** (書き込み禁止)
    const BehaviorTreeSystem* behaviorTree = nullptr;
    // ネットセッションの状態 (M52i)。EngineLoop が毎フレーム 1 回書く読み取り専用の POD。
    // null = このビルド/実行ではネットを張っていない。
    // ★中身はすべて機種依存 (自分がどちら側か / ping / ロールバック回数)。
    //   **sim 状態へ書き戻さないこと** — 詳細は NetRuntime.h
    const NetRuntimeInfo* net = nullptr;
    // この tick でスクリプト層 (フェーズ 3/5) を実行するか。
    // エディタは OnTick で Play 状態に応じて設定する (Runtime は常に true)
    bool simulateScripts = true;
    // M94i: カメラの揺れ・キックを描画で切る (エディタの個人設定。sim の状態にも出力倍率にも触れない)
    bool feelMuteCamera = false;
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
    virtual void OnShutdown(EngineContext&) {}
    // デバイス消失からの復旧 (M88)。Lost: アプリが持つ GPU オブジェクト (RT・ImTextureID 等) を
    // 手放す。旧デバイスは使えない (D3D を呼んではいけない)。Restored: 新デバイスで作り直す
    virtual void OnDeviceLost(EngineContext&) {}
    virtual void OnDeviceRestored(EngineContext&) {}
    // デバイス消失から続行できないとき、ループを抜ける直前に 1 回だけ呼ばれる。
    // D3D は呼ばないこと (消えたデバイスへ投げない)。保存とユーザーへの通知だけを行う
    virtual void OnDeviceFatal(EngineContext&, const DeviceFatalInfo&) {}
    // ゲームがマウスのクリックを受け取ってよい範囲 (2026-09-14)。false = 制限なし (Runtime)。
    // true を返すと、範囲の外にあるマウスのボタン / ホイールを入力レーン 0 から捨て
    // (Input::MaskMouseOutside)、カーソルロックもこの範囲の中央へ固定する。
    // エディタは Game ビューの画像を返す (見えていなければ w/h = 0 = どこも受け取らない / 掴まない)
    virtual bool GameMouseArea(InputRect&) { return false; }
};

// メインループ (engine_spec.md 5.3)。
//
// 決定論のための設計判断 (ADR 候補):
//   シミュレーションは 60Hz 固定 tick で進み、構造変更の適用 (spec フェーズ 7) は
//   「フレーム末」ではなく「tick 末」に行う。1 フレームに複数 tick が走る場合でも
//   tick 列としての挙動が フレームレートに依存しなくなり、リプレイ再現 (spec 11.3) が
//   フレーム分割と無関係に成立する。フレーム構造:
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
