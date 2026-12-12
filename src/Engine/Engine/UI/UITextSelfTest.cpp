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

    if (failCount == 0) {
        MYE_LOG_INFO("==== UI text self test: ALL PASS ====");
        return true;
    }
    MYE_LOG_ERROR("==== UI text self test: %d FAILURE(S) ====", failCount);
    return false;
}

} // namespace mye
