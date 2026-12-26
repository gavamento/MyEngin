# 組み込みコンポーネント — UI

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h)、[`Components.cpp`](../../../../../src/Engine/Core/Ecs/Components.cpp) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §4（Object Model）、§11.2 |
| 確認したコミット | `2863e97` |

## 1. 役割

ゲーム内 UI の要素、RectTransform、レイアウト、ウィジェット、イベント配線。索引と登録順の説明は [Components.md](Components.md) にある。

## 2. 表の読み方

- 「登録」列は `RegisterBuiltinComponents` での `FieldType` と、付いている `FieldFlags`（接頭辞 kField を省いて書く）。`MYE_FIELD_RANGE` の範囲は「範囲 下限〜上限」と書く。
- 「未登録」はリフレクションに載らない欄。保存されず、ワールドハッシュにも Inspector にも出ない（明示パディングや実行時の値）。
- 「要素ごとに補助関数・マクロで登録」は、配列の各要素に `point0`、`param0` のような名前を付けて別々の `FieldDesc` にしている欄。
- 「意味」列は、Inspector の日本語表示名（`MYE_JP`）と、ヘッダのコメントを写したもの。長いコメントは途中で切っている（末尾が「…」）。
- 引用（`>`）は、型の直前に書かれたヘッダのコメント。
- 「参照するファイル」は、型名を Grep して見つかったファイル（拡張子を除く）。SelfTest、デモ（`Demo/`）、シリアライザ、`Prefab`、`WorldHasher`、`EngineApiTable` のような全型を扱う汎用の処理は除いた。読み書きの区別はしていない。

## 3. 一覧

| 型 | 登録名 | TypeId | 欄の数 |
|---|---|---|---|
| [`UIElementComponent`](#uielementcomponent) | `UIElement` | 16 | 18 |
| [`RectTransformComponent`](#recttransformcomponent) | `RectTransform` | 52 | 8 |
| [`UICanvasComponent`](#uicanvascomponent) | `UICanvas` | 53 | 5 |
| [`UILayoutGroupComponent`](#uilayoutgroupcomponent) | `UILayoutGroup` | 54 | 14 |
| [`UILayoutElementComponent`](#uilayoutelementcomponent) | `UILayoutElement` | 55 | 8 |
| [`UIContentSizeFitterComponent`](#uicontentsizefittercomponent) | `UIContentSizeFitter` | 56 | 2 |
| [`UISelectableComponent`](#uiselectablecomponent) | `UISelectable` | 57 | 18 |
| [`UIToggleComponent`](#uitogglecomponent) | `UIToggle` | 58 | 3 |
| [`UISliderComponent`](#uislidercomponent) | `UISlider` | 59 | 8 |
| [`UIToggleGroupComponent`](#uitogglegroupcomponent) | `UIToggleGroup` | 60 | 1 |
| [`UIScrollbarComponent`](#uiscrollbarcomponent) | `UIScrollbar` | 67 | 6 |
| [`UIScrollRectComponent`](#uiscrollrectcomponent) | `UIScrollRect` | 68 | 16 |
| [`UIDropdownComponent`](#uidropdowncomponent) | `UIDropdown` | 69 | 13 |
| [`UIDropdownItemComponent`](#uidropdownitemcomponent) | `UIDropdownItem` | 70 | 3 |
| [`UITextStyleComponent`](#uitextstylecomponent) | `UITextStyle` | 103 | 17 |
| [`UIInputFieldComponent`](#uiinputfieldcomponent) | `UIInputField` | 104 | 19 |
| [`UIEventsComponent`](#uieventscomponent) | `UIEvents` | 105 | 1 |

## 4. 各コンポーネント

### `UIElementComponent`

- 登録名 `UIElement`、TypeId 16、フラグ kComponentNoHash、kComponentUiAux
- 参照するファイル（Grep）: `EngineAPI`、`ScriptAPI`、`UIInputField`、`UIInteraction`、`UILayout`、`UILayoutGroup`、`UIRenderer`、`UIWidgetFactory`、`UIWidgets`。Editor の 6 ファイル
- 登録箇所のコメント: M21: ゲーム内 UI。描画専用なので **kComponentNoHash**。 serialize はされる (UI をシーン保存/Inspector 編集可能)。 ★配置 (anchor / x / y / w / h / space) は RectTransform が持つ (M75a)。旧シーンの 同名キーは SceneSerializer::ReadEntityComponents が拾って RectTransform に変換する (ここにフィールドを置くと二重管理になる — 変換の正本は uilayout::FromLegacyRect の 1 本)

> スクリーン空間の UI 要素の**見た目**。**無ければ何も描かない** (opt-in)。描画専用なので **kComponentNoHash** (ワールドハッシュ非対象)。 ただしシリアライズはされる (シーンに UI を保存できる)。 ★M75a: 配置 (anchor / x / y / w / h / space) は **RectTransformComponent へ分離**した (Unity の RectTransform + Image/Text/Button の分け方)。旧シーン (v3 以前) の値は SceneSerializer がロード時に RectTransform へ変換する (uilayout::FromLegacyRect)。 押下判定はエンジンが持つ (UIInteraction、M70c) — ここは見た目だけ。

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `kind` | `int32_t` | `0` | `Int32` | 種類。0=panel/image, 1=text, 2=button |
| `color` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 1.0f }` | `Color` | 色。panel/button 背景色 or text 色 |
| `texture` | `AssetID` | `{}` | `AssetRef` | テクスチャ。kind==0 の画像 (0=単色) |
| `fontScale` | `float` | `1.0f` | `Float` | 文字サイズ。text/button ラベルのフォント倍率 |
| `order` | `int32_t` | `0` | `Int32` | 描画順。描画順 (小さいほど奥)。同値は entity.index 昇順 |
| `text` | `char[256]` | `{}` | `String256` | テキスト。kind 1/2 のテキスト/ラベル (UTF-8。M34 で日本語対応 + 256B 化) |
| `fillAmount` | `float` | `1.0f` | `Float` 範囲 0.0〜1.0 | フィル量。M35 拡張 (末尾 append、NoHash なので旧シーンは既定値ロードで互換)  kind0 の塗り率 0..1 (HP バー。fillMode!=0 で有効) |
| `fillMode` | `int32_t` | `0` | `Int32` | フィル方向。0=off 1=水平(左→右) 2=垂直(下→上) |
| `sliceBorder` | `DirectX::XMFLOAT4` | `{ 0, 0, 0, 0 }` | `Float4` | スライス境界。9-slice 境界 px (l,t,r,b)。sliced!=0 で有効 |
| `sliced` | `bool` | `false` | `Bool` | 9 スライス。kind0 + texture 有りで 9-slice 描画 |
| `focusable` | `bool` | `false` | `Bool` | フォーカス可。パッドナビ候補 (状態はスクリプト側 — UINav.h 参照) |
| `focused` | `bool` | `false` | `Bool` | フォーカス中。フォーカス枠の表示 (表示専用。スクリプトが書く) |
| `clipChildren` | `bool` | `false` | `Bool` | 子をクリップ。M51e 拡張 (末尾 append、NoHash なので旧シーンは既定値ロードで互換)  true で子孫要素を自矩形へシザークリップ (自分自身は切らない) |
| `align` | `int32_t` | `0` | `Int32` | 文字整列。kind1(text) の矩形内整列 (9-grid 0..8)。ボタンラベルは中央固定 |
| `wrap` | `int32_t` | `0` | `Int32` | 折返し。kind1(text) の文字単位折返し (幅 w で折る、日本語前提)。0=off |
| `distanceScale` | `bool` | `false` | `Bool` | 距離で縮む。ワールド追従 UI 拡張 (末尾 append、NoHash = 旧シーン互換・リプレイ不変)  追従自体は**エンティティ構成による完全自動判定** (UILayout.h 冒頭): UI 専用でない オブジェクト (メッシュ/コライダー等を持つ) に付いた UIElement はそのオブジェクトの ワールド位置の射影点が基… |
| `distanceRef` | `float` | `5.0f` | `Float` | 等倍距離 (m)。等倍になるカメラ距離 (m)。<=0 は 1m 扱い |
| `clampToScreen` | `bool` | `false` | `Bool` | 画面内にクランプ。画面端クランプ (ON: 背面も方向反転で端に貼る / OFF: 背面は非表示) |

### `RectTransformComponent`

- 登録名 `RectTransform`、TypeId 52、フラグ kComponentNoHash、kComponentUiAux
- 参照するファイル（Grep）: `UILayout`、`UILayoutGroup`、`UIRectEdit`、`UIWidgetFactory`、`UIWidgets`。Editor の 6 ファイル
- 登録箇所のコメント: M75a: RectTransform (=52)。UI 要素の配置 (UIElement から分離)。描画専用の NoHash + UI 専用判定に載せる UiAux。旧シーンの UIElement.anchor/x/y/w/h/space はロード時に ここへ変換される (SceneSerializer)。**M60′ の Cloth/SoftBody は 63/64 の見込み** (62 = Tag) (M75 の UI コンポーネント群 52〜61 が先に埋める)

> UI 要素の配置。Unity の RectTransform と同じ語彙 (anchorMin/anchorMax/pivot/anchoredPosition/ sizeDelta) で、**座標系だけ左上原点・y 下向き** (Unity は y 上向き)。anchor (0,0) = 親の左上、 (1,1) = 右下。rotation の正は画面上で時計回り (y 下向きの帰結。Unity と逆)。 幅  w  = 親幅 * (anchorMax.x - anchorMin.x) + sizeDelta.x 左端 x = 親左 + 親幅 * anchorMin.x + anchoredPosition.x - pivot.x * sizeDelta.x (Unity の offsetMin = anchoredPosition - sizeDelta*pivot と同じ式。UILayout.cpp が正本) anchorMin == anchorMax なら固定サイズ、離せば親に追従して伸びる (ストレッチ)。 描画専用データなので **kComponentNoHash** (UIElement と同じ)。UI 専用オブジェクトの 判定 (uilayout::IsUiOnlyEntity) には **kComponentUiAux** で載せる。 ★既定値は**旧 UIElement の既定 (左上アンカー・pivot 0・160x40) と同値**にしてある — RectTransform を持たない UIElement (スクリプトが AddComponent だけした等) は既定の RectTransform 相当で解決するので、M75a 以前のスクリプトの見た目が変わらない。 エディタの Create > UI は Unity 風 (中央アンカー・pivot 0.5) を明示的に書く。 ★sim レーン (ヒットテスト) からも読まれるが、UIElement と同じ「authored な NoHash 入力」 のクラス。スクリプトから書く口は SetUIRect / SetUILayout / SetRectTransform (write-only)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `anchorMin` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` | アンカー (min)。親矩形の 0..1 (左上 = 0,0) |
| `anchorMax` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` | アンカー (max) |
| `pivot` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` | ピボット。自矩形の 0..1。回転/スケールの中心 |
| `anchoredPosition` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` | 位置。アンカー基準点 → pivot のオフセット |
| `sizeDelta` | `DirectX::XMFLOAT2` | `{ 160.0f, 40.0f }` | `Float2` | サイズ。アンカー矩形からのサイズ差 (一致アンカーでは実寸) |
| `rotation` | `float` | `0.0f` | `Float` | 回転 (度)。Z 回転 (度)。正 = 時計回り |
| `scale` | `DirectX::XMFLOAT2` | `{ 1.0f, 1.0f }` | `Float2` | スケール。pivot 中心のスケール |
| `basis` | `int32_t` | `0` | `Int32` | 基準。基準矩形: 0 = 最寄りの UI 祖先 (RectTransform / UIElement 持ち) の矩形。無ければキャンバス 1 = 常にキャンバス (旧 space=0 の「親の下にいても画面基準」に相当) |

### `UICanvasComponent`

- 登録名 `UICanvas`、TypeId 53、フラグ kComponentNoHash、kComponentUiAux
- 参照するファイル（Grep）: `UILayout`、`UILayoutGroup`、`UIWidgets`。Editor の 2 ファイル
- 登録箇所のコメント: M75c: UICanvas (RectTransform の直後)。Canvas + Canvas Scaler。描画専用の NoHash + UI 専用判定に載せる UiAux (忘れると Canvas を持つ要素がワールド追従に落ちて消える)

> Unity の Canvas (Screen Space - Overlay) + Canvas Scaler (Scale With Screen Size) を 1 つにしたもの。 子孫の UI 要素はこのキャンバスの座標系 (キャンバス単位) で解け、描画/ヒットテストは **sortOrder が第 1 キー** (次に UIElement.order、最後に entity.index)。 **Canvas の無い UI は暗黙の既定キャンバス** (project_settings の ui.referenceW/H + Expand) に 属する = M75c 以前のシーンは 1 ビットも変わらない。 ★ConstantPixelSize は作らない (キャンバス寸法が画素数の関数になり、sim のヒットテストが ウィンドウの画素数に依存する)。World Space も作らない (既存のワールド追従 UI が代わる)。 ★入れ子は非対応: 最寄りの Canvas 祖先が勝ち、その上の階層とは座標系もクリップも切れる。 Canvas を持つ要素自身の矩形は RectTransform に依らず常にキャンバス全面。 描画専用データ (kComponentNoHash + kComponentUiAux)。壊れれば hovered/pressed で表面化する (UIElement / RectTransform と同じ「authored な NoHash 入力」のクラス)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `referenceW` | `int32_t` | `0` | `Int32` | 基準幅。基準解像度。<= 0 = project_settings の ui.referenceW/H に従う |
| `referenceH` | `int32_t` | `0` | `Int32` | 基準高さ |
| `scaleMode` | `int32_t` | `0` | `Int32` | スケールモード。0 = Expand (min) / 1 = Shrink (max) / 2 = Match Width Or Height |
| `match` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | 幅/高さの比重。scaleMode 2 の比重。0 = 幅に合わせる / 1 = 高さに合わせる |
| `sortOrder` | `int32_t` | `0` | `Int32` | 描画順。大きいほど手前。既定キャンバスは 0 |

### `UILayoutGroupComponent`

- 登録名 `UILayoutGroup`、TypeId 54、フラグ kComponentNoHash、kComponentUiAux
- 参照するファイル（Grep）: `UILayoutGroup`、`UIWidgetFactory`、`UIWidgets`。Editor の 1 ファイル
- 登録箇所のコメント: M75e: 自動レイアウト 3 種 (UICanvas の直後、この順)。どれも描画専用の NoHash + UiAux。 子の RectTransform へは書き込まず、uilayout::Resolve が解くときに読む (UILayoutGroup.h)

> Unity の HorizontalLayoutGroup / VerticalLayoutGroup / GridLayoutGroup を kind で 1 つにしたもの。 **直属の子** (Active・RectTransform か UIElement を持つ・basis=0・ignoreLayout でない・Canvas でない) を Hierarchy の兄弟順に並べる。子の RectTransform には**書き込まない** — uilayout::Resolve が子の矩形を 解くときに配置結果を使う (UILayoutGroup.h)。並べられた子の anchor と位置は効かず、サイズは Group が制御する軸だけ無視される (Unity と同じ意味論)。 描画専用データ (kComponentNoHash + kComponentUiAux)。壊れれば hovered/pressed で表面化する (UIElement / RectTransform と同じ「authored な NoHash 入力」のクラス)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `kind` | `int32_t` | `0` | `Int32` | 種類。0 = 水平 / 1 = 垂直 / 2 = グリッド |
| `padding` | `DirectX::XMFLOAT4` | `{ 0.0f, 0.0f, 0.0f, 0.0f }` | `Float4` | 余白。内側の余白 (左, 上, 右, 下)。sliceBorder と同じ並び |
| `spacing` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` | 間隔。子の間隔。水平は x、垂直は y、グリッドは両方 |
| `childAlignment` | `int32_t` | `0` | `Int32` | 子の整列。9-grid 0..8 (0 = 左上。Unity の TextAnchor と同じ並び) |
| `controlChildWidth` | `bool` | `false` | `Bool` | 子の幅を制御。水平 / 垂直  既定は Unity で Add Component したときと同じ (Control Child Size は off、Force Expand は on) 子の幅を Group が決める (false = 子の sizeDelta のまま) |
| `controlChildHeight` | `bool` | `false` | `Bool` | 子の高さを制御 |
| `forceExpandWidth` | `bool` | `true` | `Bool` | 幅を広げる。余りを子へ配る (子の flexible を最低 1 にする) |
| `forceExpandHeight` | `bool` | `true` | `Bool` | 高さを広げる |
| `reverseArrangement` | `bool` | `false` | `Bool` | 逆順に並べる。兄弟順の逆に並べる |
| `cellSize` | `DirectX::XMFLOAT2` | `{ 100.0f, 100.0f }` | `Float2` | セルの大きさ。グリッド |
| `startCorner` | `int32_t` | `0` | `Int32` | 開始の角。0 = 左上 / 1 = 右上 / 2 = 左下 / 3 = 右下 |
| `startAxis` | `int32_t` | `0` | `Int32` | 埋める向き。0 = 横に埋める / 1 = 縦に埋める |
| `constraint` | `int32_t` | `0` | `Int32` | 制約。0 = 幅に合わせる / 1 = 列数を固定 / 2 = 行数を固定 |
| `constraintCount` | `int32_t` | `2` | `Int32` | 列数/行数。固定する列数 / 行数 (1 未満は 1) |

### `UILayoutElementComponent`

- 登録名 `UILayoutElement`、TypeId 55、フラグ kComponentNoHash、kComponentUiAux
- 参照するファイル（Grep）: `UILayoutGroup`

> Unity の LayoutElement。親の Layout Group / 自分の ContentSizeFitter が読む大きさの希望を上書きする。 **負の値 = 未指定** (テキストの計測値や Group の集計に任せる)。提供者 (テキスト / Group は優先度 0、 これは layoutPriority) のうち最高優先度が勝ち、同じ優先度なら大きい値

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `ignoreLayout` | `bool` | `false` | `Bool` | レイアウトを無視。親の Layout Group に並べられない (自分の RectTransform で置く) |
| `minWidth` | `float` | `-1.0f` | `Float` | 最小の幅 |
| `minHeight` | `float` | `-1.0f` | `Float` | 最小の高さ |
| `preferredWidth` | `float` | `-1.0f` | `Float` | 推奨の幅 |
| `preferredHeight` | `float` | `-1.0f` | `Float` | 推奨の高さ |
| `flexibleWidth` | `float` | `-1.0f` | `Float` | 伸縮の幅 |
| `flexibleHeight` | `float` | `-1.0f` | `Float` | 伸縮の高さ |
| `layoutPriority` | `int32_t` | `1` | `Int32` | 優先度 |

### `UIContentSizeFitterComponent`

- 登録名 `UIContentSizeFitter`、TypeId 56、フラグ kComponentNoHash、kComponentUiAux
- 参照するファイル（Grep）: `UILayoutGroup`、`UIWidgetFactory`

> Unity の ContentSizeFitter。自分の大きさを中身 (テキストの計測値 / Group の集計 / LayoutElement) に 合わせる。anchoredPosition は pivot の位置なので、pivot を中心に伸び縮みする。 親の Layout Group がその軸を制御しているときは Group が勝つ

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `horizontalFit` | `int32_t` | `0` | `Int32` | 横の合わせ方。0 = 制約なし / 1 = 最小サイズ / 2 = 推奨サイズ |
| `verticalFit` | `int32_t` | `0` | `Int32` | 縦の合わせ方 |

### `UISelectableComponent`

- 登録名 `UISelectable`、TypeId 57、フラグ kComponentNoHash、kComponentUiAux
- 参照するファイル（Grep）: `UIInteraction`、`UIWidgetFactory`、`UIWidgets`。Editor の 1 ファイル
- 登録箇所のコメント: M75f: ウィジェット 4 種 (UIContentSizeFitter の直後、この順)。 Selectable と ToggleGroup は描画 / ヒット / ナビの入力 = NoHash + UiAux。 Toggle と Slider は **sim が値を書く状態なのでハッシュ対象** (UiAux だけ) — ここを NoHash にすると ウィジェットの配線が壊れても replay_verify が緑のままになる

> Unity の Selectable (Interactable / Transition / Navigation / Target Graphic)。Toggle / Slider (と M75g〜h の ウィジェット) の共通部分で、単独で付ければ「押せる・選べる・状態で色が変わる」要素になる。 ★押下は**祖先へ泡立つ**: 子の画像や文字の上で押しても、最寄りのウィジェット (Selectable / Toggle / Slider を持つノード) が hovered / pressed / clicked を受ける (uiwidgets::BubbleTarget)。 Selectable の無い旧来のボタン (UIElement kind 2) は従来どおり自分で受け、ハイライトもハードコードのまま。 ★見た目 (Transition) は描画だけが読む。色は Unity の ColorBlock と同じく targetGraphic の color に**掛ける**。 fadeDuration は無い (状態が変わった描画フレームで切り替わる)。Animation 遷移も無い。 描画 / ヒット / ナビの入力なので NoHash + UiAux (UIElement / RectTransform と同じ「authored な NoHash 入力」 のクラス)。壊れれば hovered / focused と Toggle / Slider の値 (ハッシュ対象) で表面化する

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `interactable` | `bool` | `true` | `Bool` | 操作可能。false = 押下を吸うが pressed / clicked / フォーカスを立てない (disabledColor で描く) |
| `transition` | `int32_t` | `1` | `Int32` | 遷移。0 = なし / 1 = 色 (Color Tint) / 2 = 画像の差し替え (Sprite Swap) |
| `normalColor` | `DirectX::XMFLOAT4` | `{ 1.0f, 1.0f, 1.0f, 1.0f }` | `Color` | 通常の色。Unity の ColorBlock.defaultColorBlock と同じ既定値 (245 / 200 / 128 を 255 で割った値) |
| `highlightedColor` | `DirectX::XMFLOAT4` | `{ 0.9607843f, 0.9607843f, 0.9607843f, 1.0f }` | `Color` | ハイライトの色 |
| `pressedColor` | `DirectX::XMFLOAT4` | `{ 0.7843137f, 0.7843137f, 0.7843137f, 1.0f }` | `Color` | 押下の色 |
| `selectedColor` | `DirectX::XMFLOAT4` | `{ 0.9607843f, 0.9607843f, 0.9607843f, 1.0f }` | `Color` | 選択中の色 |
| `disabledColor` | `DirectX::XMFLOAT4` | `{ 0.7843137f, 0.7843137f, 0.7843137f, 0.5019608f }` | `Color` | 無効の色 |
| `colorMultiplier` | `float` | `1.0f` | `Float` 範囲 1.0〜5.0 | 色の倍率。状態色に掛ける倍率 (Unity と同じ 1..5) |
| `highlightedSprite` | `AssetID` | `{}` | `AssetRef` | ハイライトの画像。Sprite Swap。0 = その状態でも元のテクスチャのまま (Normal は targetGraphic 自身の texture) |
| `pressedSprite` | `AssetID` | `{}` | `AssetRef` | 押下の画像 |
| `selectedSprite` | `AssetID` | `{}` | `AssetRef` | 選択中の画像 |
| `disabledSprite` | `AssetID` | `{}` | `AssetRef` | 無効の画像 |
| `navigationMode` | `int32_t` | `3` | `Int32` | ナビゲーション。Unity の Navigation.Mode と同じ値 (ビット: 1 = 左右 / 2 = 上下)。0 = なし (フォーカス候補にならない) 1 = 左右だけ自動 / 2 = 上下だけ自動 / 3 = 自動 / 4 = 明示 (selectOn* の参照先へ) |
| `selectOnUp` | `EntityID` | `kNullEntity` | `EntityRef` | 上の選択先 |
| `selectOnDown` | `EntityID` | `kNullEntity` | `EntityRef` | 下の選択先 |
| `selectOnLeft` | `EntityID` | `kNullEntity` | `EntityRef` | 左の選択先 |
| `selectOnRight` | `EntityID` | `kNullEntity` | `EntityRef` | 右の選択先 |
| `targetGraphic` | `EntityID` | `kNullEntity` | `EntityRef` | 対象のグラフィック。色 / 画像を当てる UIElement。null = 自分の UIElement (無ければ見た目は変わらない) |

### `UIToggleComponent`

- 登録名 `UIToggle`、TypeId 58、フラグ kComponentUiAux
- 参照するファイル（Grep）: `UIInteraction`、`UIWidgetFactory`、`UIWidgets`。Editor の 2 ファイル

> Unity の Toggle。クリック (Submit を含む) で isOn が反転する。graphic (チェックマーク) は isOn == 0 の間 描かれない (Unity の CrossFadeAlpha 0 相当。ヒットテストには残るが、押下は Toggle へ泡立つ)。 group が UIToggleGroup を持つエンティティを指せば、同じ group の Toggle のうち 1 つだけが on になる。 ★**ハッシュ対象** (NoHash を付けない) — isOn は sim が書く状態。値が変わった tick は UIInteractionState.changed に自分が立つ

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `isOn` | `bool` | `true` | `Bool` | オン |
| `graphic` | `EntityID` | `kNullEntity` | `EntityRef` | グラフィック。isOn の間だけ描く UIElement (チェックマーク) |
| `group` | `EntityID` | `kNullEntity` | `EntityRef` | グループ。UIToggleGroup を持つエンティティ (null = 単独) |

### `UISliderComponent`

- 登録名 `UISlider`、TypeId 59、フラグ kComponentUiAux
- 参照するファイル（Grep）: `UIInteraction`、`UIWidgetFactory`、`UIWidgets`。Editor の 2 ファイル

> Unity の Slider。fillRect / handleRect の**アンカーを value から導く** (Unity は書き込むが、ここでは Layout Group と同じく書かない — uilayout::Resolve が解くときに uiwidgets::SliderDrivenTransform を通す)。 押した点へ値が飛び、押したままのドラッグで追従する (ハンドルの上で押したときは掴んだ位置を保つ)。 フォーカス中は向きの軸の UINav* で値を 1 段 (wholeNumbers なら 1、それ以外は範囲の 1/10) 動かす。 ★**ハッシュ対象** — value と dragOffset は sim が書く状態

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `fillRect` | `EntityID` | `kNullEntity` | `EntityRef` | 塗りの矩形。塗り。親 (Fill Area) の中でアンカーが 0..value に張られる |
| `handleRect` | `EntityID` | `kNullEntity` | `EntityRef` | つまみの矩形。つまみ。親 (Handle Slide Area) の中でアンカーが value の位置に来る |
| `direction` | `int32_t` | `0` | `Int32` | 向き。0 = 左→右 / 1 = 右→左 / 2 = 下→上 / 3 = 上→下 (Unity と同じ並び) |
| `minValue` | `float` | `0.0f` | `Float` | 最小値 |
| `maxValue` | `float` | `1.0f` | `Float` | 最大値 |
| `wholeNumbers` | `bool` | `false` | `Bool` | 整数のみ。値を整数に丸める (偶数丸め = Unity の Mathf.Round と同じ) |
| `value` | `float` | `0.0f` | `Float` | 値 |
| `dragOffset` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` Hidden | 掴んだ位置。ハンドルを掴んだ点とハンドルの pivot の差 (キャンバス単位。Unity の m_Offset)。押下の tick に書き、 ドラッグ中はこの分だけずらして値を解く = 掴んだ瞬間にハンドルが飛ばない。Inspector には出さない |

### `UIToggleGroupComponent`

- 登録名 `UIToggleGroup`、TypeId 60、フラグ kComponentNoHash、kComponentUiAux
- 参照するファイル（Grep）: `UIWidgets`

> Unity の ToggleGroup。UIToggle.group がこれを持つエンティティを指す。allowSwitchOff == 0 のとき、 on の Toggle をクリックしても (群に他の on が無ければ) off にならない。 ★Unity の EnsureValidState (有効化時に「どれも on でなければ先頭を on」) は**無い** — tick ごとに 正規化するとエディタで作者が書いた値を勝手に書き換えるため。整えるのはクリックされたときだけ。 群の規則の入力なので NoHash + UiAux (結果の isOn はハッシュ対象)

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `allowSwitchOff` | `bool` | `false` | `Bool` | すべてオフを許可 |

### `UIScrollbarComponent`

- 登録名 `UIScrollbar`、TypeId 67、フラグ kComponentUiAux
- 参照するファイル（Grep）: `UIInteraction`、`UIWidgetFactory`、`UIWidgets`。Editor の 2 ファイル
- 登録箇所のコメント: M75g: スクロールとドロップダウン (TypeId=67〜70、末尾 append、この順)。 Scrollbar / ScrollRect / Dropdown は **sim が値を書く状態なのでハッシュ対象** (UiAux だけ)。 DropdownItem は見た目と規則の入力 = NoHash + UiAux (Selectable / ToggleGroup と同じ扱い)

> Unity の Scrollbar。handleRect の**アンカーを value と size から導く** (Slider と同じく書き込まない — uilayout::Resolve が uiwidgets::WidgetDrivenTransform を通す)。つまみを掴めば掴んだ位置を保って追従し、 溝を押せばつまみの中心が押した点へ飛ぶ (Unity の ClickRepeat が毎フレーム UpdateDrag するのと同じ結果)。 ScrollRect に繋がっている間は value / size を ScrollRect が毎 tick 書き、操作された value を ScrollRect が読む。 ★**ハッシュ対象** — value / size / dragOffset は sim が書く状態

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `handleRect` | `EntityID` | `kNullEntity` | `EntityRef` | つまみの矩形。つまみ。親 (Sliding Area) の中でアンカーが value と size から決まる |
| `direction` | `int32_t` | `0` | `Int32` | 向き。0 = 左→右 / 1 = 右→左 / 2 = 下→上 / 3 = 上→下 (Slider と同じ並び) |
| `value` | `float` | `0.0f` | `Float` 範囲 0.0〜1.0 | 値。0..1。ScrollRect が Elastic で引っ張っている間は 0..1 を越えうる (Unity と同じ。見た目は 0..1 に切る) |
| `size` | `float` | `0.2f` | `Float` 範囲 0.0〜1.0 | サイズ。つまみの長さ (溝に対する比 0..1) |
| `numberOfSteps` | `int32_t` | `0` | `Int32` | 段数。2 以上なら value をその段数に丸めて読む (0 / 1 = 連続) |
| `dragOffset` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` Hidden | 掴んだ位置。つまみを掴んだ点とつまみの中心の差 (キャンバス単位。Unity の m_Offset)。Inspector には出さない |

### `UIScrollRectComponent`

- 登録名 `UIScrollRect`、TypeId 68、フラグ kComponentUiAux
- 参照するファイル（Grep）: `UIInteraction`、`UIWidgetFactory`、`UIWidgets`。Editor の 1 ファイル

> Unity の ScrollRect。content を viewport の中で動かす。ホイール / ドラッグ / スクロールバーで動き、 Elastic は端を越えた分をバネで戻し、慣性 (inertia) は離した後も decelerationRate で減速しながら滑る。 時間は**固定 tick (1/60 秒)** で進める (Unity の unscaledDeltaTime の代わり) = 描画の速さに依らない。 ★content の RectTransform には**書き込まない**: position (スクロール量) を足した位置で uilayout::Resolve が 解く (Slider / Layout Group と同じ「駆動しても保存値は変えない」形)。座標は y 下向き (position.y が増えると 中身が下へ動く = 上の方が見える) ★**ハッシュ対象** — position / velocity / ドラッグの状態は sim が書く

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `content` | `EntityID` | `kNullEntity` | `EntityRef` | 中身。動かす矩形 |
| `viewport` | `EntityID` | `kNullEntity` | `EntityRef` | 表示範囲。見える範囲。null = 自分の矩形 (Unity と同じ) |
| `horizontal` | `bool` | `true` | `Bool` | 横 |
| `vertical` | `bool` | `true` | `Bool` | 縦 |
| `movementType` | `int32_t` | `1` | `Int32` | 動き方。0 = 制限なし / 1 = Elastic (端で戻る) / 2 = Clamped (端で止まる)。既定は Unity と同じ |
| `elasticity` | `float` | `0.1f` | `Float` | 弾性。Elastic の戻りの時定数 (秒) |
| `inertia` | `bool` | `true` | `Bool` | 慣性 |
| `decelerationRate` | `float` | `0.135f` | `Float` 範囲 0.0〜1.0 | 減速率。1 秒あたりに残る速度の比 (0 = 即停止、1 = 減速なし) |
| `scrollSensitivity` | `float` | `40.0f` | `Float` | ホイール感度。ホイール 1 目盛りで動く量 (キャンバス単位)。★Unity は 1 目盛り = 1 単位 × scrollSensitivity (既定 1) で、 実用には遅すぎるので既定を 40 にした |
| `horizontalScrollbar` | `EntityID` | `kNullEntity` | `EntityRef` | 横のスクロールバー |
| `verticalScrollbar` | `EntityID` | `kNullEntity` | `EntityRef` | 縦のスクロールバー |
| `position` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` | スクロール位置。content の anchoredPosition に足すスクロール量 |
| `velocity` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` Hidden | 速度。ここから Inspector に出さない状態  単位 / 秒 |
| `dragging` | `bool` | `false` | `Bool` Hidden | ドラッグ中 |
| `pointerStart` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` Hidden | ドラッグ開始点。ドラッグを始めた点 (キャンバス単位) |
| `contentStart` | `DirectX::XMFLOAT2` | `{ 0.0f, 0.0f }` | `Float2` Hidden | ドラッグ開始位置。そのときの position |

### `UIDropdownComponent`

- 登録名 `UIDropdown`、TypeId 69、フラグ kComponentUiAux
- 参照するファイル（Grep）: `UIInteraction`、`UIWidgetFactory`、`UIWidgets`。Editor の 2 ファイル

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `templateRect` | `EntityID` | `kNullEntity` | `EntityRef` | 一覧。開いたときに見せる一覧 (閉じている間は描かない・当たらない) |
| `captionText` | `EntityID` | `kNullEntity` | `EntityRef` | 表題の文字。選択中の選択肢を表示する UIElement (文字) |
| `value` | `int32_t` | `0` | `Int32` | 値。選択中の index |
| `expanded` | `bool` | `false` | `Bool` | 開いている |
| `optionCount` | `int32_t` | `3` | 要素ごとに補助関数・マクロで登録 |  |
| `option0` | `char[64]` | `"Option A"` | `String64` | 選択肢 0 |
| `option1` | `char[64]` | `"Option B"` | `String64` | 選択肢 1 |
| `option2` | `char[64]` | `"Option C"` | `String64` | 選択肢 2 |
| `option3` | `char[64]` | `{}` | `String64` | 選択肢 3 |
| `option4` | `char[64]` | `{}` | `String64` | 選択肢 4 |
| `option5` | `char[64]` | `{}` | `String64` | 選択肢 5 |
| `option6` | `char[64]` | `{}` | `String64` | 選択肢 6 |
| `option7` | `char[64]` | `{}` | `String64` | 選択肢 7 |

### `UIDropdownItemComponent`

- 登録名 `UIDropdownItem`、TypeId 70、フラグ kComponentNoHash、kComponentUiAux
- 参照するファイル（Grep）: `UIInteraction`、`UIWidgetFactory`、`UIWidgets`。Editor の 1 ファイル

> Dropdown の一覧の項目 1 つ (Unity の DropdownItem)。持ち主は最寄りの祖先の UIDropdown。 label に選択肢 index の文字を、checkmark を value == index の間だけ描く (どちらも描画の上書き)。 押せるのは同じエンティティの UISelectable (Create > UI > Dropdown が付ける)。 見た目と規則の入力なので NoHash + UiAux

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `index` | `int32_t` | `0` | `Int32` | index |
| `label` | `EntityID` | `kNullEntity` | `EntityRef` | ラベル。選択肢の文字を描く UIElement |
| `checkmark` | `EntityID` | `kNullEntity` | `EntityRef` | チェックマーク。選択中の印 (value == index の間だけ描く) |

### `UITextStyleComponent`

- 登録名 `UITextStyle`、TypeId 103、フラグ kComponentNoHash、kComponentUiAux
- 参照するファイル（Grep）: `UIInputField`、`UILayoutGroup`、`UIRenderer`、`UITextShape`、`UIWidgetFactory`。Editor の 2 ファイル

> UIElement の kind 1 (テキスト) / kind 2 (ボタンのラベル) に足す。**持つ要素だけ**が新しい経路 (共通の組版 + SDF) を通り、持たない要素は従来の描画のまま 1 ビットも変わらない。 既定値は「付けただけでは文字の位置・大きさが旧経路と同じ」(効果なし・字間行間 0・Auto Size なし・はみ出し)。 描画専用データ (kComponentNoHash + kComponentUiAux)。ただしレイアウトの preferred を通じて sim が読む (uitext::Measure) ので、UIElement と同じ「authored な NoHash 入力」のクラス。 効かせる欄: 太字・字間・行間・縁取り・影 (M111h) / Auto Size・Overflow (M111i)。richText はリッチテキストの実装が効かせる

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `font` | `AssetID` | `{}` | `AssetRef` | フォント。フォントアセット (.ttf/.ttc)。0 = 既定フォント |
| `outlineColor` | `DirectX::XMFLOAT4` | `{ 0.0f, 0.0f, 0.0f, 1.0f }` | `Color` | 縁取りの色 |
| `shadowColor` | `DirectX::XMFLOAT4` | `{ 0.0f, 0.0f, 0.0f, 0.6f }` | `Color` | 影の色 |
| `shadowOffset` | `DirectX::XMFLOAT2` | `{ 1.5f, 1.5f }` | `Float2` | 影のずれ。キャンバス単位、y 下向き |
| `characterSpacing` | `float` | `0.0f` | `Float` | 字間。行高の 1/100 単位 (TMP の em/100 相当) |
| `lineSpacing` | `float` | `0.0f` | `Float` | 行間。同 |
| `outlineWidth` | `float` | `1.0f` | `Float` | 縁取りの幅。キャンバス単位 |
| `shadowSoftness` | `float` | `0.3f` | `Float` 範囲 0.0〜1.0 | 影のぼかし。0..1 |
| `fontScaleMin` | `float` | `0.5f` | `Float` | 自動サイズの最小。Auto Size の範囲 (UIElement.fontScale と同じ単位) |
| `fontScaleMax` | `float` | `4.0f` | `Float` | 自動サイズの最大 |
| `overflow` | `int32_t` | `0` | `Int32` | はみ出し。0 はみ出し / 1 切り詰め / 2 末尾「…」 |
| `bold` | `bool` | `false` | `Bool` | 太字 |
| `outline` | `bool` | `false` | `Bool` | 縁取り |
| `shadow` | `bool` | `false` | `Bool` | 影 |
| `autoSize` | `bool` | `false` | `Bool` | 自動サイズ |
| `richText` | `bool` | `true` | `Bool` | リッチテキスト。新しい型なので既存の文字には影響しない |
| `reserved` | `uint8_t[7]` | `{}` | 未登録 | 暗黙の詰め物を作らない (SimSnapshot は列の生バイト) |

### `UIInputFieldComponent`

- 登録名 `UIInputField`、TypeId 104、フラグ kComponentUiAux
- 参照するファイル（Grep）: `UIInputField`、`UIRenderer`、`UIWidgetFactory`、`UIWidgets`。Editor の 1 ファイル

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `text` | `char[kInputFieldTextBytes]` | `{}` | `String256` | 文字 |
| `originalText` | `char[kInputFieldTextBytes]` | `{}` | `String256` | 編集開始時の文字。編集開始時の text (Escape で戻す) |
| `textGraphic` | `EntityID` | `kNullEntity` | `EntityRef` | 文字の要素。文字を描く UIElement (kind 1) |
| `placeholder` | `EntityID` | `kNullEntity` | `EntityRef` | プレースホルダ。text が空の間だけ見せる UIElement |
| `caretColor` | `DirectX::XMFLOAT4` | `{ 0.19607843f, 0.19607843f, 0.19607843f, 1.0f }` | `Color` | キャレットの色。Unity の既定 (50, 50, 50) |
| `selectionColor` | `DirectX::XMFLOAT4` | `{ 0.65882355f, 0.80784315f, 1.0f, 0.7529412f }` | `Color` | 選択の色。Unity の既定 (168, 206, 255, 192) |
| `caretWidth` | `float` | `2.0f` | `Float` | キャレットの幅。キャンバス単位 |
| `caret` | `int32_t` | `0` | `Int32` | キャレット。コードポイント位置 (0..文字数) |
| `selectionAnchor` | `int32_t` | `0` | `Int32` | 選択の起点。選択の反対側。caret と同じなら選択なし |
| `characterLimit` | `int32_t` | `0` | `Int32` | 文字数の上限。コードポイント数の上限。0 = 無制限 (255 バイトの上限は常に効く) |
| `contentType` | `int32_t` | `kInputContentStandard` | `Int32` | 内容の種類 |
| `lineType` | `int32_t` | `kInputLineSingle` | `Int32` | 行の種類 |
| `repeatKey` | `int32_t` | `0` | `Int32` Hidden | リピートのキー。ここから Inspector に出さない状態 (どれも sim が書く)  キーリピート中の VK (0 = なし) |
| `repeatTicks` | `int32_t` | `0` | `Int32` Hidden | リピートの経過。repeatKey を押し続けた tick 数 |
| `idleTicks` | `int32_t` | `0` | `Int32` Hidden | 無操作の経過。最後の編集 / キャレット移動からの tick 数 (キャレットの点滅の位相)。点滅 2 周期で 0 へ戻る |
| `editing` | `bool` | `false` | `Bool` | 編集中 |
| `readOnly` | `bool` | `false` | `Bool` | 読み取り専用。編集と削除を受けない (キャレットと選択は動く) |
| `restoreOnEscape` | `bool` | `true` | `Bool` | Escape で元に戻す |
| `reserved` | `uint8_t` | `0` | 未登録 | 暗黙の詰め物を作らない (SimSnapshot は列の生バイト) |

### `UIEventsComponent`

- 登録名 `UIEvents`、TypeId 105、フラグ kComponentNoHash、kComponentUiAux
- 参照するファイル（Grep）: `UIEvents`。Editor の 1 ファイル

| フィールド | 型 | 既定値 | 登録 | 意味 |
|---|---|---|---|---|
| `bindings` | `Binding[kUIEventsMax]` | `{}` | 要素ごとに補助関数・マクロで登録 |  |

## 5. 前提と落とし穴

- ★UI 側のコンポーネントは必ず `kComponentUiAux` を付けて登録する。`uilayout::IsUiOnlyEntity` が型名の列挙ではなくこのフラグで「UI 専用オブジェクト」を判定するので、付け忘れるとその UI を持つ screen UI がワールド追従に落ちて消える（`ComponentRegistry.h` のコメント）。
- 値を持つウィジェット（`UIToggleComponent`、`UISliderComponent`、`UIScrollbarComponent`、`UIScrollRectComponent`、`UIDropdownComponent`、`UIInputFieldComponent`）はハッシュ対象で、それ以外の UI は `kComponentNoHash`。ハッシュ対象外の UI の値をシミュレーションの判断に使わない。

## 6. 関連

- [Components.md](Components.md) — 索引、登録順、フラグ
- [README.md](README.md) — ECS 全体
- [Engine/Engine/UI](../../Engine/UI/README.md)
