//====================================================================================
//                          SurfaceOverrideSelfTest.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          表面の上書きとルックの重ね (M109 sub-01 / sub-04) の回帰テストの実装
//====================================================================================
#include "Engine/Engine/Rendering/SurfaceOverrideSelfTest.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <DirectXMath.h>
#include "nlohmann/json.hpp"

#include "Engine/Core/Asset/AssetGuidResolver.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/ComponentRegistry.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Core/Util/Hash.h"
#include "Engine/Engine/Rendering/LookOverride.h"
#include "Engine/Engine/Rendering/RenderSystem.h"
#include "Engine/Engine/Rendering/SurfaceOverride.h"
#include "Engine/Engine/Replay/WorldHasher.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/Scene/RenderGroups.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Engine/Scene/SceneSerializer.h"
#include "Engine/Engine/Scene/Tags.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Device/RenderTexture.h"
#include "Engine/Renderer/Mesh/Skeleton.h"
#include "Engine/Renderer/Pipeline/DeferredPath.h"
#include "Engine/Renderer/Pipeline/ForwardPath.h"
#include "Engine/Renderer/PostFx/FxStackAsset.h"
#include "Engine/Renderer/Shader/ShaderManager.h"

using namespace DirectX;

namespace mye {
namespace {

int g_fails = 0;

void Check(bool cond, const char* what)
{
    if (cond) {
        MYE_LOG_INFO("  PASS: %s", what);
    } else {
        MYE_LOG_ERROR("  FAIL: %s", what);
        ++g_fails;
    }
}

// 解決関数に渡す surface の行
FxStackEntry SurfaceEntry(const char* id, SurfaceScope scope, int tag = -1, int group = 0)
{
    FxStackEntry e;
    e.kind = FxStackKind::Surface;
    e.id = id;
    e.shader = "ToonFlat.surface";
    e.scope = scope;
    e.tag = tag;
    e.group = group;
    return e;
}

// ---------------------------------------------------------------------------
// 解決関数 (ヘッドレス)
// ---------------------------------------------------------------------------
void TestResolve()
{
    MYE_LOG_INFO("-- ResolveSurfaceOverride: 範囲・後勝ち・除外 --");
    SurfaceOverrideItem plain;
    plain.tagMask = 1ull << 3;
    SurfaceOverrideItem noTag;

    // 全体
    {
        const std::vector<FxStackEntry> passes = { SurfaceEntry("a", SurfaceScope::All) };
        Check(ResolveSurfaceOverride(passes, plain, false).entry == 0, "全体: 何でも対象");
        Check(ResolveSurfaceOverride(passes, noTag, false).entry == 0, "全体: タグ無しの物も対象");
    }
    // タグ (実効マスク = 祖先込みの値が item.tagMask に入る)
    {
        const std::vector<FxStackEntry> passes = { SurfaceEntry("a", SurfaceScope::Tag, 3) };
        Check(ResolveSurfaceOverride(passes, plain, false).entry == 0, "タグ: bit が立つ物は対象");
        Check(ResolveSurfaceOverride(passes, noTag, false).entry == -1, "タグ: 立たない物は対象外");
        SurfaceOverrideItem other;
        other.tagMask = 1ull << 4;
        Check(ResolveSurfaceOverride(passes, other, false).entry == -1, "タグ: 別のタグだけの物は対象外");
        SurfaceOverrideItem hi;
        hi.tagMask = 1ull << 63;
        const std::vector<FxStackEntry> p63 = { SurfaceEntry("a", SurfaceScope::Tag, 63) };
        Check(ResolveSurfaceOverride(p63, hi, false).entry == 0, "タグ: 上端の 63 番も効く");
    }
    // グループ (item.groupMask は RenderGroups::EffectiveMask の値)
    {
        const std::vector<FxStackEntry> passes = { SurfaceEntry("a", SurfaceScope::Group, -1, 2) };
        SurfaceOverrideItem g;
        g.groupMask = 1u << 1;
        Check(ResolveSurfaceOverride(passes, g, false).entry == 0, "グループ: bit が立つ物は対象");
        Check(ResolveSurfaceOverride(passes, noTag, false).entry == -1, "グループ: 立たない物 (0) は対象外");
    }
    // 後勝ち
    {
        std::vector<FxStackEntry> passes = { SurfaceEntry("a", SurfaceScope::All),
                                             SurfaceEntry("b", SurfaceScope::Tag, 3),
                                             SurfaceEntry("c", SurfaceScope::Tag, 9) };
        Check(ResolveSurfaceOverride(passes, plain, false).entry == 1, "後勝ち: 範囲に合う最後の行 (c は合わない)");
        Check(ResolveSurfaceOverride(passes, noTag, false).entry == 0, "後勝ち: 後の行が合わなければ前の行");
        passes[1].enabled = false;
        Check(ResolveSurfaceOverride(passes, plain, false).entry == 0, "後勝ち: enabled=false の行は飛ばす");
        passes[0].valid = false;
        Check(ResolveSurfaceOverride(passes, plain, false).entry == -1, "valid=false の行は候補にならない");
    }
    // 種別
    {
        FxStackEntry post;
        post.kind = FxStackKind::Post;
        const std::vector<FxStackEntry> passes = { post };
        Check(ResolveSurfaceOverride(passes, plain, false).entry == -1, "post の行は上書きにならない");
    }
    // スキン: フラグ false の間は除外 (件数だけ数える)、true なら対象
    {
        const std::vector<FxStackEntry> passes = { SurfaceEntry("a", SurfaceScope::All) };
        SurfaceOverrideItem skin;
        skin.skinned = true;
        const SurfaceOverrideResolution off = ResolveSurfaceOverride(passes, skin, false);
        Check(off.entry == -1 && off.skinExcluded && !off.customExcluded, "スキン: フラグ false なら除外して件数だけ立てる");
        const SurfaceOverrideResolution on = ResolveSurfaceOverride(passes, skin, true);
        Check(on.entry == 0 && !on.skinExcluded, "スキン: フラグ true なら対象");
        Check(kSkinSurfaceOverrideEnabled, "スキンのサーフェスを描けるので、上書きはスキンにも掛ける (sub-10)");
    }
    // 自作サーフェス: 既定は除外、includeCustomSurface で含む。行ごとに判定される
    {
        std::vector<FxStackEntry> passes = { SurfaceEntry("a", SurfaceScope::All) };
        SurfaceOverrideItem custom;
        custom.customSurface = true;
        const SurfaceOverrideResolution off = ResolveSurfaceOverride(passes, custom, false);
        Check(off.entry == -1 && off.customExcluded && !off.skinExcluded, "自作サーフェス: 既定は除外 (件数だけ立てる)");
        passes[0].includeCustomSurface = true;
        Check(ResolveSurfaceOverride(passes, custom, false).entry == 0, "自作サーフェス: includeCustomSurface で含む");
        passes.push_back(SurfaceEntry("b", SurfaceScope::All)); // 含めない行が後ろにある
        const SurfaceOverrideResolution mixed = ResolveSurfaceOverride(passes, custom, false);
        Check(mixed.entry == 0 && !mixed.customExcluded, "自作サーフェス: 含める行が勝つなら除外件数に数えない");
    }
    // 該当なし
    {
        const std::vector<FxStackEntry> empty;
        const SurfaceOverrideResolution r = ResolveSurfaceOverride(empty, plain, false);
        Check(r.entry == -1 && !r.skinExcluded && !r.customExcluded, "該当なし: 空の fxstack");
    }
}

// ---------------------------------------------------------------------------
// RenderGroupComponent (M109 sub-02): 登録・NoHash・保存の往復・祖先との OR (ヘッドレス)
// ---------------------------------------------------------------------------
void TestRenderGroup()
{
    MYE_LOG_INFO("-- RenderGroup: 登録・NoHash・保存・実効値 --");
    const ComponentTypeId id = RenderGroupComponent::sTypeId;
    Check(id == 102 && ComponentRegistry::Get().FindByName("RenderGroup") == id, "登録: TypeId 102 (末尾 append)");
    const ComponentDesc& desc = ComponentRegistry::Get().Desc(id);
    Check((desc.flags & kComponentNoHash) != 0 && desc.size == 4, "登録: kComponentNoHash、サイズ 4 バイト");
    Check(RenderGroupComponent{}.mask == 0, "既定値: マスク 0 (どのグループにも入らない)");

    Check(RenderGroups::BitOf(1) == 0x01 && RenderGroups::BitOf(8) == 0x80 && RenderGroups::BitOf(0) == 0
              && RenderGroups::BitOf(9) == 0 && RenderGroups::BitOf(-1) == 0,
          "BitOf: 1..8 だけがビットになり、範囲外は 0");

    Scene scene;
    World& w = scene.GetWorld();
    GameObject root = scene.CreateGameObjectTracked("Root");
    GameObject child = scene.CreateGameObjectTracked("Child");
    GameObject grand = scene.CreateGameObjectTracked("Grand");
    GameObject lone = scene.CreateGameObjectTracked("Lone");
    child.SetParent(root);
    grand.SetParent(child);
    w.ApplyStructuralChanges();

    Check(!RenderGroups::AnyInWorld(w), "AnyInWorld: 付いた物が無ければ false");
    Check(RenderGroups::EffectiveMask(w, grand.Id()) == 0, "実効値: 何も付いていなければ 0");

    // NoHash: 付けても値を変えても外しても WorldHash が動かない
    const uint64_t hash0 = HashWorld(w);
    root.AddComponent<RenderGroupComponent>()->mask = 0x01; // G1
    w.ApplyStructuralChanges();
    Check(HashWorld(w) == hash0, "NoHash: RenderGroup を付けても WorldHash が変わらない");
    w.GetComponent<RenderGroupComponent>(root.Id())->mask = 0x81;
    Check(HashWorld(w) == hash0, "NoHash: 値を変えても WorldHash が変わらない");

    // 親 G1 + 子 G3 → 子の実効 = G1 | G3。孫は自分では持たないが祖先から継承する
    child.AddComponent<RenderGroupComponent>()->mask = 0x04; // G3
    w.GetComponent<RenderGroupComponent>(root.Id())->mask = 0x01;
    w.ApplyStructuralChanges();
    Check(HashWorld(w) == hash0, "NoHash: 子へ付けても WorldHash が変わらない");
    Check(RenderGroups::AnyInWorld(w), "AnyInWorld: 付いた物があれば true");
    Check(RenderGroups::OwnMask(w, child.Id()) == 0x04, "OwnMask: 自分の分だけ");
    Check(RenderGroups::EffectiveMask(w, root.Id()) == 0x01, "実効値: 親は自分の G1 だけ");
    Check(RenderGroups::EffectiveMask(w, child.Id()) == (0x01 | 0x04), "実効値: 子 = 親 G1 | 自分 G3");
    Check(RenderGroups::EffectiveMask(w, grand.Id()) == (0x01 | 0x04), "実効値: 孫は祖先の OR を継承する");
    Check(RenderGroups::EffectiveMask(w, lone.Id()) == 0, "実効値: 無関係な物は 0");
    w.GetComponent<RenderGroupComponent>(child.Id())->mask = 0x1FF; // 範囲外のビット (別バージョンのシーン等)
    Check(RenderGroups::OwnMask(w, child.Id()) == 0xFF, "OwnMask: 下位 8 ビットだけを見る");

    // シーン保存 → 読み込みで mask が往復する。マスク 0 のコンポーネントも「付いたまま」往復する (他の NoHash 型と同じ)
    w.GetComponent<RenderGroupComponent>(child.Id())->mask = 0xA1;
    lone.AddComponent<RenderGroupComponent>();
    w.ApplyStructuralChanges();
    const uint64_t rootFid = scene.EnsureFileId(root.Id());
    const uint64_t childFid = scene.EnsureFileId(child.Id());
    const uint64_t loneFid = scene.EnsureFileId(lone.Id());
    const nlohmann::json saved = SceneSerializer::SaveToJson(scene);
    Scene loaded;
    Check(SceneSerializer::LoadFromJson(loaded, saved), "保存: 読み込みが成功する");
    auto loadedMask = [&](uint64_t fid) -> int64_t {
        const GameObject go = loaded.FindByFileId(fid);
        const auto* g = go ? loaded.GetWorld().GetComponent<RenderGroupComponent>(go.Id()) : nullptr;
        return g != nullptr ? static_cast<int64_t>(g->mask) : -1;
    };
    Check(loadedMask(rootFid) == 0x01 && loadedMask(childFid) == 0xA1, "保存: mask が往復する");
    Check(loadedMask(loneFid) == 0, "保存: マスク 0 のコンポーネントは 0 のまま残る");
    Check(HashWorld(loaded.GetWorld()) == HashWorld(w), "保存: 読み込んだワールドの WorldHash が元と一致する");

    // 外す: 付けて外しただけなら WorldHash は元のまま、実効値も戻る
    root.RemoveComponent<RenderGroupComponent>();
    child.RemoveComponent<RenderGroupComponent>();
    lone.RemoveComponent<RenderGroupComponent>();
    w.ApplyStructuralChanges();
    Check(HashWorld(w) == hash0 && !RenderGroups::AnyInWorld(w) && RenderGroups::EffectiveMask(w, grand.Id()) == 0,
          "外す: WorldHash は付ける前のまま、実効値も 0 に戻る");
}

// ---------------------------------------------------------------------------
// 派生マテリアルの鍵・MaterialLibrary の API (ヘッドレス)
// ---------------------------------------------------------------------------
void TestDerivedMaterialApi()
{
    MYE_LOG_INFO("-- 派生マテリアル: 鍵・作り直し・寿命 --");
    const AssetID base{ 0x1234 };
    Check(DerivedSurfaceKey(3, 7, HashStr("a"), base) == DerivedSurfaceKey(3, 7, HashStr("a"), base),
          "鍵: 同じ入力は同じ値 (決定的)");
    Check(DerivedSurfaceKey(3, 7, HashStr("a"), base) != DerivedSurfaceKey(3, 7, HashStr("b"), base)
              && DerivedSurfaceKey(3, 7, HashStr("a"), base) != DerivedSurfaceKey(3, 7, HashStr("a"), AssetID{ 0x1235 })
              && DerivedSurfaceKey(3, 7, HashStr("a"), base) != DerivedSurfaceKey(1, 7, HashStr("a"), base)
              && DerivedSurfaceKey(3, 7, HashStr("a"), base) != DerivedSurfaceKey(3, 8, HashStr("a"), base),
          "鍵: エントリ id / 元マテリアル / ビュー / fxstack の識別のどれが違っても別の値");

    MaterialLibrary lib;
    Material baseMat;
    baseMat.shader = AssetID{ HashStr("forward_lit") };
    baseMat.baseColor = { 0.8f, 0.2f, 0.2f, 1.0f };
    baseMat.metallic = 0.4f;
    baseMat.shadingModel = 2;
    const AssetID baseId = lib.Register("sel_base", baseMat);

    FxStackEntry entry = SurfaceEntry("toon", SurfaceScope::All);
    entry.boundsPadding = 0.5f;
    entry.doubleSided = true;
    entry.properties["_Steps"] = 4.0f;
    SurfaceOverrideParams params = MakeSurfaceOverrideParams(entry, L"C:\\assets");
    Check(params.shaderName == "ToonFlat.surface" && params.boundsPadding == 0.5f && params.doubleSided
              && params.inheritBase && !params.forceTransparent && params.assetsRoot == L"C:\\assets"
              && params.properties.size() == 1,
          "MakeSurfaceOverrideParams: 行の中身がそのまま写る");
    const uint64_t fp = SurfaceOverrideFingerprint(params);

    const uint64_t key = DerivedSurfaceKey(3, 1, HashStr("toon"), baseId);
    const AssetID derived = lib.AcquireDerivedSurface(3, 1, key, fp, baseId, params);
    Check(derived.value == key && lib.DerivedSurfaceCount() == 1, "Acquire: 鍵そのものを ID に派生マテリアルを 1 つ作る");
    const Material* dm = lib.Get(derived);
    Check(dm != nullptr && dm->shader.value == HashStr("ToonFlat.surface") && dm->transparent == 0
              && dm->metallic == 0.4f && dm->shadingModel == 2 && dm->baseColor.x == 0.8f,
          "Acquire: 元の Material を写し、シェーダだけ上書きのものにする");
    const std::string* shaderName = lib.SurfaceShaderName(derived);
    Check(shaderName != nullptr && *shaderName == "ToonFlat.surface", "Acquire: サーフェスの横テーブルに上書きのシェーダ名が入る");
    Check(lib.GetSurfaceBoundsPadding(derived) == 0.5f && lib.GetSurfaceDoubleSided(derived),
          "Acquire: boundsPadding / doubleSided は上書きの値");
    Check(lib.GetSurfaceBoundsPadding(baseId) == 0.0f && lib.SurfaceShaderName(baseId) == nullptr,
          "元マテリアルは変わらない (サーフェスにならない)");
    Check(lib.Enumerate().size() == 1, "派生マテリアルは Enumerate に出ない (名前なし)");

    // 変わっていなければ作り直さない / 変われば作り直す
    params.boundsPadding = 1.0f;
    const AssetID same = lib.AcquireDerivedSurface(3, 2, key, fp, baseId, params);
    Check(same.value == key && lib.GetSurfaceBoundsPadding(derived) == 0.5f,
          "指紋が同じなら作り直さない (横テーブルは前のまま)");
    const uint64_t fp2 = SurfaceOverrideFingerprint(params);
    Check(fp2 != fp, "指紋: boundsPadding が違えば別の値");
    lib.AcquireDerivedSurface(3, 3, key, fp2, baseId, params);
    Check(lib.GetSurfaceBoundsPadding(derived) == 1.0f, "指紋が変われば作り直す (横テーブルが新しい値になる)");
    // 元マテリアルが変わったとき
    Material changed = baseMat;
    changed.baseColor = { 0.1f, 0.2f, 0.3f, 1.0f };
    changed.transparent = 1;
    lib.Register("sel_base", changed);
    lib.AcquireDerivedSurface(3, 4, key, fp2, baseId, params);
    Check(lib.Get(derived)->baseColor.x == 0.1f && lib.Get(derived)->transparent == 1,
          "元マテリアルが変われば作り直す (半透明は元から引き継ぐ)");
    // forceTransparent
    {
        SurfaceOverrideParams force = params;
        force.forceTransparent = true;
        const uint64_t forceKey = DerivedSurfaceKey(3, 1, HashStr("force"), baseId);
        lib.Register("sel_base", baseMat); // 不透明へ戻す
        lib.AcquireDerivedSurface(3, 4, forceKey, SurfaceOverrideFingerprint(force), baseId, force);
        Check(lib.Get(AssetID{ forceKey })->transparent == 1, "forceTransparent: 元が不透明でも半透明にする");
    }
    // properties の並び順に依らない指紋
    {
        SurfaceOverrideParams a;
        SurfaceOverrideParams b;
        a.shaderName = b.shaderName = "X.surface";
        a.properties["_A"] = 1.0f;
        a.properties["_B"] = 2.0f;
        a.properties["_C"] = std::array<float, 4>{ 1, 2, 3, 4 };
        b.properties["_C"] = std::array<float, 4>{ 1, 2, 3, 4 };
        b.properties["_B"] = 2.0f;
        b.properties["_A"] = 1.0f;
        Check(SurfaceOverrideFingerprint(a) == SurfaceOverrideFingerprint(b), "指紋: properties の挿入順に依らない");
        b.properties["_A"] = 1.5f;
        Check(SurfaceOverrideFingerprint(a) != SurfaceOverrideFingerprint(b), "指紋: 値が違えば別の値");
    }
    // 元マテリアルが無ければ作らない
    {
        const size_t before = lib.DerivedSurfaceCount();
        const AssetID none = lib.AcquireDerivedSurface(3, 4, 99, fp, AssetID{ 0xDEAD }, params);
        Check(none.IsNull() && lib.DerivedSurfaceCount() == before, "元マテリアルが未登録なら作らない");
    }
    // 寿命: owner ごとの描画で使われなかった物だけ捨てる
    {
        const uint64_t otherKey = DerivedSurfaceKey(1, 1, HashStr("toon"), baseId);
        lib.AcquireDerivedSurface(1, 10, otherKey, fp2, baseId, params);
        const size_t total = lib.DerivedSurfaceCount();
        Check(total >= 3, "寿命の前提: owner 3 と owner 1 の派生がある");
        lib.SweepDerivedSurfaces(3, 5); // owner 3 の通番 5: どれも通番 4 で Acquire したきり
        Check(lib.Get(derived) == nullptr && lib.SurfaceShaderName(derived) == nullptr,
              "Sweep: この描画で使われなかった派生は消える (Material も横テーブルも)");
        Check(lib.Get(AssetID{ otherKey }) != nullptr, "Sweep: 別の owner の派生には触れない");
        lib.SweepDerivedSurfaces(1, 11);
        Check(lib.Get(AssetID{ otherKey }) == nullptr && lib.DerivedSurfaceCount() == 0,
              "Sweep: owner 1 の描画で使われなければ全部消えて 0 件");
    }
}

// ---------------------------------------------------------------------------
// WARP のオフスクリーン描画 (RenderSystem::Render を通す)
// ---------------------------------------------------------------------------
constexpr int kImage = 64;

// GUID → fxstack のパス (assetguid の注入フック)
struct GuidTable {
    std::vector<std::pair<uint64_t, std::wstring>> entries;
};

std::wstring ResolveTestGuid(void* user, uint64_t guid)
{
    for (const auto& kv : static_cast<GuidTable*>(user)->entries) {
        if (kv.first == guid) {
            return kv.second;
        }
    }
    return {};
}

void WriteText(const std::filesystem::path& path, const std::string& text)
{
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
}

struct Pixel {
    int r, g, b;
};

class RenderRig {
public:
    bool Init(GraphicsDevice& device)
    {
        device_ = &device;
        return target_.Create(device, kImage, kImage);
    }

    // rs でシーンを 1 回描いて画像を返す。cameraOverride があれば Scene ビュー (viewKey 2)、なければ Game ビュー (3)
    std::vector<uint8_t> Render(RenderSystem& rs, World& world, IRenderPath& path, ShaderManager& shaders,
                                RenderResources& resources, const CameraOverride* cameraOverride)
    {
        return RenderView(rs, world, path, shaders, resources, cameraOverride, cameraOverride ? 2u : 3u, nullptr);
    }

    // viewKey / look / 時計を指定して描く (ルックの試験用)
    std::vector<uint8_t> RenderView(RenderSystem& rs, World& world, IRenderPath& path, ShaderManager& shaders,
                                    RenderResources& resources, const CameraOverride* cameraOverride,
                                    uint32_t viewKey, const LookOverride* look,
                                    uint32_t clockViewKey = FrameTarget::kNoClockView)
    {
        FrameTarget target;
        target.rtv = target_.RTV();
        target.dsv = target_.DSV();
        target.width = kImage;
        target.height = kImage;
        target.clearColor[0] = target.clearColor[1] = target.clearColor[2] = 0.0f;
        target.clearColor[3] = 1.0f;
        target.viewKey = viewKey;
        target.look = look;
        target.clockViewKey = clockViewKey;
        rs.Render(world, *device_, path, shaders, resources, target, cameraOverride, nullptr, nullptr);
        std::vector<uint8_t> image;
        target_.ReadbackRgba8(*device_, image);
        return image;
    }

private:
    GraphicsDevice* device_ = nullptr;
    RenderTexture target_;
};

Pixel At(const std::vector<uint8_t>& image, int x, int y)
{
    const size_t i = (static_cast<size_t>(y) * kImage + x) * 4;
    return { image[i], image[i + 1], image[i + 2] };
}

bool Near(const Pixel& p, int r, int g, int b, int tol = 4)
{
    return std::abs(p.r - r) <= tol && std::abs(p.g - g) <= tol && std::abs(p.b - b) <= tol;
}

void LogPixel(const char* label, const Pixel& p)
{
    MYE_LOG_INFO("    %s = (%d,%d,%d)", label, p.r, p.g, p.b);
}

// シーン上の観測点 (カメラは真上から見下ろす。+Z が画面の上、1 ユニット ≒ 6.9 px)
constexpr int kCubeTopX = 32, kCubeTopY = 32;      // 赤い箱の上面中央 (y=1)
constexpr int kLitPlaneX = 52, kLitPlaneY = 46;    // 日向の床 (3, 0, -2)
constexpr int kShadowX = 32, kShadowY = 26;        // 箱の影の中の床 (0, 0, 0.8)
constexpr int kCustomCubeX = 8, kCustomCubeY = 48; // 自作サーフェスの箱の上面中央 (-3, 1, -2)
constexpr int kRedTag = 3;                         // 赤い箱に付けるタグ番号

// 1 つのレンダーパス (Forward / Deferred) で全シナリオを通す
void RunScenarios(const char* label, GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources,
                  IRenderPath& path, RenderRig& rig, const std::filesystem::path& dir, GuidTable& guids,
                  AssetID redMat, AssetID grayMat, AssetID customMat, uint64_t& guidCounter)
{
    MYE_LOG_INFO("-- RenderSystem (%s): 表面の上書き --", label);
    Scene scene;
    World& w = scene.GetWorld();
    auto makeEntity = [&](const char* name) {
        GameObject go = scene.CreateGameObjectTracked(name);
        w.ApplyStructuralChanges();
        if (!w.GetComponent<WorldMatrixComponent>(go.Id())) {
            w.AddComponent<WorldMatrixComponent>(go.Id());
        }
        w.ApplyStructuralChanges();
        return go.Id();
    };
    auto setWorld = [&](EntityID e, const XMMATRIX& m) {
        XMStoreFloat4x4(&w.GetComponent<WorldMatrixComponent>(e)->value, m);
    };
    const EntityID camera = makeEntity("Camera");
    const EntityID sun = makeEntity("Sun");
    const EntityID plane = makeEntity("Plane");
    const EntityID redCube = makeEntity("RedCube");
    const EntityID customCube = makeEntity("CustomCube");
    const EntityID holder = makeEntity("Holder"); // 赤い箱の親 (描画グループを付けるのはこちら = 祖先の OR を通す)
    w.AddComponent<CameraComponent>(camera);
    w.AddComponent<LightComponent>(sun);
    w.AddComponent<MeshRendererComponent>(plane);
    w.AddComponent<MeshRendererComponent>(redCube);
    w.AddComponent<MeshRendererComponent>(customCube);
    w.SetParent(redCube, holder);
    w.ApplyStructuralChanges();

    // 真上から見下ろすカメラ (+Z が画面の上)。ワールド行列 = ビュー行列の逆
    const XMMATRIX view =
        XMMatrixLookAtLH(XMVectorSet(0, 8, 0, 1), XMVectorSet(0, 0, 0, 1), XMVectorSet(0, 0, 1, 0));
    setWorld(camera, XMMatrixInverse(nullptr, view));
    w.GetComponent<CameraComponent>(camera)->farZ = 100.0f;
    // 太陽は斜め下 (+Z 向きへ傾く) = 箱の影が +Z 側の床に落ちる。向きはエンティティの前方 (+Z) を X 軸回転した方向
    setWorld(sun, XMMatrixRotationX(XMConvertToRadians(60.0f)));
    w.GetComponent<LightComponent>(sun)->ambient = { 0.1f, 0.1f, 0.1f };
    setWorld(plane, XMMatrixScaling(10.0f, 1.0f, 10.0f));
    w.GetComponent<MeshRendererComponent>(plane)->mesh = resources.meshes.Plane();
    w.GetComponent<MeshRendererComponent>(plane)->material = grayMat;
    setWorld(redCube, XMMatrixTranslation(0.0f, 0.5f, 0.0f));
    w.GetComponent<MeshRendererComponent>(redCube)->mesh = resources.meshes.Cube();
    w.GetComponent<MeshRendererComponent>(redCube)->material = redMat;
    setWorld(customCube, XMMatrixTranslation(-3.0f, 0.5f, -2.0f));
    w.GetComponent<MeshRendererComponent>(customCube)->mesh = resources.meshes.Cube();
    w.GetComponent<MeshRendererComponent>(customCube)->material = customMat;
    Tags::SetOwnMask(w, redCube, 1ull << kRedTag); // タグ範囲の試験用 (赤い箱だけ)
    w.ApplyStructuralChanges();

    RenderSystem rs;
    rs.enablePostFx = false; // HDR を使わず R8G8B8A8 へ直描き (色はシェーダ出力のまま読める)
    rs.enableShadows = true; // CSM が落ちること
    rs.enableLocalShadows = false;
    rs.enableSsao = false;
    rs.enableOcclusionCulling = false;

    CameraOverride sceneCam;
    XMStoreFloat4x4(&sceneCam.view, view);
    sceneCam.position = { 0.0f, 8.0f, 0.0f };
    sceneCam.fovYDeg = 60.0f;
    sceneCam.nearZ = 0.1f;
    sceneCam.farZ = 100.0f;

    // fxstack を書き、カメラの CameraPostFx.fxStack をそれへ向ける (シナリオごとに別 GUID = 必ず読み直す)
    auto useFxStack = [&](const std::vector<FxStackEntry>& entries) {
        const uint64_t guid = ++guidCounter;
        const std::filesystem::path file =
            dir / (std::wstring(L"look_") + std::to_wstring(guid) + L".fxstack.json");
        FxStackAsset asset;
        asset.passes = entries;
        std::string err;
        const bool saved = SaveFxStack(file.wstring(), asset, &err);
        Check(saved, "fxstack を書き出せる");
        guids.entries.push_back({ guid, file.wstring() });
        if (!w.GetComponent<CameraPostFxComponent>(camera)) {
            w.AddComponent<CameraPostFxComponent>(camera);
            w.ApplyStructuralChanges();
        }
        w.GetComponent<CameraPostFxComponent>(camera)->fxStack = AssetID{ guid };
    };
    auto toonEntry = [&](const char* id, SurfaceScope scope, int tag) {
        FxStackEntry e = SurfaceEntry(id, scope, tag);
        e.properties["_ShadowColor"] = std::array<float, 4>{ 0.0f, 0.0f, 0.0f, 1.0f }; // 影 = 黒 (影の有無が読める)
        return e;
    };
    auto render = [&](const CameraOverride* override) {
        return rig.Render(rs, w, path, shaders, resources, override);
    };
    (void)device;

    // S0: CameraPostFx なし (従来の絵)
    const std::vector<uint8_t> base = render(nullptr);
    const std::vector<uint8_t> baseScene = render(&sceneCam);
    LogPixel("S0 cube", At(base, kCubeTopX, kCubeTopY));
    LogPixel("S0 lit plane", At(base, kLitPlaneX, kLitPlaneY));
    Check(resources.materials.DerivedSurfaceCount() == 0, "S0: 上書きの無いシーンは派生マテリアルを作らない");
    Check(!Near(At(base, kCubeTopX, kCubeTopY), 0, 0, 0, 3), "S0: シーンが実際に描けている (箱が背景色ではない)");

    // S1: surface 行の無い fxstack (post 行だけ) → 絵がビット一致・派生なし
    {
        FxStackEntry post;
        post.kind = FxStackKind::Post;
        post.id = "p";
        post.shader = "NoSuchPost.post";
        useFxStack({ post });
        const std::vector<uint8_t> img = render(nullptr);
        Check(img == base, "S1: surface 行の無い fxstack では絵が従来とビット一致");
        Check(resources.materials.DerivedSurfaceCount() == 0 && rs.LastSurfaceOverrideStats().activeEntries == 0,
              "S1: 派生マテリアルを 1 つも作らない");
    }

    // S7: Scene ビュー (cameraOverride) は fxstack があっても上書きしない
    {
        useFxStack({ toonEntry("t", SurfaceScope::All, -1) });
        const std::vector<uint8_t> img = render(&sceneCam);
        Check(img == baseScene, "S7: Scene ビュー (cameraOverride) は上書きの fxstack があっても絵が変わらない");
        Check(resources.materials.DerivedSurfaceCount() == 0, "S7: Scene ビューは派生マテリアルを作らない");
    }

    // S2: 全体
    {
        useFxStack({ toonEntry("t", SurfaceScope::All, -1) });
        const std::vector<uint8_t> img = render(nullptr);
        const Pixel cube = At(img, kCubeTopX, kCubeTopY);
        const Pixel lit = At(img, kLitPlaneX, kLitPlaneY);
        const Pixel shadow = At(img, kShadowX, kShadowY);
        const Pixel custom = At(img, kCustomCubeX, kCustomCubeY);
        LogPixel("S2 cube", cube);
        LogPixel("S2 lit plane", lit);
        LogPixel("S2 shadow", shadow);
        LogPixel("S2 custom", custom);
        // 赤い箱 (sRGB 0.8, 0.2, 0.2 → リニア 0.604, 0.033, 0.033) の _BaseColor を引き継ぎ、トゥーン 2/3 段 (ndotl 0.866)
        Check(Near(cube, 103, 6, 6), "S2: 全体上書きで _BaseColor が元の色 (リニア 1 回変換) を引き継いだトゥーンになる");
        const Pixel baseLit = At(base, kLitPlaneX, kLitPlaneY);
        Check(Near(lit, 36, 36, 36) && !Near(lit, baseLit.r, baseLit.g, baseLit.b, 1),
              "S2: 床も上書きされる (元の灰色 0.5 を引き継いだトゥーン、従来の絵とは別)");
        Check(Near(shadow, 0, 0, 0, 3), "S2: CSM 影が上書きしたサーフェスにも落ちる (箱の影の中の床は影色)");
        Check(Near(custom, 51, 204, 76), "S2: 自作サーフェスの物は既定で上書きされない");
        const SurfaceOverrideStats stats = rs.LastSurfaceOverrideStats();
        Check(stats.activeEntries == 1 && stats.overridden == 2 && stats.customExcluded == 1 && stats.skinExcluded == 0
                  && stats.derivedTotal == 2,
              "S2: 統計 (差し替え 2 = 床と赤い箱、自作サーフェス除外 1、派生マテリアル 2)");
    }

    // S3: includeCustomSurface
    {
        FxStackEntry e = toonEntry("t", SurfaceScope::All, -1);
        e.includeCustomSurface = true;
        useFxStack({ e });
        const std::vector<uint8_t> img = render(nullptr);
        const Pixel custom = At(img, kCustomCubeX, kCustomCubeY);
        LogPixel("S3 custom", custom);
        Check(Near(custom, 170, 170, 170), "S3: includeCustomSurface で自作サーフェスの物も上書きされる");
        Check(rs.LastSurfaceOverrideStats().overridden == 3 && rs.LastSurfaceOverrideStats().customExcluded == 0,
              "S3: 統計 (差し替え 3、除外 0)");
    }

    // S4: タグ範囲 (赤い箱だけ)
    {
        useFxStack({ toonEntry("t", SurfaceScope::Tag, kRedTag) });
        const std::vector<uint8_t> img = render(nullptr);
        const Pixel cube = At(img, kCubeTopX, kCubeTopY);
        const Pixel lit = At(img, kLitPlaneX, kLitPlaneY);
        LogPixel("S4 cube", cube);
        LogPixel("S4 lit plane", lit);
        Check(Near(cube, 103, 6, 6), "S4: タグ範囲の物 (赤い箱) だけ上書きされる");
        const Pixel baseLit = At(base, kLitPlaneX, kLitPlaneY);
        Check(Near(lit, baseLit.r, baseLit.g, baseLit.b, 2), "S4: タグの無い物 (床) は従来の絵のまま");
        Check(rs.LastSurfaceOverrideStats().overridden == 1 && resources.materials.DerivedSurfaceCount() == 1,
              "S4: 派生マテリアルは対象の 1 つだけ (前のシナリオの分は捨てられた)");
    }

    // S5: 後勝ち + inheritBase=false (上書き側の _BaseColor を使う)
    {
        FxStackEntry later = toonEntry("later", SurfaceScope::Tag, kRedTag);
        later.inheritBase = false;
        later.properties["_BaseColor"] = std::array<float, 4>{ 0.0f, 1.0f, 0.0f, 1.0f };
        useFxStack({ toonEntry("first", SurfaceScope::All, -1), later });
        const std::vector<uint8_t> img = render(nullptr);
        const Pixel cube = At(img, kCubeTopX, kCubeTopY);
        const Pixel lit = At(img, kLitPlaneX, kLitPlaneY);
        LogPixel("S5 cube", cube);
        Check(Near(cube, 0, 170, 0), "S5: 後の行 (タグ) が勝ち、inheritBase=false は上書き側の _BaseColor を使う");
        Check(Near(lit, 36, 36, 36), "S5: 後の行の範囲外 (床) は前の行 (全体) が効く");
    }

    // S6: 上書きのシェーダ名が無い → マゼンタ + ERROR 1 回
    {
        FxStackEntry e = toonEntry("t", SurfaceScope::All, -1);
        e.shader = std::string("NoSuchOverride") + label + ".surface"; // パスごとに別名 (ERROR の重複抑止を跨がない)
        useFxStack({ e });
        uint64_t cursor = logging::TotalWritten();
        const std::vector<uint8_t> img = render(nullptr);
        const Pixel cube = At(img, kCubeTopX, kCubeTopY);
        const Pixel lit = At(img, kLitPlaneX, kLitPlaneY);
        LogPixel("S6 cube", cube);
        Check(Near(cube, 255, 0, 255) && Near(lit, 255, 0, 255), "S6: 上書きのシェーダが見つからない物はマゼンタで描かれる");
        render(nullptr); // 2 回目の描画でも ERROR を増やさない
        int errors = 0;
        LogEntry entries[128];
        size_t got = 0;
        while ((got = logging::ReadSince(cursor, entries, 128)) > 0) {
            for (size_t i = 0; i < got; ++i) {
                if (entries[i].level == LogLevel::Error && std::strstr(entries[i].message, "NoSuchOverride") != nullptr
                    && std::strstr(entries[i].message, "surface material") != nullptr) {
                    ++errors;
                }
            }
        }
        Check(errors == 1, "S6: Console ERROR は物の数 (2) ではなく 1 回");
        if (errors != 1) {
            MYE_LOG_ERROR("    errors = %d", errors);
        }
    }

    // S8: グループ範囲。親 (Holder) に G2 を付けると、子の赤い箱だけが上書きされる (祖先の OR)
    {
        FxStackEntry g2 = toonEntry("g", SurfaceScope::Group, -1);
        g2.group = 2;
        useFxStack({ g2 });
        // RenderGroup が 1 つも無い: グループ範囲の行があっても何も上書きしない (存在の門が閉じている)
        const std::vector<uint8_t> none = render(nullptr);
        Check(none == base && rs.LastSurfaceOverrideStats().overridden == 0 && resources.materials.DerivedSurfaceCount() == 0,
              "S8: RenderGroup が無いシーンではグループ範囲の行は何も上書きせず、絵は従来とビット一致");

        w.AddComponent<RenderGroupComponent>(holder)->mask = RenderGroups::BitOf(2);
        w.ApplyStructuralChanges();
        const std::vector<uint8_t> img = render(nullptr);
        const Pixel cube = At(img, kCubeTopX, kCubeTopY);
        const Pixel lit = At(img, kLitPlaneX, kLitPlaneY);
        const Pixel baseLit = At(base, kLitPlaneX, kLitPlaneY);
        LogPixel("S8 cube", cube);
        LogPixel("S8 lit plane", lit);
        Check(Near(cube, 103, 6, 6), "S8: 親のグループ 2 が子 (赤い箱) に届き、グループ範囲の上書きが効く");
        Check(Near(lit, baseLit.r, baseLit.g, baseLit.b, 2), "S8: グループに入っていない物 (床) は従来の絵のまま");
        Check(rs.LastSurfaceOverrideStats().overridden == 1 && resources.materials.DerivedSurfaceCount() == 1,
              "S8: 差し替えは 1 つだけ (赤い箱)");

        // 別のグループ番号の行は効かない
        FxStackEntry g3 = toonEntry("g", SurfaceScope::Group, -1);
        g3.group = 3;
        useFxStack({ g3 });
        const std::vector<uint8_t> other = render(nullptr);
        Check(other == base && rs.LastSurfaceOverrideStats().overridden == 0,
              "S8: 別のグループ (3) の行はグループ 2 の物に効かない (ビット一致)");

        // 後勝ち: 全体の後ろにグループの行 → 赤い箱だけグループの行 (緑)、床は全体の行
        FxStackEntry green = toonEntry("later", SurfaceScope::Group, -1);
        green.group = 2;
        green.inheritBase = false;
        green.properties["_BaseColor"] = std::array<float, 4>{ 0.0f, 1.0f, 0.0f, 1.0f };
        useFxStack({ toonEntry("first", SurfaceScope::All, -1), green });
        const std::vector<uint8_t> later = render(nullptr);
        Check(Near(At(later, kCubeTopX, kCubeTopY), 0, 170, 0) && Near(At(later, kLitPlaneX, kLitPlaneY), 36, 36, 36),
              "S8: 後勝ち (全体 → グループ): グループの物だけ後の行、それ以外は前の行");

        // グループを外す → 元の絵
        w.RemoveComponent<RenderGroupComponent>(holder);
        w.ApplyStructuralChanges();
        useFxStack({ g2 });
        const std::vector<uint8_t> removed = render(nullptr);
        Check(removed == base && resources.materials.DerivedSurfaceCount() == 0,
              "S8: グループを外すと上書きが外れ、絵は従来とビット一致 (派生マテリアルも 0 件)");
    }

    // 上書きが消えた → 派生マテリアルを捨てる。元の絵に戻る
    {
        FxStackEntry post;
        post.kind = FxStackKind::Post;
        post.id = "p";
        post.shader = "NoSuchPost.post";
        useFxStack({ post });
        const std::vector<uint8_t> img = render(nullptr);
        Check(img == base, "上書きの行を消すと絵が従来に戻る (ビット一致)");
        Check(resources.materials.DerivedSurfaceCount() == 0, "上書きの行を消すと派生マテリアルが全部捨てられる");
    }
    // fxstack 自体を外した → 同じく 0 件
    {
        useFxStack({ toonEntry("t", SurfaceScope::All, -1) });
        render(nullptr);
        Check(resources.materials.DerivedSurfaceCount() == 2,
              "再び全体を付けると派生マテリアルが 2 つ (自作サーフェスは除外)");
        w.GetComponent<CameraPostFxComponent>(camera)->fxStack = AssetID{};
        const std::vector<uint8_t> img = render(nullptr);
        Check(img == base && resources.materials.DerivedSurfaceCount() == 0,
              "fxstack を外すと派生マテリアルが捨てられ、絵は従来どおり");
    }
}

// スキンメッシュにも全体の上書きが効く (M109 sub-10)。XZ 平面に寝た骨 2 本のバー (上半分 = 骨 1 を支点まわりに
// 90 度曲げる) を、実際の RenderSystem 経路 (SkinnedMeshComponent → パレット → 派生マテリアル → スキン版エントリ) で描く
void RunSkinScenario(const char* label, GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources,
                     IRenderPath& path, RenderRig& rig, const std::filesystem::path& dir, GuidTable& guids,
                     AssetID redMat, AssetID grayMat, uint64_t& guidCounter)
{
    MYE_LOG_INFO("-- RenderSystem (%s): スキンメッシュへの表面の上書き --", label);
    (void)device;

    // メッシュ: x ∈ [-0.25, 0.25]、z ∈ [0, 2]。z ∈ [0,1] は骨 0、z ∈ [1,2] は骨 1。法線は +Y
    auto vertex = [](float x, float z, uint8_t bone) {
        MeshVertex v;
        v.position = { x, 0.0f, z };
        v.normal = { 0.0f, 1.0f, 0.0f };
        v.boneIndices[0] = bone;
        v.boneWeights = { 1.0f, 0.0f, 0.0f, 0.0f };
        return v;
    };
    const std::vector<MeshVertex> vertices = {
        vertex(-0.25f, 0.0f, 0), vertex(0.25f, 0.0f, 0), vertex(-0.25f, 1.0f, 0), vertex(0.25f, 1.0f, 0),
        vertex(-0.25f, 1.0f, 1), vertex(0.25f, 1.0f, 1), vertex(-0.25f, 2.0f, 1), vertex(0.25f, 2.0f, 1),
    };
    const std::vector<uint32_t> indices = { 0, 2, 1, 1, 2, 3, 4, 6, 5, 5, 6, 7 };
    const AssetID barMesh = resources.meshes.Register(std::string("sel_skin_bar_") + label, vertices, indices);

    // モデル: 関節 2 つ (親なし)。関節 1 の inverseBind に曲げを入れておけば、クリップなし (バインドポーズ) でも
    // パレット = inverseBind * 関節のグローバル = 曲げ になる
    SkinnedModel model;
    model.joints.resize(2);
    XMStoreFloat4x4(&model.joints[1].inverseBind,
                    XMMatrixTranslation(0.0f, 0.0f, -1.0f) * XMMatrixRotationY(XMConvertToRadians(90.0f))
                        * XMMatrixTranslation(0.0f, 0.0f, 1.0f));
    const AssetID modelId = resources.skinnedModels.Register(std::string("sel_skin_model_") + label, std::move(model));

    Scene scene;
    World& w = scene.GetWorld();
    auto makeEntity = [&](const char* name) {
        GameObject go = scene.CreateGameObjectTracked(name);
        w.ApplyStructuralChanges();
        if (!w.GetComponent<WorldMatrixComponent>(go.Id())) {
            w.AddComponent<WorldMatrixComponent>(go.Id());
        }
        w.ApplyStructuralChanges();
        return go.Id();
    };
    auto setWorld = [&](EntityID e, const XMMATRIX& m) {
        XMStoreFloat4x4(&w.GetComponent<WorldMatrixComponent>(e)->value, m);
    };
    const EntityID camera = makeEntity("Camera");
    const EntityID sun = makeEntity("Sun");
    const EntityID plane = makeEntity("Plane");
    const EntityID skinned = makeEntity("Skinned");
    w.AddComponent<CameraComponent>(camera);
    w.AddComponent<LightComponent>(sun);
    w.AddComponent<MeshRendererComponent>(plane);
    w.AddComponent<MeshRendererComponent>(skinned);
    w.AddComponent<SkinnedMeshComponent>(skinned);
    w.ApplyStructuralChanges();

    const XMMATRIX view =
        XMMatrixLookAtLH(XMVectorSet(0, 8, 0, 1), XMVectorSet(0, 0, 0, 1), XMVectorSet(0, 0, 1, 0));
    setWorld(camera, XMMatrixInverse(nullptr, view));
    w.GetComponent<CameraComponent>(camera)->farZ = 100.0f;
    setWorld(sun, XMMatrixRotationX(XMConvertToRadians(60.0f)));
    w.GetComponent<LightComponent>(sun)->ambient = { 0.1f, 0.1f, 0.1f };
    setWorld(plane, XMMatrixScaling(10.0f, 1.0f, 10.0f));
    w.GetComponent<MeshRendererComponent>(plane)->mesh = resources.meshes.Plane();
    w.GetComponent<MeshRendererComponent>(plane)->material = grayMat;
    setWorld(skinned, XMMatrixTranslation(2.0f, 1.0f, -3.0f)); // 下半分 z ∈ [-3,-2]、曲げた上半分は x ∈ [2,3]・z ≈ -2
    w.GetComponent<MeshRendererComponent>(skinned)->mesh = barMesh;
    w.GetComponent<MeshRendererComponent>(skinned)->material = redMat;
    w.GetComponent<SkinnedMeshComponent>(skinned)->model = modelId;
    w.GetComponent<SkinnedMeshComponent>(skinned)->clip = -1; // バインドポーズ (= 上の曲げ)
    w.GetComponent<SkinnedMeshComponent>(skinned)->playing = false;
    w.ApplyStructuralChanges();

    RenderSystem rs;
    rs.enablePostFx = false;
    rs.enableShadows = true;
    rs.enableLocalShadows = false;
    rs.enableSsao = false;
    rs.enableOcclusionCulling = false;

    auto useFxStack = [&](const std::vector<FxStackEntry>& entries) {
        const uint64_t guid = ++guidCounter;
        const std::filesystem::path file =
            dir / (std::wstring(L"look_") + std::to_wstring(guid) + L".fxstack.json");
        FxStackAsset asset;
        asset.passes = entries;
        std::string err;
        Check(SaveFxStack(file.wstring(), asset, &err), "fxstack を書き出せる (スキン)");
        guids.entries.push_back({ guid, file.wstring() });
        if (!w.GetComponent<CameraPostFxComponent>(camera)) {
            w.AddComponent<CameraPostFxComponent>(camera);
            w.ApplyStructuralChanges();
        }
        w.GetComponent<CameraPostFxComponent>(camera)->fxStack = AssetID{ guid };
    };
    auto render = [&]() { return rig.Render(rs, w, path, shaders, resources, nullptr); };

    // 1 ユニット ≒ 7.9 px (高さ y=1 の面)。曲げた先 (2.5, 1, -2)、バインドポーズで上半分があった位置 (2, 1, -1.5)、
    // 動かない下半分 (2, 1, -2.5)、床 (-3, 0, 3)
    constexpr int kTipX = 52, kTipY = 48;
    constexpr int kBindX = 48, kBindY = 44;
    constexpr int kLowerX = 48, kLowerY = 52;

    // 上書きなし: 従来のスキン経路で曲がって描かれる (比較の基準)
    const std::vector<uint8_t> base = render();
    LogPixel("skin base tip", At(base, kTipX, kTipY));
    LogPixel("skin base bind", At(base, kBindX, kBindY));
    Check(!Near(At(base, kTipX, kTipY), At(base, kBindX, kBindY).r, At(base, kBindX, kBindY).g, At(base, kBindX, kBindY).b, 6),
          "スキン(上書きなし): 曲げた先にバーが描かれている (基準)");

    // 全体上書き: スキンメッシュも派生マテリアルのトゥーンで、曲げた先に描かれる
    FxStackEntry toon = SurfaceEntry("t", SurfaceScope::All);
    toon.properties["_ShadowColor"] = std::array<float, 4>{ 0.0f, 0.0f, 0.0f, 1.0f };
    useFxStack({ toon });
    const std::vector<uint8_t> img = render();
    const Pixel tip = At(img, kTipX, kTipY);
    const Pixel bind = At(img, kBindX, kBindY);
    const Pixel lower = At(img, kLowerX, kLowerY);
    LogPixel("skin override tip", tip);
    LogPixel("skin override bind", bind);
    LogPixel("skin override lower", lower);
    Check(Near(tip, 103, 6, 6, 6), "スキン: 全体上書きが効き、曲げた先の画素が元の _BaseColor を引き継いだトゥーンになる");
    Check(Near(lower, 103, 6, 6, 6), "スキン: 動かない下半分も上書きされる");
    Check(Near(bind, 36, 36, 36, 4), "スキン: バインドポーズの位置は床 (上書きされたトゥーン) のまま = スキン後の形で描かれる");
    const SurfaceOverrideStats stats = rs.LastSurfaceOverrideStats();
    Check(stats.activeEntries == 1 && stats.overridden == 2 && stats.skinExcluded == 0 && stats.derivedTotal == 2,
          "スキン: 統計 (差し替え 2 = 床とスキンのバー、スキン除外 0)");

    // グループ範囲もスキンに効く: スキンメッシュだけを G4 に入れ、グループ 4 の行で上書きする
    {
        w.AddComponent<RenderGroupComponent>(skinned)->mask = RenderGroups::BitOf(4);
        w.ApplyStructuralChanges();
        FxStackEntry g4 = toon;
        g4.scope = SurfaceScope::Group;
        g4.group = 4;
        useFxStack({ g4 });
        const std::vector<uint8_t> grouped = render();
        Check(Near(At(grouped, kTipX, kTipY), 103, 6, 6, 6) && Near(At(grouped, kLowerX, kLowerY), 103, 6, 6, 6),
              "スキン: グループ範囲の上書きがスキンメッシュに効く");
        const Pixel gbind = At(grouped, kBindX, kBindY);
        const Pixel bbind = At(base, kBindX, kBindY);
        Check(Near(gbind, bbind.r, bbind.g, bbind.b, 2) && rs.LastSurfaceOverrideStats().overridden == 1,
              "スキン: グループに入っていない床は従来の絵のまま (差し替えはスキンの 1 つだけ)");
        w.RemoveComponent<RenderGroupComponent>(skinned);
        w.ApplyStructuralChanges();
    }

    w.GetComponent<CameraPostFxComponent>(camera)->fxStack = AssetID{};
    const std::vector<uint8_t> after = render();
    Check(after == base && resources.materials.DerivedSurfaceCount() == 0,
          "スキン: fxstack を外すと派生マテリアルが捨てられ、絵は従来どおり (ビット一致)");
}

// 引き継ぎの色空間・テクスチャ (CB の中身を直接見る)
void TestInheritance(GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources)
{
    MYE_LOG_INFO("-- 派生マテリアル: _BaseColor / _MainTex / _NormalMap の引き継ぎ --");
    Material baseMat;
    baseMat.shader = AssetID{ HashStr("forward_lit") };
    baseMat.baseColor = { 0.8f, 0.2f, 0.5f, 0.75f };
    baseMat.texture = resources.textures.CreateSolid("sel_inherit_main", 10, 20, 30, 255);
    baseMat.normalTex = resources.textures.CreateSolid("sel_inherit_normal", 128, 128, 255, 255);
    const AssetID baseId = resources.materials.Register("sel_inherit_base", baseMat);

    auto build = [&](bool inherit, uint64_t key) {
        SurfaceOverrideParams params;
        params.shaderName = "OverrideProbe.surface";
        params.inheritBase = inherit;
        params.properties["_BaseColor"] = std::array<float, 4>{ 0.0f, 1.0f, 0.0f, 1.0f };
        params.properties["_Tint"] = std::array<float, 4>{ 0.9f, 0.8f, 0.7f, 1.0f };
        const AssetID id = resources.materials.AcquireDerivedSurface(1, 1, key, SurfaceOverrideFingerprint(params),
                                                                     baseId, params);
        return resources.materials.GetOrBuildSurfaceState(id, shaders, resources.textures, device);
    };
    auto floats = [](const SurfaceMaterialState* st, size_t floatOffset) {
        std::array<float, 4> v = { -1, -1, -1, -1 };
        if (st != nullptr && st->perMaterialCB.size() >= (floatOffset + 4) * sizeof(float)) {
            std::memcpy(v.data(), st->perMaterialCB.data() + floatOffset * sizeof(float), sizeof(v));
        }
        return v;
    };
    auto closeF = [](const std::array<float, 4>& a, float x, float y, float z, float w) {
        return std::abs(a[0] - x) < 1e-4f && std::abs(a[1] - y) < 1e-4f && std::abs(a[2] - z) < 1e-4f
            && std::abs(a[3] - w) < 1e-4f;
    };

    const SurfaceMaterialState* inherited = build(true, 0xA1);
    Check(inherited != nullptr && inherited->ready, "引き継ぎ: 派生マテリアルのシェーダがコンパイルできる");
    const std::array<float, 4> linear = { SrgbToLinear(0.8f), SrgbToLinear(0.2f), SrgbToLinear(0.5f), 0.75f };
    Check(closeF(floats(inherited, 0), linear[0], linear[1], linear[2], linear[3]),
          "引き継ぎ: _BaseColor は元の baseColor を sRGB → リニアへ 1 回だけ変換した値 (alpha はそのまま、上書き側の値より優先)");
    Check(closeF(floats(inherited, 4), 0.9f, 0.8f, 0.7f, 1.0f), "引き継ぎ: 引き継ぎ対象でない _Tint は上書き側の値のまま");
    Check(inherited != nullptr && inherited->textures.count("_MainTex") != 0
              && inherited->textures.at("_MainTex") == baseMat.texture,
          "引き継ぎ: _MainTex は元の texture");
    Check(inherited != nullptr && inherited->textures.count("_NormalMap") != 0
              && inherited->textures.at("_NormalMap") == baseMat.normalTex,
          "引き継ぎ: _NormalMap は元の normalMap");

    const SurfaceMaterialState* own = build(false, 0xA2);
    Check(own != nullptr && closeF(floats(own, 0), 0.0f, 1.0f, 0.0f, 1.0f),
          "inheritBase=false: _BaseColor は上書き側の値 (変換しない)");
    Check(own != nullptr && own->textures.count("_MainTex") != 0 && own->textures.at("_MainTex") != baseMat.texture,
          "inheritBase=false: _MainTex は元の texture を使わない (スキーマの既定)");
}

// ---------------------------------------------------------------------------
// M109 sub-04: ルックの重ね (FrameTarget::look) と時計 (clockViewKey)。HDR 経路 (ユーザーポスト) を通す
// ---------------------------------------------------------------------------
void RunLookScenarios(const char* label, GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources,
                      IRenderPath& path, RenderRig& rig, const std::filesystem::path& dir, GuidTable& guids,
                      AssetID redMat, AssetID grayMat, uint64_t& guidCounter)
{
    MYE_LOG_INFO("-- RenderSystem (%s): ルックの重ね --", label);
    (void)device;
    Scene scene;
    World& w = scene.GetWorld();
    auto makeEntity = [&](const char* name) {
        GameObject go = scene.CreateGameObjectTracked(name);
        w.ApplyStructuralChanges();
        if (!w.GetComponent<WorldMatrixComponent>(go.Id())) {
            w.AddComponent<WorldMatrixComponent>(go.Id());
        }
        w.ApplyStructuralChanges();
        return go.Id();
    };
    auto setWorld = [&](EntityID e, const XMMATRIX& m) {
        XMStoreFloat4x4(&w.GetComponent<WorldMatrixComponent>(e)->value, m);
    };
    const EntityID camera = makeEntity("Camera");
    const EntityID sun = makeEntity("Sun");
    const EntityID plane = makeEntity("Plane");
    const EntityID redCube = makeEntity("RedCube");
    w.AddComponent<CameraComponent>(camera);
    w.AddComponent<LightComponent>(sun);
    w.AddComponent<MeshRendererComponent>(plane);
    w.AddComponent<MeshRendererComponent>(redCube);
    w.ApplyStructuralChanges();
    const XMMATRIX view =
        XMMatrixLookAtLH(XMVectorSet(0, 8, 0, 1), XMVectorSet(0, 0, 0, 1), XMVectorSet(0, 0, 1, 0));
    setWorld(camera, XMMatrixInverse(nullptr, view));
    w.GetComponent<CameraComponent>(camera)->farZ = 100.0f;
    setWorld(sun, XMMatrixRotationX(XMConvertToRadians(60.0f)));
    w.GetComponent<LightComponent>(sun)->ambient = { 0.1f, 0.1f, 0.1f };
    setWorld(plane, XMMatrixScaling(10.0f, 1.0f, 10.0f));
    w.GetComponent<MeshRendererComponent>(plane)->mesh = resources.meshes.Plane();
    w.GetComponent<MeshRendererComponent>(plane)->material = grayMat;
    setWorld(redCube, XMMatrixTranslation(0.0f, 0.5f, 0.0f));
    w.GetComponent<MeshRendererComponent>(redCube)->mesh = resources.meshes.Cube();
    w.GetComponent<MeshRendererComponent>(redCube)->material = redMat;
    w.ApplyStructuralChanges();

    RenderSystem rs;
    rs.enablePostFx = true; // ユーザーポストと CameraPostFx のマージは HDR 経路でだけ走る
    rs.enableShadows = false;
    rs.enableLocalShadows = false;
    rs.enableSsao = false;
    rs.enableOcclusionCulling = false;

    CameraOverride sceneCam;
    XMStoreFloat4x4(&sceneCam.view, view);
    sceneCam.position = { 0.0f, 8.0f, 0.0f };
    sceneCam.fovYDeg = 60.0f;
    sceneCam.nearZ = 0.1f;
    sceneCam.farZ = 100.0f;

    auto renderGame = [&](uint32_t viewKey, const LookOverride* look,
                          uint32_t clockViewKey = FrameTarget::kNoClockView) {
        return rig.RenderView(rs, w, path, shaders, resources, nullptr, viewKey, look, clockViewKey);
    };
    auto renderScene = [&](uint32_t viewKey, const LookOverride* look, int32_t debugViewMode = 0) {
        sceneCam.debugViewMode = debugViewMode;
        return rig.RenderView(rs, w, path, shaders, resources, &sceneCam, viewKey, look);
    };
    auto tint = [](const char* id, std::array<float, 4> color, int priority) {
        FxStackEntry e;
        e.kind = FxStackKind::Post;
        e.id = id;
        e.shader = "MyTint.post";
        e.insertion = PostInsertionPoint::BeforeTonemap; // 彩度 (トーンマップ側) より前
        e.priority = priority;
        e.properties["_Tint"] = color;
        return e;
    };
    auto plainAt = [&](const std::vector<uint8_t>& img) { return At(img, kLitPlaneX, kLitPlaneY); };
    auto cubeAt = [&](const std::vector<uint8_t>& img) { return At(img, kCubeTopX, kCubeTopY); };

    // 前提: CameraPostFx も fxstack も無い絵
    const std::vector<uint8_t> scene0 = renderScene(2, nullptr);
    const std::vector<uint8_t> game0 = renderGame(3, nullptr);
    Check(plainAt(scene0).g > 8 && plainAt(game0).g > 8, "L0: 床が灰色に描けている (前提。g が 0 でない)");

    // 適用中: マゼンタ (g を 0 にする) の tint と、後で消す "gone"。カメラへ付ける
    FxStackAsset applied;
    applied.passes = { tint("tint", { 1.0f, 0.0f, 1.0f, 1.0f }, 100), tint("gone", { 1.0f, 1.0f, 1.0f, 1.0f }, 200) };
    const AssetID appliedGuid{ ++guidCounter };
    {
        const std::filesystem::path file =
            dir / (std::wstring(L"look_applied_") + std::to_wstring(appliedGuid.value) + L".fxstack.json");
        Check(SaveFxStack(file.wstring(), applied), "L0: 適用中の fxstack を書き出せる");
        guids.entries.push_back({ appliedGuid.value, file.wstring() });
        w.AddComponent<CameraPostFxComponent>(camera);
        w.ApplyStructuralChanges();
        w.GetComponent<CameraPostFxComponent>(camera)->fxStack = appliedGuid;
    }
    const std::vector<uint8_t> applied3 = renderGame(3, nullptr);
    Check(plainAt(applied3).g < 4 && cubeAt(applied3).g < 4, "L0: 適用中の fxstack が Game ビューに効く (前提。マゼンタ = g が 0)");

    // 受け入れ 3: cameraOverride + look なし = 従来どおり (CameraPostFx も fxstack も出ない = ビット一致)
    Check(renderScene(2, nullptr) == scene0, "L3: look なしの Scene ビューは CameraPostFx / fxstack があっても絵が変わらない (ビット一致)");

    // 受け入れ 2: 試しの CameraPostFx (彩度 0) のビュー (viewKey 1) と、同じフレームの適用中のビュー (viewKey 3)
    LookOverride trialPost;
    trialPost.sourceCamera = camera;
    trialPost.hasPostFx = true;
    trialPost.postFx = *w.GetComponent<CameraPostFxComponent>(camera);
    trialPost.postFx.saturation = 0.0f;
    trialPost.isTrial = true;
    {
        const std::vector<uint8_t> trial = renderGame(1, &trialPost);
        const std::vector<uint8_t> after = renderGame(3, nullptr);
        const Pixel c = cubeAt(trial);
        LogPixel("L1a trial cube", c);
        Check(c.r > 8 && std::abs(c.r - c.g) <= 3 && std::abs(c.g - c.b) <= 3,
              "L1a: 試しの CameraPostFx (彩度 0) のビューは灰色に描かれる");
        Check(cubeAt(after).r - cubeAt(after).g > 20, "L1a: 同じフレームの look なしのビューは適用中 (赤い箱) のまま");
        Check(after == applied3, "L1a: look なしのビューの絵は試しのビューを描いても変わらない (ビット一致)");
    }

    // 試しの fxstack (全体のトゥーン + r を消す tint)
    FxStackAsset trialDoc;
    {
        FxStackEntry toon;
        toon.kind = FxStackKind::Surface;
        toon.id = "toon";
        toon.shader = "ToonFlat.surface";
        toon.scope = SurfaceScope::All;
        trialDoc.passes = { toon, tint("tint", { 0.0f, 1.0f, 1.0f, 1.0f }, 100) };
    }
    LookOverride trialFx;
    trialFx.sourceCamera = camera;
    trialFx.fxStack = &trialDoc;
    trialFx.fxRevision = 1;
    trialFx.isTrial = true;
    const size_t derivedBefore = resources.materials.DerivedSurfaceCount();
    std::vector<uint8_t> trialFxImage;
    {
        trialFxImage = renderGame(1, &trialFx);
        LogPixel("L1b trial plane", plainAt(trialFxImage));
        Check(plainAt(trialFxImage).r < 4 && plainAt(trialFxImage).g > 8, "L1b: 試しの fxstack のポスト (r を消す) が効く");
        const SurfaceOverrideStats stats = rs.LastSurfaceOverrideStats();
        Check(stats.activeEntries == 1 && stats.overridden == 2 && resources.materials.DerivedSurfaceCount() == derivedBefore + 2,
              "L1b: 試しの fxstack の表面の上書きが効く (床と箱の 2 つが派生マテリアルになる)");
        const std::vector<uint8_t> after = renderGame(3, nullptr);
        Check(after == applied3, "L1b: 同じフレームの look なしのビューは適用中のまま (ビット一致)");
        Check(rs.LastSurfaceOverrideStats().activeEntries == 0, "L1b: 適用中の文書に surface は無い (試しの文書が混ざらない)");
        Check(renderGame(1, &trialFx) == trialFxImage, "L1b: 試しと適用中を交互に描いても試しの絵は変わらない");
    }
    {
        // 同じ viewKey で試しと適用中を切り替える (ランナーの文書が追従し、派生マテリアルは混ざらない)
        const std::vector<uint8_t> trialOn3 = renderGame(3, &trialFx);
        Check(plainAt(trialOn3).r < 4 && plainAt(trialOn3).g > 8, "L1c: viewKey 3 でも試しの文書で描ける");
        const std::vector<uint8_t> back = renderGame(3, nullptr);
        Check(back == applied3, "L1c: 同じ viewKey で試しから適用中へ戻すと、適用中の絵にビット一致で戻る");
    }
    {
        // 文書の中身を変えて fxRevision を進めると、描画が取り込み直す
        trialDoc.passes[1].properties["_Tint"] = std::array<float, 4>{ 1.0f, 1.0f, 0.0f, 1.0f };
        trialFx.fxRevision = 2;
        const std::vector<uint8_t> img = renderGame(1, &trialFx);
        Check(plainAt(img).b < 4 && plainAt(img).r > 8, "L1d: fxRevision を進めると文書の変更が次の描画に出る");
    }

    // 受け入れ 3: cameraOverride + look
    {
        LookOverride sceneApplied;
        sceneApplied.sourceCamera = camera;
        const std::vector<uint8_t> img = renderScene(2, &sceneApplied);
        LogPixel("L3 scene look plane", plainAt(img));
        Check(plainAt(img).g < 4 && plainAt(scene0).g > 8, "L3: look を渡した Scene ビューには sourceCamera の適用中のポストが出る");
        const size_t derivedNow = resources.materials.DerivedSurfaceCount();
        const std::vector<uint8_t> trialImg = renderScene(2, &trialFx);
        Check(plainAt(trialImg).b < 4 && plainAt(trialImg).r > 8 &&
                  resources.materials.DerivedSurfaceCount() == derivedNow + 2,
              "L3: Scene ビューも試しの文書 (ポスト + 表面の上書き) で描ける");
        Check(renderScene(2, nullptr) == scene0 && resources.materials.DerivedSurfaceCount() == derivedNow,
              "L3: look を外した Scene ビューは従来の絵 (ビット一致) に戻り、派生マテリアルも捨てられる");

        const std::vector<uint8_t> unlitNull = renderScene(2, nullptr, 1);
        Check(renderScene(2, &sceneApplied, 1) == unlitNull, "L3: Unlit 表示では look を無視する (ビット一致)");
        Check(renderScene(2, &sceneApplied, 2) == renderScene(2, nullptr, 2), "L3: Wireframe 表示でも look を無視する");
        const std::vector<uint8_t> vk0Null = rig.RenderView(rs, w, path, shaders, resources, &sceneCam, 0, nullptr);
        const std::vector<uint8_t> vk0Look = rig.RenderView(rs, w, path, shaders, resources, &sceneCam, 0, &sceneApplied);
        Check(vk0Look == vk0Null, "L3: viewKey 0 の Scene ビューは look を無視する (ビット一致)");

        LookOverride noCamera;
        Check(renderScene(2, &noCamera) == scene0, "L3: sourceCamera が無い look は何も足さない (ビット一致)");
        LookOverride deadCamera;
        deadCamera.sourceCamera = plane; // カメラではないエンティティ
        Check(renderScene(2, &deadCamera) == scene0, "L3: sourceCamera がカメラでなければ何も足さない (ビット一致)");
    }

    // 受け入れ 4 (描画側): 未保存の文書が描画に使われる。ファイルには tint が残ったまま
    {
        resources.fxStacks.SetDocument(appliedGuid, FxStackAsset{});
        const std::vector<uint8_t> img = renderGame(3, nullptr);
        Check(plainAt(img).g > 8 && resources.fxStacks.IsDirty(appliedGuid),
              "L4: FxStackLibrary の未保存の文書 (空) が描画に使われる (ファイルのマゼンタは出ない)");
    }

    // 受け入れ 3b: スクリプトの上書き (CameraFxState)。読むだけのビューは消さず、適用中のビューだけが消す
    {
        resources.fxStacks.SetDocument(appliedGuid, applied);
        auto state = [&]() -> CameraFxState& { return w.CameraFx(camera, appliedGuid); };
        state().passes["gone"].overrides["_Tint"] = std::array<float, 4>{ 1.0f, 1.0f, 0.0f, 1.0f };
        state().passes["tint"].overrides["_Tint"] = std::array<float, 4>{ 0.0f, 1.0f, 0.0f, 1.0f };

        FxStackAsset trialNoGone;
        trialNoGone.passes = { tint("tint", { 1.0f, 0.0f, 1.0f, 1.0f }, 100) };
        LookOverride trialView;
        trialView.sourceCamera = camera;
        trialView.fxStack = &trialNoGone;
        trialView.fxRevision = 10;
        trialView.isTrial = true;
        LookOverride sceneView;
        sceneView.sourceCamera = camera;
        auto greenOnly = [&](const std::vector<uint8_t>& img) {
            const Pixel p = plainAt(img);
            return p.r < 4 && p.b < 4 && p.g > 8;
        };

        const std::vector<uint8_t> t = renderGame(1, &trialView);
        Check(state().Find("gone") != nullptr, "L5: 試しのビュー (パスを 1 本消した文書) は適用中のパスの上書きを消さない");
        const std::vector<uint8_t> sc = renderScene(2, &sceneView);
        Check(state().Find("gone") != nullptr, "L5: Scene ビューのルック表示も上書きを消さない");
        const std::vector<uint8_t> a = renderGame(3, nullptr);
        Check(state().Find("gone") != nullptr && state().Find("tint") != nullptr,
              "L5: 適用中のビューは文書にあるパスの上書きを消さない");
        Check(greenOnly(t) && greenOnly(sc) && greenOnly(a), "L5: スクリプトの上書きは試し / Scene ルック / 適用中のどのビューにも効く");

        // 適用中の文書から "gone" を消す。読むだけのビューが描いても上書きは残り、適用中のビューが描くと消える
        FxStackAsset applied2;
        applied2.passes = { tint("tint", { 1.0f, 0.0f, 1.0f, 1.0f }, 100) };
        resources.fxStacks.SetDocument(appliedGuid, applied2);
        renderGame(1, &trialView);
        renderScene(2, &sceneView);
        Check(state().Find("gone") != nullptr, "L5: 文書から消えたパスの上書きは、試し / Scene ルックのビューが描いても残る");
        renderGame(3, nullptr);
        Check(state().Find("gone") == nullptr && state().Find("tint") != nullptr,
              "L5: 適用中のビューが描くと、文書から消えたパスの上書きだけが消える");
    }

    // 受け入れ 5: clockViewKey。比較の左 (viewKey 1) を右 (viewKey 3) の時計に揃える
    {
        renderGame(1, nullptr, 3);
        const uint32_t left = rs.LastViewFrameIndex();
        renderGame(3, nullptr);
        const uint32_t right = rs.LastViewFrameIndex();
        Check(left == right, "L6: clockViewKey = 3 の viewKey 1 は、同じフレームの viewKey 3 と同じ viewFrameIndex になる");
        renderGame(1, nullptr);
        const uint32_t own = rs.LastViewFrameIndex();
        renderGame(1, nullptr);
        Check(rs.LastViewFrameIndex() == own + 1, "L6: 既定は自分の viewKey の通番 (描くたびに 1 進む)");
        renderGame(1, nullptr, 4);
        Check(rs.LastViewFrameIndex() == own + 2, "L6: 範囲外の clockViewKey は無視して自分の通番を使う");
    }

    // 受け入れ 3 (M109f): 左右比較の入切が Game ビュー (viewKey 3) の履歴 (TAA・自動露出) を乱さない。
    // 比較する側 (rsCompare) は frame 2〜5 だけ、右 (viewKey 3) の前に viewKey 1 を (時計を 3 に揃えて) 描く。
    // 左には灰色の試しを渡して、履歴が漏れれば viewKey 3 の絵が変わるようにする。比較しない側 (rsPlain) と毎フレームビット一致
    {
        CameraPostFxComponent* postFx = w.GetComponent<CameraPostFxComponent>(camera);
        postFx->autoExposure = true;
        postFx->taaOn = true; // Deferred だけで効く (Forward では何も起きず、露出の履歴だけを見る)
        auto configure = [](RenderSystem& r) {
            r.enablePostFx = true;
            r.enableShadows = false;
            r.enableLocalShadows = false;
            r.enableSsao = false;
            r.enableOcclusionCulling = false;
        };
        RenderSystem rsPlain;
        RenderSystem rsCompare;
        configure(rsPlain);
        configure(rsCompare);
        rsCompare.ResetViewHistory(0);  // 範囲外 (0 / 4 以上) は何もしない
        rsCompare.ResetViewHistory(99);
        bool allSame = true;
        bool leftDiffers = true;
        for (int frame = 0; frame < 8; ++frame) {
            const bool comparing = frame >= 2 && frame <= 5;
            if (frame == 2) {
                rsCompare.ResetViewHistory(1); // 比較の開始 (GameViewWindow と同じ)
            }
            std::vector<uint8_t> left;
            if (comparing) {
                left = rig.RenderView(rsCompare, w, path, shaders, resources, nullptr, 1, &trialPost, 3);
            }
            const std::vector<uint8_t> plain = rig.RenderView(rsPlain, w, path, shaders, resources, nullptr, 3, nullptr);
            const std::vector<uint8_t> right = rig.RenderView(rsCompare, w, path, shaders, resources, nullptr, 3, nullptr);
            allSame = allSame && (plain == right);
            if (comparing) {
                leftDiffers = leftDiffers && (left != right);
            }
        }
        Check(allSame, "L7: 比較の入切 (viewKey 1 を frame 2〜5 に描く) があっても、viewKey 3 の絵は比較しない描画と毎フレームビット一致 (TAA・自動露出の履歴が乱れない)");
        Check(leftDiffers, "L7: 前提: 比較の左 (灰色の試し) は右と違う絵になっている");
    }
}

} // namespace

bool RunSurfaceOverrideSelfTest()
{
    MYE_LOG_INFO("==== M109 surface override self test (sub-01) ====");
    g_fails = 0;
    RegisterBuiltinComponents();
    TestResolve();
    TestRenderGroup();
    TestDerivedMaterialApi();
    if (g_fails != 0) {
        MYE_LOG_ERROR("==== M109 surface override self test: %d FAILURE(S) ====", g_fails);
        return false;
    }
    MYE_LOG_INFO("==== M109 surface override self test: ALL PASS ====");
    return true;
}

bool RunSurfaceOverrideRenderSelfTest()
{
    MYE_LOG_INFO("==== M109 surface override render self test (sub-01) ====");
    g_fails = 0;
    RegisterBuiltinComponents();

    GraphicsDevice device;
    if (!device.Init(true)) {
        MYE_LOG_ERROR("  FAIL: WARP device init");
        return false;
    }
    const std::wstring engineShaderDir = FindEngineShaderDir();
    Check(!engineShaderDir.empty(), "engine shader dir found");
    if (engineShaderDir.empty()) {
        device.Shutdown();
        return false;
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / L"mye_surface_override_selftest";
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    // 自作サーフェスの見本: 固定色 (0.2, 0.8, 0.3)。TestInheritance 用に引き継ぎ対象の Properties も持つ
    WriteText(dir / L"OverrideProbe.surface.hlsl", R"HLSL(
/*@MyEngineProperties
_BaseColor ("Base Color", Color) = (1, 1, 1, 1)
_Tint ("Tint", Color) = (0.2, 0.4, 0.6, 1)
_MainTex ("Main Tex", 2D) = "white" {}
_NormalMap ("Normal Map", 2D) = "white" {}
@*/
#include "MyEngineSurface.hlsli"
cbuffer MyEnginePerMaterial
{
    float4 _BaseColor;
    float4 _Tint;
};
Texture2D _MainTex;
Texture2D _NormalMap;
struct VSIn { float3 pos : POSITION; };
struct VSOut { float4 pos : SV_Position; };
VSOut VSMain(VSIn v)
{
    VSOut o;
    o.pos = mul(mul(float4(v.pos, 1.0f), gWorld), gViewProj);
    return o;
}
float4 PSMain(VSOut i) : SV_Target
{
    // cbuffer の変数は使われていないと最適化で反射から消え、CB の中身を検査できない。畳み込めない条件で参照しておく
    if (_BaseColor.a < -1000.0f || _Tint.a < -1000.0f) {
        return float4(1.0f, 0.0f, 0.0f, 1.0f);
    }
    return float4(0.2f, 0.8f, 0.3f, 1.0f);
}
)HLSL");
    {
        nlohmann::json j;
        j["shader"] = "OverrideProbe.surface";
        WriteText(dir / L"Custom.mat.json", j.dump(2));
    }

    ShaderManager shaders;
    Check(shaders.Init(device, { dir.wstring(), engineShaderDir }), "shader manager init");
    RenderResources resources;
    resources.Init(device);
    ForwardPath forwardPath;
    DeferredPath deferredPath;
    Check(forwardPath.Init(device, shaders) && deferredPath.Init(device, shaders), "Forward / DeferredPath::Init");

    Material red;
    red.shader = AssetID{ HashStr("forward_lit") };
    red.texture = resources.textures.White();
    red.baseColor = { 0.8f, 0.2f, 0.2f, 1.0f };
    const AssetID redMat = resources.materials.Register("sel_red", red);
    Material gray = red;
    gray.baseColor = { 0.5f, 0.5f, 0.5f, 1.0f };
    const AssetID grayMat = resources.materials.Register("sel_gray", gray);
    const AssetID customMat =
        resources.materials.LoadFromFile((dir / L"Custom.mat.json").wstring(), resources.textures, dir.wstring());
    Check(!customMat.IsNull() && resources.materials.SurfaceShaderName(customMat) != nullptr,
          "自作サーフェスのマテリアルが読める");

    RenderRig rig;
    Check(rig.Init(device), "描画先 (RTV / DSV / staging) を作成できる");

    GuidTable guids;
    assetguid::Install(&ResolveTestGuid, &guids);
    uint64_t guidCounter = 0xF000;

    TestInheritance(device, shaders, resources);
    resources.materials.SweepDerivedSurfaces(1, 2); // 引き継ぎの試験で作った派生 (owner 1) を捨てる
    RunScenarios("Forward", device, shaders, resources, forwardPath, rig, dir, guids, redMat, grayMat, customMat,
                 guidCounter);
    RunScenarios("Deferred", device, shaders, resources, deferredPath, rig, dir, guids, redMat, grayMat, customMat,
                 guidCounter);
    RunLookScenarios("Forward", device, shaders, resources, forwardPath, rig, dir, guids, redMat, grayMat,
                     guidCounter);
    RunLookScenarios("Deferred", device, shaders, resources, deferredPath, rig, dir, guids, redMat, grayMat,
                     guidCounter);
    RunSkinScenario("Forward", device, shaders, resources, forwardPath, rig, dir, guids, redMat, grayMat,
                    guidCounter);
    RunSkinScenario("Deferred", device, shaders, resources, deferredPath, rig, dir, guids, redMat, grayMat,
                    guidCounter);

    assetguid::Install(nullptr, nullptr);
    forwardPath.Shutdown();
    deferredPath.Shutdown();
    device.Shutdown();
    fs::remove_all(dir, ec);

    if (g_fails != 0) {
        MYE_LOG_ERROR("==== M109 surface override render self test: %d FAILURE(S) ====", g_fails);
        return false;
    }
    MYE_LOG_INFO("==== M109 surface override render self test: ALL PASS ====");
    return true;
}

} // namespace mye
