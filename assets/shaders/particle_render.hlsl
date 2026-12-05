// CPU パーティクル描画 (ビルボード展開を VS で行う)
// DrawInstanced(4, count) + TRIANGLESTRIP。頂点入力なし (SV_VertexID / SV_InstanceID)

#include "common.hlsli" // LinearizeDepth (M55a) / FogFactor。register 宣言は含まないので衝突しない
#include "froxel_common.hlsli" // M57e: フロクセルのサンプル座標と受け持ちの分け方 (同上)
#include "ground_fog.hlsli" // M96: 地面の霧 (b6 / b7 / t32 / t33 / s8 を宣言する)
#include "particle_billboard.hlsli" // M63a: 四隅の回転/ストレッチとフリップブック (GPU バックエンドと共有)
// M63d: パーティクルのライティング。このファイルは register 宣言を持つので、空きスロットを include の前に
// 指定する (CPU 版は b0/t0-t3/s0 まで使用済み)。
// ★C++ の正本は RenderTypes.h の mye::particlelight:: の 4 定数 (規則 9 が下の #define と照合)
#define MYE_PARTICLE_LIGHT_SLOT_CB   b1
#define MYE_PARTICLE_LIGHT_SLOT_CSM  t4
#define MYE_PARTICLE_LIGHT_SLOT_IRR  t5
#define MYE_PARTICLE_LIGHT_SLOT_SAMP s1
#include "particle_light.hlsli"

cbuffer ParticleCB : register(b0)
{
    float4x4 gViewProj;
    float3   gCamRight;
    float    _p0;
    float3   gCamUp;
    float    _p1;
    uint     gBaseIndex;
    uint     gUseTexture;  // 0=procedural 円 / 1=フリップブックテクスチャ
    int      gFlipTilesX;
    int      gFlipTilesY;
    float    gFlipCycles;  // 寿命あたりのフリップブック周回数
    int      gBlendAdditive; // 1=additive (fog=減光) / 0=alpha (fog=色 lerp)
    int      gFogMode;       // -1=off / 0=linear 1=exp 2=exp2
    float    _p2;
    float3   gCameraPos;
    float    gFogDensity;
    float3   gFogColor;
    float    gFogStart;
    float    gFogEnd;
    // M42b: ソフトパーティクル
    float    gSoftFade; // 深度フェード距離 (0=off)。ParticleCurves.h::SoftFadeFactor と同一式
    float    gNearZ;    // 深度線形化用 (common.hlsli::LinearizeDepth へ渡す)
    float    gFarZ;
    // ---- M57e: フロクセル (末尾 append。0 = その機能の演算を通らない) ----
    int      gFroxelEnabled;
    float    gFroxelNearZ;
    float    gFroxelFarZ;
    float    gFroxelSlices;
    float2   gFroxelScreenSize; // SV_Position → uv
    float2   _froxelPad;
    // ---- M63a: ビルボード変換 (末尾 append。0 = その機能の演算を通らない) ----
    int      gBillboardMode; // 0=corner 素通し / 1=回転・ストレッチを適用
    float3   _billboardPad;
    // ---- M63c: フリップブック (末尾 append。0 = その機能の演算を通らない) ----
    // ★gFlipMode が 0 のとき PS は VS が送ってきた flip を読まず、その場で age から作る (M42c の式)。
    //   CPU 充填ループの値はラスタライザ補間を通らない別の道の値で、最下位ビットが動きうる
    int      gFlipMode;  // 0=PS が age から作る / 1=VS 経由の連続コマ位置を使う
    int      gFlipBlend; // 1=隣のコマと frac で補間 (PS の Sample が 2 回になる)
    float2   _flipPad;
    // ---- M63d: ライティング (末尾 append。0 = その機能の演算を通らない) ----
    // ★gLightingMode が 0 のとき VS も PS も ParticleLightAt を 1 度も呼ばない
    //   (ライト 0 本でもアンビエントが 0 でなければ env が乗って色が動く)
    int      gLightingMode;       // 0=unlit / 1=粒子単位 (VS) / 2=画素単位 (球面法線)
    float    gLightWrap;
    float    gLightIntensity;
    int      gLightReceiveShadow; // 平行光の CSM 影を受けるか
};

struct ParticleInstance
{
    float3 pos;
    float  size;
    float4 color;
    float  age;   // [0,1] 寿命係数
    // ---- M63a: 回転 / ストレッチ / コマ位置 (構造体は 48B) ----
    // CPU 側 (CpuParticleBackend.cpp の ParticleInstance) が畳んで送る 3 スカラ (速度は送られてこない)
    float  rot;       // 回転角 [rad] (初期回転 + 角速度*経過 + 速度の画面角)
    float  stretch;   // 長軸倍率 (1.0 = 伸ばさない)
    float  flipFrame; // フリップブックの連続コマ位置 (M63c)
};
StructuredBuffer<ParticleInstance> gParticles : register(t0);

Texture2D    gTex   : register(t1);
Texture2D    gDepth : register(t2); // M42b: シーン深度 (read-only DSV とセットでバインド)
Texture3D    gFroxelVolume : register(t3); // M57e (rgb=積算内向き散乱 / a=透過率)
SamplerState gSamp  : register(s0); // LINEAR/CLAMP — froxel もこれを流用する

struct VSOut
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float4 color : COLOR0;
    float  age   : TEXCOORD1;
    float  dist  : TEXCOORD2; // カメラからのワールド距離 (フォグ用)
    float  viewZ : TEXCOORD3; // ビュー空間深度 (M42b ソフトフェード用、= clip.w)
    float  flip  : TEXCOORD4; // M63c: 連続コマ位置 (CPU が充填ループで畳んだもの)
    // M63d: ワールド座標。画素単位ライティング (gLightingMode==2) の CSM と点光源距離用
    float3 posW  : TEXCOORD5;
};

VSOut VSMain(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
    const ParticleInstance p = gParticles[gBaseIndex + iid];
    const float2 corner = float2((vid & 1) ? 1.0f : -1.0f, (vid & 2) ? -1.0f : 1.0f);
    // M63a: ★この分岐が既定エミッタの絵をビット保存している唯一の仕掛け。rot=0 / stretch=1 でも通せば
    //   `x*1.0` と `cos(0)` 乗算が入って最下位ビットが動きうる (外すと golden が全部赤くなる)
    float2 c = corner;
    if (gBillboardMode != 0) {
        c = ParticleBillboardCorner(corner, p.rot, p.stretch);
    }
    const float3 world = p.pos + (gCamRight * c.x + gCamUp * c.y) * p.size;

    VSOut o;
    o.pos = mul(float4(world, 1.0f), gViewProj);
    o.uv = corner * 0.5f + 0.5f;
    o.color = p.color;
    o.age = p.age;
    o.dist = length(world - gCameraPos);
    o.viewZ = o.pos.w; // 透視投影では clip.w = ビュー空間 z
    // M63c: フリップブックの連続コマ位置。CPU が畳んで送ってくるので VS は素通し (GPU バックエンドは VS で作る)
    o.flip = p.flipFrame;
    o.posW = world; // M63d: 画素単位ライティング用 (mode 0/1 では PS が読まない)
    // M63d: 粒子単位ライティング。受光を色へ畳むので補間子は増えない。
    // ★法線は -gPlCamFwd 固定、位置は四隅ではなく粒子の中心 (p.pos)。四隅で測ると板の上に光の
    //   グラデーションが乗る。p.pos には比較モードの横オフセットが既に入っている
    if (gLightingMode == 1) {
        o.color.rgb *= ParticleLightAt(-gPlCamFwd.xyz, p.pos, gLightWrap, gLightIntensity,
                                       gLightReceiveShadow, gSamp);
    }
    return o;
}

// 距離フォグ係数 (粒子は additive = 減光 / alpha = フォグ色へ補間、と分かれるので色ではなく係数が要る)。
// 式は common.hlsli::FogFactor (GPU バックエンドと共有)。ここは CB フィールドを束ねるだけ
float ParticleFogFactor(float dist)
{
    return FogFactor(gFogMode, gFogDensity, gFogStart, gFogEnd, dist);
}

float4 PSMain(VSOut i) : SV_Target
{
    float4 col;
    if (gUseTexture != 0)
    {
        // フリップブック: 連続コマ位置でタイルを選ぶ (tilesX*tilesY コマ)。タイル分割と 2 コマ補間は
        // particle_billboard.hlsli の SampleFlipTile (GPU バックエンドの PS も同じ 1 本を呼ぶ)。
        // ★gFlipMode==0 の枝は `i.age * gFlipCycles * (float)tiles` をこの場で評価する
        //   (既存 golden のビット保存条件。VS 経由の値へ置き換えない)
        const uint tx = (uint)max(1, gFlipTilesX);
        const uint ty = (uint)max(1, gFlipTilesY);
        const uint tiles = tx * ty;
        const float frame = (gFlipMode != 0) ? i.flip : (i.age * gFlipCycles * (float)tiles);
        const float4 tex = SampleFlipTile(gTex, gSamp, i.uv, frame, tx, ty, gFlipBlend != 0);
        col = float4(i.color.rgb * tex.rgb, i.color.a * tex.a);
    }
    else
    {
        // procedural ソフト円形 (テクスチャ未指定時)
        const float2 d = i.uv * 2.0f - 1.0f;
        float m = saturate(1.0f - dot(d, d));
        m *= m;
        col = float4(i.color.rgb * m, i.color.a * m);
    }

    // ---- M63d: ライティング。col が確定した直後・フォグの前に挿す ----
    // 順序は 色 → ライティング → フォグ → フロクセル → ソフトフェード。
    // ★フォグより前 (受光はアルベド側の量、フォグはカメラへ届くまでの媒質)。
    //   入れ替えると霧の中の粒子だけ影が濃くなる。
    //   フロクセル / ApplyFog とは物理量も場所も別物なので二重計上にはならない
    if (gLightingMode == 2) {
        // 球面法線は回転・ストレッチを通す前の corner (= uv) から作る (変換後から作ると陰影が一緒に回る)
        const float3 n = ParticleSphericalNormal(i.uv * 2.0f - 1.0f, gCamRight, gCamUp,
                                                 gPlCamFwd.xyz);
        col.rgb *= ParticleLightAt(n, i.posW, gLightWrap, gLightIntensity,
                                   gLightReceiveShadow, gSamp);
    }

    // フォグ (M32c): additive は減光、alpha はフォグ色へ補間。
    // M96: 地面の霧。加算合成には内向き散乱を足さない (フロクセルと同じ理由)
    if (gBlendAdditive != 0) {
        col.rgb = GroundFogCompositeAdditive(col.rgb, i.posW, i.pos.xy);
    } else {
        col.rgb = GroundFogComposite(col.rgb, i.posW, i.pos.xy);
    }
    // M57e: フロクセル on のとき、解析フォグは「視線がグリッドを出てから粒子まで」の残り区間だけ
    // (グリッドの中は f が厳密に 0。deferred_light と同じ規約)
    float fogDist = i.dist;
    if (gFroxelEnabled != 0) {
        fogDist = i.dist * (1.0f - FroxelParticleHandoff((float)gFroxelEnabled, i.viewZ, gFroxelFarZ));
    }
    const float f = ParticleFogFactor(fogDist);
    if (gBlendAdditive != 0) {
        col.rgb *= (1.0f - f);
    } else {
        col.rgb = lerp(col.rgb, gFogColor, f);
    }
    // M57e: フロクセルの合成。加算合成には内向き散乱を足さない (正本: froxel_common.hlsli の
    // FroxelCompositeParticle。GPU バックエンドと共有)
    if (gFroxelEnabled != 0) {
        col.rgb = FroxelCompositeParticle(gFroxelVolume, gSamp, i.pos.xy, gFroxelScreenSize,
                                          i.viewZ, gFroxelSlices, gFroxelNearZ, gFroxelFarZ,
                                          col.rgb, gBlendAdditive != 0);
    }

    // ソフトパーティクル (M42b): シーン深度との差でフェード。0=off (分岐に入らない)。
    // ParticleCurves.h::SoftFadeFactor と同一式 (selftest はそちらを検証)
    if (gSoftFade > 0.0f) {
        const float sceneZ =
            LinearizeDepth(gDepth.Load(int3(int2(i.pos.xy), 0)).r, gNearZ, gFarZ);
        const float fade = saturate((sceneZ - i.viewZ) / max(gSoftFade, 1e-4f));
        col *= fade; // rgb + a 両方 -> additive/alpha どちらのブレンドでも正しく消える
    }
    return col;
}
