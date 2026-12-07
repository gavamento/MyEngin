# sub-09: 文書と仕上げ (ADR-043・engine_spec・Runtime 確認)

- 依存: sub-06, sub-07, sub-08, sub-10
- 状態: 未着手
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
5d. (sub-08 の申し送り、司会が発見) Deferred の実画面を撮り直す。sub-08 の撮影 `std_surf01/f02/f06/f09_*_deferred.png` は Forward の d01/d02/d06/d09 と**バイト一致** (sha256 同一) で、`--deferred` を渡しても flow_game + CesiumMan の構成で Deferred が効いていなかった疑いがある (sub-07 の flow_game 単体では Forward と Deferred の基準は違っていた)。手順: (1) まず基準 (ルック無し) を Forward と Deferred で撮り、2 枚が違うことを確かめる (同じならスクショの経路が Deferred を選べていない = 原因を調べ、Runtime の不具合なら planner へ返す)。(2) StdToon / StdRim / StdWobble / StdHologram を全体上書きで Deferred で撮り、Forward と見比べて「上書きした物の見た目は同じ、SSAO など画面空間の効果だけが違う」ことを目視し、ハッシュが Forward と違うことも記録する。(3) 標準ポストのうち深度を読む StdOutline を Deferred で 1 枚。画像パスと目視の結果を 1 枚 1 行で実装メモへ。sub-08 の round 1・2 の判定で「Deferred が Forward と同じ見た目」とした画像の証拠は無効 (経路の試験は SelfTest standardsurface が Forward / Deferred の両方で持つ)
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

## フィードバック履歴
