#include "Engine/Engine/Replay/SimSnapshotSelfTest.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/Replay/SimSnapshot.h"
#include "Engine/Engine/Replay/WorldHasher.h"
#include "Engine/Engine/Scene/Scene.h"

namespace mye {
namespace {

// アーキタイプ列の「形」を 1 本の文字列にする (生成順つき)。
// 順序が変わると ForEachArchetype の列挙順 = ハッシュの畳み込み順が変わる
std::string ArchetypeShape(const World& w)
{
    std::string s;
    for (const auto& arch : w.Archetypes()) {
        s += "[";
        for (ComponentTypeId t : arch->Types()) {
            s += std::to_string(t);
            s += ",";
        }
        s += "#" + std::to_string(arch->Count()) + "]";
    }
    return s;
}

// 被験シーンを組む: 親子 + 別々のコンポーネント構成 (= 複数アーキタイプ) +
// 破棄済みスロット (= freeIndices に穴) + ゲームフロー状態
void BuildScene(Scene& scene)
{
    World& w = scene.GetWorld();
    GameObject root = scene.CreateGameObjectTracked("Root");
    GameObject a = scene.CreateGameObjectTracked("Alpha");
    GameObject b = scene.CreateGameObjectTracked("Beta");
    GameObject c = scene.CreateGameObjectTracked("Gamma");
    GameObject d = scene.CreateGameObjectTracked("Delta");
    a.SetParent(root);
    b.SetParent(root);
    // 生成順が異なるアーキタイプを 3 つ作る (順序保存の検査対象)
    a.AddComponent<MeshRendererComponent>();
    b.AddComponent<ColliderComponent>();
    c.AddComponent<MeshRendererComponent>();
    c.AddComponent<ColliderComponent>();
    // v82 (M99f): 描画専用 (NoHash) のコンポーネントもカラム生バイトで往復する
    a.AddComponent<RenderCullingComponent>()->maxDrawDistance = 321.5f;
    // M109: RenderGroup (TypeId 102、NoHash) も v82 の World 節のままカラム生バイトで往復する (版は上げない)
    c.AddComponent<RenderGroupComponent>()->mask = 0xA5;
    w.ApplyStructuralChanges();

    if (auto* t = w.GetComponent<LocalTransform>(a.Id())) {
        t->position = { 1.5f, -2.25f, 0.75f };
    }
    if (auto* t = w.GetComponent<LocalTransform>(c.Id())) {
        t->scale = { 2.0f, 3.0f, 4.0f };
    }
    // スロットに穴を開けて freeIndices を LIFO で埋める (順序が崩れると次に採番される EntityID が変わる)
    w.DestroyEntity(d.Id());
    w.DestroyEntity(b.Id());
    w.ApplyStructuralChanges();

    scene.Time().paused = true;
    scene.Time().scalePercent = 40;
    scene.Time().accum = 30;
    scene.Time().RequestFreeze(7);                       // v51 (M94b)
    scene.Time().RequestSlow(30, 12, 20, MYE_EASE_OUT_QUAD);
    MyeFeelDesc feelDesc;                                // v51 (M94c)
    feelDesc.shakeTicks = 30;
    feelDesc.shakePosAmp = 0.2f;
    feelDesc.rumbleTicks = 10;
    feelDesc.rumbleLow = 0.5f;
    scene.Feel().Play(feelDesc, 0.75f, 0x5151ull, scene.Time());
    scene.Feel().Advance();
    scene.InputBuffer().pressAge[1][3] = 2; // v51 (M94f)
    const uint64_t score = 1234;
    scene.Persist().Set(0xABCDull, &score, sizeof(score));
    scene.Persist().Set(0x1111ull, "hi", 2);
    scene.SetSourcePath(L"C:\\proj\\assets\\scenes\\probe.scene.json");
    scene.SetName("ProbeStage"); // v15 (M71a): ABI v17 でスクリプトが読む sim 状態
    scene.SetOverrides(3, { "LocalTransform.position", "name" });
    scene.SetOverrides(1, {}); // 空集合でも「記録あり」= レガシー判定と区別される
    w.Rng().NextU32();
    w.Rng().NextU32();
}

} // namespace

bool RunSimSnapshotSelfTest()
{
    MYE_LOG_INFO("==== SimSnapshot (capture / restore) self test ====");
    int failCount = 0;
    auto check = [&](bool cond, const char* what) {
        if (cond) {
            MYE_LOG_INFO("  PASS: %s", what);
        } else {
            MYE_LOG_ERROR("  FAIL: %s", what);
            ++failCount;
        }
    };

    Scene scene;
    BuildScene(scene);
    World& w = scene.GetWorld();

    SimRefs refs;
    refs.scene = &scene;
    // 前 tick 入力のレーンごとに違う目印を入れ、「往復でレーンが混ざらない」ことまで固定する (M52g)
    InputSnapshot prevInput[kMaxPlayers] = {};
    prevInput[0].mouseX = 321;
    prevInput[0].mouseY = 654;
    prevInput[1].mouseX = 1321;
    prevInput[kMaxPlayers - 1].mouseX = 4321;
    refs.prevTickInput = prevInput;
    uint64_t tick = 4242;
    refs.tickIndex = &tick;
    // v18 (M75b): UI 対話状態のドラッグ欄と、前 tick 入力のゲーム面 / 文字キュー
    {
        UIInteractionState& ui = scene.UI();
        ui.changed.index = 7;
        ui.changed.generation = 2;
        ui.pressSurfX = 12.5f;
        ui.pressSurfY = -3.25f;
        ui.prevSurfX = 640.75f;
        ui.prevSurfY = 360.5f;
        ui.dragging = 1;
    }
    prevInput[0].mouseSurfX = 480.5f;
    prevInput[0].surfW = 960;
    prevInput[0].surfH = 540;
    prevInput[0].chars[0] = 'M';
    prevInput[0].chars[1] = 0x3042;
    prevInput[0].charCount = 2;

    const uint64_t hash0 = HashWorld(w, {nullptr, &scene.Time(), &scene.Persist()});
    const std::string shape0 = ArchetypeShape(w);
    const uint64_t rngState0 = w.Rng().State();
    const uint64_t nextFileId0 = scene.PeekNextFileId();

    std::vector<std::byte> blob;
    check(CaptureSimSnapshot(refs, blob), "capture succeeds");
    check(!blob.empty(), "blob is not empty");
    uint64_t peeked = 0;
    check(PeekSimSnapshotTick(blob.data(), blob.size(), peeked) && peeked == 4242,
          "header carries the tick index");

    // ---- 撮影後に「次に採番される EntityID」を確かめる (LIFO 順の期待値) ----
    const EntityID expectNext = w.CreateEntity("AfterCapture");
    w.ApplyStructuralChanges();

    // ---- 世界を徹底的に壊す ----
    GameObject junk = scene.CreateGameObjectTracked("Junk");
    junk.AddComponent<LightComponent>(); // 撮影時に存在しないアーキタイプを増やす
    w.ApplyStructuralChanges();
    if (auto* t = w.GetComponent<LocalTransform>(junk.Id())) {
        t->position = { 99.0f, 99.0f, 99.0f };
    }
    // RenderCulling の値を持つ唯一のエンティティを探す (壊す前後の確認用)
    auto renderCullingDistance = [&w](float set) {
        float found = -1.0f;
        const ComponentTypeId req[] = { RenderCullingComponent::sTypeId };
        w.ForEachArchetype(req, [&](Archetype& arch) {
            const int ri = arch.FindTypeIndex(RenderCullingComponent::sTypeId);
            for (uint32_t row = 0; row < arch.Count(); ++row) {
                auto* rc = static_cast<RenderCullingComponent*>(arch.GetPtr(ri, row));
                found = rc->maxDrawDistance;
                if (set >= 0.0f) {
                    rc->maxDrawDistance = set;
                }
            }
        });
        return found;
    };
    check(renderCullingDistance(0.0f) == 321.5f, "RenderCulling is on the captured entity before it is broken");
    // RenderGroup の値を持つ唯一のエンティティ (壊す前後の確認用)
    auto renderGroupMask = [&w](int64_t set) {
        int64_t found = -1;
        const ComponentTypeId req[] = { RenderGroupComponent::sTypeId };
        w.ForEachArchetype(req, [&](Archetype& arch) {
            const int gi = arch.FindTypeIndex(RenderGroupComponent::sTypeId);
            for (uint32_t row = 0; row < arch.Count(); ++row) {
                auto* g = static_cast<RenderGroupComponent*>(arch.GetPtr(gi, row));
                found = g->mask;
                if (set >= 0) {
                    g->mask = static_cast<uint32_t>(set);
                }
            }
        });
        return found;
    };
    check(renderGroupMask(0) == 0xA5, "RenderGroup is on the captured entity before it is broken");
    w.Rng().NextU32();
    scene.Time().paused = false;
    scene.Time().scalePercent = 100;
    scene.Time().ClearFeelEffects();
    scene.Feel().Clear();
    scene.InputBuffer().Clear();
    scene.Disturbance().Clear(); // v70 (M96)
    scene.Persist().Clear();
    scene.SetSourcePath(L"");
    scene.SetName("WrongStage"); // 復元で必ず上書きされること
    scene.ReplaceOverridesTable({});
    scene.SetNextFileId(9999);
    scene.UI().Clear(); // v18 (M75b): 復元で必ず戻ること
    for (uint32_t p = 0; p < kMaxPlayers; ++p) {
        prevInput[p] = {};
    }
    tick = 0;
    check(HashWorld(w, {nullptr, &scene.Time(), &scene.Persist()}) != hash0,
          "the world really diverged before restore");

    // ---- 戻す ----
    check(RestoreSimSnapshot(refs, blob.data(), blob.size()), "restore succeeds");
    check(HashWorld(w, {nullptr, &scene.Time(), &scene.Persist()}) == hash0,
          "world hash is bit-identical after restore");
    check(ArchetypeShape(w) == shape0, "archetype creation order and row counts are preserved");
    check(renderCullingDistance(-1.0f) == 321.5f, "RenderCulling (NoHash, v82) values are restored as raw column bytes");
    check(renderGroupMask(-1) == 0xA5, "RenderGroup (NoHash, TypeId 102) is restored as raw column bytes without a version bump");    check(w.Rng().State() == rngState0, "world RNG state is restored");
    check(scene.PeekNextFileId() == nextFileId0, "scene nextFileId is restored");
    check(scene.SourcePath() == L"C:\\proj\\assets\\scenes\\probe.scene.json",
          "scene source path is restored");
    // v15 (M71a): シーン名も撮る (撮らないと巻き戻し後に GetSceneName だけ復元前になる)
    check(scene.Name() == "ProbeStage", "scene name is restored");
    check(scene.Persist().Find(0xABCDull) != nullptr
              && scene.Persist().Find(0xABCDull)->size() == sizeof(uint64_t),
          "persist entries are restored");
    check(scene.Time().paused && scene.Time().scalePercent == 40 && scene.Time().accum == 30,
          "time control is restored");
    check(scene.Time().freezeTicks == 7 && scene.Time().slowPercent == 30 && scene.Time().slowHoldTicks == 12
              && scene.Time().slowRecoverTicks == 20 && scene.Time().slowRecoverLeft == 20
              && scene.Time().slowRecoverEase == MYE_EASE_OUT_QUAD,
          "hit-stop and timed slow motion are restored (v51)");
    check(scene.Feel().NextSerial() == 2 && scene.Feel().Slot(0).active == 1 && scene.Feel().Slot(0).ageTicks == 1
              && scene.Feel().Slot(0).intensity == 0.75f && scene.Feel().Slot(0).sourceKey == 0x5151ull
              && scene.Feel().Slot(0).desc.shakeTicks == 30 && scene.Feel().Slot(0).desc.rumbleLow == 0.5f,
          "playing feel instances are restored (v51)");
    check(scene.InputBuffer().pressAge[1][3] == 2 && scene.InputBuffer().pressAge[0][0] == kInputBufferNone,
          "the input buffer window is restored (v51)");
    check(scene.HasOverrideRecord(1) && scene.GetOverrides(3) != nullptr
              && scene.GetOverrides(3)->size() == 2,
          "prefab override records are restored");
    check(prevInput[0].mouseX == 321 && prevInput[0].mouseY == 654,
          "prev tick input is restored");
    check(prevInput[1].mouseX == 1321 && prevInput[kMaxPlayers - 1].mouseX == 4321,
          "...for every input lane (M52g)");
    check(tick == 4242, "tick index is restored");
    {
        const UIInteractionState& ui = scene.UI();
        check(ui.changed.index == 7 && ui.changed.generation == 2 && ui.pressSurfX == 12.5f
                  && ui.pressSurfY == -3.25f && ui.prevSurfX == 640.75f && ui.prevSurfY == 360.5f
                  && ui.dragging == 1,
              "UI interaction changed + drag state is restored (v18)");
    }
    check(prevInput[0].mouseSurfX == 480.5f && prevInput[0].surfW == 960 && prevInput[0].surfH == 540
              && prevInput[0].chars[0] == 'M' && prevInput[0].chars[1] == 0x3042
              && prevInput[0].charCount == 2,
          "prev tick input carries the game surface and the char queue (v18)");

    // ---- ハッシュに出ない状態: EntityID 世代と freeIndices の LIFO 順 ----
    const EntityID actualNext = w.CreateEntity("AfterRestore");
    w.ApplyStructuralChanges();
    check(actualNext.index == expectNext.index && actualNext.generation == expectNext.generation,
          "next EntityID (free-list LIFO order + generation) matches the pre-restore world");

    // ---- 撮り直しがバイト同一になる (desync 診断とロールバック比較の足場) ----
    // 直前の CreateEntity を戻してから撮り直す
    check(RestoreSimSnapshot(refs, blob.data(), blob.size()), "restore (second time) succeeds");
    std::vector<std::byte> blob2;
    check(CaptureSimSnapshot(refs, blob2), "re-capture succeeds");
    check(blob2 == blob, "re-captured blob is byte-identical");

    // ---- 壊れた blob は「何も書き換えずに」失敗すること ----
    const uint64_t hashBefore = HashWorld(w, {nullptr, &scene.Time(), &scene.Persist()});
    std::vector<std::byte> truncated(blob.begin(), blob.begin() + blob.size() / 2);
    check(!RestoreSimSnapshot(refs, truncated.data(), truncated.size()),
          "truncated blob is rejected");
    check(HashWorld(w, {nullptr, &scene.Time(), &scene.Persist()}) == hashBefore,
          "a rejected restore leaves the world untouched");
    std::vector<std::byte> garbage = blob;
    garbage[0] = static_cast<std::byte>(0x00);
    check(!RestoreSimSnapshot(refs, garbage.data(), garbage.size()), "bad magic is rejected");

    // 旧版の blob (コンポーネントのカラム生バイトが今と違う) は読み捨てずに拒否する。
    // 版は magic の直後の U32 (リトルエンディアン)。黙って復元するとカラム幅がずれて世界が壊れる
    std::vector<std::byte> oldVersion = blob;
    const uint32_t previousVersion = kSimSnapshotVersion - 1;
    std::memcpy(oldVersion.data() + sizeof(uint32_t), &previousVersion, sizeof(previousVersion));
    check(!RestoreSimSnapshot(refs, oldVersion.data(), oldVersion.size()),
          "a blob from the previous snapshot version is rejected (logs 'incompatible blob')");
    uint64_t oldTick = 0;
    check(!PeekSimSnapshotTick(oldVersion.data(), oldVersion.size(), oldTick),
          "peeking a blob of the previous snapshot version fails");
    check(HashWorld(w, {nullptr, &scene.Time(), &scene.Persist()}) == hashBefore,
          "rejecting an old-version blob leaves the world untouched");

    if (failCount == 0) {
        MYE_LOG_INFO("==== SimSnapshot self test: ALL PASS (blob %zu bytes) ====", blob.size());
    } else {
        MYE_LOG_ERROR("==== SimSnapshot self test: %d FAILED ====", failCount);
    }
    return failCount == 0;
}

} // namespace mye
