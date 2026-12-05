#include "Engine/Engine/Asset/FbxLoader.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

#include "Engine/Core/Asset/AssetKeyResolver.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Util/Hash.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Diagnostics/Profiler.h"
#include "Engine/Engine/Asset/CookedCache.h"
#include "Engine/Engine/Asset/ModelCook.h"
#include "Engine/Engine/Scene/GameObject.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Shader/ShaderManager.h"

#include "ufbx/ufbx.h"

using namespace DirectX;

namespace mye::FbxLoader {
namespace {

struct LoadContext {
    Scene* scene = nullptr;
    RenderResources* resources = nullptr;
    const ufbx_scene* fbx = nullptr; // アニメーションスタックの走査に要る (P4)
    GameObject modelRoot;            // スキンメッシュを恒等 transform で置く先 (P4-5)
    // AssetID 用キーの接頭辞 "guid://<16hex>" (M74a、assetkey::SubAssetKeyPrefix)。
    // ★絶対パスを入れない — シーンに保存した ID がチェックアウト先に依存する
    std::string keyPrefix;
    std::wstring baseDir; // 外部テクスチャの解決基準
    AssetID shaderId;
    std::vector<uint32_t> diagnosedMats; // 診断ログを出し終えたマテリアルの element_id
    size_t resolvedTextures = 0;         // 診断用 (解決できたテクスチャ数)
    size_t skinCount = 0;
    size_t clipCount = 0;
    // 同一メッシュを複数ノードがインスタンス化しているときに skin を作り直さないためのキャッシュ
    struct SkinCacheEntry {
        uint32_t meshId;
        AssetID id;
        std::string key; // SkinnedModelLibrary の登録名 (クックにメッシュとの結び付きを書くのに使う)
    };
    std::vector<SkinCacheEntry> skinCache;
    // 非 null なら各 Register サイトが登録内容を追記する (M51b クックの sink)
    ModelCook::ModelCookData* cook = nullptr;
    // .meta の LOD 設定 (段なしが既定)。メッシュ登録のたびに段を作る
    importmeta::ModelLodSettings lodSettings;
};

// ufbx_vec3 → XMFLOAT3。左手系への変換は ufbx 側で完了済み (MakeOpts を参照)
XMFLOAT3 ToXm(ufbx_vec3 v)
{
    return { static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) };
}

std::string StrOf(ufbx_string s)
{
    return std::string(s.data, s.length);
}

// ufbx_matrix (列優先 3x4、列ベクトル規約) → 行ベクトル規約の XMFLOAT4X4。最終行を補って転置するだけ。
// 左手系変換は ufbx 側で完了しているので Z 反転は掛けない (glTF 側の FlipZMatrix とは規約が異なる)
XMFLOAT4X4 ToXm4x4(const ufbx_matrix& m)
{
    return XMFLOAT4X4(static_cast<float>(m.cols[0].x), static_cast<float>(m.cols[0].y),
                      static_cast<float>(m.cols[0].z), 0.0f, static_cast<float>(m.cols[1].x),
                      static_cast<float>(m.cols[1].y), static_cast<float>(m.cols[1].z), 0.0f,
                      static_cast<float>(m.cols[2].x), static_cast<float>(m.cols[2].y),
                      static_cast<float>(m.cols[2].z), 0.0f, static_cast<float>(m.cols[3].x),
                      static_cast<float>(m.cols[3].y), static_cast<float>(m.cols[3].z), 1.0f);
}

// FBX が書き出し元 OS の区切りをそのまま持つことがあるので Windows 側に正規化する
std::string NormalizeSeps(std::string s)
{
    for (char& c : s) {
        if (c == '/') {
            c = '\\';
        }
    }
    return s;
}

std::string BaseNameOf(const std::string& p)
{
    const size_t sep = p.find_last_of("/\\");
    return (sep == std::string::npos) ? p : p.substr(sep + 1);
}

std::string LowerExtOf(const std::string& p)
{
    const size_t dot = p.find_last_of('.');
    if (dot == std::string::npos) {
        return {};
    }
    std::string ext = p.substr(dot);
    for (char& c : ext) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return ext;
}

// stb_image (GpuResources.cpp の stbi_load) が読めない形式。案内を具体的に出すために判定する
bool IsUnsupportedImageExt(const std::string& ext)
{
    return ext == ".tif" || ext == ".tiff" || ext == ".exr";
}

const char* TextureTypeName(ufbx_texture_type t)
{
    switch (t) {
    case UFBX_TEXTURE_FILE:
        return "file";
    case UFBX_TEXTURE_LAYERED:
        return "layered";
    case UFBX_TEXTURE_PROCEDURAL:
        return "procedural";
    case UFBX_TEXTURE_SHADER:
        return "shader";
    default:
        return "unknown";
    }
}

// ジオメトリックトランスフォーム用の合成ノードに付ける名前 (Hierarchy 上の識別用)
constexpr char kGeoHelperName[] = "geo";

// ufbx シーンを左手系 Y-up + メートル単位に正規化して読み込む共通オプション。
// 背景: docs/history/engine-core.md「FbxLoader.cpp — ufbx の読み込みオプションとスキンの規約」
// ★handedness_conversion_axis は明示的に Z を指定する (既定の NONE はルートスケール -1 に押し込み、
//   ノードのスケールが負になって破綻する)。巻き順も ufbx が反転する。
// ★glTF ローダ (ModelLoader.cpp) は手動 Z 反転で規約が別。どちらかを触るときは両方を確認すること。
// ★ジオメトリックトランスフォーム (pivot) は ufbx のヘルパーノードに任せる。頂点にベイクすると
//   メッシュ AssetID キー (ノードを含まない) が複数インスタンス間で衝突して後勝ち上書きされる
ufbx_load_opts MakeOpts()
{
    ufbx_load_opts opts = {};
    opts.target_axes = ufbx_axes_left_handed_y_up;
    opts.handedness_conversion_axis = UFBX_MIRROR_AXIS_Z;
    opts.target_unit_meters = 1.0f;
    opts.space_conversion = UFBX_SPACE_CONVERSION_ADJUST_TRANSFORMS;
    opts.generate_missing_normals = true;
    opts.geometry_transform_handling = UFBX_GEOMETRY_TRANSFORM_HANDLING_HELPER_NODES;
    opts.geometry_transform_helper_name.data = kGeoHelperName;
    opts.geometry_transform_helper_name.length = sizeof(kGeoHelperName) - 1;
    // ★非標準の継承モード (FBX の InheritType) は ufbx 側に補正させる (COMPENSATE)。既定の PRESERVE は
    //   素朴な親チェーン積 (Skeleton.cpp の JointGlobalFromLocals) では再現できず、Mixamo のリグ
    //   (Hips 以下が全て eInheritRrs + cm 単位) は Spine より下が原点へ潰れる。
    //   親のスケールが 1 なら恒等。スケールが非一様 / アニメする場合だけヘルパーノードが増え、
    //   kMaxBones=128 を圧迫する
    opts.inherit_mode_handling = UFBX_INHERIT_MODE_HANDLING_COMPENSATE;
    return opts;
}

// メッシュのマテリアルパートを頂点バッファ化する。★ここでノード変換を掛けない (頂点はノード非依存 =
// 同一メッシュの複数インスタンスでキーが衝突しない)。skin が非 null ならボーンインデックス / ウェイトも
// 詰める。ウェイトは論理頂点単位なので mesh->vertex_position.indices で引き直す
AssetID LoadMeshPart(LoadContext& lc, const ufbx_mesh* mesh, const ufbx_mesh_part* part,
                     const ufbx_skin_deformer* skin, const char* key)
{
    if (part->num_triangles == 0) {
        return {};
    }
    bool indexOverflow = false;
    std::vector<MeshVertex> vertices;
    std::vector<uint32_t> indices;
    vertices.reserve(part->num_triangles * 3);
    indices.reserve(part->num_triangles * 3);

    std::vector<uint32_t> triIx(mesh->max_face_triangles * 3);
    for (size_t fi = 0; fi < part->face_indices.count; ++fi) {
        const ufbx_face face = mesh->faces.data[part->face_indices.data[fi]];
        const uint32_t numTri = ufbx_triangulate_face(triIx.data(), triIx.size(), mesh, face);
        for (uint32_t c = 0; c < numTri * 3; ++c) {
            const uint32_t corner = triIx[c];
            const ufbx_vec3 p = ufbx_get_vertex_vec3(&mesh->vertex_position, corner);
            const ufbx_vec3 n = mesh->vertex_normal.exists
                                    ? ufbx_get_vertex_vec3(&mesh->vertex_normal, corner)
                                    : ufbx_vec3{ 0, 1, 0 };
            ufbx_vec2 uv = mesh->vertex_uv.exists ? ufbx_get_vertex_vec2(&mesh->vertex_uv, corner)
                                                  : ufbx_vec2{ 0, 0 };
            MeshVertex mv;
            mv.position = ToXm(p);
            mv.normal = ToXm(n);
            // FBX の UV 原点は左下 → D3D の左上へ V 反転
            mv.uv = { static_cast<float>(uv.x), 1.0f - static_cast<float>(uv.y) };
            if (skin) {
                const uint32_t vi = mesh->vertex_position.indices.data[corner];
                if (vi < skin->vertices.count) {
                    const ufbx_skin_vertex sv = skin->vertices.data[vi];
                    // ufbx はウェイト降順ソート済み (ufbx.h:1955-1957) なので先頭 4 本が最良近似
                    const uint32_t take = sv.num_weights < 4 ? sv.num_weights : 4;
                    float w[4] = { 0, 0, 0, 0 };
                    float sum = 0.0f;
                    for (uint32_t k = 0; k < take; ++k) {
                        const ufbx_skin_weight sw = skin->weights.data[sv.weight_begin + k];
                        // boneIndices は uint8 (GpuResources.h) — 256 本以上は表現できない。
                        // kMaxBones=128 の範囲なら到達しないが、黙って化けないようガードする
                        if (sw.cluster_index > 255) {
                            indexOverflow = true;
                            continue;
                        }
                        mv.boneIndices[k] = static_cast<uint8_t>(sw.cluster_index);
                        w[k] = static_cast<float>(sw.weight);
                        sum += w[k];
                    }
                    // 正規化は必須 (ufbx.h:1958 「not guaranteed to be normalized」)。
                    // 5 本目以降を捨てた分の目減りもここで吸収される
                    if (sum > 1e-6f) {
                        for (float& v : w) {
                            v /= sum;
                        }
                    }
                    mv.boneWeights = { w[0], w[1], w[2], w[3] };
                }
            }
            vertices.push_back(mv);
            indices.push_back(static_cast<uint32_t>(indices.size()));
        }
    }
    if (indexOverflow) {
        MYE_LOG_WARN("FBX skin: cluster index >= 256 のウェイトを破棄しました (%s)", key);
    }
    // 巻き順は ufbx が左手系変換時に反転済み (MakeOpts を参照)
    return ModelCook::RegisterMeshWithLods(*lc.resources, lc.cook, key, vertices, indices, lc.lodSettings);
}

// FBX のテクスチャ参照を AssetID に解決する。解決順は レイヤード/シェーダの展開 → 埋め込みコンテンツ →
// 外部ファイル → フォールバック探索。解決できなければ空 ID を返し、試したパスを WARN に出す
AssetID ResolveTexture(LoadContext& lc, const ufbx_texture* tex, bool srgb, const char* slot,
                       const char* matName)
{
    if (!tex) {
        return {};
    }
    // 1. レイヤード / シェーダテクスチャを実ファイルへ展開。file_textures は FILE 型なら
    //    自分自身を含む (ufbx.h:2944) ので、この 1 本で LAYERED/SHADER の両方に対応できる
    const ufbx_texture* file = tex;
    if (file->type != UFBX_TEXTURE_FILE) {
        if (tex->file_textures.count == 0) {
            MYE_LOG_WARN("FBX texture unresolved: material '%s' slot '%s' は %s テクスチャで"
                         "ファイル実体を持たない",
                         matName, slot, TextureTypeName(tex->type));
            return {};
        }
        file = tex->file_textures.data[0];
    }

    // 2. 埋め込みコンテンツ (Embed Media) を優先。FBX では非常に一般的で White 化の最有力原因。
    //    キーは glTF 側 (ModelLoader.cpp) に倣いパス + element_id でモデル内一意にする
    if (file->content.size > 0) {
        char texKey[512];
        snprintf(texKey, sizeof(texKey), "%s#tex:%u", lc.keyPrefix.c_str(), file->element_id);
        const AssetID id =
            lc.resources->textures.CreateFromEncoded(texKey, file->content.data, file->content.size, srgb);
        if (!id.IsNull()) {
            ++lc.resolvedTextures;
            if (lc.cook) {
                lc.cook->AddTexture(0, srgb, texKey, {}, file->content.data, file->content.size);
            }
            return id;
        }
        // デコード失敗 (stb 非対応の埋め込み形式) は外部ファイル探索へフォールバックする
    }

    // 3-4. 外部ファイル → フォールバック探索。ufbx の filename は既に FBX のディレクトリ基準で
    //      解決済みなので、それが外れたときだけ書き出し元とのフォルダ構成差を救いにいく
    std::vector<std::wstring> tried;
    auto tryPath = [&](const std::wstring& p) -> AssetID {
        if (p.empty()) {
            return {};
        }
        for (const std::wstring& t : tried) {
            if (t == p) {
                return {}; // 同一パスの再試行は無駄なので省く
            }
        }
        tried.push_back(p);
        std::error_code ec;
        if (!std::filesystem::exists(p, ec)) {
            return {};
        }
        const AssetID loaded = lc.resources->textures.LoadFile(p, srgb);
        if (!loaded.IsNull() && lc.cook) {
            lc.cook->AddTexture(1, srgb, {}, p, nullptr, 0);
        }
        return loaded;
    };

    const std::string fileName = NormalizeSeps(StrOf(file->filename));
    const std::string relName = NormalizeSeps(StrOf(file->relative_filename));
    const std::string baseName = BaseNameOf(!fileName.empty() ? fileName : relName);

    AssetID id = tryPath(Utf8ToWide(fileName));
    if (id.IsNull() && !fileName.empty() && std::filesystem::path(fileName).is_relative()) {
        id = tryPath(lc.baseDir + L"\\" + Utf8ToWide(fileName));
    }
    if (id.IsNull() && !baseName.empty()) {
        id = tryPath(lc.baseDir + L"\\" + Utf8ToWide(baseName));
    }
    if (id.IsNull() && !baseName.empty()) {
        id = tryPath(lc.baseDir + L"\\textures\\" + Utf8ToWide(baseName));
    }
    if (id.IsNull() && !relName.empty()) {
        id = tryPath(lc.baseDir + L"\\" + Utf8ToWide(relName));
    }
    if (!id.IsNull()) {
        ++lc.resolvedTextures;
        return id;
    }

    // 5-6. 診断。どのマテリアルのどのスロットが、どのパスを試して駄目だったかを残す
    std::string detail;
    for (const std::wstring& t : tried) {
        detail += "\n    " + WideToUtf8(t);
    }
    if (detail.empty()) {
        detail = "\n    (ファイル名が空)";
    }
    if (IsUnsupportedImageExt(LowerExtOf(baseName))) {
        MYE_LOG_WARN("FBX texture unresolved: material '%s' slot '%s' の '%s' は非対応形式です。"
                     "png / tga / dds に変換してください",
                     matName, slot, baseName.c_str());
        return {};
    }
    MYE_LOG_WARN("FBX texture unresolved: material '%s' slot '%s' (埋め込みなし)。試したパス:%s",
                 matName, slot, detail.c_str());
    return {};
}

// テクスチャが接続されていて有効なら返す。★has_value はテクスチャの有無と無関係に真になりうるので、
// スロットの判定に使わない
const ufbx_texture* EnabledTexture(const ufbx_material_map& map)
{
    return (map.texture && map.texture_enabled) ? map.texture : nullptr;
}

// 同一マテリアルは複数のパート / 複数のインスタンスから参照されるため、素直に出すと
// 同じ診断行が何度も並ぶ。マテリアル単位で最初の 1 回だけ出す。
bool ShouldDiagnose(LoadContext& lc, const ufbx_material* mat)
{
    for (const uint32_t id : lc.diagnosedMats) {
        if (id == mat->element_id) {
            return false;
        }
    }
    lc.diagnosedMats.push_back(mat->element_id);
    return true;
}

// マテリアルの不透明度 (0=透明 1=不透明) を求める。pbr.opacity があれば最優先。FBX 組み込みの
// Lambert / Phong は TransparencyFactor → pbr.transmission_factor / TransparentColor →
// pbr.transmission_color に入る。
// ★factor だけで判定しない: Maya 系は不透明なマテリアルにも TransparencyFactor=1 を書く。色が
//   書かれていれば「最も透過するチャンネル」を倍率として掛け、黒を不透明として扱う
float ComputeOpacity(const ufbx_material* mat)
{
    if (mat->pbr.opacity.has_value) {
        return static_cast<float>(mat->pbr.opacity.value_real);
    }
    if (!mat->pbr.transmission_factor.has_value) {
        return 1.0f;
    }
    float transmission = static_cast<float>(mat->pbr.transmission_factor.value_real);
    if (mat->pbr.transmission_color.has_value) {
        const ufbx_vec3 c = mat->pbr.transmission_color.value_vec3;
        // 赤ガラスのような有色透過を輝度で潰さないよう最大チャンネルを採る
        double maxChannel = c.x > c.y ? c.x : c.y;
        maxChannel = maxChannel > c.z ? maxChannel : c.z;
        transmission *= static_cast<float>(maxChannel);
    }
    return 1.0f - transmission;
}

AssetID LoadMaterial(LoadContext& lc, const ufbx_material* mat, const ufbx_mesh* mesh,
                     const char* key)
{
    Material m;
    m.shader = lc.shaderId;
    m.texture = lc.resources->textures.White();
    if (!mat) {
        if (lc.cook) {
            lc.cook->AddMaterial(key, m);
        }
        return lc.resources->materials.Register(key, m);
    }
    const std::string matName = StrOf(mat->name);
    const bool diag = ShouldDiagnose(lc, mat);

    const ufbx_material_map& bc = mat->pbr.base_color;
    if (bc.has_value) {
        m.baseColor = { static_cast<float>(bc.value_vec4.x), static_cast<float>(bc.value_vec4.y),
                        static_cast<float>(bc.value_vec4.z), static_cast<float>(bc.value_vec4.w) };
    }
    // DiffuseFactor (pbr.base_factor)。無視するとファクタ < 1 のマテリアルが明るすぎる。
    // シェーダはベースカラーをテクスチャに乗算するので rgb に畳み込んでよい
    if (mat->pbr.base_factor.has_value) {
        const float bf = static_cast<float>(mat->pbr.base_factor.value_real);
        m.baseColor.x *= bf;
        m.baseColor.y *= bf;
        m.baseColor.z *= bf;
    }
    if (mat->pbr.metalness.has_value) {
        m.metallic = static_cast<float>(mat->pbr.metalness.value_real);
    } else if (diag) {
        // Lambert / Phong には metalness が無い。specular からの憶測変換はせず既定値のままにする
        MYE_LOG_INFO("FBX material '%s': シェーディングモデル '%s' は metalness を持たないため "
                     "metallic は既定値 (%.2f) です",
                     matName.c_str(), StrOf(mat->shading_model_name).c_str(),
                     static_cast<double>(m.metallic));
    }
    if (mat->pbr.roughness.has_value) {
        m.roughness = static_cast<float>(mat->pbr.roughness.value_real);
    }

    // 自己発光 (M46i)。エンジンの Material は スカラー強度 × baseColor なので、emission_color は
    // 明るさだけを最大成分で拾う
    {
        const ufbx_material_map& em = mat->pbr.emission_color;
        const double emFactor =
            mat->pbr.emission_factor.has_value ? mat->pbr.emission_factor.value_real : 1.0;
        const double peak = std::max({ em.value_vec3.x, em.value_vec3.y, em.value_vec3.z });
        const double intensity = emFactor * peak;
        if (intensity > 0.0) {
            m.emissiveIntensity = static_cast<float>(intensity);
            if (diag) {
                MYE_LOG_INFO("FBX material '%s': emissive を強度 %.3f として取り込みました "
                             "(発光色は baseColor に従います)",
                             matName.c_str(), intensity);
            }
        }
    }

    // 半透明。ForwardPath / DeferredPath の半透明キューに乗せる
    const float opacity = ComputeOpacity(mat);
    m.baseColor.w *= opacity;
    if (m.baseColor.w < 0.999f) {
        m.transparent = 1;
        if (diag) {
            MYE_LOG_INFO("FBX material '%s': 半透明 (alpha=%.3f) として読み込みました",
                         matName.c_str(), static_cast<double>(m.baseColor.w));
        }
    }

    // ベースカラー。texture_enabled が false のマップはテクスチャを無視する (ufbx.h:2311)。
    // Phong/Lambert は ufbx が pbr へマップするが、拾えないケースに備えて fbx 側も見る
    const ufbx_texture* tex = EnabledTexture(bc);
    if (!tex) {
        tex = EnabledTexture(mat->fbx.diffuse_color);
    }
    if (tex) {
        // ベースカラーは _SRGB でロード (M38a)
        const AssetID texId = ResolveTexture(lc, tex, /*srgb=*/true, "base_color", matName.c_str());
        if (!texId.IsNull()) {
            m.texture = texId;
        }
    }

    // ノーマルマップ。頂点タンジェントは不要 (common.hlsli の PerturbNormal が導関数から基底を作る)。
    // bump スロットは最後の手段 (接空間ノーマルとハイトマップのどちらが入っているか区別できない)
    const ufbx_texture* nrm = EnabledTexture(mat->pbr.normal_map);
    const char* nrmSlot = "normal_map";
    if (!nrm) {
        nrm = EnabledTexture(mat->fbx.normal_map);
    }
    if (!nrm) {
        nrm = EnabledTexture(mat->fbx.bump);
        if (nrm) {
            nrmSlot = "bump";
            if (diag) {
                MYE_LOG_WARN("FBX material '%s': bump スロットを接空間ノーマルマップとして"
                             "解釈します。ハイトマップの場合は陰影が破綻します",
                             matName.c_str());
            }
        }
    }
    if (nrm) {
        // ノーマルマップは色ではないのでリニア (srgb=false) で読む (M38a)
        const AssetID nrmId = ResolveTexture(lc, nrm, /*srgb=*/false, nrmSlot, matName.c_str());
        if (!nrmId.IsNull()) {
            m.normalTex = nrmId;
        }
    }

    if (diag) {
        // 第 2 UV セットはメッシュ分割が必要なので据え置き (WARN のみ)
        if (mesh && mesh->uv_sets.count > 1) {
            const ufbx_string set0 = mesh->uv_sets.data[0].name;
            for (const ufbx_texture* t : { tex, nrm }) {
                if (!t || t->uv_set.length == 0) {
                    continue;
                }
                if (t->uv_set.length != set0.length ||
                    memcmp(t->uv_set.data, set0.data, set0.length) != 0) {
                    MYE_LOG_WARN("FBX material '%s': テクスチャが UV セット '%s' を参照して"
                                 "いますが、第 1 セット '%s' のみ対応のため UV がずれます",
                                 matName.c_str(), StrOf(t->uv_set).c_str(), StrOf(set0).c_str());
                }
            }
        }
    }
    if (lc.cook) {
        lc.cook->AddMaterial(key, m);
    }
    return lc.resources->materials.Register(key, m);
}

// FBX の skin deformer → SkinnedModel (スケルトン + 全クリップ) を構築・登録する。
// glTF 側の ModelLoader::LoadSkin と同じ成果物を作るが、親チェーンの規約が異なる。
// ★ジョイント配列 = クラスタ列 + その祖先ノードの閉包。FBX のスキニングはボーンの完全な
//   node_to_world を前提にするので、ジョイント集合内だけで親を辿ると Armature やユニット変換が抜ける。
//   メッシュ側は world 恒等のまま。クラスタは配列の先頭に並べるので
//   `ufbx_skin_weight.cluster_index` がそのままジョイント index として使える
AssetID LoadSkin(LoadContext& lc, const ufbx_mesh* mesh, const ufbx_skin_deformer* skin, std::string& outKey)
{
    std::vector<const ufbx_node*> nodes; // ジョイント index → ufbx ノード
    nodes.reserve(skin->clusters.count + 4);
    for (size_t c = 0; c < skin->clusters.count; ++c) {
        nodes.push_back(skin->clusters.data[c]->bone_node); // 壊れた接続では null になりうる
    }
    // 祖先の閉包 (ルートノードまで)。nodes は伸びるので index ループで回す
    for (size_t i = 0; i < nodes.size(); ++i) {
        for (const ufbx_node* p = nodes[i] ? nodes[i]->parent : nullptr; p; p = p->parent) {
            if (std::find(nodes.begin(), nodes.end(), p) == nodes.end()) {
                nodes.push_back(p);
            }
        }
    }

    SkinnedModel model;
    model.joints.resize(nodes.size());
    for (size_t j = 0; j < nodes.size(); ++j) {
        SkeletonJoint& out = model.joints[j];
        if (j < skin->clusters.count) {
            // ufbx 公式が "Prefer geometry_to_bone in most use cases!" と明記している通り
            // これが inverse-bind (メッシュ空間 → ボーンのバインド局所空間) にあたる
            out.inverseBind = ToXm4x4(skin->clusters.data[j]->geometry_to_bone);
        }
        const ufbx_node* n = nodes[j];
        if (!n) {
            continue; // bone_node が無いクラスタ: バインドポーズ恒等で index だけ確保する
        }
        out.name = StrOf(n->name); // 部位ソケットの joint 名参照 (M48a)
        if (n->parent) {
            const auto it = std::find(nodes.begin(), nodes.end(), n->parent);
            if (it != nodes.end()) {
                out.parent = static_cast<int32_t>(it - nodes.begin());
            }
        }
        // 左手系変換は ufbx 側で完了済み (MakeOpts) なのでそのまま写す
        const ufbx_transform& lt = n->local_transform;
        out.bindT = { static_cast<float>(lt.translation.x), static_cast<float>(lt.translation.y),
                      static_cast<float>(lt.translation.z) };
        out.bindR = { static_cast<float>(lt.rotation.x), static_cast<float>(lt.rotation.y),
                      static_cast<float>(lt.rotation.z), static_cast<float>(lt.rotation.w) };
        out.bindS = { static_cast<float>(lt.scale.x), static_cast<float>(lt.scale.y),
                      static_cast<float>(lt.scale.z) };
    }

    // アニメーションは ufbx_bake_anim を使う (Euler 回転順 / pre-post rotation / ピボット / 合成レイヤを
    // 解決した線形補間 TRS キー = エンジンの JointTrack とそのまま対応する)
    ufbx_bake_opts bopts = {};
    bopts.resample_rate = 60.0;      // エンジンの固定 60Hz tick に合わせる
    bopts.minimum_sample_rate = 60.0; // 既に 60Hz 以上のキーは二重リサンプルしない
    bopts.trim_start_time = true;     // キー時刻を 0 起点へ (ComputeBonePalette は 0..duration で引く)
    for (size_t si = 0; si < lc.fbx->anim_stacks.count; ++si) {
        const ufbx_anim_stack* stack = lc.fbx->anim_stacks.data[si];
        ufbx_error berr;
        ufbx_baked_anim* baked = ufbx_bake_anim(lc.fbx, stack->anim, &bopts, &berr);
        if (!baked) {
            MYE_LOG_WARN("FBX anim bake failed: stack '%s' (%s)", StrOf(stack->name).c_str(),
                         StrOf(berr.description).c_str());
            continue;
        }
        SkeletalClip clip;
        clip.name = StrOf(stack->name);
        clip.duration = static_cast<float>(baked->playback_duration);
        clip.tracks.resize(nodes.size());
        for (size_t bi = 0; bi < baked->nodes.count; ++bi) {
            const ufbx_baked_node& bn = baked->nodes.data[bi];
            size_t j = nodes.size();
            for (size_t k = 0; k < nodes.size(); ++k) {
                if (nodes[k] && nodes[k]->typed_id == bn.typed_id) {
                    j = k;
                    break;
                }
            }
            if (j == nodes.size()) {
                continue; // このスキンに関係しないノード (メッシュ本体やカメラ等)
            }
            JointTrack& tr = clip.tracks[j];
            tr.tTimes.reserve(bn.translation_keys.count);
            tr.tVals.reserve(bn.translation_keys.count);
            for (size_t k = 0; k < bn.translation_keys.count; ++k) {
                const ufbx_baked_vec3& v = bn.translation_keys.data[k];
                tr.tTimes.push_back(static_cast<float>(v.time));
                tr.tVals.push_back({ static_cast<float>(v.value.x), static_cast<float>(v.value.y),
                                     static_cast<float>(v.value.z) });
            }
            tr.rTimes.reserve(bn.rotation_keys.count);
            tr.rVals.reserve(bn.rotation_keys.count);
            for (size_t k = 0; k < bn.rotation_keys.count; ++k) {
                const ufbx_baked_quat& q = bn.rotation_keys.data[k];
                tr.rTimes.push_back(static_cast<float>(q.time));
                tr.rVals.push_back({ static_cast<float>(q.value.x), static_cast<float>(q.value.y),
                                     static_cast<float>(q.value.z),
                                     static_cast<float>(q.value.w) });
            }
            tr.sTimes.reserve(bn.scale_keys.count);
            tr.sVals.reserve(bn.scale_keys.count);
            for (size_t k = 0; k < bn.scale_keys.count; ++k) {
                const ufbx_baked_vec3& v = bn.scale_keys.data[k];
                tr.sTimes.push_back(static_cast<float>(v.time));
                tr.sVals.push_back({ static_cast<float>(v.value.x), static_cast<float>(v.value.y),
                                     static_cast<float>(v.value.z) });
            }
        }
        ufbx_free_baked_anim(baked); // 早期 continue も含めて必ず解放する
        model.clips.push_back(std::move(clip));
    }

    ++lc.skinCount;
    lc.clipCount += model.clips.size();
    // キーはメッシュ + deformer なのでノード非依存 = 複数インスタンスでも 1 本に収束する
    char key[512];
    snprintf(key, sizeof(key), "%s#mesh%u#skin%u", lc.keyPrefix.c_str(), mesh->element_id,
             skin->element_id);
    if (lc.cook) {
        lc.cook->AddSkin(key, model); // move 前にコピーを記録
    }
    outKey = key;
    return lc.resources->skinnedModels.Register(key, std::move(model));
}

void SetNodeTransform(GameObject obj, const ufbx_node* node)
{
    auto* t = obj.GetComponent<LocalTransform>();
    if (!t) {
        return;
    }
    const ufbx_transform& lt = node->local_transform;
    // 左手系への変換は ufbx 側で完了済み (MakeOpts を参照) なのでそのまま写す
    t->position = { static_cast<float>(lt.translation.x), static_cast<float>(lt.translation.y),
                    static_cast<float>(lt.translation.z) };
    t->rotation = { static_cast<float>(lt.rotation.x), static_cast<float>(lt.rotation.y),
                    static_cast<float>(lt.rotation.z), static_cast<float>(lt.rotation.w) };
    t->scale = { static_cast<float>(lt.scale.x), static_cast<float>(lt.scale.y),
                 static_cast<float>(lt.scale.z) };
}

// メッシュ (全マテリアルパート) を対象エンティティ配下に登録する。scene==null なら
// リロード用に AssetID の再登録のみ行う (エンティティは作らない)。
void LoadMeshInto(LoadContext& lc, const ufbx_node* node, GameObject owner)
{
    const ufbx_mesh* mesh = node->mesh;
    const size_t meshId = mesh->element_id;
    // マテリアルはインスタンス毎 (mesh->materials は ufbx が非推奨)。★ジオメトリヘルパーには
    // マテリアル接続が移らないので、元ノード (親) を見ること
    const ufbx_node* matNode = node;
    if (matNode->is_geometry_transform_helper && matNode->parent) {
        matNode = matNode->parent;
    }
    const ufbx_material_list& mats =
        (matNode->materials.count > 0) ? matNode->materials : mesh->materials;

    // スキン。複数 deformer は先頭のみ扱う (ボーンパレットは 1 本)。メッシュ単位でキャッシュする
    // (同一メッシュの複数インスタンスで bake_anim を人数分走らせない)
    const ufbx_skin_deformer* skin =
        (mesh->skin_deformers.count > 0) ? mesh->skin_deformers.data[0] : nullptr;
    AssetID skinModelId;
    std::string skinKey;
    if (skin) {
        const auto it = std::find_if(lc.skinCache.begin(), lc.skinCache.end(),
                                     [&](const LoadContext::SkinCacheEntry& e) {
                                         return e.meshId == mesh->element_id;
                                     });
        if (it != lc.skinCache.end()) {
            skinModelId = it->id;
            skinKey = it->key;
        } else {
            if (mesh->skin_deformers.count > 1) {
                MYE_LOG_WARN(
                    "FBX skin: メッシュに skin deformer が %zu 本あります。先頭のみ使用します",
                    mesh->skin_deformers.count);
            }
            skinModelId = LoadSkin(lc, mesh, skin, skinKey);
            lc.skinCache.push_back({ mesh->element_id, skinModelId, skinKey });
        }
    }

    for (size_t pi = 0; pi < mesh->material_parts.count; ++pi) {
        const ufbx_mesh_part* part = &mesh->material_parts.data[pi];
        char key[512];
        snprintf(key, sizeof(key), "%s#mesh%zu#part%zu", lc.keyPrefix.c_str(), meshId, pi);
        const AssetID meshAsset = LoadMeshPart(lc, mesh, part, skin, key);
        if (meshAsset.IsNull()) {
            continue;
        }
        if (!skinModelId.IsNull()) {
            // 物理・音がバインドポーズの形を作れるように、メッシュへスキンを結ぶ (MeshShape.h)。
            // 頂点は cm のまま・0.01 はパレット側にあるので、これが無いと形が 100 倍になる
            lc.resources->meshes.SetSkinModel(meshAsset, skinModelId);
            if (lc.cook) {
                lc.cook->SetMeshSkin(key, skinKey);
            }
        }
        const ufbx_material* mat = (part->index < mats.count) ? mats.data[part->index] : nullptr;
        // マテリアルキーはグローバル (element_id) — メッシュ毎に複製すると
        // 同一マテリアルが AssetID 重複登録され、編集/ホットリロードが 1 箇所で効かない
        char matKey[512];
        if (mat) {
            snprintf(matKey, sizeof(matKey), "%s#mat%u", lc.keyPrefix.c_str(), mat->element_id);
        } else {
            snprintf(matKey, sizeof(matKey), "%s#defaultmat", lc.keyPrefix.c_str());
        }
        const AssetID matAsset = LoadMaterial(lc, mat, mesh, matKey);

        if (!lc.scene) {
            continue; // リロード: 登録のみ
        }
        // ★スキン付きはノード階層に置かない。FBX のスキニングはボーンパレットだけで world まで
        //   完結するので、メッシュのエンティティに変換が乗ると二重に掛かる。モデルルート直下に
        //   恒等 transform で置くこと (ボーン階層は別途 LoadNode が作る)
        GameObject partParent = skinModelId.IsNull() ? owner : lc.modelRoot;
        GameObject target = partParent;
        if (!skinModelId.IsNull() || mesh->material_parts.count > 1) {
            char partName[80];
            if (!skinModelId.IsNull()) {
                snprintf(partName, sizeof(partName), "%s_skin%zu",
                         matNode->name.length ? StrOf(matNode->name).c_str() : "mesh", pi);
            } else {
                snprintf(partName, sizeof(partName), "part%zu", pi);
            }
            target = lc.scene->CreateGameObject(partName);
            target.SetParent(partParent);
        }
        auto* mr = target.AddComponent<MeshRendererComponent>();
        mr->mesh = meshAsset;
        mr->material = matAsset;
        if (!skinModelId.IsNull()) {
            // clip 0 を再生 (glTF 側と同じ既定)。ポーズは描画専用・非ハッシュ
            auto* sm = target.AddComponent<SkinnedMeshComponent>();
            sm->model = skinModelId;
            sm->clip = 0;
            sm->timeTicks = 0;
            sm->playing = true;
        }
    }
}

void LoadNode(LoadContext& lc, const ufbx_node* node, GameObject parent)
{
    // ジオメトリヘルパーは合成ノードなので名前が空になりうる (MakeOpts で名前を与えているが保険)
    const char* fallbackName = node->is_geometry_transform_helper ? kGeoHelperName : "node";
    GameObject obj =
        lc.scene->CreateGameObject(node->name.length ? StrOf(node->name).c_str() : fallbackName);
    obj.SetParent(parent);
    SetNodeTransform(obj, node);
    if (node->mesh) {
        LoadMeshInto(lc, node, obj);
    }
    for (size_t c = 0; c < node->children.count; ++c) {
        LoadNode(lc, node->children.data[c], obj);
    }
}

} // namespace

GameObject Load(Scene& scene, RenderResources& resources, ShaderManager& shaders,
                const std::wstring& path)
{
    const std::string utf8 = WideToUtf8(path);
    const prof::AssetLoadScope load("model", utf8);
    const ufbx_load_opts opts = MakeOpts();
    ufbx_error error;
    ufbx_scene* fbx = ufbx_load_file(utf8.c_str(), &opts, &error);
    if (!fbx) {
        MYE_LOG_ERROR("FBX parse failed: %s (%s)", utf8.c_str(), StrOf(error.description).c_str());
        return {};
    }

    LoadContext lc;
    lc.scene = &scene;
    lc.resources = &resources;
    lc.fbx = fbx;
    lc.keyPrefix = assetkey::SubAssetKeyPrefix(path);
    lc.baseDir = std::filesystem::path(path).parent_path().wstring();
    lc.shaderId = shaders.Load("forward_lit");
    importmeta::ResolveModelLod(path, lc.lodSettings);

    const std::string rootName = std::filesystem::path(path).stem().string();
    GameObject root = scene.CreateGameObject(rootName);
    lc.modelRoot = root;
    for (size_t c = 0; c < fbx->root_node->children.count; ++c) {
        LoadNode(lc, fbx->root_node->children.data[c], root);
    }

    size_t helpers = 0;
    for (size_t i = 0; i < fbx->nodes.count; ++i) {
        helpers += fbx->nodes.data[i]->is_geometry_transform_helper ? 1 : 0;
    }
    MYE_LOG_INFO("FBX loaded: %s (%zu meshes, %zu materials, %zu geometry-transform helpers, "
                 "%zu skins, %zu clips, %zu textures resolved)",
                 utf8.c_str(), fbx->meshes.count, fbx->materials.count, helpers, lc.skinCount,
                 lc.clipCount, lc.resolvedTextures);
    ufbx_free_scene(fbx);
    return root;
}

bool RegisterAssets(RenderResources& resources, ShaderManager& shaders, const std::wstring& path,
                    bool logErrors)
{
    // M51b: クック済みキャッシュが有効ならパースを丸ごと飛ばして登録を再生する。
    // 挿入点はこの RegisterAssets 経路のみ — Load (D&D 配置) は毎回パースする
    if (ModelCook::TryReplayFromCache(resources, shaders, path)) {
        return true;
    }

    const std::string utf8 = WideToUtf8(path);
    const ufbx_load_opts opts = MakeOpts();
    ufbx_error error;
    ufbx_scene* fbx = ufbx_load_file(utf8.c_str(), &opts, &error);
    if (!fbx) {
        if (logErrors) {
            MYE_LOG_ERROR("[reload] FBX reload failed: %s (%s)", utf8.c_str(),
                          StrOf(error.description).c_str());
        }
        return false;
    }

    LoadContext lc;
    lc.scene = nullptr; // エンティティは作らない
    lc.resources = &resources;
    lc.fbx = fbx; // スキン / クリップも同じキーで再登録する (P4-5)
    lc.keyPrefix = assetkey::SubAssetKeyPrefix(path);
    lc.baseDir = std::filesystem::path(path).parent_path().wstring();
    lc.shaderId = shaders.Load("forward_lit");
    importmeta::ResolveModelLod(path, lc.lodSettings);
    ModelCook::ModelCookData cookData;
    cookData.lodSettings = lc.lodSettings;
    if (CookedCache::Enabled()) {
        lc.cook = &cookData;
    }

    for (size_t ni = 0; ni < fbx->nodes.count; ++ni) {
        const ufbx_node* node = fbx->nodes.data[ni];
        if (node->mesh) {
            LoadMeshInto(lc, node, GameObject{});
        }
    }
    ufbx_free_scene(fbx);
    if (lc.cook) {
        ModelCook::SaveToCache(path, cookData);
    }
    return true;
}

bool ReloadMeshes(RenderResources& resources, ShaderManager& shaders, const std::wstring& path)
{
    if (!RegisterAssets(resources, shaders, path, /*logErrors=*/true)) {
        return false;
    }
    MYE_LOG_INFO("[reload] FBX meshes reloaded: %s", WideToUtf8(path).c_str());
    return true;
}

size_t RegisterSkinnedModels(RenderResources& resources, const std::wstring& path)
{
    const std::string utf8 = WideToUtf8(path);
    const ufbx_load_opts opts = MakeOpts();
    ufbx_error error;
    ufbx_scene* fbx = ufbx_load_file(utf8.c_str(), &opts, &error);
    if (!fbx) {
        return 0; // 起動時の全走査から呼ばれるので、壊れたファイルでも黙って諦める
    }
    LoadContext lc;
    lc.scene = nullptr; // エンティティは作らない
    lc.resources = &resources;
    lc.fbx = fbx;
    lc.keyPrefix = assetkey::SubAssetKeyPrefix(path);
    lc.baseDir = std::filesystem::path(path).parent_path().wstring();
    // shaderId は使わない (LoadSkin はメッシュにもマテリアルにも触れない)

    // **キーは (mesh, skin) なのでノードではなくメッシュを回す** — LoadMeshInto は
    // ノード走査 + skinCache で同じ収束をするので、生成されるキー集合は同一になる
    size_t count = 0;
    for (size_t mi = 0; mi < fbx->meshes.count; ++mi) {
        const ufbx_mesh* mesh = fbx->meshes.data[mi];
        if (mesh->skin_deformers.count == 0) {
            continue;
        }
        // メッシュを登録しない経路なので、スキンの登録名 (メッシュとの結び付き用) は使わない
        std::string unusedSkinKey;
        LoadSkin(lc, mesh, mesh->skin_deformers.data[0], unusedSkinKey); // 2 本目以降は Load 側も使わない
        ++count;
    }
    ufbx_free_scene(fbx);
    return count;
}

} // namespace mye::FbxLoader
