# sub-04: ルックの重ね (LookOverride) と FxStackLibrary

- 依存: sub-01
- 状態: OK (commit 2c1a0914)
- 往復: 0

## やること
spec §2「適用 → 保存の流れ」「試し中の値を描画へどう渡すか」「Scene ビューにルックを出すか (既存方針の変更)」「Scene ビューでスクリプトの上書きをどう扱うか」と、§4.1 の比較・Scene ビューのルック表示の描画側の下地。エンジン側だけ (窓は sub-05、切替 UI は sub-06)。

1. **`FxStackLibrary`** (D3D 型を持たない。置き場所は Engine 層。`RenderResources` か `RenderSystem` の持ち物にするかは実装で決め、理由を実装メモへ)
   - fxstack 文書を GUID で持つ。`Get(guid)`: 未保存でなければディスクの更新時刻を見て読み直す / 未保存ならディスクを読まない
   - `SetDocument(guid, doc)` (未保存にする)、`MarkSaved(guid)`、`IsDirty(guid)`、`DirtyDocuments()`、`Save(guid, path)` (ディスクへ書いて未保存を消す)、予約 (まだファイルが無い GUID の新規文書)
   - `RenderSystem` の fxstack 読み込み (sub-01 で `Render` 冒頭へ寄せたもの) をこの経由にする。従来の「ID か更新時刻が変わったら読む」挙動は保つ
2. **`LookOverride`** (D3D 型を持たない構造体): `EntityID sourceCamera` (ルック対象カメラ。cameraOverride のビューではこのカメラの適用中を使う)、`CameraPostFxComponent postFx`、`bool hasPostFx` (false = sourceCamera の CameraPostFx / グローバル設定を使う)、`const FxStackAsset* fxStack` (null = sourceCamera の適用中の文書を使う)、`bool isTrial` (試しを描くか)
   - `FrameTarget` に `const LookOverride* look = nullptr` を**末尾追加**
   - 非 null のビューでは、`ResolvePost` の CameraPostFx マージと fxstack の代わりにこれを使う。表面の上書きの解決 (sub-01) とグループマスク (sub-03) も同じ文書を使う
   - **Scene ビュー注入の方針変更**: `ProjectFxStackPolicy.h` の `ShouldInjectProjectFxStack` / `EffectiveFxStack` に「そのビューがルックを要求したか (look が非 null)」を足し、cameraOverride でも look があれば注入する。look が null の cameraOverride ビューは従来どおり注入しない。ファイル先頭のコメントと、既存の方針 SelfTest を新しい規則に合わせて直す (M78 §4.1 #5 を条件付きで変える理由をコメントに 1 行。詳細は ADR-043 = sub-09)
   - cameraOverride のビューにルックを出すとき: Lit 以外 (`debugViewMode != 0`) では無視、モーションブラーは従来どおり 0 固定、表面の上書きのアイテム収集はそのビューのカメラ (エディタカメラ) で行う
   - **`CameraFxState` を消してよいビューの規則**: 「このフレームで見なかったパス」の上書きを消す処理 (`RenderSystem.cpp:2989-2995`) は、`look == null` でシーンカメラの適用中を描くビューだけが行う。試し (`isTrial`) のビューと cameraOverride のビューは上書きを読むだけ
   - カメラに CameraPostFx が無いときの試しの初期値 = グローバル設定 (`postFxSettings`) から作る関数 (`MergeCameraPostFx` の逆向き。窓が使う) を用意
   - 試しの fxstack 文書は適用中と別物なので、`ProjectEffectRunner` / `ProjectComputeRunner` のキャッシュ (`SetPasses` の同名維持) とスクリプトの `CameraFxState` (fxStack ID 単位) が試しと適用中の切り替えで壊れないこと。比較 (sub-06) では同じフレームに両方を描く — ランナーは viewKey 別 (`projectEffectRunner_[fxKey]`) なので viewKey 1 と 3 で分かれることを確認
3. **比較用の下地**: 「このビューの時計 (`viewFrameIndex`) を別の viewKey に揃える」口 (例: `FrameTarget` の末尾に `clockViewKey`)。エディタで viewKey 1 を比較に使う前提をコメントと SelfTest で固定 (`renderSceneToBackbuffer = false` のときだけ)
4. SelfTest

## やらないこと (このサブでは)
- ルック窓・Undo・保存フック (sub-05)
- Game ビューの分割表示 (sub-06)
- Inspector の fxstack 編集の付け替え (sub-05)

## 触る場所 (planner の見立て)
- `src/Engine/Engine/Rendering/RenderSystem.h/.cpp` (`FrameTarget`、`ResolvePost` 2764-2998 行、sub-01 で寄せた fxstack 解決、`CameraFxState` の消去 2989-2995 行)
- `src/Engine/Renderer/PostFx/ProjectFxStackPolicy.h` と、それを固定している SelfTest (grep `ShouldInjectProjectFxStack`)
- 新規: `FxStackLibrary` と `LookOverride` の置き場所 (Engine 層)
- `src/Engine/Renderer/PostFx/FxStackAsset.*` (読み書きの関数をライブラリから使う)
- `src/Engine/Engine/Asset/AssetDatabase.h` (`GuidForPath(createIfMissing)` で予約 GUID)

## 受け入れ条件 (このサブ)
1. `look = null` のビューは従来と同一 (既存 golden、ビット一致) — SelfTest + `--selftest-full`
2. `look` に試しの CameraPostFx (例: 彩度 0) と試しの fxstack (例: 全体の表面上書き + ポスト 1 本) を入れると、そのビューだけ試しで描かれ、同じフレームの `look = null` のビューは適用中で描かれる — SelfTest (WARP、2 ビュー)
3. cameraOverride のビュー: look = null なら従来どおりユーザーポスト・表面の上書きなし (ビット一致)、look 非 null (sourceCamera 指定) なら sourceCamera のルックが出る。`debugViewMode != 0` では出ない。viewKey 0 では look を無視 — SelfTest
3b. スクリプトの上書き (`CameraFxState`) が、試しのビュー (パスを 1 本消した文書) と cameraOverride のルック表示を同じフレームに描いても消えず、適用中のビューで「文書から消えたパス」の上書きだけが消える — SelfTest
3c. 方針関数 (`ShouldInjectProjectFxStack` / `EffectiveFxStack`) の真理値表 — SelfTest (既存の方針 SelfTest を更新)
4. `FxStackLibrary`: 未保存の文書が描画に使われる / 未保存でなければディスクの書き換えを次の Get で拾う / 未保存ならディスクの書き換えで上書きしない / `Save` 後は未保存でない — SelfTest
5. `clockViewKey` を指定したビューの `viewFrameIndex` (= gTime) が指定先と一致する — SelfTest
6. replay と既定シーンが変わらない — `tools\replay_verify.bat`

## 検証コマンド
- ビルド (Debug / Release)
- `bin\x64\Debug\Editor.exe --selftest` → `--selftest-full`
- `tools\check_rules.ps1`
- `tools\replay_verify.bat`

## 実装メモ (coder が追記)

SELF_EVAL: sub-04 (round 1)
実装:
  - src/Engine/Renderer/PostFx/FxStackLibrary.h/.cpp (新規) — fxstack 文書の GUID 別台帳。`Get` (未保存はメモリ、未保存でなければ更新時刻で読み直し)・`SetDocument`・`Reserve`・`MarkSaved`・`IsDirty`・`DirtyDocuments` (GUID 昇順)・`Save`・`PathOf`・`Has`。`Snapshot{doc, revision}` の revision は台帳全体で単調。`RenderResources::fxStacks` が所有
  - src/Engine/Engine/Rendering/LookOverride.h (新規) — `LookOverride{sourceCamera, hasPostFx, postFx, fxStack, fxRevision, isTrial}`
  - src/Engine/Engine/Rendering/RenderSystem.h/.cpp — `FrameTarget` に `look` / `clockViewKey` を末尾追加。`ResolveFxStack` を台帳 / look 経由に作り直し (ビューごとの `FrameContext` に look・postFxComp・fxSourceCamera・fxActive・fxMayErase)。TAA / フロクセル / SSAO / SSR / Merge が読む CameraPostFx を `f.postFxComp` に一本化。`CameraFxState` の消去は `fxMayErase` のビューだけ。表面の上書きは「シーンカメラのビュー、または look を受けた Scene ビュー」。止まったビューの派生マテリアルを Sweep。`LookBaselinePostFx()` / `LastViewFrameIndex()` 追加。使わなくなった引数 (DecideTaaAndFroxel の world / cameraOverride、PrepareEnvironment の cameraOverride) を削除
  - src/Engine/Renderer/Device/GpuResources.h — `RenderResources::fxStacks`
  - src/Engine/Renderer/PostFx/PostProcess.h/.cpp — `CameraPostFxFromSettings` (MergeCameraPostFx の逆向き)
  - src/Engine/Renderer/PostFx/ProjectFxStackPolicy.h — `ShouldInjectProjectFxStack(cameraOverrideActive, lookRequested)` / `EffectiveFxStack(…, lookRequested, …)`。M78 §4.1 #5 を条件付きで変える理由をコメントに 1 行
  - src/Engine/Renderer/PostFx/FxStackSelfTest.cpp — 方針の真理値表 (3c)・台帳 (4)・CameraPostFxFromSettings
  - src/Engine/Engine/Rendering/SurfaceOverrideSelfTest.cpp — `RunLookScenarios` (Forward / Deferred、WARP、HDR 経路): 受け入れ 2・3・3b・4 (描画側)・5
技術解説:
  - 技術: 版 (revision) 付きの写し — 文書の出所は 3 通り (look が持つ試しの文書 / FxStackLibrary のカメラの適用中の文書 / なし)。どれも「出所の識別値 (identity) + 版 (revision)」の組にして、viewKey ごとの写し (`fxDoc_[4]`) と比べる。組が変わったときだけ写しを取り直し、`fxRunnerStale_` を立てて ProjectEffectRunner / ProjectComputeRunner へ流す。従来の「fxStack ID + ファイル更新時刻」は台帳の中へ移っただけで、読み直しの条件 (`NeedsFxStackReload`) も同じ。中身の比較 (全パスの operator==) は採らなかった: FxStackEntry に項目が増えるたびに比較が漏れるため。代わりに `LookOverride::fxRevision` を呼び出し側が進める契約にした (進め忘れると古い絵が残る。コメントと SelfTest L1d で固定)
  - 技術: 識別値の分離 — 台帳の文書 = GUID そのもの。試しの文書 = `(適用中の GUID ^ salt) * 黄金比定数 | 1` (isTrial か否かで salt が別)。非 0 を保証 (0 は「出所なし」)。派生マテリアルの鍵 `DerivedSurfaceKey(viewKey, identity, idHash, 元マテリアル)` に入るので、同じ id・同じ元マテリアルでも試しと適用中が混ざらない (さらに params の指紋が違えば作り直しなので二重の防御)
  - 技術: ビューごとの「許可」の分離 — `f.fxMayErase = look==null && cameraOverride==null` (適用中の文書をルック無しでシーンカメラの視界へ描くビューだけ)。`CameraFxState` (World が カメラ × fxStack ID で持つスクリプトの上書き) は `World::CameraFx(e, id)` が ID 違いで状態を作り直す作りなので、ルックのビューも状態の鍵は必ず「カメラが今参照している適用中の fxStack ID」にした (試しの識別値は使わない)。ルックのビューは `seen/drawn` のリセットも末尾の消去もしない = 読むだけ (パスを足す `passes[id]` は runner が作るが、適用中のビューが次に描いたときに消える)
  - コード: RenderSystem.cpp:ResolveFxStack — 入力 = world, resources, target, cameraOverride。1) 有効な look を決める (cameraOverride のビューは Lit かつ viewKey 1..3 かつ sourceCamera が生きたカメラのときだけ。それ以外は null = 従来) 2) `f.postFxComp` = look があれば (`hasPostFx ? &look->postFx : カメラの CameraPostFx`)、なければ従来どおり (シーンカメラの CameraPostFx / エディタ視界は null) 3) 文書の出所を決め、(identity, revision) が写しと違えば `fxDoc_[fxKey] = *doc`。以後 `DecideTaaAndFroxel` / `PrepareEnvironment` / `ResolvePost` は `f.postFxComp` だけを読む
    ```cpp
    f.fxMayErase = look == nullptr && cameraOverride == nullptr;
    f.surfaceOverrideView = sceneViewKey && (cameraOverride == nullptr || look != nullptr);
    f.postFxComp = look ? (look->hasPostFx ? &look->postFx : camPostFx) : (cameraOverride ? nullptr : camPostFx);
    ```
  - コード: FxStackLibrary — `unordered_map<guid, Entry{doc, loaded, valid, dirty, stamp, revision, path}>`。`Get` は dirty ならメモリを返すだけ、clean なら `NeedsFxStackReload(loaded?guid:null, stamp, guid, 今の更新時刻)` で読み直す。`Save` / `MarkSaved` は書いた後のファイル更新時刻を覚えるので、自分の書き込みを次の `Get` が読み直さない (revision が進まず、ランナーも作り直されない)。`Reserve` は path を持つ空の dirty 文書 = まだファイルが無い GUID の新規文書 (Save でファイルができる)。`DirtyDocuments` は GUID 昇順 (保存順の決定性)
  - コード: `FrameTarget::clockViewKey` — `view.viewFrameIndex = viewSerial_[clockKey]` (範囲外は自分)。viewFrameIndex は gTime とジッタ列と影のカスケード安定化にだけ使われ、履歴 (prevVP_ / prevRender_ / RT) は自分の viewKey のまま。揃え先の通番はその viewKey の描画後に進むので、比較の左 (viewKey 1) は右 (viewKey 3) より先に描く (コメントと L6 で固定)
  - コード: 止まったビューの派生マテリアル — Scene ビューが look ありから look なしへ戻ると、`surfaceOverrideView` が false になって Sweep が走らなくなり、owner 2 の派生マテリアルが残る。`surfaceOverrideActive_[viewKey]` で「直前まで掛けていた」を覚え、止まった描画で新しい通番で `SweepDerivedSurfaces` する (L3 で `DerivedSurfaceCount` が元に戻ることを確認)
  - 選ばなかった案: (a) 試しの文書を台帳へ入れる = dirty / Save / DirtyDocuments に試しが混ざり、保存対象と区別が要る (b) `LookOverride` に文書の中身ハッシュを毎フレーム求める = 全エントリ走査が毎フレーム (c) ルックのビューにも `CameraFx` の消去を許す = 比較で他ビューの上書きが毎フレーム消える (L5 で変異試験済み。`fxMayErase = true` に変えると L5 が 2 件 FAIL) (d) look があれば viewKey 0 も無視 = 下の差分
  - 前提・落とし穴: `LookOverride::fxStack` の指す先は Render の間だけ生きていればよいが、中身を変えたら `fxRevision` を進めること。`FxStackLibrary::Get` の `doc` は同じ GUID の次の呼び出しまで。台帳は GPU を持たないので `RenderResources::ReleaseGpu` は触らない。ルック有効の Scene ビュー (viewKey 2) は TAA・フロクセル・SSAO・SSR まで CameraPostFx のものになる (モーションブラーは従来どおり 0 固定、FeelPostFxPulse は cameraOverride なので掛からない)。`surfaceOverrideStats_` は最後に描いたビューの値 (Scene ビューが look 有で後に描くと窓の「対象数」がそちらの値になる — sub-05 で窓が読むビューを決めること)
仕様との差分:
  - [追加] `LookOverride` に `fxRevision` (uint64) を足した — 試しの文書の中身が変わったことを描画側が安く知る手段が要るため (sub の定義は 5 項目)
  - [追加] 置き場所: `FxStackLibrary` は `Engine/Renderer/PostFx/` に置き、`RenderResources::fxStacks` が所有 (sub は「Engine 層」)。理由: `RenderResources` (Renderer 層) が持つので Renderer 層より上に置けない。D3D 型を持たず、エディタ (保存・Inspector) も描画も同じ台帳を `resources` から引ける
  - [追加] `RenderSystem::LookBaselinePostFx()` と純関数 `CameraPostFxFromSettings` — 「CameraPostFx が無いときの試しの初期値」の関数。SSR / フロクセルはグローバル設定 (enableSsr / enableFroxel / froxelSettings) から足す。SSAO はコンポーネントの既定値のまま (グローバル側に半径・強度の持ち主が無い)
  - [追加] `RenderSystem::LastViewFrameIndex()` — clockViewKey の SelfTest 用の描画専用の観測口
  - [解釈] viewKey 0: sub は「cameraOverride のビューは viewKey 0 では look を無視」。cameraOverride でない viewKey 0 (AssetPreview) に look を渡した場合は、従来もポスト用に文書を読んでいたので look を**受ける** (CameraPostFx とポストのみ。表面の上書きは viewKey 0 では掛けない = sub-01 の確定どおり)。sub-07 のポストのサムネイルがこの経路を使える。SelfTest はしていない (使い手が居ない)
  - [追加] `DecideTaaAndFroxel` / `PrepareEnvironment` の未使用になった引数 (world / cameraOverride) を削除 (C4100 を出さないため)。呼び出しは Render だけ
  - [逸脱なし] 受け入れ 6 の replay / golden は `--selftest-full` と `tools\replay_verify.bat` で確認 (下)
検証:
  - ビルド Debug|x64 (Editor) / replay_verify.bat 内の Debug・Release ビルド → 成功。初回ビルドの C4100 3 件 (自分の変更で未使用になった引数) は引数を削除して解消 (削除後のビルドは成功。警告ゼロの確認まではしていない)
  - `Editor.exe --selftest` (MYE_SELFTEST_ONLY=fxstack,surfaceoverride,surfaceoverriderender) → 3 suites 0 failed。ルックのシナリオは Forward / Deferred の両方で L0〜L6 全 PASS
  - 変異試験: `f.fxMayErase = true` へ変えて再ビルド → surfaceoverriderender が FAIL (L5 の 2 件)。元に戻して再ビルド後 PASS
  - `Editor.exe --selftest-full` (引数削除の前のビルド) → 149 suites 2 failed = modalsynth / terminalconpty (台帳の既知の経路外。合否に数えない)。golden を含む既存スイートは全 PASS (look = null の絵が変わっていない根拠)
  - 引数削除後の再実行 `MYE_SELFTEST_ONLY=fxstack,surfaceoverride,surfaceoverriderender,surfaceskin,surfacedeferred,vfx,render` → 7 suites 0 failed
  - `tools\check_rules.ps1` → 0 error (70 warning はすべて既存の規則 7 / 17。新規は FxStackLibrary.cpp の DirtyDocuments の走査 1 件で、直後に昇順ソートしているので順序に依存しない)
  - `tools\replay_verify.bat` (MYE_REPLAY_JOBS=3) → [PASS] 24 jobs / 17 scenes (Debug / Release 一貫)
  - 未実施: 実ウィンドウでの Scene ビュー / Game ビューの目視 (UI は sub-05 / 06)。RT 経路 (RT のインスタンス表が派生マテリアル ID を見る件) は触っておらず、RT を ON にした上書き描画の絵は未確認
自己採点 (1-5):
  仕様適合: 4 — 受け入れ 1〜6 を満たす。3 つの [追加] と viewKey 0 の [解釈] あり
  正しさ: 4 — WARP の 2 パス (Forward / Deferred) で 2 ビュー同時・Scene 注入・消去規則・時計を実描画で検証し、変異試験で L5 の感度も確認。RT 併用と実ウィンドウは未確認
  コード品質: 4 — CameraPostFx の参照を `f.postFxComp` 1 か所に集約し、条件の散在を減らした。`ResolveFxStack` が長め
  テスト: 4 — 受け入れの各項目に PASS / FAIL 判定あり。clockViewKey は「描画後に通番が進む」順序依存までは WARP で見たが、実エディタの viewKey 1 の空き状況 (renderSceneToBackbuffer) の検査は sub-06
不安・質問:
  - viewKey 0 + look (cameraOverride なし) の扱いを「受ける」にした。sub-07 がこの経路でポストのサムネイルを描く前提に合わせたが、planner が「viewKey 0 は常に無視」の意図なら FIX_REQUEST で
  - Scene ビュー (viewKey 2) のルック表示は TAA ジッタとフロクセルも CameraPostFx に従う (spec の「組み込みポストを出す」に含めた)。TAA をエディタ視界へ出したくなければ sub-06 で `LookOverride::postFx.taaOn` を落とす運用にするか、仕様で決めてほしい
  - `surfaceOverrideStats_` が「最後に描いたビュー」のため、窓の対象数の出所 (Game ビュー限定にするか) を sub-05 で決める必要
触ったファイル:
  src/Engine/Renderer/PostFx/FxStackLibrary.h (新規), src/Engine/Renderer/PostFx/FxStackLibrary.cpp (新規), src/Engine/Engine/Rendering/LookOverride.h (新規), src/Engine/Engine/Rendering/RenderSystem.h, src/Engine/Engine/Rendering/RenderSystem.cpp, src/Engine/Renderer/Device/GpuResources.h, src/Engine/Renderer/PostFx/PostProcess.h, src/Engine/Renderer/PostFx/PostProcess.cpp, src/Engine/Renderer/PostFx/ProjectFxStackPolicy.h, src/Engine/Renderer/PostFx/FxStackSelfTest.cpp, src/Engine/Engine/Rendering/SurfaceOverrideSelfTest.cpp, build/Engine.vcxproj, build/Engine.vcxproj.filters (tools\gen_project_files.ps1 の出力。新規 3 ファイル分の追加のみ), plans/m109-look-window/sub-04.md (実装メモ)
申し送り:
  - sub-05: 試しの文書は `LookOverride{sourceCamera, hasPostFx, postFx, fxStack, fxRevision, isTrial}` で渡す。文書を編集したら `fxRevision` を進める。適用は `resources.fxStacks.SetDocument(guid, doc)` (dirty)、保存は `Save` / Inspector 保存後の `MarkSaved`、新規は `Reserve(guid, path)`。試しの CameraPostFx の初期値は `renderSystem.LookBaselinePostFx()` (カメラに CameraPostFx が無いとき)。Undo で文書を戻したときに「保存済みの状態へ戻った」ことを台帳は知らない (dirty のまま) — 必要なら sub-05 で `Discard` 相当を足す
  - sub-06: 比較の左 (viewKey 1、`clockViewKey = 3`) は右 (viewKey 3) より先に描く。Scene ビューの切替 ON は `FrameTarget::look` に `LookOverride{sourceCamera = Game ビューのカメラ}` を渡すだけ (Lit 以外・sourceCamera 無しは描画側が無視)。`renderSceneToBackbuffer == false` のときだけ viewKey 1 を使うこと (Runtime は viewKey 1 をバックバッファに使う)
  - sub-09: ADR-043 に「`ProjectFxStackPolicy.h` を look 要求で例外にした (M78 §4.1 #5 の条件付き変更)」と、`CameraFx` の消去規則 (`fxMayErase`) を書く。engine_spec の該当節も
  - selftest-full の modalsynth / terminalconpty は引き続き既知の経路外

## フィードバック履歴
- round 1: VERDICT OK。差分 5 件はすべて受け入れ (`fxRevision`、Renderer 層の置き場所、`LookBaselinePostFx` / `CameraPostFxFromSettings`、`LastViewFrameIndex`、未使用引数の削除)。viewKey 0 の解釈も受け入れ、spec 受け入れ条件 9 を精密化。ただし「sub-07 のサムネイルがこの経路を使える」は、今の AssetPreviewCache が cameraOverride 付き・enablePostFx=false なので成り立たない → sub-07 に描画経路の選択を追記。Scene ビューの TAA はカメラに従う (spec §4.1 に明記)。対象数の出所と Undo 後の未保存は sub-05 8b、RT 併用は sub-09 5c。件名 "M109d: 試しの描画入力 (LookOverride) とメモリ上の fxstack 文書"
