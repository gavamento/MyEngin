//====================================================================================
//                          TriangleSoup.h
//  MyEngine/ 秋田蓮音                                                      09/16/2026
//                                          OFF/OBJ の最小テキストリーダ (Deep-Modal ボクセル化の入力)
//====================================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <DirectXMath.h>

namespace mye {
namespace modal {

// ボクセライザに渡す最小限の三角形メッシュ (位置 + インデックスのみ)。
// 通るのは ModelNet 等の OFF / 手書き OBJ だけ (FBX / glTF は既存ローダの Mesh をそのまま使う)
struct TriangleSoup {
    std::vector<DirectX::XMFLOAT3> positions;
    std::vector<uint32_t> indices; // 3 の倍数、CCW/CW は問わない (TriBoxOverlap は向きを見ない)
};

// OFF (Object File Format) をテキストから読む。"OFF8 12 0" のようにヘッダと数字がくっついた形
// (ModelNet のクセ) も受理する。3 頂点でない面はファン三角形分割。面の後ろの追加トークンは前提としない
bool LoadOffText(const std::string& text, TriangleSoup& out, std::string* error = nullptr);

// OBJ の "v" と "f" だけを読む最小リーダ (他は無視)。面の頂点参照 ("i" / "i/j" / "i/j/k") は
// 先頭成分だけを使う。負インデックス (相対参照) を許容する。4 頂点以上の面はファン三角形分割
bool LoadObjText(const std::string& text, TriangleSoup& out, std::string* error = nullptr);

} // namespace modal
} // namespace mye
