//====================================================================================
//                          ScriptSourceLocator.h
//  MyEngin/ 秋田蓮音                                                       12/03/2026
//                                          スクリプトの欄 (変数) の宣言位置をソースから探す
//====================================================================================
#pragma once
#include <string>
#include <string_view>

namespace mye {

enum class ScriptLang {
    Cpp,    // GameLogic の C++ スクリプト (REGISTER_SCRIPT)
    CSharp, // assets\scripts の C# スクリプト (MyeScript)
};

// Inspector / 手触りモニタの Shift+クリックが出す依頼 (どのスクリプトの、どの欄か)。
// component は ECS の登録名 (C++ = struct 名、C# = 型の FullName)
struct ScriptFieldSourceRequest {
    std::string component;
    std::string field;
    ScriptLang lang = ScriptLang::Cpp;
};

struct ScriptSourceLocation {
    std::wstring path; // 空 = 見つからない
    int line = 0;      // 1 始まり
    bool fieldFound = false; // false = 型は見つかったが欄の宣言は見つからない (line は型の行)
};

// 登録名からソース上の型名を取り出す。C# の FullName は "Ns.Outer+Inner" の形なので最後の区切りの後ろ
std::string_view ScriptTypeNameFromComponent(std::string_view component);

// text の中から `struct|class <typeName>` の本体を探し、その直下 (入れ子の波括弧・括弧の外) で
// fieldName を宣言している行 (1 始まり) を返す。宣言とみなすのは名前の後に = ; { [ , が続くもの。
// 注釈と文字列リテラルの中は見ない。
//   - 欄が見つからない → 型の行を返し、fieldFound = false
//   - 型が見つからない → 0
// ABI (MyeScriptField) に宣言位置を持たせると版上げと C# ミラーの修正が要るので、ソースの走査で済ませる
int FindFieldLineInSource(std::string_view text, std::string_view typeName, std::string_view fieldName,
                          bool* fieldFound);

// dir 以下のソースから欄の宣言を探す (C++ は dir 直下の .cpp/.h/.hpp、C# は再帰の .cs。Generated\ は除く)。
// 型名と同じ名前のファイルを先に、残りはパスの昇順に見る (結果をファイル列挙の順に依存させない)。
// 欄まで見つかったファイルを優先し、無ければ最初に型が見つかったファイルの型の行を返す
ScriptSourceLocation LocateScriptField(const std::wstring& dir, ScriptLang lang, std::string_view component,
                                       std::string_view fieldName);

} // namespace mye
