#pragma once
#include <cstdint>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include <DirectXMath.h>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Renderer/Device/GpuTimer.h"
#include "Engine/Renderer/PostFx/ProjectEffectRunner.h"  // M78b: ユーザーポスト実行
#include "Engine/Renderer/Compute/ProjectComputeRunner.h" // M78d: ユーザーコンピュート実行
#include "Engine/Renderer/Device/RenderTexture.h"
#include "Engine/Renderer/Passes/TaaPass.h" // M55d: チェーン先頭の TAA (履歴は viewKey 別に持つ)

namespace mye {

class GraphicsDevice;
class ShaderManager;
struct RenderView; // M43b: Resolve へのシーン情報供給口 (RenderTypes.h)

// HDR ポストプロセス (M16)。シーンを R16G16B16A16F の中間ターゲットへ描画させ、
// 最後にトーンマップ (+ ブルーム / FXAA) でフルスクリーン解決して LDR 出力する。
// 描画専用でワールドハッシュには一切関与しない (RenderQueue と同じく sim 非対象)。
class PostProcess {
public:
    struct Settings {
        int tonemap = 1;             // 0=passthrough 1=ACES 2=Reinhard
        float exposure = 1.0f;       // トーンマップ前の露出倍率
        float bloomThreshold = 1.0f; // ブルーム bright-pass しきい値 (輝度)
        float bloomIntensity = 0.6f; // 合成強度 (0 で無効)
        bool bloom = true;
        bool fxaa = true;
        // linear→sRGB OETF。M38a でリニアパイプライン (sRGB テクスチャデコード +
        // authored 色の CPU 変換) が揃ったので既定 ON。
        // 制限: enablePostFx=false (HDR 配管バイパス) 時は OETF も掛からない (ガンマ補正の無い見た目)
        bool applyGamma = true;
        // ---- M32d: 追加ポスト効果 (既定 = 無効 = 従来の見た目) ----
        float chromAberration = 0.0f;   // 色収差 (UV スケール、0=off)
        float vignetteIntensity = 0.0f; // 周辺減光 (0=off)
        float vignetteRadius = 0.75f;   // 減光開始半径 (0..1)
        float saturation = 1.0f;        // 彩度 (1=変化なし)
        float contrast = 1.0f;          // コントラスト (1=変化なし)
        DirectX::XMFLOAT4 colorFilter = { 1.0f, 1.0f, 1.0f, 1.0f }; // 乗算カラーフィルタ
        // ---- M43b: スクリーンスペースゴッドレイ (既定 = 無効 = 従来の見た目) ----
        float godrayIntensity = 0.0f; // 空マスクの明るさ倍率 (0=off)
        float godrayDecay = 0.95f;    // 放射ブラーのタップ毎減衰 (0..1)
        // ---- M44a: カラーグレーディング LUT (既定 = 無効)。256x16 ストリップ (16 スライス)。
        //      lutSRV は render-only: RenderSystem がマージ後に lutTexture から解決して埋める
        //      (シリアライズ/比較対象は AssetID のみ) ----
        AssetID lutTexture = {};
        float lutIntensity = 0.0f; // 0=off / 1=LUT 全適用
        ID3D11ShaderResourceView* lutSRV = nullptr;
        // ---- M44b: 自動露出 (既定 = 無効)。輝度ヒストグラム CS → 露出倍率 (GPU 内完結) ----
        int autoExposure = 0;  // 0=off 1=on
        float aeSpeed = 3.0f;  // 適応速度 (1/s)
        float aeMin = 0.25f;   // 露出倍率の下限
        float aeMax = 4.0f;    // 上限
        // Settings 専用 (Merge は base 維持 — applyGamma と同じ扱い)。
        // EngineLoop が --replay-verify/--replay-record/--screenshot 時に true にし、
        // 適応を 1 フレーム収束させて決定的スクショを成立させる
        bool aeInstant = false;
        // ---- M44c: 被写界深度 (既定 = 無効)。CoC + 半解像度 gather ----
        float dofFocusDistance = 10.0f; // 焦点距離 (ビュー空間 z)
        float dofFocusRange = 5.0f;     // 焦点面から CoC が最大に達するまでの距離
        float dofMaxRadius = 0.0f;      // 最大ボケ半径 (フル解像度 px、0=off)
        // ---- M44d: カメラモーションブラー (既定 = 無効)。深度再投影方式 ----
        float motionBlurIntensity = 0.0f; // ブラー量スケール (0=off、SceneView は強制 0)
        float mbMaxPixels = 16.0f;        // 速度クランプ (px、スミアの暴走防止)
        // ---- M55d: TAA (既定 = 無効)。**Deferred のみ** (画面速度が GBuffer RT4 にしかない) ----
        // 有効化の判定は RenderSystem 側にもある — カメラジッタと TAA は必ず同時に
        // on/off しないと画面が半ピクセル揺れるだけになるため (RenderView::taaEnabled)
        int taaOn = 0;            // 0=off 1=on
        float taaFeedback = 0.9f; // 履歴の残し率 [0,0.95]
    };

    // サイズ別の中間ターゲット群 (フルスクリーン HDR シーン + 半解像度ブルーム ping-pong)。
    struct Target {
        uint64_t key = 0;      // (width<<32)|height
        RenderTexture scene;   // フル解像度 HDR (color のみ。depth はシーン側 target.dsv を共有)
        RenderTexture bloomA;  // 半解像度ブルーム (bright/最終)
        RenderTexture bloomB;  // 半解像度 ping-pong
        RenderTexture ldr;     // FXAA 用の LDR 中間 (トーンマップ結果、fxaa 有効時のみ使用)
        RenderTexture distort; // M42d: 歪みバッファ (フル解像度 R16G16F、UV オフセット加算先)
        RenderTexture godA;    // M43b: ゴッドレイ (半解像度 FP16。bloomA/B は bloom 結果保持中のため流用不可)
        RenderTexture godB;    // M43b: 放射ブラー ping-pong
        RenderTexture sceneB;  // M44c: DoF (/M44d MB) の書き先 — 実行後は bloom/tonemap がこちらを読む
        RenderTexture dofA;    // M44c: プリフィルタ結果 (半解像度、rgb=色 a=符号付き CoC)
        RenderTexture dofB;    // M44c: ギャザー結果 (半解像度)
        // ---- M78b: ユーザーポスト ping-pong バッファ ----
        // BeforeTonemap 用 HDR ping-pong (spec §4.1 挿入点)
        RenderTexture userPostA; // R16G16B16A16_FLOAT (フル解像度)
        RenderTexture userPostB; // R16G16B16A16_FLOAT (フル解像度)
        // AfterTonemap 用 LDR 中間バッファ (最終 dst への出力前に使う)
        RenderTexture userPostLdr; // R8G8B8A8_UNORM (フル解像度)
        // ---- M44b: 自動露出 (ヒストグラム 256 bin + 露出倍率 1 要素、GPU 常駐) ----
        // Resolve 時に viewKey に対応する履歴を参照する。解像度キャッシュには所有させない。
        Microsoft::WRL::ComPtr<ID3D11Buffer> histBuf;
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> histUAV;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> histSRV;
        Microsoft::WRL::ComPtr<ID3D11Buffer> exposureBuf;
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> exposureUAV;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> exposureSRV;
    };

    bool Init(GraphicsDevice& device, ShaderManager& shaders);
    bool IsReady() const { return ready_; }

    // このサイズの中間ターゲット群を取得/生成する (サイズ別 LRU キャッシュ)。
    Target* Acquire(GraphicsDevice& device, int width, int height);

    // t.scene を解決して dst へ書く (ブルーム → ゴッドレイ → トーンマップ → FXAA)。dst は LDR。
    // view (M43b): depthSRV/太陽/view/proj の供給口 (M44 の DoF/モーションブラーもここから取る)。
    // distortionActive (M42d): このフレーム歪みパーティクルが t.distort に描かれたとき true
    // -> トーンマップのシーンサンプル UV に t.distort をオフセット加算する
    // runner (M78b): ユーザーポスト (BeforeTonemap/AfterTonemap)。nullptr で従来挙動と同一
    // computeRunner (M78d): ユーザーコンピュート (BeforeTonemap/AfterTonemap)。nullptr で従来挙動と同一
    void Resolve(GraphicsDevice& device, ShaderManager& shaders, Target& t,
                 ID3D11RenderTargetView* dst, int width, int height, const Settings& s,
                 const RenderView& view, bool distortionActive = false,
                 ProjectEffectRunner* runner = nullptr,
                 ProjectComputeRunner* computeRunner = nullptr);

    // M44d: 直近の Resolve の GPU 時間 (ms)。ProfilerWindow の "postfx" 行が表示する。
    // 複数ビュー解決時は最後に完了した計測値
    float ResolveGpuMs() const { return resolveTimer_.Milliseconds(); }

private:
    // sceneSRV から bright-pass → 分離ガウスブラーを行い、結果を t.bloomA (半解像度) に残す。
    // sceneSRV は t.scene または DoF 実行後の t.sceneB (M44c)。
    // aeActive = RunAutoExposure が今フレーム実行済み (bright-pass のしきい値判定が
    // t.exposureSRV を読むため、呼び出しは必ず RunAutoExposure の後にすること)
    void RunBloom(GraphicsDevice& device, ShaderManager& shaders, Target& t, const Settings& s,
                  ID3D11ShaderResourceView* sceneSRV, bool aeActive);
    // M44c: プリフィルタ → 円盤ギャザー → 合成で t.sceneB を作る。
    // 実行しなかった (radius 0 / depthSRV 無し / シェーダ未コンパイル) 場合は false。
    // M55d: 入力は t.scene 固定ではなく sceneSRV (TAA が走ったらその出力になる)
    bool RunDof(GraphicsDevice& device, ShaderManager& shaders, Target& t, const Settings& s,
                const RenderView& view, ID3D11ShaderResourceView* sceneSRV);
    // M43b: 空マスク → 太陽へ向けた放射ブラー ×2 を行い、結果を t.godA (半解像度) に残す。
    // 実行しなかった (intensity 0 / 太陽が背面・画面外 / depthSRV 無し等) 場合は false
    bool RunGodray(GraphicsDevice& device, ShaderManager& shaders, Target& t, const Settings& s,
                   const RenderView& view);
    // M44b: 輝度ヒストグラム収集 → 縮約 CS で t.exposureBuf[0] を更新する。
    // 実行しなかった (off / CS 未コンパイル / バッファ無し) 場合は false
    bool RunAutoExposure(GraphicsDevice& device, ShaderManager& shaders, Target& t,
                         const Settings& s, ID3D11ShaderResourceView* sceneSRV);
    // M44d: 深度再投影モーションブラー (inputSRV → dst)。
    // 実行しなかった (off / prevViewProj 無効 / depthSRV 無し) 場合は false
    bool RunMotionBlur(GraphicsDevice& device, ShaderManager& shaders, const Settings& s,
                       const RenderView& view, ID3D11ShaderResourceView* inputSRV,
                       RenderTexture& dst);

    GraphicsDevice* device_ = nullptr;
    bool ready_ = false;

    AssetID tonemapShader_ = {};
    AssetID brightShader_ = {};
    AssetID blurShader_ = {};
    AssetID fxaaShader_ = {};
    AssetID magentaShader_ = {}; // M78b: ユーザーポスト失敗時の代替
    AssetID blitShader_    = {}; // M78d: AfterTonemap CS+ポスト 0 件時の LDR→dst コピー
    AssetID godrayMaskShader_ = {}; // M43b
    AssetID godrayBlurShader_ = {};
    AssetID histCS_ = {}; // M44b
    AssetID histReduceCS_ = {};
    AssetID dofPrefilterShader_ = {}; // M44c
    AssetID dofGatherShader_ = {};
    AssetID dofCompositeShader_ = {};
    AssetID motionBlurShader_ = {}; // M44d
    TaaPass taa_;                   // M55d (遅延ではなく Init で一緒に立ち上げる)

    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_;     // PostFx CB (tonemap)
    Microsoft::WRL::ComPtr<ID3D11Buffer> brightCB_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> blurCB_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> fxaaCB_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> godrayMaskCB_; // M43b
    Microsoft::WRL::ComPtr<ID3D11Buffer> godrayBlurCB_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> histCB_; // M44b
    Microsoft::WRL::ComPtr<ID3D11Buffer> aeReduceCB_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> dofCB_; // M44c (3 パス共通)
    Microsoft::WRL::ComPtr<ID3D11Buffer> mbCB_;  // M44d
    GpuTimer resolveTimer_; // M44d: Resolve 全体の GPU 時間
    Microsoft::WRL::ComPtr<ID3D11SamplerState> linearClamp_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthDisabled_;
    Microsoft::WRL::ComPtr<ID3D11BlendState> blendOff_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterizer_;

    std::vector<Target> cache_; // サイズ別 (LRU、上限あり)
    struct ExposureHistory {
        Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
        uint32_t lastSerial = 0;
        bool hasLast = false;
    };
    ExposureHistory exposure_[4]; // viewKey 0 は持続しないプレビュー、1..3 はビュー別
};

struct CameraPostFxComponent;

// カメラ別ポストプロセス (M29e): base (グローバル設定) に CameraPostFxComponent の値を
// 上書きした Settings を返す純関数 (selftest 対象)。applyGamma は base のまま維持する
PostProcess::Settings MergeCameraPostFx(const PostProcess::Settings& base,
                                        const CameraPostFxComponent& comp);

// MergeCameraPostFx の逆向き: グローバル設定 s と同じ見た目になる CameraPostFxComponent を作る
// (MergeCameraPostFx(s, 戻り値) は s と同じ値になる)。ルック窓が、CameraPostFx の無いカメラの試しの初期値に使う。
// Settings に無い項目 (SSAO / SSR / フロクセル / fxStack) は既定値のまま (呼び出し側が必要なら足す)
CameraPostFxComponent CameraPostFxFromSettings(const PostProcess::Settings& s);

} // namespace mye
