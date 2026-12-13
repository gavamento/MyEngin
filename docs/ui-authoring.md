# UI の作り方 (作者向け)

M111 で入った UI の編集・文字・イベント・InputField の使い方。仕様は [engine_spec.md](../engine_spec.md) §6.11 / §6.12 / §6.17 / §9.5、判断の理由は [ADR-044](adr/ADR-044-ugui-editing-text-events.md)、手動確認は [docs/test_checklists.md](test_checklists.md) の「M111」。
既存の UI (Canvas・Layout・Toggle・Slider など) は M70 / M75 の節を参照。

## 1. シーンビューで UI を編集する

### 1.1 板

- シーンビューのツールバーの **UI** を ON にすると、ゲーム UI が **板** として映る (既定 ON、設定は保存される)。
  - 板はワールドの XY 平面、**左下が原点**、1 キャンバス単位 = 1 ワールド単位。3D の物は板の手前なら板を隠し、奥なら板に隠れる。
  - 板の縦横比は GameView が最後に描いた比率に合わせる (GameView を一度も出していなければ基準解像度)。GameView を 4:3 にすれば板も 4:3。
  - 板の外枠は細い白線。UI が 1 つも無いシーンでは何も描かない。
- **2D モード** (ツールバーの 2D) なら板を真正面から見られる。起動時に `Editor.exe --scene-view-ui` を付けると、Scene タブが前面・2D・板全体が収まる状態で始まる。
- 板は **エディタ専用**。Runtime の絵は GameView と同じ UI 描画なので、板の見た目 = ゲームの見た目。

### 1.2 選択

- 板の上をクリックすると、その位置で一番手前に描かれている UI 要素が選ばれる (Hierarchy と Inspector が追従する)。同じ位置を続けてクリックすると奥へ巡回する。Ctrl + クリックで追加 / 解除。
- 板の手前にある 3D の物をクリックすれば、3D の物が選ばれる。
- 選択中の要素には橙の枠 (主選択は 2 px、ほかは 1 px)。**F** でその矩形が画面に収まるようにカメラを置く。
- 画面 UI の要素には W / E / R のギズモを出さない (Rect Tool が代わる)。3D の物に付いたワールド追従の UI は、物として動かすのでギズモが出る。

### 1.3 Rect Tool (移動・リサイズ・回転・pivot)

UI の要素を主選択にすると、道具の切替なしで次が出る。

| 操作 | 方法 |
|---|---|
| 移動 | 矩形の中をドラッグ (Ctrl で 1 キャンバス単位刻み) |
| リサイズ | 4 隅 / 4 辺のハンドルをドラッグ。**Shift** (隅) = 縦横比を保つ、**Alt** = pivot を中心に対称 |
| 回転 | 角の外側 (画面上 8〜20 px) をドラッグ。Ctrl で 15 度刻み |
| pivot | 青い輪をドラッグ (矩形は動かない) |
| 取り消し | ドラッグ中に Escape。1 回のドラッグ = Undo 1 件 |

- Alt を押しながらハンドルの上を押すと、3D のオービットより Rect Tool が優先される (対称リサイズ)。ハンドルの外では今までどおりオービット。
- **レイアウトが決めている軸はハンドルが出ない**。Layout Group の子・Slider / Scrollbar / ScrollRect の配下 (位置が駆動される要素) はハンドルを一切出さず、枠は点線になる (ホバーで「レイアウトが決めています」)。Content Size Fitter などでサイズだけが駆動される軸は、その軸のハンドルだけ出ない。Canvas を持つ要素にもハンドルは無い。
- 書き込み先は RectTransform (anchoredPosition / sizeDelta / pivot / rotation)。アンカーが伸縮のときは、ドラッグで余白 (offset) が変わる。

### 1.4 アンカー

- 主選択の要素のアンカーが、親の矩形の上に **4 つの三角** で出る。
- 三角のドラッグで、そのアンカー成分が動く。**矩形は保たれる** (要素は動かない)。**Shift** を押すと、矩形の対応する辺がアンカーと同じ距離だけ動く (余白を保つ)。
- 三角は 1 点に集まっていても個別に掴める (掴むとアンカーが割れて伸縮になる)。集まった点の中心を掴むと、全体が動く。
- 親の 0 / 0.5 / 1、兄弟のアンカー、自分の辺へ画面上 6 px 以内で吸着する。Ctrl を押している間は吸着しない。ドラッグ中は値が「x 0.25 / y 0.50」で出る。

### 1.5 アンカープリセット (修飾キー)

Inspector の RectTransform の 4x4 のプリセットは、**矩形を保つ** (押しても要素が飛ばない)。

| 押し方 | 結果 |
|---|---|
| クリック | アンカーだけ変える。解決済みの矩形は保つ |
| Shift + クリック | pivot もプリセットの点にする (伸縮の軸は 0.5)。矩形は保つ |
| Alt + クリック | 位置もプリセットへ。固定軸は anchoredPosition 0、伸縮軸は端の余白 0 |
| Shift + Alt | 両方 |

- 矩形は **板と同じキャンバス** (GameView の縦横比) で解く。GameView が 16:9 でないとき、伸縮要素の押した瞬間の跳びを避けるため。
- 1 クリック = Undo 1 件。複数選択は全部に同じ規則。
- 旧動作 (アンカーの数値だけ変わる) を前提にした手順は見直すこと: [docs/dogfooding.md](dogfooding.md) #21。

### 1.6 ネイティブサイズ

UIElement (種類 0 = 画像) の Inspector の「ネイティブサイズ」ボタン: RectTransform が無ければ足し、`anchorMax = anchorMin`、`sizeDelta = (テクスチャの幅, 高さ)` にする (anchoredPosition と pivot はそのまま)。テクスチャが無い・読み込み中・レイアウトに駆動される要素は無効表示 (ツールチップに理由)。

### 1.7 ナビゲーションの可視化

Selectable の Inspector の「ナビゲーションを表示」、またはシーンビューのツールバーの **Nav** (同じ値。保存される、既定 OFF)。ON の板の上に、フォーカスが移る向き (上下左右) の矢印が **黄** で出る。行き先は sim の `FindNextFocus` と同じ答え。A→B と B→A が両方あれば少しずらして描く。

### 1.8 GameView の解像度

GameView のタイトル行の解像度メニュー: Free / 比率 (16:9, 16:10, 4:3, 1:1, 21:9, 9:16) / 固定解像度 (1280x720 から 3840x2160、2560x1080、縦持ち 1080x1920、1170x2532) / ユーザー定義 (追加・削除)。選択は保存される。
- 比率: 表示領域に縦横比を合わせて黒帯。固定解像度: RT をその寸法で作り、パネルに縦横比を保って **縮小して** 収める (拡大はしない。右上に「縮小 0.50x」)。
- マウスは表示領域に写るので、縮小表示でもボタンは見た目の位置に反応する。

## 2. 文字

### 2.1 フォントアセット

- `.ttf` / `.ttc` を **assets 以下** に置くと、フォントアセットとして取り込まれる (アセットブラウザの絞り込みに「フォント」)。`.meta` の GUID が参照になる。
- 対応は **glyf アウトラインの TrueType** (CFF の `.otf` は非対応)。フォントに無い文字は `?` で出る。フォールバックフォントは無い。
- **ライセンスは作者の責任**。ゲームに同梱するフォントは、再配布を許す条件 (例: SIL OFL 1.1) のものを選び、ライセンス文 (`OFL.txt`) を同じ場所に置く。エンジンのリポジトリにはテスト用に `assets/ui/fonts/MPLUS1p-Regular.ttf` (OFL 1.1) と `OFL.txt` を置いている。
- フォントを **1 バイトでも変えると** ネットの fingerprint (`fontMetricsHash`) が変わり、バージョンの違うクライアント同士は参加できない。フォントはビルドと一緒に配ること。
- `.gitattributes` で `*.ttf` / `*.ttc` / `*.otf` は binary 扱い。

### 2.2 UITextStyle

UIElement の種類 1 (テキスト) と 2 (ボタンのラベル) に、コンポーネント **UITextStyle** を付けると、書式が効く。**付けない要素は従来の描画のまま** (1 ビットも変わらない)。付けると描画は SDF になる (どの倍率でも縁が滑らか)。

| 項目 | 意味 |
|---|---|
| `font` | フォントアセット (0 = 既定フォント) |
| `bold` | 太字 |
| `characterSpacing` / `lineSpacing` | 字間 / 行間。行高の 1/100 単位 (負値可。行送りは 0 未満にならない) |
| `outline` / `outlineColor` / `outlineWidth` | 縁取り。幅はキャンバス単位 (SDF の余白を超えた分は切れる) |
| `shadow` / `shadowColor` / `shadowOffset` / `shadowSoftness` | 影。オフセットは y 下向き。ぼかしは 0..1 (内蔵 8x8 では無視) |
| `autoSize` / `fontScaleMin` / `fontScaleMax` | 矩形に収まる最大の倍率を選ぶ (0.01 刻み)。収まらなければ最小 |
| `overflow` | 0 はみ出し / 1 切り詰め / 2 末尾「…」(フォントに無ければ "...") |
| `richText` | 既定 ON。OFF ならタグはそのまま文字として出る |

- 描く順は影 → 縁取り → 本体。縁取り・影・`<color>` の α には、要素の色の α が掛かる (フェードで一緒に消える)。
- Overflow の切り詰めは、**枠が 1 行に満たなくても先頭の 1 行は描く** (文字が丸ごと消えて原因が分からなくなるのを避けるため)。Layout Group の preferred は切り詰めない元の寸法 (Auto Size なら `fontScaleMax` で測る)。
- 内蔵 8x8 フォント (`--font-embedded`) は SDF にならず、縁取り = 8 方向の複写、影 = 1 枚の複写、太字 = 横ずらし。ただしフォントアセットを指定した要素は、`--font-embedded` でもそのフォントで描かれる。

### 2.3 リッチテキスト

`richText` が ON の要素の本文 (UIElement の `text`、256 バイトまで。**タグも数える**) で使える。

| タグ | 意味 |
|---|---|
| `<color=#RGB>` `<color=#RRGGBB>` `<color=#RRGGBBAA>` / `</color>` | 色 |
| `<color=名前>` | red FF0000 / green 008000 / blue 0000FF / white / black / yellow FFFF00 / orange FFA500 / purple 800080 / grey 808080 (Unity uGUI の表と同じ値) |
| `<b>` / `</b>` | 太字 |
| `<size=N>` `<size=Npx>` | 行高を N キャンバス単位に (絶対) |
| `<size=N%>` | 今の大きさの N% |
| `<size=+N>` `<size=-N>` | 基準の行高 ± N 単位 (累積しない) |
| `</size>` | 戻す |

- 入れ子はスタック (種類ごとに深さ 16)。閉じ忘れは文末で閉じる。
- **解釈できないタグ (`<戻る`、`a<b`、対応する開きの無い `</b>` など) は、文字としてそのまま出る**。日本語の UI 文字列の `<` を壊さないため。
- Auto Size はタグの size を、基準倍率に対する比として一緒に縮める。

## 3. イベント配線

### 3.1 Inspector で結ぶ

Button / Toggle / Slider / InputField などの要素に **UIEvents** コンポーネントを足す (Add Component)。1 件 = イベントの種類 × 呼び先 × メッセージ名 × 整数引数。**最大 4 件**。

| イベント | 発火 |
|---|---|
| OnClick | クリックされた (泡立ち後の根の要素) |
| OnValueChanged | Toggle / Slider / Scrollbar / ScrollRect / Dropdown / InputField の値が変わった |
| OnSubmit | InputField の確定 (Enter) |
| OnEndEdit | InputField の編集終了 (確定・Escape・フォーカスが移る) |

- 呼び先 = エンティティ参照 (空 = この要素自身)。メッセージ名は直接入力するか、▼ で呼び先のスクリプトが宣言した名前から選ぶ。
- 「+」で最初の空き件に OnClick を足す。「×」は件を空に戻す (詰めない = Undo と発火順が安定)。
- **注意アイコン (黄)** が付く条件: メッセージ名が空 / 呼び先に OnMessage を持つ C++ スクリプトも C# スクリプトも無い / 宣言に無い名前 (配達はされる) / OnValueChanged を起こせない要素 / OnSubmit・OnEndEdit なのに InputField が無い。
- 1 tick の発火順は、種別順 (clicked → changed → submitted → endEdited)、同じ要素の中では配線の並び順。Toggle を 1 回押すと OnClick と OnValueChanged の両方が出る。
- 配達は **同じ tick のスクリプト Update の直後** (C++ → C# の順)。編集中 (Play していない tick) は積まれない。

### 3.2 受け手を書く (C++)

```cpp
#include "Shared/ScriptAPI.h"

struct Menu : Script<Menu> {
    int32_t startCount = 0;

    static constexpr uint64_t kStart = MyeNameHash("OnStartClicked");

    // from = 発火した UI 要素、value = 配線の整数引数
    void OnMessage(MyeUpdateContext& ctx, MyeEntityId from, uint64_t nameHash, int32_t value)
    {
        if (nameHash == kStart) {
            ++startCount;
        }
    }
};
REGISTER_SCRIPT(Menu, FIELDS(MYE_F_JP(startCount, "開始の回数")));
// Inspector の ▼ の候補と「宣言に無い名前」の注意に使う (配達は宣言に依らない)
UI_MESSAGES(Menu, "OnStartClicked", "OnQuit");
```

- 宣言 (`UI_MESSAGES`) を増やしたら **Rebuild Scripts**。ホットリロードで ▼ の候補も入れ替わる。
- 恒久のデモ: `src/GameLogic/Scripts/UiEventDemo.cpp` (`--ui-demo` の配線ボタンが受け手)。

### 3.3 受け手を書く (C#)

```csharp
public class Menu : MyeScript
{
    public override void OnMessage(MyeEntity from, ulong nameHash, int value)
    {
        if (nameHash == NameHash("OnStartClicked")) { /* ... */ }
    }
}
```

- C# はメッセージ名の宣言が無いので、Inspector では名前を直接入力する (注意アイコンは出ない)。C# レーンは Play の通常実行のときだけ動く (既存の制限)。

## 4. InputField

### 4.1 作る

**GameObject > UI > 入力欄 (Input Field)** (英語表示では Input Field) (根 = 背景パネル + Selectable + UIInputField + RectTransform、子 = Text と Placeholder)。プレハブにしても textGraphic / placeholder の参照は再マップされる。

Text と Placeholder の `UITextStyle.font` には、**プロジェクトのフォントアセット (.ttf / .ttc) のうち、パスの昇順で先頭の 1 つ**が入る (無ければ 0 = 既定フォント)。マウスのクリック位置をキャレットに合わせるため、InputField にはフォントアセットを指定すること (4.7 の R10)。

### 4.2 主な項目 (UIInputField)

| 項目 | 意味 |
|---|---|
| `text` | 本文 (UTF-8、最大 255 バイト)。シーンに保存され、ハッシュ対象 |
| `characterLimit` | 文字数の上限 (0 = 256 バイトの上限だけ) |
| `contentType` | 標準 / 整数 / 小数 / 英数字 / パスワード |
| `lineType` | 1 行 / 複数行 (Enter で確定) / 複数行 (Enter で改行) |
| `readOnly` / `restoreOnEscape` | 読み取り専用 / Escape で編集開始時の値に戻す (既定 ON) |
| `textGraphic` / `placeholder` | 本文とプレースホルダを描く要素 |
| `caretColor` / `selectionColor` / `caretWidth` | キャレットと選択の見た目 |

### 4.3 操作

- 押す (または、フォーカスして Submit) と編集開始。**編集中は Space が文字**になり、UINav の移動・Submit・Cancel は InputField 以外へ流れない。
- 文字の入力、Backspace / Delete / ← / → / Home / End (キーリピートあり)、Shift で選択、**Ctrl+A / C / X / V**、マウスでキャレット位置・ドラッグ選択・Shift + クリック。
- Enter: 1 行と「複数行・Enter で確定」は確定 (OnSubmit + OnEndEdit)、「Enter で改行」は改行。Escape は取り消し。他を押す・フォーカスが移るで編集終了。
- 受け付ける文字: 整数 = 数字と先頭の `-`、小数 = さらに `.` 1 つ、英数字 = ASCII の英字と数字。受け付けない文字は捨てる。サロゲートペア (絵文字) は入らない。
- パスワードは本文が `*` で出て、**コピーも切り取りもできない**。

### 4.4 クリップボード

- 貼り付けは、打鍵と同じ経路で `.rep` に載る (リプレイで再現する)。**入力欄を編集していないとき**の Ctrl+V は、クリップボードを読まない。1 回の貼り付けは 256 文字まで。
- 1 行の欄では、貼り付けた改行・タブは捨てる。複数行の欄 (どちらの lineType も) では入る。
- コピー / 切り取りは、検証・ネット・撮影の実行では書かない。

### 4.5 IME (日本語入力)

- 編集中は、未確定文字列がキャレット位置に **下線付き** で出て、候補窓もキャレットの近くに出る。確定すると `text` に入る。
- **編集していないときは IME が無効** (WASD などのゲームのキーを IME が食わない)。
- 未確定の文字はゲームの状態には入らない (表示だけ)。確定した文字が入力として記録される。

### 4.6 ゲームの入力を止める (`UIEditingInput`)

入力欄に打っている間に、移動や攻撃のキーを読まないようにする:

```cpp
void Update(MyeUpdateContext& ctx)
{
    // 編集中の InputField があれば、その根の id が返る (無ければ null id)
    if (!MyeEntityIdIsNull(MyeUIEditingInput(ctx))) {
        return; // 打鍵中は移動しない
    }
    // ... 通常の入力処理 ...
}
```

- 本文の読み書き: `MyeGetInputText(ctx, id, buf, cap)` (実際の長さを返す。InputField でなければ -1 で buf は空) / `MyeSetInputText(ctx, id, "…")` (文字数上限は効く。キャレットは末尾へ。OnValueChanged は出さない。C# からは書けない)。
- ABI v38 (212 スロット) なので、**外部プロジェクトは Rebuild Scripts が要る** (v37 の `GameLogic.dll` は読み込みを拒否される)。

### 4.7 既知の制限

- **フォントを 0 (既定フォント) に戻した欄は、クリック・ドラッグの位置がずれる (R10)**。既定フォントに文字幅の表が無く、システムフォントなどで描く構成 (リポジトリの既定) では、シミュレーションは固定の文字幅で位置を求め、画面は実際のグリフで描くので、欄の左端から離れるほど差が出る。Create で作った欄や `--ui-demo` はフォントアセットが入っているので起きない。font 0 のまま描かれた欄には、ログに警告が 1 回出て、Inspector に黄色の注意が出る。直すには、Text と Placeholder の UITextStyle の `font` にフォントアセットを指定する。
- **エディタで ImGui の入力欄に打っている間も、ゲームにキーのエッジ (Ctrl+A / Delete / 矢印など) が届く** (M111 以前からの挙動)。編集中の GameView の InputField があると、その本文が書き換わることがある。エディタで InputField を試すときは、ImGui の欄に打ちながら GameView を開かないこと。
- **ゲームが IME を要求する API は無い**。InputField の編集中だけ IME が有効になる (自前のチャット欄など、InputField を使わない入力では IME を使えない)。IME の文節ごとの強調も無い (下線は未確定の全体に 1 本)。
- **整数欄などでも IME は有効** (uGUI と同じ)。整数欄で確定した全角の数字などは、受け付けない文字として捨てられる。
- 折り返した行の行末のキャレットは、次の行の頭と同じ位置になる (Unity は行末側)。
- 単語単位の移動・削除 (Ctrl+←/→)、ダブルクリックの単語選択、InputField の Undo (Ctrl+Z)、仮想キーボードは無い。

## 5. 確認用のデモ

| コマンド | 内容 |
|---|---|
| `Editor.exe --ui-demo` / `Runtime.exe --ui-demo` | Canvas・Layout・ウィジェット・InputField 3 種・配線ボタン。`--ui-demo-input` で台本の入力を流す (replay の `ui` ペアと同じ) |
| `--ui-text-demo` | 文字の見本 (フォント 2 種・縁取り・影・太字・字間・行間・Auto Size・Overflow・リッチテキスト)。golden `ui_text` |
| `Editor.exe --scene-view-ui` | Scene タブ前面・2D・板全体を収めて起動 (`--select` / `--screenshot` と併用可) |
