# ADR-044: uGUI の続き — シーンビューでの UI 編集、SDF 文字と共通組版、イベント配線、InputField

- 状態: 実装済み (M111a〜n、2026-12-13)。実ウィンドウでの手動確認は [docs/test_checklists.md](../test_checklists.md) の「M111」
- 関連: [ADR-043](ADR-043-look-window.md) (ルック窓。板の合成は同じ描画境界に置く)、M75 (UI の土台、`plans/m75-ugui.md`)、M93e (`SendScriptMessage`、ABI v33)。仕様の細目は [engine_spec.md](../../engine_spec.md) §6.17 と §9.5、作者向けは [docs/ui-authoring.md](../ui-authoring.md)
- 番号: TypeId 103 (`UITextStyle`、NoHash + UiAux) / 104 (`UIInputField`、ハッシュ対象 + UiAux) / 105 (`UIEvents`、NoHash + UiAux)。`kSimSnapshotVersion` は **82 のまま** (新しい型は持つ物が無ければ 1 バイトも増えない)。`kReplayFileVersion` 9 / `kNetProtoVersion` 6 は不変 (`InputSnapshot` を変えていない)。`MYE_API_VERSION` は **38 = 212 スロット** (209 から 3 本)。check_rules の規則は増えていない (規則 11 の表に `38 = 212`)

## 背景

M75 までの UI は、シーンビューに映らず (GameView と Runtime だけが描く)、文字は 1 書体・ビットマップ・固定の太さ、入力欄が無く、ボタンは「スクリプトが `UIButtonState` をポーリングする」だけだった。
達成したいのは、UI を **3D と同じ画面で直接触って作れる** こと (板・Rect Tool・アンカー)、**TextMeshPro 相当の文字** (フォント指定・縁取り・影・Auto Size・Overflow・リッチテキスト・SDF)、**Inspector で結ぶイベント**、**InputField (IME・クリップボード込み)**。
どれも「同じ条件から同じ結果」(sim の決定性、`.rep`、ネット) と「既存の絵を 1 ビットも変えない」(`ui_probe` など golden 4 枚が maxDiff 0) を守ったまま入れる必要があった。

## 決定

1. **シーンビューには UI を「板」として別 RT に描いて合成する。**
   - 板 = 既定キャンバス寸法の長方形。ワールドの XY 平面、左下が原点、1 キャンバス単位 = 1 ワールド単位。縦横比は GameView が最後に描いた RT に合わせる (未描画なら基準解像度)。
   - UI は板用 RT に、GameView と同じ `UIRenderer::Render` で描き (同じ World / `UIInteractionState`)、`UiBoardPass` (`src/Engine/Renderer/Passes/`) がシーンビューの `rt_` へ四角形 1 枚で合成する (事前乗算の over、深度は LESS_EQUAL・書き込みなし)。これで GameView と画素が一致し (不透明パネルの中央で 0 差)、3D の物が板を隠す / 板に隠れる。
   - 板の RT は等倍と 2 倍を、画面上の大きさ 1.5 画素超 / 1.3 画素未満のヒステリシスで切り替える。長辺は 8192 まで。
   - 却下: **UI の頂点をワールド空間へ直接射影して 3D パスで描く** — ワールド追従 UI・クリップ (ScrollRect のシザー)・9-slice・SDF の画面空間微分がすべて GameView と別経路になり、見た目が一致する保証が消える。板なら描画コードは 1 本のまま。
   - 却下: 板を毎フレーム GameView の RT から複製する — GameView が背面のとき (タブ) に板が止まる。
2. **UI ノードが主選択のときは、使う道具に依らず Rect Tool を出す。** T キーなどの専用道具は作らない (Unity の Rect Tool は 2D 専用の道具だが、このエンジンでは UI ノードにギズモ (W/E/R) を出さないので、道具の切替が要らない)。ワールド追従 UI (3D 物体に付いた UIElement) は従来どおり物として動かす。
   - 逆算の正本は純関数 `uilayout::RectToTransform` (`RectFromTransform` と往復が 1e-3 以内)。ドラッグはすべて「レイ → 板の交点 → キャンバス座標 → 親矩形のローカル」で RectTransform を書き、Undo は押下〜離しで 1 件。
3. **アンカープリセットは矩形を保つ (動作変更)。** 修飾なし = 解決済み矩形を保つ、Shift = pivot も、Alt = 位置も。旧動作 (アンカーの数値だけ書き換えて要素が飛ぶ) を残すスイッチは作らない — 飛ぶ動作を期待した手順は無く、Unity と同じ挙動の方が学習コストが低い。矩形は **板と同じキャンバス** で解く (基準解像度の固定値だと GameView が 16:9 でないとき押した瞬間に跳ぶ)。外部プロジェクトへの影響は [docs/dogfooding.md](../dogfooding.md) #21。
4. **フォントアセットの送り幅は、ファイルから整数で導く。** `.ttf` / `.ttc` を `AssetType::Font` にし、`stbtt_GetCodepointHMetrics` の整数値から `ceil(adv × 1000 / (asc − desc + gap))` を、コードポイントごとに必要時に計算してメモする。これは既存の cook (`--cook-font-metrics`) と同じ式で、selftest で全コードポイントの一致を確かめている。
   - 却下: 書体ごとに表ファイル (`fontmetrics`) を事前に焼く — 作者が書体を足すたびに焼き直しが要り、表と TTF が食い違う余地ができる。導出なら TTF が正本。
   - ネットの `fontMetricsHash` には、assets 以下のフォントアセットを **パスの正規化キーの昇順で並べた (パス, バイト列) の FNV** を畳み込む (フォントアセットが無いプロジェクトでは値が変わらない)。フォントが違えば sim の計測が違うので、参加時に不一致を弾く。
5. **sim と描画の組版を 1 本にした (`uitext::` の組版関数)。** 入力 = UTF-8・書式・矩形・送り幅の出どころ、出力 = 行ごとのグリフ列と全体寸法。sim の `Measure` (Layout Group の preferred) と描画 (`UIRenderer`) が同じ関数・同じ整数の送り幅を呼ぶので、Auto Size・Overflow・リッチテキスト・InputField のキャレット位置が、箱と文字でずれない。
   - **既定フォントだけ非対称が残る**: 既定フォントは sim が `ActiveFontMetrics()` の表で測り、描画が実グリフ (システムフォント等) の送り幅を使う場合がある (M75d から続く差)。新経路でもこの差は消せない — sim が描画のフォントを知る (= 描画の状態が sim に入る) のは決定性に反する。フォントアセットを指定した要素は両方が導出表を使うので差が無い。
   - **InputField はこの非対称でクリック位置がずれる** (review-1 #1)。そこで InputField を **作る経路は必ずフォントアセットを入れる** (D28): `--ui-demo` の 3 欄はテストフォント (`assets/ui/fonts/MPLUS1p-Regular.ttf`)、Create > UI > Input Field はプロジェクトのフォントアセットのうち正規化パスの昇順の先頭 (無ければ 0)。font 0 のまま表なし・TTF の既定フォントで描かれた欄には、描画側が要素ごとにセッションで 1 回 WARN を出し (`uitext::InputFieldAdvanceMismatch`)、Inspector (UIInputField) に黄色の注意を出す。sim は変えない。
   - 却下: 既定フォントの表 (`.fontmetrics.json`) とフォントの同梱 (案 A) — 配布サイズとライセンスの確認が要る。InputField だけ sim の固定メトリクスで描く (案 B) — その欄だけ字間が不自然になる。プロジェクト設定としての「既定フォントアセット」(TMP Settings 相当) — 必要になるまで後回し。
6. **旧経路を残し、`UITextStyle` を持つ要素だけ新経路にする。** `UITextStyle` を持たない要素の描画・計測は 1 ビットも変えない (golden `ui_probe` / `ui_probe_720p` / `ui_probe_16x10` / `flow_title` が tol 0 で一致)。
   - 却下: `UIElement` へ書式を追記する — `UIElement` は NoHash だが、サイズを変えると SimSnapshot の World 節が古い blob を拒むので版を上げる慣例になる。新コンポーネントなら持たない要素は 1 バイトも増えない。
   - 却下: 全部を新経路へ移す — 既存の全 golden が動き、「既存の絵は変えない」を守れない。
7. **SDF とビットマップの効果は作り分ける。**
   - SDF (フォントごとの R8 アトラス、`stbtt_GetCodepointSDF` 系を CPU で焼く、シェーダは `assets/shaders/ui_sdf.hlsl`): 縁取り・影・太字を 1 回の描画で出す。画面空間微分で縁の幅を決めるので、どの倍率でも滑らか。
   - 内蔵 8x8 (`--font-embedded` の既定フォント) はビットマップのまま: 縁取り = 8 方向の複写、影 = 1 枚の複写、太字 = 横ずらしの重ね描き。太字の送り幅の増分とずらし量は **全フォント共通の行高の 5/100** (sim が描画のフラグを知ってはならないので、フォントごとに変えられない)。
   - 焼きは、シーンを読み込んだときに World 内の書式付き文字を上限なしで先に焼き、以後の新しい文字だけを 1 フレーム 24 グリフに制限する (タイトル画面の最初の数フレームで文字が欠けるのは見た目の質として許せないため)。
8. **イベント配線は「エンジンが積むスクリプトメッセージ」にする。** `UIEvents` (最大 4 件 × イベント種類 / 呼び先 / メッセージ名 / 整数引数) の発火を、既存の `SendScriptMessage` と同じキューへ積み、同じ tick のスクリプト Update の直後の配達点で `onMessage` へ届ける (C++ → C# の順は既存の規則のまま)。呼び先の候補のために `UI_MESSAGES(T, "名前", ...)` で受け付ける名前を宣言する (`COMPUTE_KERNELS` と同じ保留表。`MyeScriptDesc` 末尾の `messageNameCount` / `messageNames`)。**配達は宣言の有無に依らない**。
   - 却下: **関数ポインタ表** (Unity の UnityEvent 型) — 配達・順序・C# への橋を二重に作ることになる。名前ハッシュ + 整数のメッセージなら、sim の決定性・`.rep`・C# 受信が既存のまま使える。
   - 却下: 動的引数 (Unity の Dynamic float 等) — 固定の整数引数 1 つで足りる要望しか無く、可変長の値は NoHash 配列の置き場が要る。
   - 受け手が無い配線の WARN は、エディタで 1 要素 1 回だけ。呼び先に C# のスクリプトが付いていれば出さない (C# の `OnMessage` の有無は見えないので、偽陽性を避ける。Inspector の注意アイコンと同じ呼び先単位の判定)。
9. **InputField の表示は描画の上書きにする。** M75g の Dropdown と同じく、`UIElement.text` へは書かず (`UIInputField.text` が正本)、描画が `text` を組版して textGraphic の位置へ重ねる。エディタで `UIElement.text` を編集しても、再生しなくても追従する。キャレットの点滅は `idleTicks` (ハッシュ対象、60 で循環) から導く = スクショが決定的。
   - 却下: M75 計画の「textGraphic の `UIElement.text` へ毎 tick ミラー」— sim が NoHash の要素へ書く経路ができ、スナップショットの往復でミラーの有無が問題になる。
10. **クリップボードと IME は sim の外に置く。** sim が外部の値 (OS のクリップボード、IME の未確定文字列) を読むと、`.rep` で再現できない。
    - 貼り付け = Platform が Ctrl+V の `WM_CHAR` (0x16) でクリップボードを読み、**文字キューへ積む** (= 打鍵と同じ経路で `InputSnapshot` → `.rep` に載る)。`InputSnapshot` の型は変えない。読む門は「前フレーム末に編集中の InputField がある」かつ「ゲームがキーボードを持つ」(入力欄の無いゲームで Ctrl+V を押すだけで、クリップボードが `.rep` とネットへ流れるのを防ぐ)。
    - コピー = sim が tick 内で `TickEvents::clipboardOut` → `EngineContext::uiClipboardOut` へ渡し、EngineLoop がフレーム末に書く (出力。sim は読まない)。却下: EngineLoop が World の選択を直接読む — フレーム内に複数 tick があると壊れ、パスワードの判定が 2 か所になる。
    - IME の未確定文字列は Platform が保持して **表示専用**に差し込む (`text` は変えない、sim に入らない)。確定文字は既存の `WM_CHAR` 経路 = `.rep` に載る。
11. **ABI v38 の線引き (3 スロットだけ、C# の Set を閉じる)。** `GetInputText` / `SetInputText` / `UIEditingInput` と `MyeScriptDesc` 末尾のメッセージ名表。1 マイルストーン 1 回の bump。C# のラッパーは Get と `UIEditingInput` だけで、`SetInputText` (ハッシュ対象への書き込み) は C# レーンに出さない (NoHash レーンの規則、engine_spec §6.12 の方針)。
    - 却下: M75 計画の 12 本 (Toggle / Slider / Dropdown の Get/Set を含む) — 今回の依頼は InputField とイベント配線だけ。

## 結果

- 追加した型は TypeId 103〜105 の 3 つ。持たない要素・シーンは 1 ビットも変わらない (golden 4 枚 tol 0、`replay_verify` 全ペア PASS、SimSnapshot v82 のまま)。
- `UITextStyle` を持つ要素の sim と描画は同じ組版関数。既定フォントの非対称 (5) だけが残る。
- エディタは UI を直接編集できる。ただしシーンビューの板は **エディタ専用** (Runtime は描かない)。
- 外部プロジェクトは ABI v38 のため Rebuild Scripts が要る (v37 の `GameLogic.dll` はロード拒否)。

## 既知の制限

- **R9 (M111 以前からの挙動)**: エディタで ImGui の入力欄に打っている間も、ゲームの sim にキーのエッジ (Ctrl+A / Delete / 矢印) が届く。編集中の GameView の InputField が巻き込まれて書き換わる。`GameOwnsKeyboard` は貼り付けと IME の門にしか使っていない。別件として登録した。
- **R10 (review-1 #1)**: 既定フォントに表が無く TTF で描く構成 (リポジトリの既定。Runtime の `--font-embedded` なし) で、InputField の Text / Placeholder の `UITextStyle.font` を **0 に戻した欄** は、マウスのクリック・ドラッグ位置が描画された字とずれる (欄の左端から離れるほど大きい)。WARN と Inspector の注意で知らせるだけで、ずれは残る。対処は Text と Placeholder にフォントアセットを指定すること。
- ゲームが **入力欄なしで IME を要求する API** は無い (自前のチャット欄など)。IME の文節ごとの強調表示も無い (下線は未確定の全体に 1 本)。
- IME はすべての `contentType` で有効 (uGUI も同じ)。整数欄で確定した全角文字は、受理の規則で捨てられる。
- Overflow の切り詰めは、枠が 1 行未満でも先頭の 1 行は描く (Unity の旧 Text は消す。文字が丸ごと消えると原因に気付きにくいため採らなかった)。
- 折り返しの行末の境界は、次の行の頭と同じ添字になる (Unity は行末側)。
- Rect Tool は主選択だけ (複数選択の同時編集は後回し)。カーニング、フォールバックフォント、`<i>` `<u>` 等のタグ、サロゲートペア (絵文字) の入力は未対応。
