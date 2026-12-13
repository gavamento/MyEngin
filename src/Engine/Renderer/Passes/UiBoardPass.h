//====================================================================================
//                          UiBoardPass.h
//  MyEngin/ 秋田蓮音                                                       12/13/2026
//                                          シーンビューの UI 板 (別 RT に描いた UI を世界の四角形で合成)
//====================================================================================
#pragma once
#include <cstdint>

#include <DirectXMath.h>
#include <d3d11.h>
#include <wrl/client.h>

#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

class GraphicsDevice;
class ShaderManager;

// UI を別 RT に描き、シーンビューの RT へ世界の XY 平面 (z = 0) の四角形 1 枚として貼る。
// 板の RT は事前乗算済みの色 + 被覆率 α (UIRenderer のブレンドは RGB = SrcAlpha / InvSrcAlpha、
// α = One / InvSrcAlpha なので、透明 (0,0,0,0) へ描けばこの形になる)。合成は One / InvSrcAlpha の over。
// 生 D3D11 はこの Renderer 層に閉じる (規則 16)。sim には触れない。
//
// 使い方: BeginBoard() → UIRenderer::Render(返った RTV へ) → EndBoard() → Composite()
class UiBoardPass {
public:
    bool Init(GraphicsDevice& device, ShaderManager& shaders);
    void Shutdown();
    bool IsReady() const { return ready_; }

    // 板用 RT (ミップ付き RGBA8) を width x height で確保して透明にクリアし、描画先を返す。失敗は nullptr。
    // 同じ寸法なら作り直さない
    ID3D11RenderTargetView* BeginBoard(GraphicsDevice& device, int width, int height);
    // 縮小表示のちらつきを抑えるミップチェーンを作る。BeginBoard で描画先を得たあとに呼ぶ
    void EndBoard(GraphicsDevice& device);

    // 板を rtv に貼る。dsv は RT のシーン深度 (LESS_EQUAL で比べるだけ、書かない)。
    // canvasW/H = 板のキャンバス寸法 = ワールド寸法 (左下 (0,0,0) 〜 右上 (canvasW, canvasH, 0))。
    // EndBoard を呼んだあとの RT が無ければ何もしない
    void Composite(GraphicsDevice& device, ShaderManager& shaders, ID3D11RenderTargetView* rtv,
                   ID3D11DepthStencilView* dsv, int width, int height, const DirectX::XMFLOAT4X4& view,
                   const DirectX::XMFLOAT4X4& proj, int canvasW, int canvasH);

    int BoardWidth() const { return boardW_; }
    int BoardHeight() const { return boardH_; }

private:
    void ReleaseBoard();

    bool ready_ = false;
    AssetID shader_ = {};
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> raster_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthTest_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> blend_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> board_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> boardRtv_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> boardSrv_;
    int boardW_ = 0;
    int boardH_ = 0;
};

} // namespace mye
