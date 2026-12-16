# Engine/UI

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/UI/`](../../../../../src/Engine/Engine/UI/)（40 ファイル、約 16,800 行） |
| 層 | Engine（描画の `UIRenderer` だけが生の D3D11 を持つ。他は D3D 非依存の純関数） |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6.17、§9.5、[ADR-044](../../../../adr/ADR-044-ugui-editing-text-events.md)、作者向けは [docs/ui-authoring.md](../../../../ui-authoring.md) |
| 確認したコミット | `2863e97` |

ゲーム内 UI（uGUI 相当）の実行側を持つフォルダ。UI のデータ（コンポーネント）は Core/Ecs にあり、このフォルダはそれを読んで矩形を解き、入力を評価し、値を更新し、文字を組み、描く。
コンポーネントのメンバー一覧は [Components-UI.md](../../Core/Ecs/Components-UI.md) を参照する。このフォルダのページはコンポーネントの定義を繰り返さない。

## 1. 役割

- 矩形の解決（Canvas Scaler、`RectTransform`、Layout Group、ContentSizeFitter、ワールド追従、クリップ）。描画とヒットテストが同じ純関数 `uilayout::Resolve` を通る。
- 1 Tick ぶんの UI 入力の評価（hover / press / click / focus、ドラッグ、パッドのフォーカス移動）。
- ウィジェット（Toggle / Slider / Scrollbar / ScrollRect / Dropdown / InputField）の値の更新と、`UIEvents` の発火の組み立て。
- 文字の計測と組版（sim と描画が同じ `uitext::Shape` を呼ぶ）、フォントの導出送り幅。
- UI の描画（`UIRenderer`、D3D11 の頂点バッファへ積む）。
- エディタの Rect Tool と UI 板が使う純関数（`UIRectEdit.h`、`UIBoard.h`）。

受け持たないこと:

| 項目 | 受け持つ場所 |
|---|---|
| UI コンポーネントの定義、ECS への登録 | [Core/Ecs](../../Core/Ecs/README.md) |
| 入力の収集（キー、マウス、IME の `WM_*`）、アクションマップ | [Platform](../../Platform/README.md) |
| Tick の中で `Evaluate` / `Update` を呼ぶ順序、メッセージの配達 | [Loop](../Loop/README.md) |
| UI 板をシーンビューへ合成するパス、Rect Tool の操作（ImGui） | Renderer と Editor |
| ABI（`GetUIRect`、`UIHitTest`、`GetInputText` など） | [Script](../Script/README.md) |

## 2. 構成ファイル

### 2.1 レイアウト（[レイアウト.md](レイアウト.md)）

| ファイル | 役割 |
|---|---|
| [`UILayout.h`](../../../../../src/Engine/Engine/UI/UILayout.h) / [`UILayout.cpp`](../../../../../src/Engine/Engine/UI/UILayout.cpp) | キャンバス寸法、`RectTransform` → 矩形、`Resolve`、ワールド追従の射影、クリップ矩形、決定論の `DetPow` |
| [`UILayoutGroup.h`](../../../../../src/Engine/Engine/UI/UILayoutGroup.h) / [`UILayoutGroup.cpp`](../../../../../src/Engine/Engine/UI/UILayoutGroup.cpp) | Layout Group（水平・垂直・グリッド）、LayoutElement、ContentSizeFitter。Unity uGUI の式を移植 |
| [`UIBoard.h`](../../../../../src/Engine/Engine/UI/UIBoard.h) | シーンビューの UI 板の寸法・座標変換・far の純関数 |
| [`UIGeometry.h`](../../../../../src/Engine/Engine/UI/UIGeometry.h) | `fillAmount` のクアッドと 9-slice の分割（D3D 非依存） |
| [`UIProjectSettings.h`](../../../../../src/Engine/Engine/UI/UIProjectSettings.h) / [`UIProjectSettings.cpp`](../../../../../src/Engine/Engine/UI/UIProjectSettings.cpp) | `project_settings.json` の `ui` 節（基準解像度）の読み書き |

### 2.2 入力とイベント（[入力とイベント.md](入力とイベント.md)）

| ファイル | 役割 |
|---|---|
| [`UIInteraction.h`](../../../../../src/Engine/Engine/UI/UIInteraction.h) / [`UIInteraction.cpp`](../../../../../src/Engine/Engine/UI/UIInteraction.cpp) | `UIInteractionState`、`HitTest`、`FindNextFocus`、`Evaluate`（1 Tick の入力評価） |
| [`UINav.h`](../../../../../src/Engine/Engine/UI/UINav.h) | フォーカス移動のスコア計算 `uinav::FindNext` |
| [`UIEvents.h`](../../../../../src/Engine/Engine/UI/UIEvents.h) / [`UIEvents.cpp`](../../../../../src/Engine/Engine/UI/UIEvents.cpp) | `UIEvents` 配線の発火をメッセージの列に起こす |

### 2.3 ウィジェット（[ウィジェット.md](ウィジェット.md)）

| ファイル | 役割 |
|---|---|
| [`UIWidgets.h`](../../../../../src/Engine/Engine/UI/UIWidgets.h) / [`UIWidgets.cpp`](../../../../../src/Engine/Engine/UI/UIWidgets.cpp) | Selectable / Toggle / Slider / Scrollbar / ScrollRect / Dropdown の規則と `uiwidgets::Update`、描画の上書き |
| [`UIWidgetFactory.h`](../../../../../src/Engine/Engine/UI/UIWidgetFactory.h) / [`UIWidgetFactory.cpp`](../../../../../src/Engine/Engine/UI/UIWidgetFactory.cpp) | Create > UI が作る子構成の正本 |
| [`UIRectEdit.h`](../../../../../src/Engine/Engine/UI/UIRectEdit.h) | Rect Tool のドラッグ計算（移動・リサイズ・回転・pivot・アンカー） |

### 2.4 InputField と IME（[InputFieldとIME.md](InputFieldとIME.md)）

| ファイル | 役割 |
|---|---|
| [`UIInputField.h`](../../../../../src/Engine/Engine/UI/UIInputField.h) / [`UIInputField.cpp`](../../../../../src/Engine/Engine/UI/UIInputField.cpp) | 編集規則、キャレットと選択の配置、IME の差し込み用フィールド |

### 2.5 文字（[テキスト組版.md](テキスト組版.md)）

| ファイル | 役割 |
|---|---|
| [`UITextMetrics.h`](../../../../../src/Engine/Engine/UI/UITextMetrics.h) / [`UITextMetrics.cpp`](../../../../../src/Engine/Engine/UI/UITextMetrics.cpp) | フォント計測表（整数の送り幅）と旧経路の `Measure` |
| [`UIFontMetricsCook.h`](../../../../../src/Engine/Engine/UI/UIFontMetricsCook.h) / [`UIFontMetricsCook.cpp`](../../../../../src/Engine/Engine/UI/UIFontMetricsCook.cpp) | TTF から計測表を作る cook（CLI とエディタ共通） |
| [`UIFontLibrary.h`](../../../../../src/Engine/Engine/UI/UIFontLibrary.h) / [`UIFontLibrary.cpp`](../../../../../src/Engine/Engine/UI/UIFontLibrary.cpp) | フォントアセットの読み込み、導出送り幅、ネットの fingerprint |
| [`UITextShape.h`](../../../../../src/Engine/Engine/UI/UITextShape.h) / [`UITextShape.cpp`](../../../../../src/Engine/Engine/UI/UITextShape.cpp) | 共通組版 `Shape`、リッチテキスト、Auto Size、Overflow |
| [`UITextLayout.h`](../../../../../src/Engine/Engine/UI/UITextLayout.h) | 旧経路の行分割と整列（`textlayout::LayoutText`） |

### 2.6 描画（[描画.md](描画.md)）

| ファイル | 役割 |
|---|---|
| [`UIRenderer.h`](../../../../../src/Engine/Engine/UI/UIRenderer.h) / [`UIRenderer.cpp`](../../../../../src/Engine/Engine/UI/UIRenderer.cpp) | UI の描画。要素の収集、グリフの焼成、クアッド構築、バッチ分割、IME のアンカー |

### 2.7 テスト

| ファイル | 内容 |
|---|---|
| [`UISelfTest.h`](../../../../../src/Engine/Engine/UI/UISelfTest.h) / [`UISelfTest.cpp`](../../../../../src/Engine/Engine/UI/UISelfTest.cpp) | UI 全体。入口 `RunUISelfTest`。末尾で下の 5 本を呼ぶ |
| [`UIScrollSelfTest.cpp`](../../../../../src/Engine/Engine/UI/UIScrollSelfTest.cpp) | Scrollbar / ScrollRect / Dropdown |
| [`UIRectEditSelfTest.cpp`](../../../../../src/Engine/Engine/UI/UIRectEditSelfTest.cpp) | `RectToTransform` と Rect Tool |
| [`UITextSelfTest.cpp`](../../../../../src/Engine/Engine/UI/UITextSelfTest.cpp) | 組版、導出送り幅、fingerprint |
| [`UIInputFieldSelfTest.cpp`](../../../../../src/Engine/Engine/UI/UIInputFieldSelfTest.cpp) | InputField |
| [`UIEventsSelfTest.cpp`](../../../../../src/Engine/Engine/UI/UIEventsSelfTest.cpp) | UIEvents と ABI v38 |
| [`FontSelfTest.h`](../../../../../src/Engine/Engine/UI/FontSelfTest.h) / [`FontSelfTest.cpp`](../../../../../src/Engine/Engine/UI/FontSelfTest.cpp) | UTF-8 デコードとシェルフパッカー |

## 3. 全体図

```mermaid
flowchart TD
    IN["InputSnapshot<br>レーン 0"] --> EV["uiinteract::Evaluate"]
    EV --> ST["UIInteractionState<br>Scene が持つ sim 状態"]
    EV --> TE["TickEvents<br>tick 内だけの一時値"]
    ST --> WU["uiwidgets::Update"]
    TE --> WU
    WU --> COMP["ウィジェットの値<br>ハッシュ対象のコンポーネント"]
    WU --> UEV["uievents::Collect"]
    UEV --> MSG["ScriptMessage のキュー<br>Loop が配達"]
    COMP --> RES["uilayout::Resolve"]
    RES --> HIT["HitTest / FindNextFocus"]
    HIT --> EV
    RES --> REND["UIRenderer::Render"]
    ST --> REND
    TXT["uitext::Shape"] --> RES
    TXT --> REND
```

1 Tick の順序は `TickRunner` が決める。`Evaluate` はスクリプト層より前に 1 回、`Update` は `simulateScripts` の Tick だけ（呼び出し元は [`TickRunner.cpp`](../../../../../src/Engine/Engine/Loop/TickRunner.cpp)）。
描画（`UIRenderer::Render`）は Tick の外、Frame ごとに呼ばれ、sim の状態を読むだけで書かない。

## 4. 主要な型

| 型 | 置き場所 | 役割 |
|---|---|---|
| `uilayout::UIRect` | `UILayout.h` | 解決済みの矩形（左上原点、キャンバス単位） |
| `uilayout::UIResolved` | `UILayout.h` | `Resolve` の結果（矩形、距離スケール、可視、2x3 変換） |
| `uilayout::LayoutScratch` | `UILayoutGroup.h` | 自動レイアウトの呼び出し単位のメモ |
| `UIInteractionState` | `UIInteraction.h` | hover / press / click / focus、ドラッグ状態。ハッシュ・スナップショット対象 |
| `uiinteract::TickEvents` | `UIInteraction.h` | `Evaluate` が `Update` へ渡す Tick 内の出来事 |
| `uitext::ShapedText` | `UITextShape.h` | 組版結果（グリフ列、行、寸法） |
| `uitext::AdvanceSource` | `UITextShape.h` | 送り幅の出どころ（表 / フォント面 / 固定値） |
| `uiinput::View` | `UIInputField.h` | キャレット・選択・スクロールの配置 |
| `UIRenderer` | `UIRenderer.h` | D3D11 の UI 描画 |

詳細は各ページを参照する。

## 5. 前提と落とし穴（共通）

- **sim レーンから呼ばれる関数は決定論でなければならない。** `Resolve`、`HitTest`、`FindNextFocus`、`Evaluate`、`uiwidgets::Update`、`uiinput::Update` は scalar の四則演算と `floor` / `ceil` / `sqrt` で組み、`unordered_*` の走査順を結果に使わない（`UILayoutGroup.h`、`UIWidgets.h` の冒頭コメント）。Canvas Scaler の `Match` が使う `pow` / `log` は CRT を呼ばず `UILayout.cpp` の double の級数で解く（UCRT は CPU で経路が変わり、2 台のヒットテストが割れうるため）。
- **描画とヒットテストは同じ純関数を通す。** どちらも `Resolve`、`ScopeOf`、`CanvasSortOrder` を使う。描画だけに閉じた規則を足すと、見えている要素が押せなくなる。
- **`UIElement` は NoHash、対話状態とウィジェットの値はハッシュ対象。** `UIInteractionState` を WorldHash から外すと、UI の配線が壊れても `replay_verify` が緑のままになる（`UIInteraction.h`）。
- **`LayoutScratch` は World の変更を検知しない。** 描画 1 Frame、`HitTest` 1 回の単位で作って捨てる。
- **既定フォントだけ sim と描画の送り幅が食い違いうる。** [テキスト組版.md](テキスト組版.md) §6 を参照する。
- **クリップボードと IME の未確定文字列は sim に入らない。** 確定文字は `InputSnapshot` の文字キュー経由で `.rep` に載る。[InputFieldとIME.md](InputFieldとIME.md) を参照する。
- **ABI を変える場合**: `UIButtonState` のビット（`uiinteract::StateBits`）は `ScriptAPI.h` の `MyeUIButton*` と同じ値でなければならない。

## 6. テスト

`RunUISelfTest`（`UISelfTest.cpp`）が入口で、他の 5 本を末尾から呼ぶ。固定している性質は各ページの「テスト」節に書く。
実行方法は [AGENTS.md](../../../../../AGENTS.md) §7（`Editor.exe --selftest`、`MYE_SELFTEST_ONLY` で絞り込み）。本ドキュメント作成時に自己テストは実行していない。

## 7. 関連

- [レイアウト.md](レイアウト.md)、[入力とイベント.md](入力とイベント.md)、[ウィジェット.md](ウィジェット.md)、[InputFieldとIME.md](InputFieldとIME.md)、[テキスト組版.md](テキスト組版.md)、[描画.md](描画.md)
- [Components-UI.md](../../Core/Ecs/Components-UI.md)
- [ADR-044](../../../../adr/ADR-044-ugui-editing-text-events.md)、[docs/ui-authoring.md](../../../../ui-authoring.md)
