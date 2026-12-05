// M63a: パーティクルのビルボード四隅変換 (回転 + 長軸ストレッチ)。
// CPU バックエンド (particle_render.hlsl) と GPU バックエンド (particle_render_gpu.hlsl) の共有点その 1
// (その 2 = particle_light.hlsli)。spec 7.5 が両者に同じ絵を要求するので、四隅の式はここ 1 本。
// 描画専用なので particle_gpu_common.hlsli (emit / sim CS も読む) にも common.hlsli にも置かない。
// 背景: docs/history/shaders-core-platform.md「particle_billboard.hlsli — CPU / GPU の共有点」
// ★関数はすべて C++ の ParticleCurves.h と同一式で、機械照合は無い。片方だけ直すと ParticleSelfTest は
//   緑のまま絵だけが割れる — 必ず両方同時に変更する

#ifndef MYE_PARTICLE_BILLBOARD_HLSLI
#define MYE_PARTICLE_BILLBOARD_HLSLI

// 四隅の変換: 長軸ストレッチ (X 軸) → 回転。C++ ミラー: ParticleBillboardCornerCpu。
// stretch は X 軸に掛ける規約 (速度ストレッチは「速度の画面角」を rot へ足し込んで長軸を向ける)。
// ★rot=0 / stretch=1 でもビット同一ではない。恒等のビット保存は呼び出し側 (gBillboardMode の分岐) の責務
float2 ParticleBillboardCorner(float2 corner, float rot, float stretch)
{
    const float cx = corner.x * stretch;
    float s, c;
    sincos(rot, s, c);
    return float2(cx * c - corner.y * s, cx * s + corner.y * c);
}

// 粒子が生まれてからの経過秒。life = 残り秒 / invLife = 1/寿命。C++ ミラー: ParticleElapsedFromLife。
// subframeEmission で life が前倒しされた粒子は僅かに負を返すが無害 (saturate すると湧いた瞬間に段差が出る)
float ParticleElapsedFromLife(float life, float invLife)
{
    return 1.0f / invLife - life;
}

// 回転角の閉形式。C++ ミラー: ParticleRotationAt。
// ★sim では積分しない (定数角速度なら閉形式と厳密に一致)。角速度に減衰を入れるなら sim 状態へ移すこと
float ParticleRotationAt(float rot0, float rotVel, float elapsed)
{
    return rot0 + rotVel * elapsed;
}

// M63b: 速度ストレッチ。速度を画面基底へ射影して「長軸を向ける角度」と「長軸倍率」へ畳む。
// C++ ミラー: EvalParticleStretchCpu。
// ★倍率の元は 3D 速度の長さではなく射影後の長さ (3D 長だとカメラへ真っ直ぐ飛ぶ粒子の向きが毎フレーム暴れる)。
// ★角度は rot へ加算する。
// ★CPU 側とのビット一致は保証しない (atan2 / sqrt の実装差)。particle_cpu / particle_gpu の golden は別管理
void EvalParticleStretch(float3 v, float3 camRight, float3 camUp, float stretchScale,
                         float stretchMax, out float angle, out float stretch)
{
    const float dr = dot(v, camRight);
    const float du = dot(v, camUp);
    const float speed = sqrt(dr * dr + du * du);
    if (speed < 1e-4f) {
        angle = 0.0f;
        stretch = 1.0f;
        return;
    }
    angle = atan2(du, dr);
    stretch = clamp(1.0f + speed * stretchScale, 1.0f, max(1.0f, stretchMax));
}

// ---- M63c: フリップブック (固定 fps / コマ間補間 / ランダム開始) ----
// C++ ミラー: ParticleCurves.h の ParticleFlipFrameAt / ParticleFlipTilePos / ParticleFlipTileUvCpu
// (UV は検査用ミラー — 実際にサンプルするのは下の SampleFlipTile)。
// タイル UV は CPU / GPU 両バックエンドの PS がここの 1 本を呼ぶ

// 連続コマ位置。C++ ミラー: ParticleFlipFrameAt。
// ★flipFps <= 0 && !randomStart では `age * flipCycles * tiles` へ演算列ごと縮退する
//   (PS の flipMode==0 の枝と同じ。崩れると既存のフリップブックが動く)
float ParticleFlipFrameAt(float age, float elapsed, float flipCycles, float flipFps,
                          float flipU, float tiles, bool randomStart)
{
    float f = (flipFps > 0.0f) ? (elapsed * flipFps) : (age * flipCycles * tiles);
    if (randomStart) {
        f += flipU * tiles; // ずらし量は「コマ数」単位 = 位相であって送り速度ではない
    }
    return f;
}

// 連続コマ位置 → 表示コマ / ブレンド先 / 補間係数。C++ ミラー: ParticleFlipTilePos。
// 負は 0 へ丸める (= コマ 0)。ブレンド先は先頭コマへ循環する (非ブレンド経路の `frame % tiles` と同じ規約)
void ParticleFlipTilePos(float frame, uint tiles, out uint idx, out uint next, out float blend)
{
    const float f = max(frame, 0.0f);
    const float fl = floor(f);
    idx = (uint)fl % tiles;
    next = (idx + 1u) % tiles;
    blend = f - fl;
}

// コマ番号 → アトラス内の UV。C++ ミラー: ParticleFlipTileUvCpu。
float2 ParticleFlipTileUV(float2 uv, uint frame, uint tx, uint ty)
{
    const uint cx = frame % tx;
    const uint cy = frame / tx;
    return (uv + float2(cx, cy)) / float2(tx, ty);
}

// アトラスから 1 コマを取る。blendFrames で隣のコマとの 2 サンプル補間。
// ★blendFrames が false のときは Sample 1 回だけ / lerp を通らない (既存 golden のビット保存条件)。
// ★アトラスに mip は張らない前提 (タイル境界を跨ぐ mip でコマ同士が混ざる)
float4 SampleFlipTile(Texture2D tex, SamplerState samp, float2 uv, float frame,
                      uint tx, uint ty, bool blendFrames)
{
    uint idx, next;
    float blend;
    ParticleFlipTilePos(frame, tx * ty, idx, next, blend);
    const float4 c0 = tex.Sample(samp, ParticleFlipTileUV(uv, idx, tx, ty));
    if (!blendFrames) {
        return c0;
    }
    const float4 c1 = tex.Sample(samp, ParticleFlipTileUV(uv, next, tx, ty));
    return lerp(c0, c1, blend);
}

#endif // MYE_PARTICLE_BILLBOARD_HLSLI
