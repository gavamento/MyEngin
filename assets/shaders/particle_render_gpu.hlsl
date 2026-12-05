// GPU パーティクル描画: alive list + pool から直接ビルボード生成
// DrawInstancedIndirect (InstanceCount は CopyStructureCount で GPU 上のみで確定)

#include "particle_gpu_common.hlsli"
// M57追補: フロクセルの受け持ちと合成 (register 宣言を持たない純関数)。
// particle_gpu_common.hlsli 側には入れない (あちらは emit/sim CS も読むので、描画専用のものを持ち込まない)
#include "froxel_common.hlsli"
#include "ground_fog.hlsli" // M96: 地面の霧 (b6 / b7 / t32 / t33 / s8 を宣言する)
// M63a: 四隅の回転/ストレッチ。CPU バックエンド (particle_render.hlsl) と同じ 1 本を呼ぶ (spec 7.5)
#include "particle_billboard.hlsli"
// M63d: パーティクルのライティング。このファイルは register 宣言を持つので、
// 空きスロットを include の前に指定する。
// ★CPU 版 (particle_render.hlsl) とは番号が違う (こちらは b1 = GpuRenderCB / t3 = フリップブック /
//   t4 = フロクセルが占有済み)。CPU 側を動かして揃えようとしない。
// ★C++ の正本は RenderTypes.h の mye::particlelight:: の 4 定数 (規則 9 が下の #define と照合)
#define MYE_PARTICLE_LIGHT_SLOT_CB   b2
#define MYE_PARTICLE_LIGHT_SLOT_CSM  t5
#define MYE_PARTICLE_LIGHT_SLOT_IRR  t6
#define MYE_PARTICLE_LIGHT_SLOT_SAMP s1
#include "particle_light.hlsli"

cbuffer GpuRenderCB : register(b1)
{
    float4x4 gViewProj;
    float3   gCamRight;
    float    _q0;
    float3   gCamUp;
    float    _q1;
    float    gOffsetX; // 比較モードの横オフセット
    float3   _q2;
    // ---- M61g: ローカルシミュレーション空間 (末尾 append。C++ 側 GpuRenderCB と一致) ----
    float4x4 gEmitterWorld; // transpose 済み (mul(float4, M) 規約は gViewProj と同じ)
    float4   gSpaceParams;  // x = simulationSpace (1 = pos を gEmitterWorld で変換), yzw = 予約
    // ---- M57追補: 解析フォグ + フロクセル (末尾 append。C++ 側 GpuRenderCB と一致) ----
    // ★gSpaceParams.yzw の予約枠は使わない (あれは M61g「シミュレーション空間」のブロック)。
    //   フラグを float で持つのは GpuParticleCB の流儀
    float4   gFogParams;      // x=fogMode (-1=off/0=linear/1=exp/2=exp2) y=density z=start w=end
    float4   gFogColorBlend;  // xyz=フォグ色, w=blendAdditive (1=加算 / 0=alpha)。
                              // 必ず一緒に読む 2 つなので同じ float4 に置いている
    float4   gCameraPosParam; // xyz=カメラ位置 (VS の dist 用), w=予約
    float4   gFroxelParams;   // x=enabled, y=nearZ, z=farZ, w=sliceCount
    float4   gFroxelScreen;   // xy=画面サイズ (px。SV_Position → uv), zw=予約
    // ---- M63a/M63b: ビルボード変換 (末尾 append。C++ 側 GpuRenderCB と一致) ----
    // x=billboardMode (0=corner 素通し / 1=回転・ストレッチ), y=stretchScale (0=off),
    // z=stretchMax, w=useRotation (x とは別物 — CPU の分岐を GPU でも同じ形で通すため)
    float4   gBillboardParams;
};

StructuredBuffer<GpuParticle> gPoolSRV : register(t0);
StructuredBuffer<uint> gAliveList : register(t1);
Texture2D gDepth : register(t2); // M42b: シーン深度 (PS のみ。read-only DSV とセット)
Texture2D gTex   : register(t3); // M42c: フリップブックテクスチャ (未使用時は白)
// M57追補: フロクセル (rgb=積算内向き散乱 / a=透過率)。
// ★CPU 版は t3 だが、こちらは t4 (froxel::kGpuParticleSrvSlot。規則 9 が照合)
Texture3D gFroxelVolume : register(t4);
SamplerState gSamp : register(s0); // LINEAR/CLAMP — froxel もこれを流用する

// ---- M42追補: カーブ評価の HLSL ミラー (正本は ParticleCurves.h)。描画専用なので common 側には入れない ----
// ★lerp を使わず `a + (b - a) * f` と明示展開する (C++ の EvalParticleColor と同じ演算列。
//   lerp は mad へ畳まれて最下位ビットが動きうる)
// ★中間キーが無効 (T が (0,1) の外) なら begin→end の 2 点線形へ縮退する (既存コンテンツのビット保存)

// 寿命係数 age∈[0,1] での色。キー: begin(0) / [colorMid1@T1] / [colorMid2@T2] / end(1)
float4 EvalParticleColorGpu(float age)
{
    age = saturate(age);
    float t[4];
    float4 c[4];
    int n = 0;
    t[0] = 0.0f;
    c[0] = gColorBegin;
    n = 1;
    if (gParams5.x > 0.0f && gParams5.x < 1.0f)
    {
        t[n] = gParams5.x;
        c[n] = gColorMid1;
        ++n;
    }
    if (gParams5.y > 0.0f && gParams5.y < 1.0f)
    {
        t[n] = gParams5.y;
        c[n] = gColorMid2;
        ++n;
    }
    t[n] = 1.0f;
    c[n] = gColorEnd;
    ++n;

    // T 昇順に挿入ソート (n<=4、安定) — C++ 側と同じ
    for (int i = 1; i < n; ++i)
    {
        for (int j = i; j > 0 && t[j] < t[j - 1]; --j)
        {
            const float tswap = t[j];
            t[j] = t[j - 1];
            t[j - 1] = tswap;
            const float4 cswap = c[j];
            c[j] = c[j - 1];
            c[j - 1] = cswap;
        }
    }
    for (int k = 0; k + 1 < n; ++k)
    {
        if (age <= t[k + 1])
        {
            const float span = t[k + 1] - t[k];
            const float f = (span > 1e-6f) ? (age - t[k]) / span : 0.0f;
            return c[k] + (c[k + 1] - c[k]) * f;
        }
    }
    return c[n - 1];
}

// 寿命係数 age∈[0,1] でのサイズ倍率。キー: 1.0(0) / [sizeMidScale@sizeMidT] / sizeEndScale(1)
float EvalParticleSizeScaleGpu(float age)
{
    age = saturate(age);
    const float midT = gParams5.w;
    const float midScale = gParams5.z;
    const float endScale = gParams.z;
    if (midT > 0.0f && midT < 1.0f)
    {
        if (age <= midT)
        {
            return 1.0f + (midScale - 1.0f) * (age / midT);
        }
        const float f = (age - midT) / (1.0f - midT);
        return midScale + (endScale - midScale) * f;
    }
    return 1.0f + (endScale - 1.0f) * age;
}

struct VSOut
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float4 color : COLOR0;
    float  viewZ : TEXCOORD1; // M42b: ビュー空間深度 (= clip.w)
    float  age   : TEXCOORD2; // M42c: [0,1] 寿命係数 (フリップブック用)
    // M57追補: カメラからのワールド距離 (解析フォグ用)。
    // ★viewZ で代用しない (放射距離ではなく、画面端で ~15% ずれて CPU 粒子と霧の濃さが食い違う)
    float  dist  : TEXCOORD3;
    // M63c: フリップブックの連続コマ位置。CPU は充填ループで畳んで送ってくるので、GPU は VS がここを作る
    float  flip  : TEXCOORD4;
    // M63d: ワールド座標 (画素単位ライティング gParams7.x==2 用)。CPU 版の VSOut::posW と同じ意味
    // (gOffsetX / renderOffsetX を足した後の「描かれる場所」)
    float3 posW  : TEXCOORD5;
};

VSOut VSMain(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
    const GpuParticle p = gPoolSRV[gAliveList[iid]];
    const float age = saturate(1.0f - p.life * p.invLife);
    // M42追補: 多点グラデーション。中間キーが無効なら 2 点線形へビット同一に縮退する
    const float size = p.size0 * EvalParticleSizeScaleGpu(age);
    const float4 color = EvalParticleColorGpu(age);

    const float2 corner = float2((vid & 1) ? 1.0f : -1.0f, (vid & 2) ? -1.0f : 1.0f);
    // M61g: ローカル空間 (simulationSpace=1) はプールの pos がエミッタローカル座標なので、
    // ここでワールドへ変換する。
    // ビルボードサイズにはスケールを適用しない (v1 制限)
    float3 basePos = p.pos;
    if (gSpaceParams.x != 0.0f)
    {
        basePos = mul(float4(p.pos, 1.0f), gEmitterWorld).xyz;
    }
    // M63a: 回転。CPU 側 particle_render.hlsl と同一の分岐・同一の関数を通る。
    // 角度は閉形式 rot0 + rotVel*elapsed (sim CS は積分しない)。
    // ★off の分岐を外さない (rot=0 でも sincos 乗算でビットが動きうる)
    float2 c = corner;
    if (gBillboardParams.x != 0.0f) {
        // ★w (回転を使うか) は x (変換を通すか) と別物。CPU 充填ループと同じ分岐を通す
        float rot = 0.0f;
        if (gBillboardParams.w != 0.0f) {
            rot = ParticleRotationAt(p.rot0, p.rotVel,
                                     ParticleElapsedFromLife(p.life, p.invLife));
        }
        // M63b: 速度ストレッチ。CPU は充填ループで畳むので、GPU はここが唯一の実装点
        float stretch = 1.0f;
        if (gBillboardParams.y != 0.0f) {
            // M61g: ローカル空間では速度も pos と同じ行列で回す (w=0 で平行移動を落とす)
            float3 vel = p.vel;
            if (gSpaceParams.x != 0.0f) {
                vel = mul(float4(p.vel, 0.0f), gEmitterWorld).xyz;
            }
            float angle = 0.0f;
            EvalParticleStretch(vel, gCamRight, gCamUp, gBillboardParams.y, gBillboardParams.z,
                                angle, stretch);
            rot += angle;
        }
        c = ParticleBillboardCorner(corner, rot, stretch);
    }
    const float3 world = basePos + float3(gOffsetX, 0, 0)
        + (gCamRight * c.x + gCamUp * c.y) * size;

    // M63c: フリップブックの連続コマ位置。off なら 0 のまま = PS が age から作る経路を通る。
    // ★コマ数は PS の age 経路と同じ max(1,tilesX) * max(1,tilesY) (剰余の 0 除算よけ)
    float flipFrame = 0.0f;
    if (gParams6.x != 0.0f) {
        const float tiles = max(1.0f, gParams3.y) * max(1.0f, gParams3.z);
        flipFrame = ParticleFlipFrameAt(age, ParticleElapsedFromLife(p.life, p.invLife),
                                        gParams3.w, gParams6.y, p.flipU, tiles,
                                        gParams6.z != 0.0f);
    }

    VSOut o;
    o.pos = mul(float4(world, 1.0f), gViewProj);
    o.uv = corner * 0.5f + 0.5f;
    o.color = color;
    o.viewZ = o.pos.w; // 透視投影では clip.w = ビュー空間 z
    o.age = age;       // M42c: フリップブック用
    // M57追補: CPU 版 particle_render.hlsl と同一式 (world には gOffsetX が既に入っている)
    o.dist = length(world - gCameraPosParam.xyz);
    o.flip = flipFrame; // M63c
    o.posW = world;     // M63d (mode 0/1 では PS が読まない)
    // M63d: 粒子単位ライティング。CPU 版 VSMain と同一の意味論 (法線は -camFwd 固定 / 位置は粒子の中心)。
    // ★中心にも gOffsetX を足す (描かれる場所と光を受ける場所を一致させる)
    if (gParams7.x == 1.0f) {
        o.color.rgb *= ParticleLightAt(-gPlCamFwd.xyz, basePos + float3(gOffsetX, 0, 0),
                                       gParams7.y, gParams7.z, (int)gParams7.w, gSamp);
    }
    return o;
}

float4 PSMain(VSOut i) : SV_Target
{
    float4 col;
    if (gParams3.x != 0.0f)
    {
        // フリップブック (M42c): particle_render.hlsl PSMain と同一式。タイル分割と 2 コマ補間は
        // particle_billboard.hlsli の SampleFlipTile (両バックエンドの PS が呼ぶ)。
        // ★gParams6.x==0 の枝は age から作る式のまま (既存 golden のビット保存条件。VS 経由の値へ置き換えない)
        const uint tx = (uint)max(1.0f, gParams3.y);
        const uint ty = (uint)max(1.0f, gParams3.z);
        const uint tiles = tx * ty;
        const float frame =
            (gParams6.x != 0.0f) ? i.flip : (i.age * gParams3.w * (float)tiles);
        const float4 tex =
            SampleFlipTile(gTex, gSamp, i.uv, frame, tx, ty, gParams6.w != 0.0f);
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

    // ---- M63d: ライティング。col が確定した直後・フォグの前 ----
    // 理由は particle_render.hlsl PSMain の同じ場所
    if (gParams7.x == 2.0f) {
        const float3 n = ParticleSphericalNormal(i.uv * 2.0f - 1.0f, gCamRight, gCamUp,
                                                 gPlCamFwd.xyz);
        col.rgb *= ParticleLightAt(n, i.posW, gParams7.y, gParams7.z, (int)gParams7.w, gSamp);
    }

    // ---- M57追補: フォグ (M32c) + フロクセル (M57e) ----
    // CPU バックエンド (particle_render.hlsl PSMain) と同一の意味論・順序
    // (フォグ → フロクセル → ソフトフェード)。
    // M96: 地面の霧 (CPU 版 particle_render.hlsl と同じ位置・同じ意味)
    if (gFogColorBlend.w != 0.0f) {
        col.rgb = GroundFogCompositeAdditive(col.rgb, i.posW, i.pos.xy);
    } else {
        col.rgb = GroundFogComposite(col.rgb, i.posW, i.pos.xy);
    }
    // 解析フォグは「視線がグリッドを出てから粒子まで」の残り区間だけ (グリッドの中は f が厳密に 0)
    float fogDist = i.dist;
    if (gFroxelParams.x != 0.0f) {
        fogDist = i.dist * (1.0f - FroxelParticleHandoff(gFroxelParams.x, i.viewZ, gFroxelParams.z));
    }
    const float f = FogFactor((int)gFogParams.x, gFogParams.y, gFogParams.z, gFogParams.w, fogDist);
    const bool blendAdditive = (gFogColorBlend.w != 0.0f);
    if (blendAdditive) {
        col.rgb *= (1.0f - f); // 加算は減光
    } else {
        col.rgb = lerp(col.rgb, gFogColorBlend.rgb, f); // alpha はフォグ色へ補間
    }
    if (gFroxelParams.x != 0.0f) {
        col.rgb = FroxelCompositeParticle(gFroxelVolume, gSamp, i.pos.xy, gFroxelScreen.xy,
                                          i.viewZ, gFroxelParams.w, gFroxelParams.y,
                                          gFroxelParams.z, col.rgb, blendAdditive);
    }

    // ソフトパーティクル (M42b): 0=off (分岐に入らない)。CPU 版 particle_render.hlsl と同一式
    if (gParams2.x > 0.0f) {
        const float sceneZ =
            LinearizeDepth(gDepth.Load(int3(int2(i.pos.xy), 0)).r, gParams2.y, gParams2.z);
        col *= saturate((sceneZ - i.viewZ) / max(gParams2.x, 1e-4f));
    }
    return col;
}
