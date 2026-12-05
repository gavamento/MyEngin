# 音声・音響・UI・スクリプトホストの経緯
コードのコメントから移した経緯。コードには今の事実と罠だけを残している。

## Audio/AcousticAudioSelfTest.cpp — kSimSnapshotVersion の変遷 (T1)
- (M68a) AcousticAudio は kComponentNoHash なので snapshot の版を上げていない。T1 は版を `==` の値で持ち、他の理由で版が上がるたびに値を追随させてきた (`>=` にすると「AcousticAudio のせいで版が動いていない」という主張が消えるため)。
- (M70b / M70c) InputSnapshot 72 -> 88 と Scene 節の UI 対話状態で 11 -> 13。
- Light.safeRadius の生バイト追加で 13 -> 14。
- (M71a) Scene 節の sceneName 追加で 14 -> 15。ABI v17 GetSceneName がシーン名を sim の分岐材料にしたため。
- (M18 追補) SkinnedMesh の loop / fadeTicks / クロスフェード状態の生バイト追加で 15 -> 16。
- (M75b) InputSnapshot 112 バイト + UI 対話状態のドラッグ欄で 16 -> 18 (17 は欠番)。
- (M65i) AcousticVolume.glowAlbedoMix (残光に面の色) の生バイト追加で 18 -> 19。
- AcousticVolume.glowDecayEveryTicks (残光の間引き) の生バイト追加で 19 -> 20。
- AcousticField::kMaxWaves 16 -> 32 (ACU 節の本数) で 20 -> 21。

## Acoustic/AcousticField.cpp / AgentSystem.cpp — 波の枠 16 -> 32 と敵の声の優先
- (2026-09-14、三校) kMaxWaves を 16 -> 32 に増やした。金属床を走る足音と追跡中の敵 3 体の声で 16 本が埋まり、敵の声が捨てられて「敵の位置が見えない」が起きうるため。同じ日に Emit の agentPriority を足した。敵の声は満杯でも、敵ではない発音元のうち最も古い波を追い出して立てる。kSimSnapshotVersion は 20 -> 21。

## Acoustic/AcousticDebugDraw.h / AcousticDebugDraw.cpp — デバッグ線の位置付けと音色の色
- (M65b) デバッグ線は伝播と同じサブで入れた。M65d で残光ボリュームが GPU に上がるまでは、波が壁を貫通せず角を曲がったことを人間が確かめる手段がこの線しかなかったため。
- (M65b) 音色 0..3 の 4 色は、M65e のライティングでも同じ色を使う予定で、ここを正本にした。実際の残光ボリュームは 1 セル 1 バイトで音色を持たない形になったので、音色の色が出るのはデバッグ線だけになった。
- (M65b -> M65f) 聴者の表示は、M65f でリスナーの鏡 (lastHeardPos) が入るまで十字だけだった。

## Audio/ImpactSynth.cpp / ImpactSynthSelfTest.cpp — 試聴で直したプリセット
- (2026-09-12 試聴) 「全体的に高音」と言われたので、基本周波数を 2/3 前後に下げ、brightness を少し絞り、bodyAmount (低域の胴鳴り) を足した。計画 §9 の初期値より一段暗い。
- (2026-09-12 試聴 2 回目) 三校の 14 本 (assets\audio\impact\*.impact.json) の brightness を 1.0 -> 0.7 にした (「まだ少し高い」)。ダンプ表の kDumpBrightness も同じ値。
- (試聴 3 回目「ガラスの音がおかしい」) Glass は resonanceDecay 14 で 0.3 秒鳴り続け、グラスを弾いた「ピーン」になっていた (純音 3 本だけで hi>4k のノイズが 0)。瓶や板ガラスの衝突は「カツン」なので 45 / noise 0.55 にした。
- (試聴 3 回目) GlassBreak の破片は旧値 (減衰 20-100/s、開始 0-250ms に一様) だと長い純音が 150ms 以降に積み上がり、crack より後のほうが大きい「ピロロロン」になっていた。減衰を 60-250/s にし、開始を r² で crack 側へ寄せ、「シャラ」は別枝の明るいノイズの尾で描くようにした。ImpactSynthSelfTest がこの異常の再発を固定している。
- transient の LPF は最初 1 極 (6 dB/oct) で alpha 0.9 だった。ほぼ白色ノイズで、何を踏んでも「シャッ」になっていたので 2 極 (12 dB/oct) にした。

## UI/UIInteraction.h / UIRenderer.h — 押下判定をエンジンへ移した理由 (M70c)
- (M70b まで) 押下判定は UIRenderer の中にだけあり、ハイライト表示のためだけに計算して捨てていた。ゲーム側で動く経路は、UIElement と同じ矩形をスクリプトにもう一度手書きしてマウス座標と比べる (`UIButtonDemo`) しかなかった。そのため「絵の上でのハイライト」と「ゲームが押したと思う要素」が別々の判定になっていた。
- (M70c) 判定を UIInteractionState (Scene の sim 状態、WorldHash 対象) に移し、描画はそれを読むだけにした。

## UI/UIInteraction.h — ウィジェット用の欄を M75b でまとめて足した理由
- (M75b) changed / pressSurfX,Y / prevSurfX,Y / dragging は、M75f〜h のウィジェットで使い始める欄だった。SimSnapshot / .rep の版の bump を M75b の 1 回にまとめるため、先に全部足した (後から足すと版がもう一度動く)。M75b の時点では changed を立てる者がいなかった (今は UIWidgets.cpp が立てる)。
- (M75b) ドラッグ座標をキャンバス座標で持たなかったのは、M75c でキャンバスが複数になると倍率が要素ごとに違うため。

## UI/UILayout.h / Script/EngineApiTable.cpp — マウス座標の記録 (M70b -> M75b)
- (M70b) EngineLoop が CanvasSize(実寸) を解き、Input::CaptureSnapshot が `float(mouseX) / scale` をキャンバス座標として記録していた (mouseCanvasX)。
- (M75b) 記録をゲーム面 px + 面の寸法に変え、除算を sim 側の CanvasOfInput + SurfaceToCanvas へ移した。式を 1 回の除算のまま保ったので、既定キャンバスでは M70b の記録値と同じビットになる (UISelfTest の (i) が固定)。MouseCanvasPos もこの換算を通る。
- (M70b) MousePos のコメントに「キャンバス座標のマウスは M70c で足す」と書いていた。M70c で MouseCanvasPos (ABI v16) が入った。
- (M70b 以前) BuildSimWorldContext の aspect は sim だけ 1920x1080 固定だった。非 16:9 ではワールド追従 UI の射影が sim (ヒットテスト) と描画で横方向にずれていた。M70b からキャンバス寸法を渡す。
- (M75c) CanvasOfInput の隣に CanvasDesc を取る版を並べる予定だったが、作られていない (CanvasDesc を取るのは CanvasSize)。

## UI/UILayout.h — キャンバスのモード (M75c)
- (M75c) Shrink (max) と Match Width Or Height を足した。Expand の式は M70b から 1 ビットも変えていない (16:9 の golden 4 枚の不変はこの式に掛かっている)。

## UI/UILayout.h / UILayout.cpp / UIRenderer.cpp / UIInteraction.cpp / Script/EngineApiTable.cpp — 新機能を恒等経路で入れた
- M75a (RectTransform / 回転・スケール)、M75c (複数キャンバス)、M75e (Layout Group / ContentSizeFitter)、M75f (Selectable の遷移 / Slider) は、その機能を使わない要素がそれ以前とビット同一になるように恒等ゲートで入れた。xform の無い要素のヒットテストは ResolveVisibleRect と同じ式、Canvas の無い要素は倍率 1.0f、Group / Fitter / Slider の無い要素は RectFromTransform(rt) だけ、ウィジェットの無いシーンの頂点色は el.color の複写。golden と既存シーンの不変はこれに掛かっている。
- (M75a) RectTransform を持たない要素 (スクリプトが UIElement だけ AddComponent した等) は、旧 UIElement と同じ既定値 (左上・pivot 0・160x40) で解く。そのため M75a 以前と同じ絵になる。

## Script/EngineApiTable.cpp — PlaySound の戻り値
- v3 の PlaySound は、以前はキュー index を返していた。tick を跨ぐと別の再生と同じ値になり、停止対象が衝突した。今は tick を跨いで一意なハンドルの下位 31bit を返す。int へ潰すと 2^31 再生目以降でまた衝突しうるので、停止には v8 の StopVoice(uint64) を使う。

## Script/ScriptHost.h — Start 済み記録の型 (M64b)
- (M64b) started_ を unordered_set から std::set に変えた。unordered_set のときは反復順がハッシュ依存なので、snapshot の書き出し側で昇順に整列する約束だった。

## Acoustic/AcousticDebugDraw.h / AcousticDebugDraw.cpp — 境界ワイヤと占有の描き方
- (M65h) bounds (ボリュームの AABB ワイヤ 12 本) は、M65b の申し送り 1「ボリュームの高さが壁より 0.5m 高いだけで波が壁を飛び越える」を目視で防ぐために足した。壁の上端とボリューム上面を見比べるのが最短の検出手段。
- (M65b) 占有は開セルに面している閉セルだけ十字で描く。内部まで全部描くと箱が塗り潰されて壁の形が見えなくなる。出力量の cap (各 24000 本) が無いと 128x32x128 の占有で 1 フレーム 150 万本になり描画側が死ぬ。
- (M65b) 弱い波をアルファではなく暗い色で描くのは、線が消えると「届いていない」と誤読するため。

## Acoustic/AcousticField.h — sim 状態を波スロット表だけにした理由
- (M65a、計画 判断 3) AcousticField は ECS 外の sim 状態の 3 例目 (1 = CpuParticleBackend / 2 = XpbdBackend)。占有・距離場・残光を全部導出値にできたのは、到達エネルギーを整数チャンファ距離の純関数にしたから。伝播中に材質で減衰させるとエネルギーが経路依存になり、セル配列そのものが sim 状態に落ちて snapshot が数 MB になる。だから床材は発音時の振幅と到達上限にだけ効かせている。
- (M65c) kMaxImpactsPerTick = 4 は、積み上がった箱が全スロットを食い潰すのを防ぐための上限。落とした音が 1 tick 遅れて鳴ることは無い (落ちる = 次 tick も接触は続く)。
- (M65a) 満杯の Emit が最古を潰さないのは、潰すと「満杯時にどの波が生き残るか」が到着順に依存し、.rep には現れない形で挙動が変わるため。満杯の発音要求を次 tick へ持ち越さないのも同じ理由 (「いつ鳴るか」が過去の混雑具合に依存する)。
- (M65c) 足音をスクリプトの発音要求と同じ 1 本の道 (pending) に通したのは、別経路にすると片方だけ満杯時の挙動が違う、という非対称なバグが入るため。クールダウンもスロット割当も共有する。
- (M65c) 衝撃音は 1 tick 古い接触を読む。足音と同じ割り切りで、60Hz では知覚できない。支えている重さぶんの力積を差し引くのは、単純な固定閾値だと重い箱が静止しているだけで鳴り続ける (常時音源になる) ため。
- (M65f) Advance が聴者の鏡を波ごとのループで配る理由は 2 つ。(1) バケットの内側は World を知らない (場は ECS を見ない)。(2) Rebuild() はリングを引き直すので、内側で配ると復元のたびに過去の到達が今の tick で再通知される (鏡は snapshot で戻っているのに上書きされる)。企画 §3-1「見えている所と敵に届く所が一致する」は、鏡と残光が同じ dist 配列と同じ EnergyAt から出ていることで保証している。
- (M65d) 残光を波スロット表とは別アクセサにしたのは、sim 状態のつもりで glow_ を畳む事故を型で防ぐため。GPU パーティクルや VfxRenderer のトレイルと同じ扱い。既定ボリューム 64x16x64 (65,536 セル) で 64KB。
- (M65h) ShouldDecayVisual の位相を tick 番号にしたのは、自前のカウンタを持つと snapshot に載せる状態が増え、巻き戻し後に「同じ tick で減る」が崩れるため。
- (M68b) WaveSoundHint を Wave の member にしなかったのは、member を足すと 3 点セット + version bump が要るため。音レーンの付帯情報は並列配列に分けた。

## Acoustic/AcousticField.h / AcousticField.cpp — 「描画だけ円」(2026-09-12)
- (2026-09-12、ユーザー決定「描画だけ円にする」) チャンファ距離 <11,16,19> の等距離面は八角形で、方位によって半径が 8〜10% ずれる (軸方向がぴったり、軸から 24° の方向が最も短い)。sim (敵の耳・到達・残光の形) はそのままにして、絵だけ真円にした。sim を円に近づける案 (5x5x5 のナイト手) は採らなかった。
- 先読み距離場が要る理由。円は八角形の外側に最大 10% はみ出すので、sim が届く前のセルを描いてよいかを知るには先読みが要る。先読みが無いと「届いた所」でマスクして八角形に戻る。明るさの式は残光と同じなので、円の内側では両者がほぼ一致し継ぎ目が出ない。
- 先読みの maxRing を sim の 13/11 倍に広げた。円は到達上限 (ユークリッド) まで描くが、チャンファの到達上限は八角形なので、同じ上限で先読みを止めると見通しビットが八角形で切れて円の縁が階段になった (実測)。
- 見通し判定の閾値 13。自由空間のチャンファは方向 (11,5,3) で最大 sqrt(155) = 12.45 倍 (2D の最悪 12.08 より 3D のほうが大きい) なので、13 は「直線で届いた」の上限 + 4% の余裕。角を曲がった経路 (18% 以上長い) はこれを超える。12.5 にしていたとき、自由空間でも 3D の斜め方向が落ちて円の縁が階段になった (実測)。
- 見通し判定に確定した距離だけを使う理由。先読みの縁の「仮の距離」(まだ短い経路で上書きされていない値) は最大 8 だけ長く、判定を落として円の縁が階段になった (実測)。
- 見通しビットは uint32。kMaxWaves を 32 にしたとき uint16 のままだと slot 16 以降のビットが消える。
- 波面の半径の +0.5。リング r まで進めた直後、残光は軸方向 r セル目まで焼かれている (--acoustic-dump の glow/circle 比較で確認)。円の縁は半セルで立ち上げるので、r セル目の中心が縁の内側に入るようにした。
- kFrontLingerTicks = 240。消えた瞬間に円が止むと、残光の八角形が一瞬だけ透けて見える。

## Acoustic/AcousticField.cpp — 占有の焼き込みと伝播
- (M65a) 存在ゲート (ボリューム 0 件なら占有配列を resize すらしない) が、既存シーンのハッシュと golden を 1 ビットも動かさない根拠。
- (M65a) 動く物 (Rigidbody / CharacterController) を遮蔽に入れると毎 tick 署名が変わって全再ベイクが走り、フレームが丸ごと溶ける。ドアや箱を遮蔽に載せるには「静的ベイク + 動的オーバーレイ」の二層化が要る (計画の「実装しない / できないもの」)。トリガーを遮蔽に入れないのは、「通り抜けられる場所」の目印として置かれるものだから。
- (M65a) シーン構築直後の 1 tick は必ず 2 回焼く。最初の tick では全コライダの WorldMatrix が既定値のまま = 全部が原点に重なった署名になる (実測: --acoustic-demo で 4 セル → 8064 セル)。
- (M65a) BakeOccupancy が Sync と別に候補を集め直しているのは、「焼く条件」と「署名の条件」が将来ずれないようにするため。走査は署名が変わった tick だけなので二度手間の代償は無い。全セル x 全コライダを回すと 52 万 x 数百で即死するので、AABB 内セルだけを形状判定に掛ける。
- (M65d、計画 判断 4) グリッドの形が変わったら残光を捨てる。平行移動すら残光を歪めるだけで、追従グリッドを採らなかったのと同じ理由。
- (三校) glowDecayEveryTicks の上限 16 は「戻し忘れても残光が 1 分強で必ず消える」長さ (255 段 x 16 tick = 68 秒)。これより長く残す用途はゲームの見え方の規則 (企画 §3-5) を壊す。
- (M65b) メモリの見積り (kMaxWaves = 32 の根拠)。局所ボックスは軸ごとに min(2*maxRing+1, dim) セルで、グリッドでクリップされるのが効く。既定ボリューム (64x16x64) なら 1 波 196 KB (uint16 dist + uint8 parentDir = 3 B/セル) → 32 本で 6.3 MB (描画レーンの先読みも同量)。上限が出るので固定本数で持ち、プールも LRU も要らない。
- (M65b) 重くなったときの縮退の順 (絵の劣化が小さい順): (1) ticksPerRing を上げる (2) cellSize 0.5→0.75 (セル数は 1/s^3) (3) kMaxWaves を下げる (4) 26→6 近傍 (波が菱形になるので最後の手段)。
- (M65b) relax で中間セルを見ない (斜めの角抜けを許す) 理由。凸角を 11+11 ではなく 16 で曲がれるので回折らしく見えるうえ、内側ループの IsSolid が 26 回で済む (中間セル判定を入れると最大 74 回 = 伝播の主コストが 3 倍)。代償は「斜め 1 セル厚の壁」が漏れることだが、壁は box で組む前提なのでボクセル化すると必ず軸平行 1 セル厚以上になる (AcousticSelfTest (8b) が固定)。塞ぐ必要が出たら「面隣接の中間セルが 1 つでも開いていること」を条件に足す。
- (M65b)「1 リング = 幅 11」を選んだのは、relax の挿入先が必ず現区間の外になり、処理済みバケットへの書き戻しが構造的に起きないため。
- (三校) LogEmitDrop を足した。「スクリプトは pendingLoudness を書いたのに何も光らず何も鳴らない」の原因は (ボリュームの外 / 26 近傍まで埋まっている / スロット満杯) のどれかで、ログが無いと投擲物の着弾位置を疑って回ることになった。
- (2026-09-14、三校、企画 §6-3「敵は常に自分の位置を告げる」) 敵の声の追い出しの順序は整数 (bornTick, slot) だけで決まり、判定に使う AgentBrain の有無も sim 状態なので決定論は保たれる。
- (M65c) 足音の歩幅を時間 (n tick ごと) で測らないのは、走っても歩いても同じ間隔で鳴って「速く動くほど音を出す」が消えるため。余りを持ち越すのは、切り捨てると速度によって歩幅が伸び縮みするため。
- (M65h、企画 §3-2「走るほど大きい波」) footstepGain を振幅と到達距離の両方に掛けるのは DrainImpacts の ImpactGain と同じ流儀 (大きい音は明るいだけでなく遠くまで届く)。
- (M65c) 衝撃音の結合則を max にしたのは、「金属板の上に落ちた木箱」は金属の音がするのであって平均の音はしないため (摩擦の sqrt 平均や反発の min とは違う)。
- (M76f) RestingImpulse は DrainImpacts の中にあった式 (dynamicMass のラムダを含む) を 1 文字も変えずに関数へ抽出したもの。ModalAudio が同じ式を使うため。
- (2026-09-13、三校) hearAgents は、同じ場所に集まった 2 体が声で追跡を延長し合うのを止めるため。ignoreSource は「一度調べたポンプ」のような慣れた音源用。音源を引くのは到達した聴者だけなので、毎リングの走査には乗らない。
- (M65d) DecayVisual を四捨五入にすると v=255, keep=0.999 が 255 のまま止まって永久に消えない。切り捨てなら keep < 1 で必ず 1 以上減る。

## Acoustic/AcousticGrid.h — チャンファ重みと残光の符号化
- (M65a、計画「実装しない」) 斜めグリッドはセル走査も残光の再アドレスも一気に難しくなるので v1 の範囲外にした。セル (0,0,0) の基準を中心ではなく最小角にしたのは、中心にすると WorldToCell が半セルぶんの加算を毎回背負うため。CellCount が int64 なのは 256^3 = 16.7M の乗算が int32 で溢れないことを型で示すため。
- (M65b) 6 近傍 BFS の等距離面は菱形 (L1)、26 近傍の等コスト BFS は立方体 (L∞) にしかならず、どちらも球から 40% 級に外れて「音の波」に見えない。面 / 辺 / 角に 11 / 16 / 19 を配ると、最適スケールを取ったときの最大相対誤差が 1.6% に収まる (実測は AcousticSelfTest (2))。「16/11 と sqrt(2) を比べて 2.9% ずれている」は誤読で、チャンファ距離は「真の距離の s 倍」の近似であり s は自由に選べる。ChamferToMeters が s = 11 を採ったのは、到達距離 [m] が軸方向でぴったりになるオーサリングの分かりやすさを優先したため。
- (M65b) 物理の float は 1 ulp ずれても剛体が微動するだけだが、伝播は順序比較が 1 ulp ずれると訪問順が入れ替わり、親リンクが変わり、AI が聞く方向が変わる。
- (M65b) EnergyAt の減衰式を SpatialMath.h の RolloffGain と共有したのは、聞こえる音の減衰と見える波の減衰を同じ式にして、実際に鳴らしても絵と音がずれないようにするため。d >= maxD で厳密に 0 を返す性質 (境界でポップしない) もそのまま欲しかった。
- (M65c) kImpactRefImpulse 6.0 は「1.5kg を 1m 落下」で倍率 1.0 に達する値。
- (M65d、企画 §3-1) 残光のガンマ。エネルギーをそのまま線形に uint8 へ落とすと数メートル先で全部 0 になる (EnergyAt は逆二乗なので 5m で 1/100、20m で 1/1600)。「波が部屋の壁を描く」は遠い壁も薄く光ることが前提なので、格納時にガンマ 1/4 を掛けてダイナミックレンジを稼いだ (sRGB テクスチャと同じ発想)。
- (M65d、企画 §3-5) kGlowDecayPerTick 0.995 は「記憶の地図」= 直前に通った道が薄く残っている、の時定数。255 から 0 まで 227 tick (実測)。もっと長い残光が要るなら uint8 をやめる (R16_UNORM) か、減衰を数 tick に 1 回へ間引くしかない — 後者を glowDecayEveryTicks として実装した。
- (M65b) kMaxWaveRing 64 (= 32m) は企画の「金属板は部屋を突き抜ける」が成り立つ長さ。規格上限のグリッド (4M セル) を 64 リングの波 32 本で同時に満たすと 384MB になるが、その構成は伝播コストのほうが先に破綻するので、実務上の上限は cellSize と dim が決めている。
- (M65a) MakeGridDesc が総セル数超過で均等に間引かず false を返すのは、黙って解像度を変えると「シーンによって波の形が違う」に化けるため。

## Acoustic/AcousticNav.h / AcousticNav.cpp — 流れ場
- (M65f、計画 判断 6) NavMesh を作らなかった。音が通れる所は敵も通れる、という一致を「同じ占有配列・同じ距離の重み」から出しているので、「聞こえた場所」と「そこへ行く道」が別のデータ構造に分かれない。別の距離を使うと、聞こえた所へ別の道で来る。
- (M65f) 同じ目標セルの要求は場を共有する。異なる目標はすべて同期的に処理し、要求順や過去の予算消費によって後続の敵を停止させない。
- (2026-09-13、三校 stage2) 「敵は登らない」を足した経緯。グリッドは立体なので、書架や閉じた扉の上の空いた層も「開」になる。音はそこを越えてよいが、敵 (CharacterController) は越えられない。上の層を通る辺を許していたとき、流れ場が障害物を越える道を張り、水平成分だけを受け取った敵が書架の側面を押し続けた (実測: moveInput 3m/s・速度 0 のまま)。落ちるのは重力が運ぶので許した。「音が通れる所は敵も通れる」は同じ層の中ではそのまま成り立つ。登らない規則で辺に向きが付いたので、「各セルから目標まで」の場と「出発点から各セルまで」の場は同じにならない。
- (2026-09-13、三校 stage2) SampleDirection が返す向きを「選んだ隣の向き」から「今の位置から隣のセル中心へ」に変えた。向きをそのまま返すと、斜めに角をかすめて障害物の側面に接した敵が「面へ真っ直ぐ突っ込む向き」を受け取り続け、壁ずりが起きずに固まった (書架の角で自分のセルが閉になり、表の順で逃がした隣から見た -X を返し続けた)。中心へ向かえば粗セルの中心線へ寄るので、面に斜めの成分が残って滑り出る。
- (M65f) 粗占有を「サブセルの過半が開なら開」にした理由。「1 個でも開なら開」だと壁の角が繋がって敵が壁をすり抜け、「全部開でなければ閉」だと 1m 幅の廊下が丸ごと消える。粗グリッドの次元を切り上げにしたのは、切り捨てるとグリッドの端が航法から消えて「壁でもないのに敵が入れない帯」ができるため。
- (M65f) BuildDistance はバケットを先頭で全部 clear しないし、末尾で掃除もしない。数万本の clear を毎 tick 回すのが流れ場のコストの大半になるため。pending は「まだ処理していないエントリ数」そのもので、押し込む距離は必ず maxDist 以下だから、pending == 0 で抜けた時点でどのバケットも空になっている。
- 空中の目標を落とさなかったとき、登らない流れ場では上の層の目標に誰も着けず、NearestReachable の差し替えが毎 tick 走り、ReachedTarget も層違いで永久に偽になった。

## Acoustic/AgentSystem.h / AgentSystem.cpp — 敵の FSM
- (M65f、企画 §6-3) 警戒 = 「止まって黙る」は企画の「波が止まる」の実体。警戒中は自分の波を 1 本も出さないので、プレイヤーからは「敵の位置が急に分からなくなる」= 音を立てた代償が絵として出る。エージェント自身が音を出すのは企画 §6-3「敵も音を立てる」。
- (M65f) 音が光に勝つ理由。音は減衰窓を持つ事象で、光は常在。逆にすると設置光の前を通るたびに音を無視することになる。
- (M65f) 最初の実装は lastHeardTick != 0 を見ておらず、全個体が tick 0 で警戒状態に入っていた (probe で発見)。
- (M65f) 巡回の目標を home に固定すると、home に着いた瞬間に立ち止まって二度と動かず、「巡回」という名前だけが残る。探索を乱数で揺らすのは、まっすぐ往復するとプレイヤーから完全に読めてしまうため (企画 §6-4「調べ終えた場所を覚えている」の裏返し)。
- (M65f) 巡回の再目標づけ間隔と半径を AgentBrain のフィールドにしていないのは、性格づけに使う値ではないから (増やす理由が出たら足す)。ライトをキャッシュしないのは、エージェントが 1 体でも居れば必ず全部見るので得が無いため。平行光を見ないのは、太陽に向かって歩き出すため。
- (三校) 譲り合いの定数。kYieldClearM は三校の敵 (実半径 0.3m) 2 体の Collider が擦れずに並べる横距離。Collider の実寸をここで引かないのは、譲り合いを「位置と意図だけの純関数」に保つため。CC は Collider にしか押し出されず CC 同士の判定は無い (流れ場は他の敵を知らない)。同じ向きへ進む先行者に譲ると列が蛇行する。退く側を位置だけで決めるのは、右が壁で左へ、左へ動いたら右が開いて右へ、の往復を防ぐため。壁際 1 セル未満の余地は粗セル判定では見えないが、その分は CC の壁ずりが吸収する。
- 光のそばまで辿れない (光ごと部屋に立てこもられた) とき探索へ落とすようにした。探索なら周りを歩き、時間切れで帰還する (帰還中にまだ光が見えていれば、また寄ってくる = 入口の前をうろつき続ける)。

## Audio/AcousticAudio.h / AcousticAudio.cpp — 遮蔽・回折と鳴る波 (M68)
- (M68a) Dial の写しを増やした (AdvanceWaveOneRing を再利用しなかった) のは、あちらが sim 状態 (WriteShell = 残光) を巻き込んでいるため。見える波・敵が聞く波・耳に届く音の減衰が同じ距離場から出ている、というのが M65 + M68 の主張。リスナー場はバケットを 0..maxDist まで一気に空にするが、1 リング = 幅 11 の区間を順に処理するだけなので、区間の切れ目を無くしても訪問列は変わらない。
- (M68a) AcousticProbe に別の型を作らず WaveField を流用したのは、別の型にすると比較のために変換が要り、その変換自体がバグの置き場になるため。
- (M68a) kProbeCellBudget 262144 は、既定ボリューム (64x16x64 = 65,536 セル) なら箱がグリッド全体まで広がっても収まる値。効くのは 256^3 級のグリッドだけ。
- (M68a、spec §4.1.2) ShapeAcousticSpatial は spec の署名に field と dTicks の 2 つを足してある。field は「音源セルが壁の中のときの 26 近傍 nudge」に IsSolid が要るため、dTicks は平滑化の半減期が tick 基準だから (Runtime は数千 fps 回る)。probe に AcousticField* を持たせると寿命の罠になるので、引数で受けて依存を見せた。Detour でドップラーを切るのは、仮想位置が角を曲がった瞬間に跳び、そのたびにピッチが飛ぶため。
- (M68a、spec S5) 直線をセル中心間で測る理由。実座標間で測ると、量子化 (両端で最大 √3 セル) と 3D 角のチャンファ (19 < 11√3 = 19.05) のせいで dPath < dLine が普通に起きて「経路は直線より短い」という読めない不変条件になる。Direct に「セル 1 個ぶん + 3%」を含めたのは、含めないと何も遮っていないのにこもるため。
- (M68a、spec S16) 到来方向に最後の 1 歩だけを使う。仮想位置は smoothTicks で平滑化されるので跳びは既に均されるし、1 歩なら「腕の向き」が厳密に書ける。
- (M68a) Bypass で平滑化状態を落とさなかったとき、グリッドに入り直した瞬間に「前回の遮蔽値」から数百 ms かけて戻ってきた。
- (M68b) 回り込み / 遮蔽でリバーブ送りを足すのは、直達が閉じるほど「部屋の響きだけが残る」= 壁の向こうに音源があることの手掛かりになるため (applyLpf がリバーブ送り側の LPF に lpfCoefficient を掛けないのと対)。送りを平滑化しないのは、X3DAudio 側の ReverbLevel と掛け算で毎フレーム書き直され、class の切り替わりは position/gain/lpf の平滑化で既になだらかだから。
- (M68b) LerpReverbParams の端点がずれると「上書きは掛かっているのにプリセットと 1 ビット違う」というテストできない状態が生まれる。mB (Room / RoomHF / Reflections / Reverb) は既に対数域の整数なので、線形に混ぜると dB が線形に動く = 耳には連続に広くなって聞こえる。整数を切り捨てにすると、t を 0→1 へ動かしたときに片側だけ 1 早く動いた。
- (M68b、ユーザー決定 U2) RoomBlend を段階切替にしなかった。廊下と部屋で響きが切り替わると、境目で「カチッ」と鳴って世界が嘘になる。smoothstep にしたのは、線形だと閾値をまたぐ瞬間に速度が不連続に見えるため。下端 >= 上端の指定を段に落とすのは、0 除算を避けるだけでなく「上端を下端まで下げたら常に広い側」が直感に合うため。開放度は廊下 = 0.05 級 / 部屋の真ん中 = 0.5 級に出る。
- (M68b) PendingWaveShot を tick 側で積んでフレーム側で流す理由。kMaxTicksPerFrame = 5 のフレームで 4 tick しか生きない衝撃波を取りこぼさないため。drain をフレーム側に置くのは、その同じフレームで焼き直したリスナー場で整形して鳴らせるから。
- (M68b、spec S2 / S4) rolloff の既定 0 (Logarithmic) と minWaveVolume 0.10 (呼吸 0.07 は鳴らず carpet の足音 0.12 は鳴る) の由来は docs/history/shaders-core-platform.md「Components.h — 音響コンポーネント」に同じ。

## Audio/AudioSourceSystem.h / AudioSourceSystem.cpp — 出力レーンの駆動
- (M45d) 上書き規約を MakeSourcePlay の 1 本に固定したのは、M45d でランタイムとアセット編集に同じ規則を二重実装して「selftest が見ているコードと実際に鳴らしているコードが別物」になった前例があるため。
- (M45e) AudioSystem 側が World を知らないままなのは、ヘッドレス selftest がデバイスもワールドも無しに AudioSystem を構築できる性質を保つため。
- (M68a) SetAcousticField の配線点が EngineLoop の 1 箇所だけなので、AssetPreviewCache が持つ別インスタンスは誰も埋めず、サムネイル用の音が遮蔽されることがない。
- (M68b、A17) 一発再生のキューを early return の後ろで空にしていたとき、記録 / 検証中に積まれた波が溜まり続け、サスペンドが明けた瞬間に数十発が一斉に鳴った (voice 64 本を全部食う)。「鳴らなかった音」は決定論レーンに何の影響も無いので捨てるのが正しい。検証中は 1 フレームで最大 64 tick 回るので、3D 計算も playOnAwake も開けると計算量も発音も暴れる。
- (M45e) 0-tick フレームを省く理由。Runtime は vsync 無効で数千 fps 回るため、開けると X3DAudioCalculate が「音源数 × 数千回/秒」走って CPU を無駄に食う (入力は前フレームと 1 ビットも変わらない)。
- (M68b、spec S12) 部屋の残響の平滑化は roomSmoothTicks (既定 18 = 300ms)。
- (M68b) Play の戻り値を数えていなかったとき、「ログは 51 行出ているのに 1 音も鳴っていない」が緑のまま通った。
- (M76f) ModalSound が acOn を要求しないのは、置いてあるのが「衝突音」であって「聴覚シム」ではないため。cooldown の側テーブルを sorted vector にしたのは、接触音は同時に居る発音元の数が読めないため。
- (M76h) --modal-face-probe の動機。実衝突は常に重力方向 (同じ面) にしか当たらないため、「面で音が変わる」を実測するには合成し直しが要る。幾何の式だけの小さな複製で、BuildModes / MakeModalShotPlay は呼び直すだけ (2 本目を書いていない)。--modal-wav-dump がプール満杯や再生失敗でも書くのは、「音は作れていた」ことの証拠として残すため。
- (M76 sub-10 H、reviewer round 1 指摘 2) 旧 kProbeImpulse はヘッドレス側だけの独自定数で、「4.0 では 6 面すべて BelowMin」の是正がヘッドレス側だけ先に直り、Inspector 側が据え置かれていた。kModalPreviewDefaultImpulse (ModalAudio.h) に一本化した。
- (M76i) MYE_MODAL_PROBE_IMPULSE を足した理由。sub-10 の dBFS×J 較正表は実際の物理バウンドだけでは J の低い側 (0.35〜100 N・s) を作れないため、任意の J を実際の推論結果に対して振れるようにした。CLI フラグにしなかったのは、engine_spec の CLI 表を増やすほどの恒久機能ではないため。
- (M76 sub-10 A) face-probe も CollectModalImpacts と同じ圧縮カーブを通すようにした。

## Audio/AudioSystem.h / AudioSystem.cpp — XAudio2 まわり
- x3daudio.lib は Win10 SDK に存在しない (追加すると LNK1104)。xaudio2.lib 1 本で X3DAudioInitialize / X3DAudioCalculate / CreateAudioReverb / CreateAudioVolumeMeter も供給されることを実測で確認した。
- (M68a) lpfCoefficient を X3DAudio の LPFDirectCoefficient と掛け算にしなかったのは、「音源が正面にあるだけで既定 1.0 未満」の環境で二重に暗くなるため。リバーブ送り側の LPF に掛けないのは、遮蔽された音の「回り込んだ残響」はむしろ残ってほしいから (壁の向こうの部屋鳴りが手掛かりになる)。
- (M68b) I3DL2 パラメータの写しを memcpy にしなかったのは、SDK 側にフィールドが 1 本増えたら静かにずれるため。POD にしたことで、実際に鳴らして耳で確かめるしかない補間を「純関数 + 固定テスト」に落とせた。
- (M68b) リバーブの上書きがプリセット index に触らないので、上書きを止めれば選んだプリセットへ即座に戻り、ホットリロードでバスグラフを作り直しても BuildBusGraph 末尾の ApplyReverbParams が上書き側を再適用する。分岐する場所を増やすと「歩いていると時々プリセットに戻る」形で壊れる。
- (M45d) メーターは 6500fps では同じ処理済みブロックを何度も読むので、実時間の減衰を掛けないとバーが固まる / 暴れる。入力の無いサブミックスは APO が回らず GetEffectParameters が前の値を返し続ける。
- (M45e) ドライバスのチャンネル幅の根拠は x3daudio.h:273 (行列は最終ミックスのチャンネル数前提)。ProcessingStage の割り当ては深さ 0 だけの構成でも成立する。

## Audio/ImpactSynth.h / ImpactSynth.cpp — 設計の線引き
- (計画 §27) Deep-Modal / FEM / ニューラル / リアルタイム FFT は ImpactSynth ではやらず、物理精度より聴感を優先して値を詰めた。モーダル経路は M76a で ModalSynth.h として別に入った (engine_spec §10.7)。
- brightness (耳用の倍率) は「全体的に高い / こもる」を .impact.json 1 行で直すための摘み。上限 1.3 は「倍率 2 を掛けた Glass がまだ動く」ため。bodyAmount は、transient + 共鳴だけだと硬い床が「チッ」になり全体が高く聞こえるので、足や石の質量が床を押す低い成分を別枝で足したもの。
- 乱数列を params.seed だけで決める (kind を混ぜない) のは、「同じ seed で kind だけ違う」も描く成分が違うので当然別の音になり、再現手順が 1 行で書けるため。
- (計画 §16) ピーク正規化で材質ごとの音量差を残さないのは、残すと「静かな材質ほど量子化ノイズが多い」になるため。

## Audio/ModalAudio.h / ModalAudio.cpp — 圧縮カーブとモーダル衝突の抽出 (M76f / M76i / M76j)
- (M76i) 圧縮カーブ C(J) と p = 0.5 の根拠、p = 0.18 を撤回した経緯、demo の質量を直した後の実測値は ADR-020 決定 10 が正本。コードのコメントには式と「p を demo に決めさせない」だけを残した。
- (M76i) 圧縮カーブの基準を新設せず acoustic::kImpactRefImpulse (= 6.0) を流用したのは、「倍率 1.0 に達する力積」として既に AcousticGrid.h に文書化済みの定数があり、基準を 2 つ作らないため。
- (M76h -> M76i) kModalPreviewDefaultImpulse を ModalAudio.h の共有定数にしたのは、Inspector の面打ちプレビューと --modal-face-probe が別々に値を持っていて、片方だけ動く事故があったため。15.0 は「4 N・s では 6 面すべて BelowMin になった」実測を踏まえた値 (ADR-020 にも記載)。
- (M76f) ModalOnCooldown を AudioSourceSystem::Update から純関数として切り出したのは、デバイス無しの selftest から直接叩くため。
- (M76j) ResolveModalMesh の規則 3 を足す前は、FBX / glTF のルート (MeshRenderer 無し) に付けた ModalSound が規則 1〜2 で空になり、接触が無言で捨てられていた (ADR-020 決定 13)。規則 2 は M76i 以前と合成 ID までバイト一致する。
- (M76j) CollectModalImpacts で ResolveModalMesh を擦り判定の後に置いた。解決は子孫の走査を伴い、載っているだけの接触は毎 tick 来るため。どちらも return するだけの独立な早期脱出なので、順序を入れ替えても push される impact は同じ。
- (M76i) ModalSoundComponent を 1 つも持たないシーンで索引表の構築と sort を省くようにした (opt-in 機能の費用を払わせない)。AcousticField::DrainImpacts が同じ tick に同型の索引表を作るので、衝突そのもののコストは変わらない。判定は ForEachArchetype のクエリキャッシュ経由なので軽い。
- MakeModalShotPlay で参照材質 (mat == null) のとき hdr.refDensity / refAlpha / refBeta を渡すのは、ModalPostParams 自身の既定値 (1000 / 0 / 0) が単体テスト用のプレースホルダだから。

## Audio/ModalSynth.h / ModalSynth.cpp — 純関数に保つ理由と合成の軽さ
- (M76a) BuildModes に PhysMat ではなく値だけ (ModalPostParams) を渡すのは、デバイスもワールドも無しの純関数のまま selftest から直接叩くため。手順 1-7 の順序を変えると、聴感だけでなくスケール則の相対誤差検査 (selftest) が壊れる。
- 2 次再帰共振器にしたのは、sin / cos をサンプルごとに呼ばないため (32 本 × 最大 2 秒でも軽い)。
- mask 閾値を 0 / 1 のわずか内側へ寄せる丸めは、どちらへ丸めても聴感に影響しない範囲。

## Audio/MusicMath.h / MusicStream.h / MusicStream.cpp — BGM ストリーミング (M45f)
- リングを 4 × 0.2 秒 = 0.8 秒にしたのは、メインスレッドが実際に止まる場面 (C++ スクリプトの MSBuild リビルド、シーンロード) を跨いでも音を途切れさせないため。これがワーカースレッドを 1 本持つ理由でもある。XAUDIO2_MAX_QUEUED_BUFFERS は 64 なので 4 枚は余裕がある。
- クロスフェードを等パワー (cos / sin) にしたのは、線形補間だと互いに無相関な 2 曲が中間で約 -3dB へこみ、「谷」として聞こえるため。ゲインを毎フレーム掛け足す実装だと 6500fps で丸め誤差が積もり、フェード長そのものが変わる (絶対経過時間で進める理由)。
- ogg を圧縮のままメモリに置くのは、展開後の PCM が 10 倍前後に膨らむため (5MB の ogg -> 50MB の PCM)。wav はファイルハンドルを開いたまま必要なフレームだけ seek + read する。ヘッダ走査の先読み 64KB は LIST / INFO 付きの wav でも実用上十分で、本体を読まないので数百 MB でも即座に開く。
- stb_vorbis のアリーナは、stb_vorbis.c:930 の temp_alloc が alloc_buffer の無いときに alloca へ落ちることへの対策。setup ぶんも同じアリーナから取るので、チャンネル数やブロックサイズによっては 1MB を超える (そのときだけ alloca 経路へ戻す)。
- MusicStreamer のコンストラクタ / デストラクタの定義を .cpp に置くのは、Slot が不完全型のままヘッダで = default すると unique_ptr の削除子が実体化できずコンパイルが通らないため。
- Play の最初のリング充填だけメインスレッドでデコードする。0.8 秒ぶんで数 ms 程度。

## Audio/SoundAsset.h / SoundAsset.cpp — 解決規則を 1 本にした理由 (M45c〜M45g)
- (M45d) ランタイムとアセット編集に同じ解決規則を二重実装して、「テストが見ているコードと鳴らしているコードが別物」になった前例がある。ResolveSoundKey を 1 本にし、drain と selftest が同じ関数を見るようにした。
- (M45c) 生クリップへのフォールバックは、M19 からある PlaySound("beep") を黙って無音にしないために残してある。
- (M45d) MakePlayDesc がバス名を audio 側に問うのは、バスが .mixer.json のデータになり、静的な既定 4 バスではなく実際に張られているグラフで引く必要があるため。
- (M45f) BGM を PCM 全展開しないのは、数分の曲を展開すると数十 MB になりストリーミングの意味が無くなるため。BGM のバリエーションを先頭固定にしたのは、毎回抽選する意味が無いため。
- 試聴を「先頭バリエーション・揺らぎ無し」で固定したのは、押すたびに音が変わるとパラメータを詰めている最中に何を聴いているのか分からなくなるため。2 つ目の BGM アセットを続けて試聴すると、そのままクロスフェードが聴ける。

## Audio/SpatialMath.h — 距離カーブの点の取り方とドップラーの速度推定 (M45e)
- 1/d 系のカーブは対数距離で見ると直線なので、等比刻みなら少ない点数でも誤差が小さい。均等刻みだと minD/maxD が小さいとき (例 1m/50m = 0.02) に近距離の急降下が最初の 1 区間へ丸ごと潰れ、近くの音の減衰が黙って線形になる。
- Logarithmic の素の値は maxD でも minD/maxD > 0 のままなので、d >= maxD を明示的に 0 にしている。
- ドップラーの速度を tick 差分で取るのは、sim が 60Hz でしか進まないのに Runtime は vsync 無効で数千 fps 回るため。tick 差分なら 60fps でも 6500fps でも同じ値が出て、1 フレームで複数 tick 進む追いつきフレームでも正しい。テレポート (SetLocalPosition / Instantiate / LoadScene) の判定を入れないと、その度にピッチが飛ぶ。

## Audio/StbVorbisImpl.cpp — 警告の抑止
- push(0) だけでは足りず C4701 / C4703 / C4702 を明示 disable しているのは、Debug で stb_vorbis.c:4758 の C4701 が push(0) を貫通した実測があるため (コード生成器が出す警告は push(0) で黙らない)。

## Modal/CpuModalBackend.h / CpuModalBackend.cpp — スレッド分割と GEMM の決定論 (M76e / M76e2)
- (M76e2) jobs::System().ParallelRanges を使わなかった理由。ParallelRanges は「同期呼び出しなので常に高々 1 バッチ」の実装で、共有の batch_ / cursor_ を「呼び出し元は 1 つだけ」という前提のまま mutex で保護している (JobSystem.cpp の DrainChunks)。Deep-Modal の推論は ModalSoundLibrary の焼きワーカー上で走る一方、メインスレッドの TransformSystem::Update / RenderSystem も毎 tick / フレーム ParallelRanges を呼ぶ。cursor_ はバッチをまたいで単調増加するだけで、どのバッチの chunk かは base / last の範囲でしか区別しないので、2 つの呼び出し元が同時に batch_ を上書きすると片方の chunk をもう片方が横取りする形で壊れる。
- (M76e2) ParallelSpan は呼び出しのたびにスレッドを使い捨てる。生成コストは使い捨てベンチマークの実測で ~0.08ms / スレッド。Infer() 1 回あたり数十回呼んでも合計は数 ms で、秒未満の推論時間に対して無視できる。呼出スレッドも先頭チャンクを担当するのは、作るスレッドを 1 本減らせるうえ、nThreads == 1 に丸まった場合との経路差を小さくできるため。
- (M76e2 round 1 -> round 2) 「K 次元を割らない」だけでは GEMM の決定論に不十分だった。GemmBiasAddAvx2Range は 8 列ブロックを FMA (1 回丸め) で処理し、8 に満たない端数だけをスカラー (乗算 -> 加算の 2 回丸め) へ回す。align = 1 のままだとチャンク幅 ceil(total / nThreads) が 8 の倍数とは限らず、「どの列が AVX2 でどの列が端数か」がスレッド数ごとに変わった。実測では T=4 と T=3 / 5 で .msfm が不一致、T=4 と T=2 / 8 は N が 8 の倍数なので偶然一致した (2 冪のスレッド数だけを検査すると原理的に検出できない)。chunk を align の倍数に切り上げれば境界は必ず align の倍数になり、最後のチャンクに残る端数は total mod align 個で、どの nThreads でも同じ絶対 index に落ちる。
- (M76e -> M76e2) Conv3dRaw / ConvTranspose3dRaw の useAvx2 / maxThreads の既定値 (false, 0) は、M76e 時点 (単一スレッド・SIMD 無し) と完全に同じ計算順になるようにしてある。GemmBiasAddScalarRange を [0, n) で呼べば M76e の GemmBiasAdd と 1 命令も違わず、im2col も row を昇順に辿る限り元の 4 重ループと出現順が同じ。
- 4x4 ブロック化は「どの順で足すか」ではなく「何度メモリを読み直すか」を変えるだけなので、/fp:precise でも結果は変わらない。AVX2 版は 4 本 + b のロード 1 本 = 5 レジスタで、16 本ある YMM に収まる。ReLU / Add は max / add が 1 回の演算で丸めも 1 回なので、SIMD でも IEEE754 上は等価。
- AVX2 検出で XCR0 まで見るのは、CPU が AVX2 に対応していても OS が無効化している構成 (古い仮想化層など) を弾くため。
- ConvTranspose3d の重みの反転並べ替えは O(cin*cout*k^3) で、同じ k^3 要素を N = outD*outH*outW 回読む GEMM 本体に比べて無視できるので、並列化もキャッシュもしていない。
- ForceScalar / ThreadCountOverride を環境変数 (MYE_MODAL_FORCE_SCALAR / MYE_MODAL_THREADS) で受けるのは、計測専用で結果の意味を変えない値なので CLI フラグも project_settings.json の永続化も増やさないと判断したため。ModalSoundLibrary はこの 2 つを配線していない。

## Modal/DmNet.h / ModalTypes.h / ModalFeatureMap.h — 2 言語の定数と物理レイアウト (M76c / M76e)
- (M76e2) kDmNetMaxParamCount を check_rules.ps1 の $constGroups に登録した。食い違うと「Python が通した .dmnet を C++ が拒否する」型の静かな破綻になるため。
- DmNetFile が重み / バイアスを複製せず bytes を直接指すのは、フルサイズのネットは重みだけで数 MB あり、Prepare のたびに複製したくないため。
- .dmnet / .msfm をフィールド単位で読み書きする (struct を memcpy しない) のは、Material の暗黙パディングの罠と同じ理由。
- ModalCellFeature が float で持つのは、「特徴の意味」と「ディスク上の圧縮形式 (fp16)」を分離するため。BuildModes 自身はフォーマット変換をしない。
- (M76h) refSizeL を 0.3 -> 0.6 へ改訂した (帯域内モードが増える方向の実測込みの判断。ADR-020 決定 7 と layout.py のコメント)。
- logAmpMin と logAmpMax が同値のままだと amp が常に定数になる。実データは export.py が統計から決めた非退化値を書く。

## Modal/ModalSoundLibrary.h / ModalSoundLibrary.cpp — .msfm 表の flush と焼きの再利用 (M76e / M76i)
- (M76i) UpdateTableEntry が焼くたびに SaveTable していた頃は、1 モデルが N 個のサブメッシュを持つと表全体 (N 枚ぶん) を N 回書き直す O(N^2) のディスク I/O になっていた。実測では最終 15.1 MB の表に対し累積 約 1.09 GB。dirty だけ立ててまとめて書く形 (FlushDirtyTables) に改めた。
- (M76i) flush 点が Shutdown() / Clear() / --modal-bake の 3 箇所だけだと、長時間の Editor セッション中の異常終了で溜まった焼き結果が全部消える。かといって「N 件たまったら全部の dirty テーブルを flush」だと、複数モデルを同時に焼いているときに無関係なモデルまで巻き込んで書き直す (元の O(n^2) の縮小再生産)。srcPath ごとにカウンタを持ち、そのモデルの表だけを flush する形にした。
- (M76e) BakeSync が .msfm の表の命中を見ていなかった時期があり、--modal-bake の「2 回目は全部 cached」が成立せず毎回焼き直していた (実測で発覚)。Request() と同じ TryLoadFromTable を通すようにした。
- ReloadModel() がワーカーの手持ちジョブが尽きるまで待つのは、CPU 実装が「Prepare で変換した重みを Infer が読むだけ」の単純な設計で、二重バッファ等を持たないため。呼ばれるのは .dmnet のホットリロード時だけなので、数百 ms 級の主スレッド待ちは許容した。
- (M76j) ModalMeshRef::Single は ID もキーも M76i 以前とバイト一致する (既存の .msfm を焼き直させないため)。合成の登録名を GatherGeometry が先頭パーツの GUID 接頭辞から作るのは、Audio 層がメッシュの登録名を知らないため。"guid://<16hex>" の接頭辞を流用すれば SourcePathForSubAssetKey がそのモデルファイルへ引けるので、表の形式は変えていない。

## Modal/Voxelizer.h / Voxelizer.cpp — グリッドの割り方 (M76b)
- (M76b round 1 -> round 2) 最初は AABB の最長辺を奇数 29 で割り、origin = center - 16h としていた。これだと AABB 中心が必ず voxel 境界 (16.0) に乗り、中心対称な薄い特徴が常に隣接 2 行に割れることが実測で判明した。偶数 28 で割り、オフセットも半 voxel ずらす (16.5) 形に直した。
- flood-fill の最終的な visited 集合は「pad から 6-連結で届くか」だけで決まるので、スタック / キューのどちらでも、どの順で push しても結果は同じになる。固定順にしているのは読み手のため。

## Script/EngineApiTable.h / EngineApiTable.cpp — 出力レーンの要求値と共有バッファ
- (M64a) CursorLockState.escapeReleased が無いと、「毎 tick SetCursorMode(1) を書くゲーム」が Escape を握り潰し、エディタで Play 中にマウスを取り返せなくなる。
- ScriptAudioEvent を POD にしたのは、毎 tick clear() されるので std::string を含めるとヒープが暴れるため (M19 の再生イベントを v8 でタグ付きに拡張した形)。
- (M59k) contacts を「tick 番号の比較」ではなく「ポインタの有無」で表したのは、巻き戻し先の tick 番号がたまたま一致する経路を構造的に消すため。他の共有バッファは SetSharedServices で 1 回配線するだけだが、これだけ TickRunner が毎 tick 繋ぎ直す。
- (M70b) UiCanvasOf がライブのウィンドウ実寸を読まないのは、UIElement が kComponentNoHash なので「窓の大きさで当たり判定が変わるのに replay もワールドハッシュも緑」になるため (Input.h の InputSnapshot 解説)。M75b で uilayout::CanvasOfInput に一本化した。
- (M70c) フォーカスの正本が UIInteractionState へ移ったので、UIElement.focused をスクリプトが直接書いても次の tick で戻る。旧スロットを UISetFocused への委譲にして意味を保った。UIHitTest も M70c で uiinteract::HitTest 1 本になった (エンジン内の対話評価とスクリプトからの問い合わせが別の規則だと「押せた場所」が 2 種類できる)。
- (M70d) 汎用フィールドアクセスの NoHash ゲートを Get / Set で非対称にした。読みは恒久的に閉じる (そこから 1 bit でも sim へ読むとリプレイが壊れる) が、書きは通す。書き手は決定論レーンで、値はハッシュに載らず、NoHash コンポーネントも SimSnapshot のカラムとして巻き戻る。根拠の全文は EngineAPI.h の v11 節。
- (M70c、dogfooding #16) LoadGame は保存時のシーンへ必ず飛ぶので、「タイトルでハイスコアだけ読む」ができなかった。LoadPersist (v16) を足した。
- (M75b) MouseCanvasPos は既定キャンバスでは float(px) / scale の 1 回の除算になる (UISelfTest が固定)。
- PlayEffect を tick 末のキューに積むのは、Prefab::Instantiate が内部で構造変更を確定するためイテレーション中に呼べないから。EngineLoop が ApplyStructuralChanges の直前に drain する。

## Script/ScriptKeys.h / ScriptHost.cpp — Start 済みキーと DLL リロード
- (M64a まで) Start 済みの記録をエンティティ ID だけで持っていた。同じエンティティに 2 つ目のスクリプトを付けると、1 つ目が入れたキーで弾かれて 2 つ目の Start() が一度も呼ばれなかった。Update / LateUpdate は無条件に回るので、「初期化だけ静かに効かない」という一番追いにくい形で出た。
- (M64b) 修正は最初 C++ 側にだけ入り、C# 側にはエンティティだけで引くコピーが残っていた (1 エンティティの 2 本目の C# スクリプトの Start が呼ばれなかった)。MakeScriptStartedKey を両ホスト共有の 1 本にした。
- (M70d) FieldDescFromScriptField の永続コピーは SchemaComponents.cpp の _strdup と同じ扱い。スクリプト型は小規模なので解放しない。マクロ側の既定値 0/0 がそのまま「範囲未指定」になるので変換は要らない。Inspector は組込みもスキーマもスクリプトも同じ DrawField を通るので、FieldDesc へ渡すだけで日本語名とスライダが出る。
- 新 DLL から消えた型の construct を外すとき、null の型は ConstructComponent がゼロで埋める。ロジックが無いので既定値に意味は無く、型が戻れば再バインドのループが construct も戻す。

## Acoustic/AcousticSelfTest.cpp — 各節が固定しているものの背景
- (M65b) (8b)「軸平行な 1 セル厚の壁は漏らさない」は企画 §3-1「壁を貫通しない」の本体。斜めの角抜けを許しているので「斜め 1 セル厚の壁」は理屈のうえでは漏れるが、壁は box で組む前提 (ボクセル化すると必ず軸平行で 1 セル以上の厚みになる) なので起きない。塞ぐなら「斜め移動は面隣接の中間セルが 1 つでも開いていること」を relax の条件に足す。
- (M65c) (13) の床材テストが出荷している .physmat.json をそのまま読むのは、守りたいのが式ではなく「企画 3-4 の表どおりの資産が入っていること」だから。音色 4 種すべてに使い道があることも見ている (M65e の色分けの被覆が空にならないように)。
- (M65f) (22) の「警戒中は 1 波も出さない」は企画 §6-3 の中核。
- (三校) 譲り合いのテストは、ソリッド Collider を併用した敵どうしの正面衝突が永久に止まる実害から来た規則を固定している。
- (2026-09-13、三校) 「腰高の障害物の上を通らない」「慣れた音源 (ignoreSource)」「残光の間引き」の 3 節は三校対応で足した。(10) の敵の声の追い出しは 2026-09-14。
- (M65e → M65i) 残光の混ぜ具合 (glowAlbedoMix) を運ぶ CB の z 席は、M65e で予約のまま空いていた席。

## Audio/AcousticAudioSelfTest.cpp — spec の参照
- (M68a、spec S8) T9 のクラス列 (Occluded -> Detour -> Direct) は、実機ログでは --synth-input が部屋 A から出ないので撮れない。
- (M68b) T13 = spec S2、T18 = spec A17、T19 = spec S4 に対応する。T2 は Dial を 3 本目まで写したことの代償として置いた (写し間違いはここでしか捕まらない)。
- (M68b) T16 で中点の検査に合成値を使うのは、実プリセットだと Room が両方 -1000 で等しく、整数の混ぜ方を検査できないため。

## Audio/AudioSelfTest.cpp — デコーダの被覆
- (M45a) IEEE float32 の WAV は M19 の実装が無言で弾いていた形式。
- (M45a) OGG は selftest に fixture を持たない。M45a 時点では実ファイル 1 本を一時ハーネスで通し、1ch / 48kHz / 0.35s / peak 4474 = 無音でないことを実測した。以後は M45f (BGM ストリーミング) の実機検証で担保している。

## Audio/ImpactSynthSelfTest.cpp — 試聴用ダンプ表
- (2026-09-12 試聴) ダンプ表の値は三校 (Shadow_Sound) の assets\audio\impact\*.impact.json 14 本と同じ。kDumpBrightness 0.7 は「1.0 だとまだ少し高く聞こえる」で下げた値。(3) の GlassBreak の検査は試聴 3 回目の異常 (破片が crack より後で大きくなる) の再発を固定している。

## Audio/ModalAudioSelfTest.cpp / Modal/ModalSelfTest.cpp — M76 のレビュー経緯
- (M76 sub-10 A) ModalAudioSelfTest の (1) と (9) は、k に生の excessImpulse ではなく圧縮カーブ C(J) を通すようにした変更を固定している。(9) の checkpoint J は spec §5 #24 (kImpactMinImpulse 直上から --modal-demo の桁まで)。
- (M76b round 2) Voxelizer の規約を h = L/28, origin = center-16.5h (spec §4.1) に訂正した。これでメッシュの AABB 中心が voxel 境界に乗らなくなり、(2) の薄板は「ちょうど 1 個」、(4)(5) の cell は "7|8" ではなく (15, 8, 8) に一意に決まるようになった。
- (M76 sub-05) 畳み込みの参照実装のテストデータに PCG32 を使わなかったのは、生成される値そのものに意味が無く、非対称で再現可能な数列であれば足りるため。
- (M76 reviewer round 1 指摘 4) 帯域中心の「ドリフト検知」(ModalSynthSelfTest) は MelBandCenters() と同じ式を同じファイルに書き写して比べるだけで、C++ ⇄ Python の食い違いを検出できていなかった。fixture の .dmnet はロードしていたのに bandCenterHz を一度も見ていなかったので、ModalSelfTest (12) に照合を足した。
- (M76e2 = sub-09) AVX2 対応機でも SetForceScalar(true) でスカラー経路を selftest から通す。
- (M76 sub-09 round 2) スレッド数の検査に 3 / 5 を入れた経緯。GEMM のリダクション (K 次元) をスレッドで割らないだけでは不十分だった (round 1 の見逃し)。2 冪のスレッド数だけだとチャンク境界が常に 8 に揃い、原理的にバグを踏まない。CLI レベル (--modal-bake を MYE_MODAL_THREADS=1/3/4/5 で焼いて .msfm を比較) は手動で別途確認済み。
- (M76 sub-05/06) ModalSelfTest.h の「推論バックエンドや ModalSoundLibrary のテストは後で積み増す」という予告は、実際に積んだので現在形に書き換えた。

## UI/UILayout.h — キャンバスの解き方の詳細 (M70b / M75a / M75c)
- (M51e) UIRenderer (描画) / UIFocusNav / UIHitTest の 3 者が同じ関数で矩形を解く形にしたのは、「描画とヒットテストのズレ」を構造的に断つため。複合ウィジェット (HP バー等) は、追従オブジェクトに背景 UIElement を直付けし、子の UI 専用エンティティを space=1 でぶら下げて組む (親矩形基準なので一緒に追従する)。
- (M70b) モデルは Unity (Canvas Scaler の Scale With Screen Size / Screen Match Mode = Expand) と UE5 (UMG の DPI スケーリング) に合わせた。s が min なのでキャンバス寸法はアスペクト比だけの関数になり、16:9 なら 960x540 でも 1600x900 でも 4K でもキャンバスは厳密に 1920x1080 = 既存の golden も CI も動かない。可変になるのは非 16:9 のときだけ。
- (M70b) キャンバス寸法を int に丸めたのは Resolve* の引数型を変えないため (UISelfTest の 40 検査が全書き換えになるのを避けた)。丸めの誤差は最大 0.5 px で、描画とヒットテストは同じ整数を通るので両者がズレることは無い。損をするのは「右端 / 下端の 0.5 px にだけ UI が届かない (または半 px はみ出す)」ことだけで、非 16:9 かつ端数が出る解像度 (1366x768 → canvas 1920.94x1080) でしか効かない。
- (M75c) 明示キャンバスを「既定キャンバスを仮想の画面として」解く形にした根拠。3 モードとも s は画面寸法の 1 次同次式なので、実画面から直接解いた s_c と「既定キャンバスで解いた s' × 既定の s」は数学的に一致する。こうすると sim 側 (HitTest / FocusNav / ABI) は既定キャンバス座標だけを共通語にでき、Resolve* の引数も変わらない (実 px は描画側が最後に既定の scale を掛けるだけ)。
- (M75b) CanvasOfInput を 1 本にしたのは、面の寸法 → キャンバスの式を読み手ごとに書くと「0 なら基準解像度」の倒し方が 1 箇所だけ食い違うため。M70b の読み手の「canvasW == 0 なら kCanvasRefW」と同じ答えになる。
- (M75a) AnchorPreset が旧シーンの矩形を 1 ビットも動かさない根拠。旧式 AnchorOrigin は base.x + {0, base.w*0.5f, base.w} だったので、0 / 0.5 / 1 を掛けても同じ float になる (0*w = 0、0.5f*w、1*w = w)。RectFromTransform も、一致アンカー・pivot 0 では w = 0 + sizeDelta*scale、x = (base.x + base.w*a) + pos*scale - 0 で旧式と恒等演算 (+0 / *1 / -0) しか違わない。
- (M75a) FromLegacyRect でルート要素を basis=0 にしたのは Unity 風の既定 (親基準) に寄せるため。結果は同じキャンバスで、後で親の下へ動かしたときに付いてくる。

## UI/UILayout.cpp — UI ノード判定と決定論の ln / exp
- (M75a) RectTransform だけの空ノード (Unity の「空の RectTransform」= グループ用コンテナ) も階層の基準になれるようにした。(M75c) UICanvas だけのノードも UI ノードに含めた。含めないと、RectTransform を付け忘れた Canvas の子が Canvas を読み飛ばして既定キャンバスへ落ちる。
- (M75c) DetLn / DetExp の精度は 1e-15 程度で、セルフテストが std::pow と 1e-6 以内で照合する。UCRT の log / pow は CPU の命令セット (FMA3 の有無) で経路が変わり、2 台で最後の ULP が揃う保証が無い。
- (M51e) IsUiOnlyEntity。全エンティティは基本アーキタイプ (Name / LocalTransform / WorldMatrix / Hierarchy) を持つので「Transform の有無」では判定できない。最初の実装はそれで判定し、全 screen UI がワールド追従に落ちて全滅した。
- (M75a) 許容集合を型名の列挙から kComponentUiAux フラグに変えた。UI コンポーネントを足すたびに 1 行足し忘れると、screen UI が丸ごとワールド追従に落ちて消えるため。
- (M75c) Canvas を持つ要素が常にキャンバス全面になるのは、Unity の Canvas の RectTransform が駆動されて編集できないのと同じ扱い。(M75f) Slider の fillRect / handleRect のアンカーは、Unity は RectTransform へ書き込むが、ここでは Layout Group と同じく書かずに解決時に導く。

## UI/UIInteraction.h / UIInteraction.cpp — 状態として持つ理由と Unity との差
- (M70c) adoptedAuthored。エンジンがフォーカスの正本になり毎 tick ミラーを上書きするので、これが無いと「シーンで focused=1 と書いた要素」が起動直後に消える。毎 tick 拾い直す作りにはできない (ユーザーがフォーカスを外した次の tick に勝手に戻る)。拾ったかどうかで以後の挙動が変わるので、ハッシュとスナップショットに載せた。
- (M70c) clicked は次の tick の頭で必ず消える派生値だが、スクリプトはその tick 中にしか読めないので状態として持つ。
- (M75b) prevSurfX/Y を前 tick の入力 (prevIn) から読まずに状態として持つのは、シーン遷移の Clear で基準ごと捨てられるようにするため。dragging は Unity の PointerEventData.dragging と同じ意味論で、距離からは毎 tick 導けないので状態として持つ。kDragThresholdSurfPx = 10 は Unity の EventSystem.pixelDragThreshold の既定値。
- (M70c) Submit をマウスの click と同じ出口 (state.clicked) へ合流させたのは、ゲーム側の分岐を 1 本に保つため (パッドとマウスで別経路を書かせない)。
- (M75f) 押したウィジェットがフォーカスを取るのは Unity の Selectable.OnPointerDown、フォーカス中の Slider が向きの入力を値の変更として受けるのは Slider.OnMove、操作できなくなったウィジェットがフォーカスを手放すのは Selectable が interactable を落としたときの動きに合わせた。空き地を押したとき Unity はフォーカスを外すが、既存のシーンの挙動を変えないため外さない。
- (M75a) 回転 / スケールのある要素のクリップを祖先の AABB で近似しても「見えているのに押せない」は起きない。描画側のシザーも同じ AABB を使うため。

## UI/UILayoutGroup.h — 配置結果を RectTransform へ書かない理由 (M75e)
- (M75e) 移植元は com.unity.ugui の Runtime/UGUI/UI/Core/Layout/*.cs。Unity は配置結果を子の RectTransform へ書き込む (DrivenRectTransformTracker) が、書き込み方式は採らなかった。駆動値を保存しない印 / Inspector の read-only / Undo との干渉 / 非 Play 中に誰が回すか、の 4 つを抱えるため (計画 E)。
- (M75e) 何も指定の無い要素の preferred を sizeDelta にしたのは、「Group に入れたら素のパネルが幅 0 に潰れる」を避け、作者が置いた大きさを希望値として扱うため。機能集合は Unity 2019 系で、max が無いときの式は現行の Unity と同値。制御されない軸の子の大きさは、Unity では sizeDelta を読み、Fitter が後から書き換えて次のリビルドで同じ値に収束する (純関数では収束後の値を直接出す)。ボタンのラベルを測らないのは Unity の Button も背景の大きさで、ラベルは子の Text だから。
- (M75e) 四則演算と floor / ceil / sqrt だけで組むのは、どれも IEEE-754 で正確だから。メモは entity.index の添字表にして unordered を避けた。
- (M75e) UILayoutGroup.cpp の ToIntSat。C# の (int) は未定義にならないが、Unity の実用域 (子の数程度の値) では飽和変換と同じ結果になる。高さの集計で自分の幅を先に配るのは、Unity が SetLayoutHorizontal の後に CalculateLayoutInputVertical を回すのと同じ順。

## UI/UITextMetrics.h — 計測表の形式の理由 (M75d)
- (M75d) 実グリフの送り幅はその機械の TTF と stb_truetype の浮動小数の計算に依存するので sim へ入れられない。HitTest が矩形を解くためにテキスト幅が要るので、整数の表をコミットする形にした。JSON に float を書かないのはパーサの実装差を持ち込まないため。cook 時に切り上げるのは、箱に合わせた文字が最後の 1 文字で折り返らないようにするため。CJK の全角ブロックは「長さ 1 の配列」で 1 行に畳まれる。
- (M75d) 固定メトリクス (全文字 0.8 行) はプロポーショナルな TTF に対して広め (ASCII は実幅の 2 倍近い) に倒れるが、狭く見積もって勝手に折り返すよりは安全と判断した。
- (M75d) 表のハッシュがファイルのバイト列ではなく「文字と送り幅の組」を畳むのは、core.autocrlf で改行が変わっただけの 2 台をネットの入口照合で弾かないため。直列化を決定的 (改行 LF、1 区間 1 行、32 文字区切り) にしたのは、作り直しても git の差分が出ないようにするため。
- (M75d) 途中で表を差し替えるとタイムトラベルの再シムや .rep の検証が割れるのは、基準解像度 (M75c) と同じ扱い。

## UI/UIRenderer.h / UIRenderer.cpp — キャンバス単位で解く経路 (M70b)
- (M21 → M34 → M51e) UIRenderer は M21 で入り、M34 で日本語対応、M51e で親子 / クリップ / 整列 / 折返しが入った。
- (M70b) 16:9 ならキャンバスは厳密に 1920x1080 で、960x540 なら canvasScale はちょうど 0.5。資産側の数値を 2 倍してあるので、この経路は IEEE754 で M70b 以前の絵とビット一致する。
- (M70b) 9-slice の境界にキャンバススケールを掛けるのは、sliceBorder が他の x/y/w/h と同じキャンバス単位のオーサリング値だから。ここだけ実 px 扱いにすると、解像度を変えた瞬間に枠だけ太さが合わなくなる。距離スケールを掛けないのは枠の太さの見た目の一貫性を優先したため。フォーカス枠のリング幅も、実 px 固定にすると 4K で髪の毛のように細くなるのでキャンバス単位にした。

## UI/UIWidgets.h / UIWidgets.cpp / UIWidgetFactory — Unity の意味論との対応 (M75f)
- (M75f) uiwidgets::Update を simulateScripts の tick だけ呼ぶのは、エディタの編集中にゲーム面をクリックしてもシーンのデータが Undo の外で書き換わらないようにするため。スクリプトと同じ門を通るので巻き戻しとも噛み合う。
- (M75f) BubbleTarget は Unity の ExecuteEvents がハンドラを持つ祖先へ泡立つのと同じ。旧来のボタン (Selectable の無い UIElement kind 2) と Canvas で止めないと、M75f 以前のシーンでボタンの子の文字を押したときの clicked が変わりうる (祖先にウィジェットがあれば)。
- (M75f) 駆動元の Slider を探す段数は、Unity の既定の構成 (Slider > Fill Area > Fill の 2 段) に余裕を見て 4 段にした。ハンドルの上で押したとき値を動かさないのは Unity と同じ。
- (M75f) ウィジェットの子構成を UIWidgetFactory の 1 本にしたのは、構成を 2 か所に書くと EntityRef (graphic / fillRect / handleRect / targetGraphic) の張り方が片方だけずれるため。Slider の塗りの余白 (始点側 5・終点側 15) は、塗りの sizeDelta 10 と合わせて、値 0 で始点に半分だけ顔を出し、値 1 でつまみの下に隠れる値 (Unity の既定と SetDirection の反転規則)。

## UI/UIProjectSettings.h — 許容範囲 (M75c)
- (M75c) 基準解像度の許容範囲を設けたのは、0 や負が CanvasSize の除算を壊し、巨大値が int の丸めで意味を失うため。
