//====================================================================================
//                          ModalSelfTest.h
//  MyEngine/ 秋田蓮音                                                      09/16/2026
//                                          Deep-Modal ボクセライザのヘッドレス回帰テスト
//====================================================================================
#pragma once

namespace mye {

// Voxelizer (SAT 表面判定 / flood-fill 内部充填 / cell 変換 / .mvox 往復)、CpuModalBackend の畳み込み、
// .msfm 表、ModalSoundLibrary を検証する。ウィンドウも D3D も一切使わない
bool RunModalSelfTest();

} // namespace mye
