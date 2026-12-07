//====================================================================================
//                          SurfaceOverrideSelfTest.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          表面の上書き (M109 sub-01) の回帰テスト
//====================================================================================
#pragma once

namespace mye {

// ヘッドレス: 解決関数・派生マテリアルの鍵と寿命・Renderer 層の派生マテリアル API。0 件失敗で true
bool RunSurfaceOverrideSelfTest();

// WARP のオフスクリーン描画: RenderSystem::Render を通して Forward / Deferred で上書きが効くこと、
// 効かない構成 (上書きなし / Scene ビュー) で絵が変わらないこと。0 件失敗で true
bool RunSurfaceOverrideRenderSelfTest();

} // namespace mye
