#include "Engine/Engine/Loop/TickRunner.h"
#include "Engine/Engine/Feel/FeelTriggerSystem.h"
#include "Engine/Engine/Feel/SpringFollowSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdio> // M93e: --debug-draw-log の行の整形
#include <filesystem>
#include <fstream>
#include <string>

#include "Engine/Core/Asset/AssetGuidResolver.h" // v8 PlayMusic の生クリップ経路 (GUID → 実パス)
#include "Engine/Core/Diagnostics/Check.h"
#include "Engine/Core/Ecs/Components.h"
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Core/Diagnostics/Profiler.h"
#include "Engine/Core/Util/Random.h"
#include "Engine/Core/Ecs/World.h"
#include "Engine/Engine/Animation/Animation.h"
#include "Engine/Engine/Animation/AnimatorController.h"
#include "Engine/Engine/Acoustic/AcousticDebugDraw.h"
#include "Engine/Engine/Disturbance/DisturbanceState.h"
#include "Engine/Engine/Acoustic/AcousticField.h"
#include "Engine/Engine/Acoustic/AgentSystem.h" // M65f: 敵の思考 (フェーズ 3.4 の後半)
#include "Engine/Engine/Navigation/GridNav2D.h" // M94u: 2D グリッド A*
#include "Engine/Engine/Rendering/Camera2DFollow.h" // M94v: 2D カメラ追従 (物理の後)
#include "Engine/Engine/Navigation/NavSystem.h" // M82b: ナビメッシュ (フェーズ 3.4 と 3.5 の間)
#include "Engine/Engine/Perception/PerceptionSystem.h" // M83: 知覚 (フェーズ 3.4a)
#include "Engine/Engine/AI/BehaviorTreeSystem.h" // M85: ビヘイビアツリー (フェーズ 3.4a2)
#include "Engine/Engine/Audio/Spatial/AcousticAudio.h" // ResolveWaveShotSound (鳴る波の音の選択)
#include "Engine/Engine/Audio/Playback/AudioMixer.h"
#include "Engine/Engine/Audio/Playback/AudioSourceSystem.h"
#include "Engine/Engine/Audio/Synth/ModalAudio.h" // M76f: CollectModalImpacts
#include "Engine/Engine/Audio/Playback/AudioSystem.h"
#include "Engine/Engine/Audio/Playback/SoundAsset.h"
#include "Engine/Engine/Physics/Rigid/CollisionSystem.h"
#include "Engine/Engine/Rendering/DebugDraw.h"
#include "Engine/Engine/Vfx/EffectSystem.h"
#include "Engine/Engine/Physics/Fracture/FractureSystem.h" // M80g: 接着の破断・塊の分離
#include "Engine/Engine/Animation/PartFollowSystem.h"
#include "Engine/Engine/Animation/TwoBoneIkSystem.h"
#include "Engine/Engine/Loop/CharacterInputSystem.h"
#include "Engine/Engine/Loop/PlayerInputSystem.h"
#include "Engine/Engine/Particles/ParticleSystem.h"
#include "Engine/Engine/Physics/Rigid/PhysicsDebugDraw.h"
#include "Engine/Engine/Physics/Rigid/PhysicsSystem.h"
#include "Engine/Engine/Physics/Xpbd/XpbdBackend.h" // M60'b: シーン遷移時の Reset 用
#include "Engine/Engine/Scene/Prefab.h"
#include "Engine/Engine/Tilemap/TilemapSystem.h" // M94k: タイルの破壊エフェクトと持ち主の掃除
#include "Engine/Engine/Compute/ComputeService.h" // M91c: tick 頭の負荷枠リセット
#include "Engine/Renderer/Compute/ComputeAbiRunner.h" // v21: シーン遷移で ABI バッファを回収
#include "Engine/Engine/Rendering/RenderSystem.h"
#include "Engine/Engine/Replay/Replay.h"
#include "Engine/Engine/Replay/SimSnapshot.h" // SimSourcesOf
#include "Engine/Engine/Replay/WorldHasher.h"
#include "Engine/Engine/Scene/SaveGame.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Engine/Scene/SceneSerializer.h"
#include "Engine/Engine/Script/ManagedHost.h"
#include "Engine/Engine/Script/ScriptHost.h"
#include "Engine/Engine/Animation/SkinningSystem.h"
#include "Engine/Engine/Scene/TransformSystem.h"
#include "Engine/Engine/Session/SessionTypes.h" // M81b: ApplySystemInput
#include "Engine/Engine/UI/UIEvents.h"      // M111n: UI のイベント配線の発火
#include "Engine/Engine/UI/UIInteraction.h" // M70c: UI 対話の評価 (スクリプト層より前)
#include "Engine/Engine/UI/UIWidgets.h"     // M75f: Toggle / Slider の値の更新
#include "Engine/Engine/Vfx/VfxRenderer.h"
#include "Engine/Platform/InputActions.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Device/GpuResources.h"

namespace mye {
namespace {

// スクリプトが積んだオーディオイベント 1 件を実際の発音へ流す (M45g)。
// ★必ずワールドハッシュの後に呼ぶ (決定論レーンの外)。rng は AudioSystem 側の専用ストリームで、
//   world.Rng() は使わない (hash 対象)
void ApplyScriptAudioEvent(const ScriptAudioEvent& e, World& world, AudioSystem& audio,
                           const SoundLibrary& sounds, AudioSourceSystem& sources, Pcg32& rng)
{
    switch (e.op) {
    case ScriptAudioOp::PlayOneShot:
    case ScriptAudioOp::PlayAtPoint: {
        const bool at = e.op == ScriptAudioOp::PlayAtPoint;
        const ResolvedSound rs = ResolveSoundKey(audio, sounds, e.key);
        if (!rs.Valid()) {
            // ★黙って無音にしない — 綴り間違いは「壊れている」と見分けが付かないため
            MYE_LOG_WARN("[audio] unknown sound key (hash %016llx) from script",
                         static_cast<unsigned long long>(e.key));
            break;
        }
        PlayDesc d;
        AudioSpatial spatial;
        bool spatialize = false;
        if (rs.asset != nullptr) {
            if (rs.asset->stream) {
                // stream = BGM として鳴らす (PreviewSound と同じ扱い。返したハンドルは無効のまま)
                SoundAsset a = *rs.asset;
                a.volume = std::clamp(a.volume * e.a, 0.0f, 1.0f);
                PlayMusicSound(audio, a, kMusicDefaultFadeSeconds);
                break;
            }
            const int index = PickVariationIndex(*rs.asset, rng.NextU32());
            if (index < 0) {
                break; // クリップが 1 つも割り当たっていないアセット
            }
            d = MakePlayDesc(*rs.asset, index, rng.Range(-1.0f, 1.0f), rng.Range(-1.0f, 1.0f),
                             audio);
            // スクリプト引数はアセット既定への乗算(コンポーネント上書きと同じ規約)
            d.volume = std::clamp(d.volume * e.a, 0.0f, 1.0f);
            d.pitch = std::clamp(d.pitch * e.b, 1.0f / AudioSystem::kMaxFreqRatio,
                                 AudioSystem::kMaxFreqRatio);
            spatial.spatialBlend = rs.asset->spatialBlend;
            spatial.minDistance = rs.asset->minDistance;
            spatial.maxDistance = rs.asset->maxDistance;
            spatial.rolloff = static_cast<int>(rs.asset->rolloff);
            spatial.dopplerScale = rs.asset->dopplerScale;
            spatial.reverbSend = rs.asset->reverbSend;
        } else {
            // 生クリップ (M19 からの PlaySound("beep") 経路)。アセットが無いので既定値
            d.clip = rs.clip;
            d.bus = audio.DefaultBus();
            d.volume = std::clamp(e.a, 0.0f, 1.0f);
            d.pitch = e.b;
            d.loop = e.i0 != 0;
        }
        if (at) {
            // PlaySoundAt は座標の明示指定なので、2D 設定の音でも 3D に載せる
            spatial.position = AudioVec3{ e.pos.x, e.pos.y, e.pos.z };
            spatial.velocity = {}; // 置き音なので静止 (ドップラーは掛からない)
            if (spatial.spatialBlend <= 0.0f) {
                spatial.spatialBlend = 1.0f;
            }
            spatial.pitch = d.pitch;
            spatialize = true;
        }
        d.tag = e.handle; // 後の tick から StopVoice / SetVoiceVolume で引けるようにする
        d.spatial = spatialize ? &spatial : nullptr;
        audio.Play(d);
        break;
    }
    case ScriptAudioOp::StopVoice:
        audio.Stop(audio.FindByTag(e.handle), e.a);
        break;
    case ScriptAudioOp::SetVoiceVolume:
        audio.SetVoiceVolume(audio.FindByTag(e.handle), e.a);
        break;
    case ScriptAudioOp::SetVoicePitch:
        audio.SetVoicePitch(audio.FindByTag(e.handle), e.b);
        break;
    case ScriptAudioOp::PlaySource:
        sources.PlayEntity(world, audio, sounds, { e.entity.index, e.entity.generation });
        break;
    case ScriptAudioOp::StopSource:
        sources.StopEntity(world, audio, sounds, { e.entity.index, e.entity.generation }, e.a);
        break;
    case ScriptAudioOp::SetBusVolume: {
        const int bus = audio.FindBusHashed(e.key);
        if (bus >= 0) {
            audio.SetBusVolume(bus, e.a); // 未知のバス名は黙って無視 (既存の音量を壊さない)
        }
        break;
    }
    case ScriptAudioOp::PlayMusic: {
        const ResolvedSound rs = ResolveSoundKey(audio, sounds, e.key);
        if (rs.asset != nullptr) {
            SoundAsset a = *rs.asset;
            a.loop = e.i0 != 0;
            PlayMusicSound(audio, a, e.a);
        } else if (!rs.clip.IsNull()) {
            // 素の .wav/.ogg を BGM 指定した場合。GUID から実ファイルを引いて既定パラメータで流す
            MusicDesc d;
            d.path = assetguid::ResolvePath(rs.clip.value);
            d.key = rs.clip.value;
            const int bus = audio.FindBus("BGM");
            d.bus = bus >= 0 ? bus : audio.DefaultBus();
            d.fadeSeconds = e.a;
            d.loop = e.i0 != 0;
            if (!d.path.empty()) {
                audio.PlayMusic(d);
            }
        }
        break;
    }
    case ScriptAudioOp::StopMusic:
        audio.StopMusic(e.a);
        break;
    case ScriptAudioOp::SetListener:
        sources.SetListenerOverride({ e.entity.index, e.entity.generation });
        break;
    }
}

// M36b 描画補間: tick 頭のワールド行列を採取する。record/verify 中は補間しないので
// 呼び出し側 (TickServices::prevWorld) が null を渡して丸ごと省く
void CapturePrevWorld(PrevWorldStore& prevWorld, World& w)
{
    const ComponentTypeId req[] = { WorldMatrixComponent::sTypeId };
    w.ForEachArchetype(req, [&](Archetype& arch) {
        const int wi = arch.FindTypeIndex(WorldMatrixComponent::sTypeId);
        for (uint32_t row = 0; row < arch.Count(); ++row) {
            const EntityID e = arch.EntityAt(row);
            if (e.index >= prevWorld.world.size()) {
                prevWorld.world.resize(e.index + 1);
                prevWorld.generation.resize(e.index + 1, 0);
            }
            prevWorld.world[e.index] =
                static_cast<const WorldMatrixComponent*>(arch.GetPtr(wi, row))->value;
            prevWorld.generation[e.index] = e.generation + 1;
        }
    });
}

} // namespace

// M93e: SendScriptMessage の配達。queue に積まれた順に target のスクリプトへ届ける。
// 配達中に送られた分は次の巡で配り、kRounds を超えた分は捨てて WARN する (無限連鎖の遮断)。
// tick をまたいで残さない (スナップショットに入る状態を作らない)。batch は queue と swap する作業領域
static void DeliverScriptMessages(std::vector<ScriptMessage>* queue, std::vector<ScriptMessage>* batch,
                                  ScriptHost* scripts, ManagedHost* managed, uint64_t tickIndex)
{
    if (queue == nullptr || batch == nullptr || queue->empty()) {
        return;
    }
    constexpr int kRounds = 8;
    for (int round = 0; round < kRounds && !queue->empty(); ++round) {
        batch->clear();
        batch->swap(*queue); // queue は空 (batch の capacity を受け取る)、batch が今巡の配達分
        for (const ScriptMessage& m : *batch) {
            const EntityID target{ m.target.index, m.target.generation };
            const EntityID from{ m.from.index, m.from.generation };
            if (scripts != nullptr) {
                scripts->DispatchScriptMessage(target, from, m.nameHash, m.value);
            }
            if (managed != nullptr) {
                managed->DispatchScriptMessage(target, from, m.nameHash, m.value);
            }
        }
    }
    if (!queue->empty()) {
        MYE_LOG_WARN("[script] %zu message(s) dropped at tick %llu: more than %d rounds of send-during-delivery",
                     queue->size(), static_cast<unsigned long long>(tickIndex), kRounds);
        queue->clear();
    }
    batch->clear();
}

// e に C# のスクリプト (ManagedHost の型) が 1 つでも付いているか。Inspector の注意アイコンと同じ呼び先単位の判定
static bool EntityHasManagedScript(World& world, const ManagedHost& managed, EntityID e)
{
    const Archetype* arch = world.GetArchetype(e);
    if (arch == nullptr) {
        return false;
    }
    for (ComponentTypeId t : arch->Types()) {
        if (managed.IsManagedComponent(t)) {
            return true;
        }
    }
    return false;
}

// M111n: UI のイベント配線 (UIEvents) の発火を SendScriptMessage と同じキューへ積む。呼ぶのは uiwidgets::Update の直後
// (simulateScripts の門の中)。配達は同じ tick の Update の直後 (DeliverScriptMessages)。キューの上限は SendScriptMessage と同じで、
// 超えた分は捨てる。呼び先が無い / 受け手が無い配線は、その要素ごとに 1 回だけ WARN する (ログだけ。sim には触れない)
static void QueueUiEvents(TickServices& ts, World& world, const UIInteractionState& ui,
                          const uiinteract::TickEvents& events, const ScriptHost& scripts,
                          const ManagedHost& managed)
{
    if (ts.messageQueue == nullptr) {
        return;
    }
    std::vector<uievents::Fired> fired;
    uievents::Collect(world, ui, events, fired);
    size_t dropped = 0;
    for (const uievents::Fired& f : fired) {
        if (ts.uiEventWarned != nullptr && !ts.resim) {
            // 受け手の判定: 呼び先に C# のスクリプトが付いているときは OnMessage の有無が見えないので、C++ 側に無くても警告しない
            const bool noReceiver = !f.targetAlive
                || (!scripts.EntityHasMessageHandler(f.target) && !EntityHasManagedScript(world, managed, f.target));
            const uint64_t key = (static_cast<uint64_t>(f.from.index) << 32) | f.from.generation;
            if (noReceiver && ts.uiEventWarned->insert(key).second) {
                MYE_LOG_WARN("[ui] UIEvents on '%s': %s", world.GetName(f.from),
                             f.targetAlive ? "the target has no script with OnMessage (the message goes nowhere)"
                                           : "the target entity no longer exists");
            }
        }
        if (ts.messageQueue->size() >= kScriptMessageQueueMax) {
            ++dropped;
            continue;
        }
        ts.messageQueue->push_back(ScriptMessage{ ToShared(f.from), ToShared(f.target), f.nameHash, f.value });
    }
    if (dropped > 0) {
        MYE_LOG_WARN("[ui] %zu UI event message(s) dropped: the script message queue is full (%zu)", dropped,
                     kScriptMessageQueueMax);
    }
}

// アニメイベント (disturb) からかき乱しのインパルスを組む。向きはエンティティの回転で回す
void BuildClipEventImpulse(World& world, const AnimEventFired& ev, FieldImpulse& out)
{
    const ControllerClipEvent& def = *ev.def;
    out.pos[0] = ev.pos[0];
    out.pos[1] = ev.pos[1];
    out.pos[2] = ev.pos[2];
    float d[3] = { def.disturbDir[0], def.disturbDir[1], def.disturbDir[2] };
    // 行ベクトル規約なので dir に回転の 3 行を掛ける
    if (const WorldMatrixComponent* wm = world.GetComponent<WorldMatrixComponent>(ev.entity)) {
        const DirectX::XMFLOAT4X4& m = wm->value;
        d[0] = def.disturbDir[0] * m._11 + def.disturbDir[1] * m._21 + def.disturbDir[2] * m._31;
        d[1] = def.disturbDir[0] * m._12 + def.disturbDir[1] * m._22 + def.disturbDir[2] * m._32;
        d[2] = def.disturbDir[0] * m._13 + def.disturbDir[1] * m._23 + def.disturbDir[2] * m._33;
    }
    const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len > 1e-6f) {
        d[0] /= len;
        d[1] /= len;
        d[2] /= len;
    }
    out.dir[0] = d[0];
    out.dir[1] = d[1];
    out.dir[2] = d[2];
    out.radius = def.disturbRadius;
    out.speed = def.disturbSpeed;
    out.shape = static_cast<uint32_t>(def.disturbShape);
    // 半角 [度] → cos (ABI の FieldAddImpulse と同じ式)
    const float coneDeg = def.disturbConeDeg < 0.0f ? 0.0f : (def.disturbConeDeg > 180.0f ? 180.0f : def.disturbConeDeg);
    out.coneCos = std::cos(coneDeg * (3.14159265358979f / 180.0f));
    out.density = def.disturbDensity;
    out.trail = def.disturbTrail;
    out.ripple = def.disturbRipple;
}

// (契約は TickRunner.h)
void ResetSimCarryState(TickServices& ts)
{
    Scene& scene = *ts.scene;
    // ★前 tick の接触ペアは entity の index だけで持つ (世代を見ない)。残すと、同じ index へ作り直した
    //   世界で最初から重なっているペアの Enter が出ない
    ts.collisionSystem->Reset();
    ts.particleSystem->ResetParticles();
    if (ts.xpbd) {
        ts.xpbd->Reset(); // M60'b: 旧シーンの変形体の池を捨てる
    }
    if (ts.acoustic) {
        ts.acoustic->Reset(); // M65a: 旧シーンの波と占有グリッドを捨てる
    }
    // M70c: UI 状態はシーンを跨がせない
    scene.UI().Clear();
    // M94b: ヒットストップ / スローは持ち越さない (pause と scalePercent はシーンを跨ぐ)
    scene.Time().ClearFeelEffects();
    scene.Feel().Clear(); // M94c: 旧シーンで鳴った揺れ・振動も持ち越さない
    scene.InputBuffer().Clear(); // M94f: 旧シーンで押した先行入力を新シーンで発火させない
    scene.Disturbance().Clear(); // M96: 旧シーンの場と配送待ちのインパルスを持ち越さない
    if (ts.agentSystem) {
        ts.agentSystem->Reset(); // M65f: 航法グリッドも旧シーンのもの
    }
    if (ts.navSystem) {
        ts.navSystem->Reset(); // M82b: 旧シーンのナビメッシュ。次の tick が新シーンの分を読む
    }
    if (ts.behaviorTree) {
        ts.behaviorTree->Reset(); // M85: 旧シーンの木の実行状態 (EntityID が別シーンの別物になる)
    }
    if (ts.tilemap) {
        ts.tilemap->Reset(); // M94k: 旧シーンのセルの書き換え (EntityID が別シーンの別物になる)
    }
    ts.vfxRenderer->Reset(); // M29c: トレイル点列も新シーンでリセット
    ts.partFollowSystem->Reset(); // M48g: 旧シーンの warn 抑制を捨てる
    ts.twoBoneIkSystem->Reset();  // M89l: 同上
    ts.fractureSystem->Reset(); // M80g: 旧シーンの検証キャッシュを捨てる
}

// 背景: docs/history/engine-core.md「TickRunner.cpp — フェーズの置き場所の理由」ほか
// 固定 tick 1 回分 (engine_spec.md 5.3 のフェーズ 3/3.5/3.6/4/5/7 + tick 末の出力レーン)。
// (契約は TickRunner.h の TickServices)
void RunOneTick(TickServices& ts)
{
    EngineContext& ctx = *ts.ctx;
    const EngineConfig& config = *ts.config;
    Scene& scene = *ts.scene;
    InputActions& inputActions = *ts.inputActions;
    InputSnapshot* prevTickInput = ts.prevTickInput; // kMaxPlayers 本のレーン配列 (M52g)
    ScriptHost& scriptHost = *ts.scriptHost;
    ManagedHost& managedHost = *ts.managedHost;
    AnimationSystem& animationSystem = *ts.animationSystem;
    AnimationLibrary& animLibrary = *ts.animLibrary;
    AnimatorControllerSystem& controllerSystem = *ts.controllerSystem;
    ControllerLibrary& controllerLibrary = *ts.controllerLibrary;
    SkinningSystem& skinningSystem = *ts.skinningSystem;
    PartFollowSystem& partFollowSystem = *ts.partFollowSystem;
    TwoBoneIkSystem& twoBoneIkSystem = *ts.twoBoneIkSystem;
    EffectSystem& effectSystem = *ts.effectSystem;
    PhysicsSystem& physicsSystem = *ts.physicsSystem;
    FractureSystem& fractureSystem = *ts.fractureSystem; // M80g
    TransformSystem& transformSystem = *ts.transformSystem;
    CollisionSystem& collisionSystem = *ts.collisionSystem;
    ParticleSystem& particleSystem = *ts.particleSystem;
    VfxRenderer& vfxRenderer = *ts.vfxRenderer;
    RenderResources& resources = *ts.resources;
    std::vector<SolidContact>& solidContacts = *ts.solidContacts;
    std::vector<ShapeImpulse>& fractureShapeImpulses = *ts.shapeImpulses; // M80g
    std::vector<EffectSpawnRequest>& effectQueue = *ts.effectQueue;
    std::vector<DebugLineCmd>& debugLines = *ts.debugLines;
    std::vector<ScriptAudioEvent>& audioQueue = *ts.audioQueue;
    AudioSystem& audioSystem = *ts.audioSystem;
    AudioSourceSystem& audioSources = *ts.audioSources;
    SoundLibrary& soundLibrary = *ts.soundLibrary;
    Pcg32& audioScriptRng = *ts.audioScriptRng;
    uint64_t& audioHandleSeq = *ts.audioHandleSeq;
    std::wstring& pendingScene = *ts.pendingScene;
    int& pendingSaveSlot = *ts.pendingSaveSlot;
    int& pendingLoadSlot = *ts.pendingLoadSlot;
    int& pendingLoadPersistSlot = *ts.pendingLoadPersistSlot;
    PrefabLibrary& prefabLibrary = *ts.prefabLibrary;
    const std::wstring& assetsRoot = *ts.assetsRoot;
    const std::wstring& saveDir = *ts.saveDir;

    // M91c: ForEach の tick ごとの枠と resim の印。決定的な値だけ (時間は見ない)
    if (ts.computeService != nullptr) {
        ts.computeService->BeginTick(ts.resim);
    }

    // ★毎回引き直す (キャッシュしない)。記録は最終 tick の途中で Finish() して
    //   IsActive() が落ちるので、tick 頭の値で判定すると挙動が変わってしまう
    const auto Recording = [&ts] { return ts.recorder != nullptr && ts.recorder->IsActive(); };
    const auto Verifying = [&ts] { return ts.player != nullptr && ts.player->IsActive(); };
    // M52h: ネットのロックステップ中も「巻き戻せない側 / 2 台で揃わない側」を止める
    const auto Networked = [&ts] { return ts.netLockstep; };

    // M81b: システム入力 (参加・離脱) の適用。フェーズ 1 の確定入力の一部なので、アクション評価の前に 1 回だけ。
    // SessionLanes::systemInput は「この記録はシステム入力を持つ」の印 (ハッシュ節のゲートとスナップショットに乗る)
    if (ctx.hasSystemInput) {
        SessionLanes& lanes = scene.Lanes();
        lanes.systemInput = 1;
        ApplySystemInput(lanes, ctx.systemInput);
    }

    // M51d: アクション評価。入力が確定した直後 (verify の置換の後) に、前 tick との比較で
    // held/pressed/released と軸値を確定する。レーン数ぶんまとめて評価する (M52g)
    inputActions.Evaluate(ctx.inputs, prevTickInput, ctx.playerCount);
    // M94f: 先行入力の窓を進める (評価の直後・スクリプト層より前)。窓は sim 状態なので編集中 (非 Play) は進めない
    if (ctx.simulateScripts) {
        inputActions.UpdateBuffers(scene.InputBuffer());
    }
    // M75b: UI の評価は前 tick のレーン 0 も受け取る。
    // ★prevTickInput は直下のループで上書きされるので、その前に写す
    const InputSnapshot prevUiInput = prevTickInput[0];
    for (uint32_t p = 0; p < kMaxPlayers; ++p) {
        prevTickInput[p] = ctx.inputs[p];
    }
    // M52g: 評価結果を PlayerInputComponent へ写す。★スクリプト層より前に置く。
    //   ここで書いた値が tick 末のハッシュに載ることが、レーンの配線を replay_verify が検査できる根拠
    UpdatePlayerInputMirror(scene.GetWorld(), inputActions, ctx.inputs, ctx.playerCount);
    // M70c: UI の対話状態 (hovered / pressed / clicked / focused) を確定する。★スクリプト層より前。
    //   消費するのはレーン 0 だけ。結果は Scene が持つ sim 状態 = tick 末のハッシュに載る
    //   (UIElement 自体は NoHash なので、配線の防波堤はここだけ)。
    // uiEvents は下の uiwidgets::Update へ渡す tick 内だけの一時値 (M75f)
    uiinteract::TickEvents uiEvents;
    uiinteract::Evaluate(scene.GetWorld(), ctx.Input(), prevUiInput, &inputActions, scene.UI(),
                         &uiEvents);
    // M36b: tick 頭のワールド行列を補間用に採取 (record/verify 中は補間しないので省く)
    if (ts.prevWorld != nullptr && !Recording() && !Verifying()) {
        CapturePrevWorld(*ts.prevWorld, scene.GetWorld());
    }
    // v7 DebugDrawLine (M37): 前 tick の線を捨てて今 tick 分を積み直す。
    // 0 tick フレームでは最後の tick の線が描かれ続ける (意図どおり)
    debugLines.clear();
    // v14 GetContactInfo (M59k): 接触列は今 tick の物理が書くまで読ませない。
    // ★接触列は SimSnapshot に入らない使い回しのバッファ。前 tick の列を読める状態にすると、
    //   復元 / ロールバック後の再シムでハッシュが割れる
    scriptHost.SetTickContacts(nullptr);
    managedHost.SetTickContacts(nullptr);
    if (ts.app != nullptr) {
        ts.app->OnTick(ctx); // エディタ更新 + simulateScripts の決定
    }
    if (ts.lastTickSimulated != nullptr) {
        *ts.lastTickSimulated = ctx.simulateScripts; // M36b: 編集中 (非 Play) は補間を切る
    }
    // M75f: ウィジェットの値 (Toggle.isOn / Slider.value、ハッシュ対象) を書く。スクリプトと同じ門
    // (simulateScripts) を通し、スクリプト層より前に置く。TimeControl のポーズ (stepSim) では止めない
    if (ctx.simulateScripts) {
        uiwidgets::Update(scene.GetWorld(), ctx.Input(), uiEvents, scene.UI());
        // M111n: この tick の UI の出来事を UIEvents の配線どおりにメッセージへ (配達は Update の直後)
        QueueUiEvents(ts, scene.GetWorld(), scene.UI(), uiEvents, scriptHost, managedHost);
        // M111l: Ctrl+C / X の選択範囲。sim は値を渡すだけで、クリップボードへ書くのは EngineLoop (フレーム末)。
        // 再シム (シークなどで過去の tick をなぞり直す) の出力は捨てる
        if (!ts.resim && !uiEvents.clipboardOut.empty()) {
            ctx.uiClipboardOut = std::move(uiEvents.clipboardOut);
        }
    }
    // M51g: ゲームフローの tick ゲート。ポーズ/タイムスケールは dt を触らず「この tick でゲート対象を
    // 進めるか」で表す。ゲート対象 = 音響 (3.4) / アニメ (3.5) / 物理 (3.6、CC 込み) /
    // 衝突・パーティクル・トレイル (4)。スクリプト層・Transform・構造変更適用・入力・ハッシュ・
    // シーン遷移は常時実行。★Advance() は accum を進めるので、sim が走る tick に 1 回だけ呼ぶ
    const bool stepSim = ctx.simulateScripts && scene.Time().Advance();
    // M94c: 再生中の手触りの経過を進める (ADR-035)。ゲートしない — ヒットストップ中も揺れ・振動は
    // 進み続ける (止まった世界が震えるのが手触りの定番)。スクリプト層より前なので、この tick に鳴らした
    // ものは経過 0 で tick を終え、描画は経過 0 から見せる
    if (ctx.simulateScripts) {
        scene.Feel().Advance();
    }
    // v31 (M94h): IsSimStepping の答え。スクリプト層 (フェーズ 3 / 5) はこの tick のゲートの結果を読む
    scriptHost.SetSimStepping(stepSim);
    managedHost.SetSimStepping(stepSim);
    // M97a: 入力 → CharacterController (CharacterInput、存在ゲート)。スクリプト層より前に moveInput / jumpSpeed を
    // 書く = スクリプトが同じ tick に CharacterMove / CharacterJump で上書きできる。物理と同じゲート対象
    // (止まっている間に書いた jumpSpeed が再開の tick で発火しないようにする)
    if (stepSim) {
        UpdateCharacterInput(scene.GetWorld(), inputActions, ctx.inputs, scene.InputBuffer(), ctx.playerCount,
                             ctx.fixedDt);
    }
    // ---- BT のイベントの配達 (M85e): スクリプト層より前 ----
    // tick N に積まれた分を tick N+1 の頭で配る。こうしないと BT より前に走るスクリプトが読めない。
    // 一時停止中 (stepSim が偽) は配らない (配送待ちは残る)
    if (stepSim && ts.behaviorTree != nullptr) {
        ts.behaviorTree->DeliverPending(ctx.tickIndex);
    }
    // C# スクリプト層 (別レーン): 記録/検証/ネット/再シム中は走らせない
    // (C# の状態はスナップショットに入らず巻き戻らない)
    const bool runManaged = ctx.simulateScripts && managedHost.IsReady()
        && !Recording() && !Verifying() && !Networked() && !ts.resim;
    // BT の C# タスクも同じ門を通る (止まっている間の CsTask は Failure)。C++ スクリプトが呼ぶ BtRestart の Abort より前に決める
    if (ts.behaviorTree != nullptr) {
        ts.behaviorTree->SetManagedLane(runManaged ? &managedHost : nullptr);
    }
    // ---- フェーズ 3: スクリプト層 Start → Update ----
    const bool runScripts = ctx.simulateScripts && scriptHost.IsLoaded();
    if (runScripts) {
        MYE_PROFILE_SCOPE("script");
        const prof::MemTagScope memTag(prof::MemTag::Script);
        scriptHost.SetTickContext(ctx.Input(), ctx.tickIndex, ctx.fixedDt, ctx.playerCount);
        scriptHost.RunStartAndUpdate();
    }
    if (runManaged) {
        MYE_PROFILE_SCOPE("script.cs");
        const prof::MemTagScope memTag(prof::MemTag::Script);
        managedHost.SetTickContext(ctx.Input(), ctx.tickIndex, ctx.fixedDt, ctx.playerCount);
        managedHost.RunStartAndUpdate();
    }
    // ---- M93e: フェーズ 3 で送られたメッセージの配達 (Update の直後、音響・物理より前) ----
    // C# は runManaged のときだけ受け取る (記録 / 検証中は C# 宛てを黙って捨てる = C# はリプレイの外)
    DeliverScriptMessages(ts.messageQueue, ts.messageBatch, runScripts ? &scriptHost : nullptr,
                          runManaged ? &managedHost : nullptr, ctx.tickIndex);
    // ---- 音響 (フェーズ 3.4、M65a): スクリプト層の直後・アニメと物理の前 ----
    // スクリプトの発音要求を同じ tick で波にし、AgentSystem の moveInput を物理 (3.6) が同じ tick で消費する。
    // 読む WorldMatrix は前 tick のもの (意図的な 1 tick 遅延)。
    // ★TimeControl のゲート (stepSim) に載せる (ポーズ中に波だけ広がると、タイムトラベルのリングと位相がずれる)
    if (stepSim && ts.acoustic != nullptr) {
        MYE_PROFILE_SCOPE("acoustic");
        ts.acoustic->Sync(scene.GetWorld());
        // 発音 → 前進の順 (同じ tick で立った波も 1 リング目まで進む)
        ts.acoustic->DrainEmitters(scene.GetWorld(), ctx.fixedDt, ctx.tickIndex);
        // 衝撃音 (M65c)。ここで読む solidContacts は前 tick の物理 (3.6) の出力 (意図的な 1 tick 遅延)
        ts.acoustic->DrainImpacts(scene.GetWorld(), solidContacts, ctx.fixedDt, ctx.tickIndex);
        // World と tick を渡す = 進めたリングでの到達を聴者の鏡へ配る (M65f)
        ts.acoustic->Advance(&scene.GetWorld(), ctx.tickIndex);
        // 敵の思考 (M65f)。★伝播の直後 (今 tick に届いた音を消費する) かつ物理の前
        //   (書いた moveInput が同じ tick で歩数になる)。
        // AgentBrain が 0 個なら最初の走査で return する (乱数を 1 draw も引かない)
        if (ts.agentSystem != nullptr) {
            ts.agentSystem->Update(scene.GetWorld(), *ts.acoustic, ctx.tickIndex, ctx.fixedDt);
        }
        // 残光の減衰 (M65d)。描画レーンのデータで、sim 状態は読まないし書かない。
        // ★tick のゲート (stepSim) に縛る (フレームレートで減衰させると残光の長さが機種依存になる)。
        // 減衰率は AcousticVolume の glowKeepPerTick、間引きは glowDecayEveryTicks (N tick に 1 回)
        if (ts.acoustic->ShouldDecayVisual(ctx.tickIndex)) {
            ts.acoustic->DecayVisual(ts.acoustic->GlowKeepPerTick());
        }
        // 「描画だけ円」の材料 (先読み距離場 + 見通しビット)。描画レーンなので resim では飛ばす
        // (次の通常 tick が波スロット表から作り直す)
        if (!ts.resim) {
            ts.acoustic->UpdateFrontPreview(ctx.tickIndex);
        }
    }
    // ---- 知覚 (フェーズ 3.4a、M83): 音響の後・ナビメッシュの前 ----
    // 音響の後 = Acoustic モードの耳が同じ tick に届いた音を読める。ナビメッシュの前 = 知覚を読んで目的地を
    // 書く AI (M85 の BT) が同じ tick に歩き出せる。音響のゲート (ts.acoustic) とは独立 (音響ボリュームが
    // 無いシーンでも視覚は動く)。AIPerception が無いシーンでは走査だけで何もしない。
    // ★読む solidContacts は前 tick の物理の出力 (音響の衝撃音と同じ)
    if (stepSim && ts.perception != nullptr) {
        ts.perception->Update(scene.GetWorld(), ctx.tickIndex, ctx.fixedDt, solidContacts);
    }
    // ---- ビヘイビアツリー (フェーズ 3.4a2、M85): 知覚の後・ナビメッシュの前 ----
    // 知覚の結果を読んで目的地を書くので、同じ tick に歩き出せる。BehaviorTree が無いシーンでは
    // 走査だけで何もしない (RNG もハッシュも触らない)
    if (stepSim && ts.behaviorTree != nullptr) {
        MYE_PROFILE_SCOPE("behaviortree");
        ts.behaviorTree->Update(scene.GetWorld(), ctx.tickIndex, ts.navSystem, &controllerLibrary, &animLibrary,
                                &resources.skinnedModels);
    }
    // ---- ナビメッシュ (フェーズ 3.4b、M82b): 音響 + AgentSystem の後・アニメの前 ----
    // AgentSystem は ts.acoustic のゲートの中なので相乗りしない。Surface が無いシーンでは
    // 走査だけで何もしない (RNG もハッシュも触らない)
    if (stepSim && ts.navSystem != nullptr) {
        MYE_PROFILE_SCOPE("nav");
        ts.navSystem->SetCrossingLogEnabled(!ts.resim); // 再シムでは渡り開始のログを重ねない
        ts.navSystem->Update(scene.GetWorld(), ctx.fixedDt);
    }
    // ---- 2D グリッド A* (フェーズ 3.4b、M94u): ナビメッシュの直後 ----
    // GridAgent2D が無いシーンでは走査だけで何もしない。書いた moveInput / jumpSpeed は物理 (3.6) が同じ tick で読む
    if (stepSim && ts.gridNav != nullptr) {
        MYE_PROFILE_SCOPE("gridnav");
        ts.gridNav->Update(scene.GetWorld(), ts.tilemap, ctx.fixedDt);
    }
    // ---- アニメーション (フェーズ 3.5): スクリプト後・Transform 前に LocalTransform を確定 ----
    // Play 中のみ進行し、TimeControl の tick ゲート (stepSim) も掛かる (M51g)。
    // 該当コンポーネントが無いシーンでは各 Update が完全 no-op = 既存シーンのリプレイ不変
    if (stepSim) {
        MYE_PROFILE_SCOPE("animation");
        animationSystem.Update(scene.GetWorld(), animLibrary);
        // Animator Controller (M22): ステートマシンでクリップを切替・ブレンド (hash 対象、整数 tick・整数比)
        // M89b: 骨クリップのステートは SkinnedMesh へポーズプログラムを書く (SkinningSystem より前)
        controllerSystem.Update(scene.GetWorld(), controllerLibrary, animLibrary, &resources.skinnedModels);
        // M89h / M89i: アニメイベントを kind ごとの受け手へ配る。発火順 (エンティティの走査順 → 層 → 通った順)
        // がそのまま各キューへ積む順になる
        for (const AnimEventFired& ev : controllerSystem.FiredEvents()) {
            const ControllerClipEvent& def = *ev.def;
            switch (ev.kind) {
            case ClipEventKind::Script:
                // コントローラのエンティティ自身宛ての BT イベント (次の tick の冒頭で配られる)。vec は発火位置。
                // BT の無い構成 (World 単体の selftest) では配らない
                if (ts.behaviorTree != nullptr) {
                    ts.behaviorTree->SendEvent(ctx.tickIndex, ev.entity, ev.entity, ev.nameHash, ev.pos, ev.value,
                                               ev.intValue);
                }
                break;
            case ClipEventKind::Sound: {
                // PlaySoundAt と同じ出力レーン (ハッシュ後に drain)。★ReserveAudioHandle は使わない — スクリプトの
                // 再生ハンドルの採番列を変えないため。handle 0 = タグ無し (後から止める口が無いので要らない)
                ScriptAudioEvent a;
                a.op = ScriptAudioOp::PlayAtPoint;
                a.key = def.assetHash;
                a.pos = { ev.pos[0], ev.pos[1], ev.pos[2] };
                a.a = def.volume;
                a.b = def.pitch;
                audioQueue.push_back(a);
                break;
            }
            case ClipEventKind::Effect: {
                // PlayEffect と同じ tick 末の生成 (sim 状態。親なしのワールド位置)
                EffectSpawnRequest r;
                r.prefabKey = def.asset;
                r.pos = { ev.pos[0], ev.pos[1], ev.pos[2] };
                effectQueue.push_back(std::move(r));
                break;
            }
            case ClipEventKind::Noise:
                // 聞き手の保留欄に書かれ、次の tick の知覚のフェーズで消費される
                PerceptionReportNoise(scene.GetWorld(), ev.pos, def.loudness, def.range, ev.entity);
                break;
            case ClipEventKind::Disturb: {
                // 場の step (フェーズ 4) が同じ tick に消費する
                FieldImpulse f;
                BuildClipEventImpulse(scene.GetWorld(), ev, f);
                DisturbanceQueueImpulse(scene, f);
                break;
            }
            }
        }
        // スケルタルアニメの時刻を進める (M18)。ポーズは非ハッシュなのでリプレイ不変
        skinningSystem.Update(scene.GetWorld(), resources);
        // 2 ボーン IK の目標をメッシュの空間へ直してポーズ入力に書く (M89l)。部位追従より前 = 部位が IK 後の関節に付く
        twoBoneIkSystem.Update(scene.GetWorld(), resources);
        // 部位のボーン追従 (M48g)。★skinning の直後・物理と TransformSystem の前に置く
        //   (同じ tick の WorldMatrix と、追従した部位のコライダ位置に反映される)
        partFollowSystem.Update(scene.GetWorld(), resources);
        // 合成エフェクト (M32e): 子エミッタの停止/再開・duration+linger 後の自動破棄
        effectSystem.Update(scene.GetWorld());
    }
    // ---- 物理 (フェーズ 3.6): スクリプト/アニメ後・Transform 前に剛体を積分 ----
    // LocalTransform.position を書き換えるので TransformSystem の前。Rigidbody が無ければ no-op
    // M80g: 存在ゲート。Destructible が無ければ形状単位インパルスの出力先を渡さない (null なら物理は計算しない)
    bool anyDestructibles = false;
    if (stepSim) {
        MYE_PROFILE_SCOPE("physics");
        const prof::MemTagScope memTag(prof::MemTag::Physics);
        anyDestructibles = AnyDestructibles(scene.GetWorld());
        // ソリッド接触ペアを受け取り CollisionSystem へ渡す (M28c OnCollision 配信)
        physicsSystem.Update(scene.GetWorld(), ctx.fixedDt, &solidContacts, ts.xpbd,
                             anyDestructibles ? &fractureShapeImpulses : nullptr);
        // M82h: NavMeshLink を渡っている Agent の位置と CC.velocity は物理の後に nav が上書きする (Transform の前)
        if (ts.navSystem != nullptr) {
            ts.navSystem->PostPhysics(scene.GetWorld(), ctx.fixedDt);
        }
        // M94v: 2D カメラ追従。対象は物理が書いた LocalTransform の連鎖から読む (Transform の前 = ラグ無し)。
        // Camera2DFollow が無いシーンでは走査だけで何もしない
        UpdateCamera2DFollow(scene.GetWorld(), ts.tilemap);
        // v14 GetContactInfo (M59k): ここから先 (OnCollision* / LateUpdate) だけが読める。
        // stepSim が false の tick は繋がない = ポーズ中は常に「接触なし」
        scriptHost.SetTickContacts(&solidContacts);
        managedHost.SetTickContacts(&solidContacts);
        // M94d: 接触で手触りを鳴らす (FeelTrigger、存在ゲート)。この tick の接触を key 昇順で見る。
        // 鳴らした時間効果は次の tick から、揺れ・振動はこの tick の描画から効く
        UpdateFeelTriggers(scene.GetWorld(), solidContacts, scene.Feel(), scene.Time());
    }
    // ---- フェーズ 4: システム層 ----
    // M94g: ばね追従 (SpringFollow、存在ゲート)。Transform 確定の前に LocalTransform を書く —
    // 追従した側 (と子) のワールド行列がこの tick の Transform で確定する。ゲート対象 (ヒットストップ中は止まる)
    if (stepSim) {
        UpdateSpringFollow(scene.GetWorld(), ctx.fixedDt);
    }
    // Transform を先に確定 (エミッタ/コライダのワールド位置は tick 決定論の一部)
    {
        MYE_PROFILE_SCOPE("transform");
        transformSystem.Update(scene.GetWorld());
    }
    if (stepSim) {
        {
            MYE_PROFILE_SCOPE("collision");
            // C# にもトリガー配信 (別レーン: 記録/検証中は managed=null で純 C++)
            collisionSystem.Update(scene.GetWorld(), &scriptHost,
                                   runManaged ? &managedHost : nullptr, &solidContacts);
        }
        // M80g: 接着の破断・塊の分離。物理が出した形状単位インパルス (この tick 分) を
        // 消費するので collisionSystem の後・tick 末の ApplyStructuralChanges より前。
        // M80l: onBreak も collisionSystem と同じ配線 (C# は runManaged のときだけ)
        if (anyDestructibles) {
            MYE_PROFILE_SCOPE("fracture");
            fractureSystem.Update(scene.GetWorld(), ctx.fixedDt, fractureShapeImpulses, &scriptHost,
                                  runManaged ? &managedHost : nullptr);
        }
        // M96: かき乱しフィールド。Transform 確定後の位置と物理が書いた速度を読む。存在ゲート (場も配送待ちも無ければ走査だけ)
        {
            MYE_PROFILE_SCOPE("disturbance");
            DisturbanceStep(scene.GetWorld(), scene.Disturbance());
        }
        {
            MYE_PROFILE_SCOPE("particles");
            particleSystem.Update(scene.GetWorld(), ctx.fixedDt, &scene.Disturbance());
        }
        // トレイル点列の蓄積 (M29c)。tick 側で 1 回だけ (Render 側だとビューの数だけ多重サンプルされる)
        vfxRenderer.UpdateTrails(scene.GetWorld(), ctx.tickIndex);
        // 物理デバッグ可視化 (M59e)。出力レーン (debugLines へ積むだけ)。Transform の後に置く
        // (速度ベクトルの根元に当 tick のワールド位置が要る)。再シム中は積まない
        if (!ts.resim) {
            const PhysicsDebugFlags& physDebug = GetPhysicsDebugFlags();
            if (physDebug.Any()) {
                BuildPhysicsDebugLines(scene.GetWorld(), solidContacts, physDebug, debugLines,
                                       ts.xpbd);
            }
            // 音響デバッグ可視化 (M65b)。物理と同じ扱い (既定 off / 出力レーン / 再シム中は積まない)
            const AcousticDebugFlags& acDebug = GetAcousticDebugFlags();
            if (acDebug.Any() && ts.acoustic != nullptr) {
                BuildAcousticDebugLines(scene.GetWorld(), *ts.acoustic, acDebug, debugLines);
            }
            // ナビメッシュの輪郭 (M82b)。表示は Surface ごとのフラグ (NoHash) で決まる。
            // 線は読み込み時に作ってあるので、ここは写すだけ
            if (ts.navSystem != nullptr) {
                ts.navSystem->AppendDebugLines(scene.GetWorld(), debugLines);
            }
            // 知覚の線 (M83)。表示は AIPerception ごとの drawDebug (NoHash) で決まる
            if (ts.perception != nullptr) {
                ts.perception->AppendDebugLines(scene.GetWorld(), debugLines);
            }
            // ビヘイビアツリーの目的地・SearchArea・巡回の点 (M85j)。表示は BehaviorTreeComponent ごとの drawDebug (NoHash) で決まる
            if (ts.behaviorTree != nullptr) {
                ts.behaviorTree->AppendDebugLines(scene.GetWorld(), debugLines);
            }
            // かき乱しフィールドの流れの矢印と濃さ (M96d)。表示は DisturbanceField ごとの drawDebug で決まる
            DisturbanceAppendDebugLines(scene.GetWorld(), scene.Disturbance(), debugLines);
        }
    }
    // ---- フェーズ 5: スクリプト層 LateUpdate ----
    if (runScripts) {
        MYE_PROFILE_SCOPE("script.late");
        const prof::MemTagScope memTag(prof::MemTag::Script);
        scriptHost.RunLateUpdate();
    }
    if (runManaged) {
        MYE_PROFILE_SCOPE("script.cs.late");
        const prof::MemTagScope memTag(prof::MemTag::Script);
        managedHost.RunLateUpdate();
    }
    // ---- M93e: フェーズ 4 の衝突コールバックと LateUpdate で送られたメッセージの配達 ----
    DeliverScriptMessages(ts.messageQueue, ts.messageBatch, runScripts ? &scriptHost : nullptr,
                          runManaged ? &managedHost : nullptr, ctx.tickIndex);
    // ---- エフェクト spawn を drain (M32f): Prefab::Instantiate は内部で構造変更を確定するため
    // tick 末のここで。★verify でもゲートしない (sim 状態として同 tick のハッシュに含まれる) ----
    // M94k: 壊れたタイルの destroyEffect も同じ口で生成する (積んだ順 = スクリプトのエフェクトの後)
    if (ts.tilemap != nullptr) {
        std::vector<TileEffectRequest> tileEffects;
        ts.tilemap->DrainEffects(tileEffects);
        for (const TileEffectRequest& te : tileEffects) {
            EffectSpawnRequest r;
            r.prefabHash = te.prefabHash;
            r.pos = { te.pos.x, te.pos.y, te.pos.z };
            effectQueue.push_back(std::move(r));
        }
    }
    if (!effectQueue.empty()) {
        for (const EffectSpawnRequest& req : effectQueue) {
            SpawnEffectRequest(scene, prefabLibrary, assetsRoot, req);
        }
        effectQueue.clear();
    }
    // ---- M93e (dogfooding #11): DebugDrawLine の線分をテキストへ追記する (出力レーン) ----
    // tick 頭でクリアされ、スクリプト (フェーズ 3 / 5) と物理・AI の可視化 (フェーズ 4) が積み終わった
    // この位置で写す。sim は何も読まないので、書いても書かなくてもハッシュは変わらない
    if (ts.debugDrawLog != nullptr && ts.debugDrawLog->is_open()) {
        char line[192];
        for (const DebugLineCmd& cmd : debugLines) {
            const int n = std::snprintf(line, sizeof(line), "%llu %.4f %.4f %.4f %.4f %.4f %.4f %08x\n",
                                        static_cast<unsigned long long>(ctx.tickIndex), cmd.ax, cmd.ay, cmd.az,
                                        cmd.bx, cmd.by, cmd.bz, cmd.rgba);
            if (n > 0) {
                ts.debugDrawLog->write(line, static_cast<std::streamsize>(std::min<size_t>(static_cast<size_t>(n), sizeof(line) - 1)));
            }
        }
    }
    scene.GetWorld().ApplyStructuralChanges(); // フェーズ 7 (tick 末適用 = ADR-005)
    // M94k: 死んだ持ち主 / Tilemap を失ったエンティティの書き換えを捨てる。ハッシュを撮る前に済ませる
    if (ts.tilemap != nullptr) {
        ts.tilemap->Sweep(scene.GetWorld());
    }
    // M91d: 破棄されたエンティティが作った Compute バッファを解放する (D8)。ハッシュを撮る前に済ませる
    if (ts.computeService != nullptr) {
        ts.computeService->ReleaseDeadOwners(scene.GetWorld());
    }
    // M80g/spec §4.1 破断4: 分離で付け替えた破片の新しい LocalTransform を、SetParent の反映
    // (直上の ApplyStructuralChanges) の直後・ハッシュを取る前に書く。書き込みの時期を
    // そろえることで、tick の途中は「古い親 + 古い LocalTransform」のまま一貫する。
    // Destructible が無い/何も分かれなかった tick は表が空なので no-op
    fractureSystem.ApplyDeferredLocals(scene.GetWorld());

    // ここから先の変異・ダンプ・記録・照合が撮るハッシュの源 (全部同じ束で撮る)
    const SimSources hashSources =
        SimSourcesOf(scene, &particleSystem.Cpu(), ts.xpbd, ts.acoustic, ts.navSystem, ts.behaviorTree,
                     ComputeGameStoreOf(ts.computeService), ts.tilemap);

    // ---- 意図的な状態の変異 (M52i、--net-poke-tick N) ----
    // desync 検出と診断チェーン (--rep-diff → --hash-diff) を実際に壊して確かめる口。ネット専用ではない。
    // ★構造変更適用の直後 = ハッシュもダンプも撮る前に置く
    //   (record / verify / ネット / --hash-dump のすべてが同じ 1 フィールドの変異を見る)
    if (config.netPokeTick >= 0 && ctx.tickIndex == static_cast<uint64_t>(config.netPokeTick)) {
        // 壊す先はハッシュの走査順で最初に出てくる LocalTransform。
        // HashWorldDetailed と同じ列を使うので、--hash-diff が指す行と必ず対応する
        std::vector<EntityHash> order;
        uint64_t total = 0;
        HashWorldDetailed(scene.GetWorld(),
                          hashSources, order, total);
        for (const EntityHash& e : order) {
            if (auto* t = scene.GetWorld().GetComponent<LocalTransform>(e.entity)) {
                t->position.x += 0.001f;
                MYE_LOG_ERROR("[net] --net-poke-tick %llu: corrupted %s LocalTransform.position.x "
                              "on purpose (this build will desync)",
                              static_cast<unsigned long long>(ctx.tickIndex),
                              scene.GetWorld().GetName(e.entity));
                break;
            }
        }
    }

    // ---- ハッシュ差分診断 (M52a): 指定 tick のフィールド単位ダンプ ----
    // ハッシュを撮るのと同じ点で撮る (ここより前後だと診断が別の状態を指す)
    if (!config.hashDumpPath.empty()
        && ctx.tickIndex == static_cast<uint64_t>(config.hashDumpTick)) {
        HashDump dump;
        HashWorldDump(scene.GetWorld(),
                      hashSources, ctx.tickIndex, dump);
        WriteHashDump(config.hashDumpPath, dump);
    }

    // ---- リプレイ: tick 末の状態ハッシュ (spec 11.3) ----
    if (Recording()) {
        ts.recorder->RecordTick(ctx.inputs, ctx.playerCount,
                                HashWorld(scene.GetWorld(),
                                          hashSources),
                                ctx.hasSystemInput ? &ctx.systemInput : nullptr);
        if (ts.recorder->TickCount() >= static_cast<uint64_t>(config.replayTicks)) {
            ts.recorder->Finish();
            ctx.requestExit = true;
        }
    } else if (Verifying()) {
        const uint64_t actual = HashWorld(scene.GetWorld(),
                                          hashSources);
        const uint64_t expected = ts.player->ExpectedHash(ctx.tickIndex);
        if (expected == 0) {
            // 期待値なし = クラッシュ .rep の「走り切らなかった最後の tick」(M52f)。数えるだけ
            // (ここまで来た = 落ちずに通り抜けた = 再現しなかった)
            ++ts.player->unverifiedTicks;
            MYE_LOG_WARN("[replay] tick %llu has no expected hash (in-flight tick of a crash "
                         "bundle) - it did NOT crash this time (actual %016llX)",
                         static_cast<unsigned long long>(ctx.tickIndex),
                         static_cast<unsigned long long>(actual));
        } else if (actual != expected) {
            // 乖離: 初回の tick とエンティティ別サブハッシュを報告して失敗終了
            ts.player->failed = true;
            ts.player->firstMismatchTick = ctx.tickIndex;
            MYE_LOG_ERROR("[replay] HASH MISMATCH at tick %llu",
                          static_cast<unsigned long long>(ctx.tickIndex));
            MYE_LOG_ERROR("[replay]   expected %016llX / actual %016llX",
                          static_cast<unsigned long long>(expected),
                          static_cast<unsigned long long>(actual));
            std::vector<EntityHash> detail;
            uint64_t total = 0;
            HashWorldDetailed(scene.GetWorld(),
                              hashSources, detail, total);
            MYE_LOG_ERROR("[replay]   entities=%zu rng=%016llX", detail.size(),
                          static_cast<unsigned long long>(scene.GetWorld().Rng().State()));
            for (size_t i = 0; i < detail.size() && i < 8; ++i) {
                MYE_LOG_ERROR("[replay]   entity %u:%u hash=%016llX (%s)",
                              detail[i].entity.index, detail[i].entity.generation,
                              static_cast<unsigned long long>(detail[i].hash),
                              scene.GetWorld().GetName(detail[i].entity));
            }
            // M52a: 失敗側のフィールド単位ダンプを自動で残す (期待側は録り直して --hash-dump-tick で撮り、
            // --hash-diff で突き合わせる。tools\replay_verify.bat が自動でやる)。tick 番号は別ファイルにも落とす
            {
                const std::wstring tickStr = std::to_wstring(ctx.tickIndex);
                const std::wstring dumpPath =
                    config.replayVerifyPath + L".tick" + tickStr + L".actual.dump";
                HashDump dump;
                HashWorldDump(scene.GetWorld(),
                              hashSources, ctx.tickIndex, dump);
                WriteHashDump(dumpPath, dump);
                std::ofstream mf(
                    std::filesystem::path(config.replayVerifyPath + L".mismatch.txt"), std::ios::binary);
                if (mf) {
                    mf << ctx.tickIndex << "\n";
                }
                MYE_LOG_ERROR("[replay]   field dump: %s", WideToUtf8(dumpPath).c_str());
            }
            if (ts.exitCode != nullptr) {
                *ts.exitCode = 1;
            }
            ctx.requestExit = true;
        } else {
            ++ts.player->verifiedTicks;
        }
    }

    // ---- オーディオ drain (M19/M45): ★ハッシュ後に再生する (voice 状態は hashed state へ戻さない)。
    // キューの clear だけはゲートの外で毎 tick 行う ----
    // 再シム中はここで抑止する (EngineLoop 側の suspend と二重だが、RunOneTick 単体で出力レーンを閉じる)
    if (!ts.resim) {
        for (const ScriptAudioEvent& e : audioQueue) {
            ApplyScriptAudioEvent(e, scene.GetWorld(), audioSystem, soundLibrary, audioSources,
                                  audioScriptRng);
        }
        // ---- M68b: この tick に生まれた波を「鳴る波」として出力レーンへ積む ----
        // ★tick 側で拾う (フレーム単位で Waves() を舐めると、数 tick しか生きない衝撃波を取りこぼす)。
        //   ここは積むだけで、実際に鳴らすのは AudioSourceSystem::Update。
        // ★bornTick == ctx.tickIndex の判定は、++ctx.tickIndex がこの関数の末尾にあることが前提
        if (ts.acoustic != nullptr && audioSystem.IsReady() && !audioSystem.IsSuspended()) {
            const std::vector<AcousticField::Wave>& waves = ts.acoustic->Waves();
            for (uint32_t slot = 0; slot < static_cast<uint32_t>(waves.size()); ++slot) {
                const AcousticField::Wave& wv = waves[slot];
                if (wv.active == 0 || wv.bornTick != ctx.tickIndex) {
                    continue;
                }
                PendingWaveShot shot;
                shot.ox = wv.ox;
                shot.oy = wv.oy;
                shot.oz = wv.oz;
                shot.tone = wv.tone;
                shot.amplitude = wv.amplitude;
                shot.maxRing = wv.maxRing;
                shot.bornTick = wv.bornTick;
                shot.source = wv.source;
                // 鳴らす音を決める (発音元の WaveSound → 床材の acousticSound。無ければ soundKey = 0 = tone マップ)
                ResolveWaveShotSound(scene.GetWorld(), wv.source, ts.acoustic->WaveSoundHint(slot),
                                     shot);
                audioSources.PushWaveShot(shot);
            }
        }
        // ---- M76f: 今 tick の接触からモーダル衝突音の候補を集める ----
        // AcousticField の有無に依存しない (ModalSound は場が無いシーンでも鳴る)。門は wave shot と同じ
        if (audioSystem.IsReady() && !audioSystem.IsSuspended()) {
            std::vector<PendingModalImpact> modalImpacts;
            CollectModalImpacts(scene.GetWorld(), solidContacts, ctx.fixedDt, ctx.tickIndex,
                                modalImpacts);
            for (const PendingModalImpact& impact : modalImpacts) {
                audioSources.PushModalImpact(impact);
            }
        }
    }
    audioQueue.clear();

    // ---- セーブ書出 (M51g): 出力レーン — tick 末ハッシュの後に書く。sim 状態は読み書きしないので
    // record/verify 中もゲートしない。再シムだけはゲートする ----
    if (pendingSaveSlot >= 0) {
        const int slot = pendingSaveSlot;
        pendingSaveSlot = -1;
        if (ts.resim) {
            // 要求の消費は上で済ませてある (溜めたまま抜けると次の tick で書いてしまう)
            MYE_LOG_INFO("[save] slot %d write skipped (re-simulating)", slot);
        } else {
            // シーンパスは assets 相対へ落として書く (プロジェクトを移動してもセーブが生きる)。assets 外はそのまま
            std::wstring sp = scene.SourcePath();
            if (sp.size() > assetsRoot.size() + 1
                && _wcsnicmp(sp.c_str(), assetsRoot.c_str(), assetsRoot.size()) == 0
                && sp[assetsRoot.size()] == L'\\') {
                sp = sp.substr(assetsRoot.size() + 1);
            }
            const std::wstring savePath = SaveGameFile::PathForSlot(saveDir, slot);
            if (SaveGameFile::Write(savePath, sp, scene.Persist())) {
                MYE_LOG_INFO("[save] slot %d written (%zu keys): %s", slot,
                             scene.Persist().Entries().size(),
                             WideToUtf8(savePath).c_str());
            }
        }
    }
    // ---- ロード消費 (M51g): pendingScene と同じセーフポイント。PersistStore を置換し、記録された
    // シーンを pendingScene へ積む (直下のブロックが同 tick でロードする)。
    // record/verify/netplay 中は no-op + WARN (リプレイはセーブ読込を跨がない) ----
    if (pendingLoadSlot >= 0) {
        const int slot = pendingLoadSlot;
        pendingLoadSlot = -1;
        if (Recording() || Verifying() || Networked()) {
            MYE_LOG_WARN("[save] LoadGame(slot %d) is a no-op during record/verify/netplay",
                         slot);
        } else {
            SaveGameData data;
            const std::wstring savePath = SaveGameFile::PathForSlot(saveDir, slot);
            if (SaveGameFile::Read(savePath, data)) {
                scene.Persist().Entries() = std::move(data.persist);
                if (!data.scenePath.empty()) {
                    pendingScene = data.scenePath; // assets 相対は下の消費で絶対化
                }
                MYE_LOG_INFO("[save] slot %d loaded (%zu keys)", slot,
                             scene.Persist().Entries().size());
            } else {
                MYE_LOG_WARN("[save] load failed: %s", WideToUtf8(savePath).c_str());
            }
        }
    }

    // ---- persist だけのロード (M70c) ----
    // PersistStore を置換するだけでシーンには触らない。ゲートは LoadGame と同じ
    if (pendingLoadPersistSlot >= 0) {
        const int slot = pendingLoadPersistSlot;
        pendingLoadPersistSlot = -1;
        if (Recording() || Verifying() || Networked()) {
            MYE_LOG_WARN("[save] LoadPersist(slot %d) is a no-op during record/verify/netplay",
                         slot);
        } else {
            SaveGameData data;
            const std::wstring savePath = SaveGameFile::PathForSlot(saveDir, slot);
            if (SaveGameFile::Read(savePath, data)) {
                scene.Persist().Entries() = std::move(data.persist);
                MYE_LOG_INFO("[save] slot %d persist loaded (%zu keys, scene untouched)", slot,
                             scene.Persist().Entries().size());
            } else {
                MYE_LOG_WARN("[save] persist load failed: %s", WideToUtf8(savePath).c_str());
            }
        }
    }

    // ---- シーン遷移 (M19.4): pendingScene が積まれていれば tick 末にロードする ----
    // ★必ず tick 末 (走査中の world 破棄を避ける)。world.Clear + carry-state リセット + RNG の
    //   決定論的再シードで、記録/検証とも同一 tick に同じ状態で新シーンが始まる
    if (!pendingScene.empty()) {
        std::wstring full = pendingScene;
        pendingScene.clear();
        if (full.find(L':') == std::wstring::npos) {
            full = assetsRoot + L"\\" + full; // assets ルート相対を絶対化
        }
        if (SceneSerializer::LoadFromFile(scene, full, [&managedHost]() {
                managedHost.OnSceneReloaded();
            })) {
            scene.GetWorld().Rng().Seed(0x4D794531ull); // 決定論的再シード (World 既定値)
            if (ts.sceneLoadSerial) {
                ++*ts.sceneLoadSerial;
            }
            ResetSimCarryState(ts);
            // 次 tick の物理より前に新シーンの破片資産を先読みする (起動ロードと同じ扱い)
            PreloadFractureAssets(scene.GetWorld());
            scriptHost.ClearStarted();
            if (ts.computeAbi) {
                ts.computeAbi->Shutdown(); // 旧シーンのスクリプトが握った GPU バッファを回収
            }
            if (ts.computeService) {
                ts.computeService->ReleaseAllBuffers(); // M91d: 旧シーンのスクリプトが作った ForEach 用バッファ
            }
            // M45: 旧シーンの SE を断ち、ハンドル採番も 0 から振り直す。
            // ★採番列は「スクリプトの呼出順」だけで決まる必要があるので、記録/検証の別なく必ずリセットする。
            // StopAll は SE だけを止める (BGM はシーンをまたいで鳴り続ける。M45f)
            audioSystem.StopAll();
            // 旧シーンの音源キャッシュと、M68b の一発再生キュー + 残響の上書きを降ろす
            audioSources.Reset(audioSystem);
            audioHandleSeq = 0;
            MYE_LOG_INFO("[scene] loaded: %s", WideToUtf8(full).c_str());
        } else {
            MYE_LOG_WARN("[scene] load failed: %s", WideToUtf8(full).c_str());
        }
    }

    ++ctx.tickIndex;
}

uint64_t SpawnEffectRequest(Scene& scene, PrefabLibrary& prefabLibrary, const std::wstring& assetsRoot,
                            const EffectSpawnRequest& req)
{
    uint64_t hash = req.prefabHash;
    std::wstring full;
    if (hash == 0) {
        full = Utf8ToWide(req.prefabKey);
        if (!PrefabLibrary::IsComposePath(full)) {
            full += PrefabLibrary::kPrefabSuffix; // 既定は従来どおり (既存キー互換)
        }
        if (full.find(L':') == std::wstring::npos) {
            full = assetsRoot + L"\\" + full; // assets ルート相対を絶対化
        }
        hash = PrefabLibrary::HashForPath(full);
        if (!prefabLibrary.Contains(hash)) {
            prefabLibrary.LoadFromFile(full);
        }
    }
    // ★親の有無は null id そのもので判定する (M70d。index / generation の 0 判定にすると、
    //   実在エンティティ {0,0} を親に渡したときに黙ってルート生成になる)
    const bool hasParent = !MyeEntityIdIsNull(req.parent);
    const uint64_t parentFid =
        hasParent ? scene.EnsureFileId(EntityID{ req.parent.index, req.parent.generation }) : 0;
    const uint64_t rootFid = Prefab::Instantiate(scene, prefabLibrary, hash, parentFid, req.reservedRootFid);
    if (rootFid == 0) {
        if (req.prefabHash != 0) {
            MYE_LOG_WARN("PlayEffect: prefab not found: hash %016llx", static_cast<unsigned long long>(req.prefabHash));
        } else {
            MYE_LOG_WARN("PlayEffect: prefab not found: %s", WideToUtf8(full).c_str());
        }
        return 0;
    }
    const EntityID root = scene.FindByFileId(rootFid).Id();
    if (auto* t = scene.GetWorld().GetComponent<LocalTransform>(root)) {
        t->position = { req.pos.x, req.pos.y, req.pos.z };
    }
    return rootFid;
}

} // namespace mye
