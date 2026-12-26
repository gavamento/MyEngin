# Runtime — エディタなしの実行ファイル

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Runtime/`](../../../src/Runtime/) |
| 層 | 実行ファイル（`Runtime.exe`） |
| 関連する仕様 | engine_spec.md §1.4、§11（決定性） |
| 確認したコミット | `2863e97` |

## 1. 役割

エディタ UI を持たない薄いランタイムである。シーンを読み、毎回シミュレーションを進め、バックバッファへ直接描画する。
`EngineLoop` と `GameLogic.dll` は Editor と共有する。`RuntimeMain.cpp` のコメントによると、同じシーンのシミュレーションは Editor とビット単位で一致し、リプレイ検証で確かめている。

受け持つのは次である。

- Runtime 固有のコマンドライン引数と `EngineConfig` の設定
- `IEngineApp` の実装（起動シーンの用意、毎 Tick のスクリプト実行指定）
- オンラインのロビー窓

メインループそのものは [Engine/Loop](../Engine/Engine/Loop/README.md)、起動シーンの決定は `PrepareStartScene`（[Engine/Demo](../Engine/Engine/Demo/README.md)）が受け持つ。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`RuntimeMain.cpp`](../../../src/Runtime/RuntimeMain.cpp) | `wWinMain` と `RuntimeApp` |
| [`OnlineLobbyWindow.h`](../../../src/Runtime/OnlineLobbyWindow.h) / [`.cpp`](../../../src/Runtime/OnlineLobbyWindow.cpp) | ImGui の小さなロビー窓 |

## 3. 全体図

```mermaid
flowchart TD
    Main["wWinMain"] --> Cli["引数解析<br>ParseEngineCliFlag と固有フラグ"]
    Cli --> Tool{"差分ツールなどの指定か"}
    Tool -->|"はい"| Exit["処理して終了"]
    Tool -->|"いいえ"| Loop["EngineLoop::Run"]
    Loop --> App["RuntimeApp"]
    App --> Start["OnStart<br>PrepareStartScene"]
    App --> Tick["OnTick<br>simulateScripts を true"]
    App --> Gui["OnImGui<br>ロビー窓"]
    App --> Fatal["OnDeviceFatal"]
```

## 4. 主要な型

### 4.1 `RuntimeApp`

`mye::IEngineApp` の実装で、`RuntimeMain.cpp` の無名名前空間にある。

| メンバー | 型 | 意味 |
|---|---|---|
| `scenePath` | `std::wstring` | `--scene` の指定。`OnStart` で実際に読んだパスに置き換わる |
| `startDeferred` | `bool` | `--deferred`。起動時の描画経路を Deferred にする |
| `showcase` | `const ShowcaseDef*` | `--*-demo` の指定 |
| `showcaseOptions` | `ShowcaseOptions` | 地形 LOD、2D デモの追加指定など |
| `lobbyWindow_` | `OnlineLobbyWindowState` | 参加コードの入力欄の内容 |

| 関数 | 処理 |
|---|---|
| `OnStart` | `PrepareStartScene` を呼ぶ。`startDeferred` なら `ctx.renderPath` を `ctx.renderPathDeferred` にする |
| `OnTick` | `ctx.simulateScripts = true`。Editor の Play に相当する |
| `OnImGui` | `ctx.online` が非 null のときだけ `DrawOnlineLobbyWindow` を呼ぶ |
| `OnDeviceFatal` | `ReportDeviceFatal` で理由を表示する。編集データがないので退避はしない |

### 4.2 `OnlineLobbyWindowState`

`char joinCode[16]` だけを持つ。窓の入力途中の状態である。

## 5. 主要な関数

### `wWinMain`

設定する `EngineConfig` の値と理由は次のとおり。

| 設定 | 値 | 意味 |
|---|---|---|
| `renderSceneToBackbuffer` | true | シーンをバックバッファへ直接描画する |
| `enableImGui` | false | エディタ UI なし。オンラインのロビー窓が要るときは `EngineLoop` が立てる |
| `createOnlineService` | `&CreateOnlineService` | オンライン機能の生成関数を渡すのは Runtime だけ |
| `onlineServerSceneArgs` | `--scene "..."` か デモのフラグ | ホストが起動する `Server.exe` に同じ起動シーンを渡す |
| `developmentRun` | `projectRoot` が空でなければ true | ABI の `IsDevelopmentRun`。`--project` なしは配布物とみなす |
| `applyWindowMode` | true | ウィンドウモードを実際に切り替えるのは Runtime だけ |

`developmentRun` は、引数を全部読んでから決める。`--project` の位置に依存させないためである。

Runtime 固有の引数は `--scene`、`--deferred`、`--*-demo`、`--terrain-lod`、`--terrain-skirt`、`--2d-night`、`--2d-stress`、`--project` である。
それ以外の共通フラグは `ParseEngineCliFlag` が読む。
`--project` がない配布物は、実行ファイルの隣の `assets` を自動で探す（`RuntimeMain.cpp` のコメント）。

### 終了コードと、ループに入らない経路

| 指定 | 処理 | 終了コード |
|---|---|---|
| 未知の `--crash-test` の種類 | 種類の一覧を stderr に出す | 2 |
| `--hash-diff A B` | ハッシュダンプ 2 本を比較 | 同一 0、相違 1、読めない 2 |
| `--rep-diff A B` | `.rep` 2 本を比較 | 一致 0、相違 1、読めない 2 |
| `--write-content-manifest PATH` | `content_manifest.json` を書く | `RunWriteContentManifestCli` の戻り値 |
| 共通フラグの解析エラー | | 1 |
| 上記以外 | `EngineLoop::Run` | その戻り値 |

`AttachParentConsole` は、標準出力がリダイレクトされていないときに親コンソールへ接続し、stdout と stderr を非バッファにする。

## 6. 処理の流れ: ロビー窓

`DrawOnlineLobbyWindow` は表示と操作の要求だけを行う。ログインの状態とセッションの段階で表示を変える。

```mermaid
stateDiagram-v2
    Offline --> CreatingLobby : ホストのボタン
    Offline --> JoiningLobby : 参加コードと参加ボタン
    CreatingLobby --> InSession
    JoiningLobby --> InSession
    InSession --> Offline : 退出の要求
    CreatingLobby --> Error
    JoiningLobby --> Error
    Error --> Offline : 戻るボタン
```

図の状態は `OnlinePhase` である。遷移の実体は `OnlineSession` と `EngineLoop` が持つ（[Engine/Online](../Engine/Engine/Online/README.md)）。

- 参加ボタンは、入力が `kOnlineJoinCodeChars` 文字のときだけ押せる。
- 退出は `OnlineSession::RequestLeave` で `EngineLoop` に依頼する。自分のクライアントに Bye を送らせてから中継を畳む順序を守るためである。
- ルーム内では、メンバー一覧、オーナーと自分の印、発話中の表示、ミュート、ボイス送信の切り替え（または押して話すキーの案内）を出す。
- 文字列は `Tr()` を使う。`Online_LoginFailed` などは引数を持つ書式として使い、エラー文は `%s` の引数で渡す。

## 7. プリコンパイル済みヘッダー（`src/Pch/`）

| ファイル | 役割 |
|---|---|
| [`MyePch.h`](../../../src/Pch/MyePch.h) | 標準ライブラリのヘッダーと `nlohmann/json.hpp` |
| [`MyePch.cpp`](../../../src/Pch/MyePch.cpp) | PCH を作る（`/Yc`）ための翻訳単位。中身は include 1 行 |

`build/Common.props` は、`MyeUsePch=true` のプロジェクト（Editor、Engine、Launcher、Runtime、Server）へ `/FI` で強制 include する。`GameLogic` は使わない。
各 `.cpp` を書き換えずに済み、ファイルを足しても自動で効く。`Common.props` のコメントによると、計測（2026-12-05、Debug フルビルド）で CPU 時間の 96% がヘッダーのパースだった。

決まりは次の 3 つである。

- 入れるのは変わらない外部ヘッダーだけ。変更すると全ファイルが再コンパイルになる。
- `Windows.h` と `d3d11.h` は入れない。`near` / `far` などのマクロや `GetObject` の置き換えが、読んでいなかったファイルにまで及ぶ。
- 各ファイルは PCH に頼らず、使うヘッダーを自分で include する。

PCH はプロジェクトごとにコンパイルする。構成やフラグがプロジェクトで違うためである。外部コード（C ファイルを含む）は各 `.vcxproj` で `NotUsing` にする。

## 8. 前提と落とし穴

- **ランタイム固有の分岐でシミュレーションを変えない。** Editor と同じハッシュになることが前提である。
- **Editor 専用のショーケースは引かない。** `FindShowcase(arg, false)` を使う。
- **共通フラグは `EngineCli.cpp` に足す。** ここに書くのは Runtime だけのフラグである。
- **ロビー窓は sim の外にある。** `ctx.online` を読むのはこの窓だけで、ワールドには書かない。

## 9. テスト

`src/Runtime/` 専用の自己テストはない。共通 CLI は `Editor.exe --selftest` の `enginecli`、起動シーンの決め方は `project`、オンラインは `online` が検査する（[自己テスト](../Editor/SelfTest/README.md)）。
`Runtime.exe` は `tools\replay_verify.bat` とスクリーンショット回帰（`ci.yml`）で使う。

## 10. 関連

- [Engine/Loop](../Engine/Engine/Loop/README.md)
- [Engine/Online](../Engine/Engine/Online/README.md)
- [Server](../Server/README.md)
