# sub-04: ルックの重ね (LookOverride) と FxStackLibrary

- 依存: sub-01
- 状態: 未着手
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

## フィードバック履歴
