/*----
 FxStackAsset.h  fxstack.json のデータ型・ロード・保存
 作成者: 秋田蓮音                                09/22/2026
----*/
#pragma once
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

#include "Engine/Renderer/PostFx/ProjectEffectRunner.h"  // PostInsertionPoint / PropValue

namespace mye {

// fxstack パスの種別
enum class FxStackKind : int32_t
{
    Post    = 0, // *.post.hlsl — BeforeTonemap / AfterTonemap へ挿入
    Compute = 1, // *.cs.hlsl  — シーン駆動 Dispatch (sub-04 で実行)
    Surface = 2, // *.surface.hlsl — 描画アイテムのマテリアルを差し替える表面の上書き (v2)
    Unknown = 3, // 未知の kind。rawJson をそのまま保持して書き戻す (消さない)
};

// 表面の上書きの範囲 (v2)
enum class SurfaceScope : int32_t
{
    All     = 0, // 全体
    Tag     = 1, // TagComponent の実効マスク (自分 + 祖先) に tag のビットがある物
    Group   = 2, // RenderGroupComponent の実効マスクに group のビットがある物
    Unknown = 3, // 読めない scope 文字列 (その行は無効扱い。scopeText をそのまま書き戻す)
};

// fxstack.json の 1 パスエントリ
struct FxStackEntry
{
    FxStackKind kind          = FxStackKind::Post;
    std::string shader;               // ShaderManager::Load() に渡す名前 (例: "MyTint.post")
    bool        enabled       = true;

    // 読み込み時の検証結果。範囲外の値を持つ行は false (描かない。ただし消さず、保存では元の値を書き戻す)。
    // ファイルには書かない
    bool        valid         = true;

    // kind==Post
    PostInsertionPoint insertion = PostInsertionPoint::BeforeTonemap;
    int                priority  = 100;

    // kind==Compute (sub-04 で使用)
    std::string id;
    bool writesSceneColor = false;
    std::string dispatchPoint;        // "BeforePost" / "BeforeTonemap" / "AfterTonemap"

    // 両方: プロパティ値の辞書 (JSON "properties" オブジェクト → 名前→値)
    std::unordered_map<std::string, PropValue> properties;

    // ---- v2 ----
    // kind==Post: group 0 = 全体、1..8 = そのグループの画素だけ (描画は別サブ)。maskDilatePx は 0..8
    // kind==Surface: scope==Group のときの対象グループ (1..8)
    int  group        = 0;
    int  maskDilatePx = 1;

    // kind==Surface
    SurfaceScope scope = SurfaceScope::All;
    std::string  scopeText = "all";   // 読んだ scope 文字列 (scope==Unknown の書き戻し用)
    int          tag   = -1;          // scope==Tag のときのタグ番号 (0..63)
    bool         inheritBase          = true;  // 元マテリアルの baseColor / texture / normalMap を同名プロパティへ引き継ぐ
    bool         includeCustomSurface = false; // 元が自作サーフェスのマテリアルにも掛ける
    bool         forceTransparent     = false; // 元が不透明でも半透明として描く
    float        boundsPadding        = 0.0f;  // 視錐台カリング / 影の AABB の余白 [m]
    bool         doubleSided          = false;

    // kind==Unknown: 元の JSON テキスト (書き戻し用)
    std::string  rawJson;
};

// *.fxstack.json 全体
struct FxStackAsset
{
    int                      version = 2;      // 読んだ版。書き出しは常に kFxStackWriteVersion
    std::vector<FxStackEntry> passes;
};

// 書き出す版。読み込みは 1 / 2 を受ける
inline constexpr int kFxStackWriteVersion = 2;

// 範囲の定数 (spec §4.2)
inline constexpr int kFxStackMaxGroup       = 8;  // グループは 1..8
inline constexpr int kFxStackMaxTag         = 63; // タグは 0..63
inline constexpr int kFxStackMaxMaskDilate  = 8;  // maskDilatePx は 0..8

// 既知の kind (Unknown 以外) の id が空・重複していたら "<shader 短名>#n" を振って一意にする。
// LoadFxStack が呼ぶ。UI がエントリを足した後にも使える
void EnsureUniqueFxStackIds(FxStackAsset& asset);

// *.fxstack.json を読み込む。ok=false のとき errorMsg に理由を書く (null 可)
bool LoadFxStack(const std::wstring& path, FxStackAsset& out, std::string* errorMsg = nullptr);

// *.fxstack.json へ書き出す。ok=false のとき errorMsg に理由を書く (null 可)
bool SaveFxStack(const std::wstring& path, const FxStackAsset& asset, std::string* errorMsg = nullptr);

// 文書と JSON 文字列の相互変換 (ファイルに書く / 読むのと同じ形式)。エディタの Undo が文書を丸ごと持つのに使う。
// FxStackFromJsonText は LoadFxStack と同じ検証・id の振り直しをする
std::string FxStackToJsonText(const FxStackAsset& asset);
bool FxStackFromJsonText(const std::string& text, FxStackAsset& out, std::string* errorMsg = nullptr);

// 2 つの行が保存形式の値として同じか (valid は読み込みの結果なので見ない)
bool FxStackEntryEquals(const FxStackEntry& a, const FxStackEntry& b);

// FxStackEntry.insertion と JSON 文字列の相互変換
const char*        InsertionToString(PostInsertionPoint ip);
const char*        SurfaceScopeToString(SurfaceScope scope); // Unknown は "all"
PostInsertionPoint InsertionFromString(const std::string& s); // 未知は BeforeTonemap

} // namespace mye
