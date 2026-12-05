#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

class World;
class CpuParticleBackend;
class XpbdBackend;
class AcousticField;
class NavSystem;
class BehaviorTreeSystem;
class TilemapSystem;
namespace compute {
class ComputeBufferStore;
}
struct TimeControl;
struct UIInteractionState;
class PersistStore;
struct SessionLanes;
class FeelState;
struct InputBufferState;
class DisturbanceState;

// ワールド状態ハッシュ (engine_spec.md 11.3)。
// 背景: docs/history/physics-replay.md「Replay/WorldHasher.h / WorldHasher.cpp」
// 対象: 全エンティティ (index 昇順) の親リンク + シリアライズ対象コンポーネントの
//       登録フィールド (float はビットパターン)、ワールド RNG、TimeControl と
//       PersistStore (RNG の直後・キー昇順)、CPU パーティクル状態。
// GPU パーティクルは描画出力扱いで除外。null の項は畳み込まない (World 単体の selftest 用)。
// ★実装を変更すると過去の .rep が検証不能になる。変更時は kReplayFileVersion を上げる

// sim 状態源の集約 (M60'a)。組み立ては SimSnapshot.h の SimSourcesOf 1 か所。
// ★member は必ず末尾へ append — SimSourcesOf は位置指定の波括弧初期化で組んでいる
struct SimSources {
    const CpuParticleBackend* particles = nullptr;
    const TimeControl* time = nullptr;
    const PersistStore* persist = nullptr;
    // XPBD 変形体の池 (M60'b)。★内容ゲート (池が空なら節ごと畳まない) —
    //   配線しただけで既存シーンのハッシュを動かさない
    const XpbdBackend* xpbd = nullptr;
    // 音響の波スロット表 (M65a)。★xpbd と同じ内容ゲート (active な波が 1 本も無ければ畳まない)。
    //   占有グリッドと残光は導出値なのでハッシュに入れない
    const AcousticField* acoustic = nullptr;
    // UI の対話状態 (M70c)。内容ゲートしない (既定の全部 null でも畳む = 節の有無を状態に依存させない)
    const UIInteractionState* ui = nullptr;
    // M81b: セッションのレーン状態。★**システム入力を持つ記録のときだけ非 null** (SimSourcesOf が
    // SessionLanes::systemInput でゲートする)。持たない記録 (オフライン / P2P) は節ごと畳まない =
    // 既存シーンのハッシュ列を 1 tick も動かさない (D10)
    const SessionLanes* sessionLanes = nullptr;
    // M82c: NavMesh の外部状態 (dtCrowd のエージェント配列・スロット表・ナビメッシュの差し替え分)。
    // ★xpbd / acoustic と同じ**内容ゲート** (crowd に載っている Agent が 1 体も無ければ節ごと畳まない) —
    // NavMesh 系を使わないシーンのハッシュ列を 1 tick も動かさない。Agent のコンポーネント自体は ECS の通常経路で畳まれる
    const NavSystem* nav = nullptr;
    // M85: ビヘイビアツリーの実行状態 (ブラックボード・ノードごとの状態)。★nav と同じ**内容ゲート**
    // (表が空なら節ごと畳まない) — BehaviorTree を使わないシーンのハッシュ列を 1 tick も動かさない
    const BehaviorTreeSystem* behaviorTree = nullptr;
    // M91d: Compute.ForEach の State バッファ (C++ 用ストア)。★nav と同じ**内容ゲート** (生きている State が
    // 1 本も無ければ節ごと畳まない) — Compute を使わないシーンのハッシュ列を 1 tick も動かさない。Fx と C# 用は入れない
    const compute::ComputeBufferStore* computeState = nullptr;
    // M94k: タイルの書き換え (override 表)。★computeState と同じ**内容ゲート** (表が空なら節ごと畳まない) —
    // Tilemap を使わないシーンのハッシュ列を 1 tick も動かさない。アセットは初期値で hash 対象外 (コンポーネントの参照だけが畳まれる)
    const TilemapSystem* tilemap = nullptr;
    // M94c: 再生中の手触り。★nav と同じ**内容ゲート** (一度も鳴らしていなければ節ごと畳まない) —
    // 手触りを使わないシーンのハッシュ列を 1 tick も動かさない
    const FeelState* feel = nullptr;
    // M94f: 先行入力の窓。★feel と同じ**内容ゲート** (窓の中のものが 1 つも無ければ節ごと畳まない)
    const InputBufferState* inputBuffer = nullptr;
    // M96: かき乱しフィールド (場のスロットと配送待ちのインパルス)。★feel と同じ**内容ゲート** (スロットが無く
    // キューも空なら節ごと畳まない) — 場を置かないシーンのハッシュ列を 1 tick も動かさない
    const DisturbanceState* disturbance = nullptr;
};

uint64_t HashWorld(World& world, const SimSources& src = {});

// 乖離診断用: エンティティ毎のサブハッシュ (index 昇順)
struct EntityHash {
    EntityID entity;
    uint64_t hash;
};
void HashWorldDetailed(World& world, const SimSources& src, std::vector<EntityHash>& outEntities,
                       uint64_t& outTotal);

// ---- フィールド単位ダンプ (M52a) ----
// ★HashWorld / HashWorldDetailed / HashWorldDump は同一実装の 3 出口。走査順と畳み込みは
//   WorldHasher.cpp の 1 実装にしか置かない (WorldHasherSelfTest が 3 出口の total 一致を固定する)。
//
// 行の書式 (タブ区切り 7 列):
//   tick / entity ("index:generation"、大域行は "-") / 名前 / コンポーネント /
//   フィールド / 値 (生バイトの hex) / 畳み込み hash
// 値列はハッシュが読むバイト範囲そのまま (FieldTypeSize 分) を出す (String64 の終端以降も含む)。
// 畳み込み列: フィールド行はそのエンティティ内の畳み込み (= HashEntity の途中値)、
// "#entity" 行と大域行はワールド全体の畳み込み。最終行の畳み込み列 == total
struct HashDump {
    uint64_t tick = 0;
    uint64_t total = 0;
    std::vector<std::string> lines;
};

void HashWorldDump(World& world, const SimSources& src, uint64_t tick, HashDump& out);

bool WriteHashDump(const std::wstring& path, const HashDump& dump);
bool ReadHashDump(const std::wstring& path, HashDump& out);

// 2 つのダンプの差分。値列が食い違った葉の行を「差分」として数える。
//   - 畳み込み列は 1 つ割れると以降が全部ずれるので、「最初に乖離した行」の特定だけに使う
//   - フィールド名が '#' 始まりの行 (#nameHash / #entity / #total) はまとめ値なので valueDiffs に
//     数えない = 1 フィールドの変異は必ず valueDiffs==1 になる
//   - まとめ値だけが割れて葉が割れていない = ダンプがハッシュ対象を取りこぼしている。
//     rollupDiffs に数えて異常として報告する
struct HashDumpDiff {
    uint64_t valueDiffs = 0;
    uint64_t rollupDiffs = 0;
    size_t firstFoldLine = static_cast<size_t>(-1); // 0 起点。乖離が無ければ -1
    bool structureDiffers = false; // キー列 (tick 以外の 4 列) か行数が食い違う
    bool totalDiffers = false;
    bool Same() const
    {
        return valueDiffs == 0 && rollupDiffs == 0 && !structureDiffers && !totalDiffers;
    }
};
// 差分をログへ報告して結果を返す (maxReport 行まで詳細、以降は件数のみ)。
// outReport が非 null なら、ログに出したのと同じ葉の差分を 1 行ずつ積む (M72g)
// (タブ区切り 5 列: entity / 名前 / コンポーネント.フィールド / A の値 / B の値)
HashDumpDiff DiffHashDumps(const HashDump& a, const HashDump& b, int maxReport = 32,
                           std::vector<std::string>* outReport = nullptr);

} // namespace mye
