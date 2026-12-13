//====================================================================================
//                          UITextSelfTest.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          UITextStyle・共通組版・導出送り幅・フォントの fingerprint (M111g) の回帰テスト
//====================================================================================
#include "Engine/Engine/UI/UISelfTest.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "Engine/Core/Asset/AssetGuidResolver.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/ComponentRegistry.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/UI/UIFontLibrary.h"
#include "Engine/Engine/UI/UIFontMetricsCook.h"
#include "Engine/Engine/UI/UILayout.h"
#include "Engine/Engine/UI/UITextMetrics.h"
#include "Engine/Engine/UI/UIRenderer.h" // uirender::ClipQuad (M111q)
#include "Engine/Engine/UI/UITextShape.h"

namespace mye {
namespace {

constexpr uint64_t kTestFontGuid = 0x7E57F0A7ull;
const char* const kTestFontRelPath = "assets\\ui\\fonts\\MPLUS1p-Regular.ttf";

std::wstring ResolveTestFont(void* user, uint64_t guid)
{
    const auto* path = static_cast<const std::wstring*>(user);
    return guid == kTestFontGuid ? *path : std::wstring();
}

bool ReadAll(const std::filesystem::path& p, std::vector<uint8_t>& out)
{
    std::ifstream f(p, std::ios::binary);
    if (!f) {
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return !out.empty();
}

} // namespace

bool RunUITextSelfTest()
{
    MYE_LOG_INFO("==== UI text (M111g) self test ====");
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

    // ---- コンポーネント: サイズ・UI 専用の脇役扱い・既定値 ----
    {
        static_assert(sizeof(UITextStyleComponent) == 88, "UITextStyle の ABI/保存サイズ");
        World w;
        const EntityID e = w.CreateEntity("styled");
        w.AddComponent<RectTransformComponent>(e);
        w.AddComponent<UIElementComponent>(e);
        w.AddComponent<UITextStyleComponent>(e);
        w.ApplyStructuralChanges();
        const auto* st = w.GetComponent<UITextStyleComponent>(e);
        check(st != nullptr && st->font.value == 0 && st->richText == 1 && st->fontScaleMax > st->fontScaleMin,
              "textstyle: defaults (no font asset, rich text on)");
        check(uilayout::IsUiOnlyEntity(w, e), "textstyle: an entity with UITextStyle stays UI-only");
    }

    // ---- World::Clear の回数 (UIRenderer が「シーンを読み込んだ」を見分けて先焼きする) ----
    {
        World w;
        const uint32_t before = w.ClearCount();
        w.CreateEntity("a");
        w.Clear();
        w.Clear();
        check(w.ClearCount() == before + 2, "world: ClearCount counts every Clear (the UI renderer's scene-load detector)");
    }

    // ---- テストフォント (相対パスで読む = リポジトリルートで走らせる前提。他の selftest と同じ) ----
    std::vector<uint8_t> ttf;
    const std::filesystem::path fontPath = std::filesystem::absolute(kTestFontRelPath);
    const bool haveFont = ReadAll(fontPath, ttf);
    check(haveFont, "font: test font assets/ui/fonts/MPLUS1p-Regular.ttf is readable (run from the repo root)");
    if (!haveFont) {
        MYE_LOG_ERROR("==== UI text self test: %d FAILURE(S) ====", failCount);
        return false;
    }

    uitext::FontFace face;
    check(face.LoadBorrowed(ttf.data(), ttf.size()), "font: test font opens as TrueType");

    // 被覆: ASCII / ひらがな / カタカナ / 代表的な常用漢字
    {
        bool ascii = true;
        for (uint32_t cp = 0x20; cp < 0x7F; ++cp) {
            ascii = ascii && face.HasGlyph(cp);
        }
        bool kana = true;
        for (uint32_t cp = 0x3041; cp <= 0x3093; ++cp) {
            kana = kana && face.HasGlyph(cp);
        }
        for (uint32_t cp = 0x30A1; cp <= 0x30F6; ++cp) {
            kana = kana && face.HasGlyph(cp);
        }
        // 日本語の見本文に使う漢字 (ひかりの塔 / 日本語 / 文字 / 折返 ...)
        bool kanji = true;
        for (uint32_t cp : { 0x5149u, 0x5854u, 0x65E5u, 0x672Cu, 0x8A9Eu, 0x6587u, 0x5B57u, 0x5358u, 0x4F4Du,
                             0x6298u, 0x8FD4u, 0x8A08u, 0x6E2Cu, 0x63CFu, 0x753Bu, 0x540Cu, 0x7D44u, 0x7248u }) {
            kanji = kanji && face.HasGlyph(cp);
        }
        check(ascii && kana && kanji, "font: test font covers ASCII, hiragana, katakana and the demo kanji");
    }

    // ---- 導出送り幅 == cook の表 (全コードポイント) ----
    {
        uitext::FontMetrics cooked;
        std::string err;
        const bool ok = uitext::CookFontMetricsFromTtf(ttf, "MPLUS1p-Regular.ttf", cooked, &err);
        // 表に載る文字は表の値と、載らない文字は '?' の値 (無ければ固定) と一致する。BMP 外・制御文字も含め全域を見る
        const uint16_t fallback = cooked.Has('?') ? cooked.AdvanceOf('?') : uitext::kFixedAdvance;
        uint32_t mismatch = 0;
        uint32_t firstBad = 0;
        for (uint32_t cp = 0; cp <= 0x10FFFF; ++cp) {
            const uint16_t derived = face.Advance(cp);
            const uint16_t expect = cooked.Has(cp) ? cooked.AdvanceOf(cp) : fallback;
            if (derived != expect) {
                if (mismatch == 0) {
                    firstBad = cp;
                }
                ++mismatch;
            }
        }
        if (mismatch != 0) {
            MYE_LOG_ERROR("    first mismatch U+%04X: derived %u vs cook %u", firstBad, face.Advance(firstBad),
                          cooked.Has(firstBad) ? cooked.AdvanceOf(firstBad) : fallback);
        }
        check(ok && mismatch == 0 && cooked.GlyphCount() > 1000,
              "advance: derived advances equal the cook output for every code point (0..10FFFF)");
    }

    // ---- 共通組版: Measure (sim) と ShapeForRender (描画) が同じ答え ----
    {
        std::wstring pathHolder = fontPath.wstring();
        assetguid::Install(&ResolveTestFont, &pathHolder);
        uitext::Fonts().Clear();

        const char* const strings[] = {
            "", "A", "Hello, world", "The quick brown fox jumps over the lazy dog 0123456789",
            "ひかりの塔", "日本語もそのまま描けます", "A\nBB\nCCC", "line one\n\nline three\n",
            "WWWWWWWWWWWWWWWWWWWWWWWW", "iiiiiiiiiiiiiiiiiiiiiiii", "混在 mixed テキスト 123 \xF0\x9F\x98\x80 end",
            "tab\there ctrl\x01x",
        };
        const float scales[] = { 1.0f, 2.0f, 3.5f, 12.0f };
        const float widths[] = { 0.0f, 40.0f, 200.0f, 900.0f };

        // 既定フォント側 (フォントアセット無し) は「表」を持つ場合と持たない場合の両方で見る。
        // 描画の defaultFace = nullptr (内蔵 8x8 相当) と、face を渡した場合 (表が空 = 導出) を確かめる
        const uitext::FontMetrics savedMetrics = uitext::ActiveFontMetrics();
        uitext::FontMetrics table;
        uitext::CookFontMetricsFromTtf(ttf, "MPLUS1p-Regular.ttf", table, nullptr);

        uint32_t cases = 0;
        uint32_t bad = 0;
        for (int variant = 0; variant < 3; ++variant) {
            // variant 0: フォントアセット指定 (sim も描画も導出表)
            // variant 1: 既定フォント + 表あり (描画も表)
            // variant 2: 既定フォント + 表なし (sim は固定 800、描画 defaultFace = nullptr も固定 800)
            uitext::SetActiveFontMetrics(variant == 1 ? table : uitext::FontMetrics());
            UITextStyleComponent style;
            style.font = AssetID{ variant == 0 ? kTestFontGuid : 0ull };
            for (const char* s : strings) {
                for (float fs : scales) {
                    for (float w : widths) {
                        for (int wrap = 0; wrap < 2; ++wrap) {
                            const uitext::TextSize m = uitext::Measure(s, fs, style, wrap != 0, w);
                            uitext::ShapedText shaped;
                            uitext::ShapeForRender(s, fs, style, wrap != 0, w > 0.0f ? w : 1e6f, 100.0f, 0, nullptr,
                                                   shaped);
                            // ★Measure と同じ「折返し幅」を渡したとき (wrap かつ w > 0) だけ行が一致する。
                            //   wrap でないときは幅に依らず 1 行ずつ
                            uitext::ShapedText shaped2;
                            uitext::ShapeForRender(s, fs, style, wrap != 0, w, 100.0f, 0, nullptr, shaped2);
                            const bool sizeSame = m.w == shaped2.size.w && m.h == shaped2.size.h
                                && m.lines == shaped2.size.lines;
                            ++cases;
                            if (!sizeSame) {
                                ++bad;
                                if (bad <= 3) {
                                    MYE_LOG_ERROR("    mismatch variant %d fs %g w %g wrap %d: %g/%g/%d vs %g/%g/%d",
                                                  variant, fs, w, wrap, m.w, m.h, m.lines, shaped2.size.w,
                                                  shaped2.size.h, shaped2.size.lines);
                                }
                            }
                            // 折返し無し・幅 1e6 でも行数は同じ
                            if (wrap == 0 && shaped.size.lines != m.lines) {
                                ++bad;
                            }
                        }
                    }
                }
            }
        }
        check(bad == 0 && cases > 1000,
              "shape: Measure (sim) and ShapeForRender (draw) agree on width/height/lines (12 strings x 4 scales x 4 widths x wrap x 3 fonts)");

        // 描画側の defaultFace に実フォントを渡し、表が空なら導出 (D14)。表があれば表 (= sim と同じ)
        {
            UITextStyleComponent style;
            uitext::SetActiveFontMetrics(table);
            uitext::ShapedText withTable;
            uitext::ShapeForRender("The quick brown fox", 3.0f, style, false, 0.0f, 100.0f, 0, &face, withTable);
            const uitext::TextSize simSize = uitext::Measure("The quick brown fox", 3.0f, style, false, 0.0f);
            uitext::SetActiveFontMetrics(uitext::FontMetrics());
            uitext::ShapedText derived;
            uitext::ShapeForRender("The quick brown fox", 3.0f, style, false, 0.0f, 100.0f, 0, &face, derived);
            check(withTable.size.w == simSize.w && derived.size.w == simSize.w,
                  "shape: a default face with an empty table derives the same widths as the cooked table");
        }

        // 整列: 中央寄せの行頭 x が (箱幅 - 行幅) / 2
        {
            UITextStyleComponent style;
            uitext::ShapedText t;
            uitext::ShapeForRender("ABC", 2.0f, style, false, 500.0f, 100.0f, 4, nullptr, t);
            check(t.lines.size() == 1 && t.glyphs.size() == 3
                      && std::fabs(t.lines[0].x - (500.0f - t.lines[0].width) * 0.5f) < 1e-3f,
                  "shape: center alignment offsets the line by half the free width");
        }

        // ---- 太字・字間・行間 (M111h): 数値の期待値 (既定フォント + 表なし = 送り幅 800 固定、fontScale 1 = 行高 10) ----
        {
            uitext::SetActiveFontMetrics(uitext::FontMetrics());
            const auto approx = [](float a, float b) { return std::fabs(a - b) < 1e-3f; };
            const auto shape = [&](const char* str, const UITextStyleComponent& st, bool wrap, float w,
                                   uitext::ShapedText& out) {
                uitext::ShapeForRender(str, 1.0f, st, wrap, w, 100.0f, 0, nullptr, out);
            };
            uitext::ShapedText t;
            UITextStyleComponent plain;
            shape("AB", plain, false, 0.0f, t);
            check(approx(t.size.w, 16.0f) && t.glyphs.size() == 2 && approx(t.glyphs[1].x, 8.0f),
                  "shape: plain 'AB' is 2 x 8 wide (fixed 800 advance)");

            UITextStyleComponent bold;
            bold.bold = true;
            shape("AB", bold, false, 0.0f, t);
            check(approx(t.size.w, 17.0f) && approx(t.glyphs[1].x, 8.5f),
                  "shape: bold adds 5/100 of the line height to every advance");

            UITextStyleComponent wide;
            wide.characterSpacing = 100.0f; // 行高 1 つぶん
            shape("AB", wide, false, 0.0f, t);
            check(approx(t.size.w, 26.0f) && approx(t.glyphs[1].x, 18.0f),
                  "shape: character spacing is added after every glyph but the last one does not count toward the width");

            UITextStyleComponent tight;
            tight.characterSpacing = -50.0f;
            shape("AB", tight, false, 0.0f, t);
            check(approx(t.size.w, 11.0f) && approx(t.glyphs[1].x, 3.0f),
                  "shape: negative character spacing pulls glyphs together (the glyphs overlap, the width follows)");
            shape("A", tight, false, 0.0f, t);
            check(approx(t.size.w, 8.0f), "shape: a single glyph keeps its own width whatever the spacing");

            shape("AAAA", wide, true, 40.0f, t);
            check(t.lines.size() == 2 && t.lines[0].glyphCount == 2 && approx(t.size.w, 26.0f),
                  "shape: wrapping measures the line width without the trailing spacing (2 glyphs fit in 40, 3 do not)");

            UITextStyleComponent loose;
            loose.lineSpacing = 50.0f;
            shape("A\nB", loose, false, 0.0f, t);
            check(approx(t.size.h, 25.0f) && approx(t.lines[1].y, 15.0f) && t.size.lines == 2,
                  "shape: line spacing +50 puts the second line 15 below the first (height 25)");

            UITextStyleComponent squeeze;
            squeeze.lineSpacing = -300.0f; // 行送りが負になる値
            shape("A\nB\nC", squeeze, false, 0.0f, t);
            check(approx(t.lines[1].y, t.lines[0].y) && approx(t.lines[2].y, t.lines[0].y) && approx(t.size.h, 10.0f),
                  "shape: the line advance never goes below 0 (the lines stack at the same y)");

            UITextStyleComponent hugeNaN;
            hugeNaN.characterSpacing = std::nanf("");
            hugeNaN.lineSpacing = 1e30f;
            shape("A\nB", hugeNaN, false, 0.0f, t);
            check(std::isfinite(t.size.w) && std::isfinite(t.size.h) && t.size.h > 0.0f,
                  "shape: a NaN / huge spacing stays finite (NaN counts as 0, huge is capped)");

            // 太字・字間・行間があっても Measure (sim) と ShapeForRender (描画) は同じ数値
            struct Fmt { bool bold; float cs; float ls; };
            const Fmt fmts[] = { { true, 0.0f, 0.0f }, { false, 20.0f, 0.0f }, { false, -30.0f, 0.0f },
                                 { false, 0.0f, 50.0f }, { false, 0.0f, -120.0f }, { true, 15.0f, -40.0f },
                                 { true, -5.5f, 33.3f } };
            const char* const strs[] = { "", "A", "Hello, world", "The quick brown fox jumps over the lazy dog",
                                         "ひかりの塔", "A\nBB\nCCC", "line one\n\nline three\n",
                                         "混在 mixed テキスト 123" };
            uint32_t fmtCases = 0;
            uint32_t fmtBad = 0;
            for (int variant = 0; variant < 2; ++variant) {
                UITextStyleComponent st;
                st.font = AssetID{ variant == 0 ? kTestFontGuid : 0ull };
                for (const Fmt& f : fmts) {
                    st.bold = f.bold;
                    st.characterSpacing = f.cs;
                    st.lineSpacing = f.ls;
                    for (const char* str : strs) {
                        for (float fs : { 1.0f, 2.5f, 12.0f }) {
                            for (float w : { 0.0f, 60.0f, 300.0f }) {
                                for (int wrap = 0; wrap < 2; ++wrap) {
                                    const uitext::TextSize m = uitext::Measure(str, fs, st, wrap != 0, w);
                                    uitext::ShapedText r;
                                    uitext::ShapeForRender(str, fs, st, wrap != 0, w, 100.0f, 0, nullptr, r);
                                    ++fmtCases;
                                    if (m.w != r.size.w || m.h != r.size.h || m.lines != r.size.lines) {
                                        ++fmtBad;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            check(fmtBad == 0 && fmtCases > 1000,
                  "shape: Measure and ShapeForRender agree with bold / spacing / line spacing (7 formats x 8 strings x 3 scales x 3 widths x wrap x 2 fonts)");

            // ---- Auto Size (M111i): 固定メトリクス (送り幅 800) で数値の期待値 ----
            const auto shapeRect = [&](const char* str, const UITextStyleComponent& st, bool wrap, float w, float h,
                                       int align, uitext::ShapedText& out) {
                uitext::ShapeForRender(str, 1.0f, st, wrap, w, h, align, nullptr, out);
            };
            UITextStyleComponent autoSt;
            autoSt.autoSize = true;
            autoSt.fontScaleMin = 0.5f;
            autoSt.fontScaleMax = 4.0f;
            shapeRect("Hello", autoSt, false, 100.0f, 30.0f, 0, t);
            check(approx(t.fontScale, 2.5f) && approx(t.size.w, 100.0f),
                  "autosize: 'Hello' in 100x30 picks 2.5 (width 5 x 8 x s <= 100 is the binding limit)");
            shapeRect("Hello", autoSt, false, 100.0f, 22.0f, 0, t);
            check(approx(t.fontScale, 2.2f), "autosize: a 22-high box binds on the height (2.2)");
            shapeRect("Hello", autoSt, false, 10000.0f, 10000.0f, 0, t);
            check(approx(t.fontScale, 4.0f), "autosize: a box bigger than needed stops at fontScaleMax");
            shapeRect("Hello", autoSt, false, 5.0f, 5.0f, 0, t);
            check(approx(t.fontScale, 0.5f), "autosize: nothing fits -> fontScaleMin");
            shapeRect("Hello World Hello World", autoSt, true, 100.0f, 40.0f, 0, t);
            check(t.fontScale >= 0.5f && t.size.h <= 40.0f && t.size.lines >= 2,
                  "autosize: with wrap the text breaks into lines and the height decides");
            // 折り返しても 1 文字は行頭に必ず置かれるので、幅も見る ('W' は 8 x s。10 幅なら 1.25 まで。PR #10 の Codex 指摘)
            shapeRect("W", autoSt, true, 10.0f, 40.0f, 0, t);
            check(approx(t.fontScale, 1.25f) && t.size.w <= 10.0f,
                  "autosize: with wrap a single glyph wider than the box still shrinks the text");
            UITextStyleComponent swapped = autoSt;
            swapped.fontScaleMin = 3.0f;
            swapped.fontScaleMax = 1.0f;
            shapeRect("Hello", swapped, false, 10000.0f, 10000.0f, 0, t);
            check(approx(t.fontScale, 3.0f), "autosize: max < min is clamped to min");
            UITextStyleComponent nanSt = autoSt;
            nanSt.fontScaleMin = std::nanf("");
            nanSt.fontScaleMax = std::nanf("");
            shapeRect("Hello", nanSt, false, 10000.0f, 10000.0f, 0, t);
            check(approx(t.fontScale, 1.0f), "autosize: NaN min / max count as 1.0");

            // Measure (sim) は Auto Size の要素を fontScaleMax で測る (preferred)
            {
                const uitext::TextSize m = uitext::Measure("Hello", 1.0f, autoSt, false, 0.0f);
                check(approx(m.w, 160.0f) && approx(m.h, 40.0f), "autosize: Measure uses fontScaleMax (the preferred size)");
                uitext::ShapedText big;
                shapeRect("Hello", autoSt, false, 10000.0f, 10000.0f, 0, big);
                check(m.w == big.size.w && m.h == big.size.h && m.lines == big.size.lines,
                      "autosize: when the box is large enough, Measure and ShapeForRender agree bit for bit");
            }

            // 性質: 選ばれた倍率で収まり、+0.01 では収まらない (上限・下限でなければ)。
            // 収まりの判定は Auto Size を使わない Measure で独立に行う
            {
                const char* const autoStrs[] = { "Hello", "The quick brown fox jumps", "ひかりの塔", "A\nBB\nCCC",
                                                 "WWWWWWWWWW iiiiiiiiii", "x" };
                uint32_t acCases = 0;
                uint32_t acBad = 0;
                for (int variant = 0; variant < 2; ++variant) {
                    UITextStyleComponent st = autoSt;
                    st.font = AssetID{ variant == 0 ? kTestFontGuid : 0ull };
                    st.fontScaleMin = 0.3f;
                    st.fontScaleMax = 6.0f;
                    UITextStyleComponent plainSt = st;
                    plainSt.autoSize = false;
                    for (const char* str : autoStrs) {
                        for (float rw : { 20.0f, 64.0f, 150.0f, 400.0f }) {
                            for (float rh : { 8.0f, 25.0f, 60.0f, 140.0f }) {
                                for (int wrap = 0; wrap < 2; ++wrap) {
                                    uitext::ShapedText o;
                                    uitext::ShapeForRender(str, 1.0f, st, wrap != 0, rw, rh, 0, nullptr, o);
                                    const auto fits = [&](float s) {
                                        const uitext::TextSize m = uitext::Measure(str, s, plainSt, wrap != 0, rw);
                                        return m.h <= rh && m.w <= rw; // 折り返しても 1 文字は箱を超えうる
                                    };
                                    // 0.01 刻みの整数で比べる (探索と同じ float の作り方)
                                    const int centi = static_cast<int>(std::lround(o.fontScale * 100.0f));
                                    const float s = static_cast<float>(centi) / 100.0f;
                                    ++acCases;
                                    const bool okFit = centi == 30 || fits(s);
                                    const bool okTight = centi == 600 || !fits(static_cast<float>(centi + 1) / 100.0f);
                                    if (!okFit || !okTight) {
                                        ++acBad;
                                        if (acBad <= 3) {
                                            MYE_LOG_ERROR("    autosize v%d '%s' %gx%g wrap %d: centi=%d fit=%d tight=%d", variant,
                                                          str, rw, rh, wrap, centi, okFit ? 1 : 0, okTight ? 1 : 0);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                check(acBad == 0 && acCases >= 380,
                      "autosize: the chosen scale fits and +0.01 does not (6 strings x 4 widths x 4 heights x wrap x 2 fonts)");
            }

            // ---- Overflow (M111i) ----
            UITextStyleComponent trunc;
            trunc.overflow = 1;
            UITextStyleComponent ellip;
            ellip.overflow = 2;
            shapeRect("AAAA\nBBBB\nCCCC", trunc, false, 100.0f, 25.0f, 0, t);
            check(t.lines.size() == 2 && t.glyphs.size() == 8 && t.visible.lines == 2 && t.size.lines == 3
                      && t.truncated && approx(t.visible.h, 20.0f) && approx(t.size.h, 30.0f),
                  "overflow: truncate keeps the lines that fit the height (2 of 3); size stays the untruncated preferred");
            shapeRect("AAAA\nBBBB\nCCCC", trunc, false, 100.0f, 5.0f, 0, t);
            check(t.lines.size() == 1 && t.glyphs.size() == 4, "overflow: a box shorter than one line still keeps the first line");
            shapeRect("AAAA\nBBBB\nCCCC", trunc, false, 100.0f, 30.0f, 0, t);
            check(t.lines.size() == 3 && !t.truncated, "overflow: a box that fits exactly keeps every line and does not report truncation");
            shapeRect("ABCDEFGH", trunc, false, 30.0f, 100.0f, 0, t);
            check(t.glyphs.size() == 3 && t.truncated && approx(t.lines[0].width, 24.0f),
                  "overflow: without wrap, glyphs past the width are not drawn (24 <= 30 < 32)");
            shapeRect("ABCDEFGH", trunc, true, 30.0f, 100.0f, 0, t);
            check(t.glyphs.size() == 8 && t.lines.size() == 3, "overflow: with wrap the width is handled by wrapping, not by cutting");
            shapeRect("ABCDEFGH", trunc, false, 30.0f, 100.0f, 4, t);
            check(approx(t.lines[0].x, 3.0f) && approx(t.glyphs[0].x, 3.0f), "overflow: alignment uses the truncated width");

            // 固定メトリクスにはフォントが無い (U+2026 を持たない) → "..."
            shapeRect("ABCDEFGH", ellip, false, 30.0f, 100.0f, 0, t);
            bool dots = t.glyphs.size() == 3;
            for (const uitext::ShapedGlyph& g : t.glyphs) {
                dots = dots && g.cp == '.';
            }
            check(dots && approx(t.lines[0].width, 24.0f), "overflow: ellipsis falls back to '...' when the font has no U+2026 (box 30 holds only the dots)");
            shapeRect("ABCDEFGH", ellip, false, 40.0f, 100.0f, 0, t);
            check(t.glyphs.size() == 5 && t.glyphs[0].cp == 'A' && t.glyphs[1].cp == 'B' && t.glyphs[2].cp == '.'
                      && approx(t.lines[0].width, 40.0f),
                  "overflow: ellipsis trims characters until '...' fits (AB... = 40)");
            shapeRect("AB", ellip, false, 100.0f, 100.0f, 0, t);
            check(t.glyphs.size() == 2 && !t.truncated, "overflow: no ellipsis when nothing was cut");
            shapeRect("AA\nBB\nCC", ellip, false, 100.0f, 15.0f, 0, t);
            check(t.lines.size() == 1 && t.glyphs.size() == 5 && t.glyphs[2].cp == '.' && t.truncated,
                  "overflow: hidden lines put the ellipsis at the end of the last visible line (AA...)");
            shapeRect("ABCDEFGH", ellip, false, 10.0f, 100.0f, 0, t);
            check(t.glyphs.empty() && t.truncated, "overflow: a box too narrow even for '...' draws nothing on that line");

            // フォントアセット (U+2026 を持てば 1 字)
            {
                UITextStyleComponent fe = ellip;
                fe.font = AssetID{ kTestFontGuid };
                shapeRect("The quick brown fox jumps over the lazy dog", fe, false, 100.0f, 100.0f, 0, t);
                const bool hasEllipsis = face.HasGlyph(0x2026);
                const bool tail = !t.glyphs.empty()
                    && (hasEllipsis ? t.glyphs.back().cp == 0x2026
                                    : (t.glyphs.size() >= 3 && t.glyphs.back().cp == '.'));
                check(tail && t.lines[0].width <= 100.0f && t.truncated,
                      "overflow: with a real font the ellipsis uses U+2026 when the font has it, else '...', and stays inside the box");
            }

            // Measure (sim の preferred) は overflow に影響されない。Auto Size と組み合わせても最小で切り詰める
            {
                UITextStyleComponent off;
                const uitext::TextSize a = uitext::Measure("AAAA\nBBBB\nCCCC", 1.0f, off, false, 0.0f);
                const uitext::TextSize b = uitext::Measure("AAAA\nBBBB\nCCCC", 1.0f, ellip, false, 0.0f);
                check(a.w == b.w && a.h == b.h && a.lines == b.lines, "overflow: Measure (preferred) is the same before truncation");
                UITextStyleComponent both = autoSt;
                both.overflow = 2;
                shapeRect("Hello World Hello World", both, false, 40.0f, 6.0f, 0, t);
                check(approx(t.fontScale, 0.5f) && t.truncated, "overflow: Auto Size at its minimum still truncates what does not fit");
            }

            // ---- リッチテキスト (M111j): 解釈 (純関数) ----
            {
                uitext::TextRun base;
                uitext::RichText rt;
                uitext::ParseRichText("a<b>bc</b>d", base, 1.0f, rt);
                check(rt.text == "abcd" && rt.runs.size() == 3 && rt.runs[0].byteBegin == 0 && !rt.runs[0].bold
                          && rt.runs[1].byteBegin == 1 && rt.runs[1].bold && rt.runs[2].byteBegin == 3
                          && !rt.runs[2].bold,
                      "rich: <b>..</b> makes a bold run and the tags leave the text");

                uitext::ParseRichText("<color=#F00>a</color><color=#11AA22>b</color><color=#11223344>c</color>"
                                      "<color=RED>d</color><color=green>e</color>",
                                      base, 1.0f, rt);
                check(rt.text == "abcde" && rt.runs.size() >= 5 && rt.runs[0].hasColor && rt.runs[0].colorRgba == 0xFF0000FFu
                          && rt.runs[1].colorRgba == 0x11AA22FFu && rt.runs[2].colorRgba == 0x11223344u
                          && rt.runs[3].colorRgba == 0xFF0000FFu && rt.runs[4].colorRgba == 0x008000FFu
                          && !rt.runs.back().hasColor,
                      "rich: color accepts #RGB / #RRGGBB / #RRGGBBAA / names (case-insensitive) and </color> restores");

                const auto scaleAfter = [&](const char* src, float fs) {
                    uitext::ParseRichText(src, base, fs, rt);
                    return static_cast<int>(rt.runs.back().scaleMilli);
                };
                check(scaleAfter("<size=20>x", 1.0f) == 2000 && scaleAfter("<size=20px>x", 1.0f) == 2000
                          && scaleAfter("<size=5>x", 1.0f) == 500 && scaleAfter("<size=50%>x", 1.0f) == 500
                          && scaleAfter("<size=+5>x", 1.0f) == 1500 && scaleAfter("<size=-5>x", 1.0f) == 500
                          && scaleAfter("<size=200%><size=50%>x", 1.0f) == 1000
                          && scaleAfter("<size=20>x", 2.0f) == 1000 && scaleAfter("<size=12.5>x", 1.0f) == 1250,
                      "rich: size = N / Npx (line height N units, a ratio to fontScale) / N% (of the current) / +N -N (from the base)");
                uitext::ParseRichText("<size=200%>a<size=50%>b</size>c</size>d", base, 1.0f, rt);
                check(rt.text == "abcd" && rt.runs.size() == 4 && rt.runs[0].scaleMilli == 2000
                          && rt.runs[1].scaleMilli == 1000 && rt.runs[2].scaleMilli == 2000 && rt.runs[3].scaleMilli == 1000,
                      "rich: nested size tags are a stack (each </size> restores the previous scale)");

                // 解釈できないタグは文字のまま (runs は base の 1 つ)
                const char* const literals[] = { "<戻る", "a<b", "<color=zzz>x", "<size=>x", "<size=abc>", "<b", "x</b>",
                                                 "<unknown>y", "<color>x", "<color=#12>x", "1 < 2 > 0", "<<b>>" };
                bool litOk = true;
                for (const char* s : literals) {
                    uitext::ParseRichText(s, base, 1.0f, rt);
                    // "<<b>>" は内側の <b> だけ解釈される (外の '<' と '>' は文字)
                    if (std::strcmp(s, "<<b>>") == 0) {
                        litOk = litOk && rt.text == "<>" && rt.runs.size() == 2 && rt.runs[1].bold;
                        continue;
                    }
                    litOk = litOk && rt.text == s && rt.runs.size() == 1;
                }
                check(litOk, "rich: tags that cannot be interpreted stay as plain characters ('<戻る', 'a<b', '<color=zzz>', '<size=>', stray </b>)");

                uitext::ParseRichText("<b><color=red>abc", base, 1.0f, rt);
                check(rt.text == "abc" && rt.runs.back().bold && rt.runs.back().hasColor,
                      "rich: tags left open run to the end of the text");

                std::string deep;
                for (int i = 0; i < 20; ++i) {
                    deep += "<b>";
                }
                deep += "x";
                uitext::ParseRichText(deep.c_str(), base, 1.0f, rt);
                check(rt.text.size() == 3 * 4 + 1 && rt.runs.back().bold,
                      "rich: nesting deeper than 16 turns the extra opening tags into characters");

                UITextStyleComponent off;
                off.richText = false;
                uitext::ShapedText o;
                shapeRect("<b>AB</b>", off, false, 0.0f, 100.0f, 0, o);
                check(o.glyphs.size() == 9 && o.runs.size() == 1, "rich: richText off shapes the tags as characters");
            }

            // ---- リッチテキスト: 組版への効き ----
            {
                UITextStyleComponent st; // richText = true
                uitext::ShapedText o;
                shapeRect("<size=200%>AB</size>", st, false, 0.0f, 100.0f, 0, o);
                check(o.glyphs.size() == 2 && approx(o.size.w, 32.0f) && approx(o.size.h, 20.0f)
                          && approx(o.glyphs[1].x, 16.0f) && o.lines[0].scaleMilli == 2000,
                      "rich: size 200% doubles the advance and the line height; the tags are not measured");
                shapeRect("A<size=200%>B</size>C", st, false, 0.0f, 100.0f, 0, o);
                check(approx(o.size.w, 8.0f + 16.0f + 8.0f) && approx(o.size.h, 20.0f) && o.lines[0].scaleMilli == 2000,
                      "rich: a mixed line is as high as its largest glyph (the baselines are aligned by the renderer)");
                shapeRect("A\n<size=200%>B</size>\nC", st, false, 0.0f, 100.0f, 0, o);
                check(o.lines.size() == 3 && approx(o.size.h, 40.0f) && approx(o.lines[1].y, 10.0f)
                          && approx(o.lines[2].y, 30.0f),
                      "rich: each line has its own height (10 + 20 + 10)");
                shapeRect("<b>AB</b>", st, false, 0.0f, 100.0f, 0, o);
                check(approx(o.size.w, 17.0f) && o.runs.size() == 2 && o.runs[o.glyphs[0].run].bold,
                      "rich: <b> adds the bold advance and marks the glyph run");
                shapeRect("<color=red>AB</color>", st, false, 0.0f, 100.0f, 0, o);
                shapeRect("AB", st, false, 0.0f, 100.0f, 0, t);
                check(approx(o.size.w, t.size.w) && o.runs[o.glyphs[0].run].hasColor, "rich: color does not change the size");

                // 「…」は直前の文字の色・太字・倍率
                UITextStyleComponent es = st;
                es.overflow = 2;
                shapeRect("<color=red>ABCDEFGH</color>", es, false, 40.0f, 100.0f, 0, o);
                check(o.truncated && o.glyphs.size() == 5 && o.runs[o.glyphs.back().run].hasColor
                          && o.runs[o.glyphs.back().run].colorRgba == 0xFF0000FFu && o.glyphs.back().cp == '.',
                      "rich: the ellipsis takes the colour of the last kept character");
                shapeRect("AB<size=200%>CDEFGH</size>", es, false, 60.0f, 100.0f, 0, o);
                check(o.truncated && o.lines[0].width <= 60.0f && o.runs[o.glyphs.back().run].scaleMilli == 2000,
                      "rich: the ellipsis takes the scale of the last kept character and still fits the box");

                // Auto Size は size タグを比として一緒に縮める
                UITextStyleComponent as = st;
                as.autoSize = true;
                as.fontScaleMin = 0.5f;
                as.fontScaleMax = 4.0f;
                shapeRect("<size=200%>Hello</size>", as, false, 200.0f, 1000.0f, 0, o);
                check(approx(o.fontScale, 2.5f) && o.size.w <= 200.0f,
                      "rich: Auto Size scales the size tags together (5 x 8 x 2.0 x s <= 200 -> 2.5)");

                // Measure (sim) と ShapeForRender (描画) の一致
                const char* const richStrs[] = { "<b>Hello</b>, world", "A<size=150%>B</size>C <color=red>D</color>",
                                                 "<size=300%>big</size> small\nnext <size=50%>tiny</size> line",
                                                 "<size=+8>x</size>\n\n<size=-3>y</size>", "<戻る <b>x</b>",
                                                 "ひかり<size=200%>の</size>塔 <b>と</b>", "<size=20>long text that wraps</size>" };
                uint32_t rc = 0;
                uint32_t rbad = 0;
                for (int variant = 0; variant < 2; ++variant) {
                    UITextStyleComponent rs;
                    rs.font = AssetID{ variant == 0 ? kTestFontGuid : 0ull };
                    for (float cs : { 0.0f, 20.0f }) {
                        for (float ls : { 0.0f, -30.0f, 40.0f }) {
                            rs.characterSpacing = cs;
                            rs.lineSpacing = ls;
                            for (const char* str : richStrs) {
                                for (float fs : { 1.0f, 2.5f }) {
                                    for (float w : { 0.0f, 60.0f, 300.0f }) {
                                        for (int wrap = 0; wrap < 2; ++wrap) {
                                            const uitext::TextSize m = uitext::Measure(str, fs, rs, wrap != 0, w);
                                            uitext::ShapedText r;
                                            uitext::ShapeForRender(str, fs, rs, wrap != 0, w, 100.0f, 0, nullptr, r);
                                            ++rc;
                                            if (m.w != r.size.w || m.h != r.size.h || m.lines != r.size.lines) {
                                                ++rbad;
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                check(rbad == 0 && rc > 500,
                      "rich: Measure and ShapeForRender agree with size / b / color tags (7 strings x 2 fonts x spacing x 2 scales x 3 widths x wrap)");
            }
        }

        uitext::SetActiveFontMetrics(savedMetrics);
        uitext::Fonts().Clear();
        assetguid::Install(nullptr, nullptr);
    }

    // ---- fingerprint ----
    {
        const uint64_t savedHash = uitext::ActiveFontAssetsHash();
        uitext::SetActiveFontAssetsHash(0);
        check(uitext::NetFontFingerprint() == uitext::ActiveFontMetrics().Hash(),
              "fingerprint: without font assets the value equals today's metrics hash");

        std::error_code ec;
        const std::filesystem::path dir = std::filesystem::temp_directory_path(ec) / L"mye_fontassets_selftest";
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir / L"ui" / L"fonts", ec);
        check(uitext::ComputeFontAssetsHash(dir.wstring()) == 0, "fingerprint: an assets folder with no fonts hashes to 0");
        const auto writeFont = [&](const char* name, const std::vector<uint8_t>& bytes) {
            std::ofstream f(dir / L"ui" / L"fonts" / name, std::ios::binary);
            f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        };
        writeFont("a.ttf", ttf);
        const uint64_t h1 = uitext::ComputeFontAssetsHash(dir.wstring());
        std::vector<uint8_t> changed = ttf;
        changed[ttf.size() / 2] ^= 0x01;
        writeFont("a.ttf", changed);
        const uint64_t h2 = uitext::ComputeFontAssetsHash(dir.wstring());
        writeFont("a.ttf", ttf);
        const uint64_t h3 = uitext::ComputeFontAssetsHash(dir.wstring());
        writeFont("b.ttf", ttf);
        const uint64_t h4 = uitext::ComputeFontAssetsHash(dir.wstring());
        std::filesystem::remove_all(dir, ec);
        check(h1 != 0 && h1 != h2 && h1 == h3 && h4 != h1,
              "fingerprint: one changed byte or one added font changes the value; restoring it restores the value");

        uitext::SetActiveFontAssetsHash(h1);
        check(uitext::NetFontFingerprint() != uitext::ActiveFontMetrics().Hash(),
              "fingerprint: with font assets the net value differs from the metrics hash");
        uitext::SetActiveFontAssetsHash(savedHash);
    }

    // ---- 変換のある InputField の欄内クリップ (M111q、PR #10 の Codex 指摘) ----
    // 回転 / スケールのある欄はシザーで切れないので、変換前の座標で四角形と UV を切る
    {
        uirender::QuadPx q{ 0.0f, 0.0f, 100.0f, 20.0f, 0.0f, 0.0f, 1.0f, 1.0f };
        uirender::QuadPx inside = q;
        check(uirender::ClipQuad(inside, -10.0f, -10.0f, 200.0f, 200.0f) && inside.x == 0.0f && inside.w == 100.0f
                  && inside.u0 == 0.0f && inside.u1 == 1.0f && inside.v1 == 1.0f,
              "clip quad: a quad inside the rect is returned unchanged");
        uirender::QuadPx left = q;
        check(uirender::ClipQuad(left, 25.0f, 5.0f, 50.0f, 100.0f) && left.x == 25.0f && left.w == 50.0f
                  && left.y == 5.0f && left.h == 15.0f && std::fabs(left.u0 - 0.25f) < 1e-6f
                  && std::fabs(left.u1 - 0.75f) < 1e-6f && std::fabs(left.v0 - 0.25f) < 1e-6f
                  && std::fabs(left.v1 - 1.0f) < 1e-6f,
              "clip quad: a quad crossing the rect is cut and its UV shrinks by the same ratio");
        uirender::QuadPx flipped{ 10.0f, 0.0f, 10.0f, 10.0f, 0.8f, 0.0f, 0.4f, 1.0f };
        check(uirender::ClipQuad(flipped, 15.0f, 0.0f, 100.0f, 100.0f) && flipped.x == 15.0f && flipped.w == 5.0f
                  && std::fabs(flipped.u0 - 0.6f) < 1e-6f && std::fabs(flipped.u1 - 0.4f) < 1e-6f,
              "clip quad: a reversed UV range is cut along the same direction");
        uirender::QuadPx outside = q;
        uirender::QuadPx touching = q;
        check(!uirender::ClipQuad(outside, 200.0f, 0.0f, 50.0f, 50.0f)
                  && !uirender::ClipQuad(touching, 100.0f, 0.0f, 50.0f, 50.0f),
              "clip quad: a quad outside the rect (or only touching its edge) is dropped");

        // IME 候補窓の位置: 描いたキャレットと同じ変換に通した四隅の外接矩形
        const float scale2[6] = { 2.0f, 0.0f, 0.0f, 2.0f, 10.0f, 20.0f };
        float ax = 5.0f, ay = 6.0f, aw = 3.0f, ah = 4.0f;
        uirender::XformRectBounds(scale2, ax, ay, aw, ah);
        check(ax == 20.0f && ay == 32.0f && aw == 6.0f && ah == 8.0f,
              "ime anchor: a scaled field moves and scales the anchor like the caret quad");
        const float rot90[6] = { 0.0f, 1.0f, -1.0f, 0.0f, 0.0f, 0.0f }; // (x, y) → (-y, x)
        float bx = 1.0f, by = 2.0f, bw = 3.0f, bh = 4.0f;
        uirender::XformRectBounds(rot90, bx, by, bw, bh);
        check(bx == -6.0f && by == 1.0f && bw == 4.0f && bh == 3.0f,
              "ime anchor: a rotated field uses the bounding box of the rotated caret");
    }

    if (failCount == 0) {
        MYE_LOG_INFO("==== UI text self test: ALL PASS ====");
        return true;
    }
    MYE_LOG_ERROR("==== UI text self test: %d FAILURE(S) ====", failCount);
    return false;
}

} // namespace mye
