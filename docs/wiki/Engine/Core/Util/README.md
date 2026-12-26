# Core/Util — ハッシュ、乱数、バイト列、文字列、JSON、ファイル監視、波の計算

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Core/Util/`](../../../../../src/Engine/Core/Util/) |
| 層 | Core |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §8（ホットリロード）、§11.2（規則 8：乱数）、§11.3（ワールド状態ハッシュ）、[ADR-035](../../../../adr/ADR-035-game-feel.md)（カーブ） |
| 確認したコミット | `2863e97` |

## 1. 役割

エンジンのどの層からも使う小さな部品をまとめる。互いの依存はほとんどない。

- 決定性の土台：FNV-1a ハッシュ（`Hash.h`）、PCG32 乱数（`Random.h`）
- スナップショット用のバイト列の読み書き（`ByteIo.h`）
- UTF-8 の安全な切り詰め（`Utf8.h`、`NameUtil.h`）、長さを測る printf（`Format.h`）
- 連番による一意な名前（`NameUtil.h`）
- リフレクションのフィールドと JSON の変換（`JsonUtil.h`）、カーブの JSON 表現（`CurveJson.h`）
- ディレクトリ監視（`FileWatcher.h`）
- Gerstner 波の計算（`WaveMath.h`）

次は受け持たない。

- ワールド全体のハッシュの計算順 → [Engine/Engine/Replay](../../Engine/Replay/README.md)
- シーン JSON の構造と `EntityRef` の再マップ → [Engine/Engine/Scene](../../Engine/Scene/README.md)
- ホットリロードの判断 → [Engine/Engine/HotReload](../../Engine/HotReload/README.md)

## 2. 構成ファイル

| ファイル | 役割 |
|---|---|
| [`Hash.h`](../../../../../src/Engine/Core/Util/Hash.h) | FNV-1a 64 ビット。`HashStr`、`HashBytes`、`HashCombine` |
| [`Random.h`](../../../../../src/Engine/Core/Util/Random.h) | 決定論的乱数 `Pcg32` |
| [`ByteIo.h`](../../../../../src/Engine/Core/Util/ByteIo.h) | `ByteWriter` / `ByteReader`。範囲外を踏んだら以降すべて失敗にする読み手 |
| [`Utf8.h`](../../../../../src/Engine/Core/Util/Utf8.h) / [`.cpp`](../../../../../src/Engine/Core/Util/Utf8.cpp) | `utf8::CopyTruncated`。固定長バッファへ文字単位で切り詰めてコピー |
| [`NameUtil.h`](../../../../../src/Engine/Core/Util/NameUtil.h) | `nameutil::TruncateUtf8` と連番規則 `MakeUniqueNumbered` |
| [`Format.h`](../../../../../src/Engine/Core/Util/Format.h) / [`.cpp`](../../../../../src/Engine/Core/Util/Format.cpp) | `Format` / `FormatV`。printf 書式を `std::string` に組み立てる（M47b） |
| [`JsonUtil.h`](../../../../../src/Engine/Core/Util/JsonUtil.h) / [`.cpp`](../../../../../src/Engine/Core/Util/JsonUtil.cpp) | `FieldToJson`、`FieldFromJson`、`FieldJsonEquals` |
| [`CurveJson.h`](../../../../../src/Engine/Core/Util/CurveJson.h) / [`.cpp`](../../../../../src/Engine/Core/Util/CurveJson.cpp) | `MyeCurve` の JSON 表現（M94） |
| [`FileWatcher.h`](../../../../../src/Engine/Core/Util/FileWatcher.h) / [`.cpp`](../../../../../src/Engine/Core/Util/FileWatcher.cpp) | `ReadDirectoryChangesW` による再帰監視とデバウンス |
| [`WaveMath.h`](../../../../../src/Engine/Core/Util/WaveMath.h) | `GerstnerWave` と `wave::SampleGerstnerWaves` ほか |

このフォルダに SelfTest はない。テストは使う側のモジュールにある（[9. テスト](#9-テスト)）。

## 3. 全体図

ファイル間と、フォルダの外への依存（`#include` で確認）。

```mermaid
flowchart LR
    HASH["Hash.h"]
    RND["Random.h"]
    BIO["ByteIo.h"]
    U8["Utf8"]
    NU["NameUtil.h"]
    FMT["Format"]
    JU["JsonUtil"]
    CJ["CurveJson"]
    FW["FileWatcher"]
    WM["WaveMath.h"]
    REFL["Ecs/Reflection.h<br>EntityID.h"]
    FEEL["Shared/FeelMath.h"]
    PATH["Platform/PathUtil.h"]
    LOG["Diagnostics/Log.h"]
    NLO["nlohmann/json"]
    JU --> REFL
    JU --> NLO
    CJ --> FEEL
    CJ --> NLO
    CJ --> LOG
    FW --> PATH
    FW --> LOG
    LOG --> U8
```

`Hash.h`、`Random.h`、`ByteIo.h`、`NameUtil.h`、`WaveMath.h` は標準ライブラリ（`WaveMath.h` は DirectXMath も）だけに依存するヘッダのみの部品である。

## 4. 主要な型

### 4.1 `Pcg32`（`Random.h`）

PCG32。エンジン標準の決定論的乱数である。§11.2 規則 8 により `rand()` と `std::random_device` は直接使えず、乱数は必ずシードを管理したこのクラスから取る。

| メンバー | 型 | 既定値 | 意味 |
|---|---|---|---|
| `state_` | `uint64_t` | `0x853c49e6748fea9b` | 内部状態 |
| `inc_` | `uint64_t` | `0xda3e39cb94b95bdb` | 増分。必ず奇数 |

`state_` と `inc_` はリプレイのワールドハッシュの対象（§11.3）。`State()`、`Inc()`、`Restore(state, inc)` でスナップショットに出し入れする。

| 関数 | 結果 |
|---|---|
| `Seed(initstate, initseq)` | `state_ = 0`、`inc_ = (initseq << 1) \| 1`、1 回進める、`state_ += initstate`、もう 1 回進める |
| `NextU32()` | 32 ビット |
| `NextFloat01()` | [0, 1)。上位 24 ビット × 2^-24 |
| `Range(lo, hi)` | `lo + (hi - lo) * NextFloat01()` |
| `RangeU32(bound)` | `NextU32() % bound`。`bound = 0` なら 0 |
| `RangeInt(lo, hiExclusive)` | `hiExclusive <= lo` なら `lo` |

### 4.2 `ByteWriter` / `ByteReader`（`ByteIo.h`）

M52d でシミュレーションのスナップショット用に作った最小のヘルパである。

| 型 | メンバー | 意味 |
|---|---|---|
| `ByteWriter` | `out_` | 書き込み先 `std::vector<std::byte>&` |
| `ByteReader` | `p_`, `size_` | 読み取り元の先頭とバイト数 |
| | `at_` | 読み位置 |
| | `ok_` | 1 度でも範囲外を踏むと `false`。以後の読みは既定値を返す |

書き手は `U8`、`U32`、`I32`、`U64`、`F32`、`Pod<T>`、`Raw` を持つ。長さ付きは `Count(n)`（`uint64_t`）を前置きし、`Blob`、`Str`、`WStr`（バイト数を前置き）、`PodVector` がこれを使う。

読み手の `Count(elemSize)` は、読んだ要素数が残りバイト数に収まるかを先に確かめる。

```cpp
const uint64_t n = U64();
if (!ok_ || elemSize == 0 || n > static_cast<uint64_t>(size_ - at_) / elemSize) {
    ok_ = false;
    return 0;
}
```

壊れた blob の巨大な長さをそのまま `resize` すると `bad_alloc` で落ちるので、それを防ぐためとコメントにある。`WStr` はバイト数が `wchar_t` の大きさで割り切れなければ失敗にする。別の形式のデータを掴んでいると判断するためである。

### 4.3 `FileWatcher`

| メンバー | 型 | 意味 |
|---|---|---|
| `root_` | `std::wstring` | 監視するディレクトリ |
| `thread_` | `std::thread` | 監視スレッド |
| `dirHandle_`, `stopEvent_` | `void*`（`HANDLE`） | ディレクトリと停止イベント |
| `mutex_` | `std::mutex` | `pending_` を守る |
| `pending_` | `std::vector<Pending>` | 正規化済みパスと最後のイベント時刻（`GetTickCount64`、ミリ秒） |

定数は `kDebounceMs` = 150 ミリ秒、`kBufferSize` = 64 KiB。

### 4.4 `GerstnerWave`（`WaveMath.h`）

Gerstner（トロコイド）波の 1 成分。POD。

| 名前 | 型 | 既定値 | 意味 |
|---|---|---|---|
| `amplitude` | `float` | 0.2 | 振幅（メートル） |
| `wavelength` | `float` | 10.0 | 波長（メートル） |
| `speed` | `float` | 2.0 | 伝播速度（メートル毎秒） |
| `dirAngleDeg` | `float` | 0.0 | 進行方向（度）。0 = +X、90 = +Z |
| `steepness` | `float` | 0.5 | 急峻度 0..1。0 = 正弦波 |
| `pad` | `float[3]` | 0 | 16 バイト境界のパディング |

`wave::WaveSample` は `displacement` と未正規化の `normal` を持つ。`wave::kPi`、`kTwoPi`、`kDegToRad` を定義する。同じ型は `Components.h` と、シェーダ側の `WaterGerstner.surface.hlsl` などにも現れる（Grep で確認。レイアウトの対応は未確認）。

## 5. 主要な関数

| 関数 | 入力 → 処理 → 出力 | 主な呼び出し元（Grep で確認） |
|---|---|---|
| `HashStr(s, seed)` | 1 バイトずつ `h ^= c; h *= kFnvPrime`。`constexpr` | `assetkey::Resolve` の既定、`ComponentDesc` の名前ハッシュほか多数 |
| `HashBytes(data, size, seed)` | 同じ式をバイト列に | ワールドハッシュほか |
| `HashCombine(seed, value)` | `value` の 8 バイトを `HashBytes` | `ShaderCache.cpp`、`GpuResources.cpp`、`TerrainAsset.cpp` など |
| `utf8::CopyTruncated(dst, dstCap, src)` | 下記。戻り値は書いたバイト数 | `Log.cpp` |
| `nameutil::TruncateUtf8(s, maxBytes)` | 継続バイトの上に落ちたら文字の先頭まで戻る | `World.cpp`、`EntityNaming.cpp` |
| `nameutil::MakeUniqueNumbered(stem, suffix, budget, taken)` | 下記 | `AssetOps.cpp`（`MakeUniquePath`）、`EntityNaming.cpp`（`MakeUniqueSiblingName`） |
| `Format(fmt, ...)` / `FormatV` | `vsnprintf(nullptr, 0)` で長さを測ってから確保して書く | `StatusBar.cpp` など |
| `FieldToJson(comp, field)` | `comp + field.offset` を `FieldType` に応じて JSON に | `SceneSerializer.cpp`、`Prefab.cpp`、`ComponentClipboard.cpp`、`SceneRestorePlan.cpp` |
| `FieldFromJson(comp, field, value)` | 型不一致や欠落は `false`。例外は捕まえて `false` | 同上 |
| `FieldJsonEquals(field, a, b)` | `Bool` は 0/1 の数値と真偽値を同一視 | `Prefab.cpp` |
| `CurveToJson` / `CurveFromJson` | 下記 | `FeelLibrary.cpp`、`InputActions.cpp` |
| `FileWatcher::Start(dir)` / `Stop()` / `DrainChanges()` | 下記 | `ShaderManager.cpp`、`ComputeService.cpp` ほか |
| `wave::SampleGerstnerWaves` | 位置 (x, z) と時刻から変位後の位置と法線 | `WaterWaveSelfTest.cpp` |
| `wave::EvaluateWaveHeight` | 垂直変位だけを足す高速版 | `PhysicsSystem.cpp`（浮力）、`WaterWaveSelfTest.cpp` |
| `wave::EvaluateWaveHeightIterative` | 水平変位を固定点反復で逆算して高さを出す | `WaterWaveSelfTest.cpp` |

### `FieldToJson` / `FieldFromJson` の型対応

| `FieldType` | JSON | 読むときの注意 |
|---|---|---|
| `Float`, `Int32`, `UInt32`, `UInt64` | 数値 | — |
| `Bool` | 真偽値 | 旧データの 0/1 数値も受け付ける（M51 後続で `isTrigger` を int32 から bool にした名残） |
| `Float2` / `Float3` / `Float4`, `Quat`, `Color` / `Float4x4` | 2 / 3 / 4 / 16 要素の配列 | 要素数が違えば `false` |
| `AssetRef` | `AssetID::value` の数値 | — |
| `String64` / `String256` | 文字列 | 63 / 255 バイト以内に UTF-8 の文字単位で切り、残りを 0 で埋める |
| `EntityRef` | `[index, generation]` | 読みは常に `false`。fileId の再マップはシリアライザの責務 |

### `CurveToJson` / `CurveFromJson`

`.feel.json`（`FeelLibrary`）と `actions.json`（`InputActions` の応答カーブ）が同じ書式を使う。

| モード | JSON |
|---|---|
| preset | `"mode": "preset"`、`"ease"`（名前）、`"from"`、`"to"`、`"param"`（0 なら省く） |
| custom | `"mode": "custom"`、`"keys": [[t, value, inTangent, outTangent], ...]`（最大 `MYE_CURVE_MAX_KEYS`） |

読むとき、無い欄や壊れた欄は `out` の値のまま残す。不明なイージング名は WARN を出して `MYE_EASE_LINEAR` にする。制御点の整列はしない（呼び出し側の Sanitize の仕事）。`MYE_CURVE_MAX_KEYS` を超えたキーは WARN を出して捨てる。

## 6. 処理の流れ

### `FileWatcher`

```mermaid
sequenceDiagram
    participant M as "メインスレッド"
    participant F as "FileWatcher"
    participant T as "監視スレッド"
    M->>F: Start(dir)
    F->>T: thread_ 起動
    loop
        T->>T: ReadDirectoryChangesW (overlapped)
        T->>T: WaitForMultipleObjects(イベント, 停止)
        T->>F: mutex_ 下で pending_ を更新
    end
    M->>F: DrainChanges() フェーズ 2
    F-->>M: 最後のイベントから 150 ms 経ったパス
    M->>F: Stop()
    F->>T: SetEvent(stopEvent_) して join
```

拾う動作は `FILE_ACTION_MODIFIED`、`FILE_ACTION_ADDED`、`FILE_ACTION_RENAMED_NEW_NAME` だけである。パスは `NormalizePathKey(root_ + L"\\" + rel)` で正規化し、同じパスなら時刻だけ更新する。エディタの保存は 1 回で複数のイベントを出すので、最後のイベントから 150 ミリ秒経ったものだけを放出する。受け取ったバイト数が 0 ならバッファあふれで、WARN を出す。全ファイルの再確認は上位に任せる。

## 7. アルゴリズム解説

### 7.1 FNV-1a 64 ビット

`kFnvOffset` = 14695981039346656037、`kFnvPrime` = 1099511628211。式は h ← (h xor b) × p をバイトごとに繰り返す。計算量は O(n)。ワールド状態ハッシュ（§11.3）にも使うので、実装を変えると過去のリプレイ `.rep` が検証できなくなる、とヘッダにある。

### 7.2 PCG32

状態遷移は線形合同法 `state = old * 6364136223846793005 + inc`。出力は古い状態に xorshift とランダム回転をかける。

```cpp
const uint32_t xorshifted = static_cast<uint32_t>(((old >> 18) ^ old) >> 27);
const uint32_t rot = static_cast<uint32_t>(old >> 59);
return (xorshifted >> rot) | (xorshifted << ((32u - rot) & 31u));
```

出典は https://www.pcg-random.org/ とヘッダにある。`RangeU32` は剰余を使うので偏りがわずかにあるが、「実装は変更しないこと（リプレイ互換性が壊れる）」とコメントで固定されている。

### 7.3 UTF-8 の切り詰め（`CopyTruncated`）

先頭バイトから文字の長さを決める（0xF0 以上 = 4、0xE0 以上 = 3、0xC0 以上 = 2、他 = 1）。その文字が丸ごと入らなければそこで止める。続きのバイトの途中で終端していても、その文字ごと落とす。単独の継続バイトは 1 バイトとして通す。ここは検証器ではなく切り詰め器だからとコメントにある。計算量は O(n)。

### 7.4 連番規則（`MakeUniqueNumbered`）

まず素の名前を試し、`taken(candidate)` が真の間 ` (1)`、` (2)`… を後ろに付ける。リポジトリで唯一の連番規則である。

- 既存の ` (n)` は剥がさない。`a (1)` が衝突すると `a (1) (1)` になる。アセット側の既存の挙動（`AssetOpsSelfTest.cpp` が固定）を保つための意図的な仕様。
- `budget > 0` なら、候補全体をその大きさ以内に収める。連番の分を先に確保してから stem を詰めるので、切り詰めで候補が衝突名に戻ってループが解けなくなることがない。
- 反復の上限 100000 は異常系のガード。到達したら最後の候補を返す。

### 7.5 Gerstner 波

各成分について、波数 k = 2π / 波長、角周波数 ω = k × 速度、位相 φ = k (D · (x, z)) − ω t を計算する。

- 水平変位：−D × Q A sin φ（波頭へ引き寄せる）
- 垂直変位：A cos φ
- 法線：Nx = −Σ Dx k A sin φ、Nz = −Σ Dz k A sin φ、Ny = 1 − Σ Q k A cos φ

急峻度の総和が 1 を超えると波頭が自己交差するので、Q に 1 / ΣQ を掛けて正規化する。振幅は `overallScale` 倍、時刻は `timeScale` 倍、波長は 0.1 メートル以上に丸める。振幅が 1e-6 以下の成分は飛ばす。計算量は成分数に比例する。

`EvaluateWaveHeight` は水平変位を無視して、点 (x, z) の真上の高さを近似する。`EvaluateWaveHeightIterative` は、変位後に (worldX, worldZ) へ来る元の位置 (u, v) を `u -= pos.x - worldX` の固定点反復（既定 2 回）で求め、その点の高さを返す。

## 8. 前提と落とし穴

- **`Hash.h` と `Pcg32` の実装を変えない。** どちらもワールドハッシュとリプレイの互換性に直結する。
- **乱数の引く順序が結果を決める。** 共有の `Pcg32` を並列段から使わない（[Core/Jobs](../Jobs/README.md)）。
- **`ByteReader` は最後に `Ok()` を見る。** 途中まで復元した世界を作らないために、丸ごと採用するか丸ごと捨てるかを呼び出し側が決める。エンディアン変換はしない（x64 固定。blob は同じ機械・同じビルドで使い、`.rep` に埋めるものは版で守る）。
- **固定長バッファへ文字列を入れるときは `CopyTruncated` か `TruncateUtf8` を使う。** `strncpy_s(_TRUNCATE)` はバイト境界で切るので、マルチバイト列を分断しうる（`Log.cpp` のコメント）。
- **`Format` は訳文のために作られた。** 訳文は言語で長さが変わるので、固定長 `char[N]` に `snprintf` すると溢れたり文字が切れたりする。
- **`FieldJsonEquals` を通さずに JSON を比較しない。** `Bool` の旧形式と新形式を同一視しないと、プレハブの override 判定が偽陽性を出し、伝播が止まる（静かなデータ劣化）とコメントにある。
- **`FileWatcher` のスレッド。** 検出はワーカースレッド、取り出しはメインスレッドのフェーズ 2 だけ。時刻に `GetTickCount64` を使うので、ここで得た変更をシミュレーションの状態に直接持ち込まない。
- **`WaveMath.h` は `std::sin` と `std::cos` を使う。** CRT の超越関数は CRT 間で結果が違いうる、と §11 の規則 18 が擾乱場について述べている。浮力（`PhysicsSystem.cpp`）での決定性の扱いは未確認。
- **`JsonUtil` は Core/Ecs の `Reflection.h` に依存する。** Util だけを他のフォルダより下に置くことはできない。

## 9. テスト

このフォルダ専用の SelfTest はない。次のテストが性質を固定している。

| テスト | 固定している性質 |
|---|---|
| [`LocalizationSelfTest.cpp`](../../../../../src/Engine/Core/Localization/LocalizationSelfTest.cpp) | `utf8::CopyTruncated` がマルチバイト列を割らない |
| [`AssetOpsSelfTest.cpp`](../../../../../src/Editor/Asset/AssetOpsSelfTest.cpp) | 連番規則（既存の ` (n)` を剥がさない） |
| [`WaterWaveSelfTest.cpp`](../../../../../src/Engine/Engine/Rendering/WaterWaveSelfTest.cpp) | Gerstner 波の 3 関数 |
| [`EcsSelfTest.cpp`](../../../../../src/Engine/Core/Ecs/EcsSelfTest.cpp) | `ByteWriter` / `ByteReader` と `Pcg32` を使うスナップショットの往復 |

各テストの個々の検査項目は、`LocalizationSelfTest.cpp` 以外は未確認である。

## 10. 関連

- [Core/Ecs](../Ecs/README.md) — `FieldDesc`、スナップショット
- [Core/Diagnostics](../Diagnostics/README.md) — ログ
- [Core/Localization](../Localization/README.md) — `Format` と `Tr()`
- [Engine/Engine/Scene](../../Engine/Scene/README.md) — シーンのシリアライズ
- [Core](../README.md)
