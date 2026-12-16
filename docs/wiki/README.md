# MyEngine 実装解説書（wiki）

MyEngine のソースコードを、フォルダ単位で解説する文書群。
関数、変数、処理の流れ、アルゴリズムを、Mermaid の図を交えて説明する。

- 対象の版: `0.95.4`（`kEngineVersion`）
- 確認したコミット: `2863e97`
- 想定する読者: C++20 と DirectX 11 の基礎を知っているエンジン開発者

## 他の文書との分担

| 文書 | 書いてあること |
|---|---|
| [engine_spec.md](../../engine_spec.md) | 仕様。エンジンが何を保証するか、どの機能があるか |
| [docs/adr/](../adr/) | 設計判断の理由。なぜその方式を選んだか |
| [docs/engine-feature-guide.md](../engine-feature-guide.md) | 機能の一覧と使い方 |
| この wiki | 実装の解説。コードがどう動くか、どの関数が何をするか |

仕様と実装が食い違っている箇所を見つけた場合、この wiki は**実装の現状**を書き、食い違いをその場に明記する。

## フォルダ構成

wiki のフォルダは `src/` の構成をそのまま写している。
`src/Engine/Core/Ecs/` の解説は `docs/wiki/Engine/Core/Ecs/` にある。
各フォルダの入口は `README.md` で、内容が多いモジュールはそこから個別のページへ分かれる。

```mermaid
flowchart TD
    Wiki["docs/wiki/"]
    Wiki --> Engine["Engine/<br>エンジン本体 Engine.lib"]
    Wiki --> Shaders["Shaders/<br>HLSL シェーダー"]
    Wiki --> Shared["Shared/<br>DLL 境界の C ABI"]
    Wiki --> Scripting["Scripting/<br>C# スクリプトホスト"]
    Wiki --> GameLogic["GameLogic/<br>ホットリロード対象 DLL"]
    Wiki --> Runtime["Runtime/ ・ Server/ ・ Launcher/<br>実行ファイル"]
    Wiki --> Editor["Editor/<br>ImGui エディタ"]
    Engine --> Platform["Platform/<br>Win32・入力・時間"]
    Engine --> Core["Core/<br>ECS・Job・診断・ユーティリティ"]
    Engine --> Renderer["Renderer/<br>DX11 抽象化・パス・シェーダー管理"]
    Engine --> EngineLayer["Engine/<br>シーン・物理・音・AI・UI ほか"]
```

## 目次

### Engine 層（`src/Engine/`）

状態の欄: ✅ = 作成済み。

| ページ | 内容 | 状態 |
|---|---|---|
| [Engine/](Engine/README.md) | 4 つの層の関係と読む順番 | ✅ |
| [Engine/Platform/](Engine/Platform/README.md) | Win32 ウィンドウ、入力、時間、クラッシュハンドラ、ソケット | ✅ |
| [Engine/Core/](Engine/Core/README.md) | ECS、Job、診断、ユーティリティ、翻訳、組み込みコンポーネントの一覧 | ✅ |
| [Engine/Renderer/](Engine/Renderer/README.md) | DX11 のデバイス、シェーダー、パイプライン、描画パス、ポストエフェクト、レイトレーシング | ✅ |
| [Engine/Engine/](Engine/Engine/README.md) | シーン、ループ、物理、アニメーション、音、AI、UI、ネットワーク、リプレイなど（30 フォルダ） | ✅ |

### そのほかのモジュール

| フォルダ | 内容 | 状態 |
|---|---|---|
| [Shaders/](Shaders/README.md) | `assets/shaders/` の HLSL | 未着手 |
| [Shared/](Shared/README.md) | `EngineAPI.h` などの C ABI 境界 | 未着手 |
| [Scripting/](Scripting/README.md) | CoreCLR と Roslyn による C# スクリプト | 未着手 |
| [GameLogic/](GameLogic/README.md) | ユーザースクリプト DLL | 未着手 |
| [Runtime/](Runtime/README.md) | エディタなしの実行ファイル | 未着手 |
| [Server/](Server/README.md) | ヘッドレス専用サーバ | 未着手 |
| [Launcher/](Launcher/README.md) | ランチャーとインストール処理 | 未着手 |
| [Editor/](Editor/README.md) | エディタ本体、ウィンドウ、変更追跡、ソース管理 | 未着手 |

## この wiki の読み方

各モジュールのページは、原則として次の順に並んでいる。

1. 役割（何をするか、何をしないか）
2. 構成ファイル
3. 全体図
4. 主要な型とメンバー変数
5. 主要な関数（入力 → 処理 → 出力、呼び出し元）
6. 処理の流れ
7. アルゴリズム解説
8. 前提と落とし穴（決定性、寿命、スレッド、ABI）
9. テスト
10. 関連する文書

書き方の決まりは [書き方.md](書き方.md) にまとめてある。ページを追加・更新するときはそれに従う。

## 更新するとき

- コードを変えたら、対応するページの内容と冒頭の「確認したコミット」を更新する。
- 関数名や変数名は、コードから写して書く。記憶で書かない。
- 図を変えたら、GitHub 上の表示で崩れていないか確認する。
