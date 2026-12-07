# sub-01: fxstack v2 と表面の上書き描画 (全体・タグ)

- 依存: なし
- 状態: OK (commit 8be62544)
- 往復: 0

## やること
spec §4.1「表面の上書きの解決」と §4.2「fxstack v2」のうち、グループ以外の全部。このサブの荷重のかかる確認は 2 つ:
(a) 派生マテリアルを差し込むだけで M79 の Forward / Deferred (フォワード段) / CSM 影 / 速度が無改造で通るか
(b) fxstack をアイテム収集より前に 1 回だけ解決するよう `RenderSystem` を組み替えられるか (sub-04 の LookOverride がこの上に乗る)

1. `FxStackAsset` を v2 に拡張する
   - `FxStackKind::Surface` と、表面エントリの欄 (`scope` / `tag` / `group` / `inheritBase` / `includeCustomSurface` / `forceTransparent` / `boundsPadding` / `doubleSided`)
   - ポストの `group` / `maskDilatePx` (このサブでは読み書きだけ。描画は sub-03)
   - 欠損既定値・範囲外の WARN と無効扱い・未知の kind の保持・`id` の一意化 (spec §4.2)
   - 書き出しは常に `version: 2`
2. `RenderSystem` で、ビューのカメラが決まった直後 (アイテム収集の前) に fxstack を解決し、`FrameContext` に「このビューの fxstack 文書 (const 参照)」を持たせる。`ResolvePost` はそれを使う (読み込みを 2 回しない)。Scene ビュー (cameraOverride)・カメラ無しは「文書なし」。viewKey 0 は従来どおりポスト用には文書を読む (既存のポスト挙動を変えない。round 1 で仕様を訂正) が、表面の上書きは掛けない (cameraOverride なし・viewKey 1..3 だけ)
3. 表面の上書きの解決関数 (ヘッドレスで試験できる純関数):
   入力 = 表面エントリ列・アイテムの (実効タグマスク, 実効グループマスク (このサブでは常に 0), スキンか, 元マテリアルが自作サーフェスか) と「スキンのサーフェスを描けるか」(このサブでは false。sub-10 が true にする) → 出力 = 勝ったエントリの番号 or なし。全体 / タグ・後勝ち・除外 (spec §4.1)。スキンの除外は**一時的**なので、外すのが 1 か所 (フラグ) で済む形にする
4. 派生マテリアル: (fxstack の識別, エントリ id, 元マテリアル ID) の決定的キーで `MaterialLibrary::RegisterAnonymous` に登録し、サーフェスの横テーブルに「上書きのシェーダ + Properties (上書きの値 + 引き継ぎ)」を入れる API を `MaterialLibrary` に足す。引き継ぎ: `inheritBase` のとき、上書きのスキーマに `_BaseColor` / `_MainTex` / `_NormalMap` があれば元の `baseColor` / `texture` / `normalMap` を入れる (色空間は Properties の Color と同じ規則に揃える)。`transparent` = 元 or `forceTransparent`。`boundsPadding` / `doubleSided` は上書きの値
   - 上書きの値・元マテリアル・シェーダの世代が変われば作り直す。上書きが fxstack から消えたら捨てる (寿命の規則を実装メモに書く)
5. `CollectDrawables` の MeshRenderer 収集 (`RenderSystem.cpp:1445-` の直列ステージ、`CullCand` を作る所) で `mr->material` を派生マテリアルへ差し替える。`GetSurfaceBoundsPadding` も派生側で引く
6. 上書きのシェーダが失敗したら M79 どおりマゼンタ + Console ERROR 1 回
7. SelfTest

## やらないこと (このサブでは)
- グループ (sub-02)、マスク (sub-03)、試しの描画入力 / メモリ上の文書 (sub-04)、窓 (sub-05)
- スキンへの上書き (sub-10。このサブでは除外して件数だけ数える)、Sprite2D・地形・水面への上書き
- 標準シェーダー (sub-08)。試験には既存の `ToonFlat.surface` を使う

## 触る場所 (planner の見立て)
- `src/Engine/Renderer/PostFx/FxStackAsset.h/.cpp`、`FxStackSelfTest.cpp`
- `src/Engine/Engine/Rendering/RenderSystem.h/.cpp` (`Render` の段取り、`ResolveCamera` の後、`CollectDrawables`、`ResolvePost` の fxstack 読み込み 2817-2944 行の移設)
- `src/Engine/Renderer/Device/GpuResources.h/.cpp` (`MaterialLibrary` の横テーブル `surfaceSources_` へ派生を入れる口)
- 新規: 解決関数の置き場所 (Engine 層、例 `src/Engine/Engine/Rendering/SurfaceOverride.h/.cpp`) と SelfTest
- 既存の挙動を変えないこと: `ProjectFxStackPolicy.h` の注入規則、`CameraFxState` (スクリプトの上書き)、ホットリロードでの fxstack 再読込 (更新時刻)

## 受け入れ条件 (このサブ)
1. fxstack v2 の往復・v1 互換・欠損既定値・範囲外の無効扱い・未知 kind の保持・id の一意化 — `Editor.exe --selftest` (FxStackSelfTest)
2. 解決関数: 全体 / タグ (祖先込みの EffectiveMask)・後勝ち・スキン除外 (フラグ false のとき) / スキン対象 (フラグ true のとき)・自作サーフェス除外 (`includeCustomSurface` で含む)・該当なし — SelfTest (ヘッドレス)
3. WARP のオフスクリーン描画: forward_lit の立方体 + 平面のシーンに fxstack の全体上書き (`ToonFlat.surface`) を付けたカメラで描くと、Forward と Deferred の両方で上書きの色になり、`_BaseColor` が元マテリアルの値を引き継ぎ、CSM 影が落ちる。タグ範囲で片方だけ変わる — SelfTest
4. 表面エントリの無い fxstack / fxstack 無しのカメラ / Scene ビューでは派生マテリアルを 1 つも作らず、絵がビット一致 — SelfTest + 既存 golden
5. 上書きのシェーダ名が無い → マゼンタ + ERROR 1 回 — SelfTest
6. Runtime.exe で全体上書きのテストシーンを撮ってトゥーンに見える — `--screenshot` の画像 (実装メモに添付パス)

## 検証コマンド
- ビルド: `MyEngine.sln` の `Debug|x64` と `Release|x64`
- `bin\x64\Debug\Editor.exe --selftest` (関連スイートは `MYE_SELFTEST_ONLY=<名,...>` で先に回してよい)
- `bin\x64\Debug\Editor.exe --selftest-full`
- `tools\check_rules.ps1`
- `tools\replay_verify.bat` (既定シーンの一致。描画専用の変更だが RenderSystem の段取りを変えるため)
- Runtime のスクショ (テストシーンは一時物でよい。リポジトリへ残すなら `assets` のテスト用フォルダに置き、その理由を実装メモへ)

## 実装メモ (coder が追記)

SELF_EVAL: sub-01 (round 1)
実装:
  - src/Engine/Renderer/PostFx/FxStackAsset.h/.cpp — fxstack を v2 へ。`FxStackKind::Surface` / `Unknown`、表面行の欄 (`scope`/`tag`/`group`/`inheritBase`/`includeCustomSurface`/`forceTransparent`/`boundsPadding`/`doubleSided`)、post の `group`/`maskDilatePx` (読み書きのみ)、欠損既定値、範囲外 = WARN + `valid=false` (消さず書き戻す)、未知 kind は `rawJson` で丸ごと保持、`EnsureUniqueFxStackIds` で空・重複 id を `<shader短名>#n` に、書き出しは常に `version: 2`
  - src/Engine/Renderer/Device/GpuResources.h/.cpp — `SurfaceOverrideParams`、`SurfaceOverrideFingerprint`、`MaterialLibrary::AcquireDerivedSurface / SweepDerivedSurfaces / DerivedSurfaceCount`。`GetOrBuildSurfaceState` に引き継ぎ (`_BaseColor`/`_MainTex`/`_NormalMap`) と派生分の ERROR 重複抑止を追加
  - src/Engine/Renderer/Device/RenderTexture.h/.cpp — `ReadbackRgba8` (テスト用の CPU 読み戻し。後述の規則 16 回避のため)
  - src/Engine/Engine/Rendering/SurfaceOverride.h/.cpp (新規) — 純関数 `ResolveSurfaceOverride`、`DerivedSurfaceKey`、`MakeSurfaceOverrideParams`、統計 `SurfaceOverrideStats`、スキン除外の一時フラグ `kSkinSurfaceOverrideEnabled = false` (ここ 1 か所)
  - src/Engine/Engine/Rendering/RenderSystem.h/.cpp — `ResolveFxStack` を `ResolveCamera` の直後に新設 (fxstack 読み込みはここだけ)。`FrameContext` に `fxDoc`(const 参照)/`fxId`/`fxDocIdentity`/`surfaceOverrideView`。`ResolvePost` は読み込みをやめ `f.fxDoc` を使う。`CollectDrawables` の `CullCand` 構築で `mr->material` と `boundsPadding` を派生側へ差し替え、収集後に `SweepDerivedSurfaces`
  - src/Engine/Engine/Rendering/SurfaceOverrideSelfTest.h/.cpp (新規)、src/Engine/Renderer/PostFx/FxStackSelfTest.cpp、src/Editor/SelfTest/SelfTestSuites.cpp — SelfTest (`surfaceoverride` = fast、`surfaceoverriderender` = full、FxStack は v2 の 5 テスト追加)
技術解説: (ユーザー向け)
  - 技術: 派生マテリアル (derived material) 方式 — 「上書き」を描画パスの分岐にせず、元マテリアルごとに「シェーダだけ差し替えた匿名マテリアル」を 1 つ作って `mr->material` と入れ替える。M79 の Forward / Deferred(フォワード段) / CSM 影 / 速度は `MaterialLibrary` の横テーブル (`surfaceSources_`) をキーに動いているので、派生マテリアルを横テーブルへ入れるだけで一切無改造で通る (荷重確認 (a) は実測で成立)。採らなかった案: パス側に「上書きシェーダ」引数を足す方式 (Forward / Deferred / 影 / 速度の 4 経路すべてに手を入れることになる)。
  - 技術: 決定的キー — `DerivedSurfaceKey(owner, fxDocIdentity, entryIdHash, baseMaterialId)` は `HashCombine` を種 `HashStr("M109.derivedSurface")` から連鎖させた 64bit。ポインタ・`unordered_map` 走査順を一切使わず、バイトと文字列だけから作る (AGENTS 4.2)。`RegisterAnonymous` の ID にそのまま使うので、同じ入力なら毎回同じ ID。`owner` = viewKey (1..3) を混ぜるのは、`resources.materials` を共有する別ビュー / AssetPreview の `RenderSystem` が互いの派生を掃除しないため。
  - 技術: 色空間 — `Material.baseColor` は authored sRGB で、各パスは `SrgbToLinear` して `gBaseColor` にする。Properties の Color は生値のまま CB へ詰める。よって `_BaseColor` へ引き継ぐ値は `SrgbToLinear(baseColor)` を 1 回だけ (「二重変換しない」)。alpha は変換しない。実測: 元 (0.8,0.2,0.5,0.75) → CB (0.6038, 0.0331, 0.2140, 0.75) と一致 (SelfTest)。
  - 技術: 指紋による再構築判定 — `SurfaceOverrideFingerprint` は properties を名前順に並べ替えてからハッシュするので挿入順 (`unordered_map`) に依らない。元 `Material` は 64 バイトのパディング無し構造体なので `memcmp` で比較。指紋・元マテリアルが同じなら何もしない (`revision` を進めない = GPU の再パックなし)。シェーダのホットリロードは既存の `GetOrBuildSurfaceState` の `generation` 比較がそのまま効く。
  - コード: `RenderSystem::ResolveFxStack(world, target, cameraOverride, f)` — 入力 = ワールドとビュー、出力 = `FrameContext.fxDoc` (const 文書ポインタ、なければ null)。旧 `ResolvePost` 内の読み込みロジック (`EffectiveFxStack` / `NeedsFxStackReload`) をそのまま移し、文書を `fxDoc_[viewKey]` に持つ。文書が読み直されたときだけ `fxRunnerStale_` を立て、`ResolvePost` はそのときだけランナーへパスを流す (従来は毎フレーム判定していた処理の置き場所の移動で、結果は同じ)。呼ぶ順: `Render` → `ResolveCamera` → `ResolveFxStack` → `CollectDrawables` → … → `ResolvePost`。
    `f.surfaceOverrideView = cameraOverride == nullptr && viewKey 1..3` — 表面の上書きはこのビューだけ。
  - コード: `CollectDrawables` (直列ステージ 1。`CullCand` を作る所)
    ```
    item.customSurface = resources.materials.SurfaceShaderName(mr->material) != nullptr;
    item.tagMask = overrideNeedsTags ? Tags::EffectiveMask(world, e) : 0;   // 祖先込み
    const auto won = ResolveSurfaceOverride(f.fxDoc->passes, item, kSkinSurfaceOverrideEnabled);
    if (won.entry >= 0) {
        const uint64_t key = DerivedSurfaceKey(owner, f.fxDocIdentity, active.idHash, mr->material);
        const AssetID derived = resources.materials.AcquireDerivedSurface(owner, serial, key,
                                    active.fingerprint, mr->material, active.params);
        if (!derived.IsNull()) { cand.material = derived;
            cand.boundsPadding = resources.materials.GetSurfaceBoundsPadding(derived); }
    }
    ```
    `activeOverrides` (有効な surface 行ごとの params / 指紋) はフレームに 1 回だけ作る。surface 行が 0 件なら `overrideStats.activeEntries == 0` で分岐ごと飛ばし、既存経路は 1 命令も変わらない (ビット一致の根拠)。
  - コード: `ResolveSurfaceOverride(passes, item, skinAllowed)` — 純関数。surface かつ `enabled` かつ `valid` かつ範囲が合う行のうち**最後**が勝つ (後勝ち)。スキンは全行共通で除外 (フラグ false の間)、自作サーフェスは行ごと (`includeCustomSurface` が false の行は候補外) に除外。勝者がいれば除外フラグは落とす (「勝ったのに除外に数える」を防ぐ)。範囲は `All` / `Tag` (実効タグマスクの bit) / `Group` (groupMask の bit。このサブでは常に 0 を渡す)。
  - コード: 派生マテリアルの寿命 (規則) — `AcquireDerivedSurface(owner, renderSerial, ...)` が `DerivedSurfaceRecord.lastSerial = renderSerial` を更新する。`RenderSystem` は owner (viewKey) ごとの描画通番 `surfaceOverrideSerial_[owner]` を描画ごとに 1 進め、収集の直後に `SweepDerivedSurfaces(owner, serial)` で「その owner の、この通番で触られなかった派生」を Material 本体・横テーブル・指紋ごと捨てる。つまり (1) 上書きが fxstack から消えた / 付いている物が居なくなった / カメラが外れた → その描画で触られず次の Sweep で消える、(2) 値・元マテリアルが変わった → 指紋 / memcmp の不一致でその場で作り直し、(3) 別ビューの派生には触れない。`surfaceOverrideView` でないビュー (Scene ビュー等) は Acquire も Sweep もしないので、そのビューが他ビューの派生を消すこともない。`ReleaseGpu` / デバイス消失は既存の `surfaceStates_` の復旧経路に乗る (横テーブルは CPU 側に残る)。
  - コード: 失敗時の ERROR — 上書きのシェーダが無い/壊れていると `GetOrBuildSurfaceState` は M79 どおりマゼンタ (`surface_error`) で描かせ ERROR を出すが、派生は元マテリアルの数だけ増えるので ERROR も数だけ出てしまう。そこで派生マテリアルの場合だけ `derivedErrorLogged_[shader名] = メッセージ` で同じメッセージを 1 回に抑える (成功したら消す = 直して壊せばまた出る)。
  - 前提・落とし穴: 派生マテリアルはシミュレーションの外 (描画専用) だが、`RegisterAnonymous` の ID が `rtInstances_` 等の「マテリアル ID を鍵にするキャッシュ」にも見える (RT のインスタンス表は派生を別マテリアルとして扱う。実害は今のところ無いが sub-04 以降で RT を触るなら注意)。cbuffer の変数は HLSL コンパイラに最適化で落とされると反射から消える (SelfTest のプローブシェーダは畳み込めない条件で参照して回避)。`MaterialLibrary` を共有する RenderSystem が複数ある (Game / Scene / AssetPreview) ので Sweep は必ず owner 単位。`kSkinSurfaceOverrideEnabled` を true にするのは sub-10 (スキンのサーフェス描画が通ってから)。
仕様との差分:
  - [逸脱] 「viewKey 0 は文書なし」→ viewKey 0 でも従来どおり `ResolvePost` 向けには文書を読む (ポストの既存挙動を変えないため)。表面の上書きだけを `surfaceOverrideView` (cameraOverride 無し・viewKey 1..3) で絞った。spec の意図 (viewKey 0 / Scene ビューに上書きを出さない) は満たす。
  - [追加] `RenderTexture::ReadbackRgba8` (Renderer 層・検証用)。WARP 描画テストを `src/Engine/Engine/` に置くため、生の D3D 型を使うと規則 16 (許可リスト) に触れる。許可リストへの追加 (設計判断) を避けて Renderer 側へ小さな API を足した。
  - [追加] `GetOrBuildSurfaceState` の ERROR 重複抑止 (派生マテリアル限定、`derivedErrorLogged_`)。受け入れ条件 5「ERROR 1 回」を物の数に依らず満たすため。
  - [追加] `FxStackEntry` に `valid` / `scopeText` / `rawJson` 欄。無効行・未知 kind を消さず書き戻すため (spec §4.2 の「消さない」の実装手段)。
  - [追加] 未知の `version` (1・2 以外) は WARN のみで読み続ける。
  - [追加] 負の `boundsPadding` は無効行扱い (`.mat.json` 経路は 0 へ丸めるが、fxstack は「範囲外 = WARN + 無効」の規則に合わせた)。
  - [追加] 空 id の post / compute 行にも自動 id が付くようになった。`CameraFxState` はこの id を鍵にするので、旧ファイルの行にも (何も上書きされない) エントリが作られる。Inspector が旧ファイルを保存し直すと `version: 2` + id 付きで書かれる。
  - [追加] 重複 id は「ロード失敗」から「`#n` を振って継続」へ変えた (spec の「一意化」)。
  - [追加] 色空間の解釈: `_BaseColor` = `SrgbToLinear(baseColor)` (sub の「Properties の Color と同じ規則に揃える」の解釈。上の技術解説)。
  - [未実装] Inspector の kind ラベル: Surface / Unknown 行は Post のラベルで出る (見た目のみ。sub-05 で扱う前提)。
検証:
  - ビルド Debug|x64 (Editor / Runtime とも) → 成功、warning C なし。Release|x64 は `tools\replay_verify.bat` の中で Release ビルドが通り、whatifrelease / ttrelease が PASS (単独の Release 手動ビルドは未実行)
  - `MYE_SELFTEST_ONLY=fxstack,surfaceoverride,surfaceoverriderender` + `--selftest` → 全 PASS (fxstack 160 ms、surfaceoverride 1 ms、surfaceoverriderender 約 40 s)。WARP 実測値: S0 立方体 (133,10,10) / 床 (50,50,50) → S2 全体上書き 立方体 (103,6,6)・床 (36,36,36)・影の中の床 (0,0,0)・自作サーフェス (51,204,76) 無改変 → S3 includeCustomSurface で (170,170,170) → S4 タグ範囲で赤い箱だけ (103,6,6)・床は S0 と同値 → S5 後勝ち (0,170,0) → S6 マゼンタ (255,0,255) + ERROR 1 回。Forward / Deferred の両方で同じ。S1 (post のみの fxstack)・S7 (Scene ビュー)・fxstack を外した後はビット一致で派生 0 件
  - `bin\x64\Debug\Editor.exe --selftest-full` → 148 suites 中 146 PASS、2 FAIL: `modalsynth` ("transient burst increases initial impact energy" = 音の合成)、`terminalconpty` (ConPTY のシェル起動)。どちらも今回触った描画・fxstack と無関係に見えるが、**基点コミットでの再現は未確認** (stash 禁止のため)
  - `tools\check_rules.ps1` → 1 error: `[rule 14-c] plans/m109-look-window/harness.md` の改行 (作業ツリーが CRLF、台帳は司会の管理でこのサブは触っていない)。規則 7 の WARN 群は既存 (GpuResources.cpp の新規ループは名前順ソート / 条件付き erase で順序非依存)。規則 16 (D3D 型) は通る
  - `tools\replay_verify.bat` (MYE_REPLAY_JOBS=3) → 24 ジョブ中 23 PASS (全 15 シーン連鎖 flow/demo/…/2d、jobsab、compute A/B、time travel ×2、what-if ×2)。FAIL は `rules` ジョブ = 上の harness.md の改行のみ (ハッシュ不一致の印は無し)
  - Runtime スクショ (受け入れ 6): 一時シーン (`flow_game` の写し + カメラの `CameraPostFx.fxStack` → 全体 `ToonFlat.surface`) を `Runtime.exe --scene ... --screenshot` で撮影。上書き有 `C:\Users\akita\AppData\Local\Temp\claude\s\298194957529\scratchpad\m109tmp.png` (床・壁・ボールが平塗り + 元の色を引き継ぎ、影は ToonFlat 既定色)、比較 (上書き無) `...\scratchpad\m109base.png`。目視でトゥーンに見える。一時アセットは `assets\_m109_tmp` に置いて撮影後に削除済み (リポジトリには残していない)。注: この撮影では `Runtime.exe` が画像保存後に終了せず手動で停止した (終了しない原因は未調査、今回の変更との関係は未確認)
  - 既存 golden / Release のスクショ比較 → 未実行 (絵のビット一致は SelfTest の S0/S1/S7 と replay_verify の PASS で代用)
自己採点 (1-5):
  仕様適合: 4 — 受け入れ 1〜6 を実行して確認。逸脱は viewKey 0 の扱いの 1 点 (上記) と、既存 golden の比較を未実行
  正しさ: 4 — 実描画 (WARP / Forward / Deferred / CSM 影) と replay_verify 23 ジョブで確認。modalsynth / terminalconpty の FAIL が基点でも出るかは未確認
  コード品質: 4 — 純関数と描画側の分離、スキン除外 1 か所、寿命規則を明文化。`CollectDrawables` が長くなった
  テスト: 4 — ヘッドレス (解決・鍵・寿命・指紋) + WARP 2 パス + FxStack v2 の 5 テスト。デバイス消失とホットリロードの再構築は専用試験なし
不安・質問:
  - `modalsynth` / `terminalconpty` の FAIL が基点でも出るか (司会側で基点ビルドの確認をお願いしたい。当方は stash 不可)
  - `plans/m109-look-window/harness.md` の CRLF が check_rules 規則 14-c の ERROR になっている (replay_verify の rules ジョブもこれで赤)。司会が `git rm --cached` / `git checkout` で LF へ直すか確認を
  - 「viewKey 0 に文書を持たせない」を厳密に守ると既存のポストの挙動が変わる。今回は挙動維持を優先したが、spec の字義どおりにするなら sub-04 で再整理が要る
  - RT のインスタンス表が派生マテリアル ID を見る件 (落とし穴の最後) は sub-04 以降で RT 経路に触れるなら確認が要る
触ったファイル:
  - src/Engine/Renderer/PostFx/FxStackAsset.h
  - src/Engine/Renderer/PostFx/FxStackAsset.cpp
  - src/Engine/Renderer/PostFx/FxStackSelfTest.cpp
  - src/Engine/Renderer/Device/GpuResources.h
  - src/Engine/Renderer/Device/GpuResources.cpp
  - src/Engine/Renderer/Device/RenderTexture.h
  - src/Engine/Renderer/Device/RenderTexture.cpp
  - src/Engine/Engine/Rendering/RenderSystem.h
  - src/Engine/Engine/Rendering/RenderSystem.cpp
  - src/Engine/Engine/Rendering/SurfaceOverride.h (新規)
  - src/Engine/Engine/Rendering/SurfaceOverride.cpp (新規)
  - src/Engine/Engine/Rendering/SurfaceOverrideSelfTest.h (新規)
  - src/Engine/Engine/Rendering/SurfaceOverrideSelfTest.cpp (新規)
  - src/Editor/SelfTest/SelfTestSuites.cpp
  - plans/m109-look-window/sub-01.md (実装メモ節のみ)
  (生成物 build/Engine.vcxproj と .filters は gen_project_files.ps1 の出力で、一覧から除外)
申し送り:
  - sub-02 以降: `SurfaceOverrideItem.groupMask` は常に 0 を渡している。グループ対応は `CollectDrawables` の `item` 構築 1 行と `activeOverrides` のマスク作成で済む (解決関数は Group をすでに処理する)
  - sub-04: fxstack 文書は `FrameContext.fxDoc` (const 参照) 経由。LookOverride のメモリ上文書はここを差し替える形で乗る。`fxDocIdentity` が派生マテリアルの鍵の一部なので、メモリ上文書にも識別値を持たせること
  - sub-10: `kSkinSurfaceOverrideEnabled` (SurfaceOverride.h) を true にする 1 か所。スキン分の件数は `SurfaceOverrideStats::skinExcluded` に出ている
  - WARP 描画テストは `RenderTexture::ReadbackRgba8` を使えば `src/Engine/Engine` 側に D3D 型を出さずに書ける
  - fxstack の読み込み・WARN は `ResolveFxStack` 側に移った (`ResolvePost` は WARN を出さない)

## フィードバック履歴
- round 1: VERDICT OK (planner 2026-12-07)。should 2 件・nit 2 件は申し送り (sub-05 / sub-09)。仕様訂正: viewKey 0 の扱い (上の「やること 2」)、fxstack の未知 version は WARN で継続・負の boundsPadding は無効行 (spec §4.2 / §8)。`modalsynth` (音の合成の transient burst 1 件) と `terminalconpty` (ConPTY の入出力 3 件) の FAIL は、司会の単独実行で落ちた assert がこのサブの経路 (FxStack / GpuResources / RenderTexture / RenderSystem / SurfaceOverride) と交わらないことを確認したので、このサブの合否には数えない。基点での再現は未確認のまま (sub-09 の全体検証で残っていれば、基点ビルドで切り分ける)
