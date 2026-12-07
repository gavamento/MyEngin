#include "Editor/Asset/AssetOpsSelfTest.h"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <Windows.h>

#include "nlohmann/json.hpp"

#include "Editor/App/EditorSettings.h"
#include "Editor/Asset/AssetOps.h"
#include "Editor/Asset/AssetPreviewCache.h"
#include "Editor/Scene/Selection.h"
#include "Editor/Undo/UndoStack.h"
#include "Editor/Windows/Asset/AssetBrowserWindow.h" // AssetTileLabel
#include "Engine/Core/Diagnostics/Log.h"
#include "Engine/Engine/AI/BehaviorTreeLibrary.h"
#include "Engine/Engine/App/Project.h" // CountProjectScriptSources
#include "Engine/Engine/Asset/AssetDatabase.h"
#include "Engine/Engine/Asset/TerrainAsset.h"
#include "Engine/Engine/Loop/EngineLoop.h"
#include "Engine/Engine/Scene/Prefab.h"
#include "Engine/Engine/Scene/Scene.h"
#include "Engine/Platform/PathUtil.h"
#include "Engine/Renderer/Device/ShadingModel.h"
#include "Engine/Renderer/Device/GraphicsDevice.h"     // M79 sub-04: サーフェステンプレートの実コンパイル確認
#include "Engine/Renderer/Shader/ProjectShaderProperties.h" // M79 sub-04: properties の JSON 往復確認
#include "Engine/Renderer/RayTracing/RtTypes.h" // kRtReflClass* (M67)
#include "Engine/Renderer/Shader/ShaderManager.h"

namespace fs = std::filesystem;

namespace mye {

namespace {

void WriteDummy(const fs::path& path)
{
    std::ofstream f(path, std::ios::binary);
    f << "dummy";
}

} // namespace

bool RunAssetOpsSelfTest()
{
    MYE_LOG_INFO("==== AssetOps self test ====");
    int failCount = 0;
    auto check = [&](bool cond, const char* what) {
        if (cond) {
            MYE_LOG_INFO("  PASS: %s", what);
        } else {
            MYE_LOG_ERROR("  FAIL: %s", what);
            ++failCount;
        }
    };

    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / L"mye_assetops_selftest";
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);

    EngineContext ctx; // assetDb は null (テーブル更新は AssetDatabaseSelfTest が担当)

    {
        const fs::path locked = root / L"locked.anim.json";
        WriteDummy(locked);
        HANDLE handle = CreateFileW(locked.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
        const bool rejected = handle != INVALID_HANDLE_VALUE
            && !WriteFileReplacing(locked.wstring(), "replacement");
        if (handle != INVALID_HANDLE_VALUE) {
            CloseHandle(handle);
        }
        std::ifstream f(locked, std::ios::binary);
        std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        check(rejected && bytes == "dummy", "failed replacement preserves previous asset bytes");
        f.close();
        const bool replaced = WriteFileReplacing(locked.wstring(), "updated");
        std::ifstream updatedFile(locked, std::ios::binary);
        std::string updated((std::istreambuf_iterator<char>(updatedFile)),
                            std::istreambuf_iterator<char>());
        check(replaced && updated == "updated", "successful replacement publishes complete asset bytes");
    }

    {
        const struct {
            const wchar_t* filename;
            std::wstring (*create)(EngineContext&, const std::wstring&, const std::string&);
        } cases[] = {
            { L"existing.mat.json", &CreateMaterialAsset },
            { L"existing.sound.json", &CreateSoundAsset },
            { L"existing.mixer.json", &CreateMixerAsset },
            { L"existing.physmat.json", &CreatePhysMatAsset },
            { L"existing.bt.json", &CreateBehaviorTreeAsset },
            { L"existing.bb.json", &CreateBlackboardAsset },
            { L"existing.spriteanim.json", &CreateSpriteAnimAsset },
            { L"existing.shape2d.json", &CreateShape2DAsset },
            { L"existing.spriteshape.json", &CreateSpriteShapeAsset },
            { L"existing.tilepalette.json", &CreateTilePaletteAsset },
            { L"existing.tilemap.json", &CreateTilemapAsset },
        };
        bool preserved = true;
        for (const auto& item : cases) {
            const fs::path path = root / item.filename;
            WriteDummy(path);
            preserved = item.create(ctx, root.wstring(), "existing").empty() && preserved;
            std::ifstream f(path, std::ios::binary);
            std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            preserved = (bytes == "dummy") && preserved;
        }
        const fs::path scenePath = root / L"existing.scene.json";
        WriteDummy(scenePath);
        preserved = CreateSceneAsset(root.wstring(), "existing").empty() && preserved;
        std::ifstream sceneFile(scenePath, std::ios::binary);
        std::string sceneBytes((std::istreambuf_iterator<char>(sceneFile)), std::istreambuf_iterator<char>());
        check(preserved && sceneBytes == "dummy", "create refuses duplicate assets and preserves bytes");
    }

    // ---- (1) 複合サフィックス維持 + .meta 同伴 ----
    const fs::path walk = root / L"walk.anim.json";
    WriteDummy(walk);
    WriteDummy(walk.wstring() + L".meta");
    const std::wstring run = RenameAsset(ctx, walk.wstring(), "run");
    check(run == (root / L"run.anim.json").wstring(),
          "rename keeps compound suffix (.anim.json)");
    check(fs::exists(run, ec) && !fs::exists(walk, ec), "renamed file exists, old one is gone");
    check(fs::exists(run + L".meta", ec) && !fs::exists(walk.wstring() + L".meta", ec),
          "meta sidecar renamed alongside (GUID preserved)");

    // ---- (1b) M45c の複合サフィックス (.sound.json / .mixer.json) ----
    // kCompound に載っていないと "x.sound (1).json" になり ClassifyPath が壊れる
    const fs::path hit = root / L"hit.sound.json";
    WriteDummy(hit);
    const std::wstring hurt = RenameAsset(ctx, hit.wstring(), "hurt");
    check(hurt == (root / L"hurt.sound.json").wstring(),
          "rename keeps compound suffix (.sound.json)");
    check(AssetDatabase::ClassifyPath(hurt) == AssetType::Sound, "classify .sound.json as Sound");
    const fs::path mixer = root / L"main.mixer.json";
    WriteDummy(mixer);
    check(RenameAsset(ctx, mixer.wstring(), "game") == (root / L"game.mixer.json").wstring(),
          "rename keeps compound suffix (.mixer.json)");

    // ---- (1b2) M85 の複合サフィックス (.bt.json / .bb.json): 作成 → 改名で拡張子が保たれる ----
    {
        const std::wstring treePath = CreateBehaviorTreeAsset(ctx, root.wstring(), "guard");
        const std::wstring bbPath = CreateBlackboardAsset(ctx, root.wstring(), "guard");
        check(treePath == (root / L"guard.bt.json").wstring() && bbPath == (root / L"guard.bb.json").wstring()
                  && fs::exists(treePath, ec) && fs::exists(bbPath, ec),
              "create behavior tree / blackboard writes the compound-suffix files");
        check(RenameAsset(ctx, treePath, "watch") == (root / L"watch.bt.json").wstring(),
              "rename keeps compound suffix (.bt.json)");
        check(RenameAsset(ctx, bbPath, "watch") == (root / L"watch.bb.json").wstring(),
              "rename keeps compound suffix (.bb.json)");
        std::ifstream treeFile(root / L"watch.bt.json", std::ios::binary);
        nlohmann::json treeJson;
        bool parsed = true;
        try {
            treeFile >> treeJson;
        } catch (const nlohmann::json::exception&) {
            parsed = false;
        }
        BehaviorTreeAsset loaded;
        check(parsed && BehaviorTreeLibrary::FromJson(treeJson, loaded) && loaded.nodes.size() == 1,
              "a new behavior tree file is a valid tree (one root node)");
    }

    // ---- (1c) M48d の複合サフィックス (.actor.json) ----
    const fs::path goblin = root / L"goblin.actor.json";
    WriteDummy(goblin);
    const std::wstring orc = RenameAsset(ctx, goblin.wstring(), "orc");
    check(orc == (root / L"orc.actor.json").wstring(),
          "rename keeps compound suffix (.actor.json)");
    check(AssetDatabase::ClassifyPath(orc) == AssetType::Actor, "classify .actor.json as Actor");
    // 連番も複合サフィックスを保つ (壊れると "orc.actor (1).json" になり種別判定が落ちる)
    WriteDummy(root / L"dup.actor.json");
    const fs::path dupSrc = root / L"sub" / L"dup.actor.json";
    fs::create_directories(root / L"sub", ec);
    WriteDummy(dupSrc);
    const std::wstring dupMoved = MoveAssetToFolder(ctx, dupSrc.wstring(), root.wstring());
    check(dupMoved == (root / L"dup (1).actor.json").wstring(),
          "numbering keeps the compound suffix (.actor.json)");

    // ---- (1d) Create > Actor が実際に読み込める最小アセットを吐くこと (M48d) ----
    // ここが崩れると「作った直後のアセットが配置できない」形で壊れる
    {
        const std::wstring created = CreateActorAsset(ctx, root.wstring(), "Goblin King");
        check(!created.empty() && fs::exists(created, ec), "Create > Actor writes a file");
        check(AssetDatabase::ClassifyPath(created) == AssetType::Actor,
              "the created file is classified as Actor");
        PrefabLibrary lib;
        const uint64_t h = lib.LoadFromFile(created);
        check(h != 0 && lib.Get(h) && lib.Get(h)->actorFormat && lib.Get(h)->entities.size() == 1,
              "the created actor loads back as a single-root actor-format asset");
        Scene s;
        const uint64_t rootFid = Prefab::Instantiate(s, lib, h, 0);
        s.GetWorld().ApplyStructuralChanges();
        GameObject g = s.FindByFileId(rootFid);
        check(g && s.GetWorld().AliveCount() == 1
                  && std::string(s.GetWorld().GetName(g.Id())) == "Goblin King",
              "the created actor instantiates to one entity named after the asset");
    }
    check(AssetDatabase::ClassifyPath(L"a.ogg") == AssetType::Audio, "classify .ogg as Audio");

    // ---- M78: Asset Browser Create (post / compute / fxstack / set) ----
    {
        ctx.assetsRoot = root.wstring();
        const fs::path stacks = root / L"fx";
        const fs::path vfx = root / L"vfx";
        fs::create_directories(stacks, ec);
        fs::create_directories(vfx, ec);
        const std::wstring post = CreatePostShaderAsset(ctx, vfx.wstring(), "M78 Post");
        check(post == (vfx / L"M78 Post.post.hlsl").wstring(),
              "post shader is written to the chosen browser folder");
        check(fs::exists(post, ec), "post shader file exists");

        const std::wstring cs = CreateComputeShaderAsset(ctx, vfx.wstring(), "M78 Fill");
        check(cs == (vfx / L"M78 Fill.cs.hlsl").wstring(),
              "compute shader is written to the chosen browser folder");
        check(fs::exists(cs, ec), "compute shader file exists");

        check(CreatePostShaderAsset(ctx, (root / L"other").wstring(), "M78 Post").empty(),
              "duplicate post short name under assets is rejected");
        // M79 sub-04: .cs.hlsl 判定の off-by-one 回帰 (修正前は IsProjectIndexedShaderFilename が
        // 常に false を返すので ProjectShaderShortNameInUse が既存の "M78 Fill.cs.hlsl" を
        // 見つけられず、この重複作成が誤って成功してしまう
        check(CreateComputeShaderAsset(ctx, (root / L"other").wstring(), "M78 Fill").empty(),
              "duplicate compute short name under assets is rejected (.cs.hlsl off-by-one)");

        const std::wstring stack = CreateFxStackAsset(ctx, stacks.wstring(), "M78 Stack");
        check(stack == (stacks / L"M78 Stack.fxstack.json").wstring(), "fxstack path");
        check(AssetDatabase::ClassifyPath(stack) == AssetType::FxStack, "classify fxstack");
        std::ifstream stackIn(stack);
        const nlohmann::json stackJson =
            nlohmann::json::parse(std::istreambuf_iterator<char>(stackIn),
                                  std::istreambuf_iterator<char>());
        check(stackJson.contains("passes") && stackJson["passes"].is_array()
                  && stackJson["passes"].size() == 1
                  && stackJson["passes"][0].value("shader", "") == "M78 Stack.post",
              "fxstack references the matching .post shader name");

        const fs::path fxstackRename = root / L"demo.fxstack.json";
        WriteDummy(fxstackRename);
        check(RenameAsset(ctx, fxstackRename.wstring(), "other")
                  == (root / L"other.fxstack.json").wstring(),
              "rename keeps compound suffix (.fxstack.json)");

        const std::wstring setStack = CreatePostEffectSet(ctx, stacks.wstring(), "M78 Set");
        check(setStack == (stacks / L"M78 Set.fxstack.json").wstring(), "post effect set stack path");
        check(fs::exists(stacks / L"M78 Set.post.hlsl", ec),
              "post effect set writes post shader beside the stack");
    }

    // ---- M79 sub-04: サーフェスシェーダーの作成メニュー + テンプレートの実コンパイル確認 ----
    {
        const fs::path vfx2 = root / L"vfx2";
        fs::create_directories(vfx2, ec);
        const std::wstring surf = CreateSurfaceShaderAsset(ctx, vfx2.wstring(), "M79 Surface");
        check(surf == (vfx2 / L"M79 Surface.surface.hlsl").wstring(),
              "surface shader is written to the chosen browser folder");
        check(fs::exists(surf, ec), "surface shader file exists");
        check(CreateSurfaceShaderAsset(ctx, (root / L"other2").wstring(), "M79 Surface").empty(),
              "duplicate surface short name under assets is rejected");

        // テンプレートがそのままコンパイル成功すること (spec §4.3、受け入れ条件 9)。
        // WARP デバイスでの実コンパイルなので他の M79 SelfTest (SurfaceShaderSelfTest 等) と同じ手法
        GraphicsDevice device;
        const bool deviceOk = device.Init(true);
        check(deviceOk, "WARP device init (surface template compile check)");
        if (deviceOk) {
            std::vector<std::wstring> dirs = { vfx2.wstring() };
            const std::wstring engineShaderDir = FindEngineShaderDir();
            check(!engineShaderDir.empty(),
                  "engine shader dir found (needed for MyEngineSurface.hlsli)");
            if (!engineShaderDir.empty()) {
                dirs.push_back(engineShaderDir);
            }
            ShaderManager sm;
            const bool smOk = sm.Init(device, dirs);
            check(smOk, "shader manager init (surface template)");
            if (smOk) {
                const AssetID id = sm.LoadSurface("M79 Surface.surface");
                const SurfaceProgram* prog = sm.GetSurface(id);
                check(prog != nullptr && prog->valid,
                      "Create > Shader > Surface Shader のテンプレートがそのままコンパイル成功する");
                if (prog && !prog->valid) {
                    MYE_LOG_ERROR("  template compile error: %s", prog->errorMessage.c_str());
                }
                // スキンメッシュ用の生成 VS (M109 sub-10) も作者のファイルを変えずにコンパイルできること
                check(sm.GetSurfaceSkin(id) != nullptr,
                      "テンプレートのスキン版エントリ (色・影・速度) もコンパイル成功する");
            }
        }
    }

    // ---- M79 sub-04: マテリアル Properties の JSON 往復 (schema 型ごとの復号・エンコード) ----
    {
        const char* hlsl = "/*@MyEngineProperties\n"
                          "_Tint (\"Tint\", Color) = (1,1,1,1)\n"
                          "_Amp (\"Amp\", Range(0,1)) = 0.2\n"
                          "_MainTex (\"Main Tex\", 2D) = \"white\" {}\n"
                          "@*/\n";
        const PropertyParseResult schema = ParseProperties(hlsl);
        check(schema.ok && schema.properties.size() == 3, "test schema parses (Color/Range/Tex2D)");

        // 数値 GUID (Tex2D) + 通常の数値 (Range) + 配列 (Color) + スキーマに無いキー (保持)
        const std::string propsJson =
            R"({"_Tint":[0.1,0.2,0.3,0.4],"_Amp":0.75,"_MainTex":1234567890123,"_Unknown":"legacy"})";
        std::unordered_map<std::string, PropValue> decoded;
        DecodeMaterialProperties(propsJson, &schema, decoded);
        check(decoded.count("_MainTex") == 1
                  && std::holds_alternative<std::string>(decoded["_MainTex"])
                  && std::get<std::string>(decoded["_MainTex"]) == "1234567890123",
              "Tex2D の JSON 数値は 10 進文字列 (Material.texture と同じ内部表現) で復号される");
        check(decoded.count("_Amp") == 1 && std::holds_alternative<float>(decoded["_Amp"])
                  && std::get<float>(decoded["_Amp"]) == 0.75f,
              "Range は float で復号される");
        check(decoded.count("_Unknown") == 1
                  && std::holds_alternative<std::string>(decoded["_Unknown"])
                  && std::get<std::string>(decoded["_Unknown"]) == "legacy",
              "スキーマに無いキーも保持される");

        const std::string encoded = EncodeMaterialProperties(decoded);
        const nlohmann::json encodedJson = nlohmann::json::parse(encoded);
        check(encodedJson["_MainTex"].is_number_unsigned()
                  && encodedJson["_MainTex"].get<uint64_t>() == 1234567890123ull,
              "10 進文字列で保持した Tex2D の GUID は JSON 数値として書き出される "
              "(文字列のままだと次回ロードで 16 進として誤読される)");
        check(encodedJson["_Unknown"].is_string() && encodedJson["_Unknown"] == "legacy",
              "スキーマに無いキーは文字列のまま書き出される");
        check(encodedJson["_Amp"].is_number() && encodedJson["_Amp"].get<float>() == 0.75f,
              "Range はそのまま数値で書き出される");

        // 組込み名の Tex2D はそのまま文字列で往復する (数字だけの文字列と誤認しない)
        std::unordered_map<std::string, PropValue> builtin;
        DecodeMaterialProperties(R"({"_MainTex":"white"})", &schema, builtin);
        check(std::holds_alternative<std::string>(builtin["_MainTex"])
                  && std::get<std::string>(builtin["_MainTex"]) == "white",
              "組込み名の Tex2D はそのまま文字列");
        const nlohmann::json builtinEncoded =
            nlohmann::json::parse(EncodeMaterialProperties(builtin));
        check(builtinEncoded["_MainTex"].is_string() && builtinEncoded["_MainTex"] == "white",
              "組込み名は JSON 文字列のまま書き出される (数値化されない)");
    }

    // ---- M79 sub-04 round 2: シェーダを A→B→A と切り替えても Properties が保持される ----
    // (round 1 は combo 切替のたびに matEdit_.properties.clear() していて、コンボを触って
    // 戻すだけで調整値が消える静かなデータ損失だった = spec §4.1 の失敗時表「スキーマに無い
    // キーは保持 (シェーダを戻したとき値が残る)」に反していた。修正は
    // ApplyMaterialShaderSelection を経由させ、properties には一切触れないようにすること)
    {
        const char* hlslA = "/*@MyEngineProperties\n_Tint (\"Tint\", Color) = (1,1,1,1)\n@*/\n";
        const PropertyParseResult schemaA = ParseProperties(hlslA);
        std::unordered_map<std::string, PropValue> properties;
        DecodeMaterialProperties(R"({"_Tint":[0.8,0.2,0.2,1.0]})", &schemaA, properties);

        std::string shader = "A.surface";
        ApplyMaterialShaderSelection(shader, "B.surface"); // A -> B
        check(shader == "B.surface" && properties.size() == 1,
              "シェーダ切替 (A->B) はシェーダ名だけを変え、properties には触れない");
        ApplyMaterialShaderSelection(shader, "A.surface"); // B -> A (戻す)
        check(shader == "A.surface", "シェーダ切替 (B->A) で元のシェーダ名に戻せる");

        const nlohmann::json roundTrip = nlohmann::json::parse(EncodeMaterialProperties(properties));
        check(roundTrip.contains("_Tint") && roundTrip["_Tint"][0].get<float>() == 0.8f
                  && roundTrip["_Tint"][1].get<float>() == 0.2f,
              "A->B->A と切り替えて戻しても _Tint の値は保持される (round 1 の "
              "properties.clear() 回帰)");
    }

    // ---- M79 sub-04-fix (review-1 #5): Properties スキーマキャッシュの無効化 ----
    // matSchemaCache_ / fxstackEditState_.schemaCache が使う PropertySchemaCache の契約を検証する。
    // 修正前は shaderName だけをキーにした素朴な map で、実行して確かめたところファイルを
    // 書き換えても古いスキーマを返し続けていた (Editor 再起動まで直らない)
    {
        const fs::path cacheProbe = root / L"CacheProbe.surface.hlsl";
        std::ofstream(cacheProbe, std::ios::binary)
            << "/*@MyEngineProperties\n_A (\"A\", Float) = 0\n@*/\n";

        PropertySchemaCache cache;
        int fetchCount = 0;
        const auto fetch = [&]() -> PropertyParseResult {
            ++fetchCount;
            std::ifstream f(cacheProbe, std::ios::binary);
            std::string src((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            return ParseProperties(src);
        };

        const PropertyParseResult& first = cache.GetOrFetch("CacheProbe.surface", cacheProbe, fetch);
        check(first.ok && first.properties.size() == 1 && fetchCount == 1,
              "初回取得はファイルを読んで 1 プロパティのスキーマを返す");

        const PropertyParseResult& second = cache.GetOrFetch("CacheProbe.surface", cacheProbe, fetch);
        check(second.properties.size() == 1 && fetchCount == 1,
              "ファイル未変更なら 2 回目はキャッシュを返し再パースしない (毎フレーム I/O を避ける)");

        // ホットリロードで Properties を追記した状況を模す。mtime の解像度に依存しないよう
        // 明示的に未来の時刻へ進める
        std::ofstream(cacheProbe, std::ios::binary)
            << "/*@MyEngineProperties\n_A (\"A\", Float) = 0\n_B (\"B\", Float) = 1\n@*/\n";
        const auto bumped = fs::last_write_time(cacheProbe, ec) + std::chrono::seconds(5);
        fs::last_write_time(cacheProbe, bumped, ec);

        const PropertyParseResult& third = cache.GetOrFetch("CacheProbe.surface", cacheProbe, fetch);
        check(third.ok && third.properties.size() == 2 && fetchCount == 2,
              "review-1 #5: 更新時刻が変わったら再パースし、新しい Properties (_B) を返す "
              "(修正前は Editor 再起動までスキーマが古いままだった)");

        // ファイルが消えたときはキャッシュに固定せず毎回取り直す (取得失敗を凍結しない)
        fs::remove(cacheProbe, ec);
        const PropertyParseResult& fourth = cache.GetOrFetch("CacheProbe.surface", cacheProbe, fetch);
        check(fourth.properties.empty() && fetchCount == 3,
              "ファイルが見つからないときはキャッシュに固定せず毎回取り直す");

        // 消えていたファイルが復活したとき (未検出→検出) も新しい内容を反映する
        std::ofstream(cacheProbe, std::ios::binary)
            << "/*@MyEngineProperties\n_A (\"A\", Float) = 0\n@*/\n";
        const PropertyParseResult& fifth = cache.GetOrFetch("CacheProbe.surface", cacheProbe, fetch);
        check(fifth.ok && fifth.properties.size() == 1 && fetchCount == 4,
              "消えていたファイルが復活したときも新しい内容を反映する");

        // 反証: 「選択中のシェーダを別のシェーダへ切り替えている間 (round 2 の A→B→A) に、
        // 元のシェーダのファイルがホットリロードで変わっていたら」選び直した時点で最新化されるか。
        // shaderName ごとに独立したエントリを持つ設計なので、B を挟んでも A の鮮度判定は A 自身の
        // 更新時刻だけで決まる (「選ばれていない間は判定しない」という抜け道を作らない)
        const fs::path otherProbe = root / L"OtherProbe.surface.hlsl";
        std::ofstream(otherProbe, std::ios::binary)
            << "/*@MyEngineProperties\n_X (\"X\", Float) = 0\n@*/\n";
        const PropertyParseResult& other = cache.GetOrFetch(
            "OtherProbe.surface", otherProbe, [&]() -> PropertyParseResult {
                std::ifstream f(otherProbe, std::ios::binary);
                std::string src((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                return ParseProperties(src);
            });
        check(other.ok && other.properties.size() == 1, "別名のキーは独立したエントリを持つ");

        std::ofstream(cacheProbe, std::ios::binary)
            << "/*@MyEngineProperties\n_A (\"A\", Float) = 0\n_C (\"C\", Float) = 2\n@*/\n";
        const auto bumped2 = fs::last_write_time(cacheProbe, ec) + std::chrono::seconds(10);
        fs::last_write_time(cacheProbe, bumped2, ec);

        const PropertyParseResult& returned = cache.GetOrFetch("CacheProbe.surface", cacheProbe, fetch);
        check(returned.ok && returned.properties.size() == 2,
              "反証: 別シェーダを選んでいる間に元のシェーダのファイルが変わっても、"
              "選び直した時点で最新のスキーマになる (選択が外れている間は判定しない、"
              "という抜け道が無い)");
    }

    // ---- (1e) M50b: 緩いサニタイズ (日本語を通す) + Create の同名連番 ----
    // Create Prefab (Hierarchy) と Create > Actor が共有する経路。上書きは
    // パスハッシュ再登録 = 既存インスタンスの黙った張り替えなので、連番は安全装置
    {
        check(SanitizeFileName("敵/ボス:*?\"<>|", "Prefab") == "敵ボス",
              "sanitize strips only forbidden characters (Japanese passes)");
        check(SanitizeFileName("  ", "Prefab") == std::string("Prefab")
                  && SanitizeFileName("name... ", "Prefab") == "name",
              "sanitize falls back when empty and trims trailing dots/spaces");
        const std::wstring first = CreateActorAsset(ctx, root.wstring(), "武器");
        const std::wstring second = CreateActorAsset(ctx, root.wstring(), "武器");
        check(first == (root / L"武器.actor.json").wstring() && fs::exists(first, ec),
              "Create > Actor accepts a Japanese name");
        check(second == (root / L"武器 (1).actor.json").wstring() && fs::exists(second, ec)
                  && fs::exists(first, ec),
              "creating the same name again numbers instead of overwriting (path-hash safety)");
        check(MakeUniqueAssetPath(root.wstring(), L"武器.actor.json")
                  == (root / L"武器 (2).actor.json").wstring(),
              "MakeUniqueAssetPath keeps the compound suffix while numbering");
    }

    // ---- (2) 通常拡張子 ----
    const fs::path tex = root / L"tex.png";
    WriteDummy(tex);
    const std::wstring icon = RenameAsset(ctx, tex.wstring(), "icon");
    check(icon == (root / L"icon.png").wstring(), "rename keeps simple extension (.png)");

    // ---- (3) 同名衝突 → " (1)" 連番 ----
    const fs::path b = root / L"b.png";
    WriteDummy(b);
    const std::wstring collided = RenameAsset(ctx, b.wstring(), "icon");
    check(collided == (root / L"icon (1).png").wstring(),
          "name collision resolves with \" (1)\" suffix");

    // ---- (4) 不正文字は拒否 (ファイルは無傷) ----
    check(RenameAsset(ctx, icon, "bad/name").empty() && fs::exists(icon, ec),
          "invalid characters are rejected (file untouched)");

    // ---- (5) 同名 no-op ----
    check(RenameAsset(ctx, icon, "icon").empty(), "same name is a no-op");

    // ---- (6) フォルダリネーム (中身と .meta ごと移動) ----
    const fs::path sub = root / L"sub";
    fs::create_directories(sub, ec);
    WriteDummy(sub / L"child.png");
    WriteDummy((sub / L"child.png").wstring() + L".meta");
    const std::wstring moved = RenameAsset(ctx, sub.wstring(), "renamed");
    check(moved == (root / L"renamed").wstring() && fs::is_directory(moved, ec),
          "folder rename works");
    check(fs::exists(fs::path(moved) / L"child.png", ec)
              && fs::exists((fs::path(moved) / L"child.png").wstring() + L".meta", ec),
          "folder contents (incl. meta) move with the folder");

    fs::remove_all(root, ec);

    // ---- (7) スクリプトアタッチ (M31): 種別分類とガード ----
    // .cs は Script 種別に分類され、AttachScriptToEntity のディスパッチが成立する
    check(AssetDatabase::ClassifyPath(L"Foo.cs") == AssetType::Script,
          "classify .cs as Script (attach dispatch key)");
    check(AssetDatabase::ClassifyPath(L"Foo.png") != AssetType::Script,
          "classify .png as non-Script");
    // 非 .cs パスは種別ガードで即 false (scene/entity に触れないので null ctx でも安全)。
    // 実アタッチ (コンポーネント付与 + Undo) はエディタでの D&D 手動確認で担保する。
    {
        Selection sel;
        UndoStack undo;
        check(!AttachScriptToEntity(ctx, sel, undo, L"model.glb", kNullEntity),
              "AttachScriptToEntity rejects non-.cs payload (guard, no scene deref)");
    }

    // ---- (8) M51i: Duplicate = 連番 + 新 GUID / Delete = ごみ箱 / ファイル操作 Undo ----
    {
        const fs::path r2 = fs::temp_directory_path(ec) / L"mye_assetops_selftest_m51i";
        fs::remove_all(r2, ec);
        fs::create_directories(r2, ec);
        Scene scene; // ファイル操作エントリは Scene に触れない (Undo 呼び出しのダミー)
        Selection sel;
        UndoStack undo;
        undo.SetFileOpContext(&ctx);

        // Duplicate: 連番命名 + 新 GUID 発行 (本体コピー・旧 .meta 非コピー)
        const fs::path hero = r2 / L"hero.png";
        WriteDummy(hero);
        const uint64_t srcGuid = AssetDatabase::EnsureMeta(hero.wstring());
        const std::wstring dup = DuplicateAsset(ctx, hero.wstring(), &undo);
        check(dup == (r2 / L"hero (1).png").wstring(), "duplicate numbers the copy");
        check(fs::exists(dup, ec) && fs::exists(dup + L".meta", ec),
              "duplicate writes the body and issues a sidecar .meta");
        AssetMeta dm;
        check(AssetDatabase::ReadMeta(dup + L".meta", dm) && dm.guid != 0 && dm.guid != srcGuid,
              "duplicate gets a fresh GUID (old .meta is not copied)");

        // 複合サフィックスも連番で維持される
        const fs::path unit = r2 / L"unit.actor.json";
        WriteDummy(unit);
        check(DuplicateAsset(ctx, unit.wstring(), nullptr)
                  == (r2 / L"unit (1).actor.json").wstring(),
              "duplicate keeps the compound suffix while numbering");

        // 宛先に孤児 .meta が残っていても旧 GUID を継がない (先に除去して新規発行)
        AssetMeta stale;
        stale.guid = 0xDEADBEEFDEADBEEFull;
        stale.type = AssetType::Texture;
        AssetDatabase::WriteMeta((r2 / L"hero (2).png.meta").wstring(), stale);
        const std::wstring dup2 = DuplicateAsset(ctx, hero.wstring(), nullptr);
        AssetMeta dm2;
        check(dup2 == (r2 / L"hero (2).png").wstring()
                  && AssetDatabase::ReadMeta(dup2 + L".meta", dm2) && dm2.guid != stale.guid,
              "duplicate does not inherit a stale orphan .meta GUID");

        // Duplicate の Undo/Redo (undo = ごみ箱へ / redo = 再複製で同じパスハッシュ GUID)
        const uint64_t serial0 = undo.StateSerial();
        undo.Undo(scene, sel);
        check(!fs::exists(dup, ec) && !fs::exists(dup + L".meta", ec),
              "undo duplicate recycles the copy together with its .meta");
        undo.Redo(scene, sel);
        AssetMeta dm3;
        check(fs::exists(dup, ec) && AssetDatabase::ReadMeta(dup + L".meta", dm3)
                  && dm3.guid == dm.guid,
              "redo duplicate re-copies and re-issues the same path-hash GUID");
        check(undo.StateSerial() == serial0,
              "file op entries do not disturb the scene dirty serial");

        // Rename の Undo/Redo (Relocate の往復 + .meta 同伴)
        const std::wstring renamed = RenameAsset(ctx, dup, "clone", &undo);
        check(renamed == (r2 / L"clone.png").wstring(), "rename with undo recording works");
        undo.Undo(scene, sel);
        check(fs::exists(dup, ec) && fs::exists(dup + L".meta", ec) && !fs::exists(renamed, ec),
              "undo rename moves the file (and .meta) back");
        undo.Redo(scene, sel);
        check(fs::exists(renamed, ec) && !fs::exists(dup, ec),
              "redo rename applies the forward relocate again");

        // 逆操作先の消滅は WARN + no-op (何も上書きせず、落ちない)
        fs::remove(renamed, ec);
        fs::remove(renamed + L".meta", ec);
        undo.Undo(scene, sel); // clone.png はもう居ない
        check(!fs::exists(dup, ec) && !fs::exists(renamed, ec),
              "undo with a missing target is a safe no-op");

        // Create の Undo/Redo (undo = ごみ箱へ / redo = 内容の書き戻し)
        const std::wstring made = CreateActorAsset(ctx, r2.wstring(), "UndoActor");
        std::string bytes0;
        {
            std::ifstream f{ fs::path(made), std::ios::binary };
            bytes0.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        }
        RecordAssetCreated(undo, made);
        undo.Undo(scene, sel);
        check(!fs::exists(made, ec), "undo create recycles the created asset");
        undo.Redo(scene, sel);
        std::string bytes1;
        {
            std::ifstream f{ fs::path(made), std::ios::binary };
            bytes1.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        }
        check(fs::exists(made, ec) && bytes0 == bytes1 && !bytes0.empty(),
              "redo create restores the exact original content");

        // Delete: 本体 + .meta がごみ箱へ / フォルダは配下ごと / 不在は静かに失敗
        check(DeleteAssetToRecycleBin(ctx, hero.wstring()) && !fs::exists(hero, ec)
                  && !fs::exists(hero.wstring() + L".meta", ec),
              "delete moves the asset and its .meta to the recycle bin");
        const fs::path delDir = r2 / L"deldir";
        fs::create_directories(delDir, ec);
        WriteDummy(delDir / L"a.png");
        AssetDatabase::EnsureMeta((delDir / L"a.png").wstring());
        check(DeleteAssetToRecycleBin(ctx, delDir.wstring()) && !fs::exists(delDir, ec),
              "delete recycles a folder recursively");
        check(!DeleteAssetToRecycleBin(ctx, (r2 / L"nope.png").wstring()),
              "delete of a missing path fails gracefully");

        fs::remove_all(r2, ec);
    }

    // ---- マテリアルプレビュー (M53) ----
    // 描画そのものは D3D 依存でヘッドレスに回せないので、絵を決める **入力** 側だけ見る:
    // どのパスがプレビュー対象になるか、と「保存する JSON → Material」の変換
    {
        check(AssetPreviewCache::IsMaterialPath(L"C:\\a\\hero.mat.json")
                  && AssetPreviewCache::IsMaterialPath(L"C:\\a\\HERO.MAT.JSON")
                  && !AssetPreviewCache::IsMaterialPath(L"C:\\a\\hero.prefab.json")
                  && !AssetPreviewCache::IsMaterialPath(L"C:\\a\\mat.json"),
              "preview: .mat.json is detected case-insensitively (and only as a suffix)");
        check(AssetPreviewCache::IsPreviewable(L"C:\\a\\hero.mat.json")
                  && AssetPreviewCache::IsPreviewable(L"C:\\a\\hero.glb")
                  && AssetPreviewCache::IsPreviewable(L"C:\\a\\hero.actor.json")
                  && !AssetPreviewCache::IsPreviewable(L"C:\\a\\hero.png")
                  && !AssetPreviewCache::IsPreviewable(L"C:\\a\\hero.scene.json"),
              "preview: materials joined the previewable set without dragging others in");

        // ヘッドレスなので TextureLibrary::Init は呼ばない = GPU 生成は全て空振りする。
        // 見たいのは数値フィールドの写りと、テクスチャ無し (=White) 経路が落ちないこと
        RenderResources res;
        Material m;
        const char* json = R"({"engine":"MyEngine","material":1,"name":"t",
            "shader":"forward_lit","baseColor":[0.25,0.5,0.75,1.0],"metallic":0.5,
            "roughness":0.125,"emissive":2.5,"reflectionClass":1,"texture":"","normalMap":"",
            "transparent":true})";
        check(MaterialLibrary::MaterialFromJsonText(json, res.textures, L"", m)
                  && m.baseColor.x == 0.25f && m.baseColor.y == 0.5f && m.baseColor.z == 0.75f
                  && m.metallic == 0.5f && m.roughness == 0.125f && m.emissiveIntensity == 2.5f
                  && m.reflectionClass == 1 && m.transparent == 1,
              "preview: MaterialFromJsonText maps every editable field");
        Material def;
        check(MaterialLibrary::MaterialFromJsonText("{}", res.textures, L"", def)
                  && def.metallic == 0.0f && def.roughness == 0.5f
                  && def.emissiveIntensity == 0.0f && def.transparent == 0
                  && def.reflectionClass == kRtReflClassDefault,
              "preview: missing keys fall back to the same defaults as LoadFromFile");
        // M67: 反射クラスは**クランプせず**中立 (4) へ落とす。-1 が 0 (Hero) に丸まると
        // 打ち間違いが「最も重いクラス」に化けて静かにコストだけ増える。
        // 数値でない型 (文字列 / 真偽 / null / 配列) と小数部を持つ値も 4 —
        // value() に食わせると type_error が ParseMaterialJson の外まで飛んで
        // マテリアル 1 枚で起動ごと落ちるので、受理規則の側で型を見て弾いている。
        // ★M67h: 「非整数」は **JSON の型ではなく値**で判定する = `3.0` は 3 として受ける。
        //   型で弾くと jq / Python / 手編集が書いた `3.0` を黙って 4 に落とす
        //   (静かなデータ損失。review-1 minor 5)。
        //   受理規則は ReflectionClassJson.h の 1 本で、Inspector の LoadMaterialEdit も
        //   同じ関数を呼ぶ — あちらは private でヘッドレスから叩けないので、
        //   **この検査が Inspector 側の唯一の機械的な担保**になる (spec §4.1)
        {
            Material oor;
            const char* neg = R"({"reflectionClass":-1})";
            const char* big = R"({"reflectionClass":9})";
            const char* str = R"({"reflectionClass":"Hero"})";
            const char* flt = R"({"reflectionClass":1.5})";
            const char* boolean = R"({"reflectionClass":true})";
            const char* null = R"({"reflectionClass":null})";
            const char* arr = R"({"reflectionClass":[3]})";
            const char* obj = R"({"reflectionClass":{}})";
            const char* huge = R"({"reflectionClass":3.0e10})";
            bool allDefault = true;
            for (const char* t : { neg, big, str, flt, boolean, null, arr, obj, huge }) {
                oor = Material{};
                allDefault = allDefault && MaterialLibrary::MaterialFromJsonText(
                                               t, res.textures, L"", oor)
                             && oor.reflectionClass == kRtReflClassDefault;
            }
            check(allDefault,
                  "material: out-of-range / fractional / non-numeric reflectionClass falls back "
                  "to 4 (no clamping, no throw)");
            Material edge;
            check(MaterialLibrary::MaterialFromJsonText(R"({"reflectionClass":0})", res.textures,
                                                        L"", edge)
                      && edge.reflectionClass == kRtReflClassHero
                      && MaterialLibrary::MaterialFromJsonText(
                             R"({"reflectionClass":4})", res.textures, L"", edge)
                      && edge.reflectionClass == kRtReflClassDefault,
                  "material: reflectionClass accepts both ends of the valid range (0 and 4)");
            // M67h: 整数値を float で書いたもの。`3.0` / `4.0` / `-0.0` はすべて整数値なので
            // 受ける (0 は Hero = 最も重いクラスなので、`-0.0` が中立へ落ちない側に
            // 転ぶことも固定しておく)
            Material fp;
            check(MaterialLibrary::MaterialFromJsonText(R"({"reflectionClass":3.0})",
                                                        res.textures, L"", fp)
                      && fp.reflectionClass == kRtReflClassProp
                      && MaterialLibrary::MaterialFromJsonText(R"({"reflectionClass":4.0})",
                                                               res.textures, L"", fp)
                      && fp.reflectionClass == kRtReflClassDefault
                      && MaterialLibrary::MaterialFromJsonText(R"({"reflectionClass":-0.0})",
                                                               res.textures, L"", fp)
                      && fp.reflectionClass == kRtReflClassHero
                      && MaterialLibrary::MaterialFromJsonText(R"({"reflectionClass":-0})",
                                                               res.textures, L"", fp)
                      && fp.reflectionClass == kRtReflClassHero,
                  "material: reflectionClass judges 'non-integer' by value, so 3.0 reads as 3");
        }
        // シェーディングモデル: 欠損 = defaultLit (既存 .mat.json は挙動不変)、名前は全種類が往復し、
        // 未知の名前・番号・他の型は例外を投げず defaultLit。Forward 専用の境界も固定する
        // (Inspector の保存は kShadingModelJsonNames を書き、読みは同じ ParseShadingModelJson)
        {
            Material sm;
            check(MaterialLibrary::MaterialFromJsonText("{}", res.textures, L"", sm)
                      && sm.shadingModel == static_cast<int32_t>(ShadingModel::DefaultLit),
                  "material: missing shadingModel is defaultLit");
            bool allNames = true;
            for (int32_t i = 0; i < kShadingModelCount; ++i) {
                const std::string text = std::string(R"({"shadingModel":")") + kShadingModelJsonNames[i] + "\"}";
                sm = Material{};
                allNames = allNames && MaterialLibrary::MaterialFromJsonText(text, res.textures, L"", sm)
                           && sm.shadingModel == i;
            }
            check(allNames, "material: every shadingModel name maps to its index");
            bool allBad = true;
            for (const char* t : { R"({"shadingModel":"Subsurface"})", R"({"shadingModel":1})",
                                   R"({"shadingModel":null})", R"({"shadingModel":["cloth"]})" }) {
                sm = Material{};
                allBad = allBad && MaterialLibrary::MaterialFromJsonText(t, res.textures, L"", sm)
                         && sm.shadingModel == static_cast<int32_t>(ShadingModel::DefaultLit);
            }
            check(allBad, "material: unknown / numeric / non-string shadingModel falls back to defaultLit");
            check(!IsForwardOnlyShadingModel(static_cast<int32_t>(ShadingModel::Unlit))
                      && IsForwardOnlyShadingModel(static_cast<int32_t>(ShadingModel::Cloth))
                      && !IsForwardOnlyShadingModel(kShadingModelCount),
                  "material: forward-only boundary is Cloth (deferred models stay in the G-Buffer)");
        }
        // M67: Create > Material の雛形にキーが載っていること。欠損でも 4 になるので
        // 「書き忘れても動く」= 静かに抜けやすい。雛形 → パースの往復で機械固定する
        {
            // ★root は直前の削除テストで丸ごとゴミ箱送りにされていることがあるので、
            //   この検査専用のディレクトリを作り直してから書く
            const fs::path matDir = root / L"m67_mat";
            fs::create_directories(matDir, ec);
            const std::wstring made = CreateMaterialAsset(ctx, matDir.wstring(), "M67 Class");
            std::ifstream in(fs::path(made), std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(in)),
                                   std::istreambuf_iterator<char>());
            Material tpl;
            check(!made.empty() && text.find("\"reflectionClass\"") != std::string::npos
                      && MaterialLibrary::MaterialFromJsonText(text, res.textures, L"", tpl)
                      && tpl.reflectionClass == kRtReflClassDefault,
                  "material: Create > Material writes reflectionClass and it reads back as 4");
        }
        Material broken = m;
        check(!MaterialLibrary::MaterialFromJsonText("{ not json", res.textures, L"", broken)
                  && !MaterialLibrary::MaterialFromJsonText("[1,2]", res.textures, L"", broken),
              "preview: malformed / non-object json is rejected (caller keeps the last good one)");

        // 匿名登録はプレビュー専用 — 参照ピッカー (Enumerate) に漏れてはいけない
        const size_t before = res.materials.Enumerate().size();
        const AssetID anon = res.materials.RegisterAnonymous(0x9E3779B97F4A7C15ull, m);
        check(!anon.IsNull() && res.materials.Get(anon) != nullptr
                  && res.materials.Enumerate().size() == before,
              "preview: RegisterAnonymous is resolvable by Get but stays out of Enumerate");
    }

    // ---- (M66h) build_scripts.log の error 行を Console へ流す分解 ----
    // ★ビルドは窓なしで走るので、コンパイルエラーを読める場所は Console だけ。
    //   file/line を拾い損ねるとダブルクリックジャンプが死ぬ
    {
        const std::string log =
            "=== building C++ scripts (Debug) ===\r\n"
            "  Rotator.cpp\r\n"
            "C:\\proj\\src\\GameLogic\\Scripts\\Rotator.cpp(42,17): error C2065: 'foo': "
            "undeclared identifier [C:\\proj\\cache\\GameLogic.vcxproj]\r\n"
            "C:\\proj\\src\\GameLogic\\Scripts\\Rotator.cpp(7): warning C4100: unreferenced\r\n"
            "  C:\\proj\\src\\GameLogic\\Scripts\\Rotator.cpp(42,17): error C2065: 'foo': "
            "undeclared identifier [C:\\proj\\cache\\GameLogic.vcxproj]\r\n"
            "LINK : fatal error LNK1104: cannot open file 'GameLogic.dll'\r\n"
            "[scripts] BUILD FAILED -- fix errors above\r\n";
        const std::vector<BuildErrorLine> errs = ParseBuildErrorLines(log);
        check(errs.size() == 2, "build log: only the error lines are picked (warnings and "
                                "progress lines are not), duplicates collapse");
        check(!errs.empty() && errs[0].line == 42
                  && errs[0].file == "C:\\proj\\src\\GameLogic\\Scripts\\Rotator.cpp",
              "build log: 'path(line,col): error Cxxxx' yields the source path and line");
        check(errs.size() > 1 && errs[1].line == 0 && errs[1].file.empty()
                  && errs[1].text.find("LNK1104") != std::string::npos,
              "build log: a linker error without a line still reaches the console");
        check(!errs.empty() && errs[0].text.front() == 'C',
              "build log: the MSBuild indent is trimmed (the path must start the message)");
        // 行番号の無い括弧形を file と見なさない (ジャンプ先が存在しない行になる)
        const std::vector<BuildErrorLine> odd =
            ParseBuildErrorLines("MSBuild(x): error MSB1009: project file does not exist\n");
        check(odd.size() == 1 && odd[0].line == 0 && odd[0].file.empty(),
              "build log: a non-numeric parenthesis is not mistaken for a line number");
        check(ParseBuildErrorLines("").empty() && ParseBuildErrorLines("all good\n").empty(),
              "build log: a successful log produces nothing");
    }

    // ---- (2026-09-18) 起動時にスクリプトを自動で焼き直す条件 ----
    // ★裸起動で撃たないことがいちばん大事 — replay / shot / CI は全部裸起動で、
    //   検証の最中に MSBuild が走って DLL が入れ替わると再現性そのものが消える
    {
        check(ShouldAutoRebuildScripts(true, false, false, 3),
              "auto rebuild: fires when a project's GameLogic.dll failed to load");
        check(!ShouldAutoRebuildScripts(false, false, false, 3),
              "auto rebuild: never fires on a bare launch (replay / shot / CI)");
        check(!ShouldAutoRebuildScripts(true, true, false, 3),
              "auto rebuild: never fires during --package (the pipeline builds scripts itself)");
        check(!ShouldAutoRebuildScripts(true, false, true, 3),
              "auto rebuild: stays quiet when the dll loaded (staleness is never guessed)");
        check(!ShouldAutoRebuildScripts(true, false, false, 0),
              "auto rebuild: stays quiet for a project with no C++ scripts");

        // 本数の数え方は PrepareProjectScriptsBat と同じ (直下の .cpp のみ)
        const fs::path proj = root / L"autobuild_proj";
        const fs::path scripts = proj / L"src" / L"GameLogic" / L"Scripts";
        fs::create_directories(scripts / L"sub", ec);
        WriteDummy(scripts / L"Rotator.cpp");
        WriteDummy(scripts / L"Player.cpp");
        WriteDummy(scripts / L"SkCommon.h");           // ヘッダは数えない
        WriteDummy(scripts / L"sub" / L"Nested.cpp");  // 再帰しない (vcxproj にも載らない)
        check(CountProjectScriptSources(proj.wstring()) == 2,
              "auto rebuild: counts only *.cpp directly under src\\GameLogic\\Scripts");
        check(CountProjectScriptSources((root / L"no_such_project").wstring()) == 0
                  && CountProjectScriptSources(L"") == 0,
              "auto rebuild: a project without a Scripts folder counts zero (no build fires)");
    }

    // ---- (2026-11-02) スクリプト編集用ソリューション (WriteScriptSolution) ----
    // ★「開くたびに生成し直す」設計なので、中身が同じなら mtime を動かさないことが要。
    //   動かすと開くたびに VS がプロジェクトを再読み込みし、MSBuild も再コンパイルする
    {
        const fs::path proj = root / L"ide_proj";
        const fs::path scripts = proj / L"src" / L"GameLogic" / L"Scripts";
        fs::create_directories(scripts / L"sub", ec);
        fs::create_directories(proj / L"assets" / L"scripts", ec);
        WriteDummy(scripts / L"Rotator.cpp");
        WriteDummy(scripts / L"SkCommon.h");
        WriteDummy(scripts / L"sub" / L"Nested.cpp");
        const std::wstring savedProject = ctx.projectRoot;
        const std::wstring savedAssets = ctx.assetsRoot;
        ctx.projectRoot = proj.wstring();
        ctx.assetsRoot = (proj / L"assets").wstring();

        auto readAll = [](const fs::path& p) {
            std::ifstream f(p, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        };
        const fs::path cache = proj / L"cache";
        const fs::path slnx = cache / L"ide_proj.slnx";
        const fs::path vcxproj = cache / L"GameLogic.vcxproj";
        const fs::path csproj = cache / L"Scripts" / L"Scripts.csproj";

        const std::wstring sln = WriteScriptSolution(ctx);
        check(fs::path(sln) == slnx && fs::exists(vcxproj, ec) && fs::exists(csproj, ec),
              "ide solution: <project>\\cache\\<folder>.slnx + GameLogic.vcxproj + Scripts\\Scripts.csproj");
        const std::string slnText = readAll(slnx);
        check(slnText.find("Path=\"GameLogic.vcxproj\"") != std::string::npos
                  && slnText.find("Path=\"Scripts/Scripts.csproj\"") != std::string::npos
                  && slnText.find(':') == std::string::npos,
              "ide solution: the slnx only holds paths relative to itself (no drive letters)");
        const std::string vcxText = readAll(vcxproj);
        check(vcxText.find("Rotator.cpp\" />") != std::string::npos
                  && vcxText.find("<ClInclude Include=\"" + WideToUtf8((scripts / L"SkCommon.h").wstring()))
                         != std::string::npos
                  && vcxText.find("Nested.cpp") == std::string::npos,
              "ide solution: vcxproj lists Scripts\\*.cpp to compile and *.h for the IDE, not subfolders");
        const std::string csText = readAll(csproj);
        check(csText.find("\\scripts\\**\\*.cs\" />") != std::string::npos
                  && csText.find("MyeScripting.dll</HintPath>") != std::string::npos,
              "ide solution: csproj globs assets\\scripts\\**\\*.cs and references MyeScripting.dll");

        const auto stamp = [&]() {
            return std::vector<fs::file_time_type>{ fs::last_write_time(slnx, ec), fs::last_write_time(vcxproj, ec),
                                                    fs::last_write_time(csproj, ec),
                                                    fs::last_write_time(cache / L"GameLogicMain.cpp", ec) };
        };
        const auto before = stamp();
        std::this_thread::sleep_for(std::chrono::milliseconds(20)); // mtime の解像度を跨ぐ
        WriteScriptSolution(ctx);
        check(stamp() == before, "ide solution: regenerating unchanged content touches no file");

        // スクリプトを足したら vcxproj に載る (VS 側は再読み込みで拾う)
        WriteDummy(scripts / L"Player.cpp");
        WriteScriptSolution(ctx);
        check(readAll(vcxproj).find("Player.cpp\" />") != std::string::npos,
              "ide solution: a newly added script lands in the vcxproj on the next open");

        ctx.projectRoot = savedProject;
        ctx.assetsRoot = savedAssets;
    }

    // ---- 外部エディタ設定の移行 (旧既定値 code -g → {vs}) ----
    {
        const fs::path dir = root / L"settings";
        fs::create_directories(dir, ec);
        auto loadCmd = [&](const char* stored) {
            std::ofstream f(dir / L"editor_settings.json", std::ios::binary);
            f << nlohmann::json{ { "externalEditorCmd", stored } }.dump();
            f.close();
            EditorSettings s;
            s.Load(dir.wstring());
            return s.externalEditorCmd;
        };
        check(loadCmd(kLegacyExternalEditorCmd) == kExternalEditorVisualStudio,
              "editor settings: the old VS Code default migrates to {vs}");
        check(loadCmd("code -r {file}") == "code -r {file}",
              "editor settings: a hand-edited command is kept as is");
    }

    // ---- Content Browser のタイルラベル (AssetTileLabel)。種類の判定は AssetDatabase::ClassifyPath 1 本 ----
    // 大文字を含むサフィックスも ClassifyPath に合わせて小文字と同じラベルになる
    {
        struct TileLabelCase {
            const wchar_t* path;
            const char* label;
        };
        const TileLabelCase kTileLabels[] = {
            { L"assets/tex/rock.png", "img" },
            { L"assets/tex/Rock.PNG", "img" },
            { L"assets/tex/sky.dds", "img" },
            { L"assets/tex/old.bmp", "file" }, // Texture だがサムネイルを読まない拡張子
            { L"assets/x.component.schema.json", "schema" },
            { L"assets/orc.actor.json", "actor" },
            { L"assets/crate.prefab.json", "prefab" },
            { L"assets/walk.anim.json", "anim" },
            { L"assets/ice.physmat.json", "physmat" },
            { L"assets/walk.spriteanim.json", "spriteanim" },
            { L"assets/wall.shape2d.json", "shape2d" },
            { L"assets/hill.spriteshape.json", "spriteshape" },
            { L"assets/ground.tilepalette.json", "tilepalette" },
            { L"assets/level.tilemap.json", "tilemap" },
            { L"assets/guard.bt.json", "bt" },
            { L"assets/guard.bb.json", "bb" },
            { L"assets/hit.feel.json", "feel" }, // M94d
            { L"assets/red.mat.json", "mat" },
            { L"assets/hit.sound.json", "sound" },
            { L"assets/main.mixer.json", "mixer" },
            { L"assets/level.scene.json", "json" },
            { L"assets/hero.controller.json", "json" },
            { L"assets/hill.terrain.json", "json" },
            { L"assets/data.json", "json" },
            { L"assets/mesh.glb", "model" },
            { L"assets/mesh.gltf", "model" },
            { L"assets/mesh.fbx", "model" },
            { L"assets/Mesh.FBX", "model" },
            { L"assets/mesh.obj", "file" },
            { L"assets/hit.wav", "audio" },
            { L"assets/amb.ogg", "audio" },
            { L"assets/lit.hlsl", "shader" },
            { L"assets/common.hlsli", "shader" },
            { L"assets/Foo.cs", "file" },
            { L"assets/readme.txt", "file" },
            { L"assets/Orc.Actor.json", "actor" },
            { L"assets/Walk.ANIM.json", "anim" },
            { L"assets/Red.MAT.JSON", "mat" },
        };
        for (const TileLabelCase& c : kTileLabels) {
            const char* got = AssetTileLabel(c.path);
            const std::string what =
                "tile label " + WideToUtf8(c.path) + " -> " + c.label + " (got " + got + ")";
            check(std::strcmp(got, c.label) == 0, what.c_str());
        }
    }

    // ---- CreateTerrainAsset: 平坦テンプレ + 連番 + 列挙 ----
    {
        const fs::path tdir = root / L"terrain_create";
        fs::create_directories(tdir, ec);
        const std::wstring first = CreateTerrainAsset(ctx, tdir.wstring(), "Flat");
        check(!first.empty(), "CreateTerrainAsset writes a .terrain.json");
        TerrainAsset::TerrainData cooked;
        check(TerrainAsset::Load(first, cooked) && cooked.Valid(), "CreateTerrainAsset output loads");
        const std::wstring second = CreateTerrainAsset(ctx, tdir.wstring(), "Flat");
        check(!second.empty() && second != first,
              "CreateTerrainAsset assigns a unique path when the name collides");
        const std::vector<DiskAssetCandidate> terrains =
            CollectDiskAssetCandidates(tdir.wstring(), AssetType::Terrain);
        check(terrains.size() >= 2, "CreateTerrainAsset results appear in terrain disk candidates");
    }

    // ---- ピッカーのディスク候補 (再レビュー #4): 列挙は読むだけで .meta を作らない ----
    // Inspector のテクスチャ / fxstack 欄は毎フレーム assets を走査し、候補ごとに EnsureMeta で .meta を
    // 書き出していた。列挙を副作用の無い関数に切り出し、GUID は選んだときだけ確定する
    {
        const fs::path pick = root / L"pick";
        fs::create_directories(pick / L"sub", ec);
        WriteDummy(pick / L"b.png");
        WriteDummy(pick / L"sub" / L"a.png");
        WriteDummy(pick / L"sub" / L"a.png.meta"); // 既存の .meta は候補に出ない
        WriteDummy(pick / L"note.txt");
        WriteDummy(pick / L"glow.fxstack.json");
        const std::vector<DiskAssetCandidate> texCands = CollectDiskAssetCandidates(pick.wstring(), AssetType::Texture);
        check(texCands.size() == 2, "disk candidates: only the two textures are listed (.meta / txt excluded)");
        check(texCands.size() == 2 && texCands[0].relUtf8 == "b.png" && texCands[1].relUtf8 == WideToUtf8((fs::path(L"sub") / L"a.png").wstring()),
              "disk candidates: sorted by relative path");
        check(!fs::exists(pick / L"b.png.meta", ec),
              "disk candidates: listing does not write a .meta for a texture without one");
        const std::vector<DiskAssetCandidate> fxCands = CollectDiskAssetCandidates(pick.wstring(), AssetType::FxStack);
        check(fxCands.size() == 1 && !fs::exists(pick / L"glow.fxstack.json.meta", ec),
              "disk candidates: fxstack is listed without writing a .meta");
    }

    if (failCount == 0) {
        MYE_LOG_INFO("==== AssetOps self test: ALL PASS ====");
        return true;
    }
    MYE_LOG_ERROR("==== AssetOps self test: %d FAILURE(S) ====", failCount);
    return false;
}

} // namespace mye
