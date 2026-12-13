#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <DirectXMath.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <memory>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Engine/UI/UIFontLibrary.h"
#include "Engine/Engine/UI/UITextShape.h"
#include "Engine/Renderer/Text/FontAtlas.h"
#include "Engine/Renderer/Text/SdfFontAtlas.h"

namespace mye {

class World;
struct UITextStyleComponent;
struct UIInteractionState; // M70c: hover/press/focus の正本 (Scene が持つ sim 状態)
class GraphicsDevice;
class ShaderManager;
struct RenderResources;
namespace uilayout {
struct UIWorldContext;
struct UIRect;
}

namespace uirender {
// M111q: 四角形 (x, y, w, h) と UV (u0, v0)-(u1, v1)。回転 / スケールを掛ける前の実 px
struct QuadPx {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
};
// 四角形を軸に沿った矩形 [cx, cx + cw) × [cy, cy + ch) で切り、UV も同じ割合で縮める。何も残らなければ false、
// 収まっていれば q をそのまま返す。回転 / スケールのある要素の欄内クリップ用: シザーは変換後の画面で軸に沿う
// 矩形しか切れないが、変換前に切れば変換後も欄の形 (平行四辺形) で切れる
bool ClipQuad(QuadPx& q, float cx, float cy, float cw, float ch);
// 軸に沿った矩形 (x, y, w, h) を 2x3 変換 xf (a b c d tx ty) に通した四隅を囲む、軸に沿った矩形に置き換える。
// 回転 / スケールのある InputField の IME 候補窓の位置用 (描いたキャレットと同じ変換に通す)
void XformRectBounds(const float xf[6], float& x, float& y, float& w, float& h);
} // namespace uirender

// ゲーム内 UI 描画 (M21)。UIElementComponent を screen-space クアッド (色/画像/テキスト) として
// backbuffer / GameView RT に重ね描画する。矩形解決は uilayout (ヒットテスト / フォーカスナビと共有) で、
// キャンバス単位で解いてから実 px へ uilayout::CanvasSize().scale を掛ける。
// clipChildren はシザー矩形 (バッチはシザー変化でも分割)。フォントは FontAtlas
// (stb_truetype 動的グリフキャッシュ、TTF 無し環境は埋め込み 8x8 フォールバック)。
// 生 D3D11 はこのクラスに閉じる。sim には触れない (描画専用 = 非ハッシュ)。
// 背景: docs/history/audio-acoustic-ui-script.md「UI/UIRenderer.h」
// ★hover / press のハイライトは tick 中に確定した UIInteractionState を読むだけ
//   (描画が自前でマウスと矩形を比べない)
class UIRenderer {
public:
    // fontEmbedded=true でフォントアトラスを内蔵 8x8 に固定する (M52c: 決定的スクショ)
    bool Init(GraphicsDevice& device, ShaderManager& shaders, const std::wstring& assetsRoot,
              bool fontEmbedded = false);
    void Shutdown();
    bool IsReady() const { return ready_; }

    // world の UIElementComponent を rtv に重ね描画する (クリアしない)。
    // ui は tick が確定した対話状態 (M70c、null = ハイライトなし = 編集中の GameView)。
    // worldCtx はワールド追従 UI の射影入力 (RenderSystem::lastViewProjNoJitter +
    // prevWorld/interpAlpha)。nullptr = 追従要素は描かない (screen UI は無関係)
    // imeTarget = IME の表示と候補窓の位置の対象か (M111m)。ゲームの画面 (Runtime のバックバッファ / GameView) は true、
    // シーンビューの UI 板のような別の見せ方は false (変換中の文字を出さず、候補窓の位置も上書きしない)
    void Render(World& world, GraphicsDevice& device, ShaderManager& shaders,
                RenderResources& resources, ID3D11RenderTargetView* rtv, int width, int height,
                const UIInteractionState* ui,
                const uilayout::UIWorldContext* worldCtx = nullptr, bool imeTarget = true);

    // ---- IME (M111m、描画専用) ----
    // 編集中の InputField のキャレットへ差し込んで見せる変換中の文字 (UTF-8) と、その中のカーソル (コードポイント数)。
    // 空 = 変換していない。EngineLoop が毎フレーム Input から渡す。sim には入らない
    void SetImeComposition(const std::string& utf8, int32_t cursorCp) { imeText_ = utf8; imeCursorCp_ = cursorCp; }
    // 直近の Render が見た編集中のキャレット (変換中なら未確定の範囲) の画面位置。RT の px (幅 rtW x 高さ rtH の中)。
    // x / y = 未確定の先頭の左上、w = 幅、h = 行高。編集中の InputField が見えていなければ valid = false
    struct ImeAnchor {
        bool valid = false;
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
        int rtW = 0;
        int rtH = 0;
    };
    // 取り出して無効に戻す (次の Render が書くまで valid = false)。EngineLoop が次フレーム頭に 1 回読む
    ImeAnchor TakeImeAnchor()
    {
        const ImeAnchor a = imeAnchor_;
        imeAnchor_ = ImeAnchor{};
        return a;
    }

    // 既定フォントが TTF で描かれているか (内蔵 8x8 / --font-embedded なら false)。Inspector の注意の判定用
    bool HasDefaultFace() { return DefaultFace() != nullptr; }

    // ---- レイアウト補助 ----
    float LineHeight(float scale) const { return FontAtlas::kUILineH * scale; }

    // ---- フォント共有 (M34: VfxRenderer/TextMesh が EnsureText/Glyphs/SRV を使う) ----
    FontAtlas& Font() { return font_; }
    const FontAtlas& Font() const { return font_; }

private:
    struct UIVertex {
        DirectX::XMFLOAT2 pos; // ピクセル座標
        DirectX::XMFLOAT2 uv;
        DirectX::XMFLOAT4 color;
    };
    // M111h: SDF 文字専用の頂点 (ui_sdf.hlsl)。旧経路の UIVertex は変えない。並びは ui_sdf.hlsl の VSIn と同じ
    struct SdfVertex {
        DirectX::XMFLOAT2 pos; // ピクセル座標
        DirectX::XMFLOAT2 uv;
        DirectX::XMFLOAT4 color;        // 本体の色
        DirectX::XMFLOAT4 outlineColor;
        DirectX::XMFLOAT4 shadowColor;
        DirectX::XMFLOAT4 rect;         // このグリフの UV 範囲 (umin, vmin, umax, vmax)。外は距離 0 として扱う
        DirectX::XMFLOAT4 edges;        // (本体の縁, 縁取りの外縁 (<= 0 で無し), 影の UV ずれ x, y)
        DirectX::XMFLOAT4 blur;         // (影のぼかし (距離場の単位), 影の有無 0/1, 0, 0)
    };
    // 1 つの文字要素で共通の SDF の書式 (距離場の単位へ換算済み)
    struct SdfStyleBlock {
        DirectX::XMFLOAT4 color, outlineColor, shadowColor, edges, blur;
    };
    struct Batch {
        ID3D11ShaderResourceView* srv = nullptr;
        bool linear = false; // フォント (TTF) と .meta で linear を選んだ画像は LINEAR、他の画像/8x8 は POINT
        bool sdf = false;    // M111g: SDF 文字 (ui_sdf.hlsl)。start / count は sdfVerts_ の添字。それ以外は ui.hlsl で verts_
        D3D11_RECT scissor = {}; // クリップ (M51e)。全要素で設定 (クリップ無しは RT 全域)
        uint32_t start = 0;
        uint32_t count = 0;
    };

    void PushQuad(ID3D11ShaderResourceView* srv, bool linear, float x, float y, float w, float h,
                  float u0, float v0, float u1, float v1, const DirectX::XMFLOAT4& col);
    // [begin,end) の 1 行をグリフクアッド列として積む (左上 px 起点。UTF-8、'?' フォールバック)
    void PushTextLine(const char* begin, const char* end, float x, float y, float scale,
                      const DirectX::XMFLOAT4& col);
    // 矩形内に整列 (9-grid) + 折返しでテキストを積む (M51e。テキスト/ボタンラベル共通経路)
    void PushTextInRect(const char* s, float rx, float ry, float rw, float rh, float scale,
                        const DirectX::XMFLOAT4& col, int align, bool wrap);

    // SDF 文字の四角形 (UV 範囲 rect 付き)。hasXform_ の変換は PushQuad と同じ
    void PushSdfQuad(ID3D11ShaderResourceView* srv, float x, float y, float w, float h, float u0, float v0,
                     float u1, float v1, const DirectX::XMFLOAT4& rect, const SdfStyleBlock& block);
    // M111k: InputField の文字の要素 (owner = UIInputField の根)。display は uiinput::BuildDisplayText の結果。
    // rectW / rectH / fontScale はキャンバス単位、rectPx は実 px の矩形
    void PushInputFieldText(World& world, GraphicsDevice& device, EntityID owner,
                            const UITextStyleComponent* authoredStyle, const std::string& display, float rectW,
                            float rectH, const uilayout::UIRect& rectPx, float fontScale, int align,
                            float canvasScale, const DirectX::XMFLOAT4& color);
    // World が入れ替わった (シーンを読み込んだ) ときに、その World の書式付きの文字を上限なしで先に焼く
    void PrebakeStyledText(World& world, GraphicsDevice& device);

    // M111g: UITextStyle 付きの文字。共通の組版 (uitext::ShapeForRender) → SDF の四角形 (既定フォントが
    // 内蔵 8x8 のときは従来のビットマップ・点サンプリング)。
    // rectW/H と fontScale はキャンバス単位 (sim と同じ数値で折る)、origin は実 px、canvasScale が最後の一様倍率
    void PushStyledText(GraphicsDevice& device, const char* text, const UITextStyleComponent& style,
                        float rectW, float rectH, float originX, float originY, float fontScale,
                        float canvasScale, const DirectX::XMFLOAT4& col, int align, bool wrap);
    // PushStyledText の描き分け (shaped_ を読む)。縁取り・影の寸法は StyledDecor。区間ごとの倍率・太字・色を使う
    struct StyledDecor;
    void PushStyledBitmap(const UITextStyleComponent& style, const StyledDecor& decor, float originX, float originY,
                          float textScale, float canvasScale, const DirectX::XMFLOAT4& col);
    void PushStyledSdf(SdfFontAtlas& sdf, const UITextStyleComponent& style, const StyledDecor& decor, float originX,
                       float originY, float textScale, float canvasScale, const DirectX::XMFLOAT4& col);
    // style.font の SDF アトラス。内蔵 8x8 (既定フォントが TTF でない) のときは nullptr。初回に作る
    SdfFontAtlas* SdfFor(GraphicsDevice& device, AssetID font);
    // 既定フォントの実体 (TTF のとき)。内蔵 8x8 は nullptr
    const uitext::FontFace* DefaultFace();
    // 変換中の未確定文字を差し込んで描く欄のプレースホルダ (PushInputFieldText の composing と同じ判定)。
    // 空欄で IME の変換を始めたとき、sim の text は空のままなのでプレースホルダが残り、未確定文字と重なるのを防ぐ
    void CollectComposingPlaceholders(World& world, std::vector<EntityID>& out) const;
    // font 0 の InputField が表なしの既定フォントで描かれたとき、要素ごとにセッションで 1 回 WARN を出す
    void WarnInputFieldFontOnce(World& world, EntityID owner);

    // UI の画像を補間あり (LINEAR + ミップ) で描くか。.meta の filter が 1 (linear) の画像だけ true。
    // auto (0) と point (2) は従来どおり POINT (ドット絵やくっきり見せたい枠はにじませない)。
    // 文字を焼いた画像のように縮小表示で細い線が消えるものは、.meta で linear を選ぶ
    bool ImageUsesLinear(AssetID texture);

    bool ready_ = false;
    AssetID shader_ = {};
    // ImageUsesLinear の答えの控え (.meta を毎フレーム読まない)。キーはテクスチャの AssetID。
    // Shutdown で捨てる。.meta を書き換えた場合は次の起動 (またはデバイス復旧) から効く
    std::unordered_map<uint64_t, bool> imageLinear_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> vb_;
    uint32_t vbCapacity_ = 0;
    Microsoft::WRL::ComPtr<ID3D11Buffer> sdfVb_; // M111h: SdfVertex 用
    uint32_t sdfVbCapacity_ = 0;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_;       // POINT (画像/8x8 フォント)
    Microsoft::WRL::ComPtr<ID3D11SamplerState> samplerLinear_; // LINEAR (TTF フォント縮小)
    Microsoft::WRL::ComPtr<ID3D11BlendState> blend_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthOff_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> raster_; // ScissorEnable=TRUE (M51e)
    FontAtlas font_;
    // M111g: SDF 文字。既定フォント用 (TTF のとき初回に作る) とフォントアセットごと
    AssetID shaderSdf_ = {};
    SdfFontAtlas defaultSdf_;
    bool defaultSdfTried_ = false;
    uitext::FontFace defaultFace_;
    bool defaultFaceTried_ = false;
    std::unordered_set<uint64_t> warnedInputFonts_; // WARN 済みの InputField (index << 32 | generation)。走査しない
    std::unordered_map<uint64_t, std::unique_ptr<SdfFontAtlas>> assetSdf_; // 引くだけ (走査しない)
    uitext::ShapedText shaped_; // PushStyledText の作業領域
    std::string imeText_;       // M111m: SetImeComposition の値
    int32_t imeCursorCp_ = 0;
    ImeAnchor imeAnchor_;
    bool imeTarget_ = false;    // 今の Render が IME の対象か
    int renderW_ = 0;           // 今の Render の RT 寸法 (ImeAnchor に付ける)
    int renderH_ = 0;
    int bakeBudget_ = 0;        // このフレームに SDF を焼いてよい残り字数
    // 先焼きを済ませた World とその Clear 回数 (読み込みのたびに World::Clear が走る)
    const World* prebakedWorld_ = nullptr;
    uint32_t prebakedClearCount_ = 0;

    // フレームごとの作業領域 (Render 内で構築)
    std::vector<UIVertex> verts_;
    std::vector<SdfVertex> sdfVerts_;
    std::vector<Batch> batches_;
    ID3D11ShaderResourceView* whiteSrv_ = nullptr;
    D3D11_RECT curScissor_ = {}; // PushQuad が参照する現在のシザー (要素毎に設定)
    // M75a: 回転/スケール。要素ごとに設定し、PushQuad が 6 頂点に掛ける (実 px 系の 2x3)。
    // hasXform_=false の要素は掛け算を通らない (恒等ゲート)
    bool hasXform_ = false;
    float xf_[6] = { 1, 0, 0, 1, 0, 0 }; // a b c d tx ty (UILayout.h の UIXform と同じ並び)
    // M111q: 変換前の座標で四角形を切る矩形 (x y w h)。回転 / スケールのある InputField の欄内だけで立てる
    // (変換の無い要素はシザーで切る)。PushQuad / PushSdfQuad が変換の前に uirender::ClipQuad を通す
    bool localClipOn_ = false;
    float localClip_[4] = { 0, 0, 0, 0 };
};

} // namespace mye
