# review-2 — m109-look-window

- 対象コミット範囲: `629934243db0a45a986ef00888e92b423cf508d9..cb4745b7`。round 2 で新しく見たのは `f6c436c6..cb4745b7` の 2 本:
  - cb4745b7 M109l: review-1 の修正
  - a439f55d: AGENTS.md の規則番号の訂正。M109 の範囲外で、差分 1 行を確認しただけ
- 日付: 2026-12-08
- 置き場所: 以下の `<rv2>` は `C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\rv2\`

```
REVIEW: PASS
round: 2
軸 (1-5):
  製品の深度: 4 — 異常時の扱いは仕様どおりになった。カメラの切替・消失で試しを保持し (切り離し)、Undo でカメラが戻れば FileId で持ち主に戻る。カメラ消失でも newDocs_ を残す。SelfTest で確認した 5 経路 (a)〜(e) はすべて PASS (<rv2>\selftest_full.log)。残るのは minor 3 件
  機能性: 4 — 受け入れ 27・28 は SelfTest (look の新ケース 23 件 PASS) とコードの経路で満たしている。27 の実機確認は coder の SendInput の記録 (ゲームへ渡ったフレーム 0) によるもので、私は再実行できなかった (下記)。分割線を押した 1 フレーム目の遮断には、ホバーが 2 フレーム前から必要になる一つずれがある (指摘 1)
  ビジュアルデザイン: 3 — round 2 で増えた 3 画面は撮れておらず、未確認。3 画面は、切り離しの帯 / Game タブが背面のときの対象数「—」/ メニューから閉じたときの確認モーダル。下の「検証した手段」に書いた環境要因で Editor が入力を受けなかった。round 1 で見た画面には、今回の差分で変わったところは無い
  コード品質: 4 — 改善点: ゲームへ渡すマウス範囲を純関数 GameMouseAreaFor に、統計の新しさを StatsFreshness に切り出し、どちらにも SelfTest がある。Reset を ClearOwner と Reset に分け、予約の寿命をシーン側へ寄せた。check_rules は 0 error / 72 warning で、round 1 と同数。ABI・SimSnapshot・TypeId は変更なし。気になる点: GameMouseAreaFor へ渡すホバーが 1 フレーム古い (指摘 1)
指摘:
  1. [minor] 宛先: coder — 分割線を押した 1 フレーム目を塞げるのは、押す 2 フレーム前から帯にホバーしていたときだけ。帯に乗った直後のフレームで押すと、その 1 フレームはゲームに漏れる — 根拠: 次のコード経路。実機では再現していない。
     - `src\Editor\Windows\Scene\GameViewWindow.cpp:123` で `dividerHoveredLastFrame = dividerHovered_` (N-1 のホバー) を読む。
     - `:210` で今のフレーム N のホバーを `dividerHovered_` に入れる。
     - `:258` で `gameArea_(N)` を `dividerHoveredLastFrame` (= N-1 のホバー) から決める。
     - EngineLoop は `gameArea_(N)` をフレーム N+1 の入力のマスクに使う (`EngineLoop.cpp:2162, 2177-2180`)。そのため、押したフレーム P の入力を塞ぐには P-2 のホバーが要る。仕様の意図 (sub-11 の「前フレームの時点で帯にホバーしていたら」、コメントの「押した 1 フレーム目は前フレームのホバーで塞ぐ」) は P-1 のホバーで足りるはず。
     - coder の SendInput では、押す前に 600 ms ホバーしている (`scratchpad\divdrag.ps1`) ので、この差は出ない。SelfTest は純関数だけなので、これも検出できない。
     - 影響は小さい。帯に乗ってから 1 フレーム以内に押したときだけ漏れる。
     — 期待: `:258` で渡すのを `dividerHovered_` (`:210` で更新済みの、今のフレームのホバー) にする。前フレームの値を持ち越す変数は不要になる。帯に乗ったのと同じフレームで押した場合はどうしても塞げないので、その限界をコメントに書く。
  2. [minor] 宛先: coder — 帯にホバーしている間 (押していなくても)、ゲームのマウス座標が Game ビューの画像基準ではなくエディタ全体のクライアント座標になる — 根拠: コードの経路。実機では再現していない。
     - 範囲が 0 のとき、`Input::RebaseSurfaceToArea` は何もしないで戻る (`src\Engine\Platform\Input.cpp:271-275`、`area.w <= 0` で return)。
     - そのため `mouseSurfX/Y` と `surfW/H` はウィンドウ全体の値のまま sim に入る (`EngineLoop.cpp:2177-2180`)。
     - 「画像の外で押した」ときも同じ経路だが、そのときはカーソルが画像の外にある。今回は画像の中 (帯の 12 px) にいるので、ゲームから見ると、カーソル位置に追従する処理 (UI のホバー、照準など) がその間だけ別の位置へ跳ぶ。
     - coder の「不安・質問」にある「帯にホバー中はゲームがマウス位置も受け取らなくなる」とは振る舞いが違う。実際は、位置が止まるのではなく、別の座標系の値になる。
     — 期待: どちらかに直す。
     - ボタンとホイールだけを捨てて、面の取り直しは画像の矩形で行う (例: GameMouseAreaFor がマスク用とリベース用の 2 つを返す)。
     - または、帯の間は位置を直前の値に保つ。
     - 直せない場合は、許容する振る舞いとして ADR-043 か test_checklists に書く。
  3. [minor] 宛先: coder — カメラが消えたときの帯の文言が、仕様と違う — 根拠:
     - spec.md:144 (§4.1) は、変わったときは「ルック対象のカメラが変わりました (試しは «元のカメラ名» のもの)」、消えたときは「«元のカメラ名» が見つかりません」と書き分けている。
     - 実装は両方の場合に `Look_Detached` 1 本 (「対象のカメラが変わりました。この試しは「%s」のもので…」、`LocalizationTable.inl:4022`、`LookWindow.cpp:360`) を出す。カメラを削除したときも「変わりました」と出る。
     — 期待: 対象カメラが無い (`!HasCamera()`) 切り離しでは、「見つかりません」の文言を出す (日英 2 つ、`%s` の順を揃える)。仕様側を 1 本に緩めるなら、宛先は planner。
検証した手段:
  - ビルド: Debug / Release を MSBuild でインクリメンタルビルドし、どちらも exit 0 (HEAD cb4745b7)。
  - 静的規則: `tools\check_rules.ps1` → 0 error / 72 warning。
  - 自己テスト: `bin\x64\Debug\Editor.exe --selftest-full` を CWD = リポジトリルートで実行 → 154 suites 中 2 FAIL。
    - FAIL は modalsynth / terminalconpty の 2 本だけで、どちらも既知の範囲外。
    - M109 の 9 スイートはすべて PASS。
    - look に追加されたケースはすべて PASS: 切り離し (a)〜(e) 13 件、mouse area 5 件、stats 5 件。
    - ログ: <rv2>\selftest_full.log
  - Replay: `MYE_REPLAY_JOBS=3 tools\replay_verify.bat` → `all 24 jobs passed in 370.1s` / `[PASS] replay consistency (Debug/Release, 17 scenes …)`。ログは <rv2>\replay_verify.log。
  - 読んだ範囲: cb4745b7 の全差分。
    - コード: GameViewWindow.cpp/.h、LookSession.cpp/.h (Update の状態遷移・ClearOwner/Reset・RenderOverride・Apply・Revert)、LookWindow.cpp/.h (帯・ツールチップ・StatsFreshness・RequestClose・DrawCloseConfirm)、EditorApp.cpp (メニュー・DrawLookConfirmModal)、RenderSystem.cpp と SurfaceOverride.h の renderSerial、LocalizationTable.inl、LookSelfTest.cpp の節 9b。
    - 計画・文書: spec.md の §4.1 / 受け入れ 27・28 / 変更履歴、test_checklists の M109 節、sub-11.md。
    - 突き合わせ: EngineLoop.cpp:2156-2182 / 3117-3118、Input.cpp:262-280、imgui_impl_win32.cpp の UpdateMouseData。
  - 画面確認 (planner の nit 5 の依頼): 実施できなかった。経緯は次のとおり。
    - 試した手順: Release の Editor.exe を起動 (CWD = <rv2>\work、一時シーン `assets\scenes\_rv2look.*` は終了後に削除済み) し、user32 の mouse_event と PostMessage でメニュー・Hierarchy のクリックを送った。
    - 結果: どちらもエディタに反映されなかった (<rv2>\img\03_crop.png、04_crop.png。メニューが開かず、選択も付かない)。PrintWindow による窓の撮影はできている。
    - 原因: デスクトップに Windows セキュリティのファイアウォールの許可ダイアログ (server.exe、PickerHost PID 37168、開始 07:43:37 = 私の起動より前) が出たままで、前景を持っている (GetForegroundWindow で確認)。Editor は前景を取れず、送った入力も効かなかった。
    - このダイアログはユーザーのセキュリティ判断なので、許可・キャンセルとも押していない。いまも出たまま。
    - 3 画面は docs\test_checklists.md の M109 節の手動項目 (sub-11 で追記済み) に残る。ダイアログに応答したあとに撮り直すなら、<rv2>\ui2.ps1 (PostMessage + PrintWindow の補助) と <rv2>\mkscene.py (一時シーンの作成と削除) が使える。
  - 未検証:
    - 指摘 1・2 の実機再現。
    - 分割線ドラッグの実機確認を、私自身ではやり直していない (coder の SendInput の記録に依存)。
    - 上記 3 画面。
前回指摘の消込:
  1. (major、分割線のドラッグでクリックが渡る) 解消
     - 押したことを dividerPressed_ (IsItemActivated から離すまで) で保つので、ドラッグ量に関係なく遮断が続く (GameViewWindow.cpp:183-185, 211-213)。
     - 1 フレーム目は前フレームのホバーで塞ぐ。純関数 GameMouseAreaFor の SelfTest が PASS。coder の SendInput の記録では渡ったフレーム 0。
     - 残りは指摘 1 (ホバーの一つずれ) と指摘 2 (帯の間の座標) で、どちらも minor。
  2. (major、カメラの切替・消失で試しを黙って捨てる) 解消
     - LookSession::Update が、変更のある試しを detached_ として保持する。描画に渡さず (RenderOverride → null)、適用も拒否する (Apply → Detached)。
     - 元のカメラに戻れば帯が解ける。消失しても newDocs_ が残る。SelfTest (a)〜(e) が PASS。
     - 帯の見た目は未確認。消失時の文言は指摘 3。
  3. (minor、対象数が描画されていないと 0) 解消
     - SurfaceOverrideStats::renderSerial と StatsFreshness で、通番が 2 フレーム止まったら「対象 — (Game ビューが非表示)」を出す (LookWindow.cpp の DrawRowDetail)。SelfTest は PASS。画面は未確認。
  4. (minor、メニューで閉じると確認を通らない) 解消
     - EditorApp.cpp:2069-2075 の MenuItem の戻り値で、開いていれば LookWindow::RequestClose (LookWindow.h:70) を呼び、× と同じ確認経路に乗る。窓がタブの裏なら SetWindowFocus で前面に出す。モーダルの画面は未確認。
  5. (minor・planner、一覧の区分の順) 解消
     - ユーザー判断により実装どおりとし、spec §4.1 と docs\test_checklists.md の M109 節を実装に合わせて直した (cb4745b7 の差分で確認)。
  新規指摘 1〜3 の出どころ: 1・2 は今回の修正で入ったコードの問題、3 は今回足された仕様の文言と実装のずれ。round 1 の見落としではない。
```
