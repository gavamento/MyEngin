//====================================================================================
//                          GroupMaskSelfTest.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ポストの物単位 (M109 sub-03) の回帰テスト
//====================================================================================
#pragma once

namespace mye {

// ヘッドレス: 深度の線形化式 (HLSL ミラー)・許容幅の定数・ランナーのグループ指定の流入。0 件失敗で true
bool RunGroupMaskSelfTest();

// WARP のオフスクリーン描画: RenderSystem::Render を通して、グループの画素だけにポストが効くこと、
// 隠れた部分・膨張・スキン・TAA・正射影・パスが走らない条件。0 件失敗で true
bool RunGroupMaskRenderSelfTest();

} // namespace mye
