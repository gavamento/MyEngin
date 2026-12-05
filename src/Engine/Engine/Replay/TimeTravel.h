#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "Engine/Engine/Replay/GhostTrack.h"
#include "Engine/Engine/Replay/InputOverride.h"
#include "Engine/Engine/Replay/SimSnapshot.h"
#include "Engine/Engine/Replay/WorldHasher.h"
#include "Engine/Platform/Input.h"

#include <string>

namespace mye {

// タイムトラベル・デバッグのリング (M52e)。分岐の設計の正本: docs/adr/ADR-018
// 背景: docs/history/physics-replay.md「Replay/TimeTravel.h / TimeTravel.cpp」
//
// 「N tick ごとの sim スナップショット + 全 tick の入力」を持ち、target 以下の最寄りスナップショットへ
// Restore → 記録入力で再シム、で過去 tick へ戻す。再シムは通常 tick と同じ RunOneTick を通る。
// ここはリングの器と方針だけの純データ構造 (エンジンの参照を持たない)。Restore + 再シムは EngineLoop が回す。
// ★リングに載るのは sim レーンだけ (SimSnapshot.h の境界と同一)。C# スクリプトの状態は巻き戻らない
//
// ---- 分岐 (M72a) ----
// シークで戻った後に走った tick は、記録済みの未来を捨てずに分岐 (Branch) として残す。レーンはツリー:
//   live (id 0) : [firstTick_, End)     entries_ / snapshots_ を直接持つ
//   branch B    : [B.forkTick, B.End)   fork 以降の suffix だけを所有し、それより前は parent へ委譲する
// ★tick == forkTick のスナップショットはレーン固有 (ポーズ中の Inspector 編集で「tick が走る前の状態」が
//   レーンごとに別物になる)。Fork は必ず編集後の状態を pinned で撮り直す — 撮り直さないと、
//   その tick へ戻ると編集が黙って消え、その先は HASH MISMATCH になる
// ★HashAtTick は「その tick のスナップショットがあればその stateHash」を優先する。
//   編集点以外では entry の hashAfter と一致する (selftest で固定)

// リング 1 tick 分の記録
struct TimeTravelEntry {
    // その tick が消費した入力レーン。実効レーン数に関わらず kMaxPlayers 本 (1 エントリ長を固定する)
    InputSnapshot inputs[kMaxPlayers] = {};
    uint64_t hashAfter = 0; // tick 末のワールドハッシュ (シークの自己検証に使う)
    // その tick で sim を進めたか (ポーズ中の tick は false)。
    // ★ポーズ tick も prevTickInput を動かすので飛ばせない。再シムでも同じ値で再現する
    bool simulated = false;
};

// スナップショット 1 枚。blob は「tick が走る前」の状態
struct TimeTravelSnap {
    uint64_t tick = 0;
    std::vector<std::byte> blob;
    uint64_t stateHash = 0; // blob の状態のハッシュ (撮影時に呼び出し側が持っている値)
    // 分岐点で撮った「編集後」の 1 枚 (または分岐が受け継いだ fork tick の 1 枚)。
    // 予算の追い出しでは落とさない (分岐の再シム起点が消える)
    bool pinned = false;
};

// レーン 1 本。id 0 = ライブ (EngineLoop が実際に回している世界)
struct TimeTravelBranch {
    uint32_t id = 0;
    uint32_t parent = 0;      // [firstTick_, forkTick) を所有するレーン。ライブでは未使用
    uint64_t forkTick = 0;    // ライブでは firstTick_
    uint64_t startHash = 0;   // forkTick が走る前の状態のハッシュ (自前のスナップショットが無いとき)
    uint64_t createdSeq = 0;  // 作成順 (追い出し / 上限で古い方から消す)
    std::vector<TimeTravelEntry> entries;   // entries[i] = tick forkTick+i
    std::vector<TimeTravelSnap> snapshots;  // tick 昇順、すべて tick >= forkTick
    // ゴースト (M72d): この分岐の未来を 1 回だけ再シムして採取した tick ごとのワールド行列。
    // 焼くのは EngineLoop。ghostBaked が偽の分岐はフレーム頭で拾われて焼かれる
    GhostTrack ghost;
    bool ghostBaked = false;
    bool ghostVisible = true; // UI の目印 (Timeline の目アイコン)。sim にもリングにも無関係
    uint64_t EndTick() const { return forkTick + entries.size(); }
};

struct TimeTravelConfig {
    // sim tick 何個ごとに 1 枚撮るか。ポーズ tick は数えない (止まった世界を撮り続けない)
    uint64_t snapshotInterval = 30;
    size_t maxSnapshots = 120;                   // 30 * 120 = 3600 tick = 60 秒
    size_t maxBytes = 64ull * 1024ull * 1024ull; // 全レーン合計
    size_t maxBranches = 8;                      // 超えたら最古の葉を消す (M72a)
    // ゴースト (M72d) の予算。分岐 1 本あたりのバイト数と、fork から先に採取する tick 数
    size_t ghostMaxBytes = 8ull * 1024ull * 1024ull;
    uint64_t ghostMaxTicks = 1800;
};

// シークの結果。ハッシュ照合まで込み (UI と CLI プローブの両方が同じ根拠を見る)
enum class SeekOutcome : uint8_t {
    None = 0,
    Ok,           // 再シム後のハッシュが記録と一致
    HashMismatch, // 一致しなかった (C# レーン混入 / 非決定論の混入)
    Failed,       // スナップショットが無い / 復元に失敗した
};

struct SeekReport {
    SeekOutcome outcome = SeekOutcome::None;
    uint64_t target = 0;
    uint64_t fromSnapshot = 0; // 復元に使ったスナップショットの tick (前進シークでは現在 tick)
    uint64_t resimTicks = 0;
    double ms = 0.0;
    uint64_t expectedHash = 0;
    uint64_t actualHash = 0;
};

// 2 レーンの最初の乖離 (M72a)。共通範囲 [commonBegin, commonEnd] の「tick が走る前」のハッシュを比べる。
// commonBegin == 分岐点なら「分岐点での編集そのもの」が乖離として出る
struct DivergenceReport {
    bool comparable = false; // 両レーンが存在し、共通範囲が空でない
    bool diverged = false;
    uint64_t firstTick = 0;  // diverged のときだけ有効
    uint64_t commonBegin = 0;
    uint64_t commonEnd = 0;  // 含む (= min(EndA, EndB))
};

// 2 レーンのフィールド単位の差分 (M72g)。両レーンをその tick まで再シムしてダンプし、DiffHashDumps に
// 掛けた結果。lines は「entity / 名前 / comp.field / A / B」
struct DiffReport {
    bool valid = false;
    uint32_t laneA = 0;
    uint32_t laneB = 0;
    uint64_t tick = 0;
    bool restoredOk = false; // 終わった後にライブへ戻せた (戻せなかったらタイムラインは嘘)
    double ms = 0.0;
    HashDumpDiff diff;
    std::vector<std::string> lines;
};

class TimeTravel {
public:
    static constexpr uint32_t kLiveLane = 0;

    void Configure(const TimeTravelConfig& c) { config_ = c; }
    const TimeTravelConfig& Config() const { return config_; }

    // ---- 有効化 (エディタの Play/Stop、または CLI プローブが叩く) ----
    // 実際の Begin は EngineLoop が tick 境界で行う (撮影点の制約があるため)
    void SetEnabled(bool on);
    bool Enabled() const { return enabled_; }
    bool BeginPending() const { return want_ && !enabled_; }

    // tick 境界で 1 枚目を撮って記録を始める。撮影に失敗したら無効化する
    void Begin(const SimRefs& refs, uint64_t tick);
    void Clear();

    // tick 1 本走った直後に呼ぶ。ranTick = いま走り終えた tick の番号。
    // inputs は playerCount 本のレーン配列 (残りはゼロ値で埋める)。
    // ★hashAfter は呼び出し側が HashOf と同じ 3 出口・同じ引数で撮った tick 末ハッシュを渡す (M52i)。
    // ★ranTick がリングの途中 (= Fork を呼ばずに走った) なら縮退経路として未来を分岐へ移し WARN する。
    //   正規の経路は tick を走らせる前に Fork を呼ぶ
    void OnTickEnd(const SimRefs& refs, uint64_t ranTick, const InputSnapshot* inputs,
                   uint32_t playerCount, bool simulated, uint64_t hashAfter);

    // record/verify が撮っているのと同じ 3 出口・同じ引数のワールドハッシュ。
    // OnTickEnd へ渡す値はこれと一致していること
    static uint64_t HashOf(const SimRefs& refs);

    // ---- 分岐 (M72a) ----
    // tick を走らせる前の tick 境界で呼ぶ (直前に ApplyStructuralChanges() を済ませておく = 撮影点の前提)。
    //   - tick より先に記録済みの未来があれば、それを新しい分岐へ移して id を返す
    //   - 現在の世界のハッシュが「記録上の tick 前の状態」と違えば (= ポーズ中に編集された)、
    //     編集後の状態を pinned スナップショットで撮り直す
    //   - どちらでもなければ何もせず 0 を返す
    // ハッシュを 1 回撮るので、NeedsBoundaryCheck が真の tick だけ呼ぶ
    // (未来がある / 直前がポーズ tick / まだ 1 本も走っていない)
    bool NeedsBoundaryCheck(uint64_t tick) const;
    uint32_t Fork(const SimRefs& refs, uint64_t tick);

    // 入力の上書き (M72f)。リングと運命共同体 (Clear / Begin で消える)。
    // 適用は EngineLoop の入力置換チェーンの後ろで、ライブレーンにだけ効く
    InputOverrideSet& Overrides() { return overrides_; }
    const InputOverrideSet& Overrides() const { return overrides_; }

    // フィールド差分の要求 (UI → EngineLoop、M72g)。RequestSeek と同じくスクラブ状態に入る
    // (終わったらライブの現在 tick へ強制復元される)
    void RequestDiff(uint32_t laneA, uint32_t laneB, uint64_t tick);
    bool HasPendingDiff() const { return diffPending_; }
    void ClearPendingDiff() { diffPending_ = false; }
    uint32_t PendingDiffLaneA() const { return diffLaneA_; }
    uint32_t PendingDiffLaneB() const { return diffLaneB_; }
    uint64_t PendingDiffTick() const { return diffTick_; }
    void ReportDiff(DiffReport&& r) { lastDiff_ = std::move(r); }
    const DiffReport& LastDiff() const { return lastDiff_; }

    // レーン切替の要求 (UI → EngineLoop)。RequestSeek と同じくスクラブ状態に入る
    void RequestSwitch(uint32_t branchId);
    bool HasPendingSwitch() const { return switchPending_; }
    uint32_t PendingSwitch() const { return switchTarget_; }
    void ClearPendingSwitch() { switchPending_ = false; }

    // 分岐 X をライブにする (純データ操作。復元 + 再シムは呼び出し側が SeekTo で行う)。
    // いまのライブの suffix は分岐として残る。outSeekTarget = min(currentTick, 新しい EndTick)。
    // 失敗 (id 不明) なら false
    bool SwitchToBranch(uint32_t branchId, uint64_t currentTick, uint64_t& outSeekTarget);
    // 部分木ごと消す
    void DeleteBranch(uint32_t branchId);

    const std::vector<TimeTravelBranch>& Branches() const { return branches_; }
    size_t BranchCount() const { return branches_.size(); }
    const TimeTravelBranch* FindBranch(uint32_t id) const;
    // ゴーストを焼く側 (EngineLoop) だけが書く。リングの器の状態はここからは触らない
    TimeTravelBranch* FindBranchMut(uint32_t id);
    bool HasUnbakedGhost() const;

    // レーン付きの参照 (lane = kLiveLane または分岐 id)。forkTick より前は parent を歩く
    bool HasLane(uint32_t lane) const;
    uint64_t EndTickOn(uint32_t lane) const;
    uint64_t ForkTickOn(uint32_t lane) const;
    const TimeTravelEntry* EntryOn(uint32_t lane, uint64_t t) const;
    uint64_t HashAtTickOn(uint32_t lane, uint64_t t) const;
    // target 以下で最寄りのスナップショット。★親を歩くときは parent の tick < forkTick の
    //   枚だけを候補にする (親が同じ tick に持つ「編集後」の 1 枚を拾わない)
    const std::vector<std::byte>* SnapshotAtOrBeforeOn(uint32_t lane, uint64_t target,
                                                       uint64_t& outTick) const;
    DivergenceReport FirstDivergence(uint32_t laneA, uint32_t laneB) const;

    // ---- シーク要求 (UI → EngineLoop) ----
    // 要求した時点でスクラブ状態に入る = EngineLoop は tick を進めなくなる。
    // ★進めると、シーク直後のポーズ tick が未来を分岐へ追い出し、スクラブで行き来できなくなる
    void RequestSeek(uint64_t tick);
    bool HasPendingSeek() const { return seekPending_; }
    uint64_t PendingSeek() const { return seekTarget_; }
    void ClearPendingSeek() { seekPending_ = false; }
    void ReportSeek(const SeekReport& r) { lastSeek_ = r; }
    const SeekReport& LastSeek() const { return lastSeek_; }

    bool Scrubbing() const { return scrubbing_; }
    // 再生再開 = ここから分岐する。ステップ予算も捨てる (Step 直後の Play で 1 tick 走ってまた止まらないように)
    void EndScrub()
    {
        scrubbing_ = false;
        stepTicksLeft_ = 0;
    }

    // ---- ホールド (M73a) ----
    // 現在 tick で tick を止める (= Scrubbing() を真にする)。復元も再シムも要求しない。
    // ★scrubbedSinceLastTick_ を立てる — ホールドはポーズ tick を積まないので、これが無いと
    //   ホールド中の Inspector 編集を再開時の Fork が拾えず、編集が黙って消える
    void Hold();
    // ticks 本だけ走らせて再びホールドする (エディタの Step)。EngineLoop が tick 末に
    // ConsumeStepBudget() を呼び、真が返った tick で Hold() する
    void RequestStep(uint32_t ticks = 1);
    bool ConsumeStepBudget();

    // ---- 参照 (ライブレーン) ----
    uint64_t FirstTick() const { return firstTick_; }
    uint64_t EndTick() const { return firstTick_ + entries_.size(); }
    bool HasTick(uint64_t t) const { return enabled_ && t >= firstTick_ && t < EndTick(); }
    const TimeTravelEntry* Entry(uint64_t t) const;
    // 「tick t が走る前の状態」のハッシュ。t == EndTick() なら現在の状態
    uint64_t HashAtTick(uint64_t t) const { return HashAtTickOn(kLiveLane, t); }
    // (after, upto] にライブレーンの編集点 (pinned スナップショット) があるか。
    // ★前進シークが現在地からそのまま再シムしてよいのは、間に編集点が無いときだけ (M73b)。
    //   あるのに手前から再シムすると、編集前の状態で分岐点を通過して HASH MISMATCH になる
    bool HasEditPointBetween(uint64_t after, uint64_t upto) const;
    // target 以下で最寄りのスナップショット (無ければ nullptr)
    const std::vector<std::byte>* SnapshotAtOrBefore(uint64_t target, uint64_t& outTick) const
    {
        return SnapshotAtOrBeforeOn(kLiveLane, target, outTick);
    }

    size_t SnapshotCount() const { return snapshots_.size(); }
    // ライブレーンのスナップショット列 (tick 昇順)。Timeline の帯の目盛り用 (読み取り専用)
    const std::vector<TimeTravelSnap>& Snapshots() const { return snapshots_; }
    size_t SnapshotBytes() const { return bytes_; } // 全レーン合計
    size_t EntryCount() const { return entries_.size(); }

private:
    // ライブ / 分岐を同じ形で扱うための束 (ライブは entries_/snapshots_ を指す)
    struct LaneRef {
        uint32_t id = 0;
        uint32_t parent = 0;
        uint64_t forkTick = 0;
        uint64_t startHash = 0;
        std::vector<TimeTravelEntry>* entries = nullptr;
        std::vector<TimeTravelSnap>* snapshots = nullptr;
        bool valid = false;
        uint64_t End() const { return forkTick + entries->size(); }
    };
    LaneRef Lane(uint32_t lane);
    LaneRef Lane(uint32_t lane) const;

    bool TakeSnapshot(const SimRefs& refs, uint64_t tick, uint64_t stateHash, bool pinned);
    void Evict();
    void PruneUnreachable();
    void EnforceBranchLimit(uint32_t protect);
    // lane の [at, End) と tick >= at のスナップショットを新しい分岐へ移す。
    // 移すものが無ければ 0。lane の子で forkTick > at のものは新分岐の子になる
    uint32_t SplitSuffix(uint32_t lane, uint64_t at);
    // 分岐をライブの末尾へ継ぎ足して消す (live.End == branch.forkTick が前提)
    void Graft(uint32_t branchId);
    void CollapseIdentical(uint64_t ranTick);
    bool IsLeaf(uint32_t id) const;

    TimeTravelConfig config_;
    bool want_ = false;
    bool enabled_ = false;
    bool scrubbing_ = false;
    uint32_t stepTicksLeft_ = 0; // RequestStep の残り本数。0 = ステップ中ではない (M73a)
    bool seekPending_ = false;
    bool switchPending_ = false;
    bool diffPending_ = false;
    uint32_t diffLaneA_ = 0;
    uint32_t diffLaneB_ = 0;
    uint64_t diffTick_ = 0;
    DiffReport lastDiff_;
    bool scrubbedSinceLastTick_ = false; // シーク/切替の後、まだ tick が走っていない
    uint64_t seekTarget_ = 0;
    uint32_t switchTarget_ = 0;
    uint64_t firstTick_ = 0;
    uint64_t startHash_ = 0;      // firstTick_ が走る前の状態のハッシュ
    uint64_t simSinceSnapshot_ = 0;
    size_t bytes_ = 0;
    std::vector<TimeTravelEntry> entries_;   // entries_[i] = tick firstTick_+i
    std::vector<TimeTravelSnap> snapshots_;  // tick 昇順
    std::vector<TimeTravelBranch> branches_; // 作成順
    InputOverrideSet overrides_;             // M72f
    uint32_t nextBranchId_ = 1;
    uint64_t branchSeq_ = 0;
    SeekReport lastSeek_;
};

} // namespace mye
