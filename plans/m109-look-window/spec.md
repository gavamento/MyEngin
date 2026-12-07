# M109 ルック窓 — 仕様書

- slug: m109-look-window
- 状態: 確定 (2026-12-07。§7 の `[ユーザーに聞ける]` 6 件を司会がユーザーに確認。#1〜#3 は裁定どおり、#4 スキンは「M109 に含める」、#5 Scene ビューは「ルックを表示の切替を置く」、ポストの時計の変更は了承。§8 に反映の記録)
- 依頼原文: ルック窓

(依頼に至る会話の合意は台帳 `C:\HAL\MyEngin\plans\m109-look-window\harness.md`「依頼に至る会話で合意した内容」を前提とする。下の §2 で実コードと照合し、食い違いは結論を書き換えた)

## 1. 目的 (なぜ作るか)

作者が **シーンの見た目 (ポスト効果・表面の描き方) を、エンジンを再ビルドせず、元の設定を壊さずに、その場で試して比べて決められる** 状態にする。

今は見た目を変える手段が 3 か所に散っていて、試すたびに本物のデータを書き換えるしかない:
- 組み込みポスト = カメラの `CameraPostFxComponent` を Inspector で直接いじる (戻すには値を覚えておく)
- 自作ポスト = `*.fxstack.json` を Inspector で編集して**ファイルへ保存しないと絵に出ない** (`RenderSystem.cpp:2896-2944` は更新時刻で読み直す)
- 表面 = マテリアル 1 枚ずつの `.mat.json` を書き換える。「シーン全体をトゥーンにしたら?」は全マテリアルを書き換えないと見られない

達成したい状態:
- 1 つの窓 (ルック窓) に「組み込みポスト・ポスト・表面」が並び、チェックで付け外し、スライダーで数値を変えると **Game ビューに即座に出る (試し)**。本物のデータはまだ変わらない
- 気に入ったら **適用** (メモリ上の編集。Undo 1 回で戻る。未保存印が付く)、**保存** でシーンと一緒にディスクへ書く。気に入らなければ **戻す**
- **左右比較**: Game ビューを分割線で割り、左 = 適用中、右 = 試し中を同じカメラ・同じ時刻で並べる
- かけ先を選べる: **全体 / タグ / 描画グループ (1〜8)**。ポストも物単位 (グループ) にかけられる (UE の Custom Depth/Stencil 相当)
- すぐ使える **標準シェーダー集** (表面 9 本・ポスト 12 本) が同梱され、「複製して自作にする」で自分用に改造できる
- スキンメッシュ (キャラクター) にも表面の上書きが効く。あわせて、スキンメッシュに `*.surface` のマテリアルを個別に付けても描ける (M79 の「スキン + サーフェス未対応」を解く)
- Scene ビューにも「ルックを表示」の切替で同じルックを出せる (既定 OFF)
- 保存したルックは Runtime (ゲーム実行時) でも同じに出る。ルックを使わないシーンの絵・決定論・ABI は 1 ビットも変わらない

## 2. 疑った点と結論

| 疑い | 根拠 (コード / 事実) | ユーザーの判断 | 結論 |
|---|---|---|---|
| **ルックのデータをどこに保存するか** (司会の解釈「表面の上書きはシーン設定として保存」は成立するか) | シーン文書の最上位は `entities` 等だけで「シーン設定」の置き場が無い (`SceneSerializer.cpp:459-464`)。環境系 (Skybox / Fog) は**エンティティのコンポーネント**で「最初の 1 個」規約。コンポーネントは POD (`char bus[64]` 等) で可変長の一覧・Properties 辞書を持てない。一方 `*.fxstack.json` は既にカメラ (`CameraPostFxComponent::fxStack`、`Components.h:1056`) が参照する「カメラのポスト一式」のアセットで、enabled / priority / properties を持ち、Runtime も読む (`RenderSystem.cpp:2817-2944`) | 聞けず (planner 裁定) `[ユーザーに聞ける]` #3 | **組み込みポスト = カメラの `CameraPostFxComponent` (シーン)、ポストと表面の上書き = カメラが参照する `*.fxstack.json` を v2 に拡張して持つ** (Unity の Volume + Volume Profile アセットと同じ形)。表面の上書きはカメラに属する = そのカメラで見たときに効く。却下: (a) シーン最上位に `look` 節を新設 = Undo (fileId 単位、`UndoStack.h`) にも Runtime ローダにも新しい経路が要る (b) 新アセット `.look.json` = fxstack とほぼ同じ物が 2 種類並ぶ |
| **「適用 → 保存」の流れが fxstack (ファイル) で成立するか** | fxstack の Inspector は「保存」ボタンで即ファイルを書く (`InspectorWindowAssets.cpp:1384`)。描画はファイルを読む。メモリ上の文書を Undo で扱う前例は `UndoDocOp` (Feel は「ライブラリ上で直接編集し、ディスクへは Save でだけ書く」、`UndoStack.h` の UndoDocOp 注記) | ユーザー回答 (台帳): 適用 = メモリ上の編集 (Undo 可・未保存印)、保存 = 通常のシーン保存で書く | **fxstack をメモリ上の文書として持つ `FxStackLibrary` を新設し、描画はそこから読む**。適用 = カメラのエンティティ (CameraPostFx と fxStack 参照) の Undo 記録 **と** fxstack 文書の before/after を **1 つの Undo エントリ**にする (Undo 1 回で両方戻る。シーンの serial が進むので既存の未保存判定 `IsSceneDirty` がそのまま立つ)。保存 = 既存のシーン保存 (`EditorApp::SaveCurrentScene`) が未保存の fxstack 文書も書く。カメラに fxstack が無ければ適用時に「シーンと同じフォルダの `<シーン名>.fxstack.json`」を予約 (GUID は `AssetDatabase::GuidForPath(createIfMissing)` で先に取る) し、保存時に作る |
| **「選んだ物」に表面をかける手段** | 合意は「表面 = 全体 / タグ / 選んだ物」「ポストの物単位 = 描画専用グループ 1〜8」。選んだ物を個別に覚えるにはエンティティ参照の一覧が要り、fxstack (シーン外のアセット) からシーンの fileId を指すことになる (アセットがシーンに依存する逆向き参照) | 聞けず (planner 裁定) `[ユーザーに聞ける]` #2 | **「選んだ物」は描画グループで実現する**。表面もポストも範囲は「全体 / タグ / グループ N」に揃え、ルック窓に「選択中の物をグループ N に入れる / 外す」ボタンを置く。グループは物側 (シーン) に保存されるのでアセットがシーンを指さない。Unity の Rendering Layer Mask (Renderer ごとの描画専用ビット、GameObject の Layer とは別) と同じ考え方 |
| **グループを既存の汎用タグで代用できないか** | `TagComponent` は **hash 対象** (`Components.h:1794-1800`、スクリプトが分岐する sim 入力)。見た目のためにタグを付け外しするとシーンの WorldHash が変わり、既存リプレイが合わなくなる。描画からタグを**読む**だけなら無害 (RT のタグ規則が前例、`TagNames.h` の RtTagRules / `Tags.h` の EffectiveMask) | — | **タグは「読むだけ」の範囲指定として使い、付け外しはさせない**。見た目専用の割り当ては新コンポーネント `RenderGroupComponent` (TypeId 102、**kComponentNoHash**) に持つ。判定は自分と祖先の OR (タグの EffectiveMask と同じ規則 = 親に付ければ子のメッシュ全部に効く) |
| **表面の上書きをどう描くか (既存経路に乗るか)** | M79 のサーフェス経路はマテリアル ID をキーにした横テーブル (`GpuResources.h:428-475`、`GetOrBuildSurfaceState`) で、Forward・Deferred (光パス後のフォワード段)・CSM 影・速度まで通る。`MaterialLibrary::RegisterAnonymous(key, mat)` で名前なしマテリアルを登録できる。描画アイテムは `RenderItem::material` (AssetID) を持つ (`RenderTypes.h:66-97`) | — | **派生マテリアル方式**: (上書き, 元マテリアル) の組ごとに名前なしマテリアルを登録し、サーフェスの横テーブルに「上書きのシェーダ + Properties (元から引き継ぐ値を混ぜたもの)」を入れ、アイテム収集時に `item.material` を差し替える。以降のパスは無改造で動く。Unity URP の Render Objects の Override Mode = Shader (元マテリアルの同名プロパティを読む) と同じ意味 |
| `_BaseColor` / `_MainTex` の引き継ぎ規約 | 既存の `ToonFlat.surface.hlsl` / `GrassField.surface.hlsl` が `_BaseColor` (Color) / `_MainTex` (2D) の名前を使っている。`MyEnginePerObject` に `gBaseColor` (マテリアル baseColor のリニア値) が既にある (M79 spec §4.1) | — | 上書きのシェーダに同名の Properties があれば、元マテリアルの `baseColor` → `_BaseColor`、`texture` → `_MainTex`、`normalMap` → `_NormalMap` を入れる。上書きごとの「元の色・テクスチャを使う」(既定 ON) を OFF にすると上書き側の値を使う。色空間は Properties の Color と同じ扱いに揃える (二重変換しない。SelfTest で固定) |
| **M108a (シェーディングモデル) との関係** | M108a は `Material::pad0` を `shadingModel` に転用し、Deferred で Forward 専用モデルを光パス後に `forward_lit` で描く (`3da2755a`)。サーフェスのアイテムは GBuffer から外れ、別のフォワード段で作者の PS が最終色を出す (M79) | — | 派生マテリアルは元の `Material` POD を写す (shadingModel も写る) が、サーフェス経路は shadingModel を見ないので**上書き中はシェーディングモデルが効かない** (作者のシェーダが光の式を持つ)。両者の後段の順序は既存どおりで触らない。ルック窓は「上書き中の物は元のシェーディングモデルを使わない」と注記する |
| 上書きで失うもの (Deferred の画面空間効果・インスタンシング) | M79 の制限: Deferred のサーフェス画素は GBuffer に居ないので SSAO / SSR / デカール / RT 受光が掛からない。サーフェスのアイテムはインスタンス run から外れる | — | 初版は M79 の制限をそのまま引き継ぐ。Deferred で全体上書きを有効にしたときは「SSAO / SSR / デカールはこの物に掛かりません」と注記する |
| **スキンメッシュに表面の上書きをかけるか** | M79 は**スキン + サーフェス未対応** (`ForwardPath.cpp:656-658` が WARN して従来のスキン経路で描く)。生成エントリ (`MyEngineSurfaceEntries.hlsli`) は VS の前に static `gWorld = gMyeWorld` を代入して作者の `VSMain` を呼ぶ。既存のスキン描画は VS で線形ブレンドスキニング (`shadow_depth_skinned.hlsl`: ボーンパレット b3、`MYE_MAX_BONES 128`、行ベクトル規約 `pos * gBones[i]`)、入力は `MeshVertex` の `BLENDINDICES` / `BLENDWEIGHT`。既存スキンの速度は「前フレームも今のパレットで回す」(v1 制限、`deferred_gbuffer_skinned.hlsl:100`) | **ユーザー回答: M109 に含める** (planner 裁定「対象外」を覆す。別案 A) | **生成エントリにスキン版を足す (sub-10)**。作者の `VSIn` / `VSMain` は変えない: スキン版の VS エントリは `BLENDINDICES` / `BLENDWEIGHT` を別引数で受け、`skin = Σ w_i · bone_i` を作って **`gWorld = mul(skin, gMyeWorld)`** を代入してから作者の `VSMain` を呼ぶ (作者の `mul(pos, gWorld)` がそのままスキン後のワールド位置になる。法線も同じ行列で回る = 既存スキンと同じ近似)。速度の前フレームは既存スキンと同じく今のパレット × 前の World (同じ v1 制限)。影 (CSM) も同じ包み方。**これにより、スキンメッシュに `*.surface` のマテリアルを個別に付けても描けるようになる** (M79 の制限の解消。ルックの上書きはその上に乗るだけ)。却下: 作者に `VSIn` へボーンを書かせる = 既存の作者シェーダー全部と標準シェーダーにスキン専用の書き方を強いる。CPU スキニング = 既存のスキン経路と式が二重になり性能も落ちる |
| スキンのサーフェスで残る制限 | シャドウアトラス (局所ライトの影) は M79 でもサーフェスを変位なしの従来シェーダで描く | — | 局所ライトの影は従来のスキン深度 (`shadow_depth_skinned`) で描く (変位は反映しない。M79 と同じ扱い)。ラグドール等で姿勢の箱が無いスキンの扱いは既存どおり |
| 自作サーフェスの物 (草・水面) にも全体上書きを掛けるか | `GrassField.surface` / `WaterGerstner.surface` は頂点変位込みの専用シェーダ。全体トゥーンで上書きすると揺れ・波が消える | — | 既定は**元が自作サーフェスのマテリアルは除外** (上書きごとの「自作シェーダーの物にもかける」で含められる)。除外数を窓に出す |
| **比較をどこに、どう出すか** | Scene ビューはエディタカメラ (`CameraOverride`) で、ユーザーポスト / fxstack を**意図的に注入しない** (`ProjectFxStackPolicy.h` の `ShouldInjectProjectFxStack`)。シーンカメラのルックが出るのは Game ビュー (viewKey 3、`GameViewWindow.cpp:39`) と Runtime。ビュー別の履歴 (TAA・自動露出・モーションブラー・オクルージョン・RT・フロクセル) は viewKey 0..3 の固定 4 枠 (`RenderSystem.h:499-559`、`PostProcess.h:198`、`OcclusionCullPass.h:60` ほか) | 聞けず (planner 裁定) `[ユーザーに聞ける]` #1 | **Game ビューを分割線 (ドラッグ可) で左右に割る** (Unity HDRP Look Dev の Split-screen と同じ)。左 = 適用中、右 = 試し中。左の描画には **viewKey 1** を使う: エディタでは `renderSceneToBackbuffer = false` (`EditorMain.cpp:73`) で viewKey 1 (Runtime のバックバッファ) が空いているので、履歴の枠を増やさずに済む。左右の時刻 (`viewFrameIndex`) は Game ビュー側に揃える。却下: (a) viewKey を 5 枠に増やす = 7 か所以上の固定配列とループを触る横断変更で、既定の絵を壊す危険に見合わない (b) 履歴なし (viewKey 0) で描く = TAA・自動露出が片側だけ効かず比較が不公平、時刻も止まる (c) 2 枚並べ = 画が半分になり構図が比べにくい |
| **Scene ビューにルックを出すか (既存方針の変更)** | 既存方針: M78 spec §4.1 #5「エディタ Scene View (`CameraOverride`) ではプロジェクト Runner を走らせない。組込みポストのみ (エディタ視界は不変)」→ `ProjectFxStackPolicy.h` の `ShouldInjectProjectFxStack(cameraOverrideActive)` = `!cameraOverrideActive`、`EffectiveFxStack` も同じ。Scene ビューは viewKey 2 で履歴の枠を持つ。ピッキングは `PickingPass` が元のメッシュ形で別に描く | **ユーザー回答: 「ルックを表示」の切替を置く** (別案 B = 表面もポストも Scene ビューに出す) | **方針を「既定は従来どおり出さない。Scene ビューの切替 (ルックを表示) が ON のときだけ、ルック対象カメラのルック (試しがあれば試し) を Scene ビューにも出す」へ変える**。`ShouldInjectProjectFxStack` / `EffectiveFxStack` に「そのビューがルックを要求したか」(= `FrameTarget::look` が非 null) を足し、cameraOverride でも look があれば注入する。変える理由: 作者が編集しながら (ギズモで物を動かしながら) 最終の見た目を確かめたい。Unity の Scene ビューの Effects 切替 / UE のビューポートの Show > Post Processing と同じ位置付け (既定値は記憶による・未確認なので根拠にしない)。Lit 表示のときだけ効き、Unlit / Wireframe では出さない。モーションブラーは Scene ビューでは従来どおり 0 に固定 (cameraOverride 分岐)。**既定 OFF** の根拠: (1) M78 で決めた「エディタ視界は不変」を、既に fxstack を使っている既存プロジェクト (例 Water の浮世絵ポスト) で黙って変えない (2) レンズ歪み・ピクセル化・桑原のような全画面の変形は編集の邪魔で、歪みはクリック位置 (元形のピッキング) と見た目をずらす (3) 既存の Scene ビュー系 SelfTest / golden がビット一致のまま。切替の状態は EditorSettings に保存 (一度 ON にすれば次回も ON)。ルック窓からも同じ切替を押せる。この方針変更は ADR-043 に書く |
| Scene ビューでスクリプトの上書き (`CameraFxState`) をどう扱うか | `ResolvePost` は各ビューの描画後に「このフレームで見なかったパス」の上書きを消す (`RenderSystem.cpp:2989-2995`)。同じカメラを Scene ビュー・比較の左・試しで並行して描くと、試し (パスを消した文書) のビューが適用中のパスの上書きを消してしまう | — | **上書きを消してよいのは「適用中の文書を、ルックの重ね無し (look = null) で描くシーンカメラのビュー」だけ** (Game ビュー通常時・比較の左・Runtime)。Scene ビューのルック表示と試しのビューは上書きを読むだけで消さない (sub-04) |
| ポストに時間が無い | `ProjectPostCommon.hlsli` の `MyEnginePostFrame` は画面サイズ 4 語だけ。サーフェスの時計は `viewFrameIndex / 60` (`ForwardPath.cpp:367`、`DeferredPath.cpp:1541`) = 描画通番由来で、決定的撮影 (frame == tick) で再現し、編集中も進む | — | 台帳の案「固定 Tick 由来」は**採らない**: tick は Edit モードで進まず (M79 spec §2)、試している最中にフィルムグレインやスクロールが止まる。**ポストも `gTime = viewFrameIndex / 60` [秒]** (サーフェスと同じ時計、sim へは入らない)。同時に輪郭線用に `gNearZ` / `gFarZ` / `gOrtho` を足す (CB を 16 → 48 バイト、末尾追加なので既存の *.post.hlsl は無改造) |
| 物単位ポストのマスクをどう作るか | 深度は D24S8 (`RenderTexture.cpp:59-63`) でステンシルはあるが、主パス全系 (Forward / Deferred / instanced / skinned / terrain) にステンシル書き込みを足すのは侵襲的。UE は物単位の値を別バッファ (Custom Depth / Custom Stencil) に描き、ポスト側でシーン深度と比べる。TAA のジッタで主パスの深度は半画素揺れる。`PickingPass` (Renderer 層) は MeshRenderer だけを ID 描画する前例、スキンの深度描画は `shadow_depth_skinned.hlsl` が前例 | — | **UE の Custom Depth 方式**: グループ付きの物だけを専用マスク (グループ別の 8 チャネル) と専用深度へ非ジッタの VP で描き、合成時にシーン深度と許容幅つきで比べて隠れた部分を落とす。ユーザーポストは書き換えない: `ProjectEffectRunner` がグループ付きのパスを一時バッファへ描き、`lerp(入力, 効果, 広げたマスク)` で合成する。半透明は初版対象外。マスクは頂点変位を反映しない (メッシュの形) |
| 組み込みポストを物単位にできるか | 組み込みは `PostProcess::Resolve` の固定チェーン (TAA → DoF → Bloom → トーンマップ → FXAA、`PostProcess.h`) | 合意: 組み込みは並び順固定で ON/OFF とパラメータだけ | 組み込みは**全体のみ**。範囲指定はポスト (自作・標準) と表面だけ |
| 組み込みの ON/OFF をどう持つか | `CameraPostFxComponent` は bool を持つもの (`bloomOn` / `fxaaOn` / `taaOn` / `ssrOn` / `froxelOn` / `autoExposure`) と、強さ 0 が off のもの (`chromAberration` / `vignetteIntensity` / `godrayIntensity` / `lutIntensity` / `dofMaxRadius` / `motionBlurIntensity`) が混在。フィールドを足すと SimSnapshot の版上げ (v82 の前例) | — | **コンポーネントは変えない**。強さ 0 が off の効果は、off にするとき直前の値を窓のセッションに覚えて 0 を書き、on で戻す (覚えが無ければ窓の既定値: 色収差 0.005 / ビネット 0.4 / ゴッドレイ 0.5 / LUT 1.0 / DOF の最大ボケ 6 px / モーションブラー 0.5 / SSAO 1.0。コンポーネントの既定値は強さ 0 = off なので、それに戻すと ON にしても何も変わらない — sub-05 round 1 で判明)。カメラに CameraPostFx が無ければ、試し・適用はグローバル設定 (`renderSystem.postFxSettings`) から作った値で始める (付けた瞬間に絵が跳ばない) |
| 試し中の値を描画へどう渡すか | 前例: 手触りの画面パルスは「マージ後の実効値へ加算し、ユーザー設定は書き換えない」(`RenderSystem.cpp:2780-2785` の `ApplyFeelPostFxPulse`)。`FrameTarget` は末尾追加で育ててきた構造体 (`RenderSystem.h:67-79`) | — | `FrameTarget` に `const LookOverride* look` を末尾追加。非 null のビューは、カメラの CameraPostFx と fxstack 文書の代わりにそれを使う。null なら従来と完全同一 |
| 標準シェーダーをどこに置くか / 配布されるか | シェーダルートは [プロジェクト `assets\shaders`, エンジン `assets\shaders`] の優先順 (`ShaderManager.h` の Init 注記)。プロジェクトはエンジンのシェーダを名前で引ける。CI のパッケージ検査が `assets\shaders` を要求 (`.github/workflows/ci.yml:199`)。新規プロジェクトはエンジン assets から shaders を**除いて**写す (`ProjectTemplates.cpp:157`) = エンジン側を見に行く | — | **エンジンの `assets\shaders` 直下に `Std*.surface.hlsl` / `Std*.post.hlsl`** として置く (読み取り専用扱い = ルック窓は編集させず「複製して自作にする」だけ出す)。一覧は Editor 層の C++ 表 (`LookLibrary`) で持ち、表示名・説明は `LocalizationTable.inl` の StrId (AGENTS 4.3)。既存の `ToonFlat` / `MyTint` / `CrtScanline` 等の見本は触らない (他のシーンが参照しうる) |
| Properties の表示名の言語 | Properties DSL の表示名は HLSL 内の文字列で、既存はすべて英語。DSL に翻訳の仕組みは無い | — | 標準シェーダーの Properties 表示名は英語 (DSL の既存規約)。シェーダー自体の名前と説明は Tr() で日英。Properties の翻訳は後回し |
| 一覧の「自作」に何を出すか | `ShaderManager::ProjectShaderNames(".surface")` はプロジェクト索引だけを返す。エンジンのリポジトリ自体をプロジェクトとして開くと見本や標準も索引に入る | — | 自作 = プロジェクト索引の `*.surface` / `*.post` から**標準の表にあるものを除いた**もの。コンピュート (`*.cs`) は一覧に出さず、fxstack 内のコンピュートは保持だけする (窓に「コンピュート N 件 (Inspector で編集)」と表示) |
| スクリプトの fxstack 上書き (ABI v37) と衝突しないか | `CameraFxState` はカメラ × fxStack ID 単位でパス `id` ごとの上書きを持つ (`CameraFxState.h`、`RenderSystem.cpp:2948-2955`) | — | 試し・適用は fxstack 文書を変えるだけで、スクリプトの上書きはその上に従来どおり乗る。窓で追加したパスには一意な `id` (例 `StdPixelate#1`) を振る (スクリプトから名指しできるように) |
| Play 中に適用してよいか | Play 中のシーン編集は停止で捨てられる (`UndoStack` の session) | — | Play 中も**試しと比較はできる**。**適用・保存は押せない** (ツールチップで理由)。HDRP Look Dev は Play で閉じるが、ここでは試しを続けられる方が役に立つ |
| 試し中に適用中の設定が外から変わったら | Inspector の CameraPostFx 編集・Undo・シーン切替・カメラ切替で、試しの土台が変わりうる | — | 試しは「試し開始時の適用中のスナップショット + 全文コピー」で持ち、土台が変わったら窓に帯「適用中の設定が変わりました」+「試しを捨てて読み直す」を出す (自動の合成はしない)。試しに変更が無い間は試し = 適用中に毎フレーム追従する |
| Inspector の fxstack 編集と二重編集にならないか | Inspector は自前のコピー (`fxstackEdit_`) を読み書きし即ファイル保存 | — | Inspector の fxstack 編集は `FxStackLibrary` の文書を読む (未保存の適用があればそれが見える)。Inspector の保存はファイルを書き、その文書の未保存を消す (従来の即保存の挙動は変えない) |
| ルック窓を閉じたら試しはどうなるか | — | — | 未適用の変更があれば「適用 / 破棄 / キャンセル」を聞く。窓が閉じている間は試しを描画に出さない |
| 番号の現在地 | TypeId 最大 101 (`CameraOwnerComponent`、`Components.h:2718`)。`kSimSnapshotVersion` = 82 (`SimSnapshot.h:161`、v82 = RenderCulling NoHash でも上げた前例)。ADR 最新 042。check_rules 最終 規則 22。ABI `MYE_API_VERSION` 37 | — | **TypeId 102 = RenderGroup、SimSnapshot は v82 のまま (sub-02 の実測で確定。下の §4.2)、ADR-043**。ABI 変更なし (スクリプトからのグループ操作は後回し)。check_rules の新規則は作らない (既存の規則 9 / 15 / ローカライズ検査と SelfTest のリフレクション照合で足りる。規則 9 の照合表にサーフェス用の `MYE_MAX_BONES` を 1 行足す = sub-10)。スキン対応 (sub-10) でも TypeId・SimSnapshot・ABI は増えない (シェーダー側だけの変更)。※ M101 の CameraOwner (TypeId 101、NoHash) は SimSnapshot を上げていない — 本件の範囲外だが、sub-02 で版上げが本当に要るか (World 節のカラム生バイトが変わるか) を実測して記録する |

参考にした公式情報:
- Unity URP Render Objects (Override Mode: None / Material / Shader — Shader は元マテリアルのプロパティを保つ): https://docs.unity3d.com/Packages/com.unity.render-pipelines.universal@16.0/manual/renderer-features/renderer-feature-render-objects.html
- Unity HDRP Look Dev (Split-screen と分割ギズモ、Side by side): https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.5/manual/look-dev-reference
- Unity URP Rendering Layers (Renderer ごとの描画専用マスク、8 の倍数ごとにコスト): https://docs.unity3d.com/Manual/urp/features/rendering-layers-introduction.html
- UE Post Process Materials / Custom Depth Stencil (物単位マスク): https://dev.epicgames.com/documentation/en-us/unreal-engine/post-process-materials-in-unreal-engine
- Unity の Ctrl+S が変更済みアセットも書くか: 記憶による (未確認)。本仕様はこれに依存しない (保存の範囲は §4.2 で明示)

**押し切られた点**: なし。ユーザー回答 (2026-12-07、司会経由) で planner 裁定と違う結論になったのは 2 点で、どちらも反対意見の記録は不要 (planner が別案として出していたもの): スキンへの表面上書きは M109 に含める (planner 裁定は後回し。規模がサブ 1 本増える点は sub-10 として反映)、Scene ビューに「ルックを表示」の切替を置く (planner 裁定は出さない。既定 OFF で既存の挙動を守る)。台帳の合意から変えた 2 点 (ポストの時計を描画通番に / 「選んだ物」は描画グループ経由) はユーザーが了承

## 3. スコープ

### やる
- `*.fxstack.json` v2: 表面の上書きエントリ (`kind: "surface"`)、ポストのグループ指定 (`group` / `maskDilatePx`)。v1 はそのまま読める
- 表面の上書きの描画 (派生マテリアル、全体 / タグ / グループ、後勝ち、引き継ぎ、除外規則)
- `RenderGroupComponent` (TypeId 102、NoHash、グループ 1〜8 のビット、祖先 OR) と Inspector 欄
- ポストの物単位マスク (グループマスクパス + 合成、マスクの膨張 px)
- `FxStackLibrary` (メモリ上の fxstack 文書) と `LookOverride` (試しの描画入力)
- ルック窓 (一覧・付け外し・パラメータ・範囲・グループ割当・追加/削除/並べ替え・試し/適用/戻す/保存・未保存・Undo)
- Game ビューの左右比較 (分割線ドラッグ、ラベル、試し中バッジ)
- Scene ビューの「ルックを表示」切替 (既定 OFF、EditorSettings に保存) と `ProjectFxStackPolicy.h` の方針変更
- スキンメッシュのサーフェス (生成エントリのスキン版)。個別のマテリアル付けとルックの上書きの両方で効く
- ポスト共通 CB の拡張 (`gTime` / `gFrameIndex` / `gNearZ` / `gFarZ` / `gOrtho`)
- 標準シェーダー集: 表面 9 本・ポスト 12 本 (§4.3)、サムネイル、複製して自作にする
- SelfTest、ADR-043、engine_spec、docs

### やらない (明示)
- 描画の内部パス (GBuffer 等) の一覧・GPU 計測 (合意: 見た目を試す用途に限る)
- 組み込みポストの並べ替え・物単位化
- 試した組み合わせの名前付き保存・プリセット (合意: 後回し)
- Scene ビューでの左右比較 (比較は Game ビューだけ)
- スクリプト (GameLogic / C#) からのグループ操作・上書き操作 (ABI 変更なし)
- 既存見本シェーダー (`ToonFlat` / `MyTint` / `CrtScanline` / `SpriteFx` / `GrassField` / `WaterGerstner`) の変更

### 後回し
- スキンの速度を前フレームのボーンパレットで求めること (既存スキンと同じ v1 制限を引き継ぐ)
- シャドウアトラス (局所ライトの影) でのサーフェスの変位 (M79 と同じ)
- 半透明物の物単位ポスト、頂点変位を反映したマスク
- Deferred で上書きした物への SSAO / SSR / デカール / RT 受光
- Sprite2D・地形・水面・パーティクルへの上書き
- 描画グループの名前 (project_settings)、Properties 表示名の翻訳
- ポストシェーダーからマスクを直接読む予約テクスチャ

## 4. 仕様

### 4.1 振る舞い

#### 用語
- **適用中 (applied)**: 今のシーンのカメラの `CameraPostFxComponent` と、`FxStackLibrary` 上のその fxstack 文書。保存すればディスクに出る値
- **試し (trial)**: ルック窓だけが持つ、適用中の全文コピー。Game ビュー (と、ルックを表示が ON の Scene ビュー) は試しで描く
- **ルック対象カメラ**: Game ビューが描くカメラ (`RenderSystem` のカメラ選択と同じ規則。窓の上部に名前を出す)。カメラが無ければ窓は「カメラがありません」とだけ出す

#### 一覧 (ルック窓の左の列)
3 つの区分を次の順と形で並べる (review-1 #5 で実装 (M109f) に合わせて訂正。元は「3 つとも折りたたみ、組み込み → ポスト → 表面」):
1. **組み込みポスト** (折りたたみ見出し、既定で開く。15 行あるので畳めるようにする。並び順固定、全体のみ): 露出とトーンマップ / ブルーム / FXAA / 色収差 / 周辺減光 / 色調 (彩度・コントラスト・カラーフィルタ) / LUT / 自動露出 / 被写界深度 / モーションブラー / ゴッドレイ / SSAO / SSR / TAA / フロクセル。Deferred 専用のもの (SSAO・SSR・TAA) は Forward 中は灰色 + 「Deferred のみ」
2. **表面** (区切り見出し + 「+ 追加」。fxstack の `kind: surface`、並べ替え可 = 後勝ちの順): チェック・サムネイル・名前・範囲バッジ (`全体` / `タグ: 敵` / `G2`)・対象数 (例「42 個 (うちスキン 3、除外: 自作シェーダー 2)」)。対象数は Game ビュー (viewKey 3) の直近の描画から読む。Game ビューがそのフレーム (直近 2 フレーム以内) に描かれていなければ、0 と断定せず「— (Game ビューが非表示)」のように不明と出す (review-1 #3)
3. **ポスト** (区切り見出し + 「+ 追加」。fxstack の `kind: post`、並べ替え可): チェック・サムネイル・名前・範囲バッジ (`全体` / `G3`)・挿入点 (トーンマップ前/後)

各区分の「+ 追加」で**ライブラリ**を開く (タブ: 標準 / 自作。カード = サムネイル・名前・説明。「追加」と「複製して自作にする」)。行の右クリック: 削除 / 複製 / 適用中の値に戻す。

#### 詳細 (右の列)
選んだ行の: 名前・説明・シェーダ名 / 範囲 (全体・タグ・グループ。タグは project_settings のタグ名から選ぶ) / グループ番号 / マスクを広げる px (0〜8、ポストのグループ時) / 挿入点 (ポスト) / 「元の色・テクスチャを使う」「自作シェーダーの物にもかける」「半透明にする」(表面) / Properties (Inspector と同じウィジェット — `InspectorWindow::DrawPropertiesEditor` を共有ウィジェットへ切り出して両方から使う) / 「既定値に戻す」。エラー状態のシェーダは赤帯 (シェーダ名 + エラー先頭行)。

試しで適用中と違う行・値には左端に色の印 (Unity の上書き印と同じ考え方)。

#### グループ割当 (詳細の下)
「選択中: N 個」「グループ [1..8] に入れる / 外す」。これは**シーンの編集**で、試しではない (Undo 1 回、即未保存印)。押すと Hierarchy の選択全部の `RenderGroupComponent` を更新 (無ければ付ける、全ビット 0 になったら外す)。

#### 試し・適用・戻す・保存 (上部のツールバー)
| 操作 | 振る舞い |
|---|---|
| 窓で値を変える | 試しだけが変わる。Game ビューは次のフレームから試しで描く。Undo スタックに積まない |
| 適用 | 試し → 適用中。**Undo エントリ 1 個** (カメラのエンティティの before/after + fxstack 文書の before/after)。未保存印が立つ。カメラに CameraPostFx が無ければ付ける。fxstack が無く、試しにポスト/表面がある場合は `<シーン名>.fxstack.json` (シーンと同じフォルダ、衝突時は既存の一意名規則) を予約して参照を入れる |
| 戻す | 試しを捨てて適用中に戻す |
| 保存 | 既存のシーン保存と同じ (`SaveCurrentScene`)。シーンと、未保存の fxstack 文書 (新規なら作成) を書く。Ctrl+S / メニューの保存も同じく fxstack 文書を書く |
| Undo / Redo | 適用を戻す / やり直す (シーンと fxstack 文書の両方)。試しは Undo の対象外 |
| 比較 | Game ビューの左右分割を入切 (§4.3) |

- 未保存印: 既存のシーンの未保存表示に乗る (適用で serial が進むため)。加えて窓の題に「*」
- 試しに未適用の変更があるまま窓を閉じる (× ボタン・メニュー「ウィンドウ > ルック」のどちらでも。review-1 #4)・シーンを切り替える・エディタを閉じる → 「適用 / 破棄 / キャンセル」を聞く
- Play 中: 試しと比較は可。適用・保存は無効 (ツールチップ「Play 中の変更は停止で消えます」)
- 土台が外で変わった (§2) → 帯 + 「試しを捨てて読み直す」
- **ルック対象カメラが変わった・消えた** (優先度の入れ替え、カメラの削除、Play 中のスクリプトによる無効化など。review-1 #2):
  - 試しに変更が無い → 従来どおり新しいカメラに追従する (カメラが無ければ「カメラがありません」)
  - 試しに変更がある → 試しを**捨てない**。試しは元のカメラ (FileId) のものとして保持し、帯「ルック対象のカメラが変わりました (試しは «元のカメラ名» のもの)」(消えたときは「«元のカメラ名» が見つかりません」) と「試しを捨てて読み直す」を出す。この間は:
    - 試しを描画に渡さない (Game ビューは新しいカメラの適用中で描く。cameraOverride でないビューは `sourceCamera` を見ないので、渡すと元のカメラの試しが新しいカメラに乗ってしまう)
    - 適用は無効 (ツールチップ「試しは別のカメラのものです」)。窓での値の編集は続けられる
    - 元のカメラがまた対象に戻れば、帯は消えて試しが続く (土台が変わっていれば通常の土台変化の帯)
    - 「試しを捨てて読み直す」で今の対象カメラ (無ければカメラなし) に読み直す。閉じる・シーン切替・エディタ終了の確認は従来どおり「未適用の変更あり」として出す。確認の「適用」は灰色 + ツールチップで、破棄 / キャンセルだけ押せる (sub-11 で確定)
    - Play 中に切り離しになった場合も同じ (Play 中は元から適用できない)。停止でシーンが戻り、元のカメラが対象に戻れば切り離しは自動で解ける
  - カメラが変わる・消えることで、適用済みの新規 fxstack の予約 (`newDocs_`、名前を付けて保存の付け替え先) を消さない。予約はシーンに属するので、消すのはシーンの切替 (と保存・破棄) だけ
  - 公式の前例: Unity の Volume / Look Dev には「対象が変わったら編集中のものを保持する」専用の仕組みは無い (記憶による・未確認)。ここは spec §2 の「自動の合成はしない・帯で知らせる」の方針をカメラにも当てはめた

#### 表面の上書きの解決 (描画側)
アイテム収集時、ルックを描くビュー (シーンカメラのビュー = cameraOverride なし・viewKey ≠ 0、または `look` を渡された Scene ビュー) だけで行う:
1. fxstack (試しがあれば試し、無ければ適用中の文書) の `surface` エントリのうち enabled なものを並び順に見る
2. アイテムが **MeshRenderer 由来 (スキンメッシュを含む)** で、範囲に合えば候補 (全体 = 全部 / タグ = `Tags::EffectiveMask` に bit / グループ = 自分と祖先の RenderGroup の OR に bit)。**後の行が勝つ**
3. 除外: 元マテリアルが自作サーフェス (`includeCustomSurface` が false のとき)。スキンメッシュは sub-10 のスキン版エントリで描く (sub-10 が入るまでの間は除外し、窓に件数を出す)
4. 勝った上書きと元マテリアルの組で派生マテリアルを引く (無ければ作る): 元の `Material` を写し、シェーダを上書きのものに、Properties = 上書きの値 + 引き継ぎ (`inheritBase` が true のとき `_BaseColor` / `_MainTex` / `_NormalMap`)、`transparent` は元を引き継ぐか上書きの `forceTransparent`、`boundsPadding` / `doubleSided` は上書きの値
5. `item.material` を派生マテリアルに差し替える。以後の Forward / Deferred / CSM 影 / 速度は M79 の経路そのまま
- 派生マテリアルは (fxstack の識別, エントリの `id`, 元マテリアル ID) から作る決定的なキーで `RegisterAnonymous` に入れる。上書きの値か元マテリアルが変われば作り直す (横テーブルの revision)
- 上書きのシェーダが失敗 → M79 と同じくマゼンタ + Console ERROR 1 回 + 窓の行に赤帯

#### スキンメッシュのサーフェス (sub-10)
- 対象: `SkinnedMeshComponent` を持つ MeshRenderer で、マテリアル (元のもの、またはルックの派生) が `*.surface` のもの。**個別に `.mat.json` の `shader` を `*.surface` にしたスキンメッシュも描ける** (M79 の WARN と従来経路への逃げは無くなる)
- エンジンが生成するスキン版エントリ (色 / 速度 / 影) は、作者の `VSMain` を呼ぶ前に static `gWorld` へ `mul(skin, World)` を入れる。`skin = Σ_{i<4} weight_i · bone_i` (重みの合計が 1e-4 以下なら単位行列 = 既存スキンシェーダと同じ逃げ)。作者のシェーダーは変えなくてよい
- 速度: 前 = `mul(skin, prevWorld)` と前の VP・前の時刻 (パレットは今のもの = 既存スキンと同じ v1 制限)
- 影: CSM はスキン版の影エントリ。シャドウアトラスは従来の `shadow_depth_skinned` (変位なし)
- 作者規約の追加: `VSIn` に `BLENDINDICES` / `BLENDWEIGHT` を宣言しない (エンジン予約)。`gWorld` を「物のワールド行列」として使っていれば (M79 の規約どおり) スキンでも正しく動く。`gMyeWorld` 等の予約名を直接読むとスキンが効かない
- ボーンパレットは予約 CB (名前でバインド)。配列長 `MYE_MAX_BONES` は `RenderTypes.h` の `kMaxBones` と一致させ、check_rules 規則 9 の照合表に足す
- スキン版エントリは、そのシェーダーを最初にスキンメッシュで使うときにコンパイルする (スキンを使わないプロジェクトの起動時間を増やさない)。失敗したらそのアイテムはマゼンタ + ERROR 1 回 (静的メッシュ側は影響を受けない)
- スキン版のバイトコードキャッシュは本体とは別のファイル (本体の blob 数の判定を変えないため)。鮮度の判定は本体と同じ (ソース + include の内容ハッシュ)
- 作者の `VSIn` に `BLENDINDICES` / `BLENDWEIGHT` があるときのエラーは、スキン版ではなく静的エントリの入力レイアウト検査で出す (スキン版を作る前に本体が失敗するため)。文頭は「サーフェス規約: BLENDINDICES / BLENDWEIGHT はエンジン予約」

#### ポストの物単位
- `kind: post` の `group` が 1〜8 のパスは、そのグループの画素だけに効く。0 = 全体 (従来)
- グループ付きの enabled なパスが 1 つでもあるビューだけ、主描画の後・`ResolvePost` の前に**グループマスクパス**を走らせる (無ければ何もしない)
  - 対象: グループを持つ MeshRenderer (インスタンス対象のものも) とスキンメッシュの不透明アイテム。半透明は描かない
  - 出力: グループ 1〜8 の 8 チャネルマスク + 専用深度。VP は**非ジッタ** (TAA で解決後の絵に揃える)
  - 隠れた部分を落とす: 合成時に専用深度とシーン深度を許容幅つきで比べる (UE の Custom Depth と同じ)
  - 比べる相手: ジッタの無いビュー (TAA 無効。Forward は常にこちら) は**同じ画素**のシーン深度 = 遮蔽物の縁へのしみ出し 0。TAA のジッタがあるビューだけ **3x3 近傍のシーン深度の最大**と比べる (主描画の深度が半画素揺れるのを吸収し、縁を揺らさない代わりに、遮蔽物の縁へ最大 1 画素しみ出す。TAA の解決でも縁はぼけるので目立たない)。許容幅は D24 の量子化と誤差用の小さな値 (相対 + 絶対、C++ が正本)
  - 膨張で広げた画素も深度で判定する: 広げた先の画素には「広げ元の専用深度 (近傍で一番近いもの)」を持たせ、それがシーン深度より奥なら効かせない = 縁の外へは広がるが、**手前にある別の物の上へは広がらない** (背景や奥の物の上には広がる)。順序は「見えている画素の判定 → 深度ごと膨張 → 広げた画素の深度判定」
- `ProjectEffectRunner` はグループ付きのパスを一時バッファへ描き、`出力 = lerp(入力, 効果, 広げたマスク[g])` で合成する。広げ方 = `maskDilatePx` (0〜8 px) の最大値フィルタ
- 組み込みポストは常に全体

#### 比較 (Game ビュー)
- 比較 ON の間、Game ビューは 2 回描く: 左 = 適用中 (`look = null`、viewKey 1)、右 = 試し (`look = 試し`、viewKey 3)。画像は分割線の x で左右を切り貼りする
- 分割線はドラッグで動かせる (0.05〜0.95、窓のセッション中だけ覚える)。上端に「適用中」「試し中」のラベル
- 左右の `viewFrameIndex` (= gTime とジッタ列) は Game ビュー側に揃える (アニメするシェーダが左右でずれない)
- 比較 OFF: Game ビューは試しだけを描く (viewKey 3)。試しに変更があれば左上に「試し中」バッジ
- 比較はエディタだけ。Runtime は viewKey 1 を従来どおりバックバッファに使う (エディタでは `renderSceneToBackbuffer = false` で空いている)

#### Scene ビューのルック表示
- Scene ビューのツールバーに切替「ルックを表示」(既定 OFF、EditorSettings に保存)。ルック窓のツールバーにも同じ切替
- ON かつ表示モードが Lit のとき、Scene ビューは `look` = 「ルック対象カメラの適用中 (ルック窓が開いていて試しがあれば試し。窓を閉じている間は適用中だけ = Game ビューが窓を閉じると試しを描かないのと揃える)」で描く: 組み込みポスト (カメラの CameraPostFx をマージ。モーションブラーは従来どおり 0 固定)・ポスト (グループ付き含む)・表面の上書き
- OFF、または Unlit / Wireframe のとき: 従来どおり (グローバル設定の組み込みポストだけ。ビット一致)
- ルック対象カメラが無いときは ON でも何も足さない
- ピッキング・ギズモは元の形と位置 (歪み系のポストを出しているとクリック位置と見た目がずれうる — ツールチップで注意)
- Scene ビューのルック表示はスクリプトの上書き (`CameraFxState`) を読むだけで消さない (§2)
- ルック表示中の Scene ビューでは、TAA (ジッタ込み)・フロクセル・SSAO・SSR の有効判定もルック対象カメラの CameraPostFx に従う (ルックを表示 OFF のときは従来どおりグローバル設定。Scene ビューはもともとグローバル設定の TAA で描いているので、ジッタが Scene ビューに出ること自体は新しくない)。履歴は Scene ビュー自身の viewKey 2 の枠

### 4.2 データ・保存形式・互換性

#### `*.fxstack.json` v2
```json
{
  "version": 2,
  "passes": [
    { "kind": "post", "id": "StdPixelate#1", "shader": "StdPixelate.post", "enabled": true,
      "insertion": "AfterTonemap", "priority": 100,
      "group": 2, "maskDilatePx": 2,
      "properties": { "_PixelSize": 6.0 } },
    { "kind": "surface", "id": "StdToon#1", "shader": "StdToon.surface", "enabled": true,
      "scope": "tag", "tag": 3, "group": 0,
      "inheritBase": true, "includeCustomSurface": false, "forceTransparent": false,
      "boundsPadding": 0.0, "doubleSided": false,
      "properties": { "_Steps": 3.0, "_ShadowColor": [0.35, 0.35, 0.45, 1.0] } },
    { "kind": "compute", "...": "従来どおり" }
  ]
}
```
- 欠損時の既定: `group` 0 / `maskDilatePx` 1 / `scope` "all" / `tag` -1 / `inheritBase` true / `includeCustomSurface` false / `forceTransparent` false / `boundsPadding` 0 / `doubleSided` false
- `scope`: "all" | "tag" | "group"。"tag" は `tag` (0..63)、"group" は `group` (1..8) を使う。範囲外は読み込みで WARN し、その行を無効扱い (描かない、消さない)
- `surface` エントリの並び順 = 後勝ちの優先順。`post` の順序は従来どおり `priority` (並べ替えは priority を振り直す)
- 読み込みは version 1 / 2 を受ける (それ以外の version は WARN して読み続ける)。書き出しは常に 2。未知の `kind` は保持して書き戻す (消さない)。負の `boundsPadding` は範囲外 = その行を無効扱い (`.mat.json` の 0 へ丸める規則とは別。fxstack は「範囲外 = WARN + 無効」で統一)
- `id` が空・重複のエントリは読み込み時に一意な id を振る (`<shader短名>#n`)

#### `RenderGroupComponent` (TypeId 102)
```cpp
struct RenderGroupComponent {
    uint32_t mask = 0; // bit i = グループ i+1。意味があるのは下位 8 ビット (判定・Inspector は上位を無視)
};
```
(sub-02 round 1 で `uint8_t mask + reserved[3]` から変更: リフレクションに UInt8 の欄型が無く、足すとスクリプトのホスト・コード生成・JSON・C# 側の分岐へ波及するため。サイズ 4・オフセット 0 は同じ)
- **kComponentNoHash** (描画専用。WorldHash・リプレイに入らない)。シーン保存は通常のコンポーネントとして
- 実効値 = 自分と祖先全部の OR (`Tags::EffectiveMask` と同じ走り方)
- `kSimSnapshotVersion` は **82 のまま** (sub-02 round 1 で確定)。World 節はアーキタイプごとに (型 ID 列・要素サイズ・カラム生バイト) を書く形式で、新しい型を持つ物が居なければ 1 バイトも変わらない。持つ blob を旧版が読むと、`World::SnapshotRead` の「型 ID の範囲・要素サイズ」の検査で明示的に拒否される (誤読しない)。M101 の CameraOwner (TypeId 101) と同じ扱い。M99f が v82 に上げたのはこの検査がある中での慎重側の判断で、上げなくても壊れない
- 全ビット 0 の扱い: ルック窓のグループ割当 (sub-05) は 0 になったらコンポーネントを外す (自動で付けたものを自動で片付ける)。Inspector のトグルで 0 にしたときは外さない (使い手が自分で付けた物を手の下で消さない)。どちらも描画上は「グループなし」と同じ

#### `MyEnginePostFrame` (ProjectPostCommon.hlsli の b0)
| オフセット | 名前 | 値 |
|---|---|---|
| 0 | gScreenW, gScreenH, gInvScreenW, gInvScreenH | 従来 |
| 16 | gTime | `viewFrameIndex / 60` [秒] |
| 20 | gFrameIndex | `viewFrameIndex` (float) |
| 24 | gNearZ, gFarZ | カメラの near / far |
| 32 | gOrtho | 1 = 正射影、0 = 透視 |
| 36 | (pad ×3) | |
C++ 側の構造体を正本にし、SelfTest がリフレクションのオフセットと照合する (AGENTS 4.3)。末尾追加なので既存の `*.post.hlsl` は無改造でコンパイルが通る。

#### 保存の範囲
- シーン保存 (ルック窓の保存 / Ctrl+S / メニュー) = シーン文書 + `FxStackLibrary` の未保存文書 (新規なら作る)。fxstack を他のシーンが共有していれば、その変更はそれらにも効く (窓に fxstack のファイル名を出して明示)
- 「名前を付けて保存」で新規 fxstack の予約パスはシーンの新しい名前に合わせる

#### 互換
- ABI: 変更なし (`MYE_API_VERSION` 37)
- `CameraPostFxComponent` / `Material` POD / cooked キャッシュ: 変更なし
- fxstack v1 ファイル: そのまま読める。ルックを使わないシーンの絵はビット一致

### 4.3 UI / ビジュアル

#### ルック窓の画面
- メニュー「ウィンドウ > ルック」。題 `Tr(StrId::Win_Look)` (「ルック###Look」/「Look###Look」)
- 上部ツールバー: 対象カメラ名・fxstack ファイル名 / [比較] トグル / [適用] [戻す] [保存] / 状態 (「試し中の変更 3 件」「未保存」) / [Scene ビューにも出す] トグル (Scene ビューの「ルックを表示」と同じ設定) / 「結果は Game ビューに出ます」(Game ビューが閉じていれば「Game ビューを開く」)
- 本体: 左 = 一覧 (幅は分割線で変えられる)、右 = 詳細。カードとサムネイルは既存テーマの意味色 (`ImGuiTheme.h` の themeColor) を使い、余白・揃え・アイコンを整える (モックの再現でなく、Inspector と並べて違和感のない完成品の見た目)
- 表面の行と表面のライブラリカードは**球のサムネイル** (既定値で描いたもの、`AssetPreviewCache` の経路)。ポストの行とカードは**見本の絵に効果を掛けたサムネイル** (プレビュー用の小さなシーンを、その 1 パスだけの `LookOverride` で描く)
- 空の区分は「+ 追加」だけでなく 1 行の説明 (例「表面の上書きはまだありません。シーン全体やタグ・グループの見た目を差し替えられます」)

#### Game ビュー
- 比較 ON: 縦の分割線 (2 px、テーマのアクセント色) とつまみ。上端左右に半透明の札「適用中」「試し中」。試しに変更が無くても比較 ON なら分割と札を出す (左右が同じ絵 = 「まだ差が無い」ことが見える)
- 比較 OFF で試しに変更あり: 左上に「試し中」の札

#### Scene ビュー
- ツールバーに切替「ルックを表示」(既存の Grid / Gizmos の並びと同じ作法の Checkbox か ToolbarToggle。既定 OFF)。ツールチップ「ルック対象カメラのポストと表面の上書きをこのビューにも出します。歪み系のポストではクリック位置と見た目がずれることがあります」
- ON で試しに変更があるとき: 「試し中」の札をツールバーの直下 (操縦バナーがあればその下) の左に出す。左上はツールバーのオーバーレイが覆うため (sub-06 round 1)
- ON でも Unlit / Wireframe 表示中は出さない (切替は灰色にせず、ツールチップで「Lit 表示のときだけ」)

#### 標準シェーダー集 (エンジン `assets\shaders` 直下、読み取り専用)
表面 (`*.surface.hlsl`、`_BaseColor` / `_MainTex` を持つものは引き継ぎ対象):
| 短名 | 内容 | 主な Properties |
|---|---|---|
| StdToon.surface | トゥーン (ToonFlat の拡張: 段数・影色・境界のぼかし・リム・スペキュラの段)。段は N・L × 影で切り、結果に主ライトの色・強さを掛けて環境光を足す。`_ShadowColor` は影側で元の色に**掛ける**色味 (絶対色ではない = 暗い元の色を持ち上げない。sub-08 round 2) | _BaseColor, _MainTex, _ShadowColor, _Steps, _Smooth, _RimColor, _RimPower, _SpecSize |
| StdRim.surface | リム発光 (縁が光る。本体は通常の太陽光 + 影) | _BaseColor, _MainTex, _RimColor (HDR), _RimPower, _RimIntensity |
| StdDissolve.surface | ディゾルブ (ノイズで欠けていく + 縁の発光、clip) | _BaseColor, _MainTex, _Amount, _EdgeColor (HDR), _EdgeWidth, _NoiseScale |
| StdUvScroll.surface | UV スクロール | _BaseColor, _MainTex, _Speed (Vector) |
| StdPulse.surface | 発光の脈動 | _BaseColor, _MainTex, _EmissionColor (HDR), _Frequency, _MinIntensity, _MaxIntensity |
| StdWobble.surface | 頂点の揺れ (変位、影・速度にも反映) | _BaseColor, _MainTex, _Amplitude, _Frequency, _WaveLength。boundsPadding 既定は振幅に合わせて窓が提案 |
| StdTriplanar.surface | トライプラナー (UV なしで 3 方向投影) | _BaseColor, _MainTex, _Tiling, _Sharpness |
| StdMatcap.surface | マットキャップ (テクスチャ無しでも手続きの既定 matcap で見える) | _BaseColor, _MainTex, _MatcapTex, _UseMatcapTex, _Intensity |
| StdHologram.surface | ホログラム (半透明・走査線・フレネル・ちらつき)。ライブラリ既定で `forceTransparent: true` | _Color (HDR), _ScanlineDensity, _ScanlineSpeed, _FresnelPower, _Flicker |

ポスト (`*.post.hlsl`、既定の挿入点つき):
| 短名 | 既定の挿入点 | 主な Properties |
|---|---|---|
| StdPixelate.post | トーンマップ後 | _PixelSize |
| StdPosterize.post | トーンマップ後 | _Levels |
| StdDither.post | トーンマップ後 | _Levels, _Scale (Bayer 8×8。4×4 の切替は持たない = sub-07 round 1) |
| StdGrayscale.post | トーンマップ後 | _Amount, _Sepia (0 = グレー、1 = セピア) |
| StdOutline.post | トーンマップ後 | _Color, _Thickness, _DepthThreshold (深度のみ、gNearZ/gFarZ/gOrtho で線形化) |
| StdSharpen.post | トーンマップ後 | _Amount |
| StdHalftone.post | トーンマップ後 | _DotSize, _Angle, _Monochrome。既定 (カラー) = 白い紙に **色版 + 黒版 (K)** の 2 版。色版はマスの色を正規化したインク (`色 / max(rgb)`) で点の面積 ∝ 彩度、黒版は `_Angle + 30°` の別格子で点の面積 ∝ `K = 1 − max(rgb)` (RGB → CMYK 変換の K と同じ考え方)。重ねは乗算 (減法混色)。暗いシーンの暗さと色相の両方が残る。_Monochrome = 1 は輝度だけの黒版 1 枚 (ユーザー判断 2026-12-08) |
| StdKuwahara.post | トーンマップ後 | _Radius |
| StdLensDistortion.post | トーンマップ前 | _Strength, _Scale |
| StdRadialBlur.post | トーンマップ前 | _Center (Vector), _Strength, _Samples |
| StdHueShift.post | トーンマップ後 | _Hue, _Invert |
| StdFilmGrain.post | トーンマップ後 | _Intensity, _Size (gTime で毎フレーム変わる。決定的撮影では再現する) |

- 各シェーダーは先頭コメントに用途と注意 (例: Dissolve の欠けた部分も CSM 影は落ちる = M79 のアルファクリップ影 後回し) を書く
- 「複製して自作にする」= プロジェクトの `assets\shaders\<名前>.surface.hlsl` (または .post) へ一意名で写し、選んでいた行のシェーダをその写しへ差し替え、Properties の値を保つ。自作の行は詳細に「エディタで開く」を出す

#### ローカライズ
新規 UI 文字列は全部 `LocalizationTable.inl` + `Tr()`、日英両方 (AGENTS 4.3)。`Tr()` の結果を printf 系の書式に直接渡さない。

### 4.4 非機能
- **決定論**: ルックは全部描画専用。RenderGroup は NoHash。gTime は描画通番由来で sim へ入らない。`tools\replay_verify.bat` が従来どおり一致
- **既定の絵**: fxstack に surface エントリもグループ付きパスも無く、`look` が null なら、Forward / Deferred とも従来とビット一致 (グループマスクパス・派生マテリアル・比較の 2 回目描画は 0 件時に何も触らない)。Scene ビューは「ルックを表示」OFF (既定) で従来とビット一致。スキン版エントリはサーフェスのスキンメッシュが 0 件なら作らない・張らない。既存の SelfTest / golden が無変更で通る
- **C++ / HLSL の共有定数**: サーフェスのボーンパレットの `MYE_MAX_BONES` を check_rules 規則 9 の照合表に足す (`kMaxBones` と一致)
- **層**: 生 D3D 型は Renderer 層 (グループマスクパス・合成は `src/Engine/Renderer/`)。`LookOverride` / `FxStackLibrary` は D3D 型を持たない。ルック窓・`LookLibrary` は Editor 層。サムネイルは既存のエディタのプレビュー経路 (`tools\check_rules.ps1` の規則 16 = 生 D3D 型の許可リスト内。当初「規則 15」と書いていたのは誤り = sub-09 round 1 で判明) を使う
- **性能**: 比較中は Game ビューを 2 回描く。グループマスクは使うときだけ。派生マテリアルはキャッシュし、毎フレーム作らない (横テーブルの revision で判定)。初版は計測を受け入れ条件にしない (WARP で有意な値が出ないため。M79 と同じ判断)
- **Debug / Release**: 構成で挙動を変えない

## 5. 受け入れ条件

1. fxstack v2 の読み書きが往復し、v1 ファイルがそのまま読める。未知の kind・欠損フィールド・範囲外の値が §4.2 どおりに扱われる — `Editor.exe --selftest` (FxStackSelfTest に v2 ケース)
2. 表面の上書き (全体) が Forward と Deferred の両方で効き、`_BaseColor` / `_MainTex` が元マテリアルから引き継がれ、CSM 影も上書きの形で落ちる — SelfTest (WARP のオフスクリーン描画で画素を照合) + Runtime.exe のスクショ
3. 上書きの解決規則: タグ範囲 (祖先込み)・後勝ち・除外 (自作サーフェスは既定で除外。スキンは sub-10 までは除外、sub-10 以降は対象)・対象数の数え方 — SelfTest (ヘッドレスの解決関数)
4. ルックを使わないシーンは絵と決定論が変わらない — `Editor.exe --selftest-full` (既存 golden 含む) + `tools\replay_verify.bat`
5. `RenderGroupComponent` が TypeId 102 で登録され、付けても WorldHash が変わらず、保存往復し、実効値が祖先の OR になる。RenderGroup を持つ物が居ても SimSnapshot (v82) が往復する — SelfTest
6. 表面の上書きのグループ範囲が効く — SelfTest
7. ポストの物単位: グループの画素だけに効き、他の物に隠れた部分には効かず、`maskDilatePx` で縁が広がり、スキンメッシュも対象になり、TAA 有効で 2 フレーム続けてもマスクの縁が揺れない — SelfTest (WARP)
8. グループ付きパスが無いビューではグループマスクパスが走らない — SelfTest (パス実行数) + 4.
9. `LookOverride`: null で従来と同一、非 null で試しの CameraPostFx / fxstack が使われる。cameraOverride のビュー (Scene ビュー) は look が非 null のときだけルックを注入し、null なら従来どおり注入しない (`ProjectFxStackPolicy` の新しい規則)。cameraOverride の viewKey 0 では look を無視する。cameraOverride でない viewKey 0 は look の CameraPostFx とポストを受けるが、表面の上書きは掛けない (sub-01 の確定どおり)。試し・Scene ビューのルック表示はスクリプトの上書き (`CameraFxState`) を消さない — SelfTest
10. `FxStackLibrary`: 未保存の文書が描画に使われ、未保存でなければディスクの更新を取り込み、未保存ならディスクの更新で上書きしない — SelfTest
11. ルック窓に 3 区分が並び、付け外し・パラメータ・範囲・挿入点・追加 (ライブラリ)・削除・並べ替え・グループ割当ができる — 窓のモデルの SelfTest + 一時プローブの `--screenshot` (窓を開いた状態)
12. 試し → 適用 → Undo 1 回で CameraPostFx と fxstack 文書の両方が戻る → Redo。戻す。保存でシーンと fxstack (新規なら作成) が書かれる。未保存表示が立つ / 消える。未適用で閉じると確認が出る。Play 中は適用・保存が無効 — SelfTest (ルックのセッション層をヘッドレスで) + 手動確認手順 (docs/test_checklists.md)
13. 比較: Game ビューが左右に割れ、分割線が動き、ラベルが出て、左右の gTime が一致し、比較の 2 回目の描画が Game ビューの履歴 (TAA・自動露出) を汚さない — SelfTest + スクショ
14. `MyEnginePostFrame` の C++ と HLSL のオフセットが一致し、gTime = viewFrameIndex/60 — SelfTest (リフレクション照合)
15. 標準ポスト 12 本: 全部コンパイルが通り、Properties がパースでき、効果の性質テスト (例: Grayscale で r=g=b、HueShift の反転で 1-x、Pixelate でブロック内一定、FilmGrain が gTime で変わり同じ gTime で同じ) が通り、カードにサムネイルが出る — SelfTest + スクショ
16. 標準表面 9 本: 全エントリ (色・速度・影) のコンパイルが通り、Properties がパースでき、引き継ぎ名を持つものは `_BaseColor` / `_MainTex` を持ち、球に描いてマゼンタでなく、カードにサムネイルが出る — SelfTest + スクショ
17. 複製して自作にする: プロジェクトの assets\shaders に一意名で写り、行のシェーダが写しに替わり、値が保たれる — SelfTest
18. 新規 UI 文字列が Tr() 経由で日英そろう — `tools\check_rules.ps1`
19. 層・規則違反なし (生 D3D 型は Renderer と許可リスト内) — `tools\check_rules.ps1` 0 error
20. 保存したルック (表面の全体上書き + グループ付きポスト) が Runtime.exe でも同じに出る — Runtime.exe のスクショ
21. ADR-043・engine_spec・docs/test_checklists が実装と一致する — 文書の差分レビュー
22. 提出前: `Editor.exe --selftest-full` / `tools\check_rules.ps1` / `tools\replay_verify.bat` が PASS
23. スキンメッシュに `*.surface` のマテリアルを**個別に**付けると、Forward と Deferred の両方でそのシェーダーで描かれ、姿勢 (ボーン) に追従し、CSM 影もスキン後の形で落ち、Deferred + TAA で速度が書かれる。M79 の「surface material on skinned mesh is not supported yet」WARN は出なくなる。スキン版エントリのコンパイル失敗はそのアイテムだけマゼンタ — SelfTest (WARP: 1 本の骨を曲げたスキンメッシュで、曲げた先の画素がサーフェスの色になる)
24. ルックの表面の上書き (全体・タグ・グループ) がスキンメッシュにも効く (sub-01 の除外が外れる)。窓の対象数にスキンが含まれる — SelfTest
25. `MYE_MAX_BONES` (サーフェス用) が `kMaxBones` と一致 — `tools\check_rules.ps1` 規則 9
26. Scene ビューの「ルックを表示」: 既定 OFF で従来とビット一致。ON (Lit) でルック対象カメラの組み込みポスト・ポスト・表面の上書きが出て、試しがあれば試しが出る。Unlit / Wireframe では出ない。切替は EditorSettings に保存される — SelfTest (Scene ビュー相当の cameraOverride 描画を 2 通り) + スクショ
27. (review-1 #1) Play 中に比較の分割線を押してドラッグしても、押した最初のフレームを含めてゲームにクリック・ドラッグが 1 回も渡らない。分割線から離れた画像の上のクリックは従来どおりゲームに渡る — SelfTest (ゲームへ渡すマウス範囲を決める純関数) + 実機 (SendInput、できなければ手動確認)
28. (review-1 #2) 試しを編集してから対象カメラが変わる・消えると、試しが残り、帯が出て、試しは描画に渡らず、適用は無効。元のカメラに戻ると試しが続く。変更の無い試しは新しいカメラに追従する。カメラの消失で `newDocs_` が消えない — SelfTest (LookSelfTest)

## 6. サブ分割

| サブ | 題名 | 依存 | 受け入れ条件 (5. の番号) | コミット件名候補 |
|---|---|---|---|---|
| sub-01 | fxstack v2 と表面の上書き描画 (全体・タグ) | なし | 1, 2, 3, 4 | "M109a: fxstack v2 と表面の上書き (全体・タグ、派生マテリアル)" |
| sub-02 | 描画グループと表面上書きのグループ範囲 | sub-01 | 5, 6, 4 | "M109c: 描画グループ (RenderGroup、TypeId 102) と表面上書きのグループ範囲" |
| sub-03 | ポストの物単位 (グループマスク + 合成) | sub-02 | 7, 8, 4 | "M109c: ポストの物単位 (グループマスクと合成)" |
| sub-04 | ルックの重ね (LookOverride)・FxStackLibrary・Scene ビュー注入の方針変更 | sub-01 | 9, 10, 4 | "M109d: 試しの描画入力 (LookOverride) とメモリ上の fxstack 文書" |
| sub-05 | ルック窓 (一覧・試し・適用・戻す・保存) | sub-02, sub-03, sub-04 | 11, 12, 17, 18, 19 | "M109e: ルック窓 (一覧・試し・適用・保存)" |
| sub-06 | Game ビューの左右比較と Scene ビューの「ルックを表示」 | sub-05 | 13, 26 | "M109g: ルックの左右比較 (Game ビューの分割) と Scene ビューのルック表示" |
| sub-07 | ポスト共通 CB の拡張と標準ポスト 12 本 | sub-05 | 14, 15, 18 | "M109g: ポストの時間・深度定数と標準ポストシェーダー集" |
| sub-08 | 標準表面シェーダー 9 本 | sub-05 | 16, 18 | "M109h: 標準表面シェーダー集" |
| sub-10 | スキンメッシュのサーフェス (生成エントリのスキン版) | sub-01 | 23, 24, 25, 4 | "M109: スキンメッシュのサーフェスシェーダー (生成エントリのスキン版、ルックの上書きもスキンへ)" |
| sub-09 | 文書と仕上げ (ADR-043・engine_spec・Runtime 確認) | sub-06, sub-07, sub-08, sub-10 | 20, 21, 22 | "M109i: ルック窓の文書 (ADR-043・engine_spec) と Runtime 確認" |
| sub-11 | review-1 の修正 (分割線のクリック遮断・カメラ切替で試しを保持・対象数の不明表示・メニューで閉じる確認・手動確認の記述) | sub-09 | 27, 28, 11, 12, 13, 21, 22 | "M109l: ルック窓のレビュー修正 (比較の分割線がゲームへクリックを渡さない・カメラが変わっても試しを捨てない ほか)" |

- 並列にできるもの: sub-02・sub-04・sub-10 (どれも sub-01 の後)。sub-06・sub-07・sub-08 (どれも sub-05 の後)
- sub-10 はユーザー回答 (#4) で追加した。番号は既存サブの付け替えを避けて末尾に足したが、依存は sub-01 だけなので早く着手してよい (スキン版エントリの成立は M79 の未知を潰す荷重のかかる確認)。**件名の英字 (M109a, b, …) は実際のコミット順に司会が振り直す** (上の候補の英字は既定の順を仮定したもの)
- sub-05 (窓) は sub-10 に依存しない: sub-10 が先に入っていれば対象数にスキンが含まれ、まだなら「除外: スキン N」と出る (どちらも §4.1 の規則どおり)
- 最初のサブ (sub-01) は荷重のかかる決定 2 つを潰す: (a) 派生マテリアルで M79 の全経路 (Forward / Deferred / 影 / 速度) が無改造で通るか (b) fxstack をアイテム収集より前に解決するよう `RenderSystem` を組み替えられるか (sub-04 の LookOverride はこの組み替えの上に乗る)
- 版 (`kEngineVersion`) は master 取り込み時に司会が上げる (機能追加 = xxx)。サブでは上げない

## 7. 未決事項・リスク

### ユーザー回答 (2026-12-07、司会が AskUserQuestion で確認。台帳「ユーザー判断」にも記録)
| # | 論点 | 回答 | 反映先 |
|---|---|---|---|
| 0 | 確定確認 | 下記を反映して確定 | 冒頭の状態 |
| 1 | 比較の出し方 | 裁定どおり (Game ビューの分割) | 変更なし |
| 2 | 「選んだ物」 | 裁定どおり (描画グループ経由) | 変更なし |
| 3 | 保存先 | 裁定どおり (カメラの fxstack を v2 に拡張) | 変更なし |
| 4 | スキンへの表面上書き | **M109 に含める** (裁定を覆す) | §1・§2・§3・§4.1 スキン節・§5 #23〜25・sub-10 新規・sub-01 の除外を一時扱いに |
| 5 | Scene ビュー | **「ルックを表示」の切替を置く** (裁定を覆す。既定 OFF は planner が根拠付きで決定) | §2・§4.1・§4.3・§5 #9 #26・sub-04 (方針変更)・sub-06 (切替 UI) |
| — | ポストの時計を描画通番に | 了承 | 変更なし |

以下は回答前に提示した裁定と別案の記録 (経緯として残す):

1. **比較の出し方** — 裁定: Game ビューを分割線で左右に割る (左 = 適用中・右 = 試し中、線はドラッグ可)
   - 別案 A: ルック窓の中に専用の表示を持つ → Game ビューを開かなくてよいが、Game ビューと合わせて 3 回描くことがあり、viewKey の枠が足りない (枠を 5 に増やす横断変更 = sub が 1 本増え、既定の絵を壊す危険)
   - 別案 B: 2 枚を横に並べる (Side by side) → 実装は同じ規模、画が半分で構図が比べにくい
   - 別案 C: 比較なし (切替ボタンで交互に見る) → sub-06 が消え受け入れ条件 13 が落ちる。合意 (左右比較まで) からは後退
2. **「選んだ物」に表面をかける方法** — 裁定: 描画グループ (1〜8) に統一し、窓の「選択中の物をグループに入れる」で実現
   - 別案 A: 物を個別に覚える (fxstack にシーンの fileId 一覧) → アセットがシーンを指す逆向き参照。別シーンで共有すると壊れる。sub-01 の解決規則とデータ形式が増える
   - 別案 B: 選んだ物の MeshRenderer のマテリアルを複製して差し替える → 物ごとに .mat.json が増え、元に戻すのが面倒。fxstack の上書きとは別の仕組みになり一覧に出せない
   - 別案 C: 物に「表面の上書き」コンポーネントを付ける → 新しいコンポーネント (TypeId・SimSnapshot) がもう 1 つ増え、Properties 辞書を POD で持てない問題が出る
3. **ルックの保存先と保存の流れ** — 裁定: 組み込み = カメラの CameraPostFx (シーン)。ポストと表面の上書き = カメラが参照する fxstack を v2 に拡張。適用はメモリ上で Undo 1 回、保存 (窓 / Ctrl+S) でシーンと fxstack を一緒に書く。fxstack が無ければ `<シーン名>.fxstack.json` を作る
   - 別案 A: 適用した時点で fxstack ファイルを書く (シーンだけ保存待ち) → sub-04 の FxStackLibrary が要らず軽くなるが、「保存しないで閉じたのに fxstack だけ変わっている」が起きる
   - 別案 B: シーン文書の中に look 節を新設して全部シーンに入れる → シーン単位で完結するが、Undo と Runtime ローダに新しい経路 (sub が 1 本増える)。複数シーンで共有できない
   - 別案 C: 新アセット `.look.json` → fxstack と役割が重なる
4. **スキンメッシュへの表面の上書き** — 裁定: 初版は対象外 (窓に件数を出す)。後回し
   - 別案 A: M109 に含める → M79 の生成エントリにスキニング (ボーン CB・BLENDINDICES/WEIGHTS) を足すサブが 1 本増える (大きめ)。キャラクターも全体トゥーンになる
   - 別案 B: スキンは元のシェーダのまま、色だけ寄せる簡易版 → 中途半端で見た目の一貫性が出ない
5. **Scene ビューにルックを出すか** — 裁定: 出さない (既存方針どおり)
   - 別案 A: 表面の上書きだけ Scene ビューにも出す → Scene ビューでも形と色が確認できるが、ポストは出ないので半端。RenderSystem でエディタカメラにもカメラの fxstack を引く規則が要る
   - 別案 B: Scene ビューに「ルックを表示」切替を足す → 別案 A + ポストも注入。履歴は viewKey 2 で足りる。sub-04 が少し増える

### リスク
- グループマスクの深度比較の許容幅 (遠景での抜け・近接物での漏れ)。sub-03 で WARP の画素テストで詰める
- 派生マテリアルの数 = (上書き × 元マテリアル)。大きなシーンで数百。キャッシュの寿命 (上書きを消したら捨てる) を sub-01 で決める
- 比較で viewKey 1 を借りる前提 (エディタで Runtime のバックバッファ描画をしない)。`renderSceneToBackbuffer` が将来エディタで true になったら衝突する → sub-06 で assert 相当のログと SelfTest を置く
- Deferred で全体上書きすると全物がフォワード段に回り、SSAO / SSR が消える。見た目の差が「ルックの効果」と誤解されうる → 窓の注記で明示
- 標準シェーダー 21 本の量。sub-07 / sub-08 は並列にできる
- スキン版エントリ: HLSL のエントリが作者の構造体 `VSIn` と別引数の `BLENDINDICES` / `BLENDWEIGHT` を同時に受けられること、入力レイアウトを semantic → `MeshVertex` の固定オフセットで組めることを sub-10 の最初に確かめる。作者の `VSIn` が予約 semantic を宣言していたらコンパイルエラーの文頭に規約の一行を足す (M79 の作法)
- Scene ビューでルックを出すと、スクリプトの上書き (`CameraFxState`) を共有するビューが増える。消してよいビューの規則 (§2) を崩すと Play 中にスクリプトの上書きが毎フレーム消える → sub-04 の SelfTest で固定
- **決定 (ユーザー判断 2026-12-08、司会経由): B (黒版を足す)**。planner 裁定は A (今のまま) だったが、ユーザーは B を選んだ。反対意見の記録は不要 (planner が別案として推していたもの)。中身は §4.3 の表と sub-07 の「追加修正」。経緯: StdHalftone の既定の調子 (sub-07 round 2)。今の既定は「白い紙 + 1 版の色インク (最大成分 0.85 に正規化)、点の大きさ = 1 − sqrt(輝度)」で、形と色相は読めるが、暗いシーンが全体に淡いラベンダー色へ持ち上がる (std_post2\d07_StdHalftone_default.png)。planner 裁定 = 今のまま (A)。別案: (B) 黒版 (K) を足す = 色インクの点に加えて、暗さに比例する黒い点を別の角度の格子で重ねる (印刷の CMYK と同じ考え方)。暗いシーンの暗さが残り、色相も残る。シェーダー 1 本の変更で、サブの追加は無し (sub-09 の前に差し戻しで足りる) (C) sqrt の持ち上げを弱める (暗さ = 1 − 輝度 に近づける) = 変更は定数だけだが、暗部が全面ベタの色インクになり、紙の白が見えず形が潰れやすい (round 1 の欠点に近づく) (D) インクの正規化をやめ元の色のまま = 暗部のインクが暗くなり調子は残るが、色相が沈んで黒っぽい点になる

## 8. 変更履歴
- 2026-12-08 (coder SELF_EVAL sub-11 round 1): 追加 4 件をすべて了承し、§4.1 に反映した。
  - `LookApplyResult::Detached` を新設した。
  - 確認を求めたとき、タブの裏にある窓を `SetWindowFocus` で前面に出す。
  - 切り離し中は、窓の確認と EditorApp の確認の両方で「適用」を灰色にする。
  - 帯のカメラ名は、試しの持ち主のカメラだけを出す。

  また、Play 中の切り離しの扱いを §4.1 に明記した。
  ユーザー判断 (2026-12-08、司会経由) として、一覧の区分は実装どおり、切り離し中の試しの適用は無効と確定した (どちらも planner の裁定どおり)。
- 2026-12-08 (reviewer round 1、REVIEW_RESPONSE): 5 件すべて認める (却下なし)。#1 (分割線のドラッグがゲームへ渡る) は sub-06 受け入れ 5 の未達で coder の誤り — 受け入れ条件 27 を足し、手動確認だけで済ませた sub-09 の判定 (planner) も甘かった。#2 (カメラ切替・消失で試しを黙って捨てる) は §4.1 に「対象カメラが変わった・消えた」の規則を足した (変更のある試しは元のカメラのものとして保持・描画に渡さない・適用は無効・元のカメラに戻れば続く・`newDocs_` はシーン切替でだけ消す)、受け入れ条件 28。#3 は §4.1 の表面の対象数に「Game ビューが描かれていなければ不明と出す」を追記。#4 は §4.1 の閉じる確認に「× とメニューのどちらでも」を追記。#5 (planner 宛) は一覧の区分の順と形を**実装 (M109f) に合わせて訂正**: 組み込み (折りたたみ、既定で開く) → 表面 → ポスト (区切り見出し + 「+ 追加」)。理由: 機能差は無く、ユーザーは Drive の窓の画像 (30_窓_全体.png ほか) でこの形を見ている、組み込みは 15 行あるので畳める価値があり、表面・ポストは行が少なく見出しの直下に「+ 追加」が常に見えるほうが使いやすい。docs\test_checklists.md の記述は sub-11 で直す。ポストの行のサムネイル (sub-07 round 2 で表面・ポストの行に追加済み) を §4.1 の列挙にも書き足した。修正は sub-11 (新規、1 本・1 コミット) にまとめる
- 2026-12-07 (ユーザー回答 #4、司会経由): スキンメッシュへの表面上書きを「後回し」から M109 のスコープへ。sub-10 を新設 (依存 sub-01)、sub-09 の依存に sub-10 を追加、受け入れ条件 #23〜25 を追加、#3 のスキン除外を「sub-10 まで」に変更。スキン + サーフェスは個別のマテリアル付けでも使えるようになる (M79 の制限の解消)
- 2026-12-07 (ユーザー回答 #5、司会経由): Scene ビューに「ルックを表示」切替 (既定 OFF) を追加。`ProjectFxStackPolicy.h` の注入規則を「cameraOverride でも look があれば注入」に変更 (M78 §4.1 #5 の方針を条件付きで変える。ADR-043 に記録)。sub-04 に方針変更と `CameraFxState` を消すビューの規則、sub-06 に切替 UI と受け入れ条件 #26。#9 を書き換え
- 2026-12-07 (ユーザー回答 #0): 状態を「確定」に
- 2026-12-07 (coder SELF_EVAL sub-01 round 1): (1) sub-01 の「viewKey 0 は文書なし」を訂正。viewKey 0 はポスト用には従来どおり文書を読み、表面の上書きだけ掛けない (字義どおりだと既存のポスト挙動が変わる = 仕様の誤り)。(2) §4.2 に未知 version の扱い (WARN で継続) と負の boundsPadding (無効行) を追記。(3) fxstack は `enablePostFx = false` (HDR 無し) のビューでも読まれるようになった (表面の上書きは HDR 配管と無関係に効くべきなので妥当)
- 2026-12-07 (coder SELF_EVAL sub-02 round 1): RenderGroup の `mask` を uint32_t に (UInt8 の欄型が無いため)。SimSnapshot を上げない (実測と読み込み側の型 ID 検査が根拠)。mask 0 の扱い (窓は外す / Inspector は残す) を §4.2 に明記。番号の行・受け入れ条件 5・sub-02 の件名を直した
- 2026-12-08 (coder SELF_EVAL sub-09 round 1): (1) D3D 型の許可リストは check_rules の規則 16 (§4.4 の誤記を訂正)。(2) **全体上書きで全メッシュが表面の上書きになると、Deferred の最終画像は Forward とバイト一致するのが正しい挙動** — 上書きした物は GBuffer の外 (光パス後のフォワード段) で描かれ、GBuffer に画素が残らないので SSAO など GBuffer を読む効果の対象が無いため。Deferred が効いていることは、上書きなしの基準の差 (259,182 画素) と、一部の物 (グループ) だけの上書きで周囲に SSAO の差が出ることで確かめた。sub-08 の Deferred 画像の一致は撮影経路の不具合ではなかった。(3) selftest-full の modalsynth / terminalconpty の FAIL は基点 62993424 でも同じ = M109 の外の既存の不具合。(4) sub-06 受け入れ 5 (Play 中の分割線クリック) は手動確認 (test_checklists の M109 節) で扱い、専用のサブは作らない
- 2026-12-08 (coder SELF_EVAL sub-08 round 2): StdToon の `_ShadowColor` を乗算の色味に (§4.3 の表)。品質基準の「平均輝度が基準の 1.3 倍以下」は陰影を作るもの (Toon・Wobble・Dissolve・UvScroll・Triplanar) に当て、発光を足すこと自体が効果のもの (Rim・Pulse・Hologram) と Matcap は「縁・脈動・様式だけが明るく、全体を白く飛ばさない」を基準にする。Rim の `_RimIntensity` 0.5、Pulse の `_MaxIntensity` 0.06 を正式な既定に
- 2026-12-08 (coder SELF_EVAL sub-08 round 1): 標準表面の品質基準を追記: ポストと同じく「既定のまま flow_game 程度の暗いシーンに全体上書きで掛けても絵として成り立つ」に加え、陰影を作るもの (Toon・Rim・Wobble ほか) は**シーンの主ライトの色・強さと環境光に従い、暗いシーンを明るく持ち上げない** (ユーザーが Halftone で暗さを残す B を選んだのと同じ方針。Unity の Toon シェーダー (UTS) も主ライトの色を掛ける — 記憶による・未確認)。Matcap / Hologram はライトに依らない様式なので例外だが、既定で元の絵と見分けがつく効果が出ること。`inheritBase` の既定 ON は全シェーダー共通のまま (シェーダー別の例外は作らない)
- 2026-12-08 (ユーザー回答、司会経由): §7 の StdHalftone の既定の調子は B (黒版を足す) に決定。§4.3 の表を「色版 (正規化した色、面積 ∝ 彩度) + 黒版 (`_Angle + 30°`、面積 ∝ `1 − max(rgb)`)、乗算で重ねる」に更新。sub-07 を差し戻し (コミット済みの M109h の上に追加修正。sub-07.md の「追加修正 (round 3)」)
- 2026-12-08 (coder SELF_EVAL sub-07 round 1): StdDither は Bayer 8×8 のみ (切替の Property が表に無く、8×8 の方が階調が細かい)。一覧の行のサムネイル (§4.3) は仕様に残し、sub-07 round 2 で表面・ポストの行に小さく出す (sub-05 でも抜けていた)。標準ポストの既定値は「既定のまま flow_game 程度の暗いシーンに掛けても絵として成り立つ」ことを品質の基準にする (Halftone の RGB 2 値の虹色ノイズ、RadialBlur の段の縞を差し戻し)
- 2026-12-07 (coder SELF_EVAL sub-06 round 1): §4.1 Scene ビュー節に「ルック窓を閉じている間は適用中だけ」、§4.3 に「比較 ON なら試しが無くても分割と札」「Scene ビューの札はツールバー直下」を追記 (どれも coder の追加を了承)。`EngineContext::renderSceneToBackbuffer` (EngineConfig の写し) と `RenderSystem::ResetViewHistory(viewKey)` の追加も了承
- 2026-12-07 (coder SELF_EVAL sub-05 round 1): §2「組み込みの ON/OFF」の「覚えが無ければコンポーネント既定値」は、既定値が 0 (= off) のため成り立たない (仕様の誤り)。coder が選んだ強さ型の ON 既定値を正式な値として書いた。未保存シーンの新規 fxstack は `<assetsRoot>\Look.fxstack.json` に予約し、名前を付けて保存で `<シーン名>.fxstack.json` へ付け替える (coder の追加を了承)
- 2026-12-07 (coder SELF_EVAL sub-03 round 1): §4.1「ポストの物単位」に深度比較の相手 (ジッタ無しは同じ画素、TAA ありだけ 3x3 近傍の最大) と、膨張した画素の深度判定 (手前の物の上へは広げない) を明記。sub-03 の元の記述「広げてから深度で残す」は、専用深度が描いていない画素で 1.0 のため字義どおりでは縁の外へ広がらない (coder の指摘どおり) ので、「深度ごと膨張」と書き直した
- 2026-12-07 (coder SELF_EVAL sub-04 round 1): (1) 受け入れ条件 9 の「viewKey 0 には効かない」を「cameraOverride の viewKey 0 では無視。cameraOverride でない viewKey 0 は CameraPostFx とポストを受け、表面の上書きは掛けない」に精密化 (sub-01 で viewKey 0 がポスト用に文書を読む挙動を残した結果と整合させた)。(2) §4.1 Scene ビュー節に、ルック表示中は TAA・フロクセル・SSAO・SSR もカメラの CameraPostFx に従うことを明記。(3) `LookOverride` に `fxRevision` を追加 (試しの文書の中身が変わったら呼び出し側が進める契約)、`FxStackLibrary` の置き場所は Renderer 層 (`RenderResources::fxStacks` が所有。D3D 型なし)。(4) sub-05 に対象数の出所 (viewKey 別) と Undo 後の未保存の扱い、sub-07 にポストのサムネイルの描画経路の注意、sub-09 に RT 併用の確認を追記
- 2026-12-07 (coder SELF_EVAL sub-10 round 1): §4.1 スキン節に、スキン版のキャッシュを別ファイルにすること、予約 semantic の違反をどこで検出するかを追記 (どちらも実装の詳細を仕様へ写しただけで、挙動は変わらない)
