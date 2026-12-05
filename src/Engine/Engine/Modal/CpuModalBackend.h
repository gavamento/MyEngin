//====================================================================================
//                          CpuModalBackend.h
//  MyEngine/ 秋田蓮音                                                      09/16/2026
//                                          Deep-Modal 推論の CPU 実装 (im2col + ブロック GEMM)
//====================================================================================
#pragma once
#include <vector>

#include "Engine/Engine/Modal/ModalInferenceBackend.h"

namespace mye {

// Conv3d/ConvTranspose3d の出力空間サイズ (PyTorch の F.conv3d / F.conv_transpose3d と同じ式)。
// selftest が「素朴な参照実装」を組み立てるときにも使う
void Conv3dOutSize(int d, int h, int w, int k, int stride, int pad, int& outD, int& outH, int& outW);
void ConvTranspose3dOutSize(int d, int h, int w, int k, int stride, int pad, int outPad, int& outD,
                            int& outH, int& outW);

// 実行時 AVX2+FMA 検出 (結果はプロセス内でキャッシュ)。グローバルの /arch は SSE2 のままで、
// false の機種では useAvx2=true を渡してもスカラー経路へ自動縮退する
bool ModalCpuDetectAvx2Fma();
// 既定のワーカースレッド数 = min(4, max(1, hardware_concurrency-1)) (焼きは裏で走るので全コアは使わない)
int ModalCpuDefaultThreadCount();

// 生の Conv3d / ConvTranspose3d カーネル (im2col + 4x4 ブロック GEMM)。
// 入出力は [C, D, H, W] (W が最内。VoxelGrid / モデル出力と同じ x-最内規約) の平坦配列。
// weight は Conv3d が [cout,cin,k,k,k]、ConvTranspose3d が [cin,cout,k,k,k]
// (PyTorch のテンソル形状そのまま、C 順)。dst は呼び出し側が out*outD*outH*outW 分確保する。
// selftest が素朴 6 重ループとの照合に直接叩く低レベル API。
//
// useAvx2 / maxThreads (M76e2) は最適化スイッチ。既定値 (false, 0) は単一スレッド・SIMD 無しで、
// ModalSelfTest の素朴実装照合 (許容 1e-6) はこの既定値で呼ぶ。
// ★分割は出力側 (GEMM の N 次元 / im2col の行) だけ。リダクション (K 次元の総和順) は 1 スレッドが
//   0..K-1 を固定順で計算しきる = maxThreads をいくつに変えても同じビット列が出る
void Conv3dRaw(const float* src, int cin, int d, int h, int w, const float* weight,
              const float* bias, int cout, int k, int stride, int pad, float* dst, int outD,
              int outH, int outW, bool useAvx2 = false, int maxThreads = 0);
void ConvTranspose3dRaw(const float* src, int cin, int d, int h, int w, const float* weight,
                        const float* bias, int cout, int k, int stride, int pad, int outPad,
                        float* dst, int outD, int outH, int outW, bool useAvx2 = false,
                        int maxThreads = 0);

// CPU 推論バックエンド。RunsOnWorkerThread() == true (ModalSoundLibrary の焼きワーカーが Infer() を呼ぶ)。
// ★再入を想定しない (ModalSoundLibrary のジョブキューは 1 度に 1 件。BakeSync と同時には走らない)
class CpuModalBackend : public ModalInferenceBackend {
public:
    const char* Name() const override
    {
        return "cpu";
    }
    bool RunsOnWorkerThread() const override
    {
        return true;
    }
    bool Prepare(const DmNet& net, std::string* err) override;
    bool Infer(const modal::VoxelGrid& in, std::vector<float>& out192x4096, std::string* err) override;

    // 計測 / selftest 用: AVX2 対応機でもスカラー経路を強制する。既定 false = 実行時検出に従う。
    // 明示呼び出しが無ければ環境変数 MYE_MODAL_FORCE_SCALAR=1 も見る
    void SetForceScalar(bool force)
    {
        forceScalar_ = force;
    }
    // 計測用: ワーカースレッド数を上書きする (0 = 強制直列、負値 = 既定 または環境変数 MYE_MODAL_THREADS)。
    // ここを変えても .msfm はバイト一致する
    void SetThreadCountOverride(int n)
    {
        threadOverride_ = n;
    }
    int EffectiveThreadCount() const;
    // 実際に AVX2 経路を使うか (forceScalar_ が立っていない && ハードウェアが対応)
    bool UsingAvx2() const;

private:
    struct PreparedOp {
        DmNetOp op;
        std::vector<float> weight; // Conv3d/ConvTranspose3d のみ (ReLU/Add は空)
        std::vector<float> bias;
    };
    DmNetHeader header_;
    std::vector<PreparedOp> ops_;
    uint32_t bufferCount_ = 0;
    bool forceScalar_ = false;
    int threadOverride_ = -1;
};

} // namespace mye
