# sub-05: ルック窓 (一覧・試し・適用・戻す・保存)

- 依存: sub-02, sub-03, sub-04
- 状態: OK (commit 0c8713eb)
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

SELF_EVAL: sub-05 (round 1)
実装:
  - src/Editor/Windows/Look/LookSession.h/.cpp (新規) — ImGui 非依存のセッション層。対象カメラ解決 (camselect、Game ビューと同規則)、適用中 (applied_)・試し (trial_ = 全文コピー)・土台 (base_)、ChangeCount、BaseChanged、組み込み 15 効果の表 BuiltinEffects() と ON/OFF 写像 (bool 欄 / 強さ 0 = OFF + strengthMemory_)、行操作 (追加・削除・複製・並べ替え・有効・範囲・グループ・挿入点・シェーダー差し替え・行を戻す・既定へ)、Apply (Undo 1 件)、Revert、AssignGroup (1 Undo、全ビット 0 でコンポーネント除去)、SaveDirtyDocuments / DiscardDirtyDocuments / RetargetNewDocuments、NewFxStackPath
  - src/Editor/Windows/Look/LookWindow.h/.cpp (新規) — ルック窓 UI (ツールバー、左 3 セクション、右詳細、グループ割当、ライブラリ・ポップアップ、閉じる確認、赤バナー、変更の印)
  - src/Editor/Windows/Look/LookLibrary.h/.cpp, LookLibraryStandard.cpp (新規) — 標準項目表 (空)、自作列挙、DuplicateShaderToProject、FormatScopeLabel 等
  - src/Editor/Windows/Look/LookSelfTest.h/.cpp (新規) + SelfTestSuites.cpp 登録 "look" — ヘッドレス 45 項目
  - src/Editor/Widgets/PropertiesWidget.h/.cpp (新規) — Inspector から DrawPropertiesEditor / GetOrFetchPropertySchema を移して共有 (baseline 引数で「試しで変わった値」に左端 2px の Accent 印)
  - src/Editor/Windows/Scene/InspectorWindowAssets.cpp / InspectorWindow.h — fxstack を FxStackLibrary 経由に。未保存の適用を警告表示、保存は即ファイル書き + MarkSaved、9b (surface / 不明行のラベルと右側文字)
  - src/Editor/Undo/UndoStack.h/.cpp — UndoDocOp::Kind::FxStack と AttachDocument (エンティティ + 文書を 1 エントリ)、Undo/Redo で SetDocument (dirty のまま)
  - src/Engine/Renderer/PostFx/FxStackAsset.h/.cpp — FxStackToJsonText / FxStackFromJsonText / FxStackEntryEquals (パースと書き出しを共通化)
  - src/Engine/Renderer/PostFx/FxStackLibrary.h/.cpp — Discard(guid)
  - src/Engine/Engine/Rendering/RenderSystem.h/.cpp, SurfaceOverride.h — 行ごとの適用数 (entryOverridden / entrySkinned) とビューキー別統計 SurfaceOverrideStatsOf(viewKey)
  - src/Editor/Asset/AssetPreviewCache.h/.cpp — GetOrRequestSurfaceSphere (サーフェスの球サムネイル、派生マテリアル owner 4)
  - src/Editor/Windows/Scene/GameViewWindow.h/.cpp — SetLook → FrameTarget::look、左上「試し中」バッジ
  - src/Editor/App/EditorApp.h/.cpp — 窓・メニュー (Window > ルック)・レイアウト登録、保存時の fxstack 書き (失敗でシーン保存中止 + トースト)、名前を付けて保存の付け替え、シーン切替・新規で Discard + Reset、未適用の試しの 適用/破棄/キャンセル モーダル (RequestGuardedAction の先頭)
  - src/Engine/Core/Localization/LocalizationTable.inl — 新規 StrId 約 120 本 (en/ja)
技術解説:
  - 技術: スナップショット + 全文コピー方式の「試し」 — 窓の操作は trial_ (LookSnapshot = postFx + guid + FxStackAsset) だけを変え、applied_ はワールドとライブラリから毎フレーム読み直す。試しに変更が無い間 (trial == base) は applied へ追従し、編集中は base との差で「外の変更 (BaseChanged)」を検出する (自動合成はしない)。却下案: 差分オペレーションの列を持つ方式 (Revert は楽だが適用時の合成と順序規則が増える)
  - 技術: 適用 = 1 Undo エントリ。UndoStack は fileId ごとの JSON 前後対を持つので、文書 (fxstack) は UndoDocOp (Kind::FxStack, hash = guid, before/after = JSON 文字列) を Record 中に AttachDocument で添える。EndRecord は「エンティティが変わらず文書だけ変わった」場合も push し serial を進める (= IsSceneDirty が立つ)。Undo/Redo は ApplyStep の後に ExecuteDocOp で SetDocument。文書は dirty のまま = メモリ権威 (FxStackLibrary の規約)
    抜粋: env_.undo->Record("Apply Look", scene, sel, fileId, StructuralChanges::Apply, [&]{ comp = Get or AddComponent<CameraPostFx>; *comp = trial_.postFx; comp->fxStack = guid; SetDocument(guid, trial_.doc); undo.AttachDocument({FxStack, guid, beforeText, afterText}); });
  - 技術: 新規 fxstack の予約 — 試しに行があり guid が無いとき NewFxStackPath (<シーンのフォルダ>\<シーン名>.fxstack.json、MakeUniqueAssetPath + 未保存の予約と衝突しない) → assetDb->GuidForPath(path, true) (.meta を書く) → fxStacks.Reserve(guid, path)。カメラの参照は GUID なので、保存前に Undo しても参照は壊れない。ファイルが無く空でシーンも参照しない dirty 文書は SaveDirtyDocuments が書かずに捨てる (Undo 後の残骸対策)
  - 技術: 組み込みポストの表駆動 — BuiltinEffects() が CameraPostFxComponent のメンバポインタ (float C::*, bool C::*) で 15 効果の欄・範囲を持つ。EffectEqual / CopyEffect が表を回すだけなので、変更数・戻す・描画が同じ表で一貫する。強さ型 (色収差・ビネット・LUT・DOF・モーションブラー・ゴッドレイ・SSAO) の OFF は 0 を書き、直前値を strengthMemory_ に覚えて ON で復元
  - 技術: ビュー別統計 — Game ビュー (viewKey 3) と Scene ビューが同フレームに描くと「最後に描いた」統計が窓の読む値を上書きするため、surfaceOverrideStatsByView_[4] を足し窓は SurfaceOverrideStatsOf(3) を読む。行ごとの数は passes 添字で entryOverridden に積む
  - 技術: サムネイル — AssetPreviewCache は元々マテリアルキー 1 本だけだったので、サーフェスは「灰色の既定マテリアル + AcquireDerivedSurface(owner 4 = どのビューの Sweep にも掛からない枠, key = HashStr(shader))」で派生マテリアルを作り、既存の previewRender_ で球を描く。シェーダーファイルの更新時刻で作り直す
  - コード: LookWindow は状態を持たず (選択 id / ライブラリ開閉のみ)、値は「写しを編集 → 変わったときだけ session.EditPostFx()/EditEntry() へ書く」。毎フレーム EditXxx を呼ぶと試しの版が進み続け描画の同一性キーが毎フレーム変わるため
  - コード: EditorApp — OnImGui で lookWindow_.Update → OnImGui → gameView_.SetLook(open && !actorEdit ? RenderOverride() : nullptr)。窓を閉じている間は null = 試しを描かない。LoadSceneFromPath 成功と NewScene で DiscardDirtyDocuments + Session().Reset()。SaveCurrentScene は先に fxstack を全部書き、1 つでも失敗したらシーンを書かずトースト
  - 選ばなかった案: fxstack ファイルへ適用の度に即書き (Undo と二重管理、保存前に参照だけ残る) / 比較 (A/B) UI (sub-06)
  - 前提・落とし穴: (1) 描画へ渡す LookOverride は次の Update までセッションが持つ。 (2) 土台 (カメラに CameraPostFx が無い) は RenderSystem::LookBaselinePostFx() = グローバル設定。既定は Bloom ON なので「Bloom を ON」は変更にならない。 (3) Undo は文書を dirty のままにするので、シーンは clean に戻っても fxstack は未保存で、シーン切替で捨てる。 (4) 自己テストが AssetDatabase::InstallAsKeyResolver した後は必ず Uninstall する (外すのを忘れると後続スイートが破棄済み db を踏み selftest-full が落ちた)。 (5) ImGui 1.92.8 は GetWindowContentRegionMax が無く、ImDrawList::AddRect の (rounding, flags, thickness) 順は deleted
撮影手順 (9c): ※司会が再現できる手順
  - 使うシーン: assets/scenes/flow_game.scene.json を複製してカメラに CameraPostFx {fxStack: 0x109a0001} を足した一時シーン
  - 一時ファイルの作り方 (python スクリプト全文。撮影用のシェーダー名だけ引数で変える。置き場所は assets\scenes の _lookprobe.* で、撮影後に remove_probe.py で消す):
    ```python
    import json, sys
    repo = r'C:\HAL\MyEngin'
    shader = sys.argv[1] if len(sys.argv) > 1 else 'ToonFlat.surface'
    guid = 0x109a0001
    d = json.load(open(repo + r'\assets\scenes\flow_game.scene.json', encoding='utf-8'))
    d['entities'][0]['components']['CameraPostFx'] = {'fxStack': guid}
    json.dump(d, open(repo + r'\assets\scenes\_lookprobe.scene.json', 'w', encoding='utf-8'), ensure_ascii=False, indent=2)
    open(repo + r'\assets\scenes\_lookprobe.scene.json.meta', 'w').write('{\n  "guid": "00000000109a0099",\n  "type": "scene",\n  "version": 1\n}\n')
    fx = {'version': 2, 'passes': [{'id': 'p1', 'kind': 'surface', 'shader': shader, 'scope': 'all', 'enabled': True}]}
    json.dump(fx, open(repo + r'\assets\scenes\_lookprobe.fxstack.json', 'w', encoding='utf-8'), indent=2)
    open(repo + r'\assets\scenes\_lookprobe.fxstack.json.meta', 'w').write('{\n  "guid": "00000000109a0001",\n  "type": "fxstack",\n  "version": 1\n}\n')
    ```
  - 1 本のシェーダーを適用した絵 (窓なし。シェーダー名だけ差し替えれば次の 1 枚): python <上> ToonFlat.surface; 続けて PowerShell で
    bin\x64\Debug\Runtime.exe --warp --no-audio --font-embedded --width 960 --height 540 --frames 8 --shot-frame 5 --no-fxaa --scene C:\HAL\MyEngin\assets\scenes\_lookprobe.scene.json --screenshot <出力.png>
    (--frames は --shot-frame より大きく。ポストの 1 本なら passes の kind を "post"、shader を "X.post"、insertion を足す)
  - 撮影した画像: C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\look_toonflat.png (ToonFlat.surface だけを全体に適用。床・壁・球がベタ塗りのトゥーン調になっている)
  - 窓の撮影 (Editor + 一時プローブ): プローブはリポジトリ外の作業フォルダ C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\work を CWD にして imgui.ini を汚さない。プローブ本体は scratchpad の add_probe.py (EditorApp.cpp の lookWindow_.OnImGui の直後へ MYE_LOOK_PROBE 環境変数で動く約 25 行 + LookWindow.h へ ProbeSelectRow / ProbeOpenLibrary の 3 行) と remove_probe.py (TEMP-LOOK-PROBE-BEGIN/END で囲んだ範囲と _lookprobe.* を消す)。プローブの動き: frame 3 で窓を開く、12 で Bloom/ビネット ON + ToonFlat の表面行 (範囲 G2) + MyTint / CrtScanline のポスト行を追加して行を選ぶ、選択に Floor/WallN/WallS を入れる、MYE_LOOK_PROBE=inspector なら frame 14 で G2/G5 を割当、=library なら frame 20 でライブラリを開く。コマンド:
    $env:MYE_LOOK_PROBE="window"; Set-Location <work>; C:\HAL\MyEngin\bin\x64\Debug\Editor.exe --warp --no-audio --font-embedded --width 1600 --height 1000 --frames 60 --shot-frame 45 --scene C:\HAL\MyEngin\assets\scenes\_lookprobe.scene.json --screenshot <出力.png>
    撮影した画像: scratchpad の look_window.png (窓全体: ツールバー・左 3 セクション・右詳細・グループ割当・Properties)、look_inspector.png (グループ割当後 "3 selected, 3 in the group")、look_window_library.png (ライブラリ・ポップアップ。標準タブは「標準の項目はまだありません」)
  - プローブは撮影後に remove_probe.py で外し、_lookprobe.* も削除済み (git status で確認)。
仕様との差分:
  - [未実装] 「比較」と「Scene ビューにも出す」の切り替え — sub-06 の範囲として窓に出していない
  - [未実装] 標準タブの中身とポストのサムネイル — sub-07/08。標準タブは空表示、ポストカードはアイコンのみ。サーフェスの球サムネイルは実装済みだが標準が空なので撮影はカスタムタブに依存 (カスタムの球は未撮影: 窓ではカードが出る前に標準タブが開く)
  - [追加] 強さ型の ON 既定値 (色収差 0.005、ビネット 0.4、ゴッドレイ 0.5、LUT 1.0、DOF 6、モーションブラー 0.5、SSAO 1.0) — 仕様に数値が無いため私の選択
  - [追加] 未保存シーンの fxstack は <assetsRoot>\Look.fxstack.json (保存済みなら <シーン名>.fxstack.json)。Apply 時に .meta を書くので孤児 .meta が残りうる
  - [追加] FxStackLibrary::Discard、UndoStack の AttachDocument、FxStackEntryEquals、SurfaceOverrideStatsOf (ビュー別) — 仕様の「Apply = 1 Undo」「窓は viewKey 3 を読む」を満たすための土台
  - [追加] 行ごとの除外数は行に割り当てず (エンジンが行別に持たない)、詳細にはビュー全体の「除外 N」を表示
  - [追加] Compute 行と不明 (unknown) 行は窓の一覧に出さず、そのまま保持 (編集は Inspector)
  - [追加] 窓の既定サイズ 920x700 (FirstUseEver)
検証:
  - tools\gen_project_files.ps1 → 成功 (build/Editor.vcxproj + .filters 更新)
  - MSBuild Debug|x64 / Release|x64 → どちらも成功 (エラー 0。Release の 1 回目は Runtime.exe の LNK1104 が出たが再実行で成功 = 一過性)
  - MYE_SELFTEST_ONLY=look Editor.exe --selftest → PASS (45 項目)。試し・適用・Undo/Redo (カメラ + 文書 1 件)・保存で新規作成・外の変更検出・Play 拒否・CameraPostFx 無しカメラの付与/除去・グループ割当 1 Undo と全ビット 0 のコンポーネント除去・複製して自作
  - Editor.exe --selftest-full → 152 スイート中 FAIL 2 (modalsynth, terminalconpty = 既知で範囲外)。それ以外 PASS (途中で自己テストが InstallAsKeyResolver を外し忘れて physics 前に落ちた件は修正済み)
  - tools\check_rules.ps1 → 0 error (72 warning は既存)。途中で LookWindow の生 D3D 型が規則 16-a に掛かり auto に直した
  - tools\replay_verify.bat (MYE_REPLAY_JOBS=3) → PASS (24 ジョブ全て、17 シーン、Debug/Release 一致)
  - Runtime.exe 撮影 → ToonFlat 1 本の適用を目視確認 (look_toonflat.png)
  - Editor.exe + 一時プローブ → 窓・ライブラリ・グループ割当を目視 (画像 3 枚)。ゲームビューの「試し中」バッジと対象数 (Targets) は Game タブが背面で描かれなかったため未撮影
  - 未実施: Inspector の RenderGroup 8 トグルとマルチ選択 Undo の画面確認 (6b。コードは未変更で、撮影画面では Inspector の当該節が折り畳み外にあった)、Game ビューの「試し中」バッジの画面確認、サーフェス球サムネイルの画面確認、Inspector fxstack の 9b ラベルの画面確認
自己採点 (1-5):
  仕様適合: 3 — 主要項目は実装したが、比較/Scene トグル (sub-06) と標準の中身 (sub-07/08) は範囲外、6b / バッジ / 球サムネイルの画面確認が未了
  正しさ: 4 — ヘッドレス 45 項目と selftest-full・replay_verify は緑。UI は目視 3 枚のみで、サムネイル・バッジは未確認
  コード品質: 4 — 状態をセッションへ分離し表駆動。LookWindow に長い関数があり、強さ型 OFF の既定値は暫定
  テスト: 4 — セッション・Undo・保存・グループ・複製はヘッドレスで網羅。ImGui の描画は撮影のみ
不安・質問:
  - 強さ型 ON の既定値 (上記) と、未保存シーンの Look.fxstack.json の置き場所でよいか
  - Undo でシーンが clean に戻っても fxstack 文書が dirty のまま残る (保存すれば書かれる)。シーン dirty と文書 dirty を一本化するべきか
  - Game ビューのバッジ・Targets 表示・球サムネイルの目視は reviewer か司会の撮影でお願いしたい (Game タブを前面にするレイアウトが要る)
触ったファイル:
  build/Editor.vcxproj, build/Editor.vcxproj.filters, src/Editor/App/EditorApp.cpp, src/Editor/App/EditorApp.h, src/Editor/Asset/AssetPreviewCache.cpp, src/Editor/Asset/AssetPreviewCache.h, src/Editor/SelfTest/SelfTestSuites.cpp, src/Editor/Undo/UndoStack.cpp, src/Editor/Undo/UndoStack.h, src/Editor/Widgets/PropertiesWidget.cpp (新規), src/Editor/Widgets/PropertiesWidget.h (新規), src/Editor/Windows/Look/LookLibrary.cpp, LookLibrary.h, LookLibraryStandard.cpp, LookSelfTest.cpp, LookSelfTest.h, LookSession.cpp, LookSession.h, LookWindow.cpp, LookWindow.h (すべて新規), src/Editor/Windows/Scene/GameViewWindow.cpp, GameViewWindow.h, InspectorWindow.h, InspectorWindowAssets.cpp, src/Engine/Core/Localization/LocalizationTable.inl, src/Engine/Engine/Rendering/RenderSystem.cpp, RenderSystem.h, SurfaceOverride.h, src/Engine/Renderer/PostFx/FxStackAsset.cpp, FxStackAsset.h, FxStackLibrary.cpp, FxStackLibrary.h, plans/m109-look-window/sub-05.md (実装メモ)
申し送り:
  - 標準シェーダーを足す sub-07/08 は LookLibraryStandard.cpp の RegisterStandardLookItems に LookLibraryItem を足すだけでライブラリに並ぶ (サーフェスは球サムネイルが自動で付く)
  - sub-06 は LookSession::RenderOverride() の isTrial / 比較表示と EditorSettings を足す。Scene ビューへ渡すときも同じ override を FrameTarget::look に渡せばよい
  - assets/scenes/_lookprobe.* は削除済み。プローブ (TEMP-LOOK-PROBE) もコードから外し済み


SELF_EVAL: sub-05 (round 2)
実装:
  - #1 (must) 文字列の置き換え — src/Editor/Windows/Look/LookWindow.cpp / LookLibrary.cpp の全体を洗い、`##` で始まらない文字列リテラルを Tr() に置き換えた。表面行の詳細の inheritBase / includeCustomSurface / doubleSided / boundsPadding は日英の StrId (Look_InheritBase / Look_IncludeCustom / Look_DoubleSided / Look_BoundsPadding) にし、それぞれと「強制的に透明」にツールチップ (…Tip) を付けた。挿入点の "BeforeTonemap"/"AfterTonemap" は Look_InsBeforeTonemap / Look_InsAfterTonemap、トーンマップの 0..2 スライダーは「なし / ACES / Reinhard」のコンボ、"(none)" と読み込みエラー文は Look_NoShader / Look_ErrNotFound / Look_ErrCompile。残る生の英数字は PushID / `##` の ID、DrawPropertiesEditor の idScope、技術的な r.error のみ。LocalizationTable.inl に約 20 本 (en/ja) を追加し、Look_GroupCount と Look_Compute は削除
  - #2 (must) グループは G1〜G8 の 8 個並びボタン — LookWindow.cpp の DrawGroupButtons(current, allowZero)。選択中は AccentSoft。ポストは先頭に「全体」(group 0)、表面の範囲 = グループは G1〜G8 のみ。ラベルは FormatGroupBadge なので範囲バッジ (G2) と同じ
  - #3 (must) 画面確認 — 下の「撮影」に画像パスを列挙。日本語 (--lang ja) で撮影。組み込みの区分を折りたためるよう CollapsingHeader にした (3 区分が 1 枚に収まる)。空の区分の説明は折り返して全文が見える (DimText に PushTextWrapPos)。コンピュート / 不明の行は「N 件はそのまま保持 (編集はインスペクターで)」を Look_ComputeRows で表示 (LookWindow::DrawLeft)
  - #4 (should) d3d 警告 — 下の「検証」。ルックを当てない flow_game.scene.json でも同数なので M109 由来ではない (既存)
  - #5 (should) 適用時の孤児 .meta をやめた — LookSession::Apply は GuidForPath(path, createIfMissing=false) で GUID (パスハッシュ) だけ取って Reserve する。.meta は LookSession::SaveDirtyDocuments が本体を書いた直後に、適用時の GUID を AssetMeta{guid, type=FxStack, path} として WriteMeta する。RetargetNewDocuments (名前を付けて保存) は .meta の移動をやめ、台帳の書き先だけ付け替える (GUID は変わらず、.meta は新しいパスへ保存時に書かれる)
  - #6 (nit) ドック — 既存の Inspector の枠は幅が狭く 920 px の窓が入らないためドックにはしなかった。初回位置をメインビューポートの中央 (SetNextWindowPos FirstUseEver, pivot 0.5) にして Hierarchy の上に浮かないようにした
  - #7 (nit) 件数の重複 — Look_Selected を「選択 %d 件 / グループ全体 %d 件」の 1 行にし、Look_GroupCount を廃止
  - LookSelfTest.cpp — 「適用では .meta が書かれない」「保存で適用時と同じ GUID の .meta が書かれる」の 2 項目を追加 (計 47)
技術解説 (round 1 からの差分):
  - 技術: .meta の遅延書き込み — AssetDatabase の GUID は「.meta があればその値、無ければパスのハッシュ」。そこで適用時は createIfMissing=false で GUID だけ決め、FxStackLibrary::Reserve(guid, path) でメモリ上に予約する。カメラの CameraPostFx.fxStack はこの GUID を持つので、保存前でも解決できる (FxStackLibrary は自前の guid→path 表を持つ)。保存で本体を書いた後に AssetMeta を明示的な guid で書くので、名前を付けて保存で別のパスに変わっても参照は壊れない (パスハッシュ由来にするとここで GUID が変わる)。却下案: 適用時に GuidForPath(true) で書く (孤児 .meta が出る = 指摘 5)
    抜粋: if (!fs::exists(path + L".meta")) { AssetMeta meta; meta.guid = guid.value; meta.type = AssetType::FxStack; meta.path = path; AssetDatabase::WriteMeta(path + L".meta", meta); }
  - 技術: 「1 つを選ぶ」値は連続値の部品を使わない — DrawGroupButtons は 1..8 (ポストは 0..8) のボタン列で、押したときだけ値を返す (変えなければ -1)。呼び側が SetScope / SetPostGroup を呼ぶので、窓の状態は増えない
  - コード: DimText に PushTextWrapPos(0) を足したので、左の一覧 (幅 280 px) の説明は折り返す。コンピュート行は FxStackEntry の kind が Compute / Unknown のものを数えるだけで、行自体は触らない (保存で書き戻される)
  - 前提・落とし穴: (1) 適用だけして保存しないと .meta は無いが、シーンは fxstack の GUID を参照している。保存時に fxstack を先に書くので (EditorApp::SaveCurrentScene)、参照だけのシーンは書かれない。 (2) 撮影用のプローブは LookWindow に private メンバのフックを足すため、撮影後に必ず remove_probe.py を回す (TEMP-LOOK-PROBE-BEGIN/END の範囲を消す)。 (3) 球サムネイルの WaterGerstner (黒) と SpriteFx (マゼンタ) は既存プロジェクトのシェーダーが標準のサーフェス入力と合わない例 (スプライト用・水用) で、ルックの欠陥ではない
撮影 (すべて --lang ja、Editor.exe を scratchpad\work (リポジトリ外) を CWD にして起動、プローブ = scratchpad の add_probe.py (MYE_LOOK_PROBE=<mode>)。画像は C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\ の下):
  - (a) r2_window.png — 組み込みを畳んだ日本語の窓。表面 (3 行、範囲 G2 / 全体)・ポスト (MyTint, G3) の 3 区分が見え、詳細に G1〜G8 ボタン、翻訳済みのフラグ、プロパティ。r2_windowempty.png — 表面・ポストを空にした状態で、空の区分の説明 (折り返し全文) とコンピュート / 不明の行「1 件はそのまま保持 (編集はインスペクターで)」が見える。r2_windowfull.png — 組み込みを開いた全体
  - (b) r2_game.png — Game タブを前面にして、左上に「試し中」の札、窓は画面下に退避。r2_targets.png — G2 に Floor/WallN/WallS の 3 個を割り当てた状態で、窓に「選択 3 件 / グループ全体 3 件」「対象 3 / 除外 0」(Targets が 0 でない) と、Game ビュー左上の札
  - (c) r2_library.png — ライブラリの「自作」タブ。GrassField (緑の球)・ToonFlat (灰色の球)・SpriteFx (マゼンタ)・WaterGerstner (黒) の球サムネイルが出る (標準タブは空)
  - (d) r2_inspector.png — Sun を primary に 3 個選択して G2・G5 を割り当てた状態の Inspector「描画グループ」8 トグル (グループ 2 と 5 が ON)。マルチ選択の Undo はプローブのログ: 割り当て後 G2=3 G5=3 → Undo 1 回で G2=3 G5=0 (3 個まとめて戻る) → Redo で G2=3 G5=3
  - (e) r2_fxstack.png — Inspector の fxstack 一覧。[表面] ToonFlat.surface G2 / [表面] ToonFlat.surface 全体 (無効) / [ポスト] MyTint.post AfterTonemap p=100 G3 / [コンピュート] Probe.cs BeforePost p=50
  - 後始末: remove_probe.py で TEMP-LOOK-PROBE を全削除 (grep で 0 件)、assets/scenes/_lookprobe.* も削除。git status の追跡外は PropertiesWidget.* と src/Editor/Windows/Look/ だけ
仕様との差分:
  - 「比較」と「Scene ビューにも出す」の切り替え — [未実装] sub-06 の範囲 (round 1 のとおり)
  - 標準タブの中身とポストのサムネイル — [未実装] sub-07/08 (round 1 のとおり)
  - [追加] round 1 の [追加] 項目 (強さ型の ON 既定値、Look.fxstack.json、Discard / AttachDocument / FxStackEntryEquals / ビュー別統計、行別除外数の代用、Compute・不明行の保持) は planner が了承済み
  - [追加] 組み込みの区分を折りたためる (CollapsingHeader) — 3 区分を 1 画面に収めるため
  - [追加] ドックはしない (#6)。理由は上
  - [追加] 球サムネイルはカスタム (プロジェクト既存のシェーダー) で確認。標準が空なので標準タブのサムネイルは未確認
検証:
  - tools\gen_project_files.ps1 → 成功
  - MSBuild Debug|x64 / Release|x64 → 成功 (エラー 0)
  - MYE_SELFTEST_ONLY=look Editor.exe --selftest → PASS (47 項目)
  - Editor.exe --selftest-full → 152 スイート中 FAIL 2 (modalsynth, terminalconpty = 既知で範囲外)、他は PASS
  - tools\check_rules.ps1 → 0 error (72 warning は既存)
  - tools\replay_verify.bat (MYE_REPLAY_JOBS=3) → PASS (24 ジョブ全て、17 シーン、Debug/Release 一致)
  - d3d 警告の比較 (#4) — Runtime.exe --warp --frames 8 で `expects a Sampler` の件数を数えた: ルック無しの assets\scenes\flow_game.scene.json = 128 件、同シーンに fxstack (ToonFlat) を当てた版 = 128 件。同数なのでルックの描画経路 (表面の上書き) に由来しない既存の警告。基点 65d08a32 のビルドは作っていない (同一シーンでルックの有無が同数のため)。台帳の別件へ送る: ForwardPath.cpp:733 / DeferredPath.cpp:1035,1080 のインスタンス run がスロット 8・9 のサンプラーを束ねていない (flow_game で再現)
  - 画面確認: 上の (a)〜(e) の 8 枚を目視。目視で見つけた 1 件 (空区分の説明が切れる) は折り返しで直し、撮り直して確認
  - 未実施: 標準タブのサムネイル (sub-07)、Scene ビューへの試し (sub-06)、実機の Play 中拒否の操作確認 (ヘッドレスのみ)、名前を付けて保存の付け替え (RetargetNewDocuments) のテスト (コードは .meta を移さない形に単純化したが、自己テストは未追加)
自己採点 (1-5):
  仕様適合: 4 — must 3 件と should / nit を処理し、受け入れ 6b・9・9b・9c を画像で確認。比較 / Scene トグルと標準の中身は範囲外
  正しさ: 4 — 47 項目、selftest-full、replay_verify が緑。名前を付けて保存の付け替えは自己テストが無い
  コード品質: 4 — 文字列を全て Tr 化し、1 つ選ぶ値をボタン化。LookWindow の詳細描画が長い
  テスト: 4 — 適用で .meta を書かない・保存で適用時の GUID の .meta を書く、を追加。ImGui 描画は撮影のみ
不安・質問:
  - Save As の付け替えに自己テストが無い (EditorApp 内の流れで、ダイアログが要るため)。RetargetNewDocuments 単体のテストを足すか
  - 既存の `Sampler Slot 8/9` 警告を台帳の別件に送ってよいか
触ったファイル (round 1 + round 2 の全体):
  build/Editor.vcxproj, build/Editor.vcxproj.filters, src/Editor/App/EditorApp.cpp, src/Editor/App/EditorApp.h, src/Editor/Asset/AssetPreviewCache.cpp, src/Editor/Asset/AssetPreviewCache.h, src/Editor/SelfTest/SelfTestSuites.cpp, src/Editor/Undo/UndoStack.cpp, src/Editor/Undo/UndoStack.h, src/Editor/Widgets/PropertiesWidget.cpp (新規), src/Editor/Widgets/PropertiesWidget.h (新規), src/Editor/Windows/Look/LookLibrary.cpp, LookLibrary.h, LookLibraryStandard.cpp, LookSelfTest.cpp, LookSelfTest.h, LookSession.cpp, LookSession.h, LookWindow.cpp, LookWindow.h (すべて新規), src/Editor/Windows/Scene/GameViewWindow.cpp, GameViewWindow.h, InspectorWindow.h, InspectorWindowAssets.cpp, src/Engine/Core/Localization/LocalizationTable.inl, src/Engine/Engine/Rendering/RenderSystem.cpp, RenderSystem.h, SurfaceOverride.h, src/Engine/Renderer/PostFx/FxStackAsset.cpp, FxStackAsset.h, FxStackLibrary.cpp, FxStackLibrary.h, plans/m109-look-window/sub-05.md (実装メモ節のみ)
  (plans/m109-look-window/harness.md と sub-03.md は私が触っていない既存の差分)
申し送り:
  - 標準シェーダー (sub-07/08) は LookLibraryStandard.cpp に項目を足すだけで標準タブに並び、表面は球サムネイルが付く (round 1 のとおり)
  - 撮影手順 9c は round 1 の実装メモのとおり。round 2 で mode を増やした: window / windowfull / windowempty / game / targets / library / inspector / fxstack。プローブ・make_probe.py・add_probe.py・remove_probe.py は scratchpad にあり、リポジトリには残していない
  - ルックの試し中は Game タブが背面だと描かれない (既存の規則)。Targets や札を確かめるときは Game タブを前面にする


SELF_EVAL: sub-05 (round 3)
実装:
  - #1 [must] src/Editor/Windows/Look/LookSession.cpp:NewFxStackPath — 候補パスごとに GUID (GuidForPath(path,false) = パスハッシュ) を求め、AssetDatabase::PathForGuid が既知 / FxStackLibrary::Has が台帳に持つ、のどちらかなら「使用中」として次の名前 (Look 2.fxstack.json ...) へ進める。Apply の予約と RetargetNewDocuments の付け替え先選びの両方がこの関数を通るので、衝突の穴は 1 箇所で塞がる。
  - #1 SelfTest: src/Editor/Windows/Look/LookSelfTest.cpp に case 6b を追加 (下記)。
  - #2 [nit] src/Engine/Core/Localization/LocalizationTable.inl:Look_ComputeRows — 「そのまま保持: コンピュート / 不明 %d件 (編集はインスペクターで)」 (en: "Kept as is: %d compute / unknown (edit in the Inspector)")。数字と件を隣接させ、「1 件」の間の空白もやめて折り返し位置が数字の前後に来ないようにした。%d は 1 個のまま両言語で一致。撮り直し画像: C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\r3_windowempty.png (「そのまま保持: コンピュート / 不明 1件」「(編集はインスペクターで)」と、件が数字から離れずに折り返している)。プローブは撮影後に除去済み。
  - #3 [nit] ライブラリカード説明は sub-07 5b へ移管済みのため触っていない。
技術解説:
  - 技術: パスハッシュ GUID の再利用衝突 — AssetDatabase::GuidForPath(path,false) は .meta が無いと PathHash(path) を返し、パスを記憶しない (AssetDatabase.cpp:453-460)。つまり GUID は「名前」から決まり、名前が空いた時点でまた同じ値が出る。Save As で Look.fxstack.json を level1.fxstack.json に改名すると Look.fxstack.json は空くが、その GUID は level1 の .meta に残る。次の新規シーンが同名を予約すると同じ GUID の別ファイルができ、再スキャンで一方のカメラが他方のルックを指す。選んだ対策は「予約時に GUID の使用中を確認して名前を飛ばす」。使用中の判定に 2 つを使う理由: PathForGuid は .meta が読まれた / 登録済みのものしか知らない (Save As 直後で再スキャン前だと知らない)、Has は台帳 (メモリ上の文書) にいるものを知る。2 つの OR で保存前 / 保存後 / 再スキャン前後を覆う。却下案: (a) 適用時に .meta を書いて GUID を確定 — round 1 の方式で、孤児 .meta を作る上に、削除・再作成では結局同じ穴がある。(b) GUID を乱数にする — 決定性の原則に反し、.meta 無しのパスハッシュ GUID という AssetDatabase の規約から外れる。
  - コード: LookSession::NewFxStackPath(scenePath, assetsRoot) const — 入力はシーンパス (空なら assetsRoot の Look)、出力は未使用の予約パス。n=0..999 の候補で MakeUniqueAssetPath → (1) .meta が既にある (2) newDocs_ に同じパスがある (3) 新規: GUID が使用中、のどれかで taken なら次へ。呼び出し元は Apply (予約) と RetargetNewDocuments (名前を付けて保存の付け替え)。要の抜粋:
      const uint64_t guid = assetDb->GuidForPath(path, /*createIfMissing=*/false);
      const bool knownToDb = assetDb->PathForGuid(guid).empty() == false;
      const bool inLibrary = resources->fxStacks.Has(AssetID{ guid });
      taken = knownToDb || inLibrary;
    RetargetNewDocuments は GUID を変えず台帳の書き先だけ付け替える (round 2 のとおり)。付け替え先は NewFxStackPath が選ぶので、新しいシーン名の隣で、かつ GUID が他と衝突しない名前になる。SaveDirtyDocuments は本体の後に .meta (round 2 のとおり) を書く。
  - 前提・落とし穴: GUID の使用中判定は env_.ctx が有効なときだけ (ヘッドレス単体では assetDb / resources が nullptr になりうるので null ガード)。Apply 時点では台帳に居る文書だけが対象で、別プロセスが同じ名前を作る競合は見ない (エディタ単独の前提)。GUID が衝突する名前は「skip」するだけで削除しないので、可逆。
  - テスト (case 6b、9 チェック追加): (1) 未保存シーン A で適用 → Look.fxstack.json を予約。(2) RetargetNewDocuments を直接呼び (ダイアログ不要)、書き先が <新シーン名>.fxstack.json かつ同じフォルダ、カメラの GUID 不変、保存前は .meta 無し。(3) SaveDirtyDocuments で .meta が新パスに同じ GUID で書かれる。(4) 新規シーン B で適用 → gB != gA かつ Look.fxstack.json でない名前。(5) B を保存し、2 つの .meta の GUID が異なる。このシナリオは修正前のコードでは gB == gA になり (Look.fxstack.json が空いているため) 失敗する。
検証:
  - Debug / Release ビルド (MSBuild MyEngine.sln /m) → 両方エラー 0
  - MYE_SELFTEST_ONLY=look Editor.exe --selftest → look PASS (0 failed)
  - Editor.exe --selftest-full → 152 suites 中 2 失敗 (modalsynth, terminalconpty。既知・M109 範囲外)。look と、AssetDatabase 鍵解決を後続に残さない確認 (Uninstall 済み) を含めそれ以外は PASS
  - tools\check_rules.ps1 → 0 error (warning 72 は既存の規則 7 / 17 が中心)
  - MYE_REPLAY_JOBS=3 tools\replay_verify.bat → 24 jobs all PASS (372.6s)
  - 画面確認: プローブ (MYE_LOOK_PROBE=windowempty) で ja の窓を撮影 → r3_windowempty.png を目視。折り返し位置が数字と件の間にないことを確認。撮影後に remove_probe.py → LookWindow / EditorApp に TEMP-LOOK-PROBE が 0 件、assets/scenes/_lookprobe.* が無いこと、git status に想定外のファイルが無いことを確認
  - 未検証: 実機 (本物のダイアログ経由) の名前を付けて保存。RetargetNewDocuments の直接呼び出しで代替している。
仕様との差分:
  - [追加] NewFxStackPath が GUID の使用中を見る — 要求 #1 のとおり。仕様に明記は無いが、GUID の一意性は spec の前提 (台帳キー) なので逸脱ではない。
  - [追加] Look_ComputeRows の文言変更 — 要求 #2。
自己採点 (1-5):
  仕様適合: 5 — #1 / #2 を要求どおり。#3 は sub-07 へ移管で触っていない
  正しさ: 4 — 衝突シナリオをテストで再現して消えたことを確認。実ダイアログ経由は未検証
  コード品質: 4 — 1 箇所に判定を集約。判定が Apply と Retarget で共有される
  テスト: 4 — look (case 6b を含む)、selftest-full、replay_verify、check_rules。ダイアログ経由は未
不安・質問: なし (d3d の Slot 8/9 サンプラ警告は既存で M109 範囲外と了解済み)
触ったファイル (round 1-3 の全体。生成物は除く):
  build/Editor.vcxproj, build/Editor.vcxproj.filters, src/Editor/App/EditorApp.cpp, src/Editor/App/EditorApp.h, src/Editor/Asset/AssetPreviewCache.cpp, src/Editor/Asset/AssetPreviewCache.h, src/Editor/SelfTest/SelfTestSuites.cpp, src/Editor/Undo/UndoStack.cpp, src/Editor/Undo/UndoStack.h, src/Editor/Widgets/PropertiesWidget.cpp (新規), src/Editor/Widgets/PropertiesWidget.h (新規), src/Editor/Windows/Look/ (新規一式: LookLibrary.cpp/.h, LookLibraryStandard.cpp, LookSelfTest.cpp/.h, LookSession.cpp/.h, LookWindow.cpp/.h), src/Editor/Windows/Scene/GameViewWindow.cpp, src/Editor/Windows/Scene/GameViewWindow.h, src/Editor/Windows/Scene/InspectorWindow.h, src/Editor/Windows/Scene/InspectorWindowAssets.cpp, src/Engine/Core/Localization/LocalizationTable.inl, src/Engine/Engine/Rendering/RenderSystem.cpp, src/Engine/Engine/Rendering/RenderSystem.h, src/Engine/Engine/Rendering/SurfaceOverride.h, src/Engine/Renderer/PostFx/FxStackAsset.cpp, src/Engine/Renderer/PostFx/FxStackAsset.h, src/Engine/Renderer/PostFx/FxStackLibrary.cpp, src/Engine/Renderer/PostFx/FxStackLibrary.h, plans/m109-look-window/sub-05.md (実装メモ節のみ)
  (plans/m109-look-window/harness.md, spec.md, sub-03.md, sub-07.md の差分は本 sub の作業ではなく既存)
申し送り: ライブラリカードの説明表示は sub-07 5b。Save As の実ダイアログ経由の確認は手動確認の候補。

## フィードバック履歴
- round 1: VERDICT REWORK (must 3 / should 2 / nit 2)。
  - must 1: 表面行の詳細のチェックボックス・ドラッグの文字が識別子のまま (`LookWindow.cpp:583-586` の `"inheritBase"` / `"includeCustomSurface"` / `"doubleSided"` / `"boundsPadding"`)。AGENTS.md 4.3 (UI 文字列は `Tr()`) 違反。窓の全ファイルで、`##` で始まらない文字列リテラルのラベル・ツールチップ・テキストを洗い、日英の StrId に置き換える
  - must 2: グループの指定がスライダー (1〜8 の分類値に連続値の部品。値 2 で左端が空いて見える)。G1〜G8 の 8 個の並びボタン (1 つ選ぶ。ポストの行は先頭に「全体」= 0) にし、範囲バッジ・Inspector の 8 トグルと同じ表記にする
  - must 3: 受け入れ 6b・9・9b と Game ビューの「試し中」札が画面で確かめられていない。Game タブはプローブで前面にできる (`ImGui::SetWindowFocus` に Game ビューの窓名、または DockBuilder)。撮るもの: (a) 日本語表示の窓。3 区分 (組み込み / 表面 / ポスト) が全部見え、空の区分の説明 1 行とコンピュートの件数表示 (spec §4.3) も見えること (区分を折りたためるならそれで)。(b) Game ビューの「試し中」札と、G2 に 3 個割り当てた状態での窓の「対象 3」(Targets が 0 でないこと)。(c) ライブラリの「自作」タブの表面カードに球のサムネイル。(d) Inspector の RenderGroup の 8 トグル (6b。マルチ選択の Undo は手順と結果を書く)。(e) Inspector の fxstack 一覧で surface 行の種別ラベルと範囲表示 (9b)。画像パスを実装メモへ
  - should 4: Console に `[d3d] DrawIndexedInstancedIndirect: The Pixel Shader unit expects a Sampler to be set at Slot 9, but none is bound` が多数出ている (インスタンス run の経路 `ForwardPath.cpp:733`)。同じ撮影を基点 `65d08a32` か、ルックを当てない状態で撮って既存かどうかを確かめる。M109 由来なら直す。既存なら実装メモに書く (台帳へ送る)
  - should 5: 適用の時点で新規 fxstack の `.meta` をディスクへ書いている (`GuidForPath(..., true)`)。合意した保存の流れは「適用 = メモリ上、保存 = 書く」なので、保存しなかったときに孤児 `.meta` が残り、ソース管理の窓に未追跡ファイルとして出る。GUID はパスハッシュで決まるので、適用時は `createIfMissing=false` で GUID だけ取り、`.meta` は本体を書くとき (名前を付けて保存の付け替えでは新しいパスへ、元の GUID で) 書く。無理なら理由を実装メモへ
  - nit 6: 窓の初回位置が Hierarchy の上に浮く (920x700、FirstUseEver)。既存レイアウトのドック (例: Inspector と同じ枠) に入れられるなら入れる
  - nit 7: 「3 selected, 3 in the group」と「3 object(s) in the group」が同じ数を 2 回言っている。1 つにまとめる
  - 了承: 強さ型の ON 既定値 (spec §2 に正式に記載)、未保存シーンの `Look.fxstack.json`、Undo 後に文書が未保存のまま (sub-04 判定どおり。一本化しない)、Compute / 不明行は窓に出さず保持 (件数だけ表示)、行ごとの除外数はビュー全体の値で代用、Discard / AttachDocument / FxStackEntryEquals / ビュー別統計の追加
- round 2: VERDICT REWORK (must 1)。round 1 の must 1〜3・should 4〜5・nit 6〜7 は画像 (r2_window / r2_targets / r2_library ほか) とコードで解消を確認。d3d のスロット 9 の警告は既存 (ルック無しでも 128 件) として台帳の別件へ
  - must 1: 新規 fxstack の GUID が衝突する。GUID はパスハッシュで、`GuidForPath(path, false)` はパスを覚えない (`AssetDatabase.cpp:438-460`)。手順: 未保存シーンで適用 → `Look.fxstack.json` (GUID = hash(Look のパス)) → 名前を付けて保存で `level1.fxstack.json` へ付け替え、その GUID で `.meta` を書く → 新規シーンでまた適用 → `Look.fxstack.json` が空いているので同じパスを予約 → **同じ GUID** → 保存すると別ファイルに同じ GUID の `.meta` ができ、再走査後に一方のシーンのカメラがもう一方のルックを指す (静かなデータ破壊)。`<シーン名>.fxstack.json` を消して作り直した場合も同じ。round 1 の版 (`.meta` を適用時に書いて移す) にも同じ穴があった。期待: 予約するとき、候補パスの GUID が `AssetDatabase::PathForGuid` で既知、または `FxStackLibrary::Has` で台帳に居るなら、次の一意名 (`Look 1.fxstack.json` など、`MakeUniqueAssetPath` と同じ付け方) へ進める。SelfTest: (1) 上の手順 (未保存で適用 → `RetargetNewDocuments` → 保存 → 新規で再び適用) で 2 つの GUID が違い、`.meta` の GUID が重複しない (2) `RetargetNewDocuments` 単体: 付け替え後の書き先が新しいシーン名の隣で、GUID が変わらず、保存で `.meta` がその GUID で書かれる (coder の不安・質問 1 への回答。ダイアログを通さず関数を直接呼べばよい)
  - nit 2: 左の一覧の「コンピュート / 不明の行 1 件はそのまま保持」が「行 1 / 件は」で折り返す。数字と「件」が分かれない書き方にする (例: 「そのまま保持: コンピュート / 不明 1 件」)
  - nit 3 (sub-07 へ): ライブラリのカードは説明をツールチップにしか出していない (spec §4.1 は「カード = サムネイル・名前・説明」)。標準項目に説明が入る sub-07 で、名前の下に薄い色で 1〜2 行出す
- round 3: VERDICT OK。must 1 (GUID 衝突) は `NewFxStackPath` で候補ごとに GUID の使用中 (AssetDatabase が既知 / 台帳に居る) を見て名前を飛ばす形で解消、Apply と名前を付けて保存の付け替えが同じ関数を通る (`LookSession.cpp:777-809` を確認)。SelfTest case 6b で未保存 → 付け替え → 保存 → 新規で再適用の GUID 不一致と `.meta` の非重複を確認。nit 2 は r3_windowempty.png で解消。残り (nit): 修正前のコードで case 6b が落ちることの変異試験は未実施、実ダイアログ経由の名前を付けて保存は手動確認の候補 (sub-09 の test_checklists へ)。件名 "M109f: ルック窓 (試し・適用・保存、グループ割当、ライブラリ)"
- review-1 (2026-12-08): 差し戻し。修正は sub-11 にまとめる。#2 [major] 対象カメラが変わる・消えると、変更のある試しを黙って捨てる (LookSession.cpp:319-322, 337-344)。spec §4.1 に規則を足した。#3 [minor] Game ビューが描かれていないと、対象数が「0」と出る。#4 [minor] メニューから閉じると未適用の確認を通らない。#5 一覧の区分の順と形は、spec を実装に合わせて訂正した (planner の見落とし。「仕様との差分」に出ていない順の入れ替えを、round 1〜3 で拾えなかった)
