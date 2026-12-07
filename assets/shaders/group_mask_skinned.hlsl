// グループマスクの描画 (スキンメッシュ、M109 sub-03)。ボーンパレットの作法は shadow_depth_skinned.hlsl と同じ。
// エントリ: VSMain / PSMain (ShaderManager の規約)

// RenderTypes.h の mye::kMaxBones と必ず一致させること (check_rules.ps1 規則 9 が検査)
#define MYE_MAX_BONES 128

#include "group_mask_common.hlsli"

// 各行列 = transpose(inverseBind * jointWorld) (行ベクトル規約)。本描画のスキニング版と同じ b3
cbuffer BonePalette : register(b3)
{
    float4x4 gBones[MYE_MAX_BONES];
};

// ★MeshVertex (GpuResources.h) の並び順どおりに宣言する (間を抜くとボーン index / weight が化ける)
struct VSIn
{
    float3 pos     : POSITION;
    float3 normal  : NORMAL;
    float2 uv      : TEXCOORD0;
    uint4  bones   : BLENDINDICES;
    float4 weights : BLENDWEIGHT;
};

float4 VSMain(VSIn v) : SV_Position
{
    float3 localPos = v.pos;
    const float wsum = v.weights.x + v.weights.y + v.weights.z + v.weights.w;
    if (wsum > 1e-4f) {
        // shadow_depth_skinned.hlsl と同一式 (行ベクトル規約: sum_i weight_i * (pos * gBones[idx_i]))
        const float4 p = float4(v.pos, 1.0f);
        float3 sp = mul(p, gBones[v.bones.x]).xyz * v.weights.x;
        sp += mul(p, gBones[v.bones.y]).xyz * v.weights.y;
        sp += mul(p, gBones[v.bones.z]).xyz * v.weights.z;
        sp += mul(p, gBones[v.bones.w]).xyz * v.weights.w;
        localPos = sp;
    }
    return mul(float4(localPos, 1.0f), gMVP);
}
