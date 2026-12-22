# Editor/App — エディタの起動とメインループへの組み込み

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/App/`](../../../../src/Editor/App/) |
| 層 | Editor |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) 9 章、[ADR-026](../../../adr/ADR-026-device-lost-recovery.md)（デバイス消失）、[ADR-040](../../../adr/ADR-040-embedded-browser.md)、[ADR-043](../../../adr/ADR-043-look-window.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

`Editor.exe` のエントリポイントと、エディタ本体 `EditorApp` を持つ。

- コマンドラインを解釈し、ヘッドレスの CLI 処理か、プロジェクト選択画面か、エディタ本体かを選ぶ
- `IEngineApp` を実装して `EngineLoop` に載る。Play 制御、各ウィンドウの描画順、シーンの保存と切り替えを受け持つ
- 起動スプラッシュ、個人設定の保存、レイアウト、子プロセス、デバイス消失時の退避保存などの補助

次は受け持たない。

- ループそのもの、固定 60 Hz の Tick → [Engine/Loop](../../Engine/Engine/Loop/README.md)
- 各ウィンドウの中身 → `src/Editor/Windows/`
- アセットのファイル操作 → [Editor/Asset](../Asset/README.md)
- 選択、Play/Stop、カメラ操縦などの状態 → [Editor/Scene](../Scene/README.md)
- ツールバー、ステータスバー、共通部品 → [Editor/Widgets](../Widgets/README.md)

## 2. ページの一覧

| ページ | 内容 |
|---|---|
| このページ | 構成ファイル、全体図、補助の型と関数、テスト |
| [起動.md](起動.md) | `wWinMain` の分岐、CLI フラグ、起動スプラッシュ |
| [EditorApp.md](EditorApp.md) | `EditorApp` のメンバー、`IEngineApp` の各フック、Frame 内の順序 |
| [文書の保存と切り替え.md](文書の保存と切り替え.md) | 未保存の判定、保存、確認モーダル、外部変更、ミニシーン編集 |

## 3. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`EditorMain.cpp`](../../../../src/Editor/App/EditorMain.cpp) | `wWinMain`。CLI の解釈と起動経路の選択 |
| [`EditorApp.h`](../../../../src/Editor/App/EditorApp.h) / [`.cpp`](../../../../src/Editor/App/EditorApp.cpp) | エディタ本体 |
| [`ChildProcess.h`](../../../../src/Editor/App/ChildProcess.h) / [`.cpp`](../../../../src/Editor/App/ChildProcess.cpp) | 窓を出さない子プロセスの起動と終了確認 |
| [`DeviceLostRescue.h`](../../../../src/Editor/App/DeviceLostRescue.h) / [`.cpp`](../../../../src/Editor/App/DeviceLostRescue.cpp) | 復旧できないデバイス消失のときのシーン退避保存 |
| [`DiskCompare.h`](../../../../src/Editor/App/DiskCompare.h) / [`.cpp`](../../../../src/Editor/App/DiskCompare.cpp) | 「Save で書くはずの内容」とディスクの比較 |
| [`EditorSettings.h`](../../../../src/Editor/App/EditorSettings.h) / [`.cpp`](../../../../src/Editor/App/EditorSettings.cpp) | プロジェクトごとの個人設定 |
| [`EditorGlobalSettings.h`](../../../../src/Editor/App/EditorGlobalSettings.h) / [`.cpp`](../../../../src/Editor/App/EditorGlobalSettings.cpp) | マシン共通の設定 |
| [`LayoutManager.h`](../../../../src/Editor/App/LayoutManager.h) / [`.cpp`](../../../../src/Editor/App/LayoutManager.cpp) | 名前付きレイアウトの保存と読み込み |
| [`OwnSaveRecord.h`](../../../../src/Editor/App/OwnSaveRecord.h) / [`.cpp`](../../../../src/Editor/App/OwnSaveRecord.cpp) | 自分の保存を外部変更と区別するためのファイルの印 |
| [`ShortcutHub.h`](../../../../src/Editor/App/ShortcutHub.h) | キーボードショートカットの表 |
| [`StartupSplash.h`](../../../../src/Editor/App/StartupSplash.h) / [`.cpp`](../../../../src/Editor/App/StartupSplash.cpp) | 起動スプラッシュ（専用スレッド + Direct2D） |
| [`StartupMoebius.h`](../../../../src/Editor/App/StartupMoebius.h) / [`.cpp`](../../../../src/Editor/App/StartupMoebius.cpp) | スプラッシュに描くメビウスの輪の線分生成 |

## 4. 全体図

```mermaid
flowchart TB
    Main["wWinMain<br>EditorMain.cpp"] -->|"CLI 処理"| Exit["終了コードを返す"]
    Main -->|"裸起動"| Hub["プロジェクト選択画面"]
    Main -->|"通常起動"| Loop["EngineLoop::Run"]
    Main --> Splash["StartupSplash"]
    Loop -->|"IEngineApp のフック"| App["EditorApp"]
    App --> Play["PlayModeController"]
    App --> Doc["Selection と UndoStack"]
    App --> Win["各ウィンドウ"]
    App --> Set["EditorSettings と LayoutManager"]
    App --> Ext["scm_ と changeTracking_"]
```

## 5. 補助の型と関数

### 5.1 `EditorSettings`（プロジェクトごとの個人設定）

`<project>\.mye\editor_settings.json` に保存する。プロジェクトなしの起動では `assets\` 直下に置く（`EditorApp::OnStart` が置き場を決める）。
`project_settings.json` は git に載ってチームで共有されるので、個人の好みはここに置く。

| 主なメンバー | 既定値 | 意味 |
|---|---|---|
| `lastScenePath` | 空 | 最後に開いた / 保存したシーン（UTF-8） |
| `externalEditorCmd` | `{vs}`（`kExternalEditorVisualStudio`） | スクリプトを開く方法 |
| `snapTranslate` / `snapRotateDeg` / `snapScale` | 0.5 / 15 / 0.1 | ギズモのスナップ量 |
| `camMoveSpeed` | 6.0 | Scene View カメラの移動速度 |
| `scmAutoFetch` / `scmFetchIntervalMin` | true / 5 分 | 背景 fetch |
| `particleCompareMode` / `particleCompareOffsetX` / `particleCpuSimd` | false / 4.0 / true | パーティクルの調査用 |
| `feelMuteCamera` | false | Play 中のカメラの揺れを切る。sim と録画に影響しない |
| `gameViewPreset` / `gameViewUserPresets` | `free` / 空 | Game ビューの解像度 |
| `feelPins` | 空 | 手触りモニタへ留めたフィールド。名前で持つ |
| `changeTrackingEnabled` | false | AI Change Tracking を使うか |
| `profiler*` | — | Profiler 窓の表示と予算 |
| `gameLift` | — | GameLift 窓の入力値。認証トークンは持たない |

- `Load(dir)` はファイルがなければ何もしない。各キーは `root.value(key, 現在値)` で読むので、足りないキーは既定値のままになる。
  配列の要素は 1 件ずつ型を確かめ、壊れた要素だけを捨てる。
- `externalEditorCmd` が旧既定値 `code -g {file}:{line}`（`kLegacyExternalEditorCmd`）と完全一致するときだけ、`{vs}` へ移す。
- `Save()` は既存の JSON を読み直し、自分のキーだけを上書きする。知らないキーは残る。

### 5.2 `EditorGlobalSettings`（マシン共通の設定）

`%LOCALAPPDATA%\MyEngine\editor_global.json`。`MachineLocalDir()` が場所を返し、`LOCALAPPDATA` が取れなければ exe の隣を使う。
プロジェクト選択画面はプロジェクトが未確定の状態で描くので、UI 言語などはプロジェクト配下に置けない。

中身は UI 言語 `uiLanguage`、更新の自動確認、ブラウザ窓の選択、ターミナル窓の設定。保存は `EditorSettings` と同じマージ方式。
窓の設定を書くとき `EditorApp::OnImGui` は、先に `Load()` してから自分のキーだけを変える。

### 5.3 `LayoutManager`

1 レイアウトは `<name>.ini`（ImGui のドック設定）と `<name>.panels.json`（パネルの開閉）の 2 ファイル。
ini はウィンドウの開閉を持たないので、`EditorApp` の `open` フラグを別ファイルに保存する。

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Init(dir, panels)` | 保存先と `PanelBinding`（キー名と `bool*`）の一覧を受け取る |
| `DrawToolbarUi()` | ボタン、ポップアップ、名前入力モーダルを描く。「リセット (既定)」で true |
| `ApplyPendingLoad()` | 予約されたレイアウトを読み込む |

読み込みは予約と実行を分けている。`LoadIniSettingsFromDisk` は、どの `ImGui::Begin` よりも前に呼ばないと同じ Frame でドックに反映されないため、`EditorApp::OnImGui` の前半で `ApplyPendingLoad` を呼ぶ。
保存名は末尾の空白とドットを落とし、空か `\/:*?"<>|` を含む名前は拒否する。`ListLayouts` はポップアップを開いている間だけディレクトリを走査する。

### 5.4 `ShortcutHub`

`Shortcut` enum と、`kChords`（`ImGuiKeyChord`）、`kLabels`（表示文字列）の 2 配列を持つ。3 つの並びを一致させる必要がある。割り当ての変更機能はない。
`Pressed(s)` は `ImGui::IsKeyChordPressed` を返すだけなので、テキスト入力中の抑止は呼び出し側（`EditorApp::HandleShortcuts`）が行う。

### 5.5 `ChildProcess`

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `StartChildProcess(cmdline, workDir, logPath, logTag, forWhat)` | stdout / stderr を `logPath`、stdin を `NUL` にして `CREATE_NO_WINDOW` で起動 → プロセスハンドル（失敗は nullptr） |
| `PollChildProcess(process, exitCode)` | 待たずに確認 → 終了済みなら true と終了コード |
| `CloseChildProcess(process)` | ハンドルを閉じる |

stdin を `NUL` にするのは、bat の `pause` が EOF を読んで抜けるようにするため。
呼び出し元は `EditorApp` の 2 つの自動ビルド（[Editor/Asset](../Asset/README.md) の `StartGameLogicBuild` / `StartCollabBuild` 経由）、`PerformanceCompareWindow`、`BuildSettingsWindow`、GameLift の `ServerPackage`。

### 5.6 `DiskCompare`

`TextDiffersFromDisk(path, inMemory)` は、窓が持つ直列化済みの文字列とファイルを比べる。
Animation などの窓は編集のたびにメモリ上のアセットを直接書き換え、Save でだけ書き出す。dirty フラグを足すと立て忘れが起きるので、毎回照合する方式にしている（ヘッダのコメント）。

- 比較の前に `\r` を除き、末尾の改行・空白・タブを落とす。テキストモードで書いた CRLF を差分にしないため。
- `path` が空なら false。
- ファイルがないときは `whenMissing` と比べる。3 引数版は、直列化器が空の状態でも非空の文字列を返す文書（`InputActions` など）に使う。
- 呼び出し元は Animation / Animator / Animation Preview / Audio Mixer / Project Settings の各窓。

### 5.7 `OwnSaveRecord`

ファイル監視の通知は保存より後に届く。その間に編集を続けると、自分の保存が「未保存のシーンへの外部変更」に見える。
そこで保存直後のサイズと最終更新時刻（`FileStamp`）を、正規化したパスをキーにして控える。

| 関数 | 内容 |
|---|---|
| `Note(path)` | 保存直後の印を控える。読めなければ古い印を消す |
| `Matches(noted, current)` | 両方が有効で一致するか（純関数） |
| `MatchesNow(path)` | いまのファイルが控えた印と同じか |

使い方は [文書の保存と切り替え.md](文書の保存と切り替え.md)。

### 5.8 `DeviceLostRescue`

| 関数 | 内容 |
|---|---|
| `RescueTimestamp()` | ローカル時刻 `YYYYMMDD-HHMMSS` |
| `RescueSceneName(scenePath)` | ファイル名の最初の `.` より前。空なら `scene` |
| `SaveRescueScene(json, rootDir, name, stamp)` | `<rootDir>\crash\device_lost_<stamp>\<name>.scene.json` へ `WriteFileReplacing` で書く → `RescueSaveResult` |

元のシーンファイルには触れない。呼び出し元は `EditorApp::OnDeviceFatal`。

## 6. 前提と落とし穴

- ショートカットの 3 配列（enum、キー、ラベル）は順序を揃える。
- レイアウトに載せるパネルは、`EditorApp::OnStart` の `layouts_.Init` の一覧に足す。`bool*` を渡すので、指す先は `EditorApp` と同じ寿命でなければならない。
- 設定を 1 項目足すときは、構造体の既定値、`Load`、`Save` の 3 箇所を揃える。

## 7. テスト

| テスト | 固定している性質 |
|---|---|
| [`StartupSplashSelfTest.cpp`](../../../../src/Editor/SelfTest/StartupSplashSelfTest.cpp) | DPI と作業領域に応じた窓寸法、段階ごとの進捗率、メビウスの輪の線分と奥行き |
| [`DeviceLostRescueSelfTest.cpp`](../../../../src/Editor/SelfTest/DeviceLostRescueSelfTest.cpp) | 退避ファイル名、元ファイルを変えないこと、Play 中は Play 前の状態を書くこと、書けないときの失敗理由 |
| [`ReviewSelfTest.cpp`](../../../../src/Editor/ChangeTracking/ReviewSelfTest.cpp) | `OwnSaveRecord` の一致判定 |

## 8. 関連

- [Engine/Loop のフレームループ](../../Engine/Engine/Loop/フレームループ.md): `IEngineApp` の呼ばれる位置
- [Editor/Scene](../Scene/README.md)、[Editor/Widgets](../Widgets/README.md)、[Editor/Asset](../Asset/README.md)
