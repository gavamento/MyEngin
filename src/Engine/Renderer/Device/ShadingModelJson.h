//====================================================================================
//                          ShadingModelJson.h
//  MyEngine/ 秋田蓮音                                                      12/03/2026
//                                          .mat.json の shadingModel を読む唯一の規則
//====================================================================================
#pragma once

// ReflectionClassJson.h と同じ理由で切り出した小さなヘッダ (nlohmann を GpuResources.h に出さない)。
// include してよいのは .mat.json を読む 2 か所 (GpuResources.cpp / InspectorWindowAssets.cpp) だけ。
#include "nlohmann/json.hpp"

#include <cstdint>

namespace mye {

// "shadingModel" を読む。規則:
//   (1) キーが無ければ DefaultLit (0) を無言で返す — 既存の .mat.json は 1 枚も書いていない
//   (2) kShadingModelJsonNames のどれかと完全一致する文字列なら、その番号
//   (3) それ以外 (未知の名前・数値・その他の型) は DefaultLit + 警告 1 行。例外は投げない
int32_t ParseShadingModelJson(const nlohmann::json& root);

} // namespace mye
