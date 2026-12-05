// M57c: フロクセルの幾何と積分の式。3 パス (注入 / テンポラル / 積分) と、合成する側
// (deferred_light / forward 系 / スカイ / 粒子 / VFX) が共有する正本。register 宣言は持たない。
// ★関数はすべて C++ の mye::froxel (src\Engine\Renderer\RenderTypes.h) と同一式。片方だけ直すと
//   RenderSelfTest は緑のままグリッドだけが静かにずれる

#ifndef MYE_FROXEL_COMMON_HLSLI
#define MYE_FROXEL_COMMON_HLSLI

// C++ の mye::froxel::kGroupSize (RenderTypes.h) と同値 (規則 9 が照合)。
// XY だけをタイルにする (積分は 1 スレッドが同じ (x,y) の Z 列を手前から舐めるので Z を割れない)
#define MYE_FROXEL_GROUP 8

// スライス境界の view 深度 (指数分布)。slice = 0 → nearZ、slice = count → farZ。
// max() は fxc が pow に出す X3571 (実行時コンパイルのログに流れる) よけ
float FroxelSliceDepth(float slice, float sliceCount, float nearZ, float farZ)
{
    const float ratio = max(farZ / nearZ, 1e-4f);
    return nearZ * pow(ratio, slice / sliceCount);
}

// 上の逆関数。view 深度 → スライス座標 (小数)。範囲外もそのまま外挿して返す
// (クランプは呼ぶ側の責任。グリッド外を最遠スライスへ丸めると空が濁る)
float FroxelDepthToSlice(float depth, float sliceCount, float nearZ, float farZ)
{
    const float d = max(depth, 1e-6f);
    return sliceCount * log(d / nearZ) / log(max(farZ / nearZ, 1.0001f));
}

// セル (uv, view 深度) → view 空間座標。行ベクトル規約 (clip = view * proj、clip.w = view.z) の
// 透視射影を逆に解いたもの。★正射影では成り立たない (呼ぶ側が透視射影を保証する)
float3 FroxelViewPos(float2 uv, float viewZ, float invProj00, float invProj11)
{
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    return float3(ndc.x * viewZ * invProj00, ndc.y * viewZ * invProj11, viewZ);
}

// スライス 1 枚ぶんの透過率 T = e^{-σ_t·d} (Beer-Lambert)
float FroxelSliceTransmittance(float sigmaT, float thickness)
{
    return exp(-max(sigmaT, 0.0f) * max(thickness, 0.0f));
}

// スライス 1 枚を均質と見なしたときの散乱の解析積分 ∫₀^d e^{-σ_t·s} ds = (1-e^{-σ_t·d})/σ_t。
// ★厚み d をそのまま掛けない (自己遮蔽が消え、濃い霧ほど明るくなる。Hillaire 2015)。σ_t → 0 の極限は d
float FroxelIntegratedSliceScatter(float sigmaT, float thickness)
{
    const float s = max(sigmaT, 0.0f);
    const float d = max(thickness, 0.0f);
    if (s < 1e-5f) {
        return d;
    }
    return (1.0f - exp(-s * d)) / s;
}

// ---- M57d: 最終画像への合成 (deferred_light.hlsl ほか合成する側が呼ぶ) ----

// view 深度 → 積分ボリュームの w 座標。格納規約はテクセル z =「スライス z の奥端まで」なので
// w = (s - 0.5)/count。★奥は最終テクセルで止める (外挿すると解析フォグの残りと霧が二重に乗る)
float FroxelSampleW(float viewZ, float sliceCount, float nearZ, float farZ)
{
    const float s = clamp(FroxelDepthToSlice(viewZ, sliceCount, nearZ, farZ), 0.5f, sliceCount);
    return (s - 0.5f) / sliceCount;
}

// 解析フォグ (common.hlsli::ApplyFog) の起点をどこまで押し出すかの割合 [0,1]。
// ★フォグ三重計上を解く鍵。フロクセルが持つ [nearZ, gridFarZ] の奥端まで起点を押し出すと区間が重ならない。
//   1.0 = サーフェスがグリッドの中 = ApplyFog が厳密に恒等。
// (C++ 側にだけある gridFarZ<=0 のガードは、HLSL では gFroxelEnabled のゲートが先に効く)
float FroxelFogHandoffFraction(float viewZ, float gridFarZ)
{
    return (viewZ > gridFarZ) ? (gridFarZ / viewZ) : 1.0f;
}

// ---- M57e: 深度を持つ残りの描画物 (透明 / スカイ / パーティクル) ----

// スカイ / 背景 (= 深度を持たないピクセル) 用のサンプル w。グリッド全体ぶんの積分を指す。
// ★FroxelSampleW(viewZ >= farZ, ...) と厳密に同じ値にする (食い違うと地平線に 1 テクセルの段が残る)
float FroxelSampleWFar(float sliceCount)
{
    return (sliceCount - 0.5f) / sliceCount;
}

// 解析フォグ (ApplyFog) に渡す起点。グリッドの中なら posW をそのまま返す。
// ★lerp(cameraPos, posW, frac) で書かない (frac==1 でも b と厳密には一致せず、近景に霧が二重に乗る)
float3 FroxelFogOrigin(float3 cameraPos, float3 posW, float viewZ, float gridFarZ)
{
    if (viewZ > gridFarZ) {
        return cameraPos + (posW - cameraPos) * FroxelFogHandoffFraction(viewZ, gridFarZ);
    }
    return posW;
}

// 合成側のフラグ gFroxelEnabled の値: 0 = フロクセル無し / 1 = フル / 2 = 場だけのモード (C++ の kFroxelModeFieldOnly)。
// 場だけのモードではフロクセルが持つのは Volume の霧だけなので、解析フォグは「フロクセル off」と同じく全区間
// (起点 = カメラ) に掛ける。mode を float で受けるのは GPU パーティクルなど float で持つ CB があるため
float3 FroxelFogOriginFor(float mode, float3 cameraPos, float3 posW, float viewZ, float gridFarZ)
{
    return (mode > 1.5f) ? cameraPos : FroxelFogOrigin(cameraPos, posW, viewZ, gridFarZ);
}

// 粒子の解析フォグ距離に掛ける「フロクセルに任せない割合」の補数。場だけのモードは 0 (全区間を解析フォグが持つ)
float FroxelParticleHandoff(float mode, float viewZ, float gridFarZ)
{
    return (mode > 1.5f) ? 0.0f : FroxelFogHandoffFraction(viewZ, gridFarZ);
}

// 深度を持つサーフェスへの合成 (Lo = scene·T + inscatter)。screenPos = SV_Position.xy / screenSize。
// サンプラは各パスが既に持っている LINEAR/CLAMP を渡す (サンプラを増やさない)
float3 FroxelComposite(Texture3D vol, SamplerState smp, float2 screenPos, float2 screenSize,
                       float viewZ, float sliceCount, float nearZ, float farZ, float3 color)
{
    const float w = FroxelSampleW(viewZ, sliceCount, nearZ, farZ);
    const float4 v = vol.SampleLevel(smp, float3(screenPos / screenSize, w), 0);
    return color * v.a + v.rgb;
}

// ---- M57追補: 粒子 (CPU / GPU 両バックエンド) への合成 ----
// ★2 分岐を丸ごと関数化してある。守る不変量は「加算のときだけ内向き散乱を足さない」という対。
//   ・blendAdditive : Lo = src·T。inscatter を足さない (背後のサーフェスが既に 1 回足している。
//     足すと粒子の枚数ぶん霧が濃くなる)。C++ の froxel::CompositeFroxelAdditive と同一式
//   ・それ以外 : Lo = src·T + inscatter。C++ の froxel::CompositeFroxel と同一式
float3 FroxelCompositeParticle(Texture3D vol, SamplerState smp, float2 screenPos, float2 screenSize,
                               float viewZ, float sliceCount, float nearZ, float farZ, float3 color,
                               bool blendAdditive)
{
    const float w = FroxelSampleW(viewZ, sliceCount, nearZ, farZ);
    const float4 v = vol.SampleLevel(smp, float3(screenPos / screenSize, w), 0);
    return blendAdditive ? (color * v.a) : (color * v.a + v.rgb);
}

#endif // MYE_FROXEL_COMMON_HLSLI
