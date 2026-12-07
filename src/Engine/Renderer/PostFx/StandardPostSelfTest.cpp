//====================================================================================
//                          StandardPostSelfTest.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ポスト共通 CB と標準ポスト 12 本の回帰テスト
//====================================================================================
#include "Engine/Renderer/PostFx/StandardPostSelfTest.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Device/RenderTexture.h"
#include "Engine/Renderer/Pipeline/RenderTypes.h"
#include "Engine/Renderer/PostFx/ProjectEffectRunner.h"
#include "Engine/Renderer/Shader/ProjectShaderProperties.h"
#include "Engine/Renderer/Shader/ShaderManager.h"

namespace mye {
namespace {

using Microsoft::WRL::ComPtr;

int g_failCount = 0;

#define STD_CHECK(cond)                                                               \
    do {                                                                              \
        if (cond) {                                                                   \
            MYE_LOG_INFO("  PASS: %s", #cond);                                       \
        } else {                                                                      \
            MYE_LOG_ERROR("  FAIL: %s (%s:%d)", #cond, __FILE__, __LINE__);           \
            ++g_failCount;                                                            \
        }                                                                             \
    } while (0)

constexpr int kSize = 32;
constexpr size_t kPixelBytes = 4;

constexpr const char* kStandardPosts[] = {
    "StdPixelate.post",   "StdPosterize.post", "StdDither.post",     "StdGrayscale.post",
    "StdOutline.post",    "StdSharpen.post",   "StdHalftone.post",   "StdKuwahara.post",
    "StdLensDistortion.post", "StdRadialBlur.post", "StdHueShift.post", "StdFilmGrain.post",
};

// ---------------------------------------------------------------------------
// 描画の土台 (WARP)。入力画像を載せて 1 パスだけ AfterTonemap 経路で実行し、RGBA8 を読み戻す
// ---------------------------------------------------------------------------
struct Fixture
{
    GraphicsDevice device;
    ShaderManager  shaders;
    RenderTexture  input, pingA, pingB, dst;
    ComPtr<ID3D11DepthStencilState> depthOff;
    ComPtr<ID3D11BlendState>        blendOff;
    ComPtr<ID3D11RasterizerState>   raster;
    ComPtr<ID3D11SamplerState>      linearClamp;
    AssetID magenta = {};
    std::vector<uint8_t> inputPixels; // 入力画像 (RGBA8、kSize x kSize)

    bool Init(const std::vector<std::wstring>& shaderDirs)
    {
        if (!device.Init(true) || !shaders.Init(device, shaderDirs)) {
            return false;
        }
        const DXGI_FORMAT f = DXGI_FORMAT_R8G8B8A8_UNORM;
        if (!input.Create(device, kSize, kSize, f, false) || !pingA.Create(device, kSize, kSize, f, false) ||
            !pingB.Create(device, kSize, kSize, f, false) || !dst.Create(device, kSize, kSize, f, false)) {
            return false;
        }
        D3D11_DEPTH_STENCIL_DESC dsd = {};
        D3D11_BLEND_DESC bd = {};
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        D3D11_RASTERIZER_DESC rd = {};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        rd.DepthClipEnable = TRUE;
        D3D11_SAMPLER_DESC sd = {};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        ID3D11Device* dev = device.Device();
        if (FAILED(dev->CreateDepthStencilState(&dsd, depthOff.GetAddressOf())) ||
            FAILED(dev->CreateBlendState(&bd, blendOff.GetAddressOf())) ||
            FAILED(dev->CreateRasterizerState(&rd, raster.GetAddressOf())) ||
            FAILED(dev->CreateSamplerState(&sd, linearClamp.GetAddressOf()))) {
            return false;
        }
        magenta = shaders.Load("project_post_magenta");

        // 入力: 横に赤、縦に緑、青は斜めの縞 (どのポストでも「入力と違う絵」が分かる程度に構造がある)
        inputPixels.resize(static_cast<size_t>(kSize) * kSize * kPixelBytes);
        for (int y = 0; y < kSize; ++y) {
            for (int x = 0; x < kSize; ++x) {
                uint8_t* p = &inputPixels[(static_cast<size_t>(y) * kSize + x) * kPixelBytes];
                p[0] = static_cast<uint8_t>(x * 255 / (kSize - 1));
                p[1] = static_cast<uint8_t>(y * 255 / (kSize - 1));
                p[2] = static_cast<uint8_t>(((x * 7 + y * 13) % 32) * 255 / 31);
                p[3] = 255;
            }
        }
        ComPtr<ID3D11Resource> res;
        input.RTV()->GetResource(res.GetAddressOf());
        device.Context()->UpdateSubresource(res.Get(), 0, nullptr, inputPixels.data(), kSize * kPixelBytes, 0);
        return true;
    }

    // 深度テクスチャ (R32_FLOAT) を作る。depth は kSize x kSize のバッファ値
    ComPtr<ID3D11ShaderResourceView> MakeDepth(const std::vector<float>& depth)
    {
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = kSize;
        td.Height = kSize;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R32_FLOAT;
        td.SampleDesc = { 1, 0 };
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init = { depth.data(), kSize * sizeof(float), 0 };
        ComPtr<ID3D11Texture2D> tex;
        ComPtr<ID3D11ShaderResourceView> srv;
        if (SUCCEEDED(device.Device()->CreateTexture2D(&td, &init, tex.GetAddressOf()))) {
            device.Device()->CreateShaderResourceView(tex.Get(), nullptr, srv.GetAddressOf());
        }
        return srv;
    }

    // shaderName の 1 パスを props / frame で実行して dst を返す
    std::vector<uint8_t> Run(const char* shaderName, const std::unordered_map<std::string, PropValue>& props,
                             const PostFrameParams& frame, ID3D11ShaderResourceView* depth = nullptr)
    {
        ProjectEffectRunner runner;
        ProjectPostPassDesc d;
        d.shaderName = shaderName;
        d.insertion = PostInsertionPoint::AfterTonemap;
        d.propertyValues = props;
        runner.SetPasses({ d });
        runner.RunPasses(PostInsertionPoint::AfterTonemap, device, shaders, input.SRV(), pingA, pingB, dst.RTV(), depth,
                         kSize, kSize, depthOff.Get(), blendOff.Get(), raster.Get(), linearClamp.Get(), magenta,
                         nullptr, frame);
        std::vector<uint8_t> out;
        if (!dst.ReadbackRgba8(device, out)) {
            out.clear();
        }
        return out;
    }
};

const uint8_t* Px(const std::vector<uint8_t>& img, int x, int y)
{
    return &img[(static_cast<size_t>(y) * kSize + x) * kPixelBytes];
}

bool Differs(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
{
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size()) != 0;
}

bool NearlyEqual(const uint8_t* a, const uint8_t* b, int tol, int channels = 3)
{
    for (int c = 0; c < channels; ++c) {
        if (std::abs(static_cast<int>(a[c]) - static_cast<int>(b[c])) > tol) {
            return false;
        }
    }
    return true;
}

// 画素の過半数がマゼンタ (project_post_magenta のフォールバック色) なら true
bool MostlyMagenta(const std::vector<uint8_t>& img)
{
    size_t n = 0;
    for (size_t i = 0; i + 3 < img.size(); i += 4) {
        if (img[i] > 240 && img[i + 1] < 16 && img[i + 2] > 240) {
            ++n;
        }
    }
    return n * 2 > img.size() / 4;
}

std::string ReadText(const std::filesystem::path& p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// ---------------------------------------------------------------------------
// 1: C++ の EnginePostCB と HLSL の MyEnginePostFrame のオフセット・サイズ (D3DReflect)
// ---------------------------------------------------------------------------
void TestLayoutMatchesReflection(const std::wstring& engineShaderDir)
{
    MYE_LOG_INFO("[selftest] StandardPost: MyEnginePostFrame のリフレクション照合");
    const std::string probe =
        "#include \"ProjectPostCommon.hlsli\"\n"
        "float4 PSMain(ProjectPostVSOut i) : SV_Target {\n"
        "  return float4(gScreenW + gScreenH + gInvScreenW + gInvScreenH, gTime + gFrameIndex, gNearZ + gFarZ,\n"
        "                gOrtho + gPostFramePad.x + gPostFramePad.y + gPostFramePad.z); }\n";
    // 相対 include は pSourceName のフォルダ基準で解決される (標準ハンドラ)
    const std::string sourceName = WideToUtf8(engineShaderDir) + "\\_post_frame_probe.hlsl";
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    const HRESULT hr = D3DCompile(probe.data(), probe.size(), sourceName.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
                                  "PSMain", "ps_5_0", 0, 0, code.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(hr)) {
        MYE_LOG_ERROR("  probe compile: %s", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    }
    STD_CHECK(SUCCEEDED(hr));
    if (FAILED(hr)) {
        return;
    }
    ComPtr<ID3D11ShaderReflection> refl;
    STD_CHECK(SUCCEEDED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(refl.GetAddressOf()))));
    if (!refl) {
        return;
    }
    ID3D11ShaderReflectionConstantBuffer* cb = refl->GetConstantBufferByName("MyEnginePostFrame");
    D3D11_SHADER_BUFFER_DESC cbd = {};
    STD_CHECK(cb != nullptr && SUCCEEDED(cb->GetDesc(&cbd)));
    STD_CHECK(cbd.Size == sizeof(EnginePostCB));

    auto offsetOf = [&](const char* name) -> int {
        ID3D11ShaderReflectionVariable* v = cb->GetVariableByName(name);
        D3D11_SHADER_VARIABLE_DESC vd = {};
        if (!v || FAILED(v->GetDesc(&vd))) {
            return -1;
        }
        return static_cast<int>(vd.StartOffset);
    };
    STD_CHECK(offsetOf("gScreenW") == static_cast<int>(offsetof(EnginePostCB, screenW)));
    STD_CHECK(offsetOf("gScreenH") == static_cast<int>(offsetof(EnginePostCB, screenH)));
    STD_CHECK(offsetOf("gInvScreenW") == static_cast<int>(offsetof(EnginePostCB, invScreenW)));
    STD_CHECK(offsetOf("gInvScreenH") == static_cast<int>(offsetof(EnginePostCB, invScreenH)));
    STD_CHECK(offsetOf("gTime") == static_cast<int>(offsetof(EnginePostCB, time)));
    STD_CHECK(offsetOf("gFrameIndex") == static_cast<int>(offsetof(EnginePostCB, frameIndex)));
    STD_CHECK(offsetOf("gNearZ") == static_cast<int>(offsetof(EnginePostCB, nearZ)));
    STD_CHECK(offsetOf("gFarZ") == static_cast<int>(offsetof(EnginePostCB, farZ)));
    STD_CHECK(offsetOf("gOrtho") == static_cast<int>(offsetof(EnginePostCB, ortho)));
    STD_CHECK(offsetOf("gPostFramePad") == static_cast<int>(offsetof(EnginePostCB, pad)));
}

// ---------------------------------------------------------------------------
// 2: 値の出所 (RenderView → PostFrameParams → EnginePostCB) と、GPU まで届くこと
// ---------------------------------------------------------------------------
void TestFrameValues(Fixture& fx, const std::filesystem::path& projectShaderDir)
{
    MYE_LOG_INFO("[selftest] StandardPost: gTime / gNearZ / gFarZ / gOrtho の出所");
    RenderView view;
    view.viewFrameIndex = 90;
    view.nearZ = 0.25f;
    view.farZ = 200.0f;
    DirectX::XMStoreFloat4x4(&view.proj, DirectX::XMMatrixPerspectiveFovLH(1.0f, 1.0f, 0.25f, 200.0f));
    const PostFrameParams persp = MakePostFrameParams(view);
    STD_CHECK(persp.viewFrameIndex == 90 && persp.nearZ == 0.25f && persp.farZ == 200.0f && !persp.ortho);
    DirectX::XMStoreFloat4x4(&view.proj, DirectX::XMMatrixOrthographicLH(4.0f, 4.0f, 0.25f, 200.0f));
    STD_CHECK(MakePostFrameParams(view).ortho);

    const EnginePostCB cb = MakeEnginePostCB(kSize, kSize, persp);
    STD_CHECK(std::fabs(cb.time - 1.5f) < 1e-6f); // 90 / 60 秒
    STD_CHECK(cb.frameIndex == 90.0f && cb.nearZ == 0.25f && cb.farZ == 200.0f && cb.ortho == 0.0f);
    STD_CHECK(cb.screenW == static_cast<float>(kSize) && std::fabs(cb.invScreenH - 1.0f / kSize) < 1e-9f);

    // GPU 側: 4 値を色にして描き、b0 へ届いた値を読み戻す
    {
        std::ofstream f(projectShaderDir / L"FrameProbe.post.hlsl", std::ios::binary | std::ios::trunc);
        f << "#include \"ProjectPostCommon.hlsli\"\n"
             "float4 PSMain(ProjectPostVSOut i) : SV_Target { return float4(gTime / 4.0, gNearZ, gFarZ / 400.0, gOrtho); }\n";
    }
    PostFrameParams frame = persp;
    frame.ortho = true;
    const std::vector<uint8_t> img = fx.Run("FrameProbe.post", {}, frame);
    STD_CHECK(img.size() == static_cast<size_t>(kSize) * kSize * kPixelBytes);
    if (!img.empty()) {
        const uint8_t* p = Px(img, 5, 5);
        STD_CHECK(std::abs(p[0] - 96) <= 1);  // 1.5 / 4
        STD_CHECK(std::abs(p[1] - 64) <= 1);  // 0.25
        STD_CHECK(std::abs(p[2] - 128) <= 1); // 200 / 400
        STD_CHECK(p[3] == 255);               // ortho
    }
}

// ---------------------------------------------------------------------------
// 3: 既存の post シェーダー (エンジンの見本 + プロジェクトの一時 post) が無改造でコンパイルできる
// ---------------------------------------------------------------------------
void TestExistingPostsCompile(Fixture& fx, const std::filesystem::path& projectShaderDir)
{
    MYE_LOG_INFO("[selftest] StandardPost: 既存の post が無改造でコンパイルできる");
    {
        std::ofstream f(projectShaderDir / L"LegacyUser.post.hlsl", std::ios::binary | std::ios::trunc);
        f << "/*@MyEngineProperties\n_Tint (\"Tint\", Color) = (0.5, 0.5, 0.5, 1)\n@*/\n"
             "#include \"ProjectPostCommon.hlsli\"\n"
             "cbuffer MyEnginePerEffect : register(b1) { float4 _Tint; };\n"
             "float4 PSMain(ProjectPostVSOut i) : SV_Target { return SampleSceneColor(i.uv) * _Tint * (gScreenW * gInvScreenW); }\n";
    }
    for (const char* name : { "MyTint.post", "CrtScanline.post", "LegacyUser.post", "project_post_blit", "project_post_magenta" }) {
        ShaderProgram* p = fx.shaders.Get(fx.shaders.Load(name));
        STD_CHECK(p != nullptr && p->valid && p->vs && p->ps);
    }
    // 無改造のまま描いても従来の絵 (入力 * 0.5)
    const std::vector<uint8_t> img = fx.Run("LegacyUser.post", {}, PostFrameParams{});
    STD_CHECK(!img.empty());
    if (!img.empty()) {
        const uint8_t* in = Px(fx.inputPixels, 31, 31);
        const uint8_t* out = Px(img, 31, 31);
        STD_CHECK(std::abs(out[0] - in[0] / 2) <= 2 && std::abs(out[1] - in[1] / 2) <= 2);
    }
}

// ---------------------------------------------------------------------------
// 4: 12 本すべてコンパイルが通り、Properties がパースでき、DSL の順序が cbuffer の実配置と一致する
// ---------------------------------------------------------------------------
void TestStandardPostsCompile(Fixture& fx, const std::wstring& engineShaderDir)
{
    MYE_LOG_INFO("[selftest] StandardPost: 12 本のコンパイルと Properties");
    for (const char* name : kStandardPosts) {
        ShaderProgram* p = fx.shaders.Get(fx.shaders.Load(name));
        const bool compiled = p != nullptr && p->valid && p->vs && p->ps;
        STD_CHECK(compiled);

        const std::filesystem::path path = std::filesystem::path(engineShaderDir) / (std::string(name) + ".hlsl");
        const std::string source = ReadText(path);
        const PropertyParseResult parsed = ParseProperties(source);
        STD_CHECK(parsed.ok && !parsed.properties.empty() && parsed.cbSizeBytes > 0);

        // DSL の宣言順 (PackProperties が使う cbOffset) と、実際の cbuffer MyEnginePerEffect の配置を突き合わせる
        // (食い違うと値が別の変数に入る = 静かな誤動作)
        ComPtr<ID3DBlob> code;
        ComPtr<ID3DBlob> errors;
        const std::string sourceName = WideToUtf8(path.wstring());
        const HRESULT hr = D3DCompile(source.data(), source.size(), sourceName.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
                                      "PSMain", "ps_5_0", 0, 0, code.GetAddressOf(), errors.GetAddressOf());
        ComPtr<ID3D11ShaderReflection> refl;
        if (SUCCEEDED(hr)) {
            D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(refl.GetAddressOf()));
        }
        ID3D11ShaderReflectionConstantBuffer* cb = refl ? refl->GetConstantBufferByName("MyEnginePerEffect") : nullptr;
        bool layoutOk = cb != nullptr;
        for (const PropertySchema& prop : parsed.properties) {
            if (prop.cbOffset < 0 || !cb) {
                continue;
            }
            ID3D11ShaderReflectionVariable* v = cb->GetVariableByName(prop.name.c_str());
            D3D11_SHADER_VARIABLE_DESC vd = {};
            if (!v || FAILED(v->GetDesc(&vd)) || static_cast<int>(vd.StartOffset) != prop.cbOffset) {
                MYE_LOG_ERROR("  %s: %s の cbuffer 位置が DSL の宣言順と違う", name, prop.name.c_str());
                layoutOk = false;
            }
        }
        STD_CHECK(layoutOk);
    }
}

// ---------------------------------------------------------------------------
// 5: 効果の性質 (WARP、決まった入力画像)
// ---------------------------------------------------------------------------
void TestEffectProperties(Fixture& fx)
{
    MYE_LOG_INFO("[selftest] StandardPost: 効果の性質");
    const PostFrameParams frame0;

    // Grayscale: _Amount 1 / _Sepia 0 で r = g = b
    {
        const auto img = fx.Run("StdGrayscale.post", { { "_Amount", 1.0f }, { "_Sepia", 0.0f } }, frame0);
        bool gray = !img.empty();
        for (int y = 0; y < kSize && gray; ++y) {
            for (int x = 0; x < kSize; ++x) {
                const uint8_t* p = Px(img, x, y);
                gray = gray && std::abs(p[0] - p[1]) <= 1 && std::abs(p[1] - p[2]) <= 1;
            }
        }
        STD_CHECK(gray);
        STD_CHECK(Differs(img, fx.inputPixels));
        // セピアは R > G > B の色味が付く
        const auto sepia = fx.Run("StdGrayscale.post", { { "_Amount", 1.0f }, { "_Sepia", 1.0f } }, frame0);
        STD_CHECK(!sepia.empty() && Px(sepia, 16, 16)[0] > Px(sepia, 16, 16)[2]);
    }
    // HueShift: _Hue 0 + _Invert 1 で 1 - x。_Hue 0 / _Invert 0 は無変化
    {
        const auto inv = fx.Run("StdHueShift.post", { { "_Hue", 0.0f }, { "_Invert", 1.0f } }, frame0);
        bool ok = !inv.empty();
        for (int y = 0; y < kSize && ok; ++y) {
            for (int x = 0; x < kSize; ++x) {
                const uint8_t* in = Px(fx.inputPixels, x, y);
                const uint8_t* out = Px(inv, x, y);
                ok = ok && std::abs(out[0] - (255 - in[0])) <= 1 && std::abs(out[1] - (255 - in[1])) <= 1 &&
                     std::abs(out[2] - (255 - in[2])) <= 1;
            }
        }
        STD_CHECK(ok);
        const auto same = fx.Run("StdHueShift.post", { { "_Hue", 0.0f }, { "_Invert", 0.0f } }, frame0);
        bool identity = !same.empty();
        for (size_t i = 0; i < same.size() && identity; ++i) {
            identity = std::abs(static_cast<int>(same[i]) - static_cast<int>(fx.inputPixels[i])) <= 1;
        }
        STD_CHECK(identity);
        STD_CHECK(Differs(fx.Run("StdHueShift.post", { { "_Hue", 120.0f }, { "_Invert", 0.0f } }, frame0), fx.inputPixels));
    }
    // Pixelate: 4px ブロック内は一定
    {
        const auto img = fx.Run("StdPixelate.post", { { "_PixelSize", 4.0f } }, frame0);
        bool blocks = !img.empty();
        for (int y = 0; y < kSize && blocks; ++y) {
            for (int x = 0; x < kSize; ++x) {
                blocks = blocks && NearlyEqual(Px(img, x, y), Px(img, x / 4 * 4, y / 4 * 4), 0, 4);
            }
        }
        STD_CHECK(blocks);
        STD_CHECK(Differs(img, fx.inputPixels));
    }
    // Posterize: 各チャンネルの値が _Levels 段の格子 (k * 255 / 3) だけ
    {
        const auto img = fx.Run("StdPosterize.post", { { "_Levels", 4.0f } }, frame0);
        bool levels = !img.empty();
        for (size_t i = 0; i < img.size() && levels; ++i) {
            if (i % 4 == 3) {
                continue;
            }
            const int v = img[i];
            levels = (std::abs(v - 0) <= 1) || (std::abs(v - 85) <= 1) || (std::abs(v - 170) <= 1) || (std::abs(v - 255) <= 1);
        }
        STD_CHECK(levels);
        STD_CHECK(Differs(img, fx.inputPixels));
    }
    // FilmGrain: gTime で変わり、同じ gTime なら一致
    {
        PostFrameParams t0;
        t0.viewFrameIndex = 0;
        PostFrameParams t1;
        t1.viewFrameIndex = 60; // 1 秒後
        const std::unordered_map<std::string, PropValue> props = { { "_Intensity", 0.4f }, { "_Size", 1.0f } };
        const auto a = fx.Run("StdFilmGrain.post", props, t0);
        const auto a2 = fx.Run("StdFilmGrain.post", props, t0);
        const auto b = fx.Run("StdFilmGrain.post", props, t1);
        STD_CHECK(!a.empty() && !Differs(a, a2));
        STD_CHECK(Differs(a, b));
        STD_CHECK(Differs(a, fx.inputPixels));
    }
    // Outline: 深度の段差に線を出し、平面には出さず、深度が無ければ入力のまま
    {
        const float n = 0.1f;
        const float f = 1000.0f;
        auto bufferDepth = [&](float z) { return f * (z - n) / (z * (f - n)); }; // 透視の線形深度 z → バッファ値
        PostFrameParams cam;
        cam.nearZ = n;
        cam.farZ = f;
        const std::unordered_map<std::string, PropValue> props = {
            { "_Color", std::array<float, 4>{ 0.0f, 0.0f, 0.0f, 1.0f } }, { "_Thickness", 1.0f }, { "_DepthThreshold", 0.05f } };

        std::vector<float> step(static_cast<size_t>(kSize) * kSize);
        std::vector<float> plane(step.size());
        for (int y = 0; y < kSize; ++y) {
            for (int x = 0; x < kSize; ++x) {
                step[static_cast<size_t>(y) * kSize + x] = bufferDepth(x < kSize / 2 ? 5.0f : 20.0f);
                // バッファ値が画面で線形 = 透視の平面
                plane[static_cast<size_t>(y) * kSize + x] = 0.5f + 0.05f * static_cast<float>(x) / (kSize - 1);
            }
        }
        const auto stepSrv = fx.MakeDepth(step);
        const auto planeSrv = fx.MakeDepth(plane);
        STD_CHECK(stepSrv && planeSrv);

        const auto edged = fx.Run("StdOutline.post", props, cam, stepSrv.Get());
        bool line = !edged.empty();
        bool farClean = !edged.empty();
        for (int y = 0; y < kSize && !edged.empty(); ++y) {
            const uint8_t* farSide = Px(edged, kSize / 2, y);     // 段差の遠側の画素
            const uint8_t* nearSide = Px(edged, kSize / 2 - 1, y); // 段差の近側の画素
            line = line && farSide[0] == 0 && farSide[1] == 0 && farSide[2] == 0 && nearSide[0] == 0 && nearSide[1] == 0 && nearSide[2] == 0;
            for (int x = 0; x < kSize; ++x) {
                if (std::abs(x - (kSize / 2 - 0.5f)) > 3.0f) {
                    farClean = farClean && NearlyEqual(Px(edged, x, y), Px(fx.inputPixels, x, y), 0);
                }
            }
        }
        STD_CHECK(line);      // 段差の両側に線 (入力は黒でない)
        STD_CHECK(farClean);  // 段差から離れた所は入力のまま

        const auto flat = fx.Run("StdOutline.post", props, cam, planeSrv.Get());
        STD_CHECK(!flat.empty() && !Differs(flat, fx.inputPixels));

        const auto noDepth = fx.Run("StdOutline.post", props, cam, nullptr);
        STD_CHECK(!noDepth.empty() && !Differs(noDepth, fx.inputPixels));

        // 正射影: 線形深度が画面で線形な平面には出ず、段差には出る
        PostFrameParams ortho = cam;
        ortho.ortho = true;
        std::vector<float> orthoStep(step.size());
        for (size_t i = 0; i < orthoStep.size(); ++i) {
            orthoStep[i] = (i % kSize) < kSize / 2 ? 0.2f : 0.6f;
        }
        const auto orthoSrv = fx.MakeDepth(orthoStep);
        STD_CHECK(Differs(fx.Run("StdOutline.post", props, ortho, orthoSrv.Get()), fx.inputPixels));
        STD_CHECK(!Differs(fx.Run("StdOutline.post", props, ortho, planeSrv.Get()), fx.inputPixels));
    }
    // 残り: 入力と違う絵になり、マゼンタ (コンパイル失敗の代替色) でない
    for (const char* name : { "StdDither.post", "StdSharpen.post", "StdHalftone.post", "StdKuwahara.post",
                              "StdLensDistortion.post", "StdRadialBlur.post" }) {
        const auto img = fx.Run(name, {}, frame0);
        MYE_LOG_INFO("  %s", name);
        STD_CHECK(!img.empty() && Differs(img, fx.inputPixels) && !MostlyMagenta(img));
    }
}

} // namespace

bool RunStandardPostSelfTest()
{
    g_failCount = 0;
    MYE_LOG_INFO("=== StandardPost SelfTest (M109 sub-07) ===");

    namespace fs = std::filesystem;
    std::error_code ec;
    const std::wstring engineShaderDir = FindEngineShaderDir();
    STD_CHECK(!engineShaderDir.empty());
    if (engineShaderDir.empty()) {
        return false;
    }
    const fs::path root = fs::temp_directory_path(ec) / L"mye_standard_post_selftest";
    fs::remove_all(root, ec);
    fs::create_directories(root / L"shaders", ec);

    {
        Fixture fx;
        const bool ok = fx.Init({ (root / L"shaders").wstring(), engineShaderDir });
        STD_CHECK(ok);
        if (ok) {
            TestLayoutMatchesReflection(engineShaderDir);
            TestFrameValues(fx, root / L"shaders");
            TestExistingPostsCompile(fx, root / L"shaders");
            TestStandardPostsCompile(fx, engineShaderDir);
            TestEffectProperties(fx);
        }
    }
    fs::remove_all(root, ec);

    if (g_failCount == 0) {
        MYE_LOG_INFO("=== StandardPost SelfTest: ALL PASS ===");
    } else {
        MYE_LOG_ERROR("=== StandardPost SelfTest: %d FAIL(s) ===", g_failCount);
    }
    return g_failCount == 0;
}

} // namespace mye
