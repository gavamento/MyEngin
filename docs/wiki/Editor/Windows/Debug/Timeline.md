# Editor/Windows/Debug — `TimelineWindow`

| 項目 | 内容 |
|---|---|
| 対象ソース | [`TimelineWindow.h`](../../../../../src/Editor/Windows/Debug/TimelineWindow.h)、[`TimelineWindow.cpp`](../../../../../src/Editor/Windows/Debug/TimelineWindow.cpp) |
| 層 | Editor |
| 関連する仕様 | [ADR-018](../../../../adr/ADR-018-whatif-branches.md)、[engine_spec.md](../../../../../engine_spec.md) §11.3 |
| 確認したコミット | `2863e97` |

## 1. 役割

Play 中のワールドを過去の tick へ戻して観察する。分岐（捨てずに残した未来）の切り替え、入力の上書き、2 レーンのフィールド差分もここで操作する。

この窓は `TimeTravel` に要求を出すだけで、復元と再シミュレーションは `EngineLoop` が tick 境界で行う。ImGui の描画中にワールドを差し替えると、後のウィンドウが破棄済みの `EntityID` を使うからである（ヘッダのコメント）。仕組みは [Replay の TimeTravel](../../../Engine/Engine/Replay/TimeTravel.md) を参照。

`TimeTravel` が無いか Play 中でないときは案内文だけを出す。Play 開始直後でリングがまだ無いときは準備中と出す。

## 2. 状態

| メンバー | 意味 |
|---|---|
| `open` | 表示中か。既定は `false` |
| `ovrSel_` / `ovrLane_` / `ovrFrom_` / `ovrLen_` / `ovrValue_` | 上書きの入力欄。`ovrFrom_ < 0` は追加した時点の tick、`ovrLen_` の初期値は 60 tick |
| `pendingPos_` | スライダーで要求した位置。シークが 1 フレーム遅れて効く間、つまみを戻さないために使う |
| `dragTick_` | 帯のドラッグ中に直前に要求した tick。同じ要求を毎フレーム出さない |
| `inputAny_`、`inputAnyFirst_`、`inputAnyEnd_`、`inputAnyLastHash_` | 「入力があった tick」のキャッシュ |
| `diffSeenTick_` / `diffSeenMs_` | 新しい差分結果が来たら見出しを開くための控え |

`kBranchLaneColors`（8 色）と `BranchLaneColor(branchId)` はヘッダに置く。`SceneViewGhost.cpp` が同じ表を使うので、窓と Scene View の色が一致する。

## 3. 画面の構成

```mermaid
flowchart TD
    A["DrawTransport<br>先頭 / -30 / -1 / 再生停止 / step / +1 / +30 / 末尾"] --> B["範囲の行と<br>スライダー"]
    B --> C["DrawLaneStrip<br>live / 分岐 / 入力 / 上書き"]
    C --> D["直前のシークの検証結果"]
    D --> E["DrawBranchTable"]
    E --> F["DrawOverrides"]
    F --> G["DrawDiff<br>結果があるときだけ"]
```

## 4. 主要な関数

| 関数 | 処理 | 状態への書き込み |
|---|---|---|
| `Seek` | tick を `[FirstTick, EndTick]` に丸め、`PlayModeController::Pause` してから `RequestSeek` | `pendingPos_`、`TimeTravel` |
| `DrawTransport` | ボタン列と状態表示。再生は `Resume`、step は `Step` | `PlayModeController` |
| `UpdateInputCache` | 新しい tick の分だけ `inputAny_` を足す | キャッシュのみ |
| `DrawLaneStrip` | 帯の描画とクリック / ドラッグ / ホイール操作 | `Seek` |
| `DrawBranchTable` | 分岐の範囲、乖離、ゴースト表示、切替、削除、差分 | `RequestSwitch`、`DeleteBranch`、`RequestDiff`、`ghostVisible` |
| `DrawOverrides` | 入力の上書きの追加と削除 | `TimeTravel::Overrides()` |
| `DrawDiff` | `DiffReport` のタブ区切り 5 列を 4 列の表にする | なし |

`Seek` は、ホールド中に現在 tick を指す要求を出さない。再シミュレーションなしのシークは記録したハッシュと編集後のワールドを比べるだけなので、Inspector で編集した直後に帯を押すと不一致が出るからである（コメント）。

再生と停止の規則は `PlayModeController` にまとめてある。`Pause` は `TimeTravel::Hold` を呼び（tick 番号も止まる）、`Resume` は `EndScrub` を呼ぶ。`Step` はホールド中なら `RequestStep(1)` で正確に 1 tick 進める。この窓は `Hold` や `EndScrub` を直接呼ばない。

## 5. 分岐とシークの流れ

```mermaid
sequenceDiagram
    participant U as ユーザー
    participant W as "TimelineWindow"
    participant P as "PlayModeController"
    participant T as "TimeTravel"
    participant L as "EngineLoop"
    U->>W: 帯の過去の位置をクリック
    W->>P: Pause
    P->>T: Hold
    W->>T: RequestSeek(tick)
    L->>T: 次のフレームで要求を読む
    L->>L: 復元して記録入力で再シム
    L->>T: ReportSeek
    W->>T: LastSeek を表示
    U->>W: 再生
    W->>P: Resume
    P->>T: EndScrub
```

過去の tick から再開すると分岐する。記録済みの未来は分岐レーンとして残る。

## 6. 帯の描画

- 横軸は `FirstTick` から、ライブと全分岐のうち最も遠い終端まで。クリックで移動できる先はライブの終端までに限る。
- ライブの行の下にスナップショットの目盛りを打つ。分岐点の固定された 1 枚（`pinned`）は 2 px。
- 分岐の行には分岐点からの縦線と、乖離 tick の三角を描く。乖離は `FirstDivergence(kLiveLane, id)` で求める。
- 入力の行は、連続する tick を 1 つの矩形にまとめる。3600 個の矩形を積まないためである。
- ホイールは ±1 tick、Shift と併用で ±30 tick。上に回すと過去へ戻る。

`UpdateInputCache` は、末尾エントリの `hashAfter` を控えと比べる。違えばレーンが入れ替わったとみなして作り直す。古い tick が追い出されて先頭が進んだだけなら、先頭を削る。アクション定義があれば `AnyActionDown`、無ければ生のキー、マウス、パッドのボタンで判定する。

## 7. 前提と落とし穴

- **シークの検証結果を隠さない。** 再シミュレーション後のハッシュが記録と違えば、赤い表示を出す。その状態のタイムラインは実際の実行と一致していない。
- **入力の上書きはシミュレーションに効く。** 適用は `EngineLoop` の入力置換の後ろで、ライブレーンだけに効く（`TimeTravel.h` のコメント）。
- **C# スクリプトの状態は巻き戻らない。** リングに載るのはシミュレーション側の状態だけである。窓の下にその注記を出す。
- 分岐の削除は表のループの外で行う。`Branches()` を回している間に縮めないためである。
- `FormatTimecode` は `mm:ss:ff` を 60 Hz で出す表示専用の変換。分は 60 で折り返さない。

## 8. テスト

この窓のテストは無い。リングと分岐の性質は Replay 側のテストと CLI プローブが確かめる（[Replay](../../../Engine/Engine/Replay/README.md)）。

## 9. 関連

- [README.md](README.md)
- [TimeTravel](../../../Engine/Engine/Replay/TimeTravel.md)
