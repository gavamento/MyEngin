//====================================================================================
//                          ModalSoundLibrary.h
//  MyEngine/ 秋田蓮音                                                      09/16/2026
//                                          .dmnet モデル管理 + メッシュ毎の特徴マップの非同期焼き
//====================================================================================
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <DirectXMath.h>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Engine/Modal/CpuModalBackend.h"
#include "Engine/Engine/Modal/ModalFeatureMap.h"

namespace mye {

struct RenderResources;

// 焼く形の指定 (M76j)。1 メッシュそのまま (parts 1 件・identity) か、複数メッシュを発音元ローカル空間へ
// 変換して合体した形か。解決規則の正本は Audio/ModalAudio.cpp の ResolveModalMesh。
// Modal/ は World を知らない層なので、ここは値だけを持つ (階層を辿るのは Audio 側)
struct ModalMeshPart {
    AssetID mesh = {};
    DirectX::XMFLOAT4X4 toSource = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; // メッシュローカル → 発音元ローカル
    bool identity = true; // true なら toSource を掛けない (単体経路の頂点をビット単位で保つ)
};

struct ModalMeshRef {
    // キャッシュのキー。単体なら mesh そのもの、合成ならパーツ列 (mesh + toSource の生ビット) のハッシュ。
    // 合成の .msfm 表での登録名は GatherGeometry が作る ("guid://<16hex>#modal#<id 16hex>")
    AssetID id = {};
    bool composite = false;
    std::vector<ModalMeshPart> parts; // 合成の連結順 (呼び出し側で決定論的に整列済み)

    bool IsNull() const
    {
        return id.IsNull();
    }
    bool IsComposite() const
    {
        return composite;
    }
    // 1 メッシュそのまま (ID もキーもメッシュの AssetID と同じ)
    static ModalMeshRef Single(AssetID mesh)
    {
        ModalMeshRef r;
        r.id = mesh;
        if (!mesh.IsNull()) {
            r.parts.push_back(ModalMeshPart{ mesh });
        }
        return r;
    }
};

enum class ModalState : uint8_t {
    Missing, // mesh 未登録 / CPU 頂点なし (キャッシュしない。後から登録され得る)
    Baking,  // ジョブ投入済み、結果待ち
    Ready,   // 特徴マップあり、Get() で取れる
    Failed,  // ボクセル化/推論が失敗 (WARN 1 回)
    NoModel, // .dmnet 未ロード
};

// メッシュ (AssetID) → ModalFeatureMap の非同期焼き。TextureLibrary::AsyncWorker と同型のワーカー。
// 背景: docs/history/audio-acoustic-ui-script.md「Modal/ModalSoundLibrary.h」
// ボクセル化は常にワーカー、推論はバックエンドの RunsOnWorkerThread() でワーカー / メインスレッド
// (Pump()、1 フレーム 1 ジョブ) が切り替わる。
// ★.msfm の読み書きはメインスレッドのみ (CookedCache は非スレッドセーフ)。
// ★Prepare() と Infer() を同時に呼ばない。ReloadModel() はワーカーの手持ちジョブが尽きるまで待ってから
//   Prepare をやり直す
class ModalSoundLibrary {
public:
    ~ModalSoundLibrary();

    void Init(RenderResources* resources)
    {
        resources_ = resources;
    }
    void SetBackend(std::unique_ptr<ModalInferenceBackend> backend);
    // name: "cpu" か "d3d11cs"。"d3d11cs" は未実装なので WARN を出して CPU へ縮退する。未知の綴りは false
    bool SetBackendByName(const std::string& name);
    const char* BackendName() const
    {
        return backend_ ? backend_->Name() : "none";
    }

    // .dmnet を読み、バックエンドへ Prepare する。失敗は WARN + false (以後 NoModel のまま)。
    // 成功したパスを覚えておき、ReloadModel() の再入に使う
    bool LoadModel(const std::wstring& path);
    // ワーカーの手持ちジョブが尽きるのを待ってから、直前に LoadModel した path を読み直す
    // (ReloadHub がホットリロードから呼ぶ)。モデル未ロードなら false
    bool ReloadModel();

    // AssetID 版は ModalMeshRef::Single への委譲 (selftest / --modal-bake はメッシュ単位)
    ModalState Request(AssetID mesh)
    {
        return Request(ModalMeshRef::Single(mesh));
    }
    ModalState Request(const ModalMeshRef& ref);
    const ModalFeatureMap* Get(AssetID mesh) const;
    const DmNetHeader* Header() const
    {
        return net_ ? &net_->header : nullptr;
    }

    void Pump(); // メインスレッド: ワーカー結果の取り込み + GPU 推論の 1 フレーム 1 ジョブ

    // 直接登録 (selftest / 手続き生成メッシュ用)。同 ID は差し替え
    void Register(AssetID id, ModalFeatureMap map);
    void Clear();
    void Shutdown();

    // 同期焼き (selftest / --modal-bake 用)。ボクセル化 + 推論をこのスレッドで即座に行う。
    // 成功で Ready、失敗で Failed (どちらも cache_ に反映してから返す)
    bool BakeSync(AssetID mesh)
    {
        return BakeSync(ModalMeshRef::Single(mesh));
    }
    bool BakeSync(const ModalMeshRef& ref);

    // dirty (未保存) な .msfm 表を全部まとめて書き出す。UpdateTableEntry は毎回は保存しない
    // (焼くたびに表全体を書き直すと累積 I/O が枚数の 2 乗で増える)。Shutdown() と --modal-bake の
    // バッチ末尾が呼ぶ。定常の安全網は srcPath ごとの自動 flush (FlushOneTable) が受け持つ
    void FlushDirtyTables();

private:
    struct Entry {
        ModalState state = ModalState::Missing;
        ModalFeatureMap map;
    };

    struct Job {
        uint64_t meshId = 0;
        std::string meshName;
        std::vector<DirectX::XMFLOAT3> positions;
        std::vector<uint32_t> indices;
        std::shared_ptr<const DmNet> net; // enqueue 時点の重みを掴む (差し替え中でも一貫させる)
    };
    struct JobResult {
        uint64_t meshId = 0;
        std::string meshName;
        std::shared_ptr<const DmNet> net;
        bool ok = false;
        std::string err;
        ModalFeatureMap map;
        // RunsOnWorkerThread()==false (GPU) のときは、ワーカーはボクセル化だけ済ませて
        // ここへグリッドを渡し、Pump() (メインスレッド) が Infer 以降を仕上げる
        bool needsMainInfer = false;
        modal::VoxelGrid grid;
    };

    // ref の全パーツの CPU 頂点を集め、toSource を掛けて 1 本の三角形列へ連結する
    // (Request / BakeSync が共有する唯一の手順)。1 パーツでも未登録 / CPU 頂点なしなら false
    // (= Missing。キャッシュしない)。nameOut は .msfm 表のキー (単体はメッシュの登録名)
    bool GatherGeometry(const ModalMeshRef& ref, std::vector<DirectX::XMFLOAT3>& positions,
                        std::vector<uint32_t>& indices, std::string& nameOut) const;
    // .msfm 表に今の .dmnet で焼いた結果があれば cache_ へ載せて true (Request / BakeSync 共通)
    bool TryLoadFromTable(uint64_t id, const std::string& name);

    void EnsureWorker();
    void WorkerLoop();
    void FinishResult(JobResult&& r);

    using CookTable = std::vector<std::pair<std::string, ModalFeatureMap>>; // key 昇順
    CookTable& LoadTable(const std::wstring& srcPath);
    void SaveTable(const std::wstring& srcPath, const CookTable& table);
    void UpdateTableEntry(const std::wstring& srcPath, const std::string& meshName,
                          const ModalFeatureMap& map);
    // srcPath 1 本だけを flush し、dirty フラグとカウンタを両方リセットする
    // (FlushDirtyTables() の単一テーブル版。自動 flush のトリガから呼ぶ)
    void FlushOneTable(const std::wstring& srcPath);

    RenderResources* resources_ = nullptr;
    std::unique_ptr<ModalInferenceBackend> backend_;
    std::shared_ptr<const DmNet> net_;
    std::wstring modelPath_;

    std::unordered_map<uint64_t, Entry> cache_;
    std::unordered_set<uint64_t> warnedFailed_; // WARN は 1 回だけ
    std::unordered_map<std::wstring, CookTable> tables_;
    std::unordered_set<std::wstring> dirtyTables_; // FlushDirtyTables() で保存する srcPath の集合
    // srcPath (= モデルファイル) ごとの更新カウンタ。kFlushEveryNUpdates 件たまったらそのモデルの表だけを
    // flush する (異常終了で失うのは 1 モデルにつき高々 N-1 件。無関係なモデルの表は巻き込まない)
    std::unordered_map<std::wstring, int> dirtyUpdateCounts_;
    static constexpr int kFlushEveryNUpdates = 20;

    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Job> jobQueue_;
    std::deque<JobResult> doneQueue_;
    bool workerStarted_ = false;
    bool workerStop_ = false;
    bool busy_ = false; // ワーカーがジョブ処理中か (ReloadModel のドレイン待ちに使う)
};

// モジュール注入 (convexcol:: / physmat:: と同じ流儀)。EngineLoop が起動時に Install し
// 終了時に外す。AudioSourceSystem / Inspector プレビューが実体解決に使う。メインスレッド専用
namespace modalsound {
void Install(ModalSoundLibrary* lib);
ModalSoundLibrary* Library();
bool IsReady(AssetID mesh); // 未接続/未登録は false
const DmNetHeader* Header(); // 未接続/モデル未ロードは nullptr
} // namespace modalsound

// 「プロジェクト assets\deepmodal → エンジン assets\deepmodal」の 2 ルートで deepmodal.dmnet を解決する。
// どちらにも無ければ空 (NoModel のまま起動を続ける)
std::wstring ResolveDeepModalPath(const std::wstring& assetsRoot);

} // namespace mye
