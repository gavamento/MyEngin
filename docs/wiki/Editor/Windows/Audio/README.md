# Editor/Windows/Audio — Audio Mixer と Sound Generator

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/Windows/Audio/`](../../../../../src/Editor/Windows/Audio/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md)（M45、M93f の文書 Undo） |
| 確認したコミット | `2863e97` |

## 1. 役割

音を扱う 2 つのツール窓。どちらも既定は非表示で、Window メニューから開く。

- `AudioMixerWindow`: バスの音量、ミュート、ソロ、リバーブ、バス構成を編集し、`.mixer.json` に保存する。
- `SoundGenWindow`: 効果音を手続き的に合成し、試聴して `.wav` に書き出す。

再生とミキシングは `AudioSystem`、波形の合成は `SynthCore` が受け持つ（[Playback](../../../Engine/Engine/Audio/Playback/README.md)、[Synth](../../../Engine/Engine/Audio/Synth/README.md)）。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`AudioMixerWindow.h`](../../../../../src/Editor/Windows/Audio/AudioMixerWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Audio/AudioMixerWindow.cpp) | ミキサー |
| [`SoundGenWindow.h`](../../../../../src/Editor/Windows/Audio/SoundGenWindow.h) / [`.cpp`](../../../../../src/Editor/Windows/Audio/SoundGenWindow.cpp) | 効果音の合成 |

## 3. 全体図

```mermaid
flowchart LR
    AB["AssetBrowserWindow"]
    MW["AudioMixerWindow"]
    SG["SoundGenWindow"]
    AS["AudioSystem<br>実行中のバス"]
    ML["MixerLibrary<br>.mixer.json"]
    UNDO["UndoStack<br>文書 Undo"]
    SC["SynthRender<br>WriteWavToFile"]
    AB -->|".mixer.json を開く"| MW
    AB -->|"表示中のフォルダ"| SG
    MW <-->|"読み書き"| AS
    MW -->|"Save"| ML
    MW --> UNDO
    SG --> SC
    SG -->|"試聴"| AS
```

呼び出し元は `EditorApp`。`audioMixer_.OnImGui(ctx, undo_)` と `soundGen_.OnImGui(ctx, assetBrowser_.CurrentDir())` を毎フレーム呼ぶ。

## 4. AudioMixerWindow

### 編集の考え方

編集対象は `AudioSystem` の実行中の状態そのものである。窓は毎フレーム実行中の値を読み、変更を直接書く。アセットと実行中のどちらが正かという二重管理を避けるためである（ヘッダのコメント）。`.mixer.json` は Save を押したときだけ書き換わる。

反映の仕方は 2 通りある。

| 変更 | 呼ぶもの | 反映 |
|---|---|---|
| 音量、ミュート、ソロ、リバーブ送り、リバーブ | `SetBusVolumeDb` などの setter | すぐ。voice は作り直さない |
| バスの追加、削除、改名、親変更、切替、既定に戻す | `ApplyMixer` | 次の `AudioSystem::Update` でグラフを作り直す |

`ApplyMixer` は `ValidateMixer` に通らない構成を拒否し、今のグラフを残す。

### メンバー

| メンバー | 意味 |
|---|---|
| `audio_` / `mixers_` | 未保存の判定に使う参照。窓を一度も描いていなければ `nullptr` |
| `renaming_` / `renameFocus_` / `renameBuf_` | 名前を編集中のバス（-1 = なし） |
| `status_` | 直近の操作の結果 |
| `undo_` | `OnImGui` の間だけ有効な `UndoStack` |
| `docOpPushed_` | この枠でバス構成の操作を Undo に積んだか |
| `docUndo_` | 連続操作を 1 件にまとめる `DocUndoRecorder` |

### 画面

バス 1 本を縦の列（`DrawStrip`）にする。上から、名前（クリックで改名、Enter で確定）、親のコンボ、フェーダとメーター、dB 値、M / S、リバーブ送り、削除。下部（`DrawFooter`）に、使う `.mixer.json`、バスの追加、保存、既定に戻す、リバーブのプリセットと Wet/Dry がある。

| 定数 | 値 | 意味 |
|---|---|---|
| `kStripWidth` | 104 px | 1 列の幅 |
| `kFaderHeight` | 120 px | フェーダの高さ。大きくすると下のボタンが窓からはみ出す |
| `kMeterFloorDb` / `kMeterTopDb` | -48 / +6 dB | メーターの表示範囲 |
| `kMinDb` / `kMaxBusDb` | -80 / +12 dB | フェーダの範囲 |

メーターは dB で描く。線形だと小さい音量が見えないからである。0 dBFS に達すると赤、高さが 0.78（約 -6 dB）を超えると黄色にする。値は `PollBusMeters(DeltaTime)` を窓が開いている間だけ呼んで更新する。

制約。

- 親のコンボには、自分と子孫を出さない（`IsDescendantOf`）。閉路になるからである。
- ルートのバスは、削除とリバーブ送りができない。
- バスを削除すると、子は削除したバスの親に付け替える。
- 改名すると子の親参照も書き換える。`.sound.json` はバス名で参照するので、古い名前の参照は既定のバスに落ちる。窓はその旨を表示する。
- 新しいバス名は `New Bus`、重なれば `New Bus 2` のようにする（`UniqueBusName`）。
- 音響（`AcousticAudio`）がリバーブを上書きしている間は、コンボは資産の値を指したままで、注記を出す。

### Undo

```mermaid
flowchart TD
    A["フレーム頭の<br>ミキサーを JSON にする"] --> B["列と下部を描く"]
    B --> C{"構成を変える操作をしたか"}
    C -->|"はい"| D["PushTopologyOp<br>前後の JSON を 1 件積む"]
    C -->|"いいえ"| E["DocUndoRecorder::Observe"]
    E --> F{"操作中の項目があるか"}
    F -->|"ある"| G["待つ"]
    F -->|"ない"| H["変化があれば 1 件積む"]
```

構成の操作はその場で積む。`ApplyMixer` は次の `Update` まで反映されないので、フレーム末の差分では拾えないからである。Undo は `ApplyMixer` で戻す。戻るのはバス構成と値だけで、アクティブな `.mixer.json` の選択は戻らない。

### 保存と未保存の判定

`Save` は `CurrentMixer()` を取り、`hash`、`name`、`path` はアセットの値を保って `MixerLibrary::SaveToFile` する。成功したら `scmhint::Changed` を呼ぶ。

`HasUnsavedChanges` は Save と同じ形の JSON を作り、`TextDiffersFromDisk` でファイルと比べる。`EditorApp` が保存確認とソース管理の判定に使う。

## 5. SoundGenWindow

### メンバー

| メンバー | 意味 |
|---|---|
| `params_` | `SynthParams`（波形、周波数の始点と終点、長さ、振幅、デューティ、ADSR、サンプルレート、ch、ノイズの seed） |
| `clip_` / `dirty_` | 合成結果と、作り直しが必要かの印 |
| `peakMin_` / `peakMax_` / `peakColumns_` | 波形の描画用。ピクセル列ごとの最小と最大 |
| `clipSerial_` / `peakSerial_` | 合成し直した回数。描画用の値の無効化に使う |
| `previewHandle_` | 試聴中の再生ハンドル |
| `saveName_` / `status_` | 保存名と直近の結果 |

### 処理の流れ

```mermaid
flowchart LR
    A["プリセットか<br>スライダー"] --> B["dirty_ = true"]
    B --> C["EnsureRendered<br>SynthRender"]
    C --> D["DrawWaveform"]
    C --> E["Preview<br>RegisterClip して Play"]
    C --> F["Save<br>WriteWavToFile<br>LoadClipFile"]
```

`ApplyPreset` は `params_` を既定に戻してから値を入れる。プリセットは Jump、Coin、Explosion、Laser の 4 つ。

長さは最大 10 秒（`kMaxDurationSec`）。直接入力はドラッグの範囲で制限されないので、変更後にもう一度丸める。

波形の描画は、列 c が担当するサンプル範囲 `[c·N/W, (c+1)·N/W)` の最小と最大を縦線にする（N はフレーム数、W は列数）。第 1 チャンネルだけを見る。計算は O(N) で、列数か波形が変わったときだけやり直す。

`SynthRender` は同じ `params_` なら同じ波形を返す。ノイズは `Pcg32` に `noiseSeed` を与える。Shuffle は seed に定数 `0x9E3779B97F4A7C15` を足すだけなので、同じ操作列なら同じ音になる。

試聴は専用の `kPreviewClipId` に登録して UI バスで鳴らす（優先度 255）。`RegisterClip` は差し替える前にそのクリップの voice を止めるので、再生中のデータを書き換えない。

保存先はアセットブラウザの表示中フォルダ、空なら `ctx.assetsRoot` の下の `audio`。ファイル名から使えない文字を除き（`SanitizeStem`）、同名があれば ` (N)` を付ける。`FindAssetsRoot()` を使わないのは、プロジェクトを開いているときにエンジン側へ書かないためである。

## 6. 前提と落とし穴

- ミキサー窓の変更は、保存しなくても実行中の音に反映される。
- 同じフレームにバス構成の操作を 2 回行うと、2 回目は 1 回目の前の構成を元にする。`CurrentMixer` は反映前の状態を返すからである。今の UI はボタン 1 回につき 1 操作である。
- `SoundGenWindow::Save` の連番は 999 まで。すべて使われていると ` (999)` を上書きする。
- `SoundGenWindow` は `.wav` を書いてもソース管理への通知をしない（engine_spec.md にも記載がある）。
- どちらの窓も、状態の文（`status_`）と一部のボタン名が英語の固定文字列で、`Tr()` を通していない。

## 7. テスト

このフォルダの窓のテストは無い。合成、ミキサーの検証、再生は Engine 側の `AudioSelfTest` などが対象である（[Playback](../../../Engine/Engine/Audio/Playback/README.md)）。

## 8. 関連

- [Engine/Engine/Audio](../../../Engine/Engine/Audio/README.md)
- [Editor/Undo](../../Undo/README.md)、[Editor/Windows/Asset](../Asset/README.md)
