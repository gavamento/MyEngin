//====================================================================================
//                          SurfaceSkinSelfTest.cpp
//  MyEngin/ 秋田蓮音                                                     12/07/2026
//                                          M109 sub-10: スキンメッシュのサーフェスの回帰テスト実装
//====================================================================================
#include "Engine/Renderer/Shader/SurfaceSkinSelfTest.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <DirectXMath.h>
#include <d3d11.h>
#include <wrl/client.h>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Device/RenderTexture.h"
#include "Engine/Renderer/Passes/ShadowPass.h"
#include "Engine/Renderer/Pipeline/DeferredPath.h"
#include "Engine/Renderer/Pipeline/ForwardPath.h"
#include "Engine/Renderer/Shader/ShaderManager.h"

using namespace DirectX;
using Microsoft::WRL::ComPtr;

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

void WriteFile(const std::filesystem::path& path, const std::string& content)
{
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << content;
}

float HalfToFloat(uint16_t h)
{
    const uint32_t sign = static_cast<uint32_t>(h & 0x8000u) << 16;
    uint32_t exponent = (h & 0x7C00u) >> 10;
    uint32_t mantissa = (h & 0x03FFu);
    uint32_t bits;
    if (exponent == 0) {
        if (mantissa == 0) {
            bits = sign;
        } else {
            exponent = 1;
            while ((mantissa & 0x0400u) == 0) {
                mantissa <<= 1;
                --exponent;
            }
            mantissa &= 0x03FFu;
            bits = sign | ((exponent + 112) << 23) | (mantissa << 13);
        }
    } else if (exponent == 0x1F) {
        bits = sign | 0x7F800000u | (mantissa << 13);
    } else {
        bits = sign | ((exponent + 112) << 23) | (mantissa << 13);
    }
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

// 固定色 (0.9, 0.2, 0.1) を返すだけの最小サーフェス。VSIn は POSITION のみ (骨は書かない)
const char* kFlatSurface = R"HLSL(
#include "MyEngineSurface.hlsli"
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
    return float4(0.9f, 0.2f, 0.1f, 1.0f);
}
)HLSL";

// 上と同じだが、ローカルの +Z へ 1 ずらす。影の深度が「サーフェスの影エントリを通った」証拠になる
// (既存のスキン深度シェーダ shadow_depth_skinned は VSMain を呼ばないのでずれない)
const char* kShiftSurface = R"HLSL(
#include "MyEngineSurface.hlsli"
struct VSIn { float3 pos : POSITION; };
struct VSOut { float4 pos : SV_Position; };
VSOut VSMain(VSIn v)
{
    VSOut o;
    const float3 p = v.pos + float3(0.0f, 0.0f, 1.0f);
    o.pos = mul(mul(float4(p, 1.0f), gWorld), gViewProj);
    return o;
}
float4 PSMain(VSOut i) : SV_Target
{
    return float4(0.9f, 0.2f, 0.1f, 1.0f);
}
)HLSL";

// 作者が VSIn に BLENDINDICES を書いた (エンジン予約の違反)
const char* kBlendInVsInSurface = R"HLSL(
#include "MyEngineSurface.hlsli"
struct VSIn { float3 pos : POSITION; uint4 bones : BLENDINDICES; };
struct VSOut { float4 pos : SV_Position; };
VSOut VSMain(VSIn v)
{
    VSOut o;
    o.pos = mul(mul(float4(v.pos, 1.0f), gWorld), gViewProj);
    return o;
}
float4 PSMain(VSOut i) : SV_Target
{
    return float4(1.0f, 1.0f, 1.0f, 1.0f);
}
)HLSL";

// ---- フィクスチャ: 骨 2 本のバー ----
// ローカルで x ∈ [-0.25, 0.25]、y ∈ [0, 2] の縦棒。y ∈ [0,1] は骨 0 (動かない)、y ∈ [1,2] は骨 1。
// 骨 1 は (0,1,0) を支点に Z 軸まわりへ -90 度 (時計回り) 曲げる = 上半分が +X 側へ倒れる。
// 骨に結ばれない独立の矩形 (重み 0) を x ∈ [1.5, 2] に置く (重み 0 は単位行列の逃げ)
constexpr int kImage = 96;
constexpr float kPivotY = 1.0f;

AssetID RegisterBarMesh(RenderResources& resources, const char* name)
{
    auto vertex = [](float x, float y, uint8_t bone, float weight) {
        MeshVertex v;
        v.position = { x, y, 0.0f };
        v.normal = { 0.0f, 0.0f, -1.0f };
        v.uv = { 0.0f, 0.0f };
        v.boneIndices[0] = bone;
        v.boneWeights = { weight, 0.0f, 0.0f, 0.0f };
        return v;
    };
    const std::vector<MeshVertex> vertices = {
        vertex(-0.25f, 0.0f, 0, 1.0f), vertex(0.25f, 0.0f, 0, 1.0f),
        vertex(-0.25f, 1.0f, 0, 1.0f), vertex(0.25f, 1.0f, 0, 1.0f), // 下半分 (骨 0)
        vertex(-0.25f, 1.0f, 1, 1.0f), vertex(0.25f, 1.0f, 1, 1.0f),
        vertex(-0.25f, 2.0f, 1, 1.0f), vertex(0.25f, 2.0f, 1, 1.0f), // 上半分 (骨 1)
        vertex(1.5f, 0.0f, 0, 0.0f),   vertex(2.0f, 0.0f, 0, 0.0f),
        vertex(1.5f, 1.0f, 0, 0.0f),   vertex(2.0f, 1.0f, 0, 0.0f),  // 重み 0 の矩形
    };
    const std::vector<uint32_t> indices = { 0, 2, 1, 1, 2, 3, 4, 6, 5, 5, 6, 7, 8, 10, 9, 9, 10, 11 };
    return resources.meshes.Register(name, vertices, indices);
}

// 骨 0 = 単位、骨 1 = 支点まわりに -90 度。パレットはシェーダへ直接渡せる転置済み (RenderItem::bones の契約)
std::array<XMFLOAT4X4, 2> MakeBentPalette()
{
    std::array<XMFLOAT4X4, 2> palette;
    XMStoreFloat4x4(&palette[0], XMMatrixIdentity());
    const XMMATRIX bend = XMMatrixTranslation(0.0f, -kPivotY, 0.0f)
        * XMMatrixRotationZ(XMConvertToRadians(-90.0f)) * XMMatrixTranslation(0.0f, kPivotY, 0.0f);
    XMStoreFloat4x4(&palette[1], XMMatrixTranspose(bend));
    return palette;
}

// 骨に結ぶ前のバー (棒の下端がワールド y=-1、支点がワールド原点、カメラの正面 z=5)
XMMATRIX BarWorld(float offsetX = 0.0f)
{
    return XMMatrixTranslation(offsetX, -kPivotY, 5.0f);
}

// +Z を向く正射影カメラ。1 ユニット = 16 px (中心 (48,48) がワールド原点)
void MakeView(RenderView& view, ID3D11RenderTargetView* rtv, ID3D11DepthStencilView* dsv)
{
    XMStoreFloat4x4(&view.view,
                    XMMatrixLookAtLH(XMVectorSet(0, 0, 0, 1), XMVectorSet(0, 0, 1, 1), XMVectorSet(0, 1, 0, 0)));
    XMStoreFloat4x4(&view.proj, XMMatrixOrthographicLH(6.0f, 6.0f, 0.1f, 100.0f));
    XMStoreFloat4x4(&view.projNoJitter, XMLoadFloat4x4(&view.proj));
    view.width = kImage;
    view.height = kImage;
    view.rtv = rtv;
    view.dsv = dsv;
    view.instancingEnabled = 0;
    XMStoreFloat4x4(&view.prevViewProj,
                    XMMatrixMultiply(XMLoadFloat4x4(&view.view), XMLoadFloat4x4(&view.projNoJitter)));
    view.prevViewProjValid = 1;
    view.viewFrameIndex = 30;
}

// ワールド座標 → 画素 (上のカメラ)
int PixelX(float worldX) { return static_cast<int>(std::lround(48.0f + worldX * 16.0f)); }
int PixelY(float worldY) { return static_cast<int>(std::lround(48.0f - worldY * 16.0f)); }

struct Pixel {
    int r, g, b;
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

// 固定色サーフェスの出力 (0.9, 0.2, 0.1) を 8 bit にしたもの
bool IsProbeColor(const Pixel& p)
{
    return Near(p, 230, 51, 26);
}

void LogPixel(const char* label, const Pixel& p)
{
    MYE_LOG_INFO("    %s = (%d,%d,%d)", label, p.r, p.g, p.b);
}

struct Fixture {
    std::filesystem::path dir;
    ShaderManager shaders;
    RenderResources resources;
    AssetID bar;
    AssetID flatMat;    // FlatProbe.surface (両面)
    AssetID shiftMat;   // ShiftProbe.surface (両面)
    AssetID missingMat; // 存在しないシェーダ = surface_error (マゼンタ)
    std::array<XMFLOAT4X4, 2> palette;
};

bool InitFixture(Fixture& fx, GraphicsDevice& device, const std::wstring& engineShaderDir, const wchar_t* dirName)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    fx.dir = fs::temp_directory_path(ec) / dirName;
    fs::remove_all(fx.dir, ec);
    fs::create_directories(fx.dir, ec);
    WriteFile(fx.dir / L"FlatProbe.surface.hlsl", kFlatSurface);
    WriteFile(fx.dir / L"ShiftProbe.surface.hlsl", kShiftSurface);
    WriteFile(fx.dir / L"Flat.mat.json", "{\"shader\":\"FlatProbe.surface\",\"doubleSided\":true}");
    WriteFile(fx.dir / L"Shift.mat.json", "{\"shader\":\"ShiftProbe.surface\",\"doubleSided\":true}");
    WriteFile(fx.dir / L"Missing.mat.json", "{\"shader\":\"NoSuchSkinProbe.surface\",\"doubleSided\":true}");
    bool ok = fx.shaders.Init(device, { fx.dir.wstring(), engineShaderDir });
    fx.resources.Init(device);
    fx.flatMat = fx.resources.materials.LoadFromFile((fx.dir / L"Flat.mat.json").wstring(), fx.resources.textures,
                                                     fx.dir.wstring());
    fx.shiftMat = fx.resources.materials.LoadFromFile((fx.dir / L"Shift.mat.json").wstring(), fx.resources.textures,
                                                      fx.dir.wstring());
    fx.missingMat = fx.resources.materials.LoadFromFile((fx.dir / L"Missing.mat.json").wstring(),
                                                        fx.resources.textures, fx.dir.wstring());
    fx.bar = RegisterBarMesh(fx.resources, "skin_selftest_bar");
    fx.palette = MakeBentPalette();
    ok = ok && !fx.flatMat.IsNull() && !fx.shiftMat.IsNull() && !fx.missingMat.IsNull() && !fx.bar.IsNull();
    return ok;
}

RenderItem MakeBarItem(const Fixture& fx, AssetID material, float offsetX = 0.0f)
{
    RenderItem item;
    item.mesh = fx.bar;
    item.material = material;
    XMStoreFloat4x4(&item.world, BarWorld(offsetX));
    item.prevWorld = item.world;
    item.bones = fx.palette.data();
    item.boneCount = static_cast<int32_t>(fx.palette.size());
    return item;
}

// 骨が付いていない (非スキン) アイテム。Quad は +Z を向く 1x1 の板
RenderItem MakeStaticItem(Fixture& fx, AssetID material, float x, float y)
{
    RenderItem item;
    item.mesh = fx.resources.meshes.Quad();
    item.material = material;
    XMStoreFloat4x4(&item.world, XMMatrixTranslation(x, y, 5.0f));
    item.prevWorld = item.world;
    return item;
}

void ClearTarget(GraphicsDevice& device, RenderTexture& rt)
{
    const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    device.Context()->ClearRenderTargetView(rt.RTV(), black);
    device.Context()->ClearDepthStencilView(rt.DSV(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
}

// 曲げた絵の期待: 曲げた先 (上半分の先端)、動かない下半分、重み 0 の矩形が固定色で、
// バインドポーズで上半分があった位置は何も描かれない
void CheckBentPicture(const char* label, const std::vector<uint8_t>& img)
{
    const Pixel tip = At(img, PixelX(0.75f), PixelY(0.0f));        // 曲げた先
    const Pixel bindSpot = At(img, PixelX(0.0f), PixelY(0.75f));   // バインドポーズで上半分があった位置
    const Pixel lower = At(img, PixelX(0.0f), PixelY(-0.75f));     // 動かない下半分
    const Pixel rigid = At(img, PixelX(1.75f), PixelY(-0.5f));     // 重み 0 の矩形
    LogPixel("tip", tip);
    LogPixel("bindSpot", bindSpot);
    LogPixel("lower", lower);
    LogPixel("rigid", rigid);
    const std::string head = label;
    Check(IsProbeColor(tip), (head + ": 曲げた先の画素がサーフェスの色 (スキン後の位置で描かれる)").c_str());
    Check(!IsProbeColor(bindSpot), (head + ": バインドポーズの位置には描かれない").c_str());
    Check(IsProbeColor(lower), (head + ": 動かない骨 0 の側はそのまま描かれる").c_str());
    Check(IsProbeColor(rigid), (head + ": 重み 0 の頂点は単位行列の逃げで元の位置に描かれる").c_str());
}

// 「surface material on skinned mesh is not supported yet」の WARN が出ていないこと
int CountSkinWarn(uint64_t cursor)
{
    int hits = 0;
    LogEntry entries[128];
    size_t got = 0;
    while ((got = logging::ReadSince(cursor, entries, 128)) > 0) {
        for (size_t i = 0; i < got; ++i) {
            if (std::strstr(entries[i].message, "not supported yet") != nullptr) {
                ++hits;
            }
        }
    }
    return hits;
}

// ---- 受け入れ 1・5・7: 見本のコンパイル・規約の一行・遅延 ----
void TestEntriesCompileAndLazy(GraphicsDevice& device, const std::wstring& engineShaderDir)
{
    MYE_LOG_INFO("-- スキン版エントリ: 見本のコンパイル / 規約違反の文言 / 遅延 --");
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / L"mye_surface_skin_compile_selftest";
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    WriteFile(dir / L"BlendProbe.surface.hlsl", kBlendInVsInSurface);
    WriteFile(dir / L"FlatProbe.surface.hlsl", kFlatSurface);

    ShaderManager shaders;
    Check(shaders.Init(device, { dir.wstring(), engineShaderDir }), "shader manager init (compile)");

    for (const char* name : { "ToonFlat.surface", "WaterGerstner.surface", "surface_error" }) {
        const AssetID id = shaders.LoadSurface(name);
        const SurfaceProgram* prog = shaders.GetSurface(id);
        Check(prog != nullptr && prog->valid, (std::string(name) + ": 静的エントリがコンパイルできる").c_str());
        if (!prog || !prog->valid) {
            continue;
        }
        Check(prog->skin.state == SurfaceSkinEntries::State::NotBuilt,
              (std::string(name) + ": スキンメッシュで使うまでスキン版は作らない (遅延)").c_str());
        const SurfaceSkinEntries* skin = shaders.GetSurfaceSkin(id);
        Check(skin != nullptr && skin->colorVS && skin->shadowVS && skin->velocityVS
                  && skin->colorInputLayout && skin->shadowInputLayout && skin->velocityInputLayout,
              (std::string(name) + ": スキン版の色・影・速度が作者のファイルを変えずにコンパイルできる").c_str());
        if (skin != nullptr) {
            Check(skin->colorVSReflect.resources.contains("MyEngineBones")
                      && skin->velocityVSReflect.resources.contains("MyEngineBones")
                      && skin->shadowVSReflect.resources.contains("MyEngineBones"),
                  (std::string(name) + ": 3 本とも予約 CB MyEngineBones を名前で引ける").c_str());
        }
        if (name == std::string("ToonFlat.surface")) {
            // 静的な色 VS はボーンパレットを持たない (静的な絵はスキン版の影響を受けない)
            Check(!prog->colorVSReflect.resources.contains("MyEngineBones"),
                  "ToonFlat: 静的な色 VS にボーンパレットは入らない");
        }
    }

    // 規約違反: 作者の VSIn に BLENDINDICES を書くとエラーの文頭に規約の一行
    {
        const AssetID id = shaders.LoadSurface("BlendProbe.surface");
        const SurfaceProgram* prog = shaders.GetSurface(id);
        Check(prog != nullptr && !prog->valid, "VSIn に BLENDINDICES を書いたシェーダは失敗する");
        const std::string expected = "サーフェス規約: BLENDINDICES / BLENDWEIGHT はエンジン予約";
        Check(prog != nullptr && prog->errorMessage.rfind(expected, 0) == 0,
              "エラー文の文頭が「サーフェス規約: BLENDINDICES / BLENDWEIGHT はエンジン予約」");
        if (prog != nullptr) {
            MYE_LOG_INFO("    errorMessage = %s", prog->errorMessage.c_str());
        }
        Check(shaders.GetSurfaceSkin(id) == nullptr, "失敗したプログラムにスキン版は作らない");
    }

    // 静的メッシュだけのプログラムはスキン版を作らない
    {
        const AssetID id = shaders.LoadSurface("FlatProbe.surface");
        Check(shaders.GetSurface(id) != nullptr && shaders.GetSurface(id)->valid, "FlatProbe がコンパイルできる");
        Check(shaders.GetSurface(id)->skin.state == SurfaceSkinEntries::State::NotBuilt,
              "静的メッシュ用にだけ読み込んだプログラムはスキン版を作らない");
    }
    fs::remove_all(dir, ec);
}

// ---- 受け入れ 2・5・7: Forward / Deferred の色 ----
template <typename Path>
void TestColor(const char* label, GraphicsDevice& device, const std::wstring& engineShaderDir)
{
    MYE_LOG_INFO("-- %s: スキン + サーフェスの色 --", label);
    Fixture fx;
    Check(InitFixture(fx, device, engineShaderDir, L"mye_surface_skin_color_selftest"), "フィクスチャ作成");
    Path path;
    Check(path.Init(device, fx.shaders), "Path::Init");
    RenderTexture rt;
    Check(rt.Create(device, kImage, kImage), "描画先を作成できる");

    RenderView view;
    MakeView(view, rt.RTV(), rt.DSV());
    SceneLightData lights;
    lights.ambient = { 0.0f, 0.0f, 0.0f };
    lights.count = 0;

    const AssetID flatProgram = fx.shaders.LoadSurface("FlatProbe.surface");
    const uint64_t warnCursor = logging::TotalWritten();

    // 静的アイテムだけ: スキン版は作られない (受け入れ 7)
    {
        RenderQueue queue;
        queue.opaque = { MakeStaticItem(fx, fx.flatMat, -2.0f, 0.0f) };
        ClearTarget(device, rt);
        path.Render(device, view, queue, lights, fx.resources, fx.shaders);
        Check(fx.shaders.GetSurface(flatProgram)->skin.state == SurfaceSkinEntries::State::NotBuilt,
              "スキンのサーフェスが無いシーンではスキン版を作らない");
    }

    // 不透明のスキン + サーフェス
    {
        RenderQueue queue;
        queue.opaque = { MakeBarItem(fx, fx.flatMat) };
        ClearTarget(device, rt);
        path.Render(device, view, queue, lights, fx.resources, fx.shaders);
        std::vector<uint8_t> img;
        rt.ReadbackRgba8(device, img);
        CheckBentPicture((std::string(label) + " 不透明").c_str(), img);
        Check(fx.shaders.GetSurface(flatProgram)->skin.state == SurfaceSkinEntries::State::Ready,
              "スキンメッシュで使った時点でスキン版が作られる");
    }
    // 透明のスキン + サーフェス (色エントリだけで描く段)
    {
        RenderQueue queue;
        queue.transparent = { MakeBarItem(fx, fx.flatMat) };
        ClearTarget(device, rt);
        path.Render(device, view, queue, lights, fx.resources, fx.shaders);
        std::vector<uint8_t> img;
        rt.ReadbackRgba8(device, img);
        CheckBentPicture((std::string(label) + " 透明列").c_str(), img);
    }
    // 静的アイテムとスキンの混在 (VS・入力レイアウトの張り替え)。静的側の絵が壊れない
    {
        RenderQueue queue;
        queue.opaque = { MakeStaticItem(fx, fx.flatMat, -2.0f, 0.0f), MakeBarItem(fx, fx.flatMat),
                         MakeStaticItem(fx, fx.flatMat, 2.0f, 2.0f) };
        ClearTarget(device, rt);
        path.Render(device, view, queue, lights, fx.resources, fx.shaders);
        std::vector<uint8_t> img;
        rt.ReadbackRgba8(device, img);
        CheckBentPicture((std::string(label) + " 静的と混在").c_str(), img);
        Check(IsProbeColor(At(img, PixelX(-2.0f), PixelY(0.0f))) && IsProbeColor(At(img, PixelX(2.0f), PixelY(2.0f))),
              (std::string(label) + ": 混在でも静的アイテムは通常どおり描かれる").c_str());
    }
    // スキン版が作れない / シェーダ無し = surface_error (マゼンタ) のスキン版で描く
    {
        RenderQueue queue;
        queue.opaque = { MakeBarItem(fx, fx.missingMat) };
        ClearTarget(device, rt);
        path.Render(device, view, queue, lights, fx.resources, fx.shaders);
        std::vector<uint8_t> img;
        rt.ReadbackRgba8(device, img);
        const Pixel tip = At(img, PixelX(0.75f), PixelY(0.0f));
        LogPixel("missing tip", tip);
        Check(Near(tip, 255, 0, 255), (std::string(label) + ": シェーダが無いスキンはマゼンタ (曲げた先)").c_str());
    }
    Check(CountSkinWarn(warnCursor) == 0, (std::string(label) + ": 「not supported yet」の WARN は出ない").c_str());

    path.Shutdown();
    std::error_code ec;
    std::filesystem::remove_all(fx.dir, ec);
}

// ---- 受け入れ 4: Deferred の速度 ----
void TestDeferredVelocity(GraphicsDevice& device, const std::wstring& engineShaderDir)
{
    MYE_LOG_INFO("-- Deferred: スキン + サーフェスの速度 RT --");
    Fixture fx;
    Check(InitFixture(fx, device, engineShaderDir, L"mye_surface_skin_velocity_selftest"), "フィクスチャ作成");
    DeferredPath dp;
    Check(dp.Init(device, fx.shaders), "DeferredPath::Init");
    RenderTexture rt;
    Check(rt.Create(device, kImage, kImage), "描画先を作成できる");
    RenderView view;
    MakeView(view, rt.RTV(), rt.DSV());
    SceneLightData lights;
    lights.ambient = { 0.0f, 0.0f, 0.0f };
    lights.count = 0;

    ID3D11Device* dev = device.Device();
    ID3D11DeviceContext* dc = device.Context();
    auto readVelocity = [&](int px, int py) -> std::array<float, 2> {
        std::array<float, 2> out = { 0.0f, 0.0f };
        ID3D11ShaderResourceView* srv = dp.VelocitySRV();
        if (!srv) {
            return out;
        }
        ComPtr<ID3D11Resource> res;
        srv->GetResource(res.GetAddressOf());
        ComPtr<ID3D11Texture2D> tex;
        if (FAILED(res.As(&tex))) {
            return out;
        }
        D3D11_TEXTURE2D_DESC td = {};
        tex->GetDesc(&td);
        td.Usage = D3D11_USAGE_STAGING;
        td.BindFlags = 0;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED(dev->CreateTexture2D(&td, nullptr, staging.GetAddressOf()))) {
            return out;
        }
        dc->CopyResource(staging.Get(), tex.Get());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED(dc->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
            const uint8_t* row = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(py) * mapped.RowPitch;
            uint16_t rh, gh;
            std::memcpy(&rh, row + static_cast<size_t>(px) * 4, 2);
            std::memcpy(&gh, row + static_cast<size_t>(px) * 4 + 2, 2);
            out = { HalfToFloat(rh), HalfToFloat(gh) };
            dc->Unmap(staging.Get(), 0);
        }
        return out;
    };

    // 前フレームのワールド行列が違う (物が動いた) → 速度は 0 でない。同じなら厳密に 0
    RenderItem moved = MakeBarItem(fx, fx.flatMat);
    XMStoreFloat4x4(&moved.prevWorld, BarWorld(-0.5f));
    RenderQueue movedQueue;
    movedQueue.opaque = { moved };
    ClearTarget(device, rt);
    dp.Render(device, view, movedQueue, lights, fx.resources, fx.shaders);
    const std::array<float, 2> velMoved = readVelocity(PixelX(0.75f), PixelY(0.0f));
    const float magMoved = std::sqrt(velMoved[0] * velMoved[0] + velMoved[1] * velMoved[1]);
    MYE_LOG_INFO("    velMoved = (%f, %f)", velMoved[0], velMoved[1]);
    Check(magMoved > 0.0005f, "物が動いたスキン + サーフェスのアイテムは速度 RT に 0 でない値が書かれる");

    RenderQueue stillQueue;
    stillQueue.opaque = { MakeBarItem(fx, fx.flatMat) };
    ClearTarget(device, rt);
    dp.Render(device, view, stillQueue, lights, fx.resources, fx.shaders);
    const std::array<float, 2> velStill = readVelocity(PixelX(0.75f), PixelY(0.0f));
    const float magStill = std::sqrt(velStill[0] * velStill[0] + velStill[1] * velStill[1]);
    Check(magStill < 1e-6f, "動いていないスキン + サーフェスは速度が厳密に 0 (前後で同じパレットを使う)");
    std::vector<uint8_t> img;
    rt.ReadbackRgba8(device, img);
    CheckBentPicture("Deferred 速度エントリの色", img);

    dp.Shutdown();
    std::error_code ec;
    std::filesystem::remove_all(fx.dir, ec);
}

// ---- 受け入れ 3: CSM の影 ----
void TestShadow(GraphicsDevice& device, const std::wstring& engineShaderDir)
{
    MYE_LOG_INFO("-- ShadowPass: スキン + サーフェスの CSM 影 --");
    Fixture fx;
    Check(InitFixture(fx, device, engineShaderDir, L"mye_surface_skin_shadow_selftest"), "フィクスチャ作成");
    ShadowPass sp;
    constexpr int kRes = 128;
    Check(sp.Init(device, fx.shaders, kRes), "ShadowPass::Init");

    // 原点から +Z を見る正射影ライト (カメラと同じ向き)。深度は世界の Z だけで決まる
    const XMMATRIX lightView = XMMatrixLookToLH(XMVectorSet(0, 0, 0, 1), XMVectorSet(0, 0, 1, 0), XMVectorSet(0, 1, 0, 0));
    const XMMATRIX lightProj = XMMatrixOrthographicLH(6.0f, 6.0f, 0.1f, 20.0f);
    XMFLOAT4X4 lightViewProj;
    XMStoreFloat4x4(&lightViewProj, XMMatrixMultiply(lightView, lightProj));

    auto readDepths = [&](const RenderQueue& queue, const std::array<std::array<int, 2>, 3>& points) {
        std::array<float, 3> depths = { 1.0f, 1.0f, 1.0f };
        sp.Render(device, fx.shaders, queue, fx.resources, &lightViewProj, 1, 30, true);
        ID3D11ShaderResourceView* srv = sp.SRV();
        if (!srv) {
            return depths;
        }
        ComPtr<ID3D11Resource> res;
        srv->GetResource(res.GetAddressOf());
        ComPtr<ID3D11Texture2D> tex;
        if (FAILED(res.As(&tex))) {
            return depths;
        }
        D3D11_TEXTURE2D_DESC td = {};
        tex->GetDesc(&td);
        td.Format = DXGI_FORMAT_R32_FLOAT; // 深度は TYPELESS。ステージングは R32_FLOAT で読む
        td.Usage = D3D11_USAGE_STAGING;
        td.BindFlags = 0;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED(device.Device()->CreateTexture2D(&td, nullptr, staging.GetAddressOf()))) {
            return depths;
        }
        ID3D11DeviceContext* dc = device.Context();
        dc->CopyResource(staging.Get(), tex.Get());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED(dc->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
            for (size_t k = 0; k < points.size(); ++k) {
                const uint8_t* row = static_cast<const uint8_t*>(mapped.pData)
                    + static_cast<size_t>(points[k][1]) * mapped.RowPitch;
                std::memcpy(&depths[k], row + static_cast<size_t>(points[k][0]) * 4, 4);
            }
            dc->Unmap(staging.Get(), 0);
        }
        return depths;
    };
    // 影マップ上の画素 (1 ユニット = 128/6 px、中心 (64,64))。上下の向きの違いに依らないよう、
    // 縦は中心から ±0.75 の 2 点を両方読む
    auto shadowPixel = [&](float wx, float wy) {
        return std::array<int, 2>{ static_cast<int>(std::lround(64.0f + wx * kRes / 6.0f)),
                                   static_cast<int>(std::lround(64.0f + wy * kRes / 6.0f)) };
    };
    const std::array<std::array<int, 2>, 3> points = { shadowPixel(0.75f, 0.0f), shadowPixel(0.0f, 0.75f),
                                                       shadowPixel(0.0f, -0.75f) };

    // 影エントリ (Shift = +1 ずらす): 先端の深度は z=5 ではなく z=6 のぶん
    RenderQueue shiftQueue;
    shiftQueue.opaque = { MakeBarItem(fx, fx.shiftMat) };
    const std::array<float, 3> shift = readDepths(shiftQueue, points);
    const float depthAt5 = (5.0f - 0.1f) / (20.0f - 0.1f);
    const float depthAt6 = (6.0f - 0.1f) / (20.0f - 0.1f);
    MYE_LOG_INFO("    shift depths tip=%f up=%f down=%f (z=5: %f, z=6: %f)", shift[0], shift[1], shift[2], depthAt5,
                 depthAt6);
    Check(std::fabs(shift[0] - depthAt6) < 0.01f,
          "曲げた先の影の深度が、作者の VSMain のずらし (z+1) を含む = スキン版の影エントリで描かれる");
    const bool upOccupied = shift[1] < 0.9f;
    const bool downOccupied = shift[2] < 0.9f;
    Check(upOccupied != downOccupied,
          "バインドポーズで上半分があった位置は空き、動かない下半分の側だけが埋まる (影がスキン後の形)");

    // 通常のフラット (ずらしなし) は z=5 の深度。同じ位置に同じ形で落ちる
    RenderQueue flatQueue;
    flatQueue.opaque = { MakeBarItem(fx, fx.flatMat) };
    const std::array<float, 3> flat = readDepths(flatQueue, points);
    Check(std::fabs(flat[0] - depthAt5) < 0.01f, "ずらしの無いサーフェスは z=5 の深度で落ちる (比較対象)");

    std::error_code ec;
    std::filesystem::remove_all(fx.dir, ec);
}

} // namespace

bool RunSurfaceSkinSelfTest()
{
    MYE_LOG_INFO("==== M109 surface skin self test (sub-10) ====");
    g_fails = 0;

    GraphicsDevice device;
    if (!device.Init(true)) {
        MYE_LOG_ERROR("  FAIL: WARP device init");
        return false;
    }
    const std::wstring engineShaderDir = FindEngineShaderDir();
    Check(!engineShaderDir.empty(), "engine shader dir found");
    if (engineShaderDir.empty()) {
        return false;
    }

    TestEntriesCompileAndLazy(device, engineShaderDir);
    TestColor<ForwardPath>("Forward", device, engineShaderDir);
    TestColor<DeferredPath>("Deferred", device, engineShaderDir);
    TestDeferredVelocity(device, engineShaderDir);
    TestShadow(device, engineShaderDir);

    MYE_LOG_INFO("==== M109 surface skin self test: %s ====", (g_fails == 0) ? "ALL PASS" : "FAILED");
    return g_fails == 0;
}

} // namespace mye
