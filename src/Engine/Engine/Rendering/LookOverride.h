//====================================================================================
//                          LookOverride.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          ビュー単位のルックの重ね (試し・適用中の見た目の差し替え)
//====================================================================================
#pragma once
#include <cstdint>

#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Renderer/PostFx/FxStackAsset.h"

namespace mye {

// 1 つのビューに限って、カメラの CameraPostFx と fxstack 文書の代わりに使う見た目。D3D 型を持たない。
// FrameTarget::look が指す。null のビューは従来と完全に同じ (これは描画専用で sim に入らない)。
//
// 使う側 (RenderSystem::ResolveFxStack) が見るもの:
//   - cameraOverride (Scene ビュー) のビューは Lit 表示 (debugViewMode == 0) かつ viewKey 1..3 のときだけ読む。
//     それ以外では look を無視する。sourceCamera が生きたカメラでなければ何も足さない
//   - cameraOverride でないビューは、描いているシーンカメラを対象にする (sourceCamera は見ない)
struct LookOverride {
    // ルック対象カメラ。cameraOverride のビューが、どのカメラの適用中 (CameraPostFx / fxstack) を出すかの指定
    EntityID sourceCamera = kNullEntity;

    // false = 対象カメラの CameraPostFx (無ければグローバル設定) を使う。true = postFx を使う
    bool hasPostFx = false;
    CameraPostFxComponent postFx = {};

    // null = 対象カメラの適用中の文書 (FxStackLibrary) を使う。非 null = これを使う (試しの文書)。
    // 指す先は Render の間だけ生きていればよい。中身を書き換えたら fxRevision を進めること
    // (描画側は fxRevision が変わったときだけ文書を取り込み直す。進め忘れると古い絵が残る)
    const FxStackAsset* fxStack = nullptr;
    uint64_t fxRevision = 0;

    // 試しを描くか。fxStack が非 null のとき、適用中の文書と派生マテリアルの識別値を分ける
    // (同じ id・同じ元マテリアルでも混ざらない)
    bool isTrial = false;
};

} // namespace mye
