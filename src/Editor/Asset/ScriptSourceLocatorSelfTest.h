//====================================================================================
//                          ScriptSourceLocatorSelfTest.h
//  MyEngin/ 秋田蓮音                                                       12/03/2026
//                                          スクリプトの欄の宣言位置探し (Shift+クリックでコードへ) の回帰テスト
//====================================================================================
#pragma once

namespace mye {

// FindFieldLineInSource の判定 (注釈・文字列・メソッド内・引数・前方宣言・CRLF) と、
// LocateScriptField のファイルの選び方 (同名ファイル優先・Generated 除外・欄の見つかるファイル優先) を一時ディレクトリで確かめる
bool RunScriptSourceLocatorSelfTest();

} // namespace mye
