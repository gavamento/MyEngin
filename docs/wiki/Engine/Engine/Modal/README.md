# Modal（Deep-Modal 推論基盤）

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/Modal/`](../../../../../src/Engine/Engine/Modal/)（16 ファイル、約 3,900 行） |
| 層 | Engine（`Engine/Engine/`）。World を知らない層で、値（メッシュの頂点・AssetID）だけを受ける |
| 関連する仕様 | [engine_spec.md](../../../../../engine_spec.md) §10.7（Deep-Modal）、§5.4（並列）、§12.2（M76 系の行） |
| 関連する ADR・資料 | [ADR-020](../../../../adr/ADR-020-deep-modal.md)（決定 1〜13）、[docs/deepmodal/](../../../../deepmodal/)、学習側 [tools/deepmodal/](../../../../../tools/deepmodal/README.md) |
| 確認したコミット | `2863e97` |

## 1. 役割

メッシュ形状だけから「衝突したときの音」を作るための前半、つまり形状 → 特徴マップを担う。

1. メッシュを 32^3 のボクセルへ焼く（`Voxelizer`）。
2. 学習済みの 3D 畳み込みネット（`.dmnet`）を CPU で推論し、16^3 セル × 192 チャンネルの特徴マップを得る（`DmNet`、`CpuModalBackend`）。
3. 有効セルだけを fp16 で詰めて `.msfm`（cooked cache）に保存し、再利用する（`ModalFeatureMap`）。
4. これらをワーカースレッドで非同期に焼き、結果をメインスレッドで取り込む（`ModalSoundLibrary`）。

特徴マップから衝突点・力積に応じたモード（周波数・減衰・振幅）を作り、PCM にするのは後半で、[Audio](../Audio/README.md)（`Audio/Synth/ModalSynth.cpp`、`ModalAudio.cpp`）の担当。本書の範囲は特徴マップを作るところまで。

設計の軸（ADR-020）: 衝突ごとに 2 秒以内のクリップを合成する。推論は CPU 実装を一本持ち、ONNX 等の外部ランタイムは使わない。ボクセライザの実装は C++ の 1 本だけで、学習側（Python）も `Editor.exe --modal-voxelize` 経由でこれを呼ぶので、学習と実行で入力が一致する。

## 2. 構成ファイル

| ファイル | 行数 | 内容 |
|---|---:|---|
| [`ModalTypes.h`](../../../../../src/Engine/Engine/Modal/ModalTypes.h) | 86 | 共有定数（`kModalVoxelN` など）、`ModalCellFeature`、`DmNetHeader`、`MaskCh` / `AmpCh`、`MelBandCenters` |
| [`TriangleSoup.h`](../../../../../src/Engine/Engine/Modal/TriangleSoup.h) / [`TriangleSoup.cpp`](../../../../../src/Engine/Engine/Modal/TriangleSoup.cpp) | 32 / 272 | OFF / OBJ の最小テキストリーダ（`LoadOffText`、`LoadObjText`） |
| [`Voxelizer.h`](../../../../../src/Engine/Engine/Modal/Voxelizer.h) / [`Voxelizer.cpp`](../../../../../src/Engine/Engine/Modal/Voxelizer.cpp) | 87 / 474 | 32^3 ボクセル化、`TriBoxOverlap`、`FloodFillInterior`、`BuildCellSlotTable`、`.mvox` |
| [`DmNet.h`](../../../../../src/Engine/Engine/Modal/DmNet.h) / [`DmNet.cpp`](../../../../../src/Engine/Engine/Modal/DmNet.cpp) | 72 / 301 | `.dmnet` のローダ、op 表、FNV-1a 64bit |
| [`ModalInferenceBackend.h`](../../../../../src/Engine/Engine/Modal/ModalInferenceBackend.h) | 37 | 推論バックエンドの抽象 |
| [`CpuModalBackend.h`](../../../../../src/Engine/Engine/Modal/CpuModalBackend.h) / [`CpuModalBackend.cpp`](../../../../../src/Engine/Engine/Modal/CpuModalBackend.cpp) | 87 / 516 | CPU 推論（im2col + 4x4 ブロック GEMM、AVX2 / FMA、スレッド分割） |
| [`ModalFeatureMap.h`](../../../../../src/Engine/Engine/Modal/ModalFeatureMap.h) / [`ModalFeatureMap.cpp`](../../../../../src/Engine/Engine/Modal/ModalFeatureMap.cpp) | 57 / 307 | 特徴マップ、`BuildFeatureMap`、`.msfm` の表 |
| [`ModalSoundLibrary.h`](../../../../../src/Engine/Engine/Modal/ModalSoundLibrary.h) / [`ModalSoundLibrary.cpp`](../../../../../src/Engine/Engine/Modal/ModalSoundLibrary.cpp) | 219 / 529 | モデル管理、非同期の焼き、キャッシュ、`modalsound::` の注入口 |
| [`ModalSelfTest.h`](../../../../../src/Engine/Engine/Modal/ModalSelfTest.h) / [`ModalSelfTest.cpp`](../../../../../src/Engine/Engine/Modal/ModalSelfTest.cpp) | 14 / 823 | ヘッドレスのテスト（16 ブロック） |

分割ページは作らない（合計で 600 行以内に収まるため）。

## 3. 全体図

### 3.1 データの流れ

```mermaid
flowchart LR
    M["mesh<br>(CPU vertices)"] --> V["VoxelizeMesh<br>(32^3 occ)"]
    V --> B["backend.Infer<br>(192 x 16^3)"]
    N[".dmnet<br>(LoadDmNet)"] --> B
    B --> F["BuildFeatureMap<br>(valid cells, fp16)"]
    V --> F
    F --> C[".msfm table<br>(CookedCache)"]
    F --> L["ModalSoundLibrary<br>cache_"]
    L --> S["ModalSynth::BuildModes<br>(Audio)"]
    S --> P["PCM clip"]
```

### 3.2 スレッドとキュー

```mermaid
sequenceDiagram
    participant Main as "main thread"
    participant Q as "jobQueue_ / doneQueue_"
    participant W as "worker thread"
    Main->>Main: "Request(ref): cache_ / GatherGeometry / TryLoadFromTable"
    Main->>Q: "push Job (positions, indices, net)"
    Q->>W: "pop Job"
    W->>W: "VoxelizeMesh"
    W->>W: "BuildFeatureMap (CPU backend)"
    W->>Q: "push JobResult"
    Main->>Q: "Pump(): swap doneQueue_"
    Main->>Main: "FinishResult: cache_ = Ready, UpdateTableEntry"
```

### 3.3 呼び出しの全体

| 場所 | 呼び出し |
|---|---|
| `EngineLoop` 初期化 | `ModalSoundLibrary::Init`、`SetBackendByName`、`LoadModel(ResolveDeepModalPath(assetsRoot))`、`modalsound::Install` |
| `EngineLoop` 毎フレーム | `Pump()`（結果の取り込み。GPU バックエンドなら 1 フレーム 1 ジョブの推論） |
| `AudioSourceSystem`（Audio） | `Request` / `BakeSync` / `Get` / `Header`（衝突音の要求時） |
| `ReloadHub::ReloadModalNet` | `ReloadModel()` の後に `Clear()`（HotReload） |
| `Editor/Tools/ModalTools` | `--modal-voxelize`、`--modal-bake`（`BakeSync`、`FlushDirtyTables`） |

## 4. 定数と型

### 4.1 共有定数（`ModalTypes.h`）

「1 行 1 定数」の形を崩さない（`check_rules.ps1` の `$constGroups` が Python の `layout.py` と照合する）。

| 名前 | 値 | 意味 |
|---|---:|---|
| `kModalVoxelN` | 32 | ボクセルの一辺（32^3 = 32768）。ネット入力 |
| `kModalMapN` | 16 | 特徴マップの一辺（16^3 = 4096 セル）。ネット出力 |
| `kModalBands` | 32 | Mel 帯域数（100〜10000 Hz を Mel で等分） |
| `kModalChannels` | 192 | 出力チャンネル数 = 力軸 3 × (mask 32 + amp 32) |
| `kModalVoxelPad` | 1 | flood-fill 用の外周パディング（層数） |
| `kDmNetMaxParamCount` | 2,000,000 | `.dmnet` のパラメータ数の予算（`model.py` の `MAX_PARAM_COUNT` と同値） |
| `kDmNetHeaderBytes` / `kDmNetOpBytes` | 256 / 48 | `.dmnet` のヘッダと op 表 1 件（12 フィールド × 4 B） |
| `kVoxHeaderBytes` / `kVoxOccBytes` | 72 / 32768 | `.mvox` のヘッダ（18 フィールド × 4 B）と占有配列 |
| `kMsfmVersion` | 1 | `.msfm` の内部版 |
| `kFlushEveryNUpdates` | 20 | `.msfm` の表を自動で書き戻す更新件数 |

チャンネル配置: 力軸 `j`（0 = x、1 = y、2 = z）、帯域 `i`（0〜31）に対し、`MaskCh(j, i) = j * 64 + i`（シグモイド前の logit）、`AmpCh(j, i) = j * 64 + 32 + i`（log-amp の正規化値 0〜1。手順 2 で ln に戻す）。

### 4.2 `DmNetHeader`（`ModalTypes.h`）

ファイルの物理レイアウトとしてこの構造体を `memcpy` しない（ローダがフィールド単位で読む）。

| メンバー | 既定 | 意味 |
|---|---|---|
| `magic` | `0x544E4D44` | リトルエンディアンで "DMNT" に見える値 |
| `version` | 1 | |
| `opCount` / `bufferCount` | 0 | op 表の件数、中間バッファ数 |
| `inN` / `outN` / `bands` / `channels` | 32 / 16 / 32 / 192 | ネットが要求する値 |
| `fMinHz` / `fMaxHz` | 100 / 10000 | 周波数範囲（Hz） |
| `logAmpMin` / `logAmpMax` | 0 | `ln(amp)` の正規化範囲（`export.py` が統計から決める） |
| `ampScale` | 1 | 振幅の尺度 |
| `maskThreshold` | 0.5 | `ModalSound.maskThreshold <= 0` のときの既定しきい値 |
| `refYoung` / `refDensity` / `refPoisson` / `refSizeL` / `refAlpha` / `refBeta` | 7e10 / 2700 / 0.33 / 0.6 / 6 / 1e-7 | 参照材質（アルミ相当）。実行時はロード済みの値が正本。`refPoisson` は FEM 参照用のメタデータで `BuildModes` は読まない（ADR-020） |
| `bandCenterHz[32]` | 0 | 帯域の中心 Hz。Python が焼いた値が正本 |
| `weightsHash` | 0 | 重み + バイアス blob の FNV-1a 64bit |
| `paramCount` | 0 | パラメータ数 |

`MelBandCenters(out)` は `mel(f) = 2595 * log10(1 + f / 700)` で Mel 空間を 32 等分し、各区間の中点を逆変換する。Python（`compact.py`）との二重実装で、SelfTest が 1e-2 Hz で照合する。実行時は関数ではなくヘッダの `bandCenterHz` を使う。

### 4.3 主な型

| 型 | 場所 | 要点 |
|---|---|---|
| `modal::VoxelFrame` | `Voxelizer.h` | `origin[3]`、`voxelSize`（h）、`aabbMin/Max`、`longestEdge`（L） |
| `modal::VoxelGrid` | `Voxelizer.h` | `frame`、`occ[32768]`（`uint8_t`）、`surfaceCount`、`interiorCount`。index = `x + 32 * (y + 32 * z)` |
| `DmNetOp` | `DmNet.h` | `type`（`Conv3d` 0 / `ConvTranspose3d` 1 / `Relu` 2 / `Add` 3）、`in0`、`in1`、`out`、`cin`、`cout`、`k`、`stride`、`pad`、`outPad`、`weightOffset`、`biasOffset`（無しは `kDmNetOffsetNone`） |
| `DmNet` | `DmNet.h` | `header`、`ops`、`bytes`（ファイル全体。重みは複製せず offset で直接指す） |
| `ModalInferenceBackend` | `ModalInferenceBackend.h` | `Name`、`RunsOnWorkerThread`、`Prepare`、`Infer`（出力 `[192][4096]` の channel-major） |
| `ModalFeatureMap` | `ModalFeatureMap.h` | `version`、`modelHash`、`frame`、`validCount`、`cellSlot[4096]`、`feat`（`validCount * 192` の fp16） |
| `ModalMeshPart` / `ModalMeshRef` | `ModalSoundLibrary.h` | 単体メッシュまたは合成メッシュ（パーツ列と発音元ローカルへの `toSource`）の指定 |
| `ModalState` | `ModalSoundLibrary.h` | `Missing`（未登録 / CPU 頂点なし。キャッシュしない）、`Baking`、`Ready`、`Failed`（WARN 1 回）、`NoModel` |
| `ModalSoundLibrary` | `ModalSoundLibrary.h` | 下記 §5.5 |

## 5. 主要な関数とアルゴリズム

### 5.1 ボクセル化（`Voxelizer.cpp`）

**`VoxelizeMesh(pos, n, idx, m, out)`**: 入力はローカル座標の頂点と三角形インデックス、出力は `VoxelGrid`。`pos` / `idx` が null、`n == 0`、`m == 0`、`m % 3 != 0`、または AABB の最長辺 `L` が 0 以下（`!(L > 0)`）なら false。

1. AABB を求め、`L` = 最長辺。
2. **座標系。** `h = L / 28`、`origin = AABB 中心 - 16.5 * h`。偶数 28 と半ボクセルのオフセットは崩さない。AABB の両端（2.5 / 30.5）も中心（16.5）もボクセルの中心に乗り、中心対称な薄い特徴が隣接 2 行に割れない。単位立方体はちょうど 29^3 = 24389 ボクセルになる（`Voxelizer.h` のコメント）。
3. **表面。** 三角形ごとに、ボクセル空間の AABB（`floor((min - origin) / h - 1)` から `ceil((max - origin) / h + 1)`、`[0, 31]` にクランプ）を走査し、各ボクセルの箱（中心 = `origin + (i + 0.5) * h`、半径 = `h / 2 + 1e-6 * h`）と三角形を `TriBoxOverlap` で判定して `occ = 1`、`surfaceCount` を数える。箱を `h / 2` より少し大きくするのは、保守的な表面を 26 近傍で分離させ、6 近傍の flood-fill が漏れないようにするため。
4. **内部。** `FloodFillInterior(out)`。

**`TriBoxOverlap`**: Akenine-Möller の分離軸判定。13 軸（箱の 3 軸、三角形の面法線 1 軸、三角形の辺 3 本 × 箱の軸 3 本の外積 9 軸）。向きを見ず、面積 0 の三角形も辺として扱って重なりを検出する。

**`FloodFillInterior(grid)`**: 外周 1 層（`kModalVoxelPad`）のうち非占有のボクセルをシード（x → y → z の昇順）に、明示スタック（`std::vector`）で 6 近傍に外部を塗る。到達しなかった非表面ボクセルを内部として `occ = 1`、`interiorCount` を更新する。`unordered` 系を使わず push 順を固定するので、同じ入力から同じ出力になる。蓋のない箱は開口部から外部が流れ込むので内部は 0 になる（テスト 3）。

**`LocalPointToCell(frame, p)`**: ローカル点 → ボクセル `floor((p - origin) / h)`（範囲外は最近傍へクランプ）→ セル = ボクセル >> 1（2 ボクセルが 1 セル）→ `CellIndexOf`。

**`BuildCellSlotTable(grid, cellSlot[4096])`**: 占有ボクセル（表面または内部）を 1 個以上含むセルは自分自身、含まないセルは最も近い有効セル（セル座標のユークリッド距離の 2 乗、同値は index の小さい方）。総当たりで `O(4096^2)`。焼き時 1 回だけなので許容する（ヘッダ）。

**`.mvox`**: `SerializeVox` / `DeserializeVox`。ヘッダ 72 B（18 フィールド × 4 B、magic = "MVOX"、version = 1）に占有配列 32768 B が続く。構造体を `memcpy` せずフィールド単位で書く。magic / version / サイズが違えば false で、`grid` は変更しない。

### 5.2 メッシュの読み込み（`TriangleSoup.cpp`）

`LoadOffText`: OFF を読む。"OFF8 12 0" のようにヘッダと数字がくっついた形（ModelNet のクセ）も受理する。3 頂点でない面はファン三角形分割。`LoadObjText`: `v` と `f` だけを読む。面の頂点参照は `i`、`i/j`、`i/j/k` の先頭成分だけを使い、負のインデックス（相対参照）を許容し、4 頂点以上の面はファン分割する。FBX / glTF は既存ローダのメッシュをそのまま使う。

### 5.3 `.dmnet` のローダ（`DmNet.cpp`）

**`LoadDmNet(path, out, err)`**: ファイルを読み、フィールド単位でヘッダと op 表を解釈する。次を全て満たさないと false + `*err`。

- magic と version が既知
- ファイルサイズが「ヘッダ + op 表 + 実際に参照される重み / バイアス」を包含する
- `paramCount <= kDmNetMaxParamCount`
- 重み + バイアス blob の FNV-1a 64bit（`DmNetFnv1a64`）が `header.weightsHash` と一致（破損検知）

`DmNetOpWeightFloat(net, op, w, b, err)`: 重みは fp16 を float へ展開、バイアスは fp32 のまま取り出す。`weightOffset` / `biasOffset` が無い（ReLU / Add）または範囲外は false。

### 5.4 CPU 推論（`CpuModalBackend.cpp`）

**`Prepare(net, err)`**: op ごとに `DmNetOpWeightFloat` で重みを float へ展開して `ops_` に持つ（モデル差し替えごとに 1 回）。

**`Infer(in, out, err)`**: `bufferCount_` 本の中間バッファ（`c, d, h, w` と `data`）を持ち、buffer 0 に入力（1 チャンネル、占有 → 1.0 / 0.0。先頭 op の `cin` が 1 でなければエラー）を置いて、op を表の順に実行する。`in0` / `in1` / `out` が範囲外ならエラー。最後の op の出力バッファが `out192x4096`（`[channel][cell]` の channel-major。セル index は `CellIndexOf` と同じ x 最内）。

| op | 処理 |
|---|---|
| `Relu` | `ParallelSpan` で要素範囲を分割し `max(x, 0)`（AVX2 / スカラー） |
| `Add` | 同上で `in0 + in1` |
| `Conv3d` | `Conv3dRaw`（im2col + ブロック GEMM） |
| `ConvTranspose3d` | `ConvTranspose3dRaw` |

出力空間サイズは PyTorch の `F.conv3d` / `F.conv_transpose3d` と同じ式（`Conv3dOutSize`、`ConvTranspose3dOutSize`）。

**`Conv3dRaw`**: 入出力は `[C, D, H, W]`（W が最内 = x 最内）、重みは `[cout, cin, k, k, k]`。im2col で各出力位置の受容野を `cin * k^3` 次元の列に展開し、重み行列との積を 4x4 のブロック GEMM で計算してバイアスを足す。AVX2 + FMA（実行時検出 `ModalCpuDetectAvx2Fma`。非対応機はスカラーへ自動縮退）。**`ConvTranspose3dRaw`**: 入力を stride 分だけ間引いてゼロで膨らませ（dilate）、パディングして、反転した重みの Conv3d として計算する（概要。式の詳細は未確認）。重みは `[cin, cout, k, k, k]`。

**並列と決定性。** 分割は出力側（GEMM の N 次元と im2col の行）だけで、チャンク境界は 8 の倍数に揃える。リダクション（K 次元の総和）は 1 スレッドが 0〜K-1 を固定順で計算しきるので、スレッド数を変えてもビット列が同じになる（`CpuModalBackend.h` のコメント）。スカラーと AVX2 の同一性は `/fp:precise` の下で SelfTest（12）が確認する。スレッド数は `SetThreadCountOverride`（0 = 直列）、環境変数 `MYE_MODAL_THREADS`、既定 `min(4, max(1, hardware_concurrency - 1))`（焼きは裏で走るので全コアは使わない）の順。`MYE_MODAL_FORCE_SCALAR=1` か `SetForceScalar(true)` でスカラー経路に固定する。

計算量は op ごとに `O(cout * cin * k^3 * 出力ボクセル数)`。ネットは 2M パラメータ以内（`kDmNetMaxParamCount`）。実測の焼き時間は未確認（[docs/deepmodal/](../../../../deepmodal/) を参照）。

### 5.5 特徴マップと `.msfm`（`ModalFeatureMap.cpp`）

**`BuildFeatureMap(backend, net, grid, out, err)`**: `backend.Infer` → サイズが `192 * 4096` でなければエラー → `BuildCellSlotTable` → `cellSlot[c] == c` のセル（有効セル）を数えて `validCount` → セルの index 昇順で、各チャンネルを `raw[c * 4096 + cell]` から `XMConvertFloatToHalf` して `feat[row * 192 + c]` に詰める。`modelHash = net.header.weightsHash`。

**`ModalFeatureMap::RowOf(rawCell)`**: `cellSlot` で最寄りの有効セルに丸め、index 昇順で有効セルを数えて行番号を返す（`O(4096)`。`validCount == 0` または範囲外は -1）。`CellFeature` は行を fp16 → float へ展開する。

**`.msfm`**: `.mcvx` と同型の表（メッシュ名のキー昇順 → `ModalFeatureMap`）。`SerializeModalTable` / `DeserializeModalTable`。表の版 `kModalTableVersion = 1`、件数などの sanity の上限は 4096 件。壊れたバイト列は false で出力が空になる。

**`ModalFeatureMapAllMaskOff(map, threshold)`**: 全セル・全チャンネルで mask が閾値以下（どんな力積でも必ず `BelowMin`）なら真。`--modal-bake` の「常時無音」レポート専用の診断。閾値ロジットの式の正本は `ModalSynth.cpp` の `BuildModes` 冒頭で、こちらを合わせる。

### 5.6 `ModalSoundLibrary`

**メンバー（要点）**: `resources_`、`backend_`、`net_`（`shared_ptr<const DmNet>`）、`modelPath_`、`cache_`（`unordered_map<uint64_t, Entry>`）、`warnedFailed_`、`tables_`（srcPath → 表）、`dirtyTables_`、`dirtyUpdateCounts_`、ワーカー（`worker_`、`mutex_`、`cv_`、`jobQueue_`、`doneQueue_`、`busy_`）。

| 関数 | 入力 → 処理 → 出力 |
|---|---|
| `SetBackend` / `SetBackendByName(name)` | `"cpu"` → `CpuModalBackend`。`"d3d11cs"` は未実装なので WARN を出して CPU へ縮退（true）。未知の綴りは false |
| `LoadModel(path)` | `LoadDmNet` → `backend_->Prepare` → `net_` を差し替え。失敗は WARN + false（以後 `NoModel`）。成功したパスを覚える |
| `ReloadModel()` | ワーカーの手持ちジョブが尽きる（`busy_` と `jobQueue_`）のを待ち、直前のパスを読み直す。モデル未ロードなら false |
| `Request(ref)` | ref が null → `Missing`。`net_` / `backend_` が無ければ `NoModel`。`cache_` にあればその状態。無ければ `GatherGeometry`（失敗 = `Missing`）、`TryLoadFromTable`（`.msfm` に今の `weightsHash` で焼いた結果があれば `Ready`）、無ければワーカーを起こして `Job` を積み、`cache_` を `Baking` にする |
| `Get(mesh)` | `Ready` の特徴マップのポインタ、無ければ null |
| `Pump()` | メインスレッド。`doneQueue_` を swap し、`r.net != net_`（差し替え前のモデルの結果）は捨て、GPU バックエンド用の `needsMainInfer` は 1 フレーム 1 件だけ `BuildFeatureMap`、残りは `FinishResult` |
| `FinishResult(r)` | 失敗は `Failed`（WARN は 1 メッシュ 1 回）。成功は `modelHash` を書いて `Ready`。キー名があれば `SourcePathForSubAssetKey` で元ファイルのパスを求め `UpdateTableEntry` |
| `BakeSync(ref)` | このスレッドでボクセル化 + 推論。`cache_` へ反映してから返す（SelfTest と `--modal-bake` 用） |
| `Register(id, map)` / `Clear()` / `Shutdown()` | 直接登録、キャッシュの破棄、ワーカー停止と `FlushDirtyTables` |
| `FlushDirtyTables()` / `FlushOneTable(srcPath)` | dirty な `.msfm` 表を書き出す。`UpdateTableEntry` は毎回は書かず、`kFlushEveryNUpdates = 20` 件ごとにそのモデルの表だけを書く（毎回書くと累積 I/O が枚数の 2 乗で増える）。異常終了で失うのは 1 モデルにつき高々 19 件 |
| `GatherGeometry(ref, pos, idx, nameOut)` | 全パーツの CPU 頂点を集め、`identity == false` のパーツには `toSource` を掛けて 1 本の三角形列へ連結する。1 つでも未登録 / CPU 頂点なしなら false（`Missing`。キャッシュしない）。表のキー名は単体ならメッシュの登録名、合成なら先頭パーツの登録名の `#` 以降を除いたものに `#modal#<suffix>` を付けた名前（先頭パーツに名前が無ければ `modal-composite://<suffix>`） |
| `WorkerLoop()` | `cv_` で待ち、`Job` を取り、`VoxelizeMesh` → CPU バックエンドなら `BuildFeatureMap`、GPU ならグリッドを `JobResult` に載せて返す。`busy_` を維持 |

**モジュール注入 `modalsound::`**: `Install(lib)`、`Library()`、`IsReady(mesh)`（未接続・未登録は false）、`Header()`（未接続・モデル未ロードは null）。`convexcol::` / `physmat::` と同じ流儀で、`AudioSourceSystem` とインスペクタのプレビューが使う。メインスレッド専用。

**`ResolveDeepModalPath(assetsRoot)`**: プロジェクトの `assets\deepmodal` → エンジンの `assets\deepmodal` の順に `deepmodal.dmnet` を探す。どちらにも無ければ空（`NoModel` のまま起動する）。

### 5.7 下流（本書の範囲外）

`ModalSynth::BuildModes`（`Audio/Synth/ModalSynth.cpp`）が特徴マップから 7 手順でモードを作り、PCM に合成する。ADR-020 の決定: 振幅は符号付きの和ではなく `Σ|k_j|`（決定 5）、絶対音量 + `tanh` のソフトクリップ、波形の段階的なミュート、`refSizeL = 0.6`、圧縮カーブ `p = 0.5`（`kImpactRefImpulse = 6`、`ampScale = 11478`）。合成メッシュの焼き（M76j）は `Audio/ModalAudio.cpp` の `ResolveModalMesh` が階層を辿って `ModalMeshRef` を作る。詳細は [Audio](../Audio/README.md) と ADR-020 を参照する（これらの数値は ADR-020 の記述に基づき、`BuildModes` のコードは本書では確認していない）。

## 6. 処理の流れ

1. 起動時に `EngineLoop` がバックエンドを選び（`SetBackendByName`）、`.dmnet` を読み（`LoadModel`）、`modalsound::Install` する。
2. 衝突音を要求した `AudioSourceSystem` が `Request(ref)` を呼ぶ。キャッシュに無ければ `GatherGeometry` が頂点を集め、`.msfm` の表に今のモデルで焼いた結果があればそれを使う。
3. 無ければ `Baking` になり、ワーカーがボクセル化と推論を行う。メインスレッドは焼けるまで `Baking`（音は鳴らさない / 待つ、は呼び出し側の方針）。
4. 毎フレーム `Pump()` が結果を取り込み、`cache_` を `Ready` にして `.msfm` へ書き戻す。
5. `Get(mesh)` で特徴マップを取り、`BuildModes` へ渡す。
6. `.dmnet` を差し替えると（`ReloadHub::ReloadModalNet`）`ReloadModel()` の後に `Clear()` で全キャッシュを捨て、`modelHash` が違う `.msfm` はミス扱いで焼き直す。

## 7. 前提と落とし穴

- **決定性。** ボクセル化（整列済みの走査、`unordered` を使わない flood-fill）、`BuildCellSlotTable`（同距離は index の小さい方）、`FloodFillInterior`、推論（スレッド数に依らないビット同一）は決定的。ただし音響の特徴は sim の状態ではなく、焼き結果の到着順は Tick の結果に影響させない設計（`Pump` はメインスレッドで反映）。結果が到着するまで `Baking` なので、その Tick に音が鳴るかは焼き時間に依存する（未確認。呼び出し側 `AudioSourceSystem` の方針）。
- **スレッド。** `.msfm` の読み書き（`CookedCache`）はメインスレッドのみで非スレッドセーフ。ワーカーが触るのは `Job`（頂点のコピーと `net` の `shared_ptr`）と `JobResult` だけで、`cache_` は触らない。`Prepare` と `Infer` を同時に呼ばない（`ReloadModel` はドレインを待つ）。`CpuModalBackend` は再入を想定せず、`BakeSync` とワーカーを同時に走らせない。
- **モデルの一貫性。** `Job.net` は enqueue 時点の `shared_ptr` を掴む。`Pump` は `r.net != net_` の結果を捨てる。
- **ABI / 形式。** `.dmnet`、`.mvox`、`.msfm` はフィールド単位で読み書きし、構造体を `memcpy` しない。`ModalTypes.h` の定数は Python の `layout.py` と `check_rules.ps1` で照合される。
- **GPU バックエンド。** `d3d11cs` は未実装で CPU に縮退する。`RunsOnWorkerThread() == false` の経路（`needsMainInfer`、`Pump` の 1 フレーム 1 ジョブ）はコードにあるが、実装するバックエンドが無く、実行されない。
- **無音のメッシュ。** 特徴マップの mask が全て閾値以下だと常時無音になる（`ModalFeatureMapAllMaskOff` が診断する。ADR-020 の「無音メッシュの可視化」）。

### 仕様 / ADR と実装の差、コードの不整合

| 項目 | 内容 |
|---|---|
| ヘッダの食い違い検査 | `ModalTypes.h` の `DmNetHeader` のコメントは、`inN` / `outN` / `bands` / `channels` が定数と食い違えば「ローダが拒否する」と書くが、`LoadDmNet` にそれらを定数と比較するコードは見当たらない（`Modal/` と `Audio/` を grep して確認）。`CpuModalBackend::Infer` も出力形状を検査せず、`BuildFeatureMap` が `raw.size() == 192 * 4096` だけを確認する |
| `Pump` と `Baking` | `Pump` は `r.net != net_` の結果を `cache_` を更新せずに捨てるため、該当エントリは `Baking` のまま残る。実際は `ReloadHub` が `ReloadModel()` の後に `Clear()` を呼ぶので影響しない（注意のみ） |
| ADR-020 の記述 | `D3d11ModalBackend` が未実装という記述は、`SetBackendByName("d3d11cs")` が CPU へ縮退するコードと一致する |

## 8. テスト

`ModalSelfTest.cpp`（`ModalSelfTest.h`）。ヘッドレスで、`MakeBox` で作る箱、`BruteForceCellSlot`（総当たりの独立実装）、`DeterministicFill`（黄金比刻みの決定的な数列）、素朴な 6 重ループの参照実装を使う。

| ブロック | 固定する性質 |
|---|---|
| (1) 単位立方体 | ボクセル化が成功し、表面 + 内部 = 24389（29^3）、中心 (16, 16, 16) が占有、8 隅と pad リングが全て非占有 |
| (2) 薄板 | 厚さ 0.001 の板で、厚み方向の占有 index がちょうど 1 個（16） |
| (3) 蓋なし箱 | 開口部から flood-fill が漏れ、`interiorCount == 0` |
| (4)(5) 2:1:0.5 の AABB | `L / h = 28`（誤差 1e-3）、最長辺（X）がちょうど 29 ボクセル、+X 面中心がセル (15, 8, 8) に一意に写る |
| (6) cellSlot | 有効セルは自身、無効セルは独立の総当たりと一致 |
| (7) `.mvox` | 直列化 → 逆直列化 → 直列化がバイト一致、サイズ = ヘッダ + 占有配列 |
| (8) OFF / OBJ | 8 頂点・36 インデックスの立方体を、通常形、ヘッダと数字がくっついた形、OBJ で読める |
| (9) 決定論 | 同じメッシュを 2 回ボクセル化してバイト一致 |
| (10) `Conv3dRaw` | 素朴な 6 重ループ（PyTorch の定義）との差が 1e-6 未満 |
| (11) `ConvTranspose3dRaw` | 素朴な参照（出力位置の整除判定）との差が 1e-6 未満 |
| (12) fixture | `fixture.dmnet` が `weightsHash` 検査を通って読める。`fixture_in.mvox` → 64 セル × 192 が `fixture_out.bin` と一致（許容 1e-3）。自動 / スカラー強制の両経路、`SetForceScalar(true)` で `UsingAvx2()` が偽、スレッド数を変えても結果がビット一致 |
| (13) `.msfm` 表 | 直列化 → 逆直列化 → 直列化がバイト一致、`RowOf` と `CellFeature`、壊れた表は false で空 |
| (14) `ModalSoundLibrary` | `Register` → `Get`、モデル未ロードで `NoModel`、`Clear` で忘れる、`cpu` の選択、fixture モデルの読み込み、組み込み cube を `BakeSync` して `Ready`・`validCount` が独立計算と一致、未登録メッシュの `BakeSync` が安全に失敗する |
| (15) `SourcePathForSubAssetKey` | `builtin://` は空、`guid://` キーは `ConvexCookSourcePath` と同じ |
| (16) バックエンド名 | `cpu` はそのまま、`d3d11cs` は WARN + `cpu` に縮退、未知の名前は拒否 |

各ブロックの許容誤差と件数は、チェック文言を grep した範囲の要約で、全ての分岐は読んでいない（未確認）。

## 9. 関連

- [Audio](../Audio/README.md)（`ModalSynth` / `ModalAudio` / `AudioSourceSystem` が下流）
- [Loop](../Loop/README.md)（`EngineLoop` の初期化と `Pump`）
- [HotReload](../HotReload/README.md)（`ReloadHub::ReloadModalNet`）
- [ADR-020](../../../../adr/ADR-020-deep-modal.md)、[docs/deepmodal/](../../../../deepmodal/)
- エディタのツール `src/Editor/Tools/ModalTools.cpp`（`--modal-voxelize`、`--modal-bake`）
