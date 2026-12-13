//====================================================================================
//                          UITextShape.h
//  MyEngine/ 秋田蓮音                                                      12/13/2026
//                                          sim の計測と描画が共有する 1 本の組版関数
//====================================================================================
#pragma once
// UITextStyle を持つ要素の組版 (M111g)。**sim (Layout Group の preferred) と描画 (UIRenderer の SDF 経路) が
// 同じ Shape() を同じ送り幅で呼ぶ**ので、箱と文字がずれない (spec D14)。D3D 非依存・scalar・整数の送り幅。
//
// 改行規則は uitext::Measure / textlayout::LayoutText と同じ: '\n' で常に改行 / wrap && 幅 > 0 なら幅を
// 超える文字の直前で折る (行頭の 1 文字は必ず置く) / 制御文字 (<0x20) は幅 0 / 末尾の空行は数えない。
// ★送り幅は整数 (行高 1000 分率 × 倍率 1000 分率) を行ごとに足してから、1 回だけ float へ落とす。
//   加算順に依らず Debug / Release / CI で同じビットになる。超越関数は使わない。
// ★単位はキャンバス単位 (行高 = kLineH × fontScale)。描画は結果を実 px へ一様に拡大するだけで、
//   折返しの判定をやり直さない (sim と同じ数値の上で折る)。
#include <cstdint>
#include <string>
#include <vector>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Engine/UI/UIFontLibrary.h"
#include "Engine/Engine/UI/UITextMetrics.h"

namespace mye {
namespace uitext {

// 送り幅の出どころ。table と face のどちらも無ければ固定メトリクス。
// 1 つの Shape() の間は同じ値を返す純粋な参照 (virtual を使わない)
struct AdvanceSource {
    const FontMetrics* table = nullptr; // 既定フォントの cook 済みの表 (空でも可)
    const FontFace* face = nullptr;     // フォントアセット / 実フォントからの導出

    uint16_t Advance(uint32_t cp) const
    {
        if (face != nullptr) {
            return face->Advance(cp);
        }
        return table != nullptr ? table->AdvanceOf(cp) : kFixedAdvance;
    }

    // フォントがその文字を持つか。表も face も無い (内蔵 8x8 + 固定メトリクス) は持たない扱い (「…」の判定用)
    bool Has(uint32_t cp) const
    {
        if (face != nullptr) {
            return face->HasGlyph(cp);
        }
        return table != nullptr && table->Has(cp);
    }
};

// sim が使う出どころ: フォントアセットがあれば導出表、無ければ (または読めなければ) 既定フォントの表
AdvanceSource SimAdvanceSource(AssetID font);
// 描画が使う出どころ。defaultFace = 既定フォントの実体 (内蔵 8x8 のときは nullptr)。
// フォントアセットは sim と同じ。既定フォントは、表があれば表 (= sim と同じ)、無ければ実フォントからの導出
AdvanceSource RenderAdvanceSource(AssetID font, const FontFace* defaultFace);
// font 0 (既定フォント) の文字で、sim の送り幅 (表 / 固定メトリクス) と描画の送り幅 (実フォントからの導出) が食い違う構成か。
// 既定フォントに表が無く (defaultTableEmpty)、描画が TTF を使っている (defaultFaceAvailable) ときだけ true。
// InputField のクリック位置が描画された字とずれる構成の判定 (描画の WARN と Inspector の注意が共有する)
bool InputFieldAdvanceMismatch(AssetID font, bool defaultTableEmpty, bool defaultFaceAvailable);

// 太字の送り幅への加算 (行高の 1000 分率。5/100 = 50)。字間・行間と同じ整数の単位
constexpr int32_t kBoldAdvanceMilli = 50;

// SDF の縁取り幅の上限 (行高に対する割合)。これ以上は距離場が表せず切れる。Inspector の説明にも使う
constexpr float kOutlineMaxLineFraction = 0.11f;

// 書式の区間。byteBegin から次の区間の byteBegin まで (最後は文字列の終わりまで)。
// リッチテキスト (<color> <b> <size>) がなければ UITextStyle.bold を載せた 1 区間だけ
struct TextRun {
    uint32_t byteBegin = 0;
    uint32_t scaleMilli = 1000; // 倍率 (1000 = 1.0)。送り幅に整数で掛ける
    bool bold = false;
    bool hasColor = false;      // false = 要素の色
    uint32_t colorRgba = 0;     // 0xRRGGBBAA。hasColor のときだけ意味がある
};

struct ShapeInput {
    const char* utf8 = nullptr;
    const TextRun* runs = nullptr; // nullptr / runCount 0 = 全体が既定の 1 区間
    int32_t runCount = 0;
    float fontScale = 1.0f;        // 行高 = kLineH × fontScale (キャンバス単位)
    bool wrap = false;
    float rectW = 0.0f;            // 折返し幅と整列の箱 (キャンバス単位)
    float rectH = 0.0f;
    int32_t align = 0;             // 9-grid 0..8 (UIElement.align)
    // 字間・行間は行高の 1000 分率の整数 (UITextStyle の 1/100 単位 × 10)。負も可
    int32_t spacingMilli = 0;      // 各文字の後ろへ足す。行幅の計測では行末の 1 回分を引く
    int32_t lineSpacingMilli = 0;  // 行送りへ足す。行送りは 0 未満にならない
    // はみ出し (UITextStyle.overflow): 0 そのまま / 1 切り詰め / 2 末尾「…」。rectW / rectH > 0 の軸だけ効く。
    // size は切り詰め前 (preferred) のまま、glyphs / lines / visible が描く範囲になる
    int32_t overflow = 0;
};

struct ShapedGlyph {
    uint32_t cp = 0;     // 元のコードポイント (フォントに無ければ描画側が '?' を使う)
    float x = 0.0f;      // 箱の左上からのペン位置 (整列込み)
    float y = 0.0f;      // 行の上端 (整列込み)
    int32_t line = 0;
    int32_t run = 0;     // ShapedText::runs の添字 (倍率・太字・色)
};

struct ShapedLine {
    int32_t firstGlyph = 0;
    int32_t glyphCount = 0;
    float width = 0.0f;  // 行の幅
    float x = 0.0f;      // 整列オフセット
    float y = 0.0f;      // 行の上端 (整列込み)
    // 行の文字の倍率の最大 (1000 = 1.0)。行高 = kLineH × fontScale × この倍率。行のベースラインはこの倍率で決まり、
    // 小さい文字はベースラインを揃えて描く
    int32_t scaleMilli = 1000;
};

struct ShapedText {
    std::vector<ShapedGlyph> glyphs; // 行順・行内は文字順 (制御文字は含まない)
    std::vector<ShapedLine> lines;
    std::vector<TextRun> runs;       // 組版に使った区間 (ShapedGlyph::run が指す)
    TextSize size;                   // Measure と同じ (最長行の幅 / 行数 × 行高 / 行数)。切り詰め前
    TextSize visible;                // 描く範囲 (lines / glyphs が指す行と同じ寸法)。切り詰めが無ければ size と同値
    float fontScale = 1.0f;          // 組版に使った倍率 (Auto Size が選んだ値。描画のグリフ寸法はこれを使う)
    bool truncated = false;          // 切り詰めで何かを描かなかった

    void Clear()
    {
        glyphs.clear();
        lines.clear();
        runs.clear();
        size = TextSize{};
        visible = TextSize{};
        fontScale = 1.0f;
        truncated = false;
    }
};

// リッチテキストの解釈結果。text = タグを除いた文字列 / runs = byteBegin が text の位置の区間列 (先頭は base)
struct RichText {
    std::string text;
    std::vector<TextRun> runs;
};

// リッチテキスト (<color=…> <b> <size=…> と閉じタグ) を解釈する。D3D 非依存・純関数。
// ・解釈できないタグ (未知の名前・値が読めない・閉じが無い・対応する開きが無い閉じ) は、文字としてそのまま text へ出す
// ・入れ子はスタック (深さ 16 まで。超えた開きタグは文字として出す)。閉じ忘れは文末で閉じる (= 区間が文末まで続く)
// ・size の N / Npx は行高 N キャンバス単位 (基準は kLineH × fontScale)、N% は今の倍率の N%、+N / -N は基準の行高 ± N
// base = タグの外の書式 (要素の太字)。fontScale は size を比へ換えるための基準 (Auto Size で動かす前の値)
void ParseRichText(const char* src, const TextRun& base, float fontScale, RichText& out);

// 組版する。out は上書き (中身は再利用する)
void Shape(const ShapeInput& in, const AdvanceSource& advance, ShapedText& out);

// UITextStyle 付きの要素の計測 (Layout Group の preferred が呼ぶ)。
// wrap = false か maxW <= 0 なら折り返さない長さ。送り幅は SimAdvanceSource(style.font)
TextSize Measure(const char* utf8, float fontScale, const UITextStyleComponent& style, bool wrap, float maxW);

// UITextStyle 付きの要素の描画用の組版。Measure と同じ Shape() を同じ書式で呼ぶ (送り幅だけ描画の出どころ)。
// Auto Size (style.autoSize) は rectW / rectH > 0 のとき 0.01 刻みの整数を二分探索して収まる最大の倍率を選ぶ
// (どれも収まらなければ最小。out.fontScale に入る)。Overflow は選んだ倍率の組版を切り詰める。
// Measure (preferred) は Auto Size の要素を fontScaleMax で、切り詰め前で測る
void ShapeStyled(const char* utf8, float fontScale, const UITextStyleComponent& style, bool wrap,
                 float rectW, float rectH, int32_t align, const AdvanceSource& advance, ShapedText& out);

// 描画 (UIRenderer) が呼ぶ口。ShapeStyled を RenderAdvanceSource(style.font, defaultFace) で呼ぶだけ
// (セルフテストが「Measure と同じ答えか」を D3D 抜きで確かめられる境目)
void ShapeForRender(const char* utf8, float fontScale, const UITextStyleComponent& style, bool wrap,
                    float rectW, float rectH, int32_t align, const FontFace* defaultFace, ShapedText& out);

} // namespace uitext
} // namespace mye
