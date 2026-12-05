// M67: ReSTIR 反射 (時空間サンプル再利用) の数学。reservoir の表現・統合・解決だけを持ち、
// テクスチャも定数バッファも触らない (配管は rt_refl.cs.hlsl / rt_refl_restir_spatial.cs.hlsl)。
// 背景: docs/history/shaders-core-platform.md「rt_restir_common.hlsli — 式の根拠」
// ★全関数が C++ の src/Engine/Renderer/RayTracing/RtMath.h の同名関数の写し。式は 1 文字も変えずに
//   両方更新する (selftest が固定できるのは CPU 側だけ)。
// M = 1 (再利用なし) で RtRestirResolve が Ls をそのまま返す = 1spp とビット一致。
// ★`!(x > 0)` の判定は fxc では NaN が抜けうる (IEEE 厳密ではない)。NaN を作らないのは呼び出し側の責任

#ifndef MYE_RT_RESTIR_COMMON_INCLUDED
#define MYE_RT_RESTIR_COMMON_INCLUDED

#ifndef MYE_RT_COMMON_INCLUDED
#error "rt_restir_common.hlsli は rt_common.hlsli を include した後に include すること"
#endif

// 空間再利用のタップ数の上限 (= [loop] の静的上限)。C++ の kRtRestirMaxTaps と同値 (規則 9 が照合)
#define MYE_RT_RESTIR_MAX_TAPS 8

// 空間タップの回転角ハッシュの第 3 成分 (フレーム番号は混ぜない)。C++ の kRtRestirTapSeed と同値 (規則 9)
#define MYE_RT_RESTIR_TAP_SEED 23

// target function を評価するときの alpha の下限。C++ の kRtRestirAlphaMin と同値。
// ★規則 9 は整数しか比べられないのでここだけ目視同期
#define MYE_RT_RESTIR_ALPHA_MIN 1e-3f

// 輝度 (Rec.709)。rt_reproject.hlsli も同名関数を同じガードで持つ (先に来た方が勝つ)。
// rt_variance / rt_atrous はガード無しの自前版を持つ
#ifndef MYE_RT_LUMINANCE_DEFINED
#define MYE_RT_LUMINANCE_DEFINED
float RtLuminance(float3 c)
{
    return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
}
#endif

// reservoir が保持する 1 サンプルと統計。3 枚のテクスチャに詰めて運ぶ (RtReservoirPack)。
// 受け側の情報 (geom / rpos) は別テクスチャで持つ
struct RtReservoir {
    float3 xs;  // first hit のワールド座標 (スカイは方向ベクトル)
    float W;    // = wSum / (M * pHat(y))
    float3 Ls;  // ヒット点から出た放射輝度 (バウンス込み)
    float M;    // 統合したサンプル数 (0 = 空)
    float3 ns;  // ヒット点の法線 (ゼロ = スカイのセンチネル)
    int cls;    // ReflectionClass (空 = -1 = 範囲外 = 表示は黒)
};

// 空の reservoir。cls は -1 (範囲外 = デバッグ表示で黒。Default の 4 と区別する)
RtReservoir RtReservoirEmpty()
{
    RtReservoir r;
    r.xs = float3(0.0f, 0.0f, 0.0f);
    r.W = 0.0f;
    r.Ls = float3(0.0f, 0.0f, 0.0f);
    r.M = 0.0f;
    r.ns = float3(0.0f, 0.0f, 0.0f);
    r.cls = -1;
    return r;
}

// テクスチャ 3 枚への詰め方 (spec §4.2 の表)。
//   pos = R32G32B32A32 (xs は fp32 が要る。半精度だと遠景で Jacobian の d² が狂う)
//   rad / nrm = R16G16B16A16 (M は 32 まで / cls は小さい整数 = 半精度で厳密)
void RtReservoirPack(RtReservoir r, out float4 pos, out float4 rad, out float4 nrm)
{
    pos = float4(r.xs, r.W);
    rad = float4(r.Ls, r.M);
    nrm = float4(r.ns, (float)r.cls);
}

RtReservoir RtReservoirUnpack(float4 pos, float4 rad, float4 nrm)
{
    RtReservoir r;
    r.xs = pos.xyz;
    r.W = pos.w;
    r.Ls = rad.rgb;
    r.M = rad.w;
    r.ns = nrm.xyz;
    r.cls = (int)round(nrm.w); // 負のセンチネル (-1) を切り捨てで 0 にしないため round
    return r;
}

// GGX VNDF サンプリング (RtGgxVndf) の pdf = 立体角 (方向 l) に対する密度: G1(v) * D(h) / (4 (n·v))。
//   n = 面法線 / v = 面 → カメラ / l = 面 → 反射先 / alpha = roughness²
// 半球で積分しても 1 にはならない (反射後に地平線の下へ回った分が定義域から外れる)
float RtGgxVndfPdf(float3 n, float3 v, float3 l, float alpha)
{
    const float kPi = 3.14159265358979f;
    const float a = max(alpha, MYE_RT_RESTIR_ALPHA_MIN);
    const float ndotv = dot(n, v);
    const float ndotl = dot(n, l);
    if (ndotl <= 0.0f || ndotv <= 1e-6f) {
        return 0.0f; // 面の裏 / 視線が面と平行 (G1/(4 n·v) が 0/0 になる)
    }
    const float3 hv = v + l;
    const float hlen = length(hv);
    if (hlen <= 1e-8f) {
        return 0.0f; // v と l が正反対 (半ベクトルが定義できない)
    }
    const float ndoth = saturate(dot(n, hv) / hlen);
    const float a2 = a * a;
    const float dd = ndoth * ndoth * (a2 - 1.0f) + 1.0f;
    const float ggxD = a2 / (kPi * dd * dd);
    const float g1 = 2.0f * ndotv / (ndotv + sqrt(a2 + (1.0f - a2) * ndotv * ndotv));
    return g1 * ggxD / (4.0f * ndotv);
}

// ReSTIR の target function p̂_q(y) = 輝度 × VNDF pdf。再利用の重み付けの基準。
// 初期サンプル (ソース pdf = VNDF) では w = p̂/p = lum(Ls) に約分される
float RtRestirTargetPdf(float3 Ls, float3 L, float3 V, float3 N, float alpha)
{
    const float lum = RtLuminance(Ls);
    if (lum <= 0.0f) {
        return 0.0f; // 真っ黒なサンプルは誰の役にも立たない (借りても絵が変わらない)
    }
    return lum * RtGgxVndfPdf(N, V, L, alpha);
}

// unbiased contribution weight W = wSum / (M * p̂(y))。テクスチャへ書き戻すのは wSum ではなくこの W
float RtRestirWeight(float wSum, float M, float pHat)
{
    if (M <= 0.0f || pHat <= 0.0f) {
        return 0.0f;
    }
    return wSum / (M * pHat);
}

// streaming RIS の 1 手。重み w の候補を確率 w/wSum で採用し、M は重みに関わらず進める。rnd は [0,1)。
// ★自画素のサンプル専用の入口。ここに w > 0 のゲートを足さない (黒い画素の M が 0 に落ち、
//   resolve が 0 を返し続ける)。借りてきた候補を外す判定は RtReservoirMerge の仕事
bool RtReservoirUpdate(inout RtReservoir r, inout float wSum, float3 xs, float3 ns, float3 Ls,
                       int cls, float mInc, float w, float rnd)
{
    r.M += mInc;
    if (!(w > 0.0f)) {
        return false; // 0 と NaN をまとめて弾く (NaN を足すと wSum が二度と戻らない)
    }
    wSum += w;
    if (rnd < w / wSum) {
        r.xs = xs;
        r.ns = ns;
        r.Ls = Ls;
        r.cls = cls;
        return true;
    }
    return false;
}

// 候補 reservoir を 1 つ統合する (temporal / spatial 共通)。
//   w = p̂_q(y') * W' * min(M', mCap) * J
// mCap = クラス別の M 上限 (kRtReflClassTable) / J = 受け側が変わったぶんの Jacobian /
// jMax = 棄却の閾値 (CB の gRsJacobianMax)。
// ★候補から外したものは M にも数えない (spec §4.2)。外すのは 空 reservoir / J が範囲外 /
//   有効重み w が 0 または非有限、の 3 経路。p̂=0 でも M を足すと鏡面パッチが暗化する
bool RtReservoirMerge(inout RtReservoir r, inout float wSum, RtReservoir cand, float pHatAtQ,
                      float mCap, float J, float jMax, float rnd)
{
    if (!(cand.M > 0.0f)) {
        return false; // 空 reservoir は候補にならない
    }
    if (!(J >= 1.0f / jMax && J <= jMax)) {
        return false; // NaN もここで落ちる (比較が両方 false になる)
    }
    const float mInc = min(cand.M, mCap);
    const float w = pHatAtQ * cand.W * mInc * J;
    // 有効重みが 0 / 非有限なら候補から外す (M も wSum も動かさない)。
    // ★isfinite() ではなく上限との比較で書く (fxc は isfinite を最適化除去しうる。警告 X3577)
    const float kWeightMax = 1e30f;
    if (!(w > 0.0f) || !(w < kWeightMax)) {
        return false;
    }
    return RtReservoirUpdate(r, wSum, cand.xs, cand.ns, cand.Ls, cand.cls, mInc, w, rnd);
}

// 受け側が P_from から P_to へ変わったときの立体角の伸縮 (Jacobian)。
//   J = (cosθ_to / cosθ_from) * (d_from² / d_to²)、d = |xs − P|、cosθ = |ns·(P−xs)/d|
// temporal (P_from = 前フレームの受け側) と spatial (P_from = 近傍画素) で共通。スカイ (ns = 0) は 1
float RtRestirJacobian(float3 xs, float3 ns, float3 pFrom, float3 pTo)
{
    const float kEps = 1e-6f;
    if (dot(ns, ns) <= 0.0f) {
        return 1.0f; // スカイのセンチネル
    }
    const float3 df = pFrom - xs;
    const float3 dt = pTo - xs;
    const float lenF = length(df);
    const float lenT = length(dt);
    if (lenF <= kEps || lenT <= kEps) {
        return 1.0f; // 受け側がヒット点に重なった (退化。棄却せず素通しする)
    }
    const float cosF = max(abs(dot(ns, df)) / lenF, kEps); // 0 除算を避ける
    const float cosT = abs(dot(ns, dt)) / lenT;
    return (cosT / cosF) * ((lenF * lenF) / (lenT * lenT));
}

// 書き戻し前に M をクラスの上限へ切り詰める。wSum を同じ比率で縮めるので W も絵も変わらない
// (変わるのは次のフレームがこの reservoir をどれだけ重く扱うかだけ)
void RtRestirClampM(inout RtReservoir r, inout float wSum, float mCap)
{
    if (r.M > mCap && r.M > 0.0f) {
        wSum *= mCap / r.M;
        r.M = mCap;
    }
}

// M67f: 空間再利用の半径を受け側の α で縮める係数 (0〜1)。実効半径 = radius[cls] * これ。
// α <= 0 / ref <= 0 / NaN は 0 (= タップしない)。isfinite を使わず比較で落とす (spec §4.5)
float RtRestirRadiusScale(float alpha, float ref)
{
    if (!(alpha > 0.0f) || !(ref > 0.0f)) {
        return 0.0f;
    }
    return min(1.0f, alpha / ref);
}

// M67f: 空間再利用のタップ位置 (半径 radius の円板上の Vogel 螺旋、i 番目 / 全 count 点)。
//   r = radius * sqrt((i + 0.5) / count) / θ = i * 黄金角 + rotation
// ★rotation は画素ごとに変える (全画素が同じ配置だと格子状のまだらが絵に固定される)。
// count = 0 でも 0 除算しないよう max(1) を噛ませてある
float2 RtRestirVogelTap(int i, int count, float radius, float rotation)
{
    const float kGoldenAngle = 2.39996323f; // π(3 − √5)
    const float r = radius * sqrt((float(i) + 0.5f) / max((float)count, 1.0f));
    const float a = (float)i * kGoldenAngle + rotation;
    return float2(r * cos(a), r * sin(a));
}

// reservoir → 出力放射輝度。out = Ls * wSum / (M * lum(Ls))。
// ★Ls を先に掛けない。scale を先に求めると M=1 で厳密に 1.0f = Ls がビット単位でそのまま出る
float3 RtRestirResolve(RtReservoir r, float wSum)
{
    if (!(r.M > 0.0f)) {
        return float3(0.0f, 0.0f, 0.0f);
    }
    const float lum = RtLuminance(r.Ls);
    if (!(lum > 0.0f)) {
        return float3(0.0f, 0.0f, 0.0f);
    }
    const float scale = wSum / (r.M * lum);
    return r.Ls * scale;
}

#endif // MYE_RT_RESTIR_COMMON_INCLUDED
