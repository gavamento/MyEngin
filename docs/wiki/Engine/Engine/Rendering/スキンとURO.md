# Rendering — スキンのパレットキャッシュと URO

| 項目 | 内容 |
|---|---|
| 対象ソース | [`SkinPaletteCache.h`](../../../../../src/Engine/Engine/Rendering/SkinPaletteCache.h) / [`.cpp`](../../../../../src/Engine/Engine/Rendering/SkinPaletteCache.cpp)、[`RenderSystem.cpp`](../../../../../src/Engine/Engine/Rendering/RenderSystem.cpp) の `EvaluateSkinPalette` / `AcquireSkinPalette` / `RunPaletteJobs` |
| 層 | Engine |
| 関連する仕様 | [ADR-029](../../../../adr/ADR-029-render-optimization.md) 決定 4-2・決定 5、[engine_spec.md](../../../../../engine_spec.md) §6 |
| 確認したコミット | `2863e97` |

スキンメッシュ（骨で変形するメッシュ）の描画準備を説明する。ボーンパレット（骨ごとのスキニング行列の配列）の評価、ビュー間のキャッシュ、URO（Update Rate Optimization、画面で小さいキャラのアニメ更新を間引く最適化）、全姿勢を包む保守的 AABB を扱う。

## 1. 役割

- スキン 1 体のボーンパレットを、描画側で評価する（`EvaluateSkinPalette`）。ポーズは描画専用で、`SkinnedMeshComponent` は `kComponentNoHash` である。
- Scene View と Game View が同じキャラのパレットを 2 回作らないよう、ビュー間でパレットを共有する（`SkinPaletteCache`）。
- 画面で小さいスキンのパレットを数 tick に 1 回だけ作り直す（URO）。
- 視錐台判定のために、全クリップの全姿勢を包む箱を (モデル, メッシュ) ごとに 1 回だけ計算して持つ（`SkinBoundsCache`）。

シミュレーション側のポーズ評価（部位追従、IK、ラグドール）には触れない。ADR-029 決定 5-1 は、sim に入れてカメラ距離で間引くとリプレイやネット対戦で結果が割れるので、描画のパレットだけを間引く、と説明している。

次は受け持たない。

- アニメーション再生・クリップ評価（`ComputeBonePalette` など）→ [Animation](../Animation/README.md)
- ラグドール → [Physics/Ragdoll](../Physics/Ragdoll/README.md)
- 保守的 AABB の計算本体（`ComputeSkinnedLocalAabb`、`SkinBoundsCache`）は `src/Engine/Renderer/Mesh/SkinBounds.h` にある。

## 2. 全体図

```mermaid
flowchart TD
    A["CollectDrawables ステージ2<br>uroSize を計算"] --> B["ステージ3 直列<br>AcquireSkinPalette"]
    B --> C{"skinPaletteCache_.Find"}
    C -->|"当たり"| D["reused を数える<br>既存エントリを返す"]
    C -->|"外れ"| E["Claim でエントリ確保<br>PaletteJob を積む"]
    D --> F["paletteBinds に記録"]
    E --> F
    F --> G["RunPaletteJobs 並列<br>EvaluateSkinPalette"]
    G --> H["item.bones と boneCount を接続"]
```

検索と確保は直列段だけで行い、`palette` への書き込みだけを並列段が行う。エントリは `std::deque` に入れるので、`push_back` でアドレスが動かない。

## 3. 主要な型

### 3.1 `UroTier` と `kUroTiers`

| メンバー | 型 | 意味 |
|---|---|---|
| `minScreenSize` | `float` | この値以上なら `interval` を使う（外接球の画面高さ比） |
| `interval` | `uint32_t` | パレットを作り直す間隔 [tick] |

`kUroTiers` の値と、1080p の画面高さに対する画素数の目安（ソースのコメントの値。画素差を測って決めた値ではなく、目視で調整する前提の初期値）:

| `minScreenSize` | `interval` [tick] | 更新頻度 | 画素数の目安 |
|---|---|---|---|
| 0.05 | 1 | 60 Hz（毎 tick） | 54 px 以上 |
| 0.02 | 2 | 30 Hz | 22 px 以上 |
| 0.008 | 4 | 15 Hz | 9 px 以上 |
| 0.0 | 8 | 7.5 Hz | それ未満 |

### 3.2 `SkinPaletteCache::Entry`

| メンバー | 型 | 意味 |
|---|---|---|
| `entity` | `EntityID` | 持ち主 |
| `model` | `AssetID` | スケルトンモデル |
| `pose` | `SkinnedMeshComponent` | パレットを作ったときのポーズ入力 |
| `alpha` | `float` | 作ったときの補間 alpha（補間しないときは 1） |
| `window` | `int64_t` | URO の窓の先頭 tick（間引かないときは作った tick） |
| `interval` | `uint32_t` | 作ったときの URO 間隔 |
| `evalTick` | `uint64_t` | 作った tick |
| `cacheable` | `bool` | false = ECS のポーズ入力だけでは決まらない（ラグドール）。再利用しない |
| `valid` | `bool` | 有効か |
| `lastUsedView` | `uint64_t` | 最後に使われた `viewCounter_`（掃除用） |
| `palette` | `std::vector<XMFLOAT4X4>` | ボーンパレット |

### 3.3 `SkinPaletteCache::Request`

| メンバー | 型 | 意味 |
|---|---|---|
| `entity` / `model` | `EntityID` / `AssetID` | 鍵 |
| `sm` | `const SkinnedMeshComponent*` | ポーズ入力 |
| `alpha` | `float` | 補間 alpha（補間しないときは 1） |
| `simTick` | `uint64_t` | 今の sim tick |
| `interval` | `uint32_t` | URO の間隔。1 = 毎 tick |
| `cacheable` | `bool` | false なら再利用しない |

### 3.4 `SkinPaletteCache` のメンバー

| メンバー | 型 | 意味 |
|---|---|---|
| `entries_` | `std::deque<Entry>` | エントリ本体 |
| `slotByIndex_` | `std::vector<int32_t>` | `entity.index` → `entries_` の添字（-1 = なし） |
| `freeSlots_` | `std::vector<int32_t>` | 空きスロット |
| `viewCounter_` | `uint64_t` | `BeginFrame` ごとに 1 増える |
| `liveCount_` | `size_t` | 確保済みエントリ数 |

### 3.5 `RenderSystem::PaletteJob`

| メンバー | 型 | 意味 |
|---|---|---|
| `entity` | `EntityID` | 対象 |
| `sm` / `model` | `const SkinnedMeshComponent*` / `const SkinnedModel*` | 入力 |
| `entry` | `SkinPaletteCache::Entry*` | 出力先（ジョブ間で互いに素） |
| `alpha` | `float` | 補間 alpha |
| `rawBoneCount` | `size_t` | `kMaxBones` で切る前の骨の数（超過の警告用） |

## 4. 主要な関数

### 4.1 URO の純関数（`SkinPaletteCache.h`）

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `UroUpdateInterval(screenSize)` | 画面での大きさ → `kUroTiers` を上から見て最初に `screenSize >= minScreenSize` となる段 → 間隔 [tick] |
| `UroEligible(sm, ragdollActive)` | `!ragdollActive && !IsPoseBlending(sm)`。ラグドール作動中と、クリップ・層を混ぜている最中は毎 tick 作り直す |
| `UroPhase(entityIndex)` | `entity.index` に murmur3 の `fmix32` を掛けた値（位相） |
| `UroIsUpdateTick(simTick, entityIndex, interval)` | `interval <= 1` なら true。そうでなければ `(simTick + UroPhase(entityIndex)) % interval == 0` |
| `UroWindowStart(simTick, entityIndex, interval)` | 窓の先頭 tick。`interval <= 1` なら `simTick`。そうでなければ `simTick - (simTick + phase) % interval`。tick が小さいと負になりうるので `int64_t` で返す |

位相を `fmix32` で散らす理由は、ADR-029 決定 5-3 とヘッダのコメントにある。`entity.index` をそのまま使うと、1 体で複数のエンティティを作るローダ（`ModelLoader` は 1 体 20 エンティティ）で index が 20 刻みになり、interval が 2 や 4 のキャラの位相が全員揃って更新が 1 tick に集中する。乱数ではなく決定的な整数ミックスを使う。

### 4.2 `SkinPaletteCache::Find` / `Claim` / `BeginFrame` / `Clear`

- `Find(req)`: `slotByIndex_[entity.index]` のエントリが `Reusable` なら、`lastUsedView = viewCounter_` にして返す。そうでなければ `nullptr`。
- `Claim(req)`: スロットが無ければ空きスロットかデッキ末尾から確保し、`liveCount_` を増やす。`Request` の値でエントリの鍵を書く（`pose = *req.sm`、`window = UroWindowStart(...)`、`evalTick = req.simTick`、`valid = true`）。`palette` は呼び出し側が埋める。
- `BeginFrame()`: `viewCounter_` を 1 進める。`kSweepViews`（512）の倍数のときだけ、`lastUsedView + 512 <= viewCounter_` のエントリを解放する（`palette` を空の vector と `swap`、スロットを `freeSlots_` へ）。
- `Clear()`: 全部捨てる。

呼び出し元: `RenderSystem::CollectDrawables`（`BeginFrame`）、`AcquireSkinPalette`（`Find` / `Claim`）、`ResetRenderHistory`（`Clear`）。

### 4.3 `RenderSystem::AcquireSkinPalette`

入力: `World`、エンティティ、`SkinnedMeshComponent`、`SkinnedModel`、`uroScreenSize`、`jobs`、`reused`。出力: エントリへのポインタ。

1. `Request` を作る。`alpha` は `prevWorld != nullptr && interpAlpha < 1` なら `interpAlpha`、そうでなければ 1。`simTick` は `RenderSystem::simTick`。`cacheable` はラグドール作動中でないこと。
2. `interval = (enableAnimUro && UroEligible(sm, ragdollActive)) ? UroUpdateInterval(uroScreenSize) : 1`。
3. `Find` に当たれば `reused` を加算して返す。外れたら `Claim` して `PaletteJob` を `jobs` に積み、エントリを返す。

呼び出し元: `CollectDrawables` のステージ 3（画面内のスキン）、`RenderCascadeShadows` と `AllocateShadowAtlas`（画面外のスキンで、カスケード・タイルに入るもの）。

### 4.4 `EvaluateSkinPalette` と `RunPaletteJobs`

`EvaluateSkinPalette(world, e, sm, model, alpha, palette)` は純関数で、`world` を読むだけである（ジョブから呼べる）。時刻は `sm.timeTicks / 60.0` 秒である。評価の経路は 3 つある。

| 条件 | 経路 |
|---|---|
| `RagdollComponent` があり `active` | `SampleSkinnedLocals` → `ragdoll::BuildBonePaletteFromLocals`（剛体が置いた部位の `LocalTransform` から組む） |
| `UsesLocalsPath(sm)`（クロスフェード中、ポーズプログラムあり） | `SampleSkinnedLocalsInterpolated(model, sm, alpha, locals)` → `ComputeBonePaletteWithOverrides`。ポーズプログラムの時刻は、ワールド行列と同じ条件で前 tick と補間する。ラグドールの枝は補間しない（剛体が置いた部位と骨がずれないように） |
| 上のどちらでもない | `ComputeBonePalette(model, sm.clip, timeSec, palette)`（M18 の経路） |

骨の数が `kMaxBones` を超えたら切り捨てる。シェーダの定数バッファが `kMaxBones` 固定のためである。戻り値は切る前の骨の数である。

`RunPaletteJobs(world, jobs)` は `jobs::System().ParallelRanges(jobs.size(), 4, ...)` で並列に評価する。粒度の 4（`kPaletteGrain`）は、数個では起動コストの方が高く、パレット 1 体の評価は骨数 x クリップのサンプルでそれなりに重いためである。評価後に直列で、`rawBoneCount` が `kMaxBones` を超えたモデルについて、モデルごとに 1 回だけ警告ログを出す（`boneOverflowWarned_`）。並列段ではログを書かない。

## 5. アルゴリズム解説

### 5.1 再利用の判定（`Reusable`）

`Reusable(e, req)` は次の順で判断する。

1. `valid`、`cacheable`（エントリ・要求の両方）、`entity`、`model` のどれかが合わなければ false。
2. 入力が同じなら再利用する。`e.alpha == req.alpha && SameRenderPoseInputs(e.pose, *req.sm)`。入力が同じなら、いつ作ったパレットでも今作り直したものと同じだからである。
3. `req.interval <= 1` なら false（間引かないリクエストは古いポーズのパレットを使わない）。
4. 間引き: `window = UroWindowStart(req.simTick, ...)` が現在より前（更新 tick ではない）で、`e.window == window`、`e.interval == req.interval`、`e.evalTick != req.simTick` なら true。窓の途中では、同じ窓で作ったパレットをそのまま使う（補間しない）。同じ tick に作ったものは除く。tick が進まない編集中にポーズが変わったときは、作り直して見た目に反映するためである。

`SameRenderPoseInputs` は、シミュレーション側の `SamePoseInputs` に、使用層の `prevTimeQ` / `stepQ`（描画補間用の量）を足した等価判定である（ADR-029 5-4）。

### 5.2 URO の窓と履歴依存

LOD のヒステリシスと URO の窓は、「その run でどの tick を描いたか」という描画の履歴に依存する（ADR-029 5-5）。窓の途中で初めて見えたキャラは、その tick のポーズでパレットを作る。同じ run・同じ撮影手順なら再現するが、シークや巻き戻しの直後は、連続再生と比べて遠景のキャラの姿勢が最大 `interval - 1` tick ずれうる（見た目だけで sim には入らない）。履歴を捨てる契機は ADR-029 の 5-5 節に 4 つ挙がっている。`ReleaseGpu`、状態復元の後、シーン読み込み、`simTick` の巻き戻り（`CollectDrawables` が検出して `ResetRenderHistory`）である。

### 5.3 保守的 AABB（`SkinBoundsCache`）

スキンはバインドポーズの AABB が姿勢を包まない。`ComputeSkinnedLocalAabb`（`SkinBounds.h`）は次のように箱を作る。

- 全クリップの全キーフレーム（キーの間は 1/30 秒刻み）とバインドポーズで、各ボーンに影響する頂点の箱（バインド空間）を骨行列で動かし、その和集合を取る。スキニングは頂点位置の凸結合（重みの和が 1）なので、骨ごとの箱の和集合が姿勢の全頂点を包む。
- 余白は最長辺の半分（下限 5 cm）。クリップ間のブレンドと、2 ボーン IK・足の接地が作る、どのキーフレームにも無い姿勢の分である。
- 重みが全 0 の頂点は、バインド位置のまま含める。重みを持たないメッシュは頂点の AABB になる。

結果は (モデル, メッシュ) の組ごとに初回の描画で 1 回だけ計算してキャッシュする。登録の通番 `revision` が変わったら計算し直す（ホットリロード）。属性の数が合わない、または結果が非有限のときは `nullptr` を返し、呼び出し側は常に可視として扱う。ラグドール作動中も常に可視である（`CollectDrawables` が `box = nullptr` にする）。

ADR-029 の記述では、箱は実アセットでバインド高の 2.4〜2.9 倍と緩い。余白は IK・ブレンドへの安全側の値で実測ではない。画面端の判定が甘いだけで正しさには影響しない。パレットを評価する前に判定できるため、画面外のキャラのパレット評価を省ける。

## 6. 前提と落とし穴

- **キャッシュの寿命**: `RenderItem::bones` は `SkinPaletteCache::Entry::palette` を指す。エントリのアドレスは `Render` の間だけ有効である。`BeginFrame` の掃除は 512 回の `Render` ごとなので、1 回の `Render` の間にエントリが解放されることはない。
- **直列と並列の分担**: `Find` / `Claim` / `BeginFrame` は直列段だけで呼ぶ。並列段が書くのは `PaletteJob::entry->palette` だけである。
- **決定性**: URO は `simTick` と `entity.index` だけで更新 tick を決める。実時間と描画フレーム数を使わないので、決定的撮影で同じ絵になる。`simTick` は `EngineLoop` が毎フレーム設定する。
- **ラグドールとクロスフェード**: 間引かない。ラグドールはキャッシュにも使わない。
- **オクルージョン**: スキンの `RenderItem` には `worldAabbMin` / `worldAabbMax` を載せない（`hasWorldAabb = 0`）。保守的 AABB が IK で外へ出うるので、GPU オクルージョンでは常に描く（ADR-029 決定 3-1）。
- **CSM のフィット**: 視錐台の外のスキンも、バインドポーズの world AABB をフィットに入れ続ける（[収集とカリング.md](収集とカリング.md) 5.3 節）。

## 7. テスト

| テスト | 固定している性質 |
|---|---|
| [`SkinPaletteCacheSelfTest.cpp`](../../../../../src/Engine/Engine/Rendering/SkinPaletteCacheSelfTest.cpp) | 5% 以上は毎 tick、2% 以上は 2 tick、0.8% 以上は 4 tick、それ未満は 8 tick。8 tick の間に interval 4 の更新がちょうど 2 回来る。窓の先頭は直近の更新 tick で、tick が小さいと負になりうる。20 刻みの index でも位相が散る。ラグドール・クロスフェード・2 層以上の混合では間引かない。キャッシュの鍵（時刻・クリップ・補間 alpha・モデル・世代・ラグドールで当たりが外れる）。窓の途中は同じパレットを使い、次の更新 tick で作り直す。確保数の計上と掃除。`BoxScreenSize` の式。LOD の履歴を捨てた直後の段 |
| [`SkinBoundsSelfTest.cpp`](../../../../../src/Engine/Engine/Rendering/SkinBoundsSelfTest.cpp) | 手組みの鎖で全クリップの全 tick と、クリップ間のブレンドの全頂点が箱に入る。バインドの箱だけでは外れる頂点が出る（検査が空振りでない）。箱の決定性。重みなしの頂点の保持。重みなしメッシュは頂点の AABB。壊れた入力は拒否する。キャッシュは組ごとに 1 回だけ計算し、再登録で計算し直す。1 姿勢の箱（エディタの選択枠・Focus 用）。実アセット（FBX）で全クリップの全 tick の頂点が箱に入る |

## 8. 関連

- [収集とカリング.md](収集とカリング.md)、[影とライト.md](影とライト.md)、[RenderSystem.md](RenderSystem.md)
- [ADR-029](../../../../adr/ADR-029-render-optimization.md)
