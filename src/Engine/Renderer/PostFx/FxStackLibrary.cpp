//====================================================================================
//                          FxStackLibrary.cpp
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          fxstack 文書の GUID 別台帳の実装
//====================================================================================
#include "Engine/Renderer/PostFx/FxStackLibrary.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

#include "Engine/Core/Asset/AssetGuidResolver.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/PostFx/ProjectFxStackPolicy.h"

namespace mye {

int64_t FxStackLibrary::StampOf(const std::wstring& path)
{
    std::error_code ec;
    const auto writeTime = std::filesystem::last_write_time(path, ec);
    return ec ? 0 : static_cast<int64_t>(writeTime.time_since_epoch().count());
}

std::wstring FxStackLibrary::PathOf(AssetID guid) const
{
    if (guid.IsNull()) {
        return {};
    }
    const auto it = entries_.find(guid.value);
    if (it != entries_.end() && !it->second.path.empty()) {
        return it->second.path;
    }
    return assetguid::ResolvePath(guid.value);
}

bool FxStackLibrary::Has(AssetID guid) const
{
    if (guid.IsNull()) {
        return false;
    }
    const auto it = entries_.find(guid.value);
    if (it != entries_.end() && it->second.dirty) {
        return true;
    }
    return !PathOf(guid).empty();
}

FxStackLibrary::Snapshot FxStackLibrary::Get(AssetID guid)
{
    if (guid.IsNull()) {
        return {};
    }
    auto it = entries_.find(guid.value);
    if (it != entries_.end() && it->second.dirty) {
        // 未保存はメモリが正本。ディスクは見ない
        return { it->second.valid ? &it->second.doc : nullptr, it->second.revision };
    }
    const std::wstring path = PathOf(guid);
    if (path.empty()) {
        return {}; // 解決不能 (アセット削除後など)
    }
    if (it == entries_.end()) {
        it = entries_.emplace(guid.value, Entry{}).first;
    }
    Entry& e = it->second;
    const int64_t stamp = StampOf(path);
    // ID が変わったかファイルが書き換わったときだけ読む。毎フレームの同期読み込みと、
    // 読めないファイルへの毎フレームの WARN を避ける
    if (NeedsFxStackReload(e.loaded ? guid : AssetID{}, e.stamp, guid, stamp)) {
        FxStackAsset fx;
        std::string errMsg;
        if (LoadFxStack(path, fx, &errMsg)) {
            e.doc = std::move(fx);
            e.valid = true;
        } else {
            MYE_LOG_WARN("FxStackLibrary: fxstack ロード失敗 (%s): %s", WideToUtf8(path).c_str(), errMsg.c_str());
            e.doc = FxStackAsset{};
            e.valid = false;
        }
        e.loaded = true;
        e.stamp = stamp;
        e.revision = NextRevision();
    }
    return { e.valid ? &e.doc : nullptr, e.revision };
}

void FxStackLibrary::SetDocument(AssetID guid, FxStackAsset doc)
{
    if (guid.IsNull()) {
        return;
    }
    Entry& e = entries_[guid.value];
    e.doc = std::move(doc);
    e.loaded = true;
    e.valid = true;
    e.dirty = true;
    e.revision = NextRevision();
}

bool FxStackLibrary::Reserve(AssetID guid, const std::wstring& path)
{
    if (guid.IsNull() || path.empty()) {
        return false;
    }
    Entry& e = entries_[guid.value];
    e.doc = FxStackAsset{};
    e.path = path;
    e.loaded = true;
    e.valid = true;
    e.dirty = true;
    e.stamp = 0;
    e.revision = NextRevision();
    return true;
}

void FxStackLibrary::MarkSaved(AssetID guid)
{
    const auto it = entries_.find(guid.value);
    if (it == entries_.end() || !it->second.dirty) {
        return;
    }
    Entry& e = it->second;
    e.dirty = false;
    // 呼び出し側が書いたファイルの更新時刻を覚える (次の Get が自分の書き込みを読み直さない)
    e.stamp = StampOf(PathOf(guid));
}

bool FxStackLibrary::IsDirty(AssetID guid) const
{
    const auto it = entries_.find(guid.value);
    return it != entries_.end() && it->second.dirty;
}

void FxStackLibrary::Discard(AssetID guid)
{
    const auto it = entries_.find(guid.value);
    if (it == entries_.end() || !it->second.dirty) {
        return;
    }
    // 版は台帳全体で単調に進める。描画側の写し (viewKey 別) は identity か revision が変われば取り込み直す
    entries_.erase(it);
    ++revisionCounter_;
}

std::vector<AssetID> FxStackLibrary::DirtyDocuments() const
{
    std::vector<AssetID> out;
    for (const auto& kv : entries_) {
        if (kv.second.dirty) {
            out.push_back(AssetID{ kv.first });
        }
    }
    std::sort(out.begin(), out.end(), [](AssetID a, AssetID b) { return a.value < b.value; });
    return out;
}

bool FxStackLibrary::Save(AssetID guid, const std::wstring& path, std::string* errorMsg)
{
    const auto it = entries_.find(guid.value);
    if (it == entries_.end() || !it->second.valid) {
        if (errorMsg != nullptr) {
            *errorMsg = "fxstack document is not in the library";
        }
        return false;
    }
    Entry& e = it->second;
    const std::wstring dest = path.empty() ? PathOf(guid) : path;
    if (dest.empty()) {
        if (errorMsg != nullptr) {
            *errorMsg = "no destination path for the fxstack";
        }
        return false;
    }
    if (!SaveFxStack(dest, e.doc, errorMsg)) {
        return false;
    }
    e.dirty = false;
    e.stamp = StampOf(dest);
    return true;
}

} // namespace mye
