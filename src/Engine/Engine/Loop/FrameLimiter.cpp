//====================================================================================
//                          FrameLimiter.cpp
//  MyEngin/ 秋田蓮音                                                       12/03/2026
//                                          描画フレームの上限の実装
//====================================================================================
#include "Engine/Engine/Loop/FrameLimiter.h"

#include <Windows.h>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Engine/App/ProjectSettingsFile.h"
#include "Engine/Platform/Clock.h"

namespace mye {

namespace {

// 締め切りのこれだけ手前までをタイマーで眠り、残りは回して待つ (タイマーの起き遅れでフレームが揺れないように)
constexpr double kSpinSeconds = 0.0005;
// 上限の範囲 (これより小さい値は描画が止まって見え、大きい値は意味が無い)
constexpr int kMinFps = 10;
constexpr int kMaxFps = 1000;

} // namespace

FrameLimiter::~FrameLimiter()
{
    if (timer_ != nullptr) {
        CloseHandle(static_cast<HANDLE>(timer_));
    }
}

void FrameLimiter::SetMaxFps(int maxFps)
{
    maxFps_ = (maxFps <= 0) ? 0 : ((maxFps < kMinFps) ? kMinFps : ((maxFps > kMaxFps) ? kMaxFps : maxFps));
    deadline_ = -1.0;
    if (maxFps_ > 0 && timer_ == nullptr) {
        // Windows 10 1803 以降の高精度タイマー (timeBeginPeriod を変えずに 1 ms 未満で起きられる)
        timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    }
}

double FrameLimiter::NextDeadline(double prevDeadline, double now, double period)
{
    if (prevDeadline < 0.0) {
        return now + period;
    }
    const double next = prevDeadline + period;
    return (next < now - period) ? now + period : next;
}

void FrameLimiter::Wait(const Clock& clock)
{
    if (maxFps_ <= 0) {
        return;
    }
    const double period = 1.0 / static_cast<double>(maxFps_);
    double now = clock.Now();
    if (deadline_ < 0.0) {
        deadline_ = now; // 初回は待たない (次のフレームから間隔を揃える)
    } else {
        const double remain = deadline_ - now;
        if (remain > kSpinSeconds) {
            const double sleepSec = remain - kSpinSeconds;
            if (timer_ != nullptr) {
                LARGE_INTEGER due;
                due.QuadPart = -static_cast<LONGLONG>(sleepSec * 1.0e7); // 負 = 相対時間 (100 ns 単位)
                if (SetWaitableTimer(static_cast<HANDLE>(timer_), &due, 0, nullptr, nullptr, FALSE)) {
                    WaitForSingleObject(static_cast<HANDLE>(timer_), INFINITE);
                }
            } else {
                Sleep(static_cast<DWORD>(sleepSec * 1000.0));
            }
        }
        // 残りは回して待つ
        while (clock.Now() < deadline_) {
            YieldProcessor();
        }
        now = clock.Now();
    }
    deadline_ = NextDeadline(deadline_, now, period);
}

int LoadMaxFpsSetting(const std::wstring& assetsRoot)
{
    nlohmann::json root;
    if (ReadProjectSettingsFile(ProjectSettingsPath(assetsRoot), root) != ProjectSettingsRead::Ok) {
        return 0;
    }
    if (!root.contains("rendering") || !root["rendering"].is_object() || !root["rendering"].contains("maxFps")) {
        return 0;
    }
    const nlohmann::json& v = root["rendering"]["maxFps"];
    if (!v.is_number_integer() || v.get<int64_t>() < 0) {
        MYE_LOG_WARN("[render] rendering.maxFps must be a non-negative integer: no frame limit");
        return 0;
    }
    const int64_t fps = v.get<int64_t>();
    return (fps > kMaxFps) ? kMaxFps : static_cast<int>(fps);
}

} // namespace mye
