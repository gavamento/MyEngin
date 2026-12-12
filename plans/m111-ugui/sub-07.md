# sub-07: フォントアセット + UITextStyle + 共通組版 + SDF + テストフォント + fingerprint

- 依存: なし
- 状態: 未着手
- 往復: 0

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

## フィードバック履歴
