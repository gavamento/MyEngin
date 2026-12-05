// M46h: RT 反射。G-Buffer の可視点から GGX の可視法線分布 (VNDF) に沿って反射レイを 1 本撃ち、
// その方向の入射放射輝度を出力する (GI と同じ demodulated 形式)。出力の次元は IBL のプリフィルタ済み
// 放射輝度と同じ = 合成側は `pre` を差し替えるだけ。roughness > gRfMaxRoughness では撃たない
// (合成側が同じしきい値で IBL へフォールバックする)。
// 背景: docs/history/shaders-core-platform.md「rt_refl.cs.hlsl — 撃たない閾値とトレース 1 回の理由」
//
// M67d: ReSTIR の初期 reservoir もここで作る。
// ★gRsOn == 0 の経路は 1spp 反射だけを書いて抜ける (reservoir の UAV u1-u5 は C++ が張らない)。
//   golden `demo_render_rtrefl` (tol=0) がこの経路のビット一致を検査している。
// M67e: 時間再利用。初期 reservoir の直後に前フレームの同じ材質点の reservoir (組 A = t11-t15) を
// 1 つだけ統合する (別ディスパッチにしない)。妥当性の判定は rt_temporal と同じ関数 (rt_reproject.hlsli)

#include "rt_common.hlsli"
// ★rt_restir_common → rt_reproject の順で include する。RtLuminance は両方が
//   `MYE_RT_LUMINANCE_DEFINED` ガードで定義し、先に来た方が勝つ (CPU ミラーと同じ式は rt_restir_common 側)
#include "rt_restir_common.hlsli"
#include "rt_reproject.hlsli"
// ReSTIR の CB (b3)。宣言は rt_restir_cb.hlsli の 1 か所だけ (spatial と共有)
#include "rt_restir_cb.hlsli"

cbuffer RtReflCB : register(b2)
{
    float2 gRfOutSize; // 反射バッファの解像度 (内部解像度)
    float2 gRfGbSize;  // G-Buffer の解像度 (フル)
    float3 gRfCameraPos;
    float gRfTMax;
    uint gRfFrameIndex;    // フレーム毎に乱数列をずらす (テンポラル蓄積で平均される)
    int gRfBounces;
    float gRfMaxRoughness; // これを超えたら撃たない (RtTypes.h が出所)
    float gRfEpsMin;       // レイ原点のオフセット (絶対下限)
    float gRfEpsRel;       // 同 (距離への比例係数)
    float3 gRfPad;
};

Texture2D gRfNormal : register(t7);   // GBuffer 法線 (*0.5+0.5 のワールド法線)
Texture2D gRfPosition : register(t8); // GBuffer ワールド座標
Texture2D gRfMark : register(t9);     // GBuffer アルベド (a = ジオメトリ有りマーク)
Texture2D gRfMaterial : register(t10); // GBuffer マテリアル (r = metallic, g = roughness)
// 前フレームの reservoir (組 A)。temporal 統合が読む
Texture2D gRsPrevPos : register(t11);
Texture2D gRsPrevRad : register(t12);
Texture2D gRsPrevNrm : register(t13);
Texture2D gRsPrevGeom : register(t14);
Texture2D gRsPrevRpos : register(t15);
// GBuffer RT4 = 画面速度 (今 UV − 前 UV、フル解像度)。rt_temporal の t7 と同じもの。
// ★t16 は ReSTIR が on のフレームでしか張られない (off 経路は gRsOn == 0 で読む前に return する)
Texture2D<float2> gRsGbVelocity : register(t16);

RWTexture2D<float4> gRfOut : register(u0);
// 今フレームの reservoir (組 B)。gRsOn == 0 のときは C++ 側が張らない
RWTexture2D<float4> gRsOutPos : register(u1);
RWTexture2D<float4> gRsOutRad : register(u2);
RWTexture2D<float4> gRsOutNrm : register(u3);
RWTexture2D<float4> gRsOutGeom : register(u4);
RWTexture2D<float4> gRsOutRpos : register(u5);

// 「この画素にサンプルは無い」を書く (ジオメトリ無し / roughness 超過)。M = 0 / cls = -1。
// geom.w = 0 は RtReprojectValid が必ず落とす値 (= 履歴としても使われない)
void RtRestirWriteEmpty(uint2 px)
{
    float4 pos, rad, nrm;
    RtReservoirPack(RtReservoirEmpty(), pos, rad, nrm);
    gRsOutPos[px] = pos;
    gRsOutRad[px] = rad;
    gRsOutNrm[px] = nrm;
    gRsOutGeom[px] = float4(0.0f, 0.0f, 0.0f, 0.0f);
    gRsOutRpos[px] = float4(0.0f, 0.0f, 0.0f, 0.0f);
}

[numthreads(8, 8, 1)]
void CSMain(uint3 tid : SV_DispatchThreadID)
{
    if (tid.x >= (uint)gRfOutSize.x || tid.y >= (uint)gRfOutSize.y) {
        return;
    }
    // 内部解像度のピクセル中心を G-Buffer の座標へ写す (rt_gi.cs.hlsl と同じ写像)
    const float2 uv = (float2(tid.xy) + 0.5f) / gRfOutSize;
    const int3 gp = int3(int2(uv * gRfGbSize), 0);
    if (gRfMark.Load(gp).a < 0.5f) {
        gRfOut[tid.xy] = float4(0.0f, 0.0f, 0.0f, 0.0f); // ジオメトリ無し (空)
        if (gRsOn != 0) {
            RtRestirWriteEmpty(tid.xy);
        }
        return;
    }
    const float4 matG = gRfMaterial.Load(gp);
    const float roughness = matG.g;
    // roughness 超過と、RT を受けない面 (a = 0。汎用タグのフィルタ外) はレイを撃たない
    if (roughness > gRfMaxRoughness || matG.a < 0.5f) {
        gRfOut[tid.xy] = float4(0.0f, 0.0f, 0.0f, 0.0f); // 合成側で IBL へフォールバック
        if (gRsOn != 0) {
            RtRestirWriteEmpty(tid.xy);
        }
        return;
    }
    const float3 N = normalize(gRfNormal.Load(gp).xyz * 2.0f - 1.0f);
    const float3 P = gRfPosition.Load(gp).xyz;
    const float3 V = normalize(gRfCameraPos - P);

    // GGX VNDF で half vector を 1 本引き、視線をそれで反射させる。
    // alpha = roughness² (common.hlsli::DistributionGGX と同じ規約)
    uint3 seed = uint3(tid.x, tid.y, gRfFrameIndex * 16u + 11u); // GI/影と別の乱数列
    const float alpha = roughness * roughness;
    float3 L;
    if (dot(N, V) <= 1e-4f) {
        // シルエット際で補間法線が視線の裏へ回った画素 (VNDF の前提 ve.z > 0 を満たさない) は鏡面方向
        L = reflect(-V, N);
    } else {
        L = reflect(-V, RtGgxVndf(N, V, alpha, RtNextRand2(seed)));
    }
    if (dot(L, N) <= 0.0f) {
        // ローブが面の下へ抜けた (粗い面 + 斜め視線)。黒斑を避けて鏡面方向へ丸める (v1 の近似)
        L = reflect(-V, N);
    }

    // 原点の誤差は「ワールド座標の絶対値」と「カメラからの距離」の両方に比例する (rt_shadow と同一式)
    const float dist = max(length(P - gRfCameraPos), length(P));
    const float eps = max(gRfEpsMin, gRfEpsRel * dist);
    // ミス時のスカイは lod 0 (鏡面に映る空をぼかさない)。envOnLastHit = 1 (映り込んだ面もラスタと同じ明るさ)。
    // ★トレースは gRsOn に関わらずこの 1 回だけ。off/on の分岐の中でそれぞれ呼ぶと BVH トラバーサルが
    //   2 度展開されて fxc が X4714 を出し、off 経路の性能まで落ちる
    RtFirstHit fh;
    const float3 Ls = RtTraceRadianceFirstHit(P + N * eps, L, gRfTMax, max(gRfBounces, 1), seed,
                                              0.0f, 1.0f, fh);
    gRfOut[tid.xy] = float4(Ls, 1.0f); // 生の 1spp (デバッグ 10 が読む。ReSTIR off の出力そのもの)
    if (gRsOn == 0) {
        return; // ---- ReSTIR off はここまで (以降は 1 命令も実行されない) ----
    }

    // ---- M67d: ReSTIR の初期 reservoir ----
    // 放射輝度は上と同じ 1 本のレイから取る。ソース pdf = D_vis なので初期重みは lum(Ls) に約分される。
    // ★lum = 0 (真っ黒) でも M = 1 (spec §4.2「M を数える規則」)
    RtReservoir r = RtReservoirEmpty();
    float wSum = 0.0f;
    const float w = RtLuminance(Ls);
    RtReservoirUpdate(r, wSum, fh.pos, fh.nrm, Ls, fh.cls, /*mInc=*/1.0f, w, /*rnd=*/0.0f);

    // ---- M67e: 時間再利用 (前フレームの組 A から候補を 1 つ) ----
    // 再投影は rt_reproject.hlsli。当たらなければ候補ゼロ = M は 1 のまま = 1spp と同じ絵。
    // ★候補が外れた経路では M を足さない (RtReservoirMerge が Update を呼ぶ前に落とす)。
    //   再投影が無効ならそもそも Merge を呼ばない
    if (gRsHistValid != 0) {
        float2 prevUv;
        // 画面速度は G-Buffer と同解像度なので P/N と同じ gp で引く
        const float2 vel = gRsGbVelocity.Load(gp);
        if (RtHistoryUv(gRsUseVelocity, uv, vel, mul(float4(P, 1.0f), gRsPrevViewProj), prevUv)) {
            // reservoir は内部解像度なので履歴 UV も内部解像度で引く。
            // ★解像度の出所は b3 の gRsOutSize (spatial パスと同じ 1 本から引く)
            const int3 hp = int3(int2(prevUv * gRsOutSize), 0);
            const float4 geom = gRsPrevGeom.Load(hp);
            // ★深度は「現フレームの P を前カメラから測った距離」と比べる (rt_temporal と同じ近似)。
            //   geom.w == 0 = 未記録は必ず落ちる
            if (RtReprojectValid(length(P - gRsPrevCameraPos), geom.w, N, geom.xyz,
                                 gRsDepthThreshold, gRsNormalThreshold)) {
                const RtReservoir prev = RtReservoirUnpack(
                    gRsPrevPos.Load(hp), gRsPrevRad.Load(hp), gRsPrevNrm.Load(hp));
                // 前フレームの受け側ワールド座標 (厳密な Jacobian)。静止面では J = 1 ちょうど
                const float3 pPrev = gRsPrevRpos.Load(hp).xyz;
                // p̂ は今フレームの V / N / α で評価する。方向は必ず xs からの復元
                const float pHatPrev =
                    RtRestirTargetPdf(prev.Ls, RtRestirSampleDir(prev, P), V, N, alpha);
                const float J = RtRestirJacobian(prev.xs, prev.ns, pPrev, P);
                // M 上限は候補のクラス (映っている物体) で決まる
                RtReservoirMerge(r, wSum, prev, pHatPrev, RtRestirClassParams(prev.cls).z, J,
                                 gRsJacobianMax, RtNextRand2(seed).x);
            }
        }
    }

    // 書き戻す前に M を採用サンプルのクラス上限へ切り詰める (W も resolve の結果も変わらない)
    RtRestirClampM(r, wSum, RtRestirClassParams(r.cls).z);

    // ★p̂ は保存した xs から復元した方向 (RtRestirSampleDir) で評価する。撃った L で評価すると
    //   再利用ゼロ (M=1) でも絵が 1spp からずれる。
    // ★temporal の統合より後に評価する (採用サンプルが履歴側に入れ替わっていることがある)
    const float pHat = RtRestirTargetPdf(r.Ls, RtRestirSampleDir(r, P), V, N, alpha);
    r.W = RtRestirWeight(wSum, r.M, pHat);

    float4 pos, rad, nrm;
    RtReservoirPack(r, pos, rad, nrm);
    gRsOutPos[tid.xy] = pos;
    gRsOutRad[tid.xy] = rad;
    gRsOutNrm[tid.xy] = nrm;
    // 受け側の情報 (RtHistory.geom と同レイアウト = 再投影の妥当性判定に流用)
    gRsOutGeom[tid.xy] = float4(N, length(P - gRfCameraPos));
    // 受け側のワールド座標。次フレームの temporal が Jacobian の P_from に使う
    gRsOutRpos[tid.xy] = float4(P, 0.0f);
}
