#pragma once

namespace mye {

// ワールドハッシュの 3 出口一致とフィールド単位ダンプ/差分 (M52a) の自己テスト。
// 全項目成功で true
// 背景: docs/history/physics-replay.md「Replay/CrashRingSelfTest.cpp / SimSnapshotSelfTest.cpp / WorldHasherSelfTest.cpp — 固定している壊れ方」
bool RunWorldHasherSelfTest();

} // namespace mye
