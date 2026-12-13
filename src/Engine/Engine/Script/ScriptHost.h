#pragma once
#include <cstdint>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Core/Ecs/Reflection.h" // FieldDesc (FieldDescFromScriptField の戻り値)
#include "Engine/Engine/Script/EngineApiTable.h"
#include "Engine/Engine/Script/ScriptKeys.h" // ScriptStartedKey (snapshot も読む)
#include "Engine/Platform/Input.h"
#include "Shared/ScriptTypes.h"

namespace mye {

class Scene;
class BehaviorTreeSystem;
class ControllerLibrary;
namespace compute {
class ComputeService;
}

// MyeScriptField (DLL 側の 1 フィールド) → FieldDesc (エンジン側のリフレクション)。
// 名前・型・オフセットに加えて v16 の表示メタデータ (displayName / rangeMin / rangeMax)
// を写す (M70d)。文字列は永続コピーになる。
// ★公開しているのは SchemaSelfTest から直接叩いて検査するため — 変換規則が
//   LoadModule の中に埋まっていると、DLL を実際にロードしないと確かめられなくなる
FieldDesc FieldDescFromScriptField(const MyeScriptField& sf);

// GameLogic.dll のホスト (engine_spec.md 5.2 / 8.4)。
// - スクリプト型ごとに動的 ECS コンポーネントを登録する
//   → 状態はアーキタイプカラムに常駐し、Inspector / シリアライズ / ハッシュに自動対応
// - DLL リロード時: レイアウト一致なら関数再バインドのみ、
//   不一致なら World::ReplaceComponentStorage でフィールド単位の移行
// - 実行順: スクリプト型の登録順 → アーキタイプ順 → 行順 (決定論、spec 5.3)
class ScriptHost {
public:
    void Init(Scene* scene);
    void Shutdown();

    // コピーされた DLL をロードして関数テーブルを再バインドする。
    // 旧モジュールは成功時のみ解放される (失敗時は旧ロジックで継続)
    bool LoadModule(const std::wstring& dllPath);
    bool IsLoaded() const { return module_ != nullptr; }
    uint32_t ScriptTypeCount() const { return static_cast<uint32_t>(types_.size()); }

    // v3 (M19) + v6 (M32f) + v7 (M37) + v8 (M45): 共有バッファを接続する
    void SetSharedServices(std::vector<ScriptAudioEvent>* audioQueue, std::wstring* pendingScene,
                           std::vector<EffectSpawnRequest>* effectQueue = nullptr,
                           std::vector<DebugLineCmd>* debugLines = nullptr,
                           uint64_t* audioHandleSeq = nullptr,
                           const InputActions* inputActions = nullptr,
                           int* pendingSaveSlot = nullptr, int* pendingLoadSlot = nullptr,
                           PadVibrationState* padVibration = nullptr,
                           const NetRuntimeInfo* net = nullptr,
                           CursorLockState* cursorLock = nullptr,
                           int* pendingLoadPersistSlot = nullptr,
                           WindowModeState* windowMode = nullptr,
                           std::vector<ScriptMessage>* messageQueue = nullptr)
    {
        apiCtx_.messageQueue = messageQueue;                     // v33 (M93e)。null = SendScriptMessage が 0 を返す
        apiCtx_.pendingLoadPersistSlot = pendingLoadPersistSlot; // v16 (M70c)
        apiCtx_.windowMode = windowMode;                         // v19。null = Set が no-op
        apiCtx_.audioQueue = audioQueue;
        apiCtx_.pendingScene = pendingScene;
        apiCtx_.effectQueue = effectQueue;
        apiCtx_.debugLines = debugLines;
        apiCtx_.audioHandleSeq = audioHandleSeq;
        apiCtx_.inputActions = inputActions;
        apiCtx_.pendingSaveSlot = pendingSaveSlot;
        apiCtx_.pendingLoadSlot = pendingLoadSlot;
        apiCtx_.padVibration = padVibration;
        apiCtx_.net = net; // v13 (M52i)。null = ネット非使用
        apiCtx_.cursorLock = cursorLock; // v15 (M64a)。null = 該当スロットが no-op
    }

    // v21: コンピュート ABI の実体。null のスロットは 0 / no-op。起動時に 1 回
    void SetComputeAbi(ComputeAbiRunner* runner, GraphicsDevice* device, ShaderManager* shaders,
                       TextureLibrary* textures)
    {
        apiCtx_.computeAbi = runner;
        apiCtx_.graphicsDevice = device;
        apiCtx_.shaderManager = shaders;
        apiCtx_.textureLibrary = textures;
    }

    // v18: 開発中の実行か (EngineConfig::developmentRun)。プロセスの定数なので起動時に 1 回だけ呼ぶ
    void SetDevelopmentRun(bool on) { apiCtx_.developmentRun = on ? 1 : 0; }

    // v24: ナビメッシュのクエリの引き先 (NavSystem は EngineLoop / HeadlessSim の所有)。起動時に 1 回
    void SetNavSystem(NavSystem* nav) { apiCtx_.nav = nav; }

    // v31 (M94n): タイルの操作の引き先と、SpriteByName が相対パスを解く assets の根。起動時に 1 回
    void SetTilemapService(TilemapSystem* tilemap, const std::wstring& assetsRoot)
    {
        apiCtx_.tilemap = tilemap;
        apiCtx_.assetsRoot = assetsRoot;
    }

    // v27: BT の ABI の引き先と、C++ タスクの登録先 (bt->Tasks())。読み込み済みの DLL のタスクもここで渡す。起動時に 1 回
    void SetBehaviorTree(BehaviorTreeSystem* bt, const ControllerLibrary* controllers);

    // v29 (M91e): Compute.ForEach の引き先。読み込み済みの DLL のカーネル表・宣言表と kernelDir 直下の *.kernel.hlsl の
    // 検査結果を渡し、以後は DLL を読み込むたび (ホットリロード含む) に同じ世代の表へ丸ごと差し替える。
    // DLL・ComputeService のどちらが先でもよい。起動時に 1 回 (kernelDir が空ならソースの走査はしない)
    void SetComputeService(compute::ComputeService* service, const std::wstring& kernelDir);

    // v14 (M59k): 今 tick の接触列を繋ぐ / 外す。毎 tick 呼ぶ (tick 頭で nullptr、物理 Update の直後に実体)。
    // 理由は EngineApiTable.h の contacts
    void SetTickContacts(const std::vector<SolidContact>* contacts) { apiCtx_.contacts = contacts; }

    // シーン遷移 (M19.4): Start 済み記録をクリアして新シーンのエンティティで Start を再実行させる
    void ClearStarted() { started_.clear(); }
    // sim スナップショット (M52d): Start 済み記録は sim 状態。SimSnapshot 専用。
    // ★std::set なので走査順が決定論。unordered_set に戻すなら書き出し側で昇順に整列する
    std::set<ScriptStartedKey>& StartedForSnapshot() { return started_; }

    // この ECS コンポーネント型が C++ スクリプト (GameLogic.dll の REGISTER_SCRIPT) か。インスペクターの Compute 欄の出し分け用
    bool IsScriptComponent(ComponentTypeId type) const;
    // UI イベント配線 (M111n) の Inspector / WARN 用。この型が OnMessage を持つか (スクリプト型でなければ false)
    bool HasMessageHandler(ComponentTypeId type) const;
    // e が OnMessage を持つ C++ スクリプトを 1 つでも持つか。TickRunner の「受け手が無い」WARN の判定 (読むだけ)
    bool EntityHasMessageHandler(EntityID e) const;
    // この型が UI_MESSAGES で宣言した名前 (宣言順)。スクリプト型でなければ null、宣言が無ければ空
    const std::vector<std::string>* MessageNames(ComponentTypeId type) const;

    // 毎 tick、フェーズ 3/5 で呼ぶ (Play 中のみ)
    // v31 (M94h): 手触りの出力倍率 (出力レーン) の書き先。起動時に 1 回 (null = SetFeelOutputScale が no-op)
    void SetFeelOutputScale(FeelOutputScale* scale) { apiCtx_.feelOutputScale = scale; }
    // v31 (M94h): この tick でゲート対象が進むか (IsSimStepping の答え)。TickRunner がスクリプト層の前に毎 tick 書く
    void SetSimStepping(bool stepping) { apiCtx_.simStepping = stepping; }

    void SetTickContext(const InputSnapshot& input, uint64_t tickIndex, float dt, uint32_t playerCount);
    void RunStartAndUpdate(); // フェーズ 3: 新規インスタンスの Start → 全 Update
    void RunLateUpdate();     // フェーズ 5

    // CollisionSystem からのトリガーイベント配信 (self のスクリプトへ)
    void DispatchTrigger(EntityID self, EntityID other, bool enter);
    // ソリッド衝突イベント配信 (M28c)。kind: 0=enter 1=stay 2=exit。
    // normal は「相手→自分」方向 (ワールド)。enter のみ normal 付きで届く
    void DispatchCollision(EntityID self, EntityID other, int kind, MyeVec3 normal);
    // 破壊イベント配信 (v22、M80l)。root にあるスクリプトへ、分かれた塊のリーダー (piece)・
    // その塊で荷重最大の破片の原点 (point)・その荷重 (impulse) を渡す (FractureSystem から)
    void DispatchBreak(EntityID root, EntityID piece, MyeVec3 point, float impulse);
    // スクリプト間メッセージの配達 (v33、M93e)。target に付いた全スクリプトの OnMessage へ (from, nameHash, value) を渡す。
    // 呼ぶのは TickRunner の配達点だけ (配る順はキューに積まれた順)。★名前は Win32 の DispatchMessage マクロを避けている
    void DispatchScriptMessage(EntityID target, EntityID from, uint64_t nameHash, int32_t value);

private:
    struct ScriptType {
        std::string name; // エンジン側コピー (DLL 文字列に依存しない)
        ComponentTypeId componentId = kInvalidComponentType;
        uint64_t layoutHash = 0;
        // 現行 DLL 内の関数 (リロードで差し替わる)。orphan (新 DLL に型が無い) なら null
        void (*start)(void*, MyeUpdateContext*) = nullptr;
        void (*update)(void*, MyeUpdateContext*) = nullptr;
        void (*lateUpdate)(void*, MyeUpdateContext*) = nullptr;
        void (*onTriggerEnter)(void*, MyeUpdateContext*, MyeEntityId) = nullptr;
        void (*onTriggerExit)(void*, MyeUpdateContext*, MyeEntityId) = nullptr;
        void (*onCollisionEnter)(void*, MyeUpdateContext*, MyeEntityId, MyeVec3) = nullptr;
        void (*onCollisionStay)(void*, MyeUpdateContext*, MyeEntityId) = nullptr;
        void (*onCollisionExit)(void*, MyeUpdateContext*, MyeEntityId) = nullptr;
        void (*onBreak)(void*, MyeUpdateContext*, MyeEntityId, MyeVec3, float) = nullptr;
        void (*onMessage)(void*, MyeUpdateContext*, MyeEntityId, uint64_t, int32_t) = nullptr; // v33 (M93e)
        // v38 (M111n): UI_MESSAGES の宣言名 (文字列は DLL 解放後も有効なようにコピー)。Inspector の候補だけに使う
        std::vector<std::string> messageNames;
    };

    enum class Phase { StartAndUpdate, LateUpdate };
    void RunPhase(Phase phase);
    void BuildApiTable();
    ScriptType* FindType(const char* name);
    // 読み込み済みの DLL の BT タスクを BT の登録表へ写す (DLL・BT のどちらが先に用意されてもよい)
    void PublishBtTasks();
    // 現行モジュールのカーネル表と宣言表を ComputeService へ丸ごと渡す (DLL・ComputeService のどちらが先でもよい)
    void PublishCompute();

    Scene* scene_ = nullptr;
    void* module_ = nullptr; // HMODULE (現行 DLL)
    ScriptApiContext apiCtx_ = {}; // api_ の engine が指すコンテキスト (安定アドレス)
    MyeEngineApi api_ = {};
    std::deque<ScriptType> types_; // deque: name の c_str() 安定性のため
    // Start 済みインスタンス。キーは (エンティティ, スクリプト型) の組 (M64b)。
    // std::set = 走査順が決定論 (SimSnapshot がそのまま書ける)
    std::set<ScriptStartedKey> started_;
    // 現行 DLL の BT タスクの記述子 (DLL 内を指す。登録表へ写した後は登録表が名前・フィールドをコピーして持つ)
    std::vector<MyeBtTaskDesc> btTasks_;
    BehaviorTreeSystem* behaviorTree_ = nullptr;
    // Compute.ForEach (v29)。moduleKernels_ は現行 DLL 内を指す (DLL と同じ世代で差し替わる)。宣言表は文字列をコピーして持つ
    compute::ComputeService* compute_ = nullptr;
    std::wstring kernelDir_;
    std::vector<MyeKernelDesc> moduleKernels_;
    std::map<std::string, std::set<std::string>> moduleDeclarations_;

    // tick コンテキスト
    InputSnapshot input_ = {};
    uint64_t tickIndex_ = 0;
    float dt_ = 1.0f / 60.0f;
};

} // namespace mye
