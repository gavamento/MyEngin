#include "Engine/Core/Ecs/Components.h"

#include <cstddef> // offsetof

#include "Engine/Core/Ecs/World.h"

namespace mye {

// 自分と**祖先すべて**を見る (M64b)。1 つでも無効なら無効。
//
// ★自エンティティしか見ないと、sim (スクリプト/衝突/物理/パーティクル) は親を無効にすれば
//   止まるのに**子の MeshRenderer だけは描かれ続ける** = 「親を消したのに見た目が残る」。
// ★親子の循環は `World::ApplySetParent` が拒否するので、この走査は必ず終わる。
// ★コストは「自分の Active 引き + 親の Hierarchy 引き」× 階層の深さ。全エンティティが
//   HierarchyComponent を必ず持つ (World の基本アーキタイプ) ので親引きは常にヒットし、
//   ルート 1 段なら Active 引き 1 回 + Hierarchy 引き 1 回で済む。
bool IsEntityActive(World& world, EntityID e)
{
    for (EntityID cur = e; !cur.IsNull(); cur = world.GetParent(cur)) {
        const auto* a = world.GetComponent<ActiveComponent>(cur);
        if (a != nullptr && !a->enabled) {
            return false;
        }
    }
    return true;
}

namespace {

// AnimatorController の params[index] を 1 要素ずつ Int32 で登録する (配列フィールドの型が無いため)。
// 型 (float 等) はコントローラのアセット側にあるので、ここではビット列として扱う
FieldDesc AnimatorParamField(uint32_t index, const char* name, const char* jp)
{
    FieldDesc d{ name, FieldType::Int32,
                 static_cast<uint32_t>(offsetof(AnimatorControllerComponent, params) + index * sizeof(int32_t)), kFieldNone };
    d.tooltip = "raw bits; float parameters are stored as their IEEE-754 bit pattern";
    return WithJp(d, jp);
}

// Light2D の points[index] を 1 要素ずつ Float2 で登録する (配列フィールドの型が無いため)
FieldDesc Light2DPointField(uint32_t index, const char* name, const char* jp)
{
    FieldDesc d{ name, FieldType::Float2,
                 static_cast<uint32_t>(offsetof(Light2DComponent, points) + index * sizeof(DirectX::XMFLOAT2)),
                 kFieldNone };
    d.tooltip = "Freeform polygon vertex (local space); only the first pointCount are used";
    return WithJp(d, jp);
}

// ShadowCaster2D の points[index] を 1 要素ずつ Float2 で登録する
FieldDesc ShadowCaster2DPointField(uint32_t index, const char* name, const char* jp)
{
    FieldDesc d{ name, FieldType::Float2,
                 static_cast<uint32_t>(offsetof(ShadowCaster2DComponent, points) + index * sizeof(DirectX::XMFLOAT2)),
                 kFieldNone };
    d.tooltip = "Polygon vertex (local space); only the first pointCount are used (source = 1)";
    return WithJp(d, jp);
}

// Line2D の points[index] を 1 要素ずつ Float2 で登録する
FieldDesc Line2DPointField(uint32_t index, const char* name, const char* jp)
{
    FieldDesc d{ name, FieldType::Float2,
                 static_cast<uint32_t>(offsetof(Line2DComponent, points) + index * sizeof(DirectX::XMFLOAT2)),
                 kFieldNone };
    d.tooltip = "Line vertex (local space); only the first pointCount are used";
    return WithJp(d, jp);
}

// SpriteShape2D の points[index] を 1 要素ずつ Float2 で登録する
FieldDesc SpriteShape2DPointField(uint32_t index, const char* name, const char* jp)
{
    FieldDesc d{ name, FieldType::Float2,
                 static_cast<uint32_t>(offsetof(SpriteShape2DComponent, points) + index * sizeof(DirectX::XMFLOAT2)),
                 kFieldNone };
    d.tooltip = "Outline vertex (local space); only the first pointCount are used";
    return WithJp(d, jp);
}

} // namespace

void RegisterBuiltinComponents()
{
    static bool registered = false;
    if (registered) {
        return;
    }
    registered = true;

    // 登録順 = TypeId。順序を変えるとシーン互換とリプレイ互換が壊れるため、
    // 追加は必ず末尾に行うこと。
    // ★末尾に足した opt-in の型 (無ければ何もしない) は、持つエンティティが既存シーンに居ないので
    //   既存シーンのワールドハッシュを 1 バイトも変えない = ReplayFile の bump は要らない。
    //   既存の型の末尾へフィールドを足した場合は別で、hash 対象ならハッシュ値は変わる (.rep は毎回
    //   録り直しの使い捨てなので bump はしない)、生バイトが伸びるので kSimSnapshotVersion は上げる。
    //   以下の各登録には、型ごとに違う理由 (hash 対象か NoHash か、など) だけを書く
    RegisterComponent<NameComponent>("Name", {
        MYE_JP("値", MYE_FIELD(NameComponent, value, String64)),
    });

    RegisterComponent<LocalTransform>("LocalTransform", {
        MYE_JP("位置", MYE_FIELD(LocalTransform, position, Float3)),
        MYE_JP("回転", MYE_FIELD(LocalTransform, rotation, Quat)),
        MYE_JP("サイズ", MYE_FIELD(LocalTransform, scale, Float3)),
    });

    RegisterComponent<WorldMatrixComponent>("WorldMatrix", {
        MYE_JP("値", MYE_FIELD_FLAGS(WorldMatrixComponent, value, Float4x4, kFieldReadOnly | kFieldNoSerialize)),
    }, kComponentNoSerialize | kComponentHidden);

    RegisterComponent<HierarchyComponent>("Hierarchy", {
        MYE_JP("親", MYE_FIELD_FLAGS(HierarchyComponent, parent, EntityRef, kFieldReadOnly | kFieldNoSerialize)),
        MYE_JP("最初の子", MYE_FIELD_FLAGS(HierarchyComponent, firstChild, EntityRef, kFieldHidden | kFieldNoSerialize)),
        MYE_JP("次の兄弟", MYE_FIELD_FLAGS(HierarchyComponent, nextSibling, EntityRef, kFieldHidden | kFieldNoSerialize)),
        MYE_JP("階層の深さ", MYE_FIELD_FLAGS(HierarchyComponent, depth, UInt32, kFieldReadOnly | kFieldNoSerialize)),
    }, kComponentNoSerialize | kComponentHidden); // 親子関係はシーンシリアライザが fileId で特別扱い

    RegisterComponent<MeshRendererComponent>("MeshRenderer", {
        MYE_JP("メッシュ", MYE_FIELD(MeshRendererComponent, mesh, AssetRef)),
        MYE_JP("マテリアル", MYE_FIELD(MeshRendererComponent, material, AssetRef)),
    });

    RegisterComponent<CameraComponent>("Camera", {
        MYE_JP("視野角 (度)", MYE_FIELD(CameraComponent, fovYDeg, Float)),
        MYE_JP("ニアクリップ", MYE_FIELD(CameraComponent, nearZ, Float)),
        MYE_JP("ファークリップ", MYE_FIELD(CameraComponent, farZ, Float)),
        MYE_JP("メインカメラ", MYE_FIELD(CameraComponent, isPrimary, Bool)),
        MYE_JP("正射影", MYE_FIELD(CameraComponent, orthographic, Bool)),
        MYE_JP("正射影の半高", MYE_FIELD(CameraComponent, orthoSize, Float)),
    });

    RegisterComponent<LightComponent>("Light", {
        MYE_JP("色", MYE_FIELD(LightComponent, color, Float3)),
        MYE_JP("強度", MYE_FIELD(LightComponent, intensity, Float)),
        MYE_JP("環境光", MYE_FIELD(LightComponent, ambient, Float3)),
        MYE_JP("種類", MYE_FIELD(LightComponent, type, Int32)),
        MYE_JP("範囲", MYE_FIELD(LightComponent, range, Float)),
        MYE_JP("スポット内角 (度)", MYE_FIELD(LightComponent, spotInnerDeg, Float)),
        MYE_JP("スポット外角 (度)", MYE_FIELD(LightComponent, spotOuterDeg, Float)),
        MYE_JP("影を落とす", MYE_FIELD(LightComponent, castShadow, Bool)), // M54b (点/スポット用)
        MYE_JP("安全半径", MYE_FIELD(LightComponent, safeRadius, Float)),
    });

    RegisterComponent<FileIdComponent>("FileId", {
        MYE_JP("値", MYE_FIELD_FLAGS(FileIdComponent, value, UInt64, kFieldReadOnly | kFieldNoSerialize)),
    }, kComponentNoSerialize | kComponentHidden); // シリアライザが "fileId" として特別扱い

    RegisterComponent<ParticleEmitterComponent>("ParticleEmitter", {
        MYE_JP("放出レート", MYE_FIELD(ParticleEmitterComponent, rate, Float)),
        MYE_JP("形状", MYE_FIELD(ParticleEmitterComponent, shape, Int32)),
        MYE_JP("形状の半径", MYE_FIELD(ParticleEmitterComponent, shapeRadius, Float)),
        MYE_JP("コーン角 (度)", MYE_FIELD(ParticleEmitterComponent, coneAngleDeg, Float)),
        MYE_JP("ボックスの広がり", MYE_FIELD(ParticleEmitterComponent, boxExtents, Float3)),
        MYE_JP("寿命 (最小)", MYE_FIELD(ParticleEmitterComponent, lifetimeMin, Float)),
        MYE_JP("寿命 (最大)", MYE_FIELD(ParticleEmitterComponent, lifetimeMax, Float)),
        MYE_JP("初速 (最小)", MYE_FIELD(ParticleEmitterComponent, speedMin, Float)),
        MYE_JP("初速 (最大)", MYE_FIELD(ParticleEmitterComponent, speedMax, Float)),
        MYE_JP("サイズ (最小)", MYE_FIELD(ParticleEmitterComponent, sizeMin, Float)),
        MYE_JP("サイズ (最大)", MYE_FIELD(ParticleEmitterComponent, sizeMax, Float)),
        MYE_JP("開始色", MYE_FIELD(ParticleEmitterComponent, colorBegin, Color)),
        MYE_JP("終了色", MYE_FIELD(ParticleEmitterComponent, colorEnd, Color)),
        MYE_JP("サイズ終端の倍率", MYE_FIELD(ParticleEmitterComponent, sizeEndScale, Float)),
        MYE_JP("重力", MYE_FIELD(ParticleEmitterComponent, gravity, Float3)),
        MYE_JP("風", MYE_FIELD(ParticleEmitterComponent, wind, Float3)),
        MYE_JP("乱流", MYE_FIELD(ParticleEmitterComponent, turbulence, Float)),
        MYE_JP("ブレンド", MYE_FIELD(ParticleEmitterComponent, blendMode, Int32)),
        MYE_JP("シード", MYE_FIELD(ParticleEmitterComponent, seed, UInt32)),
        MYE_JP("最大数", MYE_FIELD(ParticleEmitterComponent, maxParticles, Int32)),
        // M32a: ライフサイクル + 多点グラデーション + テクスチャ/フリップブック + ソフトパーティクル。
        // 末尾 append なので既存シーンは既定値ロードで挙動不変 (ハッシュは変わる → golden 再記録)。
        MYE_JP("再生中", MYE_FIELD(ParticleEmitterComponent, playing, Bool)),
        MYE_JP("長さ (tick)", MYE_FIELD(ParticleEmitterComponent, durationTicks, Int32)),
        MYE_JP("ループ", MYE_FIELD(ParticleEmitterComponent, looping, Bool)),
        MYE_JP("バースト数", MYE_FIELD(ParticleEmitterComponent, burstCount, Int32)),
        MYE_JP("中間色 1", MYE_FIELD(ParticleEmitterComponent, colorMid1, Color)),
        MYE_JP("中間色 1 の t", MYE_FIELD(ParticleEmitterComponent, colorMidT1, Float)),
        MYE_JP("中間色 2", MYE_FIELD(ParticleEmitterComponent, colorMid2, Color)),
        MYE_JP("中間色 2 の t", MYE_FIELD(ParticleEmitterComponent, colorMidT2, Float)),
        MYE_JP("サイズ中間の倍率", MYE_FIELD(ParticleEmitterComponent, sizeMidScale, Float)),
        MYE_JP("サイズ中間 t", MYE_FIELD(ParticleEmitterComponent, sizeMidT, Float)),
        MYE_JP("テクスチャ", MYE_FIELD(ParticleEmitterComponent, texture, AssetRef)),
        MYE_JP("フリップ列数", MYE_FIELD(ParticleEmitterComponent, flipTilesX, Int32)),
        MYE_JP("フリップ行数", MYE_FIELD(ParticleEmitterComponent, flipTilesY, Int32)),
        MYE_JP("フリップ周回数", MYE_FIELD(ParticleEmitterComponent, flipCycles, Float)),
        MYE_JP("ソフトフェード距離", MYE_FIELD(ParticleEmitterComponent, softFadeDistance, Float)),
        // M42e: GPU 深度衝突 (末尾 append)
        MYE_JP("深度バッファ衝突", MYE_FIELD(ParticleEmitterComponent, depthCollision, Bool)),
        MYE_JP("衝突時の反発", MYE_FIELD_RANGE(ParticleEmitterComponent, collisionBounce, Float, 0.0f, 1.0f)),
        // M61a: A群拡張 (末尾 append)。既定値では拡張を使わない経路とビット同一
        MYE_JP("速度の継承", MYE_FIELD(ParticleEmitterComponent, velocityInheritance, Float)),
        MYE_JP("シミュレーション空間", MYE_FIELD(ParticleEmitterComponent, simulationSpace, Int32)),
        MYE_JP("プリウォーム (秒)", MYE_FIELD(ParticleEmitterComponent, prewarmTime, Float)),
        MYE_JP("サブフレーム放出", MYE_FIELD(ParticleEmitterComponent, subframeEmission, Bool)),
        MYE_JP("乱流モード", MYE_FIELD(ParticleEmitterComponent, turbulenceMode, Int32)),
        MYE_JP("ノイズ周波数", MYE_FIELD(ParticleEmitterComponent, noiseFrequency, Float)),
        MYE_JP("ノイズ速度", MYE_FIELD(ParticleEmitterComponent, noiseSpeed, Float)),
        MYE_JP("放出元", MYE_FIELD(ParticleEmitterComponent, emitFrom, Int32)),
        // M63a: B群 = 描画表現力 (末尾 append)。既定値では B 群を使わない経路とビット同一
        MYE_JP("回転 (最小)", MYE_FIELD(ParticleEmitterComponent, rotationMin, Float)),
        MYE_JP("回転 (最大)", MYE_FIELD(ParticleEmitterComponent, rotationMax, Float)),
        MYE_JP("角速度 (最小)", MYE_FIELD(ParticleEmitterComponent, rotationSpeedMin, Float)),
        MYE_JP("角速度 (最大)", MYE_FIELD(ParticleEmitterComponent, rotationSpeedMax, Float)),
        MYE_JP("速度ストレッチ", MYE_FIELD(ParticleEmitterComponent, stretchScale, Float)),
        MYE_JP("ストレッチ上限", MYE_FIELD(ParticleEmitterComponent, stretchMax, Float)),
        MYE_JP("フリップ FPS", MYE_FIELD(ParticleEmitterComponent, flipFps, Float)),
        MYE_JP("フリップ補間", MYE_FIELD(ParticleEmitterComponent, flipBlend, Bool)),
        MYE_JP("フリップ開始をランダム化", MYE_FIELD(ParticleEmitterComponent, flipRandomStart, Bool)),
        MYE_JP("ライティング", MYE_FIELD(ParticleEmitterComponent, lightingMode, Int32)),
        MYE_JP("ラップ拡散", MYE_FIELD_RANGE(ParticleEmitterComponent, lightWrap, Float, 0.0f, 1.0f)),
        MYE_JP("受光の強さ", MYE_FIELD(ParticleEmitterComponent, lightIntensity, Float)),
        MYE_JP("影を受ける", MYE_FIELD(ParticleEmitterComponent, lightReceiveShadow, Bool)),
        MYE_JP("衝突の厚み", MYE_FIELD(ParticleEmitterComponent, collisionThickness, Float)),
        MYE_JP("衝突時の摩擦", MYE_FIELD_RANGE(ParticleEmitterComponent, collisionFriction, Float, 0.0f, 1.0f)),
        MYE_JP("衝突時の寿命損失", MYE_FIELD_RANGE(ParticleEmitterComponent, collisionLifeLoss, Float, 0.0f, 1.0f)),
        MYE_JP("解析床と衝突", MYE_FIELD(ParticleEmitterComponent, collisionFloor, Bool)),
        MYE_JP("解析床の高さ", MYE_FIELD(ParticleEmitterComponent, collisionFloorY, Float)),
        MYE_JP("場の流れへの追従", MYE_FIELD_RANGE(ParticleEmitterComponent, fieldInfluence, Float, 0.0f, 10.0f)),
    });

    // M28a: height / friction、M36a: layer / mask / meshAsset を末尾 append
    // (フィールド順変更なし = シーン互換維持。既存シーンは欠損フィールドをデフォルト値でロード。
    //  hash 対象)
    RegisterComponent<ColliderComponent>("Collider", {
        MYE_JP("形状", MYE_FIELD(ColliderComponent, shape, Int32)),
        MYE_JP("半径", MYE_FIELD(ColliderComponent, radius, Float)),
        MYE_JP("ハーフサイズ", MYE_FIELD(ColliderComponent, halfExtents, Float3)),
        MYE_JP("トリガー", MYE_FIELD(ColliderComponent, isTrigger, Bool)),
        MYE_JP("高さ", MYE_FIELD(ColliderComponent, height, Float)),
        MYE_JP("摩擦", MYE_FIELD(ColliderComponent, friction, Float)),
        MYE_JP("レイヤー", MYE_FIELD_TIP(ColliderComponent, layer, Int32, "collision layer 0..31")),
        MYE_JP("衝突マスク", MYE_FIELD_TIP(ColliderComponent, mask, UInt32, "layers this collider hits (bitmask)")),
        MYE_JP("メッシュアセット", MYE_FIELD(ColliderComponent, meshAsset, AssetRef)), // shape=3 静的メッシュ / shape=4 .terrain.json / shape=6, 7 .shape2d.json
        // M59a2: 物理マテリアル (末尾 append)。未割当の挙動のビット同一は
        // PhysicsSelfTest の [phys] body ビットパターン照合が見る (ワールドハッシュ値は変わるため)
        MYE_JP("物理マテリアル", MYE_FIELD(ColliderComponent, physMaterial, AssetRef)),
        MYE_JP("材料の上書き", MYE_FIELD(ColliderComponent, materialOverrideBits, UInt32)),
        MYE_JP("中心", MYE_FIELD(ColliderComponent, center, Float3)),
        MYE_JP("回転", MYE_FIELD(ColliderComponent, rotation, Quat)),
        // M94a: 一方通行 (opt-in、末尾 append)
        MYE_JP("一方通行",
               MYE_FIELD_TIP(ColliderComponent, oneWay, Bool,
                             "Static / kinematic only: lets bodies pass from below and from the "
                             "side, and catches bodies that land on top")),
    });

    // M10: 無ければ有効扱い
    RegisterComponent<ActiveComponent>("Active", {
        MYE_JP("有効", MYE_FIELD(ActiveComponent, enabled, Bool)),
    });

    // M13: プレハブタグ。純データ (どのシステムにも参加しない = sim 非影響)。
    // kComponentHidden で Inspector の Add/一覧から隠すが、シリアライズ+ハッシュはされる。
    RegisterComponent<PrefabInstanceComponent>("PrefabInstance", {
        MYE_JP("プレハブハッシュ", MYE_FIELD_FLAGS(PrefabInstanceComponent, prefabHash, UInt64, kFieldReadOnly)),
        // M48c: 末尾追加
        MYE_JP("外側ローカル ID", MYE_FIELD_FLAGS(PrefabInstanceComponent, outerLocalId, UInt64, kFieldReadOnly)),
    }, kComponentHidden);

    RegisterComponent<PrefabLinkComponent>("PrefabLink", {
        MYE_JP("ローカル ID", MYE_FIELD_FLAGS(PrefabLinkComponent, localId, UInt64, kFieldReadOnly)),
    }, kComponentHidden);

    // M14: アニメータ。無ければ何もしない
    RegisterComponent<AnimatorComponent>("Animator", {
        MYE_JP("クリップ", MYE_FIELD(AnimatorComponent, clip, AssetRef)),
        MYE_JP("再生位置 (tick)", MYE_FIELD_FLAGS(AnimatorComponent, timeTicks, Int32, kFieldReadOnly)),
        MYE_JP("速度", MYE_FIELD(AnimatorComponent, speed, Int32)),
        MYE_JP("ループ", MYE_FIELD(AnimatorComponent, loop, Bool)),
        MYE_JP("再生中", MYE_FIELD(AnimatorComponent, playing, Bool)),
    });

    // M18: スケルタルスキニング。ポーズは描画専用なので **kComponentNoHash**。
    // M18 追補: loop / fadeTicks (設定) と、クロスフェードの再生状態 5 本 (末尾)。
    // 再生状態は SkinningSystem が毎 tick 書く値なので **シーンに保存しない** (kFieldNoSerialize)。
    // 保存すると「編集中に clip を変えて保存」したシーンが、再生開始の 1 tick 目に古い clip から
    // フェードしてしまう。生バイトは snapshot に載る
    RegisterComponent<SkinnedMeshComponent>("SkinnedMesh", {
        MYE_JP("モデル", MYE_FIELD(SkinnedMeshComponent, model, AssetRef)),
        MYE_JP("クリップ", MYE_FIELD(SkinnedMeshComponent, clip, Int32)),
        MYE_JP("再生位置 (tick)", MYE_FIELD_FLAGS(SkinnedMeshComponent, timeTicks, Int32, kFieldReadOnly)),
        MYE_JP("再生中", MYE_FIELD(SkinnedMeshComponent, playing, Bool)),
        MYE_JP("ループ", MYE_FIELD(SkinnedMeshComponent, loop, Bool)),
        MYE_JP("クロスフェード (tick)", MYE_FIELD(SkinnedMeshComponent, fadeTicks, Int32)),
        MYE_JP("観測したクリップ", MYE_FIELD_FLAGS(SkinnedMeshComponent, observedClip, Int32, kFieldReadOnly | kFieldNoSerialize)),
        MYE_JP("フェード元クリップ", MYE_FIELD_FLAGS(SkinnedMeshComponent, fromClip, Int32, kFieldReadOnly | kFieldNoSerialize)),
        MYE_JP("フェード元の再生位置 (tick)", MYE_FIELD_FLAGS(SkinnedMeshComponent, fromTimeTicks, Int32, kFieldReadOnly | kFieldNoSerialize)),
        MYE_JP("フェード経過 (tick)", MYE_FIELD_FLAGS(SkinnedMeshComponent, fadeElapsed, Int32, kFieldReadOnly | kFieldNoSerialize)),
        MYE_JP("フェード長 (tick)", MYE_FIELD_FLAGS(SkinnedMeshComponent, fadeTotal, Int32, kFieldReadOnly | kFieldNoSerialize)),
    }, kComponentNoHash);

    // M20: 剛体。velocity は積分される sim 状態なので **hash 対象** (kComponentNoHash を付けない)。
    // M28b: angularVelocity / angularDamping / freezeRotation を末尾 append。
    // angularVelocity は積分される sim 状態なので hash 対象 (velocity と同格)
    RegisterComponent<RigidbodyComponent>("Rigidbody", {
        MYE_JP("速度", MYE_FIELD(RigidbodyComponent, velocity, Float3)),
        MYE_JP("質量", MYE_FIELD(RigidbodyComponent, mass, Float)),
        MYE_JP("移動の減衰", MYE_FIELD(RigidbodyComponent, linearDamping, Float)),
        MYE_JP("反発", MYE_FIELD(RigidbodyComponent, restitution, Float)),
        MYE_JP("重力スケール", MYE_FIELD(RigidbodyComponent, gravityScale, Float)),
        MYE_JP("キネマティック", MYE_FIELD(RigidbodyComponent, isKinematic, Bool)),
        MYE_JP("角速度", MYE_FIELD(RigidbodyComponent, angularVelocity, Float3)),
        MYE_JP("回転の減衰", MYE_FIELD(RigidbodyComponent, angularDamping, Float)),
        MYE_JP("回転を固定", MYE_FIELD(RigidbodyComponent, freezeRotation, Bool)),
        // M59a2: 密度→質量導出 (opt-in、末尾 append)
        MYE_JP("密度から質量", MYE_FIELD_TIP(RigidbodyComponent, useDensity, Bool,
                                             "mass = material density x scaled shape volume "
                                             "(needs a collider with a phys material)")),
        // M59f1: ジャイロ項 + 質量中心オフセット (どちらも opt-in、末尾 append)
        MYE_JP("ジャイロ効果",
               MYE_FIELD_TIP(RigidbodyComponent, gyroscopic, Bool,
                             "Integrate the gyroscopic term (omega x I omega). Off by default; "
                             "a sphere is unaffected by construction")),
        MYE_JP("質量中心",
               MYE_FIELD_TIP(RigidbodyComponent, centerOfMass, Float3,
                             "Local offset of the centre of mass from the shape origin. The "
                             "inertia tensor is taken to be about this point")),
        // M59h: スリープ状態 (ソルバが書く sim 状態。Inspector からは観測用)
        MYE_JP("スリープ計数",
               MYE_FIELD_TIP(RigidbodyComponent, sleepTicks, Int32,
                             "Consecutive quiet ticks. Driven by the solver")),
        MYE_JP("スリープ中",
               MYE_FIELD_TIP(RigidbodyComponent, isSleeping, Bool,
                             "Asleep: the solver skips it and its velocities are exactly zero")),
        // M59j: 連続衝突判定 (opt-in、末尾 append)
        MYE_JP("連続衝突判定 (CCD)",
               MYE_FIELD_TIP(RigidbodyComponent, ccd, Bool,
                             "Sweep this body when it moves further than its own size in one "
                             "substep, so it stops at the first touch instead of tunnelling")),
        // M60e: 複合コライダー (opt-in、末尾 append)
        MYE_JP("複合コライダー",
               MYE_FIELD_TIP(RigidbodyComponent, compoundColliders, Bool,
                             "Absorb the colliders of descendants that have no rigidbody of "
                             "their own, and derive the centre of mass and inertia from them")),
        // M94a: 平面拘束 (opt-in、末尾 append)
        MYE_JP("2D 平面拘束",
               MYE_FIELD_TIP(RigidbodyComponent, plane2D, Bool,
                             "Constrain to the XY plane: z is held at its start value and only "
                             "rotation about Z remains. Bodies at different z never touch")),
        // ---- M95: ルートモーションの縦 ----
        MYE_JP("縦入力を使う",
               MYE_FIELD_FLAGS(RigidbodyComponent, useVerticalInput, Bool, kFieldReadOnly)),
        MYE_JP("縦入力",
               MYE_FIELD_FLAGS(RigidbodyComponent, verticalInput, Float, kFieldReadOnly)),
    });

    // M21: ゲーム内 UI。描画専用なので **kComponentNoHash**。
    // serialize はされる (UI をシーン保存/Inspector 編集可能)。
    // ★配置 (anchor / x / y / w / h / space) は RectTransform が持つ (M75a)。旧シーンの
    //   同名キーは SceneSerializer::ReadEntityComponents が拾って RectTransform に変換する
    //   (ここにフィールドを置くと二重管理になる — 変換の正本は uilayout::FromLegacyRect の 1 本)
    RegisterComponent<UIElementComponent>("UIElement", {
        MYE_JP("種類", MYE_FIELD(UIElementComponent, kind, Int32)),
        MYE_JP("色", MYE_FIELD(UIElementComponent, color, Color)),
        MYE_JP("テクスチャ", MYE_FIELD(UIElementComponent, texture, AssetRef)),
        MYE_JP("文字サイズ", MYE_FIELD(UIElementComponent, fontScale, Float)),
        MYE_JP("描画順", MYE_FIELD(UIElementComponent, order, Int32)),
        MYE_JP("テキスト", MYE_FIELD(UIElementComponent, text, String256)),
        // M35 拡張 (末尾 append)
        MYE_JP("フィル量", MYE_FIELD_RANGE(UIElementComponent, fillAmount, Float, 0.0f, 1.0f)),
        MYE_JP("フィル方向", MYE_FIELD_TIP(UIElementComponent, fillMode, Int32, "0=off 1=horizontal 2=vertical")),
        MYE_JP("スライス境界", MYE_FIELD_TIP(UIElementComponent, sliceBorder, Float4, "9-slice border px (l,t,r,b)")),
        MYE_JP("9 スライス", MYE_FIELD(UIElementComponent, sliced, Bool)),
        MYE_JP("フォーカス可", MYE_FIELD(UIElementComponent, focusable, Bool)),
        MYE_JP("フォーカス中", MYE_FIELD(UIElementComponent, focused, Bool)),
        // M51e 拡張 (末尾 append)
        MYE_JP("子をクリップ", MYE_FIELD(UIElementComponent, clipChildren, Bool)),
        MYE_JP("文字整列", MYE_FIELD_TIP(UIElementComponent, align, Int32, "9-grid 0..8 (text only)")),
        MYE_JP("折返し", MYE_FIELD_TIP(UIElementComponent, wrap, Int32, "0=off 1=char wrap at width")),
        // ワールド追従 UI (末尾 append、NoHash)。追従は自動判定 — これらは追従要素の見た目調整
        MYE_JP("距離で縮む", MYE_FIELD_TIP(UIElementComponent, distanceScale, Bool,
                                           "scale by camera distance (world-attached UI only)")),
        MYE_JP("等倍距離 (m)", MYE_FIELD_TIP(UIElementComponent, distanceRef, Float,
                                             "distance at which scale = 1.0")),
        MYE_JP("画面内にクランプ", MYE_FIELD_TIP(UIElementComponent, clampToScreen, Bool,
                                                 "keep the rect on screen (world-attached UI only)")),
    }, kComponentNoHash | kComponentUiAux);

    // M22: Animator Controller。LocalTransform を駆動するので **hash 対象** (kComponentNoHash 無し)。
    // params[16] は配列なので各要素を Int32 で登録する (hash + serialize + Inspector)
    RegisterComponent<AnimatorControllerComponent>("AnimatorController", {
        MYE_JP("コントローラ", MYE_FIELD(AnimatorControllerComponent, controller, AssetRef)),
        MYE_JP("現在のステート", MYE_FIELD_FLAGS(AnimatorControllerComponent, currentState, Int32, kFieldReadOnly)),
        MYE_JP("ステート経過 (tick)", MYE_FIELD_FLAGS(AnimatorControllerComponent, stateTimeTicks, Int32, kFieldReadOnly)),
        MYE_JP("遷移先", MYE_FIELD_FLAGS(AnimatorControllerComponent, transitionTo, Int32, kFieldReadOnly)),
        MYE_JP("遷移経過 (tick)", MYE_FIELD_FLAGS(AnimatorControllerComponent, transitionTick, Int32, kFieldReadOnly)),
        MYE_JP("遷移時間 (tick)", MYE_FIELD_FLAGS(AnimatorControllerComponent, transitionDuration, Int32, kFieldReadOnly)),
        MYE_JP("遷移先の再生位置", MYE_FIELD_FLAGS(AnimatorControllerComponent, transitionToTime, Int32, kFieldReadOnly)),
        AnimatorParamField(0, "param0", "パラメータ 0"),
        AnimatorParamField(1, "param1", "パラメータ 1"),
        AnimatorParamField(2, "param2", "パラメータ 2"),
        AnimatorParamField(3, "param3", "パラメータ 3"),
        // M89c: 4 → 16 (末尾 append)。float 型のパラメータもビット列の Int32 として保存・ハッシュする
        AnimatorParamField(4, "param4", "パラメータ 4"),
        AnimatorParamField(5, "param5", "パラメータ 5"),
        AnimatorParamField(6, "param6", "パラメータ 6"),
        AnimatorParamField(7, "param7", "パラメータ 7"),
        AnimatorParamField(8, "param8", "パラメータ 8"),
        AnimatorParamField(9, "param9", "パラメータ 9"),
        AnimatorParamField(10, "param10", "パラメータ 10"),
        AnimatorParamField(11, "param11", "パラメータ 11"),
        AnimatorParamField(12, "param12", "パラメータ 12"),
        AnimatorParamField(13, "param13", "パラメータ 13"),
        AnimatorParamField(14, "param14", "パラメータ 14"),
        AnimatorParamField(15, "param15", "パラメータ 15"),
        MYE_JP("ステートの位相", MYE_FIELD_FLAGS(AnimatorControllerComponent, statePhase, UInt32, kFieldReadOnly)),
        MYE_JP("遷移先の位相", MYE_FIELD_FLAGS(AnimatorControllerComponent, transitionToPhase, UInt32, kFieldReadOnly)),
        MYE_JP("ステートに入った直後", MYE_FIELD_FLAGS(AnimatorControllerComponent, stateEntered, Int32, kFieldReadOnly)),
        MYE_JP("ルートモーションの速度", MYE_FIELD_FLAGS(AnimatorControllerComponent, rootMotionVelocity, Float3, kFieldReadOnly)),
        MYE_JP("ルートモーションを適用", MYE_FIELD_TIP(AnimatorControllerComponent, applyRootMotion, Bool,
                                                         "move this entity by the root joint's horizontal motion "
                                                         "(NavMeshAgent with updatePosition off / Rigidbody / "
                                                         "CharacterController / Transform), turn it by the root's yaw "
                                                         "(unless a NavMeshAgent has updateRotation on) and remove "
                                                         "both from the pose")),
        MYE_JP("ルートモーションの回転", MYE_FIELD_FLAGS(AnimatorControllerComponent, rootMotionDeltaRotation, Quat, kFieldReadOnly)),
        // ---- M95: ヒットストップ ----
        MYE_JP("停止の残り (tick)", MYE_FIELD_FLAGS(AnimatorControllerComponent, pauseTicks, Int32, kFieldReadOnly)),
    });
    static_assert(AnimatorControllerComponent::kMaxParams == 16, "上の param0..15 の並びを増減に合わせる");

    // M29a: 定常力。Rigidbody の velocity (hash 対象) を決定論的に駆動するので **hash 対象**。
    RegisterComponent<ConstantForceComponent>("ConstantForce", {
        MYE_JP("力", MYE_FIELD(ConstantForceComponent, force, Float3)),
        MYE_JP("トルク", MYE_FIELD(ConstantForceComponent, torque, Float3)),
        MYE_JP("ローカル座標系", MYE_FIELD(ConstantForceComponent, relative, Int32)),
    });

    // M29a: 距離バネジョイント。速度を駆動するので **hash 対象**。
    // connectedEntity は EntityRef → シーン保存は fileId 変換、プレハブは既存 remap が面倒を見る
    RegisterComponent<SpringJointComponent>("SpringJoint", {
        MYE_JP("接続先", MYE_FIELD(SpringJointComponent, connectedEntity, EntityRef)),
        MYE_JP("自然長", MYE_FIELD_RANGE(SpringJointComponent, restLength, Float, 0.0f, 1000.0f)),
        MYE_JP("ばね定数", MYE_FIELD_TIP(SpringJointComponent, stiffness, Float,
                      "安定条件: stiffness*dt^2/mass < 4 (dt=1/60 → mass=1 で k < 14400)")),
        MYE_JP("減衰", MYE_FIELD_RANGE(SpringJointComponent, damping, Float, 0.0f, 100000.0f)),
    });

    // M29b: キャラクターコントローラ。LocalTransform を駆動する sim 状態なので **hash 対象**。
    RegisterComponent<CharacterControllerComponent>("CharacterController", {
        MYE_JP("半径", MYE_FIELD_RANGE(CharacterControllerComponent, radius, Float, 0.01f, 10.0f)),
        MYE_JP("高さ", MYE_FIELD_RANGE(CharacterControllerComponent, height, Float, 0.1f, 20.0f)),
        MYE_JP("登れる傾斜 (度)", MYE_FIELD_RANGE(CharacterControllerComponent, slopeLimitDeg, Float, 0.0f, 89.0f)),
        MYE_JP("スキン幅", MYE_FIELD_RANGE(CharacterControllerComponent, skinWidth, Float, 0.0f, 0.5f)),
        MYE_JP("重力スケール", MYE_FIELD(CharacterControllerComponent, gravityScale, Float)),
        MYE_JP("移動入力", MYE_FIELD(CharacterControllerComponent, moveInput, Float3)),
        MYE_JP("速度", MYE_FIELD_FLAGS(CharacterControllerComponent, velocity, Float3, kFieldReadOnly)),
        MYE_JP("ジャンプ速度", MYE_FIELD_FLAGS(CharacterControllerComponent, jumpSpeed, Float, kFieldHidden)),
        MYE_JP("接地している", MYE_FIELD_FLAGS(CharacterControllerComponent, isGrounded, Bool, kFieldReadOnly)),
        MYE_JP("登れる段差", MYE_FIELD_RANGE(CharacterControllerComponent, stepOffset, Float, 0.0f, 5.0f)),
        // M94i: 2D モード (末尾 append)。read-only は CharacterControllerSystem が書く sim 状態なので hash 対象のまま
        MYE_JP("2D モード",
               MYE_FIELD_TIP(CharacterControllerComponent, plane2D, Bool,
                             "Side-scroller mode: moveInput.z is ignored and z is held at its start value "
                             "(bodies at a different z never touch). Platforms must be moved through a "
                             "kinematic Rigidbody velocity, not by editing the Transform")),
        MYE_JP("一方通行を無視",
               MYE_FIELD_TIP(CharacterControllerComponent, ignoreOneWay, Bool,
                             "While true, one-way platforms are ignored (drop down through them)")),
        MYE_JP("押す力",
               MYE_FIELD_TIP(CharacterControllerComponent, pushPower, Float,
                             "> 0: pushing a non-kinematic plane2D rigidbody adds pushPower * moveInput.x to its "
                             "velocity.x each tick (not divided by mass)")),
        MYE_JP("壁の接触",
               MYE_FIELD_FLAGS(CharacterControllerComponent, wallContact, Int32, kFieldReadOnly)),
        MYE_JP("離地からの tick",
               MYE_FIELD_FLAGS(CharacterControllerComponent, ticksSinceGrounded, Int32, kFieldReadOnly)),
        MYE_JP("接地している床",
               MYE_FIELD_FLAGS(CharacterControllerComponent, groundEntity, EntityRef, kFieldReadOnly)),
        MYE_JP("床の速度",
               MYE_FIELD_FLAGS(CharacterControllerComponent, groundVelocity, Float3, kFieldReadOnly)),
        // ---- M95: CC 同士の押し出しと接触通知 ----
        MYE_JP("CC 同士で押し合う",
               MYE_FIELD_TIP(CharacterControllerComponent, collideCharacters, Bool,
                             "Both characters must be true to push each other out. Each character is pushed out "
                             "of the other's capsule at the start of the tick (no momentum exchange)")),
        MYE_JP("押し合いの優先度",
               MYE_FIELD_TIP(CharacterControllerComponent, pushPriority, Int32,
                             "A character ignores others with lower priority (only the lower one is pushed out). "
                             "Equal priority: both stop")),
        MYE_JP("接触を通知",
               MYE_FIELD_TIP(CharacterControllerComponent, reportContacts, Bool,
                             "Report touched floors, bodies and characters as contacts (OnCollisionEnter/Stay/Exit)")),
        // ---- M95: ルートモーションの縦 ----
        MYE_JP("縦入力を使う",
               MYE_FIELD_FLAGS(CharacterControllerComponent, useVerticalInput, Bool, kFieldReadOnly)),
        MYE_JP("縦入力",
               MYE_FIELD_FLAGS(CharacterControllerComponent, verticalInput, Float, kFieldReadOnly)),
    });

    // M29c: スプライト/トレイル/3D テキスト。描画専用なので **kComponentNoHash**。
    // serialize はされる
    RegisterComponent<SpriteRendererComponent>("SpriteRenderer", {
        MYE_JP("テクスチャ", MYE_FIELD(SpriteRendererComponent, texture, AssetRef)),
        MYE_JP("色", MYE_FIELD(SpriteRendererComponent, color, Color)),
        MYE_JP("サイズ", MYE_FIELD(SpriteRendererComponent, size, Float2)),
        MYE_JP("ビルボード", MYE_FIELD(SpriteRendererComponent, billboardMode, Int32)),
    }, kComponentNoHash);

    RegisterComponent<TrailRendererComponent>("TrailRenderer", {
        MYE_JP("継続時間", MYE_FIELD_RANGE(TrailRendererComponent, duration, Float, 0.02f, 30.0f)),
        MYE_JP("幅", MYE_FIELD_RANGE(TrailRendererComponent, width, Float, 0.001f, 10.0f)),
        MYE_JP("開始色", MYE_FIELD(TrailRendererComponent, colorBegin, Color)),
        MYE_JP("終了色", MYE_FIELD(TrailRendererComponent, colorEnd, Color)),
        MYE_JP("頂点の最小間隔", MYE_FIELD_RANGE(TrailRendererComponent, minVertexDistance, Float, 0.001f, 10.0f)),
        MYE_JP("放出中", MYE_FIELD(TrailRendererComponent, emitting, Bool)),
    }, kComponentNoHash);

    RegisterComponent<TextMeshComponent>("TextMesh", {
        MYE_JP("テキスト", MYE_FIELD(TextMeshComponent, text, String256)),
        MYE_JP("文字サイズ", MYE_FIELD_RANGE(TextMeshComponent, fontScale, Float, 0.05f, 50.0f)),
        MYE_JP("色", MYE_FIELD(TextMeshComponent, color, Color)),
        MYE_JP("ビルボード", MYE_FIELD(TextMeshComponent, billboardMode, Int32)),
    }, kComponentNoHash);

    // M29d: スカイボックス/フォグ。描画専用なので **kComponentNoHash** (末尾にフィールドを
    // 足してもハッシュは変わらない)
    RegisterComponent<SkyboxComponent>("Skybox", {
        MYE_JP("モード", MYE_FIELD(SkyboxComponent, mode, Int32)),
        MYE_JP("上の色", MYE_FIELD(SkyboxComponent, topColor, Color)),
        MYE_JP("地平線の色", MYE_FIELD(SkyboxComponent, horizonColor, Color)),
        MYE_JP("下の色", MYE_FIELD(SkyboxComponent, bottomColor, Color)),
        MYE_JP("テクスチャ", MYE_FIELD(SkyboxComponent, cubemapTexture, AssetRef)),
        // 2026-09-14: 星空と環境光の切り離し (末尾 append。欠けた古いシーンは既定値 = 星なし + 空の色で環境光)
        MYE_JP("星の密度", MYE_FIELD_RANGE(SkyboxComponent, starDensity, Float, 0.0f, 1.0f)),
        MYE_JP("星の明るさ", MYE_FIELD_RANGE(SkyboxComponent, starBrightness, Float, 0.0f, 20.0f)),
        MYE_JP("星の瞬き", MYE_FIELD_RANGE(SkyboxComponent, starTwinkle, Float, 0.0f, 1.0f)),
        MYE_JP("星の細かさ", MYE_FIELD_RANGE(SkyboxComponent, starCells, Int32, 1.0f, 1024.0f)),
        MYE_JP("環境光に使う", MYE_FIELD(SkyboxComponent, lighting, Bool)),
    }, kComponentNoHash);

    RegisterComponent<FogComponent>("Fog", {
        MYE_JP("モード", MYE_FIELD(FogComponent, mode, Int32)),
        MYE_JP("色", MYE_FIELD(FogComponent, color, Color)),
        MYE_JP("濃度", MYE_FIELD_RANGE(FogComponent, density, Float, 0.0f, 1.0f)),
        MYE_JP("開始", MYE_FIELD(FogComponent, start, Float)),
        MYE_JP("終了", MYE_FIELD(FogComponent, end, Float)),
        // M43a: ハイトフォグ + 太陽インスキャッタ (末尾 append)
        MYE_JP("高度減衰", MYE_FIELD_RANGE(FogComponent, heightFalloff, Float, 0.0f, 4.0f)),
        MYE_JP("基準高度", MYE_FIELD(FogComponent, baseHeight, Float)),
        MYE_JP("インスキャッタ強度", MYE_FIELD_RANGE(FogComponent, inscatterIntensity, Float, 0.0f, 1.0f)),
        MYE_JP("インスキャッタ指数", MYE_FIELD_RANGE(FogComponent, inscatterPower, Float, 1.0f, 64.0f)),
    }, kComponentNoHash);

    // M29e: カメラ別ポストプロセス。描画専用なので **kComponentNoHash** (末尾にフィールドを
    // 足してもハッシュは変わらない)
    RegisterComponent<CameraPostFxComponent>("CameraPostFx", {
        MYE_JP("露出", MYE_FIELD_RANGE(CameraPostFxComponent, exposure, Float, 0.0f, 16.0f)),
        MYE_JP("トーンマップ", MYE_FIELD(CameraPostFxComponent, tonemapMode, Int32)),
        MYE_JP("ブルーム", MYE_FIELD(CameraPostFxComponent, bloomOn, Bool)),
        MYE_JP("ブルームしきい値", MYE_FIELD(CameraPostFxComponent, bloomThreshold, Float)),
        MYE_JP("ブルーム強度", MYE_FIELD(CameraPostFxComponent, bloomIntensity, Float)),
        MYE_JP("FXAA", MYE_FIELD(CameraPostFxComponent, fxaaOn, Bool)),
        // M32d: 色収差 / ビネット / カラーグレーディング (末尾 append)
        MYE_JP("色収差", MYE_FIELD_RANGE(CameraPostFxComponent, chromAberration, Float, 0.0f, 0.05f)),
        MYE_JP("ビネット強度", MYE_FIELD_RANGE(CameraPostFxComponent, vignetteIntensity, Float, 0.0f, 1.0f)),
        MYE_JP("ビネット半径", MYE_FIELD_RANGE(CameraPostFxComponent, vignetteRadius, Float, 0.0f, 1.0f)),
        MYE_JP("彩度", MYE_FIELD_RANGE(CameraPostFxComponent, saturation, Float, 0.0f, 4.0f)),
        MYE_JP("コントラスト", MYE_FIELD_RANGE(CameraPostFxComponent, contrast, Float, 0.0f, 4.0f)),
        MYE_JP("カラーフィルタ", MYE_FIELD(CameraPostFxComponent, colorFilter, Color)),
        // M40d: SSAO パラメータ (末尾 append)
        MYE_JP("SSAO 半径", MYE_FIELD_RANGE(CameraPostFxComponent, ssaoRadius, Float, 0.05f, 4.0f)),
        MYE_JP("SSAO 強度", MYE_FIELD_RANGE(CameraPostFxComponent, ssaoIntensity, Float, 0.0f, 4.0f)),
        // M43b: ゴッドレイ (末尾 append)
        MYE_JP("ゴッドレイ強度", MYE_FIELD_RANGE(CameraPostFxComponent, godrayIntensity, Float, 0.0f, 4.0f)),
        MYE_JP("ゴッドレイ減衰", MYE_FIELD_RANGE(CameraPostFxComponent, godrayDecay, Float, 0.5f, 0.999f)),
        // M44a: カラーグレーディング LUT (末尾 append)
        MYE_JP("LUT テクスチャ", MYE_FIELD(CameraPostFxComponent, lutTexture, AssetRef)),
        MYE_JP("LUT 強度", MYE_FIELD_RANGE(CameraPostFxComponent, lutIntensity, Float, 0.0f, 1.0f)),
        // M44b: 自動露出 (末尾 append)
        MYE_JP("自動露出", MYE_FIELD(CameraPostFxComponent, autoExposure, Bool)),
        MYE_JP("自動露出の追従速度", MYE_FIELD_RANGE(CameraPostFxComponent, aeSpeed, Float, 0.1f, 20.0f)),
        MYE_JP("自動露出の下限", MYE_FIELD_RANGE(CameraPostFxComponent, aeMin, Float, 0.01f, 1.0f)),
        MYE_JP("自動露出の上限", MYE_FIELD_RANGE(CameraPostFxComponent, aeMax, Float, 1.0f, 16.0f)),
        // M44c: 被写界深度 (末尾 append)
        MYE_JP("被写界深度: 合焦距離", MYE_FIELD_RANGE(CameraPostFxComponent, dofFocusDistance, Float, 0.1f, 500.0f)),
        MYE_JP("被写界深度: 合焦幅", MYE_FIELD_RANGE(CameraPostFxComponent, dofFocusRange, Float, 0.1f, 100.0f)),
        MYE_JP("被写界深度: 最大ボケ半径", MYE_FIELD_RANGE(CameraPostFxComponent, dofMaxRadius, Float, 0.0f, 32.0f)),
        // M44d: カメラモーションブラー (末尾 append)
        MYE_JP("モーションブラー強度", MYE_FIELD_RANGE(CameraPostFxComponent, motionBlurIntensity, Float, 0.0f, 1.0f)),
        MYE_JP("モーションブラー最大画素", MYE_FIELD_RANGE(CameraPostFxComponent, mbMaxPixels, Float, 1.0f, 64.0f)),
        // M55d: TAA (末尾 append)。Deferred のみ効く
        MYE_JP("TAA", MYE_FIELD(CameraPostFxComponent, taaOn, Bool)),
        MYE_JP("TAA 履歴の残し率", MYE_FIELD_RANGE(CameraPostFxComponent, taaFeedback, Float, 0.0f, 0.95f)),
        // M56d: SSR (末尾 append)。Deferred のみ効く
        MYE_JP("SSR", MYE_FIELD(CameraPostFxComponent, ssrOn, Bool)),
        MYE_JP("SSR 最大粗さ", MYE_FIELD_RANGE(CameraPostFxComponent, ssrMaxRoughness, Float, 0.0f, 1.0f)),
        MYE_JP("SSR 強度", MYE_FIELD_RANGE(CameraPostFxComponent, ssrIntensity, Float, 0.0f, 2.0f)),
        // M57c: フロクセル・ボリュメトリック (末尾 append)
        MYE_JP("ボリュメトリック霧", MYE_FIELD(CameraPostFxComponent, froxelOn, Bool)),
        MYE_JP("霧の密度", MYE_FIELD_RANGE(CameraPostFxComponent, froxelDensity, Float, 0.0f, 0.5f)),
        MYE_JP("霧の異方性", MYE_FIELD_RANGE(CameraPostFxComponent, froxelAnisotropy, Float, -0.9f, 0.9f)),
        // M78c: プロジェクトポスト／コンピュートスタック (末尾 append)
        MYE_JP("エフェクトスタック", MYE_FIELD(CameraPostFxComponent, fxStack, AssetRef)),
    }, kComponentNoHash);

    // M32e: 合成エフェクトのライフサイクル。DestroyEntity + 子エミッタ playing を駆動 = hash 対象。
    RegisterComponent<EffectComponent>("Effect", {
        MYE_JP("長さ (tick)", MYE_FIELD(EffectComponent, durationTicks, Int32)),
        MYE_JP("余韻 (tick)", MYE_FIELD(EffectComponent, lingerTicks, Int32)),
        MYE_JP("経過 (tick)", MYE_FIELD_FLAGS(EffectComponent, elapsedTicks, Int32, kFieldReadOnly)),
        MYE_JP("再生中", MYE_FIELD(EffectComponent, playing, Bool)),
        MYE_JP("ループ", MYE_FIELD(EffectComponent, looping, Bool)),
        MYE_JP("再生後に破棄", MYE_FIELD(EffectComponent, autoDestroy, Bool)),
    });

    // M45e: 3D オーディオ。**出力 sink であり決定論レーン外なので kComponentNoHash**
    // (WorldHasher.cpp が NoHash を丸ごとスキップする)。
    RegisterComponent<AudioListenerComponent>("AudioListener", {
        MYE_JP("有効", MYE_FIELD(AudioListenerComponent, enabled, Bool)),
    }, kComponentNoHash);

    RegisterComponent<AudioSourceComponent>("AudioSource", {
        MYE_JP("サウンド", MYE_FIELD(AudioSourceComponent, sound, AssetRef)),
        MYE_JP("起動時に再生", MYE_FIELD(AudioSourceComponent, playOnAwake, Bool)),
        MYE_JP("ループ", MYE_FIELD(AudioSourceComponent, loop, Int32)),
        MYE_JP("音量", MYE_FIELD_RANGE(AudioSourceComponent, volume, Float, 0.0f, 1.0f)),
        MYE_JP("ピッチ", MYE_FIELD_RANGE(AudioSourceComponent, pitch, Float, 0.25f, 4.0f)),
        MYE_JP("ミュート", MYE_FIELD(AudioSourceComponent, mute, Bool)),
        MYE_JP("優先度", MYE_FIELD(AudioSourceComponent, priority, Int32)),
        MYE_JP("バス", MYE_FIELD(AudioSourceComponent, bus, String64)),
        MYE_JP("減衰を上書き", MYE_FIELD(AudioSourceComponent, overrideAttenuation, Bool)),
        MYE_JP("spatial blend", MYE_FIELD_RANGE(AudioSourceComponent, spatialBlend, Float, 0.0f, 1.0f)),
        MYE_JP("最小距離", MYE_FIELD_RANGE(AudioSourceComponent, minDistance, Float, 0.01f, 1000.0f)),
        MYE_JP("最大距離", MYE_FIELD_RANGE(AudioSourceComponent, maxDistance, Float, 0.02f, 10000.0f)),
        MYE_JP("減衰カーブ", MYE_FIELD(AudioSourceComponent, rolloff, Int32)),
        MYE_JP("ドップラー", MYE_FIELD_RANGE(AudioSourceComponent, dopplerScale, Float, 0.0f, 5.0f)),
        MYE_JP("リバーブ送り", MYE_FIELD_RANGE(AudioSourceComponent, reverbSend, Float, 0.0f, 1.0f)),
    }, kComponentNoHash);

    // M48f: 部位 (ソケット)。**hash 対象** — M48g の PartFollowSystem が LocalTransform を
    // 駆動する = sim 状態の入力になるため
    RegisterComponent<PartComponent>("Part", {
        MYE_JP("タグ", MYE_FIELD(PartComponent, tag, UInt64)),
        MYE_JP("ジョイント", MYE_FIELD(PartComponent, joint, String64)),
        MYE_JP("骨の供給元", MYE_FIELD(PartComponent, source, EntityRef)),
    });

    // M49: 部位の範囲 (箱/球ボリューム)。**hash 対象** — Parts::RaycastParts の結果を
    // スクリプトが読んで挙動を変える = sim 状態の入力になるため (Part と同じ判断)
    RegisterComponent<PartBoundsComponent>("PartBounds", {
        MYE_JP("形状", MYE_FIELD(PartBoundsComponent, shape, Int32)),
        MYE_JP("中心", MYE_FIELD(PartBoundsComponent, center, Float3)),
        MYE_JP("ハーフサイズ", MYE_FIELD_TIP(PartBoundsComponent, halfExtents, Float3,
                                             "sphere uses x as radius")),
    });

    // M52g: 入力レーンの結び付け。**hash 対象** — レーンごとのアクション評価結果を
    // ワールドハッシュに載せること自体が目的 (Components.h の理由 1)。
    //
    // ★ミラー 5 本に kFieldNoSerialize を**付けてはいけない**: WorldHasher は
    //   NoSerialize フィールドをハッシュから除外する (WorldHasher.cpp) ので、
    //   付けた瞬間に「毎 tick 書いているのにハッシュに 1 ビットも出ない」= 被覆ゼロになる。
    //   代償としてシーン JSON に tick 限りの入力値が載るが、次の tick で上書きされる
    //   派生値なので実害は無い (ReadOnly で編集は塞いである)
    RegisterComponent<PlayerInputComponent>("PlayerInput", {
        // 範囲外の値は PlayerInputSystem 側で「未接続レーン」に落ちる (= 全ゼロ) ので、
        // Inspector に範囲を持たせない (Int32 のスライダ経路を新規に踏まない)
        MYE_JP("プレイヤー番号", MYE_FIELD(PlayerInputComponent, playerIndex, Int32)),
        MYE_JP("接続", MYE_FIELD_FLAGS(PlayerInputComponent, connected, Bool, kFieldReadOnly)),
        MYE_JP("軸 0-3", MYE_FIELD_FLAGS(PlayerInputComponent, axes, Float4, kFieldReadOnly)),
        MYE_JP("押下中ビット", MYE_FIELD_FLAGS(PlayerInputComponent, heldBits, UInt32, kFieldReadOnly)),
        MYE_JP("押した瞬間ビット", MYE_FIELD_FLAGS(PlayerInputComponent, pressedBits, UInt32, kFieldReadOnly)),
        MYE_JP("離した瞬間ビット", MYE_FIELD_FLAGS(PlayerInputComponent, releasedBits, UInt32, kFieldReadOnly)),
    });

    // M58b: 地形。**kComponentNoHash** — 地形は描画専用レーン。ハイトフィールドを
    // sim に入れる地形コリジョンは Collider (shape=4) 側が持つ
    RegisterComponent<TerrainComponent>("Terrain", {
        MYE_JP("地形アセット", MYE_FIELD_TIP(TerrainComponent, source, String64,
                                             "assets-relative .terrain.json path")),
        // 範囲は TerrainSystem::ClampChunkTiles と同じ 2..256。Inspector 側にも入れておくと
        // 「打った数字が黙って丸められて表示と食い違う」事故が起きない
        MYE_JP("チャンクのタイル数",
               MYE_FIELD_RANGE(TerrainComponent, chunkTiles, Int32, 2.0f, 256.0f)),
        // M58e: LOD (フィールド表の末尾 append)。既定 0 = 無効
        MYE_JP("LOD 切替距離",
               MYE_FIELD_TIP(TerrainComponent, lodDistance, Float,
                             "camera-space depth for LOD 1 (0 = LOD off)")),
        MYE_JP("スカート深さ",
               MYE_FIELD_TIP(TerrainComponent, skirtDepth, Float,
                             "0 = auto (measured LOD edge gap), <0 = no skirt")),
        // M96 sub-13: 跡の見た目 (末尾 append)。既定の強さ 0 = 跡を描かない
        MYE_JP("跡の色", MYE_FIELD_TIP(TerrainComponent, trailColor, Color,
                                       "color of the disturbance field trail channel (rgb)")),
        MYE_JP("跡の強さ", MYE_FIELD_RANGE(TerrainComponent, trailStrength, Float, 0.0f, 1.0f)),
        MYE_JP("跡の凹みの深さ", MYE_FIELD_TIP(TerrainComponent, trailBendDepth, Float,
                                               "visual dent depth in meters (normal only)")),
    }, kComponentNoHash);

    // M56a/M56b: デカール (投影ボックス)。**kComponentNoHash** — GBuffer の albedo と
    // 法線 / roughness を上描きするだけの描画レーンで、sim には 1 バイトも触らない。
    RegisterComponent<DecalComponent>("Decal", {
        // フィールド名に "tex" が入っていることが Inspector のピッカーが
        // TextureLibrary を引く条件 (InspectorWindow::DrawAssetRef の名前推定)
        MYE_JP("テクスチャ", MYE_FIELD(DecalComponent, texture, AssetRef)),
        MYE_JP("色と不透明度", MYE_FIELD_TIP(DecalComponent, color, Color,
                                             "alpha = decal opacity")),
        MYE_JP("UV スケール", MYE_FIELD_TIP(DecalComponent, uvScale, Float2,
                                            "atlas sub-rect (v1 sampler is LINEAR/CLAMP)")),
        MYE_JP("UV オフセット", MYE_FIELD(DecalComponent, uvOffset, Float2)),
        // 180 を超える値は cos が単調でなくなるので Inspector 側でも止める
        // (範囲外を渡されても DecalAngleFadeCos が丸めるが、表示と食い違わせない)
        MYE_JP("角度フェード", MYE_FIELD_RANGE(DecalComponent, angleFadeDeg, Float, 0.0f, 180.0f)),
        MYE_JP("描画順", MYE_FIELD(DecalComponent, sortOrder, Int32)),
        // ---- M56b (末尾 append)。**強度 0 = 恒等** = GBuffer は 1 ビットも動かない ----
        MYE_JP("法線マップ", MYE_FIELD_TIP(DecalComponent, normalTex, AssetRef,
                                           "tangent-space normal map (null = flat)")),
        MYE_JP("法線の強さ", MYE_FIELD_RANGE(DecalComponent, normalStrength, Float, 0.0f, 1.0f)),
        MYE_JP("粗さ", MYE_FIELD_RANGE(DecalComponent, roughness, Float, 0.0f, 1.0f)),
        MYE_JP("粗さの強さ",
               MYE_FIELD_RANGE(DecalComponent, roughnessStrength, Float, 0.0f, 1.0f)),
    }, kComponentNoHash);

    // M56f: ローカル反射プローブ。**kComponentNoHash** — 焼いた cubemap をスペキュラ
    // 環境項へ差し込むだけの描画レーンで、sim には 1 バイトも触らない。
    // 置いただけでは何も起きない (ベイクは常に明示指示) ので、既存シーンへ足しても
    // 絵は 1 ビットも変わらない
    RegisterComponent<ReflectionProbeComponent>("ReflectionProbe", {
        MYE_JP("影響範囲 (半径)",
               MYE_FIELD_TIP(ReflectionProbeComponent, extents, Float3,
                             "half extents of the axis-aligned influence / projection box")),
        MYE_JP("ブレンド距離",
               MYE_FIELD_RANGE(ReflectionProbeComponent, blendDistance, Float, 0.0f, 32.0f)),
        MYE_JP("強度", MYE_FIELD_RANGE(ReflectionProbeComponent, intensity, Float, 0.0f, 4.0f)),
        MYE_JP("ボックス投影",
               MYE_FIELD_TIP(ReflectionProbeComponent, boxProjection, Bool,
                             "off = infinitely distant cube (no parallax correction)")),
        MYE_JP("近クリップ",
               MYE_FIELD_RANGE(ReflectionProbeComponent, nearZ, Float, 0.001f, 10.0f)),
        MYE_JP("遠クリップ",
               MYE_FIELD_RANGE(ReflectionProbeComponent, farZ, Float, 1.0f, 5000.0f)),
    }, kComponentNoHash);

    // M59b: 物理環境。**hash 対象** — 重力ベクトル / 風 / 空気密度は velocity を決定論的に
    // 駆動する sim 入力そのもの。
    // 消費は「entity.index 最小の active な 1 個」(Skybox/Fog 規約) — 2 個以上置いても
    // 決定論は保たれるが 2 個目以降は黙って無視される
    RegisterComponent<PhysicsEnvironmentComponent>("PhysicsEnvironment", {
        MYE_JP("重力", MYE_FIELD_TIP(PhysicsEnvironmentComponent, gravity, Float3,
                                     "world-space gravity vector (m/s^2)")),
        MYE_JP("空気密度",
               MYE_FIELD_RANGE(PhysicsEnvironmentComponent, airDensity, Float, 0.0f, 100.0f)),
        MYE_JP("風", MYE_FIELD_TIP(PhysicsEnvironmentComponent, windVelocity, Float3,
                                   "uniform steady wind (m/s). Drag acts on v - wind")),
        MYE_JP("水面の高さ", MYE_FIELD(PhysicsEnvironmentComponent, waterPlaneY, Float)),
        MYE_JP("水の密度",
               MYE_FIELD_RANGE(PhysicsEnvironmentComponent, waterDensity, Float, 0.0f, 20000.0f)),
        // レンジとツールチップを両方付けたいので生 FieldDesc で書く (マクロは片方ずつ)。
        // 宣言順 (name/type/offset/…/minVal/maxVal/tooltip) を崩さないこと
        MYE_JP("サブステップ数",
               ::mye::FieldDesc{
                   .name = "substeps", .type = ::mye::FieldType::Int32,
                   .offset = static_cast<uint32_t>(offsetof(PhysicsEnvironmentComponent, substeps)),
                   .minVal = 1.0f, .maxVal = 16.0f,
                   .tooltip = "1 tick is split into this many integrate+solve steps. Higher = "
                              "stiffer springs and cleaner stacks, at a proportional cost" }),
        // M59h: スリープ閾値 (この env が居るシーンだけ眠る)
        MYE_JP("スリープ速度しきい値",
               MYE_FIELD_RANGE(PhysicsEnvironmentComponent, sleepLinearThreshold, Float, 0.0f,
                               10.0f)),
        MYE_JP("スリープ角速度しきい値",
               MYE_FIELD_RANGE(PhysicsEnvironmentComponent, sleepAngularThreshold, Float, 0.0f,
                               10.0f)),
        MYE_JP("スリープ遅延 (tick)",
               MYE_FIELD_TIP(PhysicsEnvironmentComponent, sleepDelayTicks, Int32,
                             "Ticks of continuous quiet before an island falls asleep. "
                             "0 or below disables sleeping entirely")),
    });

    // M59b: 等方空力。**hash 対象** — velocity / angularVelocity を駆動する。
    // **装着 = 新数式への opt-in** (係数 0 でのビット中立は
    // 約束しない = M59 決定台帳 1 の存在ゲート)
    RegisterComponent<AeroComponent>("Aero", {
        MYE_JP("抗力", MYE_FIELD(AeroComponent, enableDrag, Bool)),
        MYE_JP("角抗力", MYE_FIELD(AeroComponent, enableAngularDrag, Bool)),
        MYE_JP("マグヌス", MYE_FIELD(AeroComponent, enableMagnus, Bool)),
        MYE_JP("抗力係数 Cd", MYE_FIELD_TIP(AeroComponent, dragCoefficient, Float,
                                            "<= 0 uses the physics material's Cd (0.47 if none)")),
        MYE_JP("面積倍率", MYE_FIELD_RANGE(AeroComponent, areaScale, Float, 0.0f, 100.0f)),
        MYE_JP("角抗力係数",
               MYE_FIELD_RANGE(AeroComponent, angularDragCoefficient, Float, 0.0f, 100.0f)),
        MYE_JP("マグヌス係数",
               MYE_FIELD_RANGE(AeroComponent, magnusCoefficient, Float, 0.0f, 100.0f)),
        MYE_JP("面ベース空力", MYE_FIELD_TIP(AeroComponent, surfaceModel, Bool,
                                             "orientation-aware: produces lift and weathercock "
                                             "stability (needs the drag flag)")),
        MYE_JP("表面摩擦", MYE_FIELD_RANGE(AeroComponent, skinFriction, Float, 0.0f, 10.0f)),
    });

    // M59b2: 浮力。**hash 対象** — velocity / angularVelocity を駆動する。
    // 水面と水の密度は PhysicsEnvironment 側 (env 不在なら
    // 既定の水)。**v1 に復原モーメントは無い** (Components.h の制限コメント参照)
    RegisterComponent<BuoyancyComponent>("Buoyancy", {
        MYE_JP("排除体積倍率", MYE_FIELD_TIP(BuoyancyComponent, volumeScale, Float,
                                             "<= 0 disables buoyancy entirely")),
        MYE_JP("水中の抵抗", MYE_FIELD_RANGE(BuoyancyComponent, linearDrag, Float, 0.0f, 100.0f)),
        MYE_JP("水中の回転抵抗",
               MYE_FIELD_RANGE(BuoyancyComponent, angularDrag, Float, 0.0f, 100.0f)),
    });

    // M59d: 翼面。**hash 対象** — 親剛体の velocity / angularVelocity を駆動する。
    // 子エンティティに置いて質量中心からずらすのが本来の
    // 使い方 (Components.h の設計コメント参照)
    RegisterComponent<AeroSurfaceComponent>("AeroSurface", {
        MYE_JP("法線", MYE_FIELD_TIP(AeroSurfaceComponent, normal, Float3,
                                     "local normal; positive angle of attack lifts this way")),
        MYE_JP("翼面積", MYE_FIELD_RANGE(AeroSurfaceComponent, area, Float, 0.0f, 1000.0f)),
        MYE_JP("揚力傾斜", MYE_FIELD_TIP(AeroSurfaceComponent, liftSlope, Float,
                                         "dCL/d(sin alpha); 2*pi is thin-airfoil theory")),
        MYE_JP("失速角 (度)",
               MYE_FIELD_RANGE(AeroSurfaceComponent, stallAngleDeg, Float, 0.0f, 89.0f)),
        MYE_JP("有害抗力 CD0",
               MYE_FIELD_RANGE(AeroSurfaceComponent, dragCoefficient, Float, 0.0f, 10.0f)),
        MYE_JP("誘導抗力", MYE_FIELD_RANGE(AeroSurfaceComponent, inducedDrag, Float, 0.0f, 10.0f)),
        MYE_JP("失速時抗力",
               MYE_FIELD_RANGE(AeroSurfaceComponent, stalledDrag, Float, 0.0f, 10.0f)),
    });

    // M60a: 関節。**hash 対象** — broken が sim 状態で、拘束が velocity / angularVelocity /
    // LocalTransform を駆動する。type は「どの拘束行を立てるか」のプリセット
    // (Components.h の jointtype)
    RegisterComponent<JointComponent>("Joint", {
        MYE_JP("接続先", MYE_FIELD_TIP(JointComponent, connectedEntity, EntityRef,
                                       "empty pins this body to a fixed point in the world")),
        MYE_JP("種類", MYE_FIELD_TIP(JointComponent, type, Int32,
                                     "0=Ball 1=Hinge 2=Fixed 3=Slider 4=Cone")),
        MYE_JP("アンカー", MYE_FIELD_TIP(JointComponent, anchor, Float3,
                                         "attach point in this entity's local space")),
        MYE_JP("接続先アンカー",
               MYE_FIELD_TIP(JointComponent, connectedAnchor, Float3,
                             "attach point in the other entity's local space "
                             "(world space when no entity is connected)")),
        MYE_JP("軸", MYE_FIELD_TIP(JointComponent, axis, Float3,
                                   "local axis: hinge spin / slider glide / cone center")),
        MYE_JP("リミットを使う", MYE_FIELD_TIP(JointComponent, useLimit, Bool,
                                               "off leaves every limit row out (a cone becomes "
                                               "a plain ball joint)")),
        MYE_JP("リミット下限", MYE_FIELD_TIP(JointComponent, limitMin, Float,
                                             "hinge/cone twist: degrees, slider: metres. "
                                             "measured on the owner, from the rest rotation")),
        MYE_JP("リミット上限", MYE_FIELD_TIP(JointComponent, limitMax, Float,
                                             "an inverted range (max below min) is left free")),
        MYE_JP("スイング角 (度)",
               MYE_FIELD_RANGE(JointComponent, swingLimitDeg, Float, 0.0f, 179.0f)),
        MYE_JP("モータ目標速度",
               MYE_FIELD_TIP(JointComponent, motorTargetVelocity, Float,
                             "positive drives the owner along +axis. a limit always wins over "
                             "the motor")),
        MYE_JP("モータ最大力", MYE_FIELD_TIP(JointComponent, motorMaxForce, Float,
                                             "0 or below leaves the motor row out entirely")),
        MYE_JP("破断力", MYE_FIELD_TIP(JointComponent, breakForce, Float,
                                       "average reaction force over one tick, in newtons. "
                                       "0 or below never breaks")),
        MYE_JP("破断トルク", MYE_FIELD_TIP(JointComponent, breakTorque, Float,
                                           "reaction torque only - a motor never breaks the "
                                           "joint it drives. 0 or below never breaks")),
        MYE_JP("破断済み", MYE_FIELD_TIP(JointComponent, broken, Bool,
                                         "sim state: a broken joint stops constraining")),
        // M60b: 角度自由度の基準になる相対回転 (末尾 append)
        MYE_JP("基準の相対回転",
               MYE_FIELD_TIP(JointComponent, restRotation, Quat,
                             "relative rotation that counts as 'at rest'; identity means the "
                             "two local frames line up")),
        // M60j: 繋がったペアの接触を外す (末尾 append)
        MYE_JP("接続先と衝突しない",
               MYE_FIELD_TIP(JointComponent, disableCollision, Bool,
                             "drops just this one pair from the broad phase; neighbours two "
                             "links away still collide, and a broken joint collides again")),
    });

    // M60g1: ラグドール。**hash 対象** — active が「アニメが骨を駆動するか / 物理が駆動するか」
    // を切り替え、物理の収集分岐 (部位を kinematic として扱うか) がこれを読む。
    // SkinnedMesh 側に付く札で、骨の実体は Part を持つ直子エンティティ
    RegisterComponent<RagdollComponent>("Ragdoll", {
        MYE_JP("物理駆動", MYE_FIELD_TIP(RagdollComponent, active, Bool,
                                         "on hands the bones to the rigid bodies; off lets the "
                                         "animation drive them and holds the bodies kinematic")),
    });

    // M60h1: 車輪 (レイキャストサスペンション)。**hash 対象** — 親剛体の velocity /
    // angularVelocity を駆動し、出力 2 本もソルバが毎 tick 書く sim 状態。
    // 車体の**子**に置いて質量中心からずらすのが本来の
    // 使い方 (AeroSurface と同じ「子に置くとレバー腕が生まれる」設計)
    RegisterComponent<WheelComponent>("Wheel", {
        MYE_JP("サス静止長", MYE_FIELD_TIP(WheelComponent, restLength, Float,
                                           "unloaded distance from the mount point down to the "
                                           "wheel centre; the ray is this plus the radius")),
        MYE_JP("ばね定数", MYE_FIELD_TIP(WheelComponent, stiffness, Float,
                                         "N/m. the resting sag is mg/k - raise the substeps "
                                         "before raising this")),
        MYE_JP("ダンパ", MYE_FIELD_RANGE(WheelComponent, damping, Float, 0.0f, 1000000.0f)),
        MYE_JP("車輪半径", MYE_FIELD_RANGE(WheelComponent, radius, Float, 0.0f, 100.0f)),
        MYE_JP("最大圧縮", MYE_FIELD_TIP(WheelComponent, maxCompression, Float,
                                         "bottoming out, in metres. 0 or below leaves the "
                                         "travel unlimited")),
        MYE_JP("接地している",
               MYE_FIELD_FLAGS(WheelComponent, isGrounded, Bool, kFieldReadOnly)),
        MYE_JP("圧縮量", MYE_FIELD_FLAGS(WheelComponent, compression, Float, kFieldReadOnly)),
        // M60h2: タイヤ (末尾 append)。効くのは車体に Vehicle があるときだけ
        MYE_JP("ステア追従率", MYE_FIELD_TIP(WheelComponent, steerFactor, Float,
                                             "how much of the vehicle steer input this wheel "
                                             "follows: 1 for the front axle, 0 for the rear")),
        MYE_JP("駆動配分", MYE_FIELD_RANGE(WheelComponent, driveFactor, Float, -1.0f, 1.0f)),
        MYE_JP("制動配分", MYE_FIELD_RANGE(WheelComponent, brakeFactor, Float, 0.0f, 1.0f)),
        MYE_JP("コーナリングパワー",
               MYE_FIELD_TIP(WheelComponent, corneringStiffness, Float,
                             "lateral force per radian of slip, in N/rad, saturated at mu*N")),
        MYE_JP("タイヤ摩擦", MYE_FIELD_TIP(WheelComponent, friction, Float,
                                           "combined with the ground material as sqrt(a*b), "
                                           "same rule as a contact")),
        MYE_JP("転がり抵抗", MYE_FIELD_TIP(WheelComponent, rollingResistance, Float,
                                           "combined with the ground material as max(a, b)")),
        MYE_JP("切れ角 (rad)",
               MYE_FIELD_FLAGS(WheelComponent, steerAngle, Float, kFieldReadOnly)),
        MYE_JP("回転角 (rad)",
               MYE_FIELD_FLAGS(WheelComponent, rotationAngle, Float, kFieldReadOnly)),
    });

    // M60h2: 車両。**hash 対象** — steer / throttle / brake が sim 状態の運転入力で、
    // タイヤ力が velocity / angularVelocity を駆動する。
    // ★入力を ABI ではなくフィールドに置いたので **ABI 追加ゼロ** (スクリプトは既存の
    //   SetComponentField で書く)。同時に「この車体の車輪はタイヤ摩擦を持つ」の宣言も
    //   兼ねていて、Vehicle が無ければ車輪は M60h1 のサスだけ = ビット同一の経路を通る
    RegisterComponent<VehicleComponent>("Vehicle", {
        MYE_JP("ステア入力", MYE_FIELD_TIP(VehicleComponent, steer, Float,
                                           "-1..1, positive steers right. sim state: scripts "
                                           "write it with SetComponentField")),
        MYE_JP("スロットル", MYE_FIELD_TIP(VehicleComponent, throttle, Float,
                                           "-1..1, negative drives in reverse")),
        MYE_JP("ブレーキ", MYE_FIELD_RANGE(VehicleComponent, brake, Float, 0.0f, 1.0f)),
        MYE_JP("最大切れ角 (度)",
               MYE_FIELD_RANGE(VehicleComponent, maxSteerAngleDeg, Float, 0.0f, 89.0f)),
        MYE_JP("駆動力", MYE_FIELD_TIP(VehicleComponent, motorForce, Float,
                                       "newtons per driven wheel at full throttle")),
        MYE_JP("制動力", MYE_FIELD_TIP(VehicleComponent, brakeForce, Float,
                                       "newtons per braked wheel at full brake")),
    });

    // M60'c: ロープ (XPBD 変形体第 1 号)。状態は XpbdBackend の池 (ECS 外 sim 状態) に
    // 住み、ここはオーサリングのみ。フィールドは **hash 対象**。池の組み直し条件は「粒子数 (segmentCount+1) の不一致」だけ —
    // snapshot 復元後の Sync が池を壊さないための規約 (XpbdBackend::Sync 参照)
    RegisterComponent<RopeComponent>("Rope", {
        MYE_JP("分割数", MYE_FIELD_RANGE(RopeComponent, segmentCount, Int32, 1.0f, 256.0f)),
        MYE_JP("全長", MYE_FIELD_TIP(RopeComponent, length, Float,
                                     "metres, split evenly into rest lengths at build time; "
                                     "editing it later takes effect on the next rebuild")),
        MYE_JP("半径", MYE_FIELD_RANGE(RopeComponent, radius, Float, 0.001f, 10.0f)),
        MYE_JP("質量", MYE_FIELD_TIP(RopeComponent, mass, Float,
                                     "total mass in kg, spread evenly over the particles at "
                                     "build time")),
        MYE_JP("コンプライアンス",
               MYE_FIELD_TIP(RopeComponent, compliance, Float,
                             "1/stiffness in m/N, read live every tick; 0 keeps the rope "
                             "inextensible")),
        MYE_JP("減衰", MYE_FIELD_RANGE(RopeComponent, damping, Float, 0.0f, 1.0f)),
        MYE_JP("始端をピン", MYE_FIELD_TIP(RopeComponent, attachStart, Bool,
                                           "pins the first particle to this entity and follows "
                                           "it every tick. baked at build time")),
        MYE_JP("終端をピン", MYE_FIELD_TIP(RopeComponent, attachEnd, Bool,
                                           "pins the last particle at its build-time world "
                                           "position. baked at build time")),
        MYE_JP("終端の接続先",
               MYE_FIELD_TIP(RopeComponent, connectedEntity, EntityRef,
                             "attaches the far end to this rigid body both ways (the rope "
                             "carries the body, the body loads the rope). anchored where the "
                             "rope end sits when first resolved; clearing it drops the body")),
    });

    // ---- M65a: 音響伝播 (TypeId 45〜49、末尾 append) ----
    // ★M60' の Cloth / SoftBody は未登録 (番号の見込みは RectTransform の登録コメント)。
    //   登録順 = TypeId なので飛ばし登録はできない — M60' 再開時はその時点の末尾へ append する。

    // 音のボクセル場を張る箱。**この 1 個の有無が音響システム全体の存在ゲート**。
    // hash 対象 — グリッドの形は波の到達セルを決める sim 入力そのもの
    RegisterComponent<AcousticVolumeComponent>("AcousticVolume", {
        MYE_JP("セル数 X", MYE_FIELD_RANGE(AcousticVolumeComponent, dimX, Int32, 1.0f, 256.0f)),
        MYE_JP("セル数 Y", MYE_FIELD_RANGE(AcousticVolumeComponent, dimY, Int32, 1.0f, 256.0f)),
        MYE_JP("セル数 Z", MYE_FIELD_RANGE(AcousticVolumeComponent, dimZ, Int32, 1.0f, 256.0f)),
        MYE_JP("セルサイズ",
               MYE_FIELD_TIP(AcousticVolumeComponent, cellSize, Float,
                             "metres per cell; the box extent is dim * cellSize, derived - "
                             "never authored directly")),
        MYE_JP("航法グリッド比",
               MYE_FIELD_RANGE(AcousticVolumeComponent, navCellRatio, Int32, 1.0f, 8.0f)),
        MYE_JP("遮蔽レイヤー",
               MYE_FIELD_TIP(AcousticVolumeComponent, blockLayerMask, UInt32,
                             "only colliders on these layers block sound")),
        MYE_JP("有効", MYE_FIELD(AcousticVolumeComponent, enabled, Bool)),
        MYE_JP("残光の減衰率",
               MYE_FIELD_TIP(AcousticVolumeComponent, glowKeepPerTick, Float,
                             "per-tick keep factor for the afterglow; 0 or out of (0,1) = "
                             "engine default 0.995. closer to 1 = longer afterglow, but the "
                             "uint8 storage caps the tail at ~4.25s regardless")),
        MYE_JP("残光の明るさ",
               MYE_FIELD_RANGE(AcousticVolumeComponent, glowIntensity, Float, 0.0f, 4.0f)),
        MYE_JP("残光に面の色",
               MYE_FIELD_RANGE(AcousticVolumeComponent, glowAlbedoMix, Float, 0.0f, 1.0f)),
        MYE_JP("残光を減らす間隔",
               MYE_FIELD_TIP(AcousticVolumeComponent, glowDecayEveryTicks, Int32,
                             "decay the afterglow only once every N ticks; 0 or 1 = every tick. "
                             "N stretches the afterglow (and its ~4.25s uint8 cap) by N. "
                             "clamped to 16")),
    });

    // 音を出す口。pending* を書くと次の音響フェーズで波が 1 本生まれる。
    // travelAccum / cooldown は **sim 状態** (エンジンが書く) なので hash 対象のまま置く
    RegisterComponent<AcousticEmitterComponent>("AcousticEmitter", {
        MYE_JP("発音の大きさ",
               MYE_FIELD_TIP(AcousticEmitterComponent, pendingLoudness, Float,
                             "write a positive value to fire one wave; the engine clears it "
                             "on the tick it is consumed")),
        MYE_JP("発音の到達距離", MYE_FIELD(AcousticEmitterComponent, pendingRadiusM, Float)),
        MYE_JP("音色", MYE_FIELD_RANGE(AcousticEmitterComponent, pendingTone, Int32, 0.0f, 3.0f)),
        MYE_JP("リング分周",
               MYE_FIELD_TIP(AcousticEmitterComponent, ticksPerRing, Int32,
                             "ticks per wavefront ring; speed = cellSize * 60 / this")),
        MYE_JP("足音を自動生成", MYE_FIELD(AcousticEmitterComponent, autoFootstep, Bool)),
        MYE_JP("歩幅", MYE_FIELD(AcousticEmitterComponent, stepDistanceM, Float)),
        MYE_JP("歩幅の累積", MYE_FIELD_FLAGS(AcousticEmitterComponent, travelAccum, Float,
                                             kFieldReadOnly)),
        MYE_JP("発音間隔", MYE_FIELD(AcousticEmitterComponent, cooldownTicks, Int32)),
        MYE_JP("発音待ち", MYE_FIELD_FLAGS(AcousticEmitterComponent, cooldown, Int32,
                                           kFieldReadOnly)),
        MYE_JP("足音の振幅係数",
               MYE_FIELD_TIP(AcousticEmitterComponent, footstepGain, Float,
                             "scales the auto-footstep amplitude and reach; 0 or less = 1.0. "
                             "lets run steps be louder and carry farther than crouch steps, "
                             "independent of the floor material")),
    });

    // 音を聞く耳。★ミラーに kFieldNoSerialize を付けないこと — 付けるとハッシュ対象から
    // 外れて「波がいつ・どこから届いたか」の被覆が丸ごと消える (PlayerInput と同じ罠)
    RegisterComponent<AcousticListenerComponent>("AcousticListener", {
        MYE_JP("聴取しきい値", MYE_FIELD(AcousticListenerComponent, threshold, Float)),
        MYE_JP("最終聴取 tick", MYE_FIELD_FLAGS(AcousticListenerComponent, lastHeardTick, UInt64,
                                                kFieldReadOnly)),
        MYE_JP("最終聴取位置", MYE_FIELD_FLAGS(AcousticListenerComponent, lastHeardPos, Float3,
                                               kFieldReadOnly)),
        MYE_JP("最終聴取の大きさ", MYE_FIELD_FLAGS(AcousticListenerComponent, lastLoudness, Float,
                                                   kFieldReadOnly)),
        MYE_JP("最終音源", MYE_FIELD_FLAGS(AcousticListenerComponent, lastSourceEntity, EntityRef,
                                           kFieldReadOnly)),
        MYE_JP("最終音色", MYE_FIELD_FLAGS(AcousticListenerComponent, lastTone, Int32,
                                           kFieldReadOnly)),
        MYE_JP("敵の音を聞く",
               MYE_FIELD_TIP(AcousticListenerComponent, hearAgents, Bool,
                             "off = waves emitted by an entity with AgentBrain are never delivered "
                             "(enemies stop reacting to each other's voices)")),
        MYE_JP("無視する音源",
               MYE_FIELD_TIP(AcousticListenerComponent, ignoreSource, EntityRef,
                             "waves emitted by this entity are never delivered "
                             "(a sound source this listener has got used to)")),
    });

    // 光に寄る目。光源は既存の LightComponent をそのまま読む (新しい光の概念を作らない)
    RegisterComponent<LightSeekerComponent>("LightSeeker", {
        MYE_JP("感知半径", MYE_FIELD(LightSeekerComponent, attractRadius, Float)),
        MYE_JP("最小強度",
               MYE_FIELD_TIP(LightSeekerComponent, minIntensity, Float,
                             "lights dimmer than this are invisible - this is what lets a "
                             "light being placed be seen before it finishes growing")),
        MYE_JP("最寄りの光", MYE_FIELD_FLAGS(LightSeekerComponent, nearestLight, EntityRef,
                                             kFieldReadOnly)),
        MYE_JP("最寄りの光の位置", MYE_FIELD_FLAGS(LightSeekerComponent, nearestPos, Float3,
                                                   kFieldReadOnly)),
        MYE_JP("最寄りの光の強さ", MYE_FIELD_FLAGS(LightSeekerComponent, nearestStrength, Float,
                                                   kFieldReadOnly)),
    });

    // 敵の共通思考。**性格づけはこのフィールド値だけ** — 遷移表は 5 状態固定でコードに持つ
    RegisterComponent<AgentBrainComponent>("AgentBrain", {
        MYE_JP("状態", MYE_FIELD_TIP(AgentBrainComponent, state, Int32,
                                     "0=patrol 1=alert 2=search 3=chase 4=return")),
        MYE_JP("状態経過 tick", MYE_FIELD_FLAGS(AgentBrainComponent, stateTicks, Int32,
                                                kFieldReadOnly)),
        MYE_JP("帰還先", MYE_FIELD(AgentBrainComponent, home, Float3)),
        MYE_JP("目標", MYE_FIELD_FLAGS(AgentBrainComponent, target, Float3, kFieldReadOnly)),
        MYE_JP("警戒時間", MYE_FIELD_TIP(AgentBrainComponent, alertTicks, Int32,
                                         "ticks spent frozen and silent after hearing "
                                         "something - this is the tell the player reads")),
        MYE_JP("探索時間", MYE_FIELD(AgentBrainComponent, searchTicks, Int32)),
        MYE_JP("追跡を諦める時間", MYE_FIELD(AgentBrainComponent, loseTicks, Int32)),
        MYE_JP("記憶時間", MYE_FIELD(AgentBrainComponent, memoryTicks, Int32)),
        MYE_JP("歩行速度", MYE_FIELD(AgentBrainComponent, walkSpeed, Float)),
        MYE_JP("走行速度", MYE_FIELD(AgentBrainComponent, runSpeed, Float)),
        MYE_JP("自発音の間隔", MYE_FIELD(AgentBrainComponent, emitEveryTicks, Int32)),
        MYE_JP("自発音の大きさ", MYE_FIELD(AgentBrainComponent, emitLoudness, Float)),
        MYE_JP("自発音の位相", MYE_FIELD_FLAGS(AgentBrainComponent, emitPhase, Int32,
                                               kFieldReadOnly)),
    });

    // ---- M68a: 音響 × オーディオの調整卓 (TypeId 50、末尾 append) ----
    // ★**kComponentNoHash** — 出力レーンしか触らないので、WorldHasher が丸ごとスキップする
    //   (AudioListener / AudioSource と同じ根拠)。
    // ★実行中に Inspector で全部触れることが設計の一部。調整値は耳でしか決まらないので、
    //   「触っても replay が割れない」ことがそのまま作業速度になる。
    RegisterComponent<AcousticAudioComponent>("AcousticAudio", {
        MYE_JP("有効", MYE_FIELD(AcousticAudioComponent, enabled, Bool)),
        MYE_JP("場の半径",
               MYE_FIELD_RANGE(AcousticAudioComponent, probeMaxRing, Int32, 1.0f, 256.0f)),
        MYE_JP("回折飽和長",
               MYE_FIELD_RANGE(AcousticAudioComponent, bendFullM, Float, 0.5f, 64.0f)),
        MYE_JP("LPF 下限",
               MYE_FIELD_RANGE(AcousticAudioComponent, lpfFloor, Float, 0.0f, 1.0f)),
        MYE_JP("密閉時の音量",
               MYE_FIELD_RANGE(AcousticAudioComponent, occludedGain, Float, 0.0f, 1.0f)),
        MYE_JP("密閉 LPF",
               MYE_FIELD_RANGE(AcousticAudioComponent, occludedLpf, Float, 0.0f, 1.0f)),
        MYE_JP("整形の半減期",
               MYE_FIELD_RANGE(AcousticAudioComponent, smoothTicks, Int32, 0.0f, 120.0f)),
        MYE_JP("開放度の半径",
               MYE_FIELD_RANGE(AcousticAudioComponent, roomProbeM, Float, 1.0f, 32.0f)),
        MYE_JP("開放度の下端",
               MYE_FIELD_RANGE(AcousticAudioComponent, openSmall, Float, 0.0f, 1.0f)),
        MYE_JP("開放度の上端",
               MYE_FIELD_RANGE(AcousticAudioComponent, openLarge, Float, 0.0f, 1.0f)),
        MYE_JP("残響の半減期",
               MYE_FIELD_RANGE(AcousticAudioComponent, roomSmoothTicks, Int32, 0.0f, 300.0f)),
        MYE_JP("狭い側の響き",
               MYE_FIELD_RANGE(AcousticAudioComponent, reverbSmall, Int32, 0.0f, 10.0f)),
        MYE_JP("広い側の響き",
               MYE_FIELD_RANGE(AcousticAudioComponent, reverbLarge, Int32, 0.0f, 10.0f)),
        MYE_JP("回り込み送り",
               MYE_FIELD_RANGE(AcousticAudioComponent, detourWet, Float, 0.0f, 1.0f)),
        MYE_JP("波の音量係数",
               MYE_FIELD_RANGE(AcousticAudioComponent, waveVolume, Float, 0.0f, 4.0f)),
        MYE_JP("波の最小音量",
               MYE_FIELD_RANGE(AcousticAudioComponent, minWaveVolume, Float, 0.0f, 1.0f)),
        MYE_JP("音量カーブ",
               MYE_FIELD_RANGE(AcousticAudioComponent, waveVolumeExp, Float, 0.25f, 4.0f)),
        MYE_JP("波の残響送り",
               MYE_FIELD_RANGE(AcousticAudioComponent, waveReverbSend, Float, 0.0f, 1.0f)),
        MYE_JP("減衰カーブ",
               MYE_FIELD_RANGE(AcousticAudioComponent, waveRolloff, Int32, 0.0f, 2.0f)),
        MYE_JP("音色 0 の音", MYE_FIELD(AcousticAudioComponent, toneSound0, String64)),
        MYE_JP("音色 1 の音", MYE_FIELD(AcousticAudioComponent, toneSound1, String64)),
        MYE_JP("音色 2 の音", MYE_FIELD(AcousticAudioComponent, toneSound2, String64)),
        MYE_JP("音色 3 の音", MYE_FIELD(AcousticAudioComponent, toneSound3, String64)),
    }, kComponentNoHash);

    // ImpactSynth: 発音元ごとの波の音 (=51)。音レーン専用なので NoHash。
    // 付けなければ床材 → tone マップに従う = 既存シーンの音は 1 音も変わらない
    RegisterComponent<WaveSoundComponent>("WaveSound", {
        MYE_JP("波の音",
               MYE_FIELD_TIP(WaveSoundComponent, sound, String64,
                             "sound key (.sound.json / .impact.json name) played when this entity's "
                             "wave is born; empty = silent. Without this component the floor "
                             "material's acousticSound, then AcousticAudio's tone map, decide")),
    }, kComponentNoHash);

    // M75a: RectTransform (=52)。UI 要素の配置 (UIElement から分離)。描画専用の NoHash +
    // UI 専用判定に載せる UiAux。旧シーンの UIElement.anchor/x/y/w/h/space はロード時に
    // ここへ変換される (SceneSerializer)。**M60′ の Cloth/SoftBody は 63/64 の見込み** (62 = Tag)
    // (M75 の UI コンポーネント群 52〜61 が先に埋める)
    RegisterComponent<RectTransformComponent>("RectTransform", {
        MYE_JP("アンカー (min)", MYE_FIELD_TIP(RectTransformComponent, anchorMin, Float2,
                                              "parent-relative 0..1, (0,0) = top-left")),
        MYE_JP("アンカー (max)", MYE_FIELD_TIP(RectTransformComponent, anchorMax, Float2,
                                              "equal to anchorMin = fixed size, apart = stretch")),
        MYE_JP("ピボット", MYE_FIELD_TIP(RectTransformComponent, pivot, Float2,
                                         "own-rect 0..1, centre of rotation/scale")),
        MYE_JP("位置", MYE_FIELD_TIP(RectTransformComponent, anchoredPosition, Float2,
                                     "offset from the anchor point to the pivot")),
        MYE_JP("サイズ", MYE_FIELD_TIP(RectTransformComponent, sizeDelta, Float2,
                                       "size delta against the anchor rect (= size when anchors match)")),
        MYE_JP("回転 (度)", MYE_FIELD_TIP(RectTransformComponent, rotation, Float,
                                          "Z rotation in degrees, positive = clockwise")),
        MYE_JP("スケール", MYE_FIELD(RectTransformComponent, scale, Float2)),
        MYE_JP("基準", MYE_FIELD_TIP(RectTransformComponent, basis, Int32,
                                     "0 = nearest UI ancestor (canvas if none) 1 = canvas")),
    }, kComponentNoHash | kComponentUiAux);

    // M75c: UICanvas (RectTransform の直後)。Canvas + Canvas Scaler。描画専用の NoHash +
    // UI 専用判定に載せる UiAux (忘れると Canvas を持つ要素がワールド追従に落ちて消える)
    RegisterComponent<UICanvasComponent>("UICanvas", {
        MYE_JP("基準幅", MYE_FIELD_TIP(UICanvasComponent, referenceW, Int32,
                                       "reference width; <= 0 = project_settings ui.referenceW")),
        MYE_JP("基準高さ", MYE_FIELD_TIP(UICanvasComponent, referenceH, Int32,
                                         "reference height; <= 0 = project_settings ui.referenceH")),
        MYE_JP("スケールモード", MYE_FIELD_TIP(UICanvasComponent, scaleMode, Int32,
                                               "0 = Expand 1 = Shrink 2 = Match width or height")),
        MYE_JP("幅/高さの比重", MYE_FIELD_RANGE(UICanvasComponent, match, Float, 0.0f, 1.0f)),
        MYE_JP("描画順", MYE_FIELD_TIP(UICanvasComponent, sortOrder, Int32,
                                       "first draw/hit key; larger = in front (default canvas = 0)")),
    }, kComponentNoHash | kComponentUiAux);

    // M75e: 自動レイアウト 3 種 (UICanvas の直後、この順)。どれも描画専用の NoHash + UiAux。
    // 子の RectTransform へは書き込まず、uilayout::Resolve が解くときに読む (UILayoutGroup.h)
    RegisterComponent<UILayoutGroupComponent>("UILayoutGroup", {
        MYE_JP("種類", MYE_FIELD_TIP(UILayoutGroupComponent, kind, Int32,
                                     "0 = horizontal 1 = vertical 2 = grid")),
        MYE_JP("余白", MYE_FIELD_TIP(UILayoutGroupComponent, padding, Float4,
                                     "inner padding (left, top, right, bottom)")),
        MYE_JP("間隔", MYE_FIELD_TIP(UILayoutGroupComponent, spacing, Float2,
                                     "gap between children; horizontal uses x, vertical y, grid both")),
        MYE_JP("子の整列", MYE_FIELD_TIP(UILayoutGroupComponent, childAlignment, Int32,
                                         "9-grid 0..8 (0 = upper left)")),
        MYE_JP("子の幅を制御", MYE_FIELD_TIP(UILayoutGroupComponent, controlChildWidth, Bool,
                                             "horizontal/vertical: the group sets child widths")),
        MYE_JP("子の高さを制御", MYE_FIELD_TIP(UILayoutGroupComponent, controlChildHeight, Bool,
                                               "horizontal/vertical: the group sets child heights")),
        MYE_JP("幅を広げる", MYE_FIELD_TIP(UILayoutGroupComponent, forceExpandWidth, Bool,
                                           "horizontal/vertical: hand spare width to every child")),
        MYE_JP("高さを広げる", MYE_FIELD_TIP(UILayoutGroupComponent, forceExpandHeight, Bool,
                                             "horizontal/vertical: hand spare height to every child")),
        MYE_JP("逆順に並べる", MYE_FIELD_TIP(UILayoutGroupComponent, reverseArrangement, Bool,
                                             "horizontal/vertical: last sibling first")),
        MYE_JP("セルの大きさ", MYE_FIELD_TIP(UILayoutGroupComponent, cellSize, Float2,
                                             "grid: every child's size")),
        MYE_JP("開始の角", MYE_FIELD_TIP(UILayoutGroupComponent, startCorner, Int32,
                                         "grid: 0 = upper left 1 = upper right 2 = lower left 3 = lower right")),
        MYE_JP("埋める向き", MYE_FIELD_TIP(UILayoutGroupComponent, startAxis, Int32,
                                           "grid: 0 = fill rows first 1 = fill columns first")),
        MYE_JP("制約", MYE_FIELD_TIP(UILayoutGroupComponent, constraint, Int32,
                                     "grid: 0 = flexible 1 = fixed column count 2 = fixed row count")),
        MYE_JP("列数/行数", MYE_FIELD_TIP(UILayoutGroupComponent, constraintCount, Int32,
                                          "grid: the fixed column/row count (minimum 1)")),
    }, kComponentNoHash | kComponentUiAux);

    RegisterComponent<UILayoutElementComponent>("UILayoutElement", {
        MYE_JP("レイアウトを無視", MYE_FIELD_TIP(UILayoutElementComponent, ignoreLayout, Bool,
                                                 "not arranged by the parent layout group")),
        MYE_JP("最小の幅", MYE_FIELD_TIP(UILayoutElementComponent, minWidth, Float, "negative = unset")),
        MYE_JP("最小の高さ", MYE_FIELD_TIP(UILayoutElementComponent, minHeight, Float, "negative = unset")),
        MYE_JP("推奨の幅", MYE_FIELD_TIP(UILayoutElementComponent, preferredWidth, Float, "negative = unset")),
        MYE_JP("推奨の高さ", MYE_FIELD_TIP(UILayoutElementComponent, preferredHeight, Float, "negative = unset")),
        MYE_JP("伸縮の幅", MYE_FIELD_TIP(UILayoutElementComponent, flexibleWidth, Float,
                                         "share of the spare width; negative = unset")),
        MYE_JP("伸縮の高さ", MYE_FIELD_TIP(UILayoutElementComponent, flexibleHeight, Float,
                                           "share of the spare height; negative = unset")),
        MYE_JP("優先度", MYE_FIELD_TIP(UILayoutElementComponent, layoutPriority, Int32,
                                       "higher wins over text/group sizes (priority 0)")),
    }, kComponentNoHash | kComponentUiAux);

    RegisterComponent<UIContentSizeFitterComponent>("UIContentSizeFitter", {
        MYE_JP("横の合わせ方", MYE_FIELD_TIP(UIContentSizeFitterComponent, horizontalFit, Int32,
                                             "0 = unconstrained 1 = min size 2 = preferred size")),
        MYE_JP("縦の合わせ方", MYE_FIELD_TIP(UIContentSizeFitterComponent, verticalFit, Int32,
                                             "0 = unconstrained 1 = min size 2 = preferred size")),
    }, kComponentNoHash | kComponentUiAux);

    // M75f: ウィジェット 4 種 (UIContentSizeFitter の直後、この順)。
    // Selectable と ToggleGroup は描画 / ヒット / ナビの入力 = NoHash + UiAux。
    // Toggle と Slider は **sim が値を書く状態なのでハッシュ対象** (UiAux だけ) — ここを NoHash にすると
    // ウィジェットの配線が壊れても replay_verify が緑のままになる
    RegisterComponent<UISelectableComponent>("UISelectable", {
        MYE_JP("操作可能", MYE_FIELD_TIP(UISelectableComponent, interactable, Bool,
                                         "0 = swallows the pointer but never presses, clicks or takes focus")),
        MYE_JP("遷移", MYE_FIELD_TIP(UISelectableComponent, transition, Int32,
                                     "0 = none 1 = color tint 2 = sprite swap")),
        MYE_JP("通常の色", MYE_FIELD(UISelectableComponent, normalColor, Color)),
        MYE_JP("ハイライトの色", MYE_FIELD(UISelectableComponent, highlightedColor, Color)),
        MYE_JP("押下の色", MYE_FIELD(UISelectableComponent, pressedColor, Color)),
        MYE_JP("選択中の色", MYE_FIELD(UISelectableComponent, selectedColor, Color)),
        MYE_JP("無効の色", MYE_FIELD(UISelectableComponent, disabledColor, Color)),
        MYE_JP("色の倍率", MYE_FIELD_RANGE(UISelectableComponent, colorMultiplier, Float, 1.0f, 5.0f)),
        MYE_JP("ハイライトの画像", MYE_FIELD(UISelectableComponent, highlightedSprite, AssetRef)),
        MYE_JP("押下の画像", MYE_FIELD(UISelectableComponent, pressedSprite, AssetRef)),
        MYE_JP("選択中の画像", MYE_FIELD(UISelectableComponent, selectedSprite, AssetRef)),
        MYE_JP("無効の画像", MYE_FIELD(UISelectableComponent, disabledSprite, AssetRef)),
        MYE_JP("ナビゲーション", MYE_FIELD_TIP(UISelectableComponent, navigationMode, Int32,
                                               "0 = none 1 = horizontal 2 = vertical 3 = automatic 4 = explicit")),
        MYE_JP("上の選択先", MYE_FIELD_TIP(UISelectableComponent, selectOnUp, EntityRef, "explicit navigation only")),
        MYE_JP("下の選択先", MYE_FIELD_TIP(UISelectableComponent, selectOnDown, EntityRef, "explicit navigation only")),
        MYE_JP("左の選択先", MYE_FIELD_TIP(UISelectableComponent, selectOnLeft, EntityRef, "explicit navigation only")),
        MYE_JP("右の選択先", MYE_FIELD_TIP(UISelectableComponent, selectOnRight, EntityRef, "explicit navigation only")),
        MYE_JP("対象のグラフィック", MYE_FIELD_TIP(UISelectableComponent, targetGraphic, EntityRef,
                                                   "UIElement to tint / swap; empty = this entity's own")),
    }, kComponentNoHash | kComponentUiAux);

    RegisterComponent<UIToggleComponent>("UIToggle", {
        MYE_JP("オン", MYE_FIELD(UIToggleComponent, isOn, Bool)),
        MYE_JP("グラフィック", MYE_FIELD_TIP(UIToggleComponent, graphic, EntityRef,
                                             "drawn only while on (the check mark)")),
        MYE_JP("グループ", MYE_FIELD_TIP(UIToggleComponent, group, EntityRef,
                                         "entity with a UIToggleGroup; empty = standalone")),
    }, kComponentUiAux);

    RegisterComponent<UISliderComponent>("UISlider", {
        MYE_JP("塗りの矩形", MYE_FIELD_TIP(UISliderComponent, fillRect, EntityRef,
                                           "anchors are driven from the value inside its parent")),
        MYE_JP("つまみの矩形", MYE_FIELD_TIP(UISliderComponent, handleRect, EntityRef,
                                             "anchors are driven from the value inside its parent")),
        MYE_JP("向き", MYE_FIELD_TIP(UISliderComponent, direction, Int32,
                                     "0 = left to right 1 = right to left 2 = bottom to top 3 = top to bottom")),
        MYE_JP("最小値", MYE_FIELD(UISliderComponent, minValue, Float)),
        MYE_JP("最大値", MYE_FIELD(UISliderComponent, maxValue, Float)),
        MYE_JP("整数のみ", MYE_FIELD(UISliderComponent, wholeNumbers, Bool)),
        MYE_JP("値", MYE_FIELD(UISliderComponent, value, Float)),
        MYE_JP("掴んだ位置", MYE_FIELD_FLAGS(UISliderComponent, dragOffset, Float2, kFieldHidden)),
    }, kComponentUiAux);

    RegisterComponent<UIToggleGroupComponent>("UIToggleGroup", {
        MYE_JP("すべてオフを許可", MYE_FIELD_TIP(UIToggleGroupComponent, allowSwitchOff, Bool,
                                                 "clicking the only toggle that is on may turn it off")),
    }, kComponentNoHash | kComponentUiAux);

    // M76f: Deep-Modal 衝突音 (TypeId=61、**末尾 append**)。ModalSound を持つ物だけ接触音が
    // モーダル合成に差し替わる (無ければ従来の WaveSound / 床材 / tone のまま)。
    // kComponentNoHash — sim 状態はゼロ (WaveSoundComponent と同じ音レーン)
    RegisterComponent<ModalSoundComponent>("ModalSound", {
        MYE_JP("メッシュ", MYE_FIELD_TIP(ModalSoundComponent, mesh, AssetRef,
                                         "empty = this entity's MeshRenderer.mesh")),
        MYE_JP("音量", MYE_FIELD(ModalSoundComponent, gain, Float)),
        MYE_JP("マスク閾値", MYE_FIELD_TIP(ModalSoundComponent, maskThreshold, Float,
                                           "<= 0 uses the .dmnet header default")),
        MYE_JP("クールダウン (tick)", MYE_FIELD(ModalSoundComponent, cooldownTicks, Int32)),
        MYE_JP("サイズ倍率", MYE_FIELD(ModalSoundComponent, sizeScale, Float)),
        MYE_JP("最大距離", MYE_FIELD(ModalSoundComponent, maxDistance, Float)),
        MYE_JP("波の耳出しを消す", MYE_FIELD_TIP(ModalSoundComponent, muteWave, Bool,
                                                 "non-zero: mute the WaveSound playback once baked")),
    }, kComponentNoHash);

    // 汎用タグ (TypeId=62、**末尾 append**)。M60′ の Cloth/SoftBody の見込みはこれで 63/64 へ下がる。
    // ★NoSerialize + Hidden = 「ECS のコンポーネントとしては保存も表示もしない」。FileId /
    //   Hierarchy と同じく**シリアライザが特別扱いする**型で、エンティティ直下キー "tagMask" と
    //   して読み書きする (SceneSerializer の WriteEntity / ApplyTagMask)。この扱いにしないと
    //   「mask=0 のコンポーネント」と「コンポーネント無し」が別物になり (JSON に空箱が残り、
    //   存在自体が #nameHash として畳まれる)、Inspector の常時表示のタグ欄を触って戻しただけで
    //   シーンとハッシュに差分が出る。
    // ★hash 対象であることは変わらない — スクリプトが HasTag / FindEntitiesWithTag で分岐する
    //   sim 入力なので、WorldHasher がエンティティ単位で明示的に畳む (mask != 0 のときだけ)。
    //   汎用ループ任せにできないぶん、TagSelfTest の「タグ変更でハッシュが変わる」検査が砦。
    // ★Inspector は名前欄の直下のタグ欄で出す (InspectorWindow::DrawTagRow) — コンポーネント
    //   一覧と Add Component からは Hidden で自動的に外れる
    RegisterComponent<TagComponent>("Tag", {
        MYE_JP("タグ", MYE_FIELD_TIP(TagComponent, mask, UInt64,
                                     "set of tag numbers (names live in Project Settings > Tags)")),
    }, kComponentNoSerialize | kComponentHidden);

    // 水面波 (TypeId=63、末尾 append)。
    // 三角関数 (Gerstner 波) によるリアルな水面シミュレーションと浮力連動。
    RegisterComponent<WaterWaveComponent>("WaterWave", {
        MYE_JP("有効", MYE_FIELD(WaterWaveComponent, enabled, Bool)),
        MYE_JP("基準高さ", MYE_FIELD(WaterWaveComponent, baseHeight, Float)),
        MYE_JP("波高倍率", MYE_FIELD_RANGE(WaterWaveComponent, overallScale, Float, 0.0f, 10.0f)),
        MYE_JP("時間倍率", MYE_FIELD_RANGE(WaterWaveComponent, timeScale, Float, 0.0f, 10.0f)),
        MYE_JP("有効波本数", MYE_FIELD_RANGE(WaterWaveComponent, waveCount, Int32, 1.0f, 4.0f)),
        MYE_JP("浮力連動", MYE_FIELD(WaterWaveComponent, affectBuoyancy, Bool)),

        MYE_JP("波0 振幅", MYE_FIELD_RANGE(WaterWaveComponent, wave0Amplitude, Float, 0.0f, 10.0f)),
        MYE_JP("波0 波長", MYE_FIELD_RANGE(WaterWaveComponent, wave0Wavelength, Float, 0.1f, 200.0f)),
        MYE_JP("波0 速度", MYE_FIELD(WaterWaveComponent, wave0Speed, Float)),
        MYE_JP("波0 方向角 (度)", MYE_FIELD_RANGE(WaterWaveComponent, wave0DirAngle, Float, -180.0f, 180.0f)),
        MYE_JP("波0 急峻度", MYE_FIELD_RANGE(WaterWaveComponent, wave0Steepness, Float, 0.0f, 1.0f)),

        MYE_JP("波1 振幅", MYE_FIELD_RANGE(WaterWaveComponent, wave1Amplitude, Float, 0.0f, 10.0f)),
        MYE_JP("波1 波長", MYE_FIELD_RANGE(WaterWaveComponent, wave1Wavelength, Float, 0.1f, 200.0f)),
        MYE_JP("波1 速度", MYE_FIELD(WaterWaveComponent, wave1Speed, Float)),
        MYE_JP("波1 方向角 (度)", MYE_FIELD_RANGE(WaterWaveComponent, wave1DirAngle, Float, -180.0f, 180.0f)),
        MYE_JP("波1 急峻度", MYE_FIELD_RANGE(WaterWaveComponent, wave1Steepness, Float, 0.0f, 1.0f)),

        MYE_JP("波2 振幅", MYE_FIELD_RANGE(WaterWaveComponent, wave2Amplitude, Float, 0.0f, 10.0f)),
        MYE_JP("波2 波長", MYE_FIELD_RANGE(WaterWaveComponent, wave2Wavelength, Float, 0.1f, 200.0f)),
        MYE_JP("波2 速度", MYE_FIELD(WaterWaveComponent, wave2Speed, Float)),
        MYE_JP("波2 方向角 (度)", MYE_FIELD_RANGE(WaterWaveComponent, wave2DirAngle, Float, -180.0f, 180.0f)),
        MYE_JP("波2 急峻度", MYE_FIELD_RANGE(WaterWaveComponent, wave2Steepness, Float, 0.0f, 1.0f)),

        MYE_JP("波3 振幅", MYE_FIELD_RANGE(WaterWaveComponent, wave3Amplitude, Float, 0.0f, 10.0f)),
        MYE_JP("波3 波長", MYE_FIELD_RANGE(WaterWaveComponent, wave3Wavelength, Float, 0.1f, 200.0f)),
        MYE_JP("波3 速度", MYE_FIELD(WaterWaveComponent, wave3Speed, Float)),
        MYE_JP("波3 方向角 (度)", MYE_FIELD_RANGE(WaterWaveComponent, wave3DirAngle, Float, -180.0f, 180.0f)),
        MYE_JP("波3 急峻度", MYE_FIELD_RANGE(WaterWaveComponent, wave3Steepness, Float, 0.0f, 1.0f)),

        MYE_JP("深水色", MYE_FIELD(WaterWaveComponent, deepColor, Color)),
        MYE_JP("浅水色", MYE_FIELD(WaterWaveComponent, shallowColor, Color)),
        MYE_JP("白波強度", MYE_FIELD_RANGE(WaterWaveComponent, foamStrength, Float, 0.0f, 2.0f)),
        MYE_JP("フレネル指数", MYE_FIELD_RANGE(WaterWaveComponent, fresnelPower, Float, 1.0f, 10.0f)),
        MYE_JP("滑らかさ", MYE_FIELD_RANGE(WaterWaveComponent, smoothness, Float, 0.0f, 1.0f)),
        // M79 sub-05: 描画専用の差し替え口。kFieldNoHash = WorldHash / リプレイに入らない
        // (シーンへの保存/復元は従来どおり行う)。設定すると水面をサーフェスシェーダで描く
        MYE_JP("描画マテリアル (サーフェス)",
               MYE_FIELD_FLAGS(WaterWaveComponent, surfaceMaterial, AssetRef, kFieldNoHash)),
        // 波の時計 (シミュレーション tick 数)。浮力も水面の描画もこれを秒へ直して使う。
        // WorldHash / スナップショットに入るので、2 回目の Play・巻き戻し・分岐実行で位相が揃う
        MYE_JP("波の時刻 (tick)", MYE_FIELD_FLAGS(WaterWaveComponent, timeTicks, Int32, kFieldReadOnly)),
    });

    // M80f: 破壊のルート。新規 opt-in 型 (既存シーンに居ないので追加自体は WorldHash 不変)。
    // broken/detachedCount は破断結果を表す sim 状態、他は焼き直し専用の設定値
    RegisterComponent<DestructibleComponent>("Destructible", {
        MYE_JP("破片資産", MYE_FIELD_TIP(DestructibleComponent, fractureAsset, AssetRef,
                                         ".mfrac - the baked fracture asset actually used at runtime")),
        // M80k: レンジとツールチップを両方付けたいので生 FieldDesc で書く (マクロは片方ずつ、
        // PhysicsEnvironmentComponent.substeps と同じ流儀)。上限 256 は分割コアのハード上限
        // (仕様で固定)、推奨 64 は sub-11 の実測 (plans/m80-destruction/bench.md)
        MYE_JP("破片数の目安",
               ::mye::FieldDesc{
                   .name = "pieceCount", .type = ::mye::FieldType::Int32,
                   .offset = static_cast<uint32_t>(offsetof(DestructibleComponent, pieceCount)),
                   .minVal = 2.0f, .maxVal = 256.0f,
                   .tooltip = "recommended <= 64: physics+fracture cost grows faster than linearly "
                              "past that (measured in Release, see bench.md)" }),
        MYE_JP("分割 seed", MYE_FIELD(DestructibleComponent, seed, UInt32)),
        MYE_JP("開いたメッシュ",
               MYE_FIELD_TIP(DestructibleComponent, openMeshMode, Int32,
                             "0=reject an open mesh 1=allow voxelization")),
        // M80p: 上限を 256 (分割コアのハード上限) から 72 (Inspector で選べる
        // 範囲) へ下げた。開いた箱・16 破片で 80 以上は焼きが失敗する (bench.md 参照)。
        // スクリプト等で 72 を超える値を明示的に設定すること自体は妨げない (クランプは
        // FractureVoxel.h 側の 256 のまま)
        MYE_JP("ボクセル解像度",
               ::mye::FieldDesc{
                   .name = "voxelResolution", .type = ::mye::FieldType::Int32,
                   .offset = static_cast<uint32_t>(offsetof(DestructibleComponent, voxelResolution)),
                   .minVal = 16.0f, .maxVal = 72.0f,
                   .tooltip = "cells along the longest side; open-box bakes with 16 pieces start "
                              "failing at 80+ (see bench.md) — this is the largest value verified "
                              "to succeed" }),
        MYE_JP("断面マテリアル", MYE_FIELD_TIP(DestructibleComponent, innerMaterial, AssetRef,
                                              "null = use the root's own material")),
        MYE_JP("接着強度", MYE_FIELD_TIP(DestructibleComponent, strength, Float,
                                         "newtons - the baseline bond strength between pieces "
                                         "(default 70N measured for a 1kg/16-piece/1m box, "
                                         "see bench.md; heavier objects need a higher value)")),
        MYE_JP("割れた後の挙動",
               MYE_FIELD_TIP(DestructibleComponent, afterBreak, Int32,
                             "0=keep 1=destroy after N ticks 2=sink then destroy "
                             "3=shrink then destroy 4=go static once asleep (no-op if sleep is "
                             "disabled: PhysicsEnvironment.sleepDelayTicks<=0 or no environment) "
                             "5=cap oldest debris")),
        MYE_JP("挙動開始まで (tick)",
               MYE_FIELD_TIP(DestructibleComponent, afterBreakTicks, Int32,
                             "ticks after detaching before afterBreak 1/2/3 starts")),
        MYE_JP("消える長さ (tick)",
               MYE_FIELD_TIP(DestructibleComponent, fadeTicks, Int32,
                             "duration in ticks of afterBreak 2 (sink) / 3 (shrink)")),
        MYE_JP("破片の上限",
               MYE_FIELD_TIP(DestructibleComponent, maxDebris, Int32,
                             "afterBreak=5: oldest detached chunks beyond this are destroyed")),
        MYE_JP("割れた", MYE_FIELD_FLAGS(DestructibleComponent, broken, Bool, kFieldReadOnly)),
        MYE_JP("分離済み数",
               MYE_FIELD_FLAGS(DestructibleComponent, detachedCount, Int32, kFieldReadOnly)),
    });

    // M80f: 破片。root/index は生成時に固定 (資産との対応)。全欄 hash 対象
    RegisterComponent<FracturePieceComponent>("FracturePiece", {
        MYE_JP("ルート", MYE_FIELD_FLAGS(FracturePieceComponent, root, EntityRef, kFieldReadOnly)),
        MYE_JP("破片 index", MYE_FIELD_FLAGS(FracturePieceComponent, index, Int32, kFieldReadOnly)),
        MYE_JP("切断済み隣接",
               MYE_FIELD_FLAGS(FracturePieceComponent, brokenBonds, UInt32, kFieldReadOnly)),
        MYE_JP("蓄積ダメージ", MYE_FIELD_TIP(FracturePieceComponent, damage, Float,
                                            "accumulated by ApplyFractureDamage only")),
        MYE_JP("分離後 tick",
               MYE_FIELD_TIP(FracturePieceComponent, releaseTicks, Int32, "-1 = still attached")),
        MYE_JP("段階", MYE_FIELD_FLAGS(FracturePieceComponent, phase, Int32, kFieldReadOnly)),
    });

    // レイトレ適用 (TypeId=66、末尾 append)。**kComponentNoHash** — 決めるのは RT の描画
    // 範囲だけで sim には触らない。新規 opt-in 型なので既存シーンのハッシュも不変
    RegisterComponent<RayTracingComponent>("RayTracing", {
        MYE_JP("BVH に入る", MYE_FIELD_TIP(RayTracingComponent, inScene, Int32,
                                          "0=inherit 1=on 2=off: reflected / casts RT shadows")),
        MYE_JP("RT を受ける", MYE_FIELD_TIP(RayTracingComponent, receiver, Int32,
                                           "0=inherit 1=on 2=off: receives RT GI / shadow / reflection")),
    }, kComponentNoHash);

    // M75g: スクロールとドロップダウン (TypeId=67〜70、末尾 append、この順)。
    // Scrollbar / ScrollRect / Dropdown は **sim が値を書く状態なのでハッシュ対象** (UiAux だけ)。
    // DropdownItem は見た目と規則の入力 = NoHash + UiAux (Selectable / ToggleGroup と同じ扱い)
    RegisterComponent<UIScrollbarComponent>("UIScrollbar", {
        MYE_JP("つまみの矩形", MYE_FIELD_TIP(UIScrollbarComponent, handleRect, EntityRef,
                                             "anchors are driven from value and size inside its parent")),
        MYE_JP("向き", MYE_FIELD_TIP(UIScrollbarComponent, direction, Int32,
                                     "0 = left to right 1 = right to left 2 = bottom to top 3 = top to bottom")),
        MYE_JP("値", MYE_FIELD_RANGE(UIScrollbarComponent, value, Float, 0.0f, 1.0f)),
        MYE_JP("サイズ", MYE_FIELD_RANGE(UIScrollbarComponent, size, Float, 0.0f, 1.0f)),
        MYE_JP("段数", MYE_FIELD_TIP(UIScrollbarComponent, numberOfSteps, Int32, "2 or more snaps the value; 0 = continuous")),
        MYE_JP("掴んだ位置", MYE_FIELD_FLAGS(UIScrollbarComponent, dragOffset, Float2, kFieldHidden)),
    }, kComponentUiAux);

    RegisterComponent<UIScrollRectComponent>("UIScrollRect", {
        MYE_JP("中身", MYE_FIELD_TIP(UIScrollRectComponent, content, EntityRef, "the rect that scrolls")),
        MYE_JP("表示範囲", MYE_FIELD_TIP(UIScrollRectComponent, viewport, EntityRef,
                                         "the visible area; empty = this entity's own rect")),
        MYE_JP("横", MYE_FIELD(UIScrollRectComponent, horizontal, Bool)),
        MYE_JP("縦", MYE_FIELD(UIScrollRectComponent, vertical, Bool)),
        MYE_JP("動き方", MYE_FIELD_TIP(UIScrollRectComponent, movementType, Int32,
                                       "0 = unrestricted 1 = elastic 2 = clamped")),
        MYE_JP("弾性", MYE_FIELD_TIP(UIScrollRectComponent, elasticity, Float, "seconds to spring back (elastic)")),
        MYE_JP("慣性", MYE_FIELD(UIScrollRectComponent, inertia, Bool)),
        MYE_JP("減速率", MYE_FIELD_RANGE(UIScrollRectComponent, decelerationRate, Float, 0.0f, 1.0f)),
        MYE_JP("ホイール感度", MYE_FIELD_TIP(UIScrollRectComponent, scrollSensitivity, Float,
                                             "canvas units per wheel notch")),
        MYE_JP("横のスクロールバー", MYE_FIELD(UIScrollRectComponent, horizontalScrollbar, EntityRef)),
        MYE_JP("縦のスクロールバー", MYE_FIELD(UIScrollRectComponent, verticalScrollbar, EntityRef)),
        MYE_JP("スクロール位置", MYE_FIELD_TIP(UIScrollRectComponent, position, Float2,
                                               "added to the content's anchored position")),
        MYE_JP("速度", MYE_FIELD_FLAGS(UIScrollRectComponent, velocity, Float2, kFieldHidden)),
        MYE_JP("ドラッグ中", MYE_FIELD_FLAGS(UIScrollRectComponent, dragging, Bool, kFieldHidden)),
        MYE_JP("ドラッグ開始点", MYE_FIELD_FLAGS(UIScrollRectComponent, pointerStart, Float2, kFieldHidden)),
        MYE_JP("ドラッグ開始位置", MYE_FIELD_FLAGS(UIScrollRectComponent, contentStart, Float2, kFieldHidden)),
    }, kComponentUiAux);

    RegisterComponent<UIDropdownComponent>("UIDropdown", {
        MYE_JP("一覧", MYE_FIELD_TIP(UIDropdownComponent, templateRect, EntityRef,
                                     "shown only while expanded")),
        MYE_JP("表題の文字", MYE_FIELD_TIP(UIDropdownComponent, captionText, EntityRef,
                                           "UIElement that shows the selected option")),
        MYE_JP("値", MYE_FIELD(UIDropdownComponent, value, Int32)),
        MYE_JP("開いている", MYE_FIELD(UIDropdownComponent, expanded, Bool)),
        MYE_JP("選択肢の数", MYE_FIELD_RANGE(UIDropdownComponent, optionCount, Int32, 0.0f,
                                                       static_cast<float>(kDropdownMaxOptions))),
        MYE_JP("選択肢 0", MYE_FIELD(UIDropdownComponent, option0, String64)),
        MYE_JP("選択肢 1", MYE_FIELD(UIDropdownComponent, option1, String64)),
        MYE_JP("選択肢 2", MYE_FIELD(UIDropdownComponent, option2, String64)),
        MYE_JP("選択肢 3", MYE_FIELD(UIDropdownComponent, option3, String64)),
        MYE_JP("選択肢 4", MYE_FIELD(UIDropdownComponent, option4, String64)),
        MYE_JP("選択肢 5", MYE_FIELD(UIDropdownComponent, option5, String64)),
        MYE_JP("選択肢 6", MYE_FIELD(UIDropdownComponent, option6, String64)),
        MYE_JP("選択肢 7", MYE_FIELD(UIDropdownComponent, option7, String64)),
    }, kComponentUiAux);

    RegisterComponent<UIDropdownItemComponent>("UIDropdownItem", {
        MYE_JP("index", MYE_FIELD(UIDropdownItemComponent, index, Int32)),
        MYE_JP("ラベル", MYE_FIELD_TIP(UIDropdownItemComponent, label, EntityRef, "draws the option text")),
        MYE_JP("チェックマーク", MYE_FIELD_TIP(UIDropdownItemComponent, checkmark, EntityRef,
                                               "drawn only for the selected option")),
    }, kComponentNoHash | kComponentUiAux);

    // M82b: NavMesh Surface (TypeId=71、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変。
    // 設定値と navAsset は hash 対象。表示フラグだけ kFieldNoHash。areaCosts は
    // Inspector の専用ツリーで編集する (保存・ハッシュ・スクリプトからの読み書きも有効)
#define MYE_NAV_AREA_COST(i)                                                                      \
    ::mye::FieldDesc{ .name = "areaCost" #i, .type = ::mye::FieldType::Float,                      \
                      .offset = static_cast<uint32_t>(offsetof(NavMeshSurfaceComponent, areaCosts) \
                                                      + (i) * sizeof(float)),                      \
                      .flags = ::mye::kFieldHidden }
    RegisterComponent<NavMeshSurfaceComponent>("NavMeshSurface", {
        MYE_JP("エージェント種別", MYE_FIELD_TIP(NavMeshSurfaceComponent, agentTypeId, Int32,
                                                 "agents use the surface with the same agent type id")),
        MYE_JP("範囲の中心", MYE_FIELD_TIP(NavMeshSurfaceComponent, center, Float3,
                                           "bake bounds center in this entity's local space")),
        MYE_JP("範囲の大きさ", MYE_FIELD_TIP(NavMeshSurfaceComponent, size, Float3,
                                             "bake bounds size; the world AABB of this box is baked")),
        MYE_JP("エージェント半径", MYE_FIELD_RANGE(NavMeshSurfaceComponent, agentRadius, Float, 0.05f, 5.0f)),
        MYE_JP("エージェント高さ", MYE_FIELD_RANGE(NavMeshSurfaceComponent, agentHeight, Float, 0.2f, 10.0f)),
        MYE_JP("登れる段差", MYE_FIELD_RANGE(NavMeshSurfaceComponent, maxClimb, Float, 0.0f, 5.0f)),
        MYE_JP("登れる傾斜 (度)", MYE_FIELD_RANGE(NavMeshSurfaceComponent, maxSlopeDeg, Float, 0.0f, 89.0f)),
        MYE_JP("セルの大きさ", MYE_FIELD_RANGE(NavMeshSurfaceComponent, cellSize, Float, 0.05f, 2.0f)),
        MYE_JP("セルの高さ", MYE_FIELD_RANGE(NavMeshSurfaceComponent, cellHeight, Float, 0.02f, 1.0f)),
        MYE_JP("タイルの大きさ (セル)", MYE_FIELD_RANGE(NavMeshSurfaceComponent, tileSize, Int32, 16.0f, 128.0f)),
        MYE_JP("入力レイヤー", MYE_FIELD_TIP(NavMeshSurfaceComponent, collectLayerMask, UInt32,
                                             "colliders on these layers are baked")),
        MYE_NAV_AREA_COST(0), MYE_NAV_AREA_COST(1), MYE_NAV_AREA_COST(2), MYE_NAV_AREA_COST(3),
        MYE_NAV_AREA_COST(4), MYE_NAV_AREA_COST(5), MYE_NAV_AREA_COST(6), MYE_NAV_AREA_COST(7),
        MYE_NAV_AREA_COST(8), MYE_NAV_AREA_COST(9), MYE_NAV_AREA_COST(10), MYE_NAV_AREA_COST(11),
        MYE_NAV_AREA_COST(12), MYE_NAV_AREA_COST(13), MYE_NAV_AREA_COST(14), MYE_NAV_AREA_COST(15),
        MYE_JP("ナビメッシュ資産", MYE_FIELD_TIP(NavMeshSurfaceComponent, navAsset, AssetRef,
                                                 ".mnav - the baked navigation mesh (set by Bake)")),
        MYE_JP("ナビメッシュを描く", MYE_FIELD_FLAGS(NavMeshSurfaceComponent, drawNavMesh, Bool, kFieldNoHash)),
        MYE_JP("タイル境界を描く", MYE_FIELD_FLAGS(NavMeshSurfaceComponent, drawTileBounds, Bool, kFieldNoHash)),
        MYE_JP("エージェントの経路を描く", MYE_FIELD_FLAGS(NavMeshSurfaceComponent, drawAgentPaths, Bool, kFieldNoHash)),
        MYE_JP("セルの大きさを自動で決める", MYE_FIELD_TIP(NavMeshSurfaceComponent, autoCellSize, Bool,
                                                         "derive the cell size from agent radius, max climb and max slope so the slope setting actually works")),
        MYE_JP("ナビメッシュの塗りを描く", MYE_FIELD_FLAGS(NavMeshSurfaceComponent, drawNavMeshFill, Bool, kFieldNoHash)),
        MYE_JP("障害物を描く", MYE_FIELD_FLAGS(NavMeshSurfaceComponent, drawObstacles, Bool, kFieldNoHash)),
        MYE_JP("リンクを描く", MYE_FIELD_FLAGS(NavMeshSurfaceComponent, drawLinks, Bool, kFieldNoHash)),
        // M84e: Link の自動生成 (末尾 append)
        MYE_JP("リンクを自動生成", MYE_FIELD_TIP(NavMeshSurfaceComponent, generateLinks, Bool,
                                                 "bake drop-down and jump-across links along the navmesh edges")),
        MYE_JP("飛び降りの高さ", MYE_FIELD_RANGE(NavMeshSurfaceComponent, dropHeight, Float, 0.0f, 20.0f)),
        MYE_JP("飛び越えの距離", MYE_FIELD_RANGE(NavMeshSurfaceComponent, jumpDistance, Float, 0.0f, 20.0f)),
        MYE_JP("生成リンクの渡り方", MYE_FIELD_TIP(NavMeshSurfaceComponent, generatedLinkTraversal, Int32,
                                                   "0 = Linear, 1 = Jump, 2 = Manual (no rebake needed)")),
        MYE_JP("生成リンクを渡る速さ", MYE_FIELD_RANGE(NavMeshSurfaceComponent, generatedLinkSpeed, Float, 0.1f, 50.0f)),
        MYE_JP("生成リンクのジャンプの高さ",
               MYE_FIELD_RANGE(NavMeshSurfaceComponent, generatedLinkJumpHeight, Float, 0.0f, 20.0f)),
    });
#undef MYE_NAV_AREA_COST

    // M82c: NavMesh Agent (TypeId=72、末尾 append)。実行状態 3 本は NavSystem が毎 tick 書く (読み取り専用)
    RegisterComponent<NavMeshAgentComponent>("NavMeshAgent", {
        MYE_JP("エージェント種別", MYE_FIELD_TIP(NavMeshAgentComponent, agentTypeId, Int32,
                                                 "walks on the surface with the same agent type id")),
        MYE_JP("最高速度", MYE_FIELD_RANGE(NavMeshAgentComponent, speed, Float, 0.0f, 50.0f)),
        MYE_JP("加速度", MYE_FIELD_RANGE(NavMeshAgentComponent, acceleration, Float, 0.1f, 200.0f)),
        MYE_JP("旋回速度 (度/秒)", MYE_FIELD_TIP(NavMeshAgentComponent, angularSpeedDeg, Float,
                                                 "turn speed toward the moving direction; 0 = never rotate")),
        MYE_JP("停止距離", MYE_FIELD_TIP(NavMeshAgentComponent, stoppingDistance, Float,
                                         "arrives when closer than this to the destination")),
        MYE_JP("回避の半径", MYE_FIELD_RANGE(NavMeshAgentComponent, radius, Float, 0.05f, 5.0f)),
        MYE_JP("回避の高さ", MYE_FIELD_RANGE(NavMeshAgentComponent, height, Float, 0.2f, 10.0f)),
        MYE_JP("回避の品質", MYE_FIELD_TIP(NavMeshAgentComponent, avoidanceQuality, Int32,
                                           "0 = no avoidance (agents overlap); 1..3 = avoidance quality (higher is heavier)")),
        MYE_JP("目的地", MYE_FIELD(NavMeshAgentComponent, destination, Float3)),
        MYE_JP("目的地あり", MYE_FIELD(NavMeshAgentComponent, hasDestination, Bool)),
        MYE_JP("状態", MYE_FIELD_FLAGS(NavMeshAgentComponent, status, Int32, kFieldReadOnly)),
        MYE_JP("残り距離", MYE_FIELD_FLAGS(NavMeshAgentComponent, remainingDistance, Float, kFieldReadOnly)),
        MYE_JP("部分経路", MYE_FIELD_FLAGS(NavMeshAgentComponent, pathPartial, Bool, kFieldReadOnly)),
        MYE_JP("歩けるエリア", MYE_FIELD_TIP(NavMeshAgentComponent, areaMask, UInt32,
                                             "bit i = may walk area i; the cost of each area is set on the surface")),
        MYE_JP("リンク完了", MYE_FIELD_TIP(NavMeshAgentComponent, linkComplete, Bool,
                                           "write true while the agent waits at a Manual link to let it finish crossing")),
        MYE_JP("リンクの入口", MYE_FIELD_FLAGS(NavMeshAgentComponent, linkStart, Float3, kFieldReadOnly)),
        MYE_JP("リンクの出口", MYE_FIELD_FLAGS(NavMeshAgentComponent, linkEnd, Float3, kFieldReadOnly)),
        MYE_JP("エリアのフィルタ", MYE_FIELD_TIP(NavMeshAgentComponent, navFilter, AssetRef,
                                                 ".navfilter.json: overrides the surface's area costs and excludes areas (M84c)")),
        MYE_JP("停止中", MYE_FIELD_TIP(NavMeshAgentComponent, isStopped, Bool,
                                       "keeps the destination and path but decelerates to a stop")),
        MYE_JP("自動ブレーキ", MYE_FIELD_TIP(NavMeshAgentComponent, autoBraking, Bool,
                                             "slow down before the end of the path; off = arrive at full speed")),
        MYE_JP("回避の優先度", MYE_FIELD_RANGE(NavMeshAgentComponent, avoidancePriority, Int32, 0.0f, 99.0f)),
        MYE_JP("分離の強さ", MYE_FIELD_RANGE(NavMeshAgentComponent, separationWeight, Float, 0.0f, 20.0f)),
        MYE_JP("位置を更新", MYE_FIELD_TIP(NavMeshAgentComponent, updatePosition, Bool,
                                           "off = do not write CharacterController.moveInput; move it yourself from desiredVelocity")),
        MYE_JP("回転を更新", MYE_FIELD_TIP(NavMeshAgentComponent, updateRotation, Bool,
                                           "off = do not turn toward the moving direction")),
        MYE_JP("望む速度", MYE_FIELD_FLAGS(NavMeshAgentComponent, desiredVelocity, Float3, kFieldReadOnly)),
        MYE_JP("次の位置", MYE_FIELD_FLAGS(NavMeshAgentComponent, nextPosition, Float3, kFieldReadOnly)),
    });

    // M82f: NavMesh Obstacle (TypeId=73、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変
    RegisterComponent<NavMeshObstacleComponent>("NavMeshObstacle", {
        MYE_JP("形", MYE_FIELD_TIP(NavMeshObstacleComponent, shape, Int32, "0 = Box, 1 = Cylinder")),
        MYE_JP("中心", MYE_FIELD(NavMeshObstacleComponent, center, Float3)),
        MYE_JP("大きさ (Box)", MYE_FIELD(NavMeshObstacleComponent, size, Float3)),
        MYE_JP("半径 (Cylinder)", MYE_FIELD_RANGE(NavMeshObstacleComponent, radius, Float, 0.01f, 50.0f)),
        MYE_JP("高さ (Cylinder)", MYE_FIELD_RANGE(NavMeshObstacleComponent, height, Float, 0.01f, 50.0f)),
        MYE_JP("ナビメッシュを切り抜く", MYE_FIELD_TIP(NavMeshObstacleComponent, carve, Bool,
                                                       "cut the navigation mesh; off = the obstacle does nothing")),
    });

    // M82g: NavMesh Modifier (TypeId=74、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変
    RegisterComponent<NavMeshModifierComponent>("NavMeshModifier", {
        MYE_JP("中心", MYE_FIELD(NavMeshModifierComponent, center, Float3)),
        MYE_JP("大きさ", MYE_FIELD(NavMeshModifierComponent, size, Float3)),
        MYE_JP("エリア", MYE_FIELD_RANGE(NavMeshModifierComponent, area, Int32, 0.0f, 15.0f)),
    });

    // M82h: NavMesh Link (TypeId=75、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変
    RegisterComponent<NavMeshLinkComponent>("NavMeshLink", {
        MYE_JP("入口", MYE_FIELD_TIP(NavMeshLinkComponent, start, Float3, "link entrance in this entity's local space")),
        MYE_JP("出口", MYE_FIELD_TIP(NavMeshLinkComponent, end, Float3, "link exit in this entity's local space")),
        MYE_JP("幅", MYE_FIELD_RANGE(NavMeshLinkComponent, width, Float, 0.1f, 20.0f)),
        MYE_JP("双方向", MYE_FIELD_TIP(NavMeshLinkComponent, bidirectional, Bool,
                                       "off = agents only go from the entrance to the exit")),
        MYE_JP("エリア", MYE_FIELD_RANGE(NavMeshLinkComponent, area, Int32, 0.0f, 15.0f)),
        MYE_JP("渡り方", MYE_FIELD_TIP(NavMeshLinkComponent, traversal, Int32, "0 = Linear, 1 = Jump, 2 = Manual")),
        MYE_JP("渡る速さ", MYE_FIELD_RANGE(NavMeshLinkComponent, traversalSpeed, Float, 0.1f, 50.0f)),
        MYE_JP("ジャンプの高さ", MYE_FIELD_RANGE(NavMeshLinkComponent, jumpHeight, Float, 0.0f, 20.0f)),
    });

    // M83a: AI Perception (末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変。
    // 結果 (percepts) と保留欄は PerceptionSystem が書く sim 状態なので hash 対象のまま隠す
    // (一覧は Inspector の専用表示で出す)
#define MYE_PERCEPT_FIELD(i, member, ftype)                                                              \
    ::mye::FieldDesc{ .name = "percept" #i "_" #member, .type = ::mye::FieldType::ftype,                  \
                      .offset = static_cast<uint32_t>(offsetof(AIPerceptionComponent, percepts)           \
                                                      + (i) * sizeof(AIPercept) + offsetof(AIPercept, member)), \
                      .flags = ::mye::kFieldHidden | ::mye::kFieldReadOnly }
#define MYE_PERCEPT_SLOT(i)                                                                          \
    MYE_PERCEPT_FIELD(i, target, EntityRef), MYE_PERCEPT_FIELD(i, lastSensedTick, UInt64),            \
        MYE_PERCEPT_FIELD(i, currentSenses, UInt32), MYE_PERCEPT_FIELD(i, lastSenses, UInt32),        \
        MYE_PERCEPT_FIELD(i, lastSensedPos, Float3), MYE_PERCEPT_FIELD(i, strength, Float),           \
        MYE_PERCEPT_FIELD(i, velocity, Float3), MYE_PERCEPT_FIELD(i, predictedPos, Float3)
    static_assert(kMaxPercepts == 8, "MYE_PERCEPT_SLOT の並びを kMaxPercepts に合わせる");
    RegisterComponent<AIPerceptionComponent>("AIPerception", {
        MYE_JP("視覚", MYE_FIELD(AIPerceptionComponent, sightEnabled, Bool)),
        MYE_JP("聴覚", MYE_FIELD(AIPerceptionComponent, hearingEnabled, Bool)),
        MYE_JP("ダメージ", MYE_FIELD_TIP(AIPerceptionComponent, damageEnabled, Bool,
                                         "perceive whoever damaged this entity (ReportDamage), even when unseen")),
        MYE_JP("接触", MYE_FIELD_TIP(AIPerceptionComponent, touchEnabled, Bool,
                                     "perceive whoever touches this entity")),
        MYE_JP("見える距離", MYE_FIELD_RANGE(AIPerceptionComponent, sightRadius, Float, 0.0f, 500.0f)),
        MYE_JP("見失う距離", MYE_FIELD_TIP(AIPerceptionComponent, loseSightRadius, Float,
                                           "a target already in sight is kept until it is farther than this")),
        MYE_JP("視野角 (度)", MYE_FIELD_RANGE(AIPerceptionComponent, fovDeg, Float, 0.0f, 360.0f)),
        MYE_JP("目の高さ", MYE_FIELD_RANGE(AIPerceptionComponent, eyeHeight, Float, -10.0f, 20.0f)),
        MYE_JP("必ず気付く距離", MYE_FIELD_TIP(AIPerceptionComponent, autoSuccessRange, Float,
                                               "within this distance targets are seen regardless of angle and walls")),
        MYE_JP("視線を遮るレイヤー", MYE_FIELD_TIP(AIPerceptionComponent, losLayerMask, UInt32,
                                                   "colliders on these layers block the line of sight")),
        MYE_JP("聴覚の方式", MYE_FIELD_TIP(AIPerceptionComponent, hearingMode, Int32,
                                           "0 = Distance (ReportNoise by distance), 1 = Acoustic (sounds that reach this entity's AcousticListener)")),
        MYE_JP("聞こえる距離", MYE_FIELD_RANGE(AIPerceptionComponent, hearingRange, Float, 0.0f, 500.0f)),
        MYE_JP("聞こえる音量", MYE_FIELD_TIP(AIPerceptionComponent, hearingThreshold, Float,
                                             "sounds quieter than this after falloff are not heard")),
        MYE_JP("陣営", MYE_FIELD_RANGE(AIPerceptionComponent, faction, Int32, 0.0f, static_cast<float>(kMaxFactions - 1))),
        MYE_JP("敵の陣営", MYE_FIELD_TIP(AIPerceptionComponent, hostileMask, UInt32,
                                         "bit i = faction i is hostile; the own faction is always friendly")),
        MYE_JP("敵に気付く", MYE_FIELD(AIPerceptionComponent, detectEnemies, Bool)),
        MYE_JP("中立に気付く", MYE_FIELD(AIPerceptionComponent, detectNeutrals, Bool)),
        MYE_JP("味方に気付く", MYE_FIELD(AIPerceptionComponent, detectFriendlies, Bool)),
        MYE_JP("所属の無い音も聞く", MYE_FIELD_TIP(AIPerceptionComponent, hearUnaffiliated, Bool,
                                                   "hear sounds made by entities without AIStimulusSource (thrown stones, impacts)")),
        MYE_JP("忘れるまで (tick)", MYE_FIELD_RANGE(AIPerceptionComponent, forgetTicks, Int32, 0.0f, 36000.0f)),
        MYE_JP("予測する長さ (tick)", MYE_FIELD_RANGE(AIPerceptionComponent, predictionTicks, Int32, 0.0f, 3600.0f)),
        MYE_JP("デバッグ表示", MYE_FIELD_FLAGS(AIPerceptionComponent, drawDebug, Bool, kFieldNoHash)),
        MYE_JP("知覚している数", MYE_FIELD_FLAGS(AIPerceptionComponent, perceivedCount, Int32, kFieldReadOnly)),
        MYE_JP("見えている数", MYE_FIELD_FLAGS(AIPerceptionComponent, seenCount, Int32, kFieldReadOnly)),
        MYE_PERCEPT_SLOT(0), MYE_PERCEPT_SLOT(1), MYE_PERCEPT_SLOT(2), MYE_PERCEPT_SLOT(3),
        MYE_PERCEPT_SLOT(4), MYE_PERCEPT_SLOT(5), MYE_PERCEPT_SLOT(6), MYE_PERCEPT_SLOT(7),
        MYE_FIELD_FLAGS(AIPerceptionComponent, pendingNoiseSource, EntityRef, kFieldHidden | kFieldReadOnly),
        MYE_FIELD_FLAGS(AIPerceptionComponent, pendingNoisePos, Float3, kFieldHidden | kFieldReadOnly),
        MYE_FIELD_FLAGS(AIPerceptionComponent, pendingNoiseStrength, Float, kFieldHidden | kFieldReadOnly),
        MYE_FIELD_FLAGS(AIPerceptionComponent, pendingDamageSource, EntityRef, kFieldHidden | kFieldReadOnly),
        MYE_FIELD_FLAGS(AIPerceptionComponent, pendingDamagePos, Float3, kFieldHidden | kFieldReadOnly),
        MYE_FIELD_FLAGS(AIPerceptionComponent, pendingDamageAmount, Float, kFieldHidden | kFieldReadOnly),
        MYE_JP("前方の軸", MYE_FIELD_TIP(AIPerceptionComponent, forwardAxis, Int32,
                                         "axis of the world matrix that counts as forward for the field of view: 0 = +Z (3D), 1 = +X (side-scrolling 2D)")),
    });
#undef MYE_PERCEPT_SLOT
#undef MYE_PERCEPT_FIELD

    // M83a: AI Stimulus Source (末尾 append)。知覚される側
    RegisterComponent<AIStimulusSourceComponent>("AIStimulusSource", {
        MYE_JP("陣営", MYE_FIELD_RANGE(AIStimulusSourceComponent, faction, Int32, 0.0f, static_cast<float>(kMaxFactions - 1))),
        MYE_JP("見られる点の高さ", MYE_FIELD_RANGE(AIStimulusSourceComponent, targetHeight, Float, -10.0f, 20.0f)),
        MYE_JP("見られる", MYE_FIELD(AIStimulusSourceComponent, sightEnabled, Bool)),
        MYE_JP("音を聞かれる", MYE_FIELD(AIStimulusSourceComponent, hearingEnabled, Bool)),
        MYE_JP("触れて気付かれる", MYE_FIELD(AIStimulusSourceComponent, touchEnabled, Bool)),
    });

    // M85a: Behavior Tree (TypeId=78、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変。
    // 木の実行状態 (ブラックボード・ノードごとの状態) は BehaviorTreeSystem の表と SimSnapshot の BT 節にある
    // M85h: Entity キーの初期値 4 組 (bbEntityKey / bbEntityValue) を末尾 append (snapshot v39)。
    // 配列の添字ごとに名前を付ける (Inspector は key の欄を BB の Entity キーのコンボにする)
#define MYE_BT_ENTITY_INITIAL(i)                                                                              \
    ::mye::WithJp(::mye::FieldDesc{ .name = "bbEntityKey" #i, .type = ::mye::FieldType::String64,             \
                                    .offset = static_cast<uint32_t>(offsetof(BehaviorTreeComponent, bbEntityKey) + (i) * kBtEntityKeyBytes), \
                                    .tooltip = "blackboard Entity key to fill when the tree starts" },        \
                  "Entity キー " #i),                                                                          \
    ::mye::WithJp(::mye::FieldDesc{ .name = "bbEntityValue" #i, .type = ::mye::FieldType::EntityRef,         \
                                    .offset = static_cast<uint32_t>(offsetof(BehaviorTreeComponent, bbEntityValue) + (i) * sizeof(EntityID)), \
                                    .tooltip = "the entity written to that key (empty = leave it as it is)" }, \
                  "Entity キーの値 " #i)
    static_assert(kBtEntityInitialCount == 4, "MYE_BT_ENTITY_INITIAL の並びを kBtEntityInitialCount に合わせる");
    RegisterComponent<BehaviorTreeComponent>("BehaviorTree", {
        MYE_JP("ビヘイビアツリー", MYE_FIELD_TIP(BehaviorTreeComponent, tree, AssetRef, ".bt.json to run")),
        MYE_JP("有効", MYE_FIELD_TIP(BehaviorTreeComponent, enabled, Bool,
                                     "off = stop (a running tree is aborted; the blackboard is kept)")),
        MYE_JP("デバッグ表示", MYE_FIELD_FLAGS(BehaviorTreeComponent, drawDebug, Bool, kFieldNoHash)),
        MYE_JP("状態", MYE_FIELD_FLAGS(BehaviorTreeComponent, status, Int32, kFieldReadOnly)),
        MYE_JP("実行中のノード", MYE_FIELD_FLAGS(BehaviorTreeComponent, activeNodeId, Int32, kFieldReadOnly)),
        MYE_JP("最後の Abort の tick", MYE_FIELD_FLAGS(BehaviorTreeComponent, lastAbortTick, Int32, kFieldReadOnly)),
        MYE_BT_ENTITY_INITIAL(0), MYE_BT_ENTITY_INITIAL(1), MYE_BT_ENTITY_INITIAL(2), MYE_BT_ENTITY_INITIAL(3),
    });
#undef MYE_BT_ENTITY_INITIAL

    // M85g: Patrol Route (TypeId=79、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変。
    // 点は Inspector の専用表示 (追加・削除・並べ替え) と SceneView のギズモで編集するので、個別の欄は隠す (保存とハッシュには入る)
#define MYE_PATROL_POINT(i)                                                                                  \
    ::mye::FieldDesc{ .name = "point" #i, .type = ::mye::FieldType::Float3,                                  \
                      .offset = static_cast<uint32_t>(offsetof(PatrolRouteComponent, points) + (i) * sizeof(DirectX::XMFLOAT3)), \
                      .flags = ::mye::kFieldHidden },                                                        \
    ::mye::FieldDesc{ .name = "wait" #i, .type = ::mye::FieldType::Int32,                                    \
                      .offset = static_cast<uint32_t>(offsetof(PatrolRouteComponent, waitTicks) + (i) * sizeof(int32_t)), \
                      .flags = ::mye::kFieldHidden }
    static_assert(kMaxPatrolPoints == 32, "MYE_PATROL_POINT の並びを kMaxPatrolPoints に合わせる");
    RegisterComponent<PatrolRouteComponent>("PatrolRoute", {
        MYE_JP("モード", MYE_FIELD_TIP(PatrolRouteComponent, mode, Int32, "0 = Loop, 1 = PingPong, 2 = Once")),
        MYE_FIELD_FLAGS(PatrolRouteComponent, pointCount, Int32, kFieldHidden),
        MYE_PATROL_POINT(0), MYE_PATROL_POINT(1), MYE_PATROL_POINT(2), MYE_PATROL_POINT(3),
        MYE_PATROL_POINT(4), MYE_PATROL_POINT(5), MYE_PATROL_POINT(6), MYE_PATROL_POINT(7),
        MYE_PATROL_POINT(8), MYE_PATROL_POINT(9), MYE_PATROL_POINT(10), MYE_PATROL_POINT(11),
        MYE_PATROL_POINT(12), MYE_PATROL_POINT(13), MYE_PATROL_POINT(14), MYE_PATROL_POINT(15),
        MYE_PATROL_POINT(16), MYE_PATROL_POINT(17), MYE_PATROL_POINT(18), MYE_PATROL_POINT(19),
        MYE_PATROL_POINT(20), MYE_PATROL_POINT(21), MYE_PATROL_POINT(22), MYE_PATROL_POINT(23),
        MYE_PATROL_POINT(24), MYE_PATROL_POINT(25), MYE_PATROL_POINT(26), MYE_PATROL_POINT(27),
        MYE_PATROL_POINT(28), MYE_PATROL_POINT(29), MYE_PATROL_POINT(30), MYE_PATROL_POINT(31),
    });
#undef MYE_PATROL_POINT

    // M89l: 2 ボーン IK (TypeId=80、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変。
    // 鎖の欄はスクリプトから SetComponentField で名前 (chain0Weight 等) を指して書く
#define MYE_IK_FIELD(i, member, ftype, label, ...)                                                                    \
    ::mye::WithJp(::mye::FieldDesc{ .name = "chain" #i #member, .type = ::mye::FieldType::ftype,                      \
                                    .offset = static_cast<uint32_t>(offsetof(TwoBoneIKComponent, chains)             \
                                                                    + (i) * sizeof(TwoBoneIKComponent::Chain)        \
                                                                    + offsetof(TwoBoneIKComponent::Chain, member)), \
                                    __VA_ARGS__ },                                                                    \
                  "鎖 " #i " の" label)
#define MYE_IK_CHAIN(i)                                                                                                \
    MYE_IK_FIELD(i, endJoint, String64, "先端ジョイント", .tooltip = "end joint name (wrist / ankle); the middle is its parent, the root is the middle's parent"), \
    MYE_IK_FIELD(i, mode, Int32, "モード", .tooltip = "0 = off, 1 = position, 2 = position + rotation, 3 = ground (foot placement)"), \
    MYE_IK_FIELD(i, target, EntityRef, "目標", .tooltip = "target entity (none: targetPosition / targetRotation are in world space)"), \
    MYE_IK_FIELD(i, targetPosition, Float3, "目標の位置", .tooltip = "in the target entity's local space, or world space without a target"), \
    MYE_IK_FIELD(i, targetRotation, Quat, "目標の回転", .tooltip = "used by mode 2; relative to the target entity's rotation, or world"), \
    MYE_IK_FIELD(i, poleHint, Float3, "曲げる側", .tooltip = "point the elbow / knee bends toward, in this entity's local space; (0, 0, 0) keeps the current bend"), \
    MYE_IK_FIELD(i, weight, Float, "重み", .minVal = 0.0f, .maxVal = 1.0f)
    static_assert(kMaxTwoBoneIkChains == 4, "MYE_IK_CHAIN の並びを kMaxTwoBoneIkChains に合わせる");
    RegisterComponent<TwoBoneIKComponent>("TwoBoneIK", {
        MYE_IK_CHAIN(0), MYE_IK_CHAIN(1), MYE_IK_CHAIN(2), MYE_IK_CHAIN(3),
        // M89m: 足の接地 (mode 3 の鎖が使う)
        MYE_JP("骨盤ジョイント", MYE_FIELD_TIP(TwoBoneIKComponent, pelvisJoint, String64,
                                               "joint lowered for ground chains (empty: the first joint without a parent)")),
        MYE_JP("骨盤を下げる上限", MYE_FIELD_RANGE(TwoBoneIKComponent, pelvisMaxDrop, Float, 0.0f, 2.0f)),
        MYE_JP("地面を探す範囲", MYE_FIELD_TIP(TwoBoneIKComponent, groundProbe, Float,
                                              "ground chains search this far (m) above and below the entity's base")),
        MYE_JP("地面のレイヤー", MYE_FIELD_TIP(TwoBoneIKComponent, groundLayerMask, UInt32,
                                              "collider layers treated as ground (bit i = layer i)")),
        // M89q: 足首を地面の傾きに揃える
        MYE_JP("足首を傾ける上限 (勾配、1 = 45 度、0 = 揃えない)", MYE_FIELD_TIP(TwoBoneIKComponent, footMaxTilt, Float,
                                                "ground chains tilt the foot to match the ground up to this slope (rise over run; 1 = 45 degrees, 0 = off)")),
    });
#undef MYE_IK_CHAIN
#undef MYE_IK_FIELD

    // M94: 2D スプライト (TypeId=81、末尾 append)。**kComponentNoHash** — 描画専用で sim に触れない。
    // 新規 opt-in 型なので既存シーンのハッシュは不変。drawMode 以降は後続サブが使う欄
    RegisterComponent<Sprite2DComponent>("Sprite2D", {
        MYE_JP("スプライト", MYE_FIELD(Sprite2DComponent, sprite, AssetRef)),
        MYE_JP("色", MYE_FIELD(Sprite2DComponent, color, Color)),
        MYE_JP("左右反転", MYE_FIELD(Sprite2DComponent, flipX, Bool)),
        MYE_JP("上下反転", MYE_FIELD(Sprite2DComponent, flipY, Bool)),
        MYE_JP("描画モード", MYE_FIELD_TIP(Sprite2DComponent, drawMode, Int32, "0 = Simple, 1 = Sliced, 2 = Tiled")),
        MYE_JP("サイズ", MYE_FIELD_TIP(Sprite2DComponent, size, Float2, "world size for Sliced / Tiled")),
        MYE_JP("ソート層", MYE_FIELD(Sprite2DComponent, sortingLayerId, Int32)),
        MYE_JP("層内の順序", MYE_FIELD(Sprite2DComponent, orderInLayer, Int32)),
        MYE_JP("マスクとの関係", MYE_FIELD_TIP(Sprite2DComponent, maskInteraction, Int32,
                                              "0 = None, 1 = VisibleInside, 2 = VisibleOutside")),
        MYE_JP("マテリアル", MYE_FIELD(Sprite2DComponent, material, AssetRef)),
        MYE_JP("法線マップ", MYE_FIELD(Sprite2DComponent, normalMap, AssetRef)),
        MYE_JP("ライトの対象", MYE_FIELD(Sprite2DComponent, lit, Bool)),
    }, kComponentNoHash);

    // M94: 2D ソートグループ / スプライトマスク (TypeId=82 / 83、末尾 append)。どちらも描画専用の **kComponentNoHash**
    RegisterComponent<SortingGroup2DComponent>("SortingGroup2D", {
        MYE_JP("ソート層", MYE_FIELD(SortingGroup2DComponent, sortingLayerId, Int32)),
        MYE_JP("層内の順序", MYE_FIELD(SortingGroup2DComponent, orderInLayer, Int32)),
    }, kComponentNoHash);
    RegisterComponent<SpriteMask2DComponent>("SpriteMask2D", {
        MYE_JP("スプライト", MYE_FIELD(SpriteMask2DComponent, sprite, AssetRef)),
        MYE_JP("アルファ閾値", MYE_FIELD_RANGE(SpriteMask2DComponent, alphaCutoff, Float, 0.0f, 1.0f)),
        MYE_JP("ソート層", MYE_FIELD(SpriteMask2DComponent, sortingLayerId, Int32)),
        MYE_JP("層内の順序", MYE_FIELD(SpriteMask2DComponent, orderInLayer, Int32)),
        MYE_JP("範囲の下限", MYE_FIELD_TIP(SpriteMask2DComponent, rangeBack, Int32,
                                          "sprites with orderInLayer >= this are masked")),
        MYE_JP("範囲の上限", MYE_FIELD_TIP(SpriteMask2DComponent, rangeFront, Int32,
                                          "sprites with orderInLayer <= this are masked")),
    }, kComponentNoHash);

    // M94: 2D タイルマップ (TypeId=84、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変。
    // hash 対象 (sim 入力)。showCollision だけ描画専用
    RegisterComponent<TilemapComponent>("Tilemap", {
        MYE_JP("タイルマップ", MYE_FIELD(TilemapComponent, tilemap, AssetRef)),
        MYE_JP("衝突レイヤー", MYE_FIELD_TIP(TilemapComponent, layer, Int32, "collision layer 0..31")),
        MYE_JP("衝突マスク", MYE_FIELD_TIP(TilemapComponent, mask, UInt32, "layers this tilemap hits (bitmask)")),
        MYE_JP("摩擦", MYE_FIELD(TilemapComponent, friction, Float)),
        MYE_JP("物理マテリアル", MYE_FIELD(TilemapComponent, physMaterial, AssetRef)),
        MYE_JP("衝突を描く", MYE_FIELD_FLAGS(TilemapComponent, showCollision, Bool, kFieldNoHash)),
    });

    // M94o: 2D ライト (TypeId=85、末尾 append)。描画専用の **kComponentNoHash**。
    // points[16] は配列なので各要素を Float2 で登録する (Animator の params[16] と同じ)
    RegisterComponent<Light2DComponent>("Light2D", {
        MYE_JP("種類", MYE_FIELD_TIP(Light2DComponent, type, Int32, "0 = Global, 1 = Spot, 2 = Freeform, 3 = Sprite")),
        MYE_JP("色", MYE_FIELD(Light2DComponent, color, Color)),
        MYE_JP("強さ", MYE_FIELD_RANGE(Light2DComponent, intensity, Float, 0.0f, 16.0f)),
        MYE_JP("対象の層", MYE_FIELD_TIP(Light2DComponent, targetLayerMask, UInt32,
                                        "bit = sorting layer id; only sprites on these layers are lit")),
        MYE_JP("内側の半径", MYE_FIELD_TIP(Light2DComponent, innerRadius, Float, "Spot: no falloff inside this radius")),
        MYE_JP("外側の半径", MYE_FIELD_TIP(Light2DComponent, outerRadius, Float, "Spot: reaches 0 at this radius")),
        MYE_JP("内側の角度", MYE_FIELD_TIP(Light2DComponent, innerAngleDeg, Float, "Spot: full cone angle (deg)")),
        MYE_JP("外側の角度", MYE_FIELD_TIP(Light2DComponent, outerAngleDeg, Float,
                                          "Spot: full cone angle (deg); 360 = point light")),
        MYE_JP("減衰の指数", MYE_FIELD_TIP(Light2DComponent, falloff, Float, "Spot: radial falloff exponent (1 = linear)")),
        MYE_JP("頂点数", MYE_FIELD_RANGE(Light2DComponent, pointCount, Int32, 0, 16)),
        Light2DPointField(0, "point0", "頂点 0"),
        Light2DPointField(1, "point1", "頂点 1"),
        Light2DPointField(2, "point2", "頂点 2"),
        Light2DPointField(3, "point3", "頂点 3"),
        Light2DPointField(4, "point4", "頂点 4"),
        Light2DPointField(5, "point5", "頂点 5"),
        Light2DPointField(6, "point6", "頂点 6"),
        Light2DPointField(7, "point7", "頂点 7"),
        Light2DPointField(8, "point8", "頂点 8"),
        Light2DPointField(9, "point9", "頂点 9"),
        Light2DPointField(10, "point10", "頂点 10"),
        Light2DPointField(11, "point11", "頂点 11"),
        Light2DPointField(12, "point12", "頂点 12"),
        Light2DPointField(13, "point13", "頂点 13"),
        Light2DPointField(14, "point14", "頂点 14"),
        Light2DPointField(15, "point15", "頂点 15"),
        MYE_JP("外縁の幅", MYE_FIELD_TIP(Light2DComponent, falloffWidth, Float, "Freeform: edge gradient width (world units)")),
        MYE_JP("スプライト", MYE_FIELD(Light2DComponent, sprite, AssetRef)),
        MYE_JP("影", MYE_FIELD(Light2DComponent, shadows, Bool)),
        MYE_JP("影の強さ", MYE_FIELD_RANGE(Light2DComponent, shadowStrength, Float, 0.0f, 1.0f)),
        MYE_JP("法線マップの距離", MYE_FIELD(Light2DComponent, normalMapDistance, Float)),
    }, kComponentNoHash);

    // M94p: 2D シャドウキャスター (TypeId=86、末尾 append)。描画専用の **kComponentNoHash**
    RegisterComponent<ShadowCaster2DComponent>("ShadowCaster2D", {
        MYE_JP("形の出所", MYE_FIELD_TIP(ShadowCaster2DComponent, source, Int32, "0 = this entity's Collider, 1 = points")),
        MYE_JP("自分も影にする", MYE_FIELD_TIP(ShadowCaster2DComponent, selfShadow, Bool,
                                              "false = the inside of its own polygon stays lit")),
        MYE_JP("影を落とす", MYE_FIELD(ShadowCaster2DComponent, castsShadows, Bool)),
        MYE_JP("頂点数", MYE_FIELD_RANGE(ShadowCaster2DComponent, pointCount, Int32, 0, 16)),
        ShadowCaster2DPointField(0, "point0", "頂点 0"),
        ShadowCaster2DPointField(1, "point1", "頂点 1"),
        ShadowCaster2DPointField(2, "point2", "頂点 2"),
        ShadowCaster2DPointField(3, "point3", "頂点 3"),
        ShadowCaster2DPointField(4, "point4", "頂点 4"),
        ShadowCaster2DPointField(5, "point5", "頂点 5"),
        ShadowCaster2DPointField(6, "point6", "頂点 6"),
        ShadowCaster2DPointField(7, "point7", "頂点 7"),
        ShadowCaster2DPointField(8, "point8", "頂点 8"),
        ShadowCaster2DPointField(9, "point9", "頂点 9"),
        ShadowCaster2DPointField(10, "point10", "頂点 10"),
        ShadowCaster2DPointField(11, "point11", "頂点 11"),
        ShadowCaster2DPointField(12, "point12", "頂点 12"),
        ShadowCaster2DPointField(13, "point13", "頂点 13"),
        ShadowCaster2DPointField(14, "point14", "頂点 14"),
        ShadowCaster2DPointField(15, "point15", "頂点 15"),
    }, kComponentNoHash);

    // M94q: 2D 視差 (TypeId=87、末尾 append)。描画専用の **kComponentNoHash**
    RegisterComponent<Parallax2DComponent>("Parallax2D", {
        MYE_JP("係数", MYE_FIELD_TIP(Parallax2DComponent, factor, Float2, "0 = fixed to the camera, 1 = moves with the world")),
        MYE_JP("X を繰り返す", MYE_FIELD(Parallax2DComponent, repeatX, Bool)),
        MYE_JP("Y を繰り返す", MYE_FIELD(Parallax2DComponent, repeatY, Bool)),
        MYE_JP("繰り返しの間隔", MYE_FIELD_TIP(Parallax2DComponent, repeatSize, Float2, "0 = sprite size (world units)")),
    }, kComponentNoHash);
    // M94r: 2D 折れ線 / 多角形 (TypeId=88、末尾 append)。描画専用の **kComponentNoHash**
    RegisterComponent<Line2DComponent>("Line2D", {
        MYE_JP("頂点数", MYE_FIELD_RANGE(Line2DComponent, pointCount, Int32, 0, 32)),
        Line2DPointField(0, "point0", "頂点 0"),
        Line2DPointField(1, "point1", "頂点 1"),
        Line2DPointField(2, "point2", "頂点 2"),
        Line2DPointField(3, "point3", "頂点 3"),
        Line2DPointField(4, "point4", "頂点 4"),
        Line2DPointField(5, "point5", "頂点 5"),
        Line2DPointField(6, "point6", "頂点 6"),
        Line2DPointField(7, "point7", "頂点 7"),
        Line2DPointField(8, "point8", "頂点 8"),
        Line2DPointField(9, "point9", "頂点 9"),
        Line2DPointField(10, "point10", "頂点 10"),
        Line2DPointField(11, "point11", "頂点 11"),
        Line2DPointField(12, "point12", "頂点 12"),
        Line2DPointField(13, "point13", "頂点 13"),
        Line2DPointField(14, "point14", "頂点 14"),
        Line2DPointField(15, "point15", "頂点 15"),
        Line2DPointField(16, "point16", "頂点 16"),
        Line2DPointField(17, "point17", "頂点 17"),
        Line2DPointField(18, "point18", "頂点 18"),
        Line2DPointField(19, "point19", "頂点 19"),
        Line2DPointField(20, "point20", "頂点 20"),
        Line2DPointField(21, "point21", "頂点 21"),
        Line2DPointField(22, "point22", "頂点 22"),
        Line2DPointField(23, "point23", "頂点 23"),
        Line2DPointField(24, "point24", "頂点 24"),
        Line2DPointField(25, "point25", "頂点 25"),
        Line2DPointField(26, "point26", "頂点 26"),
        Line2DPointField(27, "point27", "頂点 27"),
        Line2DPointField(28, "point28", "頂点 28"),
        Line2DPointField(29, "point29", "頂点 29"),
        Line2DPointField(30, "point30", "頂点 30"),
        Line2DPointField(31, "point31", "頂点 31"),
        MYE_JP("幅", MYE_FIELD_TIP(Line2DComponent, width, Float, "stroke width (world units); 0 = no stroke")),
        MYE_JP("色", MYE_FIELD(Line2DComponent, color, Color)),
        MYE_JP("テクスチャ", MYE_FIELD_TIP(Line2DComponent, texture, AssetRef, "empty = white; stroke u = 0..1 along the line, fill uv = local position")),
        MYE_JP("閉じる", MYE_FIELD(Line2DComponent, loop, Bool)),
        MYE_JP("塗る", MYE_FIELD_TIP(Line2DComponent, fill, Bool, "fill the closed polygon (under the stroke)")),
        MYE_JP("ソート層", MYE_FIELD(Line2DComponent, sortingLayerId, Int32)),
        MYE_JP("層内の順序", MYE_FIELD(Line2DComponent, orderInLayer, Int32)),
    }, kComponentNoHash);
    // M94s: 2D スプライトシェイプ (TypeId=89、末尾 append)。点列が物理の入力になるので **hash 対象**
    // (kComponentNoHash を付けない)。profile は描画だけが引くが、シーンが指す資産としてフィールドの一部
    RegisterComponent<SpriteShape2DComponent>("SpriteShape2D", {
        MYE_JP("プロファイル", MYE_FIELD_TIP(SpriteShape2DComponent, profile, AssetRef, ".spriteshape.json: edge sprites by angle + fill")),
        MYE_JP("頂点数", MYE_FIELD_RANGE(SpriteShape2DComponent, pointCount, Int32, 0, 24)),
        SpriteShape2DPointField(0, "point0", "頂点 0"),
        SpriteShape2DPointField(1, "point1", "頂点 1"),
        SpriteShape2DPointField(2, "point2", "頂点 2"),
        SpriteShape2DPointField(3, "point3", "頂点 3"),
        SpriteShape2DPointField(4, "point4", "頂点 4"),
        SpriteShape2DPointField(5, "point5", "頂点 5"),
        SpriteShape2DPointField(6, "point6", "頂点 6"),
        SpriteShape2DPointField(7, "point7", "頂点 7"),
        SpriteShape2DPointField(8, "point8", "頂点 8"),
        SpriteShape2DPointField(9, "point9", "頂点 9"),
        SpriteShape2DPointField(10, "point10", "頂点 10"),
        SpriteShape2DPointField(11, "point11", "頂点 11"),
        SpriteShape2DPointField(12, "point12", "頂点 12"),
        SpriteShape2DPointField(13, "point13", "頂点 13"),
        SpriteShape2DPointField(14, "point14", "頂点 14"),
        SpriteShape2DPointField(15, "point15", "頂点 15"),
        SpriteShape2DPointField(16, "point16", "頂点 16"),
        SpriteShape2DPointField(17, "point17", "頂点 17"),
        SpriteShape2DPointField(18, "point18", "頂点 18"),
        SpriteShape2DPointField(19, "point19", "頂点 19"),
        SpriteShape2DPointField(20, "point20", "頂点 20"),
        SpriteShape2DPointField(21, "point21", "頂点 21"),
        SpriteShape2DPointField(22, "point22", "頂点 22"),
        SpriteShape2DPointField(23, "point23", "頂点 23"),
        MYE_JP("閉じる", MYE_FIELD_TIP(SpriteShape2DComponent, closed, Bool, "closed outline: the fill is drawn and the last point joins the first. Open outlines have their lit side on the left of travel")),
        MYE_JP("滑らか", MYE_FIELD_TIP(SpriteShape2DComponent, smooth, Bool, "Catmull-Rom spline through the points, 8 steps per span")),
        MYE_JP("コライダー", MYE_FIELD_TIP(SpriteShape2DComponent, collider, Bool, "supply the outline to physics as thin static boxes")),
        MYE_JP("一方通行", MYE_FIELD_TIP(SpriteShape2DComponent, oneWay, Bool, "with collider: only bodies landing from above are caught")),
        MYE_JP("ソート層", MYE_FIELD(SpriteShape2DComponent, sortingLayerId, Int32)),
        MYE_JP("層内の順序", MYE_FIELD(SpriteShape2DComponent, orderInLayer, Int32)),
    });
    // M94t: 2D エフェクター (TypeId=90、末尾 append)。力が物理の入力になるので **hash 対象**
    RegisterComponent<Effector2DComponent>("Effector2D", {
        MYE_JP("種類", MYE_FIELD_TIP(Effector2DComponent, type, Int32, "0 = Area, 1 = Surface, 2 = Buoyancy, 3 = Point")),
        MYE_JP("力", MYE_FIELD_TIP(Effector2DComponent, force, Float2, "Area: constant force (N, world XY)")),
        MYE_JP("面の速度", MYE_FIELD_TIP(Effector2DComponent, surfaceSpeed, Float, "Surface: speed of the contact surface (m/s) along local +X; needs a solid static / kinematic collider")),
        MYE_JP("流体密度", MYE_FIELD_TIP(Effector2DComponent, density, Float, "Buoyancy: fluid density (kg/m^3); the surface is the top of the collider bounds")),
        MYE_JP("水中抗力", MYE_FIELD_TIP(Effector2DComponent, drag, Float, "Buoyancy: linear drag scaled by the submerged fraction")),
        MYE_JP("引力", MYE_FIELD_TIP(Effector2DComponent, magnitude, Float, "Point: force toward the collider center (N); negative repels")),
        MYE_JP("マスクを使う", MYE_FIELD(Effector2DComponent, useMask, Bool)),
        MYE_JP("対象レイヤー", MYE_FIELD_TIP(Effector2DComponent, mask, UInt32, "layers affected when useMask is on (bitmask of Collider.layer)")),
    });
    // M94u: 2D グリッド A* エージェント (TypeId=91、末尾 append)。status と追従の状態が sim の出力なので **hash 対象**
    RegisterComponent<GridAgent2DComponent>("GridAgent2D", {
        MYE_JP("Tilemap", MYE_FIELD_TIP(GridAgent2DComponent, tilemap, EntityRef, "entity with the Tilemap this agent walks on")),
        MYE_JP("目的地", MYE_FIELD(GridAgent2DComponent, destination, Float3)),
        MYE_JP("目的地あり", MYE_FIELD(GridAgent2DComponent, hasDestination, Bool)),
        MYE_JP("速さ", MYE_FIELD_RANGE(GridAgent2DComponent, speed, Float, 0.0f, 50.0f)),
        MYE_JP("ジャンプの高さ (セル)", MYE_FIELD_TIP(GridAgent2DComponent, maxJumpHeight, Int32, "highest ledge the agent plans to jump up / down (cells); the CharacterController must be able to clear it with jumpSpeed")),
        MYE_JP("ジャンプの距離 (セル)", MYE_FIELD_TIP(GridAgent2DComponent, maxJumpLength, Int32, "widest gap the agent plans to jump across (cells)")),
        MYE_JP("ジャンプ速度", MYE_FIELD_TIP(GridAgent2DComponent, jumpSpeed, Float, "value written to CharacterController.jumpSpeed at the start of a jump edge (m/s)")),
        MYE_JP("再計画の間隔 (tick)", MYE_FIELD_TIP(GridAgent2DComponent, replanInterval, Int32, "re-plan every N ticks while following a path; 0 = only when the goal cell changes or a cell is reached")),
        MYE_JP("状態", MYE_FIELD_FLAGS(GridAgent2DComponent, status, Int32, kFieldReadOnly)),
        MYE_JP("次のセル X", MYE_FIELD_FLAGS(GridAgent2DComponent, nextCellX, Int32, kFieldReadOnly)),
        MYE_JP("次のセル Y", MYE_FIELD_FLAGS(GridAgent2DComponent, nextCellY, Int32, kFieldReadOnly)),
        MYE_FIELD_FLAGS(GridAgent2DComponent, hasPlan, Bool, kFieldHidden | kFieldReadOnly),
        MYE_FIELD_FLAGS(GridAgent2DComponent, planAge, Int32, kFieldHidden | kFieldReadOnly),
        MYE_FIELD_FLAGS(GridAgent2DComponent, goalCellX, Int32, kFieldHidden | kFieldReadOnly),
        MYE_FIELD_FLAGS(GridAgent2DComponent, goalCellY, Int32, kFieldHidden | kFieldReadOnly),
        MYE_FIELD_FLAGS(GridAgent2DComponent, stuckTicks, Int32, kFieldHidden | kFieldReadOnly),
        MYE_FIELD_FLAGS(GridAgent2DComponent, bestDistance, Float, kFieldHidden | kFieldReadOnly),
    });
    // M94v: 2D カメラ追従 (TypeId=92、末尾 append)。カメラの位置 (LocalTransform) を決める sim の入力なので **hash 対象**
    RegisterComponent<Camera2DFollowComponent>("Camera2DFollow", {
        MYE_JP("追従対象", MYE_FIELD_TIP(Camera2DFollowComponent, target, EntityRef, "entity the camera follows (its LocalTransform chain gives the world position)")),
        MYE_JP("オフセット", MYE_FIELD(Camera2DFollowComponent, offset, Float2)),
        MYE_JP("デッドゾーン", MYE_FIELD_TIP(Camera2DFollowComponent, deadZone, Float2, "half width / half height around the camera where the target can move without moving it; 0 = none")),
        MYE_JP("ダンピング", MYE_FIELD_TIP(Camera2DFollowComponent, damping, Float2, "fraction of the remaining distance covered per tick (0..1); 1 = snap")),
        MYE_JP("先読み X", MYE_FIELD_TIP(Camera2DFollowComponent, lookAheadX, Float, "distance added toward the target's horizontal velocity (Rigidbody, else CharacterController)")),
        MYE_JP("境界を使う", MYE_FIELD(Camera2DFollowComponent, useBounds, Bool)),
        MYE_JP("境界 最小", MYE_FIELD(Camera2DFollowComponent, boundsMin, Float2)),
        MYE_JP("境界 最大", MYE_FIELD(Camera2DFollowComponent, boundsMax, Float2)),
        MYE_JP("境界の Tilemap", MYE_FIELD_TIP(Camera2DFollowComponent, boundsFromTilemap, EntityRef, "when set (and Use Bounds is on) the bounds are the box around the non-empty cells of this Tilemap's collision layers")),
        MYE_JP("境界のアスペクト比", MYE_FIELD_TIP(Camera2DFollowComponent, boundsAspect, Float, "screen aspect used to keep the view inside the bounds (half width = orthoSize x this); the simulation never sees the real window size")),
    });
    // M94v: ピクセルパーフェクトカメラ (TypeId=93、末尾 append)。描画専用の **kComponentNoHash**
    RegisterComponent<PixelPerfectCamera2DComponent>("PixelPerfectCamera2D", {
        MYE_JP("アセットの PPU", MYE_FIELD_TIP(PixelPerfectCamera2DComponent, assetsPPU, Int32, "pixels per world unit of the sprites")),
        MYE_JP("基準解像度 X", MYE_FIELD(PixelPerfectCamera2DComponent, refResolutionX, Int32)),
        MYE_JP("基準解像度 Y", MYE_FIELD(PixelPerfectCamera2DComponent, refResolutionY, Int32)),
        MYE_JP("低解像度 RT に描く", MYE_FIELD_TIP(PixelPerfectCamera2DComponent, upscaleRT, Bool, "draw into a low-resolution render target and upscale by the integer zoom; TAA and FXAA are turned off")),
        MYE_JP("ピクセルスナップ", MYE_FIELD_TIP(PixelPerfectCamera2DComponent, pixelSnapping, Bool, "snap Sprite2D vertices and the camera to the 1 / PPU grid (render only)")),
    }, kComponentNoHash);
    // M94d: 手触りの発火 (TypeId=94、末尾 append。GitHub 側では 81)。新規 opt-in 型なので既存シーンのハッシュは不変
    static_assert(sizeof(FeelTriggerComponent) == 32, "FeelTriggerComponent: no implicit padding");
    RegisterComponent<FeelTriggerComponent>("FeelTrigger", {
        MYE_JP("手触り", MYE_FIELD_TIP(FeelTriggerComponent, feel, AssetRef, "the .feel.json preset played on contact")),
        MYE_JP("鳴らす最小の力積", MYE_FIELD_RANGE(FeelTriggerComponent, minImpulse, Float, 0.0f, 1000.0f)),
        MYE_JP("強さ 1 の力積", MYE_FIELD_RANGE(FeelTriggerComponent, fullImpulse, Float, 0.01f, 1000.0f)),
        MYE_JP("強さの上限", MYE_FIELD_RANGE(FeelTriggerComponent, maxIntensity, Float, 0.0f, 10.0f)),
        MYE_JP("間隔 (tick)", MYE_FIELD_RANGE(FeelTriggerComponent, cooldownTicks, Int32, 0.0f, 600.0f)),
        MYE_JP("残りの間隔 (tick)", MYE_FIELD_FLAGS(FeelTriggerComponent, cooldownLeft, Int32, kFieldReadOnly)),
    });

    // M94g: ばね追従 (TypeId=95、末尾 append。GitHub 側では 82)。新規 opt-in 型なので既存シーンのハッシュは不変
    static_assert(sizeof(SpringFollowComponent) == 48, "SpringFollowComponent: no implicit padding");
    RegisterComponent<SpringFollowComponent>("SpringFollow", {
        MYE_JP("追う相手", MYE_FIELD(SpringFollowComponent, target, EntityRef)),
        MYE_JP("ずらし (相手の空間)", MYE_FIELD(SpringFollowComponent, offset, Float3)),
        MYE_JP("位置の速さ (Hz)", MYE_FIELD_RANGE(SpringFollowComponent, frequencyHz, Float, 0.0f, 30.0f)),
        MYE_JP("減衰比", MYE_FIELD_RANGE(SpringFollowComponent, dampingRatio, Float, 0.0f, 4.0f)),
        MYE_JP("回転の速さ (Hz)", MYE_FIELD_RANGE(SpringFollowComponent, rotationFrequencyHz, Float, 0.0f, 30.0f)),
        MYE_JP("速度", MYE_FIELD_FLAGS(SpringFollowComponent, velocity, Float3, kFieldReadOnly)),
        MYE_JP("初期化済み", MYE_FIELD_FLAGS(SpringFollowComponent, initialized, UInt32, kFieldReadOnly)),
    });

    // M96: かき乱しフィールド (TypeId=96、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変。
    // 範囲外の値は sim が切った値で動く (Inspector のレンジはスライダの目安)
    static_assert(sizeof(DisturbanceFieldComponent) == 168, "DisturbanceFieldComponent: no implicit padding");
    RegisterComponent<DisturbanceFieldComponent>("DisturbanceField", {
        MYE_JP("形", MYE_FIELD_TIP(DisturbanceFieldComponent, shape, Int32, "0 = ground layer (a thin layer that creeps along the floor) / 1 = volume (3D smoke / fog; only the density channel is used, trail and ripple are ignored)")),
        MYE_JP("マス数 X", MYE_FIELD_TIP(DisturbanceFieldComponent, cellsX, Int32, "cells along X (2 to 512; at most 262144 cells in total). Changing it rebuilds the field at rest")),
        MYE_JP("マス数 Y", MYE_FIELD_TIP(DisturbanceFieldComponent, cellsY, Int32, "cells along Y (volume only; the ground layer is always 1). Suggested volume: 32 x 16 x 32 with 0.5 m cells")),
        MYE_JP("マス数 Z", MYE_FIELD_TIP(DisturbanceFieldComponent, cellsZ, Int32, "cells along Z (2 to 512)")),
        MYE_JP("マスの大きさ (m)", MYE_FIELD_RANGE(DisturbanceFieldComponent, cellSize, Float, 0.05f, 8.0f)),
        MYE_JP("層の厚さ (m)", MYE_FIELD_RANGE(DisturbanceFieldComponent, thickness, Float, 0.05f, 20.0f)),
        MYE_JP("チャネル", MYE_FIELD_TIP(DisturbanceFieldComponent, channels, UInt32, "bit flags: 1 = density (fog) / 2 = trail (snow, sand) / 4 = ripple (water) / 8 = mass (the fog's bulk: pushed fog piles up at the rim and gravity fills the hole again; ground layer only). The flow is always on. A volume uses the density bit only")),
        MYE_JP("静止時の濃さ", MYE_FIELD_RANGE(DisturbanceFieldComponent, restDensity, Float, 0.0f, 1.0f)),
        MYE_JP("濃さの残し率", MYE_FIELD_RANGE(DisturbanceFieldComponent, densityKeep, Float, 0.0f, 1.0f)),
        MYE_JP("流れの残し率", MYE_FIELD_RANGE(DisturbanceFieldComponent, velocityKeep, Float, 0.0f, 1.0f)),
        MYE_JP("跡の残し率", MYE_FIELD_RANGE(DisturbanceFieldComponent, trailKeep, Float, 0.0f, 1.0f)),
        MYE_JP("波紋の速さ (m/s)", MYE_FIELD_RANGE(DisturbanceFieldComponent, rippleSpeed, Float, 0.0f, 20.0f)),
        MYE_JP("波紋の残し率", MYE_FIELD_RANGE(DisturbanceFieldComponent, rippleKeep, Float, 0.0f, 1.0f)),
        MYE_JP("霧の消散係数 (1/m)", MYE_FIELD_RANGE(DisturbanceFieldComponent, fogDensity, Float, 0.0f, 20.0f)),
        MYE_JP("霧の色", MYE_FIELD(DisturbanceFieldComponent, fogColor, Float3)),
        MYE_JP("霧の明るさ", MYE_FIELD_RANGE(DisturbanceFieldComponent, fogBrightness, Float, 0.0f, 10.0f)),
        MYE_JP("霧に太陽光を当てる", MYE_FIELD_TIP(DisturbanceFieldComponent, fogSunLight, Bool, "light the fog with the directional light (no shadows: it also shines under trees). Works for the ground layer and Volumes")),
        MYE_JP("霧を局所ライトで照らす", MYE_FIELD_TIP(DisturbanceFieldComponent, fogLocalLights, Bool, "light the ground layer fog with point / spot lights (up to 8 lights, no shadows, costs GPU time). Ignored by Volumes: the froxel fog already has light beams and shadows")),
        MYE_JP("フロクセルを自動で回す", MYE_FIELD_TIP(DisturbanceFieldComponent, autoFroxel, Bool, "to draw the Volume fog, run the froxel pass automatically when the camera has it off (fog of the fields only: analytic fog and god rays are unchanged; about 7 MB of GPU memory and one inject pass). Turn it off to stop. Does not affect the ground layer")),
        MYE_JP("デバッグ描画", MYE_FIELD_TIP(DisturbanceFieldComponent, drawDebug, Bool, "draw the flow as arrows (every 4 cells) and the density as gray crosses while playing")),
        MYE_JP("圧力の反復回数", ::mye::FieldDesc{ .name = "pressureIterations", .type = ::mye::FieldType::Int32, .offset = static_cast<uint32_t>(offsetof(DisturbanceFieldComponent, pressureIterations)), .minVal = 0.0f, .maxVal = 64.0f, .tooltip = "Jacobi iterations that make the flow swirl instead of piling up (0 = off, more = more exact and slower). Changing it changes the result" }),
        MYE_JP("風の倍率", ::mye::FieldDesc{ .name = "windScale", .type = ::mye::FieldType::Float, .offset = static_cast<uint32_t>(offsetof(DisturbanceFieldComponent, windScale)), .minVal = 0.0f, .maxVal = 10.0f, .tooltip = "how strongly the PhysicsEnvironment wind (x, z) blows this field (0 = unaffected)" }),
        MYE_JP("浮力", MYE_FIELD_TIP(DisturbanceFieldComponent, buoyancy, Float, "volume only: upward acceleration [m/s^2] per unit of density above the rest density (dense smoke rises). 0 = no buoyancy")),
        MYE_JP("追従する相手", MYE_FIELD_TIP(DisturbanceFieldComponent, followTarget, EntityRef, "when set, the grid follows this entity in whole-cell steps (the field is fixed when empty). Cells that come into view start at rest")),
        MYE_JP("追従の余白 (マス)", ::mye::FieldDesc{ .name = "followMargin", .type = ::mye::FieldType::Int32, .offset = static_cast<uint32_t>(offsetof(DisturbanceFieldComponent, followMargin)), .minVal = 1.0f, .maxVal = 256.0f, .tooltip = "the grid shifts when the target is this many cells or more away from the grid center (1 to half the grid size)" }),
        MYE_JP("地形に沿う", MYE_FIELD_TIP(DisturbanceFieldComponent, followTerrain, Bool, "ground layer only (ignored by Volumes): the layer's bottom follows the terrain collider height per column, so fog creeps along hills. Heights are baked when the field is built (and for columns that come into view when following); moving the terrain later is not tracked. Changing it rebuilds the field at rest")),
        // 霧のノイズ (見た目だけ。sim と FieldSample は読まない)
        MYE_JP("ノイズの強さ", MYE_FIELD_TIP(DisturbanceFieldComponent, noiseStrength, Float, "procedural (fBm) noise on the fog density, 0 to 1 (0 = off). Looks only: the simulation and FieldSample ignore it. The average density stays the same; only blotches are added")),
        MYE_JP("ノイズの大きさ (m)", MYE_FIELD_RANGE(DisturbanceFieldComponent, noiseScale, Float, 0.1f, 100.0f)),
        MYE_JP("ノイズの重ね数", ::mye::FieldDesc{ .name = "noiseOctaves", .type = ::mye::FieldType::Int32, .offset = static_cast<uint32_t>(offsetof(DisturbanceFieldComponent, noiseOctaves)), .minVal = 1.0f, .maxVal = 6.0f, .tooltip = "octaves of the procedural noise (1 = soft blobs, more = finer detail, more GPU time)" }),
        MYE_JP("ノイズの変化の速さ", MYE_FIELD_TIP(DisturbanceFieldComponent, noiseEvolve, Float, "how fast the noise pattern changes shape [1/s] (0 = the pattern only drifts)")),
        MYE_JP("ノイズの流れ (m/s)", MYE_FIELD(DisturbanceFieldComponent, noiseScroll, Float3)),
        MYE_JP("マップノイズの強さ", MYE_FIELD_TIP(DisturbanceFieldComponent, noiseMapStrength, Float, "noise from a texture laid from above (R channel, read as linear), 0 to 1 (0 = off). Can be combined with the procedural noise")),
        MYE_JP("ノイズマップ", MYE_FIELD(DisturbanceFieldComponent, noiseMap, AssetRef)),
        MYE_JP("マップの大きさ (m)", MYE_FIELD_RANGE(DisturbanceFieldComponent, noiseMapScale, Float, 0.1f, 200.0f)),
        MYE_JP("マップの流れ (m/s)", MYE_FIELD(DisturbanceFieldComponent, noiseMapScroll, Float2)),
        MYE_JP("コライダーを無視", MYE_FIELD_TIP(DisturbanceFieldComponent, ignoreColliders, Bool, "mass channel only: when on, colliders (spheres, boxes, capsules, convex hulls and character controllers that reach into the layer) do not push the fog's bulk aside. Off (default): the fog is pushed out of every such collider, piles up around it and cannot flow back in. Meshes, terrain, 2D shapes and triggers never push")),
        MYE_JP("押しのけの余白 (m)", MYE_FIELD_TIP(DisturbanceFieldComponent, pushMargin, Float, "mass channel only: how far beyond a collider's shape the fog is pushed aside [m] (0 = exactly the shape, up to 4). A DisturbancePusher on the object overrides it")),
        MYE_JP("押しのけの強さ", MYE_FIELD_TIP(DisturbanceFieldComponent, pushStrength, Float, "mass channel only: how much of the fog a collider pushes out of its footprint, 0 to 1 (1 = empty, 0.5 = half stays, 0 = colliders do not push). A DisturbancePusher on the object overrides it")),
        MYE_JP("跡が埋まる速さ (嵩の重力)", ::mye::FieldDesc{ .name = "massGravity", .type = ::mye::FieldType::Float, .offset = static_cast<uint32_t>(offsetof(DisturbanceFieldComponent, massGravity)), .minVal = 0.0f, .maxVal = 0.0625f, .tooltip = "mass channel only: how fast the fog's bulk flows from high to low under gravity, filling holes that were pushed open (0 = holes stay open; up to 0.0625 per tick). Changing it changes the result" }),
    });

    // M96: かき乱しの源 (TypeId=97、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変
    static_assert(sizeof(DisturbanceSourceComponent) == 68, "DisturbanceSourceComponent: no implicit padding");
    RegisterComponent<DisturbanceSourceComponent>("DisturbanceSource", {
        MYE_JP("モード", MYE_FIELD_TIP(DisturbanceSourceComponent, mode, Int32, "0 = moving (follows the entity's own motion) / 1 = constant (a fixed blower such as a fan)")),
        MYE_JP("ずらし", MYE_FIELD(DisturbanceSourceComponent, offset, Float3)),
        MYE_JP("半径 (m)", MYE_FIELD_RANGE(DisturbanceSourceComponent, radius, Float, 0.0f, 20.0f)),
        MYE_JP("流れの強さ", MYE_FIELD_RANGE(DisturbanceSourceComponent, strength, Float, 0.0f, 1.0f)),
        MYE_JP("最大効果の速さ (m/s)", MYE_FIELD_RANGE(DisturbanceSourceComponent, fullSpeed, Float, 0.0f, 50.0f)),
        MYE_JP("濃さの増減", MYE_FIELD_RANGE(DisturbanceSourceComponent, densityDelta, Float, -1.0f, 1.0f)),
        MYE_JP("跡の深さ", MYE_FIELD_RANGE(DisturbanceSourceComponent, trailDepth, Float, 0.0f, 1.0f)),
        MYE_JP("波紋の高さ (m)", MYE_FIELD_RANGE(DisturbanceSourceComponent, ripple, Float, -2.0f, 2.0f)),
        MYE_JP("定常の流れ", MYE_FIELD(DisturbanceSourceComponent, constantVelocity, Float3)),
        MYE_JP("前の位置", MYE_FIELD_FLAGS(DisturbanceSourceComponent, prevPos, Float3, kFieldReadOnly)),
        MYE_JP("前の位置が有効", MYE_FIELD_FLAGS(DisturbanceSourceComponent, prevValid, UInt32, kFieldReadOnly)),
    });

    // M96 の後の追補: 霧を押しのける (TypeId=98、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変
    static_assert(sizeof(DisturbancePusherComponent) == 8, "DisturbancePusherComponent: no implicit padding");
    RegisterComponent<DisturbancePusherComponent>("DisturbancePusher", {
        MYE_JP("押しのけの余白 (m)", MYE_FIELD_TIP(DisturbancePusherComponent, margin, Float, "how far beyond this object's collider the fog is pushed aside [m] (0 to 4). Replaces the field's pushMargin for this object")),
        MYE_JP("押しのけの強さ", MYE_FIELD_TIP(DisturbancePusherComponent, strength, Float, "how much of the fog this object pushes out of its footprint, 0 to 1 (1 = empty, 0 = this object does not push). Replaces the field's pushStrength for this object")),
    });

    // M97a: キャラクターの入力操作 (TypeId=99、末尾 append)。新規 opt-in 型なので既存シーンのハッシュは不変
    static_assert(sizeof(CharacterInputComponent) == 244, "CharacterInputComponent: no implicit padding");
    RegisterComponent<CharacterInputComponent>("CharacterInput", {
        MYE_JP("移動方式", MYE_FIELD_TIP(CharacterInputComponent, mode, Int32, "World Axes 3D: left/right moves along world X, forward/back along world Z. Camera Relative 3D: moves relative to the camera's facing and turns the body toward the movement. Side Scroll 2D: left/right only (use with a plane2D CharacterController)")),
        MYE_JP("プレイヤー番号", MYE_FIELD_TIP(CharacterInputComponent, playerIndex, Int32, "input lane (0 = keyboard + pad 0, n = pad n). An out-of-range lane gives no input")),
        MYE_JP("移動速度 (m/s)", MYE_FIELD_RANGE(CharacterInputComponent, moveSpeed, Float, 0.0f, 50.0f)),
        MYE_JP("ジャンプ初速 (m/s)", MYE_FIELD_RANGE(CharacterInputComponent, jumpSpeed, Float, 0.0f, 50.0f)),
        MYE_JP("旋回速度 (度/秒)", MYE_FIELD_TIP(CharacterInputComponent, turnSpeedDeg, Float, "Camera Relative 3D only: how fast the body turns toward the movement direction. 0 = never turn. Ignored while the entity has a parent")),
        MYE_JP("基準カメラ", MYE_FIELD_TIP(CharacterInputComponent, cameraEntity, EntityRef, "Camera Relative 3D only: the entity whose facing defines forward. Empty = the scene's primary camera")),
        MYE_JP("前進キー", MYE_FIELD_TIP(CharacterInputComponent, keyForward, Int32, "key that moves forward. Combined with the Move Y axis below; clear that axis name to use only this key")),
        MYE_JP("後退キー", MYE_FIELD_TIP(CharacterInputComponent, keyBack, Int32, "key that moves back. Combined with the Move Y axis below")),
        MYE_JP("左キー", MYE_FIELD_TIP(CharacterInputComponent, keyLeft, Int32, "key that moves left. Combined with the Move X axis below")),
        MYE_JP("右キー", MYE_FIELD_TIP(CharacterInputComponent, keyRight, Int32, "key that moves right. Combined with the Move X axis below")),
        MYE_JP("ジャンプキー", MYE_FIELD_TIP(CharacterInputComponent, keyJump, Int32, "key that jumps. Combined with the Jump action below")),
        MYE_JP("左右の軸名", MYE_FIELD_TIP(CharacterInputComponent, moveXAxis, String64, "axis name in assets/input/actions.json (Project Settings > Input) added to the left/right keys; this is where gamepad sticks come from. Empty = keys only")),
        MYE_JP("前後の軸名", MYE_FIELD_TIP(CharacterInputComponent, moveYAxis, String64, "axis name in assets/input/actions.json added to the forward/back keys. Empty = keys only")),
        MYE_JP("ジャンプのアクション名", MYE_FIELD_TIP(CharacterInputComponent, jumpAction, String64, "action name in assets/input/actions.json that also jumps (its bufferTicks gives jump buffering). Empty = key only")),
        MYE_JP("ジャンプキーの前回の状態", MYE_FIELD_FLAGS(CharacterInputComponent, jumpKeyWasDown, UInt32, kFieldReadOnly | kFieldHidden)),
    });

    // M99f: 描画のカリング設定 (TypeId=100、末尾 append)。描画専用の **kComponentNoHash**
    static_assert(sizeof(RenderCullingComponent) == 8, "RenderCullingComponent: no implicit padding");
    RegisterComponent<RenderCullingComponent>("RenderCulling", {
        MYE_JP("最大描画距離 (m)", ::mye::FieldDesc{ .name = "maxDrawDistance", .type = ::mye::FieldType::Float, .offset = static_cast<uint32_t>(offsetof(RenderCullingComponent, maxDrawDistance)), .minVal = 0.0f, .maxVal = 100000.0f, .tooltip = "meshes farther than this from the camera are not drawn, shadows included [m] (0 = no limit from this object; the tag and project distances still apply)" }),
        MYE_JP("画面サイズカリングの対象外", MYE_FIELD_TIP(RenderCullingComponent, exemptFromSizeCulling, Bool, "never dropped by screen-size culling, however small it looks. Distance culling still applies")),
    }, kComponentNoHash);

    // M101: カメラの持ち主 (TypeId=101、末尾 append)。描画専用の **kComponentNoHash**
    RegisterComponent<CameraOwnerComponent>("CameraOwner", {
        MYE_JP("レーン", MYE_FIELD_TIP(CameraOwnerComponent, lane, Int32, "this camera is a candidate only on the machine whose local player is this lane (online: each player sees their own camera). Cameras without CameraOwner are candidates everywhere. Negative = never")),
    }, kComponentNoHash);

    // M109: 描画グループ (TypeId=102、末尾 append)。描画専用の **kComponentNoHash**
    static_assert(sizeof(RenderGroupComponent) == 4, "RenderGroupComponent: no implicit padding");
    RegisterComponent<RenderGroupComponent>("RenderGroup", {
        MYE_JP("グループ", ::mye::FieldDesc{ .name = "mask", .type = ::mye::FieldType::UInt32, .offset = static_cast<uint32_t>(offsetof(RenderGroupComponent, mask)), .minVal = 0.0f, .maxVal = 255.0f, .tooltip = "render groups 1 to 8 (bit 0 = group 1). Used only to choose where a Look override applies; it never changes the simulation" }),
    }, kComponentNoHash);

    // M111g: UI の文字の書式 (TypeId=103、末尾 append)。描画専用の **kComponentNoHash**。UI 専用物の判定に
    // 載せる **kComponentUiAux** が必須 (無いと IsUiOnlyEntity が偽になり、UI がワールド追従に落ちて消える)
    static_assert(sizeof(UITextStyleComponent) == 88, "UITextStyleComponent: no implicit padding");
    RegisterComponent<UITextStyleComponent>("UITextStyle", {
        MYE_JP("フォント", MYE_FIELD_TIP(UITextStyleComponent, font, AssetRef, "font asset (.ttf / .ttc). Empty = the project's default font")),
        MYE_JP("太字", MYE_FIELD(UITextStyleComponent, bold, Bool)),
        MYE_JP("字間", MYE_FIELD_TIP(UITextStyleComponent, characterSpacing, Float, "extra space after each character, in 1/100 of the line height (negative = tighter)")),
        MYE_JP("行間", MYE_FIELD_TIP(UITextStyleComponent, lineSpacing, Float, "extra space between lines, in 1/100 of the line height (negative = tighter, the line advance never goes below 0)")),
        MYE_JP("縁取り", MYE_FIELD(UITextStyleComponent, outline, Bool)),
        MYE_JP("縁取りの色", MYE_FIELD(UITextStyleComponent, outlineColor, Color)),
        MYE_JP("縁取りの幅", MYE_FIELD_TIP(UITextStyleComponent, outlineWidth, Float, "canvas units. SDF text caps it at about 11% of the line height (fontScale x 1.1); the built-in 8x8 font has no cap")),
        MYE_JP("影", MYE_FIELD(UITextStyleComponent, shadow, Bool)),
        MYE_JP("影の色", MYE_FIELD(UITextStyleComponent, shadowColor, Color)),
        MYE_JP("影のずれ", MYE_FIELD_TIP(UITextStyleComponent, shadowOffset, Float2, "canvas units, y points down")),
        MYE_JP("影のぼかし", MYE_FIELD_RANGE(UITextStyleComponent, shadowSoftness, Float, 0.0f, 1.0f)),
        MYE_JP("自動サイズ", MYE_FIELD(UITextStyleComponent, autoSize, Bool)),
        MYE_JP("自動サイズの最小", MYE_FIELD_TIP(UITextStyleComponent, fontScaleMin, Float, "same unit as UIElement.fontScale")),
        MYE_JP("自動サイズの最大", MYE_FIELD_TIP(UITextStyleComponent, fontScaleMax, Float, "same unit as UIElement.fontScale")),
        MYE_JP("はみ出し", MYE_FIELD_TIP(UITextStyleComponent, overflow, Int32, "0 = overflow 1 = truncate 2 = ellipsis")),
        MYE_JP("リッチテキスト", MYE_FIELD_TIP(UITextStyleComponent, richText, Bool, "interpret <color> <b> <size> tags")),
    }, kComponentNoHash | kComponentUiAux);

    // M111k: InputField (TypeId=104、末尾 append)。★**ハッシュ対象** (入力した文字が sim の状態) + kComponentUiAux。
    // text / originalText は 256 バイト全部が畳まれる (終端より後ろは 0 に保つ。uiinput::AssignText)
    static_assert(sizeof(UIInputFieldComponent) == 600, "UIInputFieldComponent: no implicit padding");
    RegisterComponent<UIInputFieldComponent>("UIInputField", {
        MYE_JP("文字", MYE_FIELD_TIP(UIInputFieldComponent, text, String256, "the current value (UTF-8, at most 255 bytes)")),
        MYE_JP("編集開始時の文字", MYE_FIELD_TIP(UIInputFieldComponent, originalText, String256, "text when editing started. Escape restores it")),
        MYE_JP("文字の要素", MYE_FIELD_TIP(UIInputFieldComponent, textGraphic, EntityRef, "UIElement (text) that shows the value")),
        MYE_JP("プレースホルダ", MYE_FIELD_TIP(UIInputFieldComponent, placeholder, EntityRef, "UIElement shown only while the value is empty")),
        MYE_JP("キャレットの色", MYE_FIELD(UIInputFieldComponent, caretColor, Color)),
        MYE_JP("選択の色", MYE_FIELD(UIInputFieldComponent, selectionColor, Color)),
        MYE_JP("キャレットの幅", MYE_FIELD_TIP(UIInputFieldComponent, caretWidth, Float, "canvas units")),
        MYE_JP("キャレット", MYE_FIELD_TIP(UIInputFieldComponent, caret, Int32, "code point index (0 = before the first character)")),
        MYE_JP("選択の起点", MYE_FIELD_TIP(UIInputFieldComponent, selectionAnchor, Int32, "same as Caret = no selection")),
        MYE_JP("文字数の上限", MYE_FIELD_TIP(UIInputFieldComponent, characterLimit, Int32, "code points. 0 = no limit (the 255 byte limit always applies)")),
        MYE_JP("内容の種類", MYE_FIELD_TIP(UIInputFieldComponent, contentType, Int32, "0 = standard 1 = integer 2 = decimal 3 = alphanumeric 4 = password")),
        MYE_JP("行の種類", MYE_FIELD_TIP(UIInputFieldComponent, lineType, Int32, "0 = single line 1 = multi line (Enter submits) 2 = multi line (Enter inserts a new line)")),
        MYE_JP("リピートのキー", MYE_FIELD_FLAGS(UIInputFieldComponent, repeatKey, Int32, kFieldHidden)),
        MYE_JP("リピートの経過", MYE_FIELD_FLAGS(UIInputFieldComponent, repeatTicks, Int32, kFieldHidden)),
        MYE_JP("無操作の経過", MYE_FIELD_FLAGS(UIInputFieldComponent, idleTicks, Int32, kFieldHidden)),
        MYE_JP("編集中", MYE_FIELD(UIInputFieldComponent, editing, Bool)),
        MYE_JP("読み取り専用", MYE_FIELD(UIInputFieldComponent, readOnly, Bool)),
        MYE_JP("Escape で元に戻す", MYE_FIELD(UIInputFieldComponent, restoreOnEscape, Bool)),
    }, kComponentUiAux);

    // M111n: UI のイベント配線 (TypeId=105、末尾 append)。**kComponentNoHash** + kComponentUiAux。
    // 欄は件ごとに event{i} / target{i} / message{i} / value{i} (TwoBoneIK の chain{i}* と同じ平らな名前。Inspector は専用描画)
#define MYE_UIEV_FIELD(i, member, ftype, label, ...)                                                                  \
    ::mye::WithJp(::mye::FieldDesc{ .name = #member #i, .type = ::mye::FieldType::ftype,                              \
                                    .offset = static_cast<uint32_t>(offsetof(UIEventsComponent, bindings)            \
                                                                    + (i) * sizeof(UIEventsComponent::Binding)       \
                                                                    + offsetof(UIEventsComponent::Binding, member)), \
                                    __VA_ARGS__ },                                                                    \
                  "配線 " #i " の" label)
#define MYE_UIEV_BINDING(i)                                                                                           \
    MYE_UIEV_FIELD(i, event, Int32, "イベント", .tooltip = "0 = none, 1 = OnClick, 2 = OnValueChanged, 3 = OnSubmit, 4 = OnEndEdit"), \
    MYE_UIEV_FIELD(i, target, EntityRef, "呼び先", .tooltip = "entity whose scripts receive the message (none = this element)"), \
    MYE_UIEV_FIELD(i, message, String64, "メッセージ名", .tooltip = "name passed to OnMessage as MyeNameHash(name)"), \
    MYE_UIEV_FIELD(i, value, Int32, "引数", .tooltip = "fixed integer passed to OnMessage")
    static_assert(sizeof(UIEventsComponent) == 4 * 80 && kUIEventsMax == 4, "MYE_UIEV_BINDING の並びを kUIEventsMax に合わせる");
    RegisterComponent<UIEventsComponent>("UIEvents", {
        MYE_UIEV_BINDING(0), MYE_UIEV_BINDING(1), MYE_UIEV_BINDING(2), MYE_UIEV_BINDING(3),
    }, kComponentNoHash | kComponentUiAux);
#undef MYE_UIEV_BINDING
#undef MYE_UIEV_FIELD
}

} // namespace mye
