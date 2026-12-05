// デカールの投影パス (M56a / M56b、spec §6.6)。
// GBuffer のジオメトリパス直後に、投影ボックス (単位立方体 [-0.5,0.5]^3 をデカールのワールド行列で
// 変換したもの) を 1 個ずつ描き、albedo (RT0) / 法線 (RT1) / roughness (RT3 の g) を
// アルファブレンドで上描きする。
// RT2 (ワールド座標) と RT4 (画面速度 = TAA の入力) には決して書かない。
// 背景: docs/history/shaders-core-platform.md「decal_project.hlsl — 投影の組み方」
//
// 受け面の位置は GBuffer RT2 のワールド座標を Load してデカールの逆行列を掛けるだけ (深度の逆投影は不要)。
// ★ボックスは裏面 (CULL_FRONT) + 深度テスト無しで描く (表面を描くとカメラが箱に入った瞬間に消える)。
//   壁の裏の箱は、受け面が箱の外に出るので下の判定で捨てられる。
// 頂点バッファは持たず、SV_VertexID から立方体を組む (inputLayout は null)

cbuffer DecalParams : register(b0)
{
    float4x4 gViewProj;      // transpose(view*proj)。ジッタ込み (ラスタライズ用)
    float4x4 gDecalWorld;    // transpose(ローカル → ワールド)
    float4x4 gDecalInvWorld; // transpose(ワールド → ローカル)
    float4   gDecalColor;    // rgb = リニア tint / a = 不透明度
    float4   gDecalUv;       // xy = UV スケール / zw = UV オフセット
    float4   gDecalProj;     // xyz = 投影方向 (ワールド、正規化) / w = 角度フェードの cos
    // ---- M56b (末尾 append) ----
    float4   gDecalAxisX;    // xyz = ローカル +X のワールド向き (正規化) / w = 法線の強さ
    float4   gDecalAxisY;    // xyz = ローカル +Y のワールド向き (正規化) / w = 上書き roughness
    float4   gDecalSurf;     // x = 粗さの強さ / y = 法線マップ有無 (0/1) / zw = 予約
};

Texture2D gPosition : register(t0); // GBuffer RT2 (ワールド座標。a = ジオメトリ有りマーク)
// GBuffer RT1 (ワールド法線 *0.5+0.5)。★RT1 を RTV として bind するフレーム (M56b) は「RT1 のコピー」が張られる
// (同一リソースの読み書き二重バインドは不可。コピーの要否は DeferredPath が決める)
Texture2D gNormal   : register(t1);
Texture2D gDecalTex : register(t2); // 貼る画像 (null のときは白 1x1 が張られる)
Texture2D gDecalNrm : register(t3); // M56b: 接線空間の法線マップ (null のときは白 1x1)
SamplerState gSampler : register(s0); // LINEAR/CLAMP (光パスの IBL 用サンプラを流用)

struct VSOut
{
    float4 pos : SV_Position;
};

// 単位立方体の 12 三角形。値は角の bit (bit0=x bit1=y bit2=z、0 = -0.5 / 1 = +0.5)。
// 巻きは「外向き面が D3D の表面」。ラスタライザが CULL_FRONT なので、描かれるのは内向き面
static const uint kCubeCorner[36] = {
    0, 2, 3,  0, 3, 1,  // -Z
    4, 5, 7,  4, 7, 6,  // +Z
    0, 4, 6,  0, 6, 2,  // -X
    1, 3, 7,  1, 7, 5,  // +X
    0, 1, 5,  0, 5, 4,  // -Y
    2, 6, 7,  2, 7, 3,  // +Y
};

VSOut VSMain(uint vid : SV_VertexID)
{
    const uint c = kCubeCorner[vid];
    const float3 lp = float3(((c & 1u) != 0u) ? 0.5f : -0.5f,
                             ((c & 2u) != 0u) ? 0.5f : -0.5f,
                             ((c & 4u) != 0u) ? 0.5f : -0.5f);
    VSOut o;
    o.pos = mul(mul(float4(lp, 1.0f), gDecalWorld), gViewProj);
    return o;
}

// M56b: 書き先は albedo (RT0) / 法線 (RT1) / material (RT3) の 3 枚。
// ★RT2 と RT4 は意図的に飛ばしてある (SV_Target2 / 4 を宣言しない = 書きようがない。
//   DeferredPath も RTV を張らない)
struct PSOut
{
    float4 albedo   : SV_Target0;
    float4 normal   : SV_Target1;
    float4 material : SV_Target3;
};

PSOut PSMain(VSOut i)
{
    const int3 pixel = int3(int2(i.pos.xy), 0);
    const float4 gpos = gPosition.Load(pixel);
    // ★ジオメトリの無い画素 (空) を必ず先に捨てる (GBuffer はゼロクリア = 空がワールド原点に居ることになる)
    if (gpos.a < 0.5f) {
        discard;
    }
    const float3 lp = mul(float4(gpos.xyz, 1.0f), gDecalInvWorld).xyz;
    if (any(abs(lp) > 0.5f)) {
        discard; // 受け面が箱の外
    }
    // 角度フェード: 受け面が投影方向に正対しているほど濃い。受け面の法線は GBuffer から読む
    // (posW の ddx/ddy は「投影ボックスの面」のものになるので PerturbNormal 系は使えない)
    const float3 n = normalize(gNormal.Load(pixel).xyz * 2.0f - 1.0f);
    const float ndl = dot(n, -gDecalProj.xyz);
    const float fade = saturate((ndl - gDecalProj.w) / max(1.0f - gDecalProj.w, 1e-4f));
    if (fade <= 0.0f) {
        discard;
    }
    // ローカル xy → UV。y を反転しているのは「画像の上が +Y」に見えるようにするため
    const float2 uv = float2(lp.x + 0.5f, 0.5f - lp.y) * gDecalUv.xy + gDecalUv.zw;
    const float4 tex = gDecalTex.Sample(gSampler, uv);
    const float alpha = saturate(gDecalColor.a * fade * tex.a);

    PSOut o;
    // 非プリマルチプライ (ブレンドは SRC_ALPHA / INV_SRC_ALPHA)。RT0 のアルファは「ジオメトリ有り」マークで、
    // SrcBlendAlpha=ONE / DestBlendAlpha=INV_SRC_ALPHA により a + 1*(1-a) = 1 のまま保たれる
    o.albedo = float4(gDecalColor.rgb * tex.rgb, alpha);

    // ---- M56b: 法線 (RT1) ----
    // TBN はデカール自身の OBB 基底から作る。T = ローカル +X / B = ローカル -Y (UV の v 反転ぶん) /
    // N = -投影方向。3 本とも CPU 側で正規化済み
    float3 tsN = float3(0.0f, 0.0f, 1.0f);
    if (gDecalSurf.y > 0.5f) {
        tsN = gDecalNrm.Sample(gSampler, uv).xyz * 2.0f - 1.0f;
    }
    const float3 nDecal = normalize(tsN.x * gDecalAxisX.xyz - tsN.y * gDecalAxisY.xyz
                                    + tsN.z * (-gDecalProj.xyz));
    // ★アルファがそのままブレンド係数。強度 0 は dst を厳密に維持する = 法線を使わないデカールは RT1 を
    //   1 ビットも動かさない。encode が affine なので符号化空間で混ぜてよい
    o.normal = float4(nDecal * 0.5f + 0.5f, alpha * gDecalAxisX.w);

    // ---- M56b: roughness (RT3 の g だけ。r / b / a はブレンドステートの書込マスクで守る) ----
    // 係数は alpha * 粗さの強さ なので、強度 0 は厳密に恒等
    o.material = float4(0.0f, gDecalAxisY.w, 0.0f, alpha * gDecalSurf.x);
    return o;
}
