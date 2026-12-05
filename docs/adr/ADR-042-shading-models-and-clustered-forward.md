# ADR-042: シェーディングモデルを G-Buffer の position.w に載せ、G-Buffer に入らないモデルは Deferred の後段で Forward 描画する

- 状態: 段階 1 (シェーディングモデル) 実装済み・Windows 未検証 (2026-12-03)。段階 2 (Clustered ライトカリング) は設計のみで未実装
- 関連: [ADR-007](ADR-007-dual-render-path.md) (Forward / Deferred の二系統、ライティング関数の共有)

## 背景

Deferred は 1 種類の BRDF (Cook-Torrance GGX) を前提に G-Buffer を組んでおり、次の 3 つを扱う手段がなかった。

- 半透明
- GGX 以外の BRDF (散乱・クリアコート・布など)
- 追加パラメータを要するシェーディングモデル

半透明は既に `DeferredPath::RenderTransparent` が `forward_lit` で後段描画しているので、新規に必要なのは残りの 2 つだった。
ライトも `cbuffer` の `gLights[16]` を全画素が全数ループしており、半透明・Forward 側の光源数を増やす余地がない (段階 2)。

## 決定 (段階 1)

1. **モデル番号は `Material::shadingModel` に持つ。**
   - 旧 `pad0` の 4 バイトを使うので、`sizeof(Material) == 64` と cooked キャッシュのレイアウトは不変。旧キャッシュは 0 = `defaultLit` と読める。
   - `.mat.json` には名前で書く (`ShadingModelJson.h` が受理規則の唯一の実装で、Inspector も同じ関数を呼ぶ)。
2. **G-Buffer は増やさない。position (RT2, `R16G16B16A16_FLOAT`) の w に `1 + 番号` を詰める。**
   - w は「ジオメトリ有り」の判定 (`>= 0.5`) として SSAO・デカール・RT 影フィルタが読んでいる。1 以上の整数ならその判定を壊さない。fp16 は小さい整数を正確に持つ。
   - デカールは RT2 を書かないので番号が上書きされない。
   - material (RT3) の a は「RT を受けるか」、法線 (RT1) の a はデカールのブレンド係数として既に使われており、空いていない。
3. **既定 GGX は従来の `ApplyLighting` をそのまま通す。** 追加モデルは `ApplyLightingModel` の別ループにする。
   - ループを共通化すると全 lit シェーダの演算列が変わり、golden が全部動く。
   - RT ハイブリッド経路の環境項 (GI・反射) は GGX のままにして、直接光だけをモデルの値に差し替える (`ApplyLightingHybridModel`)。
4. **G-Buffer に入らないモデルは「Forward 専用」(番号 `>= kFirstForwardOnlyShadingModel`) とする。**
   - Deferred でも G-Buffer に書かず、SSR・不透明サーフェス段の後、水面の前に `forward_lit` で描く (`RenderForwardOnlyOpaque`)。
   - 水面の前に置くのは、水面が深度を書かないため。
   - ただしスキンメッシュは `forward_lit` にスキニングが無いので G-Buffer に残し、光パスの同じ BRDF で塗る。
5. **`MaterialCB` (b2) は 16 → 32 バイト。** 2 行目に `shadingModel` を末尾 append した。宣言していない HLSL は読まないだけなので、地形などは無変更。

## 却下した案

- **G-Buffer に RT を 1 枚追加する。** 帯域とメモリが全画素で増える。番号だけなら既存の空きで足りる。
- **material.a を流用する。** RT 受け取りフラグと衝突する。
- **Forward 専用モデル用にキューのバケットを分ける。** `RenderQueue` とその生成側 (RenderSystem) の両方に波及する。DeferredPath 内で添字を集めるだけで足り、既存のサーフェス段 (`surfaceOpaqueIdx`) と同じ型になる。

## 制限

- Forward 専用モデルには SSAO・SSR・デカール・画面速度 (TAA の再投影) が乗らない。
- 追加モデルのパラメータは固定値。クリア層の roughness 0.1 と F0 0.04、SSS のラップ量と透過量。
- RT 経路ではクリア層の環境反射が無い。

## 段階 2 (未実装・設計)

- ライトを `StructuredBuffer<Light>` (上限 256) へ移す。
- 16x9x24 (Z は対数分割) のクラスタへ Compute でカリングし、Deferred の光パス・Forward・Forward 専用・半透明が同じリストを引く。
- クラスタ内の添字はライト番号の昇順に並べる。atomic の到着順に依存しないためで、ピクセル回帰を安定させる。
- `kMaxLights = 16` の cbuffer 経路 (RT・霧・サーフェス・影) は、当面は強度上位 16 本のサブセットを渡して互換を保つ。
