# sub-02: 描画グループと表面上書きのグループ範囲

- 依存: sub-01
- 状態: OK (commit 987a307b)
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

SELF_EVAL: sub-02 (round 1)
実装:
  - src/Engine/Core/Ecs/Components.h/.cpp: `RenderGroupComponent` (TypeId 102、`uint32_t mask`、kComponentNoHash)。RegisterBuiltinComponents の末尾 (CameraOwner の後ろ) で登録
  - src/Engine/Engine/Scene/RenderGroups.h/.cpp (新規): `BitOf` / `OwnMask` / `EffectiveMask` (自分 + 祖先の OR) / `AnyInWorld` (存在の門)
  - src/Engine/Engine/Rendering/RenderSystem.cpp: `CollectDrawables` の item 構築で `item.groupMask` に実効マスクを渡す。グループ範囲の行が有効かつ RenderGroup がワールドに 1 つでもあるときだけ祖先を辿る
  - src/Editor/Windows/Scene/InspectorWindow.cpp: RenderGroup.mask を「グループ 1〜8」の 8 トグルで描く (Collider.mask と同じ自前 Undo、マルチ選択は全対象へ)。EditorComponentCatalog に「描画グループ」、LocalizationTable に `Insp_RenderGroupName`
  - src/Engine/Engine/Replay/SimSnapshot.h: 版は 82 のまま。上げない根拠を履歴コメントへ
  - SelfTest: SurfaceOverrideSelfTest.cpp (TestRenderGroup + WARP の S8 + スキンのグループ)、SimSnapshotSelfTest.cpp (RenderGroup の往復)
技術解説:
  - 技術: 存在の門 (existence gate) — 描画の収集ループは物ごとに祖先を辿る費用を払わないよう、「グループ範囲の surface 行が有効」かつ「RenderGroup を持つ物がワールドに 1 つでもある」ときだけ `EffectiveMask` を呼ぶ。RenderCulling (`anyRenderCulling`) と同じ作法。フレーム内キャッシュは作っていない (測っていない。門が閉じていれば費用 0、開いても O(祖先の深さ) の GetComponent だけで、sub-03 で物単位ポストが同じ関数を使うときに実測して要るか決める)
  - 技術: SimSnapshot の World 節 = アーキタイプごとに (型 ID 列, 要素サイズ, エンティティ, カラム生バイト) を書く形式。**新しい型は、それを持つ物が居ない限り 1 バイトも出ない**。読む側 (`World::SnapshotRead`) は `types[i] >= registry.Count() || sizes[i] != Desc.size` を検査して拒否するので、102 を含む blob を旧版 (v82) が誤って読むことはない (黙って壊れず、明示的に失敗する)。だから版は上げない。M101 の CameraOwner (TypeId 101) が上げていないのも同じ理由。M99f (v82) は「NoHash の型もカラム生バイトで往復する」という仕組み自体の変更だったので上げた
  - コード: `RenderGroups::EffectiveMask` — `for (cur = e; !cur.IsNull(); cur = world.GetParent(cur)) mask |= OwnMask(cur)`。`Tags::EffectiveMask` と同じ走り方。`OwnMask` は `mask & 0xFF` で上位 24 ビットを無視する (保存ファイルに範囲外のビットが混ざっても判定が壊れない)
  - コード: RenderSystem.cpp の item 構築
    ```cpp
    item.tagMask = overrideNeedsTags ? Tags::EffectiveMask(world, e) : 0;
    item.groupMask = overrideNeedsGroups ? RenderGroups::EffectiveMask(world, e) : uint8_t{ 0 };
    ```
    `overrideNeedsGroups` は surface 行のループ中に `entry.scope == SurfaceScope::Group` で立て、ループ後に `&& RenderGroups::AnyInWorld(world)` で絞る。`ResolveSurfaceOverride` は sub-01 で Group 対応済みなので無改造。スキンも同じ item 経路を通るのでグループ範囲がそのまま効く
  - コード: Inspector — `DrawField` の UInt32 分岐に `RenderGroup.mask` を足し、`m ^ (1u << i)` を `undo.Record` で全対象へ書く。ownUndo 判定にも足した (足さないと呼び出し側の HandleEditUndoMulti が二重に積む)
  - 選ばなかった案: (a) 仕様どおり `uint8_t mask + reserved[3]` で持つ — リフレクションに UInt8 が無く、足すと ScriptHost / SchemaCodegen / JsonUtil / ManagedHost の switch 全部に波及する。UInt32 を uint8_t のオフセットに当てるとリザーブ領域への書き込みが型パンニングになる。4 バイト・同じ位置・同じサイズで `uint32_t` にした。(b) 8 個の bool — Inspector は楽だが「実効値の OR」が 8 回の走査になり、sub-03/05 のマスク演算も面倒
  - 前提・落とし穴: RenderGroup は NoHash だが**保存はされる** (シーン JSON)。実効値は祖先から継承するので、親に付ければ子のメッシュ全部に効く。グループ番号は 1〜8 (0 = 全体と別物: `BitOf(0) = 0`)。Inspector の編集は Undo に積むが、ルック窓のグループ割当ボタン (sub-05) はこのサブの範囲外
仕様との差分:
  - [逸脱] `RenderGroupComponent` の宣言を `uint8_t mask; uint8_t reserved[3]` ではなく `uint32_t mask` にした — リフレクション (FieldType) に UInt8 が無く、足すと波及が大きい。サイズ 4・オフセット 0 は同じで、意味があるのは下位 8 ビット (判定側が `& 0xFF`)。スクリプト ABI・保存形式のキー名は仕様どおり (`mask`)
  - [追加] `Engine/Engine/Scene/RenderGroups.h/.cpp` を新規ファイルにした (仕様の「実効値の関数」の置き場。Tags.h と同じ階層)
  - [追加] `RenderGroups::AnyInWorld` (存在の門)。仕様の「必要ならフレーム内キャッシュ」の代わりに、まず祖先を辿る機会自体を減らした
  - [逸脱] SimSnapshot を 83 に上げなかった (仕様は「実測で決める」、sub は「変わらないなら上げずに理由」)。根拠は上記の技術解説と SimSnapshotSelfTest (RenderGroup を持つ blob が v82 のまま往復する)。実測の限界: 基点 (v82 コミット) のバイナリを別に作って blob を byte 比較してはいない。World 節の書式はコード読み (`World::SnapshotWrite/Read`) と、RenderGroup 無しの既存 SimSnapshot / replay_verify が無変更で通ることで確認した
  - [追加] EditorComponentCatalog に「描画グループ」(Add Component の棚 Rendering)、`Insp_RenderGroupName` (Tr)
検証:
  - ビルド Debug (MyEngine.sln、MSBuild) → 成功。Release は `tools\replay_verify.bat` が内部でビルドして成功
  - `tools\gen_project_files.ps1` → build/Engine.vcxproj(.filters) 更新 (RenderGroups.cpp/.h)
  - `Editor.exe --selftest` (MYE_SELFTEST_ONLY=surfaceoverride,surfaceoverriderender,simsnapshot,worldhasher) → 4 suites 0 failed (TestRenderGroup: TypeId 102・NoHash・往復・実効値、S8 グループ範囲、スキンのグループ範囲)
  - `Editor.exe --selftest-full` → 149 suites, 2 failed = modalsynth / terminalconpty (申し送りの既知分。基点から落ちている疑い、合否に数えない)。他 147 PASS
  - `tools\check_rules.ps1` → 0 error / 69 warning (既存の rule 7・17 の WARN のみ)
  - `tools\replay_verify.bat` (MYE_REPLAY_JOBS=3) → 24 jobs all passed、17 シーンの replay 一致 + snapshot round-trip + jobs A/B + time travel + rule check
  - Inspector の見た目 (8 トグルの並び・Undo の実操作) は未確認 (画面は起動していない)
自己採点 (1-5):
  仕様適合: 4 — 6 項目とも実装・検証済み。`uint32_t` への逸脱と SimSnapshot を上げない判断は差分欄に明記 (planner の確認待ち)
  正しさ: 4 — WARP の描画テスト (Forward/Deferred、親のグループ継承、後勝ち、スキン) と WorldHash/往復/replay_verify で確認。Inspector の実操作と Undo は目視していない
  コード品質: 4 — Tags と同じ作法で小さく足した。Inspector 分岐は既存の Collider.mask の複製に近い
  テスト: 4 — 受け入れ 1〜7 を自動で踏んだ。Inspector 描画自体にテストは無い
不安・質問:
  - `uint32_t mask` への変更 (仕様は uint8_t + reserved[3]) と、SimSnapshot を上げない判断を planner に確認したい。sub-05 の「全ビット 0 になったら外す」は RenderGroup を付けたまま mask 0 の状態 (Inspector で全部外した) とどう揃えるか (Inspector 側は mask 0 のコンポーネントを残している。Tags::SetOwnMask のような「0 ならコンポーネントごと外す」規則は未導入)
触ったファイル:
  - src/Engine/Core/Ecs/Components.h
  - src/Engine/Core/Ecs/Components.cpp
  - src/Engine/Core/Localization/LocalizationTable.inl
  - src/Engine/Engine/Scene/RenderGroups.h (新規)
  - src/Engine/Engine/Scene/RenderGroups.cpp (新規)
  - src/Engine/Engine/Rendering/RenderSystem.cpp
  - src/Engine/Engine/Rendering/SurfaceOverride.h
  - src/Engine/Engine/Rendering/SurfaceOverrideSelfTest.cpp
  - src/Engine/Engine/Replay/SimSnapshot.h
  - src/Engine/Engine/Replay/SimSnapshotSelfTest.cpp
  - src/Editor/Windows/Scene/InspectorWindow.cpp
  - src/Editor/Widgets/EditorComponentCatalog.cpp
  - build/Engine.vcxproj
  - build/Engine.vcxproj.filters
申し送り:
  - sub-03 (ポストの物単位) は `RenderGroups::EffectiveMask` / `AnyInWorld` をそのまま使える。マスクパスで毎フレーム全物に呼ぶなら、このサブでは測っていないフレーム内キャッシュ (entity index キー) の要否をその時に実測すること
  - sub-05 のグループ割当は `RenderGroupComponent::mask` を直接書けばよい (UInt32 の下位 8 ビット)。全ビット 0 でコンポーネントを外す規則は sub-05 側で決める
  - AcousticAudioSelfTest.cpp:126 の `kSimSnapshotVersion == 82` は据え置き (上げていない)

## フィードバック履歴
- round 1: VERDICT OK (planner 2026-12-07)。uint32_t mask と SimSnapshot 据え置きを仕様側で受け入れ (spec §4.2・§8)。Inspector の 8 トグルの実操作確認は sub-05 の 6b へ
