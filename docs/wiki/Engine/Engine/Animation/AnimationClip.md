# Animation — プロパティクリップ（AnimationClip）とスプライト列

| 項目 | 内容 |
|---|---|
| 対象ソース | [`Animation.h`](../../../../../src/Engine/Engine/Animation/Animation.h) / [`Animation.cpp`](../../../../../src/Engine/Engine/Animation/Animation.cpp)、[`SpriteAnim.h`](../../../../../src/Engine/Engine/Animation/SpriteAnim.h) / [`SpriteAnim.cpp`](../../../../../src/Engine/Engine/Animation/SpriteAnim.cpp) |
| 層 | Engine |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §12.2（M14 / M18 / M22 / M89 の行）、§10.13（スプライト列）。ソースのコメントは補間係数の根拠として「spec 11.3」を挙げる。`AnimatorComponent` は [`Components.h`](../../../../../src/Engine/Core/Ecs/Components.h) |
| 確認したコミット | `2863e97` |

このページは、`.anim.json` のクリップ（コンポーネントのフィールドを時間で動かすもの）と、`.spriteanim.json` のスプライト列を説明する。
骨格アニメ（`SkinnedMeshComponent`）は別系統で、[SkinningAndPose.md](SkinningAndPose.md) に書く。ステートマシンは [AnimatorController.md](AnimatorController.md)。

## 1. 役割

`AnimationClipAsset` は、アニメータ配下のエンティティが持つ任意のコンポーネントのフィールドを、キーフレームで駆動するデータである。
トラック 1 本が「どのエンティティの、どのコンポーネントの、どのフィールドか」を持つ。値は最大 4 個の `float` に統一して保持する。

- `Float` / `Float2` / `Float3` / `Float4` / `Quat` / `Color` のフィールドだけを駆動できる（`FieldFloatCount` が 0 を返す型は駆動しない）。
- 補間は `Linear` と `Step` の 2 種類だけ。カーブエディタは範囲外とヘッダに書かれている。
- 時刻はすべて整数の Tick。補間係数は整数 2 つの比なので、プラットフォームに依存しない。

受け持たないこと。

- ステート間のブレンドと遷移 → [AnimatorController.md](AnimatorController.md)
- 骨格クリップ（`SkeletalClip`）のサンプリング → [SkinningAndPose.md](SkinningAndPose.md)

## 2. 型

### 2.1 `AnimKey` / `AnimTrack` / `AnimationClipAsset`

`AnimKey`

| メンバー | 型 | 意味 |
|---|---|---|
| `tick` | `int32_t` | キーの時刻（クリップ先頭からの Tick） |
| `value` | `std::array<float, 4>` | 値。使う要素数は `AnimTrack::compCount` |

`AnimTrack`

| メンバー | 型 | 意味 |
|---|---|---|
| `target` | `uint64_t` | アニメータ配下の DFS 順の番号。0 がアニメータ自身 |
| `component` / `field` | `std::string` | 保存と表示に使うコンポーネント名とフィールド名 |
| `interp` | `AnimInterp` | `Linear`（0）または `Step`（1） |
| `comp` | `ComponentTypeId` | 読み込み時に解決した型 ID。未解決は `kInvalidComponentType`（実行時にスキップ） |
| `offset` | `uint32_t` | 読み込み時に解決したフィールドのバイト位置 |
| `type` | `FieldType` | 読み込み時に解決したフィールド型 |
| `compCount` | `uint32_t` | 使う `float` の数（1〜4） |
| `keys` | `std::vector<AnimKey>` | `tick` 昇順 |

`AnimationClipAsset` は `hash`（`AnimationLibrary` のキー）、`name`、`path`、`lengthTicks`（既定 60 Tick）、`tracks` を持つ。

不変条件は次のとおり。

- `keys` は `FromJson` が `tick` の昇順に並べ直すので、サンプリング側は昇順を前提にできる。
- `offset` は保存しない。実行時には `ResolveTrackOffset` が毎回レジストリから引き直す（後述）。

### 2.2 `AnimationLibrary`

`std::unordered_map<uint64_t, AnimationClipAsset> clips_` を持つ登録表。キーは `HashForPath` が返す値で、`assetkey::Resolve(NormalizePathKey(path))` である。
移動・改名されたアセットは `.meta` の GUID がキーになり、未移動のアセットはパスのハッシュと同じ値になる（ソースのコメント: M30c）。

| 関数 | 入力 → 出力 | 備考 |
|---|---|---|
| `LoadFromFile(path)` | `.anim.json` → `hash`（失敗は 0） | JSON のパース失敗と形式不正は `MYE_LOG_WARN` を出して 0 を返す |
| `Register(path, clip)` | クリップ → `hash` | `clip.hash` と `clip.path` を上書きし、`name` が空ならファイル名から作る |
| `SaveToFile(hash)` | `bool` | `WriteFileReplacing` で書き換える。親ディレクトリは作る |
| `Get` / `GetMutable` / `Contains` | | |
| `Enumerate()` | `std::vector<AnimClipEntry>` | `name` 昇順に並べ直す（ハッシュの反復順を外へ出さない） |
| `ToJson` / `FromJson` | | 静的関数 |

`FromJson` は `component` 名を `ComponentRegistry::FindByName` で、`field` 名を `ComponentDesc::fields` の名前一致で解決する。
解決できないトラックは `comp = kInvalidComponentType` にして残す。実行時にスキップされるだけで、保存し直しても名前は失われない。

## 3. 全体図

```mermaid
flowchart LR
    J[".anim.json"] -->|"FromJson"| A["AnimationClipAsset"]
    A --> L["AnimationLibrary"]
    L -->|"Get(hash)"| S["AnimationSystem::Update"]
    L -->|"Get(clipHash)"| C["AnimatorControllerSystem"]
    S --> P["ApplyClipPose"]
    C --> P
    C --> B["ApplyClipPoseBlended"]
    P --> T["SampleTrackInto"]
    T --> V["SampleTrackValues"]
    T --> R["ResolveTrackOffset"]
    P --> W["World のコンポーネント"]
```

## 4. 主要な関数

### 4.1 `SampleTrackValues(track, time, out[4])`

入力はトラックと整数の時刻、出力は 4 要素の `float`。`out` は最初に 0 で埋める。キーが無ければそのまま返る。

1. `time <= keys.front().tick` なら先頭キーの値、`time >= keys.back().tick` なら末尾キーの値（範囲外はクランプ）。
2. それ以外は、`time < keys[k+1].tick` となる最初の `k` を線形探索で求める。
3. `interp == Step` または `b.tick == a.tick` なら `a` の値をそのまま返す。
4. それ以外は補間係数 `f` を求めて補間する。

式は次のとおり。`a`、`b` は区間の両端のキー。

```text
f = (time - a.tick) / (b.tick - a.tick)      （整数 2 つの比を float に変換）
通常の型:  out[i] = a.value[i] + (b.value[i] - a.value[i]) * f
Quat:      out    = XMQuaternionSlerp(a.value, b.value, f)
```

計算量はキー数 `n` に対して O(n)（線形探索）。キー数は小さい前提で、二分探索にはしていない。
`Quat` だけが球面線形補間（slerp）で、`Color` と `Float4` は成分ごとの線形補間になる。

### 4.2 `ResolveTrackOffset(track, offset)`

トラックの `comp`、`field`、`type`、`compCount` を、レジストリの `ComponentDesc` と突き合わせ、フィールドの `offset` を返す。
次の条件がすべて成立したときだけ `true` を返す。

- `track.comp < registry.Count()`
- フィールド名が一致し、`track.type == field.type` かつ `track.compCount == FieldFloatCount(field.type)`
- `field.offset <= desc.size` かつ `compCount * sizeof(float) <= desc.size - field.offset`

最後の条件は、壊れたデータでコンポーネントの外へ書き込まないための境界検査である。型が食い違うトラックは、書き込まずにスキップする。

### 4.3 `SampleTrackInto(comp, track, time)`

`ResolveTrackOffset` で位置を引き、`SampleTrackValues` の結果を `comp + offset` から `compCount` 個の `float` として書く。
フィールドの型を問わず `float` 配列として書くため、`Quat` と `Color` も同じ経路を通る。

### 4.4 `ApplyClipPose(world, animator, clip, time)`

入力はワールド、アニメータのエンティティ、クリップ、時刻。

1. `ForEachInSubtree`（[`HierarchyWalk.h`](../../../../../src/Engine/Core/Ecs/HierarchyWalk.h)）で、アニメータ自身を先頭にして子孫を DFS（前順）に並べた `std::vector<EntityID>` を作る。
2. 各トラックについて、`comp` が無効、`keys` が空、`target` が範囲外のものを飛ばす。
3. `world.GetComponentRaw(idx[target], comp)` で生ポインタを取り、`SampleTrackInto` で書く。

`target` は DFS の番号なので、子の並びを変えるとトラックの対象が変わる。呼び出し元は `AnimationSystem::Update`、`AnimationSystem::Evaluate`、`AnimatorControllerSystem::Update` である。

### 4.5 `ApplyClipPoseBlended(world, animator, from, timeFrom, to, timeTo, blend)`

1. `from` を `ApplyClipPose` で完全に適用する（下地になる）。
2. `to` の各トラックを `SampleTrackValues` で評価し、書き込み先の「今の値（= `from` の結果）」と `blend` で混ぜる。
   `Quat` は `XMQuaternionSlerp(今の値, 新しい値, blend)`、それ以外は `dst[i] + (bv[i] - dst[i]) * blend`。

`blend = 0` で `from`、`1` で `to`。呼び出し側（`AnimatorControllerSystem::Update`）は `transitionTick / transitionDuration` を渡す。
`from` が書かないフィールドを `to` が書く場合、混ぜる相手は「その時点でコンポーネントに入っている値」になる。ヘッダは「両クリップが同じフィールドを animate する前提」と明記している。

### 4.6 `AnimationSystem`

`Update(world, lib)`: `AnimatorComponent` を持つ全エンティティを `ForEachArchetype` で走査する。

1. `IsEntityActive` が偽のものを飛ばす。`playing == false` も飛ばす。
2. `lib.Get(anim->clip.value)` が無ければ飛ばす。
3. `ApplyClipPose(world, e, *clip, anim->timeTicks)` で現在位置のポーズを書く。
4. `AdvanceTime` で `timeTicks` を `speed` 進める。

`AdvanceTime(a, length)` の規則は次のとおり（`length <= 0` なら何もしない）。

| 条件 | `loop` が真 | `loop` が偽 |
|---|---|---|
| `timeTicks >= length` | `timeTicks %= length` | `timeTicks = length`、`playing = false` |
| `timeTicks < 0`（逆再生） | `((t % length) + length) % length` | `timeTicks = 0`、`playing = false` |

`Evaluate(world, lib, animator, timeTicks)` は編集プレビュー用で、時刻を進めずに 1 つのアニメータをサンプルする（呼び出し元は Editor の `AnimationWindow`）。
`AnimatorComponent` が存在しないシーンでは `ForEachArchetype` が何も回さないので、完全な no-op になる。既存シーンのリプレイは変わらない。

## 5. スプライト列クリップ（`SpriteAnim`）

`.spriteanim.json` は、コマ（`SpriteAnimFrame`）の列である。コントローラのステートが `sprite` で参照し、`Sprite2DComponent::sprite` を書く（[AnimatorController.md](AnimatorController.md) §7）。

| メンバー（`SpriteAnim`） | 型 | 意味 |
|---|---|---|
| `hash` | `uint64_t` | `SpriteAnimLibrary` のキー（GUID） |
| `name` / `nameHash` | `std::string` / `uint64_t` | コントローラの `clipEvents` のキー。`HashStr(name)` |
| `path` | `std::wstring` | ファイルパス |
| `frames` | `std::vector<SpriteAnimFrame>` | `sprite`（`SpriteLibrary` の `AssetID`）と `ticks` |
| `frameEnds` | `std::vector<int32_t>` | 導出値。コマ `i` の終わり（排他、累積 Tick） |
| `lengthTicks` | `int32_t` | 導出値。`Σticks`。コマが無ければ 0 |

定数は `kMaxSpriteAnimFrames = 4096`（コマ数）と `kMaxSpriteAnimFrameTicks = 100000`（1 コマの Tick 数）。
ヘッダのコメントによれば、4096 × 100000 が `int32` に収まるように選んだ値である。

- `RebuildDerived()` は `frames` から `frameEnds`、`lengthTicks`、`nameHash` を作り直す。`frames` を書き換えたら呼ぶ。
- `SpriteAnimLibrary::Sanitize` は、コマ数を 4096 以下に切り詰め（`MYE_LOG_WARN`）、各 `ticks` を `[1, 100000]` に丸めてから `RebuildDerived` を呼ぶ。
- `SpriteAnimLibrary::FromJson` は `"spriteanim"` キーが無い JSON を `false` で拒否する（別の資産を黙ってスプライト列に読まないため）。`ticks` は `int64_t` で読んでから丸める。
- `SpriteAnimFrameAt(anim, time)` は、`time` を `[0, lengthTicks - 1]` に丸め、`std::upper_bound(frameEnds, t)` で最初に `frameEnds[i] > t` になる `i` を返す。計算量は O(log コマ数)。コマが無ければ -1。
- 現在のコマは時刻からの整数演算だけで決まる導出値で、sim 状態ではない。ワールドハッシュの対象外で、「再生時に同じ資産がある」前提（ヘッダのコメント。`physmat` と同じ扱い）。
- `SpriteAnimLibrary` の内部は `std::map<uint64_t, SpriteAnim>` で、列挙順がハッシュの反復順に依存しない。`Enumerate()` は名前昇順（同名は `hash` 昇順）に並べる。
- `spriteanim::Install` / `Library` / `Resolve` は、`physmat::` と同じ流儀のモジュール注入。`EngineLoop` と `HeadlessSim` が起動時に `Install` し、終了時にライブラリの破棄前に外す。

## 6. 前提と落とし穴

- **補間係数は整数の比。** `SampleTrackValues` は時刻と `tick` を整数で引き算してから `float` に変換する。浮動小数点の累積を持たない。
- **`Quat` 以外の回転表現は slerp されない。** `Float4` や `Color` は成分ごとの線形補間になる。
- **`ApplyClipPoseBlended` の混ぜ相手は現在値。** `from` が書かないフィールドは、前の Tick までに残っていた値と混ざる。
- **`target` は DFS の番号。** プレハブの子の並びを変えるとトラックが別のエンティティを指す。範囲外の `target` は黙って捨てられる。
- **`AnimatorComponent` と `AnimatorControllerComponent` を同じエンティティに付けると両方が書く。** `TickRunner` は `animationSystem.Update` を先、`controllerSystem.Update` を後に呼ぶので、後者が勝つ（呼び出し順は [README.md](README.md) §3）。
- `AnimationLibrary` の `unordered_map` の反復順は外へ出ていない（`Enumerate` が整列する）。

## 7. テスト

`AnimationClip` 単体の専用 SelfTest は無い。`AnimatorControllerSelfTest.cpp` の「(3) クリップが実際にポーズを書いている」と「(M39a) clip サブ参照の GUID round-trip」が、サンプリングと保存形式を通して間接的に確かめている。詳細は [README.md](README.md) §9。

## 8. 関連

- [README.md](README.md)（Animation モジュールの全体）
- [AnimatorController.md](AnimatorController.md)
- [engine_spec.md](../../../../../engine_spec.md) §12.2、§10.13
- [Core/Ecs](../../Core/Ecs/README.md)（`ComponentRegistry`、`FieldDesc`）
