// M63d: パーティクルのライティング (拡散のみ + 平行光の CSM 影 + IBL irradiance)。
// CPU バックエンドと GPU バックエンドの共有点その 2 (その 1 = particle_billboard.hlsli)。
// 背景: docs/history/shaders-core-platform.md「particle_light.hlsli — 粒子の受光」
// ★このファイルは register 宣言を持つ (CB 1264B とライト配列の宣言を 1 箇所にするため)。スロット番号は
//   シェーダごとに違うので、呼ぶ側が include の前にマクロで指定する。既定値は置かない (指定漏れは #error)。
// ★common.hlsli を include しない (インクルードガードが無い)。Light / MAX_LIGHTS / LightSample /
//   SampleShadowCSM はホストが先に読んでいる前提

#ifndef MYE_PARTICLE_LIGHT_HLSLI
#define MYE_PARTICLE_LIGHT_HLSLI

#ifndef MAX_LIGHTS
#error "particle_light.hlsli は common.hlsli の後に include すること"
#endif
#ifndef MYE_PARTICLE_LIGHT_SLOT_CB
#error "MYE_PARTICLE_LIGHT_SLOT_CB (例: b1) を include の前に定義すること"
#endif
#ifndef MYE_PARTICLE_LIGHT_SLOT_CSM
#error "MYE_PARTICLE_LIGHT_SLOT_CSM (例: t4) を include の前に定義すること"
#endif
#ifndef MYE_PARTICLE_LIGHT_SLOT_IRR
#error "MYE_PARTICLE_LIGHT_SLOT_IRR (例: t5) を include の前に定義すること"
#endif
#ifndef MYE_PARTICLE_LIGHT_SLOT_SAMP
#error "MYE_PARTICLE_LIGHT_SLOT_SAMP (例: s1) を include の前に定義すること"
#endif

// C++ の正本は RenderTypes.h の mye::particlelight::ParticleLightCB (1264B の static_assert つき)。
// フィールドを足すときは必ず両方同時に。アップロードはビューにつき 1 回 (エミッタループの外)
cbuffer ParticleLightCB : register(MYE_PARTICLE_LIGHT_SLOT_CB)
{
    // CSM 各カスケードの transpose(lightView*lightProj)。転置済みのまま渡ってくる
    float4x4 gPlCascadeVP[3];
    float4   gPlAmbient; // xyz = アンビエント, w = iblEnabled (1 = irradiance を引く)
    float4   gPlParams;  // x = lightCount, y = cascadeCount (0=影なし), z = shadowTexel, w = 予約
    float4   gPlCamFwd;  // xyz = カメラ前方 (ワールド)。球面法線の 3 本目の軸
    Light    gPlLights[MAX_LIGHTS];
};

Texture2DArray         gPlShadowMap  : register(MYE_PARTICLE_LIGHT_SLOT_CSM);
TextureCube            gPlIrradiance : register(MYE_PARTICLE_LIGHT_SLOT_IRR);
SamplerComparisonState gPlShadowSamp : register(MYE_PARTICLE_LIGHT_SLOT_SAMP);

// ビルボードを「カメラを向いた球」とみなした法線 (lightingMode=2)。d = uv * 2 - 1 ([-1,1] 空間)。
// ★d は回転・ストレッチを通す前の corner から作る (変換後から作ると陰影が粒子と一緒に回る)。
// 中心 (d=0) で -camFwd。円の外 (dot(d,d) > 1) は saturate で縁の法線へ潰す
float3 ParticleSphericalNormal(float2 d, float3 camRight, float3 camUp, float3 camFwd)
{
    const float r2 = saturate(dot(d, d));
    const float z = sqrt(1.0f - r2);
    return normalize(camRight * d.x + camUp * d.y - camFwd * z);
}

// ラップ拡散 (煙や埃は光を透かす。素の Lambert だと裏側が真っ黒になる)。
// wrap = 0 で saturate(ndl) へ厳密に縮退する。★ndl は saturate 前の生の内積を渡す
float ParticleWrapDiffuse(float ndl, float wrap)
{
    return saturate((ndl + wrap) / (1.0f + wrap));
}

// 粒子 1 点ぶんの受光係数。アルベドは掛けない (呼び出し側が col.rgb へ掛ける)。
// スペキュラと局所ライトの影 (シャドウアトラス) は持たない (M63d の明示的な除外)。
// ★intensity は直接光にだけ掛ける (環境項まで掛けると intensity=0 が真っ黒になる)
float3 ParticleLightAt(float3 N, float3 posW, float wrap, float intensity, int receiveShadow,
                       SamplerState envSamp)
{
    // 平行光の CSM 影。メッシュと同じ SampleShadowCSM を通す (影の境界が地面と粒子でずれない)
    float dirShadow = 1.0f;
    const int cascades = (int)gPlParams.y;
    if (receiveShadow != 0 && cascades > 0) {
        dirShadow = SampleShadowCSM(gPlShadowMap, gPlShadowSamp, gPlCascadeVP[0],
                                    gPlCascadeVP[1], gPlCascadeVP[2], cascades, posW,
                                    gPlParams.z);
    }

    float3 lit = float3(0.0f, 0.0f, 0.0f);
    const int count = (int)gPlParams.x;
    for (int i = 0; i < count; ++i) {
        const Light L = gPlLights[i];
        float3 toL;   // 表面 → 光源
        float atten;
        // メッシュと同じ 1 本 (common.hlsli::LightSample) を通す。減衰の式を手写ししない
        LightSample(L, posW, toL, atten);
        if (L.type == 0) {
            atten *= dirShadow;
        }
        lit += L.color * (L.intensity * atten * ParticleWrapDiffuse(dot(N, toL), wrap));
    }

    // 環境項: IBL があれば irradiance キューブ、無ければ定数アンビエント
    // (ApplyLighting の iblEnabled 分岐と同じ意味論。1/PI を省く規約もそのまま)
    float3 env = gPlAmbient.rgb;
    if (gPlAmbient.w != 0.0f) {
        env = gPlIrradiance.SampleLevel(envSamp, N, 0).rgb;
    }
    return env + lit * intensity;
}

#endif // MYE_PARTICLE_LIGHT_HLSLI
