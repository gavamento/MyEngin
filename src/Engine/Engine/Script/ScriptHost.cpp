#include "Engine/Engine/Script/ScriptHost.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <unordered_set>
#include <vector>

#include <Windows.h>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Diagnostics/Profiler.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/AI/BehaviorTreeSystem.h"
#include "Engine/Engine/Compute/ComputeService.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Engine/Script/EngineApiTable.h"
#include "Engine/Platform/PathUtil.h"

namespace mye {
namespace {

// MyeFieldType → FieldType。公開していない番号は nullopt。
// ★以前は EntityRef までしか無く、AssetRef / String64 / Float4x4 / String256 が Float に化けていた —
//   保存・Inspector・状態移行がそのフィールドを 4 バイトの float として扱う
std::optional<FieldType> ToFieldTypeImpl(int32_t t)
{
    switch (t) {
    case MYE_FIELD_FLOAT:    return FieldType::Float;
    case MYE_FIELD_INT32:    return FieldType::Int32;
    case MYE_FIELD_UINT32:   return FieldType::UInt32;
    case MYE_FIELD_UINT64:   return FieldType::UInt64;
    case MYE_FIELD_BOOL:     return FieldType::Bool;
    case MYE_FIELD_FLOAT2:   return FieldType::Float2;
    case MYE_FIELD_FLOAT3:   return FieldType::Float3;
    case MYE_FIELD_FLOAT4:   return FieldType::Float4;
    case MYE_FIELD_QUAT:     return FieldType::Quat;
    case MYE_FIELD_COLOR:    return FieldType::Color;
    case MYE_FIELD_ENTITYREF: return FieldType::EntityRef;
    case MYE_FIELD_ASSETREF:  return FieldType::AssetRef;
    case MYE_FIELD_STRING64:  return FieldType::String64;
    case MYE_FIELD_FLOAT4X4:  return FieldType::Float4x4;
    case MYE_FIELD_STRING256: return FieldType::String256;
    }
    return std::nullopt;
}

// スクリプトのコールバックを呼んでいる間だけ、実行中のスクリプト型名を ctx へ立てる (ForEach の宣言判定の入力)。
// 入れ子になっても元の値へ戻す
class RunningScriptScope {
public:
    RunningScriptScope(ScriptApiContext& ctx, const char* scriptName)
        : ctx_(ctx)
        , previous_(ctx.runningScript)
    {
        ctx_.runningScript = scriptName;
    }
    ~RunningScriptScope() { ctx_.runningScript = previous_; }
    RunningScriptScope(const RunningScriptScope&) = delete;
    RunningScriptScope& operator=(const RunningScriptScope&) = delete;

private:
    ScriptApiContext& ctx_;
    const char* previous_;
};

} // namespace

// ---- MyeScriptField → FieldDesc (M70d) ----
// スクリプトのフィールド表を作るのはこの 1 本きり。
// ★DLL 内の文字列はリロードで解放されるので、name も displayName も永続コピーを作る (解放はしない)。
// minVal == maxVal は「範囲無し」= ドラッグ入力 (Reflection.h の規約)
FieldDesc FieldDescFromScriptField(const MyeScriptField& sf)
{
    FieldDesc fd;
    fd.name = _strdup(sf.name);
    fd.type = ToFieldTypeImpl(sf.type).value_or(FieldType::Float); // 未知の番号は LoadModule が先に拒否する
    fd.offset = sf.offset;
    fd.flags = kFieldNone;
    fd.minVal = sf.rangeMin;
    fd.maxVal = sf.rangeMax;
    // v16 (M70c で予約 → M70d で読む)。null なら Inspector は name をそのまま出す
    fd.displayName = (sf.displayName != nullptr) ? _strdup(sf.displayName) : nullptr;
    return fd;
}

// ---- C ABI テーブル構築 ----
// engine ポインタは apiCtx_ (ScriptApiContext)。テーブル本体は EngineApiTable.cpp に
// 共通実装があり、C# の ManagedHost と同一の Transform/Log/Input/Random を共有する
void ScriptHost::BuildApiTable()
{
    apiCtx_.scene = scene_;
    apiCtx_.input = input_;
    apiCtx_.tickIndex = tickIndex_;
    apiCtx_.dt = dt_;
    BuildEngineApi(api_, &apiCtx_);
}

void ScriptHost::DispatchTrigger(EntityID self, EntityID other, bool enter)
{
    World& world = scene_->GetWorld();
    for (ScriptType& type : types_) { // 登録順 (決定論)
        auto fn = enter ? type.onTriggerEnter : type.onTriggerExit;
        if (!fn) {
            continue;
        }
        void* state = world.GetComponentRaw(self, type.componentId);
        if (!state) {
            continue;
        }
        MyeUpdateContext ctx;
        ctx.dt = dt_;
        ctx.tickIndex = tickIndex_;
        ctx.self = ToShared(self);
        ctx.api = &api_;
        const RunningScriptScope running(apiCtx_, type.name.c_str());
        fn(state, &ctx, ToShared(other));
    }
}

void ScriptHost::DispatchCollision(EntityID self, EntityID other, int kind, MyeVec3 normal)
{
    World& world = scene_->GetWorld();
    for (ScriptType& type : types_) { // 登録順 (決定論)
        const bool has = (kind == 0 && type.onCollisionEnter)
                      || (kind == 1 && type.onCollisionStay)
                      || (kind == 2 && type.onCollisionExit);
        if (!has) {
            continue;
        }
        void* state = world.GetComponentRaw(self, type.componentId);
        if (!state) {
            continue;
        }
        MyeUpdateContext ctx;
        ctx.dt = dt_;
        ctx.tickIndex = tickIndex_;
        ctx.self = ToShared(self);
        ctx.api = &api_;
        const RunningScriptScope running(apiCtx_, type.name.c_str());
        if (kind == 0) {
            type.onCollisionEnter(state, &ctx, ToShared(other), normal);
        } else if (kind == 1) {
            type.onCollisionStay(state, &ctx, ToShared(other));
        } else {
            type.onCollisionExit(state, &ctx, ToShared(other));
        }
    }
}

void ScriptHost::DispatchBreak(EntityID root, EntityID piece, MyeVec3 point, float impulse)
{
    World& world = scene_->GetWorld();
    for (ScriptType& type : types_) { // 登録順 (決定論)
        if (!type.onBreak) {
            continue;
        }
        void* state = world.GetComponentRaw(root, type.componentId);
        if (!state) {
            continue;
        }
        MyeUpdateContext ctx;
        ctx.dt = dt_;
        ctx.tickIndex = tickIndex_;
        ctx.self = ToShared(root);
        ctx.api = &api_;
        const RunningScriptScope running(apiCtx_, type.name.c_str());
        type.onBreak(state, &ctx, ToShared(piece), point, impulse);
    }
}

void ScriptHost::DispatchScriptMessage(EntityID target, EntityID from, uint64_t nameHash, int32_t value)
{
    World& world = scene_->GetWorld();
    for (ScriptType& type : types_) { // 登録順 (決定論)
        if (!type.onMessage) {
            continue;
        }
        void* state = world.GetComponentRaw(target, type.componentId);
        if (!state) {
            continue; // 破棄済み / そのスクリプトを持たない target は黙って捨てる (送り手には分からない)
        }
        MyeUpdateContext ctx;
        ctx.dt = dt_;
        ctx.tickIndex = tickIndex_;
        ctx.self = ToShared(target);
        ctx.api = &api_;
        const RunningScriptScope running(apiCtx_, type.name.c_str());
        type.onMessage(state, &ctx, ToShared(from), nameHash, value);
    }
}

void ScriptHost::Init(Scene* scene)
{
    scene_ = scene;
    BuildApiTable();
}

void ScriptHost::SetBehaviorTree(BehaviorTreeSystem* bt, const ControllerLibrary* controllers)
{
    apiCtx_.behaviorTree = bt;
    apiCtx_.controllers = controllers;
    behaviorTree_ = bt;
    PublishBtTasks();
}

void ScriptHost::SetComputeService(compute::ComputeService* service, const std::wstring& kernelDir)
{
    compute_ = service;
    kernelDir_ = kernelDir;
    apiCtx_.compute = service;
    apiCtx_.computeLane = compute::CallerKind::Cpp;
    PublishCompute();
}

void ScriptHost::PublishCompute()
{
    if (compute_ == nullptr) {
        return;
    }
    std::vector<compute::ComputeKernelDesc> descs;
    descs.reserve(moduleKernels_.size());
    for (const MyeKernelDesc& k : moduleKernels_) {
        descs.push_back(compute::KernelDescFromAbi(k, compute::CallerKind::Cpp));
    }
    compute_->ReplaceKernels(compute::CallerKind::Cpp, descs);
    compute_->ReplaceDeclarations(compute::CallerKind::Cpp, moduleDeclarations_);
    if (kernelDir_.empty()) {
        return;
    }
    compute_->ScanKernelSources(kernelDir_);
    compute_->VerifyKernelSourceAgreement();
    // 宣言したのにカーネルのファイルが無い (呼べば失敗する)。読込のたびに 1 回ずつ知らせる
    for (const auto& decl : moduleDeclarations_) {
        for (const std::string& kernel : decl.second) {
            if (!compute_->HasKernelSource(kernel)) {
                MYE_LOG_WARN("[compute] script '%s' declares kernel '%s' but %s.kernel.hlsl was not found in %s",
                             decl.first.c_str(), kernel.c_str(), kernel.c_str(), WideToUtf8(kernelDir_).c_str());
            }
        }
    }
}

void ScriptHost::PublishBtTasks()
{
    if (behaviorTree_ != nullptr) {
        behaviorTree_->Tasks().Update(&api_, btTasks_.data(), static_cast<uint32_t>(btTasks_.size()));
    }
}

void ScriptHost::Shutdown()
{
    // 登録表の関数ポインタは DLL 内を指すので、解放の前に外す
    if (behaviorTree_ != nullptr) {
        behaviorTree_->Tasks().Clear();
        behaviorTree_ = nullptr;
    }
    btTasks_.clear();
    // カーネル表の関数ポインタも DLL 内を指すので、解放の前に外す
    moduleKernels_.clear();
    moduleDeclarations_.clear();
    PublishCompute();
    if (module_) {
        FreeLibrary(static_cast<HMODULE>(module_));
        module_ = nullptr;
    }
}

bool ScriptHost::IsScriptComponent(ComponentTypeId type) const
{
    for (const ScriptType& t : types_) {
        if (t.componentId == type) {
            return true;
        }
    }
    return false;
}

bool ScriptHost::HasMessageHandler(ComponentTypeId type) const
{
    for (const ScriptType& t : types_) {
        if (t.componentId == type) {
            return t.onMessage != nullptr;
        }
    }
    return false;
}

bool ScriptHost::EntityHasMessageHandler(EntityID e) const
{
    World& world = scene_->GetWorld();
    for (const ScriptType& t : types_) {
        if (t.onMessage != nullptr && world.GetComponentRaw(e, t.componentId) != nullptr) {
            return true;
        }
    }
    return false;
}

const std::vector<std::string>* ScriptHost::MessageNames(ComponentTypeId type) const
{
    for (const ScriptType& t : types_) {
        if (t.componentId == type) {
            return &t.messageNames;
        }
    }
    return nullptr;
}

ScriptHost::ScriptType* ScriptHost::FindType(const char* name)
{
    for (ScriptType& t : types_) {
        if (t.name == name) {
            return &t;
        }
    }
    return nullptr;
}

bool ScriptHost::LoadModule(const std::wstring& dllPath)
{
    HMODULE fresh = LoadLibraryW(dllPath.c_str());
    if (!fresh) {
        MYE_LOG_ERROR("[dll] LoadLibrary failed: %s (%lu)", WideToUtf8(dllPath).c_str(),
                      GetLastError());
        return false;
    }
    auto getModule =
        reinterpret_cast<MyeGetModuleFn>(GetProcAddress(fresh, "GameLogic_GetModule"));
    if (!getModule) {
        MYE_LOG_ERROR("[dll] GameLogic_GetModule not found");
        FreeLibrary(fresh);
        return false;
    }
    const MyeScriptModule* mod = getModule(&api_);
    if (!mod || mod->apiVersion != MYE_API_VERSION) {
        MYE_LOG_ERROR("[dll] API version mismatch (dll=%u, engine=%u) - rebuild GameLogic",
                      mod ? mod->apiVersion : 0, MYE_API_VERSION);
        FreeLibrary(fresh);
        return false;
    }

    World& world = scene_->GetWorld();

    // ★名前順に登録する (DLL 内の静的初期化順は Debug/Release で異なり得る。実行順と TypeId を構成非依存にする)
    std::vector<const MyeScriptDesc*> sorted;
    sorted.reserve(mod->scriptCount);
    for (uint32_t i = 0; i < mod->scriptCount; ++i) {
        sorted.push_back(&mod->scripts[i]);
    }
    std::sort(sorted.begin(), sorted.end(), [](const MyeScriptDesc* a, const MyeScriptDesc* b) {
        return strcmp(a->name, b->name) < 0;
    });

    // 公開していない型番号のフィールドを持つ DLL はロードごと拒否する。
    // ★登録を 1 つでも始める前に見る — 途中で止めると新旧の型が混ざる
    for (const MyeScriptDesc* sdp : sorted) {
        for (uint32_t f = 0; f < sdp->fieldCount; ++f) {
            if (!ToFieldTypeImpl(sdp->fields[f].type)) {
                MYE_LOG_ERROR("[dll] script '%s' field '%s' has unsupported type %d - rebuild GameLogic",
                              sdp->name, sdp->fields[f].name, static_cast<int>(sdp->fields[f].type));
                FreeLibrary(fresh);
                return false;
            }
        }
    }

    // 新 DLL に存在する型を反映
    std::unordered_set<std::string> present;
    for (const MyeScriptDesc* sdp : sorted) {
        const MyeScriptDesc& sd = *sdp;
        present.insert(sd.name);

        ScriptType* type = FindType(sd.name);
        const bool isNew = (type == nullptr);
        if (isNew) {
            types_.push_back({});
            type = &types_.back();
            type->name = sd.name; // コピー (旧 DLL 解放後も有効)
        }

        // ComponentDesc を構築 (名前は ScriptType::name — deque なので c_str 安定)
        ComponentDesc cd;
        cd.name = type->name.c_str();
        cd.nameHash = HashStr(type->name);
        cd.size = sd.stateSize;
        cd.align = sd.stateAlign;
        cd.flags = kComponentScriptState;
        cd.construct = sd.construct;
        cd.fields.reserve(sd.fieldCount);
        for (uint32_t f = 0; f < sd.fieldCount; ++f) {
            // 表示名 / スライダ範囲もここで写る (M70d)
            cd.fields.push_back(FieldDescFromScriptField(sd.fields[f]));
        }

        if (isNew) {
            // 登録表はプロセス共有で、同じ名前の型は Register が既存の id を返すだけ。別の ScriptHost (selftest が
            // 1 プロセスに順に立てる HeadlessSim) が先に登録した型の construct は、そちらが解放した DLL を指したまま
            // になるので、今の DLL のものへ差し替える
            const ComponentTypeId known = ComponentRegistry::Get().FindByNameHash(cd.nameHash);
            if (known != kInvalidComponentType) {
                type->componentId = known;
                ComponentRegistry::Get().UpdateDesc(known, std::move(cd));
            } else {
                type->componentId = ComponentRegistry::Get().Register(std::move(cd));
            }
            MYE_LOG_INFO("[dll] script registered: %s (%u bytes, %u fields)", type->name.c_str(),
                         sd.stateSize, sd.fieldCount);
        } else if (type->layoutHash != sd.layoutHash
                   || ComponentRegistry::Get().Desc(type->componentId).size != sd.stateSize) {
            // レイアウト変更 → フィールド単位の移行 (名前+型一致のみ保持)
            world.ReplaceComponentStorage(type->componentId, std::move(cd));
            MYE_LOG_INFO("[dll] script layout migrated: %s", type->name.c_str());
        } else {
            // レイアウト同一でも関数ポインタ (construct) は新 DLL に差し替える
            ComponentRegistry::Get().UpdateDesc(type->componentId, std::move(cd));
        }

        type->layoutHash = sd.layoutHash;
        type->start = sd.start;
        type->update = sd.update;
        type->lateUpdate = sd.lateUpdate;
        type->onTriggerEnter = sd.onTriggerEnter;
        type->onTriggerExit = sd.onTriggerExit;
        type->onCollisionEnter = sd.onCollisionEnter;
        type->onCollisionStay = sd.onCollisionStay;
        type->onCollisionExit = sd.onCollisionExit;
        type->onBreak = sd.onBreak;
        type->onMessage = sd.onMessage; // v33 (M93e)
        // v38 (M111n): 宣言名は文字列ごとコピー。無くなった宣言もここで消える (ホットリロードで宣言を外した場合)
        type->messageNames.clear();
        for (uint32_t k = 0; k < sd.messageNameCount && sd.messageNames != nullptr; ++k) {
            if (sd.messageNames[k] != nullptr) {
                type->messageNames.emplace_back(sd.messageNames[k]);
            }
        }
    }

    // 新 DLL に無くなった型: ロジックを外す (状態は残す — 復活したら再バインドされる)
    for (ScriptType& t : types_) {
        if (!present.contains(t.name)) {
            if (t.update || t.start || t.lateUpdate) {
                MYE_LOG_WARN("[dll] script '%s' removed from module (state kept, logic detached)",
                             t.name.c_str());
            }
            t.start = nullptr;
            t.update = nullptr;
            t.lateUpdate = nullptr;
            t.onTriggerEnter = nullptr;
            t.onTriggerExit = nullptr;
            t.onCollisionEnter = nullptr;
            t.onCollisionStay = nullptr;
            t.onCollisionExit = nullptr;
            t.onBreak = nullptr;
            t.onMessage = nullptr;
            t.messageNames.clear();
            // ★construct も外す。旧 DLL の関数が registry に残ると、この型を持つエンティティのアーキタイプ
            //   移動 (AddRow) だけで解放済みのコードを呼ぶ。null の型は ConstructComponent がゼロで埋める
            const ComponentDesc& desc = ComponentRegistry::Get().Desc(t.componentId);
            if (desc.construct != nullptr) {
                ComponentDesc detached = desc;
                detached.construct = nullptr;
                ComponentRegistry::Get().UpdateDesc(t.componentId, std::move(detached));
            }
        }
    }

    // BT の C++ タスク: 登録表を新 DLL の記述子へ差し替える (旧 DLL の関数ポインタを外してから旧 DLL を解放する)
    btTasks_.assign(mod->btTasks, mod->btTasks + mod->btTaskCount);
    PublishBtTasks();

    // Compute.ForEach のカーネル表と宣言表: モジュールのコードと同じ世代で丸ごと差し替える (D28-a)。
    // スクリプトの Start より前に揃い、旧 DLL を解放する前に旧 DLL の関数ポインタが外れる
    moduleKernels_.clear();
    if (mod->kernels != nullptr) {
        moduleKernels_.assign(mod->kernels, mod->kernels + mod->kernelCount);
    }
    moduleDeclarations_.clear();
    for (const MyeScriptDesc* sdp : sorted) {
        if (sdp->kernelNames == nullptr || sdp->kernelNameCount == 0) {
            continue;
        }
        std::set<std::string>& names = moduleDeclarations_[sdp->name];
        for (uint32_t k = 0; k < sdp->kernelNameCount; ++k) {
            if (sdp->kernelNames[k] != nullptr) {
                names.insert(sdp->kernelNames[k]);
            }
        }
    }
    PublishCompute();

    // 旧 DLL を解放 (関数テーブルは全て差し替え済み。フェーズ 2 = スクリプト非実行中)
    if (module_) {
        FreeLibrary(static_cast<HMODULE>(module_));
    }
    module_ = fresh;
    MYE_LOG_INFO("[dll] GameLogic loaded: %s (%u scripts)", WideToUtf8(dllPath).c_str(),
                 mod->scriptCount);
    return true;
}

void ScriptHost::SetTickContext(const InputSnapshot& input, uint64_t tickIndex, float dt,
                                uint32_t playerCount)
{
    input_ = input;
    tickIndex_ = tickIndex;
    dt_ = dt;
    // api_ の engine が指す apiCtx_ も同期 (KeyDown 等が現 tick の入力を読むため)
    apiCtx_.input = input;
    apiCtx_.tickIndex = tickIndex;
    apiCtx_.dt = dt;
    apiCtx_.playerCount = playerCount;
}

void ScriptHost::RunPhase(Phase phase)
{
    World& world = scene_->GetWorld();
    if (phase == Phase::StartAndUpdate) {
        std::erase_if(started_, [&world](const ScriptStartedKey& key) {
            const EntityID e{static_cast<uint32_t>(key.entity >> 32),
                             static_cast<uint32_t>(key.entity)};
            return !world.IsAlive(e) || !world.HasComponent(e, static_cast<ComponentTypeId>(key.script));
        });
    }
    for (ScriptType& type : types_) { // 登録順 (決定論)
        const bool wantStart = (phase == Phase::StartAndUpdate) && type.start != nullptr;
        auto fn = (phase == Phase::StartAndUpdate) ? type.update : type.lateUpdate;
        if (!fn && !wantStart) {
            continue;
        }
        const ComponentTypeId req[] = { type.componentId };
        world.ForEachArchetype(req, [&](Archetype& arch) {
            const int ci = arch.FindTypeIndex(type.componentId);
            const uint32_t count = arch.Count(); // 開始時の行数で固定
            for (uint32_t row = 0; row < count; ++row) {
                if (!IsEntityActive(world, arch.EntityAt(row))) {
                    continue; // 無効エンティティのスクリプトは走らせない (M10)
                }
                MyeUpdateContext ctx;
                ctx.dt = dt_;
                ctx.tickIndex = tickIndex_;
                ctx.self = ToShared(arch.EntityAt(row));
                ctx.api = &api_;
                void* state = arch.GetPtr(ci, row);
                const RunningScriptScope running(apiCtx_, type.name.c_str());
                const prof::ItemScope timing("script", type.name.c_str(), arch.EntityAt(row).index,
                                             arch.EntityAt(row).generation);
                if (wantStart) {
                    const ScriptStartedKey key = MakeScriptStartedKey(arch.EntityAt(row), type.componentId);
                    if (!started_.contains(key)) {
                        started_.insert(key);
                        type.start(state, &ctx);
                    }
                }
                if (fn) {
                    fn(state, &ctx);
                }
            }
        });
    }
}

void ScriptHost::RunStartAndUpdate()
{
    RunPhase(Phase::StartAndUpdate);
}

void ScriptHost::RunLateUpdate()
{
    RunPhase(Phase::LateUpdate);
}

} // namespace mye
