# HotReload — GameLogic.dll とアセットのホットリロード

| 項目 | 内容 |
|---|---|
| 対象フォルダ | [`src/Engine/Engine/HotReload/`](../../../../../src/Engine/Engine/HotReload/) |
| 層 | Engine |
| 行数 | 約 1,800 行 |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §8、[ADR-002](../../../../adr/ADR-002-dll-only-hot-reload.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

実行を止めずに、ビルドし直した `GameLogic.dll`（C++ スクリプト）と `assets\` の資産を差し替える。

- `DllReloader`: `GameLogic.dll` の更新を検知し、シャドウコピーしてから `ScriptHost::LoadModule` で読み直す。
- `ReloadHub`: `assets\` を `FileWatcher` で再帰監視し、拡張子で種類を決めて各ライブラリの読み直しへ振り分ける。

どちらも適用はメインループのフェーズ 2（スクリプト非実行中のセーフポイント）だけで行う。`EngineLoop::Run` は 1 Frame に 1 回 `reloadHub.Update()` → `dllReloader.Update()` の順で呼ぶ（`EngineLoop.cpp` で確認）。

## 2. 構成ファイル

| ファイル | 内容 |
|---|---|
| [`DllReloader.h`](../../../../../src/Engine/Engine/HotReload/DllReloader.h) | `DllReloader` クラス |
| [`DllReloader.cpp`](../../../../../src/Engine/Engine/HotReload/DllReloader.cpp) | ポーリング、書き手の確認、コピー、ロード |
| [`DllReloaderSelfTest.h`](../../../../../src/Engine/Engine/HotReload/DllReloaderSelfTest.h) / [`DllReloaderSelfTest.cpp`](../../../../../src/Engine/Engine/HotReload/DllReloaderSelfTest.cpp) | `ProbeWritable` と再試行規則の検査 |
| [`ReloadHub.h`](../../../../../src/Engine/Engine/HotReload/ReloadHub.h) | `ReloadHub`、`ReloadKind`、`BatchChange`、`OrderBatch` |
| [`ReloadHub.cpp`](../../../../../src/Engine/Engine/HotReload/ReloadHub.cpp) | 種類表 `kAssetKinds`、振り分け、リトライ、一括適用、シーンの保留 |
| [`ReloadHubSelfTest.h`](../../../../../src/Engine/Engine/HotReload/ReloadHubSelfTest.h) / [`ReloadHubSelfTest.cpp`](../../../../../src/Engine/Engine/HotReload/ReloadHubSelfTest.cpp) | 種類表、BT / BB、シーンの保留の検査 |

## 3. 全体図

```mermaid
classDiagram
    class DllReloader {
        +Init(host, buildDllPath, cacheDir)
        +LoadInitial() bool
        +Update() bool
        +ReloadNow() bool
        +ProbeWritable(path)$
        -TryCopyAndLoad() bool
        -lastWriteTime_
        -counter_
        -loadedHash_
    }
    class ScriptHost {
        +LoadModule(path) bool
    }
    class ReloadHub {
        +Init(...)
        +Update()
        +BeginBatch()
        +EndBatch(changes)
        +SetSceneApplyGate(gate)
        -HandleChange(path, attempt)
        -retries_
    }
    class FileWatcher
    DllReloader --> ScriptHost : "LoadModule"
    ReloadHub --> FileWatcher : "DrainChanges"
```

## 4. DllReloader — GameLogic.dll のリロード

### 4.1 手順

`DllReloader.h` のコメントにある 4 段:

1. ビルド出力（`bin\x64\{cfg}\GameLogic.dll`）の書き込み時刻をポーリングする（`kPollIntervalMs = 500`）。
2. `ProbeWritable` でリンカの書き込み完了を確かめる。書き手がいれば次のフレームで再試行。
3. DLL と PDB を `cache\hot\p{pid}\v{N}\` に**元のファイル名のまま**コピーする（`/PDBALTPATH:GameLogic.pdb` と組で、デバッガがコピー先の PDB を読む）。
4. フェーズ 2 で `ScriptHost::LoadModule` → 旧 DLL を解放する。

★4 が失敗した DLL は、書き直されるまで再試行しない（失敗した書き込み時刻も `lastWriteTime_` に記録するため。M70e）。

```mermaid
sequenceDiagram
    participant Loop as "EngineLoop（フェーズ 2）"
    participant DR as "DllReloader"
    participant FS as "ファイルシステム"
    participant SH as "ScriptHost"
    participant W as "World"
    Loop->>DR: "Update()"
    DR->>DR: "前回から 500ms 経ったか"
    DR->>FS: "GetWriteTime(GameLogic.dll)"
    alt "時刻が 0 か lastWriteTime_ と同じ"
        DR-->>Loop: "false"
    else "変わった"
        DR->>FS: "ProbeWritable"
        alt "書き手がいる"
            DR-->>Loop: "false（次フレーム再試行）"
        else "書き込み完了"
            DR->>FS: "CopyFile → cache\\hot\\p{pid}\\v{N}\\GameLogic.dll と .pdb"
            DR->>SH: "LoadModule(コピー)"
            SH->>SH: "LoadLibrary → GameLogic_GetModule → apiVersion 照合"
            SH->>W: "型の Register / UpdateDesc / ReplaceComponentStorage"
            SH->>SH: "BT タスクと Compute カーネルを差し替え"
            SH->>SH: "旧 DLL を FreeLibrary"
            alt "失敗"
                SH-->>DR: "false"
                DR->>DR: "lastWriteTime_ = 今回の時刻<br>コピーを消し counter_ を戻す"
            else "成功"
                SH-->>DR: "true"
                DR->>DR: "lastWriteTime_ 更新<br>loadedHash_ = コピーのバイト列ハッシュ"
            end
            DR-->>Loop: "結果"
        end
    end
```

状態移行の詳細（型の登録、レイアウトが変わったときのカラム移行、消えた型の扱い）は [Script の README.md](../Script/README.md) の `LoadModule` を参照。

### 4.2 関数

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `Init(host, buildDllPath, cacheDir)` | PDB のパスを DLL のパスから作る。キャッシュ先は `<cacheDir>\p<pid>`（同じ exe を複数起動してもぶつからない） |
| `LoadInitial()` | `WaitUntilWritable(dll, 250ms)`（`kInitialDllWaitMs`）の後 `TryCopyAndLoad`。DLL が無ければ false でスクリプト無しで続行 |
| `Update()` | 上の図。リロードしたら true |
| `ReloadNow()` | 時刻を見ずに読み直す（selftest 用） |
| `ProbeWritable(path)` | `GENERIC_READ` と `FILE_SHARE_READ` で開けるか。0 = 書き手なし、それ以外は Win32 エラー |
| `WaitUntilWritable(path, timeoutMs)` | 共有違反（32）の間だけ 1ms ずつ待つ有界版 |
| `LoadedGameVersion()` | ロード中の DLL のバイト列ハッシュ（`SimProvenance.gameVersion`） |

## 5. ReloadHub — アセットのリロード

### 5.1 種類表 `kAssetKinds`

パスの末尾一致で 1 行を引き、種類と一括適用の順位（小さいほど先）を同じ行から決める。振り分けと順位を別々に判定するとずれるため。

| 順位 | 拡張子 | `ReloadKind` |
|---|---|---|
| 0 | `.hlsl`、`.hlsli` | Shader |
| 1 | `.png`、`.tga`、`.jpg`、`.jpeg`、`.dds` | Texture |
| 2 | `.wav`、`.ogg` | AudioClip |
| 3 | `.mat.json` | Material |
| 4 | `.glb`、`.gltf`、`.fbx` | Gltf / Fbx |
| 5 | `.anim.json` | Anim |
| 6 | `.sound.json`、`.impact.json`、`.mixer.json`、`.physmat.json`、`.navfilter.json`、`.bt.json`、`.bb.json`、`.spriteanim.json`、`.shape2d.json`、`.tilepalette.json`、`.tilemap.json`、`.spriteshape.json`、`.feel.json`、`.dmnet` | 各種 |
| 7 | `.actor.json`、`.prefab.json` | Compose |
| 8 | `.scene.json` | Scene |
| 最後 | その他の `.json` | Scene（開いているシーンなら拡張子を問わず差分適用） |

### 5.2 `Update()` の流れ

```mermaid
flowchart TB
    A["PollAsyncCompiles"] --> B{"batching_"}
    B -->|"真"| C["watcher の溜まりを捨てて戻る"]
    B -->|"偽"| D{"保留シーンの適用要求"}
    D -->|"あり"| E["ApplyPendingScene"]
    D -->|"なし"| F["watcher.DrainChanges"]
    E --> F
    F --> G["engineShaderWatcher.DrainChanges"]
    G --> H["各パスを HandleChange"]
    H --> I{"retries_ が空か"}
    I -->|"空"| J["終わり"]
    I -->|"非空"| K{"attempts >= 60"}
    K -->|"真"| L["WARN して諦める"]
    K -->|"偽"| M["HandleChange(path, attempts+1)"]
```

`HandleChange` は種類ごとの `Reload*` を呼び、結果で次を決める: `Reloaded` なら `ReloadCount` を 1 増やす、`Retry`（共有違反 = 書き込み中など）ならリトライ列へ積む、`Skipped` は何もしない。`kReloadRetryMax = 60` は 60 fps で約 1 秒。上限が無いと、外部で消されたファイルが永久に列に残る。

### 5.3 一括適用（M66d）

git などが `assets\` をまとめて書き換えるとき、`BeginBatch` 〜 `EndBatch(changes)` で囲む。間の `Update()` は watcher を捨てるだけで 1 件も適用しない（中間状態を読まないため）。`EndBatch` は `OrderBatch(changes)` の順で適用する。`OrderBatch` は純関数で、種類の順位 → 正規化キーの昇順で並べ（どの機体でも同じ順）、`Deleted` を落とし、`Renamed` は新しい名前を `Modified` と同じに扱う。

★`BeginBatch` を呼んだら、エラーの経路でも必ず `EndBatch({})` を通す。呼ばないとホットリロードが止まったままになる。

### 5.4 開いているシーンの外部変更の保留（M104n）

`SetSceneApplyGate(gate)` の口が偽を返すと、開いているシーンへの外部変更を `pendingScenePath_` に保留する（1 シーン 1 件）。`RequestApplyPendingScene` で次の `Update` に適用し、結果は `TakePendingSceneResult`（`Applied` / `Gone` / `Failed`）で 1 回だけ受け取る。`DiscardPendingScene` で捨てる。口が未設定なら常に適用する（Runtime と Server は設定しない）。口は `Update()` の中でだけ呼ばれ、sim の Tick の中ではない。

## 6. 前提と落とし穴

- **適用はフェーズ 2 だけ。** Tick の途中で型や資産が変わらない。
- **DLL のコピーは元の名前のまま。** 名前を変えると PDB の対応が切れる。
- **ロードできなかった DLL は書き直すまで再試行しない。** 再ビルドすれば読まれる。
- **エンジン組込みシェーダは別の watcher で見る。** `<engineRepo>\assets\shaders` は `assets\` の外なので。レガシー起動では重複するので起動しない。

## 7. テスト

| ファイル | 内容 |
|---|---|
| `DllReloaderSelfTest.cpp` | 7 項目: 基準、share 0 の書き手、share 全許可の書き手、読み手、存在しないパス、`WaitUntilWritable` の有界性、ロードできない DLL を再試行しない |
| `ReloadHubSelfTest.cpp` | 種類表、BT / BB の同内容の再読み込み、シーンの保留（M104n） |

どちらも Fast 層（`SelfTestSuites.cpp` の `dllreloader`、`reloadhub`）。

## 8. 仕様との差

- engine_spec.md §8.4 は「`GameLogic_{counter}.dll` として読み込む」と書いているが、実装は `cache\hot\p{pid}\v{N}\GameLogic.dll` に元の名前でコピーする（PDB の対応のため）。
- engine_spec.md §8 は「検知はワーカースレッド」と書いているが、`DllReloader` はメインスレッドの `Update()` で同期的にポーリングする。`FileWatcher` の内部のスレッド構成はこのページでは確認していない。

## 9. 関連

- [Script](../Script/README.md)（`ScriptHost::LoadModule`）
- [Loop](../Loop/README.md)（フェーズ 2 の呼び出し位置）
- [Schema](../Schema/README.md)
