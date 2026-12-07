#pragma once
#include <d3d11.h>

#include <deque>
#include <string>
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Engine/Feel/FeelState.h"
#include "Engine/Engine/Rendering/CullingSettings.h"
#include "Engine/Engine/Rendering/DebugDraw.h"
#include "Engine/Engine/Rendering/LightSelection.h"
#include "Engine/Engine/Rendering/SkinPaletteCache.h"
#include "Engine/Engine/Rendering/SurfaceOverride.h" // M109: 表面の上書きの統計
#include "Engine/Engine/Rendering/Sprite2D/Sprite2DRenderer.h"
#include "Engine/Engine/RayTracing/RtScene.h"
#include "Engine/Engine/Scene/TagNames.h" // RtTagRules (タグによる RT の一括 ON/OFF)
#include "Engine/Engine/Rendering/TerrainSystem.h"
#include "Engine/Renderer/Passes/AcousticVolumePass.h"
#include "Engine/Renderer/Passes/DisturbanceFieldPass.h"
#include "Engine/Renderer/Passes/DisturbanceVolumePass.h"
#include "Engine/Renderer/Passes/EditorLinePass.h"
#include "Engine/Renderer/Passes/EnvMapBaker.h"
#include "Engine/Renderer/Passes/FroxelPass.h"
#include "Engine/Renderer/Passes/GroupMaskPass.h" // M109: ポストの物単位のマスク
#include "Engine/Renderer/Passes/NavFillPass.h"
#include "Engine/Renderer/PostFx/FxStackAsset.h" // M109: ビューごとの fxstack 文書
#include "Engine/Renderer/PostFx/PostProcess.h"
#include "Engine/Renderer/PostFx/ProjectEffectRunner.h" // M78c: fxstack 駆動ユーザーポスト
#include "Engine/Renderer/Compute/ProjectComputeRunner.h" // M78d: fxstack 駆動ユーザーコンピュート
#include "Engine/Renderer/RayTracing/RtPasses.h"
#include "Engine/Renderer/Pipeline/FrustumCull.h"
#include "Engine/Renderer/Pipeline/RenderTypes.h"
#include "Engine/Renderer/Passes/ShadowAtlas.h"
#include "Engine/Renderer/Passes/ShadowPass.h"
#include "Engine/Renderer/Passes/PixelPerfectBlitPass.h"
#include "Engine/Renderer/Pipeline/PixelPerfect2D.h"
#include "Engine/Renderer/Passes/Sprite2DPass.h"
#include "Engine/Renderer/Passes/SkyResolve.h" // FailedTextureLoad
#include "Engine/Renderer/Passes/TerrainPass.h"
#include "Engine/Renderer/Passes/WaterPass.h"
#include "Engine/Renderer/Mesh/MeshLod.h"
#include "Engine/Renderer/Mesh/SkinBounds.h"

namespace mye {

class World;
struct SkinnedMeshComponent;
struct SkinnedModel;
class GraphicsDevice;
class IRenderPath;
class ShaderManager;
class AcousticField;
class DisturbanceState;
class ParticleSystem;
class VfxRenderer;
class NavDebugView;
struct RenderResources;
struct Texture;
class TextureLibrary;
struct LookOverride; // LookOverride.h (M109)

// 描画中の同期遅延ロード (スカイ / LUT)。ロード済みならそれを返す。未ロードなら path を読むが、
// 同じ GUID・同じファイル更新時刻で前回失敗していれば読まずに null を返す (failed に失敗を記録する)。
// id は path の GUID (LoadFile が登録するキー)。ヘッドレス selftest 対象
Texture* LoadTextureRememberingFailure(TextureLibrary& textures, AssetID id, const std::wstring& path,
                                       bool srgb, FailedTextureLoad& failed);

// このフレームの描画先
struct FrameTarget {
    ID3D11RenderTargetView* rtv = nullptr;
    ID3D11DepthStencilView* dsv = nullptr;
    int width = 0;
    int height = 0;
    float clearColor[4] = { 0.08f, 0.09f, 0.11f, 1.0f };
    // ---- M42a: シーン深度 SRV 基盤 (末尾 append) ----
    // depthSRV/dsvReadOnly は dsv と同一テクスチャのビュー。null = 深度読み系効果を無効化 (AssetPreview 等)。
    // viewKey = ビュー別の前フレーム状態のキー: 0=保存なし 1=runtime バックバッファ 2=SceneView 3=GameView
    ID3D11ShaderResourceView* depthSRV = nullptr;
    ID3D11DepthStencilView* dsvReadOnly = nullptr;
    uint32_t viewKey = 0;
    // ---- M109 (末尾 append) ----
    // 非 null = このビューだけ、カメラの CameraPostFx と fxstack 文書の代わりに look を使う (LookOverride.h)。
    // null なら従来と完全に同一。viewKey 0 + cameraOverride と Lit 以外の Scene ビューでは無視される
    const LookOverride* look = nullptr;
    // このビューの時計 (view.viewFrameIndex = gTime とジッタ列) を、別の viewKey の描画通番へ揃える。
    // kNoClockView = 自分の viewKey の通番。左右比較 (Game ビュー) で、左 (viewKey 1) を右 (viewKey 3) に揃えるのに使う。
    // viewKey 1 を比較に使えるのは renderSceneToBackbuffer == false のエディタだけ (Runtime は viewKey 1 を
    // バックバッファに使う)。揃え先の通番はその viewKey の描画後に進むので、揃え先より先に描くこと
    static constexpr uint32_t kNoClockView = 0xFFFFFFFFu;
    uint32_t clockViewKey = kNoClockView;
};

// 背景: docs/history/engine-core.md「RenderSystem.h — 設定項目の背景」
//
// 描画補間 (M36b): 前 tick 末のワールド行列スナップショット。EngineLoop が tick 頭に採取し、
// Render が interpAlpha (= accumulator/fixedDt) で現在値と成分 lerp する。render-only (sim に干渉しない)
struct PrevWorldStore {
    std::vector<DirectX::XMFLOAT4X4> world;   // entity.index キー
    std::vector<uint32_t> generation;         // entity.generation + 1 (0 = 無効スロット)
    const DirectX::XMFLOAT4X4* Get(EntityID e) const
    {
        if (e.index >= world.size() || generation[e.index] != e.generation + 1) {
            return nullptr; // 未採取 / 破棄後の index 再利用 → 補間せず現在値
        }
        return &world[e.index];
    }
};

// M55c の PrevRenderWorldStore (前フレームに実際に描いた world 行列) は RenderTypes.h にある
// (RenderSelfTest が Renderer 層にあり、上位層を include できないため)

// エディタカメラ等でシーンカメラを上書きするためのビュー指定
struct CameraOverride {
    DirectX::XMFLOAT4X4 view = {};
    DirectX::XMFLOAT3 position = { 0, 0, 0 };
    float fovYDeg = 60.0f;
    float nearZ = 0.1f;
    float farZ = 1000.0f;
    int32_t debugViewMode = 0; // SceneView 表示モード (M40b): 0=Lit 1=Unlit 2=Wireframe
    // M55b: true = 呼び出し側が組んだ射影をそのまま使う (false = fovYDeg/nearZ/farZ から組む)
    bool hasProj = false;
    DirectX::XMFLOAT4X4 proj = {};
};

// 環境コンポーネント収集 (M29d): 最初 (entity.index 最小) の active な Skybox/Fog を
// view に反映する。無ければ view の既定値 (-1 = 無効) のまま。ヘッドレス selftest 対象。
void CollectEnvironment(World& world, RenderView& view);

// ECS から描画アイテムを収集し、ソートして RenderPath に提出する (spec 5.1 システム層 / 6.3)。
// カメラ: isPrimary の CameraComponent (無ければ最初のカメラ)。override 指定時はそれを優先。
// ライト: SelectLights でカリング + 決定論ソート + 上限本数に絞る (向き = エンティティの +Z)。
//   太陽は選別後の最初の平行光
class RenderSystem {
public:
    // 戻り値: カメラが見つかった (または override があった) か。
    // particles = シーン描画後に Forward 後段として重ねる (Deferred でも共通)。
    // vfx (M29c) = Sprite/Trail/TextMesh をメッシュ後・パーティクル前に重ねる
    //
    // M94v: 主カメラに PixelPerfectCamera2D があり zoom > 1 && upscaleRT なら、screenTarget ではなく
    // 低解像度 RT に全段を描き、最後に整数倍で screenTarget.rtv へ貼る (UI / ImGui は呼び出し側が後段でフル解像度に描く)
    bool Render(World& world, GraphicsDevice& device, IRenderPath& path, ShaderManager& shaders,
                RenderResources& resources, const FrameTarget& screenTarget,
                const CameraOverride* cameraOverride = nullptr,
                ParticleSystem* particles = nullptr, VfxRenderer* vfx = nullptr);

    // デバイス消失からの復旧 (M88)。遅延 Init のパス群・RT・フロクセル・IBL・ユーザーポスト等の
    // GPU オブジェクトを全部手放す。次の Render で必要なものから作り直される (履歴は初期状態から)
    void ReleaseGpu();

    // ポストプロセス設定 (M16)。config / エディタから書き換え可能。全ビューポート共通。
    PostProcess::Settings postFxSettings;
    bool enablePostFx = true; // false で HDR 配管を丸ごとバイパス (従来の直描き)
    bool enableShadows = true; // false で影を全部無効 (M17。CSM と局所アトラスの親スイッチ)
    // M54e: 局所ライト (スポット/点) の影だけを切る (enableShadows が親)。
    // false = GpuLight::shadowFaces が全部 0 = シェーダは影なしの式
    bool enableLocalShadows = true;
    bool enableSsao = true;    // SSAO (M38e、Deferred パスのみ効く)
    bool enableInstancing = true; // メッシュ GPU インスタンシング (M38f、A/B 比較用トグル)
    // GPU オクルージョンカリング (Deferred / Forward の不透明のみ。viewKey 0 は常に off)。
    // 描かれる画素は off と同じで、見えない物を GPU が描かないだけ。CLI は --no-occlusion
    bool enableOcclusionCulling = true;
    // 視錐台カリング。false でも判定は計算し、物を落とさないだけ (LOD・URO・地形・ライト選別・CSM のフィットは不変)。
    // 効くのはメッシュ・CPU パーティクルのプール・タイルマップのチャンク。地形は常に判定する。CLI は --no-frustum-culling
    bool enableFrustumCulling = true;
    // 距離・画面サイズのカリング (メッシュのみ。判定は後続サブ)。タグ別の距離は 0 = 設定なし
    bool enableDistanceCulling = true;
    bool enableSizeCulling = false;
    float cullMinScreenSize = kDefaultMinScreenSize;
    float cullDefaultMaxDrawDistance = 0.0f;
    float cullTagDistance[kCullingTagCount] = {};
    // 距離・画面サイズのカリングを Scene View (viewKey 2) にも掛ける。保存しないセッション限りの値 (既定 OFF)。
    // Runtime (1) と Game View (3) には常に掛かり、viewKey 0 には掛からない
    bool cullSceneView = false;
    // カリング用カメラの固定 (デバッグ。保存しない)。true にすると、各ビュー (viewKey 1..3) が次に描かれたときの
    // カメラを控え、そのビューの視錐台・距離・画面サイズの判定 (メッシュ・CPU / GPU パーティクル・トレイル・
    // ビルボード・デカール・2D) を控えで行う。描画・LOD・ライト選別・CSM・オクルージョン・地形は今のカメラのまま。
    // false で控えを捨てる。ResetRenderHistory では解除しない
    bool freezeCullCamera = false;
    // 落としたメッシュの AABB を理由別の色の線で重ねる (デバッグ。保存しない)。CLI は --cull-debug
    bool cullDebug = false;
    // 直近の Render で枠の上限 (4096) を超えて描かなかった箱の数 (メニューに表示する)
    int CullDebugOverflow() const { return cullDebugOverflow_; }
    // 設定をまとめて反映する (起動時の実効値)。オクルージョンの bool もここで入る
    void ApplyCullingSettings(const CullingSettings& settings);
    // M101: このマシンのレーン (NetLocalPlayer)。CameraOwner 付きのカメラはこのレーンのものだけ描く。
    // オフライン・リプレイは 0。描画だけが読む値で sim には入らない
    void SetViewLane(uint32_t lane) { viewLane_ = lane; }
    uint32_t ViewLane() const { return viewLane_; }
    // オクルージョンの統計の読み戻しで GPU を待つか。既定 true (selftest・決定的な撮影の counts を揃える)。
    // 対話の描画は EngineLoop が false にする
    bool occlusionStatsWait = true;
    // メッシュ LOD (.meta で段を作ったモデルだけに効く)。lodBias > 1 で詳細な段を長く使う。
    // lodForcedStage: -1 = 自動 / 0.. = その段 (無ければ最も粗い段)。デバッグ・A/B 用。CLI は --lod-bias / --lod-force
    float lodBias = 1.0f;
    int lodForcedStage = -1;
    // アニメの距離間引き (URO、描画専用)。画面で小さいスキンはパレットを数 tick に 1 回だけ作り直す。
    // 近いキャラ・ラグドール・クロスフェード中は毎 tick。CLI は --no-uro
    bool enableAnimUro = true;
    // 描画が見る sim の tick 番号 (EngineLoop が毎フレーム設定する)。URO の更新 tick の出所で、
    // 実時間・描画フレーム数は使わない = 決定的撮影で同じ絵になる。前に戻ったら描画の履歴を捨てる
    uint64_t simTick = 0;
    // 描画の履歴 (LOD の段・パレットのキャッシュ) を捨てる。シーン切り替え・巻き戻し・デバイス消失の後に呼ぶ
    void ResetRenderHistory();
    // 1 つの viewKey (1..3) の前フレームの記録 (LOD の段・画面サイズカリング・描画した world 行列・前 viewProj) だけを捨てる。
    // 左右比較が viewKey 1 を使い始めるとき、前回の比較の残りを引き継がせないために呼ぶ。範囲外は何もしない。
    // TAA・自動露出などの履歴は描画通番の連続で判定されるので、ここでは触らない
    void ResetViewHistory(uint32_t viewKey);

    // 描画補間 (M36b)。EngineLoop が毎フレーム設定する。1.0 = 補間なし (従来描画)。
    // 対象はカメラ + メッシュ収集のワールド行列 (パーティクル/スプライト/UI は対象外)
    float interpAlpha = 1.0f;
    const PrevWorldStore* prevWorld = nullptr;
    // M94c: 手触りの描画専用の出力 (EngineLoop がフレームごとに EvaluateFeel の結果を設定する)。
    // シーンカメラ経路だけに掛かる — CameraOverride (Scene View・ベンチ・プレビュー) には掛けない
    FeelFrameOutput feel;
    // 水面のエディタプレビュー [秒]。Edit 中はシミュレーションが進まず水面の時計 (WaterWave.timeTicks)
    // も止まるので、エディタの「水面プレビュー」がオンの間だけここに経過秒を足して水面を動かす。
    // 描画専用 (ワールドの状態にもシーン保存にも触れない)。Runtime と Play 中は常に 0
    float waterPreviewSeconds = 0.0f;

    // M94v: 直近のゲームカメラの描画 (cameraOverride 無し) で使ったピクセルパーフェクトの有効値。
    // valid = 主カメラが PixelPerfectCamera2D を持っていた。Inspector が GameView の寸法基準の値を表示するのに読む
    bool lastPixelPerfectValid = false;
    pixelperfect2d::Result lastPixelPerfect;

    // ワールド追従 UI (uilayout): 直近の Render() が解決したカメラの view×projNoJitter (補間済み・ジッタ無し)。
    // 呼び出し側は自分の Render() の直後に読む
    bool lastCamValid = false;
    DirectX::XMFLOAT4X4 lastViewProjNoJitter = {};

    // M58c: 地形アセットの解決に使う assets\ の絶対パス (EngineLoop が設定)。
    // 空 = 地形を 1 枚も収集しない (AssetPreviewCache の RenderSystem は空のまま)
    std::wstring assetsRoot;

    // スクリプトの DebugDrawLine (v7、M37)。EngineLoop が接続。非 null かつ非空で
    // ポスプロ解決後の LDR 目標へ、深度テスト付きの線として定数の色のまま重ねる
    const std::vector<DebugLineCmd>* debugLines = nullptr;

    // M82e: ナビメッシュの表示 (半透明の塗り + 輪郭線)。EngineLoop が接続し、描画フレームごとに
    // 更新する (sim の tick とは無関係なので、編集中の SceneView にも出る)。null / 空なら何も呼ばない
    const NavDebugView* navView = nullptr;

    // M46b: レイトレのデバッグ表示 (Deferred のみ)。0 = off、値の意味は RenderTypes.h の rtDebugMode の凡例が正本。
    // BVH の構築と転送は、これが非 0 か RT のレーン (GI / 影 / 反射) のどれかが有効なときに走る
    int rtDebugMode = 0;
    // M46c: GI を撃つ内部解像度の倍率 / 二次光線のバウンス数 / 乱数をフレームで進めない (撮影の決定性)
    float rtResolutionScale = 0.5f;
    int rtBounces = 1;
    bool rtFreezeSeed = false;
    bool rtTemporal = true; // M46d: テンポラル蓄積。false = 1spp 生のまま (A/B 用)
    bool rtSvgf = true;     // M46e: SVGF 空間フィルタ。rtTemporal=false では動かない (幾何バッファが副産物)
    // M46f〜h: RT の 3 レーン (Deferred のみ)。全部 false かつ rtDebugMode==0 なら BVH の構築も転送も走らない
    bool enableRtGi = false;     // 拡散環境項 (IBL irradiance / 定数アンビエント) をレイトレ GI で置き換える
    bool enableRtShadow = false; // 平行光の CSM サンプルをレイトレの可視率で置き換える
    bool enableRtRefl = false;   // スペキュラ環境項を置き換える。roughness > kRtReflMaxRoughness の面は IBL のまま
    // タグによる RT の一括 ON/OFF 規則。物ごとの判定は ResolveRtScope (RtScope.h): 個別設定 → この規則 → 既定 OFF。
    // 出所は project_settings.json の "rayTracingTags" (EngineLoop が起動時に読む)、CLI の --rt-receiver-tags /
    // --rt-scene-tags (ON 規則の上書き)、エディタの RT メニュー
    RtTagRules rtTagRules;
    // M67d: ReSTIR 反射 (--rt-restir)。RT 反射が前提。false = 絵は ReSTIR 導入前とビット一致。
    // rtdebug::NeedsRestir のモードでは RenderSystem が強制的に立てる (実効状態は RtRestirEffective)
    bool rtReflRestir = false;
    // M67d: 再利用の強さ。非永続 (チューニング UI が実行中に書き換えるだけ)
    RtReflRestirParams rtReflRestirParams;
    // M55b: TAA 用カメラジッタの振幅 (サブピクセル単位。1.0 = ±0.5 画素、0 = ジッタだけ止める)。
    // ジッタ列は viewKey 別の描画通番から引く (実時間に依存しない)。
    // ★ジッタが載るのは RenderView::taaEnabled != 0 のビューだけ (TAA off = 従来とビット一致の絵)
    float jitterAmplitude = 1.0f;
    int velocityDebugMode = 0; // M55c: velocity バッファ (GBuffer RT4) の可視化。0 = off。Deferred のみ
    // M56c: HZB の可視化。0 = off / N = ミップ N-1。Deferred のみ。0 なら組みもしない (enableSsr でも組まれる)
    int hzbDebugMip = 0;
    // --hzb-debug-max: hzbDebugMip の表示を min-Z ではなくオクルージョン用 max-Z にし、
    // GPU 判定で隠れた物の AABB も重ねる (Deferred / Forward)。hzbDebugMip != 0 のときだけ効く
    bool hzbDebugMax = false;
    // M56d: SSR。Deferred のみ。シーンカメラに CameraPostFx があればそちらの ssrOn が勝つ。HZB も一緒に組まれる
    bool enableSsr = false;
    // M56f: 焼き上がったローカル反射プローブ束への非所有ポインタ (実体は ProbeBaker)。null = プローブ無し。
    // 埋めるのは所有者 (EditorApp / EngineLoop)。AssetPreviewCache の RenderSystem は埋めない。
    // ★束を破棄する前に必ず nullptr へ戻す
    const ReflectionProbeSet* reflectionProbes = nullptr;

    // ---- M57b/M57c: フロクセル・ボリュメトリック (--froxel) ----
    // 既定 off。on のあいだだけ 3D テクスチャを確保する。
    // シーンカメラに CameraPostFx があればそちらの froxelOn が勝つ (SceneView のエディタカメラは常にこの値)
    bool enableFroxel = false;
    FroxelSettings froxelSettings;
    // --froxel-dump N: そのビューの N 回目の描画 (viewKey 毎の描画通番) で全セルを読み戻して統計をログへ。
    // 負値 = 何もしない。完全同期経路なので調査専用
    int froxelDumpFrame = -1;

    // ---- M65d: 音響の残光ボリューム ----
    // sim が焼いた残光への非所有ポインタ (実体は EngineLoop が持つ AcousticField)。null = 従来と同じ絵。
    // 埋めるのは所有者 (EngineLoop)。AssetPreviewCache の RenderSystem は埋めない。
    // ★実体を壊す前に必ず nullptr へ戻す
    const AcousticField* acousticField = nullptr;
    float acousticIntensity = 1.0f; // 合成の強さ。0 = 転送はするが絵には出ない
    // --acoustic-dump N: N 回目の描画で 3D テクスチャを読み戻し、CPU 側の残光配列とバイト単位で照合する。
    // 負値 = 何もしない。RowPitch / DepthPitch の取り違えを捕まえる唯一の網。調査専用
    int acousticDumpFrame = -1;
    bool acousticFront = true; // 「描画だけ円」: false = 見通しビットを転送せず、残光だけの絵に戻す

    // ---- M96: かき乱しフィールド (2D 層の霧) ----
    // ★sim が持つ場の状態への**非所有ポインタ**と、その状態を持つシーンの World (Scene が所有)。
    //   disturbanceWorld == null (繋がっていない) なら場は描かない = 従来と完全に同じ絵。
    //   render に渡された World が disturbanceWorld と違うとき (アクター編集など) は状態を読まず、
    //   その World の場を静止状態の定数として描く。
    //   ★**AssetPreviewCache の RenderSystem はここを埋めない** ので、サムネイルに場の霧は出ない。
    //   ★実体 (Scene) を壊す前に必ず nullptr へ戻すこと
    const DisturbanceState* disturbance = nullptr;
    const World* disturbanceWorld = nullptr;

    // M44d: ポストプロセス解決の GPU 時間 (直近の Resolve、ProfilerWindow 表示用)
    float PostFxGpuMs() const { return postFx_.ResolveGpuMs(); }
    // M56c: HZB を組んだ GPU 時間 (パスが持つ計測を Render 直後に写したもの)
    float HzbGpuMs() const { return hzbGpuMs_; }
    // M56d: SSR (シーン色のコピー + 階層 Z トレース + 加算合成) の GPU 時間。同上
    float SsrGpuMs() const { return ssrGpuMs_; }
    // M90a: 不透明の本描画 (Deferred の GBuffer / Forward の不透明メッシュ、どちらも地形込み) と、
    // Render 1 回 (影・本描画・ポスト・パーティクルまで) の GPU 時間。同上の規約
    float GbufferGpuMs() const { return gbufferGpuMs_; }
    float ForwardOpaqueGpuMs() const { return forwardOpaqueGpuMs_; }
    // 不透明の本描画 (Deferred の GBuffer) の命令を積む CPU 時間 [ms]、直近 32 回の平均
    float GbufferCpuMs() const { return gbufferCpuMs_; }
    // CollectDrawables の CPU 時間 [ms]。直近 32 回の平均 (参考値。ゲートにしない)
    struct CullCpuMs {
        float total = 0.0f;   // CollectDrawables 全体 (地形・デカール・水面・スキンのパレットも含む)
        float stage1 = 0.0f;  // 直列: メッシュ候補の収集
        float stage2 = 0.0f;  // 並列: LOD / URO / viewZ / 視錐台判定
        float frustum = 0.0f; // 視錐台判定だけの時間。cullTimingProbe が true のときだけ測る
        float stage3 = 0.0f;  // 直列: 可視候補のキュー化
    };
    CullCpuMs CullCpuTimes() const;
    // true のとき stage2 の後に視錐台判定だけの並列パスを捨て結果で 1 回走らせて frustum を測る
    // (出力には触れない。--render-stats-dump の run だけが立てる)
    bool cullTimingProbe = false;
    // GPU オクルージョンの判定 + max-Z ピラミッド構築 (フェーズ 1/2 の描画は GBuffer 側に入る)
    float OcclusionGpuMs() const { return occlusionGpuMs_; }
    float FrameGpuMs() const { return frameTimer_.Milliseconds(); }
    // 各パスの GPU 時間を prof::ReportGpu へ申告する (フレームに 1 回、描画の後で呼ぶ)。
    // 「今フレームに走ったか」の判定はここ 1 か所に置く — GpuTimer は走らなかったフレームも
    // 前回値を返すので、表示側が有効条件を知らないと古い値を現在値として出してしまう
    void ReportGpuTimings() const;
    // M46b: レイトレの統計 (ProfilerWindow 表示用)
    float RtDebugGpuMs() const { return rtPasses_.DebugGpuMs(); }
    float RtGiGpuMs() const { return rtPasses_.GiGpuMs(); }
    float RtTemporalGpuMs() const { return rtPasses_.TemporalGpuMs(); }
    float RtSvgfGpuMs() const { return rtPasses_.SvgfGpuMs(); }
    float RtShadowGpuMs() const { return rtPasses_.ShadowGpuMs(); }
    float RtShadowFilterGpuMs() const { return rtPasses_.ShadowFilterGpuMs(); }
    float RtReflGpuMs() const { return rtPasses_.ReflGpuMs(); }
    float RtReflDenoiseGpuMs() const { return rtPasses_.ReflDenoiseGpuMs(); }
    // M67d: ReSTIR の 2 パス目。off のときは 0 (Begin/End を 1 度も呼ばないため)
    float RtRestirGpuMs() const { return rtPasses_.RestirGpuMs(); }
    // M67h: ReSTIR が実際に走っているか (デバッグ 12 / 14 はトグルが off でも強制的に立てる)。
    // ★実効状態の判定はここ 1 本。rtReflRestir / rtDebugMode を直接読む別の経路を作らない
    bool RtRestirEffective() const
    {
        return rtReflRestir || rtdebug::NeedsRestir(rtDebugMode);
    }
    float RtBuildCpuMs() const { return rtScene_.BuildCpuMs(); }
    int RtInstanceCount() const { return rtScene_.InstanceCount(); }
    int RtTriangleCount() const { return rtScene_.TriangleCount(); }
    // M54d: 影の統計 (ProfilerWindow 表示用)。csm = 平行光 3 カスケード、
    // atlas = 局所ライトのタイル。tiles が 0 = 影を投げる局所ライトが 1 本も居ない
    float ShadowCsmGpuMs() const { return shadowPass_.GpuMs(); }
    float ShadowAtlasGpuMs() const { return shadowAtlas_.GpuMs(); }
    int ShadowAtlasTiles() const { return shadowAtlas_.DrawnTiles(); }
    int ShadowAtlasDraws() const { return shadowAtlas_.DrawCalls(); }
    int ShadowAtlasCulledDraws() const { return shadowAtlas_.CulledDraws(); }
    int ShadowAtlasCulledFaces() const { return shadowAtlasFaceCulled_; }
    // M57b/M57c: フロクセル各パスの GPU 時間とグリッド規模 (ProfilerWindow 表示用)。
    // cells が 0 = ボリュームをまだ確保していない (= 一度も注入していない)
    float FroxelInjectGpuMs() const { return froxelPass_.InjectGpuMs(); }
    float FroxelTemporalGpuMs() const { return froxelPass_.TemporalGpuMs(); }
    float FroxelIntegrateGpuMs() const { return froxelPass_.IntegrateGpuMs(); }
    int FroxelCellCount() const { return froxelPass_.CellCount(); }
    // 直近フレームで履歴を混ぜられたか (0 = 初フレーム / 通番が飛んだ / テンポラル off)
    bool FroxelHistoryValid() const { return froxelPass_.LastHistoryValid(); }
    float FroxelSliceJitter() const { return froxelPass_.LastSliceJitter(); }
    // M65d: 残光ボリュームの統計 (ProfilerWindow 表示用)。cells が 0 = まだ 1 度も転送していない。
    // ms が 0 = 通番が同じで転送を省いたフレームでありうる
    float AcousticUploadMs() const { return acousticPass_.LastUploadMs(); }
    int AcousticCellCount() const { return acousticPass_.CellCount(); }
    // 直近フレームに SRV を光パスへ供給できたか (= 残光が実際に絵へ載る状態か)
    bool AcousticSupplied() const { return acousticSupplied_; }

    // M54b: 直近フレームのライト選別結果 (カリング + 決定論ソート + 上限)。
    // shadowSlot は M54c のシャドウアトラス (Render のアトラス割当) が読む
    LightSelection lightSelection;
    // M109: 直近の Render の view.viewFrameIndex (clockViewKey の効果を SelfTest が確かめる。描画専用)
    uint32_t LastViewFrameIndex() const { return lastViewFrameIndex_; }
    // M109: グローバル設定 (postFxSettings / SSR / フロクセル) と同じ見た目の CameraPostFx。
    // CameraPostFx の無いカメラの試しの初期値に使う (付けた瞬間に絵が跳ばない)
    CameraPostFxComponent LookBaselinePostFx() const;
    // M109: 直近の Render で表面の上書きがしたこと (描画専用。窓の「対象数」と SelfTest が読む)
    const SurfaceOverrideStats& LastSurfaceOverrideStats() const { return surfaceOverrideStats_; }
    // ビュー別 (viewKey 0..3) の直近の描画の表面の上書き。ルック窓は Game ビュー (3) の値を読む。
    // Scene ビューのルック表示が後に描いても Game ビューの数字は変わらない
    const SurfaceOverrideStats& SurfaceOverrideStatsOf(uint32_t viewKey) const
    {
        return surfaceOverrideStatsByView_[viewKey < 4 ? viewKey : 0];
    }
    // M109 sub-03: グループマスクパスの実行回数 (累計) と、直近のマスクに描いたアイテム数 (うちスキン)。SelfTest 用
    uint64_t GroupMaskPassRuns() const { return groupMaskPass_.RunCount(); }
    int LastGroupMaskDrawCount() const { return groupMaskPass_.LastDrawCount(); }
    int LastGroupMaskSkinnedDrawCount() const { return groupMaskPass_.LastSkinnedDrawCount(); }
    // M58c: 地形の統計 (ProfilerWindow / 手動確認用)。検査したチャンク総数と可視数
    uint32_t TerrainChunkCount() const { return terrainSystem_.LastChunkCount(); }
    uint32_t TerrainVisibleCount() const { return terrainSystem_.LastVisibleCount(); }
    // M58f のブラシがハイトマップを焼き直したら呼ぶ (次フレームで組み直る)
    void InvalidateTerrain() { terrainSystem_.Clear(); }

private:
    // ---- Render の段 (Render が上から呼ぶ順)。段をまたぐ値は FrameContext (.cpp で定義) で受け渡す ----
    struct FrameContext;
    void BeginView(GraphicsDevice& device, ShaderManager& shaders, const FrameTarget& target, FrameContext& f);
    void ResolveCamera(World& world, const CameraOverride* cameraOverride, FrameContext& f);
    // M109: このビューのカメラが参照する fxstack を、アイテム収集より前に 1 回だけ解決する (読み込みはここだけ)。
    // 結果は f.fxDoc (表面の上書きの収集と、ユーザーポストへの反映が読む)
    void ResolveFxStack(World& world, RenderResources& resources, const FrameTarget& target,
                        const CameraOverride* cameraOverride, FrameContext& f);
    void DecideTaaAndFroxel(IRenderPath& path, const FrameTarget& target, FrameContext& f);
    void CollectLights(World& world, FrameContext& f);
    void CollectDrawables(World& world, RenderResources& resources, const FrameTarget& target, FrameContext& f);
    void RenderCascadeShadows(World& world, GraphicsDevice& device, ShaderManager& shaders,
                              RenderResources& resources, FrameContext& f);
    // ---- スキンのパレット: 直列で必要数を数えてエントリを確保 → 並列で評価 → 直列でキューへ ----
    struct PaletteJob;
    // 直列。スキン 1 体のパレットのエントリを返す。キャッシュに使えるものがあればそれ (reused を数える)、
    // 無ければエントリを確保して評価を jobs に積む。uroScreenSize = 画面での大きさ (URO の間隔の出所)
    SkinPaletteCache::Entry* AcquireSkinPalette(World& world, EntityID e, const SkinnedMeshComponent& sm,
                                                const SkinnedModel& model, float uroScreenSize,
                                                std::vector<PaletteJob>& jobs, int& reused);
    // jobs を並列に評価する (出力は互いに素なエントリ)。ボーン数超過の WARN はここ (直列) で出す
    void RunPaletteJobs(World& world, std::vector<PaletteJob>& jobs);
    void AllocateShadowAtlas(World& world, GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources,
                             FrameContext& f);
    void PrepareEnvironment(World& world, GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources,
                            const FrameTarget& target, FrameContext& f);
    void UpdateRtScene(GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources,
                       const FrameTarget& target, FrameContext& f);
    void UpdateFroxel(GraphicsDevice& device, ShaderManager& shaders, const FrameTarget& target, FrameContext& f);
    void UpdateAcousticVolume(GraphicsDevice& device, const FrameTarget& target, FrameContext& f);
    void UpdateDisturbanceField(World& world, GraphicsDevice& device, RenderResources& resources, FrameContext& f);
    void UpdateDisturbanceVolumes(World& world, GraphicsDevice& device, RenderResources& resources,
                                  FrameContext& f); // M96g: Volume (3D)
    void DrawParticlesAndVfx(World& world, GraphicsDevice& device, ShaderManager& shaders,
                             RenderResources& resources, const CameraOverride* cameraOverride,
                             ParticleSystem* particles, VfxRenderer* vfx, FrameContext& f);
    void DrawDebugOverlay(GraphicsDevice& device, ShaderManager& shaders, const FrameTarget& target, FrameContext& f);
    void ResolvePost(World& world, GraphicsDevice& device, ShaderManager& shaders, RenderResources& resources,
                     IRenderPath& path, const FrameTarget& target, const CameraOverride* cameraOverride,
                     FrameContext& f);

    // M54d: 面カリング (シーン AABB と交差しない点光源の面) で描画を省いた枚数。
    // 統計専用 — 枠自体は連番を崩さないために確保したまま (クリア値 = 影なし)
    int shadowAtlasFaceCulled_ = 0;
    // M54d: タイル割当ログの既出セット (lightLogSeen_ と同じ理由・同じ方式)
    uint64_t shadowLogSeen_[8] = {};
    int shadowLogSeenCount_ = 0;
    // M54b: ライト選別ログの既出セット (描画専用)。出たことのある組み合わせを覚えて 1 回ずつだけ出す
    uint64_t lightLogSeen_[8] = {};
    int lightLogSeenCount_ = 0;
    // M56c/d: HZB / SSR の GPU 時間。パス側 (DeferredPath) の計測を Render 直後に写す。
    // 複数ビューを描くフレームでは最後に描いたビューの値が残る (PostFxGpuMs と同じ規約)
    float hzbGpuMs_ = 0.0f;
    float ssrGpuMs_ = 0.0f;
    // M90a: 同上 (パス側の計測を写す) と、Render 全体の計測
    float gbufferGpuMs_ = 0.0f;
    float forwardOpaqueGpuMs_ = 0.0f;
    float gbufferCpuMs_ = 0.0f;
    // CullCpuMs の直近 kCullCpuWindow 回の標本 (リング)
    static constexpr int kCullCpuWindow = 32;
    CullCpuMs cullCpuSamples_[kCullCpuWindow] = {};
    int cullCpuCount_ = 0;
    int cullCpuNext_ = 0;
    size_t cullProbeSink_ = 0; // cullTimingProbe の判定結果の総和 (最適化で判定が消えないための受け皿)
    float occlusionGpuMs_ = 0.0f;
    GpuTimer frameTimer_;
    bool frameTimerInit_ = false; // 遅延 Init 済みか (ReleaseGpu で戻す)

    RenderQueue queue_;     // フレーム毎に再利用 (アロケーション回避)
    PostProcess postFx_;    // HDR 中間 + トーンマップ (遅延 Init)
    ShadowPass shadowPass_; // 平行光シャドウマップ (遅延 Init)
    // 以下 3 つは使われるまで確保しない (AssetPreview の別 RenderSystem にまで払わせない)
    ShadowAtlas shadowAtlas_;         // M54c: 局所ライトの影 (4096^2 R32 = 64MB)
    FroxelPass froxelPass_;           // M57b: フロクセルの注入パス
    AcousticVolumePass acousticPass_; // M65d: 音響の残光ボリューム
    // M96: かき乱しフィールドの 2D 層のテクスチャ配列。場が現れるまで 1 バイトも確保しない
    DisturbanceFieldPass disturbancePass_;
    DisturbanceVolumePass disturbanceVolumePass_; // M96g
    bool groundFogBound_ = false; // 今の描画で地面の霧を PS へ張ったか (描画の最後に剥がす)
    bool acousticSupplied_ = false; // 直近フレームで SRV を供給できたか (統計表示用)
    EditorLinePass linePass_; // DebugDrawLine 用 (v7、遅延 Init)
    NavFillPass navFillPass_; // ナビメッシュの塗り (M82e、遅延 Init)
    Sprite2DRenderer sprite2dRenderer_; // Sprite2D の収集とソート (M94)
    Sprite2DPass sprite2dPass_;         // Sprite2D の描画 (遅延 Init。Sprite2D が現れるまで 1 バイトも確保しない)
    // M94v: ピクセルパーフェクトカメラの低解像度 RT と整数倍拡大。専用に持つ (PostProcess::Acquire の LRU に
    // 入れると他のサイズを追い出す)。PixelPerfectCamera2D が現れるまで 1 バイトも確保しない
    RenderTexture pixelPerfectRt_;
    PixelPerfectBlitPass pixelPerfectBlit_;
    bool pixelPerfectLogged_ = false; // TAA / FXAA を止めたログを出したか
    EnvMapBaker envBaker_;    // IBL 環境マップ (M38c、lazy ベイク + キャッシュ)
    // スキンメッシュのボーンパレット (M18)。ビュー間で共有するキャッシュ (RenderItem.bones はエントリを指す。
    // エントリのアドレスは Render の間だけ有効)
    SkinPaletteCache skinPaletteCache_;
    uint64_t lastSimTick_ = 0;
    // offscreenCasters_ と同じ並びの、画面での大きさ (スキンの URO 用。スキン以外は使わない)
    std::vector<float> offscreenScreenSize_;
    // kMaxBones 超過の切り捨てを警告済みのスキンモデル AssetID (毎フレーム WARN を出さないため)
    std::vector<uint64_t> boneOverflowWarned_;
    // スキンの保守的 AABB (視錐台カリング用)。(モデル, メッシュ) ごとに最初に描くとき 1 回だけ計算する
    SkinBoundsCache skinBounds_;
    // ---- CSM のキャスター (カメラの視錐台で落とす前の全不透明)。収集 → カスケード別カリング → 描画 ----
    struct ShadowCaster {
        DirectX::XMFLOAT3 aabbMin = { 0.0f, 0.0f, 0.0f }; // ワールド AABB (bounded のときだけ有効)
        DirectX::XMFLOAT3 aabbMax = { 0.0f, 0.0f, 0.0f };
        int32_t queueIndex = -1;     // >= 0: 画面内。Sort 前の queue_.opaque の添字
        int32_t offscreenIndex = -1; // >= 0: 画面外。offscreenCasters_ の添字
        uint8_t bounded = 0;         // 0 = 箱が無い (水面プレート等)。全カスケードへ入れる
    };
    std::vector<ShadowCaster> shadowCasters_;
    std::vector<uint8_t> shadowCasterMask_;       // shadowCasters_ と同じ並び。bit c = カスケード c に入る
    std::vector<RenderItem> offscreenCasters_;  // 画面外のキャスター (スキンはカスケードに入ったときだけパレットを載せる)
    RenderQueue atlasQueue_; // シャドウアトラスへ渡す不透明キュー (画面内 + 画面外のキャスター)。画面外のキャスターがあるときだけ組む
    RenderQueue cascadeQueues_[ShadowPass::kCascades]; // カスケードごとの描画リスト (ShadowPass が読む)
    // M44d: viewKey (1=runtime/2=SceneView/3=GameView) 毎の前フレーム viewProj。
    // 初フレーム/リサイズは valid=false → モーションブラー 0 (viewKey=0 は保存しない)
    struct PrevViewProj {
        DirectX::XMFLOAT4X4 m = {};
        DirectX::XMFLOAT3 pos = { 0, 0, 0 }; // M46d: 再投影の深度照合に使うカメラ位置
        int w = 0;
        int h = 0;
        bool valid = false;
    };
    PrevViewProj prevVP_[4];
    // M46d: viewKey 毎の描画通番 (Render 1 回で 1 進む)。テンポラル蓄積が
    // 「前フレームも同じビューを描いたか」を判定するのに使う (RT の on/off で履歴が混ざらない)
    uint32_t viewSerial_[4] = {};
    bool froxelFieldOnly_[4] = {}; // viewKey 別に、直前の描画が場だけのモードだったか (入退出のログ用)
    // M55c: viewKey 毎の「前フレームに実際に描いた world 行列」(velocity の出所)。
    // viewKey==0 (AssetPreview) は履歴を持たない = velocity は常に 0
    PrevRenderWorldStore prevRender_[4];
    // メッシュ LOD の viewKey 毎の前フレームの段 (ヒステリシスの出所)。viewKey==0 は履歴を持たない
    LodHistory lodHistory_[4];
    // 画面サイズカリングの viewKey 毎の前フレームの結果 (1 = 落とした)。作りは lodHistory_ と同じ
    LodHistory sizeCullHistory_[4];
    // カリング用カメラの固定の控え (viewKey 別。freezeCullCamera が true の間だけ valid)
    struct CullFreezeSlot {
        bool valid = false;
        DirectX::XMFLOAT4X4 view = {};
        DirectX::XMFLOAT4X4 projNoJitter = {};
        DirectX::XMFLOAT3 cameraPos = { 0.0f, 0.0f, 0.0f };
        float proj22 = 0.0f;
        bool orthographic = false;
        Frustum frustum;
        DirectX::XMFLOAT3 corners[8] = {}; // 視錐台の 8 隅 (near 4 + far 4。線で描く用)
    };
    CullFreezeSlot cullFreeze_[4];
    // 落としたメッシュの枠 (cullDebug が true のときだけ CollectDrawables が埋め、同じ Render の線パスが読む)
    struct CullDebugBox {
        DirectX::XMFLOAT3 lo;
        DirectX::XMFLOAT3 hi;
        uint32_t rgba;
    };
    std::vector<CullDebugBox> cullDebugBoxes_;
    int cullDebugOverflow_ = 0;      // 上限を超えて描かなかった箱の数 (直近の Render)
    bool cullDebugOverflowLogged_ = false;
    // M46b: レイトレ (遅延 Init)。rtDebugMode が 0 で RT のレーンも全部無効のあいだは一切触らない
    RtScene rtScene_;
    RtPasses rtPasses_;
    std::vector<RtScene::InstanceDesc> rtInstances_; // フレーム毎に再構築
    uint32_t rtFrameCounter_ = 0; // 乱数列をフレームでずらすための描画専用カウンタ
    // M58c: 地形。TerrainSystem の結果を Renderer 層の型 (TerrainDrawList) へ写して RenderView から指す
    TerrainSystem terrainSystem_;
    std::vector<TerrainDrawItem> terrainScratch_; // フレーム毎の収集バッファ (再利用)
    TerrainDrawList terrainList_;                 // view.terrain が指す実体
    DecalDrawList decalList_; // M56a: デカール。view.decals が指す実体 (ECS から写すだけ)
    // 水面 (view.water が指す実体)
    WaterDrawData waterData_;
    // viewKey 毎の「前フレームに描いた水面の時刻」(サーフェス水面の速度エントリ = TAA の出所)。
    // 水面の時刻は tick 補間なのでフレームごとの進みは一定でなく、前 tick の値では代用できない
    float prevWaterTime_[4] = {};
    bool prevWaterTimeValid_[4] = {};
    // M78c/d: シーンカメラの fxStack から生成するユーザーポスト／コンピュートのランナー。viewKey 毎に持つ
    // (共有すると Scene View と Game View の同時表示で毎フレーム作り直しになり、フレームをまたいで積む CS の結果が消える)。
    // CameraOverride (エディタ視界) には適用しない (CameraPostFx と同じ規則)
    ProjectEffectRunner  projectEffectRunner_[4];
    ProjectComputeRunner projectComputeRunner_[4];
    // 同期遅延ロードに失敗したスカイ / LUT (壊れた画像を毎フレーム読み直さない)
    FailedTextureLoad    skyLoadFailed_;
    FailedTextureLoad    lutLoadFailed_;
    // 霧のノイズのマップ (M96)。2D 層 4 枚 + Volume 4 個の並び (どの場がどの番号かは描画ごとの並び)
    FailedTextureLoad    noiseMapLoadFailed_[8];
    // M109: viewKey 毎の fxstack 文書の写し。ResolveFxStack が FxStackLibrary (または LookOverride) から取り込み、
    // f.fxDoc がこれを指す (const 参照)。fxDocValid_ が false = 文書なし (fxStack 無し / 読めない / このビューは注入しない)。
    // fxMirrorIdentity_ = 写しの出所の識別値 (0 = 出所なし)、fxMirrorRevision_ = その版。どちらかが変わったときだけ取り込み直す
    FxStackAsset         fxDoc_[4];
    bool                 fxDocValid_[4] = {};
    uint64_t             fxMirrorIdentity_[4] = {};
    uint64_t             fxMirrorRevision_[4] = {};
    // 文書が変わったのに、まだユーザーポスト / コンピュートのランナーへ流していない (ResolvePost が流す)
    bool                 fxRunnerStale_[4] = {};
    uint64_t             surfaceOverrideSerial_[4] = {}; // viewKey 毎の描画通番 (派生マテリアルの Sweep の印)
    bool                 surfaceOverrideActive_[4] = {}; // 直前の描画で表面の上書きを掛けたか (止めたとき派生を捨てる)
    // M109 sub-03: ポストの物単位。グループ付きの有効なポストがあるビューでだけ ResolvePost が走らせる
    GroupMaskPass              groupMaskPass_;
    std::vector<GroupMaskItem> groupMaskItems_; // フレーム毎に再利用
    uint32_t             lastViewFrameIndex_ = 0;
    SurfaceOverrideStats surfaceOverrideStats_;           // 直近の描画の表面の上書き
    SurfaceOverrideStats surfaceOverrideStatsByView_[4];  // viewKey 別の直近の値 (ルック窓の対象数。上書きを掛けたビューだけ更新)
    uint32_t             viewLane_ = 0;               // M101: SetViewLane
};

} // namespace mye
