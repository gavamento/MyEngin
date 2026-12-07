# review-1 — m109-look-window

- 対象コミット範囲: `629934243db0a45a986ef00888e92b423cf508d9..f6c436c6` (M109a 8be62544 〜 M109k f6c436c6、11 コミット)
- 日付: 2026-12-08
- 画像・ログ・プローブの置き場所 (以下 `<rv1>`): `C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\rv1\`

```
REVIEW: FAIL
round: 1
軸 (1-5):
  製品の深度: 3 — 条件の外側を 12 通り試し、すべて仕様どおりに処理された。試したのは、存在しないシェーダー / 範囲外の値 / 種類の取り違え / 誰も属さないグループやタグ / v1 の重複 id / 400 体 + グループ付きアウトライン / Deferred+TAA / スキン。一方で、カメラが切り替わる・消えると、編集中の試しが知らせなしに捨てられる (指摘 2)。仕様 §2/§4.1 が「帯を出す」と決めている異常時の振る舞いに反し、ユーザーの作業が失われる
  機能性: 3 — Play 中に比較の分割線をドラッグすると、ゲームにクリックが渡る (指摘 1、sub-06 受け入れ 5 が未達)。それ以外の受け入れ条件は次で確認できた: selftest-full の M109 の 9 スイートが PASS / replay_verify PASS / M109 のルックが無いシーンは基点とビット一致 / Runtime の撮影
  ビジュアルデザイン: 4 — 窓・ライブラリ・比較・Scene ビュー・標準シェーダーの絵を目で見て確認し、崩れは無かった。表面の対象数が、Game タブが背面だと「対象 0」と誤った値を出す (指摘 3、win_rows_ja.png)。見た画像: <rv1>\img\p01*.png, p04*.png, p04c*.png, p08*.png, p09*.png, q02_many_toon_all_outline_g1.png, q02_crop.png / scratchpad\drive\30_窓_全体.png / std_surf_win\win_rows_ja.png, win_surface_ja.png / drive_sub07\62* / sub09\_cmp_editor_runtime.png, _grid_full.png / drive_halftone2\407b_*.png / drive_sub08\701_*.png / s6_cmp.png / s6_scene_on.png
  コード品質: 4 — 層・依存の向き・ABI・TypeId・SimSnapshot は仕様どおり。check_rules は 0 error。新しく増えた規則 7 の WARN 4 件は、どれも順序に依存しない、または並べ替え済みで問題ない。テストは窓の層 (LookSelfTest) から描画 (surfaceoverriderender / groupmaskrender / surfaceskin) まで厚い。ただし指摘 1・2 の経路にはテストが無い
指摘:
  1. [major] 宛先: coder — Play 中に比較の分割線をドラッグすると、ゲームにクリックとドラッグが渡る (sub-06 受け入れ 5 が未達) — 根拠: 次の 2 経路をコードで追って確認した。実機での再現はしていない (下の「未検証」を参照)。
     (a) ドラッグが 6 px を超えると、ゲームへの遮断が外れる。押した位置 `pressedAt` (`MouseClickedPos`、押した瞬間で固定) を、毎フレーム動く分割線の位置 `dividerX` と比べているため (`src\Editor\Windows\Scene\GameViewWindow.cpp:167-169` で dividerX を計算 → `:195` で compareSplit_ がマウスに追従 → `:228-235` で判定)。つかみ代 `kDividerGrab = 12` なので、分割線が押した点から 6 px 以上動いた次のフレームで次の順に崩れる: `pressedOnDivider = false` → `pressedInside = true` → `gameArea_` が画像全体に戻る → EngineLoop がボタンを押したままのマウスをゲームへ渡す。結果、分割線を少し引いただけでゲームはドラッグ (カメラ操作・押し続け) を受け取る。
     (b) 押した最初のフレームは必ずゲームに漏れる。入力の取り込みとマスクは `src\Engine\Engine\Loop\EngineLoop.cpp:2162` (CaptureSnapshot) と `:2176-2178` (GameMouseArea → MaskMouseOutside) にあり、`app.OnImGui` (`:3256`) より前に走る。このためマスクに使う `gameArea_` は常に前のフレームの値で、分割線の帯を含む画像全体になっている。`MaskMouseOutside` は位置だけで判定する (`src\Engine\Platform\Input.cpp:262-268`) ので、押した 1 フレーム目はボタンが残る。次のフレームで w=0 になり押下が消えるため、ゲームには 1 フレームのクリックが届く。
     — 期待:
     - 分割線を押し始めたことをメンバーに保持する (例: `##compareDivider` の `IsItemActivated` で立て、離すまで維持する)。判定は押した位置ではなく、このフラグで行う。
     - 1 フレーム目の漏れも塞ぐ。例: 分割線の帯にホバーしている間は、`gameArea_` をその帯を除いた範囲にする (または 0 にする)。
     - Play 中に分割線を引いてクリックが 0 回であることを実機で確認し、その手順を test_checklists の既存項目 (docs\test_checklists.md の M109「Play 中のクリック」) に合わせる。
  2. [major] 宛先: coder — 対象カメラが変わる・消えると、未適用の試しが知らせなしに捨てられる。仕様 §2 (spec.md:56「…カメラ切替で…土台が変わったら窓に帯…を出す (自動の合成はしない)」) と §4.1 (spec.md:141「土台が外で変わった → 帯 + 試しを捨てて読み直す」) に反する — 根拠:
     - `src\Editor\Windows\Look\LookSession.cpp:337-344`: `cameraChanged` のときは `trial_ = applied_` で試しを上書きし、`baseChanged_ = false` のまま return する。帯は出ない。
     - `:319-322`: カメラが見つからない (削除した / Play 中にスクリプトが無効化した) ときは `Reset()` する。試しも、予約済みの新規 fxstack (`newDocs_`) も消え、後の「名前を付けて保存」で付け替えができなくなる。
     - test_checklists の M109「Inspector の CameraPostFx や Undo、カメラ切替で適用中が外から変わると、窓に帯…」も同じ期待を書いている。
     - LookSelfTest にカメラ切替のケースは無い (grep で該当なし)。
     — 期待:
     - カメラが変わったら、試しに変更がある場合は保持し、帯「適用中の設定が変わりました」と「試しを捨てて読み直す」を出す。試しが元のカメラのものだと分かるよう、カメラ名を帯に添えるのがよい。変更が無ければ、従来どおり新しいカメラに追従する。
     - カメラ消失でも、変更のある試しは黙って捨てない。
     - SelfTest に「試しを編集 → 対象カメラの優先度を入れ替える → 試しが残り baseChanged が立つ」を足す。
  3. [minor] 宛先: coder — 表面の行の対象数が誤った値になる。数は Game ビュー (viewKey 3) の直近の描画から読むため、Game タブが背面にある、または比較を切った直後で描かれていないと「対象 0 / 除外 0」と出て、効いていないように見える。また「除外」は行ごとではなくビュー全体の合計 — 根拠:
     - `src\Editor\Windows\Look\LookWindow.cpp:727-734` (`SurfaceOverrideStatsOf(kGameViewKey)`、除外は `st.customExcluded + st.skinExcluded`)。
     - 画像 `scratchpad\std_surf_win\win_rows_ja.png`: StdWobble 全体が「対象 0 / 除外 0」。
     - sub-05.md:151 で coder 自身が、Game タブが背面のため対象数を撮れなかったと記録している。
     - 行ごとの除外数をビュー全体の数で代用している点は sub-05 [追加] で planner が了承済み。ここで指摘するのは「描かれていないときに 0 と断定する」ことの方。
     — 期待: Game ビューがそのフレーム (またはここ数フレーム) に描かれていなければ、数ではなく「— (Game ビューが非表示)」のように不明と表示する。統計に「最後に描いたフレーム番号」を持たせて判定するのが簡単。
  4. [minor] 宛先: coder — メニューの「ウィンドウ > ルック」で窓を閉じると、未適用の試しの確認 (適用 / 破棄 / キャンセル) を通らない — 根拠:
     - `src\Editor\App\EditorApp.cpp:2068` `ImGui::MenuItem(Tr(StrId::Win_Look), nullptr, &lookWindow_.open)` が `open` を直接倒す。
     - 窓の × ボタン側には確認がある (LookWindow.cpp の閉じる確認)。仕様 §2 の「ルック窓を閉じたら…未適用の変更があれば『適用 / 破棄 / キャンセル』を聞く」に対して、経路によって振る舞いが違う。
     - 試しはセッションに残り、シーン切替時には RequestGuardedAction が聞くので、データが失われるわけではない。
     — 期待: メニュー経由で閉じるときも同じ確認を通す (MenuItem の戻り値で閉じる要求として扱う)。
  5. [minor] 宛先: planner — 一覧の区分の順と形が仕様と実装で食い違っており、どちらも直っていない — 根拠:
     - spec.md:113-116 は「3 つの区分を折りたたみ見出しで、1. 組み込みポスト 2. ポスト 3. 表面」。
     - 実装は「組み込み (CollapsingHeader) → 表面 → ポスト」で、表面とポストは SeparatorText なので折りたためない (`src\Editor\Windows\Look\LookWindow.cpp:393, 426-427, 449`)。
     - test_checklists の M109 冒頭も「組み込みポスト / ポスト / 表面」と書いている。
     - sub-05 の「仕様との差分」に出ているのは「組み込みを折りたためる」だけで、順の入れ替えは書かれていない。
     - 機能への影響は無く、planner は sub-05 の判定で窓の画像 (30_窓_全体.png) を見て OK にしているので、blocker ではなく minor とした。
     — 期待: どちらの順・形を正とするか決め、spec §4.1 と docs\test_checklists.md の M109 の記述を実装に合わせる (または実装を直させる)。
検証した手段:
  - ビルド: Release / Debug をインクリメンタルビルドし、exit 0 (HEAD と一致)。
  - 静的規則: `tools\check_rules.ps1` → 0 error / 72 warning。M109 で増えたのは規則 7 の 4 件 (LookSession.cpp:809, :1084, FxStackAsset.cpp:54, FxStackLibrary.cpp:151)。どれも順序に依存しない、または並べ替え済み。
  - 自己テスト: Debug `Editor.exe --selftest-full` (CWD はリポジトリ外) → 154 suites 中 6 FAIL。
    - 4 本 (part / fractureskin / skinbounds / meshshape) は CWD 相対でアセットを読むための環境起因。リポジトリルートから `MYE_SELFTEST_ONLY=part,fractureskin,skinbounds,meshshape` で再実行し、4/4 PASS。
    - 残る FAIL は既知の範囲外の modalsynth / terminalconpty だけ。
    - M109 の 9 スイート (fxstack, surfaceoverride, surfaceoverriderender, groupmask, groupmaskrender, surfaceskin, look, standardpost, standardsurface) はすべて PASS。
    - ログ: <rv1>\selftest_full.log, <rv1>\selftest_rerun.log
  - Replay: `MYE_REPLAY_JOBS=3 tools\replay_verify.bat` → `[parallel] all 24 jobs passed in 369.8s` / `[PASS] replay consistency (Debug/Release, 17 scenes …)`。ログは <rv1>\replay_verify.log。
  - Runtime の異常系プローブ (Release, --warp, 960x540, flow_game の一時コピー。一時シーンは毎回削除):
    - p01: 存在しない表面シェーダー → マゼンタ + ERROR 3 行が 1 回だけ (毎フレームは出ない)。
    - p02: 不正な行 (group 9 / scope "TAG" / tag 64 / boundsPadding -1 / maskDilatePx 100 / kind foo) → 各 WARN 1 回で無効扱い。絵は fxstack が空のときとビット一致。
    - p03: 誰も属さないグループのポスト → 基準とビット一致。
    - p04/p04b: G1 のグレースケールを膨張 8 で 2 回 → 同一ハッシュ (決定的)。
    - p04c: Deferred + TAA。
    - p05: v1 で id が重複したファイル → `<短名>#n` に振り直し、WARN を出して読み込める。
    - p06: 誰も持たないタグ → 基準と一致。
    - p07: 表面行に .post を指定 → コンパイル失敗 ERROR 3 行、マゼンタ。
    - p08: ポスト行に .surface を指定 → WARN 1 行。画面は白一色だが、落ちず、ログも毎フレームは出ない。
    - p09: 全体トゥーンに、誰も属さないグループのリムを重ねる。
    - q00〜q02: 400 体を追加し 1/3 を G1 に入れ、全体トゥーンと G1 アウトラインを掛ける → 各 6 秒前後、警告なし。アウトラインは G1 の列にだけ掛かる (q02_crop.png)。
    - スクリプト: <rv1>\rv_cap.py, case1〜3.py。画像: <rv1>\img\
  - 基点 62993424 (別 worktree でビルド、確認後に削除) と HEAD の Runtime 撮影を比べた。条件は次の 8 通りで、すべてビット一致 (ルックの無いシーンの描画は不変):
    - fx なしで Forward / Deferred
    - CameraPostFx の TAA+SSR を Deferred で
    - MyTint v1 fxstack を Forward / Deferred+TAA で
    - CrtScanline を Forward で
    - CesiumMan スキンを Forward / Deferred+TAA で
    - スクリプト: <rv1>\base_cmp.py, base_cmp2.py
  - 読んだ範囲:
    - 計画: spec.md、sub-01〜10.md、harness.md。
    - diff は全量を読んだ。主に RenderSystem.cpp (ResolveFxStack / CollectDrawables の上書き / ResolvePost のグループマスク / fxMayErase)、GpuResources.cpp の派生マテリアル、SurfaceOverride、FxStackAsset / FxStackLibrary / ProjectFxStackPolicy、ProjectEffectRunner / PostProcess、group_mask_*.hlsl、MyEngineSurface(Entries).hlsli、ProjectPostCommon.hlsli。
    - Editor 側: LookSession / LookWindow / LookSelfTest、GameViewWindow、EditorApp (確認モーダル・保存順・名前を付けて保存の付け替え)、UndoStack の AttachDocument、AssetPreviewCache。
    - 部品: Components (RenderGroup TypeId 102)、check_rules 規則 9。
    - 文書: ADR-043、engine_spec §6.16、docs\look-window-shaders.md、docs\test_checklists.md の M109 節。
    - LocalizationTable の Look_* 180 件は、空の訳 0 件。
  - 申し送りの判断:
    - sub-06 nit (比較中の「適用中」札と統計表示の近さ): s6_cmp.png では札が統計の上にずらして描かれていて、M109 の問題ではない。統計とゲームの SCORE 表示が重なるのは基点からの既存の振る舞い。
    - 適用 → 保存 → Runtime の経路: 窓の層は LookSelfTest で、Runtime 側は手書き fxstack と sub09\_cmp_editor_runtime.png (Editor と Runtime の絵の一致) でつながっている。UI のボタンを実際に押す確認はしていない (下記)。
  - 未検証 (実行していないもの):
    - 指摘 1 の実機再現。Editor の Play 中に実マウスで分割線を引く操作は自動化していない。
    - ルック窓の UI を実際にクリックして適用 → 保存 → Runtime で見る流れ。
    - デバイス復旧 (RecreateAll) 後の派生マテリアル。コードを読んで ReleaseGpu の経路は確認したが、実行はしていない。
    - これらは docs\test_checklists.md の M109 の手動項目に残っている。
前回指摘の消込: (round 1 のため なし)
```
