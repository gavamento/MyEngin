# ライティングと BRDF・環境光・空

| 項目 | 内容 |
|---|---|
| 対象ソース | [`assets/shaders/common.hlsli`](../../../assets/shaders/common.hlsli)、[`deferred_light.hlsl`](../../../assets/shaders/deferred_light.hlsl)、IBL ベイク、スカイボックス |
| 関連 | [Passes/空と環境光](../Engine/Renderer/Passes/空と環境光.md)、[Pipeline/DeferredPath](../Engine/Renderer/Pipeline/DeferredPath.md)、[RenderTypes](../Engine/Renderer/Pipeline/RenderTypes.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

直接光の BRDF、環境光（IBL）、大気（距離フォグ）、空の描画を扱う。
Deferred の光パスと Forward の各シェーダーは、同じ `common.hlsli` の関数を呼ぶ。これで 2 つの経路の見た目を合わせている。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`common.hlsli`](../../../assets/shaders/common.hlsli) | 共通の純関数と構造体。`register` 宣言を持たない |
| [`deferred_light.hlsl`](../../../assets/shaders/deferred_light.hlsl) | 全画面の光パス |
| [`ibl_common.hlsli`](../../../assets/shaders/ibl_common.hlsli) | ベイク共通。Hammersley 列、GGX 重点サンプリング、環境の参照 |
| [`ibl_irradiance.hlsl`](../../../assets/shaders/ibl_irradiance.hlsl) | 拡散用 irradiance キューブのベイク |
| [`ibl_prefilter.hlsl`](../../../assets/shaders/ibl_prefilter.hlsl) | 鏡面用 GGX プリフィルタキューブのベイク |
| [`brdf_lut.hlsl`](../../../assets/shaders/brdf_lut.hlsl) | 環境 BRDF の 2D テーブルのベイク |
| [`skybox.hlsl`](../../../assets/shaders/skybox.hlsl) | グラデーション空と手続きの星 |
| [`skybox_cubemap.hlsl`](../../../assets/shaders/skybox_cubemap.hlsl) | キューブマップの空 |
| [`skybox_panoramic.hlsl`](../../../assets/shaders/skybox_panoramic.hlsl) | 正距円筒図法の 2D テクスチャの空 |

## 3. 全体図

```mermaid
flowchart TD
    G["GBuffer<br>albedo / normal / position / material"] --> DL["deferred_light.hlsl"]
    SH["CSM 配列・局所影アトラス"] --> DL
    IB["irradiance / prefiltered / BRDF LUT"] --> DL
    RT["RT GI・影・反射"] --> DL
    DL --> C["common.hlsli<br>ApplyLightingModel / ApplyLightingHybridModel"]
    C --> P["反射プローブの差分"]
    P --> E["自己発光・音響の残光"]
    E --> F["地面の霧"]
    F --> A["解析フォグ / フロクセル"]
    A --> O["HDR シーンカラー"]
```

## 4. 共有する構造体と定数

### `Light`（64 バイト。C++ の `GpuLight`）

| フィールド | 型 | 意味 |
|---|---|---|
| `position` | `float3` | 点・スポットのワールド位置 |
| `range` | `float` | 点・スポットの減衰半径 |
| `direction` | `float3` | 光の進行方向（正規化） |
| `intensity` / `color` | `float` / `float3` | 強さと色 |
| `type` | `int` | 0 = 平行光、1 = 点、2 = スポット |
| `cosInner` / `cosOuter` | `float` | スポットの内角・外角の cos |
| `shadowTile` / `shadowFaces` | `int` | 影アトラスの先頭タイルと面数（0 = 影なし、1 = スポット、6 = 点） |

`rt_common.hlsli` の `RtLight` は末尾の 8 バイトをパディングとして持つ。

### 定数（C++ との一致は `tools/check_rules.ps1` 規則 9 が照合）

| HLSL | 値 | C++ |
|---|---|---|
| `MAX_LIGHTS` | 16 | `kMaxLights`（`RenderTypes.h`） |
| `MYE_SHADING_COUNT` | 5 | `kShadingModelCount`（`ShadingModel.h`） |
| `MYE_SHADING_FIRST_FORWARD_ONLY` | 4 | `kFirstForwardOnlyShadingModel` |
| `MYE_EMISSIVE_MAX` | 8 | `kEmissiveMaxIntensity`（`RenderTypes.h`） |
| `MYE_MAX_SHADOW_TILES` | 16 | `kMaxShadowTiles` |
| `MYE_MAX_REFLECTION_PROBES` | 8 | `kMaxReflectionProbes` |

シェーディングモデルは `MYE_SHADING_DEFAULT_LIT`(0)、`SUBSURFACE`(1)、`CLEAR_COAT`(2)、`UNLIT`(3)、`CLOTH`(4)。
GBuffer の位置テクスチャの w に `1 + 番号` を詰める（`EncodeShadingModelW` / `DecodeShadingModelW`）。
w >= 0.5 が「ジオメトリがある画素」の判定を兼ねる。範囲外の番号は 0（既定）になる。

## 5. 光の評価

### 5.1 `LightSample`（減衰）

点とスポットの減衰は次の式。平行光は `atten = 1`。

```
d     = saturate(1 - dist / range)
atten = d^2
spot  = saturate((dot(-L, lightDir) - cosOuter) / (cosInner - cosOuter))
atten *= spot^2          （スポットだけ）
```

`LightSample` は減衰の正本で、`ApplyLighting` と `particle_light.hlsli` が呼ぶ。影は含めない。
平行光の影は代入、局所光の影は乗算にしている。1 本にまとめると平行光の最下位ビットが変わる、というのがコメントの理由。

### 5.2 既定の BRDF（Cook-Torrance GGX）

`ApplyLighting` はライトを順に足す。

```
a  = roughness^2
D  = a^2 / (PI * (NdH^2 (a^2 - 1) + 1)^2)                  DistributionGGX
k  = (roughness + 1)^2 / 8
G  = G1(NdV) * G1(NdL),  G1(x) = x / (x(1-k) + k)          GeometrySmith
F  = F0 + (1 - F0)(1 - HdV)^5                              FresnelSchlick
spec = D G F / max(4 NdV NdL, 1e-4)
kd = (1 - F)(1 - metallic)
F0 = lerp(0.04, albedo, metallic)
Lo += (kd * albedo + spec) * color * intensity * atten * NdL
```

拡散には `1/PI` を掛けない。コメントは「既存コンテンツの明るさを維持する規約」としている。
この規約に合わせて、irradiance マップは「平均入射色」で焼く（§6）。

### 5.3 追加モデル（`DirectBrdfModel`）

既定の GGX は `ApplyLightingModel` から `ApplyLighting` をそのまま呼ぶ。
追加モデルは別のループに置き、既定の演算列を変えないようにしている（ビット一致を保つため）。

| モデル | 直接光 | 定数 |
|---|---|---|
| 布 | `(albedo + albedo * D_Charlie * V_Neubelt) * NdL`。金属度は 0、F0 は 0.04 | — |
| サブサーフェス | ラップ拡散 `kd*albedo*wrap` + 鏡面 + 背面透過 `albedo*trans*(1-metal)` | wrap 0.5、透過 0.5、指数 4 |
| クリアコート | 下地 GGX を `(1 - coatF)` 倍し、クリア層の GGX を足す | roughness 0.1、F0 0.04 |
| アンリット | albedo をそのまま返す | — |

```
wrap  = saturate((dot(N,L) + w) / (1+w)^2),  w = 0.5
trans = pow(saturate(dot(V, -L)), 4) * 0.5
D_Charlie = (2 + 1/a) * (sin^2 h)^(1/(2a)) / (2 PI),  a = max(rough^2, 1e-3)
V_Neubelt = saturate(1 / max(4 (NdL + NdV - NdL*NdV), 1e-4))
```

### 5.4 法線の加工

- `PerturbNormal`: 頂点タンジェントを使わず、`ddx` / `ddy` で TBN を作る（Christian Schüler の方式）。画面微分を使うので `gHasNormal != 0` の uniform 分岐の中で呼ぶ。
- `SpecularAARoughness`: 画面上の法線の変化量 `0.15 * (|ddx n|^2 + |ddy n|^2)` を 2 倍し、上限 0.2 で `a^2` に足す（M110、Kaplanyan-Tokuyoshi と同じ式）。粗さを上げてハイライトのちらつきを抑える。

## 6. 環境光（IBL、split-sum）

環境項は次の式。`ao` は環境項だけに掛け、直接光には掛けない。

```
kS = F0 + (max(1-rough, F0) - F0)(1 - NdV)^5        FresnelSchlickRoughness
kD = (1 - kS)(1 - metallic)
diffuse  = irradiance(N) * albedo * kD
specular = prefiltered(R, roughness * specMips) * (F0 * lut.x + lut.y)
ambient  = (diffuse + specular) * ao
```

`iblEnabled == 0` のときは `ambient * albedo * (1 - metallic)`。

```mermaid
flowchart LR
    S["空 (cubemap / gradient / panoramic)"] --> EN["SampleEnv<br>ibl_common.hlsli"]
    EN --> IR["ibl_irradiance<br>cos 重みの半球積分"]
    EN --> PF["ibl_prefilter<br>mip = roughness 段"]
    LUT["brdf_lut<br>NdV x roughness"]
    IR --> A["ApplyLighting の環境項"]
    PF --> A
    LUT --> A
```

| ベイク | 方法 | サンプル数 |
|---|---|---|
| irradiance | 方位 32 x 仰角 8 の固定格子。重み `cos * sin` の平均 `Σ L w / Σ w` | 256 |
| prefilter | Hammersley + `ImportanceSampleGGX`、`N = V = R` の近似、`NdL` 重み。roughness <= 0.001 は環境をそのまま返す | 64 |
| BRDF LUT | uv.x = NdV、uv.y = roughness。出力は (scale, bias) | 256 |

Hammersley 列は `RadicalInverse_VdC` によるビット反転。GGX の半ベクトルは次の式で作る。

```
cosTheta = sqrt((1 - xi.y) / (1 + (a^2 - 1) xi.y)),  a = rough^2
phi = 2 PI xi.x
```

BRDF LUT の幾何項は直接光と違う。コードは `a = rough^2`、`k = a^2 / 2`（= `rough^4 / 2`）で計算する。
一般に引用される Karis の IBL 用の式は `k = rough^2 / 2` で、これと異なる。コメントは「k = a²/2（直接光の (r+1)²/8 とは別）」と書いており、意図的かは未確認。

`BakeCB`（b0）はキューブ面の 3 軸 `gFaceForward` / `gFaceRight` / `gFaceUp`、`gRoughness`、`gSrcMode`（0 = cubemap(t0)、1 = gradient、2 = panoramic(t1)）、グラデーションの 3 色を持つ。C++ の `EnvMapBaker` と同じレイアウト。
`SampleEnv` の gradient は `skybox.hlsl` と同じ補間式（`t = d.y`、1.4 倍で飽和）。

## 7. 反射プローブ

`common.hlsli` の関数群。`ReflProbe` は 48 バイト（中心と強度、箱の min とブレンド距離、箱の max と視差補正フラグ）。

| 関数 | 処理 |
|---|---|
| `ReflProbeWeight` | 箱の内側で最も近い面までの距離 `m`。`saturate(m / blend)`。外は 0 |
| `ReflProbeDir` | ボックス投影。反射線を箱の内壁まで延ばし、撮影位置からの向きに直す。`R` の成分が 0 のときは符号を保って `1e-6` を下限にする |
| `ReflProbeSelect` | 重みが最大の 1 個。同点は添字が小さい方（収集側が EntityID 順に並べるので決定的） |
| `ReflProbeRadiance` | `TextureCubeArray` から引き、強度を掛ける |

光パスは、すでに足してある IBL 鏡面との**差分**だけを足す。生の放射輝度を足すと二重になる。

```
color += (probe - iblSpec) * ao * (F0*lut.x + lut.y) * (pw * (1 - wRt))
```

`ssr_trace.hlsl` も同じプローブ値を基準にする。

## 8. `deferred_light.hlsl`

入力の割り当て。C++ とのスロット一致の一部は規則 9 が照合する。

| スロット | 内容 |
|---|---|
| b0 `LightPass` | 環境光、ライト配列、CSM、フォグ、IBL、SSAO、RT、影アトラス、プローブ、フロクセル、音響 |
| t0 - t3 | GBuffer（albedo、normal、position、material） |
| t4 | CSM カスケード配列 |
| t5 - t7 | irradiance、prefiltered、BRDF LUT |
| t8 - t11 | SSAO、RT GI、RT 影、RT 反射 |
| t12 | 局所影アトラス |
| t13 と t16 | 音響の残光 `MYE_ACOUSTIC_SRV_SLOT`（13）と見通しマスク `MYE_ACOUSTIC_FRONT_SRV_SLOT`（16）（[音響の残光](ボリュームと霧.md)参照） |
| t14 / t15 | プローブキューブ配列、フロクセル |
| s0 / s1 | LINEAR CLAMP、比較サンプラ |

処理の順序:

```mermaid
flowchart TD
    A{"albedo.a < 0.5<br>背景か"} -->|"はい"| BG["clear 色 + 地面の霧 + フロクセル"]
    A -->|"いいえ"| M["GBuffer を読み、モデル番号を復号"]
    M --> R["rtRecv = material.a >= 0.5"]
    R --> S["平行光の影: RT か CSM"]
    S --> L["SSAO と局所影を解決"]
    L --> H{"RT の GI か反射が有効か"}
    H -->|"はい"| HY["ApplyLightingHybridModel"]
    H -->|"いいえ"| AL["ApplyLightingModel"]
    HY --> Q["プローブ・自己発光・残光"]
    AL --> Q
    Q --> FG["地面の霧 → 解析フォグ / フロクセル"]
```

`material.a` は「この面が RT を受けるか」のタグ。受けない面は影・GI・反射の 3 項すべてを CSM と IBL に戻す。

### ハイブリッド合成（`ApplyLightingHybrid`）

- 直接光は式を複製せず、`ApplyLighting` を環境光ゼロ・IBL 無効で呼んで取り出す。
- 拡散環境項は、GI があれば `gi * albedo * kD`（AO を掛けない。GI が遮蔽を含むため）。なければ IBL か定数環境光。
- 鏡面環境項は、IBL の値と RT 反射を `RtReflWeight = 1 - smoothstep(fadeStart, maxRough, roughness)` で混ぜる。
- `ApplyLightingHybridModel` は、追加モデルなら「環境ゼロの直接光の差分」（モデル版 − GGX 版）を足す。クリアコートの環境反射は RT 経路では足さない。

## 9. 距離フォグ（解析フォグ）

`ApplyFog` の `mode`: -1 無効、0 線形、1 exp、2 exp2。

```
linear: f = saturate((d - start) / (end - start))
exp:    f = 1 - exp(-density d)
exp2:   f = 1 - exp(-(density d)^2)
color  = lerp(color, fogColor, f)
```

- ハイトフォグ（`heightFalloff > 0`）: 高さに指数で減る密度を視線に沿って積分し、距離 `d` を実効距離に置き換える。`d' = d * exp(-k(camY - base)) * (1 - exp(-kΔy)) / (kΔy)`。指数の引数は ±60 に切る。
- 太陽インスキャッタ: `sunAmount = pow(saturate(dot(rayDir, -sunDir)), power)` でフォグ色を太陽色に寄せる。
- 係数だけが欲しい粒子は `FogFactor` を使う。`ApplyFog` は同じ式を自前で持つ（畳むと golden が変わりうるため）。
- C++ の対応は `PostFxMath.h`（`HeightFogEffectiveDistance` / `SunInscatterFactor`）と `ParticleCurves.h`（`ParticleFogFactor`）。

フロクセルが有効な画素では、`FroxelFogOriginFor` で解析フォグの起点をグリッドの奥端へ押し出す。二重に霧を掛けないための分担である（[ボリュームと霧](ボリュームと霧.md)）。

## 10. 空

全画面三角形を z = 1（far）で描き、深度テスト LESS_EQUAL で空の画素だけを塗る。
視線方向は `gInvViewProj` で NDC の near / far の 2 点を戻して引き算する。定数は b3（`SkyCB`）。

- gradient: `t = dir.y`。上は horizon → top、下は horizon → bottom を `saturate(t * 1.4)` で補間。
- cubemap: `gSky.Sample(dir)`。
- panoramic: `u = 0.5 + atan2(z, x) / 2π`、`v = 0.5 - asin(y) / π`。
- 3 種とも、地面の霧 → フロクセル（最遠テクセル）の順で掛ける。解析フォグは掛けない。

星（`StarField`、`skybox.hlsl` だけ）は次の手順で作る。

1. 方向を 6 面のキューブに割り、面内の uv を `gStars.w` 分割のセルにする（緯度経度だと天頂に星が集まるため）。
2. セル番号を整数ハッシュ `StarHash` に通す。`sin` を使うハッシュは GPU ごとに結果が変わるので使わない。
3. 出現率 `gStars.x` 未満のセルだけに星を置く。中心はセルの [0.25, 0.75] に置き、隣のセルを調べずに済ませる。
4. 明るさは乱数の 6 乗で偏らせる。
5. 半径は `max(0.08, pxCells * 0.7)`。1 画素より小さくしないように広げ、面積比で明るさを割る。
6. `gStarsTime.x`（描画通番 / 60）で瞬かせる。描画の表現だけで、シミュレーション状態は変えない。

`pxCells` は `fwidth(dir)` から求め、分岐の外で計算する（動的分岐内の勾配は未定義のため）。

## 11. 前提と落とし穴

- `common.hlsli` を変えると include する全シェーダーが再コンパイルされる（engine_spec.md §8.1、ファイル先頭コメント）。
- 既定の GGX の演算列を変えると golden 画像が動く。追加の分岐は別経路に置く。
- cbuffer は末尾に追加する。Forward の `PerFrame` は `forward_lit` 系 4 本と地形で同じ並びで、C++ 側のミラーも 2 つ（`ForwardPath.cpp` と `DeferredPath.cpp`）。
- ライト数 16、影アトラス 16 タイル、プローブ 8 個が上限。
- `SampleShadowCSM` の vps の本数はカスケード数 3 と一致が必要。配列長は規則 9 が見るが、引数の本数は見ない。

## 12. 関連

- [影](影.md) / [ジオメトリと補助描画](ジオメトリと補助描画.md) / [ボリュームと霧](ボリュームと霧.md)
- [レイトレーシング](レイトレーシング.md)
