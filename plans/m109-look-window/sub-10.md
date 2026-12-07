# sub-10: スキンメッシュのサーフェス (生成エントリのスキン版)

- 依存: sub-01
- 状態: 未着手
- 往復: 0

## やること
spec §2「スキンメッシュに表面の上書きをかけるか」と §4.1「スキンメッシュのサーフェス」。ユーザー回答 #4 (M109 に含める) で追加したサブ。**M79 の「スキン + サーフェス未対応」を解く**ので、ルックの上書きだけでなく、スキンメッシュに `*.surface` のマテリアルを個別に付けても描けるようになる。

最初に確かめる (荷重のかかる確認):
- HLSL のエントリ関数が、作者の構造体 `VSIn` と別引数 `uint4 : BLENDINDICES` / `float4 : BLENDWEIGHT` を同時に受けてコンパイルできるか
- 入力レイアウトを「semantic → `MeshVertex` の固定オフセット」(M79 の作り方) で `BLENDINDICES` / `BLENDWEIGHT` まで組めるか (`shadow_depth_skinned.hlsl` の注記: APPEND_ALIGNED だと間を抜いたときにボーンが化ける → 固定オフセットなら起きない)
これが成り立たなければ実装に入る前に `不安・質問` で planner に返すこと。

1. `MyEngineSurfaceEntries.hlsli` (と `MyEngineSurface.hlsli`) にスキン版の生成エントリを足す: 色 VS / 速度 VS / 影 VS。PS は既存のものをそのまま使う (static は PS では今フレームの値を代入する M79 の規則どおり)
   - `skin = Σ_{i<4} weight_i · gMyeBones[idx_i]` (重みの合計 ≤ 1e-4 なら単位行列)。行ベクトル規約は `forward_skinned.hlsl` / `shadow_depth_skinned.hlsl` と同じ
   - 色: `gWorld = mul(skin, gMyeWorld)` を代入して作者の `VSMain`
   - 速度: 今 = `mul(skin, gMyeWorld)`、前 = `mul(skin, gMyePrevWorld)` (パレットは今のもの = 既存スキンの v1 制限と同じ)
   - 影 (CSM): `gWorld = mul(skin, gMyeWorld)`、`gViewProj` = カスケードのライト VP
   - ボーンパレットは予約 CB (名前でバインド、作者は register を書かない)。配列長 `MYE_MAX_BONES` を `kMaxBones` と一致させ、`tools\check_rules.ps1` 規則 9 の照合表 (119-124 行付近) に足す
   - 作者の `VSIn` に `BLENDINDICES` / `BLENDWEIGHT` があればコンパイルエラーの文頭に「サーフェス規約: BLENDINDICES / BLENDWEIGHT はエンジン予約」を足す
2. `ShaderManager` / `SurfaceProgram`: スキン版エントリ一式を**遅延コンパイル** (そのシェーダーを最初にスキンメッシュで使うとき)。バイトコードキャッシュ・ホットリロード・デバイス復旧 (`RecreateAll`) の対象に含める。失敗は静的メッシュ側のエントリに影響しない
3. 描画経路:
   - Forward: `ForwardPath.cpp:656-658` の「スキン + サーフェスは WARN して従来のスキン経路」を、スキン版エントリで描く経路に置き換える。ボーンパレットの CB を張り、描画後に非サーフェス描画が前提とする固定スロットを戻す (M79 review-1 #1 #2 の規則)
   - Deferred: サーフェスのフォワード段 (光パス後) でスキン版の速度エントリ
   - CSM 影 (`ShadowPass`): スキン版の影エントリ。シャドウアトラスは従来の `shadow_depth_skinned` のまま
   - スキン版のコンパイル失敗 / 未コンパイル: そのアイテムはマゼンタ (`surface_error` のスキン対応。無ければ従来のスキンシェーダでマゼンタ色) + ERROR 1 回
4. sub-01 の解決関数の「スキンのサーフェスを描けるか」フラグを true にし、ルックの上書きをスキンにも掛ける (窓の対象数にスキンが含まれる)
5. 既存の M79 SelfTest / docs のうち「スキン + サーフェスは未対応」を前提にしたものを新しい挙動に直す (docs の更新本体は sub-09 でもよいが、SelfTest はこのサブで)
6. SelfTest

## やらないこと (このサブでは)
- 前フレームのボーンパレットでの速度 (既存スキンと同じ v1 制限のまま)
- シャドウアトラスでの変位、スキン版のアルファクリップ影
- インスタンシング + スキン
- ルック窓の変更 (対象数の表示は sub-05 の規則で自動的に変わる)

## 触る場所 (planner の見立て)
- `assets/shaders/MyEngineSurfaceEntries.hlsli`、`assets/shaders/MyEngineSurface.hlsli`、(必要なら) `assets/shaders/surface_error.hlsl`
- `src/Engine/Renderer/Shader/ShaderManager.h/.cpp`、`SurfaceProgram.h`、`SurfaceDrawBind.h`、`SurfaceShaderTypes.h`
- `src/Engine/Renderer/Pipeline/ForwardPath.cpp` (656 行付近の WARN、スキン描画)、`DeferredPath.cpp` (サーフェスのフォワード段)、`src/Engine/Renderer/Passes/ShadowPass.cpp`
- sub-01 の解決関数
- `tools/check_rules.ps1` 規則 9
- 既存: `SurfaceShaderSelfTest` / `SurfaceMaterialSelfTest` / `SurfaceDeferredSelfTest`
- 参考: `forward_skinned.hlsl` / `deferred_gbuffer_skinned.hlsl` / `shadow_depth_skinned.hlsl` (式と CB の作法)

## 受け入れ条件 (このサブ)
1. 既存の見本シェーダー (`ToonFlat.surface`、`WaterGerstner.surface`) とテンプレート (作成メニューのサーフェスシェーダ) で、スキン版の色・速度・影エントリが**作者のファイルを変えずに**コンパイルできる — SelfTest
2. WARP: 2 本の骨のスキンメッシュで 2 本目を 90° 曲げ、`ToonFlat.surface` のマテリアルを**個別に**付けて描くと、曲げた先の画素がトゥーンの色になる (バインドポーズの位置ではない)。Forward と Deferred の両方 — SelfTest
3. 同じ条件で CSM 影がスキン後の形で落ちる (影マップの画素が曲げた形) — SelfTest
4. Deferred + TAA: スキン + サーフェスのアイテムで速度 RT に値が書かれる (物の移動で 0 でない) — SelfTest
5. 「surface material on skinned mesh is not supported yet」の WARN が出なくなる。作者の `VSIn` に `BLENDINDICES` を書くとエラー文頭に規約の一行 — SelfTest
6. ルックの全体上書きがスキンメッシュにも効き、解決関数の対象にスキンが入る — SelfTest
7. スキン + サーフェスのアイテムが無いシーンではスキン版エントリを作らず、絵がビット一致。スキン + forward_lit のキャラクターの絵も変わらない — SelfTest + 既存 golden
8. `MYE_MAX_BONES` の一致 — `tools\check_rules.ps1` 規則 9

## 検証コマンド
- ビルド (Debug / Release)
- `bin\x64\Debug\Editor.exe --selftest` (`MYE_SELFTEST_ONLY` で Surface 系を先に) → `--selftest-full`
- `tools\check_rules.ps1`
- `tools\replay_verify.bat`

## 実装メモ (coder が追記)

## フィードバック履歴
