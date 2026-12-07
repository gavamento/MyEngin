# harness 台帳: m109-look-window

- 依頼原文: ルック窓
- 開始: 2026-12-07 / 基点コミット: 629934243db0a45a986ef00888e92b423cf508d9
- フェーズ: 完了

## 依頼に至る会話で合意した内容 (司会が記録。planner は前提として扱い、疑ってよい)

- 元の案: 「シェーダー一覧からいろいろつけ外ししたり試したりできる機能」
- 用途: **見た目を試すため** (描画の内部を調べる用途ではない)。GBuffer 等の内部パスの登録表・GPU 計測は対象外
- 一覧に並べる範囲: **自作 (`*.surface.hlsl` / `*.post.hlsl`) + 組み込みポスト効果 (CameraPostFxComponent の Bloom / DoF / LUT / SSAO 等)**。組み込みは並び順固定で ON/OFF とパラメータだけ
- 初版の範囲: 一覧・付け外し・一時上書き・適用/戻す・**左右比較まで**。試した組み合わせの名前付き保存は後回し
- 追加依頼: 「ある程度一般的なシェーダーも追加しておいてそれも自由につけたり数値変えたりできるように」
  - 司会が出した標準シェーダー集の案 (ユーザーは増減の指示なし):
    - 表面: トゥーン (ToonFlat 拡張)、リム発光、ディゾルブ、UV スクロール、発光の脈動、頂点の揺れ、トライプラナー、マットキャップ、ホログラム (半透明の対応は要確認)
    - ポスト: ピクセル化、ポスタライズ、ディザ (Bayer)、グレー/セピア、輪郭線 (深度のみ)、シャープ、ハーフトーン、油絵風 (Kuwahara)、レンズ歪み、放射ブラー、色相シフト/反転、フィルムグレイン (時間が必要)
  - 同梱・読み取り専用、「複製して自作にする」を用意。数値は Properties DSL のスライダー
  - ポストに時間が無い (`ProjectPostCommon.hlsli` の `MyEnginePostFrame`) → 固定 Tick 由来の時間を足す案
- 追加依頼: 「全体にかける、単体のオブジェクトにかけるを選べるように」
  - 範囲の選択肢: 全体 / タグ (既存 `TagComponent`) / 選んだ物
  - ポストの物単位: **描画専用グループ (1〜8) をユーザーが選択**。UE の Custom Depth/Stencil 相当のマスクパス → エフェクト前後をマスクで合成 (既存の post シェーダーを書き換えずに済む案)。マスクを広げる px、半透明は初版対象外
  - 表面の全体/タグ: シーン設定の「上書きマテリアル」案。`_BaseColor` / `_MainTex` を同名なら元マテリアルから引き継ぐ
  - **保存の流れ (ユーザー回答)**: 「適用を押した後に保存を押すと保存される」 = 適用はメモリ上の編集 (Undo 可・未保存印)、保存は通常のシーン保存で書く。司会の解釈: 全体/タグの表面上書きはシーン設定として保存、`.mat.json` / `.fxstack.json` も保存時にまとめて書く (この解釈はユーザーに未確認の部分あり)
- 既存の部品 (司会が確認): `AssetPreviewCache` (M53 マテリアルプレビュー)、`ProjectShaderProperties.h` (Properties DSL)、`ScenePreviewSession` の SideBySide/Overlay (M104)、`FxStackAsset.h` (enabled/priority)、`InspectorWindow::DrawFxStackInspector` / `DrawMaterialInspector`、`PickingPass` (R32_UINT の ID 描画、エディタ専用)、ShaderCache/ReloadHub のホットリロード

## サブ進捗
| サブ | 状態 | 往復 | コミット | メモ |
|---|---|---|---|---|
| sub-01 fxstack v2 と表面の上書き描画 (全体・タグ) | OK | 1 | 8be62544 (M109a) | should 2 件は sub-05 9b / sub-09 5 へ移管 |
| sub-10 スキンメッシュのサーフェス | OK | 1 | 968e2c0a (M109b) | ホットリロード/復旧後の作り直し確認は sub-09 5b へ |
| sub-02 描画グループと表面上書きのグループ範囲 | OK | 1 | 987a307b (M109c) | SimSnapshot は v82 据え置き。Inspector 実操作は sub-05 6b へ |
| sub-04 LookOverride・FxStackLibrary・Scene ビュー注入 | OK | 1 | 2c1a0914 (M109d) | RT 併用確認は sub-09 5c、ポストのサムネ経路は sub-07 4 |
| sub-03 ポストの物単位 (グループマスク + 合成) | OK | 2 | 65d08a32 (M109e) | round 1 REWORK (must 2) → round 2 OK |
| sub-05 ルック窓 | OK | 3 | 0c8713eb (M109f) | r1 must 3 (文字列・スライダー・画面確認) → r2 must 1 (GUID 衝突) → r3 OK |
| sub-06 Game ビューの左右比較 + Scene ビューのルック表示 | OK | 1 | 2862870d (M109g) | 受け入れ 5 (Play 中の実機クリック) は sub-09 test_checklists と reviewer へ。nit: 比較中の「適用中」札が統計表示と近接 |
| sub-07 ポスト共通 CB + 標準ポスト 12 本 | OK | 4 | f3b2edb5 (M109h), 2cd2394a (M109j) | r1 must 3 → r2 OK。ユーザー判断で Halftone 黒版の追加修正: r3 must 1 (網点の面積 1.57 倍) → r4 OK。nit: 二分法の費用は sub-09 の engine_spec 制限欄へ |
| sub-08 標準表面シェーダー 9 本 | OK | 2 | ee98df4c (M109i) | r1 must 3 (Toon の持ち上げ・Matcap・閉じるボタン) → r2 OK。replay_verify は sub-09 の全体検証で |
| sub-09 文書と仕上げ | OK | 1 | f6c436c6 (M109k) | nit 3 (Play 中の分割線クリックは手動確認 / sub-06 の札の近接は reviewer / Runtime 確認は手書き fxstack で代用) |
| sub-11 review-1 の修正 (#1〜#5) | OK | 1 | cb4745b7 (M109l) | nit 5 (タップ等で帯の 1 フレーム漏れうる / 背面で開いた直後 2 フレーム古い数 / Look_TargetsAll の空白 / ClearOwner は private でよい / 帯・「—」・モーダルの見た目は reviewer r2 で撮る) |

着手順は上の表の順 (1 本ずつ)。コミット件名の英字 (M109a, b, ...) はコミットした順に司会が振る。

## レビュー
| round | 判定 | 深度/機能/視覚/品質 | 未解決 |
|---|---|---|---|
| 1 | FAIL | 3/3/4/4 | major 2 (coder: Play 中の分割線ドラッグがゲームへ渡る = sub-06 受け入れ 5 / カメラ切替・消失で試しを黙って捨てる) + minor 3 (coder: 対象数が非表示時 0 / メニューで閉じると確認なし、planner: 一覧の区分の順と形) |
| 2 | PASS | 4/4/3/4 | minor 3 (coder: 分割線の 1 フレーム目の遮断に 2 フレーム前のホバーが要る / 帯のホバー中にゲームのマウス座標がエディタ全体基準になる / カメラ消失時の帯の文言が「変わりました」のまま)。3 画面 (切り離しの帯・「—」・メニューから閉じる確認) はファイアウォール許可ダイアログが前景を持ち未撮影 |

## ユーザー判断
- 質問の運用: その場で聞く (2026-12-07 起動時に確認)。planner に AskUserQuestion が無ければ `[ユーザーに聞ける]` で返させ、司会がすぐ聞く
- 2026-12-07 spec §7 の `[ユーザーに聞ける]` への回答 (司会が AskUserQuestion で確認):
  - #1 比較の出し方: **Game ビューを分割** (裁定どおり)
  - #2 「選んだ物」: **描画グループ経由** (裁定どおり)
  - #3 保存先: **カメラの fxstack を v2 に拡張** (裁定どおり)
  - #4 スキンメッシュへの表面上書き: **M109 に含める** (裁定と違う。別案 A)
  - #5 Scene ビュー: **「ルックを表示」の切替を置く** (裁定と違う。別案 B = 表面もポストも出す)
  - ポストの時計を描画通番 (viewFrameIndex/60) にする変更: 了承
  - #0 確定: 上記を反映したうえで確定してよい
- 2026-12-08 spec §7 の [ユーザーに聞ける] (StdHalftone の既定の調子) への回答: **黒版を足す** (planner 裁定 A と違う。別案 B = 色インクの点に暗さ比例の黒点を別角度の格子で重ねる)。sub-08 完了後に sub-07 の追加修正として回す
- 2026-12-08 review-1 応答の [ユーザーに聞ける] への回答: 一覧の区分 = **実装どおり** (組み込み 折りたたみ → 表面 → ポスト 区切り見出し。裁定どおり、文書だけ直す) / カメラ切替時の変更ありの試し = **適用は無効** (裁定どおり) / AGENTS.md 4.1 の規則 15 → **16 に直す** (M109 とは別コミットで実施)

## 申し送り (セッション跨ぎ)
- (planner 2026-12-07) spec.md / sub-01〜09 を planner 裁定で書き切り。§7 の `[ユーザーに聞ける]` 5 件 (比較の出し方 / 「選んだ物」= グループ / 保存先 = fxstack v2 / スキン対象外 / Scene ビューに出さない) の確認待ち。裁定と違う答えなら planner を再度呼んで spec と sub を直す (影響は spec §7 の各別案に書いた)
- (planner 2026-12-07 ユーザー回答の反映) spec を「確定」に。#4 スキン → sub-10 新設 (依存 sub-01、sub-09 が依存)、#5 Scene ビュー「ルックを表示」(既定 OFF) → sub-04 (方針変更・CameraFxState の規則)・sub-06 (切替 UI)。件名の英字はコミット順に司会が振り直す
- (planner) 台帳の合意から変えた点: ポストの時計は tick ではなく描画通番 (viewFrameIndex/60、サーフェスと同じ)。「選んだ物」は描画グループ経由。番号: TypeId 102 / SimSnapshot v83 / ADR-043 / ABI 変更なし / check_rules 新規則なし
- (司会 sub-01) selftest-full の modalsynth (transient burst 1 件) / terminalconpty (ConPTY 入出力 3 件) は FAIL。経路外。sub-09 で基点 62993424 と切り分け
- (ユーザー依頼 2026-12-07) sub-05 完了後、各シェーダーを適用した見た目のスクショを Google Drive に入れる (司会が撮影・アップロード)。sub-05 時点では既存の自作シェーダー + 組み込みポストのみ。標準シェーダー (sub-07/08) は完了後に同じフォルダへ追加する
- (別件、M109 範囲外) 既存の D3D 警告「Pixel Shader unit expects a Sampler to be set at Slot 8/9」: flow_game、Runtime.exe --warp --frames 8 で 128 件 (ルック有無で同数)。呼び出し元 ForwardPath.cpp:733 / DeferredPath.cpp:1035,1080 のインスタンス run がサンプラーを束ねていない
- (司会 2026-12-07) Drive 1 回目を上げた: フォルダ「M109 ルック窓」 https://drive.google.com/drive/folders/1-S1LjfsZq4ZVhH5h1bR_PDM8BwjfXIpb 。見た目 19 枚 (基準 Forward/Deferred、自作表面 4・自作ポスト 2、組み込み 12) + 窓・Inspector 7 枚。撮り方 = Runtime.exe (Release, --warp 960x540 --frames 30 --shot-frame 24 --no-fxaa、SSAO/SSR/TAA は --deferred) で flow_game の複製にカメラの CameraPostFx / fxstack を足した一時シーン (assets/scenes/_lookprobe.*、撮影後に削除済み)。flow_game では差が出ない ブルーム OFF・ゴッドレイ・LUT (同梱は lut_neutral のみ)・モーションブラー (カメラ静止) は上げていない。2 回目 = sub-07/08 の標準 21 本を同じフォルダへ
- (司会 2026-12-08) Drive 2 回目: 標準ポスト 28 枚 (既定 12 = 401〜412、値つき 13 = 501〜512、窓 3 = 60〜62) を同じフォルダへ。表面 9 本は sub-08 後。Halftone を黒版つきに直したら 407 を撮り直して追加する
- (司会 2026-12-08、sub-08 コミット後に発見) sub-08 の Deferred 撮影 f01/f02/f06/f09 (std_surf\*_deferred.png) は Forward の d01/d02/d06/d09 と**バイト一致**。撮影スクリプト sub08_cap.py は --deferred を渡しているのに絵が同じ = Deferred で描かれていない疑い (flow_game + CesiumMan の構成で Deferred が効かない? 要調査)。SelfTest standardsurface は Forward/Deferred の両方を描くので経路は試験済みだが、「Deferred が Forward と同じ見た目」の画像証拠は無効。sub-09 の全体検証か reviewer で Deferred の実画面を撮り直すこと
- (司会 2026-12-08) Drive 3 回目: 標準表面 20 枚 (基準 700、既定 9 = 701〜709、値つき 7 = 8v01〜8v08・8g01、窓 3 = 90〜92) を同じフォルダへ。Deferred の f01/f02/f06/f09 は Forward と同一のため上げていない。Halftone 黒版の 407 差し替えは追加修正のコミット後
- (司会 2026-12-08) sub-07 の往復: 本体は r1 REWORK → r2 OK。ユーザー判断 (黒版) の追加修正は r3 REWORK (網点の半径 sqrt(c)*0.7071 で面積が約 1.57 倍) → r4。上限 3 回は追加修正の差し戻しから数える (追加修正としては 1 回目)
- (司会 2026-12-08) Drive 4 回目: Halftone 黒版 (M109j) の撮り直し 3 枚 = 407b (既定)・507b (Mono1)・62b (ライブラリのカード) を追加。旧 407 / 507 / 62 は消さずに残した (黒版前の比較用)。行サムネイル 60/61 は round 3 以前のまま
- (sub-09 で決着) selftest-full の modalsynth / terminalconpty FAIL は基点 62993424 を別ビルドしても同じ = M109 外の既存の不具合 (原因未調査)
- (sub-09 で決着) sub-08 の Deferred 画像が Forward と一致したのは、全メッシュを全体上書きすると GBuffer に画素が残らないための正しい挙動。撮影経路の不具合ではない。証拠は scratchpad\sub09\ の b00/b01 と a01〜a10
- (別件、M109 範囲外) `[managed] ABI version mismatch: engine is v37, MyeScripting.dll was built for v36` が全実行で出る。bin の dll が古いだけ (tools\build_managed.bat で作り直せる)
- (別件、ユーザー確認待ち) AGENTS.md 4.1 は「check_rules 規則15の許可リスト」と書くが、生 D3D 型の許可リストは実際は規則 16 (check_rules.ps1:1365、規則 15 は MCP サーバ)。spec は planner が訂正済み
- (planner 2026-12-08 review-1 応答) 指摘 5 件をすべて認めた。#1〜#4 (coder 宛) と #5 の docs 追従を sub-11 (新規、1 本・1 コミット、件名候補 M109l) にまとめた。spec §4.1 に「対象カメラが変わった・消えた」の規則を足し、表面の対象数の不明表示と、メニューから閉じる確認を追記した。受け入れ条件 27・28 を追加した。一覧の区分は実装 (組み込み 折りたたみ → 表面 → ポスト) に合わせて spec を訂正した ([ユーザーに聞ける])。sub-06 の nit は reviewer の判定どおり扱わない
- (review-2 PASS の minor、未対応) #1 GameViewWindow.cpp:258 で GameMouseAreaFor に渡すホバーが 1 フレーム古い (今のフレームの dividerHovered_ を渡せば P-1 のホバーで足りる。同フレームのホバー + 押下は塞げない限界をコメントに) / #2 帯にホバー中は範囲 0 で Input::RebaseSurfaceToArea が何もせず、ゲームのマウス座標がエディタ全体のクライアント座標になる (マスク用とリベース用を分けるか位置を保持、または許容として文書化) / #3 カメラ消失時の帯は spec §4.1 の「«元のカメラ名» が見つかりません」を出す (今は Look_Detached 1 本)
- (未確認の画面) 切り離しの帯 / Game タブ背面時の対象数「—」/ メニューから閉じたときの確認モーダル。review-2 の撮影時、デスクトップに Windows セキュリティのファイアウォール許可ダイアログ (server.exe) が前景を持っていて Editor に入力が届かなかった。撮り直しの道具は scratchpad\rv2\ui2.ps1 と mkscene.py。test_checklists の M109 節の手動項目に残る
- (sub-11 の nit) Look_TargetsAll の行の空白 / LookSession::ClearOwner は private でよい / ペンのタップ等で帯の 1 フレーム漏れ / 背面で詳細を開いた直後 2 フレームは古い数
- (司会 2026-12-08) M109 完了で版 0.92.4 → 0.93.4 (AGENTS 版規則: マイルストーン完了で xxx +1)。タグ v0.93.4 と push はユーザーの指示待ち
