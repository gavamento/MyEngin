#pragma once
#include <DirectXMath.h>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "Editor/Asset/AssetPreviewCache.h"
#include "Editor/Asset/ScriptSourceLocator.h" // ScriptFieldSourceRequest (スクリプトの欄の Shift+クリック)
#include "Editor/Windows/Debug/FeelMonitorWindow.h" // FeelPinRequest (欄の右クリック「手触りモニタに追加」)
#include "Editor/Windows/Scene/FeelAssetInspector.h"
#include "Editor/Windows/Scene/InspectorChangeMarks.h" // M104m2: AI の変更の印
#include "Editor/Tools/FractureBakeService.h" // M80i: 破片焼きの非同期ワーカー
#include "Editor/Tools/NavBakeService.h"      // M82b: ナビメッシュ・ベイクの非同期ワーカー
#include "Editor/Scene/Selection.h"
#include "Engine/Core/Ecs/EntityID.h"
#include "Engine/Core/Asset/ImportMetaResolver.h"
#include "Engine/Engine/Audio/Playback/AudioClip.h" // Deep-Modal プレビューの直近クリップ (M76g)
#include "Engine/Engine/Audio/Synth/ModalAudio.h" // ModalShotResult / kModalPreviewDefaultImpulse (sub-10 H)
#include "Engine/Engine/Audio/Playback/SoundAsset.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Editor/Windows/Animation/SpriteAnimEditor.h"
#include "Editor/Windows/Scene/Shape2DEditor.h"
#include "Editor/Windows/Scene/SpriteShapeEditor.h"
#include "Engine/Engine/Physics/Rigid/PhysMatLibrary.h"
#include "Engine/Engine/Navigation/NavFilterLibrary.h"
#include "Engine/Engine/AI/BehaviorTreeLibrary.h"
#include "Engine/Renderer/Device/GpuResources.h" // MeshVertex (M80p: スキン破壊のウェイト照会キャッシュ)
#include "Engine/Renderer/PostFx/FxStackAsset.h"     // M78c: fxstack アセット編集状態
#include "Engine/Renderer/Shader/ProjectShaderProperties.h"  // M78c r2: スキーマ駆動 Inspector

namespace mye {

struct FieldDesc;
struct ComponentDesc;
struct EditorSettings;
class UndoStack;
// Deep-Modal (M76g)。ModalFeatureMap/DmNetHeader の定義は ModalAudio.h 経由で既に見えている
// (Engine/Engine/Modal/ModalTypes.h / ModalFeatureMap.h) — ModalSoundComponent だけは
// ModalAudio.h も前方宣言止まりなのでここでも前方宣言を要る
struct ModalSoundComponent;

// 水面プレビュー (Edit 中だけ水面を動かす) のオン/オフ。Inspector の WaterWave 欄のボタンが書き、
// EditorApp::OnRenderViews が読んで RenderSystem::waterPreviewSeconds を進める (描画専用)
bool& EditorWaterPreviewOn();

// Inspector に出すエンティティの集合 (M40a)。[0] = primary。表示値は primary、編集は全対象へバッチ適用
struct InspectorTargets {
    uint64_t fid = 0;            // primary の fileId
    EntityID e = kNullEntity;    // primary の EntityID
    std::vector<uint64_t> fids;  // 生存する選択の fileId (primary 先頭)
    std::vector<EntityID> ents;  // 同じ並びの EntityID
    bool multi = false;
    EntityID prefabRoot = kNullEntity; // primary が属するプレハブインスタンスのルート (無ければ null)
    bool isPrefabMember = false;
};

// コンポーネント 1 型ぶんの描画に使う値 (InspectorWindow::DrawComponent が組む)
struct InspectorComponentRow {
    ComponentTypeId type = 0;
    const ComponentDesc* desc = nullptr;
    std::vector<uint64_t> fids;   // この型を持つ対象の fileId ([0] = primary)
    std::vector<void*> comps;     // 同じ並びのコンポーネント実体
    bool managed = false;         // C# スクリプトコンポーネント (フィールドは managed 側が持つ)
    bool addedInInstance = false; // プレハブインスタンスで追加された comp (M50c の "+C")
};

// リフレクション駆動 Inspector (engine_spec.md 9 章)。
// ComponentRegistry のフィールド表から widget を自動生成する —
// コンポーネント個別の UI コードは存在しない (これが M1 リフレクション設計の回収点)
// M40a マルチ選択: 全選択が共通に持つコンポーネントを表示 (値は primary のもの)、
// 編集/削除/追加/paste/reset は全選択へバッチ適用 (1 Undo エントリ)。ギズモは primary のみ。
// 実装の置き場所: エンティティ側 (コンポーネント欄・参照ピッカー) は InspectorWindow.cpp、アセット選択時の
// スキーマ固定編集は InspectorWindowAssets.cpp、ナビのベイクと .mnav 要約は InspectorWindowNav.cpp
class InspectorWindow {
    // M80p: GetCachedSkinWeights のキャッシュ挙動 (ImGui 非依存) をヘッドレスで
    // 検算する。ImGui の描画自体は screenshot 検証の範囲 (このファイルではテストしない)
    friend bool RunFractureEditorSelfTest();

public:
    bool open = true; // 閉じる / 再表示 (タブ [x] と Window メニューに連動)
    // [Open Sprite Editor] が押されたテクスチャのパス (空 = なし)。EditorApp がスプライトエディタ窓で開く
    std::wstring TakePendingOpenSpriteEditor()
    {
        std::wstring p;
        p.swap(pendingOpenSpriteEditor_);
        return p;
    }
    // [Open Tile Palette] が押された Tilemap エンティティの fileId (0 = なし)。EditorApp がタイルパレット窓で開く
    uint64_t TakePendingOpenTilePalette()
    {
        const uint64_t fid = pendingOpenTilePalette_;
        pendingOpenTilePalette_ = 0;
        return fid;
    }
    // 欄の右クリック「手触りモニタに追加」が押されていれば、その依頼を out へ移して true。EditorApp が手触りモニタへ渡す
    bool TakePendingFeelPin(FeelPinRequest& out)
    {
        if (pendingFeelPin_.fileId == 0) {
            return false;
        }
        out = std::move(pendingFeelPin_);
        pendingFeelPin_ = FeelPinRequest{};
        return true;
    }
    // スクリプトの欄が Shift+クリックされていれば、その依頼を out へ移して true。
    // EditorApp が宣言位置を探して外部エディタで開く (起動待ちを持つ VisualStudioLauncher の所有者が EditorApp のため)
    bool TakePendingOpenFieldSource(ScriptFieldSourceRequest& out)
    {
        if (pendingFieldSource_.component.empty()) {
            return false;
        }
        out = std::move(pendingFieldSource_);
        pendingFieldSource_ = ScriptFieldSourceRequest{};
        return true;
    }
    // preview はマテリアルのライブプレビュー用 (M53)。AssetBrowser のサムネイルと同一インスタンス
    // inPlayMode: PlayModeController::InPlayMode() (Editing 以外)。DrawDestructibleNotes が
    // 生成ボタンの無効化に使う (Play 中の生成は Stop でシーンごと巻き戻る)
    void OnImGui(EngineContext& ctx, Selection& selection, UndoStack& undo,
                 AssetPreviewCache& preview, bool inPlayMode);

    // 作者が見ているキャンバスの寸法 (板と同じ uiboard::BoardCanvas。EditorApp が毎フレーム渡す)。
    // アンカープリセットが「見えている矩形を保つ」ための基準。0 以下は基準解像度
    void SetAuthoringCanvas(int w, int h)
    {
        authoringCanvasW_ = w;
        authoringCanvasH_ = h;
    }

    // UISelectable の「ナビゲーションを表示」が読み書く個人設定 (所有は EditorApp。null なら切替を出さない)
    void SetEditorSettings(EditorSettings* settings) { editorSettings_ = settings; }

    // AI の変更の強調 (M104m2): フィールド・コンポーネントの印と Before のツールチップ。所有は EditorApp。null なら何も出さない
    void SetChangeOverlay(const SceneChangeOverlay* overlay) { changeMarks_.SetOverlay(overlay); }
    const InspectorChangeMarks& ChangeMarks() const { return changeMarks_; }

private:
    int authoringCanvasW_ = 0;
    int authoringCanvasH_ = 0;
    EditorSettings* editorSettings_ = nullptr;

    // アセット選択時の表示 (M40c): 名前/種別/GUID + テクスチャは Import Settings 編集
    void DrawAssetInspector(EngineContext& ctx, Selection& selection, UndoStack& undo, AssetPreviewCache& preview);

    // ---- エンティティ選択時の OnImGui の部品 (上から描く順) ----
    void DrawNameRow(EngineContext& ctx, Selection& selection, UndoStack& undo, const InspectorTargets& tg);
    // M76k: 名前欄の直下のタグ欄。TagComponent は「オブジェクト固有の印」= 名前と同じ枠で、
    // コンポーネント一覧には出ない (Hidden)。ここが唯一の編集口
    void DrawTagRow(EngineContext& ctx, Selection& selection, UndoStack& undo, const InspectorTargets& tg);
    // 対象の説明 1 行 (件数 / Entity index:generation)。名前 → タグ → ここ の順
    void DrawTargetInfoRow(const InspectorTargets& tg);
    void DrawPrefabBar(EngineContext& ctx, Selection& selection, UndoStack& undo, const InspectorTargets& tg);
    // コンポーネント 1 型ぶん。表示判定・見出し・PushID / PopID を持ち、中身は下の 3 つに任せる
    void DrawComponent(EngineContext& ctx, Selection& selection, UndoStack& undo, const InspectorTargets& tg,
                       ComponentTypeId t);
    void DrawComponentContextMenu(EngineContext& ctx, Selection& selection, UndoStack& undo,
                                  const InspectorTargets& tg, const InspectorComponentRow& row);
    void DrawComponentFields(EngineContext& ctx, Selection& selection, UndoStack& undo,
                             const InspectorTargets& tg, const InspectorComponentRow& row, void* comp);
    void DrawComponentNotes(EngineContext& ctx, Selection& selection, UndoStack& undo,
                            const InspectorTargets& tg, const InspectorComponentRow& row);
    // M111n: UIEvents (UI のイベント配線) の専用描画。DrawComponent から desc.name == "UIEvents" のとき、
    // DrawComponentFields の代わりに呼ばれる (件ごとのブロック + 「+」「×」)
    void DrawUIEventsBlocks(EngineContext& ctx, Selection& selection, UndoStack& undo,
                            const InspectorTargets& tg, const InspectorComponentRow& row, void* comp);
    // M76g: ModalSound 節の末尾 (状態 / セル数 / 6 面ボタン / Export WAV)。
    // DrawComponentNotes から desc.name == "ModalSound" のときだけ呼ばれる
    void DrawModalSoundNotes(EngineContext& ctx, const InspectorTargets& tg, const InspectorComponentRow& row);
    // M80i: Destructible 節の末尾 (焼きボタン・非同期の状態・拒否理由・プレハブ無効化)。
    // DrawComponentNotes から desc.name == "Destructible" のときだけ呼ばれる
    void DrawDestructibleNotes(EngineContext& ctx, Selection& selection, UndoStack& undo,
                               const InspectorTargets& tg, const InspectorComponentRow& row);
    // 焼き結果が Ready になったら呼ぶ (メインスレッド): 成功なら .mfrac を保存して
    // AssetDatabase/FractureLibrary に登録し、Destructible.fractureAsset を書き換えて
    // BuildFracturePieces で子を組み直す (1 Undo エントリ)。失敗/拒否は fractureOutcomes_ へ残す
    void CommitFractureBakeResult(EngineContext& ctx, Selection& selection, UndoStack& undo,
                                  const InspectorTargets& tg);
    // M82b: NavMeshSurface 節の末尾 (Bake / Clear・進捗・結果の要約)。
    // DrawComponentNotes から desc.name == "NavMeshSurface" のときだけ呼ばれる。
    // ベイクが Ready になっていればここで確定させる (.mnav 保存 + 参照の設定 = 1 Undo)
    // 完了したベイクを選択に関係なく確定する (.mnav の保存・参照の設定・Undo)。OnImGui が毎フレーム呼ぶ
    void CommitReadyNavBakes(EngineContext& ctx, Selection& selection, UndoStack& undo);
    void DrawNavMeshSurfaceNotes(EngineContext& ctx, Selection& selection, UndoStack& undo,
                                 const InspectorTargets& tg);
    // M82c: NavMeshAgent 節の末尾 (実行状態の表示と、CC 無し・Rigidbody・AgentBrain 併用・寸法不整合の警告)
    void DrawNavMeshAgentNotes(EngineContext& ctx, Selection& selection, UndoStack& undo, const InspectorTargets& tg);
    // M85g: PatrolRoute 節の末尾 (点の一覧と追加・削除・上下。点の欄は隠してあり、編集は 1 操作 1 Undo)
    void DrawPatrolRouteNotes(EngineContext& ctx, Selection& selection, UndoStack& undo, const InspectorTargets& tg);
    // 6 面ボタン 1 個ぶんの本体。sub-06 と同じ MakeModalShotPlay を呼ぶ (2 本目の規則を書かない)
    void FireModalPreviewFace(EngineContext& ctx, const InspectorTargets& tg,
                              const ModalSoundComponent& comp, const ModalFeatureMap& fm,
                              const DmNetHeader& hdr, int face);
    // 直近のプレビュー clip (modalPreview_) を .wav へ書き出す
    void ExportModalPreviewWav(EngineContext& ctx);
    void DrawRemovedPrefabComponents(EngineContext& ctx, Selection& selection, UndoStack& undo,
                                     const InspectorTargets& tg);
    void DrawUnknownComponents(EngineContext& ctx, const InspectorTargets& tg);
    void DrawAddComponentPopup(EngineContext& ctx, Selection& selection, UndoStack& undo,
                               const InspectorTargets& tg);
    void DrawScriptDropTarget(EngineContext& ctx, Selection& selection, UndoStack& undo,
                              const InspectorTargets& tg);

    // fids/comps は同コンポーネントを持つ選択エンティティ列 (要素 [0] = primary、comp と同一)。
    // 単一選択では要素 1 個。ポップアップ系 (mask/参照ピッカー) はこの列へバッチ書込する
    bool DrawField(EngineContext& ctx, const char* componentName, void* comp,
                   const FieldDesc& field, EntityID entity, Selection& selection, UndoStack& undo,
                   const std::vector<uint64_t>& fids, const std::vector<void*>& comps);
    // 参照ピッカー (ポップアップで選択。変更時は自前で Undo エントリを記録する)
    void DrawAssetRef(EngineContext& ctx, const FieldDesc& field, void* p, Selection& selection,
                      UndoStack& undo, const std::vector<uint64_t>& fids,
                      const std::vector<void*>& comps, uint32_t fieldOffset);
    void DrawEntityRef(EngineContext& ctx, const FieldDesc& field, void* p, Selection& selection,
                       UndoStack& undo, const std::vector<uint64_t>& fids,
                       const std::vector<void*>& comps, uint32_t fieldOffset, const char* noneLabel = nullptr);

    // Add Component ポップアップの検索フィルタ (開くたびにクリア)
    char addComponentFilter_[64] = {};

    // タグ欄の「タグを追加...」のインライン入力 (M76k)。開いた行だけが入力欄を出す
    char tagAddBuffer_[32] = {};
    bool tagAddOpen_ = false;

    // アセットインスペクタの編集キャッシュ (M40c)。選択パスが変わったら .meta から再読込
    std::wstring assetEditPath_;
    importmeta::TextureImportSettings assetImportEdit_;
    std::wstring pendingOpenSpriteEditor_;
    uint64_t pendingOpenTilePalette_ = 0;
    FeelPinRequest pendingFeelPin_; // fileId == 0 = なし
    ScriptFieldSourceRequest pendingFieldSource_; // component が空 = なし
    importmeta::ModelLodSettings assetLodEdit_; // モデルの LOD 設定 (M90e)

    // マテリアルインスペクタの編集キャッシュ (M40d)。.mat.json のスキーマ固定編集
    struct MaterialEditState {
        bool valid = false;
        std::string name;
        std::string shader = "forward_lit";
        float baseColor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        float metallic = 0.0f;
        float roughness = 0.5f;
        float emissive = 0.0f; // M46i: 自己発光の強さ (0 = 発光なし)
        // M67: 反射に映るときの品質クラス (0=Hero … 4=Default)。読みで範囲外は 4 に落とす
        int reflectionClass = 4;
        // シェーディングモデル (ShadingModel.h の番号)。.mat.json には名前で書く
        int shadingModel = 0;
        bool transparent = false;
        uint64_t textureGuid = 0; // 0 = なし (保存は GUID 数値、M39a)
        uint64_t normalGuid = 0;
        // M79 sub-04: shader が "*.surface" のときの Properties 値 (fxstack と同じ PropValue map)
        std::unordered_map<std::string, PropValue> properties;
        // M79 sub-06: サーフェスの視錐台余白 [m] / 両面描画 (spec §4.2)。サーフェスでなくても
        // 保持する (JSON 往復で値を落とさない) が、効くのはサーフェス選択時だけ
        float boundsPadding = 0.0f;
        bool doubleSided = false;
    };
    MaterialEditState matEdit_;
    // shader 名 → Properties スキーマのキャッシュ (M79 sub-04。fxstack と同じ仕組みだが
    // 対象アセットが違うので別キャッシュに分けてある)。
    // M79d-fix (review-1 #5): ファイル更新時刻で無効化する PropertySchemaCache に変更
    PropertySchemaCache matSchemaCache_;
    void LoadMaterialEdit(EngineContext& ctx, const std::wstring& path);
    void DrawMaterialInspector(EngineContext& ctx, const std::wstring& path,
                               AssetPreviewCache& preview);
    // 保存する .mat.json 本文。Save とプレビューの**両方**がこれを使うので、
    // 「プレビューで見た絵」と「保存した結果」が構造的にずれない (M53)
    std::string MaterialEditToJson(const std::wstring& path) const;

    // Properties スキーマ取得とウィジェット描画は Editor/Widgets/PropertiesWidget.h の共有関数
    // (GetOrFetchPropertySchema / DrawPropertiesEditor。ルック窓と共用)

    // マテリアルのライブプレビュー (M53)。エディタ UI 状態 — シリアライズもハッシュもしない。
    // matEdit_ から組んだ Material は JSON 本文のハッシュが変わったときだけ作り直す
    // (毎フレーム作ると GUID 解決とテクスチャ検索を無駄に踏む)
    int matPreviewShape_ = 0; // PreviewShape の添字 (0=球)
    Material matPreviewMat_;
    uint64_t matPreviewHash_ = 0; // 0 = 未構築

    // サウンドインスペクタの編集キャッシュ (M45c)。.sound.json のスキーマ固定編集。
    // マテリアルと同じく **アセット編集は UndoStack 対象外** (既存規約)
    SoundAsset soundEdit_;
    bool soundEditValid_ = false;
    void LoadSoundEdit(const std::wstring& path);
    void DrawSoundInspector(EngineContext& ctx, const std::wstring& path);

    // 物理マテリアルインスペクタの編集キャッシュ (M59a1)。.physmat.json のスキーマ固定編集。
    // サウンドと同じく **アセット編集は UndoStack 対象外** (既存規約)
    PhysMat physMatEdit_;
    FeelAssetInspector feelInspector_; // M94d: .feel.json (編集の写しとプレビューは別クラスに閉じる)
    bool physMatEditValid_ = false;
    void LoadPhysMatEdit(const std::wstring& path);
    void DrawPhysMatInspector(const std::wstring& path);

    // スプライト列クリップインスペクタの編集キャッシュ (M94、.spriteanim.json)。アセット編集は UndoStack 対象外
    SpriteAnimEditState spriteAnimEdit_;

    // 2D 形状インスペクタの編集キャッシュ (M94h、.shape2d.json)。アセット編集は UndoStack 対象外
    Shape2DEditState shape2dEdit_;

    // スプライトシェイプのプロファイルのインスペクタの編集キャッシュ (M94s、.spriteshape.json)。アセット編集は UndoStack 対象外
    SpriteShapeEditState spriteShapeEdit_;

    // ナビのエリアのフィルタの編集キャッシュ (M84c)。物理マテリアルと同じくアセット編集は UndoStack 対象外
    NavAreaFilter navFilterEdit_;
    bool navFilterEditValid_ = false;
    void LoadNavFilterEdit(const std::wstring& path);
    void DrawNavFilterInspector(EngineContext& ctx, const std::wstring& path);

    // fxstack インスペクタの編集キャッシュ (M78c)。*.fxstack.json のパス別インメモリ編集。
    // アセット編集は UndoStack 対象外 (マテリアル / サウンドと同じ規約)
    struct FxStackEditState {
        bool        valid        = false;
        uint64_t    guid         = 0;     // FxStackLibrary の GUID (0 = 台帳に無い。ファイルから直接読んだ)
        uint64_t    revision     = 0;     // 編集の写しを作った時点の台帳の版 (違えば読み直す。M109)
        int         selectedPass = 0;     // 選択中パス (Inspector で展開表示する)
        std::string saveStatus;           // 最後の保存結果メッセージ (表示後クリア)
        // M78c round 2: シェーダ名 → ParseProperties 結果のキャッシュ
        // (スキーマ駆動 Inspector の毎フレームパースを避ける)。
        // M79d-fix (review-1 #5): ファイル更新時刻で無効化する PropertySchemaCache に変更
        PropertySchemaCache schemaCache;
    };
    mye::FxStackAsset fxstackEdit_;
    FxStackEditState  fxstackEditState_;
    // 編集の写しを FxStackLibrary の文書 (ルック窓の未保存の適用を含む) から作る。台帳が扱えないパスはファイルから読む
    void LoadFxStackEdit(EngineContext& ctx, const std::wstring& path);
    void DrawFxStackInspector(EngineContext& ctx, const std::wstring& path);

    // 回転編集中のオイラー角キャッシュ (quat→euler→quat の往復ドリフト防止)
    DirectX::XMFLOAT3 eulerCache_ = { 0, 0, 0 };
    EntityID eulerCacheEntity_ = kNullEntity;
    const void* eulerCacheField_ = nullptr;
    bool eulerEditing_ = false;

    // サイズ (LocalTransform.scale) の比率固定。エディタ UI 状態 — シリアライズ/ハッシュ非対象。
    // 基準はドラッグ開始時の値 (毎フレームの比率累積だと 0 通過で他軸が潰れたまま戻らない)
    bool scaleLinked_ = false;
    DirectX::XMFLOAT3 scaleLinkBase_ = { 1, 1, 1 };
    EntityID scaleLinkEntity_ = kNullEntity;
    const void* scaleLinkField_ = nullptr;
    bool scaleLinkEditing_ = false;

    // 名前欄の編集開始時の値 (確定時に同一なら改名しない — Esc の revert 対策、M48b)
    std::string nameOriginal_;

    // Deep-Modal 面打ちプレビュー (M76g)。エディタ UI 状態のみ — シリアライズ/ハッシュ非対象。
    // Export WAV は「直近にここへ書いた clip」を使う (SoundGenWindow::Save と同じ設計。
    // どのエンティティの Inspector を開いているかに関係なく、直近に鳴らした音を書き出せる)
    struct ModalPreviewState {
        // N・s。スライダの現在値 (0.1..20)。既定はヘッドレス --modal-face-probe の
        // kProbeImpulse と同じ共有定数 (sub-10 H、reviewer round 1 指摘 2 の是正 —
        // 「4.0 では 6 面すべて BelowMin」だった旧既定と、片方だけ直った定数の再発防止)
        float impulse = kModalPreviewDefaultImpulse;
        AudioClip clip;         // 直近のプレビュー (MakeModalShotPlay の出力)
        bool valid = false;     // clip が実際に鳴ったか (BelowMin 等では false のまま)
        int face = -1;          // 直近に押した面 (0=+X,1=-X,2=+Y,3=-Y,4=+Z,5=-Z)。ファイル名に使う
        uint64_t entityFid = 0; // clip を作ったエンティティの fileId (ファイル名に使う)
        // sub-10 H: 「押しても何も起きない」と「まだ押していない」を UI から区別できるように
        // する (reviewer round 1 指摘 2)。everFired==false の間は lastResult は無意味
        bool everFired = false;
        ModalShotResult lastResult = ModalShotResult::Played;
    };
    ModalPreviewState modalPreview_;

    // 破片焼き (M80i)。ワーカー本体はここが所有 (Inspector はアプリ生存中 1 個の長命オブジェクト、
    // EditorApp::inspector_ と同じ寿命)。ID は Destructible を持つエンティティの fileId
    FractureBakeService fractureBakeService_;
    // 直近の焼き結果 (拒否理由・失敗理由の表示用)。fractureAsset に反映される「生成済み」表示は
    // ここではなく世界の現在状態 (Destructible.fractureAsset + 子の数) から毎フレーム導出する —
    // ここはシーンに永続しない「最後に何が起きたか」だけを覚えるエディタ UI 状態
    struct FractureBakeOutcome {
        bool success = false;
        bool rejectedOpenMesh = false;
        int32_t boundaryEdges = 0;
        int32_t nonManifoldEdges = 0;
        int32_t orientationMismatches = 0;
        bool cancelled = false; // M80p: 「取り消し」ボタンによる打ち切り (失敗理由と区別する)
        std::string failReason;
    };
    std::unordered_map<uint64_t, FractureBakeOutcome> fractureOutcomes_;
    // OnImGui が毎フレーム書き、DrawDestructibleNotes が読むだけ (M80j sub-10 round 2)
    bool inPlayMode_ = false;
    InspectorChangeMarks changeMarks_;

    // ナビメッシュのベイク (M82b)。ID は Surface を持つエンティティの fileId
    NavBakeService navBakeService_;
    // 直近 (このセッション中) のベイクの結果。失敗・取り消しの理由と所要時間の表示用
    struct NavBakeOutcome {
        NavBakeStatus status = NavBakeStatus::Ok;
        std::string message;
        int triangleCount = 0;
        int elapsedMs = 0;
    };
    std::unordered_map<uint64_t, NavBakeOutcome> navBakeOutcomes_;
    // 参照中の .mnav の要約 (GUID ごと)。読み込みとポリゴン数の数え上げが重いので 1 回だけ作る
    struct NavAssetSummary {
        bool loadable = false;
        int tiles = 0;
        int layers = 0;
        int polygons = 0;
        int kilobytes = 0;
        // 焼いたときの寸法 (.mnav の設定、M84a の「再ベイクが必要」の判定用)
        float agentRadius = 0.0f;
        float agentHeight = 0.0f;
        float maxClimb = 0.0f;
        float maxSlopeDeg = 0.0f;
        // Link の自動生成 (M84e)。生成を切って焼いた資産は generateLinks = false
        bool generateLinks = false;
        float dropHeight = 0.0f;
        float jumpDistance = 0.0f;
        int generatedLinks = 0;
    };
    std::unordered_map<uint64_t, NavAssetSummary> navSummaryCache_;
    const NavAssetSummary& GetNavAssetSummary(uint64_t guid);

    // M80p: DrawDestructibleNotes がスキンの生成ボタンの可否判定に使う
    // .mmdl クックキャッシュの読み込み結果をメッシュ (srcPath+meshKey) ごとにキャッシュする。
    // 読み込み・検証・デシリアライズは重く、選択中は毎フレーム呼ばれていた。
    // ReloadHub::ReloadCount() が変わったら (資産のホットリロード) 無効化する
    struct FractureSkinWeightCache {
        std::wstring srcPath;
        std::string meshKey;
        uint64_t reloadCountAtCache = 0;
        bool found = false;
        std::vector<MeshVertex> vertices;
    };
    std::unordered_map<uint64_t, FractureSkinWeightCache> fractureSkinWeightCache_;
    // キャッシュ越しに TryLoadCookedMeshVertices を呼ぶ。fid はキャッシュのキー (Destructible
    // を持つエンティティの fileId、fractureBakeService_ と同じ規約)
    bool GetCachedSkinWeights(EngineContext& ctx, uint64_t fid, const std::wstring& srcPath,
                             const std::string& meshKey, std::vector<MeshVertex>& outVertices);
};

} // namespace mye
