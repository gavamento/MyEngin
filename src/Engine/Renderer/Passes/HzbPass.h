#pragma once
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Renderer/Device/GpuTimer.h"

namespace mye {

class GraphicsDevice;
class ShaderManager;

// HZB = 階層 Z バッファ (min-Z ピラミッド)。M56c。
// ミップ n のテクセル 1 個 = 対応する画面領域の最も手前の深度。SSR (M56d) の光線行進の加速構造で、
// 目で確かめる口は DeferredPath の HZB 可視化 (--hzb-debug)。
// 背景: docs/history/renderer.md「HzbPass.h — テクスチャの持ち方と縮小の被覆」
//
// ★段ごとに SRV と UAV を 1 枚ずつ持つ。縮小中は必ず `mipSrv_[n-1]` を張る
//   (全ミップを覆う `srv_` を張ると同一サブリソースの読み書き二重バインドになる)。
// 深度は入力 (`RenderView::depthSRV`) と同じ非線形のデバイス深度 [0,1] (1.0 = 最遠。reversed-Z では
// ない)。線形化は消費者が `common.hlsli` の `LinearizeDepth` で行う

// 縮小の演算。Min = SSR 用 (最も手前)、Max = GPU オクルージョン用 (最も奥)。
// 段の作り方 (HzbReduceSpan の分割規則、3 テクセル読みの重なり) は両方で同じ (重なっても結果は変わらない)
enum class HzbReduceOp { Min, Max };

class HzbPass {
public:
    bool Init(GraphicsDevice& device, ShaderManager& shaders, HzbReduceOp op = HzbReduceOp::Min);
    void Shutdown();

    // depthSRV から min-Z ピラミッドを 1 段ずつ作る。false = 作れなかった
    // (消費者は SRV() の null で無効化される。毎フレーム走るので呼び出し側でログを撒かない)
    bool Build(GraphicsDevice& device, ShaderManager& shaders, ID3D11ShaderResourceView* depthSRV,
               int width, int height);

    // ピラミッド全段の SRV (null = まだ 1 度も作れていない)
    ID3D11ShaderResourceView* SRV() const { return srv_.Get(); }
    // ピラミッド本体 (selftest の読み戻し用)
    ID3D11Texture2D* Texture() const { return tex_.Get(); }
    int Width() const { return width_; }
    int Height() const { return height_; }
    int MipCount() const { return mipCount_; }
    // 直近の Build の GPU 時間 (ProfilerWindow 表示用)。作っていないフレームは前の値が残る
    float GpuMs() const { return timer_.Milliseconds(); }

private:
    bool EnsurePyramid(GraphicsDevice& device, int width, int height);

    Microsoft::WRL::ComPtr<ID3D11Texture2D> tex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv_; // 全ミップ (消費者用)
    std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> mipSrv_; // 段ごと (読む側)
    std::vector<Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView>> mipUav_; // 段ごと (書く側)
    Microsoft::WRL::ComPtr<ID3D11Buffer> cb_;
    AssetID reduceCS_ = {};
    GpuTimer timer_;
    int width_ = 0;
    int height_ = 0;
    int mipCount_ = 0;
};

// ---- 以下は純関数 (GPU も device も要らない)。HzbSelfTest が直接検査する ----

// hzb_reduce.cs.hlsl の numthreads (MYE_HZB_TG) と同一。check_rules.ps1 の規則 9 が一致を検査する
constexpr int kHzbThreadGroupSize = 8;

// width x height のピラミッドの段数 (1x1 まで数える)。0 以下なら 0。
// ★D3D11 が自動で作るミップ列の長さ (floor(log2(max(w,h))) + 1) と必ず同じにする
int HzbMipCount(int width, int height);

// 段 level の 1 辺の長さ。D3D のミップ規則そのもの (floor 半減・最小 1)
int HzbMipExtent(int base, int level);

// 縮小の被覆区間: 出力テクセル dstIndex が読むべき入力テクセルの範囲 [begin, end] (両端含む)。
//
// ★奇数辺 (例 15 → 7) を素朴に 2x2 で畳むと最後の 1 行 / 1 列がどの出力にも入らない
//   (SSR の光線が壁を貫通する)。区間を [i*src/dst, (i+1)*src/dst) の切り上げ側へ広げて取りこぼしを無くす。
// src == dst (ミップ 0 への素通しコピー) なら 1 テクセルに退化する = 1 本のシェーダで全段を回せる
void HzbReduceSpan(int dstIndex, int srcExtent, int dstExtent, int& begin, int& end);

} // namespace mye
