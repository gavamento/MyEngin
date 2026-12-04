//====================================================================================
//                          FrameLimiter.h
//  MyEngin/ 秋田蓮音                                                       12/03/2026
//                                          描画フレームの上限 (project_settings.json の rendering.maxFps)
//====================================================================================
#pragma once
#include <string>

namespace mye {

class Clock;

// 垂直同期だけだとフレーム数は画面のリフレッシュレートで決まり、240 Hz の画面では sim (60 tick) の 4 倍描く。
// 上限を決めると、Present の後でその間隔になるまで待つ (描画専用。sim・ハッシュ・.rep には触れない)。
// 垂直同期を切った起動 (--no-vsync・リプレイの記録と検証・--warp など) では使わない = 検証は従来どおり全速
class FrameLimiter {
public:
    // maxFps <= 0 = 上限なし
    void SetMaxFps(int maxFps);
    int MaxFps() const { return maxFps_; }

    // Present の後に呼ぶ。clock はループの単調時計。次の締め切りまで眠り、締め切りを進める
    void Wait(const Clock& clock);

    // 次の締め切り (秒)。prevDeadline に period を足す。now より 1 周期以上遅れていたら now から数え直す
    // (重いフレームの後に、取り返そうとして待たずに連続で描かない)。prevDeadline < 0 = 初回
    static double NextDeadline(double prevDeadline, double now, double period);

    ~FrameLimiter();

private:
    int maxFps_ = 0;
    double deadline_ = -1.0;
    void* timer_ = nullptr; // 高精度の待機タイマー (HANDLE)。作れなければ Sleep で待つ
};

// `assets\project_settings.json` の `"rendering"."maxFps"` (整数、0 = 上限なし)。
// ファイルが無い・キーが無い = 0。数でない・負の値はログへ 1 行出して 0
int LoadMaxFpsSetting(const std::wstring& assetsRoot);

} // namespace mye
