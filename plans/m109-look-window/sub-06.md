# sub-06: Game ビューの左右比較と Scene ビューの「ルックを表示」

- 依存: sub-05
- 状態: 未着手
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

## フィードバック履歴
