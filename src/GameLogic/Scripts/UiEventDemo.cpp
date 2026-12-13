//====================================================================================
//                          UiEventDemo.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          UI のイベント配線 (UIEvents) の受け手と GetInputText の恒久デモ
//====================================================================================
// --ui-demo の UiEventHandler に付き、配線ボタン (WiredButton) の OnClick・Toggle (ToggleSolo) の OnValueChanged・
// 入力欄 (InputName) の OnSubmit / OnEndEdit を OnMessage で受けて、回数・順序・本文を sim 状態 (登録フィールド) へ書き戻す。
// 呼ぶだけでは Debug / Release の差を replay_verify が検知できないので、結果をハッシュに載せる (MessageProbe と同じ流儀)。
// メッセージ名は UI_MESSAGES で宣言する = Inspector の UIEvents の呼び先のコンボに出る。
#include "Shared/ScriptAPI.h"

struct UiEventDemo : Script<UiEventDemo> {
    int32_t clickCount = 0;      // OnWiredClicked を受けた回数
    int32_t lastClickValue = 0;  // その引数 (配線で固定した値)
    int32_t clickOrder = 0;      // 同じ配線ボタンの 2 件が届いた順 (1 = OnWiredClicked、2 = OnWiredSecond を 10 進で連ねる)
    int32_t submitCount = 0;     // OnNameSubmitted を受けた回数
    int32_t endCount = 0;        // OnNameEnded を受けた回数
    int32_t changeCount = 0;     // OnWiredChanged (Toggle の値の変化) を受けた回数
    int32_t lastTextLength = 0;  // OnNameSubmitted の時点で GetInputText が返した本文のバイト数
    uint32_t lastTextHash = 0;   // その本文の MyeNameHash の下位 32 bit
    uint32_t lastFromIndex = 0;  // 直近の送り主 (UI 要素) の index

    static constexpr uint64_t kClicked = MyeNameHash("OnWiredClicked");
    static constexpr uint64_t kSecond = MyeNameHash("OnWiredSecond");
    static constexpr uint64_t kSubmitted = MyeNameHash("OnNameSubmitted");
    static constexpr uint64_t kEnded = MyeNameHash("OnNameEnded");
    static constexpr uint64_t kChanged = MyeNameHash("OnWiredChanged");
    static constexpr int32_t kOrderModulo = 1000000; // clickOrder の桁あふれを避ける

    void OnMessage(MyeUpdateContext& ctx, MyeEntityId from, uint64_t nameHash, int32_t value)
    {
        lastFromIndex = from.index;
        if (nameHash == kClicked) {
            ++clickCount;
            lastClickValue = value;
            clickOrder = (clickOrder * 10 + 1) % kOrderModulo;
        } else if (nameHash == kSecond) {
            clickOrder = (clickOrder * 10 + 2) % kOrderModulo;
        } else if (nameHash == kSubmitted) {
            ++submitCount;
            char text[256] = {};
            lastTextLength = MyeGetInputText(ctx, from, text, static_cast<int32_t>(sizeof(text)));
            lastTextHash = static_cast<uint32_t>(MyeNameHash(text) & 0xFFFFFFFFull);
        } else if (nameHash == kEnded) {
            ++endCount;
        } else if (nameHash == kChanged) {
            ++changeCount;
        }
    }
};
REGISTER_SCRIPT(UiEventDemo,
                FIELDS(MYE_F_JP(clickCount, "クリックの回数"), MYE_F_JP(lastClickValue, "クリックの引数"),
                       MYE_F_JP(clickOrder, "届いた順"), MYE_F_JP(submitCount, "確定の回数"),
                       MYE_F_JP(endCount, "編集終了の回数"), MYE_F_JP(changeCount, "値の変化の回数"),
                       MYE_F_JP(lastTextLength, "確定した本文の長さ"),
                       MYE_F_JP(lastTextHash, "確定した本文のハッシュ"), MYE_F_JP(lastFromIndex, "直近の送り主")));
UI_MESSAGES(UiEventDemo, "OnWiredClicked", "OnWiredSecond", "OnNameSubmitted", "OnNameEnded", "OnWiredChanged");
