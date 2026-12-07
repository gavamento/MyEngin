//====================================================================================
//                          LookLibraryStandard.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          標準シェーダー (表面 9 本・ポスト 12 本) の項目の登録表
//====================================================================================
#include "Editor/Windows/Look/LookLibrary.h"

namespace mye {

namespace {

void AddSurface(LookLibrary& library, const char* shortName, StrId name, StrId description, LookCategory category,
                bool forceTransparent = false, float boundsPadding = 0.0f, const char* amplitudeProperty = nullptr,
                float paddingPerAmplitude = 0.0f)
{
    LookLibraryItem item;
    item.shortName = shortName;
    item.kind = LookItemKind::Surface;
    item.displayName = name;
    item.description = description;
    item.category = category;
    item.defaultForceTransparent = forceTransparent;
    item.defaultBoundsPadding = boundsPadding;
    item.paddingAmplitudeProperty = amplitudeProperty;
    item.paddingPerAmplitude = paddingPerAmplitude;
    library.Add(std::move(item));
}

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
    AddSurface(library, "StdToon", StrId::Look_StdToon, StrId::Look_StdToonDesc, LookCategory::Stylize);
    AddSurface(library, "StdRim", StrId::Look_StdRim, StrId::Look_StdRimDesc, LookCategory::Light);
    AddSurface(library, "StdDissolve", StrId::Look_StdDissolve, StrId::Look_StdDissolveDesc, LookCategory::Motion);
    AddSurface(library, "StdUvScroll", StrId::Look_StdUvScroll, StrId::Look_StdUvScrollDesc, LookCategory::Motion);
    AddSurface(library, "StdPulse", StrId::Look_StdPulse, StrId::Look_StdPulseDesc, LookCategory::Light);
    // 揺れの最大変位は振幅の約 1.54 倍 (3 方向の波の合成)。余白は 1.6 倍を目安にし、既定の振幅 0.06 m に対して 0.1 m
    AddSurface(library, "StdWobble", StrId::Look_StdWobble, StrId::Look_StdWobbleDesc, LookCategory::Motion,
               /*forceTransparent=*/false, /*boundsPadding=*/0.1f, "_Amplitude", 1.6f);
    AddSurface(library, "StdTriplanar", StrId::Look_StdTriplanar, StrId::Look_StdTriplanarDesc, LookCategory::Stylize);
    AddSurface(library, "StdMatcap", StrId::Look_StdMatcap, StrId::Look_StdMatcapDesc, LookCategory::Stylize);
    AddSurface(library, "StdHologram", StrId::Look_StdHologram, StrId::Look_StdHologramDesc, LookCategory::Light,
               /*forceTransparent=*/true);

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
