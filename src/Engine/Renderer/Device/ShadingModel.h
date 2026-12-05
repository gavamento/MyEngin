//====================================================================================
//                          ShadingModel.h
//  MyEngine/ 秋田蓮音                                                      12/03/2026
//                                  マテリアルのシェーディングモデル (BRDF の種類)
//====================================================================================
#pragma once

#include <cstdint>

namespace mye {

// マテリアル 1 枚が使う BRDF の種類。値は .mat.json / cooked キャッシュ / GPU へそのまま流れるので
// **既存の番号を並べ替えない・再利用しない** (足すときは末尾へ)。
// HLSL 側の正本ミラーは common.hlsli の MYE_SHADING_* (tools\check_rules.ps1 規則 9 が照合する)。
//
// Deferred は G-Buffer (position.w) に番号を詰めて光パスで分岐する。G-Buffer に入らない追加パラメータを
// 要るモデル、または光パスに持ち込むと全画素のコストが増えるモデルは「Forward 専用」とし、
// Deferred でも GBuffer に描かず光パス後の Forward 段 (DeferredPath::RenderForwardOnlyOpaque) で描く。
enum class ShadingModel : int32_t {
    DefaultLit = 0, // Cook-Torrance GGX (従来の唯一のモデル。既存マテリアルはすべてこれ)
    Subsurface = 1, // ラップ拡散 + 背面透過 (葉・肌・蝋などの簡易散乱)
    ClearCoat = 2,  // GGX の下地 + 固定の薄いクリア層 (車の塗装・ニス)
    Unlit = 3,      // ライティングなし (baseColor をそのまま出す。発光・フォグは掛かる)
    Cloth = 4,      // Charlie シーン (布)。Forward 専用
};

inline constexpr int32_t kShadingModelCount = 5;
// この番号以上は Forward 専用 (Deferred でも G-Buffer に書かない)
// (数値リテラルで書くのは check_rules.ps1 規則 9 が HLSL の MYE_SHADING_FIRST_FORWARD_ONLY と照合するため)
inline constexpr int32_t kFirstForwardOnlyShadingModel = 4;
static_assert(kFirstForwardOnlyShadingModel == static_cast<int32_t>(ShadingModel::Cloth));

inline bool IsForwardOnlyShadingModel(int32_t model)
{
    return model >= kFirstForwardOnlyShadingModel && model < kShadingModelCount;
}

// .mat.json の文字列表記 (添字 = 番号)。Inspector の保存とパースが同じ表を使う
inline constexpr const char* kShadingModelJsonNames[kShadingModelCount] = {
    "defaultLit", "subsurface", "clearCoat", "unlit", "cloth",
};

} // namespace mye
