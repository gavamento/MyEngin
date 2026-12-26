# Rect Tool と UI ナビ表示

| 項目 | 内容 |
|---|---|
| 対象ソース | `src/Editor/Windows/Scene/UiRectTool.{h,cpp}`、`UiRectToolGeometry.{h,cpp}`、`UiNavVisualizer.{h,cpp}` |
| 層 | Editor |
| 関連する仕様 | [ADR-044](../../../../adr/ADR-044-ugui-editing-text-events.md) |
| 確認したコミット | `2863e97` |

入口は [README](README.md)。

## 1. 役割

UI 板の上で、主選択の画面 UI ノードの `RectTransform` をドラッグで編集する（M111c）。
役割は 3 層に分かれる。

| 層 | 担当 |
|---|---|
| `uirectedit`（`Engine/Engine/UI/UIRectEdit.h`） | ドラッグの計算。ImGui に依存せずテストできる |
| `UiRectToolGeometry` | 画面とキャンバスの座標変換、当たり判定、描画の補助 |
| `UiRectTool` | 入力の取り方、描画、Undo の記録、World への書き込み |

`UiRectTool` は `SceneViewWindow::rectTool_` が所有する。`SceneViewWindow::OnImGui` が、板を描いていて主選択が画面 UI ノードのときに `Update` を呼ぶ。

## 2. 状態

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> PendingMove: 矩形の内側を押す
    Idle --> Dragging: ハンドルを押す
    PendingMove --> Dragging: 4 px 以上動く
    PendingMove --> Idle: 離す (ただのクリック)
    Dragging --> Idle: 離すと確定
    Dragging --> Idle: Escape で取り消し
```

`PendingMove` を置くのは、矩形内の単なるクリックで Undo エントリを作らないためである。このとき `deferredClick_` が立ち、クリック選択が同じフレームに処理する。
ハンドルを掴んだ場合は押した瞬間に記録を開く。

| メンバ | 意味 |
|---|---|
| `start_`（`uirectedit::DragStart`） | 押した時点の値。毎フレームここから計算し直す |
| `parentFrame_` / `canvasScale_` | 押した時点の親フレームと単位。マウス座標の逆変換に使う |
| `fileId_` | 対象エンティティ |
| `addedRectTransform_` | ドラッグで `RectTransform` を足した。Escape で外す |
| `anchorSnap_` | 押した時点で固定するスナップ候補 |
| `geo_` / `geoFrame_` | 直近の画面上の形。同じ ImGui フレームでなければ描かない |

## 3. ハンドルと当たり判定

優先順は pivot → アンカー三角 → 角 → 辺の中点 → 回転帯（矩形の外 8〜20 px）→ 内側（移動）。

| 定数 | 値 |
|---|---|
| ハンドル表示 / 当たりの半幅 | 8 px / 7 px |
| pivot の半径 / 当たり | 6 px / 9 px |
| 移動を開始する距離 | 4 px |
| 短辺がこれ未満 | 24 px（小さい矩形の扱い） |
| アンカーのスナップ距離 | 6 px |

内外判定 `InsideQuad` は 4 辺との外積の符号がそろうかを見る。回転・反転した矩形にも使える。
アンカーが 1 点に重なる場合（差 1 px 以下）と伸縮の場合は `HitAnchor` が扱う。中心の 4 px 以内で三角の外なら 4 つまとめて掴み、そうでなければ頂点 5 px 以内、重なれば重心が近い方を選ぶ。
カーソル形状 `ResizeCursor` はハンドルの画面方向で決める（横が縦の 2 倍を超えれば左右矢印など）。

**駆動されている値は掴めない。** `Canvas` 自体、または `uilayout::LayoutDrivenBits` が位置を駆動するもの（レイアウトグループ、Slider、Scrollbar、ScrollRect）は固定になり、枠を点線で描く。サイズ側が駆動される軸は保存値を変えない。
Ctrl＋クリックを内側で行うと選択操作になる。Alt＋内側はオービットに譲る。

## 4. ドラッグの計算（`uirectedit`）

毎フレーム `DragStart` から結果を作り直す。差分を足していかないので、丸め誤差がたまらない。
矩形の線形部分は回転と拡大の合成である。

```
A = R(θ) · S(sx, sy) = | cosθ·sx   −sinθ·sy |
                       | sinθ·sx    cosθ·sy |
親座標 = P + A (x − P)          P = pivot の位置
```

```mermaid
flowchart LR
    M["マウス (px)"] --> B["MouseToBoardCanvas<br>レイと z=0"]
    B --> F["MouseToParentFrame<br>倍率で割り親の変換を逆に掛ける"]
    F --> H["DragMove / DragResize<br>回転・pivot・アンカー"]
    H --> W["WriteRect"]
```

| 操作 | 式 |
|---|---|
| 移動 | `anchoredPosition += (m − press) / distScale` |
| リサイズ | 固定点 F は反対側の辺・角（Alt なら pivot）。`v = A⁻¹(target − F)`、`w = v.x / (uv.x − uf.x)`（h も同様）、0 未満は 0。Shift は縦横比を保つ |
| 回転 | `rot += atan2(m − P) − atan2(press − P)`、スナップ後に (−180, 180] へ |
| pivot | `Δ = A⁻¹(m − press)`、`pivot += Δ / size`。矩形を `(A − I)Δ` ずらして 4 隅を動かさない |
| アンカー | `fx = clamp((m + grab − parent.x) / parent.w, 0, 1)`。min と max が逆転しないように丸め、矩形は保つ（Shift は辺も動かす） |

アンカーの式は y も同様である。リサイズ後の矩形は `r.xy = F − A((uf − pivot) ∘ wh) − pivot ∘ wh` で求め、`RectToTransform` で `RectTransform` の値へ戻す。変化が `kKeepEpsilon`（1e-3）以下の欄は元の値を保つ。

スナップは移動が 1 キャンバス単位、回転が `snapRotateDeg`（未設定なら 15 度）。アンカーは親の 0 / 0.5 / 1、自分の矩形の辺、兄弟のアンカー値に吸着し、Ctrl で解除する。候補は `BuildAnchorSnap` が押した時点で集める。

## 5. Undo と構造変更

```mermaid
sequenceDiagram
    participant T as "UiRectTool"
    participant W as "World"
    participant U as "UndoStack"
    T->>U: BeginRecord("Rect Tool") + CaptureBefore
    T->>W: WriteRect (無ければ AddComponent)
    T->>W: ApplyStructuralChanges
    loop ドラッグ中
        T->>W: RectTransform を書く
    end
    T->>U: CaptureAfter + EndRecord
```

`RectTransform` を持たない UI 要素は、最初に値を書くときに追加する。追加は構造変更なので直後に `ApplyStructuralChanges` する。
Escape（`Cancel`）は開始時の値を書き戻すか追加したコンポーネントを外し、`CancelRecord` する。主選択が UI でなくなった、窓が隠れた場合は `Finish` が確定する。

## 6. UI ナビ表示（`uinavview`）

`EditorSettings::uiNavVisualize` が ON のとき、フォーカス移動の行き先を矢印で描く。

- `CollectLinks`: フォーカス候補（`UIElement`、`Selectable`、`Toggle`、`Slider`、`Scrollbar`、`Dropdown`、`DropdownItem`）を entity の index 昇順で重複なく集め、`uiinteract::IsNavMember` のものについて 4 方向を `uiinteract::FindNextFocus` に問う。**シミュレーションと同じ関数**なので、表示と実際の移動が食い違わない。
- `Draw`: 2 次ベジェで描く。膨らみは長さの 15%（最大 40 px）、往復の矢印は 4 px ずらす。矢じりは 10×5 px、2 px 未満は省く。
- Rect Tool より先に描き、ハンドルを上に残す。

## 7. 前提と落とし穴

- `Update` を呼ばなかったフレームは `geoFrame_` が古いので `Draw` は何もしない。
- 表示の形は `uilayout::Resolve` の結果を使う。描画側のレイアウト解決と同じものを読む。

## 9. テスト

`Engine/Engine/UI/UIRectEditSelfTest.cpp` が `uirectedit` を固定する。`RectToTransform` が逆変換になること（13 アンカー × 5 pivot × 2 倍率、誤差 1e-3）、幅が反対側を越えて 0 で止まること、駆動軸が保存値を保つこと、回転の向きと 15 度スナップ、pivot 移動で 4 隅が動かないこと、アンカープリセットの各条件。
`UiRectTool` の ImGui 入力そのものを固定するテストは、このフォルダを参照するテストの中には見つからなかった。

## 10. 関連

- [README](README.md) / [SceneView](SceneView.md) / [Inspector](Inspector.md)
- [UI モジュール](../../../Engine/Engine/UI/README.md)
