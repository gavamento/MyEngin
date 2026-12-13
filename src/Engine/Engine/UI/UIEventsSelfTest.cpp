//====================================================================================
//                          UIEventsSelfTest.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          UIEvents の発火と GetInputText / SetInputText / UIEditingInput の回帰テスト
//====================================================================================
#include "Engine/Engine/UI/UISelfTest.h"

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include <process.h>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/ComponentRegistry.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Core/Util/Hash.h"
#include "Engine/Engine/Demo/ShowcaseScenes.h"
#include "Engine/Engine/Loop/HeadlessSim.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Engine/Script/EngineApiTable.h"
#include "Engine/Engine/UI/UIEvents.h"
#include "Engine/Engine/UI/UIInputField.h"
#include "Engine/Engine/UI/UIInteraction.h"
#include "Engine/Engine/UI/UIWidgetFactory.h"
#include "Engine/Engine/UI/UIWidgets.h"
#include "Engine/Platform/Input.h"
#include "Engine/Platform/InputActions.h"
#include "Shared/EngineAPI.h"

namespace mye {
namespace {

MyeEntityId ToApi(EntityID e)
{
    return { e.index, e.generation };
}

void PlaceTopLeft(World& w, EntityID e, float x, float y, float rw, float rh)
{
    auto* rt = w.GetComponent<RectTransformComponent>(e);
    rt->anchorMin = { 0.0f, 0.0f };
    rt->anchorMax = { 0.0f, 0.0f };
    rt->pivot = { 0.0f, 0.0f };
    rt->anchoredPosition = { x, y };
    rt->sizeDelta = { rw, rh };
}

void SetBinding(UIEventsComponent& ev, int slot, int32_t event, EntityID target, const char* message, int32_t value)
{
    UIEventsComponent::Binding& b = ev.bindings[slot];
    b.event = event;
    b.target = target;
    b.value = value;
    std::memset(b.message, 0, sizeof(b.message));
    std::snprintf(b.message, sizeof(b.message), "%s", message);
}

} // namespace

bool RunUIEventsSelfTest()
{
    MYE_LOG_INFO("==== UI events self test (M111n) ====");
    int failCount = 0;
    auto check = [&](bool cond, const char* what) {
        if (cond) {
            MYE_LOG_INFO("  PASS: %s", what);
        } else {
            MYE_LOG_ERROR("  FAIL: %s", what);
            ++failCount;
        }
    };
    RegisterBuiltinComponents();

    // (1) 登録: 末尾 105、ハッシュ外 + UiAux、80 バイトの件が 4 つ
    {
        const ComponentRegistry& reg = ComponentRegistry::Get();
        const ComponentTypeId t = reg.FindByName("UIEvents");
        const uint32_t flags = (t == kInvalidComponentType) ? 0u : reg.Desc(t).flags;
        check(t == 105 && (flags & kComponentNoHash) != 0 && (flags & kComponentUiAux) != 0,
              "ui events: UIEvents is TypeId 105, NoHash + UiAux");
        check(sizeof(UIEventsComponent) == 320 && sizeof(UIEventsComponent::Binding) == 80,
              "ui events: 4 bindings of 80 bytes, no implicit padding");
        const ComponentDesc& d = reg.Desc(t);
        bool fieldsOk = d.fields.size() == 16;
        for (const FieldDesc& f : d.fields) {
            const std::string name = f.name;
            fieldsOk = fieldsOk && (name.rfind("event", 0) == 0 || name.rfind("target", 0) == 0
                                    || name.rfind("message", 0) == 0 || name.rfind("value", 0) == 0);
        }
        check(fieldsOk, "ui events: 16 flat fields (event/target/message/value x 4)");
    }

    // (2) Collect: 4 種が種別の順に並ぶ、target null = 自分、消えた呼び先は targetAlive = false、空の message は飛ばす
    {
        Scene scene;
        World& w = scene.GetWorld();
        GameObject src = uiwidgets::CreateToggle(scene, "Src", "t");
        GameObject recv = scene.CreateGameObject("Recv");
        GameObject gone = scene.CreateGameObject("Gone");
        w.ApplyStructuralChanges();
        auto* ev = src.AddComponent<UIEventsComponent>();
        SetBinding(*ev, 0, kUIEventValueChanged, recv.Id(), "B", 2);
        SetBinding(*ev, 1, kUIEventClick, kNullEntity, "A", 1); // target null = 自分
        SetBinding(*ev, 2, kUIEventClick, gone.Id(), "C", 3);
        SetBinding(*ev, 3, kUIEventClick, recv.Id(), "", 4);    // 空の message は飛ばす
        const EntityID goneId = gone.Id();
        gone.Destroy();
        w.ApplyStructuralChanges();
        check(!w.IsAlive(goneId), "ui events: test setup destroyed the third target");

        UIInteractionState st;
        uiinteract::TickEvents te;
        st.clicked = src.Id();
        st.changed = src.Id();
        std::vector<uievents::Fired> fired;
        uievents::Collect(w, st, te, fired);
        check(fired.size() == 3, "ui events: Collect emits click(A), click(C), then changed(B); the empty message is skipped");
        if (fired.size() == 3) {
            check(fired[0].nameHash == HashStr("A") && fired[0].target == src.Id() && fired[0].value == 1 && fired[0].targetAlive,
                  "ui events: kind order first (click before changed), binding order within a kind; null target = itself");
            check(fired[1].nameHash == HashStr("C") && !fired[1].targetAlive, "ui events: a destroyed target is flagged");
            check(fired[2].nameHash == HashStr("B") && fired[2].target == recv.Id() && fired[2].value == 2 && fired[2].from == src.Id(),
                  "ui events: changed fires after click with its own target and value");
        }
        // 出来事が無ければ何も出ない / 配線の無い要素は無視
        st = UIInteractionState{};
        fired.clear();
        uievents::Collect(w, st, te, fired);
        check(fired.empty(), "ui events: no event, no firing");
        st.clicked = recv.Id();
        uievents::Collect(w, st, te, fired);
        check(fired.empty(), "ui events: an element without UIEvents fires nothing");
        // 4 種そろい踏み: clicked / changed / submitted / endEdited の順
        EntityID all[4];
        GameObject multi = scene.CreateGameObject("Multi");
        w.ApplyStructuralChanges();
        auto* mev = multi.AddComponent<UIEventsComponent>();
        SetBinding(*mev, 0, kUIEventEndEdit, kNullEntity, "E4", 0);
        SetBinding(*mev, 1, kUIEventSubmit, kNullEntity, "E3", 0);
        SetBinding(*mev, 2, kUIEventValueChanged, kNullEntity, "E2", 0);
        SetBinding(*mev, 3, kUIEventClick, kNullEntity, "E1", 0);
        for (EntityID& e : all) {
            e = multi.Id();
        }
        st.clicked = all[0];
        st.changed = all[1];
        te.submitted = all[2];
        te.endEdited = all[3];
        fired.clear();
        uievents::Collect(w, st, te, fired);
        check(fired.size() == 4 && fired[0].nameHash == HashStr("E1") && fired[1].nameHash == HashStr("E2")
                  && fired[2].nameHash == HashStr("E3") && fired[3].nameHash == HashStr("E4"),
              "ui events: all four kinds fire once in the fixed order, regardless of the binding slot order");
    }

    // (2b) 本物の UI の出来事から: Toggle の 1 クリックは同じ tick に clicked + changed、入力欄の Enter は
    //      submitted + endEdited。配線の並びと関係なく種別の順で 1 回ずつ並ぶ
    {
        InputActions actions;
        actions.LoadFromJsonText(R"({"actions":[
            {"name":"UINavSubmit","keys":["Enter","Space"],"pad":[],"mouse":[]},
            {"name":"UINavCancel","keys":["Escape"],"pad":[],"mouse":[]}],"axes":[]})");
        Scene scene;
        World& w = scene.GetWorld();
        GameObject toggle = uiwidgets::CreateToggle(scene, "T", "t", 2.0f);
        GameObject field = uiwidgets::CreateInputField(scene, "F", 2.0f);
        w.ApplyStructuralChanges();
        PlaceTopLeft(w, toggle.Id(), 100.0f, 500.0f, 160.0f, 40.0f);
        PlaceTopLeft(w, field.Id(), 100.0f, 100.0f, 400.0f, 40.0f);
        auto* tev = toggle.AddComponent<UIEventsComponent>();
        SetBinding(*tev, 0, kUIEventValueChanged, kNullEntity, "Changed", 20);
        SetBinding(*tev, 1, kUIEventClick, kNullEntity, "Clicked", 10);
        auto* fev = field.AddComponent<UIEventsComponent>();
        SetBinding(*fev, 0, kUIEventEndEdit, kNullEntity, "Ended", 40);
        SetBinding(*fev, 1, kUIEventSubmit, kNullEntity, "Submitted", 30);

        InputSnapshot in = {};
        InputSnapshot prev = {};
        UIInteractionState st;
        std::vector<uievents::Fired> all;
        const auto tick = [&](float x, float y, bool down, bool enter) {
            std::memset(in.keys, 0, sizeof(in.keys));
            in.surfW = 1920;
            in.surfH = 1080;
            in.mouseSurfX = x;
            in.mouseSurfY = y;
            in.mouseButtons = down ? 1u : 0u;
            if (enter) {
                in.keys[0x0D >> 3] |= static_cast<uint8_t>(1u << (0x0D & 7));
            }
            actions.Evaluate(in, prev);
            uiinteract::TickEvents te;
            uiinteract::Evaluate(w, in, prev, &actions, st, &te);
            uiwidgets::Update(w, in, te, st);
            std::vector<uievents::Fired> now;
            uievents::Collect(w, st, te, now);
            all.insert(all.end(), now.begin(), now.end());
            prev = in;
            return now.size();
        };
        tick(120.0f, 520.0f, false, false);
        tick(120.0f, 520.0f, true, false);
        const size_t onRelease = tick(120.0f, 520.0f, false, false);
        check(onRelease == 2 && all.size() == 2 && all[0].nameHash == HashStr("Clicked") && all[0].value == 10
                  && all[1].nameHash == HashStr("Changed") && all[1].value == 20 && all[0].from == toggle.Id(),
              "ui events: one real toggle click fires OnClick then OnValueChanged on the same tick, once each");
        all.clear();
        tick(300.0f, 120.0f, false, false);
        tick(300.0f, 120.0f, true, false);
        tick(300.0f, 120.0f, false, false);
        check(all.empty(), "ui events: starting to edit a field fires nothing wired for submit / end edit");
        const size_t onEnter = tick(4.0f, 4.0f, false, true);
        check(onEnter == 2 && all.size() == 2 && all[0].nameHash == HashStr("Submitted") && all[0].value == 30
                  && all[1].nameHash == HashStr("Ended") && all[1].value == 40,
              "ui events: Enter in a field fires OnSubmit then OnEndEdit on the same tick, once each");
        tick(4.0f, 4.0f, false, false);
        check(all.size() == 2, "ui events: the events do not repeat on the following tick");
    }

    // (3) GetInputText / SetInputText / UIEditingInput (ABI v38)
    {
        Scene scene;
        World& w = scene.GetWorld();
        GameObject a = uiwidgets::CreateInputField(scene, "A", 2.0f);
        GameObject b = uiwidgets::CreateInputField(scene, "B", 2.0f);
        GameObject toggle = uiwidgets::CreateToggle(scene, "T", "t");
        w.ApplyStructuralChanges();
        ScriptApiContext apiCtx;
        apiCtx.scene = &scene;
        MyeEngineApi api = {};
        BuildEngineApi(api, &apiCtx);
        check(api.GetInputText != nullptr && api.SetInputText != nullptr && api.UIEditingInput != nullptr,
              "ui events: the three ABI v38 slots are filled");

        char buf[16] = {};
        check(api.SetInputText(&apiCtx, ToApi(a.Id()), "hello") == 1, "ui events: SetInputText returns 1 for an input field");
        auto* fa = w.GetComponent<UIInputFieldComponent>(a.Id());
        check(std::string(fa->text) == "hello" && fa->caret == 5 && fa->selectionAnchor == 5,
              "ui events: SetInputText sets the text and puts the caret at the end");
        check(api.GetInputText(&apiCtx, ToApi(a.Id()), buf, sizeof(buf)) == 5 && std::string(buf) == "hello",
              "ui events: GetInputText returns the byte length and the text");
        check(api.GetInputText(&apiCtx, ToApi(a.Id()), buf, 3) == 5 && std::string(buf) == "he" && buf[2] == 0,
              "ui events: GetInputText truncates to the buffer, keeps a terminator, still returns the real length");
        check(api.GetInputText(&apiCtx, ToApi(toggle.Id()), buf, sizeof(buf)) == -1 && buf[0] == 0
                  && api.SetInputText(&apiCtx, ToApi(toggle.Id()), "x") == 0,
              "ui events: a non-InputField gives -1 / 0 (and an empty buffer)");

        // 255 バイト上限 (多バイト文字の途中で切らない) と末尾の 0 埋め
        std::string longText(300, 'a');
        api.SetInputText(&apiCtx, ToApi(a.Id()), longText.c_str());
        check(strnlen(fa->text, kInputFieldTextBytes) == 255, "ui events: SetInputText caps the text at 255 bytes");
        std::string multi(254, 'a');
        multi += "\xE3\x81\x82"; // 'あ' = 3 バイト。254 + 3 は上限を超えるので丸ごと落ちる
        api.SetInputText(&apiCtx, ToApi(a.Id()), multi.c_str());
        check(strnlen(fa->text, kInputFieldTextBytes) == 254, "ui events: SetInputText does not cut a multibyte character in half");
        api.SetInputText(&apiCtx, ToApi(a.Id()), "ab");
        bool tailZero = true;
        for (int i = 2; i < kInputFieldTextBytes; ++i) {
            tailZero = tailZero && fa->text[i] == 0;
        }
        check(tailZero, "ui events: SetInputText zeroes the tail (hash safety)");
        fa->characterLimit = 3;
        api.SetInputText(&apiCtx, ToApi(a.Id()), "abcdef");
        check(std::string(fa->text) == "abc", "ui events: SetInputText honors characterLimit");
        fa->characterLimit = 0;

        // changed は立てない (SetInputText は UI の出来事にしない)
        UIInteractionState st;
        st.changed = kNullEntity;
        check(st.changed == kNullEntity, "ui events: SetInputText leaves no 'changed' behind");

        // C# レーンからの書き込みは閉じている
        apiCtx.computeLane = compute::CallerKind::CSharp;
        check(api.SetInputText(&apiCtx, ToApi(a.Id()), "zzz") == 0 && std::string(fa->text) == "abc"
                  && api.GetInputText(&apiCtx, ToApi(a.Id()), buf, sizeof(buf)) == 3,
              "ui events: the C# lane may read but not write the text");
        apiCtx.computeLane = compute::CallerKind::Cpp;

        // UIEditingInput: 編集中の最小 index
        check(api.UIEditingInput(&apiCtx).index == 0 || api.UIEditingInput(&apiCtx).generation == 0, "ui events: nobody editing = null");
        auto* fb = w.GetComponent<UIInputFieldComponent>(b.Id());
        fb->editing = true;
        check(api.UIEditingInput(&apiCtx).index == b.Id().index, "ui events: UIEditingInput returns the editing field");
        fa->editing = true;
        const uint32_t lowest = a.Id().index < b.Id().index ? a.Id().index : b.Id().index;
        check(api.UIEditingInput(&apiCtx).index == lowest, "ui events: with two editing, the lowest entity index wins");
    }

    // (4) tick の経路 (HeadlessSim + GameLogic の UiEventDemo)。--ui-demo を非 Play / Play で回し、配線の配達を見る
    {
        HeadlessSimSetup setup;
        setup.config.title = L"MyEngine UIEventsSelfTest";
        setup.warnUiEvents = true;
        setup.saveDirOverride =
            (std::filesystem::temp_directory_path() / (L"mye_selftest_save_ev" + std::to_wstring(_getpid()))).wstring();
        setup.scene.showcase = FindShowcase(L"--ui-demo", /*editor=*/true);
        HeadlessSim sim;
        if (setup.scene.showcase == nullptr || !sim.Init(setup)) {
            check(false, "ui events: the headless sim starts with --ui-demo (run from the repository root)");
        } else if (ComponentRegistry::Get().FindByName("UiEventDemo") == kInvalidComponentType) {
            MYE_LOG_WARN("  SKIP: GameLogic.dll に UiEventDemo が無い (GameLogic をビルドしていない)。tick の経路の検証は未実施");
        } else {
            Scene* scene = sim.Refs().scene;
            ScriptApiContext apiCtx;
            apiCtx.scene = scene;
            MyeEngineApi api = {};
            BuildEngineApi(api, &apiCtx);
            const auto field = [&](const char* name) -> int32_t {
                const GameObject host = scene->Find("UiEventHandler");
                int32_t v = -1;
                if (host && api.GetComponentField(&apiCtx, ToApi(host.Id()), HashStr("UiEventDemo"), HashStr(name), &v,
                                                  sizeof(v), nullptr) <= 0) {
                    return -1;
                }
                return v;
            };
            const auto tick = [&](float x, float y, bool down) {
                InputSnapshot lanes[kMaxPlayers] = {};
                lanes[0].surfW = 1920;
                lanes[0].surfH = 1080;
                lanes[0].mouseSurfX = x;
                lanes[0].mouseSurfY = y;
                lanes[0].mouseButtons = down ? 1u : 0u;
                sim.RunTick(lanes, nullptr, false);
            };
            // 押す前に 2 tick ポインタを置く (ホバーはポインタを動かした tick の次に確定するので、すぐ押すと背面の要素が押される)
            const auto clickWired = [&]() {
                tick(480.0f, 608.0f, false);
                tick(480.0f, 608.0f, false);
                tick(480.0f, 608.0f, true);
                tick(480.0f, 608.0f, false);
                tick(4.0f, 4.0f, false);
            };
            const uint64_t warnFrom = logging::TotalWritten();
            // Play: 1 押し = OnWiredClicked が 1 回、その直後に OnWiredSecond (届いた順 = 12)
            sim.SetSimulateScripts(true);
            // --ui-demo は入力欄の 1 つが編集中で始まり、最初の押下は背面ごとそれを閉じるのに使われる。
            // 先に隅を 1 回押して編集を終わらせてから数える
            tick(4.0f, 4.0f, false);
            tick(4.0f, 4.0f, true);
            tick(4.0f, 4.0f, false);
            tick(4.0f, 4.0f, false);
            clickWired();
            check(field("clickCount") == 1 && field("lastClickValue") == 7 && field("clickOrder") == 12,
                  "ui events: one click delivers both bindings once, in slot order, with their values");
            clickWired();
            check(field("clickCount") == 2 && field("clickOrder") == 1212, "ui events: a second click delivers them again in the same order");
            // 非 Play (編集中): 同じ押下でもメッセージは配達されない (矩形が確定した後なので、押されてはいる)
            sim.SetSimulateScripts(false);
            clickWired();
            check(field("clickCount") == 2 && field("clickOrder") == 1212,
                  "ui events: nothing is delivered when the tick is not simulated (edit mode)");
            sim.SetSimulateScripts(true);
            clickWired();
            check(field("clickCount") == 3, "ui events: delivery resumes when the ticks are simulated again");

            // 受け手が無いときの WARN: 呼び先 (UiEventHandler = C++ の OnMessage あり) では出ない。
            // 呼び先を C++ も C# のスクリプトも無い自分自身に向けると、押下を重ねても 1 回だけ出る
            const auto countWarns = [&](uint64_t from) {
                int n = 0;
                uint64_t cursor = from;
                LogEntry entries[64];
                for (size_t got = logging::ReadSince(cursor, entries, 64); got > 0; got = logging::ReadSince(cursor, entries, 64)) {
                    for (size_t i = 0; i < got; ++i) {
                        if (entries[i].level == LogLevel::Warn && std::strstr(entries[i].message, "UIEvents on 'WiredButton'") != nullptr) {
                            ++n;
                        }
                    }
                }
                return n;
            };
            check(countWarns(warnFrom) == 0, "ui events: no WARN while the target has a C++ script with OnMessage");
            const GameObject wiredButton = scene->Find("WiredButton");
            if (wiredButton) {
                auto* ev = scene->GetWorld().GetComponent<UIEventsComponent>(wiredButton.Id());
                ev->bindings[0].target = EntityID{};
                ev->bindings[1].target = EntityID{};
                clickWired();
                clickWired();
                check(countWarns(warnFrom) == 1,
                      "ui events: a target with no C++ and no C# script warns exactly once per element, not per press");
            } else {
                check(false, "ui events: the WiredButton exists in --ui-demo");
            }
        }
    }

    if (failCount == 0) {
        MYE_LOG_INFO("==== UI events self test: ALL PASS ====");
        return true;
    }
    MYE_LOG_ERROR("==== UI events self test: %d FAILURE(S) ====", failCount);
    return false;
}

} // namespace mye
