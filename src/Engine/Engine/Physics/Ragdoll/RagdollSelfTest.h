#pragma once

namespace mye {

// ラグドール (M60g1) の自己テスト。D3D もウィンドウも作らない。
// スケルトンは実アセットを使わず、3 骨の直鎖を試験内で組んで SkinnedModelLibrary に登録する
// (見たいのは「剛体 → 骨の逆駆動」。ローダは PartSelfTest の担当)
// 背景: docs/history/physics-replay.md「Physics/Ragdoll/RagdollSelfTest.cpp — 各節が固定しているものの背景」
bool RunRagdollSelfTest();

} // namespace mye
