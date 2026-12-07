// M79: サーフェスシェーダーの生成エントリ本体 (作者には見えない)。
// ShaderManager::CompileSurfaceProgram が「作者ソース + このファイル」を 1 つの翻訳単位として
// 3 系統 5 エントリ (色 VS/PS・影 VS・速度 VS/PS) を個別にコンパイルする。
// スキンメッシュ用の VS 3 本 (*Skinned) は、最初にスキンメッシュで使うときだけ別にコンパイルする。
// VSIn / VSOut / VSMain / PSMain は作者側の宣言 (MyEngineSurface.hlsli の下、この #include の前)
// を指す — 型名・メンバ名が規約と違うとここでコンパイルエラーになる (「サーフェス規約」の実体)。
//
// 位置に効く static (gViewProj/gWorld/gTime/gWaterTime, MyEngineSurface.hlsli) へ
// MyEngineSurfaceFrame/MyEnginePerObject の値を代入してから VSMain を呼ぶ。
// 速度エントリだけ前後 2 回評価し、2 つの VSOut から求めた clip 座標の差を velocity にする
// (spec §4.1「エンジン生成エントリ」)。
//
// ★VS と PS は別プログラムとしてコンパイルされる (別々の D3DCompile 呼び出し) ので、
//   VS エントリで代入した static は PS には届かない (PS 側では未代入 = 0 のまま)。
//   全 PS エントリ (色・速度) は PSMain を呼ぶ前に 4 つの static へ「今フレーム」の値を
//   もう一度代入すること (spec §4.1「PS 側の static」、sub-02 round 1 で見つかった規約漏れ)。

// ---- 色: Forward 不透明・透明、Deferred フォワード段の共通 ----
VSOut MyeVSColor(VSIn v)
{
    gViewProj = gMyeCurViewProj;
    gWorld = gMyeWorld;
    gTime = gMyeCurTime;
    gWaterTime = gMyeCurWaterTime;
    return VSMain(v);
}

float4 MyePSColor(VSOut i) : SV_Target
{
    // PS は VS と別プログラム — 今フレームの値をここでも代入する (上の注記参照)
    gViewProj = gMyeCurViewProj;
    gWorld = gMyeWorld;
    gTime = gMyeCurTime;
    gWaterTime = gMyeCurWaterTime;
    return PSMain(i);
}

// ---- 影: CSM (ライトの ViewProj で評価。PS なし = 深度のみ) ----
VSOut MyeVSShadow(VSIn v)
{
    gViewProj = gMyeShadowViewProj;
    gWorld = gMyeWorld;
    gTime = gMyeCurTime;
    gWaterTime = gMyeCurWaterTime;
    return VSMain(v);
}

// ---- 速度: Deferred 不透明のみ。VSMain を前後 2 回評価する ----
// ★SV_Position は PS 側ではピクセル座標に化ける (deferred_gbuffer.hlsl と同じ注意)。
//   velocity の計算にはクリップ座標の複製 (myeCurClip/myePrevClip) を使うこと
struct MyeVelocityOut
{
    VSOut myeInner; // pos (SV_Position) を含む作者の可変を丸ごと運ぶ
    float4 myeCurClip : MYECURCLIP;
    float4 myePrevClip : MYEPREVCLIP;
};

MyeVelocityOut MyeVSVelocity(VSIn v)
{
    gViewProj = gMyeCurViewProj;
    gWorld = gMyeWorld;
    gTime = gMyeCurTime;
    gWaterTime = gMyeCurWaterTime;
    const VSOut curOut = VSMain(v);

    gViewProj = gMyePrevViewProj;
    gWorld = gMyePrevWorld;
    gTime = gMyePrevTime;
    gWaterTime = gMyePrevWaterTime;
    const VSOut prevOut = VSMain(v);

    MyeVelocityOut o;
    o.myeInner = curOut;
    o.myeCurClip = curOut.pos;
    o.myePrevClip = prevOut.pos;
    return o;
}

// ---- スキンメッシュ版 (色 / 影 / 速度の VS のみ。PS は上のものをそのまま使う) ----
// 作者の VSIn / VSMain は変えない。BLENDINDICES / BLENDWEIGHT は別引数で受け、
// skin = Σ weight_i * bone_i を gWorld の手前に掛けて渡す (作者の mul(pos, gWorld) がスキン後の位置になる)。
// 重みの合計が 1e-4 以下なら単位行列 (forward_skinned.hlsl と同じ逃げ)。
// 速度の「前」はパレットも今のもの (既存スキンと同じ制限)。
float4x4 MyeSkinMatrix(uint4 idx, float4 w)
{
    const float wsum = w.x + w.y + w.z + w.w;
    if (wsum > 1e-4f) {
        return gMyeBones[idx.x] * w.x + gMyeBones[idx.y] * w.y
             + gMyeBones[idx.z] * w.z + gMyeBones[idx.w] * w.w;
    }
    return float4x4(1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                    0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
}

VSOut MyeVSColorSkinned(VSIn v, uint4 myeBoneIdx : BLENDINDICES, float4 myeBoneWeight : BLENDWEIGHT)
{
    const float4x4 skin = MyeSkinMatrix(myeBoneIdx, myeBoneWeight);
    gViewProj = gMyeCurViewProj;
    gWorld = mul(skin, gMyeWorld);
    gTime = gMyeCurTime;
    gWaterTime = gMyeCurWaterTime;
    return VSMain(v);
}

VSOut MyeVSShadowSkinned(VSIn v, uint4 myeBoneIdx : BLENDINDICES, float4 myeBoneWeight : BLENDWEIGHT)
{
    const float4x4 skin = MyeSkinMatrix(myeBoneIdx, myeBoneWeight);
    gViewProj = gMyeShadowViewProj;
    gWorld = mul(skin, gMyeWorld);
    gTime = gMyeCurTime;
    gWaterTime = gMyeCurWaterTime;
    return VSMain(v);
}

MyeVelocityOut MyeVSVelocitySkinned(VSIn v, uint4 myeBoneIdx : BLENDINDICES,
                                    float4 myeBoneWeight : BLENDWEIGHT)
{
    const float4x4 skin = MyeSkinMatrix(myeBoneIdx, myeBoneWeight);
    gViewProj = gMyeCurViewProj;
    gWorld = mul(skin, gMyeWorld);
    gTime = gMyeCurTime;
    gWaterTime = gMyeCurWaterTime;
    const VSOut curOut = VSMain(v);

    gViewProj = gMyePrevViewProj;
    gWorld = mul(skin, gMyePrevWorld);
    gTime = gMyePrevTime;
    gWaterTime = gMyePrevWaterTime;
    const VSOut prevOut = VSMain(v);

    MyeVelocityOut o;
    o.myeInner = curOut;
    o.myeCurClip = curOut.pos;
    o.myePrevClip = prevOut.pos;
    return o;
}

void MyePSVelocity(MyeVelocityOut i, out float4 myeColorOut : SV_Target0,
                   out float2 myeVelocityOut : SV_Target1)
{
    // PS は VS と別プログラム — 今フレームの値をここでも代入する (ファイル冒頭の注記参照)。
    // VS 側は前後 2 回評価したが、色 (SV_Target0) は常に今フレームの見た目を出すので
    // ここも「前」ではなく「今」を代入する
    gViewProj = gMyeCurViewProj;
    gWorld = gMyeWorld;
    gTime = gMyeCurTime;
    gWaterTime = gMyeCurWaterTime;
    myeColorOut = PSMain(i.myeInner);
    myeVelocityOut = (gMyeHistoryValid != 0)
        ? ComputeVelocityUv(i.myeCurClip, i.myePrevClip, gMyeJitterNdc)
        : float2(0.0f, 0.0f);
}
