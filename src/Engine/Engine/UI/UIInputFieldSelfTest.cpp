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
constexpr uint8_t kVkShift = 0x10;
constexpr uint8_t kVkCtrl = 0x11;
constexpr uint8_t kVkAlt = 0x12;
constexpr uint8_t kVkSpace = 0x20;
constexpr uint8_t kVkEnd = 0x23;
constexpr uint8_t kVkHome = 0x24;
constexpr uint8_t kVkLeft = 0x25;
constexpr uint8_t kVkUp = 0x26;
constexpr uint8_t kVkRight = 0x27;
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
    // 修飾キーを押したままキーを 1 回押す (Shift + ← や Ctrl + A)
    void PressWith(World& w, uint8_t mod, uint8_t vk)
    {
        Tick(w, 4.0f, 4.0f, false, { mod, vk });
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
        // 既にある '-' の前へは数字も '.' も入らない ('-' が途中へ押し出されない。PR #10 の Codex 指摘)
        {
            const auto beforeMinus = [&](int contentType, const char16_t* chars) {
                Bench bn;
                Driver d;
                d.actions = &actions;
                bn.F(bn.a).contentType = contentType;
                d.Click(bn.W(), bn.kAx, bn.kAy);
                d.Type(bn.W(), u"-1");
                d.Press(bn.W(), kVkHome);
                d.Type(bn.W(), chars);
                d.Press(bn.W(), kVkEnd);
                d.Type(bn.W(), u"2");
                return bn.TextOf(bn.a);
            };
            check(beforeMinus(kInputContentInteger, u"2") == "-12", "input field: integer rejects a digit before the leading '-'");
            check(beforeMinus(kInputContentDecimal, u"3.") == "-12", "input field: decimal rejects a digit or '.' before the leading '-'");
            // 選択で '-' ごと消すなら先頭でも入る ("-1" を全選択して "5")
            Bench bn;
            Driver d;
            d.actions = &actions;
            bn.F(bn.a).contentType = kInputContentInteger;
            d.Click(bn.W(), bn.kAx, bn.kAy);
            d.Type(bn.W(), u"-1");
            bn.F(bn.a).selectionAnchor = 0;
            bn.F(bn.a).caret = 2;
            d.Type(bn.W(), u"5");
            check(bn.TextOf(bn.a) == "5", "input field: replacing a selection that holds the '-' accepts a digit at the start");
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

    // (17) マウス: 押した位置 → キャレット (1 行・スクロールあり)。文字の要素の左上は Resolve の結果から引く
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        const UITextStyleComponent style = uiinput::DisplayStyle(nullptr);
        uiinput::AssignText(bn.F(bn.a).text, "hello world");
        const UIInputFieldComponent& f = bn.F(bn.a);
        d.Tick(bn.W(), 500.0f, bn.kAy, false);
        uiwidgets::PointerInRect probe;
        const bool resolved = uiwidgets::PointerInElement(bn.W(), d.in, f.textGraphic, probe);
        const float originX = 500.0f - probe.x;
        const auto xOf = [&](const char* prefix) { return originX + uitext::Measure(prefix, 2.0f, style, false, 0.0f).w; };
        check(resolved && originX > 100.0f && originX < 130.0f, "input field: the text rect origin resolves inside the field");

        d.Click(bn.W(), xOf("hel") + 1.0f, bn.kAy);
        check(f.editing && f.caret == 3 && f.selectionAnchor == 3, "input field: pressing the field puts the caret on the nearest boundary (left half)");
        d.Idle(bn.W(), 2);
        d.Click(bn.W(), xOf("hel") + 11.0f, bn.kAy);
        check(f.caret == 4 && f.selectionAnchor == 4, "input field: pressing on the right half of a character puts the caret after it");
        d.Idle(bn.W(), 2);
        d.Click(bn.W(), originX - 5.0f, bn.kAy);
        check(f.caret == 0, "input field: pressing left of the text puts the caret at the start");
        d.Idle(bn.W(), 2);
        d.Click(bn.W(), 490.0f, bn.kAy);
        check(f.caret == 11, "input field: pressing right of the text puts the caret at the end");

        // 長い文字: 編集中は末尾のキャレットが見える分だけ左へスクロールしている。見えている位置を押せる
        d.Idle(bn.W(), 2);
        uiinput::AssignText(bn.F(bn.a).text, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ");
        bn.F(bn.a).caret = bn.F(bn.a).selectionAnchor = 36;
        uiinput::View v;
        uitext::ShapedText scratch;
        std::string display;
        uiinput::BuildDisplayText(f, display);
        const int32_t textAlign = bn.W().GetComponent<UIElementComponent>(f.textGraphic)->align;
        uiinput::LayoutView(f, display, style, 2.0f, probe.w, probe.h, textAlign, uitext::SimAdvanceSource(AssetID{}), scratch, v);
        check(v.scrollX > 100.0f, "input field: a long text is scrolled while the caret is at the end");
        const float shown = originX + 5.0f * 16.0f + 1.0f; // 画面上で左から 5 文字目の境界の少し右
        d.Click(bn.W(), shown, bn.kAy);
        const int32_t expect = static_cast<int32_t>((5.0f * 16.0f + 1.0f + v.scrollX) / 16.0f + 0.5f);
        check(f.caret == expect && f.selectionAnchor == expect,
              "input field: pressing a scrolled single line reads the position as shown (scroll added)");
    }

    // (17b) ScrollRect の中の InputField: ドラッグは祖先の ScrollRect へ渡らず、文字の選択を伸ばし続ける
    //       (Unity の InputField は IDragHandler を持つ。PR #10 の Codex 指摘)。Toggle なら渡る (UIScrollSelfTest)
    {
        Scene sc;
        const EntityID root = uiwidgets::CreateScrollView(sc, "Scroll").Id();
        World& w = sc.GetWorld();
        w.ApplyStructuralChanges();
        GameObject content(&w, w.GetComponent<UIScrollRectComponent>(root)->content);
        GameObject field = uiwidgets::CreateInputField(sc, "InnerField", 2.0f);
        w.ApplyStructuralChanges();
        PlaceTopLeft(w, field.Id(), 10.0f, 10.0f, 340.0f, 40.0f);
        field.SetParent(content);
        w.ApplyStructuralChanges();
        auto& f = *w.GetComponent<UIInputFieldComponent>(field.Id());
        uiinput::AssignText(f.text, "abcdefghijklmnop");
        check(uiwidgets::DragScrollTarget(w, field.Id()) == kNullEntity,
              "input field: a field inside a scroll rect keeps its own drag (DragScrollTarget is null)");
        Driver d;
        d.actions = &actions;
        d.Tick(w, 830.0f, 430.0f, false);
        d.Tick(w, 830.0f, 430.0f, true);
        d.Tick(w, 900.0f, 430.0f, true); // 閾値 (10) を越える
        d.Tick(w, 980.0f, 430.0f, true);
        const UIScrollRectComponent& sr = *w.GetComponent<UIScrollRectComponent>(root);
        check(d.st.pressed == field.Id() && sr.dragging == 0 && sr.position.x == 0.0f && sr.position.y == 0.0f,
              "input field: dragging inside a scroll rect does not hand the press to the scroll rect");
        check(f.editing && f.caret > f.selectionAnchor,
              "input field: dragging inside a scroll rect extends the text selection");
        d.Tick(w, 980.0f, 430.0f, false);
    }

    // (18) ドラッグ選択・Shift + クリック・Shift + 矢印・畳み
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        const UITextStyleComponent style = uiinput::DisplayStyle(nullptr);
        uiinput::AssignText(bn.F(bn.a).text, "abcdefghij");
        const UIInputFieldComponent& f = bn.F(bn.a);
        d.Tick(bn.W(), 500.0f, bn.kAy, false);
        uiwidgets::PointerInRect probe;
        uiwidgets::PointerInElement(bn.W(), d.in, f.textGraphic, probe);
        const float originX = 500.0f - probe.x;
        const auto xAt = [&](int32_t boundary) { return originX + 16.0f * static_cast<float>(boundary) + 1.0f; };

        d.Tick(bn.W(), xAt(2), bn.kAy, false);
        d.Tick(bn.W(), xAt(2), bn.kAy, true);
        d.Tick(bn.W(), xAt(7), bn.kAy, true);
        check(f.editing && f.selectionAnchor == 2 && f.caret == 7, "input field: dragging after the press selects from the press to the pointer");
        d.Tick(bn.W(), xAt(1), bn.kAy, true);
        check(f.selectionAnchor == 2 && f.caret == 1, "input field: dragging back over the start keeps the anchor and moves the caret");
        d.Tick(bn.W(), 1800.0f, bn.kAy, true);
        check(f.selectionAnchor == 2 && f.caret == 10, "input field: dragging out of the field keeps following the pointer");
        d.Tick(bn.W(), xAt(5), bn.kAy, false);
        check(f.editing && f.selectionAnchor == 2 && f.caret == 10, "input field: releasing keeps the selection and the editing");
        d.Idle(bn.W(), 2);
        bn.F(bn.a).caret = bn.F(bn.a).selectionAnchor = 5;
        // 選択を打ち替える: 編集中の欄を押し直して "bcd" をドラッグで選び、"Z" を打つ
        d.Tick(bn.W(), xAt(1), bn.kAy, false);
        d.Tick(bn.W(), xAt(1), bn.kAy, true);
        d.Tick(bn.W(), xAt(4), bn.kAy, true);
        d.Tick(bn.W(), xAt(4), bn.kAy, false);
        d.Type(bn.W(), u"Z");
        check(bn.TextOf(bn.a) == "aZefghij" && f.caret == 2 && f.selectionAnchor == 2,
              "input field: typing over a dragged selection replaces it");

        // Shift + クリックはそこまで選択を伸ばす (anchor は動かさない)
        bn.F(bn.a).selectionAnchor = bn.F(bn.a).caret = 3;
        d.Idle(bn.W(), 2);
        d.Tick(bn.W(), xAt(8), bn.kAy, false, { kVkShift });
        d.Tick(bn.W(), xAt(8), bn.kAy, true, { kVkShift });
        check(f.selectionAnchor == 3 && f.caret == 8, "input field: Shift + click extends the selection from the anchor");
        d.Idle(bn.W(), 2);

        // Shift + 矢印
        uiinput::AssignText(bn.F(bn.a).text, "abcdefghij");
        bn.F(bn.a).selectionAnchor = bn.F(bn.a).caret = 4;
        d.PressWith(bn.W(), kVkShift, kVkLeft);
        d.PressWith(bn.W(), kVkShift, kVkLeft);
        check(f.selectionAnchor == 4 && f.caret == 2, "input field: Shift + Left extends the selection and keeps the anchor");
        d.PressWith(bn.W(), kVkShift, kVkRight);
        check(f.selectionAnchor == 4 && f.caret == 3, "input field: Shift + Right shrinks it again");
        d.Press(bn.W(), kVkLeft);
        check(f.selectionAnchor == 3 && f.caret == 3, "input field: Left with a selection collapses it to the start");
        bn.F(bn.a).selectionAnchor = 1;
        bn.F(bn.a).caret = 6;
        d.Press(bn.W(), kVkRight);
        check(f.selectionAnchor == 6 && f.caret == 6, "input field: Right with a selection collapses it to the end");
        bn.F(bn.a).selectionAnchor = bn.F(bn.a).caret = 4;
        d.PressWith(bn.W(), kVkShift, kVkHome);
        check(f.selectionAnchor == 4 && f.caret == 0, "input field: Shift + Home selects to the start");
        d.PressWith(bn.W(), kVkShift, kVkEnd);
        check(f.selectionAnchor == 4 && f.caret == static_cast<int32_t>(bn.TextOf(bn.a).size()), "input field: Shift + End selects to the end");
        bn.F(bn.a).selectionAnchor = bn.F(bn.a).caret = 5;
        d.PressWith(bn.W(), kVkShift, kVkLeft);
        d.Press(bn.W(), kVkBack);
        check(bn.TextOf(bn.a) == "abcdfghij" && f.caret == 4 && f.selectionAnchor == 4,
              "input field: Shift + Left then Backspace deletes the selected character");
    }

    // (19) Ctrl + A / C / X (コピーの値は TickEvents::clipboardOut。クリップボードへ書くのは EngineLoop)
    {
        Bench bn;
        Driver d;
        d.actions = &actions;
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Type(bn.W(), u"abcde");
        const UIInputFieldComponent& f = bn.F(bn.a);
        d.PressWith(bn.W(), kVkCtrl, 'A');
        check(f.selectionAnchor == 0 && f.caret == 5, "input field: Ctrl+A selects everything");
        d.PressWith(bn.W(), kVkCtrl, 'C');
        check(d.ev.clipboardOut.empty(), "input field: the copy request is only raised on the tick of the key");
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkCtrl, 'C' });
        check(d.ev.clipboardOut == "abcde" && bn.TextOf(bn.a) == "abcde", "input field: Ctrl+C hands over the selection and keeps the text");
        d.Idle(bn.W(), 2);
        bn.F(bn.a).selectionAnchor = 1;
        bn.F(bn.a).caret = 4;
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkCtrl, 'X' });
        check(d.ev.clipboardOut == "bcd" && bn.TextOf(bn.a) == "ae" && f.caret == 1 && f.selectionAnchor == 1 && d.st.changed == bn.a,
              "input field: Ctrl+X hands over the selection (before deleting) and deletes it");
        d.Idle(bn.W(), 2);
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkCtrl, 'X' });
        check(d.ev.clipboardOut.empty() && bn.TextOf(bn.a) == "ae", "input field: Ctrl+X without a selection does nothing");
        d.Idle(bn.W(), 2);
        d.Tick(bn.W(), 4.0f, 4.0f, false, { 'A' });
        check(f.selectionAnchor == f.caret, "input field: the A key without Ctrl does not select all");
        d.Idle(bn.W(), 2);
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkCtrl, kVkAlt, 'A' });
        check(f.selectionAnchor == f.caret, "input field: Ctrl+Alt+A (AltGr) does not select all");
        d.Idle(bn.W(), 2);

        // 読み取り専用はコピーできるが切り取りで消さない。パスワードはコピーも切り取りもしない
        bn.F(bn.a).readOnly = true;
        bn.F(bn.a).selectionAnchor = 0;
        bn.F(bn.a).caret = 2;
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkCtrl, 'X' });
        check(d.ev.clipboardOut == "ae" && bn.TextOf(bn.a) == "ae", "input field: read only can copy but Ctrl+X does not delete");
        d.Idle(bn.W(), 2);
        bn.F(bn.a).readOnly = false;
        bn.F(bn.a).contentType = kInputContentPassword;
        bn.F(bn.a).selectionAnchor = 0;
        bn.F(bn.a).caret = 2;
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkCtrl, 'C' });
        check(d.ev.clipboardOut.empty(), "input field: a password is never copied");
        d.Idle(bn.W(), 2);
        d.Tick(bn.W(), 4.0f, 4.0f, false, { kVkCtrl, 'X' });
        check(d.ev.clipboardOut.empty() && bn.TextOf(bn.a) == "ae", "input field: a password is neither cut nor deleted by Ctrl+X");
    }

    // (20) 複数行: 押した位置 (行と列)、上下キー (同じ x に最も近い境界)、Enter の 2 種と貼り付けの改行
    {
        const UITextStyleComponent style = uiinput::DisplayStyle(nullptr);
        const uitext::AdvanceSource adv = uitext::SimAdvanceSource(AssetID{});
        uitext::ShapedText scratch;
        UIInputFieldComponent m;
        m.lineType = kInputLineMultiNewline;
        m.editing = true;
        uiinput::AssignText(m.text, "ab\ncdef\nghi");
        m.caret = m.selectionAnchor = 0;
        uiinput::TextFrame frame;
        frame.style = style;
        frame.fontScale = 2.0f;
        frame.rectW = 380.0f;
        frame.rectH = 400.0f;
        frame.align = 0;
        frame.advance = adv;
        frame.scratch = &scratch;
        std::string display;
        uiinput::BuildDisplayText(m, display);
        uiinput::View mv;
        uiinput::LayoutView(m, display, style, 2.0f, frame.rectW, frame.rectH, 0, adv, scratch, mv);
        const float lh = mv.lineH;
        check(uiinput::IndexAtPoint(m, frame, 20.0f, lh + 2.0f) == 4, "input field: multi line: a press on the 2nd line reads line and column (c|def)");
        check(uiinput::IndexAtPoint(m, frame, 300.0f, 2.0f) == 2, "input field: multi line: right of a short line is its end (before the newline)");
        check(uiinput::IndexAtPoint(m, frame, 300.0f, 2.0f * lh + 2.0f) == 11, "input field: multi line: right of the last line is the end of the text");
        check(uiinput::IndexAtPoint(m, frame, 20.0f, 300.0f) == 9 && uiinput::IndexAtPoint(m, frame, 20.0f, -50.0f) == 1,
              "input field: multi line: below the last line / above the first line clamp to those lines");
        m.caret = m.selectionAnchor = 5; // c d | e f (x = 32)
        check(uiinput::IndexVertical(m, frame, -1) == 2 && uiinput::IndexVertical(m, frame, 1) == 10,
              "input field: multi line: Up / Down keep the x (nearest boundary on the line)");
        m.caret = m.selectionAnchor = 1;
        check(uiinput::IndexVertical(m, frame, -1) == 0, "input field: multi line: Up on the first line goes to the start");
        m.caret = m.selectionAnchor = 9;
        check(uiinput::IndexVertical(m, frame, 1) == 11, "input field: multi line: Down on the last line goes to the end");

        // 実際の tick: Enter で改行 (lineType 2) → 上下キー → Shift + 上
        Bench bn;
        Driver d;
        d.actions = &actions;
        bn.F(bn.a).lineType = kInputLineMultiNewline;
        d.Click(bn.W(), bn.kAx, bn.kAy);
        d.Type(bn.W(), u"ab");
        d.Press(bn.W(), kVkEnter);
        d.Type(bn.W(), u"cdef");
        const UIInputFieldComponent& f = bn.F(bn.a);
        check(bn.TextOf(bn.a) == "ab\ncdef" && f.caret == 7, "input field: multi line (Enter inserts a new line): text and caret");
        d.Press(bn.W(), kVkUp);
        check(f.caret == 2 && f.selectionAnchor == 2, "input field: Up moves to the line above at the nearest x (the end of the shorter line)");
        d.Press(bn.W(), kVkDown);
        check(f.caret == 5, "input field: Down moves back to the same x on the line below");
        d.PressWith(bn.W(), kVkShift, kVkUp);
        check(f.caret == 2 && f.selectionAnchor == 5, "input field: Shift + Up extends the selection upward");
        // 1 行の欄は上下キーで動かない
        bn.F(bn.a).lineType = kInputLineSingle;
        bn.F(bn.a).caret = bn.F(bn.a).selectionAnchor = 3;
        d.Press(bn.W(), kVkUp);
        check(f.caret == 3, "input field: a single line ignores Up / Down");
    }

    // (21) 貼り付け: Input の文字キュー (BMP の可視文字と改行だけ、CRLF は 1 つ、サロゲートは捨てる、8 文字ずつ持ち越す)。
    //     クリップボード自体の読み書きは実機でだけ確かめる (selftest がユーザーのクリップボードを書き換えないため)
    {
        const auto drain = [](Input& input, std::u16string& out) {
            for (int guard = 0; guard < 100; ++guard) {
                const InputSnapshot s = input.CaptureSnapshot(0, InputSurface{});
                if (s.charCount == 0) {
                    break;
                }
                for (uint8_t i = 0; i < s.charCount; ++i) {
                    out.push_back(static_cast<char16_t>(s.chars[i]));
                }
                input.ConsumeChars(s.charCount);
            }
        };
        {
            Input input;
            const char16_t text[] = u"ab\r\ncd\re\tf\xD83D\xDE00g\x7F" u"h\nz";
            input.PushPastedText(reinterpret_cast<const uint16_t*>(text), sizeof(text) / sizeof(text[0]) - 1);
            std::u16string got;
            drain(input, got);
            check(got == u"ab\ncd\nefgh\nz", "input field: a paste keeps visible BMP characters and newlines (CRLF / CR become one '\\n'; tab, DEL, surrogates are dropped)");
        }
        {
            Input input;
            std::u16string longText(300, u'x');
            for (size_t i = 0; i < longText.size(); ++i) {
                longText[i] = static_cast<char16_t>(u'a' + (i % 26));
            }
            input.PushPastedText(reinterpret_cast<const uint16_t*>(longText.data()), longText.size());
            const InputSnapshot first = input.CaptureSnapshot(0, InputSurface{});
            check(first.charCount == 8, "input field: a long paste reaches the sim 8 characters per tick");
            input.ConsumeChars(first.charCount);
            std::u16string got;
            drain(input, got);
            check(got.size() == 248 && got.substr(0, 40) == longText.substr(8, 40),
                  "input field: the rest of a paste is carried over to the following ticks (up to 256 characters, in order)");
            const InputSnapshot after = input.CaptureSnapshot(0, InputSurface{});
            check(after.charCount == 0, "input field: nothing is left after the paste is consumed");
        }
        // 門: 編集中の InputField が無い (信号が false の) ときの Ctrl+V (WM_CHAR 0x16) は、クリップボードを読まず
        // 文字キューを空のままにする (入力欄を使わないゲームの Ctrl+V が .rep・ネットへ出ない)。
        // 信号が true のときの読み出しは実ウィンドウで確かめる (selftest がユーザーのクリップボードに触らないため)
        {
            Input input;
            int64_t result = 0;
            check(!input.TextInputActive(), "input field: the text input signal starts off");
            input.HandleMessage(nullptr, 0x0102 /* WM_CHAR */, 0x16, 0, result);
            check(input.CaptureSnapshot(0, InputSurface{}).charCount == 0, "input field: Ctrl+V with no editing InputField leaves the char queue empty");
            Bench bn;
            check(!uiinput::AnyEditing(bn.W()), "input field: AnyEditing is false while no field is editing");
            Driver d;
            d.actions = &actions;
            d.Click(bn.W(), bn.kAx, bn.kAy);
            check(uiinput::AnyEditing(bn.W()), "input field: AnyEditing is true while a field is editing");
            d.Tick(bn.W(), 1800.0f, 1000.0f, true);
            check(!uiinput::AnyEditing(bn.W()), "input field: AnyEditing is false again after the edit ends");
        }
        // 持ち越した文字は、本物の打鍵と同じく InputField が受ける (1 行は改行を捨て、複数行は入れる)
        const auto pasteInto = [&](int32_t lineType, const char16_t* text) {
            Bench bn;
            Driver d;
            d.actions = &actions;
            bn.F(bn.a).lineType = lineType;
            d.Click(bn.W(), bn.kAx, bn.kAy);
            Input input;
            input.PushPastedText(reinterpret_cast<const uint16_t*>(text), std::char_traits<char16_t>::length(text));
            for (int guard = 0; guard < 40; ++guard) {
                const InputSnapshot s = input.CaptureSnapshot(0, InputSurface{});
                if (s.charCount == 0) {
                    break;
                }
                char16_t chunk[9] = {};
                for (uint8_t i = 0; i < s.charCount; ++i) {
                    chunk[i] = static_cast<char16_t>(s.chars[i]);
                }
                d.Type(bn.W(), chunk);
                input.ConsumeChars(s.charCount);
            }
            return bn.TextOf(bn.a);
        };
        check(pasteInto(kInputLineSingle, u"line1\r\nline2 and more words") == "line1line2 and more words",
              "input field: a paste into a single line drops the newline and keeps the rest (more than 8 characters over several ticks)");
        check(pasteInto(kInputLineMultiNewline, u"line1\r\nline2") == "line1\nline2", "input field: a paste into a multi line keeps the newline");
        check(pasteInto(kInputLineMultiSubmit, u"a\nb") == "a\nb", "input field: a paste into a multi line (Enter submits) keeps the newline");
    }

    // (17) IME (M111m): 変換中の文字は表示専用で sim に入らない。取り込みの変換・Input の状態・差し込みの規則
    {
        const char16_t nihon[] = u"にほん"; // にほん
        const std::string nihonUtf8 = "\xE3\x81\xAB\xE3\x81\xBB\xE3\x82\x93";
        const auto units = [](const char16_t* s) { return reinterpret_cast<const uint16_t*>(s); };
        Input probe;
        probe.SetImeComposition(units(nihon), 3, 2);
        check(probe.ImeCompositionUtf8() == nihonUtf8 && probe.ImeCompositionCursor() == 2,
              "ime: a composition string is kept as UTF-8 with the cursor counted in code points");
        const char16_t pair[] = u"\xD842\xDFB7" u"a"; // 𠮷a (サロゲートペア = 1 コードポイント)
        probe.SetImeComposition(units(pair), 3, 2);
        check(probe.ImeCompositionUtf8() == "\xF0\xA0\xAE\xB7" "a" && probe.ImeCompositionCursor() == 1,
              "ime: a surrogate pair is one code point (4 UTF-8 bytes) and the cursor follows it");
        const char16_t lone[] = u"\xD842" u"b";
        probe.SetImeComposition(units(lone), 2, 2);
        check(probe.ImeCompositionUtf8() == "\xEF\xBF\xBD" "b", "ime: a lone surrogate becomes U+FFFD (never a broken UTF-8)");
        probe.SetImeComposition(units(nihon), 3, -1);
        check(probe.ImeCompositionCursor() == 0, "ime: a negative cursor is treated as the start");
        probe.SetImeComposition(nullptr, 0, 0);
        check(probe.ImeCompositionUtf8().empty() && probe.ImeCompositionCursor() == 0, "ime: an empty composition clears the state");

        // メッセージ: 信号が false なら素通し (エディタの ImGui の入力欄)、true なら受け持つ。hwnd が null でも落ちない
        {
            Input msgs;
            int64_t result = 0;
            const uint32_t kStart = 0x010D, kEnd = 0x010E, kComposition = 0x010F;
            check(!msgs.HandleMessage(nullptr, kStart, 0, 0, result) && !msgs.HandleMessage(nullptr, kComposition, 0, 0x0008 /* GCS_COMPSTR */, result)
                      && !msgs.HandleMessage(nullptr, kEnd, 0, 0, result),
                  "ime: with no editing InputField the IME messages are left to the next handler");
            msgs.SetTextInputActive(true);
            check(msgs.HandleMessage(nullptr, kStart, 0, 0, result), "ime: an editing InputField takes WM_IME_STARTCOMPOSITION (no OS composition window)");
            check(msgs.HandleMessage(nullptr, kComposition, 0, 0x0008, result) && msgs.CaptureSnapshot(0, InputSurface{}).charCount == 0,
                  "ime: WM_IME_COMPOSITION is taken and does not push characters (the committed ones come as WM_CHAR)");
            msgs.SetImeComposition(units(nihon), 3, 3);
            check(msgs.HandleMessage(nullptr, kEnd, 0, 0, result) && msgs.ImeCompositionUtf8().empty(),
                  "ime: WM_IME_ENDCOMPOSITION clears the composition");
            msgs.HandleMessage(nullptr, kStart, 0, 0, result);
            msgs.SetImeComposition(units(nihon), 3, 3);
            msgs.SetTextInputActive(false); // 編集が終わった (信号が落ちた) 後でも、受け持った変換の終わりは面倒を見る
            check(msgs.HandleMessage(nullptr, kEnd, 0, 0, result) && msgs.ImeCompositionUtf8().empty(),
                  "ime: the end of a composition we took is handled even after the signal dropped");
            check(msgs.ImeEnabled(), "ime: enabled by default");
            msgs.SetImeComposition(units(nihon), 3, 3);
            msgs.SetImeEnabled(nullptr, false);
            check(!msgs.ImeEnabled() && msgs.ImeCompositionUtf8().empty(), "ime: disabling drops the composition");
            msgs.SetImeEnabled(nullptr, true);
            check(msgs.ImeEnabled(), "ime: enabling again");
        }

        // 変換中の文字は InputSnapshot にも sim にも入らない: スナップショットはビット一致、同じ打鍵でワールドハッシュも一致
        {
            Input plain;
            Input composing;
            composing.SetTextInputActive(true);
            composing.SetImeComposition(units(nihon), 3, 3);
            InputSurface surf;
            surf.w = 1920;
            surf.h = 1080;
            const InputSnapshot a = plain.CaptureSnapshot(0, surf);
            const InputSnapshot b = composing.CaptureSnapshot(0, surf);
            check(std::memcmp(&a, &b, sizeof(a)) == 0 && b.charCount == 0,
                  "ime: the snapshot (and so the .rep) is bit-identical with or without a composition");
            const auto run = [&](bool withComposition) {
                Bench bn;
                Driver d;
                d.actions = &actions;
                Input in;
                in.SetTextInputActive(true);
                d.Click(bn.W(), bn.kAx, bn.kAy);
                d.Type(bn.W(), u"ab");
                for (int i = 0; i < 20; ++i) {
                    if (withComposition) {
                        in.SetImeComposition(units(nihon), 3, i % 4);
                    }
                    const InputSnapshot s = in.CaptureSnapshot(0, surf);
                    char16_t chunk[9] = {};
                    for (uint8_t k = 0; k < s.charCount; ++k) {
                        chunk[k] = static_cast<char16_t>(s.chars[k]);
                    }
                    d.Type(bn.W(), chunk);
                    in.ConsumeChars(s.charCount);
                }
                return HashWorld(bn.W());
            };
            check(run(false) == run(true), "ime: ticking with an unconfirmed composition does not change the world hash");
        }

        // 差し込み (描画専用): キャレット位置へ入れる、選択は置き換え、上限で切る、元の本文は触らない
        {
            UIInputFieldComponent f = {};
            uiinput::AssignText(f.text, "abcd");
            f.editing = true;
            f.caret = 2;
            f.selectionAnchor = 2;
            uiinput::ComposedField cf;
            check(!uiinput::BuildComposedField(f, "", 0, cf) && !uiinput::BuildComposedField(f, nullptr, 0, cf),
                  "ime: an empty composition builds nothing");
            check(uiinput::BuildComposedField(f, nihonUtf8.c_str(), 2, cf) && std::string(cf.field.text) == "ab" + nihonUtf8 + "cd"
                      && cf.start == 2 && cf.end == 5 && cf.field.caret == 4 && cf.field.selectionAnchor == 4,
                  "ime: the composition is inserted at the caret, the caret goes to the cursor inside it");
            check(std::string(f.text) == "abcd" && f.caret == 2, "ime: the real text and caret are not touched");
            f.caret = 3;
            f.selectionAnchor = 1; // 選択 [1, 3)
            check(uiinput::BuildComposedField(f, "X", 1, cf) && std::string(cf.field.text) == "aXd" && cf.start == 1 && cf.end == 2
                      && cf.field.caret == 2,
                  "ime: a selection is replaced by the composition (as the commit does)");
            f.caret = 4;
            f.selectionAnchor = 4;
            f.characterLimit = 5;
            check(uiinput::BuildComposedField(f, nihonUtf8.c_str(), 3, cf) && std::string(cf.field.text) == "abcd\xE3\x81\xAB"
                      && cf.end - cf.start == 1 && cf.field.caret == 5,
                  "ime: characterLimit cuts the composition (it would be refused on commit)");
            f.characterLimit = 0;
            uiinput::AssignText(f.text, std::string(250, 'a').c_str());
            f.caret = 250;
            f.selectionAnchor = 250;
            check(uiinput::BuildComposedField(f, nihonUtf8.c_str(), 3, cf) && cf.end - cf.start == 1 && std::strlen(cf.field.text) == 253,
                  "ime: the 255 byte limit cuts the composition at a code point boundary");
            uiinput::AssignText(f.text, std::string(255, 'a').c_str());
            f.caret = 255;
            f.selectionAnchor = 255;
            check(!uiinput::BuildComposedField(f, "x", 1, cf), "ime: a full field shows no composition");
        }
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

    // (17) review-1 #1: フォントアセットを渡して作ると Text と Placeholder の UITextStyle.font に入り、渡さなければ 0。
    //      font 0 で sim と描画の送り幅が食い違う構成の判定 (描画の WARN と Inspector の注意が共有する純関数)
    {
        Scene scene;
        AssetID font;
        font.value = 0x1234567890abcdefULL;
        const EntityID withFont = uiwidgets::CreateInputField(scene, "WithFont", 1.0f, font).Id();
        const EntityID noFont = uiwidgets::CreateInputField(scene, "NoFont").Id();
        World& w = scene.GetWorld();
        w.ApplyStructuralChanges();
        const auto fontOf = [&](EntityID owner, bool placeholder) {
            const auto* f = w.GetComponent<UIInputFieldComponent>(owner);
            const auto* s = w.GetComponent<UITextStyleComponent>(placeholder ? f->placeholder : f->textGraphic);
            return s != nullptr ? s->font.value : ~0ULL;
        };
        check(fontOf(withFont, false) == font.value && fontOf(withFont, true) == font.value,
              "input field: a font asset passed to Create goes into both Text and Placeholder");
        check(fontOf(noFont, false) == 0 && fontOf(noFont, true) == 0, "input field: without a font asset both stay 0");

        const AssetID none;
        check(uitext::InputFieldAdvanceMismatch(none, true, true), "font mismatch: font 0 + no table + TTF default -> true");
        check(!uitext::InputFieldAdvanceMismatch(font, true, true), "font mismatch: a font asset never mismatches");
        check(!uitext::InputFieldAdvanceMismatch(none, false, true), "font mismatch: a metrics table matches the simulation");
        check(!uitext::InputFieldAdvanceMismatch(none, true, false), "font mismatch: the embedded 8x8 font matches the fixed metrics");
    }

    if (failCount == 0) {
        MYE_LOG_INFO("==== UI input field self test: ALL PASS ====");
        return true;
    }
    MYE_LOG_ERROR("==== UI input field self test: %d FAILURE(S) ====", failCount);
    return false;
}

} // namespace mye
