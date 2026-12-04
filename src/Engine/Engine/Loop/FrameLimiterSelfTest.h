//====================================================================================
//                          FrameLimiterSelfTest.h
//  MyEngin/ 秋田蓮音                                                       12/03/2026
//                                          描画フレームの上限の回帰テスト
//====================================================================================
#pragma once

namespace mye {

// FrameLimiter の締め切りの進め方 (初回・遅れたときの数え直し)、上限の範囲への丸め、
// project_settings.json の rendering.maxFps の読み方 (無い・負・数でない・大きすぎる) と、
// 実際に待って間隔が上限より短くならないことを検証する
bool RunFrameLimiterSelfTest();

} // namespace mye
