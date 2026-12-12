#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <Windows.h>
#include <shellapi.h>

#include "Editor/App/EditorApp.h"
#include "Editor/App/StartupSplash.h"
#include "Editor/SelfTest/SelfTestSuites.h"
#include "Editor/App/EditorGlobalSettings.h"
#include "Engine/Engine/Asset/SubAssetMigration.h"
#include "Engine/Engine/UI/UIFontMetricsCook.h" // M75d: --cook-font-metrics
#include "Editor/Project/ProjectManager.h"
#include "Editor/Project/ProjectRegistry.h"
#include "Editor/Project/ProjectTemplates.h"
#include "Editor/Tools/ModalTools.h" // M76b: --modal-voxelize
#include "Editor/Tools/Browser/BrowserCatalog.h" // M105a: --browser-list
#include "Editor/Tools/Browser/BrowserProbe.h"   // M105a: --browser-dummy-window / --browser-embed-probe
#include "Engine/Core/Localization/Localization.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Engine/Engine/App/Project.h"
#include "Engine/Engine/Replay/Replay.h"
#include "Engine/Engine/Replay/WorldHasher.h"
#include "Engine/Engine/App/EngineCli.h"
#include "Engine/Engine/Demo/ShowcaseScenes.h"
#include "Editor/Tools/EngineIndexDump.h"         // M87a: --dump-index
#include "Editor/Tools/GameLift/ServerPackage.h"  // M107b: --gamelift-server-build
#include "Engine/Platform/CrashHandler.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Texture/ImageDiff.h"
#include "Engine/Renderer/Device/VolumeTexture.h"
#include "Engine/Engine/Physics/Fracture/FractureBenchmark.h" // M80k: --fracture-bench
#include "Engine/Engine/Disturbance/DisturbanceFieldSelfTest.h" // M96d: --field-bench
#include "Engine/Engine/App/PerfBenchmark.h"
#include "Shared/EngineAPI.h"

namespace {

// コンソールから起動された場合に標準出力をそのコンソールへ繋ぐ
// (CLI モード --replay-verify (M6) や スモークテストのログ確認用)。
// 既にリダイレクトされている場合 (パイプ/ファイル) は CRT が起動時に束縛済みなので触らない
// — ここで CONOUT$ を開くとリダイレクトを上書きしてしまう。
void AttachParentConsole()
{
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    const bool redirected = (out != nullptr && out != INVALID_HANDLE_VALUE);
    if (!redirected && AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
    }
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    AttachParentConsole();
    // --selftest などのヘッドレス経路は EngineLoop (InstallCrashHandler) を通らないので、
    // ここで Debug CRT のダイアログを止めておく。止めないと失敗がダイアログ待ちになり終了コードが返らない
    mye::SuppressCrtDialogs();

    mye::EngineConfig config;
    // 版はタイトルにも出す (Hub・About・Launcher と同じ kEngineVersion)
    config.title = L"MyEngine Editor " + mye::Utf8ToWide(mye::kEngineVersion);
    config.renderSceneToBackbuffer = false; // シーンは SceneView/GameView の RT に描く
    bool selftest = false;
    bool selftestFull = false;  // --selftest-full (Full 層も回す)
    bool selftestList = false;  // --selftest-list (登録表を出して終了)
    bool saveSceneOnStart = false;
    bool autoPlay = false;
    bool openTimeline = false; // M72c
    bool openAnimPreview = false; // M89n
    bool sceneViewUi = false;     // --scene-view-ui (M111)
    int32_t animPreviewTick = -1; // M89n
    float perfRate = 0.0f;
    const mye::ShowcaseDef* showcase = nullptr; // --*-demo (ShowcaseScenes.h。複数なら表の上の行)
    mye::ShowcaseOptions showcaseOptions;       // --terrain-lod DIST / --terrain-skirt D (M58e)
    std::wstring editActorPath;  // --edit-actor PATH (M48k)
    std::wstring packageDir;     // --package DIR (M51j: CLI パッケージ)
    bool packageDds = false;     // --package-dds
    bool packageZip = false;     // --package-zip
    std::string packageBoot;     // --package-boot <scene.json>
    int perfMax = 0;
    bool startDeferred = false;
    std::string selectName;
    int pickTestFrame = -1;
    std::wstring sceneOverride;
    std::wstring projectDir;              // --project <dir> (M26)
    std::wstring createProjectDir;        // --create-project <dir> (ヘッドレス生成)
    std::wstring templateName = L"empty"; // --template <empty|demo>
    int managerFrames = 0;                // --manager-frames N (Hub を N フレームで自動終了、CI 用)
    std::wstring managerShot;             // --manager-shot <path> (Hub のスクリーンショット)
    std::wstring langOverride;            // --lang <ja|en> (M47a。保存設定と自動化既定の両方に優先)
    mye::EngineCliExtras cli; // --crash-test / --rep-diff / --hash-diff (Runtime と共通の CLI。EngineCli.h)
    std::wstring imgDiffA;                // --img-diff A B (M52c: スクショ回帰の判定)
    std::wstring imgDiffB;
    std::wstring imgDiffOut;              // --diff-out PNG (差分ヒートマップ)
    int imgTolerance = 0;                 // --tol N (チャンネル差の許容)
    int64_t imgFailPixels = 0;            // --fail-pixels N (許容を超えてよい画素数)
    int froxelProbeIters = 0;             // --froxel-probe [N] (M57a: 3D テクスチャの実測)
    bool migrateSubAssetIds = false;      // --migrate-subasset-ids (M74b: 旧 ID → guid:// の ID)
    std::vector<std::wstring> legacyRoots; // --legacy-root DIR (繰り返し可。旧 clone 先)
    bool migrateDryRun = false;           // --dry-run (数えるだけで書かない)
    bool cookFontMetrics = false;         // --cook-font-metrics (M75d: フォント計測表を作る)
    bool modalVoxelize = false;           // --modal-voxelize (M76b: Deep-Modal のボクセル化 CLI)
    std::wstring modalVoxelizeList;       // --list F
    std::wstring modalVoxelizeOut;        // --out DIR
    bool modalBake = false;               // --modal-bake (M76e: .dmnet → .msfm のヘッドレス CLI)
    bool fractureBench = false;           // --fracture-bench (M80k: 破壊物理のヘッドレス性能計測)
    bool fieldBench = false;              // --field-bench (M96d: かき乱しフィールドのヘッドレス計測)
    std::wstring perfBenchOutput;         // --perf-bench FILE
    std::wstring dumpIndexPath;           // --dump-index FILE (M87a: エンジン索引を JSON へ書いて終了)
    std::wstring gameLiftServerBuildDist; // --gamelift-server-build DIST (M107b: 書き出しフォルダからサーバ版を組んで終了)
    std::string perfBenchCommit;           // --perf-commit SHA
    bool browserList = false;             // --browser-list (M105a: 検出したブラウザを出して終了)
    bool browserDummy = false;            // --browser-dummy-window (M105a: selftest 用のダミー窓プロセス)
    int browserDummyHangMs = 0;           // --browser-dummy-hang-after-ms N
    int browserDummyUnparentMs = 0;       // --browser-dummy-unparent-after-ms N
    mye::BrowserProbeOptions browserProbe; // --browser-embed-probe ID (M105a: 実ブラウザの埋め込みの検証)
    bool browserWindow = false;           // --browser-window (M105b: ブラウザ窓を開く。ブラウザは起動しない。--screenshot で UI を撮る)

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            const std::wstring arg = argv[i];
            // Runtime と同じ意味のフラグ (ウィンドウ / 撮影 / リプレイ / クラッシュ / ネット / 描画 / RT / 音響) は
            // 表で読む (EngineCli.cpp)。この下に残すのは Editor だけのフラグ
            const mye::CliParse shared = mye::ParseEngineCliFlag(argc, argv, i, config, cli);
            if (shared == mye::CliParse::Error) {
                return 1;
            }
            if (shared == mye::CliParse::Consumed) {
                // ★Editor は Play 中しか sim を進めないので、sim を回して検証するフラグは Play も一緒に立てる
                //   (Runtime は常に sim を進めるので要らない)
                if (arg == L"--replay-record" || arg == L"--replay-verify" || arg == L"--timetravel-selftest") {
                    autoPlay = true;
                } else if (arg == L"--whatif-selftest") {
                    autoPlay = true;
                    openTimeline = true;
                }
                continue;
            }
            // --modal-voxelize --list F --out DIR (M76b): 連鎖 (この下) は MSVC の入れ子上限
            // (C1061) に達しているので、--cook-font-metrics と同じく連鎖の**手前**で拾って
            // continue する (else-if を増やさない)
            // --anim-preview NAME / --anim-preview-tick N (M89n): NAME を選んで骨アニメのプレビュー窓を開く。連鎖の手前で拾う
            // --scene-view-ui (M111): Scene タブを前面・2D モードで UI 板の全体を収める。連鎖の手前で拾う
            if (arg == L"--scene-view-ui") {
                sceneViewUi = true;
                continue;
            }
            if (arg == L"--anim-preview" && i + 1 < argc) {
                openAnimPreview = true;
                selectName = mye::WideToUtf8(argv[++i]);
                continue;
            }
            if (arg == L"--anim-preview-tick" && i + 1 < argc) {
                animPreviewTick = _wtoi(argv[++i]);
                continue;
            }
            if (arg == L"--modal-voxelize") {
                modalVoxelize = true;
                continue;
            }
            if (modalVoxelize && arg == L"--list" && i + 1 < argc) {
                modalVoxelizeList = argv[++i];
                continue;
            }
            if (modalVoxelize && arg == L"--out" && i + 1 < argc) {
                modalVoxelizeOut = argv[++i];
                continue;
            }
            // --modal-bake [--project DIR] (M76e): --project は既存の連鎖 (下) で projectDir へ
            // 入るので、ここでは自身のフラグだけ拾う (--modal-voxelize と同じ「連鎖の手前」の置き方)
            if (arg == L"--modal-bake") {
                modalBake = true;
                continue;
            }
            // --fracture-bench (M80k): ウィンドウも D3D も作らないヘッドレス計測 (--modal-voxelize
            // と同じ「連鎖の手前」の置き方)。実行は下の早期 return 群と同じ場所で行う
            if (arg == L"--fracture-bench") {
                fractureBench = true;
                continue;
            }
            if (arg == L"--field-bench") {
                fieldBench = true;
                continue;
            }
            if (arg == L"--gamelift-server-build" && i + 1 < argc) {
                gameLiftServerBuildDist = argv[++i];
                continue;
            }
            if (arg == L"--dump-index" && i + 1 < argc) {
                dumpIndexPath = argv[++i];
                continue;
            }
            if (arg == L"--perf-bench" && i + 1 < argc) {
                perfBenchOutput = argv[++i];
                continue;
            }
            if (arg == L"--perf-commit" && i + 1 < argc) {
                const std::wstring sha = argv[++i];
                if (sha.size() != 40 || sha.find_first_not_of(L"0123456789abcdefABCDEF")
                        != std::wstring::npos) {
                    return 1;
                }
                for (wchar_t digit : sha) perfBenchCommit.push_back(static_cast<char>(digit));
                continue;
            }
            if (arg == L"--selftest") {
                selftest = true;
            } else if (arg == L"--selftest-full") {
                selftest = true;
                selftestFull = true;
            } else if (arg == L"--selftest-list") {
                selftest = true;
                selftestList = true;
            } else if (arg == L"--cook-font-metrics") {
                cookFontMetrics = true;
            } else if (arg == L"--migrate-subasset-ids") {
                migrateSubAssetIds = true;
            } else if (arg == L"--legacy-root" && i + 1 < argc) {
                legacyRoots.emplace_back(argv[++i]);
            } else if (arg == L"--dry-run") {
                migrateDryRun = true;
            } else if (arg == L"--save-scene-on-start") {
                saveSceneOnStart = true;
            } else if (arg == L"--autoplay") {
                autoPlay = true;
            } else if (arg == L"--perf-rate" && i + 1 < argc) {
                perfRate = static_cast<float>(_wtof(argv[++i]));
            } else if (arg == L"--perf-max" && i + 1 < argc) {
                perfMax = _wtoi(argv[++i]);
            } else if (arg == L"--img-diff" && i + 2 < argc) {
                imgDiffA = argv[++i]; // M52c: PNG 2 枚を突き合わせて終了
                imgDiffB = argv[++i];
            } else if (arg == L"--tol" && i + 1 < argc) {
                imgTolerance = _wtoi(argv[++i]);
            } else if (arg == L"--fail-pixels" && i + 1 < argc) {
                imgFailPixels = _wtoi64(argv[++i]);
            } else if (arg == L"--diff-out" && i + 1 < argc) {
                imgDiffOut = argv[++i];
            } else if (arg == L"--froxel-probe") {
                // M57a: フロクセルの 3D テクスチャ基盤を裸の D3D デバイスだけで計測する。
                // 回数は省略可 (既定 64)。--warp と組み合わせて CI と同じ絵の環境で測る
                froxelProbeIters = 64;
                if (i + 1 < argc && argv[i + 1][0] != L'-') {
                    froxelProbeIters = _wtoi(argv[++i]);
                }
            } else if (arg == L"--deferred") {
                startDeferred = true;
            } else if (arg == L"--select" && i + 1 < argc) {
                selectName = mye::WideToUtf8(argv[++i]);
            } else if (arg == L"--pick-test") {
                pickTestFrame = 20;
            } else if (arg == L"--scene" && i + 1 < argc) {
                sceneOverride = argv[++i];
            } else if (const mye::ShowcaseDef* s = mye::FindShowcase(arg, /*editor=*/true)) {
                showcase = mye::PickShowcase(showcase, s); // --*-demo (ShowcaseScenes.cpp の表)
            } else if (arg == L"--terrain-lod" && i + 1 < argc) {
                // M58e: 地形 LOD の切替距離。**golden は LOD 無しのまま**で、
                // クラック A/B のときだけ点ける
                showcaseOptions.terrainLodDistance = static_cast<float>(_wtof(argv[++i]));
            } else if (arg == L"--terrain-skirt" && i + 1 < argc) {
                showcaseOptions.terrainSkirtDepth = static_cast<float>(_wtof(argv[++i])); // M58e (負値 = 無し)
            } else if (arg == L"--2d-night") {
                showcaseOptions.twoDNight = true; // M94: --2d-demo に Light2D を足す
            } else if (arg == L"--2d-stress") {
                showcaseOptions.twoDStress = true; // M94: --2d-demo に負荷計測用の物を足す
            } else if (arg == L"--edit-actor" && i + 1 < argc) {
                editActorPath = argv[++i]; // M48k: 起動直後にミニシーン編集モードで開く
            } else if (arg == L"--package" && i + 1 < argc) {
                packageDir = argv[++i]; // M51j: BuildSettings パイプラインを CLI 実行
            } else if (arg == L"--package-dds") {
                packageDds = true;
            } else if (arg == L"--package-zip") {
                packageZip = true;
            } else if (arg == L"--package-boot" && i + 1 < argc) {
                packageBoot = mye::WideToUtf8(argv[++i]);
            } else if (arg == L"--project" && i + 1 < argc) {
                projectDir = argv[++i];
            } else if (arg == L"--create-project" && i + 1 < argc) {
                createProjectDir = argv[++i];
            } else if (arg == L"--template" && i + 1 < argc) {
                templateName = argv[++i];
            } else if (arg == L"--manager-frames" && i + 1 < argc) {
                managerFrames = _wtoi(argv[++i]);
            } else if (arg == L"--manager-shot" && i + 1 < argc) {
                managerShot = argv[++i];
            } else if (arg == L"--browser-window") {
                browserWindow = true;
            } else if (arg == L"--browser-list") {
                browserList = true;
            } else if (arg == L"--browser-dummy-window") {
                browserDummy = true;
            } else if (arg == L"--browser-dummy-hang-after-ms" && i + 1 < argc) {
                browserDummyHangMs = _wtoi(argv[++i]);
            } else if (arg == L"--browser-dummy-unparent-after-ms" && i + 1 < argc) {
                browserDummyUnparentMs = _wtoi(argv[++i]);
            } else if (arg == L"--browser-embed-probe" && i + 1 < argc) {
                browserProbe.id = argv[++i];
            } else if (arg == L"--browser-probe-url" && i + 1 < argc) {
                browserProbe.url = argv[++i];
            } else if (arg == L"--browser-probe-hold-ms" && i + 1 < argc) {
                browserProbe.holdMs = _wtoi(argv[++i]);
            } else if (arg == L"--browser-probe-clip" && i + 1 < argc) {
                browserProbe.clipChildren = _wtoi(argv[++i]) != 0;
            } else if (arg == L"--lang" && i + 1 < argc) {
                langOverride = argv[++i]; // M47a: UI 言語を明示指定 (検証用の A/B)
            }
        }
        LocalFree(argv);
    }

    // --crash-test の綴り違いを黙って無視しない (M52f)。
    // 「落とすつもりで走らせたのに何も起きない」を 1 時間追いかける事故を潰す
    if (!cli.crashTestArg.empty()) {
        const mye::CrashTestKind kind = mye::ParseCrashTestKind(cli.crashTestArg.c_str());
        if (kind == mye::CrashTestKind::None) {
            std::fprintf(stderr,
                         "unknown --crash-test kind: %s "
                         "(av | purecall | terminate | invalidparam | stackoverflow)\n",
                         mye::WideToUtf8(cli.crashTestArg).c_str());
            return 2;
        }
        config.crashTest = static_cast<int>(kind);
    }

    // 自動化 (CI/検証) 起動かどうか。既存の CI/検証コマンド列 (--frames / --screenshot /
    // --scene / --replay-* 等) はレガシー動作 (リポジトリ assets) のまま
    const bool automation = config.maxFrames > 0 || config.IsCaptureRun()
                            || !config.replayRecordPath.empty() || !config.replayVerifyPath.empty()
                            || !sceneOverride.empty() || autoPlay || saveSceneOnStart
                            || pickTestFrame >= 0 || !selectName.empty() || perfRate > 0.0f
                            || !editActorPath.empty() || !packageDir.empty() || !browserProbe.id.empty()
                            || !config.hashDumpPath.empty() || config.crashTest != 0
                            || config.netRole != 0; // M52h: ネット起動もレガシー経路で回す

    // UI 言語 (M47a)。Hub はプロジェクト未確定のまま描かれる別プロセスなので、
    // 設定はプロジェクト配下ではなく %LOCALAPPDATA%\MyEngine\editor_global.json から読む。
    // 自動化/セルフテスト時は環境に依存しないよう英語に固定する (--lang で上書き可)
    if (!langOverride.empty()) {
        mye::SetLanguage(langOverride == L"en" ? mye::Lang::En : mye::Lang::Ja);
    } else if (selftest || automation) {
        mye::SetLanguage(mye::Lang::En);
    } else {
        mye::EditorGlobalSettings globals;
        globals.Load();
        mye::SetLanguage(globals.uiLanguage);
    }

    // --create-project: ヘッドレスでプロジェクトを生成して終了 (M26。検証/CI 用)
    if (!createProjectDir.empty()) {
        const std::wstring dir = std::filesystem::absolute(createProjectDir).wstring();
        const mye::ProjectTemplate tmpl = (templateName == L"demo") ? mye::ProjectTemplate::Demo3D
                                                                    : mye::ProjectTemplate::Empty;
        std::string err;
        const bool ok = mye::CreateProject(dir, std::string(), tmpl, mye::FindAssetsRoot(), &err);
        if (!ok) {
            std::fprintf(stderr, "create-project failed: %s\n", err.c_str());
        }
        return ok ? 0 : 1;
    }

    // --browser-list / --browser-dummy-window (M105a): ウィンドウも D3D も作らない早期分岐
    if (browserList) {
        return mye::RunBrowserListCli();
    }
    if (browserDummy) {
        return mye::RunBrowserDummyWindow(browserDummyHangMs, browserDummyUnparentMs);
    }

    // --fracture-bench (M80k): ウィンドウも D3D も作らず World を直接操作するヘッドレス計測。
    // 破片数 (16/32/64/128/256) と破壊物の個数 (1/8) の組み合わせを順に測って終了する
    if (fractureBench) {
        return mye::RunFractureBenchmark();
    }
    // --field-bench (M96d): かき乱しフィールドのヘッドレス計測 (ステップ時間・ハッシュ時間・スナップショットのバイト数)
    if (fieldBench) {
        return mye::RunDisturbanceFieldBenchmark();
    }
    // --gamelift-server-build DIST [--project DIR] (M107b): ウィンドウも D3D も作らず、書き出しフォルダ DIST から
    // <project>\cache\gamelift\server-build\ へサーバ版を組み、局所起動確認まで行う。結果は 1 行 (exit 0 / 1)
    if (!gameLiftServerBuildDist.empty()) {
        return mye::RunServerBuildCli(projectDir, gameLiftServerBuildDist);
    }
    // --dump-index FILE (M87a): ウィンドウも D3D も作らず、組み込み型と CLI 表を JSON へ書いて終了する
    if (!dumpIndexPath.empty()) {
        return mye::RunDumpIndexCli(dumpIndexPath);
    }
    if (!perfBenchOutput.empty()) {
        if (perfBenchCommit.size() != 40 || perfBenchCommit.find_first_not_of("0123456789abcdefABCDEF")
                != std::string::npos) {
            return 1;
        }
        return mye::RunPerfBenchmark(perfBenchOutput, perfBenchCommit);
    }

    // --hash-diff A B: ワールドハッシュのフィールド単位ダンプを突き合わせて終了 (M52a)。
    // 同一なら exit 0、1 フィールドでも食い違えば exit 1
    if (!cli.hashDiffA.empty() && !cli.hashDiffB.empty()) {
        mye::HashDump a;
        mye::HashDump b;
        if (!mye::ReadHashDump(cli.hashDiffA, a) || !mye::ReadHashDump(cli.hashDiffB, b)) {
            return 2;
        }
        return mye::DiffHashDumps(a, b).Same() ? 0 : 1;
    }

    // --rep-diff A B: .rep 2 本を突き合わせて終了 (M52h)。一致なら 0、食い違えば 1、
    // そもそも読めなければ 2。ネットの 2 プロセスが**同じ tick 列を回した**ことの機械証明で、
    // 割れたときは「どの tick の どのレーンの どのフィールドか」まで 1 行で出る
    if (!cli.repDiffA.empty() && !cli.repDiffB.empty()) {
        const mye::ReplayDiffResult r = mye::DiffReplayFiles(cli.repDiffA, cli.repDiffB, cli.repDiffOverlapMin);
        std::fprintf(stdout, "[rep-diff] %s\n", r.summary.c_str());
        if (r.same) {
            return 0;
        }
        return r.summary.find("could not be loaded") != std::string::npos ? 2 : 1;
    }

    // --write-content-manifest PATH [--project DIR]: assets の content_manifest.json を書いて終了 (M81c)
    if (!cli.writeContentManifest.empty()) {
        return mye::RunWriteContentManifestCli(projectDir, cli.writeContentManifest);
    }

    // --img-diff A B [--tol N] [--fail-pixels N] [--diff-out PNG]: スクショ回帰の判定 (M52c)。
    // 一致 (許容内) なら exit 0、差があれば exit 1、そもそも比較できなければ exit 2。
    // ★「差が無い」と「比べられなかった」を同じ終了コードにしない — 寸法違いや読み込み失敗を
    //   PASS に混ぜると、撮影が壊れた日に回帰テストが静かに緑になる
    if (!imgDiffA.empty() && !imgDiffB.empty()) {
        const mye::ImageDiffResult r =
            mye::CompareImageFiles(imgDiffA, imgDiffB, imgTolerance, imgDiffOut);
        if (!r.valid) {
            std::fprintf(stderr, "[img-diff] ERROR: %s\n", r.error.c_str());
            return 2;
        }
        const bool pass = r.diffPixels <= imgFailPixels;
        std::printf("[img-diff] %s: %dx%d maxDiff=%d diffPixels=%lld (tol=%d, allow=%lld) "
                    "anyDiff=%lld/%lld\n",
                    pass ? "PASS" : "FAIL", r.width, r.height, r.maxChannelDiff,
                    static_cast<long long>(r.diffPixels), imgTolerance,
                    static_cast<long long>(imgFailPixels),
                    static_cast<long long>(r.diffPixelsAny),
                    static_cast<long long>(r.totalPixels));
        if (!pass) {
            std::printf("[img-diff]   worst pixel at (%d, %d)\n", r.worstX, r.worstY);
            std::printf("[img-diff]   A = %s\n", mye::WideToUtf8(imgDiffA).c_str());
            std::printf("[img-diff]   B = %s\n", mye::WideToUtf8(imgDiffB).c_str());
            if (!imgDiffOut.empty()) {
                std::printf("[img-diff]   heat map = %s\n", mye::WideToUtf8(imgDiffOut).c_str());
            }
        }
        return pass ? 0 : 1;
    }

    // --froxel-probe [N] [--warp]: フロクセル用 3D テクスチャの実測 (M57a)。
    // ウィンドウも sim も作らず、D3D デバイス + ShaderManager だけで
    // 「typed 3D UAV が本当に書けるか」と「空の CS 1 回の壁時計」を出して終了する。
    // 数字が設計の入力になるので、実装より先にこれを回すのが M57a の手順そのもの。
    // exit 0 = 全候補で UAV ストア一致 / 1 = 食い違い / 2 = 計測に至らなかった
    if (froxelProbeIters > 0) {
        mye::FroxelProbeOptions probe;
        probe.forceWarp = config.forceWarp;
        probe.iterations = froxelProbeIters;
        // シェーダは EngineLoop と同じ 2 ルート解決 (プロジェクト側 → エンジン組込み)。
        // 裸起動では両者が同一になるので 1 本に畳む
        const std::wstring assetsRoot = mye::FindAssetsRoot();
        if (!assetsRoot.empty()) {
            probe.shaderDirs.push_back(assetsRoot + L"\\shaders");
        }
        const std::wstring engineShaders = mye::FindEngineShaderDir();
        if (!engineShaders.empty()
            && (probe.shaderDirs.empty()
                || mye::NormalizePathKey(engineShaders)
                    != mye::NormalizePathKey(probe.shaderDirs.front()))) {
            probe.shaderDirs.push_back(engineShaders);
        }
        return mye::RunFroxelVolumeProbe(probe);
    }

    // --cook-font-metrics [--project DIR] (M75d):
    // 描画フォント (assets\fonts\*.ttf/.ttc の名前順の先頭) の送り幅を
    // assets\fonts\<stem>.fontmetrics.json へ書いて終了する (ウィンドウも D3D も作らない)。
    // 生成物は cache ではなく assets = **コミットする** (sim が読む入力なので全員が同じ表を持つ)。
    // --project 無しはエンジンリポジトリの assets が対象。exit 0 = 書いた / 最新、1 = 失敗、2 = フォントなし
    if (cookFontMetrics) {
        const std::wstring assetsRoot = projectDir.empty()
            ? mye::FindAssetsRoot()
            : (std::filesystem::absolute(projectDir) / L"assets").wstring();
        return mye::uitext::RunFontMetricsCookCli(assetsRoot);
    }

    // --migrate-subasset-ids [--project DIR] [--legacy-root OLD]... [--dry-run] (M74b):
    // M74a 以前のサブアセット ID (正規化絶対パス由来) を guid:// 由来の ID へ書き換えて終了する。
    // ウィンドウも D3D も作らない (モデルはヘッドレス登録で登録名だけ揃える)。
    // --legacy-root は「そのシーンを保存したマシンの clone 先 = プロジェクトルート」。現在の
    // clone 先は自動で含まれる。--project 無しはエンジンリポジトリの assets が対象
    if (migrateSubAssetIds) {
        const std::wstring assetsRoot = projectDir.empty()
            ? mye::FindAssetsRoot()
            : (std::filesystem::absolute(projectDir) / L"assets").wstring();
        return mye::subasset::RunMigration(assetsRoot, legacyRoots, migrateDryRun);
    }

    // --modal-voxelize --list F --out DIR (M76b): builtin/.off/.obj/.gltf/.fbx を 32^3
    // ボクセルへ焼いて .mvox を書いて終了する。ウィンドウも D3D も作らない。
    // 学習パイプライン (tools\deepmodal) が cmd /c 経由でこれを subprocess として呼ぶ
    // (Editor.exe は GUI サブシステムなので直接は待てない — CLAUDE.md 環境の罠)。
    // exit 0 = 全部成功 / 1 = 1 件以上失敗 (list が読めない・入力が無い・未対応拡張子等)
    if (modalVoxelize) {
        return mye::modaltools::RunModalVoxelizeCli(modalVoxelizeList, modalVoxelizeOut);
    }

    // --modal-bake [--project DIR] [--modal-backend cpu|d3d11cs] (M76e): .dmnet を読み、
    // プロジェクト (または裸のエンジンリポジトリ) の全メッシュを .msfm へ焼いて終了する。
    // ウィンドウも D3D も作らない。config.modalBackendName は共有 CLI (EngineCli.cpp) が
    // --modal-backend を検証済み (reviewer round 1 指摘 5: 以前は黙って cpu 固定だった)
    if (modalBake) {
        return mye::modaltools::RunModalBakeCli(projectDir, config.modalBackendName);
    }

    if (selftest) {
        if (selftestList) {
            mye::PrintSelfTestList();
            return 0;
        }
        // ウィンドウ/D3D 不要のヘッドレス回帰テスト。スイートの一覧・選択・実行は SelfTest/SelfTestSuites.cpp。
        // MYE_SELFTEST_ONLY=<名,...> は --selftest / --selftest-full より優先する。
        // servernet-v1 のような値は ServerNetSelfTest.cpp が同じ環境変数から自分で読む
        std::string onlyValue;
        const DWORD onlyLen = GetEnvironmentVariableW(L"MYE_SELFTEST_ONLY", nullptr, 0);
        if (onlyLen > 1) {
            std::wstring onlyWide(onlyLen, L'\0');
            const DWORD copied = GetEnvironmentVariableW(L"MYE_SELFTEST_ONLY", onlyWide.data(), onlyLen);
            onlyWide.resize(copied);
            for (wchar_t ch : onlyWide) onlyValue.push_back(ch < 0x80 ? static_cast<char>(ch) : '?');
        }
        wchar_t fullFlag[2] = {};
        const bool fullByEnv = GetEnvironmentVariableW(L"MYE_SELFTEST_FULL", fullFlag, 2) > 0 && fullFlag[0] == L'1';

        mye::SelfTestSelection selection;
        if (!mye::ResolveSelfTestSelection(onlyValue, selftestFull || fullByEnv, selection)) {
            std::printf("[selftest] unknown suite: %s\n[selftest] available suites / aliases (see --selftest-list):\n",
                        selection.unknownName.c_str());
            mye::PrintSelfTestList();
            return 2;
        }

        // 一時フォルダをこのプロセス専用にする。各テストは temp_directory_path() 直下に固定名の
        // フォルダを作って消すので、Debug と Release を同時に回すと互いの作業フォルダを消し合う
        std::error_code tempEc;
        const std::filesystem::path selftestTemp = std::filesystem::temp_directory_path(tempEc)
            / (L"mye_selftest_" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::create_directories(selftestTemp, tempEc);
        if (!tempEc) {
            SetEnvironmentVariableW(L"TMP", selftestTemp.c_str());
            SetEnvironmentVariableW(L"TEMP", selftestTemp.c_str());
        }
        const bool ok = mye::RunSelfTestSelection(selection);
        if (!tempEc) {
            std::filesystem::remove_all(selftestTemp, tempEc);
        }
        return ok ? 0 : 1;
    }

    // 裸起動 (プロジェクト未指定 + 自動化フラグなし) はプロジェクトマネージャへ (M26b)
    if (managerFrames > 0 || (projectDir.empty() && !automation)) {
        const mye::ProjectManagerOutcome outcome = mye::RunProjectManager(managerFrames, managerShot);
        if (outcome.action == mye::ProjectManagerAction::OpenProject) {
            mye::RelaunchSelfWithProject(outcome.projectRoot);
        }
        return 0;
    }

    // --project: プロジェクトを検証して注入 (M26)。失敗はダイアログ + exit 1
    if (!projectDir.empty()) {
        const std::wstring dir = std::filesystem::absolute(projectDir).wstring();
        mye::ProjectManifest manifest;
        if (!mye::IsProjectRoot(dir) || !mye::LoadProjectManifest(dir, manifest)) {
            std::fprintf(stderr, "invalid project: %s\n", mye::WideToUtf8(dir).c_str());
            MessageBoxW(nullptr, (L"プロジェクトが見つかりません:\n" + dir).c_str(),
                        L"MyEngine Editor", MB_ICONERROR | MB_OK);
            return 1;
        }
        config.projectRoot = dir;
        if (!manifest.name.empty()) {
            config.title += L" - " + mye::Utf8ToWide(manifest.name);
        }
        mye::ProjectRegistry registry;
        registry.Load();
        registry.Touch(dir, manifest.name);
    }

    mye::StartupSplash startupSplash;
    struct StartupSplashScope {
        mye::StartupSplash* splash = nullptr;
        ~StartupSplashScope()
        {
            if (splash != nullptr) {
                splash->Close();
            }
        }
    } startupSplashScope;
    const bool showStartupSplash = !selftest && !automation && !projectDir.empty();
    if (showStartupSplash) {
        mye::SplashDesc splashDesc;
        splashDesc.projectPath = std::filesystem::absolute(projectDir).wstring();
        mye::ProjectManifest splashManifest;
        if (mye::LoadProjectManifest(splashDesc.projectPath, splashManifest) && !splashManifest.name.empty()) {
            splashDesc.projectDisplayName = mye::Utf8ToWide(splashManifest.name);
        } else {
            splashDesc.projectDisplayName = splashDesc.projectPath;
        }
        splashDesc.imagePath = splashDesc.projectPath + L"\\assets\\editor\\splash.png";
        wchar_t buildCaption[256] = {};
        // 構成名は _DEBUG で分岐して作らず (規則 1)、ビルドに埋め込まれた文字列を Engine から受け取る
        swprintf_s(buildCaption, L"%hs | x64 | ABI v%u | %hs", mye::BuildConfigName(), MYE_API_VERSION, __DATE__);
        splashDesc.buildCaption = buildCaption;
        startupSplash.Start(splashDesc);
        startupSplashScope.splash = &startupSplash;
        config.startHidden = true;
        config.startupObserver = &startupSplash;
    }

    // EditorApp は約 200 KB あり、wWinMain のローカルにすると --selftest でもその分のスタックを使えない (Debug 既定の 1 MB の枠が狭まる)
    const std::unique_ptr<mye::EditorApp> appHolder = std::make_unique<mye::EditorApp>();
    mye::EditorApp& app = *appHolder;
    app.startupObserver = config.startupObserver;
    app.saveSceneOnStart = saveSceneOnStart;
    app.allowAutoUpdateCheck = !automation; // CI / 検証の起動ではネットワークに出ない
    app.allowChangeTracking = !automation;  // CI / 検証の起動では追跡サービスを起動も接続もしない
    app.autoPlay = autoPlay;
    app.openTimeline = openTimeline;
    app.openAnimPreview = openAnimPreview;
    app.sceneViewUi = sceneViewUi;
    app.animPreviewTick = animPreviewTick;
    app.openNet = config.netRole != 0;
    app.serverClient = config.netRole == mye::EngineConfig::kNetRoleClient;
    app.showcase = showcase;
    app.showcaseOptions = showcaseOptions;
    app.showcaseOptions.renderBenchScale = cli.renderBenchScale;
    app.editActorPath = editActorPath;
    app.packageDir = packageDir;
    app.packageDds = packageDds;
    app.packageZip = packageZip;
    app.packageBoot = packageBoot;
    app.perfRate = perfRate;
    app.perfMax = perfMax;
    app.startDeferred = startDeferred;
    app.selectName = selectName;
    app.pickTestFrame = pickTestFrame;
    app.sceneOverride = sceneOverride;
    app.browserProbe = browserProbe;
    app.openBrowserWindow = browserWindow;
    mye::EngineLoop loop;
    const int rc = loop.Run(config, app);
    // --package の成否は終了コードへ載せる (M52b。エンジン自体の失敗が優先)。--browser-embed-probe の成否 (M105a) も同じ
    return rc != 0 ? rc : (app.packageExitCode != 0 ? app.packageExitCode : app.BrowserProbeExitCode());
}
