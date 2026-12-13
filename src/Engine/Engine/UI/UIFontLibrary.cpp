//====================================================================================
//                          UIFontLibrary.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          フォントアセットの読み込みと導出送り幅の実装
//====================================================================================
#include "Engine/Engine/UI/UIFontLibrary.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "Engine/Core/Asset/AssetGuidResolver.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Util/Hash.h"
#include "Engine/Engine/UI/UITextMetrics.h"
#include "Engine/Platform/PathUtil.h"

#include "stb/stb_truetype.h"

namespace mye {
namespace uitext {
namespace {

constexpr uint16_t kUnset = 0xFFFF; // memo_ の未計算 (kAdvanceMax は 0xFFFE)

// ネットの照合値の種。形式が変わったら文字列ごと変える
constexpr const char* kFontAssetsDomain = "mye.uitext.fontassets.v1";

uint64_t g_activeFontAssetsHash = 0;

// 小文字・/ 区切りの assetsRoot 相対パス (機械に依らない)
std::string RelativeKey(const std::filesystem::path& file, const std::filesystem::path& root)
{
    std::error_code ec;
    std::filesystem::path rel = std::filesystem::relative(file, root, ec);
    std::string s = WideToUtf8(ec ? file.wstring() : rel.wstring());
    for (char& c : s) {
        if (c == '\\') {
            c = '/';
        } else if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return s;
}

bool IsFontFile(const std::filesystem::path& p)
{
    std::string ext = WideToUtf8(p.extension().wstring());
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == ".ttf" || ext == ".ttc";
}

} // namespace

FontFace::FontFace() = default;
FontFace::~FontFace() = default;

void FontFace::Reset()
{
    info_.reset();
    memo_.clear();
    owned_.clear();
    data_ = nullptr;
    size_ = 0;
    lineUnits_ = 0;
}

bool FontFace::LoadOwned(std::vector<uint8_t> bytes)
{
    owned_ = std::move(bytes);
    data_ = owned_.data();
    size_ = owned_.size();
    return Open();
}

bool FontFace::LoadBorrowed(const uint8_t* data, size_t size)
{
    owned_.clear();
    data_ = data;
    size_ = size;
    return Open();
}

bool FontFace::Open()
{
    info_.reset();
    memo_.clear();
    if (data_ == nullptr || size_ < 12) {
        return false;
    }
    auto info = std::make_unique<stbtt_fontinfo>();
    // ttc は先頭フォント (FontAtlas::InitTtf / cook と同じ)
    const int offset = stbtt_GetFontOffsetForIndex(data_, 0);
    if (offset < 0 || !stbtt_InitFont(info.get(), data_, offset)) {
        return false;
    }
    int asc = 0, desc = 0, gap = 0;
    stbtt_GetFontVMetrics(info.get(), &asc, &desc, &gap);
    const int64_t lineUnits = static_cast<int64_t>(asc) - desc + gap;
    if (lineUnits <= 0) {
        return false;
    }
    lineUnits_ = lineUnits;
    info_ = std::move(info);
    return true;
}

bool FontFace::HasGlyph(uint32_t cp) const
{
    if (!info_ || cp < 0x20 || cp > kMaxCodepoint || (cp >= 0xD800 && cp <= 0xDFFF)) {
        return false;
    }
    return stbtt_FindGlyphIndex(info_.get(), static_cast<int>(cp)) != 0;
}

uint16_t FontFace::Advance(uint32_t cp) const
{
    if (!info_) {
        return kFixedAdvance;
    }
    if (cp > kMaxCodepoint) {
        cp = static_cast<uint32_t>('?'); // BMP 外は cook の表に載らない = '?' で測り '?' で描く
    }
    if (memo_.empty()) {
        memo_.assign(static_cast<size_t>(kMaxCodepoint) + 1, kUnset);
    }
    if (memo_[cp] != kUnset) {
        return memo_[cp];
    }
    uint16_t value = kFixedAdvance;
    if (HasGlyph(cp)) {
        int adv = 0, lsb = 0;
        stbtt_GetGlyphHMetrics(info_.get(), stbtt_FindGlyphIndex(info_.get(), static_cast<int>(cp)), &adv,
                               &lsb);
        // ★切り上げ (cook と同じ): 和が実グリフの和を下回らない = 箱に合わせた文字が折り返らない
        const int64_t a = std::max<int64_t>(adv, 0);
        const int64_t ratio = std::min<int64_t>((a * kAdvPerLine + lineUnits_ - 1) / lineUnits_, kAdvanceMax);
        value = static_cast<uint16_t>(ratio);
    } else if (cp != static_cast<uint32_t>('?')) {
        value = Advance(static_cast<uint32_t>('?')); // フォントに無い文字は '?' の値 ('?' も無ければ固定)
    }
    memo_[cp] = value;
    return value;
}

const FontFace* FontLibrary::Get(AssetID id)
{
    if (id.IsNull()) {
        return nullptr;
    }
    const auto it = slots_.find(id.value);
    if (it != slots_.end()) {
        return it->second.face.get();
    }
    Slot slot;
    const std::wstring path = assetguid::ResolvePath(id.value);
    std::vector<uint8_t> bytes;
    if (!path.empty()) {
        std::ifstream f(std::filesystem::path(path), std::ios::binary);
        if (f) {
            bytes.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        }
    }
    auto face = std::make_unique<FontFace>();
    if (!bytes.empty() && face->LoadOwned(std::move(bytes))) {
        slot.face = std::move(face);
    } else {
        MYE_LOG_WARN("[ui] font asset %llu could not be read (%s) - text that uses it falls back to the "
                     "default font (CFF-based .otf is not supported)",
                     static_cast<unsigned long long>(id.value),
                     path.empty() ? "the GUID does not resolve to a file" : WideToUtf8(path).c_str());
    }
    const FontFace* result = slot.face.get();
    slots_.emplace(id.value, std::move(slot));
    return result;
}

void FontLibrary::Clear()
{
    slots_.clear();
}

FontLibrary& Fonts()
{
    static FontLibrary library;
    return library;
}

uint64_t ComputeFontAssetsHash(const std::wstring& assetsRoot)
{
    struct Entry {
        std::string key;
        std::filesystem::path path;
    };
    std::vector<Entry> fonts;
    std::error_code ec;
    const std::filesystem::path root(assetsRoot);
    if (assetsRoot.empty() || !std::filesystem::is_directory(root, ec)) {
        return 0;
    }
    for (const auto& e : std::filesystem::recursive_directory_iterator(root, ec)) {
        if (!e.is_regular_file(ec) || !IsFontFile(e.path())) {
            continue;
        }
        fonts.push_back({ RelativeKey(e.path(), root), e.path() });
    }
    if (fonts.empty()) {
        return 0;
    }
    // 走査順はファイルシステム任せなので、正規化パスの昇順に整える (同じ並びは同じ値)
    std::sort(fonts.begin(), fonts.end(), [](const Entry& a, const Entry& b) { return a.key < b.key; });
    uint64_t h = HashStr(kFontAssetsDomain);
    for (const Entry& f : fonts) {
        std::ifstream in(f.path, std::ios::binary);
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        h = HashBytes(f.key.data(), f.key.size(), h);
        h = HashCombine(h, static_cast<uint64_t>(bytes.size())); // パス末尾と本体の境目
        h = HashBytes(bytes.data(), bytes.size(), h);
    }
    return h == 0 ? 1 : h; // 0 は「フォントアセット無し」の予約
}

void SetActiveFontAssetsHash(uint64_t hash)
{
    g_activeFontAssetsHash = hash;
}

uint64_t ActiveFontAssetsHash()
{
    return g_activeFontAssetsHash;
}

uint64_t NetFontFingerprint()
{
    const uint64_t table = ActiveFontMetrics().Hash();
    if (g_activeFontAssetsHash == 0) {
        return table; // フォントアセットが無いプロジェクトは今までと同じ値
    }
    return HashCombine(HashStr(kFontAssetsDomain, table), g_activeFontAssetsHash);
}

} // namespace uitext
} // namespace mye
