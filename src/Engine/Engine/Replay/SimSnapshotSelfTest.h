#pragma once

namespace mye {

// sim スナップショット (M52d) の自己テスト。
// 撮って壊して戻すとハッシュが戻ることに加え、ハッシュに出ない EntityID の世代 /
// freeIndices の LIFO 順 / アーキタイプ生成順まで固定する
// 背景: docs/history/physics-replay.md「Replay/CrashRingSelfTest.cpp / SimSnapshotSelfTest.cpp / WorldHasherSelfTest.cpp — 固定している壊れ方」
bool RunSimSnapshotSelfTest();

} // namespace mye
