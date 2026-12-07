//====================================================================================
//                          StandardPostSelfTest.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ポスト共通 CB と標準ポスト 12 本の回帰テスト宣言
//====================================================================================
#pragma once

namespace mye {

// MyEnginePostFrame (C++ の EnginePostCB と HLSL のレイアウト照合 / gTime 等の出所) と、
// 標準ポスト 12 本 (assets\shaders\Std*.post.hlsl) の WARP 実描画での性質を検証する (M109 sub-07)。
// Editor.exe --selftest から呼ばれる
bool RunStandardPostSelfTest();

} // namespace mye
