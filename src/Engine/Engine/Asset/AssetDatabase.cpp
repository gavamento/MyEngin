#include "Engine/Engine/Asset/AssetDatabase.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "Engine/Core/Asset/AssetGuidResolver.h"
#include "Engine/Core/Asset/AssetKeyResolver.h"
#include "Engine/Core/Util/Hash.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Platform/PathUtil.h"

#include "nlohmann/json.hpp"

namespace fs = std::filesystem;

namespace mye {

using nlohmann::json;

namespace {

std::string GuidToHex(uint64_t g)
{
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(g));
    return std::string(buf);
}

uint64_t HexToGuid(const std::string& s)
{
    return std::strtoull(s.c_str(), nullptr, 16);
}

std::string LowerUtf8(const std::wstring& path)
{
    std::string s = WideToUtf8(path);
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool EndsWith(const std::string& s, const char* suffix)
{
    const size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

// パスハッシュ継承: 新規 GUID = 現行 AssetID (HashStr(normpath)) と一致させる。
uint64_t PathHash(const std::wstring& path)
{
    return HashStr(WideToUtf8(NormalizePathKey(path)));
}

} // namespace

AssetType AssetDatabase::ClassifyPath(const std::wstring& path)
{
    const std::string s = LowerUtf8(path);
    // 複合サフィックス (.xxx.json) を単一拡張子より先に判定する。
    // .component.schema.json は .schema.json より長いので更に先に見る (M48j)
    if (EndsWith(s, ".component.schema.json")) {
        return AssetType::Schema;
    }
    if (EndsWith(s, ".actor.json")) {
        return AssetType::Actor;
    }
    if (EndsWith(s, ".prefab.json")) {
        return AssetType::Prefab;
    }
    if (EndsWith(s, ".anim.json")) {
        return AssetType::Anim;
    }
    // .physmat.json は .mat.json より先に見る (最長サフィックス優先の規約。M59a1)
    if (EndsWith(s, ".physmat.json")) {
        return AssetType::PhysMat;
    }
    if (EndsWith(s, ".shape2d.json")) {
        return AssetType::Shape2D;
    }
    if (EndsWith(s, ".spriteshape.json")) {
        return AssetType::SpriteShape;
    }
    if (EndsWith(s, ".tilepalette.json")) {
        return AssetType::TilePalette;
    }
    if (EndsWith(s, ".tilemap.json")) {
        return AssetType::Tilemap;
    }
    if (EndsWith(s, ".spriteanim.json")) {
        return AssetType::SpriteAnim;
    }
    if (EndsWith(s, ".navfilter.json")) {
        return AssetType::NavFilter;
    }
    if (EndsWith(s, ".feel.json")) {
        return AssetType::Feel; // M94d
    }
    if (EndsWith(s, ".bt.json")) {
        return AssetType::BehaviorTree;
    }
    if (EndsWith(s, ".bb.json")) {
        return AssetType::Blackboard;
    }
    if (EndsWith(s, ".fxstack.json")) {
        return AssetType::FxStack;
    }
    if (EndsWith(s, ".mat.json")) {
        return AssetType::Material;
    }
    if (EndsWith(s, ".controller.json")) {
        return AssetType::Controller;
    }
    if (EndsWith(s, ".scene.json")) {
        return AssetType::Scene;
    }
    if (EndsWith(s, ".sound.json")) {
        return AssetType::Sound;
    }
    if (EndsWith(s, ".mixer.json")) {
        return AssetType::Mixer;
    }
    if (EndsWith(s, ".terrain.json")) {
        return AssetType::Terrain;
    }
    if (EndsWith(s, ".mfrac")) {
        return AssetType::Fracture;
    }
    if (EndsWith(s, ".mnav")) {
        return AssetType::NavMesh;
    }
    if (EndsWith(s, ".png") || EndsWith(s, ".jpg") || EndsWith(s, ".jpeg") || EndsWith(s, ".tga")
        || EndsWith(s, ".bmp") || EndsWith(s, ".dds")) {
        return AssetType::Texture;
    }
    if (EndsWith(s, ".glb") || EndsWith(s, ".gltf") || EndsWith(s, ".fbx") || EndsWith(s, ".obj")) {
        return AssetType::Model;
    }
    if (EndsWith(s, ".wav") || EndsWith(s, ".ogg")) {
        return AssetType::Audio;
    }
    if (EndsWith(s, ".hlsl") || EndsWith(s, ".hlsli")) {
        return AssetType::Shader;
    }
    if (EndsWith(s, ".ttf") || EndsWith(s, ".ttc")) {
        return AssetType::Font; // M111g
    }
    if (EndsWith(s, ".cs")) {
        return AssetType::Script;
    }
    return AssetType::Unknown;
}

const char* AssetDatabase::TypeName(AssetType t)
{
    switch (t) {
    case AssetType::Texture: return "texture";
    case AssetType::Model: return "model";
    case AssetType::Material: return "material";
    case AssetType::Prefab: return "prefab";
    case AssetType::Actor: return "actor";
    case AssetType::Anim: return "anim";
    case AssetType::Controller: return "controller";
    case AssetType::Scene: return "scene";
    case AssetType::Audio: return "audio";
    case AssetType::Shader: return "shader";
    case AssetType::Script: return "script";
    case AssetType::Sound: return "sound";
    case AssetType::Mixer: return "mixer";
    case AssetType::Schema: return "schema";
    case AssetType::Terrain: return "terrain";
    case AssetType::PhysMat: return "physmat";
    case AssetType::FxStack: return "fxstack";
    case AssetType::Fracture: return "fracture";
    case AssetType::NavMesh: return "navmesh";
    case AssetType::NavFilter: return "navfilter";
    case AssetType::BehaviorTree: return "behaviortree";
    case AssetType::Blackboard: return "blackboard";
    case AssetType::SpriteAnim: return "spriteanim";
    case AssetType::Shape2D: return "shape2d";
    case AssetType::TilePalette: return "tilepalette";
    case AssetType::Tilemap: return "tilemap";
    case AssetType::SpriteShape: return "spriteshape";
    case AssetType::Feel: return "feel";
    case AssetType::Font: return "font";
    case AssetType::Unknown:
    default: return "unknown";
    }
}

AssetType AssetDatabase::ParseTypeName(const std::string& s)
{
    if (s == "texture") return AssetType::Texture;
    if (s == "model") return AssetType::Model;
    if (s == "material") return AssetType::Material;
    if (s == "prefab") return AssetType::Prefab;
    if (s == "actor") return AssetType::Actor;
    if (s == "anim") return AssetType::Anim;
    if (s == "controller") return AssetType::Controller;
    if (s == "scene") return AssetType::Scene;
    if (s == "audio") return AssetType::Audio;
    if (s == "shader") return AssetType::Shader;
    if (s == "script") return AssetType::Script;
    if (s == "sound") return AssetType::Sound;
    if (s == "mixer") return AssetType::Mixer;
    if (s == "schema") return AssetType::Schema;
    if (s == "terrain") return AssetType::Terrain;
    if (s == "physmat") return AssetType::PhysMat;
    if (s == "fxstack") return AssetType::FxStack;
    if (s == "fracture") return AssetType::Fracture;
    if (s == "navmesh") return AssetType::NavMesh;
    if (s == "navfilter") return AssetType::NavFilter;
    if (s == "behaviortree") return AssetType::BehaviorTree;
    if (s == "blackboard") return AssetType::Blackboard;
    if (s == "spriteanim") return AssetType::SpriteAnim;
    if (s == "shape2d") return AssetType::Shape2D;
    if (s == "tilepalette") return AssetType::TilePalette;
    if (s == "tilemap") return AssetType::Tilemap;
    if (s == "spriteshape") return AssetType::SpriteShape;
    if (s == "feel") return AssetType::Feel;
    if (s == "font") return AssetType::Font;
    return AssetType::Unknown;
}

bool AssetDatabase::IsMetaPath(const std::wstring& path)
{
    return EndsWith(LowerUtf8(path), ".meta");
}

namespace {

// 整数配列 key の先頭 n 要素を out へ読む。配列でない / 短いときは out を触らない
void ReadIntArray(const json& obj, const char* key, int32_t* out, size_t n)
{
    if (!obj.contains(key) || !obj[key].is_array() || obj[key].size() < n) {
        return;
    }
    for (size_t i = 0; i < n; ++i) {
        if (obj[key][i].is_number()) {
            out[i] = obj[key][i].get<int32_t>();
        }
    }
}

} // namespace

bool AssetDatabase::ReadMeta(const std::wstring& metaPath, AssetMeta& out)
{
    std::ifstream f(metaPath);
    if (!f) {
        return false;
    }
    json j;
    try {
        f >> j;
    } catch (...) {
        return false;
    }
    if (!j.is_object() || !j.contains("guid") || !j["guid"].is_string()) {
        return false;
    }
    out.guid = HexToGuid(j["guid"].get<std::string>());
    out.type = (j.contains("type") && j["type"].is_string())
                   ? ParseTypeName(j["type"].get<std::string>())
                   : AssetType::Unknown;
    out.version = (j.contains("version") && j["version"].is_number_integer())
                      ? j["version"].get<int32_t>()
                      : 1;
    // v2 (M39b): テクスチャインポート設定。v1 (キー無し) は既定値 = 従来挙動
    out.tex = importmeta::TextureImportSettings{};
    if (j.contains("tex") && j["tex"].is_object()) {
        const json& t = j["tex"];
        out.tex.srgb = t.value("srgb", 0);
        out.tex.generateMips = t.value("generateMips", 1);
        out.tex.compress = t.value("compress", 0);
        out.tex.filter = t.value("filter", 0);
        out.tex.pixelsPerUnit = t.value("pixelsPerUnit", importmeta::TextureImportSettings::kDefaultPixelsPerUnit);
        if (t.contains("sprites") && t["sprites"].is_array()) {
            for (const json& sj : t["sprites"]) {
                importmeta::SpriteSlice sp;
                if (!sj.is_object() || !sj.contains("id") || !sj["id"].is_number_integer()) {
                    continue; // id が無い要素は参照できないので捨てる
                }
                const int64_t id = sj["id"].get<int64_t>();
                if (id < 1 || id > UINT32_MAX) {
                    continue;
                }
                sp.id = static_cast<uint32_t>(id);
                std::snprintf(sp.name, sizeof(sp.name), "%s", sj.value("name", std::string()).c_str());
                int32_t rect[4] = {};
                int32_t border[4] = {};
                ReadIntArray(sj, "rect", rect, 4);
                ReadIntArray(sj, "border", border, 4);
                sp.x = rect[0];
                sp.y = rect[1];
                sp.w = rect[2];
                sp.h = rect[3];
                sp.borderL = border[0];
                sp.borderB = border[1];
                sp.borderR = border[2];
                sp.borderT = border[3];
                if (sj.contains("pivot") && sj["pivot"].is_array() && sj["pivot"].size() >= 2) {
                    sp.pivotX = sj["pivot"][0].get<float>();
                    sp.pivotY = sj["pivot"][1].get<float>();
                }
                out.tex.sprites.push_back(sp);
            }
        }
    }
    // M90e: モデルの LOD 設定。キー無し = 段なし (従来の挙動)
    out.lod = importmeta::ModelLodSettings{};
    if (j.contains("lod") && j["lod"].is_object()) {
        const json& l = j["lod"];
        out.lod.levels = l.value("levels", 0);
        for (int i = 0; i < importmeta::ModelLodSettings::kMaxExtraLevels; ++i) {
            const std::string suffix = std::to_string(i + 1);
            out.lod.ratio[i] = l.value("ratio" + suffix, out.lod.ratio[i]);
            out.lod.screenSize[i] = l.value("screenSize" + suffix, 0.0f);
        }
        out.lod.Normalize();
    }
    return out.guid != 0;
}

bool AssetDatabase::WriteMeta(const std::wstring& metaPath, const AssetMeta& m)
{
    json j;
    j["guid"] = GuidToHex(m.guid);
    j["type"] = TypeName(m.type);
    // テクスチャは v2 (インポート設定付き) で書く。他種別は従来どおり
    if (m.type == AssetType::Texture) {
        j["version"] = (m.version < 2) ? 2 : m.version;
        j["tex"] = { { "srgb", m.tex.srgb },
                     { "generateMips", m.tex.generateMips },
                     { "compress", m.tex.compress } };
        // 既定値と sprites は書かない (スプライト設定の無い .meta は従来とバイト一致)
        if (m.tex.filter != 0) {
            j["tex"]["filter"] = m.tex.filter;
        }
        if (m.tex.pixelsPerUnit != importmeta::TextureImportSettings::kDefaultPixelsPerUnit) {
            j["tex"]["pixelsPerUnit"] = m.tex.pixelsPerUnit;
        }
        if (!m.tex.sprites.empty()) {
            json arr = json::array();
            for (const importmeta::SpriteSlice& sp : m.tex.sprites) {
                json sj;
                sj["id"] = sp.id;
                sj["name"] = std::string(sp.name);
                sj["rect"] = json::array({ sp.x, sp.y, sp.w, sp.h });
                sj["pivot"] = json::array({ sp.pivotX, sp.pivotY });
                if (sp.borderL != 0 || sp.borderB != 0 || sp.borderR != 0 || sp.borderT != 0) {
                    sj["border"] = json::array({ sp.borderL, sp.borderB, sp.borderR, sp.borderT });
                }
                arr.push_back(std::move(sj));
            }
            j["tex"]["sprites"] = std::move(arr);
        }
    } else {
        j["version"] = m.version;
    }
    // 段ありのモデルだけ "lod" を書く (段なしの .meta は従来とバイト一致)
    if (m.type == AssetType::Model && m.lod.levels > 0) {
        importmeta::ModelLodSettings lod = m.lod;
        lod.Normalize();
        json l;
        l["levels"] = lod.levels;
        for (int i = 0; i < lod.levels; ++i) {
            const std::string suffix = std::to_string(i + 1);
            l["ratio" + suffix] = lod.ratio[i];
            if (lod.screenSize[i] > 0.0f) {
                l["screenSize" + suffix] = lod.screenSize[i];
            }
        }
        j["lod"] = l;
    }
    std::ofstream f(metaPath, std::ios::binary); // LF のまま書く (.gitattributes の規則)
    if (!f) {
        return false;
    }
    f << j.dump(2);
    return true;
}

uint64_t AssetDatabase::EnsureMeta(const std::wstring& assetPath)
{
    const std::wstring metaPath = assetPath + L".meta";
    AssetMeta m;
    if (ReadMeta(metaPath, m) && m.guid != 0) {
        return m.guid; // 既存 GUID を尊重 (リネーム耐性)
    }
    m.guid = PathHash(assetPath);
    m.type = ClassifyPath(assetPath);
    m.version = 1;
    WriteMeta(metaPath, m);
    return m.guid;
}

void AssetDatabase::SyncOne(const std::wstring& path)
{
    const uint64_t guid = EnsureMeta(path);
    const std::wstring key = NormalizePathKey(path);
    const AssetType type = ClassifyPath(path);
    byGuid_[guid] = path;
    byPath_[key] = guid;
    typeByPath_[key] = type;
}

void AssetDatabase::ScanAndSync(const std::wstring& assetsRoot)
{
    byGuid_.clear();
    byPath_.clear();
    typeByPath_.clear();

    std::error_code ec;
    if (!fs::is_directory(assetsRoot, ec)) {
        return;
    }
    size_t created = 0;
    for (const auto& e : fs::recursive_directory_iterator(assetsRoot, ec)) {
        if (!e.is_regular_file(ec)) {
            continue;
        }
        const std::wstring p = e.path().wstring();
        if (IsMetaPath(p)) {
            continue; // .meta サイドカー自体はアセットではない
        }
        // .meta 不在なら SyncOne 内で作成される。作成数の目安をログ用に数える
        const std::wstring metaPath = p + L".meta";
        if (!fs::exists(metaPath, ec)) {
            ++created;
        }
        SyncOne(p);
    }
    MYE_LOG_INFO("[assetdb] scanned %zu assets (%zu new .meta) under %s", byGuid_.size(), created,
                 WideToUtf8(assetsRoot).c_str());
}

uint64_t AssetDatabase::GuidForPath(const std::wstring& path, bool createIfMissing)
{
    const std::wstring key = NormalizePathKey(path);
    auto it = byPath_.find(key);
    if (it != byPath_.end()) {
        return it->second;
    }
    const std::wstring metaPath = path + L".meta";
    AssetMeta m;
    if (ReadMeta(metaPath, m) && m.guid != 0) {
        byGuid_[m.guid] = path;
        byPath_[key] = m.guid;
        typeByPath_[key] = ClassifyPath(path);
        return m.guid;
    }
    if (createIfMissing) {
        const uint64_t guid = EnsureMeta(path);
        byGuid_[guid] = path;
        byPath_[key] = guid;
        typeByPath_[key] = ClassifyPath(path);
        return guid;
    }
    return PathHash(path);
}

std::wstring AssetDatabase::PathForGuid(uint64_t guid) const
{
    auto it = byGuid_.find(guid);
    return it == byGuid_.end() ? std::wstring() : it->second;
}

uint64_t AssetDatabase::FirstGuidOfType(AssetType type) const
{
    const std::wstring* bestKey = nullptr;
    for (const auto& kv : typeByPath_) {
        if (kv.second == type && (bestKey == nullptr || kv.first < *bestKey)) {
            bestKey = &kv.first;
        }
    }
    if (bestKey == nullptr) {
        return 0;
    }
    const auto it = byPath_.find(*bestKey);
    return it == byPath_.end() ? 0 : it->second;
}

namespace {

// assetkey::Resolve → AssetDatabase の橋渡し (関数ポインタ + user データ)
uint64_t KeyResolverThunk(void* user, const std::wstring& normalizedPath)
{
    // createIfMissing=false: 解決だけで .meta は書かない (書き出しは Import/Create 側の責務)。
    // テーブル/ディスク .meta ヒット時は GUID、未知パスは従来の path-hash が返る
    return static_cast<AssetDatabase*>(user)->GuidForPath(normalizedPath,
                                                          /*createIfMissing=*/false);
}

// assetguid::ResolvePath → AssetDatabase の橋渡し (M39a、逆方向)
std::wstring GuidResolverThunk(void* user, uint64_t guid)
{
    return static_cast<AssetDatabase*>(user)->PathForGuid(guid);
}

// importmeta::Resolve → .meta ディスク読み (M39b)。テーブルを持たず毎回ディスクを読む
// (呼び出しはテクスチャロード時のみ。Import Settings の適用が即反映される)
bool ImportMetaThunk(void* user, const std::wstring& path, importmeta::TextureImportSettings& out)
{
    (void)user;
    AssetMeta m;
    if (!AssetDatabase::ReadMeta(path + L".meta", m)) {
        return false;
    }
    out = m.tex;
    return true;
}

// importmeta::ResolveModelLod → .meta ディスク読み (M90e)。テクスチャと同じくテーブルを持たない
bool ModelLodThunk(void* user, const std::wstring& path, importmeta::ModelLodSettings& out)
{
    (void)user;
    AssetMeta m;
    if (!AssetDatabase::ReadMeta(path + L".meta", m) || m.lod.levels <= 0) {
        return false;
    }
    out = m.lod;
    return true;
}

} // namespace

void AssetDatabase::InstallAsKeyResolver()
{
    assetkey::Install(&KeyResolverThunk, this);
    assetguid::Install(&GuidResolverThunk, this); // M39a: GUID→パスも同じ DB で解決
    importmeta::Install(&ImportMetaThunk, this);  // M39b: テクスチャインポート設定
    importmeta::InstallModelLod(&ModelLodThunk, this); // M90e: モデルの LOD 設定
}

void AssetDatabase::UninstallKeyResolver()
{
    assetkey::Install(nullptr, nullptr);
    assetguid::Install(nullptr, nullptr);
    importmeta::Install(nullptr, nullptr);
    importmeta::InstallModelLod(nullptr, nullptr);
}

void AssetDatabase::MoveAsset(const std::wstring& oldPath, const std::wstring& newPath)
{
    // 1) 旧キーの除去: oldPath そのもの + (フォルダ移動なら) 配下すべて
    const std::wstring oldKey = NormalizePathKey(oldPath);
    const std::wstring oldPrefix = oldKey + L"\\";
    for (auto it = byPath_.begin(); it != byPath_.end();) {
        const std::wstring& key = it->first;
        const bool hit = (key == oldKey)
            || (key.size() > oldPrefix.size()
                && key.compare(0, oldPrefix.size(), oldPrefix) == 0);
        if (hit) {
            byGuid_.erase(it->second);
            typeByPath_.erase(key);
            it = byPath_.erase(it);
        } else {
            ++it;
        }
    }

    // 2) 新パスの再登録: 同伴移動した .meta の GUID を SyncOne (EnsureMeta 経由) が尊重する。
    //    .meta が無い場合は新 path-hash で採番される (フォールバック)
    std::error_code ec;
    if (fs::is_directory(newPath, ec)) {
        for (const auto& e : fs::recursive_directory_iterator(newPath, ec)) {
            if (!e.is_regular_file(ec)) {
                continue;
            }
            const std::wstring p = e.path().wstring();
            if (!IsMetaPath(p)) {
                SyncOne(p);
            }
        }
    } else if (fs::exists(newPath, ec)) {
        SyncOne(newPath);
    }
}

AssetType AssetDatabase::TypeForPath(const std::wstring& path) const
{
    auto it = typeByPath_.find(NormalizePathKey(path));
    return it == typeByPath_.end() ? ClassifyPath(path) : it->second;
}

} // namespace mye
