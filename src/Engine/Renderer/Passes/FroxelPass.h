#pragma once
#include <cstdint>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include "Engine/Renderer/Device/GpuTimer.h"
#include "Engine/Renderer/Pipeline/RenderTypes.h"
#include "Engine/Renderer/Device/VolumeTexture.h"

namespace mye {

class GraphicsDevice;
class ShaderManager;

// M57b: フロクセルへの注入パラメータ (density / anisotropy は CameraPostFxComponent から供給)。
// 背景: docs/history/renderer.md「FroxelPass.h / FroxelPass.cpp — 検査口と設計の補足」
struct FroxelSettings {
    float density = 0.02f;      // 基準の消散係数 σ_t [1/m] (高度スケール前)
    float anisotropy = 0.3f;    // HG 位相関数の g (>0 = 前方散乱)
    float scatterAlbedo = 0.9f; // σ_s / σ_t。1 = 吸収なし (煙は 0.9 前後、霧はほぼ 1)
    // グリッドの奥行きの上限 [m]。カメラの far ではなく、視認できる霧の距離で切る (近景の粗さ対策)
    float maxDistance = 64.0f;
    bool useLocalShadows = true; // false = シャドウアトラスを読まない (`--froxel-dump` の A/B 専用)
    // ---- M57c ----
    // テンポラル蓄積 (深度スライスジッタ + 履歴の再投影)。
    // ★ジッタと履歴は必ずセットで切り替える (ジッタだけだと霧が奥行き方向に脈打つ)。
    //   false のときは代表点が厳密に 0.5 = ジッタも履歴も無い注入とビット一致する
    bool temporal = true;
    float temporalFeedback = 0.9f; // 履歴の残し率 [0, froxel::kMaxTemporalFeedback]
};

// 注入結果の統計 (`--froxel-dump N` の読み戻し 1 回ぶんを CPU で集計したもの)
struct FroxelVolumeStats {
    int cells = 0; // グリッドの総セル数
    // 局所ライトが届いたセル。判定は「ボリューム内の最小値 (= アンビエントの床) より明るいか」。
    // ★ハイトフォグのシーンでは床が一定でなくなり飽和する。そこでは DebugDumpAB の
    //   「影で暗くなったセル数」を見る
    int litCells = 0;
    float minInscatter = 0.0f; // = アンビエントの床 (一様密度なら全セル同値)
    float maxInscatter = 0.0f;
    double sumInscatter = 0.0; // 平均は sum/cells (0 セルでも壊れないよう double)
    float minExtinction = 0.0f;
    float maxExtinction = 0.0f;
    // 光っているセルの外接箱 (セル座標)。lit が 0 のときは min > max のまま
    int litMin[3] = { 0, 0, 0 };
    int litMax[3] = { -1, -1, -1 };
};

// M57b: 密度注入 + 局所ライト散乱注入のコンピュートパス。
// Render が 注入 → テンポラル → 前方積分 (M57c) をまわし、積分結果を
// Deferred 光パス (t15) / Forward 系とスカイ (t7) が合成する (M57d / M57e)。
// 遅延 Init: `RenderSystem::enableFroxel` が立つまでボリューム (7MB) もシェーダも作らない
class FroxelPass {
public:
    bool Init(GraphicsDevice& device, ShaderManager& shaders);
    void Shutdown();
    bool IsReady() const { return inited_; }

    // M57c: 1 フレームぶん (注入 → テンポラル → 前方積分) をまわす。
    // 戻り値 = 積分結果の SRV (RenderSystem が view.froxelSRV に入れる)。null = 走らなかった
    ID3D11ShaderResourceView* Render(GraphicsDevice& device, ShaderManager& shaders,
                                     const RenderView& view, const SceneLightData& lights,
                                     const FroxelSettings& settings);

    // グリッドへ密度と局所ライトの散乱を注入する。戻り値 = 実際にディスパッチしたか
    // (false = シェーダが無い / ビューが 0 サイズ / 正射影)。
    // sliceJitter = セル中心のスライス方向オフセット [0,1)。0.5 = ジッタ無し
    bool Inject(GraphicsDevice& device, ShaderManager& shaders, const RenderView& view,
                const SceneLightData& lights, const FroxelSettings& settings, float sliceJitter);

    // 注入結果 (単位長あたりの rgb = 内向き散乱 / a = 消散係数)
    ID3D11ShaderResourceView* ScatterSRV() const { return scatter_.SRV(); }
    const VolumeTexture& Volume() const { return scatter_; }
    // M57c: 前方積分の結果 (rgb = 積算した内向き散乱 / a = そこまでの透過率)。
    // ★格納規約はテクセル z = 「スライス z の奥端まで」。サンプルは froxel::IntegratedSampleW を使う
    ID3D11ShaderResourceView* IntegratedSRV() const { return integrated_.SRV(); }
    const VolumeTexture& Integrated() const { return integrated_; }
    // M57d: 直近の注入で確定したグリッドの深度分割。★カメラの near/far ではない
    //   (maxDistance で切ってある)。Inject が走る前は 0 = 消費側のゲートで弾かれる
    float GridNearZ() const { return gridNearZ_; }
    float GridFarZ() const { return gridFarZ_; }
    int GridSliceCount() const { return integrated_.Depth(); }

    // 直近のディスパッチの GPU 時間 (ProfilerWindow 表示用)
    float InjectGpuMs() const { return timer_.Milliseconds(); }
    float TemporalGpuMs() const { return temporalTimer_.Milliseconds(); }
    float IntegrateGpuMs() const { return integrateTimer_.Milliseconds(); }
    int CellCount() const { return scatter_.Width() * scatter_.Height() * scatter_.Depth(); }
    // 直近フレームでテンポラルが履歴を混ぜられたか / そのとき使ったジッタ
    bool LastHistoryValid() const { return lastHistValid_; }
    float LastSliceJitter() const { return lastJitter_; }

    // 全セルを読み戻して集計する (デバッグ専用。GPU を完全に待たせる)。
    // rawOut を渡すと読み戻した生の rgba 列もそこへ残す (A/B の差分用)
    bool ReadbackStats(GraphicsDevice& device, FroxelVolumeStats& out,
                       std::vector<float>* rawOut = nullptr) const;

    // M57c: 履歴を捨てる (次のテンポラルが histValid=0 で走る)
    void ResetHistory();

    // `--froxel-dump N`: 影あり / 影なしを同じ実行の中で 2 回注入して読み戻し、統計と差分をログへ出す。
    // グリッドの中身をセル単位で確かめられる唯一の口
    void DebugDumpAB(GraphicsDevice& device, ShaderManager& shaders, const RenderView& view,
                     const SceneLightData& lights, const FroxelSettings& settings);

private:
    // M57c: テンポラルの 1 ディスパッチ。戻り値 = 出力先ボリューム (null = 走らなかった)。
    // prevViewProj / prevValid を引数で受けるのは `--froxel-dump` が静止した前フレームを作れるように
    VolumeTexture* Temporal(GraphicsDevice& device, ShaderManager& shaders,
                            const RenderView& view, const FroxelSettings& settings,
                            float sliceJitter, uint32_t frameSerial,
                            const DirectX::XMFLOAT4X4& prevViewProj, bool prevValid,
                            ID3D11ShaderResourceView* currentSRV);
    // M57c: 前方積分の 1 ディスパッチ (src の Z 列を手前から舐めて integrated_ へ)
    bool Integrate(GraphicsDevice& device, ShaderManager& shaders, const RenderView& view,
                   ID3D11ShaderResourceView* srcSRV);
    // 積分 / テンポラルが共有する CB を組む (グリッドの幾何は Inject が確定させた値を使う)
    void FillPostCB(const RenderView& view, float sliceJitter, float feedback, bool histValid,
                    const DirectX::XMFLOAT4X4& prevViewProj, void* out) const;

    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> postCb_; // M57c: temporal / integrate 共有
    Microsoft::WRL::ComPtr<ID3D11Buffer> dfldCb_; // M96: かき乱しフィールドの 2D 層 (b1)
    Microsoft::WRL::ComPtr<ID3D11Buffer> dfldVolumeCb_; // M96g: かき乱しフィールドの Volume (b2)
    // SampleShadowAtlas (common.hlsli) が要求する比較サンプラ (CS のバインド空間は PS と別)
    Microsoft::WRL::ComPtr<ID3D11SamplerState> shadowSampler_;
    // M57c: 履歴の再投影サンプラ (LINEAR / CLAMP。グリッドの外はシェーダ側で先に弾く)
    Microsoft::WRL::ComPtr<ID3D11SamplerState> linearClamp_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> linearWrap_; // 霧のノイズのマップ用 (M96)
    VolumeTexture scatter_;
    // M57c: 前方積分の出力。ビュー間で共有する (消費者は同じ Render の中で読み切る)
    VolumeTexture integrated_;
    // M57c: viewKey (0=AssetPreview 1=runtime 2=SceneView 3=GameView) 毎の履歴。
    // ★(w,h) キーにしない (SceneView と GameView が同寸のときに履歴を食い合う。TaaPass と同じ)
    static constexpr int kHistorySlots = 4;
    struct History {
        VolumeTexture vol[2];   // ping-pong。write = 今フレームの書き込み先
        int write = 0;
        uint32_t lastSerial = 0;
        bool hasLast = false;
    };
    History hist_[kHistorySlots];
    GpuTimer timer_;
    GpuTimer temporalTimer_;
    GpuTimer integrateTimer_;
    AssetID injectCS_ = {};
    AssetID temporalCS_ = {};
    AssetID integrateCS_ = {};
    // Inject が確定させたグリッドの深度範囲。★テンポラル / 積分 / CPU 参照実装が同じ値を使う
    //   (食い違うとスライスの厚みがずれて透過率だけが静かに間違う)
    float gridNearZ_ = 0.0f;
    float gridFarZ_ = 0.0f;
    float lastJitter_ = 0.5f;
    bool lastHistValid_ = false;
    bool inited_ = false;
    bool orthoWarned_ = false; // 正射影のビューで毎フレーム WARN を出さないため
};

} // namespace mye
