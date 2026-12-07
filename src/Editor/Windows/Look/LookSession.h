//====================================================================================
//                          LookSession.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ルックのセッション層 (試し・適用・戻す・グループ割当。ImGui に依存しない)
//====================================================================================
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include <DirectXMath.h>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Core/Localization/Localization.h"
#include "Engine/Engine/Rendering/LookOverride.h"
#include "Engine/Renderer/PostFx/FxStackAsset.h"

namespace mye {

struct EngineContext;
struct Selection;
class UndoStack;

// ---- 組み込みポストの表 (並び順固定、全体のみ) ----

enum class BuiltinParamType : uint8_t { Float, Int, Color, Bool };

struct BuiltinParam {
    StrId label = StrId::Win_Look;
    BuiltinParamType type = BuiltinParamType::Float;
    float CameraPostFxComponent::*floatField = nullptr;
    int32_t CameraPostFxComponent::*intField = nullptr;
    bool CameraPostFxComponent::*boolField = nullptr;
    DirectX::XMFLOAT4 CameraPostFxComponent::*colorField = nullptr;
    float minValue = 0.0f; // Float のスライダ範囲
    float maxValue = 1.0f;
};

// ON/OFF の写し方: None = 常に ON (トグルなし) / Bool = bool 欄 / Strength = 強さ 0 が OFF の float 欄
enum class BuiltinToggle : uint8_t { None, Bool, Strength };

struct BuiltinEffect {
    StrId name = StrId::Win_Look;
    BuiltinToggle toggle = BuiltinToggle::None;
    bool CameraPostFxComponent::*toggleBool = nullptr;
    float CameraPostFxComponent::*toggleStrength = nullptr;
    float onDefault = 1.0f;     // Strength を ON にするとき、直前の値の覚えが無ければこの値を書く
    bool deferredOnly = false;  // Forward では効かない (SSAO / SSR / TAA)
    StrId note = StrId::Win_Look; // 詳細に出す注記 (Win_Look = 無し)
    std::vector<BuiltinParam> params;
};

const std::vector<BuiltinEffect>& BuiltinEffects();

// ---- ルックのスナップショット (適用中 / 試し) ----

struct LookSnapshot {
    bool hasPostFx = false;            // カメラに CameraPostFxComponent がある (無いときの postFx は土台の値)
    CameraPostFxComponent postFx = {};
    AssetID fxGuid = {};               // postFx.fxStack
    FxStackAsset doc;                  // fxstack 文書 (guid が無ければ空)
};

// セッションが操作に使う外部。Update が毎フレーム渡す
struct LookEnv {
    EngineContext* ctx = nullptr;
    UndoStack* undo = nullptr;
    Selection* selection = nullptr;
    std::wstring scenePath;  // 新規 fxstack の置き場所と名前に使う (空 = シーン未保存)
    bool playing = false;    // Play 中は適用・保存を拒否する
};

// Detached = 試しの元のカメラが今の対象ではない (適用できない)
enum class LookApplyResult : uint8_t { Ok, NothingToApply, PlayMode, NoCamera, Detached, NoPath, Failed };

enum class LookRowDiff : uint8_t { Same, Modified, Added };

// ルック対象カメラ 1 台の「適用中」と「試し」を持つ。試しは適用中の全文コピーで、窓の操作は試しだけを変える。
// 適用 = カメラのエンティティ (CameraPostFx) と fxstack 文書を 1 つの Undo エントリにする。
// メインスレッド専用
class LookSession {
public:
    // 毎フレーム 1 回。対象カメラの解決と適用中の取り直し。試しに変更が無い間は試しが適用中に追従する
    void Update(const LookEnv& env);
    // 試しも土台も捨てる (シーンの切替・新規・読み直し)。新規 fxstack の予約の覚えも捨てる
    void Reset();
    // 持ち主 (カメラ側) の状態だけ捨てる。新規 fxstack の予約 (newDocs_) は残す
    void ClearOwner();

    // ---- 状態 ----
    // 今の対象カメラがあるか
    bool HasCamera() const { return !camera_.IsNull(); }
    EntityID Camera() const { return camera_; }
    // 試しの持ち主のカメラ名。切り離し中は元のカメラの名前 (今の対象ではない)
    const std::string& CameraName() const { return cameraName_; }
    // 変更のある試しが残ったまま、対象カメラが変わった・消えた。試しは描画に渡さず、適用もできない。
    // 元のカメラが対象に戻れば解ける。Revert で今の対象へ読み直す
    bool Detached() const { return detached_; }
    const LookSnapshot& Applied() const { return applied_; }
    const LookSnapshot& Trial() const { return trial_; }
    // 試しの変更の数 (組み込みの効果 1 件ごと + fxstack の追加・削除・変更・並べ替え)
    int ChangeCount() const;
    bool HasChanges() const { return ChangeCount() > 0; }
    // 試しを始めた後に、適用中が外で変わった (Inspector・Undo・別の窓)。自動では合成しない
    bool BaseChanged() const { return baseChanged_; }
    // 試しの版。試しを変えるたびに進む (LookOverride::fxRevision)
    uint64_t TrialRevision() const { return trialRevision_; }
    // 表示用の fxstack ファイル (適用中の GUID の解決先。無ければ空)
    std::wstring FxStackPath() const;
    bool FxStackIsDirty() const;

    // 描画へ渡す試し。変更があるときだけ非 null。次の Update までの間だけ有効
    const LookOverride* RenderOverride();
    // Scene ビューの「ルックを表示」に渡す重ね。includeTrial かつ試しに変更があれば試し (RenderOverride と同じ物)、
    // そうでなければ対象カメラの適用中 (sourceCamera だけ入れた重ね)。対象カメラが無ければ null
    const LookOverride* SceneOverride(bool includeTrial);

    // ---- 組み込みポスト ----
    bool BuiltinOn(int effect) const;
    void SetBuiltinOn(int effect, bool on);
    bool BuiltinModified(int effect) const;
    void RevertBuiltin(int effect);
    // 試しの CameraPostFx を直接編集する (スライダ用)。呼ぶと試しの版が進み、hasPostFx が立つ
    CameraPostFxComponent& EditPostFx();

    // ---- fxstack の行 (添字は Trial().doc.passes) ----
    // 追加。ポストは優先度を末尾へ、表面は並びの末尾 (後勝ち)。id は "<短名>#n" で一意。戻り値 = 行の添字
    int AddEntry(FxStackKind kind, const std::string& shaderName, PostInsertionPoint insertion,
                 bool forceTransparent, float boundsPadding = 0.0f);
    void RemoveEntry(int index);
    int DuplicateEntry(int index);
    // 並べ替え。delta = -1 (前へ) / +1 (後へ)。ポストは優先度の振り直し、表面は並び順 (同じ kind の隣と入れ替え)
    int MoveEntry(int index, int delta);
    void SetEnabled(int index, bool enabled);
    void SetScope(int index, SurfaceScope scope, int tag, int group);
    void SetPostGroup(int index, int group, int maskDilatePx);
    void SetInsertion(int index, PostInsertionPoint insertion);
    // 行のシェーダだけ差し替える (値は保つ。複製して自作にするで使う)
    void ReplaceShader(int index, const std::string& shaderName);
    // 行を直接編集する (Properties ウィジェット用)。呼ぶと試しの版が進む
    FxStackEntry* EditEntry(int index);
    LookRowDiff RowDiff(int index) const;
    // 適用中の同じ id の行 (無ければ nullptr)。窓が「試しで変わった値」の印の基準に使う
    const FxStackEntry* AppliedEntryById(const std::string& id) const;
    // 適用中の同じ id の行へ戻す。適用中に無い行 (追加した行) は削除する
    void RevertEntry(int index);
    // Properties と表面のフラグを既定へ (範囲・有効・シェーダは保つ)。forceTransparent の既定は呼び出し側が渡す
    void ResetEntryToDefaults(int index, bool defaultForceTransparent, float defaultBoundsPadding = 0.0f);

    // ---- 適用・戻す ----
    // 試し → 適用中。1 つの Undo エントリ。カメラに CameraPostFx が無ければ付ける。
    // fxstack が無く試しに行があれば <シーン名>.fxstack.json を予約して参照を入れる
    LookApplyResult Apply();
    // 試しを捨てて適用中に戻す (土台も取り直す)。切り離し中は今の対象カメラへ読み直す
    void Revert();

    // ---- グループ割当 (シーンの編集。試しではない) ----
    int SelectedCount() const;
    int SelectedInGroup(int group) const;
    // 選択中の物の RenderGroup の group ビットを付け外しする。1 Undo エントリ。全ビット 0 になったらコンポーネントを外す。
    // 戻り値 = 変えた物の数
    int AssignGroup(int group, bool add);
    // シーン全体でグループ group に入っている物の数 (実効マスクではなく自分のマスク)
    static int CountInGroup(EngineContext& ctx, int group);

    // ---- 保存 (EditorApp の保存・切替から呼ぶ。セッションの状態に依らない静的関数) ----
    struct SaveReport {
        std::vector<std::wstring> saved;
        std::vector<std::wstring> failed;
    };
    // 未保存の fxstack 文書を全部書く (新規は作る)。シーンが参照しないファイル無しの空文書は書かずに捨てる
    static SaveReport SaveDirtyDocuments(EngineContext& ctx);
    // 未保存の文書を捨てる (保存せずにシーンを切り替えるとき)
    static void DiscardDirtyDocuments(EngineContext& ctx);
    static bool HasDirtyDocuments(EngineContext& ctx);
    // 「名前を付けて保存」で、まだファイルの無い新規 fxstack の予約をシーンの新しい名前へ付け替える
    void RetargetNewDocuments(const std::wstring& oldScenePath, const std::wstring& newScenePath);

    // 新規 fxstack の既定の場所と名前 (<シーンのフォルダ>\<シーン名>.fxstack.json。衝突したら一意名)。
    // シーン未保存 (パス空) は <assetsRoot>\Look.fxstack.json。予約済みで未保存の新規と重ならない
    std::wstring NewFxStackPath(const std::wstring& scenePath, const std::wstring& assetsRoot) const;

private:
    void RefreshApplied();       // 世界から適用中を読み直す (camera_ は解決済み)
    void Touch() { ++trialRevision_; }
    int EffectiveEntryCount() const { return static_cast<int>(trial_.doc.passes.size()); }
    bool InRange(int index) const { return index >= 0 && index < static_cast<int>(trial_.doc.passes.size()); }
    void RenumberPostPriorities();

    LookEnv env_;
    EntityID camera_ = kNullEntity;
    uint64_t cameraFileId_ = 0;
    std::string cameraName_;
    LookSnapshot applied_;
    LookSnapshot trial_;
    LookSnapshot base_;           // 試しを始めた時点の適用中 (外の変更の検出用)
    bool baseChanged_ = false;
    // 試しの持ち主がいる。切り離し中は camera_ が今の対象 (無ければ null)、cameraFileId_ / cameraName_ / ownerEntity_ が持ち主
    bool hasOwner_ = false;
    bool detached_ = false;
    EntityID ownerEntity_ = kNullEntity;
    uint64_t trialRevision_ = 1;
    CameraPostFxComponent baseline_ = {}; // CameraPostFx が無いカメラの土台 (グローバル設定から)
    // 強さ 0 が OFF の効果: OFF にしたときの直前の値 (ON で戻す)。効果の添字 → 値
    std::unordered_map<int, float> strengthMemory_;
    // Apply が予約した新規 fxstack の GUID → 書き先 (保存かシーン切替までの覚え)
    std::unordered_map<uint64_t, std::wstring> newDocs_;
    LookOverride override_;
    LookOverride appliedOverride_; // SceneOverride が返す「適用中」(sourceCamera だけ)
};

} // namespace mye
