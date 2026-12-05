//====================================================================================
//                          FrameLimiterSelfTest.cpp
//  MyEngin/ 秋田蓮音                                                       12/03/2026
//                                          描画フレームの上限の回帰テスト
//====================================================================================
#include "Engine/Engine/Loop/FrameLimiterSelfTest.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

#include <Windows.h>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Engine/Loop/FrameLimiter.h"
#include "Engine/Platform/Clock.h"

namespace mye {

namespace {

bool WriteText(const std::filesystem::path& path, const std::string& text)
{
    std::ofstream f(path, std::ios::binary);
    f << text;
    return static_cast<bool>(f);
}

} // namespace

bool RunFrameLimiterSelfTest()
{
    int failures = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) {
            ++failures;
            MYE_LOG_ERROR("[selftest] framelimiter FAIL: %s", what);
        }
    };
    const auto approxEq = [](double a, double b) { return std::fabs(a - b) < 1e-9; };

    // ---- 締め切りの進め方 ----
    const double p = 1.0 / 60.0;
    check(approxEq(FrameLimiter::NextDeadline(-1.0, 2.0, p), 2.0 + p), "first deadline is now + period");
    check(approxEq(FrameLimiter::NextDeadline(2.0, 2.0, p), 2.0 + p), "on time: deadline advances by one period");
    // 少し遅れた (1 周期以内) なら間隔を保つ = 平均のフレーム数を上限に揃える
    check(approxEq(FrameLimiter::NextDeadline(2.0, 2.0 + p * 0.5, p), 2.0 + p), "slightly late keeps the cadence");
    // 1 周期以上遅れたら now から数え直す (待たずに連続で描いて取り返さない)
    check(approxEq(FrameLimiter::NextDeadline(2.0, 2.0 + p * 3.0, p), 2.0 + p * 4.0), "far behind restarts from now");

    // ---- 範囲への丸め ----
    FrameLimiter clamp;
    clamp.SetMaxFps(0);
    check(clamp.MaxFps() == 0, "0 = no limit");
    clamp.SetMaxFps(-5);
    check(clamp.MaxFps() == 0, "negative = no limit");
    clamp.SetMaxFps(3);
    check(clamp.MaxFps() == 10, "too small is raised to 10");
    clamp.SetMaxFps(5000);
    check(clamp.MaxFps() == 1000, "too large is lowered to 1000");

    // ---- project_settings.json の読み方 ----
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    const std::filesystem::path dir = std::filesystem::path(tmp) / L"mye_framelimiter_selftest";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    const std::filesystem::path settings = dir / L"project_settings.json";
    check(LoadMaxFpsSetting(dir.wstring()) == 0, "missing file = 0");
    WriteText(settings, "{\"rendering\":{\"renderPath\":\"deferred\"}}");
    check(LoadMaxFpsSetting(dir.wstring()) == 0, "missing key = 0");
    WriteText(settings, "{\"rendering\":{\"maxFps\":60}}");
    check(LoadMaxFpsSetting(dir.wstring()) == 60, "rendering.maxFps is read");
    WriteText(settings, "{\"rendering\":{\"maxFps\":-1}}");
    check(LoadMaxFpsSetting(dir.wstring()) == 0, "negative value = 0");
    WriteText(settings, "{\"rendering\":{\"maxFps\":\"60\"}}");
    check(LoadMaxFpsSetting(dir.wstring()) == 0, "non-number = 0");
    WriteText(settings, "{\"rendering\":{\"maxFps\":99999}}");
    check(LoadMaxFpsSetting(dir.wstring()) == 1000, "too large is lowered to 1000");
    std::filesystem::remove_all(dir, ec);

    // ---- 実際に待つ: 100 fps で 10 フレーム = 9 区間が 90 ms を下回らない ----
    {
        Clock clock;
        clock.Init();
        FrameLimiter limiter;
        limiter.SetMaxFps(100);
        limiter.Wait(clock); // 初回は待たない
        const double begin = clock.Now();
        for (int i = 0; i < 9; ++i) {
            limiter.Wait(clock);
        }
        const double elapsed = clock.Now() - begin;
        check(elapsed >= 0.09 - 0.0005, "frames are not shorter than the limit");
        check(elapsed < 0.5, "the wait does not overshoot wildly");
        MYE_LOG_INFO("[selftest] framelimiter: 9 frames at 100 fps took %.1f ms", elapsed * 1000.0);
    }

    MYE_LOG_INFO("[selftest] framelimiter: %s", failures == 0 ? "PASS" : "FAIL");
    return failures == 0;
}

} // namespace mye
