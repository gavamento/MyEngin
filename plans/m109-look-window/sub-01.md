# sub-01: fxstack v2 と表面の上書き描画 (全体・タグ)

- 依存: なし
- 状態: 未着手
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
2. `RenderSystem` で、ビューのカメラが決まった直後 (アイテム収集の前) に fxstack を解決し、`FrameContext` に「このビューの fxstack 文書 (const 参照)」を持たせる。`ResolvePost` はそれを使う (読み込みを 2 回しない)。Scene ビュー (cameraOverride)・viewKey 0・カメラ無しは「文書なし」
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

## フィードバック履歴
