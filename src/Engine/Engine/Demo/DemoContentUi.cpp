// ゲーム内 UI のショーケースと、その決定論の入力台本 (--ui-demo / --ui-demo-input)。
// DemoContent.cpp から領域ごとの翻訳単位へ分けたもの (M93g)。関数の契約は DemoContent.h、
// ショーケースを跨いで使うヘルパーは DemoContentInternal.h。
#include "Engine/Engine/Demo/DemoContent.h"
#include "Engine/Engine/Demo/DemoContentInternal.h"

#include <cstdio>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/UI/UIInputField.h" // M111k: --ui-demo の入力欄 (編集中の初期状態)
#include "Engine/Engine/UI/UILayout.h" // M75a: 旧 anchor/x/y/w/h → RectTransform
#include "Engine/Engine/UI/UILayoutGroup.h" // M75e: --ui-demo の自動レイアウト
#include "Engine/Engine/UI/UIWidgetFactory.h" // M75f: --ui-demo のウィジェット (Create > UI と同じ構成)
#include "Engine/Engine/UI/UIWidgets.h"       // M75f: kSlider*
#include "Engine/Platform/Input.h"            // M75f: UiDemoScriptInput
#include "Engine/Engine/Asset/AssetDatabase.h" // M111g: --ui-text-demo のフォントの GUID
#include "Engine/Engine/Scene/Scene.h"

namespace mye {

namespace {

// assets\ui\fonts\ のテストフォント (OFL) の GUID。.meta をコミットしてあるので機械に依らず同じ値 (無ければパス由来で作る)
AssetID TestFontAsset(EngineContext& ctx)
{
    AssetID font;
    const std::wstring path = ctx.assetsRoot + L"\\ui\\fonts\\MPLUS1p-Regular.ttf";
    font.value = ctx.assetDb ? ctx.assetDb->GuidForPath(path, true) : AssetDatabase::EnsureMeta(path);
    return font;
}

} // namespace

// ---- M75c: ゲーム内 UI のショーケース (--ui-demo) ----
// golden 25 枚目 (ui_widgets) の被写体。Canvas Scaler の 3 モードと Canvas の sortOrder (M75c)、
// 自動レイアウト (M75e)、ウィジェット (M75f) を載せる。積み増しはこのシーンの末尾に。
// ★4 隅の箱はどれも自分のキャンバス単位で 300x150。基準は 1024x768 (4:3) のままにする —
//   16:9 にすると 3 モードが一致して何も写らない (UILayout.cpp の sx == sy の近道)
void BuildUiShowcaseScene(EngineContext& ctx)
{
    Scene& s = *ctx.scene;
    s.SetName("ui_showcase");

    GameObject cam = s.CreateGameObject("Main Camera");
    cam.SetLocalPosition(0.0f, 2.0f, -8.0f);
    cam.AddComponent<CameraComponent>()->isPrimary = 1;

    // 全面ストレッチの Canvas。RectTransform は CreateMenu と同じ値 (Canvas の矩形はこれに依らない)
    auto canvas = [&](const char* name, int refW, int refH, int mode, float match, int sortOrder) {
        GameObject go = s.CreateGameObject(name);
        auto* rt = go.AddComponent<RectTransformComponent>();
        rt->anchorMin = { 0.0f, 0.0f };
        rt->anchorMax = { 1.0f, 1.0f };
        rt->pivot = { 0.5f, 0.5f };
        rt->sizeDelta = { 0.0f, 0.0f };
        auto* cv = go.AddComponent<UICanvasComponent>();
        cv->referenceW = refW;
        cv->referenceH = refH;
        cv->scaleMode = mode;
        cv->match = match;
        cv->sortOrder = sortOrder;
        return go;
    };
    // 単色パネル。anchor と pivot は同じ点 (角に寄せる置き方)。★RectTransform を先に足す —
    // 後から足すと UIElement のポインタがアーキタイプ移動で無効になる
    auto panel = [&](const char* name, GameObject* parent, float ax, float ay, float x, float y,
                     float w, float h, DirectX::XMFLOAT4 color, int order) {
        GameObject go = s.CreateGameObject(name);
        auto* rt = go.AddComponent<RectTransformComponent>();
        rt->anchorMin = { ax, ay };
        rt->anchorMax = { ax, ay };
        rt->pivot = { ax, ay };
        rt->anchoredPosition = { x, y };
        rt->sizeDelta = { w, h };
        auto* el = go.AddComponent<UIElementComponent>();
        el->kind = 0;
        el->color = color;
        el->order = order;
        if (parent != nullptr) {
            go.SetParent(*parent);
        }
        return go;
    };
    // 親の全面に中央揃えのテキスト
    auto label = [&](const char* name, GameObject& parent, const char* text, float fontScale,
                     int order) {
        GameObject go = s.CreateGameObject(name);
        auto* rt = go.AddComponent<RectTransformComponent>();
        rt->anchorMin = { 0.0f, 0.0f };
        rt->anchorMax = { 1.0f, 1.0f };
        rt->pivot = { 0.5f, 0.5f };
        rt->sizeDelta = { 0.0f, 0.0f };
        auto* el = go.AddComponent<UIElementComponent>();
        el->kind = 1;
        el->align = 4;
        el->fontScale = fontScale;
        el->order = order;
        std::snprintf(el->text, sizeof(el->text), "%s", text);
        go.SetParent(parent);
        return go;
    };

    // ---- 既定キャンバス (Canvas 無し = project_settings の基準解像度 + Expand) ----
    {
        GameObject bg = s.CreateGameObject("Background");
        auto* rt = bg.AddComponent<RectTransformComponent>();
        rt->anchorMin = { 0.0f, 0.0f };
        rt->anchorMax = { 1.0f, 1.0f };
        rt->sizeDelta = { 0.0f, 0.0f };
        auto* el = bg.AddComponent<UIElementComponent>();
        el->color = { 0.08f, 0.09f, 0.12f, 1.0f };
        el->order = -1000;
    }
    // 中央やや上。上端の 2 箱 (Shrink は 16:9 で最も大きく出る) と下の sortOrder の 2 枚に
    // 重ならない高さに置く (anchor == pivot == 0.5 = 中央基準)
    GameObject titleBox = panel("TitleBox", nullptr, 0.5f, 0.5f, 0.0f, -100.0f, 1200.0f, 220.0f,
                                { 0.14f, 0.15f, 0.20f, 1.0f }, -500);
    label("Title", titleBox, "M75c  CANVAS SCALER", 5.0f, -499);
    GameObject defBox = panel("DefaultBox", nullptr, 1.0f, 1.0f, -32.0f, -32.0f, 300.0f, 150.0f,
                              { 0.45f, 0.25f, 0.60f, 1.0f }, 0);
    label("DefaultLabel", defBox, "DEFAULT 1920x1080", 2.0f, 1);

    // ---- Scaler 3 モード (基準 1024x768)。箱は同じ 300x150 ----
    GameObject cExpand = canvas("CanvasExpand", 1024, 768, 0, 0.0f, 1);
    GameObject expandBox = panel("ExpandBox", &cExpand, 0.0f, 0.0f, 16.0f, 16.0f, 300.0f, 150.0f,
                                 { 0.20f, 0.35f, 0.70f, 1.0f }, 0);
    label("ExpandLabel", expandBox, "EXPAND 1024x768", 2.0f, 1);

    GameObject cShrink = canvas("CanvasShrink", 1024, 768, 1, 0.0f, 1);
    GameObject shrinkBox = panel("ShrinkBox", &cShrink, 1.0f, 0.0f, -16.0f, 16.0f, 300.0f, 150.0f,
                                 { 0.20f, 0.55f, 0.30f, 1.0f }, 0);
    label("ShrinkLabel", shrinkBox, "SHRINK 1024x768", 2.0f, 1);

    GameObject cMatch = canvas("CanvasMatch", 1024, 768, 2, 0.5f, 1);
    GameObject matchBox = panel("MatchBox", &cMatch, 0.0f, 1.0f, 16.0f, -16.0f, 300.0f, 150.0f,
                                { 0.70f, 0.45f, 0.15f, 1.0f }, 0);
    label("MatchLabel", matchBox, "MATCH 0.5 1024x768", 2.0f, 1);

    // ---- sortOrder: Canvas の sortOrder は要素の order より先に効く ----
    // 既定キャンバスの order 100 の赤より、sortOrder 5 の Canvas にある order -100 の青が手前に出る
    GameObject lowSort = panel("DefaultOrder100", nullptr, 0.5f, 1.0f, -120.0f, -220.0f, 480.0f,
                               200.0f, { 0.75f, 0.20f, 0.20f, 1.0f }, 100);
    label("DefaultOrder100Label", lowSort, "DEFAULT ORDER 100", 2.5f, 101);
    GameObject cOverlay = canvas("CanvasOverlay", 0, 0, 0, 0.0f, 5);
    GameObject highSort = panel("OverlayOrderMinus100", &cOverlay, 0.5f, 1.0f, 120.0f, -120.0f,
                                480.0f, 200.0f, { 0.20f, 0.60f, 0.70f, 1.0f }, -100);
    label("OverlayLabel", highSort, "SORT 5 ORDER -100", 2.5f, -99);

    // ---- M75e: 自動レイアウト (Layout Group / LayoutElement / ContentSizeFitter) ----
    // ★積み増しはこの関数の末尾へ (前へ挿すと既存要素の entity.index = 描画順の同値キーが動く)。
    // 置き場所は既存の箱の隙間 (上辺中央 / 左の中段 / 右の中段) で、どれも既定キャンバスの要素。
    // ★1 つのエンティティへ続けて AddComponent すると前のポインタが無効になる。書いてから次を足す

    // (1) 水平 Group: 幅を制御 + 高さは広げる。MIN 120 (LayoutElement の min/preferred) / FLEX 1 / FLEX 2
    //     (余りを 1:2 で配る) / 入れ子の垂直 Group (Group 自身の集計 40 より LayoutElement の 120 が勝つ)。
    //     右上の赤い角は ignoreLayout = 自分の RectTransform で行の角に乗る
    {
        GameObject row = panel("LayoutRow", nullptr, 0.5f, 0.0f, 0.0f, 24.0f, 720.0f, 120.0f,
                               { 0.12f, 0.13f, 0.17f, 1.0f }, 10);
        {
            auto* g = row.AddComponent<UILayoutGroupComponent>();
            g->kind = uilayout::kLayoutHorizontal;
            g->padding = { 12.0f, 12.0f, 12.0f, 12.0f };
            g->spacing = { 8.0f, 0.0f };
            g->controlChildWidth = 1;
            g->controlChildHeight = 1;
            g->forceExpandWidth = 0;
            g->forceExpandHeight = 1;
        }
        GameObject minCell = panel("RowMin120", &row, 0.0f, 0.0f, 0.0f, 0.0f, 40.0f, 40.0f,
                                   { 0.30f, 0.32f, 0.40f, 1.0f }, 11);
        {
            auto* le = minCell.AddComponent<UILayoutElementComponent>();
            le->minWidth = 120.0f;
            le->preferredWidth = 120.0f;
        }
        label("RowMin120Label", minCell, "MIN 120", 2.0f, 12);
        GameObject flex1 = panel("RowFlex1", &row, 0.0f, 0.0f, 0.0f, 0.0f, 40.0f, 40.0f,
                                 { 0.20f, 0.45f, 0.55f, 1.0f }, 11);
        flex1.AddComponent<UILayoutElementComponent>()->flexibleWidth = 1.0f;
        label("RowFlex1Label", flex1, "FLEX 1", 2.0f, 12);
        GameObject flex2 = panel("RowFlex2", &row, 0.0f, 0.0f, 0.0f, 0.0f, 40.0f, 40.0f,
                                 { 0.25f, 0.55f, 0.35f, 1.0f }, 11);
        flex2.AddComponent<UILayoutElementComponent>()->flexibleWidth = 2.0f;
        label("RowFlex2Label", flex2, "FLEX 2", 2.0f, 12);
        GameObject nested = panel("RowNested", &row, 0.0f, 0.0f, 0.0f, 0.0f, 40.0f, 40.0f,
                                  { 0.18f, 0.18f, 0.24f, 1.0f }, 11);
        {
            auto* g = nested.AddComponent<UILayoutGroupComponent>();
            g->kind = uilayout::kLayoutVertical;
            g->spacing = { 0.0f, 6.0f };
            g->controlChildWidth = 1;
            g->controlChildHeight = 1;
        }
        {
            // ★flexible も 0 で押さえる。子の棒は Force Expand (flexible 1) なので、Group 自身の集計は
            //   flexible 1 を名乗る (Unity と同じ = 入れ子の Group は伸びる側に回る)。優先度 1 の 0 で上書き
            auto* le = nested.AddComponent<UILayoutElementComponent>();
            le->preferredWidth = 120.0f;
            le->flexibleWidth = 0.0f;
        }
        const DirectX::XMFLOAT4 barColors[3] = { { 0.85f, 0.55f, 0.20f, 1.0f },
                                                 { 0.75f, 0.75f, 0.25f, 1.0f },
                                                 { 0.55f, 0.80f, 0.35f, 1.0f } };
        const char* const barNames[3] = { "RowNestedBar0", "RowNestedBar1", "RowNestedBar2" };
        for (int i = 0; i < 3; ++i) {
            panel(barNames[i], &nested, 0.0f, 0.0f, 0.0f, 0.0f, 40.0f, 40.0f, barColors[i], 12);
        }
        GameObject badge = panel("RowIgnoreLayout", &row, 1.0f, 0.0f, 0.0f, 0.0f, 28.0f, 28.0f,
                                 { 0.85f, 0.20f, 0.25f, 1.0f }, 13);
        badge.GetComponent<RectTransformComponent>()->pivot = { 0.5f, 0.5f }; // 角の上に中心を置く
        badge.AddComponent<UILayoutElementComponent>()->ignoreLayout = 1;
    }

    // (2) 垂直 Group + ContentSizeFitter (縦 = 推奨)。幅は Group が配り、折り返すテキストの高さは
    //     配られた幅で測る (Unity の 2 パス)。パネルの高さは中身の合計に縮む (作者の値は 10)
    {
        GameObject col = panel("LayoutColumn", nullptr, 0.0f, 0.0f, 24.0f, 250.0f, 320.0f, 10.0f,
                               { 0.12f, 0.13f, 0.17f, 1.0f }, 10);
        {
            auto* g = col.AddComponent<UILayoutGroupComponent>();
            g->kind = uilayout::kLayoutVertical;
            g->padding = { 12.0f, 12.0f, 12.0f, 12.0f };
            g->spacing = { 0.0f, 8.0f };
            g->controlChildWidth = 1;
            g->controlChildHeight = 1;
            g->forceExpandWidth = 1;
            g->forceExpandHeight = 0;
        }
        col.AddComponent<UIContentSizeFitterComponent>()->verticalFit = uilayout::kFitPreferred;
        GameObject bar = panel("ColumnBar", &col, 0.0f, 0.0f, 0.0f, 0.0f, 40.0f, 40.0f,
                               { 0.45f, 0.25f, 0.60f, 1.0f }, 11);
        bar.AddComponent<UILayoutElementComponent>()->preferredHeight = 24.0f;
        const auto columnText = [&](const char* name, const char* text) {
            GameObject go = s.CreateGameObject(name);
            go.AddComponent<RectTransformComponent>();
            auto* el = go.AddComponent<UIElementComponent>();
            el->kind = 1;
            el->wrap = 1;
            el->fontScale = 2.0f;
            el->order = 11;
            std::snprintf(el->text, sizeof(el->text), "%s", text);
            go.SetParent(col);
        };
        columnText("ColumnTitle", "VERTICAL GROUP");
        columnText("ColumnBody", "CONTENT SIZE FITTER GROWS THIS PANEL TO FIT ITS WRAPPED TEXT");
        columnText("ColumnTail", "WIDTH FIRST, THEN HEIGHT");
    }

    // (3) Grid: 列数 4 固定・右上から埋める・Fitter で縦横とも中身に合わせる。10 個なので最後の行は右寄せの 2 個
    {
        GameObject grid = panel("LayoutGrid", nullptr, 1.0f, 0.0f, -24.0f, 340.0f, 10.0f, 10.0f,
                                { 0.12f, 0.13f, 0.17f, 1.0f }, 10);
        {
            auto* g = grid.AddComponent<UILayoutGroupComponent>();
            g->kind = uilayout::kLayoutGrid;
            g->padding = { 12.0f, 12.0f, 12.0f, 12.0f };
            g->spacing = { 8.0f, 8.0f };
            g->cellSize = { 56.0f, 56.0f };
            g->startCorner = 1; // 右上
            g->constraint = uilayout::kGridFixedColumnCount;
            g->constraintCount = 4;
        }
        {
            auto* f = grid.AddComponent<UIContentSizeFitterComponent>();
            f->horizontalFit = uilayout::kFitPreferred;
            f->verticalFit = uilayout::kFitPreferred;
        }
        const char* const cellNames[10] = { "GridCell0", "GridCell1", "GridCell2", "GridCell3",
                                            "GridCell4", "GridCell5", "GridCell6", "GridCell7",
                                            "GridCell8", "GridCell9" };
        const char* const digits[10] = { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9" };
        for (int i = 0; i < 10; ++i) {
            const float t = static_cast<float>(i) / 9.0f;
            GameObject cell = panel(cellNames[i], &grid, 0.0f, 0.0f, 0.0f, 0.0f, 10.0f, 10.0f,
                                    { 0.20f + 0.55f * t, 0.35f, 0.75f - 0.45f * t, 1.0f }, 11);
            label("GridCellLabel", cell, digits[i], 3.0f, 12);
        }
    }

    // ---- M75f: ウィジェット (Selectable / Toggle / ToggleGroup / Slider) ----
    // ★座標は replay 8 ペア目の入力台本 (UiDemoScriptInput、このファイルの末尾) が押す点と対。動かすなら台本も直す。
    // 左の中段 (垂直 Group の下) に Toggle、右の中段 (Grid の下) に Slider。どちらの箱も既定キャンバスの左上基準で、
    // 中身は箱の左上からの位置。子の構成は Create > UI と同じ uiwidgets::CreateToggle / CreateSlider。
    // ★箱の order は -400 (Title の -500 より手前、ウィジェットの order 0 より奥)。ウィジェットの UIElement は
    //   order 0 なので、箱を 10 にすると箱の後ろに隠れる
    const auto placeTopLeft = [](GameObject& go, float x, float y, float w, float h) {
        auto* rt = go.GetComponent<RectTransformComponent>();
        rt->anchorMin = { 0.0f, 0.0f };
        rt->anchorMax = { 0.0f, 0.0f };
        rt->pivot = { 0.0f, 0.0f };
        rt->anchoredPosition = { x, y };
        rt->sizeDelta = { w, h };
    };
    // 箱の上辺の見出し (左寄せ)
    const auto caption = [&](const char* name, GameObject& parent, const char* text) {
        GameObject go = s.CreateGameObject(name);
        auto* rt = go.AddComponent<RectTransformComponent>();
        rt->anchoredPosition = { 12.0f, 8.0f };
        rt->sizeDelta = { 300.0f, 28.0f };
        auto* el = go.AddComponent<UIElementComponent>();
        el->kind = 1;
        el->align = 3;
        el->fontScale = 2.0f;
        std::snprintf(el->text, sizeof(el->text), "%s", text);
        go.SetParent(parent);
    };

    // (1) Toggle: 群 (allowSwitchOff なし) の A / B、単独、操作不可。箱自身が UIToggleGroup を持つ。
    //     一番下は Selectable を付けた旧来のボタン (色の遷移がハードコードのハイライトに代わる)
    {
        GameObject box = panel("WidgetToggles", nullptr, 0.0f, 0.0f, 24.0f, 470.0f, 330.0f, 310.0f,
                               { 0.12f, 0.13f, 0.17f, 1.0f }, -400);
        box.AddComponent<UIToggleGroupComponent>();
        caption("WidgetTogglesTitle", box, "TOGGLE");
        const char* const names[4] = { "ToggleGroupA", "ToggleGroupB", "ToggleSolo", "ToggleDisabled" };
        const char* const labels[4] = { "GROUP A", "GROUP B", "SOLO", "DISABLED" };
        for (int i = 0; i < 4; ++i) {
            GameObject t = uiwidgets::CreateToggle(s, names[i], labels[i], 2.0f);
            placeTopLeft(t, 12.0f, 40.0f + 48.0f * static_cast<float>(i), 300.0f, 40.0f);
            t.SetParent(box);
            {
                auto* toggle = t.GetComponent<UIToggleComponent>();
                toggle->isOn = (i == 0 || i == 3) ? 1 : 0;
                if (i < 2) {
                    toggle->group = box.Id();
                }
            }
            if (i == 3) {
                t.GetComponent<UISelectableComponent>()->interactable = 0;
            }
        }
        GameObject button = panel("SelectableButton", &box, 0.0f, 0.0f, 12.0f, 244.0f, 300.0f, 52.0f,
                                  { 0.30f, 0.36f, 0.50f, 1.0f }, 0);
        {
            auto* el = button.GetComponent<UIElementComponent>();
            el->kind = 2;
            el->fontScale = 2.0f;
            std::snprintf(el->text, sizeof(el->text), "%s", "SELECTABLE");
        }
        {
            auto* sel = button.AddComponent<UISelectableComponent>();
            sel->normalColor = { 0.8f, 0.8f, 0.8f, 1.0f };
            sel->highlightedColor = { 1.0f, 1.0f, 1.0f, 1.0f };
            sel->pressedColor = { 0.5f, 0.5f, 0.5f, 1.0f };
            sel->selectedColor = { 0.9f, 1.0f, 0.9f, 1.0f };
            sel->colorMultiplier = 1.25f;
        }
    }

    // (2) Slider: 左→右 0..1 / 右→左の整数 0..10 / 操作不可 / 下→上 0..100 (縦)
    {
        GameObject box = panel("WidgetSliders", nullptr, 0.0f, 0.0f, 1340.0f, 560.0f, 560.0f, 320.0f,
                               { 0.12f, 0.13f, 0.17f, 1.0f }, -400);
        caption("WidgetSlidersTitle", box, "SLIDER");
        struct SliderSpec {
            const char* name;
            int direction;
            float x, y, w, h;
            float minValue, maxValue, value;
            int wholeNumbers;
            int interactable;
        };
        const SliderSpec specs[4] = {
            { "SliderLeftToRight", uiwidgets::kSliderLeftToRight, 16.0f, 44.0f, 400.0f, 40.0f, 0.0f, 1.0f, 0.25f, 0, 1 },
            { "SliderWholeRightToLeft", uiwidgets::kSliderRightToLeft, 16.0f, 100.0f, 400.0f, 40.0f, 0.0f, 10.0f, 7.0f, 1, 1 },
            { "SliderDisabled", uiwidgets::kSliderLeftToRight, 16.0f, 156.0f, 400.0f, 40.0f, 0.0f, 1.0f, 0.6f, 0, 0 },
            { "SliderBottomToTop", uiwidgets::kSliderBottomToTop, 460.0f, 44.0f, 40.0f, 240.0f, 0.0f, 100.0f, 30.0f, 0, 1 },
        };
        for (const SliderSpec& sp : specs) {
            GameObject sl = uiwidgets::CreateSlider(s, sp.name, sp.direction);
            placeTopLeft(sl, sp.x, sp.y, sp.w, sp.h);
            sl.SetParent(box);
            {
                auto* slider = sl.GetComponent<UISliderComponent>();
                slider->minValue = sp.minValue;
                slider->maxValue = sp.maxValue;
                slider->value = sp.value;
                slider->wholeNumbers = sp.wholeNumbers;
            }
            sl.GetComponent<UISelectableComponent>()->interactable = sp.interactable;
        }
    }

    // ---- M75g: スクロールとドロップダウン ----
    // 置き場所は上辺中央の行 (LayoutRow) と Title の間の帯 (y 156..326)。子の構成は Create > UI と同じ
    // uiwidgets::CreateScrollView / CreateDropdown。★座標は入力台本 (UiDemoScriptInput) と対
    //
    // (1) Scroll View 360x170: 中身は 10 行の縦の Group + Fitter (高さ 412) で、幅は見える範囲より 200 広い =
    //     縦横とも動く。Elastic + 慣性 (既定)
    {
        GameObject sv = uiwidgets::CreateScrollView(s, "WidgetScrollView");
        placeTopLeft(sv, 470.0f, 156.0f, 360.0f, 170.0f);
        GameObject content(&s.GetWorld(), sv.GetComponent<UIScrollRectComponent>()->content);
        {
            content.GetComponent<RectTransformComponent>()->sizeDelta = { 200.0f, 0.0f };
            {
                auto* g = content.AddComponent<UILayoutGroupComponent>();
                g->kind = uilayout::kLayoutVertical;
                g->padding = { 8.0f, 8.0f, 8.0f, 8.0f };
                g->spacing = { 0.0f, 4.0f };
                g->controlChildWidth = 1;
                g->controlChildHeight = 1;
                g->forceExpandWidth = 1;
                g->forceExpandHeight = 0;
            }
            content.AddComponent<UIContentSizeFitterComponent>()->verticalFit = uilayout::kFitPreferred;
            const char* const rowNames[10] = { "ScrollRow0", "ScrollRow1", "ScrollRow2", "ScrollRow3",
                                               "ScrollRow4", "ScrollRow5", "ScrollRow6", "ScrollRow7",
                                               "ScrollRow8", "ScrollRow9" };
            const char* const rowTexts[10] = { "ROW 0", "ROW 1", "ROW 2", "ROW 3", "ROW 4",
                                               "ROW 5", "ROW 6", "ROW 7", "ROW 8", "ROW 9" };
            for (int i = 0; i < 10; ++i) {
                const float t = static_cast<float>(i) / 9.0f;
                GameObject row = panel(rowNames[i], &content, 0.0f, 0.0f, 0.0f, 0.0f, 10.0f, 10.0f,
                                       { 0.25f + 0.40f * t, 0.30f, 0.55f - 0.25f * t, 1.0f }, 0);
                row.AddComponent<UILayoutElementComponent>()->preferredHeight = 36.0f;
                label("ScrollRowLabel", row, rowTexts[i], 2.0f, 0);
            }
        }
    }

    // (2) Dropdown 300x40: 選択肢 4 つ・値 1。開いた状態で始める = golden に一覧 (手前に出る・高さが選択肢の
    //     数に縮む・選択中の印) が写る。入力台本の最初の押下は Blocker に当たって閉じる
    {
        GameObject dd = uiwidgets::CreateDropdown(s, "WidgetDropdown", 2.0f);
        placeTopLeft(dd, 860.0f, 160.0f, 300.0f, 40.0f);
        {
            auto* d = dd.GetComponent<UIDropdownComponent>();
            d->optionCount = 4;
            d->value = 1;
            d->expanded = true;
            std::snprintf(d->option0, sizeof(d->option0), "%s", "EASY");
            std::snprintf(d->option1, sizeof(d->option1), "%s", "NORMAL");
            std::snprintf(d->option2, sizeof(d->option2), "%s", "HARD");
            std::snprintf(d->option3, sizeof(d->option3), "%s", "EXPERT");
        }
    }

    // ---- M111k: 入力欄 (Input Field) ----
    // 下辺中央の帯 (Toggle の箱と Slider の箱の間、y 972..1072)。子の構成は Create > UI > Input Field と同じ
    // uiwidgets::CreateInputField。★座標は入力台本 (UiDemoScriptInput) と対:
    //   名前 (556,1016)-(876,1060) / パスワード (890,1016)-(1210,1060) / 整数 (1224,1016)-(1544,1060)
    // 名前の欄は「編集中 + フォーカス済み」で始める = golden にキャレットと、欄より長い文字の横スクロールが写る
    // (台本の最初の押下は他を押すので、そこで編集は終わる)。パスワードは '*' の表示、整数は空 = プレースホルダ
    {
        GameObject box = panel("WidgetInputs", nullptr, 0.0f, 0.0f, 540.0f, 972.0f, 1020.0f, 100.0f,
                               { 0.14f, 0.16f, 0.22f, 1.0f }, -400);
        placeTopLeft(box, 540.0f, 972.0f, 1020.0f, 100.0f);
        caption("InputsCaption", box, "INPUT FIELD  NAME / PASSWORD / INTEGER");
        const float fieldX[3] = { 16.0f, 350.0f, 684.0f };
        GameObject fields[3];
        const char* const names[3] = { "InputName", "InputPassword", "InputInteger" };
        // 文字はテストフォント。リポジトリに既定フォントの表 (.fontmetrics.json) が無く、システムフォントで描く構成でも
        // sim (クリック位置) と描画の送り幅が一致する (spec D28)
        const AssetID inputFont = TestFontAsset(ctx);
        for (int i = 0; i < 3; ++i) {
            fields[i] = uiwidgets::CreateInputField(s, names[i], 2.0f, inputFont);
            fields[i].SetParent(box);
            placeTopLeft(fields[i], fieldX[i], 44.0f, 320.0f, 44.0f);
        }
        const auto placeholderOf = [&](GameObject& field, const char* text) {
            GameObject ph(&s.GetWorld(), field.GetComponent<UIInputFieldComponent>()->placeholder);
            std::snprintf(ph.GetComponent<UIElementComponent>()->text, sizeof(ph.GetComponent<UIElementComponent>()->text),
                          "%s", text);
        };
        placeholderOf(fields[0], "NAME");
        placeholderOf(fields[1], "PASSWORD");
        placeholderOf(fields[2], "AGE (NUMBERS ONLY)");
        {
            auto* f = fields[0].GetComponent<UIInputFieldComponent>();
            uiinput::AssignText(f->text, "Wolfgang Amadeus Mozart the Third");
            uiinput::BeginEdit(*f); // キャレットは末尾 = 長い文字は左へスクロールして末尾が見える
            fields[0].GetComponent<UIElementComponent>()->focused = 1;
        }
        {
            auto* f = fields[1].GetComponent<UIInputFieldComponent>();
            f->contentType = kInputContentPassword;
            uiinput::AssignText(f->text, "secret99");
        }
        fields[2].GetComponent<UIInputFieldComponent>()->contentType = kInputContentInteger;

        // ---- M111n: イベント配線 (UIEvents) ----
        // 受け手は GameLogic の UiEventDemo (UiEventHandler に付く。DLL が無ければ付かない)。名前の入力欄 InputName は
        // OnSubmit / OnEndEdit を送る (台本の Enter で確定)。★UIEvents を足すとアーキタイプが移るので、ポインタは取り直す
        GameObject handler = s.CreateGameObject("UiEventHandler");
        AttachScriptIfRegistered(s.GetWorld(), handler.Id(), "UiEventDemo");
        const auto wire = [&](GameObject& go, int slot, int32_t event, const char* message, int32_t value) {
            auto* ev = go.GetComponent<UIEventsComponent>();
            if (ev == nullptr) {
                ev = go.AddComponent<UIEventsComponent>();
            }
            UIEventsComponent::Binding& b = ev->bindings[slot];
            b.event = event;
            b.target = handler.Id();
            b.value = value;
            std::snprintf(b.message, sizeof(b.message), "%s", message);
        };
        wire(fields[0], 0, kUIEventSubmit, "OnNameSubmitted", 0);
        wire(fields[0], 1, kUIEventEndEdit, "OnNameEnded", 0);

        // 配線ボタン: 押すと同じ tick に 2 件が並び順どおり届く。★座標は入力台本 (UiDemoScriptInput) と対:
        // (380,580)-(580,636)。Toggle の箱 (右端 354) と DEFAULT ORDER 100 の箱 (左端 600) の間
        GameObject wired = panel("WiredButton", nullptr, 0.0f, 0.0f, 380.0f, 580.0f, 200.0f, 56.0f,
                                 { 0.62f, 0.32f, 0.30f, 1.0f }, 0);
        {
            auto* el = wired.GetComponent<UIElementComponent>();
            el->kind = 2;
            el->fontScale = 2.0f;
            std::snprintf(el->text, sizeof(el->text), "%s", "WIRED");
        }
        wired.AddComponent<UISelectableComponent>();
        wire(wired, 0, kUIEventClick, "OnWiredClicked", 7);
        wire(wired, 1, kUIEventClick, "OnWiredSecond", -1);
        // SOLO の Toggle: 値が変わるたびに OnWiredChanged (台本で on → off → on の 3 回)
        GameObject solo = s.Find("ToggleSolo");
        if (solo) {
            wire(solo, 0, kUIEventValueChanged, "OnWiredChanged", 0);
        }
    }
}

void UiDemoScriptInput(uint64_t tick, InputSnapshot& lane0)
{
    // 1 手 = [from, to) の区間。ポインタは (x0,y0) → (x1,y1) を線形に動き、buttons / vk はその間ずっと
    // 押している (vk は UINav* / Submit のキー。2 tick 押して離す = pressed のエッジが 1 回)。
    // M75g: wheel はその区間の毎 tick に渡すホイールの生値 (WHEEL_DELTA = 120 が 1 目盛り、負 = 手前へ回す)
    struct Step {
        uint16_t from, to;
        float x0, y0, x1, y1;
        uint8_t buttons;
        uint8_t vk;
        int16_t wheel;
        char16_t ch; // M111k: その区間の毎 tick に文字キューへ入れる 1 文字 (0 = なし)。区間は 1 tick にする
        uint8_t vk2; // M111l: vk と同時に押すキー (Shift など。0 = なし)
    };
    constexpr uint8_t kVkBack = 0x08;   // VK_BACK (M111k: 入力欄の Backspace)
    constexpr uint8_t kVkReturn = 0x0D; // VK_RETURN = UINavSubmit
    constexpr uint8_t kVkShift = 0x10;  // VK_SHIFT (M111l: Shift + ← で選択を伸ばす)
    constexpr uint8_t kVkEscape = 0x1B; // VK_ESCAPE = UINavCancel (M75g)
    constexpr uint8_t kVkLeft = 0x25;   // VK_LEFT = UINavLeft
    constexpr uint8_t kVkRight = 0x27;  // VK_RIGHT = UINavRight
    constexpr uint8_t kVkDown = 0x28;   // VK_DOWN = UINavDown
    constexpr int16_t kWheelDown = -120; // 手前へ 1 目盛り = 中身が上へ動く (下の方が見える)
    // 座標 = 既定キャンバス 1920x1080 の点 (= ゲーム面 px)。BuildUiShowcaseScene の配置から手で解いた値:
    //   Toggle i の Background の中心 (56, 530 + 48i) / SOLO のラベル (206, 626) / SELECTABLE (186, 740)
    //   左→右の溝 x 1366..1746 (y 624) / 右→左 (y 680) / 操作不可 (y 736) / 下→上の溝 y 614..834 (x 1820)
    // M75g: Scroll View (470,156)-(830,326) の見える範囲 (470,156)-(810,306) / 縦のバー x 810..830 / 横のバー
    //   y 306..326。Dropdown (860,160)-(1160,200)、開いた一覧の項目 i は y 206 + 28i から 28 (選択肢 4 つ)
    static constexpr Step kSteps[] = {
        // Toggle A (群で唯一の on): 押しても on のまま = changed は立たない。
        // ★M75g: 1 周目は Dropdown が開いた状態で始まるので、この押下は Blocker に当たって一覧を閉じるだけになる
        { 0, 10, 56, 530, 56, 530, 0, 0 },     { 10, 14, 56, 530, 56, 530, 1, 0 },
        { 14, 20, 56, 530, 56, 530, 0, 0 },
        // Toggle B: B が on になり A が off (群の規則)
        { 20, 30, 56, 578, 56, 578, 0, 0 },    { 30, 34, 56, 578, 56, 578, 1, 0 },
        { 34, 40, 56, 578, 56, 578, 0, 0 },
        // SOLO はラベルの上で押す (文字から Toggle の根へ泡立つ)
        { 40, 50, 206, 626, 206, 626, 0, 0 },  { 50, 54, 206, 626, 206, 626, 1, 0 },
        { 54, 60, 206, 626, 206, 626, 0, 0 },
        // 操作不可の Toggle: 押下を吸うだけで何も起きない
        { 60, 70, 56, 674, 56, 674, 0, 0 },    { 70, 74, 56, 674, 56, 674, 1, 0 },
        { 74, 80, 56, 674, 56, 674, 0, 0 },
        // Selectable 付きのボタン: clicked + フォーカス
        { 80, 90, 186, 740, 186, 740, 0, 0 },  { 90, 94, 186, 740, 186, 740, 1, 0 },
        { 94, 100, 186, 740, 186, 740, 0, 0 },
        // 左→右: 溝を押して値が飛ぶ → 押したまま右へ
        { 100, 110, 1600, 624, 1600, 624, 0, 0 }, { 110, 130, 1600, 624, 1700, 624, 1, 0 },
        { 130, 140, 1700, 624, 1700, 624, 0, 0 },
        // 左→右: つまみを中心から 3 ずらして掴み、左へ (掴んだ位置を保つ)。つまみの中心は 1695 —
        // 直前のドラッグで最後に押していた tick (p=129) の位置。★右端 (1705) はヒットの外 (半開区間)
        { 140, 150, 1698, 624, 1698, 624, 0, 0 }, { 150, 170, 1698, 624, 1450, 624, 1, 0 },
        { 170, 180, 1450, 624, 1450, 624, 0, 0 },
        // キー: 左→右がフォーカス中。右 / 右 / 左で値、下で右→左へ移り、右で値 (右→左なので減る)
        { 180, 182, 1450, 624, 1450, 624, 0, kVkRight }, { 182, 186, 1450, 624, 1450, 624, 0, 0 },
        { 186, 188, 1450, 624, 1450, 624, 0, kVkRight }, { 188, 192, 1450, 624, 1450, 624, 0, 0 },
        { 192, 194, 1450, 624, 1450, 624, 0, kVkLeft },  { 194, 200, 1450, 624, 1450, 624, 0, 0 },
        { 200, 202, 1450, 624, 1450, 624, 0, kVkDown },  { 202, 206, 1450, 624, 1450, 624, 0, 0 },
        { 206, 208, 1450, 624, 1450, 624, 0, kVkRight }, { 208, 212, 1450, 624, 1450, 624, 0, 0 },
        // 下→上: 押して下へドラッグ (値は下ほど小さい)
        { 212, 220, 1820, 700, 1820, 700, 0, 0 }, { 220, 240, 1820, 700, 1820, 800, 1, 0 },
        { 240, 250, 1820, 800, 1820, 800, 0, 0 },
        // 右→左の整数: 溝の中央を押して 5
        { 250, 260, 1556, 680, 1556, 680, 0, 0 }, { 260, 264, 1556, 680, 1556, 680, 1, 0 },
        { 264, 270, 1556, 680, 1556, 680, 0, 0 },
        // SOLO を押して off → Enter (Submit) で on に戻す
        { 270, 280, 56, 626, 56, 626, 0, 0 },  { 280, 284, 56, 626, 56, 626, 1, 0 },
        { 284, 290, 56, 626, 56, 626, 0, 0 },  { 290, 292, 56, 626, 56, 626, 0, kVkReturn },
        { 292, 300, 56, 626, 56, 626, 0, 0 },
        // 操作不可の Slider: 押してドラッグしても値は動かない
        { 300, 306, 1600, 736, 1600, 736, 0, 0 }, { 306, 316, 1600, 736, 1650, 736, 1, 0 },
        { 316, 320, 1650, 736, 1650, 736, 0, 0 },
        // ---- M75g ----
        // Scroll View: ホイールを手前へ 3 目盛り (1 目盛りずつ間を空ける)
        { 320, 330, 640, 230, 640, 230, 0, 0 },
        { 330, 331, 640, 230, 640, 230, 0, 0, kWheelDown }, { 331, 334, 640, 230, 640, 230, 0, 0 },
        { 334, 335, 640, 230, 640, 230, 0, 0, kWheelDown }, { 335, 338, 640, 230, 640, 230, 0, 0 },
        { 338, 339, 640, 230, 640, 230, 0, 0, kWheelDown }, { 339, 346, 640, 230, 640, 230, 0, 0 },
        // 行をつかんで上へ投げる: 閾値を越えた tick に ScrollRect がドラッグを引き取り、離した後は慣性で滑って
        // 下端を越えた分を Elastic で戻す
        { 346, 356, 640, 250, 640, 150, 1, 0 }, { 356, 380, 640, 150, 640, 150, 0, 0 },
        // 縦のバー: 溝の上端より上 (バーの背景) を押して値 1 (上端) へ → 押したまま下へ (つまみが付いてくる)
        { 380, 384, 820, 165, 820, 165, 1, 0 }, { 384, 396, 820, 165, 820, 290, 1, 0 },
        { 396, 402, 820, 290, 820, 290, 0, 0 },
        // 横のバー: 右寄りを押す (つまみの中心が押した点へ飛ぶ)
        { 402, 406, 780, 316, 780, 316, 1, 0 }, { 406, 412, 780, 316, 780, 316, 0, 0 },
        // Dropdown: 開く → 項目 2 (HARD) を押す = 値 2 で閉じる。★離す tick は根の上に置く (離すと同時に
        // 項目へ動かすと、まだ一覧が開いていないので根の外で離したことになり開かない。1 回踏んだ)
        { 412, 416, 1010, 180, 1010, 180, 1, 0 }, { 416, 418, 1010, 180, 1010, 180, 0, 0 },
        { 418, 422, 1010, 276, 1010, 276, 0, 0 },
        { 422, 426, 1010, 276, 1010, 276, 1, 0 }, { 426, 432, 1010, 276, 1010, 276, 0, 0 },
        // 開く (選択中の項目 2 にフォーカス。カーソルは根の上 = Blocker なので項目を奪わない) → 下 (項目 3) →
        // Enter = 値 3 (EXPERT) で閉じる
        { 432, 436, 1010, 180, 1010, 180, 1, 0 }, { 436, 440, 1010, 180, 1010, 180, 0, 0 },
        { 440, 442, 1010, 180, 1010, 180, 0, kVkDown }, { 442, 446, 1010, 180, 1010, 180, 0, 0 },
        { 446, 448, 1010, 180, 1010, 180, 0, kVkReturn }, { 448, 452, 1010, 180, 1010, 180, 0, 0 },
        // 開く → Escape (Cancel) で閉じる = 値は変わらない
        { 452, 456, 1010, 180, 1010, 180, 1, 0 }, { 456, 460, 1010, 180, 1010, 180, 0, 0 },
        { 460, 462, 1010, 180, 1010, 180, 0, kVkEscape }, { 462, 466, 1010, 180, 1010, 180, 0, 0 },
        // 開く → 一覧の外 (Title の上) を押す = Blocker で閉じる
        { 466, 470, 1010, 180, 1010, 180, 1, 0 }, { 470, 476, 1010, 180, 700, 450, 0, 0 },
        { 476, 480, 700, 450, 700, 450, 1, 0 },   { 480, 490, 700, 450, 700, 450, 0, 0 },
        // ---- M111k / M111l: 入力欄 (名前 (716,1038) / パスワード (1050,1038) / 整数 (1384,1038) の中心) ----
        // ★1 周を通すには replay が 630 tick 以上要る (tools\replay_verify.bat の ui ペアは 660 tick)。
        // ★離す tick も欄の上 (根の外で離すと押下が欄に残らない)
        // 名前: 左端を押して編集を始め (キャレットは先頭)、押したまま右へ動かして "Wolfgang A" を選び (ドラッグ選択)、
        //   "M" を打つ (選択を置き換える)。続けて "oz" を打ち、Shift + ← を 2 回押して "oz" を選び (選択を伸ばす)、
        //   Backspace で消し、Enter で確定
        { 490, 496, 700, 450, 568, 1038, 0, 0 },   { 496, 500, 568, 1038, 568, 1038, 1, 0 },
        { 500, 512, 568, 1038, 726, 1038, 1, 0 },  { 512, 516, 726, 1038, 726, 1038, 0, 0 },
        { 516, 517, 726, 1038, 726, 1038, 0, 0, 0, u'M' }, { 517, 520, 726, 1038, 726, 1038, 0, 0 },
        { 520, 521, 726, 1038, 726, 1038, 0, 0, 0, u'o' }, { 521, 523, 726, 1038, 726, 1038, 0, 0 },
        { 523, 524, 726, 1038, 726, 1038, 0, 0, 0, u'z' }, { 524, 527, 726, 1038, 726, 1038, 0, 0 },
        { 527, 529, 726, 1038, 726, 1038, 0, kVkLeft, 0, 0, kVkShift }, { 529, 531, 726, 1038, 726, 1038, 0, 0 },
        { 531, 533, 726, 1038, 726, 1038, 0, kVkLeft, 0, 0, kVkShift }, { 533, 536, 726, 1038, 726, 1038, 0, 0 },
        { 536, 538, 726, 1038, 726, 1038, 0, kVkBack },    { 538, 541, 726, 1038, 726, 1038, 0, 0 },
        { 541, 543, 726, 1038, 726, 1038, 0, kVkReturn },  { 543, 545, 726, 1038, 726, 1038, 0, 0 },
        // 整数: 押して "a4b2" を打つ = 数字だけが入る ("42") → Enter
        { 545, 548, 726, 1038, 1384, 1038, 0, 0 },         { 548, 552, 1384, 1038, 1384, 1038, 1, 0 },
        { 552, 555, 1384, 1038, 1384, 1038, 0, 0 },
        { 555, 556, 1384, 1038, 1384, 1038, 0, 0, 0, u'a' }, { 556, 558, 1384, 1038, 1384, 1038, 0, 0 },
        { 558, 559, 1384, 1038, 1384, 1038, 0, 0, 0, u'4' }, { 559, 561, 1384, 1038, 1384, 1038, 0, 0 },
        { 561, 562, 1384, 1038, 1384, 1038, 0, 0, 0, u'b' }, { 562, 564, 1384, 1038, 1384, 1038, 0, 0 },
        { 564, 565, 1384, 1038, 1384, 1038, 0, 0, 0, u'2' }, { 565, 568, 1384, 1038, 1384, 1038, 0, 0 },
        { 568, 570, 1384, 1038, 1384, 1038, 0, kVkReturn }, { 570, 572, 1384, 1038, 1384, 1038, 0, 0 },
        // パスワード: 押して 'x' を打ち、Escape で編集開始前の値へ戻す (restoreOnEscape)
        { 572, 576, 1384, 1038, 1050, 1038, 0, 0 },        { 576, 579, 1050, 1038, 1050, 1038, 1, 0 },
        { 579, 582, 1050, 1038, 1050, 1038, 0, 0 },
        { 582, 583, 1050, 1038, 1050, 1038, 0, 0, 0, u'x' }, { 583, 585, 1050, 1038, 1050, 1038, 0, 0 },
        { 585, 587, 1050, 1038, 1050, 1038, 0, kVkEscape }, { 587, 589, 1050, 1038, 1050, 1038, 0, 0 },
        // ---- M111n: 配線ボタン WIRED (480,608) の中心。押して離す = clicked → UIEvents の 2 件が同じ tick に届く ----
        { 589, 592, 1050, 1038, 480, 608, 0, 0 },          { 592, 596, 480, 608, 480, 608, 1, 0 },
        { 596, 600, 480, 608, 480, 608, 0, 0 },
    };
    constexpr uint64_t kStart = 30;   // シーンが落ち着くまで待つ
    constexpr uint64_t kPeriod = 600; // 1 周 600 tick (入力欄の台本が最後に付く。replay は kStart + 1 周 = 630 tick 以上で全部通る)

    float x = 8.0f; // 待機位置: 背景だけがある左下の隅
    float y = 1072.0f;
    uint8_t buttons = 0;
    uint8_t vk = 0;
    int16_t wheel = 0;
    char16_t ch = 0;
    uint8_t vk2 = 0;
    if (tick >= kStart) {
        const uint64_t p = (tick - kStart) % kPeriod;
        for (const Step& st : kSteps) {
            if (p >= st.from && p < st.to) {
                const float t = static_cast<float>(p - st.from) / static_cast<float>(st.to - st.from);
                x = st.x0 + (st.x1 - st.x0) * t;
                y = st.y0 + (st.y1 - st.y0) * t;
                buttons = st.buttons;
                vk = st.vk;
                wheel = st.wheel;
                ch = st.ch;
                vk2 = st.vk2;
                break;
            }
        }
    }
    lane0.surfW = 1920; // 合成入力と同じく基準解像度に固定 (窓の大きさを混ぜない)
    lane0.surfH = 1080;
    lane0.mouseSurfX = x;
    lane0.mouseSurfY = y;
    lane0.mouseX = static_cast<int32_t>(x);
    lane0.mouseY = static_cast<int32_t>(y);
    lane0.mouseButtons = buttons;
    // M75g: ホイールも置き換える (キーと同じ理由 — 同じフレームの 2 本目の tick に残らないように)
    lane0.wheelDelta = wheel;
    // ★キーは OR ではなく丸ごと置き換える。同じフレームで回る 2 本目以降の tick は前の tick が書いた
    //   ctx.inputs[0] を受け取るので、OR だと押したキーが消えず pressed のエッジが立たない
    for (uint8_t& k : lane0.keys) {
        k = 0;
    }
    if (vk != 0) {
        lane0.keys[vk >> 3] |= static_cast<uint8_t>(1u << (vk & 7));
    }
    if (vk2 != 0) {
        lane0.keys[vk2 >> 3] |= static_cast<uint8_t>(1u << (vk2 & 7));
    }
    // M111k: 文字キューも丸ごと置き換える (前の tick の文字を持ち越さない)
    for (uint16_t& c : lane0.chars) {
        c = 0;
    }
    lane0.charCount = 0;
    if (ch != 0) {
        lane0.chars[0] = static_cast<uint16_t>(ch);
        lane0.charCount = 1;
    }
}

} // namespace mye

namespace mye {

// ---- M111g: 文字のショーケース (--ui-text-demo) ----
// golden `ui_text` の被写体。タイトル画面の 1 枚として見られる絵にする: 暗いグラデーションの背景、大見出し、
// 既定フォント / 既定フォント + UITextStyle / フォントアセットの 3 枚の見本札、倍率の階段 (fontScale 1〜12)、折返し。
// ★フォントアセットは assets\ui\fonts\ のテストフォント (OFL)。golden は --font-embedded で撮るので、
//   既定フォントは内蔵 8x8、フォントアセットを指定した要素だけが M PLUS 1p で描かれる (どの機械でも同じ絵)。
// ★積み増しはこの関数の末尾へ (前へ挿すと entity.index = 描画順の同値キーが動く)
void BuildUiTextShowcaseScene(EngineContext& ctx)
{
    Scene& s = *ctx.scene;
    s.SetName("ui_text_showcase");

    GameObject cam = s.CreateGameObject("Main Camera");
    cam.SetLocalPosition(0.0f, 2.0f, -8.0f);
    cam.AddComponent<CameraComponent>()->isPrimary = 1;

    const AssetID testFont = TestFontAsset(ctx);

    // 左上基準の矩形 (anchor == pivot == 左上)。RectTransform を先に足す (後だとポインタが無効になる)
    const auto place = [&](GameObject& go, float x, float y, float w, float h) {
        auto* rt = go.AddComponent<RectTransformComponent>();
        rt->anchorMin = { 0.0f, 0.0f };
        rt->anchorMax = { 0.0f, 0.0f };
        rt->pivot = { 0.0f, 0.0f };
        rt->anchoredPosition = { x, y };
        rt->sizeDelta = { w, h };
    };
    const auto panel = [&](const char* name, float x, float y, float w, float h,
                           DirectX::XMFLOAT4 color, int order) {
        GameObject go = s.CreateGameObject(name);
        place(go, x, y, w, h);
        auto* el = go.AddComponent<UIElementComponent>();
        el->kind = 0;
        el->color = color;
        el->order = order;
        return go;
    };
    // 文字。font が 0 かつ styled=false なら旧経路 (UITextStyle 無し)。styled なら共通組版 + SDF
    const auto text = [&](const char* name, float x, float y, float w, float h, const char* str,
                          float fontScale, DirectX::XMFLOAT4 color, int align, bool wrap, bool styled,
                          AssetID font, int kind = 1) {
        GameObject go = s.CreateGameObject(name);
        place(go, x, y, w, h);
        {
            auto* el = go.AddComponent<UIElementComponent>();
            el->kind = kind;
            el->color = color;
            el->fontScale = fontScale;
            el->order = 20;
            el->align = align;
            el->wrap = wrap ? 1 : 0;
            std::snprintf(el->text, sizeof(el->text), "%s", str);
        }
        if (styled) {
            go.AddComponent<UITextStyleComponent>()->font = font; // el のポインタはここで捨てる
        }
        return go;
    };
    const AssetID none = {};

    // ---- 背景: 縦のグラデーション (18 帯) と、見出し下の細い光の線 ----
    panel("Background", 0.0f, 0.0f, 1920.0f, 1080.0f, { 0.02f, 0.03f, 0.07f, 1.0f }, -1000);
    for (int i = 0; i < 18; ++i) {
        const float t = static_cast<float>(i) / 17.0f;
        char name[32];
        std::snprintf(name, sizeof(name), "Gradient%02d", i);
        panel(name, 0.0f, 60.0f * static_cast<float>(i), 1920.0f, 60.0f,
              { 0.075f - 0.055f * t, 0.105f - 0.075f * t, 0.215f - 0.150f * t, 1.0f }, -999);
    }
    panel("Rule", 120.0f, 306.0f, 1680.0f, 3.0f, { 0.38f, 0.62f, 1.0f, 0.85f }, -900);

    // ---- 大見出し (SDF の大きな文字) と、右上の 12 倍の見本 ----
    {
        // 大見出しは縁取り + 影 (M111h)。UITextStyle のポインタはほかの AddComponent で無効になるので使い捨て
        GameObject title = text("Title", 108.0f, 52.0f, 1200.0f, 140.0f, "ひかりの塔", 11.0f,
                                { 0.97f, 0.98f, 1.0f, 1.0f }, 0, false, true, testFont);
        auto* st = title.GetComponent<UITextStyleComponent>();
        st->outline = true;
        st->outlineColor = { 0.10f, 0.22f, 0.55f, 1.0f };
        st->outlineWidth = 3.0f;
        st->shadow = true;
        st->shadowColor = { 0.0f, 0.0f, 0.0f, 0.75f };
        st->shadowOffset = { 5.0f, 6.0f };
        st->shadowSoftness = 0.6f;
    }
    text("Subtitle", 116.0f, 190.0f, 1300.0f, 44.0f, "SDF text  /  font asset  /  any scale", 3.2f,
         { 0.50f, 0.74f, 1.0f, 1.0f }, 0, false, true, testFont);
    text("Scale12", 1420.0f, 36.0f, 420.0f, 140.0f, "Ag", 12.0f, { 1.0f, 0.80f, 0.30f, 1.0f }, 0, false, true,
         testFont);
    text("Scale12Caption", 1428.0f, 184.0f, 420.0f, 30.0f, "fontScale 12", 2.4f, { 0.75f, 0.80f, 0.92f, 1.0f }, 0,
         false, true, testFont);

    // ---- タイトル画面のボタン (kind 2 のラベルも書式付き) ----
    {
        GameObject start = text("StartButton", 120.0f, 244.0f, 250.0f, 52.0f, "START", 3.4f, { 0.17f, 0.40f, 0.86f, 1.0f },
                                4, false, true, testFont, 2);
        (void)start;
        GameObject options = text("OptionsButton", 390.0f, 244.0f, 250.0f, 52.0f, "OPTIONS", 3.4f,
                                  { 0.20f, 0.24f, 0.36f, 1.0f }, 4, false, true, testFont, 2);
        (void)options;
    }

    // ---- 見本札 3 枚: 既定フォント (旧経路) / 既定フォント + UITextStyle / フォントアセット + UITextStyle ----
    const char* const cardHeads[3] = { "Default font", "Default + UITextStyle", "Font asset + UITextStyle" };
    const char* const kBody = "The quick brown fox jumps over the lazy dog 0123456789";
    for (int i = 0; i < 3; ++i) {
        const float x = 120.0f + 570.0f * static_cast<float>(i);
        char name[32];
        std::snprintf(name, sizeof(name), "CardEdge%d", i);
        panel(name, x - 2.0f, 338.0f, 544.0f, 300.0f, { 0.32f, 0.50f, 0.85f, 0.65f }, 0);
        std::snprintf(name, sizeof(name), "Card%d", i);
        panel(name, x, 340.0f, 540.0f, 296.0f, { 0.07f, 0.09f, 0.17f, 0.96f }, 1);
        std::snprintf(name, sizeof(name), "CardHead%d", i);
        text(name, x + 24.0f, 356.0f, 492.0f, 36.0f, cardHeads[i], 2.6f, { 1.0f, 0.82f, 0.46f, 1.0f }, 0, false,
             true, testFont);
        std::snprintf(name, sizeof(name), "CardBody%d", i);
        text(name, x + 24.0f, 408.0f, 492.0f, 140.0f, kBody, 3.6f, { 0.93f, 0.95f, 1.0f, 1.0f }, 0, true, i != 0,
             i == 2 ? testFont : none);
    }
    text("CardJapanese", 120.0f + 570.0f * 2.0f + 24.0f, 560.0f, 492.0f, 60.0f, "日本語もそのまま描けます", 3.2f,
         { 0.62f, 0.92f, 0.72f, 1.0f }, 0, true, true, testFont);

    // ---- 倍率の階段 (左) と、折返し (右) ----
    struct Step { const char* label; float scale; float y; float h; };
    const Step steps[4] = { { "fontScale 1   The quick brown fox", 1.0f, 676.0f, 14.0f },
                            { "fontScale 2   The quick brown fox", 2.0f, 700.0f, 26.0f },
                            { "fontScale 4   The quick brown fox", 4.0f, 740.0f, 46.0f },
                            { "fontScale 6   The quick", 6.0f, 800.0f, 66.0f } };
    for (int i = 0; i < 4; ++i) {
        char name[32];
        std::snprintf(name, sizeof(name), "Step%d", i);
        text(name, 120.0f, steps[i].y, 840.0f, steps[i].h, steps[i].label, steps[i].scale,
             { 0.94f, 0.96f, 1.0f, 1.0f }, 0, false, true, testFont);
    }
    panel("WrapEdge", 1018.0f, 676.0f, 784.0f, 300.0f, { 0.32f, 0.50f, 0.85f, 0.65f }, 0);
    panel("WrapCard", 1020.0f, 678.0f, 780.0f, 296.0f, { 0.07f, 0.09f, 0.17f, 0.96f }, 1);
    text("WrapText", 1048.0f, 700.0f, 724.0f, 250.0f,
         "文字単位で折り返します。レイアウトの計測と描画が同じ組版関数を通るので、箱と文字はずれません。",
         3.4f, { 0.93f, 0.95f, 1.0f, 1.0f }, 0, true, true, testFont);
    text("Footer", 120.0f, 1010.0f, 1200.0f, 36.0f, "UITextStyle  ·  SDF atlas  ·  one shaper for layout and drawing",
         2.4f, { 0.55f, 0.62f, 0.78f, 1.0f }, 0, false, true, testFont);

    // ---- M111h: 太字・字間・行間・縁取り・影 (積み増しはここから。前へ挿さない) ----
    // 書式を足した文字。font = none は既定フォント (--font-embedded の golden では内蔵 8x8)
    const auto fancy = [&](const char* name, float x, float y, float w, float h, const char* str, float fontScale,
                           DirectX::XMFLOAT4 color, AssetID font, const auto& setup) {
        GameObject go = text(name, x, y, w, h, str, fontScale, color, 0, false, true, font);
        setup(*go.GetComponent<UITextStyleComponent>());
        return go;
    };
    // 太字と通常の対比、字間 (広く / 詰める)
    fancy("BoldRegular", 700.0f, 36.0f, 640.0f, 44.0f, "Regular  通常 Ag", 4.0f, { 0.94f, 0.96f, 1.0f, 1.0f }, testFont,
          [](UITextStyleComponent&) {});
    fancy("BoldBold", 700.0f, 84.0f, 640.0f, 44.0f, "Bold  太字 Ag", 4.0f, { 0.94f, 0.96f, 1.0f, 1.0f }, testFont,
          [](UITextStyleComponent& st) { st.bold = true; });
    fancy("SpacingWide", 700.0f, 132.0f, 640.0f, 44.0f, "Wide +40", 3.2f, { 0.62f, 0.92f, 0.72f, 1.0f }, testFont,
          [](UITextStyleComponent& st) { st.characterSpacing = 40.0f; });
    fancy("SpacingTight", 1060.0f, 132.0f, 300.0f, 44.0f, "Tight -10", 3.2f, { 0.62f, 0.92f, 0.72f, 1.0f }, testFont,
          [](UITextStyleComponent& st) { st.characterSpacing = -10.0f; });
    // 行間 (0 / +60 / 詰める。右端は既定フォント = golden では 8x8)
    fancy("LineSpacing0", 120.0f, 880.0f, 260.0f, 70.0f, "Lines 0\nsecond line", 2.6f, { 0.94f, 0.96f, 1.0f, 1.0f },
          testFont, [](UITextStyleComponent&) {});
    fancy("LineSpacing60", 400.0f, 880.0f, 260.0f, 90.0f, "Lines +60\nsecond line", 2.6f, { 0.94f, 0.96f, 1.0f, 1.0f },
          testFont, [](UITextStyleComponent& st) { st.lineSpacing = 60.0f; });
    fancy("LineSpacing8x8", 680.0f, 880.0f, 280.0f, 90.0f, "8x8 lines +60\nsecond line", 2.6f,
          { 0.94f, 0.96f, 1.0f, 1.0f }, none, [](UITextStyleComponent& st) { st.lineSpacing = 60.0f; });
    // 既定フォント (golden では内蔵 8x8) の縁取り・影・太字・字間
    fancy("Embedded8x8Outline", 1048.0f, 818.0f, 724.0f, 46.0f, "8x8 outline + shadow", 3.8f,
          { 1.0f, 0.86f, 0.40f, 1.0f }, none, [](UITextStyleComponent& st) {
              st.outline = true;
              st.outlineColor = { 0.45f, 0.10f, 0.05f, 1.0f };
              st.outlineWidth = 1.0f;
              st.shadow = true;
              st.shadowColor = { 0.0f, 0.0f, 0.0f, 0.7f };
              st.shadowOffset = { 4.0f, 4.0f };
          });
    fancy("Embedded8x8Bold", 1048.0f, 872.0f, 724.0f, 46.0f, "8x8 bold", 3.8f, { 0.94f, 0.96f, 1.0f, 1.0f }, none,
          [](UITextStyleComponent& st) { st.bold = true; });
    fancy("Embedded8x8Spacing", 1048.0f, 922.0f, 724.0f, 40.0f, "8x8 spacing +30", 3.2f,
          { 0.62f, 0.92f, 0.72f, 1.0f }, none, [](UITextStyleComponent& st) { st.characterSpacing = 30.0f; });
    // 本体 + 縁取り + 影の SDF (テストフォント) を濃い札に載せる
    fancy("SdfOutlineShadow", 1380.0f, 236.0f, 460.0f, 60.0f, "Outline + Shadow", 4.4f, { 1.0f, 0.97f, 0.88f, 1.0f },
          testFont, [](UITextStyleComponent& st) {
              st.outline = true;
              st.outlineColor = { 0.55f, 0.20f, 0.05f, 1.0f };
              st.outlineWidth = 1.6f;
              st.shadow = true;
              st.shadowColor = { 0.0f, 0.0f, 0.0f, 0.65f };
              st.shadowOffset = { 3.0f, 3.5f };
              st.shadowSoftness = 0.5f;
          });

    // ---- M111i: Auto Size (同じ文字列を大きさの違う 3 つの箱へ) と Overflow (切り詰め / 末尾「…」) ----
    // 箱 (板) の矩形がそのまま文字の矩形。板 = 縁色 + 暗い面の 2 枚
    const auto box = [&](const char* name, float x, float y, float w, float h) {
        char n[48];
        std::snprintf(n, sizeof(n), "%sEdge", name);
        panel(n, x - 2.0f, y - 2.0f, w + 4.0f, h + 4.0f, { 0.32f, 0.50f, 0.85f, 0.65f }, 0);
        std::snprintf(n, sizeof(n), "%sFace", name);
        panel(n, x, y, w, h, { 0.07f, 0.09f, 0.17f, 0.96f }, 1);
    };
    struct AutoBox { const char* name; float x; float y; float w; float h; };
    const AutoBox autoBoxes[3] = { { "AutoLarge", 640.0f, 678.0f, 330.0f, 100.0f },
                                   { "AutoMedium", 640.0f, 794.0f, 200.0f, 56.0f },
                                   { "AutoSmall", 856.0f, 794.0f, 114.0f, 56.0f } };
    for (const AutoBox& b : autoBoxes) {
        box(b.name, b.x, b.y, b.w, b.h);
        GameObject go = text(b.name, b.x, b.y, b.w, b.h, "Auto Size", 1.0f, { 0.62f, 0.92f, 0.72f, 1.0f }, 4, false, true,
                             testFont);
        auto* st = go.GetComponent<UITextStyleComponent>();
        st->autoSize = true;
        st->fontScaleMin = 1.0f;
        st->fontScaleMax = 12.0f;
    }
    // 折り返す文字を高さで切る / 末尾に「…」を付ける / 1 行を幅で切って「…」を付ける
    struct OverflowBox { const char* name; float x; float y; float w; float h; const char* str; int overflow; bool wrap; };
    const OverflowBox overflowBoxes[3] = {
        { "TruncateBox", 1020.0f, 992.0f, 240.0f, 66.0f, "Truncate: the quick brown fox jumps over the lazy dog", 1, true },
        { "EllipsisBox", 1280.0f, 992.0f, 240.0f, 66.0f, "Ellipsis: the quick brown fox jumps over the lazy dog", 2, true },
        { "EllipsisLine", 1540.0f, 992.0f, 240.0f, 36.0f, "One line that is far too long for this box", 2, false },
    };
    for (const OverflowBox& b : overflowBoxes) {
        box(b.name, b.x, b.y, b.w, b.h);
        GameObject go = text(b.name, b.x, b.y, b.w, b.h, b.str, 2.8f, { 0.93f, 0.95f, 1.0f, 1.0f }, 0, b.wrap, true,
                             testFont);
        go.GetComponent<UITextStyleComponent>()->overflow = b.overflow;
    }

    // ---- M111j: リッチテキスト (色の切替・太字・大きさの混在 1 行。ボタンと SdfOutlineShadow の間の空き) ----
    text("RichLine", 660.0f, 246.0f, 710.0f, 56.0f,
         "Rich <color=#FF7A45>colour</color> <b>bold</b> <size=170%>big</size> and <size=60%>small</size> "
         "<color=#5FE0A0><b>mix</b></color>",
         3.0f, { 0.93f, 0.95f, 1.0f, 1.0f }, 0, false, true, testFont);
}

} // namespace mye
