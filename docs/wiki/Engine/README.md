# Engine — エンジン本体（Engine.lib）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/`](../../../src/Engine/) |
| 層 | Platform、Core、Renderer、Engine の 4 層 |
| 関連する仕様 | [engine_spec.md](../../../engine_spec.md) §3.1（Layer Structure）、§3.2 |
| 確認したコミット | `2863e97` |

## 1. 役割

静的ライブラリ `Engine.lib` の中身。`Editor.exe` と `Runtime.exe` と `Server.exe` が、これを共有する。
ホットリロードの対象は `GameLogic.dll` だけで、エンジン本体は静的にリンクする（engine_spec.md §3.2）。

## 2. 4 つの層

上の層から下の層への依存だけを許し、逆向きの依存を作らない、という決まりがある（`AGENTS.md` §4.1）。

```mermaid
flowchart TB
    E["Engine<br>約 22 万行・610 ファイル<br>シーン、ループ、物理、音、AI、UI、ネットワーク"]
    R["Renderer<br>約 4.5 万行・184 ファイル<br>DX11 の描画"]
    C["Core<br>約 1.5 万行・52 ファイル<br>ECS、Job、診断、ユーティリティ"]
    P["Platform<br>約 5,200 行・25 ファイル<br>Win32、入力、時間、ソケット"]
    E --> R
    E --> C
    E --> P
    R --> C
    R --> P
    C --> P
```

| 層 | 解説 | 内容 |
|---|---|---|
| Engine | [Engine/](Engine/README.md) | ゲーム機能の大部分。30 のフォルダがある |
| Renderer | [Renderer/](Renderer/README.md) | DirectX 11 の描画パス、シェーダー管理、ポストエフェクト |
| Core | [Core/](Core/README.md) | アーキタイプ ECS、Job システム、ログ、乱数、翻訳 |
| Platform | [Platform/](Platform/README.md) | Win32 のウィンドウ、入力、時間、クラッシュハンドラ、ソケット |

## 3. 現在の依存の例外

実装は、上の決まりを完全には守っていない。コードを読んで見つかった例外を書く。

- Core 層の `src/Engine/Core/Ecs/World.h` が、Renderer 層の `Engine/Renderer/PostFx/CameraFxState.h` を読み込んでいる（Core が Renderer に依存する形）。詳細は [Core/README.md](Core/README.md) にある。
- Core 層の中のフォルダ同士にも、互いに読み込み合う組み合わせがある（Util と Diagnostics、Util と Ecs）。

## 4. 読む順番の目安

1. [Core/Ecs](Core/Ecs/README.md) と [World](Core/Ecs/World.md) — データの置き場所
2. [Engine/Loop](Engine/Loop/README.md) — 1 Frame と 1 Tick の流れ
3. [Engine/Scene](Engine/Scene/README.md) — シーンとワールド行列
4. [Engine/Replay](Engine/Replay/README.md) — 決定性の検証の仕組み
5. 興味のある機能のフォルダ（物理、描画、UI など）

## 5. 関連

- [wiki の目次](../README.md)
- [書き方](../書き方.md)
