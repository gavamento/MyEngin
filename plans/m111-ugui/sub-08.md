# sub-08: 文字の太字・字間・行間・縁取り・影

- 依存: sub-07
- 状態: OK (commit b2861af9)
- 往復: 1

## やること
spec 4.1 B の「太字」「字間・行間」「縁取り・影」。

0. (sub-07 round 1 からの持ち越し。spec 7. R3 と 8. の変更履歴を参照) シーンを読み込んだときの先焼き。
   - World が入れ替わった (シーンを読み込んだ) ときに、その World にある UITextStyle 付きの要素の文字を、1 フレームの上限 (24) を無視してその場で全部 SDF アトラスへ焼く。
   - 以後に新しく現れた文字だけを、今どおり 1 フレーム 24 の上限で焼く。
   - 確認:
     - `--ui-text-demo` の 1 フレーム目から、文字が欠けずに出ていること (frame 1 と frame 10 の絵が同じ)。
     - 先焼きにかかった時間 (Release / Debug) を SELF_EVAL に書く。
     - golden の撮影フレームを他のシーンと同じ 3 に戻してよい (戻したら ui_text を撮り直す)。

1. 組版関数に太字 (送り幅 + 行高の 5/100、仮置き)・字間 (`characterSpacing/100 × 行高` を各文字に、行幅の計測では行末の 1 回分を引く)・行間 (`lineSpacing/100 × 行高`、行送りは 0 未満にしない) を入れる。sim の Measure も同じ関数なので自動的に一致する。
2. SDF シェーダ: 太字 = しきい値を下げる (仮置き 0.15 spread 相当)、縁取り = 色・幅 (キャンバス単位 → SDF の距離へ換算、spread × 倍率で上限)、影 (underlay) = 色・オフセット・ぼかし。1 回の描画で 影 → 縁取り → 本体 を合成。グリフの四角形を縁取り幅・影のずれ・ぼかしの分だけ広げる。頂点に書式の値を載せる (新経路専用の頂点形式、旧経路の UIVertex は変えない)。
3. 内蔵 8x8 (ビットマップ): 縁取り = 8 方向 (±w) の複写を本体の下、影 = 1 枚の複写、太字 = 横 1 グリフ px (× 倍率) ずらしの重ね描き + 送り幅 +1 グリフ px。ぼかしは無視。
4. Inspector: 縁取り幅の上限をツールチップで (SDF のとき)。`bool` の項目が off のときは関連フィールドを無効表示。
5. `--ui-text-demo` に見本を積み増し (大見出しに縁取り + 影、太字と通常の対比、字間・行間の違い)。`ui_text` golden を更新。

## やらないこと (このサブでは)
- 画像 (panel) への縁取り・影。斜体。

## 触る場所 (planner の見立て)
- sub-07 の組版関数、`assets/shaders/ui_sdf.hlsl`、UIRenderer の新経路、`InspectorWindow.cpp`、`LocalizationTable.inl`、ショーケース、`tests/golden/ui_text.png`

## 受け入れ条件 (このサブ)
spec 5. の 21, 24, 27。
1. gold0 / `ui_widgets` maxDiff 0。
2. 組版の一致 selftest に太字・字間・行間 (負値を含む) を追加。
3. SDF と内蔵 8x8 の両方で、縁取り・影・太字・字間・行間が効いた絵 (内蔵は `--font-embedded` の既定フォント要素で)。
4. `ui_text` golden 更新、`replay_verify` PASS、`check_rules`、ビルド 0 警告。

## 検証コマンド
- ビルド Debug / Release、`--selftest` (UI 系)、`check_rules`、`tools\shot_verify.bat`、`tools\replay_verify.bat`

## 実装メモ (coder が追記)

SELF_EVAL: sub-08 (round 1)

## 実装
- 0. 先焼き: `World.h/.cpp` に `ClearCount()` (Clear の回数、表示専用・ハッシュ対象外)。`UIRenderer::PrebakeStyledText` が、World が入れ替わった (World* か ClearCount が前回と違う) 最初の `Render` で、UITextStyle 付きの kind 1/2 の文字を上限なしで焼く。以後は従来の 1 frame 24 字。焼いた字数と時間を `[sdf] scene text prebaked` で INFO に出す。
- 1. 組版: `UITextShape.h/.cpp` の `ShapeInput` に `spacingMilli` / `lineSpacingMilli`、`kBoldAdvanceMilli = 50`。`Shape` は符号付き整数 (int64) で累積し、字間は「各文字の後ろ」、行幅は最後の 1 文字の字間を引く。行送り = 行高 + 行間 (0 未満にしない)。`ShapeStyled` が style を `TextRun{bold}` と整数 2 つへ畳む (`SpacingToMilli`: 非有限は 0、±10000 で頭打ち、1/100 → 1/1000 は floor(x*10+0.5))。Measure (sim) も同じ関数。
- 2. SDF: `ui_sdf.hlsl` を書き直し (影 → 縁取り → 本体を 1 回で合成、太字はしきい値を下げる)。`UIRenderer` に新経路専用の頂点 `SdfVertex` (96 byte) と専用 VB (`sdfVb_`)、`PushSdfQuad`、書式を距離場の単位へ換算する `PushStyledText`。旧経路の `UIVertex` は不変。`Batch::sdf` のとき start/count は `sdfVerts_` の添字。`SdfFontAtlas.h` に `kEdgeValue` / `kValuePerPx`。
- 3. 内蔵 8x8: `PushStyledText` のビットマップ経路に 縁取り (8 方向 ±幅)・影 (1 枚)・太字 (送り幅の増分だけずらした重ね描き)。
- 4. Inspector: `InspectorWindow.cpp:DrawField` で UITextStyle の outline / shadow / autoSize が off のとき関連欄を無効表示。`Components.cpp` の縁取り幅・字間・行間のツールチップ (SDF の上限 = 行高の約 11%)。`UITextShape.h` の `kOutlineMaxLineFraction = 0.11` を距離場の範囲と static_assert で照合。
- 5. ショーケース `DemoContentUi.cpp:BuildUiTextShowcaseScene` (大見出しに縁取り + 影、太字/通常、字間 +40/-10、行間 0/+60、8x8 の縁取り・影・太字・字間・行間、SDF の縁取り + 影) と `tests/golden/ui_text.png` 更新、`tools/shot_verify.bat` の撮影 frame を 3 に戻した。
- `SimSnapshot.h` の TypeId コメントに UITextStyle (103) を追記 (sub-07 の nit)。
- テスト: `UITextSelfTest.cpp` に数値の期待値 (太字・字間 正負・行幅から末尾の字間を引く・折返し・行間 正負と 0 未満の頭打ち・NaN/巨大値)、Measure と ShapeForRender の一致 (7 書式 × 8 文字列 × 3 倍率 × 3 幅 × wrap × 2 フォント)、`World::ClearCount`。

## 技術解説

### 技術
- **整数累積の延長 (符号付き 1000 × 1000 分率)**: sub-07 の「送り幅 × 倍率」を int64 にして、字間・太字をどちらも「行高の 1000 分率の整数」で足す。float へ落とすのは `toPos` / `toWidth` の 1 回だけ。字間・行間は UITextStyle では float (1/100 単位) だが、`SpacingToMilli` で floor(x*10+0.5) の整数にしてから使う (IEEE の乗算と floor だけ。超越関数なし)。負の字間でも累積が破綻しないよう符号付き。
- **行幅から末尾の字間を引く**: 字間は「各文字の後ろ」に付くので、素直に足すと行末に余白が出て中央寄せ・右寄せ・折返しの判定がずれる。`trail` に最後の文字の字間を覚え、行幅 = `cur - trail`。折返しは「この文字を置いたときの行幅 (末尾の字間を引く)」が箱を超えるかで判定する。
- **行間 0 のビット一致**: 行送りの追加分 `lineExtra = max(-lineScale, lineSpacingMilli*lineScale/1000)`。行間 0 のときは厳密に 0 になり、高さ `n*lineScale + (n-1)*0`、位置 `i*lineScale + i*0` は従来の式と同じビット。
- **SDF の縁取り・影・太字を距離場の単位で扱う**: アトラスの値 d は縁で 128/255、内側へ焼き px 1 つで `kValuePerPx` (= 128/6/255 ≈ 0.0837) 増える。画面 px → 焼き px は `1/k` (k = GlyphScale)。
  - 太字 = 本体のしきい値を `kEdge - 0.15*kEdge` に下げる (輪郭が約 0.9 焼き px 太る)。
  - 縁取り = 外側のしきい値 `outlineEdge = bodyEdge - 幅(距離場の単位)`。下限 0.03 (飽和して 0 の外側まで塗らないため)。上限は行高の約 11% (= `kOutlineMaxLineFraction`、焼きの padding = spread 6 px の中に収まる)。
  - 影 = 同じ距離場を UV でずらして読み (`uv - offset`)、`smoothstep(edge - (w+blur), edge + (w+blur))`。ぼかしは距離場の幅を広げるだけ。影は縁取りまで含めた輪郭から落とす。
  - 1 回の描画で 影 → 縁取り → 本体 を「事前乗算の over」で重ね、最後に非事前乗算へ戻して既存の (SrcAlpha, InvSrcAlpha) ブレンドに渡す。本体だけのときは出力が従来と同じ式 (rgb = 色、a = 色.a × coverage)。
- **グリフの外は距離 0**: 影・ぼかしのために四角形を広げると、UV がアトラス上の隣のグリフへはみ出す。頂点に載せた `rect` (UV 範囲を半画素内側へ) で UV をクランプし、範囲の外は `d = 0` とみなす。サンプルは常にクランプ後の UV で行い、`ddx/ddy` を分岐の中で使わない (導関数が未定義にならない)。縁取りは SDF の padding の中に収まるので、広げるのは影のずれとぼかしの分だけ。
- **頂点形式を分けた**: `SdfVertex` (pos, uv, color, outlineColor, shadowColor, rect, edges, blur = 96 byte)。`ShaderManager::BuildInputLayout` は VS のリフレクションから POSITION/TEXCOORD0..3/COLOR0..2 を APPEND_ALIGNED で組むので、HLSL の `VSIn` の宣言順と C++ の構造体の並びを揃えるだけで入力レイアウトができる (C++ 側の入力レイアウト記述は不要)。旧 `UIVertex` と VB は変えない。採らなかった案: (a) 旧頂点へ詰め込む — 全 UI の頂点が膨らむ。(b) 定数バッファで書式を渡す — 要素ごとにバッチが割れ、定数バッファの更新が要る。(c) 影を別パスの別四角形で描く — 仕様 (1 回の描画) と違い、バッチも倍になる。
- **先焼きの検出に `World::Clear` の回数を使う**: シーン読み込みは `Scene::Clear` → `World::Clear` を通る (Play の復元も同じ)。`UIRenderer` は (World*, ClearCount) の組を覚え、違えば `PrebakeStyledText`。World の ID 付けや EngineLoop への通知口を足さずに済み、エディタの Scene / Game 両ビューでも同じ World なら 1 回だけ。採らなかった案: EngineLoop の LoadScene から UIRenderer を呼ぶ — 経路が複数 (Editor / Runtime / Play 復元) あり漏れる。
- **8x8 のずらし量**: sim/描画で送り幅を一致させるため、太字の送り幅の増分はフォントに依らず行高の 5/100。ビットマップ経路の重ね描きのずらし量も同じ値 (`0.05 × 10 × textScale` px) にした。

### コード
- `Shape` (UITextShape.cpp): 入力 `ShapeInput` → 1 文字ずつ `adv = (Advance(cp) + bold) * scaleMilli + spacingMilli*scaleMilli` を `cur` に足す。呼び元は sim の `Measure` (Layout Group の preferred) と描画の `ShapeForRender`。
  ```cpp
  const int64_t gap = static_cast<int64_t>(in.spacingMilli) * scale;
  const int64_t adv = (static_cast<int64_t>(advance.Advance(cp)) + (run.bold ? kBoldAdvanceMilli : 0)) * scale + gap;
  if (doWrap && lineHasGlyph && toWidth(cur + adv - gap) > in.rectW) { closeLine(); ... }
  ```
- `UIRenderer::PushStyledText`: 組版 → SDF 経路なら `SdfStyleBlock` (色・縁・影・ぼかしを距離場の単位に換算) を作り、グリフごとに `PushSdfQuad`。換算の要:
  ```cpp
  const float bodyEdge = SdfFontAtlas::kEdgeValue - (style.bold ? kSdfBoldShift : 0.0f);
  outlineEdge = std::max(bodyEdge - outlinePx / k * SdfFontAtlas::kValuePerPx, kSdfMinOuterEdge);
  ```
  8x8 経路は `emit(dx, dy, color)` で全グリフを積む関数を、影 → 縁取り 8 方向 → 本体の順に呼ぶ。
- `UIRenderer::Render`: 描画ループの手前で `prebakedWorld_` / `prebakedClearCount_` と比べて `PrebakeStyledText`。VB は `upload` ラムダで旧・SDF の 2 本を作る/更新し、バッチ描画で `b.sdf` のとき `sdfVb_` と `sizeof(SdfVertex)` の stride に切り替える (プログラムの切替と同じ場所)。
- `ui_sdf.hlsl` の `PSMain`: `SampleGlyph` で d と dS (影) を読み、w = 画面微分から求めた縁の幅。`Over` で重ねる (事前乗算)。
- `InspectorWindow::DrawField`: `readOnly` を UITextStyle の bool に応じて立てる (既存の `BeginDisabled` の仕組みに乗せるだけ。値は残る)。

### 前提・落とし穴
- **先焼きの上限なしはシーン読み込みの 1 回だけ**: 実行中に Inspector で文字を増やした分や、`Dropdown` の閉じた一覧の中の文字 (これも書式付きなら先焼き対象。UITextStyle が無ければ旧アトラス) は従来どおり 1 frame 24 字。ホットリロード (World::Clear を通らない差し替え) は先焼きしない。
- **sim と描画の組版は 1 本**: 字間・行間・太字を描画側だけで足すと Layout の箱とずれる。足すなら `Shape` / `ShapeStyled` へ。
- **縁取りの上限**: SDF は padding (6 焼き px) までしか距離を持たないので、`kOutlineMaxLineFraction` を超える幅は切れる (`static_assert` で照合)。8x8 に上限は無い。
- **影の四角形拡張は UV クランプとセット**: 広げた分の UV はアトラス上の隣のグリフを指す。`rect` で押さえているので、広げる量や `rect` の半画素内側を触るときは両方見ること。
- **回転/スケール付き要素**: 影のずれは UV 空間なので、要素と一緒に回る (画面固定の影ではない)。
- **要素のアルファ**: 縁取り・影の色のアルファは要素の色のアルファを掛ける (フェードで一緒に消える)。仕様に無い判断。
- **ぼかしは SDF のみ** (8x8 は無視、仕様どおり)。8x8 の縁取りは 8 回の複写で、半透明の縁取りは重なりが濃くなる。
- **決定性**: 描画専用の追加 (World::ClearCount はハッシュ・スナップショット対象外)。sim に入る変更は `Shape` の整数累積だけで、UITextStyle を持つ要素の Measure だけが対象 (旧経路の要素は不変 — gold0 と ui_widgets が maxDiff 0)。

## 仕様との差分
- [追加] `World::ClearCount()` — 「World が入れ替わった」の検出に使う。World に表示専用の `uint32_t` を 1 つ足した (ハッシュ・スナップショットには載らない)。
- [追加] 縁取り・影の色のアルファに要素の色のアルファを掛ける (フェードで一緒に消すため)。
- [逸脱] 8x8 の太字: 仕様は「横 1 グリフ px ずらし + 送り幅 +1 グリフ px」。送り幅の増分を sim と一致させる必要があり (sim は既定フォントが 8x8 か知らない)、行高の 5/100 に統一した。重ね描きのずらし量も同じ値 (8x8 の 1 グリフ px より小さい。倍率 2 で約 1 px)。
- [追加] ツールチップは SDF の上限を「行高の約 11% (fontScale × 1.1)」と英語で書いた (既存のツールチップは英語のみ)。`kOutlineMaxLineFraction = 0.11` は距離場の範囲の手前に置いた値で、確定値ではなく仮置き。
- [追加] Inspector の無効表示に autoSize の最小・最大も含めた (同じ「bool が off」の規則。sub-09 で効く項目)。
- [追加] 先焼きの対象は active でない要素も含める (Dropdown の閉じた一覧など)。
- [追加] `Tight -10` / `Wide +40` など見本の文字列とレイアウト (積み増し)。大見出しの縁取りの幅は 3.0、SDF 見本は 1.6 (縮小撮影でも見えるように)。
- [未実装] Inspector のツールチップの日本語化 (既存のツールチップに日本語版が無いため)。

## 検証
- ビルド: Debug / Release とも Runtime・Editor・Engine を再ビルド。M111 由来の警告 0 (途中の C4456 は直した)。`/p:MyeWarnAsError=true` 付きは未実行 (既知の GameLiftFlowSelfTest の C4244 で Editor は落ちるため、通常ビルドで警告 0 を確認)。
- `Editor.exe --selftest` (Debug、fast): total 134 suites, 1 failed。FAIL は `modalsynth` のみ (既知)。`UI text self test: ALL PASS` (新規 15 チェック + 既存) / `UI self test: ALL PASS` / `Font` / `AssetDatabase` ほか ALL PASS。
- `tools\check_rules.ps1` (pwsh): 0 error、72 warning (既存)。
- `tools\shot_verify.bat`: 33 枚すべて PASS。gold0 (ui_probe ×3、flow_title) と ui_widgets は maxDiff 0。ui_text は新しい golden (frame 3 撮影) で通る (ui_text 以外の golden は更新していない。`--update` は使わず、ui_text だけ Runtime で直接撮り直した)。
- `tools\replay_verify.bat` (MYE_REPLAY_JOBS=3): PASS (all 24 jobs, 407.4 s)。
- 1 frame 目: `--ui-text-demo` を frame 1 / 3 / 10 で撮った画像の SHA-256 先頭 12 桁がすべて同じ (E23E9855356F。最終のショーケースで再確認し、golden とも一致)。1 frame 目から欠けない。
- 先焼きの時間 (WARP、このショーケースの 106 グリフ、2 回ずつ): Release 74.6 / 78.7 ms、Debug 444.3 / 432.5 ms。
- 目視: 1920x1080 で撮って拡大 (大見出しの縁取り + 影、太字と通常の対比、字間 +40 / -10、SDF の縁取り + 影、8x8 の縁取り・影・太字・字間・行間)。golden も確認。
- 未検証: Inspector の無効表示の実画面 (コードは既存の BeginDisabled に乗せただけ。窓を出す確認はしていない)。実機 GPU での見た目と描画時間、ぼかし 1.0 / 縁取りの上限付近の見た目、回転付き要素の影、`--font-embedded` 無しで既定フォントが実 TTF のときの縁取り・影 (SDF 経路は見本で確認、既定 TTF の経路は未撮影)。

## 自己採点
- 仕様適合: 4 (やること 0〜5 を実装。8x8 太字の送り幅は sim との一致のため仕様から逸脱)
- 正しさ: 4 (selftest / golden 33 枚 / replay が通り、拡大目視もした。実機 GPU・極端な値は未確認)
- コード品質: 4 (組版は 1 本のまま、描画専用の頂点形式で旧経路に触れていない。PushStyledText が長め)
- テスト: 4 (組版は数値と一致を固定。SDF/8x8 の絵は golden 1 枚だけで、シェーダ単体のテストは無い)

## 不安・質問
- 8x8 の太字の送り幅を、仕様 (+1 グリフ px) ではなく sim と同じ行高の 5/100 にした。1 グリフ px (行高の約 1/8..1/10) へ寄せたいなら、sim の太字の増分を上げる (全フォント共通) 判断が要る。
- Debug の先焼きは約 440 ms (106 グリフ)。Debug の読み込み時のヒッチとして許容してよいか。
- 要素のアルファを縁取り・影に掛けた判断 (TMP は掛けない) は仕様に無い。

## 触ったファイル
- 変更 (`C:\HAL\MyEngin\` 配下): `assets\shaders\ui_sdf.hlsl`、`src\Engine\Core\Ecs\World.h`、`src\Engine\Core\Ecs\World.cpp`、`src\Engine\Core\Ecs\Components.cpp`、`src\Engine\Engine\UI\UITextShape.h`、`src\Engine\Engine\UI\UITextShape.cpp`、`src\Engine\Engine\UI\UIRenderer.h`、`src\Engine\Engine\UI\UIRenderer.cpp`、`src\Engine\Engine\UI\UITextSelfTest.cpp`、`src\Engine\Renderer\Text\SdfFontAtlas.h`、`src\Engine\Engine\Demo\DemoContentUi.cpp`、`src\Editor\Windows\Scene\InspectorWindow.cpp`、`src\Engine\Engine\Replay\SimSnapshot.h` (コメントのみ)、`tools\shot_verify.bat`、`tests\golden\ui_text.png`
- 一時プローブ: 作っていない (撮影・拡大はスクラッチパッドの画像のみ。リポジトリ内の残りは `git status` で追加ファイル 0 を確認)。

## 申し送り
- sub-09 (Auto Size / Overflow) は `ShapeStyled` の runs / `ShapeInput` へ足す。Overflow の切り詰め・「…」は Shape の出力 (glyphs) を切るのが自然。
- sub-10 (リッチテキスト) の `<b>` は `TextRun.bold` が既に Shape に効く (送り幅 +5/100)。区間ごとの太字は描画側が `g.run` を見る必要がある (いまの `PushStyledText` は `style.bold` を要素全体に使う)。
- 先焼きはシーン読み込みの 1 回だけ。必要なら GameView/エディタ起動時の既定フォントの先焼きは別件。
- ci.yml の `MYE_SHOT_SKIP_UI_TEXT` は未設定のまま (sub-15)。
- Inspector の無効表示と日本語ツールチップの実画面確認は未実施 (ユーザー目視)。

## フィードバック履歴
- round 1: VERDICT OK (planner、2026-12-13)。
  - 判定の根拠: やること 0〜5。先焼きにより、frame 1 / 3 / 10 の画像が一致。golden は 33 枚 PASS (gold0 / ui_widgets は不変、ui_text は frame 3 で更新)。replay は 24 ジョブ PASS。組版の数値と一致の selftest も通った。
  - 8x8 の太字の逸脱は、spec を訂正して受け入れた。
  - should (sub-09 で確かめる): 全部焼き終わった後の先焼き (World::Clear が何度も起きる Play の復元・タイムトラベル) のコストが、走査だけで小さいことを計測する。
  - nit (reviewer へ): Inspector の無効表示の実画面、既定フォントが実 TTF のときの縁取り・影、回転した要素の影。
