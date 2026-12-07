//====================================================================================
//                          StandardSurfaceSelfTest.h
//  MyEngin/ 秋田蓮音                                                       12/08/2026
//                                          標準表面シェーダー 9 本 (M109 sub-08) の回帰テスト
//====================================================================================
#pragma once

namespace mye {

// WARP: 9 本の全生成エントリ (色・速度・影・スキン) のコンパイル、Properties と cbuffer の一致、
// 引き継ぎ名、Forward / Deferred の球の描画、シェーダーごとの性質 (段・時間・影・半透明・欠け)。0 件失敗で true
bool RunStandardSurfaceSelfTest();

} // namespace mye
