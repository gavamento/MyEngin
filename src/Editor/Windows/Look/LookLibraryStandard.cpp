//====================================================================================
//                          LookLibraryStandard.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          標準シェーダーの項目の登録表 (中身のシェーダーは別サブで足す)
//====================================================================================
#include "Editor/Windows/Look/LookLibrary.h"

namespace mye {

// 標準の表面 9 本・ポスト 12 本の項目をここへ足す (シェーダー本体は assets\shaders の Std*.surface.hlsl / Std*.post.hlsl)。
// 項目の表示名と説明は LocalizationTable.inl の StrId
void RegisterStandardLookItems(LookLibrary& library)
{
    (void)library;
}

} // namespace mye
