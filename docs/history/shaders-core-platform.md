# シェーダ・Core・Platform の経緯
コードのコメントから移した経緯。コードには今の事実と罠だけを残している。

## assets/shaders/acoustic_common.hlsli — 残光の SRV 席 (t13 / Forward t8)
- (M65e) Deferred 光パスの t13 は SSR の予約席 (統合契約 予約 2) だったが、SSR (M56d) が光パスの**出力**を読む別パスになったので空いていた。M65e がここを取ったのは、gbSrvs / nullSrvs の本数 (当時 [16]) が 1 つも変わらないため — 本数を増やすと M57d/e が 3 回踏んだ「SRV 剥がし忘れ」の的が増える。
- (M65e) Forward 側は t8 を足して本数が 7 → 8 に増えた。null を張り直す側も 8 にした (剥がし忘れると次フレームまで生き残る、M57e の罠)。
- (2026-09-12「描画だけ円」) 見通しビットを Deferred t16 / Forward t9 に足し、Deferred 17 本 / Forward 9 本になった (DeferredPath 側の経緯は renderer.md)。

## assets/shaders/acoustic_common.hlsli — 波スロット数と albedo 混合の閾値
- (2026-09-14) MYE_ACOUSTIC_WAVE_SLOTS を 16 → 32 に上げた。R32_UINT のマスクなので 32 が上限。
- albedo 混合の閾値を 0.55〜0.80 にしていたときは、音源の真下 1m 未満にしか色が乗らず、音響デモで変化が 648 px しか無かった。今の閾値 (amp 0.3 の忍び足で「1.1m 以内 / 3m から先」) はこれを受けたもの。

## assets/shaders/common.hlsli — 局所影の 1 本化 (ResolveLocalShadows)
- (M54c / M54d) Deferred にライトごとの影ループを直書きしていた。M54e で経路が 4 つに増えるので 1 本に畳んだ (面選択や enabled 判定の漏れがコンパイルを通り、絵の食い違いにしか出ないため)。
- (M54c) enabled == 0 で全要素が厳密に 1.0 = 乗算が恒等になることが、受入基準「機能 off で直前コミットの PNG とビット一致」の根拠だった。テクスチャ引数を ApplyLighting に持ち込まない設計にしたので、当時の Forward 3 本 (forward_lit / forward_lit_instanced / forward_skinned) は 1 文字も変えずに済んだ。その後 Forward 3 本も ResolveLocalShadows を呼ぶようになり、影なしオーバーロードを呼ぶのは forward_terrain だけになった。
- (M54d) M17 の単一シャドウマップ用 SampleShadowPCF を削除した。M38d の CSM 化で呼び出しが消えてから 5 マイルストーン誰も呼んでおらず、SampleShadowAtlas / SampleShadowCSM と 3 つ目の「ほぼ同じ 3x3 PCF」が並ぶと、どれを直せばよいか読み手に分からなくなるため。

## assets/shaders/common.hlsli — LightSample / FogFactor
- (M63d) 距離減衰とスポットの式は ApplyLighting のループに直書きされていて、パーティクルのライティングが同じ式を手写しする形になっていた。片方だけ直すと「メッシュと粒子で光の届き方が違う」が静かに起きるので LightSample へ抽出した。out 引数 2 本なのは抽出前の代入順序 (= ビット) を保つため。
- (M57追補) 粒子用に係数だけを返す FogFactor を足したとき、ApplyFog は 1 文字も変えなかった (全 lit シェーダが通るので、1 ULP 動くと当時の golden 14 枚が全部動く)。ApplyFog との式の一本化は見送ったまま。

## assets/shaders/deferred_light.hlsl / skybox.hlsl — グリッドより奥の解析フォグ
- (M57e) 背景や空に ApplyFog が掛かる挙動は M29d 以来一度も無かった。フロクセルでそこへ足すと froxel off の絵まで動かしたくなり、空は濃霧のとき丸ごとフォグ色に潰れるので、M57e はフロクセル区間ぶんの段を消すだけにした。

## assets/shaders/forward_terrain.hlsl — PerFrame のオフセットの穴
- (M54e / M57e) M54e は forward_terrain の PerFrame を切り詰めたまま残したため、M57e でフロクセルを後ろに足すとオフセットが丸ごとずれる穴になっていた。

## assets/shaders/deferred_terrain.hlsl — RT4 に 0 を書く
- (統合 1) 地形の PS が SV_Target4 を書かずに済ませる穴を実際に踏みかけた。

## assets/shaders/froxel_clear.cs.hlsl — M57a で何を測ったか
- (M57a) ClearUnorderedAccessViewFloat でも同じクリアはできるが、注入と積分が**同じスレッド割り** (XY タイル + Z 列) で走るかをここで先に確定させたかった。フロクセルのコストはセル数がそのまま効くので、割り方の実測を設計の入力にした。M57a の成果物は「空の CS を 921,600 セルにディスパッチしたときの WARP の壁時計」。

## assets/shaders/froxel_inject.cs.hlsl — 平行光を注入しない理由
- (M57b) 太陽の大気散乱は当時 common.hlsli の ApplyFog (距離フォグ + M43a の太陽インスキャッタ) と postfx_godray_* が担当しており、グリッドへ素直に足すと同じ現象が 3 回計上される。役割分担は M57d で決めることにして、M57b は「局所ライトだけをフロクセルに載せる」= 既存の霧と重ならない範囲に限定した。分担の結論は deferred_light.hlsl の「大気散乱」の表。

## assets/shaders/particle_billboard.hlsli — CPU / GPU の共有点
- (M42追補) alpha ソートのキーの式を CPU と GPU に手写ししていて、片方だけ直す事故を実際に踏んだ (ParticleAlphaSortViewZ へ寄せて決着)。四隅の回転を共有ヘッダにしたのは同じ形を避けるため。
- (M42c → M63c) タイル UV の式は M42c から CPU 経路と GPU 経路の PS へ手写しされていた。M63c のコマ間補間で写しが 4 箇所になるので SampleFlipTile へ寄せた。
- (M63b) 実測 (WARP、M63b 時点) では伸びの領域は画素一致し、golden 間の差 217→221 画素は M63a からある回転部の差のまま — EvalParticleStretch はずれを増やしていなかった。

## assets/shaders/particle_gpu_common.hlsli / particle_render_gpu.hlsl — GPU バックエンドの取りこぼし
- (M42追補まで) GpuParticleCB に中間キーの枠が 1 つも無く、GPU バックエンドは多点グラデーションの中間キーを丸ごと無視して begin→end の 2 点線形だけで色を作っていた。
- (M57e) GPU 描画の CB にフォグとフロクセルが 1 行も無かった (M57e のやり残し)。加算合成は背景の減衰を受けないので、周囲が霞むほど GPU 粒子だけがくっきり残り、GPU に切り替えると粒子だけ霧が抜けていた。M57追補で CPU 版と同じ順序 (フォグ → フロクセル → ソフトフェード) を入れた。
- (M63e) sim CS は M42e 以来、深度衝突の式を手写ししていた。M63e で ParticleClipToUv / ReflectWithFriction へ寄せ、thickness の 0.0f 固定を撤廃し、gCollParams.w の予約枠を摩擦へ回した。

## assets/shaders/particle_light.hlsli — 粒子の受光
- (M63c まで) 粒子は完全 unlit で、点光源の隣でも影の中でも同じ色で光っていた。M63d で受光を入れた。

## assets/shaders/rt_refl_restir_spatial.cs.hlsl / rt_restir_cb.hlsli — ReSTIR の実測
- (M67f) 初版は spatial の結果を reservoir へ書き戻していた。近傍の履歴が自画素の履歴に混ざり、(a) M の重いクラス (Prop) のサンプルが 1 フレームあたり半径ぶんずつ拡散して 40 フレームで画面の 94% を占拠 (実測 9988 → 40432 px、平均輝度 +8.4%)、(b) 採用サンプルの乗り換えがフリッカーになった。書き戻しを断った。
- (round 1 実測) 半径を受け側の α に比例して縮めなかったときは、粗さ 0.10 で -5.2% の暗化 / フリッカー 5 倍。タップ回転をフレームで回したときはフリッカー 2 倍。これで M67f はタップ回転のフレーム項を外し、M67h で gRsFrameIndex の枠は未使用になった。
- 候補を 1 つも採れない画素 (補間法線が視線の裏へ回ったシルエット際) は --render-demo の frame 3 で 950 テクセルあった。1spp をそのまま通す理由。

## assets/shaders/vfx_sprite.hlsl — VFX のフォグ
- (M32c → M57追補) M32c の VFX フォグは ApplyFog の手書き劣化コピーで、M43a のハイトフォグと太陽インスキャッタを持っていなかった = 同じシーンでメッシュと VFX の霧の濃さが食い違っていた。M57追補で forward_lit と同じ ApplyFog へ寄せ、距離も「VS で計算 + 線形補間」から PS の毎ピクセル計算に変えた。

## src/Engine/Core/Asset/AssetKeyResolver.h / Components.h — サブアセット ID と地形のパス
- (M51j) モデル由来のサブアセット ID が正規化絶対パスのハッシュだったせいで、シーンをコミットできなくなった。TerrainComponent がアセットを相対パス文字列で持つのはこの穴を避けるため。
- (M74 以前) 接頭辞が正規化した絶対パスそのものだったので、シーン JSON に保存したサブアセット ID がチェックアウト先に依存した。clone 先が違う 2 台で、互いが置いたモデルがログも無く描画から消えた (三校のステージで踏んだ)。M74a で .meta の GUID 由来に直した (ADR-019)。

## src/Engine/Core/Ecs/Components.cpp — IsEntityActive が祖先を見る理由
- (M64a → M64b) M64a まで自エンティティしか見ていなかった。ドッグフーディングで実際に踏んだ: 車に乗っているあいだプレイヤーを親ごと止めたのに、体の箱が地面に立ったままだった。祖先を辿る形は PhysicsSystem の車輪→剛体探索、Parts::RaycastParts の root 判定で既に使っていた。

## src/Engine/Core/Ecs/Components.cpp / Components.h — フィールドのまとめ確保
- (M61a / M63a) 後続サブが消費するフィールドを最初のサブでまとめて確保した。5 サブに分けて足すと sizeof が 5 回変わり、snapshot 版 bump と golden .rep 再記録が 5 回要るため (M63a で snapshot 版は v7)。
- (M65a) 音響 5 コンポーネント (TypeId 45〜49) を、M65f までしか使わないフィールドも含めて 1 コミットで確保した (途中のサブで足すと snapshot 版が 5 回上がる)。
- (M68a) AcousticAudio も M68b でしか読まない残響と波の欄まで確保した (後から足すと Inspector のレイアウトとシーン JSON が 2 度動く)。
- (M60a) Joint はリミット / モータ / 破断 (M60c/d) の分まで先に切った (M59a1 で確立した「スキーマを先に切る」流儀) が、それはリミット/モータ/破断しか見ておらず、restRotation (M60b) が漏れた (申し送り M60b-1)。
- (M18 追補 / M65h 追補) 既存の型へ末尾フィールドを足して生バイトが変わり、kSimSnapshotVersion を上げた (M65h 追補で v11、M18 追補で v16)。

## src/Engine/Core/Ecs/Components.cpp — M60' の Cloth / SoftBody の TypeId
- M60' は 45=Cloth / 46=SoftBody を予約していたが、M65a の音響 5 本 (45〜49) が先に取ったので 50/51 へ、M68a が 50 = AcousticAudio を取ったので 51/52 へ繰り下げた (M60'h/k はどちらも未登録なのでデータは壊れていない。plans\supple-weaving-loom.md の予約表も同時に書き換えた)。その後 WaveSound (51) と M75 の UI コンポーネント群 (52〜) が先に埋めることになり、見込みは 62/63 になった。

## src/Engine/Core/Ecs/Components.h — Joint の接触除外 / Skybox の cubemap
- (M60g2 まで) 繋がったペアの接触を外す手段が無く、隣り合う骨などのコライダーを見た目より縮める幾何の逃げで凌いでいた。M60j で disableCollision (直接繋がった 1 ペアだけ) を足した。
- dogfooding #8 に cubemap 未実装とあったが、M38b で実装済みだった (記述が古かった)。

## src/Engine/Core/Ecs/Components.h — 音響コンポーネント (M65 / M68 / 三校)
- (M65a) AcousticVolume を「1 個も無ければ音響システムは何もしない」存在ゲートにしたのは、既存シーンのハッシュと golden を 1 ビットも動かさないため。根拠を「1 コンポーネントが場そのものの有無を決める」形に集約した。
- (M65b/c) AcousticEmitter はスクリプトから v11 の SetComponentField で書けるので、ABI は 1 スロットも足していない。
- (M65h 追補) 残光の 3 フィールドと footstepGain は三校の企画書から来た調整口。glowKeepPerTick = 企画 §3-5「残光がどれだけ残るかが難易度そのもの」、glowIntensity = 企画 §12 (全体照明の対)、footstepGain = 企画 §3-2 (走り = 大きく遠く / しゃがみ = 小さく近く を床材と独立に表現する)。
- (M65h 追補、三校) glowAlbedoMix を足したのは、加算の距離色 (青〜白) だけだと暗闇で面の色が一切出ず、床材の境目が読めなかったため。弱い (遠い / 古い) 残光を常に距離色のままにしてあるのは、企画 §3-4「材質は踏むか光を置くまで分からない」を遠くで崩さないため。0 のとき lerp の重みは厳密に 0。
- (2026-09-13、三校) glowDecayEveryTicks を足した。glowKeepPerTick は既定 0.995 の時点で 200 未満のセルが既に 1 tick 1 段なので、減衰率では寿命を伸ばす余地が無い。想定用途は「データ取得の大音波が描いた施設を数秒だけ長く残す」。
- (2026-09-13、三校) AcousticListener の hearAgents / ignoreSource。配ってから反応を打ち消す案は採らなかった。同じ tick に届いた別の音 (「大きいほうが勝つ」で負けたプレイヤーの足音など) を握り潰したまま消えてしまうため。
- (M65f) lastHeardPos が「曲がり角の側」を指す性質は、企画 6-3「敵は音のした場所へ向かう」がそのまま角の回り込みになる、という形で使っている。AgentBrain の alertTicks = 企画 6-3 の「波が止まる」、memoryTicks = 企画 6-4、emitEveryTicks の「警戒中は出さない」= 企画 6-3。
- (M65f、計画 判断 7) AgentBrain の遷移表を .json 資産にしなかった。状態数が固定で、資産化すると版・ローダ・エディタ窓が全部ついてくるのに得るものが無いため。3 種目の敵が要求されたら AnimatorController の型で再検討する。LightSeeker が新しい「光」概念を作らず既存の LightComponent を使うのも同じ判断。
- (M68a) AcousticAudio を NoHash にしたことで、調整値を耳で詰めるのにビルドもリプレイの録り直しも要らない、という運用になった。probeMaxRing を削ってもコストがほぼ変わらないのは、箱がグリッドでクリップされ、既定ボリュームでは常にグリッド全体になるため。
- (M68b、spec 変更履歴 #10 / S23) openSmall を 0.2 → 0.30。デモの間取りの実測 (roomProbeM = 6): 横廊下 東端 0.287 / 中央 0.357 / 西端 0.496、縦廊下 0.404・0.529、部屋 A 隅 0.468 / 中央 0.668、部屋 B 戸口 0.607 / 中央 0.800。廊下の西端 (0.50) が部屋 A の隅 (0.47) より開いて見える。0.2 では廊下西端も縦廊下も部屋 A と同じ響きになり、0.30 なら 廊下 0.00〜0.24 / 部屋 A 0.26〜0.83 / 部屋 B 0.67〜1.00 と割れる。
- (M68b、spec 変更履歴 #7) openLarge を 0.6 → 0.8。部屋 A (8x6m) の実測が 0.33〜0.62 で、0.6 だと部屋 A が上端に張り付いて部屋 B と響きが区別できなかった。
- (M68b) roomSmoothTicks を gain/lpf の 6 tick と別にした。reverb APO のパラメータ更新は |Δt| > 0.01 でしか撃たない設計で、6 tick では速すぎる。
- waveVolumeExp を足した理由。波の振幅は sim の値 (敵の耳に届く値) で、歩き 1.0 / しゃがみ 0.6 の差は線形音量だと約 -4 dB にしか聞こえない。2.0 なら -9 dB になり「忍び足が静か」が耳で分かる。足切りをカーブ前の線形振幅で判定するのは、意味が「波が小さすぎる」だから。
- (M65a) AcousticVolume がセル数を整数で持ち、範囲 (half extent) を dim*cellSize/2 の導出値にしているのは、逆にすると float -> int の丸めがグリッド形状そのものになり、丸めが 1 変わるだけで波の到達セルが全部ずれるため (設計の正本は AcousticGrid.h)。
- (M68a / M68b) 既定値の由来。probeMaxRing 96 セル = 48m はデモの最長経路 (部屋 A の隅 → 部屋 B の奥 ≈ 40m) を包む値。minWaveVolume 0.10 は「呼吸 0.07 は鳴らず carpet 0.12 は鳴る」位置。waveRolloff に逆二乗 (2) を選ぶと、EnergyAt (エネルギー) に XAudio2 の volume (振幅 = √エネルギー) の減衰が重なり、10m で -52dB = 無音になる。
- (ImpactSynth 計画) WaveSound は「瓶が割れた / 割れないで音だけ変える」をスクリプトから書けるようにするためのもの。付ける対象は石 / 瓶 / 敵の声 / データコア。

## src/Engine/Core/Jobs/JobSystem.cpp — ParallelRanges のフィールド書き込み
- 以前はフィールドを素の書き込みにしていて、drain 中のワーカーが破棄済みの fn_ を読んで落ちていた。

## src/Engine/Platform/Input.h / Input.cpp — ゲーム面の記録形式
- (M70b) EngineLoop が uilayout::CanvasSize を解いて渡し (InputCanvas)、CaptureSnapshot がキャンバス座標へ正規化した UI キャンバス 4 値を記録していた。M75c でキャンバスが複数になると倍率がキャンバスごとに違い「正規化済みの座標 1 個」は記録できないので、M75b で換算前のゲーム面 px と面の寸法の記録へ変え、換算を sim 側の uilayout::CanvasOfInput / SurfaceToCanvas に寄せた。
- (M75b) 既定キャンバスでのキャンバス座標は M70b の mouseCanvasX と同ビット — どちらも float(mouseX) を同じ CanvasSize(面).scale で割るだけ (UISelfTest が 960x540 / 1600x900 などで memcmp する)。面が未確定のときの値も M70b の退化扱い (CanvasSize(0,0) の scale 1 で割る) と同じになる。
- InputSnapshot のサイズは M64a で 64 → 72、M70b で 72 → 88、M75b で 88 → 112 (ゲーム面 + 文字キュー)。そのたびに kReplayFileVersion / kSimSnapshotVersion / kNetProtoVersion を同時に上げた。

## src/Engine/Platform/InputActionsSelfTest.cpp — 合成入力の偏り
- 不合格だった旧実装は `(h & 15) - 7` の非対称な範囲で、平均がちょうど +0.5 だった。

## src/Engine/Platform/Net/UdpSocket.h — IPv6
- 2 人 P2P に限定したので、IPv6 は M53 送りにした (計画で「見送り」)。

## assets/shaders/acoustic_common.hlsli — 式の置き場所と色の決め方
- (M65e) 残光を読む式をこのヘッダ 1 本に置いたのは、消費者が 5 本 (deferred_light / forward_lit / forward_lit_instanced / forward_skinned / forward_terrain) あり、5 箇所に同じ式を書くと「片方だけ直して床だけ光り方が違う」が必ず起きるため。common.hlsli に置かなかったのは、あちらが「register 宣言を持たない」契約だから (ここも同じ契約を守り、テクスチャとサンプラは引数で受け取る)。
- (M65e) register(tN) を #define の連結で組み立てているのは、「#define と register(t13) が両方ある」形だと同じファイルの中で食い違えるため。C++ 側との照合が check_rules で機械化されているのに、HLSL 内で割れたら意味が無い。
- (M65e) 格納側が sqrt を 2 回 (ガンマ 1/4) なので、復号は 4 乗ちょうど。AcousticSample の push = 0.75 * cellSize は「隣の開セルの中心へ確実に届き、かつ 2 セル先までは行かない」距離。
- (M65d の判断) 音色 (tone 0..3) をボリュームに入れなかったのは 1 セル 1 バイトで強さしか持てないため (v1 の境界)。企画 §3-5 の「記憶の地図」は、どのくらい前にどのくらい近くで鳴ったかが読めればよく、材質の別はデバッグ線 (AcousticDebugDraw) とリスナーの鏡 (lastTone) が持っている。
- (2026-09-12「描画だけ円」) 残光ボリュームの等距離面はチャンファ距離の性質で八角形になり、半径が方位で 8〜10% ずれる。sim はそのままに絵だけ真円にした。円の明るさを残光と同じ式 (逆二乗 → ガンマ 1/4 の符号化値) にしたので、円の内側では残光の値とほぼ一致する。
- (2026-09-12) 円の減衰を keep^age の指数関数にしていたときは、残光が消えた後も円が薄く残り、部屋全体が持ち上がった (実測)。残光の減衰は uint8 の切り捨て乗算なので、keep 0.995 なら v <= 200 から先は毎 tick ちょうど 1 ずつ減る線形の尾になる (255 → 0 が 227 tick)。
- (三校) albedo を混ぜる帯を足した理由。加算の距離色だけだと暗闇では面の元の色が 0 なので床材の色が一切出ず、「床の色が分からず、床材の境目 = 足音の変わり目が読めない」になった。遠い / 古い残光を常に距離色のままにしたのは企画 §3-4「材質は踏むか光を置くまで分からない」を遠くで崩さないため。近くだけ色が乗るのは §3-3「呼吸で直下の床材だけは分かる」とも噛み合う。
- kAcousticAlbedoGain = 2 の由来。床材の albedo は 0.2〜0.6 程度で、そのままだと距離色 (白 ≒ 0.9) より暗く沈んで「色は分かるが形が見えない」になる。
- AcousticRadiance の明るさに t*t (= sqrt(エネルギー)) を使うのは中間を取ったため。エネルギーそのもの (逆二乗) だと数メートル先で真っ黒になり「波が壁を描く」が消える。符号化値そのもの (エネルギーの 1/4 乗) だと平坦すぎて音源の位置が読めない。
- (M65e) 残光を足す位置をフォグより前にした理由。残光は面から出ていく放射なので、霧が掛かる側に居るのが正しい。フォグの後ろに足すと、霧の向こうの壁だけが素の明るさで光って奥行きが死ぬ。サンプラは IBL 用の LINEAR/CLAMP を流用し 1 つも増やしていない (統合契約 予約 2)。

## assets/shaders/common.hlsli — register 宣言を持たない契約 / 深度と速度
- (M55a) LinearizeDepth を逆行列ではなく near/far だけで解く形にしたので、深度 SRV さえあれば DoF / ソフトパーティクル / SSR / GPU 粒子の深度衝突のどのパスからでも呼べる。
- common.hlsli は ddx/ddy を使う PerturbNormal を含むが cs_5_0 でも通る。D3DCompile が未使用関数を検証前に落とすため (fxc /T cs_5_0 /Ges /O3 で確認。deferred_gbuffer.hlsl の VSMain も同じ理由で通っている)。
- (M55c) ComputeVelocityUv で curClip だけジッタを引き戻すのは、curClip がラスタライズと同じジッタ込みの proj で作られているため (同じ行列でないとピクセル中心とずれる)。

## assets/shaders/common.hlsli — シャドウアトラスと CSM
- (M54c) ShadowTile を StructuredBuffer ではなく CB に置いたのは、SRV スロットを 1 本しか取れなかったため (統合契約 予約 2)。
- (M54d) CubeFaceIndex は絶対値最大の軸を選ぶのでちょうど 90 度の境界で切れる。面 VP 側は 90 度より僅かに広く (タイル境界に PCF 用の余白を 2 テクセル) 焼いてあるので、境界画素の 3x3 タップがタイル外へ出てクランプされることがない (RenderSystem.cpp の ComputePointLightFaceVP)。
- (M54c) SampleShadowAtlas のタップをタイル内側 1.5 テクセルへ寄せると、3x3 の中心が枠のきわに来ても隣のライトの深度を舐めない。w <= 0 を通すと「ライトの真後ろだけ影が抜ける」形で壊れる。
- (M54e) ResolveLocalShadows が tiles を値渡しの配列で受けるのは ApplyLighting の lights[MAX_LIGHTS] と同じ流儀。HLSL の関数は必ずインライン展開されるので、cbuffer 配列の動的添字にそのまま落ちる。
- (M38d) CSM は範囲ベースのカスケード選択なので view 深度の受け渡しが要らない (splits はデバッグ用に CB へ残している)。カスケード数の照合は M55a で規則 9 に登録した。

## assets/shaders/common.hlsli — 反射プローブ (M56f)
- ReflProbe の箱を軸平行 (v1) にしたのは、回転を持たせると視差補正が箱のローカル空間への往復になり、CPU ミラー (RenderTypes.h) との一致を保つ手間が跳ね上がるため。
- 視差補正をしないと、箱の中を歩いたときに映り込みが動かない (無限遠のキューブマップと同じ挙動になる)。
- ReflProbeDir の 0 除算よけ。R の成分がちょうど 0 (軸に平行な反射) のとき (面 - posW)/0 が numerator の符号次第で ±inf / NaN になり、NaN が 1 つ混ざると min の結果ごと壊れる。

## assets/shaders/common.hlsli — ハイブリッド合成 (M46f / M46h)
- GI の出力を albedo を掛けない demodulated 入射放射輝度 (M46c の規約) にしたので、IBL irradiance / 定数アンビエントとちょうど同じ位置に代入できる。反射の出力は IBL のプリフィルタ済み放射輝度と同次元 (M46h の規約) なので、roughness で IBL へ smoothstep フォールバックしても段差が出ない。
- (M46h) 撃たなかった画素の反射バッファは 0 なので、重みが 0 になるしきい値と rt_refl.cs.hlsl のカットオフには同じ値を使っている。

## assets/shaders/rt_refl.cs.hlsl — 撃たない閾値とトレース 1 回の理由
- (M46h) roughness > gRfMaxRoughness でレイを撃たないのは、GGX ローブが広がるほど 1spp の分散が跳ね上がる一方、プリフィルタ IBL との見た目の差は縮むため。
- (M67d) トレースを off/on の分岐の中でそれぞれ呼ぶ形にしたときは、BVH トラバーサルが 2 度インライン展開されてスタック (indexable temp) が倍になり、fxc が X4714 (レジスタ超過、性能低下) を出して off 経路の性能まで落ちた (実測)。RtTraceRadianceLod は RtTraceRadianceFirstHit を呼ぶだけのラッパなので、直接呼んでも返る放射輝度はビット単位で同じ。
- (M67e、ユーザー判断 U5) 時間再利用を別ディスパッチにしなかった。近傍を読まないので同期が要らず、reservoir を SRV と UAV で同時に張らずに済む。
- (M67e、ユーザー判断 U4) 前フレームの受け側ワールド座標 (rpos) を持ち、厳密な Jacobian を使う。rpos の配線が壊れると J が範囲外に落ちて M が 1 から伸びなくなる。
- (M67e) reservoir を触る計算の解像度を b3 の gRsOutSize に寄せたのは、出所が 2 つ (b2 の gRfOutSize と同じ値を C++ が詰める) あると「片方だけ直して temporal と spatial の座標がずれる」ため。
- (受け入れ条件 A5) p̂ を撃った L ではなく保存した xs から復元した方向で評価するのは、レイ原点を法線方向へ eps ずらしているぶん両者が数 % 違う pdf を与えるため。揃えないと再利用ゼロ (M=1) でも絵が 1spp から数 % ずれる。

## assets/shaders/rt_restir_common.hlsli — 式の根拠
- VNDF の pdf は Heitz 2018 の可視法線分布 D_vis(h) に半ベクトル → 反射方向のヤコビアン 1/(4 (v·h)) を掛けたもの。半球で積分すると 1 ではなく「1 − 下半球へ抜けた分」になる (alpha=0.36 で約 0.885)。VNDF は半ベクトル側で正規化されており、反射後に地平線の下へ回った分は pdf の定義域から外れる。
- テクスチャへ書き戻すのを wSum ではなく W にしたのは、統合の式 (RtReservoirMerge) を教科書形 `p̂ * W * M * J` のままにするため。
- (spec §4.2) 候補から外したものを M に数えない理由。教科書の biased 変種は p̂=0 でも M を足すが、それだと W = wSum/(M·p̂) が縮んで暗化する。粗さ 0.10 の鏡面 (α=0.01、ローブ幅 ≈ 1°) では半径 8px の候補の大半が p̂ ≈ 0 なので、鏡面パッチが目に見えて暗くなる。数えない側の偏りは「わずかに明るい / 分散が減らない」= 鏡面のディテールを守る向き。
- jMax を関数内の定数ではなく CB (gRsJacobianMax) から渡すのは、定数にすると temporal だけ緩めることができないため。
- RtRestirResolve で scale を先に求めるのは、(Ls*wSum)/(M*lum) の順だと丸めが 2 回入って 1 ulp ずれうるため。
- (M67f) 空間再利用の半径を α で縮める理由。p̂ (VNDF pdf) のローブ幅は α に比例するので、滑らかな面ほど円板を小さくしないと「ローブの外のタップが増えるだけ」になり、暗化とフリッカーを増やす (実測は「ReSTIR の実測」の節)。
- 空の reservoir の cls を 4 (Default) ではなく -1 にしたのは、デバッグ表示で「何も入っていない画素」と「クラス 4 の物体」が同じ灰色になるのを避けるため。

## assets/shaders/rt_refl_restir_spatial.cs.hlsl / rt_restir_cb.hlsli — 配管の判断 (M67d / M67f)
- b3 の宣言を rt_restir_cb.hlsli の 1 か所に置いたのは、2 本のシェーダに写経すると「片方だけ並びを直して CB が丸ごとずれる」= 絵は出るが再利用パラメータが全部でたらめ、という壊れ方をするため (M58d の terrain_common.hlsli と同じ理由)。
- (M67f) クラス上書きをシェーダ側でも適用するのは、時間再利用の履歴が最大 32 フレーム分生き残るため。CPU 側だけだと「スライダを動かしてから効き始めるまで数十フレーム掛かる」= UI が壊れて見える。
- (M67f) 候補のクラスの半径でも縛る例。中心が Prop (半径 12px) でも、その円板の中に Hero (半径 2px) が映っている画素があれば 2px より遠くへは運ばない。候補側の半径にも同じ α 係数を掛けるのは、中心と候補で尺度が違うと「中心の実効半径では届く距離なのに候補の生半径で弾かれる」がまだらに起きるため。
- (M67f) reservoir を書き戻さないので、spatial 側の RtRestirClampM は出力に効かない。残しているのは、書き戻しを復活させた瞬間に GPU と CPU ミラーの M が食い違うのを避けるため (spec §4.2「統合後は cls_sel の上限まで」)。
- 候補の受け側ワールド座標を G-Buffer から引き直さず組 B の rpos から取るのは、rt_refl がその画素の G-Buffer P をそのまま書いたものなので一致が保証されるため。

## assets/shaders/rt_common.hlsli — envOnLastHit
- (M46h) 反射はラスタのスペキュラ環境項を丸ごと置き換えるので、映り込んだ面の明るさがラスタで見たときの明るさと揃っていないと、日向を向いていない面が黒く抜ける。拡散 GI (M46c) はラスタの拡散環境項を置き換える側なので、バウンス先にも環境項を足すと同じ光を二重に数える。
- cosine 重点サンプリングで throughput が albedo の積になるのは、BRDF の 1/PI を省いた分と pdf の PI が相殺するため。

## assets/shaders/deferred_light.hlsl — 合成まわりの判断
- (M57e) 背景にもフロクセルを載せた理由。スカイボックスが無いシーン (--render-demo が実例) では clearColor がそのまま地平線の上に出るので、床だけに霧が乗ると水平線に段ができる。
- (M46g) RT 影はカスケード選択も深度バイアスも無いので、継ぎ目・アクネ・ピーターパンが出ない。
- (M46f / M46h) GI と反射の線形補間は、RT を受けない面 (値 0) との境界で最大 1 テクセル分だけ暗い値を拾う。内部解像度 0.5 なら 2 画素幅で、解像度 100% なら消える。
- (M56f) プローブを「グローバル env との差分」で足す形にしたので、Forward と共有している ApplyLighting 系のシグネチャを増やさずに済んだ。結果は「スペキュラ放射輝度を lerp で差し替えた」値とちょうど一致する。
- (M57d) 大気散乱を表現する仕組みが 3 つ (解析フォグ / フロクセル / ゴッドレイ) あり、素直に全部足すと 3 倍になる。受け持ちの表はこのファイルの「大気散乱」の節が正本。

## assets/shaders/forward_terrain.hlsl / deferred_terrain.hlsl / terrain_common.hlsli — 地形の配線 (M58c / M58d)
- (M58d) 地形が t0 (albedo) / t2 (normal) を宣言しないのは、`Material` がテクスチャ 2 枚までで 4 レイヤ x (albedo+normal) = 8 枚が入らないため。レイヤのテクスチャは t20 以降の自前スロットへ逃がした。
- (M58c) Deferred の不透明パスは material->shader を見ない (DeferredPath.cpp が deferred_gbuffer / _skinned / _instanced の 3 種を固定 bind する) ので、地形を「マテリアル」として通そうとしても永久に GBuffer シェーダで描かれる。TerrainPass が直接 bind するのが唯一の道だった。
- (M58c) 地形固有の値を b4 に置いたのは、b1-b3 (PerObject / MaterialParams / ボーンパレット) を張り替えると後段の透明描画が地形の CB を読むため。空いている b4 ならホスト側は 1 バイトも張り直さなくてよい。
- (M58d) terrain_common.hlsli を common.hlsli に置かなかったのは register を 9 個持つため (common は postfx / cs 系が独自のスロット割当で include する)。ibl_common.hlsli / rt_common.hlsli と同じ「用途別の共有ヘッダ」の流儀。
- (M58d) スプラットの重みはクック側 (TerrainAsset::QuantizeSplatWeights) が 1 テクセルの合計を 255 に量子化正規化しているので再正規化は本来不要。それでも掛けているのは、レイヤ数が 4 未満のとき (gTerrainTint[i].a == 0 で殺したチャンネルに重みが残るケース) に地表が暗く痩せるのを防ぐため。
- (M58b) TBN の基準 UV をタイリング前の i.uv にしてよい理由。tiling はスケールでしかなく、PerturbNormal が invmax で規格化するので接空間の向きは変わらない。

## assets/shaders/particle_render.hlsl / particle_render_gpu.hlsl — 両バックエンドの一致
- (M63d) GPU 版のライティングのスロット番号を CPU 版に揃えなかった。揃えようとして CPU 側を動かすと、あちらの t3 剥がしまで巻き込むことになる (froxel::kParticleSrvSlot と kGpuParticleSrvSlot が 3 と 4 で食い違うのと同じ理由)。
- (M57追補) GpuRenderCB のフォグ用フィールドを gSpaceParams.yzw の予約枠に入れなかった。あれは M61g「シミュレーション空間」のブロックで、混ぜると名前が嘘になり、次にローカル空間を拡張する人が .y を空きだと思って踏む。節約できるのも 16 バイトだけ (必要なスカラは 17 本)。
- (M57追補) GPU 版の VSOut に dist を足した。viewZ はビュー空間深度で放射距離ではなく、60° FOV の画面端で ~15% ずれるので、代用すると「同じシーンで CPU 粒子と GPU 粒子の霧の濃さが画面端だけ違う」= 比較モードで真っ先に目に付く食い違いになる。
- (M63d) ライティングと霧の二重計上が起きない論証。フロクセル / ApplyFog が担うのはカメラと粒子の間の媒質の散乱と透過率で、ライティングは粒子自身のアルベド × 入射放射照度。物理量も場所も別物。FroxelCompositeParticle の「加算に inscatter を足さない」守りは、重なった枚数ぶん霧が濃くなるのを防ぐためのもので、粒子の陰影とは無関係。唯一の副作用は、godray が screen-space なので粒子が明るくなればシャフトも強くなること (増幅であって二重計上ではない)。
- (M63d) 粒子単位ライティングで位置に四隅ではなく粒子の中心を使うのは、四隅で測ると板の上に光のグラデーションが乗って「粒子単位」ではなくなるため (点光源に近づくほど顕著に出る)。
- (M63d) VSOut の posW で補間子が 1 本増えたが、粒子単位側は o.color へ畳むので追加はこの 1 本だけ。

## assets/shaders/particle_light.hlsli / particle_gpu_common.hlsli — CB の持ち方
- (M63d) particle_light.hlsli が register 宣言を持つのは、CB (1264B) とライト配列のレイアウトを 2 つのシェーダへ手写しすると、片方だけフィールドを足した瞬間に「GPU 粒子だけ影の位置がずれる」形で壊れるため (M58d が terrain_common.hlsli で cbuffer 宣言を共有へ倒したのと同じ判断)。スロットのマクロに既定値を置かないのは、既定 (t4) のまま GPU 側が include するとフロクセルのボリュームと衝突してエラーも出ずに絵が壊れるため。
- (M63d) ライト配列を GpuParticleCB に入れなかった。エミッタごと tick ごとに上がる CB なので、1KB のライト配列を積むと 100 エミッタで毎フレーム 100KB 増える。
- (M63d) スペキュラを持たないのは、ビルボードには roughness も F0 も無く、Cook-Torrance を通しても意味のある値にならないため (鏡面 IBL も同じ理由)。局所ライトの影も持たない: 局所光のビームはフロクセルが担当済みで、CB を +1.5KB する見返りが薄い。
- (M63a) GPU 側の粒子構造体が 3 float の追加で収まったのは、CPU バックエンドと違い速度 (vel) を VS から直接読めるので、ストレッチ用に別枠を持つ必要が無いため。
- (M63e) ReflectWithFriction の早期 return。t = restitution * (1-0) = restitution なので代数的には一致するが、(v - vn)*t - vn*r と (v - 2vn)*r は演算列が違うので float ではビットが揃わない。

## assets/shaders/particle_sim.cs.hlsl — 深度衝突 (M63e)
- 2 タップ (+1/+1) 固定の法線だと、シルエットの右側/下側に居る粒子が「手前の面 + 奥の背景」で三角形を張ってしまい、法線が視線方向へ倒れて反射が明後日を向いた。軸ごとに同じ面に載っている側を選ぶ 5 タップにして消した。
- 寿命損失は invLife = 1/lifetime で割り戻すので「元の寿命の何割を失うか」になる。1.0 なら life <= lifetime なので必ず 0 以下へ落ち、数行下の dead-list 分岐がそのまま回収する。
- 解析床は任意形状には効かない proxy。スクリーンスペース法は画面外・背面・空ピクセルで必ずすり抜けるので、「粒子が床下へ落ちていく」という一番目立つ破綻だけを水平 1 平面で塞いだ。壁や斜面が要るなら深度衝突しか手が無い。

## assets/shaders/particle_billboard.hlsli — ストレッチの倍率 (M63b)
- 倍率の元を 3D 速度の長さにすると、カメラへ真っ直ぐ飛ぶ粒子が「速いので長く伸びる」のに射影成分は ~0 = atan2 の向きが毎フレーム暴れ、長い線がランダムな向きへ回る。射影長ならその状況が閾値に落ちて stretch=1 になる。
- 機械照合が無いのは、check_rules の $constGroups が「1 ファイル 1 整数」しか比べられないため。

## assets/shaders/froxel_common.hlsli / froxel_inject.cs.hlsl / froxel_temporal.cs.hlsl / froxel_integrate.cs.hlsl — フロクセル
- (M57c) 式を froxel_common.hlsli の 1 本に置いた。同じ式を複数箇所に書くと「片方だけ直して絵が 1 スライスずれる」が必ず起きる。
- (M57b) SliceToViewDepth の max() は、比が正だと分かっていても fxc が pow に X3571 を出すため。ビルド警告には出ず、実行時コンパイルのたびログへ流れる。
- (M57b) 局所ライトのビームに common.hlsli の SampleShadowAtlas をそのまま使ったので、「床には影が落ちているのに霧のビームは素通り」という食い違いが原理的に起きない。自前の影サンプルを書き起こすと、M54d の面選択 (CubeFaceIndex) やタイル外クランプの規則が 2 箇所に散る。
- (M57b) HG 位相関数の x^1.5 を pow で書いたときは、WARP で pow が exp/log の 2 段になり、実測でここだけ 1 割強を占めた。
- (M57b) 高度プロファイルを分岐にしなかったのは、非一様フローを増やしても得るものが無いため (exp は十分安い)。代表点をスライスの境界に置くと 1 スライスぶんの厚みが消え、手前のスライスほど薄いので近景で顕著に出る。
- (M57c) テンポラルが要る理由。注入は 1 セル 1 サンプルしか撃たない。スライス深度をフレーム毎にジッタさせると静止画では 1 サンプルぶんのノイズだが、フレームを跨いで混ぜればスライス方向に多重サンプルしたのと同じになる (TAA とジッタの関係と同じ)。再投影にジッタ込みの行列を使うと、静止したカメラでも毎フレーム半ピクセルぶん履歴がずれる。
- (M57a の制約メモ) RWTexture3D の typed ロードは R32 系限定なので、テンポラルはそもそも同じテクスチャを読み書きできない (出力は ping-pong)。
- (M57c) froxel_temporal と froxel_integrate が同じ CB (FroxelPostCB) を共有するのは、どちらもグリッドの幾何しか要らず、2 本に分けるとアップロードが 2 回になるだけで得が無いため。
- (M57c) 積分をジッタしたセル中心から始めると、一様な霧の全体透過率が e^{-σ_t·(f-n)} にならなくなる。
- (M57追補) 粒子への合成で additive 版だけを切り出さなかった。片方だけをヘルパにすると、次の消費者が alpha 側を手書きして inscatter を足し忘れる (または二重に足す) 余地がそのまま残る。alpha 側はブレンドの SRC_ALPHA が後で a を掛けるので、M32c の「フォグ色へ lerp」とまったく同じ形になる。

## assets/shaders/decal_project.hlsl — 投影の組み方 (M56a / M56b)
- 深度の逆投影が要らないのは、GBuffer RT2 にワールド座標がそのまま入っているため。SSR (M56d) は R16G16B16A16_FLOAT の精度が足りず深度から復元し直す必要があるが、デカールは「箱の中か外か」の判定と UV しか使わないので 16F で十分。
- RT2 / RT4 に SV_Target を宣言しない形にしたのは、D3D の「PS が書かなかった RT の内容は未定義」規則ごと消すため。
- ShaderManager の入力レイアウト構築は SV_ 系を無視するので、頂点バッファを持たないこのシェーダの inputLayout は null になる。

## assets/shaders/ssr_trace.hlsl — 差分合成 (M56d / M56f)
- GBuffer RT2 (R16G16B16A16F のワールド座標) は原点から離れると刻みが粗くなり、鏡像がガタつく。交差判定を深度から復元した位置で行う理由。
- 階層トレースの規則。セルの min-Z より手前のまま境界へ抜けるなら、そのセルには何も無い = 粗い段へ上がって大股に進む。境界より手前で min 面に届くなら、そのセルの中に交差の候補がある = 細かい段へ降りる。
- SsrCellExitT が 0 を返しうるのは、境界のちょうど上に居る場合と軸に平行な光線。

## assets/shaders/rt_temporal.cs.hlsl — 履歴の持ち方 (M46d / M55f)
- 深度を「カメラ距離」で持つのは view 行列を要らなくするため (カメラの向きが変わっても意味が変わらない)。
- (M55f) 物体が 1 フレームでカメラ距離を kRtTemporalDepthThreshold 以上動かすと履歴を捨てる = 尾を引く代わりにノイズへ落ちる。安全側なので v1 はこれで許容した。
- (M46h) 反射の履歴長上限を GI より短くしたのは、鏡面はカメラ運動で反射像が大きく動くので長く積むとラグになるため。

## assets/shaders/rt_shadow.cs.hlsl / rt_shadow_filter.cs.hlsl — RT 影 (M46g)
- シャドウマップと違い「テクセル解像度」「深度バイアス」「カスケード分割」が無いので、アクネ / ピーターパン / カスケード境界の継ぎ目が原理的に発生しない。
- フィルタが分散も履歴も持たず 1 反復で足りるのは、太陽コーンが狭く 1spp のノイズが半影の数画素に限られるため。副作用として影の輪郭がアンチエイリアスされる。分離型にするとタップ数が 25 → 10 に落ちる (フル解像度で撃つので、タップ数がそのまま実測 ms に効く)。

## assets/shaders/skybox.hlsl — スロットの借り方と星空
- (M57e) スカイは不透明と透明の間に入るパスなので、触った SRV が後段へ漏れる。t7 / s2 を自分で張らずホストのものを読むのはこのため。
- (M57e) 空にグリッドより奥の解析フォグを掛けると、濃霧のとき空が丸ごとフォグ色に潰れる。消すのはフロクセル区間ぶんの段 (= 地表と空の食い違い) だけにした。
- (2026-09-14) 手続きの星空を足した。明るさを 6 乗で偏らせるのは実際の夜空の見え方 (暗い星が大半) に寄せるため。色をわずかに暖色〜寒色へ振るのは、真っ白の点が並ぶと人工的に見えるため。地平線へ向かって薄めるのには、地平線際の建物の輪郭を星で浮かせない効果もある。

## assets/shaders/shadow_depth_skinned.hlsl — スキンメッシュの影が 100 倍になる
- 本描画 (forward_skinned / deferred_gbuffer_skinned) は geometry 空間 → world をボーンパレットだけで完結させ、メッシュのエンティティは恒等 transform に固定されている (FbxLoader の P4-5)。このためパレットを掛けない影は world = 恒等のまま生の頂点を描く = FBX の元単位がそのまま world 単位になる。cm 単位で作られた素材 (Mixamo 等。ufbx は cm→m をジオメトリではなくノード鎖へ入れる) では、これが 100 倍の塊として影に出た。

## assets/shaders/ の小さなファイル — 個別の判断
- (vfx_sprite.hlsl、M57追補) 距離を PS で毎ピクセル計算するのは、大きなクアッドの角と中心で霧の量が変わるのが正しく、VS で測った距離の線形補間ではそうならないため。
- (postfx_taa.hlsl、M55d) 履歴を 3x3 近傍の色の箱へ押し込むと、「近傍のどれとも似ていない履歴」= 遮蔽が解けた画素が自動的に捨てられる。
- (hzb_reduce.cs.hlsl、M56c) src/dst の寸法だけで畳み方が決まる書き方にしたので、「コピー専用のシェーダ」も「奇数辺かどうかの分岐」も要らない。
- (particle_sort_lds.cs.hlsl、M42追補) 2 つのモードを 1 つのループ入れ子で書いたのは、分岐の中にバリアを置くと「varying flow control 内の同期」として fxc に蹴られうるため。
- (particle_sort_setup.cs.hlsl) 間接引数バッファに ALLOW_RAW_VIEWS が無いと raw UAV の生成が E_INVALIDARG で落ちることは WARP で実測した。
- (debug_hzb.hlsl / debug_velocity.hlsl) どちらも「本当に書けているか」を人間が目で確かめる口。HZB をバイリニアで引き伸ばすと段の粗さが溶けて分からない。速度の感度を UV の倍率で決めると、解像度が変わるたびに絵の意味が変わってしまう (UV の変位は 1e-3 のオーダー)。
- (rt_debug.cs.hlsl、M46b) 目的は (1) BLAS/TLAS 構築とレイ変換の正しさを目視で確かめること、(2) cs_5_0 ソフトウェアトラバーサルの実コストを測ること。デバッグ 13 は Material → RtInstance の配管が通っているかを絵で確かめる唯一の口。
- (postfx_bright.hlsl) 露出後空間なら gThreshold=1.0 が「表示でほぼ白飛び」という一定の意味を持つ。
- (particle_emit.cs.hlsl、M42追補) invLife を 1/life から作り直すと、life が subframe で lifetime + f*dt へ前倒しされているぶん age 曲線が最大 1 tick 分ずれる。
