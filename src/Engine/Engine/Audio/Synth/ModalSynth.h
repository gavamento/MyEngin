//====================================================================================
//                          ModalSynth.h
//  MyEngine/ 秋田蓮音                                                      09/16/2026
//                                          学習済み特徴 → モード集合 → PCM (Deep-Modal 合成器)
//====================================================================================
#pragma once
#include <cstdint>

#include "Engine/Engine/Audio/Playback/AudioClip.h"
#include "Engine/Engine/Modal/ModalTypes.h"

namespace mye {

// Deep-Modal (ACM MM 2020, Jin et al.) の後処理 + 合成を担う純関数の対
// (I/O もデバイスも World も踏まない)。ここは「特徴 + 力 + 材質 → PCM」の 2 段だけで、
// 推論は ModalInferenceBackend、衝突からの差し込みと再生制御は AudioSourceSystem が持つ

// 1 発の衝突音を表す「モード集合」。BuildModes の出力であり ModalSynthRender の入力。
// count ≤ kModalBands (1 帯域につき生存できるモードは最大 1 本)
struct ModalModeSet {
    int32_t count = 0;
    float freqHz[kModalBands] = {};
    float amp[kModalBands] = {};
    float decay[kModalBands] = {}; // 指数減衰率 [1/s]
    // 接触瞬間の広帯域トランジェント (2 極 LPF 付き減衰ノイズ)。
    // transientAmp <= 0 で無効 (単体テストの純音検証や既存呼び出しと互換)
    float transientAmp = 0.0f;
    float transientDecay = 180.0f;     // [1/s] (約 5〜15 ms で減衰する打撃の芯)
    float transientCutoffHz = 3500.0f; // 2 極 LPF のカットオフ [Hz]
    uint64_t transientSeed = 0;        // 決定論的ノイズ用シード
};

// BuildModes に渡す材質・サイズパラメータ (純関数に保つため、PhysMat ではなく値だけを渡す)
struct ModalPostParams {
    float young = 0.0f;         // Pa。0 = 参照材質のまま (σ1 = 1)
    float density = 1000.0f;    // kg/m^3
    float sizeL = 0.3f;         // m (対象の代表長さ、AABB の最長辺相当)
    float alpha = 0.0f;         // Rayleigh 減衰の質量項 [1/s]
    float beta = 0.0f;          // Rayleigh 減衰の剛性項 [s]
    float maskThreshold = 0.0f; // ≤0 はヘッダ既定 (hdr.maskThreshold) を使う
    float gain = 1.0f;
    // Mel 固定帯域中心の格子感を崩すための決定論的デチューン用シード。
    // 0 = デチューン無し (帯域中心をそのまま使う。スケール則の厳密検証と互換)
    uint64_t detuneSeed = 0;
};

// PCM の可聴下限 (1/32768 = int16 の 1 LSB 相当)。これを下回るモードは鳴らさず、
// クリップ長 (ModalClipSeconds) もこれを基準に「聞こえなくなるまで」を切る
constexpr float kModalTailAmp = 1.0f / 32768.0f;

// ModalSynthRender の固定サンプルレート (出力は mono / int16)
constexpr int kModalSampleRate = 44100;

// 特徴マップ 1 cell + 接触の力ベクトル (ローカル軸) + 材質パラメータ → 鳴らすモード集合。
// 手順 1-7 (番号は ModalSynth.cpp のコメント) をこの順で行う。純関数、乱数不使用
void BuildModes(const ModalCellFeature& feature, const float k[3], const DmNetHeader& hdr,
                const ModalPostParams& post, ModalModeSet& out);

// モード集合から合成に必要な長さ [s] を決める。
// T = clamp(max_i ln(a_i / kModalTailAmp) / c_i, 0.05, 2.0)
float ModalClipSeconds(const ModalModeSet& modes);

// モード集合 → PCM (mono / 44100 / int16)。2 次再帰共振器を kModalBands 本まで加算し、1ms の線形
// アタックと tanh ソフトクリップ (|x| > 0.8 のみ) を経て量子化する。同じ入力はビット単位で同じ結果
void ModalSynthRender(const ModalModeSet& modes, AudioClip& out);

} // namespace mye
