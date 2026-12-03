//====================================================================================
//                          FeelMonitorSelfTest.h
//  MyEngin/ 秋田蓮音                                                       12/03/2026
//                                          手触りモニタの調整欄 (留めた欄) の回帰テスト
//====================================================================================
#pragma once

namespace mye {

// 留められる欄の種類 (IsFeelPinnable)、留める操作の重複の扱い (AddFeelPin)、
// editor_settings.json の往復と壊れた項目の読み飛ばしを確かめる。ImGui の描画は対象外
bool RunFeelMonitorSelfTest();

} // namespace mye
