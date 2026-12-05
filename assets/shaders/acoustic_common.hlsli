// M65e: 音響の残光ボリュームを読む式の正本 (消費者 = deferred_light / forward_* の 5 本)。
// 背景: docs/history/shaders-core-platform.md「acoustic_common.hlsli — 式の置き場所と色の決め方」
// register 宣言は持たない (テクスチャもサンプラも引数で受け取る。宣言は消費側)。
// ★復号は C++ の mye::acoustic::DecodeGlow (AcousticGrid.h) と同一式。片方だけ直すと
//   selftest は緑のまま絵の明るさだけがずれる

#ifndef MYE_ACOUSTIC_COMMON_HLSLI
#define MYE_ACOUSTIC_COMMON_HLSLI

// SRV スロット。C++ の mye::acoustic::kSrvSlot / kForwardSrvSlot (RenderTypes.h) と規則 9 で照合。
// 本数: Deferred 光パス t0-t16 の 17 本 (t13 残光 / t14 反射プローブ / t15 フロクセル /
// t16 見通しビット)、Forward t1-t9 の 9 本 (t8 残光 / t9 見通しビット)。
// ★張る本数を変えたら null を張り直す側も同じ本数にする (剥がし忘れは次フレームまで生き残る)
#define MYE_ACOUSTIC_SRV_SLOT 13
#define MYE_ACOUSTIC_FWD_SRV_SLOT 8
// 「描画だけ円」の見通しビット (Texture3D<uint>、bit s = 波スロット s)。
// C++ の acoustic::kFrontSrvSlot / kFrontForwardSrvSlot と規則 9 で照合
#define MYE_ACOUSTIC_FRONT_SRV_SLOT 16
#define MYE_ACOUSTIC_FRONT_FWD_SRV_SLOT 9
// 波スロット数 = C++ の AcousticField::kMaxWaves / RenderView::kAcousticWaveSlots (規則 9)。
// ★マスクは Texture3D<uint> (R32_UINT) なので 32 本が上限
#define MYE_ACOUSTIC_WAVE_SLOTS 32

// register(tN) を #define 1 個から作る (数字をこのファイルの 1 箇所だけに置くため)
#define MYE_ACOUSTIC_CAT2(a, b) a##b
#define MYE_ACOUSTIC_CAT(a, b) MYE_ACOUSTIC_CAT2(a, b)
#define MYE_ACOUSTIC_REG(n) register(MYE_ACOUSTIC_CAT(t, n))

// 残光ボリュームを 1 点サンプルする。戻り値は符号化済みの値 [0,1] (エネルギーではない)。
// ★法線方向へ push (= 0.75 * cellSize) 押し出して引く。残光は開セル側にしか無く、壁面そのものは常に 0
// ★グリッドの外は厳密に 0 を返す (サンプラが CLAMP なので、省くと端の値が外へ無限に伸びる)
float AcousticSample(Texture3D tex, SamplerState samp, float3 posW, float3 N, float3 gridMin,
                     float3 invSize, float push)
{
    const float3 uvw = (posW + N * push - gridMin) * invSize;
    if (any(uvw != saturate(uvw))) {
        return 0.0f;
    }
    return tex.SampleLevel(samp, uvw, 0).r;
}

// 解析的な波面 =「描画だけ円」。戻り値は AcousticSample と同じ符号化値 [0,1]。
// 残光の等距離面は八角形 (チャンファ距離) なので、絵だけ真円にする。
// CPU (AcousticField::UpdateFrontPreview) が渡すもの:
//   mask  : セルごとの見通しビット (bit s = 波スロット s の円をこのセルに描いてよい)
//   waves : waves[2s] = (原点 xyz, 半径 R [m]) / waves[2s+1] = (振幅, 上限距離 [m], tick/m, 名残 tick)
//   front : x = 残光の 1 tick 残存率 / y = cellSize [m] / z = 有効 / w = 波の数
// 明るさと減衰は残光と同じ式 = max 合成しても継ぎ目が出ない。
// ★見通しビットが立たないセル (角を曲がって届く所) は 0 = 残光の形のまま
// ★距離は押し出す前の posW で測り、マスクだけ押し出した位置で引く
float AcousticFront(Texture3D<uint> mask, float3 posW, float3 N, float3 gridMin, float3 invSize,
                    float push, float4 front, float4 waves[MYE_ACOUSTIC_WAVE_SLOTS * 2])
{
    const float3 uvw = (posW + N * push - gridMin) * invSize;
    if (any(uvw != saturate(uvw))) {
        return 0.0f;
    }
    uint3 dim;
    mask.GetDimensions(dim.x, dim.y, dim.z);
    const int3 cell = min(int3(uvw * float3(dim)), int3(dim) - 1);
    const uint bits = mask.Load(int4(cell, 0)).r;
    if (bits == 0u) {
        return 0.0f;
    }
    const float cellSize = front.y;
    const int count = (int)front.w;
    float best = 0.0f;
    [loop]
    for (int s = 0; s < count; ++s) {
        if ((bits & (1u << (uint)s)) == 0u) {
            continue;
        }
        const float4 a = waves[s * 2];
        const float4 b = waves[s * 2 + 1];
        const float d = length(posW - a.xyz);
        if (d >= a.w || d >= b.y) {
            continue; // 波面の外 / 到達上限の外 (EnergyAt と同じく厳密 0)
        }
        // 残光と同じ EnergyAt: minD = 1 セルで 1、以遠は逆二乗
        const float ratio = cellSize / max(d, cellSize);
        const float e = b.x * ratio * ratio;
        float t = sqrt(sqrt(saturate(e)));
        // 波面の縁は半セルで立ち上げる (セルの階段ではなく円で切る)
        t *= saturate((a.w - d) / (0.5f * cellSize));
        // 残光と同じ減衰 (age = 波面が過ぎてからの tick 数 + 消えた波の名残)。
        // ★残光は uint8 の切り捨て乗算 (AcousticField::DecayVisual) なので指数関数ではない。
        //   v*(1-keep) < 1 から先は 1/tick の線形の尾。同じ 2 段階をここで再現する
        const float keep = front.x;
        const float age = (a.w - d) * b.z + b.w;
        const float vStar = 1.0f / max(1.0f - keep, 1e-4f);
        float v = t * 255.0f;
        float n = age;
        if (v > vStar) {
            const float n1 = min(n, log(vStar / v) / log(keep));
            v = v * exp(n1 * log(keep)) - 0.5f * n1; // 乗算 + 切り捨てぶん (平均 0.5/tick)
            n -= n1;
        }
        v -= n;
        t = max(v, 0.0f) / 255.0f;
        best = max(best, t);
    }
    return best;
}

// 符号化値 -> エネルギー。C++ の DecodeGlow と同一式 (ガンマ 1/4 の逆 = 4 乗)
float AcousticDecode(float t)
{
    const float t2 = t * t;
    return t2 * t2;
}

// 残光の色。音色 (tone) はボリュームに無い (1 セル 1 バイト = 強さだけ) ので、
// 強い (近い / 新しい) = 暖色、弱い (遠い / 古い) = 寒色に割り当てる
float3 AcousticTint(float t)
{
    // ★変数名に near / far を使わない (MSVC の legacy マクロと同名)
    const float3 cold = float3(0.10f, 0.34f, 0.90f); // 遠い / 古い = 冷たい青
    const float3 warm = float3(0.95f, 0.92f, 0.78f); // 近い / 新しい = 白に近い
    return lerp(cold, warm, t * t);
}

// 面の albedo を混ぜる帯 (符号化値 t)。Hi より上 = 面の色 / Lo 未満 = 距離色のまま。
// t = amp^(1/4) * sqrt(cellSize / d)。cellSize 0.5・amp 1 の足音で「2m 以内は面の色 / 5.6m から先は距離色」
static const float kAcousticAlbedoLo = 0.30f;
static const float kAcousticAlbedoHi = 0.50f;
// albedo に掛ける倍率 (床材の albedo 0.2〜0.6 を距離色と同程度の明るさに寄せる)
static const float kAcousticAlbedoGain = 2.0f;

// 最終的な加算項。合成はどの消費者もこの 1 本を通す。明るさは t*t (= sqrt(エネルギー))。
// t = 0 で厳密に 0 / albedoMix = 0 で距離色そのもの (ビット恒等)。
// ★消費側の規約: 足すのはフォグより前 (残光は面から出る放射 = 霧が掛かる側)。サンプラは IBL 用の
//   LINEAR/CLAMP (Deferred s0 / Forward s2) を流用する。AcousticFront とは max 合成
float3 AcousticRadiance(float t, float intensity, float3 albedo, float albedoMix)
{
    const float w = albedoMix * smoothstep(kAcousticAlbedoLo, kAcousticAlbedoHi, t);
    const float3 tint = lerp(AcousticTint(t), albedo * kAcousticAlbedoGain, w);
    return tint * (t * t * intensity);
}

#endif // MYE_ACOUSTIC_COMMON_HLSLI
