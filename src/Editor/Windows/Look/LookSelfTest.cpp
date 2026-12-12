//====================================================================================
//                          LookSelfTest.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ルックのセッション層の回帰テスト (M109f)
//====================================================================================
#include "Editor/Windows/Look/LookSelfTest.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "Editor/App/EditorSettings.h"
#include "Editor/Scene/Selection.h"
#include "Editor/Undo/UndoStack.h"
#include "Editor/Windows/Look/LookLibrary.h"
#include "Editor/Windows/Look/LookSession.h"
#include "Editor/Windows/Look/LookWindow.h"
#include "Editor/Windows/Scene/GameViewWindow.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Engine/Asset/AssetDatabase.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Shader/ShaderManager.h"

namespace mye {
namespace {

namespace fs = std::filesystem;

constexpr int kBloomEffect = 1;  // BuiltinEffects() の添字 (Bloom)
constexpr int kChromEffect = 3;  // 色収差 (強さ 0 が OFF)

EntityID MakeCamera(Scene& scene, bool withPostFx)
{
    GameObject cam = scene.CreateGameObjectTracked("Cam");
    cam.AddComponent<CameraComponent>()->isPrimary = true;
    if (withPostFx) {
        cam.AddComponent<CameraPostFxComponent>()->bloomOn = false;
    }
    scene.GetWorld().ApplyStructuralChanges();
    scene.EnsureFileId(cam.Id());
    return cam.Id();
}

} // namespace

bool RunLookSelfTest()
{
    MYE_LOG_INFO("==== Look self test ====");
    int failCount = 0;
    auto check = [&](bool cond, const char* what) {
        if (cond) {
            MYE_LOG_INFO("  PASS: %s", what);
        } else {
            MYE_LOG_ERROR("  FAIL: %s", what);
            ++failCount;
        }
    };

    std::error_code ec;
    const fs::path root = fs::temp_directory_path() / "mye_look_selftest";
    fs::remove_all(root, ec);
    fs::create_directories(root / "scenes", ec);
    fs::create_directories(root / "shaders", ec);
    {
        std::ofstream(root / "shaders" / "MyTint.surface.hlsl") << "// test shader\n";
    }

    AssetDatabase db;
    db.ScanAndSync(root.wstring());
    db.InstallAsKeyResolver();
    RenderResources resources;
    ShaderManager shaders;
    shaders.SetAssetsRoot(root.wstring());
    shaders.RebuildProjectShaderIndex();

    Scene scene;
    UndoStack undo;
    Selection sel;
    EngineContext ctx;
    ctx.scene = &scene;
    ctx.resources = &resources;
    ctx.assetDb = &db;
    ctx.shaders = &shaders;
    ctx.assetsRoot = root.wstring();
    undo.SetFileOpContext(&ctx);
    const std::wstring scenePath = (root / "scenes" / "Stage.scene.json").wstring();

    LookEnv env;
    env.ctx = &ctx;
    env.undo = &undo;
    env.selection = &sel;
    env.scenePath = scenePath;

    // ============ 1) 試し: 組み込みの効果の ON/OFF と値の覚え、行の操作 ============
    {
        const EntityID camId = MakeCamera(scene, /*withPostFx=*/true);
        LookSession s;
        s.Update(env);
        check(s.HasCamera() && s.Camera() == camId, "target camera resolved like the Game view");
        check(!s.HasChanges() && s.RenderOverride() == nullptr, "no changes -> no trial override (nothing rendered)");

        const uint64_t rev0 = s.TrialRevision();
        s.SetBuiltinOn(kBloomEffect, true);
        check(s.BuiltinOn(kBloomEffect) && s.ChangeCount() == 1 && s.BuiltinModified(kBloomEffect), "bool toggle: 1 change");
        check(s.TrialRevision() != rev0, "trial revision advances on every change");
        const LookOverride* ov = s.RenderOverride();
        check(ov != nullptr && ov->isTrial && ov->sourceCamera == camId && ov->postFx.bloomOn, "override carries the trial");
        s.RevertBuiltin(kBloomEffect);
        check(!s.HasChanges(), "revert builtin returns to the applied value");

        s.SetBuiltinOn(kChromEffect, true);
        check(s.Trial().postFx.chromAberration > 0.0f, "strength ON writes the default");
        s.EditPostFx().chromAberration = 0.02f;
        s.SetBuiltinOn(kChromEffect, false);
        check(s.Trial().postFx.chromAberration == 0.0f && !s.BuiltinOn(kChromEffect), "strength OFF writes 0");
        s.SetBuiltinOn(kChromEffect, true);
        check(s.Trial().postFx.chromAberration == 0.02f, "strength ON restores the remembered value");
        s.Revert();

        const int surf = s.AddEntry(FxStackKind::Surface, "MyTint.surface", PostInsertionPoint::BeforeTonemap, false);
        const int postA = s.AddEntry(FxStackKind::Post, "A.post", PostInsertionPoint::AfterTonemap, false);
        const int postB = s.AddEntry(FxStackKind::Post, "B.post", PostInsertionPoint::AfterTonemap, false);
        check(s.ChangeCount() == 3 && s.RowDiff(surf) == LookRowDiff::Added, "add rows: 3 changes, rows marked Added");
        check(s.Trial().doc.passes[static_cast<size_t>(postB)].priority > s.Trial().doc.passes[static_cast<size_t>(postA)].priority,
              "added post goes after the existing post");
        s.MoveEntry(postB, -1);
        check(s.Trial().doc.passes[static_cast<size_t>(postB)].priority < s.Trial().doc.passes[static_cast<size_t>(postA)].priority,
              "move up swaps post priorities");
        const int dup = s.DuplicateEntry(surf);
        check(dup == surf + 1 && s.Trial().doc.passes[static_cast<size_t>(dup)].id != s.Trial().doc.passes[static_cast<size_t>(surf)].id,
              "duplicate gets a unique id");
        s.RemoveEntry(dup);
        s.SetScope(surf, SurfaceScope::Group, 0, 2);
        check(s.Trial().doc.passes[static_cast<size_t>(surf)].scope == SurfaceScope::Group
                  && s.Trial().doc.passes[static_cast<size_t>(surf)].group == 2, "scope -> group 2");
        s.Revert();
        check(!s.HasChanges() && s.Trial().doc.passes.empty(), "Revert discards the whole trial");

        // ============ 2) 適用 = カメラ + 文書の 1 Undo ============
        s.SetBuiltinOn(kBloomEffect, true);
        s.AddEntry(FxStackKind::Post, "A.post", PostInsertionPoint::AfterTonemap, false);
        const uint64_t serialBefore = undo.StateSerial();
        check(s.Apply() == LookApplyResult::Ok, "Apply ok");
        check(undo.StateSerial() != serialBefore, "Apply advances the scene state serial (scene becomes dirty)");
        auto* comp = scene.GetWorld().GetComponent<CameraPostFxComponent>(camId);
        const AssetID guid = comp != nullptr ? comp->fxStack : AssetID{};
        check(comp != nullptr && comp->bloomOn && !guid.IsNull(), "camera has bloom + a new fxstack reference");
        check(resources.fxStacks.IsDirty(guid) && resources.fxStacks.Get(guid).doc != nullptr
                  && resources.fxStacks.Get(guid).doc->passes.size() == 1, "document is in the library, unsaved");
        const std::wstring path = resources.fxStacks.PathOf(guid);
        check(fs::path(path).filename() == L"Stage.fxstack.json" && fs::path(path).parent_path() == root / "scenes",
              "new fxstack is reserved next to the scene as <scene>.fxstack.json");
        check(!s.HasChanges(), "after Apply the trial equals the applied look");

        undo.Undo(scene, sel);
        comp = scene.GetWorld().GetComponent<CameraPostFxComponent>(camId);
        check(comp != nullptr && !comp->bloomOn && comp->fxStack.IsNull(), "Undo restores the camera component");
        check(resources.fxStacks.Get(guid).doc != nullptr && resources.fxStacks.Get(guid).doc->passes.empty(),
              "Undo restores the fxstack document in the same step");
        check(resources.fxStacks.IsDirty(guid), "Undo leaves the document unsaved (memory-authoritative)");
        undo.Redo(scene, sel);
        comp = scene.GetWorld().GetComponent<CameraPostFxComponent>(camId);
        check(comp != nullptr && comp->bloomOn && comp->fxStack == guid
                  && resources.fxStacks.Get(guid).doc->passes.size() == 1, "Redo restores both again");
        check(!undo.CanRedo(), "Apply was a single Undo entry");

        // ============ 3) 保存 ============
        check(!fs::exists(path + L".meta", ec), "Apply does not write the .meta (memory only until saved)");
        const LookSession::SaveReport report = LookSession::SaveDirtyDocuments(ctx);
        AssetMeta savedMeta;
        check(AssetDatabase::ReadMeta(path + L".meta", savedMeta) && savedMeta.guid == guid.value,
              "saving writes the .meta with the GUID the camera already references");
        check(report.failed.empty() && report.saved.size() == 1 && fs::exists(path, ec), "SaveDirtyDocuments creates the new fxstack file");
        check(!resources.fxStacks.IsDirty(guid), "saved document is no longer dirty");

        // ============ 4) 外の変更の検出 ============
        s.Update(env);
        s.SetBuiltinOn(kChromEffect, true);
        scene.GetWorld().GetComponent<CameraPostFxComponent>(camId)->exposure = 2.0f; // Inspector 等の外の編集
        s.Update(env);
        check(s.BaseChanged() && s.HasChanges(), "applied look changed outside -> BaseChanged, trial kept");
        s.Revert();
        s.Update(env);
        check(!s.BaseChanged() && !s.HasChanges() && s.Trial().postFx.exposure == 2.0f, "Revert re-bases on the applied look");

        // ============ 5) Play 中は適用を拒否 ============
        s.SetBuiltinOn(kChromEffect, true);
        LookEnv playEnv = env;
        playEnv.playing = true;
        s.Update(playEnv);
        check(s.Apply() == LookApplyResult::PlayMode, "Apply is refused during Play");
        s.Update(env);
        s.Revert();
    }

    // ============ 6) カメラに CameraPostFx が無い: 適用で付き、Undo で外れる ============
    {
        Scene scene2;
        UndoStack undo2;
        Selection sel2;
        EngineContext ctx2 = ctx;
        ctx2.scene = &scene2;
        undo2.SetFileOpContext(&ctx2);
        const EntityID camId = MakeCamera(scene2, /*withPostFx=*/false);
        LookEnv env2 = env;
        env2.ctx = &ctx2;
        env2.undo = &undo2;
        env2.selection = &sel2;
        env2.scenePath.clear(); // 未保存シーン
        LookSession s;
        s.Update(env2);
        check(s.HasCamera() && !s.Applied().hasPostFx, "camera without CameraPostFx is a valid target");
        s.SetBuiltinOn(kChromEffect, true); // 土台 (既定値) は Bloom ON なので、既定で OFF の色収差で変える
        check(s.Apply() == LookApplyResult::Ok, "Apply on a camera without CameraPostFx");
        check(scene2.GetWorld().GetComponent<CameraPostFxComponent>(camId) != nullptr, "component was added");
        undo2.Undo(scene2, sel2);
        check(scene2.GetWorld().GetComponent<CameraPostFxComponent>(camId) == nullptr, "Undo removes the added component");

        // 未保存シーンの fxstack は assets 直下の Look.fxstack.json
        s.Update(env2);
        s.AddEntry(FxStackKind::Post, "A.post", PostInsertionPoint::AfterTonemap, false);
        check(s.Apply() == LookApplyResult::Ok, "Apply with a new fxstack on an unsaved scene");
        const AssetID g = scene2.GetWorld().GetComponent<CameraPostFxComponent>(camId)->fxStack;
        check(fs::path(resources.fxStacks.PathOf(g)).parent_path() == root && fs::path(resources.fxStacks.PathOf(g)).filename() == L"Look.fxstack.json",
              "unsaved scene: <assetsRoot>\\Look.fxstack.json");
        // 保存せずにシーンを切り替える: 捨てる (次のシーンへ持ち込まない)
        LookSession::DiscardDirtyDocuments(ctx2);
        check(!LookSession::HasDirtyDocuments(ctx2), "DiscardDirtyDocuments drops unsaved documents");
    }

    // ============ 6b) 新規 fxstack の GUID が衝突しない / 名前を付けて保存の付け替え ============
    {
        auto applyNew = [&](Scene& sc, UndoStack& un, Selection& se, EngineContext& cx, LookSession& ls, const std::wstring& scenePathArg) {
            MakeCamera(sc, /*withPostFx=*/true);
            LookEnv e = env;
            e.ctx = &cx;
            e.undo = &un;
            e.selection = &se;
            e.scenePath = scenePathArg;
            ls.Update(e);
            ls.AddEntry(FxStackKind::Post, "A.post", PostInsertionPoint::AfterTonemap, false);
            return ls.Apply() == LookApplyResult::Ok;
        };
        Scene sceneA;
        UndoStack undoA;
        Selection selA;
        EngineContext ctxA = ctx;
        ctxA.scene = &sceneA;
        undoA.SetFileOpContext(&ctxA);
        LookSession sA;
        check(applyNew(sceneA, undoA, selA, ctxA, sA, std::wstring()), "unsaved scene A: Apply with a new fxstack");
        const AssetID gA = sceneA.GetWorld().GetComponent<CameraPostFxComponent>(sA.Camera())->fxStack;
        const std::wstring pathA0 = resources.fxStacks.PathOf(gA);
        check(fs::path(pathA0).filename() == L"Look.fxstack.json", "scene A reserves Look.fxstack.json in assetsRoot");

        // 名前を付けて保存 (ダイアログは通さず直接呼ぶ): 書き先は新しいシーン名の隣、GUID は変わらない
        const std::wstring levelPath = (root / "scenes" / "level1.scene.json").wstring();
        sA.RetargetNewDocuments(std::wstring(), levelPath);
        const std::wstring pathA1 = resources.fxStacks.PathOf(gA);
        check(fs::path(pathA1).filename() == L"level1.fxstack.json" && fs::path(pathA1).parent_path() == root / "scenes",
              "RetargetNewDocuments moves the destination next to the new scene name");
        check(sceneA.GetWorld().GetComponent<CameraPostFxComponent>(sA.Camera())->fxStack == gA && resources.fxStacks.IsDirty(gA),
              "the camera keeps the same GUID and the document stays unsaved");
        check(!fs::exists(pathA1 + L".meta", ec), "no .meta is written until the document is saved");
        const LookSession::SaveReport rep = LookSession::SaveDirtyDocuments(ctxA);
        AssetMeta metaA;
        check(rep.failed.empty() && AssetDatabase::ReadMeta(pathA1 + L".meta", metaA) && metaA.guid == gA.value,
              "saving writes the .meta at the new path with the same GUID");

        // 新規シーンでまた適用: Look.fxstack.json の名前は空いているが、同じ GUID になるので使わない
        Scene sceneB;
        UndoStack undoB;
        Selection selB;
        EngineContext ctxB = ctx;
        ctxB.scene = &sceneB;
        undoB.SetFileOpContext(&ctxB);
        LookSession sB;
        check(applyNew(sceneB, undoB, selB, ctxB, sB, std::wstring()), "unsaved scene B: Apply with a new fxstack");
        const AssetID gB = sceneB.GetWorld().GetComponent<CameraPostFxComponent>(sB.Camera())->fxStack;
        check(gB != gA && fs::path(resources.fxStacks.PathOf(gB)).filename() != L"Look.fxstack.json",
              "scene B gets a different GUID (the colliding name is skipped)");
        const LookSession::SaveReport repB = LookSession::SaveDirtyDocuments(ctxB);
        AssetMeta metaB;
        check(repB.failed.empty() && AssetDatabase::ReadMeta(resources.fxStacks.PathOf(gB) + L".meta", metaB) && metaB.guid == gB.value
                  && metaB.guid != metaA.guid, "the two .meta files carry different GUIDs");
    }

    // ============ 7) グループ割当 ============
    {
        Scene scene3;
        UndoStack undo3;
        Selection sel3;
        EngineContext ctx3 = ctx;
        ctx3.scene = &scene3;
        undo3.SetFileOpContext(&ctx3);
        MakeCamera(scene3, true);
        uint64_t fids[3];
        for (int i = 0; i < 3; ++i) {
            GameObject g = scene3.CreateGameObjectTracked("Obj");
            scene3.GetWorld().ApplyStructuralChanges();
            fids[i] = scene3.EnsureFileId(g.Id());
            sel3.ids.push_back(fids[i]);
        }
        LookEnv env3 = env;
        env3.ctx = &ctx3;
        env3.undo = &undo3;
        env3.selection = &sel3;
        LookSession s;
        s.Update(env3);
        check(s.SelectedCount() == 3 && s.SelectedInGroup(2) == 0, "3 selected, none in G2");
        check(s.AssignGroup(2, true) == 3, "AssignGroup changes 3 objects");
        check(LookSession::CountInGroup(ctx3, 2) == 3 && s.SelectedInGroup(2) == 3, "G2 holds the 3 objects");
        undo3.Undo(scene3, sel3);
        check(LookSession::CountInGroup(ctx3, 2) == 0, "one Undo reverts all 3 assignments");
        undo3.Redo(scene3, sel3);
        s.AssignGroup(2, false);
        auto* rg = scene3.FindByFileId(fids[0]).GetComponent<RenderGroupComponent>();
        check(rg == nullptr, "all-bits-0 through the window removes the component");
        s.AssignGroup(2, true);
        scene3.FindByFileId(fids[0]).GetComponent<RenderGroupComponent>()->mask |= 1u << 4; // Inspector 側で G5 も付けた
        s.AssignGroup(2, false);
        rg = scene3.FindByFileId(fids[0]).GetComponent<RenderGroupComponent>();
        check(rg != nullptr && (rg->mask & 0xFFu) == (1u << 4), "other bits keep the component (low 8 bits)");
    }

    // ============ 8) 複製して自作にする ============
    {
        const LookDuplicateResult r = DuplicateShaderToProject(shaders, root.wstring(), "MyTint.surface");
        check(r.ok && r.newShaderName == "MyTint_Copy.surface" && fs::exists(r.newPath, ec), "duplicate writes <Short>_Copy.surface.hlsl");
        const LookDuplicateResult r2 = DuplicateShaderToProject(shaders, root.wstring(), "MyTint.surface");
        check(r2.ok && r2.newShaderName == "MyTint_Copy2.surface", "second duplicate gets a unique name");
        LookLibrary lib;
        check(lib.Custom(shaders, LookItemKind::Surface).size() == 3, "custom list includes the copies (index rebuilt)");

        Scene scene4;
        UndoStack undo4;
        Selection sel4;
        EngineContext ctx4 = ctx;
        ctx4.scene = &scene4;
        MakeCamera(scene4, true);
        LookEnv env4 = env;
        env4.ctx = &ctx4;
        env4.undo = &undo4;
        env4.selection = &sel4;
        LookSession s;
        s.Update(env4);
        const int row = s.AddEntry(FxStackKind::Surface, "MyTint.surface", PostInsertionPoint::BeforeTonemap, false);
        s.EditEntry(row)->properties["_Amp"] = 0.5f;
        s.ReplaceShader(row, r.newShaderName);
        const FxStackEntry& e = s.Trial().doc.passes[static_cast<size_t>(row)];
        check(e.shader == "MyTint_Copy.surface" && std::get<float>(e.properties.at("_Amp")) == 0.5f, "row shader swapped, values kept");

        // 追加と「既定値に戻す」で、ライブラリの既定の余白が入る (頂点を動かす標準シェーダー用)
        const int wobbleRow = s.AddEntry(FxStackKind::Surface, "StdWobble.surface", PostInsertionPoint::BeforeTonemap, false, 0.1f);
        check(std::abs(s.Trial().doc.passes[static_cast<size_t>(wobbleRow)].boundsPadding - 0.1f) < 1e-6f, "row added with the library's default padding");
        s.EditEntry(wobbleRow)->boundsPadding = 2.0f;
        s.ResetEntryToDefaults(wobbleRow, false, 0.1f);
        check(std::abs(s.Trial().doc.passes[static_cast<size_t>(wobbleRow)].boundsPadding - 0.1f) < 1e-6f, "reset to defaults restores the library's default padding");
    }

    // ============ 9) Game ビューの左右比較と Scene ビューの「ルックを表示」(M109f) ============
    {
        // 切り貼りの計算: 分割線は整数の画素へ丸め、左の画像の右端 UV と右の画像の左端 UV は同じ値 (隙間も重なりも無い)
        const CompareLayout half = ComputeCompareLayout(640.0f, 0.5f);
        check(half.splitPx == 320.0f && half.uvSplit == 0.5f, "compare: split 0.5 of 640 px is x = 320, uv 0.5");
        check(ComputeCompareLayout(640.0f, 0.0f).splitPx == 32.0f && ComputeCompareLayout(640.0f, 7.0f).splitPx == 608.0f,
              "compare: the split is clamped to 0.05..0.95");
        const CompareLayout odd = ComputeCompareLayout(101.0f, 0.5f);
        check(odd.splitPx == 51.0f && odd.uvSplit == 51.0f / 101.0f, "compare: the split lands on a whole pixel (uv = px / width)");
        const CompareLayout none = ComputeCompareLayout(0.0f, 0.5f);
        check(none.splitPx == 0.0f && none.uvSplit == 0.0f, "compare: a zero-width image gives an empty layout");
        check(CompareSplitFromMouse(200.0f, 100.0f, 200.0f) == 0.5f && CompareSplitFromMouse(-50.0f, 100.0f, 200.0f) == kCompareSplitMin
                  && CompareSplitFromMouse(9999.0f, 100.0f, 200.0f) == kCompareSplitMax,
              "compare: dragging maps the mouse x to the split and clamps it");

        // 比較は viewKey 1 を借りる: バックバッファが viewKey 1 を使う実行では無効 (エディタの EngineConfig は false)
        check(GameViewWindow::CompareAllowed(false) && !GameViewWindow::CompareAllowed(true),
              "compare: allowed only when the run does not render the scene into the backbuffer");

        LookWindow window;
        check(!window.CompareOn(), "compare: off by default");
        window.SetCompare(true);
        check(window.CompareOn(), "compare: the toggle is remembered for the session");

        // Scene ビューへ渡す重ね: 試しが無ければ適用中 (対象カメラだけ)、試しがあれば試し。窓を閉じていれば試しは出さない
        Scene scene5;
        UndoStack undo5;
        Selection sel5;
        EngineContext ctx5 = ctx;
        ctx5.scene = &scene5;
        LookEnv env5 = env;
        env5.ctx = &ctx5;
        env5.undo = &undo5;
        env5.selection = &sel5;
        LookSession noCamera;
        noCamera.Update(env5);
        check(noCamera.SceneOverride(true) == nullptr, "scene look: no target camera -> nothing to pass");
        const EntityID cam5 = MakeCamera(scene5, true);
        LookSession s;
        s.Update(env5);
        const LookOverride* applied = s.SceneOverride(true);
        check(applied != nullptr && applied->sourceCamera == cam5 && !applied->isTrial && applied->fxStack == nullptr && !applied->hasPostFx,
              "scene look: without a trial it is the target camera's applied look (no trial flag, no document)");
        s.SetBuiltinOn(kBloomEffect, true);
        const LookOverride* trial = s.SceneOverride(true);
        check(trial != nullptr && trial->isTrial && trial->sourceCamera == cam5 && trial->postFx.bloomOn,
              "scene look: with a trial it is the trial");
        const LookOverride* hiddenTrial = s.SceneOverride(false);
        check(hiddenTrial != nullptr && !hiddenTrial->isTrial && !hiddenTrial->hasPostFx,
              "scene look: with the window closed the trial is not shown (applied look)");

        // EditorSettings の往復 (既定 OFF、旧ファイルにキーが無くても OFF)
        const fs::path settingsDir = root / "settings";
        fs::create_directories(settingsDir, ec);
        EditorSettings saved;
        check(!saved.lookInSceneView, "settings: lookInSceneView defaults to off");
        saved.Load(settingsDir.wstring());
        saved.Save();
        EditorSettings legacy;
        legacy.Load(settingsDir.wstring());
        check(!legacy.lookInSceneView, "settings: a file saved with the default loads as off");
        saved.lookInSceneView = true;
        saved.Save();
        EditorSettings reloaded;
        reloaded.Load(settingsDir.wstring());
        check(reloaded.lookInSceneView, "settings: lookInSceneView survives a save / load round trip");
        {
            std::ofstream((settingsDir / "editor_settings.json"), std::ios::trunc) << "{\"snapScale\": 0.25}";
        }
        EditorSettings oldFile;
        oldFile.Load(settingsDir.wstring());
        check(!oldFile.lookInSceneView && oldFile.snapScale == 0.25f, "settings: an older file without the key keeps the default off");

        // M111: シーンビューの UI 板の表示 (既定 ON。OFF にしたら保存して次の起動でも OFF)
        check(oldFile.sceneViewShowUi, "settings: an older file without sceneViewShowUi keeps the board shown");
        oldFile.sceneViewShowUi = false;
        oldFile.Save();
        EditorSettings boardOff;
        boardOff.Load(settingsDir.wstring());
        check(!boardOff.sceneViewShowUi && boardOff.snapScale == 0.25f,
              "settings: sceneViewShowUi = off survives a save / load round trip");

        // M111e: ナビゲーションの可視化 (既定 OFF。ON にしたら保存して次の起動でも ON)
        check(!boardOff.uiNavVisualize, "settings: an older file without uiNavVisualize keeps the nav arrows off");
        boardOff.uiNavVisualize = true;
        boardOff.Save();
        EditorSettings navOn;
        navOn.Load(settingsDir.wstring());
        check(navOn.uiNavVisualize && !navOn.sceneViewShowUi,
              "settings: uiNavVisualize = on survives a save / load round trip");

        // M111f: Game ビューの解像度プリセット (既定 Free。選択とユーザー定義は往復で残り、壊れた項目だけ捨てる)
        check(navOn.gameViewPreset == "free" && navOn.gameViewUserPresets.empty(),
              "settings: an older file without gameViewPreset keeps Free and no custom entries");
        navOn.gameViewPreset = "user:Phone";
        navOn.gameViewUserPresets.push_back({ "Phone", true, 1080, 2340 });
        navOn.gameViewUserPresets.push_back({ "Wide", false, 32, 9 });
        navOn.Save();
        EditorSettings resOn;
        resOn.Load(settingsDir.wstring());
        check(resOn.gameViewPreset == "user:Phone" && resOn.gameViewUserPresets.size() == 2
                  && resOn.gameViewUserPresets[0].name == "Phone" && resOn.gameViewUserPresets[0].fixedResolution
                  && resOn.gameViewUserPresets[0].w == 1080 && resOn.gameViewUserPresets[0].h == 2340
                  && !resOn.gameViewUserPresets[1].fixedResolution && resOn.gameViewUserPresets[1].w == 32,
              "settings: the Game view preset and custom entries survive a save / load round trip");
        {
            std::ofstream((settingsDir / "editor_settings.json"), std::ios::trunc)
                << "{\"gameViewUserPresets\":[{\"name\":\"\",\"w\":4,\"h\":3},{\"name\":\"Big\",\"w\":9000,\"h\":3},"
                   "{\"name\":\"A\",\"w\":4,\"h\":3},{\"name\":\"A\",\"w\":5,\"h\":4},{\"name\":\"B\",\"w\":\"x\",\"h\":4}]}";
        }
        EditorSettings brokenRes;
        brokenRes.Load(settingsDir.wstring());
        check(brokenRes.gameViewUserPresets.size() == 1 && brokenRes.gameViewUserPresets[0].name == "A"
                  && brokenRes.gameViewUserPresets[0].w == 4,
              "settings: custom entries with an empty name, an out-of-range size, a duplicate name or a wrong type are dropped");
        check(ResolveGameViewPreset(resOn, "user:Phone").kind == GameViewPresetKind::Fixed
                  && ResolveGameViewPreset(resOn, "res:1920x1080").h == 1080
                  && ResolveGameViewPreset(resOn, "user:Gone").kind == GameViewPresetKind::Free
                  && ResolveGameViewPreset(resOn, "ratio:21:9").w == 21,
              "game view: ids resolve to built-in / custom presets and an unknown id falls back to Free");
        check(CanAddGameViewUserPreset(resOn, "New", 100, 100) && !CanAddGameViewUserPreset(resOn, "Phone", 100, 100)
                  && !CanAddGameViewUserPreset(resOn, "", 100, 100) && !CanAddGameViewUserPreset(resOn, "X", 0, 100)
                  && !CanAddGameViewUserPreset(resOn, "X", 100, 8193),
              "game view: a custom entry needs a unique non-empty name and a size of 1..8192");
    }

    // M111f: 解像度プリセットの表示とRTの大きさ
    {
        const GameViewLayout freeL = ComputeGameViewLayout(GameViewFreePreset(), 800.0f, 450.0f);
        check(freeL.imageW == 800.0f && freeL.renderW == 800 && freeL.renderH == 450 && freeL.shrink == 1.0f,
              "game view: Free fills the panel and the RT equals it");
        const GameViewLayout ratioL = ComputeGameViewLayout(ResolveGameViewPreset(EditorSettings{}, "ratio:1:1"), 800.0f, 450.0f);
        check(ratioL.imageW == 450.0f && ratioL.imageH == 450.0f && ratioL.renderW == 450 && ratioL.renderH == 450,
              "game view: a ratio letterboxes the panel and the RT equals the image");
        const GameViewPreset fhd = ResolveGameViewPreset(EditorSettings{}, "res:1920x1080");
        const GameViewLayout shrunk = ComputeGameViewLayout(fhd, 960.0f, 600.0f);
        check(shrunk.renderW == 1920 && shrunk.renderH == 1080 && shrunk.imageW == 960.0f && shrunk.imageH == 540.0f
                  && shrunk.shrink == 0.5f,
              "game view: a fixed resolution keeps the RT size and shrinks the image to fit with the aspect kept");
        const GameViewLayout portrait = ComputeGameViewLayout(ResolveGameViewPreset(EditorSettings{}, "res:1080x1920"), 960.0f, 480.0f);
        check(portrait.renderW == 1080 && portrait.renderH == 1920 && portrait.imageH == 480.0f && portrait.imageW == 270.0f,
              "game view: a portrait resolution is limited by the panel height");
        const GameViewLayout actual = ComputeGameViewLayout(ResolveGameViewPreset(EditorSettings{}, "res:1280x720"), 4000.0f, 3000.0f);
        check(actual.imageW == 1280.0f && actual.imageH == 720.0f && actual.shrink == 1.0f,
              "game view: a panel larger than the resolution shows it at 1:1 (never enlarged)");
        const GameViewLayout empty = ComputeGameViewLayout(fhd, 0.0f, 0.0f);
        check(empty.imageW == 0.0f && empty.renderW == 1920, "game view: a zero-size panel gives an empty image");
    }

    // ============ 9b) 対象カメラの切替・消失で、変更のある試しを黙って捨てない ============
    {
        Scene sc;
        UndoStack undoC;
        Selection selC;
        EngineContext ctxC = ctx;
        ctxC.scene = &sc;
        undoC.SetFileOpContext(&ctxC);
        LookEnv envC = env;
        envC.ctx = &ctxC;
        envC.undo = &undoC;
        envC.selection = &selC;
        envC.scenePath.clear();
        const EntityID camA = MakeCamera(sc, true);
        const EntityID camB = MakeCamera(sc, true);
        World& w = sc.GetWorld();
        std::snprintf(w.GetComponent<NameComponent>(camB)->value, sizeof(NameComponent::value), "%s", "CamB");
        const auto makePrimary = [&](EntityID e) {
            w.GetComponent<CameraComponent>(camA)->isPrimary = (e == camA);
            w.GetComponent<CameraComponent>(camB)->isPrimary = (e == camB);
        };
        makePrimary(camA);

        LookSession s;
        s.Update(envC);
        check(s.Camera() == camA && !s.Detached(), "camera swap: starts on camera A");
        // (a) 変更のある試し + 対象カメラが変わる
        s.SetBuiltinOn(kBloomEffect, true);
        makePrimary(camB);
        s.Update(envC);
        check(s.Detached() && s.HasChanges() && s.Trial().postFx.bloomOn, "camera swap (a): the edited trial is kept and marked detached");
        check(s.RenderOverride() == nullptr, "camera swap (a): the detached trial is not passed to rendering");
        check(s.Apply() == LookApplyResult::Detached, "camera swap (a): Apply is refused");
        check(s.CameraName() == "Cam" && s.Camera() == camB, "camera swap (a): the band keeps the original camera name, the target is camera B");
        // (b) 元のカメラが戻る
        makePrimary(camA);
        s.Update(envC);
        const LookOverride* back = s.RenderOverride();
        check(!s.Detached() && s.HasChanges() && back != nullptr && back->sourceCamera == camA,
              "camera swap (b): back on camera A the band clears and the trial continues");
        // (c) 変更の無い試しは追従する
        s.Revert();
        makePrimary(camB);
        s.Update(envC);
        check(!s.Detached() && s.Camera() == camB && s.CameraName() == "CamB" && !s.HasChanges(),
              "camera swap (c): an unedited trial follows the new camera");
        // (d) 新規 fxstack の予約はカメラが消えても残る
        makePrimary(camA);
        s.Update(envC);
        s.AddEntry(FxStackKind::Post, "A.post", PostInsertionPoint::AfterTonemap, false);
        check(s.Apply() == LookApplyResult::Ok, "camera swap (d): Apply with a new fxstack");
        const AssetID guidC = w.GetComponent<CameraPostFxComponent>(camA)->fxStack;
        w.DestroyEntity(camA);
        w.DestroyEntity(camB);
        w.ApplyStructuralChanges();
        s.Update(envC);
        check(!s.HasCamera() && !s.Detached(), "camera swap (d): all cameras gone and nothing edited -> no camera");
        const std::wstring newScene = (root / "scenes" / "lvlD.scene.json").wstring();
        s.RetargetNewDocuments(std::wstring(), newScene);
        check(fs::path(resources.fxStacks.PathOf(guidC)).filename() == L"lvlD.fxstack.json",
              "camera swap (d): the new-fxstack reservation survives the camera deletion (retarget still works)");
        // (e) 試しを編集 → カメラを削除 → 保持 → 捨てて読み直すとカメラなし
        const EntityID camE = MakeCamera(sc, true);
        s.Update(envC);
        s.SetBuiltinOn(kBloomEffect, true);
        w.DestroyEntity(camE);
        w.ApplyStructuralChanges();
        s.Update(envC);
        check(s.Detached() && s.HasChanges() && !s.HasCamera() && s.RenderOverride() == nullptr,
              "camera swap (e): the edited trial survives the camera deletion");
        check(s.Apply() == LookApplyResult::Detached, "camera swap (e): Apply is refused without a camera too");
        s.Revert();
        check(!s.Detached() && !s.HasCamera() && !s.HasChanges(), "camera swap (e): discard and reload leaves no camera");
        s.Reset();

        // ゲームがマウスを受け取る範囲 (比較の分割線の帯)
        const InputRect image{ 10, 20, 640, 360 };
        const auto isZero = [](const InputRect& r) { return r.w == 0 && r.h == 0; };
        check(!isZero(GameMouseAreaFor(image, true, false, false, false)), "mouse area: untouched compare view hands the image to the game");
        check(isZero(GameMouseAreaFor(image, true, true, false, false)), "mouse area: hovering the divider last frame closes it (the first press frame)");
        check(isZero(GameMouseAreaFor(image, true, false, true, false)), "mouse area: held divider stays closed however far it is dragged");
        check(!isZero(GameMouseAreaFor(image, false, true, true, false)), "mouse area: without compare the divider flags do not matter");
        check(isZero(GameMouseAreaFor(image, false, false, false, true)), "mouse area: pressed outside the image still closes it");

        // 表面の行の対象数: 描画通番が進まなければ不明
        StatsFreshness fresh;
        check(!fresh.Observe(0, 100), "stats: a view never rendered is unknown");
        check(fresh.Observe(5, 101) && fresh.Observe(6, 102) && fresh.Observe(7, 103), "stats: advancing serial is fresh");
        check(fresh.Observe(7, 104), "stats: one frame behind is still fresh");
        check(!fresh.Observe(7, 105), "stats: serial stopped for two frames is unknown (Game view hidden)");
        check(fresh.Observe(8, 106), "stats: fresh again when the Game view renders");
    }

    // ============ 10) 標準の表面 9 本の登録 (M109 sub-08) ============
    {
        LookLibrary lib;
        RegisterStandardLookItems(lib);
        const std::vector<const LookLibraryItem*> surfaces = lib.StandardOf(LookItemKind::Surface);
        check(surfaces.size() == 9, "library: 9 standard surfaces are registered");
        check(lib.IsStandard("StdToon.surface") && lib.IsStandard("StdHologram.surface") && !lib.IsStandard("ToonFlat.surface"),
              "library: the standard table has StdToon / StdHologram and not the ToonFlat sample");
        const LookLibraryItem* hologram = lib.FindStandard("StdHologram.surface");
        const LookLibraryItem* wobble = lib.FindStandard("StdWobble.surface");
        check(hologram != nullptr && hologram->defaultForceTransparent && wobble != nullptr && !wobble->defaultForceTransparent,
              "library: only the hologram is transparent by default");
        bool othersOpaque = true;
        for (const LookLibraryItem* item : surfaces) {
            othersOpaque = othersOpaque && (item == hologram || !item->defaultForceTransparent);
        }
        check(othersOpaque, "library: the other 8 surfaces are not forced transparent");

        // 揺れの余白: 追加時の既定は既定の振幅 (0.06) に見合い、振幅を上げると提案が大きくなる
        PropertyParseResult schema;
        PropertySchema amplitude;
        amplitude.name = "_Amplitude";
        amplitude.type = PropType::Float;
        amplitude.defaultFloat = 0.06f;
        schema.ok = true;
        schema.properties.push_back(amplitude);
        FxStackEntry entry;
        entry.kind = FxStackKind::Surface;
        entry.shader = "StdWobble.surface";
        check(wobble != nullptr && wobble->defaultBoundsPadding >= SuggestedBoundsPadding(*wobble, entry, schema) - 1e-4f,
              "library: the wobble's default padding covers its default amplitude");
        entry.properties["_Amplitude"] = 0.5f;
        check(wobble != nullptr && std::abs(SuggestedBoundsPadding(*wobble, entry, schema) - 0.8f) < 1e-4f,
              "library: a larger amplitude suggests 1.6x as padding");
        check(SuggestedBoundsPadding(*lib.FindStandard("StdToon.surface"), entry, schema) < 0.0f,
              "library: a surface that does not move vertices gets no padding suggestion");
    }

    AssetDatabase::UninstallKeyResolver(); // db が消えるので、後続のスイートが dangling を踏まないよう外す
    fs::remove_all(root, ec);
    if (failCount == 0) {
        MYE_LOG_INFO("Look self test: ALL PASSED");
    }
    return failCount == 0;
}

} // namespace mye
