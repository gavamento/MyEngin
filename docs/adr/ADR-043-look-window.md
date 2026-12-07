# ADR-043: ルック窓 — fxstack v2 を「カメラのルック」とし、表面は派生マテリアル、物単位は描画グループと Custom Depth 方式のマスクで持つ

- 状態: 実装済み (M109a〜j、2026-12-08)。Runtime での見え方はこのマイルストーンの撮影で確認済み。実ウィンドウでの手動確認は [docs/test_checklists.md](../test_checklists.md) の「M109」
- 関連: [ADR-007](ADR-007-dual-render-path.md) (Forward / Deferred の二系統)、[ADR-042](ADR-042-shading-models-and-clustered-forward.md) (シェーディングモデル。上書き中は効かない)、M78 (プロジェクトポスト、`.fxstack.json`)、M79 (プロジェクトサーフェス)
- 番号: TypeId 102 (`RenderGroupComponent`、`kComponentNoHash`) / `kSimSnapshotVersion` は **82 のまま** / `MYE_API_VERSION` は 37 のまま (ABI 変更なし) / check_rules に新しい規則は無い (規則 9 の照合表に `MYE_MAX_BONES` を 2 行足しただけ) / 生 D3D 型の許可リスト (規則 16) への追加なし

## 背景

見た目を変える手段が 3 か所に散っており、試すたびに本物のデータを書き換えるしかなかった。

- 組み込みポスト = カメラの `CameraPostFxComponent` を Inspector で直接編集する (戻すには値を覚えておく)。
- 自作ポスト = `*.fxstack.json` を編集して**ファイルへ保存しないと絵に出ない** (描画は更新時刻で読み直す)。
- 表面 = マテリアル 1 枚ずつの `.mat.json` を書き換える。「シーン全体をトゥーンにしたら」を見るには全マテリアルを書き換えるしかない。

達成したいのは、エンジンを再ビルドせず、元の設定を壊さずに、見た目を**試して・比べて・決める**こと。
ルック窓 1 つに組み込みポスト・ポスト・表面を並べ、Game ビューに即座に出し (試し)、気に入ったら適用 (Undo 可・未保存印)、保存でシーンと一緒に書く。かけ先は全体 / タグ / 描画グループ。標準シェーダー集 (表面 9 本・ポスト 12 本) を同梱する。保存したルックは Runtime でも同じに出る。

## 決定

1. **fxstack v2 を「カメラのルック」とする。**
   - 組み込みポスト = カメラの `CameraPostFxComponent` (シーン)。ポストと表面の上書き = カメラが参照する `*.fxstack.json` を v2 に拡張して持つ。Unity の Volume + Volume Profile アセットと同じ形で、表面の上書きは「そのカメラで見たときに効く」。
   - v2 は `kind: "surface"` の行 (`scope` = all / tag / group、`tag`、`group`、`inheritBase`、`includeCustomSurface`、`forceTransparent`、`boundsPadding`、`doubleSided`、`properties`) と、post 行の `group` / `maskDilatePx` を足す。version 1 はそのまま読め、書き出しは常に 2。未知の `kind` は `rawJson` で保持して書き戻す (消さない)。範囲外の値は WARN + 無効行 (描かない・消さない)。空・重複の `id` は読み込み時に `<shader短名>#n` を振る (スクリプトの `CameraFxState` が id を鍵にするため)。
   - 却下: (a) シーン最上位に `look` 節を新設 — シーン文書に「シーン設定」の置き場が無く、Undo (fileId 単位) と Runtime のローダに新しい経路が要る。(b) 新アセット `.look.json` — fxstack とほぼ同じ物が 2 種類並ぶ。
2. **表面の上書きは派生マテリアル方式。**
   - アイテム収集時に (上書き行, 元マテリアル) の組ごとに匿名マテリアルを `MaterialLibrary::RegisterAnonymous` へ作り、`item.material` を差し替える。M79 のサーフェス経路は `MaterialLibrary` の横テーブルを鍵に動くので、Forward / Deferred (光パス後のフォワード段) / CSM 影 / 速度が**無改造で**通る。Unity URP Render Objects の Override Mode = Shader (元マテリアルの同名プロパティを引き継ぐ) と同じ意味。
   - 鍵は `DerivedSurfaceKey(viewKey, 文書の識別値, 行 id のハッシュ, 元マテリアル ID)` の連鎖ハッシュ (ポインタ・走査順を使わない)。指紋 (properties を名前順に並べて畳んだもの + 元 `Material` の memcmp) が変わったときだけ作り直す。収集の直後に、その viewKey でこの描画に触られなかった派生を捨てる。
   - `_BaseColor` / `_MainTex` / `_NormalMap` は、上書きのシェーダーに同名の Properties があれば元マテリアルから引き継ぐ。`_BaseColor` へ入れるのは `SrgbToLinear(baseColor)` を 1 回だけ (Properties の Color は生値で CB へ詰められるので二重変換しない)。
   - 範囲の解決は純関数 (`ResolveSurfaceOverride`)。後の行が勝つ。元が自作サーフェス (草・水面) の物は既定で除外 (行ごとの `includeCustomSurface` で含められる)。
   - 却下: パス側に「上書きシェーダー」引数を足す — Forward / Deferred / 影 / 速度の 4 経路すべてに手を入れることになる。
   - 制限: 上書き中の物はシェーディングモデル (ADR-042) が効かない (作者のシェーダーが光の式を持つ)。Deferred では GBuffer の外で描かれるので SSAO / SSR / デカール / RT 受光が掛からない (M79 と同じ。[docs/surface-shaders-deferred-limits.md](../surface-shaders-deferred-limits.md))。
3. **描画グループ (`RenderGroupComponent`、TypeId 102、`kComponentNoHash`)。**
   - 「選んだ物」に表面・ポストをかける手段。エンティティごとに 8 ビット (グループ 1〜8)、実効値は自分と祖先の OR (`Tags::EffectiveMask` と同じ走り方)。Unity URP の Rendering Layers (Renderer ごとの描画専用ビット) と同じ考え方。グループは物 (シーン) 側に保存されるので、アセットがシーンを指す逆向き参照にならない。
   - 既存の `TagComponent` は代用しない: タグは hash 対象で、見た目のための付け外しが WorldHash を変える。タグは「読むだけ」の範囲指定としてだけ使う。
   - `kSimSnapshotVersion` は 82 のまま。World 節はアーキタイプごとに (型 ID 列・要素サイズ・カラム生バイト) を書く形式で、新しい型を持つ物が居なければ 1 バイトも変わらない。持つ blob を旧版が読むと `World::SnapshotRead` の型 ID・要素サイズ検査で明示的に拒否される (誤読しない)。M101 の `CameraOwnerComponent` (TypeId 101) と同じ扱い。
   - `mask` は `uint32_t` (仕様の `uint8_t + reserved[3]` から変更): リフレクションに UInt8 の欄型が無く、足すとスクリプトのホスト・コード生成・JSON・C# 側の分岐へ波及するため。意味があるのは下位 8 ビット。
   - 存在の門: 収集ループは、グループ範囲の行が有効で、かつ `RenderGroups::AnyInWorld` のときだけ祖先を辿る。
4. **ポストの物単位は Custom Depth 方式のマスク。**
   - UE の Custom Depth / Stencil と同じく、グループ付きの物だけを専用のマスク (グループ別 8 チャネル = MRT 2 枚) と専用深度へ**非ジッタの VP** で描き、合成時にシーン深度と比べて隠れた部分を落とす。ユーザーのポストシェーダーは書き換えない: `ProjectEffectRunner` がグループ付きパスを一時バッファへ描き、`lerp(入力, 効果, 広げたマスク)` で合成する。
   - 順序は「見えている画素の判定 → 深度ごとの膨張 (`maskDilatePx`、最大値フィルタ 横 → 縦) → 広げた画素の深度判定」。広げた先の画素に「広げ元の専用深度 (近傍で一番近いもの)」を持たせるので、縁の外へは広がるが**手前の別の物の上へは広がらない**。
   - 深度の比較は線形視深度 + 許容幅 (0.4% × 視深度 + 2 mm)。TAA のジッタがあるビューだけシーン深度の 3x3 近傍の最大と比べる (主描画の深度が半画素揺れるのを吸収し、マスクの縁を揺らさない。代償は遮蔽物の縁へ最大 1 画素のしみ出し)。ジッタ無しは同じ画素と比べ、しみ出し 0。
   - グループ付きの有効なパスがあるビューだけマスクパスを走らせる (無ければ何も触らない = 既定の絵はビット一致)。
   - 却下: 主パス全系 (Forward / Deferred / instanced / skinned / terrain) にステンシル書き込みを足す — 侵襲的で、TAA のジッタで半画素揺れる深度とも揃えにくい。半透明・頂点変位の反映は対象外。
5. **ポストの時計は描画通番 (`viewFrameIndex / 60`)。**
   - `MyEnginePostFrame` (b0) を 16 → 48 バイトに末尾追加 (`gTime` / `gFrameIndex` / `gNearZ` / `gFarZ` / `gOrtho`)。既存の `*.post.hlsl` は無改造で通る。サーフェスの時計と同じ。決定的撮影 (frame == tick) で再現し、sim へは入らない。
   - 却下: 固定 Tick 由来の時間 — Edit モードで tick は進まず、試している最中にフィルムグレインやスクロールが止まる。
6. **比較は Game ビューの分割で、左に viewKey 1 を借りる。**
   - 比較 ON の間 Game ビューは 2 回描く: 左 = 適用中 (`look = null`、viewKey 1)、右 = 試し (`look = 試し`、viewKey 3)。画像は分割線の x で UV 範囲を割って貼る (合成パスは無い)。左右の時計は `FrameTarget::clockViewKey` で右 (Game ビュー側) の通番に揃える (左を先に描く)。
   - viewKey 1 はエディタでは `renderSceneToBackbuffer = false` で空いている (Runtime は viewKey 1 をバックバッファに使う)。`EngineContext::renderSceneToBackbuffer` が true のときは比較を WARN して止める。履歴 (TAA・自動露出・フロクセル) は viewKey ごとの枠で、描画通番の連続判定により左右が互いの履歴を汚さない。
   - 却下: (a) viewKey を 5 枠に増やす — 7 か所以上の固定配列とループを触る横断変更。(b) 履歴なし (viewKey 0) で描く — TAA・自動露出が片側だけ効かず不公平。(c) 2 枚並べ — 画が半分になり構図が比べにくい。
7. **試し・適用・保存の流れ。**
   - 試し = ルック窓だけが持つ「適用中の全文コピー」(`LookSession::trial_`)。窓の操作は試しだけを変え、`LookOverride` として Game ビューへ渡る。Undo に積まない。
   - 適用 = **Undo エントリ 1 個**: カメラのエンティティ (CameraPostFx と fxStack 参照) の before/after と、fxstack 文書の before/after (`UndoDocOp`、`Kind::FxStack`) を 1 つの記録に添える。エンティティが変わらず文書だけが変わっても push され serial が進む = 既存の `IsSceneDirty` がそのまま立つ。
   - 文書は `FxStackLibrary` (Renderer 層、`RenderResources::fxStacks` が所有、D3D 型なし) がメモリ上で持つ。dirty のものは描画がメモリを読み、clean のものはファイルの更新時刻で読み直す。保存 = `EditorApp::SaveCurrentScene` が先に未保存の fxstack を全部書き、1 つでも失敗したらシーンを書かない。
   - 新規 fxstack は適用時に GUID (パスハッシュ) だけ取って `Reserve` し、`.meta` は保存で本体を書いた直後に書く (適用だけして Undo した孤児 `.meta` を残さない)。パスは `<シーンのフォルダ>\<シーン名>.fxstack.json` (未保存シーンは `<assetsRoot>\Look.fxstack.json`、名前を付けて保存で付け替え)。パスハッシュ GUID は名前が空くと同じ値が再び出るので、`NewFxStackPath` は GUID の使用中判定も行う。
   - Play 中は試しと比較はできる。適用・保存は押せない (Play 中のシーン編集は停止で捨てられる)。
   - 却下: 適用の度に fxstack ファイルを即書きする — Undo と二重管理になり、「保存せず閉じたのに fxstack だけ変わっている」が起きる。
8. **Scene ビュー注入の方針変更 (M78 §4.1 #5 の条件付き変更)。**
   - 従来: Scene ビュー (`CameraOverride`) ではプロジェクトのポスト・fxstack を注入しない (「エディタ視界は不変」)。
   - 変更: **既定は従来どおり出さない。Scene ビューの切替「ルックを表示」(`EditorSettings::lookInSceneView`) が ON で、表示モードが Lit のときだけ**、ルック対象カメラのルック (ルック窓が開いていて試しがあれば試し) を Scene ビューにも出す。`ProjectFxStackPolicy.h` の `ShouldInjectProjectFxStack` / `EffectiveFxStack` に `lookRequested` (= `FrameTarget::look` が非 null) を足し、cameraOverride でも look があれば注入する。ルック表示中の Scene ビューは TAA・フロクセル・SSAO・SSR の判定もカメラの CameraPostFx に従う (モーションブラーは従来どおり 0 固定)。
   - 既定 OFF の根拠: (1) M78 で決めた「エディタ視界は不変」を、既に fxstack を使う既存プロジェクト (例: Water の浮世絵ポスト) で黙って変えない。(2) レンズ歪み・ピクセル化・桑原のような全画面の変形は編集の邪魔で、歪みはクリック位置 (元形のピッキング) と見た目をずらす。(3) 既存の Scene ビュー系 SelfTest / golden がビット一致のまま。
   - **`CameraFxState` (スクリプトの上書き) を消してよいビューの規則**: `ResolvePost` は各ビューの描画後に「このフレームで見なかったパス」の上書きを消す。同じカメラを複数ビュー (Game 通常・比較の左・試し・Scene ビューのルック表示) で並行して描くと、パスを消した試しの文書のビューが適用中のパスの上書きを消してしまう。そこで**消してよいのは「適用中の文書を、ルックの重ね無し (`look = null`) で描くシーンカメラのビュー」だけ** (`f.fxMayErase = look == nullptr && cameraOverride == nullptr`)。ルックのビューは読むだけで、状態の鍵は常に「カメラが今参照している適用中の fxStack ID」にする。変異試験で固定済み (`fxMayErase = true` にすると SelfTest が FAIL)。
   - 同じ位置付けの前例: Unity の Scene ビューの Effects 切替、UE のビューポートの Show > Post Processing (既定値は記憶による・未確認なので根拠にしない)。
9. **スキンメッシュのサーフェス (生成エントリのスキン版)。**
   - M79 は「スキン + サーフェス未対応」で、WARN して従来のスキン経路で描いていた。ユーザー判断で M109 に含めた。生成エントリ (`MyEngineSurfaceEntries.hlsli`) にスキン版 (色 / 速度 / 影) を足す: `BLENDINDICES` / `BLENDWEIGHT` を**別引数**で受け、`skin = Σ_{i<4} weight_i · bone_i` を作り、**`gWorld = mul(skin, gMyeWorld)`** を代入してから作者の `VSMain` を呼ぶ。作者の `VSIn` / `VSMain` は変えなくてよく、`mul(pos, gWorld)` がそのままスキン後のワールド位置になる。法線も同じ行列で回る (既存スキンと同じ近似)。重みの合計が 1e-4 以下なら単位行列 (既存スキンシェーダーと同じ逃げ)。
   - ルックの上書きに限らず、個別マテリアルに `*.surface` を付けたスキンメッシュも描ける。入力レイアウトは semantic → `MeshVertex` の固定オフセット表 (M79) に 2 行足しただけで、作者の `VSIn` が POSITION だけでもボーンが化けない。ボーンパレットは予約 CB `MyEngineBones` (配列長 `MYE_MAX_BONES` = `kMaxBones` = 128。規則 9 の照合表に追加)。
   - スキン版エントリは、そのシェーダーを最初にスキンメッシュで使うときに遅延コンパイルする (使わないプロジェクトの起動時間を増やさない)。バイトコードキャッシュは本体とは別のファイル (本体の blob 数の判定を変えない)。失敗したらそのアイテムだけマゼンタ + ERROR 1 回。
   - 制限 (既存スキンと同じ v1): 速度の前フレームは「今のパレット × 前の World」。シャドウアトラス (局所ライトの影) は従来のスキン深度で描き、変位を反映しない。
   - 却下: 作者に `VSIn` へボーンを書かせる (既存の作者シェーダー全部と標準シェーダーにスキン専用の書き方を強いる)、CPU スキニング (既存経路と式が二重になり性能も落ちる)。
10. **標準シェーダー集はエンジンの `assets\shaders` 直下に置く。**
    - `Std*.surface.hlsl` 9 本 / `Std*.post.hlsl` 12 本。プロジェクトのシェーダールートはエンジン側を名前で引けるので、新規プロジェクトにも写さずに使える。窓では読み取り専用で、「複製して自作にする」でプロジェクトの `assets\shaders\<名前>` へ一意名で写し、行のシェーダーを写しへ差し替える (値は保つ)。一覧は Editor 層の C++ 表 (`LookLibraryStandard.cpp`)、名前と説明は `LocalizationTable.inl` の StrId。Properties の表示名は DSL の既存規約どおり英語。既存の見本 (`ToonFlat` / `MyTint` / `CrtScanline` / `SpriteFx` / `GrassField` / `WaterGerstner`) は変えない。

## 公式情報の出典

- Unity URP Render Objects (Override Mode: None / Material / Shader — Shader は元マテリアルのプロパティを保つ): https://docs.unity3d.com/Packages/com.unity.render-pipelines.universal@16.0/manual/renderer-features/renderer-feature-render-objects.html
- Unity HDRP Look Dev (Split-screen と分割ギズモ、Side by side): https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.5/manual/look-dev-reference
- Unity URP Rendering Layers (Renderer ごとの描画専用マスク): https://docs.unity3d.com/Manual/urp/features/rendering-layers-introduction.html
- UE Post Process Materials / Custom Depth Stencil (物単位マスク): https://dev.epicgames.com/documentation/en-us/unreal-engine/post-process-materials-in-unreal-engine

## 制限 (初版)

- 組み込みポストは全体のみ (並べ替え・物単位化しない)。物単位にできるのは自作・標準のポストと表面。
- ポストの物単位: 半透明は対象外。マスクは頂点変位を反映しない (メッシュの形)。TAA のジッタがあるビューは遮蔽物の縁へ最大 1 画素しみ出す。`depthSRV` が無いビューは深度比較なし。
- 表面の上書き: Deferred では SSAO / SSR / デカール / RT 受光が掛からない (RT を ON にしたシーンで落ちないことは確認したが、RT の受光が上書きした物に正しく掛かることは求めない)。インスタンス run から外れる。Sprite2D・地形・水面・パーティクルには効かない。局所ライトの影 (シャドウアトラス) は変位を反映しない。スキンの速度は v1 制限。
- Scene ビューでの左右比較はしない (比較は Game ビューだけ)。スクリプトからのグループ・上書き操作は無い (ABI 変更なし)。試した組み合わせの名前付き保存・プリセットは後回し。
- ルック窓は fxstack のファイル名を窓に出す。他のシーンが同じ fxstack を共有していれば、保存はそれらにも効く。

## 検証

SelfTest: `fxstack` / `surfaceoverride` / `surfaceoverriderender` / `groupmask` / `groupmaskrender` / `surfaceskin` / `look` / `standardpost` / `standardsurface` / `simsnapshot` ほか。既定の絵 (ルック無し) のビット一致は `--selftest-full` の既存 golden と `tools\replay_verify.bat` で確認する。実ウィンドウの手動確認は [docs/test_checklists.md](../test_checklists.md) の「M109」。
