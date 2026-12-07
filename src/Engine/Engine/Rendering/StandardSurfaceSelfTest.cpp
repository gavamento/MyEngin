//====================================================================================
//                          StandardSurfaceSelfTest.cpp
//  MyEngin/ 秋田蓮音                                                       12/08/2026
//                                          標準表面シェーダー 9 本 (M109 sub-08) の回帰テストの実装
//====================================================================================
#include "Engine/Engine/Rendering/StandardSurfaceSelfTest.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include <DirectXMath.h>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Ecs/ComponentRegistry.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Core/Util/Hash.h"
#include "Engine/Engine/Rendering/RenderSystem.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Device/RenderTexture.h"
#include "Engine/Renderer/Pipeline/DeferredPath.h"
#include "Engine/Renderer/Pipeline/ForwardPath.h"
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

// 各段階の所要時間を INFO に出す (Debug で遅い段階の切り分け用)
struct StageTimer {
    const char* label;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    explicit StageTimer(const char* l) : label(l) {}
    ~StageTimer()
    {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        MYE_LOG_INFO("  [time] %s: %lld ms", label, static_cast<long long>(ms));
    }
};

constexpr int kImage = 96;
constexpr size_t kImageBytes = static_cast<size_t>(kImage) * kImage * 4;

// 標準表面 9 本と、仕様の表にある主な Properties
struct StandardSurface {
    const char* name;
    std::vector<const char*> properties;
    bool inheritsBase; // _BaseColor / _MainTex を持つ (全体上書きで元マテリアルから引き継ぐ)
};

const std::vector<StandardSurface>& Surfaces()
{
    static const std::vector<StandardSurface> list = {
        { "StdToon.surface", { "_BaseColor", "_MainTex", "_ShadowColor", "_Steps", "_Smooth", "_RimColor", "_RimPower", "_SpecSize" }, true },
        { "StdRim.surface", { "_BaseColor", "_MainTex", "_RimColor", "_RimPower", "_RimIntensity" }, true },
        { "StdDissolve.surface", { "_BaseColor", "_MainTex", "_Amount", "_EdgeColor", "_EdgeWidth", "_NoiseScale" }, true },
        { "StdUvScroll.surface", { "_BaseColor", "_MainTex", "_Speed" }, true },
        { "StdPulse.surface", { "_BaseColor", "_MainTex", "_EmissionColor", "_Frequency", "_MinIntensity", "_MaxIntensity" }, true },
        { "StdWobble.surface", { "_BaseColor", "_MainTex", "_Amplitude", "_Frequency", "_WaveLength" }, true },
        { "StdTriplanar.surface", { "_BaseColor", "_MainTex", "_Tiling", "_Sharpness" }, true },
        { "StdMatcap.surface", { "_BaseColor", "_MainTex", "_MatcapTex", "_UseMatcapTex", "_Intensity" }, true },
        { "StdHologram.surface", { "_Color", "_ScanlineDensity", "_ScanlineSpeed", "_FresnelPower", "_Flicker" }, false },
    };
    return list;
}

using Props = std::unordered_map<std::string, PropValue>;
using Image = std::vector<uint8_t>;
using Color4 = std::array<float, 4>;

// ---------------------------------------------------------------------------
// 描画の土台 (WARP)
// ---------------------------------------------------------------------------
struct SceneSetup {
    AssetID material = {};     // 球の材質 (派生マテリアル)
    bool floor = false;        // 影の受け皿 (forward_lit の床)
    bool topDown = false;      // 真上から見下ろす (影の試験用)
    float sphereY = 0.0f;      // 球の高さ
    float sunIntensity = 1.0f; // 0 = 光なし (環境光も 0 にする)
    XMFLOAT3 sunColor = { 1.0f, 1.0f, 1.0f };
};

struct RenderOptions {
    float clear[3] = { 0.0f, 0.0f, 0.0f };
    bool shadows = true;
};

class Rig {
public:
    bool Init(GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources)
    {
        device_ = &device;
        shaders_ = &shaders;
        resources_ = &resources;
        if (!target_.Create(device, kImage, kImage) || !forward_.Init(device, shaders) || !deferred_.Init(device, shaders)) {
            return false;
        }
        Material gray;
        gray.shader = AssetID{ HashStr("forward_lit") };
        gray.texture = resources.textures.White();
        gray.baseColor = { 0.5f, 0.5f, 0.5f, 1.0f };
        grayBase_ = resources.materials.Register("sss_gray", gray);
        Material green = gray;
        green.baseColor = { 0.1f, 0.9f, 0.1f, 1.0f };
        greenBase_ = resources.materials.Register("sss_green", green);
        return true;
    }

    void Shutdown()
    {
        forward_.Shutdown();
        deferred_.Shutdown();
    }

    IRenderPath& Path(bool deferred) { return deferred ? static_cast<IRenderPath&>(deferred_) : forward_; }

    // 派生マテリアル (全体上書きと同じ経路) を作る。base = 元のマテリアル、key は呼び出しごとに一意
    AssetID Derive(const char* shaderName, const Props& props, bool inheritBase = true, bool forceTransparent = false,
                   bool greenBaseMaterial = false)
    {
        SurfaceOverrideParams params;
        params.shaderName = shaderName;
        params.properties = props;
        params.inheritBase = inheritBase;
        params.forceTransparent = forceTransparent;
        const uint64_t key = HashStr("sss") ^ HashStr(shaderName) ^ (++keyCounter_ * 0x9E3779B97F4A7C15ull);
        return resources_->materials.AcquireDerivedSurface(1, keyCounter_, key, SurfaceOverrideFingerprint(params),
                                                           greenBaseMaterial ? greenBase_ : grayBase_, params);
    }

    AssetID GreenBase() const { return greenBase_; }

    // rs で 1 フレーム描く (viewKey 3 = Game ビュー = 描画通番 viewFrameIndex が進む)。scene は毎回作り直す
    Image Render(RenderSystem& rs, bool deferred, const SceneSetup& setup, const RenderOptions& options = {})
    {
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
        const EntityID sphere = makeEntity("Sphere");
        w.AddComponent<CameraComponent>(camera);
        w.AddComponent<LightComponent>(sun);
        w.AddComponent<MeshRendererComponent>(sphere);
        EntityID floor = {};
        if (setup.floor) {
            floor = makeEntity("Floor");
            w.AddComponent<MeshRendererComponent>(floor);
        }
        w.ApplyStructuralChanges();

        if (setup.topDown) {
            const XMMATRIX view =
                XMMatrixLookAtLH(XMVectorSet(0, 6, 0, 1), XMVectorSet(0, 0, 0, 1), XMVectorSet(0, 0, 1, 0));
            setWorld(camera, XMMatrixInverse(nullptr, view));
            setWorld(sun, XMMatrixRotationX(XMConvertToRadians(60.0f)));
        } else {
            // 正面から見る。光は左上手前から (画面の左上が明るい)
            const XMMATRIX view =
                XMMatrixLookAtLH(XMVectorSet(0, 0, -1.7f, 1), XMVectorSet(0, 0, 0, 1), XMVectorSet(0, 1, 0, 0));
            setWorld(camera, XMMatrixInverse(nullptr, view));
            setWorld(sun, XMMatrixRotationRollPitchYaw(XMConvertToRadians(45.0f), XMConvertToRadians(30.0f), 0.0f));
        }
        w.GetComponent<CameraComponent>(camera)->farZ = 100.0f;
        LightComponent* light = w.GetComponent<LightComponent>(sun);
        light->intensity = setup.sunIntensity;
        light->color = setup.sunColor;
        light->ambient = setup.sunIntensity > 0.0f ? XMFLOAT3{ 0.1f, 0.1f, 0.1f } : XMFLOAT3{ 0.0f, 0.0f, 0.0f };
        setWorld(sphere, XMMatrixTranslation(0.0f, setup.sphereY, 0.0f));
        w.GetComponent<MeshRendererComponent>(sphere)->mesh = resources_->meshes.Sphere();
        w.GetComponent<MeshRendererComponent>(sphere)->material = setup.material;
        if (setup.floor) {
            setWorld(floor, XMMatrixScaling(10.0f, 1.0f, 10.0f));
            w.GetComponent<MeshRendererComponent>(floor)->mesh = resources_->meshes.Plane();
            w.GetComponent<MeshRendererComponent>(floor)->material = grayBase_;
        }
        w.ApplyStructuralChanges();

        rs.enablePostFx = false; // R8G8B8A8 へ直描き (シェーダ出力のまま読める)
        rs.enableShadows = options.shadows;
        rs.enableLocalShadows = false;
        rs.enableSsao = false;
        rs.enableOcclusionCulling = false;

        FrameTarget target;
        target.rtv = target_.RTV();
        target.dsv = target_.DSV();
        target.width = kImage;
        target.height = kImage;
        target.clearColor[0] = options.clear[0];
        target.clearColor[1] = options.clear[1];
        target.clearColor[2] = options.clear[2];
        target.clearColor[3] = 1.0f;
        target.viewKey = 3;
        rs.Render(w, *device_, Path(deferred), *shaders_, *resources_, target, nullptr, nullptr, nullptr);
        Image image;
        target_.ReadbackRgba8(*device_, image);
        return image;
    }

private:
    GraphicsDevice* device_ = nullptr;
    ShaderManager* shaders_ = nullptr;
    RenderResources* resources_ = nullptr;
    RenderTexture target_;
    ForwardPath forward_;
    DeferredPath deferred_;
    AssetID grayBase_ = {};
    AssetID greenBase_ = {};
    uint64_t keyCounter_ = 0;
};

struct Pixel {
    int r, g, b;
};

Pixel At(const Image& image, int x, int y)
{
    const size_t i = (static_cast<size_t>(y) * kImage + x) * 4;
    return { image[i], image[i + 1], image[i + 2] };
}

// 背景でない画素の数 (背景は黒。球と床以外は描かない)
int CountNonBlack(const Image& image)
{
    int n = 0;
    for (size_t i = 0; i + 3 < image.size(); i += 4) {
        if (image[i] != 0 || image[i + 1] != 0 || image[i + 2] != 0) {
            ++n;
        }
    }
    return n;
}

// マゼンタ (surface_error の (1,0,1)) の画素の数
int CountMagenta(const Image& image)
{
    int n = 0;
    for (size_t i = 0; i + 3 < image.size(); i += 4) {
        if (image[i] > 240 && image[i + 1] < 16 && image[i + 2] > 240) {
            ++n;
        }
    }
    return n;
}

// 2 枚で違う画素の数 (どれかのチャネルが tol を超えて違う)
int CountDifferent(const Image& a, const Image& b, int tol = 0)
{
    if (a.size() != b.size()) {
        return -1;
    }
    int n = 0;
    for (size_t i = 0; i + 3 < a.size(); i += 4) {
        if (std::abs(a[i] - b[i]) > tol || std::abs(a[i + 1] - b[i + 1]) > tol || std::abs(a[i + 2] - b[i + 2]) > tol) {
            ++n;
        }
    }
    return n;
}

// 背景 (黒) でない画素の G / (R+G+B) の平均 (色の偏りを読む)
float MeanGreenShare(const Image& image)
{
    double sum = 0.0;
    int n = 0;
    for (size_t i = 0; i + 3 < image.size(); i += 4) {
        const int total = image[i] + image[i + 1] + image[i + 2];
        if (total > 0) {
            sum += static_cast<double>(image[i + 1]) / total;
            ++n;
        }
    }
    return n > 0 ? static_cast<float>(sum / n) : 0.0f;
}

std::string ReadText(const std::filesystem::path& path)
{
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// ---------------------------------------------------------------------------
// 1: 全エントリのコンパイル・Properties・cbuffer の一致・引き継ぎ名
// ---------------------------------------------------------------------------
bool ReflectionHas(const SurfaceEntryReflection& r, const std::string& name)
{
    return r.vars.count(name) != 0 || r.resources.count(name) != 0;
}

void TestCompileAndSchema(ShaderManager& shaders, const std::wstring& engineShaderDir)
{
    MYE_LOG_INFO("-- 標準表面 9 本: コンパイル・Properties --");
    for (const StandardSurface& s : Surfaces()) {
        MYE_LOG_INFO("  [%s]", s.name);
        const AssetID id = shaders.LoadSurface(s.name);
        SurfaceProgram* prog = shaders.GetSurface(id);
        const bool valid = prog != nullptr && prog->valid;
        Check(valid, "色・速度・影のエントリがコンパイルできる");
        if (!valid) {
            if (prog != nullptr) {
                MYE_LOG_ERROR("    error: %s", prog->errorMessage.c_str());
            }
            continue;
        }
        Check(prog->colorVS && prog->colorPS && prog->velocityVS && prog->velocityPS && prog->shadowVS,
              "色 VS/PS・速度 VS/PS・影 VS の 5 本がそろう");
        const SurfaceSkinEntries* skin = shaders.GetSurfaceSkin(id);
        Check(skin != nullptr && skin->state == SurfaceSkinEntries::State::Ready && skin->colorVS && skin->velocityVS
                  && skin->shadowVS,
              "スキン版 (色・速度・影) もコンパイルできる");
        if (skin != nullptr && skin->state == SurfaceSkinEntries::State::Failed) {
            MYE_LOG_ERROR("    skin error: %s", skin->errorMessage.c_str());
        }

        // Properties: パースできる、表にある名前を持つ、cbuffer (リフレクション) に全部ある
        const PropertyParseResult& schema = prog->propertiesSchema;
        Check(schema.ok, "Properties がパースできる");
        bool allPresent = true;
        for (const char* name : s.properties) {
            bool found = false;
            for (const PropertySchema& p : schema.properties) {
                found = found || p.name == name;
            }
            if (!found) {
                MYE_LOG_ERROR("    Properties に %s が無い", name);
                allPresent = false;
            }
        }
        Check(allPresent, "仕様の表の Properties がそろう");
        bool reflected = true;
        for (const PropertySchema& p : schema.properties) {
            const bool inAny = ReflectionHas(prog->colorPSReflect, p.name) || ReflectionHas(prog->colorVSReflect, p.name)
                || ReflectionHas(prog->velocityPSReflect, p.name) || ReflectionHas(prog->velocityVSReflect, p.name)
                || ReflectionHas(prog->shadowVSReflect, p.name);
            if (!inAny) {
                MYE_LOG_ERROR("    %s が cbuffer / テクスチャに無い (DSL と HLSL の不一致、または未使用)", p.name.c_str());
                reflected = false;
            }
        }
        Check(reflected, "Properties の全項目が HLSL の cbuffer / Texture2D と一致 (使われている)");

        bool hasBaseColor = false;
        bool hasMainTex = false;
        for (const PropertySchema& p : schema.properties) {
            hasBaseColor = hasBaseColor || (p.name == "_BaseColor" && p.type == PropType::Color);
            hasMainTex = hasMainTex || (p.name == "_MainTex" && p.type == PropType::Tex2D);
        }
        if (s.inheritsBase) {
            Check(hasBaseColor && hasMainTex, "引き継ぎ名 _BaseColor (Color) と _MainTex (2D) を持つ");
        } else {
            Check(!hasBaseColor && !hasMainTex, "ホログラムは引き継ぎ名を持たない");
        }
    }

    // トライプラナーは UV (TEXCOORD) を頂点入力に持たない = UV の無いメッシュでも描ける
    {
        const std::string source = ReadText(std::filesystem::path(engineShaderDir) / L"StdTriplanar.surface.hlsl");
        const size_t begin = source.find("struct VSIn");
        const size_t end = source.find("};", begin);
        Check(begin != std::string::npos && end != std::string::npos
                  && source.substr(begin, end - begin).find("TEXCOORD") == std::string::npos,
              "StdTriplanar の VSIn は UV (TEXCOORD) を持たない");
    }
}

// ---------------------------------------------------------------------------
// 2: 球を描く (Forward / Deferred)。マゼンタでなく、何かが描かれている
// ---------------------------------------------------------------------------
void TestSphereRenders(Rig& rig, RenderResources& resources, ShaderManager& shaders, GraphicsDevice& device)
{
    for (int pass = 0; pass < 2; ++pass) {
        const bool deferred = pass == 1;
        MYE_LOG_INFO("-- 球を描く (%s) --", deferred ? "Deferred" : "Forward");
        for (const StandardSurface& s : Surfaces()) {
            RenderSystem rs;
            SceneSetup setup;
            // ホログラムはライブラリ既定どおり半透明で描く
            const bool transparent = std::string(s.name) == "StdHologram.surface";
            setup.material = rig.Derive(s.name, {}, true, transparent);
            const SurfaceMaterialState* state = resources.materials.GetOrBuildSurfaceState(setup.material, shaders, resources.textures, device);
            const Image image = rig.Render(rs, deferred, setup);
            const int magenta = CountMagenta(image);
            const int drawn = CountNonBlack(image);
            MYE_LOG_INFO("  %s: 描かれた画素 %d, マゼンタ %d", s.name, drawn, magenta);
            std::string what = std::string(s.name) + ": マゼンタでなく球が描かれる";
            Check(state != nullptr && state->ready && magenta == 0 && drawn > 200, what.c_str());
        }
    }
}

// ---------------------------------------------------------------------------
// 3: シェーダーごとの性質 (既定値に近い設定で、期待の性質を読む)
// ---------------------------------------------------------------------------
// R の値ごとの画素数を数え、十分な数の画素を持つ値 (= 段) の数を返す。
// 段の境目のぼかし (_Smooth) に偶然入った数画素は段に数えない
int CountRedLevels(const Image& image, int minPixels = 20)
{
    std::array<int, 256> histogram = {};
    for (size_t i = 0; i + 3 < image.size(); i += 4) {
        ++histogram[image[i]];
    }
    int levels = 0;
    for (int r = 1; r < 256; ++r) { // 0 = 背景
        levels += histogram[r] >= minPixels ? 1 : 0;
    }
    return levels;
}

void TestToonSteps(Rig& rig)
{
    MYE_LOG_INFO("-- StdToon: 陰影が _Steps 段 --");
    auto stepsCount = [&](float steps) {
        RenderSystem rs;
        SceneSetup setup;
        Props props;
        props["_BaseColor"] = Color4{ 1, 1, 1, 1 };
        props["_ShadowColor"] = Color4{ 0.6f, 0.6f, 0.6f, 1 }; // 環境光 (0.1) を掛けても最下段が背景 0 にならない値
        props["_RimColor"] = Color4{ 0, 0, 0, 1 };
        props["_SpecSize"] = 0.0f;
        props["_Smooth"] = 0.001f; // 段の境目を鋭くして段数を数える
        props["_Steps"] = steps;
        setup.material = rig.Derive("StdToon.surface", props, /*inheritBase=*/false);
        return CountRedLevels(rig.Render(rs, false, setup));
    };
    const int three = stepsCount(3.0f);
    const int two = stepsCount(2.0f);
    MYE_LOG_INFO("  段 (R の値の種類、20 画素以上): _Steps=3 → %d, _Steps=2 → %d", three, two);
    Check(three == 3, "_Steps = 3 で球の陰影が 3 段になる");
    Check(two == 2, "_Steps = 2 で 2 段になる");
}

// 背景 (黒) でない画素の R / G / B 合計の平均 (明るさ)
double MeanBrightness(const Image& image)
{
    double sum = 0.0;
    int count = 0;
    for (size_t i = 0; i + 3 < image.size(); i += 4) {
        if (image[i] != 0 || image[i + 1] != 0 || image[i + 2] != 0) {
            sum += image[i] + image[i + 1] + image[i + 2];
            ++count;
        }
    }
    return count > 0 ? sum / count : 0.0;
}

void TestToonFollowsLight(Rig& rig)
{
    MYE_LOG_INFO("-- StdToon: 主ライトの強さ・色に従う (暗いシーンを持ち上げない) --");
    auto render = [&](float intensity, XMFLOAT3 color) {
        RenderSystem rs;
        SceneSetup setup;
        setup.sunIntensity = intensity;
        setup.sunColor = color;
        setup.material = rig.Derive("StdToon.surface", {}, /*inheritBase=*/false);
        return rig.Render(rs, false, setup);
    };
    const Image full = render(1.0f, { 1.0f, 1.0f, 1.0f });
    const Image half = render(0.5f, { 1.0f, 1.0f, 1.0f });
    const Image red = render(1.0f, { 1.0f, 0.1f, 0.1f });
    const double meanFull = MeanBrightness(full);
    const double meanHalf = MeanBrightness(half);
    MYE_LOG_INFO("  平均の明るさ: 強さ 1.0 → %.1f, 強さ 0.5 → %.1f", meanFull, meanHalf);
    Check(meanHalf < meanFull - 5.0, "主ライトの強さを半分にすると Toon の画素が暗くなる");
    double r = 0.0;
    double b = 0.0;
    int count = 0;
    for (size_t i = 0; i + 3 < red.size(); i += 4) {
        if (red[i] != 0 || red[i + 1] != 0 || red[i + 2] != 0) {
            r += red[i];
            b += red[i + 2];
            ++count;
        }
    }
    Check(count > 200 && r > b * 1.5, "主ライトの色を赤にすると Toon に赤みが出る");
}

void TestTimeDriven(Rig& rig)
{
    MYE_LOG_INFO("-- 時間で変わるもの: gTime = 描画通番 / 60 --");
    auto frames = [&](const char* shaderName, const Props& props, int first, int second, Image& a, Image& b) {
        RenderSystem rs;
        SceneSetup setup;
        setup.material = rig.Derive(shaderName, props);
        Image last;
        for (int f = 0; f <= second; ++f) {
            last = rig.Render(rs, false, setup);
            if (f == first) {
                a = last;
            }
        }
        b = last;
    };
    {
        Image a, b;
        Props props;
        props["_Speed"] = Color4{ 3.0f, 0.0f, 0.0f, 0.0f };
        frames("StdUvScroll.surface", props, 1, 4, a, b);
        Check(CountDifferent(a, b, 2) > 200, "StdUvScroll: gTime が進むと模様が流れる (frame 1 と 4 で違う)");
        // 同じ通番なら同じ絵 (別の RenderSystem で同じフレームを描く)
        Image a2, b2;
        frames("StdUvScroll.surface", props, 1, 1, a2, b2);
        Check(CountDifferent(a, a2) == 0, "StdUvScroll: 同じ描画通番なら同じ絵 (決定的)");
        Props zero;
        zero["_Speed"] = Color4{ 0, 0, 0, 0 };
        Image c, d;
        frames("StdUvScroll.surface", zero, 1, 4, c, d);
        Check(CountDifferent(c, d) == 0, "StdUvScroll: _Speed 0 なら時間が進んでも変わらない");
    }
    {
        Image a, b;
        Props props;
        props["_Frequency"] = 7.5f; // 1 周期 = 8 フレーム。frame 1 と 5 は逆位相
        props["_MinIntensity"] = 0.0f;
        props["_MaxIntensity"] = 1.0f;
        frames("StdPulse.surface", props, 1, 5, a, b);
        const Pixel pa = At(a, kImage / 2, kImage / 2);
        const Pixel pb = At(b, kImage / 2, kImage / 2);
        MYE_LOG_INFO("  Pulse 中心: frame 1 = (%d,%d,%d), frame 5 = (%d,%d,%d)", pa.r, pa.g, pa.b, pb.r, pb.g, pb.b);
        Check(std::abs(pa.r - pb.r) > 40, "StdPulse: 脈動の位相で球の明るさが変わる");
    }
    {
        Image a, b;
        Props props;
        props["_Amplitude"] = 0.3f;
        props["_Frequency"] = 7.5f;
        frames("StdWobble.surface", props, 1, 5, a, b);
        Check(CountDifferent(a, b) > 20, "StdWobble: 時間で形が揺れる (frame 1 と 5 でシルエットが違う)");
    }
}

void TestWobbleShadow(Rig& rig)
{
    MYE_LOG_INFO("-- StdWobble: 影も変位込み (CSM の影エントリ) --");
    // 真上から見る。球は高さ 1.2、太陽は 60 度下向き (+Z へ傾く) = 影は +Z (画面の上) へ伸びる。
    // 球のシルエットが届かない上端の行 (影の縁だけが来る) の差を見る
    constexpr float kSphereY = 1.2f;
    constexpr float kAmplitude = 0.3f;
    const float pixelsPerMeter = (kImage * 0.5f) / (6.0f * std::tan(XMConvertToRadians(30.0f)));
    const int silhouetteTop = static_cast<int>(kImage * 0.5f - (0.5f + kAmplitude * 1.6f) * pixelsPerMeter) - 2;
    auto render = [&](float amplitude, bool shadows) {
        RenderSystem rs;
        SceneSetup setup;
        setup.floor = true;
        setup.topDown = true;
        setup.sphereY = kSphereY;
        Props props;
        props["_Amplitude"] = amplitude;
        props["_Frequency"] = 0.0f; // 揺れを止めて位相を固定 (振幅だけを変える)
        setup.material = rig.Derive("StdWobble.surface", props);
        RenderOptions options;
        options.shadows = shadows;
        return rig.Render(rs, false, setup, options);
    };
    auto topRows = [&](const Image& a, const Image& b) {
        Image ra(a.begin(), a.begin() + static_cast<size_t>(std::max(silhouetteTop, 0)) * kImage * 4);
        Image rb(b.begin(), b.begin() + static_cast<size_t>(std::max(silhouetteTop, 0)) * kImage * 4);
        return CountDifferent(ra, rb);
    };
    const Image flat = render(0.0f, true);
    const Image wobbled = render(kAmplitude, true);
    const Image flatNoShadow = render(0.0f, false);
    const Image wobbledNoShadow = render(kAmplitude, false);
    MYE_LOG_INFO("  上端 %d 行の差: 影あり %d 画素、影なし %d 画素", silhouetteTop, topRows(flat, wobbled),
                 topRows(flatNoShadow, wobbledNoShadow));
    Check(silhouetteTop > 4, "前提: 球のシルエットの外に比べる行がある");
    Check(topRows(flat, wobbled) > 0, "振幅を変えると、球の外 (床) の影が変わる = 影マップが変位込み");
    Check(topRows(flatNoShadow, wobbledNoShadow) == 0, "対照: 影を切ると同じ範囲は変わらない (差は影から来ている)");
}

void TestHologramTransparent(Rig& rig)
{
    MYE_LOG_INFO("-- StdHologram: 半透明 (背景が透ける) --");
    for (int pass = 0; pass < 2; ++pass) {
        const bool deferred = pass == 1;
        auto render = [&](const RenderOptions& options) {
            RenderSystem rs;
            SceneSetup setup;
            setup.material = rig.Derive("StdHologram.surface", {}, true, /*forceTransparent=*/true);
            return rig.Render(rs, deferred, setup, options);
        };
        RenderOptions red;
        red.clear[0] = 0.8f;
        RenderOptions blue;
        blue.clear[2] = 0.8f;
        const Pixel onRed = At(render(red), kImage / 2, kImage / 2);
        const Pixel onBlue = At(render(blue), kImage / 2, kImage / 2);
        MYE_LOG_INFO("  (%s) 中心: 赤い背景 = (%d,%d,%d)、青い背景 = (%d,%d,%d)", deferred ? "Deferred" : "Forward", onRed.r,
                     onRed.g, onRed.b, onBlue.r, onBlue.g, onBlue.b);
        Check(onRed.r > onBlue.r + 60 && onBlue.b > onRed.b + 60,
              deferred ? "Hologram (Deferred): 背景の色が球越しに透ける" : "Hologram (Forward): 背景の色が球越しに透ける");
    }
}

void TestTriplanar(Rig& rig)
{
    MYE_LOG_INFO("-- StdTriplanar: UV なしで模様が出る --");
    auto render = [&](float strength) {
        RenderSystem rs;
        SceneSetup setup;
        Props props;
        props["_CheckerStrength"] = strength;
        setup.material = rig.Derive("StdTriplanar.surface", props);
        return rig.Render(rs, false, setup);
    };
    const Image patterned = render(0.45f);
    const Image plain = render(0.0f);
    const int sphere = CountNonBlack(plain);
    const int different = CountDifferent(patterned, plain, 4);
    MYE_LOG_INFO("  球の画素 %d のうち模様で変わった画素 %d", sphere, different);
    Check(sphere > 200 && different * 4 > sphere, "市松が球の 1/4 以上の画素に出る (UV を使わず 3 方向投影)");
}

void TestDissolve(Rig& rig)
{
    MYE_LOG_INFO("-- StdDissolve: _Amount 0 / 0.5 / 1 --");
    auto count = [&](float amount) {
        RenderSystem rs;
        SceneSetup setup;
        Props props;
        props["_Amount"] = amount;
        setup.material = rig.Derive("StdDissolve.surface", props);
        return CountNonBlack(rig.Render(rs, false, setup));
    };
    const int none = count(0.0f);
    const int half = count(0.5f);
    const int all = count(1.0f);
    MYE_LOG_INFO("  描かれた画素: _Amount 0 → %d、0.5 → %d、1 → %d", none, half, all);
    Check(none > 200, "_Amount 0: 球が全部残る");
    Check(half > 0 && half < none, "_Amount 0.5: 一部が欠ける (全部でも 0 でもない)");
    Check(all == 0, "_Amount 1: 全部欠ける");
}

void TestMatcap(Rig& rig)
{
    MYE_LOG_INFO("-- StdMatcap: 光に依らず立体に見える --");
    auto render = [&](float sunIntensity) {
        RenderSystem rs;
        SceneSetup setup;
        setup.sunIntensity = sunIntensity;
        setup.material = rig.Derive("StdMatcap.surface", {}, /*inheritBase=*/false); // 元の灰色に掛けず、matcap そのものの明暗を読む
        return rig.Render(rs, false, setup);
    };
    const Image lit = render(1.0f);
    const Image dark = render(0.0f);
    int minG = 255;
    int maxG = 0;
    for (size_t i = 0; i + 3 < lit.size(); i += 4) {
        if (lit[i] != 0 || lit[i + 1] != 0 || lit[i + 2] != 0) {
            minG = std::min<int>(minG, lit[i + 1]);
            maxG = std::max<int>(maxG, lit[i + 1]);
        }
    }
    MYE_LOG_INFO("  球の G の範囲: %d .. %d", minG, maxG);
    Check(maxG - minG > 80, "手続きの matcap で球に明暗が付く (テクスチャ無しで立体に見える)");
    Check(CountDifferent(lit, dark) == 0, "光を消しても絵が変わらない (matcap は光・影を使わない)");
}

void TestRim(Rig& rig)
{
    MYE_LOG_INFO("-- StdRim: 縁が光る --");
    auto render = [&](float intensity) {
        RenderSystem rs;
        SceneSetup setup;
        Props props;
        props["_RimIntensity"] = intensity;
        setup.material = rig.Derive("StdRim.surface", props);
        return rig.Render(rs, false, setup);
    };
    const Image withRim = render(1.5f);
    const Image noRim = render(0.0f);
    int brighter = 0;
    int darker = 0;
    for (size_t i = 0; i + 3 < withRim.size(); i += 4) {
        const int a = withRim[i] + withRim[i + 1] + withRim[i + 2];
        const int b = noRim[i] + noRim[i + 1] + noRim[i + 2];
        brighter += a > b + 20 ? 1 : 0;
        darker += a < b ? 1 : 0;
    }
    MYE_LOG_INFO("  縁で明るくなった画素 %d、暗くなった画素 %d", brighter, darker);
    Check(brighter > 40 && darker == 0, "_RimIntensity で縁だけが明るくなる (他は変わらない・暗くならない)");
}

// ---------------------------------------------------------------------------
// 4: 引き継ぎ (forward_lit の緑の球に全体上書きしたとき、元の色が残る)
// ---------------------------------------------------------------------------
void TestInheritance(Rig& rig, RenderResources& resources, ShaderManager& shaders, GraphicsDevice& device)
{
    MYE_LOG_INFO("-- 引き継ぎ: 元の forward_lit の _BaseColor / _MainTex --");
    // 発光・縁・欠けなど、色を足す項目は止めて「元の色が出ているか」だけを読む
    auto neutral = [](const std::string& name) {
        Props props;
        if (name == "StdToon.surface") {
            props["_RimColor"] = Color4{ 0, 0, 0, 1 };
            props["_SpecSize"] = 0.0f;
            props["_ShadowColor"] = Color4{ 0.1f, 0.1f, 0.1f, 1 };
        } else if (name == "StdRim.surface") {
            props["_RimIntensity"] = 0.0f;
        } else if (name == "StdDissolve.surface") {
            props["_Amount"] = 0.0f;
        } else if (name == "StdPulse.surface") {
            props["_EmissionColor"] = Color4{ 0, 0, 0, 1 };
        }
        return props;
    };
    Material* greenMat = resources.materials.Get(rig.GreenBase());
    for (const StandardSurface& s : Surfaces()) {
        if (!s.inheritsBase) {
            continue;
        }
        auto render = [&](bool inherit) {
            RenderSystem rs;
            SceneSetup setup;
            setup.material = rig.Derive(s.name, neutral(s.name), inherit, false, /*greenBaseMaterial=*/true);
            return rig.Render(rs, false, setup);
        };
        const float inherited = MeanGreenShare(render(true));
        const float own = MeanGreenShare(render(false));
        MYE_LOG_INFO("  %s: 緑の割合 引き継ぎあり %.2f / なし %.2f", s.name, inherited, own);
        std::string what = std::string(s.name) + ": 全体上書きで元の _BaseColor (緑) が引き継がれる";
        Check(inherited > 0.6f && inherited > own + 0.15f, what.c_str());

        const AssetID derived = rig.Derive(s.name, neutral(s.name), true, false, true);
        const SurfaceMaterialState* state = resources.materials.GetOrBuildSurfaceState(derived, shaders, resources.textures, device);
        what = std::string(s.name) + ": _MainTex が元マテリアルのテクスチャになる";
        Check(state != nullptr && greenMat != nullptr && state->textures.count("_MainTex") != 0
                  && state->textures.at("_MainTex") == greenMat->texture,
              what.c_str());
    }
}

} // namespace

bool RunStandardSurfaceSelfTest()
{
    MYE_LOG_INFO("==== M109 standard surface self test (sub-08) ====");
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

    ShaderManager shaders;
    Check(shaders.Init(device, { engineShaderDir }), "shader manager init");
    RenderResources resources;
    resources.Init(device);
    Rig rig;
    Check(rig.Init(device, shaders, resources), "描画の土台 (RTV / Forward / DeferredPath) を作成できる");

    { StageTimer timer("TestCompileAndSchema"); TestCompileAndSchema(shaders, engineShaderDir); }
    { StageTimer timer("TestSphereRenders"); TestSphereRenders(rig, resources, shaders, device); }
    { StageTimer timer("TestToonSteps"); TestToonSteps(rig); }
    { StageTimer timer("TestToonFollowsLight"); TestToonFollowsLight(rig); }
    { StageTimer timer("TestTimeDriven"); TestTimeDriven(rig); }
    { StageTimer timer("TestWobbleShadow"); TestWobbleShadow(rig); }
    { StageTimer timer("TestHologramTransparent"); TestHologramTransparent(rig); }
    { StageTimer timer("TestTriplanar"); TestTriplanar(rig); }
    { StageTimer timer("TestDissolve"); TestDissolve(rig); }
    { StageTimer timer("TestMatcap"); TestMatcap(rig); }
    { StageTimer timer("TestRim"); TestRim(rig); }
    { StageTimer timer("TestInheritance"); TestInheritance(rig, resources, shaders, device); }

    rig.Shutdown();
    device.Shutdown();
    if (g_fails != 0) {
        MYE_LOG_ERROR("==== M109 standard surface self test: %d FAILURE(S) ====", g_fails);
        return false;
    }
    MYE_LOG_INFO("==== M109 standard surface self test: ALL PASS ====");
    return true;
}

} // namespace mye
