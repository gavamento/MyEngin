# 2D スプライトと UI

| 項目 | 内容 |
|---|---|
| 対象ソース | `sprite2d*.hlsl`、`ui*.hlsl`（[`assets/shaders/`](../../../assets/shaders/)） |
| 関連 | [Passes/2Dとエディタ補助](../Engine/Renderer/Passes/2Dとエディタ補助.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

2D スプライトとそのライト・影・法線、ゲーム内 UI、SDF 文字、ピクセルパーフェクトの拡大を担う。

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`sprite2d.hlsl`](../../../assets/shaders/sprite2d.hlsl) | スプライトの描画。マスクとライト乗算 |
| [`sprite2d_light.hlsl`](../../../assets/shaders/sprite2d_light.hlsl) | Light2D の形状を加算 |
| [`sprite2d_shadow.hlsl`](../../../assets/shaders/sprite2d_shadow.hlsl) | 影 RT |
| [`sprite2d_normal.hlsl`](../../../assets/shaders/sprite2d_normal.hlsl) | 法線 RT |
| [`sprite2d_blit.hlsl`](../../../assets/shaders/sprite2d_blit.hlsl) | 低解像度 RT を整数倍で貼る |
| [`ui.hlsl`](../../../assets/shaders/ui.hlsl) | UI の四角形とビットマップ文字 |
| [`ui_sdf.hlsl`](../../../assets/shaders/ui_sdf.hlsl) | SDF 文字（`UITextStyle` を持つ文字だけ） |
| [`ui_board.hlsl`](../../../assets/shaders/ui_board.hlsl) | シーンビューに置く UI 板 |

## 3. 全体図

```mermaid
flowchart LR
    SH["sprite2d_shadow<br>影 RT (R8)"] --> LT["sprite2d_light<br>ライトバッファ (RGBA16F)"]
    NM["sprite2d_normal<br>法線 RT"] --> LT
    LT --> SP["sprite2d<br>lit なら乗算"]
    SP --> BL["sprite2d_blit<br>PixelPerfect のとき"]
```

## 4. ライティング

### 4.1 形状（`gSpotB.w`）

- Spot: `radial = saturate((outer - dist)/(outer - inner))^falloff`。角度は `saturate((cos - cosOuter) * invCosRange)`。
- Freeform: 頂点の `edge`（内側 1、外縁 0）を色に掛ける。
- Sprite: テクスチャの `rgb * a`。
- Global はこのシェーダを通らない。パスがクリア色で足す。

影は `rgb *= 1 - shadow * strength`。法線は `rgb *= max(0, n・l)` で、`l = normalize(light.xy - pos, normalMapDistance)`。

### 4.2 影と法線

- 影 RT: 辺をライトから押し出した四辺形に `gParam.y`（1）、`selfShadow == false` の多角形に 0 を書く。
- 法線 RT: クリアは `(0.5, 0.5, 1)`。頂点色を 2x2 行列（回転と flip）として法線の xy に掛ける。色テクスチャの alpha で混ぜるので、透明部分は奥の法線が残る。

### 4.3 スプライト本体

`c = color * tex`。`gMaskClip.x > 0.5` なら `clip(a - y)`。`gLit` のときライトバッファ（t1、s1 linear clamp）を画面 UV で引いて乗算する。s0 はバッチごとに LINEAR / POINT が入れ替わる。

## 5. UI

- `ui.hlsl`: ピクセル座標（左上原点）を `gInvScreen` で NDC にする。出力は `color * tex`。文字はフォントアトラス（rgb=1、a=被覆率）。
- `ui_sdf.hlsl`: R8 の距離場。縁は 128/255。影 → 縁取り → 本体の順に事前乗算で重ね、最後に非事前乗算へ戻す。AA 幅は `ddx` / `ddy` の長さの半分。範囲外は距離 0 として読み、隣のグリフを拾わない。書式は CPU が距離場の単位に換算して頂点に載せる。
- `ui_board.hlsl`: 別 RT に描いた UI（事前乗算色 + α）を z = 0 の四角形に貼る。ブレンドは One / InvSrcAlpha。頂点バッファなし。

`sprite2d_blit` は点サンプルなので、整数倍にしてもぼけない。

## 6. 関連

- [ジオメトリと補助描画](ジオメトリと補助描画.md)
- [Text（グリフ）](../Engine/Renderer/Text/README.md)
