# sub-14: Inspector で UI イベントを配線 (OnClick など) + ABI v38

- 依存: sub-11
- 状態: OK (commit 1a9dc6a3)
- 往復: 1

## やること
spec 4.1「18. イベント配線」と spec 4.2 の ABI v38。**このマイルストーンで ABI を上げるのはこのサブだけ。**

1. **UIEvents** コンポーネント (NoHash + UiAux、末尾 TypeId): 4 件 × (`event` int32、`target` EntityRef、`message` String64、`value` int32)。リフレクションに配列が無ければ 16 フィールドを並べる (名前は `event0`… 等、Inspector は専用描画)。
2. **発火** (TickRunner、`uiwidgets::Update` の直後・同じ `simulateScripts` の門): その tick の `clicked` / `changed` / InputField の submitted / endEdited (sub-11 の TickEvents) が指す要素の UIEvents を読み、該当する件を並び順に `SendScriptMessage` と同じキュー (`ts.messageQueue`) へ `(from = 要素, target (0 なら自分), MyeNameHash(message), value)` で積む。同じ tick の Update 直後の配達点 (`TickRunner.cpp:483`) で届く。キューの上限 (4096) の規則は既存のまま。編集中 (非 Play) は積まない。
3. **宣言** `UI_MESSAGES(T, "A", "B", ...)` (`ScriptAPI.h`、`COMPUTE_KERNELS` (:449-452) の保留表と同じ作り、REGISTER_SCRIPT の前後どちらでも効く)。`MyeScriptDesc` (`ScriptTypes.h:49-79`) の末尾に `uint32_t messageNameCount; const char* const* messageNames;`。ScriptHost がロード / ホットリロードで写す (`kernelNames` と同じ扱い、R7)。
4. **ABI v38**: `MYE_API_VERSION` 38、スロット末尾に `GetInputText` / `SetInputText` / `UIEditingInput` (spec 4.2 の規約)。`EngineApiTable.cpp`、`Interop.cs` の位置ミラーと `kExpectedApiVersion`、`check_rules.ps1` の `$apiVersionSlots` に `38 = 212`。C# のラッパーは GetInputText と UIEditingInput だけ (MyeScript.cs)。ABI bump の検証レシピ (memory「ABI bump の検証レシピ」: Interop の順序を機械照合、C# は temp プローブで実走)。
5. **Inspector**: UIEvents を件ごとのブロックで: イベント種類 (コンボ、要素の種類で出せるものだけでなく全種を出し、合わないものは注意表示でもよい)、呼び先 (EntityRef ピッカー、空 = 自分)、メッセージ名 (呼び先のスクリプトの `messageNames` のコンボ + 直接入力)、引数。onMessage を持つスクリプトが呼び先に無い / 宣言に無い名前に黄色の注意 + ツールチップ。「+」(4 件まで) と「×」。Undo。尾部ゼロ (String64)。
6. Create > UI > Button / Toggle / Slider / Dropdown / Input Field には UIEvents を付けない (Add Component で足す。Unity の Button は onClick を常に持つが、空のコンポーネントを全部に付けるとシーンが膨らむ)。
7. `--ui-demo` に配線ボタンを 1 つ: GameLogic のスクリプト (例 `src/GameLogic/Scripts/UiEventDemo.cpp`) が `UI_MESSAGES` で宣言、ハンドラが登録フィールドを増やす。InputField の OnSubmit も同じスクリプトへ。台本でクリック・確定し、`ui` replay ペアで被覆。`ui_widgets` golden を更新。
8. エディタのログ: 呼び先が無い / 受け手が無いは 1 要素 1 回の WARN (Play 中)。

## やらないこと (このサブでは)
- 動的引数、5 件以上、C# の宣言名、Toggle / Slider 等の ABI。

## 触る場所 (planner の見立て)
- `src/Engine/Core/Ecs/Components.h/.cpp`
- `src/Engine/Engine/Loop/TickRunner.cpp` (:429-431 の直後)、`src/Engine/Engine/Script/EngineApiTable.h/.cpp` (キュー :97-104 / :255、新スロット)、`ScriptHost.cpp` (:291-359 のロード、宣言名)
- `src/Shared/EngineAPI.h` (:68、末尾 :1191)、`src/Shared/ScriptTypes.h`、`src/Shared/ScriptAPI.h`
- `src/Scripting/Interop.cs` (:300、:560)、`src/Scripting/MyeScript.cs`
- `tools/check_rules.ps1` (:993)
- `InspectorWindow.cpp`、`LocalizationTable.inl`、`DemoContentUi.cpp`、`src/GameLogic/Scripts/` (新規スクリプト)、`tests/golden/ui_widgets.png`

## 受け入れ条件 (このサブ)
spec 5. の 39〜42。
1. `check_rules` 規則 11 PASS (212 スロット、名前・引数数・版の表)。Interop.cs の順序の機械照合の結果を SELF_EVAL に。旧 v37 の DLL を拒否する selftest か手順の確認。
2. 発火の selftest: OnClick / OnValueChanged / OnSubmit / OnEndEdit がそれぞれ 1 回、同じ tick に、並び順で届く。非 Play では届かない。target 0 は自分。
3. `--ui-demo` の配線ボタンの台本クリックでハンドラの登録フィールドが増え、`replay_verify` の `ui` ペアが PASS (`--hash-dump` で値の確認)。
4. GetInputText / SetInputText (切り詰め・尾部ゼロ・キャレット末尾・イベント無し) / UIEditingInput の selftest。C# の GetInputText を temp プローブで実走。
5. Inspector の絵 (`--ui-demo --select <配線ボタン> --height 3000 --screenshot`、ja / en)、注意アイコンの絵。
6. gold0 maxDiff 0、`ui_widgets` 更新、ビルド 0 警告 (GameLogic と C# を含む: `tools\build_managed.bat Debug/Release`)。

## 検証コマンド
- ビルド Debug / Release、`tools\build_managed.bat Debug` / `Release`、`--selftest` (UI 系 + Script 系)、`pwsh tools\check_rules.ps1`、`tools\shot_verify.bat`、`tools\replay_verify.bat`、`tools\net_verify.bat` (ABI 版のハンドシェイクに関わるなら)

## 実装メモ (coder が追記)

SELF_EVAL: sub-14 (round 1)
実装:
  - src/Engine/Core/Ecs/Components.h/.cpp: UIEventsComponent (4 件 x {event, value, target, message[64]} = 320 バイト) を kComponentNoHash | kComponentUiAux で TypeId 105 に登録。平らな 16 フィールド (event0..3 / target0..3 / message0..3 / value0..3、TwoBoneIK の MYE_IK_FIELD と同じ流儀)
  - src/Engine/Engine/UI/UIEvents.h/.cpp (新規): uievents::Collect = 純関数。clicked → changed → submitted → endEdited の固定順、同じ要素の中は配線の並び順。target null = 自分、event 0 / message 空は飛ばす
  - src/Engine/Engine/Loop/TickRunner.cpp: QueueUiEvents を uiwidgets::Update の直後 (simulateScripts の門の中) に呼び、ScriptMessage として ts.messageQueue へ積む。配達は既存の DeliverScriptMessages (同 tick の Update 直後)。上限 kScriptMessageQueueMax、超過は捨てて 1 回 WARN。要素ごとに 1 回だけ受け手無し WARN (TickServices::uiEventWarned、Play 中・再シム除外)
  - src/Engine/Engine/Loop/EngineLoop.cpp / TickRunner.h: WARN の重複抑止集合 (sim 外、ログ専用) を持たせて配線
  - src/Shared/EngineAPI.h / ScriptTypes.h / ScriptAPI.h: ABI v38 = 212 スロット (GetInputText / SetInputText / UIEditingInput)。MyeScriptDesc 末尾に messageNameCount / messageNames、UI_MESSAGES(T, "A", ...) (COMPUTE_KERNELS と同じ保留表方式)、C++ 糖衣 MyeGetInputText / MyeSetInputText / MyeUIEditingInput
  - src/Engine/Engine/Script/EngineApiTable.cpp: 3 スロットの充填。SetInputText は C# レーンから 0 を返して閉じる
  - src/Engine/Engine/Script/ScriptHost.h/.cpp: ScriptType::messageNames、ロード / ホットリロードで宣言名をコピー (消えた型は消す)。HasMessageHandler / EntityHasMessageHandler / MessageNames を Inspector と WARN 用に公開
  - src/Engine/Engine/UI/UIInputField.h/.cpp: FirstEditing (編集中で最小 entity.index) と SetText (characterLimit → AssignText → caret/anchor 末尾、changed は立てない)
  - src/Scripting/Interop.cs / MyeScript.cs: kExpectedApiVersion 38、3 スロットを末尾へ位置ミラー、C# 窓口は GetInputText と UIEditingInput のみ
  - tools/check_rules.ps1: $apiVersionSlots に 38 = 212
  - src/Editor/Windows/Scene/InspectorWindow.h/.cpp: DrawUIEventsBlocks (件ごとのブロック、種類コンボ全 5 種、呼び先 EntityRef (空 = 自分)、メッセージ名の直接入力 + 呼び先の宣言名から選ぶ ▼、引数、黄色の注意アイコン + ツールチップ、「+」(4 件まで)、「×」、Undo、String64 の末尾 0 埋め)。DrawEntityRef に noneLabel を追加
  - src/Editor/Widgets/EditorComponentCatalog.cpp: "UIEvents" を Add Component (UI) へ。Create > UI の構成には足していない
  - src/Engine/Core/Localization/LocalizationTable.inl: Insp_UIEvents* の 17 組 (ja/en)
  - src/Engine/Engine/Demo/DemoContentUi.cpp: --ui-demo に配線ボタン WiredButton (OnClick 2 件)、ToggleSolo (OnValueChanged)、InputName (OnSubmit / OnEndEdit) と受け手 UiEventHandler。UiDemoScriptInput の末尾 (tick 589-600) に WIRED の押下を追加
  - src/GameLogic/Scripts/UiEventDemo.cpp (新規): UI_MESSAGES 宣言 + OnMessage が登録フィールドへ回数・順序・GetInputText の本文長 / ハッシュ・送り主を書く
  - src/Engine/Engine/UI/UIEventsSelfTest.cpp (新規) + UISelfTest.h/.cpp: 登録 / Collect / 実 UI 出来事 (Toggle クリック、入力欄 Enter) / ABI 3 スロット / HeadlessSim で --ui-demo の tick 経路 (非 Play で配達されない) を検査
  - src/Engine/Engine/Loop/HeadlessSim.h/.cpp: SetSimulateScripts (非 Play の tick を selftest が作るため)
  - src/Editor/SelfTest/PartSelfTest.cpp: ABI 版 / スロット数の assert を 38 へ
  - src/Engine/Engine/Replay/SimSnapshot.h: TypeId 105 のコメントのみ (版は据え置き)
  - tests/golden/ui_widgets.png: WIRED ボタン追加に伴う更新 (--update は使わず actual を 1 枚コピー)
技術解説:
  技術:
    - 配線 = 「UI の出来事 → 既存のスクリプトメッセージ」のアダプタ。新しい経路は作らず、v33 の SendScriptMessage と同じキュー (ScriptMessage{from,target,nameHash,value}) と同じ配達点 (DeliverScriptMessages、Update の直後) を使う。受け手は OnMessage をすでに持っているので C++ / C# 両レーンにそのまま届く。採らなかった案: UI 専用のイベントシステム (AGENTS 5 章の「目的のない Event System を増やさない」に反する)、C# デリゲート方式 (リプレイ被覆外になる)
    - 決定論: 出来事の源の順を種別で固定 (clicked → changed → submitted → endEdited)、同一要素内は bindings[0..3] の順。ハッシュコンテナも entity.index の走査も使わない。1 tick に積む出来事は UIInteractionState (clicked / changed) と TickEvents (submitted / endEdited) の 4 本だけで、いずれも sim 状態か tick 内の一時値
    - NoHash + UiAux: UIEvents は設定データなのでハッシュ外 (UIElement 等と同じ)。ハッシュに載るのは受け手スクリプトの登録フィールドで、ここで配線の取りこぼしが replay_verify に出る
    - ABI: 末尾 append のみ。位置ミラーの Interop.cs は check_rules 規則 11 が名前・順序・引数個数・版⇄スロット数表・kExpectedApiVersion を機械照合する。旧 v37 の GameLogic.dll は ScriptHost::LoadModule の厳密一致で拒否される
    - GetInputText は「実バイト長を返し、buf には cap-1 までを書いて必ず終端」(snprintf 流)。SetInputText は書き込みなので C# レーンでは閉じる (本文は String256 としてハッシュ対象 = C# はリプレイ外のため)
  コード:
    - uievents::Collect (UIEvents.cpp):
        for (int32_t kind = kUIEventClick; kind < kUIEventKindCount; ++kind) {
            const EntityID source = SourceOf(state, events, kind);
            if (source.IsNull() || !world.IsAlive(source)) { continue; }
            const auto* wiring = world.GetComponent<UIEventsComponent>(source);
            ...
            for (const UIEventsComponent::Binding& b : wiring->bindings) {
                if (b.event != kind || b.message[0] == '\0') { continue; }
                Fired f; f.from = source; f.target = b.target.IsNull() ? source : b.target; ...
      入力 = World と UI の状態、出力 = Fired の列。何も書かない純関数なので selftest が World だけで検査できる
    - TickRunner.cpp: uiwidgets::Update(...); QueueUiEvents(ts, world, scene.UI(), uiEvents, scriptHost, managedHost); の順で、同じ `if (ctx.simulateScripts)` の中。非 Play ではここに入らないので何も積まれない。積むとき size >= kScriptMessageQueueMax なら捨てて数え、最後に 1 回 WARN
    - WARN は uiEventWarned (std::set、順序に意味なし・ログ専用・sim に触れない) で要素ごと 1 回。HeadlessSim は集合を渡さないので WARN しない (Editor / Runtime のみ)
    - UI_MESSAGES: ScriptAPI.h の MessageDeclRegistrar が静的初期化で保留表へ名前を積み、Registrar が REGISTER_SCRIPT 時に MyeScriptDesc.messageNames へ束ねる。ScriptHost::LoadModule が desc からコピー (ホットリロードでは clear してから入れ直す)
    - Inspector: 「使用中の件」= event != 0 || message 非空 || target 非 null || value != 0。「+」は最初の空き件に OnClick を入れ、「×」はその件を Binding{} へ戻す (詰め直さない = Undo と発火順が安定)。変更はすべて undo.Record か HandleEditUndoMulti 経由。message は ZeroStringTail で末尾 0 埋め (ハッシュ安全ではないが保存の再現性のため)。注意アイコンは (a) 空メッセージ (b) 呼び先に C++ OnMessage も C# もない (c) C++ 受け手のみで宣言名に無い (d) ValueChanged を起こせない要素 (e) Submit / EndEdit で InputField 無し
  前提・落とし穴:
    - submitted / endEdited は TickEvents 上で 1 tick に 1 要素 (sub-11 の仕様)。同一 tick に 2 つの欄が確定した場合は片方しか出ない (後述の不安)
    - 起動直後の --ui-demo は編集中の入力欄から始まる。最初の押下はその欄を閉じるのに使われるので、selftest は先に隅を 1 回押している。この挙動を変えた場合 selftest の前置きが不要になる
    - UIEvents を足すとアーキタイプが移るのでポインタは取り直すこと (DemoContentUi の wire は毎回 GetComponent)
    - C# 受け手は宣言名を見られないので、Inspector は C# スクリプトがあれば「未宣言」警告を出さない
    - UiDemoScriptInput の 1 周は 600 tick のまま。新ステップは 589-600 に収めたので replay の 660 tick で 1 周通る
仕様との差分:
  - [追加] UIInputField::FirstEditing / SetText、ScriptHost の HasMessageHandler / EntityHasMessageHandler / MessageNames、HeadlessSim::SetSimulateScripts — 実装と selftest に必要な最小の窓口
  - [追加] GetInputText は InputField でない要素に -1 (buf には "" を書く)、SetInputText は 0 を返す — 仕様は失敗の値を定めていないため最小の解釈
  - [追加] SetInputText は characterLimit を適用する (本文の規則を 1 箇所に揃えるため)。ユーザー入力と違い、編集中でない欄にも書ける (editing / originalText には触れない)
  - [追加] 受け手無し WARN は C# ホストが Ready のときは出さない (C# の OnMessage の有無が見えないため偽陽性を避ける)。HeadlessSim では WARN しない
  - [追加] 発火順は「種別順 → 配線順」(仕様の「同 tick・順に」を、同一要素が clicked と changed の両方を起こす Toggle で具体化した解釈)
  - [追加] Inspector の「×」は件を空に戻すだけで詰めない。「+」は最初の空き件に OnClick を入れる
  - [追加] DrawEntityRef に noneLabel 引数 (空 = 自分と表示するため)
  - [追加] --ui-demo に ToggleSolo の OnValueChanged 配線と OnWiredSecond (2 件目) を足した — 4 種すべてと 1 押し 2 件の順序をリプレイのハッシュで見るため
  - [未実装] なし
検証:
  - MSBuild MyEngine.sln Debug|x64 / Release|x64 → 警告 0・エラー 0 (最終ソースで両方再ビルド。GameLogic 含む)
  - tools\build_managed.bat Debug / Release → 0 個の警告 0 エラー (どちらも)
  - Editor.exe --selftest (Debug、fast 層全 134 スイート、リポジトリルート) → 失敗は modalsynth の 1 件のみ (既知の無関係な失敗。ui / part / localization / ecs / sceneserializer / worldhasher / simsnapshot は PASS)。ui スイートの "UI events self test" は ALL PASS (登録 / Collect / 実 Toggle クリックと入力欄 Enter が同 tick に 1 回ずつ種別順 / GetInputText・SetInputText・UIEditingInput / HeadlessSim で WIRED クリックが 2 件順に届き非 Play では 0 件)
  - pwsh tools\check_rules.ps1 → 0 error(72 warning は既存)。規則 11 PASS (212 スロット、38 = 212)。別途 Python で EngineAPI.h と Interop.cs のスロット名を抽出して照合 → 212 = 212、全名・順序一致、末尾は WasCameraFxPassDrawn, GetInputText, SetInputText, UIEditingInput、MYE_API_VERSION 38 = kExpectedApiVersion 38
  - 旧 v37 の GameLogic.dll (退避しておいた版) を bin\x64\Debug に戻して --selftest(ui) を実行 → "[dll] API version mismatch (dll=37, engine=38) - rebuild GameLogic" で拒否され、エンジンは続行 (UiEventDemo 無しで tick 検査は SKIP、exit 0)。その後新しい DLL を戻しハッシュ一致を確認
  - C# の実走 (一時プローブ assets\scripts\TmpUiTextProbe.cs を UiEventHandler へ一時接続、Runtime.exe --ui-demo --ui-demo-input --frames 760、スクラッチ作業ディレクトリ) → "managed runtime ready (.NET 8.0.31, ABI v38)"、GetInputText(InputName) が 'Wolfgang Amadeus Mozart the Third' len=33 → 編集に応じて 'MozAmadeus Mozart the Third' → 'MAmadeus Mozart the Third' len=25 と変化、UIEditingInput が編集中 / 非編集を返した。プローブと一時接続は削除済み (grep で残り 0 を確認、.meta も無し)
  - tools\shot_verify.bat (Release、MYE_SHOT_SKIP_FXAA/TAA=1) → ui_widgets 以外の全 golden が許容内 (最大 maxDiff 5 の 1 枚は既存の tol=12 内、他は 0)。ui_widgets は WIRED ボタン分 (diffPixels 2800 = 100x28、worst (220,299)) で maxDiff 235 → 期待どおりなので --update は使わず tests\actual\ui_widgets.png のみ golden へコピー。更新後の再撮影はしていない (コピー元は最終コードで撮った actual と同一バイト)
  - MYE_REPLAY_JOBS=3 tools\replay_verify.bat → "all 24 jobs passed" (ui ペア PASS を含む)
  - --hash-dump で ui ペアの tick 659 を確認 → UiEventHandler の UiEventDemo が clickCount=1 / lastClickValue=7 / clickOrder=12 / submitCount=1 / endCount=2 / changeCount=3 / lastTextLength=25 / lastFromIndex=177 (WiredButton) で、配線がハッシュへ入っている
  - tools\net_verify.bat → PASS (ABI 版ハンドシェイクを含む)
  - Inspector 画面: Release の Editor を --ui-demo --select <名> --height 3000 --lang ja|en --frames 90 --screenshot で撮影 (スクラッチ作業ディレクトリから)。WiredButton 選択ではパネルが下端で切れ配線ブロックの 2 行目以降が見えなかったため、一時的に UiEventHandler へ 3 件 (正常 / 未宣言名 + 値を起こせない要素 / 空メッセージ + InputField 無し) を足して撮影 (撮影後に revert、再ビルド済み)。ja では件 1 は注意なし、件 2・3 に黄色の注意アイコン、「+ イベントを追加」ボタンが出ることを目視。en の画像も生成したが読み取り確認は ja のみ。画像: C:\Users\akita\AppData\Local\Temp\claude\s\851732843554\scratchpad\insp_ja.png / insp_en.png (WiredButton 選択の ja は同 scratchpad の旧 insp_ja を上書きしたため残っていない)
  - 触っていないもの: クリップボード・IME。editor_settings.json は生成されていない (確認済み)、imgui.ini は変更なし
自己採点 (1-5):
  - 仕様適合: 4 — 必須項目はすべて実装・検証。ただし「同一 tick に 2 つの欄が確定する場合」は TickEvents の単一 EntityID 制約で片方のみ (仕様範囲外)、Inspector の en 画像の目視は未実施、warning icon の画像は UiEventHandler 経由 (WiredButton 選択の画像は切れた)
  - 正しさ: 4 — selftest・replay (24 ジョブ)・hash-dump・net・C# 実走・v37 拒否を実行。Inspector の操作 (Undo / ▼ の選択 / 「+」「×」) は GUI 操作で通していない (描画の目視のみ)
  - コード品質: 4 — 純関数 + 既存キュー再利用で経路を増やしていない。InspectorWindow.cpp の DrawUIEventsBlocks が長め (約 170 行)
  - テスト: 4 — 登録・発火順・実 UI 出来事・ABI・tick 経路 (非 Play) まで。UI_MESSAGES の取り込み (MessageNames) とホットリロードでの再取り込みは selftest では未検査 (HeadlessSim から ScriptHost を引く口が無いので足していない)
不安・質問:
  - 1 tick に確定できる入力欄は TickEvents.submitted / endEdited の単一 EntityID のため 1 つ (sub-11 由来)。複数欄の同時確定を配線できるようにするなら TickEvents を配列化する別サブが必要か
  - R7 (ホットリロードで messageNames を入れ直す) はコード上は clear → emplace としたが selftest で実走していない。追加するなら HeadlessSim に ScriptHost の読み取り口を足す判断が要る
  - Inspector で警告アイコンが付くと「メッセージ名」の見出しが狭くなって切れる (ja)。レイアウト調整を入れるか
  - 受け手無し WARN を C# Ready のときは抑止した判断 (偽陽性回避 vs 見逃し) の可否
触ったファイル:
  src/Engine/Core/Ecs/Components.h, src/Engine/Core/Ecs/Components.cpp, src/Engine/Core/Localization/LocalizationTable.inl, src/Engine/Engine/Replay/SimSnapshot.h, src/Engine/Engine/UI/UIEvents.h (新規), src/Engine/Engine/UI/UIEvents.cpp (新規), src/Engine/Engine/UI/UIEventsSelfTest.cpp (新規), src/Engine/Engine/UI/UISelfTest.h, src/Engine/Engine/UI/UISelfTest.cpp, src/Engine/Engine/UI/UIInputField.h, src/Engine/Engine/UI/UIInputField.cpp, src/Engine/Engine/Loop/TickRunner.h, src/Engine/Engine/Loop/TickRunner.cpp, src/Engine/Engine/Loop/EngineLoop.cpp, src/Engine/Engine/Loop/HeadlessSim.h, src/Engine/Engine/Loop/HeadlessSim.cpp, src/Engine/Engine/Script/EngineApiTable.cpp, src/Engine/Engine/Script/ScriptHost.h, src/Engine/Engine/Script/ScriptHost.cpp, src/Engine/Engine/Demo/DemoContentUi.cpp, src/Shared/EngineAPI.h, src/Shared/ScriptTypes.h, src/Shared/ScriptAPI.h, src/Scripting/Interop.cs, src/Scripting/MyeScript.cs, src/GameLogic/Scripts/UiEventDemo.cpp (新規), src/Editor/Windows/Scene/InspectorWindow.h, src/Editor/Windows/Scene/InspectorWindow.cpp, src/Editor/Widgets/EditorComponentCatalog.cpp, src/Editor/SelfTest/PartSelfTest.cpp, tools/check_rules.ps1, tests/golden/ui_widgets.png
  (生成物: build/Engine.vcxproj(.filters), build/GameLogic.vcxproj(.filters) は gen_project_files.ps1 の出力で、新規 4 ファイルを含む。コミットには含める必要あり)
申し送り:
  - ABI 番号: v38 = 212 スロット、TypeId 次は 106 (UIEvents = 105)、SimSnapshot v82 / .rep v9 / net v6 は不変
  - 製品の版 (kEngineVersion) は上げていない (ブランチ上のため)
  - 既存: selftest modalsynth FAIL、GameLiftFlowSelfTest.cpp C4244 (今回のビルドでは警告として出ていない)

## フィードバック履歴
- round 1 (2026-12-13): OK
  - should 3 件を sub-15 のやること 0. へ持ち越した。
    - WARN の抑止を、呼び先単位の C# 判定にする。
    - Inspector で、注意アイコンが付くと「メッセージ名」の見出しが切れるのを直す。
    - R7 (ホットリロードで宣言名を入れ直す) の手動確認。
  - nit: en の Inspector 画像は目視していない。Undo / ▼ / + / × の GUI 操作も未確認。UiEventDemo の登録フィールド名が長くて切れる。いずれも reviewer の確認対象。
