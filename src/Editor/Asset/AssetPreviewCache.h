#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include "Engine/Engine/Rendering/RenderSystem.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Engine/Scene/TransformSystem.h"
#include "Engine/Renderer/Device/GpuResources.h"
#include "Engine/Renderer/Device/RenderTexture.h"
#include "Engine/Renderer/PostFx/ProjectEffectRunner.h"

namespace mye {

struct EngineContext;

// マテリアルプレビューの当て先 (M53)。マテリアルには実体が無いので、
// 材質を当てる形状をこちらで用意する。モデル/プレハブは実体を描くので無関係
enum class PreviewShape : int32_t {
    Sphere = 0, // 既定。陰影のグラデーションが一番読める
    Cube = 1,   // 面ごとの見え方 (metallic のハイライト分布) を見る
    Plane = 2,  // カメラ正対の板 — テクスチャ/ノーマルマップの確認用
    Count = 3,
};

// AssetBrowser のメッシュ/プレハブ立体サムネイル (M27d、Unity の Project ウィンドウ相当)。
//   - GetOrRequest: OnImGui から呼ぶ。キャッシュ済みなら SRV、未生成ならリクエストして nullptr
//   - OnRenderViews: D3D 描画フェーズ (EngineLoop フェーズ 6) で 1 フレーム最大 2 件生成。
//     一時 Scene にインスタンス化 → 包囲 AABB にフィットするカメラで 128px RT へ描画 →
//     CopyResource でエントリ保持テクスチャに複製
// 対象: .glb / .gltf / .fbx / .prefab.json / .actor.json / .mat.json。
// ファイル更新 (書込時刻) で自動再生成。LRU 256 件
class AssetPreviewCache {
public:
    static bool IsPreviewable(const std::wstring& path);
    static bool IsMaterialPath(const std::wstring& path); // .mat.json (球で描く)

    static constexpr int kPreviewSize = 128; // 生成テクスチャの一辺 (px)

    ID3D11ShaderResourceView* GetOrRequest(EngineContext& ctx, const std::wstring& path);

    // 編集中マテリアルのライブプレビュー (Inspector 用、M53)。ファイルではなく**値**を描くので、
    // 保存前のスライダ操作がそのまま絵になる。valueHash (= 値の同一性キー) と shape が
    // 変わったときだけ再生成するので、呼び出し側は毎フレーム呼んでよい。
    // 生成は次の描画フェーズなので 1 フレーム遅れる (既存サムネイルと同じ)
    ID3D11ShaderResourceView* GetOrRequestMaterial(EngineContext& ctx, const Material& mat,
                                                   PreviewShape shape, uint64_t valueHash);
    // サーフェスシェーダー (*.surface) を既定値で球に当てたサムネイル (ルック窓の一覧・ライブラリ、M109)。
    // 元マテリアルは灰色の標準マテリアルで、_BaseColor / _MainTex を持つシェーダーはそれを引き継ぐ。
    // シェーダーファイルの更新時刻で作り直す。シェーダーが無い / 失敗したときは null (失敗は入力が変わるまで再試行しない)
    ID3D11ShaderResourceView* GetOrRequestSurfaceSphere(EngineContext& ctx, const std::string& shaderName);
    // ポスト (*.post) を既定値で見本のシーン (球・箱・床) に 1 本だけ掛けたサムネイル (ルック窓の一覧・ライブラリ、M109)。
    // 見本の描画は専用の RenderSystem (enablePostFx = true) で viewKey 0・時計 0 = 同じ入力なら毎回同じ絵 (FilmGrain も固定)。
    // insertion は掛ける位置。シェーダーファイルの更新時刻で作り直す。失敗したときは null (入力が変わるまで再試行しない)
    ID3D11ShaderResourceView* GetOrRequestPostScene(EngineContext& ctx, const std::string& shaderName,
                                                    PostInsertionPoint insertion);
    void OnRenderViews(EngineContext& ctx);
    // デバイス復旧 (M88): RT・専用 RenderSystem・生成済みサムネイルを手放す。サムネイルは要求され次第作り直す
    void ReleaseGpu();

private:
    struct Entry {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
        // 今の絵が対応するスタンプ / 要求されたスタンプ。ファイル由来なら書込時刻、
        // ライブマテリアルなら値ハッシュ — 同じ器で回すため一般化した (M53)
        uint64_t stamp = 0;
        uint64_t wantStamp = 0;
        uint64_t lastUsedFrame = 0;
        bool failed = false; // ロード失敗 (再リクエストの連打を防ぐ)
        bool live = false;   // ファイルを読まず liveMat / liveShape を描く
        Material liveMat;
        PreviewShape liveShape = PreviewShape::Sphere;
        std::string surfaceShader; // 空でなければ、このサーフェスシェーダーを既定値で球に当てて描く (M109)
        std::string postShader;    // 空でなければ、このポストを見本のシーンに掛けて描く (M109。surfaceShader とは排他)
        PostInsertionPoint postInsertion = PostInsertionPoint::AfterTonemap;
    };

    // スタンプ照合 + 生成キュー積み。ファイル版とライブ版の共通口
    ID3D11ShaderResourceView* Touch(EngineContext& ctx, const std::wstring& key,
                                    uint64_t wantStamp, Entry& entry);
    bool RenderOne(EngineContext& ctx, const std::wstring& path, Entry& entry);
    bool RenderPostScene(EngineContext& ctx, Entry& entry);
    void EvictIfNeeded();

    std::unordered_map<std::wstring, Entry> cache_; // キー = NormalizePathKey
    std::vector<std::wstring> pending_;             // 生成待ち (正規化パス)
    std::unordered_set<std::wstring> pendingSet_;

    RenderTexture rt_;              // 共有 128x128 描画先 (使い回し)
    RenderSystem previewRender_;    // postFx/shadow 無効の専用インスタンス
    RenderTexture postRt_;          // ポストのサムネイル用 128x128 (UNORM = トーンマップが OETF まで書く。深度 SRV 付き)
    RenderSystem postPreviewRender_; // ポストのサムネイル専用 (enablePostFx = true。履歴を持たない viewKey 0 だけで使う)
    uint64_t postRevision_ = 0;     // LookOverride::fxRevision の出所 (描くたびに進める)
    TransformSystem transforms_;    // 一時シーンの WorldMatrix 更新用
    Scene tempScene_;               // 使い回し (RenderOne 冒頭で Clear)
};

} // namespace mye
