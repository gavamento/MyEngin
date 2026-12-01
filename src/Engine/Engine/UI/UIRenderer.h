#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include <DirectXMath.h>
#include <d3d11.h>
#include <wrl/client.h>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Renderer/Text/FontAtlas.h"

namespace mye {

class World;
struct UIInteractionState; // M70c: hover/press/focus の正本 (Scene が持つ sim 状態)
class GraphicsDevice;
class ShaderManager;
struct RenderResources;
namespace uilayout {
struct UIWorldContext;
}

// ゲーム内 UI 描画 (M21、M34 で日本語対応、M51e で親子/クリップ/整列/折返し)。
// UIElementComponent を screen-space クアッド (色/画像/テキスト) として backbuffer /
// GameView RT に重ね描画する。矩形解決は uilayout::ResolveRect (UIFocusNav と共有)。
// **M70b: 解決はキャンバス単位で行い、実 px へは uilayout::CanvasSize().scale を
// 掛けるだけ** — ヒットテスト / フォーカスナビと同じ数値の上で解くので、
// 「見えている場所」と「押せる場所」が構造的にズレない。
// clipChildren はシザー矩形 (バッチはシザー変化でも分割)。フォントは FontAtlas
// (stb_truetype 動的グリフキャッシュ、TTF 無し環境は埋め込み 8x8 フォールバック)。
// レイヤ規約: 生 D3D11 はこのクラスに閉じる。決定論規約: sim には触れない (描画専用 = 非ハッシュ)。
// ★M70c: hover / press のハイライトは**エンジンが tick 中に確定した UIInteractionState を
// 読むだけ**。描画が自前でマウス座標と矩形を比べると、
// 「絵の上でのハイライト」と「ゲームが押したと思う要素」が別々の判定になる。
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
    void Render(World& world, GraphicsDevice& device, ShaderManager& shaders,
                RenderResources& resources, ID3D11RenderTargetView* rtv, int width, int height,
                const UIInteractionState* ui,
                const uilayout::UIWorldContext* worldCtx = nullptr);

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
    struct Batch {
        ID3D11ShaderResourceView* srv = nullptr;
        bool linear = false; // フォント (TTF) と .meta で linear を選んだ画像は LINEAR、他の画像/8x8 は POINT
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
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_;       // POINT (画像/8x8 フォント)
    Microsoft::WRL::ComPtr<ID3D11SamplerState> samplerLinear_; // LINEAR (TTF フォント縮小)
    Microsoft::WRL::ComPtr<ID3D11BlendState> blend_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthOff_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> raster_; // ScissorEnable=TRUE (M51e)
    FontAtlas font_;

    // フレームごとの作業領域 (Render 内で構築)
    std::vector<UIVertex> verts_;
    std::vector<Batch> batches_;
    ID3D11ShaderResourceView* whiteSrv_ = nullptr;
    D3D11_RECT curScissor_ = {}; // PushQuad が参照する現在のシザー (要素毎に設定)
    // M75a: 回転/スケール。要素ごとに設定し、PushQuad が 6 頂点に掛ける (実 px 系の 2x3)。
    // hasXform_=false の要素は掛け算を 1 回も通らない (恒等ゲート = 既存の絵はビット不変)
    bool hasXform_ = false;
    float xf_[6] = { 1, 0, 0, 1, 0, 0 }; // a b c d tx ty (UILayout.h の UIXform と同じ並び)
};

} // namespace mye
