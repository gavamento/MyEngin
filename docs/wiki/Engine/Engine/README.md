# Engine/Engine — ゲーム機能の層

| 項目 | 内容 |
|---|---|
| 対象ソース | [`src/Engine/Engine/`](../../../../src/Engine/Engine/) |
| 層 | Engine（Platform、Core、Renderer の上） |
| 関連する仕様 | [engine_spec.md](../../../../engine_spec.md) §3.1（Layer Structure）、§5（Update Model） |
| 確認したコミット | `2863e97` |

## 1. 役割

エンジンの機能の大部分を置く層。シーン、固定 Tick のループ、物理、アニメーション、音、AI、UI、ネットワーク、リプレイなどが、フォルダごとに分かれている。
ソースは約 610 ファイル、約 22 万行ある。`src/Engine/` 全体（約 28.6 万行）のうち、この層が約 8 割を占める。

下の層との関係は次のとおり。
- 描画は Renderer 層の描画パスを呼ぶ。この層の `Rendering/` が、シーンから描画する物を集めて Renderer 層へ渡す。
- コンポーネントの保管は Core 層の ECS に任せる。この層のシステムは、`World` を走査してコンポーネントを読み書きする。

## 2. フォルダの一覧

この表の分類は、読む順番を決めるための目安であり、ソース上の依存関係を表すものではない。

### 2.1 エンジンの骨格

| フォルダ | 内容 |
|---|---|
| [Loop](Loop/README.md) | メインループ。1 Frame の中で固定 60 Hz の Tick を何回回すか、Tick の中の処理の順序 |
| [App](App/README.md) | エンジンの版 `kEngineVersion`、プロジェクトマニフェスト、起動シーンの決め方 |
| [Scene](Scene/README.md) | シーン、プレハブ、シーンの保存と読み込み、ワールド行列の更新 |
| [Asset](Asset/README.md) | アセットの読み込み、クック済みキャッシュ、モデルと地形 |
| [Schema](Schema/README.md) | JSON スキーマで定義するゲーム固有のコンポーネントと、C# アクセサの生成 |
| [Script](Script/README.md) | C# スクリプトのホスト（CoreCLR） |
| [HotReload](HotReload/README.md) | `GameLogic.dll` のリロードと状態の移行 |
| [Update](Update/README.md) | 更新の確認と取得 |
| [Session](Session/README.md) | 専用サーバのセッションを sim の側から見た型と純関数（参加・離脱、出自情報など） |

### 2.2 再現性と通信

| フォルダ | 内容 |
|---|---|
| [Replay](Replay/README.md) | リプレイ、ワールドハッシュ、スナップショット、クラッシュ時の記録、巻き戻し |
| [Net](Net/README.md) | 予測ロールバック型のネットワーク対戦、専用サーバとの通信 |
| [Online](Online/README.md) | オンラインサービス（EOS など） |

### 2.3 物理とアニメーション

| フォルダ | 内容 |
|---|---|
| [Physics](Physics/README.md) | 剛体、コライダー、破壊、ラグドール、XPBD（布・軟体） |
| [Animation](Animation/README.md) | スケルタルアニメーション、アニメーターコントローラ、IK |
| [Modal](Modal/README.md) | 打撃音をモード合成で作る DeepModal |

### 2.4 知能とナビゲーション

| フォルダ | 内容 |
|---|---|
| [Navigation](Navigation/README.md) | ナビメッシュの生成、経路探索、エージェント移動 |
| [AI](AI/README.md) | ビヘイビアツリー |
| [Perception](Perception/README.md) | 視覚などの知覚 |

### 2.5 描画に近いもの

| フォルダ | 内容 |
|---|---|
| [Rendering](Rendering/README.md) | シーンから描画する物を集める処理、カリング、影とライト、2D スプライト（`Sprite2D/`） |
| [RayTracing](RayTracing/README.md) | メッシュとマテリアルを、レイトレーシング用の GPU バッファ（BLAS、TLAS）へ変換する |
| [Particles](Particles/README.md) | CPU と GPU のパーティクル |
| [Vfx](Vfx/README.md) | エフェクトの生成 |
| [Disturbance](Disturbance/README.md) | かき乱しフィールド（動く霧など） |
| [Tilemap](Tilemap/README.md) | タイルマップ |
| [UI](UI/README.md) | ゲーム内 UI（レイアウト、入力、テキスト編集） |

### 2.6 音

| フォルダ | 内容 |
|---|---|
| [Audio](Audio/README.md) | 再生、ミキシング、空間化、シンセ |
| [Acoustic](Acoustic/README.md) | 音の伝播のシミュレーション |

### 2.7 そのほか

| フォルダ | 内容 |
|---|---|
| [Compute](Compute/README.md) | カーネルを並列に走らせる計算の仕組み（C# スクリプトからも使う） |
| [Feel](Feel/README.md) | 手触りの演出（カメラの揺れなど） |
| [Demo](Demo/README.md) | デモシーンの生成。検証にも使われる |

## 3. 1 Tick の中の位置づけ

各システムが 1 Tick の中でどの順に呼ばれるかは、[Loop/Tickのフェーズ.md](Loop/Tickのフェーズ.md) に、呼び出しの順の表がある。Physics と Animation の部分は、それぞれ [Physics/README.md](Physics/README.md) と [Animation/README.md](Animation/README.md) に Tick 内の位置の図がある。

```mermaid
flowchart LR
    Frame["1 Frame<br>描画 1 回"] --> Ticks["Tick を 0 回以上<br>固定 60 Hz"]
    Ticks --> Run["Tick の中<br>各システムを決まった順に呼ぶ"]
    Run --> Apply["World::ApplyStructuralChanges<br>遅延した構造変更を適用"]
    Frame --> Draw["描画<br>Rendering が集めて<br>Renderer 層のパスへ渡す"]
```

## 4. この層に共通する前提

- シミュレーションは固定 60 Hz の Tick で進む。描画のフレーム数や実時間で、シミュレーションの結果を変えない。
- 並列化したシステムも、結果を状態へ反映する順序を固定する。並列化の方針は [Compute/実行モデル.md](Compute/実行モデル.md) と [Physics/Rigid/決定論.md](Physics/Rigid/決定論.md) を参照。
- シミュレーションの状態は、ワールドハッシュ（[Replay/WorldHasher.md](Replay/WorldHasher.md)）とスナップショット（[Replay/SimSnapshot.md](Replay/SimSnapshot.md)）に含まれる。状態を持つシステムを足すときは、この 2 つへの対応が要る。

## 5. 関連

- [Core](../Core/README.md) — ECS、Job システム、ユーティリティ
- [Renderer](../Renderer/README.md) — DX11 の描画
- [Platform](../Platform/README.md) — Win32、入力、時間
- [wiki の目次](../../README.md)
