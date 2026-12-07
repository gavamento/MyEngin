# sub-02: 描画グループと表面上書きのグループ範囲

- 依存: sub-01
- 状態: 未着手
- 往復: 0

## やること
spec §4.2「RenderGroupComponent」と §4.1 の「グループ = 自分と祖先の RenderGroup の OR」。

1. `RenderGroupComponent` (TypeId 102、`uint8_t mask` + `reserved[3]`、**kComponentNoHash**) を `Components.h` 末尾に足し、`RegisterBuiltinComponents` の末尾で登録 (TypeId の決定論 = 固定順)
2. 実効値の関数 (自分と祖先全部の OR。`Tags::EffectiveMask` と同じ走り方)。描画側で毎アイテム祖先を辿る費用を見て、必要ならフレーム内キャッシュ (決定的なキー = entity index)
3. Inspector: 8 個のトグル (「グループ 1」〜「グループ 8」、Tr()) で編集できる。通常のコンポーネント編集なので Undo が効く
4. `kSimSnapshotVersion` 82 → 83 (`SimSnapshot.h` の履歴コメントに v83 を足す)。**先に「足すと World 節のカラム生バイトが変わるか」を実測**し、変わらないなら上げずに理由を実装メモへ (M101 の CameraOwner は上げていない — その事実もあわせて記録。M101 自体は直さない)
5. sub-01 の解決関数のグループ範囲を有効にし、`CollectDrawables` で実効グループマスクを渡す
6. SelfTest

## やらないこと (このサブでは)
- マスクパス・ポストの物単位 (sub-03)
- ルック窓のグループ割当ボタン (sub-05)
- スクリプトからのグループ操作 (ABI 変更なし)
- グループの名前

## 触る場所 (planner の見立て)
- `src/Engine/Core/Ecs/Components.h/.cpp` (TypeId 101 `CameraOwnerComponent` の後ろ)
- `src/Engine/Engine/Replay/SimSnapshot.h` と、版を固定している SelfTest (`AcousticAudioSelfTest.cpp:126` のように `kSimSnapshotVersion == 82` を直書きしている箇所を grep)
- WorldHasher が NoHash を飛ばすこと (`WorldHasher.cpp`)
- Inspector の汎用コンポーネント描画 (ビットマスクの欄の表示に専用の描き方が要るか確認)
- `LocalizationTable.inl`
- sub-01 の解決関数と `RenderSystem::CollectDrawables`

## 受け入れ条件 (このサブ)
1. TypeId 102 で登録され、`--selftest` の TypeId 固定表 (あれば) が通る — SelfTest
2. 付けても外しても WorldHash が変わらない — SelfTest (WorldHasher)
3. シーン保存 → 読み込みで mask が往復する。0 のときの保存形式は既存の NoHash コンポーネントの前例に揃える — SelfTest
4. 実効値 = 自分と祖先の OR (親 G1 + 子 G3 → 子の実効 = G1|G3) — SelfTest
5. SimSnapshot が v83 (または上げない根拠の実測) — SelfTest / 実装メモ
6. 表面上書きのグループ範囲で、グループに入れた物だけが変わる (WARP 描画) — SelfTest
7. 既存シーンの絵と replay が変わらない — `--selftest-full` + `tools\replay_verify.bat`

## 検証コマンド
- ビルド (Debug / Release)
- `bin\x64\Debug\Editor.exe --selftest` → `--selftest-full`
- `tools\check_rules.ps1`
- `tools\replay_verify.bat`

## 実装メモ (coder が追記)

## フィードバック履歴
