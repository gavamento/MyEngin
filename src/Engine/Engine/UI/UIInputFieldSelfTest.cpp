//====================================================================================
//                          UIInputFieldSelfTest.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          InputField（M111k）の編集規則・表示の配置・Create 構成のヘッドレス回帰テスト
//====================================================================================
#include "Engine/Engine/UI/UISelfTest.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/ComponentRegistry.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/Replay/WorldHasher.h"
#include "Engine/Engine/Scene/Prefab.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Engine/UI/UIInputField.h"
#include "Engine/Engine/UI/UIInteraction.h"
#include "Engine/Engine/UI/UITextShape.h"
#include "Engine/Engine/UI/UIWidgetFactory.h"
#include "Engine/Engine/UI/UIWidgets.h"
#include "Engine/Platform/Input.h"
#include "Engine/Platform/InputActions.h"
#include <nlohmann/json.hpp>

namespace mye {
namespace {

constexpr uint8_t kVkBack = 0x08;
constexpr uint8_t kVkEnter = 0x0D;
constexpr uint8_t kVkEscape = 0x1B;
constexpr uint8_t kVkSpace = 0x20;
constexpr uint8_t kVkEnd = 0x23;
constexpr uint8_t kVkHome = 0x24;
constexpr uint8_t kVkLeft = 0x25;
constexpr uint8_t kVkDown = 0x28;
constexpr uint8_t kVkDelete = 0x2E;

// 1 tick は TickRunner と同じ順 (アクション評価 → Evaluate → Update)。既定キャンバス 1920x1080 をゲーム面
// 1920x1080 で解くので、ポインタの座標はそのままキャンバス座標。keys はその tick に押している VK、chars は
// その tick の文字キュー (InputSnapshot::chars)
struct Driver {
    InputActions* actions = nullptr;
    InputSnapshot in = {};
    InputSnapshot prev = {};
    UIInteractionState st;
    uiinteract::TickEvents ev;

    void Tick(World& w, float x, float y, bool down, std::vector<uint8_t> keys = {}, const char16_t* chars = u"")
    {
        std::memset(in.keys, 0, sizeof(in.keys));
        std::memset(in.chars, 0, sizeof(in.chars));
        in.charCount = 0;
        in.surfW = 1920;
        in.surfH = 1080;
        in.mouseSurfX = x;
        in.mouseSurfY = y;
        in.mouseButtons = down ? 1u : 0u;
        for (const uint8_t vk : keys) {
            in.keys[vk >> 3] |= static_cast<uint8_t>(1u << (vk & 7));
        }
        for (const char16_t* c = chars; *c != 0 && in.charCount < 8; ++c) {
            in.chars[in.charCount++] = static_cast<uint16_t>(*c);
        }
        actions->Evaluate(in, prev);
        ev = uiinteract::TickEvents{};
        uiinteract::Evaluate(w, in, prev, actions, st, &ev);
        uiwidgets::Update(w, in, ev, st);
        prev = in;
    }
    void Idle(World& w, int ticks)
    {
        for (int i = 0; i < ticks; ++i) {
            Tick(w, 4.0f, 4.0f, false);
        }
    }
    void Click(World& w, float x, float y)
    {
        Tick(w, x, y, false);
        Tick(w, x, y, true);
        Tick(w, x, y, false);
    }
    void Type(World& w, const char16_t* chars)
    {
        Tick(w, 4.0f, 4.0f, false, {}, chars);
    }
    void Press(World& w, uint8_t vk)
    {
        Tick(w, 4.0f, 4.0f, false, { vk });
        Tick(w, 4.0f, 4.0f, false);
    }
};

void PlaceTopLeft(World& w, EntityID e, float x, float y, float rw, float rh)
{
    auto* rt = w.GetComponent<RectTransformComponent>(e);
    rt->anchorMin = { 0.0f, 0.0f };
    rt->anchorMax = { 0.0f, 0.0f };
    rt->pivot = { 0.0f, 0.0f };
    rt->anchoredPosition = { x, y };
    rt->sizeDelta = { rw, rh };
}

bool Approx(float a, float b, float eps = 1e-3f)
{
    return std::fabs(a - b) < eps;
}

// text / originalText の終端より後ろが全部 0 か
bool TailsAreZero(const UIInputFieldComponent& f)
{
    const auto tailZero = [](const char* s) {
        const size_t len = strnlen(s, kInputFieldTextBytes);
        for (size_t i = len; i < static_cast<size_t>(kInputFieldTextBytes); ++i) {
            if (s[i] != 0) {
                return false;
            }
        }
        return true;
    };
    return tailZero(f.text) && tailZero(f.originalText);
}

// 1 つの World に入力欄 A / B (y 100 / 300) と Toggle (y 500) を置いた試験場
struct Bench {
    Scene scene;
    EntityID a = kNullEntity;
    EntityID b = kNullEntity;
    EntityID toggle = kNullEntity;

    Bench()
    {
        World& w = scene.GetWorld();
        a = uiwidgets::CreateInputField(scene, "A", 2.0f).Id();
        b = uiwidgets::CreateInputField(scene, "B", 2.0f).Id();
        toggle = uiwidgets::CreateToggle(scene, "T", "toggle", 2.0f).Id();
        w.ApplyStructuralChanges();
        PlaceTopLeft(w, a, 100.0f, 100.0f, 400.0f, 40.0f);
        PlaceTopLeft(w, b, 100.0f, 300.0f, 400.0f, 40.0f);
        PlaceTopLeft(w, toggle, 100.0f, 500.0f, 160.0f, 40.0f);
    }
    World& W() { return scene.GetWorld(); }
    UIInputFieldComponent& F(EntityID e) { return *W().GetComponent<UIInputFieldComponent>(e); }
    std::string TextOf(EntityID e) { return F(e).text; }
    // 入力欄 A の中心 / B の中心 / Toggle の四角
    static constexpr float kAx = 300.0f, kAy = 120.0f, kBx = 300.0f, kBy = 320.0f, kTx = 120.0f, kTy = 520.0f;
};

} // namespace

bool RunUIInputFieldSelfTest()
{
    MYE_LOG_INFO("==== UI input field self test (M111k) ====");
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

    // Space を UINavSubmit に含める (実際の assets\input\actions.json と同じ。編集中の Space が文字になることの検査)
    InputActions actions;
    const bool actionsLoaded = actions.LoadFromJsonText(R"({"actions":[
        {"name":"UINavUp","keys":["Up"],"pad":[],"mouse":[]},
        {"name":"UINavDown","keys":["Down"],"pad":[],"mouse":[]},
        {"name":"UINavLeft","keys":["Left"],"pad":[],"mouse":[]},
        {"name":"UINavRight","keys":["Right"],"pad":[],"mouse":[]},
        {"name":"UINavSubmit","keys":["Enter","Space"],"pad":[],"mouse":[]},
        {"name":"UINavCancel","keys":["Escape"],"pad":[],"mouse":[]}],"axes":[]})");
    check(actionsLoaded, "input field: the navigation action map for the tests loads");

    // (1) 登録: ハッシュ対象 + UiAux、TypeId は末尾 (104)
    {
        const ComponentRegistry& reg = ComponentRegistry::Get();
        const ComponentTypeId t = reg.FindByName("UIInputField");
        const uint32_t flags = (t == kInvalidComponentType) ? 0xFFFFFFFFu : reg.Desc(t).flags;
        check(t == 104 && (flags & kComponentNoHash) == 0 && (flags & kComponentUiAux) != 0,
              "input field: UIInputField is TypeId 104, hashed, UiAux");
        check(sizeof(UIInputFieldComponent) == 600, "input field: the component has no implicit padding (600 bytes)");
    }

    // (2) 開始: 押下で editing、originalText = text、キャレットは末尾、フォーカスを取る。開始 tick の文字は読まない
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        uiinput::AssignText(bn.F(bn.a).text, "hello");
        d.Tick(bn.W(), bn.kAx, bn.kAy, false);
        d.Tick(bn.W(), bn.kAx, bn.kAy, true, {}, u"X");
        const UIInputFieldComponent& f = bn.F(bn.a);
        check(f.editing && d.st.focused == bn.a && std::string(f.originalText) == "hello" && f.caret == 5
                  && f.selectionAnchor == 5,
              "input field: pressing the field starts editing (original = text, caret at the end, focus taken)");
        check(bn.TextOf(bn.a) == "hello", "input field: a character on the starting tick is not typed");
        d.Tick(bn.W(), bn.kAx, bn.kAy, false);
        check(f.editing, "input field: releasing the mouse on the field keeps editing");
    }

    // (3) 挿入・changed・選択の置き換え
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Type(bn.W(), u"ab");
        check(bn.TextOf(bn.a) == "ab" && bn.F(bn.a).caret == 2 && d.st.changed == bn.a,
              "input field: characters are inserted at the caret and 'changed' is raised on that tick");
        d.Tick(bn.W(), 4.0f, 4.0f, false);
        check(d.st.changed == kNullEntity, "input field: 'changed' is only raised on the tick the text changed");
        bn.F(bn.a).caret = 1;
        bn.F(bn.a).selectionAnchor = 0;
        d.Type(bn.W(), u"Z");
        check(bn.TextOf(bn.a) == "Zb" && bn.F(bn.a).caret == 1 && bn.F(bn.a).selectionAnchor == 1,
              "input field: typing over a selection replaces it");
        d.Type(bn.W(), u"あい");
        check(bn.TextOf(bn.a) == "Zあいb" && bn.F(bn.a).caret == 3, "input field: multi-byte characters are inserted whole");
    }

    // (4) Backspace / Delete / ← / → / Home / End
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Type(bn.W(), u"abcdef");
        d.Press(bn.W(), kVkBack);
        check(bn.TextOf(bn.a) == "abcde" && bn.F(bn.a).caret == 5, "input field: Backspace deletes before the caret");
        d.Press(bn.W(), kVkLeft);
        d.Press(bn.W(), kVkLeft);
        check(bn.F(bn.a).caret == 3, "input field: Left moves the caret");
        d.Press(bn.W(), kVkDelete);
        check(bn.TextOf(bn.a) == "abce" && bn.F(bn.a).caret == 3, "input field: Delete deletes after the caret");
        d.Press(bn.W(), kVkHome);
        check(bn.F(bn.a).caret == 0, "input field: Home moves to the start");
        d.Press(bn.W(), kVkBack);
        check(bn.TextOf(bn.a) == "abce", "input field: Backspace at the start does nothing");
        d.Press(bn.W(), kVkEnd);
        check(bn.F(bn.a).caret == 4, "input field: End moves to the end");
        d.Press(bn.W(), 0x27); // Right at the end
        check(bn.F(bn.a).caret == 4, "input field: Right at the end does nothing");
        bn.F(bn.a).selectionAnchor = 1;
        bn.F(bn.a).caret = 3;
        d.Press(bn.W(), kVkBack);
        check(bn.TextOf(bn.a) == "ae" && bn.F(bn.a).caret == 1, "input field: Backspace deletes a selection");
    }

    // (5) キーリピート: 押した tick に 1 回、30 tick 後から 3 tick ごと。離すと止まる
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        uiinput::AssignText(bn.F(bn.a).text, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ");
        d.Click(bn.W(), bn.kAx, bn.kAy);
        const size_t start = bn.TextOf(bn.a).size();
        std::vector<size_t> lengths;
        for (int t = 0; t < 40; ++t) {
            d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkBack });
            lengths.push_back(bn.TextOf(bn.a).size());
        }
        // t = 0 でエッジ (1 文字)、t = 30 で最初のリピート、以後 33 / 36 / 39
        check(lengths[0] == start - 1 && lengths[29] == start - 1 && lengths[30] == start - 2
                  && lengths[32] == start - 2 && lengths[33] == start - 3 && lengths[36] == start - 4
                  && lengths[39] == start - 5,
              "input field: key repeat waits 30 ticks, then fires every 3 ticks");
        const size_t held = bn.TextOf(bn.a).size();
        d.Idle(bn.W(), 10);
        check(bn.TextOf(bn.a).size() == held && bn.F(bn.a).repeatKey == 0,
              "input field: releasing the key stops the repeat");
    }

    // (6) Enter / Escape
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Type(bn.W(), u"xyz");
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkEnter });
        check(!bn.F(bn.a).editing && bn.TextOf(bn.a) == "xyz" && d.ev.submitted == bn.a && d.ev.endEdited == bn.a
                  && d.st.clicked == kNullEntity,
              "input field: Enter submits (OnSubmit + OnEndEdit), keeps the text, and is not a UI click");
        d.Tick(bn.W(), 4.0f, 4.0f, false);

        // Escape: restoreOnEscape (既定) は編集開始時の値へ戻す
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Type(bn.W(), u"123");
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkEscape });
        check(!bn.F(bn.a).editing && bn.TextOf(bn.a) == "xyz" && d.ev.endEdited == bn.a && d.ev.submitted == kNullEntity
                  && d.st.changed == bn.a,
              "input field: Escape restores the original text (changed raised) and ends editing without a submit");
        d.Tick(bn.W(), 4.0f, 4.0f, false);

        // restoreOnEscape = false は入力したまま終わる
        bn.F(bn.a).restoreOnEscape = false;
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Type(bn.W(), u"123");
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkEscape });
        check(!bn.F(bn.a).editing && bn.TextOf(bn.a) == "xyz123", "input field: Escape keeps the text when restoreOnEscape is off");

        // 複数行: Enter で確定 (1) と Enter で改行 (2)
        d.Tick(bn.W(), 4.0f, 4.0f, false);
        bn.F(bn.a).lineType = kInputLineMultiSubmit;
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkEnter });
        check(!bn.F(bn.a).editing && d.ev.submitted == bn.a, "input field: multi line (Enter submits) confirms on Enter");
        d.Tick(bn.W(), 4.0f, 4.0f, false);
        bn.F(bn.a).lineType = kInputLineMultiNewline;
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkEnter });
        check(bn.F(bn.a).editing && bn.TextOf(bn.a) == "xyz123\n" && d.ev.submitted == kNullEntity,
              "input field: multi line (Enter inserts a new line) inserts a newline and keeps editing");
    }

    // (7) 内容の種類
    {
        const auto typed = [&](int32_t contentType, const char16_t* chars) {
            Bench bn;
            Driver d;
            d.actions = &actions;
            bn.F(bn.a).contentType = contentType;
            d.Click(bn.W(), bn.kAx, bn.kAy);
            d.Type(bn.W(), chars);
            return bn.TextOf(bn.a);
        };
        check(typed(kInputContentInteger, u"-1a2-3") == "-123", "input field: integer accepts digits and one leading '-'");
        check(typed(kInputContentInteger, u"1.5 ") == "15", "input field: integer rejects '.' and spaces");
        check(typed(kInputContentDecimal, u"1.2.3") == "1.23", "input field: decimal accepts one '.'");
        check(typed(kInputContentDecimal, u"a-1.5") == "-1.5", "input field: decimal accepts a leading '-' and digits");
        check(typed(kInputContentAlphanumeric, u"a b-1あ") == "ab1", "input field: alphanumeric accepts ASCII letters and digits only");
        check(typed(kInputContentStandard, u"a b-1あ") == "a b-1あ", "input field: standard accepts everything");
        // '-' は先頭にだけ。先頭に '-' があるときは、先頭へ戻っても重ねて入れない
        {
            Bench bn;
            Driver d;
            d.actions = &actions;
            bn.F(bn.a).contentType = kInputContentInteger;
            d.Click(bn.W(), bn.kAx, bn.kAy);
            d.Type(bn.W(), u"-5");
            d.Press(bn.W(), kVkHome);
            d.Type(bn.W(), u"-");
            check(bn.TextOf(bn.a) == "-5", "input field: integer does not take a second leading '-'");
        }
        // パスワード: text は実際の文字、表示は '*'
        {
            Bench bn;
            Driver d;
            d.actions = &actions;
            bn.F(bn.a).contentType = kInputContentPassword;
            d.Click(bn.W(), bn.kAx, bn.kAy);
            d.Type(bn.W(), u"pass1");
            std::string display;
            uiinput::BuildDisplayText(bn.F(bn.a), display);
            check(bn.TextOf(bn.a) == "pass1" && display == std::string("*****") + "\x01",
                  "input field: a password keeps the real text and displays '*' per character");
        }
    }

    // (8) 文字数の上限と 255 バイト
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        bn.F(bn.a).characterLimit = 3;
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Type(bn.W(), u"abcde");
        check(bn.TextOf(bn.a) == "abc", "input field: the character limit drops the rest");
        d.Press(bn.W(), kVkHome);
        d.Type(bn.W(), u"Z");
        check(bn.TextOf(bn.a) == "abc", "input field: the character limit also stops insertion in the middle");
        bn.F(bn.a).selectionAnchor = 3;
        bn.F(bn.a).caret = 1;
        d.Type(bn.W(), u"Z");
        check(bn.TextOf(bn.a) == "aZ", "input field: replacing a selection counts the removed characters");

        Bench b2;
        Driver d2;
        d2.actions = &actions;
        d2.Click(b2.W(), b2.kAx, b2.kAy);
        for (int i = 0; i < 14; ++i) {
            d2.Type(b2.W(), u"あああああああ"); // 7 文字 × 3 バイト
        }
        const UIInputFieldComponent& f2 = b2.F(b2.a);
        check(strlen(f2.text) == 255 && uiinput::CodePointCount(f2.text) == 85 && TailsAreZero(f2),
              "input field: the 255 byte limit holds whole characters (85 x 3 bytes) with a zero tail");
        // 254 バイトまで ASCII、続く 3 バイト文字は途中まで書かず捨て、1 バイト文字は入る
        Bench b3;
        Driver d3;
        d3.actions = &actions;
        d3.Click(b3.W(), b3.kAx, b3.kAy);
        uiinput::AssignText(b3.F(b3.a).text, std::string(254, 'a').c_str());
        b3.F(b3.a).caret = b3.F(b3.a).selectionAnchor = 254;
        d3.Type(b3.W(), u"あb");
        check(b3.TextOf(b3.a) == std::string(254, 'a') + "b" && TailsAreZero(b3.F(b3.a)),
              "input field: a multi-byte character that does not fit is dropped whole, a 1 byte one still fits");
    }

    // (9) 尾部ゼロ: 編集・Escape での復元・AssignText のどれの後でも、text / originalText の終端より後ろは全部 0
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        // 残骸のある text から始める (Inspector や古いデータが書いた場合)
        uiinput::AssignText(bn.F(bn.a).text, "garbage");
        std::memset(bn.F(bn.a).text + 3, 'X', 100);
        std::memset(bn.F(bn.a).text + 3, 0, 1); // "gar" + NUL + 残骸
        d.Click(bn.W(), bn.kAx, bn.kAy);
        check(TailsAreZero(bn.F(bn.a)) && bn.TextOf(bn.a) == "gar", "input field: starting an edit cleans the tails of text and originalText");
        d.Type(bn.W(), u"12345");
        d.Press(bn.W(), kVkBack);
        d.Press(bn.W(), kVkBack);
        check(TailsAreZero(bn.F(bn.a)), "input field: the tail is zero after typing and Backspace");
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkEscape });
        check(TailsAreZero(bn.F(bn.a)) && bn.TextOf(bn.a) == "gar", "input field: the tail is zero after Escape restores");
        char buf[kInputFieldTextBytes];
        std::memset(buf, 'Q', sizeof(buf));
        uiinput::AssignText(buf, "ok");
        bool zero = true;
        for (size_t i = 2; i < sizeof(buf); ++i) {
            zero = zero && buf[i] == 0;
        }
        const std::string tooLong(400, 'b');
        const size_t n = uiinput::AssignText(buf, tooLong.c_str());
        check(zero && n == 255 && buf[255] == 0, "input field: AssignText zero-fills and truncates to 255 bytes");
    }

    // (10) 編集中の Space は文字で、UINavSubmit / フォーカス移動 / クリックは起きない
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkSpace }, u" ");
        check(bn.TextOf(bn.a) == " " && bn.F(bn.a).editing && d.st.clicked == kNullEntity,
              "input field: while editing, Space is a character and not a Submit");
        d.Tick(bn.W(), 4.0f, 4.0f, false);
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkDown });
        check(d.st.focused == bn.a && bn.F(bn.a).editing, "input field: while editing, Down does not move the focus");
        d.Tick(bn.W(), 4.0f, 4.0f, false);
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkLeft });
        check(bn.F(bn.a).caret == 0 && d.st.focused == bn.a, "input field: while editing, Left moves the caret, not the focus");
        // 編集していないとき (確定した後) は、Down で隣へフォーカスが移る
        d.Tick(bn.W(), 4.0f, 4.0f, false);
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkEnter });
        d.Tick(bn.W(), 4.0f, 4.0f, false);
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkDown });
        check(d.st.focused != bn.a && !bn.F(bn.a).editing, "input field: after ending the edit, the navigation works again");
    }

    // (11) フォーカス中の Submit で始まる (開始した tick の Enter は確定にならない)。次の Enter で確定
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        d.Tick(bn.W(), 4.0f, 4.0f, false);
        d.st.focused = bn.a;
        uiinput::AssignText(bn.F(bn.a).text, "go");
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkEnter });
        check(bn.F(bn.a).editing && d.ev.submitted == kNullEntity && bn.F(bn.a).caret == 2,
              "input field: Submit on the focused field starts editing (the starting Enter is not a confirm)");
        d.Tick(bn.W(), 4.0f, 4.0f, false);
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkEnter });
        check(!bn.F(bn.a).editing && d.ev.submitted == bn.a, "input field: the next Enter confirms");
    }

    // (12) 終了: 他のウィジェットを押す / フォーカス移動 / 空き地を押す。別の入力欄を押せば、そちらが始まる
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Type(bn.W(), u"keep");
        d.Click(bn.W(), bn.kTx, bn.kTy);
        check(!bn.F(bn.a).editing && bn.TextOf(bn.a) == "keep", "input field: pressing another widget ends editing and keeps the text");
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Tick(bn.W(), 1800.0f, 1000.0f, true);
        check(!bn.F(bn.a).editing && d.ev.endEdited == bn.a, "input field: pressing empty space ends editing (OnEndEdit)");
        d.Tick(bn.W(), 1800.0f, 1000.0f, false);
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Click(bn.W(), bn.kBx, bn.kBy);
        check(!bn.F(bn.a).editing && bn.F(bn.b).editing && d.st.focused == bn.b,
              "input field: pressing another input field moves the editing to it");
        // 編集中の欄を押し直しても終わらない (キャレット移動は sub-12)
        d.Click(bn.W(), bn.kBx, bn.kBy);
        check(bn.F(bn.b).editing, "input field: pressing the editing field again keeps editing");
        // 編集中に無効になった欄は終わる
        bn.W().GetComponent<UISelectableComponent>(bn.b)->interactable = false;
        d.Tick(bn.W(), 4.0f, 4.0f, false);
        check(!bn.F(bn.b).editing, "input field: a field that stops being interactable ends editing");
    }

    // (13) 読み取り専用: 編集は受けないがキャレットは動く
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        bn.F(bn.a).readOnly = true;
        uiinput::AssignText(bn.F(bn.a).text, "ro");
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Type(bn.W(), u"x");
        d.Press(bn.W(), kVkBack);
        d.Press(bn.W(), kVkLeft);
        check(bn.TextOf(bn.a) == "ro" && bn.F(bn.a).editing && bn.F(bn.a).caret == 1,
              "input field: read only ignores typing and deletion but moves the caret");
    }

    // (14) ハッシュ: text はハッシュに載る。同じ入力列は同じハッシュ
    {
        const auto run = [&](const char16_t* chars) {
            Bench bn;
            Driver d;
            d.actions = &actions;
            d.Click(bn.W(), bn.kAx, bn.kAy);
            d.Type(bn.W(), chars);
            d.Press(bn.W(), kVkBack);
            d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkEnter });
            return HashWorld(bn.W());
        };
        const uint64_t h1 = run(u"name");
        check(h1 == run(u"name"), "input field: the same input script gives the same world hash");
        check(h1 != run(u"nome"), "input field: the typed text is part of the world hash");
        Bench bn;
        const uint64_t before = HashWorld(bn.W());
        bn.F(bn.a).text[0] = 'q';
        check(before != HashWorld(bn.W()), "input field: UIInputField.text is hashed");
    }

    // (15) 配置: キャレット位置は組版 (Measure) の幅と一致し、スクロールは「キャレットが見える最小」
    {
        const UITextStyleComponent style = uiinput::DisplayStyle(nullptr);
        const uitext::AdvanceSource adv = uitext::SimAdvanceSource(AssetID{});
        uitext::ShapedText scratch;
        UIInputFieldComponent f;
        uiinput::AssignText(f.text, "Hello World, how are you");
        f.editing = true;
        std::string display;
        uiinput::BuildDisplayText(f, display);
        bool caretMatches = true;
        for (int32_t c = 0; c <= 24; c += 3) {
            f.caret = f.selectionAnchor = c;
            uiinput::View v;
            uiinput::LayoutView(f, display, style, 2.0f, 4000.0f, 40.0f, 0, adv, scratch, v);
            const std::string prefix(f.text, uiinput::ByteOffsetOf(f.text, c));
            caretMatches = caretMatches && Approx(v.caretX, uitext::Measure(prefix.c_str(), 2.0f, style, false, 0.0f).w)
                && Approx(v.scrollX, 0.0f);
        }
        check(caretMatches, "input field: the caret x equals the shaped width of the text before it (no scroll when it fits)");

        f.caret = f.selectionAnchor = 24;
        uiinput::View end;
        uiinput::LayoutView(f, display, style, 2.0f, 100.0f, 40.0f, 0, adv, scratch, end);
        check(end.scrollX > 0.0f && Approx(end.caretX + f.caretWidth - end.scrollX, 100.0f),
              "input field: a single line scrolls left by the least amount that keeps the caret visible");
        f.caret = f.selectionAnchor = 0;
        uiinput::View start;
        uiinput::LayoutView(f, display, style, 2.0f, 100.0f, 40.0f, 0, adv, scratch, start);
        check(Approx(start.scrollX, 0.0f), "input field: the caret at the start shows the start of the text");
        f.editing = false;
        f.caret = f.selectionAnchor = 24;
        uiinput::View idle;
        uiinput::LayoutView(f, display, style, 2.0f, 100.0f, 40.0f, 0, adv, scratch, idle);
        check(Approx(idle.scrollX, 0.0f) && idle.selection.empty(), "input field: a field that is not editing neither scrolls nor selects");

        // 選択: 1 枚の矩形 [x(2), x(5))
        f.editing = true;
        f.selectionAnchor = 2;
        f.caret = 5;
        uiinput::View sel;
        uiinput::LayoutView(f, display, style, 2.0f, 4000.0f, 40.0f, 0, adv, scratch, sel);
        const float x2 = uitext::Measure("He", 2.0f, style, false, 0.0f).w;
        const float x5 = uitext::Measure("Hello", 2.0f, style, false, 0.0f).w;
        check(sel.selection.size() == 1 && Approx(sel.selection[0].x, x2) && Approx(sel.selection[0].w, x5 - x2),
              "input field: a selection is one rectangle from the first to the last selected character");

        // 複数行: 改行で終わる文字のキャレットは次の行の頭。矩形より高ければ「キャレットの行が見える最小の上ずらし」
        UIInputFieldComponent m;
        m.lineType = kInputLineMultiNewline;
        m.editing = true;
        uiinput::AssignText(m.text, "ab\ncd\n");
        m.caret = m.selectionAnchor = 6;
        std::string mdisp;
        uiinput::BuildDisplayText(m, mdisp);
        uiinput::View mv;
        uiinput::LayoutView(m, mdisp, style, 2.0f, 400.0f, 40.0f, 0, adv, scratch, mv);
        check(Approx(mv.caretX, 0.0f) && Approx(mv.caretY, 2.0f * mv.lineH) && Approx(mv.scrollY, 3.0f * mv.lineH - 40.0f),
              "input field: a trailing newline puts the caret on the next line, and the view scrolls up to keep it visible");
        m.caret = m.selectionAnchor = 1;
        uiinput::LayoutView(m, mdisp, style, 2.0f, 400.0f, 40.0f, 0, adv, scratch, mv);
        check(Approx(mv.caretY, 0.0f) && Approx(mv.scrollY, 0.0f), "input field: a caret on the first line shows the top");
    }

    // (16) Create > UI > Input Field の子構成とプレハブ往復 (EntityRef が各インスタンスの子へ付け替わる)
    {
        Scene base;
        const EntityID baseRoot = uiwidgets::CreateInputField(base, "PfInput").Id();
        World& bw = base.GetWorld();
        bw.ApplyStructuralChanges();
        const auto* bf = bw.GetComponent<UIInputFieldComponent>(baseRoot);
        const auto* brt = bw.GetComponent<RectTransformComponent>(baseRoot);
        const auto* bel = bw.GetComponent<UIElementComponent>(baseRoot);
        bool structure = bf != nullptr && brt != nullptr && bel != nullptr && bw.GetComponent<UISelectableComponent>(baseRoot) != nullptr
            && brt->sizeDelta.x == 160.0f && brt->sizeDelta.y == 30.0f && bel->kind == 0;
        if (structure) {
            const auto* text = bw.GetComponent<UIElementComponent>(bf->textGraphic);
            const auto* ph = bw.GetComponent<UIElementComponent>(bf->placeholder);
            structure = text != nullptr && ph != nullptr && text->kind == 1 && ph->kind == 1
                && bw.GetParent(bf->textGraphic) == baseRoot && bw.GetParent(bf->placeholder) == baseRoot
                && bw.GetComponent<UITextStyleComponent>(bf->textGraphic) != nullptr
                && bw.GetComponent<UITextStyleComponent>(bf->placeholder) != nullptr
                && ph->color.w < text->color.w && text->text[0] == '\0' && ph->text[0] != '\0';
        }
        check(structure, "input field: Create builds a white 160x30 root with Text and Placeholder children (both with UITextStyle)");

        PrefabLibrary lib;
        const nlohmann::json local = Prefab::ExtractLocal(base, baseRoot);
        const std::wstring path = (std::filesystem::temp_directory_path() / L"mye_selftest_ui_inputfield.prefab.json").wstring();
        const uint64_t hash = lib.Register(path, "inputfield", local);
        Scene inst;
        const uint64_t r1 = Prefab::Instantiate(inst, lib, hash, 0);
        const uint64_t r2 = Prefab::Instantiate(inst, lib, hash, 0);
        World& w = inst.GetWorld();
        w.ApplyStructuralChanges();
        const EntityID e1 = inst.FindByFileId(r1).Id();
        const EntityID e2 = inst.FindByFileId(r2).Id();
        bool ok = r1 != 0 && r2 != 0 && !e1.IsNull() && !e2.IsNull() && e1 != e2;
        for (const EntityID e : { e1, e2 }) {
            if (!ok) {
                break;
            }
            const auto* f = w.GetComponent<UIInputFieldComponent>(e);
            ok = f != nullptr && !f->textGraphic.IsNull() && !f->placeholder.IsNull()
                && w.IsAlive(f->textGraphic) && w.IsAlive(f->placeholder)
                && w.GetParent(f->textGraphic) == e && w.GetParent(f->placeholder) == e && f->textGraphic != f->placeholder;
        }
        check(ok, "input field: each prefab instance points textGraphic / placeholder at its own children");
    }

    if (failCount == 0) {
        MYE_LOG_INFO("==== UI input field self test: ALL PASS ====");
        return true;
    }
    MYE_LOG_ERROR("==== UI input field self test: %d FAILURE(S) ====", failCount);
    return false;
}

} // namespace mye
