// M42追補: GPU alpha ソートの共有定義 (setup / lds / merge の 3 本が読む)。
// ★C++ ミラー: ParticleCurves.h の kParticleSort* 定数と ParticleSort* 群。添字演算に機械照合は無い
//   (片方だけ直すと重なり順だけが静かに壊れる)。変更は必ず両方同時に。
//   ブロック長とスレッド数の 3 本だけは規則 9 が照合する。
// ★ソートの CB は 3 本とも b1 (b0 は particle_gpu_common.hlsli の GpuParticleCB が占有)。
//   片方だけ番号を変えると CB が丸ごと 0 で静かに壊れる

#define MYE_PARTICLE_SORT_BLOCK         2048
#define MYE_PARTICLE_SORT_THREADS       1024
#define MYE_PARTICLE_SORT_MERGE_THREADS 256

cbuffer ParticleSortCB : register(b1)
{
    float4   gSortViewZAxis;    // xyz = view 行列の第 3 列 (_13, _23, _33)。w = 予約
    uint4    gSortDims;         // x = sortCapacity, yzw = 予約
    uint4    gSortPass;         // x = k (0 = ブロックソート), y = j, zw = 予約
    float4x4 gSortEmitterWorld; // transpose 済み (simulationSpace=1 のときだけ読む)
    float4   gSortSpace;        // x = simulationSpace, yzw = 予約
};

// v 以上の最小の 2 冪 (C++ 側 ParticleSortNextPow2 と同値)
uint ParticleSortNextPow2(uint v)
{
    uint p = 1;
    while (p < v) {
        p <<= 1;
    }
    return p;
}

// 生存数 → 実際に回す範囲 (2 冪)。setup が k > pad のパスへグループ数 0 を書き、merge/lds はここで
// スレッドを刈る。C++ 側 ParticleSortPadFor と同値
uint ParticleSortPad(uint alive, uint sortCapacity)
{
    uint pad = ParticleSortNextPow2(alive);
    pad = max(pad, (uint)MYE_PARTICLE_SORT_BLOCK);
    return min(pad, sortCapacity);
}

// float を順序保存 uint へ (符号で場合分けする定番の変換。粒子位置は有限なので NaN は入らない)。
// C++ 側 ParticleSortKeyFromViewZ と同値
uint ParticleSortKeyFromViewZ(float z)
{
    const uint b = asuint(z);
    return (b & 0x80000000u) ? ~b : (b | 0x80000000u);
}

// 「a が先 (手前に描かれる)」= viewZ 降順 → 同値は添字昇順。
// CpuParticleBackend の比較子 `za != zb ? za > zb : a < b` と同じ規則
bool ParticleSortBefore(uint keyA, uint idxA, uint keyB, uint idxB)
{
    return (keyA != keyB) ? (keyA > keyB) : (idxA < idxB);
}

// 圧縮スレッド添字 t → 比較ペアの手前側 i (相手は i | j)。j は 2 冪。
// 下位 (j-1) ビットはそのまま、それより上を 1 ビット押し上げて j のビットを空ける (全スレッドが 1 ペアを担当)
uint ParticleSortPairIndex(uint t, uint j)
{
    return (t & (j - 1)) | ((t & ~(j - 1)) << 1);
}
