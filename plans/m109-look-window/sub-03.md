# sub-03: ポストの物単位 (グループマスク + 合成)

- 依存: sub-02
- 状態: OK (commit 65d08a32)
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
   - (round 1 の判定で明確化。spec §4.1) 順序は「見えている画素の判定 → 深度ごと膨張 (広げた画素は近傍の一番近い専用深度を持つ) → 広げた画素もシーン深度と比べる」。比べる相手はジッタ無しのビューでは同じ画素のシーン深度、TAA のジッタがあるビューだけ 3x3 近傍の最大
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
7. (round 1 の判定で追加) ジッタ無し (Forward、TAA なし) では、B の画素は A に接する縁を含めて 1 つも変わらない (しみ出し 0、元の絵とビット一致)。TAA ありのしみ出しは最大 1 画素 (画素数を実装メモへ) — SelfTest
8. (round 1 の判定で追加) `maskDilatePx = 2` のとき、A の縁の外の背景には 2 px 効き、A を前から隠す B の画素には (A の見えている縁に接するところも) 効かない — SelfTest (ジッタ無し)

## 検証コマンド
- `tools\gen_project_files.ps1` (ファイル追加後)
- ビルド (Debug / Release)
- `bin\x64\Debug\Editor.exe --selftest` → `--selftest-full`
- `tools\check_rules.ps1` (規則 15)
- `tools\replay_verify.bat`

## 実装メモ (coder が追記)

### round 1 (SELF_EVAL の写し)

実装:
- `assets/shaders/group_mask.hlsl` / `group_mask_skinned.hlsl` / `group_mask_common.hlsli`: グループ 1..4 を MRT0、5..8 を MRT1 の RGBA へ 0/1 で描く (静的 / スキン)。スキンは shadow_depth_skinned と同じ b3 パレット・同じ式
- `assets/shaders/group_mask_resolve.hlsl`: 専用深度とシーン深度を線形な視深度で比べ、隠れた画素のマスクを 0 にする (可視マスク 2 枚)
- `assets/shaders/group_mask_dilate.hlsl` / `group_mask_composite.hlsl` / `group_mask_fullscreen.hlsli`: 最大値フィルタ (横 → 縦) と `lerp(入力, 効果, マスク)`
- `src/Engine/Renderer/Passes/GroupMaskPass.{h,cpp}`: マスク描画 + 可視判定。遅延 Init、`RunCount` などの統計
- `src/Engine/Renderer/PostFx/GroupMaskComposite.{h,cpp}`: 効果の一時 RT・膨張・合成
- `ProjectEffectRunner`: `ProjectPostPassDesc.group / maskDilatePx`、`HasGroupedPasses / UsedGroupMask`、`RunPasses` の末尾引数 `groupVisibleSRV`、group != 0 のパスは効果を一時バッファへ描いてから合成
- `PostProcess::Resolve`: `view.groupMaskSRV` をランナーへ渡す。`RenderView::groupMaskSRV[2]` (末尾追加)
- `RenderSystem::ResolvePost`: fxstack の group / maskDilatePx を desc へ流す。グループ付きの有効なパスがあるビューだけ、不透明キューから実効グループ (パスが使うグループと AND) が非 0 の物を集めてマスクパスを走らせる
- `GroupMaskSelfTest.{h,cpp}` と `SelfTestSuites.cpp` (groupmask = Fast / groupmaskrender = Full)、`tools/check_rules.ps1` の規則 9 の照合表に `group_mask_skinned.hlsl` を 1 行

仕様との差分:
- [追加] 深度比較は「許容幅」だけでなく「シーン深度の 3x3 近傍の最大」と比べる。許容幅だけ (相対 0.4% + 2 mm) の初版は TAA 有効で赤い画素数が 145 / 166 / 144 と揺れた (A の壁の縁。主描画の深度はジッタ付き) ため。代償: 隠れた物の縁から最大 1 画素しみ出す
- [追加] マスクに描く物を「パスが使うグループ (UsedGroupMask) と AND が非 0」の物に絞る (G2 のパスだけなら G1 の物は描かない)
- [追加] マスクを作れないビュー (描く物 0 / 初期化失敗 / 一時 RT 失敗) の group != 0 パスは、効果を描かず入力を書き先へ写すだけ (ping-pong は維持)。「全体に効く」へは倒さない
- [追加] 両面マテリアル (サーフェスの doubleSided) は Cull None で、それ以外は Cull Back でマスクに描く
- [追加] 規則 9 の照合表に `group_mask_skinned.hlsl` を足した (スキンシェーダーの MYE_MAX_BONES)
- 未実装: なし (半透明・頂点変位・Sprite2D・地形は仕様どおり対象外)

検証:
- ビルド Debug (MSBuild MyEngine.sln) → 成功、警告なし。Release は replay_verify が両構成をビルドして成功
- `Editor.exe --selftest` (MYE_SELFTEST_ONLY=groupmask,groupmaskrender) → 2 suite PASS (groupmaskrender 約 36〜55 秒)
- `--selftest-full` → 151 suite 中 148 PASS。FAIL = modalsynth / terminalconpty (台帳記載の既知・経路外) と fractureeditor (59.7 秒でフルラン中に FAIL、ログに FAIL 行なし。単独実行は PASS 29 秒 = 負荷による時間切れの疑い)
- `tools\check_rules.ps1` → 0 error (規則 14-c の CRLF は LF に直して解消)
- `MYE_REPLAY_JOBS=3 tools\replay_verify.bat` → 24 ジョブ全て PASS (Debug / Release 17 シーン)

許容幅の決め方と根拠:
- 比較は線形な視深度 (透視 `z = _43 / (d - _33)`、正射影 `z = (d - _43) / _33`。射影行列の 2 要素と `_44 != 0` だけで足りるので正射影の 2D カメラでも同じ式) で行う
- 許容幅 = 0.4% * 視深度 + 2 mm。役割は D24 の量子化と浮動小数点の誤差だけ
- TAA のジッタ (半画素) による縁・斜面の深度差は許容幅では吸収できない (A の壁は 1 画素で 1 m 動く) ので、シーン深度の 3x3 近傍の最大と比べる。実測: 許容幅だけ → 赤い画素 145 / 166 / 144 (揺れる)、3x3 最大 → 166 / 166 / 166 (一致)

EffectiveMask の費用 (フレーム内キャッシュの要否): 深さ 20 の鎖の末端 500 個で 18〜21 ms = 1 個 36〜41 us (Debug・WARP 環境)。深さ 3〜5 の実シーンなら 1/4〜1/6 で 1 個 10 us 未満。グループ付きのパスがあるビューだけ・AnyInWorld が真のときだけ走るので、キャッシュは入れない (必要になったら entity index キーで追加)

申し送り:
- TAA 有効時、他の物の縁 (遮蔽物の縁) はシーン深度 (ジッタ付き) 近傍で決まるので、遮蔽物の縁 1 画素ぶんの赤のしみ出しは残る (マスク自体の縁は揺れない)
- ProjectEffectRunner の BeforeTonemap / AfterTonemap どちらの合成も SelfTest 済み (BeforeTonemap は赤みの確認まで)

### round 2 (FIX_REQUEST: round 1 の must 2 件 + should 1 件)

実装:
- #1: `group_mask_resolve.hlsl` の比較相手を、CB の `gJitter` (C++ は `view.taaEnabled != 0 && jitterPixels != 0`) が 1 のビューだけ 3x3 近傍の最大、それ以外は同じ画素のシーン深度にした。ジッタ無し (Forward / TAA なし) では縁のしみ出しが 0
- #2: 順序を「見えている画素の判定 → 深度ごと膨張 → 広げた画素の判定」にした。resolve が 3 本目の出力 `zLimit` (R32G32_FLOAT: R = 専用深度の視深度、G = 見える上限 = 比べる相手の視深度 + 許容幅) を書く。`group_mask_dilate.hlsl` の横パスは (マスクの最大, マスクのある画素の専用深度の最小) を R32G32_FLOAT へ運び、縦パスが自画素の zLimit.G と比べて超えれば 0 にする。`RenderView::groupMaskSRV` は 3 要素 (低 / 高 / zLimit) へ、`GroupMaskPass::VisibleSRV(2)` = zLimit
- GroupMaskSelfTest: 受け入れ 7 (ジッタ無しで B の画素への漏れ 0、TAA ありの漏れは縁の 1 画素以内) と 8 (dilate 2 で背景に 2 px・B に 0) を追加。B だけを G1 にした描画 (RenderOccluderOnly) を「B の見えている画素の集合」として、A の赤との共通部分を数える
- #3: 全体実行を取り直した (下記)

検証:
- Debug ビルド成功。`groupmask,groupmaskrender` → PASS。ジッタ無し: B の画素 90、A の効果が B へ漏れた数 dilate 0 = 0 / dilate 2 = 0。dilate 2 で左端 29 → 27、上端 43 → 41 (背景へ 2 px)。TAA 3 フレームの赤い集合は 166 / 166 / 166 のまま一致
- TAA ありのしみ出し: 8 フレーム周期のジッタを揃えて B だけの描画と比べ、漏れた画素数 12 (うち B の縁から 2 px 以上内側 0)。つまり最大 1 画素
- `--selftest-full` → 151 suite 中 FAIL 2 (modalsynth / terminalconpty = 既知・経路外)。fractureeditor は 29.2 秒で PASS (groupmaskrender 27 秒を含む全体実行で再発せず → round 1 の FAIL は負荷による時間切れで、groupmaskrender の追加が原因ではない。基点 `2c1a0914` での切り分けは再発しないため不要と判断)
- `tools\check_rules.ps1` → 0 error。`MYE_REPLAY_JOBS=3 tools\replay_verify.bat` → 結果は SELF_EVAL に記載

## フィードバック履歴
- round 1: VERDICT REWORK。must 2 件: (1) 3x3 近傍の最大をジッタ無しのビューでも使っていて、Forward では要らないしみ出しが常に出る → ジッタがあるビューだけにする (受け入れ 7) (2) 膨張が「見えている画素から無条件に広がる」ので手前の物の上へ効く。sub の記述 (広げてから深度で残す) からの逆順が「仕様との差分」に出ていなかった → 深度ごと膨張して広げた画素も判定する (受け入れ 8。spec §4.1 を書き直し)。should: `--selftest-full` を取り直し、fractureeditor の FAIL が再発するなら単独実行と基点 (`2c1a0914`) で切り分ける。差分の [追加] 5 件 (UsedGroupMask で絞る / マスク不可は入力を写す / doubleSided の Cull / 規則 9 の照合表 / 近傍の最大) は受け入れ (最後のものは TAA 時に限定)
- round 2: VERDICT OK。must 2 件とも解消 (ジッタ無しの漏れ 0、TAA ありは最大 1 画素 = 12 画素 / 96px、dilate 2 で背景 2 px・B への漏れ 0)。fractureeditor は全体実行で再発せず (29.2 秒 PASS)、負荷による時間切れと扱う。ジッタ判定は `taaEnabled && jitterPixels != 0` のまま (TAA 以外のジッタ経路ができたら見直す、sub-09 で制限に記載)。件名 "M109e: ポストの物単位 (グループマスクと合成)"
