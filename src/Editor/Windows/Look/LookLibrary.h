//====================================================================================
//                          LookLibrary.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ルック窓のライブラリ表 (標準シェーダーの項目と自作の列挙、複製して自作にする)
//====================================================================================
#pragma once
#include <string>
#include <vector>

#include "Engine/Core/Localization/Localization.h"
#include "Engine/Renderer/PostFx/FxStackAsset.h"
#include "Engine/Renderer/Shader/ProjectShaderProperties.h"

namespace mye {

class ShaderManager;

// ライブラリに並ぶシェーダーの種類
enum class LookItemKind : int32_t {
    Surface = 0, // *.surface (表面の上書き)
    Post    = 1, // *.post (ポスト)
};

// カードに出す分類
enum class LookCategory : int32_t {
    Stylize = 0, // 絵作り (トゥーン・ピクセル化・ハーフトーン等)
    Color   = 1, // 色 (グレー・色相・ポスタライズ等)
    Lens    = 2, // レンズ (歪み・ブラー・グレイン等)
    Light   = 3, // 光 (リム・脈動・ホログラム等)
    Motion  = 4, // 動き (UV スクロール・揺れ・ディゾルブ等)
};

// 標準シェーダー 1 本の項目。中身 (HLSL) はエンジンの assets\shaders に Std*.surface.hlsl / Std*.post.hlsl として置く
struct LookLibraryItem {
    std::string shortName;                // "StdToon" (拡張子なし。シェーダー名は ShaderNameOf)
    LookItemKind kind = LookItemKind::Surface;
    StrId displayName = StrId::Win_Look;  // カードと行の表示名
    StrId description = StrId::Win_Look;  // カードの説明
    LookCategory category = LookCategory::Stylize;
    PostInsertionPoint defaultInsertion = PostInsertionPoint::AfterTonemap; // ポストだけ
    bool defaultForceTransparent = false;                                   // 表面だけ (ホログラム等)
    float defaultBoundsPadding = 0.0f;                                      // 表面だけ: 追加時の境界の余白 [m] (頂点を動かすシェーダー用)
    // 余白の提案 (頂点を動かす表面だけ): 振幅の Properties 名と、振幅に掛けて余白にする倍率。名前が空なら提案しない
    const char* paddingAmplitudeProperty = nullptr;
    float paddingPerAmplitude = 0.0f;
};

// "StdToon" + 表面 → "StdToon.surface"
std::string ShaderNameOf(const LookLibraryItem& item);
// "StdToon.surface" → 種類 (拡張子で決める)。表面でもポストでもなければ false
bool ShaderKindOf(const std::string& shaderName, LookItemKind& kind);
// 拡張子 (.surface / .post / .cs) を除いた短名。表示名の代わりに使う
std::string ShortShaderName(const std::string& shaderName);

// 標準の項目の表と、自作の列挙。ImGui に依存しない
class LookLibrary {
public:
    // 標準の項目を足す。標準シェーダーを作るサブ (M109g / M109h) が RegisterStandardLookItems から呼ぶ
    void Add(LookLibraryItem item);

    const std::vector<LookLibraryItem>& Standard() const { return items_; }
    // 種類で絞った標準の項目 (表の順)
    std::vector<const LookLibraryItem*> StandardOf(LookItemKind kind) const;
    // シェーダー名 ("StdToon.surface") に対応する標準の項目。無ければ nullptr
    const LookLibraryItem* FindStandard(const std::string& shaderName) const;
    bool IsStandard(const std::string& shaderName) const { return FindStandard(shaderName) != nullptr; }

    // 自作 = プロジェクト索引の *.surface / *.post から標準の表にあるものを除いたもの (名前の昇順)
    std::vector<std::string> Custom(const ShaderManager& shaders, LookItemKind kind) const;

private:
    std::vector<LookLibraryItem> items_;
};

// 標準の項目を表へ登録する (LookLibraryStandard.cpp)。標準シェーダーを足すサブがここへ行を足す
void RegisterStandardLookItems(LookLibrary& library);

// 「複製して自作にする」の結果
struct LookDuplicateResult {
    bool ok = false;
    std::string newShaderName; // "StdToon_Copy.surface"
    std::wstring newPath;      // 書いた HLSL の絶対パス
    std::string error;         // 失敗の理由 (ok == false)
};

// shaderName の HLSL を <assetsRoot>\shaders\<短名>_Copy[N].<種類>.hlsl へ一意名で写し、プロジェクト索引を作り直す。
// 元は標準でも自作でもよい。呼び出し側が行のシェーダを新しい名前へ差し替える (値は触らない)
LookDuplicateResult DuplicateShaderToProject(ShaderManager& shaders, const std::wstring& assetsRoot,
                                             const std::string& shaderName);

// 表面の行の範囲の表示 ("全体" / "タグ: 敵" / "G2")。fxstack 一覧 (Inspector) とルック窓が共有する
std::string FormatScopeLabel(const FxStackEntry& entry);

// 頂点を動かす標準の表面の「境界の余白」の提案 [m]。item に提案の設定が無い、または振幅が分からなければ負。
// 振幅 = entry.properties の値 (無ければ schema の既定値)。窓が、余白が足りないときに出す
float SuggestedBoundsPadding(const LookLibraryItem& item, const FxStackEntry& entry, const PropertyParseResult& schema);

// 範囲バッジの短い表示 (ポストの group は "G3" / 全体は "全体")
std::string FormatGroupBadge(int group);

const char* CategoryName(LookCategory category);

} // namespace mye
