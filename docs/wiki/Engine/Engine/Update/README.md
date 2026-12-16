# Engine/Update — 版の比較、GitHub Release の取得、インストール先

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Update/`](../../../../../src/Engine/Engine/Update/) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §10.17（Distribution and updates）、[ADR-037](../../../../adr/ADR-037-release-launcher.md)、[docs/release.md](../../../../release.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

配布版（M98）の更新に使う、UI を持たない部品。

- 版の表記の解析と比較（`EngineVersion`）
- GitHub REST API の Release JSON の解析と、最新版の選択
- Release の取得と asset のダウンロード（GitHub か、検証用のローカルフォルダ）
- Launcher が入れた配布版の置き場（`%LOCALAPPDATA%\MyEngine`）と、各版の印 `install.json`

受け持たないこと:

- HTTPS、SHA-256、zip の展開 → [Platform](../../Platform/README.md)（`HttpClient`、`Sha256`、`ZipExtract`）
- 版の正本 `kEngineVersion` → [Engine/App](../App/README.md)
- 実際のインストール・削除・画面 → `src/Launcher/`（`InstallService.cpp`、`LauncherUi.cpp`）、エディタの更新画面 → `src/Editor/Update/UpdateWindow.cpp`

ADR-037 の方針として、版の入れ替えは Launcher だけが行う。このフォルダは Launcher とエディタの両方から使われる。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`EngineRelease.h`](../../../../../src/Engine/Engine/Update/EngineRelease.h) / [`.cpp`](../../../../../src/Engine/Engine/Update/EngineRelease.cpp) | `EngineVersion`、`ReleaseInfo`、解析、比較、取得 |
| [`InstallLayout.h`](../../../../../src/Engine/Engine/Update/InstallLayout.h) / [`.cpp`](../../../../../src/Engine/Engine/Update/InstallLayout.cpp) | 置き場のパス、`install.json`、`engine_dirs.json`、インストール済みの版の走査 |
| [`UpdateSelfTest.h`](../../../../../src/Engine/Engine/Update/UpdateSelfTest.h) / [`.cpp`](../../../../../src/Engine/Engine/Update/UpdateSelfTest.cpp) | 版・Release JSON・SHA-256・zip・ローカル取得元・HTTP の拒否のテスト |

## 3. 全体図

```mermaid
flowchart LR
    LU["Launcher<br>InstallService / LauncherUi"] --> FR["FetchLatestRelease"]
    ED["Editor<br>UpdateWindow"] --> FR
    FR --> SRC{"ReleaseSource<br>localDir が空?"}
    SRC -->|"はい"| GH["api.github.com<br>HttpGetText"]
    SRC -->|"いいえ"| LJ["localDir/release.json"]
    GH --> PG["ParseGitHubReleases"]
    LJ --> PG
    PG --> PL["PickLatestRelease<br>CompareEngineVersion"]
    PL --> FA["FetchReleaseAsset<br>zip / .sha256"]
    FA --> IL["InstallLayout<br>Engine/版/install.json"]
    LU --> SC["ScanInstalledEngines"]
    SC --> IL
```

## 4. 主要な型と定数

### 定数（`EngineRelease.h`）

| 定数 | 値 | 意味 |
|---|---|---|
| `kReleaseRepoOwner` / `kReleaseRepoName` | `"gavamento"` / `"MyEngin"` | 配布元のリポジトリ |
| `kLauncherAssetName` | `"MyEngineLauncher.exe"` | Release の asset 名。`release.yml` / `make_dist.ps1` と同じにする |
| `kReleaseSourceEnv` | `L"MYE_RELEASE_SOURCE"` | 取得元をローカルフォルダへ向ける環境変数 |

`EngineRelease.cpp` の内部定数: API 応答の上限 `kApiResponseLimit` = 4 MiB、小さな asset の上限 `kSmallAssetLimit` = 64 KiB、ローカルコピーの単位 `kCopyChunkBytes` = 1 MiB、プレリリースを含めるときの一覧の件数 `kReleaseListPageSize` = 30、ローカル取得元のファイル名 `kLocalReleaseFile` = `"release.json"`。

### `EngineVersion`

| メンバー | 型 | 意味 |
|---|---|---|
| `parts` | `std::array<uint32_t, 4>` | 数字の段。最大 4 段、足りない段は 0 |
| `suffix` | `std::string` | `-` の後ろ。空なら正式版 |
| `text` | `std::string` | 先頭の `v` を外した元の表記（asset 名とフォルダ名に使う） |
| `valid` | `bool` | 解析に成功したか |

ヘッダの例は `"0.6.8.22"` / `"v0.6.8.23-rc1"` で 4 段まで受ける。現在の製品の版は AGENTS.md の `nn.xxx.yyy`（3 段）で、3 段の版は 4 段目が 0 として比べられる。

### `ReleaseAsset` / `ReleaseInfo`

| 型 | メンバー | 意味 |
|---|---|---|
| `ReleaseAsset` | `name`, `url`, `size` | asset 名、`browser_download_url`（ローカル取得元ではフォルダからの相対パスも可）、バイト数 |
| `ReleaseInfo` | `tag`, `version` | タグと、それを解析した版 |
| | `title`, `notes`, `publishedAt` | `name`、`body`（Markdown のまま）、`published_at` |
| | `prerelease`, `draft` | GitHub のフラグ |
| | `assets` | `std::vector<ReleaseAsset>` |

### `ReleaseSource` / `FetchReleaseResult`

`ReleaseSource::localDir` が空なら GitHub、そうでなければローカルフォルダ。`FetchReleaseResult` は `ok`（通信と解析が成功）、`found`（対象の Release があった）、`error`、`release` を持つ。

### 置き場（`InstallLayout.h`）

ヘッダのコメントにある構成:

```
<root>\Engine\<版>\              配布 zip の中身 + install.json
<root>\Engine\<版>.staging-*     展開中
<root>\Engine\<版>.deleting-*    削除中
<root>\Launcher\MyEngineLauncher.exe
<root>\Downloads\*.part
<root>\engine_dirs.json          利用者が選んだ版の置き場 (ADR-037 D11)
```

`<root>` は `%LOCALAPPDATA%\MyEngine`。検証では `MYE_INSTALL_ROOT`（`kInstallRootEnv`）で差し替える。

| 定数 | 値 |
|---|---|
| `kInstallMarkerFile` | `L"install.json"` |
| `kLauncherExeName` | `L"MyEngineLauncher.exe"` |
| `kStagingInfix` / `kDeletingInfix` | `L".staging-"` / `L".deleting-"` |

### `InstallMarker` / `InstalledEngine`

| 型 | メンバー | 意味 |
|---|---|---|
| `InstallMarker` | `version` | 先頭の `v` を外した表記（フォルダ名と同じ） |
| | `tag`, `sha256`, `installedAt` | タグ、入れた zip の SHA-256、UTC の ISO 8601（表示用） |
| `InstalledEngine` | `version`, `dir`, `marker` | 解析した版、フォルダ、印 |

## 5. 主要な関数

### `ParseEngineVersion`

`bool ParseEngineVersion(std::string_view text, EngineVersion& out)`

1. 先頭の `v` / `V` を外す。
2. 最初の `-` で数字部と `suffix` に分ける。`suffix` は空を拒み、英数字とドットだけを許す（asset 名とフォルダ名に入るため）。
3. 数字部を `.` で区切り、各段は 1〜9 桁の数字、段数は 4 以下。空の段（`"1..2"` や末尾の `.`）は拒む。

古いマイルストーンのタグのような不正な表記は false になる（テストで固定）。

### `CompareEngineVersion`

`int CompareEngineVersion(const EngineVersion& a, const EngineVersion& b)`

`parts` を先頭から比べ、同じなら `suffix` を比べる。正式版（`suffix` が空）はプレリリースより新しい。両方プレリリースなら `CompareNatural`（数字の並びを数として比べる自然順。`"rc2"` < `"rc10"`）を使う。

### `CurrentEngineVersion` / asset 名

`CurrentEngineVersion` は `kEngineVersion` を解析して返す。`EnginePackageAssetName` は `"MyEngine-<text>-win64.zip"`、`EnginePackageHashAssetName` はその後ろに `.sha256` を付けた名前を返す。

### `ParseGitHubReleases` / `PickLatestRelease`

`ParseGitHubReleases` は Release 1 件（オブジェクト）か一覧（配列）を読む。`tag_name` が版として読めない Release は捨てる。asset は `name` と `browser_download_url` が両方あるものだけを残す。JSON が壊れていれば false とエラー文。

`PickLatestRelease` は下書きを除き、`includePrerelease` が偽ならプレリリースも除いて、`CompareEngineVersion` が最大のものを返す。無ければ nullptr。計算量は O(n)。

### `ParseSha256Text`

sha256sum 形式（`"<64 桁の 16 進>  <名前>"`）から 16 進を取り出し、小文字にする。UTF-8 BOM と先頭の空白を飛ばす。64 桁に満たないか、65 桁目も 16 進なら false。

### `ResolveReleaseSource` / `FetchLatestRelease`

取得元は、コマンドラインの `--release-source <dir>`、環境変数 `MYE_RELEASE_SOURCE`、GitHub の順に決まる。

`FetchLatestRelease(source, includePrerelease, cancel)`:

- ローカル: `<localDir>\release.json` を最大 4 MiB 読む。
- GitHub: 正式版だけなら `/repos/<owner>/<name>/releases/latest`（GitHub 側で下書きとプレリリースが除かれる）、含めるなら `?per_page=30` の一覧を `HttpGetText` で取る。404 は「Release が 1 件も無い」として `ok = true`、`found = false` にする。
- その後 `ParseGitHubReleases` と `PickLatestRelease`。

HTTP の要求には User-Agent `MyEngine/<kEngineVersion>`、`Accept: application/vnd.github+json`、`X-GitHub-Api-Version: 2022-11-28` を付ける。

### `FetchReleaseAsset` / `FetchReleaseAssetText`

URL が `https://` で始まるか取得元が GitHub なら、`HttpDownloadFile` / `HttpGetText`（上限 64 KiB）を使う。ローカル取得元では、相対パスを取得元フォルダから解決し、1 MiB ずつコピーして進捗を呼び、`cancel` を見る。失敗やキャンセルでは書きかけのファイルを消す。

### インストール先の関数

| 関数 | 処理 |
|---|---|
| `InstallRoot()` | `MYE_INSTALL_ROOT`、無ければ `%LOCALAPPDATA%\MyEngine`（`LOCALAPPDATA` が無ければ exe のフォルダ） |
| `EnginesDir` / `LauncherDir` / `DownloadsDir` | `<root>\Engine` / `\Launcher` / `\Downloads` |
| `InstalledBinDir` / `InstalledEditorPath` | `<install>\bin\x64\Release`、その `Editor.exe`（`make_dist.ps1` の構成） |
| `ReadInstallMarker` / `WriteInstallMarker` | `install.json` の読み書き。`version` が空なら読み込み失敗。書き込みは `WriteFileReplacing` |
| `KnownEnginesDirs(root)` | 先頭に既定の `<root>\Engine`、続いて `engine_dirs.json` の `dirs`。同じフォルダは 1 つにまとめる |
| `PreferredEnginesDir(root)` | `engine_dirs.json` の `last`、無ければ既定 |
| `RememberEnginesDir(root, dir)` | 一覧に足し、`last` にする。インストールを始める前に呼び、失敗したらインストールしない（一覧に無い置き場の版は Launcher から見えなくなるため） |
| `SameEnginesDir(a, b)` | 絶対パス化・`lexically_normal`・末尾の区切りの除去の後、大文字小文字を無視して比べる |
| `ScanInstalledEngines(root)` | §7 |
| `IsInsideInstalledEngine(path)` | `path` かその祖先に `install.json` があるか。版の中へ版を入れないため |
| `IsInstallWorkFolderName(name)` | `<版>.staging-<数字>` / `<版>.deleting-<数字>` の形か。利用者が選んだフォルダには他の物もあるので、片付けはこの形だけを対象にする |
| `RecordLauncherLocation` / `RecordedLauncherPath` | `<root>\launcher_location.json` に Launcher の場所を記録 / 読む。ファイルが消えていれば空 |
| `FindManagedInstallDir(exeDir)` | exe のフォルダの 3 段上に `install.json` があればそのフォルダ。無ければ空（リポジトリのビルドや手で展開した zip） |

Launcher の場所を記録する理由: Launcher は自分を勝手に複製しない。自分を写して居座る動きは振る舞い検知に疑われる（ADR-037 D7）。そこで利用者が置いた場所を記録し、エディタの「更新して再起動」がそれを辿る。

## 6. 処理の流れ

エディタまたは Launcher が最新版を確かめる流れ。ダウンロード後の検証と展開は呼び出し側（Launcher）が行う。

```mermaid
sequenceDiagram
    participant C as "Launcher / UpdateWindow"
    participant R as "EngineRelease"
    participant H as "HttpClient"
    C->>R: ResolveReleaseSource(cli)
    C->>R: FetchLatestRelease(source, pre, cancel)
    R->>H: HttpGetText(releases/latest)
    H-->>R: JSON
    R->>R: ParseGitHubReleases / PickLatestRelease
    R-->>C: FetchReleaseResult
    C->>R: CompareEngineVersion(最新, CurrentEngineVersion())
    C->>R: FindReleaseAsset(zip / .sha256)
    C->>R: FetchReleaseAsset / FetchReleaseAssetText
    C->>R: ParseSha256Text
```

## 7. アルゴリズム解説

### インストール済みの版の走査 `ScanInstalledEngines`

```mermaid
flowchart TD
    A["KnownEnginesDirs の各置き場"] --> B["directory_iterator<br>(エラーなら黙って飛ばす)"]
    B --> C{"名前に .staging- / .deleting-?"}
    C -->|"はい"| B
    C -->|"いいえ"| D{"install.json を読めて<br>版が解析でき<br>フォルダ名 == 版の text?"}
    D -->|"いいえ"| B
    D -->|"はい"| E["out に追加"]
    E --> F["stable_sort<br>版の新しい順"]
```

見えない置き場（取り外したドライブなど）は黙って飛ばす。記録は残すので、戻れば再び一覧に出る。印の無いフォルダや、名前と版が食い違うフォルダは Launcher の管理外として触らない。`stable_sort` なので、同じ版が複数の置き場にあれば置き場の一覧の順（既定が先）に並ぶ。計算量は置き場のエントリ数を N として O(N log N)。

## 8. 前提と落とし穴

- **sim と無関係**: このフォルダは決定性に関わらない。Tick の中から呼ばない。
- **ブロッキング**: `FetchLatestRelease` などは同期の HTTP 呼び出しで、`cancel` だけが中断手段。UI スレッドから直接呼ぶと固まる。呼び出し側がどのスレッドで呼ぶかはこのページでは未確認。
- **asset 名の契約**: `MyEngine-<版>-win64.zip` と `kLauncherAssetName` は `release.yml` / `make_dist.ps1` と一致させる。
- **版の表記**: `suffix` は英数字とドットだけ。AGENTS.md のプレリリース規則（`-` の後に英数字とドット）と同じ。
- **フォルダ名と版**: 置き場のフォルダ名は `EngineVersion::text` と一致しなければ無視される。手で改名すると Launcher から見えなくなる。

## 9. テスト

[`UpdateSelfTest.cpp`](../../../../../src/Engine/Engine/Update/UpdateSelfTest.cpp) の `RunUpdateSelfTest`（スイート名 `update`、Fast 層）。

| テスト | 固定している性質 |
|---|---|
| 版の解析 | `0.6.8.22`、`v0.6.8.23-rc1`、`1.2` を読む。不正な表記（古いマイルストーンのタグを含む）を拒む。`kEngineVersion` が解析できる |
| 版の比較 | 最後の段、前の段が優先、欠けた段は 0、プレリリースは正式版より古いが前の正式版より新しい、`suffix` の数字は自然順 |
| Release JSON | 不正なタグを捨てる、プレリリースは許したときだけ選ぶ、壊れた JSON は失敗、空の一覧は最新なし、asset 名 |
| SHA-256 テキスト | 大文字を小文字に、BOM を飛ばす、短すぎる・65 桁は拒む。`Sha256` の既知値 |
| zip | 安全でない名前（`..`、空の段、`COM0` などの予約名）を拒む、進捗が合計に届く、最上位フォルダを保つ展開、CRC 不一致・切り詰めで失敗、キャンセルで止まる |
| ローカル取得元 | コマンドラインが優先、コピーした asset が公開された SHA-256 と一致、`release.json` が無ければエラー（落ちない） |
| HTTP | 平文の `http` は接続前に拒む、不正な URL は失敗 |

`InstallLayout` の関数は主に `src/Launcher/LauncherSelfTest.cpp` が使っている（18 箇所）。

## 10. 関連

- [Engine/App](../App/README.md) — `kEngineVersion`
- [Platform](../../Platform/README.md) — `HttpClient`、`Sha256`、`ZipExtract`、`DownloadTrust`
- [ADR-037](../../../../adr/ADR-037-release-launcher.md)、[docs/release.md](../../../../release.md)
- [engine_spec.md](../../../../../engine_spec.md) §10.17
