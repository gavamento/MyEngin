#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "nlohmann/json.hpp"

namespace mye {

class Scene;
class PrefabLibrary;
struct Selection;
struct EngineContext;

// アセットファイル操作の Undo エントリ (M51i)。シーン編集と同じスタックに積まれ、
// Undo/Redo は Scene ではなくディスクへ逆/順操作を適用する。
//   Relocate  = Rename / Move (undo: pathB→pathA、redo: pathA→pathB)
//   Duplicate = 複製          (undo: pathB をごみ箱へ、redo: pathA から再複製 + 新 GUID)
//   Create    = 新規作成      (undo: pathB をごみ箱へ、redo: bytes を書き戻す)
//   TerrainPaint = 地形ブラシ 1 ストローク (M58f。pathA = `.terrain.json`、
//                  bytes = TerrainEdit のパッチ。undo/redo とも「読む → 逆/順に当てる →
//                  サイドカーへ書き戻す」で、ブラシ本体と同じ永続化経路を通る)
struct UndoFileOp {
    enum class Kind : uint8_t { None, Relocate, Duplicate, Create, TerrainPaint };
    Kind kind = Kind::None;
    std::wstring pathA; // Relocate: 移動前 / Duplicate: 複製元 / TerrainPaint: 地形ソース
    std::wstring pathB; // Relocate: 移動後 / Duplicate・Create: 生成物
    std::string bytes;  // Create (ファイルのみ): redo で書き戻す内容スナップショット /
                        // TerrainPaint: 矩形パッチ (before と after の両方を持つ)
    bool isDir = false;
};

// UndoFileOp の実行部。実装は AssetOps.cpp (fs 操作 + assetDb テーブル更新の集約先)。
// 逆操作先が消滅している / 宛先が塞がっている場合は WARN + no-op (false を返す)
bool ExecuteAssetFileOp(EngineContext* ctx, const UndoFileOp& op, bool redo);

// アセット文書 (ランタイム上の編集対象) の Undo エントリ (M93f)。シーン編集・ファイル操作と同じスタックに
// 積まれ、Undo / Redo は JSON の before / after を文書へ適用し直す。シーン状態は変えないので
// serial は現状態を継承する (PushFileOp と同じ理由)。
//   Controller = .controller.json の実体 (ControllerLibrary::GetMutable(hash)、ToJson / FromJson で往復)。
//                Animator Controller 窓と Animation Preview 窓 (イベント編集) が記録する
//   Mixer      = AudioSystem のランタイムのバス構成 (CurrentMixer / ApplyMixer、MixerLibrary::ToJson / FromJson)。
//                hash は記録時のアクティブな .mixer.json (情報のみ。適用先は常にランタイム)
//   Feel       = FeelLibrary の登録済みプリセット (FeelLibrary::GetMutable(hash)、FeelLibrary::ToJson / FromJson)。
//                Inspector は .feel.json をライブラリ上で直接編集する (M94e)。ディスクへは Save でだけ書く
//   FxStack    = FxStackLibrary のメモリ上の fxstack 文書 (hash = GUID、before / after = FxStackToJsonText の文字列)。
//                ルック窓の「適用」が、カメラのエンティティの記録に AttachDocument で添える (M109)。
//                Undo / Redo は文書を戻して未保存のままにする (保存済みの内容へ戻ったかは判定しない)
struct UndoDocOp {
    enum class Kind : uint8_t { None, Controller, Mixer, Feel, FxStack };
    Kind kind = Kind::None;
    uint64_t hash = 0;
    nlohmann::json before;
    nlohmann::json after;
};

// UndoDocOp の実行部 (UndoStack.cpp)。対象が消えている (controller が未登録 / AudioSystem が無い) /
// JSON が読めない場合は WARN + no-op (false を返す)
bool ExecuteDocOp(EngineContext* ctx, const UndoDocOp& op, bool redo);

// エディタの Undo/Redo スタック (M8)。
//
// 方針:
//   - エンティティは **fileId** で識別する。Play/Stop や Undo 復元で EntityID が
//     作り直されても追跡できる (SceneSerializer::ApplyPartial が fileId 照合で再適用)。
//   - 1 エントリは「before / after の状態ペア」+「生成/破棄された fileId 集合」。
//     modify (フィールド変更・コンポーネント追加削除・親子付け・並べ替え) は
//     before/after 両方に同じ fileId が入り、create は after のみ、destroy は before のみ。
//
// 記録トランザクション:
//   undo.BeginRecord("Move", selBefore);
//   undo.CaptureBefore(scene, fid);   // op 前 (modify/destroy 対象。root ならサブツリー全部)
//   ... エディタが編集 (create/destroy/フィールド変更) ...
//   undo.CaptureAfter(scene, fid);    // op 後 (modify/create 対象)
//   undo.EndRecord(selAfter);
//
// Begin と End は複数フレームに跨いでよい (ドラッグ操作を 1 エントリにまとめる = transient マージ)。
class UndoStack {
public:
    // プレハブ override リストの記録に使うライブラリ (M48e)。EditorApp が起動時に一度設定する。
    // **未設定なら override の記録だけを飛ばす** — Undo 自体は動く
    void SetPrefabLibrary(const PrefabLibrary* lib) { prefabs_ = lib; }

    // ファイル操作エントリ (M51i) と文書エントリ (M93f) の実行に使うコンテキスト (assetDb テーブル更新 /
    // controllers / audio)。EditorApp が OnImGui 冒頭で毎フレーム設定する (未設定なら実行時 WARN + no-op)
    void SetFileOpContext(EngineContext* ctx) { fileOpCtx_ = ctx; }

    // ファイル操作 (Rename/Move/Duplicate/Create) を 1 エントリとして積む (M51i)。
    // serial は現状態を継承する — ディスク操作はシーンを変えないため dirty 判定
    // (StateSerial) を汚さない。session も常に 0 のまま — Play 停止はディスクを
    // 巻き戻さないので、EndPlaySession の一括破棄から外して Undo 手段を残す
    void PushFileOp(const char* label, UndoFileOp op);
    // アセット文書の編集 (Animator Controller / Audio Mixer) を 1 エントリとして積む (M93f)。
    // serial / session の扱いは PushFileOp と同じ (シーンの dirty を汚さず、Play 停止で捨てない)。
    // before == after なら積まない
    void PushDocOp(const char* label, UndoDocOp op);

    // ---- 記録 ----
    void BeginRecord(const char* label, const Selection& selBefore);
    void CaptureBefore(Scene& scene, uint64_t fileId); // op 前の状態 (サブツリー丸ごと)
    void CaptureAfter(Scene& scene, uint64_t fileId);  // op 後の状態 (サブツリー丸ごと)
    // BeginRecord と EndRecord の間で、シーンの編集に文書の before / after を 1 つ添える (M109 ルック窓の適用)。
    // Undo / Redo はシーンと文書を一緒に戻す。文書だけが変わりシーンが同じでもエントリは積まれる (シーンの状態 ID も進む)。
    // 記録中でなければ何もしない。1 回の記録に添えられるのは 1 つ
    void AttachDocument(UndoDocOp op);
    void EndRecord(const Selection& selAfter);          // 変化があればスタックへ積む
    void CancelRecord();
    bool IsRecording() const { return recording_; }

    // 編集の中で構造変更 (コンポーネントの追加・削除、親子付け) をしたか。
    // Apply なら CaptureAfter の前に World::ApplyStructuralChanges を通す — 通さないと
    // 追加したコンポーネントが After に写らず、Undo しても何も戻らないエントリになる
    enum class StructuralChanges { None, Apply };

    // 1 フレームで終わり、Before と After が同じ fids の編集を 1 エントリにする。
    // ★複数フレームに跨ぐ操作や、生成・破棄・複製は Begin / Capture / End を手で書く
    template <typename Edit>
    void Record(const char* label, Scene& scene, const Selection& selection, std::span<const uint64_t> fids,
                StructuralChanges structural, Edit&& edit)
    {
        BeginRecord(label, selection);
        for (uint64_t fid : fids) {
            CaptureBefore(scene, fid);
        }
        edit();
        if (structural == StructuralChanges::Apply) {
            ApplyStructuralChanges(scene);
        }
        for (uint64_t fid : fids) {
            CaptureAfter(scene, fid);
        }
        EndRecord(selection);
    }
    template <typename Edit>
    void Record(const char* label, Scene& scene, const Selection& selection, uint64_t fid,
                StructuralChanges structural, Edit&& edit)
    {
        Record(label, scene, selection, std::span<const uint64_t>(&fid, 1), structural, std::forward<Edit>(edit));
    }

    // ---- 実行 ----
    bool CanUndo() const { return !undo_.empty(); }
    bool CanRedo() const { return !redo_.empty(); }
    void Undo(Scene& scene, Selection& sel);
    void Redo(Scene& scene, Selection& sel);
    const char* NextUndoLabel() const { return undo_.empty() ? "" : undo_.back().label.c_str(); }
    const char* NextRedoLabel() const { return redo_.empty() ? "" : redo_.back().label.c_str(); }

    // ---- Play セッション (Play 中の編集は Stop で破棄する) ----
    void BeginPlaySession() { currentSession_ = ++sessionCounter_; }
    void EndPlaySession();

    // ---- シーンロード / New Scene で全消去 ----
    void ClearAll();

    // ---- ダーティ判定 (M27b) ----
    // 「現在のシーン状態」を識別する単調 ID。Undo/Redo は Entry がスタック間を移動するだけ
    // なので、保存時点まで Undo で戻れば保存時の値に一致する (= clean 判定できる)。
    // EditorApp が保存/ロード成功時の値を記録して比較する
    uint64_t StateSerial() const { return undo_.empty() ? baseSerial_ : undo_.back().serial; }

private:
    struct Entry {
        std::string label;
        nlohmann::json before = nlohmann::json::array(); // ApplyPartial ペイロード (復元)
        nlohmann::json after = nlohmann::json::array();  // ApplyPartial ペイロード (再適用)
        std::vector<uint64_t> createdIds;   // after にあり before に無い → undo で破棄
        std::vector<uint64_t> destroyedIds; // before にあり after に無い → redo で破棄
        std::vector<uint64_t> selBefore, selAfter;
        uint64_t primaryBefore = 0, primaryAfter = 0;
        uint32_t session = 0;
        uint64_t serial = 0; // push 時に採番される状態 ID (StateSerial 用)
        UndoFileOp fileOp;   // kind != None ならファイル操作エントリ (before/after は空、M51i)
        UndoDocOp docOp;     // kind != None なら文書エントリ (before/after は空、M93f)
        UndoDocOp attachedDoc; // kind != None ならシーンの編集に添えた文書 (M109。シーン側の before / after も持つ)
    };

    static void ApplyStructuralChanges(Scene& scene); // Record 用 (ヘッダに World を持ち込まないため)
    static void ApplyStep(Scene& scene, Selection& sel, const nlohmann::json& payload,
                          const std::vector<uint64_t>& destroyFirst,
                          const std::vector<uint64_t>& selIds, uint64_t primary);
    static std::vector<uint64_t> FileIdsOf(const nlohmann::json& arr);

    std::vector<Entry> undo_;
    std::vector<Entry> redo_;

    bool recording_ = false;
    Entry pending_;

    uint32_t sessionCounter_ = 0;
    uint32_t currentSession_ = 0;

    uint64_t serialCounter_ = 0; // 単調増加 (Entry 採番 + ClearAll の基底更新)
    uint64_t baseSerial_ = 0;    // スタックが空のときの状態 ID

    const PrefabLibrary* prefabs_ = nullptr; // override リスト記録用 (M48e)
    EngineContext* fileOpCtx_ = nullptr;     // ファイル操作エントリ (M51i) と文書エントリ (M93f) の実行用
};

// 文書 (JSON) の 1 フレームの前後を比べ、変化をまとめて 1 エントリにする記録器 (M93f)。
// ImGui の連続操作 (スライダのドラッグ・テキスト入力) は IsAnyItemActive が偽になるフレームまで
// 1 つに畳む。文書が切り替わったら畳んでいた分は捨てる (前の文書の after を持たないため)。
// 使い方 (窓の OnImGui): 文書を解決した直後に pre = ToJson(doc)、ImGui::End の直前に
//   recorder.Observe(undo, "label", kind, hash, pre, ToJson(doc), ImGui::IsAnyItemActive());
struct DocUndoRecorder {
    bool pending = false;
    uint64_t hash = 0;
    nlohmann::json before;
    void Observe(UndoStack& undo, const char* label, UndoDocOp::Kind kind, uint64_t docHash,
                 const nlohmann::json& pre, nlohmann::json post, bool anyItemActive);
};

} // namespace mye
