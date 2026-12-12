# sub-06: GameView の解像度プリセット (固定解像度・縦持ち・ユーザー定義)

- 依存: なし
- 状態: OK (commit 6e45c86f)
- 往復: 1

## やること
spec 4.1「A7. GameView の解像度プリセット」。

1. `kAspects` (`GameViewWindow.cpp:140-142`) を、種類 (Free / 比率 / 固定解像度) を持つプリセットの表に置き換える。組み込みの並びは spec 4.1 A7 のとおり。コンボの中は区切り線で「比率」「固定解像度」「ユーザー定義」を分ける。
2. 比率: 今と同じ (表示寸法に縦横比を合わせて黒帯、RT = 表示寸法)。固定解像度: RT = その寸法 (`desiredW_/H_`)、表示はパネルに縦横比を保って収める。拡大しない (パネルより小さければ等倍で中央)。縮小しているときだけタイトル行に「縮小 0.50x」(Tr、書式は `%.2fx`)。
3. マウス: `gameArea_` (InputRect) は**表示領域**のまま (`RebaseSurfaceToArea` で surf = 表示 px)。キャンバスは縦横比だけで決まるのでヒットは表示と一致する — それを確認する。
4. ユーザー定義: 「追加...」で小さなポップアップ (名前・種類・幅・高さ、幅高さは 1..8192)、選択中のユーザー定義に「削除」。
5. `EditorSettings` に選択 (組み込みは安定した ID 文字列、ユーザー定義は名前) とユーザー定義の一覧を保存・起動時に復元。`GameViewWindow::OnImGui` は今 settings を受け取らない (`EditorApp.cpp:1062`) ので渡す口を作る。
6. 選択が変わったら sub-01 の板の縦横比が追従する (RT 寸法の共有経由。sub-01 より先に実装した場合は何もしない)。

## やらないこと (このサブでは)
- 倍率スライダ (Unity の Scale)、Low Resolution Aspect Ratios、端末の安全領域。

## 触る場所 (planner の見立て)
- `src/Editor/Windows/Scene/GameViewWindow.h/.cpp` (cpp:140-171 の比率と黒帯、cpp:190 の InvisibleButton、cpp:232-258 の gameArea_)
- `src/Editor/EditorSettings.h/.cpp`、`src/Editor/EditorApp.cpp`
- `LocalizationTable.inl`

## 受け入れ条件 (このサブ)
spec 5. の 19〜20。
1. コンボの絵 (ja / en)、1920x1080 固定で縮小表示の絵と倍率表示、1080x1920 の縦長の絵、ユーザー定義の追加後の再起動で残る。
2. 固定解像度 (縮小表示) で `--ui-demo` の Toggle を押して当たる (実操作か、合成入力の一時プローブで `UIInteractionState.hovered` を表示位置と照合)。
3. `check_rules` / ビルド 0 警告。sim は触らない (replay は不要)。

## 検証コマンド
- ビルド Debug / Release、`check_rules`、一時プローブ + `--screenshot` (★エディタの窓付き起動はリポジトリ外の作業ディレクトリで)

## 実装メモ (coder が追記)

SELF_EVAL: sub-06 (round 1)
実装:
  - src/Editor/App/EditorSettings.h/.cpp — `gameViewPreset` (id 文字列、既定 "free") と `gameViewUserPresets` (名前・種類・幅・高さ) を追加。Load は壊れた 1 件 (名前空・重複・1..8192 外・型違い) だけ捨てる。
  - src/Editor/Windows/Scene/GameViewWindow.h/.cpp — `GameViewPreset` (Free / Ratio / Fixed) と純関数 (`GameViewBuiltinPresets` / `ResolveGameViewPreset` / `CanAddGameViewUserPreset` / `ComputeGameViewLayout`)。`kAspects` と `aspectMode_` を廃止し、コンボを区切り線付き (比率 / 固定解像度 / ユーザー定義 / 追加...) にした。ユーザー定義の選択中だけ「削除」ボタン、「追加...」はポップアップ (名前・種類・幅・高さ)。縮小中はツールバー右端に「縮小 0.46x」。
  - src/Editor/App/EditorApp.cpp — `gameView_.SetEditorSettings(&settings_)` (Inspector と同じ流儀)。
  - src/Engine/Core/Localization/LocalizationTable.inl — `GameView_Res*` 16 件 (ja / en)。
  - src/Editor/Windows/Look/LookSelfTest.cpp — 設定の往復・壊れた項目・id 解決・追加可否・レイアウトの selftest 11 件。
技術解説:
  - 技術: プリセット = 種類 (Free / Ratio / Fixed) + 寸法の値型。id 文字列 ("free" / "ratio:16:9" / "res:1920x1080" / "user:<名前>") で保存するので、並びを変えても選択が壊れず、見つからない id (ユーザー定義を消した後など) は Free に倒れる。固定解像度は RT = 指定寸法、表示 = `shrink = clamp(min(availW/w, availH/h), 0, 1)` で縮小のみ (Q7 の裁定どおり拡大しない)。表示寸法は整数へ floor する。
  - コード: `ComputeGameViewLayout(preset, availW, availH)` が ImGui 非依存で `{imageW, imageH, renderW, renderH, shrink}` を返す。`OnImGui` は ImGui のコンボ → 解決 → レイアウト → `desiredW_/H_ = renderW/H` → `OnRenderViews` が RT を作る、の順。表示矩形 (imgSize) は従来どおり `InvisibleButton` と `gameArea_` に渡る。
    ```cpp
    const float shrink = std::clamp((std::min)(fitX, fitY), 0.0f, 1.0f);
    layout.imageW = shrink >= 1.0f ? w : std::floor(w * shrink);   // 等倍はちょうど w
    layout.renderW = preset.w;                                     // RT は常に指定寸法
    ```
    マウスは `gameArea_` = 表示矩形のまま。EngineLoop が `RebaseSurfaceToArea` で surf = 表示 px にし、sim は `CanvasOfInput(surfW, surfH)` で縦横比だけからキャンバスを解く (UILayout.cpp:498 `CanvasSize` は screen / ref の比で、絶対 px に依らない)。選択枠のアウトラインも `imgSize / rt` と canvas.scale で既に表示 px へ換算しているので変更不要。
  - 選ばなかった案: (1) 固定解像度で `gameArea_` を RT 寸法にする — ImGui の表示と食い違い、InputRect が画面外へ出る。(2) 設定を `GameViewWindow` 内の static / ImGui の ini に持つ — 個人設定で再起動後に残す要件に対し EditorSettings が既存の置き場。(3) 倍率スライダ — スコープ外。
  - 前提・落とし穴: `OpenPopup` は `BeginCombo` の中で呼ぶとコンボのポップアップの子になり、コンボが閉じると一緒に消えるので、フラグで持ち出して `EndCombo` の後に呼ぶ。コンボは `ImGuiComboFlags_HeightLargest` (既定は 8 行で切れて固定解像度が見えない)。RT の寸法が固定になると SceneView の板の縦横比と Inspector のプリセット解決は `LastRenderSize` 経由で自動追従 (RT は 1 フレーム遅れで変わる)。Windows の `small` マクロに注意 (テストの変数名に使えない)。
仕様との差分:
  - [追加] ユーザー定義の一覧表示に寸法を添える ("Phone  (1080x2340)")。種類が見た目で分からないため。コンボの閉じた表示は名前だけ。
  - [追加] 「追加...」ポップアップは名前欄へ自動フォーカス、名前が空のうちは警告を出さず OK だけ無効 (入力途中の誤警告を避ける)。名前重複・範囲外は警告 + OK 無効。
  - [追加] 縦持ちの組み込み (9:16, 1080x1920, 1170x2532) のラベルに Tr 注記「(縦持ち)」を付けた。
  - [追加] 固定解像度の画像位置は整数画素へ揃える (等倍でぼかさないため)。Free / 比率は従来のまま。
  - [逸脱] 倍率表示は「タイトル行の右」ではなくツールバー行の右端 (Game 窓のタイトルは ImGui の窓タイトルで描画を差し込めないため)。
検証:
  - Debug / Release の Editor.vcxproj ビルド → 0 error。M111 由来の警告 0 (既知の xutility C4244 = GameLiftFlowSelfTest のみ Release で出る)。
  - tools\check_rules.ps1 → 0 error, 72 warning (すべて既存の規則 7 / 17)。
  - `MYE_SELFTEST_ONLY=look Editor.exe --selftest` → ALL PASSED (新規 11 件を含む)。`Editor.exe --selftest` (リポジトリ直下) → 134 suites, 1 failed (FAIL 行なし。引き継ぎにある既知の modalsynth と推定。未切り分け)。※scratch で実行すると assets が無く 5 件落ちる (cwd 依存、リポジトリ直下では出ない)。
  - 実画面 (Editor.exe --ui-demo --width 1600 --height 900 --screenshot、scratch\run をカレント、`assets\editor_settings.json` で選択を与え、一時プローブで Game タブをクリック): 1920x1080 固定で RT 1920x1080 / 表示 880x495 / 「Scaled down 0.46x」、1080x1920 で縦長 + 0.26x、コンボの ja / en の絵、追加ポップアップ (ja)。画像は scratchpad\run の fhd.png / combo_en.png / combo_ja.png / add_ja.png / portrait.png / restart.png / del.png。
  - ユーザー定義の追加 (名前 Tablet を一時プローブで入力 → OK) → 保存され選択が user:Tablet に、再起動すると選択が残る (コンボ表示「16:9」→ 名前表示に修正済み、「削除」ボタンあり)。削除 → ユーザー定義から消え、選択が free に戻って保存された (assets\editor_settings.json を確認)。
  - 受け入れ 2 (当たり判定): 合成入力プローブ (EngineLoop の CaptureSnapshot 後へ一時挿入、Mask / Rebase は本物の経路) で、固定 1920x1080 の縮小表示 (表示 880x495、area=(333,125)) にて client (358,366) → hovered=ToggleGroupA (表示矩形 (349.5,358.8)-(487.0,377.1))、(358,388) → ToggleGroupB (380.8-399.1)、(1100,300) → GridCellLabel ((1082.8,286.3)-(1108.5,312.0)) = いずれも表示位置の矩形の内側。**Toggle の isOn が実際に反転するところまでは未観測**: --ui-demo は Dropdown が開いていて Modal Blocker (UIInteraction.cpp:378) が全クリックを Dropdown へ吸うため、押下は pressed=WidgetDropdown になった (hover と同じ `under` なので判定経路は共通だが、Toggle の押下そのものは未確認)。
  - 一時プローブ (ImGuiRenderer.cpp / EngineLoop.cpp / GameViewWindow.cpp の TEMPPROBE) は全て撤去済み (git checkout + grep で残り 0 を確認)。生成した assets\editor_settings.json と .meta は削除済み (作業前に存在しないことを確認済み)。
  - --selftest は ctx が絡む GameView の OnImGui 自体は通さない (純関数と設定のみ)。
自己採点 (1-5):
  仕様適合: 4 — 項目 1〜6 を実装。倍率表示の位置の逸脱 1 件を差分に記載。
  正しさ: 4 — レイアウト・保存・復元・追加/削除・hover の位置一致を実画面と selftest で確認。Toggle 押下の実反転は未観測。
  コード品質: 4 — 純関数に分離、既存流儀 (SetEditorSettings、LookSelfTest の往復) に合わせた。OnImGui のコンボ部がやや長い。
  テスト: 4 — 設定の往復・壊れた入力・解決・レイアウト 6 ケースを selftest 化。ImGui 部は実画面のみ。
不安・質問:
  - Toggle の押下 (isOn 反転) を --ui-demo でどう確かめるか。Dropdown が開いたままで Blocker が吸う。別シーン / Dropdown を閉じた状態での確認が必要なら planner の判断をください (hover と press は同じ `under`)。
触ったファイル:
  - C:\HAL\MyEngin\src\Editor\App\EditorSettings.h
  - C:\HAL\MyEngin\src\Editor\App\EditorSettings.cpp
  - C:\HAL\MyEngin\src\Editor\App\EditorApp.cpp
  - C:\HAL\MyEngin\src\Editor\Windows\Scene\GameViewWindow.h
  - C:\HAL\MyEngin\src\Editor\Windows\Scene\GameViewWindow.cpp
  - C:\HAL\MyEngin\src\Editor\Windows\Look\LookSelfTest.cpp
  - C:\HAL\MyEngin\src\Engine\Core\Localization\LocalizationTable.inl
  - C:\HAL\MyEngin\plans\m111-ugui\sub-06.md (実装メモ)
申し送り:
  - 合成入力の一時プローブは、sim 側のマウスは Win32 由来 (ImGui の AddMousePosEvent では sim に届かない) ので EngineLoop の `pointerCarry.AddTo` の後に挿す。`--screenshot` は撮影モードで生マウスを中立化するため、hover の絵は撮れず log で照合した。
  - `--ui-demo` の Dropdown は開いたまま (Modal Blocker) なので、UI の押下テストにはそのままでは向かない。
  - GameView の `FocusGame` / Game タブ前面化の CLI は無く、`--ui-demo` の撮影では Scene タブが前面 (一時プローブでタブをクリックした)。sub-01 の `--scene-view-ui` と同様の常設フラグは本サブでは足していない。
  - minor: 縦持ち等の組み込み名は ja でも「1080x1920 (縦持ち)」と数字に注記のみ。

## フィードバック履歴
- round 1: VERDICT OK (planner、2026-12-13)。受け入れ条件 19・20 を満たす。20 は、固定解像度で縮小表示しているときの hovered が表示上の矩形と一致することで判定した。押下も hovered と同じ `under` を通るので、位置の換算の証明としてはこれで足りる。Toggle の isOn が実際に反転するのは reviewer の実操作で確かめる。倍率表示をツールバーの右端に置いた逸脱は受け入れる。nit: selftest の 1 failed が modalsynth と同じものかは、sub-15 の全体検証で切り分ける
