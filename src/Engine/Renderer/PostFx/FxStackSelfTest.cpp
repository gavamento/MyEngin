/*----
 FxStackSelfTest.cpp  FxStackAsset のロード／保存回帰テスト (M78c)
 作成者: 秋田蓮音                                09/22/2026
----*/
#include "Engine/Renderer/PostFx/FxStackSelfTest.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <unordered_set>
#include <variant>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Renderer/PostFx/FxStackAsset.h"
#include "Engine/Renderer/PostFx/FxStackLibrary.h"
#include "Engine/Renderer/PostFx/PostProcess.h"
#include "Engine/Renderer/PostFx/ProjectFxStackPolicy.h"

namespace mye {
namespace {

int g_failCount = 0;

// テスト判定マクロ
#define FX_CHECK(cond)                                                                 \
    do {                                                                               \
        if (cond) {                                                                    \
            MYE_LOG_INFO("  PASS: %s", #cond);                                        \
        } else {                                                                       \
            MYE_LOG_ERROR("  FAIL: %s (%s:%d)", #cond, __FILE__, __LINE__);            \
            ++g_failCount;                                                             \
        }                                                                              \
    } while (0)

// ---------------------------------------------------------------------------
// テスト 1: 空 JSON → 空スタック ok=true
// ---------------------------------------------------------------------------
void TestEmptyJson()
{
    MYE_LOG_INFO("[selftest] FxStack: empty JSON -> empty stack");

    namespace fs = std::filesystem;
    const std::wstring tmp = fs::temp_directory_path().wstring()
                             + L"\\mye_fxstack_test_empty.fxstack.json";
    {
        FxStackAsset empty;
        FX_CHECK(SaveFxStack(tmp, empty));
    }
    {
        FxStackAsset loaded;
        std::string err;
        FX_CHECK(LoadFxStack(tmp, loaded, &err));
        FX_CHECK(loaded.passes.empty());
        FX_CHECK(loaded.version == 2); // 書き出しは常に v2
    }
    { std::error_code ec_; fs::remove(tmp, ec_); }
}

// ---------------------------------------------------------------------------
// テスト 2: Post パスの round-trip
// ---------------------------------------------------------------------------
void TestPostRoundTrip()
{
    MYE_LOG_INFO("[selftest] FxStack: Post pass round-trip");

    namespace fs = std::filesystem;
    const std::wstring tmp = fs::temp_directory_path().wstring()
                             + L"\\mye_fxstack_test_post.fxstack.json";

    // 書き出す
    FxStackAsset orig;
    orig.version = 1;
    {
        FxStackEntry e;
        e.kind      = FxStackKind::Post;
        e.shader    = "MyTint.post";
        e.enabled   = true;
        e.insertion = PostInsertionPoint::AfterTonemap;
        e.priority  = 200;
        e.properties["_Intensity"] = 0.75f;
        std::array<float, 4> tint = { 1.0f, 0.9f, 0.8f, 1.0f };
        e.properties["_Tint"] = tint;
        orig.passes.push_back(std::move(e));
    }
    FX_CHECK(SaveFxStack(tmp, orig));
    // .gitattributes の規則 (テキストは LF) どおり、CR を混ぜない
    FX_CHECK([](const std::filesystem::path& p) {
        std::ifstream in(p, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        return !bytes.empty() && bytes.find('') == std::string::npos;
    }(tmp));

    // 読み戻す
    FxStackAsset loaded;
    std::string err;
    FX_CHECK(LoadFxStack(tmp, loaded, &err));

    FX_CHECK(loaded.passes.size() == 1);
    if (loaded.passes.size() == 1) {
        const FxStackEntry& e = loaded.passes[0];
        FX_CHECK(e.kind == FxStackKind::Post);
        FX_CHECK(e.shader == "MyTint.post");
        FX_CHECK(e.enabled == true);
        FX_CHECK(e.insertion == PostInsertionPoint::AfterTonemap);
        FX_CHECK(e.priority == 200);

        // Float プロパティ
        auto it = e.properties.find("_Intensity");
        FX_CHECK(it != e.properties.end());
        if (it != e.properties.end()) {
            const bool isFloat = std::holds_alternative<float>(it->second);
            FX_CHECK(isFloat);
            if (isFloat) {
                const float v = std::get<float>(it->second);
                FX_CHECK(v > 0.74f && v < 0.76f); // 約 0.75
            }
        }

        // Float4 プロパティ
        auto it2 = e.properties.find("_Tint");
        FX_CHECK(it2 != e.properties.end());
        if (it2 != e.properties.end()) {
            using Vec4 = std::array<float, 4>;
            const bool isVec4 = std::holds_alternative<Vec4>(it2->second);
            FX_CHECK(isVec4);
        }
    }

    { std::error_code ec_; fs::remove(tmp, ec_); }
}

// ---------------------------------------------------------------------------
// テスト 3: Compute パスのロード
// ---------------------------------------------------------------------------
void TestComputeEntry()
{
    MYE_LOG_INFO("[selftest] FxStack: Compute entry load");

    namespace fs = std::filesystem;
    const std::wstring tmp = fs::temp_directory_path().wstring()
                             + L"\\mye_fxstack_test_cs.fxstack.json";

    FxStackAsset orig;
    {
        FxStackEntry e;
        e.kind          = FxStackKind::Compute;
        e.shader        = "MySim.cs";
        e.enabled       = true;
        e.dispatchPoint = "BeforePost";
        e.priority      = 50;
        e.properties["_Steps"] = 2.0f;
        orig.passes.push_back(std::move(e));
    }
    FX_CHECK(SaveFxStack(tmp, orig));

    FxStackAsset loaded;
    FX_CHECK(LoadFxStack(tmp, loaded));
    FX_CHECK(loaded.passes.size() == 1);
    if (loaded.passes.size() == 1) {
        const FxStackEntry& e = loaded.passes[0];
        FX_CHECK(e.kind == FxStackKind::Compute);
        FX_CHECK(e.shader == "MySim.cs");
        FX_CHECK(e.dispatchPoint == "BeforePost");
        FX_CHECK(e.priority == 50);
    }

    { std::error_code ec_; fs::remove(tmp, ec_); }
}

// ---------------------------------------------------------------------------
// テスト 4: InsertionToString / InsertionFromString 往復
// ---------------------------------------------------------------------------
void TestInsertionStringConversion()
{
    MYE_LOG_INFO("[selftest] FxStack: Insertion string conversion");

    FX_CHECK(std::string(InsertionToString(PostInsertionPoint::BeforeTonemap)) == "BeforeTonemap");
    FX_CHECK(std::string(InsertionToString(PostInsertionPoint::AfterTonemap))  == "AfterTonemap");
    FX_CHECK(InsertionFromString("BeforeTonemap") == PostInsertionPoint::BeforeTonemap);
    FX_CHECK(InsertionFromString("AfterTonemap")  == PostInsertionPoint::AfterTonemap);
    // 未知の文字列は BeforeTonemap にフォールバック
    FX_CHECK(InsertionFromString("Unknown") == PostInsertionPoint::BeforeTonemap);
}

// ---------------------------------------------------------------------------
// テスト 5: 壊れた JSON は ok=false
// ---------------------------------------------------------------------------
void TestBrokenJson()
{
    MYE_LOG_INFO("[selftest] FxStack: broken JSON -> false");

    namespace fs = std::filesystem;
    const std::wstring tmp = fs::temp_directory_path().wstring()
                             + L"\\mye_fxstack_test_bad.fxstack.json";

    // 不正 JSON を書く
    {
        std::ofstream f(tmp);
        f << "{ not json at all }";
    }

    FxStackAsset loaded;
    std::string err;
    const bool ok = LoadFxStack(tmp, loaded, &err);
    FX_CHECK(!ok);
    FX_CHECK(!err.empty());

    { std::error_code ec_; fs::remove(tmp, ec_); }
}

// ---------------------------------------------------------------------------
// テスト 5b: JSON としては正しいが型が崩れた fxstack で例外を漏らさない (レビュー #8)。
// RenderSystem は毎フレームの描画中に読むので、例外が漏れるとエンジンごと落ちる
// ---------------------------------------------------------------------------
void TestTypeMismatchJson()
{
    MYE_LOG_INFO("[selftest] FxStack: type-mismatched JSON does not throw");

    namespace fs = std::filesystem;
    const std::wstring tmp = fs::temp_directory_path().wstring()
                             + L"\\mye_fxstack_test_mismatch.fxstack.json";

    struct Case { const char* text; bool expectOk; size_t expectPasses; };
    const Case cases[] = {
        { "[1,2]",                                        false, 0 }, // ルートが配列
        { "{\"passes\":[42]}",                            true,  0 }, // 要素がオブジェクトでない → 飛ばす
        { "{\"passes\":[{\"priority\":\"abc\"}]}",        false, 0 }, // 数値欄に文字列
        { "{\"version\":\"x\"}",                          false, 0 }, // version の型違い
        { "{\"passes\":[42,{\"shader\":\"A.post\"}]}",    true,  1 }, // 壊れた要素だけ飛ばす
    };
    for (const Case& c : cases) {
        {
            std::ofstream f(tmp);
            f << c.text;
        }
        FxStackAsset loaded;
        std::string err;
        bool threw = false;
        bool ok = false;
        try {
            ok = LoadFxStack(tmp, loaded, &err);
        } catch (...) {
            threw = true;
        }
        MYE_LOG_INFO("    case %s -> ok=%d threw=%d passes=%d err=%s", c.text, ok ? 1 : 0, threw ? 1 : 0,
                     static_cast<int>(loaded.passes.size()), err.c_str());
        FX_CHECK(!threw);
        FX_CHECK(ok == c.expectOk);
        FX_CHECK(!ok || loaded.passes.size() == c.expectPasses);
        FX_CHECK(ok || !err.empty());
    }

    { std::error_code ec_; fs::remove(tmp, ec_); }
}

// ---------------------------------------------------------------------------
// テスト 6: 複数パス (Post + Compute 混在)
// ---------------------------------------------------------------------------
void TestMixedPasses()
{
    MYE_LOG_INFO("[selftest] FxStack: mixed Post+Compute passes");

    namespace fs = std::filesystem;
    const std::wstring tmp = fs::temp_directory_path().wstring()
                             + L"\\mye_fxstack_test_mixed.fxstack.json";

    FxStackAsset orig;
    // Post パス
    {
        FxStackEntry e;
        e.kind      = FxStackKind::Post;
        e.shader    = "A.post";
        e.insertion = PostInsertionPoint::BeforeTonemap;
        e.priority  = 100;
        orig.passes.push_back(e);
    }
    // Compute パス
    {
        FxStackEntry e;
        e.kind          = FxStackKind::Compute;
        e.shader        = "B.cs";
        e.dispatchPoint = "BeforeTonemap";
        e.priority      = 50;
        orig.passes.push_back(e);
    }
    // disabled Post パス
    {
        FxStackEntry e;
        e.kind      = FxStackKind::Post;
        e.shader    = "C.post";
        e.enabled   = false;
        e.insertion = PostInsertionPoint::AfterTonemap;
        e.priority  = 200;
        orig.passes.push_back(e);
    }
    FX_CHECK(SaveFxStack(tmp, orig));

    FxStackAsset loaded;
    FX_CHECK(LoadFxStack(tmp, loaded));
    FX_CHECK(loaded.passes.size() == 3);
    if (loaded.passes.size() == 3) {
        FX_CHECK(loaded.passes[0].kind   == FxStackKind::Post);
        FX_CHECK(loaded.passes[0].shader == "A.post");
        FX_CHECK(loaded.passes[0].enabled == true);
        FX_CHECK(loaded.passes[1].kind   == FxStackKind::Compute);
        FX_CHECK(loaded.passes[1].shader == "B.cs");
        FX_CHECK(loaded.passes[2].enabled == false);
        FX_CHECK(loaded.passes[2].shader == "C.post");
    }

    { std::error_code ec_; fs::remove(tmp, ec_); }
}

// ---------------------------------------------------------------------------
// テスト 7: Tex2D プロパティの round-trip (文字列値)
// ---------------------------------------------------------------------------
void TestTex2DRoundTrip()
{
    MYE_LOG_INFO("[selftest] FxStack: Tex2D property round-trip");

    namespace fs = std::filesystem;
    const std::wstring tmp = fs::temp_directory_path().wstring()
                             + L"\\mye_fxstack_test_tex2d.fxstack.json";

    FxStackAsset orig;
    {
        FxStackEntry e;
        e.kind      = FxStackKind::Post;
        e.shader    = "MyTex.post";
        e.insertion = PostInsertionPoint::BeforeTonemap;
        e.priority  = 100;
        // ビルトイン名
        e.properties["_Mask"] = std::string("white");
        // GUID hex 文字列
        e.properties["_LUT"]  = std::string("0102030405060708");
        orig.passes.push_back(std::move(e));
    }
    FX_CHECK(SaveFxStack(tmp, orig));

    FxStackAsset loaded;
    std::string err;
    FX_CHECK(LoadFxStack(tmp, loaded, &err));
    FX_CHECK(loaded.passes.size() == 1);
    if (loaded.passes.size() == 1) {
        const FxStackEntry& e = loaded.passes[0];

        auto it = e.properties.find("_Mask");
        FX_CHECK(it != e.properties.end());
        if (it != e.properties.end()) {
            const bool isStr = std::holds_alternative<std::string>(it->second);
            FX_CHECK(isStr);
            if (isStr) {
                FX_CHECK(std::get<std::string>(it->second) == "white");
            }
        }

        auto it2 = e.properties.find("_LUT");
        FX_CHECK(it2 != e.properties.end());
        if (it2 != e.properties.end()) {
            const bool isStr2 = std::holds_alternative<std::string>(it2->second);
            FX_CHECK(isStr2);
            if (isStr2) {
                FX_CHECK(std::get<std::string>(it2->second) == "0102030405060708");
            }
        }
    }

    { std::error_code ec_; fs::remove(tmp, ec_); }
}

// ---------------------------------------------------------------------------
// テスト 8: CameraOverride 時は fxstack (Post+Compute) を Resolve/Dispatch へ渡さない
// (M78 §4.1 / review-1 #1。RenderSystem は ShouldInjectProjectFxStack で両 Runner をガード)
// ---------------------------------------------------------------------------
void TestProjectFxStackInjectionPolicy()
{
    MYE_LOG_INFO("[selftest] FxStack: CameraOverride Post+Compute injection policy");

    // 真理値表 (cameraOverrideActive, lookRequested)。M109: ルックを要求したビューだけ CameraOverride でも注入する
    FX_CHECK(ShouldInjectProjectFxStack(false, false));
    FX_CHECK(ShouldInjectProjectFxStack(false, true));
    FX_CHECK(!ShouldInjectProjectFxStack(true, false)); // 既定の Scene ビュー (エディタ視界は不変)
    FX_CHECK(ShouldInjectProjectFxStack(true, true));   // 「ルックを表示」を ON にした Scene ビュー
}

// ---------------------------------------------------------------------------
// テスト 9: 実効 fxStack の決め方 (レビュー #7)。fxStack を持たないカメラへ切り替えたら null = パスを消す
// ---------------------------------------------------------------------------
void TestEffectiveFxStack()
{
    MYE_LOG_INFO("[selftest] FxStack: EffectiveFxStack");

    const AssetID fx{ 0x1234 };
    // 引数: (cameraOverrideActive, lookRequested, hasCameraPostFx, fxStack, pathResolvable)
    // 通常: Game View のカメラが解決できる fxStack を持つ
    FX_CHECK(EffectiveFxStack(false, false, true, fx, true) == fx);
    FX_CHECK(EffectiveFxStack(false, true, true, fx, true) == fx);
    // Scene View (CameraOverride) は look を要求しない限り null
    FX_CHECK(EffectiveFxStack(true, false, true, fx, true).IsNull());
    // look を要求した Scene View はカメラの適用中の fxStack を使う
    FX_CHECK(EffectiveFxStack(true, true, true, fx, true) == fx);
    // CameraPostFx の無いカメラ (カメラ無しも同じ扱い)。look を要求しても同じ
    FX_CHECK(EffectiveFxStack(false, false, false, fx, true).IsNull());
    FX_CHECK(EffectiveFxStack(true, true, false, fx, true).IsNull());
    // fxStack 未設定
    FX_CHECK(EffectiveFxStack(false, false, true, AssetID{}, false).IsNull());
    // GUID がパスに解決できない (アセット削除後など)
    FX_CHECK(EffectiveFxStack(false, false, true, fx, false).IsNull());
    FX_CHECK(EffectiveFxStack(true, true, true, fx, false).IsNull());
}

// ---------------------------------------------------------------------------
// テスト 10: fxstack.json を読み直す条件 (レビュー #6)。ID の切替かファイルの更新時だけ
// ---------------------------------------------------------------------------
void TestFxStackReloadDecision()
{
    MYE_LOG_INFO("[selftest] FxStack: NeedsFxStackReload");

    const AssetID a{ 0xA };
    const AssetID b{ 0xB };
    // 初回 (何も読んでいない)
    FX_CHECK(NeedsFxStackReload(AssetID{}, 0, a, 100));
    // 同じ ID・同じ更新時刻 → 読まない (毎フレームの同期読み込みをしない)
    FX_CHECK(!NeedsFxStackReload(a, 100, a, 100));
    // ファイルが書き換わった
    FX_CHECK(NeedsFxStackReload(a, 100, a, 101));
    // 別の fxStack に切り替わった
    FX_CHECK(NeedsFxStackReload(a, 100, b, 100));
    // 更新時刻が取れないファイルも、同じ状態のままなら読み直さない (失敗の WARN を毎フレーム出さない)
    FX_CHECK(!NeedsFxStackReload(a, 0, a, 0));
    // 実効 fxStack が null のときは読まない (パスを消す側の処理)
    FX_CHECK(!NeedsFxStackReload(a, 100, AssetID{}, 0));
}


// ---------------------------------------------------------------------------
// M109 sub-01: fxstack v2 (表面の上書き・ポストのグループ)
// ---------------------------------------------------------------------------

// テキストをそのまま temp ファイルへ書いて読み込む (壊れた / 古い形式の再現用)
bool LoadText(const char* text, FxStackAsset& out, std::string* err = nullptr)
{
    namespace fs = std::filesystem;
    const std::wstring tmp = fs::temp_directory_path().wstring() + L"\\mye_fxstack_test_v2.fxstack.json";
    {
        std::ofstream f(tmp, std::ios::binary);
        f << text;
    }
    const bool ok = LoadFxStack(tmp, out, err);
    { std::error_code ec_; fs::remove(tmp, ec_); }
    return ok;
}

// テスト 11: v2 の往復 (surface の全欄・post の group / maskDilatePx) と、書き出しは常に version 2
void TestV2RoundTrip()
{
    MYE_LOG_INFO("[selftest] FxStack: v2 round-trip");

    namespace fs = std::filesystem;
    const std::wstring tmp = fs::temp_directory_path().wstring() + L"\\mye_fxstack_test_v2rt.fxstack.json";

    FxStackAsset orig;
    orig.version = 1; // 古い版で持っていても、書き出しは 2
    {
        FxStackEntry e;
        e.kind = FxStackKind::Post;
        e.id = "StdPixelate#1";
        e.shader = "StdPixelate.post";
        e.insertion = PostInsertionPoint::AfterTonemap;
        e.priority = 100;
        e.group = 2;
        e.maskDilatePx = 3;
        e.properties["_PixelSize"] = 6.0f;
        orig.passes.push_back(e);
    }
    {
        FxStackEntry e;
        e.kind = FxStackKind::Surface;
        e.id = "StdToon#1";
        e.shader = "StdToon.surface";
        e.enabled = false;
        e.scope = SurfaceScope::Tag;
        e.scopeText = "tag";
        e.tag = 5;
        e.group = 0;
        e.inheritBase = false;
        e.includeCustomSurface = true;
        e.forceTransparent = true;
        e.boundsPadding = 0.25f;
        e.doubleSided = true;
        e.properties["_Steps"] = 3.0f;
        e.properties["_ShadowColor"] = std::array<float, 4>{ 0.35f, 0.35f, 0.45f, 1.0f };
        orig.passes.push_back(e);
    }
    {
        FxStackEntry e;
        e.kind = FxStackKind::Surface;
        e.id = "G";
        e.shader = "StdRim.surface";
        e.scope = SurfaceScope::Group;
        e.scopeText = "group";
        e.group = 4;
        orig.passes.push_back(e);
    }
    FX_CHECK(SaveFxStack(tmp, orig));

    FxStackAsset loaded;
    std::string err;
    FX_CHECK(LoadFxStack(tmp, loaded, &err));
    FX_CHECK(loaded.version == 2);
    FX_CHECK(loaded.passes.size() == 3);
    if (loaded.passes.size() == 3) {
        const FxStackEntry& p = loaded.passes[0];
        FX_CHECK(p.kind == FxStackKind::Post && p.group == 2 && p.maskDilatePx == 3 && p.valid);
        const FxStackEntry& s = loaded.passes[1];
        FX_CHECK(s.kind == FxStackKind::Surface && s.id == "StdToon#1" && s.shader == "StdToon.surface");
        FX_CHECK(!s.enabled && s.scope == SurfaceScope::Tag && s.tag == 5 && s.valid);
        FX_CHECK(!s.inheritBase && s.includeCustomSurface && s.forceTransparent && s.doubleSided);
        FX_CHECK(s.boundsPadding > 0.249f && s.boundsPadding < 0.251f);
        FX_CHECK(s.properties.size() == 2);
        const FxStackEntry& g = loaded.passes[2];
        FX_CHECK(g.scope == SurfaceScope::Group && g.group == 4 && g.valid);
    }
    {
        std::ifstream in(tmp, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        FX_CHECK(bytes.find("\"version\": 2") != std::string::npos);
        FX_CHECK(bytes.find('\r') == std::string::npos);
    }
    { std::error_code ec_; fs::remove(tmp, ec_); }
}

// テスト 12: v1 のファイルをそのまま読める (欠損は既定値)。version 1 のまま読み、書き出すと 2
void TestV1Compat()
{
    MYE_LOG_INFO("[selftest] FxStack: v1 compatibility / defaults");

    FxStackAsset loaded;
    FX_CHECK(LoadText(R"({"version":1,"passes":[
        {"kind":"post","shader":"MyTint.post","insertion":"AfterTonemap","priority":200,"properties":{"_Intensity":0.5}},
        {"kind":"compute","shader":"MySim.cs","dispatchPoint":"BeforePost"},
        {"shader":"NoKind.post"}
    ]})", loaded));
    FX_CHECK(loaded.version == 1);
    FX_CHECK(loaded.passes.size() == 3);
    if (loaded.passes.size() == 3) {
        const FxStackEntry& a = loaded.passes[0];
        FX_CHECK(a.kind == FxStackKind::Post && a.group == 0 && a.maskDilatePx == 1 && a.valid);
        FX_CHECK(a.priority == 200 && a.insertion == PostInsertionPoint::AfterTonemap);
        FX_CHECK(loaded.passes[1].kind == FxStackKind::Compute && loaded.passes[1].valid);
        FX_CHECK(loaded.passes[2].kind == FxStackKind::Post); // kind 省略 = post (従来どおり)
    }

    // surface: 欠損時の既定 (scope all / tag -1 / group 0 / inheritBase true / 他は false / padding 0)
    FxStackAsset d;
    FX_CHECK(LoadText(R"({"version":2,"passes":[{"kind":"surface","shader":"ToonFlat.surface"}]})", d));
    FX_CHECK(d.passes.size() == 1);
    if (d.passes.size() == 1) {
        const FxStackEntry& e = d.passes[0];
        FX_CHECK(e.kind == FxStackKind::Surface && e.enabled && e.valid);
        FX_CHECK(e.scope == SurfaceScope::All && e.tag == -1 && e.group == 0);
        FX_CHECK(e.inheritBase && !e.includeCustomSurface && !e.forceTransparent && !e.doubleSided);
        FX_CHECK(e.boundsPadding == 0.0f);
    }
}

// テスト 13: 範囲外の値は WARN して無効扱い (消さずに書き戻す)
void TestOutOfRangeIsInvalid()
{
    MYE_LOG_INFO("[selftest] FxStack: out-of-range -> invalid (kept)");

    FxStackAsset loaded;
    FX_CHECK(LoadText(R"({"version":2,"passes":[
        {"kind":"surface","id":"a","shader":"A.surface","scope":"tag","tag":64},
        {"kind":"surface","id":"b","shader":"B.surface","scope":"tag","tag":-1},
        {"kind":"surface","id":"c","shader":"C.surface","scope":"group","group":0},
        {"kind":"surface","id":"d","shader":"D.surface","scope":"group","group":9},
        {"kind":"surface","id":"e","shader":"E.surface","scope":"weird"},
        {"kind":"surface","id":"f","shader":"F.surface","boundsPadding":-1},
        {"kind":"post","id":"g","shader":"G.post","group":9},
        {"kind":"post","id":"h","shader":"H.post","maskDilatePx":9},
        {"kind":"surface","id":"ok1","shader":"Ok.surface","scope":"tag","tag":63},
        {"kind":"surface","id":"ok2","shader":"Ok.surface","scope":"group","group":8},
        {"kind":"post","id":"ok3","shader":"Ok.post","group":8,"maskDilatePx":8}
    ]})", loaded));
    FX_CHECK(loaded.passes.size() == 11);
    if (loaded.passes.size() == 11) {
        for (int i = 0; i < 8; ++i) {
            FX_CHECK(!loaded.passes[i].valid);
        }
        for (int i = 8; i < 11; ++i) {
            FX_CHECK(loaded.passes[i].valid);
        }
        FX_CHECK(loaded.passes[4].scope == SurfaceScope::Unknown);
    }

    // 無効の行も消えずに書き戻る (scope の読めない文字列もそのまま)
    namespace fs = std::filesystem;
    const std::wstring tmp = fs::temp_directory_path().wstring() + L"\\mye_fxstack_test_invalid.fxstack.json";
    FX_CHECK(SaveFxStack(tmp, loaded));
    FxStackAsset again;
    FX_CHECK(LoadFxStack(tmp, again));
    FX_CHECK(again.passes.size() == 11);
    if (again.passes.size() == 11) {
        FX_CHECK(again.passes[4].scopeText == "weird" && !again.passes[4].valid);
        FX_CHECK(again.passes[0].tag == 64 && !again.passes[0].valid);
        FX_CHECK(again.passes[6].group == 9 && !again.passes[6].valid);
    }
    { std::error_code ec_; fs::remove(tmp, ec_); }
}

// テスト 14: 未知の kind は保持して書き戻す (消さない・描かない・id にも触らない)
void TestUnknownKindPreserved()
{
    MYE_LOG_INFO("[selftest] FxStack: unknown kind is preserved");

    FxStackAsset loaded;
    FX_CHECK(LoadText(R"({"version":2,"passes":[
        {"kind":"post","id":"a","shader":"A.post"},
        {"kind":"hologram","id":"a","payload":{"x":[1,2,3],"s":"text"}},
        {"kind":"surface","id":"b","shader":"B.surface"}
    ]})", loaded));
    FX_CHECK(loaded.passes.size() == 3);
    if (loaded.passes.size() == 3) {
        FX_CHECK(loaded.passes[1].kind == FxStackKind::Unknown && !loaded.passes[1].enabled);
        FX_CHECK(loaded.passes[1].id == ""); // 中身を知らない行の id は触らない (post の "a" と重複扱いにしない)
        FX_CHECK(loaded.passes[0].id == "a");
    }

    namespace fs = std::filesystem;
    const std::wstring tmp = fs::temp_directory_path().wstring() + L"\\mye_fxstack_test_unknown.fxstack.json";
    FX_CHECK(SaveFxStack(tmp, loaded));
    std::ifstream in(tmp, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    FX_CHECK(bytes.find("\"hologram\"") != std::string::npos);
    FX_CHECK(bytes.find("\"payload\"") != std::string::npos);
    FX_CHECK(bytes.find("\"text\"") != std::string::npos);
    FxStackAsset again;
    FX_CHECK(LoadFxStack(tmp, again));
    FX_CHECK(again.passes.size() == 3 && again.passes[1].kind == FxStackKind::Unknown);
    { std::error_code ec_; fs::remove(tmp, ec_); }
}

// テスト 15: id が空・重複なら "<shader 短名>#n" を振って一意にする (重複でロードを失敗させない)
void TestUniqueIds()
{
    MYE_LOG_INFO("[selftest] FxStack: unique ids");

    FxStackAsset loaded;
    std::string err;
    FX_CHECK(LoadText(R"({"version":2,"passes":[
        {"kind":"post","id":"dup","shader":"A.post"},
        {"kind":"post","id":"dup","shader":"B.post"},
        {"kind":"post","shader":"StdPixelate.post"},
        {"kind":"post","shader":"StdPixelate.post"},
        {"kind":"surface","shader":"StdToon.surface"},
        {"kind":"compute","shader":"MySim.cs"},
        {"kind":"post","id":"StdPixelate#2","shader":"X.post"}
    ]})", loaded, &err));
    FX_CHECK(loaded.passes.size() == 7);
    if (loaded.passes.size() == 7) {
        FX_CHECK(loaded.passes[0].id == "dup");        // 最初の出現はそのまま
        FX_CHECK(loaded.passes[1].id == "B#1");        // 重複は振り直す
        FX_CHECK(loaded.passes[2].id == "StdPixelate#1");
        FX_CHECK(loaded.passes[3].id == "StdPixelate#3"); // 後ろの明示 id (#2) とぶつからない
        FX_CHECK(loaded.passes[4].id == "StdToon#1");
        FX_CHECK(loaded.passes[5].id == "MySim#1");
        FX_CHECK(loaded.passes[6].id == "StdPixelate#2");
        std::unordered_set<std::string> ids;
        for (const FxStackEntry& e : loaded.passes) {
            ids.insert(e.id);
        }
        FX_CHECK(ids.size() == loaded.passes.size());
    }
}

// ---------------------------------------------------------------------------
// テスト 17: FxStackLibrary (M109 sub-04)。未保存の文書 / ディスクの書き換えの拾い方 / 保存 / 予約
// ---------------------------------------------------------------------------
FxStackAsset MakeDoc(int passCount)
{
    FxStackAsset doc;
    for (int i = 0; i < passCount; ++i) {
        FxStackEntry e;
        e.kind = FxStackKind::Post;
        e.shader = "A.post";
        e.id = "p" + std::to_string(i);
        doc.passes.push_back(e);
    }
    return doc;
}

// ファイルの更新時刻を now + seconds にする (書き換えを確実に更新時刻の変化として見せる)
void TouchFile(const std::wstring& path, int seconds)
{
    std::error_code ec;
    std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() + std::chrono::seconds(seconds), ec);
}

void TestFxStackLibrary()
{
    MYE_LOG_INFO("[selftest] FxStack: FxStackLibrary");

    namespace fs = std::filesystem;
    const std::wstring tmp = fs::temp_directory_path().wstring() + L"\\mye_fxstack_test_library.fxstack.json";
    const std::wstring tmpNew = fs::temp_directory_path().wstring() + L"\\mye_fxstack_test_library_new.fxstack.json";
    { std::error_code ec_; fs::remove(tmp, ec_); fs::remove(tmpNew, ec_); }

    FxStackLibrary lib;
    const AssetID g{ 0xB001 };
    const AssetID n{ 0xB002 };

    // 台帳が知らない GUID / null
    FX_CHECK(!lib.Has(AssetID{}));
    FX_CHECK(lib.Get(AssetID{}).doc == nullptr);
    FX_CHECK(!lib.IsDirty(AssetID{ 0xDEAD }));
    FX_CHECK(!lib.Reserve(AssetID{}, tmp));
    FX_CHECK(!lib.Reserve(g, std::wstring()));

    // 予約 = 空の未保存文書。ファイルはまだ無い
    FX_CHECK(lib.Reserve(g, tmp));
    FX_CHECK(lib.Has(g) && lib.IsDirty(g));
    FX_CHECK(lib.PathOf(g) == tmp);
    {
        const FxStackLibrary::Snapshot s = lib.Get(g);
        FX_CHECK(s.doc != nullptr && s.doc->passes.empty());
    }
    FX_CHECK(!fs::exists(tmp));
    FX_CHECK(lib.Save(g)); // 書き先 = 予約したパス
    FX_CHECK(fs::exists(tmp) && !lib.IsDirty(g));
    const uint64_t revAfterSave = lib.Get(g).revision;
    FX_CHECK(lib.Get(g).revision == revAfterSave); // 自分の書き込みを読み直さない

    // 未保存でなければ、ディスクの書き換えを次の Get が拾う
    FX_CHECK(SaveFxStack(tmp, MakeDoc(2)));
    TouchFile(tmp, 10);
    {
        const FxStackLibrary::Snapshot s = lib.Get(g);
        FX_CHECK(s.doc != nullptr && s.doc->passes.size() == 2);
        FX_CHECK(s.revision > revAfterSave);
        FX_CHECK(lib.Get(g).revision == s.revision); // 更新時刻が同じなら読み直さない
    }

    // 未保存の文書は、ディスクの書き換えで上書きしない
    lib.SetDocument(g, MakeDoc(3));
    FX_CHECK(lib.IsDirty(g));
    FX_CHECK(SaveFxStack(tmp, MakeDoc(1)));
    TouchFile(tmp, 20);
    const uint64_t dirtyRev = lib.Get(g).revision;
    {
        const FxStackLibrary::Snapshot s = lib.Get(g);
        FX_CHECK(s.doc != nullptr && s.doc->passes.size() == 3);
        FX_CHECK(s.revision == dirtyRev);
    }
    {
        const std::vector<AssetID> dirty = lib.DirtyDocuments();
        FX_CHECK(dirty.size() == 1 && dirty[0] == g);
    }

    // Save: ディスクが文書の中身になり、未保存が消え、読み直しも起きない
    FX_CHECK(lib.Save(g));
    FX_CHECK(!lib.IsDirty(g));
    {
        FxStackAsset onDisk;
        FX_CHECK(LoadFxStack(tmp, onDisk) && onDisk.passes.size() == 3);
        const FxStackLibrary::Snapshot s = lib.Get(g);
        FX_CHECK(s.doc != nullptr && s.doc->passes.size() == 3 && s.revision == dirtyRev);
    }

    // MarkSaved: 別の経路 (Inspector) がファイルを書いた後に未保存だけを消す。文書は変えない
    lib.SetDocument(g, MakeDoc(4));
    const uint64_t markRev = lib.Get(g).revision;
    FX_CHECK(SaveFxStack(tmp, MakeDoc(4)));
    lib.MarkSaved(g);
    FX_CHECK(!lib.IsDirty(g));
    {
        const FxStackLibrary::Snapshot s = lib.Get(g);
        FX_CHECK(s.doc != nullptr && s.doc->passes.size() == 4 && s.revision == markRev);
    }

    // 別の GUID の新規予約。DirtyDocuments は GUID の昇順
    FX_CHECK(lib.Reserve(n, tmpNew));
    lib.SetDocument(g, MakeDoc(1));
    {
        const std::vector<AssetID> dirty = lib.DirtyDocuments();
        FX_CHECK(dirty.size() == 2 && dirty[0] == g && dirty[1] == n);
    }
    FX_CHECK(!fs::exists(tmpNew));
    FX_CHECK(lib.Save(n) && fs::exists(tmpNew));
    FX_CHECK(lib.DirtyDocuments().size() == 1);

    // 保存できないときは未保存のまま
    FX_CHECK(!lib.Save(AssetID{ 0xDEAD }));
    FX_CHECK(lib.IsDirty(g));

    { std::error_code ec_; fs::remove(tmp, ec_); fs::remove(tmpNew, ec_); }
}

// ---------------------------------------------------------------------------
// テスト 18: CameraPostFxFromSettings は MergeCameraPostFx の逆向き (M109 sub-04)
// ---------------------------------------------------------------------------
void TestCameraPostFxFromSettings()
{
    MYE_LOG_INFO("[selftest] FxStack: CameraPostFxFromSettings");

    PostProcess::Settings s;
    s.exposure = 1.7f;
    s.tonemap = 2;
    s.bloom = false;
    s.bloomThreshold = 0.8f;
    s.bloomIntensity = 0.3f;
    s.fxaa = false;
    s.chromAberration = 0.02f;
    s.vignetteIntensity = 0.4f;
    s.vignetteRadius = 0.6f;
    s.saturation = 0.3f;
    s.contrast = 1.2f;
    s.colorFilter = { 0.9f, 0.8f, 0.7f, 1.0f };
    s.godrayIntensity = 0.5f;
    s.lutIntensity = 0.25f;
    s.autoExposure = 1;
    s.aeSpeed = 2.0f;
    s.dofMaxRadius = 5.0f;
    s.motionBlurIntensity = 0.5f;
    s.taaOn = 1;
    s.taaFeedback = 0.8f;

    const CameraPostFxComponent c = CameraPostFxFromSettings(s);
    const PostProcess::Settings m = MergeCameraPostFx(s, c);
    FX_CHECK(m.exposure == s.exposure && m.tonemap == s.tonemap && m.bloom == s.bloom);
    FX_CHECK(m.bloomThreshold == s.bloomThreshold && m.bloomIntensity == s.bloomIntensity && m.fxaa == s.fxaa);
    FX_CHECK(m.chromAberration == s.chromAberration && m.vignetteIntensity == s.vignetteIntensity
             && m.vignetteRadius == s.vignetteRadius);
    FX_CHECK(m.saturation == s.saturation && m.contrast == s.contrast);
    FX_CHECK(m.colorFilter.x == s.colorFilter.x && m.colorFilter.y == s.colorFilter.y && m.colorFilter.z == s.colorFilter.z);
    FX_CHECK(m.godrayIntensity == s.godrayIntensity && m.lutIntensity == s.lutIntensity);
    FX_CHECK(m.autoExposure == s.autoExposure && m.aeSpeed == s.aeSpeed);
    FX_CHECK(m.dofMaxRadius == s.dofMaxRadius && m.motionBlurIntensity == s.motionBlurIntensity);
    FX_CHECK(m.taaOn == s.taaOn && m.taaFeedback == s.taaFeedback);
    // 既定のグローバル設定からは、既定の CameraPostFx と同じ組み込みポストの値になる
    const CameraPostFxComponent d = CameraPostFxFromSettings(PostProcess::Settings{});
    FX_CHECK(d.exposure == 1.0f && d.bloomOn && d.fxaaOn && d.saturation == 1.0f && !d.taaOn && d.fxStack.IsNull());
}

} // namespace

// ---------------------------------------------------------------------------
// エントリポイント
// ---------------------------------------------------------------------------
bool RunFxStackSelfTest()
{
    g_failCount = 0;
    MYE_LOG_INFO("=== FxStack SelfTest (M78c) ===");

    TestEmptyJson();
    TestPostRoundTrip();
    TestComputeEntry();
    TestInsertionStringConversion();
    TestBrokenJson();
    TestTypeMismatchJson(); // レビュー #8
    TestMixedPasses();
    TestTex2DRoundTrip();
    TestProjectFxStackInjectionPolicy();
    TestEffectiveFxStack();      // レビュー #7
    TestFxStackReloadDecision(); // レビュー #6
    TestV2RoundTrip();           // M109 sub-01
    TestV1Compat();
    TestOutOfRangeIsInvalid();
    TestUnknownKindPreserved();
    TestUniqueIds();
    TestFxStackLibrary();          // M109 sub-04
    TestCameraPostFxFromSettings();

    if (g_failCount == 0) {
        MYE_LOG_INFO("=== FxStack SelfTest: ALL PASS ===");
    } else {
        MYE_LOG_ERROR("=== FxStack SelfTest: %d FAIL(s) ===", g_failCount);
    }
    return g_failCount == 0;
}

} // namespace mye
