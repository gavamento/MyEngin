// 地形のスプラットブレンド (M58d、spec §6.5)。deferred_terrain.hlsl と forward_terrain.hlsl の唯一の共有本体
// (地表の色と法線の作り方は両パスで同一でなければならない)。register を 9 個持つ用途別の共有ヘッダ。
// ★スロットは t20 以降 (ホストパスは Deferred 光パスが t0-t16、Forward が t0-t9)。
//   C++ の正本は TerrainPass.h の kTerrainSplatSrvSlot / kTerrainAlbedoSrvSlot / kTerrainNormalSrvSlot
//   (食い違うと地形だけが真っ黒になる。規則 9 が照合)。
// ★サンプラは増やさない。ホストが張った s0 (異方性 WRAP) と s2 (LINEAR CLAMP) を借りる

#ifndef MYE_TERRAIN_COMMON_INCLUDED
#define MYE_TERRAIN_COMMON_INCLUDED

// スプラットは RGBA8 の 4 チャンネル = レイヤ 4 枚が上限。
// C++ の TerrainPass.h::kTerrainLayerCount / TerrainAsset::kMaxLayers と同値
#define MYE_TERRAIN_LAYERS 4

Texture2D gTerrainSplat        : register(t20);
Texture2D gTerrainAlbedo[MYE_TERRAIN_LAYERS] : register(t21);
Texture2D gTerrainNormal[MYE_TERRAIN_LAYERS] : register(t25);

// TerrainPass.cpp の TerrainObjectCB と同一レイアウト (224 バイト)。フィールドは末尾 append + 16 バイト境界
cbuffer TerrainObject : register(b4)
{
    float4x4 gTerrainWorld;
    float4   gTerrainSurface;                        // x=metallic y=roughness z=RT を受けるか (Deferred のみ) w=跡の凹みの深さ [m] (M96)
    float4   gTerrainTint[MYE_TERRAIN_LAYERS];       // rgb=リニア色 a=レイヤ有効フラグ
    float4   gTerrainTiling[MYE_TERRAIN_LAYERS];     // xy=繰り返し回数 zw=予約
    float4   gTerrainTrail;                          // rgb=跡の色 (リニア) w=跡の強さ (0 = 跡を描かない) (M96 sub-13)
};

// ブレンド結果。albedo はリニア、normalTS は接空間 (未正規化でよい — 呼び手が
// PerturbNormal へ渡す前に normalize する)
struct TerrainSurfaceSample
{
    float3 albedo;
    float3 normalTS;
};

// uv = 地形全体を [0,1] に張った正規化座標 (ワールド XZ 由来)。レイヤごとの繰り返しは tiling を掛けて作る。
// 重みは再正規化する (レイヤ数が 4 未満で、殺したチャンネルに重みが残るケースの保険)。
// ★合計 0 はレイヤ 0 の 100% へ倒す (NaN を GBuffer へ書くと以降のパス全部で腐る)。
// ★分岐を持たない (未設定レイヤにも白 / 平坦法線の 1x1 が bind されている前提。`if` で読み分けると
//   PerturbNormal の ddx/ddy が壊れる)
TerrainSurfaceSample SampleTerrainSurface(SamplerState layerSamp, SamplerState splatSamp,
                                          float2 uv)
{
    float4 w = gTerrainSplat.Sample(splatSamp, uv);
    // 有効フラグ (tint.a) を掛けてから合計 1 へ
    float4 mask = float4(gTerrainTint[0].a, gTerrainTint[1].a, gTerrainTint[2].a,
                         gTerrainTint[3].a);
    w *= mask;
    const float total = dot(w, 1.0f);
    w = (total > 1e-5f) ? (w / total) : float4(1.0f, 0.0f, 0.0f, 0.0f);

    TerrainSurfaceSample o;
    o.albedo = float3(0.0f, 0.0f, 0.0f);
    o.normalTS = float3(0.0f, 0.0f, 0.0f);
    [unroll] for (int i = 0; i < MYE_TERRAIN_LAYERS; ++i) {
        const float2 luv = uv * gTerrainTiling[i].xy;
        // アルベドは _SRGB フォーマットで bind してあるのでサンプル結果は既にリニア
        o.albedo += gTerrainAlbedo[i].Sample(layerSamp, luv).rgb * gTerrainTint[i].rgb * w[i];
        // 接空間法線の重み付き平均 (混ぜてから正規化する)
        const float3 nTS = gTerrainNormal[i].Sample(layerSamp, luv).xyz * 2.0f - 1.0f;
        o.normalTS += nTS * w[i];
    }
    return o;
}

#endif // MYE_TERRAIN_COMMON_INCLUDED
