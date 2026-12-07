#pragma once
#include <atomic>
#include <future>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Renderer/Shader/SurfaceProgram.h"

namespace mye {

class GraphicsDevice;

// VS + PS (エントリ VSMain / PSMain) または CS (エントリ CSMain) のプログラム
struct ShaderProgram {
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> cs;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> inputLayout;
    std::wstring path;                  // フルパス (正規化済み)
    std::vector<std::wstring> includes; // 依存 .hlsli (M3 のリロード依存グラフ用)
    // v21 (M78e): CS バイトコード保持 — ComputeAbiRunner の D3DReflect ベース名前バインドに使用
    std::vector<uint8_t> csBytecode;
    bool isCompute = false;
    bool valid = false;
    // 再コンパイルが成功して差し替わるたびに +1 (失敗時は旧プログラムと旧世代のまま)。
    // 使う側 (ProjectEffectRunner / ProjectComputeRunner) が「スキーマと CB を作ったのはどの世代か」を
    // 覚えておき、違えば作り直す (SurfaceProgram::generation と同じ流儀)
    uint64_t generation = 0;
};

// assets/shaders/ および assets 全域の *.post.hlsl / *.cs.hlsl からの実行時コンパイル (engine_spec.md 8.1 / 10 章)。
// コンパイルフラグは Debug/Release で同一 (描画結果の構成差を作らない)。
//
// シェーダルートは優先度順の複数持ちにする: [<project>\assets\shaders,
// <engineRepo>\assets\shaders]。プロジェクトに同名を置けばエンジン組込みを上書きでき、
// 置かなければエンジン側が使われる。これによりエンジンに機能を足しても
// 既存プロジェクトが古いシェーダのまま取り残されない (単一ルート時代の障害)
class ShaderManager {
public:
    // shaderDirs は優先度順 (先頭が最優先)。空要素・重複は呼び出し側で除いておくこと
    bool Init(GraphicsDevice& device, std::vector<std::wstring> shaderDirs);

    // "forward_lit" → 各ルートを順に見て最初に見つかった forward_lit.hlsl をコンパイル。
    // 失敗しても ID は返す (Get で valid=false のプログラムが得られる)
    AssetID Load(std::string_view name);
    // "particle_sim.cs" → particle_sim.cs.hlsl (エントリ CSMain)
    AssetID LoadCompute(std::string_view name);
    ShaderProgram* Get(AssetID id);

    // M79: "Foo.surface" → Foo.surface.hlsl。作者の VSMain/PSMain と
    // MyEngineSurfaceEntries.hlsli の生成エントリ (色/速度/影) を束ねてコンパイルする。
    // Init 前 (ヘッドレス) は ID だけ予約する (Load/LoadCompute と同じ規則)
    AssetID LoadSurface(std::string_view name);
    SurfaceProgram* GetSurface(AssetID id);
    // スキンメッシュ用の生成 VS (色・影・速度)。そのプログラムを最初にスキンメッシュで使うときに
    // コンパイルする (遅延)。失敗は SurfaceSkinEntries::State::Failed に覚え、ERROR は 1 回だけ。
    // 戻り値 nullptr = 使えない (プログラムが無効 / スプライト専用 / コンパイル失敗)。
    // 静的メッシュ側のエントリには影響しない。ホットリロード・デバイス復旧で本体が作り直されると NotBuilt に戻る
    const SurfaceSkinEntries* GetSurfaceSkin(AssetID id);

    // 同期再コンパイル。成功時のみ差し替え、失敗時は旧プログラム維持 + エラーログ
    bool Recompile(AssetID id);

    // ---- ホットリロード (engine_spec.md 8.1) ----
    // ---- デバイス消失からの復旧 (M88) ----
    // 全プログラムの D3D オブジェクトを手放す (AssetID・パス・世代は保持)。
    // 進行中の非同期コンパイルは結果を捨てる (旧デバイスのオブジェクトを含むため)
    void ReleaseGpu();
    // 保持している全プログラムを device で作り直す (バイトコードキャッシュがあれば引く)。
    // 成功したものは世代を +1 する (派生リソースを持つ側が作り直す合図)。戻り値 = 作れなかった数
    int RecreateAll(GraphicsDevice& device);

    // 変更ファイル (正規化パス) に依存する全プログラムの再コンパイルを
    // バックグラウンドで開始する。include 依存グラフ (ShaderProgram::includes) を辿る。
    // M79 sub-02: SurfaceProgram (作者ファイル・MyEngineSurface.hlsli・
    // MyEngineSurfaceEntries.hlsli への依存) も同じ依存グラフで対象になる
    void RequestRecompileForFile(const std::wstring& normalizedPath);
    // フェーズ 2 で呼ぶ: 完了した非同期コンパイルを取り込み、成功分のみ差し替える。
    // 失敗した SurfaceProgram は旧プログラムを維持したまま (generation も据え置き)
    void PollAsyncCompiles();
    // 裏で再コンパイル中のシェーダー数 (プロファイラ表示用)
    int PendingCompileCount() const { return static_cast<int>(async_.size() + asyncSurface_.size()); }

    const std::vector<std::wstring>& ShaderDirs() const { return dirs_; }

    // プロジェクト assets 内の *.post.hlsl / *.cs.hlsl 索引 (M78: 短名は assets 内で一意)
    void SetAssetsRoot(std::wstring root);
    void RebuildProjectShaderIndex();
    // Load 解決と同じ規則 (索引 → shaderDirs)。SelfTest / 診断用
    std::wstring ResolveShaderPath(std::string_view name) const;
    // M79 sub-04: 索引済み短名を昇順で列挙する (マテリアル Inspector のシェーダ選択コンボ用)。
    // suffixFilter 例: ".surface" (末尾一致。空なら全件)
    std::vector<std::string> ProjectShaderNames(std::string_view suffixFilter = {}) const;
    // M79 sub-04: 短名の HLSL を ResolveShaderPath (M78f 索引) 経由で探して Properties を
    // パースする。fxstack / マテリアル Inspector の Properties スキーマ取得を共通化するため —
    // 旧 fxstack 実装は ShaderDirs() 直下しか見ておらず assets/fx 等の Properties が出なかった
    // (spec §2 Inspector 行)。見つからなければ空プロパティで ok=true (ParseProperties と同じ)
    PropertyParseResult FetchPropertySchema(std::string_view name) const;

    // ---- バイトコードキャッシュ ----
    // dir にコンパイル済みバイトコードを置き、次回は中身のハッシュが一致すれば D3DCompile を
    // 飛ばす (RT の CS 9 本で起動が 6.6 秒止まっていたため)。enabled=false または dir 空で
    // 無効 = 毎回コンパイル (--no-shader-cache)。**バイトコードはコンパイル結果そのもの**なので
    // キャッシュの有無で描画結果は変わらない。Load/LoadCompute より前に呼ぶこと
    void SetCacheDir(std::wstring dir, bool enabled);
    int CacheHits() const { return cacheHits_.load(); }
    int CacheMisses() const { return cacheMisses_.load(); }

    // あたためでシェーダーをどの種類としてコンパイルするか。
    // source が空なら名前だけで決まる分を返す (.kernel = Skip、.cs = Compute、.surface = Surface)。
    // 名前で決まらないものは、本文がサーフェス用のヘッダーを取り込んでいれば Surface、他は Program
    enum class PrewarmKind : uint8_t { Skip, Program, Compute, Surface };
    static PrewarmKind ClassifyForPrewarm(std::string_view name, std::string_view source);

    // キャッシュのあたため。キャッシュファイルがまだ無いシェーダーだけを複数スレッドでコンパイルして
    // 書き出す。プログラムは登録しない — 後の Load / LoadCompute / LoadSurface がキャッシュから読む。
    // 対象は各ルート直下とプロジェクト索引の *.hlsl (.kernel は除く)。種類は ClassifyForPrewarm が決める。
    // SetCacheDir の後、最初の Load の前に呼ぶ。全スレッドの終了を待ってから戻る
    struct PrewarmStats {
        int candidates = 0; // キャッシュが無く、コンパイルを試みた数
        int compiled = 0;   // そのうち成功した数
        int threads = 0;    // 使ったスレッド数 (呼び出しスレッドを含む)
        double ms = 0.0;
    };
    PrewarmStats PrewarmCache();

private:
    // コンパイル失敗の報告のしかた。SuppressErrors はあたため用 (失敗はキャッシュに残らず、後の Load が報告する)。
    // コンパイル警告はどちらでも出す
    enum class CompileLog : uint8_t { Report, SuppressErrors };

    bool CompileProgram(const std::wstring& path, ShaderProgram& out,
                        CompileLog log = CompileLog::Report); // out.isCompute を見て分岐
    // M79: 作者ソース + 生成エントリ (MyEngineSurfaceEntries.hlsli) を 5 エントリ
    // (色 VS/PS・影 VS・速度 VS/PS) 個別コンパイルし、リフレクション表と入力レイアウトまで作る。
    // M94: MyEngineSurfaceSprite.hlsli を include した作者ソースは、スプライト用 2 エントリ
    // (MyEngineSurfaceSpriteEntries.hlsli) も作る。MyEngineSurface.hlsli を include していなければスプライト専用。
    // previousGeneration: ホットリロード成功時に +1 して out.generation にする (0 = 初回)
    bool CompileSurfaceProgram(const std::wstring& path, SurfaceProgram& out,
                              uint64_t previousGeneration = 0, CompileLog log = CompileLog::Report);
    // GetSurfaceSkin の実体。作者ソースを読み直して 3 本をコンパイルする (キャッシュは本体とは別ファイル)
    bool BuildSurfaceSkin(const SurfaceProgram& prog, SurfaceSkinEntries& out);
    // キャッシュから読めたら out を完成させて true。鮮度が合わない / 無い / 壊れていれば false
    bool TryLoadCached(const std::wstring& path, const std::vector<char>& source,
                       ShaderProgram& out);
    // M79 sub-02: サーフェス版 (5 blob)。combined = 作者ソース + 生成エントリ include 文
    bool TryLoadCachedSurface(const std::wstring& path, const std::vector<char>& combined,
                              SurfaceProgram& out);
    // バイトコード (CS 1 本 or VS+PS 2 本) から D3D オブジェクトを作る。キャッシュと
    // コンパイル直後で同じ関数を通す = 「キャッシュ経由だけ入力レイアウトが違う」を作らない
    bool Instantiate(const std::string& pathUtf8,
                     const std::vector<std::vector<uint8_t>>& blobs, ShaderProgram& out,
                     CompileLog log = CompileLog::Report);
    // M79 sub-02: サーフェス版 (5 blob: 色VS,色PS,影VS,速度VS,速度PS の順。M94: 末尾にスプライト VS,PS の 2 本。
    // 2 本 = スプライト専用、7 本 = 両方)
    bool InstantiateSurface(const std::vector<std::vector<uint8_t>>& blobs, SurfaceProgram& out,
                            CompileLog log = CompileLog::Report);
    // #include "name" を優先度順のルートで解決する (IncludeRecorder と同じ規則)。
    // 見つからなければ空文字列
    std::wstring ResolveInclude(const char* name, std::vector<char>* outData) const;
    // "<name>.hlsl" を各ルートで探す。見つからなければ最優先ルート上のパスを返す
    // (ホットリロード監視の照合キーになるので必ず非空を返す)
    std::wstring ResolvePath(std::string_view name) const;
    // 上位ルートが下位ルート (エンジン組込み) を隠している箇所を警告する
    void ReportShadowedBuiltins() const;

    GraphicsDevice* device_ = nullptr;
    std::vector<std::wstring> dirs_;
    std::wstring assetsRoot_;
    std::unordered_map<std::string, std::wstring> projectShaders_; // 短名 → 正規化パス
    std::unordered_map<uint64_t, ShaderProgram> programs_; // AssetID.value → program
    std::unordered_map<uint64_t, SurfaceProgram> surfacePrograms_; // M79: AssetID.value → program
    struct AsyncCompile {
        uint64_t id;
        std::future<ShaderProgram> future;
        bool dirty = false;
    };
    std::vector<AsyncCompile> async_;
    struct AsyncSurfaceCompile {
        uint64_t id;
        std::future<SurfaceProgram> future;
        bool dirty = false;
    };
    std::vector<AsyncSurfaceCompile> asyncSurface_; // M79 sub-02: サーフェスのホットリロード
    std::wstring cacheDir_; // 空 = キャッシュ無効
    // ホットリロードの非同期コンパイルからも数えるので atomic
    std::atomic<int> cacheHits_{ 0 };
    std::atomic<int> cacheMisses_{ 0 };
};

} // namespace mye
