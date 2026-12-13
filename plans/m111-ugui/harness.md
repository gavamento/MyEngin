# harness 台帳: m111-ugui

- 依頼原文: A,B+18+19

ハーネスで実装
作業ブランチ切って
- 依頼の対象 (直前の一覧の番号。会話で提示したもの):
  - A. ビューポートで直接いじる
    1. シーンビューに UI を板で表示 + 枠 + クリック選択 (ユーザー決定: Unity 式の板、1 キャンバス px = 1 ワールド単位、左下原点・XY 平面、キャンバスの縦横比は GameView に合わせる (GameView 未描画時は基準解像度)、枠と選択も入れる)
    2. Rect Tool (ドラッグで移動・リサイズ、アンカー/pivot ハンドル。plans/m75-ugui.md の H 節に既存計画)
    3. アンカーの可視化 (アンカー位置の 4 つの三角)
    4. アンカープリセットの Shift / Alt (pivot や位置も一緒に設定)
    5. Set Native Size
    6. ナビゲーションの可視化 (Visualize)
    7. GameView の解像度プリセット (1920x1080 / 21:9 / 縦持ち 等。今は Free/16:9/4:3/1:1)
  - B. 文字とフォント (TextMeshPro 相当)
    8. 要素ごとのフォント指定 (フォントアセット。今はプロジェクト 1 書体。fontmetrics は sim も読む = 書体ごとの表 + ネット fingerprint)
    9. 縁取り・影 (Outline / Shadow)
    10. 太字・文字間・行間
    11. Auto Size
    12. Overflow (切り詰め / 末尾「…」)
    13. リッチテキスト (<color> <b> <size>)
    14. SDF フォント
  - 18. Inspector でのイベント配線 (Button OnClick → 関数指定。今はスクリプトが UIButtonState をポーリング)
  - 19. InputField (plans/m75-ugui.md の F/G 節に既存計画、ABI bump を伴う)
- 開始: 2026-12-13 / 基点コミット: 6b7215966076d86732aadef54022282001c66758 (master、M110)
- ブランチ: m111-ugui
- フェーズ: 完了

## サブ進捗
| サブ | 状態 | 往復 | コミット | メモ |
|---|---|---|---|---|
| sub-01 | OK | 2 | f57a5945 | シーンビューの UI 板 |
| sub-02 | OK | 1 | b1fa3bfe | 板の枠・クリック選択・巡回・F・ImGuizmo 抑止 |
| sub-03 | OK | 1 | b203180b | Rect Tool + RectToTransform |
| sub-04 | OK | 2 | c88ecc2e | アンカー可視化とドラッグ + プリセット Shift/Alt + Native Size |
| sub-05 | OK | 2 | 48af3728 | ナビゲーション可視化 |
| sub-06 | OK | 1 | 6e45c86f | GameView 解像度プリセット |
| sub-07 | OK | 1 | b8362c21 | フォントアセット + UITextStyle + 共通組版 + SDF + テストフォント + fingerprint |
| sub-08 | OK | 1 | b2861af9 | 太字・字間・行間・縁取り・影 |
| sub-09 | OK | 1 | f52fd2ea | Auto Size + Overflow |
| sub-10 | OK | 1 | a980cd27 | リッチテキスト |
| sub-11 | OK | 1 | bc613a01 | InputField 基本 |
| sub-12 | OK | 2 | c826edbe | InputField マウス・選択・クリップボード・複数行 |
| sub-13 | OK | 1 | 04fe39dd | IME |
| sub-14 | OK | 1 | 1a9dc6a3 | イベント配線 + ABI v38 |
| sub-15 | OK | 1 | 32662690 | 文書・全体検証・版 0.95.4 |
| sub-16 | OK | 1 | 172ba706 | review-1 の修正 (既定フォントの InputField、IME 中のプレースホルダ、21:9 の表記) |

## レビュー
| round | 判定 | 深度/機能/視覚/品質 | 未解決 |
|---|---|---|---|
| 1 | FAIL | 3/3/4/4 | major 1 (表なしの既定フォントで InputField のクリック位置がずれる、planner 宛) / minor 2 (IME 未確定とプレースホルダの重なり、2560x1080 の注記) |
| 2 | PASS | 4/4/4/4 | なし (minor・未確認は申し送りへ) |

## ユーザー判断
- シーンビューの UI 表示方式: Unity 式の板 (1px = 1 単位、左下原点、XY 平面)。縦横比は GameView に合わせる。枠とクリック選択も入れる (2026-12-13、司会の事前確認で回答済み)
- planner の裁定で仮決定 (Notion の保留質問 Q1〜Q7、回答待ち: https://app.notion.com/p/43402024a4d48138b580ecbb52fbe2c4): Q1 テストフォント = OFL 1 本を assets/ui/fonts/ / Q2 IME は sub-13 で入れる / Q3 UI 選択中は道具に依らず Rect Tool (T キーなし) / Q4 既存の文字は旧経路のまま / Q5 プリセットは矩形保持 + Shift/Alt / Q6 イベントは最大 4 件・固定整数引数・OnMessage 経由 / Q7 固定解像度は縮小のみ
- 質問の運用: 推奨で進めて Notion に後回し (2026-12-13)。planner は AskUserQuestion を使わず推奨で裁定し、`[ユーザーに聞ける]` で返す。司会が Notion 活動記録に質問表 (ID / 聞きたいこと / 推奨 / 別案【A】【B】【C】と影響 / 回答) を書く

## 申し送り (セッション跨ぎ)
- 司会の事前調査: シーンビュー (src/Editor/Windows/Scene/SceneViewWindow.cpp OnRenderViews) は UIRenderer を一切呼ばない。UI を描くのは EngineLoop.cpp の Runtime 経路と GameViewWindow.cpp:89 の 2 か所だけ。詳細は design-draft.md
- planner (2026-12-13、PLAN): spec.md と sub-01〜15 を作成。着手時の番号は ABI v37 = 209 / 末尾 TypeId 102 / SimSnapshot v82 / .rep v9 / net v6 / ADR-043 / check_rules 規則 22 (実ファイルで確認)。
  事前調査で判明: GameView → キャンバス換算は解決済み (RebaseSurfaceToArea)、UI のブレンドの α は既に One/InvSrcAlpha (板の合成に変更不要)、イベント配線は既存の SendScriptMessage に載せられる (ABI は v38 で 3 スロット + MyeScriptDesc のメッセージ名表だけ)、エンジンリポジトリには TTF が無く golden は全部 --font-embedded (テストフォントを assets/ui/fonts/ に置く)。
  A (sub-01〜06) と B〜19 (sub-07〜14) は独立だが同じファイルを触るので番号順に直列で。ABI を上げるのは sub-14 だけ。
- planner (2026-12-13、sub-12 r1): 実操作のプローブで、ユーザーのクリップボードを書き換えないこと (sub-12 r1 で Set-Clipboard の上書きがあった)。
  - 書き換えが要るときは、先に中身を退避し (`Get-Clipboard -Raw`)、終わったら戻す。
  - 中身が文字以外 (画像・ファイル) なら、戻せないので書き換えない。selftest で代える。
  - 書き換えて戻したことを、SELF_EVAL の検証欄に書く。coder と reviewer への指示に入れる。
- planner (2026-12-13、sub-16 r1): 実ウィンドウへ画面座標でマウスを送るプローブでは、送る前に次を確かめること。
  - 対象の窓を前面 (必要なら topmost) にする。
  - `WindowFromPoint` の最上位窓が、自分の起動した窓であること。
  - sub-16 r1 では、副モニタの最前面にあった別アプリの窓へ、クリックとドラッグが数回届いた (内容の変更は未確認)。
- 司会 (2026-12-13、完了): review round 2 PASS (4/4/4/4)。reviewer が完走できなかった net_verify と replay_verify は、司会が 172ba706 で回し直して PASS (net 4 ケース + desync 検出、replay 全 24 ジョブ 435 s)。
  - 残り (別件・既知の制限): R9 (エディタで ImGui の欄に打っている間もゲームへキーが届く → PR #10 のレビューで M111q として解消)、R10 (font 0 に戻した InputField はずれが残る)、R11 (--ui-demo が未実在のフォントのパスを AssetDatabase に登録し、FirstGuidOfType が拾い得る)、ゲームが IME を要求する API が無い、文節ごとの強調が無い。
  - 未確認 (手動チェック = docs/test_checklists.md「M111」): 高 DPI での候補窓、ゲームパッド、複数行の「Enter で確定」と変換中の折り返し、板 RT のヒステリシス、ワールド追従 UI のクリック、IsPending の表示、回転した要素の影、ja 画面での UIEvents、CI の WARP での ui_text (MYE_SHOT_SKIP_UI_TEXT は説明のみ)。
  - 保留質問 Notion Q1〜Q11 は未回答 (推奨案で実装済み)。版 0.95.4 のタグと push はユーザーの指示待ち。master へ入れる前に、他ブランチが先に 0.95.x を入れていないか確認する。
