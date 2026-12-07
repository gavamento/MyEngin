// グループ付きポストの合成 (M109 sub-03)。出力 = lerp(入力, 効果, マスク)。
// gChannel < 0 は「マスクなし」= 入力をそのまま写す (マスクを作れなかったビューでも ping-pong を壊さない)
#include "group_mask_fullscreen.hlsli"

Texture2D gInput  : register(t0); // このパスへの入力 (効果を掛ける前)
Texture2D gEffect : register(t1); // ユーザーポストの出力
Texture2D gMask   : register(t2); // 広げ済みのマスク (gChannel 番目)

cbuffer GroupMaskCompositeCB : register(b0)
{
    int  gChannel;
    int3 gPad;
};

float4 PSMain(GroupMaskVSOut i) : SV_Target
{
    const int3 p = int3(int2(i.pos.xy), 0);
    const float4 input = gInput.Load(p);
    if (gChannel < 0) {
        return input;
    }
    const float m = gMask.Load(p)[gChannel];
    return lerp(input, gEffect.Load(p), m);
}
