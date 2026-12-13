#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "Engine/Engine/Replay/WorldHasher.h"
#include "Engine/Platform/Input.h"

namespace mye {

class Scene;
class CpuParticleBackend;
class XpbdBackend;
class AcousticField;
class NavSystem;
class BehaviorTreeSystem;
class TilemapSystem;
class CollisionSystem;
class ScriptHost;
namespace compute {
class ComputeService;
class ComputeBufferStore;
}

// ワールドハッシュに畳む「ECS 外の sim 状態」の束 (WorldHasher の SimSources) を組む唯一の場所。
// ★record / verify / --hash-dump / タイムトラベルの自己検証 / ネットの開始ハッシュは全部ここを通す
//   (呼び出し側で手書きすると、項目を足したときに 1 か所だけ古いまま残る)
SimSources SimSourcesOf(Scene& scene, const CpuParticleBackend* particles, const XpbdBackend* xpbd,
                        const AcousticField* acoustic, const NavSystem* nav = nullptr,
                        const BehaviorTreeSystem* behaviorTree = nullptr,
                        const compute::ComputeBufferStore* computeState = nullptr,
                        const TilemapSystem* tilemap = nullptr);

// ComputeService の C++ 用ストア (State が sim 状態)。null なら nullptr。SimRefs::HashSources と TickRunner が使う
const compute::ComputeBufferStore* ComputeGameStoreOf(const compute::ComputeService* service);

// sim レーンのスナップショット (M52d)。ある tick の sim 状態を丸ごと保存し、後でビット同一に復元する共通部品。
// タイムトラベル (M52e) / クラッシュバンドル (M52f) / ロールバック (M52i) の 3 者がこの 1 個に乗る。
// 背景: docs/history/physics-replay.md「Replay/SimSnapshot.h / SimSnapshot.cpp」
//
// 対象は sim レーンだけ = record/verify がハッシュを撮っている範囲と同一:
//   World (全アーキタイプのカラム生バイト + レコード表 + freeIndices + ルート + RNG)
//   Scene (TimeControl / UI 対話状態 / PersistStore / nextFileId / sourcePath / override 表)
//   SessionLanes (M81b。Scene が持つので refs.scene から引く = SimRefs に別参照を足さない)
//   CpuParticleBackend の池 / XpbdBackend の池 / 音響の波スロット表 / TilemapSystem のセル書き換え表 (M94k) /
//   CollisionSystem の前 tick ペア / ScriptHost の Start 済み記録
//   EngineLoop の prevTickInput (アクション評価の pressed/released 判定に効く) と audioHandleSeq
// 対象外: C# (ManagedHost) レーン / GPU パーティクル / VfxRenderer トレイル / オーディオ /
//   TransformSystem の側テーブル (World::SnapshotRead が hierarchyDirty_ を立て、全件再計算に落ちる)。
// ★C# / GPU パーティクル / トレイルの Reset は呼び出し元の責務 (戻した後の見せ方は消費者ごとに違う)。
// ★撮れるのは「構造変更が空の tick 末」だけ (World::SnapshotWrite の MYE_CHECK)。
struct SimRefs {
    Scene* scene = nullptr;            // 必須 (World の所有者)
    CpuParticleBackend* particles = nullptr;
    // XPBD 変形体の池 (M60'b)。★ハッシュ (WorldHasher の SimSources) と対で撮る (3 点セット契約)
    XpbdBackend* xpbd = nullptr;
    // 音響の場 (M65a)。復元されるのは波スロット表だけ (占有グリッドも距離場も導出値)。
    // ★RestoreSimSnapshot は復元の最後に AcousticField::Invalidate() を呼ぶ —
    //   呼ばないと「戻した波」と「戻す前の距離場」が組み合わさり、再シムでだけ結果が変わる
    AcousticField* acoustic = nullptr;
    CollisionSystem* collision = nullptr;
    ScriptHost* scripts = nullptr;
    // kMaxPlayers 本のレーン配列の先頭 (M52g)。blob には常に kMaxPlayers 本ぶん書く
    InputSnapshot* prevTickInput = nullptr;
    // 再生ハンドルの採番カウンタ (M52e。EngineApiTable の PlaySound 系が ++ して script へ返す)。
    // ★ハッシュには入らないが、戻り値がスクリプト経由で sim 状態へ入りうる。
    //   巻き戻さないと、複数 tick の再シムで採番がずれて世界が割れる
    uint64_t* audioHandleSeq = nullptr;
    uint64_t* tickIndex = nullptr; // 撮影時に読み、復元時に書き戻す (null なら素通し)
    // M82c: NavMesh。復元されるのは Surface ごとの store の差し替え分・dtCrowd・スロット表で、ナビメッシュ本体は
    // .mnav から作り直す導出値。★RestoreSimSnapshot は World を差し替えた後に NavSystem::ApplySnapshot を呼ぶ
    // (Surface の .mnav を先に読み込んでから状態を当てる = 空の NavSystem へ復元しても次の Update が読み直さない)
    NavSystem* nav = nullptr;
    // M85: ビヘイビアツリーの実行状態 (ブラックボード・ノードごとの状態)。復元は World を差し替えた後
    // (BehaviorTreeComponent が残っているエンティティだけ表へ戻す)。ハッシュと対で撮る (3 点セット契約)
    BehaviorTreeSystem* behaviorTree = nullptr;
    // M91d: Compute.ForEach の State バッファ (C++ 用ストアのスロット表と中身)。復元は World を差し替えた後。
    // ハッシュと対で撮る (3 点セット契約)。Fx と C# 用ストアは入れない
    compute::ComputeService* compute = nullptr;
    // M94k: タイルの書き換え (override 表)。復元は World を差し替えた後。ハッシュと対で撮る (3 点セット契約)
    TilemapSystem* tilemap = nullptr;

    // この束で撮るワールドハッシュの源 (SimSourcesOf)。scene は非 null が前提
    SimSources HashSources() const
    {
        return SimSourcesOf(*scene, particles, xpbd, acoustic, nav, behaviorTree, ComputeGameStoreOf(compute), tilemap);
    }
};

// blob の形式版。.rep の版とは独立 — blob のレイアウトを変えたらここだけを上げる。
// 描画レーン専用の値や NoHash のコンポーネントでも、生バイトが World 節に載るので版は上がる。
// ★版は一致しか見ないので番号は飛ばしてよいが、同じ番号で別レイアウトの blob を作らない (v17 は欠番)。
// v21 までの版の一覧と理由: docs/history/physics-replay.md「Replay/SimSnapshot.h / SimSnapshot.cpp — blob の版」
// v22: 組込みコンポーネントの 0/1 int32 フィールドを bool 化 (World 節の生カラムサイズ変更)
// v23: WaterWaveComponent へ surfaceMaterial (M79e) と timeTicks (浮力と水面の時計) を末尾追加
// v24 (M81b): SES 節 (SessionLanes) を ACU 節の後・World 節の前に追加
// v25 (M82c): NAV 節 (NavSystem の差し替え分・dtCrowd・スロット表) を SES 節の後・World 節の前に追加。NavMeshAgent コンポーネント
// v26 (M82d): CharacterControllerComponent へ stepOffset、NavMeshSurfaceComponent へ autoCellSize (World 節のカラム生バイト)
// v27 (M82f): Nav 節の slots に stuck / noProgressTicks / bestRemaining、障害物に yaw。NavMeshObstacleComponent と Surface.drawObstacles (World 節のカラム生バイト)
// v28 (M82g): Nav 節の障害物にエリア (NavMeshModifier の塗り替え)。NavMeshModifierComponent と NavMeshAgentComponent.areaMask (World 節のカラム生バイト)
// v29 (M82h): Nav 節の slots に Link の渡り (linkPhase 以下)、store の状態に Off-Mesh Link。NavMeshLinkComponent / NavMeshAgentComponent.linkComplete・linkStart・linkEnd / Surface.drawLinks (World 節のカラム生バイト)
// v30 (M83a): AIPerceptionComponent / AIStimulusSourceComponent (World 節のカラム生バイト)
// v31 (M84c): NavMeshAgentComponent.navFilter (World 節のカラム生バイト)
// v32 (M84d): NavMeshAgentComponent の細かい制御 (isStopped 以下、World 節のカラム生バイト) と Nav 節の crowd に avoidancePriority
// v33 (M84e): NavMeshSurfaceComponent の Link の自動生成 (generateLinks 以下、World 節のカラム生バイト)。
//            生成した Link は store の Off-Mesh Link の一覧に入る (書式は v29 のまま)
// v34 (M85a): BT 節 (BehaviorTreeSystem の表) を NAV 節の後・World 節の前に追加。BehaviorTreeComponent (World 節のカラム生バイト)
// v35 (M85c): BT 節の各エンティティの末尾に、種類別の追加状態 (MoveTo / RotateTo の保存値など) の生バイト列を追加
// v36 (M85d): SearchArea の追加状態 (BtSearchAreaState = 起点・今の点・残り個数・段階) が BT 節の追加状態の生バイトに入る
// v37 (M85e): BT 節の末尾にイベントの配送待ち (BtEvent の列。0 件でも件数は書く)
// v38 (M85g): PatrolRouteComponent (World 節のカラム生バイト) と、Patrol の追加状態 (BtPatrolState = 次の点・向き・待ち・段階) が BT 節の追加状態の生バイトに入る
// v39 (M85h): BehaviorTreeComponent に Entity キーの初期値 4 組 (bbEntityKey / bbEntityValue。World 節のカラム生バイト)
// v40 (M89a): SkinnedMesh の末尾にポーズプログラム (poseLayerCount / poseClaim / poseLayers[8]。World 節のカラム生バイト)
// v41 (M89c): AnimatorControllerComponent の params が 4 → 16 個 (World 節のカラム生バイト)
// v42 (M89d): AnimatorControllerComponent の末尾にブレンドツリーの位相 (statePhase / transitionToPhase。World 節のカラム生バイト)
// v43 (M89f): SkinnedMesh のポーズプログラムの層に描画補間の欄 (prevTimeQ / stepQ。World 節のカラム生バイト)
// v44 (M89h): AnimatorControllerComponent の末尾にアニメイベントの stateEntered (World 節のカラム生バイト)
// v45 (M89j): AnimatorControllerComponent の末尾にルートモーション (rootMotionVelocity / applyRootMotion)、
//            SkinnedMesh の末尾に抜き取りの欄 (poseRootJoint / poseRootUp)。どちらも World 節のカラム生バイト
// v46 (M89k): AnimatorControllerComponent の末尾にルートモーションのヨー (rootMotionDeltaRotation)、
//            SkinnedMesh の末尾にひねりの抜き取り (poseRootYaw)。どちらも World 節のカラム生バイト
// v47 (M89l): TwoBoneIKComponent (TypeId 80) と、SkinnedMesh の末尾に IK の鎖 (poseIkCount / poseIk[4])。World 節のカラム生バイト
// v48 (M89m): TwoBoneIKComponent の末尾に足の接地の設定 (pelvisJoint / pelvisMaxDrop / groundProbe / groundLayerMask)、
//            SkinnedMesh の末尾に骨盤のずらし (poseIkPelvisJoint / poseIkPelvisOffset)。どちらも World 節のカラム生バイト
// v49 (M91d): CMP 節 (Compute.ForEach の State バッファ。スロット表・世代・持ち主・中身) を BT 節の後・World 節の前に追加
// v50 (M91k): CMP 節を State の表だけにした (Fx は入れない。State と Fx の採番を分けた。ADR-030 D29)
// v51 (M94a): RigidbodyComponent.plane2D と ColliderComponent.oneWay (World 節のカラム生バイト)
// v52 (M94b): CameraComponent に orthographic / orthoSize (World 節のカラム生バイト)
// v53 (M94d): Sprite2DComponent (TypeId 81、NoHash)。World 節のカラム生バイト
// v54 (M94f): SortingGroup2D / SpriteMask2D (TypeId 82 / 83、NoHash)。World 節のカラム生バイト
// v55 (M94i): CharacterControllerComponent へ 2D モード 7 欄 (World 節のカラム生バイト)
// v56 (M94j): TilemapComponent (TypeId 84、hash 対象)。World 節のカラム生バイト
// v57 (M94k): TM2D 節 (TilemapSystem の override 表) を CMP 節の後・World 節の前に追加
// v58 (M94o): Light2DComponent (TypeId 85、NoHash)。World 節のカラム生バイト
// v59 (M94p): ShadowCaster2DComponent (TypeId 86、NoHash)。World 節のカラム生バイト
// v60 (M94q): Parallax2DComponent (TypeId 87、NoHash)。World 節のカラム生バイト
// v61 (M94r): Line2DComponent (TypeId 88、NoHash)。World 節のカラム生バイト
// v62 (M94s): SpriteShape2DComponent (TypeId 89、hash 対象)。World 節のカラム生バイト
// v63 (M94t): Effector2DComponent (TypeId 90、hash 対象)。World 節のカラム生バイト
// v64 (M94u): GridAgent2DComponent (TypeId 91、hash 対象) と AIPerception の末尾に forwardAxis。World 節のカラム生バイト
// v65 (M94v): Camera2DFollowComponent (TypeId 92、hash 対象) と PixelPerfectCamera2DComponent (TypeId 93、NoHash)。World 節のカラム生バイト
// v66 (M95a): AnimatorControllerComponent の末尾に pauseTicks (hash 対象)。World 節のカラム生バイト
// v67 (M95b): CharacterControllerComponent の末尾に collideCharacters / pushPriority / reportContacts。World 節のカラム生バイト
// v68 (M95e): CharacterController / Rigidbody の末尾に useVerticalInput / verticalInput、SkinnedMesh::PoseLayer の末尾に rootMotionY。World 節のカラム生バイト
// v69 (合流、GitHub 側の手触りの v51): Scene 節に TimeControl のヒットストップ / 時限スローの 6 語、UI 状態の後ろに
//            再生中の手触り 16 件 (FeelState) と先行入力の窓 (InputBufferState、4 レーン × 32 本の生バイト)
// v70 (M96a): DFLD 節 (かき乱しフィールドのスロットと配送待ちのインパルス) を TM2D 節の後・World 節の前に追加。
//            DisturbanceFieldComponent / DisturbanceSourceComponent (TypeId 96 / 97、hash 対象)。World 節のカラム生バイト
// v71 (M96d): DisturbanceFieldComponent の末尾に pressureIterations / windScale。World 節のカラム生バイト
// v72 (M96g): DFLD 節のスロットに流れ Y (Volume のみ) を追加、DisturbanceFieldComponent の末尾に buoyancy。World 節のカラム生バイト
// v73 (M96i): DisturbanceFieldComponent の末尾に followTarget / followMargin (追従)。World 節のカラム生バイト。DFLD 節は不変
// v74 (M96k): ParticleEmitterComponent の末尾に fieldInfluence (descCache の生バイトが伸びる)
// v75 (M96j): DisturbanceFieldComponent の末尾に followTerrain、DFLD 節のスロットに列ごとの基準高さ columnBaseY (followTerrain の GroundLayer だけ)
// v76 (M96m): TerrainComponent (NoHash) の末尾に trailColor / trailStrength / trailBendDepth。World 節のカラム生バイト
// v77: DisturbanceFieldComponent の末尾に霧のノイズの欄 (noiseStrength 〜 noiseMapScroll、見た目だけ)。World 節のカラム生バイト
// v78: DFLD 節のスロットに霧の嵩 mass (嵩チャネルの場だけ)、DisturbanceFieldComponent の pad3 を massGravity に。World 節のカラム生バイト
// v79: DisturbanceFieldComponent の末尾に pushMargin / pushStrength、DisturbancePusherComponent (TypeId 98、hash 対象)。World 節のカラム生バイト
// v80 (M97a): CharacterInputComponent (TypeId 99、hash 対象)。World 節のカラム生バイト
// v81 (M89q): TwoBoneIKComponent の末尾に footMaxTilt (足首を地面の傾きに揃える上限)。World 節のカラム生バイト
// v82 (M99f): RenderCullingComponent (TypeId 100、NoHash)。World 節のカラム生バイト
// (M101 の CameraOwner = TypeId 101、M109 の RenderGroup = TypeId 102、M111g の UITextStyle = TypeId 103、M111k の UIInputField = TypeId 104、M111n の UIEvents = TypeId 105 は上げていない: 末尾に足した新しい型は、
//  持つ物が居ない限り World 節の 1 バイトも変えず、持つ blob は旧版が型 ID の範囲検査で拒否する)
inline constexpr uint32_t kSimSnapshotVersion = 82;

// 撮る: out を clear して blob を書く。成功で true。
// 節ごとの参照が null なら「空の節」を書くのでレイアウトは常に同じ
bool CaptureSimSnapshot(const SimRefs& refs, std::vector<std::byte>& out);

// 戻す: blob を検証してから一括で差し替える。失敗時は何も書き換えない。
// 唯一の例外: World を差し替えた後の Nav 節の適用 (.mnav の読み込みなど) は事前に検証できない。
// その失敗では false を返すが World は復元済みで、失敗した Surface だけが Failed (ナビゲーション無効) になる。
// ★呼び出し側は false を「巻き戻し失敗」として扱い、続けて再シムしてはいけない
// refs 側に無い節は読み捨てる = 撮影時より少ない構成へも戻せる
bool RestoreSimSnapshot(const SimRefs& refs, const std::byte* data, size_t size);

// blob 先頭のヘッダだけ読む (.rep 埋め込み blob の素性確認 / ログ用)
bool PeekSimSnapshotTick(const std::byte* data, size_t size, uint64_t& outTick);

// blob に入っている World RNG (state / inc) を読む。magic と版が現行でなければ false。
// ★World 節は blob の**最後**で、その末尾 16 バイトが RNG (CaptureSimSnapshot の並びに依存する。
//   SimSnapshotSelfTest が「撮った World の RNG と一致する」ことを固定している)。
// .rep ヘッダの rngState / rngInc との突き合わせ (ReplayPlayer::Load) に使う
bool PeekSimSnapshotWorldRng(const std::byte* data, size_t size, uint64_t& outState,
                             uint64_t& outInc);

} // namespace mye
