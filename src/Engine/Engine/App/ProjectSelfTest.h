//====================================================================================
//                          ProjectSelfTest.h
//  MyEngin/ 秋田蓮音                                                       12/01/2026
//                                          起動シーンの決め方の回帰テスト
//====================================================================================
#pragma once

namespace mye {

// 引数でシーンを指定しない起動が開くシーン (ResolveStartScenePath) の優先順位と、配布物の boot_scene.json の
// 読み書きを固定する: マニフェスト → boot_scene.json → main.scene.json、assets の外を指す値は読まない
bool RunProjectSelfTest();

} // namespace mye
