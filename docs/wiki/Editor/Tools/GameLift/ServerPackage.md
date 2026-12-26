# ServerPackage — サーバ版の組み立てと局所起動確認

| 項目 | 内容 |
|---|---|
| 対象ソース | [`ServerPackage.h`](../../../../../src/Editor/Tools/GameLift/ServerPackage.h) / [`.cpp`](../../../../../src/Editor/Tools/GameLift/ServerPackage.cpp) |
| 層 | Editor |
| 関連する仕様 | [spec.md](../../../../../plans/m107-gamelift-editor/spec.md) §4.1.2、D5、D21 |
| 確認したコミット | `2863e97` |

[README.md](README.md) に戻る。

## 1. 役割

ビルド設定で書き出したフォルダから、専用サーバの実行に要る分だけを 1 つのフォルダに集める。EC2 へ上げることを想定した形である。現状の呼び出し口はコマンドライン `Editor.exe --project <proj> --gamelift-server-build <dist>` だけで、GameLift の窓からは呼ばない。

## 2. 入力と出力

| `ServerPackageInput` | 意味 |
|---|---|
| `distDir` | 書き出し済みフォルダ |
| `exeDir` | `Editor.exe` のフォルダ |
| `outputDir` | 組み立て先 |
| `vsInstallDirOverride` | 空なら `vswhere` で探す。テストが偽の VS を指すために使う |

| `ServerPackageResult` | 意味 |
|---|---|
| `ok` / `problems` / `warnings` | 成否、失敗理由の全部、続行できる注意 |
| `outputDir` / `fileCount` / `totalBytes` | 出力先とその量 |
| `contentHash` | `content_manifest.json` の値 |
| `gameLogicHash` | `GameLogic.dll` のバイト列のハッシュ |
| `serverIsDebug` | `exeDir` のフォルダ名が `Debug` か（`IsDebugBuildDir`） |

出力の中身は次のとおり。

| ファイル | 出所 |
|---|---|
| `Server.exe`、`libssl-3-x64.dll`、`libcrypto-3-x64.dll` | `exeDir` |
| `GameLogic.dll`、`assets\`、`cache\cooked\`（あれば） | `distDir` |
| `vc_redist.x64.exe` | Visual Studio の `VC\Redist\MSVC` |
| `install.bat` | `MakeServerInstallBat` が生成 |
| `mye_server_build.json` | 元フォルダ、日時、構成、2 つのハッシュ |

`assets` は焼き直さずにそのまま写す。クライアント（書き出しフォルダの `Runtime.exe`）と `contentHash` を一致させ、接続時の出自照合を通すためである（spec.md D6）。

`vc_redist.x64.exe` を同梱するのは、`libssl` / `libcrypto` が `VCRUNTIME140.dll` に依存し、これが Windows に標準で入っていないためである（spec.md D5）。`install.bat` は `vc_redist` を静かに実行し、戻り値にかかわらず `exit /b 0` で終える。より新しい版が入っていると失敗コードを返すためである。VC++ ランタイムの無い環境で実際に起動できるかは、ヘッダのコメントが「実機で確かめる」としており、確認していない。

`FindVcRedistIn` は版フォルダ名を数値の列として比較する（`14.9.1` より `14.51.x` が新しい）。`v145` のような数値でない名前は、数値の版が無いときだけ使う。`FindVsInstallDirViaVswhere` は `vswhere` を最大 20 秒待つ。

## 3. `BuildServerPackage` の流れ

```mermaid
flowchart TD
    A["入力を点検 (足りないものを全部集める)"] --> B{"problems が空"}
    B -->|"no"| X["何も書かずに返す"]
    B -->|"yes"| C["outputDir.staging へ組む"]
    C --> D{"コピーと書き込みが成功"}
    D -->|"no"| Y["staging を消して返す"]
    D -->|"yes"| E["旧 outputDir を .old へ rename"]
    E --> F["staging を outputDir へ rename"]
    F -->|"失敗"| G["旧を戻し staging を消す"]
    F -->|"成功"| H[".old を削除"]
```

失敗しても `outputDir` が前の状態のまま残るように、一時フォルダで組んでから入れ替える。一時フォルダ名には PID と連番を付ける。

誤って利用者のフォルダを置き換えないために、次を点検する。

- `outputDir` が `distDir` と重ならない（同じ、内側、外側のいずれも拒否）。
- 既存の `outputDir` は、前回の出力（`mye_server_build.json` がある）か空のフォルダだけを置き換える。

`BuildServerPackage` はグローバル状態を持たない（連番の `std::atomic` だけ）ので、別スレッドから呼べる。呼び出しは同期で、`assets` のコピーが終わるまで戻らない。

## 4. 局所起動確認 `ServerLocalCheck`

組んだフォルダの `Server.exe` を実際に起動し、同梱漏れを調べる。

```text
Server.exe --hosting local --port <空きポート> --server-timeout 3
```

作業ディレクトリは組んだフォルダである。合格条件は、終了コード 5（待ち時間切れ）と、ログの `ready on UDP port` の両方である。

| 関数 | 内容 |
|---|---|
| `Start(buildDir, logPath)` | ログは `buildDir` の外に置く。空きポートを `bind(0)` で選ぶ。起動前のファイル一覧を控える |
| `Poll` | 終了していれば判定する。60 秒を超えたら子を終了して失敗 |
| `Cancel` | 子を終了し `Idle` へ戻す。デストラクタも呼ぶ |

状態は `ServerLocalCheckState`（`Idle` / `Running` / `Passed` / `Failed`）である。失敗時の `Summary` にはログの末尾 8 行が入る。

`Server.exe` は作業ディレクトリに `cache\` や `.meta` を作る。そのまま AWS へ上げると混ざるので、`RemoveCreatedFiles` が起動前に無かったパスを削除する。既存ファイルの書き換えは元に戻さない。

この確認で分かるのは、assets、`GameLogic.dll`、シーンの同梱漏れである。VC++ ランタイムの有無は分からない（開発機には入っているため）。

## 5. CLI `RunServerBuildCli`

`EditorMain` が `--gamelift-server-build` を見て呼ぶ。ウィンドウも D3D も作らない。

- 出力先は `<project>\cache\gamelift\server-build\`、確認のログは `<project>\cache\gamelift\server-localcheck.log`。
- 結果を stdout に 1 行、詳細を stderr に出す。
- 終了コードは、組み立てと起動確認の両方が成功で 0、それ以外は 1。

## 6. テスト

[`ServerPackageSelfTest.cpp`](../../../../../src/Editor/Tools/GameLift/ServerPackageSelfTest.cpp)。

- `serverpackage`: 偽の書き出しフォルダ、偽の `exeDir`、偽の VS で、内容、バイト一致、失敗時に出力が変わらないこと、入れ替えの安全側を固定する。
- `serverpackagelocal`: `cmd.exe` を偽の `Server.exe` にした失敗系と、実物が `Editor.exe` の隣にある場合の成功系。実物が無ければ SKIP をログに出す。

## 7. 関連

- [README.md](README.md)
- [`Engine/Engine/Session`](../../../Engine/Engine/Session/README.md) — `ReadContentManifest`、`HashFileBytes` を持つ `Provenance`
- [`Editor/App`](../../App/README.md) — `StartChildProcess`
