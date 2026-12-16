# Engine/Renderer — DirectX 11 の描画層

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Renderer/`](../../../../src/Engine/Renderer/) |
| 層 | Renderer（Core の上、Engine の下） |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §6（Renderer Specification） |
| 確認したコミット | `2863e97` |

## 1. 役割

DirectX 11 を包み、描画パスとシェーダーを管理する層。ソースは 184 ファイル、約 4.5 万行ある。

生の D3D の型を、この層（と、`tools/check_rules.ps1` の規則 16 の許可リストにあるファイル）の外へ出さない、という制約がある。型の作りにどう現れているかは [Device/README.md](Device/README.md) §8.1 に書いた。

シーンから描画する物を集める処理（カリング、影やライトの選択）は、この層ではなく、[Engine/Rendering](../Engine/Rendering/README.md) にある。

## 2. フォルダの一覧

| フォルダ | 内容 |
|---|---|
| [Device](Device/README.md) | DX11 のデバイス、スワップチェーン、GPU デバイスを失ったときの復旧 |
| [Shader](Shader/README.md) | シェーダーのコンパイル、キャッシュ、ホットリロード、サーフェスシェーダー |
| [Texture](Texture/README.md) | テクスチャ |
| [Mesh](Mesh/README.md) | メッシュ |
| [Text](Text/README.md) | フォントアトラスと文字の描画 |
| [ImGui](ImGui/README.md) | ImGui の描画の橋渡し |
| [Compute](Compute/README.md) | コンピュートシェーダーの実行 |
| [Pipeline](Pipeline/README.md) | レンダーパイプライン。Deferred と Forward の 2 つの経路 |
| [Passes](Passes/README.md) | G-Buffer、ライティング、影、SSAO などの描画パス |
| [PostFx](PostFx/README.md) | ポストエフェクト |
| [RayTracing](RayTracing/README.md) | ハイブリッドパストレーシングと ReSTIR |

## 3. 読む順番の目安

```mermaid
flowchart TD
    A["Device<br>デバイスと復旧"] --> B["Shader<br>シェーダーの管理"]
    A --> C["Texture / Mesh / Text<br>リソース"]
    B --> D["Pipeline<br>Deferred と Forward の組み立て"]
    C --> D
    D --> E["Passes<br>各描画パス"]
    E --> F["PostFx<br>ポストエフェクト"]
    E --> G["RayTracing<br>反射・GI・影"]
```

この図は読む順番の目安で、ソース上の依存関係の図ではない。

1. [Device](Device/README.md) で、デバイスとデバイス消失からの復旧を読む。
2. [Shader](Shader/コンパイルとキャッシュ.md) で、シェーダーのソースからバイトコードを得る経路を読む。
3. [Pipeline](Pipeline/README.md) で、1 Frame の中で描画パスが実行される順序を読む。
4. [Passes](Passes/README.md) で、パスごとの入力・出力・アルゴリズムを読む。
5. [PostFx](PostFx/README.md) と [RayTracing](RayTracing/README.md) を読む。

HLSL のシェーダー自体は `assets/shaders/` にあり、解説は [Shaders](../../Shaders/README.md) に置く予定である（未作成）。

## 4. 関連

- [Engine/Rendering](../Engine/Rendering/README.md) — 描画する物の収集、カリング、影とライトの選択
- [Core](../Core/README.md)
- [wiki の目次](../../README.md)
