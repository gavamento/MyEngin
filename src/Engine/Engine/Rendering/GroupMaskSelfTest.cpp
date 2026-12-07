//====================================================================================
//                          GroupMaskSelfTest.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ポストの物単位 (M109 sub-03) の回帰テストの実装
//====================================================================================
#include "Engine/Engine/Rendering/GroupMaskSelfTest.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <DirectXMath.h>

#include "Engine/Core/Asset/AssetGuidResolver.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/ComponentRegistry.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Core/Util/Hash.h"
#include "Engine/Engine/Rendering/RenderSystem.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/Scene/RenderGroups.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Device/RenderTexture.h"
#include "Engine/Renderer/Mesh/Skeleton.h"
#include "Engine/Renderer/Passes/GroupMaskPass.h"
#include "Engine/Renderer/Pipeline/DeferredPath.h"
#include "Engine/Renderer/Pipeline/ForwardPath.h"
#include "Engine/Renderer/PostFx/FxStackAsset.h"
#include "Engine/Renderer/PostFx/ProjectEffectRunner.h"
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

// ---------------------------------------------------------------------------
// ヘッドレス
// ---------------------------------------------------------------------------

// group_mask_resolve.hlsl の ViewDepth の CPU ミラー (変更時は両方更新)
float ViewDepthMirror(float d, float proj33, float proj43, bool ortho)
{
    return ortho ? (d - proj43) / proj33 : proj43 / (d - proj33);
}

void TestDepthMath()
{
    MYE_LOG_INFO("-- 深度の線形化 (HLSL ミラー) と許容幅 --");
    const float zs[] = { 0.1f, 1.0f, 7.0f, 50.0f, 100.0f };
    {
        XMFLOAT4X4 p;
        XMStoreFloat4x4(&p, XMMatrixPerspectiveFovLH(XMConvertToRadians(60.0f), 1.0f, 0.1f, 100.0f));
        bool ok = true;
        for (float z : zs) {
            const float d = (z * p._33 + p._43) / z; // 行ベクトル規約の clip.z / clip.w
            ok = ok && std::fabs(ViewDepthMirror(d, p._33, p._43, false) - z) <= 1e-3f * z;
        }
        Check(ok && p._44 == 0.0f, "透視: 深度 → 視深度が元の z に戻る (射影の _33 / _43 だけで足りる)");
    }
    {
        XMFLOAT4X4 p;
        XMStoreFloat4x4(&p, XMMatrixOrthographicLH(20.0f, 10.0f, 0.1f, 100.0f));
        bool ok = true;
        for (float z : zs) {
            const float d = z * p._33 + p._43;
            ok = ok && std::fabs(ViewDepthMirror(d, p._33, p._43, true) - z) <= 1e-3f * z;
        }
        Check(ok && p._44 == 1.0f, "正射影: 深度 → 視深度が元の z に戻る (_44 != 0 で判別できる)");
    }
    Check(GroupMaskPass::kDepthToleranceRel > 0.0f && GroupMaskPass::kDepthToleranceRel <= 0.01f
              && GroupMaskPass::kDepthToleranceAbs > 0.0f && GroupMaskPass::kDepthToleranceAbs <= 0.01f,
          "許容幅: 相対 1% 以下・絶対 1cm 以下 (手前の物の縁から漏れない範囲)");
}

void TestRunnerDesc()
{
    MYE_LOG_INFO("-- ProjectEffectRunner: group / maskDilatePx の流入 --");
    ProjectEffectRunner runner;
    Check(!runner.HasGroupedPasses(), "空: グループ付きのパスは無い");
    ProjectPostPassDesc plain;
    plain.id = "a";
    plain.shaderName = "A.post";
    runner.SetPasses({ plain });
    Check(!runner.HasGroupedPasses(), "group 0 のパスだけ: false");
    ProjectPostPassDesc grouped = plain;
    grouped.group = 2;
    grouped.maskDilatePx = 3;
    runner.SetPasses({ grouped });
    Check(runner.HasGroupedPasses(), "同じ id / シェーダ / 挿入点でも SetPasses が group を更新する");
    const auto sorted = runner.CollectSortedPasses(PostInsertionPoint::BeforeTonemap);
    Check(sorted.size() == 1 && sorted[0]->group == 2 && sorted[0]->maskDilatePx == 3,
          "maskDilatePx も更新される");
    Check(runner.UsedGroupMask() == 0x02, "UsedGroupMask: グループ 2 のビットだけ");
    ProjectPostPassDesc other = plain;
    other.id = "b";
    other.shaderName = "B.post";
    other.group = 8;
    runner.SetPasses({ grouped, other });
    Check(runner.UsedGroupMask() == 0x82, "UsedGroupMask: 使っているグループの和");
    grouped.enabled = false;
    runner.SetPasses({ grouped });
    Check(!runner.HasGroupedPasses() && runner.UsedGroupMask() == 0, "無効なパスはグループ付きに数えない");
}

// 実効グループの引き方 (祖先を辿る) の実測: マスクパスは毎フレーム全アイテムに EffectiveMask を引くので、
// フレーム内キャッシュが要るかを見る (結果はログ。判定は正しさだけ)
void TestEffectiveMaskCost()
{
    MYE_LOG_INFO("-- EffectiveMask の費用 (フレーム内キャッシュの要否) --");
    Scene scene;
    World& w = scene.GetWorld();
    constexpr int kRoots = 500;
    constexpr int kDepth = 20; // 1 本の鎖 = 深さ 20
    std::vector<EntityID> leaves;
    for (int r = 0; r < kRoots; ++r) {
        GameObject parent = scene.CreateGameObjectTracked("R");
        w.ApplyStructuralChanges();
        if (r % 2 == 0) {
            parent.AddComponent<RenderGroupComponent>()->mask = 0x01;
        }
        for (int d = 1; d < kDepth; ++d) {
            GameObject child = scene.CreateGameObjectTracked("C");
            child.SetParent(parent);
            parent = child;
        }
        w.ApplyStructuralChanges();
        leaves.push_back(parent.Id());
    }
    Check(RenderGroups::AnyInWorld(w), "AnyInWorld: 付いた物がある");
    const auto start = std::chrono::steady_clock::now();
    int hit = 0;
    for (const EntityID e : leaves) {
        hit += RenderGroups::EffectiveMask(w, e) == 0x01 ? 1 : 0;
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    Check(hit == kRoots / 2, "深さ 20 の鎖の末端が祖先のグループを継承する");
    MYE_LOG_INFO("    EffectiveMask: 末端 %d 個 (深さ %d) = %.3f ms (1 個あたり %.2f us)", kRoots, kDepth, ms,
                 ms * 1000.0 / kRoots);
}

// ---------------------------------------------------------------------------
// WARP のオフスクリーン描画
// ---------------------------------------------------------------------------
constexpr int kImage = 96;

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

class Rig {
public:
    bool Init(GraphicsDevice& device)
    {
        device_ = &device;
        return target_.Create(device, kImage, kImage);
    }

    // Game ビュー (viewKey 3)。深度 SRV を渡す (グループマスクの可視判定がシーン深度を読む)
    std::vector<uint8_t> Render(RenderSystem& rs, World& world, IRenderPath& path, ShaderManager& shaders,
                                RenderResources& resources)
    {
        FrameTarget target;
        target.rtv = target_.RTV();
        target.dsv = target_.DSV();
        target.depthSRV = target_.DepthSRV();
        target.dsvReadOnly = target_.DSVReadOnly();
        target.width = kImage;
        target.height = kImage;
        target.clearColor[0] = target.clearColor[1] = target.clearColor[2] = 0.0f;
        target.clearColor[3] = 1.0f;
        target.viewKey = 3;
        rs.Render(world, *device_, path, shaders, resources, target, nullptr, nullptr, nullptr);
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

// 試験用ポスト (AfterTonemap で全画面を赤にする) の出力
bool IsRed(const Pixel& p)
{
    return p.r >= 250 && p.g <= 4 && p.b <= 4;
}

int CountRed(const std::vector<uint8_t>& image)
{
    int n = 0;
    for (int y = 0; y < kImage; ++y) {
        for (int x = 0; x < kImage; ++x) {
            n += IsRed(At(image, x, y)) ? 1 : 0;
        }
    }
    return n;
}

// image の赤でない画素がすべて base と一致するか (合成が「マスクの外は入力そのまま」であること)
bool NonRedEqualsBase(const std::vector<uint8_t>& image, const std::vector<uint8_t>& base)
{
    if (image.size() != base.size()) {
        return false;
    }
    for (int y = 0; y < kImage; ++y) {
        for (int x = 0; x < kImage; ++x) {
            const Pixel a = At(image, x, y);
            const Pixel b = At(base, x, y);
            if (!IsRed(a) && (std::abs(a.r - b.r) > 1 || std::abs(a.g - b.g) > 1 || std::abs(a.b - b.b) > 1)) {
                return false;
            }
        }
    }
    return true;
}

// 行 y を左から見て最初の赤い画素の x (無ければ -1)
int FirstRedX(const std::vector<uint8_t>& image, int y)
{
    for (int x = 0; x < kImage; ++x) {
        if (IsRed(At(image, x, y))) {
            return x;
        }
    }
    return -1;
}

// 列 x を上から見て最初の赤い画素の y
int FirstRedY(const std::vector<uint8_t>& image, int x)
{
    for (int y = 0; y < kImage; ++y) {
        if (IsRed(At(image, x, y))) {
            return y;
        }
    }
    return -1;
}

void LogPixel(const char* label, const Pixel& p)
{
    MYE_LOG_INFO("    %s = (%d,%d,%d)", label, p.r, p.g, p.b);
}

// シーン: 真上から見下ろすカメラ (+Z が画面の上)、床、グループ 1 の箱 A、A の右側を前から隠す高い箱 B (グループなし)
struct SceneIds {
    EntityID camera, sun, plane, cubeA, cubeB;
};

struct Materials {
    AssetID gray, blue, green;
};

struct Probe {
    int visibleAx, hiddenAx, boxBx, bgX, bgY; // 行 48 上の観測点 (A の見えている部分 / A が B に隠れた部分 / B だけ / 背景)
};

class MaskScenario {
public:
    MaskScenario(GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources, IRenderPath& path,
                 Rig& rig, const std::filesystem::path& dir, GuidTable& guids, uint64_t& guidCounter,
                 const Materials& mats, const char* label, bool ortho)
        : shaders_(shaders), resources_(resources), path_(path), rig_(rig), dir_(dir), guids_(guids),
          guidCounter_(guidCounter), label_(label), ortho_(ortho)
    {
        (void)device;
        World& w = scene_.GetWorld();
        auto makeEntity = [&](const char* name) {
            GameObject go = scene_.CreateGameObjectTracked(name);
            w.ApplyStructuralChanges();
            if (!w.GetComponent<WorldMatrixComponent>(go.Id())) {
                w.AddComponent<WorldMatrixComponent>(go.Id());
            }
            w.ApplyStructuralChanges();
            return go.Id();
        };
        ids_.camera = makeEntity("Camera");
        ids_.sun = makeEntity("Sun");
        ids_.plane = makeEntity("Plane");
        ids_.cubeA = makeEntity("CubeA");
        ids_.cubeB = makeEntity("CubeB");
        w.AddComponent<CameraComponent>(ids_.camera);
        w.AddComponent<LightComponent>(ids_.sun);
        w.AddComponent<MeshRendererComponent>(ids_.plane);
        w.AddComponent<MeshRendererComponent>(ids_.cubeA);
        w.AddComponent<MeshRendererComponent>(ids_.cubeB);
        w.AddComponent<CameraPostFxComponent>(ids_.camera);
        w.ApplyStructuralChanges();

        const XMMATRIX view =
            XMMatrixLookAtLH(XMVectorSet(0, 8, 0, 1), XMVectorSet(0, 0, 0, 1), XMVectorSet(0, 0, 1, 0));
        SetWorld(ids_.camera, XMMatrixInverse(nullptr, view));
        CameraComponent* cam = w.GetComponent<CameraComponent>(ids_.camera);
        cam->farZ = 100.0f;
        cam->orthographic = ortho;
        cam->orthoSize = 5.0f;
        w.GetComponent<CameraPostFxComponent>(ids_.camera)->fxaaOn = false; // 縁の滲みを入れない
        SetWorld(ids_.sun, XMMatrixRotationX(XMConvertToRadians(60.0f)));
        w.GetComponent<LightComponent>(ids_.sun)->ambient = { 0.1f, 0.1f, 0.1f };
        SetWorld(ids_.plane, XMMatrixScaling(10.0f, 1.0f, 10.0f));
        w.GetComponent<MeshRendererComponent>(ids_.plane)->mesh = resources.meshes.Plane();
        w.GetComponent<MeshRendererComponent>(ids_.plane)->material = mats.gray;
        // A: x ∈ [-2,-1]、高さ 1。B: 高さ 3 (カメラに近い) で A の右半分を覆う。透視と正射影で画面上の大きさが違うので B の x を変える
        SetWorld(ids_.cubeA, XMMatrixTranslation(-1.5f, 0.5f, 0.0f));
        w.GetComponent<MeshRendererComponent>(ids_.cubeA)->mesh = resources.meshes.Cube();
        w.GetComponent<MeshRendererComponent>(ids_.cubeA)->material = mats.blue;
        SetWorld(ids_.cubeB, XMMatrixScaling(1.0f, 3.0f, 1.0f) * XMMatrixTranslation(ortho ? -1.2f : -0.6f, 1.5f, 0.0f));
        w.GetComponent<MeshRendererComponent>(ids_.cubeB)->mesh = resources.meshes.Cube();
        w.GetComponent<MeshRendererComponent>(ids_.cubeB)->material = mats.green;
        w.AddComponent<RenderGroupComponent>(ids_.cubeA)->mask = RenderGroups::BitOf(1);
        w.ApplyStructuralChanges();

        rs_.enablePostFx = true;
        rs_.enableShadows = false;
        rs_.enableLocalShadows = false;
        rs_.enableSsao = false;
        rs_.enableOcclusionCulling = false;

        // 1 ユニット: 透視 (y=1 の面) ≒ 11.9 px、正射影 = 9.6 px。A の上面は x ∈ [24,36] (透視) / [29,38] (正射影)
        probe_ = ortho ? Probe{ 30, 35, 40, 80, 20 } : Probe{ 26, 33, 42, 80, 20 };
    }

    World& GetWorld() { return scene_.GetWorld(); }
    const SceneIds& Ids() const { return ids_; }
    RenderSystem& Rs() { return rs_; }
    const Probe& GetProbe() const { return probe_; }

    std::vector<uint8_t> Render() { return rig_.Render(rs_, scene_.GetWorld(), path_, shaders_, resources_); }

    // fxstack を書き、カメラの CameraPostFx.fxStack をそれへ向ける (毎回別 GUID = 必ず読み直す)
    void UseFxStack(const std::vector<FxStackEntry>& entries)
    {
        const uint64_t guid = ++guidCounter_;
        const std::filesystem::path file =
            dir_ / (std::wstring(L"groupmask_") + std::to_wstring(guid) + L".fxstack.json");
        FxStackAsset asset;
        asset.passes = entries;
        Check(SaveFxStack(file.wstring(), asset), "fxstack を書き出せる");
        guids_.entries.push_back({ guid, file.wstring() });
        scene_.GetWorld().GetComponent<CameraPostFxComponent>(ids_.camera)->fxStack = AssetID{ guid };
    }

    static FxStackEntry RedPost(const char* id, int group, int dilate, bool enabled = true,
                                PostInsertionPoint insertion = PostInsertionPoint::AfterTonemap)
    {
        FxStackEntry e;
        e.kind = FxStackKind::Post;
        e.id = id;
        e.shader = "GroupRed.post";
        e.insertion = insertion;
        e.group = group;
        e.maskDilatePx = dilate;
        e.enabled = enabled;
        return e;
    }

    void SetWorld(EntityID e, const XMMATRIX& m)
    {
        XMStoreFloat4x4(&scene_.GetWorld().GetComponent<WorldMatrixComponent>(e)->value, m);
    }

    const char* Label() const { return label_; }
    bool Ortho() const { return ortho_; }

private:
    ShaderManager& shaders_;
    RenderResources& resources_;
    IRenderPath& path_;
    Rig& rig_;
    const std::filesystem::path& dir_;
    GuidTable& guids_;
    uint64_t& guidCounter_;
    const char* label_;
    bool ortho_;
    Scene scene_;
    SceneIds ids_;
    RenderSystem rs_;
    Probe probe_ = {};
};

// 受け入れ 7 / 8 の道具: A のグループを外して B だけを G1 にし、B の見えている画素の集合 (赤) を返す
std::vector<uint8_t> RenderOccluderOnly(MaskScenario& s, int renderCountBefore)
{
    World& w = s.GetWorld();
    w.RemoveComponent<RenderGroupComponent>(s.Ids().cubeA);
    w.AddComponent<RenderGroupComponent>(s.Ids().cubeB)->mask = RenderGroups::BitOf(1);
    w.ApplyStructuralChanges();
    s.UseFxStack({ MaskScenario::RedPost("r", 1, 0) });
    for (int i = 0; i < renderCountBefore; ++i) {
        (void)s.Render();
    }
    std::vector<uint8_t> image = s.Render();
    w.RemoveComponent<RenderGroupComponent>(s.Ids().cubeB);
    w.AddComponent<RenderGroupComponent>(s.Ids().cubeA)->mask = RenderGroups::BitOf(1);
    w.ApplyStructuralChanges();
    return image;
}

// 両方の画像で赤い画素の数 (= A の効果が B の見えている画素へ漏れた数)
int CountRedBoth(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
{
    int n = 0;
    for (int y = 0; y < kImage; ++y) {
        for (int x = 0; x < kImage; ++x) {
            n += (IsRed(At(a, x, y)) && IsRed(At(b, x, y))) ? 1 : 0;
        }
    }
    return n;
}

// 受け入れ 1 / 2 / 5 / 6: 見えている画素だけ・隠れた部分・膨張・走らない条件
void RunVisibilityScenarios(MaskScenario& s)
{
    MYE_LOG_INFO("-- RenderSystem (%s%s): グループのポスト --", s.Label(), s.Ortho() ? " / 正射影" : "");
    const Probe& pr = s.GetProbe();
    RenderSystem& rs = s.Rs();

    const std::vector<uint8_t> base = s.Render();
    LogPixel("base A", At(base, pr.visibleAx, 48));
    LogPixel("base B", At(base, pr.boxBx, 48));
    Check(CountRed(base) == 0, "前提: ポストの無い絵に赤い画素は無い");

    // 5: fxstack なし / group 0 のポスト / 無効なグループ付き = マスクパス 0 回
    const uint64_t runs0 = rs.GroupMaskPassRuns();
    {
        s.UseFxStack({ MaskScenario::RedPost("r", 1, 0, /*enabled=*/false) });
        const std::vector<uint8_t> img = s.Render();
        Check(rs.GroupMaskPassRuns() == runs0 && img == base, "5: 無効なグループ付きパスだけ: マスクパス 0 回・絵がビット一致");
    }
    {
        // group 0 のポスト (従来の全体) は全面を赤にする。マスクパスは走らない
        s.UseFxStack({ MaskScenario::RedPost("r", 0, 0) });
        const std::vector<uint8_t> img = s.Render();
        Check(rs.GroupMaskPassRuns() == runs0 && CountRed(img) == kImage * kImage,
              "5: group 0 のポストは従来どおり全画面に効く・マスクパス 0 回");
    }
    {
        // グループ 2 のパスだが、グループ 2 の物が無い = マスクに描く物が無い → パスは走らず入力をそのまま写す
        s.UseFxStack({ MaskScenario::RedPost("r", 2, 1) });
        const std::vector<uint8_t> img = s.Render();
        Check(rs.GroupMaskPassRuns() == runs0 && img == base,
              "5: グループ 2 の物が居ない: マスクパス 0 回・効果を描かず絵がビット一致");
    }

    // 1: G1 の A だけが赤。B に隠れた部分・B・背景は元のまま
    s.UseFxStack({ MaskScenario::RedPost("r", 1, 0) });
    const std::vector<uint8_t> g1 = s.Render();
    LogPixel("G1 visible A", At(g1, pr.visibleAx, 48));
    LogPixel("G1 hidden A", At(g1, pr.hiddenAx, 48));
    LogPixel("G1 B", At(g1, pr.boxBx, 48));
    Check(rs.GroupMaskPassRuns() == runs0 + 1 && rs.LastGroupMaskDrawCount() == 1,
          "1: マスクパスが 1 回走り、描いた物は A の 1 つだけ");
    Check(IsRed(At(g1, pr.visibleAx, 48)), "1: A の見えている画素が赤");
    Check(!IsRed(At(g1, pr.hiddenAx, 48)), "1: A の B に隠れた画素は赤くならない (深度比較)");
    Check(!IsRed(At(g1, pr.boxBx, 48)) && !IsRed(At(g1, pr.bgX, pr.bgY)), "1: B 自身と背景は赤くならない");
    Check(NonRedEqualsBase(g1, base), "1: 赤でない画素は元の絵と一致する (合成はマスクの外で入力そのまま)");
    const int redCount = CountRed(g1);
    Check(redCount > 20, "1: A の見えている領域に赤い画素がまとまってある");
    MYE_LOG_INFO("    赤い画素数 = %d", redCount);

    // 同じ条件でグループを付けた物を B にも足す: B (手前) が見えるのでその画素も赤。A の隠れた画素は B で赤 (B が G1 だから)
    {
        s.GetWorld().AddComponent<RenderGroupComponent>(s.Ids().cubeB)->mask = RenderGroups::BitOf(1);
        s.GetWorld().ApplyStructuralChanges();
        const std::vector<uint8_t> both = s.Render();
        Check(IsRed(At(both, pr.hiddenAx, 48)) && IsRed(At(both, pr.boxBx, 48)),
              "1: B も G1 にすると、B の画素 (A を隠している所を含む) も赤になる");
        s.GetWorld().RemoveComponent<RenderGroupComponent>(s.Ids().cubeB);
        s.GetWorld().ApplyStructuralChanges();
    }

    // BeforeTonemap でも動く (トーンマップ前の HDR で合成する)
    {
        s.UseFxStack({ MaskScenario::RedPost("r", 1, 0, true, PostInsertionPoint::BeforeTonemap) });
        const std::vector<uint8_t> img = s.Render();
        const Pixel a = At(img, pr.visibleAx, 48);
        const Pixel hb = At(img, pr.hiddenAx, 48);
        const Pixel bb = At(base, pr.hiddenAx, 48);
        LogPixel("BeforeTonemap visible A", a);
        Check(a.r > 150 && a.g <= 4 && a.b <= 4, "1: BeforeTonemap でも A の画素だけ赤みに変わる");
        Check(std::abs(hb.r - bb.r) <= 1 && std::abs(hb.g - bb.g) <= 1 && std::abs(hb.b - bb.b) <= 1,
              "1: BeforeTonemap: 隠れた部分は元のまま");
    }

    // 2: 膨張。0 と 2 で、左端が 2 画素外へ・上端が 2 画素外へ広がる (横→縦の最大値フィルタ)
    s.UseFxStack({ MaskScenario::RedPost("r", 1, 0) });
    const std::vector<uint8_t> d0 = s.Render();
    s.UseFxStack({ MaskScenario::RedPost("r", 1, 2) });
    const std::vector<uint8_t> d2 = s.Render();
    const int x0 = FirstRedX(d0, 48);
    const int x2 = FirstRedX(d2, 48);
    const int y0 = FirstRedY(d0, pr.visibleAx);
    const int y2 = FirstRedY(d2, pr.visibleAx);
    MYE_LOG_INFO("    左端 x: dilate 0 = %d / 2 = %d、上端 y: 0 = %d / 2 = %d", x0, x2, y0, y2);
    Check(x0 > 2 && x2 == x0 - 2, "2: maskDilatePx = 2 で左の縁が 2 px 外まで効き、3 px 外には効かない");
    Check(y0 > 2 && y2 == y0 - 2, "2: 縦にも 2 px 広がる");
    Check(CountRed(d2) > CountRed(d0), "2: 0 では広げず、2 では広がる");
    // 隠れた物の上へは、見えている画素から広がった分だけ (見えない画素そのものは種にならない)
    Check(!IsRed(At(d0, x0 - 1, 48)), "2: maskDilatePx = 0 は縁の外 1 px にも効かない");

    // 7 / 8: ジッタ無しでは、A を前から隠す B の見えている画素へ効果が 1 つも漏れない (縁も、膨張も)
    const std::vector<uint8_t> occluder = RenderOccluderOnly(s, 0);
    const int occluderCount = CountRed(occluder);
    const int leak0 = CountRedBoth(d0, occluder);
    const int leak2 = CountRedBoth(d2, occluder);
    MYE_LOG_INFO("    B の画素 = %d、A の効果が B へ漏れた数: dilate 0 = %d / 2 = %d", occluderCount, leak0, leak2);
    Check(occluderCount > 50, "7: 前提: B の見えている画素がまとまってある");
    Check(leak0 == 0, "7: ジッタ無し: A の効果は B の画素に 1 つも漏れない (A に接する縁も含む)");
    Check(leak2 == 0, "8: maskDilatePx = 2 でも手前の B の上には広がらない");
    Check(x2 == x0 - 2, "8: 縁の外の背景には 2 px 広がる");
}

// 受け入れ 3: スキンメッシュ
void RunSkinScenario(const char* label, GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources,
                     IRenderPath& path, Rig& rig, const std::filesystem::path& dir, GuidTable& guids,
                     uint64_t& guidCounter, const Materials& mats)
{
    MYE_LOG_INFO("-- RenderSystem (%s): スキンメッシュのマスク --", label);
    (void)device;
    // メッシュ: x ∈ [-0.25, 0.25]、z ∈ [0, 2]。z ∈ [0,1] は骨 0、z ∈ [1,2] は骨 1 (SurfaceOverrideSelfTest と同じ形)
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
    const AssetID barMesh = resources.meshes.Register(std::string("gm_skin_bar_") + label, vertices, indices);
    SkinnedModel model;
    model.joints.resize(2);
    XMStoreFloat4x4(&model.joints[1].inverseBind,
                    XMMatrixTranslation(0.0f, 0.0f, -1.0f) * XMMatrixRotationY(XMConvertToRadians(90.0f))
                        * XMMatrixTranslation(0.0f, 0.0f, 1.0f));
    const AssetID modelId = resources.skinnedModels.Register(std::string("gm_skin_model_") + label, std::move(model));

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
    w.AddComponent<CameraPostFxComponent>(camera);
    w.ApplyStructuralChanges();
    const XMMATRIX view =
        XMMatrixLookAtLH(XMVectorSet(0, 8, 0, 1), XMVectorSet(0, 0, 0, 1), XMVectorSet(0, 0, 1, 0));
    setWorld(camera, XMMatrixInverse(nullptr, view));
    w.GetComponent<CameraComponent>(camera)->farZ = 100.0f;
    w.GetComponent<CameraPostFxComponent>(camera)->fxaaOn = false;
    setWorld(sun, XMMatrixRotationX(XMConvertToRadians(60.0f)));
    w.GetComponent<LightComponent>(sun)->ambient = { 0.1f, 0.1f, 0.1f };
    setWorld(plane, XMMatrixScaling(10.0f, 1.0f, 10.0f));
    w.GetComponent<MeshRendererComponent>(plane)->mesh = resources.meshes.Plane();
    w.GetComponent<MeshRendererComponent>(plane)->material = mats.gray;
    setWorld(skinned, XMMatrixTranslation(2.0f, 1.0f, -3.0f));
    w.GetComponent<MeshRendererComponent>(skinned)->mesh = barMesh;
    w.GetComponent<MeshRendererComponent>(skinned)->material = mats.blue;
    w.GetComponent<SkinnedMeshComponent>(skinned)->model = modelId;
    w.GetComponent<SkinnedMeshComponent>(skinned)->clip = -1; // バインドポーズ (= 上の曲げ)
    w.GetComponent<SkinnedMeshComponent>(skinned)->playing = false;
    w.ApplyStructuralChanges();

    RenderSystem rs;
    rs.enablePostFx = true;
    rs.enableShadows = false;
    rs.enableLocalShadows = false;
    rs.enableSsao = false;
    rs.enableOcclusionCulling = false;

    auto useFxStack = [&](const std::vector<FxStackEntry>& entries) {
        const uint64_t guid = ++guidCounter;
        const std::filesystem::path file =
            dir / (std::wstring(L"groupmask_skin_") + std::to_wstring(guid) + L".fxstack.json");
        FxStackAsset asset;
        asset.passes = entries;
        Check(SaveFxStack(file.wstring(), asset), "fxstack を書き出せる (スキン)");
        guids.entries.push_back({ guid, file.wstring() });
        w.GetComponent<CameraPostFxComponent>(camera)->fxStack = AssetID{ guid };
    };
    auto render = [&]() { return rig.Render(rs, w, path, shaders, resources); };

    // 1 ユニット ≒ 11.9 px (y=1 の面)。曲げた先 (2.5, 1, -2)、バインドポーズで上半分があった位置 (2, 1, -1.5)、動かない下半分 (2, 1, -2.5)
    constexpr int kTipX = 78, kTipY = 72;
    constexpr int kBindX = 72, kBindY = 66;
    constexpr int kLowerX = 72, kLowerY = 78;

    const std::vector<uint8_t> base = render();
    w.AddComponent<RenderGroupComponent>(skinned)->mask = RenderGroups::BitOf(1);
    w.ApplyStructuralChanges();
    useFxStack({ MaskScenario::RedPost("r", 1, 0) });
    const uint64_t runs0 = rs.GroupMaskPassRuns();
    const std::vector<uint8_t> img = render();
    LogPixel("skin tip", At(img, kTipX, kTipY));
    LogPixel("skin bind", At(img, kBindX, kBindY));
    LogPixel("skin lower", At(img, kLowerX, kLowerY));
    Check(rs.GroupMaskPassRuns() == runs0 + 1 && rs.LastGroupMaskDrawCount() == 1 && rs.LastGroupMaskSkinnedDrawCount() == 1,
          "3: スキンメッシュがマスクに入る (マスクパス 1 回・描いた物 1 つ = スキン)");
    Check(IsRed(At(img, kTipX, kTipY)) && IsRed(At(img, kLowerX, kLowerY)),
          "3: スキンの曲げた先と動かない下半分の画素が赤になる");
    Check(!IsRed(At(img, kBindX, kBindY)), "3: バインドポーズの位置は赤くならない (スキン後の形でマスクが描かれる)");
    Check(NonRedEqualsBase(img, base), "3: 赤でない画素は元の絵と一致する");
}

// 受け入れ 4: TAA (Deferred)。マスクは非ジッタの VP で描くので、ジッタが毎フレーム変わっても縁が動かない
void RunTaaScenario(GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources, IRenderPath& path,
                    Rig& rig, const std::filesystem::path& dir, GuidTable& guids, uint64_t& guidCounter,
                    const Materials& mats)
{
    MYE_LOG_INFO("-- RenderSystem (Deferred): TAA 有効でマスクの縁が揺れない --");
    MaskScenario s(device, shaders, resources, path, rig, dir, guids, guidCounter, mats, "Deferred / TAA", false);
    // B はマスクの縁の判定に混ぜない (遮蔽物の縁は主描画の深度 = ジッタ付きに従う。下の申し送りを参照)
    s.SetWorld(s.Ids().cubeB, XMMatrixTranslation(30.0f, 0.5f, 30.0f));
    s.GetWorld().GetComponent<CameraPostFxComponent>(s.Ids().camera)->taaOn = true;
    s.Rs().postFxSettings.taaOn = 1;

    const std::vector<uint8_t> base1 = s.Render();
    const std::vector<uint8_t> base2 = s.Render();
    Check(base1 != base2, "4: 前提: TAA のジッタで 2 フレームの絵が違う (= 主描画の縁は動いている)");
    s.UseFxStack({ MaskScenario::RedPost("r", 1, 0) });
    const std::vector<uint8_t> a = s.Render();
    const std::vector<uint8_t> b = s.Render();
    const std::vector<uint8_t> c = s.Render();
    bool same = true;
    for (int y = 0; y < kImage; ++y) {
        for (int x = 0; x < kImage; ++x) {
            const bool ra = IsRed(At(a, x, y));
            same = same && ra == IsRed(At(b, x, y)) && ra == IsRed(At(c, x, y));
        }
    }
    MYE_LOG_INFO("    赤い画素数: %d / %d / %d", CountRed(a), CountRed(b), CountRed(c));
    Check(CountRed(a) > 20 && same, "4: TAA 有効の 3 フレームで、赤い画素の集合 (マスクの縁) が完全に一致する");

    // 7: TAA ありのしみ出し。B を元の位置へ戻し、A の効果が B の画素へ漏れる数を測る。
    // ジッタ列は 8 フレーム周期なので、A の描画の 8 フレーム後 (途中 7 回は捨てる)の B だけの描画が同じジッタになる。
    // 漏れる画素は B の縁の 1 画素以内 (3x3 近傍の最大) に限られる
    s.SetWorld(s.Ids().cubeB, XMMatrixScaling(1.0f, 3.0f, 1.0f) * XMMatrixTranslation(-0.6f, 1.5f, 0.0f));
    s.UseFxStack({ MaskScenario::RedPost("r", 1, 0) });
    const std::vector<uint8_t> aWithB = s.Render();
    const std::vector<uint8_t> occluder = RenderOccluderOnly(s, 7);
    int leak = 0;
    int leakInside = 0; // B の縁から 2 画素以上内側へ漏れた数 (0 であること)
    for (int y = 1; y < kImage - 1; ++y) {
        for (int x = 1; x < kImage - 1; ++x) {
            if (!IsRed(At(aWithB, x, y)) || !IsRed(At(occluder, x, y))) {
                continue;
            }
            ++leak;
            bool nearEdge = false;
            for (int dy = -1; dy <= 1 && !nearEdge; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    nearEdge = nearEdge || !IsRed(At(occluder, x + dx, y + dy));
                }
            }
            leakInside += nearEdge ? 0 : 1;
        }
    }
    MYE_LOG_INFO("    TAA: A の効果が B の画素へ漏れた数 = %d (うち縁から 2 px 以上内側 = %d)", leak, leakInside);
    Check(leakInside == 0, "7: TAA ありのしみ出しは B の縁の 1 画素以内");
}

} // namespace

bool RunGroupMaskSelfTest()
{
    MYE_LOG_INFO("==== M109 group mask self test (sub-03) ====");
    g_fails = 0;
    RegisterBuiltinComponents();
    TestDepthMath();
    TestRunnerDesc();
    TestEffectiveMaskCost();
    if (g_fails != 0) {
        MYE_LOG_ERROR("==== M109 group mask self test: %d FAILURE(S) ====", g_fails);
        return false;
    }
    MYE_LOG_INFO("==== M109 group mask self test: ALL PASS ====");
    return true;
}

bool RunGroupMaskRenderSelfTest()
{
    MYE_LOG_INFO("==== M109 group mask render self test (sub-03) ====");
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
    const fs::path dir = fs::temp_directory_path(ec) / L"mye_group_mask_selftest";
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    // 試験用ポスト: 全画面を赤にする
    WriteText(dir / L"GroupRed.post.hlsl", R"HLSL(
#include "ProjectPostCommon.hlsli"
float4 PSMain(ProjectPostVSOut i) : SV_Target
{
    return float4(1.0f, 0.0f, 0.0f, 1.0f);
}
)HLSL");

    ShaderManager shaders;
    Check(shaders.Init(device, { dir.wstring(), engineShaderDir }), "shader manager init");
    RenderResources resources;
    resources.Init(device);
    ForwardPath forwardPath;
    DeferredPath deferredPath;
    Check(forwardPath.Init(device, shaders) && deferredPath.Init(device, shaders), "Forward / DeferredPath::Init");

    auto makeMaterial = [&](const char* name, XMFLOAT4 color) {
        Material m;
        m.shader = AssetID{ HashStr("forward_lit") };
        m.texture = resources.textures.White();
        m.baseColor = color;
        return resources.materials.Register(name, m);
    };
    Materials mats;
    mats.gray = makeMaterial("gm_gray", { 0.5f, 0.5f, 0.5f, 1.0f });
    mats.blue = makeMaterial("gm_blue", { 0.2f, 0.3f, 0.8f, 1.0f });
    mats.green = makeMaterial("gm_green", { 0.2f, 0.7f, 0.2f, 1.0f });

    Rig rig;
    Check(rig.Init(device), "描画先 (RTV / DSV / SRV) を作成できる");
    GuidTable guids;
    assetguid::Install(&ResolveTestGuid, &guids);
    uint64_t guidCounter = 0xE000;

    struct PathCase {
        const char* label;
        IRenderPath* path;
    };
    const PathCase cases[] = { { "Forward", &forwardPath }, { "Deferred", &deferredPath } };
    for (const PathCase& pc : cases) {
        for (const bool ortho : { false, true }) {
            MaskScenario s(device, shaders, resources, *pc.path, rig, dir, guids, guidCounter, mats, pc.label, ortho);
            RunVisibilityScenarios(s);
        }
        RunSkinScenario(pc.label, device, shaders, resources, *pc.path, rig, dir, guids, guidCounter, mats);
    }
    RunTaaScenario(device, shaders, resources, deferredPath, rig, dir, guids, guidCounter, mats);

    assetguid::Install(nullptr, nullptr);
    forwardPath.Shutdown();
    deferredPath.Shutdown();
    device.Shutdown();
    fs::remove_all(dir, ec);

    if (g_fails != 0) {
        MYE_LOG_ERROR("==== M109 group mask render self test: %d FAILURE(S) ====", g_fails);
        return false;
    }
    MYE_LOG_INFO("==== M109 group mask render self test: ALL PASS ====");
    return true;
}

} // namespace mye
