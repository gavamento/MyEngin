//====================================================================================
//                          ModalAudio.h
//  MyEngine/ 秋田蓮音                                                      09/16/2026
//                                          衝突接触 → Deep-Modal 一発再生への橋渡し (純関数 + POD)
//====================================================================================
#pragma once
#include <cstdint>
#include <vector>

#include <DirectXMath.h>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Engine/Audio/Playback/AudioClip.h"
#include "Engine/Engine/Audio/Playback/AudioSystem.h" // AudioSpatial
#include "Engine/Engine/Modal/ModalFeatureMap.h"
#include "Engine/Engine/Modal/ModalSoundLibrary.h" // ModalMeshRef (M76j)
#include "Engine/Engine/Modal/ModalTypes.h"
#include "Engine/Engine/Modal/Voxelizer.h" // modal::VoxelFrame

namespace mye {

class World;
struct SolidContact;    // Engine/Engine/Physics/Rigid/PhysicsSystem.h
struct ModalSoundComponent; // Engine/Core/Ecs/Components.h
struct PhysMat;          // Engine/Engine/Physics/Rigid/PhysMatLibrary.h

// 背景: docs/history/audio-acoustic-ui-script.md「Audio/ModalAudio.h / ModalAudio.cpp」
//
// ---- 衝撃力 → 圧縮された力積 (M76i)。設計と p の根拠の正本: docs/adr/ADR-020 決定 10 ----
//   C(J) = kImpactRefImpulse * (J / kImpactRefImpulse) ^ kModalImpulseExponent
// 基準は acoustic::kImpactRefImpulse (AcousticGrid.h) を流用する。C(J) は J = 基準で p に依らず恒等
// なので、p を変えても ampScale の較正は動かない。
// ★p を「--modal-demo が歪まない値」で選ばない。現実的な力積域 (0.35〜100 N・s) の音量差で選ぶ
constexpr float kModalImpulseExponent = 0.5f;

// C(J)。0 以下は 0 を返す (std::pow の定義域外を避ける)
float ModalImpulseCurve(float excessImpulse);

// Inspector 面打ちプレビューと --modal-face-probe が共有する既定衝撃力 [N・s]
constexpr float kModalPreviewDefaultImpulse = 15.0f;

// TickRunner の !ts.resim ブロックが今 tick の接触から積む 1 件。
// 接触点はワールド (AudioSpatial.position 用) と発音元ローカル (cell 選択用) の両方を持つ
struct PendingModalImpact {
    EntityID source = kNullEntity; // ModalSound を持つ側 (発音元)
    AssetID mesh = {};             // 解決済みの ModalMeshRef::id (単体ならメッシュ、合成ならパーツ列のハッシュ)
    float worldPoint[3] = {};      // 接触点 (ワールド)
    float localPoint[3] = {};      // 接触点 (発音元ローカル)
    float k[3] = {};               // C(J_excess) * nE_local (ローカル軸の力ベクトル、符号付き)
    float excessImpulse = 0.0f;    // J_excess = impulse - RestingImpulse。圧縮前の生の値 (ログ / UI 用)
    uint64_t tick = 0;
    uint64_t key = 0;              // SolidContact.key (デバッグ / 順序確認用)
};

// CollectModalImpacts / drain の累積統計 (終了時の summary と [modal] t= ログが参照する)。
// ★フィールドの追加は末尾のみ ([modal] summary の printf 表と 1 対 1)
struct ModalAudioStats {
    int32_t impacts = 0;    // キューから取り出した (= 検査した) 件数
    int32_t played = 0;
    int32_t notReady = 0;   // メッシュ未焼き (Missing/Baking/Failed) + NoModel をまとめて数える
    int32_t cooldown = 0;
    int32_t belowMin = 0;
    int32_t dropped = 0;    // PushModalImpact のキュー溢れ (kMaxPendingModalImpacts 超過)
    int32_t poolFull = 0;
    int32_t playFailed = 0;
    int32_t bakes = 0;      // --modal-sync-bake が実際に BakeSync を呼んだ回数
    float bakeMsTotal = 0.0f;

    float BakeMsAvg() const
    {
        return bakes > 0 ? bakeMsTotal / static_cast<float>(bakes) : 0.0f;
    }
};

// MakeModalShotPlay / drain の結果。Played 以外は 1 音も鳴らない (ログ行の r= がこの名前を出す)
enum class ModalShotResult : int32_t {
    Played = 0,
    NotReady = 1,   // メッシュのモーダル特徴が未焼き。wave がそのまま鳴る (段階移行)
    NoModel = 2,    // .dmnet 未ロード
    Cooldown = 3,   // ModalSoundComponent.cooldownTicks 以内の再発音
    BelowMin = 4,   // 全帯域が mask/振幅で落ちて 1 モードも残らない (k=0 を含む)
    PoolFull = 5,   // 32 スロットの回転プールが (ラウンドロビンで選んだ 1 本が) 再生中
    PlayFailed = 6, // AudioSystem::Play が無効ハンドルを返した (voice 枯渇 / suspend)
};

const char* ModalShotResultName(ModalShotResult r);

// cooldown 判定の純関数 (drain が呼ぶ)。everShot == false か cooldownTicks <= 0 なら常に false
inline bool ModalOnCooldown(bool everShot, uint64_t lastShotTick, int32_t cooldownTicks, uint64_t tick)
{
    if (!everShot || cooldownTicks <= 0) {
        return false;
    }
    return tick - lastShotTick < static_cast<uint64_t>(cooldownTicks);
}

// 衝突音 1 発の付帯情報 ([modal] ログ専用)
struct ModalShotInfo {
    int32_t cellX = 0, cellY = 0, cellZ = 0; // 実際に特徴を読んだ cell (無効なら最寄りへ丸め済み)
    int32_t modeCount = 0;
    float f0Hz = 0.0f;  // 生き残ったモードのうち最低帯域のもの
    float f1Hz = 0.0f;  // 同、最高帯域
    float peakDb = 0.0f; // 合成 PCM のピーク [dBFS] (VoicePolicy::LinearToDb)
    float lenSec = 0.0f; // ModalClipSeconds と同値
};

// 発音元の「焼く形」を解決する唯一の規則 (CollectModalImpacts / drain / ResolveWaveShotSound /
// Inspector プレビューが共有する。2 本目を書かない)。正本: docs/adr/ADR-020 決定 13
//   1. ModalSound.mesh が非空 → そのメッシュ単体
//   2. 子孫に MeshRenderer が無い → 自分の MeshRenderer.mesh 単体
//   3. 子孫に MeshRenderer がある → 自分 + 子孫のメッシュを発音元ローカル空間へ変換して合成 (M76j)。
//      除外する部分木: ModalSound / Rigidbody を持つ子孫、ActiveComponent.enabled == 0 の子孫。
//      スキン付きメッシュはバインド姿勢のまま入る
// ★相対行列は WorldMatrix の逆行列ではなく LocalTransform の連鎖から組む
//   (丸めの揺れで合成 ID が毎フレーム変わると焼き直しが暴れる)
ModalMeshRef ResolveModalMesh(World& world, EntityID e, const ModalSoundComponent& comp);

// メッシュのローカル AABB で最長の軸に対応するワールドスケール
// (σ3 の L_obj = ローカル最長辺 × この値 × sizeScale)。行ベクトル長で近似する
float ModalWorldScaleOfLongestAxis(const modal::VoxelFrame& frame,
                                   const DirectX::XMFLOAT4X4& worldMatrix);

// SolidContact (今 tick) から ModalSound を持つ側ごとに PendingModalImpact を作る純関数。
// contacts は key 昇順 (PhysicsSystem の出力規約) で、out もその順で埋まる。
// 両側が ModalSound を持てば両方積む (小 index 側 → 大 index 側の順)。
// 「載っているだけ」の判定は acoustic::RestingImpulse に委譲 (AcousticField::DrainImpacts と同じ 1 本)
void CollectModalImpacts(World& world, const std::vector<SolidContact>& contacts, float dt,
                         uint64_t tick, std::vector<PendingModalImpact>& out);

// 1 件の PendingModalImpact → PCM + AudioSpatial (cell 選択 → BuildModes → ModalSynthRender)。
// Inspector の面打ちプレビューもこれを呼ぶ (衝突の経路とプレビューで規則を分けない)。
// mat == null なら参照材質 (σ1 = σ2 = 1、c = cRef)。
// outSpatial の reverbSend は 0 のまま返す (呼び出し側が acOn のときだけ上書きする)。
// 返り値に NotReady は現れない (呼び出し側が Request() / BakeSync() の結果で先に弾く)
ModalShotResult MakeModalShotPlay(const ModalFeatureMap& featureMap, const DmNetHeader& hdr,
                                  const PendingModalImpact& impact, const ModalSoundComponent& comp,
                                  const PhysMat* mat, float worldScaleOfLongestAxis, AudioClip& outClip,
                                  AudioSpatial& outSpatial, ModalShotInfo* info);

} // namespace mye
