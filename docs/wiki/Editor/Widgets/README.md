# Editor/Widgets — 窓をまたいで使う UI 部品

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Widgets/`](../../../../src/Editor/Widgets/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) 9 章、[ADR-035](../../../adr/ADR-035-game-feel.md)（カーブ編集） |
| 確認したコミット | `2863e97` |

## 1. 役割

独立した窓ではなく、複数の窓や `EditorApp` が使う ImGui の部品を置く。ツールバーとステータスバー、通知、生成メニュー、カーブと Properties と差分の表示、色とアイコンの決まりである。

## 2. ページの一覧

| ページ | 内容 |
|---|---|
| このページ | 構成、ツールバー、ステータスバー、通知、共通部品、コンポーネントの見た目 |
| [CreateMenu.md](CreateMenu.md) | Create メニュー |
| [編集部品.md](編集部品.md) | カーブ編集、Properties、差分表示 |

## 3. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`CreateMenu.h`](../../../../src/Editor/Widgets/CreateMenu.h) / [`.cpp`](../../../../src/Editor/Widgets/CreateMenu.cpp) | 組み込みオブジェクトの生成とメニュー |
| [`CreateMenuSelfTest.h`](../../../../src/Editor/Widgets/CreateMenuSelfTest.h) / [`.cpp`](../../../../src/Editor/Widgets/CreateMenuSelfTest.cpp) | 入力欄のフォント選びの回帰テスト |
| [`CurveEditorWidget.h`](../../../../src/Editor/Widgets/CurveEditorWidget.h) / [`.cpp`](../../../../src/Editor/Widgets/CurveEditorWidget.cpp) | `MyeCurve` の編集 |
| [`DiffView.h`](../../../../src/Editor/Widgets/DiffView.h) / [`.cpp`](../../../../src/Editor/Widgets/DiffView.cpp) | Hunk の差分表示 |
| [`EditorComponentCatalog.h`](../../../../src/Editor/Widgets/EditorComponentCatalog.h) / [`.cpp`](../../../../src/Editor/Widgets/EditorComponentCatalog.cpp) | コンポーネントのアイコン、分類、日本語名 |
| [`EditorToolbar.h`](../../../../src/Editor/Widgets/EditorToolbar.h) / [`.cpp`](../../../../src/Editor/Widgets/EditorToolbar.cpp) | 上部のツールバー |
| [`EditorWidgets.h`](../../../../src/Editor/Widgets/EditorWidgets.h) / [`.cpp`](../../../../src/Editor/Widgets/EditorWidgets.cpp) | トグル、オーバーレイ、アイコン、バッジ |
| [`PropertiesWidget.h`](../../../../src/Editor/Widgets/PropertiesWidget.h) / [`.cpp`](../../../../src/Editor/Widgets/PropertiesWidget.cpp) | シェーダの Properties の編集 |
| [`StatusBar.h`](../../../../src/Editor/Widgets/StatusBar.h) / [`.cpp`](../../../../src/Editor/Widgets/StatusBar.cpp) | 下部のステータスバー |
| [`ToastCenter.h`](../../../../src/Editor/Widgets/ToastCenter.h) / [`.cpp`](../../../../src/Editor/Widgets/ToastCenter.cpp) | 通知 |

## 4. 全体図

```mermaid
flowchart LR
    App["EditorApp::OnImGui"] --> TB["EditorToolbar"]
    App --> SB["StatusBar"]
    App --> TC["ToastCenter"]
    TB --> PM["PlayModeController"]
    Wins["各ウィンドウ"] --> EW["EditorWidgets"]
    Wins --> CM["DrawCreateMenuItems"]
    Wins --> Cat["EditorComponentCatalog"]
    Wins --> Parts["Curve / Properties / DiffViewer"]
```

## 5. `EditorToolbar`

`OnImGui` は `BeginViewportSideBar` で上端の帯を取るので、`DockSpaceOverViewport` より前に呼ぶ。戻り値の true は「レイアウトを既定に戻す」が選ばれたことを表す。

| 位置 | 内容 |
|---|---|
| 左 | ギズモの移動・回転・拡縮とローカル / ワールド。状態は `SceneViewWindow` と共有 |
| 左（Actor 編集中） | 戻る、名前（未保存は `*`）、保存。`ActorEditBar` の `exitRequested` / `saveRequested` で通知 |
| 中央 | Play、Stop、Pause、Step、30 Tick の巻き戻し |
| 右 | レイアウトのメニュー（`LayoutManager::DrawToolbarUi`） |

```mermaid
flowchart TB
    P["Play ボタン"] --> P1["選択を解除し<br>Undo の Play 区間を開始"]
    P1 --> P2["playMode.Play"]
    P2 --> P3["simSessionResetRequested"]
    S["Stop ボタン"] --> S1["選択を解除し playMode.Stop"]
    S1 --> S2["Play 中の Undo を破棄"]
    S2 --> S3["音とコンピュートバッファを片付ける"]
```

- `simSessionResetRequested` は、エンジン側の持ち越し状態と Tick 番号を Runtime の起動と同じ状態にするよう `EngineLoop` に頼む。
- 専用サーバのクライアント中は Play、Pause、Step を無効にする。Stop は `netLeaveRequested` でセッションを抜ける。
- Actor 編集中は Play 系を無効にする。Play はシーンを保存して読み直すので、ミニシーンの内容が壊れる。
- 巻き戻しは `Pause` してから `TimeTravel::RequestSeek` する。
- Play 中は帯をオレンジにし、ビューポートの外周に 2px の枠を描く。

## 6. `StatusBar`

下端の帯に、左へ最新ログ 1 行（クリックで Console を開く）、右へプロジェクト名、シーン名（未保存は `*`）、エンティティ数、FPS、Play の状態を出す。
ログは `logCursor_` を使って増分で読む。Console とは別の読み位置を持つ。
FPS は `ctx.timings.frameMs` から計算した描画 Frame の値である。

## 7. `ToastCenter`

| 定数 | 値 | 意味 |
|---|---|---|
| `kMaxToasts` | 6 | 同時に積む数。超えたら古い順に消す |
| `kAggregateThreshold` | 3 | 1 回の収集で Warn と Error の合計がこれを超えたら件数にまとめる |
| `kFadeSeconds` | 0.5 秒 | 消える前のフェード |
| `kAnchorMargin` | 10 px | 基準点からの余白 |

`Notify(level, text, seconds)` は、同じ文言が表示中なら時間だけを延ばす。
`OnImGui(anchorRight, anchorBottom)` は Warn / Error のログを `CollectLogs` で拾い、矩形の右下から上へ積む。クリックで消える。全ウィンドウの後に呼んで最前面にする。
残り時間は `io.DeltaTime`（描画の時間）で減らす。sim には影響しない。
`WindowIds` は通知窓の ImGui ID で、埋め込みブラウザの重なり判定が除外に使う。
集約の文言は日本語の直書きで、`Tr()` を通していない。

## 8. `EditorWidgets`

ツールバー類の寸法と色をここにそろえる。

| 関数 | 用途 |
|---|---|
| `ToolbarToggle(label, on, tooltip, mode)` | ON の色を 3 状態とも指定する。`mode = true` は別モードに入るトグル |
| `ToolbarSeparator` / `IconMenuItem` | 縦の区切り、アイコン付きメニュー |
| `BeginToolbarOverlay` / `EndToolbarOverlay` | ビューポート上に浮く帯。戻り値に関係なく End を呼ぶ |
| `DrawItemIconLabel` / `DrawSelectableIconLabel` / `ReserveItemIconLabel` | 色付きアイコンと通常色の文字を重ね描きする |
| `FileTypeIcon` / `FolderIcon` | ファイル種別のアイコン。`AssetDatabase::ClassifyPath` が先、次に拡張子 |
| `ScmBadgeColor` / `ScmStateIcon` / `DrawScmTileBadge` | Source Control の状態の色と印。色の表はここ 1 か所 |

`ToolbarFlow` は狭いパネルでツールバーをグループ単位に折り返す。次のグループの幅は描く前に分からないので、前の Frame の実測幅で改行を決める。
`Reserve...` は Dummy を置くので直前のアイテムが変わる。クリックやツールチップを処理した後で呼ぶ。
`DrawItemIconLabel` は ImGui 1.92 の文字位置の式を再現している。ImGui を更新して位置がずれたら確認する。
状態の色に Accent 系は使わない。Accent は選択と ON の色である。

## 9. `EditorComponentCatalog`

`ComponentRegistry` を変えずに、名前から `{icon, category, ja}` を引く表を持つ。

- 表にない名前は `{ICON_FA_CODE, "Scripts"}` になる。
- `ComponentDisplayName` は英語モードか未登録なら名前をそのまま返す。
- カテゴリのキーは英語固定で、照合にも使う。表示は `ComponentCategoryLabel` で訳す。
- `EntityIconInfoFor` は、TypeId 順で最初の「非表示でも General でもない」コンポーネントを代表にする。なければ丸。

組み込みコンポーネントを足したら、この表にも行を足す。足さないと Scripts 扱いで表示される。

## 10. テスト

| テスト | 固定している性質 |
|---|---|
| [`CreateMenuSelfTest.cpp`](../../../../src/Editor/Widgets/CreateMenuSelfTest.cpp)（`createmenu`） | [CreateMenu.md](CreateMenu.md) を参照 |
| [`SourceControlSelfTest.cpp`](../../../../src/Editor/SourceControl/SourceControlSelfTest.cpp) | 状態バッジの色 |
| [`ChangeViewSelfTest.cpp`](../../../../src/Editor/ChangeTracking/ChangeViewSelfTest.cpp) | 差分の行の組み立てと表示 |

`EditorToolbar`、`StatusBar`、`ToastCenter`、`CurveEditorWidget` 専用の SelfTest は Widgets フォルダにない。

## 11. 関連

- [Editor/App](../App/README.md)、[Editor/Scene](../Scene/README.md)、[Editor/Asset](../Asset/README.md)
