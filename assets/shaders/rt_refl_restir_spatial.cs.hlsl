// M67d: ReSTIR 反射の 2 パス目 (空間再利用 + resolve)。
// 入力 = rt_refl.cs.hlsl が今フレームに書いた reservoir (t11-t15) と G-Buffer (t7-t10)
// 出力 = 解決した反射放射輝度 (u0 = reflRestirRt_、後段の SVGF が食う) だけ
// 背景: docs/history/shaders-core-platform.md の「…ReSTIR の実測」の節
//
// ★reservoir を書き戻さない (M67f)。時間再利用の履歴は rt_refl の出力そのもので、spatial の結果は
//   今フレームの絵にしか使わない。書き戻すと近傍の履歴が混ざってサンプルが画面へ拡散し、フリッカーになる。
//   組の入れ替え (ping-pong) は RtPasses が持つ。読む面と書く面は常に別テクスチャ

#include "rt_common.hlsli"
#include "rt_restir_common.hlsli"
#include "rt_reproject.hlsli"
#include "rt_restir_cb.hlsli"

Texture2D gRsGbNormal : register(t7);   // GBuffer 法線 (*0.5+0.5 のワールド法線)
Texture2D gRsGbPosition : register(t8); // GBuffer ワールド座標
// t9 (GBuffer アルベド) は C++ が 4 枚まとめて張るが、このパスは宣言しない (空は reservoir の M = 0 で分かる)
Texture2D gRsGbMaterial : register(t10); // GBuffer マテリアル (r = metallic, g = roughness)
// 今フレームの reservoir (rt_refl が初期化 + temporal 統合まで済ませたもの)
Texture2D gRsInPos : register(t11);
Texture2D gRsInRad : register(t12);
Texture2D gRsInNrm : register(t13);
Texture2D gRsInGeom : register(t14);
Texture2D gRsInRpos : register(t15);

// 解決した反射放射輝度 (rgb) + 有効マーク (a)。このパスの出力はこれだけ
RWTexture2D<float4> gRsOut : register(u0);

[numthreads(8, 8, 1)]
void CSMain(uint3 tid : SV_DispatchThreadID)
{
    if (tid.x >= (uint)gRsOutSize.x || tid.y >= (uint)gRsOutSize.y) {
        return;
    }
    const int3 sp = int3(int2(tid.xy), 0);
    const RtReservoir center =
        RtReservoirUnpack(gRsInPos.Load(sp), gRsInRad.Load(sp), gRsInNrm.Load(sp));
    if (!(center.M > 0.0f)) {
        // ジオメトリ無し / roughness 超過。rt_refl の同じ画素と同じ「空」を出す
        gRsOut[tid.xy] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        return;
    }

    // 内部解像度のピクセル中心を G-Buffer の座標へ写す (rt_refl.cs.hlsl と同じ写像)
    const float2 uv = (float2(tid.xy) + 0.5f) / gRsOutSize;
    const int3 gp = int3(int2(uv * gRsGbSize), 0);
    const float3 N = normalize(gRsGbNormal.Load(gp).xyz * 2.0f - 1.0f);
    const float3 P = gRsGbPosition.Load(gp).xyz;
    const float3 V = normalize(gRsCameraPos - P);
    const float roughness = gRsGbMaterial.Load(gp).g;
    const float alpha = roughness * roughness;

    // ---- 自画素の reservoir を統合 (受け側が同じ画素なので J = 1) ----
    // 最初の候補は必ず採られるので rnd = 0
    RtReservoir r = RtReservoirEmpty();
    float wSum = 0.0f;
    const float3 lc = RtRestirSampleDir(center, P);
    const float pc = RtRestirTargetPdf(center.Ls, lc, V, N, alpha);
    RtReservoirMerge(r, wSum, center, pc, RtRestirClassParams(center.cls).z, /*J=*/1.0f,
                     gRsJacobianMax, /*rnd=*/0.0f);

    // ---- M67f: 近傍タップ (Vogel 螺旋 × クラス別の半径 / タップ数) ----
    // 半径とタップ数は中心画素の reservoir のクラス (= 反射像に今映っている物体) で決める。
    // 受け側 (鏡そのもの) の材質では決めない。
    // ★ループ上限は必ず MYE_RT_RESTIR_MAX_TAPS (規則 9 の照合先)。タップ数が動的なので [unroll] にしない
    // ★半径は受け側の α に比例して縮める。実効半径が 1 px 未満ならタップ 0 = 鏡面では spatial が切れる
    const float4 centerParams = RtRestirClassParams(center.cls);
    const float radiusScale = RtRestirRadiusScale(alpha, gRsRadiusAlphaRef);
    const float radiusEff = centerParams.x * radiusScale;
    const int tapCount = (gRsSpatialOn != 0 && radiusEff >= 1.0f)
        ? (int)clamp(centerParams.y, 0.0f, (float)MYE_RT_RESTIR_MAX_TAPS)
        : 0;
    // ★タップの回転角は画素ごとに変えるが、フレームでは回さない (回すと採用サンプルの乗り換えが
    //   そのままフリッカーになる。spec §4.3)
    uint3 seed = uint3(tid.x, tid.y, (uint)MYE_RT_RESTIR_TAP_SEED);
    const float rot = RtNextRand2(seed).x * 6.28318531f;
    const float centerDist = length(P - gRsCameraPos);
    [loop]
    for (int i = 0; i < MYE_RT_RESTIR_MAX_TAPS; ++i) {
        if (i >= tapCount) {
            break;
        }
        const float2 tapOff = RtRestirVogelTap(i, tapCount, radiusEff, rot);
        const int2 tp = int2(tid.xy) + int2(round(tapOff));
        if (tp.x < 0 || tp.y < 0 || tp.x >= (int)gRsOutSize.x || tp.y >= (int)gRsOutSize.y) {
            continue; // 画面外
        }
        if (tp.x == (int)tid.x && tp.y == (int)tid.y) {
            continue; // 半径が 1px 未満に丸まった = 自画素。二重に数えない
        }
        const int3 sn = int3(tp, 0);
        // ★受け側の幾何一致を先に見る (別の面から借りると Jacobian では補正しきれないにじみが出る)。
        //   判定は SVGF の再投影と同じ関数 (rt_reproject.hlsli)。geom.w == 0 (空) は必ず落ちる
        const float4 geomN = gRsInGeom.Load(sn);
        if (!RtReprojectValid(centerDist, geomN.w, N, geomN.xyz, gRsDepthThreshold,
                              gRsNormalThreshold)) {
            continue;
        }
        const RtReservoir cand =
            RtReservoirUnpack(gRsInPos.Load(sn), gRsInRad.Load(sn), gRsInNrm.Load(sn));
        // ★候補のクラスの半径でも縛る (中心が Prop でも、Hero が映る画素からは Hero の半径より遠くへ
        //   運ばない。spec §4.3)。距離は丸めた後の実際の画素差。候補側の半径にも同じ α 係数を掛ける
        const float4 candParams = RtRestirClassParams(cand.cls);
        const float2 realOff = float2(tp - int2(tid.xy));
        if (!(length(realOff) <= candParams.x * radiusScale)) {
            continue;
        }
        // 受け側から見たサンプル方向。半球の外は Merge でも落ちるが、可視レイの前にここで落とす
        const float3 candL = RtRestirSampleDir(cand, P);
        if (!(dot(candL, N) > 0.0f)) {
            continue;
        }
        // 受け側が候補の画素から自画素へ移ったぶんの立体角の伸縮。
        // 候補の受け側ワールド座標は組 B の rpos から取る (G-Buffer を引き直さない)
        const float3 candP = gRsInRpos.Load(sn).xyz;
        const float J = RtRestirJacobian(cand.xs, cand.ns, candP, P);
        if (!(J >= 1.0f / gRsJacobianMax && J <= gRsJacobianMax)) {
            continue; // 幾何が違いすぎる (Merge も同じ判定で落とすが、レイの前に抜ける)
        }
        // 可視レイ (既定 off)。off のときの光漏れ (壁の裏の明るさがにじむ) は v1 の既知バイアス。
        // on にすると消える代わりにタップ数ぶんのレイが増える (spec §7)
        if (gRsVisRay != 0) {
            const bool sky = !(dot(cand.ns, cand.ns) > 0.0f);
            // スカイは xs が方向 = 距離が無いので、実質無限の tMax で撃つ (rt_common の太陽影と同じ 1e16)
            const float tMax = sky ? 1e16f : (length(cand.xs - P) - 2.0f * gRtRayEps);
            if (tMax > gRtRayEps && RtTraceAnyHit(P + N * gRtRayEps, candL, tMax)) {
                continue;
            }
        }
        // p̂ は今フレームの受け側の V / N / α で評価し直す。M 上限は候補のクラス
        const float candPHat = RtRestirTargetPdf(cand.Ls, candL, V, N, alpha);
        RtReservoirMerge(r, wSum, cand, candPHat, candParams.z, J, gRsJacobianMax,
                         RtNextRand2(seed).x);
    }

    // M をクラスの上限へ切り詰める。reservoir を書き戻さないので出力には効かないが、CPU ミラーの
    // 2 パス往復テスト (RtSelfTest の spatial 側) と形を揃えるために残してある
    RtRestirClampM(r, wSum, RtRestirClassParams(r.cls).z);
    // ★候補を 1 つも採れなかった画素は 1spp をそのまま通す (0 にしない)。p̂ = 0 の画素 (シルエット際) を
    //   ReSTIR の推定量は永久に黒くするので、置き換えられない画素は置き換えない =
    //   「ReSTIR on が off より悪くならない」の不変量。center.Ls は rt_refl が u0 へ書いた 1spp と
    //   同じ fp16 の値なので、再利用ゼロのとき 1spp とビット一致する (受け入れ条件 A5)
    const float3 radiance = (r.M > 0.0f) ? RtRestirResolve(r, wSum) : center.Ls;
    gRsOut[tid.xy] = float4(radiance, 1.0f);
}
