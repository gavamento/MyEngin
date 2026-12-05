#pragma once
#include <vector>

namespace mye {

class World;
class XpbdBackend;
struct SolidContact;
struct DebugLineCmd;

// ---- 物理デバッグ可視化 (M59e) ----
// 背景: docs/history/physics-replay.md「Physics/Rigid/PhysicsDebugDraw.h / PhysicsDebugDraw.cpp」
// 接触点・接触法線・法線インパルスの強さ・剛体の速度を線として吐く。出力先は EngineLoop の
// debugLines (スクリプトの DebugDrawLine と同じレーン = GameView にも出る)。
// トグルも出力も sim 状態ではない (ON/OFF の並走ハッシュ一致は PhysicsSelfTest が固定)
struct PhysicsDebugFlags {
    bool contacts = false;   // 接触点の十字 + 法線
    bool impulses = false;   // 法線インパルスの強さを法線の長さに乗せる (contacts と併用)
    bool velocities = false; // 剛体の速度ベクトル
    // M60a: 関節のアンカー 2 点 + それを結ぶ「ずれ」の線 + 軸。線が積まれるのは Play 中だけ
    // (編集中の authoring 用には SceneViewWindow のギズモが別にある)
    bool joints = false;
    // M60'c: 変形体 (ロープ等)。粒子を結ぶ拘束の線 + ピン留め粒子の十字 (XpbdBackend の池を読む)
    bool deform = false;
    bool Any() const { return contacts || velocities || joints || deform; }
};

PhysicsDebugFlags& GetPhysicsDebugFlags();

// contacts (key 昇順) と剛体から線を out へ追記する。out のクリアは呼び出し側
// (TickRunner が tick 頭で 1 回)。World は読むだけ。
// 呼ぶ場所は TransformSystem の後 (速度ベクトルの根元に当 tick のワールド位置が要る)。
// xpbd (M60'c): deform フラグの線源。null なら変形体は描かない
void BuildPhysicsDebugLines(World& world, const std::vector<SolidContact>& contacts,
                            const PhysicsDebugFlags& flags, std::vector<DebugLineCmd>& out,
                            const XpbdBackend* xpbd = nullptr);

} // namespace mye
