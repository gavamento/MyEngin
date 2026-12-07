# sub-06: Game ビューの左右比較と Scene ビューの「ルックを表示」

- 依存: sub-05
- 状態: OK (commit 2862870d)
- 往復: 0

## やること
spec §4.1「比較 (Game ビュー)」「Scene ビューのルック表示」と §4.3「Game ビュー」「Scene ビュー」。描画側の下地 (方針変更・LookOverride の sourceCamera) は sub-04 で済んでいる前提。

1. ルック窓の [比較] トグル (セッション中だけ覚える)
2. 比較 ON の間、`GameViewWindow::OnRenderViews` は 2 回描く:
   - 左 = 適用中: `look = null`、**viewKey 1**、`clockViewKey = 3` (sub-04)、別の RT (サイズは Game ビューと同じ)
   - 右 = 試し: `look = 試し`、viewKey 3
   - ゲーム内 UI (`uiRenderer`) は両方に重ねる (比較で UI だけ片側に出ない)
3. 表示: 分割線の x で左の画像の左側と右の画像の右側を切り貼り (ImGui の UV 範囲で 2 枚描く。合成用の GPU パスは要らない想定)。縦の分割線 2 px (テーマのアクセント色) とつまみ、ドラッグで 0.05〜0.95。上端左右に半透明の札「適用中」「試し中」
   - 分割線のドラッグはゲームの入力 (Game ビューの `InvisibleButton` とカーソルロック、`GameViewWindow.cpp` のコメント参照) と衝突しないこと。Play 中に分割線をつかんでもゲームにクリックが渡らない
4. viewKey 1 を借りる前提の安全策: エディタで `renderSceneToBackbuffer` が true になっていたら比較を無効にして WARN (1 回)。SelfTest で前提を固定
5. 比較 OFF に戻したら RT を解放 (または保持の理由を実装メモへ)。viewKey 1 の履歴は次の比較開始で初期状態から (前回の残りを使わない)
6. **Scene ビューの「ルックを表示」**
   - `EditorSettings` に保存する bool (既定 false)。Scene ビューのツールバー (`SceneViewWindow::DrawToolbar`) と、ルック窓のツールバー [Scene ビューにも出す] の両方から同じ値を切り替える
   - ON のとき `SceneViewWindow` が `FrameTarget::look` に「sourceCamera = ルック対象カメラ、ルック窓に試しがあれば試し・無ければ適用中」を入れる。Lit 以外では入れない (sub-04 の規則でも無視されるが、渡さない方が明快)
   - 試しを出しているときは Scene ビュー左上にも「試し中」の札
   - ツールチップ (spec §4.3 の文言)。新規文字列は Tr() 日英
7. SelfTest

## やらないこと (このサブでは)
- 2 枚並べ・ルック窓内の表示 (§7 #1 の別案)
- Scene ビューの左右比較

## 触る場所 (planner の見立て)
- `src/Editor/Windows/Scene/GameViewWindow.h/.cpp`
- ルック窓 (sub-05) のツールバー
- `src/Editor/Windows/Scene/SceneViewWindow.cpp` (`DrawToolbar` 1849 行付近、`OnRenderViews` の FrameTarget 265 行付近)、`src/Editor/App/EditorSettings.h` (保存する設定)
- `src/Engine/Engine/Rendering/RenderSystem.*` (viewKey 1 の履歴の初期化口が要れば。`ResetRenderHistory` の viewKey 単位版など)
- `src/Engine/Core/Localization/LocalizationTable.inl`

## 受け入れ条件 (このサブ)
1. 比較 ON で、試しに「彩度 0」を入れたとき、分割線の左はカラー・右はグレー。分割線を動かすと境目が動く — スクショ (一時プローブ + `--screenshot`) と、切り貼りの計算の SelfTest
2. 左右の gTime が一致する (同じフレームの 2 回の描画で `viewFrameIndex` が同じ) — SelfTest
3. 比較を ON/OFF しても Game ビュー (viewKey 3) の TAA 履歴・自動露出の履歴が乱れない (比較前後で、比較しない描画と同じ結果) — SelfTest (WARP)
4. エディタで `renderSceneToBackbuffer = true` のときは比較が無効になり WARN が出る — SelfTest
5. Play 中に分割線をドラッグしてもゲームにクリックが渡らない — 手動確認手順 (docs/test_checklists.md 用に実装メモへ書く)
6. Scene ビューの「ルックを表示」: OFF (既定) で従来とビット一致 / ON (Lit) でルック対象カメラのポスト・表面の上書きが出る / 試しがあれば試し / Unlit・Wireframe では出ない / EditorSettings の保存往復 — SelfTest + スクショ (Scene ビュー ON/OFF の 2 枚)
7. 既存の絵・replay が変わらない — `--selftest-full` + `tools\replay_verify.bat`

## 検証コマンド
- ビルド (Debug / Release)
- `bin\x64\Debug\Editor.exe --selftest` → `--selftest-full`
- `tools\check_rules.ps1`
- `tools\replay_verify.bat`

## 実装メモ (coder が追記)

SELF_EVAL: sub-06 (round 1)
実装:
  - src/Engine/Engine/Loop/EngineLoop.h/.cpp:EngineContext::renderSceneToBackbuffer — EngineConfig の同名の値を ctx へ写した読み取り専用の欄 (既定 true)。Editor が左右比較を使えるかの判定に使う
  - src/Engine/Engine/Rendering/RenderSystem.h/.cpp:ResetViewHistory(viewKey) — viewKey 1..3 の LOD の段・画面サイズカリング・前フレームの world 行列・前 viewProj だけを捨てる。範囲外は何もしない
  - src/Editor/Windows/Scene/GameViewWindow.h/.cpp:OnRenderViews — 左右比較。renderOne ラムダで「1 枚描く + ゲーム内 UI を重ねる」を共通化し、比較 ON なら 左 (rtLeft_、viewKey 1、look なし、clockViewKey = 3) → 右 (rt_、viewKey 3、試し) の順に描く。比較の開始フレームで ResetViewHistory(1)。比較 OFF で rtLeft_ を解放。renderSceneToBackbuffer が true なら比較を無効にして WARN を 1 回
  - GameViewWindow.cpp:OnImGui — 分割線の x で左の画像の左側 [0, uvSplit] と右の画像の右側 [uvSplit, 1] を AddImage の UV 範囲で 2 枚貼る。2 px のアクセント色の縦線とつまみ (円 + 左右の三角)、分割線のつかみ (幅 12 px の InvisibleButton、ドラッグで 0.05〜0.95)、上端左右に半透明の札「適用中」「試し中」(分割線の向こうへはみ出さないようクリップ)。分割線のつかみで押したクリックは gameArea_ を w = h = 0 にして、ゲームへ渡さない
  - GameViewWindow.h/.cpp:ComputeCompareLayout / CompareSplitFromMouse / CompareAllowed — 切り貼りの計算を ImGui なしの純関数に分けた (SelfTest 用)。分割線は整数画素へ丸める
  - src/Editor/Windows/Look/LookWindow.h/.cpp — [比較] トグル (compare_、セッション中だけ覚える、保存しない) と [Scene ビューにも出す] チェックボックス (EditorSettings::lookInSceneView と同じ値。切り替えで Save)。LookWindowEnv に settings を追加
  - src/Editor/Windows/Look/LookSession.h/.cpp:SceneOverride(includeTrial) — Scene ビューへ渡す重ね。試しがあれば RenderOverride と同じ物、無ければ sourceCamera だけ入れた「適用中」。対象カメラが無ければ null
  - src/Editor/App/EditorSettings.h/.cpp:lookInSceneView — bool、既定 false、Load / Save (キー "lookInSceneView")
  - src/Editor/Windows/Scene/SceneViewWindow.h/.cpp — SetLook、OnRenderViews で `target.look = (viewMode_ == 0) ? look_ : nullptr`、ツールバーに ToolbarToggle「ルックを表示」(ツールチップ付き、切替で settings.Save)、DrawLookBadge (試し (isTrial) のとき、ツールバー直下 (操縦バナーがあればその下) に「試し中」の札)
  - src/Editor/App/EditorApp.cpp — lookEnv.settings を渡す。Game ビューへ SetLook(試し, 比較)、Scene ビューへ SetLook(lookInSceneView なら SceneOverride(窓が開いているか))。アクタ編集中はどちらも null
  - src/Engine/Core/Localization/LocalizationTable.inl — Look_Compare / Look_CompareTip / Look_AppliedLabel / Look_ShowInScene / Look_ShowInSceneAlso / Look_ShowInSceneTip (日英)
  - src/Engine/Engine/Rendering/SurfaceOverrideSelfTest.cpp:L7 — 比較の入切が viewKey 3 の履歴を乱さないことを WARP の描画で確認 (Forward / Deferred)
  - src/Editor/Windows/Look/LookSelfTest.cpp:節 9 — 切り貼りの計算、ガード、比較トグル、SceneOverride、EditorSettings の往復 (計 20 項目超)

技術解説:
  - 技術: 切り貼りは「2 枚の RT を ImGui の UV 範囲で並べる」 — 左右の絵は別々の RT に描かれており、画面に出すときだけ分割線の x で割る。ImDrawList::AddImage(tex, p0, p1, uv0, uv1) に左は uv (0,0)-(s,1)、右は (s,0)-(1,1) を渡す (s = 分割線の UV)。GPU の合成パスは要らず、分割線を動かしても再描画は要らない。却下した案: 全画面の合成シェーダー (パスと RT が増えるだけ)、RT の一部を CopySubresourceRegion でコピーして 1 枚にする (毎フレームのコピー)。分割線は整数の画素へ丸め (splitPx = floor(w * split + 0.5)、uv = splitPx / w)、左の右端 UV と右の左端 UV が同じ値になるので隙間も重なりも出ない
  - 技術: 描画通番 (viewSerial_) を使うテンポラル履歴の隔離 — TAA・自動露出・フロクセル等の履歴は viewKey ごとの枠に持ち、「前の描画の通番 + 1 == 今の通番」のときだけ使う。比較の左は viewKey 1 の枠を使うので viewKey 3 の履歴には触れない。左の時計 (gTime・ジッタ列) だけ clockViewKey = 3 で右の通番に揃える (sub-04)。揃え先の通番は右の描画後に進むので、左を先に描く。比較を切って入れ直すと間に右の描画が挟まって通番が飛び、左の TAA・露出は自然に初期状態から始まる。通番で守れない viewKey 単位の控え (LOD の段・サイズカリング・前 world 行列・前 viewProj) は ResetViewHistory(1) で比較の開始時に捨てる
  - 技術: ImGui の SetNextItemAllowOverlap と InvisibleButton の重ね — 画像全体の InvisibleButton (本体クリックで窓が動くのを防ぐ既存の仕組み) の後に、分割線の上へ幅 12 px の InvisibleButton を重ねる。先の画像ボタンに SetNextItemAllowOverlap を付けておくと、後から重ねたボタンがホバーとドラッグを取る。ImGui 1.92.8 の公式の書き方
  - コード: GameViewWindow::OnRenderViews — 入力 = look_ / compareRequested_ / ctx。手順: (1) 比較を要求していて CompareAllowed でなければ WARN (1 回) (2) 比較が通れば rtLeft_.Resize し、開始フレーム (前回 false) なら ResetViewHistory(1) (3) 左 = renderOne(rtLeft_, viewKey 1, look なし, clock 3) (4) 右 = renderOne(rt_, viewKey 3, look_, 既定の時計)。renderOne は Render の後に直近のカメラの射影で UIRenderer を重ねる (UI は両方に出る)。比較 OFF なら rtLeft_ を解放する (GPU メモリを持ち続けない)。viewKey 1 の履歴は比較の開始ごとに捨てるので、残しておく理由が無い
      renderOne(rtLeft_, 1, nullptr, 3);                 // 左 = 適用中。右の通番に時計を揃える
      hasCamera_ = renderOne(rt_, 3, look_, FrameTarget::kNoClockView); // 右 = 試し
  - コード: GameViewWindow::OnImGui の分割線 — compare = compareActive_ && rtLeft_.IsValid()。画像ボタンの後に "##compareDivider" を重ね、IsItemActive の間は CompareSplitFromMouse(マウス x) を compareSplit_ に入れる。ゲームの入力は Win32 の生入力を gameArea_ で絞って読むので、ImGui のボタンだけでは入力を止められない。そこで、既存の「画像の外で押したボタンを押し続けている間は gameArea_ を 0 にする」判定の pressedInside から「分割線のつかみの帯 (dividerX ± 6 px)」を除いた。つかみで押すと押している間ゲームへクリックが渡らず (EngineLoop が 0 の範囲でクリックを全捨て・カーソルロックを保留)、画像の外で押したのと同じ扱いになる
  - コード: Scene ビュー — EditorApp が SetLook(SceneOverride(窓が開いているか)) を渡し、SceneViewWindow::OnRenderViews が Lit (viewMode_ == 0) のときだけ target.look に入れる。描画側 (sub-04) は cameraOverride のビューでも look があれば sourceCamera の CameraPostFx・fxstack・表面の上書きを注入する。ルックを表示 OFF (既定) では look が null で従来と同じ経路 (ビット一致は sub-04 の L3 が固定済み)。SceneOverride は窓を閉じていると試しを出さず、適用中だけを出す
  - コード: GameViewWindow::CompareAllowed — 比較は viewKey 1 を借りる前提 (Runtime はバックバッファが viewKey 1)。エディタの EngineConfig は renderSceneToBackbuffer = false。EngineContext へ同名の値を写し、false のときだけ比較を許す純関数にした。SelfTest が真偽を固定する
  - 選ばなかった案: 比較の左を Scene ビューの viewKey 2 で描く (Scene ビューが同じフレームに別のカメラで viewKey 2 を使うので履歴が壊れる)。比較 OFF でも RT を持ち続ける (幅 × 高さ × (カラー + 深度) を使い続ける)。分割線を ImGui のスプリッターにする (画像の中に置けない)
  - 前提・落とし穴: (1) 左を先に描く順序は clockViewKey の契約 (RenderSystem.h) で、入れ替えると左右の gTime が 1 ずれる。 (2) 比較 ON で試しが無いときも分割は出る (右の look = null)。無駄な 2 回描画だが、トグルした直後に何も起きないよりは意図が分かる。 (3) 左 (look なし) が適用中のスクリプト上書き (CameraFxState) を掃除する側で、右 (試し) は掃除しない (sub-04 の規則)。比較 OFF + 試しありのときは掃除するビューが無いが、試しが終われば元の経路が掃除する。 (4) OnImGui は OnRenderViews より後に SetLook を受けるので、札と分割線の表示は 1 フレーム遅れる (既存の試し中の札と同じ)。 (5) 分割線のつかみで押したクリックを止める判定は、押した位置が MouseClickedPos (フレーム頭に確定) で分かる前提。カーソルロック中 (ゲームが毎フレームカーソルを中央へ戻す) はそもそもつかみに届かない
  - 前提・落とし穴: Scene ビューの歪み系ポストはピッキング・ギズモと見た目がずれる (ツールチップで注意済み)。EditorSettings は個人設定 (.mye\editor_settings.json) なのでチームには共有されない

仕様との差分:
  - [追加] EngineContext::renderSceneToBackbuffer (Engine 層の欄) — 仕様は「エディタで renderSceneToBackbuffer が true になっていたら比較を無効にして WARN」だが、EngineConfig の値は Editor から読めない。ctx へ写す最小の変更で可逆 (ABI・SimSnapshot には無関係)
  - [追加] RenderSystem::ResetViewHistory(viewKey) — sub-06 の「触る場所」が示す「viewKey 単位版」を作った。TAA・自動露出などの描画通番で判定する履歴はこれで消さず、通番の連続判定に任せている (比較を入れ直す間に右が 1 回以上描かれるので必ず途切れる)。Game ビューが非表示のまま比較をトグルした場合だけ「途切れ」は起きないが、その間は何も描かれていない = 履歴は直前の描画のまま (従来の viewKey 3 と同じ)
  - [追加] 比較 ON で試しの変更が無いときも分割とラベルを出す (仕様は比較 OFF のときだけ試し中の札と書いている。比較 ON + 変更なしの挙動が仕様に無い)。最小の解釈: ON の間は常に 2 枚 + ラベル。右の look は null (= 適用中)
  - [追加] Scene ビューの札は、ツールバー直下 (操縦バナー中はその下) に置いた — 仕様は「Scene ビュー左上」だが、左上はツールバーのオーバーレイが覆う
  - [追加] 窓を閉じている間は Scene ビューの「ルックを表示」は適用中だけを出す (試しは出さない)。Game ビューが「窓を閉じている間は試しを描かない」(sub-05) のと揃えた
  - [未実装] 受け入れ条件 5 の Play 中の実機クリック確認 (ゲームへクリックが渡らないこと) は実行していない。手順は下に書いた。判定のコードの意図は gameArea_ = 0 の既存の経路への合流のみで、ヘッドレスの SelfTest では実ウィンドウの入力を確かめられない

検証:
  - build Debug / Release (Editor.vcxproj) → 成功 (エラー 0)
  - MYE_SELFTEST_ONLY=look,surfaceoverride,surfaceoverriderender Editor.exe --selftest → 3 スイート全て PASS (look = 追加した 17 項目 (切り貼りの計算 5・ガード 1・比較トグル 2・SceneOverride 4・設定の往復 5) を含む、surfaceoverriderender = L7 が Forward / Deferred で PASS)
  - 負例の確認: 一時的に L7 の左を viewKey 3 で描くように変えると、Deferred で L7「viewKey 3 の絵はビット一致」が FAIL (Forward は PASS のまま = Forward は露出・TAA の履歴の差が出にくい)。履歴の汚染を L7 が検出できることを確認して、元に戻した
  - Editor.exe --selftest-full → 152 スイート中 FAIL 2 (modalsynth、terminalconpty。台帳の既知で範囲外)。他は全て PASS
  - tools\check_rules.ps1 → 0 error (警告 72、規則 7 / 17 の既存分のみ。今回の差分に起因する行は無し)
  - tools\replay_verify.bat (MYE_REPLAY_JOBS=3) → [PASS] 24 ジョブ全て (Debug / Release 17 シーン + snapshot 往復 + jobs A/B + compute A/B + time travel + 規則検査)
  - スクショ (Editor.exe --warp --lang ja --scene _lookprobe.scene.json --width 1600 --height 900 --frames 60 --shot-frame 50、scratchpad\work を CWD に、一時プローブ TEMP-LOOK-PROBE で窓・比較・飽和度 0 の試しを自動設定):
      * C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\s6_cmp.png — Game ビューに比較 ON、分割線 0.5。左 (適用中) はカラー (水色の箱)、右 (試し = 彩度 0) は灰色。縦の分割線 + つまみ、左上「適用中」(緑)、右上「試し中」(橙)
      * C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\s6_cmp_left.png — 分割線 0.3。境目が左へ動き、箱はすべて灰色 (右側) になる。ラベルは位置を保つ
      * C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\s6_scene_on.png — Scene ビュー、ルックを表示 ON + 試し (彩度 0) → 灰色の絵 + ツールバー直下に「試し中」の札。ツールバーの「ルックを表示」が ON 色
      * C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\s6_scene_off.png — 同じ試しで OFF (既定) → 従来どおりカラー、札なし
      * C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\s6_scene_applied.png — 試し無し、適用中の fxstack (暖色の tint) を ON → 暖色の絵、札なし
      * 補足: 最初の撮影 (C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\s6_cmp.png の旧版) は適用中に暖色の tint を入れていたため左右の差が分かりにくく、適用中を空にして撮り直した (上の 5 枚が最終)
  - 後始末: remove_probe6.py で TEMP-LOOK-PROBE を全削除 (grep で 0 件)、assets/scenes/_lookprobe.* 無し。git status は M のみ (追跡外ファイル無し)
  - 未実行: Play 中の実機クリック確認 (下の手順)。エディタの EngineConfig が false であることを SelfTest で固定する手段が無い (EditorMain.cpp:73 で false。EngineContext の値でガードしているので、将来 true にすれば比較が WARN つきで止まる)

手動確認手順 (docs/test_checklists.md 用):
  1. Editor.exe でカメラのあるシーンを開き、Window メニューから「ルック」を開く。ルック窓の [比較] を ON、Game タブを前面にして、窓で何か 1 つ試しを入れる (例: 組み込みポストの色 (彩度) を 0)
  2. Game ビューが縦の分割線で割れ、左「適用中」・右「試し中」の札が出る。分割線またはつまみをドラッグして、0.05〜0.95 の間で境目が動くこと。分割線の上でカーソルが左右矢印になること
  3. ゲームのクリックを受けるスクリプトのあるシーン (例: UI ボタンやクリックでカウントが増える物) で Play を押す。Game ビューの画像のゲーム領域を一度クリックして反応を確認する
  4. 分割線の帯を押したまま左右へドラッグする。ゲームにクリックが渡らない (カウントが増えない、ボタンが反応しない)。離しても、押している間のクリックはゲームに届かない
  5. 分割線から離れた画像の上をクリックすると、従来どおりゲームがクリックを受け取る
  6. [比較] を OFF → ON を繰り返しても Game ビューの絵が乱れない (TAA 有効のカメラなら、OFF の直後・ON の直後の 1 フレームを除いてちらつかない)
  7. Scene ビューのツールバー「ルックを表示」を ON にすると、対象カメラのポスト・表面の上書きが Scene ビューにも出る。試しがあれば「試し中」の札。Unlit / ワイヤーにすると出ない。ルック窓の [Scene ビューにも出す] と同じ値で連動する。エディタを再起動しても値が残る

自己採点 (1-5):
  仕様適合: 4 — 6 項目と受け入れ条件 1・2・3・4・6・7 を実装・検証した。5 (Play 中の実機クリック) と Scene ビューの札の位置 (左上 → ツールバー直下) は差分あり
  正しさ: 4 — WARP の描画 (L7 が負例でも検出)・純関数・ガード・設定の往復・スクショ 5 枚・selftest-full・replay_verify が緑。Play 中の実入力は未確認
  コード品質: 4 — 純関数の分離、renderOne による重複排除、既存の gameArea_ 経路への合流。OnImGui の分割線の周りが長くなった (切り出し余地あり)
  テスト: 4 — 切り貼り・ガード・トグル・SceneOverride・設定の往復・履歴隔離 (負例確認済み) を固定。実ウィンドウの入力と、GameViewWindow 自体の 2 回描画は SelfTest 化できていない (スクショで確認)
不安・質問:
  - 受け入れ条件 5 (Play 中の分割線ドラッグ) は実機未確認。reviewer か司会が上の手順で見られるか
  - 比較 ON + 試し無しのときも分割とラベルを出す差分 (仕様に無い挙動) を planner が良しとするか。別案: 試しが無い間は比較を出さない (トグルの意味が掴みにくい)
触ったファイル:
  - src/Engine/Engine/Loop/EngineLoop.h
  - src/Engine/Engine/Loop/EngineLoop.cpp
  - src/Engine/Engine/Rendering/RenderSystem.h
  - src/Engine/Engine/Rendering/RenderSystem.cpp
  - src/Engine/Engine/Rendering/SurfaceOverrideSelfTest.cpp
  - src/Engine/Core/Localization/LocalizationTable.inl
  - src/Editor/App/EditorApp.cpp
  - src/Editor/App/EditorSettings.h
  - src/Editor/App/EditorSettings.cpp
  - src/Editor/Windows/Look/LookSession.h
  - src/Editor/Windows/Look/LookSession.cpp
  - src/Editor/Windows/Look/LookWindow.h
  - src/Editor/Windows/Look/LookWindow.cpp
  - src/Editor/Windows/Look/LookSelfTest.cpp
  - src/Editor/Windows/Scene/GameViewWindow.h
  - src/Editor/Windows/Scene/GameViewWindow.cpp
  - src/Editor/Windows/Scene/SceneViewWindow.h
  - src/Editor/Windows/Scene/SceneViewWindow.cpp
  - plans/m109-look-window/sub-06.md (実装メモのみ)
申し送り:
  - sub-09 (docs): ADR-043 / engine_spec / test_checklists.md へ「手動確認手順」を転記してほしい。EngineContext::renderSceneToBackbuffer と RenderSystem::ResetViewHistory を engine_spec の該当節へ。EditorSettings に lookInSceneView (個人設定)
  - Scene ビューの「試し中」の札はツールバー直下に出す。ツールバーが 3 行以上に折り返しても GetItemRectMax で追従する
  - Forward は露出・TAA の履歴の差が出にくいので、L7 の感度は Deferred が本体 (負例で確認済み)
  - sub-07/08 の撮影で比較を使うなら Game ビュー (Game タブ前面) で [比較] を ON にする。プローブは scratchpad の add_probe6.py / remove_probe6.py / make_probe6.py (リポジトリには残していない)

## フィードバック履歴
- round 1: VERDICT OK。受け入れ 1〜4・6・7 を確認 (s6_cmp.png / s6_scene_on.png を planner が目視、L7 は負例で Deferred の感度を確認済み)。5 は受け入れ条件どおり手動確認手順を実装メモに書いた形で満たす (実機の操作は sub-09 の test_checklists と reviewer)。差分 5 件はすべて了承し spec §4.1 / §4.3 に反映。nit: 比較中の「適用中」の札が Game ビューの統計の表示 (fps / entities) とゲーム内 UI の SCORE に近接して重なり気味 — 札の高さ分だけ統計の表示を下げるか、札を半透明のまま小さくする (reviewer の判断に委ねる)。件名 "M109g: ルックの左右比較 (Game ビューの分割) と Scene ビューのルック表示"
- review-1 (2026-12-08): 差し戻し。修正は sub-11 にまとめる。#1 [major] 受け入れ 5 が未達: 分割線が押した点から 6 px 以上動くと遮断が外れる (MouseClickedPos を毎フレーム動く dividerX と比べている)。押した 1 フレーム目は、前フレームの gameArea_ でマスクされるので漏れる。round 1 で「手動確認手順の記述で満たす」とした planner の判定が甘かった (コードの経路を追えば分かった)。nit (札と統計表示の近接) は reviewer が既存の振る舞いと判定したので、扱わない
