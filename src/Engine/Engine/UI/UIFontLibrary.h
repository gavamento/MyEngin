//====================================================================================
//                          UIFontLibrary.h
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          フォントアセットの読み込みと導出送り幅（sim と描画が共有）
//====================================================================================
#pragma once
// フォントアセット (.ttf / .ttc) を 1 回だけ読んで保持する表 (M111g)。sim (uitext::Measure) と描画
// (SDF アトラス) が同じ FontFace を引くので、送り幅の出どころが 1 つになる。D3D 非依存。
//
// 導出送り幅 (spec D13): コードポイントごとに ceil(advance × 1000 / (ascent - descent + lineGap))。
// フォント単位の整数だけなので機種に依らず同じ値になり、cook (UIFontMetricsCook.cpp) の表と同じ式。
// フォントに無い文字 (と BMP 外・制御文字) は '?' の値、'?' も無ければ kFixedAdvance。
//
// ★メインスレッド専用 (導出値のメモを可変で持つ)。読んだバイト列は寿命の間変えない:
//   ファイルを差し替えても次の起動まで反映されない (描画のアトラスも同じバイト列を使うため)。
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"

struct stbtt_fontinfo;

namespace mye {
namespace uitext {

class FontFace {
public:
    FontFace();
    ~FontFace();
    FontFace(const FontFace&) = delete;
    FontFace& operator=(const FontFace&) = delete;

    // バイト列を所有して開く。TTC は先頭フォント。CFF ベースの .otf と壊れたファイルは false
    bool LoadOwned(std::vector<uint8_t> bytes);
    // 外部のバイト列を借りて開く (既定フォントの FontAtlas が持つ分。寿命は呼び出し側)
    bool LoadBorrowed(const uint8_t* data, size_t size);

    // 開く前の状態へ戻す (読んだバイト列も手放す)
    void Reset();

    bool Ready() const { return info_ != nullptr; }
    const uint8_t* Data() const { return data_; }
    size_t Size() const { return size_; }
    const stbtt_fontinfo& Info() const { return *info_; }

    // フォントがその文字のグリフを持つか (BMP 外・制御文字は持たない扱い = cook の対象外)
    bool HasGlyph(uint32_t cp) const;

    // 行高 1000 分率の導出送り幅 (上記の式。無い文字は '?'、それも無ければ kFixedAdvance)
    uint16_t Advance(uint32_t cp) const;

private:
    bool Open();

    std::vector<uint8_t> owned_;
    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    std::unique_ptr<stbtt_fontinfo> info_;
    int64_t lineUnits_ = 0; // ascent - descent + lineGap (フォント単位)
    // BMP の導出値のメモ。kUnset = 未計算。走査しないので順序は結果に影響しない
    mutable std::vector<uint16_t> memo_;
};

// フォントアセットの表。AssetID (= .meta の GUID) → FontFace。
// 読めなかった id も覚えて、WARN を 1 回だけ出す (呼び出し側は null を既定フォントへ倒す)
class FontLibrary {
public:
    // id のフォント。0 / 解決できない / 読めない は nullptr
    const FontFace* Get(AssetID id);
    // 表を空にする (セルフテスト用。FontFace の参照は無効になる)
    void Clear();

private:
    struct Slot {
        std::unique_ptr<FontFace> face; // null = 読めなかった (再試行しない)
    };
    std::unordered_map<uint64_t, Slot> slots_; // 引くだけ (走査しない)
};

FontLibrary& Fonts();

// ---- ネット fingerprint (NetIdentity.fontMetricsHash) ----

// assetsRoot 以下の全 .ttf / .ttc を「assetsRoot からの正規化パス (小文字・/ 区切り) の昇順」に並べ、
// (パス, バイト列) を畳んだ FNV。フォントアセットが 1 つも無ければ 0。
// バイト列を畳むので、1 バイト違えば値が変わる (描画・導出送り幅が変わるため)
uint64_t ComputeFontAssetsHash(const std::wstring& assetsRoot);

// 起動時に 1 回だけ書く静的な値 (SetActiveFontMetrics と同じ規約。途中で差し替えない)
void SetActiveFontAssetsHash(uint64_t hash);
uint64_t ActiveFontAssetsHash();

// 入口照合に使う値。フォントアセットが無ければ ActiveFontMetrics().Hash() そのもの (今と同値)
uint64_t NetFontFingerprint();

} // namespace uitext
} // namespace mye
