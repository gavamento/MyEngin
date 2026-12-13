//====================================================================================
//                          SdfFontAtlas.cpp
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          フォントごとの SDF グリフアトラスの実装
//====================================================================================
#include "Engine/Renderer/Text/SdfFontAtlas.h"

#include <chrono>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"

#include "stb/stb_truetype.h"

namespace mye {

SdfFontAtlas::SdfFontAtlas() = default;
SdfFontAtlas::~SdfFontAtlas() = default;

bool SdfFontAtlas::Init(GraphicsDevice& device, const uint8_t* data, size_t size)
{
    Shutdown();
    if (data == nullptr || size < 12) {
        return false;
    }
    device_ = &device;
    auto info = std::make_unique<stbtt_fontinfo>();
    const int offset = stbtt_GetFontOffsetForIndex(data, 0); // ttc は先頭フォント
    if (offset < 0 || !stbtt_InitFont(info.get(), data, offset)) {
        return false;
    }
    int asc = 0, desc = 0, gap = 0;
    stbtt_GetFontVMetrics(info.get(), &asc, &desc, &gap);
    scale_ = stbtt_ScaleForPixelHeight(info.get(), static_cast<float>(kBakePx));
    ascentPx_ = static_cast<float>(asc) * scale_;
    lineHPx_ = static_cast<float>(asc - desc + gap) * scale_;
    if (lineHPx_ <= 0.0f) {
        return false;
    }
    info_ = std::move(info);
    if (!CreateTexture(kStartSize)) {
        info_.reset();
        return false;
    }
    packer_.Reset(size_, size_);
    ready_ = true;
    int unlimited = 1;
    EnsureText("?", unlimited); // 代用グリフを常備
    return true;
}

void SdfFontAtlas::Shutdown()
{
    tex_.Reset();
    srv_.Reset();
    pixels_.clear();
    entries_.clear();
    info_.reset();
    device_ = nullptr;
    size_ = 0;
    ready_ = false;
    warnedFull_ = false;
}

bool SdfFontAtlas::CreateTexture(int size)
{
    if (device_ == nullptr) {
        return false;
    }
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(size);
    td.Height = static_cast<UINT>(size);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT; // グリフ追加を UpdateSubresource で部分アップロード
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    std::vector<uint8_t> blank;
    if (pixels_.size() != static_cast<size_t>(size) * size) {
        blank.assign(static_cast<size_t>(size) * size, 0);
    }
    const std::vector<uint8_t>& init = blank.empty() ? pixels_ : blank;
    D3D11_SUBRESOURCE_DATA sd = {};
    sd.pSysMem = init.data();
    sd.SysMemPitch = static_cast<UINT>(size);
    Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device_->Device()->CreateTexture2D(&td, &sd, tex.GetAddressOf()))
        || FAILED(device_->Device()->CreateShaderResourceView(tex.Get(), nullptr, srv.GetAddressOf()))) {
        return false;
    }
    if (!blank.empty()) {
        pixels_ = std::move(blank);
    }
    tex_ = std::move(tex);
    srv_ = std::move(srv);
    size_ = size;
    return true;
}

bool SdfFontAtlas::Grow()
{
    const int next = size_ * 2;
    if (next > kMaxSize) {
        return false;
    }
    // 焼いた SDF は高いので焼き直さない。CPU ミラーを左上に写して、棚の位置 (画素座標) はそのまま使う
    std::vector<uint8_t> grown(static_cast<size_t>(next) * next, 0);
    for (int row = 0; row < size_; ++row) {
        std::copy(pixels_.begin() + static_cast<size_t>(row) * size_,
                  pixels_.begin() + static_cast<size_t>(row + 1) * size_,
                  grown.begin() + static_cast<size_t>(row) * next);
    }
    std::vector<uint8_t> old = std::move(pixels_);
    pixels_ = std::move(grown);
    const int oldSize = size_;
    if (!CreateTexture(next)) {
        pixels_ = std::move(old);
        size_ = oldSize;
        return false;
    }
    packer_.width = next;
    packer_.height = next;
    ++version_;
    MYE_LOG_INFO("[sdf] atlas grown to %dx%d (%zu glyphs)", next, next, entries_.size());
    return true;
}

void SdfFontAtlas::UploadRegion(int x, int y, int w, int h)
{
    if (!tex_ || device_ == nullptr || w <= 0 || h <= 0) {
        return;
    }
    D3D11_BOX box = {};
    box.left = static_cast<UINT>(x);
    box.top = static_cast<UINT>(y);
    box.front = 0;
    box.right = static_cast<UINT>(x + w);
    box.bottom = static_cast<UINT>(y + h);
    box.back = 1;
    device_->Context()->UpdateSubresource(tex_.Get(), 0, &box,
                                          &pixels_[static_cast<size_t>(y) * size_ + x],
                                          static_cast<UINT>(size_), 0);
}

bool SdfFontAtlas::Bake(uint32_t cp)
{
    Entry entry;
    // BMP 外・サロゲート・フォントに無い文字は '?' で描く (導出送り幅の規則と同じ。焼きのコストは無い)
    const bool inBmp = cp <= 0xFFFF && !(cp >= 0xD800 && cp <= 0xDFFF);
    const int gi = inBmp ? stbtt_FindGlyphIndex(info_.get(), static_cast<int>(cp)) : 0;
    if (gi == 0) {
        entry.substitute = true;
        entries_[cp] = entry;
        return false;
    }
    const auto t0 = std::chrono::steady_clock::now();
    int w = 0, h = 0, xo = 0, yo = 0;
    unsigned char* sdf = stbtt_GetGlyphSDF(info_.get(), scale_, gi, kSpreadPx,
                                           static_cast<unsigned char>(kOnEdge),
                                           static_cast<float>(kOnEdge) / static_cast<float>(kSpreadPx),
                                           &w, &h, &xo, &yo);
    bakeSeconds_ += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    ++bakedCount_;
    if (sdf == nullptr || w <= 0 || h <= 0) {
        entries_[cp] = entry; // 空白など。送り幅だけで描かない
        if (sdf != nullptr) {
            stbtt_FreeSDF(sdf, nullptr);
        }
        return true;
    }
    int px = 0, py = 0;
    while (!packer_.Alloc(w, h, px, py)) {
        if (!Grow()) {
            if (!warnedFull_) {
                warnedFull_ = true;
                MYE_LOG_WARN("[sdf] atlas full at %dx%d - further glyphs draw as '?'", size_, size_);
            }
            entry.substitute = true;
            entries_[cp] = entry;
            stbtt_FreeSDF(sdf, nullptr);
            return true;
        }
    }
    for (int row = 0; row < h; ++row) {
        std::copy(sdf + static_cast<size_t>(row) * w, sdf + static_cast<size_t>(row + 1) * w,
                  pixels_.begin() + static_cast<size_t>(py + row) * size_ + px);
    }
    stbtt_FreeSDF(sdf, nullptr);
    UploadRegion(px, py, w, h);
    entry.glyph.x = px;
    entry.glyph.y = py;
    entry.glyph.w = w;
    entry.glyph.h = h;
    entry.glyph.xoff = static_cast<float>(xo);
    entry.glyph.yoff = static_cast<float>(yo);
    entries_[cp] = entry;
    return true;
}

void SdfFontAtlas::EnsureText(const char* utf8, int& budget)
{
    if (!ready_ || utf8 == nullptr) {
        return;
    }
    const char* p = utf8;
    for (;;) {
        const uint32_t cp = fontgeom::Utf8Next(p);
        if (cp == 0) {
            return;
        }
        if (cp < 0x20 || entries_.count(cp) != 0) {
            continue;
        }
        if (budget <= 0) {
            return; // 残りは次のフレーム
        }
        if (Bake(cp)) {
            --budget; // 予算は SDF を実際に焼いた字だけ (フォントに無い文字は焼かない)
        }
    }
}

const SdfGlyphInfo* SdfFontAtlas::Find(uint32_t cp) const
{
    auto it = entries_.find(cp);
    if (it == entries_.end()) {
        return nullptr;
    }
    if (it->second.substitute) {
        it = entries_.find(static_cast<uint32_t>('?'));
        if (it == entries_.end() || it->second.substitute) {
            return nullptr;
        }
    }
    return &it->second.glyph;
}

} // namespace mye
