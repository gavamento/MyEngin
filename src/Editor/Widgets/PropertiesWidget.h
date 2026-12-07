//====================================================================================
//                          PropertiesWidget.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          Properties DSL のスキーマ駆動ウィジェット (Inspector とルック窓が共有)
//====================================================================================
#pragma once
#include <functional>
#include <string>
#include <unordered_map>

#include "Engine/Renderer/Shader/ProjectShaderProperties.h"

namespace mye {

struct EngineContext;

// シェーダ名の Properties スキーマを取る (ShaderManager::FetchPropertySchema 経由、ファイル更新時刻で無効化するキャッシュ付き)。
// シェーダ未選択 / ShaderManager 未設定は空スキーマ。fxstack・マテリアル・ルック窓が共通で使う
const PropertyParseResult& GetOrFetchPropertySchema(EngineContext& ctx, const std::string& shaderName,
                                                    PropertySchemaCache& cache);

// スキーマに沿ったウィジェット一式を描画し、変更を values へ書き戻す。戻り値 = このフレームに values が変わったか。
// texAssetEncode: Tex2D でアセットを選んだときに values へ書く文字列を作る
// (fxstack は 16 進 GUID 文字列、マテリアルは 10 進 GUID 文字列。規約が違うので呼び出し側が注入する)。
// baseline が非 null なら、その値と違うプロパティの行の左端に色の印を付ける (ルック窓の「試しで変わった値」)
bool DrawPropertiesEditor(EngineContext& ctx, const PropertyParseResult& schema,
                          std::unordered_map<std::string, PropValue>& values, const char* idScope,
                          const std::function<std::string(uint64_t)>& texAssetEncode,
                          const std::unordered_map<std::string, PropValue>* baseline = nullptr);

} // namespace mye
