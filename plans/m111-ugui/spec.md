# M111 uGUI の続き — シーンビューで UI を直接いじる / 文字とフォント / イベント配線 / InputField — 仕様書

- slug: m111-ugui
- 状態: 確定 (2026-12-13、planner 裁定。質問の運用は「推奨で進めて Notion に後回し」= 未決事項の `[ユーザーに聞ける]` は司会が Notion に転記し、回答で差し戻しうる)
- 依頼原文: (一字も変えずに)

```
A,B+18+19

ハーネスで実装
作業ブランチ切って
```

- 番号の意味 (司会が台帳 `plans/m111-ugui/harness.md` の「依頼の対象」に展開したもの):
  A = 1 シーンビューに UI を板で表示 + 枠 + クリック選択 / 2 Rect Tool / 3 アンカーの可視化 / 4 アンカープリセットの Shift・Alt /
  5 Set Native Size / 6 ナビゲーションの可視化 / 7 GameView の解像度プリセット、
  B = 8 要素ごとのフォント指定 / 9 縁取り・影 / 10 太字・文字間・行間 / 11 Auto Size / 12 Overflow / 13 リッチテキスト / 14 SDF フォント、
  18 = Inspector でのイベント配線 (OnClick)、19 = InputField。
- 基点: master `6b721596` (M110、版 0.94.4)。ブランチ `m111-ugui`。
- 着手時の番号 (2026-12-13 に実ファイルで確認): `MYE_API_VERSION` 37 = 209 スロット (`src/Shared/EngineAPI.h:68`、`tools/check_rules.ps1:993`)、
  末尾 TypeId 102 (`RenderGroup`、`src/Engine/Core/Ecs/Components.cpp:2172` が最後の登録)、`kSimSnapshotVersion` 82、
  `kReplayFileVersion` 9、`kNetProtoVersion` 6、ADR は 043 まで、check_rules の規則は 22 まで。
  **番号は各サブの着手時に末尾から取り直す** (この文書の「103」などは目安)。

## 1. 目的 (なぜ作るか)

ゲーム内 UI (M70〜M75 で uGUI 相当の土台はできた) を、**作る人が Unity と同じ感覚で組めるようにする**。今は:

- シーンビューに UI が一切出ない (`SceneViewWindow::OnRenderViews` は UIRenderer を呼ばない)。配置は Inspector の数値か GameView の枠を見て勘で直すしかない。
- 文字はプロジェクトで 1 書体・ビットマップ (32 px で焼いて拡大) だけで、大きな見出しはぼやけ、縁取りも影もない。タイトル画面や HUD の「普通のゲームの文字」が作れない。
- ボタンの反応はスクリプトが毎 tick `UIButtonState` をポーリングして自分で分岐する。どのボタンが何をするかがシーンから読めない。
- 名前入力・チャット・設定値の数値入力などに使う InputField が無い (M75h として計画されたまま未着手)。

達成したい状態:
1. シーンビューで UI がゲームと同じ見た目で見え、クリックで選び、ドラッグで動かし・伸ばし・回し、アンカーとナビゲーションが目で分かる。
2. 要素ごとに書体を選べ、SDF で拡大してもくっきりし、縁取り・影・太字・字間・行間・自動サイズ・はみ出し処理・リッチテキストが使える。
   **しかもレイアウト (sim) と描画が同じ組版で一致する**。
3. ボタン等のイベントを Inspector で「どのオブジェクトのどのハンドラへ」と配線でき、決定論の tick 内で呼ばれる。
4. InputField で文字を入力・編集でき、入力はリプレイで再現する。

これを、**既存のシーン・golden・リプレイを 1 ビットも動かさずに** (使った要素だけが新しい経路を通る) 入れる。

## 2. 疑った点と結論

| # | 疑い | 根拠 (コード / 事実) | ユーザーの判断 | 結論 |
|---|---|---|---|---|
| D1 | 板の表示方式 | 司会の事前確認 | Unity 式の板、1 キャンバス単位 = 1 ワールド単位、板の左下が原点、XY 平面、縦横比は GameView、枠とクリック選択も (2026-12-13) | 決定済み。蒸し返さない |
| D2 | 板を「UI を 3D に直接射影して描く」か「別 RT に描いて四角形で合成」か | UIRenderer のクリップは画面 px のシザー (`UIRenderer.cpp:382-395`)。直接射影ではシザーが壊れる | — | **別 RT に描いて世界の四角形として合成** (design-draft の推奨どおり)。却下: 直接射影 (クリップ・9-slice・回転のシザー AABB が全部作り直しになる) |
| D3 | 別 RT の半透明が正しく合成できるか (design-draft の要確認) | UIRenderer のブレンドは RGB = SrcAlpha/InvSrcAlpha、**α = One/InvSrcAlpha** (`UIRenderer.cpp:80-88`)。(0,0,0,0) に描くと RGB は事前乗算色、α は被覆率になる | — | **UIRenderer のブレンドは変えない**。合成は事前乗算の over (One / InvSrcAlpha)。GameView・Runtime の経路は 1 バイトも変わらない |
| D4 | シーンビューの RT が HDR (トーンマップ前) なら UI の色が変わる | シーンビューの `rt_` は R8G8B8A8_UNORM + D24S8 (`RenderTexture.h:20-24`)、`EditorLinePass` がその DSV で深度テストしている = 最終 LDR 画像とシーン深度が手元にある | — | 合成は `rt_` (LDR) に、`rt_` の深度で深度テスト・深度書き込みなし。GameView と同じ色になる (受け入れ条件 3 で画素比較) |
| D5 | 1 単位 = 1 キャンバス px だと板が 1920 単位。`kFarZ = 1000` (`SceneViewWindow.cpp:62-67`) で切れる | 16:9 の板全体を FOV 60 度で収めるには距離 ~940、斜めからでは far を超える | — | **板が表示されているときだけ** far を「カメラから板の最遠の角までの距離 × 1.05」と 1000 の大きい方にする。near (0.1) は変えない。板が無い / 非表示のシーンは今と同じ投影 |
| D6 | GameView の矩形 → キャンバス換算が無い (m75-ugui.md H 節の `gameSurface`) | 既に解決済み: `RebaseSurfaceToArea` (`Input.cpp:271-280`) + `CanvasOfInput` (`UILayout.h:101`)。EngineLoop.cpp:2176-2181 | — | H 節の `gameSurface` は**作らない**。板の縦横比のために「GameView が最後に描いた RT の寸法」だけをエディタ側で共有する |
| D7 | エディタのクリック選択に sim の `uiinteract::HitTest` を使ってよいか (design-draft の要確認) | HitTest は UIElement だけを Active / hidden / visible / クリップ / 回転込みで判定し、(sortOrder, order, index) の最大を返す。interactable / raycast の絞り込みは無い (`UIInteraction.cpp:51-118`) | — | **同じ判定を使う** (描画と同じ「一番手前に描かれている UIElement」)。重なりを奥へ巡回するために `HitTestAll` (同じ述語・同じ順序キーで全件) を足す。HitTest 自身は変えない |
| D8 | ピックで 3D 物体と UI のどちらを取るか | PickingPass は MeshRenderer だけを ID で描き 1 画素読む (`PickingPass.cpp:117,166`)。深度は返さない | — | **画面上で手前のもの**を取る (メッシュのピック点の深度と、レイと板 (z=0) の交点の深度を比べる。同じ深度なら UI)。取り方は coder の裁量 |
| D9 | Rect Tool の出し方 | ツールは W/E/R (ImGuizmo) だけ (`SceneViewWindow.cpp:2856-2858`)。UI に ImGuizmo の移動を出しても LocalTransform を動かすだけで意味が無い | — | **UI ノードが主選択なら道具に依らず Rect Tool のハンドルを出し、ImGuizmo は出さない**。T キーは足さない。却下: Unity 同様の T モード (UI では W/E/R に意味が無いので、モードを選ばせる手間だけが増える)。`[ユーザーに聞ける]` Q3 |
| D10 | 既存のアンカープリセット (4x4) は anchorMin/Max だけを書く (`InspectorWindow.cpp:2723-2775`) = 押すと要素が動く・伸びる | Unity の既定 (非 Raw) は矩形を保ったまま位置を逆算する。Shift = pivot も、Alt = 位置も (Unity エディタのプリセット窓の表示文言。**記憶による**、公式マニュアルには記述なし) | — | **修飾なしは矩形を保つ** (既存の挙動を変える = Unity に合わせる)。Shift は pivot をプリセットの点へ (矩形は保つ)、Alt は位置もプリセットへ (固定軸は anchoredPosition = 0、伸縮軸は端の余白 0)。`[ユーザーに聞ける]` Q5 |
| D11 | Set Native Size の意味 | Unity `Image.SetNativeSize` = anchorMax = anchorMin、sizeDelta = スプライトの px 寸法 (**記憶による**)。テクスチャ寸法は `ctx.resources->textures.Get(id)->width/height` で取れる (`GpuResources.h:193-198`、読み込み中は 1x1 の仮 = `IsPending`) | — | kind 0 + texture ありの UIElement に「ネイティブサイズ」ボタン。1 テクスチャ px = 1 キャンバス単位。RectTransform が無ければ足す。読み込み中・テクスチャ無しは無効表示 |
| D12 | ナビゲーションの可視化をどの関数で求めるか | `uiinteract::FindNextFocus(World&, canvasW, canvasH, current, dir)` が sim の正本 (`UIInteraction.cpp:120-244`)。Unity の Visualize は「フォーカスの移り先を矢印で」 ([Unity: Navigation Options](https://docs.unity3d.com/Packages/com.unity.ugui@1.0/manual/script-SelectableNavigation.html)) | — | **sim と同じ `FindNextFocus` を板のキャンバス寸法で呼ぶ** (見えている矢印 = 実際の移り先)。色は黄、矢じり付き |
| D13 | 要素ごとのフォントで sim の計測が書体を引く必要がある | sim のテキスト計測は `uitext::Measure` + 計測表 1 枚 (`g_activeMetrics`、`SimInit.cpp:146`)。Layout Group の preferred が読む (`UILayoutGroup.cpp:562-568`) | — | 計測表は「表ファイル」を増やさず、**フォントアセット (コミットされた .ttf/.ttc) から整数演算で導く** — cook (`UIFontMetricsCook.cpp`) と同じ式 `ceil(advance × 1000 / (asc - desc + gap))` はフォント単位の整数だけなので機種非依存。表ファイルの陳腐化・cook 忘れが起きない。既定フォント (font 未指定) は今の表 (`<stem>.fontmetrics.json`) をそのまま使う |
| D14 | sim の計測と描画の組版がずれる (M75e: 表で測り、描画は実グリフで折る) | 新しい機能 (Auto Size / Overflow / 字間 / リッチテキスト / InputField のキャレット位置) は sim と描画で結果が食い違うと箱と文字・クリック位置がずれる | — | **新経路 (UITextStyle を持つ要素と InputField) は sim と描画が同じ 1 本の組版関数・同じ送り幅を使う**。送り幅の出どころだけ差し替える (フォントアセット = 導出表 / 既定フォント = 既存の表)。既定フォントで表が無い (システムフォント等) ときだけ、描画は実グリフの送り幅・sim は固定メトリクス (今と同じ非対称、WARN 1 行) |
| D15 | 既存の文字を新経路へ移すか | golden 4 枚 (`ui_probe` ×3 / `flow_title`) は tol 0 で守ってきた (m75-ugui.md の不変条件)。外部プロジェクト (三校 / HAL Collector) の見た目も動く | — | **UITextStyle を持たない要素は旧経路のまま 1 ビットも変えない**。新しい書式は UITextStyle を足した要素だけ。Create > UI の Text / Button / Input Field は UITextStyle 付きで作る。`[ユーザーに聞ける]` Q4 |
| D16 | 文字書式を UIElement に足すか、別コンポーネントか | UIElement は NoHash。サイズを変えると SimSnapshot の World 節 (列の生バイト + 要素サイズの照合) が古い blob を拒むので版を上げる慣例。新しい型は「持つ物が無ければ 1 バイトも増えない」(`engine_spec.md:1246`) | — | **新コンポーネント `UITextStyle`** (NoHash + UiAux)。持たない要素は旧経路 = 構造的に互換、SimSnapshot の版も不要。却下: UIElement への追記 (版上げ + 全 UI 要素の Inspector が肥大) |
| D17 | SDF を先に入れて縁取り・太字をその上に作るか | FontAtlas はビットマップ 32 px・RGBA8・オンデマンド焼き (`FontAtlas.cpp:21,240-261`)。SDF のコードはリポジトリに無い | — | **SDF を先に (フォントアセットと同じサブで) 入れ、縁取り・影・太字は SDF のシェーダで**。内蔵 8x8 (`--font-embedded`、TTF 無し) だけはビットマップのまま、縁取り = 8 方向の複写、影 = 1 枚の複写、太字 = 1 単位ずらした重ね描き |
| D18 | エンジンリポジトリに TTF が無く (`assets/fonts/` 無し)、golden は全部 `--font-embedded` (`shot_verify.bat:80`) | SDF とフォント指定を golden で検査できない。`assets/fonts/` に置くと既定フォントが変わり全 golden が動く | — | **OFL のフォントを 1 本 `assets/ui/fonts/` に置く** (既定フォントの探索 `assets/fonts/` の外 = 既存の絵は動かない)。`--font-embedded` は「既定フォントを内蔵 8x8 にする」だけで、明示したフォントアセットは読む (コミット済みのデータ = 決定的)。`[ユーザーに聞ける]` Q1 |
| D19 | イベント配線に新しい呼び出し機構が要るか | **既に `SendScriptMessage` (ABI v33) がある**: (from, nameHash, value) を tick 内の配達点で `onMessage` へ FIFO で届ける (`TickRunner.cpp:483`、`ScriptHost.cpp:174-193`)。C# にも届く (`ManagedHost.cpp:480-497`) | — | **UI イベント = エンジンが積むスクリプトメッセージ**。呼び先の一覧 (Inspector のドロップダウン) のために、スクリプトが受け付けるメッセージ名を宣言する `UI_MESSAGES(T, "OnStart", ...)` を足す (`COMPUTE_KERNELS` と同じ形、`ScriptAPI.h:449-452`)。却下: 関数ポインタ表 (配達・順序・C# を二重に作ることになる) |
| D20 | イベントを tick のどこで出すか | Evaluate (`TickRunner.cpp:406`) → OnTick → `uiwidgets::Update` (simulateScripts のときだけ、`:429-431`) → スクリプト Update (`:468`) → 配達 (`:483`) | — | `uiwidgets::Update` の直後 (同じ門) で積む → 同じ tick のスクリプト Update の直後に届く。積む順 = イベントの発生順 (1 tick に clicked / changed は各 1 要素) × 配線の並び順。編集中 (非 Play) は積まない |
| D21 | InputField の ABI は M75 計画の 12 本が要るか | 計画 (m75-ugui.md G 節) の 12 本は Toggle / Slider 等の読み書きも含む。依頼は InputField とイベント配線だけ | — | **v38 で 3 本だけ**: `GetInputText` / `SetInputText` / `UIEditingInput`。+ `MyeScriptDesc` 末尾にメッセージ名表。1 マイルストーン 1 回の bump。Toggle 等の Get/Set はやらない |
| D22 | InputField 編集中のスペース | `UINavSubmit` は Enter・**Space**・パッド A (`assets/input/actions.json:13`) | — | 編集中は UINavSubmit / UINav* / UINavCancel の通常の意味を止め、InputField の規則で読む (Space は文字、Enter は確定、矢印はキャレット、Escape は取り消し) |
| D23 | InputField の文字をどう表示するか | m75-ugui.md F 節は「textGraphic の UIElement.text へ毎 tick ミラー」。M75g の Dropdown は描画の上書き (`kVisText`) で UIElement.text に書かない (エディタで書き換えると再生しなくても追従する) | — | **描画の上書き** (M75g と同じ)。sim は UIElement (NoHash) に書かない |
| D24 | 日本語の IME | WM_CHAR の確定文字は載る (`Input.cpp:95-111`) が、未確定文字は見えず、候補窓は既定位置。IME が ON のままだとゲームのキー (WASD 等) が IME に食われる。IME 関連のコードは無い | — | **IME サブを入れる** (未確定文字列をキャレット位置に下線付きで表示 = 表示専用で sim に入らない / 候補窓をキャレットへ / 編集中だけ IME を有効、それ以外は無効)。`[ユーザーに聞ける]` Q2 |
| D25 | クリップボード (貼り付け) は外部入力 | sim が読む外部入力は .rep に載らなければ再現しない | — | 貼り付けは Platform 層が Ctrl+V の WM_CHAR (0x16) でクリップボードを読み**文字キューへ積む** (= 打鍵と同じ経路で .rep に載る)。コピーは出力 (sim は読まない)。`InputSnapshot` は変えない (.rep / snapshot / net の版は不要) |
| D26 | GameView の解像度プリセット | `kAspects = {"Free","16:9","4:3","1:1"}` (`GameViewWindow.cpp:140-142`)、RT = 表示寸法、選択は保存されない | — | 比率と固定解像度のプリセット + ユーザー定義の追加・削除、選択は `EditorSettings` に保存。固定解像度は RT をその寸法で作り、パネルに縦横比を保って収める (縮小表示) |
| D27 | シーンビューを検証で撮る手段が無い | CLI に Scene タブを前面にするフラグが無い (Game タブが既定で前面、`EditorApp.cpp:2477-2499`) | — | **常設の CLI `--scene-view-ui`** (Scene タブを前面・2D モード・既定キャンバス全体を収める) を足す。A のサブ 5 本と reviewer が同じ絵を撮れるようにするため (一時プローブを 5 回作り直すより安い) |
| D28 (review-1 #1) | 既定フォントに表が無い構成 (assets\fonts に TTF が無く、システムフォントで描く) では、InputField のクリックがずれる | sim の IndexAtPoint は固定メトリクス (0.8 行/字)、描画は実グリフの送り幅で並べる。Runtime の `--ui-demo` で、クリックした x=330 に対してキャレットが x≈302 に来た (review-1 combo1.png)。表もフォントも無いとき、`UITextMetrics.cpp:331-333` は何も言わずに `{}` を返す。spec 4.1 の「既存の WARN」は、この経路には無かった | [ユーザーに聞ける] Q11 | **案 D** を採る: InputField を作るとき (`--ui-demo` と Create > UI > Input Field)、Text と Placeholder の UITextStyle.font にプロジェクトのフォントアセットを入れる (TMP の Default Font Asset と同じ考え方)。sim と描画が同じ送り幅になり、決定的に一致する。font 0 のまま不一致の構成で InputField が描かれたら、WARN を 1 回出し、Inspector にも注意を出す。却下: A (既定フォントの表を同梱して表なしの構成を無くす) = 旧経路の sim の Measure と、`--font-embedded` で撮る gold0 が変わり、tol 0 の不変条件が壊れる。B (InputField だけ sim の送り幅で描く) = システムフォントの字形を等幅で並べることになり、見た目が崩れる。C (文書と WARN だけ) = エンジン自身のデモで、ずれが残る。 |

参考にした公式情報:
- Unity Rect Tool / アンカー / ピボット: [UI Basic Layout (com.unity.ugui 1.0)](https://docs.unity3d.com/Packages/com.unity.ugui@1.0/manual/UIBasicLayout.html) — 「角から少し離れた所をドラッグで回転」「Shift を押してアンカーをドラッグすると矩形の対応する角も動く」「アンカーは兄弟のアンカーへスナップ」。
- Unity ナビゲーションの Visualize: [Navigation Options](https://docs.unity3d.com/Packages/com.unity.ugui@1.0/manual/script-SelectableNavigation.html)。
- TextMeshPro の Auto Size / Overflow / 余白: [TMP UI Text](https://docs.unity3d.com/Packages/com.unity.textmeshpro@4.0/manual/TMPObjectUIText.html) (Overflow / Ellipsis / Masking / Truncate / Scroll Rect / Page / Linked)。`<size>` は px・フォント単位・% ([Rich Text Size](https://docs.unity3d.com/Packages/com.unity.textmeshpro@4.0/manual/RichTextSize.html))。
- Unity エディタのアンカープリセット窓の「Shift: Also set pivot / Alt: Also set position」、`Image.SetNativeSize` の中身、TMP の太字の送り幅追加 (font asset の Bold Spacing) は**記憶による (未確認)**。

## 3. スコープ

### やる
- A1 シーンビューの UI 板: 別 RT に描いて世界の XY 平面へ合成、キャンバスの外枠、表示トグル (保存)、縦横比は GameView 連動、far の自動延長、`--scene-view-ui`。
- A1 枠とクリック選択: 選択中の UI 要素の枠 (回転込み)、クリック選択 (手前判定・重なりの巡回・Ctrl で追加)、F で UI 要素へフレーム、UI に ImGuizmo を出さない。
- A2 Rect Tool: 中央ドラッグで移動、4 辺 4 隅でリサイズ (Shift = 縦横比を保つ、Alt = pivot を中心に対称)、角の外側で回転 (Ctrl で 15 度刻み)、pivot のドラッグ、Undo 1 操作 1 件、駆動される軸はハンドル無し。
- A3 アンカーの可視化: 4 つの三角、ドラッグで移動 (矩形を保つ / Shift で矩形の角も一緒に)、親の端・中央・兄弟のアンカーへスナップ、ドラッグ中に値を表示。
- A4 アンカープリセット: 修飾なし = 矩形を保つ、Shift = pivot も、Alt = 位置も、窓に修飾キーの説明。
- A5 Set Native Size (UIElement kind 0 + texture)。
- A6 ナビゲーションの可視化 (板の上の矢印、トグル保存、Selectable の Inspector とシーンビューのツールバーの両方から)。
- A7 GameView の解像度プリセット (比率 / 固定解像度 / ユーザー定義、保存)。
- B8 フォントアセット (`.ttf` / `.ttc` を AssetType::Font)、`UITextStyle.font` で要素ごとに指定。
- B14 SDF (フォントごとの SDF アトラス、オンデマンド焼き)。
- B9 縁取り (色・幅) と影 (色・オフセット・ぼかし)。B10 太字・文字間・行間。B11 Auto Size (最小・最大)。B12 Overflow (はみ出し / 切り詰め / 末尾「…」)。
- B13 リッチテキスト `<color>` `<b>` `<size>` (と閉じタグ)。
- 18 イベント配線: `UIEvents` コンポーネント (OnClick / OnValueChanged / OnSubmit / OnEndEdit × 呼び先 × メッセージ名 × 整数引数、最大 4 件)、Inspector の配線 UI、`UI_MESSAGES` 宣言、ABI v38。
- 19 InputField: 編集 (文字・Backspace / Delete / 矢印 / Home / End・キーリピート)、内容の種類 (標準 / 整数 / 小数 / 英数字 / パスワード)、文字数上限、1 行 / 複数行、Enter 確定・Escape 取り消し、プレースホルダ、キャレット・選択の表示、マウスでのキャレット・ドラッグ選択、Shift 選択、Ctrl+A/C/X/V、IME、Create > UI > Input Field、ABI。
- 文書 (ADR-044、engine_spec、作者向け docs、test_checklists)、`--ui-demo` / golden / replay の拡張、版 0.95.4。

### やらない (明示的に外したもの)
- Rect Tool の複数選択の同時編集 (ハンドルは主選択だけ。他の選択は枠だけ)。非 UI 物体への Rect Tool (Unity の 3D への Rect Tool)。
- Raw 編集モード (Unity の R ボタン)、Inspector の数値欄でアンカー / pivot を変えたときの位置の逆算 (数値欄は今どおり生の値)。Pos/W/H ⇄ Left/Right/Top/Bottom の表示切替。
- Rect Tool の兄弟の辺へのスナップ (アンカーのスナップはやる)。
- GameView 以外 (カメラプレビュー窓) への UI 表示。シーンビューでの World Space Canvas (既存のワールド追従 UI は GameView と同じ射影位置で板に載る)。
- TMP の Masking / Page / Linked / Scroll Rect (Overflow)、`<i>` `<u>` `<s>` `<sprite>` `<noparse>` 等のタグ、カーニング、フォールバックフォント (フォントに無い文字は今どおり '?')、マルチページのアトラス、CFF の .otf。
- Outline / Shadow を画像 (panel) に掛けること (uGUI の Shadow 効果コンポーネント相当)。
- 既存の文字 (UITextStyle の無い要素) と TextMesh (3D) を SDF にすること。
- イベントの動的引数 (Unity の Dynamic float 等)、関数ポインタの直接呼び出し、1 コンポーネント 5 件以上の配線、C# のメッセージ名の宣言 (C# は名前の直接入力で受けられる)。
- ABI の Toggle / Slider / Dropdown 等の Get/Set (m75-ugui.md G 節の残り)。C# からの `SetInputText`。
- InputField の単語単位の移動・削除 (Ctrl+←/→/Backspace)、ダブルクリックで単語選択、Undo (Ctrl+Z)、仮想キーボード、リッチテキスト。
- サロゲートペア (絵文字) の入力 (今どおり WM_CHAR で捨てる)。

### 後回し
- 上の「やらない」のうち要望が出たもの。特に Rect Tool の複数選択、カーニング、フォールバックフォント。
- ゲームが IME を要求する API。IME の文節ごとの強調表示 (sub-13 で判明)。

## 4. 仕様

### 4.1 振る舞い

#### A1. シーンビューの UI 板 (sub-01)
- 板 = **既定キャンバス** (Canvas を持たない UI の座標系) の寸法 `canvasW × canvasH` の長方形。ワールドでは `(0,0,0)` 〜 `(canvasW, canvasH, 0)` の XY 平面、**左下が原点**。UI 座標 (左上原点・y 下向き) の点 `(cx, cy)` はワールド `(cx, canvasH - cy, 0)`。
- キャンバス寸法は `uilayout::CanvasSize(gw, gh)` (既定 desc)。`gw × gh` = **GameView が最後に描いた RT の寸法**。GameView が一度も描かれていなければ基準解像度 (`DefaultCanvasDesc` の referenceW/H)。
- 描き方: UI を板用 RT にいつもの `UIRenderer::Render` で描く (GameView と同じ引数 = 同じ World / UIInteractionState / ワールド追従の文脈)。RT の寸法は「`CanvasSize(rtW, rtH)` が板のキャンバス寸法と一致し、長辺 ≤ 8192」の範囲で、板の画面上の大きさが 1 キャンバス単位 > 1.5 画素なら 2 倍、1.3 画素未満なら等倍、その間は前の状態を保つ (ヒステリシス)。2 倍で 8192 を超えるときだけ等倍、等倍でも 8192 を超える極端な縦横比は基準解像度のキャンバスへ倒す。ミップを作り (縮小時のちらつき防止)、シーンビューの `rt_` へ四角形 1 枚で合成する: 事前乗算の over、`rt_` の深度で LESS_EQUAL テスト、深度書き込みなし。
- 合成のパスは `src/Engine/Renderer/Passes/` に新設 (D3D 型の許可リスト規則 16 の内側)。SceneViewWindow は生の D3D 型を持たない。
- シーンのグリッド (z = 0 の XY グリッドを含む) は**板の下**: 板の不透明な部分ではグリッドが見えず、透明な部分では見える (同じ z の線が板の上に乗らないこと)。
- キャンバスの外枠: 板の 4 辺を細い線 (白、α 0.35 程度。深度テストあり) で描く。Canvas を持つ要素の矩形は描かない (全部同じ板に重なるので)。
- 表示トグル: シーンビューのツールバーに「UI」トグル。既定 ON、`EditorSettings` に保存。OFF なら板も枠も選択もしない。World に UI 要素が 1 つも無ければ何も描かない (RT も作らない)。
- far: 板を描くフレームだけ `far = max(kFarZ, (カメラ位置から板の 4 隅の最遠距離) × 1.05)`。2D モード (正射影、z = -50 から +Z) は今の値で板が収まるなら変えない。
- Play 中も描く (GameView と同じ見た目が出る)。
- `--scene-view-ui` (Editor.exe): 起動時に Scene タブを前面、2D モード、既定キャンバス全体が収まるようカメラを置く。`--select` / `--screenshot` と併用できる。

#### A1. 枠・クリック選択 (sub-02)
- 選択中の UI ノード (UIElement または RectTransform を持つ) の枠を板の上に描く: 主選択は橙 2 px、他は橙 1 px (GameView の M51f の枠と同じ色)。回転・スケール付きは 4 隅を変換した四辺形。矩形は GameView と同じ `uilayout::Resolve` + `CanvasOf(...).scale` (既定キャンバス単位)。
- クリック選択: 左クリック (ギズモ・Alt なし、既存の条件 `SceneViewWindow.cpp:3549-3614` と同じ) で、マウスのレイと z = 0 の交点が板の中なら `uiinteract::HitTestAll` (D7) で候補を取る。メッシュのピック結果と手前比較 (D8)。アイコンのヒット (Camera/Light 等、`:3477-3542`) は今どおり最優先。
- 重なりの巡回: 直前のクリックから 4 画素以内を続けて押すと、候補の次 (奥) を選ぶ。末尾の次は先頭。
- Ctrl + クリックは選択の追加・解除 (既存と同じ)。何も無い所 (板の外、板の中でも要素が無い) は今どおりメッシュのピックへ。
- F (フレーム): 主選択が UI ノードなら、その矩形 (板の上の 4 隅) が収まるようにカメラを置く。3D は距離、2D は orthoSize。
- 画面 UI ノード (UIElement か RectTransform を持ち、**かつ** `uilayout::IsUiOnlyEntity` が真) が主選択のとき ImGuizmo (W/E/R) を出さない (D9)。3D 物体に付いたワールド追従の UIElement は物として動かすので ImGuizmo を残す (sub-02 round 1 で訂正)。

#### A2. Rect Tool (sub-03)
- 主選択が UI ノードで、駆動されていない (後述) とき、板の上に次を出す:
  - 4 隅と 4 辺の中点にハンドル (白塗り・青縁の小さな四角。画面上 7〜8 px 角、ズームに依らない)。
  - pivot (青い輪)。
  - 矩形の中のドラッグ = 移動。角の外側 (角から画面上 8〜20 px の範囲) = 回転 (カーソル形状を回転に)。
- 操作はすべて「マウスのレイ → 板の交点 → キャンバス座標 (既定キャンバス単位) → 要素の属するキャンバスの単位 (`CanvasOf().scale` で割る) → 親の基準矩形のローカル」で行い、結果は RectTransform へ書く。
- 逆算の正本: `uilayout::RectToTransform(rect, parentRect, anchorMin, anchorMax, pivot) → (anchoredPosition, sizeDelta)` (純関数)。`RectFromTransform` との往復が全アンカー種別 × pivot で 1e-3 以内 (UISelfTest)。
- リサイズ: 回転していれば要素のローカル軸で。Shift = 縦横比を保つ (角のハンドルのとき)、Alt = pivot を固定点に両側へ。幅・高さは 0 未満にならない (0 で止める)。
- 回転: pivot 中心、`RectTransform.rotation` (度、正 = 時計回り) を書く。Ctrl で 15 度刻み。
- pivot のドラッグ: 矩形を保ったまま pivot と anchoredPosition を逆算 (Unity の pivot モード)。
- 移動: Ctrl で **1 キャンバス単位**刻みに丸める (ワールド用の `snapTranslate` (m 単位、既定 0.5) は使わない。sub-03 round 1 で訂正)。回転の刻みは `snapRotateDeg` (既定 15)。
- Alt + 押下がハンドル (角・辺・回転の帯・pivot) の上なら、3D の Alt オービットより Rect Tool を優先する (Alt を押しながら押せば対称リサイズになる、Unity と同じ手順)。ハンドルの外での Alt + 押下は、今どおりオービット。
- Undo: 押下で `BeginRecord("Rect Tool") + CaptureBefore`、離しで `CaptureAfter + EndRecord` (`SceneViewWindow.cpp:2709-2769` の Gizmo と同型)。Escape でドラッグを取り消し (`CancelRecord` で元に戻す)。
- 駆動される軸 (`uilayout::LayoutDrivenBits`、`UILayoutGroup.h:116-124`: Layout Group / Content Size Fitter / Slider / ScrollRect / Dropdown の一覧): その軸のリサイズのハンドルを出さない。**位置が駆動される要素 (Layout Group の子・Slider / Scrollbar / ScrollRect の配下) はハンドルを一切出さない** (リサイズ・回転・pivot も出さない。固定点が決まらず、レイアウトと取り合うため。回転・pivot は Inspector で変える。sub-03 round 1 で訂正)。Canvas を持つ要素はハンドル無し (常にキャンバス全面)。ハンドルが無いときは枠を点線 (画面 px で固定の周期。小さい要素でも点線と分かること) にし、ホバーでツールチップ「レイアウトが決めています」(Tr)。
- Play 中の編集は Inspector と同じ経路 (Undo を通る)。

#### A3. アンカー (sub-04)
- 主選択の UI ノード (親の基準矩形がある、Canvas でない) のアンカーを、親矩形上の 4 つの三角で描く (Unity と同じ、各三角の頂点がアンカー点を指し、外向きに開く)。anchorMin == anchorMax なら 4 つが 1 点に集まる。
- 三角のドラッグ: 該当するアンカー値 (0..1) を動かし、**矩形を保つ** (RectToTransform)。Shift を押すと矩形の対応する角もアンカーと一緒に動く ([Unity UI Basic Layout](https://docs.unity3d.com/Packages/com.unity.ugui@1.0/manual/UIBasicLayout.html))。三角は 1 点に集まっていても**個別に**掴める: 三角を掴むと、その三角が担う成分 (例: 右下 = anchorMax.x と、y 下向きでは anchorMax.y) だけが動き、アンカーが割れる (Unity と同じ。一致アンカーを伸縮へ変える手順)。集まった点の中心 (画面 4 px 以内、三角の内側でない所) を掴むと、全体を動かす。Shift の意味は「矩形の対応する辺がアンカーと同じ距離だけ動く (余白を保つ)」。(sub-04 round 1 で明確化)
- スナップ: 親の 0 / 0.5 / 1、兄弟のアンカー値、自分の矩形の辺 (に相当するアンカー値) へ、画面上 6 px 以内で吸着。Ctrl を押している間は吸着しない。
- ドラッグ中は、アンカーの値を「x 0.25 / y 0.50」形式で三角の近くに表示 (数値だけ。仕様に無い説明文は足さない)。
- Undo は Rect Tool と同型。駆動される要素ではアンカーの三角は描くがドラッグ不可。

#### A4. アンカープリセット (sub-04)
- Inspector の 4x4 ピッカー (`InspectorWindow.cpp:2723-2775`) を変える:
  - 修飾なし: アンカーをプリセットにし、**解決済み矩形を保つ**よう anchoredPosition / sizeDelta を逆算。保つ矩形は、**作者が見ているキャンバス** (板と同じ `uiboard::BoardCanvas(GameView の最後の RT 寸法)`。GameView が未描画なら基準解像度) で解決したもの。基準解像度の固定値で解くと、GameView が 16:9 でないときに伸縮要素が押した瞬間に GameView 上で跳ぶため (sub-04 round 1 で追加)。
  - Shift: さらに pivot をプリセットの点 (伸縮軸は 0.5) にする (矩形は保つ)。
  - Alt: さらに位置をプリセットへ: 固定軸は anchoredPosition = 0 (= pivot がアンカー点)、伸縮軸は端の余白 0 (sizeDelta = 0、anchoredPosition = 0)。
  - Shift + Alt: 両方。
- ピッカーの下に 1 行「Shift: ピボットも設定 / Alt: 位置も設定」(Tr、英語は Unity と同じ "Shift: Also set pivot / Alt: Also set position")。押しているキーの側を強調。
- 1 クリック = Undo 1 件。複数選択は全部に同じ規則を適用。

#### A5. Set Native Size (sub-04)
- UIElement (kind 0) の Inspector に「ネイティブサイズ」ボタン。押すと選択中の各要素について: RectTransform が無ければ足し、`anchorMax = anchorMin`、`sizeDelta = (テクスチャの幅, 高さ)` (1 px = 1 キャンバス単位)。anchoredPosition と pivot はそのまま。Undo 1 件。
- テクスチャが無い・読み込み中 (`IsPending`) ・駆動される要素はボタンを無効表示 + ツールチップ (理由)。

#### A6. ナビゲーションの可視化 (sub-05)
- トグル「ナビゲーションを表示」: UISelectable の Inspector のボタンとシーンビューのツールバーの両方から同じ値を切り替える。`EditorSettings` に保存。既定 OFF。
- ON のとき、板の上の全フォーカス候補 (`IsFocusCandidate`、Active、hidden でない) について上下左右それぞれ `uiinteract::FindNextFocus(world, canvasW, canvasH, e, dir)` を呼び、行き先があれば矢印を描く: 出発点 = 自分の矩形のその向きの辺の中点、終点 = 行き先の矩形の反対側の辺の中点、緩い弧、終点に矢じり。色は黄 (Unity と同じ系統)。A→B と B→A が両方ある組は互いに数 px ずらして重ならないようにする。
- Slider / Scrollbar で「向きの軸は値の操作に使う」ため移らない方向 (`TakesNavStep`) は描かない (sim と同じ答えになる = FindNextFocus を通すので自動的にそうなるはず。ならなければ sim 側の規則を正とする)。

#### A7. GameView の解像度プリセット (sub-06)
- 選択肢 (上から): Free / 比率: 16:9, 16:10, 4:3, 1:1, 21:9, 9:16 (縦持ち) / 固定解像度: 1280x720, 1920x1080, 2560x1440, 3840x2160, 2560x1080 (21:9), 1080x1920 (縦持ち), 1170x2532 (縦持ちスマホ) / ユーザー定義 (名前・種類 (比率 or 固定)・幅・高さ) / 「追加...」「削除」。
- 比率: 今と同じく表示領域に縦横比を合わせて黒帯 (RT = 表示寸法)。固定解像度: RT = その寸法。表示はパネルに縦横比を保って収める (拡大はしない = 小さい解像度は等倍で中央)。タイトル行の右に「縮小 0.50x」の倍率表示 (等倍のときは出さない)。
- マウスは今どおり表示領域 (`gameArea_`) に写す。キャンバスは縦横比だけの関数なので、固定解像度でもヒット位置は表示と一致する (受け入れ条件で確認)。
- 選択とユーザー定義は `EditorSettings` (`.mye\editor_settings.json`) に保存し、起動時に復元。

#### B. 文字 (sub-07〜sub-10)
- **UITextStyle** (新コンポーネント、NoHash + UiAux): UIElement kind 1 (テキスト) と kind 2 (ボタンのラベル) に効く。持たない要素は旧経路。フィールド (名前は coder が既存の命名に合わせてよい):
  - `font` AssetRef (0 = 既定フォント)
  - `bold` bool / `characterSpacing` float (行高の 1/100 単位、TMP の em/100 相当) / `lineSpacing` float (同)
  - `outline` bool / `outlineColor` Float4 / `outlineWidth` float (キャンバス単位)
  - `shadow` bool / `shadowColor` Float4 / `shadowOffset` Float2 (キャンバス単位、y 下向き) / `shadowSoftness` float 0..1
  - `autoSize` bool / `fontScaleMin` / `fontScaleMax` float (UIElement.fontScale と同じ単位: 行高 = 10 × fontScale キャンバス単位、`FontAtlas.h:31`)
  - `overflow` int32 (0 はみ出し / 1 切り詰め / 2 末尾「…」)
  - `richText` bool (既定 true。新しいコンポーネントなので既存の文字には影響しない)
  - 既定値は「付けただけでは文字の位置・大きさが旧経路と同じ」(太字なし・字間 0・行間 0・縁取りなし・影なし・Auto Size なし・はみ出し)。ただし描画は SDF になる。
- **組版関数 1 本** (`uitext::` に新設、D3D 非依存・scalar): 入力 = UTF-8 文字列、書式 (UITextStyle + fontScale + 色 + align + wrap)、矩形の幅・高さ、送り幅の出どころ。出力 = 行ごとのグリフ列 (コードポイント、x、行、倍率、色、太字) と全体の幅・高さ・行数。
  - sim (`uitext::Measure` の新しい多重定義 → Layout Group の preferred) と描画 (UIRenderer の新経路) が**同じ関数・同じ送り幅**を呼ぶ。
  - 改行規則は既存の `LayoutText` / `Measure` と同じ (文字単位の折返し、`\n` で改行、行頭の 1 文字は必ず置く)。フォントに無い文字は '?' の送り幅で測り '?' で描く (旧経路のずれ (M75d の申し送り) は新経路には持ち込まない)。
  - 浮動小数の演算順を固定 (送り幅は整数 (行高 1000 分率) で行ごとに足してから倍率を掛ける、既存 Measure の流儀)。
- **送り幅の出どころ** (D13/D14):
  - フォントアセット (font != 0): フォントファイルから `stbtt_GetCodepointHMetrics` 等の整数値で `ceil(adv × 1000 / (asc − desc + gap))` を導く (cook と同じ式、コードポイントごとに必要時に計算してメモ)。sim と描画で同じ。読めない / 壊れたフォントは既定フォントに倒して WARN 1 行。
  - 既定フォント (font == 0): sim は今の `ActiveFontMetrics()`。描画はその表が描画フォントと一致すれば表、一致しなければ (表が無い・システムフォント) 実グリフの送り幅。
    - (review-1 #1 で訂正) 「既存の WARN」は、フォントファイルがあって表が無い場合 (`UITextMetrics.cpp:341`) にしか出ない。フォントも表も無い場合は何も出ていなかった。
    - この非対称の構成で、InputField の文字 (textGraphic) が font 0 のまま描かれたら、要素ごとにセッションで 1 回、WARN を出す: 「クリック位置が文字とずれる。フォントアセットを指定する」。描画側で判定する。sim は変えない。
    - InputField を作る経路 (`--ui-demo`、Create > UI > Input Field) では、プロジェクトのフォントアセットを入れる (D28)。
- **SDF** (sub-07): フォント (アセットごと + 既定フォント) ごとに SDF アトラス (R8、オンデマンド焼き、`stbtt_GetCodepointSDF` 系、生成サイズと spread は coder が画質を見て決める。目安 48 px / spread 6 px、仮置き)。アトラスは 1024² から倍々で最大 4096²、満杯なら '?' で描いて WARN 1 回。新しいシェーダ (例 `assets/shaders/ui_sdf.hlsl`) で face / outline / underlay (影) を 1 回の描画で出す (グリフの四角形は縁取り幅と影のずれ・ぼかしの分だけ広げる)。画面上で何倍に拡大・縮小しても縁が滑らか (スクリーン空間微分でアンチエイリアス幅を決める)。
- **内蔵 8x8 のとき** (TTF が無い / `--font-embedded` で既定フォント): ビットマップ・点サンプリングのまま。縁取り = 8 方向 (±w) の複写を本体の下に、影 = 1 枚の複写、太字 = 横にずらした重ね描き。送り幅の増分とずらし量は、全フォント共通の行高の 5/100 にする (sim は描画が内蔵 8x8 かどうかを知らないので、sim と描画の一致のため。sub-08 round 1 で訂正)。ぼかしは無視。縁取り・影の色の α には、要素の色の α を掛ける (フェードで一緒に消える。TMP のシェーダも頂点の α を全体に掛ける — 記憶による)。
- **太字** (sub-08): SDF はしきい値を下げて太らせる (太さは固定の既定値、仮置き 0.15 spread 相当) + 送り幅に行高の 5/100 (仮置き。TMP の Bold Spacing 相当、記憶による)。sim の計測も同じ加算をする。
- **字間・行間** (sub-08): 字間 = 各文字の送り幅に `characterSpacing/100 × 行高` を足す (行末の文字にも足すが、行幅の計測からは最後の 1 回分を引く)。行間 = 行送りに `lineSpacing/100 × 行高` を足す。負値可 (行送りは 0 未満にしない)。
- **縁取り・影** (sub-08): 上記。描く順は影 → 縁取り → 本体。色の α はそのまま効く。縁取り幅は SDF の spread × 倍率を超えた分は切る (上限は Inspector のツールチップで示す)。
- **Auto Size** (sub-09): `fontScaleMin..fontScaleMax` の中で、矩形 (wrap 有無を含む) に収まる最大の倍率を 0.01 刻みの二分探索で選ぶ (反復回数固定 = 決定的)。収まらなければ最小で、Overflow の規則に従う。Layout Group の preferred は `fontScaleMax` で測る (TMP と同じ、記憶による)。
- **Overflow** (sub-09): 0 はみ出し (今と同じ)。1 切り詰め = 矩形の高さに収まる行まで描き、それ以降の行を描かない (wrap なしで幅を超える行は、幅を超える文字から描かない)。2 末尾「…」= 切り詰めの最後の行の末尾を「…」(U+2026、フォントに無ければ "...") が収まるまで削って付ける。preferred は切り詰めない元の寸法 (Unity と同じ)。
  - (sub-09 round 1 で追記) 矩形の高さが 1 行に満たなくても、先頭の 1 行は描く。Unity の旧 Text の Truncate は、この場合に文字を丸ごと消す (By Design、issue 628833)。ただし、それは「文字が消えた」という報告が絶えない挙動なので採らない。「…」だけでも幅に入らないときは、その行を空にする。Auto Size の探索は、矩形の幅か高さが 0 以下なら最小倍率を使う。ワールド UI の距離スケールは、min / max にも掛ける。
  - Auto Size の「+0.01 では収まらない」は、wrap なしなら単調なので成り立つ。wrap ありでは折り返しで単調性が崩れうるので、selftest の網羅ケースで成り立つことを確かめる (保証は「選んだ値は収まる」まで)。
- **リッチテキスト** (sub-10、`richText` が true のときだけ): 
  - `<color=#RGB>` `<color=#RRGGBB>` `<color=#RRGGBBAA>` `<color=名前>` (red, green, blue, white, black, yellow, orange, purple, grey) / `</color>`
  - `<b>` / `</b>`
  - `<size=N>` `<size=Npx>` (行高を N キャンバス単位 = fontScale N/10) / `<size=N%>` (今の大きさの N%) / `<size=+N>` `<size=-N>` (基準の行高 ± N 単位、累積しない) / `</size>`
  - 入れ子はスタック。閉じ忘れは文末で閉じる。**解釈できないタグは文字としてそのまま出す** (`<戻る` などの日本語の UI 文字列を壊さない)。タグ自身は測らない・描かない。
  - Auto Size はタグの size を基準倍率に対する比として一緒に縮める。Overflow の「…」の色は直前の文字の色。
  - 256 バイトの上限 (UIElement.text) はタグ込み (仕様として明記、Inspector に残りバイト数を出すのは既存のまま)。
  - (sub-10 round 1 で追記) 色名の値は、Unity uGUI の Rich Text の表 (公式に 16 進の値が載っている) に合わせる。red FF0000 / green 008000 / blue 0000FF / white / black / yellow FFFF00 / orange FFA500 / purple 800080 / grey 808080。TMP は色名の値を文書に載せていない (https://docs.unity3d.com/Packages/com.unity.ugui@1.0/manual/StyledText.html)。
  - `<size=N>` / `<size=Npx>` は絶対の行高 N 単位。区間の倍率は「要素の fontScale に対する比 N / (行高 × fontScale)」として持つ。Auto Size で fontScale が縮むと、タグの文字も同じ比で縮む。
  - 対応する開きの無い閉じタグ (`x</b>`) は「解釈できないタグ」として文字で出す。TMP は黙って消す (記憶による) が、UI 文字列の誤りを見える側に倒す。種類ごとの入れ子の深さは 16 まで、超えた開きタグは文字で出す。size の値は小数も読み、0.001〜100 倍に頭打ちする。
  - `<color>` の α には要素の α を掛ける (縁取り・影と同じく、フェードで一緒に消える)。縁取り・影の色は要素の設定のままで、`<color>` は本体の色だけを変える。
  - 行間の下限は「−(その文字列で最小の行高)」にする。リッチテキストが無ければ、従来の −行高 と同じ値。空行の高さは、その位置の区間の倍率で決める。

#### 18. イベント配線 (sub-14)
- **UIEvents** (新コンポーネント、NoHash + UiAux): 最大 4 件。1 件 = `event` (0 なし / 1 OnClick / 2 OnValueChanged / 3 OnSubmit / 4 OnEndEdit)、`target` EntityRef (0 = 自分)、`message` String64 (メッセージ名)、`value` int32 (固定引数)。
- 発火 (sim、`uiwidgets::Update` の直後・同じ門 = simulateScripts):
  - OnClick: `UIInteractionState.clicked` が UIEvents を持つ要素 (泡立ち後の根) を指す tick。
  - OnValueChanged: `changed` が指す要素 (Toggle / Slider / Scrollbar / ScrollRect / Dropdown / InputField の値の変化)。
  - OnSubmit / OnEndEdit: InputField の確定・編集終了 (sub-11 の tick 内イベント)。
  - 発火ごとに配線の並び順で `SendScriptMessage` と同じキューへ `(from = 発火した UI 要素, target, MyeNameHash(message), value)` を積む。同じ tick のスクリプト Update の直後の配達点で届く (C++ スクリプト → C# の順は既存の規則どおり)。
  - target が無い / 消えた / 受け手が無いときは何も起きない。エディタではログに WARN を 1 要素 1 回。
- **宣言** `UI_MESSAGES(T, "OnStartClicked", "OnQuit")` (ScriptAPI.h、`COMPUTE_KERNELS` と同じ保留表の形)。`MyeScriptDesc` の末尾に `uint32_t messageNameCount; const char* const* messageNames;` を足す (ABI)。宣言は Inspector の候補のためで、**配達は宣言の有無に依らない** (宣言していない名前も onMessage に届く = 既存の SendScriptMessage と同じ)。
- **Inspector**: UIEvents を件数分のブロックで描く: イベント種類 (コンボ)、呼び先 (エンティティ参照のピッカー、既存の EntityRef UI)、メッセージ名 (呼び先が持つスクリプトの宣言名のコンボ + 直接入力)、引数 (整数)。呼び先に onMessage を持つスクリプトが無い / 宣言に無い名前は黄色の注意アイコン + ツールチップ。「+」で追加 (4 件まで)、各行に「×」。
- C# スクリプトは `OnMessage(from, nameHash, value)` で同じメッセージを受け取れる (Play の通常実行のときだけ、C# レーンの既存の制限どおり)。
- (sub-14 round 1 で追記) 細目:
  - 1 tick の中の発火順は、種別順 (clicked → changed → submitted → endEdited)、同じ要素の中では配線の並び順。
    - Toggle を 1 回押すと OnClick と OnValueChanged が両方出る。
    - submitted / endEdited が 1 tick に 1 要素なのは、編集できる欄がフォーカスの 1 つだけなので十分。配列にはしない。
  - Inspector の「×」は件を空に戻すだけで、詰めない (Undo と発火順を安定させるため)。「+」は、最初の空き件に OnClick を入れる。
  - API の戻り値:
    - `GetInputText` は、InputField でない要素に -1 を返し、buf に "" を書く。
    - `SetInputText` は、characterLimit を効かせる。失敗したら 0 を返す。編集中でない欄にも書ける (editing / originalText には触れない)。
  - 受け手が無いときの WARN は、**呼び先に C# のスクリプトが付いているときだけ** 出さない。C# の OnMessage の有無は見えないので、偽陽性を避ける。
    - C# ホストが Ready かどうかで全体を止めることはしない。止めると、エディタではほぼ常に WARN が出なくなる。
    - HeadlessSim は WARN しない。

#### 19. InputField (sub-11〜sub-13)
- **UIInputField** (新コンポーネント、**ハッシュ対象** + UiAux): `text` String256 (UTF-8、**尾部ゼロ**)、`originalText` String256 (編集開始時の値、Escape で戻す)、`caret` / `selectionAnchor` int32 (コードポイント位置)、`editing` bool、`characterLimit` int32 (0 = 無制限。256 バイトの上限は常に効く)、`contentType` int32 (0 標準 / 1 整数 / 2 小数 / 3 英数字 / 4 パスワード)、`lineType` int32 (0 1 行 / 1 複数行・Enter で確定 / 2 複数行・Enter で改行)、`readOnly` bool、`restoreOnEscape` bool (既定 true)、`textGraphic` / `placeholder` EntityRef、`caretColor` / `selectionColor` Float4、`caretWidth` float、隠しフィールド (キーリピートの状態、最後に編集した tick)。
- 編集の開始: 押下 (`pressBegan` がこの根) / フォーカス中に UINavSubmit。開始時に originalText = text、キャレットはクリック位置 (sub-12 まではテキスト末尾)。
- 編集中の入力 (sim、`uiwidgets::Update` の中、レーン 0 の `InputSnapshot`):
  - `chars[0..charCount)` を順にキャレットへ挿入 (選択があれば置き換え)。contentType で受け付けない文字は捨てる (整数: 数字と先頭の '-'、小数: 加えて '.' 1 つ、英数字: ASCII の英字と数字)。文字数上限 / 256 バイトを超える分は捨てる。
  - Backspace / Delete / ← / → / Home / End は keys のエッジ + リピート (30 tick 待ってから 3 tick ごと、仮置き)。Shift + 移動で選択を伸ばす (sub-12)。
  - Enter: 1 行と「複数行・Enter で確定」は確定 (OnSubmit + OnEndEdit、editing = false)。「Enter で改行」は '\n' を挿入。
  - Escape: restoreOnEscape なら text = originalText。editing = false、OnEndEdit。
  - 編集中は UINavSubmit / UINav* / UINavCancel を InputField 以外へ流さない (フォーカス移動もしない)。
  - 他を押す・フォーカスが移る: 編集終了 (OnEndEdit)。
  - text が変わった tick は `changed` を立てる (OnValueChanged)。
- Ctrl+A (全選択) / Ctrl+C (コピー) / Ctrl+X (切り取り) / Ctrl+V (貼り付け) (sub-12): 貼り付けは D25 の経路 (Platform が文字キューへ、改行は 1 行のとき捨てる)。コピー / 切り取りの「クリップボードへ書く」は EngineLoop がフレーム末に、編集中の InputField の選択範囲を読んで行う (パスワードはコピーしない。記録の検証・ネット・再シム中はしない)。
- マウス (sub-12): 押した位置のキャレット = 組版関数でクリック位置に最も近い文字境界。ドラッグで選択。表示のスクロール (後述) を考慮。
- (sub-12 round 1 で追記) クリップボードの細目:
  - **貼り付けの門**: Platform がクリップボードを読むのは、次の 2 つがともに真のときだけ。
    - 前フレーム末に編集中の InputField がある。EngineLoop が World を読んで (sim は変えない) Platform へ伝える。sub-13 の IME の有効 / 無効と同じ信号。
      - (sub-12 round 2) 信号は `Input::SetTextInputActive` / `TextInputActive()`。EngineLoop が前フレーム末に `uiinput::AnyEditing(world)` を取り、フレーム頭に設定する。初期値は false。1 フレーム遅れなので、編集を始めたフレームの Ctrl+V は読まない (安全側)。
    - ゲームがキーボードを持つ (`IEngineApp::GameOwnsKeyboard`。エディタは `!ImGui::GetIO().WantTextInput`)。
    - この門が無いと、入力欄を使っていないゲーム中の Ctrl (しゃがみ等) + V だけで、クリップボードの中身が文字キュー → InputSnapshot に入る。その結果、.rep に残り、ネット (`NetProtocol.cpp` は InputSnapshot を丸ごと送る) で他者へ流れる。
  - **コピー / 切り取りの経路**: sim が tick 内で、選択範囲の UTF-8 を `TickEvents::clipboardOut` → `EngineContext::uiClipboardOut` へ渡す (切り取りは削除前の値を同じ関数で取る)。EngineLoop がフレーム末に書く。
    - 「EngineLoop が選択を読む」から改めた。理由は、フレーム内に複数 tick があっても壊れないこと、パスワードの判定が 1 か所で済むこと。
    - 書かない条件は次のとおり: 検証・ネット・クライアント・撮影の run、`GameOwnsKeyboard` が偽、再シム (ts.resim の出力は捨てる)。
  - 文字キューは 264 (1 回の貼り付けは 256 文字まで)。CaptureSnapshot は先頭 8 文字を写し、残りは次の tick へ持ち越す。InputSnapshot は変えない。
  - 貼り付けの改行は、1 行の欄では捨て、複数行の欄 (lineType 1 / 2 のどちらも) では入れる (uGUI の Append と同じ: `if (!multiLine && (c == '\t' || c == '\r' || c == 10)) return;`)。
  - パスワードは、コピーも切り取りもしない (切り取りでも消さない)。読み取り専用の切り取りは、値は渡すが消さない。Ctrl + Alt (AltGr) は命令として読まない。Shift + クリックで選択を伸ばす。
  - ↑ ↓ は、先頭の行の上で先頭へ、最後の行の下で末尾へ動く。前回の x は覚えない。
  - 折り返しの行末の境界は、次の行の頭と同じ添字になる (Unity は行末側。既知の差として受け入れる)。
- 表示 (描画の上書き、D23): textGraphic の UIElement の位置・書式 (UITextStyle があればそれ) で `text` を描く。空ならプレースホルダの要素を描き、空でなければ隠す。パスワードは文字数ぶんの '*'。キャレット = 幅 `caretWidth` の縦棒、編集中だけ、`(現在の tick − 最後に編集した tick)` から決まる 0.5 秒周期の点滅 (tick から導く = スクショが決定的)。選択範囲 = selectionColor の矩形を文字の下に。
- 表示のスクロール (状態を持たない純関数、描画とクリック位置の換算で共有): 1 行は「キャレットが見える最小の左ずらし」、複数行は「キャレットの行が見える最小の上ずらし」。
- 組版は新経路 (sub-07 の関数、richText は常に off)。
- (sub-11 round 1 で追記) 細目:
  - 点滅の位相は「最後に編集した tick」ではなく、隠しフィールド idleTicks (ハッシュ対象、60 で循環) で持つ。点灯 30 tick → 消灯 30 tick で、打つ・動かすと点灯から始まる。描画が sim の tick を知らなくて済む。
    - uGUI の既定 caretBlinkRate 0.85 Hz (半周期 約 0.59 秒) に近い。
    - 「0.5 秒周期」は、点灯と消灯それぞれ 0.5 秒の意味に訂正する。
  - 本文は最大 255 バイト。「256 バイト」は終端 NUL を含む配列長のこと。
  - 編集を開始した tick には入力を読まない。確定は、生の VK_RETURN のエッジで判定する (Space を確定にしない)。
  - Escape と Enter が同じ tick に来たら、取り消しが勝つ。
  - Home / End は、'\n' で区切った論理行の先頭 / 末尾。← / → は、選択があれば選択の端へ畳む。
  - 既定値は uGUI InputField に合わせる。caretColor (50,50,50,255)、selectionColor (168,206,255,192)。
    - 出典は Unity-Technologies/uGUI の UnityEngine.UI/UI/Core/InputField.cs (2017.2)。
    - caretWidth は uGUI では 1 px だが、ここでは 2 キャンバス単位にする。基準解像度 1920 で 0.5 倍に縮んでも消えないため。
- Create > UI > Input Field: 根 (UIElement panel + Selectable + UIInputField + RectTransform 160x30 相当) + 子の Text (UITextStyle 付き) + 子の Placeholder (灰色・斜体なし) を作る (`UIWidgetFactory` に足す。プレハブ往復で EntityRef が再マップされる)。
- **IME** (sub-13、表示専用・sim の外): Platform 層が WM_IME_STARTCOMPOSITION / COMPOSITION / ENDCOMPOSITION を扱い、未確定文字列 (UTF-16) を保持。確定文字は既存の WM_CHAR 経路。描画はキャレット位置に未確定文字列を下線付きで差し込んで見せる (text は変えない)。候補窓はキャレットの画面位置へ (`ImmSetCandidateWindow` / `ImmSetCompositionWindow`)。**InputField が編集中のときだけ IME を有効**、それ以外はゲームの窓の IME を無効にする (ゲームのキーを IME が食わない)。エディタの GameView でも同じ (ImGui の IME 処理と衝突しないこと)。
  - (sub-13 round 1 で追記) 細目:
    - IME の有効 / 無効は `uiEditingAtFrameEnd || !GameOwnsKeyboard()` で決める。エディタで ImGui の入力欄が文字入力を使っている間は IME を外さない (外すと ImGui の欄の日本語入力が壊れる)。Runtime では「編集中だけ」と同じ。
    - 受け持ちと調停は次のとおり。
      - 未確定の受け持ちは `Input::TextInputActive()` の間だけ。
      - ImGui の IME 位置通知と WM_IME_COMPOSITION の転送は、ゲームが受け持つ間だけ止める (`ImGuiSetGameOwnsIme`)。
      - SceneView の板は候補窓の位置を出さない (`Render(..., imeTarget=false)`)。
    - 未確定の表示:
      - 選択があれば、選択を置き換えて見せる (確定時の sim と同じ)。
      - パスワード欄では未確定も '*' で見せる。
      - 下線は未確定の全体に 1 本。文節ごとの強調はしない。
    - IME はすべての contentType で有効にする。uGUI も同じで、InputField.cs (2017.2) 2254 行目で `imeCompositionMode = On` にし、contentType は見ていない。整数欄などで確定した全角文字は、受理の規則で捨てられる。
    - ゲームが入力欄なしで IME を要求する API (自前のチャット欄など) は作らない (後回し)。

### 4.2 データ・保存形式・互換性
- 新コンポーネント 3 つ (登録順 = サブ順): `UITextStyle` (sub-07、NoHash + UiAux)、`UIInputField` (sub-11、ハッシュ対象 + UiAux)、`UIEvents` (sub-14、NoHash + UiAux)。TypeId は着手時の末尾から (目安 103 / 104 / 105)。すべて `kComponentUiAux` 必須 (忘れると `IsUiOnlyEntity` が偽になり UI がワールド追従に落ちて消える)。
- シーン JSON: 新コンポーネントは型名で保存。Scene の `kDocVersion` は変えない (コンポーネント追加だけ)。
- **SimSnapshot は v82 のまま** を目標にする (新しい型は持つ物が無ければ 1 バイトも増えない。`UIInteractionState` と既存コンポーネントのレイアウトは変えない)。どうしても既存の型・Scene の状態を変えるなら 83 に上げて理由を spec の変更履歴に書く。
- `InputSnapshot` は変えない → `kReplayFileVersion` 9 / `kNetProtoVersion` 6 のまま。
- **ABI v38 (sub-14 の 1 回だけ)**: スロット 209 → 212 (`GetInputText(engine, id, buf, cap)` = GetSceneName と同じ規約で長さを返す / `SetInputText(engine, id, utf8)` = 上限で切り詰め・尾部ゼロ・キャレットは末尾・イベントは出さない / `UIEditingInput(engine)` = 編集中の InputField の根、無ければ 0) + `MyeScriptDesc` 末尾のメッセージ名表。`check_rules.ps1` の `$apiVersionSlots` に `38 = 212`、`Interop.cs` の位置ミラーと `kExpectedApiVersion`。C# のラッパーは `GetInputText` と `UIEditingInput` だけ (SetInputText はハッシュ対象への書き込みなので閉じる、§6.12 の方針)。外部プロジェクトは Rebuild Scripts が要る。
- ネットの fingerprint (`NetIdentity.fontMetricsHash`、レイアウト不変): 「既定フォントの表のハッシュ」に、**assets 以下のフォントアセット (.ttf/.ttc) をパスの正規化キーの昇順で並べた (パス, バイト列) の FNV** を畳み込む。フォントアセットが 1 つも無いプロジェクトでは値が今と同じ。
- フォントアセット: `.ttf` / `.ttc` を `AssetType::Font` に分類 (アセットブラウザの絞り込みに「フォント」)。`.meta` の GUID が AssetRef。`.gitattributes` に `*.ttf binary` / `*.ttc binary` / `*.otf binary`。
- テスト・デモ用フォント: `assets/ui/fonts/` に OFL 1.1 の TTF を 1 本 + ライセンス文 (`OFL.txt`)。条件: glyf アウトライン (CFF でない)、ASCII + ひらがな + カタカナ + 常用漢字を含む、6 MB 以下。候補 (coder が条件を確かめて選ぶ): M PLUS 1p Regular / BIZ UDPGothic Regular。
- EditorSettings: `sceneViewShowUi` (既定 true)、`uiNavVisualize` (既定 false)、GameView の解像度の選択とユーザー定義の一覧。

### 4.3 UI / ビジュアル
- シーンビューの板は GameView と同じ色 (受け入れ条件で画素比較)。外枠は控えめ (白 α 0.35 程度)。Rect Tool のハンドル・アンカーの三角・pivot・ナビの矢印はエディタの既存のギズモの色 (選択 = 橙、ハンドル = 白塗り青縁、ナビ = 黄) と揃え、ズームに依らず画面上で一定の大きさ。
- **デモは作り込む** (ユーザー方針「見た目は最初から作り込む。仕様に無い表記は足さない」):
  - `--ui-demo` に InputField (名前入力・パスワード・数値) と OnClick 配線のボタンを積み増す (末尾へ、M75 の慣例)。
  - 文字の見本は新しいショーケース `--ui-text-demo` (シーン `cache\ui_text_showcase.scene.json`、新 golden `ui_text`、960x540): 暗い背景 (グラデーションか質感のある板)、大見出し (SDF の大きな文字 + 縁取り + 影)、要素ごとのフォント 2 種の対比、太字・字間・行間、Auto Size の箱、切り詰めと「…」、リッチテキストの 1 行。並びと余白を整えた「ゲームのタイトル画面の 1 枚」として見られるものにする。説明用のラベルは仕様にある機能名だけ (英語/日本語どちらか一方、Tr ではなく見本の文字列)。
- 新しい UI 文字列はすべて `LocalizationTable.inl` + `Tr()` (ja / en)。

### 4.4 非機能
- **決定性**: 新しい sim のコード (組版関数・Measure の新経路・InputField・UIEvents の発火) は scalar・`/fp:precise`・`<cmath>` の超越関数を使わない (二分探索・整数の送り幅・四則のみ)。走査順は entity.index / 配線の並び順 / FindNextFocus の既存規則。ハッシュコンテナの走査順に依らない。Debug / Release / CI (WARP) のビット一致。
- **不変条件 (全サブ)**: golden `ui_probe` / `ui_probe_720p` / `ui_probe_16x10` / `flow_title` は **maxDiff = 0** (`Editor.exe --img-diff A B --tol 0`)。UITextStyle を持たない要素の描画・計測は 1 ビットも変わらない。`replay_verify` は全ペア PASS。
- 性能: 板は Scene ビューが見えていて UI があるときだけ描く (UI の描画をもう 1 回)。組版関数はフレームごとに描画で呼ばれる — `--ui-text-demo` で Debug の UI 描画時間が旧経路の同数の文字に対して 3 倍以内 (計測値を SELF_EVAL に書く)。
- 規則 16 (生の D3D 型) の許可リストは増やさない (合成パス・SDF アトラスは `src/Engine/Renderer/` の中)。増やすなら engine_spec §6.3 と同時に理由を書く。
- ローカライズ: ja / en 両方、`###` の識別子と書式指定子の順序を一致。`Tr()` の結果を printf の書式に渡さない。

## 5. 受け入れ条件

検証手段の略記: **sel** = `bin\x64\Debug\Editor.exe --selftest` (関連スイートは `MYE_SELFTEST_ONLY`)、**shot** = `Editor.exe ... --screenshot` を目で確認 (画像のパスを SELF_EVAL に書く)、**gold0** = 既存 UI golden 4 枚の `--img-diff --tol 0`、**rv** = `tools\replay_verify.bat` (`MYE_REPLAY_JOBS=3`)、**rules** = `pwsh tools\check_rules.ps1`。

A1 板 (sub-01)
1. `Editor.exe --ui-demo --scene-view-ui --screenshot X` で、シーンビューに UI が板として写る (2D 正面・3D 斜めの 2 枚)。— shot
2. 板の左下がワールド原点・XY 平面・1 キャンバス単位 = 1 ワールド単位 (UI 座標 (0, canvasH) の角がワールド (0,0,0) に来る。グリッドとの位置で確認 + 変換関数の selftest)。— sel + shot
3. 板の色が GameView と一致: 同じ UI を GameView と 2D 正面の板 (1:1 に近いズーム) で撮り、不透明な単色パネルの中央の画素が ±2 以内。半透明パネルも合成後の色が GameView と ±3 以内。— shot (画素値を SELF_EVAL に書く)
4. 板の手前の 3D 物体が板を隠し、板の奥の物体は板に隠れる (深度テスト)。— shot
5. GameView の比率を 4:3 にすると板も 4:3 のキャンバス寸法 (1920x1440) になる。GameView を一度も出していない起動では基準解像度。— shot + sel (寸法の関数)
6. 「UI」トグル OFF で板が消え、再起動後も OFF のまま。— shot
7. 3D で板全体をフレームしても far で切れない。UI の無いシーンでは投影行列が今と同じ。— shot + sel
8. gold0 / rules / ビルド 0 警告。

A1 枠・選択 (sub-02)
9. 板の上をクリックすると、その位置で一番手前に描かれている UI 要素が選ばれ (Hierarchy と Inspector が追従)、枠が出る。同じ位置の連続クリックで奥へ巡回。— 一時プローブ (合成クリック) + shot、`HitTestAll` の先頭 == `HitTest` を格子で照合する sel
10. 板の手前にある 3D 物体をクリックすると 3D 物体が選ばれる。— 一時プローブ + shot
11. UI 要素を選んで F で、その矩形が画面に収まる。UI 要素を選んでも ImGuizmo が出ない。— shot

A2 Rect Tool (sub-03)
12. `RectToTransform` と `RectFromTransform` の往復が 9 アンカー + 伸縮 4 種 × pivot 5 種 × 回転 0/30 度で 1e-3 以内。— sel
13. 移動・4 隅・4 辺・Shift (縦横比)・Alt (対称)・回転 (Ctrl 15 度)・pivot のドラッグが期待どおりの RectTransform を書く (合成ドラッグの一時プローブで値を照合)、各操作が Undo 1 件で戻る、Escape で取り消し。— 一時プローブ + sel
14. Layout Group の子 / Fitter / Slider の fill・handle / Canvas はハンドルが無く点線。— shot

A3〜A5 (sub-04)
15. アンカーの三角が描かれ、ドラッグで矩形が動かない (Shift では角が一緒に動く)、スナップする。— 一時プローブ + shot
16. プリセット: 修飾なしで解決済み矩形が変わらない (前後の Resolve を memcmp ではなく 1e-3 で比較)、Shift で pivot、Alt で位置。— sel (Inspector の処理を純関数に出して検査) + shot
17. Set Native Size で 256x128 のテクスチャの要素が 256x128 になり、伸縮アンカーは一致アンカーになる。テクスチャ無しで無効表示。— sel + shot

A6 (sub-05)
18. `--ui-demo` でナビ表示 ON の板に矢印が出て、各矢印の行き先が `FindNextFocus` の答えと一致 (一時プローブでリスト照合)。OFF で消え、設定が保存される。— shot + 一時プローブ

A7 (sub-06)
19. 解像度の一覧に 4.1 A7 の項目が並び、1920x1080 固定で RT が 1920x1080 になり縮小表示、1080x1920 で縦長、ユーザー定義を足して再起動後も残る。— shot
20. 固定解像度の縮小表示で GameView のボタンを押すと、見た目のボタンに当たる (`--ui-demo` の Toggle を実操作か合成入力で)。— 実操作 or 一時プローブ

B (sub-07〜sub-10)
21. UITextStyle を持たない要素は不変: gold0 と `ui_widgets` が maxDiff 0 (ui_widgets は sub-11 以降の積み増しまで)。— gold0
22. フォント指定: 同じ文字列を既定フォント / テストフォントで並べると書体が変わる。`--font-embedded` でもフォントアセットを指定した要素はそのフォントで描かれる。— shot (`ui_text`)
23. SDF: fontScale 1 と 12 の文字がどちらも縁が滑らか (12 倍でぼやけ・階段が無い)。— shot (拡大切り抜きを SELF_EVAL に)
24. sim と描画の一致: 新経路の文字について、Layout Group の preferred (sim の Measure) と描画の組版の行数・行幅が一致 (同じ関数・同じ送り幅) — 文字列 12 種 × 倍率 4 × 幅 4 × wrap × 書式 (太字・字間・行間・size タグ) で照合。— sel
25. フォントアセットの導出送り幅が cook の表 (`--cook-font-metrics` の式) と全コードポイントで一致。— sel
26. ネット: フォントアセットの無いプロジェクトで fontMetricsHash が今と同じ。フォントアセットを 1 バイト変えると値が変わる。— sel (+ `tools\net_verify.bat` PASS)
27. 縁取り・影・太字・字間・行間がそれぞれ見本で効いている (SDF と内蔵 8x8 の両方)。— shot
28. Auto Size が矩形に収まる最大の倍率を選ぶ (sel で収まり判定)、Overflow の切り詰めと「…」が見本で正しい (「…」がフォントに無ければ "...")。— sel + shot
29. リッチテキスト: 各タグが効き、`<戻る` や `a<b` のような解釈できないタグは文字で出る、閉じ忘れが文末で閉じる、richText off ではタグがそのまま出る。— sel (組版出力の照合) + shot
30. 新 golden `ui_text` を追加 (shot_verify に登録、Debug と Release の撮影が maxDiff 0〜tol 以内)。— `tools\shot_verify.bat`

19 InputField (sub-11〜sub-13)
31. 編集: 文字の挿入・Backspace・Delete・←→・Home・End・キーリピート・Enter で確定・Escape で元に戻る、contentType と文字数上限の規則、256 バイト超過の切り捨て (多バイト文字を途中で切らない)。— sel (Evaluate + Update に合成入力を流して状態を照合)
32. 尾部ゼロ: 編集後の `text` / `originalText` の終端以降が全部 0 (WorldHasher が 256 バイト全部畳むため)。— sel
33. 編集中は Space が文字になり、UINavSubmit / フォーカス移動が起きない。— sel
34. 表示: 文字・キャレット (点滅は tick から決まる)・プレースホルダ・パスワードの '*'・長い文字列で横スクロール。— shot (`--ui-demo`)
35. replay: `--ui-demo-input` の台本に文字入力 (名前欄に打つ・消す・確定) を足し、`ui` ペアが PASS。`--hash-dump` で入力した文字がハッシュ対象に入っていることを確認。— rv
36. マウスでキャレット位置・ドラッグ選択・Shift 選択・Ctrl+A/C/X/V (貼り付けは文字キュー経由で .rep に載る、改行の扱い)、複数行の 2 種の Enter。— sel + 実操作 (Runtime.exe で手で、または合成入力) **(review-1 #1 で追記)** 既定フォントに表が無い構成 (Runtime の `--ui-demo` を `--font-embedded` なしで起動) でも、クリックとドラッグの位置が、キャレットと選択に一致する。Create > UI > Input Field の Text / Placeholder にフォントアセットが入る (プロジェクトにある場合)。font 0 の不一致の構成では WARN が 1 回出る。— 実操作 + sel
37. IME: Runtime.exe (と Editor の GameView) で日本語を入力すると未確定文字がキャレット位置に下線付きで出て、候補窓がキャレットの近くに出て、確定で text に入る。InputField 以外で IME が無効 (WASD がゲームに届く)。— 実操作 (撮影を SELF_EVAL に)。自動検証できないことを明記
38. Create > UI > Input Field で子構成ごと作られ、プレハブ往復で textGraphic / placeholder が再マップされる。— sel

18 イベント配線 (sub-14)
39. ABI v38: スロット 212、`check_rules` 規則 11 が通る、Interop.cs の位置ミラーと一致、旧 GameLogic.dll (v37) はロード拒否。— rules + sel
40. OnClick: `--ui-demo` の配線ボタン (GameLogic のスクリプトが `UI_MESSAGES` で宣言、ハンドラが登録フィールドを増やす) を台本でクリックすると同じ tick に届き、値がハッシュに載って `ui` ペアが PASS。OnValueChanged / OnSubmit / OnEndEdit も 1 本ずつ sel で。— sel + rv
41. Inspector: 呼び先のスクリプトの宣言名がコンボに出る、宣言に無い名前に注意アイコン、4 件の上限、Undo。— shot (`--select`)
42. `GetInputText` / `SetInputText` / `UIEditingInput` が GameLogic から使える (sel のスクリプトか一時プローブ)、C# 側は Get と UIEditingInput だけ。— sel

全体 (sub-15)
43. ADR-044、engine_spec (§6.11/6.12 の追記と新節、CLI 一覧、ABI 表、番号の表)、作者向け docs (UI の作り方: 板・Rect Tool・フォントアセット・書式・リッチテキスト・イベント配線・InputField・IME)、`docs/test_checklists.md` の手動確認項目、`AGENTS.md` / `engine_spec.md` の「次の番号」。
44. `Editor.exe --selftest-full` 0 FAIL (既知の別件 FAIL があれば一覧と理由)、`check_rules` 0 error、`shot_verify` (gold0 + `ui_widgets` + `ui_text`)、`replay_verify` PASS、`net_verify` PASS、Debug / Release ビルド 0 警告。
45. 版 0.95.4 (`Project.h` の `kEngineVersion` / `engine_spec.md` 冒頭 / `tools/collab_fixture.ps1` / コミット件名)。

## 6. サブ分割

A (sub-01〜06) と B〜19 (sub-07〜14) は独立。司会は番号順に直列で進めてよい (同じファイル `InspectorWindow.cpp` / `LocalizationTable.inl` / `UILayout.*` を触るので並列はしない)。TypeId を登録するサブ (07 / 11 / 14) は番号順。

| サブ | 題名 | 依存 | 受け入れ条件 (5. の番号) | コミット件名候補 |
|---|---|---|---|---|
| sub-01 | シーンビューの UI 板 (別 RT + 合成 + 深度 + far + トグル + `--scene-view-ui`) | なし | 1〜8 | `M111a: シーンビューにゲーム UI を板で表示 (1 キャンバス単位 = 1 ワールド単位、GameView の縦横比)` |
| sub-02 | 板の枠・クリック選択・巡回・F・ImGuizmo 抑止 | sub-01 | 9〜11 | `M111b: シーンビューの UI 要素の枠とクリック選択` |
| sub-03 | Rect Tool (移動・リサイズ・回転・pivot) + `RectToTransform` | sub-02 | 12〜14 | `M111c: シーンビューの Rect Tool (移動・リサイズ・回転・ピボット)` |
| sub-04 | アンカーの可視化とドラッグ + プリセットの Shift/Alt + Set Native Size | sub-03 | 15〜17 | `M111d: アンカーの三角とドラッグ、プリセットの Shift/Alt、ネイティブサイズ` |
| sub-05 | ナビゲーションの可視化 | sub-02 | 18 | `M111e: UI ナビゲーションの可視化` |
| sub-06 | GameView の解像度プリセット | なし | 19〜20 | `M111f: GameView の解像度プリセット (固定解像度・縦持ち・ユーザー定義)` |
| sub-07 | フォントアセット + UITextStyle + 共通組版 + SDF + テストフォント + fingerprint | なし | 21〜26, 30 | `M111g: フォントアセットと SDF 文字 (UITextStyle、sim と描画の組版を 1 本に)` |
| sub-08 | 太字・字間・行間・縁取り・影 | sub-07 | 21, 24, 27 | `M111h: 文字の太字・字間・行間・縁取り・影` |
| sub-09 | Auto Size + Overflow | sub-08 | 21, 24, 28 | `M111i: 文字の Auto Size と Overflow (切り詰め・末尾の省略記号)` |
| sub-10 | リッチテキスト | sub-09 | 21, 24, 29 | `M111j: リッチテキスト (<color> <b> <size>)` |
| sub-11 | InputField の基本 (キーボード編集・表示・Create メニュー) | sub-07 | 31〜35, 38 | `M111k: InputField (キーボード編集・表示・プレースホルダ・パスワード)` |
| sub-12 | InputField のマウス・選択・クリップボード・複数行 | sub-11 | 36 | `M111l: InputField のマウス選択・クリップボード・複数行` |
| sub-13 | IME (未確定文字・候補窓・有効/無効) | sub-11 | 37 | `M111m: InputField の IME (未確定文字の表示と候補窓)` |
| sub-14 | イベント配線 (UIEvents + Inspector + 発火) + ABI v38 | sub-11 | 39〜42 | `M111n: Inspector で UI イベントを配線 (OnClick など) + ABI v38` |
| sub-15 | 文書・全体検証・版 0.95.4 | sub-01〜14 | 43〜45 | `M111: uGUI の続き — シーンビューでの UI 編集・フォントと SDF・イベント配線・InputField (版 0.95.4)` |
| sub-16 | review-1 の修正 (既定フォントの InputField、IME 中のプレースホルダ、21:9 の表記) | sub-15 | 36, 37, 19 | `M111o: レビュー修正 — InputField にフォントアセットを既定で入れる、IME 変換中のプレースホルダ、21:9 の表記` |

サブごとの影響 (決定性 / ABI / SimSnapshot / replay / ネット fingerprint / golden):

| サブ | 決定性 (sim) | ABI | SimSnapshot | replay | net fingerprint | golden |
|---|---|---|---|---|---|---|
| 01〜05 | 触らない (エディタのみ。`HitTestAll` は sim のファイルに置くが sim からは呼ばない) | 不変 | 不変 | 不変 | 不変 | gold0 不変 |
| 06 | 触らない (GameView の RT 寸法と表示だけ。入力の surf は表示領域のまま) | 不変 | 不変 | 不変 | 不変 | 不変 |
| 07 | Measure の新経路 (UITextStyle を持つ要素だけ) | 不変 | 不変 (新しい型) | 既存ペアは不変 | **値の定義を拡張** (フォントアセットが無ければ同値) | gold0 不変、`ui_text` 新規 |
| 08〜10 | 同上 (計測に太字・字間・行間・size タグ・Auto Size) | 不変 | 不変 | 不変 | 不変 | `ui_text` 更新 |
| 11〜12 | InputField (新しいハッシュ対象) | 不変 | 不変 (新しい型) | `ui` ペアの台本に文字入力を追加 | 不変 | `ui_widgets` 更新 |
| 13 | 触らない (表示専用) | 不変 | 不変 | 不変 | 不変 | 不変 |
| 14 | UIEvents の発火 (メッセージキュー) | **v37 → v38 (209 → 212 + MyeScriptDesc)** | 不変 | `ui` ペアに配線ボタン | 不変 | `ui_widgets` 更新 |
| 15 | — | — | — | 全ペア | — | 全部 |

## 7. 未決事項・リスク

- R1 (sub-01): UIRenderer は RTV を受けて内部で viewport / scissor を全面に設定するはず。板 RT を 2 倍で描くとき、クリップのシザー (画面 px) が RT の画素で正しく出るか (`canvasScale` の扱い) — coder が `--ui-demo` の ScrollView のクリップで確認。
- R2 (sub-02): 3D 物体との手前比較に PickingPass の深度を読む必要がある (今は ID だけ 1 画素読む)。読み戻しの増分は 1 画素なので許容。
- R3 (sub-07): SDF アトラスの生成時間 (日本語の初出文字が多いフレームの引っかかり)。オンデマンド焼きの 1 フレームあたりの上限 (例 64 グリフ、残りは次フレーム = その間は旧アトラス / '?' ではなく描かない) を coder が計測して決める。決めた値を spec の変更履歴へ。→ **決着 (sub-07 round 1)**: 1 フレームの上限は 24 グリフ。加えて、シーンを読み込んだときに、その World にある書式付きの文字をすべて上限なしで先に焼く (sub-08 の冒頭で入れる)。
- R4 (sub-07): 組版関数をフレームごとに呼ぶコスト。4.4 の 3 倍以内に収まらなければメモ (文字列 + 書式 + 幅のキー、entity.index 添字) を足す。
- R5 (sub-11): 文字キューは 1 tick 8 文字 (`Input.h:85-93`)。貼り付け (sub-12) で 255 バイトを積んだとき、キューが溢れずに後続 tick へ持ち越されるか (`ConsumeChars(n)` の挙動) を coder が確認。溢れるなら Platform 側のキューを広げる (InputSnapshot は変えない)。
- R6 (sub-13): エディタの GameView では ImGui の Win32 バックエンドが IME を扱う。ゲームの InputField 編集中に ImGui 側が IME を奪わないか。奪うなら「GameView にフォーカスがある間は ImGui の IME 位置更新を止める」等の調停が要る。
- R7 (sub-14): 宣言名の表 (`messageNames`) をホットリロードで再バインドすること (`kernelNames` と同じ扱い)。
- R9 (sub-13 で判明、M111 以前からの挙動): エディタで ImGui の入力欄に文字を打っている間も、ゲームの sim にはキーのエッジ (Ctrl+A / Delete / 矢印など) が届く。編集中の GameView の InputField が巻き込まれて書き換わる。
  - 原因: GameOwnsKeyboard は、貼り付け / IME の門にしか使っていない。
  - 対処: M111 では直さず、別件にする。[ユーザーに聞ける]
  - sub-15 の作者向け docs の「既知の制限」に書く。
- R10 (review-1 #1): 既定フォントに表が無い構成で、font 0 の InputField のクリックがずれる。D28 で、作る経路の既定値と WARN で抑える。利用者が font 0 に戻した欄では、WARN と Inspector の注意で知らせるだけで、ずれは残る (既知の制限として docs に書く)。
- R11 (sub-16 で判明、M111g からの既存の挙動): `AssetDatabase::GuidForPath(createIfMissing)` は、ファイルの有無を見ずにパスを登録する。
  - フォントの無いプロジェクトで `--ui-demo` を開いた後に Create > UI > Input Field を使うと、FirstGuidOfType が実在しないテストフォントを返しうる。
  - その場合は、既定フォントに倒れて `font asset ... could not be read` の WARN が出る。
  - 通常の利用では起きないので、別件とする。
- R8: 番号の先取り — 別ブランチが先に master へ入れば TypeId / ABI / ADR は着手時の末尾から振り直す。

## 8. 変更履歴

(確定後の変更のみ)

- 2026-12-13 sub-01 round 1 (coder SELF_EVAL Q1/Q4): (1) sub-01 受け入れ条件 5 の「4:3 で 1440x1080」は planner の誤記。Expand (s = min) では 4:3 のキャンバスは 1920x1440 — spec 5. の 5 と sub-01 を訂正。(2) 4.1 A1 に「グリッドは板の下」を追加 (coder の Q4。グリッドが不透明な UI の上に線で乗ると、板が GameView と同じ見た目にならない = 4.3 の要求に反するため)。sub-01 に受け入れ条件 9 を追加。(3) R1 (2 倍 RT のクリップ) を sub-01 の受け入れ条件 10 として明示 (round 1 で未確認だったため)。
- 2026-12-13 sub-01 round 2 (coder SELF_EVAL の質問): 板用 RT の長辺の上限を 4096 → **8192** に変更 (2 倍・等倍とも)。理由: 4096 だと、GameView が 16:9 より少しでも横長 (既定の 1600x900 の窓で板のキャンバスは 2069x1080 を実測) になると 2 倍が使えない。拡大して UI を編集するという主な使い方で、常に等倍 (ぼやけ) になる。8192 は D3D11 の 2D テクスチャの上限 16384 の内側。VRAM は 4138x2160 RGBA8 + ミップで約 48 MB (エディタのみ、板を描くときだけ) で許容。却下: 整数でない倍率 (キャンバスと RT の比が整数でなくなり、round 2 で確かめたクリップと 9-slice の位置の保証が崩れる)、現状維持 (主な使い方で効かない)。適用は sub-02 の冒頭 (sub-01 は OK、定数 1 つの変更)。ヒステリシス (1.5 / 1.3) を spec 4.1 に明記。
- 2026-12-13 sub-02 round 1 (coder の差分): ImGuizmo を出さない「UI ノード」の定義を、OR から AND (「UI コンポーネントを持つ」かつ「IsUiOnlyEntity」) に訂正した。OR では Transform だけの空オブジェクトも IsUiOnlyEntity が真になり、W/E/R が消えてしまう (sub-02 の記述は planner の誤り)。あわせて、板のクリックで UI が勝つときに部位ボリューム (Parts) との深度は比べない、を記録した。D8 の対象はメッシュだけ。部位ボリュームが板の手前にある配置は稀なので後回しにする。
- 2026-12-13 sub-03 round 1 (coder の Q1 / Q2 と差分): (1) 位置が駆動される要素はハンドルを一切出さない (coder の単純化を受け入れた。Unity の Layout Group も位置とサイズを駆動するので、そこを手で動かしても次のレイアウトで戻る)。(2) Ctrl の移動の刻みは 1 キャンバス単位に固定する。spec の「既存のスナップ設定に従う」はワールドの m 単位の設定 (0.5) を UI に当てはめることになり、意味が合わない (planner の誤り)。(3) Alt + 押下がハンドルの上なら Rect Tool を優先する。押した瞬間の Alt を無視すると対称リサイズが Unity の手順でできないため。(4) 点線は画面 px で固定の周期にする。(2)〜(4) は sub-04 の冒頭 (やること 0.) で適用する。
- 2026-12-13 sub-04 round 1 (coder の申し送り (f) と Q1 / Q2): (1) Inspector のプリセットで保つ矩形を、基準解像度の固定値ではなく板と同じキャンバス (GameView の縦横比) で解くことにした。既定の 1600x900 の窓は板が 2069x1080 なので、伸縮要素を固定アンカーへ変えると、GameView 上で要素が跳ぶ (「矩形を保つ」という目的に反する)。(2) アンカーの三角を個別に掴めるようにした。sub-04 の「1 点に集まっていればまとめて動かす」は spec 4.1 A3 の「中央を掴むと全体」と食い違っており、これでは一致アンカーをシーンビューで割れない。Unity の手順 (三角を引いて伸縮にする) に合わせた (planner の記述の誤り)。(3) Shift は「辺がアンカーと同じ距離だけ動く」とする (coder の解釈を採用。Unity のマニュアルの「対応する角がアンカーと一緒に動く」と一致する)。
- 2026-12-13 sub-07 round 1 (coder の質問「焼きの引っかかり」): SDF の焼き方を決めた。
  - 実測: 1 フレームの上限 24 グリフで、Release は 12〜25 ms/フレーム、Debug は最大 64 ms/フレーム。日本語 101 グリフが全部出るまで 5 フレームかかり、その間は文字が欠ける。
  - 決定 1: シーンを読み込んだ (World が入れ替わった) ときに、UITextStyle を持つ要素の文字 (UIElement.text とボタンのラベル) を、上限なしでその場で全部焼く。
  - 決定 2: 以後、スクリプトが書き換えるなどして新しく現れた文字だけを、1 フレーム 24 グリフの上限で焼く。
  - 理由: タイトル画面などの最初の数フレームで文字が欠けて現れるのは、見た目の質として許せない (ユーザーの方針)。読み込み中の一度きりの待ちなら、ゲーム中のヒッチにはならない。
  - 却下した案: 上限を下げるだけ (欠けるフレームが増える) / 毎フレーム全部焼く (Debug で 64 ms を超えるヒッチがゲーム中にも出る) / 時間で区切る上限 (撮影ごとに焼ける数が変わり、golden が決定的でなくなる)。
  - 適用: sub-08 のやること 0.。sub-07 は OK とし、ほかの判断はそのまま。
- 2026-12-13 sub-08 round 1 (coder の逸脱と質問):
  - 内蔵 8x8 の太字: 送り幅とずらし量を、仕様の「+1 グリフ px」から行高の 5/100 (全フォント共通) に改めた。sim の計測は描画のフラグ (`--font-embedded`) を知ってはならない。フォントごとに増分を変えると、sim と描画の一致が崩れる (spec の誤り)。
  - 縁取り・影の α に要素の α を掛ける判断を、仕様として採った。
  - Debug での先焼き (106 グリフで約 440 ms) は、読み込み時の一度きりなので許容する。
- 2026-12-13 sub-09 round 1 (coder の逸脱と質問):
  - Overflow の切り詰めで「最低 1 行は描く」を採った。仕様は 0 行もありうる書き方だったが、文字が丸ごと消えると原因に気付きにくい (観測可能性)。Unity の旧 Text は消す側 (issue 628833、By Design) なので、Unity とは違う選択になる。[ユーザーに聞ける]
  - 「…」が入らない行は空にする。矩形が 0 以下のときの Auto Size は最小倍率。距離スケールを min / max にも掛ける。いずれも未規定の穴を、coder の解釈で埋めたものとして承認した。
  - Auto Size の wrap ありで +0.01 が保証できない点を、4.1 B に明記した。
  - 先焼きの 2 回目以降は、Release で 0.004〜0.008 ms。変更不要と決着した (sub-08 からの持ち越しは閉じる)。
- 2026-12-13 sub-10 round 1 (coder の追加と質問):
  - 色名の値を、記憶による「TMP に合わせる」から、公式に値が載っている Unity uGUI の表へ変えた。coder の値が uGUI の表と一致していたので、追認した。
  - 次の 5 点は、coder の解釈を追認して 4.1 B に明記した。
    - `<size=N>` の比としての持ち方
    - 対応の無い閉じタグは文字で出す
    - 深さ 16
    - `<color>` の α に要素の α を掛ける
    - 行間の下限
- 2026-12-13 sub-11 round 1 (coder の追加と質問):
  - InputField の細目を 4.1 19 に明記した。点滅の位相 (idleTicks)、255 バイト、開始 tick、確定キー、Escape 優先、Home/End、既定の色を、coder の解釈どおりに追認した。
  - 「0.5 秒周期」の曖昧さを解消した。
  - 既定の色を uGUI のソースで裏取りした (caret / selection は一致)。caretWidth を 2 にした理由を残した。
  - `--ui-demo-input` の台本の kPeriod を 490 → 570 に延ばしたことを承認した。kStart 30 + 570 = 600 tick で 1 周が収まり、既存の手の tick は変わらない。
- 2026-12-13 sub-12 round 1 (planner の穴 + coder の逸脱):
  - [穴] 貼り付けに門が無かった (D25 は経路だけを決めていた)。InputSnapshot は .rep とネットに丸ごと載るので、入力欄の無いゲームで Ctrl + V を押すとクリップボードが外へ出る。
    - 「前フレーム末に編集中の InputField がある」ことを門に加えた (REWORK の must)。
    - 信号は sub-13 の IME の有効 / 無効と共用する。
  - [逸脱を追認] コピーは、sim の値を ctx.uiClipboardOut 経由で渡す。GameOwnsKeyboard を新設した。改行・パスワード・↑↓・Shift + クリック・折り返し境界の細目を 4.1 19 に明記した。
- 2026-12-13 sub-12 round 2: 貼り付けの門の信号名を `Input::TextInputActive` と記録した。sub-13 の IME もこれを読む。
- 2026-12-13 sub-13 round 1:
  - IME の細目を 4.1 19 に明記した。次はすべて追認した。
    - 有効条件を広げたこと (ImGui の欄を壊さないため)
    - ImGuiSetGameOwnsIme、imeTarget
    - 選択の置き換え表示、パスワード欄の '*'
    - 文節ごとの強調はしない、全 contentType で有効 (uGUI の出典付き)
  - R9 (エディタで ImGui に打っている間もゲームへキーが届く) を別件として登録した。
  - 後回しに 2 件を足した。
- 2026-12-13 sub-14 round 1:
  - イベント配線の細目を 4.1 18 に明記した: 発火順、×/+ の挙動、API の戻り値、WARN の抑止条件。
  - WARN の抑止は、coder の「C# ホストが Ready なら出さない」を狭めて、呼び先単位にした。sub-15 のやること 0. で直す。
  - 複数の欄が同じ tick に確定する件は、起こらない (編集はフォーカスの 1 欄だけ) として、配列にしない。
- 2026-12-13 sub-15 round 1:
  - sub-15 のやること 8 (最終の通し確認) は、reviewer の実走 (4 軸の評価) へ移した。
    - 部品ごとの実ウィンドウ確認は、sub-01〜14 で済んでいる。
      - 板・選択・Rect Tool・アンカー・ナビ・GameView のプリセット: 各サブの撮影
      - InputField のドラッグ・Ctrl+C/X/V・パスワード: sub-12 の実ウィンドウ
      - IME: sub-13 の Runtime と GameView
      - 配線: sub-14 の replay と hash-dump
    - 通しで 1 本にまとめるのは、reviewer の確認と重なるため。
  - Release ビルドの 0 警告: replay_verify の中の Release ビルドで、変更した翻訳単位 (Project.h の変更で広く再コンパイル) に警告が無かったことで代える。変更の無い翻訳単位は sub-01〜14 で 0 警告を確認済み。既知の別件 C4244 (M107d) は除く。
  - ci.yml の `MYE_SHOT_SKIP_UI_TEXT` は、説明だけで env は立てない。CI のランナーで ui_text が割れたときに立てる。
  - modalsynth の FAIL は、M109 の台帳で「既存の FAIL」と決着している。それを根拠にして、M111 着手前の HEAD での再実測は求めない。
- 2026-12-13 review round 1 (REVIEW_RESPONSE):
  - #1 [major] を仕様の穴として認めた。spec の「既存の WARN」は実態と違い、受け入れ条件 36 は既定の構成を含んでいなかった。
    - 案 D を採った (D28)。InputField を作る経路でフォントアセットを入れ、font 0 の不一致の構成では WARN と Inspector の注意を出す。
    - 4.1 の送り幅の節を訂正し、受け入れ条件 36 に追記し、R10 を登録した。[ユーザーに聞ける] Q11。
    - 参考: TMP の Default Font Asset は「新しいテキストオブジェクトを作るときに使う既定のフォント」(https://docs.unity3d.com/Packages/com.unity.textmeshpro@4.0/manual/Settings.html)。
  - #2 [minor] と #3 [minor] は coder 宛て。仕様側に問題は無い。
    - #2: 4.1 19 の IME は「未確定をキャレット位置に差し込んで見せる」とあるので、プレースホルダを隠すのは当然。uGUI も、文字か未確定があれば placeholder を出さない。
    - #3: A7 に「2560x1080 (21:9)」と書いてある。
    - 3 件をまとめて sub-16 にした。
- 2026-12-13 sub-16 round 1:
  - WARN と Inspector の注意の対象は font == 0 だけ、のまま。解決できない font は、既存の WARN に任せる。
  - R11 (未実在のパスの登録) を別件として登録した。
