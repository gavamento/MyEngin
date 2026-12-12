//====================================================================================
//                          SdfFontAtlas.h
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          フォントごとの SDF グリフアトラス（R8、オンデマンド焼き）
//====================================================================================
#pragma once
// UITextStyle の文字を描く SDF (符号付き距離場) のグリフキャッシュ (M111g)。フォント 1 本につき 1 つ。
// stbtt_GetGlyphSDF で CPU 焼きし、R8_UNORM のアトラス (1024² から倍々で最大 4096²) へ載せる。
// 画面上でどれだけ拡大縮小してもシェーダ (ui_sdf.hlsl) が縁をスクリーン空間微分で滑らかにする。
//
// ★SDF 焼きは重い (漢字 1 字で数 ms)。EnsureText は呼び出し側が渡す budget の字数だけ焼いて残りを次の
//   フレームへ送る (残りは Find が nullptr = まだ描かない)。字数で区切るので結果は時間に依らない。
// ★フォントのバイト列は呼び出し側が持つ (FontFace / FontAtlas)。このクラスの寿命より長く生きること。
// ★フォントに無い文字・BMP 外・満杯 (4096² で入らない) は '?' のグリフで描く (WARN は満杯のとき 1 回)。
// 描画専用 (sim には触れない)。メインスレッド専用。
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include "Engine/Renderer/Text/FontGeometry.h"

struct stbtt_fontinfo;

namespace mye {

class GraphicsDevice;

// 焼いたグリフ 1 個。座標は焼き px (kBakePx 基準)
struct SdfGlyphInfo {
    int x = 0, y = 0, w = 0, h = 0; // アトラス上の画素矩形 (w == 0: 空グリフ = 描かない)
    float xoff = 0.0f, yoff = 0.0f; // ベースライン原点 → ビットマップ左上 (y は上が負)
};

class SdfFontAtlas {
public:
    // 焼きの大きさ (行高 ascent - descent を kBakePx に) と SDF の広がり (縁から kSpreadPx で 0 / 255 に飽和)。
    // 48 / 6 は画質と焼き時間の釣り合い (縁取り幅は kSpreadPx × 倍率まで)
    static constexpr int kBakePx = 48;
    static constexpr int kSpreadPx = 6;
    static constexpr int kStartSize = 1024;
    static constexpr int kMaxSize = 4096;
    // シェーダの縁の値 (128/255)。stb の onedge_value と揃える
    static constexpr int kOnEdge = 128;
    // 距離場 (0..1 に正規化した値) の単位: 縁の値と、焼き px 1 つぶんの値の変化 (stb の pixel_dist_scale = kOnEdge / kSpreadPx)
    static constexpr float kEdgeValue = static_cast<float>(kOnEdge) / 255.0f;
    static constexpr float kValuePerPx = (static_cast<float>(kOnEdge) / static_cast<float>(kSpreadPx)) / 255.0f;

    SdfFontAtlas();
    ~SdfFontAtlas();
    SdfFontAtlas(const SdfFontAtlas&) = delete;
    SdfFontAtlas& operator=(const SdfFontAtlas&) = delete;

    // data は TTF / TTC の全バイト (先頭フォント)。'?' を先に焼く。失敗 (壊れた / GPU) は false
    bool Init(GraphicsDevice& device, const uint8_t* data, size_t size);
    void Shutdown();
    bool IsReady() const { return ready_; }

    // text の未焼成の文字を焼く。budget を使った分だけ減らす (0 以下なら焼かない)
    void EnsureText(const char* utf8, int& budget);

    // cp を描くグリフ。未焼成 → nullptr (まだ描かない)。フォントに無い / 満杯 → '?' のグリフ
    const SdfGlyphInfo* Find(uint32_t cp) const;

    ID3D11ShaderResourceView* SRV() const { return srv_.Get(); }
    int Size() const { return size_; }
    // アトラスを作り直した世代 (UV の計算に使う Size() が変わる)
    uint32_t Version() const { return version_; }

    // ---- 計測 (焼き px 基準) ----
    float AscentPx() const { return ascentPx_; }
    float LineHPx() const { return lineHPx_; }
    // fontScale → 焼き px から最終 px への倍率 (fontScale = 1 で行高 10 px。旧 FontAtlas::GlyphScale と同じ式)
    float GlyphScale(float fontScale) const { return 10.0f * fontScale / lineHPx_; }

    // 焼いた字数と焼きに使った時間 (計測用。描画結果には使わない)
    uint32_t BakedCount() const { return bakedCount_; }
    double BakeSeconds() const { return bakeSeconds_; }

private:
    struct Entry {
        SdfGlyphInfo glyph;
        bool substitute = false; // true = '?' のグリフで描く
    };

    bool CreateTexture(int size);
    bool Grow();
    // 1 文字を載せる。SDF を実際に焼いたら true (フォントに無い文字の代用登録だけなら false)
    bool Bake(uint32_t cp);
    void UploadRegion(int x, int y, int w, int h);

    bool ready_ = false;
    GraphicsDevice* device_ = nullptr;
    std::unique_ptr<stbtt_fontinfo> info_;
    float scale_ = 0.0f;
    float ascentPx_ = 0.0f;
    float lineHPx_ = 1.0f;

    std::vector<uint8_t> pixels_; // R8 の CPU ミラー (成長時にそのまま写す)
    int size_ = 0;
    fontgeom::FontShelfPacker packer_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> tex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv_;
    std::unordered_map<uint32_t, Entry> entries_; // 引くだけ (走査しない)
    uint32_t version_ = 0;
    bool warnedFull_ = false;
    uint32_t bakedCount_ = 0;
    double bakeSeconds_ = 0.0;
};

} // namespace mye
