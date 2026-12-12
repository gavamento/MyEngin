# sub-07: フォントアセット + UITextStyle + 共通組版 + SDF + テストフォント + fingerprint

- 依存: なし
- 状態: OK (commit b8362c21)
- 往復: 1

## やること
spec 4.1「B. 文字」のうち、フォント指定 (8) と SDF (14) と「sim と描画の組版を 1 本にする」土台。B の中で最も未知が大きいサブ (SDF の画質・生成時間、組版の一致、旧経路の tol 0)。縁取り等の書式はフィールドだけ作り、効かせるのは sub-08 以降。

1. **フォントアセット**: `AssetDatabase` の `ClassifyPath` で `.ttf` / `.ttc` を `AssetType::Font` に (`AssetDatabase.h:11-41`、cpp:62-153)。アセットブラウザの絞り込みに「フォント」(`AssetBrowserWindow.cpp:82-108`)。`.gitattributes` に `*.ttf binary` / `*.ttc binary` / `*.otf binary`。
2. **テストフォント**: `assets/ui/fonts/` に OFL 1.1 の TTF 1 本 + `OFL.txt` (条件は spec 4.2)。選んだフォントとサイズ・ライセンスを SELF_EVAL に。★`assets/fonts/` には置かない (既定フォントが変わって全 golden が動く)。
3. **UITextStyle** コンポーネント (NoHash + UiAux、末尾 TypeId)。フィールドは spec 4.1 B の全部を作る (効くのは font と richText 以外は後のサブ。既定値で旧経路と同じ位置・大きさ)。Inspector の列挙 (`kEnumFields` の overflow) と font の AssetRef ピッカー (Font で絞る)。
4. **フォントの読み込みの 1 本化**: 「フォント (既定 or アセット) → stbtt_fontinfo + 送り幅の出どころ」を引く小さな表 (例 `uitext::FontLibrary`、D3D 非依存、Engine/UI)。sim (Measure) と描画 (SDF アトラス) が同じ表を引く。アセットのフォントはファイルを 1 回読んで保持 (シーンのロード時か初回の計測時。内容が同じなら結果は同じ = 決定的)。読めなければ既定へ倒して WARN 1 行。
5. **導出送り幅** (spec D13): コードポイントごとに `ceil(adv × 1000 / (asc − desc + gap))` (整数のみ、cook の `UIFontMetricsCook.cpp` と同じ式) をメモ。フォントに無い文字は '?' の値。selftest: テストフォントの全コードポイントで cook の出力と一致。
6. **組版関数** (`uitext::` 新設、scalar、D3D 非依存): 入力 = UTF-8、書式、矩形幅・高さ、送り幅の出どころ。出力 = グリフ列 (cp, x, 行, 倍率, 色, 太字) + 幅・高さ・行数。改行規則は既存 `LayoutText` / `Measure` と同じ。このサブではリッチテキスト・太字・字間・行間・Auto Size・Overflow は「既定値なら何もしない」形で口だけ (後のサブが中身を入れる) — ただし**データ構造は run (書式の区間) を持てる形で設計**する (sub-10 のリッチテキストで作り直さない)。
7. **sim**: `uitext::Measure` の新しい多重定義 (UITextStyle がある要素) を組版関数で実装し、`UILayoutGroup.cpp:562-568` の preferred の分岐で使う。UITextStyle が無い要素は既存の Measure を 1 文字も変えずに通る。
8. **SDF アトラス** (`src/Engine/Renderer/Text/` 新設): フォントごと、R8_UNORM、オンデマンド (`stbtt_GetCodepointSDF` 系)、1024² から最大 4096²、シェルフパッカーは `FontGeometry.h:75-111` を再利用してよい。生成サイズ・spread は画質を見て決め SELF_EVAL に (目安 48 px / 6 px)。1 フレームあたりの焼き上限 (R3) を計測して決める。満杯は '?' + WARN 1 回。
9. **描画の新経路**: UIRenderer で、UITextStyle を持つ kind 1/2 の要素だけを組版関数 → SDF の四角形 → 新シェーダ (例 `assets/shaders/ui_sdf.hlsl`、`fwidth` でアンチエイリアス) で描く。旧経路のコードは触らない (分岐の追加だけ)。描画順 (sortOrder, order, index) とクリップ (シザー) は旧経路と同じ規則。バッチは PSO の切替で区切る。送り幅の出どころは spec 4.1 B (アセット = 導出表、既定 = 表が一致すれば表、無ければ実グリフ)。
10. **内蔵 8x8**: 既定フォントが内蔵 (`--font-embedded` / TTF 無し) のとき新経路はビットマップ・点サンプリングで描く (このサブでは書式なし)。`--font-embedded` は既定フォントだけを内蔵にし、**フォントアセットを指定した要素はそのフォントで描く**。
11. **fingerprint** (spec 4.2): `fontMetricsHash` (EngineLoop.cpp:834 / SimInit.cpp:265 / EngineLoop.cpp:1661 の 3 か所) に、フォントアセットの (正規化パス, バイト列) の FNV をパス昇順で畳む。フォントアセットが無ければ値は今と同じ。
12. **ショーケース `--ui-text-demo`** (`cache\ui_text_showcase.scene.json`、Runtime / Editor 共通、`--ui-demo` と同じ作り) の骨格: 背景・大見出し・既定フォントとテストフォントの対比・小さい文字と 12 倍の文字。見た目を作り込む (spec 4.3)。shot_verify に `ui_text` (960x540) を登録し golden を作る (CI で撮れるか確認。撮れなければ `ui_widgets` と同じくローカル限定にして理由を書く)。
13. Create > UI > Text / Button は UITextStyle 付きで作る (`CreateMenu.cpp`)。

## やらないこと (このサブでは)
- 太字・字間・行間・縁取り・影の効果 (sub-08)、Auto Size・Overflow (sub-09)、リッチテキストの解釈 (sub-10)。
- TextMesh (3D) と旧経路の SDF 化。カーニング。フォールバックフォント。

## 触る場所 (planner の見立て)
- `src/Engine/Core/Ecs/Components.h/.cpp` (UITextStyle の登録、UiAux)
- `src/Engine/Engine/UI/UITextMetrics.h/.cpp`、新規 `UITextShape.*` 等 (組版)、`UILayoutGroup.cpp:562-568`
- `src/Engine/Renderer/Text/FontAtlas.*` (読み込みの共有のため最小限。旧アトラスの挙動は変えない)、新規 `SdfFontAtlas.*`
- `src/Engine/Engine/UI/UIRenderer.cpp` (新経路の分岐。cpp:304-314 の EnsureText、cpp:381 の textScale、cpp:503-539 のバッチ)
- `assets/shaders/ui_sdf.hlsl` (新規)
- `src/Engine/Engine/Asset/AssetDatabase.*`、`src/Editor/Windows/Assets/AssetBrowserWindow.cpp`、`InspectorWindow.cpp`、`CreateMenu.cpp`
- `src/Engine/Engine/Loop/EngineLoop.cpp` / `SimInit.cpp` (fingerprint)、`src/Engine/Engine/Demo/` (ショーケース)、`EngineCli.cpp` / `EditorMain.cpp` / Runtime の CLI、`tools/shot_verify.bat`、`tests/golden/ui_text.png`
- `.gitattributes`、`assets/ui/fonts/` (新規)、`tools\gen_project_files.ps1`

## 受け入れ条件 (このサブ)
spec 5. の 21〜26, 30。
1. gold0 maxDiff 0、`ui_widgets` maxDiff 0。
2. 既定フォントとテストフォントで書体が変わる絵、`--font-embedded` でもアセット指定の要素はテストフォント。
3. fontScale 1 と 12 の拡大切り抜き (SDF の縁)。
4. sim と描画の一致の selftest (組版関数の出力を Measure 経由と描画経由で比較 — 描画側は組版の結果を取り出す口を作ってよい)。
5. 導出送り幅 == cook の selftest。
6. fingerprint の selftest (アセット無しで今と同値 / 1 バイト変えると変わる) + `tools\net_verify.bat` PASS。
7. `ui_text` golden の登録と Debug / Release の撮影が一致 (tol 以内)。
8. `replay_verify` PASS (既存ペアは不変のはず)。
9. SDF の焼きの計測値 (日本語 100 文字の初出フレームの時間) と UI 描画時間 (spec 4.4 の 3 倍以内) を SELF_EVAL に。
10. `check_rules` 0 error (規則 16: 新しい D3D 型は `src/Engine/Renderer/` の中だけ)、ビルド 0 警告。

## 検証コマンド
- ビルド Debug / Release (`/p:MyeWarnAsError=true`)、`pwsh tools\gen_project_files.ps1`
- `Editor.exe --selftest` (UI 系 + Font 系)
- `pwsh tools\check_rules.ps1`
- `tools\shot_verify.bat` (Release 要。golden_flow_title は `tools\build_managed.bat Release` を先に)
- `tools\replay_verify.bat` (`MYE_REPLAY_JOBS=3`)、`tools\net_verify.bat`
- `Runtime.exe --ui-text-demo --frames 6 --screenshot <path>` / `Editor.exe --ui-text-demo --screenshot`

## 実装メモ (coder が追記)

SELF_EVAL: sub-07 (round 1)

## 実装
- UITextStyle (TypeId 103、NoHash + UiAux、88 byte・暗黙パディング無し) を `Components.h/.cpp` に追加。ABI v37 / SimSnapshot v82 / .rep v9 / net v6 は不変。
- フォントアセット: `AssetType::Font` (.ttf/.ttc)、Inspector の font 欄ピッカー (`fname == "font"`)、アセットブラウザのフィルタ/アイコン、`Type_Font` 文字列、`.gitattributes` に `*.ttf/.ttc/.otf binary`。
- `UIFontLibrary` (`FontFace` / `FontLibrary` / `ComputeFontAssetsHash` / `NetFontFingerprint`)、`UITextShape` (sim と描画が共有する `Shape`、`Measure` / `ShapeStyled` / `ShapeForRender`)。
- Renderer 層に `SdfFontAtlas` (stb の SDF を CPU で焼く R8 アトラス)、`assets/shaders/ui_sdf.hlsl`、`UIRenderer` に新経路 (`PushStyledText` + `sdf` バッチ切替)。UITextStyle 無しの kind 1/2 は旧経路のまま。
- `UILayoutGroup::InputAxis` が UITextStyle 付き kind 1 では `uitext::Measure(..., style, ...)` を使う。
- net fingerprint: フォントアセットが無ければ今と同値、有れば (表, assets 配下の全 .ttf/.ttc の相対パス+バイト列) を畳む。`SimInit` が起動時に 1 回 `SetActiveFontAssetsHash`、3 箇所の入口照合が `NetFontFingerprint()`。
- Create > UI > Text / Button が UITextStyle を付けて生まれる。
- `--ui-text-demo` ショーケース (`BuildUiTextShowcaseScene`、`ShowcaseScenes.cpp` の表に 1 行)、`tests/golden/ui_text.png`、`tools/shot_verify.bat` に 33 枚目として登録 (CI でも撮る。赤くなったら `MYE_SHOT_SKIP_UI_TEXT` でローカル限定へ)。
- テスト: `UITextSelfTest.cpp` (新規、`RunUISelfTest` の末尾から呼ぶ)、AssetDatabaseSelfTest に Font の分類を追加。
- テストフォント `assets/ui/fonts/MPLUS1p-Regular.ttf` + `OFL.txt` (+ .meta)。出典・版・SHA-256・OFL の情報は「技術解説 > 前提・落とし穴」に記載。

## 技術解説

### 技術
- **共通組版関数 `uitext::Shape` (spec D14)**: sim の `Measure` と描画が同じ関数を同じ入力で呼ぶので、箱と文字がずれる余地がない。AdvanceSource (table / face の 2 ポインタ、virtual 無し) だけが差し替わり、sim は `SimAdvanceSource`、描画は `RenderAdvanceSource`。フォントアセット指定時は両者とも導出表。既定フォントは描画側も表があれば表 (= sim と同じ)、表が空なら実フォントから導出 (D14 の「実グリフ幅」の整数版)、内蔵 8x8 なら表か 800。
- **整数累積**: 送り幅 (行高 1000 分率) × 倍率 (1000 分率) を行ごとに整数で足し、`acc * lineScale / 1e6` で float へ 1 回だけ落とす。加算順・Debug/Release/CI に依らず同じビット。単位はキャンバス単位で、描画は結果を canvasScale 倍して px にするだけ (折返しをやり直さない) ので sim と描画が同じ数値の上で折る。
- **導出送り幅 (D13)**: `ceil(adv × 1000 / (asc − desc + gap))` を整数のみで計算 (UIFontMetricsCook と同式)。無い文字・BMP 外・制御文字は '?' の値、'?' も無ければ 800。上限 0xFFFE。BMP は uint16 メモ (0xFFFF = 未計算) で、走査せず引くだけなので順序は結果に影響しない。
- **SDF**: `stbtt_GetGlyphSDF` (焼き 48 px・spread 6・onedge 128・pixel_dist_scale 128/6) を CPU で焼き、R8_UNORM のシェルフパッカーに詰める。アトラスは 1024² から 4096² まで倍々で、拡張は CPU ミラーをそのまま新テクスチャへコピーするだけ (再焼きしない)。Render 1 回あたりの焼きは `kSdfBakePerFrame = 24` 個で、焼けていないグリフはその frame だけ飛ばす (次の frame で出る)。フォントに無い/BMP 外/アトラス満杯は '?' に置換 (満杯は WARN 1 回)。
- **シェーダ `ui_sdf.hlsl`**: VS と頂点レイアウトは `ui.hlsl` と同一なので既存の VB・`PushQuad` をそのまま使う。PS は `d = tex.r`、`w = 0.5 * length(float2(ddx(d), ddy(d)))`、`smoothstep(128/255 - w, 128/255 + w, d)` を alpha に掛ける。画面上のエッジ幅が距離場の勾配から自動で決まるので、倍率 1〜12 で同じコードがぼけも階段も出さない。LINEAR サンプラ + 既存の SrcAlpha ブレンド。
- **採らなかった案**: (a) 倍率ごとに FreeType 風ビットマップを焼く: 倍率ごとにアトラスが要り、12 倍で巨大化。(b) MSDF: 角は綺麗だが生成ツール/依存が増え、このサブの要求 (滑らか) は単色 SDF で満たせた。(c) `Measure` 内で毎回フォントを読み直す: FontLibrary がバイト列と失敗を 1 回だけ読んで覚える。

### コード
- `UIFontLibrary.h/.cpp`: `FontFace::LoadOwned/LoadBorrowed/Reset/Advance/HasGlyph`。`FontLibrary::Get(AssetID)` は `assetguid::ResolvePath` で guid→パス、読めない id も覚えて WARN 1 回 (null を返す = 呼び出し側が既定フォントへ倒す)。ホットリロードはしない (アトラスが同じバイト列を使うため)。メインスレッド専用。
- `UITextShape.cpp`: `Shape(ShapeInput, AdvanceSource, ShapedText&)` が行分割 (`\n` は常に改行、wrap かつ幅>0 なら幅を超える文字の直前、行頭の 1 文字は必ず置く、制御文字は幅 0、末尾の空行は数えない) → 整列 (9-grid) → グリフ位置 (行ごとのペン位置) を出す。規則は旧 `uitext::Measure` / `textlayout::LayoutText` と同一に写した。`Measure(utf8, fontScale, style, wrap, maxW)` は `ShapeStyled(..., SimAdvanceSource(style.font), thread_local scratch)`、描画は `ShapeForRender` (= `RenderAdvanceSource(style.font, defaultFace)`)。
- 要の抜粋 (整数累積):
  ```cpp
  acc += static_cast<int64_t>(advance.Advance(cp)) * run.scaleMilli; // 1000 分率 × 1000 分率
  ...
  line.width = static_cast<float>(acc) * lineScale / 1.0e6f;          // float への変換は 1 回だけ
  ```
- `SdfFontAtlas.cpp`: `Init` が '?' を先に焼く。`EnsureText(utf8, budget)` が未焼きを `Bake` (SDF を作る)、`UploadRegion` が矩形だけ `UpdateSubresource`、`Find(cp)` が置換/未焼き nullptr を返す。`Grow` は CPU ミラーのコピーで版 (`Version()`) を上げる。
- `UIRenderer.cpp`: フェーズ 1 (焼き) が styled 要素の文字を `SdfFor(...)->EnsureText` に流し、フェーズ 2 が kind 1/2 のラベルで `PushStyledText` を呼ぶ。バッチは `Batch::sdf` と SRV/サンプラで分かれ、描画ループが `ui` / `ui_sdf` プログラムを切り替える (ui_sdf が無効なら SDF 文字だけ描かない)。内蔵 8x8 のときは新経路でも FontAtlas のグリフ + POINT サンプリング、位置は共通組版 (`--font-embedded` でもフォントアセットを名指しした要素はテストフォントで描かれる)。
- `NetFontFingerprint()`: `ActiveFontAssetsHash()==0` なら `ActiveFontMetrics().Hash()` そのもの、そうでなければ `HashCombine(HashStr("mye.uitext.fontassets.v1", table), assetsHash)`。`ComputeFontAssetsHash` は assets 配下の .ttf/.ttc を小文字・`/` 区切りの相対パスで昇順に並べ (パス, サイズ, バイト列) を FNV で畳む。

### 前提・落とし穴
- **UiAux 必須**: UITextStyle に `kComponentUiAux` が無いと `IsUiOnlyEntity` が false になり UI が世界追従へ落ちる (テストで固定)。
- **RectTransform/UIElement を先に足す**: UITextStyle を足すとアーキタイプが動き、先に取った `UIElement*` が無効になる (Create メニューでもそう書いた)。
- **フォント差し替えは次の起動まで反映されない**。fingerprint の値も起動時に 1 回だけ。
- **CFF の .otf は非対応** (`stbtt` の glyf のみ)。.ttc は先頭フォント。
- **単位**: Shape はキャンバス単位。canvasScale を掛けるのは描画側 1 回だけ。ここで再度折ると sim とずれる。
- **焼きの遅延で最初の数 frame は欠ける**: golden は frame 10 で撮る (frame 3 だと欠ける)。
- **テストフォントの出典 (OFL §2 の再配布条件)**: M PLUS 1p Regular、version 1.062、Copyright 2016 The M+ Project Authors。URL = https://raw.githubusercontent.com/google/fonts/a24c920263576ec723d64c1b26f8afabb841601d/ofl/mplus1p/MPLUS1p-Regular.ttf (google/fonts commit a24c9202…、2022-07-29)。1,758,688 byte、SHA-256 `2f294ad496432b1608f070d310e3aa2adcf1de4af429f4901df97ec4bd361ed1`、TrueType glyf (ヘッダ 00 01 00 00)。ライセンスは SIL OFL 1.1 で、全文は `assets/ui/fonts/OFL.txt` (4389 byte、SHA-256 `da15da6b1496d4de18f97e2ad1b722ef8a1c121149c2c93b2cf7eac6ac27b35c`、"Copyright 2016 The M+ Project Authors.") に同梱。フォント自体は改変・名称変更していない。spec 4.2 の条件 (OFL、TrueType glyf、ASCII+かな+常用漢字相当、リポジトリ内) を満たす。

## 仕様との差分
- [追加] `kSdfBakePerFrame = 24` (provisional のまま確定): 1 frame の焼き上限。計測値は下の検証。
- [追加] fingerprint は `assets\fonts` だけでなく assets 配下の全 .ttf/.ttc (= `assets\ui\fonts` も) を対象にした。UITextStyle が名指しするフォントは assets\ui\fonts に置くため。
- [追加] `ShapeForRender` (描画の入口) を UITextShape に足した。UIRenderer が D3D 抜きで「Measure と同じ答えか」をテストできる境目にするため。
- [追加] `.gitattributes` に `*.ttf/.ttc/.otf binary`。改行変換でフォントが壊れ fingerprint が機械ごとに変わるのを防ぐ。
- [追加] Inspector のフォント欄ピッカーと D&D、`Type_Font` 文字列、AssetBrowser のフィルタ。「フォントアセットを指定できる」ために必要な最小の編集経路。
- [追加] Create > UI の Text と Button に UITextStyle を付与 (spec の Create メニュー項目)。Dropdown / Toggle などウィジェット工場の文字は旧経路のまま。
- [追加] ショーケースの日本語見本が使う漢字の被覆をテストで固定 (全常用漢字の被覆は検証していない = 代表のみ)。
- [未実装] 全 .otf (CFF) 対応、フォントのホットリロード、UITextStyle の outline / shadow / bold / autoSize / overflow / richText の描画 (フィールドだけ。後続サブ)、`ShapeStyled` の style 引数の使用 (後続サブが runs に畳む)。

## 検証
- Build: Debug/Release の Runtime は `/p:MyeWarnAsError=true` で 0 警告 0 エラー。Editor は両構成とも警告が 1 件のみ (`GameLiftFlowSelfTest` 由来の C4244、M107d の既知)、M111 由来 0 件。MyeWarnAsError 付きの Editor は既知の 1 件で失敗するため、MyeWarnAsError 無しで両構成をリンクして実行した。
- selftest (Debug、リポジトリルート、fast): total 134 suites, 1 failed。FAIL は `modalsynth` のみ (既知)。`ui` / `font` / `assetdatabase` / `localization` / `net` / `simsnapshot` / `ecs` は ALL PASS (UITextSelfTest の導出送り幅 == cook を全 0..10FFFF、Measure と ShapeForRender の一致 12 文字列 × 4 倍率 × 4 幅 × wrap × 3 フォント構成、fingerprint 3 種、被覆、サイズ 88、UI 専用扱い、を含む)。
- check_rules: 0 error (72 warning は既存、M111 のファイル由来 0)。
- shot_verify (Release): 33 枚すべて PASS。gold0 (ui_probe ×3、flow_title) と ui_widgets は maxDiff 0 (tol 0)。`ui_text` は Debug と Release の画像が maxDiff 0 で一致。
- replay_verify (MYE_REPLAY_JOBS=3): PASS (all 24 jobs, 404.3 s)。net_verify: PASS。
- 目視: `Runtime.exe --ui-text-demo` で既定フォント (8x8) とテストフォントが明確に別の書体で描かれる。`--font-embedded` でもフォントアセット指定の要素はテストフォント。fontScale 12 の "Ag" を 2 倍拡大した切り出しはエッジが滑らか、fontScale 4 / 6 も滑らか。fontScale 1 (960 px 幅で 5 px) は読めないが破綻はしない (ミップ無しの縮小で細い線が薄い)。Editor の Scene タブ (`--ui-text-demo --scene-view-ui`) でも板に SDF 文字が正しく載る。
- 計測 (WARP、Debug / Release): 日本語混在の約 100 グリフ (ショーケースの 101 グリフ) の焼きは Release で合計 81 ms (24 個で 12 ms ほど、漢字を含む frame は 25 ms)、Debug で 187 ms (frame あたり 25〜64 ms)。24 個/frame なので 5 frame で全て出る。UI 描画の CPU 時間は同じシーンで styled 0.34 ms / 旧経路 0.21 ms = 1.6 倍 (60 frame 平均、Release、WARP。GPU 側は計測していない)。spec 4.4 の 3 倍以内。
- 未検証: 実機 GPU での描画時間、全常用漢字の被覆、Debug の焼き 64 ms/frame のヒッチの体感。

## 自己採点
- 仕様適合: 4 (スコープの項目は一通り揃えた。リッチテキスト等は後続。ホットリロード・CFF・outline 等は未実装として明記)
- 正しさ: 4 (selftest・全 golden・replay/net が通り、Debug/Release の ui_text が 0 差。WARP でしか撮っておらず実機 GPU は未確認)
- コード品質: 4 (単一の組版関数、整数累積、D3D 型は Renderer 層に留めた。`ShapeStyled` の未使用引数が残る)
- テスト: 4 (sim/描画一致・導出==cook・fingerprint・被覆を足した。UIRenderer 自体 (D3D) は golden でしか被覆されない)

## 不安・質問
- **焼きのヒッチ**: Release 12〜25 ms/frame、Debug は最大 64 ms/frame。60 fps の枠を超える frame が最初の数 frame で出る。上限を下げるか、起動時/シーン読込時の先焼きにするかは planner の判断が欲しい (今は 24 のまま)。
- **ui_text を CI で撮る**: WARP 差で赤くなる可能性は未確認 (Debug/Release の一致までしか見ていない)。赤くなったら `MYE_SHOT_SKIP_UI_TEXT` に倒す手を用意したが、ci.yml へはまだ入れていない。
- Create > UI の Text が UITextStyle 付きで生まれるので、既定フォントでも SDF 経路になる (旧経路と見た目が少し変わる)。意図通りか。
- 日本語の被覆は代表の漢字のみ検証。全常用漢字の被覆テストが必要か。

## 触ったファイル
- 新規: `C:\HAL\MyEngin\src\Engine\Engine\UI\UIFontLibrary.h`, `UIFontLibrary.cpp`, `UITextShape.h`, `UITextShape.cpp`, `UITextSelfTest.cpp`, `C:\HAL\MyEngin\src\Engine\Renderer\Text\SdfFontAtlas.h`, `SdfFontAtlas.cpp`, `C:\HAL\MyEngin\assets\shaders\ui_sdf.hlsl`, `ui_sdf.hlsl.meta`, `C:\HAL\MyEngin\assets\ui\fonts\MPLUS1p-Regular.ttf`, `MPLUS1p-Regular.ttf.meta`, `OFL.txt`, `OFL.txt.meta`, `C:\HAL\MyEngin\tests\golden\ui_text.png`
- 変更: `.gitattributes`, `tools\shot_verify.bat`, `src\Editor\Widgets\CreateMenu.cpp`, `EditorComponentCatalog.cpp`, `EditorWidgets.cpp`, `src\Editor\Windows\Asset\AssetBrowserWindow.cpp`, `src\Editor\Windows\Scene\InspectorWindow.cpp`, `src\Engine\Core\Ecs\Components.h`, `Components.cpp`, `src\Engine\Core\Localization\LocalizationTable.inl`, `src\Engine\Engine\Asset\AssetDatabase.h`, `AssetDatabase.cpp`, `AssetDatabaseSelfTest.cpp`, `src\Engine\Engine\Demo\DemoContent.h`, `DemoContentUi.cpp`, `ShowcaseScenes.cpp`, `src\Engine\Engine\Loop\EngineLoop.cpp`, `SimInit.cpp`, `src\Engine\Engine\UI\UILayoutGroup.cpp`, `UIRenderer.h`, `UIRenderer.cpp`, `UISelfTest.h`, `UISelfTest.cpp`, `src\Engine\Renderer\Text\FontAtlas.h` (以上すべて `C:\HAL\MyEngin\` 配下)
- 生成物 (除外): `build\Engine.vcxproj(.filters)`

## 申し送り
- `SimSnapshot.h` の「新しい型 = TypeId 101/102…」のコメントに UITextStyle (103) を足していない。
- ci.yml の `MYE_SHOT_SKIP_UI_TEXT` は未設定 (ランナーで ui_text が赤くなったら足す)。
- Dropdown 等のウィジェット工場が作る文字は旧経路のまま。
- 先焼き (起動時に既定フォントの常用文字を焼く) とヒッチ対策は後続サブ向け。

## フィードバック履歴
- round 1: VERDICT OK (planner、2026-12-13)。受け入れ条件 21〜26 と 30 を満たした。
  - 確認した内容: golden 33 枚 PASS (gold0 と ui_widgets は不変)、ui_text は Debug と Release で差 0、replay / net とも PASS、組版の一致と「導出 == cook」は selftest で確認、SDF の拡大の絵。
  - 判断: 焼きの引っかかりへの対策として、シーン読み込み時の先焼きを足す (spec を変更し、sub-08 のやること 0. で入れる)。
  - 判断: Create > UI の Text が既定フォントでも SDF 経路になるのは、D15 のとおり意図した動作。
  - nit: SimSnapshot.h の新しい型のコメントに 103 を足す、ShapeStyled の使っていない引数 (sub-08 で使う)、CI での ui_text の確認 (sub-15)。
