# sub-08: 標準表面シェーダー 9 本

- 依存: sub-05
- 状態: OK (commit ee98df4c)
- 往復: 0

## やること
spec §4.3「標準シェーダー集 (表面)」。

1. 標準表面 9 本をエンジンの `assets\shaders\` 直下に置く (spec の表の短名と主な Properties)。M79 の作者規約 (`VSOut VSMain(VSIn)` / `float4 PSMain(VSOut)` / `gViewProj` `gWorld` `gTime` を位置に使う) に従う
   - 引き継ぎ対象は `_BaseColor` (Color) と `_MainTex` (2D) の名前を使う (Hologram は持たない)
   - StdToon は既存 `ToonFlat.surface` の拡張だが**別ファイル** (ToonFlat は触らない)
   - StdWobble は頂点変位 (影・速度にも反映される = M79 の生成エントリ)。ライブラリ既定の `boundsPadding` を振幅に見合う値にし、窓は振幅を変えたら余白の提案を出す
   - StdDissolve は clip。欠けた部分も CSM 影は落ちる (M79 のアルファクリップ影 後回し) ことを先頭コメントに書く
   - StdMatcap は `_UseMatcapTex = 0` のとき手続きの matcap (テクスチャ無しで立体に見える)
   - StdHologram はライブラリ既定で `forceTransparent: true`
   - 先頭コメントに用途・注意 (Deferred では SSAO / SSR が掛からない等)
2. `LookLibrary` に 9 本を登録 (表示名・説明 StrId 日英、カテゴリ、既定の forceTransparent / boundsPadding)
3. 表面のサムネイル (sub-05 で用意した球の経路) が 9 本で出ることを確認
4. SelfTest

## やらないこと (このサブでは)
- スキン対応・GBuffer に書く規約
- 既存見本の変更

## 触る場所 (planner の見立て)
- 新規 `assets/shaders/Std*.surface.hlsl` (+ `.meta`)
- `LookLibrary` (sub-05)
- `src/Engine/Core/Localization/LocalizationTable.inl`
- SelfTest は既存の `SurfaceShaderSelfTest` / `SurfaceMaterialSelfTest` の作法に倣う

## 受け入れ条件 (このサブ)
1. 9 本すべて、色・速度・影の全生成エントリのコンパイルが通る — SelfTest
2. Properties がパースでき、Hologram 以外は `_BaseColor` と `_MainTex` を持つ — SelfTest
3. 各シェーダーで球を描いてマゼンタでなく、入力 (既定値) と期待の性質が合う: Toon の陰影が段 (_Steps) / UvScroll と Pulse が gTime で変わる / Wobble の影が変位込み (影マップが変わる) / Hologram が半透明 (背景が透ける) / Triplanar が UV なしでも模様が出る / Dissolve の _Amount 1 で全部欠ける — SelfTest (WARP)
4. 全体上書きで 9 本それぞれを使ったとき、forward_lit のシーンで引き継ぎ (`_BaseColor` が元の色) が効く — SelfTest
5. ライブラリのカードと行に球のサムネイルが出る — スクショ (一時プローブ)
5b. (ユーザーの追加依頼) 標準表面 9 本それぞれを全体上書きで適用した見た目を、sub-05 実装メモの「撮影手順」で撮る (同じ見本シーン・同じカメラ。スキンのキャラクターを 1 体入れる。gTime で変わるものは固定のフレームで)。画像パスの一覧を実装メモへ (Drive へ入れるのは司会) — スクショ
6. 新規 UI 文字列が日英そろう — `tools\check_rules.ps1`
7. 既存の絵・replay が変わらない — `--selftest-full` + `tools\replay_verify.bat`

## 検証コマンド
- ビルド (Debug / Release)
- `bin\x64\Debug\Editor.exe --selftest` → `--selftest-full`
- `tools\check_rules.ps1`
- `tools\replay_verify.bat`

## 実装メモ (coder が追記)

SELF_EVAL: sub-08 (round 1)

## 実装
- 標準表面 9 本を assets/shaders/ に追加 (各 .hlsl.meta 付き、LF): StdToon / StdRim / StdDissolve / StdUvScroll / StdPulse / StdWobble / StdTriplanar / StdMatcap / StdHologram。M79 規約 (VSIn/VSOut/VSMain/PSMain、gViewProj・gWorld・gTime を位置に使う、cbuffer MyEnginePerMaterial) に従い、Hologram 以外は _BaseColor / _MainTex を持つ。先頭コメントに用途と注意 (Deferred では SSAO/SSR が掛からない等、Dissolve は CSM 影が欠けた所にも落ちる) を記載。
- LookLibrary に 9 本を登録 (LookLibraryStandard.cpp の AddSurface ヘルパ)。カテゴリ: Toon/Triplanar/Matcap = Stylize、Rim/Pulse/Hologram = Light、Dissolve/UvScroll/Wobble = Motion。Hologram は forceTransparent 既定 true、Wobble は boundsPadding 既定 0.1。
- 窓の余白提案: LookLibraryItem に defaultBoundsPadding / paddingAmplitudeProperty / paddingPerAmplitude を追加、SuggestedBoundsPadding() が振幅×1.6 を返す。LookWindow は余白が足りないとき「提案 x.xx m」と「提案を使う」ボタンを出す。LookSession::AddEntry / ResetEntryToDefaults に padding を通した。
- 文字列: Look_Std<名>(+Desc) 18 本と Look_PaddingSuggest / Look_PaddingApply を日英で LocalizationTable.inl に追加。
- SelfTest: 新規 StandardSurfaceSelfTest.{h,cpp} (スイート名 standardsurface、Full 層) と LookSelfTest の節 10 / 節 8 追記。
- gen_project_files.ps1 を pwsh で再生成 (Engine.vcxproj / .filters)。

## 技術解説
### 技術
- M79 の表面シェーダー規約: 利用者の HLSL は MyEngineSurface.hlsli を include し、頂点位置に効く値 (gViewProj/gWorld/gTime) を static として使う。そのためエンジンが生成する色・速度・影・スキンの各エントリで同じ VSMain が再利用され、Wobble の変位が影マップと速度バッファにも自動で反映される。
- 全体上書きは MaterialLibrary::AcquireDerivedSurface(...SurfaceOverrideParams) の派生マテリアル。_BaseColor/_MainTex は同名なら元マテリアルから引き継がれる。Hologram だけは引き継ぎ対象を持たない (自前の _Color)。
- gTime = viewFrameIndex/60 (viewKey ごと)。固定 Tick ではなく描画通番由来なので、シミュレーション結果には影響しない (台帳の合意どおり)。
- Wobble の変位はワールド位置だけの関数 (メッシュ非依存): 分割頂点のボックスでも割れない。法線は変位しない (近似、ライティングは元の面のまま)。
  posW += _Amplitude * float3(sin(phase+t), 0.6*sin(phase*1.3+t*1.1+1.7), cos(phase*0.9+t*0.9)); phase = dot(posW,(1,1.3,0.7))*2π/_WaveLength
- Dissolve: 3D value noise 2 オクターブをオブジェクト空間 (スケール補正: v.pos * float3(length(gWorld[0].xyz), ...)) で評価。ノイズを (0.05,0.95) に写し threshold = _Amount*(1+_EdgeWidth)-_EdgeWidth とすることで _Amount=0 で無欠け、1 で全欠けを保証。clip(noise-threshold)、縁は [HDR] _EdgeColor。
- Toon: band = min(floor(lit*steps), steps-1)、境界を smoothstep(1-_Smooth,1,frac) で丸める。シーンのライト強度は無視 (暗いシーンでも絵が成り立つ)。ハーフベクトル閾値の鏡面と段付きリムを加算。
- Triplanar: VSIn に TEXCOORD なし (UV 無しメッシュでも動く)。オブジェクト空間・スケール補正の座標を 3 軸投影し重み pow(abs(n), _Sharpness)。既定の white テクスチャでは模様が出ないため _CheckerStrength で手続きチェッカーを重ねる。
- UvScroll: uv + _Speed.xy*gTime。同じく white では動きが見えないので斜めストライプ (_StripeStrength/_StripeCount) を重ねる。
- Matcap: ビュー基底は per-pixel の視線ベクトルとワールド上方向から (right = cross(up,v))。_UseMatcapTex=0 は手続き matcap。Unlit・フォグなし。
- Hologram: fresnel + 走査線 + ちらつきをアルファに。半透明は forceTransparent 既定で透明パスへ。
- 却下案: 余白を窓で自動変更 (ユーザーの数値を黙って書き換えるため却下、提案ボタンに)。Wobble の法線再計算 (導関数が重く、初版の見た目で十分)。

### コード
- LookLibraryStandard.cpp: AddSurface(name, descId, category, shader, forceTransparent, padding, ampProp, perAmp) → items 配列に push。LookWindow のカード生成は Card.boundsPadding を AddEntry へ 3 箇所 (追加・複製・リセット) で渡す。
- SuggestedBoundsPadding(item, entry, parse): ampProp の現在値 (なければ Properties の既定) × perAmp を返す。提案なしは負値。窓は padding + 1e-3 < suggested のときだけ表示。数値は snprintf で組み、Tr() を書式文字列に使わない。
- StandardSurfaceSelfTest.cpp: Rig クラスが WARP で 96x96 オフスクリーン描画 (viewKey 3, enablePostFx=false)。球 + 派生マテリアルを Forward/Deferred で撮り、画素の統計で性質を判定。主なテスト: TestCompileAndSchema (5 エントリ+スキンが Ready、Properties と cbuffer 反射の一致)、TestToonSteps (赤の段数 3 と 2、各 20px 以上)、TestTimeDriven、TestWobbleShadow (影 ON で差分>0、OFF で 0)、TestHologramTransparent (背景色を赤/青に変えて透けを確認)、TestDissolve (0/0.5/1)、TestInheritance (緑の forward_lit ベース)。

### 前提・落とし穴
- gTime は viewKey ごと。Game ビュー (viewKey 3) だけが進む。スクショは --shot-frame で固定。
- Wobble は余白不足だと視錐台/バウンディングで欠ける。既定 0.1 は既定振幅 0.06 用。
- standardsurface は Debug で約 58 秒 (コンパイルが約 31 秒) なので Full 層。
- リポジトリは LF 固定。Python で書くときは newline='' が必要。

## 仕様との差分
- [追加] UvScroll に _StripeStrength / _StripeCount、Triplanar に _CheckerStrength を追加 (white 既定テクスチャでは動き・模様が見えないため)。
- [追加] LookLibraryItem に padding 関連 3 フィールドと、窓の余白提案 UI (Look_PaddingSuggest / Look_PaddingApply)。sub に「窓は振幅を変えたら余白の提案を出す」とあるのを実装した形。
- [追加] standardsurface スイートを Engine/Rendering に置き Full 層に登録 (既存 SurfaceShaderSelfTest への追記ではなく新規)。
- [追加] 既定値の選択: Rim (_RimPower 4 / _RimIntensity 1.2)、Pulse (_MaxIntensity 0.35、_Min 0)、Dissolve (_NoiseScale 3)。flow_game の暗いシーンで破綻しないよう、撮影で調整した。
- 5b のスキンキャラは flow_game に手書きのシーン JSON で CesiumMan を合成 (一時ファイル、削除済み)。

## 検証
- Debug / Release ビルド: 0 エラー (最終状態で再ビルド確認)。
- tools\check_rules.ps1: 0 error / 72 warning (既存のみ、変更ファイルに無し)。
- Editor.exe --selftest-full (Debug): 154 スイート中 2 失敗 = modalsynth / terminalconpty のみ (台帳の既知。経路外)。standardsurface / look / standardpost / surfaceoverride は PASS。
- MYE_REPLAY_JOBS=3 tools\replay_verify.bat: PASS (24 ジョブ全通過、17 シーン、415 秒)。
- 視覚判定 (Release Runtime.exe --warp 960x540、flow_game + CesiumMan、全体上書き・既定値。--shot-frame 24、UvScroll/Pulse の追加分は 54):
  - Toon: 淡いラベンダーの段付き。球にハイライト、キャラも判読でき、暗いシーンでも成立。
  - Rim: 縁が水色に光り、暗いシーンで立体感。床の斜めがやや明るい程度で破綻なし。
  - Dissolve: 全物体に穴と橙の縁が出る。穴は多めだが「欠ける」表現として成立。
  - UvScroll: 斜めストライプ。frame 54 で位置が動いていることを確認。
  - Pulse: 橙のほのかな発光。frame 24 は全体がやや橙、54 は発光ほぼ 0 で元の色 (脈動を確認)。
  - Wobble: 球・箱がゼリー状にわずかに揺れ、影も追従。キャラは揺れが小さく自然。
  - Triplanar: ワールドスケールのチェッカーが床・壁・球に UV なしで出る。キャラにも乗る。
  - Matcap: 既定 (継承あり) は暗めで地味。継承 OFF で粘土のような明るい立体 (別撮り)。見た目は控えめ。
  - Hologram: シアンの走査線で半透明、背景・キャラが透ける。
  - 追加: Deferred (Toon/Rim/Wobble/Hologram) は Forward と同じ見た目。Toon 2 段・グループ指定 Toon (対象のみ) も期待どおり。
- ウィンドウ (受け入れ 5): Release Editor + 一時プローブで撮影。ライブラリに 9 本のカードのサムネイルが出る (ちょうど Toon〜Matcap の 8 枚と Hologram が下に続く)。行画面は StdWobble で余白提案「Suggested: 0.64 m」+「Use suggested padding」を確認。
- 未検証: 日本語表示のウィンドウ撮影 (プローブの言語切替が英語のみで、ja 撮影も英語表示になった。文字列自体は check_rules で日英そろいを確認)。Debug の Editor.exe でのライブラリ目視、ホットリロード中の再生成。

画像 (すべて C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad 配下):
- std_surf\d00_baseline.png (基準)
- std_surf\d01_StdToon_default.png / d02_StdRim_default.png / d03_StdDissolve_default.png / d04_StdUvScroll_default.png / d05_StdPulse_default.png / d06_StdWobble_default.png / d07_StdTriplanar_default.png / d08_StdMatcap_default.png / d09_StdHologram_default.png
- std_surf\v01_StdToon_steps2.png / v03_StdDissolve_0.6.png / v04_StdUvScroll_frame54.png / v05_StdPulse_frame54.png / v06_StdWobble_amp0.25.png / v08_StdMatcap_inheritOff.png / g01_StdToon_group1.png
- std_surf\f01_StdToon_default_deferred.png / f02_StdRim_default_deferred.png / f06_StdWobble_default_deferred.png / f09_StdHologram_default_deferred.png
- std_surf_win\win_surface_ja.png (ライブラリ、実際は英語) / win_surface_en.png / win_rows_ja.png (Wobble 行と余白提案) / win_rows_en.png

## 自己採点
- 仕様適合: 4 (受け入れ 1〜7 を実施。日本語窓撮影と Drive 用の一部画像が未確認)
- 正しさ: 4 (SelfTest PASS + 画像で目視確認。Wobble の法線非変位は近似)
- コード品質: 4
- テスト: 4 (Full 層に新規 11 項目、LookSelfTest 追記。Hologram の視覚は画素統計のみ)

## 不安・質問
- Pulse / Rim / Dissolve の既定値は暗いシーン基準で私が決めた。ユーザーの好みと違えばパラメータ値だけの調整で済む。
- Matcap の既定 (継承あり) は暗く地味。継承 OFF を既定にするか判断を仰ぎたい (sub-05 の継承既定 ON との整合のため触らなかった)。
- standardsurface (約 58 秒) を Full 層に置いた。fast 層に入れたい場合は分割が必要。

## 触ったファイル
- assets/shaders/Std{Toon,Rim,Dissolve,UvScroll,Pulse,Wobble,Triplanar,Matcap,Hologram}.surface.hlsl と各 .meta (新規)
- src/Editor/Windows/Look/LookLibrary.h / LookLibrary.cpp / LookLibraryStandard.cpp / LookSession.h / LookSession.cpp / LookWindow.h / LookWindow.cpp / LookSelfTest.cpp
- src/Editor/SelfTest/SelfTestSuites.cpp
- src/Engine/Core/Localization/LocalizationTable.inl
- src/Engine/Engine/Rendering/StandardSurfaceSelfTest.h / .cpp (新規)
- build/Engine.vcxproj / build/Engine.vcxproj.filters (生成物。EditorApp.cpp は一時プローブを入れて戻した結果の差分なし)

## 申し送り
- D3D 警告「Sampler Slot 8/9」は既知の範囲外。
- 日本語の窓スクショは Editor の言語切替をプローブに足せば撮れる。司会が Drive 用に撮る場合は SetLanguage(Lang::Ja) の一時フックが要る。
- Hologram は Deferred でも透明パス (ポストライト後) に描かれ、SSAO/SSR は掛からない。

SELF_EVAL: sub-08 (round 2)

## 実装 (指摘番号ごと)
- #1 StdToon (must): `assets\shaders\StdToon.surface.hlsl`。段の計算は round 1 のまま (N・L × MyeSunShadow を _Steps 段に量子化)。そのあとに主ライトの色・強さと環境光を掛けるようにした。
  - `light = gAmbient + gSunColor * toon`。色は `_BaseColor * lerp(_ShadowColor, 1, toon) * tex * light`。
  - `_ShadowColor` は「影側で元の色に掛ける色味」に変更。旧実装は影側で `_ShadowColor` そのものを色にしており、元の色が暗いと元より明るくなって暗いシーンを持ち上げていた。これが d01 のラベンダー化の主因。
  - リムは `* light`、スペキュラは `* gSunColor` を掛け、暗いシーンでは弱まる。先頭コメントを更新。
  - SelfTest: `StandardSurfaceSelfTest.cpp` に `TestToonFollowsLight` を追加。主ライトの強さ 1.0 → 0.5 で平均の明るさが 371.7 → 203.9 に下がる。ライトの色を赤 (1,0.1,0.1) にすると R > B×1.5。Rig の `SceneSetup` に `sunColor` を追加。`TestToonSteps` の影色は 0.6 に変更 (環境光を掛けても最下段が背景の 0 にならないように)。
- #2 StdMatcap (must): `assets\shaders\StdMatcap.surface.hlsl`。`inheritBase` の既定 ON は変えていない。
  - 手続き matcap を「元の色に掛ける明暗 `shade` (0.3〜1.7)」と「色を問わず足す `glow` (縁の冷色 + ハイライト)」に分けた。`color = albedo * shade * _Intensity + glow * _Intensity`。
  - 元の色相は保たれ、暗い元の色でも明暗の幅 (最大 1.7 倍) とハイライトが見える。
  - `_UseMatcapTex = 1` の経路は従来どおり albedo × matcap テクスチャ。
- #3 閉じるボタンの重なり (must): `src\Editor\Windows\Look\LookWindow.cpp` の `DrawCards`。
  - カードの列を `BeginChild("##libCards", ImVec2(0, -footerHeight))` に入れ、閉じるボタンの 1 行を空けた。空表示も同じ child 内。
  - 原因: 最後のカードの後に `ImGui::SameLine()` が残り (column < columns)、次のウィジェット (閉じるボタン) が最後のカードと同じ行に置かれていた。
- #4 日本語撮影 (should): Editor.exe の起動引数 `--lang ja` で撮り直した (プローブ側の言語切替は使わない)。
- 他の陰影系の確認: 品質基準を撮り直しで数値化し、Rim と Pulse の既定を下げた。
  - StdRim `_RimIntensity` 1.2 → 0.5。
  - StdPulse `_MaxIntensity` 0.35 → 0.06 (リニア値。sRGB 出力で持ち上がるため小さい値が要る)。

## 技術解説 (round 1 からの差分)
### 技術
- 「段を切ってから光を掛ける」: Toon の段は N・L と影の量子化結果で、明るさは `gAmbient + gSunColor * toon`。段 (構造) と光 (量) を分けたので、ライトの色・強さ・環境光に追従し、暗いシーンは暗いまま。`gSunColor` は強度込みのリニア値なので強度を半分にすればそのまま半分になる。
- `_ShadowColor` を加法の色から乗算の色味に変えた理由:
  - 影側の色が「絶対色」だと、元のアルベドが暗いとき元より明るくなる。
  - 乗算なら影側でも元の色を超えない。
  - 却下案: `_ShadowColor` を絶対色のまま全体に light を掛ける。影側が元の色より明るいままなので却下。
- Matcap の乗算 + 加算: matcap を純粋な乗算にすると、元の色が暗いシーンでは出力が元と変わらず暗い。`shade` の幅を広げ (0.3〜1.7)、ハイライトと縁は加算にした。
  - 色相は乗算なので元のまま。
  - 却下案: matcap の色で元の色を置き換える。継承した色相が消えるため却下 (inheritBase の意味がなくなる)。
- ImGui の子ウィンドウでフッターを空ける: `BeginChild(id, ImVec2(0, -footerHeight))` の負の高さは「残りの領域から引いた高さ」。`SameLine` の状態は child の外へ漏れないので、最後のカードの SameLine が閉じるボタンに効かない。

### コード
- StdToon PSMain 要所:
  ```
  const float3 light = gAmbient + gSunColor * toon;
  float3 color = _BaseColor.rgb * lerp(_ShadowColor.rgb, float3(1, 1, 1), toon) * tex.rgb * light;
  ```
- StdMatcap: `ProceduralMatcap(float3 m, out float3 shade, out float3 glow)` が視線基準の法線 m から乗算分と加算分を返す。PSMain で `albedo * shade * _Intensity + glow * _Intensity`。
- LookWindow `DrawCards`: `footerHeight = GetFrameHeightWithSpacing() + ItemSpacing.y * 2`。child の中でカード列を描き、`EndChild` のあとに従来どおり Separator と閉じるボタン。標準 / 自作の両タブが同じ `DrawCards` を通るので、ポストの 12 枚と自作タブも同じ構造になる。

### 前提・落とし穴
- 出力は sRGB 変換されるため、暗い線形値でも見た目では持ち上がる。加算の発光 (Pulse) は小さい値で調整する。
- Toon の `_ShadowColor` の意味が変わった (絶対色 → 影側に掛ける色味)。既存の保存済みルックがあれば見た目が変わるが、sub-08 はこの回が初出なので互換の問題はない。
- Rim・Pulse の既定値は、品質基準 (平均輝度 ≤ 1.3 倍) に近づけるための調整であって、ユーザーの了承済みの値の変更である。

## 仕様との差分
- [追加] StdRim `_RimIntensity` 1.2 → 0.5、StdPulse `_MaxIntensity` 0.35 → 0.06。planner 了承済みの既定値だが、撮り直しの数値で品質基準 (spec §8) に照らすと平均輝度が基準の 1.64 倍 / 2.86 倍になったため下げた。違うなら値だけ戻せる。
- [追加] StdToon の `_ShadowColor` の意味を「影側に掛ける色味」に変更 (指摘 #1 の「結果に主ライトの色・強さを掛ける」を満たすため)。
- [追加] Matcap の手続き版の定数 (shade 0.3〜1.7、縁 0.9 倍) は coder が選んだ。
- round 1 の差分はそのまま。

## 検証
- Debug / Release ビルド: 最終状態で 0 エラー。
- `tools\check_rules.ps1`: 0 error / 72 warning (既存のみ)。
- `Editor.exe --selftest-full` (Debug): 154 スイート中 2 失敗 = modalsynth / terminalconpty のみ (既知)。standardsurface は PASS (約 59 秒)、新規の Toon ライト追従テストも PASS。look も PASS。
- `tools\replay_verify.bat`: **round 2 では未実行**。round 2 の変更は標準表面シェーダー (assets)・ルック窓の UI (Editor)・SelfTest のみで、シミュレーション・Replay の経路に触れていない。round 1 の PASS (24 ジョブ全通過) が正。
- 撮り直し (Release Runtime.exe `--warp` 960x540、flow_game + CesiumMan、全体上書き、既定値、`--shot-frame` 24 / 54)。
  - 平均輝度は 3D 領域 (y 150〜510) の輝度平均。右の壁 (800,250)-(940,340) と床 (380,330)-(780,375) の輝度も併記。
  - 基準 d00: 平均 39.9、右の壁 16.8、床 73.6。
  - Toon (指摘 #1): 平均 39.9 (基準の 1.00 倍)、右の壁 17.3、床 88.7。右の壁は床より暗いまま、平均は 1.3 倍以下 → 満たす。目視でも右の壁はほぼ黒、床は中間の青灰、日の当たる面だけ段で明るい。
  - Matcap (指摘 #2): 平均 64.1 (1.61 倍)。目視で、箱は元のシアン、球は元の橙のまま、球に丸い陰影と左上のハイライトが出る。壁と床は面ごとに明暗が付き、右の壁は暗く左は明るい。基準 d00 と明確に見分けがつく。
  - 他の陰影系 (品質基準の確認、1 本 1 行):
    - Rim: 平均 52.8 (1.33 倍)、右の壁 29.0、床 92.6。縁の水色の光で輪郭が出る。発光型のため 1.3 倍をわずかに超えるが、全体を持ち上げず縁だけが光る。
    - Wobble: 平均 40.0 (1.00 倍)、右の壁 16.2、床 74.5。主ライトと環境光に従い、持ち上げない。
    - Dissolve: 平均 45.5 (1.14 倍)。通常の陰影のまま穴の縁だけが橙に光る。
    - UvScroll: 0.88 倍。通常の陰影のまま。
    - Triplanar: 0.87 倍。通常の陰影のまま。
    - Pulse: 平均 60.3 (1.51 倍)、frame 24 (ほぼ脈動の頂点)。発光を足す性質上 1.3 倍を超える。frame 54 (低位相) は元の絵に戻る。
    - Hologram: 平均 101.0 (2.53 倍)。ライトに依らない半透明の発光様式 (spec §8 の例外)。
    - Deferred (Toon / Rim / Wobble): Forward と同じ数値・同じ見た目。
- ウィンドウ (Release Editor + 一時プローブ、`--lang ja` / `--lang en`):
  - `win_surface_ja.png`: ライブラリの閉じるボタン (閉じる) がカードの下に分かれて置かれ、重ならない。日本語表示。カード列はスクロール (最後の行がフッターで切れる)。
  - `win_post_ja.png`: ポストの 12 枚でも同様。
  - `win_rows_ja.png` / `win_rows_en.png`: Wobble 行の余白提案「提案: 0.64 m」+「提案の余白にする」が日本語・英語で出る。
- 未検証: 自作タブで閉じるボタンが重ならないことの撮影 (標準タブと同じ `DrawCards` を通る構造的な確認のみ)。replay_verify の再実行 (上記)。Debug の Editor でのライブラリ目視。

画像 (すべて C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad 配下):
- std_surf\d00_baseline.png (基準)
- std_surf\d01_StdToon_default.png / d02_StdRim_default.png / d03_StdDissolve_default.png / d04_StdUvScroll_default.png / d05_StdPulse_default.png / d06_StdWobble_default.png / d07_StdTriplanar_default.png / d08_StdMatcap_default.png / d09_StdHologram_default.png
- std_surf\v01_StdToon_steps2.png / v03_StdDissolve_0.6.png / v04_StdUvScroll_frame54.png / v05_StdPulse_frame54.png / v06_StdWobble_amp0.25.png / v08_StdMatcap_inheritOff.png / g01_StdToon_group1.png
- std_surf\f01_StdToon_default_deferred.png / f02_StdRim_default_deferred.png / f06_StdWobble_default_deferred.png / f09_StdHologram_default_deferred.png
- std_surf_win\win_surface_ja.png / win_surface_en.png / win_post_ja.png / win_rows_ja.png / win_rows_en.png

## 自己採点
- 仕様適合: 4 (指摘 #1〜#4 を実施。自作タブ撮影と replay の再実行が未)
- 正しさ: 4 (Toon・Matcap は数値と目視で確認。Rim と Pulse は 1.3 倍を超える発光型)
- コード品質: 4
- テスト: 4 (Toon のライト追従を新規に追加。Matcap の継承時の明暗は目視のみで、SelfTest は継承 OFF)

## 不安・質問
- Rim (1.33 倍) と Pulse (1.51 倍) は発光型のため、品質基準の 1.3 倍をわずかに超える。基準を厳密にするなら既定をさらに下げる必要がある (Pulse は 0.03 前後。ただし脈動が見えにくくなる)。判断を仰ぎたい。
- Toon の `_ShadowColor` の意味変更は planner の想定 (「結果に光を掛ける」) と合っているか。

## 触ったファイル (round 1 + 2 の全体)
- assets\shaders\Std{Toon,Rim,Dissolve,UvScroll,Pulse,Wobble,Triplanar,Matcap,Hologram}.surface.hlsl と各 .meta (新規)
- src\Editor\Windows\Look\LookLibrary.h / LookLibrary.cpp / LookLibraryStandard.cpp / LookSession.h / LookSession.cpp / LookWindow.cpp / LookSelfTest.cpp
- src\Editor\SelfTest\SelfTestSuites.cpp
- src\Engine\Core\Localization\LocalizationTable.inl
- src\Engine\Engine\Rendering\StandardSurfaceSelfTest.h / .cpp (新規)
- build\Engine.vcxproj / build\Engine.vcxproj.filters (生成物)
- 一時プローブ (LookWindow.h / EditorApp.cpp) と assets\scenes\_lookprobe.* は除去済み。git status に残っていないことを確認した。

## 申し送り
- D3D 警告「Sampler Slot 8/9」は既知で範囲外。
- Hologram は Deferred でもライト後の透明パスで描かれ、SSAO / SSR は掛からない。

## フィードバック履歴
- round 1: VERDICT REWORK (must 3 / should 1)。9 本のコンパイル・Properties・性質テスト・引き継ぎ・余白の提案 UI・サムネイル・Deferred の一致は良い。planner が d00 / d01 / d02 / d03 / d08 / v08 / win_surface_en / win_rows_en を開いて確認
  - must 1: StdToon がシーンのライトの強さを無視するので、暗い flow_game が淡いラベンダーへ持ち上がる (d01: 日の当たらない右の壁が基準 d00 では黒に近いのに、明るい灰紫になる)。段の計算は今のまま、結果に主ライトの色・強さを掛け、環境光を足す (段は NdotL × 影で切る)。spec §8 の品質基準 (陰影を作るものは暗いシーンを持ち上げない)。SelfTest を足す: 主ライトの強さを半分にすると Toon の画素が暗くなる / ライトの色を赤にすると赤みが出る。撮り直しで、右の壁が床より暗いまま・全体の平均輝度が基準の 1.3 倍以下であることを実装メモへ (数値で)
  - must 2: StdMatcap の既定 (継承あり) が基準とほとんど見分けがつかない (d08 と d00)。`inheritBase` の既定 ON は全シェーダー共通のまま変えない (不安・質問 2 への回答)。代わりに、継承した色を保ったまま matcap の効果がはっきり出るようにする: 例えば手続き matcap の明暗の幅を広げる、ハイライト (スペキュラ状の明るい点) とリムを継承色に乗算でなく加算で乗せる、など。方式は coder が選ぶ。撮り直しで「物の色は元の色相のまま、球・箱・キャラに matcap らしい丸い陰影とハイライトが見える」ことを目視して実装メモへ
  - must 3: ライブラリのポップアップで「閉じる」ボタンが 9 枚目 (Hologram) のカードに重なっている (win_surface_en.png の左下)。カードの列の後で改行してから閉じるボタンを置く (ポストの 12 枚・自作タブでも重ならないこと)。撮り直し
  - should 4: 日本語表示の窓の撮影。sub-05 round 2 では Editor.exe の `--lang ja` で日本語の窓を撮れている (r2_window.png)。プローブ側の言語切替ではなく起動引数で撮る。win_surface_ja.png / win_rows_ja.png を撮り直して日本語であることを確かめる
  - 了承: Pulse / Rim / Dissolve の既定値 (d02 の Rim は良い)、UvScroll のストライプ・Triplanar のチェッカー、LookLibraryItem の余白 3 欄と提案 UI、standardsurface を Full 層に置くこと (Debug 58 秒は Fast の 60 秒の目安に収まらない)、スキンキャラは一時シーンの合成
- round 2: VERDICT OK。planner が d01 (Toon: 右の壁は黒に近いまま、段のハイライト) / d05 (Pulse) / d08 (Matcap: 元の色相のまま丸い陰影とハイライト、基準と見分けがつく) / win_surface_ja (日本語、閉じるボタンがカードの下に分かれる) を開いて確認。Toon は平均 1.00 倍・右の壁 17.3 < 床 88.7。`_ShadowColor` の乗算化と Rim 0.5 / Pulse 0.06 の既定を了承 (spec §4.3・§8)。nit: replay_verify を round 2 で回していない (変更は assets のシェーダー・Editor の UI・SelfTest だけでシミュレーションの経路外なので受け入れ。sub-09 の提出前検証で回る)、自作タブの閉じるボタンは撮影なし (同じ DrawCards を通る)。件名 "M109i: 標準表面シェーダー集 (9 本)"

