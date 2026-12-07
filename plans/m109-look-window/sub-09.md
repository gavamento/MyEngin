# sub-09: 文書と仕上げ (ADR-043・engine_spec・Runtime 確認)

- 依存: sub-06, sub-07, sub-08, sub-10
- 状態: OK (commit f6c436c6)
- 往復: 0

## やること
1. **ADR-043** (`docs/adr/ADR-043-look-window.md`): 決定と却下案 — fxstack v2 を「カメラのルック」とする / 派生マテリアル方式 / 描画グループ (NoHash、Unity Rendering Layers 相当) / Custom Depth 方式のマスク / viewKey 1 を比較に借りる / ポストの時計を描画通番にする / 試し・適用・保存の流れ (1 Undo エントリ) / **Scene ビュー注入の方針変更** (M78 §4.1 #5「エディタ視界は不変」を「既定は不変、ルックを表示 ON のときだけ注入」へ。既定 OFF の根拠と、`CameraFxState` を消してよいビューの規則) / **スキンのサーフェス** (生成エントリのスキン版 = `gWorld` に skin × World を入れて作者の VSMain を呼ぶ。個別マテリアルでも使える。速度は既存スキンと同じ v1 制限)。spec §2 の根拠と公式情報の URL を引く
2. **engine_spec.md**: ルック窓・fxstack v2・RenderGroup (TypeId 102、SimSnapshot は v82 のまま = 理由も)・`MyEnginePostFrame` の拡張・標準シェーダー集・制限 (Deferred の画面空間効果・半透明マスク・スキン速度の v1 制限・アトラス影の変位なし) と、Scene ビューの「ルックを表示」、M79 の「スキン + サーフェス未対応」の記述の削除・更新を該当章へ。§6.3 の規則 15 許可リストに足したものがあれば同時に更新
2b. (sub-03 の申し送り) engine_spec のポストの物単位の制限に書くこと: TAA のジッタがあるビューだけ遮蔽物の縁へ最大 1 画素しみ出す (ジッタ無しは 0) / 深度比較を近傍の最大にする条件は `taaEnabled && jitterPixels != 0` (TAA 以外でジッタを載せる経路を足すときはこの条件を見直す) / 膨張は手前の物の上へ広がらない / マスクの GPU 資源 (マスク RGBA8 × 2 + D24S8 + 可視 RGBA8 × 2 + zLimit と膨張用の R32G32_FLOAT、どれもビュー解像度。グループ付きパスがあるビューだけ確保) / `RenderGroups::EffectiveMask` の費用 (Debug・WARP で深さ 3〜5 なら 1 個 10 us 未満、不透明物 1000 個で 10 ms 前後。グループ付きパスがあるときだけ) / depthSRV が無いビューは深度比較なし
3. **作者向け docs**: 標準シェーダーの一覧と、自作シェーダーを上書きで使うときの規約 (`_BaseColor` / `_MainTex` / `_NormalMap` の名前で引き継がれる、ポストの新しい定数)、スキンで使うときの規約 (`gWorld` を使う・`BLENDINDICES` / `BLENDWEIGHT` は予約)
4. **docs/test_checklists.md**: ルック窓の手動確認 (試し / 適用 / Undo / 保存 / 未保存で閉じる / Play 中 / 比較の分割線と Play 中のクリック / Runtime での見え方) / 未保存シーンで適用 → 名前を付けて保存 (実ダイアログ) で `<シーン名>.fxstack.json` ができ、続けて新規シーンで適用 → 保存しても `.meta` の GUID が重複しない (sub-05 round 3 の申し送り) / sub-06 実装メモの「手動確認手順」1〜7 (比較の分割線ドラッグ中にゲームへクリックが渡らないこと = sub-06 受け入れ 5 の実機確認を含む。可能なら Runtime の実入力テストと同じ SendInput の手順で自動化して確かめる)
5. **Runtime 確認** (撮影は `--frames N` (N > `--shot-frame`) を必ず付ける。`--screenshot` だけではプロセスが終わらない既知の挙動。sub-01 round 1 で「撮影後に Runtime.exe が終了しない」と報告があったので、`--frames` 付きで正常終了することもここで確かめ、付けても終わらなければ不具合として planner へ返す): 表面の全体上書き (StdToon、スキンのキャラクターを含む) + グループ付きポスト (StdOutline を G1) を適用・保存したシーンを Runtime.exe で撮り、エディタの Game ビューの絵と同じ見た目であることを確かめる (画像パスを実装メモへ。シーンは一時物でよい)
5b. (sub-10 round 1 の申し送り) ホットリロード (作者の surface を書き換え) とデバイス復旧 (`RecreateAll`) の後に、スキンのサーフェスが新しいシェーダーで描き直されることを確かめる。手動か SelfTest のどちらでもよい。動かなければ planner へ返す
5c. (sub-04 round 1 の申し送り) RT を ON にしたシーンで表面の全体上書きを適用し、落ちない・WARN が毎フレーム出ない・RT のインスタンス表が派生マテリアルの増減で破綻しないことを確かめる (RT の受光が上書きした物に正しく掛かることは求めない = spec §3 のスコープ外)。駄目なら planner へ返す
5d. (sub-08 の申し送り、司会が発見) Deferred の実画面を撮り直す。sub-08 の撮影 `std_surf01/f02/f06/f09_*_deferred.png` は Forward の d01/d02/d06/d09 と**バイト一致** (sha256 同一) で、`--deferred` を渡しても flow_game + CesiumMan の構成で Deferred が効いていなかった疑いがある (sub-07 の flow_game 単体では Forward と Deferred の基準は違っていた)。手順: (1) まず基準 (ルック無し) を Forward と Deferred で撮り、2 枚が違うことを確かめる (同じならスクショの経路が Deferred を選べていない = 原因を調べ、Runtime の不具合なら planner へ返す)。(2) StdToon / StdRim / StdWobble / StdHologram を Deferred で撮り、Forward と見比べて「上書きした物の見た目は同じ、SSAO など画面空間の効果だけが違う」ことを目視する。(round 1 で訂正: 全体上書きで全メッシュが上書きになると GBuffer に画素が残らず Forward とバイト一致するのが正しい挙動。ハッシュの違いは一部の物 (グループ) だけを上書きした構成で確かめる)(3) 標準ポストのうち深度を読む StdOutline を Deferred で 1 枚。画像パスと目視の結果を 1 枚 1 行で実装メモへ。sub-08 の round 1・2 の判定で「Deferred が Forward と同じ見た目」とした画像の証拠は無効 (経路の試験は SelfTest standardsurface が Forward / Deferred の両方で持つ)
6. 提出前の全体検証。`modalsynth` / `terminalconpty` が FAIL のままなら基点 (`62993424`) のビルドで同じ FAIL が出るかを切り分け、出るなら既存の不具合として台帳の申し送りへ、出なければ M109 の退行として planner へ返す (sub-01 round 1 から持ち越し。ConPTY は Claude Code 配下のコンソール起動による環境依存の疑い)

## やらないこと (このサブでは)
- 新しい機能・コードの変更 (見つかった不具合は「仕様との差分」に出し、planner が差し戻しサブを判断する)
- 版 (`kEngineVersion`) の更新 (master 取り込み時に司会)

## 触る場所 (planner の見立て)
- `docs/adr/ADR-043-look-window.md` (新規)
- `engine_spec.md`
- `docs/test_checklists.md`
- 作者向け docs (既存の project-shaders 系 docs の隣)

## 受け入れ条件 (このサブ)
1. ADR-043 と engine_spec が実装 (sub-01〜08 のコミット) と一致する。番号 (TypeId 102 / SimSnapshot v82 据え置き / ADR-043) が実コードと一致 — 文書の差分レビュー + grep
2. Runtime.exe で保存したルックが出る (表面の全体上書きとグループ付きポスト) — Runtime.exe の `--screenshot`
3. `bin\x64\Debug\Editor.exe --selftest-full` PASS、`bin\x64\Release\Editor.exe --selftest` PASS
4. `tools\check_rules.ps1` 0 error
5. `tools\replay_verify.bat` PASS

## 検証コマンド
- `bin\x64\Debug\Editor.exe --selftest-full`
- `bin\x64\Release\Editor.exe --selftest`
- `tools\check_rules.ps1`
- `tools\replay_verify.bat`
- Runtime.exe の `--screenshot`

## 実装メモ (coder が追記)

SELF_EVAL: sub-09 (round 1)
実装:
  - docs/adr/ADR-043-look-window.md (新規) — 決定 10 項目と却下案 (fxstack v2 = カメラのルック / 派生マテリアル / RenderGroup (TypeId 102、NoHash、SimSnapshot v82 据え置きの理由) / Custom Depth 方式のマスク / 描画通番の時計 / viewKey 1 を比較に借りる / 試し・適用・保存 = 1 Undo エントリ / Scene ビュー注入の方針変更 (M78 §4.1 #5 の条件付き変更、既定 OFF の根拠 3 点、`CameraFxState` を消してよいビューの規則 `fxMayErase`) / スキンのサーフェス / 標準シェーダーの置き場)、公式情報の URL 4 本、制限、検証
  - engine_spec.md — §6.16 を新設 (fxstack v2、派生マテリアル、スキンのサーフェス、RenderGroup、グループマスク (制限・GPU 資源・2b の 6 項目)、`MyEnginePostFrame` の 48 バイト表、LookOverride / FxStackLibrary / ポリシー変更、試し・適用・保存、比較、標準シェーダー集 (Halftone の二分法の費用は未計測と明記)、既知の制限)。§12.2 の表に M109 の行、§13 に ADR-043、番号の行に「after M109: ABI v37, TypeId 102, SimSnapshot v82, ADR-043」。§6.3 の許可リスト (規則 16) は追加が無いことを §6.16 に明記
  - docs/look-window-shaders.md (新規、作者向け) — 標準シェーダー 21 本の一覧と Properties、自作表面を上書きで使う規約 (引き継ぎ名・自作サーフェス除外・Deferred の制限・変位と boundsPadding)、スキンで使う規約 (`gWorld`・`BLENDINDICES` / `BLENDWEIGHT` は予約・`MyEngineBones`・制限)、ポストの新しい定数 (CB の表)、グループ
  - docs/surface-shaders-deferred-limits.md — 末尾に「スキンメッシュ + サーフェス (M109 で対応)」を追記 (M79 の「未対応」を解消した旨)
  - docs/test_checklists.md — 「M109: ルック窓」節を追加 (試し / 適用 / Undo / 保存 / 未保存で閉じる / Play 中 / 範囲・グループ・ライブラリ / 未保存シーンの保存先と GUID 重複 (sub-05 r3) / 比較と Play 中のクリック (sub-06 の手動確認 1〜7 を転記) / Scene ビューのルック表示 / スキン・ホットリロード・デバイス復旧・RT / Runtime / 標準シェーダー)
  - コードの変更は無し (一時のプローブ・一時シーン `assets\scenes\_lookprobe.*`・一時シェーダー `ZLookSkinProbe.surface.hlsl` は撮影後に消し、`git status` で確認済み)
技術解説:
  - 技術: Deferred の全体上書きが Forward とバイト一致するのは想定どおり (推論 + 反証データあり) — 上書きした物はサーフェス経路 = GBuffer の外の「光パス後のフォワード段」で描かれる。全メッシュを上書きすると GBuffer に画素が残らず、SSAO など GBuffer を読む効果の対象が無くなるので、Deferred の最終画像は Forward と同じコードの結果になる。「Deferred が効いていない」証拠にはならない。Deferred が実際に動いていることの根拠は 3 つ: (1) Runtime のログに `[render] path switched to Deferred` が出る (2) 上書きなしの基準が Forward と違う (差の出る画素 259,182 / 518,400、平均差 0.28 / 255) (3) 上書きを一部の物 (グループ 1) だけにすると Forward / Deferred は上書きした物の中で一致し (差が 30 を超える画素 0)、周囲 (壁・床・影) だけが違う。sub-08 の「画像が Forward と一致」は、全体上書き + 暗いシーン + SSAO 既定ではこうなるのが正しい挙動で、撮影経路の不具合ではなかった (`args.insert(1, '--deferred')` も正しく効いている)
  - 技術: スキンのサーフェスのホットリロード / デバイス復旧の確認方法 — キャラクター (CesiumMan、スキン) だけを RenderGroup 1 + グループ範囲の表面上書きにし、作者の surface (`ZLookSkinProbe.surface.hlsl` = ToonFlat の PS を純色 `float3(0,1,0)` を返すよう置換した一時物) で描く。純色の画素数 (緑 = r<40,g>180,b<40) を数えれば「スキンがそのシェーダーで描かれている」を判定できる (他の物は元のまま)。ホットリロードは `--shot-every 20` で連番 PNG を出しながら、別プロセスから最初の PNG が出た後にシェーダーの色を赤へ書き換える。デバイス復旧は `--simulate-device-lost 10` (frame 11 で `[device] recovery started`) と無しの 2 回を同じ画素数で比べる
  - 技術: RT の確認構成 — RT のインスタンスは `ResolveRtScope` の「個別設定 → タグ規則 → 既定 OFF」を通った物だけ BVH に入る。flow_game のままでは `[rt] mode 0: 0 instances` で何も検証できないので、MeshRenderer に Tag ビット 0 を付け `--rt-scene-tags 0 --rt-receiver-tags 0 --rt-gi --rt-shadow --rt-refl --deferred` で起動して 7 instances / 780 triangles にした。実行中に fxstack ファイルを書き換える (Toon 全体 → 空 → Rim (タグ) → Toon + Rim → Wobble) と、`FxStackLibrary` が更新時刻で読み直し、派生マテリアルが増減する
  - 技術: Editor の Game ビューを `--screenshot` で撮る — Editor にタブを選ぶ CLI は無く、プローブ (コード変更 + 再ビルド) を避けるため、CWD (リポジトリ外 `scratchpad\work9d`) の `imgui.ini` のドックノード 0x5 でシーン / ゲームのタブ順を入れ替え (`DockId=0x00000005,0` ↔ `,1`) して `Selected=` を存在しない ID にし、先頭 (ゲーム) を前面にした
  - 技術: 基点との切り分け — `git worktree add --detach <scratchpad>\base_wt 62993424` で基点を別の場所へ展開し、追跡されていない 800 MB の `external\eos-sdk` はジャンクションで共有して `MSBuild MyEngine.sln -t:Editor -p:Configuration=Debug` (131 秒)。`MYE_SELFTEST_ONLY=modalsynth,terminalconpty` を付けた `--selftest` を回した。終了後はジャンクションを `rmdir` で先に外してから `git worktree remove` (リンク先を消さない順序)
  - コード: 文書の中身の根拠は実コード — 番号は `SimSnapshot.h` (82) / `EngineAPI.h` (`MYE_API_VERSION` 37) / `Components.h` の `RenderGroupComponent` / `RenderTypes.h` (`kMaxBones` 128) と照合。CB の表は `ProjectPostCommon.hlsli`。`ShouldInjectProjectFxStack(cameraOverrideActive, lookRequested)` の実シグネチャを ADR / engine_spec に反映。D3D の許可リストは `tools/check_rules.ps1` の規則 16 (spec / sub は 15 と書いていたが実際は 16。この M109 で許可リストへの追加は無く、`git diff 629934243..HEAD -- tools/check_rules.ps1` は規則 9 の照合表 2 行だけ)
  - 前提・落とし穴: (1) PowerShell から `Editor.exe` を `> file` で起動すると GUI サブシステムのため待たずに戻り、`$LASTEXITCODE` も空になる。パイプ (`| Out-File`) を付ければ待つ。最初の起動で重複したプロセスが 2 本走ったので自分で起動した 2 本 (PID 40704 = 重複した Debug --selftest-full、PID 46048 = 後述の撮影スクリプトのハング) だけを止めた。(2) 撮影スクリプトで `subprocess.Popen(stdout=PIPE)` を読まずに待つとログでパイプが詰まってハングする (RT 付きのログは多い) — ファイルへ出す。(3) `python -I` は user site を無効にして numpy が見えなくなる (自作スクリプトでは付けない)。(4) hot reload の判定は全画面を純色で上書きすると「キャラクターの色」と「床の色」を区別できない — グループ範囲でキャラクターだけを上書きして数える。(5) flow_game の GameLogic は数秒でタイトル画面へ戻るので、長い撮影 (frame 150 以降) にキャラクターは居ない (不具合ではなく基準 z_base_f200.png で確認)
仕様との差分:
  - [追加] docs/look-window-shaders.md を新規作成 (sub の「作者向け docs」の置き場所。既存の project-shaders 系は `docs/project-shaders-tex2d-defaults.md` と `docs/surface-shaders-deferred-limits.md`。後者にはスキンの追記も入れた)
  - [差分] sub の「M79 の『スキン + サーフェス未対応』の記述の削除・更新」: 該当記述は engine_spec にも docs にも無く、`plans/m79-project-surface-shaders/spec.md` の表の 1 行 (L33) だけだった。計画ファイルは経緯の記録として触らず、`docs/surface-shaders-deferred-limits.md` に「M109 で対応」の節を足して更新とした
  - [差分] 5d の期待「Forward とハッシュが違う」は、全体上書きでは成立しない (上記。全体上書きは Forward / Deferred がバイト一致)。一部の物 (グループ) の上書きでは違う。planner は spec / sub の文言を直すか判断してほしい (経路の不具合ではなく Runtime の変更は不要)
  - [差分] 5 (Runtime 確認) の保存済みシーンは、ルック窓の「適用 → 保存」の UI で作ったのではなく、エンジンの書式 (fxstack v2) で手書きした一時物 (窓の適用・保存の書き込み経路は SelfTest `look` が見ている)。Editor の Game ビューは実ウィンドウで撮った (Look 窓の UI ではなく、保存済みのシーンを開いた絵)
  - [未実施] test_checklists の「Play 中の分割線ドラッグでゲームへクリックが渡らない」(sub-06 受け入れ 5) の SendInput による自動化 — Editor を前面にして Game ビューの分割線へ押下 → 移動 → 離すを送る専用の道具が無く、手動手順 (チェックリストに記載) で足りると判断した。実機の確認は未了
  - [未実施] 受け入れ条件 3 の「PASS」は字義どおりには満たせない: `modalsynth` / `terminalconpty` が FAIL。ただし**基点 62993424 のビルドで同じ FAIL が出る**ので既存の不具合 (下の検証)
  - [未実施] sub-06 の nit (比較中の「適用中」札が統計表示と近接) — sub-09 は「コード変更をしない」ので触っていない
検証:
  - `tools\replay_verify.bat` (MYE_REPLAY_JOBS=3、Debug / Release を両方ビルドしてから実行) → `[parallel] all 24 jobs passed in 384.5s`、`[PASS] replay consistency (Debug/Release, 17 scenes ...)`。この回は HEAD (2cd2394a) のソースから両構成を再ビルドしたもの (起動前の Debug / Release exe は M109j の StandardPostSelfTest より古かった)
  - `bin\x64\Debug\Editor.exe --selftest-full` → 154 suites 中 152 PASS・2 FAIL (1059.5 s): `modalsynth` ("transient burst increases initial impact energy in [0, 15ms]")、`terminalconpty` (conpty: marker shown and process exited / input reaches shell and echoes / exit code from shell の 3 件)
  - `bin\x64\Release\Editor.exe --selftest` (fast 層) → 134 suites 中 133 PASS・1 FAIL = `modalsynth` (terminalconpty は full 層なので Release の fast では回らない)
  - **基点の切り分け (6)**: 基点 62993424 を別の場所にビルドし (Debug、131 秒)、`MYE_SELFTEST_ONLY=modalsynth,terminalconpty Editor.exe --selftest` → **2 suite とも同じ FAIL** (modalsynth の同じ 1 件、terminalconpty の同じ 3 件、30.1 秒)。= M109 の退行ではなく既存の不具合 (modalsynth は数値の閾値、terminalconpty は Claude Code 配下のコンソール起動による環境依存の疑い。原因の特定はしていない)
  - `tools\check_rules.ps1` → 0 error / 72 warning (既存の規則 7 / 17 の WARN)。文書の編集後にもう一度実行して同じ
  - `Runtime.exe --frames 30 --shot-frame 24 --screenshot` (Release、`--warp --no-audio --font-embedded --width 960 --height 540 --no-fxaa`) → 全ケース rc 0、3〜4 秒で**自分で終了する** (5 の「--frames 付きで正常終了」を確認。`--screenshot` だけで `--frames` なしの終了は再確認していない)
  - 5 (受け入れ 20) Editor と Runtime で同じ見た目 — 保存済みシーン (全体 StdToon + StdOutline を G1、スキンのキャラクター入り) を `Editor.exe --warp --lang ja --width 1600 --height 900 --frames 60 --shot-frame 50 --scene ... --screenshot` (CWD = scratchpad\work9d の imgui.ini でゲームタブ前面) と `Runtime.exe` で撮った。画像:
      * C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\sub09\ed_try_d.png — Editor の Game ビュー。床・壁・箱・キャラクターがトゥーン調 (影は階調)、玉と箱に黄色の輪郭線 (G1)、キャラクター (スキン) も平塗り調。→ 想定どおり
      * C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\sub09\m01_toon_all_plus_outline_g1_forward.png — Runtime (Forward)。Editor と同じトゥーン調 + 玉と箱の黄色の輪郭線。玉の位置とスコア (0 と 2) だけシミュレーション状態の違いで異なる。→ Editor と同じ見た目
      * C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\sub09\_cmp_editor_runtime.png — 上 2 枚を並べた合成。左右で同じ見た目 (目視)
  - 5d (Deferred の撮り直し) (1) 基準 — 2 枚とも `...\scratchpad\sub09\` の下:
      * b00_baseline_forward.png (sha256 先頭 f1ec4c3f5749) — 上書きなしの Forward。暗い青灰の床と壁、水色の箱、橙の玉、白 + 緑のキャラクター
      * b01_baseline_deferred.png (sha256 先頭 917ad6bb8709、ログに `[render] path switched to Deferred`) — 上書きなしの Deferred。**b00 と違う** (259,182 画素が異なる、平均差 0.28 / 255。見た目はほぼ同じで、壁際・影が僅かに違う)。→ スクショ経路は Deferred を選べている
    (2) 全体上書き (StdToon / StdRim / StdWobble / StdHologram) の Forward と Deferred — 4 本とも **ハッシュは Forward と同一** (c01 98119e0f5535 / c02 c0be0c86e092 / c06 4aac179ebc1c / c09 7a3784b6bd5e。全体上書き + 全メッシュが対象なので上のとおり想定どおり)。目視は合成 `_grid_full.png` (Forward の 4 枚):
      * c01_toon_forward.png / c01_toon_deferred.png — 全体 StdToon。床・壁・キャラクターが階調のトゥーン調、暗いシーンのまま。2 枚は同一
      * c02_rim_forward.png / c02_rim_deferred.png — 全体 StdRim。壁と床の縁が青く光る。2 枚は同一
      * c06_wobble_forward.png / c06_wobble_deferred.png — 全体 StdWobble (boundsPadding 0.1)。玉が揺れて歪む。欠けなし。2 枚は同一
      * c09_hologram_forward.png / c09_hologram_deferred.png — 全体 StdHologram (半透明)。箱・壁・キャラクターが水色の透け + 走査線。2 枚は同一
    (2') 上書きを一部の物 (G1 = 玉と箱) にして SSAO を強く (CameraPostFx ssaoIntensity 3 / radius 1.5) した Forward / Deferred — **ハッシュが違う**。見比べ用の合成 (左 Forward / 中 Deferred / 右 差分 ×6) は `_cmp_a01_toon.png` `_cmp_a02_rim.png` `_cmp_a06_wobble.png` `_cmp_a09_hologram.png` `_cmp_a10_outline.png`、まとめて `_cmp_all.png` / `_cmp_base_rim.png`:
      * a01_toon_forward.png (ae8a2860f01b) / a01_toon_deferred.png (38cdc2666ff2) — 上書きした玉・箱は 2 枚で同じ見た目 (上書きの内側で差が 30 を超える画素 0、全体で壁の際・キャラクターの影が違う)。差分画像は壁の斜面とキャラクターの足元だけが明るい = SSAO
      * a02_rim_forward.png (c26dff98ad36) / a02_rim_deferred.png (b45e26e7b0bb) — 同上 (内側 0、外側 129 画素 > 30)
      * a06_wobble_forward.png (4346391134ab) / a06_wobble_deferred.png (832e4fa779c8) — 揺れた玉は同じ形。上書きの内側にも小差 (平均 0.7 / 255、最大 101 が 64 画素 = 揺れた輪郭の縁 + 周囲の影・ブルームの違い)
      * a09_hologram_forward.png (3fc68102e2ed) / a09_hologram_deferred.png (74cca4f93b82) — 玉と箱が半透明の水色。同じ見た目 (内側の小差の平均 0.8 / 255。透明パスの後ろの GBuffer 画素の違い)
    (3) 深度を読む StdOutline (G1) を Deferred で:
      * a10_outline_forward.png (2de0633169bb) / a10_outline_deferred.png (6f9b424709cc) — 玉と箱に黄色い輪郭線 (太さ 2)。Forward と同じ位置・同じ太さ。差分は壁の斜面の SSAO だけ (輪郭の内側 128 画素の小差、差が 30 を超える画素 0)
      * o01_outline_g1_forward.png (2de0633169bb) / o01_outline_g1_deferred.png (ece418bd50fc) — SSAO 既定の同じ構成 (見た目は上と同じ)
      * m01_toon_all_plus_outline_g1_forward.png / m01_toon_all_plus_outline_g1_deferred.png (どちらも 06898821b8fb) — 全体 Toon + Outline G1。2 枚は同一 (全体上書きのため)
  - 5b (ホットリロード / デバイス復旧後のスキンのサーフェス) — **成立**。Forward / Deferred とも (...\scratchpad\sub09\):
      * hot3_forward.png.00020.png / .00040.png / hot3_deferred.png.00020.png / .00040.png (合成 `_grid_hot.png`) — キャラクターだけが純色。frame 20 は緑 (Forward 2,638 画素 / Deferred 2,700 画素)、シェーダーを赤へ書き換えた後の frame 40 は赤 (2,621 / 2,564 画素)。歩くポーズが変わっている = スキンの動きに追従。ログに `[reload] surface shader recompiling` → `swapped` → `surface skin entries compiled` (スキン版が新しいシェーダーで作り直された)
      * lost3_forward_nolost.png / lost3_forward_lost.png / lost3_deferred_nolost.png / lost3_deferred_lost.png — `--simulate-device-lost 10` (`[device] recovery started (frame 11)`) の有無で緑の画素数が同じ (2,638 / 2,638)。= 復旧後もスキンのサーフェスが描き直される
  - 5c (RT ON + 全体上書き) — **成立 (WARP での範囲)**。`--deferred --rt-gi --rt-shadow --rt-refl --rt-freeze-seed --rt-scene-tags 0 --rt-receiver-tags 0` (`[rt] mode 0: 7 instances / 780 triangles`)、全体 StdToon: 30 フレームと 90 フレームのどちらも rc 0・WARN は 2 行だけ (どちらも既存: `[managed] ABI version mismatch ... MyeScripting.dll was built for v36`、`[provenance] ... dirty build`) で、上書きなしの基準 (90 フレーム) と同数 = 毎フレームの WARN なし。実行中に fxstack を 4 回書き換えて派生マテリアルを増減 (Toon 全体 → 空 → Rim (タグ) → Toon + Rim → Wobble): rc 0・WARN 2 行のまま:
      * rt2_static_30.png / rt2_static_90.png — RT ON + 全体 Toon。トゥーン調で破綻なし
      * rt2_dyn.png.00040.png … .00240.png (合成 `_rt_dyn_grid.png` に 4 枚) — 書き換えの前後でも玉・箱・床・壁が描かれ続ける (途中でゲームのロジックによりタイトルへ戻るのは基準 z_base_f200.png と同じ挙動)。RT の trace は WARP 上で `trace 0.000 ms` だった (BVH は組まれたが、RT の受光が上書きした物に掛かることは求めない = spec §3)
  - ADR-043 / engine_spec / 作者向け docs の番号照合 (grep): `kSimSnapshotVersion = 82`、`MYE_API_VERSION 37u`、`RenderGroupComponent` (Components.h:2732)、`kMaxBones = 128`、`ADR-043` が文書で一致。`git diff` は 6 ファイル (docs 4 + engine_spec + sub-09.md)、コードの差分なし
自己採点 (1-5):
  仕様適合: 4 — 6 項目と 2b / 5b / 5c / 5d を実施・記録。受け入れ 3 は字義どおり PASS でなく (既知 2 FAIL、基点でも同じ FAIL を実測)、SendInput による Play 中クリックの自動化は未実施
  正しさ: 4 — 文書の番号・シグネチャは実コードと照合、Runtime / Editor / Deferred / hot reload / 復旧 / RT は実画像と画素数で確認。Halftone の二分法の費用は未計測のまま (文書に未計測と明記)
  コード品質: 4 — コード変更なし。文書は ADR-042 と同じ作り、engine_spec は既存の英語の節に合わせた。engine_spec は §9 / §13 に M99〜M108 の抜けがあるが触っていない
  テスト: 4 — 全体検証 (replay_verify 24 ジョブ、selftest-full の既知 2 FAIL 以外 PASS、check_rules 0 error) と基点の切り分けを実施。新しい SelfTest は追加していない (コード変更なし)
不安・質問:
  - (planner) 5d の期待「ハッシュが Forward と違う」は全体上書きでは成り立たない (全体上書き + 全メッシュ = GBuffer 画素ゼロで、Deferred の最終画像が Forward と同一になるため)。spec / sub-09 の文言を「全体上書きは一致、一部の物の上書きで違う」に直すか確認したい。Runtime の不具合ではない (Runtime の変更は不要)
  - (planner) 受け入れ 3 の `selftest-full` / Release `--selftest` は既知の FAIL 2 本で字義どおりは PASS にならない。基点 62993424 のビルドで同じ FAIL を実測したので既存の不具合として台帳の申し送りに記録してよいか (modalsynth は数値の閾値の失敗、terminalconpty は ConPTY の入出力 3 件)
  - (planner) Play 中の分割線クリック (sub-06 受け入れ 5) を SendInput で自動化するかは未実施。必要なら専用のサブにするか、reviewer / ユーザーの手動確認 (チェックリスト M109「比較」) でよいか
  - 保存済みシーンの Runtime 確認は手書きの fxstack v2 で行った (ウィンドウの適用・保存の UI を実際に押した絵ではない)。UI を実際に押す確認はチェックリスト (ユーザーの目視) に残している
触ったファイル:
  - docs/adr/ADR-043-look-window.md (新規)
  - docs/look-window-shaders.md (新規)
  - docs/surface-shaders-deferred-limits.md
  - docs/test_checklists.md
  - engine_spec.md
  - plans/m109-look-window/sub-09.md (実装メモ節のみ)
  (plans/m109-look-window/harness.md は司会の差分で触っていない。生成物なし)
申し送り:
  - 台帳へ: selftest-full の `modalsynth` / `terminalconpty` FAIL は**基点 62993424 でも同じ**ので既存の不具合 (sub-01 round 1 からの持ち越しの決着)。原因は未調査 (modalsynth = 音の合成の閾値、terminalconpty = ConPTY の入出力、Claude Code 配下のコンソール起動の疑い)
  - 台帳へ: sub-08 の「Deferred が Forward と同じ見た目」は全体上書きでは正しい挙動 (上の技術解説)。画像の証拠は上の 5d の組 (`...\scratchpad\sub09\`、a01〜a10 と b00 / b01) に差し替えること。撮影スクリプトは `...\scratchpad\sub09_cap.py` と `sub09_case1.py`〜`sub09_case4.py`、5b は `sub09_hot3.py`、5c は `sub09_rt.py`、Editor の撮影は `sub09_mk.py` + `work9d\imgui.ini`
  - 別件 (M109 範囲外): `[managed] ABI version mismatch: engine is v37, MyeScripting.dll was built for v36` が全ての実行で出る (bin 側の `MyeScripting.dll` が古い。`tools\build_managed.bat` で作り直す。ABI は M109 で変えていない)。D3D 警告「Sampler Slot 8/9」は引き続き別件
  - 規則番号: D3D 型の許可リストは check_rules の**規則 16** (spec / sub-09 は 15 と書いていた)
  - sub-06 の nit (札と統計表示の近接) は未対応。直すなら小さな差し戻しサブ
  - 再現: Deferred の撮影は `Runtime.exe --deferred ...` で正しく効く (ログに `[render] path switched to Deferred`)。同一画像になるのは全メッシュを上書きしたときだけ

## フィードバック履歴
- round 1: VERDICT OK。文書 5 本 (ADR-043 新規・engine_spec §6.16 ほか・作者向け docs 新規・surface-shaders-deferred-limits 追記・test_checklists の M109 節) と 5 / 5b / 5c / 5d / 6 の検証を確認。差分は全部了承: 作者向け docs の新規作成、M79 の記述は計画ファイルを触らず docs 側に追記、5d の「全体上書きは Forward と一致」(spec §8 と本ファイル 5d の文言を直した)、規則 16 (spec §4.4 を訂正)、Runtime 確認の fxstack は手書き (窓の書き込みは SelfTest look、UI を押す確認は test_checklists)、Play 中のクリックの自動化は見送り (手動確認)、selftest-full の既知 2 本は基点でも同じ FAIL = 既存の不具合。件名 "M109k: ルック窓の文書 (ADR-043・engine_spec・作者向け docs・手動確認) と全体検証"

