//====================================================================================
//                          CreateMenuSelfTest.h
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          Create メニューの UI ウィジェット生成（InputField のフォント）の回帰テスト
//====================================================================================
#pragma once

namespace mye {

// Create > UI > Input Field が Text / Placeholder に入れるフォントアセットの選び方
// (プロジェクトのフォントアセットのうち正規化パスの昇順で先頭、無ければ 0) を確かめる。D3D もウィンドウも作らない
bool RunCreateMenuSelfTest();

} // namespace mye
