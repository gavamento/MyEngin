# sub-07: ポスト共通 CB の拡張と標準ポスト 12 本

- 依存: sub-05
- 状態: 差し戻し (ユーザー判断: Halftone 黒版。M109h = f3b2edb5 の上に追加修正)
- 往復: 0

## やること
spec §4.2「MyEnginePostFrame」と §4.3「標準シェーダー集 (ポスト)」。

1. `MyEnginePostFrame` (b0) を 16 → 48 バイトに末尾拡張: `gTime` (= `viewFrameIndex / 60`)、`gFrameIndex`、`gNearZ`、`gFarZ`、`gOrtho`、pad
   - C++ の構造体 (`ProjectEffectRunner::EnginePostCB`) を正本にし、`ProjectPostCommon.hlsli` を写しにする。`Resolve` が受けている `RenderView` から値を詰める
   - SelfTest で include を実際にコンパイルし、D3DReflect のオフセットを `offsetof` と照合 (AGENTS 4.3)
   - 既存の `MyTint.post` / `CrtScanline.post` とプロジェクトの既存 post が無改造でコンパイルできる
2. 標準ポスト 12 本をエンジンの `assets\shaders\` 直下に置く (spec §4.3 の表の短名・既定の挿入点・主な Properties)。各ファイル先頭に用途と注意のコメント
   - 輪郭線は深度のみ (`gSceneDepth` + `gNearZ` / `gFarZ` / `gOrtho` で線形化)。深度 SRV が無い経路 (null) では何もしない (入力をそのまま返す)
   - フィルムグレインは `gTime` / `gFrameIndex` 由来のハッシュノイズ (乱数 API を使わない。同じ gTime なら同じ絵)
   - 色空間: トーンマップ後に置くものは LDR (表示空間) 前提で書く。トーンマップ前のものは HDR リニア前提
3. `LookLibrary` に 12 本を登録 (表示名・説明は StrId で日英、既定の挿入点、カテゴリ)
4. **ポストのサムネイル**: 見本の小さなシーン (球と床など、既存のプレビュー用の描画) を、その 1 パスだけの `LookOverride` で描いた画像をカードと行に出す。生成は既存のサムネイルと同じく描画フェーズで遅延・キャッシュ
   - (sub-04 round 1 で判明) 今の `AssetPreviewCache` は専用の RenderSystem で `cameraOverride` 付き・viewKey 0・`enablePostFx = false` で描いている。このままでは `LookOverride` は効かない (cameraOverride の viewKey 0 は look を無視する規則、ポストは HDR 配管が要る)。ポストのサムネイルは次のどちらかで描き、選んだ方を実装メモへ書く: (A) プレビュー専用の RenderSystem で `enablePostFx = true`、見本シーンに一時のカメラエンティティを置き、cameraOverride なし・viewKey 0 で `look` を渡す (sub-04 で通した経路。TAA・自動露出の履歴は使わない) (B) 同じ専用 RenderSystem で cameraOverride + viewKey 1..3 + `look.sourceCamera` = 一時カメラ (履歴の枠はその RenderSystem 専用なので他ビューと混ざらない)。推奨 A (履歴が要らない静止画で、sub-04 の経路をそのまま使える)。FilmGrain のように gTime で変わる効果はサムネイルでは固定の時刻で撮る
5. SelfTest

## やらないこと (このサブでは)
- 表面の標準シェーダー (sub-08)
- マスクを直接読む予約テクスチャ

## 触る場所 (planner の見立て)
- `assets/shaders/ProjectPostCommon.hlsli`、新規 `assets/shaders/Std*.post.hlsl` (+ `.meta` は既存の生成規則に従う)
- `src/Engine/Renderer/PostFx/ProjectEffectRunner.h/.cpp` (EnginePostCB と詰める所)、`PostProcess.cpp` (view の受け渡し)
- `LookLibrary` (sub-05)、`AssetPreviewCache` (ポストのサムネイル)
- `src/Engine/Core/Localization/LocalizationTable.inl`
- docs: `docs/project-shaders-tex2d-defaults.md` と同じ場所にポスト作者向けの定数の説明を足すかは sub-09 でまとめてもよい

## 受け入れ条件 (このサブ)
1. `MyEnginePostFrame` の C++ と HLSL のオフセット・サイズが一致 — SelfTest (リフレクション照合)
2. gTime = viewFrameIndex/60、gNearZ / gFarZ / gOrtho がカメラの値 — SelfTest
3. 既存の post シェーダー (エンジンの見本 + 一時のプロジェクト post) が無改造でコンパイルできる — SelfTest
4. 12 本すべてコンパイルが通り Properties がパースできる — SelfTest
5. 効果の性質テスト (WARP、決まった入力画像): Grayscale (_Amount 1, _Sepia 0) で r=g=b / HueShift の反転で 1-x / Pixelate でブロック内一定 / Posterize の値が _Levels 段 / FilmGrain が gTime で変わり同じ gTime で一致 / Outline が深度の段差に線を出し平面には出さない / 残りは入力と違う絵になりマゼンタでない — SelfTest
6. ライブラリのカードにポストのサムネイルが出る — スクショ (一時プローブ)
5b. (sub-05 round 2 から) ライブラリのカードは今、説明をツールチップにしか出していない (`LookWindow.cpp` の DrawCards)。spec §4.1「カード = サムネイル・名前・説明」に合わせ、名前の下に説明を薄い色 (TextDim) で 1〜2 行出す (長ければ省略記号、全文はツールチップ)。標準の表面カード (sub-08) にも同じ部品が効く
6b. (ユーザーの追加依頼) 標準ポスト 12 本それぞれを適用した見た目を、sub-05 実装メモの「撮影手順」で撮る (同じ見本シーン・同じカメラ。グループ付きの例として Outline を G1 で 1 枚追加)。画像パスの一覧を実装メモへ (Drive へ入れるのは司会) — スクショ
7. 新規 UI 文字列が日英そろう — `tools\check_rules.ps1`
8. 既存の絵・replay が変わらない — `--selftest-full` + `tools\replay_verify.bat`

## 検証コマンド
- ビルド (Debug / Release)
- `bin\x64\Debug\Editor.exe --selftest` → `--selftest-full`
- `tools\check_rules.ps1`
- `tools\replay_verify.bat`

## 追加修正 (round 3、ユーザー判断 2026-12-08: StdHalftone に黒版を足す)

sub-07 は M109h (f3b2edb5) でコミット済み。その上に追加のコミットで直す。spec §4.3 の表 (StdHalftone) と §7 の決定 B が正本。

### やること
1. `assets/shaders/StdHalftone.post.hlsl` の既定 (`_Monochrome = 0`) を **色版 + 黒版 (K) の 2 版**にする
   - マスの色は今と同じく格子のマス中心で 1 回読む (版ごとに自分の格子のマス中心で読む)
   - 黒版: `K = 1 − max(r, g, b)`。点の面積 ∝ K (半径は今の `HalftoneDot` と同じく面積から求める)。格子は **`_Angle + 30°`** (色版と別の角度。定数はシェーダー内に名前付きで置き、理由をコメントに 1 行 = 同じ角度だと点が重なってモアレの代わりに潰れる)
   - 色版: インク = `色 / max(r, g, b)` (K を取り除いた色。今の 0.85 正規化は廃止)。点の面積 ∝ 彩度 `1 − min/max` (灰色は色版の点が出ず黒版だけになる)
   - 重ね: 紙 (今の 0.95) に色版を乗算 → 黒版を乗算 (減法混色)。どちらの版も AA は今の smoothstep のまま
   - 今の「`1 − sqrt(lum)` で暗部を持ち上げる」は廃止 (暗さは黒版が担う)
   - `_Monochrome = 1` は輝度だけの黒版 1 枚 (面積 ∝ `1 − 輝度`、格子は `_Angle`)。今の Mono1 の絵と同等でよい
   - 先頭コメントを新しい作りに書き直す (RGB → CMYK の K と同じ考え方であること、出典は一般的な印刷の変換式で「記憶による」と明記してよい)
2. `LocalizationTable.inl` の `Look_StdHalftoneDesc` (日英) を新しい作りに合わせる (例「白い紙に色の網点と黒の網点を重ね、印刷物のように見せます」)。**sub-08 が同じファイルを触るので、sub-08 のコミット後の master から作業すること**。`LookLibraryStandard.cpp` は触らない
3. `StandardPostSelfTest.cpp` の性質テストを更新

### 受け入れ条件 (追加修正)
1. 色相が残る: 純色の赤 (1, 0, 0) の入力では、紙でない画素の色相が赤 (R が最大) で、黒版の点が出ない (K = 0)。暗い赤 (0.3, 0, 0) の入力では、赤い画素と黒に近い画素の両方があり、平均の輝度が純色の赤より低い — SelfTest (WARP)
2. 暗さが残る: 黒 (0, 0, 0) の入力では画面のほぼ全体が黒に近い (平均輝度 < 0.1)。白 (1, 1, 1) では紙 (0.95) に近い。灰色 (0.5, 0.5, 0.5) では彩度のある画素が出ない (r ≈ g ≈ b) — SelfTest
3. 黒版は別の角度の格子: `_Angle = 0` のとき、色版だけが出る入力 (純色の赤) と黒版だけが出る入力 (灰色) で、点の並びの向きが違うことを確かめる (例: 点の中心を求め、色版は x 軸に平行な列に並び、黒版は 30° 傾いた列に並ぶ。測り方は coder が選び実装メモへ) — SelfTest
4. 決定的: 同じ入力・同じ値で 2 回描いてビット一致 (乱数 API・時間を使わない) — SelfTest
5. 既定値のまま flow_game (暗いシーン) で絵として成り立つ: 暗い壁・背景は暗いまま (round 2 の淡いラベンダーへ持ち上がらない)、箱の水色・球の橙・床の青みの色相が読め、物の形が読める — 既定値の撮り直し `d07_StdHalftone_default.png` と `v07_StdHalftone_Mono1.png` (round 2 と同じ手順、Runtime.exe Release --warp 960x540 --frames 30 --shot-frame 24 --no-fxaa)、ライブラリのカードと行のサムネイル (Editor + 一時プローブ、日本語) を撮り、全部を開いて目視の結果を 1 枚 1 行で実装メモへ。画像の置き場所は scratchpad の `std_post3\`
6. 既存の性質テスト (入力と違う・マゼンタでない) と DSL / cbuffer の照合が通る。`--selftest-full` (既知の modalsynth / terminalconpty 以外 PASS)、`tools\check_rules.ps1` 0 error、`tools\replay_verify.bat` PASS
7. 新規・変更の UI 文字列が日英そろう — `tools\check_rules.ps1`

### コミット件名候補
"M109h: ハーフトーンに黒版を足す (色版 + K の 2 版、暗さと色相を両方残す)" (英字は司会がコミット順に振り直す)

## 実装メモ (coder が追記)

SELF_EVAL: sub-07 (round 1)
実装:
  - assets/shaders/ProjectPostCommon.hlsli — MyEnginePostFrame (b0) を 16 → 48 バイトに末尾拡張 (gTime / gFrameIndex / gNearZ / gFarZ / gOrtho / gPostFramePad)。既存の宣言順・名前は不変
  - src/Engine/Renderer/PostFx/ProjectEffectRunner.h/.cpp — EnginePostCB (正本、48 バイト、static_assert) を private から namespace 直下へ出し、PostFrameParams {viewFrameIndex, nearZ, farZ, ortho}、MakePostFrameParams(const RenderView&)、MakeEnginePostCB(w, h, frame) を追加。RunPasses の末尾に `const PostFrameParams& frame = {}` (既定引数 = 既存の呼び出しは無改造)。エンジン CB の詰めを MakeEnginePostCB 経由に
  - src/Engine/Renderer/PostFx/PostProcess.cpp:Resolve — MakePostFrameParams(view) を作り、BeforeTonemap / AfterTonemap 両方の RunPasses へ渡す
  - assets/shaders/Std{Pixelate,Posterize,Dither,Grayscale,Outline,Sharpen,Halftone,Kuwahara,LensDistortion,RadialBlur,HueShift,FilmGrain}.post.hlsl + .meta (新規 24 ファイル、guid はランダム 16 桁) — 先頭に用途と注意のコメント、Properties DSL つき。色空間: LensDistortion / RadialBlur だけ BeforeTonemap (HDR リニア)、残り 10 本は AfterTonemap (LDR)
  - src/Editor/Windows/Look/LookLibraryStandard.cpp — 12 本を LookLibraryItem (表示名・説明の StrId、カテゴリ、既定の挿入点) として登録
  - src/Engine/Core/Localization/LocalizationTable.inl — Look_Std<名前> / Look_Std<名前>Desc の 24 本 (日英)
  - src/Editor/Asset/AssetPreviewCache.h/.cpp — GetOrRequestPostScene / RenderPostScene (ポストのサムネイル、方式 A)。専用 postPreviewRender_ (enablePostFx = true) + postRt_ (UNORM + 深度 SRV)
  - src/Editor/Windows/Look/LookWindow.cpp:DrawLibrary — (4) ポストのカードにサムネイル (GetOrRequestPostScene)。(5b) カードの名前の下に説明を TextDim で 2 行まで (EllipsizeWrapped = 二分探索で "..." 省略、全文はツールチップ)。カード幅を「複製して自作にする」ボタン幅まで広げて列数を計算、ポップアップの既定サイズを 640x520 に
  - src/Engine/Renderer/PostFx/StandardPostSelfTest.h/.cpp (新規) + src/Editor/SelfTest/SelfTestSuites.cpp 登録 "standardpost" (Fast) — 下の検証欄の内容
技術解説:
  - 技術: 定数バッファの「C++ 構造体が正本、HLSL は写し」+ D3DReflect 照合 — EnginePostCB (float 12 個 = 48 バイト) の各メンバーのオフセットを offsetof で、HLSL cbuffer MyEnginePostFrame の StartOffset を D3DReflect で取り、SelfTest が 1 つずつ突き合わせる (サイズも)。HLSL の cbuffer は 16 バイト境界のレジスタに詰められ、`float gOrtho; float3 gPostFramePad;` は同じレジスタ (32..48) に収まる。末尾追加だけなので既存の *.post.hlsl は b0 の先頭 4 語しか読まず無改造で通る。SelfTest はリフレクション用の小さな HLSL を D3D_COMPILE_STANDARD_FILE_INCLUDE で engine\assets\shaders の下にあるものとして include 解決させている (pSourceName のフォルダ基準)
  - 技術: ポストの時計 = viewFrameIndex / 60 — サーフェスの gTime (ForwardPath) と同じ出所。sim の tick ではなく viewKey 別の描画通番。Edit 中も進み、決定的撮影 (frame 数固定) では再現し、sim の状態へは入らない (spec §2 の裁定)。viewKey 0 は通番が進まない (RenderSystem 末尾の `++viewSerial_` は viewKey 1..3 だけ) ので、サムネイルでは gTime = 0 固定 = FilmGrain も毎回同じ絵
  - 技術: 輪郭線 (StdOutline) = 線形深度の 2 階差分 — 深度バッファ値 d を線形深度 z へ (透視 z = n·f / (f − d(f − n))、正射影 z = n + d(f − n))。左右・上下の隣 (±_Thickness px) との 2 階差分を「平面なら 0」になる量にして z で割り、しきい値と比べる。透視では画面上で線形なのは 1/z なので `|z/zl + z/zr − 2|`、正射影は z が線形なので `|zl + zr − 2z| / z`。1 階差分 (隣との差) だと、床のように傾いた平面が遠くで常に線になる。相対量なので _DepthThreshold が距離に依らない。smoothstep(th, 2th) で縁を軽く丸める。深度 SRV が無い経路は t1 が未バインド (D3D11 は 0 を返し GetDimensions が 0) → `w == 0` で入力をそのまま返す。却下案: 色の Sobel (模様・影でも線が出る = 仕様は深度のみ)、1 階差分 (上記)
  - 技術: StdDither = Bayer 8x8 を整数ビット演算で生成 — 添字 = (a0,y0,a1,y1,a2,y2) を上位から並べたもの (a = x ^ y)。テーブルを持たず時間にも依らない。(c·(L−1) + しきい値) の floor で量子化。仕様の "Bayer 4x4/8x8" のうち 8x8 だけを実装 (差分欄)
  - 技術: StdFilmGrain = PCG 系の整数ハッシュ — uint3(セル x, セル y, floor(gTime·24)) を混ぜて 0..1 にし、−0.5 して _Intensity を掛ける。乱数 API を使わず、同じ gTime なら同じ絵 (決定性)。粒は 1 秒に 24 回入れ替わる。gFrameIndex は使わない (gTime と同じ情報)
  - 技術: StdHalftone = 回した格子 + セル中心サンプル — 画素を角度で回して frac(q)−0.5 のセル内座標を取り、暗さの平方根に比例する半径の円で抜く。色は画素ではなく「セル中心 (回転を戻した座標)」で 1 回サンプルするので 1 つの点は 1 色。_Monochrome=0 は R/G/B を 15 度ずつ違う角度の格子で別々に描く。StdKuwahara = 4 象限 (各 (R+1)^2) の輝度分散が最小の象限の平均色 (R ≤ 6 に制限、1 画素最大 4×49 サンプル。重いので先頭コメントに明記)
  - 技術: ポストのサムネイル = 方式 A (spec が推奨) — AssetPreviewCache に専用の RenderSystem (postPreviewRender_、enablePostFx = true) と postRt_ (R8G8B8A8_UNORM、深度付き) を持つ。見本のシーン (床・赤い球・青い箱・太陽・カメラ 1 台) を tempScene_ に作り、FrameTarget.look に LookOverride {hasPostFx = true (ブルームと FXAA は切る), fxStack = 1 行だけの FxStackAsset, fxRevision = ++postRevision_, isTrial} を載せて **cameraOverride なし・viewKey 0** で描く。シーンのカメラを使うので sub-04 で通した経路そのまま。viewKey 0 = TAA・自動露出・モーションブラーの履歴を持たない。出力は UNORM RT (トーンマップが OETF まで書く。表面のサムネイルの _SRGB RT とは逆。_SRGB にすると二重変換)、背景色は HDR 経路が「authored 色 = sRGB」をリニアへ直すので sRGB の値で渡す。深度 SRV (target.depthSRV = postRt_.DepthSRV()) を渡すので輪郭線も動く。結果は既存と同じくエントリ保持テクスチャへ CopyResource。却下案 B (cameraOverride + viewKey 1..3): 履歴の枠・viewKey の割り当てを気にする必要が出るだけで、静止画には利点がない
  - コード: ProjectEffectRunner.cpp:MakePostFrameParams / MakeEnginePostCB — view.viewFrameIndex / view.nearZ / view.farZ / view.proj._44 (正射影は _44 != 0。RenderSystem のカリングと同じ判定、view に ortho 欄を足さない) → PostFrameParams → 48 バイトの EnginePostCB。RunPasses 内のパスごとの CB 更新 1 か所だけが呼ぶ
        const PostFrameParams postFrame = MakePostFrameParams(view);   // PostProcess::Resolve
        ... runner->RunPasses(..., groupMaskSRV, postFrame);           // Before / After の 2 か所
  - コード: AssetPreviewCache::RenderPostScene — GetOrRequestPostScene (キー "<post:名前>"、スタンプ = シェーダーファイルの更新時刻 + 1) → 既存の Touch → OnRenderViews (描画フェーズ、1 フレーム最大 2 件) → RenderOne の先頭の分岐 → RenderPostScene。ライブラリのカードが毎フレーム GetOrRequestPostScene を呼び、未生成なら null (アイコン表示)、生成後に SRV
        look.hasPostFx = true; look.postFx.bloomOn = false; look.postFx.fxaaOn = false;
        look.fxStack = &doc; look.fxRevision = ++postRevision_; look.isTrial = true;
        target.look = &look;  postPreviewRender_.Render(world, ..., target, /*cameraOverride*/ nullptr, nullptr);
  - コード: LookWindow.cpp:EllipsizeWrapped — 幅 width で折り返した高さが maxLines 行に収まる最大の UTF-8 文字数を二分探索し、"..." を付ける (ImGui::CalcTextSize の wrap_width 版で測る。日英どちらでも同じ)。カードごと毎フレーム呼ぶが標準 12 + 自作の数だけで軽い
  - コード: StandardPostSelfTest.cpp — Fixture が WARP で 32x32 の RGBA8 を入力に、ProjectEffectRunner::RunPasses の AfterTonemap 経路 (最終パスは外部 dst へ) を 1 パス実行して ReadbackRgba8 で読む。Outline は R32_FLOAT の深度テクスチャを自作して渡す (段差・透視の平面・正射影の段差と平面・深度なし)。DSL と実 cbuffer の突き合わせ: 12 本それぞれを D3DCompile → D3DReflect し、ParseProperties が付けた cbOffset と MyEnginePerEffect の変数の StartOffset が一致するか確認 (食い違うと値が別の変数に入る静かな誤動作になるため)
  - 前提・落とし穴: (1) EnginePostCB は C++ が正本。HLSL 側 (ProjectPostCommon.hlsli) と順序・サイズを変えるときは同時に。SelfTest が offsetof と照合する。(2) gTime は sim へ入れない (描画通番由来)。ForwardPath / DeferredPath のサーフェスの gTime と同じ時計なので、Game ビューの比較 (clockViewKey) でポストも揃う。(3) Properties の cbuffer は DSL の宣言順 = HLSL の宣言順で書くこと (float4 を後ろに回すなど順序を変えるとパック位置がずれる。SelfTest が検出する)。(4) 深度を読むポスト (Outline) は depthSRV が null だと何もしない。Game ビュー / Runtime / ルックのサムネイルは渡している。(5) AfterTonemap の 10 本は LDR 前提なので BeforeTonemap に置くと値の意味が変わる (ライブラリの既定の挿入点が守る)。(6) サムネイル用の見本材質 3 つは RegisterAnonymous の固定キー (名前ハッシュ空間の外)。(7) viewKey 0 のポストのサムネイルは履歴を持たないので、TAA や自動露出を使うポストは対象外 (標準 12 本には無い)
仕様との差分:
  - [逸脱] 「ライブラリのカードと行にサムネイルを出す」のうち行 (左の一覧の行) には出していない — sub-05 の行は表面でもテキストのみで、行にサムネイルを足す設計がまだ無い。カードだけ (受け入れ 6 はカードのみ)
  - [逸脱] StdDither は Bayer 8x8 のみ (4x4 の切替なし) — spec の表は _Levels, _Scale だけで切替の Property が無い。8x8 の方が階調が細かい
  - [追加] PostFrameParams / MakePostFrameParams / MakeEnginePostCB と RunPasses の末尾引数 — view をそのまま渡すより Renderer 層の純データ (テストが組める) にした。既存の呼び出し (SelfTest 含む) は既定引数で無改造
  - [追加] StdFilmGrain は gFrameIndex を使わない — gTime の 24 Hz 刻みで足りるため (gFrameIndex は b0 に載っているので作者は使える)
  - [追加] LookWindow のカードの幅計算と、ポップアップの既定サイズを 620x420 → 640x520 — 標準 12 本が並ぶと「複製して自作にする」ボタンが 104px を超えて次のカードに重なり、5 列目が欠けたため (sub-05 では標準が空で顕在化していなかった)
  - [追加] 見本のサムネイルの背景色は表面のサムネイルより明るい中間色 (sRGB 0.42/0.45/0.52) — 暗い背景だと輪郭線 (黒) が見えない
  - [追加] 説明の 2 行表示で、日本語の折り返しが句読点で行頭になることがある (ImGui の既定の折り返しで禁則処理はしない) — 見た目の nit
検証:
  - tools\gen_project_files.ps1 → Engine.vcxproj に新規 2 ファイルを追加
  - MSBuild Debug|x64 / Release|x64 (sln /m) → どちらもエラー 0・警告 0 (自分の変更分)
  - MYE_SELFTEST_ONLY=standardpost Editor.exe --selftest (Debug) → ALL PASS (約 430 ms)。内訳: リフレクション照合 10 オフセット + サイズ / PostFrameParams・CB の値 (90/60 = 1.5、近遠・ortho) と GPU へ届いた値の読み戻し (色 96/64/128/255) / 既存 MyTint・CrtScanline・project_post_blit・magenta・一時プロジェクト post (LegacyUser) がコンパイルでき描いて従来どおり / 標準 12 本のコンパイル・Properties パース・DSL と cbuffer のオフセット一致 / 効果の性質: Grayscale r=g=b、セピアの色味、HueShift の反転 1−x と恒等、Pixelate 4px ブロック内一定、Posterize が 4 段 (0/85/170/255)、FilmGrain が gTime で変わり同じ gTime で一致、Outline (段差の両側に線・遠い所は入力のまま・透視の平面に線なし・深度なしは入力のまま・正射影の段差に線/平面に線なし)、残り 6 本 (Dither/Sharpen/Halftone/Kuwahara/LensDistortion/RadialBlur) は入力と違い過半数がマゼンタでない
  - Editor.exe --selftest-full (Debug、最終ビルド) → 153 suites 中 2 FAIL = modalsynth / terminalconpty (台帳の既知 FAIL、範囲外)。standardpost / look / projecteffectrunner / fxstack / surfaceoverride / surfaceoverriderender は PASS
  - tools\check_rules.ps1 → 0 error (72 warn は既存)。途中で規則 16-a (LookWindow.cpp に生の ID3D11ShaderResourceView*) が出たので auto* に直した
  - MYE_REPLAY_JOBS=3 tools\replay_verify.bat → 全 24 ジョブ PASS (17 シーン + jobs A/B + compute A/B + タイムトラベル + 規則)、384 秒
  - 6b 撮影: Runtime.exe (Release) --warp --no-audio --font-embedded --width 960 --height 540 --frames 30 --shot-frame 24 --no-fxaa、一時シーン _lookprobe.* (flow_game 複製 + CameraPostFx.fxStack)。目視 (読んだ画像): 基準 / Outline (黒線が箱と球の縁に出る) / Outline G1 (黄色の線が Player と Ball の縁だけ) / Halftone / LensDistortion (床が樽型に膨らむ) / Dither / FilmGrain / Kuwahara / RadialBlur。それ以外 (Pixelate / Posterize / Grayscale / Sharpen / HueShift) は撮影のみ (ファイルは存在し Runtime は exit 0、画像は未読)
  - 6 / 5b 撮影: Editor.exe (Release) + 一時プローブ (scratchpad の add_probe7.py。MYE_LOOK_PROBE=post_en / post_ja で frame 12 にライブラリ (ポスト) を開く)。目視: 英日どちらも標準タブにポストのカードがサムネイル + 名前 + 説明 2 行 (省略記号) + 複製ボタンで並ぶ。Outline のカードに黒線が出る (背景を明るくした後)。プローブは remove_probe.py で撮影後に外し、_lookprobe.* も削除。git status で一時物が無いことを確認
  - 未実施 / 未確認: (a) ライブラリの「行」へのサムネイル (差分参照)。(b) 実機の目視は Release の Editor 起動のスクショのみ (Debug の描画・Deferred での標準ポストの見た目は未撮影。replay_verify は標準ポストを使わない)。(c) 日本語の説明の折り返し位置は句読点が行頭に来る場合あり
自己採点 (1-5):
  仕様適合: 4 — 受け入れ 1〜7 を満たす。行へのサムネイル・Bayer 4x4 切替は差分に明記して未実装
  正しさ: 4 — WARP での性質テスト・リフレクション照合・replay_verify・実画面で確認。Debug / Deferred 経路での標準ポストの実画面は未撮影、Pixelate 他 5 枚の画像は未読
  コード品質: 4 — 責務は PostFrameParams (Renderer 層の純データ) / AssetPreviewCache (Editor) に分離。RenderPostScene はサーフェスのサムネイルと CopyResource の定型を重複して持つ (共通化は範囲外と判断)
  テスト: 4 — 受け入れ 1〜5 を自動化。サムネイル (Editor 側) と 5b の表示は自動テストなしでスクショのみ
不安・質問:
  - 標準ポストの既定値の強さ (例: Halftone の既定は暗い flow_game だと黒に近くなる、RadialBlur 12 サンプルは縞が見える) は私の判断。調整するなら sub-09 か reviewer の指摘で
  - ライブラリの「行」へのサムネイルを別サブで足すか、仕様から外すか (差分 1 件目) の判断をお願いします
  - 日本語の説明の禁則処理 (行頭の句読点) は ImGui 側の制約。直すならこのサブでなく別件
触ったファイル:
  - assets/shaders/ProjectPostCommon.hlsli
  - assets/shaders/Std{Pixelate,Posterize,Dither,Grayscale,Outline,Sharpen,Halftone,Kuwahara,LensDistortion,RadialBlur,HueShift,FilmGrain}.post.hlsl および同名 .hlsl.meta (24 ファイル)
  - src/Engine/Renderer/PostFx/ProjectEffectRunner.h / ProjectEffectRunner.cpp / PostProcess.cpp
  - src/Engine/Renderer/PostFx/StandardPostSelfTest.h / StandardPostSelfTest.cpp (新規)
  - src/Editor/SelfTest/SelfTestSuites.cpp
  - src/Editor/Asset/AssetPreviewCache.h / AssetPreviewCache.cpp
  - src/Editor/Windows/Look/LookLibraryStandard.cpp / LookWindow.cpp
  - src/Engine/Core/Localization/LocalizationTable.inl
  - (生成物 = ステージ対象外にするなら除外。ただしリポジトリはコミット済みなので通常は含める) build/Engine.vcxproj / build/Engine.vcxproj.filters (gen_project_files の出力)
申し送り:
  - 標準ポスト撮影 (6b) の画像 (C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\std_post\ 、値はファイル名に入れた。--frames 30 --shot-frame 24 --no-fxaa、Forward):
    00_base.png (基準) / 01_StdPixelate_PixelSize8.png / 02_StdPosterize_Levels3.png / 03_StdDither_Levels3_Scale2.png / 04_StdGrayscale_default.png (Amount 1, Sepia 0) / 04b_StdGrayscale_Sepia1.png / 05_StdOutline_default.png (黒、太さ 1、しきい値 0.05) / 05b_StdOutline_G1_Thick2.png (グループ 1 = Player と Ball に RenderGroup mask 1、黄色、太さ 2) / 06_StdSharpen_Amount2.png / 07_StdHalftone_default.png / 08_StdKuwahara_Radius4.png / 09_StdLensDistortion_0.5.png (BeforeTonemap) / 10_StdRadialBlur_0.3.png (BeforeTonemap) / 11_StdHueShift_Hue120.png / 11b_StdHueShift_Invert.png / 12_StdFilmGrain_0.3.png
    ライブラリ窓 (ポストのカード、サムネイル + 説明): lib_post_en.png / lib_post_ja.png (同じフォルダ)。撮影スクリプト: scratchpad\std_cap.py (drive_cap.py の cases 差し替え。出力は std_post\)、プローブ: add_probe7.py / remove_probe.py
  - 標準ポストの短名と既定の挿入点は LookLibraryStandard.cpp の AddPost の表。sub-08 は同じ作りで AddSurface を足すとよい (カードの説明 5b は表面にも効く)。表面のカードのサムネイルは既存の GetOrRequestSurfaceSphere
  - ProjectEffectRunner::RunPasses の新引数 PostFrameParams はポスト以外の呼び出し元 (Compute 等) に影響なし。PostProcess::Resolve の 2 か所だけが渡す
  - build/Engine.vcxproj は gen_project_files で 2 ファイル分増えた (StandardPostSelfTest.cpp/.h)
  - 既知で範囲外: selftest-full の modalsynth / terminalconpty FAIL、D3D「Sampler Slot 8/9」警告

SELF_EVAL: sub-07 (round 2)
実装:
  - #1: assets/shaders/StdHalftone.post.hlsl — 既定 (_Monochrome = 0) を「1 版」に作り直し。マス中心 (回転を戻した座標) の色を 1 回読み、白に近い紙 (0.95) の上に、その色 (最大成分を 0.85 に正規化 = 暗いシーンでも色相が沈まない) のインクの点を描く。点の大きさは暗さ = 1 − sqrt(輝度) (暗部が全面ベタにならないよう持ち上げ)。R/G/B 別の 2 値の格子は廃止。_Monochrome = 1 は輝度だけの白地に黒点 (同じ暗さの式)。先頭コメントも更新
  - #2: assets/shaders/StdRadialBlur.post.hlsl — サンプル位置 t = (k + jitter) / n、jitter = interleaved gradient noise (frac(52.98 · frac(dot(SV_Position.xy, (0.0671, 0.00584)))))。乱数 API・時間なし。_Samples の既定 12 → 20。重さ (1 画素あたり _Samples 回) を先頭コメントに記載
  - #3: src/Editor/Windows/Look/LookWindow.cpp:DrawRowList — 各行の先頭 (チェックボックスの右) に行の高さ (GetFrameHeight) の正方形サムネイル。表面は GetOrRequestSurfaceSphere、ポストは GetOrRequestPostScene (行の挿入点)。未生成の間は ICON_FA_CUBE / PALETTE。値は既定のまま。src/Editor/Asset/AssetPreviewCache.cpp — ポストのサムネイルのキャッシュキーに挿入点を足した (同じシェーダーを別の挿入点の行とカードで引いても絵が混ざらない / 作り直しの取り合いにならない)
  - #4: src/Editor/Windows/Look/LookWindow.cpp — EllipsizeWrapped を WrapDescription に置換。ImGui の折り返しをやめ自前で行分割 (UTF-8 の 1 文字ずつ CalcTextSize)。次の文字が行頭禁則 (、。，．」』）)】！？ー・,.!?:;) なら幅を超えても前の行の末尾にぶら下げる。英語は直前の空白で折る。maxLines 超過は最後の行を "..." で省略 (UTF-8 境界で削る)。描画は TextUnformatted のみ (PushTextWrapPos 不要)
  - #5: 撮影をやり直し (下の検証欄)。画像は全部開いて目視 (12 本は一覧表が複数枚で縮小した画像を含む)
技術解説 (round 1 からの差分):
  - 技術: ハーフトーンを「減法混色の 3 版」から「紙 + 1 版 (マス中心の色のインク)」へ — round 1 は各チャンネルを別格子で 0/1 に塗り分けていたので、各点が純 R/G/B になり、暗いと 3 チャンネルとも大半が 0 = 砂嵐だった。1 版にすると 1 つの点は 1 つの色相を持ち、マスの中の見た目は「大きさ」で明暗を、「色」で色相を表す印刷物になる。暗部の持ち上げ (sqrt) と最大成分の正規化 (0.85 / max(rgb)) は、暗い flow_game で全面ベタ + 暗色インク (= 紙の白が見えず形が潰れる) になるのを避ける判断で、色の正確さより形と色相の読みやすさを優先 (写実的な印刷の再現は目的でない)。却下案: CMY 減法混色の 3 版 (点の重なりで暗部に色が出るが、格子角と位置合わせで複雑になり、既定の暗いシーンで色相の保証が難しい)、紙を黒にして明るい点 (加算) にする案 (「印刷物」でなくなる)
  - 技術: 放射ブラーの段消し = 画素ごとの決定的ジッタ — interleaved gradient noise (Jimenez 2014、画素座標だけで決まる 0..1 の低食い違い系列) をサンプル位置 k/n に足す。画素ごとに位相が違うので、同じ点が一定の間隔で複製される (段) 代わりに高周波の粒になり、目は平均する。乱数 API・時間・フレーム番号を使わないので決定的 (同じ入力 = 同じ絵)。サンプル数だけを増やす案は未検証だが、重さが比例して増えるうえ段が間隔として残るため却下
  - 技術: 日本語の行頭禁則 (ぶら下げ) を含む自前の折り返し — 文字ごとの幅を足して行を作り、次の文字が行頭禁則文字なら「溢れてもその行に置く」(ぶら下げ)。行末禁則 (「(」を行末に置かない) と追い出しは未対応 (基本の行頭禁則だけ、の指示どおり)。ASCII の語は直前の空白で折る
  - コード: LookWindow.cpp:DrawRowList — 行ごとに Dummy(side, side) で場所を取り、ImDrawList::AddImage で貼る (ImGui::Image でなく DrawList なのはカードと同じ作りにして TextureID の扱いを揃えるため)。1 行ごとに GetOrRequest* を呼ぶ (キャッシュ済みなら map 参照のみ、未生成は OnRenderViews が 1 フレーム 2 件まで)
        auto* thumb = env.preview == nullptr ? nullptr
                      : isSurface ? env.preview->GetOrRequestSurfaceSphere(*env.ctx, e.shader)
                                  : env.preview->GetOrRequestPostScene(*env.ctx, e.shader, e.insertion);
  - 前提・落とし穴: 行のサムネイルは行の値を反映しない (既定値の絵)。シェーダーのホットリロードで作り直される (更新時刻がスタンプ)。ポストのサムネイルのキーが (名前, 挿入点) になったので、同じシェーダーを Before / After 両方で使うと 2 枚生成される
仕様との差分:
  - [逸脱 → 解消] 行のサムネイルを実装 (round 1 の [逸脱] 1 件目)。Bayer 8x8 のみは planner が了承済み
  - [追加] StdRadialBlur の _Samples 既定 12 → 20 (指示の 16〜24 の範囲)
  - [追加] StdHalftone の既定の見た目の定数 (紙 0.95、インクの最大成分 0.85、暗さ = 1 − sqrt(輝度)) は私の選択
  - [未実装] 行末禁則と追い出し (指示は行頭禁則だけ)
検証:
  - MSBuild Debug|x64 / Release|x64 → エラー 0・警告 0
  - Editor.exe --selftest-full (Debug、最終ビルド) → 153 suites 中 2 FAIL = modalsynth / terminalconpty (既知・範囲外)。standardpost / look は PASS
  - tools\check_rules.ps1 → 0 error
  - MYE_REPLAY_JOBS=3 tools\replay_verify.bat → PASS (全ジョブ。最終ビルドで再実行)
  - 目視 (既定値のまま 12 枚、scratchpad\std_post2\、Runtime.exe Release --warp 960x540 --frames 30 --shot-frame 24 --no-fxaa、flow_game 複製):
      d01_StdPixelate_default.png — 6px のブロックで階段状。形は読める (OK)
      d02_StdPosterize_default.png — 4 段。背景が黒、壁が濃い青・水色の縁で強いが形は読める (OK、暗部が潰れるのは段数の性質)
      d03_StdDither_default.png — 4 段のディザ。細かい点で壁と床の明暗が出る (OK)
      d04_StdGrayscale_default.png — 完全なグレー。球・箱が灰色 (OK)
      d05_StdOutline_default.png — 箱・球・壁の縁に黒の細線。床の面には線なし (OK)
      d06_StdSharpen_default.png — 基準とほぼ同じで縁がわずかにくっきり (OK、既定 0.8 は控えめ)
      d07_StdHalftone_default.png — 白い紙に色相つきの点。壁・床・影・箱 (水色)・球 (橙) の形と色相が読める。全体は淡い (指摘 #1 の期待を満たす)
      d08_StdKuwahara_default.png — 基準とほぼ同じ (半径 3 では平面が多く差が小さい) (OK、効果は微小)
      d09_StdLensDistortion_default.png — 手前の壁が樽型に膨らむ (OK)
      d10_StdRadialBlur_default.png — 球が連続した滑らかなぼけで、複製の段が消えた (指摘 #2 の期待を満たす)
      d11_StdHueShift_default.png — 60 度回転。床が紫、球が緑 (OK)
      d12_StdFilmGrain_default.png — 全面に細かい粒 (OK)
    値つき: v07_StdHalftone_Mono1.png / v10_StdRadialBlur_0.3.png (同じフォルダ、撮影のみ) と、round 1 の std_post\ の 16 枚は round 1 のコードの絵 (Halftone / RadialBlur は古い) なので差し替え対象
  - 目視 (窓、Editor Release + 一時プローブ): win_rows_en.png / win_rows_ja.png — 表面 3 行 (灰色の球) とポスト 3 行 (MyTint / StdHalftone / StdOutline が見本の絵) の先頭に 22px 前後のサムネイルが並ぶ (表面は球、ポストは見本シーン)。win_post_ja.png (ja 版のみ撮り直し) — カードの説明で「少ない色数でも、」と句読点が行末にぶら下がり行頭に来ない。Halftone のカードのサムネイルも白い紙 + 色つきの点に変わった。プローブ・一時シーンは撮影後に remove_probe.py で外し、git status で一時物なしを確認
  - 未実施 / 未確認: Deferred / Debug の実画面での標準ポスト、Halftone の既定値の好み (淡く見える)
自己採点 (1-5):
  仕様適合: 4 — 指摘 5 件に対応。行末禁則は未対応 (指示外)
  正しさ: 4 — 12 枚と窓を全部目視、selftest-full / replay / check_rules 通過。Deferred の標準ポストは未撮影
  コード品質: 4 — WrapDescription は自前の約 60 行で責務は 1 つ。サムネイル生成の定型の重複は round 1 のまま
  テスト: 4 — 既存の性質テストは Halftone / RadialBlur の新しい式でも通る (入力と違う・マゼンタでない)。見た目の品質基準 (淡い・段なし) は自動化せず目視のみ
不安・質問:
  - Halftone の既定は暗いシーンでは全体が淡い紫に持ち上がる。「物の形と色相が読める」を優先した結果なので、もっと暗さを残したければ sqrt の持ち上げを弱める (planner の判断)
触ったファイル (round 1 + 2):
  - assets/shaders/ProjectPostCommon.hlsli
  - assets/shaders/Std{Pixelate,Posterize,Dither,Grayscale,Outline,Sharpen,Halftone,Kuwahara,LensDistortion,RadialBlur,HueShift,FilmGrain}.post.hlsl と同名 .hlsl.meta (24 ファイル)
  - src/Engine/Renderer/PostFx/ProjectEffectRunner.h / ProjectEffectRunner.cpp / PostProcess.cpp
  - src/Engine/Renderer/PostFx/StandardPostSelfTest.h / StandardPostSelfTest.cpp (新規)
  - src/Editor/SelfTest/SelfTestSuites.cpp
  - src/Editor/Asset/AssetPreviewCache.h / AssetPreviewCache.cpp
  - src/Editor/Windows/Look/LookLibraryStandard.cpp / LookWindow.cpp
  - src/Engine/Core/Localization/LocalizationTable.inl
  - plans/m109-look-window/sub-07.md (実装メモ節のみ)
  - (gen_project_files の出力) build/Engine.vcxproj / build/Engine.vcxproj.filters
申し送り:
  - 画像 (すべて C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\ 以下)
    既定値 12 枚 + 値つき 2 枚 (round 2、最新): std_post2\d01_StdPixelate_default.png … d12_StdFilmGrain_default.png (d01 Pixelate / d02 Posterize / d03 Dither / d04 Grayscale / d05 Outline / d06 Sharpen / d07 Halftone / d08 Kuwahara / d09 LensDistortion / d10 RadialBlur / d11 HueShift / d12 FilmGrain)、std_post2\v07_StdHalftone_Mono1.png、std_post2\v10_StdRadialBlur_0.3.png
    窓: std_post2\win_rows_en.png / win_rows_ja.png (行のサムネイル)、std_post2\win_post_ja.png (カード + 説明、禁則)
    round 1 の値つき 16 枚 std_post\ のうち Halftone (07) と RadialBlur (10) は旧コードの絵。それ以外 (00_base, 01〜06, 08, 09, 11, 11b, 12, 05b Outline G1) は有効。Drive へは std_post2\ の d07 / d10 / v07 / v10 と窓の 3 枚で差し替えるとよい
  - 撮影スクリプト: scratchpad\std_cap2.py (既定値 + 値つき、出力 std_post2\)、プローブ add_probe7.py + 本文の追記 (rows モード) は remove_probe.py で撤去済み

## フィードバック履歴
- round 1: VERDICT REWORK (must 3 / should 1 / nit 1)。CB 拡張・リフレクション照合・性質テスト・サムネイル (方式 A)・カードの説明は良い。planner が std_post の未読 5 枚 (Pixelate / Posterize / Grayscale / Sharpen / HueShift) と Halftone / RadialBlur / lib_post_ja を開いて確認
  - must 1: StdHalftone の既定 (`_Monochrome = 0`) が、R/G/B を各チャネル 0/1 の点で描くので、彩度の高い虹色のノイズになり、暗いシーンではほぼ黒 (07_StdHalftone_default.png、ライブラリのサムネイルも同じ)。既定のままで「網点の印刷物」に見えること: 色は保ち (例: マスの中心の色で点を塗る 1 版、または紙の色の上に CMY の減法混色)、純色 R/G/B の 2 値は既定にしない。暗いシーンでも物の形と色相が読めること。方式は coder が選び、実装メモに理由
  - must 2: StdRadialBlur の 12 サンプルで、球が離散的な複製として段に見える (10_StdRadialBlur_0.3.png)。画素ごとに決定的なずらし (interleaved gradient noise など、乱数 API・時間を使わない) をサンプル位置に足して段を消し、既定のサンプル数も見直す (16〜24 目安、重さを先頭コメントへ)
  - must 3: 一覧の行のサムネイル ([逸脱] 1 件目への回答)。仕様 (§4.3) は「表面の行は球、ポストの行は見本の絵」で、sub-05 でも抜けていた。左の一覧の各行の先頭に小さなサムネイル (行の高さに合わせた正方形、20〜24 px 目安) を出す。中身は既定値で描いたもの (`GetOrRequestSurfaceSphere` / `GetOrRequestPostScene` をそのまま使う。行ごとの値の反映はしない)。未生成の間はアイコン
  - should 4: カードの説明 2 行で、句読点 (「、」「。」など) が行頭に来る (lib_post_ja.png の「、規則的な点」)。`EllipsizeWrapped` は自前の計算なので、行頭に来る禁則文字を前の行の末尾へぶら下げる処理を足す (日本語の基本的な行頭禁則だけでよい)
  - nit 5: 撮影画像は全部開いて目視すること (round 1 は 5 枚が未読)。round 2 では 12 本すべてを**既定値のまま**でも 1 枚ずつ撮り (今の名前付きの値の撮影に加えて)、目視の結果を 1 行ずつ実装メモへ
  - 了承: Bayer 8×8 のみ (spec の表を直した)、PostFrameParams と RunPasses の末尾引数、FilmGrain が gFrameIndex を使わない、カード幅とポップアップの既定サイズの変更、サムネイルの背景色、ポストのサムネイルの gTime = 0 固定
- round 2: VERDICT OK。must 1〜3・should 4 を planner が画像で確認 (d07 / v10 / win_rows_ja / win_post_ja)。Halftone は 1 版になり虹色ノイズが消え形と色相が読める。RadialBlur は IGN のずらしで段が消えた。行の先頭にサムネイル (表面は球、ポストは見本の絵)。カードの説明は「、」が行末にぶら下がる。nit: Halftone の既定は暗いシーンが淡いラベンダーへ持ち上がる — 今のまま (A) と裁定し、別案 (B: 黒版を足す / C: 持ち上げを弱める / D: 正規化をやめる) を spec §7 に `[ユーザーに聞ける]` で残した。行末禁則・追い出しは不要 (指示どおり)。件名 "M109h: ポストの時間・深度定数と標準ポストシェーダー集"
- 追加修正 (round 3 扱い): ユーザー判断 (2026-12-08) で StdHalftone の既定を B (黒版を足す) に変更。上の「追加修正」節の受け入れ 1〜7 で判定する (planner)
