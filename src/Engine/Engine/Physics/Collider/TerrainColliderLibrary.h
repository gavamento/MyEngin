#pragma once
#include <memory>
#include <string>
#include <unordered_map>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Engine/Asset/TerrainAsset.h"

namespace mye {

// 地形コライダー (M59i)。sim レーン専用の地形データで、描画側 TerrainSystem のキャッシュとは別物。
// ★物理が描画のキャッシュを読まない — 「絵を出したかどうか」で sim が変わる (ヘッドレス / --warp)
// Y 範囲はロード時に 1 回だけ測って持つ (毎回だと O(W*H))
// 背景: docs/history/physics-replay.md「Physics/Collider/TerrainColliderLibrary.h — 描画のキャッシュと分けた理由」
struct TerrainCollisionData {
    TerrainAsset::TerrainData data;
    float minHeight = 0.0f; // ワールド Y (heightBase 込み)
    float maxHeight = 0.0f;
};

// AssetID → 地形コリジョンデータの lazy ロード + キャッシュ。EngineLoop が所有する。
// `.terrain.json` のパスは assetguid::ResolvePath (.meta の GUID) で引く
class TerrainColliderLibrary {
public:
    // 未登録 / 解決できないパス / 壊れた地形 = nullptr (呼び出し側は shape=4 を無視する)
    const TerrainCollisionData* Get(AssetID terrainAsset);
    // 任意データの直接登録 (selftest / 手続き生成地形用)。同 ID は差し替え
    void Register(AssetID id, TerrainAsset::TerrainData data);
    void Clear() { cache_.clear(); }

private:
    // unique_ptr = 返したポインタが以降の Get (rehash) で無効にならないため
    std::unordered_map<uint64_t, std::unique_ptr<TerrainCollisionData>> cache_;
    // 解決に失敗した ID を覚えて毎 tick のロード試行を止める (負のキャッシュ)
    std::unordered_map<uint64_t, bool> failed_;
};

// モジュール注入 (meshcol:: / physmat:: と同型)。EngineLoop が Install し、破棄前に必ず外す。メインスレッド専用
namespace terraincol {
void Install(TerrainColliderLibrary* lib);
TerrainColliderLibrary* Library();                     // 未接続 = nullptr
const TerrainCollisionData* Resolve(AssetID id);       // 未接続 / 未登録 / null ID = nullptr
} // namespace terraincol

} // namespace mye
