# Core — エンジンの基盤層

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Core/`](../../../../src/Engine/Core/) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §3.1（Layer Structure）、§4（Object Model）、§11（Debug/Release Consistency Policy） |
| 確認したコミット | `2863e97` |

## 1. 役割

Platform 層の上、Renderer 層の下にある層。engine_spec.md §3.1 は Core を「ECS、数学、メモリ、ジョブ、ログ、ファイル監視、シリアライズ」と書いている。実装では次の 6 つの子フォルダに分かれる。

上位層（Renderer、Engine）が持つ機能を Core から呼びたい場面では、上位層が起動時に関数ポインタを差し込む方式を使う（`assetkey::`、`assetguid::`、`importmeta::`）。Core が上位層のヘッダを `#include` しないようにするためである（[Asset](Asset/README.md)）。

## 2. 子フォルダ

| フォルダ | ソース行数 | 内容 | 解説 |
|---|---|---|---|
| [`Ecs/`](../../../../src/Engine/Core/Ecs/) | 7,127 | アーキタイプ ECS（`World`、`Archetype`、`ComponentRegistry`、リフレクション）と組み込みコンポーネント 106 種 | [Ecs/README.md](Ecs/README.md)、[World.md](Ecs/World.md)、[Components.md](Ecs/Components.md) |
| [`Asset/`](../../../../src/Engine/Core/Asset/) | 307 | パス → キー、GUID → パス、`.meta` のインポート設定を引くフック | [Asset/README.md](Asset/README.md) |
| [`Diagnostics/`](../../../../src/Engine/Core/Diagnostics/) | 1,552 | `MYE_CHECK`、ログ、プロファイラ、メモリ計測 | [Diagnostics/README.md](Diagnostics/README.md) |
| [`Jobs/`](../../../../src/Engine/Core/Jobs/) | 519 | 決定論的なレンジ並列 `JobSystem` | [Jobs/README.md](Jobs/README.md) |
| [`Localization/`](../../../../src/Engine/Core/Localization/) | 4,496（うち翻訳表 4,149） | エディタ UI の翻訳表と `Tr()` | [Localization/README.md](Localization/README.md) |
| [`Util/`](../../../../src/Engine/Core/Util/) | 1,087 | FNV-1a、PCG32、バイト列、UTF-8、JSON 変換、ファイル監視、Gerstner 波 | [Util/README.md](Util/README.md) |

行数は各フォルダの全ファイル（SelfTest を含む）を `wc -l` で数えた値。

## 3. フォルダ同士の依存

`#include` を Grep して得た依存（SelfTest だけが使うものは点線）。

```mermaid
flowchart TB
    ECS["Ecs"]
    AST["Asset"]
    DIA["Diagnostics"]
    JOB["Jobs"]
    LOC["Localization"]
    UTL["Util"]
    PLT["Platform<br>(PathUtil)"]
    SHR["Shared<br>(FeelMath.h)"]
    RPF["Renderer/PostFx<br>(CameraFxState.h)"]
    ESC["Engine/Scene<br>(TransformSystem.h)"]
    ECS --> DIA
    ECS --> UTL
    ECS -->|"World.h"| RPF
    ECS -.->|"EcsSelfTest"| ESC
    AST --> UTL
    AST --> PLT
    DIA --> UTL
    JOB -.-> DIA
    LOC -.-> DIA
    LOC -.-> UTL
    UTL --> DIA
    UTL -->|"JsonUtil"| ECS
    UTL --> PLT
    UTL -->|"CurveJson"| SHR
```

読み取れる点は次のとおり。

- `Util` と `Diagnostics` は互いに依存する。`Log.cpp` が `utf8::CopyTruncated` を使い、`FileWatcher.cpp` と `CurveJson.cpp` がログを出す。
- `Util` と `Ecs` も互いに依存する。`JsonUtil.h` が `Ecs/Reflection.h` を、`World.h` と `Components.h` が `Util` の `ByteIo.h`、`Random.h`、`WaveMath.h` などを読む。
- `World.h` は Renderer 層の `Engine/Renderer/PostFx/CameraFxState.h` を `#include` している。§3.1 は下位層から上位層への依存を禁じているので、仕様と食い違う。`World` が表示専用の `cameraFx_` を持つためである（[World.md](Ecs/World.md)）。
- `EcsSelfTest.cpp` は Engine 層の `TransformSystem.h` を読む。テストだけの依存である。
- `Jobs` と `Localization` は本体では他のフォルダに依存しない。

## 4. 層をまたぐ共通の約束

| 約束 | 内容 | 詳しいページ |
|---|---|---|
| 決定性 | ハッシュは FNV-1a（`HashStr`）、乱数は `Pcg32`。どちらも実装を変えるとリプレイが検証できなくなる | [Util](Util/README.md) |
| 構造変更の遅延 | イテレーション中の追加・削除は Tick の終わりに適用する | [World.md](Ecs/World.md) |
| TypeId の固定 | 組み込みコンポーネントは登録順が TypeId。追加は末尾だけ | [Components.md](Ecs/Components.md) |
| 並列化 | 出力次元だけを割る。並列と直列でビット一致させる | [Jobs](Jobs/README.md) |
| Debug と Release の一致 | `MYE_CHECK` は両構成で評価する。プロファイラの値はシミュレーションに使わない | [Diagnostics](Diagnostics/README.md) |
| 文字列 | 内部は UTF-8。固定長バッファへは文字単位で切る。UI 文字列は `Tr()` | [Util](Util/README.md)、[Localization](Localization/README.md) |
| スレッド | プロファイラ、アセットのフック、ECS はメインスレッド専用。`JobSystem` のレンジ関数は World の内部状態を触らない | 各ページ |

## 5. 関連

- [Engine/Platform](../Platform/README.md) — 下の層
- [Engine/Renderer](../Renderer/README.md) — 上の層
- [Engine/Engine](../Engine/README.md) — Core を使うシステム群
- [engine_spec.md](../../../../engine_spec.md) §3.1
