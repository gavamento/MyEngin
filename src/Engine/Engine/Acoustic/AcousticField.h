//====================================================================================
//                          AcousticField.h
//  MyEngine/ 秋田蓮音                                                      09/01/2026
//                                          音響の場（波スロット表＝sim 状態／占有グリッド＝導出値）
//====================================================================================
#pragma once
#include <cstdint>
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Engine/Acoustic/AcousticGrid.h"

namespace mye {

class World;
struct SolidContact;

// 音響の「場」(M65a、計画 hushed-rippling-beacon)。ECS 外の sim 状態。
// 背景: docs/history/audio-acoustic-ui-script.md「Acoustic/AcousticField.h」
//
// ★sim 状態は波スロット表 (waves_) だけ。占有・距離場・残光は全部導出値。
//   sim 状態は 3 点セットで運ぶ: 池 (waves_) + ハッシュ節 (WorldHasher::HashAcousticWaves)
//   + snapshot 節 (SimSnapshot の 'ACU1')。片方だけだと巻き戻し / ロールバックで割れる。
// ★伝播中に材質で減衰させない (エネルギーが経路依存になり、セル配列が sim 状態に落ちる)。
// ★復元 (snapshot / ロールバック) の後は Invalidate() を呼ぶ。次の Sync が ring 0 から引き直す
//   (「増分で育てた場」と「引き直した場」のビット同一は AcousticSelfTest が固定)
class AcousticField {
public:
    // 波 1 本。全状態がここに閉じる (距離場は占有グリッドから引き直せる)。
    // ★member を足したら HashAcousticWaves と SimSnapshot の Write/ReadAcoustic の両方へ足し、
    //   kSimSnapshotVersion を bump する
    struct Wave {
        uint32_t active = 0;             // 0 = 空きスロット
        EntityID source = kNullEntity;   // 発音元 (自分の音を自分で聞かない除外に使う)
        int32_t ox = 0, oy = 0, oz = 0;  // 原点セル
        uint32_t ring = 0;               // 現在のリング (0 = 原点だけ確定)
        uint32_t maxRing = 0;            // ここまで進んだら消える
        uint32_t ticksPerRing = 1;       // 分周
        uint32_t phase = 0;              // 分周のカウンタ
        float amplitude = 0.0f;          // 原点での大きさ
        uint32_t tone = 0;               // 音色 0..3
        uint64_t bornTick = 0;           // 診断用 + 出力レーンが「この tick に生まれた波」を拾う鍵
    };

    // 同時に走れる波の本数。満杯の Emit は最古を潰さず false (例外は Emit の agentPriority)。
    // ★変えるときは RenderView::kAcousticWaveSlots / MYE_ACOUSTIC_WAVE_SLOTS (check_rules 規則 9)、
    //   見通しマスクのビット幅 (FrontMask は uint32 = 32 本まで)、kSimSnapshotVersion を同時に動かす
    static constexpr uint32_t kMaxWaves = 32;

    // 1 tick に衝撃音として立てる波の上限 (M65c)。key 昇順で先着が取る
    // (大きさで選ぶと順序が float で決まる — 順序を決めるものは全部整数)
    static constexpr uint32_t kMaxImpactsPerTick = 4;

    AcousticField();

    // 波ごとの距離場 (M65b)。導出値 (ハッシュにも snapshot にも入らない)
    struct WaveField {
        // 原点セルを含む局所ボックス (グリッドでクリップ済み。軸方向 maxRing セルより外へは届かない)
        int32_t x0 = 0, y0 = 0, z0 = 0;
        int32_t sx = 0, sy = 0, sz = 0;
        uint32_t maxDist = 0;                     // maxRing * kFaceCost
        std::vector<uint16_t> dist;               // kUnreached = 未到達
        std::vector<uint8_t> parentDir;           // 親の方角 (kNeighbors の index)。kNoParent = 無し
        std::vector<std::vector<int32_t>> buckets; // Dial 法のバケット (index = チャンファ距離)
    };
    static constexpr uint16_t kUnreached = 0xFFFFu;
    static constexpr uint8_t kNoParent = 0xFFu;

    // ボリュームを探し、必要なら占有と距離場を焼き直す。音響フェーズ (3.4) の先頭で毎 tick。
    // AcousticVolumeComponent が 1 個も無ければ最初の走査で return する (存在ゲート)
    void Sync(World& world);

    // 波を 1 本立てる。最小 index の空きスロットを使う。
    // ★満杯なら最古を潰さず false (潰すと満杯時の挙動が到着順に依存する)。
    // 原点セルが閉じていれば 26 近傍を表の順に探して最初の開セルへ寄せる。無ければ false。
    // soundHint = 発音の元になった PhysMat のハッシュ (0 = 無し)。音レーン専用 (WaveSoundHint)。
    // agentPriority = 敵の声の優先。非 null かつ source が AgentBrain 持ちなら、満杯でも
    //   AgentBrain を持たない発音元のうち bornTick 最小の波 (同値は slot 最小) を追い出して立てる
    bool Emit(EntityID source, float wx, float wy, float wz, float loudness, float radiusM,
              uint32_t tone, uint32_t ticksPerRing, uint64_t tick, uint64_t soundHint = 0,
              World* agentPriority = nullptr);

    // AcousticEmitterComponent の発音要求を波に変える。entity.index 昇順で処理し、
    // 消費した pendingLoudness は 0 へ戻す。満杯なら要求は捨てる (次 tick へ持ち越さない)。
    // 足音 (autoFootstep) も同じループで pending へ書く = スクリプトの要求と同じ 1 本の道を通る。
    // dt は固定 tick 長 (歩幅の積算に使う唯一の実数)
    void DrainEmitters(World& world, float dt, uint64_t tick);

    // 前 tick のソリッド接触から衝撃音を作る (M65c)。key 昇順。接触は物理 (3.6) の出力なので
    // 音響 (3.4) が読むのは 1 tick 古い。「載っているだけ」を鳴らさないため、その接触が支えている
    // 重さぶんの力積 (質量 x 重力 x dt) を差し引いてから閾値に掛ける
    void DrainImpacts(World& world, const std::vector<SolidContact>& contacts, float dt,
                      uint64_t tick);

    // 全アクティブ波を 1 tick ぶん進める (分周を見て 1 リング前進、maxRing 超えで消す)。
    // 同じループで AcousticListenerComponent の鏡も書く (M65f)。
    // ★到達判定に別の距離式や別の走査を持たない (「聞こえた場所」と「光った場所」の一致は、
    //   同じ dist 配列と同じ EnergyAt から出ていることが根拠)。
    // ★鏡を配るのは波ごとのループ。バケットの内側で配ると Rebuild() のたびに過去の到達が再通知される。
    // world == nullptr なら伝播だけ行う (セルフテスト経路)
    void Advance(World* world, uint64_t tick);

    // ---- 距離場の読み出し (描画 / AI / デバッグ線が使う) ----
    // グリッドセル -> その波でのチャンファ距離。範囲外・未到達は kUnreached
    uint16_t DistanceAt(uint32_t slot, int32_t cx, int32_t cy, int32_t cz) const;
    // 同じく親の方角 (kNeighbors の index)。原点と未到達は kNoParent
    uint8_t ParentDirAt(uint32_t slot, int32_t cx, int32_t cy, int32_t cz) const;
    const WaveField& FieldOf(uint32_t slot) const { return fields_[slot]; }

    // 全アクティブ波の距離場を ring 0 から引き直す (占有の焼き直し直後 / snapshot 復元後の最初の Sync)
    void Rebuild();

    // シーン遷移時の全消し (TickRunner の LoadScene 反映ブロックから)
    void Reset();

    // 導出値を捨てて次の Sync で引き直させる。snapshot 復元の直後に必ず呼ぶ
    void Invalidate() { derivedValid_ = false; }

    bool HasVolume() const { return grid_.Valid(); }
    const AcousticGridDesc& Grid() const { return grid_; }
    EntityID VolumeOwner() const { return owner_; }
    int32_t NavCellRatio() const { return navRatio_; }
    bool DerivedValid() const { return derivedValid_; }
    uint64_t StaticSignature() const { return staticSig_; }

    // 占有 (0 = 開 / 1 = 閉)。閉セルは波が訪れない
    const std::vector<uint8_t>& Occupancy() const { return occupancy_; }
    bool IsSolid(int32_t cx, int32_t cy, int32_t cz) const;

    // ---- 残光ボリューム (M65d) ----
    // ★ここから下は描画レーン (ハッシュにも snapshot にも入らない)。巻き戻し後の見せ方は
    //   呼び手 (TimeTravel) が ResetVisual で決める。
    // ★書き込みは距離を確定したその場 (WriteShell)。別ループに分けない (聞こえる場所と光る場所がずれる)。
    // 1 セル 1 バイト (EncodeGlow の符号化済み値)。波が 1 本も光るまで確保しない
    void DecayVisual(float perTick);
    void ResetVisual();
    const std::vector<uint8_t>& Glow() const { return glow_; }
    // 0 = 全セルが 0 (= 転送する意味が無い)。RenderSystem のゲートはこれを見る
    bool VisualActive() const { return visualActive_; }
    // 内容が変わるたびに +1。GPU 側は「前回転送した通番と違うときだけ」上げ直す
    uint32_t VisualSerial() const { return visualSerial_; }
    // ---- 残光の見た目パラメータ (M65h)。AcousticVolume から Sync が写す鏡 (描画レーン専用) ----
    float GlowKeepPerTick() const { return glowKeepPerTick_; } // 0 = 既定 (DecayVisual 側でガード)
    float GlowIntensity() const { return glowIntensity_; }
    float GlowAlbedoMix() const { return glowAlbedoMix_; }     // Sync で [0,1] に丸め済み
    static constexpr int32_t kGlowDecayEveryMax = 16;
    int32_t GlowDecayEveryTicks() const { return glowDecayEveryTicks_; } // [1, Max] に丸め済み
    // この tick に DecayVisual を回すか。★位相は tick 番号そのもの (自前のカウンタを持たない =
    //   snapshot に載せる状態を増やさない)
    bool ShouldDecayVisual(uint64_t tick) const
    {
        return glowDecayEveryTicks_ <= 1 || tick % static_cast<uint64_t>(glowDecayEveryTicks_) == 0;
    }

    // ---- 解析的な波面 = 「描画だけ円」 ----
    // ★描画レーン (ハッシュにも snapshot にも入らない)。チャンファの等距離面は八角形なので、
    //   sim はそのままにして絵だけ真円にする。材料は 3 つ:
    //   (1) 波ごとの先読み距離場 = sim と同じ伝播を数リング先まで回したもの
    //   (2) セルごとの見通しビット (FrontMask)。先読みのチャンファ距離が直線距離の 1.14 倍以内の
    //       セルだけ立てる。角を曲がって届くセルは立てない (残光の形のまま)
    //   (3) 波ごとの描画パラメータ (FrontWave)。シェーダ側は acoustic_common.hlsli の AcousticFront
    // ★見えている所と敵に届く所は最大で半径の約 10% ずれる
    struct FrontWave {
        float ox = 0.0f, oy = 0.0f, oz = 0.0f; // 原点セルの中心 [world]
        float radiusM = 0.0f;       // 現在の波面半径 [m] (分周の位相で tick 内を補間済み)
        float amplitude = 0.0f;
        float maxDistM = 0.0f;      // ここで EnergyAt が 0 になる (= maxRing * cellSize)
        float ticksPerMetre = 0.0f; // 減衰の時間換算: 波面が過ぎてからの tick 数 = (R - d) * これ
        float extraAgeTicks = 0.0f; // 消えた波の名残 (消えてからの tick 数)。生きている波は 0
        uint32_t active = 0;
    };
    // 消えた波の円をこの tick 数だけ描き続ける (残光が 227 tick で消えるのに合わせる)
    static constexpr uint64_t kFrontLingerTicks = 240;
    // 先読みと見通しビットを今 tick の波スロット表から作り直す。TickRunner が Advance と
    // DecayVisual の後に呼ぶ (resim では飛ばす)
    void UpdateFrontPreview(uint64_t tick);
    const std::vector<uint32_t>& FrontMask() const { return front_; }
    const FrontWave* FrontWaves() const { return frontWaves_; }
    bool FrontActive() const { return frontActive_; }
    uint32_t FrontSerial() const { return frontSerial_; }
    // 先読み距離場の読み出し (selftest / デバッグ用。sim の DistanceAt と同じ契約)
    uint16_t FrontPreviewDistanceAt(uint32_t slot, int32_t cx, int32_t cy, int32_t cz) const;

    // 波スロット表。書き換えてよいのは SimSnapshot / セルフテスト / 音響システム本体だけ
    const std::vector<Wave>& Waves() const { return waves_; }
    std::vector<Wave>& WavesForSnapshot() { return waves_; }
    bool AnyWaveActive() const;
    // 波 slot の床材ヒント (Emit の soundHint)。ハッシュにも snapshot にも入らない並列配列。
    // 復元後の古い波は 0 に見える (出力レーンは「この tick に生まれた波」しか読まない)
    uint64_t WaveSoundHint(uint32_t slot) const
    {
        return slot < waveSoundHint_.size() ? waveSoundHint_[slot] : 0ull;
    }

    // 聴者 1 人ぶんの走査結果 (M65f)。entity.index 昇順で作る = 決定論のタイブレーク
    struct ListenerSite {
        EntityID entity = kNullEntity;
        int32_t cx = 0, cy = 0, cz = 0;
        struct AcousticListenerComponent* mirror = nullptr; // tick 内は安定 (構造変更は tick 末)
    };

    // ---- セルフテスト専用 ----
    // World を組まずに占有を直接与える (迷路を手組みして伝播を検査するため)
    void DebugSetGrid(const AcousticGridDesc& grid, std::vector<uint8_t> occupancy);

private:
    // 静的コライダを走査して占有を焼く。コライダの AABB 内セルだけを形状判定に掛ける
    void BakeOccupancy(World& world, uint32_t blockLayerMask);

    // ---- 距離場 (M65b) ----
    void SeedWave(uint32_t slot);            // 局所ボックスを確保して原点だけ置く (+ 残光の原点)
    void AdvanceWaveOneRing(uint32_t slot);  // バケット [ring*11, (ring+1)*11) を処理
    // 上 2 つの中身。sim の距離場 (fields_) と先読み (previews_) が同じ関数を通る。
    // shellSlot >= 0 のときだけ残光へ焼く (先読みは焼かない)
    void SeedField(const Wave& w, WaveField& f) const;
    void RelaxOneRing(const Wave& w, WaveField& f, uint32_t ring, int32_t shellSlot);

    // 残光へ 1 セル焼く (M65d)。距離を確定した直後にその場で呼ぶ。合成は max (塗り順に依らない)
    void WriteShell(uint32_t slot, int32_t cx, int32_t cy, int32_t cz, uint32_t dist);

    // 今のリングで新たに確定した (dist が [(ring-1)*11, ring*11) の) セルに居る聴者へ到達を配る (M65f)。
    // world は聴者の「聞かない音」(hearAgents) の判定に使う。null なら音源を調べない
    void DeliverArrivals(uint32_t slot, const std::vector<ListenerSite>& sites, uint64_t tick,
                         World* world);

    // 聴者セルから親方向を遡って音源セルへ戻る。戻り値 = 遡れたか (false = 距離場が壊れている)
    bool TraceToOrigin(uint32_t slot, int32_t cx, int32_t cy, int32_t cz, int32_t& outX,
                       int32_t& outY, int32_t& outZ) const;

    AcousticGridDesc grid_;             // 導出値 (ボリュームのコンポーネントから毎 tick 組む)
    EntityID owner_ = kNullEntity;      // 採用したボリューム (entity.index 最小の active な 1 個)
    int32_t navRatio_ = 2;              // 導出値
    std::vector<uint8_t> occupancy_;    // 導出値
    uint64_t staticSig_ = 0;            // 導出値。静的コライダの署名 (変化で焼き直す)
    bool derivedValid_ = false;         // 導出値が現在の world と整合しているか
    std::vector<WaveField> fields_;     // 導出値。waves_ と同じ長さ・同じ slot
    std::vector<Wave> waves_;           // ★sim 状態。常に kMaxWaves 本 (空きは active=0)
    std::vector<uint64_t> waveSoundHint_; // 音レーン専用 (WaveSoundHint)。waves_ と同じ slot
    // ---- 描画レーン (M65d)。ハッシュにも snapshot にも入らない ----
    std::vector<uint8_t> glow_;         // 残光。空 = 一度も光っていない
    bool visualActive_ = false;         // 非ゼロのセルが在るか (全 0 になったら false へ戻る)
    uint32_t visualSerial_ = 0;         // 内容が変わるたびに +1 (転送の要否判定)
    // M65h: AcousticVolume の見た目パラメータの鏡 (Sync が毎回写す。描画レーン)
    float glowKeepPerTick_ = 0.0f;      // 0 = kGlowDecayPerTick (既定)
    float glowIntensity_ = 1.0f;
    float glowAlbedoMix_ = 0.0f;        // [0,1] に丸め済み
    int32_t glowDecayEveryTicks_ = 1;   // [1, kGlowDecayEveryMax] に丸め済み
    // ---- 解析的な波面 (描画レーン。上の FrontWave の説明を参照) ----
    struct FrontPreview {
        // sim の波の写し (消えた後も名残のあいだ持つ)。★maxRing だけ sim の 13/11 倍に広げてある
        // (同じ上限で止めると見通しビットが八角形で切れ、円の縁が階段になる)
        Wave wave;
        uint32_t simMaxRing = 0; // sim の本当の maxRing (円の到達上限はこちら)
        WaveField field;        // 先読み距離場
        uint32_t ring = 0;      // 先読みで確定したリング (sim の wave.ring より先)
        uint64_t deadTick = 0;  // 0 = 生きている。それ以外 = sim から消えた tick
        bool valid = false;
    };
    std::vector<FrontPreview> previews_; // waves_ と同じ slot
    std::vector<uint32_t> front_;        // セルごとの見通しビット (bit s = slot s)。空 = 無し
    FrontWave frontWaves_[kMaxWaves] = {};
    bool frontActive_ = false;
    uint32_t frontSerial_ = 0;
};

} // namespace mye
