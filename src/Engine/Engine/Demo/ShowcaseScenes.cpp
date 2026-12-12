#include "Engine/Engine/Demo/ShowcaseScenes.h"

#include "Engine/Engine/Demo/DemoContent.h"

namespace mye {
namespace {

// 値を取らない組み立て関数を表の型へ合わせる
template <void (*Build)(EngineContext&)>
void BuildPlain(EngineContext& ctx, const ShowcaseOptions&)
{
    Build(ctx);
}

void BuildTerrain(EngineContext& ctx, const ShowcaseOptions& options)
{
    BuildTerrainShowcaseScene(ctx, options.terrainLodDistance, options.terrainSkirtDepth);
}

void BuildRenderBench(EngineContext& ctx, const ShowcaseOptions& options)
{
    BuildRenderBenchScene(ctx, options.renderBenchScale);
}

void BuildTwoD(EngineContext& ctx, const ShowcaseOptions& options)
{
    BuildTwoDShowcaseScene(ctx, options.twoDNight, options.twoDStress);
}

// ★並び順に意味がある (契約は ShowcaseScenes.h の PickShowcase)。
// ★cache\ の行はコードから毎回組む。保存先が専用なのは、Ctrl+S されても既定デモシーン (main.scene.json =
//   golden.rep の入力) を潰さないため。保存済みが残っているとロードする側へ落ちる
//   (shot_verify / replay_verify は撮影・記録の前に消している)
const ShowcaseDef kShowcases[] = {
    // M46i: コーネル箱。ブートシーンと別枠で、保存済みがあればそれを読み、無ければコードから組む
    { L"--rt-demo", true, L"scenes\\rt_showcase.scene.json", nullptr, &BuildPlain<&BuildRtShowcaseScene>, false },
    // M48g: 部位追従のリプレイ被覆シーン。版管理された唯一の正解は BuildPartsShowcaseScene (コード) 側
    { L"--parts-demo", false, L"cache\\parts_showcase.scene.json", nullptr, &BuildPlain<&BuildPartsShowcaseScene>,
      true },
    // M51j: ゲームフロー統合デモのタイトル。ファイルは EnsureFlowShowcaseScenes が assets\scenes\ に作る —
    // タイトル⇄ゲームの遷移が LoadScene("scenes/flow_*.scene.json") = assets 相対解決なので cache\ には置けない
    { L"--flow-demo", true, L"scenes\\flow_title.scene.json", &EnsureFlowShowcaseScenes, nullptr, true },
    { L"--local-demo", false, L"cache\\local_players.scene.json", nullptr, &BuildPlain<&BuildLocalPlayersScene>,
      false }, // M52g
    { L"--net-demo", false, L"cache\\net_duel.scene.json", nullptr, &BuildPlain<&BuildNetDuelScene>, false }, // M52i
    { L"--render-demo", false, L"cache\\render_showcase.scene.json", nullptr, &BuildPlain<&BuildRenderShowcaseScene>,
      false }, // M54a
    { L"--terrain-demo", false, L"cache\\terrain_showcase.scene.json", nullptr, &BuildTerrain, false }, // M58c / M58e
    { L"--physics-demo", false, L"cache\\physics_showcase.scene.json", nullptr,
      &BuildPlain<&BuildPhysicsShowcaseScene>, false }, // M59d
    { L"--joint-demo", false, L"cache\\joint_showcase.scene.json", nullptr, &BuildPlain<&BuildJointShowcaseScene>,
      false }, // M60i
    { L"--fog-demo", false, L"cache\\fog_showcase.scene.json", nullptr, &BuildPlain<&BuildFogShowcaseScene>,
      false }, // M57追補
    { L"--particle-demo", false, L"cache\\particle_showcase.scene.json", nullptr,
      &BuildPlain<&BuildParticleShowcaseScene>, false }, // M63a
    { L"--acoustic-demo", false, L"cache\\acoustic_showcase.scene.json", nullptr,
      &BuildPlain<&BuildAcousticShowcaseScene>, false }, // M65b
    { L"--ui-demo", false, L"cache\\ui_showcase.scene.json", nullptr, &BuildPlain<&BuildUiShowcaseScene>,
      false }, // M75c
    { L"--ui-text-demo", false, L"cache\\ui_text_showcase.scene.json", nullptr,
      &BuildPlain<&BuildUiTextShowcaseScene>, false }, // M111g
    { L"--modal-demo", false, L"cache\\modal_showcase.scene.json", nullptr,
      &BuildPlain<&BuildModalShowcaseScene>, false }, // M76f
    { L"--fracture-demo", false, L"cache\\fracture_showcase.scene.json", nullptr,
      &BuildPlain<&BuildFractureShowcaseScene>, false }, // M80f
    { L"--nav-demo", false, L"cache\\nav_showcase.scene.json", nullptr, &BuildPlain<&BuildNavShowcaseScene>,
      false }, // M82c
    { L"--perception-demo", false, L"cache\\perception_showcase.scene.json", nullptr,
      &BuildPlain<&BuildPerceptionShowcaseScene>, false }, // M83
    { L"--bt-demo", false, L"cache\\bt_showcase.scene.json", nullptr, &BuildPlain<&BuildBtShowcaseScene>,
      false }, // M85
    { L"--anim-demo", false, L"cache\\anim_showcase.scene.json", nullptr, &BuildPlain<&BuildAnimShowcaseScene>,
      false }, // M89b
    { L"--render-bench-demo", false, L"cache\\render_bench.scene.json", nullptr, &BuildRenderBench,
      false }, // M90a
    { L"--render-bench-unique-demo", false, L"cache\\render_bench_unique.scene.json", nullptr,
      &BuildPlain<&BuildRenderBenchUniqueScene>, false }, // M90f
    { L"--culling-demo", false, L"cache\\culling_showcase.scene.json", nullptr,
      &BuildPlain<&BuildCullingShowcaseScene>, false }, // M99c
    { L"--culling-distance-demo", false, L"cache\\culling_distance_showcase.scene.json", nullptr,
      &BuildPlain<&BuildCullingDistanceShowcaseScene>, false }, // M99f
    { L"--culling-2d-demo", false, L"cache\\culling_2d_showcase.scene.json", nullptr,
      &BuildPlain<&BuildCulling2DShowcaseScene>, false }, // M99e
    { L"--compute-demo", false, L"cache\\compute_showcase.scene.json", nullptr, &BuildPlain<&BuildComputeShowcaseScene>,
      false }, // M91i
    { L"--2d-demo", false, L"cache\\2d_showcase.scene.json", nullptr, &BuildTwoD, false }, // M94w
    { L"--feel-demo", false, L"cache\\feel_showcase.scene.json", nullptr, &BuildPlain<&BuildFeelShowcaseScene>,
      false }, // M94i
    { L"--field-demo", false, L"cache\\field_showcase.scene.json", nullptr, &BuildPlain<&BuildFieldShowcaseScene>,
      false }, // M96b
    { L"--fog-noise-demo", false, L"cache\\fog_noise_showcase.scene.json", nullptr,
      &BuildPlain<&BuildFogNoiseShowcaseScene>, false }, // M96 追補: 霧のノイズ (数値 / マップ) の見比べ
    { L"--fog-kick-demo", false, L"cache\\fog_kick_showcase.scene.json", nullptr,
      &BuildPlain<&BuildFogKickShowcaseScene>, false }, // M96 追補: 霧の嵩 (蹴って穴・縁・重力で埋まる)
};

} // namespace

const ShowcaseDef* FindShowcase(const std::wstring& flag, bool editor)
{
    for (const ShowcaseDef& s : kShowcases) {
        if (flag == s.flag && (editor || !s.editorOnly)) {
            return &s;
        }
    }
    return nullptr;
}

const ShowcaseDef* PickShowcase(const ShowcaseDef* current, const ShowcaseDef* candidate)
{
    if (current == nullptr) {
        return candidate;
    }
    if (candidate == nullptr) {
        return current;
    }
    return (candidate < current) ? candidate : current; // どちらも kShowcases の中 = ポインタの大小が表の位置
}

std::wstring ShowcaseScenePath(const ShowcaseDef& showcase, const std::wstring& assetsRoot)
{
    return showcase.inAssets ? assetsRoot + L"\\" + showcase.scenePath : std::wstring(showcase.scenePath);
}

std::vector<const ShowcaseDef*> ListShowcases()
{
    std::vector<const ShowcaseDef*> out;
    for (const ShowcaseDef& s : kShowcases) {
        out.push_back(&s);
    }
    return out;
}

} // namespace mye
