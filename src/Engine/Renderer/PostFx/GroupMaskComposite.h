//====================================================================================
//                          GroupMaskComposite.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          グループ付きポストの合成 (マスクの膨張と lerp)
//====================================================================================
#pragma once
#include <cstdint>

#include <d3d11.h>
#include <wrl/client.h>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Renderer/Device/RenderTexture.h"

namespace mye {

class GraphicsDevice;
class ShaderManager;

// グループ付きのユーザーポスト (ProjectEffectRunner) の後段。ユーザーのシェーダーには触れず、
// 効果を一時バッファへ描かせたあとで「出力 = lerp(入力, 効果, 広げたマスク)」を作る。
// 所有: ProjectEffectRunner が 1 個持つ (ビューごとのランナーと同じ寿命)。生 D3D はこのクラスに閉じる。
class GroupMaskComposite {
public:
    // 描画に使う固定ステート (ProjectEffectRunner::RunPasses が受け取っているものをそのまま渡す)
    struct States {
        ID3D11DepthStencilState* depthDisabled = nullptr;
        ID3D11BlendState* blendOff = nullptr;
        ID3D11RasterizerState* rasterizer = nullptr;
    };

    // 効果の一時出力先。hdr = BeforeTonemap (R16G16B16A16_FLOAT)、false = AfterTonemap (R8G8B8A8_UNORM)。
    // 同じサイズ・形式で呼び続ける限り作り直さない。失敗時は未作成の RenderTexture を返す (IsValid() が false)
    RenderTexture& EffectTarget(GraphicsDevice& device, int width, int height, bool hdr);

    // dst へ lerp(input, effect, mask) を書く。
    //   visibleSRV = GroupMaskPass の可視マスク 2 枚 + zlimit の 3 要素 (null = マスクなし = input をそのまま写す)
    //   group = 1..8 (範囲外はマスクなしと同じ)、dilatePx = 0..8 (最大値フィルタの半径)
    // effectSRV は visibleSRV が null / group が範囲外のとき読まない (null 可)
    void Apply(GraphicsDevice& device, ShaderManager& shaders, ID3D11ShaderResourceView* inputSRV,
               ID3D11ShaderResourceView* effectSRV, ID3D11ShaderResourceView* const* visibleSRV, int group,
               int dilatePx, ID3D11RenderTargetView* dstRTV, int width, int height, const States& states);

    // 統計 (SelfTest 用): Apply が走った回数
    uint64_t ApplyCount() const { return applyCount_; }

private:
    bool EnsureReady(GraphicsDevice& device, ShaderManager& shaders);
    // フルスクリーン三角形を 1 枚描く (RTV / SRV / 定数バッファは呼び出し側が張る)
    void DrawTriangle(ID3D11DeviceContext* dc, AssetID shader, ID3D11ShaderResourceView* const* srvs, int srvCount,
                      ID3D11Buffer* cb, ID3D11RenderTargetView* rtv, int width, int height, const States& states,
                      ShaderManager& shaders);

    bool ready_ = false;
    bool initTried_ = false;
    AssetID shaderDilate_ = {};
    AssetID shaderComposite_ = {};
    Microsoft::WRL::ComPtr<ID3D11Buffer> dilateCB_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> compositeCB_;
    RenderTexture effectHdr_;
    RenderTexture effectLdr_;
    RenderTexture dilateH_; // 横に広げた結果 (R32G32_FLOAT: R = マスク、G = 近傍で一番近い専用深度)
    RenderTexture dilateV_; // 縦に広げた結果 = 最終のマスク
    uint64_t applyCount_ = 0;
};

} // namespace mye
