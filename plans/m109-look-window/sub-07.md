# sub-07: ポスト共通 CB の拡張と標準ポスト 12 本

- 依存: sub-05
- 状態: 未着手
- 往復: 0

## やること
spec §4.2「MyEnginePostFrame」と §4.3「標準シェーダー集 (ポスト)」。

1. `MyEnginePostFrame` (b0) を 16 → 48 バイトに末尾拡張: `gTime` (= `viewFrameIndex / 60`)、`gFrameIndex`、`gNearZ`、`gFarZ`、`gOrtho`、pad
   - C++ の構造体 (`ProjectEffectRunner::EnginePostCB`) を正本にし、`ProjectPostCommon.hlsli` を写しにする。`Resolve` が受けている `RenderView` から値を詰める
   - SelfTest で include を実際にコンパイルし、D3DReflect のオフセットを `offsetof` と照合 (AGENTS 4.3)
   - 既存の `MyTint.post` / `CrtScanline.post` とプロジェクトの既存 post が無改造でコンパイルできる
2. 標準ポスト 12 本をエンジンの `assets\shaders\` 直下に置く (spec §4.3 の表の短名・既定の挿入点・主な Properties)。各ファイル先頭に用途と注意のコメント
   - 輪郭線は深度のみ (`gSceneDepth` + `gNearZ` / `gFarZ` / `gOrtho` で線形化)。深度 SRV が無い経路 (null) では何もしない (入力をそのまま返す)
   - フィルムグレインは `gTime` / `gFrameIndex` 由来のハッシュノイズ (乱数 API を使わない。同じ gTime なら同じ絵)
   - 色空間: トーンマップ後に置くものは LDR (表示空間) 前提で書く。トーンマップ前のものは HDR リニア前提
3. `LookLibrary` に 12 本を登録 (表示名・説明は StrId で日英、既定の挿入点、カテゴリ)
4. **ポストのサムネイル**: 見本の小さなシーン (球と床など、既存のプレビュー用の描画) を、その 1 パスだけの `LookOverride` で描いた画像をカードと行に出す。生成は既存のサムネイルと同じく描画フェーズで遅延・キャッシュ
   - (sub-04 round 1 で判明) 今の `AssetPreviewCache` は専用の RenderSystem で `cameraOverride` 付き・viewKey 0・`enablePostFx = false` で描いている。このままでは `LookOverride` は効かない (cameraOverride の viewKey 0 は look を無視する規則、ポストは HDR 配管が要る)。ポストのサムネイルは次のどちらかで描き、選んだ方を実装メモへ書く: (A) プレビュー専用の RenderSystem で `enablePostFx = true`、見本シーンに一時のカメラエンティティを置き、cameraOverride なし・viewKey 0 で `look` を渡す (sub-04 で通した経路。TAA・自動露出の履歴は使わない) (B) 同じ専用 RenderSystem で cameraOverride + viewKey 1..3 + `look.sourceCamera` = 一時カメラ (履歴の枠はその RenderSystem 専用なので他ビューと混ざらない)。推奨 A (履歴が要らない静止画で、sub-04 の経路をそのまま使える)。FilmGrain のように gTime で変わる効果はサムネイルでは固定の時刻で撮る
5. SelfTest

## やらないこと (このサブでは)
- 表面の標準シェーダー (sub-08)
- マスクを直接読む予約テクスチャ

## 触る場所 (planner の見立て)
- `assets/shaders/ProjectPostCommon.hlsli`、新規 `assets/shaders/Std*.post.hlsl` (+ `.meta` は既存の生成規則に従う)
- `src/Engine/Renderer/PostFx/ProjectEffectRunner.h/.cpp` (EnginePostCB と詰める所)、`PostProcess.cpp` (view の受け渡し)
- `LookLibrary` (sub-05)、`AssetPreviewCache` (ポストのサムネイル)
- `src/Engine/Core/Localization/LocalizationTable.inl`
- docs: `docs/project-shaders-tex2d-defaults.md` と同じ場所にポスト作者向けの定数の説明を足すかは sub-09 でまとめてもよい

## 受け入れ条件 (このサブ)
1. `MyEnginePostFrame` の C++ と HLSL のオフセット・サイズが一致 — SelfTest (リフレクション照合)
2. gTime = viewFrameIndex/60、gNearZ / gFarZ / gOrtho がカメラの値 — SelfTest
3. 既存の post シェーダー (エンジンの見本 + 一時のプロジェクト post) が無改造でコンパイルできる — SelfTest
4. 12 本すべてコンパイルが通り Properties がパースできる — SelfTest
5. 効果の性質テスト (WARP、決まった入力画像): Grayscale (_Amount 1, _Sepia 0) で r=g=b / HueShift の反転で 1-x / Pixelate でブロック内一定 / Posterize の値が _Levels 段 / FilmGrain が gTime で変わり同じ gTime で一致 / Outline が深度の段差に線を出し平面には出さない / 残りは入力と違う絵になりマゼンタでない — SelfTest
6. ライブラリのカードにポストのサムネイルが出る — スクショ (一時プローブ)
5b. (sub-05 round 2 から) ライブラリのカードは今、説明をツールチップにしか出していない (`LookWindow.cpp` の DrawCards)。spec §4.1「カード = サムネイル・名前・説明」に合わせ、名前の下に説明を薄い色 (TextDim) で 1〜2 行出す (長ければ省略記号、全文はツールチップ)。標準の表面カード (sub-08) にも同じ部品が効く
6b. (ユーザーの追加依頼) 標準ポスト 12 本それぞれを適用した見た目を、sub-05 実装メモの「撮影手順」で撮る (同じ見本シーン・同じカメラ。グループ付きの例として Outline を G1 で 1 枚追加)。画像パスの一覧を実装メモへ (Drive へ入れるのは司会) — スクショ
7. 新規 UI 文字列が日英そろう — `tools\check_rules.ps1`
8. 既存の絵・replay が変わらない — `--selftest-full` + `tools\replay_verify.bat`

## 検証コマンド
- ビルド (Debug / Release)
- `bin\x64\Debug\Editor.exe --selftest` → `--selftest-full`
- `tools\check_rules.ps1`
- `tools\replay_verify.bat`

## 実装メモ (coder が追記)

## フィードバック履歴
