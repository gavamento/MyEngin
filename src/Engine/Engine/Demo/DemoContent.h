#pragma once

#include <cstdint>
#include <string>

namespace mye {

struct EngineContext;
struct InputSnapshot; // M75f: UiDemoScriptInput

// 背景: docs/history/engine-core.md「DemoContent.cpp / DemoContent.h — ショーケースの存在理由と配置」
//
// ショーケース共通の規約:
// ★既定のデモシーン (BuildDemoScene) は golden.rep の入力そのもの。エンティティを足すと per-tick
//   ワールドハッシュが変わるので、新しい被写体は必ず別関数 (別シーン) にする。既存 golden も動かさない
// ★builtin メッシュ + 名前キーのマテリアル (+ 名前引きの .physmat) で組む = チェックアウト非依存
// ★Register*Content は、保存済みシーンをロードする経路でも AssetID が解決できるように、
//   シーンを組まない場合でも呼ぶ

// デモ用リソース (メッシュ / マテリアル / モデル) を登録する (Editor / Runtime 共用)
void RegisterDemoContent(EngineContext& ctx);

// デモの地面テクスチャ (assets\textures\test.png) が読める形で在るか。
// 配布物は元画像の代わりに同名の .dds を持つので、どちらかがあれば true
bool DemoGroundTextureExists(const std::wstring& assetsRoot);

// デモシーン (spinner / パーティクル / スクリプト) を構築する (シーンファイルが無い時のみ)。
// perfRate>0 でパーティクル放出数を上書き (性能計測モード)
void BuildDemoScene(EngineContext& ctx, float perfRate = 0.0f, int perfMax = 0);

// M46i: RT のショーケース (--rt-demo)。コーネル箱 + 天井の発光パネル + 鏡面 / 粗い金属球 + 遮蔽物。
// 平行光は置かない (唯一の光源が発光面 = 拡散 GI が無いと箱の中は光らない)
void BuildRtShowcaseScene(EngineContext& ctx);
void RegisterRtShowcaseContent(EngineContext& ctx);

// M48g: 部位 (ソケット) のボーン追従のシーン (--parts-demo)。CesiumMan + 手のジョイントに追従する部位 +
// 部位の子メッシュ + 落とす Rigidbody。PartFollowSystem が書く LocalTransform = 骨演算の唯一のハッシュ被覆
void BuildPartsShowcaseScene(EngineContext& ctx);
void RegisterPartsShowcaseContent(EngineContext& ctx);

// M51j: ゲームフロー統合デモ (--flow-demo、replay 3 ペア目)。タイトル ⇄ ゲームを LoadScene で循環する。
// 両シーンを assets\scenes\ へ書く (無いときだけ。生成物は gitignore、正本はコード)。
// ★遷移は assets 相対の LoadScene なので、ファイルが無いと詰む。呼んだ後の ctx.scene は空
void EnsureFlowShowcaseScenes(EngineContext& ctx);
void RegisterFlowShowcaseContent(EngineContext& ctx);

// M52g: ローカルマルチプレイ (入力レーン) のデモ (--local-demo、replay 4 ペア目)。kMaxPlayers 体の
// キューブが PlayerInputComponent でレーンに結び付き、LocalPlayerDemo (C++ スクリプト) がミラーを読んで動かす。
// `--local-players 2 --synth-input` で回し、レーン 2/3 のミラーが恒常ゼロであることまでハッシュに載せる
void BuildLocalPlayersScene(EngineContext& ctx);
void RegisterLocalPlayersContent(EngineContext& ctx);

// M52i: 2 人ネット対戦のデモ (--net-demo)。中央のリングに出入りすると得点 = キューブの大きさ。
// 動きは GetAxisForPlayer / GetActionForPlayer (決定論の内側) で読む。
// ★HUD が読む NetLocalPlayer / NetPingMs / NetRollbackCount は機種依存の値。UIElement (NoHash) にしか
//   書かない — sim 状態へ書くと 2 台のワールドハッシュが割れる。
// C++ スクリプトで書く (C# はネット対戦中は止まる)。--local-players 2 --synth-input でも回る
void BuildNetDuelScene(EngineContext& ctx);
void RegisterNetDuelContent(EngineContext& ctx);

// M54a: 描画ロードマップ (M54〜M58) のショーケース (--render-demo)。局所ライト / SSR / フォグ / velocity
// など「全機能が画に出る被写体」を揃えたシーン (被写体と機能の対応は history)。
// 平行光 1 本は CSM の被覆のため必ず残す
void BuildRenderShowcaseScene(EngineContext& ctx);
void RegisterRenderShowcaseContent(EngineContext& ctx);

// M59d: 物理 (空力・浮力・材料) のショーケース (--physics-demo、replay 5 ペア目)。
// ★物理マテリアルの AssetID を絶対パスから組まない (名前で引いた .physmat だけ)。
// 床は x = 4 で切ってあり、その先は水面 (waterPlaneY = 0)
void BuildPhysicsShowcaseScene(EngineContext& ctx);
void RegisterPhysicsShowcaseContent(EngineContext& ctx);

// M58c: 地形のショーケース (--terrain-demo、golden `demo_terrain_deferred`)。被写体は
// assets\terrain\demo.terrain.json + 俯瞰カメラ + 平行光 1 本 + 参照用の箱だけ (地形以外を増やさない)。
// lodDistance > 0 で LOD を有効化 (--terrain-lod)。既定 0 = 無効 (golden は LOD 無しの絵)。
// skirtDepth は TerrainComponent と同じ (0 = 自動 / < 0 = スカート無し)
void BuildTerrainShowcaseScene(EngineContext& ctx, float lodDistance = 0.0f,
                               float skirtDepth = 0.0f);
void RegisterTerrainShowcaseContent(EngineContext& ctx);

// M60i: 関節と機構 (M60) のショーケース (--joint-demo、replay 6 ペア目)。
// ★substeps = 16 (env の上限)。ラグドールが要求する (8 以下だと全体が眠らない)。
// 凸包 1 個とラグドールだけはモデル (.glb) 由来 (`.mcvx` クックを replay 被覆へ入れるため。
// parts と同じく cache\ へ置いて毎回組む)
void BuildJointShowcaseScene(EngineContext& ctx);
// 車輪メッシュ (軸が X 向きの多角柱) もここで手続き生成する。builtin の Cylinder は軸が Y で、
// 車輪エンティティは回せない (回すとサスのレイ方向まで回る)
void RegisterJointShowcaseContent(EngineContext& ctx);

// M57追補: 霧のショーケース (--fog-demo、golden 15 枚目)。霧と粒子と VFX が同居する唯一のシーン =
// GPU パーティクル描画経路と VfxRenderer (Sprite / Trail / TextMesh) の唯一のピクセル被覆。
// 同じ柱を 10/25/45/70m に並べ、フロクセルのグリッド端 (既定 64m) を画の中に入れてある。
// ★Trail は Rotator (GameLogic.dll) で親を回して初めてリボンになる。DLL が焼けていないと
//   golden が静かに変わる
void BuildFogShowcaseScene(EngineContext& ctx);
void RegisterFogShowcaseContent(EngineContext& ctx); // fdemo_ 接頭辞

// M63a: パーティクル表現ショーケース (--particle-demo、golden 16/17 枚目)。CPU / GPU バックエンドを
// 同じ被写体で突き合わせる唯一の golden。M63 の 5 機能は全部既定 off なので、ここが唯一の回帰検出。
// エミッタ 6 本は左から C1 / C2 / C3 / C4 / C4b / C5。C5 (深度衝突) だけは GPU 限定 (spec 7.5) =
// CPU と GPU の 2 枚は意図的に食い違う
void BuildParticleShowcaseScene(EngineContext& ctx);
// 材質 + 手続き生成テクスチャ 2 枚 (vdemo_ 接頭辞。pdemo_ は --physics-demo が使用済み)。
// 既定の procedural ソフト円は点対称で、回しても絵が変わらないのでテクスチャが要る
void RegisterParticleShowcaseContent(EngineContext& ctx);

// M65b: 音響ショーケース (--acoustic-demo、replay 7 ペア目)。L 字の廊下で 2 部屋を繋いだ間取り。
// 波スロット表がハッシュに載る唯一の場所。残光は光パス (M65e) とデバッグ線 (View > 音響) で見える。
// ★音源は WavePinger (GameLogic.dll) が叩く。DLL が焼けていないと波が 1 本も出ず、ハッシュ被覆が消える
void BuildAcousticShowcaseScene(EngineContext& ctx);

// 上のショーケースが参照するマテリアルの実体登録 (adem_ 接頭辞)
void RegisterAcousticShowcaseContent(EngineContext& ctx);

// M75c: ゲーム内 UI のショーケース (--ui-demo)。golden 25 枚目 (ui_widgets) の被写体。
// 材質を使わない (UI だけ) ので Register* は無い。Layout / ウィジェットの積み増しは関数の末尾へ足す
void BuildUiShowcaseScene(EngineContext& ctx);

// M111g: 文字のショーケース (--ui-text-demo)。golden `ui_text` の被写体。フォントアセット (assets\ui\fonts\ の
// テストフォント) と UITextStyle (共通組版 + SDF)、倍率 1〜12、折返し。replay には載せない (表示だけ)
void BuildUiTextShowcaseScene(EngineContext& ctx);

// M75f: 上のショーケースのウィジェットを押す決定論の入力台本 (--ui-demo-input、replay 8 ペア目の記録側)。
// tick だけの純関数。レーン 0 のゲーム面を 1920x1080 に固定し、マウスの位置・左ボタン・キー
// (UINav* / Submit) を置き換える (ライブのキーボードは捨てる)。
// ★座標は BuildUiShowcaseScene の配置と対。ウィジェットを動かしたらここも直す
//   (押す点が外れても replay は緑のまま = 被覆だけが黙って消える)
void UiDemoScriptInput(uint64_t tick, InputSnapshot& lane0);

// assets\ 以下の資産 (JSON 資産・音声・モデル) を各ライブラリへ登録する (Editor / Runtime 共用。エンティティは作らない)。
// 対象の拡張子は実装 (DemoContent.cpp の RegisterAssetLibraries) の分岐が正本 — ここには列挙しない
void RegisterAssetLibraries(EngineContext& ctx);

// M76f: Deep-Modal 衝突音のショーケース (--modal-demo)。木 / 金属 / ガラスの箱 3 個が
// 金属板と木の床 (左半分 = 木・右半分 = 金属) に落ちる。AcousticAudio を置かない
// (AudioSourceSystem::Update の acOn=false 経路を踏む)。golden / replay ペアは無い (出力レーンのみ)
void BuildModalShowcaseScene(EngineContext& ctx);
void RegisterModalShowcaseContent(EngineContext& ctx); // mdemo_ 接頭辞

// M80f/M80g: 破壊物のショーケース (--fracture-demo)。床 / 落下して転がる破壊物の箱
// (動的ルート) / 固定の壁 (kinematic ルート) を置き、tick 0 から重力なしで直進する
// 決定的な球を 2 発飛ばして両方を割る (FractureSystem、M80g)。
// ★資産はファイルを作らずビルド時にメモリ上で焼いて登録する (`fracture://demo_*`)。
//   Debug と Release が独立に焼いて replay が一致すること自体が、分割コアの
//   構成間一致を実行経路で証明する
void BuildFractureShowcaseScene(EngineContext& ctx);

// M82c: ナビメッシュのショーケース (--nav-demo)。段差・坂・台・登れない孤島・壁のある庭に NavMeshAgent を 6 体置く。
// ★ナビメッシュはファイルを作らずシーン構築時にメモリ上で焼いて登録する (`nav://demo`、NavMeshAsset::RegisterInMemory)。
//   GameLogic の NavDemoDriver が 300 tick で目的地を出発点へ切り替える (固定 tick で決まる)
void BuildNavShowcaseScene(EngineContext& ctx);

// M83: 知覚のショーケース (--perception-demo)。柱のある広場を侵入者が四角く歩き、見張り 3 体が
// 視覚・遮蔽・接触・聴覚 (ReportNoise)・ダメージ (ReportDamage) で気付いて振り向く。
// 侵入者と見張りの動きは GameLogic の PerceptionDemoIntruder / PerceptionDemoGuard (固定 tick で決まる)
void BuildPerceptionShowcaseScene(EngineContext& ctx);

// M85: ビヘイビアツリーのショーケース (--bt-demo)。壁のある広場を見張り 2 体が巡回し、プレイヤー役に気付いて追跡・捜索し、巡回へ戻る。
// 木は assets\ai\guard.bt.json。プレイヤー役の動きと段階のログは GameLogic の BtDemoDriver (固定 tick で決まる)。
// ★ナビメッシュは --nav-demo と同じくシーン構築時にメモリ上で焼いて登録する (`nav://bt-demo`)
void BuildBtShowcaseScene(EngineContext& ctx);

// M89b: 骨アニメのショーケース (--anim-demo)。tools\gen_anim_test_gltf.ps1 が作る anim_test.glb (Y-up) と
// anim_test_zup.glb (Z-up) を並べ、assets\anims\anim_test.controller.json が骨クリップを
// Idle -> Walk -> Run -> Attack -> Idle と hasExitTime で回す (入力もスクリプトも要らない = replay の anim ジョブ)。
// ★Walk / Run は Root が前進するクリップなので、ルートモーション (M89j) までは 1 周ごとに元の位置へ戻って見える
void BuildAnimShowcaseScene(EngineContext& ctx);

// M90a: 描画の計測用ベンチシーン (--render-bench-demo)。3660 個の不透明メッシュのグリッド、それを遮る壁、
// 遠景の大球、スキンのキャラ 7 体 (近景 / 遠景 / 壁の裏 / カメラの背後)、視錐台の外にあって影だけが
// 手前の床に落ちる Tower を固定カメラで見る。`--render-stats-dump` と組み合わせて draw / tri / カリング数を比べる。
// ★座標は添字の整数式だけ (乱数なし)。既存デモの生成関数・生成順には触れない
// scale (--render-bench-scale、1..32) > 1 のときは、グリッドの複製を (scale - 1) 枚、末尾へ足す
void BuildRenderBenchScene(EngineContext& ctx, int scale = 1);

// M90f: render_bench の変種 (--render-bench-unique-demo)。メッシュも材質もすべて別の 1500 個 (インスタンシングの
// run が全部 1 個 = GPU オクルージョンのフェーズ 2 が run ごとに状態設定を出し直す最悪の形) と、
// 画面で次第に小さくなるスキンのキャラ (URO の確認用)。既定の render_bench は変えない
void BuildRenderBenchUniqueScene(EngineContext& ctx);

// M99c: カリングの検証シーン (--culling-demo)。太陽なし。画面の左右の外に影付きの点光源とスポットを置き、
// それぞれの範囲に入る画面外のキャスター (静的メッシュ / スキン) と、範囲外のキャスターを置く。
// ★後続のカリングの検証は物を末尾へ足す (生成順を変えない)
void BuildCullingShowcaseScene(EngineContext& ctx);

// M91i: Compute.ForEach のデモ (--compute-demo)。C++ の State の群れ (CPU)、C++ の Fx の火花 (GPU 優先)、C# の State の群れ
// (C# の CPU 版) を並べる。State の群れの位置はリプレイの照合に入る。--compute-force-cpu で Fx も CPU に回せる (replay_verify の computeab)
void BuildComputeShowcaseScene(EngineContext& ctx);

// M94w: 横スクロール 2D のデモ (--2d-demo)。タイルマップ・スプライト列アニメの主人公・敵 (GridAgent2D + BT)・箱・ベルト・移動床・
// 丘・ロープ・視差背景・ピクセルパーフェクト + 追従カメラ。night (--2d-night) で Light2D の Global + スポット 2 灯と影を足す。
// stress (--2d-stress) は負荷計測用に Sprite2D 2000 枚と 100 x 50 x 3 層のタイルを画面へ詰める (見た目は golden に入れない)。
// 資産は assets\2d\ (tools\gen_2d_assets.py)。主人公の動きは GameLogic の ZTwoDHero (無い構成では動かない)
void BuildTwoDShowcaseScene(EngineContext& ctx, bool night, bool stress);
// M94i: 手触りのデモ (--feel-demo)。台本でヒットストップ / スロー / 揺れ / プリセットを鳴らすリグ (FeelDemo)、
// それを SpringFollow で追うカメラ、床で跳ねるたびに FeelTrigger でプリセットを鳴らすボール。replay_verify の feel ジョブの入力
void BuildFeelShowcaseScene(EngineContext& ctx);
// M96b: かき乱しフィールドのデモ (--field-demo、霧の広場)。平らな地面に 2D 層の場 (濃さ + 跡) を 1 個置き、DisturbanceSource 付きの
// 球 3 個を物理の初速で霧の中へ転がす。カメラは CameraPostFx の froxelOn (froxelDensity = 0 = 場の霧だけ)。replay_verify の field ジョブの入力。
// 3D の煙の柱 (Volume) を足してある。後のサブで足すもの (関数の末尾へ。CPU 粒子の乱数ストリームは生成順に依存する)
void BuildFieldShowcaseScene(EngineContext& ctx);
// 霧のノイズの見比べ (--fog-noise-demo)。地面の層 3 枚 (ノイズなし / 数値 / マップ) と、数値 + マップの Volume の煙 1 本 (場は合わせて 4 個まで)。
// マップは assets\textures\fog_noise.png (tools\gen_fog_noise.py が作る)
void BuildFogNoiseShowcaseScene(EngineContext& ctx);
// 霧の嵩 (--fog-kick-demo)。人が蹴ると霧に穴が開き、押し出された分が縁に盛り上がり、重力でゆっくり埋まる (濃さ + 嵩の 2D 層 1 枚)。
// 人は自動で歩いて蹴り、WASD / 左スティックで歩き、J / 左クリック / RB で蹴れる (ZZFogKickDriver。GameLogic.dll が無い構成では動かない)
void BuildFogKickShowcaseScene(EngineContext& ctx);
// M99f: 距離カリングの検証シーン (--culling-distance-demo)。太陽と床、画面内に並べた箱を距離 29 / 69 / 129 に置く。
// 物ごと (RenderCulling 40 m)・タグ 5・何も付けない物の 3 組。--culling-demo の物量は変えないため別シーンにしてある
// 末尾に画面サイズの検証用の小さい遠景の組 (SmallFar_Exempt = exemptFromSizeCulling / SmallFar_Plain)。後続の検証は物を末尾へ足す
void BuildCullingDistanceShowcaseScene(EngineContext& ctx);
// M99e: 2D の視錐台カリングの検証シーン (--culling-2d-demo)。正射影カメラの画面内外に、Sprite2D (画面端に掛かる回転・拡大つきを含む) /
// Sliced / Tiled / Line2D / SpriteShape2D / タイルマップ / Parallax2D / SpriteMask2D を置く。資産は --2d-demo と同じ (assets\2d\)。
// ★後続のカリングの検証は物を末尾へ足す
void BuildCulling2DShowcaseScene(EngineContext& ctx);

} // namespace mye
