#pragma once
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/Disturbance/DisturbanceState.h"
#include "Engine/Engine/Feel/FeelState.h"
#include "Engine/Engine/Loop/GameFlow.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/Session/SessionTypes.h"
#include "Engine/Engine/UI/UIInteraction.h"
#include "Engine/Platform/InputActions.h"

namespace mye {

// アクティブなワールドの所有者。JSON シリアライズ (保存/読込/Play スナップショット) は SceneSerializer
// 背景: docs/history/engine-core.md「Scene.h — Scene が ECS の外に持つ表」
class Scene {
public:
    // シーン文書の現行 version (SceneSerializer::SaveToJson が書く値)。
    //   v1: EntityRef を [index, generation] で保存 (M8 以前)
    //   v2: EntityRef を fileId で保存 + childIndex (M8)
    //   v3: 「キー不在 = ベース追随」をコンポーネント構造へ拡張 (M50c。正本: docs/adr/ADR-012)
    //   v4: UI の配置を UIElement から RectTransform へ分離 (M75a)。旧形式の検出は版番号ではなく
    //       「UIElement に anchor キーあり && RectTransform 無し」で行う
    static constexpr int kDocVersion = 4;
    GameObject CreateGameObject(std::string_view name)
    {
        return GameObject(&world_, world_.CreateEntity(name));
    }

    // エディタ経由の生成: fileId を即採番して付与する (Undo/Redo の同一性キー)。
    // シリアライザのロード経路は fileId をファイル値で設定するので CreateGameObject を使う
    GameObject CreateGameObjectTracked(std::string_view name)
    {
        GameObject o = CreateGameObject(name);
        o.AddComponent<FileIdComponent>()->value = NextFileId();
        return o;
    }

    // 名前で線形検索 (最初に一致したもの)。見つからなければ無効な GameObject。重複名は先勝ち
    GameObject Find(std::string_view name);

    // fileId で検索。M51a: ヒット時検証つきキャッシュ (stale なら線形走査で補修する)。
    // fileId はシーン内一意が前提。World::SimCacheEnabled()==false なら線形走査のみ
    GameObject FindByFileId(uint64_t fileId);
    EntityID LastEntityForFileId(uint64_t fileId) const
    {
        auto it = fileIdHistory_.find(fileId);
        return it == fileIdHistory_.end() ? kNullEntity : it->second;
    }

    // e に fileId が無ければ採番して返す (Undo/選択が同一性キーとして使う)。0 = 無効
    uint64_t EnsureFileId(EntityID e);

    // 全エンティティ破棄。名前 / nextFileId / TimeControl / PersistStore は保持する
    // (PersistStore は LoadScene を生き延びるのが存在意義)
    void Clear()
    {
        world_.Clear();
        overrides_.clear();
        unknownComps_.clear();
        fileIdCache_.clear();
        fileIdHistory_.clear();
    }

    // ---- ゲームフロー (M51g、決定台帳 5) ----
    // どちらも Scene 保持の sim 状態で WorldHash 対象 (RNG の直後に追記)。
    // Play/Stop の復元は PlayModeController がスナップショットする
    TimeControl& Time() { return time_; }
    const TimeControl& Time() const { return time_; }
    PersistStore& Persist() { return persist_; }
    const PersistStore& Persist() const { return persist_; }

    // ---- UI 対話状態 (M70c) ----
    // Scene が持つ sim 状態 (WorldHash 対象、SimSnapshot の Scene 節に入る)。
    // Scene::Clear では消さない (TickRunner のシーン遷移が明示的に Clear() を呼ぶ)。詳細は UIInteraction.h
    UIInteractionState& UI() { return ui_; }
    const UIInteractionState& UI() const { return ui_; }

    // ---- 再生中の手触り (M94c、ADR-035) ----
    // UI と同じ扱い: Scene が持つ sim 状態で WorldHash 対象 (内容ゲート)、SimSnapshot の Scene 節に入る。
    // ★Clear では消さない — シーン遷移 (TickRunner) と Play/Stop (PlayModeController) が明示的に消す
    FeelState& Feel() { return feel_; }
    const FeelState& Feel() const { return feel_; }
    // 先行入力の窓 (M94f)。Feel と同じ扱い (内容ゲートのハッシュ、Scene 節、遷移と Play/Stop で消す)
    InputBufferState& InputBuffer() { return inputBuffer_; }
    const InputBufferState& InputBuffer() const { return inputBuffer_; }
    // かき乱しフィールドの状態 (M96)。Feel と同じ扱い (内容ゲートのハッシュ、DFLD 節、遷移と Play/Stop で消す)
    DisturbanceState& Disturbance() { return disturbance_; }
    const DisturbanceState& Disturbance() const { return disturbance_; }

    // ---- セッションのレーン状態 (M81b) ----
    // sim 状態で SimSnapshot の SES 節に入り、システム入力を持つ記録ではワールドハッシュにも畳まれる。
    // ★Clear / LoadScene では消さない (セッションはシーンを跨いで続く。消すと途中参加者のレーンが Empty に戻る)
    SessionLanes& Lanes() { return lanes_; }
    const SessionLanes& Lanes() const { return lanes_; }

    // このシーンを読み書きしたファイルの絶対パス。メモリ上で組んだシーンは空。SaveGame が記録する (M51g)
    const std::wstring& SourcePath() const { return sourcePath_; }
    void SetSourcePath(std::wstring p) { sourcePath_ = std::move(p); }

    World& GetWorld() { return world_; }
    const std::string& Name() const { return name_; }
    void SetName(std::string_view name) { name_ = name; }

    uint64_t NextFileId() { return nextFileId_++; }
    void SetNextFileId(uint64_t v) { nextFileId_ = v; }
    uint64_t PeekNextFileId() const { return nextFileId_; }

    // このシーンをロードした文書の version (LoadFromJson が設定する)。
    // RefreshNonOverridden が v3 の構造追随を掛けてよいかの判定に使う
    int LoadedVersion() const { return loadedVersion_; }
    void SetLoadedVersion(int v) { loadedVersion_ = v; }

    // ---- プレハブ override リスト (M48e。正本: docs/adr/ADR-011) ----
    // プレハブインスタンスのメンバごとに「ユーザーが上書きした葉フィールド」の集合を持つ。
    // キーは `"Component.field"`、エンティティ名だけは `"name"`。編集メタデータなので WorldHash には入れない。
    // ★記録の有無そのものが意味を持つ: 記録あり (空集合を含む) = ロード時にベース最新値で非 override を
    //   更新してよい / 記録なし = レガシー (値には一切触らない)
    using OverrideSet = std::set<std::string>; // ソート済み = 決定論的なファイル出力

    void SetOverrides(uint64_t fileId, OverrideSet keys)
    {
        if (fileId != 0) {
            overrides_[fileId] = std::move(keys); // 空集合でも「記録あり」として残す
        }
    }
    void ClearOverrides(uint64_t fileId) { overrides_.erase(fileId); }
    void MarkOverride(uint64_t fileId, std::string key)
    {
        if (fileId != 0) {
            overrides_[fileId].insert(std::move(key));
        }
    }
    void UnmarkOverride(uint64_t fileId, const std::string& key)
    {
        if (auto it = overrides_.find(fileId); it != overrides_.end()) {
            it->second.erase(key);
        }
    }
    const OverrideSet* GetOverrides(uint64_t fileId) const
    {
        auto it = overrides_.find(fileId);
        return (it != overrides_.end()) ? &it->second : nullptr;
    }
    bool HasOverrideRecord(uint64_t fileId) const { return overrides_.count(fileId) != 0; }

    // ---- 未知コンポーネントのパススルー (M70a) ----
    // レジストリに引けなかった型のコンポーネントを、生 JSON のまま fileId 別に預かる表
    // (預からないと「読めなかった状態で保存」がデータを消す)。WorldHash にも SimSnapshot にも入れない。
    // 内側が std::map なのは出力順を決定論にするため
    using UnknownCompSet = std::map<std::string, std::string>; // 型名 → フィールドの生 JSON

    // JSON が唯一の正解 (SetOverrides と同じ意味論)。空なら記録ごと消す (マージしない)
    void SetUnknownComponents(uint64_t fileId, UnknownCompSet comps)
    {
        if (fileId == 0) {
            return;
        }
        if (comps.empty()) {
            unknownComps_.erase(fileId);
        } else {
            unknownComps_[fileId] = std::move(comps);
        }
    }
    const UnknownCompSet* GetUnknownComponents(uint64_t fileId) const
    {
        auto it = unknownComps_.find(fileId);
        return (it != unknownComps_.end()) ? &it->second : nullptr;
    }
    // 保持している総件数 (エディタの保存トーストが「N 個を保持したまま保存した」を出す)
    size_t UnknownComponentCount() const
    {
        size_t n = 0;
        for (const auto& [fid, set] : unknownComps_) {
            n += set.size();
        }
        return n;
    }
    // live に無い fileId の預かりを捨てる (SaveToJson が全エンティティ確定後に呼ぶ)
    void RetainUnknownComponents(const std::vector<uint64_t>& live)
    {
        if (unknownComps_.empty()) {
            return;
        }
        std::set<uint64_t> keep(live.begin(), live.end());
        for (auto it = unknownComps_.begin(); it != unknownComps_.end();) {
            if (keep.count(it->first) != 0) {
                ++it;
            } else {
                it = unknownComps_.erase(it);
            }
        }
    }

    // ---- sim スナップショット (M52d) ----
    // SimSnapshot 専用の入り口。override 表は WorldHash 非対象だが撮影対象に含める (編集状態ごと戻す)。
    // ★書き出しは fileId 昇順に整列する (unordered_map の走査順だと blob のバイト列が実行ごとに変わる)
    const std::unordered_map<uint64_t, OverrideSet>& OverridesTable() const { return overrides_; }
    void ReplaceOverridesTable(std::unordered_map<uint64_t, OverrideSet> t)
    {
        overrides_ = std::move(t);
    }
    // fileId 索引は派生物 (M51a)。復元後の EntityID は総入れ替えなので必ず捨てる
    void InvalidateFileIdCache() { fileIdCache_.clear(); fileIdHistory_.clear(); }

private:
    World world_;
    std::string name_ = "Untitled";
    uint64_t nextFileId_ = 1;
    int loadedVersion_ = kDocVersion; // LoadFromJson が文書の値で上書きする
    std::unordered_map<uint64_t, OverrideSet> overrides_; // fileId → 上書き済みキー集合
    // fileId → 未登録型の生 JSON (M70a)。ロードで預かり、保存でそのまま書き戻す
    std::unordered_map<uint64_t, UnknownCompSet> unknownComps_;
    // fileId → EntityID の検証つきキャッシュ (M51a)。stale エントリは無害。0 (未採番) は入れない
    std::unordered_map<uint64_t, EntityID> fileIdCache_;
    std::unordered_map<uint64_t, EntityID> fileIdHistory_; // Undo 再生成前の参照先
    TimeControl time_;       // ポーズ/タイムスケール (M51g)
    UIInteractionState ui_;  // UI の hovered/pressed/clicked/focused (M70c)
    FeelState feel_;         // 再生中の手触り (M94c)
    InputBufferState inputBuffer_; // 先行入力の窓 (M94f)
    DisturbanceState disturbance_; // かき乱しフィールドの状態 (M96)
    PersistStore persist_;   // シーン跨ぎ永続 (M51g)。Clear で消えない
    SessionLanes lanes_ = {}; // セッションのレーン状態 (M81b)。Clear で消えない
    std::wstring sourcePath_; // ロード/保存元の絶対パス (M51g)。メモリ構築シーンは空
};

} // namespace mye
