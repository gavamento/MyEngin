# Renderer/Shader

| 項目 | 内容 |
|---|---|
| 対象フォルダ | [`src/Engine/Renderer/Shader/`](../../../../../src/Engine/Renderer/Shader/) |
| 層 | Renderer |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §6、[ADR-026](../../../../adr/ADR-026-device-lost-recovery.md)、[ADR-030](../../../../adr/ADR-030-compute-foreach.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

HLSL のソースを D3D11 のシェーダーオブジェクトにする。具体的には次を受け持つ。

- 名前からソースファイルを探す（プロジェクトの `assets\shaders`、エンジンの shaders フォルダ、プロジェクト全体の索引）。
- `D3DCompile` でのコンパイルと、バイトコードのディスクキャッシュ（`ShaderCache`）。
- 起動時の事前コンパイル（プリウォーム）、ファイル変更時の非同期再コンパイル、デバイス消失時の作り直し。
- サーフェスシェーダー（作者が書く `*.surface.hlsl` にエンジンのエントリを足したもの）と、その Properties DSL・リフレクションによるバインド。

コンパイルとキャッシュの詳細は [コンパイルとキャッシュ](コンパイルとキャッシュ.md)、サーフェスシェーダーは [サーフェスシェーダー](サーフェスシェーダー.md) に分けた。

## 2. 構成ファイル

| ファイル | 行数 | 内容 |
|---|---|---|
| [`ShaderManager.h`](../../../../../src/Engine/Renderer/Shader/ShaderManager.h) / [`.cpp`](../../../../../src/Engine/Renderer/Shader/ShaderManager.cpp) | 198 / 1598 | 名前解決、コンパイル、キャッシュ照合、プリウォーム、非同期再コンパイル、復旧 |
| [`ShaderCache.h`](../../../../../src/Engine/Renderer/Shader/ShaderCache.h) / [`.cpp`](../../../../../src/Engine/Renderer/Shader/ShaderCache.cpp) | 57 / 228 | `.shc` ファイルの形式と読み書き |
| [`SurfaceProgram.h`](../../../../../src/Engine/Renderer/Shader/SurfaceProgram.h) | 117 | `SurfaceProgram`、`SurfaceSkinEntries`、エントリごとのリフレクション表 |
| [`SurfaceShaderTypes.h`](../../../../../src/Engine/Renderer/Shader/SurfaceShaderTypes.h) | 110 | 予約 CB（`MyEnginePerFrame` など）の C++ 正本と名前定数 |
| [`SurfaceDrawBind.h`](../../../../../src/Engine/Renderer/Shader/SurfaceDrawBind.h) | 56 | リフレクション表で名前からスロットを引いてバインドする関数 |
| [`ProjectShaderProperties.h`](../../../../../src/Engine/Renderer/Shader/ProjectShaderProperties.h) / [`.cpp`](../../../../../src/Engine/Renderer/Shader/ProjectShaderProperties.cpp) | 159 / 698 | Properties DSL の解析、CB へのパック、`.mat.json` との変換 |
| [`ProjectShaderPropertiesSelfTest.h`](../../../../../src/Engine/Renderer/Shader/ProjectShaderPropertiesSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Shader/ProjectShaderPropertiesSelfTest.cpp) | 14 / 432 | `projectshaderproperties`（Fast） |
| [`ShaderManagerPrewarmSelfTest.h`](../../../../../src/Engine/Renderer/Shader/ShaderManagerPrewarmSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Shader/ShaderManagerPrewarmSelfTest.cpp) | 13 / 246 | `shadermanagerprewarm`（Fast） |
| [`ShaderManagerProjectIndexSelfTest.h`](../../../../../src/Engine/Renderer/Shader/ShaderManagerProjectIndexSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Shader/ShaderManagerProjectIndexSelfTest.cpp) | 7 / 108 | `shadermanagerprojectindex`（Fast） |
| [`SurfaceShaderSelfTest.h`](../../../../../src/Engine/Renderer/Shader/SurfaceShaderSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Shader/SurfaceShaderSelfTest.cpp) | 12 / 612 | `surfaceshader`（Fast） |
| [`SurfaceMaterialSelfTest.h`](../../../../../src/Engine/Renderer/Shader/SurfaceMaterialSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Shader/SurfaceMaterialSelfTest.cpp) | 12 / 1293 | `surfacematerial`（Full） |
| [`SurfaceDeferredSelfTest.h`](../../../../../src/Engine/Renderer/Shader/SurfaceDeferredSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Shader/SurfaceDeferredSelfTest.cpp) | 15 / 1361 | `surfacedeferred`（Full） |
| [`SurfaceSkinSelfTest.h`](../../../../../src/Engine/Renderer/Shader/SurfaceSkinSelfTest.h) / [`.cpp`](../../../../../src/Engine/Renderer/Shader/SurfaceSkinSelfTest.cpp) | 16 / 677 | `surfaceskin`（Full） |

## 3. 公開 API（`ShaderManager`）

| API | 内容 |
|---|---|
| `Init(device, shaderDirs)` | ルートを優先度順に受け取る。上位ルートが下位の同名ファイルを隠していれば `ReportShadowedBuiltins` が内容一致の有無とともに報告する |
| `Load` / `LoadCompute` / `LoadSurface` | ID = `HashStr(name)` を返す。`Init` 前（ヘッドレス）は ID の予約だけ |
| `Get` / `GetSurface` / `GetSurfaceSkin` | プログラムを返す。スキンのエントリは初回要求時に遅延ビルド |
| `Recompile` | 1 本を同期で再コンパイル |
| `RequestRecompileForFile` / `PollAsyncCompiles` | ホットリロードの非同期再コンパイルと差し替え |
| `ReleaseGpu` / `RecreateAll` | デバイス消失からの復旧 |
| `SetAssetsRoot` / `RebuildProjectShaderIndex` / `ResolveShaderPath` / `ProjectShaderNames` | プロジェクト全体の索引 |
| `SetCacheDir` / `CacheHits` / `CacheMisses` / `PrewarmCache` / `ClassifyForPrewarm` | ディスクキャッシュとプリウォーム |

## 4. 型の設計と描画境界

`ShaderManager.h` と `SurfaceProgram.h` は `ID3D11VertexShader` などを `ComPtr` で持つので、規則 16 の許可リストの外からは取り込めない。Engine 層の多くの呼び出し側は `AssetID` だけを持ち、実体は描画パス（Renderer）が `Get` で引く。
一方、`SurfaceShaderTypes.h` は D3D 型を含まず、予約 CB のレイアウトだけを持つ（HLSL 側との一致は `surfaceshader` が `offsetof` で確かめる）。AGENTS.md §4.3 の「C++ と HLSL の共有定数とレイアウトを一致させる」に当たる。
規則 16 全体は [Renderer/Device](../Device/README.md) §8.1。

## 5. 前提と落とし穴

- コンパイルフラグは全構成で同じ（`D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3`）。Debug と Release で別のバイトコードにならない。
- マクロによるバリアントは無い（`pDefines = nullptr`）。「バリアント」はエントリの組み合わせで表す（[サーフェスシェーダー](サーフェスシェーダー.md) §2）。
- 差し替えは Phase 2 のセーフポイント（`ReloadHub::Update`）でだけ行う。フレームの途中でプログラムが変わらない。
- 再コンパイルが失敗しても古いプログラムを使い続ける。

## 6. テスト

| スイート | 固定している性質 |
|---|---|
| `projectshaderproperties` | 仕様例、属性、型としての Range、ブロック無し、閉じないブロック、未知の型 |
| `shadermanagerprewarm` | 分類。デバイス無し・キャッシュ無効では何もしない。プリウォーム後の Load は全部ヒット。ファイルはプリウォーム無しのキャッシュとバイト一致 |
| `shadermanagerprojectindex` | 短名の解決、`.post.hlsl` の重複で両方無効、`.surface` / `.cs` の索引 |
| `surfaceshader` | 予約 CB のオフセットが `offsetof` と一致（`MyEngineWater` を含む）。規約違反は「サーフェス規約」で失敗。実描画で入力レイアウトを確認 |
| `surfacematerial` | `PackPropertiesReflected`、`LoadSurface` の冪等性、ホットリロードで世代 +1、失敗時は古いプログラムを保持、別マネージャでのキャッシュヒット、`MaterialLibrary` の状態とフォールバック、ForwardPath の描画、ToonFlat サンプル、両面描画とラスタライザの復元 |
| `surfacedeferred` | Deferred での速度・影の頂点変位・両面影、固定スロットの保持、影サンプラーが WRAP、水と半透明パスへの影響なし |
| `surfaceskin` | 遅延コンパイル、Forward / Deferred の色、Deferred の速度、CSM 影 |

デバイス復旧時の作り直しは `devicerecovery`（[デバイス消失からの復旧](../Device/デバイス消失からの復旧.md)）。

## 7. 関連

- [Renderer/Device](../Device/README.md)、[Renderer/Compute](../Compute/README.md)
- [Renderer/Pipeline](../Pipeline/README.md)、[Renderer/Passes](../Passes/README.md)、[Renderer/PostFx](../PostFx/README.md) — プログラムを使う側
