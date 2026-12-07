# sub-05: ルック窓 (一覧・試し・適用・戻す・保存)

- 依存: sub-02, sub-03, sub-04
- 状態: 未着手
- 往復: 0

## やること
spec §4.1「一覧」「詳細」「グループ割当」「試し・適用・戻す・保存」と §4.3「ルック窓の画面」。比較 (sub-06) と標準シェーダーの中身 (sub-07 / sub-08) 以外の全部。

1. **ルックのセッション層** (ImGui に依存しない。ヘッドレスで試験する)
   - 対象カメラの解決 (Game ビューと同じ規則)、適用中のスナップショット、試し (全文コピー)、試しの変更件数、土台の変化の検出
   - 操作: 付け外し / 値の変更 / 範囲・挿入点・グループ・膨張 px / 追加 (ライブラリから。新規 id `<短名>#n`) / 削除 / 複製 / 並べ替え (ポストは priority の振り直し、表面は並び順) / 行を適用中の値に戻す / 既定値に戻す
   - 組み込みポストの ON/OFF の写し方 (bool を持つもの / 強さ 0 が off のもの。直前の値をセッションに覚える) — spec §2
   - 適用: カメラのエンティティの Undo 記録 (CameraPostFx の追加・変更、fxStack 参照の設定) と fxstack 文書の before/after を **1 つの Undo エントリ**にする (`UndoStack` の拡張。例: `UndoDocOp::Kind::FxStack` を記録に添付できるようにする。Undo / Redo で `FxStackLibrary` の文書を戻す)。文書だけが変わってエンティティが同じでもエントリが積まれること
   - 新規 fxstack の予約: `<シーン名>.fxstack.json` (シーンと同じフォルダ、既存の `MakeUniqueAssetPath`)。シーン未保存 (パス無し) のときの扱いを決めて実装メモへ (例: 保存時に「名前を付けて保存」の後で決める)
   - 戻す / 「試しを捨てて読み直す」
   - Play 中は適用・保存を拒否
2. **保存の統合**: `EditorApp::SaveCurrentScene` / `SaveSceneAs` が `FxStackLibrary` の未保存文書も書く (新規は作る、`scmhint::Changed`)。失敗時はトースト。未適用の試しがあるままのシーン切替・エディタ終了で「適用 / 破棄 / キャンセル」
3. **Inspector の fxstack 編集**を `FxStackLibrary` の文書経由にする (未保存の適用が見える。Inspector の保存は従来どおり即ファイル書き + 未保存を消す)
4. **Properties ウィジェットの共有**: `InspectorWindow::DrawPropertiesEditor` を Editor の共有ウィジェットへ切り出し、Inspector とルック窓の両方から使う (挙動は変えない)
5. **ルックのライブラリ表** (`LookLibrary`、Editor 層): 標準の項目 (短名・種類・表示名 StrId・説明 StrId・既定の挿入点・既定の forceTransparent・カテゴリ) の表と、自作 (プロジェクト索引の `*.surface` / `*.post` から標準を除いたもの) の列挙。標準の中身はこのサブでは空でよい (sub-07 / sub-08 が足す)
6. **複製して自作にする** (自作・標準どちらの行でも使える汎用機能): プロジェクトの `assets\shaders\` へ一意名で写し、行のシェーダを差し替え、値を保つ。索引を作り直す (`RebuildProjectShaderIndex`)。自作の行に「エディタで開く」(既存の外部エディタ起動の経路)
7. **ルック窓の UI** (`src/Editor/Windows/` 配下の適切な場所。メニュー「ウィンドウ > ルック」)
   - spec §4.3 の画面構成: ツールバー / 左 = 一覧 3 区分 / 右 = 詳細 / グループ割当 / 空の区分の説明 / エラー赤帯 / 試しで変わった行と値の印 / 対象数と除外数 (表面) / Deferred 専用の灰色表示 / 「結果は Game ビューに出ます」と「Game ビューを開く」/ コンピュートの件数表示
   - ライブラリのポップアップ (タブ 標準 / 自作、カード、追加・複製して自作にする)。**表面のカードと行には球のサムネイル**を出す (`AssetPreviewCache` の経路。サーフェスのライブ描画が今の `GetOrRequestMaterial` で出ないなら、派生マテリアルと同じ横テーブル登録で描けるよう拡張する)。ポストのサムネイルは sub-07
   - 見た目: 既存テーマの意味色・揃え・余白を整え、Inspector と並べて違和感のない完成品 (ユーザーの好み: モックの再現では差し戻された)
   - 窓が閉じている間は試しを描画に出さない
8. Game ビューへ試しを渡す: 窓が開いていて試しに変更があるとき、Game ビューの `FrameTarget::look` に試しを入れる (sub-04)。試しに変更があれば Game ビュー左上に「試し中」の札
8b. (sub-04 round 1 の申し送り)
   - 試しの文書を `LookOverride::fxStack` で渡す。試しの文書を変えたら、そのたびに `LookOverride::fxRevision` を進める (進めないと描画側が古い写しを使い続ける)。適用 = `resources.fxStacks.SetDocument`、新規 = `Reserve(guid, path)`、Inspector の保存後 = `MarkSaved`。カメラに CameraPostFx が無いときの試しの初期値は `RenderSystem::LookBaselinePostFx()`
   - **対象数・除外数の出所**: 今の `surfaceOverrideStats_` は「最後に描いたビュー」の値なので、Scene ビューのルック表示が後に描くと窓の数字がそちらに変わる。統計を viewKey 別 (4 枠) に持たせ、窓は Game ビュー (viewKey 3 = 比較中も試し側) の値を読む
   - **Undo 後の未保存**: Undo / Redo で文書を戻しても、`FxStackLibrary` の文書は未保存のままにする (保存済みの内容へ戻ったかは判定しない)。次の保存で同じ内容を書き直すだけで害がなく、シーンの未保存印と挙動を揃える。`Discard` 相当は足さない
9. 新規 UI 文字列は全部 `LocalizationTable.inl` + `Tr()` (日英)
9b. (sub-01 round 1 の残り) Inspector の fxstack 一覧で、`surface` 行と未知 kind の行の種別ラベルと右側の表示 (挿入点ではなく範囲) を正しく出す。今は Post のラベルと `BeforeTonemap p=100` で出る
10. SelfTest

## やらないこと (このサブでは)
- Game ビューの左右分割 (sub-06)
- 標準シェーダーの中身とポストのサムネイル (sub-07 / sub-08)
- 名前付きプリセット

## 触る場所 (planner の見立て)
- 新規: ルックのセッション層・ルック窓・`LookLibrary` (Editor 層)
- `src/Editor/Undo/UndoStack.h/.cpp` (文書の before/after を記録に添付)
- `src/Editor/App/EditorApp.h/.cpp` (窓の登録・メニュー・保存・終了/切替の確認)
- `src/Editor/Windows/Scene/InspectorWindow*.cpp/.h` (Properties ウィジェットの切り出し、fxstack 編集の付け替え)
- `src/Editor/Widgets/` (共有ウィジェットの置き場所)
- `src/Editor/Windows/Scene/GameViewWindow.cpp` (look の受け渡し・札)
- `src/Editor/Asset/AssetPreviewCache.*` (サーフェスの球サムネイル)
- `src/Engine/Core/Localization/LocalizationTable.inl`
- `build/*.vcxproj` (`tools\gen_project_files.ps1`)

## 受け入れ条件 (このサブ)
1. セッション層: 付け外し・値・範囲・追加・削除・複製・並べ替え・行の戻し・既定値・組み込みの ON/OFF の写し (強さ 0 型で値が戻る) — SelfTest (ヘッドレス)
2. 試し → 適用 → Undo 1 回で CameraPostFx と fxstack 文書の両方が戻る → Redo で両方進む。カメラに CameraPostFx が無い場合は付いて、Undo で外れる — SelfTest
3. 適用で `IsSceneDirty` が立ち、保存でシーンと fxstack (新規なら作成) が書かれて未保存が消える — SelfTest (一時フォルダのシーンで) 
4. 戻すで試しが適用中に戻る。土台が外で変わると検出される — SelfTest
5. Play 中は適用・保存が拒否される — SelfTest
6. グループ割当: 選択した 3 個に G2 を入れる → Undo 1 回で戻る。窓の操作で全ビット 0 になったらコンポーネントが外れる (Inspector のトグルで 0 にしたときは外さない。spec §4.2)。`RenderGroupComponent::mask` は uint32_t で下位 8 ビットだけ使う — SelfTest
6b. (sub-02 round 1 の残り) Inspector の RenderGroup の 8 トグルの見た目と、マルチ選択での Undo を、窓のスクショと同じ一時プローブで確かめる — スクショ + 手動手順
7. 複製して自作にする: プロジェクトの assets\shaders に一意名で写り、行が写しに替わり、値が保たれ、索引に載る — SelfTest
8. Inspector の fxstack 編集が未保存の適用を表示し、Inspector の保存で未保存が消える — SelfTest または手動手順
9. 窓のスクショ: 3 区分・詳細・ライブラリのポップアップ・表面の球サムネイルが見える — 一時プローブ + `--screenshot` (画像パスを実装メモへ。プローブはコミットしない)
9c. (ユーザーの追加依頼、2026-12-07 司会経由: シェーダーごとの適用の見た目を司会が撮って Google Drive へ入れる) 9 の撮影手順を、**司会がそのまま繰り返せる形**で実装メモの「撮影手順」節に書く。中身は 3 つ:
   - 使ったシーン (一時物ならその作り方)、コマンド行 (`--screenshot` / `--frames` / `--shot-frame` などの引数込み。Runtime.exe の撮影は `--frames N` (N > `--shot-frame`) を必ず付ける)、出力先
   - 一時プローブのソース全文 (コミットしないので、実装メモに貼って再現できるようにする)
   - 「1 本のシェーダーを適用した見た目」を撮る手順。窓を通さずに撮れる経路があればそれを優先する。例: 一時の `*.fxstack.json` に 1 行 (全体の表面上書き、またはポスト 1 本) を書いたシーンを Runtime.exe で撮る。シェーダー名を差し替えるだけで次の 1 本が撮れること
   この時点で揃うシェーダーは自作と既存の見本だけ (標準 21 本は sub-07 / sub-08 で入る) — 手順だけ確立して、実際に 1 本撮って画像パスを実装メモへ書く
10. 新規 UI 文字列が日英そろう — `tools\check_rules.ps1`
11. 既存の絵・replay が変わらない — `--selftest-full` + `tools\replay_verify.bat`

## 検証コマンド
- `tools\gen_project_files.ps1`
- ビルド (Debug / Release)
- `bin\x64\Debug\Editor.exe --selftest` → `--selftest-full`
- `tools\check_rules.ps1`
- `tools\replay_verify.bat`
- 窓を出す起動はリポジトリ外の作業フォルダで (imgui.ini を汚さない。M104 の申し送り)

## 実装メモ (coder が追記)

## フィードバック履歴
