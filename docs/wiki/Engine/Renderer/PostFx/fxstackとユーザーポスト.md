# PostFx/fxstackとユーザーポスト — fxstack 文書とユーザーポストの実行

| 項目 | 内容 |
|---|---|
| 対象ソース | [`FxStackAsset`](../../../../../src/Engine/Renderer/PostFx/FxStackAsset.h)、[`FxStackLibrary`](../../../../../src/Engine/Renderer/PostFx/FxStackLibrary.h)、[`ProjectEffectRunner`](../../../../../src/Engine/Renderer/PostFx/ProjectEffectRunner.h)、[`GroupMaskComposite`](../../../../../src/Engine/Renderer/PostFx/GroupMaskComposite.h)、[`ProjectFxStackPolicy.h`](../../../../../src/Engine/Renderer/PostFx/ProjectFxStackPolicy.h)、[`CameraFxState.h`](../../../../../src/Engine/Renderer/PostFx/CameraFxState.h) |
| 層 | Renderer |
| 関連する仕様 | [ADR-043](../../../../adr/ADR-043-look-window.md)（ルック窓。エディタ視界でも fxstack を注入する例外）、engine_spec.md の M78 / M109 の節 |
| 確認したコミット | `2863e97` |

プロジェクト側のポスト（`*.post.hlsl`）を、`*.fxstack.json` で指定した順に `PostProcess::Resolve` へ差し込む仕組み。組み込みエフェクトの式は [エフェクトのアルゴリズム.md](エフェクトのアルゴリズム.md)、全体は [README.md](README.md)。

## 1. 全体図

```mermaid
flowchart LR
    J["*.fxstack.json"] --> L["FxStackLibrary<br>GUID 別の文書台帳"]
    L --> RS["RenderSystem<br>ResolveFxStack"]
    RS -->|"SetPasses"| R["ProjectEffectRunner"]
    RS -->|"SetCameraState"| CS["CameraFxState<br>カメラ別の上書き値"]
    CS --> R
    R -->|"RunPasses"| PP["PostProcess Resolve"]
    R --> GM["GroupMaskComposite"]
    GP["GroupMaskPass<br>可視マスク"] --> GM
```

## 2. `FxStackAsset`（fxstack.json の型と入出力）

### 型

`FxStackEntry`（1 パス）。

| メンバー | 型 | 意味 |
|---|---|---|
| `kind` | `FxStackKind` | `Post`（0）、`Compute`（1）、`Surface`（2）、`Unknown`（3） |
| `shader` | `string` | `ShaderManager::Load` へ渡す名前（例 `MyTint.post`） |
| `enabled` | `bool` | 既定 true |
| `valid` | `bool` | 読み込み時の検証結果。範囲外の値を持つ行は false。描かないが消さず、保存では元の値を書き戻す。ファイルには書かない |
| `insertion` / `priority` | `PostInsertionPoint` / `int` | Post: 挿入点（`BeforeTonemap` / `AfterTonemap`）と並び順（既定 100） |
| `id` / `writesSceneColor` / `dispatchPoint` | | Compute: id、シーンカラーを書くか、`"BeforePost"` / `"BeforeTonemap"` / `"AfterTonemap"` |
| `properties` | `unordered_map<string, PropValue>` | プロパティ値 |
| `group` / `maskDilatePx` | `int` | Post: 0 = 全体、1〜8 = そのグループの画素だけ。`maskDilatePx` は 0〜8（既定 1） |
| `scope` / `scopeText` / `tag` | | Surface: `All` / `Tag` / `Group` / `Unknown`、元の文字列、タグ番号 0〜63 |
| `inheritBase` ほか | `bool` / `float` | Surface: `includeCustomSurface`、`forceTransparent`、`boundsPadding`（メートル、負は無効）、`doubleSided` |
| `rawJson` | `string` | `Unknown` の元 JSON（書き戻し用） |

`FxStackAsset` は `version`（読んだ版）と `passes`。書き出す版は常に `kFxStackWriteVersion = 2`、読み込みは 1 と 2 を受ける。範囲の定数は `kFxStackMaxGroup = 8`、`kFxStackMaxTag = 63`、`kFxStackMaxMaskDilate = 8`。

### 関数

| 関数 | 内容 |
|---|---|
| `LoadFxStack` / `SaveFxStack` | ファイルの読み書き。失敗は false と `errorMsg` |
| `FxStackFromJsonText` / `FxStackToJsonText` | 文書と JSON 文字列の相互変換。エディタの Undo が文書を丸ごと持つのに使う。ロードと同じ検証・id の振り直し |
| `EnsureUniqueFxStackIds` | 既知の kind の id が空・重複なら `<shader 短名>#n` を振る。先に明示された id を全部登録してから自動採番するので、後ろの明示 id とぶつからない。未知の kind の id には触らない |
| `FxStackEntryEquals` | 保存形式の値として同じか（`valid` は見ない） |
| `InsertionToString` / `InsertionFromString` / `SurfaceScopeToString` | 文字列変換。未知の挿入点は `BeforeTonemap`、`Unknown` のスコープは `"all"` |

読み込みの方針（`FxStackAsset.cpp`）。

- `passes` が無ければ空スタックで成功
- 要素 1 件の破損でスタック全体を捨てず、その要素だけ飛ばす。型の崩れた値（数値欄に文字列など）で `json` が投げる例外は捕まえてロード失敗として返す。`RenderSystem` が描画中に読むので、例外を漏らすとエンジンごと落ちるため
- `kind` の省略は post。post / compute / surface 以外は中身を知らないので丸ごと保持し、保存で書き戻す
- 範囲外は `MarkInvalid`（WARN をログして `valid = false`）。対象は `group` が 0〜8 の外、`maskDilatePx` が 0〜8 の外、`scope = tag` で `tag` が 0〜63 の外、`scope = group` で `group` が 1〜8 の外、未知の `scope`、`boundsPadding < 0`

## 3. `FxStackLibrary`（文書の台帳）

GUID（`AssetID`）別に fxstack 文書を持つ。所有者は `RenderResources`（エンジンに 1 つ）。メインスレッド専用。D3D 型は持たない。

| メンバー | 型 | 意味 |
|---|---|---|
| `entries_` | `unordered_map<uint64_t, Entry>` | GUID から文書 |
| `revisionCounter_` | `uint64_t` | 台帳全体で単調な版番号 |

`Entry` は `doc`、`loaded`、`valid`、`dirty`、`stamp`（最後に読んだ・書いたファイルの更新時刻）、`revision`、`path`（`Reserve` したパス）。

| 関数 | 内容 |
|---|---|
| `Get(guid)` | `Snapshot{ doc, revision }`。`doc` が null なら読めない。未保存でなければ、ファイルの更新時刻が変わったときここで読み直す。`doc` は同じ GUID の次の `Get` / `SetDocument` / `Reserve` までの間だけ使う |
| `SetDocument` | メモリ上の文書を差し替えて未保存にする |
| `Reserve(guid, path)` | まだファイルが無い GUID の空の未保存文書を予約する。空の path は false |
| `MarkSaved` / `IsDirty` / `Discard` | 未保存印の操作。`Discard` はシーンを保存せず切り替えるとき、前のシーンの未保存の適用が次のシーンに残らないようにするのに使う。Undo では呼ばない |
| `Save` | ファイルへ書き、未保存を消す。失敗は false で未保存のまま |
| `DirtyDocuments` | 未保存の GUID を値の昇順で返す（保存の順序を決定的にする） |

未保存の文書はメモリが正本で、ディスクの書き換えでは上書きしない。描画（`RenderSystem::ResolveFxStack`）とエディタ（ルック窓、Inspector、シーン保存）が同じ台帳を読むので、適用しただけの未保存の値が描画に出る。

## 4. `ProjectFxStackPolicy`（注入の可否）

| 関数 | 規則 |
|---|---|
| `ShouldInjectProjectFxStack(cameraOverrideActive, lookRequested)` | `!cameraOverrideActive \|\| lookRequested`。Play と GameView は注入する。CameraOverride 中（Scene View など）は注入しない。例外は `FrameTarget::look` を受けたビュー（ADR-043） |
| `EffectiveFxStack(...)` | 注入しない、`CameraPostFx` が無い、パスが解決できないときは null（そのビューのユーザーポスト・CS を消す）。以前は fxStack を持つカメラから持たないカメラへ切り替えても前のパスが残っていた |
| `NeedsFxStackReload(loadedId, loadedStamp, currentId, currentStamp)` | ID が変わったか更新時刻が変わったときだけ true。毎フレームの同期読み込みと、読めないファイルへの毎フレームの WARN を避ける |

## 5. `ProjectEffectRunner`（ポストの登録と実行）

所有者は `RenderSystem` のビューごとのランナー。`PostProcess::Resolve` が `BeforeTonemap` と `AfterTonemap` の 2 点で `RunPasses` を呼ぶ。

### 主要な型

`ProjectPostPassDesc`: `shaderName`、`insertion`、`priority`（既定 100）、`enabled`、`propertyValues`、`id`、`group`（既定 0）、`maskDilatePx`（既定 1）。

`EnginePostCB`（b0。48 バイト、`static_assert` あり）。HLSL の `ProjectPostCommon.hlsli` の `MyEnginePostFrame` は写しで、オフセットは SelfTest が `D3DReflect` と照合する。

| メンバー | 内容 |
|---|---|
| `screenW`、`screenH`、`invScreenW`、`invScreenH` | 画面サイズと逆数（px） |
| `time` | `viewFrameIndex / 60` 秒（`kTicksPerSecond = 60`。サーフェスの `gTime` と同じ時計） |
| `frameIndex` | `viewFrameIndex` |
| `nearZ`、`farZ` | カメラのクリップ |
| `ortho` | 1 = 正射影（`proj._44 != 0`）、0 = 透視 |

末尾追加だけが後方互換。

`CachedPass`: `desc`、`shaderID`、`schema`（`PropertyParseResult`）、`schemaReady`、`builtFromGeneration`、`userCB`（b1）、`engineCB`（b0）。

### 主要な関数

| 関数 | 内容 |
|---|---|
| `SetPasses(descs)` | 一覧を置き換える。`kMaxPostPasses = 8` を超える分は WARN して切り捨てる。同名（`shaderName` + `insertion`）の既存パスは `propertyValues` だけ更新し、シェーダと CB のキャッシュを維持する |
| `AddPass` / `ClearPasses` | デバッグ用の登録と全消し |
| `HasPasses(insertion)` | その挿入点に enabled なパスが 1 件以上あるか |
| `HasGroupedPasses` / `UsedGroupMask` | enabled で `group != 0` のパスの有無と、使うグループのビット和。`RenderSystem` がグループマスクパスを走らせるかの判定とマスクに描く物の絞り込みに使う |
| `CollectSortedPasses` | `RunPasses` と同じ収集とソートを公開（SelfTest 用） |
| `EnsureCached` | シェーダ ID の取得、`generation` が変わったらスキーマと CB の作り直し（失敗したリロードは旧プログラム・旧世代のままなので、バイトコードとスキーマが揃う）、`FetchPropertySchema` でソースから `Properties` をパース |
| `RunPasses(...)` | 下の「実行の流れ」 |

### 実行の流れ（`RunPasses`）

1. enabled かつ挿入点が一致するパスを集め、`priority` 昇順で `std::stable_sort`（同値は登録順）
2. 各パスで `EnsureCached`。`CameraFxState` があれば `id` ごとの上書き値（`CameraFxPassState`）を更新
3. 書き先を決める。`AfterTonemap` の最後のパスだけ `finalDstRTV`。それ以外は `pingRTA` と `pingRTB` を交互に使う
4. シェーダが無効（コンパイル失敗）なら、マゼンタのシェーダで代替描画する（`MYE_LOG_ERROR`）。エフェクトが壊れても画面全体は失わない
5. 有効なら、`PackProperties` でプロパティ値（上書き値をマージ）を `userCB`（b1）へ書く。`EnginePostCB` を `engineCB`（b0）へ書く。`Tex2D` プロパティはスキーマ宣言順に t2、t3、... へ張る（`texResolver_` で名前または GUID の hex から SRV を解決。未解決は white）
6. `DrawFullscreen`。t0 = シーンカラー、t1 = 深度、s0 = linearClamp。SRV バインド中の RTV を外し、描画後に深度 SRV を必ず外す（DSV との衝突を避ける）
7. `group != 0` なら `GroupMaskComposite::Apply`
8. `BeforeTonemap` は最後の出力の SRV を返し、`Resolve` が `sceneSRV` を更新する。`AfterTonemap`（`finalDstRTV` あり）は null を返す

`Resolve` 側の接続。`AfterTonemap` のパスまたはコンピュートがあるときだけ、トーンマップ / FXAA の出力先を `t.userPostLdr` に変え、最後に外部の `dst` へ出す。どちらも 0 件のときは `dst` へ直接書き、従来と同一経路になる。`AfterTonemap` のポストは `pingRTA = t.ldr`、`pingRTB = t.userPostLdr` で呼び、入力の `t.userPostLdr` と同じテクスチャを書き先にしない。

## 6. `GroupMaskComposite`（グループ付きポストの合成）

`group` が 1〜8 のポストは、効果を一時バッファへ描いてから `出力 = lerp(入力, 効果, 広げたマスク)` を作る。ユーザーのシェーダには触れない。所有は `ProjectEffectRunner` が 1 個。

`Apply(device, shaders, inputSRV, effectSRV, visibleSRV, group, dilatePx, dstRTV, width, height, states)`。

- `visibleSRV` は `GroupMaskPass` が作る可視マスク 2 枚と zlimit の 3 要素。チャンネルは `(group - 1) % 4`、使うテクスチャは `visibleSRV[(group - 1) / 4]`（RGBA の 4 チャンネル x 2 枚 = 8 グループ）
- マスクを使えないとき（`visibleSRV` が null、`group` が範囲外、`effectSRV` が null）は `channel = -1`。合成シェーダーが入力をそのまま写す。チェーンの ping-pong は崩さない
- `dilatePx`（0〜8）が 0 ならマスクをそのまま使う。1 以上なら最大値フィルタを横 → 縦の 2 パスで掛ける。横は `dilateH_`（`R32G32_FLOAT`、R = マスク、G = 近傍で一番近い専用深度）、縦は `dilateV_`（`R8G8B8A8_UNORM`）で、広げた画素の深度を自画素のシーン側の上限（zlimit）と比べ、手前の物の上は落とす
- 一時バッファ: `EffectTarget(device, w, h, hdr)` が `effectHdr_`（`R16G16B16A16_FLOAT`、BeforeTonemap）または `effectLdr_`（`R8G8B8A8_UNORM`、AfterTonemap）を返す。同サイズ・同形式なら作り直さない

グループ付きで効果を描けない（マスク無し、一時バッファ作成失敗）パスは、全体に掛けず入力を写すだけにする（`skipEffect`）。

## 7. `CameraFxState`

カメラのエンティティ単位の fxstack パス上書き状態（ABI v37）。表示専用で、シミュレーションに入らない。`World` がカメラごとに持ち、fxstack の差し替えで捨てる。

| 型 | メンバー | 意味 |
|---|---|---|
| `CameraFxState` | `stack`、`passes`（`unordered_map<string, CameraFxPassState>`、キー = パスの id） | `Find(id)` |
| `CameraFxPassState` | `schema`、`overrides`、`drawn`、`seen`、`schemaSource`、`shaderName` | `Set` はスキーマに無い名前・型違い・非有限値を拒否し、`Range` は範囲に丸める。`RefreshSchema` はシェーダが変わったら既存の上書きを新しいスキーマで検証し直し、合わないものを捨てる |

`RunPasses` が `seen` と `drawn` を立てる。`RenderSystem` は、描画後に `seen` でなかったパス（fxstack から消えた id）の上書きを捨てる。

## 8. 前提と落とし穴

- **エディタ視界は不変。** Scene View（CameraOverride）にはユーザーポストを注入しない。例外はルックを要求したビューだけ（`ShouldInjectProjectFxStack`、ADR-043）。
- **上限。** ユーザーポストは 8 パスまで。超過は黙って切り捨てず WARN する。
- **ホットリロード。** `ShaderProgram::generation` でスキーマと CB を作り直す。以前は `ShaderDirs` 直下しか探さず、assets 内の任意フォルダに置いたポストが空スキーマになって b1 が張られず真っ黒になった（`EnsureCached` のコメント。回帰テスト `TestNestedPostSchemaAndHotReload`）。
- **グループとマスク。** `GroupMaskPass` が走っていないビューでは、グループ付きのポストは効果を描かず入力を写す。
- **sim 非関与。** すべて描画専用。`CameraFxState` も表示専用。
- **コンピュートとサーフェス。** `kind = Compute` の実行は `ProjectComputeRunner`（[Compute](../Compute/README.md)）、`Surface`（描画アイテムのマテリアルを差し替える表面の上書き）の実行はこのフォルダの外で、ここは文書の型だけを持つ（実行側は未確認）。

## 9. テスト

| ファイル | スイート名 | 固定している性質 |
|---|---|---|
| [`FxStackSelfTest.cpp`](../../../../../src/Engine/Renderer/PostFx/FxStackSelfTest.cpp) | `fxstack` | 空 JSON が空スタック、Post の往復、Compute のロード、挿入点の文字列往復、壊れた JSON は失敗、型の崩れた JSON が例外を漏らさない、Post と Compute の混在、Tex2D の往復、CameraOverride 時に注入しない、実効 fxStack の決定、読み直しの条件、v2 の往復（書き出しは常に version 2）、v1 の互換、範囲外は無効扱いで書き戻す、未知の kind を保持、id の一意化、`FxStackLibrary`（未保存・読み直し・保存・予約）、`CameraPostFxFromSettings` が `MergeCameraPostFx` の逆 |
| [`ProjectEffectRunnerSelfTest.cpp`](../../../../../src/Engine/Renderer/PostFx/ProjectEffectRunnerSelfTest.cpp) | `projecteffectrunner` | 空スタックで `HasPasses` が false、挿入点の絞り込み、disabled の除外、`priority` の安定ソート、8 件超の切り捨て、挿入点定数、任意フォルダのポストのスキーマとホットリロード（WARP 実描画） |
| [`StandardPostSelfTest.cpp`](../../../../../src/Engine/Renderer/PostFx/StandardPostSelfTest.cpp) | `standardpost` | `EnginePostCB` のオフセットが `D3DReflect` と一致、値の出所（`RenderView` から `PostFrameParams` から `EnginePostCB`）と GPU への到達、既存のポストが無改造でコンパイル、標準ポスト 12 本（`StdPixelate`、`StdPosterize`、`StdDither`、`StdGrayscale`、`StdOutline`、`StdSharpen`、`StdHalftone`、`StdKuwahara`、`StdLensDistortion`、`StdRadialBlur`、`StdHueShift`、`StdFilmGrain`）のコンパイル・`Properties` のパース・DSL の順序と `cbuffer` の実配置の一致、効果の性質、ハーフトーンの点の並び |

ヘッダ: [`FxStackSelfTest.h`](../../../../../src/Engine/Renderer/PostFx/FxStackSelfTest.h)、[`ProjectEffectRunnerSelfTest.h`](../../../../../src/Engine/Renderer/PostFx/ProjectEffectRunnerSelfTest.h)、[`StandardPostSelfTest.h`](../../../../../src/Engine/Renderer/PostFx/StandardPostSelfTest.h)。3 スイートとも `SelfTestTier::Fast`。

## 10. 関連

- [README.md](README.md)
- [エフェクトのアルゴリズム.md](エフェクトのアルゴリズム.md)
- [Compute](../Compute/README.md): `ProjectComputeRunner`
- [Shader](../Shader/README.md): `ShaderManager`、`ProjectShaderProperties`
- [Passes](../Passes/README.md): `GroupMaskPass`
