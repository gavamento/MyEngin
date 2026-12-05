#pragma once

namespace mye {

// ネットセッション (UDP + 遅延ロックステップ) の回帰テスト (M52h)。
// 1 プロセス内で host / join をループバックで実際に繋いで回す (待受ポートは 0 = 任意)。
// 背景: docs/history/physics-replay.md「SelfTest — 試験の組み方の理由」
bool RunNetSelfTest();

} // namespace mye
