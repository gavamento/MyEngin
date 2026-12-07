//====================================================================================
//                          LookLibraryStandard.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          標準シェーダーの項目の登録表 (中身のシェーダーは別サブで足す)
//====================================================================================
#include "Editor/Windows/Look/LookLibrary.h"

namespace mye {

namespace {

void AddPost(LookLibrary& library, const char* shortName, StrId name, StrId description, LookCategory category,
             PostInsertionPoint insertion)
{
    LookLibraryItem item;
    item.shortName = shortName;
    item.kind = LookItemKind::Post;
    item.displayName = name;
    item.description = description;
    item.category = category;
    item.defaultInsertion = insertion;
    library.Add(std::move(item));
}

} // namespace

// 標準の表面 9 本・ポスト 12 本の項目 (シェーダー本体は assets\shaders の Std*.surface.hlsl / Std*.post.hlsl)。
// 項目の表示名と説明は LocalizationTable.inl の StrId。ポストの既定の挿入点は、色空間の前提
// (LDR の効果はトーンマップ後、HDR リニア前提の効果はトーンマップ前) に合わせる
void RegisterStandardLookItems(LookLibrary& library)
{
    AddPost(library, "StdPixelate", StrId::Look_StdPixelate, StrId::Look_StdPixelateDesc, LookCategory::Stylize, PostInsertionPoint::AfterTonemap);
    AddPost(library, "StdPosterize", StrId::Look_StdPosterize, StrId::Look_StdPosterizeDesc, LookCategory::Color, PostInsertionPoint::AfterTonemap);
    AddPost(library, "StdDither", StrId::Look_StdDither, StrId::Look_StdDitherDesc, LookCategory::Stylize, PostInsertionPoint::AfterTonemap);
    AddPost(library, "StdGrayscale", StrId::Look_StdGrayscale, StrId::Look_StdGrayscaleDesc, LookCategory::Color, PostInsertionPoint::AfterTonemap);
    AddPost(library, "StdOutline", StrId::Look_StdOutline, StrId::Look_StdOutlineDesc, LookCategory::Stylize, PostInsertionPoint::AfterTonemap);
    AddPost(library, "StdSharpen", StrId::Look_StdSharpen, StrId::Look_StdSharpenDesc, LookCategory::Lens, PostInsertionPoint::AfterTonemap);
    AddPost(library, "StdHalftone", StrId::Look_StdHalftone, StrId::Look_StdHalftoneDesc, LookCategory::Stylize, PostInsertionPoint::AfterTonemap);
    AddPost(library, "StdKuwahara", StrId::Look_StdKuwahara, StrId::Look_StdKuwaharaDesc, LookCategory::Stylize, PostInsertionPoint::AfterTonemap);
    AddPost(library, "StdLensDistortion", StrId::Look_StdLensDistortion, StrId::Look_StdLensDistortionDesc, LookCategory::Lens, PostInsertionPoint::BeforeTonemap);
    AddPost(library, "StdRadialBlur", StrId::Look_StdRadialBlur, StrId::Look_StdRadialBlurDesc, LookCategory::Lens, PostInsertionPoint::BeforeTonemap);
    AddPost(library, "StdHueShift", StrId::Look_StdHueShift, StrId::Look_StdHueShiftDesc, LookCategory::Color, PostInsertionPoint::AfterTonemap);
    AddPost(library, "StdFilmGrain", StrId::Look_StdFilmGrain, StrId::Look_StdFilmGrainDesc, LookCategory::Lens, PostInsertionPoint::AfterTonemap);
}

} // namespace mye
