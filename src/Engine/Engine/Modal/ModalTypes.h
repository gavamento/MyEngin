//====================================================================================
//                          ModalTypes.h
//  MyEngine/ 秋田蓮音                                                      09/16/2026
//                                          Deep-Modal の共有定数と POD 型 (voxel/特徴/ネット)
//====================================================================================
#pragma once
#include <cmath>
#include <cstdint>

namespace mye {

// ---- Deep-Modal 共有定数 (check_rules.ps1 の $constGroups が Python の layout.py と照合する) ----
// ★1 行 1 定数の形を崩さない (正規表現 `constexpr\s+int\s+kXxx\s*=\s*(\d+)` で拾う)
constexpr int kModalVoxelN = 32;    // ボクセルグリッドの一辺 (32^3 = 32768 voxel)。ネット入力
constexpr int kModalMapN = 16;      // 特徴マップの一辺 (16^3 = 4096 cell)。ネット出力
constexpr int kModalBands = 32;     // Mel 帯域数 (100..10000 Hz を 32 帯域に等分)
constexpr int kModalChannels = 192; // ネット出力チャンネル数 (力軸 3 × (mask 32 + amp 32))
constexpr int kModalVoxelPad = 1;   // flood-fill 用の外周パディング (層数)

// ---- 特徴マップ 1 cell 分 (ネット出力の生値) ----
// fp16 → float への変換は済んでいる (.msfm はディスク上 fp16。ローダが展開してから BuildModes へ渡す)
struct ModalCellFeature {
    float v[kModalChannels] = {};
};

// チャンネル配置: j = 力軸 (0=x, 1=y, 2=z)、i = 帯域 (0..31)。
// mask はシグモイド前の logit、amp は log-amp 正規化値 (0..1、手順 2 で ln へ戻す)
constexpr int MaskCh(int j, int i)
{
    return j * 64 + i;
}
constexpr int AmpCh(int j, int i)
{
    return j * 64 + 32 + i;
}

// .dmnet ヘッダの値の入れ物。★ファイルの物理レイアウトとしてこの構造体を memcpy しない
// (ローダ DmNet.cpp がフィールド単位で読む)
struct DmNetHeader {
    uint32_t magic = 0x544E4D44u; // リトルエンディアンで読むと "DMNT" に見える値
    uint32_t version = 1;
    uint32_t opCount = 0;
    uint32_t bufferCount = 0;
    // inN/outN/bands/channels は「そのネットが要求する値」。実際の反復回数はコンパイル時定数
    // (kModalVoxelN 等) 側を使い、食い違えばローダが拒否する
    int32_t inN = kModalVoxelN;
    int32_t outN = kModalMapN;
    int32_t bands = kModalBands;
    int32_t channels = kModalChannels;
    float fMinHz = 100.0f;
    float fMaxHz = 10000.0f;
    float logAmpMin = 0.0f; // 手順 2: ln(amp) の正規化下限
    float logAmpMax = 0.0f; // 同上限 (実データは export.py が統計から決めた非退化値を書く)
    float ampScale = 1.0f;
    float maskThreshold = 0.5f; // ModalSound.maskThreshold ≤ 0 のときに使う既定しきい値
    // ---- 参照材質 (アルミ相当)。ここの既定値は .dmnet を読む前の初期値で、実行時はロード済みヘッダの
    // 値で上書きされる。値の正本は tools/deepmodal/layout.py (REF_YOUNG 等)、経緯は ADR-020 決定 7 ----
    float refYoung = 7.0e10f;
    float refDensity = 2700.0f;
    float refPoisson = 0.33f; // FEM 参照用メタデータ。BuildModes は読まない
    float refSizeL = 0.6f;
    float refAlpha = 6.0f;
    float refBeta = 1.0e-7f;
    float bandCenterHz[kModalBands] = {}; // MelBandCenters() で埋める (32 帯域の中心 Hz)
    uint64_t weightsHash = 0; // FNV-1a (export.py が計算)
    uint32_t paramCount = 0;
    uint32_t reserved = 0;
};

// Mel(100Hz..10000Hz) を kModalBands 帯域に等分し、各帯域の中心 (区間中点の逆変換) を返す。
// mel(f) = 2595*log10(1+f/700)。Python (compact.py) との二重実装で、selftest が 1e-2 Hz で照合する。
// ★実行時はこの関数ではなくヘッダの bandCenterHz[32] を使う (Python が焼いた値が正本)
inline void MelBandCenters(float out[kModalBands])
{
    auto melOf = [](double f) { return 2595.0 * std::log10(1.0 + f / 700.0); };
    auto invMel = [](double m) { return 700.0 * (std::pow(10.0, m / 2595.0) - 1.0); };
    const double melMin = melOf(100.0);
    const double melMax = melOf(10000.0);
    for (int i = 0; i < kModalBands; ++i) {
        const double m0 = melMin + (melMax - melMin) * (static_cast<double>(i) / kModalBands);
        const double m1 = melMin + (melMax - melMin) * (static_cast<double>(i + 1) / kModalBands);
        out[i] = static_cast<float>(invMel(0.5 * (m0 + m1)));
    }
}

} // namespace mye
