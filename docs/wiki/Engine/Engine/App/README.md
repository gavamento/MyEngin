# Engine/App — 版、プロジェクト、起動設定、共通 CLI

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/App/`](../../../../../src/Engine/Engine/App/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) 冒頭の Version 行、[AGENTS.md](../../../../../AGENTS.md) 第 8 章「版」、[docs/release.md](../../../../release.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

アプリケーションが起動するときに使う、小さな共通部品を集めたフォルダ。

- エンジンの版 `kEngineVersion` の正本
- プロジェクトマニフェスト `project.mye.json` の読み書きと、起動シーンの決め方
- 配布物の起動シーン `boot_scene.json`
- `project_settings.json` を他の機能のキーを壊さずに書き換える共有関数
- ウィンドウの表示モード（`display.json`）を起動をまたいで覚えること
- Editor / Runtime / Server の 3 つの Main が同じ意味で受け取る CLI フラグの表
- Release 用の性能計測（`--perf-bench` 相当の入口 `RunPerfBenchmark`）

受け持たないこと:

- フレームと Tick のループ、`EngineConfig` の使い道 → [Engine/Loop](../Loop/README.md)
- 版の比較と GitHub Release の解析 → [Engine/Update](../Update/README.md)
- エディタのプロジェクトマネージャ（版の不一致の警告表示） → `src/Editor/Project/`
- ウィンドウの表示モードの実際の切り替え → [Platform](../../Platform/README.md)（`Win32Window`）

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`Project.h`](../../../../../src/Engine/Engine/App/Project.h) / [`.cpp`](../../../../../src/Engine/Engine/App/Project.cpp) | `kEngineVersion`、`ProjectManifest`、起動シーンの解決、`boot_scene.json`、スクリプト数 |
| [`ProjectSettingsFile.h`](../../../../../src/Engine/Engine/App/ProjectSettingsFile.h) / [`.cpp`](../../../../../src/Engine/Engine/App/ProjectSettingsFile.cpp) | `project_settings.json` の読み取りと、キーを保った更新 |
| [`DisplaySettings.h`](../../../../../src/Engine/Engine/App/DisplaySettings.h) / [`.cpp`](../../../../../src/Engine/Engine/App/DisplaySettings.cpp) | 起動時のウィンドウモードの決定と保存 |
| [`EngineCli.h`](../../../../../src/Engine/Engine/App/EngineCli.h) / [`.cpp`](../../../../../src/Engine/Engine/App/EngineCli.cpp) | 共通 CLI フラグの表 `kEngineCliFlags` と解析 |
| [`PerfBenchmark.h`](../../../../../src/Engine/Engine/App/PerfBenchmark.h) / [`.cpp`](../../../../../src/Engine/Engine/App/PerfBenchmark.cpp) | 8 項目の計測と JSON 出力 |
| [`ProjectSelfTest.h`](../../../../../src/Engine/Engine/App/ProjectSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/App/ProjectSelfTest.cpp) | 起動シーンの優先順位のテスト |
| [`ProjectSettingsFileSelfTest.h`](../../../../../src/Engine/Engine/App/ProjectSettingsFileSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/App/ProjectSettingsFileSelfTest.cpp) | `project_settings.json` の更新のテスト |
| [`EngineCliSelfTest.h`](../../../../../src/Engine/Engine/App/EngineCliSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/App/EngineCliSelfTest.cpp) | CLI フラグ表のテスト |

## 3. 全体図

```mermaid
flowchart TD
    MAIN["EditorMain / RuntimeMain / ServerMain"] -->|"ParseEngineCliFlag"| CLI["EngineCli<br>kEngineCliFlags"]
    CLI --> CFG["EngineConfig / EngineCliExtras"]
    MAIN -->|"RunPerfBenchmark (Editor)"| PB["PerfBenchmark"]
    SS["Demo/StartScene.cpp"] -->|"ResolveStartScenePath"| PJ["Project"]
    PJ --> MF["project.mye.json"]
    PJ --> BS["assets/boot_scene.json"]
    LOOP["EngineLoop"] -->|"LoadStartupWindowMode<br>SaveWindowMode"| DS["DisplaySettings"]
    DS --> DJ["saveDir/display.json"]
    DS --> PSJ["project_settings.json<br>window.defaultMode"]
    SET["TagNames / SortingLayers<br>UIProjectSettings ほか"] -->|"UpdateProjectSettingsFile"| PSF["ProjectSettingsFile"]
    PSF --> PSJ
    UPD["Update/EngineRelease"] -->|"kEngineVersion"| PJ
```

## 4. 主要な型と定数

### 版 `kEngineVersion`

`constexpr const char* kEngineVersion = "0.95.4";`（`Project.h`）

エンジンの版の正本。次の場所がこの値を使う（Grep で確認）。

| 使う場所 | 用途 |
|---|---|
| `src/Editor/Project/ProjectTemplates.cpp` | 新しいプロジェクトの `engineVersion` に書く |
| `src/Editor/App/EditorMain.cpp` | ウィンドウタイトル |
| `src/Engine/Engine/Update/EngineRelease.cpp` | 更新確認で Release の版と比べる（`ParseEngineVersion`）、User-Agent |
| `src/Engine/Engine/Online/Eos/EosOnlineService.cpp` | EOS の `ProductVersion` |
| `src/Editor/Project/ProjectManager.cpp` | マニフェストの `engineVersion` との不一致の警告 |

マニフェストの `engineVersion` と違っても起動はブロックせず、プロジェクトマネージャで警告するだけである。GitHub Releases のタグ `v<版>` と一致しないと `release.yml` が止まる（ヘッダのコメント）。

版の上げ方（AGENTS.md 第 8 章）: `nn.xxx.yyy` の形で、上げるときは `kEngineVersion`、`engine_spec.md` 冒頭の Version 行、`tools/collab_fixture.ps1` の `engineVersion` を揃える。確認時点で `engine_spec.md` の Version 行も 0.95.4 で一致していた。ABI の版（`MYE_API_VERSION`）やデータ形式の版はこれとは別に管理する。

### その他の定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kProjectManifestFile` | `L"project.mye.json"` | プロジェクトルート直下のマニフェスト |
| `kProjectLocalDir` | `L".mye"` | VCS から除外するローカル状態の置き場（`imgui.ini` など） |
| `kPackagedBootFile` | `L"boot_scene.json"` | 配布物の起動シーンを伝えるファイル |
| `kRenderBenchScaleMin` / `kRenderBenchScaleMax` | 1 / 32 | `--render-bench-scale` の範囲 |

### `ProjectStartContent`

シーンが無いときに何で開くか。`Unspecified`（キー無し。資産の有無から推定）、`Demo`（デモ材質を登録してデモシーンを生成）、`Empty`（カメラとライトだけ）。JSON では `"startContent": "demo"` / `"empty"`。知らない綴りは `Unspecified` に読む（新しい版の値を古い版が読んでも落ちない）。

### `ProjectManifest`

| メンバー | 型 | 意味 |
|---|---|---|
| `name` | `std::string` | プロジェクト名 |
| `engineVersion` | `std::string` | 作成時のエンジンの版 |
| `bootScene` | `std::string` | 既定 `"scenes/main.scene.json"`。`<root>/assets/` からの相対、スラッシュ区切り |
| `canonicalRoot` | `std::string` | 作成時の絶対パス（M66b、任意） |
| `startContent` | `ProjectStartContent` | 上記 |

読み込みは `j.value(key, default)` の前方互換パターンで、無いキーは既定値のまま残る。保存時は `formatVersion` を 1 で書く。

★`canonicalRoot` は正しい場所を強制するためのものではない。クローン先が人ごとに違うのは普通で、狙いは「チームで共有する `project.mye.json` に個人のローカルパスが載ったまま」に気付く口を作ることである。空ならキー自体を書かない。`""` を書くと「未記録」と「空に設定した」が区別できなくなるため。

### `EngineCliExtras`

`EngineConfig` の外に置く CLI の値。Main が起動前に使う。

| メンバー | 型 | 意味 |
|---|---|---|
| `crashTestArg` | `std::wstring` | `--crash-test <kind>`。綴りの検査は Main が `ParseCrashTestKind` で行う |
| `repDiffA` / `repDiffB` | `std::wstring` | `--rep-diff A B` |
| `repDiffOverlapMin` | `uint64_t` | `--rep-diff-overlap N`。0 = 厳密比較 |
| `hashDiffA` / `hashDiffB` | `std::wstring` | `--hash-diff A B` |
| `writeContentManifest` | `std::wstring` | `--write-content-manifest PATH` |
| `renderBenchScale` | `int` | `--render-bench-scale K`（1..32） |

### `CliParse`

| 値 | 意味 |
|---|---|
| `NotMine` | 共通フラグではない。値が足りない場合もこれ（Main 側の分岐へ回す） |
| `Consumed` | 読んだ。`i` は最後に読んだ値の位置まで進む |
| `Error` | 値の綴り違い。メッセージは stderr に出してある（Main は exit 1） |

### `ProjectSettingsRead`

`Missing`（ファイルが無い）、`Ok`、`Corrupt`（開けない / JSON でない / ルートがオブジェクトでない）。

## 5. 主要な関数

### 起動シーン `ResolveStartScenePath`

`std::wstring ResolveStartScenePath(const std::wstring& assetsRoot, const std::wstring& projectRoot)`

引数でシーンを指定しない起動が開くシーンを、Runtime とヘッドレスで共通に決める唯一の関数。呼び出し元は `src/Engine/Engine/Demo/StartScene.cpp`。

```mermaid
flowchart TD
    A["projectRoot が空でなく<br>マニフェストが読める?"] -->|"はい"| B["ProjectBootScenePath<br>root/assets/bootScene"]
    A -->|"いいえ"| C["LoadPackagedBootScene 成功?"]
    C -->|"はい"| D{"指すファイルが存在?"}
    D -->|"はい"| E["assets/その相対パス"]
    D -->|"いいえ"| W["WARN を出して"]
    C -->|"いいえ"| F["assets/scenes/main.scene.json"]
    W --> F
```

配布物にはマニフェストが無いので、起動シーンを `boot_scene.json` の `{"bootScene": "scenes/xxx.scene.json"}` で伝える。以前は選んだシーンを `main.scene.json` という名前でコピーしていたが、プロジェクトに別の `main.scene.json` があると上書きで消え、複数シーンの配布ができなかった（ヘッダのコメント）。

`SavePackagedBootScene` と `LoadPackagedBootScene` は、値が assets 内の `*.scene.json` を指す相対パスかを `IsAssetsRelativeScene` で検査する。先頭の `/`、`\`、`:`、`..` を含む値は拒む。`boot_scene.json` は手で書き換えられるので、assets の外へ出る値を読まないためである。

### マニフェスト

| 関数 | 処理 |
|---|---|
| `IsProjectRoot(dir)` | `project.mye.json` が存在するか（存在だけを見る） |
| `LoadProjectManifest(root, out)` | JSON を読み、キーがあれば上書きする。解析エラーは WARN と false |
| `SaveProjectManifest(root, m)` | `formatVersion` = 1 と各キーを 2 スペース字下げで書く |
| `ProjectBootScenePath(root, m)` | `root\assets\` + `bootScene`（`/` を `\` に変える） |
| `CountProjectScriptSources(projectRoot)` | `<root>\src\GameLogic\Scripts` 直下の `.cpp` の数（再帰しない）。列挙条件はエディタの `PrepareProjectScriptsBat`（`AssetOps.cpp`）と同じに保つ |

### `UpdateProjectSettingsFile`

`bool UpdateProjectSettingsFile(const std::wstring& path, const std::function<void(nlohmann::json&)>& mutate)`

1. 既存のファイルを読む（`ReadWithText`）。`Corrupt` なら ERROR を出し、触らずに false。空から書き直すと他の機能のキーが全部消えるからである。
2. `mutate` で書き換える。
3. 2 スペース字下げ + 末尾改行で書く。既存ファイルに `\r\n` があれば全行を CRLF にする。保存のたびに全行の差分を出さないためである。`dump` は文字列中の改行をエスケープするので、生の `\n` は行末だけと決めてよい。
4. `WriteFileReplacing`（一時ファイル → 置き換え）で保存する。

`ReadWithText` は、存在を確かめられなかった（`exists` がエラーを返した）場合を `Missing` ではなく `Corrupt` にする。「無い」と決めつけると上書きの入口になるためである。空白だけのファイルは空オブジェクトの `Ok` とする。

呼び出し元: `TagNames.cpp`、`SortingLayers.cpp`、`UIProjectSettings.cpp`、`ComputeSettings.cpp`、`ParticleSystem.cpp`、エディタの `PartTagNames.cpp`、`PhysicsLayerNames.cpp`、`NavAgentTypes.cpp`、`NavAreaNames.cpp`。

### 表示モード `display::LoadStartupWindowMode` / `SaveWindowMode`

起動時のモードは、次の順で後のものが前を上書きする。

1. 既定 `WindowMode::Windowed`
2. `<assetsRoot>\project_settings.json` の `window.defaultMode`
3. `<saveDir>\display.json` の `windowMode`（壊れていれば WARN を出して 2 までの値）

値は `"windowed"` か `"borderless"`。`SaveWindowMode` は `saveDir` が無ければ作り、`WriteFileReplacing` で書く。ABI v19 の `SetWindowMode` の保存先である。呼び出し元は `EngineLoop.cpp`。

★`display.json` はセーブスロットと同じディレクトリに置くが、sim の外で、PersistStore にも `.rep` にも SimSnapshot にも載らない。記録と検証の結果を変えない（ヘッダのコメント）。

### `ParseEngineCliFlag`

`CliParse ParseEngineCliFlag(int argc, wchar_t** argv, int& i, EngineConfig& config, EngineCliExtras& extras)`

`argv[i]` を `kEngineCliFlags`（122 行）と線形に照合する。見つかれば値の取り方に従って値を読み、`apply` を呼ぶ。

| 値の取り方 `CliValue` | 動作 |
|---|---|
| `None` | フラグだけ |
| `One` / `Two` | 値が足りなければ `NotMine` を返す |
| `Optional` | 次の引数が `-` で始まらなければ値として読む |

`apply` が false を返すと `Error`。false を返すのは数値や名前を検査するフラグ（`--cull-max-distance`、`--cull-min-screen-size`、`--cull-freeze-frame`、`--render-bench-scale`、`--rt-receiver-tags`、`--rt-scene-tags`、`--modal-backend` など）である。数値は `ParseCliFloat` で全体を読み、空・末尾のゴミ・nan / inf を拒む。

フラグは系統ごとに並ぶ: ウィンドウ / 撮影、リプレイ / ハッシュ、クラッシュ、ネット / オンライン、合成入力、ポストエフェクト、カリング / LOD、レイトレーシング、音響、パーティクル、Modal 衝突音。副作用の例として、`--replay-record` と `--replay-verify` は `vsync` を切り、`--whatif-selftest` は `synthInput` を立てる。

★表には Editor と Runtime で意味が同じフラグだけを置く。片方にしか無いフラグ（`--scene`、`--project`、`--*-demo` など）と、片方だけが足す副作用は各 Main に残す（ソースのコメント）。★`--replay-fast` はバッチ記録用で、手動記録に渡してはいけない。ライブ入力は 1 フレームに 1 回しか採らないので、複数 Tick が同じ値を使う。

呼び出し元: `EditorMain.cpp`、`RuntimeMain.cpp`、`ServerMain.cpp`。`ListEngineCliFlags` は表を読み取り専用で返し、`EngineIndexDump.cpp`（`--dump-index`）が使う。

### `RunWriteContentManifestCli`

`--write-content-manifest PATH` の実体。`projectDir` が空ならエンジンリポジトリの assets（`FindAssetsRoot`）、そうでなければ `<projectDir>\assets` について `WriteContentManifest` を呼び、contentHash を stdout に出す。終了コード 0 / 1。ウィンドウも D3D も作らない。

### `RunPerfBenchmark`

`int RunPerfBenchmark(const std::wstring& outputPath, const std::string& commitSha)`

Release 専用の計測入口（ヘッダのコメント）。呼び出し元は `EditorMain.cpp`。8 項目を測り、JSON（`"schema": 1`、`"configuration": "Release-x64"`）を書く。どれかが負か非有限なら 1 を返す。

| 項目 | 目標（ミリ秒） | 測るもの |
|---|---|---|
| `ecs_update_10k` | 0.30 | 10000 エンティティの `LocalTransform` 走査 |
| `transform_10k` | 0.40 | `TransformSystem::Update` |
| `broadphase_10k` | 1.00 | 100 x 100 の疎な格子で `ComputeCandidatePairs` |
| `xpbd_particles_10k` | 2.00 | 10000 粒子・9999 拘束・8 反復 |
| `draw_submission_1000` | 0.80 | 1000 描画呼び出し（`RunDrawSubmissionBenchmark`、WARP） |
| `rollback_snapshot` | 0.20 | SimSnapshot |
| `replay_hash` | 0.30 | ワールドハッシュ |
| `asset_database_10k` | 100.0 | 10000 個の `.mat.json` を持つ AssetDatabase |

計測は `Measure` が行う。ウォームアップ 3 回（`kWarmups`）の後に 9 回（`kSamples`）測り、ソートして中央値を取る。外れ値に強い中央値を使う理由はソースに書かれていない（未確認）。最適化で計算が消えないよう、結果を `volatile` の `gBenchSink` に書く。

## 6. 処理の流れ

Main が引数を読む手順（`EngineCliSelfTest.cpp` の冒頭のコメント「Main と同じループで回す」）。

```mermaid
sequenceDiagram
    participant M as "Main"
    participant P as "ParseEngineCliFlag"
    loop i = 1..argc-1
        M->>P: argv[i]
        alt Consumed
            P-->>M: i を値の位置まで進める
        else Error
            P-->>M: stderr 済み、exit 1
        else NotMine
            P-->>M: Main 固有のフラグとして解釈
        end
    end
```

## 7. 前提と落とし穴

- **版の正本は 1 つ**: `kEngineVersion` を上げるときは `engine_spec.md` と `tools/collab_fixture.ps1` も揃える（AGENTS.md）。ABI やデータ形式の版とは連動させない。
- **`project_settings.json` を直接上書きしない**: 機能ごとに別のキーを持つ共有ファイルなので、必ず `UpdateProjectSettingsFile` を通す。壊れたファイルを空で上書きすると他の機能の設定が消える。
- **パスの区切り**: マニフェストと `boot_scene.json` の値はスラッシュ区切りの assets 相対。Windows のパスに直すのは読む側の関数である。
- **表示モードは sim の外**: `display.json` は決定性に関わらない。
- **共通フラグ表の変更**: 片方の Main にしか意味がないフラグを入れない。テスト（`enginecli`）がフラグごとの書き込み先を固定している。

## 8. テスト

`src/Editor/SelfTest/SelfTestSuites.cpp` にすべて Fast 層で登録されている。

| スイート | ファイル | 固定している性質 |
|---|---|---|
| `project` | [`ProjectSelfTest.cpp`](../../../../../src/Engine/Engine/App/ProjectSelfTest.cpp) | `boot_scene.json` が無ければ `main.scene.json`。保存すれば title を開き、`main.scene.json` は残る。指す先が無ければ `main.scene.json`。`../outside.scene.json` は保存も読み込みもしない。`bootScene` の無いファイルは無視。マニフェストがあればそれが優先。存在しないプロジェクトルートなら `boot_scene.json` へ進む |
| `projectsettingsfile` | [`ProjectSettingsFileSelfTest.cpp`](../../../../../src/Engine/Engine/App/ProjectSettingsFileSelfTest.cpp) | 無いファイルは `Missing` と空オブジェクト。更新で作られ、LF で終わり、一時ファイルが残らない。他のキーが保たれる。壊れたファイルは `Corrupt` で上書きしない。空白だけのファイルは `Ok`。CRLF のファイルは全行 CRLF のまま。`TagNames`、`SaveRtTagRules`、`uilayout::SaveProjectUiSettings` も壊れたファイルを上書きしない |
| `enginecli` | [`EngineCliSelfTest.cpp`](../../../../../src/Engine/Engine/App/EngineCliSelfTest.cpp) | 166 個の検査。フラグごとに書き込み先、値が足りないときは `NotMine`、省略可能な値は `-` で始まる次の引数を食わない、綴り違いは `Error`。`--render-bench-scale` は範囲外を黙って 1 に戻さず `Error` |

`display::` の関数は `src/Editor/SelfTest/PartSelfTest.cpp` が検査している。`CountProjectScriptSources` は `src/Editor/Asset/AssetOpsSelfTest.cpp` が検査している。`RunPerfBenchmark` には自動テストがない。

## 9. 関連

- [Engine/Update](../Update/README.md) — `kEngineVersion` と Release の版の比較
- [Engine/Session](../Session/README.md) — `WriteContentManifest` と Provenance
- [Engine/Loop](../Loop/README.md) — `EngineConfig` と表示モードの適用
- [Platform](../../Platform/README.md) — `WindowMode`、`WriteFileReplacing`
- [AGENTS.md](../../../../../AGENTS.md) 第 8 章「版」、[docs/release.md](../../../../release.md)
