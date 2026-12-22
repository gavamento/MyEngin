# Editor/Windows/Debug — `ProfilerWindow`

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ProfilerWindow.h`](../../../../../src/Editor/Windows/Debug/ProfilerWindow.h)、[`ProfilerWindow.cpp`](../../../../../src/Editor/Windows/Debug/ProfilerWindow.cpp)、[`ProfilerWindowTabs.cpp`](../../../../../src/Editor/Windows/Debug/ProfilerWindowTabs.cpp)、[`ProfilerWidgets.h`](../../../../../src/Editor/Windows/Debug/ProfilerWidgets.h) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §9 の Profiler の行 |
| 確認したコミット | `2863e97` |

## 1. 役割

`prof::` が持つ確定済みフレームの履歴（`prof::kFrameHistory` = 240 フレーム）を表とグラフにする。計測の仕組みは [Core/Diagnostics](../../../Engine/Core/Diagnostics/README.md) を参照。フレームの途中の値は使わないので、1 つの画面の数値は同じフレームのものになる。

画面の上の帯は常に表示する。帯には、フレーム時間の要約、一時停止、平均するフレーム数（1 / 30 / 60 / 120 / 240）、重い順の並べ替え、0 の行を隠す、名前の絞り込みがある。

| タブ | 関数 | 内容 |
|---|---|---|
| 概要 | `DrawOverview` | 積み上げグラフ、フェーズの内訳、予算超過、重い項目の上位 12 件 |
| CPU | `DrawCpu`（`DrawScopes` と `DrawItems`） | スコープの木、項目別（名前別 / エンティティ別） |
| GPU | `DrawGpu` | パス別の時間 |
| 描画 | `DrawRender` | ドローコール、カリング、影、LOD。ビュー別に切り替える |
| メモリ | `DrawMemory` と `DrawGpuMemory` | 分類別の確保、GPU メモリ |
| アセット | `DrawAssets` | 非同期の待ち数、読み込み記録 |
| ジョブ | `DrawJobs` | ワーカーと呼出スレッドの稼働時間 |
| システム | `DrawSystems` | 各システムの現在値 |
| 記録 | `DrawHistory` | しきい値を超えた重いフレームの控え |

## 2. 主要な状態

| メンバー | 意味 |
|---|---|
| `selectedAge_` | 表示中のフレーム（0 = 直近）。一時停止中だけ 0 以外になる |
| `tickAge_` | スコープと項目別の行を取るフレームの位置 |
| `captureIndex_` | 表示中の控え。-1 = 履歴を表示 |
| `shownCopy_` / `tickCopy_` | 統計を作り直した時点の `prof::FrameRecord` の写し |
| `phases_` / `scopeStats_` / `gpuStats_` | 行ごとの `RowStats`（`now`、`avg`、`max`、単位 ms） |
| `scopeSelfAvg_` | 平均から直接の子の平均を引いた「自身」の時間 |
| `statsKey*_`、`statsRefreshedAt_` | 作り直しが必要かを判定するための前回の条件 |
| `memHistory_` | フレームあたりの確保回数とバイト数のリング（240 件） |
| `jobHistory_` | フレームあたりのジョブ時間のリング（240 件、行は 16 + 2） |
| `itemNameRows_` / `itemEntityRows_` | 項目別の表の行。エンティティ別は上位 40 件（`kItemEntityRows`） |

表示の設定（タブ、平均フレーム数、並べ替え、予算、記録のしきい値）は `EditorSettings` に持ち、変えるたびに `Save` する。絞り込み文字列は保存しない。

## 3. `OnImGui` の順序

```mermaid
flowchart TD
    A["SetItemTimingEnabled / SetCaptureThresholdMs"] --> B["UpdateMemoryHistory<br>UpdateJobHistory"]
    B --> C["CheckBudgets"]
    C --> D{"open"}
    D -->|"false"| E["一時停止を解除して戻る"]
    D -->|"true"| F["RefreshStatsIfNeeded"]
    F --> G["DrawHeader"]
    G --> H["選ばれたタブを描く"]
```

窓を閉じていても、確保とジョブの履歴を積み、予算超過を通知し、重いフレームの記録を続ける。項目別の計測だけは、窓が開いていて設定が on のときに限る。呼び出しごとに時計を読むコストがあるからである。

呼び出し元は `EditorApp` のみ（`profiler_.OnImGui(ctx, settings_, toasts_, selection_)`）。

## 4. 統計の作り直し

### `RefreshStatsIfNeeded`

次のどれかで `BuildStats` と `RefreshItemRows` を呼ぶ。

- 一時停止、選んだフレーム、控え、平均フレーム数、絞り込みのどれかが変わった。
- 止まっている間に、見ているフレーム番号が変わった。
- 動いている間で、前回から 0.5 秒（`kStatsRefreshSec`）たった。

毎フレーム作り直さないのは、値の近い行の順序が入れ替わり続けて読めないからである（`ProfilerWindow.h` のコメント）。概要のグラフだけは履歴を直接読むので毎フレーム動く。

### `BuildStats`

1. 平均の対象を `frames` に決める。控えを見ているときは 1。
2. スコープも項目も無いフレーム（tick が無かったフレーム）なら、60 フレーム（`kTickSearchFrames`）まで遡って、スコープのあるフレームを `tickAge_` にする。描画が 60 fps を超えると tick の無いフレームが挟まり、表が出たり消えたりするためである。
3. フェーズ時間と GPU フレーム時間の和と最大を取る。
4. 各過去フレームで、表示する行に当たるスコープを「同じ親の下の同じ名前」で探す。親が子より前に並ぶことを使い、`match` 配列に親の対応を残しながら 1 回の走査で決める。
5. CPU の平均は `frames` で割る。行が無いフレームは 0 ms として数える。
6. GPU の平均は、そのパスが走った（`ran`）フレームだけで割る。走らなかったフレームの値は前回値が残っているためである。
7. 自身の時間を `avg − 直接の子の avg の和`（下限 0）で出す。

スコープの対応付けの計算量は O(frames × 表示行数 × 過去フレームのスコープ数)。上限は 240 × 192 × 192。

`RefreshItemRows` も同じ考えで、(分類, 名前) と (分類, 名前, エンティティ) の行の平均と最大を作り、平均の重い順に並べる。名前の比較はポインタで行う。`prof` が名前の写しを持つので、同じ名前は同じポインタになる。

## 5. 概要タブ

`DrawFrameGraph` は 1 フレームを 1 本の棒にし、下から tick、描画 CPU、ImGui、ホットリロード、Present、その他の順に積む。「その他」は `frameMs` から測れた和を引いた値（下限 0）。GPU 時間は CPU と時間が重なるので積まず、線で重ねる。縦軸は下限 36 ms で、最大値の 1.1 倍まで伸びる。60 fps と 30 fps の線を引く。棒をクリックすると `prof::SetHistoryPaused(true)` して、そのフレームを選ぶ。

「重い項目」は、CPU スコープは自身の平均、GPU パスは平均で、まとめて降順に並べる。包含時間で並べると親が必ず上に来るためである（コメント）。

## 6. 予算

予算は行の右クリック（`BudgetPopup`）で編集し、`"cpu/名前"` または `"gpu/名前"` のキーで `EditorSettings::profilerBudgets` に保存する。0 を入れると削除する。

表では、予算の 80% 以上を警告色、超過をエラー色にする（`profui::BudgetColor`）。

`CheckBudgets` は直近 30 フレームの平均で判定し、超過があれば `ToastCenter::Notify` を 1 件だけ出す。通知の間隔は 10 秒以上あける。一時停止中と、履歴が 30 フレーム未満のときは判定しない。CPU は同名のスコープが複数あれば最初の 1 行を使う。

## 7. 各タブの要点

- **CPU**: 絞り込みが空なら `DrawCpuChildren` が再帰で木を描く。絞り込み中は一致した行を平らに並べる。
- **項目別のエンティティ**: 行を選ぶと `Selection::SelectOnly(fileId)` する。`FileIdComponent` の無いエンティティは選べない。ここで採番すると Play 中のワールドにコンポーネントを足すことになるからである（コメント）。破棄済みのエンティティは世代で判定する。
- **描画**: ビューの番号は `viewKey`（1 = runtime、2 = SceneView、3 = GameView）。0 は全ビューの和。オクルージョンの行は `enableOcclusionCulling` が on のときだけ出す。
- **システム**: 履歴ではなく現在値を読む。一時停止中の他のタブとは時点が違う。パーティクル、影アトラス、フロクセル、音響、レイトレは、機能が使われているときだけ節を出す。
- **メモリ**: `prof::GetMemoryStats` の累計の差をフレームの値にする。GPU は `gpumem::GetTotals` と大きい順の 24 件、`QueryVideoMemory` のプロセス全体の使用量を出す。
- **アセット**: `prof::AssetLoad` の記録を写してから表示する。記録は別スレッドからも増えるためである。
- **ジョブ**: `JobSystem::GetTimingStats` の累計 [ns] の差を ms にする。
- **記録**: 行を選ぶと `captureIndex_` を設定し、履歴を止める。止めないと新しい控えが入ってリングの添字がずれる（コメント）。

## 8. 前提と落とし穴

- 表の行の添字は `shownCopy_` / `tickCopy_` に対応する。表を描くときに `LiveShown()` を読むと、値の配列と行がずれる。
- `RefreshItemRows` の `entityScratch`、`BuildStats` の `match`、`DrawAssets` の `records` は関数内の static 配列。メインスレッド専用である。
- `scopeStats_` の平均は `selectedAge_` から数えた区間で取る。項目別の平均は `tickAge_` から数えた区間で取る。tick の無いフレームを選んだときは、2 つの区間が少しずれる。
- 計測値はシミュレーション状態でもハッシュの入力でもない。表示を変えてもリプレイは変わらない。

## 9. テスト

このウィンドウのテストは無い。`prof` の履歴、合算、控え、項目別計測は `ProfilerSelfTest` が確かめる。

## 10. 関連

- [README.md](README.md)
- [Engine/Core/Diagnostics](../../../Engine/Core/Diagnostics/README.md)、[Engine/Core/Jobs](../../../Engine/Core/Jobs/README.md)
