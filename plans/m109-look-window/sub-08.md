# sub-08: 標準表面シェーダー 9 本

- 依存: sub-05
- 状態: 未着手
- 往復: 0

## やること
spec §4.3「標準シェーダー集 (表面)」。

1. 標準表面 9 本をエンジンの `assets\shaders\` 直下に置く (spec の表の短名と主な Properties)。M79 の作者規約 (`VSOut VSMain(VSIn)` / `float4 PSMain(VSOut)` / `gViewProj` `gWorld` `gTime` を位置に使う) に従う
   - 引き継ぎ対象は `_BaseColor` (Color) と `_MainTex` (2D) の名前を使う (Hologram は持たない)
   - StdToon は既存 `ToonFlat.surface` の拡張だが**別ファイル** (ToonFlat は触らない)
   - StdWobble は頂点変位 (影・速度にも反映される = M79 の生成エントリ)。ライブラリ既定の `boundsPadding` を振幅に見合う値にし、窓は振幅を変えたら余白の提案を出す
   - StdDissolve は clip。欠けた部分も CSM 影は落ちる (M79 のアルファクリップ影 後回し) ことを先頭コメントに書く
   - StdMatcap は `_UseMatcapTex = 0` のとき手続きの matcap (テクスチャ無しで立体に見える)
   - StdHologram はライブラリ既定で `forceTransparent: true`
   - 先頭コメントに用途・注意 (Deferred では SSAO / SSR が掛からない等)
2. `LookLibrary` に 9 本を登録 (表示名・説明 StrId 日英、カテゴリ、既定の forceTransparent / boundsPadding)
3. 表面のサムネイル (sub-05 で用意した球の経路) が 9 本で出ることを確認
4. SelfTest

## やらないこと (このサブでは)
- スキン対応・GBuffer に書く規約
- 既存見本の変更

## 触る場所 (planner の見立て)
- 新規 `assets/shaders/Std*.surface.hlsl` (+ `.meta`)
- `LookLibrary` (sub-05)
- `src/Engine/Core/Localization/LocalizationTable.inl`
- SelfTest は既存の `SurfaceShaderSelfTest` / `SurfaceMaterialSelfTest` の作法に倣う

## 受け入れ条件 (このサブ)
1. 9 本すべて、色・速度・影の全生成エントリのコンパイルが通る — SelfTest
2. Properties がパースでき、Hologram 以外は `_BaseColor` と `_MainTex` を持つ — SelfTest
3. 各シェーダーで球を描いてマゼンタでなく、入力 (既定値) と期待の性質が合う: Toon の陰影が段 (_Steps) / UvScroll と Pulse が gTime で変わる / Wobble の影が変位込み (影マップが変わる) / Hologram が半透明 (背景が透ける) / Triplanar が UV なしでも模様が出る / Dissolve の _Amount 1 で全部欠ける — SelfTest (WARP)
4. 全体上書きで 9 本それぞれを使ったとき、forward_lit のシーンで引き継ぎ (`_BaseColor` が元の色) が効く — SelfTest
5. ライブラリのカードと行に球のサムネイルが出る — スクショ (一時プローブ)
5b. (ユーザーの追加依頼) 標準表面 9 本それぞれを全体上書きで適用した見た目を、sub-05 実装メモの「撮影手順」で撮る (同じ見本シーン・同じカメラ。スキンのキャラクターを 1 体入れる。gTime で変わるものは固定のフレームで)。画像パスの一覧を実装メモへ (Drive へ入れるのは司会) — スクショ
6. 新規 UI 文字列が日英そろう — `tools\check_rules.ps1`
7. 既存の絵・replay が変わらない — `--selftest-full` + `tools\replay_verify.bat`

## 検証コマンド
- ビルド (Debug / Release)
- `bin\x64\Debug\Editor.exe --selftest` → `--selftest-full`
- `tools\check_rules.ps1`
- `tools\replay_verify.bat`

## 実装メモ (coder が追記)

## フィードバック履歴
