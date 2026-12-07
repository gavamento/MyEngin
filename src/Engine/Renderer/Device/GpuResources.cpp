#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Device/GpuMemoryTracker.h"

#include "Engine/Core/Diagnostics/Profiler.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>

#include "nlohmann/json.hpp"

#include "Engine/Core/Asset/AssetGuidResolver.h"
#include "Engine/Core/Asset/AssetKeyResolver.h"
#include "Engine/Core/Util/Hash.h"
#include "Engine/Core/Asset/ImportMetaResolver.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"
#include "Engine/Renderer/Shader/ProjectShaderProperties.h" // M79 sub-02: PackPropertiesReflected
#include "Engine/Renderer/Device/ReflectionClassJson.h"
#include "Engine/Renderer/Pipeline/RenderTypes.h" // SrgbToLinear (M109: 派生マテリアルの _BaseColor 引き継ぎ)
#include "Engine/Renderer/Device/ShadingModelJson.h" // .mat.json の shadingModel 受理規則 // .mat.json の reflectionClass 受理規則 (M67h)
#include "Engine/Renderer/Shader/ShaderManager.h"       // M79 sub-02: サーフェスマテリアルの遅延 Load
#include "Engine/Renderer/Shader/SurfaceProgram.h"
#include "Engine/Renderer/Shader/SurfaceShaderTypes.h"  // M79b-fix: surface::kPerMaterialCB

#include "stb/stb_image.h"

namespace mye {

using Microsoft::WRL::ComPtr;

namespace {

// names_ (ハッシュ→名前) を名前順の列挙結果に変換する共通ヘルパ
std::vector<AssetEntry> EnumerateNames(const std::unordered_map<uint64_t, std::string>& names)
{
    std::vector<AssetEntry> out;
    out.reserve(names.size());
    for (const auto& [id, name] : names) {
        out.push_back({ AssetID{ id }, name });
    }
    std::sort(out.begin(), out.end(),
              [](const AssetEntry& a, const AssetEntry& b) { return a.name < b.name; });
    return out;
}

// ---- DDS (M24: BCn 圧縮テクスチャ、依存ゼロ) ----
constexpr uint32_t kDdsMagic = 0x20534444; // "DDS "

constexpr uint32_t MakeFourCC(char a, char b, char c, char d)
{
    return static_cast<uint32_t>(static_cast<uint8_t>(a))
        | (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 8)
        | (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 16)
        | (static_cast<uint32_t>(static_cast<uint8_t>(d)) << 24);
}

#pragma pack(push, 1)
struct DdsPixelFormat {
    uint32_t size, flags, fourCC, rgbBitCount, rMask, gMask, bMask, aMask;
};
struct DdsHeader {
    uint32_t size, flags, height, width, pitchOrLinearSize, depth, mipMapCount;
    uint32_t reserved1[11];
    DdsPixelFormat ddspf;
    uint32_t caps, caps2, caps3, caps4, reserved2;
};
struct DdsHeaderDx10 {
    uint32_t dxgiFormat, resourceDimension, miscFlag, arraySize, miscFlags2;
};
#pragma pack(pop)

bool HasDdsExt(const std::wstring& path)
{
    return path.size() >= 4
        && (path.compare(path.size() - 4, 4, L".dds") == 0
            || path.compare(path.size() - 4, 4, L".DDS") == 0);
}

// FourCC / DX10 ヘッダから DXGI フォーマットを決める。
// blockBytes > 0 = BCn (4x4 ブロックのバイト数)、blockBytes == 0 = 非圧縮 (bppBytes を使う)
DXGI_FORMAT DdsResolveFormat(const DdsHeader& h, const DdsHeaderDx10* dx10, uint32_t& blockBytes,
                             uint32_t& bppBytes)
{
    blockBytes = 0;
    bppBytes = 0;
    if (dx10) {
        const DXGI_FORMAT f = static_cast<DXGI_FORMAT>(dx10->dxgiFormat);
        switch (f) {
        case DXGI_FORMAT_BC1_UNORM:
        case DXGI_FORMAT_BC1_UNORM_SRGB:
        case DXGI_FORMAT_BC4_UNORM:
        case DXGI_FORMAT_BC4_SNORM:
            blockBytes = 8;
            return f;
        case DXGI_FORMAT_BC2_UNORM:
        case DXGI_FORMAT_BC2_UNORM_SRGB:
        case DXGI_FORMAT_BC3_UNORM:
        case DXGI_FORMAT_BC3_UNORM_SRGB:
        case DXGI_FORMAT_BC5_UNORM:
        case DXGI_FORMAT_BC5_SNORM:
        case DXGI_FORMAT_BC7_UNORM:
        case DXGI_FORMAT_BC7_UNORM_SRGB:
            blockBytes = 16;
            return f;
        // M38b: 非圧縮 (cubemap / HDR 環境マップ用)
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
            bppBytes = 4;
            return f;
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
            bppBytes = 8;
            return f;
        case DXGI_FORMAT_R32G32B32A32_FLOAT:
            bppBytes = 16;
            return f;
        default:
            return DXGI_FORMAT_UNKNOWN;
        }
    }
    const uint32_t fc = h.ddspf.fourCC;
    if (fc == MakeFourCC('D', 'X', 'T', '1')) {
        blockBytes = 8;
        return DXGI_FORMAT_BC1_UNORM;
    }
    if (fc == MakeFourCC('D', 'X', 'T', '3')) {
        blockBytes = 16;
        return DXGI_FORMAT_BC2_UNORM;
    }
    if (fc == MakeFourCC('D', 'X', 'T', '5')) {
        blockBytes = 16;
        return DXGI_FORMAT_BC3_UNORM;
    }
    if (fc == MakeFourCC('A', 'T', 'I', '2') || fc == MakeFourCC('B', 'C', '5', 'U')) {
        blockBytes = 16;
        return DXGI_FORMAT_BC5_UNORM;
    }
    // M38b: レガシー非圧縮 RGBA8 (fourCC 無し・32bit RGB マスク)
    if ((h.ddspf.flags & 0x40u) != 0 && h.ddspf.rgbBitCount == 32) { // DDPF_RGB
        bppBytes = 4;
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    }
    return DXGI_FORMAT_UNKNOWN;
}

// ファイル由来テクスチャの復旧レシピを書く (LoadFile / 非同期完了 / ReplaceFromFile の共通)
void SetFileRecipe(TextureRecipe& recipe, const std::wstring& path, bool srgb, bool mips)
{
    recipe = {};
    recipe.kind = TextureRecipe::Kind::File;
    recipe.path = path;
    recipe.srgb = srgb;
    recipe.mips = mips;
}

constexpr uint32_t kDdsCaps2Cubemap = 0x200;         // DDSCAPS2_CUBEMAP
constexpr uint32_t kDx10MiscTextureCube = 0x4;       // D3D11_RESOURCE_MISC_TEXTURECUBE

} // namespace

// ---------------------------------------------------------------- MeshLibrary

namespace {

// LOD の段表が lodIndices と矛盾していないか (段は ib の LOD0 の後ろに隙間なく並ぶ)
bool LodLevelsConsistent(size_t lod0Count, size_t lodIndexCount, std::span<const MeshLodLevel> levels)
{
    size_t expectedStart = lod0Count;
    for (const MeshLodLevel& level : levels) {
        if (level.indexStart != expectedStart || level.indexCount == 0 || level.indexCount % 3 != 0) {
            return false;
        }
        expectedStart += level.indexCount;
    }
    return expectedStart == lod0Count + lodIndexCount;
}

} // namespace

AssetID MeshLibrary::Register(std::string_view name, std::span<const MeshVertex> vertices,
                              std::span<const uint32_t> indices, std::span<const uint32_t> lodIndices,
                              std::span<const MeshLodLevel> lodLevels)
{
    // 同名の再登録は差し替え (モデルのホットリロード経路。AssetID は不変 = 参照透過)
    const AssetID id{ HashStr(name) };

    // LOD の指定が矛盾していたら段なしで登録する (描画は LOD0 のまま続く)
    if (!lodLevels.empty() && !LodLevelsConsistent(indices.size(), lodIndices.size(), lodLevels)) {
        MYE_LOG_WARN("mesh LOD table is inconsistent, registering without LOD: %.*s",
                     static_cast<int>(name.size()), name.data());
        lodIndices = {};
        lodLevels = {};
    } else if (lodLevels.empty()) {
        lodIndices = {};
    }

    Mesh mesh;
    // Init 前 (ヘッドレス = --selftest 等、M48a) は GPU バッファを作らず CPU 側
    // (AABB / positions / indices) だけ登録する — ローダをウィンドウ / D3D 無しで通すため。
    // 実アプリは必ず Init 済みなのでこの分岐には入らない
    if (device_) {
        bool uploaded = false;
        if (lodIndices.empty()) {
            uploaded = UploadBuffers(mesh, vertices, indices);
        } else {
            std::vector<uint32_t> joined;
            joined.reserve(indices.size() + lodIndices.size());
            joined.insert(joined.end(), indices.begin(), indices.end());
            joined.insert(joined.end(), lodIndices.begin(), lodIndices.end());
            uploaded = UploadBuffers(mesh, vertices, joined);
        }
        if (!uploaded) {
            MYE_LOG_ERROR("mesh buffer creation failed: %.*s", static_cast<int>(name.size()),
                          name.data());
            return {};
        }
        const std::string trackedName(name);
        gpumem::Rename(mesh.vb.Get(), (trackedName + " (vertices)").c_str());
        gpumem::Rename(mesh.ib.Get(), (trackedName + " (indices)").c_str());
    }
    mesh.indexCount = static_cast<uint32_t>(indices.size());
    if (!lodLevels.empty()) {
        mesh.lods.reserve(lodLevels.size() + 1);
        mesh.lods.push_back(MeshLodLevel{ 0, mesh.indexCount, 1.0f });
        mesh.lods.insert(mesh.lods.end(), lodLevels.begin(), lodLevels.end());
        mesh.lodIndices.assign(lodIndices.begin(), lodIndices.end());
    }

    // M41: メッシュコライダー用 CPU コピー (位置 + インデックス)
    // M46a: レイトレのヒット属性用に法線 / UV も同じ頂点順で保持する
    mesh.positions.reserve(vertices.size());
    mesh.normals.reserve(vertices.size());
    mesh.uvs.reserve(vertices.size());
    for (const MeshVertex& mv : vertices) {
        mesh.positions.push_back(mv.position);
        mesh.normals.push_back(mv.normal);
        mesh.uvs.push_back(mv.uv);
    }
    mesh.indices.assign(indices.begin(), indices.end());

    // M88: 復旧用のスキン属性。非スキン (全頂点で 0) は持たない
    const auto isSkinned = [](const MeshVertex& v) {
        return v.boneIndices[0] != 0 || v.boneIndices[1] != 0 || v.boneIndices[2] != 0
            || v.boneIndices[3] != 0 || v.boneWeights.x != 0.0f || v.boneWeights.y != 0.0f
            || v.boneWeights.z != 0.0f || v.boneWeights.w != 0.0f;
    };
    if (std::any_of(vertices.begin(), vertices.end(), isSkinned)) {
        mesh.skin.reserve(vertices.size());
        for (const MeshVertex& mv : vertices) {
            MeshSkinVertex s;
            std::memcpy(s.boneIndices, mv.boneIndices, sizeof(s.boneIndices));
            s.boneWeights = mv.boneWeights;
            mesh.skin.push_back(s);
        }
    }

    // ローカル AABB を頂点から計算 (M8: Focus/ピッキング/サムネイル)
    if (!vertices.empty()) {
        DirectX::XMFLOAT3 lo = vertices[0].position;
        DirectX::XMFLOAT3 hi = vertices[0].position;
        for (const MeshVertex& v : vertices) {
            lo.x = (v.position.x < lo.x) ? v.position.x : lo.x;
            lo.y = (v.position.y < lo.y) ? v.position.y : lo.y;
            lo.z = (v.position.z < lo.z) ? v.position.z : lo.z;
            hi.x = (v.position.x > hi.x) ? v.position.x : hi.x;
            hi.y = (v.position.y > hi.y) ? v.position.y : hi.y;
            hi.z = (v.position.z > hi.z) ? v.position.z : hi.z;
        }
        mesh.aabbMin = lo;
        mesh.aabbMax = hi;
    }

    mesh.revision = ++registerCount_;
    meshes_[id.value] = std::move(mesh);
    names_[id.value].assign(name);
    return id;
}

Mesh* MeshLibrary::Get(AssetID id)
{
    auto it = meshes_.find(id.value);
    return (it != meshes_.end()) ? &it->second : nullptr;
}

void MeshLibrary::SetSkinModel(AssetID mesh, AssetID skinModel)
{
    Mesh* m = Get(mesh);
    if (m != nullptr) {
        m->skinModel = skinModel;
    }
}

Mesh* MeshLibrary::GetDrawable(AssetID id)
{
    Mesh* mesh = Get(id);
    return (mesh != nullptr && mesh->vb && mesh->ib) ? mesh : nullptr;
}

const std::string* MeshLibrary::NameOf(AssetID id) const
{
    const auto it = names_.find(id.value);
    return (it != names_.end()) ? &it->second : nullptr;
}

std::vector<AssetEntry> MeshLibrary::Enumerate() const
{
    return EnumerateNames(names_);
}

bool MeshLibrary::UploadBuffers(Mesh& mesh, std::span<const MeshVertex> vertices,
                                std::span<const uint32_t> indices)
{
    D3D11_BUFFER_DESC vbd = {};
    vbd.ByteWidth = static_cast<UINT>(vertices.size_bytes());
    vbd.Usage = D3D11_USAGE_IMMUTABLE;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA vinit = { vertices.data(), 0, 0 };

    D3D11_BUFFER_DESC ibd = {};
    ibd.ByteWidth = static_cast<UINT>(indices.size_bytes());
    ibd.Usage = D3D11_USAGE_IMMUTABLE;
    ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA iinit = { indices.data(), 0, 0 };

    ID3D11Device* dev = device_->Device();
    if (FAILED(dev->CreateBuffer(&vbd, &vinit, mesh.vb.ReleaseAndGetAddressOf()))
        || FAILED(dev->CreateBuffer(&ibd, &iinit, mesh.ib.ReleaseAndGetAddressOf()))) {
        return false;
    }
    gpumem::TrackBuffer(mesh.vb.Get(), gpumem::Kind::Mesh, "mesh vertices");
    gpumem::TrackBuffer(mesh.ib.Get(), gpumem::Kind::Mesh, "mesh indices");
    return true;
}

void MeshLibrary::ReleaseGpu()
{
    for (auto& entry : meshes_) {
        entry.second.vb.Reset();
        entry.second.ib.Reset();
    }
}

int MeshLibrary::RecreateGpu(GraphicsDevice& device)
{
    device_ = &device;
    // 失敗ログの順序を実行ごとに揃えるため ID 昇順で作る
    std::vector<uint64_t> ids;
    ids.reserve(meshes_.size());
    for (const auto& entry : meshes_) {
        ids.push_back(entry.first);
    }
    std::sort(ids.begin(), ids.end());

    int failed = 0;
    std::vector<MeshVertex> vertices;
    for (const uint64_t id : ids) {
        Mesh& mesh = meshes_[id];
        // CPU 側 (positions / normals / uvs / skin) は読むだけ。書き換えない
        vertices.assign(mesh.positions.size(), MeshVertex{});
        for (size_t i = 0; i < vertices.size(); ++i) {
            vertices[i].position = mesh.positions[i];
            vertices[i].normal = mesh.normals[i];
            vertices[i].uv = mesh.uvs[i];
            if (!mesh.skin.empty()) {
                std::memcpy(vertices[i].boneIndices, mesh.skin[i].boneIndices,
                            sizeof(vertices[i].boneIndices));
                vertices[i].boneWeights = mesh.skin[i].boneWeights;
            }
        }
        std::vector<uint32_t> joined; // 段ありは LOD0 + 粗い段を連結して作り直す
        if (!mesh.lodIndices.empty()) {
            joined.reserve(mesh.indices.size() + mesh.lodIndices.size());
            joined.insert(joined.end(), mesh.indices.begin(), mesh.indices.end());
            joined.insert(joined.end(), mesh.lodIndices.begin(), mesh.lodIndices.end());
        }
        if (!UploadBuffers(mesh, vertices, mesh.lodIndices.empty() ? std::span<const uint32_t>(mesh.indices)
                                                                   : std::span<const uint32_t>(joined))) {
            const auto nameIt = names_.find(id);
            MYE_LOG_ERROR("[device] mesh buffer recreation failed: %s",
                          nameIt != names_.end() ? nameIt->second.c_str() : "(unnamed)");
            ++failed;
        }
    }
    return failed;
}

AssetID MeshLibrary::Cube()
{
    if (!cube_.IsNull()) {
        return cube_;
    }
    // 単位キューブ (中心原点、辺長 1)。面ごとに法線/UV 付き 24 頂点。
    // 巻き順は時計回り (DX 既定の front)
    const float h = 0.5f;
    const MeshVertex v[] = {
        // +X
        { { h, -h, -h }, { 1, 0, 0 }, { 0, 1 } }, { { h, h, -h }, { 1, 0, 0 }, { 0, 0 } },
        { { h, h, h }, { 1, 0, 0 }, { 1, 0 } },   { { h, -h, h }, { 1, 0, 0 }, { 1, 1 } },
        // -X
        { { -h, -h, h }, { -1, 0, 0 }, { 0, 1 } }, { { -h, h, h }, { -1, 0, 0 }, { 0, 0 } },
        { { -h, h, -h }, { -1, 0, 0 }, { 1, 0 } }, { { -h, -h, -h }, { -1, 0, 0 }, { 1, 1 } },
        // +Y
        { { -h, h, -h }, { 0, 1, 0 }, { 0, 1 } }, { { -h, h, h }, { 0, 1, 0 }, { 0, 0 } },
        { { h, h, h }, { 0, 1, 0 }, { 1, 0 } },   { { h, h, -h }, { 0, 1, 0 }, { 1, 1 } },
        // -Y
        { { -h, -h, h }, { 0, -1, 0 }, { 0, 1 } }, { { -h, -h, -h }, { 0, -1, 0 }, { 0, 0 } },
        { { h, -h, -h }, { 0, -1, 0 }, { 1, 0 } }, { { h, -h, h }, { 0, -1, 0 }, { 1, 1 } },
        // +Z
        { { h, -h, h }, { 0, 0, 1 }, { 0, 1 } },  { { h, h, h }, { 0, 0, 1 }, { 0, 0 } },
        { { -h, h, h }, { 0, 0, 1 }, { 1, 0 } },  { { -h, -h, h }, { 0, 0, 1 }, { 1, 1 } },
        // -Z
        { { -h, -h, -h }, { 0, 0, -1 }, { 0, 1 } }, { { -h, h, -h }, { 0, 0, -1 }, { 0, 0 } },
        { { h, h, -h }, { 0, 0, -1 }, { 1, 0 } },   { { h, -h, -h }, { 0, 0, -1 }, { 1, 1 } },
    };
    std::vector<uint32_t> indices;
    indices.reserve(36);
    for (uint32_t f = 0; f < 6; ++f) {
        const uint32_t b = f * 4;
        indices.insert(indices.end(), { b, b + 1, b + 2, b, b + 2, b + 3 });
    }
    cube_ = Register("builtin://cube", v, indices);
    return cube_;
}

namespace {

constexpr float kPi = 3.14159265358979323846f;

// 巻き順の規約 (Cube と同じ): 三角形 (v0,v1,v2) は cross(v1-v0, v2-v0) が外向き法線と
// 同じ向きになるよう張る (= DX 既定の front)。以下のヘルパは全てこれに従う。

// UV 球の緯度帯 [phi0, phi1] を生成して verts/idx に追記する (中心 center, 半径 r)。
// phi=0 が +Y 極、phi=pi が -Y 極。stacks=緯度分割、slices=経度分割。
void AppendSphereBand(std::vector<MeshVertex>& verts, std::vector<uint32_t>& idx,
                      const DirectX::XMFLOAT3& center, float r, int stacks, int slices, float phi0,
                      float phi1)
{
    const uint32_t base = static_cast<uint32_t>(verts.size());
    for (int i = 0; i <= stacks; ++i) {
        const float phi = phi0 + (phi1 - phi0) * (static_cast<float>(i) / stacks);
        const float sp = std::sin(phi);
        const float cp = std::cos(phi);
        for (int j = 0; j <= slices; ++j) {
            const float theta = 2.0f * kPi * (static_cast<float>(j) / slices);
            const DirectX::XMFLOAT3 n = { sp * std::cos(theta), cp, sp * std::sin(theta) };
            MeshVertex v;
            v.position = { center.x + r * n.x, center.y + r * n.y, center.z + r * n.z };
            v.normal = n;
            v.uv = { static_cast<float>(j) / slices, phi / kPi };
            verts.push_back(v);
        }
    }
    const uint32_t stride = static_cast<uint32_t>(slices + 1);
    for (int i = 0; i < stacks; ++i) {
        for (int j = 0; j < slices; ++j) {
            const uint32_t a = base + static_cast<uint32_t>(i) * stride + j;
            const uint32_t b = base + static_cast<uint32_t>(i + 1) * stride + j;
            const uint32_t c = a + 1;
            const uint32_t d = b + 1;
            idx.insert(idx.end(), { a, c, b, c, d, b });
        }
    }
}

// 円柱側面 (y=yBottom..yTop, 半径 r) を追記。法線は放射方向。
void AppendCylinderSide(std::vector<MeshVertex>& verts, std::vector<uint32_t>& idx, float r,
                        float yBottom, float yTop, int slices)
{
    const uint32_t base = static_cast<uint32_t>(verts.size());
    for (int j = 0; j <= slices; ++j) {
        const float theta = 2.0f * kPi * (static_cast<float>(j) / slices);
        const float ct = std::cos(theta);
        const float st = std::sin(theta);
        const DirectX::XMFLOAT3 n = { ct, 0.0f, st };
        const float u = static_cast<float>(j) / slices;
        MeshVertex top;
        top.position = { r * ct, yTop, r * st };
        top.normal = n;
        top.uv = { u, 0.0f };
        MeshVertex bot;
        bot.position = { r * ct, yBottom, r * st };
        bot.normal = n;
        bot.uv = { u, 1.0f };
        verts.push_back(top);
        verts.push_back(bot);
    }
    for (int j = 0; j < slices; ++j) {
        const uint32_t a = base + static_cast<uint32_t>(j) * 2;     // top_j
        const uint32_t b = a + 1;                                   // bottom_j
        const uint32_t c = base + static_cast<uint32_t>(j + 1) * 2; // top_{j+1}
        const uint32_t d = c + 1;                                   // bottom_{j+1}
        idx.insert(idx.end(), { a, c, b, b, c, d });
    }
}

// 上下フタ (中心 (0,y,0), 法線 (0,ny,0), ny=+1/-1) を扇状に追記。
void AppendCap(std::vector<MeshVertex>& verts, std::vector<uint32_t>& idx, float r, float y, float ny,
               int slices)
{
    const uint32_t center = static_cast<uint32_t>(verts.size());
    MeshVertex c;
    c.position = { 0.0f, y, 0.0f };
    c.normal = { 0.0f, ny, 0.0f };
    c.uv = { 0.5f, 0.5f };
    verts.push_back(c);
    const uint32_t ring = static_cast<uint32_t>(verts.size());
    for (int j = 0; j <= slices; ++j) {
        const float theta = 2.0f * kPi * (static_cast<float>(j) / slices);
        const float ct = std::cos(theta);
        const float st = std::sin(theta);
        MeshVertex v;
        v.position = { r * ct, y, r * st };
        v.normal = { 0.0f, ny, 0.0f };
        v.uv = { 0.5f + 0.5f * ct, 0.5f + 0.5f * st };
        verts.push_back(v);
    }
    for (int j = 0; j < slices; ++j) {
        const uint32_t r0 = ring + static_cast<uint32_t>(j);
        const uint32_t r1 = r0 + 1;
        if (ny > 0.0f) {
            idx.insert(idx.end(), { center, r1, r0 }); // +Y 外向き
        } else {
            idx.insert(idx.end(), { center, r0, r1 }); // -Y 外向き
        }
    }
}

} // namespace

AssetID MeshLibrary::Sphere()
{
    if (!sphere_.IsNull()) {
        return sphere_;
    }
    std::vector<MeshVertex> verts;
    std::vector<uint32_t> idx;
    AppendSphereBand(verts, idx, { 0, 0, 0 }, 0.5f, 16, 24, 0.0f, kPi);
    sphere_ = Register("builtin://sphere", verts, idx);
    return sphere_;
}

AssetID MeshLibrary::Plane()
{
    if (!plane_.IsNull()) {
        return plane_;
    }
    // XZ 平面 1x1、法線 +Y (地面向き)
    const float h = 0.5f;
    const MeshVertex v[] = {
        { { -h, 0, -h }, { 0, 1, 0 }, { 0, 0 } },
        { { -h, 0, h }, { 0, 1, 0 }, { 0, 1 } },
        { { h, 0, h }, { 0, 1, 0 }, { 1, 1 } },
        { { h, 0, -h }, { 0, 1, 0 }, { 1, 0 } },
    };
    const uint32_t idx[] = { 0, 1, 2, 0, 2, 3 };
    plane_ = Register("builtin://plane", v, idx);
    return plane_;
}

AssetID MeshLibrary::Quad()
{
    if (!quad_.IsNull()) {
        return quad_;
    }
    // XY 平面 1x1、法線 -Z (Unity 同様、+Z を向く既定カメラから正面が見える)
    const float h = 0.5f;
    const MeshVertex v[] = {
        { { -h, -h, 0 }, { 0, 0, -1 }, { 0, 1 } },
        { { -h, h, 0 }, { 0, 0, -1 }, { 0, 0 } },
        { { h, h, 0 }, { 0, 0, -1 }, { 1, 0 } },
        { { h, -h, 0 }, { 0, 0, -1 }, { 1, 1 } },
    };
    const uint32_t idx[] = { 0, 1, 2, 0, 2, 3 };
    quad_ = Register("builtin://quad", v, idx);
    return quad_;
}

AssetID MeshLibrary::Cylinder()
{
    if (!cylinder_.IsNull()) {
        return cylinder_;
    }
    std::vector<MeshVertex> verts;
    std::vector<uint32_t> idx;
    const float r = 0.5f;
    const int slices = 24;
    AppendCylinderSide(verts, idx, r, -0.5f, 0.5f, slices);
    AppendCap(verts, idx, r, 0.5f, 1.0f, slices);   // 上フタ
    AppendCap(verts, idx, r, -0.5f, -1.0f, slices); // 下フタ
    cylinder_ = Register("builtin://cylinder", verts, idx);
    return cylinder_;
}

AssetID MeshLibrary::Capsule()
{
    if (!capsule_.IsNull()) {
        return capsule_;
    }
    // 円柱 (y=-0.5..0.5) + 上下半球 (中心 y=±0.5, 半径 0.5) → 全高 2
    std::vector<MeshVertex> verts;
    std::vector<uint32_t> idx;
    const float r = 0.5f;
    const int slices = 24;
    AppendCylinderSide(verts, idx, r, -0.5f, 0.5f, slices);
    AppendSphereBand(verts, idx, { 0, 0.5f, 0 }, r, 8, slices, 0.0f, kPi * 0.5f);     // 上半球
    AppendSphereBand(verts, idx, { 0, -0.5f, 0 }, r, 8, slices, kPi * 0.5f, kPi);     // 下半球
    capsule_ = Register("builtin://capsule", verts, idx);
    return capsule_;
}

AssetID MeshLibrary::Wheel()
{
    if (!wheel_.IsNull()) {
        return wheel_;
    }
    // M93e (dogfooding #13): 円柱の生成器 (Y 軸) をそのまま使い、頂点と法線を Z 軸まわりに -90° 回して
    // X 軸へ倒す ((x, y, z) → (y, -x, z))。回転 (行列式 +1) なので巻き順は変わらない。
    // 幅は半径と同じ 0.5 (= 半幅 0.25)。細い車輪が要るなら一様スケールでは作れないが、
    // 太さの違う車輪を builtin で増やすより .obj を置く方が筋なので 1 種だけにする
    std::vector<MeshVertex> verts;
    std::vector<uint32_t> idx;
    const float r = 0.5f;
    const float halfWidth = 0.25f;
    const int slices = 24;
    AppendCylinderSide(verts, idx, r, -halfWidth, halfWidth, slices);
    AppendCap(verts, idx, r, halfWidth, 1.0f, slices);   // +X 側板
    AppendCap(verts, idx, r, -halfWidth, -1.0f, slices); // -X 側板
    for (MeshVertex& v : verts) {
        v.position = { v.position.y, -v.position.x, v.position.z };
        v.normal = { v.normal.y, -v.normal.x, v.normal.z };
    }
    wheel_ = Register("builtin://wheel", verts, idx);
    return wheel_;
}

AssetID MeshLibrary::WaterPlane(int resolution, float size)
{
    if (!waterPlane_.IsNull()) {
        return waterPlane_;
    }
    const int res = (resolution > 1) ? resolution : 64;
    const float s = (size > 0.0f) ? size : 50.0f;
    const float halfS = s * 0.5f;
    const float step = s / static_cast<float>(res);
    const float uvStep = 1.0f / static_cast<float>(res);

    std::vector<MeshVertex> verts;
    verts.reserve(static_cast<size_t>((res + 1) * (res + 1)));
    for (int iz = 0; iz <= res; ++iz) {
        const float z = -halfS + static_cast<float>(iz) * step;
        const float v = static_cast<float>(iz) * uvStep;
        for (int ix = 0; ix <= res; ++ix) {
            const float x = -halfS + static_cast<float>(ix) * step;
            const float u = static_cast<float>(ix) * uvStep;
            MeshVertex vert;
            vert.position = { x, 0.0f, z };
            vert.normal = { 0.0f, 1.0f, 0.0f };
            vert.uv = { u, v };
            verts.push_back(vert);
        }
    }

    std::vector<uint32_t> idx;
    idx.reserve(static_cast<size_t>(res * res * 6));
    const uint32_t rowStride = static_cast<uint32_t>(res + 1);
    for (int iz = 0; iz < res; ++iz) {
        for (int ix = 0; ix < res; ++ix) {
            const uint32_t a = static_cast<uint32_t>(iz) * rowStride + ix;
            const uint32_t b = a + 1;
            const uint32_t c = (static_cast<uint32_t>(iz) + 1) * rowStride + ix;
            const uint32_t d = c + 1;
            idx.insert(idx.end(), { a, c, b, b, c, d });
        }
    }
    waterPlane_ = Register("builtin://water_plane", verts, idx);
    return waterPlane_;
}

// ---------------------------------------------------------------- TextureLibrary

bool TextureLibrary::CreateFromPixels(Texture& out, const uint8_t* rgba, int w, int h, bool srgb,
                                      bool mips)
{
    if (!device_) {
        return false; // Init 前 = ヘッドレス (M48a)。GPU 生成の隘路はここと LoadDdsInto の 2 本
    }
    // 既定はフルミップチェーン + GenerateMips (.meta の generateMips=off で mip0 のみ、M39b)
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = mips ? 0 : 1; // 0 = full chain
    td.ArraySize = 1;
    // M38a: アルベド系は _SRGB (サンプル時 HW デコード = リニアパイプライン)
    td.Format = srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc = { 1, 0 };
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (mips) {
        td.BindFlags |= D3D11_BIND_RENDER_TARGET; // GenerateMips の要件
        td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    }

    ID3D11Device* dev = device_->Device();
    if (FAILED(dev->CreateTexture2D(&td, nullptr, out.tex.ReleaseAndGetAddressOf()))) {
        return false;
    }
    device_->Context()->UpdateSubresource(out.tex.Get(), 0, nullptr, rgba,
                                          static_cast<UINT>(w * 4), 0);
    if (FAILED(dev->CreateShaderResourceView(out.tex.Get(), nullptr,
                                             out.srv.ReleaseAndGetAddressOf()))) {
        return false;
    }
    if (mips) {
        device_->Context()->GenerateMips(out.srv.Get());
    }
    {
        // 名前は呼び出し側 (ファイル読み込みなど) が Rename で付け直す
        char trackedName[gpumem::kNameLength];
        std::snprintf(trackedName, sizeof(trackedName), "texture %dx%d", w, h);
        gpumem::TrackTexture2D(out.tex.Get(), gpumem::Kind::Texture, trackedName);
    }
    out.width = w;
    out.height = h;
    out.srgb = srgb;
    return true;
}

AssetID TextureLibrary::IdForFile(const std::wstring& path)
{
    // M30c: 移動/リネーム済みアセットは .meta の GUID がキーになる (未移動は path-hash と同値)
    return AssetID{ assetkey::Resolve(NormalizePathKey(path)) };
}

AssetID TextureLibrary::LoadFile(const std::wstring& path, bool srgb)
{
    const AssetID id = IdForFile(path);
    if (textures_.contains(id.value)) {
        return id; // 先勝ち (フラグ違いは無視 — per-asset 指定は .meta の srgb on/off で)
    }
    if (!device_) {
        // ヘッドレス (M48a / Server): GPU テクスチャは作れず、decode しても捨てるだけ。
        // null を返す結果は従来と同じ (decode 後に作成失敗で null) — ERROR ログと decode の無駄を省く
        return {};
    }
    if (batchDepth_ > 0 && CanDecodeOnWorker(path)) {
        ++batchRequested_;
        return RequestLoadFileAsync(path, srgb);
    }
    // M39b: .meta のインポート設定が呼び出し側ヒントを上書きする (auto = ヒントのまま)
    importmeta::TextureImportSettings imp;
    importmeta::Resolve(path, imp);
    const bool effSrgb = (imp.srgb == 1) ? true : (imp.srgb == 2) ? false : srgb;
    const bool mips = imp.generateMips != 0;

    const prof::AssetLoadScope load("texture", WideToUtf8(path));
    Texture t;
    if (!LoadFileInto(t, path, effSrgb, mips)) {
        return {};
    }
    gpumem::Rename(t.tex.Get(), WideToUtf8(path).c_str());
    textures_.emplace(id.value, std::move(t));
    names_[id.value] = WideToUtf8(path);
    SetFileRecipe(recipes_[id.value], path, effSrgb, mips);
    return id;
}

bool TextureLibrary::LoadFileInto(Texture& t, const std::wstring& path, bool srgb, bool mips)
{
    const std::string utf8 = WideToUtf8(path);
    if (HasDdsExt(path)) {
        // M24: BCn/DDS は decode 不要 (GPU が直接サンプルする)。ヘッダを読んで直接テクスチャ化
        // (mips は DDS に焼成済みのため generateMips は非適用)
        return LoadDdsInto(t, path, srgb);
    }
    // M51j: DDS 一括クック済みの配布ビルド対応。**元画像が存在しないときだけ**、同名の
    // .dds を同じ AssetID で読む (開発環境ではソースが常にあるので挙動は 1 ビットも
    // 変わらない)。srgb / mips は元パスの .meta で解決済み (.meta は配布へ残す)
    {
        std::error_code fbEc;
        if (!std::filesystem::exists(path, fbEc)) {
            const std::wstring sibling =
                std::filesystem::path(path).replace_extension(L".dds").wstring();
            if (std::filesystem::exists(sibling, fbEc)) {
                if (!LoadDdsInto(t, sibling, srgb)) {
                    return false;
                }
                MYE_LOG_INFO("texture served from cooked dds: %s", utf8.c_str());
                return true;
            }
        }
    }
    int w = 0, h = 0, comp = 0;
    stbi_uc* pixels = stbi_load(utf8.c_str(), &w, &h, &comp, 4);
    if (!pixels) {
        MYE_LOG_ERROR("texture load failed: %s (%s)", utf8.c_str(), stbi_failure_reason());
        return false;
    }
    const bool ok = CreateFromPixels(t, pixels, w, h, srgb, mips);
    stbi_image_free(pixels);
    if (!ok) {
        MYE_LOG_ERROR("texture creation failed: %s", utf8.c_str());
        return false;
    }
    return true;
}

// UNORM → 対応する _SRGB フォーマット (M38a)。sRGB 変種の無いもの (BC5=ノーマル等) はそのまま
static DXGI_FORMAT ToSrgbFormat(DXGI_FORMAT f)
{
    switch (f) {
    case DXGI_FORMAT_BC1_UNORM: return DXGI_FORMAT_BC1_UNORM_SRGB;
    case DXGI_FORMAT_BC2_UNORM: return DXGI_FORMAT_BC2_UNORM_SRGB;
    case DXGI_FORMAT_BC3_UNORM: return DXGI_FORMAT_BC3_UNORM_SRGB;
    case DXGI_FORMAT_BC7_UNORM: return DXGI_FORMAT_BC7_UNORM_SRGB;
    case DXGI_FORMAT_R8G8B8A8_UNORM: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    default: return f;
    }
}

// DDS (BC1/BC2/BC3/BC5/BC7) をヘッダ解析して直接 GPU テクスチャ化する。DirectXTex 不要 —
// BCn は D3D11 がネイティブにサンプルするため、圧縮ブロックをそのまま subresource に渡すだけ。
bool TextureLibrary::LoadDdsInto(Texture& out, const std::wstring& path, bool srgb)
{
    if (!device_) {
        return false; // Init 前 = ヘッドレス (M48a)。CreateFromPixels と並ぶ GPU 生成の隘路
    }
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        MYE_LOG_ERROR("dds open failed: %s", WideToUtf8(path).c_str());
        return false;
    }
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)),
                                     std::istreambuf_iterator<char>());
    if (bytes.size() < 4 + sizeof(DdsHeader)) {
        MYE_LOG_ERROR("dds too small: %s", WideToUtf8(path).c_str());
        return false;
    }
    uint32_t magic = 0;
    std::memcpy(&magic, bytes.data(), 4);
    if (magic != kDdsMagic) {
        MYE_LOG_ERROR("not a DDS file: %s", WideToUtf8(path).c_str());
        return false;
    }
    DdsHeader hdr;
    std::memcpy(&hdr, bytes.data() + 4, sizeof(DdsHeader));
    size_t offset = 4 + sizeof(DdsHeader);

    DdsHeaderDx10 dx10s;
    const DdsHeaderDx10* dx10 = nullptr;
    if (hdr.ddspf.fourCC == MakeFourCC('D', 'X', '1', '0')) {
        if (bytes.size() < offset + sizeof(DdsHeaderDx10)) {
            MYE_LOG_ERROR("dds: DX10 header truncated: %s", WideToUtf8(path).c_str());
            return false;
        }
        std::memcpy(&dx10s, bytes.data() + offset, sizeof(DdsHeaderDx10));
        dx10 = &dx10s;
        offset += sizeof(DdsHeaderDx10);
    }

    uint32_t blockBytes = 0;
    uint32_t bppBytes = 0;
    DXGI_FORMAT fmt = DdsResolveFormat(hdr, dx10, blockBytes, bppBytes);
    if (srgb) {
        fmt = ToSrgbFormat(fmt); // M38a: アルベド DDS は _SRGB 変種でサンプル時デコード
    }
    if (fmt == DXGI_FORMAT_UNKNOWN) {
        MYE_LOG_ERROR("dds: unsupported format (fourCC=0x%08X): %s", hdr.ddspf.fourCC,
                      WideToUtf8(path).c_str());
        return false;
    }

    // M38b: cubemap (caps2 / DX10 miscFlag)。データは face-major (面 0 の全 mip → 面 1 ...) —
    // D3D11 の Texture2DArray subresource 順と同じなのでそのまま並べる
    const bool isCube = ((hdr.caps2 & kDdsCaps2Cubemap) != 0)
        || (dx10 != nullptr && (dx10->miscFlag & kDx10MiscTextureCube) != 0);
    const uint32_t faces = isCube ? 6u : 1u;

    const uint32_t mipCount = (hdr.mipMapCount > 0) ? hdr.mipMapCount : 1;
    std::vector<D3D11_SUBRESOURCE_DATA> subs(static_cast<size_t>(faces) * mipCount);
    size_t cursor = offset;
    for (uint32_t f2 = 0; f2 < faces; ++f2) {
        uint32_t w = hdr.width;
        uint32_t h = hdr.height;
        for (uint32_t m = 0; m < mipCount; ++m) {
            uint32_t rowPitch = 0;
            uint32_t rows = 0;
            if (blockBytes > 0) { // BCn
                rowPitch = ((w + 3) / 4) * blockBytes;
                rows = (h + 3) / 4;
            } else { // 非圧縮
                rowPitch = w * bppBytes;
                rows = h;
            }
            const size_t mipSize = static_cast<size_t>(rowPitch) * rows;
            if (cursor + mipSize > bytes.size()) {
                MYE_LOG_ERROR("dds: data truncated at face %u mip %u: %s", f2, m,
                              WideToUtf8(path).c_str());
                return false;
            }
            D3D11_SUBRESOURCE_DATA& sd = subs[static_cast<size_t>(f2) * mipCount + m];
            sd.pSysMem = bytes.data() + cursor;
            sd.SysMemPitch = rowPitch;
            sd.SysMemSlicePitch = static_cast<UINT>(mipSize);
            cursor += mipSize;
            w = (w > 1) ? w / 2 : 1;
            h = (h > 1) ? h / 2 : 1;
        }
    }

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = hdr.width;
    td.Height = hdr.height;
    td.MipLevels = mipCount;
    td.ArraySize = faces;
    td.Format = fmt;
    td.SampleDesc = { 1, 0 };
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.MiscFlags = isCube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0u;

    ID3D11Device* dev = device_->Device();
    if (FAILED(dev->CreateTexture2D(&td, subs.data(), out.tex.ReleaseAndGetAddressOf()))) {
        MYE_LOG_ERROR("dds CreateTexture2D failed: %s", WideToUtf8(path).c_str());
        return false;
    }
    if (FAILED(dev->CreateShaderResourceView(out.tex.Get(), nullptr,
                                             out.srv.ReleaseAndGetAddressOf()))) {
        return false;
    }
    gpumem::TrackTexture2D(out.tex.Get(), gpumem::Kind::Texture, WideToUtf8(path).c_str());
    out.width = static_cast<int>(hdr.width);
    out.height = static_cast<int>(hdr.height);
    out.srgb = srgb;
    return true;
}

TextureLibrary::~TextureLibrary()
{
    if (workerStarted_) {
        {
            std::lock_guard<std::mutex> lk(asyncMutex_);
            workerStop_ = true;
        }
        asyncCv_.notify_all();
        for (std::thread& worker : workers_) {
            if (worker.joinable()) {
                worker.join();
            }
        }
    }
}

int TextureLibrary::DecodeWorkerCount()
{
    // メインスレッドと OS のぶんを 2 本残す。hardware_concurrency が 0 (不明) でも 1 本は起こす
    constexpr int kReservedThreads = 2;
    const int hardware = static_cast<int>(std::thread::hardware_concurrency());
    return std::clamp(hardware - kReservedThreads, 1, kMaxDecodeWorkers);
}

void TextureLibrary::EnsureWorker()
{
    if (workerStarted_) {
        return;
    }
    workerStarted_ = true;
    const int count = DecodeWorkerCount();
    workers_.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        workers_.emplace_back([this] { AsyncWorker(); });
    }
}

// ワーカーでデコードできるファイルか。DDS (デコード不要) と、元画像が無いファイル
// (配布物の同名 .dds で代替する / 読めずにエラーを出す) は同期ロードの担当
bool TextureLibrary::CanDecodeOnWorker(const std::wstring& path)
{
    if (HasDdsExt(path)) {
        return false;
    }
    std::error_code ec;
    return std::filesystem::exists(path, ec);
}

void TextureLibrary::BeginLoadBatch()
{
    if (batchDepth_ == 0) {
        batchRequested_ = 0;
        batchStartTotals_ = asyncTotals_;
        batchStart_ = std::chrono::steady_clock::now();
    }
    ++batchDepth_;
}

void TextureLibrary::EndLoadBatch()
{
    if (batchDepth_ <= 0) {
        return; // 対になっていない呼び出し
    }
    --batchDepth_;
    if (batchDepth_ > 0 || batchRequested_ == 0) {
        return;
    }
    WaitForAsyncLoads();
    const double wallMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - batchStart_).count();
    // published が requested より少ないときは、デコード失敗か待ちの時間切れ
    MYE_LOG_INFO("[assets] texture batch: %u requested, %u published on %d worker(s), %.1f ms wall "
                 "(decode %.1f ms total, GPU upload %.1f ms total)",
                 batchRequested_, asyncTotals_.published - batchStartTotals_.published,
                 DecodeWorkerCount(), wallMs,
                 asyncTotals_.decodeMs - batchStartTotals_.decodeMs,
                 asyncTotals_.uploadMs - batchStartTotals_.uploadMs);
}

// ワーカースレッド: CPU デコードのみ (GPU 作成には触れない)。
void TextureLibrary::AsyncWorker()
{
    for (;;) {
        DecodeJob job;
        {
            std::unique_lock<std::mutex> lk(asyncMutex_);
            asyncCv_.wait(lk, [this] { return workerStop_ || !jobQueue_.empty(); });
            if (workerStop_ && jobQueue_.empty()) {
                return;
            }
            job = std::move(jobQueue_.front());
            jobQueue_.pop_front();
        }
        DecodeResult r;
        r.id = job.id;
        r.generation = job.generation;
        int w = 0, h = 0, comp = 0;
        const auto decodeStart = std::chrono::steady_clock::now();
        stbi_uc* pixels = stbi_load(job.utf8Path.c_str(), &w, &h, &comp, 4);
        if (pixels) {
            r.pixels.assign(pixels, pixels + static_cast<size_t>(w) * h * 4);
            r.w = w;
            r.h = h;
            r.ok = true;
            stbi_image_free(pixels);
        }
        r.decodeMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - decodeStart)
                         .count();
        {
            std::lock_guard<std::mutex> lk(asyncMutex_);
            doneQueue_.push_back(std::move(r));
        }
    }
}

AssetID TextureLibrary::RequestLoadFileAsync(const std::wstring& path, bool srgbHint)
{
    // DDS は既に圧縮済みで decode 不要 (ワーカーの stbi は非対応) → 同期ロードで即座に公開
    if (HasDdsExt(path)) {
        return LoadFile(path, srgbHint);
    }
    const AssetID id = IdForFile(path);
    if (pending_.count(id.value)) {
        return id; // デコード中
    }
    if (textures_.contains(id.value)) {
        return id; // 既にロード済み (実体 or 公開済み)
    }
    // プレースホルダ (白を共有) を cache に入れておき、ロード中も Get() が有効な SRV を返せるように
    if (Texture* w = Get(White())) {
        Texture ph;
        ph.tex = w->tex; // ComPtr 共有 (参照カウント)
        ph.srv = w->srv;
        ph.width = 1;
        ph.height = 1;
        textures_.emplace(id.value, std::move(ph));
    }
    pending_.insert(id.value);
    asyncSrgbHints_[id.value] = srgbHint;
    names_[id.value] = WideToUtf8(path);
    EnsureWorker();
    {
        std::lock_guard<std::mutex> lk(asyncMutex_);
        jobQueue_.push_back({ id.value, generations_[id.value], WideToUtf8(path) });
    }
    asyncCv_.notify_one();
    return id;
}

void TextureLibrary::PollAsyncLoads()
{
    std::vector<DecodeResult> done;
    {
        std::lock_guard<std::mutex> lk(asyncMutex_);
        if (doneQueue_.empty()) {
            return;
        }
        done.swap(doneQueue_);
    }
    for (DecodeResult& r : done) {
        if (r.generation != generations_[r.id]) {
            continue;
        }
        pending_.erase(r.id);
        bool srgbHint = false;
        if (const auto hintIt = asyncSrgbHints_.find(r.id); hintIt != asyncSrgbHints_.end()) {
            srgbHint = hintIt->second;
            asyncSrgbHints_.erase(hintIt);
        }
        if (!r.ok) {
            MYE_LOG_WARN("async texture decode failed (id=%016llx)",
                         static_cast<unsigned long long>(r.id));
            continue; // プレースホルダのまま残す (再投入せず hammering を防ぐ)
        }
        // M39b: 非同期経路 (サムネイル等) も .meta の srgb on を尊重する — 先勝ちキャッシュに
        // 非 sRGB で入ると 3D 側が色褪せるため。auto は投入時の指定に従う (指定なし = UNORM、ImGui 直表示向け)
        importmeta::TextureImportSettings imp;
        std::wstring path;
        auto nameIt = names_.find(r.id);
        if (nameIt != names_.end()) {
            path = Utf8ToWide(nameIt->second);
            importmeta::Resolve(path, imp);
        }
        // 決め方は同期の LoadFile と同じ
        const bool effSrgb = (imp.srgb == 1) ? true : (imp.srgb == 2) ? false : srgbHint;
        Texture t;
        const auto uploadStart = std::chrono::steady_clock::now();
        const bool created = CreateFromPixels(t, r.pixels.data(), r.w, r.h, effSrgb, imp.generateMips != 0);
        const float uploadMs =
            std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - uploadStart).count();
        ++asyncTotals_.published;
        asyncTotals_.decodeMs += r.decodeMs;
        asyncTotals_.uploadMs += uploadMs;
        if (nameIt != names_.end()) {
            prof::RecordAssetLoad("texture (async)", nameIt->second, r.decodeMs + uploadMs);
        }
        if (created) {
            if (nameIt != names_.end()) {
                gpumem::Rename(t.tex.Get(), nameIt->second.c_str());
            }
            textures_[r.id] = std::move(t); // プレースホルダを実体に差し替え
            // 復旧で作り直せるようにする
            SetFileRecipe(recipes_[r.id], path, effSrgb, imp.generateMips != 0);
        }
    }
}

// M52c: 決定的スクショの前提づくり。pending_ はメインスレッド専用なので
// ここ (メインスレッド) から見れば「まだ公開されていないテクスチャの集合」そのもの。
// ワーカーは成功・失敗どちらでも必ず結果を積み、PollAsyncLoads が両方で pending_ から
// 消すので、このループは必ず終わる (それでも保険のタイムアウトを持つ)
void TextureLibrary::WaitForAsyncLoads(int timeoutMs)
{
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
        PollAsyncLoads();
        if (pending_.empty()) {
            return;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            MYE_LOG_WARN("WaitForAsyncLoads: timed out with %zu texture(s) still pending",
                         pending_.size());
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

AssetID TextureLibrary::CreateFromEncoded(std::string_view name, const void* bytes, size_t size,
                                          bool srgb)
{
    // 再呼び出しは差し替え (モデルリロード時に埋め込みテクスチャを更新するため)
    const AssetID id{ HashStr(name) };
    int w = 0, h = 0, comp = 0;
    stbi_uc* pixels = stbi_load_from_memory(static_cast<const stbi_uc*>(bytes),
                                            static_cast<int>(size), &w, &h, &comp, 4);
    if (!pixels) {
        MYE_LOG_ERROR("embedded texture decode failed: %.*s", static_cast<int>(name.size()), name.data());
        return {};
    }
    Texture t;
    const bool ok = CreateFromPixels(t, pixels, w, h, srgb);
    stbi_image_free(pixels);
    if (!ok) {
        return {};
    }
    textures_[id.value] = std::move(t);
    names_[id.value].assign(name);
    TextureRecipe& recipe = recipes_[id.value];
    recipe = {};
    recipe.kind = TextureRecipe::Kind::Encoded;
    recipe.bytes.assign(static_cast<const uint8_t*>(bytes),
                        static_cast<const uint8_t*>(bytes) + size);
    recipe.srgb = srgb;
    return id;
}

AssetID TextureLibrary::CreateSolid(std::string_view name, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    const AssetID id{ HashStr(name) };
    if (textures_.contains(id.value)) {
        return id;
    }
    const uint8_t pixel[4] = { r, g, b, a };
    Texture t;
    if (!CreateFromPixels(t, pixel, 1, 1)) {
        return {};
    }
    textures_.emplace(id.value, std::move(t));
    names_[id.value].assign(name);
    TextureRecipe& recipe = recipes_[id.value];
    recipe = {};
    recipe.kind = TextureRecipe::Kind::Rgba8;
    recipe.bytes.assign(pixel, pixel + 4);
    recipe.width = 1;
    recipe.height = 1;
    return id;
}

AssetID TextureLibrary::CreateFromRgba8(std::string_view name, const uint8_t* rgba, int w, int h,
                                        bool srgb, bool mips)
{
    if (rgba == nullptr || w <= 0 || h <= 0) {
        return {};
    }
    const AssetID id{ HashStr(name) };
    if (textures_.contains(id.value)) {
        return id; // 先勝ち (同名の再生成は差し替えない — 呼び手が名前に版を混ぜる)
    }
    Texture t;
    if (!CreateFromPixels(t, rgba, w, h, srgb, mips)) {
        return {}; // device_ 未設定 (ヘッドレス) もここに落ちる
    }
    textures_.emplace(id.value, std::move(t));
    names_[id.value].assign(name);
    TextureRecipe& recipe = recipes_[id.value];
    recipe = {};
    recipe.kind = TextureRecipe::Kind::Rgba8;
    recipe.bytes.assign(rgba, rgba + static_cast<size_t>(w) * h * 4);
    recipe.width = w;
    recipe.height = h;
    recipe.srgb = srgb;
    recipe.mips = mips;
    return id;
}

std::vector<AssetEntry> TextureLibrary::Enumerate() const
{
    return EnumerateNames(names_);
}

Texture* TextureLibrary::Get(AssetID id)
{
    auto it = textures_.find(id.value);
    return (it != textures_.end()) ? &it->second : nullptr;
}

void TextureLibrary::ReleaseGpu()
{
    for (auto& entry : textures_) {
        entry.second.tex.Reset();
        entry.second.srv.Reset();
    }
}

bool TextureLibrary::MakePlaceholder(Texture& out)
{
    Texture* white = Get(white_);
    if (white == nullptr || white == &out || !white->srv) {
        return false;
    }
    out.tex = white->tex; // 作成時のプレースホルダと同じく White を共有する
    out.srv = white->srv;
    out.width = 1;
    out.height = 1;
    out.srgb = false;
    return true;
}

bool TextureLibrary::CreateFromRecipe(Texture& out, const TextureRecipe& recipe)
{
    switch (recipe.kind) {
    case TextureRecipe::Kind::File:
        return LoadFileInto(out, recipe.path, recipe.srgb, recipe.mips);
    case TextureRecipe::Kind::Encoded: {
        int w = 0, h = 0, comp = 0;
        stbi_uc* pixels = stbi_load_from_memory(recipe.bytes.data(),
                                                static_cast<int>(recipe.bytes.size()), &w, &h,
                                                &comp, 4);
        if (!pixels) {
            return false;
        }
        const bool ok = CreateFromPixels(out, pixels, w, h, recipe.srgb);
        stbi_image_free(pixels);
        return ok;
    }
    case TextureRecipe::Kind::Rgba8:
        return CreateFromPixels(out, recipe.bytes.data(), recipe.width, recipe.height,
                                recipe.srgb, recipe.mips);
    }
    return false;
}

int TextureLibrary::RecreateGpu(GraphicsDevice& device)
{
    device_ = &device;
    // プレースホルダは新しい White を共有するので、White を最初に作る。
    // 失敗ログの順序を実行ごとに揃えるため ID 昇順で作る
    std::vector<uint64_t> ids;
    ids.reserve(textures_.size());
    for (const auto& entry : textures_) {
        if (entry.first != white_.value) {
            ids.push_back(entry.first);
        }
    }
    std::sort(ids.begin(), ids.end());
    if (!white_.IsNull() && textures_.contains(white_.value)) {
        ids.insert(ids.begin(), white_.value);
    }

    int failed = 0;
    for (const uint64_t id : ids) {
        Texture& slot = textures_[id];
        const auto recipeIt = recipes_.find(id);
        // 読み込み中 (pending_) はレシピが無く、完了時に PollAsyncLoads が実体へ差し替える
        if (recipeIt != recipes_.end() && !pending_.contains(id)) {
            Texture fresh;
            if (CreateFromRecipe(fresh, recipeIt->second)) {
                slot = std::move(fresh);
                continue;
            }
            const auto nameIt = names_.find(id);
            MYE_LOG_WARN("[device] texture recreation failed, using placeholder: %s",
                         nameIt != names_.end() ? nameIt->second.c_str() : "(unnamed)");
            ++failed;
        }
        if (!MakePlaceholder(slot)) {
            ++failed;
        }
    }
    return failed;
}

AssetID TextureLibrary::White()
{
    if (white_.IsNull()) {
        white_ = CreateSolid("builtin://white", 255, 255, 255, 255);
    }
    return white_;
}

bool TextureLibrary::ReplaceFromFile(AssetID id, const std::wstring& path)
{
    auto it = textures_.find(id.value);
    if (it == textures_.end()) {
        return false;
    }
    // ホットリロードは sRGB を維持 (M38a)。ただし .meta の on/off 指定があれば従う
    // (Import Settings 適用の即時反映経路もここ、M39b)
    importmeta::TextureImportSettings imp;
    importmeta::Resolve(path, imp);
    const bool srgb = (imp.srgb == 1) ? true : (imp.srgb == 2) ? false : it->second.srgb;
    const bool mips = imp.generateMips != 0;
    Texture fresh;
    if (HasDdsExt(path)) {
        if (!LoadDdsInto(fresh, path, srgb)) {
            return false;
        }
        it->second = std::move(fresh);
        ++generations_[id.value];
        pending_.erase(id.value);
        asyncSrgbHints_.erase(id.value);
        SetFileRecipe(recipes_[id.value], path, srgb, mips);
        return true;
    }
    const std::string utf8 = WideToUtf8(path);
    int w = 0, h = 0, comp = 0;
    stbi_uc* pixels = stbi_load(utf8.c_str(), &w, &h, &comp, 4);
    if (!pixels) {
        MYE_LOG_ERROR("texture reload failed: %s (%s)", utf8.c_str(), stbi_failure_reason());
        return false;
    }
    const bool ok = CreateFromPixels(fresh, pixels, w, h, srgb, mips);
    stbi_image_free(pixels);
    if (!ok) {
        return false;
    }
    it->second = std::move(fresh); // AssetID は不変のまま実体を差し替え (spec 8.2)
    ++generations_[id.value];
    pending_.erase(id.value);
    asyncSrgbHints_.erase(id.value);
    SetFileRecipe(recipes_[id.value], path, srgb, mips);
    return true;
}

// ---------------------------------------------------------------- MaterialLibrary

AssetID MaterialLibrary::Register(std::string_view name, const Material& mat)
{
    const AssetID id{ HashStr(name) };
    materials_[id.value] = mat; // 同名は上書き (リロード用)
    names_[id.value].assign(name);
    return id;
}

AssetID MaterialLibrary::RegisterAnonymous(uint64_t key, const Material& mat)
{
    const AssetID id{ key };
    materials_[id.value] = mat;
    // names_ には**入れない** — Enumerate = 参照ピッカーに出さないための唯一の仕掛け (M53)
    return id;
}

Material* MaterialLibrary::Get(AssetID id)
{
    auto it = materials_.find(id.value);
    return (it != materials_.end()) ? &it->second : nullptr;
}

std::vector<AssetEntry> MaterialLibrary::Enumerate() const
{
    return EnumerateNames(names_);
}

AssetID MaterialLibrary::Default(ShaderManager& shaders, TextureLibrary& textures)
{
    if (!default_.IsNull()) {
        return default_;
    }
    Material m;
    m.shader = AssetID{ HashStr("forward_lit") }; // ShaderManager::Load 済み前提
    m.texture = textures.White();
    m.baseColor = { 0.7f, 0.7f, 0.7f, 1.0f };
    (void)shaders;
    default_ = Register("builtin://default_material", m);
    return default_;
}

AssetID MaterialLibrary::HashForPath(const std::wstring& path)
{
    // M30c: 移動/リネーム済みアセットは .meta の GUID がキーになる (未移動は path-hash と同値)
    return AssetID{ assetkey::Resolve(NormalizePathKey(path)) };
}

// JSON オブジェクト → Material。ファイル読み (LoadFromFile) と Inspector のプレビュー
// (MaterialFromJsonText) の**唯一の本体**。フィールドを足すときはここだけ触ること (M53)。
// shaderNameOut/propertiesJsonOut は M79 sub-02 用 (呼び出し側がサーフェス横テーブルを作るために
// 生の shader 名・properties JSON テキストが要る。null 可 = 従来どおり)。
// boundsPaddingOut/doubleSidedOut は M79 sub-06 用。shader が "*.surface" でなくても読む
// (横テーブル側で保持するかどうかは呼び出し側 (LoadFromFile) が isSurface で決める)
static void ParseMaterialJson(const nlohmann::json& root, TextureLibrary& textures,
                              const std::wstring& assetsRoot, Material& m,
                              std::string* shaderNameOut = nullptr,
                              std::string* propertiesJsonOut = nullptr,
                              float* boundsPaddingOut = nullptr, bool* doubleSidedOut = nullptr)
{
    const std::string shaderName = root.value("shader", std::string("forward_lit"));
    m.shader = AssetID{ HashStr(shaderName) };
    if (shaderNameOut) {
        *shaderNameOut = shaderName;
    }
    if (propertiesJsonOut) {
        *propertiesJsonOut = (root.contains("properties") && root["properties"].is_object())
            ? root["properties"].dump()
            : std::string("{}");
    }
    if (boundsPaddingOut) {
        float padding = root.value("boundsPadding", 0.0f);
        if (padding < 0.0f) {
            MYE_LOG_WARN("material boundsPadding %.3f is negative, clamped to 0", padding);
            padding = 0.0f;
        }
        *boundsPaddingOut = padding;
    }
    if (doubleSidedOut) {
        *doubleSidedOut = root.value("doubleSided", false);
    }
    if (root.contains("baseColor") && root["baseColor"].is_array()) {
        const nlohmann::json& c = root["baseColor"];
        float* dst = &m.baseColor.x;
        for (size_t i = 0; i < c.size() && i < 4; ++i) {
            dst[i] = c[i].get<float>();
        }
    }
    m.metallic = root.value("metallic", 0.0f);
    m.roughness = root.value("roughness", 0.5f);
    m.transparent = root.value("transparent", false) ? 1 : 0;
    // M46i: 自己発光。欠損 = 0 = 発光なしなので、既存の .mat.json は挙動不変
    m.emissiveIntensity = root.value("emissive", 0.0f);
    // M67: 反射に映るときの品質クラス。欠損 = 4 (中立) なので既存の .mat.json は挙動不変。
    // ★受理規則は ReflectionClassJson.h の 1 本だけ — Inspector の LoadMaterialEdit も
    //   同じ関数を呼ぶ (M67h)。2 か所に同じ if を書き直すと「Inspector に出る値」と
    //   「描画に効く値」が静かに食い違う
    m.reflectionClass = static_cast<int32_t>(ParseReflectionClassJson(root));
    // シェーディングモデル。欠損 = defaultLit なので既存の .mat.json は挙動不変 (規則は ShadingModelJson.h の 1 本)
    m.shadingModel = ParseShadingModelJson(root);

    // texture/normalMap のサブ参照 (M39a で GUID 化):
    //   数値 = GUID (assetguid::ResolvePath で現在パスへ解決 — リネーム/移動に追従)
    //   文字列 = 従来の assetsRoot 相対パス (後方互換読み)。空文字/0 は「なし」
    auto resolveTex = [&](const char* key, bool srgb) -> AssetID {
        if (!root.contains(key)) {
            return {};
        }
        const nlohmann::json& node = root[key];
        if (node.is_number_unsigned() || node.is_number_integer()) {
            const uint64_t guid = node.get<uint64_t>();
            if (guid == 0) {
                return {};
            }
            const std::wstring full = assetguid::ResolvePath(guid);
            if (full.empty()) {
                MYE_LOG_WARN("material texture guid %llu unresolved",
                             static_cast<unsigned long long>(guid));
                return {};
            }
            return textures.LoadFile(full, srgb);
        }
        if (node.is_string()) {
            const std::string rel = node.get<std::string>();
            if (rel.empty()) {
                return {};
            }
            return textures.LoadFile(assetsRoot + L"\\" + Utf8ToWide(rel), srgb);
        }
        return {};
    };
    // M38a: アルベドは sRGB デコード、ノーマルマップはリニアのまま
    const AssetID baseTex = resolveTex("texture", true);
    m.texture = baseTex.IsNull() ? textures.White() : baseTex;
    m.normalTex = resolveTex("normalMap", false);
}

bool MaterialLibrary::MaterialFromJsonText(std::string_view text, TextureLibrary& textures,
                                           const std::wstring& assetsRoot, Material& out)
{
    nlohmann::json root;
    try {
        root = nlohmann::json::parse(text);
    } catch (const nlohmann::json::exception& ex) {
        MYE_LOG_WARN("material json parse failed: %s", ex.what());
        return false;
    }
    if (!root.is_object()) {
        return false;
    }
    out = Material{};
    ParseMaterialJson(root, textures, assetsRoot, out);
    return true;
}

AssetID MaterialLibrary::LoadFromFile(const std::wstring& path, TextureLibrary& textures,
                                      const std::wstring& assetsRoot)
{
    std::ifstream f(std::filesystem::path(path), std::ios::binary);
    if (!f) {
        return {};
    }
    nlohmann::json root;
    try {
        f >> root;
    } catch (const nlohmann::json::exception& ex) {
        MYE_LOG_WARN("material parse failed: %s (%s)", WideToUtf8(path).c_str(), ex.what());
        return {};
    }

    Material m;
    std::string shaderName;
    std::string propertiesJson;
    float boundsPadding = 0.0f;
    bool doubleSided = false;
    ParseMaterialJson(root, textures, assetsRoot, m, &shaderName, &propertiesJson, &boundsPadding,
                      &doubleSided);

    const AssetID id = HashForPath(path);
    materials_[id.value] = m;

    // M79 sub-02: shader が "*.surface" 短名なら横テーブルを更新する。そうでなければ
    // (以前は surface だったが .mat.json のホットリロードで forward_lit 等へ戻された場合)
    // 古いテーブルを消す — 残すと GetOrBuildSurfaceState が消えたはずのサーフェス扱いを続ける
    static constexpr std::string_view kSurfaceSuffix = ".surface";
    const bool isSurface = shaderName.size() >= kSurfaceSuffix.size()
        && shaderName.compare(shaderName.size() - kSurfaceSuffix.size(), kSurfaceSuffix.size(),
                              kSurfaceSuffix)
            == 0;
    if (isSurface) {
        SurfaceMaterialSource& src = surfaceSources_[id.value];
        src.shaderName = std::move(shaderName);
        src.propertiesJson = std::move(propertiesJson);
        src.assetsRoot = assetsRoot;
        // M79 sub-06: boundsPadding / doubleSided はサーフェスでなければ効かないので、
        // 横テーブルに乗せるのも isSurface のときだけでよい (spec §4.2)
        src.boundsPadding = boundsPadding;
        src.doubleSided = doubleSided;
        src.revision = ++nextSurfaceRevision_;
    } else {
        surfaceSources_.erase(id.value);
        surfaceStates_.erase(id.value);
    }

    std::string name = root.value("name", std::string());
    if (name.empty()) {
        name = WideToUtf8(std::filesystem::path(path).stem().wstring()); // "X.mat.json" -> "X.mat"
        const std::string suf = ".mat";
        if (name.size() > suf.size()
            && name.compare(name.size() - suf.size(), suf.size(), suf) == 0) {
            name.resize(name.size() - suf.size());
        }
    }
    names_[id.value] = name;
    return id;
}

namespace {

// M109: 表面の上書きが元マテリアルから引き継ぐ Properties の名前 (既存の ToonFlat / GrassField と同じ規約)
constexpr const char* kInheritColorName = "_BaseColor";
constexpr const char* kInheritTextureName = "_MainTex";
constexpr const char* kInheritNormalName = "_NormalMap";

// M79 sub-02: Properties の Tex2D 値をビルトイン名として解決する。
// "white" 以外は専用 SRV 未整備 (M78 と同じ既定) なので white へ WARN 付きで落とす
AssetID ResolveSurfaceBuiltinTex(const std::string& name, TextureLibrary& textures)
{
    if (name.empty() || name == "white") {
        return textures.White();
    }
    if (name == "gray" || name == "black" || name == "bump") {
        MYE_LOG_WARN(
            "surface material: Tex2D 既定 '%s' は専用 SRV 未整備のため white にフォールバックします",
            name.c_str());
    } else {
        MYE_LOG_WARN("surface material: 未知の Tex2D ビルトイン名 '%s' (white にフォールバック)",
                     name.c_str());
    }
    return textures.White();
}

// Properties の Tex2D 値 (JSON) をテクスチャの AssetID へ解決する。
// 数値 = GUID (Material の texture/normalMap フィールドと同じ規約)、
// 文字列 = ビルトイン名 / 16 進 GUID (fxstack の Tex2D と同じ規約) / assetsRoot 相対パス。
// どれにも解決できなければ null (呼び出し側がスキーマの既定テクスチャへフォールバックする)
AssetID ResolveSurfaceTexProperty(const nlohmann::json& v, TextureLibrary& textures,
                                  const std::wstring& assetsRoot)
{
    if (v.is_number_unsigned() || v.is_number_integer()) {
        const uint64_t guid = v.get<uint64_t>();
        if (guid == 0) {
            return {};
        }
        const std::wstring full = assetguid::ResolvePath(guid);
        if (full.empty()) {
            MYE_LOG_WARN("surface material texture guid %llu unresolved",
                         static_cast<unsigned long long>(guid));
            return {};
        }
        return textures.LoadFile(full, /*srgb=*/true);
    }
    if (v.is_string()) {
        const std::string s = v.get<std::string>();
        if (s.empty()) {
            return {};
        }
        if (s == "white" || s == "gray" || s == "black" || s == "bump") {
            return ResolveSurfaceBuiltinTex(s, textures);
        }
        char* endp = nullptr;
        const unsigned long long hexVal = std::strtoull(s.c_str(), &endp, 16);
        if (hexVal != 0 && endp != nullptr && *endp == '\0') {
            const std::wstring full = assetguid::ResolvePath(static_cast<uint64_t>(hexVal));
            if (!full.empty()) {
                return textures.LoadFile(full, /*srgb=*/true);
            }
        }
        if (!assetsRoot.empty()) {
            return textures.LoadFile(assetsRoot + L"\\" + Utf8ToWide(s), /*srgb=*/true);
        }
    }
    return {};
}

} // namespace

SurfaceMaterialState* MaterialLibrary::GetOrBuildSurfaceState(AssetID materialId,
                                                              ShaderManager& shaders,
                                                              TextureLibrary& textures,
                                                              GraphicsDevice& device, bool forSprite)
{
    const auto srcIt = surfaceSources_.find(materialId.value);
    if (srcIt == surfaceSources_.end()) {
        surfaceStates_.erase(materialId.value); // 掃除 (surface でなくなった場合)
        return nullptr;
    }
    const SurfaceMaterialSource& src = srcIt->second;

    const AssetID progId = shaders.LoadSurface(src.shaderName);
    SurfaceProgram* prog = shaders.GetSurface(progId);
    // 使い道 (メッシュ / スプライト) に合うエントリを持たないシェーダは、失敗と同じ扱いにする
    // (メッシュ用の描画経路に、色 VS を持たないスプライト専用シェーダを渡さない)
    std::string wrongUseMessage;
    if (prog != nullptr && prog->valid) {
        if (forSprite && !prog->hasSprite) {
            wrongUseMessage = "サーフェス規約: このシェーダはスプライト用 (MyEngineSurfaceSprite.hlsli) ではありません";
        } else if (!forSprite && !prog->hasMesh) {
            wrongUseMessage = "サーフェス規約: このシェーダはスプライト専用で、メッシュのマテリアルには使えません";
        }
    }
    const bool progOk = (prog != nullptr) && prog->valid && wrongUseMessage.empty();
    const uint64_t gen = progOk ? prog->generation : 0;

    SurfaceMaterialState& st = surfaceStates_[materialId.value];
    st.isSurfaceShader = true;
    st.surfaceProgramId = progId;

    // 変化なし (同じ .mat.json 内容 × 同じシェーダ世代) なら再パックしない —
    // これが無いと毎フレーム JSON 再パース + D3DReflect 走査になる
    if (st.ready && progOk && st.builtFromRevision == src.revision
        && st.builtFromGeneration == gen) {
        return &st;
    }

    if (!progOk) {
        const std::string msg = !wrongUseMessage.empty()
            ? wrongUseMessage
            : (prog ? prog->errorMessage : ("surface shader not found: " + src.shaderName));
        if (!st.useErrorFallback || st.errorMessage != msg) {
            // 派生マテリアル (M109) は元の物ごとに増えるので、同じシェーダの同じ失敗は 1 回だけ出す
            bool report = true;
            if (src.isDerived) {
                std::string& lastReported = derivedErrorLogged_[src.shaderName];
                report = lastReported != msg;
                lastReported = msg;
            }
            if (report) {
                MYE_LOG_ERROR("surface material '%s': %s", src.shaderName.c_str(), msg.c_str());
            }
        }
        st.ready = false;
        st.useErrorFallback = true;
        st.errorMessage = msg;
        st.perMaterialCB.clear();
        st.perMaterialGpuCB.Reset();
        st.textures.clear();
        st.builtFromRevision = src.revision;
        st.builtFromGeneration = gen;
        return &st;
    }

    // ---- Properties (作者の /*@MyEngineProperties@*/ スキーマ) に沿って .mat.json の
    //      "properties" を読む。スキーマに無いキーはここで無視する — 元の JSON テキストは
    //      src.propertiesJson にそのまま残るので「値を保持する」契約は自然に満たされる ----
    nlohmann::json propsRoot = nlohmann::json::object();
    if (!src.propertiesJson.empty()) {
        try {
            propsRoot = nlohmann::json::parse(src.propertiesJson);
        } catch (const nlohmann::json::exception&) {
            propsRoot = nlohmann::json::object();
        }
    }

    std::unordered_map<std::string, PropValue> values;
    st.textures.clear();
    for (const PropertySchema& p : prog->propertiesSchema.properties) {
        if (p.name.empty()) {
            continue; // Header 行
        }
        if (p.type == PropType::Tex2D) {
            AssetID texId;
            // M109: 派生マテリアルは元マテリアルのテクスチャを同名の Properties へ引き継ぐ
            // (元に法線マップが無いときは上書き側の値 / 既定のまま)
            if (src.inheritBase && p.name == kInheritTextureName) {
                texId = src.inheritTexture;
            } else if (src.inheritBase && p.name == kInheritNormalName && !src.inheritNormal.IsNull()) {
                texId = src.inheritNormal;
            }
            if (texId.IsNull() && propsRoot.is_object() && propsRoot.contains(p.name)) {
                texId = ResolveSurfaceTexProperty(propsRoot[p.name], textures, src.assetsRoot);
            }
            if (texId.IsNull()) {
                texId = ResolveSurfaceBuiltinTex(p.defaultTex.empty() ? "white" : p.defaultTex,
                                                textures);
            }
            st.textures[p.name] = texId;
            continue;
        }
        if (src.inheritBase && p.name == kInheritColorName
            && (p.type == PropType::Color || p.type == PropType::Vector)) {
            values[p.name] = src.inheritColor; // M109: 元の baseColor (リニア化済み)
            continue;
        }
        if (!propsRoot.is_object() || !propsRoot.contains(p.name)) {
            continue; // 既定値のまま (PackPropertiesReflected が defaultFloat/defaultVec4 を使う)
        }
        const nlohmann::json& v = propsRoot[p.name];
        if (v.is_number()) {
            values[p.name] = v.get<float>();
        } else if (v.is_array() && v.size() == 4) {
            std::array<float, 4> arr{};
            for (size_t i = 0; i < 4; ++i) {
                arr[i] = v[i].is_number() ? v[i].get<float>() : 0.0f;
            }
            values[p.name] = arr;
        }
    }

    // cbuffer 名で MyEnginePerMaterial だけに絞る。絞らないと cbSize が「見た cbuffer の
    // 最大サイズ」になり、MyEnginePerFrame 等の大きい方に引きずられる (review-1 #4)
    std::unordered_map<std::string, ReflectedVarSlot> reflectionVars;
    uint32_t cbSize = 0;
    auto collect = [&](const SurfaceEntryReflection& refl) {
        for (const auto& [varName, var] : refl.vars) {
            if (var.cbufferName != surface::kPerMaterialCB) {
                continue;
            }
            reflectionVars[varName] = { var.offset, var.size };
            cbSize = (std::max)(cbSize, var.cbufSize);
        }
    };
    collect(prog->colorVSReflect);
    collect(prog->colorPSReflect);
    collect(prog->spriteVSReflect);
    collect(prog->spritePSReflect);

    std::vector<std::string> missing;
    PackPropertiesReflected(prog->propertiesSchema, values, reflectionVars, cbSize,
                           st.perMaterialCB, &missing);
    for (const std::string& missingName : missing) {
        MYE_LOG_WARN("surface material '%s': property '%s' not found in MyEnginePerMaterial "
                     "(or size mismatch)",
                     src.shaderName.c_str(), missingName.c_str());
    }

    // ---- GPU 側 CB (サイズが変わったときだけ作り直す。中身は毎回書き直す) ----
    if (!st.perMaterialCB.empty()) {
        bool needCreate = (st.perMaterialGpuCB.Get() == nullptr);
        if (!needCreate) {
            D3D11_BUFFER_DESC desc = {};
            st.perMaterialGpuCB->GetDesc(&desc);
            needCreate = desc.ByteWidth != static_cast<UINT>(st.perMaterialCB.size());
        }
        if (needCreate) {
            D3D11_BUFFER_DESC bd = {};
            bd.ByteWidth = static_cast<UINT>(st.perMaterialCB.size());
            bd.Usage = D3D11_USAGE_DYNAMIC;
            bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            st.perMaterialGpuCB.Reset();
            device.Device()->CreateBuffer(&bd, nullptr, st.perMaterialGpuCB.GetAddressOf());
        }
        if (st.perMaterialGpuCB.Get() != nullptr) {
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            if (SUCCEEDED(device.Context()->Map(st.perMaterialGpuCB.Get(), 0,
                                               D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                std::memcpy(mapped.pData, st.perMaterialCB.data(), st.perMaterialCB.size());
                device.Context()->Unmap(st.perMaterialGpuCB.Get(), 0);
            }
        }
    } else {
        st.perMaterialGpuCB.Reset();
    }

    st.ready = true;
    st.useErrorFallback = false;
    st.errorMessage.clear();
    st.builtFromRevision = src.revision;
    st.builtFromGeneration = gen;
    if (src.isDerived) {
        derivedErrorLogged_.erase(src.shaderName); // 直ったら、次に壊れたときまた 1 回出せるように
    }
    return &st;
}

void MaterialLibrary::ReleaseGpu()
{
    for (auto& entry : surfaceStates_) {
        SurfaceMaterialState& st = entry.second;
        st.perMaterialGpuCB.Reset();
        // revision は 1 から振られる (nextSurfaceRevision_) ので 0 は不一致 = 次の
        // GetOrBuildSurfaceState が必ず再パックして CB を作り直す
        st.builtFromRevision = 0;
    }
}

const std::string* MaterialLibrary::SurfaceShaderName(AssetID materialId) const
{
    const auto it = surfaceSources_.find(materialId.value);
    return it == surfaceSources_.end() ? nullptr : &it->second.shaderName;
}

float MaterialLibrary::GetSurfaceBoundsPadding(AssetID materialId) const
{
    const auto it = surfaceSources_.find(materialId.value);
    return it != surfaceSources_.end() ? it->second.boundsPadding : 0.0f;
}

bool MaterialLibrary::GetSurfaceDoubleSided(AssetID materialId) const
{
    const auto it = surfaceSources_.find(materialId.value);
    return it != surfaceSources_.end() && it->second.doubleSided;
}

// ---------------------------------------------------------------- M109 表面の上書きの派生マテリアル

namespace {

// 上書きの Properties (PropValue) を GetOrBuildSurfaceState が読む "properties" の JSON へ変換する
std::string PropertiesToJsonText(const std::unordered_map<std::string, PropValue>& properties)
{
    nlohmann::json j = nlohmann::json::object();
    for (const auto& [name, value] : properties) {
        if (const float* scalar = std::get_if<float>(&value)) {
            j[name] = *scalar;
        } else if (const auto* vec = std::get_if<std::array<float, 4>>(&value)) {
            j[name] = nlohmann::json::array({ (*vec)[0], (*vec)[1], (*vec)[2], (*vec)[3] });
        } else if (const std::string* text = std::get_if<std::string>(&value)) {
            j[name] = *text;
        }
    }
    return j.dump();
}

} // namespace

uint64_t SurfaceOverrideFingerprint(const SurfaceOverrideParams& params)
{
    uint64_t h = HashStr(params.shaderName);
    const uint8_t flags = static_cast<uint8_t>((params.inheritBase ? 1 : 0)
                                               | (params.forceTransparent ? 2 : 0)
                                               | (params.doubleSided ? 4 : 0));
    h = HashCombine(h, flags);
    h = HashBytes(&params.boundsPadding, sizeof(params.boundsPadding), h);
    h = HashBytes(params.assetsRoot.data(), params.assetsRoot.size() * sizeof(wchar_t), h);
    // unordered_map の走査順は未規定なので、名前順に並べてから畳む
    std::vector<const std::pair<const std::string, PropValue>*> sorted;
    sorted.reserve(params.properties.size());
    for (const auto& kv : params.properties) {
        sorted.push_back(&kv);
    }
    std::sort(sorted.begin(), sorted.end(), [](const auto* a, const auto* b) { return a->first < b->first; });
    for (const auto* kv : sorted) {
        h = HashStr(kv->first, h);
        h = HashCombine(h, static_cast<uint64_t>(kv->second.index()));
        if (const float* scalar = std::get_if<float>(&kv->second)) {
            h = HashBytes(scalar, sizeof(float), h);
        } else if (const auto* vec = std::get_if<std::array<float, 4>>(&kv->second)) {
            h = HashBytes(vec->data(), sizeof(float) * 4, h);
        } else if (const std::string* text = std::get_if<std::string>(&kv->second)) {
            h = HashStr(*text, h);
        }
    }
    return h;
}

AssetID MaterialLibrary::AcquireDerivedSurface(uint32_t owner, uint64_t renderSerial, uint64_t key,
                                               uint64_t paramsFingerprint, AssetID baseMaterial,
                                               const SurfaceOverrideParams& params)
{
    const auto baseIt = materials_.find(baseMaterial.value);
    if (baseIt == materials_.end()) {
        return {};
    }
    const Material base = baseIt->second; // materials_ へ足す前に控える
    const AssetID id{ key };

    const auto recIt = derived_.find(key);
    if (recIt != derived_.end() && recIt->second.paramsFingerprint == paramsFingerprint
        && std::memcmp(&recIt->second.base, &base, sizeof(Material)) == 0
        && surfaceSources_.find(key) != surfaceSources_.end()) {
        recIt->second.owner = owner;
        recIt->second.lastRenderSerial = renderSerial;
        return id; // 変わっていない: 作り直さない (毎フレームの JSON 再パースと CB 再パックを避ける)
    }

    Material derived = base;
    derived.shader = AssetID{ HashStr(params.shaderName) };
    derived.transparent = (base.transparent != 0 || params.forceTransparent) ? 1 : 0;
    RegisterAnonymous(key, derived);

    SurfaceMaterialSource& src = surfaceSources_[key];
    src.shaderName = params.shaderName;
    src.propertiesJson = PropertiesToJsonText(params.properties);
    src.assetsRoot = params.assetsRoot;
    src.boundsPadding = params.boundsPadding;
    src.doubleSided = params.doubleSided;
    src.isDerived = true;
    src.inheritBase = params.inheritBase;
    // Properties の Color はシェーダへ値そのまま (リニア扱い) で渡る。元の baseColor は authored の sRGB なので、
    // 元の物の gBaseColor と同じリニア値にして 1 回だけ変換する (二重変換しない)
    const DirectX::XMFLOAT4 linear = SrgbToLinear(base.baseColor);
    src.inheritColor = { linear.x, linear.y, linear.z, linear.w };
    src.inheritTexture = base.texture;
    src.inheritNormal = base.normalTex;
    src.revision = ++nextSurfaceRevision_; // GetOrBuildSurfaceState が再パックする

    DerivedSurfaceRecord& rec = derived_[key];
    rec.owner = owner;
    rec.lastRenderSerial = renderSerial;
    rec.paramsFingerprint = paramsFingerprint;
    rec.base = base;
    return id;
}

void MaterialLibrary::SweepDerivedSurfaces(uint32_t owner, uint64_t renderSerial)
{
    for (auto it = derived_.begin(); it != derived_.end();) {
        if (it->second.owner == owner && it->second.lastRenderSerial != renderSerial) {
            materials_.erase(it->first);
            surfaceSources_.erase(it->first);
            surfaceStates_.erase(it->first);
            it = derived_.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace mye
