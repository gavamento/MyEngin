//====================================================================================
//                          AcousticDebugDraw.h
//  MyEngine/ 秋田蓮音                                                      09/01/2026
//                                          音響の場のデバッグ可視化（波面／占有／音源／聴者）
//====================================================================================
#pragma once
#include <vector>

namespace mye {

class World;
class AcousticField;
struct DebugLineCmd;

// ---- 音響デバッグ可視化 (M65b) ----
// 背景: docs/history/audio-acoustic-ui-script.md「Acoustic/AcousticDebugDraw.h」
// Physics\PhysicsDebugDraw.h と同じ型 (World と場を読むだけ / 出力は debugLines への一方通行 /
// トグルはグローバル 1 個)。トグルも出力も sim 状態ではない (.rep に影響しない、既定 off)。
struct AcousticDebugFlags {
    bool frontier = false;   // 今の波面のセル。各セルから親の方角へ短い線 (回り込みの向き)
    bool occupancy = false;  // 占有セルのうち開セルに面しているものだけ十字
    bool waveOrigin = false; // 音源セルの大きい十字 (音色で色分け)
    bool listener = false;   // 聴者の十字 + 最後に聞いた位置への線
    bool bounds = false;     // ボリュームの AABB ワイヤ (壁より高いと波が壁を飛び越える、の目視用)
    bool Any() const { return frontier || occupancy || waveOrigin || listener || bounds; }
};

AcousticDebugFlags& GetAcousticDebugFlags();

// 線を out へ追記する (クリアは TickRunner が tick 頭で 1 回)。ボリュームが無ければ何もしない。
// 出力量は cap で頭打ち (128x32x128 の占有を全部描くと 150 万本になる)
void BuildAcousticDebugLines(World& world, const AcousticField& field,
                             const AcousticDebugFlags& flags, std::vector<DebugLineCmd>& out);

} // namespace mye
