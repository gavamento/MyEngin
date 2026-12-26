# Editor/SelfTest — 自己テストの登録と実行

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Editor/SelfTest/`](../../../../src/Editor/SelfTest/) |
| 層 | Editor |
| 関連する仕様 | [AGENTS.md](../../../../AGENTS.md) §7（ビルドと検証）、engine_spec.md §11.3、[docs/test_checklists.md](../../../test_checklists.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

このフォルダは 2 つのものを持つ。

1. `Editor.exe --selftest` が回す全スイートの**登録表**と、選択・実行の処理（`SelfTestSuites.*`）。
2. 特定の機能のフォルダに置かれていない、17 本のスイート本体。

スイートの本体はここだけにあるわけではない。多くは対象機能の隣の `*SelfTest.cpp` にある
（例: `src/Engine/Core/Ecs/EcsSelfTest.cpp`）。どこにあるかは [スイート一覧.md](スイート一覧.md) で引ける。

次は受け持たない。

- リプレイの決定性照合（`tools\replay_verify.bat`）
- 静的ルール検査（`tools\check_rules.ps1`）
- `Server.exe` と Launcher の自己テスト。別の実行ファイルが持つ（[Server](../../Server/README.md)、[Launcher](../../Launcher/README.md)）

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`SelfTestSuites.h`](../../../../src/Editor/SelfTest/SelfTestSuites.h) / [`.cpp`](../../../../src/Editor/SelfTest/SelfTestSuites.cpp) | 登録表、別名、選択規則、実行ループ |
| [`AnimatorControllerEditSelfTest.h`](../../../../src/Editor/SelfTest/AnimatorControllerEditSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/AnimatorControllerEditSelfTest.cpp) | コントローラ窓のステート編集とアニメイベント編集 |
| [`BehaviorTreeEditorSelfTest.h`](../../../../src/Editor/SelfTest/BehaviorTreeEditorSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/BehaviorTreeEditorSelfTest.cpp) | ビヘイビアツリー窓の編集モデル |
| [`ComputeInspectorSelfTest.h`](../../../../src/Editor/SelfTest/ComputeInspectorSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/ComputeInspectorSelfTest.cpp) | Inspector の Compute 欄の文字列 |
| [`DecalSelfTest.h`](../../../../src/Editor/SelfTest/DecalSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/DecalSelfTest.cpp) | デカールの変換と描画順 |
| [`DeviceLostRescueSelfTest.h`](../../../../src/Editor/SelfTest/DeviceLostRescueSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/DeviceLostRescueSelfTest.cpp) | デバイス消失時の退避保存 |
| [`GameFlowSelfTest.h`](../../../../src/Editor/SelfTest/GameFlowSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/GameFlowSelfTest.cpp) | 時間制御、永続ストア、セーブ、Play/Stop |
| [`HzbSelfTest.h`](../../../../src/Editor/SelfTest/HzbSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/HzbSelfTest.cpp) | 深度ピラミッドの寸法と被覆 |
| [`LightSelectionSelfTest.h`](../../../../src/Editor/SelfTest/LightSelectionSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/LightSelectionSelfTest.cpp) | ライトのカリング、順序、影スロット |
| [`PartSelfTest.h`](../../../../src/Editor/SelfTest/PartSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/PartSelfTest.cpp) | 部位（ソケット）、骨追従、部位の当たり判定 |
| [`ProbeBakerSelfTest.h`](../../../../src/Editor/SelfTest/ProbeBakerSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/ProbeBakerSelfTest.cpp) | 反射プローブの面基底と選択 |
| [`RagdollBuildSelfTest.h`](../../../../src/Editor/SelfTest/RagdollBuildSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/RagdollBuildSelfTest.cpp) | ラグドール自動生成 |
| [`SpriteEditorSelfTest.h`](../../../../src/Editor/SelfTest/SpriteEditorSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/SpriteEditorSelfTest.cpp) | スプライトエディタの分割と編集モデル |
| [`SsrSelfTest.h`](../../../../src/Editor/SelfTest/SsrSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/SsrSelfTest.cpp) | SSR のセル前進とフェード |
| [`StartupSplashSelfTest.h`](../../../../src/Editor/SelfTest/StartupSplashSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/StartupSplashSelfTest.cpp) | 起動スプラッシュの寸法、進捗、幾何 |
| [`TerrainSelfTest.h`](../../../../src/Editor/SelfTest/TerrainSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/TerrainSelfTest.cpp) | 地形の分割、カリング、LOD、ブラシ |
| [`TilePaletteSelfTest.h`](../../../../src/Editor/SelfTest/TilePaletteSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/TilePaletteSelfTest.cpp) | タイルパレット窓の塗りと Undo |
| [`TwoBoneIkAutoSetupSelfTest.h`](../../../../src/Editor/SelfTest/TwoBoneIkAutoSetupSelfTest.h) / [`.cpp`](../../../../src/Editor/SelfTest/TwoBoneIkAutoSetupSelfTest.cpp) | TwoBoneIK の自動設定 |

## 3. 全体図

```mermaid
flowchart TD
    CLI["Editor.exe --selftest<br>--selftest-full / --selftest-list"] --> Main["EditorMain.cpp の wWinMain"]
    Env["環境変数<br>MYE_SELFTEST_ONLY<br>MYE_SELFTEST_FULL"] --> Main
    Main --> Resolve["ResolveSelfTestSelection"]
    Table["kSuites と kAliases"] --> Resolve
    Resolve -->|"添字の列"| Run["RunSelfTestSelection"]
    Run --> S1["このフォルダの 17 本"]
    Run --> S2["各モジュールの *SelfTest.cpp"]
    Run --> Out["終了コード 0 / 1"]
    Resolve -->|"未知の名前"| Err["一覧を表示して終了コード 2"]
```

## 4. 主要な型

すべて [`SelfTestSuites.h`](../../../../src/Editor/SelfTest/SelfTestSuites.h) にある。

`SelfTestSuite`（登録表の 1 行）:

| メンバー | 型 | 意味 |
|---|---|---|
| `name` | `const char*` | 関数名から `Run` と `SelfTest` を除いて小文字化した名前 |
| `run` | `bool (*)()` | スイート本体。全て通れば true |
| `tier` | `SelfTestTier` | `Fast` は `--selftest` の既定集合。`Full` は全走でだけ加わる |
| `note` | `const char*` | 何を検査するか。`--selftest-list` には出さない |

`SelfTestAlias` は `name` と、カンマ区切りの `members` を持つ。

`SelfTestSelection`（選択の結果）:

| メンバー | 型 | 意味 |
|---|---|---|
| `mode` | `SelfTestMode`（`Fast` / `Full` / `Only`） | ログの末尾に出す走らせ方 |
| `indices` | `std::vector<size_t>` | 回すスイートの添字。並びが実行順 |
| `unknownName` | `std::string` | 解決できなかった最初の名前 |

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 呼び出し元 |
|---|---|---|
| `GetSelfTestSuites` / `GetSelfTestAliases` | なし → 静的配列の `std::span` | 下の各関数 |
| `ResolveSelfTestSelection(onlyValue, full, out)` | 絞り込み文字列と全走フラグ → 回す集合を決める → 未知名があれば false。スイートは実行しない | `EditorMain.cpp`、`VerifySelfTestSelectionRules` |
| `VerifySelfTestSelectionRules` | なし → 選択規則を検査 → 破れた規則の説明の列（空なら合格） | `EngineIndexDumpSelfTest.cpp` |
| `PrintSelfTestList` | なし → 「名前 タブ 層」と別名を stdout へ | `EditorMain.cpp` |
| `RunSelfTestSelection` | 選択 → 順に実行し、結果と所要ミリ秒を出力 → 全成功なら true | `EditorMain.cpp` |

`VerifySelfTestSelectionRules` は専用のスイートを持たず、`engineindexdump` スイートの中で呼ばれる。

## 6. 処理の流れ

### 6.1 起動から終了まで

```mermaid
sequenceDiagram
    participant M as wWinMain
    participant R as ResolveSelfTestSelection
    participant X as RunSelfTestSelection
    participant S as 各スイート
    M->>M: SuppressCrtDialogs
    M->>M: コマンドラインを解析
    M->>M: MYE_SELFTEST_ONLY と MYE_SELFTEST_FULL を読む
    M->>R: onlyValue と full
    R-->>M: SelfTestSelection
    M->>M: TMP と TEMP をプロセス専用フォルダにする
    M->>X: selection
    loop 選んだスイート
        X->>S: run
        S-->>X: true か false
        X->>X: PASS か FAIL と所要時間を出力
    end
    X-->>M: 全成功か
    M->>M: 専用フォルダを消して 0 か 1 を返す
```

- `SuppressCrtDialogs` は Debug CRT のダイアログを止める。止めないと、失敗がダイアログ待ちになり終了コードが返らない。
- 一時フォルダは `mye_selftest_<PID>` にする。各テストは `temp_directory_path()` の直下に固定名のフォルダを作って消すので、Debug と Release を同時に回すと互いの作業フォルダを消し合うためである。

### 6.2 選択規則

```mermaid
flowchart TD
    A["MYE_SELFTEST_ONLY を分割<br>空白を除き小文字化"] --> B{"項目が 0 個か"}
    B -->|"はい"| C{"full か"}
    C -->|"はい"| D["全スイートを表の順"]
    C -->|"いいえ"| E["tier が Fast のものを表の順"]
    B -->|"いいえ"| F["各項目を ExpandName で展開"]
    F --> G{"別名 1 個だけか"}
    G -->|"はい"| H["別名に書いた順"]
    G -->|"いいえ"| I["添字で整列して表の順"]
    H --> J["重複を先勝ちで除く"]
    I --> J
```

- `MYE_SELFTEST_ONLY` は `--selftest` / `--selftest-full` より優先する。層も問わない。
- `ExpandName` は、`servernet` で始まる名前をすべて `servernet` 1 本に解決する。`servernet-v1` のような絞り込みは、`ServerNetSelfTest.cpp` が同じ環境変数を自分で読んで行う。
- 全走にする指定は、`--selftest-full` か、`MYE_SELFTEST_FULL` の値が `1` の場合である。

### 6.3 実行の性質

`RunSelfTestSelection` は、先に失敗したスイートがあっても残りを全部回す。結果を `&&` で連結せず、1 本ずつ受けて数える。

```cpp
const bool ok = suite.run();
...
std::printf("[selftest] %s %s (%lld ms, %s)\n", suite.name, ok ? "PASS" : "FAIL", ms, TierName(suite.tier));
```

## 7. 層（tier）の分け方

| 層 | 回る指定 | 本数 |
|---|---|---|
| `Fast` | `--selftest`、`--selftest-full` | 135 |
| `Full` | `--selftest-full`、`MYE_SELFTEST_FULL=1` | 20 |

`kSuites` の上のコメントによると、`Full` は Debug の所要時間が長いスイートである。
コメントは「上位 12 本」と書いているが、現在の表の `Full` は 20 本ある。後から足したスイートがコメントに反映されていない。

engine_spec.md §11.3 の末尾にある「Self-test layers (M95)」の記述も実装より古い。仕様書は `Full` 層を 10 本、全走を 110 スイートと書くが、現在の表は `Full` が 20 本、全体が 155 本である。
また仕様書は絞り込み指定を「表の順」と書くが、実装は別名 1 個だけの指定に限り別名の並びで回す。

CI（`.github/workflows/ci.yml`）は Debug と Release の両方で `--selftest-full` を回す。
公開用の `release.yml` は Release の `--selftest`（fast）と `MyEngineLauncher.exe --selftest` を回す。

## 8. このフォルダのスイートが固定している性質

各スイートは、条件を `check` で 1 件ずつ記録し、失敗が 0 件なら true を返す。

| 名前 | 固定している性質 |
|---|---|
| `animatorcontrolleredit` | ステートの駆動の種類（なし / クリップ / 1D / 2D / スプライト）を行き来しても編集中の値が残る。名前とハッシュが常に一致する。アニメイベントの追加・削除・種類変更。`.controller.json` の往復。`TimelineTickToClipTick` の丸めと範囲 |
| `behaviortreeeditor` | 全ノード種類の生成、接続と削除の制約（根の付け替え、SubTree の子、上限）、保存と読み直し、整列、Undo / Redo（128 段）、Blackboard の改名の追従、検査エラー |
| `computeinspector` | Compute 欄の状態・実行先・版の文字列が日英それぞれで重ならない。失敗の補足が C++ と C# で違う直し方を示す |
| `decal` | デカールの逆行列と投影方向、法線基底の CPU 版がシェーダと同じ式、退化行列の拒否、描画順が収集順に依存しない、ワールドハッシュに入らない |
| `devicelostrescue` | 退避保存が元のシーンファイルを上書きしない。Play 中は Play 前の状態を保存する。書けない場所では失敗を返す |
| `gameflow` | `TimeControl` の Tick 単位のステップ数（ポーズ、倍率、ヒットストップ、時限スロー）、時間と永続ストアがハッシュに入る、セーブファイルの往復と破損の拒否、Play / Stop で状態が漏れない、TimeTravel との Pause / Step、Play 終了時のコンピュートバッファ回収 |
| `hzb` | ミップ段数が D3D の自動ミップと一致、段の寸法、縮小の被覆区間に穴がない、ディスパッチの切り上げ |
| `lightselection` | 影響球によるカリング、ライトが 0 本のときだけ既定の平行光を補う、`type` → `sortKey` の順、上限超過でも平行光が残る、影スロットの割り当て順 |
| `part` | 名前パスとタグでの部位検索、C ABI の部位クエリとレイキャスト、シリアライズ往復とハッシュ被覆、実アセット `CesiumMan.glb` の骨追従、部位の重なりと掃引、ヒットストップの ABI |
| `probebaker` | 方向と（面, uv）の往復、面の継ぎ目、撮影カメラとプリフィルタの方向の一致、重みとボックス投影、プローブ選択の同点処理、ワールドハッシュに入らない |
| `ragdollbuild` | 手組みの骨格から期待した部位だけを作る、2 回生成してビット一致、Undo 1 回で生成前に戻る、生成直後はアニメで動く、作動後は同じ Tick でスリープする、2 本並走のハッシュ一致 |
| `spriteeditor` | グリッド分割と自動分割、スライス適用の 2 方式、pivot、Undo、`.meta` 保存、ダブルクリックで開く先 |
| `ssr` | 光線が必ず次のセルへ進む、roughness と画面端のフェード、共有定数の範囲 |
| `startupsplash` | DPI とモニタの作業領域に応じた窓寸法、進捗の値、メビウスの帯の線分が中央に収まる |
| `terrain` | チャンク分割、継ぎ目の頂点のビット一致、生成の決定論、視錐台カリング、LOD とスカートで隙間が塞がる、ブラシ編集の決定論と Undo、クックキャッシュ経由の読み直し |
| `tilepalette` | 塗り潰し（4 連結、上限 65536 セル）、矩形、ピック、Undo 128 段、レイヤー操作、パレット編集の往復 |
| `ikautosetup` | 骨名から手と足を見つける、手で入れた鎖は残す、再実行で変わらない、Undo 1 回で戻る |

テストの作り方には次の特徴がある。

- 実装と同じ式をもう一度書かない。`HzbSelfTest.cpp` の `D3DMipCount` と `NaiveMipExtent` は、本体とは別の式で書いてある。
- 検査が空振りしない入力を使う。`TerrainSelfTest.cpp` の `MakeBumpyTerrain` は非線形な地形である。1 次式の地形では LOD の段差が 0 になり、隙間の検査が何も検査しないまま通る。
- 恒等変換を避ける。`DecalSelfTest.cpp` は回転と非一様スケールを入れ、行と列の取り違えが隠れないようにしている。
- コンポーネントは構造体の `memcmp` で比べない。`RagdollBuildSelfTest.cpp` のコメントによると、`bool` の後ろの詰め物が Undo で作り直した値と異なり、Release だけ失敗したことがある。

## 9. 前提と落とし穴

- **スイートは同じプロセスで順に動く。** グローバル状態（言語設定、レジストリ、環境変数など）を変えたテストは元へ戻す。`ComputeInspectorSelfTest.cpp` は言語を退避して戻している。
- **全部がウィンドウも D3D も要らないわけではない。** `EditorMain.cpp` のコメントは「ウィンドウ/D3D 不要のヘッドレス回帰テスト」と書くが、`gameflow` のコンピュートバッファ回収など、WARP デバイスを作るスイートがある。
- **新しいスイートの追加手順。** `bool RunXxxSelfTest()` を作り、`SelfTestSuites.cpp` に include と 1 行を足す。`kSuites` のコメントは末尾への追加を指示している。ファイルを足したら `tools\gen_project_files.ps1` を実行する（AGENTS.md §7）。
- **`Server.exe --selftest` はこの表を使わない。** `RunServerSelfTest` を呼ぶだけである。ただしその中で、Nav 系 3 本と `perception`、`behaviortree` のスイートを `Server.exe` 上でもう一度回す。

## 10. 関連

- [スイート一覧.md](スイート一覧.md)
- [Engine/Replay](../../Engine/Engine/Replay/README.md) — ワールドハッシュとリプレイ
- [Server](../../Server/README.md)、[Launcher](../../Launcher/README.md)
- [docs/test_checklists.md](../../../test_checklists.md)
