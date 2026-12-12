# sub-14: Inspector で UI イベントを配線 (OnClick など) + ABI v38

- 依存: sub-11
- 状態: 未着手
- 往復: 0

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

## フィードバック履歴
