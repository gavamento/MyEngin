#pragma once
#include <cstdint>

#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

class Scene;
struct SkinnedModel;

// ---- ラグドール生成器 (M60g2) ----
// 背景: docs/history/engine-core.md「RagdollBuilder.h — 置き場所 (M60i)」「RagdollBuilder.h — Options の既定値」
// スケルトンの形から「M60g1 が駆動できる階層」を 1 回きり組み立てる (sim には何も足さない)。
// 生成した階層は replay 6 ペア目の被写体
//
//   Skin (SkinnedMesh + Ragdoll(active=false))
//    ├ <骨名>            Part(joint) / PartBounds / Rigidbody(compoundColliders) / Joint(Cone)
//    │  └ <骨名>_Shape   Collider(capsule)
//    └ ...
//
// カプセルが 2 段なのは、ColliderComponent が center も rotation も持たないため。
// 「骨の中点へ平行移動 + Y を骨方向へ回す」は子 (_Shape) の LocalTransform が持つ (複合コライダー)。
//
// ★同じスケルトンからは毎回ビット同一の階層を出す。骨の走査は joints の index 昇順、子が複数ある骨は
//   index 昇順で最初に見つかる長さのある子へ伸ばす。浮動小数の式の形も変えない。
// ★部位の LocalTransform は DecomposeRowMajorTRS (PartFollowSystem と共有) で作る。追従システムが
//   バインドポーズで書く値とビット一致していないと、Play を押した瞬間にラグドールが飛ぶ
namespace ragdoll_build {

struct Options {
    // カプセル半径 = 骨長 × これ。0.5 を超えると球に潰れる (害は無い)
    float radiusRatio = 0.22f;
    // カプセル全高 = 骨長 × これ。骨の中央に置く (両端の関節に隙間が空く)。
    // ★1.0 にしない (隣り合う骨が必ず食い込み、ラグドールが永久に眠らない)
    float lengthRatio = 0.8f;
    // 生成した Cone 関節で「親子の骨どうしの接触」を切る (M60j / M60k)。切るのは直接繋がった 1 ペアだけ。
    // ★立てても substeps の要求は下がらない (16 を 8 へ落とさない)
    bool disableCollision = true;
    // これ未満の長さしか取れない骨は部位を作らない (長さ 0 の骨にカプセルは張れない)。
    // 飛ばされた骨は Joint が「部位を持つ最も近い祖先」へ直接繋がる
    float minBoneLength = 1.0e-4f;
    // その rig の最長骨に対してこの比より短い骨は部位にしない (人体 rig なら手・足・指が落ちる)。
    // ★必須: 極端に細く軽い骨は永久に微振動し、ラグドール全体 (島) が眠らなくなる。
    // 落ちた骨は描画では親の骨に固定されて付いてくる
    float minBoneRatio = 0.25f;
    float density = 1000.0f; // 質量 = カプセル体積 × これ [kg/m^3]。既定は水
    // 半径の下限 = その rig の最長骨 × これ (理由は minBoneRatio と同じ。比なので cm 単位のモデルにも効く)
    float minRadiusRatio = 0.10f;
    float swingLimitDeg = 45.0f; // Cone の円錐半頂角
    float twistLimitDeg = 30.0f; // Cone のツイスト範囲 (±)
    // 生成する剛体の減衰。既定 (0.0 / 0.05) より強い (残留スピンを引きずると入眠しない)
    float linearDamping = 0.02f;
    float angularDamping = 0.20f;
};

// skin (SkinnedMeshComponent 持ち) の下にラグドール階層を生成し、作った部位の本数を返す。
// 0 = 何も作らなかった (骨が無い / 名前が空 or 64 バイト以上 / 長さが取れない)。
// 既に Ragdoll を持っていても部位は重ねて足す — 消すのは呼び側 (Undo) の仕事。
int Build(Scene& scene, EntityID skin, const SkinnedModel& model, const Options& opt = Options{});

// 生成される部位の本数を先に数える (メニュー項目の disable 判定用)。
// `Build` とまったく同じ選別を通すので、「押せたのに何も出ない」が起きない
int CountParts(const SkinnedModel& model, const Options& opt = Options{});

} // namespace ragdoll_build
} // namespace mye
