# 描画 (src/Engine/Renderer) の経緯
コードのコメントから移した経緯。コードには今の事実と罠だけを残している。

## DeferredPath.cpp — 光パスの SRV スロット (統合契約 予約 2)
- (M54 / M56 / M57) 統合契約の予約 2 で光パスの SRV を段階的に割り当てた。最終形は [16] 本の想定で、M54 が [13]、M56 が [15]、M57 が [16]。番号を前倒しして空席を詰めると、M56 のブランチと統合したときに無言で潰し合うため、空席は詰めない方針にした。
- (M56d) SSR は予約席の t13 を取らなかった。SSR はライトパスの**出力**を読むので入力として渡せず (鶏と卵)、加算合成する別パスにしたため t13 は空席のまま残った。t14 (反射プローブ) も予約 2 の空席で、M56f で埋まった。
- (M65e) 空いていた t13 に音響の残光を入れた (選定理由は下の RenderTypes.h 節)。
- (2026-09-12「描画だけ円」) t16 に見通しビットの 3D テクスチャを足し、光パスの gbSrvs / nullSrvs が 16 → 17 本になった (剥がし忘れの的を増やさないよう nullSrvs も同時に 17)。

## DeferredPath.cpp / ForwardPath.cpp — Render 末尾の SRV 剥がし
- (M57d) Deferred 光パスの t15 (フロクセル積分結果) を張ったまま残し、次フレームの積分パスが同じテクスチャを UAV に取った瞬間に D3D が片方を黙って外す罠を踏んだ。
- (M57e) Render の末尾でも t7 で同じ罠を踏んだ (光パスの剥がしより後にスカイと透明後段が t7 を張り直すため)。Forward / Deferred とも Render 末尾で t1-t7 を剥がすようにした。
- (M65e) 残光 t8 を足したとき、剥がす本数を 7 → 8 に増やした。7 のままだと t8 が張られたまま次フレームへ生き残る (張り忘れではなく剥がし忘れが実害を出す、M57e と同型)。

## DeferredPath.cpp — デカールの RT の張り方 (M56b)
- 計画では「IndependentBlendEnable=TRUE で RT2 (position) と RT4 (velocity) を RenderTargetWriteMask=0 で塞ぐ」想定だった。実装では RT2 をその場で SRV として読むので RTV に残せず、書込マスク 0 より bind しない方が強いので、M56b で足したのは RT1 (法線) と RT3 (material) だけにした。

## DeferredPath.cpp — HZB / プローブ / RT の条件
- (M56d) SSR のために hzbOn に ssrEnabled を or で足した結果、HZB 可視化の条件を hzbOn のままにしていたため、--ssr を付けただけで画面が HZB の可視化に置き換わった (実測: 518309/518400 画素が変わった)。可視化の条件を hzbDebug に分けた。
- (M56d) --render-demo で環境 BRDF LUT (t7) が無いと差分の係数が 0 になり「置いたのに絵が 1 画素も変わらない」穴を踏んだ。M56f のプローブ合成条件に LUT の有無を入れた理由。
- (M56c) HZB を 1.6) に置いた理由: 不透明 + 地形が深度を書き終えていて、まだ半透明が乗る前だから。半透明は深度を書かないので後でも同じだが、消費者の SSR (M56d) が光パス直後に入るので「SSR より前」という制約の方が強い。
- (M44b) HZB を組む CS が深度を SRV で読む前に RTV / DSV を外さないと、SSAO off の経路で深度を SRV と DSV に同時に張る罠は、計画に実際に踏んだ記録がある。
- (M55c) GBuffer RT4 (画面速度) の可視化は、RT4 を読む本番の消費者 (M55d TAA / M55e モーションブラー v2 / M55f RT の物体モーション) が入るまで唯一の目視口だった。インスタンス SRV は M55c で前フレーム world の 1 本が増えて 2 本になった。

## DeferredPath.cpp — CB スロットの割り切りとデバッグ表示の定数
- (M55c) velocity 用 CB を b4 に置いて GBuffer パス専用にしたのは、Forward 系の CB (b0-b3) を 1 バイトも触らずに済ませるための割り切り。代償は「非インスタンス描画 1 回につき CB 更新が 1 本増える」こと。前フレーム world を runs_ から組み直すのは、BuildInstanceRuns が Forward / Shadow も呼ぶ共有関数で触りたくなかったため (並びは定義上 worlds_ と一致する)。
- (M56a / M58c) デカールの CB が b0 を使えるのは、デカールパスの前後で b0 が必ず張り替わるから (前 = ジオメトリパスの PerFrame、後 = SSAO / 光パス / 透明後段がそれぞれ自分の CB を張る)。地形パスが b4 へ逃げているのは「地形の後に透明後段が来る」ためで、b0-b3 が張り替わらないので透明後段 (forward_lit) は何も張り直さなくてよい。
- (M55c) kVelocityDebugPxRange = 1.0 は、--render-demo の Spinner (30deg/s、半径 ~4、カメラ距離 ~18.6) の刃先がちょうど 1 px/frame 動くという実測から採った値。このデモでは刃だけが色付き、静止した床 / 柱 / 背景は灰のままの絵になる。
- (M56c) HZB 可視化が黒に振り切る距離 40 (今は HzbDebugPass.cpp の kHzbDebugRange) は、--render-demo のカメラが原点から約 18.6 にいて床の奥行きがその倍ほど伸びることから選んだ。40 にすると、段が上がるほど四角が粗くなる様子が一番読み取りやすい。
- (M56a) デカールの投影ボックスの裏面を描く (CULL_FRONT) とき、深度テストを切ってあるので箱が壁の裏に完全に隠れていてもラスタライズはされるが、受け面のワールド座標が箱の外に出るので PS 側の OBB 判定で必ず捨てられる。ラスタライザを戻し忘れると後段のフルスクリーン三角形が裏面として丸ごと消える罠は、SSAO を off にした経路で最初に踏む。
- (M56b) デカールのブレンドで強度を SV_Target n の a に載せたのは、「強度 0 → src*0 + dst*1 = dst を厳密に維持」をハードウェアの性質にするため。シェーダに「書かない」分岐を持たせるより強い (分岐は書き忘れると壊れる)。RT1 を RGB のみにしたのは、R10G10B10A2 の 2bit アルファは誰も読まず、書いても 2bit へ丸められた値が入るだけで害しかないため。RT2 / RT4 は RTV も張らず PS も出力を持たないが、BlendEnable=FALSE + マスク 0 でも塞いで 3 重にした (ここが緩むと TAA の履歴 UV が壊れ、気付きにくい)。RT1 / RT3 を張らないフレームで CB の強度を 0 に潰すのは、書いても捨てられるだけだが、CB を見たときの誤読を減らすため。
- 光パスの s0 を LINEAR/CLAMP にするのは、環境 BRDF LUT を wrap で引くと roughness=1.0 が v=0 に巻き戻るため。
- (M57d) Unlit / Wireframe でフロクセルを外すのは、大気散乱はライティングの一部で、既に fogMode を -1 に潰してある表示モードに霧だけ載せると「Unlit なのに霧がある」になるため。

## DeferredPath.cpp / ForwardPath.cpp — 移設・集約
- (M54e) ShadowTileCB を DeferredPath.cpp (M54c) から RenderTypes.h へ引き上げた。Forward の PerFrameCB も同じ形を要求するようになったため。転置の式は FillShadowTilesCB 1 本。
- (M54e → M57e) Forward / Deferred の PerFrameCB は M54e のアトラス追加で「2 つのミラーを手で揃える」必要が出た。M57e のフロクセルでは FroxelForwardCB 1 本の型で共有して「片方だけ足す」を潰した (M65e の AcousticCB も同じ流儀)。
- (M46a) 定数バッファ生成 / CB 更新 / 構造化バッファ生成を GpuBufferUtil.h へ集約した。GpuParticleBackend / PostProcess / DeferredPath に同型の定義が三重化していた (定義は同一のまま移した)。

## ForwardPath.cpp / ForwardPath.h
- (M38b → M57e) スカイボックスの cubemap 経路が s0 を LINEAR/CLAMP へ差し替えたまま戻さない潜在バグが M38b からあった (フロクセルとは独立に効く)。M57e で Forward の透明段の前に s0 を張り直して直した。Deferred の透明後段は以前から張り直していた。
- (M57d → M57e) AppliesFroxel() は M57d の時点では false だった。合成が Deferred の光パスにしか無く、true にすると「ゴッドレイだけ消えて霧が増えない」= 霧が減るだけになるため。M57e で Forward 側の合成 (t7) が入ったので true にした。
- (2026-09-12「描画だけ円」) Forward の frameSrvs に t9 (見通しビット) を足し、本数が 8 → 9 本になった (Deferred の透明後段も 9)。

## RenderPath.h / DeferredPath.h — 消費者が居なかった時期
- (M55c) GBuffer RT4 (画面速度) は M55c の時点では誰も読まず、消費者は M55d (TAA) / M55e (モーションブラー v2) / M55f (RT の物体モーション) だった。「光パスの t0-t11 の並びは 1 つも動かさない」が M55c からの約束だった。
- (M56c) HZB は M56c の時点では view.hzbDebug != 0 のときしか組まず、本番の消費者 (SSR) は M56d。SSR が HZB を組む条件に or で入るのは M56c からの申し送りだった。
- (M57d) AppliesFroxel は v1 では Deferred だけが true で、Forward への配線 (t7) は M57e の枠だった。

## RenderTypes.h
- (M45) ボーンパレット上限 kMaxBones を 64 → 128 に拡張した。Mixamo の標準ヒューマノイドが約 65 ジョイントで 64 を超えるため。
- (M54c) 局所ライトの per-light パラメータ: 計画本文には「StructuredBuffer で t7/t13」とあったが予約表と食い違っており、予約表 (M54 に許した SRV は t12 のアトラス本体 1 本) を正として CB 渡しにした。
- (M54c) GpuLight の shadowTile / shadowFaces は旧 pad0/pad1 の枠を再利用したもの。統合契約 (plans/radiant-shimmering-lumen.md 付録 予約 2) が pad0/pad1 に予約していた枠で、64 バイトのレイアウトは不変。
- (M54e) Deferred 光パス / Forward / Deferred 透明後段の 3 箇所が同じタイル行列の変換を要求するようになったので、ShadowTileCB と FillShadowTilesCB を RenderTypes.h へ引き上げた。
- (M56c → M56d) hzbDebug の説明は M56c の時点では「ピラミッドを作るかどうかもこの値だけで決まる。本番の消費者 = SSR は M56d で、そちらが入ったら ssrOn も作る条件に加わる」だった。M56d で加わった。
- (M57d) FroxelForwardCB の viewZRow 規約 (view 行列の第 3 列そのもの。カメラ前方ベクトルの内積にしない) は M57d が Deferred 側で確定させた。
- (M57e) FroxelIsBound は消費者が 5 つに増えた時点で式を 1 本に畳んだ。
- (M57c) テンポラルの恒等性は「テンポラル off で直前コミットとビット一致」というロードマップの受入基準から来ている。
- (M63b) パーティクルの billboardParams を CPU/GPU の 2 バックエンドで手写ししていて「片方だけ直す」事故になりかけた。ParticleLightCB の形と詰め方を 1 本にした理由。
- (M57d / M57e) SRV の剥がし忘れを t15 / t7 / t3 で 3 度踏んだ (particlelight::ShadowIsBound の注意の出所)。
- (M65e) 音響の残光に t13 を選んだ理由: t13 は SSR の予約席だったが SSR (M56d) は光パスの出力を読む別パスになり空いたままだった。ここを取ると Deferred の gbSrvs[16] / nullSrvs[16] の本数が 1 つも変わらず、M57d/e が 3 回踏んだ「SRV 剥がし忘れ」を構造的に避けられた。Forward 側は t8 で本数が 7 → 8 に増え、張る側と剥がす側の 4 箇所 (ForwardPath の 2 + DeferredPath の透明後段の 2) を 8 にした。
- (2026-09-12「描画だけ円」) 見通しビットで Deferred は t16 (gbSrvs 16 → 17 本)、Forward は t9 (frameSrvs / fwdSrvs 8 → 9 本) になった。
- (2026-09-14) 波スロットを 16 → 32 本に増やし (AcousticField::kMaxWaves)、見通しビットのテクスチャを R16_UINT から R32_UINT に広げた。
- (M67d) rtReflRestir = 0 の経路は「M67d 以前の経路」と書いていた (ReSTIR 無しの uniform 分岐)。
- (M46i) 発光の受け入れ基準は「発光を使わないマテリアルは M46i 以前とビット単位で同じ絵になる」だった。

## RayTracing/RtTypes.h
- (M67) RtInstance::reflectionClass は旧 pad0 の枠をそのまま意味付けしたもの (レイアウト 80 バイト不変)。
- (M46i) RtMaterial.emissive は M46i まで 0 だった。
- (M67) kRtReflClassTable の向き (Hero ほど数字が小さい = 保守的) は元計画の初版と逆。RtReflRestirParams の既定は「既定のまま on にしたら元計画の表で動く」ようにそろえた。
- (M67h / S5) 2 軸 × 5 条件 (64 run) を測った。結論は「4 行は規則どおり据え置き、Hero の mCap だけユーザー判断で 8 → 16」。数値と領域の取り方は ADR-016 の「S5 の結論」節。
  - 据え置いた 4 行: mCap を上げるとフリッカーは必ず減る (片側の軸) が、動く反射像の追従が同時に落ちる。規則「フリッカー 20% 以上改善 かつ 追従の低下 0.05 未満」を満たす段差が 1 つも無かった (24→32 は軸 A が 14.0% / 9.6% で 20% にすら届かない)。
  - Hero は規則も不成立だった。追従の低下は規則の指標で +0.083 / +0.056 / +0.053 / +0.042 (4 標本中 3 つが閾値 0.05 超)、動きを分離した対照では 0.010 (= 分解能内)。つまり「遅れない」ではなく「我々の道具では判定できない」。2026-09-08 にユーザーがフリッカー 35.5〜38.9% の改善 (Ro 3.789 → 2.317 / R 4.343 → 2.802) を採り、決着しなかった遅れのリスクを引き受けて 16 を選んだ。8 へ戻すならこの数値がそのまま根拠。
  - 16 にしたことで Hero == Character == Default になった。
- (sub-06 round 2) spatial (空間再利用) の既定を 0 に決めた計測。音響デモの床、粗さ 0.5、--rt-debug 11 = 反射レーンだけ、frame 120/121 のフリッカー: off 2.943 → temporal 単独 0.181 → spatial on 0.255。temporal 単独が最良で、spatial を足すと 1.4 倍に戻った。S5 の再評価 (M67h) でも結論は「off 維持」(ADR-016「S5 の結論」の R2)。

## RayTracing/RtPasses.cpp / RtPasses.h
- (M67f) 空間タップ回転のフレーム項を外した。回すと候補集合が毎フレーム入れ替わり、乗り換えがそのままフリッカーになる (実測 2 倍: 1.21 → 0.61)。
- (M67h) RtRestirCB の frameIndex の枠を pad1 にし、RenderReflection の rs.frameIndex への代入を削除した (読み手がいないため)。枠は 240 B / offsetof(classTable) == 160 を動かさないために残した。
- (M67f) gRsRadiusAlphaRef を足したとき、明示パディング float3 を添えて 240 B にした (足さないと C++ は 148、HLSL は 160 から配列を始めて 12 バイトずれる)。
- (M67f) reservoir スロットの初版は「set[0] 固定 = spatial が書き戻す」だったが、近傍の履歴が自画素の履歴へ混ざり、M の重いクラスのサンプルが 1 フレームに半径ぶんずつ拡散した (sub-06 round 1 実測: Prop が 40 フレームで画面の 94% を占拠)。RtHistory と同じ ping-pong に変えた。
- (M67h) reservoir の組 A/B の呼び方は、M67f で ping-pong を入れた時点で意味が変わった (A = 前フレームに書いた面)。
- (M55f / M67d) 画面速度が null のときの縮退や ReSTIR のコンパイル失敗時は、それぞれ「M55f 以前」「M67d 以前」と同じ絵になる、と書いていた。

## RayTracing/RtMath.h
- (M67) ReSTIR 節の配置: sub-03 の見立ては M46h 節の直後だったが、RtLuminance への前方参照になるので SVGF 節より後ろに置いた。

## FroxelPass.h / FroxelPass.cpp / VolumeTexture.h / VolumeTexture.cpp / RenderSelfTest.cpp
- (M57a) 設計より先に計測した理由: shot_verify.bat が「RT デモは WARP では重すぎる」と明記していて、その RT GI は 960x540 の半解像度 = 約 130k ピクセル。フロクセル 160x90x64 はセル数だけで 7 倍の 921,600 ある。ここが CI 予算に載らないなら M57b 以降の設計 (解像度・パス数・golden を CI に入れるか) が全部変わるので、実装を始める前に「空の CS を回した壁時計」と「typed 3D UAV が WARP で動くか」を数字で確定させた。この数字を出すこと自体が M57a の成果物だった。候補解像度の先頭 (160x90x64) は計画が想定した値。
- (M57b) 注入パスは、積分 (M57c) と最終画像への合成 (M57e) より先に作った。M57b の時点では 1 パスしか無く、書いた結果を読む者も居ない (絵は 1 ビットも変わらない) が、「注入のコストが WARP で許容範囲か」が M57c の設計 (テンポラルを入れるか / golden を CI に載せるか) の入力になるため。M57a が測ったのは「空の CS」= 下限であって、注入のコストではなかった。
- (M57b) FroxelSettings は M57b の時点ではコンポーネントを触らなかった。統合契約 予約 4 が M57c の枠と決めていて、先回りして末尾 append すると M56 と番号を取り合うため。既定値は予約表に書かれた値にそろえ、M57c で CameraPostFxComponent の froxelDensity / froxelAnisotropy から供給されるようにした。
- (M57b / M57c) 消費者 (積分 = M57c、合成 = M57d / M57e) が居ない間は、selftest と --froxel-dump / --froxel-probe の読み戻しが「絵からは 1 画素も分からない」値を確かめる唯一の手段だった。「透過率が 1 未満になった」で済ませない、は M57b の教訓。
- (M57c) VRAM の数字は、計画が「3D テクスチャは VRAM を増やす」と名指ししている箇所の根拠。
- (M65d) VolumeTexture に withUav = false (SRV だけの 3D テクスチャ) を足した。
- (M57c) フロクセルの履歴を viewKey キーで持つのは TaaPass / RtPasses::kHistorySlots に続いて 3 度目。

## FroxelPass.h / FroxelPass.cpp — 検査口と設計の補足
- (M57b) グリッドの奥行きを maxDistance で切るのは、カメラの far (既定 1000m) をそのまま 64 スライスへ割ると、指数分布でも遠景に食われて近景が粗くなりすぎるため。正射影 (SceneView の Ortho トグル) で降りるのは、視錐台がスラブで「NDC.xy と view 深度から view 座標を復元する」式が成り立たず、無理に走らせると霧が視点の後ろへ回り込むため。
- (M57c) テンポラルと積分の CB を 1 本で共有するのは、2 本に分けても片方が行列を読まないだけで、アップロードが 1 回増えるほかに違いが無いため。積分のシェーダが落ちたら Init ごと失敗にするのは、積分が無いと霧は誰にも見えず、注入だけ走らせても 7MB を捨てるだけだから。
- (M57b / M57c) CS に比較サンプラ (s0) と再投影サンプラを足してよいのは、統合契約 予約 2 の「サンプラは増やさない」がピクセルシェーダのスロットの話で、CS は別のバインド空間だから (M55f が rt_temporal の t7 で確認したのと同じ理屈)。Deferred 光パス / Forward の s0 とは干渉しない。比較サンプラを DeferredPath の shadowSampler_ と同じ設定にそろえるのは、面の影と霧のビームが別のサンプラで走ると「柱の影の縁で霧だけが 1 テクセルずれる」という気付きにくい食い違いになるため。再投影サンプラが CLAMP でよいのは、グリッドの外をシェーダ側で先に弾いていて端の値を引く経路が無いため。
- (M57c) 積分結果をビュー間で共有するのは、消費者 (M57d / M57e) が同じ Render の中で読み切るので SceneView と GameView が上書きし合っても問題なく、履歴と違って「前フレームの自分」を要求しないため。
- (M57c) 積分を注入と同じ「Depth ぶんのグループ」でディスパッチすると、同じ Z 列を 64 回積分し直し、結果は同じなのに 64 倍遅くなる。CS の SRV を剥がす理由は RtPasses::UnbindCompute と同じで、省くと後続の描画パスが同じシャドウアトラスを PS の SRV に張った瞬間に D3D が「CS の SRV に居る」と警告を出して片方を黙って外す。
- (M57c) ジッタと履歴をセットで切り替えるのは、履歴を持てないビュー (AssetPreview) でジッタだけ載せると、代表点がフレームごとに動くのに混ぜる相手が居ないので霧が奥行き方向に脈打つだけになるため (M55d のカメラジッタと TAA の関係と同じ)。再投影の行列をジッタ非適用の射影から引くのも M55b の規約で、Inject と違う値だと「カメラが半ピクセル動いた」ことになり履歴が毎フレーム外れる。
- (M57b) 局所ライトが届いたセルのしきい値をボリューム内の最小値にした理由。アンビエント項 (等方散乱の下駄) が全セルに乗っているので、0 と比べると常に 100% になって何も測れない。一様密度のシーンでは最小値がちょうどアンビエントぶんになり、超えたセル = 局所ライトが届いたセルになる。ハイトフォグ (fogHeightFalloff > 0) のシーンでは床が一定でなくなり、この指標は飽和する (実測 99.98%)。
- (M57b) --froxel-dump の A/B (影あり / 影なし) を同じ実行の中で撮るのは、2 回起動すると別プロセスの WARP 差やタイミング差が混ざるため。ジッタ 0.5 (= ジッタ無しの代表点) で撮るのは、ジッタ付きだと影の効きとジッタの揺れのどちらを測っているのか分からなくなるため。GpuTimer の空回しは、6 フレームのリングが一周するまで結果が確定せず、撮影が 6 フレームで終わる実行で 0.000 ms が出て「速い」と誤読させないため。
- (M57c) CPU で同じ前方積分を組んで 1 セルずつ突き合わせるのは、スライスの厚みを 1 枚ぶんずらす / 解析積分を厚みの素掛けにする / 透過率を掛ける順序を間違える、のどれも「それらしい絵」になって値でしか落とせないため。許容誤差 1% + 絶対 1e-3 は、half 格納の誤差 (相対 5e-4) が 64 スライスぶん積み上がる分で、式の取り違えはこの桁では隠れない。
- (M57c) テンポラルの恒等性検査: ジッタを止めて静止した前フレームを渡すと、再投影は各セルを自分自身へ写すはずなので、履歴を 0.9 混ぜても注入結果と一致しなければならない。割れたら再投影の式か格納規約のずれで、絵には「霧が少しぼやける」形でしか出ない。prevViewProj / prevValid を引数で受けるのは、view.prevViewProj が実際のカメラ運動に依存してこの静止フレームを作れないため。ResetHistory は、この検査が「1 フレーム目」を何度も作り直すのにも使う。対の「動く」検査が 0 になるのは、ジッタが CB に載っていないか、履歴が毎フレーム捨てられているとき。

## HzbPass.h
- (M56c) HZB は M56c の時点では消費者 (SSR = M56d) がおらず、デバッグ表示だけが唯一の目視口だった (M55c の velocity と同じ立ち位置)。

## HzbPass.h — テクスチャの持ち方と縮小の被覆
- (M56c) RenderTexture にミップを足さず、素の ID3D11Texture2D をこのクラスが自前で持つ理由。RenderTexture::Create の MipLevels = 1 は GBuffer 5 枚 / postfx 中間 / SceneView RT / RT パスが全部使う共有クラスの固定値で、触ると影響範囲が全描画になる。HZB は RTV も DSV も要らない (CS が UAV で書き SRV で読むだけ) ので、自前で持つ方が安く安全。
- (M56c) 同じテクスチャの「ミップ n-1 を SRV で読み、ミップ n を UAV で書く」は、ビューが別サブリソースを指していれば D3D11 で合法。段ごとに SRV と UAV を 1 枚ずつ作るのはこのため。
- (M56c) min を取る向きが正しいのは、深度が「小さいほど手前」だから。このリポジトリは reversed-Z を使っておらず、全 ClearDepthStencilView が 1.0 でクリアしているのが根拠。(後に GPU オクルージョン用に max を取る HzbReduceOp::Max が加わった。)
- (M56c) 縮小のスレッドグループ幅が HLSL の MYE_HZB_TG と食い違うと、画面の右端・下端だけが縮小されずに前フレームの値が残る (絵は出るのに間違っている)。check_rules.ps1 の規則 9 で静的に検査している。ミップ段数の数え方を D3D11 の自動ミップ列 (floor(log2(max(w,h))) + 1) とそろえるのは、ずれると CreateTexture2D の MipLevels と段ごとのビューが食い違うため。
- (M56c) 奇数辺の縮小は HZB で一番静かに壊れるところ。素朴に 2x2 で畳むと最後の 1 行 / 1 列が取りこぼされ、「そこに壁があるのに HZB が空だと言う」= SSR の光線が壁を貫通する、という形でしか現れず、絵を見ても原因が分からない。区間を切り上げ側へ広げた代償は奇数段での 3 テクセル読み (重なり) で、min でも max でも重なりは結果を変えない。src == dst で 1 テクセルに退化するので、ミップ 0 へのコピー用の CS を別に持たずに済んだ。

## PostFxMath.h / RenderSelfTest.cpp
- (M55a) 深度線形化は M55a 以前、同じ式が 5 つのシェーダにローカルコピーで散っていて、CPU 側の検査もパーティクル文脈 (LinearizeParticleDepth の端点 2 点) しか無かった。共有版 (PostFxMath.h::LinearizeDepth) にした。LinearizeDepth は当時「今後の HZB・SSR・froxel が共有する」予定だった。
- (M44d → M55e) モーションブラー v1 (M44d) はカメラのみの深度再投影で、静止カメラでは回る物体がブレなかった。M55e で速度源を画素ごとに選ぶ (ジオメトリ画素は GBuffer RT4) ようにしたのが v1 から変わった唯一の点。
- (M55c) velocity は M55c の時点で誰も読んでおらず、ピクセル回帰では 1 ミリも被覆できなかった。

## GpuResources.h
- (M70d, dogfooding #12) 組込みプリミティブは以前は全部遅延生成で、Runtime で生きているのは cube / sphere だけだった (RuntimeMain がショーケースの材質登録を呼ぶときの副作用)。結果、「エディタで作った円柱を含むシーンが Runtime では黙って描画されない」が成立していた。Init で 6 種を登録し切るようにした。
- (M67) M67 以前の Material はちょうど 56 バイトで、暗黙パディングの穴が無かった。reflectionClass を足して 60 → 64 バイトに丸められ、明示的な pad0 を置いた。

## ReflectionClassJson.h
- (M67 → M67h) M67 の実装は reflectionClass を JSON の型で弾いていたため、`3.0` のように float で書かれた値が無言で無視される静かなデータ損失があった。M67h で「非整数」を値で判定するようにした。

## PostProcess.cpp / PostProcess.h
- (M42d / M43b / M44b) PostFxCB の distortEnabled は旧 pad[0]、godrayEnabled は旧 pad[1]、autoExposure は旧 lutPad[0] を転用した。
- (M38a) enablePostFx=false のとき OETF が掛からない見た目は、リニアパイプライン以前の「旧来の見た目」。

## TerrainPass.h — 地形の SRV スロット (M58d)
- 地形専用の SRV を t20 以降へ逃がしたのは、当時 Deferred の t12-t15 / Forward の t6-t7 が他マイルストーンの予約席 (計画の付録「予約 2」) で、ブランチ統合で番号がぶつかっても *コンパイルは通る* という一番静かな壊れ方を避けるため。
- M58c の時点では、地形のテクスチャ 8 枚 (4 レイヤ x albedo+normal) は M58d の予定だった。

## ShadowAtlas.cpp
- (M54d) M54c はスポット 2 本 = 2 パスだったのでタイル毎カリング無しでも問題にならなかったが、点光源 (6 タイル) が入ると一気に 6 倍になり、WARP 撮影が計測不能に遅くなる (計画 M54d の★罠)。タイル毎の視錐台カリングを入れた。

## SsrPass.cpp
- (M56b) CopyResource を RTV に bind されたままのリソースへ当てられない順序の罠は、M56b の RT1 (法線) コピーで先に踏んだ。

## ImGuiTheme.h / ImGuiRenderer.cpp
- (テーマ第 3 世代) M27a の UE5 風テーマ (灰色の浮き上がる入力欄) を置き換えた。
- 配色ルール 2 (ImVec4 リテラルでの着色禁止) は、かつて Warn 系だけで 4 通りの黄色が散っていたことの再発防止。

## EnvMapBaker.h / Skeleton.h / GpuTimer.h / RenderSelfTest.h
- (M56e) EnvMapBaker::BakedEnv を public にしたのは M56e (反射プローブ)。
- (M18) SkinnedModelLibrary::Enumerate が無く、SkinnedMesh.model のピッカーが混合リストへ落ちていたのは M18 の積み残し。
- GpuTimer のリングは当初 3 フレームだった記述が残っていた (現在は kFrames = 6)。
- RenderSelfTest は M16 の時点では視錐台カリングだけを検証していた。

## tools/check_rules.ps1 規則 16 (M93b 当時は 15。2026-11-05 の合流で M87 の規則 15 と重なったため繰り下げ) / engine_spec §6.3 — 生の D3D 型の居場所を実態に合わせた (M93b)
- §6.3 は長く「生の D3D 型を Engine 層以上へ出さない」と書いていたが、Engine 層の描画系 (RenderSystem / ProbeBaker / 両粒子バックエンド / UIRenderer / VfxRenderer / RtScene / EngineLoop の描画先) と Editor のサムネイル・プレビュー経路 (ImGui のテクスチャ ID が SRV そのもの) は最初から device を直接触っていた。2026-10-27 の照合で製品コード 21 ファイル + selftest 5 ファイルに広がっていることを数え、文章を実態へ直したうえで、その 26 ファイルを規則 15 の許可リストとして固定した (ラチェット: 新しい場所へは広がらない、消えた許可は消す)。
- 不透明ハンドルに包み直す案 (RTV / SRV を `TextureHandle` 化して UIRenderer / VfxRenderer を Renderer 層へ移す) は採らなかった。グラフィクス API の差し替えは §1.4 で範囲外のままで、26 ファイルを書き直す利益を測れないため。要るときは規則 15 の許可リストが「どこから手を付けるか」の一覧になる。
