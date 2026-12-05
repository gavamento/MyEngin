// stb_vorbis 実装 TU (このファイル以外で「実装部の」stb_vorbis.c を include しないこと)。
// ufbx / cgltf / stb_image と同じ「external にソース同梱 + src の薄い impl TU」方式。
//
// ★StbImpl.cpp に混ぜてはいけない: stb_vorbis.c の実装部はファイルスコープで
//   int8/uint8/int16/uint16/int32/uint32/uint という無プレフィックスの typedef を撒く。
//   同一 TU に他のコードを同居させると容易に衝突するので専用 TU に隔離する。
//
// ★stb_vorbis はフレーム毎の一時領域を既定で alloca で取る。無効化するコンパイル時マクロは無く、
//   stb_vorbis_open_memory に非 NULL のアリーナを渡した時だけ malloc 経路になる。
//   ワーカースレッド (既定 1MB スタック) で回すときは必ずアリーナを渡す

#include "Engine/Engine/Audio/Playback/StbVorbis.h" // 設定マクロ + 宣言 (HEADER_ONLY)

// サードパーティ警告は /W4 で大量に出るため push(0) で抑止する (0 警告方針の維持)。
#pragma warning(push, 0)
// push(0) が黙らせるのはパーサ由来の警告だけ。C4701/C4702 系はコード生成器が出すので明示 disable が要る
#pragma warning(disable : 4701) // 初期化されていない可能性のあるローカル変数
#pragma warning(disable : 4703) // 初期化されていない可能性のあるローカル ポインタ変数
#pragma warning(disable : 4702) // 到達できないコード (最適化ビルドで出る)
#include "stb/stb_vorbis.c"     // HEADER_ONLY が外れているので実装部が展開される
#pragma warning(pop)
