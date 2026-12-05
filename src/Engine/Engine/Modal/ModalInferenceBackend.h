//====================================================================================
//                          ModalInferenceBackend.h
//  MyEngine/ 秋田蓮音                                                      09/16/2026
//                                          Deep-Modal 推論バックエンドの抽象 (CPU/将来 GPU 共通)
//====================================================================================
#pragma once
#include <string>
#include <vector>

#include "Engine/Engine/Modal/DmNet.h"
#include "Engine/Engine/Modal/Voxelizer.h"

namespace mye {

// 推論バックエンドの抽象 (今は CPU 実装だけ。GPU Compute Shader 実装は差し込み口のみ)。
// 同じ fixture selftest を全バックエンドが通る想定 (許容誤差だけ違ってよい)。正本: docs/adr/ADR-020 決定 2
class ModalInferenceBackend {
public:
    virtual ~ModalInferenceBackend() = default;

    virtual const char* Name() const = 0; // "cpu" / "d3d11cs"

    // true: Infer をワーカースレッドで呼んでよい (CPU 実装)。
    // false: Infer はメインスレッド専用 (ModalSoundLibrary::Pump が 1 フレーム 1 ジョブで回す)
    virtual bool RunsOnWorkerThread() const = 0;

    // モデル差し替えごとに 1 回 (重みの展開など)。false を返したら Infer を呼ばない
    virtual bool Prepare(const DmNet& net, std::string* err) = 0;

    // 32^3 ボクセル → ネット出力 (192 チャンネル × 16^3 cell、[channel][cell] の
    // channel-major 順、cell index は modal::CellIndexOf と同じ = cx が最内)。
    // out192x4096 は実装が resize する (呼び出し側はサイズを保証しない)
    virtual bool Infer(const modal::VoxelGrid& in, std::vector<float>& out192x4096,
                       std::string* err) = 0;
};

} // namespace mye
