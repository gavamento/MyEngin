//====================================================================================
//                          LookSession.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ルックのセッション層の実装 (試し・適用・戻す・グループ割当・保存の補助)
//====================================================================================
#include "Editor/Windows/Look/LookSession.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <span>
#include <system_error>

#include "Editor/Asset/AssetOps.h"
#include "Editor/Scene/Selection.h"
#include "Editor/Undo/UndoStack.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Engine/Asset/AssetDatabase.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Engine/Engine/Rendering/CameraSelect.h"
#include "Engine/Engine/Rendering/RenderSystem.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/Scene/RenderGroups.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Device/GpuResources.h"

namespace mye {

namespace fs = std::filesystem;

namespace {

using C = CameraPostFxComponent;

BuiltinParam FloatParam(StrId label, float C::*field, float lo, float hi)
{
    BuiltinParam p;
    p.label = label;
    p.type = BuiltinParamType::Float;
    p.floatField = field;
    p.minValue = lo;
    p.maxValue = hi;
    return p;
}

BuiltinParam IntParam(StrId label, int32_t C::*field)
{
    BuiltinParam p;
    p.label = label;
    p.type = BuiltinParamType::Int;
    p.intField = field;
    return p;
}

BuiltinParam BoolParam(StrId label, bool C::*field)
{
    BuiltinParam p;
    p.label = label;
    p.type = BuiltinParamType::Bool;
    p.boolField = field;
    return p;
}

BuiltinParam ColorParam(StrId label, DirectX::XMFLOAT4 C::*field)
{
    BuiltinParam p;
    p.label = label;
    p.type = BuiltinParamType::Color;
    p.colorField = field;
    return p;
}

BuiltinEffect AlwaysOn(StrId name, std::vector<BuiltinParam> params)
{
    BuiltinEffect e;
    e.name = name;
    e.params = std::move(params);
    return e;
}

BuiltinEffect WithBool(StrId name, bool C::*toggle, std::vector<BuiltinParam> params)
{
    BuiltinEffect e;
    e.name = name;
    e.toggle = BuiltinToggle::Bool;
    e.toggleBool = toggle;
    e.params = std::move(params);
    return e;
}

BuiltinEffect WithStrength(StrId name, float C::*toggle, float onDefault, std::vector<BuiltinParam> params)
{
    BuiltinEffect e;
    e.name = name;
    e.toggle = BuiltinToggle::Strength;
    e.toggleStrength = toggle;
    e.onDefault = onDefault;
    e.params = std::move(params);
    return e;
}

// 範囲は Components.cpp の CameraPostFx のリフレクション (MYE_FIELD_RANGE) と同じ
std::vector<BuiltinEffect> BuildEffects()
{
    std::vector<BuiltinEffect> v;
    v.push_back(AlwaysOn(StrId::Look_Bi_Exposure, { FloatParam(StrId::Look_P_Exposure, &C::exposure, 0.0f, 8.0f),
                                                    IntParam(StrId::Look_P_Tonemap, &C::tonemapMode) }));
    v.push_back(WithBool(StrId::Look_Bi_Bloom, &C::bloomOn,
                         { FloatParam(StrId::Look_P_Threshold, &C::bloomThreshold, 0.0f, 8.0f),
                           FloatParam(StrId::Look_P_Intensity, &C::bloomIntensity, 0.0f, 4.0f) }));
    v.push_back(WithBool(StrId::Look_Bi_Fxaa, &C::fxaaOn, {}));
    v.push_back(WithStrength(StrId::Look_Bi_Chrom, &C::chromAberration, 0.005f,
                             { FloatParam(StrId::Look_P_Strength, &C::chromAberration, 0.0f, 0.05f) }));
    v.push_back(WithStrength(StrId::Look_Bi_Vignette, &C::vignetteIntensity, 0.4f,
                             { FloatParam(StrId::Look_P_Strength, &C::vignetteIntensity, 0.0f, 1.0f),
                               FloatParam(StrId::Look_P_Radius, &C::vignetteRadius, 0.0f, 1.0f) }));
    v.push_back(AlwaysOn(StrId::Look_Bi_Color, { FloatParam(StrId::Look_P_Saturation, &C::saturation, 0.0f, 2.0f),
                                                 FloatParam(StrId::Look_P_Contrast, &C::contrast, 0.0f, 2.0f),
                                                 ColorParam(StrId::Look_P_ColorFilter, &C::colorFilter) }));
    BuiltinEffect lut = WithStrength(StrId::Look_Bi_Lut, &C::lutIntensity, 1.0f,
                                     { FloatParam(StrId::Look_P_Strength, &C::lutIntensity, 0.0f, 1.0f) });
    lut.note = StrId::Look_Note_Lut;
    v.push_back(std::move(lut));
    v.push_back(WithBool(StrId::Look_Bi_AutoExposure, &C::autoExposure,
                         { FloatParam(StrId::Look_P_Speed, &C::aeSpeed, 0.0f, 10.0f),
                           FloatParam(StrId::Look_P_Min, &C::aeMin, 0.0f, 4.0f),
                           FloatParam(StrId::Look_P_Max, &C::aeMax, 0.0f, 16.0f) }));
    v.push_back(WithStrength(StrId::Look_Bi_Dof, &C::dofMaxRadius, 6.0f,
                             { FloatParam(StrId::Look_P_MaxBlur, &C::dofMaxRadius, 0.0f, 32.0f),
                               FloatParam(StrId::Look_P_FocusDistance, &C::dofFocusDistance, 0.1f, 200.0f),
                               FloatParam(StrId::Look_P_FocusRange, &C::dofFocusRange, 0.1f, 100.0f) }));
    v.push_back(WithStrength(StrId::Look_Bi_MotionBlur, &C::motionBlurIntensity, 0.5f,
                             { FloatParam(StrId::Look_P_Strength, &C::motionBlurIntensity, 0.0f, 1.0f),
                               FloatParam(StrId::Look_P_MaxPixels, &C::mbMaxPixels, 1.0f, 64.0f) }));
    v.push_back(WithStrength(StrId::Look_Bi_Godray, &C::godrayIntensity, 0.5f,
                             { FloatParam(StrId::Look_P_Strength, &C::godrayIntensity, 0.0f, 4.0f),
                               FloatParam(StrId::Look_P_Decay, &C::godrayDecay, 0.5f, 1.0f) }));
    BuiltinEffect ssao = WithStrength(StrId::Look_Bi_Ssao, &C::ssaoIntensity, 1.0f,
                                      { FloatParam(StrId::Look_P_Strength, &C::ssaoIntensity, 0.0f, 4.0f),
                                        FloatParam(StrId::Look_P_Radius, &C::ssaoRadius, 0.05f, 4.0f) });
    ssao.deferredOnly = true;
    v.push_back(std::move(ssao));
    BuiltinEffect ssr = WithBool(StrId::Look_Bi_Ssr, &C::ssrOn,
                                 { FloatParam(StrId::Look_P_MaxRoughness, &C::ssrMaxRoughness, 0.0f, 1.0f),
                                   FloatParam(StrId::Look_P_Intensity, &C::ssrIntensity, 0.0f, 2.0f) });
    ssr.deferredOnly = true;
    v.push_back(std::move(ssr));
    BuiltinEffect taa = WithBool(StrId::Look_Bi_Taa, &C::taaOn,
                                 { FloatParam(StrId::Look_P_Feedback, &C::taaFeedback, 0.0f, 0.95f) });
    taa.deferredOnly = true;
    v.push_back(std::move(taa));
    v.push_back(WithBool(StrId::Look_Bi_Froxel, &C::froxelOn,
                         { FloatParam(StrId::Look_P_Density, &C::froxelDensity, 0.0f, 0.2f),
                           FloatParam(StrId::Look_P_Anisotropy, &C::froxelAnisotropy, -0.9f, 0.9f) }));
    return v;
}

bool ColorEq(const DirectX::XMFLOAT4& a, const DirectX::XMFLOAT4& b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}

// 1 つの効果の値 (トグル + 全パラメータ) が同じか
bool EffectEqual(const BuiltinEffect& fx, const C& a, const C& b)
{
    if (fx.toggle == BuiltinToggle::Bool && a.*fx.toggleBool != b.*fx.toggleBool) {
        return false;
    }
    if (fx.toggle == BuiltinToggle::Strength && a.*fx.toggleStrength != b.*fx.toggleStrength) {
        return false;
    }
    for (const BuiltinParam& p : fx.params) {
        switch (p.type) {
        case BuiltinParamType::Float: if (a.*p.floatField != b.*p.floatField) return false; break;
        case BuiltinParamType::Int:   if (a.*p.intField != b.*p.intField) return false; break;
        case BuiltinParamType::Bool:  if (a.*p.boolField != b.*p.boolField) return false; break;
        case BuiltinParamType::Color: if (!ColorEq(a.*p.colorField, b.*p.colorField)) return false; break;
        }
    }
    return true;
}

// 1 つの効果の値を src から dst へ写す
void CopyEffect(const BuiltinEffect& fx, const C& src, C& dst)
{
    if (fx.toggle == BuiltinToggle::Bool) {
        dst.*fx.toggleBool = src.*fx.toggleBool;
    } else if (fx.toggle == BuiltinToggle::Strength) {
        dst.*fx.toggleStrength = src.*fx.toggleStrength;
    }
    for (const BuiltinParam& p : fx.params) {
        switch (p.type) {
        case BuiltinParamType::Float: dst.*p.floatField = src.*p.floatField; break;
        case BuiltinParamType::Int:   dst.*p.intField = src.*p.intField; break;
        case BuiltinParamType::Bool:  dst.*p.boolField = src.*p.boolField; break;
        case BuiltinParamType::Color: dst.*p.colorField = src.*p.colorField; break;
        }
    }
}

bool DocEqual(const FxStackAsset& a, const FxStackAsset& b)
{
    if (a.passes.size() != b.passes.size()) {
        return false;
    }
    for (size_t i = 0; i < a.passes.size(); ++i) {
        if (!FxStackEntryEquals(a.passes[i], b.passes[i])) {
            return false;
        }
    }
    return true;
}

// 読み込みと同じ規則で行の valid を求め直す (窓の編集で範囲外の値になったら描かない)
void Revalidate(FxStackEntry& e)
{
    bool ok = true;
    if (e.kind == FxStackKind::Post) {
        ok = e.group >= 0 && e.group <= kFxStackMaxGroup && e.maskDilatePx >= 0 && e.maskDilatePx <= kFxStackMaxMaskDilate;
    } else if (e.kind == FxStackKind::Surface) {
        switch (e.scope) {
        case SurfaceScope::All:   break;
        case SurfaceScope::Tag:   ok = e.tag >= 0 && e.tag <= kFxStackMaxTag; break;
        case SurfaceScope::Group: ok = e.group >= 1 && e.group <= kFxStackMaxGroup; break;
        default:                  ok = false; break;
        }
        ok = ok && e.boundsPadding >= 0.0f;
    }
    e.valid = ok;
}

std::wstring SceneStem(const std::wstring& scenePath)
{
    std::wstring name = fs::path(scenePath).filename().wstring();
    for (const wchar_t* suffix : { L".scene.json", L".json" }) {
        const size_t n = wcslen(suffix);
        if (name.size() > n && _wcsicmp(name.c_str() + name.size() - n, suffix) == 0) {
            return name.substr(0, name.size() - n);
        }
    }
    return fs::path(name).stem().wstring();
}

// world 内の CameraPostFx のうち fxStack が guid を指すものがあるか
bool IsFxStackReferenced(World& world, AssetID guid)
{
    bool found = false;
    const ComponentTypeId req[] = { CameraPostFxComponent::sTypeId };
    world.ForEachArchetype(req, [&](Archetype& arch) {
        const int ci = arch.FindTypeIndex(CameraPostFxComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            if (static_cast<const CameraPostFxComponent*>(arch.GetPtr(ci, row))->fxStack == guid) {
                found = true;
            }
        }
    });
    return found;
}

// 窓から編集できる欄 (組み込みの効果の値) と LUT の参照が同じか
bool PostFxEqual(const CameraPostFxComponent& a, const CameraPostFxComponent& b)
{
    for (const BuiltinEffect& fx : BuiltinEffects()) {
        if (!EffectEqual(fx, a, b)) {
            return false;
        }
    }
    return a.lutTexture == b.lutTexture;
}

// hasPostFx は見ない (値が同じなら同じ絵。付けるかどうかは適用時に決める)
bool SnapshotEqual(const LookSnapshot& a, const LookSnapshot& b)
{
    return PostFxEqual(a.postFx, b.postFx) && a.fxGuid == b.fxGuid && DocEqual(a.doc, b.doc);
}

} // namespace

const std::vector<BuiltinEffect>& BuiltinEffects()
{
    static const std::vector<BuiltinEffect> kEffects = BuildEffects();
    return kEffects;
}

// ---------------------------------------------------------------------------
// 状態の読み書き
// ---------------------------------------------------------------------------

void LookSession::ClearOwner()
{
    camera_ = kNullEntity;
    ownerEntity_ = kNullEntity;
    hasOwner_ = false;
    detached_ = false;
    cameraFileId_ = 0;
    cameraName_.clear();
    applied_ = LookSnapshot{};
    trial_ = LookSnapshot{};
    base_ = LookSnapshot{};
    baseChanged_ = false;
    strengthMemory_.clear();
    ++trialRevision_;
}

void LookSession::Reset()
{
    ClearOwner();
    newDocs_.clear();
}

void LookSession::Update(const LookEnv& env)
{
    env_ = env;
    EngineContext* ctx = env_.ctx;
    if (ctx == nullptr || ctx->scene == nullptr) {
        camera_ = kNullEntity;
        return;
    }
    baseline_ = ctx->renderSystem != nullptr ? ctx->renderSystem->LookBaselinePostFx() : CameraPostFxComponent{};

    // ルック対象カメラ = Game ビューが描くカメラ (RenderSystem と同じ規則)
    World& world = ctx->scene->GetWorld();
    EntityID found = kNullEntity;
    const uint32_t lane = ctx->renderSystem != nullptr ? ctx->renderSystem->ViewLane() : 0u;
    camselect::ForEachCameraPick(world, lane, [&](Archetype& arch, uint32_t row) { found = arch.EntityAt(row); });
    // 試しに変更がある (持ち主のカメラが変わっても黙って捨てない)
    const bool edited = hasOwner_ && !SnapshotEqual(trial_, base_);
    if (found.IsNull()) {
        if (!hasOwner_) {
            camera_ = kNullEntity;
        } else if (edited) {
            detached_ = true;
            camera_ = kNullEntity;
        } else {
            ClearOwner();
        }
        return;
    }
    const FileIdComponent* fid = world.GetComponent<FileIdComponent>(found);
    const uint64_t fileId = fid != nullptr ? fid->value : 0;
    const bool isOwner = hasOwner_ && (fileId != 0 ? fileId == cameraFileId_ : (cameraFileId_ == 0 && found == ownerEntity_));
    if (!isOwner) {
        if (edited) {
            // 試しは元のカメラのもの。保持して、描画にも適用にも使わない
            detached_ = true;
            camera_ = found;
            return;
        }
        // 変更の無い試しは新しい対象に追従する
        ClearOwner();
        camera_ = found;
        ownerEntity_ = found;
        hasOwner_ = true;
        cameraFileId_ = fileId;
        if (const NameComponent* name = world.GetComponent<NameComponent>(found)) {
            cameraName_ = name->value;
        }
        RefreshApplied();
        trial_ = applied_;
        base_ = applied_;
        return;
    }
    detached_ = false; // 元のカメラが対象に戻った
    camera_ = found;
    ownerEntity_ = found;
    if (const NameComponent* name = world.GetComponent<NameComponent>(found)) {
        cameraName_ = name->value;
    } else {
        cameraName_.clear();
    }

    RefreshApplied();
    if (!edited) {
        // 試しに変更が無い間は適用中に追従する (版は中身が変わったときだけ進める)
        const bool differs = !SnapshotEqual(trial_, applied_);
        trial_ = applied_;
        base_ = applied_;
        baseChanged_ = false;
        if (differs) {
            ++trialRevision_;
        }
    } else {
        baseChanged_ = !SnapshotEqual(applied_, base_);
    }
}

void LookSession::RefreshApplied()
{
    World& world = env_.ctx->scene->GetWorld();
    LookSnapshot live;
    const CameraPostFxComponent* comp = world.GetComponent<CameraPostFxComponent>(camera_);
    live.hasPostFx = comp != nullptr;
    live.postFx = comp != nullptr ? *comp : baseline_;
    live.fxGuid = comp != nullptr ? comp->fxStack : AssetID{};
    if (!live.fxGuid.IsNull() && env_.ctx->resources != nullptr) {
        const FxStackLibrary::Snapshot snap = env_.ctx->resources->fxStacks.Get(live.fxGuid);
        if (snap.doc != nullptr) {
            live.doc = *snap.doc;
        }
    }
    applied_ = std::move(live);
}

int LookSession::ChangeCount() const
{
    if (!HasCamera() && !detached_) {
        return 0;
    }
    int n = 0;
    for (const BuiltinEffect& fx : BuiltinEffects()) {
        if (!EffectEqual(fx, trial_.postFx, applied_.postFx)) {
            ++n;
        }
    }
    std::vector<std::string> commonOrder;
    for (const FxStackEntry& t : trial_.doc.passes) {
        const FxStackEntry* a = AppliedEntryById(t.id);
        if (a == nullptr) {
            ++n; // 追加
        } else {
            if (!FxStackEntryEquals(t, *a)) {
                ++n;
            }
            commonOrder.push_back(t.id);
        }
    }
    std::vector<std::string> appliedOrder;
    for (const FxStackEntry& a : applied_.doc.passes) {
        bool inTrial = false;
        for (const FxStackEntry& t : trial_.doc.passes) {
            if (t.id == a.id) {
                inTrial = true;
                break;
            }
        }
        if (inTrial) {
            appliedOrder.push_back(a.id);
        } else {
            ++n; // 削除
        }
    }
    // 優先度の振り直しは行の値の変更として数えているので、surface の並び順 (後勝ち) だけを見る
    std::vector<std::string> trialSurfaceOrder;
    std::vector<std::string> appliedSurfaceOrder;
    for (const std::string& id : commonOrder) {
        const FxStackEntry* a = AppliedEntryById(id);
        if (a != nullptr && a->kind == FxStackKind::Surface) {
            trialSurfaceOrder.push_back(id);
        }
    }
    for (const std::string& id : appliedOrder) {
        const FxStackEntry* a = AppliedEntryById(id);
        if (a != nullptr && a->kind == FxStackKind::Surface) {
            appliedSurfaceOrder.push_back(id);
        }
    }
    if (trialSurfaceOrder != appliedSurfaceOrder) {
        ++n;
    }
    if (trial_.fxGuid != applied_.fxGuid) {
        ++n;
    }
    return n;
}

const FxStackEntry* LookSession::AppliedEntryById(const std::string& id) const
{
    for (const FxStackEntry& a : applied_.doc.passes) {
        if (a.id == id) {
            return &a;
        }
    }
    return nullptr;
}

std::wstring LookSession::FxStackPath() const
{
    if (applied_.fxGuid.IsNull() || env_.ctx == nullptr || env_.ctx->resources == nullptr) {
        return {};
    }
    return env_.ctx->resources->fxStacks.PathOf(applied_.fxGuid);
}

bool LookSession::FxStackIsDirty() const
{
    return !applied_.fxGuid.IsNull() && env_.ctx != nullptr && env_.ctx->resources != nullptr
           && env_.ctx->resources->fxStacks.IsDirty(applied_.fxGuid);
}

const LookOverride* LookSession::RenderOverride()
{
    if (!HasCamera() || detached_ || !HasChanges()) {
        return nullptr; // 切り離し中の試しは別のカメラのものなので描画に渡さない
    }
    for (FxStackEntry& e : trial_.doc.passes) {
        Revalidate(e);
    }
    override_ = LookOverride{};
    override_.sourceCamera = camera_;
    override_.hasPostFx = trial_.hasPostFx || applied_.hasPostFx;
    override_.postFx = trial_.postFx;
    override_.postFx.fxStack = trial_.fxGuid;
    override_.fxStack = (!trial_.fxGuid.IsNull() || !trial_.doc.passes.empty()) ? &trial_.doc : nullptr;
    override_.fxRevision = trialRevision_;
    override_.isTrial = true;
    return &override_;
}

const LookOverride* LookSession::SceneOverride(bool includeTrial)
{
    if (!HasCamera()) {
        return nullptr;
    }
    if (includeTrial) {
        if (const LookOverride* trial = RenderOverride()) {
            return trial;
        }
    }
    appliedOverride_ = LookOverride{};
    appliedOverride_.sourceCamera = camera_;
    return &appliedOverride_;
}

// ---------------------------------------------------------------------------
// 組み込みポスト
// ---------------------------------------------------------------------------

CameraPostFxComponent& LookSession::EditPostFx()
{
    trial_.hasPostFx = true;
    Touch();
    return trial_.postFx;
}

bool LookSession::BuiltinOn(int effect) const
{
    const auto& fx = BuiltinEffects();
    if (effect < 0 || effect >= static_cast<int>(fx.size())) {
        return false;
    }
    const BuiltinEffect& e = fx[static_cast<size_t>(effect)];
    switch (e.toggle) {
    case BuiltinToggle::Bool:     return trial_.postFx.*e.toggleBool;
    case BuiltinToggle::Strength: return trial_.postFx.*e.toggleStrength > 0.0f;
    case BuiltinToggle::None:     return true;
    }
    return true;
}

void LookSession::SetBuiltinOn(int effect, bool on)
{
    const auto& fx = BuiltinEffects();
    if (effect < 0 || effect >= static_cast<int>(fx.size())) {
        return;
    }
    const BuiltinEffect& e = fx[static_cast<size_t>(effect)];
    if (e.toggle == BuiltinToggle::None || BuiltinOn(effect) == on) {
        return;
    }
    CameraPostFxComponent& c = EditPostFx();
    if (e.toggle == BuiltinToggle::Bool) {
        c.*e.toggleBool = on;
        return;
    }
    float& strength = c.*e.toggleStrength;
    if (on) {
        const auto memory = strengthMemory_.find(effect);
        strength = (memory != strengthMemory_.end() && memory->second > 0.0f) ? memory->second : e.onDefault;
    } else {
        strengthMemory_[effect] = strength; // ON に戻すとき直前の値へ戻す
        strength = 0.0f;
    }
}

bool LookSession::BuiltinModified(int effect) const
{
    const auto& fx = BuiltinEffects();
    return effect >= 0 && effect < static_cast<int>(fx.size())
           && !EffectEqual(fx[static_cast<size_t>(effect)], trial_.postFx, applied_.postFx);
}

void LookSession::RevertBuiltin(int effect)
{
    const auto& fx = BuiltinEffects();
    if (effect < 0 || effect >= static_cast<int>(fx.size())) {
        return;
    }
    CopyEffect(fx[static_cast<size_t>(effect)], applied_.postFx, trial_.postFx);
    Touch();
}

// ---------------------------------------------------------------------------
// fxstack の行
// ---------------------------------------------------------------------------

int LookSession::AddEntry(FxStackKind kind, const std::string& shaderName, PostInsertionPoint insertion,
                          bool forceTransparent, float boundsPadding)
{
    FxStackEntry e;
    e.kind = kind;
    e.shader = shaderName;
    e.enabled = true;
    if (kind == FxStackKind::Post) {
        e.insertion = insertion;
        int maxPriority = 90;
        for (const FxStackEntry& p : trial_.doc.passes) {
            if (p.kind == FxStackKind::Post) {
                maxPriority = std::max(maxPriority, p.priority);
            }
        }
        e.priority = maxPriority + 10; // 既存のポストの後ろ
    } else if (kind == FxStackKind::Surface) {
        e.scope = SurfaceScope::All;
        e.scopeText = "all";
        e.forceTransparent = forceTransparent;
        e.boundsPadding = boundsPadding;
    }
    trial_.doc.passes.push_back(std::move(e));
    EnsureUniqueFxStackIds(trial_.doc);
    Touch();
    return static_cast<int>(trial_.doc.passes.size()) - 1;
}

void LookSession::RemoveEntry(int index)
{
    if (!InRange(index)) {
        return;
    }
    trial_.doc.passes.erase(trial_.doc.passes.begin() + index);
    Touch();
}

void LookSession::RenumberPostPriorities()
{
    std::vector<int> order;
    for (int i = 0; i < EffectiveEntryCount(); ++i) {
        if (trial_.doc.passes[static_cast<size_t>(i)].kind == FxStackKind::Post) {
            order.push_back(i);
        }
    }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return trial_.doc.passes[static_cast<size_t>(a)].priority < trial_.doc.passes[static_cast<size_t>(b)].priority;
    });
    for (size_t k = 0; k < order.size(); ++k) {
        trial_.doc.passes[static_cast<size_t>(order[k])].priority = 100 + 10 * static_cast<int>(k);
    }
}

int LookSession::DuplicateEntry(int index)
{
    if (!InRange(index)) {
        return -1;
    }
    FxStackEntry copy = trial_.doc.passes[static_cast<size_t>(index)];
    copy.id.clear();
    trial_.doc.passes.insert(trial_.doc.passes.begin() + index + 1, std::move(copy));
    EnsureUniqueFxStackIds(trial_.doc);
    if (trial_.doc.passes[static_cast<size_t>(index)].kind == FxStackKind::Post) {
        RenumberPostPriorities(); // 同じ優先度なら元の行の次 (配列順) に並ぶ
    }
    Touch();
    return index + 1;
}

int LookSession::MoveEntry(int index, int delta)
{
    if (!InRange(index) || delta == 0) {
        return index;
    }
    const FxStackKind kind = trial_.doc.passes[static_cast<size_t>(index)].kind;
    if (kind == FxStackKind::Post) {
        std::vector<int> order;
        for (int i = 0; i < EffectiveEntryCount(); ++i) {
            if (trial_.doc.passes[static_cast<size_t>(i)].kind == FxStackKind::Post) {
                order.push_back(i);
            }
        }
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            return trial_.doc.passes[static_cast<size_t>(a)].priority < trial_.doc.passes[static_cast<size_t>(b)].priority;
        });
        const auto at = std::find(order.begin(), order.end(), index);
        const int pos = static_cast<int>(at - order.begin());
        const int target = pos + (delta < 0 ? -1 : 1);
        if (target < 0 || target >= static_cast<int>(order.size())) {
            return index;
        }
        std::swap(order[static_cast<size_t>(pos)], order[static_cast<size_t>(target)]);
        for (size_t k = 0; k < order.size(); ++k) {
            trial_.doc.passes[static_cast<size_t>(order[k])].priority = 100 + 10 * static_cast<int>(k);
        }
        Touch();
        return index;
    }
    if (kind == FxStackKind::Surface) {
        const int step = delta < 0 ? -1 : 1;
        int j = index + step;
        while (j >= 0 && j < EffectiveEntryCount() && trial_.doc.passes[static_cast<size_t>(j)].kind != FxStackKind::Surface) {
            j += step;
        }
        if (j < 0 || j >= EffectiveEntryCount()) {
            return index;
        }
        std::swap(trial_.doc.passes[static_cast<size_t>(index)], trial_.doc.passes[static_cast<size_t>(j)]);
        Touch();
        return j;
    }
    return index;
}

void LookSession::SetEnabled(int index, bool enabled)
{
    if (InRange(index) && trial_.doc.passes[static_cast<size_t>(index)].enabled != enabled) {
        trial_.doc.passes[static_cast<size_t>(index)].enabled = enabled;
        Touch();
    }
}

void LookSession::SetScope(int index, SurfaceScope scope, int tag, int group)
{
    if (!InRange(index)) {
        return;
    }
    FxStackEntry& e = trial_.doc.passes[static_cast<size_t>(index)];
    e.scope = scope;
    e.scopeText = SurfaceScopeToString(scope);
    e.tag = tag;
    e.group = group;
    Revalidate(e);
    Touch();
}

void LookSession::SetPostGroup(int index, int group, int maskDilatePx)
{
    if (!InRange(index)) {
        return;
    }
    FxStackEntry& e = trial_.doc.passes[static_cast<size_t>(index)];
    e.group = group;
    e.maskDilatePx = maskDilatePx;
    Revalidate(e);
    Touch();
}

void LookSession::SetInsertion(int index, PostInsertionPoint insertion)
{
    if (InRange(index)) {
        trial_.doc.passes[static_cast<size_t>(index)].insertion = insertion;
        Touch();
    }
}

void LookSession::ReplaceShader(int index, const std::string& shaderName)
{
    if (InRange(index)) {
        trial_.doc.passes[static_cast<size_t>(index)].shader = shaderName; // 値・範囲・id は保つ
        Touch();
    }
}

FxStackEntry* LookSession::EditEntry(int index)
{
    if (!InRange(index)) {
        return nullptr;
    }
    Touch();
    return &trial_.doc.passes[static_cast<size_t>(index)];
}

LookRowDiff LookSession::RowDiff(int index) const
{
    if (!InRange(index)) {
        return LookRowDiff::Same;
    }
    const FxStackEntry& t = trial_.doc.passes[static_cast<size_t>(index)];
    const FxStackEntry* a = AppliedEntryById(t.id);
    if (a == nullptr) {
        return LookRowDiff::Added;
    }
    return FxStackEntryEquals(t, *a) ? LookRowDiff::Same : LookRowDiff::Modified;
}

void LookSession::RevertEntry(int index)
{
    if (!InRange(index)) {
        return;
    }
    const FxStackEntry* a = AppliedEntryById(trial_.doc.passes[static_cast<size_t>(index)].id);
    if (a == nullptr) {
        RemoveEntry(index);
        return;
    }
    trial_.doc.passes[static_cast<size_t>(index)] = *a;
    Touch();
}

void LookSession::ResetEntryToDefaults(int index, bool defaultForceTransparent, float defaultBoundsPadding)
{
    if (!InRange(index)) {
        return;
    }
    FxStackEntry& e = trial_.doc.passes[static_cast<size_t>(index)];
    e.properties.clear(); // 値の無いプロパティはシェーダの既定値で描かれる
    if (e.kind == FxStackKind::Surface) {
        e.inheritBase = true;
        e.includeCustomSurface = false;
        e.forceTransparent = defaultForceTransparent;
        e.boundsPadding = defaultBoundsPadding;
        e.doubleSided = false;
    } else if (e.kind == FxStackKind::Post) {
        e.maskDilatePx = 1;
    }
    Revalidate(e);
    Touch();
}

// ---------------------------------------------------------------------------
// 適用・戻す
// ---------------------------------------------------------------------------

std::wstring LookSession::NewFxStackPath(const std::wstring& scenePath, const std::wstring& assetsRoot) const
{
    std::wstring dir = assetsRoot;
    std::wstring stem = L"Look";
    if (!scenePath.empty()) {
        dir = fs::path(scenePath).parent_path().wstring();
        stem = SceneStem(scenePath);
    }
    if (dir.empty()) {
        return {};
    }
    std::error_code ec;
    for (int n = 0; n < 1000; ++n) {
        const std::wstring filename = (n == 0 ? stem : stem + L" " + std::to_wstring(n + 1)) + L".fxstack.json";
        const std::wstring path = MakeUniqueAssetPath(dir, filename);
        bool taken = fs::exists(path + L".meta", ec);
        for (const auto& kv : newDocs_) {
            taken = taken || NormalizePathKey(kv.second) == NormalizePathKey(path);
        }
        // GUID はパスハッシュなので、消した / 付け替えたファイルの名前を取り直すと別のファイルと同じ GUID になる。
        // 台帳か AssetDatabase が既にその GUID を知っていれば、次の名前へ進める
        if (!taken && env_.ctx != nullptr) {
            const uint64_t guid = env_.ctx->assetDb != nullptr ? env_.ctx->assetDb->GuidForPath(path, /*createIfMissing=*/false) : 0;
            const bool knownToDb = env_.ctx->assetDb != nullptr && !env_.ctx->assetDb->PathForGuid(guid).empty();
            const bool inLibrary = env_.ctx->resources != nullptr && env_.ctx->resources->fxStacks.Has(AssetID{ guid });
            taken = knownToDb || inLibrary;
        }
        if (!taken) {
            return path;
        }
    }
    return {};
}

LookApplyResult LookSession::Apply()
{
    if (env_.playing) {
        return LookApplyResult::PlayMode;
    }
    if (detached_) {
        return LookApplyResult::Detached;
    }
    if (!HasCamera() || env_.ctx == nullptr || env_.undo == nullptr || env_.selection == nullptr) {
        return LookApplyResult::NoCamera;
    }
    for (FxStackEntry& e : trial_.doc.passes) {
        Revalidate(e);
    }
    if (!HasChanges()) {
        return LookApplyResult::NothingToApply;
    }
    EngineContext& ctx = *env_.ctx;
    World& world = ctx.scene->GetWorld();

    // 試しに行があり fxstack がまだ無ければ、シーンと同じフォルダに新規を予約する (GUID を先に取る)
    AssetID guid = trial_.fxGuid;
    std::wstring reservedPath;
    if (guid.IsNull() && !trial_.doc.passes.empty()) {
        reservedPath = NewFxStackPath(env_.scenePath, ctx.assetsRoot);
        // GUID はパスハッシュ (.meta が無ければ)。.meta は本体を保存するときに書く (適用はメモリ上だけ)
        const uint64_t g = (!reservedPath.empty() && ctx.assetDb != nullptr)
                               ? ctx.assetDb->GuidForPath(reservedPath, /*createIfMissing=*/false)
                               : 0;
        if (g == 0 || ctx.resources == nullptr || !ctx.resources->fxStacks.Reserve(AssetID{ g }, reservedPath)) {
            return LookApplyResult::NoPath;
        }
        guid = AssetID{ g };
    }
    const bool docChanged = !guid.IsNull() && !DocEqual(trial_.doc, applied_.doc);
    const bool postChanged = !PostFxEqual(trial_.postFx, applied_.postFx);
    const bool setGuid = guid != applied_.fxGuid;
    const bool needComponent = !applied_.hasPostFx && (postChanged || !guid.IsNull());
    if (!postChanged && !docChanged && !needComponent && !setGuid) {
        return LookApplyResult::NothingToApply;
    }

    const uint64_t fileId = ctx.scene->EnsureFileId(camera_);
    if (fileId == 0) {
        return LookApplyResult::Failed;
    }
    const std::string beforeText = FxStackToJsonText(applied_.doc);
    const std::string afterText = FxStackToJsonText(trial_.doc);
    const EntityID camera = camera_;
    env_.undo->Record("Apply Look", *ctx.scene, *env_.selection, fileId, UndoStack::StructuralChanges::Apply, [&] {
        CameraPostFxComponent* comp = world.GetComponent<CameraPostFxComponent>(camera);
        if (comp == nullptr) {
            comp = world.AddComponent<CameraPostFxComponent>(camera);
        }
        if (comp != nullptr) {
            *comp = trial_.postFx;
            comp->fxStack = guid;
        }
        if (docChanged) {
            ctx.resources->fxStacks.SetDocument(guid, trial_.doc);
            UndoDocOp op;
            op.kind = UndoDocOp::Kind::FxStack;
            op.hash = guid.value;
            op.before = beforeText;
            op.after = afterText;
            env_.undo->AttachDocument(std::move(op));
        }
    });
    if (!reservedPath.empty()) {
        newDocs_[guid.value] = reservedPath;
    }
    // 適用中を読み直し、試しも土台も新しい適用中に揃える
    RefreshApplied();
    trial_ = applied_;
    base_ = applied_;
    baseChanged_ = false;
    ++trialRevision_;
    return LookApplyResult::Ok;
}

void LookSession::Revert()
{
    if (detached_) {
        // 試しを捨てて、今の対象カメラ (無ければ「カメラなし」) に読み直す
        const LookEnv env = env_;
        ClearOwner();
        Update(env);
        return;
    }
    if (!HasCamera()) {
        return;
    }
    RefreshApplied();
    trial_ = applied_;
    base_ = applied_;
    baseChanged_ = false;
    strengthMemory_.clear();
    ++trialRevision_;
}

// ---------------------------------------------------------------------------
// グループ割当
// ---------------------------------------------------------------------------

int LookSession::SelectedCount() const
{
    if (env_.ctx == nullptr || env_.ctx->scene == nullptr || env_.selection == nullptr) {
        return 0;
    }
    int n = 0;
    for (uint64_t fid : env_.selection->ids) {
        if (env_.ctx->scene->FindByFileId(fid)) {
            ++n;
        }
    }
    return n;
}

int LookSession::SelectedInGroup(int group) const
{
    if (env_.ctx == nullptr || env_.ctx->scene == nullptr || env_.selection == nullptr) {
        return 0;
    }
    const uint8_t bit = RenderGroups::BitOf(group);
    int n = 0;
    for (uint64_t fid : env_.selection->ids) {
        GameObject g = env_.ctx->scene->FindByFileId(fid);
        if (g && (RenderGroups::OwnMask(env_.ctx->scene->GetWorld(), g.Id()) & bit) != 0) {
            ++n;
        }
    }
    return n;
}

int LookSession::AssignGroup(int group, bool add)
{
    if (env_.ctx == nullptr || env_.undo == nullptr || env_.selection == nullptr || RenderGroups::BitOf(group) == 0) {
        return 0;
    }
    Scene& scene = *env_.ctx->scene;
    std::vector<uint64_t> fids;
    for (uint64_t fid : env_.selection->ids) {
        if (scene.FindByFileId(fid)) {
            fids.push_back(fid);
        }
    }
    if (fids.empty()) {
        return 0;
    }
    const uint32_t bit = 1u << static_cast<uint32_t>(group - 1);
    env_.undo->Record("Assign Render Group", scene, *env_.selection, std::span<const uint64_t>(fids),
                      UndoStack::StructuralChanges::Apply, [&] {
        for (uint64_t fid : fids) {
            GameObject g = scene.FindByFileId(fid);
            if (!g) {
                continue;
            }
            RenderGroupComponent* c = g.GetComponent<RenderGroupComponent>();
            if (add) {
                if (c == nullptr) {
                    c = g.AddComponent<RenderGroupComponent>();
                }
                if (c != nullptr) {
                    c->mask |= bit;
                }
            } else if (c != nullptr) {
                c->mask &= ~bit;
                if ((c->mask & 0xFFu) == 0) {
                    g.RemoveComponent<RenderGroupComponent>(); // 窓が付けた物は全ビット 0 で外す (Inspector のトグルでは外さない)
                }
            }
        }
    });
    return static_cast<int>(fids.size());
}

int LookSession::CountInGroup(EngineContext& ctx, int group)
{
    const uint8_t bit = RenderGroups::BitOf(group);
    if (ctx.scene == nullptr || bit == 0) {
        return 0;
    }
    int n = 0;
    const ComponentTypeId req[] = { RenderGroupComponent::sTypeId };
    ctx.scene->GetWorld().ForEachArchetype(req, [&](Archetype& arch) {
        const int ci = arch.FindTypeIndex(RenderGroupComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            if ((static_cast<const RenderGroupComponent*>(arch.GetPtr(ci, row))->mask & bit) != 0) {
                ++n;
            }
        }
    });
    return n;
}

// ---------------------------------------------------------------------------
// 保存の補助
// ---------------------------------------------------------------------------

LookSession::SaveReport LookSession::SaveDirtyDocuments(EngineContext& ctx)
{
    SaveReport report;
    if (ctx.resources == nullptr) {
        return report;
    }
    FxStackLibrary& lib = ctx.resources->fxStacks;
    std::error_code ec;
    for (const AssetID guid : lib.DirtyDocuments()) {
        const std::wstring path = lib.PathOf(guid);
        const FxStackLibrary::Snapshot snap = lib.Get(guid);
        // シーンが参照しない、ファイルの無い空文書 (適用を Undo した後の予約の残り) は作らず捨てる
        if (snap.doc != nullptr && snap.doc->passes.empty() && !path.empty() && !fs::exists(path, ec)
            && (ctx.scene == nullptr || !IsFxStackReferenced(ctx.scene->GetWorld(), guid))) {
            lib.Discard(guid);
            continue;
        }
        if (path.empty()) {
            report.failed.push_back(L"(fxstack " + std::to_wstring(guid.value) + L")");
            continue;
        }
        fs::create_directories(fs::path(path).parent_path(), ec);
        std::string err;
        if (lib.Save(guid, path, &err)) {
            report.saved.push_back(path);
            // 新規は .meta を本体と一緒に書く。GUID は適用時に決めた値 (パスを付け替えても変えない)
            if (!fs::exists(path + L".meta", ec)) {
                AssetMeta meta;
                meta.guid = guid.value;
                meta.type = AssetType::FxStack;
                meta.path = path;
                AssetDatabase::WriteMeta(path + L".meta", meta);
                if (ctx.assetDb != nullptr) {
                    ctx.assetDb->GuidForPath(path, /*createIfMissing=*/false);
                }
            }
        } else {
            MYE_LOG_ERROR("look: fxstack save failed: %s (%s)", WideToUtf8(path).c_str(), err.c_str());
            report.failed.push_back(path);
        }
    }
    return report;
}

void LookSession::DiscardDirtyDocuments(EngineContext& ctx)
{
    if (ctx.resources == nullptr) {
        return;
    }
    for (const AssetID guid : ctx.resources->fxStacks.DirtyDocuments()) {
        ctx.resources->fxStacks.Discard(guid);
    }
}

bool LookSession::HasDirtyDocuments(EngineContext& ctx)
{
    return ctx.resources != nullptr && !ctx.resources->fxStacks.DirtyDocuments().empty();
}

void LookSession::RetargetNewDocuments(const std::wstring& oldScenePath, const std::wstring& newScenePath)
{
    (void)oldScenePath;
    if (env_.ctx == nullptr || env_.ctx->resources == nullptr || newScenePath.empty()) {
        return;
    }
    std::error_code ec;
    FxStackLibrary& lib = env_.ctx->resources->fxStacks;
    std::vector<uint64_t> guids;
    for (const auto& kv : newDocs_) {
        guids.push_back(kv.first);
    }
    std::sort(guids.begin(), guids.end());
    for (const uint64_t g : guids) {
        const std::wstring oldPath = newDocs_[g];
        if (fs::exists(oldPath, ec) || !lib.IsDirty(AssetID{ g })) {
            newDocs_.erase(g); // 書いた / 捨てた予約は付け替えない
            continue;
        }
        newDocs_.erase(g);
        const std::wstring newPath = NewFxStackPath(newScenePath, env_.ctx->assetsRoot);
        if (newPath.empty() || NormalizePathKey(newPath) == NormalizePathKey(oldPath)) {
            newDocs_[g] = oldPath;
            continue;
        }
        // .meta はまだ無い (保存時に元の GUID で書く)。台帳の書き先だけ付け替える (カメラの参照は GUID のまま保たれる)
        const FxStackLibrary::Snapshot snap = lib.Get(AssetID{ g });
        FxStackAsset keep = snap.doc != nullptr ? *snap.doc : FxStackAsset{};
        lib.Reserve(AssetID{ g }, newPath);
        lib.SetDocument(AssetID{ g }, std::move(keep));
        newDocs_[g] = newPath;
    }
}

} // namespace mye
