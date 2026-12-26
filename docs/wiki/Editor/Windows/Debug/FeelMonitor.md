# Editor/Windows/Debug — `FeelMonitorWindow`

| 項目 | 内容 |
|---|---|
| 対象ソース | [`FeelMonitorWindow.h`](../../../../../src/Editor/Windows/Debug/FeelMonitorWindow.h)、[`FeelMonitorWindow.cpp`](../../../../../src/Editor/Windows/Debug/FeelMonitorWindow.cpp) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §10.15、§9、[ADR-035](../../../../adr/ADR-035-game-feel.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

手触りの演出が「何が、いつ、何を出しているか」を 1 つの窓で見る。観測の節は読むだけで、シミュレーションの状態を書かない。仕組みは [Engine/Engine/Feel](../../../Engine/Engine/Feel/README.md) を参照。

書き換えるのは次の 2 つ。

- 調整の節。留めた欄のコンポーネントのメモリを直接書く。
- 「エディタでは揺れを切る」。`EditorSettings::feelMuteCamera` を保存する。`EditorApp` が毎フレーム `EngineContext::feelMuteCamera` に写すので、窓を閉じていても効く。描画にだけ影響する。

## 2. 型と公開関数

| 名前 | 内容 |
|---|---|
| `FeelPinRequest` | Inspector の「手触りモニタに追加」の依頼（`fileId`、`component`、`field`） |
| `IsFeelPinnable(field)` | 留められる欄か。`Float`、`Int32`、`UInt32`、`Bool`、`Float2`、`Float3`、`Float4`、`Color` で、`kFieldReadOnly` と `kFieldHidden` が無いもの |
| `AddFeelPin(settings, sceneKey, request)` | 個人設定の `feelPins` に足して `Save` する。`fileId` が 0 か名前が空、または同じ組が既にあれば `false` |
| `FeelMonitorWindow::OnImGui` | 描画。`sceneKey` は開いている文書（シーンかアクター）のパス |
| `TakePendingOpenFieldSource` | Shift+クリックされた C++ スクリプトの欄の依頼を取り出す |

留めた欄は（文書パス、`fileId`、コンポーネント名、欄名）で特定する。名前で指すので、エディタを再起動しても残る。

## 3. 表示する内容

| 節 | 読む元 | 内容 |
|---|---|---|
| 調整 | `EditorSettings::feelPins` | この文書の留めた欄の編集 |
| 時間効果 | `Scene::Time()`（`TimeControl`） | `freezeTicks`、`CurrentSlowPercent()`、`slowHoldTicks`、`slowRecoverLeft`、`scalePercent` |
| 再生中の手触り | `Scene::Feel()`（`FeelState`） | 有効なスロットの名前、強さ、経過 / 持続 tick、チャネル |
| いまの出力 | `EvaluateFeel(fs, 1.0f, FeelOutputScale{})` | カメラのずらしと回転、FOV、振動、ビネット、露出 |
| 先行入力 | `Scene::InputBuffer()` | `bufferTicks` を持つアクションの受付の残り。レーン 0 だけ |

スロットの名前は、`sourceKey` が 0 ならコードで作ったもの、`feellib::ResolveName` で引ければプリセット名、引けなければ 16 桁の 16 進数にする。

## 4. 留めた欄の編集

```mermaid
flowchart TD
    A["feelPins を順に処理"] --> B{"この文書のピンか"}
    B -->|"いいえ"| A
    B -->|"はい"| C["ResolvePin<br>fileId から Entity、型、欄を引く"]
    C --> D{"見つかったか"}
    D -->|"いいえ"| E["見つからないと表示"]
    D -->|"はい"| F["DrawPinnedValue<br>コンポーネントのメモリを編集"]
    F --> G["掴んだ時に CaptureBefore<br>離した時に CaptureAfter"]
```

`ResolvePin` が返すポインタは、そのフレームの中だけ有効である。C# のコンポーネントは欄の値を managed 側が持つので対象外にする。

Undo は Inspector の欄と同じ形にする。掴んだ時の値と離した時の値で 1 件にし、値を変えずに離したら `CancelRecord` する。widget の種類、ドラッグ速度（既定 0.05）、範囲も Inspector に合わせる。

ピンを外す操作（`x`）は、一覧を回し終えてから適用する。途中で消すと後ろの行の添字と ImGui の ID がずれるからである。

## 5. 前提と落とし穴

- Play 中の編集は、Inspector と同じく Stop で巻き戻る。
- 表の値は最新 tick の状態を `alpha = 1.0` で評価したもの。画面の描画は補間した値を使う。
- 訳文は `printf` の書式にせず、引数かラベルとして渡す（AGENTS.md §4.3）。

## 6. テスト

[`FeelMonitorSelfTest.cpp`](../../../../../src/Editor/Windows/Debug/FeelMonitorSelfTest.cpp) の `RunFeelMonitorSelfTest`（スイート名 `feelmonitor`、Fast 層）。ImGui の描画は対象外。

| 固定している性質 |
|---|
| 留められる欄の型とフラグ |
| 同じ欄を二重に足さない。別のシーン、エンティティ、欄は別のピンになる |
| 欠けた依頼は拒否する |
| `editor_settings.json` の保存と読み込みで順序が保たれる |
| 壊れた項目は読み飛ばし、正しい項目と他のキーは残る |

## 7. 関連

- [README.md](README.md)
- [Engine/Engine/Feel](../../../Engine/Engine/Feel/README.md)
