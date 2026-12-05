//====================================================================================
//                          ScriptSourceLocator.cpp
//  MyEngin/ 秋田蓮音                                                       12/03/2026
//                                          スクリプトの欄 (変数) の宣言位置をソースから探す実装
//====================================================================================
#include "Editor/Asset/ScriptSourceLocator.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <vector>

#include "Engine/Platform/PathUtil.h"

namespace fs = std::filesystem;

namespace mye {

namespace {

// 識別子の文字。0x80 以上 (UTF-8 の多バイト文字) も識別子の一部とみなす = 日本語名の途中で切らない
bool IsIdentChar(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'
        || static_cast<unsigned char>(c) >= 0x80;
}

// 注釈と文字列・文字リテラルを取り除いた行の並び。行の数は元のテキストと同じ (行番号をそのまま使う)。
// C++ の生文字列と C# の逐語的文字列は区別しない — 閉じそこねても改行で通常の状態へ戻すので、ずれは 1 行で止まる
std::vector<std::string> CodeLines(std::string_view text)
{
    enum class State { Code, LineComment, BlockComment, String, Char };
    std::vector<std::string> lines(1);
    State state = State::Code;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const char next = i + 1 < text.size() ? text[i + 1] : '\0';
        if (c == '\n') {
            if (state != State::BlockComment) {
                state = State::Code;
            }
            lines.emplace_back();
            continue;
        }
        if (c == '\r') {
            continue;
        }
        switch (state) {
        case State::Code:
            if (c == '/' && next == '/') {
                state = State::LineComment;
                ++i;
            } else if (c == '/' && next == '*') {
                state = State::BlockComment;
                ++i;
            } else if (c == '"') {
                state = State::String;
            } else if (c == '\'') {
                state = State::Char;
            } else {
                lines.back() += c;
            }
            break;
        case State::LineComment:
            break;
        case State::BlockComment:
            if (c == '*' && next == '/') {
                state = State::Code;
                ++i;
            }
            break;
        case State::String:
        case State::Char:
            if (c == '\\' && next != '\n') {
                ++i; // エスケープされた引用符で閉じない
            } else if ((state == State::String && c == '"') || (state == State::Char && c == '\'')) {
                state = State::Code;
            }
            break;
        }
    }
    return lines;
}

// line の from 以降で、前後が識別子の文字でない word の位置。無ければ npos
size_t FindWord(std::string_view line, std::string_view word, size_t from)
{
    while (from < line.size()) {
        const size_t pos = line.find(word, from);
        if (pos == std::string_view::npos) {
            return pos;
        }
        const bool startOk = pos == 0 || !IsIdentChar(line[pos - 1]);
        const size_t end = pos + word.size();
        const bool endOk = end >= line.size() || !IsIdentChar(line[end]);
        if (startOk && endOk) {
            return pos;
        }
        from = pos + 1;
    }
    return std::string_view::npos;
}

// pos の直前にある識別子 (空白を飛ばす)
std::string_view PrecedingIdentifier(std::string_view line, size_t pos)
{
    size_t end = pos;
    while (end > 0 && (line[end - 1] == ' ' || line[end - 1] == '\t')) {
        --end;
    }
    size_t begin = end;
    while (begin > 0 && IsIdentChar(line[begin - 1])) {
        --begin;
    }
    return line.substr(begin, end - begin);
}

// 型の本体の直下だけを集めた 1 行に、fieldName の宣言があるか
bool DeclaresField(std::string_view memberText, std::string_view fieldName)
{
    for (size_t pos = FindWord(memberText, fieldName, 0); pos != std::string_view::npos;
         pos = FindWord(memberText, fieldName, pos + 1)) {
        size_t after = pos + fieldName.size();
        while (after < memberText.size() && (memberText[after] == ' ' || memberText[after] == '\t')) {
            ++after;
        }
        if (after >= memberText.size()) {
            continue;
        }
        const char c = memberText[after];
        const bool assign = c == '=' && (after + 1 >= memberText.size() || memberText[after + 1] != '=');
        if (assign || c == ';' || c == '{' || c == '[' || c == ',') {
            return true;
        }
    }
    return false;
}

bool EqualsIgnoreCase(const std::wstring& a, std::string_view b)
{
    const std::wstring wb = Utf8ToWide(b);
    return a.size() == wb.size()
        && std::equal(a.begin(), a.end(), wb.begin(), [](wchar_t x, wchar_t y) {
               return std::towlower(x) == std::towlower(y);
           });
}

std::wstring LowerExtension(const fs::path& p)
{
    std::wstring ext = p.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return ext;
}

std::string ReadFileBytes(const fs::path& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return {};
    }
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0) {
        text.erase(0, 3); // BOM が先頭の識別子にくっつかないように
    }
    return text;
}

} // namespace

std::string_view ScriptTypeNameFromComponent(std::string_view component)
{
    const size_t cut = component.find_last_of(".+");
    return cut == std::string_view::npos ? component : component.substr(cut + 1);
}

int FindFieldLineInSource(std::string_view text, std::string_view typeName, std::string_view fieldName,
                          bool* fieldFound)
{
    if (fieldFound != nullptr) {
        *fieldFound = false;
    }
    if (typeName.empty() || fieldName.empty()) {
        return 0;
    }
    const std::vector<std::string> lines = CodeLines(text);
    for (size_t typeLine = 0; typeLine < lines.size(); ++typeLine) {
        const std::string_view head = lines[typeLine];
        for (size_t pos = FindWord(head, typeName, 0); pos != std::string_view::npos;
             pos = FindWord(head, typeName, pos + 1)) {
            const std::string_view keyword = PrecedingIdentifier(head, pos);
            if (keyword != "struct" && keyword != "class") {
                continue;
            }
            // 本体の開き括弧まで進む。先に ; が来たら前方宣言 (friend class X; も同じ)。
            // template<class T> のような型引数は > , = ) が続くので型の定義ではない
            size_t li = typeLine;
            size_t col = pos + typeName.size();
            bool body = false;
            bool rejected = false;
            while (li < lines.size() && !body && !rejected) {
                const std::string_view s = lines[li];
                for (; col < s.size(); ++col) {
                    const char c = s[col];
                    if (c == '{') {
                        body = true;
                        ++col;
                        break;
                    }
                    if (c == ';' || ((c == '>' || c == ',' || c == '=' || c == ')') && li == typeLine
                                     && s.find_first_not_of(" \t", pos + typeName.size()) == col)) {
                        rejected = true;
                        break;
                    }
                }
                if (!body && !rejected) {
                    ++li;
                    col = 0;
                }
            }
            if (!body) {
                continue;
            }
            // 本体の直下 (深さ 1・括弧の外) の文字だけを行ごとに集めて宣言を探す。
            // メソッドの中 (深さ 2 以上) と引数リストの中の同名は宣言とみなさない
            int depth = 1;
            int paren = 0;
            for (; li < lines.size(); ++li, col = 0) {
                const std::string_view s = lines[li];
                std::string member;
                for (; col < s.size() && depth > 0; ++col) {
                    const char c = s[col];
                    const bool direct = depth == 1 && paren == 0;
                    if (c == '{') {
                        if (direct) {
                            member += c;
                        }
                        ++depth;
                    } else if (c == '}') {
                        --depth;
                    } else if (c == '(') {
                        if (direct) {
                            member += c;
                        }
                        ++paren;
                    } else if (c == ')') {
                        paren = paren > 0 ? paren - 1 : 0;
                    } else if (direct) {
                        member += c;
                    }
                }
                if (DeclaresField(member, fieldName)) {
                    if (fieldFound != nullptr) {
                        *fieldFound = true;
                    }
                    return static_cast<int>(li) + 1;
                }
                if (depth == 0) {
                    break;
                }
            }
            return static_cast<int>(typeLine) + 1;
        }
    }
    return 0;
}

ScriptSourceLocation LocateScriptField(const std::wstring& dir, ScriptLang lang, std::string_view component,
                                       std::string_view fieldName)
{
    ScriptSourceLocation result;
    const std::string_view typeName = ScriptTypeNameFromComponent(component);
    if (dir.empty() || typeName.empty() || fieldName.empty()) {
        return result;
    }
    std::vector<fs::path> files;
    std::error_code ec;
    const fs::path root(dir);
    if (lang == ScriptLang::Cpp) {
        // GameLogic の生成プロジェクトは Scripts 直下だけを集める (WriteGameLogicProject と同じ範囲)
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            const std::wstring ext = LowerExtension(it->path());
            if (it->is_regular_file(ec) && (ext == L".cpp" || ext == L".h" || ext == L".hpp")) {
                files.push_back(it->path());
            }
        }
    } else {
        for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec) || LowerExtension(it->path()) != L".cs") {
                continue;
            }
            // Generated\ はスキーマから作るコード。利用者が書いた型はここに無い
            const fs::path rel = it->path().lexically_relative(root);
            if (!rel.empty() && EqualsIgnoreCase(rel.begin()->wstring(), "Generated")) {
                continue;
            }
            files.push_back(it->path());
        }
    }
    // 型名と同名のファイルを先に。残りはパスの昇順 (directory_iterator の順は保証されない)
    std::sort(files.begin(), files.end(), [&](const fs::path& a, const fs::path& b) {
        const bool aNamed = EqualsIgnoreCase(a.stem().wstring(), typeName);
        const bool bNamed = EqualsIgnoreCase(b.stem().wstring(), typeName);
        if (aNamed != bNamed) {
            return aNamed;
        }
        return a.wstring() < b.wstring();
    });
    for (const fs::path& file : files) {
        bool fieldFound = false;
        const int line = FindFieldLineInSource(ReadFileBytes(file), typeName, fieldName, &fieldFound);
        if (line <= 0) {
            continue;
        }
        if (fieldFound) {
            return ScriptSourceLocation{ file.wstring(), line, true };
        }
        if (result.path.empty()) {
            result = ScriptSourceLocation{ file.wstring(), line, false };
        }
    }
    return result;
}

} // namespace mye
