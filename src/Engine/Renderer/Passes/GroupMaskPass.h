//====================================================================================
//                          GroupMaskPass.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ポストの物単位 (描画グループ) のマスクを作るパス
//====================================================================================
#pragma once
#include <cstdint>
#include <vector>

#include <DirectXMath.h>
#include <d3d11.h>
#include <wrl/client.h>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Renderer/Device/RenderTexture.h"

namespace mye {

class GraphicsDevice;
class ShaderManager;
struct RenderResources;
struct RenderView;

// マスクへ描く物 1 個 (RenderSystem が不透明キューのうち実効グループが非 0 のものから作る)。
// bones は RenderItem と同じくフレームアリーナを指す (描画完了まで有効)
struct GroupMaskItem {
    AssetID mesh = {};
    DirectX::XMFLOAT4X4 world = {};
    const DirectX::XMFLOAT4X4* bones = nullptr; // 非 null かつ boneCount > 0 = スキンメッシュ
    int32_t boneCount = 0;
    uint8_t lod = 0;
    uint8_t groupMask = 0; // bit i = グループ i+1 (RenderGroups::EffectiveMask)
    bool doubleSided = false;
};

// UE の Custom Depth / Custom Stencil と同じ考え方で、グループ付きの物だけを専用のマスクと専用深度へ描き、
// シーン深度と比べて「見えている画素」のマスクを作る。ユーザーのポストシェーダーには触れない
// (合成は PostFx の GroupMaskComposite)。
//
// 出力 (VisibleSRV): グループ 1..4 = RGBA8 の RGBA、グループ 5..8 = もう 1 枚の RGBA8 の RGBA。
// 値は 0 / 1。他の物に隠れた画素は 0 (許容幅は下の定数)。
// 描画専用: sim の状態には触れない (world 行列とボーンを読むだけ)。生 D3D はこのクラスに閉じる。
class GroupMaskPass {
public:
    // 深度比較の許容幅 = 相対 * 視深度 + 絶対 [m]。D24 の量子化と浮動小数点の誤差を吸収する小さな値。
    // TAA のジッタによる縁・斜面の深度差は許容幅ではなく、TAA のビューだけシーン深度の 3x3 近傍の最大と比べて吸収する
    // (group_mask_resolve.hlsl。ジッタ無しは同じ画素と比べる)。大きくすると手前の物の縁から漏れる。HLSL へは定数バッファで渡す (値の正本はここ)
    static constexpr float kDepthToleranceRel = 0.004f;
    static constexpr float kDepthToleranceAbs = 0.002f;

    // 不透明アイテムをマスクへ描いて可視判定まで済ませる。戻り値 false = 走らせなかった (初期化失敗 / サイズ 0)。
    // viewProj は非ジッタ (view.projNoJitter)。sceneDepthSRV が null なら深度比較をしない (隠れた部分も残る)
    bool Render(GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources, const RenderView& view,
                ID3D11ShaderResourceView* sceneDepthSRV, const std::vector<GroupMaskItem>& items);

    // 可視マスク (0 = グループ 1..4、1 = グループ 5..8、2 = zlimit)。Render が成功した直後のみ非 null。
    // zlimit (R32G32_FLOAT) = (専用深度の視深度, 見える上限の視深度)。膨張で広げた画素の深度判定に使う
    ID3D11ShaderResourceView* VisibleSRV(int index) const
    {
        return index == 0 ? visibleLow_.SRV() : (index == 1 ? visibleHigh_.SRV() : zLimit_.SRV());
    }

    // 統計 (SelfTest 用): Render が走った回数と、直近に描いたアイテム数 (スキンを含む / うちスキン)
    uint64_t RunCount() const { return runCount_; }
    int LastDrawCount() const { return lastDrawCount_; }
    int LastSkinnedDrawCount() const { return lastSkinnedDrawCount_; }

private:
    bool EnsureReady(GraphicsDevice& device, ShaderManager& shaders);

    bool ready_ = false;
    bool initTried_ = false;
    AssetID shaderStatic_ = {};
    AssetID shaderSkinned_ = {};
    AssetID shaderResolve_ = {};
    RenderTexture maskLow_;     // + 専用深度。グループ 1..4
    RenderTexture maskHigh_;    // グループ 5..8
    RenderTexture visibleLow_;  // 可視判定後
    RenderTexture visibleHigh_;
    RenderTexture zLimit_;      // 専用深度と見える上限 (視深度)
    Microsoft::WRL::ComPtr<ID3D11Buffer> objectCB_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> boneCB_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> resolveCB_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterCullBack_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterCullNone_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthOn_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthOff_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> blendMax_; // 全 RT へ MAX
    Microsoft::WRL::ComPtr<ID3D11BlendState> blendOff_;
    uint64_t runCount_ = 0;
    int lastDrawCount_ = 0;
    int lastSkinnedDrawCount_ = 0;
};

} // namespace mye
