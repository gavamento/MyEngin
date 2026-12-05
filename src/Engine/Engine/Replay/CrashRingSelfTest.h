#pragma once

namespace mye {

// クラッシュ .rep のリングと、ハンドラ内で使う固定バッファ書式化の回帰テスト (M52f)
// 背景: docs/history/physics-replay.md「Replay/CrashRingSelfTest.cpp / SimSnapshotSelfTest.cpp / WorldHasherSelfTest.cpp — 固定している壊れ方」
bool RunCrashRingSelfTest();

} // namespace mye
