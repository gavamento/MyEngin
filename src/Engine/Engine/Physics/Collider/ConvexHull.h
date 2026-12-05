#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include <DirectXMath.h>

namespace mye {

// ---- 凸包 (M60f、Collider.shape=5) ----
// 背景: docs/history/physics-replay.md「Physics/Collider/ConvexHull.h / ConvexHull.cpp」
// メッシュ資産の CPU 頂点から凸多面体を作り、動的剛体の形状として使えるようにする
// (閉じた凸体なので SAT で分離軸と貫通量が出せる。shape=3 のスープは静的専用)。
// 生成は総当たりの逐次追加 (QuickHull ではない)。
// ★決定論: 生成は入力頂点の順序に依らない。頂点を (x, y, z, 元 index) の全順序でソートして
//   重複を落とし、「最遠点」「可視面」「面の統合」の選択はすべて index 昇順のタイブレーク。
//   `.mcvx` クック blob はフレッシュ生成とビット同一が契約 (.mmdl と同じ)

// 凸包の頂点数上限 (SAT の稜線×稜線軸は O(EA·EB))。上限に達したら以降の点を足さない =
// 真の凸包の部分集合になるだけで凸性は保たれる (遠い点から足すので入力順にも依らない)
inline constexpr int kConvexMaxVerts = 64;
// 単体多面体 (全面が三角形) の上限から導いた面数 / 稜線数の上限。面の統合は数を減らす
// だけなので、この 2 本を超えることはない (超えたら衝突側が黙って切り捨てる)
inline constexpr int kConvexMaxFaces = 2 * kConvexMaxVerts - 4;
inline constexpr int kConvexMaxEdges = 3 * kConvexMaxVerts - 6;

// 凸包の 1 面 (凸多角形)。三角形ではなく多角形なのは参照面クリップで 4 点接触を出すため
struct ConvexFace {
    float nx = 0, ny = 1, nz = 0; // 外向き単位法線 (ローカル、スケール未適用)
    float d = 0;                  // 支持平面 n·x = d
    int32_t first = 0;            // faceVerts 内の開始 index
    int32_t count = 0;            // 頂点数 (外から見て CCW、>= 3)
};

// SAT の稜線×稜線軸に使う稜線。f0/f1 は共有する 2 面 = Gauss map 枝刈りの材料
struct ConvexEdge {
    int32_t v0 = 0, v1 = 0; // 必ず v0 < v1 に正規化 (重複除去のキー)
    int32_t f0 = 0, f1 = 0;
};

struct ConvexHullData {
    std::vector<DirectX::XMFLOAT3> verts;
    std::vector<ConvexFace> faces;
    std::vector<int32_t> faceVerts; // faces[i].first から count 個が面 i の頂点列
    std::vector<ConvexEdge> edges;
    // 密度 1・スケール未適用の質量特性。inertia は重心まわりのフルテンソル (一般に非対角)
    float volume = 0.0f;
    DirectX::XMFLOAT3 com = { 0, 0, 0 };
    float inertia[3][3] = {};
    DirectX::XMFLOAT3 aabbMin = { 0, 0, 0 };
    DirectX::XMFLOAT3 aabbMax = { 0, 0, 0 };
    float boundRadius = 0.0f; // 形状原点からの最大頂点距離 (CCD の起動しきい値 / 粗い棄却)

    bool Valid() const
    {
        return verts.size() >= 4 && faces.size() >= 4 && volume > 0.0f;
    }
};

// 点群から凸包を生成する。false = 縮退 (点 / 線分 / 平面に潰れている)。そのとき out には
// 入力 AABB の箱が入る (すり抜けるより安全)。潰れた軸には extent の 1e-4 相当の最小厚みを与える
bool BuildConvexHull(const std::vector<DirectX::XMFLOAT3>& points, ConvexHullData& out);

// スケール適用後の質量特性 (四面体積分、密度 1)。inertia は重心まわりのフルテンソル。
// 非一様スケールでは慣性テンソルが相似変換にならないので、スケール後の頂点で積分し直す。
// スケールは絶対値で扱う (ApplyScaledExtents / ShapeVolumeWorld と同一規約)
void ConvexMassProperties(const ConvexHullData& h, float sx, float sy, float sz, float& volume,
                          DirectX::XMFLOAT3& com, float inertia[3][3]);

// 方向 (dx,dy,dz) に最も遠い頂点 index (同値は index 小)。SAT の支持点はここ 1 箇所
int32_t ConvexSupportLocal(const ConvexHullData& h, float dx, float dy, float dz);

// blob ⇄ 構造体 (`.mcvx` クック用)。Deserialize は境界検査つきで、破損ファイルでは false を返す
void SerializeConvexHull(const ConvexHullData& h, std::vector<uint8_t>& out);
bool DeserializeConvexHull(const uint8_t* p, size_t size, size_t& pos, ConvexHullData& out);

} // namespace mye
