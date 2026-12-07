# sub-11: review-1 の修正 (分割線のクリック遮断・カメラ切替で試しを保持・対象数の不明表示・メニューで閉じる確認・手動確認の記述)

- 依存: sub-09 (M109k の上に積む)
- 状態: OK (commit cb4745b7)
- 往復: 0
- 出所: review-1 (`C:\HAL\MyEngin\plans\m109-look-window\review-1.md`) の指摘 #1〜#5。sub-05 (窓) と sub-06 (比較) の差し戻しを 1 本にまとめたもの

## 1 本にまとめる理由
- 触るファイルはほぼ重ならない (#1 = GameViewWindow、#2 = LookSession / LookWindow / LookSelfTest、#3 = LookWindow + RenderSystem の統計、#4 = EditorApp + LookWindow)。ただし #2〜#4 は LookWindow.cpp を共有し、どれも数十行の修正。SelfTest (LookSelfTest) と test_checklists の M109 節も共有するので、coder 1 人・1 コミットで直すほうが手戻りと衝突が少ない
- どれもビルドを壊さずに閉じる。#1 と #2 は互いに独立なので、途中で詰まったら #1 → #2 → #4 → #3 → #5 の順に進め、詰まった点は「不安・質問」に出す

## やること

### 1. (review-1 #1、major) Play 中に分割線をドラッグしてもゲームにクリックが渡らないようにする — spec 受け入れ 27、sub-06 受け入れ 5
- 今の判定は、押した位置 `MouseClickedPos` を毎フレーム動く分割線の位置 `dividerX` と比べる (`src\Editor\Windows\Scene\GameViewWindow.cpp:228-235`)。分割線が押した点から 6 px (= `kDividerGrab / 2`) 以上動くと、遮断が外れる。分割線を押したことはメンバーで覚える: `##compareDivider` の `IsItemActivated` で立て、ボタンを離すまで保つ。判定はこのフラグで行う
- 押した 1 フレーム目の漏れを塞ぐ。EngineLoop はゲームのマウスを、`app.OnImGui` より前に前フレームの `gameArea_` でマスクする (`EngineLoop.cpp:2162, 2176-2178`、`Input.cpp:262-268` は位置だけで判定)。そのため「押した」と分かってからでは遅い。**前フレームの時点で分割線の帯にホバーしていたら**、その間は `gameArea_` を 0 にする (帯を除いた矩形は 1 枚の矩形で表せないので 0 でよい)。0 の範囲は EngineLoop でロック保留 + クリック全捨てになる (既存の「画像の外で押した」と同じ扱い)
  - 帯にホバーしている間はゲームがマウスの位置も受け取らなくなる。帯は 12 px 幅なので許容する。困る点があれば「不安・質問」へ
  - カーソルロック中のゲームでは、カーソルが画像の中央へ戻されるので分割線は掴めない。ロック中に比較の分割線を操作する手段は作らない (従来どおり)
- 範囲の決め方は**純関数に切り出す** (例 `GameMouseAreaFor(imageRect, compare, dividerHoveredLastFrame, dividerHeld, pressedOutsideImage)`。名前と引数は任せる)。ImGui を通さずに SelfTest で確かめられるようにする。置き場所は GameViewWindow の近くの既存 SelfTest (比較の `ComputeCompareLayout` / `CompareSplitFromMouse` を試しているスイート) に合わせる
- 実機確認: Play 中に分割線を押し → 左右へドラッグ → 離し、ゲームが受けたクリックが 0 回であることを確かめる。分割線から離れた画像の上をクリックしたら 1 回渡ることも確かめる
  - 方法は SendInput で実ウィンドウへマウスを送るのが望ましい (Runtime の実入力テストと同じ方式。Editor の窓を前面にする)。クリックの数え方は任せる (UI ボタンのあるシーン、Input のログを一時プローブで出す など)
  - 自動化できなければ、理由と代わりの確認 (純関数の SelfTest + コードの経路) を実装メモに書く。その場合は手動確認として残る

### 2. (review-1 #2、major) 対象カメラが変わる・消えても、変更のある試しを黙って捨てない — spec §4.1「ルック対象カメラが変わった・消えた」、受け入れ 28
- `src\Editor\Windows\Look\LookSession.cpp:319-322` (カメラが見つからなければ `Reset()`) と `:337-344` (`cameraChanged` で `trial_ = applied_`) を spec §4.1 の規則に直す:
  - 試しに変更が無い → 今と同じく新しいカメラに追従する (カメラが無ければ「カメラがありません」)
  - 試しに変更がある → 試しを保持する。元のカメラ (FileId と名前) を覚え、帯に元のカメラ名を出す。この間は次のとおり:
    - 試しを描画に渡さない (`LookOverride` を出さない、または適用中だけにする)。Game ビューは新しいカメラの適用中で描く
    - 適用は無効にし、ツールチップを出す。値の編集は続けられる
    - 元のカメラがまた対象に戻ったら、帯は消えて試しが続く
    - 「試しを捨てて読み直す」で、今の対象カメラに読み直す
  - 窓を閉じる・シーン切替・エディタ終了の確認は、この状態でも「未適用の変更あり」として出す。確認で「適用」を選んだときに適用できない場合の扱いは次のどれか: 「破棄 / キャンセル」だけを出す / 適用を灰色にする / 理由を出す。どれにするかは任せる。黙って適用しない・黙って捨てない
  - `newDocs_` (適用済みの新規 fxstack の予約) は、カメラの消失・切替では消さない。`Reset()` を「シーンの切替用 (予約も消す)」と「カメラ側だけ」に分ける (名前は任せる)。`EditorApp.cpp:2574, 2657` の呼び出しはシーンの切替なので、今のまま予約も消してよい
- 帯の文字列は Tr() で日英 2 つ (書式指定子の順を揃える。AGENTS 4.3)
- LookSelfTest に足す:
  - (a) 試しを編集 → 対象カメラの優先度を入れ替える → 試しが残り、帯の状態が立ち、試しが描画に渡らず、適用が `NoCamera` などの失敗を返す (新しい戻り値を足してもよい)
  - (b) 元のカメラの優先度を戻す → 帯が消え、試しが続く
  - (c) 変更の無い試しで優先度を入れ替える → 新しいカメラに追従する
  - (d) 適用して新規 fxstack を予約 → カメラを削除 → `newDocs_` が残り、`RetargetNewDocuments` が効く
  - (e) 試しを編集 → カメラを削除 → 試しが残る → 「捨てて読み直す」でカメラなしになる

### 3. (review-1 #3、minor) 表面の行の対象数を、Game ビューが描かれていないときに 0 と断定しない — spec §4.1 表面
- `LookWindow.cpp:727-734` は `SurfaceOverrideStatsOf(kGameViewKey)` を読む。Game タブが背面にある・比較を切った直後などで Game ビューが描かれていないと、「対象 0 / 除外 0」と出る
- 統計に「最後に描いたフレーム (描画通番など)」を持たせる。今のフレームより 2 フレーム以上古ければ、数の代わりに「— (Game ビューが非表示)」と出す (文字列は Tr() で日英)
- 統計の構造体は Renderer / Engine 層。足すのは値 1 つだけにする。D3D 型を足さない。ABI は変えない
- 行ごとの除外数をビュー全体の数で代用している点は、sub-05 で了承済みなので変えない
- 確認: 一時プローブで Game タブを背面にして窓を撮り、「—」と出ることを確かめる。または判定を SelfTest で確かめる (どちらでもよい)

### 4. (review-1 #4、minor) メニュー「ウィンドウ > ルック」で閉じるときも未適用の確認を通す — spec §4.1 閉じる確認
- `src\Editor\App\EditorApp.cpp:2068` の `ImGui::MenuItem(..., &lookWindow_.open)` が `open` を直接倒している。MenuItem の戻り値を見て、開いているなら「閉じる要求」として扱う。× ボタンと同じ経路 (`LookWindow::RequestCloseConfirm` か、それに相当する関数) を通す。閉じている窓を開くのは今と同じ
- 確認: SelfTest は不要。コードの経路を実装メモに書く。できれば一時プローブで、メニューから閉じたときに確認モーダルが出た画面を 1 枚撮る

### 5. (review-1 #5、planner 宛の訂正) 手動確認の記述を実装に合わせる — spec 受け入れ 21
- spec §4.1 の一覧の区分は、実装どおりに planner が訂正した: 組み込み (折りたたみ、既定で開く) → 表面 → ポスト (区切り見出し + 「+ 追加」)
- `docs\test_checklists.md` M109 節 (1411 行付近) の「組み込みポスト / ポスト / 表面」を「組み込みポスト / 表面 / ポスト」に直す
- 同じ節の、カメラ切替の項目 (1418 行付近) と Play 中のクリックの項目 (1441 行付近) を、1・2 の振る舞いに合わせて書き足す:
  - カメラ切替: 変更のある試しは保持される、元のカメラ名が帯に出る、適用は無効
  - Play 中のクリック: 押した最初のフレームも含めて渡らない
- 対象数の「—」とメニューから閉じたときの確認も、手動確認の項目として 1 行ずつ足す
- engine_spec §6.16 と ADR-043 に一覧の区分の順・カメラ切替の扱いが書いてあれば同じく直す (無ければ触らない)

## やらないこと (このサブでは)
- 一覧の区分の順・形を変えること (#5 は文書側を直す)
- sub-06 の nit (札と統計表示の近接)。reviewer が「基点からの既存の振る舞い」と判定した
- 版 (`kEngineVersion`) の更新 (master 取り込み時に司会)
- 範囲外の別件 (modalsynth / terminalconpty の FAIL、MyeScripting.dll の ABI 不一致、D3D のスロット 8/9 の警告)

## 触る場所 (planner の見立て)
- `src\Editor\Windows\Scene\GameViewWindow.cpp/.h` — 分割線を押したことを覚えるフラグ、前フレームのホバー、ゲームのマウス範囲を決める純関数
- 比較のレイアウトを試している既存の SelfTest (GameViewWindow の近く) — 純関数のケース
- `src\Editor\Windows\Look\LookSession.cpp/.h` — カメラの不一致状態 (元カメラの FileId と名前)、`Reset` の分割、`LookOverride` を出さない条件、Apply の失敗理由
- `src\Editor\Windows\Look\LookWindow.cpp/.h` — 帯の文言、適用ボタンの無効とツールチップ、対象数の「—」、閉じる要求の入口
- `src\Editor\Windows\Look\LookSelfTest.cpp` — 2 の (a)〜(e)
- `src\Editor\App\EditorApp.cpp:2068` — メニューから閉じる経路
- `SurfaceOverrideStats` の定義と、それを書く RenderSystem — 最後に描いたフレーム
- `LocalizationTable.inl` — 帯・ツールチップ・「—」の文字列 (日英)
- `docs\test_checklists.md` — M109 節

## 受け入れ条件 (このサブ)
1. Play 中に分割線を押してドラッグしても、押した 1 フレーム目を含めてゲームにクリックが渡らない。離れた画像の上のクリックは渡る — 純関数の SelfTest と実機 (SendInput)。実機ができなければ理由を書き、手動確認に残す (spec 27)
2. 変更のある試しが、カメラの切替・消失で保持される。帯が出て、描画に渡らず、適用は無効になる。元のカメラに戻ると試しが続く。変更の無い試しは追従する。カメラの消失で `newDocs_` が消えない — LookSelfTest (a)〜(e) (spec 28)
3. Game ビューが描かれていないとき、表面の行の対象数が「—」になる — スクショまたは SelfTest
4. メニューから窓を閉じるときも、未適用の変更があれば確認が出る — コードの経路 (できればスクショ)
5. test_checklists の M109 節が、区分の順と 1〜4 の振る舞いで実装と一致する — 文書の差分 (spec 21)
6. 新しい UI 文字列が日英そろう。`tools\check_rules.ps1` が 0 error (spec 18・19)
7. `bin\x64\Debug\Editor.exe --selftest-full` で、M109 の 9 スイートと比較の SelfTest が PASS。既知の範囲外の FAIL (modalsynth / terminalconpty) は増えない。`tools\replay_verify.bat` が PASS (spec 22)。リプレイは Editor の UI だけの変更なので変わらないはずだが、提出前の全体検証として回す

## 検証コマンド
- `$env:MYE_SELFTEST_ONLY='look,<比較のスイート名>'; bin\x64\Debug\Editor.exe --selftest` — スイート名は `--selftest-list` で確かめる
- `bin\x64\Debug\Editor.exe --selftest-full` — CWD はリポジトリのルートにする。外から走らせると part / fractureskin / skinbounds / meshshape が、アセットの相対パスで落ちる
- `bin\x64\Release\Editor.exe --selftest`
- `tools\check_rules.ps1`
- `MYE_REPLAY_JOBS=3 tools\replay_verify.bat`
- 実機の SendInput (分割線のドラッグ)、窓の一時プローブ `--screenshot` (対象数の「—」、帯、メニューから閉じたときの確認)

## 実装メモ (coder が追記)

```
SELF_EVAL: sub-11 (round 1)
実装:
  - #1 (major) src\Editor\Windows\Scene\GameViewWindow.h/.cpp: 純関数 GameMouseAreaFor(imageRect, compare, dividerHoveredLastFrame, dividerPressed, pressedOutsideImage) を追加。
    OnImGui は押した位置と dividerX の比較をやめ、(a) メンバー dividerPressed_ (##compareDivider の IsItemActivated で立て、ボタンを離す / 比較を切ると落とす)、
    (b) メンバー dividerHovered_ (前フレームの IsItemHovered。関数の頭で読んで落とす) を GameMouseAreaFor へ渡す。帯にホバー中・押している間は gameArea_ = 0。
    実機の SendInput 確認で、最初の実装が「頭で dividerHovered_ を落としてから読む」バグで 1 フレーム漏らしていたのを見つけて直した
  - #2 (major) src\Editor\Windows\Look\LookSession.h/.cpp: 「切り離し」状態を追加 (hasOwner_ / detached_ / ownerEntity_。cameraFileId_ と cameraName_ は試しの持ち主のカメラ、camera_ は今の対象)。
    Update: 試しに変更が無ければ従来どおり追従 (カメラが無ければ ClearOwner)。変更があれば detached_ = true で試しを保持。元のカメラが対象に戻れば detached_ を解く。
    RenderOverride は切り離し中 nullptr。Apply は新しい戻り値 LookApplyResult::Detached。ChangeCount は切り離し中も数える。Revert は切り離し中なら ClearOwner → Update で今の対象へ読み直す。
    Reset() を ClearOwner() (カメラ側だけ) と Reset() (ClearOwner + newDocs_.clear()) に分割。EditorApp のシーン切替 (2 箇所) は Reset のまま
  - #2 src\Editor\Windows\Look\LookWindow.cpp: 帯 (Look_Detached に元のカメラ名 + 「試しを捨てて読み直す」)、適用ボタンの無効化とツールチップ (Look_DetachedApplyRefuse)。
    窓を閉じる確認の「適用」も切り離し中は灰色 + ツールチップ (破棄 / キャンセルだけ押せる)。カメラが無くても切り離し中は本体を描く (確認モーダルが出せるように)
  - #2 src\Editor\App\EditorApp.cpp DrawLookConfirmModal: シーン切替・終了の確認の「適用」も切り離し中は灰色 + ツールチップ
  - #3 src\Engine\Engine\Rendering\SurfaceOverride.h: SurfaceOverrideStats に uint64_t renderSerial を 1 つ追加 (ビューごとの上書き描画の通番。D3D 型なし、ABI 変更なし)。RenderSystem.cpp: 書き込みは surfaceOverrideStatsByView_ へ代入する直前に overrideSerial を入れる 1 行
  - #3 LookWindow.h/.cpp: StatsFreshness (Observe(serial, frame)。通番が 2 フレーム以上進まなければ不明) を足し、表面の行の対象数を、不明なら Look_TargetsUnknown「対象 — (Game ビューが非表示)」にする。うちスキン・除外注記も不明のときは出さない
  - #4 LookWindow.h: RequestClose() を追加 (変更あり → 確認を要求して開いたまま / 無ければ閉じる)。× ボタンと EditorApp のメニュー (MenuItem の戻り値で、開いていれば RequestClose、閉じていれば開く) が同じ経路。
    窓がタブの裏 (visible = false) で確認要求が立っているときは SetWindowFocus で前面に出す
  - #5 docs\test_checklists.md M109 節: 区分の順を「組み込みポスト (折りたたみ) / 表面 / ポスト」へ、カメラ切替・Play 中のクリック (最初のフレームも含めて)・対象数の「—」・メニューから閉じる確認の項目を追記。
    engine_spec §6.16 / ADR-043 / docs\look-window-shaders.md には区分の順もカメラ切替の扱いも書いておらず、触っていない
  - src\Engine\Core\Localization\LocalizationTable.inl: Look_TargetsUnknown / Look_Detached (%s = 元のカメラ名) / Look_DetachedRevert / Look_DetachedApplyRefuse を日英で追加
  - src\Editor\Windows\Look\LookSelfTest.cpp: 節 9b を追加 (カメラ切替 (a)〜(e)、GameMouseAreaFor 5 ケース、StatsFreshness 5 ケース)
技術解説:
  - 技術: 「切り離し (detached)」状態機械 — 試しには「持ち主のカメラ」がある。対象カメラが持ち主と違う / 消えたとき、試しに変更があれば試し・適用中 (applied_)・土台 (base_) を凍結して保持し、今の対象は camera_ だけが指す。
    凍結しておくので ChangeCount (試し対 applied_ の差) が持ち主のカメラの基準のまま意味を保つ。却下した案: 新カメラの applied_ を読み直して比べる — 別のカメラの値との差が「変更」と数えられ、試しがありもしない変更に見える
    持ち主の同一性は FileId (0 のときだけエンティティ ID) で判定する (従来の cameraChanged と同じ規則)。Reset の分割は「カメラ側 (ClearOwner)」と「予約 newDocs_ を含むシーン側 (Reset)」で、予約はシーン切替でしか消えない
  - 技術: ImGui のフレーム順と EngineLoop のマスク順 — EngineLoop は OnImGui より前に、前フレームの gameArea_ でゲームのマウスを切る (EngineLoop.cpp:2162-2178)。
    だから「押した」と分かってからでは 1 フレーム遅い。帯にホバーした時点 (押す前) で範囲を 0 にしておき、押している間は dividerPressed_ で保つ。0 の範囲は EngineLoop でクリック全捨て (既存の「画像の外で押した」と同じ)。
    却下した案: 帯を除いた矩形 — 1 枚の矩形で表せない / 押した位置と dividerX の比較の維持 — 分割線が動くと外れる (指摘の原因そのもの)
  - 技術: StatsFreshness — 描画通番 (renderSerial = ビューごとの surfaceOverrideSerial_) が進み続ける間は描かれている、止まれば非表示。窓が自分の ImGui フレーム数で「最後に通番が変わったフレーム」を覚える。
    RenderSystem 側にフレーム番号を持ち込まず、足した値は 1 つだけ。観測が無かった間は通番が変わっているはずなので、窓を閉じて開き直しても誤判定しない
  - コード: GameViewWindow.cpp
      const bool dividerHoveredLastFrame = dividerHovered_;   // OnImGui の先頭で読んで落とす
      dividerHovered_ = false;
      ...
      dividerHovered_ = ImGui::IsItemHovered();                // ##compareDivider の直後
      if (ImGui::IsItemActivated()) dividerPressed_ = true;
      ...
      gameArea_ = GameMouseAreaFor(imageRect, compare, dividerHoveredLastFrame, dividerPressed_, pressedOutsideImage);
    LookSession::Update (要点):
      edited = hasOwner_ && !SnapshotEqual(trial_, base_);
      found 無し: 持ち主無し→camera_ 無し / edited→detached_ = true / 変更無し→ClearOwner()
      持ち主でない found: edited→detached_ = true (camera_ = found、凍結) / 変更無し→ClearOwner して新カメラを持ち主にして読み直す
      持ち主の found: detached_ = false、従来の追従・baseChanged_ 判定
  - 前提・落とし穴: (1) 切り離し中の camera_ は「今の対象」で、cameraFileId_ / cameraName_ は持ち主。CameraName() は持ち主の名前を返す (帯用)。
    (2) ChangeCount は切り離し中、HasCamera() が false でも数える (HasChanges が閉じる・シーン切替の確認を出すため)。ここを外すと確認が出ずに黙って捨てる経路が復活する。
    (3) Apply は切り離し中に必ず Detached を返す。UI は灰色にしているが、EditorApp の確認モーダルと窓の確認の両方を同じ規則で灰色にしてある。
    (4) dividerHovered_ は「読んでから落とす」順を崩さない (最初の実装は先に落としていて 1 フレーム漏れた)。 (5) 帯にホバーしている間、ゲームはマウス位置も受け取らない (帯 12 px)。
    (6) 表面の行の対象数は Game ビューが前面でなければ「—」。除外数がビュー全体の値で代用されている点は従来どおり (sub-05 了承済み)。
    (7) EngineLoop / RenderSystem の描画結果・sim・replay には触れていない (stats の 1 値を足しただけ)。
仕様との差分:
  - [追加] LookApplyResult::Detached を新設 — 適用の失敗理由を呼び出し側が区別できるようにするため (sub-11 が「新しい戻り値を足してもよい」としている)
  - [追加] 窓がタブの裏で閉じる確認が要求されたとき SetWindowFocus で窓を前面に出す — メニューから閉じるとき、確認がタブの裏で出ず何も起きないように見えるのを防ぐため (最小・可逆)
  - [追加] 窓の確認モーダル (EditorApp 側のシーン切替・終了用も) の「適用」を、切り離し中は灰色にしてツールチップに理由を出す — sub-11 が選択肢の 1 つとして許している
  - [追加] 帯のカメラ名は持ち主のカメラ名だけ (今の対象の名前は帯に出さない) — spec の「帯に元のカメラ名を出す」に従った最小実装
  - [未実装] 手動確認の「—」(Game タブ背面) の窓撮影と、メニューから閉じたときの確認モーダルの撮影は撮っていない (下の検証と不安・質問)
検証:
  - ビルド: Debug / Release を MSBuild で全体ビルド → エラー 0
  - MYE_SELFTEST_ONLY=fxstack,surfaceoverride,surfaceoverriderender,groupmask,groupmaskrender,surfaceskin,look,standardpost,standardsurface Debug Editor.exe --selftest (最終ビルド) → 9 suites, 0 failed。look の新ケース (camera swap (a)〜(e) 13 件 / mouse area 5 件 / stats 5 件) はすべて PASS
  - Debug Editor.exe --selftest-full (CWD = リポジトリルート。GameViewWindow のホバー修正の前のビルド。その差は GUI 経路だけで selftest は通らない) → 154 suites, 2 failed = modalsynth / terminalconpty (既知・範囲外)。part / fractureskin / skinbounds / meshshape は PASS
  - Release Editor.exe --selftest (最終ビルド) → 134 suites, 1 failed = modalsynth (既知)
  - tools\check_rules.ps1 → 0 error / 72 warning (基点と同じ件数)
  - MYE_REPLAY_JOBS=3 tools\replay_verify.bat (最終ビルド) → all 24 jobs passed / [PASS] replay consistency
  - 実機 (SendInput、Release、一時プローブ入りビルド): Editor.exe --autoplay (flow_game)、ルック窓を開いて比較 ON、Game タブ前面、Look 窓は分割線に重ならない位置へ。mouse_event で
    (対照) 分割線から 150 px 離れた画像の上を押して離す → ゲームへ左ボタンが渡ったフレーム 158〜164。
    (分割線) 分割線にホバー → 押す → 左へ 150 px → 右へ 150 px (6 px を大きく超える) → 離す → 渡ったフレーム 0。
    ホバー修正の前の同じ手順では 1 フレーム漏れており (最初のフレームの経路を実測で確認)、修正で 0 になった。プローブ (EngineLoop のログ・GameViewWindow のログ・窓の位置固定・Game フォーカス) は全部外し、grep PROBE_TEMP / MYE_PROBE が 0 件、git status に残りなし
  - 未実行: 対象数「—」の窓の画面撮影 (判定は StatsFreshness の SelfTest のみ)、メニューから閉じたときの確認モーダルの画面撮影 (コードの経路のみ。MenuItem → RequestClose → closeConfirmRequested_ → DrawCloseConfirm)、カメラ切替の帯の画面撮影 (LookSession の状態は SelfTest、帯の描画は未確認)
自己採点 (1-5):
  仕様適合: 4 — #1〜#5 を実装し、受け入れ 27・28 の状態は SelfTest と実機で確認した。帯 / 「—」 / メニュー確認は画面を見ていない
  正しさ: 4 — 分割線のクリック遮断は実入力で 0 フレームを確認 (修正前の 1 フレーム漏れも実測で再現して直した)。カメラの切り離しは SelfTest の 5 経路。帯の見た目・メニュー経路は未確認
  コード品質: 4 — 純関数と状態機械を分けテスト可能にした。切り離し中の camera_ と持ち主の二重性は説明コメントとヘッダの注記で補ったが、状態が増えた分読むコストがある
  テスト: 4 — GameMouseAreaFor / StatsFreshness / 切り離しの (a)〜(e) をスイート look に追加。実機はプローブ入りで 1 回確認しただけで、自動テストとしては残していない
不安・質問:
  - 帯にホバーしている間、ゲームがマウス位置も受け取らなくなる (帯 12 px)。ゲームがホバー反応を使う場合に分割線の近くだけ反応が止まる。比較中のみなので許容した
  - 切り離し中に Play へ入ると Update の env.playing で Apply が元から拒否される。Revert でカメラを選び直すまで試しは凍結のまま、という挙動で良いか
  - 「—」と帯と確認モーダルの見た目は未確認。reviewer か手動確認 (test_checklists に追記済み) に回したい
触ったファイル:
  - C:\HAL\MyEngin\src\Editor\Windows\Scene\GameViewWindow.h
  - C:\HAL\MyEngin\src\Editor\Windows\Scene\GameViewWindow.cpp
  - C:\HAL\MyEngin\src\Editor\Windows\Look\LookSession.h
  - C:\HAL\MyEngin\src\Editor\Windows\Look\LookSession.cpp
  - C:\HAL\MyEngin\src\Editor\Windows\Look\LookWindow.h
  - C:\HAL\MyEngin\src\Editor\Windows\Look\LookWindow.cpp
  - C:\HAL\MyEngin\src\Editor\Windows\Look\LookSelfTest.cpp
  - C:\HAL\MyEngin\src\Editor\App\EditorApp.cpp
  - C:\HAL\MyEngin\src\Engine\Engine\Rendering\SurfaceOverride.h
  - C:\HAL\MyEngin\src\Engine\Engine\Rendering\RenderSystem.cpp
  - C:\HAL\MyEngin\src\Engine\Core\Localization\LocalizationTable.inl
  - C:\HAL\MyEngin\docs\test_checklists.md
  - C:\HAL\MyEngin\plans\m109-look-window\sub-11.md (実装メモ節のみ)
申し送り:
  - 実機の分割線確認の道具は C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\divdrag.ps1 (プローブのログに依存するので、そのままは再実行できない)
  - LookSession::ClearOwner は public に置いた (Reset の分割の片側)。外から呼ぶ用途は無いので、気になれば private へ
  - 切り離し中の Play 入りの挙動 (上の質問) は、Look 窓の Play 中の「適用は押せない」と同じ扱い
```

## フィードバック履歴
- (作成) 2026-12-08 review-1 の REVIEW_RESPONSE で新設。#1・#2 は major、#3・#4 は minor。#5 は planner が spec を訂正し、docs の追従をこのサブで行う
- round 1: VERDICT OK。受け入れ 1 (SendInput で分割線のドラッグがゲームへ渡ったフレーム 0。修正前の 1 フレーム漏れも実測で再現)・2 (LookSelfTest の (a)〜(e) 13 件)・3 (StatsFreshness の SelfTest。受け入れ条件は「スクショまたは SelfTest」)・4 (MenuItem → RequestClose の経路)・5 (test_checklists の差分)・6・7 を確認した。追加 4 件は了承し spec §4.1 に反映。不安・質問への回答: (1) 帯へのホバー中はマウス位置も渡さない — 許容 (sub-11 の 1 で想定済み) (2) Play 中の切り離し — 今の挙動でよい。停止でシーンが戻れば元のカメラが対象に戻り自動で解ける (spec §4.1 に明記) (3) 帯・「—」・確認モーダルの見た目は reviewer round 2 で撮って見る。nit: (a) 帯へ移動したフレームにそのまま押す入力 (ペンやタッチのタップ、カーソルの瞬間移動) は前フレームのホバーが無いので 1 フレーム漏れうる。マウスの通常操作では起きない (b) 詳細を開いた最初の 2 フレームは、Game ビューが背面でも古い数が出うる (StatsFreshness の初回観測) (c) `Look_TargetsAll` の行で `,` の後の空白が消えた (無関係な空白の変更) (d) `ClearOwner` は外から呼ばないなら private へ。件名 "M109l: ルック窓のレビュー修正 (比較の分割線がゲームへクリックを渡さない・カメラが変わっても試しを捨てない ほか)"
