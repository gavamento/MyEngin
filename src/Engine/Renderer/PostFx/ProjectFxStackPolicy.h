/*----
 ProjectFxStackPolicy.h  fxstack／ユーザーポストの注入可否 (M78 §4.1。M109: ルックを要求したビューは例外)
 作成者: 秋田蓮音                                09/22/2026
----*/
#pragma once
#include <cstdint>

#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

// CameraOverride (Scene View 等) 中はユーザーポスト／スタック駆動 CS を Resolve へ渡さない。
// Play / GameView (cameraOverrideActive==false) は注入する。
// 例外: lookRequested (FrameTarget::look を受けたビュー) は CameraOverride でも注入する。
// M78 §4.1 #5 の「エディタ視界は不変」は既定のまま守り、Scene ビューの「ルックを表示」を ON にしたときだけ
// 破る (理由と経緯は ADR-043)
inline bool ShouldInjectProjectFxStack(bool cameraOverrideActive, bool lookRequested)
{
    return !cameraOverrideActive || lookRequested;
}

// そのビューで実際に使う fxStack (カメラの適用中の文書)。null はそのビューのユーザーポスト／CS を消す意味。
// 「注入しないビュー / カメラ無し・CameraPostFx 無し / fxStack 未設定 / GUID がパスに解決できない」は
// どれも null に揃える。以前は fxStack を持つカメラから持たないカメラへ切り替えても前のパスが残っていた
inline AssetID EffectiveFxStack(bool cameraOverrideActive, bool lookRequested, bool hasCameraPostFx,
                                AssetID fxStack, bool pathResolvable)
{
    if (!ShouldInjectProjectFxStack(cameraOverrideActive, lookRequested) || !hasCameraPostFx || !pathResolvable) {
        return {};
    }
    return fxStack;
}

// fxstack.json を読み直すか。loaded* は直前に読んだ ID とファイル更新時刻、current* は今の値
// (更新時刻が取れないときは 0)。ID が変わったかファイルが書き換わったときだけ読み、
// 毎フレームの同期読み込みと、読めないファイルへの毎フレームの WARN を避ける
inline bool NeedsFxStackReload(AssetID loadedId, int64_t loadedStamp, AssetID currentId,
                               int64_t currentStamp)
{
    if (currentId.IsNull()) {
        return false;
    }
    return currentId != loadedId || currentStamp != loadedStamp;
}

} // namespace mye
