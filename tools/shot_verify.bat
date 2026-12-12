@echo off
rem shot_verify.bat — 決定的スクリーンショットの回帰テスト (M52c、engine_spec.md 11.3 系)
rem   tests\golden\*.png と撮り直した tests\actual\*.png をピクセル比較する。
rem   差があれば diff ヒートマップを tests\actual\<name>.diff.png に残して exit 1。
rem
rem   使い方:  tools\shot_verify.bat            … 照合する (CI と同じ)
rem            tools\shot_verify.bat --update   … golden を撮り直す (差分を目視してからコミット)
rem
rem ★撮影は必ず --warp (ソフトウェアラスタライザ) で行う。実 GPU と WARP は同じシーンでも
rem   maxDiff=2 で 7 割の画素が違う (M52c 実測。FXAA/トーンマップの丸め) ので、
rem   golden とランナーのラスタライザを揃えないと回帰テストにならない。
rem   逆に Debug と Release は WARP 同士でビット一致する (実測) ので撮影は Release だけ。
rem
rem ★--font-embedded も必須。フォントアトラスは assets\fonts → システム日本語 TTF の順で
rem   探すので、golden を撮った機械と CI ランナーで別のフォントになりうる
rem   (英語版 Windows Server には日本語 TTF が無い)。内蔵 8x8 に固定して機種差を消す。
rem
rem ★--no-fxaa も撮影条件の一部 (M52c 追補)。WARP 同士でも **OS ビルドが違うと** 出力は
rem   ビット一致しない: 開発機 Win11 (d3d10warp/d3dcompiler 10.0.26100) と CI の
rem   windows-2022 (同 10.0.20348) で下記の実測が出た (AVX-512 はどちらの CPU にも無し)。
rem
rem       構成            maxDiff  tol=2 超え画素
rem       素の描画のみ          1       0        (--no-postfx)
rem       + トーンマップ        3    1601        (--no-fxaa、deferred。差は全部ちょうど 3)
rem       + ブルーム            3       -        (--no-bloom の有無で数字が動かない = 無関係)
rem       + FXAA               35    1443        (既定。forward でも 17)
rem
rem   ラスタライズとライティングの素の出力は 2 台で **最大 1 レベル** しか違わない。
rem   その 1 レベルを FXAA が一桁に増幅する — 近傍輝度のしきい値で分岐する演算なので、
rem   ULP 差が分岐を反転させるとブレンド係数ごと変わるため (差はエッジと路面ラインに乗る)。
rem   つまり「tol を 35 まで緩める」のは FXAA 1 パスのために画面全体の検出力を捨てる取引で、
rem   撮影から FXAA を外せば tol=3 の厳格運用がランナー上でも成立する。
rem   代わりに FXAA 自体の被覆は **ローカル限定の 10 枚目** (demo_forward_fxaa、tol=0 の
rem   ビット一致検査) で確保する。CI は MYE_SHOT_SKIP_FXAA=1 でこの 1 枚を飛ばす。
rem
rem ★TAA (M55d) も同じ扱い。近傍 min/max のクランプは FXAA と同型の「しきい値で分岐する」
rem   演算で、しかも履歴でフレーム間に蓄積する。増幅率は測っていない — 測る前に CI へ
rem   載せると「理由不明で赤い」1 枚が増えるだけなので、demo_render_taa もローカル限定の
rem   tol=0 検査 (MYE_SHOT_SKIP_TAA=1 で飛ばす) にしてある。
rem
rem ★ビルドはしない。replay_verify.bat の後に回す前提 (CI もその順序)。
setlocal enabledelayedexpansion
cd /d "%~dp0.."

set UPDATE=0
if /i "%~1"=="--update" set UPDATE=1

set REL=bin\x64\Release
if not exist %REL%\Runtime.exe (
    echo [shot_verify] %REL%\Runtime.exe not found - build Release first ^(tools\replay_verify.bat^) & exit /b 1
)
if not exist %REL%\Editor.exe (
    echo [shot_verify] %REL%\Editor.exe not found - build Release first ^(tools\replay_verify.bat^) & exit /b 1
)

rem チャンネル差の許容。同一マシンなら 0 で一致する。3 は「開発機と windows-2022 ランナーで
rem 実測した最大差がちょうど 3 (deferred のトーンマップ)」という数字そのもので、余裕は 1 レベル
rem しかない。数字は毎回ログに出す — 隠さないことがこのテストの価値。
rem
rem ★tol は 3 種類ある。**どれも実測値から決めていて、赤くなったから緩めた数字は 1 つも無い**。
rem   赤くなっても tol は上げない (上げると本物の回帰も一緒に見逃す)。後退先は各 call の直前:
rem   tol=3  … 既定。ラスタ + ライティング + トーンマップの丸め (実測 maxDiff 1〜3)
rem   tol=12 … demo_terrain_deferred の 1 枚だけ。**異方性フィルタは実装依存**で
rem            WARP のビルド違いで一致しない (実測 maxDiff=8)。詳細は該当 call の直前
rem   tol=0  … ローカル限定の 10 枚 (fxaa / taa / ssr / froxel / fog / パーティクル 2 /
rem            RT 反射 / RT GI / RT 反射+ReSTIR)。どれも**離散的に分岐する**
rem            演算で、1 ULP の差が分岐を反転させると数十画素が丸ごと飛ぶ。この形は
rem            tol をいくつにしても守れない (上げると本物の回帰も一緒に見逃す) ので、
rem            ランナーでは撮らず、開発機でのビット一致だけを主張する
set TOL=3
if defined MYE_SHOT_TOL set TOL=%MYE_SHOT_TOL%

set GOLDEN=tests\golden
set ACTUAL=tests\actual
if not exist %GOLDEN% mkdir %GOLDEN%
if not exist %ACTUAL% mkdir %ACTUAL%

rem 撮影条件はこの 2 行に固定する (golden を撮った条件と照合の条件が食い違わないように)。
rem --screenshot 指定で EngineLoop が決定的撮影モードに入る = frame 番号 == tick 番号
set SHOTBASE=--warp --no-audio --font-embedded --width 960 --height 540 --frames 6 --shot-frame 3
set SHOT=%SHOTBASE% --no-fxaa
set TOLNOW=%TOL%

rem ---- コードから組み直すシーン (replay_verify と同じ流儀) ----
rem parts も flow も正解はコード側なので、シーンファイルは毎回組み直す生成物にしている
echo === build generated scenes (parts / flow) ===
set PARTS_SCENE=cache\parts_showcase.scene.json
if exist %PARTS_SCENE% del /q %PARTS_SCENE%
%REL%\Editor.exe --parts-demo --save-scene-on-start --frames 2 --no-audio --warp || exit /b 1
if not exist %PARTS_SCENE% (echo [shot_verify] parts showcase scene was not written & exit /b 1)

set FLOW_TITLE=assets\scenes\flow_title.scene.json
if exist %FLOW_TITLE% del /q %FLOW_TITLE%
%REL%\Editor.exe --flow-demo --frames 2 --no-audio --warp || exit /b 1
if not exist %FLOW_TITLE% (echo [shot_verify] flow title scene was not written & exit /b 1)

rem M54a: 描画ショーケース (--render-demo) は Runtime がコードから毎回組む。保存済みが
rem       cache\ に残っていると RuntimeMain の exists() 経路へ落ちて **golden が静かに変わる**
set RENDER_SCENE=cache\render_showcase.scene.json
if exist %RENDER_SCENE% del /q %RENDER_SCENE%

rem M58c: 地形ショーケース (--terrain-demo) も同じ理由でコードから毎回組む
set TERRAIN_SCENE=cache\terrain_showcase.scene.json
if exist %TERRAIN_SCENE% del /q %TERRAIN_SCENE%

rem M75c: UI ショーケース (--ui-demo) も同じ理由でコードから毎回組む
set UI_SCENE=cache\ui_showcase.scene.json
if exist %UI_SCENE% del /q %UI_SCENE%

rem M111g: 文字ショーケース (--ui-text-demo) も毎回コードから組む
set UITEXT_SCENE=cache\ui_text_showcase.scene.json
if exist %UITEXT_SCENE% del /q %UITEXT_SCENE%

set FAILED=0
set SHOTS=0

rem ---- 27 枚。うち 10 枚が tol=0 のローカル限定 (上の tol 一覧)。枚数と順番は下の call :shot が正本 ----
rem ★**--rt-demo (コーネル箱) は** WARP では重すぎるので golden にしない (ローカル任意)。
rem   ただし **--render-demo に --rt-refl / --rt-gi を足す 20〜22 枚目は別物** で、
rem   1 枚 11 s・同一バイナリで 2 回撮って maxDiff=0 (M67a 実測)。
call :shot demo_forward
call :shot demo_deferred --deferred
call :shot parts --scene %PARTS_SCENE%
call :shot flow_title --scene %FLOW_TITLE%
call :shot ui_probe --scene assets\scenes\ui_probe.scene.json

rem ---- 6/7 枚目 (M54a): 描画ロードマップ M54〜M58 の被写体が揃ったショーケース。
rem      1〜5 枚目は平行光 1 本だけで組まれていて点光源もスポットも無いため、局所ライトの影 /
rem      デカール / SSR / プローブ / フロクセル / 地形は **どれも既定でピクセル不変** =
rem      「壊れても誰も気づかない」。この 2 枚が描画系の回帰の土台
call :shot demo_render_forward --render-demo
call :shot demo_render_deferred --render-demo --deferred

rem ---- 8 枚目 (M58c): 地形。**--render-demo に地形を足さない**のがこの 1 枚の存在理由 —
rem      足すと既存 golden 2 枚 (demo_render_*) が動き、同じ Wave の M54/M55 ブランチと
rem      PNG (マージ不能なバイナリ) で衝突する。専用シーンなら新設 1 枚で済む
rem
rem ★この 1 枚だけ tol が違う (12)。**異方性フィルタリングは実装依存**で、開発機の WARP
rem   (10.0.26100) とランナーの WARP (10.0.20348) で結果が一致しない。地形は s0 の
rem   D3D11_FILTER_ANISOTROPIC (MaxAnisotropy=4) を借り、しかも 4 レイヤ x (albedo+normal)
rem   = 8 サンプル/画素を混ぜたうえで PerturbNormal の微分 TBN がその差をライティングへ増幅する。
rem   実測 (CI run 32622063559): **maxDiff=8 / tol=3 超え 252 画素 / 何かしら違う 62879 画素**。
rem   ★差分ヒートマップは **遠景 (斜め入射) ほど密で手前ほど薄い** = 異方比が大きいほど食い違う、
rem     という異方性フィルタの署名そのもの。既存の床つきシーン (demo_render_deferred) が
rem     maxDiff=3 で収まるのは、画面に占める斜め入射の地表の割合が小さいから。
rem   tol を上げる代わりに三線形へ落とすことも考えたが、それは**テストのために product の
rem   絵をぼかす**取引になる (--warp / --font-embedded が変えているのは撮影条件であって
rem   描画そのものではない)。実測 8 に 4 レベルの余裕を足した 12 を採る — 本物の地形回帰
rem   (LOD の隙間 / スプラット重みの狂い / レイヤ欠落) は 12 レベルで収まる変化ではない。
set TOLNOW=12
call :shot demo_terrain_deferred --terrain-demo --deferred
set TOLNOW=%TOL%

rem ---- 9 枚目 (M56d): SSR。--render-demo の反射床パッチ (rdemo_mirror、粗さ 0.10) に
rem      柱と灯りが映り込む。**この 1 枚が SSR の唯一の自動被覆**で、既定 off の SSR は
rem      これが無いと壊れても全 golden が緑のままになる。
rem      撮影条件は demo_render_deferred と --ssr だけ違う = 差分がまるごと SSR の寄与。
rem      ★**ローカル限定 (tol=0)**。SSR の交差判定はレイが当たったか外れたかで**離散的に分岐する**
rem        演算で、1 ULP の深度差が hit/miss を反転させると、その画素は反射色 ⇔ IBL フォールバックへ
rem        丸ごと飛ぶ。ランナーでは「狭く極端に」違う形 (maxDiff=95 / tol=3 超え 30 画素、
rem        CI run 32622063559) で出て、本物の SSR 回帰も同じ形なので tol では守れない。
rem        ローカルでは maxDiff=0 のビット一致なので検出力は落ちない。
if defined MYE_SHOT_SKIP_SSR goto :skip_ssr
set TOLNOW=0
call :shot demo_render_ssr --render-demo --deferred --ssr
set TOLNOW=%TOL%
:skip_ssr

rem ---- 10 枚目 (統合契約の予約 3 では 10 番): FXAA を通した 1 枚。機種差が乗るので照合はローカルだけ (tol=0 の
rem      ビット一致)。CI は MYE_SHOT_SKIP_FXAA=1 を立てて飛ばす。
rem      golden は --update で一緒に撮り直される (CI 側で撮ることは無い)
if defined MYE_SHOT_SKIP_FXAA goto :skip_fxaa
set SHOT=%SHOTBASE%
set TOLNOW=0
call :shot demo_forward_fxaa
set SHOT=%SHOTBASE% --no-fxaa
set TOLNOW=%TOL%
:skip_fxaa

rem ---- 11 枚目 (統合契約の予約 3 では 11 番、M55d): TAA を通した 1 枚。
rem      FXAA と同じ理由でローカル限定 (tol=0 のビット一致)。CI は MYE_SHOT_SKIP_TAA=1 で飛ばす。
rem      TAA は Deferred のみ (画面速度が GBuffer RT4 にしかない) なので --deferred が要る。
rem      撮影条件は --no-fxaa のまま = demo_render_deferred との差が **TAA だけ** になる
if defined MYE_SHOT_SKIP_TAA goto :skip_taa
set TOLNOW=0
call :shot demo_render_taa --render-demo --deferred --taa
set TOLNOW=%TOL%
:skip_taa

rem ---- 12 枚目 (統合契約の予約 3、M57d): フロクセル・ボリュメトリック。
rem      FXAA / TAA と同じ理由でローカル限定 (tol=0 のビット一致)。CI は MYE_SHOT_SKIP_FROXEL=1 で飛ばす。
rem      合成は Deferred 光パスの t15 なので --deferred が要る。撮影条件は --no-fxaa のまま =
rem      demo_render_deferred との差が **フロクセルだけ** になる
if defined MYE_SHOT_SKIP_FROXEL goto :skip_froxel
set TOLNOW=0
call :shot demo_render_froxel --render-demo --deferred --froxel
set TOLNOW=%TOL%
:skip_froxel

rem ---- 13 枚目 (M59l): 物理ショーケース。**frame 120 (2 秒) で撮る** (joints / fog /
rem      particle / acoustic も同じ)。既定の撮り方は frame 3 = ほぼ初期配置で、それは
rem      「描画が壊れていないか」を見る撮り方。
rem      物理は 3 tick では 1 ミリも動いていないので、同じ撮り方をすると M59 で足した数式
rem      (空力 / 浮力 / マグヌス / ジャイロ / 材料 / CCD) が 1 つも絵に出ない = 守るものが無い。
rem      120 tick 回すと 羽根のひらひら / 鉄球の着地 / 紙飛行機の滑空 / カーブボールの曲がり /
rem      浮きの喫水 / 箱の山 が全部同じフレームに乗る。
rem
rem ★これは**シミュレーションの機種独立性を絵で検査する 1 枚**でもある (14 枚目の joints と
rem   合わせて 2 枚)。frame 3 の撮影では、sim が機種で割れても絵はほとんど
rem   変わらない。120 tick ぶん
rem   積み上がった状態を照合するということは、ランナーの sim が開発機と 1 ビットでも
rem   違えば必ず赤くなるということ (scalar float + /fp:precise の契約が守られていれば一致する)。
rem   ★ランナーで赤くなったときの後退先は「--shot-frame 3 に落として描画だけの検査に戻す」か
rem     「tol=0 のローカル限定枠へ移す」。
rem   経路は既定の Forward (このシーンは平行光 1 本だけで deferred 固有の被写体が無い)
set PHYS_SCENE=cache\physics_showcase.scene.json
if exist %PHYS_SCENE% del /q %PHYS_SCENE%
set SHOT=--warp --no-audio --font-embedded --width 960 --height 540 --frames 123 --shot-frame 120 --no-fxaa
call :shot physics --physics-demo
set SHOT=%SHOTBASE% --no-fxaa

rem ---- 14 枚目 (M60k): 関節ショーケース。**physics と同じく frame 120 で撮る 2 枚目**。
rem      M60 が足したものは「複数の剛体を繋ぐ層」なので、frame 3 = ほぼ初期配置では
rem      拘束が 1 行も仕事をしていない絵にしかならない。120 tick 回すと
rem      二重振り子の軌道 / ロープの張り / ドアのリミット / モータのクランク /
rem      スライダのエレベータ / 固定の片持ち / 破断した桟橋 / 複合 L 字 / 凸包の山 /
rem      倒れたラグドール / 走る車 が全部同じフレームに乗る。
rem
rem ★physics.png と同じく**シミュレーションの機種独立性を絵で検査する 1 枚**。
rem   このシーンは substeps 16 なので 120 tick = 1920 サブステップぶん積み上がっており、
rem   1 ビットの差でも必ず絵に出る。赤くなったときの後退先も physics と同じ
rem   (frame 3 へ落とすか tol=0 のローカル限定枠へ移す)。
rem ★車の運転入力は C++ スクリプト (VehicleDemoDriver) が書くので、GameLogic.dll が
rem   焼けていないと車だけ止まった絵になる = golden が静かに変わる。
rem   replay_verify が先にビルドしている前提なのは physics と同じ
set JOINT_SCENE=cache\joint_showcase.scene.json
if exist %JOINT_SCENE% del /q %JOINT_SCENE%
set SHOT=--warp --no-audio --font-embedded --width 960 --height 540 --frames 123 --shot-frame 120 --no-fxaa
call :shot joints --joint-demo
set SHOT=%SHOTBASE% --no-fxaa

rem ---- 15 枚目 (M57追補): 霧のショーケース。**GPU パーティクル描画経路と VfxRenderer
rem      (Sprite / Trail / TextMesh) のピクセル被覆** (VfxRenderer はこの 1 枚だけ、GPU パーティクルは
rem      17 枚目の particle_gpu も)。無いと**壊れても全部緑のまま通る**。
rem
rem ★frame 120 で撮る (physics / joints と同じ理由)。frame 3 だとトレイルの点が 3 つしか
rem   無く粒子も数個で、守るものが絵に出ない。Rotator (GameLogic.dll) が 30 deg/s なので
rem   120 tick = 2 秒 = 60 度ぶんの弧が溜まる。**DLL が焼けていないとリボンが消える**
rem ★tol=0 のローカル限定。理由が 2 つ重なっている:
rem     (a) froxel の注入/積分は exp/pow を含む CS で、開発機とランナーの WARP の
rem         バージョンが違う (demo_render_froxel を tol=0 にした先例そのもの)
rem     (b) **GPU パーティクルの sim 自体が WARP 上の float 演算**なので、粒子位置が
rem         機種で動きうる (CPU バックエンドと違い sim が GPU に載っている)
rem   ★赤くなったときの後退先は「--particle-backend を外して CPU 粒子で撮る」か
rem     「--froxel を外す」で、どちらも被覆を 1 段落とすだけで済む
if defined MYE_SHOT_SKIP_FOG goto :skip_fog
set FOG_SCENE=cache\fog_showcase.scene.json
if exist %FOG_SCENE% del /q %FOG_SCENE%
set SHOT=--warp --no-audio --font-embedded --width 960 --height 540 --frames 123 --shot-frame 120 --no-fxaa
set TOLNOW=0
call :shot fog --fog-demo --froxel --particle-backend gpu
set TOLNOW=%TOL%
set SHOT=%SHOTBASE% --no-fxaa
:skip_fog

rem ---- 16/17 枚目 (M63a): パーティクル表現ショーケース。
rem      **CPU バックエンドと GPU バックエンドを同じ被写体で突き合わせる唯一の golden**。
rem      M63 の 5 機能 (回転 / 速度ストレッチ / フリップブック / ライティング / 深度衝突) は
rem      全部既定 off なので、この 2 枚が無いと回帰検出がゼロになる。
rem
rem ★2 枚撮るのが要点。C1〜C3 は「CPU が畳んでインスタンスへ送る」経路と「GPU が VS で
rem   作る」経路の 2 実装を持ち、共有しているのは particle_billboard.hlsli の式だけ。
rem   1 枚だけだと**片方の実装が壊れても緑のまま通る**。
rem ★2 枚は**意図的に食い違う** — 5 本目のエミッタ (depthCollision=1) は GPU 限定の
rem   見た目効果 (spec 7.5 の例外) なので、CPU 側では衝突しない。M63a 時点の実測で
rem   「深度衝突を切ると 2 枚は maxDiff=0 でビット一致」を確認済み = 食い違いは
rem   **この 1 エミッタだけ**に閉じている。差が P5 の外へ広がったら回転かフリップの
rem   ミラーが割れた証拠。
rem ★frame 120 で撮る (physics / joints / fog と同じ理由)。frame 3 では粒子が数個しか
rem   湧いておらず、回転もコマ送りも絵に出ない。
rem ★tol=0 のローカル限定。GPU 側は sim が WARP 上の float 演算なので粒子位置が機種で
rem   動きうる (fog 15 枚目と同じ理由 (b))。CPU 側も対で外す — 片方だけ CI に載せると
rem   「2 枚を突き合わせる」という存在理由が崩れる
if defined MYE_SHOT_SKIP_PARTICLE goto :skip_particle
rem ★他のショーケースと同じく、保存済み (エディタで Ctrl+S) が残っているとロード経路に落ちるので撮影前に消す
set PARTICLE_SCENE=cache\particle_showcase.scene.json
if exist %PARTICLE_SCENE% del /q %PARTICLE_SCENE%
set SHOT=--warp --no-audio --font-embedded --width 960 --height 540 --frames 123 --shot-frame 120 --no-fxaa
set TOLNOW=0
call :shot particle_cpu --particle-demo --particle-backend cpu
call :shot particle_gpu --particle-demo --particle-backend gpu
set TOLNOW=%TOL%
set SHOT=%SHOTBASE% --no-fxaa
:skip_particle

rem ---- 18/19 枚目 (M65e): 音響ショーケースの 2 経路。
rem      **音響 (M65) の唯一のピクセル被覆**。波面伝播 / 床材 / 残光 / 転送 / 合成を絵に固定する。
rem
rem ★★**真っ黒な画にしないことが 1 枚目の設計要件**。企画は「世界は真っ暗」だが、
rem   全画素が黒い golden は**機能が壊れて残光が 1 画素も出なくても一致して通る** =
rem   回帰検出がゼロになる。デモには弱い環境光 (Sun 0.35) + 設置光 1 個 (M65e) を
rem   置いてあり、合成を意図的に殺した A/B で **49,315 画素 / maxDiff=170 が動く**ことを
rem   実測済み (Forward / Deferred とも。差は 14 画素)。ここが 0 に近づいたら
rem   「暗くしすぎて golden が守るものを失った」合図。
rem ★frame 120 で撮る (physics / joints / fog / particle と同じ理由)。frame 3 では
rem   歩行者が 1 歩も踏み出しておらず、波も残光も箱の落下も絵に出ない。
rem   120 tick 回すと 足音 6 材質ぶんの波 / L 字を曲がった残光 / 金属板への着地 /
rem   設置光 が全部同じフレームに乗る。
rem ★**CI 判定に載せる** (tol=3。ローカル限定の枠には入れない)。載せられる根拠:
rem   波面は整数チャンファ距離 = 機種非依存、残光の符号化は sqrt (IEEE-754 で正しく
rem   丸められる)、合成は lerp と乗算だけで**しきい値分岐もテンポラル蓄積も無い** —
rem   FXAA / TAA / SSR / froxel をローカル限定にした「1 ULP が増幅する」機構がどこにも無い。
rem   ★ランナーで赤くなったら MYE_SHOT_SKIP_ACOUSTIC を立てる
rem     (ci.yml の env に 1 行足すだけ。囲いは下に用意してある)
rem ★2 経路撮るのは、残光の合成が **deferred_light.hlsl と forward_lit.hlsl の 2 実装**に
rem   あるため。共有しているのは acoustic_common.hlsli の式だけなので、1 枚だと
rem   片方が壊れても緑のまま通る (particle_cpu/gpu を 2 枚撮ったのと同じ理由)
if defined MYE_SHOT_SKIP_ACOUSTIC goto :skip_acoustic
rem ★保存済みが残っているとロード経路に落ちるので撮影前に消す (particle と同じ)
set ACOUSTIC_SCENE=cache\acoustic_showcase.scene.json
if exist %ACOUSTIC_SCENE% del /q %ACOUSTIC_SCENE%
set SHOT=--warp --no-audio --font-embedded --width 960 --height 540 --frames 123 --shot-frame 120 --no-fxaa
call :shot acoustic_forward --acoustic-demo
call :shot acoustic_deferred --acoustic-demo --deferred
set SHOT=%SHOTBASE% --no-fxaa
:skip_acoustic

rem ---- 20〜22 枚目 (M67a / M67g): RT 反射 / RT GI / RT 反射 + ReSTIR。
rem      **RT 反射 / GI の唯一のピクセル被覆** (RT 影 (M46g) は被覆ゼロ)。rtReflEnabled を
rem      立てる口は --rt-refl とメニューだけなので、この 3 枚が無いと **RT 反射も RT GI も
rem      壊れて全 golden が緑のまま通る**。
rem      M67 の ReSTIR は「off = 現行の絵とビット一致」を主張の土台にするので、
rem      その現行の絵をここで固定しておかないと主張そのものが空振りする。
rem
rem ★off の 2 枚 (反射 / GI) を分けて撮るのが要点。
rem   反射 (rt_refl.cs.hlsl) と GI (rt_gi.cs.hlsl) が共有しているのは
rem   rt_common.hlsli の放射輝度トレース 1 本だけ (RtTraceRadianceFirstHit が本体、
rem   RtTraceRadianceLod はそれを呼ぶ薄いラッパ) なので、1 枚だと共有ヘルパを触ったときに
rem   片方の経路が壊れても緑のまま通る (particle_cpu/gpu を 2 枚撮ったのと同じ理由)。
rem ★実測 (M67a、開発機 WARP 10.0.26100 / Release / SHOTBASE 条件):
rem   撮影 11 s/枚 (RT 無しの同条件は 7 s)、**同一バイナリで 2 回撮って maxDiff=0** の
rem   ビット一致、RT 無し (demo_render_deferred) との差は 反射 45114 画素 (maxDiff=221) /
rem   GI 221162 画素 (maxDiff=93) = どちらも守るものが絵に出ている。
rem ★tol=0 のローカル限定 (MYE_SHOT_SKIP_RT=1 で 3 枚とも飛ぶ)。**SSR と
rem   同じ形**で、BVH のトラバーサルは「レイが当たったか外れたか」で離散的に分岐する演算 —
rem   1 ULP の差が hit/miss を反転させると、その画素は反射色 ⇔ IBL フォールバックへ丸ごと飛ぶ。
rem   ランナーの WARP は版が違う (10.0.20348) のでこの形は tol をいくつにしても守れない。
if defined MYE_SHOT_SKIP_RT goto :skip_rt
set TOLNOW=0
call :shot demo_render_rtrefl --render-demo --deferred --rt-refl
call :shot demo_render_rtgi --render-demo --deferred --rt-gi
rem ---- 22 枚目 (M67g): ReSTIR on。**ReSTIR の絵を固定する唯一の 1 枚**で、20 枚目
rem      (demo_render_rtrefl = ReSTIR off) との対で「off はビット一致 / on は別の絵」を
rem      両方主張する。既定構成そのまま (= spatial off = temporal のみ) で撮る —
rem      --rt-restir 以外のフラグは足さない。
rem
rem ★**この 1 枚だけ frame 40** (--frames 41 --shot-frame 40)。他の RT 2 枚と同じ frame 3 では
rem   M がまだ 4 前後で、**クラス別の M 上限 (Default 16 / Prop 32) が 1 つも飽和していない** =
rem   ReflectionClass の効きが絵に出ない。40 フレーム回すと両方が飽和した定常状態になる。
rem   frame 120 (physics / joints / fog / particle / acoustic の枠) まで伸ばさないのは、
rem   飽和後は絵が変わらないので撮影時間を払うだけになるため。
rem ★撮影は凍結シード (--screenshot 指定時に EngineLoop が自動で乱数を止める) なので、
rem   temporal は**毎フレーム同じ 1spp を積む** = M は伸びるが推定値そのものは動かない。
rem   つまりこの golden が固定しているのは「reservoir の配管と M の育ち方」であって
rem   ノイズ低減の質ではない (質の観測は --rt-anim-seed の A/B = 開発者の手元でだけ)。
rem   spatial は画素ごとにタップ先が違うので凍結シードでも絵に出る (既定 off なので今は出ない)。
rem ★自身が基準なので tol=0 (A5 の 1 ulp は「on と off を比べる」ときにしか出ない)。
rem   ★ReSTIR の既定値を動かすときは **--update を使わない**。--update は全 25 枚を一括で撮り直すので
rem     「1 枚しか動いていない」を git status で示せなくなる。比較 run が tests\actual\ に
rem     残した実物を tests\golden\ へ 1 枚コピーし、コピー後にもう一度この bat を回すこと
set SHOT=--warp --no-audio --font-embedded --width 960 --height 540 --frames 41 --shot-frame 40 --no-fxaa
call :shot demo_render_rtrefl_restir --render-demo --deferred --rt-refl --rt-restir
set SHOT=%SHOTBASE% --no-fxaa
set TOLNOW=%TOL%
:skip_rt

rem ---- 23/24 枚目 (M70b): UI キャンバス。**可変キャンバスの唯一のピクセル被覆**。
rem      5 枚目 (ui_probe) は 960x540 = 16:9 なのでキャンバスが厳密に 1920x1080 になり、
rem      スケールもちょうど 1/2 = **2 進で割り切れる**。つまりあの 1 枚だけでは
rem      「実 px とキャンバスが 1:1 でない経路」も「非 16:9 でキャンバスが伸びる経路」も
rem      1 画素も通らない。
rem
rem ★23 枚目 = **スケール経路**。1280x720 も 16:9 なのでキャンバスは 1920x1080 のままだが、
rem   s = 2/3 で 2 進では割り切れない。ここが緑なら「キャンバス → 実 px の一様スケールが
rem   丸めで崩れていない」が言える。
rem ★24 枚目 = **可変キャンバス経路**。960x600 は 16:10 なので canvas 1920x1200 になり、
rem   下端/右端アンカーの UI が**本当の画面端**へ動く。レターボックス (黒帯) を採らない
rem   という判断そのものがこの 1 枚に固定される。
rem ★どちらも tol=3 の CI 判定に載せる。UI は不透明クアッドとフォントアトラスの貼り付け
rem   だけで、しきい値で分岐する演算もテンポラル蓄積も無い (音響 2 枚を CI に載せたのと
rem   同じ根拠)。撮影の frame 3 も既定どおり — UI は初期配置で全部絵に出る。
set SHOT=--warp --no-audio --font-embedded --width 1280 --height 720 --frames 6 --shot-frame 3 --no-fxaa
call :shot ui_probe_720p --scene assets\scenes\ui_probe.scene.json
set SHOT=--warp --no-audio --font-embedded --width 960 --height 600 --frames 6 --shot-frame 3 --no-fxaa
call :shot ui_probe_16x10 --scene assets\scenes\ui_probe.scene.json
set SHOT=%SHOTBASE% --no-fxaa

rem ---- 25 枚目 (M75c): --ui-demo。**明示 Canvas と Canvas Scaler 3 モードの唯一のピクセル被覆**。
rem      4 隅の箱はどれも自分のキャンバス単位で 300x150 で、基準 1024x768 (4:3) を 16:9 で解くので
rem      Expand / Shrink / Match 0.5 で実寸が変わる。中央下の 2 枚は Canvas の sortOrder が要素の
rem      order より先に効くこと (order -100 の方が手前に出る) を固定する。
rem ★Layout / ウィジェット (M75e〜h) もこのシーンに載っている (名前が ui_widgets なのはそのため)。
rem ★ローカル限定。CI は MYE_SHOT_SKIP_UI_WIDGETS=1 で飛ばす。
rem   23/24 枚目と同じ不透明クアッドだが、Canvas Scaler の倍率が半端なので矩形の右端が
rem   ちょうど画素の中心に乗る列があり、その 1 列を塗るかどうかが WARP の版で反転する
rem   (ランナーでは x=322 / 642 / 647 の白い縦線 20 画素が背景色になる。maxDiff=219 で
rem   tol では守れない = SSR / RT を外したのと同じ形)。ローカルでは maxDiff=0
if defined MYE_SHOT_SKIP_UI_WIDGETS goto :skip_ui_widgets

rem ---- M111g: 文字ショーケース (--ui-text-demo)。**SDF 文字 + フォントアセット (テストフォント) の唯一のピクセル被覆**。
rem      SDF のグリフは CPU で焼き (stb_truetype、整数・決まった手順)、1 フレームに焼く数に上限があるため、
rem      全部焼き終わる frame 6 より後の frame 10 で撮る (frame 3 だと文字が欠ける)。
rem      --font-embedded でも、フォントアセットを名指しした要素はテストフォントで描かれる (既定フォントだけ 8x8)。
rem      CI でも撮る (WARP でも ddx/ddy の AA は 1 段の smoothstep で、ランナー差は標準の tol に収まる前提。
rem      ランナーで赤くなったら MYE_SHOT_SKIP_UI_TEXT でローカル限定へ移す)
if defined MYE_SHOT_SKIP_UI_TEXT goto :skip_ui_text
set SHOT=--warp --no-audio --font-embedded --width 960 --height 540 --frames 12 --shot-frame 10 --no-fxaa
call :shot ui_text --ui-text-demo
set SHOT=%SHOTBASE% --no-fxaa
:skip_ui_text
call :shot ui_widgets --ui-demo
:skip_ui_widgets

rem ---- 26/27 枚目 (M80h): 破壊ショーケース。壊れる前 (frame 3、既定の撮り方) と、
rem      割れて破片が飛び散った後 (frame 120、physics/joints/fog/particle/acoustic と同じ
rem      理由で 2 秒ぶん進める) の 2 枚。破断の閾値判定は SSR/RT の hit/miss のような
rem      1 ULP で反転する分岐ではなく接触インパルスの大小比較なので、tol=3 の CI 判定に載せる。
rem ★保存済みが残っているとロード経路に落ちるので撮影前に消す (physics 等と同じ)
set FRACTURE_SCENE=cache\fracture_showcase.scene.json
if exist %FRACTURE_SCENE% del /q %FRACTURE_SCENE%
call :shot fracture_before --fracture-demo
set SHOT=--warp --no-audio --font-embedded --width 960 --height 540 --frames 123 --shot-frame 120 --no-fxaa
call :shot fracture_after --fracture-demo
set SHOT=%SHOTBASE% --no-fxaa

rem ---- 28 枚目 (M82e): ナビメッシュのショーケース。**NavMesh の半透明の塗り + 輪郭線 + Agent の経路線の唯一のピクセル被覆**。
rem      床の上のエリア色の塗り (床と Z ファイトしないこと) / ポリゴンの輪郭 / 歩いている Agent の経路線と目的地の印を絵に固定する。
rem ★frame 120 で撮る (physics / joints と同じ理由)。frame 3 では Agent が出発点にいて経路線が短く、
rem   dtCrowd の追従 (角を結ぶ線) が絵に出ない。120 tick = 2 秒で 6 体が回廊・坂・台へ散らばる。
rem   sim は固定 tick の決定論 (Debug / Release / WARP でビット一致、NavDeterminism self test) なので同じ絵になる。
rem   Agent の経路線は毎 tick 作り直す線レーンだが、撮影は tick 固定なので安定する (同一バイナリで 2 回撮って maxDiff=0)。
rem ★tol=3 の CI 判定に載せる。半透明は SRC_ALPHA / INV_SRC_ALPHA の固定機能ブレンドだけで、しきい値分岐も
rem   テンポラル蓄積も無い (音響 / UI の golden と同じ根拠)。golden も撮影も WARP なので実 GPU との差は対象外。
rem   ★ランナーで赤くなったら MYE_SHOT_SKIP_NAV を立てる (ci.yml の env に 1 行足すだけ)
rem ★保存済みが残っているとロード経路に落ちるので撮影前に消す (physics 等と同じ)。
rem   NavDemoDriver (GameLogic.dll) は 300 tick で目的地を切り替えるだけなので、120 tick の絵には効かない
if defined MYE_SHOT_SKIP_NAV goto :skip_nav
set NAV_SCENE=cache\nav_showcase.scene.json
if exist %NAV_SCENE% del /q %NAV_SCENE%
set SHOT=--warp --no-audio --font-embedded --width 960 --height 540 --frames 123 --shot-frame 120 --no-fxaa
call :shot nav --nav-demo
set SHOT=%SHOTBASE% --no-fxaa
:skip_nav

rem ---- 29 枚目 (M83): 知覚のショーケース。**AIPerception の実行時デバッグ線の唯一のピクセル被覆**。
rem      見張りから見えている侵入者への視線 (緑) と、見失った相手の最後の位置 (黄の十字)・予測位置 (橙) を固定する。
rem ★frame 120 で撮る。侵入者 (PerceptionDemoIntruder) が歩き出し、見張り (PerceptionDemoGuard) が足音で振り向いた後。
rem   GameLogic.dll が要る (nav の NavDemoDriver と違い、120 tick の絵にスクリプトが効く)。sim は固定 tick の決定論
rem ★線だけの絵なので tol=3 の CI 判定に載せる。ランナーで赤くなったら MYE_SHOT_SKIP_PERCEPTION を立てる
if defined MYE_SHOT_SKIP_PERCEPTION goto :skip_perception
set PERC_SCENE=cache\perception_showcase.scene.json
if exist %PERC_SCENE% del /q %PERC_SCENE%
set SHOT=--warp --no-audio --font-embedded --width 960 --height 540 --frames 123 --shot-frame 120 --no-fxaa
call :shot perception --perception-demo
set SHOT=%SHOTBASE% --no-fxaa
:skip_perception

rem ---- 30 枚目 (M85): ビヘイビアツリーのショーケース。**BT のデバッグ線 (drawDebug の MoveTo 目的地・SearchArea の点・実行中タスク名) と
rem      巡回ルートの目印の唯一のピクセル被覆**。見張り A がプレイヤー役を追いかけている最中の絵を固定する。
rem ★frame 260 で撮る。BtDemoDriver (GameLogic.dll) が見張り A に見つかって逃げ、A が追跡へ入った後 (tick 208 から 308 が追跡)。
rem   GameLogic.dll が要る。sim は固定 tick の決定論 (Debug / Release / Server でビット一致、replay_verify の bt ジョブ)
rem ★保存済みが残っているとロード経路に落ちるので撮影前に消す (physics 等と同じ)。
rem ★線と単色の塗りだけの絵なので tol=3 の CI 判定に載せる。ランナーで赤くなったら MYE_SHOT_SKIP_BT を立てる
if defined MYE_SHOT_SKIP_BT goto :skip_bt
set BT_SCENE=cache\bt_showcase.scene.json
if exist %BT_SCENE% del /q %BT_SCENE%
set SHOT=--warp --no-audio --font-embedded --width 960 --height 540 --frames 263 --shot-frame 260 --no-fxaa
call :shot bt --bt-demo
set SHOT=%SHOTBASE% --no-fxaa
:skip_bt

rem ---- 31/32 枚目 (M94w): 2D 横スクロールのデモ。**ピクセルパーフェクト (320x180 を 3 倍の整数倍拡大) / タイルマップのルール・前景 /
rem      スプライト列 / SpriteShape の丘 / Line2D / 視差 / Light2D・影・法線の唯一のピクセル被覆**。
rem      2d = 昼 (frame 3、既定の撮り方。主人公は一方通行板の上、敵は段差の右)。
rem      2d_lights = 夜 (--2d-night、frame 120。吊りランプと主人公のランタンの 2 灯と影)。120 tick 経つと敵が段差へ跳びかかる最中で、
rem      GameLogic.dll (ZTwoDHero) と GridAgent2D の経路が絵に出る。sim は固定 tick の決定論 (Debug / Release / Server でビット一致、replay_verify の 2d ジョブ)。
rem ★GameLogic.dll が要る (主人公の入力を ZTwoDHero が読む。--synth-input は付けないので静止入力 = 主人公は動かず、敵だけが動く)
rem ★保存済みが残っているとロード経路に落ちるので撮影前に消す (physics 等と同じ)
rem ★ライトバッファ (RGBA16F) と影・法線の RT を含むので、ランナーで赤くなったら MYE_SHOT_SKIP_2D を立てる
if defined MYE_SHOT_SKIP_2D goto :skip_2d
set TWOD_SCENE=cache\2d_showcase.scene.json
if exist %TWOD_SCENE% del /q %TWOD_SCENE%
call :shot 2d --2d-demo
set SHOT=--warp --no-audio --font-embedded --width 960 --height 540 --frames 125 --shot-frame 120 --no-fxaa
call :shot 2d_lights --2d-demo --2d-night
set SHOT=%SHOTBASE% --no-fxaa
:skip_2d

echo.
if %UPDATE%==1 (
    echo [shot_verify] golden updated in %GOLDEN% - review the images before committing
    exit /b 0
)
if not %FAILED%==0 (
    echo [FAIL] screenshot regression: %FAILED% shot^(s^) differ ^(see %ACTUAL%\*.diff.png^)
    echo        expected images are in %GOLDEN%. If the change is intended:
    echo          tools\shot_verify.bat --update
    exit /b 1
)
if defined MYE_SHOT_SKIP_FXAA (
    echo [PASS] screenshot regression ^(%SHOTS% shots, warp, no-fxaa, tol=%TOL% + terrain at 12, physics/joints/fog/particle/acoustic/nav/fracture_after/2d_lights at frame 120, bt at frame 260^)
) else (
    echo [PASS] screenshot regression ^(%SHOTS% shots, warp, tol=%TOL% + terrain at 12 + physics/joints/fog/particle/acoustic/nav/fracture_after/2d_lights at frame 120, bt at frame 260 + rtrefl_restir at frame 40 + fxaa/taa/ssr/froxel/fog/particle/rt at tol=0^)
)
exit /b 0

rem -------------------------------------------------------------------- :shot
rem %1 = 名前 / %2.. = Runtime へ渡す追加引数 (シーン指定など)
rem 撮影条件は %SHOT%、判定の許容は %TOLNOW% を見る (呼ぶ側が組み立てる)
:shot
set NAME=%1
shift
rem ★追加引数は 4 トークンまで。足りないと末尾が黙って落ちる (--fog-demo --froxel
rem   --particle-backend gpu を 3 つで受けると "gpu" が落ちて CPU の絵が撮れる)
set EXTRA=%1 %2 %3 %4
set OUT=%ACTUAL%\%NAME%.png
if %UPDATE%==1 set OUT=%GOLDEN%\%NAME%.png
if exist "%OUT%" del /q "%OUT%"
set /a SHOTS+=1

echo === shot: %NAME% ^(tol=%TOLNOW%^) ===
%REL%\Runtime.exe %SHOT% %EXTRA% --screenshot %OUT%
rem ★"if errorlevel 1" は使わない — SEH で落ちた exit code (0xC0000005 等) は符号付きだと
rem   負なので「1 以上か」の判定が偽になり、クラッシュを PASS に混ぜてしまう (M52f)
if !ERRORLEVEL! NEQ 0 (
    echo [shot_verify] %NAME%: runtime exited with an error
    set /a FAILED+=1
    goto :eof
)
if not exist "%OUT%" (
    echo [shot_verify] %NAME%: no screenshot was written
    set /a FAILED+=1
    goto :eof
)
if %UPDATE%==1 goto :eof

if not exist "%GOLDEN%\%NAME%.png" (
    echo [shot_verify] %NAME%: no golden image - run "tools\shot_verify.bat --update" once and commit it
    set /a FAILED+=1
    goto :eof
)
%REL%\Editor.exe --img-diff %GOLDEN%\%NAME%.png %OUT% --tol %TOLNOW% --diff-out %ACTUAL%\%NAME%.diff.png
if !ERRORLEVEL! NEQ 0 set /a FAILED+=1
goto :eof
