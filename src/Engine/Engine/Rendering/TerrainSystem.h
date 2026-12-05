#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include <DirectXMath.h>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Engine/Asset/TerrainAsset.h"
#include "Engine/Renderer/Pipeline/FrustumCull.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Passes/TerrainPass.h" // M58d: TerrainSurface (レイヤ bind の正本)

namespace mye {

class World;

// 地形のチャンク分割 + 視錐台カリング (M58b、spec §6.5)。
// 背景: docs/history/engine-core.md「TerrainSystem.h — 定数と LOD / スカートの設計」
// 描画専用レーン (ワールドハッシュに載らない)。分割・メッシュ生成・カリングは全部純関数で、
// GPU バッファを作るのは TerrainSystem::Collect の中の MeshLibrary::Register 1 箇所だけ

// チャンク 1 辺のタイル数の許容範囲。
// ★既定値 32 は Components.h の TerrainComponent.chunkTiles にも数値リテラルで書いてある (同時に変える)
inline constexpr int32_t kTerrainMinChunkTiles = 2;
inline constexpr int32_t kTerrainMaxChunkTiles = 256;
inline constexpr int32_t kTerrainDefaultChunkTiles = 32;

// ---- LOD (M58e) ----
// LOD n = 頂点格子を 2^n texel おきに間引いたメッシュ (三角数は 1/4^n)。選択も刻みもこのヘッダに閉じる
inline constexpr uint32_t kTerrainLodCount = 3;

inline constexpr uint32_t TerrainLodStride(uint32_t lod)
{
    return 1u << (lod < kTerrainLodCount ? lod : kTerrainLodCount - 1);
}

// スカート深さの安全率 (M58e)。ラスタライズのフィル規則で残りうる 1 画素の隙間への逃げ
inline constexpr float kTerrainSkirtMargin = 1.25f;

// チャンク 1 枚 (純データ)。頂点格子はハイトマップの texel 格子そのもの —
// タイル (tx, tz) の 4 隅が texel (tx, tz)..(tx+1, tz+1) に対応する。
struct TerrainChunk {
    uint32_t chunkX = 0; // チャンク格子座標 (デバッグ表示 / LOD の隣接判定 (M58e) 用)
    uint32_t chunkZ = 0;
    uint32_t tileX0 = 0; // 担当タイルの開始 (= 頂点格子の開始 texel でもある)
    uint32_t tileZ0 = 0;
    uint32_t tilesX = 0; // 担当タイル数。右端 / 奥端のチャンクだけ端数になる
    uint32_t tilesZ = 0;
    // 地形ローカル空間の AABB (中心原点)。y はこのチャンクが実際に含む高さの min/max
    DirectX::XMFLOAT3 localMin = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 localMax = { 0.0f, 0.0f, 0.0f };
};

// 分割結果。chunks の並びは z 外側 / x 内側の固定順 (決定的)。
struct TerrainChunkLayout {
    uint32_t chunkTiles = 0;
    uint32_t countX = 0;
    uint32_t countZ = 0;
    // M58e: 解決済みの LOD 段数とスカート深さ (記録)。lodCount == 1 = LOD 無効 = スカートも出ない
    uint32_t lodCount = 1;
    float skirtDepth = 0.0f;
    std::vector<TerrainChunk> chunks;

    const TerrainChunk* At(uint32_t cx, uint32_t cz) const;
};

// chunkTiles の丸め (範囲外・0・負値を必ず有効値へ落とす)。純関数
uint32_t ClampChunkTiles(int32_t requested);

// ハイトマップを chunkTiles 単位で分割し、各チャンクの AABB まで埋める。
// data が Valid() でなければ false (out は空)。純関数
bool BuildChunkLayout(const TerrainAsset::TerrainData& data, int32_t chunkTiles,
                      TerrainChunkLayout& out);

// LOD n のストライドで、チャンク 1 辺のタイル範囲を刻んだ texel 列を作る (M58e)。純関数。
// ★末尾は必ずチャンクの端にする (端数タイルは最後のセルだけ短くなる)。stride の倍数で切り上げると、
//   隣接チャンクどうしが縁を共有できない。
// 出力は cells+1 個 (tiles==0 なら開始 texel 1 個だけ)
void TerrainLodSamples(uint32_t tile0, uint32_t tiles, uint32_t stride,
                       std::vector<uint32_t>& out);

// カメラ空間深度から LOD 段を選ぶ (M58e)。純関数。
// lodDistance <= 0 = LOD 無効 (常に 0)。切替距離は lodDistance * 2^n。viewZ が負 / NaN は 0 に倒す
uint32_t SelectTerrainLod(float viewZ, float lodDistance);

// LOD 境界で生じうる縁の最大段差 (ワールド Y 単位) を測る (M58e)。純関数。
// スカートをこの値ぶん下ろせば、隣接する 2 枚の面の縦方向の区間が必ず重なる = 穴が開かない。
// 外周の縁は隣が居ないので数えない
float ComputeMaxLodEdgeGap(const TerrainAsset::TerrainData& data,
                           const TerrainChunkLayout& layout, uint32_t lodCount);

// スカートぶん各チャンク AABB の下端を下げる (M58e)。BuildChunkLayout → ComputeMaxLodEdgeGap の後に呼ぶ。
// 下げないと「上面は視錐台の外だがスカートは見えている」チャンクをカリングが落とす
void ExpandLayoutForSkirt(TerrainChunkLayout& layout, uint32_t lodCount, float skirtDepth);

// チャンク 1 枚の頂点 / インデックスを組む。純関数。
//
// ★法線は地形全体の texel 座標で中心差分を取る (チャンク内で閉じると継ぎ目がライティングの線として出る)。
// タンジェントは持たない (common.hlsli の PerturbNormal が画面微分から TBN を組む)。
//
// M58e: lod > 0 で頂点格子を 2^lod texel おきに間引く。skirtDepth > 0 で、隣接チャンクがある縁にだけ
// スカート (真下へ伸ばした帯) を足す。外周の縁には出さない (地形の外側に垂直な壁が立つ)。
// スカートの表はチャンクの外向き (両チャンクが互いに外を向いて出す)
void BuildChunkMesh(const TerrainAsset::TerrainData& data, const TerrainChunk& chunk,
                    std::vector<MeshVertex>& outVerts, std::vector<uint32_t>& outIndices,
                    uint32_t lod = 0, float skirtDepth = 0.0f);

// 視錐台に入るチャンクの index を outVisible へ積む (層の並び順を保つ)。
// 戻り値 = 可視数。純関数
size_t CullChunks(const TerrainChunkLayout& layout, const Frustum& frustum,
                  const DirectX::XMFLOAT4X4& world, std::vector<uint32_t>& outVisible);

// 地形のレイヤ表 (アセット) → 描画側の bind (TerrainSurface) へ解決する (M58d)。
// テクスチャのロードとスプラットマップの GPU 化もここで行う (ヘッドレスなら AssetID は空のまま返る)。
// レイヤ数に満たないスロットは tint.a = 0 で殺す (シェーダが有効フラグを掛けてから合計 1 へ再正規化する)。
// レイヤが 1 枚も無い地形は単色 (くすんだ緑) に倒す。
// srcPath = `.terrain.json` の絶対パス (レイヤの相対パス解決の基準)
TerrainSurface BuildTerrainSurface(const TerrainAsset::TerrainData& data,
                                   const std::wstring& srcPath, TextureLibrary& textures);

// 地形インスタンス 1 件を組み立てるパラメータ (M58e)。そのままキャッシュのキーになる —
// ここに入っている値を変えるとメッシュそのものが別物になるため。
struct TerrainBuildParams {
    int32_t chunkTiles = kTerrainDefaultChunkTiles;
    uint32_t lodCount = 1; // LOD 段数。1 = LOD 無効 = スカートも出ない
    // スカート深さ。< 0 = スカート無し (A/B 用) / 0 = 自動 (ComputeMaxLodEdgeGap 由来) /
    // > 0 = 明示指定。自動が既定なのは「勘で決めた深さ」が絵にしか現れないため
    float skirtDepth = 0.0f;
};

// 描画側 (M58c の TerrainPass) へ渡す可視チャンク 1 件。
struct TerrainDrawItem {
    AssetID mesh = {};
    DirectX::XMFLOAT4X4 world = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    float viewZ = 0.0f; // ソート / LOD 選択 (M58e) 用。RenderItem::viewZ と同じ規約
    uint32_t lod = 0;   // M58e: このチャンクに選ばれた LOD 段 (診断 / selftest 用)
    // レイヤ表や高さを引くための参照。TerrainSystem のキャッシュを指す (キャッシュを捨てるまで有効)
    const TerrainAsset::TerrainData* terrain = nullptr;
    EntityID entity = {};
    uint32_t chunkIndex = 0;
    // M58d: 解決済みのレイヤ bind。地形単位の値だが、描画側が並べ替えるのでチャンクごとに複製して持つ
    TerrainSurface surface;
};

// 地形インスタンスのキャッシュ + 収集。RenderSystem が 1 つ持つ想定 (M58c で配線)。
class TerrainSystem {
public:
    // World の TerrainComponent を走査し、未構築の地形を (ロード → 分割 → メッシュ登録) して
    // から視錐台で間引き、可視チャンクを out へ積む。
    //
    // ★キャッシュは unordered_map だが走査順には使わない。出力順は ForEachArchetype/row +
    //   layout.chunks の固定順だけで決まる (描画順が揺れると絵が非決定になる)
    // 戻り値 = 検査したチャンク総数 (out.size() が可視数)
    uint32_t Collect(World& world, MeshLibrary& meshes, TextureLibrary& textures,
                     const std::wstring& assetsRoot, const Frustum& frustum,
                     const DirectX::XMFLOAT4X4& view, std::vector<TerrainDrawItem>& out);

    uint32_t LastChunkCount() const { return lastTotal_; }
    uint32_t LastVisibleCount() const { return lastVisible_; }
    // M58e: 直近の Collect で LOD 段 lod が選ばれた可視チャンク数 (HUD / selftest 用)
    uint32_t LastLodCount(uint32_t lod) const
    {
        return lod < kTerrainLodCount ? lastLodCounts_[lod] : 0;
    }
    size_t CacheSize() const { return cache_.size(); }
    // 地形アセットを焼き直したとき (M58f のブラシ) に呼ぶ。次の Collect で作り直す
    void Clear() { cache_.clear(); }

private:
    struct Entry {
        TerrainAsset::TerrainData data;
        TerrainChunkLayout layout;
        // M58e: [chunkIndex * lodCount + lod]。LOD 無効なら lodCount == 1 =
        // M58d までと同じ「チャンクごとに 1 本」
        std::vector<AssetID> chunkMeshes;
        TerrainSurface surface; // M58d: レイヤ bind (地形単位)
        uint32_t lodCount = 1;  // M58e: 実際に焼いた段数
        bool valid = false;     // false = ロードに失敗した (毎フレーム再試行しない)
    };

    // source (assets\ 相対) + 組み立てパラメータをキーに構築済みインスタンスを引く。失敗も含めてキャッシュする
    const Entry* Acquire(const char* source, const TerrainBuildParams& params, MeshLibrary& meshes,
                         TextureLibrary& textures, const std::wstring& assetsRoot);

    std::unordered_map<std::wstring, Entry> cache_;
    std::vector<uint32_t> visibleScratch_; // Collect 内で再利用 (毎フレームの確保を避ける)
    uint32_t lastTotal_ = 0;
    uint32_t lastVisible_ = 0;
    uint32_t lastLodCounts_[kTerrainLodCount] = {};
};

} // namespace mye
