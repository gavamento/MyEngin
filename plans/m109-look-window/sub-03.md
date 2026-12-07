# sub-03: ポストの物単位 (グループマスク + 合成)

- 依存: sub-02
- 状態: 未着手
- 往復: 0

## やること
spec §4.1「ポストの物単位」。UE の Custom Depth / Custom Stencil と同じ考え方で、ユーザーの `*.post.hlsl` は書き換えずに `ProjectEffectRunner` 側で合成する。

1. **グループマスクパス** (Renderer 層の新しいパス)
   - そのビューの enabled なポストに `group != 0` が 1 つでもあるときだけ走る (無ければ RT も作らず何も触らない)
   - 対象: 実効グループマスクが非 0 の **不透明** アイテム (MeshRenderer。インスタンス対象のものも、スキンメッシュも)。半透明は描かない
   - 出力: グループ 1〜8 の 8 チャネル (例: RGBA8 × 2 の MRT、各アイテムは自分のビットのチャネルに 1、ブレンドは MAX) + 専用深度。VP は **非ジッタ** (`projNoJitter`)
   - スキンは `shadow_depth_skinned.hlsl` と同じボーンパレットの作法で描く
   - 描く場所: 主描画の後・`ResolvePost` の前 (`RenderSystem`)
2. **合成** (`ProjectEffectRunner`)
   - `group = g` のパスは一時バッファへ描き、合成パスで `出力 = lerp(入力, 効果, m)`。`m` = グループ g のマスクを `maskDilatePx` (0〜8) の最大値フィルタで広げ、**専用深度 <= シーン深度 + 許容幅** の画素だけ残したもの (隠れた部分を落とす)
   - 許容幅の決め方 (線形深度の相対値など) と根拠を実装メモへ。正射影 (2D カメラ) でも破綻しないこと
   - BeforeTonemap / AfterTonemap の両挿入点で動く。ping-pong の既存規則 (`RunPasses`) を崩さない
3. マスクの入力 (アイテムと実効グループ) は `RenderSystem` から渡す。生 D3D 型はパスの中に閉じる (規則 15)
4. SelfTest

## やらないこと (このサブでは)
- 半透明・頂点変位の反映・Sprite2D・地形
- 組み込みポストの物単位化
- ポストシェーダーからマスクを直接読む口
- ルック窓 (sub-05)

## 触る場所 (planner の見立て)
- 新規: `src/Engine/Renderer/Passes/` にグループマスクパスと、`assets/shaders/` にマスク描画・合成のシェーダ (エンジン内部用の名前。`Std` 接頭辞は使わない)
- `src/Engine/Renderer/PostFx/ProjectEffectRunner.h/.cpp` (`ProjectPostPassDesc` に group / maskDilatePx、`RunPasses` に合成)、`PostProcess::Resolve` にマスク SRV の受け渡し
- `src/Engine/Engine/Rendering/RenderSystem.cpp` (fxstack の post エントリから group を desc へ流す 2911-2920 行付近、マスクパスの呼び出し)
- `build/*.vcxproj` (ファイル追加後は `tools\gen_project_files.ps1`)
- 参考: `PickingPass` (ID 描画)、`ShadowPass` (スキン深度)、`OcclusionCullPass` (アイテムの扱い)

## 受け入れ条件 (このサブ)
1. WARP: 立方体 A (G1) と、A の一部を前から隠す立方体 B (グループなし)、G1 にグループ付きのポスト (例: 全画面を赤にする試験用ポスト) — A の見えている画素だけ赤、B に隠れた部分と B 自身と背景は元のまま — SelfTest
2. `maskDilatePx = 2` で A の縁の外 2 px まで効く / 0 で効かない — SelfTest
3. スキンメッシュを G1 に入れるとマスクに入る — SelfTest
4. TAA 有効 (Deferred) で 2 フレーム続けて描いたとき、マスクの縁の画素が揺れない (非ジッタの VP) — SelfTest
5. グループ付きのパスが無いビューではマスクパスが 0 回 (カウンタ) で、絵がビット一致 — SelfTest + 既存 golden
6. 正射影カメラでも 1. が成り立つ — SelfTest

## 検証コマンド
- `tools\gen_project_files.ps1` (ファイル追加後)
- ビルド (Debug / Release)
- `bin\x64\Debug\Editor.exe --selftest` → `--selftest-full`
- `tools\check_rules.ps1` (規則 15)
- `tools\replay_verify.bat`

## 実装メモ (coder が追記)

## フィードバック履歴
