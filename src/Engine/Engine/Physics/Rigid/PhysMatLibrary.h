#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "nlohmann/json.hpp"

#include "Engine/Core/Ecs/EntityID.h"

namespace mye {

// ---- 物理マテリアル資産 (.physmat.json、M59a1) ----
// 背景とプリセットの換算表: docs/history/physics-replay.md「Physics/Rigid/PhysMatLibrary.h」
// 剛体ソルバへ流し込む材料特性。単位系は SI (m / kg / s)。キーを足すのは構造体の末尾
// (FromJson は contains + 既定値の前方互換読み)。
// 値はワールドハッシュ非対象 (メッシュコライダーと同じ「再生時に同じ資産がある」前提)。
// 読み書きは起動走査 / ReloadHub / エディタのメインスレッドのみ。
// GPa 級の剛性はここに置かない (XPBD compliance 側で扱う)
struct PhysMat {
    uint64_t hash = 0; // = GUID (PhysMatLibrary のキー)
    std::string name;
    std::wstring path;

    float density = 1000.0f;        // kg/m^3。Rigidbody.useDensity が質量導出に使う
    float staticFriction = 0.5f;    // μs (静止摩擦の上限、M59f2)
    float dynamicFriction = 0.5f;   // μd (既存 Collider.friction に対応する側)
    float restitution = 0.0f;       // e (0..1)
    float rollingResistance = 0.0f; // 転がり抵抗係数 (M59f2)
    float dragCoefficient = 0.47f;  // Cd 既定 (M59b の Aero が上書き可能)
    // ---- M60d 追加 (末尾 append。旧ファイルは contains 無し = 0 で従来どおり) ----
    // 粘着力 [N] (面積あたりではない)。接触の法線インパルス下限を負まで開く。
    // 結合則は min (弱いほうが勝つ)。0 = 従来とビット同一 (存在ゲート)
    float adhesion = 0.0f;
    // ---- M65c 追加 (末尾 append。旧ファイルは contains 無し = 0 = 無音) ----
    // 床材が決める音。材質が効くのは「発音時の振幅」と「到達上限」の 2 つだけ
    // (★伝播中の吸収はやらない。正本: AcousticField.h)。0 = 無音が既定 (存在ゲート)
    float acousticLoudness = 0.0f; // 発音時の振幅 (原点でのエネルギー)。0 = 無音
    float acousticRadiusM = 0.0f;  // 到達距離 [m]。maxRing = radiusM / cellSize (切り捨て)
    int32_t acousticTone = 0;      // 音色 0..3 (AcousticDebugDraw の kToneColors が色の正本)
    // ---- ImpactSynth 追加 (末尾 append。旧ファイルは contains 無し = 空) ----
    // この材質を踏んだ / 叩いたときに鳴らす .sound.json (または .impact.json) の名前キー。
    // 空 = AcousticAudio の tone マップ (toneSound0..3) に従う。音レーン専用 (sim は読まない)
    std::string acousticSound;
    // ---- Deep-Modal 追加 (M76a、末尾 append。旧ファイルは contains 無し = 参照材質のまま) ----
    // BuildModes (ModalSynth.h) の材質スケール則が読む値。
    // ★poissonRatio だけは保持のみ (ランタイムは読まない)。読み始めるときは ADR-020 を改訂する
    float youngsModulus = 0.0f; // Pa。0 = 参照材質のまま (BuildModes の σ1 = 1)
    float poissonRatio = 0.3f;  // 無次元。FEM / 参照材質メタデータ用 (ランタイムは未使用)
    float rayleighAlpha = 0.0f; // Rayleigh 減衰の質量項 [1/s]
    float rayleighBeta = 0.0f;  // Rayleigh 減衰の剛性項 [s]
};

// 列挙 1 件 (AssetRef ピッカー / Asset Browser 用。SoundEntry 範型)
struct PhysMatEntry {
    uint64_t hash = 0;
    std::string name;
};

// 登録済み .physmat.json の管理 (SoundLibrary 範型)。EngineLoop が所有し physmat:: で注入
class PhysMatLibrary {
public:
    static uint64_t HashForPath(const std::wstring& path);

    uint64_t LoadFromFile(const std::wstring& path);          // 失敗時 0
    uint64_t Register(const std::wstring& path, PhysMat mat); // 返り値 = hash

    const PhysMat* Get(uint64_t hash) const;
    bool Contains(uint64_t hash) const { return mats_.find(hash) != mats_.end(); }
    std::vector<PhysMatEntry> Enumerate() const; // 名前昇順 (ハッシュの反復順を表に出さない)

    static nlohmann::json ToJson(const PhysMat& m);
    // 読み値は Sanitize 済みで返す。物理マテリアルでない JSON ("physmat" キー無し) は false
    static bool FromJson(const nlohmann::json& j, PhysMat& out);

    // NaN / 負値 / 範囲外の防波堤。★ソルバより手前で必ず 1 回通すこと
    // (結合則に NaN が入ると 2 台の結果が割れる。止められるのはここだけ)
    static void Sanitize(PhysMat& m);

private:
    std::unordered_map<uint64_t, PhysMat> mats_;
};

// モジュール注入 (meshcol:: と同じ流儀。EngineContext を汚さない)。
// EngineLoop が起動時に Install し、終了時にライブラリ破棄前に必ず外す。メインスレッド専用
namespace physmat {
void Install(PhysMatLibrary* lib);
PhysMatLibrary* Library();          // 未接続 = nullptr (起動走査 / ReloadHub / エディタ UI 用)
const PhysMat* Resolve(AssetID id); // 未接続 / 未登録 / null ID = nullptr (M59a2 のソルバ解決用)
} // namespace physmat

} // namespace mye
