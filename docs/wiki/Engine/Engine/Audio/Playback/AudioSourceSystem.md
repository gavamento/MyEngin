# AudioSourceSystem — ECS から `AudioSystem` を駆動する

| 項目 | 内容 |
|---|---|
| 対象ソース | [`AudioSourceSystem.h`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSourceSystem.h) / [`AudioSourceSystem.cpp`](../../../../../../src/Engine/Engine/Audio/Playback/AudioSourceSystem.cpp) |
| 層 | Engine（出力レーン） |
| 関連する仕様 | [ADR-017](../../../../../adr/ADR-017-acoustic-audio.md)（音響 × オーディオ）、[engine_spec.md](../../../../../../engine_spec.md) |
| 上位ページ | [Playback/README.md](README.md) |
| 確認したコミット | `2863e97` |

`AudioSource` / `AudioListener` コンポーネントをフレームごとに 1 回処理して [AudioSystem](AudioSystem.md) を駆動する。ECS を読むのはこのクラスだけ（`AudioSystem` は `World` を知らない）。決定論レーンの外にあり、sim へは書き戻さない。乱数は専用の `Pcg32`（`rng_`）で、`world.Rng()`（RNG state が world hash の対象）には触れない。

## 1. 全体図

```mermaid
flowchart TD
    TICK["TickRunner の !resim ブロック<br>PushWaveShot / PushModalImpact"] --> Q["pendingShots_<br>pendingModalImpacts_"]
    EL["EngineLoop<br>tick ループ後・transformSystem.Update 前"] --> UP["AudioSourceSystem::Update"]
    Q --> UP
    UP --> L["リスナー確定<br>audio.SetListener"]
    L --> P["リスナー場 UpdateAcousticProbe"]
    P --> R["部屋の残響<br>SetReverbOverride"]
    R --> S["音源ループ<br>MakeSourcePlay + ShapeAcousticSpatial"]
    S --> W["鳴る波 MakeWaveShotPlay"]
    W --> M["モーダル衝突音 MakeModalShotPlay"]
    S --> AS["AudioSystem<br>Play / ApplyVoiceSpatial / SetVoiceVolume"]
    W --> AS
    M --> AS
```

## 2. 主要な型

### 2.1 `AudioSourceSystem` のメンバー

| メンバー | 型 | 意味 |
|---|---|---|
| `states_` | `vector<SourceState>` | 音源ごとの非決定論レーン状態。コンポーネントには持たせない（シリアライズ・Undo・コピペの対象外）。音源はせいぜい数十（voice 上限 64）なので `StateFor` は線形探索 |
| `listenerVel_` | `VelocitySample` | リスナーの速度推定 |
| `listenerEntity_` / `listenerOverride_` | `EntityID` | 現在のリスナーと、スクリプト v8 `SetListenerEntity` の指定（`kNullEntity` = 自動） |
| `lastTick_` / `lastTickValid_` | `uint64_t` / `bool` | 0-tick フレームを丸ごと省くための直前 tick |
| `rng_` | `Pcg32` | 専用乱数。コンストラクタで `Seed(0x4D796541754Full)` |
| `acousticField_` | `const AcousticField*` | 音響の場。読むだけ。`SetAcousticField` の配線点は `EngineLoop` の 1 か所 |
| `acProbe_` / `acStats_` | `AcousticProbe` / `AcousticAudioStats` | リスナー場と統計 |
| `pendingShots_` | `vector<PendingWaveShot>` | 一発再生のキュー。上限 `kMaxPendingShots`（64） |
| `roomT_` / `roomValid_` / `roomAppliedT_` / `roomApplied_` | `float` / `bool` / `float` / `bool` | 部屋の残響の補間パラメータ（平滑化後）と適用済み状態 |
| `modalLibrary_` ほか `modal*` | | Deep-Modal 衝突音の配線とログ設定（§4.3） |
| `modalStates_` | `vector<ModalEntityState>` | 発音元ごとの最後に鳴らした tick（クールダウン判定用）。`EntityID` 昇順の sorted vector |
| `modalSlots_[32]` | `ModalClipSlotState[kModalClipSlots]` | 合成クリップのラウンドロビン池。`endTick` は自前で見積もった終了予定 tick（鳴っている音を切らないための保守的な予約） |

### 2.2 `SourceState`

| メンバー | 型 | 意味 |
|---|---|---|
| `entity` | `EntityID` | |
| `voice` | `AudioHandle` | 鳴っているボイス |
| `vel` | `VelocitySample` | ドップラー用の速度推定 |
| `variationIndex` / `volJitter` / `pitchJitter` | `int` / `float` / `float` | 再生開始時に 1 回だけ抽選した値（毎フレーム引き直さない） |
| `started` | `bool` | `playOnAwake` を撃ったか。非アクティブ化で戻る |
| `seen` | `bool` | 今フレーム見かけたか（掃除用） |
| `shape` | `AcousticShapeState` | 遮蔽・回折の平滑化状態（[Spatial/AcousticAudio.md](../Spatial/AcousticAudio.md)） |

### 2.3 定数

| 定数 | 値 | 意味 |
|---|---|---|
| `kMaxPendingShots` | 64 | 1 フレームに溜められる一発再生。超過は捨てて `acStats_.shotsDropped` を数える |
| `kMaxPendingModalImpacts` | 64 | 同、衝突インパクト。超過は `modalStats_.dropped` |
| `kMaxModalShotsPerTick` | 4 | 1 回の `Update` で鳴らすモーダル衝突音の上限 |
| `kModalClipSlots` | 32 | 合成クリップ池のスロット数 |

## 3. `MakeSourcePlay` — アセット既定 + コンポーネント上書き

`MakeSourcePlay(asset, src, audio, variationIndex, volJitter, pitchJitter, outDesc, outSpatial)` は、`.sound.json` の既定に `AudioSourceComponent` の上書きを載せる純関数。XAudio2 にも ECS にも触れない。規則はこの 1 本だけ（二重実装しない）。毎フレームの更新（Inspector の編集を即反映するため）と再生開始の両方がこれを通る。

| 項目 | 規則 |
|---|---|
| 2D 部分 | `MakePlayDesc`（[SoundAsset](SoundAsset.md)）で作る |
| `volume` | `clamp(desc.volume * max(src.volume, 0), 0, 1)`。`src.mute != 0` なら 0 |
| `pitch` | `clamp(desc.pitch * pitchMul, 1/kMaxFreqRatio, kMaxFreqRatio)`。`src.pitch <= 0` は 1 扱い |
| `loop` / `priority` | `src.loop >= 0` / `src.priority >= 0` ならコンポーネント値、負値ならアセット既定 |
| `bus` | `src.bus` が非空で `audio.FindBus` が解決できればコンポーネント値。解決できない名前はアセット既定のまま（黙って無音にしない） |
| 3D 系 | `src.overrideAttenuation != 0` のときだけコンポーネントの値（`spatialBlend`、`minDistance`、`maxDistance`、`rolloff`、`dopplerScale`、`reverbSend`）。それ以外はアセット値。`spatialBlend` は `[0, 1]` へクランプ |
| `outSpatial.pitch` | `outDesc.pitch`（ドップラーはこの比に乗る） |

## 4. 主要な関数

### 4.1 `Update(world, audio, sounds, tickIndex, fixedDt, simulateScripts)`

呼び出し元は `EngineLoop`（`audioSources.Update(...)` の直後に `audioSystem.Update(dt)`）。位置は「tick ループ後・フレーム末の `transformSystem.Update()` より前」で固定される。ドップラーの速度推定が「直前 tick で確定した `WorldMatrix`」の tick 差分を前提にしているため（ヘッダのコメント）。

手順:

1. キューを先に取り出す。`pendingShots_` と `pendingModalImpacts_` をローカルへ `swap` して空にする。どの早期 return よりも前に行う。後ろに置くと、記録・検証中に溜まった波がサスペンド明けに一斉に鳴る。
2. `!audio.IsReady() || audio.IsSuspended()` なら return（決定論契約 2: 記録・検証中は 3D 計算も `playOnAwake` も走らせない）。状態はそのまま残す。
3. `tickIndex == lastTick_` なら return。0-tick フレームは丸ごと省く（`WorldMatrix` は tick 内でしか更新されず、Runtime は数千 fps で回る）。
4. `acDTicks = tickIndex - lastTick_`（最小 1）を、`lastTick_` を上書きする前に取る。平滑化の歩幅で、1 固定にするとフレームレート依存になる。
5. リスナー: `ListenerFromEntity`（v8 の指定）→ 駄目なら `FindListener`。リスナーが替わったら速度推定を仕切り直す。`UpdateVelocitySample` で速度を求めて `audio.SetListener`。
6. 音響の調整卓 `FindAcousticAudio` を 1 個選ぶ。`acOn = 調整卓あり && acousticField_ != nullptr`。`acOn` なら `UpdateAcousticProbe` でリスナー場を焼く（リスナー確定の後・音源ループの前。後ろだと同じフレームの voice が違う場を見る）。焼き直した回数と所要時間（`steady_clock`）を `acStats_` へ積む。リスナーがなければ `acProbe_.valid = false`。
7. 部屋の残響（§4.4）。
8. 音源ループ（§4.2）。
9. 鳴る波（§4.3）、モーダル衝突音（§4.5）。
10. `Sweep(audio)`: `seen == false` の `SourceState` を捨て、鳴っていたボイスは `audio.Stop`（消えた音源の音を残さない）。

### 4.2 音源ループ

`AudioSourceComponent` と `WorldMatrixComponent` を持つアーキタイプを `ForEachArchetype` で走査する。各音源で:

1. `StateFor(e)`、`seen = true`。`sounds.Get(src->sound.value)` が null か `IsEntityActive` が false なら、鳴っていれば止めて `started = false`、`vel` と `shape` を落として次へ（再アクティブ化で `playOnAwake` がもう一度効く）。
2. `asset->stream`（BGM）: 2D のストリーミングレーン。`simulateScripts && playOnAwake && !started` で `PlayMusicSound`。失敗（ファイル未解決）なら `started` を立てず次フレームで再挑戦。`stream` の `AudioSource` を 2 つ置くと後勝ちでクロスフェードする。定位・減衰・ドップラー・遮蔽の対象外。
3. 再生開始: `simulateScripts && playOnAwake && !started && !voice.Valid()` なら `StartSource`。クリップ未ロードの間は失敗して次フレーム再挑戦する。ただしバリエーションが 1 つもないアセット（`variationIndex < 0`）は打ち切る。
4. `MakeSourcePlay` で実効パラメータを毎フレーム引き直す。
5. ドップラー: `spatial.dopplerScale > 0` なら `UpdateVelocitySample` の速度を使う。0 なら推定ごとスキップし、位置と tick だけ追随させる（後で有効化されたときに巨大な差分を食わないため）。
6. `acOn` なら `ShapeAcousticSpatial` で整形し、`desc.volume` に `gain` を掛ける（[Spatial/AcousticAudio.md](../Spatial/AcousticAudio.md)）。`acOn` でなければ `st.shape = {}` に戻す（古い gain / lpf から滑り出さないため）。
7. `audio.SetVoiceVolume`。`spatialBlend > 0` なら `ApplyVoiceSpatial`（false = 鳴り終わった / スティールされたので `voice = {}`）、そうでなければ `SetVoicePitch`。

`StartSource` が `PlayEntity` と `playOnAwake` の共有経路。`PickVariationIndex(asset, rng_.NextU32())` で抽選し、`rng_.Range(-1, 1)` を 2 回引いて揺らぎを決め、`MakeSourcePlay`、位置を載せて `audio.Play`。生成直後は速度 0（初速をでっち上げない）。`spatialBlend > 0` のときだけ `desc.spatial` を渡す。

### 4.3 鳴る波（M68b）

`acOn` のとき、`shots` の各要素に `MakeWaveShotPlay`（[Spatial/AcousticAudio.md](../Spatial/AcousticAudio.md)）を呼ぶ。`Played` 以外は鳴らさず、`UnknownKey` は `shotsUnknownKey` を数え、tone ごとに 1 回だけ警告ログ（`unknownToneWarned_[4]`）。それ以外は `shotsSkipped`。鳴らせたら `shots` / `shaped` / `classCount` を数え、`audio.Play(desc)` の戻りが無効なら `shotsPlayFailed` を数える（ログは緑なのに 1 音も鳴らない状態を機械で捕まえる唯一の口）。調整卓がない、または場が繋がっていない run では波を捨てる（キューは手順 1 で空になっている）。

キューへ積むのは `TickRunner.cpp` の `!ts.resim` ブロックで、`wv.bornTick == ctx.tickIndex` の波を `PushWaveShot` する。再シム（ロールバック・タイムトラベル）中は積まないので、同じ足音が二度鳴らない。`++ctx.tickIndex` が tick 関数の末尾にあることが `bornTick == tickIndex` の前提（ソースの注記）。drain をフレーム側（`Update`）に置くのは、probe の更新後に整形するため。push を tick 側に置くのは、`kMaxTicksPerFrame = 5` のため 4 tick で消える衝撃波をフレーム側で `Waves()` を舐めると取りこぼすため（ADR-017）。

### 4.4 部屋の残響（M68b）

`acStats_.active`（調整卓あり・probe 有効）のとき、開放度から 2 プリセット間の補間パラメータを作る。

```cpp
const float target = RoomBlend(acProbe_.openness, acComp->openSmall, acComp->openLarge);
const float alpha = 1.0f - std::pow(0.5f, acDTicks / half); // half = roomSmoothTicks
roomT_ += (target - roomT_) * alpha;
```

- 初回、または `roomSmoothTicks <= 0` は `roomT_ = target` でスナップ。
- reverb APO の更新は重いので、`|roomT_ - roomAppliedT_| > 0.01` のときだけ `audio.SetReverbOverride(LerpReverbParams(PresetReverbParams(reverbSmall), PresetReverbParams(reverbLarge), roomT_))`。
- 非 active なら `ClearReverbOverride` し、`roomT_` などを落とす（掛けっぱなしだと響きが固まる）。

### 4.5 Deep-Modal 衝突音（M76f）

`acOn` を要求しない（`ModalSoundComponent` は AcousticAudio の有無と無関係に鳴る）。`acOn` のときだけ `ShapeAcousticSpatial` で遮蔽・回折を足す。`modalImpacts` の各要素について:

1. `kMaxModalShotsPerTick`（4）に達したら残りは持ち越さず捨てる（`AcousticField::DrainImpacts` と同じ規律）。
2. 発音元が死んでいる、または `ModalSoundComponent` がなければ `NotReady`。
3. `ModalOnCooldown`（`ModalEntityState` の `everShot` / `lastShotTick` と `cooldownTicks`）なら `Cooldown`。
4. `modalLibrary_ == nullptr` なら `NoModel`。それ以外は `ResolveModalMesh` で発音元からメッシュを引き直し（push から drain までに構成が変わって ID が食い違ったら鳴らさない）、`modalLibrary_->Request(ref)`。`Ready` でなければ `NotReady`（`NoModel` は焼き直さない。`BakeSync` を呼ぶと state が `Failed` に上書きされ、ログが両者を取り違えるため）。`--modal-sync-bake` なら `BakeSync` で同期焼き。`NotReady` の警告は 1 回だけ。
5. `Ready` なら `MakeModalShotPlay` で `AudioClip` と `AudioSpatial` を合成し、`BelowMin` なら鳴らさない。`--modal-wav-dump` は `std::move(clip)` の前に書く。
6. クリップ池: `nextModalSlot_` のスロットを 1 つ取り（ラウンドロビン）、`endTick > tickIndex`（まだ鳴っている予定）なら切らずに `PoolFull`。そうでなければ `endTick = tickIndex + max(ceil(lenSec / fixedDt), 1)`、クリップを `modal://slot#N` という名前で `audio.RegisterClip`（`AssetID` = `HashStr(名前)`）して `Play`。`RegisterClip` は同じ ID の旧クリップを止めてから差し替える。
7. 鳴ったら `lastShotTick = impact.tick`、`everShot = true`。

結果の内訳は `modalStats_`（`impacts`、`notReady`、`cooldown`、`belowMin`、`poolFull`、`playFailed`、`played`、`dropped`、`bakes`、`bakeMsTotal`）に数える。モーダル合成そのものは [Synth/README.md](../Synth/README.md)。

### 4.6 その他の関数

| 関数 | 内容 |
|---|---|
| `PlayEntity(world, audio, sounds, e)` | v8 の明示再生。`AudioSourceComponent` がなく `sound` が未割当なら `false`。`started = true` にして `playOnAwake` の再発火を防ぐ。`stream` アセットは BGM レーンへ（コンポーネントの音量上書きだけ載せる）。それ以外は鳴っていれば `Stop` して鳴らし直し（Unity の `AudioSource.Play` と同じ）。`EngineLoop` のオーディオ drain（tick 末・ハッシュ後）から呼ばれる。 |
| `StopEntity(world, audio, sounds, e, fadeSeconds)` | v8 の明示停止。`stream` アセットは `StopMusic(fadeSeconds > 0 ? fadeSeconds : kMusicStopFadeSeconds)`（BGM レーンは 1 本なので「この音源の曲だけ」は止められない。0 秒でもプツッと切らない）。それ以外は `audio.Stop(voice, fadeSeconds)`。フェード中の面倒は `AudioSystem::Update` が見る。 |
| `SetListenerOverride(e)` | リスナーを固定する。指定が死んでいる / 非アクティブなら自動へ落ちる。`Reset` で自動へ戻る |
| `Reset(audio)` | シーン遷移・Play 停止で呼ぶ。`states_`、リスナー速度、`listenerOverride_`、`lastTickValid_`、probe の `valid`、`pendingShots_`、残響状態、`pendingModalImpacts_`、`modalStates_` を捨て、`audio.ClearReverbOverride()`。鳴っている音を止めるのは呼び出し側（`AudioSystem::StopAll`）。`modalSlots_`（クリップ池）は触らない（自然に期限切れになる） |
| `FindListener` | `AudioListenerComponent`（`enabled != 0` かつ active）のうち `entity.index` が最小のもの。なければ primary カメラ（なければ最初のカメラ）。どちらもなければ原点で前を向く扱い。アーキタイプの生成順に依存せず `index` で選ぶ |
| `FindAcousticAudio` | `enabled` かつ active の `AcousticAudioComponent` のうち `entity.index` 最小のもの |
| `OrientationOf` | 行列の `_31.._33`（前）と `_21.._23`（上）からグラム・シュミットで直交基底を作る。縮退時は +Z / +Y へ退避する |

## 5. 前提と落とし穴

- ★呼び出し位置（tick ループ後・`transformSystem.Update()` の前）を動かさない。ドップラーの速度推定が壊れる。
- キューの `swap` は `IsReady` / `IsSuspended` の判定より前。順序を逆にすると、検証解除後に溜まった音が一斉に鳴る。
- `PushWaveShot` / `PushModalImpact` は `TickRunner` の `!resim` ブロックからだけ呼ぶ。
- `SourceState` は ECS の外の側テーブル。sim 状態を増やさないので、`.rep` / スナップショット版数や `MYE_API_VERSION` は動かない（ADR-017 決定 7）。
- 音源が 64 を超えるとスティールが起きる。`SourceState` は `StateFor` の線形探索なので、極端に多い音源には向かない（ソースのコメントは「せいぜい数十個」の前提）。
- `rng_` は `AudioSourceSystem` 専用の `Pcg32`。スクリプトの一発再生（`audioScriptRng`）とは別系統で、波の一発再生がスクリプトの乱数列を動かさない。

## 6. テスト

`AudioSelfTest.cpp` の (16)（アセットとコンポーネントの上書き。`MakeSourcePlay`）と (15)（3D）が対応する。

| テスト | 固定している性質 |
|---|---|
| (16) `source:` | 既定ならアセット値のまま通す、乗算の単位元、`overrideAttenuation` がオフならアセットの 3D 値、音量・ピッチは乗算、`loop` / `priority` / `bus` はコンポーネントが勝つ、ドップラーは最終ピッチ比に乗る、未知バス名はアセットのバスを保つ、`mute` で無音、`overrideAttenuation` で 3D 値をすべてコンポーネントへ |

リスナー場・整形・一発再生は [Spatial/README.md](../Spatial/README.md) の `AcousticAudioSelfTest.cpp`、モーダルは [Synth/README.md](../Synth/README.md) の `ModalAudioSelfTest.cpp` が見る。`Update` 本体を実 ECS 上で回す自動テストは、この担当範囲では確認できなかった（未確認）。

## 7. 関連

- [AudioSystem](AudioSystem.md)、[SoundAsset](SoundAsset.md)
- [Spatial/AcousticAudio.md](../Spatial/AcousticAudio.md)
- [Acoustic/README.md](../../Acoustic/README.md)
- [ADR-017](../../../../../adr/ADR-017-acoustic-audio.md)
