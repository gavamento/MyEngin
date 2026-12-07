/*----
 ProjectEffectRunner.h  プロジェクトポストパスの登録・実行 (M78b)
 作成者: 秋田蓮音                                09/22/2026
----*/
#pragma once
#include "Engine/Renderer/PostFx/CameraFxState.h"
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Renderer/PostFx/GroupMaskComposite.h"
#include "Engine/Renderer/Shader/ProjectShaderProperties.h"
#include "Engine/Renderer/Device/RenderTexture.h"

namespace mye {

class GraphicsDevice;
class ShaderManager;
struct RenderView;

// ユーザーポストの挿入点 (spec §4.1)
enum class PostInsertionPoint : int32_t
{
    BeforeTonemap = 0, // HDR シーンカラーをトーンマップ前に処理
    AfterTonemap  = 1, // LDR (FXAA後) をトーンマップ後に処理
};

// 1 パスの記述子 (C++ デバッグ登録 / sub-03 fxstack から渡される)
struct ProjectPostPassDesc
{
    std::string        shaderName; // "MyTint.post" → ShaderManager::Load("MyTint.post")
    PostInsertionPoint insertion   = PostInsertionPoint::BeforeTonemap;
    int                priority    = 100;
    bool               enabled     = true;
    // プロパティ値 (Inspector / fxstack JSON から流入。sub-03 まで空でも可)
    std::unordered_map<std::string, PropValue> propertyValues;
    std::string id;
    // M109: 物単位。0 = 全体 (従来)、1..8 = そのグループの画素だけ (GroupMaskPass のマスクで合成)。
    // maskDilatePx = マスクを広げる px (0..8)
    int group        = 0;
    int maskDilatePx = 1;
};

// ProjectPostCommon.hlsli の b0 (MyEnginePostFrame)。この構造体が正本で、HLSL 側は写し
// (オフセットは SelfTest が D3DReflect と照合)。末尾追加だけが後方互換
struct EnginePostCB
{
    float screenW, screenH;
    float invScreenW, invScreenH;
    float time;        // gTime: viewFrameIndex / 60 [秒]
    float frameIndex;  // gFrameIndex: viewFrameIndex
    float nearZ, farZ; // gNearZ / gFarZ
    float ortho;       // gOrtho: 1 = 正射影、0 = 透視
    float pad[3];
};
static_assert(sizeof(EnginePostCB) == 48, "EnginePostCB は 16 バイト境界の 48 バイト (HLSL cbuffer と一致)");

// RunPasses へ渡すビュー由来の値 (EnginePostCB の画面サイズ以外の欄を埋める)。
// 既定 = 時計 0、近遠 0.1 / 1000、透視
struct PostFrameParams
{
    uint32_t viewFrameIndex = 0;
    float    nearZ          = 0.1f;
    float    farZ           = 1000.0f;
    bool     ortho          = false;
};

// ビューから PostFrameParams を組む (PostProcess::Resolve が使う。透視は proj._44 == 0)
PostFrameParams MakePostFrameParams(const RenderView& view);

// 値から EnginePostCB を組む (画面サイズは width / height)。SelfTest も同じ関数を通す
EnginePostCB MakeEnginePostCB(int width, int height, const PostFrameParams& frame);

// プロジェクトポストパスのランタイム管理 / 実行クラス (M78b)。
// PostProcess::Resolve から BeforeTonemap / AfterTonemap の 2 点で呼ばれる。
// fxstack JSON 統合は sub-03 で追加する。
class ProjectEffectRunner
{
public:
    void SetCameraState(CameraFxState* state) { cameraState_ = state; }
    // プロジェクトポストのハード上限 (spec §4.4)
    static constexpr int kMaxPostPasses = 8;

    // テクスチャリゾルバを設定する (M78c round 2)。
    // RunPasses で Tex2D プロパティの SRV を名前で解決するためのコールバック。
    // name: ビルトイン名 ("white"/"black"/"gray"/"bump") または GUID hex 文字列。
    // 未解決なら nullptr を返してよい (内部で white SRV にフォールバック)。
    // ★呼び出しは RunPasses のスタックフレーム内のみなので、参照キャプチャの lambda も安全
    using TextureResolver = std::function<ID3D11ShaderResourceView*(const std::string&)>;
    void SetTextureResolver(TextureResolver fn) { texResolver_ = std::move(fn); }

    // デバッグ登録: C++ から直接パスを追加する (fxstack は sub-03)
    void AddPass(ProjectPostPassDesc desc);
    // 全パスをクリアする
    void ClearPasses();

    // パス一覧を一括更新する (M78c)。
    // 同名 (shaderName + insertion) のパスが既にキャッシュ済みなら
    // propertyValues だけ上書きしてシェーダ / CB キャッシュを維持する。
    // 増減・入れ替えがあった場合は該当パスのキャッシュを再構築する。
    void SetPasses(std::vector<ProjectPostPassDesc> newDescs);

    // 指定挿入点に enabled なパスが 1 件以上あるか (Resolve の事前判定用)
    bool HasPasses(PostInsertionPoint insertion) const;

    // enabled で group != 0 のパスが 1 件以上あるか (どの挿入点でも)。RenderSystem がグループマスクパスを
    // 走らせるかの判定に使う
    bool HasGroupedPasses() const;

    // enabled なグループ付きパスが使うグループのビット (bit i = グループ i+1) の和。マスクに描く物を絞るのに使う
    uint8_t UsedGroupMask() const;

    // 統計 (SelfTest 用): グループ付きの合成を行った回数
    uint64_t GroupCompositeCount() const { return groupComposite_.ApplyCount(); }

    // シェーダのプリロード / キャッシュ更新 (Resolve 前に呼ぶと起動が速い。省略可)
    void PrepareShaders(ShaderManager& shaders);

    // 指定挿入点の enabled なパスを priority 昇順安定ソートした記述子ポインタ配列を返す。
    // RunPasses が使うのと同じ収集・ソートロジックを公開する (SelfTest 用)。
    std::vector<const ProjectPostPassDesc*> CollectSortedPasses(PostInsertionPoint insertion) const;

    // 指定挿入点のパスをすべて実行する。
    //
    // inputSRV  : 最初のパスへの入力 SRV (t.scene 等)
    // pingRTA / pingRTB : ping-pong 用 RenderTexture。フォーマットは挿入点に合わせて渡す
    //   BeforeTonemap → HDR (R16G16B16A16_FLOAT)
    //   AfterTonemap  → LDR (R8G8B8A8_UNORM)
    // finalDstRTV :
    //   BeforeTonemap = nullptr — 最後の書き先は pingRTA/B のどちらかになる (戻り値で判明)
    //   AfterTonemap  = 外部 LDR RTV (dst) に直接書く
    // depthSRV  : ProjectPostCommon.hlsli の gSceneDepth。null 可 (その場合 t1 は null)
    // magentaShaderID : コンパイル失敗時に代替描画するマゼンタシェーダのID
    // groupVisibleSRV : GroupMaskPass の可視マスク 2 枚 + zlimit (3 要素) (null = このビューにはマスクが無い)。
    //   group != 0 のパスは効果を一時バッファへ描き、lerp(入力, 効果, 広げたマスク) を書き先へ出す。
    //   マスクが無ければそのパスは効果を描かず入力をそのまま写す (ping-pong は崩さない)
    // frame : b0 の gTime / gNearZ / gFarZ / gOrtho の出所 (view から PostProcess が詰める)
    //
    // 戻り値 (BeforeTonemap): 最終出力の SRV (Resolve が sceneSRV を更新するために使う)
    //        パス 0 件 / AfterTonemap では nullptr
    ID3D11ShaderResourceView* RunPasses(
        PostInsertionPoint        insertion,
        GraphicsDevice&           device,
        ShaderManager&            shaders,
        ID3D11ShaderResourceView* inputSRV,
        RenderTexture&            pingRTA,
        RenderTexture&            pingRTB,
        ID3D11RenderTargetView*   finalDstRTV,
        ID3D11ShaderResourceView* depthSRV,
        int                       width,
        int                       height,
        ID3D11DepthStencilState*  depthDisabled,
        ID3D11BlendState*         blendOff,
        ID3D11RasterizerState*    rasterizer,
        ID3D11SamplerState*       linearClamp,
        AssetID                   magentaShaderID,
        ID3D11ShaderResourceView* const* groupVisibleSRV = nullptr,
        const PostFrameParams&    frame = {});

private:
    CameraFxState* cameraState_ = nullptr;
    // パスのランタイムキャッシュ
    struct CachedPass
    {
        ProjectPostPassDesc                  desc;
        AssetID                              shaderID    = {};
        PropertyParseResult                  schema;
        bool                                 schemaReady = false;
        uint64_t                             builtFromGeneration = 0; // スキーマを取った ShaderProgram の世代
        // ユーザー CB (cbSizeBytes == 0 なら null; spec §4.2 CB 省略)
        Microsoft::WRL::ComPtr<ID3D11Buffer> userCB;
        // エンジン共通 CB (b0)
        Microsoft::WRL::ComPtr<ID3D11Buffer> engineCB;
    };

    // 1 フルスクリーンパスを描画する
    // userTexSRVs: Tex2D スロット t2, t3, ... に順にバインドするユーザーテクスチャ SRV 配列
    void DrawFullscreen(
        ID3D11DeviceContext*      dc,
        ID3D11VertexShader*       vs,
        ID3D11PixelShader*        ps,
        ID3D11ShaderResourceView* sceneSRV,
        ID3D11ShaderResourceView* depthSRV,
        ID3D11Buffer*             engineCB,
        ID3D11Buffer*             userCB,
        ID3D11RenderTargetView*   dstRTV,
        int                       width,
        int                       height,
        ID3D11DepthStencilState*  depthDisabled,
        ID3D11BlendState*         blendOff,
        ID3D11RasterizerState*    rasterizer,
        ID3D11SamplerState*       linearClamp,
        const std::vector<ID3D11ShaderResourceView*>& userTexSRVs = {});

    // pass の schema / CB を最新化する。schemaReady でなければ Load してパース
    void EnsureCached(CachedPass& cp, GraphicsDevice& device, ShaderManager& shaders);

    std::vector<CachedPass> passes_;
    TextureResolver         texResolver_; // Tex2D 名 → SRV (null 可)
    GroupMaskComposite      groupComposite_; // group != 0 のパスの合成 (M109)
};

} // namespace mye
