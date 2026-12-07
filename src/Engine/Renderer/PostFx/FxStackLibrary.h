//====================================================================================
//                          FxStackLibrary.h
//  MyEngin/ 秋田蓮音                                                       12/07/2026
//                                          fxstack 文書の GUID 別台帳 (メモリ上の未保存文書を持つ)
//====================================================================================
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Renderer/PostFx/FxStackAsset.h"

namespace mye {

// fxstack 文書を GUID で持つ台帳。D3D 型を持たない。所有者は RenderResources (エンジンに 1 つ)。
// メインスレッド専用。
//
// 未保存 (dirty) の文書はメモリが正本で、ディスクの書き換えでは上書きしない。
// 未保存でない文書はファイルの更新時刻を見て、変わっていれば Get が読み直す。
// 描画 (RenderSystem::ResolveFxStack) とエディタ (ルック窓・Inspector・シーン保存) が同じ台帳を読むので、
// 適用しただけの未保存の値が描画に出る
class FxStackLibrary {
public:
    // Get の結果。doc が null = 読めない (パスが解決できない / ロード失敗)。
    // revision は文書の中身が変わるたびに増える (台帳全体で単調。別の GUID とも重ならない)
    struct Snapshot {
        const FxStackAsset* doc = nullptr;
        uint64_t revision = 0;
    };

    // 台帳が guid を扱えるか。未保存の文書がある、またはパスへ解決できる
    bool Has(AssetID guid) const;

    // guid の文書を返す。doc は同じ guid の次の Get / SetDocument / Reserve までの間だけ使う
    // (他の guid を足してもアドレスは動かないが、中身は上書きされる)。
    // 未保存でなければ、ファイルの更新時刻が変わっていたときここで読み直す
    Snapshot Get(AssetID guid);

    // メモリ上の文書を差し替えて未保存にする。guid が台帳に無ければ作る
    void SetDocument(AssetID guid, FxStackAsset doc);

    // まだファイルが無い GUID の新規文書を予約する (空の文書・未保存)。path は Save の書き先。
    // 空の path は不可 (false)。AssetDatabase::GuidForPath(createIfMissing) で取った GUID を渡す想定
    bool Reserve(AssetID guid, const std::wstring& path);

    // 未保存印を消す。呼び出し側がファイルを書いた後 (Inspector の保存) に呼ぶ。
    // 書いたファイルの更新時刻を覚えるので、自分の書き込みを読み直さない
    void MarkSaved(AssetID guid);

    bool IsDirty(AssetID guid) const;

    // 未保存の文書を捨てる (次の Get がディスクから読み直す)。Reserve しただけでファイルが無いものは台帳から消える。
    // シーンを「保存せずに切り替える」ときに、前のシーンの未保存の適用が次のシーンの絵に残らないようにするのに使う。
    // Undo では呼ばない (戻した文書は未保存のままにする)
    void Discard(AssetID guid);

    // 未保存の文書の GUID。値の昇順 (保存の順序を決定的にする)
    std::vector<AssetID> DirtyDocuments() const;

    // 文書をファイルへ書き、未保存を消す。path が空なら PathOf(guid)。失敗したら false (未保存のまま)
    bool Save(AssetID guid, const std::wstring& path = std::wstring(), std::string* errorMsg = nullptr);

    // 書き先 / 読み元のパス。Reserve したパスがあればそれ、無ければ assetguid::ResolvePath。解決不能は空
    std::wstring PathOf(AssetID guid) const;

private:
    struct Entry {
        FxStackAsset doc;
        bool loaded = false;   // doc がメモリにある (ロード済み / SetDocument / Reserve)
        bool valid = false;    // doc が使える (ロード失敗は false)
        bool dirty = false;
        int64_t stamp = 0;     // 最後に読んだ / 書いたファイルの更新時刻 (取れなければ 0)
        uint64_t revision = 0;
        std::wstring path;     // Reserve したパス (空 = assetguid に任せる)
    };

    uint64_t NextRevision() { return ++revisionCounter_; }
    static int64_t StampOf(const std::wstring& path);

    std::unordered_map<uint64_t, Entry> entries_;
    uint64_t revisionCounter_ = 0;
};

} // namespace mye
