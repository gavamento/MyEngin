/*----
 FxStackAsset.cpp  fxstack.json のロード・保存実装
 作成者: 秋田蓮音                                09/22/2026
----*/
#include "Engine/Renderer/PostFx/FxStackAsset.h"

#include <array>
#include <fstream>
#include <string>
#include <unordered_set>

#include "Engine/Core/Diagnostics/Log.h"
#include "nlohmann/json.hpp"

using nlohmann::json;

namespace mye {
namespace {

// JSON の "properties" オブジェクトをパースして PropValue map へ変換
void ParseProperties(const json& j, std::unordered_map<std::string, PropValue>& out)
{
    if (!j.is_object()) {
        return;
    }
    for (auto it = j.begin(); it != j.end(); ++it) {
        const std::string& key = it.key();
        const json& val = it.value();

        // スカラー: float
        if (val.is_number()) {
            out[key] = val.get<float>();
        }
        // 配列: float4
        else if (val.is_array() && val.size() == 4) {
            std::array<float, 4> v = {};
            for (size_t i = 0; i < 4; ++i) {
                v[i] = val[i].is_number() ? val[i].get<float>() : 0.0f;
            }
            out[key] = v;
        }
        // 文字列: Tex2D のビルトイン名 or アセット GUID hex
        else if (val.is_string()) {
            out[key] = val.get<std::string>();
        }
        // それ以外は無視 (警告は出さない — 旧形式との互換)
    }
}

// PropValue map を JSON "properties" オブジェクトへ変換
json SerializeProperties(const std::unordered_map<std::string, PropValue>& props)
{
    json j = json::object();
    for (const auto& [key, val] : props) {
        if (std::holds_alternative<float>(val)) {
            j[key] = std::get<float>(val);
        } else if (std::holds_alternative<std::array<float, 4>>(val)) {
            const auto& arr = std::get<std::array<float, 4>>(val);
            j[key] = json::array({ arr[0], arr[1], arr[2], arr[3] });
        } else if (std::holds_alternative<std::string>(val)) {
            j[key] = std::get<std::string>(val);
        }
    }
    return j;
}


// shader 名から拡張子 (.post / .surface / .cs) を除いた短名。id の自動採番に使う
std::string ShaderShortName(const std::string& shader, const char* fallback)
{
    std::string name = shader;
    for (const char* suffix : { ".post", ".surface", ".cs" }) {
        const std::string suf = suffix;
        if (name.size() > suf.size() && name.compare(name.size() - suf.size(), suf.size(), suf) == 0) {
            name.resize(name.size() - suf.size());
            break;
        }
    }
    return name.empty() ? std::string(fallback) : name;
}

// 範囲外の値を持つ行を無効扱いにして WARN を出す (描かない。消さない)
void MarkInvalid(FxStackEntry& entry, const char* reason)
{
    if (entry.valid) {
        MYE_LOG_WARN("fxstack: '%s' (%s) は %s のため無効扱いにします", entry.id.c_str(), entry.shader.c_str(), reason);
    }
    entry.valid = false;
}

// v2 の欄を読んで検証する
void ParseV2Fields(const json& ep, FxStackEntry& entry)
{
    if (entry.kind == FxStackKind::Post) {
        entry.group        = ep.value("group", 0);
        entry.maskDilatePx = ep.value("maskDilatePx", 1);
        if (entry.group < 0 || entry.group > kFxStackMaxGroup) {
            MarkInvalid(entry, "group が 0..8 の範囲外");
        }
        if (entry.maskDilatePx < 0 || entry.maskDilatePx > kFxStackMaxMaskDilate) {
            MarkInvalid(entry, "maskDilatePx が 0..8 の範囲外");
        }
        return;
    }
    // Surface
    entry.group = ep.value("group", 0);
    entry.tag   = ep.value("tag", -1);
    entry.scopeText = ep.value("scope", std::string("all"));
    if (entry.scopeText == "all") {
        entry.scope = SurfaceScope::All;
    } else if (entry.scopeText == "tag") {
        entry.scope = SurfaceScope::Tag;
        if (entry.tag < 0 || entry.tag > kFxStackMaxTag) {
            MarkInvalid(entry, "scope=tag の tag が 0..63 の範囲外");
        }
    } else if (entry.scopeText == "group") {
        entry.scope = SurfaceScope::Group;
        if (entry.group < 1 || entry.group > kFxStackMaxGroup) {
            MarkInvalid(entry, "scope=group の group が 1..8 の範囲外");
        }
    } else {
        entry.scope = SurfaceScope::Unknown;
        MarkInvalid(entry, "scope が all / tag / group のどれでもない");
    }
    entry.inheritBase          = ep.value("inheritBase", true);
    entry.includeCustomSurface = ep.value("includeCustomSurface", false);
    entry.forceTransparent     = ep.value("forceTransparent", false);
    entry.boundsPadding        = ep.value("boundsPadding", 0.0f);
    entry.doubleSided          = ep.value("doubleSided", false);
    if (entry.boundsPadding < 0.0f) {
        MarkInvalid(entry, "boundsPadding が負");
    }
}

} // namespace

// ---------------------------------------------------------------------------
// 文字列変換
// ---------------------------------------------------------------------------

const char* InsertionToString(PostInsertionPoint ip)
{
    switch (ip) {
    case PostInsertionPoint::BeforeTonemap: return "BeforeTonemap";
    case PostInsertionPoint::AfterTonemap:  return "AfterTonemap";
    default:                                return "BeforeTonemap";
    }
}

PostInsertionPoint InsertionFromString(const std::string& s)
{
    if (s == "AfterTonemap") {
        return PostInsertionPoint::AfterTonemap;
    }
    return PostInsertionPoint::BeforeTonemap;
}

const char* SurfaceScopeToString(SurfaceScope scope)
{
    switch (scope) {
    case SurfaceScope::Tag:   return "tag";
    case SurfaceScope::Group: return "group";
    default:                  return "all";
    }
}

void EnsureUniqueFxStackIds(FxStackAsset& asset)
{
    // 先に明示された id を全部登録しておく (自動採番が後ろの明示 id とぶつからないように)
    std::unordered_set<std::string> used;
    for (const FxStackEntry& e : asset.passes) {
        if (e.kind != FxStackKind::Unknown && !e.id.empty()) {
            used.insert(e.id);
        }
    }
    std::unordered_set<std::string> seen;
    for (FxStackEntry& e : asset.passes) {
        if (e.kind == FxStackKind::Unknown) {
            continue; // 中身を知らない行の id は触らない
        }
        if (!e.id.empty() && seen.insert(e.id).second) {
            continue; // 最初の出現はそのまま
        }
        const bool duplicate = !e.id.empty();
        const char* fallback = e.kind == FxStackKind::Surface ? "surface"
            : (e.kind == FxStackKind::Compute ? "compute" : "post");
        const std::string base = ShaderShortName(e.shader, fallback);
        std::string candidate;
        for (int n = 1;; ++n) {
            candidate = base + "#" + std::to_string(n);
            if (used.find(candidate) == used.end()) {
                break;
            }
        }
        if (duplicate) {
            MYE_LOG_WARN("fxstack: id '%s' が重複しているため '%s' に振り直します", e.id.c_str(), candidate.c_str());
        }
        e.id = candidate;
        used.insert(candidate);
        seen.insert(candidate);
    }
}

// ---------------------------------------------------------------------------
// ロード
// ---------------------------------------------------------------------------

namespace {

// 解析済みの JSON から文書を作る (LoadFxStack と FxStackFromJsonText の共通の本体)
bool ParseFxStackJson(const json& j, FxStackAsset& out, std::string* errorMsg)
{
    if (!j.is_object()) {
        if (errorMsg) {
            *errorMsg = "ルートが JSON オブジェクトではありません";
        }
        return false;
    }

    // 型の崩れた値 (数値欄に文字列など) は json::value / get が type_error を投げる。
    // RenderSystem は描画中に読むので、例外を漏らさずロード失敗として返す
    // (ProjectShaderProperties の DecodeMaterialProperties と同じ作法)
    FxStackAsset parsed;
    try {
        parsed.version = j.value("version", 1);
        if (parsed.version != 1 && parsed.version != 2) {
            MYE_LOG_WARN("fxstack: version %d は未対応です (1 / 2 のつもりで読みます)", parsed.version);
        }

        const json passes = j.value("passes", json::array());
        if (!passes.is_array()) {
            // passes がなければ空スタック扱い (ok=true)
            out = std::move(parsed);
            return true;
        }

        for (const json& ep : passes) {
            if (!ep.is_object()) {
                // 要素 1 件の破損でスタック全体を捨てない。その要素だけ飛ばす
                MYE_LOG_WARN("fxstack: passes の要素がオブジェクトではないため飛ばします");
                continue;
            }
            FxStackEntry entry;

            // kind: 省略 = post。post / compute / surface 以外は中身を知らないので丸ごと保持する
            const std::string kind = ep.value("kind", "post");
            if (kind == "compute") {
                entry.kind = FxStackKind::Compute;
            } else if (kind == "surface") {
                entry.kind = FxStackKind::Surface;
            } else if (kind == "post") {
                entry.kind = FxStackKind::Post;
            } else {
                MYE_LOG_WARN("fxstack: 未知の kind '%s' を保持します (描きません)", kind.c_str());
                entry.kind    = FxStackKind::Unknown;
                entry.enabled = false;
                entry.rawJson = ep.dump();
                parsed.passes.push_back(std::move(entry));
                continue;
            }

            entry.id      = ep.value("id", "");
            entry.shader  = ep.value("shader", "");
            entry.enabled = ep.value("enabled", true);

            if (entry.kind == FxStackKind::Post) {
                entry.insertion = InsertionFromString(ep.value("insertion", "BeforeTonemap"));
                entry.priority  = ep.value("priority", 100);
                ParseV2Fields(ep, entry);
            } else if (entry.kind == FxStackKind::Surface) {
                ParseV2Fields(ep, entry);
            } else {
                entry.dispatchPoint = ep.value("dispatchPoint", "BeforePost");
                entry.writesSceneColor = ep.value("output", "") == "sceneColor";
                entry.priority      = ep.value("priority", 50);
            }

            // プロパティ値
            if (ep.contains("properties") && ep["properties"].is_object()) {
                ParseProperties(ep["properties"], entry.properties);
            }

            parsed.passes.push_back(std::move(entry));
        }
    } catch (const json::exception& e) {
        if (errorMsg) {
            *errorMsg = std::string("fxstack の型が不正: ") + e.what();
        }
        return false;
    }

    EnsureUniqueFxStackIds(parsed);
    out = std::move(parsed);
    return true;
}

} // namespace

bool LoadFxStack(const std::wstring& path, FxStackAsset& out, std::string* errorMsg)
{
    std::ifstream f(path);
    if (!f.is_open()) {
        if (errorMsg) {
            *errorMsg = "ファイルを開けません";
        }
        return false;
    }

    json j;
    try {
        f >> j;
    } catch (const std::exception& e) {
        if (errorMsg) {
            *errorMsg = std::string("JSON パース失敗: ") + e.what();
        }
        return false;
    }
    return ParseFxStackJson(j, out, errorMsg);
}

bool FxStackFromJsonText(const std::string& text, FxStackAsset& out, std::string* errorMsg)
{
    const json j = json::parse(text, nullptr, /*allow_exceptions=*/false);
    if (j.is_discarded()) {
        if (errorMsg) {
            *errorMsg = "JSON パース失敗";
        }
        return false;
    }
    return ParseFxStackJson(j, out, errorMsg);
}

// ---------------------------------------------------------------------------
// 保存
// ---------------------------------------------------------------------------

namespace {

json FxStackToJson(const FxStackAsset& asset)
{
    json j;
    j["version"] = kFxStackWriteVersion;
    j["passes"]  = json::array();

    for (const FxStackEntry& entry : asset.passes) {
        if (entry.kind == FxStackKind::Unknown) {
            // 未知の kind は読んだままの JSON を書き戻す。壊れていたら捨てずに空オブジェクトで残す
            json raw = json::parse(entry.rawJson, nullptr, /*allow_exceptions=*/false);
            j["passes"].push_back(raw.is_discarded() ? json::object() : std::move(raw));
            continue;
        }
        json ep;
        ep["kind"] = (entry.kind == FxStackKind::Compute) ? "compute"
            : (entry.kind == FxStackKind::Surface ? "surface" : "post");
        if (!entry.id.empty()) ep["id"] = entry.id;
        ep["shader"]     = entry.shader;
        ep["enabled"]    = entry.enabled;

        if (entry.kind == FxStackKind::Post) {
            ep["insertion"] = InsertionToString(entry.insertion);
            ep["priority"]  = entry.priority;
            ep["group"]        = entry.group;
            ep["maskDilatePx"] = entry.maskDilatePx;
        } else if (entry.kind == FxStackKind::Surface) {
            ep["scope"] = entry.scope == SurfaceScope::Unknown ? entry.scopeText
                                                                : std::string(SurfaceScopeToString(entry.scope));
            ep["tag"]   = entry.tag;
            ep["group"] = entry.group;
            ep["inheritBase"]          = entry.inheritBase;
            ep["includeCustomSurface"] = entry.includeCustomSurface;
            ep["forceTransparent"]     = entry.forceTransparent;
            ep["boundsPadding"]        = entry.boundsPadding;
            ep["doubleSided"]          = entry.doubleSided;
        } else {
            ep["dispatchPoint"] = entry.dispatchPoint;
            if (entry.writesSceneColor) ep["output"] = "sceneColor";
            ep["priority"]      = entry.priority;
        }

        ep["properties"] = SerializeProperties(entry.properties);
        j["passes"].push_back(std::move(ep));
    }
    return j;
}

} // namespace

std::string FxStackToJsonText(const FxStackAsset& asset)
{
    return FxStackToJson(asset).dump(2);
}

bool FxStackEntryEquals(const FxStackEntry& a, const FxStackEntry& b)
{
    return a.kind == b.kind && a.shader == b.shader && a.enabled == b.enabled && a.insertion == b.insertion
           && a.priority == b.priority && a.id == b.id && a.writesSceneColor == b.writesSceneColor
           && a.dispatchPoint == b.dispatchPoint && a.properties == b.properties && a.group == b.group
           && a.maskDilatePx == b.maskDilatePx && a.scope == b.scope && a.scopeText == b.scopeText && a.tag == b.tag
           && a.inheritBase == b.inheritBase && a.includeCustomSurface == b.includeCustomSurface
           && a.forceTransparent == b.forceTransparent && a.boundsPadding == b.boundsPadding
           && a.doubleSided == b.doubleSided && a.rawJson == b.rawJson;
}

bool SaveFxStack(const std::wstring& path, const FxStackAsset& asset, std::string* errorMsg)
{
    const json j = FxStackToJson(asset);

    std::ofstream f(path, std::ios::binary);
    if (!f.is_open()) {
        if (errorMsg) {
            *errorMsg = "ファイルに書き込めません";
        }
        return false;
    }

    try {
        f << j.dump(2);
    } catch (const std::exception& e) {
        if (errorMsg) {
            *errorMsg = std::string("JSON シリアライズ失敗: ") + e.what();
        }
        return false;
    }

    return f.good();
}

} // namespace mye
