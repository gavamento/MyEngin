// グループマスクの描画 (静的メッシュ、M109 sub-03)。位置だけを非ジッタの VP で変換し、PS は共通部。
// エントリ: VSMain / PSMain (ShaderManager の規約)。入力レイアウトは VS リフレクション + APPEND_ALIGNED
#include "group_mask_common.hlsli"

struct VSIn
{
    float3 pos : POSITION;
};

float4 VSMain(VSIn v) : SV_Position
{
    return mul(float4(v.pos, 1.0f), gMVP);
}
