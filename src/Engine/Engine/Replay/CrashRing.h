#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "Engine/Engine/Replay/SimSnapshot.h"
#include "Engine/Engine/Session/SessionTypes.h"
#include "Engine/Platform/Input.h"

namespace mye {

// クラッシュ .rep のリング (M52f、決定台帳 2)。
// 背景: docs/history/physics-replay.md「Replay/CrashRing.h — TimeTravel と器を分けた理由」
//
// 「直近のスナップショット 1 枚 + そこから今までの全 tick 入力」を常に .rep のバイト列そのものの形で
// 保持する。落ちた瞬間にハンドラがやるのは WriteFile だけ (確保もロックも直列化も走らない)。
// ★入力は tick に入る前に載せる (落ちるのは tick の中なので、tick 末では落ちた tick の入力が残らない)。
//   ハッシュは 0 = 期待値なし (Replay.h の予約値) で書き、checkpoint tick が走り切ったら
//   実ハッシュで上書きする (8 バイト整列ストア = 破れない)
struct CrashRingConfig {
    // 何 tick ごとにスナップショットを撮り直すか。撮り直すたびにレコードは 0 本に戻る
    uint64_t snapshotInterval = 600;
    // CrashRing 自身がハッシュを要求する間隔 (入力は全 tick 保存)。1 = 毎 tick 照合。
    // ネット/TimeTravel が要求した tick のハッシュは EngineLoop で共有され、間隔外でも記録される
    uint64_t hashInterval = 60;
    size_t maxTicks = 720; // レコード上限 (到達したら次の境界で撮り直す)
    // 入力レーン数 (M52g)。★レコード長を決めるので Begin より前に確定していること
    uint32_t playerCount = 1;
    // セッション設定 (M81b)。**role が Server / Client ならレコードに SystemInputTick が付く**ので
    // レコード長を決める — playerCount と同じく Begin より前に確定していること。
    // 既定 (role = 0) は従来の形と 1 バイトも変わらない
    SessionConfig session = {};
};

class CrashRing {
public:
    // レコード 1 本 = 入力 (playerCount 本ぶん) + (システム入力があれば SystemInputTick) + tick 末ハッシュ。
    // ★撮影時に固めた値を返す (config_ を直接読まない) — 撮影後にレーン数が変わっても、
    //   取り直すまではイメージ内のヘッダ (撮影時の形) が正しい
    size_t RecordBytes() const { return recordBytes_; }

    void Configure(const CrashRingConfig& c) { config_ = c; }
    const CrashRingConfig& Config() const { return config_; }

    void SetEnabled(bool on) { enabled_ = on; }
    bool Enabled() const { return enabled_; }

    // tick 境界 (構造変更が空) で 1 枚目を撮って記録を始める。撮影に失敗したら無効化する
    bool Begin(const SimRefs& refs, uint64_t tick);

    // tick 本体を呼ぶ直前。その tick が消費する入力レーンを先に載せる (inputs は playerCount 本の配列)。
    // systemInput はシステム入力を持つセッションでだけ使う (null = イベント無しの tick)
    void OnTickBegin(uint64_t tick, const InputSnapshot* inputs, uint32_t playerCount,
                     const SystemInputTick* systemInput = nullptr);
    // 現在 in-flight の tick が CrashRing 自身のハッシュ checkpoint か
    bool NeedsHashAfterTick(uint64_t ranTick) const;
    // tick が走り切った直後。in-flight レコードのハッシュを確定し、必要なら撮り直す
    void OnTickEnd(const SimRefs& refs, uint64_t ranTick, uint64_t hashAfter);

    // tick 列を tick まで巻き戻す (M52i)。★ロールバック再シムの直前に呼ぶ — 呼ばないと再シムの
    //   OnTickBegin が「tick 列が飛んだ」と判定して毎回撮り直し、.rep が 1〜2 tick へ痩せる。
    //   保持スナップショットの tick 以降ならレコード本数を切り詰めるだけで整合する
    void Rewind(uint64_t tick);

    // ---- ここから下はクラッシュハンドラの中から呼ばれる (確保もロックもしない) ----
    // 完成済みの .rep イメージ。撮影中 (= 一貫していない) なら nullptr
    const std::byte* RepImage(size_t& outSize) const;
    bool WriteRepFile(const wchar_t* path) const;

    // ---- 参照 (ログ / セルフテスト用) ----
    uint64_t SnapshotTick() const { return snapshotTick_; }
    uint64_t RecordCount() const;
    size_t SnapshotBytes() const { return snapshotBytes_; }
    size_t ImageBytes() const;
    uint64_t SnapshotCount() const { return snapshotCount_; }
    bool InFlight() const { return inFlight_; }

private:
    bool TakeSnapshot(const SimRefs& refs, uint64_t tick);
    std::byte* RecordAt(uint64_t index);

    CrashRingConfig config_;
    bool enabled_ = false;
    // ★撮影中は .rep として一貫していない。ハンドラはこのフラグだけを見て書き出しを止める
    bool ready_ = false;
    bool inFlight_ = false;
    uint64_t snapshotTick_ = 0;
    uint64_t nextTick_ = 0; // 次に来るはずの tick。ズレたら撮り直す (シーク / シーン跨ぎ)
    uint64_t ticksSinceSnapshot_ = 0;
    uint64_t snapshotCount_ = 0;
    size_t snapshotBytes_ = 0;
    size_t recordBytes_ = sizeof(InputSnapshot) + sizeof(uint64_t); // 撮影時に確定 (M52g)
    size_t recordBase_ = 0;               // レコード 0 本目のオフセット
    std::vector<std::byte> image_;        // .rep そのもののバイト列
    std::vector<std::byte> scratch_;      // 撮影の作業領域 (tick 境界でしか触らない)
};

// クラッシュハンドラへ渡す差し込み口の実引数 (CrashPayloadFn の user)。
// ★ハンドラ内で参照されるので、生きているオブジェクトを指したまま保つこと
struct CrashPayload {
    const CrashRing* ring = nullptr;
    // 元シーンの絶対パス (コードから組んだシーンは空)。毎フレーム写す固定長
    // (std::wstring だとハンドラ内で再確保済みのバッファを掴みうる)
    wchar_t sceneSource[520] = {};
};

// CrashPayloadFn の実体: crash.rep と scene.json を書く
void WriteCrashPayload(void* user, const wchar_t* bundleDir);

} // namespace mye
