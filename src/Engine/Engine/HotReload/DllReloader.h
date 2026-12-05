#pragma once
#include <string>

namespace mye {

class ScriptHost;

// GameLogic.dll のリロード制御 (engine_spec.md 8.4)。
// 背景: docs/history/physics-replay.md「HotReload/DllReloader.cpp」
//   1. ビルド出力 (bin\x64\{cfg}\GameLogic.dll) のタイムスタンプをポーリング
//   2. 共有読みオープンでリンカの書き込み完了を確認 (書き手が居れば次フレーム再試行)
//   3. DLL + PDB を cache\hot\p{pid}\v{N}\ に元のファイル名のままコピー
//      (/PDBALTPATH:GameLogic.pdb と組で、デバッガがコピー先の PDB を読む)
//   4. フェーズ 2 (スクリプト非実行中) で ScriptHost::LoadModule → 旧 DLL 解放
//   ★4 が失敗した DLL は書き直されるまで再試行しない
class DllReloader {
public:
    void Init(ScriptHost* host, const std::wstring& buildDllPath, const std::wstring& cacheDir);

    // 起動時の初回ロード (DLL が無ければ false — スクリプト無しで続行)
    bool LoadInitial();

    // フェーズ 2 で毎フレーム呼ぶ。リロードを実行したら true
    bool Update();

    uint32_t Version() const { return counter_; }

    // 書き込み時刻を見ずに、今のビルド出力でリロードする (セルフテスト用)。
    // フェーズ 2 = スクリプト非実行中に呼ぶこと
    bool ReloadNow() { return TryCopyAndLoad(); }

    // 現在ロード中の GameLogic.dll のバイト列ハッシュ (SimProvenance.gameVersion)。
    // 実際にロードしたシャドウコピーを読んだ値で、リロード成功ごとに更新。0 = 未ロード
    uint64_t LoadedGameVersion() const { return loadedHash_; }

    // 最後にロードを試みた DLL の書き込み時刻 (FILETIME)。失敗も記録する。0 = まだ試していない
    uint64_t LastTriedWriteTime() const { return lastWriteTime_; }

    // 書き手 (リンカ / コピー) の不在確認。0 = 書き込み完了 / それ以外 = Win32 エラーコード (DWORD)。
    // static なのはセルフテストから直接叩くため
    static unsigned long ProbeWritable(const std::wstring& path);

    // ProbeWritable が共有違反 (32) を返す間だけ待つ有界版。最後のエラーコードを返す
    static unsigned long WaitUntilWritable(const std::wstring& path, uint32_t timeoutMs);

private:
    bool TryCopyAndLoad();

    ScriptHost* host_ = nullptr;
    std::wstring dllPath_;
    std::wstring pdbPath_;
    std::wstring cacheDir_;
    uint64_t lastWriteTime_ = 0; // FILETIME (LastTriedWriteTime の値)
    uint32_t counter_ = 0;
    uint64_t loadedHash_ = 0;
    uint64_t lastPollMs_ = 0;
};

} // namespace mye
