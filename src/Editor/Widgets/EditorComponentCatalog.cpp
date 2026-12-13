#include "Editor/Widgets/EditorComponentCatalog.h"

#include <cstring>
#include <string>
#include <unordered_map>

#include "Engine/Core/Ecs/ComponentRegistry.h"
#include "Engine/Core/Localization/Localization.h"
#include "Engine/Core/Ecs/World.h"

#include "imgui.h"

#include "fontawesome/IconsFontAwesome6.h"

namespace mye {

namespace {

const std::unordered_map<std::string, ComponentUiInfo>& Table()
{
    static const std::unordered_map<std::string, ComponentUiInfo> t = {
        // General
        { "Name", { ICON_FA_FONT, "General", "名前" } },
        { "LocalTransform", { ICON_FA_ARROWS_UP_DOWN_LEFT_RIGHT, "General", "トランスフォーム" } },
        { "Active", { ICON_FA_EYE, "General", "アクティブ" } },
        // M48f: 部位 (ソケット)。アタッチ先を公開する構造なので General 扱い
        { "Part", { ICON_FA_ANCHOR, "General", "部位" } },
        // M49: 部位の範囲 (箱/球ボリューム)。Part の添え物なので隣に置く
        { "PartBounds", { ICON_FA_BULLSEYE, "General", "部位の範囲" } },
        // Rendering
        { "MeshRenderer", { ICON_FA_CUBE, "Rendering", "メッシュレンダラー" } },
        { "SkinnedMesh", { ICON_FA_PERSON, "Rendering", "スキンメッシュ" } },
        { "Camera", { ICON_FA_VIDEO, "Rendering", "カメラ" } },
        { "Light", { ICON_FA_LIGHTBULB, "Rendering", "ライト" } },
        // M58b: 地形。描画専用レーンなので Rendering に置く
        // (Environment = Skybox/Fog は「シーン全体の環境設定」の棚で、地形は実体を持つ形状)
        { "Terrain", { ICON_FA_MOUNTAIN, "Rendering", "地形" } },
        // M56a: デカール。GBuffer の albedo を上描きする描画レーンなので Rendering に置く
        { "Decal", { ICON_FA_STAMP, "Rendering", "デカール" } },
        // M99f: 物ごとの最大描画距離・画面サイズカリングの除外。描画専用レーン
        { "RenderCulling", { ICON_FA_EYE_SLASH, "Rendering", "描画カリング" } },
        // M109: 見た目専用のグループ印 (ルック窓の「範囲: グループ」で使う)。描画専用レーン
        { "RenderGroup", { ICON_FA_LAYER_GROUP, "Rendering", "描画グループ" } },
        // M56f: ローカル反射プローブ。焼いた cubemap を環境スペキュラへ差し込む描画レーン
        { "ReflectionProbe", { ICON_FA_GLOBE, "Rendering", "反射プローブ" } },
        // 水面波 (Gerstner 波)
        { "WaterWave", { ICON_FA_WATER, "Rendering", "水面波" } },
        // レイトレ適用 (継承 / ON / OFF)。RT の描画範囲だけを決めるので Rendering に置く
        { "RayTracing", { ICON_FA_SUN, "Rendering", "レイトレーシング" } },
        // Physics
        { "Collider", { ICON_FA_VECTOR_SQUARE, "Physics", "コライダー" } },
        { "Rigidbody", { ICON_FA_CIRCLE_DOT, "Physics", "リジッドボディ" } },
        { "ConstantForce", { ICON_FA_BOLT, "Physics", "定常力" } },
        { "SpringJoint", { ICON_FA_LINK, "Physics", "スプリングジョイント" } },
        { "CharacterController", { ICON_FA_PERSON_RUNNING, "Physics", "キャラクターコントローラー" } },
        // M97a: 入力 → CharacterController。動かす相手の隣に置く
        { "CharacterInput", { ICON_FA_PERSON_WALKING, "Physics", "キャラクター入力操作" } },
        // M59b: シーン全体の物理環境 (重力ベクトル / 空気 / 風 / 水面)。Skybox/Fog と同じ
        // 「1 個だけ効く」設定物だが、消費者が物理なので棚は Physics に置く
        { "PhysicsEnvironment", { ICON_FA_GLOBE, "Physics", "物理環境" } },
        // M59b: 等方空力 (抗力 / 角抗力 / マグヌス)
        { "Aero", { ICON_FA_WIND, "Physics", "空力" } },
        // M59b2: 浮力 (水面は PhysicsEnvironment 側)
        { "Buoyancy", { ICON_FA_WATER, "Physics", "浮力" } },
        // M59d: 翼面 (子エンティティに置く)
        { "AeroSurface", { ICON_FA_PAPER_PLANE, "Physics", "翼面" } },
        // M60a: 関節。**動かしたい側 (子側) に付ける** 1 エンティティ 1 個の規約
        { "Joint", { ICON_FA_ARROWS_SPIN, "Physics", "ジョイント" } },
        // M80f: 破壊のルート (Add Component からは直接付ける想定。破片は生成関数が作る)
        { "Destructible", { ICON_FA_EXPLOSION, "Physics", "破壊可能" } },
        { "FracturePiece", { ICON_FA_PUZZLE_PIECE, "Physics", "破片" } },
        // Animation
        { "Animator", { ICON_FA_FILM, "Animation", "アニメーター" } },
        { "AnimatorController", { ICON_FA_CIRCLE_NODES, "Animation", "アニメーターコントローラー" } },
        { "TwoBoneIK", { ICON_FA_HAND, "Animation", "2 ボーン IK" } }, // M89l
        // VFX
        { "ParticleEmitter", { ICON_FA_FIRE, "VFX", "パーティクルエミッタ" } },
        { "FeelTrigger", { ICON_FA_BOLT, "VFX", "手触りの発火" } }, // M94d: 接触で .feel.json を鳴らす
        { "SpringFollow", { ICON_FA_WAVE_SQUARE, "Physics", "ばね追従" } }, // M94g
        { "DisturbanceField", { ICON_FA_WIND, "VFX", "かき乱しフィールド" } }, // M96: 歩き・攻撃・風でかき乱される格子の場 (霧など)
        { "DisturbanceSource", { ICON_FA_BOLT, "VFX", "かき乱しの源" } }, // M96
        { "DisturbancePusher", { ICON_FA_WIND, "VFX", "霧を押しのける" } }, // M96 の後の追補: 物ごとの押しのけ方
        { "SpriteRenderer", { ICON_FA_IMAGE, "VFX", "スプライトレンダラー" } },
        { "TrailRenderer", { ICON_FA_WIND, "VFX", "トレイルレンダラー" } },
        { "TextMesh", { ICON_FA_FONT, "VFX", "テキストメッシュ" } },
        { "Effect", { ICON_FA_WAND_MAGIC_SPARKLES, "VFX", "エフェクト" } },
        // Audio
        { "AudioSource", { ICON_FA_VOLUME_HIGH, "Audio", "オーディオソース" } },
        { "AudioListener", { ICON_FA_HEADPHONES, "Audio", "オーディオリスナー" } },
        // M76f/g: Deep-Modal 衝突音 (接触 → モーダル合成)
        { "ModalSound", { ICON_FA_DRUM, "Audio", "モーダルサウンド" } },
        // Environment
        { "Skybox", { ICON_FA_CLOUD, "Environment", "スカイボックス" } },
        { "Fog", { ICON_FA_SMOG, "Environment", "フォグ" } },
        { "CameraPostFx", { ICON_FA_SLIDERS, "Environment", "ポストエフェクト" } },
        // UI
        { "UIElement", { ICON_FA_WINDOW_MAXIMIZE, "UI", "UI 要素" } },
        { "RectTransform", { ICON_FA_VECTOR_SQUARE, "UI", "矩形トランスフォーム" } }, // M75a
        { "UICanvas", { ICON_FA_DESKTOP, "UI", "キャンバス" } }, // M75c
        { "UILayoutGroup", { ICON_FA_TABLE_COLUMNS, "UI", "レイアウトグループ" } }, // M75e
        { "UITextStyle", { ICON_FA_FONT, "UI", "文字の書式" } }, // M111g
        { "UILayoutElement", { ICON_FA_RULER_COMBINED, "UI", "レイアウト要素" } }, // M75e
        { "UIContentSizeFitter", { ICON_FA_COMPRESS, "UI", "コンテンツサイズフィッター" } }, // M75e
        { "UISelectable", { ICON_FA_HAND_POINTER, "UI", "選択可能 (Selectable)" } }, // M75f
        { "UIToggle", { ICON_FA_TOGGLE_ON, "UI", "トグル" } }, // M75f
        { "UISlider", { ICON_FA_SLIDERS, "UI", "スライダー" } }, // M75f
        { "UIToggleGroup", { ICON_FA_OBJECT_GROUP, "UI", "トグルグループ" } }, // M75f
        { "UIScrollbar", { ICON_FA_ARROWS_UP_DOWN, "UI", "スクロールバー" } }, // M75g
        { "UIScrollRect", { ICON_FA_SCROLL, "UI", "スクロールレクト" } }, // M75g
        { "UIDropdown", { ICON_FA_SQUARE_CARET_DOWN, "UI", "ドロップダウン" } }, // M75g
        { "UIDropdownItem", { ICON_FA_LIST_UL, "UI", "ドロップダウンの項目" } }, // M75g
        { "UIInputField", { ICON_FA_I_CURSOR, "UI", "入力欄" } }, // M111k
        { "UIEvents", { ICON_FA_LINK, "UI", "イベント配線" } }, // M111n
        // M82b: ナビメッシュ。ベイクした歩行面を持つ Surface (Agent / Obstacle 等は M82c 以降)
        { "NavMeshSurface", { ICON_FA_ROUTE, "Navigation", "ナビメッシュサーフェス" } },
        { "NavMeshAgent", { ICON_FA_PERSON_WALKING, "Navigation", "ナビメッシュエージェント" } }, // M82c
        { "NavMeshObstacle", { ICON_FA_BAN, "Navigation", "ナビメッシュ障害物" } }, // M82f
        { "NavMeshModifier", { ICON_FA_PAINT_ROLLER, "Navigation", "ナビメッシュモディファイア" } }, // M82g
        { "NavMeshLink", { ICON_FA_LINK, "Navigation", "ナビメッシュリンク" } }, // M82h
        // M83: AI の知覚
        { "AIPerception", { ICON_FA_EYE, "AI", "AI 知覚" } },
        { "AIStimulusSource", { ICON_FA_BULLSEYE, "AI", "AI 刺激源" } },
        { "BehaviorTree", { ICON_FA_SITEMAP, "AI", "ビヘイビアツリー" } }, // M85
        { "PatrolRoute", { ICON_FA_SHOE_PRINTS, "AI", "巡回ルート" } }, // M85g
        // M94: 2D レーン
        { "Sprite2D", { ICON_FA_IMAGES, "2D", "2D スプライト" } },
        { "SortingGroup2D", { ICON_FA_LAYER_GROUP, "2D", "2D ソートグループ" } },
        { "SpriteMask2D", { ICON_FA_MASKS_THEATER, "2D", "2D スプライトマスク" } },
        { "Tilemap", { ICON_FA_BORDER_ALL, "2D", "2D タイルマップ" } },
        { "Light2D", { ICON_FA_LIGHTBULB, "2D", "2D ライト" } },
        { "ShadowCaster2D", { ICON_FA_CIRCLE_HALF_STROKE, "2D", "2D シャドウキャスター" } }, // M94p
        { "Parallax2D", { ICON_FA_LAYER_GROUP, "2D", "2D 視差" } }, // M94q
        { "Line2D", { ICON_FA_BEZIER_CURVE, "2D", "2D 折れ線" } }, // M94r
        { "SpriteShape2D", { ICON_FA_MOUNTAIN, "2D", "2D スプライトシェイプ" } }, // M94s
        { "Effector2D", { ICON_FA_WIND, "2D", "2D エフェクター" } }, // M94t
        { "GridAgent2D", { ICON_FA_ROUTE, "2D", "2D グリッドエージェント" } }, // M94u
        { "Camera2DFollow", { ICON_FA_VIDEO, "2D", "2D カメラ追従" } }, // M94v
        { "PixelPerfectCamera2D", { ICON_FA_BORDER_ALL, "2D", "2D ピクセルパーフェクトカメラ" } }, // M94v
    };
    return t;
}

} // namespace

const ComponentUiInfo& ComponentUiFor(const char* name)
{
    static const ComponentUiInfo kScript = { ICON_FA_CODE, "Scripts", nullptr };
    const auto& t = Table();
    const auto it = t.find(name);
    return it != t.end() ? it->second : kScript;
}

const char* ComponentDisplayName(const char* name)
{
    const ComponentUiInfo& info = ComponentUiFor(name);
    return (info.ja != nullptr && CurrentLanguage() != Lang::En) ? info.ja : name;
}

const std::vector<const char*>& ComponentUiCategories()
{
    static const std::vector<const char*> cats = { "General",   "Rendering", "Physics",
                                                   "Animation", "VFX",       "Audio",
                                                   "Environment", "Navigation", "UI",
                                                   "2D", "Scripts" };
    return cats;
}

const char* ComponentCategoryLabel(const char* categoryKey)
{
    // キー (英語) は InspectorWindow の strcmp 照合に使うので、表示だけを差し替える
    if (CurrentLanguage() == Lang::En || categoryKey == nullptr) {
        return categoryKey;
    }
    struct Row { const char* key; const char* ja; };
    static const Row kRows[] = {
        { "General", "一般" },      { "Rendering", "レンダリング" }, { "Physics", "物理" },
        { "Animation", "アニメーション" }, { "VFX", "エフェクト" },  { "Audio", "オーディオ" },
        { "Environment", "環境" },  { "Navigation", "ナビゲーション" }, { "UI", "UI" },
        { "2D", "2D" },             { "Scripts", "スクリプト" },
    };
    for (const Row& r : kRows) {
        if (std::strcmp(r.key, categoryKey) == 0) {
            return r.ja;
        }
    }
    return categoryKey;
}

const ImVec4& ComponentCategoryColor(const char* categoryKey)
{
    // 9 カテゴリを見分けるための等間隔な色相。帯はテーマの配色ルール 1 に従う
    struct Row { const char* key; ImVec4 color; };
    static const Row kRows[] = {
        { "General", ImVec4(0.62f, 0.65f, 0.72f, 1.0f) },     // 灰 (無彩に寄せる)
        { "Rendering", ImVec4(0.80f, 0.68f, 0.42f, 1.0f) },   // 金 (ライト/カメラの連想)
        { "Physics", ImVec4(0.52f, 0.73f, 0.55f, 1.0f) },     // 緑
        { "Animation", ImVec4(0.71f, 0.56f, 0.79f, 1.0f) },   // 紫
        { "VFX", ImVec4(0.80f, 0.55f, 0.42f, 1.0f) },         // 炎
        { "Audio", ImVec4(0.44f, 0.71f, 0.71f, 1.0f) },       // 青緑
        { "Environment", ImVec4(0.68f, 0.71f, 0.44f, 1.0f) }, // 黄緑
        { "UI", ImVec4(0.52f, 0.64f, 0.82f, 1.0f) },          // 青
        { "2D", ImVec4(0.82f, 0.62f, 0.72f, 1.0f) },          // 薄紅 (Scripts の桃と見分ける)
        { "Scripts", ImVec4(0.79f, 0.54f, 0.62f, 1.0f) },     // 桃
    };
    if (categoryKey != nullptr) {
        for (const Row& r : kRows) {
            if (std::strcmp(r.key, categoryKey) == 0) {
                return r.color;
            }
        }
    }
    return kRows[0].color; // 未知キーは General 扱い
}

EntityIconInfo EntityIconInfoFor(World& world, EntityID e)
{
    const Archetype* arch = world.GetArchetype(e);
    if (!arch) {
        return { ICON_FA_CIRCLE, "General" };
    }
    const ComponentRegistry& reg = ComponentRegistry::Get();
    // TypeId 昇順 = ビルトインが先。最初に見つかった非 General の登録済みコンポーネントが代表
    for (ComponentTypeId t : arch->Types()) {
        const ComponentDesc& desc = reg.Desc(t);
        if (desc.flags & kComponentHidden) {
            continue;
        }
        const auto& table = Table();
        const auto it = table.find(desc.name);
        if (it == table.end()) {
            return { ICON_FA_CODE, "Scripts" }; // スクリプトコンポーネント
        }
        if (std::strcmp(it->second.category, "General") == 0) {
            continue;
        }
        return { it->second.icon, it->second.category };
    }
    return { ICON_FA_CIRCLE, "General" }; // 空のグループノード
}

} // namespace mye
