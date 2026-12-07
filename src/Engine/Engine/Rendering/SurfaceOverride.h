//====================================================================================
//                          SurfaceOverride.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          表面の上書き (fxstack の surface エントリ) の解決と派生マテリアルの鍵
//====================================================================================
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/PostFx/FxStackAsset.h"

namespace mye {

// 表面の上書きをスキンメッシュへ掛けられるか。スキン版のサーフェスエントリ (MyEngineSurfaceEntries.hlsli の
// *Skinned、M109 sub-10) で描けるので true。false に戻すとスキンは上書きの対象外 (件数だけ skinExcluded に出る)
inline constexpr bool kSkinSurfaceOverrideEnabled = true;

// 上書きの対象かを決めるときのアイテムの情報 (収集の直列ステージで 1 個ずつ作る)
struct SurfaceOverrideItem
{
    uint64_t tagMask    = 0;     // TagComponent の実効マスク (自分 + 祖先の OR)
    uint8_t  groupMask  = 0;     // RenderGroup の実効マスク (bit i = グループ i+1、RenderGroups::EffectiveMask)
    bool     skinned    = false; // SkinnedMeshComponent を持つ
    bool     customSurface = false; // 元のマテリアルが自作サーフェス (*.surface)
};

// 解決の結果
struct SurfaceOverrideResolution
{
    int  entry          = -1;    // 勝った surface エントリの passes 内の番号。-1 = 上書きなし
    bool skinExcluded   = false; // 範囲に合う上書きがあったがスキンのため外した (勝者なしのときの件数用)
    bool customExcluded = false; // 範囲に合う上書きがあったが自作サーフェスのため外した
};

// passes (fxstack の並び順 = 後勝ちの優先順) からアイテムに効く上書きを 1 つ選ぶ純関数。
// surface かつ enabled かつ valid の行だけが候補で、範囲 (全体 / タグ / グループ) に合い、
// 除外 (スキンを描けない / 自作サーフェスで includeCustomSurface が false) に当たらない最後の行が勝つ。
// skinSurfaceSupported = スキンのサーフェスを描けるか (呼び出し側は kSkinSurfaceOverrideEnabled を渡す)
SurfaceOverrideResolution ResolveSurfaceOverride(std::span<const FxStackEntry> passes,
                                                 const SurfaceOverrideItem& item, bool skinSurfaceSupported);

// 範囲に tagMask / groupMask が合うか (除外は見ない)。entry は surface の行
bool SurfaceOverrideScopeMatches(const FxStackEntry& entry, uint64_t tagMask, uint8_t groupMask);

// 派生マテリアルの鍵: (ビュー, fxstack の識別, エントリ id の指紋, 元マテリアル ID)。
// 文字列とバイト列だけから作るので、実行ごと・並びごとに変わらない (ポインタやハッシュコンテナの順序は使わない)
uint64_t DerivedSurfaceKey(uint32_t viewKey, uint64_t docIdentity, uint64_t entryIdHash, AssetID baseMaterial);

// surface の行から Renderer 層へ渡す中身を作る
SurfaceOverrideParams MakeSurfaceOverrideParams(const FxStackEntry& entry, const std::wstring& assetsRoot);

// 1 回の描画で表面の上書きがしたこと (Look 窓の「対象数」の元。描画専用で sim に入らない)
struct SurfaceOverrideStats
{
    int activeEntries   = 0; // この描画で有効だった surface の行数
    int overridden      = 0; // 派生マテリアルへ差し替えたアイテム数
    int skinExcluded    = 0; // 範囲に合ったがスキンのため外した数
    int customExcluded  = 0; // 範囲に合ったが自作サーフェスのため外した数
    int derivedTotal    = 0; // 描画後に MaterialLibrary が持っている派生マテリアルの総数
    uint64_t renderSerial = 0; // このビューで上書きを掛けた描画の通番 (進まなければそのビューは描かれていない。0 = 未描画)
    // 行ごとの内訳 (fxstack の passes と同じ添字。surface 以外の行は 0)。ルック窓の「42 個 (うちスキン 3)」の元
    std::vector<int> entryOverridden; // その行が勝って差し替えた物の数
    std::vector<int> entrySkinned;    // うちスキンメッシュ
};

} // namespace mye
