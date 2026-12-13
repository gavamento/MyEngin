# sub-15: 文書・全体検証・版 0.95.4

- 依存: sub-01〜sub-14
- 状態: OK (commit 32662690)
- 往復: 1

## やること
0. (sub-14 round 1 からの持ち越し、should。コードの小修正なので、文書より先に行う)
   - (a) 受け手が無いときの WARN の抑止を、「C# ホストが Ready」から「呼び先に C# のスクリプトが付いている」に狭める (spec 4.1 18)。selftest で、C++ の受け手も C# のスクリプトも無い呼び先に WARN が 1 回出ることを確かめる。
   - (b) Inspector の UIEvents で、注意アイコンが付くと見出し「メッセージ名」が切れる (ja)。アイコンの有無で見出しの幅が変わらないようにする。例: アイコンを値の側に置く、見出しの列幅を固定する。ja / en を撮影して目視する。
     - あわせて、UiEventDemo の登録フィールド名が Inspector で切れる (「確定した本文の…」) ので、短い名前にする。
   - (c) R7: エディタで UiEventDemo の `UI_MESSAGES` に名前を 1 つ足し、ホットリロードすると、Inspector の ▼ の候補に出ることを手動で確かめる。結果を SELF_EVAL に書き、test_checklists の手動項目にも入れる。
1. **ADR-044** (`docs/adr/ADR-044-ugui-editing-text-events.md`、番号は着手時の末尾から): 板方式 (別 RT 合成 vs 直接射影)、Rect Tool の出し方 (道具に依らず UI なら Rect Tool)、プリセットの矩形維持への変更、フォントアセットの送り幅をファイルから整数で導く (表ファイルとの比較)、sim と描画の組版を 1 本にした理由と既定フォントだけ残る非対称、旧経路を残して UITextStyle で切り替える (golden tol 0)、SDF とビットマップの効果の作り分け、イベント = スクリプトメッセージ (関数ポインタ表を却下)、InputField の表示を描画の上書きにした理由、クリップボード / IME を sim の外に置いた理由、ABI v38 の線引き (C# の Set を閉じる)。
2. **engine_spec.md**: §6.11 / §6.12 の追記 (または新節「UI の編集とテキスト」)、§9 エディタ (シーンビューの板・Rect Tool・アンカー・ナビ表示・GameView 解像度)、CLI 一覧 (`--scene-view-ui`、`--ui-text-demo`)、ABI の表 (v38 = 212)、番号の表 (「after M111: ABI v38、TypeId <末尾>、SimSnapshot v82、ADR-044」)、検証表 (golden の枚数、`ui_text`)。§6.3 の D3D 許可リストに変更があればそこも。
3. **作者向け docs** (例 `docs/ui-authoring.md`): シーンビューでの UI 編集 (板・選択・Rect Tool・アンカー・プリセットの修飾キー・ネイティブサイズ・ナビ表示)、フォントアセットの置き方とライセンス、UITextStyle の各項目、リッチテキストのタグ一覧、イベント配線と `UI_MESSAGES` の書き方 (C++ の例と C# の OnMessage)、InputField (内容の種類・複数行・クリップボード・IME・`UIEditingInput` でゲームの入力を止める例)。
4. **`docs/test_checklists.md`**: 手動確認 (IME、クリップボード、GameView 固定解像度の実操作、シーンビューの操作感、板用 RT の 1 倍 / 2 倍の切替が拡大縮小で往復しないこと = ヒステリシス (sub-01 round 2 の持ち越し))。
5. `AGENTS.md` は変更不要か確認 (規則の追加が無ければ触らない)。`docs/dogfooding.md` に外部プロジェクト向けの注意 (Rebuild Scripts、フォントアセット、アンカープリセットの挙動変更)。
6. **全体検証**: `Editor.exe --selftest-full`、`check_rules`、`tools\shot_verify.bat` (gold0 + `ui_widgets` + `ui_text`)、`tools\replay_verify.bat`、`tools\net_verify.bat`、Debug / Release ビルド 0 警告。既知の別件 FAIL は一覧と「M111 着手前の HEAD でも同じ」根拠。
7. **版 0.95.4**: `src/Engine/Engine/App/Project.h` の `kEngineVersion`、`engine_spec.md` 冒頭の Version 行、`tools/collab_fixture.ps1` の `engineVersion`、コミット件名。
8. (sub-15 round 1 で reviewer の実走へ移した。spec の変更履歴を参照) 最終の通し確認: `--ui-demo` を Runtime.exe で実走し、マウス / キー / パッドで InputField と配線ボタンを触る。Editor でシーンビューの板・Rect Tool・アンカー・ナビ表示を一通り触った絵。

## やらないこと (このサブでは)
- 新機能の追加。見つかった不具合の修正は該当サブへの差し戻しとして planner に上げる。

## 触る場所 (planner の見立て)
- `docs/adr/`、`engine_spec.md`、`docs/`、`src/Engine/Engine/App/Project.h`、`tools/collab_fixture.ps1`

## 受け入れ条件 (このサブ)
spec 5. の 43〜45。

## 検証コマンド
- 上記 6. の全部。文書のリンクは相対パス (規則 17)。

## 実装メモ (coder が追記)
### round 1 (coder)
- 持ち越し (a): TickRunner.cpp の `EntityHasManagedScript` (呼び先のアーキタイプの型に `ManagedHost::IsManagedComponent` が 1 つでも) で、WARN の抑止を「C# ホストが Ready」から呼び先単位へ狭めた。HeadlessSimSetup::warnUiEvents (既定 false、検証用) を足し、UIEventsSelfTest で、呼び先 UiEventHandler (C++ OnMessage あり) では WARN 0 件、呼び先を自分自身 (C++ も C# も無い) にして 2 回押しても WARN がちょうど 1 件、を確認 (Log の ReadSince で数える)。C# の分岐 (managed 付きで抑止) は C# ホストの無い selftest では通せない = コード確認のみ。
- (b): Inspector の「メッセージ名」は見出し → 注意アイコン の順に (見出しの列位置が「残り幅の 35%」で、アイコンを前に置くと残り幅が縮んで見出しが切れていた)。UiEventDemo の登録フィールド名を「本文の長さ」「本文ハッシュ」へ。ja / en を撮影して目視 (注意アイコン付きの行で見出しが切れない、フィールド名が切れない)。
- (c) R7: 実エディタ (Debug Editor、--ui-demo --select ToggleSolo) で UIEvents の ▼ を開く → 5 件 → UI_MESSAGES に "OnR7Probe" を足して「Rebuild Scripts」→ 「hot reload complete (v2)」→ ▼ に 6 件目として出た。確認後に宣言を戻し、一時プローブ (DemoContentUi の 2 行) も除去して再ビルド。test_checklists に手順を書いた。
- 文書: docs/adr/ADR-044-ugui-editing-text-events.md、engine_spec.md (§6.17、§9.5、マイルストーン表・番号の表・ADR 一覧・M75h-j の行)、docs/ui-authoring.md、docs/test_checklists.md「M111」、docs/dogfooding.md #22、.github/workflows/ci.yml (MYE_SHOT_SKIP_UI_TEXT の説明コメントのみ)。AGENTS.md は規則の追加が無いので変更なし。
- 版: master / HEAD とも 0.94.4 を確認 → 0.95.4 (Project.h / engine_spec.md 冒頭 / tools/collab_fixture.ps1)。
- 検証: Debug selftest-full 154 suites 中 3 FAIL = modalsynth (既知・M111 と無関係) + browserembedproc + terminalconpty。後 2 つは stdout をリダイレクトした非表示の起動に起因し、窓付きの単独再実行で PASS。check_rules 0 error。replay_verify (MYE_REPLAY_JOBS=3) 24 ジョブ中 23 PASS + demo は並列起動直後に cmd のバッチ読取りの失敗 (label chain)、`--job demo` を chcp 437 の単独で再実行して PASS (chcp は 65001 へ戻した)。shot_verify 33 枚 PASS。net_verify PASS。

## フィードバック履歴
- round 1 (2026-12-13): OK
  - 0.(a)〜(c) と 1〜7 を確認した。
  - 8 は reviewer の実走へ移した。
  - nit: C# のスクリプトが付いた呼び先で WARN を抑止する分岐は、まだ実走していない。replay_verify の demo ジョブが、cmd のバッチ読み取りの乱れで 1 回落ちた (単独で再実行して PASS)。

## 持ち越し (planner、sub-13 round 1)
- 作者向け docs の InputField の節に「既知の制限」として、次の 3 点を書く。
  - spec R9: エディタで ImGui の入力欄に打っている間も、ゲームにキーのエッジが届く。
  - IME を要求する API は無い。
  - 整数欄などでも IME は有効になる (uGUI と同じ)。
- `docs/test_checklists.md` に、IME の手動項目を足す。
  - 未確定の下線と候補窓 (Runtime / GameView)
  - 編集していないときは IME が無効
  - ImGui の欄の日本語入力が壊れていない
  - 複数行・パスワードの欄、高 DPI
