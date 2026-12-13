#include "Editor/App/EditorApp.h"

#include <algorithm>
#include <cstdio> // M56c: HZB のミップ番号入りメニューラベルを訳文書式から組む
#include <filesystem>
#include <fstream>  // M66h: .gitignore の読み書き
#include <iterator>
#include <vector>

#include <Windows.h>

#include "Engine/Engine/UI/UIBoard.h" // M111d: プリセットが保つ矩形の基準 (板と同じキャンバス)
#include <commdlg.h>
#include <shellapi.h>

#include "Editor/ChangeTracking/AssetRegistrySync.h"
#include "Editor/Asset/AssetOps.h"
#include "Editor/Asset/ScriptSourceLocator.h"
#include "Editor/App/ChildProcess.h"
#include "Editor/App/DeviceLostRescue.h"
#include "Editor/Widgets/CreateMenu.h"
#include "Editor/App/EditorGlobalSettings.h"
#include "Editor/Project/ProjectManager.h" // M66d: 段階 C の RelaunchSelfWithProject
#include "Editor/Project/ProjectTemplates.h" // M66h: 推奨 .gitignore の正本
#include "Editor/SourceControl/ScmHint.h" // M66i: 保存ヒントの受け口
#include "Engine/Core/Ecs/ComponentRegistry.h"
#include "Engine/Engine/Asset/AssetDatabase.h"
#include "Engine/Engine/Script/ManagedHost.h" // M66d: 段階 B の .cs 再コンパイル
#include "Engine/Core/Util/Hash.h"
#include "Engine/Core/Localization/Localization.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Engine/Demo/DemoContent.h"
#include "Engine/Engine/Demo/StartScene.h" // ProjectUsesDemoContent / BuildEmptyStartScene
#include "Engine/Engine/Scene/EntityNaming.h"
#include "Engine/Engine/Physics/Fracture/FractureSystem.h" // PreloadFractureAssets (シーンロード直後の破片資産先読み)
#include "Engine/Engine/HotReload/DllReloader.h"
#include "Engine/Engine/Loop/DeviceFatal.h"
#include "Engine/Engine/HotReload/ReloadHub.h"
#include "Engine/Engine/Asset/ModelLoader.h"
#include "Engine/Engine/Net/NetRuntime.h"
#include "Engine/Engine/Particles/ParticleSystem.h" // M66h: 個人設定の流し込み
#include "Engine/Engine/Scene/Prefab.h"
#include "Engine/Engine/App/Project.h"
#include "Engine/Engine/Script/ScriptHost.h"
#include "Engine/Engine/Scene/TagNames.h" // 汎用タグ: RT メニューの適用範囲
#include "Engine/Platform/PathUtil.h"
#include "Engine/Platform/Win32Window.h"
#include "Engine/Engine/Replay/TimeTravel.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Engine/Scene/SceneSerializer.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Shader/ShaderManager.h"

#include "imgui.h"
#include "imgui_internal.h" // DockBuilder API
#include "ImGuizmo/ImGuizmo.h"

namespace mye {
namespace {

// M56c: Rendering > HZB に並べる段数。960x540 のピラミッドは 11 段あるが、上の方は
// 数テクセルしか無くて可視化しても情報が無い — 「段ごとに四角が倍になる」が読み取れる
// 範囲だけをメニューに出す。それより上を見たいときは --hzb-debug N で任意の段を指定できる
// (指定が段数を超えたら DeferredPath 側が最上段で頭打ちにする)
constexpr int kHzbDebugMenuMips = 6;

// 小さなテキストファイルを丸ごと読む (無ければ空)。M66h の .gitignore 専用で、
// バイト列を**一切正規化しない** — 追記して書き戻すときに既存行の改行コードを
// 勝手に揃えると、本人が触っていない行が全部 diff に乗る
std::string ReadWholeTextFile(const std::wstring& path)
{
    std::ifstream f(std::filesystem::path(path), std::ios::binary);
    if (!f) {
        return {};
    }
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// ★M70a: 型を引けなかったコンポーネントを抱えたまま保存したことを知らせる。
// 保存自体は成功していて中身も消えていないが、**黙って通すと「保存したのに次に開くと
// 値が既定へ戻った」ようにしか見えない** (実際は型が戻れば値も戻る)。Unity の
// Missing Script と同じで、「保持している」と言い切ることが手当ての本体。
// シーン保存とアセット (.actor.json / .prefab.json) 保存の 2 経路から呼ぶ
void NotifyUnknownKept(ToastCenter& toasts, const Scene& scene)
{
    const size_t n = scene.UnknownComponentCount();
    if (n == 0) {
        return;
    }
    char buf[192];
    std::snprintf(buf, sizeof(buf), Tr(StrId::Save_UnknownKept), static_cast<int>(n));
    toasts.Notify(LogLevel::Warn, buf, 8.0f); // 既定 4s だと保存トーストに紛れて読み落とす
}

// ブラウザの exe を選ぶファイルダイアログ (BrowserWindow のフック)。キャンセルは空
std::wstring PickBrowserExe(void* ownerHwnd)
{
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = static_cast<HWND>(ownerHwnd);
    ofn.lpstrFilter = L"Program (*.exe)\0*.exe\0All (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    return GetOpenFileNameW(&ofn) ? std::wstring(path) : std::wstring();
}

} // namespace



void EditorApp::OnStart(EngineContext& ctx)
{
    ctx.shaders->Load("forward_lit");
    if (allowAutoUpdateCheck) {
        update_.StartupCheck(); // 結果は別スレッドで届く。起動を待たせない
    }
    // 設定の置き場 (M26): プロジェクト起動時は <project>\.mye\、レガシー時は assets\ 直下
    const std::wstring settingsDir = ctx.projectRoot.empty()
        ? ctx.assetsRoot
        : ctx.projectRoot + L"\\" + kProjectLocalDir;
    settings_.Load(settingsDir);
    gameLift_.Bind(settings_.gameLift, [this]() { settings_.Save(); });
    // 名前付きレイアウト: ImGui ini + パネル開閉フラグを <settingsDir>\layouts に保存/復元
    layouts_.Init(settingsDir + L"\\layouts",
                  { { "Hierarchy", &hierarchy_.open },
                    { "Inspector", &inspector_.open },
                    { "Console", &console_.open },
                    { "Scene", &sceneView_.open },
                    { "Scene 2D", &sceneView_.mode2d },
                    { "Game", &gameView_.open },
                    { "Look", &lookWindow_.open },
                    { "Assets", &assetBrowser_.open },
                    { "Animation", &animation_.open },
                    { "Animator", &animatorController_.open },
                    { "AnimPreview", &animPreview_.open },
                    { "Search", &search_.open },
                    { "Profiler", &profiler_.open },
                    { "Performance Compare", &performanceCompare_.open },
                    { "Timeline", &timeline_.open },
                    { "Feel Monitor", &feelMonitor_.open },
                    { "Network", &net_.open },
                    { "GameLift", &gameLift_.open },
                    { "Source Control", &sourceControl_.open },
                    { "Diff", &sourceControl_.diffOpen },
                    { "AI Changes", &aiChanges_.open },
                    { "Browser", &browser_.open },
                    { "Terminal", &terminal_.open },
                    { "Particle Settings", &particleSettings_.open },
                    { "Sound Generator", &soundGen_.open },
                    { "Audio Mixer", &audioMixer_.open },
                    { "Behavior Tree", &behaviorTree_.open },
                    { "SpriteEditor", &spriteEditor_.open },
                    { "TilePalette", &tilePalette_.open },
                    { "Project Settings", &projectSettings_.open },
                    { "Build Settings", &buildSettings_.open },
                    { "Stats", &showStats_ } });
    if (!sceneOverride.empty()) {
        scenePath_ = sceneOverride;
    } else if (showcase != nullptr) {
        // ★ショーケースは専用の保存先 (ShowcaseScenes.cpp の表)。main.scene.json のままにすると
        //   Ctrl+S ひとつで既定デモシーンが置き換わり、golden.rep の入力が変わってしまう (M46i)
        scenePath_ = ShowcaseScenePath(*showcase, ctx.assetsRoot);
    } else {
        scenePath_ = ctx.assetsRoot + L"\\scenes\\main.scene.json";
        ProjectManifest manifest; // ブートシーンはマニフェスト優先 (M26)
        if (!ctx.projectRoot.empty() && LoadProjectManifest(ctx.projectRoot, manifest)) {
            scenePath_ = ProjectBootScenePath(ctx.projectRoot, manifest);
        }
    }
    ctx.reloadHub->SetActiveScenePath(scenePath_);
    // 未保存・再生中・ミニシーン編集中に開いているシーンへ来た外部変更は保留にする。
    // 保存直後の自分の保存による監視イベントは clean なので、今までどおり適用される
    ctx.reloadHub->SetSceneApplyGate([this](const std::wstring&) {
        return !playMode_.InPlayMode() && actorEdit_ == nullptr && !IsSceneDirty();
    });
    rebuildDockLayout_ = !std::filesystem::exists(ctx.imguiIniPath);

    // リソース (メッシュ/マテリアル/モデル) は毎回登録する。
    // シーンファイルは AssetID しか持たないため、実体の登録は起動側の責務
    // (パスベースの完全なアセット解決は AssetManager の将来拡張)
    const bool usesDemo = ProjectUsesDemoContent(ctx, scenePath_, showcase != nullptr);
    if (usesDemo) {
        RegisterDemoContent(ctx);
    }
    RegisterAssetLibraries(ctx); // シーンロード前に .prefab/.anim を登録 (参照解決のため)
    if (startupObserver != nullptr) {
        startupObserver->OnStage(StartupStage::Assets);
    }
    if (usesDemo) {
        // ショーケース材質はデモを使う限り無条件で登録する (M50a)。名前キーの少数登録で冪等・非ハッシュなので
        // 常時登録が安全 — フラグゲートだと保存済みショーケースを --scene で直接開いたときに
        // 材質が解決されず、キューブ群が描画されない
        RegisterRtShowcaseContent(ctx);
        RegisterPartsShowcaseContent(ctx);
        RegisterFlowShowcaseContent(ctx); // M51j (flow_* 材質。少数の名前キー登録なので常時)
        RegisterLocalPlayersContent(ctx); // M52g (mp_* 材質。同上の理由で常時)
        RegisterNetDuelContent(ctx);      // M52i (duel_* 材質。同上)
        RegisterRenderShowcaseContent(ctx); // M54a (rdemo_* 材質。同上)
        RegisterTerrainShowcaseContent(ctx); // M58c (tdemo_* 材質。同上)
        RegisterPhysicsShowcaseContent(ctx); // M59d (pdemo_* 材質。同上)
        RegisterJointShowcaseContent(ctx);   // M60i (jdemo_* 材質 + 車輪メッシュ。同上)
        RegisterFogShowcaseContent(ctx);     // M57追補 (fdemo_* 材質。同上)
        RegisterParticleShowcaseContent(ctx); // M63a (vdemo_* 材質 + 手続きテクスチャ。同上)
        RegisterAcousticShowcaseContent(ctx); // M65b (adem_* 材質。同上)
        RegisterModalShowcaseContent(ctx);    // M76f (mdemo_* 材質。同上)
    }
    if (showcase != nullptr && showcase->prepare != nullptr) {
        // シーンファイルを先に確保してから普通のロード経路で開く (--flow-demo の 2 シーン)。
        // ここで組む = GameLogic.dll / C# コンパイル済み (EngineLoop が OnStart 前に実施)
        // なので FlowTitleDriver / FlowMenu のアタッチが解決できる
        showcase->prepare(ctx);
    }
    undo_.SetPrefabLibrary(ctx.prefabs); // 編集直後の override リスト記録 (M48e)
    if (std::filesystem::exists(scenePath_)) {
        SceneSerializer::LoadFromFile(*ctx.scene, scenePath_);
        // ロード直後 1 回だけ: 閉じている間に更新されたプレハブへ非 override を追随させる (M48e)
        Prefab::RefreshNonOverridden(*ctx.scene, *ctx.prefabs);
        // 最初の物理 tick より前に破片資産を先読みしておく (Autoplay/Play で即シミュレートされても
        // 1 tick 目から凸包が登録済みになる)
        PreloadFractureAssets(ctx.scene->GetWorld());
    } else if (showcase != nullptr && showcase->build != nullptr) {
        showcase->build(ctx, showcaseOptions);
    } else if (usesDemo) {
        BuildDemoScene(ctx, perfRate, perfMax);
    } else {
        BuildEmptyStartScene(ctx);
    }
    if (startupObserver != nullptr) {
        startupObserver->OnStage(StartupStage::Scene);
    }
    if (saveSceneOnStart) {
        std::filesystem::create_directories(std::filesystem::path(scenePath_).parent_path());
        SceneSerializer::SaveToFile(*ctx.scene, scenePath_);
    }
    if (!selectName.empty()) {
        ctx.scene->GetWorld().ApplyStructuralChanges();
        if (GameObject g = ctx.scene->Find(selectName)) {
            selection_.SelectOnly(ctx.scene->EnsureFileId(g.Id()));
            MYE_LOG_INFO("selected '%s' (fileId %llu)", selectName.c_str(),
                         static_cast<unsigned long long>(selection_.primary));
        }
    }
    if (!editActorPath.empty()) {
        // M48k: ダブルクリック相当の口。他の検証フラグと同じく起動直後に 1 回だけ効く
        OpenActorEdit(ctx, std::filesystem::absolute(editActorPath).wstring());
    }
    if (!packageDir.empty()) {
        // M51j: CLI パッケージ (GUI の「ビルドを作成」と同じパイプライン)
        buildSettings_.StartCliPackage(std::filesystem::absolute(packageDir).wstring(),
                                       packageDds, packageZip, packageBoot);
    }
    playMode_.SetNetClientLocked(serverClient);
    if (autoPlay && !actorEdit_) { // 編集モード中の Play は禁止 (ツールバーでも無効化している)
        playMode_.Play(*ctx.scene);
    }
    if (openNet) {
        net_.open = true;
    }
    if (openTimeline) {
        timeline_.open = true; // プローブの分岐レーンを --screenshot で撮れるように (M72c)
    }
    if (sceneViewUi) {
        sceneView_.ShowUiBoardView(); // 2D・板全体・Scene タブ前面 (--ui-demo と併用して UI 板を撮る)
    }
    if (openAnimPreview) {
        animPreview_.open = true; // 選択は --anim-preview の NAME を selectName として上で済んでいる
        if (animPreviewTick >= 0) {
            animPreview_.SetTick(animPreviewTick);
        }
    }
    if (startDeferred) {
        ctx.renderPath = ctx.renderPathDeferred;
    }

    // ---- フィードバック層の初期化 (M27b) ----
    {
        ProjectManifest manifest;
        if (!ctx.projectRoot.empty() && LoadProjectManifest(ctx.projectRoot, manifest)) {
            projectName_ = manifest.name;
        }
    }
    // ---- パーティクルの個人設定を流し込む (M66h、spec §4.2 の決定 8) ----
    // ★比較モード / 比較オフセット / SIMD の正本は <project>\.mye\editor_settings.json。
    //   Engine 層は EditorSettings を知らないので、**Editor が起動時に押し込む**。
    //   `--particle-compare` で起動していたら CLI を勝たせる (撮影の再現性が
    //   機体の個人設定で割れると、golden が「撮った人によって違う」ものになる)
    if (ctx.particles != nullptr) {
        if (!ctx.particles->CompareOverriddenByCli()) {
            ctx.particles->SetCompareMode(settings_.particleCompareMode);
        }
        ctx.particles->SetCompareOffsetX(settings_.particleCompareOffsetX);
        ctx.particles->Cpu().SetSimdEnabled(settings_.particleCpuSimd);
    }

    // ---- Source Control (M66b) ----
    // ★プロジェクト起動のときだけ立ち上げる。裸起動では DLL のロードすらしない
    //   (どのリポジトリかが決まらないので機能が成立しない = Unavailable::NoProject)。
    //   ロードに失敗しても例外は飛ばない = エディタの他機能は一切影響を受けない
    scm_.Start(GetExecutableDir(), ctx.projectRoot, settings_.scmAutoFetch,
               settings_.scmFetchIntervalMin);
    // ---- AI Change Tracking (M104j) ----
    // 既定は無効。有効なプロジェクトの対話起動でだけ、サービスへ接続 (居なければ起動) する
    changeTracking_.Start(GetExecutableDir(), ctx.projectRoot,
                          allowChangeTracking && settings_.changeTrackingEnabled);
    // 復元 (M104p2): 書く前後は ReloadHub の一括適用で囲む (git の一括適用と同じ口。EndBatch は RestoreRunner がどの経路でも 1 回呼ぶ)。
    // 起動時の回復は対話起動のときだけ見る (自動実行の起動では何も読まず、何も書かない)。追跡が無効でも、ジャーナルは利用者のファイルの安全のものなので見る
    {
        RestoreRunHooks hooks;
        hooks.beginBatch = [&ctx]() {
            if (ctx.reloadHub != nullptr) {
                ctx.reloadHub->BeginBatch();
            }
        };
        hooks.endBatch = [&ctx](const std::vector<BatchChange>& changes) {
            if (ctx.reloadHub != nullptr) {
                ctx.reloadHub->EndBatch(changes);
            }
            // ReloadHub は削除を扱わず、新しいファイルも登録しない。アセットの登録を、復元が書いた結果に合わせる
            if (ctx.assetDb != nullptr) {
                SyncAssetRegistry(*ctx.assetDb, ctx.projectRoot, changes);
            }
        };
        changeTracking_.Restore().SetHooks(std::move(hooks));
        if (allowChangeTracking) {
            changeTracking_.Restore().ScanRecovery();
            if (changeTracking_.Restore().RecoveryPending()) {
                restoreRun_.OpenRecovery();
            }
        }
    }
    // 「ここまで確認済みにする」の印は表示だけのもの。エディタの設定に残し、記録にもサービスにも書かない (M104m)
    changeTracking_.Overlay().LoadAcks(settings_.aiChangeAcks);
    changeTracking_.Overlay().SetAckSink([this](const std::map<std::string, int64_t>& acks) {
        settings_.aiChangeAcks = acks;
        settings_.Save();
    });
    // 強調の入・切と 4 色も個人の設定 (M104m2)。窓や Hierarchy で変えたら保存する
    changeTracking_.Overlay().LoadPrefs(settings_.aiChangePalette, settings_.aiChangeShowOverlay);
    changeTracking_.Overlay().SetPrefsSink([this](const OverlayPalette& palette, bool show) {
        settings_.aiChangePalette = palette;
        settings_.aiChangeShowOverlay = show;
        settings_.Save();
    });
    changeTracking_.Overlay().LoadGhostPref(settings_.aiChangeShowGhosts);
    changeTracking_.Overlay().SetGhostPrefSink([this](bool show) {
        settings_.aiChangeShowGhosts = show;
        settings_.Save();
    });
    // ---- 初回自動ビルド (M66m) ----
    // DLL が丸ごと無い (まだ一度も build_collab.bat を回していない) ときだけ試す。
    // cargo が無ければ StartCollabBuild が黙って nullptr を返す = rustup 未導入の
    // 同僚には今まで通り無音の縮退のまま (エラーログもトーストも出さない)
    if (scm_.State() == Unavailable::NoService) {
        collabBuildProc_ = StartCollabBuild(collabBuildLog_);
    }
    // ---- C++ スクリプトの自動焼き直し (2026-09-18) ----
    // プロジェクトの cache\GameLogic.dll は **sln の外**なので、エンジンを再ビルドしても
    // 追従しない。MYE_API_VERSION を bump した後に開くと ScriptHost が版違いで拒否し、
    // 「C++ スクリプトが 1 本も無い世界」で始まる = 動くけれど別物 (M70e で三校が踏んだ)。
    // 初回ロードが失敗したときだけ、[Rebuild Scripts] と同じ経路を 1 回だけ撃つ。
    // ★自動で撃ち直さない — ここが失敗するのは大抵「ABI が変わってスクリプト側が
    //   コンパイルを通らない」場面で、繰り返しても同じ失敗を積むだけになる (直すのは人間)。
    //   DllReloader が失敗した mtime へ再挑戦しないのと同じ理由 (M70e)
    {
        const bool hasProject = !ctx.projectRoot.empty();
        const bool scriptsLoaded = ctx.dllReloader != nullptr && ctx.dllReloader->Version() != 0;
        // 数えるのはプロジェクト起動でロードに失敗したときだけ (裸起動で余計な列挙をしない)
        const size_t scriptCount =
            (hasProject && !scriptsLoaded) ? CountProjectScriptSources(ctx.projectRoot) : 0;
        if (ShouldAutoRebuildScripts(hasProject, !packageDir.empty(), scriptsLoaded,
                                     scriptCount)) {
            scriptBuildProc_ = StartGameLogicBuild(ctx, scriptBuildLog_);
            if (scriptBuildProc_ != nullptr) {
                scriptBuildAuto_ = true;
                toasts_.Notify(LogLevel::Info, Tr(StrId::Scm_ScriptAutoRebuild));
            }
            // 起動そのものに失敗したときはトーストを出さない — 理由は
            // PrepareProjectScriptsBat が既にログへ出しており、EngineLoop も
            // 「NO C++ scripts are registered」を ERROR で出している
        }
    }
    // 保存ヒントの受け口 (M66i)。AssetOps の自由関数や各 Save 窓は
    // SourceControlSession を知らないので、中継はここ 1 箇所で張る。
    // ★Unavailable / リポジトリ外の判定は HintSaved の中にある = 呼び出し側は
    //   「保存した」とだけ言えばよい
    scmhint::SetSink(
        [](void* user, const std::wstring& absPath) {
            static_cast<EditorApp*>(user)->NoteFileSaved(absPath);
        },
        this);
    // ★既定表示はプロジェクト起動のときだけ開く (spec §4.3、M66c)。Assets と同じ
    //   ドック束のタブなので場所を取らず、利用不可でも「なぜ使えないか」が読める。
    //   裸起動では Source control 自体が成立しない (NoProject) ので出さない。
    //   ★ImGui の imgui.ini はこの bool を保存しない (p_open は ImGui の管理外) —
    //     ユーザーの開閉を跨いで覚えるのは名前付きレイアウト (panels.json) だけ
    sourceControl_.open = !ctx.projectRoot.empty();
    if (scm_.CanonicalRootMismatch()) {
        // 起動時 1 回だけ。窓を開かなくても気付ける場所はここしかない。
        // ★ログにも残す — トーストは 4 秒で消えるので、後から「本当に出たのか」を
        //   確かめる手段が無くなる (INFO で出す。WARN にすると ToastCenter の
        //   ログ自動収集が拾って**同じ内容のトーストが 2 枚**出る)
        MYE_LOG_INFO("[collab] canonicalRoot mismatch: recorded=%s actual=%s",
                     scm_.CanonicalRoot().c_str(), WideToUtf8(ctx.projectRoot).c_str());
        toasts_.Notify(LogLevel::Warn, Tr(StrId::Scm_CanonicalMismatch));
    }
    // ---- 書き込みトランザクション (M66d) ----
    // ★後処理でシーンを開き直す / 再起動する必要があるので、EditorApp の私有関数を
    //   フックとして渡す。GitTransaction 側は「誰がやるか」を知らないまま
    //   段階 A/B/C の手順だけを持つ
    {
        GitTransaction::Hooks hooks;
        hooks.loadScene = [this, &ctx](const std::wstring& path) {
            const bool ok = LoadSceneFromPath(ctx, path);
            if (ok) {
                savedStateSerial_ = undo_.StateSerial(); // ロード直後 = clean
            }
            return ok;
        };
        hooks.newScene = [this, &ctx]() {
            // アクティブシーンがブランチ側で消えた (spec §4.1)。
            // ★lastScenePath も消す — 残すと次の起動で「無いファイル」を開こうとする
            ExecuteAction(ctx, PendingAction::NewScene);
            scenePath_.clear();
            ctx.reloadHub->SetActiveScenePath(L"");
            settings_.lastScenePath.clear();
            settings_.Save();
        };
        hooks.toast = [this](LogLevel level, const std::string& text) {
            toasts_.Notify(level, text);
        };
        hooks.compileCs = [&ctx]() {
            if (ctx.managedHost != nullptr && ctx.managedHost->IsReady()) {
                ctx.managedHost->CompileScripts(ctx.assetsRoot + L"\\scripts");
            }
        };
        hooks.relaunch = [&ctx]() {
            // 失敗 (ShellExecuteW が 32 以下) は false を返す。呼び手はモーダルを
            // 閉じずに「手動で起動し直してください」を出す = 食い違ったまま編集させない
            if (!RelaunchSelfWithProject(ctx.projectRoot)) {
                return false;
            }
            ctx.requestExit = true;
            return true;
        };
        hooks.activeScenePath = [this]() {
            // ミニシーン編集中は「今開いている文書」= アセット側。
            // ただしゲートが ActorEdit で閉じているので、実際にはここへ来ない
            return actorEdit_ ? actorEdit_->path : scenePath_;
        };
        hooks.freshBlockers = [this, &ctx]() {
            auto in = BuildGateInputs(ctx);
            in.animationDirty = animation_.HasUnsavedChanges();
            // プレビュー窓もイベントを書き換える (M89o)
            in.controllerDirty = animatorController_.HasUnsavedChanges() || animPreview_.HasUnsavedChanges();
            in.mixerDirty = audioMixer_.HasUnsavedChanges();
            in.behaviorTreeDirty = behaviorTree_.HasUnsavedChanges();
            in.projectSettingsDirty = projectSettings_.HasUnsavedChanges();
            in.spriteEditorDirty = spriteEditor_.HasUnsavedChanges();
            return ComputeBlockers(in);
        };
        hooks.openPath = [](const std::wstring& path) {
            const std::wstring args = L"/select,\"" + path + L"\"";
            ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
        };
        gitTx_.SetHooks(std::move(hooks));
    }
    savedStateSerial_ = undo_.StateSerial(); // ロード直後 = clean
    {
        wchar_t title[256] = {};
        GetWindowTextW(static_cast<HWND>(ctx.window->Hwnd()), title, 256);
        baseTitle_ = title;
    }
    lastDllVersion_ = ctx.dllReloader->Version();
    lastReloadCount_ = ctx.reloadHub->ReloadCount();
    // エクスプローラーからのファイルドロップを受理する (エディタ専用機能なのでここで有効化。
    // ゲーム実行系は DragAcceptFiles を呼ばないため対象外のまま)
    DragAcceptFiles(static_cast<HWND>(ctx.window->Hwnd()), TRUE);
    // 管理者権限で起動されたエディタ (管理者 VS からの F5 等) は UIPI が中権限エクスプローラー
    // からの WM_DROPFILES を遮断し、ドラッグが禁止カーソルになる。シェル D&D に必要な
    // 3 メッセージ (WM_DROPFILES / WM_COPYDATA / WM_COPYGLOBALDATA) のみ下位権限から許可する。
    // 非昇格時は実質 no-op。エディタ限定の緩和で、Runtime.exe には適用しない
    {
        const HWND hwnd = static_cast<HWND>(ctx.window->Hwnd());
        constexpr UINT kCopyGlobalData = 0x0049; // WM_COPYGLOBALDATA (ヘッダ未定義の内部メッセージ)
        ChangeWindowMessageFilterEx(hwnd, WM_DROPFILES, MSGFLT_ALLOW, nullptr);
        ChangeWindowMessageFilterEx(hwnd, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
        ChangeWindowMessageFilterEx(hwnd, kCopyGlobalData, MSGFLT_ALLOW, nullptr);
    }
    // ブラウザ窓 (M105b): 設定の復元。自動起動はしない (「起動」を押すまでブラウザは起動しない)
    browser_.SetMainWindow(ctx.window->Hwnd());
    {
        EditorGlobalSettings globals;
        globals.Load();
        browser_.ApplySettings({ globals.browserId, globals.browserCustomExe, globals.browserStartUrl });
        terminal_.ApplySettings({ globals.terminalShell, globals.terminalFontSize, globals.terminalScrollback,
                                  globals.terminalLoadVsDevEnv });
    }
    if (openBrowserWindow || !browserProbe.id.empty()) {
        browser_.open = true;
    }
    // フォーカスの往復 (ブラウザ窓)。メッセージは消費しない
    //  - メイン窓のクライアント領域でのボタン押下: 子窓 (ブラウザ) がフォーカスを持っていればメイン窓へ戻す
    //  - 子孫窓 (= 埋め込んだブラウザ) でのボタン押下の通知 (WM_PARENTNOTIFY。システムが祖先へ送る): 子窓へフォーカスを渡す予約。
    //    Edge / Chrome とも届くことを実クリックで確認した (ADR-040 O10)。WM_MOUSEACTIVATE はメイン窓がアクティブだと来ない
    ctx.window->AddMsgHandler([this](void*, uint32_t msg, uint64_t wparam, int64_t, int64_t&) {
        switch (msg) {
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_XBUTTONDOWN:
            browser_.ReturnFocusToMain();
            break;
        case WM_PARENTNOTIFY:
            switch (LOWORD(wparam)) {
            case WM_LBUTTONDOWN:
            case WM_RBUTTONDOWN:
            case WM_MBUTTONDOWN:
            case WM_XBUTTONDOWN: {
                POINT cursor = {};
                if (GetCursorPos(&cursor)) {
                    browser_.NoteMouseDownAt(cursor.x, cursor.y);
                }
                break;
            }
            default:
                break;
            }
            break;
        default:
            break;
        }
        return false;
    });
    if (!browserProbe.id.empty()) {
        // M105a: 子窓がフォーカス中でも生マウス (WM_INPUT) が届くかを数える (O8)。メッセージは消費しない
        browserProbe_ = std::make_unique<BrowserEmbedProbe>(browserProbe, browser_);
        BrowserEmbedProbe* probe = browserProbe_.get();
        ctx.window->AddMsgHandler([probe](void*, uint32_t msg, uint64_t, int64_t, int64_t&) {
            if (msg == WM_INPUT) {
                probe->OnRawInput();
            }
            return false;
        });
    }
    // × ボタン (WM_CLOSE) の横取り + WM_DROPFILES の受信。ハンドラは DefWindowProc より先に走る
    ctx.window->AddMsgHandler([this](void*, uint32_t msg, uint64_t wparam, int64_t, int64_t& result) {
        if (msg == WM_CLOSE) {
            closeRequested_ = true;
            result = 0;
            return true;
        }
        if (msg == WM_DROPFILES) {
            HDROP drop = reinterpret_cast<HDROP>(wparam);
            PendingFileDrop pd;
            POINT pt = {};
            pd.inClientArea = (DragQueryPoint(drop, &pt) != FALSE); // クライアント座標
            pd.clientX = static_cast<float>(pt.x);
            pd.clientY = static_cast<float>(pt.y);
            const UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < n; ++i) {
                const UINT len = DragQueryFileW(drop, i, nullptr, 0); // 終端を除く必要長
                std::vector<wchar_t> buf(len + 1);
                DragQueryFileW(drop, i, buf.data(), len + 1);
                pd.paths.emplace_back(buf.data(), len);
            }
            DragFinish(drop); // 分岐より先に必ず解放 (シェル側の HDROP リーク防止)
            pendingFileDrops_.push_back(std::move(pd));
            result = 0;
            return true;
        }
        return false;
    });

    MYE_LOG_INFO("EditorApp started (%u entities)", ctx.scene->GetWorld().AliveCount());
}

void EditorApp::OnTick(EngineContext& ctx)
{
    // ゲームロジック (GameLogic.dll のスクリプト) は Play 中のみ実行される。
    // 専用サーバのクライアントは常に実行する: サーバの sim は Pause できず常に実行しているので、
    // 止めた tick があると world が割れる (Pause / Step はツールバー側で無効にしてある)
    const bool simulateThisTick = playMode_.ConsumeSimulateTick();
    ctx.simulateScripts = simulateThisTick || serverClient;
}

bool EditorApp::GameMouseArea(InputRect& out)
{
    // マウス座標はエディタ全体のクライアント px。Game ビューの外 (停止ボタン / インスペクタ) の
    // クリックをゲームの「画面クリック」にしないため、画像の矩形で絞る
    out = gameView_.GameArea();
    return true;
}

bool EditorApp::GameOwnsKeyboard()
{
    return ImGui::GetCurrentContext() == nullptr || !ImGui::GetIO().WantTextInput;
}

bool EditorApp::WantsRenderViewsLate(EngineContext& ctx)
{
    const Scene* const current = actorEdit_ ? &actorEdit_->scene : ctx.scene;
    if (current != sceneViewPreparedScene_) {
        // OnImGui でアセット編集の開始・終了があった: 準備したカメラ・板は別のシーンのもの。
        // このフレームは描かず、前の絵のまま 1 フレーム待つ (次の OnRenderViews で準備し直す)
        sceneView_.CancelLateRender();
        return false;
    }
    return sceneView_.WantsLateRender();
}

void EditorApp::OnRenderViewsLate(EngineContext& ctx)
{
    // 本シーンの WorldMatrix は EngineLoop がこの直前に更新済み。ミニシーンはエンジンの tick に
    // 載っていないので、OnRenderViews と同じく自前で更新する
    if (actorEdit_) {
        Scene* const mainScene = ctx.scene;
        ctx.scene = &actorEdit_->scene;
        actorEdit_->scene.GetWorld().ApplyStructuralChanges();
        actorTransform_.Update(actorEdit_->scene.GetWorld());
        sceneView_.RenderLate(ctx, selection_);
        ctx.scene = mainScene;
    } else {
        sceneView_.RenderLate(ctx, selection_);
    }
}

void EditorApp::OnRenderViews(EngineContext& ctx)
{
    // 水面プレビュー: Edit 中かつオンの間だけ、描画専用の経過秒を進める。Play 中・オフでは 0 に戻す
    // (水面の時計は WaterWave.timeTicks = シミュレーション tick。Play 中はそちらだけで動かす)
    if (ctx.renderSystem) {
        if (EditorWaterPreviewOn() && playMode_.State() == PlayState::Editing) {
            ctx.renderSystem->waterPreviewSeconds += ImGui::GetIO().DeltaTime;
        } else {
            ctx.renderSystem->waterPreviewSeconds = 0.0f;
        }
    }
    {
        // M111: シーンビューの UI 板。キャンバスの縦横比は GameView が最後に描いた RT に合わせる
        // (このフレームの GameView はこの後に描くので 1 フレーム遅れる)
        SceneViewWindow::UiBoardInput boardIn;
        boardIn.show = settings_.sceneViewShowUi;
        boardIn.worldCtx = gameView_.LastUiWorldContext();
        gameView_.LastRenderSize(boardIn.gameW, boardIn.gameH);
        sceneView_.SetUiBoardInput(boardIn);
        const uilayout::CanvasInfo boardCanvas = uiboard::BoardCanvas(boardIn.gameW, boardIn.gameH);
        inspector_.SetAuthoringCanvas(boardCanvas.w, boardCanvas.h);
        inspector_.SetEditorSettings(&settings_);
        gameView_.SetEditorSettings(&settings_);
    }
    if (actorEdit_) {
        // ミニシーン編集モード (M48k): SceneView だけアセットのミニシーンを描く。
        // **ミニシーンはエンジンの tick に載っていない** ので、WorldMatrix はここで自前に
        // 更新する (TransformSystem は純関数なので World を渡すだけでよい)
        Scene* const mainScene = ctx.scene;
        ctx.scene = &actorEdit_->scene;
        actorEdit_->scene.GetWorld().ApplyStructuralChanges();
        actorTransform_.Update(actorEdit_->scene.GetWorld());
        sceneView_.OnRenderViews(ctx, selection_); // selection_ は編集中アセット側 (中身を入替済み)
        ctx.scene = mainScene;
        sceneViewPreparedScene_ = &actorEdit_->scene;
    } else {
        sceneView_.OnRenderViews(ctx, selection_);
        sceneViewPreparedScene_ = ctx.scene;
    }
    gameView_.OnRenderViews(ctx); // GameView は常に本シーン (編集モードでも実行結果を見せる)
    preview_.OnRenderViews(ctx);  // アセットサムネイル生成 (D3D 描画はこのフェーズのみ)
    animPreview_.OnRenderViews(ctx); // 骨アニメのプレビュー (M89n)
    scenePreview_.OnRenderViews(ctx); // Before / After の比較 (M104s。専用の Scene と RT だけ)

    // ---- 反射プローブのベイク (M56e) ----
    // ★ここでしか焼かない (メニューのコールバックから直接呼ばない — 理由は EditorApp.h)。
    //   焼くのは押された次の 1 フレームだけ = 「見えたら焼く」自動ベイクは存在しない
    if (probeBakeRequested_) {
        probeBakeRequested_ = false;
        probeBaker_.assetsRoot = ctx.assetsRoot;
        // キャプチャは Forward 固定 (共有 GBuffer を 128^2 へ縮めない。EngineLoop と同じ理由)
        if (probeBaker_.Bake(ctx.scene->GetWorld(), *ctx.device, *ctx.renderPathForward,
                             *ctx.shaders, *ctx.resources, sceneView_.CameraPosition(), 0.1f,
                             500.0f, probePreview_)) {
            showProbePreview_ = true;
            probePreviewAdHoc_ = true; // 窓は「今焼いたもの」を出す
            toasts_.Notify(LogLevel::Info, Tr(StrId::Probe_Baked));
        } else {
            toasts_.Notify(LogLevel::Warn, Tr(StrId::Probe_BakeFailed));
        }
    }
    // ---- M56f: シーンに置いた反射プローブを全部焼いて描画へ載せる ----
    // ★同じ理由でここでしか焼かない。焼き終えた束を RenderSystem へ向けるところまでが
    //   1 組 — 向けないと「焼いたのに何も変わらない」になる
    if (probeBakeAllRequested_) {
        probeBakeAllRequested_ = false;
        probeBaker_.assetsRoot = ctx.assetsRoot;
        if (ctx.renderSystem != nullptr) {
            // 作り直す前に参照を切る (BakeAll は先頭で束を破棄する = ぶら下がる)
            ctx.renderSystem->reflectionProbes = nullptr;
        }
        if (probeBaker_.BakeAll(ctx.scene->GetWorld(), *ctx.device, *ctx.renderPathForward,
                                *ctx.shaders, *ctx.resources, probeSet_)) {
            if (ctx.renderSystem != nullptr) {
                ctx.renderSystem->reflectionProbes = &probeSet_.set;
            }
            probePreviewAdHoc_ = false;
            probePreviewIndex_ = 0;
            showProbePreview_ = true;
            toasts_.Notify(LogLevel::Info, Tr(StrId::Probe_BakedAll));
        } else {
            toasts_.Notify(LogLevel::Warn, Tr(StrId::Probe_BakeAllFailed));
        }
    }
}

void EditorApp::OnShutdown(EngineContext& ctx)
{
    // M56f: 束を捨てる前に参照を切る → デバイスが生きているうちにテクスチャを解放する
    if (ctx.renderSystem != nullptr) {
        ctx.renderSystem->reflectionProbes = nullptr;
    }
    probeSet_.Clear();
    probePreview_ = {};
    probeBaker_.Shutdown();
    // M66i: 受け口を **Shutdown より先に**外す。畳んだ後に誰かが保存すると
    // 死んだセッションへヒントが飛ぶ (HintSaved は Ready() でない間 no-op だが、
    // 経路そのものを残さない)
    scmhint::SetSink(nullptr, nullptr);
    ctx.reloadHub->SetSceneApplyGate({}); // this を捕まえた口を残さない
    // M66b: destroy (worker を join) -> FreeLibrary。デバイス解放とは無関係だが、
    // ★プロセス終了任せにすると、走行中の worker のコードごとアンロードされうる
    scm_.Shutdown();
    // 接続を閉じるだけ。サービスは止めない (Editor を閉じても記録が続く)
    changeTracking_.Restore().Shutdown(); // 書き込みの途中で終了するなら、ReloadHub が生きているうちに EndBatch を通す
    changeTracking_.Shutdown();
    // 子窓にしたブラウザ窓は、メイン窓の Destroy より前に外へ戻す (Destroy すると子窓も道連れになる)
    browser_.Shutdown();
    // ターミナルのシェルを終わらせる (Job を閉じて子孫ごと)。窓を閉じていても生きているので、ここで必ず破棄する
    terminal_.Shutdown();
    // GameLift 窓の Server.exe を停止手順 (イベント → 猶予 → 強制終了) で止める
    gameLift_.Shutdown();
}

void EditorApp::OnDeviceLost(EngineContext& ctx)
{
    // 束を握る参照を先に切る。ディスクへは書かない (焼き直しは復旧後)
    rebakeProbesAfterRestore_ = !probeSet_.probes.empty();
    if (ctx.renderSystem != nullptr) {
        ctx.renderSystem->reflectionProbes = nullptr;
    }
    probeSet_.Clear();
    probePreview_ = {};
    probePreviewAdHoc_ = true;
    probeBaker_.ReleaseGpu();
    sceneView_.ReleaseGpu();
    gameView_.ReleaseGpu();
    preview_.ReleaseGpu();
    animPreview_.ReleaseGpu();
    scenePreview_.ReleaseGpu();
}

void EditorApp::OnDeviceRestored(EngineContext& ctx)
{
    // ビュー RT とサムネイルは次の OnRenderViews / 要求で作り直される (サイズは窓が持っている)。
    // 焼き済みプローブはシーン読み込み後に手で焼いたものと同じ入力から焼き直す
    if (rebakeProbesAfterRestore_) {
        rebakeProbesAfterRestore_ = false;
        probeBaker_.assetsRoot = ctx.assetsRoot;
        if (probeBaker_.BakeAll(ctx.scene->GetWorld(), *ctx.device, *ctx.renderPathForward,
                                *ctx.shaders, *ctx.resources, probeSet_)) {
            if (ctx.renderSystem != nullptr) {
                ctx.renderSystem->reflectionProbes = &probeSet_.set;
            }
            probePreviewAdHoc_ = false;
        } else {
            toasts_.Notify(LogLevel::Warn, Tr(StrId::Probe_BakeAllFailed));
        }
    }
}

void EditorApp::OnDeviceFatal(EngineContext& ctx, const DeviceFatalInfo& info)
{
    // ★再生中の ctx.scene は動いている世界なので書かない。編集状態は Play 開始前のスナップショット。
    //   元のシーンファイルは上書きせず、プロジェクト配下の crash\ へ別ファイルで書く
    RescueSaveResult saved;
    try {
        nlohmann::json doc;
        if (const nlohmann::json* prePlay = playMode_.PrePlaySnapshot()) {
            doc = *prePlay;
        } else if (ctx.scene != nullptr) {
            doc = SceneSerializer::SaveToJson(*ctx.scene);
        }
        const std::wstring rootDir = ctx.projectRoot.empty() ? GetExecutableDir() : ctx.projectRoot;
        saved = SaveRescueScene(doc, rootDir, RescueSceneName(scenePath_), RescueTimestamp());
    } catch (const std::exception& ex) {
        saved.error = ex.what();
    }
    if (actorEdit_) {
        MYE_LOG_WARN("[device] the mini-scene being edited (%s) is not rescued; only the scene is",
                     WideToUtf8(actorEdit_->path).c_str());
    }

    std::wstring detail;
    if (saved.ok) {
        detail = Utf8ToWide(Tr(StrId::DevLost_SceneSaved)) + L"\n" + saved.path;
    } else {
        MYE_LOG_ERROR("[device] scene rescue failed: %s", saved.error.c_str());
        detail = Utf8ToWide(Tr(StrId::DevLost_SaveFailed)) + L" " + Utf8ToWide(saved.error);
    }
    ReportDeviceFatal(ctx.window != nullptr ? ctx.window->Hwnd() : nullptr, info, detail);
}

// 焼いた 6 面のサムネイル (M56e)。**Inspector ではなく専用の小窓**に出す。並びは十字 (ProbeWriteFacesPng と同一) で、
// 隣り合う面が画面上でも隣り合う = 面の向きが壊れていれば継ぎ目の段差で分かる
void EditorApp::DrawProbePreview()
{
    if (!showProbePreview_) {
        return;
    }
    if (!ImGui::Begin(Tr(StrId::Probe_Preview), &showProbePreview_)) {
        ImGui::End();
        return;
    }
    // M56f: 束を焼いてあるならそちらを出す (「ここでベイク」の 1 個はシーンのプローブとは
    // 別物なので、どちらを見ているかを probePreviewAdHoc_ で分けている)
    const int setCount = static_cast<int>(probeSet_.probes.size());
    const bool showSet = !probePreviewAdHoc_ && setCount > 0;
    if (showSet && probePreviewIndex_ >= setCount) {
        probePreviewIndex_ = setCount - 1;
    }
    if (showSet && probePreviewIndex_ < 0) {
        probePreviewIndex_ = 0;
    }
    const BakedProbe& shown = showSet ? probeSet_.probes[static_cast<size_t>(probePreviewIndex_)]
                                      : probePreview_;
    if (!shown.valid) {
        ImGui::TextUnformatted(Tr(StrId::Probe_NotBaked));
        ImGui::End();
        return;
    }
    if (showSet) {
        ImGui::Text(Tr(StrId::Probe_SetCount), setCount);
        if (setCount > 1) {
            ImGui::SliderInt(Tr(StrId::Probe_PreviewIndex), &probePreviewIndex_, 0, setCount - 1);
        }
    }
    ImGui::Text(Tr(StrId::Probe_Position), shown.position.x, shown.position.y, shown.position.z);
    ImGui::Text(Tr(StrId::Probe_BakeMs), probeBaker_.LastBakeCpuMs());
    ImGui::TextUnformatted(Tr(StrId::Probe_HdrNote));
    static const int kCell[3][4] = {
        { -1, 2, -1, -1 }, // +Y
        { 1, 4, 0, 5 },    // -X +Z +X -Z (水平に一周するパノラマ)
        { -1, 3, -1, -1 }, // -Y
    };
    const float side = 88.0f;
    const ImVec2 base = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(side * 4.0f, side * 3.0f)); // 先に領域を確保 (スクロール量が正しく出る)
    for (int cy = 0; cy < 3; ++cy) {
        for (int cx = 0; cx < 4; ++cx) {
            const int f = kCell[cy][cx];
            if (f < 0 || !shown.faceSrv[f]) {
                continue;
            }
            ImGui::SetCursorScreenPos(
                ImVec2(base.x + static_cast<float>(cx) * side, base.y + static_cast<float>(cy) * side));
            ImGui::Image(reinterpret_cast<ImTextureID>(shown.faceSrv[f].Get()),
                         ImVec2(side, side));
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(base.x, base.y + side * 3.0f));
    ImGui::End();
}

// ---- ミニシーン編集モード (M48k) ----

void EditorApp::OpenActorEdit(EngineContext& ctx, const std::wstring& path)
{
    if (playMode_.State() != PlayState::Editing) {
        toasts_.Notify(LogLevel::Warn, "アセットを編集するには再生を停止してください");
        return;
    }
    if (actorEdit_) {
        CloseActorEdit(ctx); // 別アセットへ乗り換え (編集モードの入れ子は v1 非対応)
    }
    const uint64_t hash = ctx.prefabs->LoadFromFile(path); // 未登録なら登録 (冪等)
    const PrefabAsset* asset = (hash != 0) ? ctx.prefabs->Get(hash) : nullptr;
    if (asset == nullptr) {
        toasts_.Notify(LogLevel::Error,
                       "アセットを開けませんでした: "
                           + WideToUtf8(std::filesystem::path(path).filename().wstring()));
        return;
    }

    auto edit = std::make_unique<ActorEdit>();
    edit->path = path;
    edit->name = asset->name;
    edit->actorFormat = asset->actorFormat;
    // MakeEditDocument が nextFileId を max(localId)+1 にする — 編集中に足した
    // エンティティが既存 localId と衝突すると、配置済みインスタンスの PrefabLink が壊れる
    if (!SceneSerializer::LoadFromJson(edit->scene, Prefab::MakeEditDocument(*asset))) {
        toasts_.Notify(LogLevel::Error, "アセットの展開に失敗しました");
        return;
    }
    edit->scene.GetWorld().ApplyStructuralChanges();

    // 外側の編集状態を退避して、アセット用の空の Undo/Selection に差し替える
    edit->outerSelection = std::move(selection_);
    edit->outerUndo = std::move(undo_);
    edit->outerSavedSerial = savedStateSerial_;
    selection_ = Selection{};
    undo_ = UndoStack{};
    undo_.SetPrefabLibrary(ctx.prefabs); // 入れ子インスタンスの override 記録 (M48e)
    savedStateSerial_ = undo_.StateSerial(); // 開いた直後 = clean

    actorEdit_ = std::move(edit);
    MYE_LOG_INFO("[actor] editing '%s' (%s)", actorEdit_->name.c_str(),
                 WideToUtf8(actorEdit_->path).c_str());
    toasts_.Notify(LogLevel::Info, "アセットを編集中: " + actorEdit_->name);
}

void EditorApp::SaveActorEdit(EngineContext& ctx)
{
    if (!actorEdit_) {
        return;
    }
    actorEdit_->scene.GetWorld().ApplyStructuralChanges();
    if (Prefab::SaveEdited(actorEdit_->scene, *ctx.prefabs, actorEdit_->path, actorEdit_->name,
                           actorEdit_->actorFormat)) {
        savedStateSerial_ = undo_.StateSerial(); // 現在の状態が保存済み基準になる
        // 配置済みインスタンスへの伝播は ReloadHub (ファイル監視) の既存経路が拾う
        NoteFileSaved(actorEdit_->path); // M66i: バッジと Changes の即時反映 + AI Change Tracking の保存の知らせ
        toasts_.Notify(LogLevel::Info, "アセットを保存しました: " + actorEdit_->name);
        NotifyUnknownKept(toasts_, actorEdit_->scene); // M70a
    } else {
        toasts_.Notify(LogLevel::Error, "アセットを保存できませんでした");
    }
}

void EditorApp::NoteFileSaved(const std::wstring& absPath)
{
    scm_.HintSaved(absPath);
    ownSave_.Note(absPath);
    // 追跡が接続中のときだけ中で動く (無効・非対話起動・切断中は何もしない)
    changeTracking_.NoteSaved(absPath);
}

void EditorApp::CloseActorEdit(EngineContext& ctx)
{
    (void)ctx;
    if (!actorEdit_) {
        return;
    }
    // 未保存分はここで捨てる (保存はツールバーの保存ボタン / Ctrl+S。
    // dirty なら呼び出し側が確認モーダルを通している)
    selection_ = std::move(actorEdit_->outerSelection);
    undo_ = std::move(actorEdit_->outerUndo);
    savedStateSerial_ = actorEdit_->outerSavedSerial;
    const std::string name = actorEdit_->name;
    actorEdit_.reset();
    MYE_LOG_INFO("[actor] closed '%s' - back to the scene", name.c_str());
}

void EditorApp::OnImGui(EngineContext& ctx)
{
    // ---- Source Control (M66b) ----
    // **どのウィンドウ描画よりも先**に drain する。応答はコールバックでモデルを
    // 差し替えるので、描画の途中で入れ替わると同一フレーム内で一覧の件数が変わる
    scm_.Poll();
    changeTracking_.Poll();
    if (scm_.TakeHeadMoved()) {
        // 外部 (ターミナル) の checkout / pull。v1 は知らせるだけ (spec §3「後回し」)
        toasts_.Notify(LogLevel::Warn, Tr(StrId::Scm_HeadMoved));
    }
    // ---- 背景 fetch の結果 (M66f) ----
    // ★窓を開いていない人にも「取り込むものがある」を伝える唯一の場所。
    //   帯 (窓の中) だけだと、Source Control を閉じている間は永久に気付けない
    if (scm_.TakeRemoteChanged()) {
        const RemoteState& remote = scm_.Remote();
        if (remote.behind > 0) {
            char buf[192];
            snprintf(buf, sizeof(buf), Tr(StrId::Scm_BehindBanner), remote.behind,
                     remote.upstream.c_str());
            toasts_.Notify(LogLevel::Info, buf);
        }
    }
    {
        std::string fetchCode;
        std::string fetchDetail;
        if (scm_.TakeFetchError(fetchCode, fetchDetail)) {
            // ★同じ code が続く間サービス側が 1 回しか通知しないので、ここでも
            //   重複排除は要らない (ToastCenter の同文まとめに任せない = 理由が読める)
            char buf[224];
            snprintf(buf, sizeof(buf), Tr(StrId::Scm_FetchFailed), fetchCode.c_str());
            toasts_.Notify(LogLevel::Warn, buf);
        }
    }

    // ---- ミニシーン編集モード (M48k) ----
    // 全ウィンドウの描画の間だけ `ctx.scene` をアセットのミニシーンへ差し替える。
    // Hierarchy / Inspector / SceneView / AssetBrowser の配置は ctx.scene 駆動なので、
    // これだけで丸ごと「アセットを編集する側」に回る。
    // ★差し替えるのは**この関数の中だけ**: ScriptHost / ManagedHost / ReloadHub が Init 時に
    //   捕まえた Scene* と、EngineLoop がローカルに持つ Scene には触れないので tick 経路は無傷
    Scene* const mainScene = ctx.scene;
    if (actorEdit_) {
        ctx.scene = &actorEdit_->scene;
    }
    // アセットファイル操作エントリの実行に使う (M51i)。毎フレーム設定で常に最新を保証
    undo_.SetFileOpContext(&ctx);

    // ---- タイムトラベルのリング (M52e) ----
    // Play 中だけ回す (編集中は sim が進まないので撮っても意味が無く、
    // ミニシーン編集中は Play 自体が禁止されている)。
    // Stop で SetEnabled(false) → リングごと破棄 = Play セッションを跨いで持ち越さない。
    // ★スクラブ中は EngineLoop が tick を止めているので、再生/ステップの再開要求は
    //   ここ (フレーム側) で拾って明示的にスクラブを抜ける = そこから分岐する
    if (ctx.timeTravel != nullptr) {
        ctx.timeTravel->SetEnabled(playMode_.InPlayMode());
        // M73a: Pause = Hold / Resume = EndScrub / Step = RequestStep の規則は
        // PlayModeController に 1 本化してある。以下は Controller を通らない経路の安全網
        playMode_.BindTimeTravel(ctx.timeTravel);
        const PlayState playState = playMode_.State();
        // ★見るのは「今 Playing か」ではなく **Paused → Playing の遷移**。
        //   スクラブは必ずポーズを伴うので、状態だけで判定すると --autoplay のように
        //   最初から Playing のままの経路でシーク要求が即座に取り消される
        if (ctx.timeTravel->Scrubbing()
            && ((playState == PlayState::Playing && prevPlayState_ != PlayState::Playing)
                || playMode_.StepPending())) {
            ctx.timeTravel->EndScrub();
        }
        // ★ポーズ中は必ずホールド (M73a)。Play 直後の Begin 待ち 1 フレームで Pause を押すと
        //   Hold が no-op で抜けるので、リングが起きた次のフレームでここが拾う。
        //   ステップ待ち (StepPending) の間は予算で走らせるので触らない
        if (ctx.timeTravel->Enabled() && playState == PlayState::Paused
            && !playMode_.StepPending() && !ctx.timeTravel->Scrubbing()) {
            ctx.timeTravel->Hold();
        }
        prevPlayState_ = playState;
    }

    // レイアウトロードは **どの ImGui::Begin よりも前** に実行する — LoadIniSettingsFromDisk が
    // 既存ウィンドウの DockId を差し替え、同フレームの Begin で新ドックに再バインドされる
    layouts_.ApplyPendingLoad();

    // エクスプローラー D&D の消費はグリッド描画 (assetBrowser_) より先に行い、
    // インポートしたファイルが同フレームで表示されるようにする
    ProcessPendingFileDrops(ctx);

    // サイドバー (メニュー → ツールバー → ステータスバー) が WorkArea を先に確保し、
    // 残りに DockSpace を敷く — この順序を同一フレーム内で守ること (逆順だと 1 フレームちらつく)
    DrawMainMenuBar(ctx);
    ActorEditBar editBar;
    if (actorEdit_) {
        editBar.name = actorEdit_->name.c_str();
        editBar.dirty = IsSceneDirty(); // 入替済みなので「今開いている文書」の dirty
    }
    if (toolbar_.OnImGui(ctx, playMode_, selection_, undo_, sceneView_, layouts_, &editBar)) {
        rebuildDockLayout_ = true; // レイアウトの「リセット (既定)」
    }
    if (editBar.saveRequested) {
        SaveActorEdit(ctx);
    }
    // ★exitRequested はここでは処理しない — clean 時の RequestGuardedAction は即時実行で、
    //   CloseActorEdit が actorEdit_->scene (World) をその場で破棄する。ctx.scene は
    //   ミニシーンに差し替え中なので、フレーム残りのウィンドウ描画が破棄済み World を触って
    //   落ちる (M51a のクエリキャッシュ挿入で顕在化した M48k 由来の use-after-free)。
    //   処理は本シーンへ戻した後 (下の ctx.scene = mainScene 直後) で行う
    statusBar_.OnImGui(ctx, projectName_, scenePath_, IsSceneDirty(), playMode_.State(),
                       &console_.open);

    const ImGuiID dockspaceId =
        ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_None);
    if (rebuildDockLayout_) {
        SetupDockLayout(dockspaceId);
        rebuildDockLayout_ = false;
    }
    // トーストは中央ドック (Scene / Game) の右下へ積む。中央ノードが無い (全部を別ノードへ
    // 寄せた) レイアウトでは作業領域の右下へ戻す
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        toastAnchorRight_ = viewport->WorkPos.x + viewport->WorkSize.x;
        toastAnchorBottom_ = viewport->WorkPos.y + viewport->WorkSize.y;
        if (const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(dockspaceId)) {
            toastAnchorRight_ = central->Pos.x + central->Size.x;
            toastAnchorBottom_ = central->Pos.y + central->Size.y;
        }
    }
    ImGuizmo::BeginFrame(); // ImGui NewFrame 後・ギズモ使用前に 1 回

    {
        // AI の変更の強調 (M104m): 開いている文書を伝え、取り直しのあとに子孫の集計を 1 回だけ作る。World は読むだけ
        SceneChangeOverlay& overlay = changeTracking_.Overlay();
        overlay.SetDocumentPath(actorEdit_ ? actorEdit_->path : scenePath_);
        if (overlay.NeedsAncestorRebuild() && ctx.scene != nullptr) {
            overlay.RebuildAncestors(*ctx.scene);
        }
        hierarchy_.SetChangeOverlay(&overlay);
        inspector_.SetChangeOverlay(&overlay);
        sceneView_.SetChangeOverlay(&overlay);
    }
    hierarchy_.OnImGui(ctx, selection_, undo_);
    inspector_.OnImGui(ctx, selection_, undo_, preview_, playMode_.InPlayMode());
    console_.OnImGui();
    {
        std::wstring file;
        int line = 0;
        if (console_.TakeOpenSourceRequest(file, line)) {
            OpenScriptInIde(ctx, settings_.externalEditorCmd, vsLauncher_, file, line);
        }
    }
    // M94l: タイルパレット窓が Scene View の 2D モードで塗る。Play 中・2D モードの状態は Scene View より先に渡す
    tilePalette_.SetInPlayMode(playMode_.InPlayMode());
    tilePalette_.SetSceneMode2d(sceneView_.mode2d);
    sceneView_.SetTilePalette(&tilePalette_);
    sceneView_.OnImGui(ctx, selection_, undo_, settings_);
    gameView_.OnImGui(ctx, selection_);
    {
        // M109f: ルック窓。試しは Game ビューにだけ渡す (窓を閉じている間・アクタ編集中は渡さない = 描かない)
        LookWindowEnv lookEnv;
        lookEnv.ctx = &ctx;
        lookEnv.undo = &undo_;
        lookEnv.selection = &selection_;
        lookEnv.preview = &preview_;
        lookEnv.toasts = &toasts_;
        lookEnv.scenePath = scenePath_;
        lookEnv.playing = playMode_.InPlayMode();
        lookEnv.actorEdit = actorEdit_ != nullptr;
        lookEnv.gameViewOpen = gameView_.open;
        lookEnv.openGameView = [this]() { gameView_.open = true; };
        lookEnv.saveScene = [this, &ctx]() { SaveCurrentScene(ctx); };
        lookEnv.openInEditor = [this, &ctx](const std::wstring& path) {
            OpenScriptInIde(ctx, settings_.externalEditorCmd, vsLauncher_, path, 1);
        };
        lookEnv.settings = &settings_;
        lookWindow_.Update(lookEnv);
        lookWindow_.OnImGui(lookEnv);
        const bool lookLive = !lookEnv.actorEdit; // アクタ編集中は ctx.scene が別物 (ルック対象カメラが指せない)
        const bool lookTrialShown = lookWindow_.open && lookLive;
        gameView_.SetLook(lookTrialShown ? lookWindow_.Session().RenderOverride() : nullptr,
                          lookTrialShown && lookWindow_.CompareOn());
        // Scene ビューの「ルックを表示」: 窓を開いていて試しがあれば試し、そうでなければ適用中
        sceneView_.SetLook((settings_.lookInSceneView && lookLive) ? lookWindow_.Session().SceneOverride(lookWindow_.open)
                                                                   : nullptr);
    }
    particleSettings_.OnImGui(ctx, settings_);
    profiler_.OnImGui(ctx, settings_, toasts_, selection_);
    // M94i: カメラの揺れを切る個人設定は窓の開閉に関係なく毎フレーム写す (描画だけに効く)
    ctx.feelMuteCamera = settings_.feelMuteCamera;
    {
        // 留めた欄は文書ごと (Inspector の「手触りモニタに追加」→ 個人設定)。足したら窓を開いて見せる
        const std::string feelSceneKey = WideToUtf8(actorEdit_ ? actorEdit_->path : scenePath_);
        FeelPinRequest pinRequest;
        if (inspector_.TakePendingFeelPin(pinRequest)) {
            AddFeelPin(settings_, feelSceneKey, pinRequest);
            feelMonitor_.open = true;
        }
        feelMonitor_.OnImGui(ctx, settings_, selection_, undo_, feelSceneKey);
    }
    {
        // スクリプトの欄の Shift+クリック (Inspector / 手触りモニタ): 宣言の行をソースから探して外部エディタで開く。
        // 同じフレームに 2 つ来たら手触りモニタ側は次のフレームに回る (依頼は窓が持ったまま)
        ScriptFieldSourceRequest request;
        if (inspector_.TakePendingOpenFieldSource(request) || feelMonitor_.TakePendingOpenFieldSource(request)) {
            const std::wstring dir = request.lang == ScriptLang::Cpp ? CppScriptsDir(ctx) : CSharpScriptsDir(ctx);
            const ScriptSourceLocation loc = LocateScriptField(dir, request.lang, request.component, request.field);
            if (loc.path.empty()) {
                MYE_LOG_WARN("[script] declaration of %s.%s not found under %s", request.component.c_str(),
                             request.field.c_str(), WideToUtf8(dir).c_str());
                const std::string message = std::string(Tr(StrId::Insp_FieldSourceMissing)) + " " + request.component
                    + "." + request.field;
                toasts_.Notify(LogLevel::Warn, message.c_str());
            } else {
                if (!loc.fieldFound) {
                    // 基底の型で宣言しているなど。型の行を開けば辿れる
                    MYE_LOG_INFO("[script] field %s not declared directly in %s; opening the type", request.field.c_str(),
                                 request.component.c_str());
                }
                OpenScriptInIde(ctx, settings_.externalEditorCmd, vsLauncher_, loc.path, loc.line);
            }
        }
    }
    performanceCompare_.OnImGui();
    timeline_.OnImGui(ctx, playMode_);
    net_.OnImGui(ctx);
    {
        // M107d: 窓を閉じていても CLI の完了と Server.exe の監視は進める (Pump)
        GameLiftWindowEnv gameLiftEnv;
        gameLiftEnv.projectRoot = ctx.projectRoot;
        gameLiftEnv.exeDir = GetExecutableDir();
        gameLift_.Pump(gameLiftEnv);
        gameLift_.OnImGui(gameLiftEnv);
    }
    {
        // M66b/M66c (状態は scm_、窓は描くだけ)。
        // ★窓に渡すのは「今 dirty か」と「保存する手段」だけ。EngineContext を
        //   渡すと、ソース管理の窓からシーンを開き直すような越境が書けてしまう
        SourceControlHost scmHost;
        scmHost.requestAction = [this](nlohmann::json args) { gitTx_.RequestAction(std::move(args)); };
        scmHost.requestDiff = [this](const std::string& path) {
            scm_.RequestDiff(path, false);
            sourceControl_.diffOpen = true;
        };
        scmHost.openExternalUrl = [](const std::string& url) {
            if (url.starts_with("https://github.com/")) {
                ShellExecuteW(nullptr, L"open", Utf8ToWide(url).c_str(), nullptr, nullptr,
                              SW_SHOWNORMAL);
            }
        };
        scmHost.sceneDirty = IsSceneDirty();
        // M66d: working tree を書き換えるボタン (破棄) のゲート。窓は判定に使うだけで
        // 表そのものは持たない (2 箇所に条件を書くと必ず食い違う)
        scmHost.writeBlockers = ComputeBlockers(BuildGateInputs(ctx));
        assetBrowser_.drawGitMenu = [this, scmHost](const std::wstring& path, bool folder) {
            const auto rel = std::filesystem::path(path).lexically_relative(
                std::filesystem::path(Utf8ToWide(scm_.Toplevel())));
            const auto utf8 = WideToUtf8(rel.generic_wstring());
            if (ImGui::BeginMenu("Git")) {
                DrawScmFileMenu(scm_, scmHost, {utf8}, folder);
                ImGui::EndMenu();
            }
        };
        scmHost.requestRevert = [this](std::vector<std::string> paths, int untracked) {
            (void)untracked;
            gitTx_.RequestAction({{"action", "discard"}, {"paths", paths}});
        };
        // M66f: 背景 fetch の設定は EditorSettings (個人設定) 側にあり、窓は
        // 預かって編集するだけ。保存と hello の再送はここで一括して行う
        scmHost.autoFetch = settings_.scmAutoFetch;
        scmHost.fetchIntervalMin = settings_.scmFetchIntervalMin;
        scmHost.applyFetchSettings = [this](bool autoFetch, int intervalMin) {
            settings_.scmAutoFetch = autoFetch;
            settings_.scmFetchIntervalMin = intervalMin;
            settings_.Save();
            scm_.ApplyFetchSettings(autoFetch, intervalMin);
        };
        scmHost.requestPull = [this]() {
            // M66f: pull も checkout と同じトランザクション経由
            // (working tree が入れ替わる = ゲートと段階 A/B/C が要る)
            gitTx_.RequestPull();
        };
        // M66g: 競合の後始末。**中止も完了もトランザクション経由** (working tree が
        // 入れ替わる)。予測に使う集合はセッションが持っている競合一覧から作る
        scmHost.requestMergeAbort = [this]() {
            gitTx_.RequestMergeAbort(scm_.ConflictChangeSet());
        };
        scmHost.requestMergeContinue = [this]() {
            gitTx_.RequestMergeContinue(scm_.ConflictChangeSet());
        };
        scmHost.openMergeTool = [this, &ctx]() {
            // ★エディタからは待たない (mergetool は対話的)。別コンソールで走らせ、
            //   結果はファイル監視 -> status -> 競合一覧の取り直しで入ってくる。
            //   `/k` にしているのは「mergetool が設定されていません」の案内を
            //   読ませるため (`/c` だと窓が一瞬で閉じて何も残らない)
            const std::wstring args =
                L"/k cd /d \"" + ctx.projectRoot + L"\" && git mergetool";
            const HINSTANCE r = ShellExecuteW(nullptr, L"open", L"cmd.exe", args.c_str(), nullptr,
                                              SW_SHOWNORMAL);
            if (reinterpret_cast<INT_PTR>(r) <= 32) {
                MYE_LOG_ERROR("[collab] could not start git mergetool (%lld)",
                              static_cast<long long>(reinterpret_cast<INT_PTR>(r)));
                toasts_.Notify(LogLevel::Error, Tr(StrId::Scm_MergeToolFailed));
                return;
            }
            MYE_LOG_INFO("[collab] launched git mergetool in a console");
            toasts_.Notify(LogLevel::Info, Tr(StrId::Scm_MergeToolOpened));
        };
        scmHost.requestCheckout = [this](std::string target) {
            // M66e: 切替も破棄と同じトランザクション経由。窓は名前を渡すだけで、
            // 事前判定 (diff_names) → 確認 → checkout → 後処理は GitTransaction が持つ
            gitTx_.RequestCheckout(std::move(target));
        };
        // M66h: 推奨 .gitignore。**窓はファイルを読めない** (Windows.h も fstream も
        // 持ち込まない方針) ので、読みも書きもここで閉じる。読みは設定ポップアップを
        // 描いている間だけ呼ばれる契約 = 毎フレームの file open にはならない
        scmHost.gitignoreMissing = [&ctx]() -> std::vector<std::string> {
            return MissingGitignoreLines(ReadWholeTextFile(ctx.projectRoot + L"\\.gitignore"));
        };
        scmHost.applyGitignore = [this, &ctx]() {
            const std::wstring path = ctx.projectRoot + L"\\.gitignore";
            const std::string existing = ReadWholeTextFile(path);
            const int missing = static_cast<int>(MissingGitignoreLines(existing).size());
            if (missing == 0) {
                return;
            }
            // 追記本文の組み立ては純関数側 (ProjectTemplates)。ここは読み書きだけを持つ
            const std::string text = GitignoreWithRecommended(existing);
            std::ofstream f(std::filesystem::path(path), std::ios::binary);
            if (!f) {
                MYE_LOG_ERROR("[collab] cannot write %s", WideToUtf8(path).c_str());
                toasts_.Notify(LogLevel::Error, Tr(StrId::Scm_GitignoreFailed));
                return;
            }
            f.write(text.data(), static_cast<std::streamsize>(text.size()));
            f.close();
            NoteFileSaved(path);
            MYE_LOG_INFO("[collab] appended %d line(s) to %s", missing,
                         WideToUtf8(path).c_str());
            char buf[128];
            snprintf(buf, sizeof(buf), Tr(StrId::Scm_GitignoreDone), missing);
            toasts_.Notify(LogLevel::Info, buf);
            // 一覧はファイル監視 → status で入ってくるが、.gitignore を書いた直後は
            // 「今まで未追跡で出ていた行が消える」= 目に見える変化なので待たせない
            scm_.RequestStatus();
        };
        scmHost.saveDocument = [this, &ctx]() -> std::wstring {
            const std::wstring path = actorEdit_ ? actorEdit_->path : scenePath_;
            SaveCurrentScene(ctx);
            // 保存に失敗すると dirty のまま (失敗のトーストは SaveCurrentScene が出す)。
            // 空を返す = 呼び出し側は stage も commit もしない
            return IsSceneDirty() ? std::wstring() : path;
        };
        sourceControl_.OnImGui(scm_, scmHost);
    }
    {
        // M104k: AI Changes 窓。設定の切り替えは保存して Start し直す (無効にしてもサービスは止めず、接続を閉じるだけ)
        AiChangesHost host;
        host.allowTracking = allowChangeTracking;
        host.enabled = settings_.changeTrackingEnabled;
        host.projectRoot = ctx.projectRoot;
        host.externalChangePending = ctx.reloadHub->HasPendingScene();
        host.setEnabled = [this, &ctx](bool enabled) {
            settings_.changeTrackingEnabled = enabled;
            settings_.Save();
            changeTracking_.Start(GetExecutableDir(), ctx.projectRoot, allowChangeTracking && enabled);
        };
        host.openFile = [this, &ctx](const std::wstring& absPath, int line) {
            OpenScriptInIde(ctx, settings_.externalEditorCmd, vsLauncher_, absPath, line);
        };
        host.selectEntity = [this, &ctx](uint64_t fileId) {
            return ctx.scene != nullptr && SelectEntityByFileId(*ctx.scene, selection_, fileId);
        };
        host.showInExplorer = [](const std::wstring& absPath) {
            const std::wstring args = L"/select,\"" + absPath + L"\"";
            ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
        };
        // 復元のプレビュー (M104p): 判定のための読み取りだけ。ゲートは Source Control の書き込みと同じ入力を使う
        host.gateInputs = [this, &ctx]() { return BuildGateInputs(ctx); };
        host.editedDocuments = [this, &ctx]() {
            EditedDocuments docs;
            // 今開いている文書 (ミニシーン編集中はそのアセット)。SceneDirty はこのファイルを書き換えるときだけ止める
            docs.openScene = RelativeToProject(ctx.projectRoot, actorEdit_ ? actorEdit_->path : scenePath_);
            docs.actor.known = true;
            if (actorEdit_) {
                docs.actor.paths.push_back(RelativeToProject(ctx.projectRoot, actorEdit_->path));
            }
            // 他の窓 (Animation / Animator / Audio Mixer / Behavior Tree / Project Settings / Sprite / Tile Palette) は、
            // 編集中の文書のパスを外へ出していない。known = false のまま = その窓の未保存が立っていれば、対象に関係なく止める (安全側)
            return docs;
        };
        // 起動時に見つけた回復待ちのジャーナル (進行中の復元は窓が RestoreRunner から直接見る)
        host.restoreJournalPending = [this]() { return changeTracking_.Restore().RecoveryPending(); };
        host.openRestoreRecovery = [this]() { restoreRun_.OpenRecovery(); };
        host.openRestoreHistory = [this]() { restoreRun_.OpenHistory(changeTracking_); };
        // ライブのシーンの復元 (M104q)。ミニシーン編集中は ctx.scene が差し替わっているので、ゲートが止める
        host.sceneRestoreEnv = [this, &ctx]() {
            SceneRestoreEnv env;
            env.scene = ctx.scene;
            env.undo = &undo_;
            env.selection = &selection_;
            env.managed = ctx.managedHost;
            return env;
        };
        host.openSceneRestore = [this, &host](SceneRestoreScope scope, const TrackSceneChange& anchor) {
            sceneRestore_.Open(changeTracking_, host, scope, anchor);
        };
        // Before / After の 3D 比較 (M104s)。C# の判定とアセットのパス解決は読み取りだけ (インスタンスも .meta も作らない)
        host.openScenePreview = [this, &ctx](ScenePreviewOpenArgs args) {
            ManagedHost* managed = ctx.managedHost;
            args.isManaged = [managed](const std::string& componentName) {
                if (managed == nullptr) {
                    return false;
                }
                const ComponentTypeId type = ComponentRegistry::Get().FindByName(componentName);
                return type != kInvalidComponentType && managed->IsManagedComponent(type);
            };
            AssetDatabase* assetDb = ctx.assetDb;
            const std::wstring projectRoot = ctx.projectRoot;
            args.assetPath = [assetDb, projectRoot](uint64_t guid) {
                return assetDb != nullptr ? RelativeToProject(projectRoot, assetDb->PathForGuid(guid)) : std::string();
            };
            return scenePreview_.Open(changeTracking_, std::move(args));
        };
        host.stagedState = [this](const std::string& rel) {
            // Source Control の status モデルの読み取りだけ (git を起動しない・Index に触れない)。使えなければ「分からない」
            if (scm_.State() != Unavailable::None || !scm_.Model().valid) {
                return StagedState::Unknown;
            }
            const PairedEntry* entry = scm_.Model().FindEntry(PrimaryPathFor(rel));
            const bool staged = entry != nullptr && entry->indexState != ChangeState::None && entry->indexState != ChangeState::Untracked;
            return staged ? StagedState::Staged : StagedState::NotStaged;
        };
        aiChanges_.OnImGui(changeTracking_, host);
        BrowserWindowHost browserHost;
        browserHost.pickExe = [&ctx]() { return PickBrowserExe(ctx.window->Hwnd()); };
        browser_.OnImGui(browserHost);
        // M106d: Pump は窓が閉じていてもタブが隠れていても毎フレーム呼ぶ (呼ばないと出力キューが満杯になり子が止まる)
        TerminalWindowHost terminalHost;
        terminalHost.projectRoot = WideToUtf8(ctx.projectRoot);
        terminal_.Pump();
        terminal_.OnImGui(terminalHost);
        restoreRun_.OnImGui(changeTracking_, host);
        sceneRestore_.OnImGui(changeTracking_, host);
        scenePreview_.OnImGui(changeTracking_);
    }
    if (sourceControl_.TakeAdoptCanonicalRoot()) {
        const bool adopted = scm_.AdoptCanonicalRoot();
        toasts_.Notify(adopted ? LogLevel::Info : LogLevel::Error,
                       Tr(adopted ? StrId::Scm_AdoptDone : StrId::Scm_AdoptFailed));
    }
    if (const std::string target = sourceControl_.TakePushed(); !target.empty()) {
        // ★ログにも残す (トーストは 4 秒で消える)。「本当に送れたのか」を
        //   後から確かめる手段がここしか無い
        MYE_LOG_INFO("[collab] pushed to %s", target.c_str());
        char buf[160];
        snprintf(buf, sizeof(buf), Tr(StrId::Scm_PushDone), target.c_str());
        toasts_.Notify(LogLevel::Info, buf);
    }
    if (const std::string branch = sourceControl_.TakeCreatedBranch(); !branch.empty()) {
        // ★ログにも残す (トーストは 4 秒で消える)。一覧は取り直しているが、
        //   スクロールの外に出た新しい行は目に入らない
        MYE_LOG_INFO("[collab] created branch %s", branch.c_str());
        char buf[128];
        snprintf(buf, sizeof(buf), Tr(StrId::Scm_BranchCreated), branch.c_str());
        toasts_.Notify(LogLevel::Info, buf);
    }
    if (scm_.TakeMergeWarning()) {
        // 決定 13: 起動時の残骸検査。窓のヘッダにも帯が出るが、窓を開いていない
        // 人にも「なぜ書き込み系が全部押せないのか」が伝わる必要がある
        MYE_LOG_WARN("[collab] the repository is in the middle of a merge or rebase");
        toasts_.Notify(LogLevel::Warn, Tr(StrId::Scm_MergeLeftover));
    }
    if (const std::string sha = scm_.TakeLastCommit(); !sha.empty()) {
        // ★ログにも残す — トーストは 4 秒で消えるので、後から「本当にコミット
        //   できたのか」を確かめる手段が無くなる (SourceControlSession が INFO で出す)
        char buf[128];
        snprintf(buf, sizeof(buf), Tr(StrId::Scm_CommitDone), sha.substr(0, 7).c_str());
        toasts_.Notify(LogLevel::Info, buf);
    }
    DrawProbePreview();
    // scm_ は Git バッジの引き先 (M66i)。裸起動でも Unavailable のまま no-op になる
    assetBrowser_.OnImGui(ctx, selection_, undo_, preview_, &scm_);
    if (const std::wstring script = assetBrowser_.TakePendingOpenScript(); !script.empty()) {
        OpenScriptInIde(ctx, settings_.externalEditorCmd, vsLauncher_, script, 1);
    }
    vsLauncher_.Poll(); // 新しく起動した VS の読み込みが落ち着いたら、待たせていたファイルを開く
    // [Rebuild Scripts] (M66e)。**窓ではなくここで起動してハンドルを持つ** —
    // 走っている間 GateBlocker::ScriptBuildRunning を立て続けるため
    if (assetBrowser_.TakeRebuildScriptsRequest() && scriptBuildProc_ == nullptr) {
        scriptBuildProc_ = StartGameLogicBuild(ctx, scriptBuildLog_);
        if (scriptBuildProc_ == nullptr) {
            toasts_.Notify(LogLevel::Error, Tr(StrId::Scm_ScriptBuildFailed));
        }
    }
    PollScriptBuild();
    PollCollabBuild();
    // AssetBrowser で .scene.json がダブルクリックされたら未保存変更ガード経由で開く
    if (std::wstring p = assetBrowser_.TakePendingOpenScene(); !p.empty()) {
        pendingOpenScenePath_ = std::move(p);
        RequestGuardedAction(ctx, PendingAction::OpenSceneAsset);
    }
    // 構成アセットのダブルクリック → ミニシーン編集モード (M48k)
    if (std::wstring p = assetBrowser_.TakePendingOpenActor(); !p.empty()) {
        OpenActorEdit(ctx, p);
        // ★編集中に別 actor へ乗り換えた場合、OpenActorEdit 冒頭の CloseActorEdit が
        //   直前まで ctx.scene が指していた旧ミニシーンの World を破棄している。
        //   残りのフレームが dangling を触らないよう、今の文書 (新ミニシーン、開けなければ
        //   本シーン) へ即座に張り替える (exitRequested の UAF fix e7a584f と同族)
        ctx.scene = actorEdit_ ? &actorEdit_->scene : mainScene;
    }
    animation_.OnImGui(ctx, selection_, undo_);
    animatorController_.OnImGui(ctx, selection_, undo_); // M93f: 文書 Undo
    animPreview_.OnImGui(ctx, selection_, undo_);
    search_.OnImGui(ctx, selection_);
    projectSettings_.OnImGui(ctx, settings_, shortcuts_);
    buildSettings_.OnImGui(ctx);
    // --package (M51j): CLI パッケージが完了したら結果を出して終了する (CI/検証用)
    if (!packageDir.empty() && buildSettings_.PipelineFinished()) {
        const bool ok = buildSettings_.PipelineSucceeded();
        MYE_LOG_INFO("[build] CLI package result: %s", ok ? "PASS" : "FAIL");
        packageExitCode = ok ? 0 : 1; // M52b: CI が終了コードで判定できるようにする
        packageDir.clear(); // 多重報告を防ぐ
        ctx.requestExit = true;
    }
    // 書き出し先は AssetBrowser の表示中フォルダ (未初期化なら窓側が <assets>\audio に落とす)
    soundGen_.OnImGui(ctx, assetBrowser_.CurrentDir());
    // Asset Browser で .mixer.json がダブルクリックされたら Audio Mixer を開く (M45d)
    if (assetBrowser_.TakeOpenMixerRequest()) {
        audioMixer_.FocusOnActive();
    }
    audioMixer_.OnImGui(ctx, undo_); // M93f: 文書 Undo
    // Asset Browser で .bt.json がダブルクリックされたら BT 窓で開く (M85h)
    if (std::wstring p = assetBrowser_.TakePendingOpenBehaviorTree(); !p.empty()) {
        behaviorTree_.OpenAsset(p);
    }
    behaviorTree_.OnImGui(ctx, selection_);
    // Asset Browser のダブルクリックと Inspector の [Open Sprite Editor] で、テクスチャをスプライトエディタ窓で開く (M94e)
    if (std::wstring p = assetBrowser_.TakePendingOpenSpriteEditor(); !p.empty()) {
        spriteEditor_.OpenTexture(p);
    }
    if (std::wstring p = inspector_.TakePendingOpenSpriteEditor(); !p.empty()) {
        spriteEditor_.OpenTexture(p);
    }
    spriteEditor_.OnImGui(ctx);
    // Inspector の [Open Tile Palette] で、その Tilemap エンティティを対象に窓を開く (M94l)
    if (const uint64_t fid = inspector_.TakePendingOpenTilePalette(); fid != 0) {
        tilePalette_.OpenForEntity(ctx, fid);
    }
    tilePalette_.OnImGui(ctx, selection_);

    // ピッキング自動テスト (--pick-test): 指定フレームでビュー中心を選択できるか検証
    if (pickTestFrame >= 0 && static_cast<int64_t>(ctx.frameIndex) == pickTestFrame) {
        if (sceneView_.PickAtCenter(ctx, selection_)) {
            GameObject g = ctx.scene->FindByFileId(selection_.primary);
            MYE_LOG_INFO("PICK TEST: PASS -- hit '%s' (fileId %llu)", g ? g.Name() : "?",
                         static_cast<unsigned long long>(selection_.primary));
        } else {
            MYE_LOG_ERROR("PICK TEST: FAIL -- no entity at view center");
        }
    }

    if (showStats_) {
        if (ImGui::Begin(Tr(StrId::Win_Stats), &showStats_)) {
            const ImGuiIO& io = ImGui::GetIO();
            ImGui::Text(Tr(StrId::Stats_Fps), io.Framerate, 1000.0f / io.Framerate);
            ImGui::Text(Tr(StrId::Stats_Frame),
                        static_cast<unsigned long long>(ctx.frameIndex),
                        static_cast<unsigned long long>(ctx.tickIndex));
            ImGui::Text(Tr(StrId::Stats_Entities), ctx.scene->GetWorld().AliveCount());
            const char* stateName = Tr(StrId::Stats_Editing);
            if (playMode_.State() == PlayState::Playing) { stateName = Tr(StrId::Stats_Playing); }
            if (playMode_.State() == PlayState::Paused) { stateName = Tr(StrId::Stats_Paused); }
            ImGui::Text(Tr(StrId::Stats_PlayState), stateName);
            ImGui::Text(Tr(StrId::Stats_GameLogic),
                        ctx.scriptHost->IsLoaded() ? "loaded" : "not loaded",
                        ctx.dllReloader->Version(), ctx.scriptHost->ScriptTypeCount());
        }
        ImGui::End();
    }

    // ---- 以降はアプリのライフサイクル (シーン読み書き / 終了) なので本シーンに戻す ----
    ctx.scene = mainScene;

    // ミニシーン編集の「戻る」(M48k)。**必ず ctx.scene 復帰後に処理する** — clean 時は
    // 即時実行 = CloseActorEdit がミニシーンの World を破棄するため、差し替え中に実行すると
    // フレーム残りが破棄済み World を触って落ちる。dirty 時のモーダル実行 (DrawSaveConfirmModal)
    // も同じくこの位置以降なので、経路が二つとも復帰後に揃う
    if (editBar.exitRequested) {
        RequestGuardedAction(ctx, PendingAction::ExitActorEdit); // dirty なら確認モーダル
    }

    // ---- 書き込みトランザクション (M66d) ----
    // ★**必ず ctx.scene を本シーンへ戻した後**に呼ぶ。後処理でシーンを開き直すので、
    //   ミニシーンへ差し替えたままだとアセット側の World を潰してしまう
    //   (M48k 由来の use-after-free と同族の罠)
    gitTx_.OnImGui(ctx, scm_);

    // ---- フィードバック層 (M27b): 最前面に描く ----
    if (closeRequested_) {
        closeRequested_ = false;
        RequestGuardedAction(ctx, PendingAction::Exit);
    }
    if (update_.OnImGui(toasts_)) {
        RequestGuardedAction(ctx, PendingAction::UpdateAndRestart); // 未保存なら先に保存の確認
    }
    DrawSaveConfirmModal(ctx);
    DrawLookConfirmModal(ctx);
    DrawExternalSceneChangeModal(ctx);
    PollReloadToasts(ctx);
    UpdateWindowTitle(ctx);
    toasts_.OnImGui(toastAnchorRight_, toastAnchorBottom_);
    // M105b: 全 ImGui 窓の提出が済んだ後 (メニュー・ポップアップの重なりが分かる) に、ブラウザの子窓を合わせる。
    // パネルが描かれないフレームも毎フレーム呼ぶ (Closed / Lost の観測と親の喪失の確定がフレームごとの呼び出しに依存する)
    browser_.SetIgnoredWindowIds(toasts_.WindowIds());
    browser_.ApplyToHost(IsIconic(static_cast<HWND>(ctx.window->Hwnd())) != FALSE);
    {
        BrowserWindowSettings changed;
        if (browser_.TakeSettingsChanged(changed)) {
            EditorGlobalSettings globals;
            globals.Load(); // 他のキーを消さないよう読み直してから保存
            globals.browserId = changed.id;
            globals.browserCustomExe = changed.customExe;
            globals.browserStartUrl = changed.startUrl;
            globals.Save();
        }
    }
    {
        TerminalWindowSettings changed;
        if (terminal_.TakeSettingsChanged(changed)) {
            EditorGlobalSettings globals;
            globals.Load(); // 他のキーを消さないよう読み直してから保存
            globals.terminalShell = changed.shell;
            globals.terminalFontSize = changed.fontSize;
            globals.terminalScrollback = changed.scrollback;
            globals.terminalLoadVsDevEnv = changed.loadVsDevEnv;
            globals.Save();
        }
    }
    if (browserProbe_) {
        browserProbe_->Frame(ctx.window->Hwnd(), BrowserNowMs());
        if (browserProbe_->Finished()) {
            ctx.requestExit = true;
        }
    }
}

void EditorApp::DrawMainMenuBar(EngineContext& ctx)
{
    if (!ImGui::BeginMainMenuBar()) {
        return;
    }
    if (ImGui::BeginMenu(Tr(StrId::Menu_File))) {
        // New/Open/Exit は未保存変更ガード経由 (M27b。dirty なら確認モーダル)。
        // ミニシーン編集中 (M48k) はシーンの入れ替え系を無効化する — 編集モードを
        // 抜けないままシーンを差し替えると、どちらの文書を編集しているのか破綻する
        ImGui::BeginDisabled(actorEdit_ != nullptr);
        if (ImGui::MenuItem(Tr(StrId::Menu_NewScene))) {
            RequestGuardedAction(ctx, PendingAction::NewScene);
        }
        if (ImGui::MenuItem(Tr(StrId::Menu_OpenScene))) {
            RequestGuardedAction(ctx, PendingAction::OpenScene);
        }
        ImGui::EndDisabled();
        ImGui::Separator();
        // 保存は編集モードでも有効 (SaveCurrentScene がアセット保存へ分岐する)
        if (ImGui::MenuItem(Tr(StrId::Menu_SaveScene), shortcuts_.Label(Shortcut::Save))) {
            SaveCurrentScene(ctx);
        }
        ImGui::BeginDisabled(actorEdit_ != nullptr);
        if (ImGui::MenuItem(Tr(StrId::Menu_SaveSceneAs))) {
            SaveSceneAs(ctx);
        }
        ImGui::EndDisabled();
        ImGui::Separator();
        if (ImGui::MenuItem(Tr(StrId::Menu_BuildSettings))) {
            buildSettings_.open = true;
        }
        if (ImGui::MenuItem(Tr(StrId::Menu_ProjectSettings))) {
            projectSettings_.open = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem(Tr(StrId::Menu_Exit))) {
            RequestGuardedAction(ctx, PendingAction::Exit);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(Tr(StrId::Menu_View))) {
        ImGui::MenuItem(Tr(StrId::Win_Stats), nullptr, &showStats_);
        // UI 言語 (M47a)。ウィンドウ名は "表示名###安定ID" 形式なので、
        // 切り替えてもドッキング配置とパネル開閉状態は保たれる
        if (ImGui::BeginMenu(Tr(StrId::Menu_Language))) {
            const Lang cur = CurrentLanguage();
            for (const Lang lang : { Lang::Ja, Lang::En }) {
                const StrId label = (lang == Lang::Ja) ? StrId::Menu_LangJapanese
                                                       : StrId::Menu_LangEnglish;
                if (ImGui::MenuItem(Tr(label), nullptr, cur == lang) && cur != lang) {
                    SetLanguage(lang);
                    EditorGlobalSettings globals;
                    globals.Load(); // 他のキーを消さないよう読み直してから保存
                    globals.uiLanguage = lang;
                    globals.Save();
                }
            }
            ImGui::EndMenu();
        }
        // M54e: 影の内訳 (平行光 CSM / 局所ライトのアトラス) と統計。局所ライトの
        // アトラスは 4096^2 = 64MB + タイル数ぶんの深度パスという別勘定のコストなので、
        // CSM を残したまま局所影だけ外せる口を持つ
        if (ImGui::BeginMenu(Tr(StrId::Menu_Shadows))) {
            ImGui::MenuItem(Tr(StrId::Shadow_Directional), nullptr,
                            &ctx.renderSystem->enableShadows);
            // 親 (enableShadows) が off なら局所影も出ないので、子は無効表示にする
            ImGui::BeginDisabled(!ctx.renderSystem->enableShadows);
            ImGui::MenuItem(Tr(StrId::Shadow_LocalLights), nullptr,
                            &ctx.renderSystem->enableLocalShadows);
            ImGui::EndDisabled();
            ImGui::Separator();
            // 統計はヘッドレス撮影では読めない (ProfilerWindow も同じ値を出す)。
            // ★Tr() を書式文字列として渡している = 訳文の % が指定子として解釈される。
            //   ここは意図した書式付き文字列なので正しい (規則 10 が並びを機械検査する)
            const int tiles = ctx.renderSystem->ShadowAtlasTiles();
            if (tiles > 0) {
                ImGui::TextDisabled(Tr(StrId::Shadow_AtlasStats), tiles,
                                    ctx.renderSystem->ShadowAtlasDraws(),
                                    ctx.renderSystem->ShadowAtlasCulledDraws());
            } else {
                ImGui::TextUnformatted(Tr(StrId::Shadow_AtlasIdle));
            }
            ImGui::TextDisabled(Tr(StrId::Shadow_AtlasGpu), ctx.renderSystem->ShadowCsmGpuMs(),
                                ctx.renderSystem->ShadowAtlasGpuMs());
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(Tr(StrId::Menu_Rendering))) {
            // 描画専用トグル (M40d)。sim/hash 非影響
            ImGui::MenuItem(Tr(StrId::Menu_Ssao), nullptr, &ctx.renderSystem->enableSsao);
            ImGui::MenuItem(Tr(StrId::Menu_GpuInstancing), nullptr, &ctx.renderSystem->enableInstancing);
            // カリングの種類ごとのスイッチはプロジェクト設定へ即保存する (rayTracingTags と同じ理由: シーンの作りで
            // 得か損かが決まる、プロジェクトの決めごと)。描画専用なので Play 中も切り替えてよい
            if (ImGui::BeginMenu(Tr(StrId::Menu_Culling))) {
                auto cullSwitch = [&](StrId label, StrId hint, bool& value, CullingFlag flag) {
                    if (ImGui::MenuItem(Tr(label), nullptr, &value)) {
                        if (SaveCullingFlag(ctx.assetsRoot, flag, value)) {
                            scmhint::Changed(ctx.assetsRoot + L"\\project_settings.json");
                        }
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("%s", Tr(hint));
                    }
                };
                cullSwitch(StrId::Menu_CullFrustum, StrId::Menu_CullFrustumHint,
                           ctx.renderSystem->enableFrustumCulling, CullingFlag::Frustum);
                cullSwitch(StrId::Menu_Occlusion, StrId::Menu_OcclusionHint,
                           ctx.renderSystem->enableOcclusionCulling, CullingFlag::Occlusion);
                cullSwitch(StrId::Menu_CullDistance, StrId::Menu_CullDistanceHint,
                           ctx.renderSystem->enableDistanceCulling, CullingFlag::Distance);
                cullSwitch(StrId::Menu_CullSize, StrId::Menu_CullSizeHint,
                           ctx.renderSystem->enableSizeCulling, CullingFlag::Size);
                // 保存しないセッション限りの値 (編集中に遠い物が消えて選べなくなるのを避けるため既定 OFF)
                ImGui::Separator();
                ImGui::MenuItem(Tr(StrId::Menu_CullSceneView), nullptr, &ctx.renderSystem->cullSceneView);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", Tr(StrId::Menu_CullSceneViewHint));
                }
                // デバッグ (保存しない): カリング用カメラの固定と、落とした物の理由別の枠
                ImGui::MenuItem(Tr(StrId::Menu_CullFreeze), nullptr, &ctx.renderSystem->freezeCullCamera);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", Tr(StrId::Menu_CullFreezeHint));
                }
                ImGui::MenuItem(Tr(StrId::Menu_CullDebug), nullptr, &ctx.renderSystem->cullDebug);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", Tr(StrId::Menu_CullDebugHint));
                }
                if (ctx.renderSystem->cullDebug && ctx.renderSystem->CullDebugOverflow() > 0) {
                    ImGui::TextDisabled(Tr(StrId::Menu_CullDebugOverflow), ctx.renderSystem->CullDebugOverflow());
                }
                ImGui::EndMenu();
            }
            ImGui::MenuItem(Tr(StrId::Menu_AnimUro), nullptr, &ctx.renderSystem->enableAnimUro);
            // M90e: メッシュ LOD。描画専用 (sim/hash 非影響)。.meta で段を作ったモデルだけに効く
            if (ImGui::BeginMenu(Tr(StrId::Menu_Lod))) {
                ImGui::SetNextItemWidth(160.0f);
                ImGui::SliderFloat(Tr(StrId::Menu_LodBias), &ctx.renderSystem->lodBias, 0.25f, 4.0f, "%.2f");
                ImGui::SeparatorText(Tr(StrId::Menu_LodForce));
                if (ImGui::MenuItem(Tr(StrId::Menu_LodAuto), nullptr, ctx.renderSystem->lodForcedStage < 0)) {
                    ctx.renderSystem->lodForcedStage = -1;
                }
                for (int stage = 0; stage <= importmeta::ModelLodSettings::kMaxExtraLevels; ++stage) {
                    const std::string label = std::string(Tr(StrId::Menu_LodStage)) + " " + std::to_string(stage);
                    if (ImGui::MenuItem(label.c_str(), nullptr, ctx.renderSystem->lodForcedStage == stage)) {
                        ctx.renderSystem->lodForcedStage = stage;
                    }
                }
                ImGui::EndMenu();
            }
            ImGui::MenuItem(Tr(StrId::Menu_PostFx), nullptr, &ctx.renderSystem->enablePostFx);
            // M46f: レイトレ拡散 GI を最終画像へ合成。off なら BVH の構築すら走らない。
            // 品質パラメータ (解像度/バウンス/蓄積/SVGF) は RT Debug メニュー側と共通
            ImGui::MenuItem(Tr(StrId::Menu_RtGi), nullptr, &ctx.renderSystem->enableRtGi);
            // M46g: 平行光の影を CSM でなくレイトレの可視率で作る (カスケード境界が消える)
            ImGui::MenuItem(Tr(StrId::Menu_RtShadow), nullptr, &ctx.renderSystem->enableRtShadow);
            // M46h: 滑らかな面のスペキュラ環境項をレイトレ反射で置換 (画面外も映る)
            ImGui::MenuItem(Tr(StrId::Menu_RtReflection), nullptr, &ctx.renderSystem->enableRtRefl);
            // タグによる RT の一括 ON/OFF 規則 (個別設定の無い物にだけ効く。判定は ResolveRtScope)。
            // ★RT のトグルと違い**プロジェクトへ保存する** (project_settings.json の rayTracingTags) —
            //   「背景は RT、キャラは除外」はプロジェクトの決めごとで、起動のたびに選び直す物ではない
            {
                auto tagRuleMenu = [&](const char* menuLabel, const char* hint, uint64_t& onMask,
                                       uint64_t& offMask) {
                    if (!ImGui::BeginMenu(menuLabel)) {
                        return;
                    }
                    TagNames& tn = TagNames::Get();
                    tn.Load(ctx.assetsRoot);
                    bool changed = false;
                    if (ImGui::MenuItem(Tr(StrId::Menu_RtTagsAll), nullptr, false,
                                        onMask != 0 || offMask != 0)) {
                        onMask = 0;
                        offMask = 0;
                        changed = true;
                    }
                    ImGui::Separator();
                    // 3 択の列位置。タグ名の最長 (kNameCapacity 相当) を目安に固定幅で揃える
                    const float colX = ImGui::GetCursorPosX() + ImGui::GetFontSize() * 10.0f;
                    const float colStep = ImGui::GetFontSize() * 4.5f;
                    bool anyNamed = false;
                    for (int i = 0; i < kMaxTags; ++i) {
                        const uint64_t bit = 1ull << i;
                        const int state = (offMask & bit) != 0 ? kRtScopeOff
                                          : (onMask & bit) != 0 ? kRtScopeOn
                                                                : kRtScopeInherit;
                        // 名前の無い番号は出さない。ただし規則が立っている番号は出す (外せなくなるのを防ぐ)
                        if (tn.Name(i)[0] == '\0' && state == kRtScopeInherit) {
                            continue;
                        }
                        anyNamed = true;
                        ImGui::PushID(i);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextUnformatted(tn.Display(i));
                        const char* choices[] = { Tr(StrId::Menu_RtRuleNone), Tr(StrId::Menu_RtRuleOn),
                                                  Tr(StrId::Menu_RtRuleOff) };
                        const int modes[] = { kRtScopeInherit, kRtScopeOn, kRtScopeOff };
                        for (int k = 0; k < 3; ++k) {
                            ImGui::SameLine(colX + colStep * static_cast<float>(k));
                            if (ImGui::RadioButton(choices[k], state == modes[k]) && state != modes[k]) {
                                onMask &= ~bit;
                                offMask &= ~bit;
                                if (modes[k] == kRtScopeOn) {
                                    onMask |= bit;
                                } else if (modes[k] == kRtScopeOff) {
                                    offMask |= bit;
                                }
                                changed = true;
                            }
                        }
                        ImGui::PopID();
                    }
                    if (!anyNamed) {
                        ImGui::TextDisabled("%s", Tr(StrId::Menu_RtTagsNoNames));
                    }
                    ImGui::Separator();
                    ImGui::TextDisabled("%s", hint);
                    ImGui::EndMenu();
                    if (changed && SaveRtTagRules(ctx.assetsRoot, ctx.renderSystem->rtTagRules)) {
                        scmhint::Changed(ctx.assetsRoot + L"\\project_settings.json");
                    }
                };
                RtTagRules& rules = ctx.renderSystem->rtTagRules;
                tagRuleMenu(Tr(StrId::Menu_RtSceneTags), Tr(StrId::Menu_RtSceneHint), rules.sceneOn,
                            rules.sceneOff);
                tagRuleMenu(Tr(StrId::Menu_RtReceiverTags), Tr(StrId::Menu_RtReceiverHint),
                            rules.receiverOn, rules.receiverOff);
            }
            // M55c: GBuffer RT4 (velocity) の可視化。bool ではなく int なので MenuItem の
            // 選択状態で表し、クリックでトグルする (rtDebugMode の 0/N と同じ流儀)
            {
                int& velDbg = ctx.renderSystem->velocityDebugMode;
                if (ImGui::MenuItem(Tr(StrId::Taa_VelocityDebug), nullptr, velDbg != 0)) {
                    velDbg = (velDbg != 0) ? 0 : 1;
                }
            }
            // M55d: TAA (グローバル設定。シーンカメラに CameraPostFx があればそちらが勝つ)。
            // カメラジッタもこのトグルと連動する — 別々に切れると「TAA 無しでジッタだけ」
            // = 画面が半ピクセル揺れるだけの状態を作れてしまう
            {
                int& taa = ctx.renderSystem->postFxSettings.taaOn;
                if (ImGui::MenuItem(Tr(StrId::Taa_Enable), nullptr, taa != 0)) {
                    taa = (taa != 0) ? 0 : 1;
                }
            }
            // M56c: HZB (min-Z ピラミッド) の可視化。段を選べないと「段が積めているか」を
            // 確かめられない (velocity と違い、絵が変わらないのが正常な段も混ざる) ので
            // トグルではなくサブメニューにする。ピラミッド自体もここが 0 でない間しか組まない
            if (ImGui::BeginMenu(Tr(StrId::Hzb_Debug))) {
                int& hzb = ctx.renderSystem->hzbDebugMip;
                if (ImGui::MenuItem(Tr(StrId::Hzb_DebugOff), nullptr, hzb == 0)) {
                    hzb = 0;
                }
                for (int m = 0; m < kHzbDebugMenuMips; ++m) {
                    // 訳文が書式 ("Mip %d" / "ミップ %d")。ImGui の ID はラベル全体なので、
                    // 段ごとに文字列が違う = 衝突しない (言語で ID が変わるが、この
                    // メニューは状態を持たないので影響しない)
                    char label[32] = {};
                    std::snprintf(label, sizeof(label), Tr(StrId::Hzb_DebugMip), m);
                    if (ImGui::MenuItem(label, nullptr, hzb == m + 1)) {
                        hzb = m + 1;
                    }
                }
                ImGui::EndMenu();
            }
            // M56d: SSR (スクリーンスペース反射)。グローバル設定で、シーンカメラに
            // CameraPostFx があればそちらの ssrOn が勝つ (TAA と同じ規則)。
            // on の間は HZB (min-Z ピラミッド) も一緒に組まれる
            ImGui::MenuItem(Tr(StrId::Ssr_Enable), nullptr, &ctx.renderSystem->enableSsr);
            // M56e: 反射プローブを「今 SceneView が居る場所」で焼く。
            // ★トグルではなく**明示ボタン**。自動ベイクにすると撮影ごとに焼き上がりが
            //   変わって決定的撮影 (M52c) が壊れるので、口はここ 1 つだけにしてある。
            //   押しても即座には焼かない — 次の OnRenderViews まで要求を持ち越す
            if (ImGui::MenuItem(Tr(StrId::Probe_BakeHere))) {
                probeBakeRequested_ = true;
            }
            // M56f: シーンに置いた ReflectionProbeComponent を全部焼いて描画へ載せる。
            // ★ここも**明示ボタン**。焼くまでプローブは絵に 1 ビットも寄与しない
            if (ImGui::MenuItem(Tr(StrId::Probe_BakeAll))) {
                probeBakeAllRequested_ = true;
            }
            // 焼いた束を捨てる (A/B 比較用。プローブ有り/無しをその場で見比べられる)
            if (ImGui::MenuItem(Tr(StrId::Probe_ClearBaked), nullptr, false,
                                !probeSet_.probes.empty())) {
                ctx.renderSystem->reflectionProbes = nullptr; // 先に参照を切る
                probeSet_.Clear();
                probePreviewAdHoc_ = true;
            }
            ImGui::MenuItem(Tr(StrId::Probe_Preview), nullptr, &showProbePreview_);
            // M88: GPU デバイス消失の偽装 (復旧経路の確認用)。押したフレーム末に消失扱いになる
            if (ImGui::MenuItem(Tr(StrId::Menu_SimulateDeviceLost))) {
                ctx.requestSimulatedDeviceLost = true;
            }
            // M57e: ボリュメトリックフォグ (フロクセル)。CLI の --froxel と同じ元栓。
            // ★シーンカメラに CameraPostFx があれば **そちらの froxelOn が勝つ** (TAA と
            //   同じ規則) ので、ここを点けても効かないシーンがある
            if (ImGui::BeginMenu(Tr(StrId::Froxel_Menu))) {
                ImGui::MenuItem(Tr(StrId::Froxel_Enable), nullptr,
                                &ctx.renderSystem->enableFroxel);
                ImGui::TextDisabled("%s", Tr(StrId::Froxel_GodrayOff));
                ImGui::Separator();
                // 親が off ならボリュームすら作られない (遅延 Init) ので子は無効表示
                ImGui::BeginDisabled(!ctx.renderSystem->enableFroxel);
                FroxelSettings& fs = ctx.renderSystem->froxelSettings;
                // テンポラルとスライスジッタは **必ずセット**で切れる (片方だけだと霧が
                // 奥行き方向に脈打つだけになる)。FroxelSettings::temporal がその 1 本
                ImGui::MenuItem(Tr(StrId::Froxel_Temporal), nullptr, &fs.temporal);
                ImGui::SetNextItemWidth(160.0f);
                ImGui::SliderFloat(Tr(StrId::Froxel_Density), &fs.density, 0.0f, 0.2f, "%.4f");
                ImGui::SetNextItemWidth(160.0f);
                ImGui::SliderFloat(Tr(StrId::Froxel_Anisotropy), &fs.anisotropy, -0.9f, 0.9f,
                                   "%.2f");
                ImGui::EndDisabled();
                ImGui::Separator();
                ImGui::TextDisabled(Tr(StrId::Froxel_Grid), froxel::kGridX, froxel::kGridY,
                                    froxel::kGridZ,
                                    froxel::kGridX * froxel::kGridY * froxel::kGridZ);
                ImGui::TextDisabled(Tr(StrId::Froxel_Gpu), ctx.renderSystem->FroxelInjectGpuMs(),
                                    ctx.renderSystem->FroxelTemporalGpuMs(),
                                    ctx.renderSystem->FroxelIntegrateGpuMs());
                ImGui::EndMenu();
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(Tr(StrId::Menu_RtDebug))) {
            // M46b: BVH 検証用の可視化。off なら BVH の構築も GPU 転送も走らない。
            // 各表示の意味は rtdebug:: (RtTypes.h) の凡例が正本
            struct RtDebugMenuItem {
                StrId label;
                int32_t mode;
            };
            static constexpr RtDebugMenuItem kRtDebugItems[] = {
                { StrId::Menu_RtDbgOff, rtdebug::kOff },
                { StrId::Menu_RtDbgBvhHeat, rtdebug::kBvhHeat },
                { StrId::Menu_RtDbgNormals, rtdebug::kHitNormal },
                { StrId::Menu_RtDbgInstanceId, rtdebug::kInstanceId },
                { StrId::Menu_RtDbgRawGi, rtdebug::kGiRaw },
                { StrId::Menu_RtDbgAccumGi, rtdebug::kGiAccumulated }, // M46d
                { StrId::Menu_RtDbgHistory, rtdebug::kGiHistory },
                { StrId::Menu_RtDbgSvgfGi, rtdebug::kGiSvgf }, // M46e
                { StrId::Menu_RtDbgVariance, rtdebug::kGiVariance },
                { StrId::Menu_RtDbgShadowVis, rtdebug::kShadowVisibility }, // M46g: RT 影 off でも撃って表示する
                { StrId::Menu_RtDbgRawRefl, rtdebug::kReflRaw },            // M46h
                { StrId::Menu_RtDbgSvgfRefl, rtdebug::kReflDenoised },
                { StrId::Menu_RtDbgReservoirM, rtdebug::kReservoirM }, // M67d
                // M67: 一次ヒットのクラスだけは RT 反射が要らない (カメラから一次レイを撃つだけ)
                { StrId::Menu_RtDbgReflClass, rtdebug::kPrimaryClass },
                { StrId::Menu_RtDbgReflClassRefl, rtdebug::kReflClass },
            };
            int& mode = ctx.renderSystem->rtDebugMode;
            for (const RtDebugMenuItem& item : kRtDebugItems) {
                if (ImGui::MenuItem(Tr(item.label), nullptr, mode == item.mode)) {
                    mode = item.mode;
                }
            }
            ImGui::Separator();
            // M46c: GI の品質。解像度は内部バッファ、バウンスは二次光線の深さ
            float& scale = ctx.renderSystem->rtResolutionScale;
            if (ImGui::MenuItem(Tr(StrId::Menu_RtScale100), nullptr, scale > 0.9f)) {
                scale = 1.0f;
            }
            if (ImGui::MenuItem(Tr(StrId::Menu_RtScale50), nullptr, scale > 0.4f && scale <= 0.9f)) {
                scale = 0.5f;
            }
            if (ImGui::MenuItem(Tr(StrId::Menu_RtScale25), nullptr, scale <= 0.4f)) {
                scale = 0.25f;
            }
            ImGui::Separator();
            int& bounces = ctx.renderSystem->rtBounces;
            if (ImGui::MenuItem(Tr(StrId::Menu_RtBounce1), nullptr, bounces <= 1)) {
                bounces = 1;
            }
            if (ImGui::MenuItem(Tr(StrId::Menu_RtBounce2), nullptr, bounces >= 2)) {
                bounces = 2;
            }
            ImGui::Separator();
            // M46d: 蓄積を切ると 1spp の生ノイズが見える (A/B 比較用)
            ImGui::MenuItem(Tr(StrId::Menu_RtTemporal), nullptr, &ctx.renderSystem->rtTemporal);
            // M46e: 空間フィルタ。蓄積 off では幾何バッファが無いので連動して効かない
            ImGui::MenuItem(Tr(StrId::Menu_RtSvgf), nullptr, &ctx.renderSystem->rtSvgf);
            // M67d: ReSTIR (反射サンプルの時空間再利用)。off なら M67d 以前とビット一致の絵
            ImGui::MenuItem(Tr(StrId::Menu_RtRestir), nullptr, &ctx.renderSystem->rtReflRestir);
            // M67f: 再利用の強さを実行中に触る。**非永続** (rtBounces と同じ扱い) で、
            // プロジェクトにも project_settings.json にも書かない — 既定の出所は
            // RtTypes.h の kRtReflClassTable ただ 1 か所という規約を崩さないため。
            // ★ここで触った値はどこにも残らない (既定値の決め方は ADR-016「S5 の結論」)
            if (ImGui::BeginMenu(Tr(StrId::Restir_Menu))) {
                // 親が off なら reservoir すら確保されない (遅延確保) ので子は無効表示。
                // ★判定は RenderSystem::RtRestirEffective() 1 本 (M67h)。トグルを直接
                //   読むと、デバッグ 12 / 14 で RenderSystem 側が ReSTIR を強制する条件を
                //   知らず「絵は出ているのにスライダが灰色」になる
                ImGui::BeginDisabled(!ctx.renderSystem->RtRestirEffective());
                RtReflRestirParams& rp = ctx.renderSystem->rtReflRestirParams;
                bool spatial = rp.spatial != 0;
                if (ImGui::MenuItem(Tr(StrId::Restir_Spatial), nullptr, &spatial)) {
                    rp.spatial = spatial ? 1 : 0;
                }
                bool visRay = rp.visRay != 0;
                if (ImGui::MenuItem(Tr(StrId::Restir_VisRay), nullptr, &visRay)) {
                    rp.visRay = visRay ? 1 : 0;
                }
                // クラス上書き: Off + 5 クラス。**Material は書き換えない** ので、
                // Off へ戻せば元の割り当てがそのまま戻る (--rt-class-override と同じ口)。
                // ★Combo ではなく MenuItem のラジオにしてあるのは、メニューのポップアップの
                //   中でさらにポップアップを開く形 (Combo) を避けるため — RT Debug の
                //   モード選択や解像度と同じ流儀に揃える
                const char* classNames[] = { Tr(StrId::ReflClass_Hero),
                                             Tr(StrId::ReflClass_Character),
                                             Tr(StrId::ReflClass_Vehicle),
                                             Tr(StrId::ReflClass_Prop),
                                             Tr(StrId::ReflClass_Default) };
                static_assert(sizeof(classNames) / sizeof(classNames[0]) == kRtReflClassCount,
                              "classNames は kRtReflClassCount と同数にすること");
                if (ImGui::BeginMenu(Tr(StrId::Restir_ClassOverride))) {
                    if (ImGui::MenuItem(Tr(StrId::Restir_ClassOff), nullptr,
                                        rp.classOverride < 0)) {
                        rp.classOverride = -1;
                    }
                    for (int cls = 0; cls < kRtReflClassCount; ++cls) {
                        if (ImGui::MenuItem(classNames[cls], nullptr, rp.classOverride == cls)) {
                            rp.classOverride = cls;
                        }
                    }
                    ImGui::EndMenu();
                }
                // クラス表 5 行 × 3 スライダ。範囲は selftest が定数表に課している不変量
                // (taps ≤ kRtRestirMaxTaps / mCap ≤ kRtRestirMaxM) と同じ = UI から
                // 「シェーダが黙って切り捨てる値」を入れられないようにする。
                // ★M67h: この 20 項目を親メニューへ直に並べると、1400x900 窓
                //   (クライアント高 861 px) では下端が切れて Reset と GPU 時間の行に
                //   到達できなかった (M67 review-1 minor 2)。子メニューへ畳んで親を
                //   10 項目程度に収める — 「クラス上書き」が既に子メニューなので流儀も揃う
                if (ImGui::BeginMenu(Tr(StrId::Restir_ClassTable))) {
                    for (int cls = 0; cls < kRtReflClassCount; ++cls) {
                        // ★同じラベル (### 右辺) を 5 行で使い回すので ID を行ごとに分ける
                        ImGui::PushID(cls);
                        ImGui::TextUnformatted(classNames[cls]);
                        RtReflClassParams& cp = rp.classTable[cls];
                        ImGui::SetNextItemWidth(160.0f);
                        ImGui::SliderFloat(Tr(StrId::Restir_Radius), &cp.radiusPx, 1.0f, 32.0f,
                                           "%.0f");
                        ImGui::SetNextItemWidth(160.0f);
                        ImGui::SliderFloat(Tr(StrId::Restir_Taps), &cp.taps, 0.0f,
                                           static_cast<float>(kRtRestirMaxTaps), "%.0f");
                        ImGui::SetNextItemWidth(160.0f);
                        ImGui::SliderFloat(Tr(StrId::Restir_MCap), &cp.mCap, 1.0f, kRtRestirMaxM,
                                           "%.0f");
                        ImGui::PopID();
                    }
                    ImGui::EndMenu();
                }
                ImGui::Separator();
                // M67f: 半径を受け側の α で縮める基準。小さくするほど「粗い面でしか
                // 空間再利用しない」= 鏡面のディテールを守る。範囲は RtPasses のクランプと同じ
                ImGui::SetNextItemWidth(160.0f);
                ImGui::SliderFloat(Tr(StrId::Restir_AlphaRef), &rp.radiusAlphaRef, 0.01f, 1.0f,
                                   "%.3f");
                // 後段の SVGF。範囲は RtPasses::RenderReflection のクランプと同じ
                ImGui::SetNextItemWidth(160.0f);
                ImGui::SliderFloat(Tr(StrId::Restir_SvgfHistory), &rp.svgfHistory, 1.0f,
                                   static_cast<float>(kRtTemporalMaxHistory), "%.0f");
                ImGui::SetNextItemWidth(160.0f);
                ImGui::SliderInt(Tr(StrId::Restir_Atrous), &rp.atrousIterations, 0, 4);
                if (ImGui::MenuItem(Tr(StrId::Restir_Reset))) {
                    rp = RtReflRestirParams{}; // 既定 = 定数表 (唯一の出所)
                }
                ImGui::EndDisabled();
                ImGui::Separator();
                ImGui::TextDisabled(Tr(StrId::Restir_Gpu), ctx.renderSystem->RtRestirGpuMs());
                ImGui::EndMenu();
            }
            ImGui::MenuItem(Tr(StrId::Menu_RtFreezeSeed), nullptr, &ctx.renderSystem->rtFreezeSeed);
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem(Tr(StrId::Menu_ResetLayout))) {
            rebuildDockLayout_ = true;
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(Tr(StrId::Menu_Edit))) {
        const bool editing = playMode_.State() == PlayState::Editing;
        if (ImGui::MenuItem(Tr(StrId::Menu_Undo), shortcuts_.Label(Shortcut::Undo), false,
                            editing && undo_.CanUndo())) {
            undo_.Undo(*ctx.scene, selection_);
        }
        if (ImGui::MenuItem(Tr(StrId::Menu_Redo), shortcuts_.Label(Shortcut::Redo), false,
                            editing && undo_.CanRedo())) {
            undo_.Redo(*ctx.scene, selection_);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(Tr(StrId::Menu_GameObject))) {
        DrawCreateMenuItems(ctx, selection_, undo_); // parent 省略 = ルート生成
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(Tr(StrId::Menu_Window))) {
        // 各パネルの表示トグル (閉じたパネルはここから再表示)。
        // ラベルはウィンドウ名と同じ StrId を使う ("###" 以降は表示されない)
        ImGui::MenuItem(Tr(StrId::Win_Hierarchy), nullptr, &hierarchy_.open);
        ImGui::MenuItem(Tr(StrId::Win_Inspector), nullptr, &inspector_.open);
        ImGui::MenuItem(Tr(StrId::Win_Console), nullptr, &console_.open);
        ImGui::MenuItem(Tr(StrId::Win_Scene), nullptr, &sceneView_.open);
        ImGui::MenuItem(Tr(StrId::Win_Game), nullptr, &gameView_.open);
        ImGui::MenuItem(Tr(StrId::Win_Assets), nullptr, &assetBrowser_.open);
        ImGui::MenuItem(Tr(StrId::Win_Animation), nullptr, &animation_.open);
        ImGui::MenuItem(Tr(StrId::Win_Animator), nullptr, &animatorController_.open);
        ImGui::MenuItem(Tr(StrId::Win_AnimPreview), nullptr, &animPreview_.open);
        ImGui::MenuItem(Tr(StrId::Win_Search), nullptr, &search_.open);
        ImGui::MenuItem(Tr(StrId::Win_Profiler), nullptr, &profiler_.open);
        ImGui::MenuItem(Tr(StrId::Win_PerformanceCompare), nullptr, &performanceCompare_.open);
        ImGui::MenuItem(Tr(StrId::Win_Timeline), nullptr, &timeline_.open);
        ImGui::MenuItem(Tr(StrId::Win_FeelMonitor), nullptr, &feelMonitor_.open);
        ImGui::MenuItem(Tr(StrId::Win_Net), nullptr, &net_.open);
        ImGui::MenuItem(Tr(StrId::Win_GameLift), nullptr, &gameLift_.open);
        ImGui::MenuItem(Tr(StrId::Win_SourceControl), nullptr, &sourceControl_.open);
        ImGui::MenuItem(Tr(StrId::Win_Diff), nullptr, &sourceControl_.diffOpen);
        ImGui::MenuItem(Tr(StrId::Win_AiChanges), nullptr, &aiChanges_.open);
        ImGui::MenuItem(Tr(StrId::Win_Browser), nullptr, &browser_.open);
        // 開いている窓を閉じるときは × ボタンと同じ確認 (未適用の試しがあれば適用 / 破棄 / キャンセル) を通す
        if (ImGui::MenuItem(Tr(StrId::Win_Look), nullptr, lookWindow_.open)) {
            if (lookWindow_.open) {
                lookWindow_.RequestClose();
            } else {
                lookWindow_.open = true;
            }
        }
        ImGui::MenuItem(Tr(StrId::Win_Terminal), nullptr, &terminal_.open);
        ImGui::MenuItem(Tr(StrId::Win_ParticleSettings), nullptr, &particleSettings_.open);
        ImGui::MenuItem(Tr(StrId::Win_SoundGenerator), nullptr, &soundGen_.open);
        ImGui::MenuItem(Tr(StrId::Win_AudioMixer), nullptr, &audioMixer_.open);
        ImGui::MenuItem(Tr(StrId::Win_BehaviorTree), nullptr, &behaviorTree_.open);
        ImGui::MenuItem(Tr(StrId::Win_SpriteEditor), nullptr, &spriteEditor_.open);
        ImGui::MenuItem(Tr(StrId::Win_TilePalette), nullptr, &tilePalette_.open);
        ImGui::Separator();
        ImGui::MenuItem(Tr(StrId::Win_ProjectSettings), nullptr, &projectSettings_.open);
        ImGui::MenuItem(Tr(StrId::Win_BuildSettings), nullptr, &buildSettings_.open);
        ImGui::EndMenu();
    }
    update_.DrawHelpMenu();

    ImGui::EndMainMenuBar();

    HandleShortcuts(ctx);
}

void EditorApp::HandleShortcuts(EngineContext& ctx)
{
    // テキスト入力中はエディタショートカットを無効化 (ImGui のテキスト編集/Undo を優先)
    if (ImGui::GetIO().WantTextInput) {
        return;
    }
    // M66d: 書き込みトランザクション中 (確認モーダル / git 実行中) は
    // Save も Undo も通さない。**モーダルは ImGui の入力しか止めない** —
    // ショートカットはエンジンのキー状態を直接見ているので別に塞ぐ必要がある
    if (gitTx_.Busy() || changeTracking_.Restore().Busy()) {
        return;
    }
    if (shortcuts_.Pressed(Shortcut::Save)) {
        SaveCurrentScene(ctx);
    }
    // Undo/Redo・編集操作は編集モードのみ (Play 中の変更は Stop で破棄されるため)
    if (playMode_.State() == PlayState::Editing) {
        if (shortcuts_.Pressed(Shortcut::Undo)) {
            undo_.Undo(*ctx.scene, selection_);
        }
        if (shortcuts_.Pressed(Shortcut::Redo)
            || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) {
            undo_.Redo(*ctx.scene, selection_);
        }
        if (shortcuts_.Pressed(Shortcut::Duplicate)) {
            DuplicateSelection(ctx);
        }
        if (shortcuts_.Pressed(Shortcut::Copy)) {
            CopySelection(ctx);
        }
        if (shortcuts_.Pressed(Shortcut::Cut)) {
            CutSelection(ctx);
        }
        if (shortcuts_.Pressed(Shortcut::Paste)) {
            PasteClipboard(ctx);
        }
        // タイルパレット窓が Delete で選択範囲を消すあいだは、選択中のエンティティ (Tilemap 自身) を消さない
        if (shortcuts_.Pressed(Shortcut::Delete) && !tilePalette_.ClaimsDeleteKey()) {
            DeleteSelection(ctx);
        }
    }
}

// ★再生中は保存しない。再生中の ctx.scene は編集中の文書ではなく**動いている世界**で、
//   スクリプトの LoadScene で別シーンに入れ替わっても scenePath_ は開いたときのまま。
//   ここで書くと「開いていたシーンのパスに、遷移先のシーンのプレイ途中の状態」が残る。
//   Stop で戻るのはメモリだけでディスクは戻らない。止めた = dirty のまま なので、
//   未保存モーダルも「保存してコミット」も続きへ進まない (どちらも IsSceneDirty で判定している)
bool EditorApp::BlockSaveWhilePlaying()
{
    if (!playMode_.InPlayMode()) {
        return false;
    }
    MYE_LOG_WARN("[play] save blocked: the scene is playing (stop first)");
    toasts_.Notify(LogLevel::Warn, Tr(StrId::Save_BlockedPlaying));
    return true;
}

void EditorApp::SaveCurrentScene(EngineContext& ctx)
{
    // File メニュー / Ctrl+S / 未保存モーダル / 「保存してコミット」が全部ここを通る
    if (BlockSaveWhilePlaying()) {
        return;
    }
    // ★M66g: 競合中の文書は保存しない (spec §7)。ディスクには競合マーカー入りの
    //   JSON があり、メモリには pull 前の内容がある。ここで保存すると
    //   **マーカーごと上書きして黙って ours を選ぶ** = 相手の変更が履歴にも
    //   残らないまま消える。File メニュー / Ctrl+S / 未保存モーダル / 「保存して
    //   コミット」が全部この 1 箇所を通るので、ガードもここ 1 つで足りる
    if (scm_.IsConflictedPath(actorEdit_ ? actorEdit_->path : scenePath_)) {
        MYE_LOG_WARN("[collab] save blocked: the open document is conflicting");
        toasts_.Notify(LogLevel::Error, Tr(StrId::Scm_SaveBlockedConflict));
        return;
    }
    // ミニシーン編集中は「保存 = アセットの保存」(M48k)。File メニュー / Ctrl+S /
    // 未保存確認モーダルの「保存」が全部ここを通るので、分岐はこの 1 箇所で足りる
    if (actorEdit_) {
        SaveActorEdit(ctx);
        return;
    }
    // ルックの fxstack 文書 (未保存の適用・新規) はシーンと一緒に書く。1 つでも失敗したらシーンも書かない
    // (シーンだけ新しい参照を持ってファイルが無い状態を作らない)
    {
        const LookSession::SaveReport report = LookSession::SaveDirtyDocuments(ctx);
        for (const std::wstring& path : report.saved) {
            NoteFileSaved(path);
            scmhint::Changed(path);
            scmhint::Changed(path + L".meta");
        }
        if (!report.failed.empty()) {
            toasts_.Notify(LogLevel::Error, std::string(Tr(StrId::Look_SaveFailed)) + " "
                                                + WideToUtf8(std::filesystem::path(report.failed.front()).filename().wstring()));
            return;
        }
    }
    std::filesystem::create_directories(std::filesystem::path(scenePath_).parent_path());
    if (SceneSerializer::SaveToFile(*ctx.scene, scenePath_)) {
        settings_.lastScenePath = WideToUtf8(scenePath_);
        settings_.Save();
        savedStateSerial_ = undo_.StateSerial(); // この状態が保存済み基準になる (M27b)
        ctx.reloadHub->DiscardPendingScene(); // 保留中の外部変更は、この保存でディスク側を上書きして捨てる
        // 監視 (300 ms デバウンス) を待たずに status を取り直す (M66i)。
        // ★EditorApp はセッションを持っているので中継 (scmhint) を通さず、通知の集まる場所へ直接渡す
        NoteFileSaved(scenePath_);
        toasts_.Notify(LogLevel::Info,
                       "シーンを保存しました: "
                           + WideToUtf8(std::filesystem::path(scenePath_).filename().wstring()));
        NotifyUnknownKept(toasts_, *ctx.scene); // M70a
    } else {
        toasts_.Notify(LogLevel::Error, "シーンの保存に失敗しました");
    }
}

nlohmann::json EditorApp::GatherSelectionSubtrees(EngineContext& ctx)
{
    nlohmann::json out = nlohmann::json::array();
    std::vector<uint64_t> seen;
    for (uint64_t fid : selection_.ids) {
        GameObject g = ctx.scene->FindByFileId(fid);
        if (!g) {
            continue;
        }
        nlohmann::json sub = SceneSerializer::SubtreeToJson(*ctx.scene, g.Id());
        for (auto& item : sub) {
            const uint64_t f = item.value("fileId", 0ull);
            if (f != 0 && std::find(seen.begin(), seen.end(), f) != seen.end()) {
                continue; // 親と子を同時選択した場合の重複を除く
            }
            if (f != 0) {
                seen.push_back(f);
            }
            out.push_back(std::move(item));
        }
    }
    return out;
}

// 複製 / 貼り付けで生えた各ルートの名前を兄弟内で一意にする (M48b)。
// **1 つずつ改名してから次を計算する** — 先に全候補を計算すると 2 つ目以降も同じ " (1)" を取る。
// CloneSubtree + ApplyStructuralChanges の後、CaptureAfter より前に呼ぶこと
static void UniquifyNewRoots(Scene& scene, const std::vector<uint64_t>& newRoots)
{
    World& w = scene.GetWorld();
    for (uint64_t f : newRoots) {
        GameObject o = scene.FindByFileId(f);
        if (!o) {
            continue;
        }
        const EntityID e = o.Id();
        if (auto* nc = w.GetComponent<NameComponent>(e)) {
            SetEntityName(w, e, MakeUniqueSiblingName(w, w.GetParent(e), nc->value, /*exclude=*/e));
        }
    }
}

void EditorApp::DuplicateSelection(EngineContext& ctx)
{
    if (selection_.Empty()) {
        return;
    }
    const nlohmann::json subtrees = GatherSelectionSubtrees(ctx);
    if (subtrees.empty()) {
        return;
    }
    undo_.BeginRecord("Duplicate", selection_);
    const std::vector<uint64_t> newRoots = SceneSerializer::CloneSubtree(*ctx.scene, subtrees);
    ctx.scene->GetWorld().ApplyStructuralChanges();
    UniquifyNewRoots(*ctx.scene, newRoots);
    selection_.Clear();
    for (uint64_t f : newRoots) {
        selection_.Add(f);
        undo_.CaptureAfter(*ctx.scene, f);
    }
    undo_.EndRecord(selection_);
}

void EditorApp::CopySelection(EngineContext& ctx)
{
    clipboard_ = GatherSelectionSubtrees(ctx);
}

void EditorApp::CutSelection(EngineContext& ctx)
{
    CopySelection(ctx);
    DeleteSelection(ctx);
}

void EditorApp::PasteClipboard(EngineContext& ctx)
{
    if (!clipboard_.is_array() || clipboard_.empty()) {
        return;
    }
    undo_.BeginRecord("Paste", selection_);
    const std::vector<uint64_t> newRoots = SceneSerializer::CloneSubtree(*ctx.scene, clipboard_);
    ctx.scene->GetWorld().ApplyStructuralChanges();
    UniquifyNewRoots(*ctx.scene, newRoots);
    selection_.Clear();
    for (uint64_t f : newRoots) {
        selection_.Add(f);
        undo_.CaptureAfter(*ctx.scene, f);
    }
    undo_.EndRecord(selection_);
}

void EditorApp::DeleteSelection(EngineContext& ctx)
{
    if (selection_.Empty()) {
        return;
    }
    undo_.BeginRecord("Delete", selection_);
    for (uint64_t fid : selection_.ids) {
        GameObject g = ctx.scene->FindByFileId(fid);
        if (g) {
            undo_.CaptureBefore(*ctx.scene, fid);
            ctx.scene->GetWorld().DestroyEntity(g.Id());
        }
    }
    ctx.scene->GetWorld().ApplyStructuralChanges();
    selection_.Clear();
    undo_.EndRecord(selection_); // CaptureAfter 無し → destroyed 扱い
}

void EditorApp::PollScriptBuild()
{
    if (scriptBuildProc_ == nullptr) {
        return;
    }
    uint32_t code = 1;
    if (!PollChildProcess(scriptBuildProc_, code)) {
        return; // 実行中 — 次フレームでまた見る (この間ゲートは閉じている)
    }
    CloseChildProcess(scriptBuildProc_);
    scriptBuildProc_ = nullptr;
    const bool wasAuto = scriptBuildAuto_; // 起動時の自動焼き直し (2026-09-18)
    scriptBuildAuto_ = false;
    if (code == 0) {
        // DLL の差し替えは DllReloader が拾う (~0.5s)。ここは「終わった」だけ知らせる
        toasts_.Notify(LogLevel::Info, Tr(StrId::Scm_ScriptBuildDone));
    } else {
        MYE_LOG_ERROR("[build] script build failed (exit %lu) - see %s", static_cast<unsigned long>(code),
                      WideToUtf8(scriptBuildLog_).c_str());
        // ★ビルドは窓なしで走るので、コンパイルエラーは Console へ流す (M66h)
        ReportScriptBuildErrors();
        // 自動経路の失敗は「古いスクリプトのまま動いている」ではなく「1 本もロード
        // されていない」= ワールドが別物なので、文言を分けて重さを伝える
        toasts_.Notify(LogLevel::Error, Tr(wasAuto ? StrId::Scm_ScriptAutoRebuildFailed
                                                   : StrId::Scm_ScriptBuildFailed));
    }
}

void EditorApp::PollCollabBuild()
{
    if (collabBuildProc_ == nullptr) {
        return;
    }
    uint32_t code = 1;
    if (!PollChildProcess(collabBuildProc_, code)) {
        return; // 実行中 — 次フレームでまた見る
    }
    CloseChildProcess(collabBuildProc_);
    collabBuildProc_ = nullptr;
    if (code == 0) {
        // DLL が今できたので Load をやり直す。再起動なしで Source Control が生きる
        if (scm_.RetryAfterBuild(GetExecutableDir())) {
            toasts_.Notify(LogLevel::Info, Tr(StrId::Scm_CollabBuildDone));
        }
        // false (proto 不一致等) は scm_.State() が理由を持ったまま — 窓の「利用不可」表示に任せる
    } else {
        // ★トーストは出さない — バックグラウンドで黙って試した初回ビルドなので、
        //   失敗を知りたいのは Rust 側を触っている開発者だけ。ログで十分 (M66j 系の
        //   ScriptBuildFailed トーストとは違い、これはユーザーが明示的に押した操作ではない)
        MYE_LOG_ERROR("[collab] first-run build failed (exit %lu) - see %s", static_cast<unsigned long>(code),
                      WideToUtf8(collabBuildLog_).c_str());
    }
}

// build_scripts.log のエラー行を Console へ流す (M66h)。
//
// なぜそのまま MYE_LOG_ERROR ではないか: マクロは __FILE__/__LINE__ を注入するので、
// Console のダブルクリックジャンプが**この EditorApp.cpp** へ飛ぶ。
// logging::WriteSrc を直接呼んで MSVC が告げた `path(line)` をそのまま乗せると、
// LogEntry.file/line がスクリプト側を指す = ConsoleWindow::JumpToSource がそこへ飛ぶ。
void EditorApp::ReportScriptBuildErrors()
{
    if (scriptBuildLog_.empty()) {
        return;
    }
    // ログは MSBuild の stdout そのまま = コンソール ANSI コードページ (CP932 等)。
    // UTF-8 へ直さないと日本語のエラー文が ImGui で化ける
    const std::string raw = ReadWholeTextFile(scriptBuildLog_);
    if (raw.empty()) {
        return;
    }
    const int wn =
        MultiByteToWideChar(CP_ACP, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(wn > 0 ? wn : 0), L'\0');
    if (wn > 0) {
        MultiByteToWideChar(CP_ACP, 0, raw.data(), static_cast<int>(raw.size()), wide.data(), wn);
    }
    const std::vector<BuildErrorLine> errors = ParseBuildErrorLines(WideToUtf8(wide));

    constexpr int kMaxReported = 20; // リングを埋め尽くさない (残りは件数だけ告げる)
    int shown = 0;
    for (const BuildErrorLine& e : errors) {
        if (shown >= kMaxReported) {
            break;
        }
        ++shown;
        if (e.line > 0 && !e.file.empty()) {
            logging::WriteSrc(LogLevel::Error, e.file.c_str(), e.line, "%s", e.text.c_str());
        } else {
            logging::Write(LogLevel::Error, "%s", e.text.c_str());
        }
    }
    if (static_cast<int>(errors.size()) > shown) {
        MYE_LOG_ERROR("[build] ... and %d more error line(s) in %s",
                      static_cast<int>(errors.size()) - shown,
                      WideToUtf8(scriptBuildLog_).c_str());
    }
}

GateInputs EditorApp::BuildGateInputs(EngineContext& ctx)
{
    GateInputs in;
    // ---- 安い判定 (毎フレーム見てよい) ----
    in.sceneDirty = IsSceneDirty();
    in.actorEdit = actorEdit_ != nullptr;
    in.playing = playMode_.InPlayMode();
    in.netActive = ctx.net != nullptr && ctx.net->active;
    in.buildRunning = buildSettings_.IsPipelineRunning();
    // ★Asset Browser の [Rebuild Scripts] も OR で入れる (M66e)。入れないとその間だけ
    //   ゲートに穴が開く (checkout が src\GameLogic\Scripts\ を入れ替えている最中にビルドが走る)
    in.scriptBuildRunning = buildSettings_.IsScriptBuildRunning() || scriptBuildProc_ != nullptr;
    // 復元の書き込み (BeginBatch 〜 EndBatch) の間も、git の書き込みと同じように、ほかの書き込み系の操作を始められない
    in.opInFlight = scm_.WriteInFlight() || changeTracking_.Restore().WriteSectionActive();
    in.mergeInProgress = scm_.MergeInProgress() || scm_.RebaseInProgress();
    in.serviceUnavailable = scm_.State() != Unavailable::None;
    // ---- 高い判定 (4 窓の直列化)。500 ms キャッシュ ----
    // ★毎フレームやると Animation 窓を開いているだけで 60 Hz で JSON を作り続ける
    const DocumentDirty& dirty = gitTx_.CachedDirty([this]() {
        DocumentDirty d;
        d.animation = animation_.HasUnsavedChanges();
        d.controller = animatorController_.HasUnsavedChanges() || animPreview_.HasUnsavedChanges(); // M89o
        d.mixer = audioMixer_.HasUnsavedChanges();
        d.behaviorTree = behaviorTree_.HasUnsavedChanges();
        d.projectSettings = projectSettings_.HasUnsavedChanges();
        d.spriteEditor = spriteEditor_.HasUnsavedChanges();
        d.tilePalette = tilePalette_.HasUnsavedChanges();
        return d;
    });
    in.animationDirty = dirty.animation;
    in.controllerDirty = dirty.controller;
    in.mixerDirty = dirty.mixer;
    in.behaviorTreeDirty = dirty.behaviorTree;
    in.projectSettingsDirty = dirty.projectSettings;
    in.spriteEditorDirty = dirty.spriteEditor;
    in.tilePaletteDirty = dirty.tilePalette;
    return in;
}

void EditorApp::SetupDockLayout(unsigned int dockspaceId)
{
    ImGui::DockBuilderRemoveNode(dockspaceId);
    ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspaceId, ImGui::GetMainViewport()->Size);

    ImGuiID center = dockspaceId;
    const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.18f, nullptr, &center);
    const ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.26f, nullptr, &center);
    ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, nullptr, &center);
    const ImGuiID bottomRight = ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Right, 0.4f, nullptr, &bottom);
    ImGuiID rightBottom = right;
    const ImGuiID rightTop = ImGui::DockBuilderSplitNode(rightBottom, ImGuiDir_Up, 0.7f, nullptr, &rightBottom);

    ImGui::DockBuilderDockWindow("Hierarchy", left);
    ImGui::DockBuilderDockWindow("Search", left);
    ImGui::DockBuilderDockWindow("Inspector", rightTop);
    ImGui::DockBuilderDockWindow("Stats", rightBottom);
    ImGui::DockBuilderDockWindow("Particle Settings", rightBottom);
    ImGui::DockBuilderDockWindow("Sound Generator", rightBottom);
    ImGui::DockBuilderDockWindow("Audio Mixer", bottom);
    // Profiler は表とグラフで横幅を使うので下段の帯へ (右下の列は幅 ≒ 340px で表が切れる)
    ImGui::DockBuilderDockWindow("Profiler", bottom);
    ImGui::DockBuilderDockWindow("Performance Compare", rightBottom);
    ImGui::DockBuilderDockWindow("Timeline", bottom);
    ImGui::DockBuilderDockWindow("Feel Monitor", rightBottom);
    ImGui::DockBuilderDockWindow("Console", bottom);
    // ターミナル (M106d)。Console と同じ下段の束へタブで入れる。既定は閉じている (閉じた窓はタブを作らないので、
    // 起動時に選ばれているタブは変わらない)。ウィンドウ ID は ### の右辺
    ImGui::DockBuilderDockWindow("Terminal", bottom);
    // ★Source Control は**左列 (Hierarchy と同じ束)**。
    //   下段帯 (高さ ≒ 200px) では変更一覧が 2 行で切れ、コミット欄が窓の外へ落ちる
    //   (M66c で実測)。縦に長い左列なら「選ぶ → 書く → 押す」がスクロール無しで通る
    ImGui::DockBuilderDockWindow("Source Control", left);
    // Diff は横に長いので下段の帯へ。**既定では閉じている**ので、開くまで
    // Assets のタブを奪わない (閉じた窓はタブを作らない)
    ImGui::DockBuilderDockWindow("Diff", bottomRight);
    ImGui::DockBuilderDockWindow("Assets", bottomRight);
    ImGui::DockBuilderDockWindow("Animation", bottom);
    ImGui::DockBuilderDockWindow("Animator", bottom);
    ImGui::DockBuilderDockWindow("Behavior Tree", center); // 広いキャンバスが要るので中央 (閉じている間はタブを作らない)
    ImGui::DockBuilderDockWindow("ScenePreview", center);  // Before / After の比較。既定は閉じている (AI Changes 窓のボタンから開く)
    ImGui::DockBuilderDockWindow("AiChanges", center);     // 3 列 + 差分で横に広いので中央。既定は閉じている (ウィンドウ ID は ### の右辺)
    ImGui::DockBuilderDockWindow("Scene", center);
    ImGui::DockBuilderDockWindow("Game", center);
    // ★束の既定タブを明示する。ImGui は「最後に足されたタブ」を選ぶので、
    //   束へ窓を 1 つ足しただけで「起動したら Hierarchy ではなく Source Control が
    //   出ている」という意図しない既定になる。
    //   ★タブ ID は窓 ID そのものではなく `ImHashStr("#TAB", 0, 窓 ID)`
    //     (ImGuiWindow の TabId = GetID("#TAB"))。窓 ID の方を入れると一致せず、
    //     「書いたのに効かない」形で静かに無視される
    auto tabIdOf = [](const char* windowName) {
        // ImHashStr は "###" でシードに戻すので、窓名は右辺だけでよい
        return ImHashStr("#TAB", 0, ImHashStr(windowName));
    };
    if (ImGuiDockNode* node = ImGui::DockBuilderGetNode(left)) {
        node->SelectedTabId = tabIdOf("Hierarchy");
    }
    if (ImGuiDockNode* node = ImGui::DockBuilderGetNode(bottomRight)) {
        node->SelectedTabId = tabIdOf("Assets");
    }
    ImGui::DockBuilderFinish(dockspaceId);
}

void EditorApp::SaveSceneAs(EngineContext& ctx)
{
    // ダイアログの後で scenePath_ を書き換えてから保存するので、ここで止めないと
    // 保存は止まってもパスだけ変わる
    if (BlockSaveWhilePlaying()) {
        return;
    }
    wchar_t path[MAX_PATH] = L"main.scene.json";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = static_cast<HWND>(ctx.window->Hwnd());
    ofn.lpstrFilter = L"Scene (*.scene.json)\0*.scene.json\0All (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    const std::wstring initialDir = ctx.assetsRoot + L"\\scenes";
    ofn.lpstrInitialDir = initialDir.c_str();
    ofn.Flags = OFN_OVERWRITEPROMPT;
    if (GetSaveFileNameW(&ofn)) {
        const std::wstring oldScenePath = scenePath_;
        scenePath_ = path;
        ctx.reloadHub->SetActiveScenePath(scenePath_);
        lookWindow_.Session().RetargetNewDocuments(oldScenePath, scenePath_); // まだ無い新規 fxstack は新しい名前の隣へ
        SaveCurrentScene(ctx);
    }
}

bool EditorApp::OpenScene(EngineContext& ctx)
{
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = static_cast<HWND>(ctx.window->Hwnd());
    ofn.lpstrFilter = L"Scene (*.scene.json)\0*.scene.json\0All (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    const std::wstring initialDir = ctx.assetsRoot + L"\\scenes";
    ofn.lpstrInitialDir = initialDir.c_str();
    ofn.Flags = OFN_FILEMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) {
        return false; // キャンセル (シーンは無変更なので dirty 状態も保持)
    }
    return LoadSceneFromPath(ctx, path);
}

// ファイルダイアログを経ない共通ロード経路 (OpenScene と AssetBrowser ダブルクリックが使う)
bool EditorApp::LoadSceneFromPath(EngineContext& ctx, const std::wstring& path)
{
    if (playMode_.InPlayMode()) {
        toasts_.Notify(LogLevel::Warn, Tr(StrId::SceneSwitch_BlockedPlaying));
        return false;
    }
    // ★選択と Undo はロードに成功してから捨てる。不正なファイルなら LoadFromFile はシーンに触らずに
    //   false を返すので、失敗したときは今の編集をそのまま続けられる
    if (!SceneSerializer::LoadFromFile(*ctx.scene, path)) {
        toasts_.Notify(LogLevel::Error,
                       "シーンを開けませんでした: "
                           + WideToUtf8(std::filesystem::path(path).filename().wstring()));
        return false;
    }
    selection_.Clear();
    undo_.ClearAll();
    LookSession::DiscardDirtyDocuments(ctx); // 保存しなかった fxstack の適用は新しいシーンへ持ち込まない
    lookWindow_.Session().Reset();
    if (playMode_.InPlayMode()) {
        // Play 中の切替: 旧シーンのスクリプトが握っていた音とコンピュートバッファを回収する
        ReleasePlaySessionEngineState(ctx.audio, ctx.computeAbi, ctx.computeService);
    }
    Prefab::RefreshNonOverridden(*ctx.scene, *ctx.prefabs); // ロード直後 1 回 (M48e)
    PreloadFractureAssets(ctx.scene->GetWorld()); // 最初の物理 tick より前に破片資産を先読み
    scenePath_ = path;
    ctx.reloadHub->SetActiveScenePath(scenePath_);
    settings_.lastScenePath = WideToUtf8(scenePath_);
    settings_.Save();
    return true;
}

// ---- 未保存変更ガード + フィードバック層 (M27b) ----

void EditorApp::RequestGuardedAction(EngineContext& ctx, PendingAction action)
{
    if (playMode_.InPlayMode() && (action == PendingAction::NewScene
        || action == PendingAction::OpenScene || action == PendingAction::OpenSceneAsset)) {
        toasts_.Notify(LogLevel::Warn, Tr(StrId::SceneSwitch_BlockedPlaying));
        return;
    }
    // 未適用のルックの試しがあれば先に聞く (適用 → シーンが dirty になり、次の保存確認へ進む)
    if (!playMode_.InPlayMode() && actorEdit_ == nullptr && lookWindow_.Session().HasChanges()) {
        lookPendingAction_ = action;
        openLookConfirm_ = true;
        return;
    }
    if (!IsSceneDirty()) {
        ExecuteAction(ctx, action);
        return;
    }
    pendingAction_ = action;
    openSaveConfirm_ = true;
}

void EditorApp::DrawLookConfirmModal(EngineContext& ctx)
{
    if (openLookConfirm_) {
        openLookConfirm_ = false;
        ImGui::OpenPopup(Tr(StrId::Look_ConfirmTitle));
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(Tr(StrId::Look_ConfirmTitle), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::TextUnformatted(Tr(StrId::Look_ConfirmBody));
    ImGui::Spacing();
    const PendingAction action = lookPendingAction_;
    // 試しが元のカメラから切り離されているときは適用できない (破棄かキャンセルを選ぶ)
    const bool lookDetached = lookWindow_.Session().Detached();
    ImGui::BeginDisabled(lookDetached);
    const bool applyClicked = ImGui::Button(Tr(StrId::Look_Apply), ImVec2(110, 0));
    ImGui::EndDisabled();
    if (lookDetached && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", Tr(StrId::Look_DetachedApplyRefuse));
    }
    if (applyClicked) {
        lookPendingAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
        if (lookWindow_.Session().Apply() == LookApplyResult::Ok) {
            RequestGuardedAction(ctx, action); // 適用でシーンが dirty になったので、次は保存の確認
        } else {
            toasts_.Notify(LogLevel::Warn, Tr(StrId::Look_ApplyFailed));
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(Tr(StrId::Look_Discard), ImVec2(110, 0))) {
        lookPendingAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
        lookWindow_.Session().Revert();
        RequestGuardedAction(ctx, action);
    }
    ImGui::SameLine();
    if (ImGui::Button(Tr(StrId::Common_Cancel), ImVec2(110, 0))) {
        lookPendingAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::ExecuteAction(EngineContext& ctx, PendingAction action)
{
    switch (action) {
    case PendingAction::NewScene:
        selection_.Clear();
        undo_.ClearAll();
        LookSession::DiscardDirtyDocuments(ctx);
        lookWindow_.Session().Reset();
        ctx.scene->Clear();
        if (playMode_.InPlayMode()) {
            ReleasePlaySessionEngineState(ctx.audio, ctx.computeAbi, ctx.computeService); // LoadSceneFromPath と同じ
        }
        savedStateSerial_ = undo_.StateSerial(); // 空シーン = clean
        break;
    case PendingAction::OpenScene:
        if (OpenScene(ctx)) {
            savedStateSerial_ = undo_.StateSerial(); // ロード直後 = clean
        }
        break;
    case PendingAction::OpenSceneAsset:
        if (LoadSceneFromPath(ctx, pendingOpenScenePath_)) {
            savedStateSerial_ = undo_.StateSerial(); // ロード直後 = clean
        }
        pendingOpenScenePath_.clear();
        break;
    case PendingAction::Exit:
        ctx.requestExit = true;
        break;
    case PendingAction::UpdateAndRestart: {
        // Launcher が最新版を入れ、同じプロジェクトでエディタを開き直す (M98d)
        std::string error;
        if (UpdateWindow::LaunchUpdater(ctx.projectRoot, error)) {
            ctx.requestExit = true;
        } else {
            char buf[512] = {};
            snprintf(buf, sizeof(buf), Tr(StrId::Upd_LaunchFailed), error.c_str());
            toasts_.Notify(LogLevel::Error, buf);
        }
        break;
    }
    case PendingAction::ExitActorEdit:
        CloseActorEdit(ctx); // M48k
        break;
    default:
        break;
    }
}

void EditorApp::DrawSaveConfirmModal(EngineContext& ctx)
{
    if (openSaveConfirm_) {
        openSaveConfirm_ = false;
        ImGui::OpenPopup(Tr(StrId::Popup_UnsavedChanges));
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f,
                                   vp->WorkPos.y + vp->WorkSize.y * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(Tr(StrId::Popup_UnsavedChanges), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::TextUnformatted(Tr(StrId::Confirm_UnsavedBody));
    // 編集モード中はアセットのパスを出す (保存されるのはシーンではなくアセットなので)
    ImGui::TextDisabled("%s",
                        WideToUtf8(actorEdit_ ? actorEdit_->path : scenePath_).c_str());
    ImGui::Spacing();
    const PendingAction action = pendingAction_;
    if (ImGui::Button(Tr(StrId::Confirm_Save), ImVec2(110, 0))) {
        SaveCurrentScene(ctx);
        pendingAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
        if (!IsSceneDirty()) { // 保存成功時のみ続行 (失敗はトーストで通知済み)
            ExecuteAction(ctx, action);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(Tr(StrId::Confirm_DontSave), ImVec2(110, 0))) {
        pendingAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
        ExecuteAction(ctx, action);
    }
    ImGui::SameLine();
    if (ImGui::Button(Tr(StrId::Common_Cancel), ImVec2(110, 0))) {
        pendingAction_ = PendingAction::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::DrawExternalSceneChangeModal(EngineContext& ctx)
{
    switch (ctx.reloadHub->TakePendingSceneResult()) {
    case ReloadHub::PendingSceneResult::Gone:
        toasts_.Notify(LogLevel::Warn, Tr(StrId::ExtScene_Gone));
        break;
    case ReloadHub::PendingSceneResult::Failed:
        toasts_.Notify(LogLevel::Warn, Tr(StrId::ExtScene_Failed));
        break;
    default: // Applied は PollReloadToasts の「ホットリロードしました」が知らせる
        break;
    }

    // 保留の正体が自分の保存の監視イベントなら (控えた大きさと更新時刻が同じ)、確認を出さずに捨てる。
    // ライブのシーンは保存の内容 + その後の編集なので、読み込む必要が無い。外から書き換えられていれば印が違うので確認になる
    if (ctx.reloadHub->HasPendingScene() && ownSave_.MatchesNow(ctx.reloadHub->PendingScenePath())) {
        ctx.reloadHub->DiscardPendingScene();
    }
    const bool pending = ctx.reloadHub->HasPendingScene();
    const bool canResolve = !playMode_.InPlayMode() && actorEdit_ == nullptr;
    if (pending && canResolve && !IsSceneDirty()) {
        // 保留している間に保存や Undo で clean になった / Play を止めて未保存でなかった → 確認なしで今までどおり適用
        ctx.reloadHub->RequestApplyPendingScene();
    }
    if (!pending) {
        externalChangeConfirmShown_ = false;
    } else if (canResolve && IsSceneDirty() && !externalChangeConfirmShown_ && pendingAction_ == PendingAction::None) {
        externalChangeConfirmShown_ = true;
        ImGui::OpenPopup(Tr(StrId::Popup_ExternalSceneChange));
    }

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f,
                                   vp->WorkPos.y + vp->WorkSize.y * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(Tr(StrId::Popup_ExternalSceneChange), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    if (!pending) {
        ImGui::CloseCurrentPopup(); // 開いている間に保存された (保留が消えた)
        ImGui::EndPopup();
        return;
    }
    ImGui::TextUnformatted(Tr(StrId::ExtScene_Body));
    ImGui::TextDisabled("%s", WideToUtf8(scenePath_).c_str());
    ImGui::Spacing();
    ImGui::TextWrapped("%s", Tr(StrId::ExtScene_Note));
    ImGui::Spacing();
    if (ImGui::Button(Tr(StrId::ExtScene_Load), ImVec2(160, 0))) {
        ctx.reloadHub->RequestApplyPendingScene(); // 次のフレームのフェーズ 2 で、そのときのディスクの内容を当てる
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(Tr(StrId::ExtScene_Keep), ImVec2(160, 0))) {
        ctx.reloadHub->DiscardPendingScene();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::UpdateWindowTitle(EngineContext& ctx)
{
    const bool dirty = IsSceneDirty();
    if (dirty == titleDirtyShown_ || baseTitle_.empty()) {
        return;
    }
    titleDirtyShown_ = dirty;
    const std::wstring title = dirty ? baseTitle_ + L" *" : baseTitle_;
    SetWindowTextW(static_cast<HWND>(ctx.window->Hwnd()), title.c_str());
}

void EditorApp::ProcessPendingFileDrops(EngineContext& ctx)
{
    if (pendingFileDrops_.empty()) {
        return;
    }
    if (gitTx_.Busy() || changeTracking_.Restore().WriteSectionActive()) {
        // M66d: git が working tree を書き換えている / その確認中 (M104p2: 復元の書き込み中も同じ)。
        // ★捨てずに**保留する** (return するだけで pendingFileDrops_ は残る)。
        //   ここでインポートすると、git が同じディレクトリを書いている最中に
        //   ファイルを増やすことになる
        return;
    }
    for (PendingFileDrop& pd : pendingFileDrops_) {
        if (!pd.inClientArea || pd.paths.empty()) {
            continue; // タイトルバー等クライアント領域外へのドロップ
        }
        if (!assetBrowser_.open || assetBrowser_.CurrentDir().empty() ||
            !assetBrowser_.IsClientPosInPanel(pd.clientX, pd.clientY)) {
            // 黙って捨てると「無反応」に見えて原因調査が難しいため誘導トーストを出す
            toasts_.Notify(LogLevel::Warn, "インポートは Assets パネル上にドロップしてください");
            continue; // Assets パネル上のドロップのみインポートする (誤操作防止)
        }
        const ImportResult r = ImportExternalPaths(ctx, pd.paths, assetBrowser_.CurrentDir());
        if (r.imported > 0) {
            toasts_.Notify(LogLevel::Info,
                           std::to_string(r.imported) + " 件のアセットをインポートしました");
        }
        if (r.failed > 0) {
            toasts_.Notify(LogLevel::Error,
                           std::to_string(r.failed) + " 件のインポートに失敗しました");
        }
        if (r.imported == 0 && r.failed == 0 && r.skipped > 0) {
            toasts_.Notify(LogLevel::Warn,
                           "インポートをスキップしました (対象外またはドロップ元と同じフォルダ)");
        }
    }
    pendingFileDrops_.clear();
}

void EditorApp::PollReloadToasts(EngineContext& ctx)
{
    const uint32_t dllVersion = ctx.dllReloader->Version();
    if (dllVersion != lastDllVersion_) {
        lastDllVersion_ = dllVersion;
        toasts_.Notify(LogLevel::Info, "GameLogic をホットリロードしました (v"
                                           + std::to_string(dllVersion) + ")");
    }
    const uint64_t reloads = ctx.reloadHub->ReloadCount();
    if (reloads != lastReloadCount_) {
        lastReloadCount_ = reloads;
        toasts_.Notify(LogLevel::Info, "アセットをホットリロードしました");
    }
}

} // namespace mye
