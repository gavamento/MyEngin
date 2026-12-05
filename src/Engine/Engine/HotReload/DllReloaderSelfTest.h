#pragma once

namespace mye {

// GameLogic.dll の書き込み完了プローブ (ProbeWritable / WaitUntilWritable) の回帰テスト。
// 2 プロセス同時起動でのプローブ衝突と、「ロードできない DLL は書き直されるまで再試行しない」契約を固定する
// 背景: docs/history/physics-replay.md「SelfTest — 試験の組み方の理由」
bool RunDllReloaderSelfTest();

} // namespace mye
